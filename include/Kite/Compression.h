// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

#ifdef KITE_ENABLE_ZLIB
#include <zlib.h>
#endif

namespace Kite
{
    enum class CompressionFormat
    {
        Auto,
        Zlib,
        Gzip,
        Qt,
        Deflate
    };

    namespace CompressionDetail
    {
        inline constexpr std::size_t kDefaultMaxUncompressedSize = 256u * 1024u * 1024u;

        inline uint32 adler32(Span<const uint8> data) noexcept
        {
            constexpr uint32 kModAdler = 65521u;
            uint32 a = 1u;
            uint32 b = 0u;
            std::size_t idx = 0;
            while (idx < data.size())
            {
                const std::size_t chunk = std::min<std::size_t>(5552u, data.size() - idx);
                for (std::size_t i = 0; i < chunk; ++i)
                {
                    a += data[idx + i];
                    b += a;
                }
                a %= kModAdler;
                b %= kModAdler;
                idx += chunk;
            }
            return (b << 16) | a;
        }

        inline uint32 crc32(Span<const uint8> data) noexcept
        {
            static constexpr auto kTable = []() constexpr
            {
                Array<uint32, 256> t{};
                for (uint32 i = 0; i < 256u; ++i)
                {
                    uint32 c = i;
                    for (int k = 0; k < 8; ++k)
                        c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
                    t[i] = c;
                }
                return t;
            }
            ();

            uint32 crc = 0xFFFFFFFFu;
            for (uint8 byte : data)
                crc = kTable[(crc ^ byte) & 0xFFu] ^ (crc >> 8);
            return crc ^ 0xFFFFFFFFu;
        }

        class BitWriter
        {
        public:
            List<uint8> out;

            void writeBits(uint32 value, int count)
            {
                m_bitBuf |= (value << m_bitCount);
                m_bitCount += count;
                while (m_bitCount >= 8)
                {
                    out.push_back(static_cast<uint8>(m_bitBuf & 0xFFu));
                    m_bitBuf >>= 8;
                    m_bitCount -= 8;
                }
            }

            void writeHuffman(uint16 code, int len)
            {
                uint32 rev = 0;
                for (int i = 0; i < len; ++i)
                {
                    rev = (rev << 1) | ((code >> i) & 1u);
                }
                writeBits(rev, len);
            }

            void alignByte()
            {
                if (m_bitCount > 0)
                {
                    out.push_back(static_cast<uint8>(m_bitBuf & 0xFFu));
                    m_bitBuf = 0;
                    m_bitCount = 0;
                }
            }

            void writeU16LE(uint16 v)
            {
                alignByte();
                out.push_back(static_cast<uint8>(v & 0xFFu));
                out.push_back(static_cast<uint8>((v >> 8) & 0xFFu));
            }

            void writeU32LE(uint32 v)
            {
                out.push_back(static_cast<uint8>(v & 0xFFu));
                out.push_back(static_cast<uint8>((v >> 8) & 0xFFu));
                out.push_back(static_cast<uint8>((v >> 16) & 0xFFu));
                out.push_back(static_cast<uint8>((v >> 24) & 0xFFu));
            }

            void writeU32BE(uint32 v)
            {
                out.push_back(static_cast<uint8>((v >> 24) & 0xFFu));
                out.push_back(static_cast<uint8>((v >> 16) & 0xFFu));
                out.push_back(static_cast<uint8>((v >> 8) & 0xFFu));
                out.push_back(static_cast<uint8>(v & 0xFFu));
            }

        private:
            uint32 m_bitBuf = 0;
            int m_bitCount = 0;
        };

        class BitReader
        {
        public:
            explicit BitReader(Span<const uint8> data) noexcept : m_data(data) {}

            bool readBits(int count, uint32& value) noexcept
            {
                while (m_bitCount < count)
                {
                    if (m_bytePos >= m_data.size())
                        return false;
                    m_bitBuf |= (static_cast<uint32>(m_data[m_bytePos++]) << m_bitCount);
                    m_bitCount += 8;
                }
                value = m_bitBuf & ((1u << count) - 1u);
                m_bitBuf >>= count;
                m_bitCount -= count;
                return true;
            }

