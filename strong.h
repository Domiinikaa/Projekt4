#ifndef STRONG_H
#define STRONG_H

#include <algorithm>
#include <compare>
#include <concepts>
#include <cstddef>
#include <functional>
#include <ostream>
#include <type_traits>
#include <utility>

template <typename T, typename Tag, typename... Skills> class strong;

// Zestaw umiejętności; na liście jest równoważny swojej zawartości.
template <typename... Skills> struct skills {};

// Rodziny umiejętności wbudowanych.
namespace ops {
struct access {};
struct addition {};
struct scaling {};
struct equality {};
struct ordering {};
struct printing {};
struct hashing {};
} // namespace ops

namespace strong_detail {
// Lista typów używana przy operacjach w czasie kompilowania.
template <typename... Ts> struct type_list {};

template <typename S> struct is_strong : std::false_type {};

template <typename T, typename Tag, typename... Skills>
struct is_strong<strong<T, Tag, Skills...>> : std::true_type {};

// Działa także dla niekompletnego S (np. w ciele klasy mixin).
template <typename S> struct underlying;

template <typename T, typename Tag, typename... Skills>
struct underlying<strong<T, Tag, Skills...>> {
	using type = T;
};
} // namespace strong_detail

template <typename S>
inline constexpr bool is_strong_v =
    strong_detail::is_strong<std::remove_cvref_t<S>>::value;

template <typename S>
    requires is_strong_v<S>
using underlying_t =
    typename strong_detail::underlying<std::remove_cvref_t<S>>::type;

// Jedyna droga, którą mixiny dostają się do przechowywanej wartości.
class skill_access {
  public:
	template <typename S>
	    requires is_strong_v<S>
	static constexpr decltype(auto) get(S &&s) {
		// Nawiasy: decltype(auto) daje T&, const T& albo T&&.
		return (std::forward<S>(s).value_);
	}
};

