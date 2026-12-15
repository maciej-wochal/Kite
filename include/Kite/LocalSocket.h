// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "Dir.h"
#include "String.h"
#include "Thread.h"
#include "Timer.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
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
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace Kite
{
    namespace LocalDetail
    {
        inline void ensureSigpipeIgnored() noexcept
        {
#ifndef _WIN32
            static const bool ignored = []() noexcept
            {
#ifdef SIGPIPE
                std::signal(SIGPIPE, SIG_IGN);
#endif
                return true;
            }();
            (void)ignored;
#endif
        }

        inline String resolveFullServerName(StringView name)
        {
            const StringView trimmed = name.trimmed();
            if (trimmed.isEmpty() || trimmed.contains('\0'))
                return {};
#ifdef _WIN32
            if (trimmed.startsWith("\\\\.\\pipe\\") || trimmed.startsWith("//./pipe/"))
                return trimmed.toString();
            String clean = "\\\\.\\pipe\\kite_ipc_";
            for (char c : trimmed)
            {
                if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                    c == '-' || c == '.')
                    clean.append(c);
                else
                    clean.append('_');
            }
            return clean;
#else
            if (trimmed.startsWith("/"))
                return trimmed;
            String clean = Dir::tempPath();
            if (!clean.isEmpty() && clean.last() != '/')
                clean.append('/');
            clean.append("kite_ipc_");
            for (char c : trimmed)
            {
                if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                    c == '-' || c == '.')
                    clean.append(c);
                else
                    clean.append('_');
            }
            clean.append(".sock");
            return clean;
#endif
        }

#ifdef _WIN32
        using LocalHandle = HANDLE;
        inline const LocalHandle kInvalidLocalHandle = INVALID_HANDLE_VALUE;

        inline std::wstring utf8ToWide(const String& s)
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
#else
        using LocalHandle = int;
        constexpr LocalHandle kInvalidLocalHandle = -1;
