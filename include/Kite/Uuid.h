// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "RandomGenerator.h"
#include "String.h"

#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <span>

namespace Kite
{
    namespace UuidHashDetail
    {
        inline uint32 rotl32(uint32 x, unsigned int n) noexcept
        {
            return (x << n) | (x >> (32u - n));
        }

        inline Array<uint8, 16> md5(const uint8* data, sizetype len)
        {
            static constexpr uint32 s[64] = {
                7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
                5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
                4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21
            };
            static constexpr uint32 k[64] = {
                0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu, 0xf57c0fafu, 0x4787c62au, 0xa8304613u, 0xfd469501u,
                0x698098d8u, 0x8b44f7afu, 0xffff5bb1u, 0x895cd7beu, 0x6b901122u, 0xfd987193u, 0xa679438eu, 0x49b40821u,
                0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau, 0xd62f105du, 0x02441453u, 0xd8a1e681u, 0xe7d3fbc8u,
                0x21e1cde6u, 0xc33707d6u, 0xf4d50d87u, 0x455a14edu, 0xa9e3e905u, 0xfcefa3f8u, 0x676f02d9u, 0x8d2a4c8au,
                0xfffa3942u, 0x8771f681u, 0x6d9d6122u, 0xfde5380cu, 0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u,
                0x289b7ec6u, 0xeaa127fau, 0xd4ef3085u, 0x04881d05u, 0xd9d4d039u, 0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u,
                0xf4292244u, 0x432aff97u, 0xab9423a7u, 0xfc93a039u, 0x655b59c3u, 0x8f0ccc92u, 0xffeff47du, 0x85845dd1u,
                0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u, 0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u
            };

            uint32 a0 = 0x67452301u;
            uint32 b0 = 0xefcdab89u;
            uint32 c0 = 0x98badcfeu;
            uint32 d0 = 0x10325476u;

            const sizetype paddedLen = ((len + 8u) / 64u + 1u) * 64u;
            ByteArray msg(paddedLen, '\0');
            if (len > 0 && data)
                std::memcpy(msg.data(), data, len);
            msg[len] = static_cast<ByteArray::value_type>(0x80u);
            const uint64 bitLen = static_cast<uint64>(len) * 8ULL;
            for (unsigned int i = 0; i < 8u; ++i)
                msg[paddedLen - 8u + i] = static_cast<ByteArray::value_type>((bitLen >> (8u * i)) & 0xffu);

            const auto* bytes = reinterpret_cast<const uint8*>(msg.data());
            for (sizetype offset = 0; offset < paddedLen; offset += 64u)
            {
                uint32 m[16]{};
                for (unsigned int j = 0; j < 16u; ++j)
                {
                    const sizetype idx = offset + j * 4u;
                    m[j] = static_cast<uint32>(bytes[idx]) | (static_cast<uint32>(bytes[idx + 1u]) << 8u) |
                           (static_cast<uint32>(bytes[idx + 2u]) << 16u) | (static_cast<uint32>(bytes[idx + 3u]) << 24u);
                }

                uint32 a = a0;
                uint32 b = b0;
                uint32 c = c0;
                uint32 d = d0;
                for (unsigned int i = 0; i < 64u; ++i)
                {
                    uint32 f = 0;
                    unsigned int g = 0;
                    if (i < 16u)
                    {
                        f = (b & c) | ((~b) & d);
                        g = i;
                    }
                    else if (i < 32u)
                    {
                        f = (d & b) | ((~d) & c);
                        g = (5u * i + 1u) % 16u;
                    }
                    else if (i < 48u)
                    {
                        f = b ^ c ^ d;
                        g = (3u * i + 5u) % 16u;
                    }
                    else
                    {
                        f = c ^ (b | (~d));
                        g = (7u * i) % 16u;
                    }
                    f = f + a + k[i] + m[g];
                    a = d;
                    d = c;
                    c = b;
                    b = b + rotl32(f, s[i]);
                }
                a0 += a;
                b0 += b;
                c0 += c;
                d0 += d;
            }

            Array<uint8, 16> digest{};
            const uint32 words[4] = {a0, b0, c0, d0};
            for (unsigned int i = 0; i < 4u; ++i)
            {
                digest[i * 4u] = static_cast<uint8>(words[i] & 0xffu);
                digest[i * 4u + 1u] = static_cast<uint8>((words[i] >> 8u) & 0xffu);
                digest[i * 4u + 2u] = static_cast<uint8>((words[i] >> 16u) & 0xffu);
                digest[i * 4u + 3u] = static_cast<uint8>((words[i] >> 24u) & 0xffu);
            }
            return digest;
        }

