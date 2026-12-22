// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "DateTime.h"
#include "Thread.h"

#include <cerrno>
#include <cstring>
#include <type_traits>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifdef max
#undef max
#endif
#ifdef min
#undef min
#endif
#include <bcrypt.h>
#if defined(_MSC_VER)
#pragma comment(lib, "bcrypt.lib")
#endif
#elif defined(__linux__)
#include <sys/random.h>
#elif defined(__APPLE__)
#include <stdlib.h>
#endif

#if defined(__x86_64__) || defined(_M_X64)
#if defined(__GNUC__) || defined(__clang__)
#include <cpuid.h>
#endif
#include <emmintrin.h>
#include <wmmintrin.h>
#endif

namespace Kite
{
    namespace RandomDetail
    {
        inline constexpr uint64 splitMix64(uint64& state) noexcept
        {
            uint64 z = (state += 0x9E3779B97F4A7C15ULL);
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            return z ^ (z >> 31);
        }

        inline constexpr Array<uint8, 256> kAesSbox = {
            {0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76, 0xca, 0x82,
             0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0, 0xb7, 0xfd, 0x93, 0x26,
             0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15, 0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96,
             0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75, 0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0,
             0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84, 0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb,
             0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf, 0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f,
             0x50, 0x3c, 0x9f, 0xa8, 0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5, 0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff,
             0xf3, 0xd2, 0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
             0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb, 0xe0, 0x32,
             0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79, 0xe7, 0xc8, 0x37, 0x6d,
             0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08, 0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6,
             0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a, 0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e,
             0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e, 0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e,
             0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf, 0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f,
             0xb0, 0x54, 0xbb, 0x16}};

        inline constexpr uint8 gfMul2(uint8 x) noexcept
        {
            return static_cast<uint8>((x << 1) ^ ((x & 0x80u) ? 0x1bu : 0x00u));
        }

        inline bool cpuSupportsAesNi() noexcept
        {
            static const bool supported = []() noexcept -> bool
            {
#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
                unsigned int eax = 0, ebx = 0, ecx = 0, edx = 0;
                return __get_cpuid(1, &eax, &ebx, &ecx, &edx) != 0 && ((ecx & (1u << 25)) != 0);
#elif defined(_M_X64)
                Array<int, 4> info{};
                __cpuid(info.data(), 1);
                return (*(info.data() + 2) & (1 << 25)) != 0;
#else
                return false;
#endif
            }();
            return supported;
        }

        class Aes256CtrEngine
        {
        public:
            Aes256CtrEngine() noexcept = default;
            void setKey256(const uint8* key32) noexcept;
            void seed64(uint64 seedValue) noexcept;
            uint64 next64() noexcept;
            void processBytes(uint8* dst, sizetype size, bool xorMode) noexcept;
            void discardBytes(sizetype byteCount) noexcept;
            void swProcess(uint8* out, sizetype size, bool xorMode) noexcept;

        private:
            void swBlock(uint64 ctr, uint8* out) const noexcept;
            void processBlocks(uint8* out, sizetype size, bool xorMode) noexcept;

            alignas(16) Array<uint8, 240> roundKeys{};
            alignas(16) Array<uint8, 64> cache{};
            uint64 counter = 0ULL;
            sizetype cacheOffset = 64;
        };

        inline void Aes256CtrEngine::setKey256(const uint8* key32) noexcept
        {
            std::memcpy(roundKeys.data(), key32, 32);
            const uint8* sb = kAesSbox.data();
            uint8* rk = roundKeys.data();
            uint8 rcon = 1u;
            for (int i = 32; i < 240; i += 4)
            {
                uint8 t0 = *(rk + i - 4), t1 = *(rk + i - 3), t2 = *(rk + i - 2), t3 = *(rk + i - 1);
                if (i % 32 == 0)
                {
                    const uint8 u = *(sb + t1);
                    t1 = *(sb + t2);
                    t2 = *(sb + t3);
                    t3 = *(sb + t0);
                    t0 = static_cast<uint8>(u ^ rcon);
                    rcon = gfMul2(rcon);
                }
                else if (i % 32 == 16)
                {
                    t0 = *(sb + t0);
                    t1 = *(sb + t1);
                    t2 = *(sb + t2);
                    t3 = *(sb + t3);
                }
                *(rk + i + 0) = static_cast<uint8>(*(rk + i - 32) ^ t0);
                *(rk + i + 1) = static_cast<uint8>(*(rk + i - 31) ^ t1);
                *(rk + i + 2) = static_cast<uint8>(*(rk + i - 30) ^ t2);
                *(rk + i + 3) = static_cast<uint8>(*(rk + i - 29) ^ t3);
            }
            counter = 0ULL;
            cacheOffset = 64;
        }