#endif
    } // namespace LocalDetail

    class LocalSocket
    {
    public:
        enum LocalSocketState
        {
            UnconnectedState = 0,
            ConnectingState,
            ConnectedState,
            ClosingState
        };

        enum LocalSocketError
        {
            UnknownSocketError = -1,
            ConnectionRefusedError = 0,
            PeerClosedError,
            ServerNotFoundError,
            SocketAccessError,
            SocketResourceError,
            SocketTimeoutError,
            DatagramTooLargeError,
            ConnectionError,
            UnsupportedSocketOperationError,
            OperationError
        };

        LocalSocket()
        {
            LocalDetail::ensureSigpipeIgnored();
        }

        explicit LocalSocket(
            LocalDetail::LocalHandle existingHandle, const String& serverName = {}, const String& fullServerName = {}
        )
            : m_handle(existingHandle),
              m_state(existingHandle != LocalDetail::kInvalidLocalHandle ? ConnectedState : UnconnectedState),
              m_serverName(serverName), m_fullServerName(fullServerName)
        {
            LocalDetail::ensureSigpipeIgnored();
            configureNonBlocking();
        }

        LocalSocket(const LocalSocket&) = delete;
        LocalSocket& operator=(const LocalSocket&) = delete;

        LocalSocket(LocalSocket&& other) noexcept
            : m_handle(std::exchange(other.m_handle, LocalDetail::kInvalidLocalHandle)),
              m_state(std::exchange(other.m_state, UnconnectedState)), m_serverName(std::move(other.m_serverName)),
              m_fullServerName(std::move(other.m_fullServerName)), m_lastErr(other.m_lastErr),
              m_lastErrStr(std::move(other.m_lastErrStr)), m_readBuffer(std::move(other.m_readBuffer)),
              m_maxReadBufferBytes(other.m_maxReadBufferBytes), m_cancelToken(std::move(other.m_cancelToken))
        {
        }

        LocalSocket& operator=(LocalSocket&& other) noexcept
        {
            if (this != &other)
            {
                abort();
                m_handle = std::exchange(other.m_handle, LocalDetail::kInvalidLocalHandle);
                m_state = std::exchange(other.m_state, UnconnectedState);
                m_serverName = std::move(other.m_serverName);
                m_fullServerName = std::move(other.m_fullServerName);
                m_lastErr = other.m_lastErr;
                m_lastErrStr = std::move(other.m_lastErrStr);
                m_readBuffer = std::move(other.m_readBuffer);
                m_maxReadBufferBytes = other.m_maxReadBufferBytes;
                m_cancelToken = std::move(other.m_cancelToken);
            }
            return *this;
        }

        ~LocalSocket()
        {
            abort();
        }

        LocalSocketState state() const noexcept
        {
            return m_state;
        }

        bool isValid() const noexcept
        {
            return m_handle != LocalDetail::kInvalidLocalHandle;
        }

        bool isOpen() const noexcept
        {
            return m_handle != LocalDetail::kInvalidLocalHandle && m_state == ConnectedState;
        }

        String serverName() const
        {
            return m_serverName;
        }

        String fullServerName() const
        {
            return m_fullServerName;
        }

        LocalSocketError error() const noexcept
        {
            return m_lastErr;
        }

        String errorString() const
        {
            return m_lastErrStr;
        }

        void setReadBufferSize(sizetype maxBytes) noexcept
        {
            m_maxReadBufferBytes = maxBytes;
        }

        sizetype readBufferSize() const noexcept
        {
            return m_maxReadBufferBytes;
        }

        void setCancelToken(CancelToken token) noexcept
        {
            m_cancelToken = std::move(token);
        }

        CancelToken cancelToken() const noexcept
        {
            return m_cancelToken;
        }

        bool isCanceled() const noexcept
        {
            return m_cancelToken.isCanceled();
        }

        bool connectToServer(String name, int timeoutMs = 5000);

        void disconnectFromServer() noexcept
        {
            abort();
        }

        void close() noexcept
        {
            disconnectFromServer();
        }

        void abort() noexcept;

        int64 bytesAvailable()
        {
            pumpIncoming();
            return static_cast<int64>(m_readBuffer.size());
        }

        bool canReadLine()
        {
            pumpIncoming();
            return m_readBuffer.contains('\n');
        }

        bool waitForReadyRead(int msecs = 3000);

        int64 write(const void* data, sizetype len);

        int64 write(const char* text)
        {
            return text ? write(StringView(text)) : 0;
        }

        int64 write(ByteArrayView data)
        {
            return write(data.data(), data.size());
        }

        int64 write(StringView text)
        {
            return write(text.data(), text.size());
        }

        int64 writeLine(StringView line = {})
        {
            String buf(line);
            buf.append('\n');
            return write(buf.data(), buf.size());
        }

        ByteArray read(sizetype maxSize);
        ByteArray read(sizetype maxSize, int timeoutMs);
        ByteArray readAll();
        ByteArray readLine(sizetype maxSize = 65536);
        ByteArray readLine(sizetype maxSize, int timeoutMs);

    private:
        void configureNonBlocking() noexcept;
        void pumpIncoming();

        void setError(LocalSocketError err, const String& msg)
        {
            m_lastErr = err;
            m_lastErrStr = msg;
        }

        LocalDetail::LocalHandle m_handle = LocalDetail::kInvalidLocalHandle;
        LocalSocketState m_state = UnconnectedState;
        String m_serverName;
        String m_fullServerName;
        LocalSocketError m_lastErr = UnknownSocketError;
        String m_lastErrStr;
        ByteArray m_readBuffer;
        std::size_t m_maxReadBufferBytes = 16u * 1024u * 1024u;
        CancelToken m_cancelToken = CancelToken::none();
    };

    class LocalServer
    {
    public:
        LocalServer()
        {
            LocalDetail::ensureSigpipeIgnored();
        }

        LocalServer(const LocalServer&) = delete;
        LocalServer& operator=(const LocalServer&) = delete;

        ~LocalServer()
        {
            close();
        }

        bool listen(String name, int backlog = 64);

        bool isListening() const noexcept
        {
            return m_listening;
        }

        void close() noexcept;

        String serverName() const
        {
            return m_serverName;
        }

        String fullServerName() const
        {
            return m_fullServerName;
        }

        LocalSocket::LocalSocketError serverError() const noexcept
        {
            return m_lastErr;
        }

        String errorString() const
        {
            return m_lastErrStr;
        }

        void setCancelToken(CancelToken token) noexcept
        {
            m_cancelToken = std::move(token);
        }

        CancelToken cancelToken() const noexcept
        {
            return m_cancelToken;
        }

        bool isCanceled() const noexcept
        {
            return m_cancelToken.isCanceled();
        }

        bool hasPendingConnections();
        bool waitForNewConnection(int msecs = 3000, bool* timedOut = nullptr);
        std::unique_ptr<LocalSocket> nextPendingConnection();

        static bool removeServer(StringView name);

    private:
        void setError(LocalSocket::LocalSocketError err, const String& msg)
        {
            m_lastErr = err;
            m_lastErrStr = msg;
        }
#ifdef _WIN32
        HANDLE createPipeInstance(bool firstInstance);
        HANDLE m_pendingPipe = INVALID_HANDLE_VALUE;
#else
        int m_listenFd = -1;
#endif
        bool m_listening = false;
        String m_serverName;
        String m_fullServerName;
        LocalSocket::LocalSocketError m_lastErr = LocalSocket::UnknownSocketError;
        String m_lastErrStr;
        CancelToken m_cancelToken = CancelToken::none();
    };

    inline void LocalSocket::abort() noexcept
    {
        if (m_handle != LocalDetail::kInvalidLocalHandle)
        {
#ifdef _WIN32
            ::CloseHandle(m_handle);
#else
            ::close(m_handle);
#endif
            m_handle = LocalDetail::kInvalidLocalHandle;
        }
        m_state = UnconnectedState;
        m_readBuffer.clear();
    }

    inline void LocalSocket::configureNonBlocking() noexcept
    {
        if (m_handle == LocalDetail::kInvalidLocalHandle)
            return;
#ifdef _WIN32
        DWORD mode = PIPE_READMODE_BYTE | PIPE_NOWAIT;
        ::SetNamedPipeHandleState(m_handle, &mode, nullptr, nullptr);
#else
        const int fdFlags = ::fcntl(m_handle, F_GETFD, 0);
        if (fdFlags >= 0)
            ::fcntl(m_handle, F_SETFD, fdFlags | FD_CLOEXEC);
        const int flFlags = ::fcntl(m_handle, F_GETFL, 0);
        if (flFlags >= 0)
            ::fcntl(m_handle, F_SETFL, flFlags | O_NONBLOCK);
#endif
    }

    inline bool LocalSocket::connectToServer(String name, int timeoutMs)
    {
        abort();
        if (isCanceled())
        {
            setError(OperationError, "Local socket connection canceled");
            return false;
        }
        m_serverName = std::move(name);
        m_fullServerName = LocalDetail::resolveFullServerName(m_serverName);
        if (m_fullServerName.isEmpty())
        {
            setError(ServerNotFoundError, "Invalid LocalSocket server name");
            return false;
        }

        m_state = ConnectingState;
#ifdef _WIN32
        const std::wstring wPipe = LocalDetail::utf8ToWide(m_fullServerName);
        ElapsedTimer timer;
        timer.start();
        while (true)
        {
            HANDLE h = ::CreateFileW(
                wPipe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr
            );
            if (h != INVALID_HANDLE_VALUE)
            {
                m_handle = h;
                configureNonBlocking();
                m_state = ConnectedState;
                return true;
            }
            const DWORD err = ::GetLastError();
            if (err == ERROR_PIPE_BUSY)
            {
                const int rem = (timeoutMs < 0) ? 5000
                                                : static_cast<int>(std::max<int64>(0, timeoutMs - timer.elapsed()));
                if (rem <= 0 || !::WaitNamedPipeW(wPipe.c_str(), static_cast<DWORD>(rem)))
                {
                    m_state = UnconnectedState;
                    setError(SocketTimeoutError, "Timed out waiting for named pipe");
                    return false;
                }
                continue;
            }
            m_state = UnconnectedState;
            setError(
                err == ERROR_ACCESS_DENIED ? SocketAccessError : ConnectionRefusedError,
                "Failed to connect to named pipe"
            );
            return false;
        }
#else
        const String path = m_fullServerName;
        if (path.size() >= sizeof(sockaddr_un::sun_path))
        {
            m_state = UnconnectedState;
            setError(UnsupportedSocketOperationError, "Unix domain socket path too long");
            return false;
        }

        const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0)
        {
            m_state = UnconnectedState;
            setError(SocketResourceError, std::strerror(errno));
            return false;
        }

        m_handle = fd;
        configureNonBlocking();

        struct sockaddr_un addr
        {
        };

        addr.sun_family = AF_UNIX;
        std::memcpy(addr.sun_path, path.data(), path.size());

        const int rc = ::connect(fd, reinterpret_cast<const struct sockaddr*>(&addr), sizeof(addr));
        if (rc == 0)
        {
            m_state = ConnectedState;
            return true;
        }
        if (errno != EINPROGRESS && errno != EWOULDBLOCK)
        {
            const int err = errno;
            abort();
            setError((err == EACCES || err == EPERM) ? SocketAccessError : ConnectionRefusedError, std::strerror(err));
            return false;
        }

        struct pollfd pfd
        {
        };

        pfd.fd = fd;
        pfd.events = POLLOUT;
        ElapsedTimer connTimer;
        connTimer.start();
        int prc = 0;
        while (true)
        {
            if (isCanceled())
            {
                abort();
                setError(OperationError, "Local socket connection canceled");
                return false;
            }
            int remaining = timeoutMs;
            if (timeoutMs >= 0)
            {
                const auto elapsed = connTimer.elapsed();
                remaining = elapsed >= timeoutMs ? 0 : static_cast<int>(timeoutMs - elapsed);
            }
            const int waitMs = m_cancelToken.isValid()
                                   ? (remaining < 0 ? 15 : std::min(remaining, 15))
                                   : remaining;
            prc = ::poll(&pfd, 1, waitMs);
            if (prc > 0)
                break;
            if (prc == 0)
            {
                if (isCanceled())
                {
                    abort();
                    setError(OperationError, "Local socket connection canceled");
                    return false;
                }
                if (m_cancelToken.isValid() && (timeoutMs < 0 || connTimer.elapsed() < timeoutMs))
                    continue;
                break;
            }
            if (errno != EINTR)
                break;
        }
        if (prc <= 0)
        {
            abort();
            setError(
                prc == 0 ? SocketTimeoutError : ConnectionError,
                prc == 0 ? "Timed out connecting to local socket" : std::strerror(errno)
            );
            return false;
        }

        int soErr = 0;
        socklen_t len = sizeof(soErr);
        if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &soErr, &len) != 0 || soErr != 0)
        {
            abort();
            setError(ConnectionRefusedError, soErr != 0 ? std::strerror(soErr) : "Local socket connect failed");
            return false;
        }

        m_state = ConnectedState;
        return true;
