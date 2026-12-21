// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <new>
#include <ranges>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Kite
{
    class ByteArray;
    class ByteArrayView;
    class String;
    class StringView;

    /// @brief Result of a single-cut split operation (`splitOnce` / `splitOnceAny`).
    template <typename T>
    struct SplitPair
    {
        T first{};
        T second{};
        bool found = false;

        explicit constexpr operator bool() const noexcept
        {
            return found;
        }

        template <std::size_t I>
        constexpr T& get() noexcept
        {
            static_assert(I < 2);
            if constexpr (I == 0)
                return first;
            else
                return second;
        }

        template <std::size_t I>
        constexpr const T& get() const noexcept
        {
            static_assert(I < 2);
            if constexpr (I == 0)
                return first;
            else
                return second;
        }
    };

} // namespace Kite

namespace std
{
    template <typename T>
    struct tuple_size<Kite::SplitPair<T>> : integral_constant<size_t, 2> {};

    template <size_t I, typename T>
    struct tuple_element<I, Kite::SplitPair<T>>
    {
        static_assert(I < 2);
        using type = T;
    };
} // namespace std

namespace Kite
{
    namespace Detail
    {
        template <typename T>
        struct TextViewExtractor
        {
            static constexpr bool supported = false;
        };

        template <>
        struct TextViewExtractor<std::string>
        {
            static constexpr bool supported = true;
            static std::string_view view(const std::string& v) noexcept { return v; }
        };

        template <>
        struct TextViewExtractor<std::string_view>
        {
            static constexpr bool supported = true;
            static constexpr std::string_view view(std::string_view v) noexcept { return v; }
        };

        template <>
        struct TextViewExtractor<const char*>
        {
            static constexpr bool supported = true;
            static constexpr std::string_view view(const char* v) noexcept
            {
                return v ? std::string_view(v) : std::string_view{};
            }
        };

        template <>
        struct TextViewExtractor<char*>
        {
            static constexpr bool supported = true;
            static constexpr std::string_view view(const char* v) noexcept
            {
                return v ? std::string_view(v) : std::string_view{};
            }
        };

        template <typename T>
        inline constexpr bool is_kite_transparent_key_v =
            std::is_same_v<std::remove_cvref_t<T>, String> ||
            std::is_same_v<std::remove_cvref_t<T>, StringView> ||
            std::is_same_v<std::remove_cvref_t<T>, ByteArray> ||
            std::is_same_v<std::remove_cvref_t<T>, ByteArrayView>;

        template <typename T>
        inline constexpr bool is_text_lookup_arg_v =
            TextViewExtractor<std::decay_t<T>>::supported;

        template <typename T>
        constexpr std::string_view extractTextView(const T& value) noexcept
        {
            return TextViewExtractor<std::decay_t<T>>::view(value);
        }

        template <typename T>
        inline constexpr bool is_safe_cmp_int_v =
            std::integral<std::remove_cvref_t<T>> &&
            !std::same_as<std::remove_cvref_t<T>, bool> &&
            !std::same_as<std::remove_cvref_t<T>, char> &&
            !std::same_as<std::remove_cvref_t<T>, signed char> &&
            !std::same_as<std::remove_cvref_t<T>, unsigned char> &&
            !std::same_as<std::remove_cvref_t<T>, wchar_t> &&
            !std::same_as<std::remove_cvref_t<T>, char8_t> &&
            !std::same_as<std::remove_cvref_t<T>, char16_t> &&
            !std::same_as<std::remove_cvref_t<T>, char32_t>;

        template <typename A, typename B>
        constexpr bool queryEq(const A& a, const B& b)
        {
            if constexpr (is_safe_cmp_int_v<A> && is_safe_cmp_int_v<B>)
                return std::cmp_equal(a, b);
            else
                return a == b;
        }

        template <typename A, typename B>
        constexpr bool queryNe(const A& a, const B& b)
        {
            if constexpr (is_safe_cmp_int_v<A> && is_safe_cmp_int_v<B>)
                return std::cmp_not_equal(a, b);
            else
                return a != b;
        }

        template <typename A, typename B>
        constexpr bool queryLt(const A& a, const B& b)
        {
            if constexpr (is_safe_cmp_int_v<A> && is_safe_cmp_int_v<B>)
                return std::cmp_less(a, b);
            else
                return a < b;
        }

        template <typename A, typename B>
        constexpr bool queryLe(const A& a, const B& b)
        {
            if constexpr (is_safe_cmp_int_v<A> && is_safe_cmp_int_v<B>)
                return std::cmp_less_equal(a, b);
            else
                return a <= b;
        }

        template <typename A, typename B>
        constexpr bool queryGt(const A& a, const B& b)
        {
            if constexpr (is_safe_cmp_int_v<A> && is_safe_cmp_int_v<B>)
                return std::cmp_greater(a, b);
            else
                return a > b;
        }

        template <typename A, typename B>
        constexpr bool queryGe(const A& a, const B& b)
        {
            if constexpr (is_safe_cmp_int_v<A> && is_safe_cmp_int_v<B>)
                return std::cmp_greater_equal(a, b);
            else
                return a >= b;
        }

        template <typename Fn>
        struct QueryPred
        {
            Fn fn;

            template <typename T>
            constexpr bool operator()(const T& item) const
            {
                return static_cast<bool>(fn(item));
            }
        };

        template <typename Fn>
        constexpr QueryPred<std::decay_t<Fn>> makeQueryPred(Fn&& fn)
        {
            return QueryPred<std::decay_t<Fn>>{std::forward<Fn>(fn)};
        }

        template <typename L, typename R>
        constexpr auto operator&&(QueryPred<L> lhs, QueryPred<R> rhs)
        {
            return makeQueryPred([lhs = std::move(lhs), rhs = std::move(rhs)](const auto& item) -> bool
                                 { return lhs(item) && rhs(item); });
        }

        template <typename L, typename R>
        constexpr auto operator||(QueryPred<L> lhs, QueryPred<R> rhs)
        {
            return makeQueryPred([lhs = std::move(lhs), rhs = std::move(rhs)](const auto& item) -> bool
                                 { return lhs(item) || rhs(item); });
        }

        template <typename Fn>
        struct QueryProj;

        template <typename L, typename Fn>
        constexpr auto operator&&(QueryPred<L> lhs, QueryProj<Fn> rhs)
        {
            return makeQueryPred([lhs = std::move(lhs), rhs = std::move(rhs)](const auto& item) -> bool
                                 { return lhs(item) && static_cast<bool>(rhs(item)); });
        }

        template <typename L, typename Fn>
        constexpr auto operator||(QueryPred<L> lhs, QueryProj<Fn> rhs)
        {
            return makeQueryPred([lhs = std::move(lhs), rhs = std::move(rhs)](const auto& item) -> bool
                                 { return lhs(item) || static_cast<bool>(rhs(item)); });
        }

        template <typename T>
        constexpr decltype(auto) unwrapQueryItem(const T& val) noexcept
        {
            if constexpr (std::is_pointer_v<std::remove_cvref_t<T>>)
                return *val;
            else if constexpr (requires { val.get(); *val; })
                return *val;
            else
                return (val);
        }

        template <typename P>
        constexpr auto operator!(QueryPred<P> pred)
        {
            return makeQueryPred([pred = std::move(pred)](const auto& item) -> bool
                                 { return !pred(item); });
        }

        template <typename Fn>
        struct QueryProj
        {
            Fn fn;

            constexpr explicit QueryProj(Fn f) : fn(std::move(f)) {}

            template <typename T>
                requires std::invocable<const Fn&, const T&>
            constexpr decltype(auto) operator()(const T& item) const
            {
                return fn(item);
            }

            constexpr auto operator!() const
            {
                return makeQueryPred([fn = fn](const auto& item) -> bool { return !static_cast<bool>(fn(item)); });
            }

            template <typename R>
            constexpr auto operator&&(QueryPred<R> rhs) const
            {
                return makeQueryPred([fn = fn, rhs = std::move(rhs)](const auto& item) -> bool
                                     { return static_cast<bool>(fn(item)) && rhs(item); });
            }

            template <typename R>
            constexpr auto operator||(QueryPred<R> rhs) const
            {
                return makeQueryPred([fn = fn, rhs = std::move(rhs)](const auto& item) -> bool
                                     { return static_cast<bool>(fn(item)) || rhs(item); });
            }

            template <typename Fn2>
            constexpr auto operator&&(QueryProj<Fn2> rhs) const
            {
                return makeQueryPred([fn = fn, rhs = std::move(rhs)](const auto& item) -> bool
                                     { return static_cast<bool>(fn(item)) && static_cast<bool>(rhs(item)); });
            }

            template <typename Fn2>
            constexpr auto operator||(QueryProj<Fn2> rhs) const
            {
                return makeQueryPred([fn = fn, rhs = std::move(rhs)](const auto& item) -> bool
                                     { return static_cast<bool>(fn(item)) || static_cast<bool>(rhs(item)); });
            }

            template <typename Step>
            constexpr auto chain(Step step) const
            {
                auto next = [fn = fn, step = std::move(step)](const auto& item) -> decltype(auto) {
                    return step(unwrapQueryItem(fn(item)));
                };
                return QueryProj<decltype(next)>{std::move(next)};
            }

            constexpr auto trimmed() const { return chain([](const auto& x) { return x.trimmed(); }); }
            constexpr auto left(std::size_t n) const { return chain([n](const auto& x) { return x.left(n); }); }
            constexpr auto right(std::size_t n) const { return chain([n](const auto& x) { return x.right(n); }); }
            constexpr auto first(std::size_t n) const { return chain([n](const auto& x) { return x.first(n); }); }
            constexpr auto last(std::size_t n) const { return chain([n](const auto& x) { return x.last(n); }); }
            constexpr auto mid(std::size_t pos, std::size_t len = static_cast<std::size_t>(-1)) const
            {
                return chain([pos, len](const auto& x) { return x.mid(pos, len); });
            }
            constexpr auto split(char sep, int behavior = 0) const
            {
                return chain([sep, behavior](const auto& x) {
                    using T = std::remove_cvref_t<decltype(x)>;
                    if constexpr (requires { typename T::SplitBehavior; })
                        return x.split(sep, static_cast<typename T::SplitBehavior>(behavior));
                    else
                        return x.split(sep);
                });
            }
            template <typename Sep>
            constexpr auto splitOnce(Sep sep) const
            {
                return chain([s = std::move(sep)](const auto& x) { return x.splitOnce(s); });
            }
            template <typename Chars>
            constexpr auto splitOnceAny(Chars chars) const
            {
                return chain([c = std::move(chars)](const auto& x) { return x.splitOnceAny(c); });
            }
            constexpr auto first() const
            {
                return chain([](const auto& x) {
                    using Elem = std::remove_cvref_t<decltype(x.first())>;
                    return x.isEmpty() ? Elem{} : x.first();
                });
            }
            constexpr auto last() const
            {
                return chain([](const auto& x) {
                    using Elem = std::remove_cvref_t<decltype(x.last())>;
                    return x.isEmpty() ? Elem{} : x.last();
                });
            }
            constexpr auto at(std::size_t idx) const
            {
                return chain([idx](const auto& x) {
                    using Elem = std::remove_cvref_t<decltype(x.at(idx))>;
                    return (idx >= static_cast<std::size_t>(x.size())) ? Elem{} : x.at(idx);
                });
            }
            template <typename S>
            constexpr auto startsWith(S prefix, int cs = 1) const
            {
                return chain([p = std::move(prefix), cs](const auto& x) {
                    using T = std::remove_cvref_t<decltype(x)>;
                    if constexpr (requires { typename T::CaseSensitivity; })
                        return x.startsWith(p, static_cast<typename T::CaseSensitivity>(cs));
                    else
                        return x.startsWith(p);
                });
            }
            template <typename S>
            constexpr auto endsWith(S suffix, int cs = 1) const
            {
                return chain([s = std::move(suffix), cs](const auto& x) {
                    using T = std::remove_cvref_t<decltype(x)>;
                    if constexpr (requires { typename T::CaseSensitivity; })
                        return x.endsWith(s, static_cast<typename T::CaseSensitivity>(cs));
                    else
                        return x.endsWith(s);
                });
            }
            template <typename S>
            constexpr auto contains(S needle, int cs = 1) const
            {
                return chain([n = std::move(needle), cs](const auto& x) {
                    using T = std::remove_cvref_t<decltype(x)>;
                    if constexpr (requires { typename T::CaseSensitivity; x.contains(n, static_cast<typename T::CaseSensitivity>(cs)); })
                        return x.contains(n, static_cast<typename T::CaseSensitivity>(cs));
                    else
                        return x.contains(n);
                });
            }
            template <typename S>
            constexpr auto matchesWildcard(S pattern, int cs = 1) const
            {
                return chain([pat = std::move(pattern), cs](const auto& x) {
                    using T = std::remove_cvref_t<decltype(x)>;
                    if constexpr (requires { typename T::CaseSensitivity; })
                        return x.matchesWildcard(pat, static_cast<typename T::CaseSensitivity>(cs));
                    else
                        return x.matchesWildcard(pat);
                });
            }
            constexpr auto isEmpty() const { return chain([](const auto& x) { return x.isEmpty(); }); }
            constexpr auto isBlank() const
            {
                return chain([](const auto& x) -> bool {
                    if constexpr (requires { x.isBlank(); })
                        return x.isBlank();
                    else
                        return x.trimmed().isEmpty();
                });
            }
            constexpr auto isLetter() const { return chain([](const auto& x) { return x.isLetter(); }); }
            constexpr auto isDigit() const { return chain([](const auto& x) { return x.isDigit(); }); }
            constexpr auto isAlphaNumeric() const { return chain([](const auto& x) { return x.isAlphaNumeric(); }); }
            constexpr auto isSpace() const { return chain([](const auto& x) { return x.isSpace(); }); }
            constexpr auto size() const { return chain([](const auto& x) { return x.size(); }); }
            constexpr auto toBool() const { return chain([](const auto& x) { return x.toBool(); }); }
            constexpr auto toBool(bool defaultValue) const
            {
                return chain([defaultValue](const auto& x) {
                    if constexpr (requires { x.toBool(defaultValue); }) return x.toBool(defaultValue);
                    else return x.toBool();
                });
            }
            constexpr auto toInt() const { return chain([](const auto& x) { return x.toInt(); }); }
            constexpr auto toInt(int arg) const
            {
                return chain([arg](const auto& x) {
                    if constexpr (requires { x.toInt(arg); }) return x.toInt(arg);
                    else return x.toInt();
                });
            }
            constexpr auto toLongLong() const { return chain([](const auto& x) { return x.toLongLong(); }); }
            template <typename T>
            constexpr auto toLongLong(T arg) const
            {
                return chain([arg](const auto& x) {
                    if constexpr (requires { x.toLongLong(arg); }) return x.toLongLong(arg);
                    else return x.toLongLong();
                });
            }
            constexpr auto toDouble() const { return chain([](const auto& x) { return x.toDouble(); }); }
            constexpr auto toDouble(double defaultValue) const
            {
                return chain([defaultValue](const auto& x) {
                    if constexpr (requires { x.toDouble(defaultValue); }) return x.toDouble(defaultValue);
                    else return x.toDouble();
                });
            }
            constexpr auto toString() const { return chain([](const auto& x) { return x.toString(); }); }
            template <typename T>
            constexpr auto toString(T defaultValue) const
            {
                return chain([d = std::move(defaultValue)](const auto& x) {
                    if constexpr (requires { x.toString(d); }) return x.toString(d);
                    else return x.toString();
                });
            }
            constexpr auto toDateTime() const;
            template <typename Fmt>
            constexpr auto toDateTime(Fmt format) const;
            constexpr auto toDate() const;
            template <typename Fmt>
            constexpr auto toDate(Fmt format) const;
            constexpr auto toTime() const;
            template <typename Fmt>
            constexpr auto toTime(Fmt format) const;
            template <typename Key>
            constexpr auto operator[](Key key) const
            {
                return chain([k = std::move(key)](const auto& x) -> decltype(auto) { return x[k]; });
            }
            template <typename Path>
            constexpr auto atPath(Path path) const
            {
                return chain([p = std::move(path)](const auto& x) -> decltype(auto) { return x.atPath(p); });
            }

