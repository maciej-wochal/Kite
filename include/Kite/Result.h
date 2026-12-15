// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "String.h"

#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>

#if defined(__has_include)
#if __has_include(<expected>) && \
    ((defined(_MSVC_LANG) && _MSVC_LANG >= 202302L) || (!defined(_MSVC_LANG) && __cplusplus >= 202302L))
#include <expected>
#endif
#endif

namespace Kite
{
    struct Error
    {
        int code = 0;
        String message;
        String category;

        explicit operator bool() const noexcept
        {
            return code != 0 || !message.isEmpty() || !category.isEmpty();
        }

        bool operator==(const Error& other) const noexcept = default;
    };

    template <typename E>
    struct Unexpected
    {
        E value;

        constexpr explicit Unexpected(const E& err) : value(err) {}
        constexpr explicit Unexpected(E&& err) noexcept(std::is_nothrow_move_constructible_v<E>)
            : value(std::move(err))
        {
        }
    };

    template <typename E>
    constexpr Unexpected<std::decay_t<E>> makeUnexpected(E&& err)
    {
        return Unexpected<std::decay_t<E>>(std::forward<E>(err));
    }

    template <typename T, typename E = Error>
    class Result;

    namespace Detail
    {
        template <typename T>
        struct IsResult : std::false_type
        {
        };

        template <typename T, typename E>
        struct IsResult<Result<T, E>> : std::true_type
        {
        };

        template <typename T>
        inline constexpr bool is_result_v = IsResult<std::remove_cvref_t<T>>::value;

        template <typename T>
        struct IsUnexpected : std::false_type
        {
        };

        template <typename E>
        struct IsUnexpected<Unexpected<E>> : std::true_type
        {
        };

        template <typename T>
        inline constexpr bool is_unexpected_v = IsUnexpected<std::remove_cvref_t<T>>::value;
    } // namespace Detail

    template <typename T, typename E>
    class Result
    {
    public:
        using value_type = T;
        using error_type = E;

        static Result ok(const T& value)
        {
            return Result(InPlaceValueTag{}, value);
        }

        static Result ok(T&& value) noexcept(std::is_nothrow_move_constructible_v<T>)
        {
            return Result(InPlaceValueTag{}, std::move(value));
        }

        static Result err(const E& error)
        {
            return Result(InPlaceErrorTag{}, error);
        }

        static Result err(E&& error) noexcept(std::is_nothrow_move_constructible_v<E>)
        {
            return Result(InPlaceErrorTag{}, std::move(error));
        }

        template <typename U = T>
            requires(!Detail::is_result_v<U> && !Detail::is_unexpected_v<U> && !std::is_same_v<std::remove_cvref_t<U>, E> &&
                     std::is_constructible_v<T, U>)
        Result(U&& value) noexcept(std::is_nothrow_constructible_v<T, U>) : m_hasValue(true)
        {
            std::construct_at(&m_storage.val, std::forward<U>(value));
        }

        template <typename G = E>
            requires(!Detail::is_result_v<G> && !Detail::is_unexpected_v<G> && !std::is_same_v<T, E> &&
                     !std::is_constructible_v<T, G> && std::is_constructible_v<E, G>)
        Result(G&& error) noexcept(std::is_nothrow_constructible_v<E, G>) : m_hasValue(false)
        {
            std::construct_at(&m_storage.err, std::forward<G>(error));
        }

        template <typename G>
            requires std::is_constructible_v<E, const G&>
        Result(const Unexpected<G>& unexp) : m_hasValue(false)
        {
            std::construct_at(&m_storage.err, unexp.value);
        }

        template <typename G>
            requires std::is_constructible_v<E, G>
        Result(Unexpected<G>&& unexp) noexcept(std::is_nothrow_constructible_v<E, G>) : m_hasValue(false)
        {
            std::construct_at(&m_storage.err, std::move(unexp.value));
        }

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L
        Result(const std::expected<T, E>& expectedVal) : m_hasValue(expectedVal.has_value())
        {
            if (m_hasValue)
                std::construct_at(&m_storage.val, *expectedVal);
            else
                std::construct_at(&m_storage.err, expectedVal.error());
        }

