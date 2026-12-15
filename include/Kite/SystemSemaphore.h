// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "String.h"
#include "Timer.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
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
#include <ctime>
#include <fcntl.h>
#include <sys/ipc.h>
#include <sys/sem.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace Kite
{
    class SystemSemaphore
    {
    public:
        enum AccessMode
        {
            CreateOrOpen = 0,
            Create,
            Open
        };

        enum UndoMode
        {
            AutoUndo = 0,
            NoUndo
        };

        enum SystemSemaphoreError
        {
            NoError = 0,
            PermissionDenied,
            KeyError,
            AlreadyExists,
            NotFound,
            TimedOut,
            OutOfResources,
            UnknownError
        };

        class LockGuard
        {
        public:
            LockGuard() noexcept = default;

            LockGuard(SystemSemaphore* sem, bool locked) noexcept : m_sem(sem), m_locked(locked) {}

            LockGuard(const LockGuard&) = delete;
            LockGuard& operator=(const LockGuard&) = delete;

            LockGuard(LockGuard&& other) noexcept
                : m_sem(std::exchange(other.m_sem, nullptr)), m_locked(std::exchange(other.m_locked, false))
            {
            }

            LockGuard& operator=(LockGuard&& other) noexcept
            {
                if (this != &other)
                {
                    unlock();
                    m_sem = std::exchange(other.m_sem, nullptr);
                    m_locked = std::exchange(other.m_locked, false);
                }
                return *this;
            }

            ~LockGuard()
            {
                unlock();
            }

            bool isLocked() const noexcept
            {
                return m_locked;
            }

            explicit operator bool() const noexcept
            {
                return m_locked;
            }

            void unlock()
            {
                if (m_locked && m_sem)
                {
                    m_sem->release(1);
                    m_locked = false;
                }
            }

        private:
            SystemSemaphore* m_sem = nullptr;
            bool m_locked = false;
        };

        SystemSemaphore() = default;

        explicit SystemSemaphore(
            String key, int initialValue = 1, AccessMode mode = CreateOrOpen, UndoMode undo = AutoUndo
        )
        {
            setKey(std::move(key), initialValue, mode, undo);
        }

        SystemSemaphore(const SystemSemaphore&) = delete;
        SystemSemaphore& operator=(const SystemSemaphore&) = delete;

        ~SystemSemaphore()
        {
            closeHandle();
        }

        String key() const
        {
            return m_key;
        }

        String nativeKey() const
        {
            return m_nativeKey;
        }

        SystemSemaphoreError error() const noexcept
        {
            return m_err;
        }

        String errorString() const
        {
            return m_errStr;
        }

        bool isValid() const noexcept
        {
#ifdef _WIN32
            return m_handle != nullptr;
#else
            return m_semId >= 0;
#endif
        }

        LockGuard lock(int timeoutMs = -1)
        {
            return LockGuard(this, acquire(timeoutMs));
        }

        LockGuard tryLock()
        {
            return lock(0);
        }

        template <typename Fn> bool withLock(int timeoutMs, Fn&& fn)
        {
            LockGuard guard = lock(timeoutMs);
            if (!guard)
                return false;
            std::forward<Fn>(fn)();
            return true;
        }

        template <typename Fn> bool withLock(Fn&& fn)
        {
            return withLock(-1, std::forward<Fn>(fn));
        }

        bool setKey(String key, int initialValue = 1, AccessMode mode = CreateOrOpen, UndoMode undo = AutoUndo);
        bool acquire(int timeoutMs = -1);
        bool release(int n = 1);
        static bool remove(StringView key);

    private:
        static String makeNativeKey(StringView key)
        {
            String clean;
            clean.reserve(key.size() + 16);
#ifdef _WIN32
            clean.append("Local\\kite_sem_");
#else
            clean.append("/kite_sem_");
#endif
            for (unsigned char c : key)
            {
                if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                    c == '-' || c == '.')
                    clean.append(static_cast<char>(c));
                else
                    clean.append('_');
            }
            return clean;
        }

        void setError(SystemSemaphoreError err, const String& msg)
        {
            m_err = err;
            m_errStr = msg;
        }

        void closeHandle() noexcept;

#ifdef _WIN32
        static std::wstring utf8ToWide(const String& s);
        void mapWin32Error(DWORD code);
        HANDLE m_handle = nullptr;
        bool m_useMutex = false;
#else
        union Semun
        {
            int val;
            struct semid_ds* buf;
            unsigned short* array;
        };

        static key_t computeSysVKey(StringView native) noexcept;
        void mapErrno(int err);
        int m_semId = -1;
        bool m_createdByThis = false;
#endif
        String m_key;
        String m_nativeKey;
        UndoMode m_undoMode = AutoUndo;
        int m_heldCount = 0;
        SystemSemaphoreError m_err = NoError;
        String m_errStr;
    };

    inline bool SystemSemaphore::setKey(String key, int initialValue, AccessMode mode, UndoMode undo)
    {
        closeHandle();
        m_key = std::move(key);
        m_nativeKey.clear();
        m_undoMode = undo;
        m_err = NoError;
        m_errStr.clear();

        if (m_key.isEmpty() || m_key.contains('\0') || initialValue < 0)
        {
            setError(
                KeyError, initialValue < 0 ? "Initial semaphore value cannot be negative" : "Semaphore key is invalid"
            );
            return false;
        }
        m_nativeKey = makeNativeKey(m_key);

#ifdef _WIN32
        m_useMutex = (initialValue == 1 && undo == AutoUndo);
        const std::wstring wName = utf8ToWide(m_nativeKey);
        if (mode == Open)
        {
            HANDLE hm = ::OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, wName.c_str());
            if (hm)
            {
                m_useMutex = true;
                m_handle = hm;
                return true;
            }
            HANDLE hs = ::OpenSemaphoreW(SEMAPHORE_ALL_ACCESS, FALSE, wName.c_str());
            if (hs)
            {
                m_useMutex = false;
                m_handle = hs;
                return true;
            }
            mapWin32Error(::GetLastError());
            return false;
        }
        ::SetLastError(0);
        HANDLE h = m_useMutex
                       ? ::CreateMutexW(nullptr, FALSE, wName.c_str())
                       : ::CreateSemaphoreW(nullptr, static_cast<LONG>(initialValue), 0x7FFFFFFF, wName.c_str());
        const DWORD lastErr = ::GetLastError();
        if (!h)
        {
            mapWin32Error(lastErr);
            return false;
        }
        if (mode == Create && lastErr == ERROR_ALREADY_EXISTS)
        {
            ::CloseHandle(h);
            setError(AlreadyExists, "System semaphore already exists");
            return false;
        }
        m_handle = h;
        return true;
