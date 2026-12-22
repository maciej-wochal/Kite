// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "DateTime.h"
#include "String.h"
#include "SystemSemaphore.h"
#include "Timer.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <type_traits>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef ERROR
#undef ERROR
#endif
#ifdef DELETE
#undef DELETE
#endif
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace Kite
{
    struct MaxAge
    {
        int64 milliseconds = 0;

        constexpr explicit MaxAge(int64 ms) noexcept : milliseconds(ms) {}

        template <typename Rep, typename Period>
        constexpr explicit MaxAge(std::chrono::duration<Rep, Period> d) noexcept
            : milliseconds(std::chrono::duration_cast<std::chrono::milliseconds>(d).count())
        {
        }
    };

    struct SkipUnmodified
    {
        bool enabled = true;

        constexpr explicit SkipUnmodified(bool skip) noexcept : enabled(skip) {}
    };

    struct SharedReadOptions
    {
        int timeoutMs = 0;
        int64 maxAgeMs = 0;
        bool skipUnmodified = true;
    };

    namespace SharedDetail
    {
        template <typename T>
        inline constexpr bool isReadOptionV = std::is_same_v<T, Timeout> || std::is_same_v<T, MaxAge> ||
                                              std::is_same_v<T, SkipUnmodified>;
    }

    /// @brief Cross-process shared memory segment supporting raw views and named typed channels.
    ///
    /// @code
    /// SharedMemory shm("telemetry_bus");
    /// if (shm.create(1024 * 1024))
    ///     shm.write(ByteArray("READY"), "Status");
    /// @endcode
    class SharedMemory
    {
    public:
        enum AccessMode
        {
            ReadOnly = 0,
            ReadWrite
        };

        enum SharedMemoryError
        {
            NoError = 0,
            PermissionDenied,
            InvalidSize,
            KeyError,
            AlreadyExists,
            NotFound,
            LockError,
            OutOfResources,
            UnknownError
        };

        static constexpr sizetype kMaxChannels = 64;
        static constexpr sizetype kMaxChannelNameBytes = 63;

        SharedMemory() = default;

        explicit SharedMemory(String key)
        {
            setKey(std::move(key));
        }

        SharedMemory(const SharedMemory&) = delete;
        SharedMemory& operator=(const SharedMemory&) = delete;

        ~SharedMemory()
        {
            detach();
        }

        void setKey(String key)
        {
            if (isAttached())
                detach();
            m_key = std::move(key);
            m_nativeKey = makeNativeKey(m_key);
            m_readCursors.clear();
            m_err = NoError;
            m_errStr.clear();
        }

        String key() const
        {
            return m_key;
        }

        String nativeKey() const
        {
            return m_nativeKey;
        }

        bool isAttached() const noexcept
        {
            return m_basePtr != nullptr;
        }

        sizetype size() const noexcept
        {
            return m_payloadCapacity;
        }

        SharedMemoryError error() const noexcept
        {
            return m_err;
        }

        String errorString() const
        {
            return m_errStr;
        }

        bool create(sizetype payloadCapacityBytes, AccessMode mode = ReadWrite);

        template <typename T> bool create(AccessMode mode = ReadWrite)
        {
            static_assert(std::is_trivially_copyable_v<T>, "T must be trivially copyable");
            return create(sizeof(T), mode);
        }

        bool attach(AccessMode mode = ReadWrite);

        bool createOrAttach(sizetype payloadCapacityBytes, AccessMode mode = ReadWrite)
        {
            if (create(payloadCapacityBytes, mode))
                return true;
            return (m_err == AlreadyExists) ? attach(mode) : false;
        }

        template <typename T> bool createOrAttach(AccessMode mode = ReadWrite)
        {
            static_assert(std::is_trivially_copyable_v<T>, "T must be trivially copyable");
            return createOrAttach(sizeof(T), mode);
        }

        bool detach() noexcept;
        static bool remove(StringView key);

        void* data() noexcept
        {
            if (!m_basePtr || m_accessMode == ReadOnly)
                return nullptr;
            return static_cast<std::byte*>(m_basePtr) + sizeof(SegmentHeader);
        }

        const void* data() const noexcept
        {
            return constData();
        }

        const void* constData() const noexcept
        {
            if (!m_basePtr)
                return nullptr;
            return static_cast<const std::byte*>(m_basePtr) + sizeof(SegmentHeader);
        }

        Span<std::byte> bytes() noexcept
        {
            void* ptr = data();
            return ptr ? Span<std::byte>(static_cast<std::byte*>(ptr), m_payloadCapacity) : Span<std::byte>{};
        }

        Span<const std::byte> constBytes() const noexcept
        {
            const void* ptr = constData();
            return ptr ? Span<const std::byte>(static_cast<const std::byte*>(ptr), m_payloadCapacity)
                       : Span<const std::byte>{};
        }

        template <typename T> T* as() noexcept
        {
            static_assert(std::is_trivially_copyable_v<T>, "T must be trivially copyable");
            return (data() && m_payloadCapacity >= sizeof(T)) ? static_cast<T*>(data()) : nullptr;
        }

        template <typename T> const T* as() const noexcept
        {
            static_assert(std::is_trivially_copyable_v<T>, "T must be trivially copyable");
            return (constData() && m_payloadCapacity >= sizeof(T)) ? static_cast<const T*>(constData()) : nullptr;
        }

        template <typename Fn> bool withLock(Fn&& fn, int timeoutMs = 2000)
        {
            if (!isAttached())
                return false;
            auto guard = m_mutexSem.lock(timeoutMs);
            if (!guard)
            {
                setError(LockError, m_mutexSem.errorString());
                return false;
            }
            if constexpr (std::is_invocable_v<Fn, Span<std::byte>>)
                std::forward<Fn>(fn)(bytes());
            else
                std::forward<Fn>(fn)(constBytes());
            return true;
        }

        bool writeRaw(
            const void* payload,
            sizetype payloadSize,
            StringView channel = {},
            uint32 kind = KindRawBytes,
            int32 meta0 = 0,
            int32 meta1 = 0,
            int32 meta2 = 0
        );

        bool write(ByteArrayView bytesData, StringView channel = {})
        {
            return writeRaw(bytesData.data(), bytesData.size(), channel, KindRawBytes);
        }

        bool write(Span<const std::byte> spanData, StringView channel = {})
        {
            return writeRaw(spanData.data(), spanData.size(), channel, KindRawBytes);
        }

        template <typename T>
        requires(
            std::is_trivially_copyable_v<std::remove_cvref_t<T>> && !std::is_same_v<std::remove_cvref_t<T>, ByteArray> &&
            !std::is_same_v<std::remove_cvref_t<T>, ByteArrayView>
        ) bool write(const T& value, StringView channel = {})
        {
            return writeRaw(&value, sizeof(T), channel, KindPodStruct, static_cast<int32>(sizeof(T)));
        }

        bool writeMatrixFrame(
            const void* data,
            std::size_t byteSize,
            int32 rows,
            int32 cols,
            int32 formatCode,
            StringView channel = {}
        )
        {
            return writeRaw(data, byteSize, channel, KindCvMat, rows, cols, formatCode);
        }

        bool read(
            ByteArray& outBytes,
            const String& channel = {},
            int timeoutMs = 0,
            int64 maxAgeMs = 0,
            bool skipUnmodified = true
        )
        {
            return readImpl(
                channel,
                SharedReadOptions{timeoutMs, maxAgeMs, skipUnmodified},
                [&](const ChannelSlot& slot, const std::byte* payloadPtr) -> bool
                {
                    if (slot.dataSize > 0 && payloadPtr)
                    {
                        const auto sz = static_cast<sizetype>(slot.dataSize);
                        outBytes.resizeUninitialized(sz);
                        std::memcpy(outBytes.data(), payloadPtr, sz);
                    }
                    else
                    {
                        outBytes.clear();
                    }
                    return true;
                }
            );
        }

        template <typename T>
        requires(std::is_trivially_copyable_v<T> && !std::is_same_v<T, ByteArray>)
        bool read(T& outValue, StringView channel = {}, int timeoutMs = 0, int64 maxAgeMs = 0, bool skipUnmodified = true)
        {
            return readImpl(
                channel,
                SharedReadOptions{timeoutMs, maxAgeMs, skipUnmodified},
                [&](const ChannelSlot& slot, const std::byte* payloadPtr) -> bool
                {
                    if (slot.dataSize < sizeof(T) || !payloadPtr)
                        return false;
                    std::memcpy(&outValue, payloadPtr, sizeof(T));
                    return true;
                }
            );
        }

        template <typename Fn>
        bool readMatrixFrame(
            Fn&& consumer,
            const String& channel = {},
            int timeoutMs = 0,
            int64 maxAgeMs = 0,
            bool skipUnmodified = true
        )
        {
            return readImpl(
                channel,
                SharedReadOptions{timeoutMs, maxAgeMs, skipUnmodified},
                [&](const ChannelSlot& slot, const std::byte* payloadPtr) -> bool
                {
                    if (slot.kind != KindCvMat)
                        return false;
                    return consumer(
                        slot.meta0, slot.meta1, slot.meta2, payloadPtr, static_cast<std::size_t>(slot.dataSize)
                    );
                }
            );
        }

        template <typename Target, typename... Opts>

        requires(sizeof...(Opts) > 0 && (SharedDetail::isReadOptionV<std::remove_cvref_t<Opts>> && ...)) bool read(
            Target& outTarget, const String& channel, Opts&&... opts
        )
        {
            SharedReadOptions parsed;
            (applyReadOption(parsed, std::forward<Opts>(opts)), ...);
            return read(outTarget, channel, parsed.timeoutMs, parsed.maxAgeMs, parsed.skipUnmodified);
        }

        bool readAny(
            ByteArray& outBytes, String& outChannel, int timeoutMs = 0, int64 maxAgeMs = 0, bool skipUnmodified = true
        )
        {
            return readAnyImpl(
                outChannel,
                SharedReadOptions{timeoutMs, maxAgeMs, skipUnmodified},
                [&](const ChannelSlot& slot, const std::byte* payloadPtr) -> bool
                {
                    if (slot.dataSize > 0 && payloadPtr)
                    {
                        const auto sz = static_cast<sizetype>(slot.dataSize);
                        outBytes.resizeUninitialized(sz);
                        std::memcpy(outBytes.data(), payloadPtr, sz);
                    }
                    else
                    {
                        outBytes.clear();
                    }
                    return true;
                }
            );
        }

        template <typename T>
        requires(std::is_trivially_copyable_v<T> && !std::is_same_v<T, ByteArray>)
        bool readAny(T& outValue, String& outChannel, int timeoutMs = 0, int64 maxAgeMs = 0, bool skipUnmodified = true)
        {
            return readAnyImpl(
                outChannel,
                SharedReadOptions{timeoutMs, maxAgeMs, skipUnmodified},
                [&](const ChannelSlot& slot, const std::byte* payloadPtr) -> bool
                {
                    if (slot.dataSize < sizeof(T) || !payloadPtr)
                        return false;
                    std::memcpy(&outValue, payloadPtr, sizeof(T));
                    return true;
                }
            );
        }

        template <typename Fn>
        bool readAnyMatrixFrame(
            Fn&& consumer,
            String& outChannel,
            int timeoutMs = 0,
            int64 maxAgeMs = 0,
            bool skipUnmodified = true
        )
        {
            return readAnyImpl(
                outChannel,
                SharedReadOptions{timeoutMs, maxAgeMs, skipUnmodified},
                [&](const ChannelSlot& slot, const std::byte* payloadPtr) -> bool
                {
                    if (slot.kind != KindCvMat)
                        return false;
                    return consumer(
                        slot.meta0, slot.meta1, slot.meta2, payloadPtr, static_cast<std::size_t>(slot.dataSize)
                    );
                }
            );
        }

        void resetReadState(StringView channel = {})
        {
            if (channel.isEmpty())
                m_readCursors.clear();
            else
                m_readCursors.remove(String(channel));
        }

        int64 lastModifiedMs(StringView channel = {}) const
        {
            if (!isAttached())
                return 0;
            const ChannelSlot* slot = findSlotConst(constHeader(), channel);
            return slot ? slot->modifiedTimestampMs : 0;
        }

        int64 ageMs(StringView channel = {}) const
        {
            const int64 ts = lastModifiedMs(channel);
            if (ts <= 0)
                return -1;
            const int64 now = DateTime::now().toMSecsSinceEpoch();
            return (now >= ts) ? (now - ts) : 0;
        }

    private:
        static constexpr uint64 kMagic = 0x4355544553484D31ULL;
        static constexpr uint32 kFormatVersion = 1;

        enum PayloadKind : uint32
        {
            KindRawBytes = 1,
            KindPodStruct = 2,
            KindCvMat = 3
        };

        struct ChannelSlot
        {
            uint32 inUse = 0;
            uint32 kind = 0;
            uint64 dataOffset = 0;
            uint64 dataSize = 0;
            uint64 sequence = 0;
            uint64 globalSequence = 0;
            int64 modifiedTimestampMs = 0;
            int32 meta0 = 0;
            int32 meta1 = 0;
            int32 meta2 = 0;
            int32 reserved = 0;
            char name[kMaxChannelNameBytes + 1]{};
        };

        struct SegmentHeader
        {
            uint64 magic = 0;
            uint32 version = 0;
            uint32 reserved = 0;
            uint64 payloadCapacity = 0;
            uint64 writeOffset = 0;
            uint64 globalSequence = 0;
            ChannelSlot slots[kMaxChannels]{};
        };

        struct ReadCursor
        {
            uint64 sequence = 0;
            int64 modifiedTimestampMs = 0;
        };

        static void applyReadOption(SharedReadOptions& out, Timeout t) noexcept
        {
            out.timeoutMs = t.milliseconds;
        }

        static void applyReadOption(SharedReadOptions& out, MaxAge m) noexcept
        {
            out.maxAgeMs = m.milliseconds;
        }

        static void applyReadOption(SharedReadOptions& out, SkipUnmodified s) noexcept
        {
            out.skipUnmodified = s.enabled;
        }

        SegmentHeader* header() noexcept
        {
            return static_cast<SegmentHeader*>(m_basePtr);
        }

        const SegmentHeader* constHeader() const noexcept
        {
            return static_cast<const SegmentHeader*>(m_basePtr);
        }

        static ChannelSlot* findOrCreateSlot(SegmentHeader* hdr, StringView chName) noexcept
        {
            ChannelSlot* freeSlot = nullptr;
            for (std::size_t i = 0; i < kMaxChannels; ++i)
            {
                ChannelSlot& s = hdr->slots[i];
                if (s.inUse != 0)
                {
                    if (StringView(s.name) == chName)
                        return &s;
                }
                else if (!freeSlot)
                    freeSlot = &s;
            }
            if (freeSlot)
            {
                std::memset(freeSlot->name, 0, sizeof(freeSlot->name));
                if (!chName.isEmpty())
                    std::memcpy(
                        freeSlot->name, chName.data(), std::min<std::size_t>(chName.size(), kMaxChannelNameBytes)
                    );
            }
            return freeSlot;
        }

        static const ChannelSlot* findSlotConst(const SegmentHeader* hdr, StringView chName) noexcept
        {
            for (std::size_t i = 0; i < kMaxChannels; ++i)
            {
                const ChannelSlot& s = hdr->slots[i];
                if (s.inUse != 0 && StringView(s.name) == chName)
                    return &s;
            }
            return nullptr;
        }

        bool isSlotEligible(const ChannelSlot& slot, StringView chKey, const SharedReadOptions& opts) const
        {
            if (slot.inUse == 0 || slot.sequence == 0)
                return false;
            if (opts.skipUnmodified)
            {
                const auto it = m_readCursors.find(chKey.toString());
                if (it != m_readCursors.end() && it->second.sequence == slot.sequence &&
                    it->second.modifiedTimestampMs == slot.modifiedTimestampMs)
                    return false;
            }
            if (opts.maxAgeMs > 0)
            {
                const int64 nowMs = DateTime::now().toMSecsSinceEpoch();
                if (nowMs - slot.modifiedTimestampMs > opts.maxAgeMs)
                    return false;
            }
            return true;
        }

        template <typename ExtractFn>
        bool readImpl(StringView channel, const SharedReadOptions& opts, ExtractFn&& extractFn)
        {
            if (!isAttached())
            {
                setError(NotFound, "SharedMemory is not attached");
                return false;
            }
            ElapsedTimer timer;
            timer.start();

            while (true)
            {
                {
                    auto guard = m_mutexSem.lock(2000);
                    if (!guard)
                    {
                        setError(LockError, m_mutexSem.errorString());
                        return false;
                    }
                    const ChannelSlot* slot = findSlotConst(constHeader(), channel);
                    if (slot && isSlotEligible(*slot, channel, opts))
                    {
                        if (slot->dataOffset + slot->dataSize > m_payloadCapacity)
                        {
                            setError(InvalidSize, "Corrupted slot bounds");
                            return false;
                        }
                        const std::byte* payloadPtr = static_cast<const std::byte*>(constData()) + slot->dataOffset;
                        if (!std::forward<ExtractFn>(extractFn)(*slot, payloadPtr))
                            return false;
                        m_readCursors[channel] = ReadCursor{slot->sequence, slot->modifiedTimestampMs};
                        return true;
                    }
                }
                if (opts.timeoutMs == 0)
                    return false;
                int waitSlice = 50;
                if (opts.timeoutMs > 0)
                {
                    const int64 rem = static_cast<int64>(opts.timeoutMs) - timer.elapsed();
                    if (rem <= 0)
                        return false;
                    waitSlice = static_cast<int>(std::min<int64>(rem, 50));
                }
                m_notifySem.acquire(waitSlice);
                while (m_notifySem.acquire(0))
                {
                }
            }
        }

        template <typename ExtractFn>
        bool readAnyImpl(String& outChannel, const SharedReadOptions& opts, ExtractFn&& extractFn)
        {
            if (!isAttached())
            {
                setError(NotFound, "SharedMemory is not attached");
                return false;
            }
            ElapsedTimer timer;
            timer.start();

            while (true)
            {
                {
                    auto guard = m_mutexSem.lock(2000);
                    if (!guard)
                    {
                        setError(LockError, m_mutexSem.errorString());
                        return false;
                    }
                    const auto* hdr = constHeader();
                    const ChannelSlot* bestSlot = nullptr;
                    String bestKey;
                    for (std::size_t i = 0; i < kMaxChannels; ++i)
                    {
                        const ChannelSlot& s = hdr->slots[i];
                        if (s.inUse == 0 || s.sequence == 0)
                            continue;
                        String k(s.name);
                        if (!isSlotEligible(s, k, opts))
                            continue;
                        if (!bestSlot || s.globalSequence > bestSlot->globalSequence)
                        {
                            bestSlot = &s;
                            bestKey = std::move(k);
                        }
                    }
                    if (bestSlot)
                    {
                        if (bestSlot->dataOffset + bestSlot->dataSize > m_payloadCapacity)
                        {
                            setError(InvalidSize, "Corrupted slot bounds");
                            return false;
                        }
                        const std::byte* payloadPtr = static_cast<const std::byte*>(constData()) + bestSlot->dataOffset;
                        if (!std::forward<ExtractFn>(extractFn)(*bestSlot, payloadPtr))
                            return false;
                        m_readCursors[bestKey] = ReadCursor{bestSlot->sequence, bestSlot->modifiedTimestampMs};
                        outChannel = std::move(bestKey);
                        return true;
                    }
                }
                if (opts.timeoutMs == 0)
                    return false;
                int waitSlice = 50;
                if (opts.timeoutMs > 0)
                {
                    const int64 rem = static_cast<int64>(opts.timeoutMs) - timer.elapsed();
                    if (rem <= 0)
                        return false;
                    waitSlice = static_cast<int>(std::min<int64>(rem, 50));
                }
                m_notifySem.acquire(waitSlice);
                while (m_notifySem.acquire(0))
                {
                }
            }
        }

        bool initSemaphores(bool isCreator);
        static String makeNativeKey(StringView key);

        void setError(SharedMemoryError err, const String& msg)
        {
            m_err = err;
            m_errStr = msg;
        }

#ifdef _WIN32
        static std::wstring utf8ToWide(const String& s);
        void mapWin32Error(DWORD code);
        HANDLE m_mapHandle = nullptr;
#else
        void mapErrno(int err);
#endif
        String m_key;
        String m_nativeKey;
        void* m_basePtr = nullptr;
        std::size_t m_mappedSize = 0;
        std::size_t m_payloadCapacity = 0;
        AccessMode m_accessMode = ReadWrite;
        bool m_createdByThis = false;
        SystemSemaphore m_mutexSem;
        SystemSemaphore m_notifySem;
        Map<String, ReadCursor> m_readCursors;
        SharedMemoryError m_err = NoError;
        String m_errStr;
    };

    inline bool SharedMemory::create(sizetype payloadCapacityBytes, AccessMode mode)
    {
        detach();
        m_err = NoError;
        m_errStr.clear();
        if (m_key.isEmpty() || m_key.contains('\0'))
        {
            setError(KeyError, "SharedMemory key is empty or invalid");
            return false;
        }
        if (payloadCapacityBytes == 0)
        {
            setError(InvalidSize, "SharedMemory size must be greater than 0");
            return false;
        }

        const std::size_t totalMappedBytes = sizeof(SegmentHeader) + payloadCapacityBytes;
#ifdef _WIN32
        const std::wstring wName = utf8ToWide(m_nativeKey);
        const DWORD highSize = static_cast<DWORD>((static_cast<uint64>(totalMappedBytes) >> 32) & 0xFFFFFFFFu);
        const DWORD lowSize = static_cast<DWORD>(static_cast<uint64>(totalMappedBytes) & 0xFFFFFFFFu);
        ::SetLastError(0);
        HANDLE hMap = ::CreateFileMappingW(
            INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, highSize, lowSize, wName.c_str()
        );
        const DWORD lastErr = ::GetLastError();
        if (!hMap)
        {
            mapWin32Error(lastErr);
            return false;
        }
        if (lastErr == ERROR_ALREADY_EXISTS)
        {
            ::CloseHandle(hMap);
            setError(AlreadyExists, "SharedMemory segment already exists");
            return false;
        }
        const DWORD mapAccess = (mode == ReadOnly) ? FILE_MAP_READ : FILE_MAP_ALL_ACCESS;
        void* mapped = ::MapViewOfFile(hMap, mapAccess, 0, 0, totalMappedBytes);
        if (!mapped)
        {
            const DWORD mapErr = ::GetLastError();
            ::CloseHandle(hMap);
            mapWin32Error(mapErr);
            return false;
        }
        m_mapHandle = hMap;
        m_basePtr = mapped;
        m_mappedSize = totalMappedBytes;
        m_payloadCapacity = payloadCapacityBytes;
        m_accessMode = mode;
        m_createdByThis = true;
#else
        const int fd = ::shm_open(m_nativeKey.c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (fd < 0)
        {
            mapErrno(errno);
            return false;
        }
        if (::ftruncate(fd, static_cast<off_t>(totalMappedBytes)) != 0)
        {
            const int err = errno;
            ::close(fd);
            ::shm_unlink(m_nativeKey.c_str());
            mapErrno(err);
            return false;
        }
        const int prot = (mode == ReadOnly) ? PROT_READ : (PROT_READ | PROT_WRITE);
        void* mapped = ::mmap(nullptr, totalMappedBytes, prot, MAP_SHARED, fd, 0);
        ::close(fd);
        if (mapped == MAP_FAILED)
        {
            const int err = errno;
            ::shm_unlink(m_nativeKey.c_str());
            mapErrno(err);
            return false;
        }
        m_basePtr = mapped;
        m_mappedSize = totalMappedBytes;
        m_payloadCapacity = payloadCapacityBytes;
        m_accessMode = mode;
        m_createdByThis = true;
#endif
        if (!initSemaphores(true))
        {
            detach();
#ifndef _WIN32
            ::shm_unlink(m_nativeKey.c_str());
#endif
            return false;
        }
        if (mode == ReadWrite)
        {
            auto guard = m_mutexSem.lock(2000);
            if (!guard)
            {
                detach();
                setError(LockError, "Failed to lock newly created SharedMemory");
                return false;
            }
            std::memset(m_basePtr, 0, totalMappedBytes);
            auto* hdr = header();
            hdr->magic = kMagic;
            hdr->version = kFormatVersion;
            hdr->payloadCapacity = static_cast<uint64>(payloadCapacityBytes);
            hdr->writeOffset = 0;
        }
        return true;
    }

    inline bool SharedMemory::attach(AccessMode mode)
    {
        detach();
        m_err = NoError;
        m_errStr.clear();
        if (m_key.isEmpty() || m_key.contains('\0'))
        {
            setError(KeyError, "SharedMemory key is empty or invalid");
            return false;
        }
        if (!initSemaphores(false))
            return false;

#ifdef _WIN32
        const std::wstring wName = utf8ToWide(m_nativeKey);
        const DWORD mapAccess = (mode == ReadOnly) ? FILE_MAP_READ : FILE_MAP_ALL_ACCESS;
        HANDLE hMap = ::OpenFileMappingW(mapAccess, FALSE, wName.c_str());
        if (!hMap)
        {
            mapWin32Error(::GetLastError());
            return false;
        }
        void* mapped = ::MapViewOfFile(hMap, mapAccess, 0, 0, 0);
        if (!mapped)
        {
            const DWORD err = ::GetLastError();
            ::CloseHandle(hMap);
            mapWin32Error(err);
            return false;
        }
        MEMORY_BASIC_INFORMATION mbi{};
        if (::VirtualQuery(mapped, &mbi, sizeof(mbi)) == 0 || mbi.RegionSize < sizeof(SegmentHeader))
        {
            ::UnmapViewOfFile(mapped);
            ::CloseHandle(hMap);
            setError(InvalidSize, "Attached SharedMemory segment is too small");
            return false;
        }
        m_mapHandle = hMap;
        m_basePtr = mapped;
        m_mappedSize = mbi.RegionSize;
#else
        const int oflag = (mode == ReadOnly) ? O_RDONLY : O_RDWR;
        const int fd = ::shm_open(m_nativeKey.c_str(), oflag | O_CLOEXEC, 0600);
        if (fd < 0)
        {
            mapErrno(errno);
            return false;
        }

        struct stat st
        {
        };

        if (::fstat(fd, &st) != 0 || st.st_size < static_cast<off_t>(sizeof(SegmentHeader)))
        {
            const int err = errno;
            ::close(fd);
            if (st.st_size >= 0 && st.st_size < static_cast<off_t>(sizeof(SegmentHeader)))
                setError(InvalidSize, "Attached SharedMemory segment is too small");
            else
                mapErrno(err);
            return false;
        }
        const std::size_t totalSize = static_cast<std::size_t>(st.st_size);
        const int prot = (mode == ReadOnly) ? PROT_READ : (PROT_READ | PROT_WRITE);
        void* mapped = ::mmap(nullptr, totalSize, prot, MAP_SHARED, fd, 0);
        ::close(fd);
        if (mapped == MAP_FAILED)
        {
            mapErrno(errno);
            return false;
        }
        m_basePtr = mapped;
        m_mappedSize = totalSize;
#endif
        const auto* hdr = constHeader();
        if (hdr->magic != kMagic || hdr->version != kFormatVersion ||
            sizeof(SegmentHeader) + hdr->payloadCapacity > m_mappedSize)
        {
            detach();
            setError(InvalidSize, "Invalid SharedMemory header or corrupted segment");
            return false;
        }
        m_payloadCapacity = static_cast<std::size_t>(hdr->payloadCapacity);
        m_accessMode = mode;
        m_createdByThis = false;
        return true;
    }

    inline bool SharedMemory::detach() noexcept
    {
        if (!m_basePtr)
            return false;
#ifdef _WIN32
        ::UnmapViewOfFile(m_basePtr);
        m_basePtr = nullptr;
        if (m_mapHandle)
        {
            ::CloseHandle(m_mapHandle);
            m_mapHandle = nullptr;
        }
#else
        ::munmap(m_basePtr, m_mappedSize);
        m_basePtr = nullptr;
        if (m_createdByThis && !m_nativeKey.isEmpty())
            ::shm_unlink(m_nativeKey.toStdString().c_str());
#endif
        m_mappedSize = 0;
        m_payloadCapacity = 0;
        m_createdByThis = false;
        return true;
    }

    inline bool SharedMemory::remove(StringView key)
    {
        if (key.isEmpty() || key.contains('\0'))
            return false;
        const String native = makeNativeKey(key);
        const String keyStr(key);
        SystemSemaphore::remove(keyStr + "_mtx");
        SystemSemaphore::remove(keyStr + "_ntf");
#ifdef _WIN32
        (void)native;
        return true;
#else
        return ::shm_unlink(native.toStdString().c_str()) == 0;
#endif
    }

    inline bool SharedMemory::writeRaw(
        const void* payload,
        sizetype payloadSize,
        StringView channel,
        uint32 kind,
        int32 meta0,
        int32 meta1,
        int32 meta2
    )
    {
        if (!isAttached() || m_accessMode == ReadOnly)
        {
            setError(PermissionDenied, "SharedMemory is not attached in ReadWrite mode");
            return false;
        }
        if (channel.size() > kMaxChannelNameBytes || channel.contains('\0'))
        {
            setError(KeyError, "Channel name is invalid or exceeds 63 characters");
            return false;
        }
        if (payloadSize > m_payloadCapacity)
        {
            setError(InvalidSize, "Payload exceeds SharedMemory capacity");
            return false;
        }

        auto guard = m_mutexSem.lock(2000);
        if (!guard)
        {
            setError(LockError, m_mutexSem.errorString());
            return false;
        }

        auto* hdr = header();
        ChannelSlot* slot = findOrCreateSlot(hdr, channel);
        if (!slot)
        {
            setError(OutOfResources, "Maximum number of SharedMemory channels (64) exceeded");
            return false;
        }

        std::size_t offset = static_cast<std::size_t>(hdr->writeOffset);
        if (offset + payloadSize > m_payloadCapacity)
            offset = 0;
        if (payload && payloadSize > 0)
            std::memcpy(static_cast<std::byte*>(data()) + offset, payload, payloadSize);

        hdr->writeOffset = static_cast<uint64>((offset + payloadSize) % m_payloadCapacity);
        const uint64 nextGlobalSeq = hdr->globalSequence + 1;
        hdr->globalSequence = nextGlobalSeq;

        slot->inUse = 1;
        slot->kind = kind;
        slot->dataOffset = static_cast<uint64>(offset);
        slot->dataSize = static_cast<uint64>(payloadSize);
        slot->sequence += 1;
        slot->globalSequence = nextGlobalSeq;
        slot->modifiedTimestampMs = DateTime::now().toMSecsSinceEpoch();
        slot->meta0 = meta0;
        slot->meta1 = meta1;
        slot->meta2 = meta2;

        guard.unlock();
        m_notifySem.release(1);
        return true;
    }

    inline bool SharedMemory::initSemaphores(bool isCreator)
    {
        if (isCreator)
        {
            SystemSemaphore::remove(m_key + "_mtx");
            SystemSemaphore::remove(m_key + "_ntf");
        }
        const auto semMode = isCreator ? SystemSemaphore::Create : SystemSemaphore::Open;
        if (!m_mutexSem.setKey(m_key + "_mtx", 1, semMode, SystemSemaphore::AutoUndo))
        {
            setError(LockError, m_mutexSem.errorString());
            return false;
        }
        if (!m_notifySem.setKey(m_key + "_ntf", 0, semMode, SystemSemaphore::NoUndo))
        {
            setError(LockError, m_notifySem.errorString());
            return false;
        }
        return true;
    }

    inline String SharedMemory::makeNativeKey(StringView key)
    {
        String clean;
        clean.reserve(key.size() + 16);
#ifdef _WIN32
        clean.append("Local\\kite_shm_");
#else
        clean.append("/kite_shm_");
#endif
        for (unsigned char c : key)
        {
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
                c == '.')
                clean.append(static_cast<char>(c));
            else
                clean.append('_');
        }
        return clean;
    }

#ifdef _WIN32
    inline std::wstring SharedMemory::utf8ToWide(const String& s)
    {
        if (s.isEmpty())
            return {};
        const int len = ::MultiByteToWideChar(CP_UTF8, 0, s.view().data(), static_cast<int>(s.size()), nullptr, 0);
        if (len <= 0)
            return {};
        std::wstring out(static_cast<std::size_t>(len), L'\0');
        ::MultiByteToWideChar(CP_UTF8, 0, s.view().data(), static_cast<int>(s.size()), out.data(), len);
        return out;
    }

    inline void SharedMemory::mapWin32Error(DWORD code)
    {
        switch (code)
        {
            case ERROR_ACCESS_DENIED: setError(PermissionDenied, "Permission denied accessing SharedMemory"); break;
            case ERROR_FILE_NOT_FOUND:
            case ERROR_PATH_NOT_FOUND: setError(NotFound, "SharedMemory segment not found"); break;
            case ERROR_ALREADY_EXISTS: setError(AlreadyExists, "SharedMemory segment already exists"); break;
            case ERROR_NOT_ENOUGH_MEMORY:
            case ERROR_COMMITMENT_LIMIT:
                setError(OutOfResources, "Insufficient memory for SharedMemory segment");
                break;
            default:
                setError(UnknownError, "Win32 SharedMemory error (" + String::number(static_cast<int>(code)) + ")");
                break;
        }
    }
#else
    inline void SharedMemory::mapErrno(int err)
    {
        switch (err)
        {
            case EACCES:
            case EPERM: setError(PermissionDenied, "Permission denied accessing SharedMemory"); break;
            case ENOENT: setError(NotFound, "SharedMemory segment not found"); break;
            case EEXIST: setError(AlreadyExists, "SharedMemory segment already exists"); break;
            case ENOMEM:
            case ENOSPC: setError(OutOfResources, "Insufficient memory for SharedMemory segment"); break;
            case EINVAL: setError(InvalidSize, "Invalid SharedMemory key or size"); break;
            default: setError(UnknownError, std::strerror(err)); break;
        }
    }
#endif
} // namespace Kite