            constexpr auto isFile() const { return chain([](const auto& x) { return x.isFile(); }); }
            constexpr auto isDir() const { return chain([](const auto& x) { return x.isDir(); }); }
            constexpr auto exists() const { return chain([](const auto& x) { return x.exists(); }); }
            constexpr auto suffix() const { return chain([](const auto& x) { return x.suffix(); }); }
            constexpr auto fileName() const { return chain([](const auto& x) { return x.fileName(); }); }
            constexpr auto lastModified() const { return chain([](const auto& x) { return x.lastModified(); }); }
            constexpr auto birthTime() const { return chain([](const auto& x) { return x.birthTime(); }); }
            constexpr auto lastRead() const { return chain([](const auto& x) { return x.lastRead(); }); }

            constexpr auto isValid() const { return chain([](const auto& x) { return x.isValid(); }); }
            constexpr auto isToday() const { return chain([](const auto& x) { return x.isToday(); }); }
            constexpr auto year() const { return chain([](const auto& x) { return x.year(); }); }
            constexpr auto month() const { return chain([](const auto& x) { return x.month(); }); }
            constexpr auto day() const { return chain([](const auto& x) { return x.day(); }); }
            constexpr auto dayOfWeek() const { return chain([](const auto& x) { return x.dayOfWeek(); }); }
            constexpr auto dayOfYear() const { return chain([](const auto& x) { return x.dayOfYear(); }); }
            constexpr auto hour() const { return chain([](const auto& x) { return x.hour(); }); }
            constexpr auto minute() const { return chain([](const auto& x) { return x.minute(); }); }
            constexpr auto second() const { return chain([](const auto& x) { return x.second(); }); }
            constexpr auto msec() const { return chain([](const auto& x) { return x.msec(); }); }
            template <typename Other>
            constexpr auto daysTo(Other other) const { return chain([o = std::move(other)](const auto& x) { return x.daysTo(o); }); }
            template <typename Other>
            constexpr auto secsTo(Other other) const { return chain([o = std::move(other)](const auto& x) { return x.secsTo(o); }); }
            template <typename Other>
            constexpr auto msecsTo(Other other) const { return chain([o = std::move(other)](const auto& x) { return x.msecsTo(o); }); }

            constexpr auto isObject() const { return chain([](const auto& x) { return x.isObject(); }); }
            constexpr auto isArray() const { return chain([](const auto& x) { return x.isArray(); }); }
            constexpr auto isNull() const { return chain([](const auto& x) { return x.isNull(); }); }
            constexpr auto isString() const { return chain([](const auto& x) { return x.isString(); }); }
            constexpr auto isNumber() const { return chain([](const auto& x) { return x.isNumber(); }); }
            constexpr auto isBool() const { return chain([](const auto& x) { return x.isBool(); }); }

            constexpr auto id() const { return chain([](const auto& x) { return x.id(); }); }
            constexpr auto path() const { return chain([](const auto& x) { return x.path(); }); }
            constexpr auto name() const { return chain([](const auto& x) { return x.name(); }); }
            constexpr auto compressedSize() const { return chain([](const auto& x) { return x.compressedSize(); }); }
            constexpr auto interval() const { return chain([](const auto& x) { return x.interval(); }); }
            constexpr auto isRunning() const { return chain([](const auto& x) { return x.isRunning(); }); }
            constexpr auto isFinished() const { return chain([](const auto& x) { return x.isFinished(); }); }
            constexpr auto isInterruptionRequested() const { return chain([](const auto& x) { return x.isInterruptionRequested(); }); }

            template <typename V>
            constexpr auto operator==(V rhs) const
            {
                return makeQueryPred([fn = fn, rhs = std::move(rhs)](const auto& item)
                                     requires requires(const Fn& f, const decltype(item)& x, const V& v) { f(x) == v; }
                                     { return Detail::queryEq(fn(item), rhs); });
            }

            template <typename V>
            constexpr auto operator!=(V rhs) const
            {
                return makeQueryPred([fn = fn, rhs = std::move(rhs)](const auto& item)
                                     requires requires(const Fn& f, const decltype(item)& x, const V& v) { f(x) != v; }
                                     { return Detail::queryNe(fn(item), rhs); });
            }

            template <typename V>
            constexpr auto operator<(V rhs) const
            {
                return makeQueryPred([fn = fn, rhs = std::move(rhs)](const auto& item)
                                     requires requires(const Fn& f, const decltype(item)& x, const V& v) { f(x) < v; }
                                     { return Detail::queryLt(fn(item), rhs); });
            }

            template <typename V>
            constexpr auto operator<=(V rhs) const
            {
                return makeQueryPred([fn = fn, rhs = std::move(rhs)](const auto& item)
                                     requires requires(const Fn& f, const decltype(item)& x, const V& v) { f(x) <= v; }
                                     { return Detail::queryLe(fn(item), rhs); });
            }

            template <typename V>
            constexpr auto operator>(V rhs) const
            {
                return makeQueryPred([fn = fn, rhs = std::move(rhs)](const auto& item)
                                     requires requires(const Fn& f, const decltype(item)& x, const V& v) { f(x) > v; }
                                     { return Detail::queryGt(fn(item), rhs); });
            }

            template <typename V>
            constexpr auto operator>=(V rhs) const
            {
                return makeQueryPred([fn = fn, rhs = std::move(rhs)](const auto& item)
                                     requires requires(const Fn& f, const decltype(item)& x, const V& v) { f(x) >= v; }
                                     { return Detail::queryGe(fn(item), rhs); });
            }

            template <typename Lo, typename Hi>
            constexpr auto between(Lo lo, Hi hi) const
            {
                return makeQueryPred([fn = fn, lo = std::move(lo), hi = std::move(hi)](const auto& item)
                                     requires requires(const Fn& f, const decltype(item)& x, const Lo& a, const Hi& b) {
                                         f(x) >= a && f(x) <= b;
                                     }
                                     {
                                         const auto& val = fn(item);
                                         return Detail::queryGe(val, lo) && Detail::queryLe(val, hi);
                                     });
            }

            template <typename... Vs>
            constexpr auto in(Vs... values) const
            {
                return makeQueryPred([fn = fn, tup = std::make_tuple(std::move(values)...)](const auto& item)
                                     requires std::invocable<const Fn&, decltype(item)>
                                     {
                                         const auto& val = fn(item);
                                         return std::apply([&val](const auto&... elems) { return (Detail::queryEq(val, elems) || ...); }, tup);
                                     });
            }

            template <typename V>
            constexpr auto operator+(V rhs) const
            {
                return chain([rhs = std::move(rhs)](const auto& val)
                             requires requires(const decltype(val)& a, const V& b) { a + b; }
                             { return val + rhs; });
            }

            template <typename V>
            constexpr auto operator-(V rhs) const
            {
                return chain([rhs = std::move(rhs)](const auto& val)
                             requires requires(const decltype(val)& a, const V& b) { a - b; }
                             { return val - rhs; });
            }

            template <typename V>
            constexpr auto operator*(V rhs) const
            {
                return chain([rhs = std::move(rhs)](const auto& val)
                             requires requires(const decltype(val)& a, const V& b) { a * b; }
                             { return val * rhs; });
            }

            template <typename V>
            constexpr auto operator/(V rhs) const
            {
                return chain([rhs = std::move(rhs)](const auto& val)
                             requires requires(const decltype(val)& a, const V& b) { a / b; }
                             { return val / rhs; });
            }
        };

        template <typename Fn>
        constexpr QueryProj<std::decay_t<Fn>> makeQueryProj(Fn&& fn)
        {
            return QueryProj<std::decay_t<Fn>>{std::forward<Fn>(fn)};
        }

        struct PairKeyFn
        {
            template <typename PairLike>
                requires requires(const PairLike& p) { p.first; }
            constexpr const auto& operator()(const PairLike& p) const noexcept
            {
                return p.first;
            }
        };

        struct PairValueFn
        {
            template <typename PairLike>
                requires requires(const PairLike& p) { p.second; }
            constexpr const auto& operator()(const PairLike& p) const noexcept
            {
                return p.second;
            }
        };

        inline std::size_t& currentQueryIndexSlot() noexcept
        {
            static thread_local std::size_t idx = 0;
            return idx;
        }

        struct QueryIndexScope
        {
            std::size_t prev;
            explicit QueryIndexScope(std::size_t next = 0) noexcept : prev(currentQueryIndexSlot())
            {
                currentQueryIndexSlot() = next;
            }
            ~QueryIndexScope() noexcept
            {
                currentQueryIndexSlot() = prev;
            }
        };

        inline std::size_t& currentQueryTotalSlot() noexcept
        {
            thread_local std::size_t total = 0;
            return total;
        }

        struct QueryTotalScope
        {
            std::size_t prev;
            explicit QueryTotalScope(std::size_t next = 0) noexcept : prev(currentQueryTotalSlot())
            {
                currentQueryTotalSlot() = next;
            }
            ~QueryTotalScope() noexcept
            {
                currentQueryTotalSlot() = prev;
            }
        };

        struct ItemIndexFn
        {
            template <typename T>
            constexpr std::size_t operator()(const T&) const noexcept
            {
                return currentQueryIndexSlot();
            }
        };

        struct ItemTotalFn
        {
            template <typename T>
            constexpr std::size_t operator()(const T&) const noexcept
            {
                return currentQueryTotalSlot();
            }
        };

        template <typename Arg, typename ItemT>
        constexpr decltype(auto) evalQueryArg(const Arg& arg, const ItemT& item)
        {
            if constexpr (requires { arg(item); })
                return arg(item);
            else
                return (arg);
        }

        template <typename T>
        inline constexpr bool is_query_pred_v = false;

        template <typename Fn>
        inline constexpr bool is_query_pred_v<QueryPred<Fn>> = true;

        template <typename K>
        struct TransparentLess
        {
            using is_transparent = void;

            template <typename L, typename R>
                requires(!is_query_pred_v<std::remove_cvref_t<L>> && !is_query_pred_v<std::remove_cvref_t<R>>)
            constexpr bool operator()(const L& lhs, const R& rhs) const
            {
                if constexpr (is_kite_transparent_key_v<K> && is_text_lookup_arg_v<L> && is_text_lookup_arg_v<R>)
                    return extractTextView(lhs) < extractTextView(rhs);
                else if constexpr (requires { std::less<>{}(lhs, rhs); })
                    return std::less<>{}(lhs, rhs);
                else
                    return false;
            }
        };

        template <typename K>
        struct TransparentEqual
        {
            using is_transparent = void;

            template <typename L, typename R>
                requires(!is_query_pred_v<std::remove_cvref_t<L>> && !is_query_pred_v<std::remove_cvref_t<R>>)
            constexpr bool operator()(const L& lhs, const R& rhs) const
            {
                if constexpr (is_kite_transparent_key_v<K> && is_text_lookup_arg_v<L> && is_text_lookup_arg_v<R>)
                    return extractTextView(lhs) == extractTextView(rhs);
                else if constexpr (requires { std::equal_to<>{}(lhs, rhs); })
                    return std::equal_to<>{}(lhs, rhs);
                else
                    return false;
            }
        };

        template <typename K>
        struct TransparentHash
        {
            using is_transparent = void;

            template <typename T>
            std::size_t operator()(const T& value) const noexcept
            {
                if constexpr (is_kite_transparent_key_v<K> && is_text_lookup_arg_v<T>)
                    return std::hash<std::string_view>{}(extractTextView(value));
                else
                    return std::hash<std::remove_cvref_t<T>>{}(value);
            }
        };
    } // namespace Detail

    using uint = unsigned int;
    using sizetype = std::size_t;

    using int8 = std::int8_t;
    using uint8 = std::uint8_t;
    using int16 = std::int16_t;
    using uint16 = std::uint16_t;
    using int32 = std::int32_t;
    using uint32 = std::uint32_t;
    using int64 = std::int64_t;
    using uint64 = std::uint64_t;

    enum CaseSensitivity
    {
        CaseInsensitive = 0,
        CaseSensitive = 1
    };

    enum SplitBehavior
    {
        KeepEmptyParts = 0,
        SkipEmptyParts = 1
    };

    template <typename T1, typename T2> using Pair = std::pair<T1, T2>;

    template <typename T1, typename T2>
    constexpr Pair<std::decay_t<T1>, std::decay_t<T2>> makePair(T1&& first, T2&& second)
    {
        return std::make_pair(std::forward<T1>(first), std::forward<T2>(second));
    }

    template <typename... Ts>
    using Tuple = std::tuple<Ts...>;

    template <typename... Ts>
    constexpr auto makeTuple(Ts&&... args)
    {
        return std::make_tuple(std::forward<Ts>(args)...);
    }

    template <typename T, std::size_t N> class Array
    {
    public:
        std::array<T, N> m_data{};

        using value_type = T;
        using size_type = std::size_t;
        using difference_type = std::ptrdiff_t;
        using iterator = typename std::array<T, N>::iterator;
        using const_iterator = typename std::array<T, N>::const_iterator;

        constexpr size_type size() const noexcept
        {
            return N;
        }

        constexpr size_type length() const noexcept
        {
            return N;
        }

        constexpr int count() const noexcept
        {
            return static_cast<int>(N);
        }

        constexpr bool isEmpty() const noexcept
        {
            return N == 0;
        }

        constexpr bool empty() const noexcept
        {
            return N == 0;
        }

        constexpr T* data() noexcept
        {
            return m_data.data();
        }

        constexpr const T* data() const noexcept
        {
            return m_data.data();
        }

        constexpr const T* constData() const noexcept
        {
            return m_data.data();
        }

        static constexpr Array fromStdArray(const std::array<T, N>& values) noexcept
        {
            return Array{values};
        }

        constexpr const std::array<T, N>& toStdArray() const noexcept
        {
            return m_data;
        }

        constexpr std::array<T, N>& toStdArray() noexcept
        {
            return m_data;
        }

        constexpr std::span<const T, N> toStdSpan() const noexcept
        {
            return std::span<const T, N>(m_data);
        }

        constexpr std::span<T, N> toStdSpan() noexcept
        {
            return std::span<T, N>(m_data);
        }

        constexpr std::span<const T, N> asSpan() const noexcept
        {
            return std::span<const T, N>(m_data);
        }

        constexpr std::span<T, N> asSpan() noexcept
        {
            return std::span<T, N>(m_data);
        }

        constexpr std::span<const T> subspan(size_type pos, size_type count = static_cast<size_type>(-1)) const noexcept
        {
            if (pos >= N)
                return {};
            const size_type len = (count == static_cast<size_type>(-1)) ? (N - pos) : std::min(count, N - pos);
            return std::span<const T>(m_data.data() + pos, len);
        }

        constexpr std::span<T> subspan(size_type pos, size_type count = static_cast<size_type>(-1)) noexcept
        {
            if (pos >= N)
                return {};
            const size_type len = (count == static_cast<size_type>(-1)) ? (N - pos) : std::min(count, N - pos);
            return std::span<T>(m_data.data() + pos, len);
        }

        constexpr T& operator[](size_type index) noexcept
        {
            return m_data[index];
        }

        constexpr const T& operator[](size_type index) const noexcept
        {
            return m_data[index];
        }

        constexpr T& at(size_type index)
        {
            return m_data.at(index);
        }

        constexpr const T& at(size_type index) const
        {
            return m_data.at(index);
        }

        constexpr T value(size_type index, const T& defaultValue = T{}) const
        {
            return (index < N) ? m_data[index] : defaultValue;
        }

        constexpr T& first() noexcept
        {
            return m_data.front();
        }

        constexpr const T& first() const noexcept
        {
            return m_data.front();
        }

        constexpr T& last() noexcept
        {
            return m_data.back();
        }

        constexpr const T& last() const noexcept
        {
            return m_data.back();
        }

        constexpr T& front() noexcept
        {
            return m_data.front();
        }

        constexpr const T& front() const noexcept
        {
            return m_data.front();
        }

        constexpr T& back() noexcept
        {
            return m_data.back();
        }

        constexpr const T& back() const noexcept
        {
            return m_data.back();
        }

        constexpr void fill(const T& value)
        {
            m_data.fill(value);
        }

        constexpr iterator begin() noexcept
        {
            return m_data.begin();
        }

        constexpr iterator end() noexcept
        {
            return m_data.end();
        }

        constexpr const_iterator begin() const noexcept
        {
            return m_data.begin();
        }

        constexpr const_iterator end() const noexcept
        {
            return m_data.end();
        }

        constexpr bool operator==(const Array& other) const noexcept
        {
            return m_data == other.m_data;
        }

        constexpr bool operator!=(const Array& other) const noexcept
        {
            return m_data != other.m_data;
        }

        constexpr bool operator<(const Array& other) const noexcept
        {
            return m_data < other.m_data;
        }

        constexpr bool operator<=(const Array& other) const noexcept
        {
            return m_data <= other.m_data;
        }

        constexpr bool operator>(const Array& other) const noexcept
        {
            return m_data > other.m_data;
        }

        constexpr bool operator>=(const Array& other) const noexcept
        {
            return m_data >= other.m_data;
        }
    };