        inline void Aes256CtrEngine::seed64(uint64 seedValue) noexcept
        {
            Array<uint64, 4> key{};
            for (sizetype i = 0; i < 4; ++i)
                *(key.data() + i) = splitMix64(seedValue);
            setKey256(reinterpret_cast<const uint8*>(key.data()));
        }

        inline uint64 Aes256CtrEngine::next64() noexcept
        {
            if (cacheOffset > 56)
            {
                processBlocks(cache.data(), 64, false);
                cacheOffset = 0;
            }
            uint64 v = 0;
            std::memcpy(&v, cache.data() + cacheOffset, 8);
            cacheOffset += 8;
            return v;
        }

        inline void Aes256CtrEngine::processBytes(uint8* dst, sizetype size, bool xorMode) noexcept
        {
            if (size == 0)
                return;

            if (cacheOffset < 64)
            {
                const sizetype avail = 64 - cacheOffset;
                const sizetype n = size < avail ? size : avail;
                if (xorMode)
                {
                    for (sizetype i = 0; i < n; ++i)
                        *(dst + i) ^= *(cache.data() + cacheOffset + i);
                }
                else
                {
                    std::memcpy(dst, cache.data() + cacheOffset, n);
                }
                cacheOffset += n;
                dst += n;
                size -= n;
            }

            if (size > 0)
                processBlocks(dst, size, xorMode);
        }

        inline void Aes256CtrEngine::discardBytes(sizetype byteCount) noexcept
        {
            while (byteCount > 0)
            {
                if (cacheOffset < 64)
                {
                    const sizetype avail = 64 - cacheOffset;
                    const sizetype step = byteCount < avail ? byteCount : avail;
                    cacheOffset += step;
                    byteCount -= step;
                }
                else if (byteCount >= 64)
                {
                    const sizetype blocks = byteCount / 16;
                    counter += static_cast<uint64>(blocks);
                    byteCount -= blocks * 16;
                }
                else
                {
                    processBlocks(cache.data(), 64, false);
                    cacheOffset = 0;
                }
            }
        }

        inline void Aes256CtrEngine::swBlock(uint64 ctr, uint8* out) const noexcept
        {
            const uint8* sb = kAesSbox.data();
            const uint8* rk = roundKeys.data();
            Array<uint8, 16> sArr{};
            uint8* s = sArr.data();
            std::memcpy(s, &ctr, 8);

            for (int i = 0; i < 16; ++i)
                *(s + i) ^= *(rk + i);

            for (int r = 1; r <= 14; ++r)
            {
                for (int i = 0; i < 16; ++i)
                    *(s + i) = *(sb + *(s + i));

                uint8 t = *(s + 1);
                *(s + 1) = *(s + 5);
                *(s + 5) = *(s + 9);
                *(s + 9) = *(s + 13);
                *(s + 13) = t;
                t = *(s + 2);
                *(s + 2) = *(s + 10);
                *(s + 10) = t;
                t = *(s + 6);
                *(s + 6) = *(s + 14);
                *(s + 14) = t;
                t = *(s + 15);
                *(s + 15) = *(s + 11);
                *(s + 11) = *(s + 7);
                *(s + 7) = *(s + 3);
                *(s + 3) = t;

                if (r < 14)
                {
                    for (int c = 0; c < 16; c += 4)
                    {
                        const uint8 a = *(s + c), b = *(s + c + 1), d = *(s + c + 2), e = *(s + c + 3);
                        const uint8 h = static_cast<uint8>(a ^ b ^ d ^ e);
                        *(s + c + 0) ^= static_cast<uint8>(h ^ gfMul2(static_cast<uint8>(a ^ b)));
                        *(s + c + 1) ^= static_cast<uint8>(h ^ gfMul2(static_cast<uint8>(b ^ d)));
                        *(s + c + 2) ^= static_cast<uint8>(h ^ gfMul2(static_cast<uint8>(d ^ e)));
                        *(s + c + 3) ^= static_cast<uint8>(h ^ gfMul2(static_cast<uint8>(e ^ a)));
                    }
                }
                for (int i = 0; i < 16; ++i)
                    *(s + i) ^= *(rk + r * 16 + i);
            }
            std::memcpy(out, s, 16);
        }