        inline Array<uint8, 20> sha1(const uint8* data, sizetype len)
        {
            uint32 h0 = 0x67452301u;
            uint32 h1 = 0xefcdab89u;
            uint32 h2 = 0x98badcfeu;
            uint32 h3 = 0x10325476u;
            uint32 h4 = 0xc3d2e1f0u;

            const sizetype paddedLen = ((len + 8u) / 64u + 1u) * 64u;
            ByteArray msg(paddedLen, '\0');
            if (len > 0 && data)
                std::memcpy(msg.data(), data, len);
            msg[len] = static_cast<ByteArray::value_type>(0x80u);
            const uint64 bitLen = static_cast<uint64>(len) * 8ULL;
            for (unsigned int i = 0; i < 8u; ++i)
                msg[paddedLen - 8u + i] = static_cast<ByteArray::value_type>((bitLen >> (56u - 8u * i)) & 0xffu);

            const auto* bytes = reinterpret_cast<const uint8*>(msg.data());
            for (sizetype offset = 0; offset < paddedLen; offset += 64u)
            {
                uint32 w[80]{};
                for (unsigned int j = 0; j < 16u; ++j)
                {
                    const sizetype idx = offset + j * 4u;
                    w[j] = (static_cast<uint32>(bytes[idx]) << 24u) | (static_cast<uint32>(bytes[idx + 1u]) << 16u) |
                           (static_cast<uint32>(bytes[idx + 2u]) << 8u) | static_cast<uint32>(bytes[idx + 3u]);
                }
                for (unsigned int j = 16u; j < 80u; ++j)
                    w[j] = rotl32(w[j - 3u] ^ w[j - 8u] ^ w[j - 14u] ^ w[j - 16u], 1u);

                uint32 a = h0;
                uint32 b = h1;
                uint32 c = h2;
                uint32 d = h3;
                uint32 e = h4;
                for (unsigned int i = 0; i < 80u; ++i)
                {
                    uint32 f = 0;
                    uint32 k = 0;
                    if (i < 20u)
                    {
                        f = (b & c) | ((~b) & d);
                        k = 0x5a827999u;
                    }
                    else if (i < 40u)
                    {
                        f = b ^ c ^ d;
                        k = 0x6ed9eba1u;
                    }
                    else if (i < 60u)
                    {
                        f = (b & c) | (b & d) | (c & d);
                        k = 0x8f1bbcdcu;
                    }
                    else
                    {
                        f = b ^ c ^ d;
                        k = 0xca62c1d6u;
                    }
                    const uint32 temp = rotl32(a, 5u) + f + e + k + w[i];
                    e = d;
                    d = c;
                    c = rotl32(b, 30u);
                    b = a;
                    a = temp;
                }
                h0 += a;
                h1 += b;
                h2 += c;
                h3 += d;
                h4 += e;
            }

            Array<uint8, 20> digest{};
            const uint32 words[5] = {h0, h1, h2, h3, h4};
            for (unsigned int i = 0; i < 5u; ++i)
            {
                digest[i * 4u] = static_cast<uint8>((words[i] >> 24u) & 0xffu);
                digest[i * 4u + 1u] = static_cast<uint8>((words[i] >> 16u) & 0xffu);
                digest[i * 4u + 2u] = static_cast<uint8>((words[i] >> 8u) & 0xffu);
                digest[i * 4u + 3u] = static_cast<uint8>(words[i] & 0xffu);
            }
            return digest;
        }
    } // namespace UuidHashDetail

    namespace UuidDetail = UuidHashDetail;

    /// @brief RFC 4122 Universally Unique Identifier (UUID v3, v4, v5) generator and parser.
    ///
    /// @code
    /// Uuid id = Uuid::createUuid();
    /// println("UUID: {}", id.toString());
    /// @endcode
    class Uuid
    {
    public:
        enum StringFormat
        {
            WithBraces,
            WithoutBraces,
            Id128
        };

        constexpr Uuid() noexcept = default;

        explicit constexpr Uuid(const Array<uint8, 16>& rawBytes) noexcept : bytes(rawBytes) {}

        explicit constexpr Uuid(const std::array<uint8, 16>& rawBytes) noexcept : bytes(Array<uint8, 16>::fromStdArray(rawBytes)) {}

        static Uuid createUuid()
        {
            Array<uint8, 16> raw{};
            RandomGenerator::system()->fillBytes(raw.data(), raw.size());

            // RFC 4122 version 4 & variant 1
            raw[6] = static_cast<uint8>((raw[6] & 0x0Fu) | 0x40u);
            raw[8] = static_cast<uint8>((raw[8] & 0x3Fu) | 0x80u);
            return Uuid(raw);
        }

        static Uuid fromString(const char* text)
        {
            return text ? fromString(StringView(text)) : Uuid();
        }