            void alignByte() noexcept
            {
                const int drop = m_bitCount & 7;
                m_bitBuf >>= drop;
                m_bitCount -= drop;
                while (m_bitCount >= 8 && m_bytePos > 0)
                {
                    --m_bytePos;
                    m_bitCount -= 8;
                }
                m_bitBuf = 0;
                m_bitCount = 0;
            }

            bool readBytes(std::size_t n, Span<const uint8>& slice) noexcept
            {
                alignByte();
                if (m_bytePos + n > m_data.size())
                    return false;
                slice = m_data.subspan(m_bytePos, n);
                m_bytePos += n;
                return true;
            }

            std::size_t bytePosition() const noexcept
            {
                return m_bytePos - static_cast<std::size_t>(m_bitCount / 8);
            }

        private:
            Span<const uint8> m_data;
            std::size_t m_bytePos = 0;
            uint32 m_bitBuf = 0;
            int m_bitCount = 0;
        };

        struct HuffmanTable
        {
            static constexpr int kMaxBits = 15;
            Array<int, kMaxBits + 1> count{};
            List<int> symbols;
            int maxLen = 0;

            bool build(Span<const uint8> lengths)
            {
                count.fill(0);
                maxLen = 0;
                int total = 0;
                for (uint8 len : lengths)
                {
                    if (len > kMaxBits)
                        return false;
                    if (len > 0)
                    {
                        ++count[len];
                        ++total;
                        if (len > maxLen)
                            maxLen = len;
                    }
                }
                if (total == 0)
                {
                    symbols.clear();
                    return true;
                }

                Array<int, kMaxBits + 1> offsets{};
                int code = 0;
                int left = 1;
                for (int len = 1; len <= kMaxBits; ++len)
                {
                    left = (left << 1) - count[len];
                    if (left < 0)
                        return false;
                    offsets[len] = code;
                    code += count[len];
                }

                symbols.assign(static_cast<std::size_t>(total), 0);
                for (std::size_t sym = 0; sym < lengths.size(); ++sym)
                {
                    const int len = lengths[sym];
                    if (len > 0)
                        symbols[static_cast<std::size_t>(offsets[len]++)] = static_cast<int>(sym);
                }
                return true;
            }

            bool decode(BitReader& reader, int& symbol) const noexcept
            {
                int code = 0;
                int first = 0;
                int index = 0;
                for (int len = 1; len <= maxLen; ++len)
                {
                    uint32 bit = 0;
                    if (!reader.readBits(1, bit))
                        return false;
                    code |= static_cast<int>(bit);
                    const int cnt = count[len];
                    if (code - cnt < first)
                    {
                        symbol = symbols[static_cast<std::size_t>(index + (code - first))];
                        return true;
                    }
                    index += cnt;
                    first = (first + cnt) << 1;
                    code <<= 1;
                }
                return false;
            }
        };