        inline void Aes256CtrEngine::swProcess(uint8* out, sizetype size, bool xorMode) noexcept
        {
            while (size > 0)
            {
                Array<uint8, 16> tmp{};
                swBlock(counter++, tmp.data());
                const sizetype n = size < 16 ? size : 16;
                if (xorMode)
                    for (sizetype i = 0; i < n; ++i)
                        *(out + i) ^= *(tmp.data() + i);
                else
                    std::memcpy(out, tmp.data(), n);
                out += n;
                size -= n;
            }
        }

#if defined(__x86_64__) || defined(_M_X64)
#if defined(__GNUC__) || defined(__clang__)
        __attribute__((target("aes,sse2")))
#endif
        inline void
        hwAes256Process(const uint8* rkBytes, uint64& ctr, uint8* out, sizetype size) noexcept
        {
            const auto* k = reinterpret_cast<const __m128i*>(rkBytes);
            const __m128i one = _mm_set_epi64x(0, 1);
            const __m128i four = _mm_set_epi64x(0, 4);
            __m128i c0 = _mm_set_epi64x(0, static_cast<long long>(ctr));
            __m128i c1 = _mm_add_epi64(c0, one);
            __m128i c2 = _mm_add_epi64(c1, one);
            __m128i c3 = _mm_add_epi64(c2, one);

            while (size >= 64)
            {
                __m128i b0 = _mm_xor_si128(c0, *k), b1 = _mm_xor_si128(c1, *k);
                __m128i b2 = _mm_xor_si128(c2, *k), b3 = _mm_xor_si128(c3, *k);
                for (int r = 1; r < 14; ++r)
                {
                    b0 = _mm_aesenc_si128(b0, *(k + r));
                    b1 = _mm_aesenc_si128(b1, *(k + r));
                    b2 = _mm_aesenc_si128(b2, *(k + r));
                    b3 = _mm_aesenc_si128(b3, *(k + r));
                }
                _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 0), _mm_aesenclast_si128(b0, *(k + 14)));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 16), _mm_aesenclast_si128(b1, *(k + 14)));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 32), _mm_aesenclast_si128(b2, *(k + 14)));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 48), _mm_aesenclast_si128(b3, *(k + 14)));
                c0 = _mm_add_epi64(c0, four);
                c1 = _mm_add_epi64(c1, four);
                c2 = _mm_add_epi64(c2, four);
                c3 = _mm_add_epi64(c3, four);
                ctr += 4ULL;
                out += 64;
                size -= 64;
            }
        }

#if defined(__GNUC__) || defined(__clang__)
        __attribute__((target("aes,sse2")))