#else
        const key_t ipcKey = computeSysVKey(m_nativeKey);
        const int perms = 0600;
        if (mode == Open)
        {
            const int id = ::semget(ipcKey, 1, perms);
            if (id < 0)
            {
                mapErrno(errno);
                return false;
            }
            m_semId = id;
            return true;
        }
        int id = ::semget(ipcKey, 1, IPC_CREAT | IPC_EXCL | perms);
        if (id >= 0)
        {
            Semun arg{};
            arg.val = initialValue;
            if (::semctl(id, 0, SETVAL, arg) < 0)
            {
                const int err = errno;
                ::semctl(id, 0, IPC_RMID);
                mapErrno(err);
                return false;
            }
            m_semId = id;
            m_createdByThis = true;
            return true;
        }
        if (mode == Create || errno != EEXIST)
        {
            mapErrno(errno);
            return false;
        }
        id = ::semget(ipcKey, 1, perms);
        if (id < 0)
        {
            mapErrno(errno);
            return false;
        }
        m_semId = id;
        return true;
#endif
    }

    inline bool SystemSemaphore::acquire(int timeoutMs)
    {
        if (!isValid())
        {
            setError(KeyError, "SystemSemaphore is not initialized");
            return false;
        }
        m_err = NoError;
        m_errStr.clear();

#ifdef _WIN32
        const DWORD waitMs = (timeoutMs < 0) ? INFINITE : static_cast<DWORD>(timeoutMs);
        const DWORD res = ::WaitForSingleObject(m_handle, waitMs);
        if (res == WAIT_OBJECT_0 || res == WAIT_ABANDONED)
        {
            if (m_undoMode == AutoUndo)
                ++m_heldCount;
            return true;
        }
        if (res == WAIT_TIMEOUT)
        {
            setError(TimedOut, "Timed out waiting for system semaphore");
            return false;
        }
        mapWin32Error(::GetLastError());
        return false;
#else
        const short baseFlags = static_cast<short>((m_undoMode == AutoUndo) ? SEM_UNDO : 0);

        struct sembuf op
        {
            0, -1, static_cast<short>(baseFlags | ((timeoutMs == 0) ? IPC_NOWAIT : 0))
        };

        if (timeoutMs <= 0)
        {
            while (true)
            {
                if (::semop(m_semId, &op, 1) == 0)
                {
                    if (m_undoMode == AutoUndo)
                        ++m_heldCount;
                    return true;
                }
                if (errno == EINTR)
                    continue;
                if (errno == EAGAIN)
                    setError(TimedOut, "System semaphore is currently busy");
                else
                    mapErrno(errno);
                return false;
            }
        }

        struct sembuf nonBlockOp
        {
            0, -1, static_cast<short>(baseFlags | IPC_NOWAIT)
        };

        ElapsedTimer timer;
        timer.start();
        int sleepUs = 100;
        while (true)
        {
            if (::semop(m_semId, &nonBlockOp, 1) == 0)
            {
                if (m_undoMode == AutoUndo)
                    ++m_heldCount;
                return true;
            }
            if (errno != EAGAIN && errno != EINTR)
            {
                mapErrno(errno);
                return false;
            }
            if (timer.hasExpired(timeoutMs))
            {
                setError(TimedOut, "Timed out waiting for system semaphore");
                return false;
            }
            Thread::usleep(sleepUs);
            sleepUs = std::min(sleepUs * 2, 2000);
        }
#endif
    }

    inline bool SystemSemaphore::release(int n)
    {
        if (n <= 0)
            return true;
        if (!isValid())
        {
            setError(KeyError, "SystemSemaphore is not initialized");
            return false;
        }
        m_err = NoError;
        m_errStr.clear();
#ifdef _WIN32
        if (m_useMutex)
        {
            if (!::ReleaseMutex(m_handle))
            {
                mapWin32Error(::GetLastError());
                return false;
            }
        }
        else if (!::ReleaseSemaphore(m_handle, static_cast<LONG>(n), nullptr))
        {
            mapWin32Error(::GetLastError());
            return false;
        }
        if (m_undoMode == AutoUndo)
            m_heldCount = (m_heldCount > n) ? (m_heldCount - n) : 0;
        return true;
#else
        struct sembuf op
        {
            0, static_cast<short>(n), static_cast<short>((m_undoMode == AutoUndo) ? SEM_UNDO : 0)
        };

        while (true)
        {
            if (::semop(m_semId, &op, 1) == 0)
            {
                if (m_undoMode == AutoUndo)
                    m_heldCount = (m_heldCount > n) ? (m_heldCount - n) : 0;
                return true;
            }
            if (errno == EINTR)
                continue;
            mapErrno(errno);
            return false;
        }
#endif
    }

    inline bool SystemSemaphore::remove(StringView key)
    {
        if (key.isEmpty() || key.contains('\0'))
            return false;
#ifdef _WIN32
        (void)key;
        return true;
#else
        const key_t ipcKey = computeSysVKey(makeNativeKey(key));
        const int id = ::semget(ipcKey, 1, 0);
        return (id >= 0) && (::semctl(id, 0, IPC_RMID) == 0);
#endif
    }