    /// @brief Dynamic contiguous array with Qt-style helpers and std::span interoperability.
    ///
    /// @code
    /// List<int> nums = {10, 20, 30};
    /// nums.append(40);
    /// nums.removeIf([](int n) { return n < 20; });
    /// @endcode
    template <typename T> class List
    {
    private:
        std::vector<T> m_data;

    public:
        using value_type = T;
        using size_type = std::size_t;
        using difference_type = std::ptrdiff_t;
        using iterator = typename std::vector<T>::iterator;
        using const_iterator = typename std::vector<T>::const_iterator;

        static constexpr size_type npos = static_cast<size_type>(-1);

        List() = default;

        explicit List(size_type count) : m_data(count) {}

        List(size_type count, const T& value) : m_data(count, value) {}

        List(std::initializer_list<T> values) : m_data(values) {}

        List(const std::vector<T>& values) : m_data(values) {}

        List(std::vector<T>&& values) noexcept : m_data(std::move(values)) {}

        explicit List(std::span<const T> values) : m_data(values.begin(), values.end()) {}

        template <typename InputIt> List(InputIt firstIt, InputIt lastIt) : m_data(firstIt, lastIt) {}

        const std::vector<T>& toStdVector() const noexcept
        {
            return m_data;
        }

        std::vector<T> takeStdVector() noexcept
        {
            return std::move(m_data);
        }

        std::span<const T> toStdSpan() const noexcept
        {
            return m_data;
        }

        std::span<T> toStdSpan() noexcept
        {
            return m_data;
        }

        std::span<const T> asSpan() const noexcept
        {
            return m_data;
        }

        std::span<T> asSpan() noexcept
        {
            return m_data;
        }

        size_type size() const noexcept
        {
            return m_data.size();
        }

        size_type length() const noexcept
        {
            return m_data.size();
        }

        int count() const noexcept
        {
            return static_cast<int>(m_data.size());
        }

        bool isEmpty() const noexcept
        {
            return m_data.empty();
        }

        bool empty() const noexcept
        {
            return m_data.empty();
        }

        void clear() noexcept
        {
            m_data.clear();
        }

        void reserve(size_type capacity)
        {
            m_data.reserve(capacity);
        }

        size_type capacity() const noexcept
        {
            return m_data.capacity();
        }

        void resize(size_type newSize)
        {
            m_data.resize(newSize);
        }

        void resize(size_type newSize, const T& value)
        {
            m_data.resize(newSize, value);
        }

        void assign(size_type count, const T& value)
        {
            m_data.assign(count, value);
        }

        T* data() noexcept
        {
            return m_data.data();
        }

        const T* data() const noexcept
        {
            return m_data.data();
        }

        const T* constData() const noexcept
        {
            return m_data.data();
        }

        void append(const T& value)
        {
            m_data.push_back(value);
        }

        void append(T&& value)
        {
            m_data.push_back(std::move(value));
        }

        template <typename U>
            requires std::derived_from<std::remove_cvref_t<U>, List<T>>
        void append(U&& other)
        {
            m_data.insert(m_data.end(), other.m_data.begin(), other.m_data.end());
        }

        void push_back(const T& value)
        {
            m_data.push_back(value);
        }

        void push_back(T&& value)
        {
            m_data.push_back(std::move(value));
        }

        template <typename... Args> T& emplace_back(Args&&... args)
        {
            return m_data.emplace_back(std::forward<Args>(args)...);
        }

        void prepend(const T& value)
        {
            m_data.insert(m_data.begin(), value);
        }

        void prepend(T&& value)
        {
            m_data.insert(m_data.begin(), std::move(value));
        }

        void insert(size_type index, const T& value)
        {
            if (index > m_data.size())
                throw std::out_of_range("List::insert");
            m_data.insert(m_data.begin() + static_cast<difference_type>(index), value);
        }

        void insert(size_type index, T&& value)
        {
            if (index > m_data.size())
                throw std::out_of_range("List::insert");
            m_data.insert(m_data.begin() + static_cast<difference_type>(index), std::move(value));
        }

        iterator insert(const_iterator pos, const T& value)
        {
            return m_data.insert(pos, value);
        }

        iterator insert(const_iterator pos, T&& value)
        {
            return m_data.insert(pos, std::move(value));
        }

        iterator insert(const_iterator pos, size_type count, const T& value)
        {
            return m_data.insert(pos, count, value);
        }

        iterator insert(const_iterator pos, std::initializer_list<T> values)
        {
            return m_data.insert(pos, values);
        }

        template <typename InputIt> iterator insert(const_iterator pos, InputIt firstIt, InputIt lastIt)
        {
            return m_data.insert(pos, firstIt, lastIt);
        }

        void removeAt(size_type index)
        {
            if (index >= m_data.size())
                throw std::out_of_range("List::removeAt");
            m_data.erase(m_data.begin() + static_cast<difference_type>(index));
        }

        void removeFirst()
        {
            if (!m_data.empty())
                m_data.erase(m_data.begin());
        }

        void removeLast()
        {
            if (!m_data.empty())
                m_data.pop_back();
        }

        void pop_back()
        {
            if (!m_data.empty())
                m_data.pop_back();
        }

        T takeAt(size_type index)
        {
            if (index >= m_data.size())
                throw std::out_of_range("List::takeAt");
            T item = std::move(m_data[index]);
            m_data.erase(m_data.begin() + static_cast<difference_type>(index));
            return item;
        }

        T takeFirst()
        {
            return takeAt(0);
        }

        T takeLast()
        {
            if (m_data.empty())
                throw std::out_of_range("List::takeLast");
            T item = std::move(m_data.back());
            m_data.pop_back();
            return item;
        }

        iterator erase(const_iterator pos)
        {
            return m_data.erase(pos);
        }

        iterator erase(const_iterator firstIt, const_iterator lastIt)
        {
            return m_data.erase(firstIt, lastIt);
        }

        template <typename Pred> size_type removeIf(Pred pred)
        {
            const auto oldSize = m_data.size();
            m_data.erase(std::remove_if(m_data.begin(), m_data.end(), std::move(pred)), m_data.end());
            return oldSize - m_data.size();
        }

        T& operator[](size_type index) noexcept
        {
            return m_data[index];
        }

        const T& operator[](size_type index) const noexcept
        {
            return m_data[index];
        }

        T& at(size_type index)
        {
            if (index >= m_data.size())
                throw std::out_of_range("List::at");
            return m_data[index];
        }

        const T& at(size_type index) const
        {
            if (index >= m_data.size())
                throw std::out_of_range("List::at");
            return m_data[index];
        }

        T& first()
        {
            if (m_data.empty())
                throw std::out_of_range("List::first");
            return m_data.front();
        }

        const T& first() const
        {
            if (m_data.empty())
                throw std::out_of_range("List::first");
            return m_data.front();
        }

        T& last()
        {
            if (m_data.empty())
                throw std::out_of_range("List::last");
            return m_data.back();
        }

        const T& last() const
        {
            if (m_data.empty())
                throw std::out_of_range("List::last");
            return m_data.back();
        }

        T& front()
        {
            return first();
        }

        const T& front() const
        {
            return first();
        }

        T& back()
        {
            return last();
        }

        const T& back() const
        {
            return last();
        }

        T value(size_type index, const T& defaultValue = T{}) const
        {
            return (index < m_data.size()) ? m_data[index] : defaultValue;
        }

        bool startsWith(const T& needle) const
        {
            return !m_data.empty() && m_data.front() == needle;
        }

        bool endsWith(const T& needle) const
        {
            return !m_data.empty() && m_data.back() == needle;
        }

        void move(size_type from, size_type to)
        {
            if (from >= m_data.size() || to >= m_data.size())
                throw std::out_of_range("List::move");
            if (from == to)
                return;
            T item = std::move(m_data[from]);
            m_data.erase(m_data.begin() + static_cast<difference_type>(from));
            m_data.insert(m_data.begin() + static_cast<difference_type>(to), std::move(item));
        }

        void swapItemsAt(size_type i, size_type j)
        {
            if (i >= m_data.size() || j >= m_data.size())
                throw std::out_of_range("List::swapItemsAt");
            if (i != j)
                std::swap(m_data[i], m_data[j]);
        }

        List<T>& fill(const T& value, size_type count = npos)
        {
            if (count != npos)
                m_data.resize(count);
            std::fill(m_data.begin(), m_data.end(), value);
            return *this;
        }

        bool contains(const T& needle) const
        {
            return std::find(m_data.begin(), m_data.end(), needle) != m_data.end();
        }

        size_type indexOf(const T& needle, size_type from = 0) const
        {
            if (from >= m_data.size())
                return npos;
            const auto it = std::find(m_data.begin() + static_cast<difference_type>(from), m_data.end(), needle);
            return (it == m_data.end()) ? npos : static_cast<size_type>(it - m_data.begin());
        }

        size_type lastIndexOf(const T& needle) const
        {
            for (size_type i = m_data.size(); i > 0; --i)
                if (m_data[i - 1] == needle)
                    return i - 1;
            return npos;
        }

        bool removeOne(const T& needle)
        {
            const auto it = std::find(m_data.begin(), m_data.end(), needle);
            if (it == m_data.end())
                return false;
            m_data.erase(it);
            return true;
        }

        size_type removeAll(const T& needle)
        {
            const auto oldSize = m_data.size();
            m_data.erase(std::remove(m_data.begin(), m_data.end(), needle), m_data.end());
            return oldSize - m_data.size();
        }

        List<T> sliced(size_type pos, size_type count = npos) const
        {
            if (pos >= m_data.size())
                return {};
            const size_type len = (count == npos) ? (m_data.size() - pos) : std::min(count, m_data.size() - pos);
            return List<T>(
                m_data.begin() + static_cast<difference_type>(pos),
                m_data.begin() + static_cast<difference_type>(pos + len)
            );
        }

        List<T> mid(size_type pos, size_type count = npos) const
        {
            return sliced(pos, count);
        }

        std::span<const T> subspan(size_type pos, size_type count = npos) const noexcept
        {
            if (pos >= m_data.size())
                return {};
            const size_type len = (count == npos) ? (m_data.size() - pos) : std::min(count, m_data.size() - pos);
            return std::span<const T>(m_data.data() + pos, len);
        }

        std::span<T> subspan(size_type pos, size_type count = npos) noexcept
        {
            if (pos >= m_data.size())
                return {};
            const size_type len = (count == npos) ? (m_data.size() - pos) : std::min(count, m_data.size() - pos);
            return std::span<T>(m_data.data() + pos, len);
        }

        List<T>& operator<<(const T& value)
        {
            append(value);
            return *this;
        }

        List<T>& operator<<(T&& value)
        {
            append(std::move(value));
            return *this;
        }

        List<T>& operator+=(const T& value)
        {
            append(value);
            return *this;
        }

        List<T>& operator+=(T&& value)
        {
            append(std::move(value));
            return *this;
        }

        List<T>& operator+=(const List<T>& other)
        {
            append(other);
            return *this;
        }

        List<T> operator+(const List<T>& other) const
        {
            List<T> copy = *this;
            copy.append(other);
            return copy;
        }

        iterator begin() noexcept
        {
            return m_data.begin();
        }

        iterator end() noexcept
        {
            return m_data.end();
        }

        const_iterator begin() const noexcept
        {
            return m_data.begin();
        }

        const_iterator end() const noexcept
        {
            return m_data.end();
        }

        auto rbegin() noexcept
        {
            return m_data.rbegin();
        }

        auto rend() noexcept
        {
            return m_data.rend();
        }

        auto rbegin() const noexcept
        {
            return m_data.rbegin();
        }

        auto rend() const noexcept
        {
            return m_data.rend();
        }

        bool operator==(const List<T>& other) const
        {
            return m_data == other.m_data;
        }

        bool operator!=(const List<T>& other) const
        {
            return m_data != other.m_data;
        }

        template <typename Pred>
            requires std::predicate<Pred, const T&>
        List<T> where(Pred pred) const
        {
            List<T> out;
            Detail::QueryIndexScope idxScope(0);
            for (size_type i = 0; i < m_data.size(); ++i)
            {
                Detail::currentQueryIndexSlot() = i;
                if (pred(m_data[i]))
                    out.append(m_data[i]);
            }
            return out;
        }

        List<T> limit(size_type maxCount) const
        {
            List<T> out;
            const size_type n = maxCount < m_data.size() ? maxCount : m_data.size();
            out.reserve(n);
            for (size_type i = 0; i < n; ++i)
                out.append(m_data[i]);
            return out;
        }

        template <typename Pred>
            requires std::predicate<Pred, const T&>
        size_type count(Pred pred) const
        {
            size_type matches = 0;
            for (const auto& item : m_data)
            {
                if (pred(item))
                    ++matches;
            }
            return matches;
        }

        template <typename Pred>
            requires std::predicate<Pred, const T&>
        bool any(Pred pred) const
        {
            for (const auto& item : m_data)
            {
                if (pred(item))
                    return true;
            }
            return false;
        }

        template <typename Pred>
            requires std::predicate<Pred, const T&>
        bool all(Pred pred) const
        {
            for (const auto& item : m_data)
            {
                if (!pred(item))
                    return false;
            }
            return true;
        }
    };

    template <typename T> class FlatHashSet;

