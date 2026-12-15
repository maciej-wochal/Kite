// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "SharedMemory.h"
#include "String.h"

#include <opencv2/core/mat.hpp>

#include <cstddef>
#include <cstring>
#include <type_traits>
#include <utility>

namespace Kite
{
    /// @brief Writes a `cv::Mat` frame into a named channel of a `SharedMemory` segment.
    ///
    /// Non-continuous matrices (such as ROI sub-views) are automatically cloned into a
    /// contiguous layout before copying pixels into shared memory.
    inline bool writeMat(SharedMemory& shm, const cv::Mat& mat, StringView channel = {})
    {
        if (mat.empty())
            return shm.writeMatrixFrame(nullptr, 0, 0, 0, 0, channel);

        if (mat.isContinuous())
        {
            return shm.writeMatrixFrame(
                mat.data, mat.total() * mat.elemSize(), mat.rows, mat.cols, mat.type(), channel
            );
        }

        cv::Mat contiguous = mat.clone();
        return shm.writeMatrixFrame(
            contiguous.data,
            contiguous.total() * contiguous.elemSize(),
            contiguous.rows,
            contiguous.cols,
            contiguous.type(),
            channel
        );
    }

    /// @brief Reads a `cv::Mat` frame from a named channel of a `SharedMemory` segment.
    inline bool readMat(
        SharedMemory& shm,
        cv::Mat& outMat,
        const String& channel = {},
        int timeoutMs = 0,
        int64 maxAgeMs = 0,
        bool skipUnmodified = true
    )
    {
        return shm.readMatrixFrame(
            [&](int32 rows, int32 cols, int32 cvType, const std::byte* payloadPtr, std::size_t payloadBytes) -> bool
            {
                if (rows <= 0 || cols <= 0 || payloadBytes == 0)
                {
                    outMat.release();
                    return true;
                }
                cv::Mat candidate(rows, cols, cvType);
                const std::size_t expectedBytes = candidate.total() * candidate.elemSize();
                if (expectedBytes > payloadBytes || !payloadPtr)
                    return false;
                std::memcpy(candidate.data, payloadPtr, expectedBytes);
                outMat = std::move(candidate);
                return true;
            },
            channel,
            timeoutMs,
            maxAgeMs,
            skipUnmodified
        );
    }

    namespace OpenCVDetail
    {
        struct MatReadOptions
        {
            int timeoutMs = 0;
            int64 maxAgeMs = 0;
            bool skipUnmodified = true;
        };

        constexpr void applyMatReadOption(MatReadOptions& out, Timeout t) noexcept
        {
            out.timeoutMs = t.milliseconds;
        }

        constexpr void applyMatReadOption(MatReadOptions& out, MaxAge a) noexcept
        {
            out.maxAgeMs = a.milliseconds;
        }

        constexpr void applyMatReadOption(MatReadOptions& out, SkipUnmodified s) noexcept
        {
            out.skipUnmodified = s.enabled;
        }
    } // namespace OpenCVDetail

    /// @brief Declarative overload of `readMat` accepting `Timeout`, `MaxAge`, and `SkipUnmodified` tags.
    template <typename... Opts>
    requires(sizeof...(Opts) > 0 && (SharedDetail::isReadOptionV<std::remove_cvref_t<Opts>> && ...))
    inline bool readMat(SharedMemory& shm, cv::Mat& outMat, const String& channel, Opts&&... opts)
    {
        OpenCVDetail::MatReadOptions parsed;
        (OpenCVDetail::applyMatReadOption(parsed, std::forward<Opts>(opts)), ...);
        return readMat(shm, outMat, channel, parsed.timeoutMs, parsed.maxAgeMs, parsed.skipUnmodified);
    }

    /// @brief Reads the next updated `cv::Mat` frame from any channel in `SharedMemory`.
    inline bool readAnyMat(
        SharedMemory& shm,
        cv::Mat& outMat,
        String& outChannel,
        int timeoutMs = 0,
        int64 maxAgeMs = 0,
        bool skipUnmodified = true
    )
    {
        return shm.readAnyMatrixFrame(
            [&](int32 rows, int32 cols, int32 cvType, const std::byte* payloadPtr, std::size_t payloadBytes) -> bool
            {
                if (rows <= 0 || cols <= 0 || payloadBytes == 0)
                {
                    outMat.release();
                    return true;
                }
                cv::Mat candidate(rows, cols, cvType);
                const std::size_t expectedBytes = candidate.total() * candidate.elemSize();
                if (expectedBytes > payloadBytes || !payloadPtr)
                    return false;
                std::memcpy(candidate.data, payloadPtr, expectedBytes);
                outMat = std::move(candidate);
                return true;
            },
            outChannel,
            timeoutMs,
            maxAgeMs,
            skipUnmodified
        );
    }

    /// @brief Returns a zero-copy 1D `Span<T>` over a contiguous `cv::Mat` buffer (empty if non-continuous).
    template <typename T = uint8>
    inline Span<T> toSpan(cv::Mat& mat) noexcept
    {
        if (mat.empty() || !mat.isContinuous())
            return {};
        const std::size_t totalBytes = mat.total() * mat.elemSize();
        return Span<T>(reinterpret_cast<T*>(mat.data), static_cast<sizetype>(totalBytes / sizeof(T)));
    }