namespace strong_detail {
// Umiejętność Skill należy do rodziny F.
template <typename Skill, typename F>
concept of_family = requires { typename Skill::family; } &&
                    std::same_as<typename Skill::family, F>;

// Łączy dowolną liczbę list typów w jedną, z zachowaniem kolejności.
template <typename... Lists> struct concat;

template <> struct concat<> {
	using type = type_list<>;
};

template <typename... Ts> struct concat<type_list<Ts...>> {
	using type = type_list<Ts...>;
};

// Skleja dwie pierwsze listy i kontynuuje z resztą.
template <typename... As, typename... Bs, typename... Rest>
struct concat<type_list<As...>, type_list<Bs...>, Rest...>
    : concat<type_list<As..., Bs...>, Rest...> {};

template <typename... Lists> using concat_t = typename concat<Lists...>::type;

// Zwykła umiejętność daje listę jednoelementową.
template <typename Skill> struct flatten_one {
	using type = type_list<Skill>;
};

// Zestaw daje swoją spłaszczoną zawartość (rekurencyjnie, więc
// obsługuje zestawy zagnieżdżone; pusty zestaw daje pustą listę).
template <typename... Skills> struct flatten_one<skills<Skills...>> {
	using type = concat_t<typename flatten_one<Skills>::type...>;
};

// Jawna lista umiejętności: wszystkie zestawy zastąpione zawartością.
template <typename... Skills>
using flatten_t = concat_t<typename flatten_one<Skills>::type...>;

// Umiejętności A i B mają rodzinę i jest to ta sama rodzina.
template <typename A, typename B>
concept same_family = requires { typename A::family; } &&
                      of_family<B, typename A::family>;

// Dwie różne umiejętności z tej samej rodziny (konflikt na jawnej liście).
template <typename A, typename B>
struct family_conflict
    : std::bool_constant<!std::same_as<A, B> && same_family<A, B>> {};

// Zależności umiejętności Skill jako spłaszczona lista; pusta, gdy
// umiejętność nie ma aliasu needs.
template <typename Skill> struct needs_of {
	using type = type_list<>;
};

// needs jest pojedynczą umiejętnością albo zestawem skills<...>.
template <typename Skill>
    requires requires { typename Skill::needs; }
struct needs_of<Skill> {
	using type = typename flatten_one<typename Skill::needs>::type;
};

template <typename Skill> using needs_of_t = typename needs_of<Skill>::type;

// Zależność Dep jest już zaspokojona przez listę: jest na niej ta sama
// umiejętność albo umiejętność z tej samej rodziny.
template <typename List, typename Dep> struct is_satisfied;

template <typename... Skills, typename Dep>
struct is_satisfied<type_list<Skills...>, Dep>
    : std::bool_constant<((std::same_as<Skills, Dep> ||
                           same_family<Skills, Dep>) ||
                          ...)> {};

// Dokłada do listy List zależności z kolejki Queue. Zaspokojoną zależność
// pomijamy. Niezaspokojoną dopisujemy na koniec listy, a jej własne
// zależności na koniec kolejki. Zależności cykliczne nie zapętlają
// algorytmu, bo dopisana umiejętność jest już potem na liście.
template <typename List, typename Queue> struct add_needs;

// Pusta kolejka: lista jest gotowa.
template <typename List> struct add_needs<List, type_list<>> {
	using type = List;
};

template <typename... Skills, typename Dep, typename... Rest>
    requires is_satisfied<type_list<Skills...>, Dep>::value
struct add_needs<type_list<Skills...>, type_list<Dep, Rest...>>
    : add_needs<type_list<Skills...>, type_list<Rest...>> {};

template <typename... Skills, typename Dep, typename... Rest>
    requires(!is_satisfied<type_list<Skills...>, Dep>::value)
struct add_needs<type_list<Skills...>, type_list<Dep, Rest...>>
    : add_needs<type_list<Skills..., Dep>,
                concat_t<type_list<Rest...>, needs_of_t<Dep>>> {};

// Jawna (spłaszczona) lista umiejętności uzupełniona o zależności.
template <typename Explicit> struct complete_list;

template <typename... Skills> struct complete_list<type_list<Skills...>> {
	// Początkowa kolejka: zależności umiejętności z jawnej listy po kolei.
	using type = typename add_needs<type_list<Skills...>,
	                                concat_t<needs_of_t<Skills>...>>::type;
};

// Pełna lista umiejętności typu strong<T, Tag, Skills...>.
template <typename... Skills>
using full_list_t = typename complete_list<flatten_t<Skills...>>::type;

// Dowolny typ do sprawdzenia, czy umiejętność ma szablon mixin.
struct mixin_probe;

template <typename Skill>
concept has_mixin = requires { typename Skill::template mixin<mixin_probe>; };

// Umiejętność obsługuje typ wartości T: nie ma szablonu accepts (wtedy
// obsługuje każdy typ) albo accepts<T> jest prawdą.
template <typename Skill, typename T>
concept accepts_value = !requires { Skill::template accepts<T>; } ||
                        Skill::template accepts<T>;

// Żadna para elementów listy nie jest w relacji Related.
template <template <typename, typename> class Related>
consteval bool no_related_pair(type_list<>) {
	return true;
}

template <template <typename, typename> class Related, typename First,
          typename... Rest>
consteval bool no_related_pair(type_list<First, Rest...>) {
	return (!Related<First, Rest>::value && ...) &&
	       no_related_pair<Related>(type_list<Rest...>{});
}

template <typename... Skills>
consteval bool all_have_mixin(type_list<Skills...>) {
	return (has_mixin<Skills> && ...);
}

template <typename T, typename... Skills>
consteval bool all_accept(type_list<Skills...>) {
	return (accepts_value<Skills, T> && ...);
}

// Sprawdza typ wartości T i listę umiejętności; udostępnia listę baz.
// Sprawdzenia są tu, a nie w ciele klasy strong, bo klasy bazowe tworzone są
// przed jej ciałem: komunikaty static_assert muszą się pojawić przed
// błędami z tworzenia mixinów. Gdy lista jest błędna, lista baz jest
// pusta, żeby błąd nie ciągnął za sobą kolejnych, mylących błędów.
template <typename T, typename... Skills> struct validated_list {
	static_assert(std::is_arithmetic_v<T> || std::is_class_v<T> ||
	                  std::is_union_v<T> || std::is_pointer_v<T>,
	              "strong: typ wartości musi być arytmetyczny, klasowy albo "
	              "wskaźnikiem (nie referencją, funkcją, void ani tablicą)");
	static_assert(!std::is_const_v<T> && !std::is_volatile_v<T>,
	              "strong: typ wartości nie może mieć kwalifikatora const "
	              "ani volatile");
	static_assert(!std::is_abstract_v<T>,
	              "strong: typ wartości nie może być klasą abstrakcyjną");

	using explicit_list = flatten_t<Skills...>;
	using full_list = full_list_t<Skills...>;

	static constexpr bool distinct =
	    no_related_pair<std::is_same>(explicit_list{});
	static constexpr bool no_family_clash =
	    no_related_pair<family_conflict>(explicit_list{});
	static constexpr bool has_mixins = all_have_mixin(full_list{});
	static constexpr bool accepted = all_accept<T>(full_list{});

	static_assert(distinct, "strong: ta sama umiejętność występuje na "
	                        "liście umiejętności więcej niż raz");
	static_assert(no_family_clash, "strong: na liście umiejętności są dwie "
	                               "różne umiejętności z tej samej rodziny");
	static_assert(has_mixins, "strong: umiejętność nie ma szablonu klasy mixin");
	static_assert(accepted, "strong: umiejętność nie obsługuje typu wartości "
	                        "(accepts<T> jest fałszem)");

	using type = std::conditional_t<
	    distinct && no_family_clash && has_mixins && accepted, full_list,
	    type_list<>>;
};

// Klasa bazowa dziedzicząca po mixinach wszystkich umiejętności z listy.
template <typename S, typename List> struct mixin_bases;

template <typename S, typename... Skills>
struct mixin_bases<S, type_list<Skills...>>
    : public Skills::template mixin<S>... {};

template <typename S> struct full_list_of;

template <typename T, typename Tag, typename... Skills>
struct full_list_of<strong<T, Tag, Skills...>> {
	using type = full_list_t<Skills...>;
};

template <typename List, typename F> struct list_has_family;

template <typename... Skills, typename F>
struct list_has_family<type_list<Skills...>, F>
    : std::bool_constant<(of_family<Skills, F> || ...)> {};
} // namespace strong_detail