    template <typename T> class Set
    {
    private:
        std::unordered_set<T> m_data;

    public:
        using value_type = T;
        using size_type = std::size_t;
        using iterator = typename std::unordered_set<T>::iterator;
        using const_iterator = typename std::unordered_set<T>::const_iterator;

        Set() = default;

        Set(std::initializer_list<T> values) : m_data(values) {}

        Set(const std::unordered_set<T>& values) : m_data(values) {}

        Set(std::unordered_set<T>&& values) noexcept : m_data(std::move(values)) {}

        Set(const std::set<T>& values) : m_data(values.begin(), values.end()) {}

        template <typename InputIt> Set(InputIt firstIt, InputIt lastIt) : m_data(firstIt, lastIt) {}

        const std::unordered_set<T>& toStdUnorderedSet() const noexcept
        {
            return m_data;
        }

        std::set<T> toStdSet() const
        {
            return std::set<T>(m_data.begin(), m_data.end());
        }

        size_type size() const noexcept
        {
            return m_data.size();
        }

        size_type length() const noexcept
        {
            return m_data.size();
        }

        int count() const noexcept
        {
            return static_cast<int>(m_data.size());
        }

        size_type count(const T& value) const
        {
            return m_data.count(value);
        }

        bool isEmpty() const noexcept
        {
            return m_data.empty();
        }

        bool empty() const noexcept
        {
            return m_data.empty();
        }

        void clear() noexcept
        {
            m_data.clear();
        }

        void reserve(size_type n)
        {
            m_data.reserve(n);
        }

        bool contains(const T& value) const
        {
            return m_data.find(value) != m_data.end();
        }

        bool insert(const T& value)
        {
            return m_data.insert(value).second;
        }

        bool insert(T&& value)
        {
            return m_data.insert(std::move(value)).second;
        }

        bool remove(const T& value)
        {
            return m_data.erase(value) > 0;
        }

        List<T> values() const
        {
            List<T> out;
            out.reserve(m_data.size());
            for (const auto& item : m_data)
                out.append(item);
            return out;
        }

        List<T> toList() const
        {
            return values();
        }

        inline FlatHashSet<T> toFlatHashSet() const;

        Set<T>& unite(const Set<T>& other)
        {
            m_data.insert(other.m_data.begin(), other.m_data.end());
            return *this;
        }

        Set<T>& intersect(const Set<T>& other)
        {
            for (auto it = m_data.begin(); it != m_data.end();)
                it = other.contains(*it) ? std::next(it) : m_data.erase(it);
            return *this;
        }

        Set<T>& subtract(const Set<T>& other)
        {
            for (const auto& item : other.m_data)
                m_data.erase(item);
            return *this;
        }

        Set<T>& operator<<(const T& value)
        {
            insert(value);
            return *this;
        }

        Set<T>& operator<<(T&& value)
        {
            insert(std::move(value));
            return *this;
        }

        iterator begin() noexcept
        {
            return m_data.begin();
        }

        iterator end() noexcept
        {
            return m_data.end();
        }

        const_iterator begin() const noexcept
        {
            return m_data.begin();
        }

        const_iterator end() const noexcept
        {
            return m_data.end();
        }

        template <typename Pred>
            requires std::predicate<Pred, const T&>
        Set<T> where(Pred pred) const
        {
            Set<T> out;
            for (const auto& item : m_data)
            {
                if (pred(item))
                    out.insert(item);
            }
            return out;
        }

        Set<T> limit(size_type maxCount) const
        {
            Set<T> out;
            size_type count = 0;
            for (const auto& item : m_data)
            {
                if (count >= maxCount)
                    break;
                out.insert(item);
                ++count;
            }
            return out;
        }

        template <typename Pred>
            requires std::predicate<Pred, const T&>
        size_type count(Pred pred) const
        {
            size_type matches = 0;
            for (const auto& item : m_data)
            {
                if (pred(item))
                    ++matches;
            }
            return matches;
        }

        template <typename Pred>
            requires std::predicate<Pred, const T&>
        bool any(Pred pred) const
        {
            for (const auto& item : m_data)
            {
                if (pred(item))
                    return true;
            }
            return false;
        }

        template <typename Pred>
            requires std::predicate<Pred, const T&>
        bool all(Pred pred) const
        {
            for (const auto& item : m_data)
            {
                if (!pred(item))
                    return false;
            }
            return true;
        }

        bool operator==(const Set<T>& other) const
        {
            return m_data == other.m_data;
        }

        bool operator!=(const Set<T>& other) const
        {
            return m_data != other.m_data;
        }
    };

    template <typename T> using HashSet = Set<T>;

    template <typename K, typename V> class HashMap;
    template <typename K, typename V> class FlatHashMap;

    template <typename K, typename V> class Map
    {
    public:
        using key_compare = std::conditional_t<
            Detail::is_kite_transparent_key_v<K>,
            Detail::TransparentLess<K>,
            std::less<K>>;
        using storage_type = std::map<K, V, key_compare>;

    private:
        storage_type m_data;

    public:
        using key_type = K;
        using mapped_type = V;
        using value_type = typename storage_type::value_type;
        using size_type = std::size_t;
        using iterator = typename storage_type::iterator;
        using const_iterator = typename storage_type::const_iterator;

        Map() = default;

        Map(std::initializer_list<value_type> values) : m_data(values) {}

        Map(const storage_type& values) : m_data(values) {}

        Map(storage_type&& values) noexcept : m_data(std::move(values)) {}

        const storage_type& toStdMap() const noexcept
        {
            return m_data;
        }

        size_type size() const noexcept
        {
            return m_data.size();
        }

        size_type length() const noexcept
        {
            return m_data.size();
        }

        int count() const noexcept
        {
            return static_cast<int>(m_data.size());
        }

        size_type count(const K& key) const
        {
            return m_data.count(key);
        }

        bool isEmpty() const noexcept
        {
            return m_data.empty();
        }

        bool empty() const noexcept
        {
            return m_data.empty();
        }

        void clear() noexcept
        {
            m_data.clear();
        }

        bool contains(const K& key) const
        {
            return m_data.find(key) != m_data.end();
        }

        void insert(const K& key, const V& val)
        {
            m_data[key] = val;
        }

        void insert(const K& key, V&& val)
        {
            m_data[key] = std::move(val);
        }

        void insert(const Map<K, V>& other)
        {
            for (const auto& [k, v] : other.m_data)
                m_data[k] = v;
        }

        Map<K, V>& unite(const Map<K, V>& other)
        {
            insert(other);
            return *this;
        }

        bool remove(const K& key)
        {
            return m_data.erase(key) > 0;
        }

        V take(const K& key)
        {
            const auto it = m_data.find(key);
            if (it == m_data.end())
                return V{};
            V val = std::move(it->second);
            m_data.erase(it);
            return val;
        }

        V value(const K& key, const V& defaultValue = V{}) const
        {
            const auto it = m_data.find(key);
            return (it != m_data.end()) ? it->second : defaultValue;
        }

        K key(const V& val, const K& defaultKey = K{}) const
        {
            for (const auto& [k, v] : m_data)
            {
                if (v == val)
                    return k;
            }
            return defaultKey;
        }

        const K& firstKey() const
        {
            if (m_data.empty())
                throw std::out_of_range("Map::firstKey");
            return m_data.begin()->first;
        }

        const K& lastKey() const
        {
            if (m_data.empty())
                throw std::out_of_range("Map::lastKey");
            return m_data.rbegin()->first;
        }

        V& first()
        {
            if (m_data.empty())
                throw std::out_of_range("Map::first");
            return m_data.begin()->second;
        }

        const V& first() const
        {
            if (m_data.empty())
                throw std::out_of_range("Map::first");
            return m_data.begin()->second;
        }

        V& last()
        {
            if (m_data.empty())
                throw std::out_of_range("Map::last");
            return m_data.rbegin()->second;
        }

        const V& last() const
        {
            if (m_data.empty())
                throw std::out_of_range("Map::last");
            return m_data.rbegin()->second;
        }

        List<K> keys() const
        {
            List<K> out;
            out.reserve(m_data.size());
            for (const auto& [k, _] : m_data)
                out.append(k);
            return out;
        }

        List<V> values() const
        {
            List<V> out;
            out.reserve(m_data.size());
            for (const auto& [_, v] : m_data)
                out.append(v);
            return out;
        }

        V& operator[](const K& key)
        {
            return m_data[key];
        }

        const V& at(const K& key) const
        {
            return m_data.at(key);
        }

        V& at(const K& key)
        {
            return m_data.at(key);
        }

        iterator find(const K& key)
        {
            return m_data.find(key);
        }

        const_iterator find(const K& key) const
        {
            return m_data.find(key);
        }

        iterator erase(const_iterator pos)
        {
            return m_data.erase(pos);
        }

        size_type erase(const K& key)
        {
            return m_data.erase(key);
        }

        iterator begin() noexcept
        {
            return m_data.begin();
        }

        iterator end() noexcept
        {
            return m_data.end();
        }

        const_iterator begin() const noexcept
        {
            return m_data.begin();
        }

        const_iterator end() const noexcept
        {
            return m_data.end();
        }

        template <typename Key>
        requires(!std::same_as<std::remove_cvref_t<Key>, K> && !Detail::is_query_pred_v<std::remove_cvref_t<Key>> && requires(const storage_type& m, const Key& k) { m.count(k); })
        size_type count(const Key& key) const
        {
            return m_data.count(key);
        }

        template <typename Key>
        requires(!std::same_as<std::remove_cvref_t<Key>, K> && requires(const storage_type& m, const Key& k) { m.find(k); })
        bool contains(const Key& key) const
        {
            return m_data.find(key) != m_data.end();
        }

        template <typename Key>
        requires(!std::same_as<std::remove_cvref_t<Key>, K> && requires(const storage_type& m, const Key& k) { m.find(k); })
        V value(const Key& key, const V& defaultValue = V{}) const
        {
            const auto it = m_data.find(key);
            return (it != m_data.end()) ? it->second : defaultValue;
        }

        template <typename Key>
        requires(!std::same_as<std::remove_cvref_t<Key>, K> && requires(storage_type& m, const Key& k) { m.find(k); })
        iterator find(const Key& key)
        {
            return m_data.find(key);
        }

        template <typename Key>
        requires(!std::same_as<std::remove_cvref_t<Key>, K> && requires(const storage_type& m, const Key& k) { m.find(k); })
        const_iterator find(const Key& key) const
        {
            return m_data.find(key);
        }

        iterator erase(iterator pos)
        {
            return m_data.erase(pos);
        }

        template <typename Key>
        requires(!std::same_as<std::remove_cvref_t<Key>, K> &&
                 !std::same_as<std::remove_cvref_t<Key>, iterator> &&
                 !std::same_as<std::remove_cvref_t<Key>, const_iterator> &&
                 requires(storage_type& m, const Key& k) { m.find(k); })
        size_type erase(const Key& key)
        {
            const auto it = m_data.find(key);
            if (it == m_data.end())
                return 0;
            m_data.erase(it);
            return 1;
        }

        template <typename Key>
        requires(!std::same_as<std::remove_cvref_t<Key>, K> &&
                 requires(storage_type& m, const Key& k) { m.find(k); })
        bool remove(const Key& key)
        {
            return erase(key) > 0;
        }

        template <typename Key>
        requires(!std::same_as<std::remove_cvref_t<Key>, K> &&
                 requires(storage_type& m, const Key& k) { m.find(k); })
        V take(const Key& key)
        {
            const auto it = m_data.find(key);
            if (it == m_data.end())
                return V{};
            V val = std::move(it->second);
            m_data.erase(it);
            return val;
        }

        template <typename Key>
        requires(std::same_as<std::remove_cvref_t<Key>, K> || requires(storage_type& m, const Key& k) { m.lower_bound(k); })
        iterator lowerBound(const Key& key)
        {
            return m_data.lower_bound(key);
        }

        template <typename Key>
        requires(std::same_as<std::remove_cvref_t<Key>, K> || requires(const storage_type& m, const Key& k) { m.lower_bound(k); })
        const_iterator lowerBound(const Key& key) const
        {
            return m_data.lower_bound(key);
        }

        template <typename Key>
        requires(std::same_as<std::remove_cvref_t<Key>, K> || requires(storage_type& m, const Key& k) { m.upper_bound(k); })
        iterator upperBound(const Key& key)
        {
            return m_data.upper_bound(key);
        }

        template <typename Key>
        requires(std::same_as<std::remove_cvref_t<Key>, K> || requires(const storage_type& m, const Key& k) { m.upper_bound(k); })
        const_iterator upperBound(const Key& key) const
        {
            return m_data.upper_bound(key);
        }

        template <typename Key>
        requires(std::same_as<std::remove_cvref_t<Key>, K> || requires(storage_type& m, const Key& k) { m.equal_range(k); })
        Pair<iterator, iterator> equalRange(const Key& key)
        {
            return m_data.equal_range(key);
        }

        template <typename Key>
        requires(std::same_as<std::remove_cvref_t<Key>, K> || requires(const storage_type& m, const Key& k) { m.equal_range(k); })
        Pair<const_iterator, const_iterator> equalRange(const Key& key) const
        {
            return m_data.equal_range(key);
        }

        List<K> firstNKeys(size_type n) const
        {
            List<K> out;
            const size_type limit = std::min(n, m_data.size());
            out.reserve(limit);
            size_type count = 0;
            for (auto it = m_data.begin(); it != m_data.end() && count < limit; ++it, ++count)
                out.append(it->first);
            return out;
        }

        List<K> lastNKeys(size_type n) const
        {
            List<K> out;
            const size_type limit = std::min(n, m_data.size());
            out.reserve(limit);
            size_type count = 0;
            for (auto it = m_data.rbegin(); it != m_data.rend() && count < limit; ++it, ++count)
                out.append(it->first);
            return out;
        }

        template <typename Key>
        requires(std::same_as<std::remove_cvref_t<Key>, K> || requires(const storage_type& m, const Key& k) { m.lower_bound(k); })
        List<K> takeKeysAfter(const Key& key, size_type n, bool inclusive = true) const
        {
            List<K> out;
            if (n == 0 || m_data.empty())
                return out;
            out.reserve(std::min(n, m_data.size()));
            auto it = inclusive ? m_data.lower_bound(key) : m_data.upper_bound(key);
            for (size_type count = 0; it != m_data.end() && count < n; ++it, ++count)
                out.append(it->first);
            return out;
        }

        template <typename Key>
        requires(std::same_as<std::remove_cvref_t<Key>, K> || requires(const storage_type& m, const Key& k) { m.upper_bound(k); })
        List<K> takeKeysBefore(const Key& key, size_type n, bool inclusive = true) const
        {
            List<K> out;
            if (n == 0 || m_data.empty())
                return out;
            out.reserve(std::min(n, m_data.size()));
            auto it = inclusive ? m_data.upper_bound(key) : m_data.lower_bound(key);
            for (size_type count = 0; it != m_data.begin() && count < n; ++count)
            {
                --it;
                out.append(it->first);
            }
            return out;
        }

        inline HashMap<K, V> toHashMap() const;
        inline FlatHashMap<K, V> toFlatHashMap() const;

        template <typename Pred>
            requires std::predicate<Pred, const value_type&>
        Map<K, V> where(Pred pred) const
        {
            Map<K, V> out;
            for (const auto& entry : m_data)
            {
                if (pred(entry))
                    out.insert(entry.first, entry.second);
            }
            return out;
        }

        Map<K, V> limit(size_type maxCount) const
        {
            Map<K, V> out;
            size_type count = 0;
            for (const auto& entry : m_data)
            {
                if (count >= maxCount)
                    break;
                out.insert(entry.first, entry.second);
                ++count;
            }
            return out;
        }

        template <typename Pred>
            requires(std::predicate<Pred, const value_type&> && requires(const Pred& p, const value_type& e) {
                { p(e) } -> std::convertible_to<bool>;
            })
        size_type count(Pred pred) const
        {
            size_type matches = 0;
            for (const auto& entry : m_data)
            {
                if (pred(entry))
                    ++matches;
            }
            return matches;
        }

        template <typename Pred>
            requires std::predicate<Pred, const value_type&>
        bool any(Pred pred) const
        {
            for (const auto& entry : m_data)
            {
                if (pred(entry))
                    return true;
            }
            return false;
        }

        template <typename Pred>
            requires std::predicate<Pred, const value_type&>
        bool all(Pred pred) const
        {
            for (const auto& entry : m_data)
            {
                if (!pred(entry))
                    return false;
            }
            return true;
        }

        bool operator==(const Map<K, V>& other) const
        {
            return m_data == other.m_data;
        }

        bool operator!=(const Map<K, V>& other) const
        {
            return m_data != other.m_data;
        }
    };