#endif
    }

    inline void LocalSocket::pumpIncoming()
    {
        if (m_handle == LocalDetail::kInvalidLocalHandle)
            return;
        if (m_readBuffer.size() >= m_maxReadBufferBytes)
            return;

        char chunk[8192];
        while (m_readBuffer.size() < m_maxReadBufferBytes)
        {
            const std::size_t maxChunk = std::min<std::size_t>(
                sizeof(chunk), m_maxReadBufferBytes - m_readBuffer.size()
            );
#ifdef _WIN32
            DWORD avail = 0;
            if (!::PeekNamedPipe(m_handle, nullptr, 0, nullptr, &avail, nullptr))
            {
                const DWORD err = ::GetLastError();
                if (err == ERROR_BROKEN_PIPE || err == ERROR_PIPE_NOT_CONNECTED)
                {
                    m_state = UnconnectedState;
                    setError(PeerClosedError, "Named pipe closed by peer");
                }
                break;
            }
            if (avail == 0)
                break;
            DWORD bytesRead = 0;
            if (!::ReadFile(
                    m_handle,
                    chunk,
                    static_cast<DWORD>(std::min<DWORD>(avail, static_cast<DWORD>(maxChunk))),
                    &bytesRead,
                    nullptr
                ) ||
                bytesRead == 0)
                break;
            m_readBuffer.append(chunk, bytesRead);
#else
            const ssize_t n = ::recv(m_handle, chunk, maxChunk, 0);
            if (n > 0)
            {
                m_readBuffer.append(chunk, static_cast<std::size_t>(n));
                continue;
            }
            if (n == 0)
            {
                m_state = UnconnectedState;
                setError(PeerClosedError, "Local socket closed by peer");
                break;
            }
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            m_state = UnconnectedState;
            setError(ConnectionError, std::strerror(errno));
            break;
#endif
        }
    }

    inline bool LocalSocket::waitForReadyRead(int msecs)
    {
        pumpIncoming();
        if (!m_readBuffer.isEmpty())
            return true;
        if (m_handle == LocalDetail::kInvalidLocalHandle || m_state != ConnectedState)
            return false;

#ifdef _WIN32
        if (isCanceled())
        {
            setError(OperationError, "Local socket read canceled");
            return false;
        }
        ElapsedTimer timer;
        timer.start();
        int sleepUs = 100;
        while (true)
        {
            if (isCanceled())
            {
                setError(OperationError, "Local socket read canceled");
                return false;
            }
            pumpIncoming();
            if (!m_readBuffer.isEmpty())
                return true;
            if (m_state != ConnectedState)
                return false;
            if (msecs >= 0 && timer.hasExpired(msecs))
            {
                setError(SocketTimeoutError, "Timed out waiting for local socket data");
                return false;
            }
            Thread::usleep(sleepUs);
            sleepUs = (std::min)(sleepUs * 2, 2000);
        }
#else
        if (isCanceled())
        {
            setError(OperationError, "Local socket read canceled");
            return false;
        }

        struct pollfd pfd
        {
        };

        pfd.fd = m_handle;
        pfd.events = POLLIN;
        ElapsedTimer readTimer;
        readTimer.start();
        while (true)
        {
            if (isCanceled())
            {
                setError(OperationError, "Local socket read canceled");
                return false;
            }
            int remaining = msecs;
            if (msecs >= 0)
            {
                const auto elapsed = readTimer.elapsed();
                remaining = elapsed >= msecs ? 0 : static_cast<int>(msecs - elapsed);
            }
            const int waitMs = m_cancelToken.isValid()
                                   ? (remaining < 0 ? 15 : std::min(remaining, 15))
                                   : remaining;

            const int rc = ::poll(&pfd, 1, waitMs);
            if (rc > 0)
            {
                pumpIncoming();
                return !m_readBuffer.isEmpty();
            }
            if (rc == 0)
            {
                if (isCanceled())
                {
                    setError(OperationError, "Local socket read canceled");
                    return false;
                }
                if (m_cancelToken.isValid() && (msecs < 0 || readTimer.elapsed() < msecs))
                    continue;
                setError(SocketTimeoutError, "Timed out waiting for local socket data");
                return false;
            }
            if (errno != EINTR)
            {
                setError(ConnectionError, std::strerror(errno));
                return false;
            }
        }
#endif
    }

    inline int64 LocalSocket::write(const void* data, sizetype len)
    {
        if (len == 0)
            return 0;
        if (!data || m_handle == LocalDetail::kInvalidLocalHandle || m_state != ConnectedState)
        {
            setError(OperationError, "LocalSocket is not connected");
            return -1;
        }
#ifdef _WIN32
        const auto* ptr = static_cast<const char*>(data);
        sizetype sent = 0;
        ElapsedTimer writeTimer;
        writeTimer.start();
        while (sent < len)
        {
            const sizetype remaining = len - sent;
            const DWORD toWrite = static_cast<DWORD>(remaining > 16384 ? 16384 : remaining);
            DWORD written = 0;
            if (::WriteFile(m_handle, ptr + sent, toWrite, &written, nullptr))
            {
                if (written > 0)
                {
                    sent += static_cast<sizetype>(written);
                    writeTimer.restart();
                    continue;
                }
                if (writeTimer.elapsed() < 2000)
                {
                    ::Sleep(1);
                    continue;
                }
                setError(SocketTimeoutError, "Timed out writing to named pipe");
                return (sent > 0) ? static_cast<int64>(sent) : -1;
            }
            const DWORD err = ::GetLastError();
            if (err == ERROR_NO_DATA && writeTimer.elapsed() < 2000)
            {
                ::Sleep(1);
                continue;
            }
            setError(ConnectionError, "Failed writing to named pipe");
            return (sent > 0) ? static_cast<int64>(sent) : -1;
        }
        return static_cast<int64>(sent);
#else
        const auto* ptr = static_cast<const char*>(data);
        sizetype sent = 0;
        while (sent < len)
        {
            const ssize_t n = ::send(m_handle, ptr + sent, len - sent, 0);
            if (n > 0)
            {
                sent += static_cast<sizetype>(n);
                continue;
            }
            if (n < 0 && errno == EINTR)
                continue;
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            {
                struct pollfd pfd
                {
                    m_handle, POLLOUT, 0
                };

                if (::poll(&pfd, 1, 2000) > 0)
                    continue;
            }
            setError(ConnectionError, std::strerror(errno));
            return (sent > 0) ? static_cast<int64>(sent) : -1;
        }
        return static_cast<int64>(sent);
#endif
    }

    inline ByteArray LocalSocket::read(sizetype maxSize)
    {
        pumpIncoming();
        if (m_readBuffer.isEmpty() || maxSize == 0)
            return {};
        const sizetype take = std::min(maxSize, m_readBuffer.size());
        ByteArray out = m_readBuffer.left(take);
        m_readBuffer = m_readBuffer.mid(take);
        return out;
    }

    inline ByteArray LocalSocket::read(sizetype maxSize, int timeoutMs)
    {
        pumpIncoming();
        if (m_readBuffer.isEmpty() && timeoutMs > 0)
            waitForReadyRead(timeoutMs);
        return read(maxSize);
    }

    inline ByteArray LocalSocket::readAll()
    {
        pumpIncoming();
        ByteArray out = std::move(m_readBuffer);
        m_readBuffer.clear();
        return out;
    }

    inline ByteArray LocalSocket::readLine(sizetype maxSize)
    {
        pumpIncoming();
        if (m_readBuffer.isEmpty() || maxSize == 0)
            return {};
        const sizetype nlPos = m_readBuffer.indexOf('\n');
        const sizetype take = (nlPos != ByteArray::npos) ? std::min(nlPos + 1, maxSize)
                                                         : std::min(m_readBuffer.size(), maxSize);
        ByteArray out = m_readBuffer.left(take);
        m_readBuffer = m_readBuffer.mid(take);
        return out;
    }

    inline ByteArray LocalSocket::readLine(sizetype maxSize, int timeoutMs)
    {
        if (maxSize == 0)
            return {};
        ElapsedTimer timer;
        timer.start();
        while (true)
        {
            pumpIncoming();
            if (m_readBuffer.contains('\n') || m_readBuffer.size() >= maxSize)
                return readLine(maxSize);
            if (timeoutMs <= 0)
                return readLine(maxSize);
            if (timer.hasExpired(timeoutMs))
                return readLine(maxSize);
            const int rem = static_cast<int>(timeoutMs - timer.elapsed());
            if (!waitForReadyRead(std::max(1, rem)))
                return readLine(maxSize);
        }
    }