// Czy na pełnej liście umiejętności typu S jest umiejętność z rodziny F.
template <typename S, typename F>
    requires is_strong_v<S>
inline constexpr bool has_family_v = strong_detail::list_has_family<
    typename strong_detail::full_list_of<std::remove_cvref_t<S>>::type,
    F>::value;

template <typename T, typename Tag, typename... Skills>
class strong
    : public strong_detail::mixin_bases<
          strong<T, Tag, Skills...>,
          typename strong_detail::validated_list<T, Skills...>::type> {
  public:
	using value_type = T;
	using tag_type = Tag;

	constexpr strong()
	    requires std::default_initializable<T>
	    : value_() {
	}

	template <typename... Args>
	    requires(sizeof...(Args) > 0) && std::constructible_from<T, Args...> &&
	            (!is_strong_v<Args> && ...)
	constexpr explicit strong(Args &&...args)
	    : value_(std::forward<Args>(args)...) {
	}

  private:
	friend class skill_access;

	T value_;
};

namespace strong_detail {
// Równość zgodna z porządkiem Cmp: x i y są równe, gdy Cmp(x, y) == 0.
// Używana jako zależność ordered_with.
template <auto Cmp> struct equal_by {
	constexpr bool operator()(const auto &x, const auto &y) const {
		return Cmp(x, y) == 0;
	}
};

// Czy z wyniku wywołania F(Args...) da się skonstruować T.
template <typename T, typename F, typename... Args>
concept constructible_from_call =
    std::invocable<F, Args...> &&
    std::constructible_from<T, std::invoke_result_t<F, Args...>>;

// Wartość silnego typu albo sam argument, jeśli nie jest silnym typem.
template <typename X> constexpr decltype(auto) unwrap(const X &x) {
	// if constexpr, bo skill_access::get nie skompiluje się dla typu,
	// który nie jest silny; odrzucona gałąź nie jest konkretyzowana.
	if constexpr (is_strong_v<X>) {
		return skill_access::get(x);
	}
	else {
		return x;
	}
}

// Domyślna funkcja skrótu: std::hash typu wartości.
struct std_hash {
	template <typename V>
	constexpr std::size_t operator()(const V &value) const {
		return std::hash<V>{}(value);
	}
};

// Napis jako parametr szablonu (printable<"m">).
template <std::size_t N> struct fixed_string {
	constexpr fixed_string(const char (&str)[N]) {
		std::copy_n(str, N, data);
	}

	char data[N];
};
} // namespace strong_detail