#endif
        inline void
        hwAes256Xor(const uint8* rkBytes, uint64& ctr, uint8* out, sizetype size) noexcept
        {
            const auto* k = reinterpret_cast<const __m128i*>(rkBytes);
            const __m128i one = _mm_set_epi64x(0, 1), four = _mm_set_epi64x(0, 4);
            __m128i c0 = _mm_set_epi64x(0, static_cast<long long>(ctr));
            __m128i c1 = _mm_add_epi64(c0, one), c2 = _mm_add_epi64(c1, one), c3 = _mm_add_epi64(c2, one);

            while (size >= 64)
            {
                __m128i b0 = _mm_xor_si128(c0, *k), b1 = _mm_xor_si128(c1, *k);
                __m128i b2 = _mm_xor_si128(c2, *k), b3 = _mm_xor_si128(c3, *k);
                for (int r = 1; r < 14; ++r)
                {
                    b0 = _mm_aesenc_si128(b0, *(k + r));
                    b1 = _mm_aesenc_si128(b1, *(k + r));
                    b2 = _mm_aesenc_si128(b2, *(k + r));
                    b3 = _mm_aesenc_si128(b3, *(k + r));
                }
                b0 = _mm_xor_si128(
                    _mm_aesenclast_si128(b0, *(k + 14)), _mm_loadu_si128(reinterpret_cast<const __m128i*>(out + 0))
                );
                b1 = _mm_xor_si128(
                    _mm_aesenclast_si128(b1, *(k + 14)), _mm_loadu_si128(reinterpret_cast<const __m128i*>(out + 16))
                );
                b2 = _mm_xor_si128(
                    _mm_aesenclast_si128(b2, *(k + 14)), _mm_loadu_si128(reinterpret_cast<const __m128i*>(out + 32))
                );
                b3 = _mm_xor_si128(
                    _mm_aesenclast_si128(b3, *(k + 14)), _mm_loadu_si128(reinterpret_cast<const __m128i*>(out + 48))
                );
                _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 0), b0);
                _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 16), b1);
                _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 32), b2);
                _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 48), b3);
                c0 = _mm_add_epi64(c0, four);
                c1 = _mm_add_epi64(c1, four);
                c2 = _mm_add_epi64(c2, four);
                c3 = _mm_add_epi64(c3, four);
                ctr += 4ULL;
                out += 64;
                size -= 64;
            }
        }