    /// @brief Returns a zero-copy read-only 1D `Span<const T>` over a contiguous `cv::Mat` buffer.
    template <typename T = uint8>
    inline Span<const T> toSpan(const cv::Mat& mat) noexcept
    {
        if (mat.empty() || !mat.isContinuous())
            return {};
        const std::size_t totalBytes = mat.total() * mat.elemSize();
        return Span<const T>(reinterpret_cast<const T*>(mat.data), static_cast<sizetype>(totalBytes / sizeof(T)));
    }

    /// @brief Returns a zero-copy 2D strided `Span2D<T>` over `cv::Mat` (supports non-continuous ROI views).
    template <typename T = uint8>
    inline Span2D<T> toSpan2D(cv::Mat& mat) noexcept
    {
        if (mat.empty())
            return {};
        const sizetype rowElements = static_cast<sizetype>((static_cast<std::size_t>(mat.cols) * mat.elemSize()) / sizeof(T));
        return Span2D<T>(
            reinterpret_cast<T*>(mat.data),
            rowElements,
            static_cast<sizetype>(mat.rows),
            static_cast<sizetype>(mat.step)
        );
    }

    /// @brief Returns a zero-copy read-only 2D strided `Span2D<const T>` over `cv::Mat`.
    template <typename T = uint8>
    inline Span2D<const T> toSpan2D(const cv::Mat& mat) noexcept
    {
        if (mat.empty())
            return {};
        const sizetype rowElements = static_cast<sizetype>((static_cast<std::size_t>(mat.cols) * mat.elemSize()) / sizeof(T));
        return Span2D<const T>(
            reinterpret_cast<const T*>(mat.data),
            rowElements,
            static_cast<sizetype>(mat.rows),
            static_cast<sizetype>(mat.step)
        );
    }

    /// @brief Declarative overload of `readAnyMat` accepting `Timeout`, `MaxAge`, and `SkipUnmodified` tags.
    template <typename... Opts>
    requires(sizeof...(Opts) > 0 && (SharedDetail::isReadOptionV<std::remove_cvref_t<Opts>> && ...))
    inline bool readAnyMat(SharedMemory& shm, cv::Mat& outMat, String& outChannel, Opts&&... opts)
    {
        OpenCVDetail::MatReadOptions parsed;
        (OpenCVDetail::applyMatReadOption(parsed, std::forward<Opts>(opts)), ...);
        return readAnyMat(shm, outMat, outChannel, parsed.timeoutMs, parsed.maxAgeMs, parsed.skipUnmodified);
    }

    /// @brief Returns a zero-copy `ByteArrayView` over a contiguous `cv::Mat` buffer (empty if non-continuous).
    inline ByteArrayView toByteArrayView(const cv::Mat& mat) noexcept
    {
        if (mat.empty() || !mat.isContinuous())
            return {};
        return ByteArrayView(mat.data, static_cast<sizetype>(mat.total() * mat.elemSize()));
    }

    /// @brief Copies pixel data from a `cv::Mat` (contiguous or ROI) into a contiguous `ByteArray`.
    inline ByteArray toByteArray(const cv::Mat& mat)
    {
        if (mat.empty() || !mat.data)
            return {};
        if (mat.isContinuous())
            return ByteArray(mat.data, static_cast<sizetype>(mat.total() * mat.elemSize()));

        cv::Mat contiguous = mat.clone();
        return ByteArray(contiguous.data, static_cast<sizetype>(contiguous.total() * contiguous.elemSize()));
    }

    /// @brief Wraps an existing `ByteArray` buffer into a zero-copy `cv::Mat` header without allocating pixels.
    inline cv::Mat matFromBuffer(ByteArray& buffer, int rows, int cols, int cvType)
    {
        if (rows <= 0 || cols <= 0)
            return {};
        cv::Mat header(rows, cols, cvType, buffer.dataPtr());
        const std::size_t needed = header.total() * header.elemSize();
        if (static_cast<std::size_t>(buffer.size()) < needed)
            return {};
        return header;
    }

    /// @brief Wraps a 2D strided `Span2D<T>` into a zero-copy `cv::Mat` header preserving row stride.
    template <typename T>
    inline cv::Mat matFromSpan2D(Span2D<T> view, int rows, int cols, int cvType)
    {
        if (view.empty() || rows <= 0 || cols <= 0)
            return {};
        return cv::Mat(
            rows,
            cols,
            cvType,
            const_cast<std::remove_const_t<T>*>(view.data()),
            static_cast<std::size_t>(view.strideBytes())
        );
    }
} // namespace Kite

#ifndef KITE_NO_GLOBAL_USING
using Kite::matFromBuffer;
using Kite::matFromSpan2D;
using Kite::readAnyMat;
using Kite::readMat;
using Kite::toByteArray;
using Kite::toByteArrayView;
using Kite::toSpan;
using Kite::toSpan2D;
using Kite::writeMat;
#endif