// Daje value(): stałą referencję do przechowywanej wartości.
struct readable {
	using family = ops::access;

	template <typename S> struct mixin {
		constexpr const auto &value() const {
			return skill_access::get(static_cast<const S &>(*this));
		}
	};
};

// Daje + i += między wartościami S; wynik to S(Op(wartość a, wartość b)).
template <auto Op> struct addable_with {
	using family = ops::addition;

	template <typename T>
	static constexpr bool accepts =
	    strong_detail::constructible_from_call<T, const decltype(Op) &,
	                                           const T &, const T &>;

	template <typename S> struct mixin {
		friend constexpr S operator+(const S &a, const S &b) {
			return S(Op(skill_access::get(a), skill_access::get(b)));
		}

		friend constexpr S &operator+=(S &a, const S &b) {
			return a = a + b;
		}
	};
};

using addable = addable_with<std::plus<>{}>;

// Daje S * Scalar, Scalar * S, S / Scalar oraz *= i /=; liczone
// operatorami * i / typu wartości.
template <typename Scalar> struct scalable {
	using family = ops::scaling;

	template <typename T>
	static constexpr bool accepts = requires(const T &v, const Scalar &s) {
		requires std::constructible_from<T, decltype(v * s)>;
		requires std::constructible_from<T, decltype(v / s)>;
	};

	template <typename S> struct mixin {
		friend constexpr S operator*(const S &a, const Scalar &s) {
			return S(skill_access::get(a) * s);
		}

		friend constexpr S operator*(const Scalar &s, const S &a) {
			return a * s;
		}

		friend constexpr S operator/(const S &a, const Scalar &s) {
			return S(skill_access::get(a) / s);
		}

		friend constexpr S &operator*=(S &a, const Scalar &s) {
			return a = a * s;
		}

		friend constexpr S &operator/=(S &a, const Scalar &s) {
			return a = a / s;
		}
	};
};

// Daje == i != dla S; wynik to Eq(wartość a, wartość b).
template <auto Eq> struct equality_with {
	using family = ops::equality;

	template <typename S> struct mixin {
		// Bez operator!=: w C++20 a != b jest przepisywane na !(a == b).
		friend constexpr bool operator==(const S &a, const S &b) {
			return Eq(skill_access::get(a), skill_access::get(b));
		}
	};
};

using equality = equality_with<std::equal_to<>{}>;