    template <typename K, typename V> class HashMap
    {
    public:
        using hasher = std::conditional_t<
            Detail::is_kite_transparent_key_v<K>,
            Detail::TransparentHash<K>,
            std::hash<K>>;
        using key_equal = std::conditional_t<
            Detail::is_kite_transparent_key_v<K>,
            Detail::TransparentEqual<K>,
            std::equal_to<K>>;
        using storage_type = std::unordered_map<K, V, hasher, key_equal>;

    private:
        storage_type m_data;

    public:
        using key_type = K;
        using mapped_type = V;
        using value_type = typename storage_type::value_type;
        using size_type = std::size_t;
        using iterator = typename storage_type::iterator;
        using const_iterator = typename storage_type::const_iterator;

        HashMap() = default;

        HashMap(std::initializer_list<value_type> values) : m_data(values) {}

        HashMap(const storage_type& values) : m_data(values) {}

        HashMap(storage_type&& values) noexcept : m_data(std::move(values)) {}

        const storage_type& toStdUnorderedMap() const noexcept
        {
            return m_data;
        }

        size_type size() const noexcept
        {
            return m_data.size();
        }

        size_type length() const noexcept
        {
            return m_data.size();
        }

        int count() const noexcept
        {
            return static_cast<int>(m_data.size());
        }

        size_type count(const K& key) const
        {
            return m_data.count(key);
        }

        bool isEmpty() const noexcept
        {
            return m_data.empty();
        }

        bool empty() const noexcept
        {
            return m_data.empty();
        }

        void clear() noexcept
        {
            m_data.clear();
        }

        void reserve(size_type n)
        {
            m_data.reserve(n);
        }

        bool contains(const K& key) const
        {
            return m_data.find(key) != m_data.end();
        }

        void insert(const K& key, const V& val)
        {
            m_data[key] = val;
        }

        void insert(const K& key, V&& val)
        {
            m_data[key] = std::move(val);
        }

        void insert(const HashMap<K, V>& other)
        {
            for (const auto& [k, v] : other.m_data)
                m_data[k] = v;
        }

        bool remove(const K& key)
        {
            return m_data.erase(key) > 0;
        }

        V take(const K& key)
        {
            const auto it = m_data.find(key);
            if (it == m_data.end())
                return V{};
            V val = std::move(it->second);
            m_data.erase(it);
            return val;
        }

        V value(const K& key, const V& defaultValue = V{}) const
        {
            const auto it = m_data.find(key);
            return (it != m_data.end()) ? it->second : defaultValue;
        }

        K key(const V& val, const K& defaultKey = K{}) const
        {
            for (const auto& [k, v] : m_data)
            {
                if (v == val)
                    return k;
            }
            return defaultKey;
        }

        List<K> keys() const
        {
            List<K> out;
            out.reserve(m_data.size());
            for (const auto& [k, _] : m_data)
                out.append(k);
            return out;
        }

        List<V> values() const
        {
            List<V> out;
            out.reserve(m_data.size());
            for (const auto& [_, v] : m_data)
                out.append(v);
            return out;
        }

        V& operator[](const K& key)
        {
            return m_data[key];
        }

        const V& at(const K& key) const
        {
            return m_data.at(key);
        }

        V& at(const K& key)
        {
            return m_data.at(key);
        }

        iterator find(const K& key)
        {
            return m_data.find(key);
        }

        const_iterator find(const K& key) const
        {
            return m_data.find(key);
        }

        iterator erase(const_iterator pos)
        {
            return m_data.erase(pos);
        }

        size_type erase(const K& key)
        {
            return m_data.erase(key);
        }

        iterator begin() noexcept
        {
            return m_data.begin();
        }

        iterator end() noexcept
        {
            return m_data.end();
        }

        const_iterator begin() const noexcept
        {
            return m_data.begin();
        }

        const_iterator end() const noexcept
        {
            return m_data.end();
        }

        template <typename Key>
        requires(!std::same_as<std::remove_cvref_t<Key>, K> && !Detail::is_query_pred_v<std::remove_cvref_t<Key>> && requires(const storage_type& m, const Key& k) { m.count(k); })
        size_type count(const Key& key) const
        {
            return m_data.count(key);
        }

        template <typename Key>
        requires(!std::same_as<std::remove_cvref_t<Key>, K> && requires(const storage_type& m, const Key& k) { m.find(k); })
        bool contains(const Key& key) const
        {
            return m_data.find(key) != m_data.end();
        }

        template <typename Key>
        requires(!std::same_as<std::remove_cvref_t<Key>, K> && requires(const storage_type& m, const Key& k) { m.find(k); })
        V value(const Key& key, const V& defaultValue = V{}) const
        {
            const auto it = m_data.find(key);
            return (it != m_data.end()) ? it->second : defaultValue;
        }

        template <typename Key>
        requires(!std::same_as<std::remove_cvref_t<Key>, K> && requires(storage_type& m, const Key& k) { m.find(k); })
        iterator find(const Key& key)
        {
            return m_data.find(key);
        }

        template <typename Key>
        requires(!std::same_as<std::remove_cvref_t<Key>, K> && requires(const storage_type& m, const Key& k) { m.find(k); })
        const_iterator find(const Key& key) const
        {
            return m_data.find(key);
        }

        iterator erase(iterator pos)
        {
            return m_data.erase(pos);
        }

        template <typename Key>
        requires(!std::same_as<std::remove_cvref_t<Key>, K> &&
                 !std::same_as<std::remove_cvref_t<Key>, iterator> &&
                 !std::same_as<std::remove_cvref_t<Key>, const_iterator> &&
                 requires(storage_type& m, const Key& k) { m.find(k); })
        size_type erase(const Key& key)
        {
            const auto it = m_data.find(key);
            if (it == m_data.end())
                return 0;
            m_data.erase(it);
            return 1;
        }

        template <typename Key>
        requires(!std::same_as<std::remove_cvref_t<Key>, K> && requires(storage_type& m, const Key& k) { m.find(k); })
        bool remove(const Key& key)
        {
            return erase(key) > 0;
        }

        template <typename Key>
        requires(!std::same_as<std::remove_cvref_t<Key>, K> && requires(storage_type& m, const Key& k) { m.find(k); })
        V take(const Key& key)
        {
            const auto it = m_data.find(key);
            if (it == m_data.end())
                return V{};
            V val = std::move(it->second);
            m_data.erase(it);
            return val;
        }

        Map<K, V> toMap() const
        {
            Map<K, V> out;
            for (const auto& [k, v] : m_data)
                out.insert(k, v);
            return out;
        }

        inline FlatHashMap<K, V> toFlatHashMap() const;

        template <typename Pred>
            requires std::predicate<Pred, const value_type&>
        HashMap<K, V> where(Pred pred) const
        {
            HashMap<K, V> out;
            for (const auto& entry : m_data)
            {
                if (pred(entry))
                    out.insert(entry.first, entry.second);
            }
            return out;
        }

        HashMap<K, V> limit(size_type maxCount) const
        {
            HashMap<K, V> out;
            size_type count = 0;
            for (const auto& entry : m_data)
            {
                if (count >= maxCount)
                    break;
                out.insert(entry.first, entry.second);
                ++count;
            }
            return out;
        }

        template <typename Pred>
            requires std::predicate<Pred, const value_type&>
        size_type count(Pred pred) const
        {
            size_type matches = 0;
            for (const auto& entry : m_data)
            {
                if (pred(entry))
                    ++matches;
            }
            return matches;
        }

        template <typename Pred>
            requires std::predicate<Pred, const value_type&>
        bool any(Pred pred) const
        {
            for (const auto& entry : m_data)
            {
                if (pred(entry))
                    return true;
            }
            return false;
        }

        template <typename Pred>
            requires std::predicate<Pred, const value_type&>
        bool all(Pred pred) const
        {
            for (const auto& entry : m_data)
            {
                if (!pred(entry))
                    return false;
            }
            return true;
        }

        bool operator==(const HashMap<K, V>& other) const
        {
            return m_data == other.m_data;
        }

        bool operator!=(const HashMap<K, V>& other) const
        {
            return m_data != other.m_data;
        }
    };

    template <typename K, typename V> class FlatHashMap
    {
    public:
        using key_type = K;
        using mapped_type = V;
        using value_type = std::pair<K, V>;
        using size_type = std::size_t;
        using hasher = std::conditional_t<
            Detail::is_kite_transparent_key_v<K>,
            Detail::TransparentHash<K>,
            std::hash<K>>;
        using key_equal = std::conditional_t<
            Detail::is_kite_transparent_key_v<K>,
            Detail::TransparentEqual<K>,
            std::equal_to<K>>;

    private:
        static constexpr std::uint8_t kEmpty = 0x00u;
        static constexpr std::uint8_t makeCtrl(std::size_t h) noexcept
        {
            return static_cast<std::uint8_t>(0x80u | (h >> 57));
        }

        template <bool IsConst>
        class BasicIterator
        {
        public:
            using iterator_category = std::forward_iterator_tag;
            using value_type = FlatHashMap::value_type;
            using difference_type = std::ptrdiff_t;
            using pointer = std::conditional_t<IsConst, const value_type*, value_type*>;
            using reference = std::conditional_t<IsConst, const value_type&, value_type&>;
            using ctrl_ptr = const std::uint8_t*;

            constexpr BasicIterator() noexcept = default;
            constexpr BasicIterator(ctrl_ptr ctrl, pointer entries, size_type index, size_type cap) noexcept
                : m_ctrl(ctrl), m_entries(entries), m_index(index), m_cap(cap)
            {
                advanceToOccupied();
            }

            constexpr reference operator*() const noexcept { return m_entries[m_index]; }
            constexpr pointer operator->() const noexcept { return &m_entries[m_index]; }

            constexpr BasicIterator& operator++() noexcept
            {
                if (m_index < m_cap) { ++m_index; advanceToOccupied(); }
                return *this;
            }

            constexpr BasicIterator operator++(int) noexcept { BasicIterator t = *this; ++(*this); return t; }
            constexpr bool operator==(const BasicIterator& o) const noexcept { return m_entries == o.m_entries && m_index == o.m_index; }
            constexpr bool operator!=(const BasicIterator& o) const noexcept { return !(*this == o); }

        private:
            constexpr void advanceToOccupied() noexcept { while (m_index < m_cap && m_ctrl[m_index] == kEmpty) ++m_index; }
            ctrl_ptr m_ctrl = nullptr;
            pointer m_entries = nullptr;
            size_type m_index = 0;
            size_type m_cap = 0;
        };

    public:
        using iterator = BasicIterator<false>;
        using const_iterator = BasicIterator<true>;

        FlatHashMap() = default;
        FlatHashMap(std::initializer_list<value_type> init) { reserve(init.size()); for (const auto& i : init) insert(i.first, i.second); }

        FlatHashMap(const FlatHashMap& other)
        {
            if (!other.isEmpty())
            {
                reserve(other.m_size);
                for (const auto& [k, v] : other)
                    insert(k, v);
            }
        }

        FlatHashMap& operator=(const FlatHashMap& other)
        {
            if (this != &other)
            {
                clear();
                if (!other.isEmpty())
                {
                    reserve(other.m_size);
                    for (const auto& [k, v] : other)
                        insert(k, v);
                }
            }
            return *this;
        }

        FlatHashMap(FlatHashMap&& other) noexcept
            : m_ctrl(std::move(other.m_ctrl)),
              m_entries(other.m_entries),
              m_size(other.m_size),
              m_hasher(std::move(other.m_hasher)),
              m_equal(std::move(other.m_equal))
        {
            other.m_entries = nullptr;
            other.m_size = 0;
        }

        FlatHashMap& operator=(FlatHashMap&& other) noexcept
        {
            if (this != &other)
            {
                destroyAllAndFree();
                m_ctrl = std::move(other.m_ctrl);
                m_entries = other.m_entries;
                m_size = other.m_size;
                m_hasher = std::move(other.m_hasher);
                m_equal = std::move(other.m_equal);
                other.m_entries = nullptr;
                other.m_size = 0;
            }
            return *this;
        }

        ~FlatHashMap() noexcept
        {
            destroyAllAndFree();
        }

        size_type size() const noexcept { return m_size; }
        size_type length() const noexcept { return m_size; }
        int count() const noexcept { return static_cast<int>(m_size); }
        bool isEmpty() const noexcept { return m_size == 0; }
        bool empty() const noexcept { return m_size == 0; }
        size_type capacity() const noexcept { return m_ctrl.size(); }

        void clear() noexcept
        {
            const size_type cap = m_ctrl.size();
            for (size_type i = 0; i < cap; ++i)
            {
                if (m_ctrl[i] != kEmpty)
                {
                    std::destroy_at(&m_entries[i]);
                    m_ctrl[i] = kEmpty;
                }
            }
            m_size = 0;
        }

        void reserve(size_type n)
        {
            if (n == 0) return;
            size_type cap = 16;
            while (cap * 3 < n * 4) cap <<= 1;
            if (cap > m_ctrl.size()) rehash(cap);
        }

        template <typename Key> iterator find(const Key& key) { const size_type idx = findSlotIndex(key); return (idx == npos) ? end() : iterator(m_ctrl.data(), m_entries, idx, m_ctrl.size()); }
        template <typename Key> const_iterator find(const Key& key) const { const size_type idx = findSlotIndex(key); return (idx == npos) ? end() : const_iterator(m_ctrl.data(), m_entries, idx, m_ctrl.size()); }
        template <typename Key> bool contains(const Key& key) const { return findSlotIndex(key) != npos; }
        template <typename Key> size_type count(const Key& key) const { return contains(key) ? 1 : 0; }
        template <typename Key> V value(const Key& key, const V& defaultValue = V{}) const { const size_type idx = findSlotIndex(key); return (idx != npos) ? m_entries[idx].second : defaultValue; }

        void insert(const K& key, const V& val) { emplaceOrAssign(key, val); }
        void insert(const K& key, V&& val) { emplaceOrAssign(key, std::move(val)); }
        void insert(const FlatHashMap<K, V>& other) { if (!other.isEmpty()) { reserve(m_size + other.m_size); for (const auto& [k, v] : other) insert(k, v); } }

        V& operator[](const K& key)
        {
            ensureCapacityForInsert();
            const size_type mask = m_ctrl.size() - 1;
            const std::size_t h = m_hasher(key);
            const std::uint8_t tag = makeCtrl(h);
            size_type idx = h & mask;
            while (m_ctrl[idx] != kEmpty)
            {
                if (m_ctrl[idx] == tag && m_equal(m_entries[idx].first, key))
                    return m_entries[idx].second;
                idx = (idx + 1) & mask;
            }
            m_ctrl[idx] = tag;
            std::construct_at(&m_entries[idx], key, V{});
            ++m_size;
            return m_entries[idx].second;
        }

        const V& at(const K& key) const { const size_type idx = findSlotIndex(key); if (idx == npos) throw std::out_of_range("FlatHashMap::at"); return m_entries[idx].second; }
        V& at(const K& key) { const size_type idx = findSlotIndex(key); if (idx == npos) throw std::out_of_range("FlatHashMap::at"); return m_entries[idx].second; }

        template <typename Key> size_type erase(const Key& key) { const size_type idx = findSlotIndex(key); if (idx == npos) return 0; eraseAtSlot(idx); return 1; }
        template <typename Key> bool remove(const Key& key) { return erase(key) > 0; }
        template <typename Key> V take(const Key& key) { const size_type idx = findSlotIndex(key); if (idx == npos) return V{}; V val = std::move(m_entries[idx].second); eraseAtSlot(idx); return val; }

        K key(const V& val, const K& defaultKey = K{}) const { for (const auto& [k, v] : *this) if (v == val) return k; return defaultKey; }
        List<K> keys() const { List<K> out; out.reserve(m_size); for (const auto& [k, _] : *this) out.append(k); return out; }
        List<V> values() const { List<V> out; out.reserve(m_size); for (const auto& [_, v] : *this) out.append(v); return out; }
        Map<K, V> toMap() const { Map<K, V> out; for (const auto& [k, v] : *this) out.insert(k, v); return out; }
        HashMap<K, V> toHashMap() const { HashMap<K, V> out; out.reserve(m_size); for (const auto& [k, v] : *this) out.insert(k, v); return out; }

        iterator begin() noexcept { return iterator(m_ctrl.data(), m_entries, 0, m_ctrl.size()); }
        iterator end() noexcept { return iterator(m_ctrl.data(), m_entries, m_ctrl.size(), m_ctrl.size()); }
        const_iterator begin() const noexcept { return const_iterator(m_ctrl.data(), m_entries, 0, m_ctrl.size()); }
        const_iterator end() const noexcept { return const_iterator(m_ctrl.data(), m_entries, m_ctrl.size(), m_ctrl.size()); }

        template <typename Pred>
            requires std::predicate<Pred, const value_type&>
        FlatHashMap<K, V> where(Pred pred) const
        {
            FlatHashMap<K, V> out;
            for (const auto& entry : *this)
            {
                if (pred(entry))
                    out.insert(entry.first, entry.second);
            }
            return out;
        }

        FlatHashMap<K, V> limit(size_type maxCount) const
        {
            FlatHashMap<K, V> out;
            size_type count = 0;
            for (const auto& entry : *this)
            {
                if (count >= maxCount)
                    break;
                out.insert(entry.first, entry.second);
                ++count;
            }
            return out;
        }

        template <typename Pred>
            requires std::predicate<Pred, const value_type&>
        size_type count(Pred pred) const
        {
            size_type matches = 0;
            for (const auto& entry : *this)
            {
                if (pred(entry))
                    ++matches;
            }
            return matches;
        }

        template <typename Pred>
            requires std::predicate<Pred, const value_type&>
        bool any(Pred pred) const
        {
            for (const auto& entry : *this)
            {
                if (pred(entry))
                    return true;
            }
            return false;
        }

        template <typename Pred>
            requires std::predicate<Pred, const value_type&>
        bool all(Pred pred) const
        {
            for (const auto& entry : *this)
            {
                if (!pred(entry))
                    return false;
            }
            return true;
        }

        bool operator==(const FlatHashMap<K, V>& other) const
        {
            if (m_size != other.m_size) return false;
            for (const auto& [k, v] : *this) { const auto it = other.find(k); if (it == other.end() || !(it->second == v)) return false; }
            return true;
        }
        bool operator!=(const FlatHashMap<K, V>& other) const { return !(*this == other); }

    private:
        static constexpr size_type npos = static_cast<size_type>(-1);

        static value_type* allocateEntries(size_type count)
        {
            if (count == 0) return nullptr;
            void* raw = ::operator new(count * sizeof(value_type), std::align_val_t{alignof(value_type)});
            return static_cast<value_type*>(raw);
        }

        static void deallocateEntries(value_type* ptr) noexcept
        {
            if (ptr) ::operator delete(ptr, std::align_val_t{alignof(value_type)});
        }

        void destroyAllAndFree() noexcept
        {
            const size_type cap = m_ctrl.size();
            for (size_type i = 0; i < cap; ++i)
                if (m_ctrl[i] != kEmpty) std::destroy_at(&m_entries[i]);
            deallocateEntries(m_entries);
            m_entries = nullptr;
            m_ctrl.clear();
            m_size = 0;
        }

        template <typename ValArg>
        void emplaceOrAssign(const K& key, ValArg&& val)
        {
            ensureCapacityForInsert();
            const size_type mask = m_ctrl.size() - 1;
            const std::size_t h = m_hasher(key);
            const std::uint8_t tag = makeCtrl(h);
            size_type idx = h & mask;
            while (m_ctrl[idx] != kEmpty)
            {
                if (m_ctrl[idx] == tag && m_equal(m_entries[idx].first, key))
                {
                    m_entries[idx].second = std::forward<ValArg>(val);
                    return;
                }
                idx = (idx + 1) & mask;
            }
            m_ctrl[idx] = tag;
            std::construct_at(&m_entries[idx], key, std::forward<ValArg>(val));
            ++m_size;
        }

        template <typename Key>
        size_type findSlotIndex(const Key& key) const
        {
            const size_type cap = m_ctrl.size();
            if (cap == 0 || m_size == 0) return npos;
            const size_type mask = cap - 1;
            const std::size_t h = m_hasher(key);
            const std::uint8_t tag = makeCtrl(h);
            size_type idx = h & mask;
            while (m_ctrl[idx] != kEmpty)
            {
                if (m_ctrl[idx] == tag && m_equal(m_entries[idx].first, key))
                    return idx;
                idx = (idx + 1) & mask;
            }
            return npos;
        }

        void ensureCapacityForInsert()
        {
            if (m_ctrl.empty()) rehash(16);
            else if ((m_size + 1) * 4 > m_ctrl.size() * 3) rehash(m_ctrl.size() * 2);
        }

        void rehash(size_type newCap)
        {
            std::vector<std::uint8_t> oldCtrl = std::move(m_ctrl);
            value_type* oldEntries = m_entries;
            const size_type oldCap = oldCtrl.size();
            m_ctrl.assign(newCap, kEmpty);
            m_entries = allocateEntries(newCap);
            m_size = 0;
            const size_type mask = newCap - 1;
            for (size_type i = 0; i < oldCap; ++i)
            {
                if (oldCtrl[i] == kEmpty) continue;
                size_type idx = m_hasher(oldEntries[i].first) & mask;
                while (m_ctrl[idx] != kEmpty) idx = (idx + 1) & mask;
                m_ctrl[idx] = oldCtrl[i];
                std::construct_at(&m_entries[idx], std::move(oldEntries[i]));
                std::destroy_at(&oldEntries[i]);
                ++m_size;
            }
            deallocateEntries(oldEntries);
        }

        void eraseAtSlot(size_type hole)
        {
            const size_type mask = m_ctrl.size() - 1;
            size_type curr = (hole + 1) & mask;
            while (m_ctrl[curr] != kEmpty)
            {
                const size_type ideal = m_hasher(m_entries[curr].first) & mask;
                const bool shouldMove = (hole < curr) ? (ideal <= hole || ideal > curr) : (ideal <= hole && ideal > curr);
                if (shouldMove)
                {
                    m_ctrl[hole] = m_ctrl[curr];
                    m_entries[hole] = std::move(m_entries[curr]);
                    hole = curr;
                }
                curr = (curr + 1) & mask;
            }
            m_ctrl[hole] = kEmpty;
            std::destroy_at(&m_entries[hole]);
            --m_size;
        }

        std::vector<std::uint8_t> m_ctrl;
        value_type* m_entries = nullptr;
        size_type m_size = 0;
        [[no_unique_address]] hasher m_hasher{};
        [[no_unique_address]] key_equal m_equal{};
    };