        Result(std::expected<T, E>&& expectedVal) noexcept(
            std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_constructible_v<E>
        )
            : m_hasValue(expectedVal.has_value())
        {
            if (m_hasValue)
                std::construct_at(&m_storage.val, std::move(*expectedVal));
            else
                std::construct_at(&m_storage.err, std::move(expectedVal.error()));
        }

        std::expected<T, E> toStdExpected() const &
        {
            if (m_hasValue)
                return std::expected<T, E>(m_storage.val);
            return std::expected<T, E>(std::unexpect, m_storage.err);
        }

        std::expected<T, E> toStdExpected() &&
        {
            if (m_hasValue)
                return std::expected<T, E>(std::move(m_storage.val));
            return std::expected<T, E>(std::unexpect, std::move(m_storage.err));
        }

        operator std::expected<T, E>() const &
        {
            return toStdExpected();
        }

        operator std::expected<T, E>() &&
        {
            return std::move(*this).toStdExpected();
        }
#endif

        Result(const Result& other) : m_hasValue(other.m_hasValue)
        {
            if (m_hasValue)
                std::construct_at(&m_storage.val, other.m_storage.val);
            else
                std::construct_at(&m_storage.err, other.m_storage.err);
        }

        Result(Result&& other) noexcept(
            std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_constructible_v<E>
        )
            : m_hasValue(other.m_hasValue)
        {
            if (m_hasValue)
                std::construct_at(&m_storage.val, std::move(other.m_storage.val));
            else
                std::construct_at(&m_storage.err, std::move(other.m_storage.err));
        }

        Result& operator=(const Result& other)
        {
            if (this == &other)
                return *this;

            if (m_hasValue && other.m_hasValue)
            {
                m_storage.val = other.m_storage.val;
            }
            else if (!m_hasValue && !other.m_hasValue)
            {
                m_storage.err = other.m_storage.err;
            }
            else
            {
                destroyActive();
                m_hasValue = other.m_hasValue;
                if (m_hasValue)
                    std::construct_at(&m_storage.val, other.m_storage.val);
                else
                    std::construct_at(&m_storage.err, other.m_storage.err);
            }
            return *this;
        }

        Result& operator=(Result&& other) noexcept(
            std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T> &&
            std::is_nothrow_move_constructible_v<E> && std::is_nothrow_move_assignable_v<E>
        )
        {
            if (this == &other)
                return *this;

            if (m_hasValue && other.m_hasValue)
            {
                m_storage.val = std::move(other.m_storage.val);
            }
            else if (!m_hasValue && !other.m_hasValue)
            {
                m_storage.err = std::move(other.m_storage.err);
            }
            else
            {
                destroyActive();
                m_hasValue = other.m_hasValue;
                if (m_hasValue)
                    std::construct_at(&m_storage.val, std::move(other.m_storage.val));
                else
                    std::construct_at(&m_storage.err, std::move(other.m_storage.err));
            }
            return *this;
        }

        ~Result() noexcept
        {
            destroyActive();
        }
        bool hasValue() const noexcept { return m_hasValue; }
        bool isOk() const noexcept { return m_hasValue; }
        bool isErr() const noexcept { return !m_hasValue; }
        explicit operator bool() const noexcept { return m_hasValue; }

        T& value() &
        {
            if (!m_hasValue)
                throw std::logic_error("Kite::Result::value() called on error Result");
            return m_storage.val;
        }

        const T& value() const &
        {
            if (!m_hasValue)
                throw std::logic_error("Kite::Result::value() called on error Result");
            return m_storage.val;
        }

        T&& value() &&
        {
            if (!m_hasValue)
                throw std::logic_error("Kite::Result::value() called on error Result");
            return std::move(m_storage.val);
        }

        const T&& value() const &&
        {
            if (!m_hasValue)
                throw std::logic_error("Kite::Result::value() called on error Result");
            return std::move(m_storage.val);
        }

        T& operator*() & { return value(); }
        const T& operator*() const & { return value(); }
        T&& operator*() && { return std::move(*this).value(); }

        T* operator->() noexcept { return m_hasValue ? &m_storage.val : nullptr; }
        const T* operator->() const noexcept { return m_hasValue ? &m_storage.val : nullptr; }