// Daje <=>, <, <=, > i >= dla S; wynik to Cmp(wartość a, wartość b).
template <auto Cmp> struct ordered_with {
	using family = ops::ordering;
	// Niedomyślny operator<=> nie daje ==, więc dokładamy równość
	// wyliczaną z tego samego Cmp, żeby była zgodna z porządkiem.
	using needs = equality_with<strong_detail::equal_by<Cmp>{}>;

	template <typename S> struct mixin {
		// <, <=, > i >= kompilator w C++20 wyprowadza z <=>.
		friend constexpr auto operator<=>(const S &a, const S &b) {
			return Cmp(skill_access::get(a), skill_access::get(b));
		}
	};
};

using ordered = ordered_with<std::compare_three_way{}>;

// Daje wypisywanie S przez <<: wartość, a bezpośrednio za nią Suffix.
template <strong_detail::fixed_string Suffix = ""> struct printable {
	using family = ops::printing;

	template <typename S> struct mixin {
		friend std::ostream &operator<<(std::ostream &os, const S &a) {
			return os << skill_access::get(a) << Suffix.data;
		}
	};
};

// Daje std::hash<S> (specjalizacja na końcu pliku); skrót to H(wartość).
template <auto H> struct hashable_with {
	using family = ops::hashing;
	// Kontenery haszujące porównują klucze przez ==.
	using needs = equality;

	// Pusty, bo skrót nie jest operacją na S, tylko specjalizacją
	// std::hash; mixin musi jednak istnieć, bo strong dziedziczy po
	// mixinach wszystkich umiejętności.
	template <typename S> struct mixin {};
};

using hashable = hashable_with<strong_detail::std_hash{}>;

// Daje jawną konwersję S na Target: static_cast<Target>(Conv(wartość)).
// Bez family, więc S może mieć kilka konwersji do różnych typów.
template <typename Target, auto Conv = std::identity{}> struct convertible_to {
	template <typename S> struct mixin {
		constexpr explicit operator Target() const {
			return static_cast<Target>(
			    Conv(skill_access::get(static_cast<const S &>(*this))));
		}
	};
};

// Daje S / Other o wyniku typu Result: Op(wartość a, o), przy czym
// z o typu silnego bierzemy jego wartość. Bez family, jak convertible_to.
template <typename Other, typename Result, auto Op = std::divides<>{}>
struct divisible_by {
	template <typename S> struct mixin {
		// unwrap, bo dzielnik może być zarówno silnym typem (np. czas),
		// jak i zwykłą wartością.
		friend constexpr Result operator/(const S &a, const Other &o) {
			return static_cast<Result>(
			    Op(skill_access::get(a), strong_detail::unwrap(o)));
		}
	};
};

namespace strong_detail {
// Szuka na liście umiejętności hashable_with<H> i udostępnia H.
// Pusta lista trafia tu: brak składowej function oznacza brak hashable.
template <typename List> struct hasher {};

// Bardziej wyspecjalizowana od wersji niżej, więc wygrywa, gdy
// hashable_with jest na początku listy.
template <auto H, typename... Rest>
struct hasher<type_list<hashable_with<H>, Rest...>> {
	static constexpr auto function = H;
};

// W przeciwnym razie pomijamy pierwszy element i szukamy w reszcie.
template <typename First, typename... Rest>
struct hasher<type_list<First, Rest...>> : hasher<type_list<Rest...>> {};

template <typename S> using hasher_of = hasher<typename full_list_of<S>::type>;
} // namespace strong_detail

// Daje std::hash dla silnego typu z hashable_with<H>: H(wartość).
// Bez hashable_with warunek requires nie jest spełniony i std::hash<S>
// pozostaje wyłączone, jak dla każdego typu bez funkcji skrótu.
template <typename T, typename Tag, typename... Skills>
    requires requires {
	    strong_detail::hasher_of<strong<T, Tag, Skills...>>::function;
    }
struct std::hash<strong<T, Tag, Skills...>> {
	constexpr std::size_t operator()(const strong<T, Tag, Skills...> &s) const {
		return strong_detail::hasher_of<strong<T, Tag, Skills...>>::function(
		    skill_access::get(s));
	}
};

#endif // STRONG_H