    template <typename K, typename V>
    inline HashMap<K, V> Map<K, V>::toHashMap() const
    {
        HashMap<K, V> out;
        out.reserve(m_data.size());
        for (const auto& [k, v] : m_data)
            out.insert(k, v);
        return out;
    }

    template <typename K, typename V>
    inline FlatHashMap<K, V> Map<K, V>::toFlatHashMap() const
    {
        FlatHashMap<K, V> out;
        out.reserve(m_data.size());
        for (const auto& [k, v] : m_data)
            out.insert(k, v);
        return out;
    }

    template <typename K, typename V>
    inline FlatHashMap<K, V> HashMap<K, V>::toFlatHashMap() const
    {
        FlatHashMap<K, V> out;
        out.reserve(m_data.size());
        for (const auto& [k, v] : m_data)
            out.insert(k, v);
        return out;
    }

    template <typename T> class FlatHashSet
    {
    public:
        using key_type = T;
        using value_type = T;
        using size_type = std::size_t;
        using difference_type = std::ptrdiff_t;
        using hasher = std::conditional_t<
            Detail::is_kite_transparent_key_v<T>,
            Detail::TransparentHash<T>,
            std::hash<T>>;
        using key_equal = std::conditional_t<
            Detail::is_kite_transparent_key_v<T>,
            Detail::TransparentEqual<T>,
            std::equal_to<T>>;

    private:
        static constexpr std::uint8_t kEmpty = 0x00u;
        static constexpr size_type npos = static_cast<size_type>(-1);
        static constexpr std::uint8_t makeCtrl(std::size_t h) noexcept
        {
            return static_cast<std::uint8_t>(0x80u | (h >> 57));
        }

        class ConstIterator
        {
        public:
            using iterator_category = std::forward_iterator_tag;
            using value_type = FlatHashSet::value_type;
            using difference_type = std::ptrdiff_t;
            using pointer = const value_type*;
            using reference = const value_type&;

            constexpr ConstIterator() noexcept = default;
            constexpr ConstIterator(const std::uint8_t* ctrl, pointer entries, size_type index, size_type cap) noexcept
                : m_ctrl(ctrl), m_entries(entries), m_index(index), m_cap(cap)
            {
                advanceToOccupied();
            }

            constexpr reference operator*() const noexcept { return m_entries[m_index]; }
            constexpr pointer operator->() const noexcept { return &m_entries[m_index]; }
            constexpr ConstIterator& operator++() noexcept
            {
                if (m_index < m_cap) { ++m_index; advanceToOccupied(); }
                return *this;
            }
            constexpr ConstIterator operator++(int) noexcept { ConstIterator t = *this; ++(*this); return t; }
            constexpr bool operator==(const ConstIterator& o) const noexcept { return m_entries == o.m_entries && m_index == o.m_index; }
            constexpr bool operator!=(const ConstIterator& o) const noexcept { return !(*this == o); }

        private:
            constexpr void advanceToOccupied() noexcept { while (m_index < m_cap && m_ctrl[m_index] == kEmpty) ++m_index; }
            const std::uint8_t* m_ctrl = nullptr;
            pointer m_entries = nullptr;
            size_type m_index = 0;
            size_type m_cap = 0;
        };

    public:
        using iterator = ConstIterator;
        using const_iterator = ConstIterator;

        FlatHashSet() = default;
        FlatHashSet(std::initializer_list<T> init) { reserve(init.size()); for (const auto& v : init) insert(v); }
        FlatHashSet(const Set<T>& values) { reserve(values.size()); for (const auto& v : values) insert(v); }
        FlatHashSet(const std::unordered_set<T>& values) { reserve(values.size()); for (const auto& v : values) insert(v); }
        FlatHashSet(const std::set<T>& values) { reserve(values.size()); for (const auto& v : values) insert(v); }
        template <typename InputIt> FlatHashSet(InputIt firstIt, InputIt lastIt) { for (; firstIt != lastIt; ++firstIt) insert(*firstIt); }

        FlatHashSet(const FlatHashSet& other)
        {
            if (!other.isEmpty())
            {
                reserve(other.m_size);
                for (const auto& v : other)
                    insert(v);
            }
        }

        FlatHashSet& operator=(const FlatHashSet& other)
        {
            if (this != &other)
            {
                clear();
                if (!other.isEmpty())
                {
                    reserve(other.m_size);
                    for (const auto& v : other)
                        insert(v);
                }
            }
            return *this;
        }

        FlatHashSet(FlatHashSet&& other) noexcept
            : m_ctrl(std::move(other.m_ctrl)), m_entries(other.m_entries), m_size(other.m_size),
              m_hasher(std::move(other.m_hasher)), m_equal(std::move(other.m_equal))
        {
            other.m_entries = nullptr;
            other.m_size = 0;
        }

        FlatHashSet& operator=(FlatHashSet&& other) noexcept
        {
            if (this != &other)
            {
                destroyAllAndFree();
                m_ctrl = std::move(other.m_ctrl);
                m_entries = other.m_entries;
                m_size = other.m_size;
                m_hasher = std::move(other.m_hasher);
                m_equal = std::move(other.m_equal);
                other.m_entries = nullptr;
                other.m_size = 0;
            }
            return *this;
        }

        ~FlatHashSet() noexcept { destroyAllAndFree(); }

        size_type size() const noexcept { return m_size; }
        size_type length() const noexcept { return m_size; }
        int count() const noexcept { return static_cast<int>(m_size); }
        bool isEmpty() const noexcept { return m_size == 0; }
        bool empty() const noexcept { return m_size == 0; }
        size_type capacity() const noexcept { return m_ctrl.size(); }

        void clear() noexcept
        {
            const size_type cap = m_ctrl.size();
            for (size_type i = 0; i < cap; ++i)
            {
                if (m_ctrl[i] != kEmpty)
                {
                    std::destroy_at(&m_entries[i]);
                    m_ctrl[i] = kEmpty;
                }
            }
            m_size = 0;
        }

        void reserve(size_type n)
        {
            if (n == 0) return;
            size_type cap = 16;
            while (cap * 3 < n * 4) cap <<= 1;
            if (cap > m_ctrl.size()) rehash(cap);
        }

        template <typename Key> const_iterator find(const Key& value) const
        {
            const size_type idx = findSlotIndex(value);
            return (idx == npos) ? end() : const_iterator(m_ctrl.data(), m_entries, idx, m_ctrl.size());
        }

        template <typename Key> bool contains(const Key& value) const { return findSlotIndex(value) != npos; }
        template <typename Key> size_type count(const Key& value) const { return contains(value) ? 1 : 0; }

        bool insert(const T& value) { return emplaceUnique(value); }
        bool insert(T&& value) { return emplaceUnique(std::move(value)); }

        template <typename Key> size_type erase(const Key& value)
        {
            const size_type idx = findSlotIndex(value);
            if (idx == npos) return 0;
            eraseAtSlot(idx);
            return 1;
        }

        template <typename Key> bool remove(const Key& value) { return erase(value) > 0; }

        FlatHashSet<T>& operator<<(const T& value) { insert(value); return *this; }
        FlatHashSet<T>& operator<<(T&& value) { insert(std::move(value)); return *this; }

        FlatHashSet<T>& unite(const FlatHashSet<T>& other)
        {
            if (this != &other && !other.isEmpty())
            {
                reserve(m_size + other.m_size);
                for (const auto& item : other)
                    insert(item);
            }
            return *this;
        }

        FlatHashSet<T>& intersect(const FlatHashSet<T>& other)
        {
            if (this == &other) return *this;
            if (other.isEmpty()) { clear(); return *this; }
            FlatHashSet<T> kept;
            kept.reserve(std::min(m_size, other.m_size));
            for (const auto& item : *this)
                if (other.contains(item))
                    kept.insert(item);
            *this = std::move(kept);
            return *this;
        }

        FlatHashSet<T>& subtract(const FlatHashSet<T>& other)
        {
            if (this == &other) { clear(); return *this; }
            for (const auto& item : other)
                remove(item);
            return *this;
        }

        List<T> values() const
        {
            List<T> out;
            out.reserve(m_size);
            for (const auto& item : *this)
                out.append(item);
            return out;
        }

        List<T> toList() const { return values(); }

        Set<T> toSet() const
        {
            Set<T> out;
            out.reserve(m_size);
            for (const auto& item : *this)
                out.insert(item);
            return out;
        }

        std::unordered_set<T> toStdUnorderedSet() const
        {
            std::unordered_set<T> out;
            out.reserve(m_size);
            for (const auto& item : *this)
                out.insert(item);
            return out;
        }

        std::set<T> toStdSet() const
        {
            std::set<T> out;
            for (const auto& item : *this)
                out.insert(item);
            return out;
        }

        const_iterator begin() const noexcept { return const_iterator(m_ctrl.data(), m_entries, 0, m_ctrl.size()); }
        const_iterator end() const noexcept { return const_iterator(m_ctrl.data(), m_entries, m_ctrl.size(), m_ctrl.size()); }

        bool operator==(const FlatHashSet<T>& other) const
        {
            if (m_size != other.m_size) return false;
            for (const auto& item : *this)
                if (!other.contains(item)) return false;
            return true;
        }

        bool operator!=(const FlatHashSet<T>& other) const { return !(*this == other); }

    private:
        static value_type* allocateEntries(size_type count)
        {
            if (count == 0) return nullptr;
            void* raw = ::operator new(count * sizeof(value_type), std::align_val_t{alignof(value_type)});
            return static_cast<value_type*>(raw);
        }

        static void deallocateEntries(value_type* ptr) noexcept
        {
            if (ptr) ::operator delete(ptr, std::align_val_t{alignof(value_type)});
        }

        void destroyAllAndFree() noexcept
        {
            const size_type cap = m_ctrl.size();
            for (size_type i = 0; i < cap; ++i)
                if (m_ctrl[i] != kEmpty) std::destroy_at(&m_entries[i]);
            deallocateEntries(m_entries);
            m_entries = nullptr;
            m_ctrl.clear();
            m_size = 0;
        }

        template <typename ValArg>
        bool emplaceUnique(ValArg&& val)
        {
            ensureCapacityForInsert();
            const size_type mask = m_ctrl.size() - 1;
            const std::size_t h = m_hasher(val);
            const std::uint8_t tag = makeCtrl(h);
            size_type idx = h & mask;
            while (m_ctrl[idx] != kEmpty)
            {
                if (m_ctrl[idx] == tag && m_equal(m_entries[idx], val))
                    return false;
                idx = (idx + 1) & mask;
            }
            m_ctrl[idx] = tag;
            std::construct_at(&m_entries[idx], std::forward<ValArg>(val));
            ++m_size;
            return true;
        }

        template <typename Key>
        size_type findSlotIndex(const Key& key) const
        {
            const size_type cap = m_ctrl.size();
            if (cap == 0 || m_size == 0) return npos;
            const size_type mask = cap - 1;
            const std::size_t h = m_hasher(key);
            const std::uint8_t tag = makeCtrl(h);
            size_type idx = h & mask;
            while (m_ctrl[idx] != kEmpty)
            {
                if (m_ctrl[idx] == tag && m_equal(m_entries[idx], key))
                    return idx;
                idx = (idx + 1) & mask;
            }
            return npos;
        }

        void ensureCapacityForInsert()
        {
            if (m_ctrl.empty()) rehash(16);
            else if ((m_size + 1) * 4 > m_ctrl.size() * 3) rehash(m_ctrl.size() * 2);
        }

        void rehash(size_type newCap)
        {
            std::vector<std::uint8_t> oldCtrl = std::move(m_ctrl);
            value_type* oldEntries = m_entries;
            const size_type oldCap = oldCtrl.size();
            m_ctrl.assign(newCap, kEmpty);
            m_entries = allocateEntries(newCap);
            m_size = 0;
            const size_type mask = newCap - 1;
            for (size_type i = 0; i < oldCap; ++i)
            {
                if (oldCtrl[i] == kEmpty) continue;
                size_type idx = m_hasher(oldEntries[i]) & mask;
                while (m_ctrl[idx] != kEmpty) idx = (idx + 1) & mask;
                m_ctrl[idx] = oldCtrl[i];
                std::construct_at(&m_entries[idx], std::move(oldEntries[i]));
                std::destroy_at(&oldEntries[i]);
                ++m_size;
            }
            deallocateEntries(oldEntries);
        }

        void eraseAtSlot(size_type hole)
        {
            const size_type mask = m_ctrl.size() - 1;
            size_type curr = (hole + 1) & mask;
            while (m_ctrl[curr] != kEmpty)
            {
                const size_type ideal = m_hasher(m_entries[curr]) & mask;
                const bool shouldMove = (hole < curr) ? (ideal <= hole || ideal > curr) : (ideal <= hole && ideal > curr);
                if (shouldMove)
                {
                    m_ctrl[hole] = m_ctrl[curr];
                    m_entries[hole] = std::move(m_entries[curr]);
                    hole = curr;
                }
                curr = (curr + 1) & mask;
            }
            m_ctrl[hole] = kEmpty;
            std::destroy_at(&m_entries[hole]);
            --m_size;
        }

        std::vector<std::uint8_t> m_ctrl;
        value_type* m_entries = nullptr;
        size_type m_size = 0;
        [[no_unique_address]] hasher m_hasher{};
        [[no_unique_address]] key_equal m_equal{};
    };