#endif

        inline void Aes256CtrEngine::processBlocks(uint8* out, sizetype size, bool xorMode) noexcept
        {
#if defined(__x86_64__) || defined(_M_X64)
            if (cpuSupportsAesNi() && size >= 64)
            {
                const sizetype aligned = size & ~static_cast<sizetype>(63);
                if (xorMode)
                    hwAes256Xor(roundKeys.data(), counter, out, aligned);
                else
                    hwAes256Process(roundKeys.data(), counter, out, aligned);
                out += aligned;
                size -= aligned;
            }
#endif
            if (size > 0)
                swProcess(out, size, xorMode);
        }

        class QtMt19937Engine
        {
        public:
            static constexpr sizetype StateSize = 624;

            explicit QtMt19937Engine(uint32 s = 5489u) noexcept
            {
                seed(s);
            }

            void seed(uint32 s) noexcept
            {
                uint32* st = state.data();
                *st = s;
                for (sizetype i = 1; i < StateSize; ++i)
                    *(st + i) = 1812433253u * (*(st + i - 1) ^ (*(st + i - 1) >> 30)) + static_cast<uint32>(i);
                index = StateSize;
            }

            void seedBuffer(const uint32* buf, sizetype len) noexcept;

            uint32 next32() noexcept
            {
                if (index >= StateSize)
                    twist();
                uint32 y = *(state.data() + index++);
                y ^= (y >> 11);
                y ^= (y << 7) & 0x9d2c5680u;
                y ^= (y << 15) & 0xefc60000u;
                y ^= (y >> 18);
                return y;
            }

            uint64 next64() noexcept
            {
                const uint64 lo = next32();
                const uint64 hi = next32();
                return (hi << 32) | lo;
            }

        private:
            void twist() noexcept
            {
                uint32* st = state.data();
                for (sizetype i = 0; i < StateSize; ++i)
                {
                    const uint32 x = (*(st + i) & 0x80000000u) | (*(st + ((i + 1) % StateSize)) & 0x7fffffffu);
                    uint32 xA = x >> 1;
                    if ((x & 1u) != 0u)
                        xA ^= 0x9908b0dfu;
                    *(st + i) = *(st + ((i + 397) % StateSize)) ^ xA;
                }
                index = 0;
            }

            Array<uint32, StateSize> state{};
            sizetype index = StateSize;
        };

        inline void QtMt19937Engine::seedBuffer(const uint32* buf, sizetype len) noexcept
        {
            uint32* st = state.data();
            for (sizetype i = 0; i < StateSize; ++i)
                *(st + i) = 0x8b8b8b8bu;

            constexpr sizetype p = 306;
            constexpr sizetype q = 317;
            const sizetype m = (len + 1 > StateSize) ? (len + 1) : StateSize;

            for (sizetype k = 0; k < m; ++k)
            {
                const sizetype kp = (k + p) % StateSize;
                const sizetype kq = (k + q) % StateSize;
                const sizetype km = k % StateSize;
                const sizetype kprev = (k == 0) ? (StateSize - 1) : ((k - 1) % StateSize);
                uint32 r1 = *(st + km) ^ *(st + kp) ^ *(st + kprev);
                r1 = 1664525u * (r1 ^ (r1 >> 27));
                uint32 r2 = r1 + static_cast<uint32>(km);
                if (k == 0)
                    r2 += static_cast<uint32>(len);
                else if (k <= len && buf)
                    r2 += *(buf + k - 1);
                *(st + kp) += r1;
                *(st + kq) += r2;
                *(st + km) = r2;
            }

            for (sizetype k = m; k < m + StateSize; ++k)
            {
                const sizetype kp = (k + p) % StateSize;
                const sizetype kq = (k + q) % StateSize;
                const sizetype km = k % StateSize;
                const sizetype kprev = (k - 1) % StateSize;
                uint32 r3 = *(st + km) + *(st + kp) + *(st + kprev);
                r3 = 1566083941u * (r3 ^ (r3 >> 27));
                const uint32 r4 = r3 - static_cast<uint32>(km);
                *(st + kp) ^= r3;
                *(st + kq) ^= r4;
                *(st + km) = r4;
            }
            index = StateSize;
        }

        template <typename Next64Fn> inline uint64 boundedU64(uint64 range, Next64Fn&& next64) noexcept
        {
            if (range <= 1ULL)
                return 0ULL;
            const uint64 threshold = (0ULL - range) % range;
            while (true)
            {
                const uint64 r = next64();
                if (r >= threshold)
                    return r % range;
            }
        }
    } // namespace RandomDetail

    class RandomGenerator
    {
    public:
        explicit RandomGenerator(uint32 seedValue = 1u) noexcept
        {
            seed(static_cast<uint64>(seedValue));
        }

        explicit RandomGenerator(uint64 seedValue) noexcept
        {
            seed(seedValue);
        }

        RandomGenerator(const uint32* seedBuffer, sizetype len) noexcept
        {
            seed(seedBuffer, len);
        }

        explicit RandomGenerator(Span<const uint32> seedWords) noexcept
        {
            seed(seedWords);
        }

        explicit RandomGenerator(Span<const uint64> seedWords64) noexcept
        {
            seed(seedWords64);
        }

        explicit RandomGenerator(ByteArrayView keyBytes) noexcept
        {
            seed(keyBytes);
        }

        void seed(uint32 seedValue = 1u) noexcept
        {
            engine.seed64(static_cast<uint64>(seedValue));
        }

        void seed(uint64 seedValue) noexcept
        {
            engine.seed64(seedValue);
        }

        void seed(const uint32* seedBuffer, sizetype len) noexcept;

        void seed(Span<const uint32> seedWords) noexcept
        {
            seed(seedWords.data(), seedWords.size());
        }

        void seed(Span<const uint64> seedWords64) noexcept
        {
            seedBytes(Span<const uint8>(
                reinterpret_cast<const uint8*>(seedWords64.data()), seedWords64.size() * sizeof(uint64)
            ));
        }

        void seed(ByteArrayView keyBytes) noexcept
        {
            seedBytes(Span<const uint8>(keyBytes.bytesData(), keyBytes.size()));
        }

        void seedBytes(Span<const uint8> keyBytes) noexcept;

        uint32 generate() noexcept
        {
            return static_cast<uint32>(engine.next64() & 0xFFFFFFFFULL);
        }

        uint64 generate64() noexcept
        {
            return engine.next64();
        }

        double generateDouble() noexcept
        {
            constexpr double scale = 1.0 / 9007199254740992.0; // 2^53
            return static_cast<double>(generate64() >> 11) * scale;
        }

        double bounded(double highest) noexcept
        {
            return highest > 0.0 ? generateDouble() * highest : 0.0;
        }

        uint32 bounded(uint32 highest) noexcept
        {
            return static_cast<uint32>(RandomDetail::boundedU64(highest, [this]() noexcept { return generate64(); }));
        }

        int bounded(int highest) noexcept
        {
            return highest > 1 ? static_cast<int>(bounded(static_cast<uint32>(highest))) : 0;
        }

        int bounded(int lowest, int highest) noexcept
        {
            if (highest <= lowest)
                return lowest;
            const uint64 range = static_cast<uint64>(static_cast<int64>(highest) - static_cast<int64>(lowest));
            return static_cast<int>(
                static_cast<int64>(lowest) +
                static_cast<int64>(RandomDetail::boundedU64(range, [this]() noexcept { return generate64(); }))
            );
        }

        uint32 bounded(uint32 lowest, uint32 highest) noexcept
        {
            return highest > lowest ? lowest + bounded(highest - lowest) : lowest;
        }

        int64 bounded(int64 lowest, int64 highest) noexcept
        {
            if (highest <= lowest)
                return lowest;
            const uint64 range = static_cast<uint64>(highest) - static_cast<uint64>(lowest);
            return lowest +
                   static_cast<int64>(RandomDetail::boundedU64(range, [this]() noexcept { return generate64(); }));
        }

        uint64 bounded(uint64 lowest, uint64 highest) noexcept
        {
            if (highest <= lowest)
                return lowest;
            return lowest + RandomDetail::boundedU64(highest - lowest, [this]() noexcept { return generate64(); });
        }

        void fillBytes(void* buffer, sizetype size) noexcept
        {
            if (!buffer || size == 0)
                return;
            auto* dst = static_cast<uint8*>(buffer);
            if (isSystemGenerator && fillSystemEntropy(dst, size))
                return;
            engine.processBytes(dst, size, false);
        }

        void xorBytes(void* buffer, sizetype size) noexcept
        {
            if (!buffer || size == 0)
                return;
            engine.processBytes(static_cast<uint8*>(buffer), size, true);
        }

        void xorWith(ByteArray& target) noexcept
        {
            if (!target.isEmpty())
                xorBytes(target.data(), target.size());
        }

        ByteArray generateBytes(sizetype size)
        {
            if (size == 0)
                return {};
            ByteArray out;
            out.resizeUninitialized(size);
            fillBytes(out.data(), size);
            return out;
        }

        template <typename Container> void fillRange(Container& container) noexcept
        {
            using ValueType = typename Container::value_type;
            static_assert(std::is_trivially_copyable_v<ValueType>, "Container value_type must be trivially copyable");
            if (!container.empty())
                fillBytes(container.data(), container.size() * sizeof(ValueType));
        }

        void discard(unsigned long long z) noexcept
        {
            engine.discardBytes(static_cast<sizetype>(z) * 8);
        }

        uint64 operator()() noexcept
        {
            return generate64();
        }

        static RandomGenerator* global() noexcept
        {
            thread_local RandomGenerator instance = securelySeeded();
            return &instance;
        }

        static RandomGenerator* system() noexcept
        {
            thread_local RandomGenerator sysInstance = makeSystemInstance();
            return &sysInstance;
        }

        static RandomGenerator securelySeeded() noexcept;

    private:
        static bool fillSystemEntropy(uint8* dst, sizetype size) noexcept
        {
#if defined(_WIN32)
            return ::BCryptGenRandom(
                       nullptr, reinterpret_cast<PUCHAR>(dst), static_cast<ULONG>(size), BCRYPT_USE_SYSTEM_PREFERRED_RNG
                   ) == 0;
#elif defined(__linux__)
            sizetype done = 0;
            while (done < size)
            {
                const auto n = ::getrandom(dst + done, size - done, 0);
                if (n > 0)
                {
                    done += static_cast<sizetype>(n);
                }
                else if (errno != EINTR)
                {
                    return false;
                }
            }
            return true;
#elif defined(__APPLE__)
            ::arc4random_buf(dst, size);
            return true;
#else
            (void)dst;
            (void)size;
            return false;
#endif
        }

        static RandomGenerator makeSystemInstance() noexcept
        {
            RandomGenerator g = securelySeeded();
            g.isSystemGenerator = true;
            return g;
        }

        RandomDetail::Aes256CtrEngine engine;
        bool isSystemGenerator = false;
    };

    inline void RandomGenerator::seed(const uint32* seedBuffer, sizetype len) noexcept
    {
        if (!seedBuffer || len == 0)
        {
            seed(1u);
            return;
        }
        if (len == 8)
        {
            engine.setKey256(reinterpret_cast<const uint8*>(seedBuffer));
            return;
        }
        Array<uint64, 4> key{};
        uint64 acc = 0x243F6A8885A308D3ULL;
        for (sizetype i = 0; i < len; ++i)
            acc = RandomDetail::splitMix64(acc ^= (static_cast<uint64>(*(seedBuffer + i)) + i * 0x9E3779B9ULL));
        for (sizetype j = 0; j < 4; ++j)
            *(key.data() + j) = RandomDetail::splitMix64(acc);
        engine.setKey256(reinterpret_cast<const uint8*>(key.data()));
    }

    inline void RandomGenerator::seedBytes(Span<const uint8> keyBytes) noexcept
    {
        if (keyBytes.size() == 32)
        {
            engine.setKey256(keyBytes.data());
            return;
        }
        Array<uint8, 32> key{};
        uint64 acc = 0x6A09E667F3BCC908ULL ^ static_cast<uint64>(keyBytes.size());
        for (sizetype i = 0; i < keyBytes.size(); ++i)
            acc = RandomDetail::splitMix64(acc ^= (static_cast<uint64>(*(keyBytes.data() + i)) << ((i & 7) * 8)));
        for (sizetype j = 0; j < 4; ++j)
        {
            const uint64 w = RandomDetail::splitMix64(acc);
            std::memcpy(key.data() + j * 8, &w, 8);
        }
        engine.setKey256(key.data());
    }

    inline RandomGenerator RandomGenerator::securelySeeded() noexcept
    {
        Array<uint64, 4> seedMaterial{};
        if (!fillSystemEntropy(reinterpret_cast<uint8*>(seedMaterial.data()), sizeof(seedMaterial)))
        {
            uint64 fallback = static_cast<uint64>(DateTime::now().toMSecsSinceEpoch()) ^
                              (static_cast<uint64>(Thread::currentThreadId()) << 16) ^
                              reinterpret_cast<uintptr_t>(&seedMaterial);
            for (sizetype i = 0; i < 4; ++i)
                *(seedMaterial.data() + i) = RandomDetail::splitMix64(fallback);
        }
        else
        {
            const auto nowMs = static_cast<uint64>(DateTime::now().toMSecsSinceEpoch());
            const auto tidVal = static_cast<uint64>(Thread::currentThreadId());
            *(seedMaterial.data() + 0) ^= RandomDetail::splitMix64(const_cast<uint64&>(nowMs));
            *(seedMaterial.data() + 1) ^= RandomDetail::splitMix64(const_cast<uint64&>(tidVal));
        }
        RandomGenerator gen;
        gen.engine.setKey256(reinterpret_cast<const uint8*>(seedMaterial.data()));
        return gen;
    }

    class QtRandomGenerator
    {
    public:
        explicit QtRandomGenerator(uint32 seedValue = 1u) noexcept
        {
            seed(seedValue);
        }

        QtRandomGenerator(const uint32* seedBuffer, sizetype len) noexcept
        {
            seed(seedBuffer, len);
        }

        explicit QtRandomGenerator(Span<const uint32> seedWords) noexcept
        {
            seed(seedWords);
        }

        void seed(uint32 seedValue = 1u) noexcept
        {
            seed(&seedValue, 1);
        }

        void seed(Span<const uint32> seedWords) noexcept
        {
            seed(seedWords.data(), seedWords.size());
        }

        void seed(const uint32* seedBuffer, sizetype len) noexcept
        {
            if (!seedBuffer || len <= 0)
            {
                engine.seedBuffer(nullptr, 0);
                return;
            }
            engine.seedBuffer(seedBuffer, len);
        }

        uint32 generate() noexcept
        {
            return engine.next32();
        }

        uint64 generate64() noexcept
        {
            return engine.next64();
        }

        double generateDouble() noexcept
        {
            constexpr double scale = 1.0 / 9007199254740992.0;
            return static_cast<double>(generate64() >> 11) * scale;
        }

        double bounded(double highest) noexcept
        {
            return generateDouble() * highest;
        }

        uint32 bounded(uint32 highest) noexcept
        {
            uint64 value = generate();
            value *= highest;
            value >>= 32;
            return static_cast<uint32>(value);
        }

        int bounded(int highest) noexcept
        {
            return highest > 0 ? static_cast<int>(bounded(static_cast<uint32>(highest))) : 0;
        }

        int bounded(int lowest, int highest) noexcept
        {
            return highest > lowest ? static_cast<int>(bounded(static_cast<uint32>(highest - lowest))) + lowest
                                    : lowest;
        }

        uint32 bounded(uint32 lowest, uint32 highest) noexcept
        {
            return highest > lowest ? bounded(highest - lowest) + lowest : lowest;
        }

        void fillRange(uint32* buffer, sizetype count) noexcept
        {
            if (!buffer || count <= 0)
                return;
            for (sizetype i = 0; i < count; ++i)
                *(buffer + i) = generate();
        }

        template <typename Container> void fillRange(Container& container) noexcept
        {
            using ValueType = typename Container::value_type;
            static_assert(std::is_trivially_copyable_v<ValueType>, "Container value_type must be trivially copyable");
            if (container.empty())
                return;
            auto* dst = reinterpret_cast<uint8*>(container.data());
            sizetype bytes = container.size() * sizeof(ValueType);
            while (bytes >= 4)
            {
                const uint32 v = generate();
                std::memcpy(dst, &v, 4);
                dst += 4;
                bytes -= 4;
            }
            if (bytes > 0)
            {
                const uint32 v = generate();
                std::memcpy(dst, &v, bytes);
            }
        }

        void discard(unsigned long long z) noexcept
        {
            for (unsigned long long i = 0; i < z; ++i)
                (void)generate();
        }

        uint32 operator()() noexcept
        {
            return generate();
        }

    private:
        RandomDetail::QtMt19937Engine engine;
    };

    /// @brief Lightweight, dependency-free AES-256-CTR stream cipher in Kite::Core.
    ///
    /// Uses hardware AES-NI (`_mm_aesenc_si128`) when available (~7.4 GB/s) and
    /// automatically falls back to constant-structure C++20 AES-256 on other CPUs.
    /// Note: CTR mode provides confidentiality only (no authentication tag). For AEAD
    /// encryption with integrity protection, use `Kite::Cipher` (`AES-256-GCM` / `ChaCha20-Poly1305`).
    class Aes256Ctr
    {
    public:
        static constexpr sizetype kKeySize = 32;

        Aes256Ctr() noexcept = default;

        explicit Aes256Ctr(Span<const uint8> key32, uint64 initialCounter = 0) noexcept
        {
            (void)setKey(key32, initialCounter);
        }

        bool setKey(Span<const uint8> key32, uint64 initialCounter = 0) noexcept
        {
            if (key32.size() != kKeySize || !key32.data())
            {
                m_valid = false;
                return false;
            }
            m_engine.setKey256(key32.data());
            if (initialCounter > 0)
                m_engine.discardBytes(static_cast<sizetype>(initialCounter) * 16);
            m_valid = true;
            return true;
        }

        bool isValid() const noexcept { return m_valid; }

        static bool isHardwareAccelerated() noexcept
        {
            return RandomDetail::cpuSupportsAesNi();
        }

        void discard(sizetype byteCount) noexcept
        {
            if (m_valid && byteCount > 0)
                m_engine.discardBytes(byteCount);
        }

        void processInPlace(uint8* data, sizetype size) noexcept
        {
            if (m_valid && data && size > 0)
                m_engine.processBytes(data, size, true);
        }

        void processInPlace(ByteArray& data) noexcept
        {
            if (m_valid && !data.isEmpty())
                m_engine.processBytes(data.data(), data.size(), true);
        }

        ByteArray process(ByteArrayView data)
        {
            if (!m_valid)
                return {};
            ByteArray out(data);
            if (!out.isEmpty())
                m_engine.processBytes(out.data(), out.size(), true);
            return out;
        }

        static ByteArray encrypt(ByteArrayView data, Span<const uint8> key32, uint64 initialCounter = 0)
        {
            Aes256Ctr cipher(key32, initialCounter);
            return cipher.process(data);
        }

        static ByteArray decrypt(ByteArrayView data, Span<const uint8> key32, uint64 initialCounter = 0)
        {
            return encrypt(data, key32, initialCounter);
        }

    private:
        RandomDetail::Aes256CtrEngine m_engine;
        bool m_valid = false;
    };
} // namespace Kite
