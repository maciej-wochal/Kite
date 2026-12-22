// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Compression.h"

#ifdef KITE_ENABLE_ZLIB
#    include <zlib.h>

namespace Kite
{
    namespace CompressionDetail
    {
        KITE_INLINE ByteArray zlibCompressImpl(ByteArrayView data, CompressionFormat format, int level)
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

        KITE_INLINE bool zlibInflateWindow(
            Span<const uint8> src,
            int windowBits,
            List<uint8>& out,
            std::size_t maxOutputBytes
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
    } // namespace CompressionDetail
} // namespace Kite
#endif