    template <typename T>
    inline FlatHashSet<T> Set<T>::toFlatHashSet() const
    {
        FlatHashSet<T> out;
        out.reserve(m_data.size());
        for (const auto& item : m_data)
            out.insert(item);
        return out;
    }

    template <typename T, std::size_t Extent = std::dynamic_extent> using Span = std::span<T, Extent>;

    template <typename T, std::size_t Extent, typename Pred>
        requires std::predicate<Pred, const T&>
    List<std::remove_cv_t<T>> where(Span<T, Extent> span, Pred pred)
    {
        List<std::remove_cv_t<T>> out;
        for (const auto& item : span)
        {
            if (pred(item))
                out.append(item);
        }
        return out;
    }

    template <typename T, std::size_t Extent>
    constexpr Span<T> limit(Span<T, Extent> span, sizetype maxCount) noexcept
    {
        return maxCount < span.size() ? Span<T>(span.data(), maxCount) : Span<T>(span.data(), span.size());
    }

    template <typename Container>
        requires requires(Container& c) {
            c.data();
            c.size();
        }
    constexpr auto asSpan(Container& c) noexcept
    {
        using Elem = std::remove_pointer_t<decltype(c.data())>;
        return Span<Elem>(c.data(), static_cast<sizetype>(c.size()));
    }

    template <typename Container>
        requires requires(const Container& c) {
            c.data();
            c.size();
        }
    constexpr auto asSpan(const Container& c) noexcept
    {
        using Elem = std::remove_pointer_t<decltype(c.data())>;
        return Span<Elem>(c.data(), static_cast<sizetype>(c.size()));
    }

    template <typename T>
    class Span2D
    {
    public:
        using element_type = T;
        using value_type = std::remove_cv_t<T>;
        using size_type = sizetype;
        using difference_type = std::ptrdiff_t;
        using pointer = T*;
        using const_pointer = const T*;
        using reference = T&;
        using const_reference = const T&;

        class RowIterator
        {
        public:
            using iterator_category = std::random_access_iterator_tag;
            using iterator_concept = std::random_access_iterator_tag;
            using value_type = Span<T>;
            using difference_type = std::ptrdiff_t;

            constexpr RowIterator() noexcept = default;
            constexpr RowIterator(const Span2D* owner, size_type rowIndex) noexcept
                : m_owner(owner)
                , m_row(rowIndex)
            {
            }

            Span<T> operator*() const noexcept { return m_owner->rowUnchecked(m_row); }
            Span<T> operator[](difference_type offset) const noexcept
            {
                return m_owner->rowUnchecked(static_cast<size_type>(static_cast<difference_type>(m_row) + offset));
            }

            constexpr RowIterator& operator++() noexcept { ++m_row; return *this; }
            constexpr RowIterator operator++(int) noexcept { RowIterator tmp = *this; ++m_row; return tmp; }
            constexpr RowIterator& operator--() noexcept { --m_row; return *this; }
            constexpr RowIterator operator--(int) noexcept { RowIterator tmp = *this; --m_row; return tmp; }
            constexpr RowIterator& operator+=(difference_type offset) noexcept
            {
                m_row = static_cast<size_type>(static_cast<difference_type>(m_row) + offset);
                return *this;
            }
            constexpr RowIterator& operator-=(difference_type offset) noexcept
            {
                m_row = static_cast<size_type>(static_cast<difference_type>(m_row) - offset);
                return *this;
            }

            friend constexpr RowIterator operator+(RowIterator it, difference_type offset) noexcept { it += offset; return it; }
            friend constexpr RowIterator operator+(difference_type offset, RowIterator it) noexcept { it += offset; return it; }
            friend constexpr RowIterator operator-(RowIterator it, difference_type offset) noexcept { it -= offset; return it; }
            friend constexpr difference_type operator-(const RowIterator& lhs, const RowIterator& rhs) noexcept
            {
                return static_cast<difference_type>(lhs.m_row) - static_cast<difference_type>(rhs.m_row);
            }
            friend constexpr bool operator==(const RowIterator& lhs, const RowIterator& rhs) noexcept = default;
            friend constexpr auto operator<=>(const RowIterator& lhs, const RowIterator& rhs) noexcept = default;

        private:
            const Span2D* m_owner = nullptr;
            size_type m_row = 0;
        };

        using iterator = RowIterator;
        using const_iterator = RowIterator;

        constexpr Span2D() noexcept = default;
        constexpr Span2D(T* ptr, size_type width, size_type height) noexcept
            : Span2D(ptr, width, height, width * sizeof(T))
        {
        }
        constexpr Span2D(T* ptr, size_type width, size_type height, size_type strideBytes) noexcept
        {
            if (ptr != nullptr && width > 0 && height > 0)
            {
                m_data = ptr;
                m_width = width;
                m_height = height;
                m_strideBytes = strideBytes;
            }
        }

        template <typename U>
            requires std::is_convertible_v<U (*)[], T (*)[]>
        constexpr Span2D(const Span2D<U>& other) noexcept
            : m_data(other.data()), m_width(other.width()), m_height(other.height()), m_strideBytes(other.strideBytes())
        {
        }

        constexpr T* data() const noexcept { return m_data; }
        constexpr size_type width() const noexcept { return m_width; }
        constexpr size_type height() const noexcept { return m_height; }
        constexpr size_type strideBytes() const noexcept { return m_strideBytes; }
        constexpr bool isEmpty() const noexcept { return m_data == nullptr || m_width == 0 || m_height == 0; }
        constexpr bool empty() const noexcept { return isEmpty(); }

        Span<T> row(size_type y) const
        {
            if (y >= m_height || m_data == nullptr)
                throw std::out_of_range("Span2D::row: row index out of range");
            return rowUnchecked(y);
        }

        T& at(size_type y, size_type x) const
        {
            if (y >= m_height || x >= m_width || m_data == nullptr)
                throw std::out_of_range("Span2D::at: index out of range");
            return rowUnchecked(y)[x];
        }

        T& operator()(size_type y, size_type x) const noexcept { return rowUnchecked(y)[x]; }

#if defined(__cpp_multidimensional_subscript) && __cpp_multidimensional_subscript >= 202110L
        T& operator[](size_type y, size_type x) const noexcept { return rowUnchecked(y)[x]; }
#endif

        Span2D<T> subrect(size_type x, size_type y, size_type w, size_type h) const noexcept
        {
            if (isEmpty() || x >= m_width || y >= m_height || w == 0 || h == 0)
                return {};
            const size_type clampedW = std::min(w, m_width - x);
            const size_type clampedH = std::min(h, m_height - y);
            return Span2D<T>(rowUnchecked(y).data() + x, clampedW, clampedH, m_strideBytes);
        }

        constexpr iterator begin() const noexcept { return iterator(this, 0); }
        constexpr iterator end() const noexcept { return iterator(this, m_height); }

    private:
        Span<T> rowUnchecked(size_type y) const noexcept
        {
            using BytePtr = std::conditional_t<std::is_const_v<T>, const std::byte*, std::byte*>;
            auto* baseBytes = reinterpret_cast<BytePtr>(m_data);
            return Span<T>(reinterpret_cast<T*>(baseBytes + y * m_strideBytes), m_width);
        }

        T* m_data = nullptr;
        size_type m_width = 0;
        size_type m_height = 0;
        size_type m_strideBytes = 0;
    };

    /// @brief Fixed-capacity FIFO circular buffer with optional inline stack storage.
    ///
    /// @code
    /// RingBuffer<int, 8> ring;
    /// ring.push(1);
    /// ring.push(2);
    /// int first = 0;
    /// ring.pop(first); // first == 1
    /// @endcode
    template <typename T, std::size_t InlineCapacity = 0>
    class RingBuffer
    {
    public:
        using value_type = T;
        using size_type = std::size_t;
        using difference_type = std::ptrdiff_t;

        RingBuffer() noexcept = default;

        explicit RingBuffer(size_type requestedCapacity)
        {
            if constexpr (InlineCapacity == 0)
            {
                allocateStorage(requestedCapacity);
            }
            else if (requestedCapacity > InlineCapacity)
            {
                throw std::length_error("RingBuffer requested capacity exceeds InlineCapacity");
            }
        }

        RingBuffer(const RingBuffer& other)
        {
            if constexpr (InlineCapacity == 0)
            {
                if (other.m_capacity > 0)
                    allocateStorage(other.m_capacity);
            }
            copyElementsFrom(other);
        }

        RingBuffer& operator=(const RingBuffer& other)
        {
            if (this == &other)
                return *this;

            clear();
            if constexpr (InlineCapacity == 0)
            {
                if (m_capacity != other.m_capacity)
                {
                    deallocateStorage();
                    if (other.m_capacity > 0)
                        allocateStorage(other.m_capacity);
                }
            }
            copyElementsFrom(other);
            return *this;
        }

        RingBuffer(RingBuffer&& other) noexcept(std::is_nothrow_move_constructible_v<T>)
        {
            if constexpr (InlineCapacity == 0)
            {
                m_heapData = other.m_heapData;
                m_capacity = other.m_capacity;
                m_mask = other.m_mask;
                m_head = other.m_head;
                m_tail = other.m_tail;
                m_size = other.m_size;

                other.m_heapData = nullptr;
                other.m_capacity = 0;
                other.m_mask = 0;
                other.m_head = 0;
                other.m_tail = 0;
                other.m_size = 0;
            }
            else
            {
                moveElementsFrom(other);
                other.clear();
            }
        }

        RingBuffer& operator=(RingBuffer&& other) noexcept(std::is_nothrow_move_constructible_v<T>)
        {
            if (this == &other)
                return *this;

            clear();
            if constexpr (InlineCapacity == 0)
            {
                deallocateStorage();
                m_heapData = other.m_heapData;
                m_capacity = other.m_capacity;
                m_mask = other.m_mask;
                m_head = other.m_head;
                m_tail = other.m_tail;
                m_size = other.m_size;

                other.m_heapData = nullptr;
                other.m_capacity = 0;
                other.m_mask = 0;
                other.m_head = 0;
                other.m_tail = 0;
                other.m_size = 0;
            }
            else
            {
                moveElementsFrom(other);
                other.clear();
            }
            return *this;
        }

        ~RingBuffer() noexcept
        {
            clear();
            if constexpr (InlineCapacity == 0)
                deallocateStorage();
        }

        constexpr size_type capacity() const noexcept
        {
            if constexpr (InlineCapacity > 0)
                return InlineCapacity;
            else
                return m_capacity;
        }

        size_type available() const noexcept { return m_size; }
        size_type size() const noexcept { return m_size; }
        size_type freeSpace() const noexcept { return capacity() - m_size; }
        bool isEmpty() const noexcept { return m_size == 0; }
        bool empty() const noexcept { return m_size == 0; }
        bool isFull() const noexcept { return m_size == capacity(); }

        void clear() noexcept
        {
            if constexpr (!std::is_trivially_destructible_v<T>)
            {
                T* buf = storagePtr();
                size_type idx = m_head;
                for (size_type i = 0; i < m_size; ++i)
                {
                    std::destroy_at(buf + idx);
                    idx = nextIndex(idx);
                }
            }
            m_head = 0;
            m_tail = 0;
            m_size = 0;
        }

        template <typename... Args>
        bool emplace(Args&&... args)
        {
            if (isFull())
                return false;

            std::construct_at(storagePtr() + m_tail, std::forward<Args>(args)...);
            m_tail = nextIndex(m_tail);
            ++m_size;
            return true;
        }

        bool push(const T& value) { return emplace(value); }
        bool push(T&& value) { return emplace(std::move(value)); }

        T* peek() noexcept { return m_size == 0 ? nullptr : (storagePtr() + m_head); }
        const T* peek() const noexcept { return m_size == 0 ? nullptr : (storagePtr() + m_head); }

        bool pop() noexcept
        {
            if (m_size == 0)
                return false;

            if constexpr (!std::is_trivially_destructible_v<T>)
                std::destroy_at(storagePtr() + m_head);

            m_head = nextIndex(m_head);
            --m_size;
            return true;
        }

        bool pop(T& out)
        {
            if (m_size == 0)
                return false;

            T* slot = storagePtr() + m_head;
            out = std::move(*slot);
            if constexpr (!std::is_trivially_destructible_v<T>)
                std::destroy_at(slot);

            m_head = nextIndex(m_head);
            --m_size;
            return true;
        }

        size_type writeBytes(Span<const T> src)
        {
            const size_type cap = capacity();
            if (cap == 0 || src.empty())
                return 0;

            const size_type toWrite = std::min<size_type>(src.size(), cap - m_size);
            if (toWrite == 0)
                return 0;

            T* dst = storagePtr();
            const size_type firstChunk = std::min<size_type>(toWrite, cap - m_tail);
            const size_type secondChunk = toWrite - firstChunk;

            if constexpr (std::is_trivially_copyable_v<T>)
            {
                std::memcpy(dst + m_tail, src.data(), firstChunk * sizeof(T));
                if (secondChunk > 0)
                    std::memcpy(dst, src.data() + firstChunk, secondChunk * sizeof(T));
            }
            else
            {
                for (size_type i = 0; i < firstChunk; ++i)
                    std::construct_at(dst + m_tail + i, src[i]);
                for (size_type i = 0; i < secondChunk; ++i)
                    std::construct_at(dst + i, src[firstChunk + i]);
            }

            m_tail = advanceIndex(m_tail, toWrite);
            m_size += toWrite;
            return toWrite;
        }

        size_type writeBytes(Span<const std::byte> src) requires std::same_as<T, std::uint8_t>
        {
            if (src.empty())
                return 0;
            return writeBytes(Span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(src.data()), src.size()));
        }

        template <typename BytesLike>
            requires std::same_as<T, std::uint8_t> &&
                     requires(const BytesLike& b) {
                         b.data();
                         b.size();
                     } &&
                     (!std::is_convertible_v<const BytesLike&, Span<const std::uint8_t>>) &&
                     (!std::is_convertible_v<const BytesLike&, Span<const std::byte>>)
        size_type writeBytes(const BytesLike& src) noexcept
        {
            const auto len = static_cast<size_type>(src.size());
            if (len == 0)
                return 0;
            return writeBytes(Span<const std::uint8_t>(
                reinterpret_cast<const std::uint8_t*>(src.data()), len
            ));
        }