#ifdef _WIN32
    inline HANDLE LocalServer::createPipeInstance(bool firstInstance)
    {
        const std::wstring wPipe = LocalDetail::utf8ToWide(m_fullServerName);
        DWORD openMode = PIPE_ACCESS_DUPLEX | (firstInstance ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0);
        return ::CreateNamedPipeW(
            wPipe.c_str(),
            openMode,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_NOWAIT,
            PIPE_UNLIMITED_INSTANCES,
            65536,
            65536,
            0,
            nullptr
        );
    }

    inline bool LocalServer::listen(String name, int)
    {
        close();
        m_serverName = std::move(name);
        m_fullServerName = LocalDetail::resolveFullServerName(m_serverName);
        if (m_fullServerName.isEmpty())
        {
            setError(LocalSocket::ServerNotFoundError, "Invalid LocalServer name");
            return false;
        }
        m_pendingPipe = createPipeInstance(true);
        if (m_pendingPipe == INVALID_HANDLE_VALUE)
        {
            setError(LocalSocket::SocketAccessError, "Failed to create named pipe");
            return false;
        }
        m_listening = true;
        return true;
    }

    inline void LocalServer::close() noexcept
    {
        if (m_pendingPipe != INVALID_HANDLE_VALUE)
        {
            ::CloseHandle(m_pendingPipe);
            m_pendingPipe = INVALID_HANDLE_VALUE;
        }
        m_listening = false;
    }

    inline bool LocalServer::hasPendingConnections()
    {
        if (!m_listening || m_pendingPipe == INVALID_HANDLE_VALUE)
            return false;
        if (::ConnectNamedPipe(m_pendingPipe, nullptr))
            return true;
        const DWORD err = ::GetLastError();
        return err == ERROR_PIPE_CONNECTED;
    }

    inline bool LocalServer::waitForNewConnection(int msecs, bool* timedOut)
    {
        if (timedOut)
            *timedOut = false;
        if (isCanceled())
        {
            setError(LocalSocket::OperationError, "Local server wait canceled");
            return false;
        }
        if (!m_listening)
            return false;
        ElapsedTimer timer;
        timer.start();
        int sleepUs = 100;
        while (true)
        {
            if (isCanceled())
            {
                setError(LocalSocket::OperationError, "Local server wait canceled");
                return false;
            }
            if (hasPendingConnections())
                return true;
            if (msecs >= 0 && timer.hasExpired(msecs))
            {
                if (timedOut)
                    *timedOut = true;
                return false;
            }
            Thread::usleep(sleepUs);
            sleepUs = (std::min)(sleepUs * 2, 2000);
        }
    }

    inline std::unique_ptr<LocalSocket> LocalServer::nextPendingConnection()
    {
        if (!hasPendingConnections())
            return nullptr;
        HANDLE connected = m_pendingPipe;
        m_pendingPipe = createPipeInstance(false);
        return std::make_unique<LocalSocket>(connected, m_serverName, m_fullServerName);
    }

    inline bool LocalServer::removeServer(StringView name)
    {
        const String trimmed = name.trimmed();
        if (trimmed.isEmpty())
            return false;
        const String fullPipe = LocalDetail::resolveFullServerName(trimmed);
        const std::wstring wPipe = LocalDetail::utf8ToWide(fullPipe);
        if (::WaitNamedPipeW(wPipe.c_str(), 1) != 0)
            return true;
        return ::GetLastError() == ERROR_PIPE_BUSY;
    }