        template <typename U>
        T valueOr(U&& defaultVal) const &
        {
            if (m_hasValue)
                return m_storage.val;
            return static_cast<T>(std::forward<U>(defaultVal));
        }

        template <typename U>
        T valueOr(U&& defaultVal) &&
        {
            if (m_hasValue)
                return std::move(m_storage.val);
            return static_cast<T>(std::forward<U>(defaultVal));
        }

        E& error() &
        {
            if (m_hasValue)
                throw std::logic_error("Kite::Result::error() called on ok Result");
            return m_storage.err;
        }

        const E& error() const &
        {
            if (m_hasValue)
                throw std::logic_error("Kite::Result::error() called on ok Result");
            return m_storage.err;
        }

        E&& error() &&
        {
            if (m_hasValue)
                throw std::logic_error("Kite::Result::error() called on ok Result");
            return std::move(m_storage.err);
        }

        template <typename Fn>
        auto map(Fn&& fn) const &
        {
            using RawRet = std::invoke_result_t<Fn, const T&>;
            using U = std::remove_cvref_t<RawRet>;
            if constexpr (std::is_void_v<RawRet>)
            {
                if (!m_hasValue)
                    return Result<void, E>::err(m_storage.err);
                std::forward<Fn>(fn)(m_storage.val);
                return Result<void, E>::ok();
            }
            else
            {
                if (!m_hasValue)
                    return Result<U, E>::err(m_storage.err);
                return Result<U, E>::ok(std::forward<Fn>(fn)(m_storage.val));
            }
        }

        template <typename Fn>
        auto map(Fn&& fn) &&
        {
            using RawRet = std::invoke_result_t<Fn, T&&>;
            using U = std::remove_cvref_t<RawRet>;
            if constexpr (std::is_void_v<RawRet>)
            {
                if (!m_hasValue)
                    return Result<void, E>::err(std::move(m_storage.err));
                std::forward<Fn>(fn)(std::move(m_storage.val));
                return Result<void, E>::ok();
            }
            else
            {
                if (!m_hasValue)
                    return Result<U, E>::err(std::move(m_storage.err));
                return Result<U, E>::ok(std::forward<Fn>(fn)(std::move(m_storage.val)));
            }
        }

        template <typename Fn>
        auto andThen(Fn&& fn) const &
        {
            using NextResult = std::remove_cvref_t<std::invoke_result_t<Fn, const T&>>;
            static_assert(Detail::is_result_v<NextResult>, "andThen callback must return a Kite::Result");
            if (!m_hasValue)
                return NextResult::err(m_storage.err);
            return std::forward<Fn>(fn)(m_storage.val);
        }

        template <typename Fn>
        auto andThen(Fn&& fn) &&
        {
            using NextResult = std::remove_cvref_t<std::invoke_result_t<Fn, T&&>>;
            static_assert(Detail::is_result_v<NextResult>, "andThen callback must return a Kite::Result");
            if (!m_hasValue)
                return NextResult::err(std::move(m_storage.err));
            return std::forward<Fn>(fn)(std::move(m_storage.val));
        }

        template <typename Fn>
        auto orElse(Fn&& fn) const &
        {
            using RawRet = std::invoke_result_t<Fn, const E&>;
            using Ret = std::remove_cvref_t<RawRet>;
            if constexpr (Detail::is_result_v<Ret>)
            {
                if (m_hasValue)
                    return Ret::ok(m_storage.val);
                return std::forward<Fn>(fn)(m_storage.err);
            }
            else if constexpr (std::is_void_v<RawRet>)
            {
                if (!m_hasValue)
                    std::forward<Fn>(fn)(m_storage.err);
                return *this;
            }
            else
            {
                if (m_hasValue)
                    return Result<T, Ret>::ok(m_storage.val);
                return Result<T, Ret>::err(std::forward<Fn>(fn)(m_storage.err));
            }
        }