        size_type readBytes(Span<T> dst)
        {
            const size_type cap = capacity();
            if (cap == 0 || dst.empty() || m_size == 0)
                return 0;

            const size_type toRead = std::min<size_type>(dst.size(), m_size);
            T* src = storagePtr();
            const size_type firstChunk = std::min<size_type>(toRead, cap - m_head);
            const size_type secondChunk = toRead - firstChunk;

            if constexpr (std::is_trivially_copyable_v<T>)
            {
                std::memcpy(dst.data(), src + m_head, firstChunk * sizeof(T));
                if (secondChunk > 0)
                    std::memcpy(dst.data() + firstChunk, src, secondChunk * sizeof(T));
            }
            else
            {
                for (size_type i = 0; i < firstChunk; ++i)
                {
                    dst[i] = std::move(src[m_head + i]);
                    if constexpr (!std::is_trivially_destructible_v<T>)
                        std::destroy_at(src + m_head + i);
                }
                for (size_type i = 0; i < secondChunk; ++i)
                {
                    dst[firstChunk + i] = std::move(src[i]);
                    if constexpr (!std::is_trivially_destructible_v<T>)
                        std::destroy_at(src + i);
                }
            }

            m_head = advanceIndex(m_head, toRead);
            m_size -= toRead;
            return toRead;
        }

        size_type readBytes(Span<std::byte> dst) requires std::same_as<T, std::uint8_t>
        {
            if (dst.empty())
                return 0;
            return readBytes(Span<std::uint8_t>(reinterpret_cast<std::uint8_t*>(dst.data()), dst.size()));
        }

        template <typename BytesOut = ByteArray>
            requires std::same_as<T, std::uint8_t>
        BytesOut readBytes(size_type maxBytes)
        {
            const size_type toRead = std::min<size_type>(maxBytes, available());
            if (toRead == 0)
                return {};

            using OutSize = decltype(std::declval<const BytesOut&>().size());
            BytesOut out(static_cast<OutSize>(toRead), '\0');
            const size_type actual = readBytes(Span<std::uint8_t>(
                reinterpret_cast<std::uint8_t*>(out.data()), toRead
            ));
            if (actual < toRead)
                out.resize(static_cast<OutSize>(actual));
            return out;
        }

    private:
        T* storagePtr() noexcept
        {
            if constexpr (InlineCapacity > 0)
                return std::launder(reinterpret_cast<T*>(m_inlineStorage));
            else
                return m_heapData;
        }

        const T* storagePtr() const noexcept
        {
            if constexpr (InlineCapacity > 0)
                return std::launder(reinterpret_cast<const T*>(m_inlineStorage));
            else
                return m_heapData;
        }

        size_type nextIndex(size_type idx) const noexcept
        {
            if constexpr (InlineCapacity > 0)
            {
                if constexpr ((InlineCapacity & (InlineCapacity - 1)) == 0)
                    return (idx + 1) & (InlineCapacity - 1);
                else
                    return (idx + 1 == InlineCapacity) ? 0 : (idx + 1);
            }
            else
            {
                if (m_mask != 0)
                    return (idx + 1) & m_mask;
                return (idx + 1 == m_capacity) ? 0 : (idx + 1);
            }
        }

        size_type advanceIndex(size_type idx, size_type step) const noexcept
        {
            if constexpr (InlineCapacity > 0)
            {
                if constexpr ((InlineCapacity & (InlineCapacity - 1)) == 0)
                    return (idx + step) & (InlineCapacity - 1);
                else
                    return (idx + step) % InlineCapacity;
            }
            else
            {
                if (m_mask != 0)
                    return (idx + step) & m_mask;
                return (idx + step) % m_capacity;
            }
        }

        void allocateStorage(size_type cap)
        {
            if constexpr (InlineCapacity == 0)
            {
                if (cap == 0)
                    return;
                m_heapData = static_cast<T*>(::operator new(sizeof(T) * cap, std::align_val_t{alignof(T)}));
                m_capacity = cap;
                m_mask = ((cap & (cap - 1)) == 0) ? (cap - 1) : 0;
            }
        }

        void deallocateStorage() noexcept
        {
            if constexpr (InlineCapacity == 0)
            {
                if (m_heapData != nullptr)
                {
                    ::operator delete(m_heapData, std::align_val_t{alignof(T)});
                    m_heapData = nullptr;
                }
                m_capacity = 0;
                m_mask = 0;
            }
        }

        void copyElementsFrom(const RingBuffer& other)
        {
            const T* src = other.storagePtr();
            size_type idx = other.m_head;
            for (size_type i = 0; i < other.m_size; ++i)
            {
                emplace(src[idx]);
                idx = other.nextIndex(idx);
            }
        }

        void moveElementsFrom(RingBuffer& other)
        {
            T* src = other.storagePtr();
            size_type idx = other.m_head;
            for (size_type i = 0; i < other.m_size; ++i)
            {
                emplace(std::move(src[idx]));
                idx = other.nextIndex(idx);
            }
        }

        struct EmptyStorage
        {
        };

        alignas(T) std::conditional_t<(InlineCapacity > 0), std::byte[(InlineCapacity > 0 ? sizeof(T) * InlineCapacity : 1)], EmptyStorage>
            m_inlineStorage{};
        [[no_unique_address]] std::conditional_t<(InlineCapacity == 0), T*, EmptyStorage> m_heapData{};
        [[no_unique_address]] std::conditional_t<(InlineCapacity == 0), size_type, EmptyStorage> m_capacity{};
        [[no_unique_address]] std::conditional_t<(InlineCapacity == 0), size_type, EmptyStorage> m_mask{};
        size_type m_head = 0;
        size_type m_tail = 0;
        size_type m_size = 0;
    };

    template <std::size_t InlineCapacity = 0>
    using BasicByteRingBuffer = RingBuffer<std::uint8_t, InlineCapacity>;

    using ByteRingBuffer = RingBuffer<std::uint8_t, 0>;

    struct ItemExpr
    {
        static constexpr Detail::QueryProj<Detail::PairKeyFn> Key{Detail::PairKeyFn{}};
        static constexpr Detail::QueryProj<Detail::PairValueFn> Value{Detail::PairValueFn{}};
        static constexpr Detail::QueryProj<Detail::ItemIndexFn> index{Detail::ItemIndexFn{}};
        static constexpr Detail::QueryProj<Detail::ItemTotalFn> total{Detail::ItemTotalFn{}};

        static constexpr auto selfProj() noexcept
        {
            return Detail::makeQueryProj([](const auto& item) -> decltype(auto) { return (item); });
        }

        template <typename MemberPtr>
            requires std::is_member_pointer_v<MemberPtr>
        constexpr auto operator()(MemberPtr memberPtr) const noexcept
        {
            return Detail::makeQueryProj([m = memberPtr](const auto& item) -> decltype(auto) {
                return std::invoke(m, Detail::unwrapQueryItem(item));
            });
        }

        template <typename KeyType>
        constexpr auto operator[](KeyType key) const
        {
            auto projFn = [k = std::move(key)](const auto& item) -> decltype(auto)
                requires requires(const decltype(item)& x, const KeyType& kv) { Detail::unwrapQueryItem(x)[kv]; }
            {
                return Detail::unwrapQueryItem(item)[k];
            };
            return Detail::QueryProj<decltype(projFn)>{std::move(projFn)};
        }

        constexpr auto trimmed() const { return selfProj().trimmed(); }
        constexpr auto left(std::size_t n) const { return selfProj().left(n); }
        constexpr auto right(std::size_t n) const { return selfProj().right(n); }
        constexpr auto first(std::size_t n) const { return selfProj().first(n); }
        constexpr auto last(std::size_t n) const { return selfProj().last(n); }
        constexpr auto mid(std::size_t pos, std::size_t len = static_cast<std::size_t>(-1)) const
        {
            return selfProj().mid(pos, len);
        }
        constexpr auto split(char sep, int behavior = 0) const { return selfProj().split(sep, behavior); }
        template <typename Sep> constexpr auto splitOnce(Sep sep) const { return selfProj().splitOnce(std::move(sep)); }
        template <typename Chars> constexpr auto splitOnceAny(Chars chars) const { return selfProj().splitOnceAny(std::move(chars)); }
        template <typename S> constexpr auto startsWith(S prefix, int cs = 1) const { return selfProj().startsWith(std::move(prefix), cs); }
        template <typename S> constexpr auto endsWith(S suffix, int cs = 1) const { return selfProj().endsWith(std::move(suffix), cs); }
        template <typename S> constexpr auto contains(S needle, int cs = 1) const { return selfProj().contains(std::move(needle), cs); }
        template <typename S> constexpr auto matchesWildcard(S pattern, int cs = 1) const { return selfProj().matchesWildcard(std::move(pattern), cs); }
        constexpr auto isEmpty() const { return selfProj().isEmpty(); }
        constexpr auto isBlank() const { return selfProj().isBlank(); }
        constexpr auto isLetter() const { return selfProj().isLetter(); }
        constexpr auto isDigit() const { return selfProj().isDigit(); }
        constexpr auto isAlphaNumeric() const { return selfProj().isAlphaNumeric(); }
        constexpr auto isSpace() const { return selfProj().isSpace(); }
        constexpr auto size() const { return selfProj().size(); }
        template <typename Path> constexpr auto atPath(Path path) const { return selfProj().atPath(std::move(path)); }
        constexpr auto toBool() const { return selfProj().toBool(); }
        constexpr auto toBool(bool defaultValue) const { return selfProj().toBool(defaultValue); }
        constexpr auto toInt() const { return selfProj().toInt(); }
        constexpr auto toInt(int arg) const { return selfProj().toInt(arg); }
        constexpr auto toLongLong() const { return selfProj().toLongLong(); }
        template <typename T> constexpr auto toLongLong(T arg) const { return selfProj().toLongLong(arg); }
        constexpr auto toDouble() const { return selfProj().toDouble(); }
        constexpr auto toDouble(double defaultValue) const { return selfProj().toDouble(defaultValue); }
        constexpr auto toString() const { return selfProj().toString(); }
        template <typename T> constexpr auto toString(T defaultValue) const { return selfProj().toString(std::move(defaultValue)); }
        constexpr auto toDateTime() const;
        template <typename Fmt> constexpr auto toDateTime(Fmt format) const;
        constexpr auto toDate() const;
        template <typename Fmt> constexpr auto toDate(Fmt format) const;
        constexpr auto toTime() const;
        template <typename Fmt> constexpr auto toTime(Fmt format) const;

        constexpr auto path() const { return selfProj().path(); }
        constexpr auto compressedSize() const { return selfProj().compressedSize(); }
        constexpr auto isFile() const { return selfProj().isFile(); }
        constexpr auto isDir() const { return selfProj().isDir(); }
        constexpr auto exists() const { return selfProj().exists(); }
        constexpr auto suffix() const { return selfProj().suffix(); }
        constexpr auto fileName() const { return selfProj().fileName(); }
        constexpr auto lastModified() const { return selfProj().lastModified(); }
        constexpr auto birthTime() const { return selfProj().birthTime(); }
        constexpr auto lastRead() const { return selfProj().lastRead(); }

        constexpr auto isValid() const { return selfProj().isValid(); }
        constexpr auto isToday() const { return selfProj().isToday(); }
        constexpr auto year() const { return selfProj().year(); }
        constexpr auto month() const { return selfProj().month(); }
        constexpr auto day() const { return selfProj().day(); }
        constexpr auto dayOfWeek() const { return selfProj().dayOfWeek(); }
        constexpr auto dayOfYear() const { return selfProj().dayOfYear(); }
        constexpr auto hour() const { return selfProj().hour(); }
        constexpr auto minute() const { return selfProj().minute(); }
        constexpr auto second() const { return selfProj().second(); }
        constexpr auto msec() const { return selfProj().msec(); }
        template <typename Other> constexpr auto daysTo(Other other) const { return selfProj().daysTo(std::move(other)); }
        template <typename Other> constexpr auto secsTo(Other other) const { return selfProj().secsTo(std::move(other)); }
        template <typename Other> constexpr auto msecsTo(Other other) const { return selfProj().msecsTo(std::move(other)); }

        constexpr auto isObject() const { return selfProj().isObject(); }
        constexpr auto isArray() const { return selfProj().isArray(); }
        constexpr auto isNull() const { return selfProj().isNull(); }
        constexpr auto isString() const { return selfProj().isString(); }
        constexpr auto isNumber() const { return selfProj().isNumber(); }
        constexpr auto isBool() const { return selfProj().isBool(); }

        constexpr auto id() const { return selfProj().id(); }
        constexpr auto name() const { return selfProj().name(); }
        constexpr auto interval() const { return selfProj().interval(); }
        constexpr auto isRunning() const { return selfProj().isRunning(); }
        constexpr auto isFinished() const { return selfProj().isFinished(); }
        constexpr auto isInterruptionRequested() const { return selfProj().isInterruptionRequested(); }

        template <typename V>
        constexpr auto operator==(V rhs) const
        {
            return Detail::makeQueryPred([rhs = std::move(rhs)](const auto& item)
                                         requires requires(const decltype(item)& x, const V& v) { x == v; }
                                         { return Detail::queryEq(item, rhs); });
        }

        template <typename V>
        constexpr auto operator!=(V rhs) const
        {
            return Detail::makeQueryPred([rhs = std::move(rhs)](const auto& item)
                                         requires requires(const decltype(item)& x, const V& v) { x != v; }
                                         { return Detail::queryNe(item, rhs); });
        }

        template <typename V>
        constexpr auto operator<(V rhs) const
        {
            return Detail::makeQueryPred([rhs = std::move(rhs)](const auto& item)
                                         requires requires(const decltype(item)& x, const V& v) { x < v; }
                                         { return Detail::queryLt(item, rhs); });
        }

        template <typename V>
        constexpr auto operator<=(V rhs) const
        {
            return Detail::makeQueryPred([rhs = std::move(rhs)](const auto& item)
                                         requires requires(const decltype(item)& x, const V& v) { x <= v; }
                                         { return Detail::queryLe(item, rhs); });
        }

        template <typename V>
        constexpr auto operator>(V rhs) const
        {
            return Detail::makeQueryPred([rhs = std::move(rhs)](const auto& item)
                                         requires requires(const decltype(item)& x, const V& v) { x > v; }
                                         { return Detail::queryGt(item, rhs); });
        }

        template <typename V>
        constexpr auto operator>=(V rhs) const
        {
            return Detail::makeQueryPred([rhs = std::move(rhs)](const auto& item)
                                         requires requires(const decltype(item)& x, const V& v) { x >= v; }
                                         { return Detail::queryGe(item, rhs); });
        }

        template <typename Lo, typename Hi>
        constexpr auto between(Lo lo, Hi hi) const
        {
            return Detail::makeQueryPred([lo = std::move(lo), hi = std::move(hi)](const auto& item)
                                         requires requires(const decltype(item)& x, const Lo& a, const Hi& b) {
                                             x >= a && x <= b;
                                         }
                                         { return Detail::queryGe(item, lo) && Detail::queryLe(item, hi); });
        }

        template <typename... Vs>
        constexpr auto in(Vs... values) const
        {
            return Detail::makeQueryPred([tup = std::make_tuple(std::move(values)...)](const auto& item)
                                         {
                                             return std::apply([&item](const auto&... elems) { return (Detail::queryEq(item, elems) || ...); },
                                                               tup);
                                         });
        }
    };

    inline constexpr ItemExpr Item{};
} // namespace Kite

namespace std::ranges
{
    template <>
    inline constexpr bool enable_borrowed_range<Kite::StringView> = true;

    template <>
    inline constexpr bool enable_borrowed_range<Kite::ByteArrayView> = true;

    template <typename T>
    inline constexpr bool enable_borrowed_range<Kite::Span2D<T>> = true;
} // namespace std::ranges

#if defined(__GLIBCXX__)
namespace std
{
    template <typename K>
    struct __is_fast_hash<Kite::Detail::TransparentHash<K>> : std::false_type {};
} // namespace std
#endif