#else
    inline bool LocalServer::listen(String name, int backlog)
    {
        close();
        m_serverName = std::move(name);
        m_fullServerName = LocalDetail::resolveFullServerName(m_serverName);
        if (m_fullServerName.isEmpty())
        {
            setError(LocalSocket::ServerNotFoundError, "Invalid LocalServer name");
            return false;
        }

        const String path = m_fullServerName;
        if (path.size() >= sizeof(sockaddr_un::sun_path))
        {
            setError(LocalSocket::UnsupportedSocketOperationError, "Unix domain socket path too long");
            return false;
        }

        struct stat st
        {
        };

        if (::lstat(path.c_str(), &st) == 0)
        {
            if (!S_ISSOCK(st.st_mode))
            {
                setError(LocalSocket::SocketAccessError, "Refusing to unlink non-socket path");
                return false;
            }
            ::unlink(path.c_str());
        }

        const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0)
        {
            setError(LocalSocket::SocketResourceError, std::strerror(errno));
            return false;
        }

        const int fdFlags = ::fcntl(fd, F_GETFD, 0);
        if (fdFlags >= 0)
            ::fcntl(fd, F_SETFD, fdFlags | FD_CLOEXEC);
        const int flFlags = ::fcntl(fd, F_GETFL, 0);
        if (flFlags >= 0)
            ::fcntl(fd, F_SETFL, flFlags | O_NONBLOCK);

        struct sockaddr_un addr
        {
        };

        addr.sun_family = AF_UNIX;
        std::memcpy(addr.sun_path, path.data(), path.size());

        if (::bind(fd, reinterpret_cast<const struct sockaddr*>(&addr), sizeof(addr)) != 0)
        {
            const int err = errno;
            ::close(fd);
            setError(
                (err == EACCES || err == EPERM) ? LocalSocket::SocketAccessError : LocalSocket::ConnectionError,
                std::strerror(err)
            );
            return false;
        }
        ::chmod(path.c_str(), 0600);

        if (::listen(fd, backlog > 0 ? backlog : 64) != 0)
        {
            const int err = errno;
            ::close(fd);
            ::unlink(path.c_str());
            setError(LocalSocket::ConnectionError, std::strerror(err));
            return false;
        }

        m_listenFd = fd;
        m_listening = true;
        return true;
    }

    inline void LocalServer::close() noexcept
    {
        if (m_listenFd >= 0)
        {
            ::close(m_listenFd);
            m_listenFd = -1;
        }
        if (m_listening && !m_fullServerName.isEmpty())
            ::unlink(m_fullServerName.c_str());
        m_listening = false;
    }

    inline bool LocalServer::hasPendingConnections()
    {
        if (!m_listening || m_listenFd < 0)
            return false;

        struct pollfd pfd
        {
            m_listenFd, POLLIN, 0
        };

        return ::poll(&pfd, 1, 0) > 0 && (pfd.revents & POLLIN) != 0;
    }

    inline bool LocalServer::waitForNewConnection(int msecs, bool* timedOut)
    {
        if (timedOut)
            *timedOut = false;
        if (isCanceled())
        {
            setError(LocalSocket::OperationError, "Local server wait canceled");
            return false;
        }
        if (!m_listening || m_listenFd < 0)
            return false;

        struct pollfd pfd
        {
            m_listenFd, POLLIN, 0
        };

        ElapsedTimer timer;
        timer.start();
        while (true)
        {
            if (isCanceled())
            {
                setError(LocalSocket::OperationError, "Local server wait canceled");
                return false;
            }
            int remaining = msecs;
            if (msecs >= 0)
            {
                const auto elapsed = timer.elapsed();
                remaining = elapsed >= msecs ? 0 : static_cast<int>(msecs - elapsed);
            }
            const int waitMs = m_cancelToken.isValid()
                                   ? (remaining < 0 ? 15 : std::min(remaining, 15))
                                   : remaining;

            const int rc = ::poll(&pfd, 1, waitMs);
            if (rc > 0)
                return (pfd.revents & POLLIN) != 0;
            if (rc == 0)
            {
                if (isCanceled())
                {
                    setError(LocalSocket::OperationError, "Local server wait canceled");
                    return false;
                }
                if (m_cancelToken.isValid() && (msecs < 0 || timer.elapsed() < msecs))
                    continue;
                if (timedOut)
                    *timedOut = true;
                return false;
            }
            if (errno != EINTR)
            {
                setError(LocalSocket::ConnectionError, std::strerror(errno));
                return false;
            }
        }
    }

    inline std::unique_ptr<LocalSocket> LocalServer::nextPendingConnection()
    {
        if (!m_listening || m_listenFd < 0)
            return nullptr;
        const int clientFd = ::accept(m_listenFd, nullptr, nullptr);
        if (clientFd < 0)
            return nullptr;
        return std::make_unique<LocalSocket>(clientFd, m_serverName, m_fullServerName);
    }

    inline bool LocalServer::removeServer(StringView name)
    {
        const String full = LocalDetail::resolveFullServerName(name);
        if (full.isEmpty())
            return false;
        return ::unlink(full.c_str()) == 0;
    }
#endif
} // namespace Kite