        template <typename Fn>
        auto orElse(Fn&& fn) &&
        {
            using RawRet = std::invoke_result_t<Fn, E&&>;
            using Ret = std::remove_cvref_t<RawRet>;
            if constexpr (Detail::is_result_v<Ret>)
            {
                if (m_hasValue)
                    return Ret::ok(std::move(m_storage.val));
                return std::forward<Fn>(fn)(std::move(m_storage.err));
            }
            else if constexpr (std::is_void_v<RawRet>)
            {
                if (!m_hasValue)
                    std::forward<Fn>(fn)(std::move(m_storage.err));
                return std::move(*this);
            }
            else
            {
                if (m_hasValue)
                    return Result<T, Ret>::ok(std::move(m_storage.val));
                return Result<T, Ret>::err(std::forward<Fn>(fn)(std::move(m_storage.err)));
            }
        }

    private:
        struct InPlaceValueTag
        {
        };
        struct InPlaceErrorTag
        {
        };

        template <typename... Args>
        explicit Result(InPlaceValueTag, Args&&... args) : m_hasValue(true)
        {
            std::construct_at(&m_storage.val, std::forward<Args>(args)...);
        }

        template <typename... Args>
        explicit Result(InPlaceErrorTag, Args&&... args) : m_hasValue(false)
        {
            std::construct_at(&m_storage.err, std::forward<Args>(args)...);
        }

        void destroyActive() noexcept
        {
            if (m_hasValue)
                std::destroy_at(&m_storage.val);
            else
                std::destroy_at(&m_storage.err);
        }

        union Storage
        {
            T val;
            E err;

            Storage() noexcept {}
            ~Storage() noexcept {}
        };

        Storage m_storage;
        bool m_hasValue = false;
    };
    template <typename E>
    class Result<void, E>
    {
    public:
        using value_type = void;
        using error_type = E;

        static Result ok() noexcept
        {
            return Result();
        }

        static Result err(const E& error)
        {
            return Result(error);
        }

        static Result err(E&& error) noexcept(std::is_nothrow_move_constructible_v<E>)
        {
            return Result(std::move(error));
        }

        Result() noexcept : m_hasValue(true) {}

        template <typename G = E>
            requires(!Detail::is_result_v<G> && !Detail::is_unexpected_v<G> && std::is_constructible_v<E, G>)
        Result(G&& error) noexcept(std::is_nothrow_constructible_v<E, G>) : m_hasValue(false)
        {
            std::construct_at(&m_storage.err, std::forward<G>(error));
        }

        template <typename G>
            requires std::is_constructible_v<E, const G&>
        Result(const Unexpected<G>& unexp) : m_hasValue(false)
        {
            std::construct_at(&m_storage.err, unexp.value);
        }

        template <typename G>
            requires std::is_constructible_v<E, G>
        Result(Unexpected<G>&& unexp) noexcept(std::is_nothrow_constructible_v<E, G>) : m_hasValue(false)
        {
            std::construct_at(&m_storage.err, std::move(unexp.value));
        }

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L
        Result(const std::expected<void, E>& expectedVal) : m_hasValue(expectedVal.has_value())
        {
            if (!m_hasValue)
                std::construct_at(&m_storage.err, expectedVal.error());
        }

        Result(std::expected<void, E>&& expectedVal) noexcept(std::is_nothrow_move_constructible_v<E>)
            : m_hasValue(expectedVal.has_value())
        {
            if (!m_hasValue)
                std::construct_at(&m_storage.err, std::move(expectedVal.error()));
        }

        std::expected<void, E> toStdExpected() const &
        {
            if (m_hasValue)
                return std::expected<void, E>();
            return std::expected<void, E>(std::unexpect, m_storage.err);
        }

        std::expected<void, E> toStdExpected() &&
        {
            if (m_hasValue)
                return std::expected<void, E>();
            return std::expected<void, E>(std::unexpect, std::move(m_storage.err));
        }

        operator std::expected<void, E>() const &
        {
            return toStdExpected();
        }

        operator std::expected<void, E>() &&
        {
            return std::move(*this).toStdExpected();
        }
#endif

        Result(const Result& other) : m_hasValue(other.m_hasValue)
        {
            if (!m_hasValue)
                std::construct_at(&m_storage.err, other.m_storage.err);
        }

        Result(Result&& other) noexcept(std::is_nothrow_move_constructible_v<E>) : m_hasValue(other.m_hasValue)
        {
            if (!m_hasValue)
                std::construct_at(&m_storage.err, std::move(other.m_storage.err));
        }

