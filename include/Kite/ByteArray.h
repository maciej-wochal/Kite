// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Containers.h"
#include "String.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <new>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace Kite
{
    namespace Detail
    {
        template <typename T>
        struct UninitializedByteAllocator : std::allocator<T>
        {
            using Base = std::allocator<T>;

            template <typename U>
            struct rebind
            {
                using other = UninitializedByteAllocator<U>;
            };

            UninitializedByteAllocator() noexcept = default;

            template <typename U>
            UninitializedByteAllocator(const UninitializedByteAllocator<U>&) noexcept {}

            template <typename U>
            void construct(U* ptr) noexcept(std::is_nothrow_default_constructible_v<U>)
            {
                ::new (static_cast<void*>(ptr)) U;
            }

            template <typename U, typename... Args>
            void construct(U* ptr, Args&&... args) noexcept(std::is_nothrow_constructible_v<U, Args...>)
            {
                ::new (static_cast<void*>(ptr)) U(std::forward<Args>(args)...);
            }
        };

        inline String encodeHex(const uint8* bytes, std::size_t len)
        {
            if (!bytes || len == 0)
                return {};

            static constexpr char kHexPairs[513] =
                "000102030405060708090a0b0c0d0e0f"
                "101112131415161718191a1b1c1d1e1f"
                "202122232425262728292a2b2c2d2e2f"
                "303132333435363738393a3b3c3d3e3f"
                "404142434445464748494a4b4c4d4e4f"
                "505152535455565758595a5b5c5d5e5f"
                "606162636465666768696a6b6c6d6e6f"
                "707172737475767778797a7b7c7d7e7f"
                "808182838485868788898a8b8c8d8e8f"
                "909192939495969798999a9b9c9d9e9f"
                "a0a1a2a3a4a5a6a7a8a9aaabacadaeaf"
                "b0b1b2b3b4b5b6b7b8b9babbbcbdbebf"
                "c0c1c2c3c4c5c6c7c8c9cacbcccdcecf"
                "d0d1d2d3d4d5d6d7d8d9dadbdcdddedf"
                "e0e1e2e3e4e5e6e7e8e9eaebecedeeef"
                "f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff";

            std::string out(len * 2, '\0');
            char* dst = out.data();
            for (std::size_t i = 0; i < len; ++i)
            {
                const char* pair = kHexPairs + static_cast<std::size_t>(bytes[i]) * 2;
                dst[i * 2] = pair[0];
                dst[i * 2 + 1] = pair[1];
            }
            return String(std::move(out));
        }
    } // namespace Detail

    enum class CompressionFormat;

    class ByteArray;
    class ByteArrayList;
    class ByteArrayView;

    /// @brief Owning contiguous byte buffer with hex, Base64, slicing, and compression helpers.
    ///
    /// @code
    /// ByteArray payload = ByteArray::fromHex("48656c6c6f");
    /// String b64 = payload.toBase64();
    /// ByteArray compressed = payload.compressed();
    /// @endcode
    class ByteArray
    {
    public:
        using value_type = uint8;
        using storage_type = std::vector<value_type, Detail::UninitializedByteAllocator<value_type>>;
        using iterator = storage_type::iterator;
        using const_iterator = storage_type::const_iterator;
        using reverse_iterator = storage_type::reverse_iterator;
        using const_reverse_iterator = storage_type::const_reverse_iterator;

        ByteArray() = default;

        ByteArray(std::initializer_list<value_type> values) : m_data(values) {}

        ByteArray(sizetype count, value_type byte) : m_data(count, byte) {}

        explicit ByteArray(char ch) : m_data(1, static_cast<value_type>(ch)) {}

        ByteArray(sizetype count, char ch) : m_data(count, static_cast<value_type>(ch)) {}

        explicit ByteArray(const char* str) : ByteArray(str ? std::string_view(str) : std::string_view{}) {}

        explicit ByteArray(std::string_view value) : m_data(value.begin(), value.end()) {}

        explicit ByteArray(const std::vector<value_type>& values) : m_data(values.begin(), values.end()) {}

        explicit ByteArray(std::vector<value_type>&& values) : m_data(values.begin(), values.end())
        {
            values.clear();
        }

        explicit ByteArray(std::span<const value_type> values) : m_data(values.begin(), values.end()) {}

        explicit ByteArray(std::span<const std::byte> values)
        {
            if (!values.empty())
            {
                const auto* first = reinterpret_cast<const value_type*>(values.data());
                m_data.assign(first, first + values.size());
            }
        }

        explicit ByteArray(StringView value) : ByteArray(value.view()) {}

        ByteArray(ByteArrayView view);

        ByteArray& operator=(char ch)
        {
            return assign(ch);
        }

        ByteArray& operator=(const char* value)
        {
            const std::string_view sv = value ? std::string_view(value) : std::string_view{};
            return assign(sv.data(), sv.size());
        }

        ByteArray& operator=(std::string_view value)
        {
            return assign(value.data(), value.size());
        }

        ByteArray& operator=(StringView value)
        {
            return assign(value.data(), value.size());
        }

        ByteArray& operator=(ByteArrayView view);

        ByteArray& assign(char ch)
        {
            m_data.assign(1, static_cast<value_type>(ch));
            return *this;
        }

        ByteArray& assign(const void* rawData, sizetype count)
        {
            if (!rawData || count <= 0)
            {
                m_data.clear();
            }
            else
            {
                const auto* first = static_cast<const value_type*>(rawData);
                m_data.assign(first, first + count);
            }
            return *this;
        }

        ByteArray& assign(std::string_view value)
        {
            return assign(value.data(), value.size());
        }

        ByteArray& assign(StringView value)
        {
            return assign(value.data(), value.size());
        }

        ByteArray& assign(ByteArrayView view);

        ByteArray(const void* rawData, sizetype count)
        {
            if (rawData && count > 0)
            {
                const auto* first = static_cast<const value_type*>(rawData);
                m_data.assign(first, first + count);
            }
        }

        template <typename T>
        requires std::same_as<std::remove_cvref_t<T>, String>

        explicit ByteArray(const T& value) : ByteArray(value.view()) {}

        sizetype size() const noexcept
        {
            return m_data.size();
        }

        sizetype length() const noexcept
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

        std::span<const value_type> asSpan() const noexcept
        {
            return std::span<const value_type>(m_data.data(), m_data.size());
        }

        std::span<value_type> asSpan() noexcept
        {
            return std::span<value_type>(m_data.data(), m_data.size());
        }

        std::span<const value_type> subspan(std::size_t pos, std::size_t count = npos) const noexcept
        {
            if (pos >= m_data.size())
                return {};
            const std::size_t len = (count == npos) ? (m_data.size() - pos) : std::min(count, m_data.size() - pos);
            return std::span<const value_type>(m_data.data() + pos, len);
        }

        std::span<value_type> subspan(std::size_t pos, std::size_t count = npos) noexcept
        {
            if (pos >= m_data.size())
                return {};
            const std::size_t len = (count == npos) ? (m_data.size() - pos) : std::min(count, m_data.size() - pos);
            return std::span<value_type>(m_data.data() + pos, len);
        }

        reverse_iterator rbegin() noexcept
        {
            return m_data.rbegin();
        }

        reverse_iterator rend() noexcept
        {
            return m_data.rend();
        }

        const_reverse_iterator rbegin() const noexcept
        {
            return m_data.rbegin();
        }

        const_reverse_iterator rend() const noexcept
        {
            return m_data.rend();
        }

        ByteArray reversed() const
        {
            ByteArray result;
            result.m_data.assign(m_data.rbegin(), m_data.rend());
            return result;
        }

        struct ReverseView
        {
            using iterator = std::span<const value_type>::reverse_iterator;
            iterator first{};
            iterator last{};

            constexpr iterator begin() const noexcept { return first; }
            constexpr iterator end() const noexcept { return last; }
            constexpr bool empty() const noexcept { return first == last; }
            constexpr std::size_t size() const noexcept { return static_cast<std::size_t>(last - first); }
            constexpr value_type operator[](std::size_t index) const noexcept
            {
                return first[static_cast<std::ptrdiff_t>(index)];
            }
        };

        ReverseView reversedView() const noexcept
        {
            const std::span<const value_type> sp(m_data.data(), m_data.size());
            return ReverseView{sp.rbegin(), sp.rend()};
        }

        sizetype capacity() const noexcept
        {
            return m_data.capacity();
        }

        void clear() noexcept
        {
            m_data.clear();
        }

        void reserve(sizetype capacity)
        {
            m_data.reserve(capacity);
        }

        void resize(sizetype newSize)
        {
            m_data.resize(newSize, static_cast<value_type>(0));
        }

        void resizeUninitialized(sizetype newSize)
        {
            m_data.resize(newSize);
        }

        value_type* data() noexcept
        {
            return m_data.data();
        }

        const value_type* data() const noexcept
        {
            return m_data.data();
        }

        value_type* dataPtr() noexcept
        {
            return m_data.data();
        }

        const value_type* dataPtr() const noexcept
        {
            return m_data.data();
        }

        value_type* dataPointer() noexcept
        {
            return m_data.data();
        }

        const value_type* constData() const noexcept
        {
            return m_data.data();
        }

        const char* constCharData() const noexcept
        {
            return reinterpret_cast<const char*>(m_data.data());
        }

        std::string_view toStdStringView() const noexcept
        {
            return std::string_view(reinterpret_cast<const char*>(m_data.data()), m_data.size());
        }

        StringView toStringView() const noexcept
        {
            return StringView(toStdStringView());
        }

        std::vector<value_type> toStdVector() const
        {
            return std::vector<value_type>(m_data.begin(), m_data.end());
        }

        std::span<const value_type> toStdSpan() const noexcept
        {
            return m_data;
        }

        std::span<value_type> toStdSpan() noexcept
        {
            return m_data;
        }

        std::span<const std::byte> toStdByteSpan() const noexcept
        {
            return std::as_bytes(std::span<const value_type>(m_data));
        }

        inline ByteArrayView view() const noexcept;

        value_type& operator[](sizetype index)
        {
            return m_data[index];
        }

        const value_type& operator[](sizetype index) const
        {
            return m_data[index];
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

        ByteArray& append(const void* bytes, std::size_t count)
        {
            if (!bytes || count == 0)
                return *this;

            if (count > m_data.max_size() - m_data.size())
                throw std::length_error("ByteArray size exceeds max_size");

            const auto* first = static_cast<const value_type*>(bytes);

            // Copy first to support overlapping ranges and self-appending.
            std::vector<value_type> copy(first, first + count);
            m_data.insert(m_data.end(), copy.begin(), copy.end());

            return *this;
        }

        ByteArray& append(const char* str)
        {
            return str ? append(std::string_view(str)) : *this;
        }

        ByteArray& append(std::string_view value)
        {
            return append(value.data(), value.size());
        }

        ByteArray& append(StringView value)
        {
            return append(value.data(), value.size());
        }

        ByteArray& append(ByteArrayView value);

        ByteArray& append(const ByteArray& other)
        {
            return append(other.dataPtr(), other.size());
        }

        ByteArray& append(value_type byte)
        {
            m_data.push_back(byte);
            return *this;
        }

        ByteArray& prepend(value_type byte)
        {
            m_data.insert(m_data.begin(), byte);
            return *this;
        }

        ByteArray& prepend(const void* bytes, std::size_t count)
        {
            if (!bytes || count == 0)
                return *this;

            if (count > m_data.max_size() - m_data.size())
                throw std::length_error("ByteArray size exceeds max_size");

            const auto* first = static_cast<const value_type*>(bytes);

            // Preserve source bytes before insertion can invalidate pointers.
            std::vector<value_type> copy(first, first + count);
            m_data.insert(m_data.begin(), copy.begin(), copy.end());

            return *this;
        }

        ByteArray& prepend(const char* str)
        {
            return str ? prepend(std::string_view(str)) : *this;
        }

        ByteArray& prepend(std::string_view value)
        {
            return prepend(value.data(), value.size());
        }

        ByteArray& prepend(ByteArrayView value);

        ByteArray& prepend(const ByteArray& other)
        {
            return prepend(other.constData(), other.size());
        }

        ByteArray& insert(std::size_t pos, const char* str)
        {
            return str ? insert(pos, std::string_view(str)) : *this;
        }

        ByteArray& insert(std::size_t pos, std::string_view value)
        {
            if (value.empty())
                return *this;
            if (pos > m_data.size())
                pos = m_data.size();
            const auto* first = reinterpret_cast<const value_type*>(value.data());
            m_data.insert(m_data.begin() + pos, first, first + value.size());
            return *this;
        }

        ByteArray& insert(std::size_t pos, ByteArrayView value);

        ByteArray& insert(std::size_t pos, const ByteArray& other)
        {
            if (other.isEmpty())
                return *this;
            if (pos > m_data.size())
                pos = m_data.size();
            storage_type copy(other.m_data);
            m_data.insert(m_data.begin() + pos, copy.begin(), copy.end());
            return *this;
        }

        ByteArray& chop(std::size_t n) noexcept
        {
            if (n >= m_data.size())
                m_data.clear();
            else
                m_data.resize(m_data.size() - n);
            return *this;
        }

        ByteArray& truncate(std::size_t pos) noexcept
        {
            if (pos < m_data.size())
                m_data.resize(pos);
            return *this;
        }

        ByteArray sliced(std::size_t pos, std::size_t count = npos) const
        {
            return mid(pos, count);
        }

        ByteArray chopped(std::size_t n) const
        {
            if (n >= m_data.size())
                return {};
            ByteArray result;
            result.m_data.assign(m_data.begin(), m_data.end() - n);
            return result;
        }

        ByteArray trimmed() const
        {
            std::size_t start = 0;
            while (start < m_data.size() && std::isspace(m_data[start]))
                ++start;
            std::size_t end = m_data.size();
            while (end > start && std::isspace(m_data[end - 1]))
                --end;
            return mid(start, end - start);
        }

        ByteArrayView trimmedView() const noexcept;

        ByteArray simplified() const
        {
            ByteArray result;
            result.reserve(m_data.size());
            bool inSpace = true;
            for (unsigned char c : m_data)
            {
                if (std::isspace(c))
                {
                    if (!inSpace)
                    {
                        result.append(' ');
                        inSpace = true;
                    }
                }
                else
                {
                    result.append(static_cast<char>(c));
                    inSpace = false;
                }
            }
            if (!result.isEmpty() && result.m_data.back() == static_cast<value_type>(' '))
                result.m_data.pop_back();
            return result;
        }

        ByteArray toLower() const
        {
            ByteArray result(*this);
            for (value_type& c : result.m_data)
                c = static_cast<value_type>(std::tolower(c));
            return result;
        }

        ByteArray toUpper() const
        {
            ByteArray result(*this);
            for (value_type& c : result.m_data)
                c = static_cast<value_type>(std::toupper(c));
            return result;
        }

        ByteArray& fill(char ch, std::size_t count = npos)
        {
            if (count != npos)
                m_data.resize(count);
            std::fill(m_data.begin(), m_data.end(), static_cast<value_type>(ch));
            return *this;
        }

        ByteArray repeated(std::size_t times) const
        {
            if (times == 0 || m_data.empty())
                return {};
            if (times > m_data.max_size() / m_data.size())
                return {};
            ByteArray result;
            result.reserve(m_data.size() * times);
            for (std::size_t i = 0; i < times; ++i)
                result.append(*this);
            return result;
        }

        ByteArray& remove(std::size_t position, std::size_t count)
        {
            if (position < m_data.size())
            {
                const size_t length = std::min(count, m_data.size() - position);

                m_data.erase(m_data.begin() + position, m_data.begin() + position + length);
            }
            return *this;
        }

        static constexpr std::size_t npos = static_cast<std::size_t>(-1);

        ByteArray left(std::size_t count) const
        {
            const std::size_t len = std::min(count, m_data.size());
            ByteArray result;
            result.m_data.assign(m_data.begin(), m_data.begin() + len);
            return result;
        }

        ByteArray right(std::size_t count) const
        {
            const std::size_t len = std::min(count, m_data.size());
            ByteArray result;
            result.m_data.assign(m_data.end() - len, m_data.end());
            return result;
        }

        ByteArray first(std::size_t count) const
        {
            return left(count);
        }

        ByteArray last(std::size_t count) const
        {
            return right(count);
        }

        ByteArray mid(std::size_t pos, std::size_t count = npos) const
        {
            if (pos >= m_data.size())
                return {};

            const std::size_t len = std::min(count, m_data.size() - pos);
            ByteArray result;
            result.m_data.assign(m_data.begin() + pos, m_data.begin() + pos + len);
            return result;
        }

        std::size_t indexOf(value_type byte, std::size_t from = 0) const noexcept
        {
            if (from >= m_data.size())
                return npos;

            auto it = std::find(m_data.begin() + from, m_data.end(), byte);
            return it == m_data.end() ? npos : it - m_data.begin();
        }

        std::size_t indexOf(const ByteArray& pattern, std::size_t from = 0) const noexcept
        {
            if (pattern.isEmpty())
                return from <= m_data.size() ? from : npos;

            if (from >= m_data.size() || pattern.size() > m_data.size() - from)
                return npos;

            auto it = std::search(m_data.begin() + from, m_data.end(), pattern.m_data.begin(), pattern.m_data.end());

            return it == m_data.end() ? npos : it - m_data.begin();
        }

        std::size_t lastIndexOf(value_type byte, std::size_t from = npos) const noexcept
        {
            if (m_data.empty())
                return npos;

            const std::size_t startPos = std::min(from, m_data.size() - 1);
            for (std::size_t i = startPos + 1; i > 0; --i)
            {
                if (m_data[i - 1] == byte)
                    return i - 1;
            }
            return npos;
        }

        std::size_t indexOf(const char* pattern, std::size_t from = 0) const
        {
            return indexOf(std::string_view(pattern ? pattern : ""), from);
        }

        std::size_t indexOf(std::string_view pattern, std::size_t from = 0) const
        {
            return indexOf(ByteArray(pattern), from);
        }

        std::size_t indexOf(ByteArrayView pattern, std::size_t from = 0) const noexcept;

        std::size_t indexOf(StringView pattern, std::size_t from = 0) const noexcept;

        bool startsWith(value_type byte) const noexcept
        {
            return !m_data.empty() && m_data.front() == byte;
        }

        bool startsWith(const ByteArray& prefix) const noexcept
        {
            if (prefix.size() > m_data.size())
                return false;
            return std::equal(prefix.m_data.begin(), prefix.m_data.end(), m_data.begin());
        }

        bool startsWith(const char* prefix) const noexcept
        {
            return startsWith(std::string_view(prefix ? prefix : ""));
        }

        bool startsWith(std::string_view prefix) const noexcept
        {
            if (prefix.size() > m_data.size())
                return false;
            const auto* p = reinterpret_cast<const value_type*>(prefix.data());
            return std::equal(p, p + prefix.size(), m_data.begin());
        }

        bool startsWith(ByteArrayView prefix) const noexcept;

        bool startsWith(StringView prefix) const noexcept;

        bool endsWith(value_type byte) const noexcept
        {
            return !m_data.empty() && m_data.back() == byte;
        }

        bool endsWith(const ByteArray& suffix) const noexcept
        {
            if (suffix.size() > m_data.size())
                return false;
            return std::equal(suffix.m_data.begin(), suffix.m_data.end(), m_data.end() - suffix.size());
        }

        bool endsWith(const char* suffix) const noexcept
        {
            return endsWith(std::string_view(suffix ? suffix : ""));
        }

        bool endsWith(std::string_view suffix) const noexcept
        {
            if (suffix.size() > m_data.size())
                return false;
            const auto* p = reinterpret_cast<const value_type*>(suffix.data());
            return std::equal(p, p + suffix.size(), m_data.end() - suffix.size());
        }

        bool endsWith(ByteArrayView suffix) const noexcept;

        bool endsWith(StringView suffix) const noexcept;

        bool contains(value_type byte) const noexcept
        {
            return indexOf(byte) != npos;
        }

        bool contains(const ByteArray& pattern) const noexcept
        {
            return indexOf(pattern) != npos;
        }

        bool contains(const char* pattern) const
        {
            return indexOf(pattern) != npos;
        }

        bool contains(std::string_view pattern) const
        {
            return indexOf(pattern) != npos;
        }

        bool contains(ByteArrayView pattern) const noexcept;

        bool contains(StringView pattern) const noexcept;

        bool matchesWildcard(ByteArrayView pattern, CaseSensitivity cs = CaseSensitive) const noexcept;

        ByteArray& replace(ByteArrayView before, ByteArrayView after);

        ByteArray& remove(ByteArrayView pattern);

        String toBase64() const
        {
            static constexpr char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

            if (m_data.empty())
                return {};

            String out;
            out.reserve(((m_data.size() + 2) / 3) * 4);

            for (std::size_t i = 0; i < m_data.size(); i += 3)
            {
                const uint32 b0 = m_data[i];
                const uint32 b1 = (i + 1 < m_data.size()) ? m_data[i + 1] : 0;
                const uint32 b2 = (i + 2 < m_data.size()) ? m_data[i + 2] : 0;
                const uint32 triple = (b0 << 16) | (b1 << 8) | b2;

                out.append(table[(triple >> 18) & 0x3F]);
                out.append(table[(triple >> 12) & 0x3F]);
                out.append((i + 1 < m_data.size()) ? table[(triple >> 6) & 0x3F] : '=');
                out.append((i + 2 < m_data.size()) ? table[triple & 0x3F] : '=');
            }

            return out;
        }

        static ByteArray fromBase64(std::string_view encoded)
        {
            auto decodeChar = [](unsigned char c) -> int
            {
                if (c >= 'A' && c <= 'Z')
                    return c - 'A';
                if (c >= 'a' && c <= 'z')
                    return c - 'a' + 26;
                if (c >= '0' && c <= '9')
                    return c - '0' + 52;
                if (c == '+')
                    return 62;
                if (c == '/')
                    return 63;
                return -1;
            };

            std::string clean;
            clean.reserve(encoded.size());
            for (unsigned char c : encoded)
            {
                if (!std::isspace(c))
                    clean.push_back(c);
            }

            if (clean.empty())
                return {};

            if (clean.size() % 4 != 0)
                return {};

            ByteArray result;
            result.reserve((clean.size() / 4) * 3);

            for (std::size_t i = 0; i < clean.size(); i += 4)
            {
                const char c0 = clean[i];
                const char c1 = clean[i + 1];
                const char c2 = clean[i + 2];
                const char c3 = clean[i + 3];

                const int v0 = decodeChar(static_cast<unsigned char>(c0));
                const int v1 = decodeChar(static_cast<unsigned char>(c1));
                if (v0 < 0 || v1 < 0)
                    return {};

                if (c2 == '=' && c3 != '=')
                    return {};

                if ((c2 == '=' || c3 == '=') && (i + 4 != clean.size()))
                    return {};

                const int v2 = (c2 == '=') ? 0 : decodeChar(static_cast<unsigned char>(c2));
                const int v3 = (c3 == '=') ? 0 : decodeChar(static_cast<unsigned char>(c3));
                if (v2 < 0 || v3 < 0)
                    return {};

                const uint32 triple = (static_cast<uint32>(v0) << 18) | (static_cast<uint32>(v1) << 12) |
                                      (static_cast<uint32>(v2) << 6) | static_cast<uint32>(v3);

                result.m_data.push_back(static_cast<value_type>((triple >> 16) & 0xFF));
                if (c2 != '=')
                    result.m_data.push_back(static_cast<value_type>((triple >> 8) & 0xFF));
                if (c3 != '=')
                    result.m_data.push_back(static_cast<value_type>(triple & 0xFF));
            }

            return result;
        }

        String toString() const
        {
            if (m_data.empty())
                return {};

            return String(reinterpret_cast<const char*>(m_data.data()), size());
        }

        short toShort(bool* ok = nullptr, int base = 10) const
        {
            return toString().toShort(ok, base);
        }

        unsigned short toUShort(bool* ok = nullptr, int base = 10) const
        {
            return toString().toUShort(ok, base);
        }

        int toInt(bool* ok = nullptr, int base = 10) const
        {
            return toString().toInt(ok, base);
        }

        unsigned int toUInt(bool* ok = nullptr, int base = 10) const
        {
            return toString().toUInt(ok, base);
        }

        long long toLongLong(bool* ok = nullptr, int base = 10) const
        {
            return toString().toLongLong(ok, base);
        }

        unsigned long long toULongLong(bool* ok = nullptr, int base = 10) const
        {
            return toString().toULongLong(ok, base);
        }

        bool toDouble(double& result) const
        {
            return toString().toDouble(result);
        }

        double toDouble() const
        {
            return toString().toDouble();
        }

        double toDouble(bool* ok) const
        {
            return toString().toDouble(ok);
        }

        bool toFloat(float& result) const
        {
            return toString().toFloat(result);
        }

        float toFloat() const
        {
            return toString().toFloat();
        }

        float toFloat(bool* ok) const
        {
            return toString().toFloat(ok);
        }

        bool isNumber() const
        {
            return toString().isNumber();
        }

        template <typename T> static ByteArray number(T value, int base = 10)
        {
            return ByteArray(String::number(value, base).view());
        }

        static ByteArray number(double value, int precision = 6)
        {
            return ByteArray(String::number(value, precision).view());
        }

        ByteArray compressed(CompressionFormat format = static_cast<CompressionFormat>(1), int level = -1) const;
        ByteArray uncompressed(
            CompressionFormat format = static_cast<CompressionFormat>(0),
            sizetype maxUncompressedSize = 256u * 1024u * 1024u
        ) const;

        String toHex() const
        {
            return Detail::encodeHex(m_data.data(), m_data.size());
        }

        ByteArray toPercentEncoding() const;
        ByteArray toPercentEncoding(ByteArrayView exclude) const;
        ByteArray toPercentEncoding(ByteArrayView exclude, ByteArrayView include, char percent = '%') const;
        static ByteArray fromPercentEncoding(ByteArrayView input, char percent = '%');

        ByteArrayList split(value_type separator) const;
        ByteArrayList split(char separator) const;

        static ByteArray fromHex(std::string_view hex)
        {
            ByteArray result;
            int high = -1;

            auto digit = [](unsigned char c) -> int
            {
                if (c >= '0' && c <= '9')
                    return c - '0';
                if (c >= 'a' && c <= 'f')
                    return c - 'a' + 10;
                if (c >= 'A' && c <= 'F')
                    return c - 'A' + 10;
                return -1;
            };

            for (unsigned char c : hex)
            {
                if (std::isspace(c))
                    continue;

                const int value = digit(c);

                if (value < 0)
                    return {};

                if (high < 0)
                    high = value;
                else
                {
                    result.append(static_cast<value_type>((high << 4) | value));
                    high = -1;
                }
            }

            if (high >= 0)
                return {};

            return result;
        }

        bool operator==(const ByteArray& other) const noexcept
        {
            return m_data == other.m_data;
        }

        bool operator!=(const ByteArray& other) const noexcept
        {
            return !(*this == other);
        }

        bool operator==(const char* str) const noexcept
        {
            if (!str)
                return m_data.empty();
            const std::string_view sv(str);
            return m_data.size() == sv.size() &&
                   (m_data.empty() || std::memcmp(m_data.data(), sv.data(), sv.size()) == 0);
        }

        bool operator==(StringView sv) const noexcept
        {
            return m_data.size() == sv.size() &&
                   (m_data.empty() || std::memcmp(m_data.data(), sv.data(), sv.size()) == 0);
        }

        ByteArray operator+(const ByteArray& other) const
        {
            ByteArray result(*this);
            result.append(other);
            return result;
        }

    private:
        storage_type m_data;
    };

    inline ByteArray String::toByteArray() const
    {
        return ByteArray(view());
    }

    inline ByteArray StringView::toByteArray() const
    {
        return ByteArray(*this);
    }

    inline String String::fromByteArray(const ByteArray& bytes)
    {
        return bytes.toString();
    }

    inline void secureZeroMemory(void* ptr, std::size_t len) noexcept
    {
        if (!ptr || len == 0)
            return;
        volatile unsigned char* p = static_cast<volatile unsigned char*>(ptr);
        while (len--)
            *p++ = 0;
        std::atomic_signal_fence(std::memory_order_seq_cst);
    }

    /// @brief Move-only sensitive byte buffer that securely wipes its memory on destruction.
    ///
    /// @code
    /// SecureByteArray apiKey("super-secret-token");
    /// // Memory is automatically zeroed when apiKey goes out of scope
    /// @endcode
    class SecureByteArray
    {
    public:
        using value_type = uint8;

        SecureByteArray() = default;

        explicit SecureByteArray(std::size_t count, value_type byte = 0) : data(count, byte) {}

        SecureByteArray(const void* rawData, std::size_t count)
        {
            if (rawData && count > 0)
            {
                const auto* first = static_cast<const value_type*>(rawData);
                data.assign(first, first + count);
            }
        }

        explicit SecureByteArray(std::string_view value) : data(value.begin(), value.end()) {}

        template <typename T>
        requires(std::same_as<std::remove_cvref_t<T>, String> || std::same_as<std::remove_cvref_t<T>, ByteArrayView>)
        explicit SecureByteArray(const T& value) : SecureByteArray(value.data(), value.size()) {}

        explicit SecureByteArray(const ByteArray& bytes) : SecureByteArray(bytes.constData(), bytes.size()) {}

        explicit SecureByteArray(ByteArray&& bytes) noexcept : SecureByteArray(bytes.constData(), bytes.size())
        {
            if (!bytes.isEmpty())
                secureZeroMemory(const_cast<value_type*>(bytes.constData()), bytes.size());
            bytes.clear();
        }

        SecureByteArray(const SecureByteArray&) = delete;
        SecureByteArray& operator=(const SecureByteArray&) = delete;

        SecureByteArray(SecureByteArray&& other) noexcept : data(std::move(other.data))
        {
            other.data.clear();
        }

        SecureByteArray& operator=(SecureByteArray&& other) noexcept
        {
            if (this != &other)
            {
                wipe();
                data = std::move(other.data);
                other.data.clear();
            }
            return *this;
        }

        ~SecureByteArray() noexcept
        {
            wipe();
        }

        void wipe() noexcept
        {
            if (!data.empty())
            {
                secureZeroMemory(data.data(), data.size());
                data.clear();
            }
        }

        void clear() noexcept
        {
            wipe();
        }

        void resize(std::size_t newSize, value_type fillByte = 0)
        {
            if (newSize < data.size())
                secureZeroMemory(data.data() + newSize, data.size() - newSize);
            data.resize(newSize, fillByte);
        }

        std::size_t size() const noexcept
        {
            return data.size();
        }

        int count() const noexcept
        {
            return static_cast<int>(data.size());
        }

        bool isEmpty() const noexcept
        {
            return data.empty();
        }

        value_type* dataPtr() noexcept
        {
            return data.empty() ? nullptr : data.data();
        }

        const value_type* constData() const noexcept
        {
            return data.empty() ? nullptr : data.data();
        }

        std::span<const value_type> subspan(std::size_t pos = 0, std::size_t count = ByteArray::npos) const noexcept
        {
            if (pos >= data.size())
                return {};
            const std::size_t len = (count == ByteArray::npos) ? (data.size() - pos)
                                                               : std::min(count, data.size() - pos);
            return std::span<const value_type>(data.data() + pos, len);
        }

        value_type& operator[](std::size_t index) noexcept
        {
            return data[index];
        }

        const value_type& operator[](std::size_t index) const noexcept
        {
            return data[index];
        }

        SecureByteArray& append(const void* rawData, std::size_t count)
        {
            if (rawData && count > 0)
            {
                const auto* first = static_cast<const value_type*>(rawData);
                data.insert(data.end(), first, first + count);
            }
            return *this;
        }

        SecureByteArray& append(const SecureByteArray& other)
        {
            return append(other.constData(), other.size());
        }

        SecureByteArray& append(std::string_view text)
        {
            return append(text.data(), text.size());
        }

        ByteArray toByteArray() const
        {
            return ByteArray(constData(), size());
        }

        String toHex() const
        {
            return Detail::encodeHex(data.data(), data.size());
        }

        String toBase64() const
        {
            return toByteArray().toBase64();
        }

        String toString() const
        {
            if (data.empty())
                return {};
            return String(std::string_view(reinterpret_cast<const char*>(data.data()), data.size()));
        }

        bool constantTimeEquals(const SecureByteArray& other) const noexcept
        {
            if (data.size() != other.data.size())
                return false;
            unsigned char diff = 0;
            for (std::size_t i = 0; i < data.size(); ++i)
                diff |= data[i] ^ other.data[i];
            return diff == 0;
        }

        bool operator==(const SecureByteArray& other) const noexcept
        {
            return constantTimeEquals(other);
        }

        bool operator!=(const SecureByteArray& other) const noexcept
        {
            return !constantTimeEquals(other);
        }

    private:
        std::vector<value_type> data;
    };

    class ByteArrayList : public List<ByteArray>
    {
    public:
        using List<ByteArray>::List;

        ByteArrayList() = default;

        ByteArrayList(const List<ByteArray>& other) : List<ByteArray>(other) {}

        ByteArrayList(List<ByteArray>&& other) noexcept : List<ByteArray>(std::move(other)) {}

        ByteArray join() const;

        ByteArray join(ByteArrayView separator) const;

        ByteArray join(char separator) const;
    };

    inline ByteArrayList ByteArray::split(value_type separator) const
    {
        ByteArrayList result;
        const std::size_t sz = size();
        std::size_t start = 0;

        for (std::size_t i = 0; i < sz; ++i)
        {
            if (m_data[i] == separator)
            {
                result.push_back(mid(start, i - start));
                start = i + 1;
            }
        }

        result.push_back(mid(start, sz - start));
        return result;
    }

    inline ByteArrayList ByteArray::split(char separator) const
    {
        return split(static_cast<value_type>(separator));
    }

    class ByteArrayView
    {
    public:
        using value_type = char;
        using const_iterator = std::string_view::const_iterator;
        static constexpr sizetype npos = StringView::npos;

        constexpr ByteArrayView() noexcept = default;

        constexpr ByteArrayView(std::string_view sv) noexcept : m_sv(sv) {}

        ByteArrayView(const std::string& str) noexcept : m_sv(str) {}

        constexpr ByteArrayView(StringView sv) noexcept : m_sv(sv.data(), sv.size()) {}

        constexpr ByteArrayView(const char* str) noexcept : m_sv(str ? str : "") {}

        ByteArrayView(const void* data, sizetype len) noexcept
            : m_sv(data ? static_cast<const char*>(data) : "", data ? len : 0)
        {
        }

        ByteArrayView(std::span<const uint8> values) noexcept
            : m_sv(reinterpret_cast<const char*>(values.data()), values.size())
        {
        }

        ByteArrayView(std::span<const std::byte> values) noexcept
            : m_sv(reinterpret_cast<const char*>(values.data()), values.size())
        {
        }

        ByteArrayView(const ByteArray& ba) noexcept : m_sv(ba.constCharData(), ba.size()) {}

        ByteArrayView(const String& str) noexcept : m_sv(str.view()) {}

        constexpr std::string_view toStdStringView() const noexcept
        {
            return m_sv;
        }

        std::span<const uint8> toStdSpan() const noexcept
        {
            return {bytesData(), size()};
        }

        std::span<const uint8> asSpan() const noexcept
        {
            return {bytesData(), size()};
        }

        std::span<const uint8> subspan(sizetype pos, sizetype count = npos) const noexcept
        {
            if (pos >= m_sv.size())
                return {};
            const sizetype len = (count == npos) ? (m_sv.size() - pos) : std::min(count, m_sv.size() - pos);
            return {bytesData() + pos, len};
        }

        constexpr const_iterator begin() const noexcept
        {
            return m_sv.begin();
        }

        constexpr const_iterator end() const noexcept
        {
            return m_sv.end();
        }

        std::span<const std::byte> toStdByteSpan() const noexcept
        {
            return std::as_bytes(toStdSpan());
        }

        constexpr const char* data() const noexcept
        {
            return m_sv.data();
        }

        const uint8* bytesData() const noexcept
        {
            return reinterpret_cast<const uint8*>(m_sv.data());
        }

        constexpr sizetype size() const noexcept
        {
            return m_sv.size();
        }

        constexpr sizetype length() const noexcept
        {
            return m_sv.size();
        }

        constexpr bool isEmpty() const noexcept
        {
            return m_sv.empty();
        }

        constexpr char operator[](sizetype i) const noexcept
        {
            return m_sv[i];
        }

        constexpr ByteArrayView sliced(sizetype pos) const
        {
            return (pos >= m_sv.size()) ? ByteArrayView{} : ByteArrayView(m_sv.substr(pos));
        }

        constexpr ByteArrayView sliced(sizetype pos, sizetype len) const
        {
            return (pos >= m_sv.size()) ? ByteArrayView{} : ByteArrayView(m_sv.substr(pos, len));
        }

        constexpr ByteArrayView mid(sizetype pos, sizetype len = std::string_view::npos) const noexcept
        {
            return (pos >= m_sv.size()) ? ByteArrayView{} : ByteArrayView(m_sv.substr(pos, len));
        }

        constexpr ByteArrayView left(sizetype n) const noexcept
        {
            return ByteArrayView(m_sv.substr(0, n));
        }

        constexpr ByteArrayView right(sizetype n) const noexcept
        {
            return (n >= m_sv.size()) ? *this : ByteArrayView(m_sv.substr(m_sv.size() - n));
        }

        constexpr ByteArrayView first(sizetype n) const noexcept
        {
            return left(n);
        }

        constexpr ByteArrayView last(sizetype n) const noexcept
        {
            return right(n);
        }

        constexpr ByteArrayView chopped(sizetype n) const noexcept
        {
            return (n >= m_sv.size()) ? ByteArrayView{} : ByteArrayView(m_sv.substr(0, m_sv.size() - n));
        }

        constexpr void chop(sizetype n) noexcept
        {
            m_sv = (n >= m_sv.size()) ? std::string_view{} : m_sv.substr(0, m_sv.size() - n);
        }

        constexpr void truncate(sizetype n) noexcept
        {
            if (n < m_sv.size())
                m_sv = m_sv.substr(0, n);
        }

        constexpr sizetype indexOf(char ch, sizetype from = 0) const noexcept
        {
            return StringView(m_sv).indexOf(ch, from);
        }

        constexpr sizetype indexOf(StringView needle, sizetype from = 0) const noexcept
        {
            return StringView(m_sv).indexOf(needle, from);
        }

        constexpr sizetype lastIndexOf(char ch, sizetype from = std::string_view::npos) const noexcept
        {
            return StringView(m_sv).lastIndexOf(ch, from);
        }

        constexpr sizetype lastIndexOf(StringView needle, sizetype from = std::string_view::npos) const noexcept
        {
            return StringView(m_sv).lastIndexOf(needle, from);
        }

        constexpr bool contains(char ch) const noexcept
        {
            return StringView(m_sv).contains(ch);
        }

        constexpr bool contains(StringView needle) const noexcept
        {
            return StringView(m_sv).contains(needle);
        }

        constexpr bool startsWith(StringView prefix) const noexcept
        {
            return StringView(m_sv).startsWith(prefix);
        }

        constexpr bool endsWith(StringView suffix) const noexcept
        {
            return StringView(m_sv).endsWith(suffix);
        }

        constexpr ByteArrayView trimmed() const noexcept
        {
            return ByteArrayView(StringView(m_sv).trimmed());
        }

        ByteArray simplified() const
        {
            return ByteArray(m_sv).simplified();
        }

        int compare(ByteArrayView other, CaseSensitivity cs = CaseSensitive) const noexcept
        {
            return StringView(m_sv).compare(StringView(other.m_sv), cs);
        }

        bool equalsIgnoreCase(ByteArrayView other) const noexcept
        {
            return StringView(m_sv).equalsIgnoreCase(StringView(other.m_sv));
        }

        bool matchesWildcard(ByteArrayView pattern, CaseSensitivity cs = CaseSensitive) const noexcept
        {
            return StringView(m_sv).matchesWildcard(StringView(pattern.m_sv), cs);
        }

        int toInt(bool* ok = nullptr, int base = 10) const noexcept
        {
            return StringView(m_sv).toInt(ok, base);
        }

        unsigned int toUInt(bool* ok = nullptr, int base = 10) const noexcept
        {
            return StringView(m_sv).toUInt(ok, base);
        }

        long long toLongLong(bool* ok = nullptr, int base = 10) const noexcept
        {
            return StringView(m_sv).toLongLong(ok, base);
        }

        unsigned long long toULongLong(bool* ok = nullptr, int base = 10) const noexcept
        {
            return StringView(m_sv).toULongLong(ok, base);
        }

        double toDouble(bool* ok = nullptr) const
        {
            return StringView(m_sv).toDouble(ok);
        }

        String toHex() const
        {
            return Detail::encodeHex(reinterpret_cast<const uint8*>(m_sv.data()), m_sv.size());
        }

        String toBase64() const
        {
            return ByteArray(m_sv).toBase64();
        }

        String toString() const
        {
            return String(m_sv);
        }

        ByteArray toByteArray() const
        {
            return ByteArray(m_sv);
        }

        constexpr StringView toStringView() const noexcept
        {
            return StringView(m_sv);
        }

        constexpr SplitPair<ByteArrayView> splitOnce(char sep) const noexcept
        {
            const auto p = toStringView().splitOnce(sep);
            return SplitPair<ByteArrayView>{ByteArrayView(p.first), ByteArrayView(p.second), p.found};
        }

        constexpr SplitPair<ByteArrayView> splitOnce(ByteArrayView sep) const noexcept
        {
            const auto p = toStringView().splitOnce(sep.toStringView());
            return SplitPair<ByteArrayView>{ByteArrayView(p.first), ByteArrayView(p.second), p.found};
        }

        constexpr SplitPair<ByteArrayView> splitOnceAny(ByteArrayView chars) const noexcept
        {
            const auto p = toStringView().splitOnceAny(chars.toStringView());
            return SplitPair<ByteArrayView>{ByteArrayView(p.first), ByteArrayView(p.second), p.found};
        }

        auto splitView(char sep, String::SplitBehavior behavior = String::KeepEmptyParts) const noexcept
        {
            return toStringView().splitView(sep, behavior);
        }

        auto splitView(ByteArrayView sep, String::SplitBehavior behavior = String::KeepEmptyParts) const noexcept
        {
            return toStringView().splitView(sep.toStringView(), behavior);
        }

        auto lineViews(String::SplitBehavior behavior = String::KeepEmptyParts) const noexcept
        {
            return toStringView().lineViews(behavior);
        }

        constexpr operator StringView() const noexcept
        {
            return StringView(m_sv);
        }

        constexpr operator std::string_view() const noexcept
        {
            return m_sv;
        }

        friend constexpr bool operator==(ByteArrayView lhs, StringView rhs) noexcept
        {
            return lhs.m_sv == rhs.toStdStringView();
        }

        friend constexpr bool operator==(StringView lhs, ByteArrayView rhs) noexcept
        {
            return lhs.toStdStringView() == rhs.m_sv;
        }

    private:
        std::string_view m_sv;
    };

    inline ByteArray::ByteArray(ByteArrayView view) : m_data(view.data(), view.data() + view.size()) {}

    inline ByteArray& ByteArray::operator=(ByteArrayView view)
    {
        return assign(view.data(), view.size());
    }

    inline std::size_t ByteArray::indexOf(ByteArrayView pattern, std::size_t from) const noexcept
    {
        if (pattern.isEmpty() || from >= m_data.size() || pattern.size() > m_data.size() - from)
            return npos;
        const auto* pat = pattern.data();
        const auto it = std::search(m_data.begin() + from, m_data.end(), pat, pat + pattern.size());
        return (it != m_data.end()) ? static_cast<std::size_t>(std::distance(m_data.begin(), it)) : npos;
    }

    inline std::size_t ByteArray::indexOf(StringView pattern, std::size_t from) const noexcept
    {
        return indexOf(ByteArrayView(pattern), from);
    }

    inline bool ByteArray::startsWith(ByteArrayView prefix) const noexcept
    {
        return startsWith(prefix.toStdStringView());
    }

    inline bool ByteArray::startsWith(StringView prefix) const noexcept
    {
        return startsWith(prefix.toStdStringView());
    }

    inline bool ByteArray::endsWith(ByteArrayView suffix) const noexcept
    {
        return endsWith(suffix.toStdStringView());
    }

    inline bool ByteArray::endsWith(StringView suffix) const noexcept
    {
        return endsWith(suffix.toStdStringView());
    }

    inline bool ByteArray::contains(ByteArrayView pattern) const noexcept
    {
        return indexOf(pattern) != npos;
    }

    inline bool ByteArray::contains(StringView pattern) const noexcept
    {
        return indexOf(pattern) != npos;
    }

    inline ByteArray& ByteArray::replace(ByteArrayView before, ByteArrayView after)
    {
        if (before.isEmpty())
            return *this;
        std::size_t pos = 0;
        while ((pos = indexOf(before, pos)) != npos)
        {
            m_data.erase(m_data.begin() + pos, m_data.begin() + pos + before.size());
            m_data.insert(m_data.begin() + pos, after.begin(), after.end());
            pos += after.size();
        }
        return *this;
    }

    inline ByteArray& ByteArray::remove(ByteArrayView pattern)
    {
        return replace(pattern, ByteArrayView{});
    }



    inline ByteArray ByteArrayList::join() const
    {
        return join(ByteArrayView{});
    }

    inline ByteArray ByteArrayList::join(ByteArrayView separator) const
    {
        if (empty())
            return {};

        const std::string_view sepSv = separator.toStdStringView();
        std::size_t totalSize = sepSv.size() * (size() - 1);
        for (const auto& item : *this)
            totalSize += item.size();

        ByteArray result;
        result.reserve(totalSize);
        for (std::size_t i = 0; i < size(); ++i)
        {
            if (i > 0 && !sepSv.empty())
                result.append(sepSv);
            result.append((*this)[i]);
        }
        return result;
    }

    inline ByteArray ByteArrayList::join(char separator) const
    {
        return join(ByteArrayView(&separator, 1));
    }

    inline ByteArray& ByteArray::assign(ByteArrayView view)
    {
        return assign(view.data(), view.size());
    }

    inline ByteArrayView ByteArray::view() const noexcept
    {
        return ByteArrayView(*this);
    }

    inline ByteArrayView StringView::toByteArrayView() const noexcept
    {
        return ByteArrayView(*this);
    }

    inline ByteArrayView String::toByteArrayView() const noexcept
    {
        return ByteArrayView(view());
    }

    inline ByteArrayView ByteArray::trimmedView() const noexcept
    {
        return view().trimmed();
    }

    inline bool ByteArray::matchesWildcard(ByteArrayView pattern, CaseSensitivity cs) const noexcept
    {
        return view().matchesWildcard(pattern, cs);
    }

    inline ByteArray& ByteArray::append(ByteArrayView value)
    {
        return append(value.data(), value.size());
    }

    inline ByteArray& ByteArray::prepend(ByteArrayView value)
    {
        return prepend(value.data(), value.size());
    }

    inline ByteArray& ByteArray::insert(std::size_t pos, ByteArrayView value)
    {
        return insert(pos, std::string_view(value));
    }

    inline ByteArray ByteArray::toPercentEncoding() const
    {
        return toPercentEncoding(ByteArrayView{}, ByteArrayView{}, '%');
    }

    inline ByteArray ByteArray::toPercentEncoding(ByteArrayView exclude) const
    {
        return toPercentEncoding(exclude, ByteArrayView{}, '%');
    }

    inline ByteArray ByteArray::toPercentEncoding(ByteArrayView exclude, ByteArrayView include, char percent) const
    {
        static constexpr char kHexUpper[] = "0123456789ABCDEF";
        const auto isUnreserved = [](unsigned char c) noexcept -> bool
        {
            return (c >= 'A' && c <= 'Z') ||
                   (c >= 'a' && c <= 'z') ||
                   (c >= '0' && c <= '9') ||
                   c == '-' || c == '.' || c == '_' || c == '~';
        };
        const auto containsByte = [](ByteArrayView view, char ch) noexcept -> bool
        {
            const std::string_view sv = view.toStdStringView();
            return sv.find(ch) != std::string_view::npos;
        };

        ByteArray out;
        out.reserve(m_data.size());
        for (value_type rawByte : m_data)
        {
            const char ch = static_cast<char>(rawByte);
            const auto uc = static_cast<unsigned char>(rawByte);
            const bool forcedEncode = !include.isEmpty() && containsByte(include, ch);
            const bool keepLiteral = !forcedEncode && (isUnreserved(uc) || (!exclude.isEmpty() && containsByte(exclude, ch)));
            if (keepLiteral)
            {
                out.append(rawByte);
            }
            else
            {
                out.append(static_cast<value_type>(percent));
                out.append(static_cast<value_type>(kHexUpper[(uc >> 4) & 0x0Fu]));
                out.append(static_cast<value_type>(kHexUpper[uc & 0x0Fu]));
            }
        }
        return out;
    }

    inline ByteArray ByteArray::fromPercentEncoding(ByteArrayView input, char percent)
    {
        const auto hexVal = [](unsigned char c) noexcept -> int
        {
            if (c >= '0' && c <= '9')
                return c - '0';
            if (c >= 'a' && c <= 'f')
                return c - 'a' + 10;
            if (c >= 'A' && c <= 'F')
                return c - 'A' + 10;
            return -1;
        };

        const std::string_view sv = input.toStdStringView();
        ByteArray out;
        out.reserve(sv.size());
        std::size_t i = 0;
        while (i < sv.size())
        {
            if (sv[i] == percent && i + 2 < sv.size())
            {
                const int hi = hexVal(static_cast<unsigned char>(sv[i + 1]));
                const int lo = hexVal(static_cast<unsigned char>(sv[i + 2]));
                if (hi >= 0 && lo >= 0)
                {
                    out.append(static_cast<value_type>((hi << 4) | lo));
                    i += 3;
                    continue;
                }
            }
            out.append(static_cast<value_type>(sv[i]));
            ++i;
        }
        return out;
    }

    inline String String::fromByteArray(ByteArrayView bytes)
    {
        return String(std::string_view(bytes));
    }
} // namespace Kite

namespace Kite::Detail
{
    template <>
    struct TextViewExtractor<Kite::ByteArray>
    {
        static constexpr bool supported = true;
        static std::string_view view(const Kite::ByteArray& v) noexcept { return std::string_view(v.view()); }
    };

    template <>
    struct TextViewExtractor<Kite::ByteArrayView>
    {
        static constexpr bool supported = true;
        static constexpr std::string_view view(Kite::ByteArrayView v) noexcept { return std::string_view(v); }
    };
} // namespace Kite::Detail

namespace std
{
    template <> struct hash<Kite::ByteArray>
    {
        std::size_t operator()(const Kite::ByteArray& b) const noexcept
        {
            return std::hash<std::string_view>{}(std::string_view(b.view()));
        }
    };

    template <> struct hash<Kite::ByteArrayView>
    {
        std::size_t operator()(Kite::ByteArrayView b) const noexcept
        {
            return std::hash<std::string_view>{}(std::string_view(b));
        }
    };
} // namespace std