        static Uuid fromString(StringView text)
        {
            StringView sv = text.trimmed();
            if (sv.size() >= 2 && sv.startsWith('{') && sv.endsWith('}'))
                sv = sv.sliced(1, sv.size() - 2);
            if (sv.startsWith("urn:uuid:"))
                sv = sv.sliced(9);

            String hexOnly;
            hexOnly.reserve(32);
            for (char c : sv)
            {
                if (c == '-')
                    continue;
                if (!std::isxdigit(static_cast<unsigned char>(c)))
                    return {};
                hexOnly.append(c);
            }

            if (hexOnly.size() != 32)
                return {};

            auto hexVal = [](char h) noexcept -> int
            {
                if (h >= '0' && h <= '9')
                    return h - '0';
                if (h >= 'a' && h <= 'f')
                    return 10 + (h - 'a');
                if (h >= 'A' && h <= 'F')
                    return 10 + (h - 'A');
                return -1;
            };

            Array<uint8, 16> raw{};
            for (sizetype i = 0; i < 16; ++i)
            {
                const int hi = hexVal(hexOnly[i * 2]);
                const int lo = hexVal(hexOnly[i * 2 + 1]);
                if (hi < 0 || lo < 0)
                    return {};
                raw[i] = static_cast<uint8>((hi << 4) | lo);
            }
            return Uuid(raw);
        }

        constexpr bool isNull() const noexcept
        {
            for (uint8 b : bytes)
            {
                if (b != 0)
                    return false;
            }
            return true;
        }

        String toString(StringFormat format = WithoutBraces) const
        {
            Array<char, 42> buf{};
            if (format == Id128)
            {
                std::snprintf(
                    buf.data(),
                    buf.size(),
                    "%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x",
                    bytes[0],
                    bytes[1],
                    bytes[2],
                    bytes[3],
                    bytes[4],
                    bytes[5],
                    bytes[6],
                    bytes[7],
                    bytes[8],
                    bytes[9],
                    bytes[10],
                    bytes[11],
                    bytes[12],
                    bytes[13],
                    bytes[14],
                    bytes[15]
                );
                return String(buf.data());
            }

            const char* fmt = (format == WithBraces)
                                  ? "{%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x}"
                                  : "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x";

            std::snprintf(
                buf.data(),
                buf.size(),
                fmt,
                bytes[0],
                bytes[1],
                bytes[2],
                bytes[3],
                bytes[4],
                bytes[5],
                bytes[6],
                bytes[7],
                bytes[8],
                bytes[9],
                bytes[10],
                bytes[11],
                bytes[12],
                bytes[13],
                bytes[14],
                bytes[15]
            );
            return String(buf.data());
        }

        const Array<uint8, 16>& toBytes() const noexcept
        {
            return bytes;
        }

        constexpr const std::array<uint8, 16>& toStdArray() const noexcept
        {
            return bytes.toStdArray();
        }

        std::span<const uint8, 16> toStdSpan() const noexcept
        {
            return std::span<const uint8, 16>(bytes.data(), 16);
        }

        static constexpr Uuid fromStdArray(const std::array<uint8, 16>& rawBytes) noexcept
        {
            return Uuid(rawBytes);
        }

        static Uuid fromStdSpan(std::span<const uint8, 16> rawBytes) noexcept
        {
            Array<uint8, 16> arr{};
            for (sizetype i = 0; i < 16; ++i)
                arr[i] = rawBytes[i];
            return Uuid(arr);
        }

        ByteArray toByteArray() const
        {
            return ByteArray(bytes.data(), bytes.size());
        }

        ByteArray toRfc4122() const
        {
            return toByteArray();
        }

        static Uuid fromByteArray(ByteArrayView raw) noexcept
        {
            return fromRfc4122(raw);
        }

        static Uuid fromRfc4122(ByteArrayView raw) noexcept
        {
            if (raw.size() != 16)
                return {};
            Array<uint8, 16> arr{};
            for (sizetype i = 0; i < 16; ++i)
                arr[i] = static_cast<uint8>(raw[i]);
            return Uuid(arr);
        }

        constexpr bool operator==(const Uuid& other) const noexcept
        {
            return bytes == other.bytes;
        }

        constexpr bool operator!=(const Uuid& other) const noexcept
        {
            return bytes != other.bytes;
        }

        constexpr bool operator<(const Uuid& other) const noexcept
        {
            return bytes < other.bytes;
        }

    private:
        Array<uint8, 16> bytes{};
    };
} // namespace Kite

namespace std
{
    template <> struct hash<Kite::Uuid>
    {
        Kite::sizetype operator()(const Kite::Uuid& u) const noexcept
        {
            const auto& b = u.toBytes();
            Kite::sizetype h = 1469598103934665603ULL;
            for (Kite::uint8 byte : b)
            {
                h ^= static_cast<Kite::sizetype>(byte);
                h *= 1099511628211ULL;
            }
            return h;
        }
    };
} // namespace std