        Result& operator=(const Result& other)
        {
            if (this == &other)
                return *this;

            if (!m_hasValue && !other.m_hasValue)
            {
                m_storage.err = other.m_storage.err;
            }
            else if (!m_hasValue && other.m_hasValue)
            {
                std::destroy_at(&m_storage.err);
                m_hasValue = true;
            }
            else if (m_hasValue && !other.m_hasValue)
            {
                std::construct_at(&m_storage.err, other.m_storage.err);
                m_hasValue = false;
            }
            return *this;
        }

        Result& operator=(Result&& other) noexcept(
            std::is_nothrow_move_constructible_v<E> && std::is_nothrow_move_assignable_v<E>
        )
        {
            if (this == &other)
                return *this;

            if (!m_hasValue && !other.m_hasValue)
            {
                m_storage.err = std::move(other.m_storage.err);
            }
            else if (!m_hasValue && other.m_hasValue)
            {
                std::destroy_at(&m_storage.err);
                m_hasValue = true;
            }
            else if (m_hasValue && !other.m_hasValue)
            {
                std::construct_at(&m_storage.err, std::move(other.m_storage.err));
                m_hasValue = false;
            }
            return *this;
        }

        ~Result() noexcept
        {
            if (!m_hasValue)
                std::destroy_at(&m_storage.err);
        }

        bool hasValue() const noexcept { return m_hasValue; }
        bool isOk() const noexcept { return m_hasValue; }
        bool isErr() const noexcept { return !m_hasValue; }
        explicit operator bool() const noexcept { return m_hasValue; }

        void value() const
        {
            if (!m_hasValue)
                throw std::logic_error("Kite::Result::value() called on error Result");
        }

        E& error() &
        {
            if (m_hasValue)
                throw std::logic_error("Kite::Result::error() called on ok Result");
            return m_storage.err;
        }

        const E& error() const &
        {
            if (m_hasValue)
                throw std::logic_error("Kite::Result::error() called on ok Result");
            return m_storage.err;
        }

        E&& error() &&
        {
            if (m_hasValue)
                throw std::logic_error("Kite::Result::error() called on ok Result");
            return std::move(m_storage.err);
        }

        template <typename Fn>
        auto map(Fn&& fn) const &
        {
            using RawRet = std::invoke_result_t<Fn>;
            using U = std::remove_cvref_t<RawRet>;
            if constexpr (std::is_void_v<RawRet>)
            {
                if (!m_hasValue)
                    return Result<void, E>::err(m_storage.err);
                std::forward<Fn>(fn)();
                return Result<void, E>::ok();
            }
            else
            {
                if (!m_hasValue)
                    return Result<U, E>::err(m_storage.err);
                return Result<U, E>::ok(std::forward<Fn>(fn)());
            }
        }

        template <typename Fn>
        auto andThen(Fn&& fn) const &
        {
            using NextResult = std::remove_cvref_t<std::invoke_result_t<Fn>>;
            static_assert(Detail::is_result_v<NextResult>, "andThen callback must return a Kite::Result");
            if (!m_hasValue)
                return NextResult::err(m_storage.err);
            return std::forward<Fn>(fn)();
        }

        template <typename Fn>
        auto orElse(Fn&& fn) const &
        {
            using RawRet = std::invoke_result_t<Fn, const E&>;
            using Ret = std::remove_cvref_t<RawRet>;
            if constexpr (Detail::is_result_v<Ret>)
            {
                if (m_hasValue)
                    return Ret::ok();
                return std::forward<Fn>(fn)(m_storage.err);
            }
            else if constexpr (std::is_void_v<RawRet>)
            {
                if (!m_hasValue)
                    std::forward<Fn>(fn)(m_storage.err);
                return *this;
            }
            else
            {
                if (m_hasValue)
                    return Result<void, Ret>::ok();
                return Result<void, Ret>::err(std::forward<Fn>(fn)(m_storage.err));
            }
        }

    private:
        union Storage
        {
            char dummy;
            E err;

            Storage() noexcept : dummy(0) {}
            ~Storage() noexcept {}
        };

        Storage m_storage;
        bool m_hasValue = true;
    };
} // namespace Kite