        inline constexpr Array<uint16, 29> kLenBase = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                                       31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        inline constexpr Array<uint8, 29> kLenExtra = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                       2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        inline constexpr Array<uint16, 30> kDistBase = {1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                                        33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                                        1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        inline constexpr Array<uint8, 30> kDistExtra = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                                        6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

        inline void writeFixedLiteral(BitWriter& bw, int sym)
        {
            if (sym <= 143)
                bw.writeHuffman(static_cast<uint16>(0x30 + sym), 8);
            else if (sym <= 255)
                bw.writeHuffman(static_cast<uint16>(0x190 + (sym - 144)), 9);
            else if (sym <= 279)
                bw.writeHuffman(static_cast<uint16>(sym - 256), 7);
            else
                bw.writeHuffman(static_cast<uint16>(0xC0 + (sym - 280)), 8);
        }

        inline void writeFixedMatch(BitWriter& bw, int length, int distance)
        {
            int lenIdx = 28;
            for (int i = 0; i < 28; ++i)
            {
                if (length < kLenBase[static_cast<std::size_t>(i + 1)])
                {
                    lenIdx = i;
                    break;
                }
            }
            writeFixedLiteral(bw, 257 + lenIdx);
            const int lExtra = kLenExtra[static_cast<std::size_t>(lenIdx)];
            if (lExtra > 0)
                bw.writeBits(static_cast<uint32>(length - kLenBase[static_cast<std::size_t>(lenIdx)]), lExtra);

            int distIdx = 29;
            for (int i = 0; i < 29; ++i)
            {
                if (distance < kDistBase[static_cast<std::size_t>(i + 1)])
                {
                    distIdx = i;
                    break;
                }
            }
            bw.writeHuffman(static_cast<uint16>(distIdx), 5);
            const int dExtra = kDistExtra[static_cast<std::size_t>(distIdx)];
            if (dExtra > 0)
                bw.writeBits(static_cast<uint32>(distance - kDistBase[static_cast<std::size_t>(distIdx)]), dExtra);
        }

        inline List<uint8> deflateRaw(Span<const uint8> input, int level)
        {
            BitWriter bw;
            if (level < 0)
                level = 6;
            level = std::clamp(level, 0, 9);

            if (level == 0 || input.empty())
            {
                std::size_t offset = 0;
                do
                {
                    const std::size_t chunk = std::min<std::size_t>(65535u, input.size() - offset);
                    const bool isFinal = (offset + chunk) >= input.size();
                    bw.writeBits(isFinal ? 1u : 0u, 1);
                    bw.writeBits(0u, 2);
                    bw.writeU16LE(static_cast<uint16>(chunk));
                    bw.writeU16LE(static_cast<uint16>(~chunk));
                    for (std::size_t i = 0; i < chunk; ++i)
                        bw.out.push_back(input[offset + i]);
                    offset += chunk;
                } while (offset < input.size());
                return bw.out;
            }

            bw.writeBits(1u, 1);
            bw.writeBits(1u, 2);

            constexpr std::size_t kWindowSize = 32768u;
            constexpr std::size_t kHashBits = 15u;
            constexpr std::size_t kHashSize = 1u << kHashBits;
            constexpr std::size_t kMaxMatch = 258u;
            const int maxChain = (level <= 2) ? 4 : (level <= 5 ? 16 : (level <= 7 ? 48 : 128));

            List<int> head(kHashSize, -1);
            List<int> prev(kWindowSize, -1);

            auto hash3 = [&](std::size_t pos) noexcept -> std::size_t
            {
                const uint32 v = (static_cast<uint32>(input[pos]) << 16) | (static_cast<uint32>(input[pos + 1]) << 8) |
                                 static_cast<uint32>(input[pos + 2]);
                return ((v * 2654435761u) >> (32u - kHashBits)) & (kHashSize - 1u);
            };

            std::size_t pos = 0;
            while (pos < input.size())
            {
                int bestLen = 0;
                int bestDist = 0;

                if (pos + 3 <= input.size())
                {
                    const std::size_t h = hash3(pos);
                    int candidate = head[h];
                    head[h] = static_cast<int>(pos);
                    prev[pos & (kWindowSize - 1u)] = candidate;

                    int chain = 0;
                    const std::size_t maxLen = std::min<std::size_t>(kMaxMatch, input.size() - pos);
                    while (candidate >= 0 && chain < maxChain)
                    {
                        const std::size_t dist = pos - static_cast<std::size_t>(candidate);
                        if (dist > kWindowSize)
                            break;

                        if (input[static_cast<std::size_t>(candidate) + static_cast<std::size_t>(bestLen)] ==
                            input[pos + static_cast<std::size_t>(bestLen)])
                        {
                            std::size_t len = 0;
                            while (len < maxLen && input[static_cast<std::size_t>(candidate) + len] == input[pos + len])
                                ++len;
                            if (static_cast<int>(len) > bestLen)
                            {
                                bestLen = static_cast<int>(len);
                                bestDist = static_cast<int>(dist);
                                if (len == maxLen)
                                    break;
                            }
                        }
                        candidate = prev[static_cast<std::size_t>(candidate) & (kWindowSize - 1u)];
                        ++chain;
                    }
                }

                if (bestLen >= 3)
                {
                    writeFixedMatch(bw, bestLen, bestDist);
                    const std::size_t endPos = pos + static_cast<std::size_t>(bestLen);
                    for (std::size_t k = pos + 1; k < endPos; ++k)
                    {
                        if (k + 3 <= input.size())
                        {
                            const std::size_t h = hash3(k);
                            prev[k & (kWindowSize - 1u)] = head[h];
                            head[h] = static_cast<int>(k);
                        }
                    }
                    pos = endPos;
                }
                else
                {
                    writeFixedLiteral(bw, input[pos]);
                    ++pos;
                }
            }

            writeFixedLiteral(bw, 256);
            bw.alignByte();
            return bw.out;
        }

        inline bool inflateRaw(
            Span<const uint8> input,
            List<uint8>& output,
            std::size_t* consumedBytes = nullptr,
            std::size_t maxOutputBytes = kDefaultMaxUncompressedSize
        )
        {
            output.clear();
            BitReader br(input);
            bool bfinal = false;

            while (!bfinal)
            {
                uint32 finalBit = 0;
                uint32 btype = 0;
                if (!br.readBits(1, finalBit) || !br.readBits(2, btype))
                    return false;
                bfinal = (finalBit != 0);

                if (btype == 0)
                {
                    Span<const uint8> hdr;
                    if (!br.readBytes(4, hdr))
                        return false;
                    const uint16 len = static_cast<uint16>(hdr[std::size_t{0}] | (hdr[std::size_t{1}] << 8));
                    const uint16 nlen = static_cast<uint16>(hdr[std::size_t{2}] | (hdr[std::size_t{3}] << 8));
                    if (static_cast<uint16>(~len) != nlen)
                        return false;
                    if (maxOutputBytes > 0 && output.size() + static_cast<std::size_t>(len) > maxOutputBytes)
                        return false;
                    Span<const uint8> rawBlock;
                    if (!br.readBytes(len, rawBlock))
                        return false;
                    output.insert(output.end(), rawBlock.begin(), rawBlock.end());
                }
                else if (btype == 1 || btype == 2)
                {
                    HuffmanTable litTable;
                    HuffmanTable distTable;

                    if (btype == 1)
                    {
                        Array<uint8, 288> litLens{};
                        for (int i = 0; i <= 143; ++i)
                            litLens[static_cast<std::size_t>(i)] = 8;
                        for (int i = 144; i <= 255; ++i)
                            litLens[static_cast<std::size_t>(i)] = 9;
                        for (int i = 256; i <= 279; ++i)
                            litLens[static_cast<std::size_t>(i)] = 7;
                        for (int i = 280; i <= 287; ++i)
                            litLens[static_cast<std::size_t>(i)] = 8;
                        Array<uint8, 32> distLens{};
                        distLens.fill(5);
                        if (!litTable.build(litLens) || !distTable.build(distLens))
                            return false;
                    }
                    else
                    {
                        uint32 hlit = 0, hdist = 0, hclen = 0;
                        if (!br.readBits(5, hlit) || !br.readBits(5, hdist) || !br.readBits(4, hclen))
                            return false;
                        const std::size_t numLit = hlit + 257u;
                        const std::size_t numDist = hdist + 1u;
                        const std::size_t numCode = hclen + 4u;

                        static constexpr Array<uint8, 19> kOrder = {
                            16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
                        Array<uint8, 19> codeLens{};
                        for (std::size_t i = 0; i < numCode; ++i)
                        {
                            uint32 v = 0;
                            if (!br.readBits(3, v))
                                return false;
                            codeLens[kOrder[i]] = static_cast<uint8>(v);
                        }

                        HuffmanTable codeTable;
                        if (!codeTable.build(codeLens))
                            return false;

                        List<uint8> allLens(numLit + numDist, 0);
                        std::size_t idx = 0;
                        while (idx < allLens.size())
                        {
                            int sym = 0;
                            if (!codeTable.decode(br, sym))
                                return false;
                            if (sym <= 15)
                            {
                                allLens[idx++] = static_cast<uint8>(sym);
                            }
                            else if (sym == 16)
                            {
                                if (idx == 0)
                                    return false;
                                uint32 rep = 0;
                                if (!br.readBits(2, rep))
                                    return false;
                                const std::size_t count = rep + 3u;
                                if (idx + count > allLens.size())
                                    return false;
                                const uint8 prevVal = allLens[idx - 1];
                                for (std::size_t c = 0; c < count; ++c)
                                    allLens[idx++] = prevVal;
                            }
                            else if (sym == 17 || sym == 18)
                            {
                                uint32 rep = 0;
                                const int bits = (sym == 17) ? 3 : 7;
                                const std::size_t base = (sym == 17) ? 3u : 11u;
                                if (!br.readBits(bits, rep))
                                    return false;
                                const std::size_t count = rep + base;
                                if (idx + count > allLens.size())
                                    return false;
                                for (std::size_t c = 0; c < count; ++c)
                                    allLens[idx++] = 0;
                            }
                            else
                            {
                                return false;
                            }
                        }

                        Span<const uint8> allSpan(allLens);
                        if (!litTable.build(allSpan.subspan(0, numLit)))
                            return false;
                        if (!distTable.build(allSpan.subspan(numLit, numDist)))
                            return false;
                    }

                    while (true)
                    {
                        int sym = 0;
                        if (!litTable.decode(br, sym))
                            return false;
                        if (sym < 256)
                        {
                            if (maxOutputBytes > 0 && output.size() + 1 > maxOutputBytes)
                                return false;
                            output.push_back(static_cast<uint8>(sym));
                        }
                        else if (sym == 256)
                        {
                            break;
                        }
                        else if (sym <= 285)
                        {
                            const std::size_t lenIdx = static_cast<std::size_t>(sym - 257);
                            uint32 extra = 0;
                            const int lExtra = kLenExtra[lenIdx];
                            if (lExtra > 0 && !br.readBits(lExtra, extra))
                                return false;
                            const std::size_t matchLen = kLenBase[lenIdx] + extra;

                            int distSym = 0;
                            if (!distTable.decode(br, distSym) || distSym < 0 || distSym >= 30)
                                return false;
                            const std::size_t distIdx = static_cast<std::size_t>(distSym);
                            uint32 dExtraVal = 0;
                            const int dExtra = kDistExtra[distIdx];
                            if (dExtra > 0 && !br.readBits(dExtra, dExtraVal))
                                return false;
                            const std::size_t distance = kDistBase[distIdx] + dExtraVal;

                            if (distance == 0 || distance > output.size())
                                return false;
                            if (maxOutputBytes > 0 && output.size() + matchLen > maxOutputBytes)
                                return false;

                            const std::size_t srcStart = output.size() - distance;
                            for (std::size_t k = 0; k < matchLen; ++k)
                                output.push_back(output[srcStart + k]);
                        }
                        else
                        {
                            return false;
                        }
                    }
                }
                else
                {
                    return false;
                }
            }

            if (consumedBytes)
                *consumedBytes = br.bytePosition();
            return true;
        }

        inline bool isValidZlibHeader(Span<const uint8> s) noexcept
        {
            if (s.size() < 6)
                return false;
            const uint8 cmf = s[0];
            const uint8 flg = s[1];
            if ((cmf & 0x0Fu) != 8u)
                return false;
            if (((cmf >> 4) & 0x0Fu) > 7u)
                return false;
            return (((static_cast<unsigned int>(cmf) << 8) | flg) % 31u) == 0u;
        }

#ifdef KITE_ENABLE_ZLIB
        inline ByteArray zlibCompressImpl(ByteArrayView data, CompressionFormat format, int level)
        {
            const int zLevel = (level < 0) ? Z_DEFAULT_COMPRESSION : std::clamp(level, 0, 9);
            int windowBits = MAX_WBITS;
            if (format == CompressionFormat::Deflate)
                windowBits = -MAX_WBITS;
            else if (format == CompressionFormat::Gzip)
                windowBits = MAX_WBITS + 16;

            z_stream strm{};
            if (deflateInit2(&strm, zLevel, Z_DEFLATED, windowBits, 8, Z_DEFAULT_STRATEGY) != Z_OK)
                return {};

            const sizetype prefixLen = (format == CompressionFormat::Qt) ? 4u : 0u;
            ByteArray out;
            out.resizeUninitialized(prefixLen + deflateBound(&strm, static_cast<uLong>(data.size())));
            if (prefixLen == 4u)
            {
                const auto sz = static_cast<uint32>(data.size());
                out[0] = static_cast<uint8>((sz >> 24) & 0xFFu);
                out[1] = static_cast<uint8>((sz >> 16) & 0xFFu);
                out[2] = static_cast<uint8>((sz >> 8) & 0xFFu);
                out[3] = static_cast<uint8>(sz & 0xFFu);
            }

            strm.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(data.data()));
            strm.avail_in = static_cast<uInt>(data.size());
            strm.next_out = out.data() + prefixLen;
            strm.avail_out = static_cast<uInt>(out.size() - prefixLen);

            const int rc = deflate(&strm, Z_FINISH);
            const std::size_t totalSize = prefixLen + static_cast<std::size_t>(strm.total_out);
            deflateEnd(&strm);
            if (rc != Z_STREAM_END)
                return {};

            out.resizeUninitialized(totalSize);
            return out;
        }

        inline bool zlibInflateWindow(
            Span<const uint8> src,
            int windowBits,
            List<uint8>& out,
            std::size_t maxOutputBytes = kDefaultMaxUncompressedSize
        )
        {
            z_stream strm{};
            if (inflateInit2(&strm, windowBits) != Z_OK)
                return false;

            strm.next_in = const_cast<Bytef*>(src.data());
            strm.avail_in = static_cast<uInt>(src.size());

            Array<uint8, 32768> chunk{};
            int rc = Z_OK;
            while (rc == Z_OK)
            {
                strm.next_out = chunk.data();
                strm.avail_out = static_cast<uInt>(chunk.size());
                rc = inflate(&strm, Z_NO_FLUSH);
                if (rc != Z_OK && rc != Z_STREAM_END)
                {
                    inflateEnd(&strm);
                    out.clear();
                    return false;
                }
                const std::size_t produced = chunk.size() - static_cast<std::size_t>(strm.avail_out);
                if (maxOutputBytes > 0 && out.size() + produced > maxOutputBytes)
                {
                    inflateEnd(&strm);
                    out.clear();
                    return false;
                }
                out.insert(out.end(), chunk.data(), chunk.data() + produced);
            }
            const bool noTrailing = (strm.avail_in == 0);
            inflateEnd(&strm);
            return rc == Z_STREAM_END && noTrailing;
        }
#endif

        inline ByteArray compressImpl(ByteArrayView data, CompressionFormat format, int level)
        {
            if (format == CompressionFormat::Auto)
                format = CompressionFormat::Zlib;

#ifdef KITE_ENABLE_ZLIB
            return zlibCompressImpl(data, format, level);
#else
            Span<const uint8> raw(data.bytesData(), data.size());

            List<uint8> deflated = deflateRaw(raw, level);

            if (format == CompressionFormat::Deflate)
            {
                return ByteArray(deflated.data(), deflated.size());
            }

            BitWriter bw;
            if (format == CompressionFormat::Gzip)
            {
                bw.out.reserve(deflated.size() + 18);
                bw.out.push_back(0x1Fu);
                bw.out.push_back(0x8Bu);
                bw.out.push_back(0x08u);
                bw.out.push_back(0x00u);
                bw.writeU32LE(0u);
                bw.out.push_back(0x00u);
                bw.out.push_back(0xFFu);
                bw.out.insert(bw.out.end(), deflated.begin(), deflated.end());
                bw.writeU32LE(crc32(raw));
                bw.writeU32LE(static_cast<uint32>(raw.size()));
            }
            else
            {
                if (format == CompressionFormat::Qt)
                    bw.writeU32BE(static_cast<uint32>(raw.size()));

                const uint8 cmf = 0x78u;
                const uint8 flevel = (level == 0) ? 0u : (level <= 2 ? 1u : (level <= 6 ? 2u : 3u));
                uint8 flg = static_cast<uint8>(flevel << 6);
                const unsigned int rem = ((static_cast<unsigned int>(cmf) << 8) | flg) % 31u;
                if (rem != 0u)
                    flg = static_cast<uint8>(flg + (31u - rem));

                bw.out.push_back(cmf);
                bw.out.push_back(flg);
                bw.out.insert(bw.out.end(), deflated.begin(), deflated.end());
                bw.writeU32BE(adler32(raw));
            }

            return ByteArray(bw.out.data(), bw.out.size());
#endif
        }

        inline bool uncompressZlibSpan(
            Span<const uint8> s, List<uint8>& out, std::size_t maxOutputBytes = kDefaultMaxUncompressedSize
        )
        {
            if (!isValidZlibHeader(s))
                return false;
            std::size_t offset = 2;
            if ((s[1] & 0x20u) != 0u)
            {
                if (s.size() < 10)
                    return false;
                offset += 4;
            }
            std::size_t consumed = 0;
            if (!inflateRaw(s.subspan(offset, s.size() - offset - 4), out, &consumed, maxOutputBytes))
                return false;
            const std::size_t trailerPos = offset + consumed;
            if (trailerPos + 4 != s.size())
                return false;
            const uint32 expectedAdler = (static_cast<uint32>(s[trailerPos]) << 24) |
                                         (static_cast<uint32>(s[trailerPos + 1]) << 16) |
                                         (static_cast<uint32>(s[trailerPos + 2]) << 8) |
                                         static_cast<uint32>(s[trailerPos + 3]);
            return adler32(out) == expectedAdler;
        }

        inline bool uncompressGzipSpan(
            Span<const uint8> s, List<uint8>& out, std::size_t maxOutputBytes = kDefaultMaxUncompressedSize
        )
        {
            if (s.size() < 18 || s[0] != 0x1Fu || s[1] != 0x8Bu || s[2] != 0x08u)
                return false;
            const uint8 flg = s[3];
            std::size_t pos = 10;
            if ((flg & 0x04u) != 0u)
            {
                if (pos + 2 > s.size())
                    return false;
                const uint16 xlen = static_cast<uint16>(s[pos] | (s[pos + 1] << 8));
                pos += 2 + xlen;
            }
            if ((flg & 0x08u) != 0u)
            {
                while (pos < s.size() && s[pos] != 0u)
                    ++pos;
                ++pos;
            }
            if ((flg & 0x10u) != 0u)
            {
                while (pos < s.size() && s[pos] != 0u)
                    ++pos;
                ++pos;
            }
            if ((flg & 0x02u) != 0u)
                pos += 2;
            if (pos + 8 > s.size())
                return false;

            std::size_t consumed = 0;
            if (!inflateRaw(s.subspan(pos, s.size() - pos - 8), out, &consumed, maxOutputBytes))
                return false;
            const std::size_t trailerPos = pos + consumed;
            if (trailerPos + 8 != s.size())
                return false;

            const uint32 expectedCrc = static_cast<uint32>(s[trailerPos]) |
                                       (static_cast<uint32>(s[trailerPos + 1]) << 8) |
                                       (static_cast<uint32>(s[trailerPos + 2]) << 16) |
                                       (static_cast<uint32>(s[trailerPos + 3]) << 24);
            const uint32 expectedSize = static_cast<uint32>(s[trailerPos + 4]) |
                                        (static_cast<uint32>(s[trailerPos + 5]) << 8) |
                                        (static_cast<uint32>(s[trailerPos + 6]) << 16) |
                                        (static_cast<uint32>(s[trailerPos + 7]) << 24);

            return crc32(out) == expectedCrc && static_cast<uint32>(out.size()) == expectedSize;
        }

        inline ByteArray uncompressImpl(
            ByteArrayView data, CompressionFormat format, sizetype maxOutputBytes = kDefaultMaxUncompressedSize
        )
        {
            if (data.isEmpty())
                return {};

            Span<const uint8> s(data.bytesData(), data.size());

            List<uint8> out;
            bool ok = false;

            auto effectiveCap = [&](uint32 declaredSize) noexcept -> std::size_t
            {
                if (maxOutputBytes > 0 && static_cast<std::size_t>(declaredSize) > maxOutputBytes)
                    return 0;
                return static_cast<std::size_t>(declaredSize);
            };

            auto readQtSize = [](Span<const uint8> buf) noexcept -> uint32
            {
                return (static_cast<uint32>(buf[0]) << 24) | (static_cast<uint32>(buf[1]) << 16) |
                       (static_cast<uint32>(buf[2]) << 8) | static_cast<uint32>(buf[3]);
            };

#ifdef KITE_ENABLE_ZLIB
            if (format == CompressionFormat::Gzip)
                ok = zlibInflateWindow(s, MAX_WBITS + 16, out, maxOutputBytes);
            else if (format == CompressionFormat::Zlib)
                ok = zlibInflateWindow(s, MAX_WBITS, out, maxOutputBytes);
            else if (format == CompressionFormat::Qt && s.size() >= 10)
            {
                const uint32 expectedSize = readQtSize(s);
                const std::size_t cap = effectiveCap(expectedSize);
                ok = (expectedSize == 0 || cap > 0) && zlibInflateWindow(s.subspan(4), MAX_WBITS, out, cap) &&
                     static_cast<uint32>(out.size()) == expectedSize;
            }
            else if (format == CompressionFormat::Deflate)
                ok = zlibInflateWindow(s, -MAX_WBITS, out, maxOutputBytes);
            else if (format == CompressionFormat::Auto)
            {
                if (s.size() >= 18 && s[0] == 0x1Fu && s[1] == 0x8Bu && s[2] == 0x08u)
                    ok = zlibInflateWindow(s, MAX_WBITS + 16, out, maxOutputBytes);
                else if (isValidZlibHeader(s))
                    ok = zlibInflateWindow(s, MAX_WBITS, out, maxOutputBytes);
                else if (s.size() >= 10 && isValidZlibHeader(s.subspan(4)))
                {
                    const uint32 expectedSize = readQtSize(s);
                    const std::size_t cap = effectiveCap(expectedSize);
                    ok = (expectedSize == 0 || cap > 0) && zlibInflateWindow(s.subspan(4), MAX_WBITS, out, cap) &&
                         static_cast<uint32>(out.size()) == expectedSize;
                }
            }
#else
            if (format == CompressionFormat::Gzip)
                ok = uncompressGzipSpan(s, out, maxOutputBytes);
            else if (format == CompressionFormat::Zlib)
                ok = uncompressZlibSpan(s, out, maxOutputBytes);
            else if (format == CompressionFormat::Qt && s.size() >= 10)
            {
                const uint32 expectedSize = readQtSize(s);
                const std::size_t cap = effectiveCap(expectedSize);
                ok = (expectedSize == 0 || cap > 0) && uncompressZlibSpan(s.subspan(4), out, cap) &&
                     static_cast<uint32>(out.size()) == expectedSize;
            }
            else if (format == CompressionFormat::Deflate)
            {
                std::size_t consumed = 0;
                ok = inflateRaw(s, out, &consumed, maxOutputBytes) && consumed == s.size();
            }
            else if (format == CompressionFormat::Auto)
            {
                if (s.size() >= 18 && s[0] == 0x1Fu && s[1] == 0x8Bu && s[2] == 0x08u)
                    ok = uncompressGzipSpan(s, out, maxOutputBytes);
                else if (isValidZlibHeader(s))
                    ok = uncompressZlibSpan(s, out, maxOutputBytes);
                else if (s.size() >= 10 && isValidZlibHeader(s.subspan(4)))
                {
                    const uint32 expectedSize = readQtSize(s);
                    const std::size_t cap = effectiveCap(expectedSize);
                    ok = (expectedSize == 0 || cap > 0) && uncompressZlibSpan(s.subspan(4), out, cap) &&
                         static_cast<uint32>(out.size()) == expectedSize;
                }
            }
#endif

            if (!ok)
                return {};

            return ByteArray(out.data(), out.size());
        }
    } // namespace CompressionDetail

    /// @brief Compresses raw bytes using Zlib, Gzip, or raw Deflate without external dependencies.
    ///
    /// @code
    /// ByteArray gz = Kite::compress(ByteArrayView("hello world"), CompressionFormat::Gzip);
    /// ByteArray raw = Kite::uncompress(gz);
    /// @endcode
    inline ByteArray compress(ByteArrayView data, CompressionFormat format = CompressionFormat::Zlib, int level = -1)
    {
        return CompressionDetail::compressImpl(data, format, level);
    }

    inline ByteArray uncompress(
        ByteArrayView data,
        CompressionFormat format = CompressionFormat::Auto,
        sizetype maxUncompressedSize = CompressionDetail::kDefaultMaxUncompressedSize
    )
    {
        return CompressionDetail::uncompressImpl(data, format, maxUncompressedSize);
    }

    inline ByteArray ByteArray::compressed(CompressionFormat format, int level) const
    {
        return CompressionDetail::compressImpl(*this, format, level);
    }

    inline ByteArray ByteArray::uncompressed(CompressionFormat format, sizetype maxUncompressedSize) const
    {
        return CompressionDetail::uncompressImpl(*this, format, maxUncompressedSize);
    }
} // namespace Kite
