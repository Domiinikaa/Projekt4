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
    static constexpr decltype(auto) get(S&& s) {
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
    template <typename... Skills>
    using full_list_t = type_list<Skills...>;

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
        : value_() {}

    template <typename... Args>
        requires(sizeof...(Args) > 0) && std::constructible_from<T, Args...> &&
                (!is_strong_v<Args> && ...)
    constexpr explicit strong(Args&&... args)
        : value_(std::forward<Args>(args)...) {}

private:
    friend class skill_access;

    T value_;
};

// ================ OSOBA B: UMIEJĘTNOŚCI WBUDOWANE ================
// Uwaga: w ciele klasy mixin<S> typ S jest jeszcze niekompletny.
// Wolno używać underlying_t<S>, a S:: tylko w ciałach funkcji.

namespace strong_detail {
    // Równość zgodna z porządkiem: E(x, y) == (Cmp(x, y) == 0).
    template <auto Cmp>
    struct equal_by {
        constexpr bool operator()(const auto& x, const auto& y) const {
            return Cmp(x, y) == 0;
        }
    };

    // Domyślna funkcja skrótu: std::hash typu wartości.
    struct std_hash {
        template <typename V>
        constexpr std::size_t operator()(const V& value) const {
            return std::hash<V>{}(value);
        }
    };

    // Napis jako parametr szablonu (printable<"m">).
    template <std::size_t N>
    struct fixed_string {
        constexpr fixed_string(const char (&str)[N]) {
            std::copy_n(str, N, data);
        }

        char data[N];
    };
} // namespace strong_detail

// Gotowy wzór umiejętności.
struct readable {
    using family = ops::access;

    template <typename S>
    struct mixin {
        constexpr const auto& value() const {
            return skill_access::get(static_cast<const S&>(*this));
        }
    };
};

template <auto Op>
struct addable_with {
    using family = ops::addition;

    // TODO(B): accepts<T>.

    template <typename S>
    struct mixin {
        // TODO(B): a + b, a += b (hidden friends).
    };
};

using addable = addable_with<std::plus<>{}>;

template <typename Scalar>
struct scalable {
    using family = ops::scaling;

    // TODO(B): accepts<T>.

    template <typename S>
    struct mixin {
        // TODO(B): a * s, s * a, a / s, *=, /=.
    };
};

template <auto Eq>
struct equality_with {
    using family = ops::equality;

    template <typename S>
    struct mixin {
        // TODO(B): a == b, a != b.
    };
};

using equality = equality_with<std::equal_to<>{}>;

template <auto Cmp>
struct ordered_with {
    using family = ops::ordering;
    using needs = equality_with<strong_detail::equal_by<Cmp>{}>;

    template <typename S>
    struct mixin {
        // TODO(B): a <=> b, typ wyniku jak u Cmp.
    };
};

using ordered = ordered_with<std::compare_three_way{}>;

template <strong_detail::fixed_string Suffix = "">
struct printable {
    using family = ops::printing;

    template <typename S>
    struct mixin {
        // TODO(B): os << a (wartość, potem Suffix).
    };
};

template <auto H>
struct hashable_with {
    using family = ops::hashing;
    using needs = equality;

    template <typename S>
    struct mixin {
        // TODO(B): coś, z czego skorzysta std::hash<S> poniżej.
    };
};

using hashable = hashable_with<strong_detail::std_hash{}>;

template <typename Target, auto Conv = std::identity{}>
struct convertible_to {
    template <typename S>
    struct mixin {
        // TODO(B): explicit operator Target() const.
    };
};

template <typename Other, typename Result, auto Op = std::divides<>{}>
struct divisible_by {
    template <typename S>
    struct mixin {
        // TODO(B): a / o (bez o / a).
    };
};

// TODO(B): specjalizacja std::hash dla silnych typów z rodziną
// ops::hashing, np.:
// template <typename T, typename Tag, typename... Skills>
//     requires has_family_v<strong<T, Tag, Skills...>, ops::hashing>
// struct std::hash<strong<T, Tag, Skills...>> { ... };

#endif // STRONG_H
