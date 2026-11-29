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

/*
 * PODZIAŁ PRACY (usunąć przed oddaniem)
 *
 * CZĘŚĆ WSPÓLNA – gotowa. To kontrakt między nami, zmieniamy tylko po
 * uzgodnieniu: type_list, is_strong_v, underlying_t, skill_access,
 * has_family_v, mixin<S> dostaje jako S silny typ.
 *
 * OSOBA A – „silnik” (sekcja A i klasa strong):
 *   1. full_list_t: spłaszczanie skills<...> (zagnieżdżone, puste),
 *      potem dokładanie zależności needs (kolejka, pomijanie tej samej
 *      umiejętności i tej samej rodziny, cykle dozwolone).
 *   2. static_assert z czytelnymi komunikatami: duplikat na jawnej liście,
 *      dwie umiejętności z tej samej rodziny na jawnej liście, brak mixin,
 *      accepts<T> == false.
 *   3. Ograniczenia na T (arytmetyczny / klasowy / wskaźnik; nie const,
 *      nie volatile, nie abstrakcyjny itd.).
 *   4. Sprawdzić sizeof, trywialną kopiowalność, constexpr konstruktorów.
 *
 * OSOBA B – umiejętności wbudowane (sekcja B):
 *   readable (gotowy, jako wzór), addable_with, scalable, equality_with,
 *   ordered_with, printable, hashable_with + std::hash, convertible_to,
 *   divisible_by. Do tego accepts tam, gdzie wymaga go treść.
 *
 * Dopóki A nie skończy, full_list_t niczego nie spłaszcza ani nie dokłada,
 * więc B testuje na płaskich listach, np. strong<int, struct t, readable>.
 * A testuje na zaślepkach B (mają już family i needs) albo na własnych
 * testowych umiejętnościach.
 */

// ====================== CZĘŚĆ WSPÓLNA ======================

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

// ====================== OSOBA A: SILNIK ======================

namespace strong_detail {
// Umiejętność Skill należy do rodziny F.
template <typename Skill, typename F>
concept of_family = requires { typename Skill::family; } &&
                    std::same_as<typename Skill::family, F>;

// TODO(A): pełna lista umiejętności = spłaszczona jawna lista
// + zależności. TYMCZASOWO zwraca listę bez zmian.
template <typename... Skills> using full_list_t = type_list<Skills...>;

// TODO(A): walidacja list (static_assert) – najlepiej zanim
// zostaną utworzone mixiny, żeby komunikaty były czytelne.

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

// Działa automatycznie, gdy full_list_t będzie gotowe.
template <typename S, typename F>
    requires is_strong_v<S>
inline constexpr bool has_family_v = strong_detail::list_has_family<
    typename strong_detail::full_list_of<std::remove_cvref_t<S>>::type,
    F>::value;

template <typename T, typename Tag, typename... Skills>
class strong
    : public strong_detail::mixin_bases<strong<T, Tag, Skills...>,
                                        strong_detail::full_list_t<Skills...>> {
	// TODO(A): ograniczenia na T z czytelnymi komunikatami.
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