#ifdef _WIN32
    inline std::wstring SystemSemaphore::utf8ToWide(const String& s)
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

    inline void SystemSemaphore::mapWin32Error(DWORD code)
    {
        switch (code)
        {
            case ERROR_ACCESS_DENIED: setError(PermissionDenied, "Permission denied accessing system semaphore"); break;
            case ERROR_FILE_NOT_FOUND:
            case ERROR_PATH_NOT_FOUND: setError(NotFound, "System semaphore not found"); break;
            case ERROR_ALREADY_EXISTS: setError(AlreadyExists, "System semaphore already exists"); break;
            case ERROR_NO_SYSTEM_RESOURCES:
            case ERROR_NOT_ENOUGH_MEMORY:
                setError(OutOfResources, "Insufficient system resources for semaphore");
                break;
            default:
                setError(UnknownError, "Win32 semaphore error (" + String::number(static_cast<int>(code)) + ")");
                break;
        }
    }

    inline void SystemSemaphore::closeHandle() noexcept
    {
        if (m_handle)
        {
            if (m_undoMode == AutoUndo && m_heldCount > 0)
            {
                ::ReleaseSemaphore(m_handle, static_cast<LONG>(m_heldCount), nullptr);
                m_heldCount = 0;
            }
            ::CloseHandle(m_handle);
            m_handle = nullptr;
        }
    }
#else
    inline key_t SystemSemaphore::computeSysVKey(StringView native) noexcept
    {
        uint64 h = 14695981039346656037ULL;
        for (unsigned char c : native)
        {
            h ^= static_cast<uint64>(c);
            h *= 1099511628211ULL;
        }
        const uint32 folded = static_cast<uint32>((h ^ (h >> 32)) & 0x7FFFFFFFu);
        return static_cast<key_t>(folded == 0 ? 0x1234567u : folded);
    }

    inline void SystemSemaphore::mapErrno(int err)
    {
        switch (err)
        {
            case EACCES:
            case EPERM: setError(PermissionDenied, "Permission denied accessing system semaphore"); break;
            case ENOENT:
            case EIDRM: setError(NotFound, "System semaphore not found"); break;
            case EEXIST: setError(AlreadyExists, "System semaphore already exists"); break;
            case ENOSPC:
            case ENOMEM: setError(OutOfResources, "Insufficient system resources for semaphore"); break;
            case EINVAL: setError(KeyError, "Invalid system semaphore key or parameters"); break;
            default: setError(UnknownError, std::strerror(err)); break;
        }
    }

    inline void SystemSemaphore::closeHandle() noexcept
    {
        if (m_semId >= 0)
        {
            if (m_undoMode == AutoUndo && m_heldCount > 0)
            {
                struct sembuf op
                {
                    0, static_cast<short>(m_heldCount), SEM_UNDO
                };

                ::semop(m_semId, &op, 1);
                m_heldCount = 0;
            }
            m_semId = -1;
            m_createdByThis = false;
        }
    }
#endif
} // namespace Kite
