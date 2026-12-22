// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "String.h"
#include "TextStream.h"
#include "Thread.h"
#include "Timer.h"

#include <algorithm>
#include <atomic>
#include <chrono>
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
#include <winsock2.h>
#include <ws2tcpip.h>
#ifdef ERROR
#undef ERROR
#endif
#ifdef DELETE
#undef DELETE
#endif
#ifdef _MSC_VER
#pragma comment(lib, "ws2_32.lib")
#endif
#else
#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace Kite
{
    namespace Detail
    {
        inline void ensureNetworkInitialized() noexcept
        {
#ifdef _WIN32
            static const bool initialized = []() noexcept
            {
                WSADATA wsaData{};
                return WSAStartup(MAKEWORD(2, 2), &wsaData) == 0;
            }();
            (void)initialized;
#else
            static const bool initialized = []() noexcept
            {
#ifdef SIGPIPE
                std::signal(SIGPIPE, SIG_IGN);
#endif
                return true;
            }();
            (void)initialized;
#endif
        }
    } // namespace Detail

    class HostAddress
    {
    public:
        enum SpecialAddress
        {
            Null = 0,
            Broadcast,
            LocalHost,
            LocalHostIPv6,
            Any,
            AnyIPv4,
            AnyIPv6
        };

        enum NetworkLayerProtocol
        {
            UnknownNetworkLayerProtocol = -1,
            IPv4Protocol = 0,
            IPv6Protocol = 1,
            AnyIPProtocol = 2
        };

        HostAddress() = default;

        HostAddress(SpecialAddress address)
        {
            setAddress(address);
        }

        explicit HostAddress(uint32 ip4Addr)
        {
            setAddress(ip4Addr);
        }

        explicit HostAddress(StringView address)
        {
            setAddress(address);
        }

        explicit HostAddress(const char* address)
        {
            setAddress(address ? StringView(address) : StringView{});
        }

        void clear() noexcept
        {
            proto = UnknownNetworkLayerProtocol;
            ipv4 = 0;
            ipv6Bytes.fill(0);
        }

        void setAddress(SpecialAddress address) noexcept
        {
            clear();
            switch (address)
            {
                case Null: break;
                case Broadcast:
                    proto = IPv4Protocol;
                    ipv4 = 0xFFFFFFFFu;
                    break;
                case LocalHost:
                    proto = IPv4Protocol;
                    ipv4 = 0x7F000001u; // 127.0.0.1
                    break;
                case LocalHostIPv6:
                    proto = IPv6Protocol;
                    ipv6Bytes.back() = 1; // ::1
                    break;
                case AnyIPv4:
                    proto = IPv4Protocol;
                    ipv4 = 0x00000000u;
                    break;
                case AnyIPv6: proto = IPv6Protocol; break;
                case Any:
                    proto = AnyIPProtocol;
                    ipv4 = 0x00000000u;
                    break;
            }
        }

        void setAddress(uint32 ip4Addr) noexcept
        {
            clear();
            proto = IPv4Protocol;
            ipv4 = ip4Addr;
        }

        bool setAddress(StringView address)
        {
            Detail::ensureNetworkInitialized();
            clear();

            const String raw(address.trimmed());
            if (raw.isEmpty())
                return false;

            struct in_addr addr4
            {
            };

            if (::inet_pton(AF_INET, raw.c_str(), &addr4) == 1)
            {
                proto = IPv4Protocol;
                ipv4 = ntohl(addr4.s_addr);
                return true;
            }

            struct in6_addr addr6
            {
            };

            if (::inet_pton(AF_INET6, raw.c_str(), &addr6) == 1)
            {
                proto = IPv6Protocol;
                std::memcpy(ipv6Bytes.data(), &addr6, ipv6Bytes.size());
                return true;
            }

            return false;
        }

        bool isNull() const noexcept
        {
            return proto == UnknownNetworkLayerProtocol;
        }

        NetworkLayerProtocol protocol() const noexcept
        {
            return proto;
        }

        uint32 toIPv4Address() const noexcept
        {
            return ipv4;
        }

        bool isLoopback() const noexcept
        {
            if (proto == IPv4Protocol)
                return (ipv4 & 0xFF000000u) == 0x7F000000u;
            if (proto == IPv6Protocol)
            {
                for (std::size_t i = 0; i < 15; ++i)
                    if (ipv6Bytes.at(i) != 0)
                        return false;
                return ipv6Bytes.back() == 1;
            }
            return false;
        }

        bool isMulticast() const noexcept
        {
            if (proto == IPv4Protocol)
                return (ipv4 & 0xF0000000u) == 0xE0000000u; // 224.0.0.0/4
            if (proto == IPv6Protocol)
                return ipv6Bytes.at(0) == 0xFFu; // ff00::/8
            return false;
        }

        bool isLinkLocal() const noexcept
        {
            if (proto == IPv4Protocol)
                return (ipv4 & 0xFFFF0000u) == 0xA9FE0000u; // 169.254.0.0/16
            if (proto == IPv6Protocol)
                return ipv6Bytes.at(0) == 0xFEu && (ipv6Bytes.at(1) & 0xC0u) == 0x80u; // fe80::/10
            return false;
        }

        bool isGlobal() const noexcept
        {
            if (isNull() || proto == AnyIPProtocol || isLoopback() || isMulticast() || isLinkLocal())
                return false;
            if (proto == IPv4Protocol)
                return ipv4 != 0u && ipv4 != 0xFFFFFFFFu;
            if (proto == IPv6Protocol)
            {
                bool allZero = true;
                for (uint8 b : ipv6Bytes)
                {
                    if (b != 0)
                    {
                        allZero = false;
                        break;
                    }
                }
                return !allZero;
            }
            return false;
        }

        String toString() const
        {
            Detail::ensureNetworkInitialized();
            if (proto == IPv4Protocol || proto == AnyIPProtocol)
            {
                struct in_addr addr4
                {
                };

                addr4.s_addr = htonl(ipv4);
                char buf[INET_ADDRSTRLEN]{};
                if (::inet_ntop(AF_INET, &addr4, buf, sizeof(buf)) != nullptr)
                    return String(buf);
            }
            else if (proto == IPv6Protocol)
            {
                struct in6_addr addr6
                {
                };

                std::memcpy(&addr6, ipv6Bytes.data(), ipv6Bytes.size());
                char buf[INET6_ADDRSTRLEN]{};
                if (::inet_ntop(AF_INET6, &addr6, buf, sizeof(buf)) != nullptr)
                    return String(buf);
            }
            return {};
        }

        bool operator==(const HostAddress& other) const noexcept
        {
            if (proto != other.proto)
                return false;
            if (proto == IPv4Protocol || proto == AnyIPProtocol)
                return ipv4 == other.ipv4;
            if (proto == IPv6Protocol)
                return ipv6Bytes == other.ipv6Bytes;
            return true;
        }

        bool operator!=(const HostAddress& other) const noexcept
        {
            return !(*this == other);
        }

    private:
        NetworkLayerProtocol proto = UnknownNetworkLayerProtocol;
        uint32 ipv4 = 0;
        Array<uint8, 16> ipv6Bytes{};
    };

    namespace Detail
    {
#ifdef _WIN32
        using SocketHandle = SOCKET;
        constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
#else
        using SocketHandle = int;
        constexpr SocketHandle kInvalidSocket = -1;
#endif

        inline void closeSocket(SocketHandle sock) noexcept
        {
            if (sock == kInvalidSocket)
                return;
#ifdef _WIN32
            ::shutdown(sock, SD_SEND);
            ::closesocket(sock);
#else
            ::close(sock);
#endif
        }

        inline void setSocketCloseOnExec(SocketHandle sock) noexcept
        {
            if (sock == kInvalidSocket)
                return;
#ifdef _WIN32
            ::SetHandleInformation(reinterpret_cast<HANDLE>(sock), HANDLE_FLAG_INHERIT, 0);
#else
            const int flags = ::fcntl(sock, F_GETFD, 0);
            if (flags >= 0)
                ::fcntl(sock, F_SETFD, flags | FD_CLOEXEC);
#endif
        }

        inline bool setSocketNonBlocking(SocketHandle sock, bool nonBlocking) noexcept
        {
            if (sock == kInvalidSocket)
                return false;
#ifdef _WIN32
            u_long mode = nonBlocking ? 1u : 0u;
            return ioctlsocket(sock, FIONBIO, &mode) == 0;
#else
            const int flags = ::fcntl(sock, F_GETFL, 0);
            if (flags < 0)
                return false;
            const int newFlags = nonBlocking ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK);
            return ::fcntl(sock, F_SETFL, newFlags) == 0;
#endif
        }

        inline HostAddress addressFromSockaddr(const struct sockaddr* sa)
        {
            if (!sa)
                return {};
            if (sa->sa_family == AF_INET)
            {
                const auto* sin = reinterpret_cast<const struct sockaddr_in*>(sa);
                return HostAddress(ntohl(sin->sin_addr.s_addr));
            }
            if (sa->sa_family == AF_INET6)
            {
                char buf[INET6_ADDRSTRLEN]{};
                const auto* sin6 = reinterpret_cast<const struct sockaddr_in6*>(sa);
                if (::inet_ntop(AF_INET6, &sin6->sin6_addr, buf, sizeof(buf)) != nullptr)
                    return HostAddress(String(buf));
            }
            return {};
        }

        inline uint16 portFromSockaddr(const struct sockaddr* sa) noexcept
        {
            if (!sa)
                return 0;
            if (sa->sa_family == AF_INET)
                return ntohs(reinterpret_cast<const struct sockaddr_in*>(sa)->sin_port);
            if (sa->sa_family == AF_INET6)
                return ntohs(reinterpret_cast<const struct sockaddr_in6*>(sa)->sin6_port);
            return 0;
        }
    } // namespace Detail

    /// @brief Cross-platform IPv4/IPv6 TCP client socket with CancelToken support.
    ///
    /// @code
    /// TcpSocket sock;
    /// if (sock.connectToHost("localhost", 9000, 2000))
    ///     sock.writeLine("PING");
    /// @endcode
    class TcpSocket
    {
    public:
        enum SocketState
        {
            UnconnectedState = 0,
            HostLookupState,
            ConnectingState,
            ConnectedState,
            ClosingState
        };

        enum SocketError
        {
            UnknownSocketError = -1,
            ConnectionRefusedError = 0,
            RemoteHostClosedError,
            HostNotFoundError,
            SocketAccessError,
            SocketResourceError,
            SocketTimeoutError,
            NetworkError,
            AddressInUseError,
            SocketAddressNotAvailableError,
            UnsupportedSocketOperationError,
            OperationError,
            SslHandshakeError
        };

        TcpSocket()
        {
            Detail::ensureNetworkInitialized();
        }

        static TextStream connectStream(StringView hostName, uint16 port, int timeoutMs = 5000);
        static TextStream connectStream(const HostAddress& address, uint16 port, int timeoutMs = 5000);

        template <typename... Opts>
            requires(sizeof...(Opts) > 0 && (!std::is_integral_v<std::remove_cvref_t<Opts>> && ...))
        static TextStream connectStream(StringView hostName, uint16 port, Opts&&... opts);

        template <typename... Opts>
            requires(sizeof...(Opts) > 0 && (!std::is_integral_v<std::remove_cvref_t<Opts>> && ...))
        static TextStream connectStream(const HostAddress& address, uint16 port, Opts&&... opts);

        explicit TcpSocket(Detail::SocketHandle existingDescriptor)
            : sock(existingDescriptor),
              currentState(existingDescriptor != Detail::kInvalidSocket ? ConnectedState : UnconnectedState)
        {
            Detail::ensureNetworkInitialized();
            if (existingDescriptor != Detail::kInvalidSocket)
                Detail::setSocketNonBlocking(existingDescriptor, true);
        }

        TcpSocket(const TcpSocket&) = delete;
        TcpSocket& operator=(const TcpSocket&) = delete;

        TcpSocket(TcpSocket&& other) noexcept
            : sock(other.sock.exchange(Detail::kInvalidSocket)),
              currentState(other.currentState.exchange(UnconnectedState)), lastErr(other.lastErr.load()),
              lastErrMsg(other.lastErrMsg.exchange(nullptr)),
              maxReadBufferBytes(other.maxReadBufferBytes.load()),
              cancelTokenState(std::move(other.cancelTokenState))
        {
            MutexLocker lock(other.bufferMutex);
            readBuffer = std::move(other.readBuffer);
        }

        TcpSocket& operator=(TcpSocket&& other) noexcept
        {
            if (this != &other)
            {
                abort();
                sock.store(other.sock.exchange(Detail::kInvalidSocket));
                currentState.store(other.currentState.exchange(UnconnectedState));
                lastErr.store(other.lastErr.load());
                lastErrMsg.store(other.lastErrMsg.exchange(nullptr));
                maxReadBufferBytes.store(other.maxReadBufferBytes.load());
                cancelTokenState = std::move(other.cancelTokenState);
                ByteArray movedBuf;
                {
                    MutexLocker otherLock(other.bufferMutex);
                    movedBuf = std::move(other.readBuffer);
                }
                MutexLocker selfLock(bufferMutex);
                readBuffer = std::move(movedBuf);
            }
            return *this;
        }

        virtual ~TcpSocket()
        {
            abort();
        }

        SocketState state() const noexcept
        {
            return currentState.load();
        }

        bool isValid() const noexcept
        {
            return sock.load() != Detail::kInvalidSocket;
        }

        bool isOpen() const noexcept
        {
            return sock.load() != Detail::kInvalidSocket && currentState.load() == ConnectedState;
        }

        SocketError error() const noexcept
        {
            return lastErr.load();
        }

        String errorString() const
        {
            const char* msg = lastErrMsg.load();
            return msg ? String(msg) : String();
        }

        virtual bool isEncrypted() const noexcept
        {
            return false;
        }

        void setReadBufferSize(std::size_t maxBytes) noexcept
        {
            maxReadBufferBytes.store(maxBytes);
        }

        std::size_t readBufferSize() const noexcept
        {
            return maxReadBufferBytes.load();
        }

        void setCancelToken(CancelToken token) noexcept
        {
            cancelTokenState = std::move(token);
        }

        CancelToken cancelToken() const noexcept
        {
            return cancelTokenState;
        }

        bool isCanceled() const noexcept
        {
            return cancelTokenState.isCanceled();
        }

        virtual void abort() noexcept
        {
            const Detail::SocketHandle oldSock = sock.exchange(Detail::kInvalidSocket);
            currentState.store(UnconnectedState);
            closeOrDeferSocket(oldSock);
            MutexLocker lock(bufferMutex);
            readBuffer.clear();
        }

        virtual void disconnectFromHost() noexcept
        {
            const Detail::SocketHandle currentSock = sock.load();
            if (currentSock != Detail::kInvalidSocket)
            {
                currentState.store(ClosingState);
#ifdef _WIN32
                shutdown(currentSock, SD_SEND);
#else
                ::shutdown(currentSock, SHUT_WR);
#endif
            }
            abort();
        }

        void close() noexcept
        {
            disconnectFromHost();
        }

        HostAddress localAddress() const
        {
            const Detail::SocketHandle currentSock = sock.load();
            if (currentSock == Detail::kInvalidSocket)
                return {};

            struct sockaddr_storage ss
            {
            };

            socklen_t len = sizeof(ss);
            if (::getsockname(currentSock, reinterpret_cast<struct sockaddr*>(&ss), &len) != 0)
                return {};
            return Detail::addressFromSockaddr(reinterpret_cast<const struct sockaddr*>(&ss));
        }

        uint16 localPort() const noexcept
        {
            const Detail::SocketHandle currentSock = sock.load();
            if (currentSock == Detail::kInvalidSocket)
                return 0;

            struct sockaddr_storage ss
            {
            };

            socklen_t len = sizeof(ss);
            if (::getsockname(currentSock, reinterpret_cast<struct sockaddr*>(&ss), &len) != 0)
                return 0;
            return Detail::portFromSockaddr(reinterpret_cast<const struct sockaddr*>(&ss));
        }

        HostAddress peerAddress() const
        {
            const Detail::SocketHandle currentSock = sock.load();
            if (currentSock == Detail::kInvalidSocket)
                return {};

            struct sockaddr_storage ss
            {
            };

            socklen_t len = sizeof(ss);
            if (::getpeername(currentSock, reinterpret_cast<struct sockaddr*>(&ss), &len) != 0)
                return {};
            return Detail::addressFromSockaddr(reinterpret_cast<const struct sockaddr*>(&ss));
        }

        uint16 peerPort() const noexcept
        {
            const Detail::SocketHandle currentSock = sock.load();
            if (currentSock == Detail::kInvalidSocket)
                return 0;

            struct sockaddr_storage ss
            {
            };

            socklen_t len = sizeof(ss);
            if (::getpeername(currentSock, reinterpret_cast<struct sockaddr*>(&ss), &len) != 0)
                return 0;
            return Detail::portFromSockaddr(reinterpret_cast<const struct sockaddr*>(&ss));
        }

        Detail::SocketHandle releaseSocketDescriptor() noexcept
        {
            currentState.store(UnconnectedState);
            {
                MutexLocker lock(bufferMutex);
                readBuffer.clear();
            }
            return sock.exchange(Detail::kInvalidSocket);
        }

        bool connectToHost(StringView hostName, uint16 port, int timeoutMs = 5000)
        {
            Detail::ensureNetworkInitialized();
            abort();

            const StringView trimmedHost = hostName.trimmed();
            if (trimmedHost.isEmpty() || port == 0)
            {
                setError(HostNotFoundError, "Empty host name or invalid port");
                return false;
            }
            const String host(trimmedHost);

            currentState.store(HostLookupState);

            struct addrinfo hints
            {
            };

            hints.ai_family = AF_UNSPEC;
            hints.ai_socktype = SOCK_STREAM;
            hints.ai_protocol = IPPROTO_TCP;
            if (HostAddress(host).protocol() != HostAddress::UnknownNetworkLayerProtocol)
                hints.ai_flags |= AI_NUMERICHOST;

            struct addrinfo* res = nullptr;
            const String portStr = String::number(port);
            if (::getaddrinfo(host.c_str(), portStr.c_str(), &hints, &res) != 0 || !res)
            {
                currentState.store(UnconnectedState);
                setError(HostNotFoundError, "Host not found");
                return false;
            }

            bool connected = false;
            bool canceledDuringConnect = isCanceled();
            // Prefer IPv4 (AF_INET) candidates before IPv6 (AF_INET6) so dual-stack hostnames
            // like "localhost" connect immediately to 127.0.0.1 servers on Windows without waiting
            // ~2s for ::1 SYN-RST timeout first.
            for (int familyPass = 0; familyPass < 2 && !connected && !canceledDuringConnect; ++familyPass)
            {
                for (struct addrinfo* ptr = res; ptr != nullptr && !canceledDuringConnect; ptr = ptr->ai_next)
                {
                    if ((familyPass == 0 && ptr->ai_family != AF_INET) ||
                        (familyPass == 1 && ptr->ai_family == AF_INET))
                    {
                        continue;
                    }

                    Detail::SocketHandle candidate = ::socket(ptr->ai_family, ptr->ai_socktype, ptr->ai_protocol);
                    if (candidate == Detail::kInvalidSocket)
                        continue;

                    Detail::setSocketCloseOnExec(candidate);
                    Detail::setSocketNonBlocking(candidate, true);
                    currentState.store(ConnectingState);

                    const int rc = ::connect(candidate, ptr->ai_addr, static_cast<socklen_t>(ptr->ai_addrlen));
                    if (rc == 0)
                    {
                        sock.store(candidate);
                        connected = true;
                        break;
                    }

#ifdef _WIN32
                    const int err = WSAGetLastError();
                    const bool inProgress = (err == WSAEWOULDBLOCK || err == WSAEINPROGRESS);
#else
                    const int inProgress = (errno == EINPROGRESS || errno == EWOULDBLOCK);
#endif
                    if (inProgress &&
                        waitSocketEventCancelable(candidate, true, timeoutMs, cancelTokenState, canceledDuringConnect))
                    {
                        int soError = 0;
                        socklen_t optLen = sizeof(soError);
                        if (::getsockopt(candidate, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soError), &optLen) ==
                                0 &&
                            soError == 0)
                        {
                            sock.store(candidate);
                            connected = true;
                            break;
                        }
                    }

                    Detail::closeSocket(candidate);
                    if (isCanceled())
                        canceledDuringConnect = true;
                }
            }

            ::freeaddrinfo(res);

            if (!connected)
            {
                currentState.store(UnconnectedState);
                if (canceledDuringConnect)
                    setError(OperationError, "Socket connection canceled");
                else
                    setError(SocketTimeoutError, "Connection failed or timed out");
                return false;
            }

            currentState.store(ConnectedState);
            lastErr.store(UnknownSocketError);
            lastErrMsg.store(nullptr);
            return true;
        }

        bool connectToHost(const HostAddress& address, uint16 port, int timeoutMs = 5000)
        {
            return connectToHost(address.toString(), port, timeoutMs);
        }

        int64 bytesAvailable()
        {
            pumpIncoming();
            MutexLocker lock(bufferMutex);
            return static_cast<int64>(readBuffer.size());
        }

        bool canReadLine()
        {
            pumpIncoming();
            MutexLocker lock(bufferMutex);
            return readBuffer.contains('\n');
        }

        virtual bool waitForReadyRead(int msecs = 3000)
        {
            pumpIncoming();
            {
                MutexLocker lock(bufferMutex);
                if (!readBuffer.isEmpty())
                    return true;
            }

            if (isCanceled())
            {
                setError(OperationError, "Socket read canceled");
                return false;
            }

            {
                ScopedSocketUse ioGuard(*this);
                if (ioGuard.handle == Detail::kInvalidSocket)
                {
                    setError(OperationError, "Socket is not connected");
                    return false;
                }

                bool canceled = false;
                if (!waitSocketEventCancelable(ioGuard.handle, false, msecs, cancelTokenState, canceled))
                {
                    if (canceled)
                        setError(OperationError, "Socket read canceled");
                    else
                        setError(SocketTimeoutError, "Socket read timed out");
                    return false;
                }
            }

            pumpIncoming();
            bool hasData = false;
            {
                MutexLocker lock(bufferMutex);
                hasData = !readBuffer.isEmpty();
            }
            if (hasData)
                return true;

            if (currentState.load() == UnconnectedState)
                setError(RemoteHostClosedError, "Remote host closed connection");
            return false;
        }

        virtual int64 write(const void* data, std::size_t size, int timeoutMs = 3000)
        {
            if (sock.load() == Detail::kInvalidSocket || currentState.load() != ConnectedState)
            {
                setError(OperationError, "Socket is not connected");
                return -1;
            }

            if (!data || size == 0)
                return 0;

            const auto* bytes = static_cast<const char*>(data);
            std::size_t totalSent = 0;
            ElapsedTimer timer;
            timer.start();

            while (totalSent < size)
            {
                ScopedSocketUse ioGuard(*this);
                if (ioGuard.handle == Detail::kInvalidSocket)
                {
                    setError(RemoteHostClosedError, "Socket closed during write");
                    return totalSent > 0 ? static_cast<int64>(totalSent) : -1;
                }

                if (isCanceled())
                {
                    setError(OperationError, "Socket write canceled");
                    return totalSent > 0 ? static_cast<int64>(totalSent) : -1;
                }

                const int remaining = computeRemainingMs(timer, timeoutMs);
                if (timeoutMs >= 0 && remaining == 0 && totalSent > 0)
                    break;

                bool canceled = false;
                if (!waitSocketEventCancelable(ioGuard.handle, true, remaining, cancelTokenState, canceled))
                {
                    if (canceled)
                        setError(OperationError, "Socket write canceled");
                    else
                        setError(SocketTimeoutError, "Socket write timed out");
                    return totalSent > 0 ? static_cast<int64>(totalSent) : -1;
                }

                const auto chunkSize = static_cast<int>(std::min<std::size_t>(size - totalSent, 65536));
                const auto sent = ::send(ioGuard.handle, bytes + totalSent, chunkSize, 0);
                if (sent > 0)
                {
                    totalSent += static_cast<std::size_t>(sent);
                    continue;
                }

#ifdef _WIN32
                const int err = WSAGetLastError();
                if (err == WSAEWOULDBLOCK)
                    continue;
#else
                if (errno == EAGAIN || errno == EWOULDBLOCK)
                    continue;
#endif
                setError(RemoteHostClosedError, "Failed to send data");
                abort();
                return totalSent > 0 ? static_cast<int64>(totalSent) : -1;
            }

            return static_cast<int64>(totalSent);
        }

        int64 write(ByteArrayView data, int timeoutMs = 3000)
        {
            return write(data.data(), data.size(), timeoutMs);
        }

        int64 write(const ByteArray& data, int timeoutMs = 3000)
        {
            return write(data.view(), timeoutMs);
        }

        int64 write(StringView text, int timeoutMs = 3000)
        {
            return write(text.data(), text.size(), timeoutMs);
        }

        int64 write(const String& text, int timeoutMs = 3000)
        {
            return write(text.view(), timeoutMs);
        }

        int64 write(const char* text, int timeoutMs = 3000)
        {
            return write(StringView(text), timeoutMs);
        }

        int64 writeLine(StringView line = {}, int timeoutMs = 3000)
        {
            String payload(line);
            payload.append('\n');
            return write(payload.data(), payload.size(), timeoutMs);
        }

        virtual ByteArray read(sizetype maxSize, int timeoutMs = 0)
        {
            if (maxSize == 0)
                return {};

            pumpIncoming();
            bool isEmpty = false;
            {
                MutexLocker lock(bufferMutex);
                isEmpty = readBuffer.isEmpty();
            }
            if (isEmpty && timeoutMs > 0)
                waitForReadyRead(timeoutMs);

            MutexLocker lock(bufferMutex);
            if (readBuffer.isEmpty())
                return {};

            const sizetype count = std::min(maxSize, readBuffer.size());
            ByteArray out = readBuffer.left(count);
            readBuffer.remove(0, count);
            if (readBuffer.isEmpty() && readBuffer.capacity() > 16384u)
                readBuffer = ByteArray{};
            return out;
        }

        virtual sizetype readInto(void* dst, sizetype maxSize, int timeoutMs = 0)
        {
            if (!dst || maxSize == 0)
                return 0;

            pumpIncoming();
            bool isEmpty = false;
            {
                MutexLocker lock(bufferMutex);
                isEmpty = readBuffer.isEmpty();
            }
            if (isEmpty && timeoutMs > 0)
                waitForReadyRead(timeoutMs);

            MutexLocker lock(bufferMutex);
            if (readBuffer.isEmpty())
                return 0;

            const sizetype count = std::min(maxSize, readBuffer.size());
            std::memcpy(dst, readBuffer.data(), count);
            readBuffer.remove(0, count);
            if (readBuffer.isEmpty() && readBuffer.capacity() > 16384u)
                readBuffer = ByteArray{};
            return count;
        }

        virtual ByteArray readAll(int initialTimeoutMs = 0)
        {
            pumpIncoming();
            bool isEmpty = false;
            {
                MutexLocker lock(bufferMutex);
                isEmpty = readBuffer.isEmpty();
            }
            if (isEmpty && initialTimeoutMs > 0)
                waitForReadyRead(initialTimeoutMs);

            MutexLocker lock(bufferMutex);
            ByteArray out = std::move(readBuffer);
            readBuffer.clear();
            return out;
        }

        virtual ByteArray readLine(sizetype maxSize = 8192, int timeoutMs = 3000)
        {
            ElapsedTimer timer;
            timer.start();

            while (true)
            {
                pumpIncoming();
                {
                    MutexLocker lock(bufferMutex);
                    const auto nlPos = readBuffer.indexOf('\n');
                    if (nlPos != ByteArray::npos)
                    {
                        const std::size_t lineLen = std::min(maxSize, nlPos + 1);
                        ByteArray line = readBuffer.left(lineLen);
                        readBuffer.remove(0, lineLen);
                        return line;
                    }

                    if (readBuffer.size() >= maxSize)
                    {
                        ByteArray line = readBuffer.left(maxSize);
                        readBuffer.remove(0, maxSize);
                        return line;
                    }
                }

                if (sock.load() == Detail::kInvalidSocket || currentState.load() != ConnectedState)
                    break;

                const int remaining = computeRemainingMs(timer, timeoutMs);
                if (timeoutMs >= 0 && remaining <= 0)
                {
                    setError(SocketTimeoutError, "Timed out waiting for line");
                    break;
                }

                if (!waitForReadyRead(remaining))
                    break;
            }

            return {};
        }

    public:
        static int computeRemainingMs(const ElapsedTimer& timer, int timeoutMs) noexcept
        {
            if (timeoutMs < 0)
                return -1;
            const auto elapsed = timer.elapsed();
            if (elapsed >= timeoutMs)
                return 0;
            return static_cast<int>(timeoutMs - elapsed);
        }

        static bool waitSocketReadable(Detail::SocketHandle handle, int timeoutMs) noexcept
        {
            if (handle == Detail::kInvalidSocket)
                return false;
#ifdef _WIN32
            WSAPOLLFD pfd{};
            pfd.fd = handle;
            pfd.events = POLLRDNORM;
            return WSAPoll(&pfd, 1, timeoutMs) > 0;
#else
            struct pollfd pfd
            {
            };

            pfd.fd = handle;
            pfd.events = POLLIN;
            return ::poll(&pfd, 1, timeoutMs) > 0;
#endif
        }

        static bool waitSocketWritable(Detail::SocketHandle handle, int timeoutMs) noexcept
        {
            if (handle == Detail::kInvalidSocket)
                return false;
#ifdef _WIN32
            WSAPOLLFD pfd{};
            pfd.fd = handle;
            pfd.events = POLLWRNORM;
            return WSAPoll(&pfd, 1, timeoutMs) > 0;
#else
            struct pollfd pfd
            {
            };

            pfd.fd = handle;
            pfd.events = POLLOUT;
            return ::poll(&pfd, 1, timeoutMs) > 0;
#endif
        }

        static bool waitSocketEventCancelable(
            Detail::SocketHandle handle,
            bool writable,
            int timeoutMs,
            const CancelToken& cancelToken,
            bool& outCanceled
        ) noexcept
        {
            outCanceled = false;
            if (handle == Detail::kInvalidSocket)
                return false;

            if (!cancelToken.isValid())
                return writable ? waitSocketWritable(handle, timeoutMs) : waitSocketReadable(handle, timeoutMs);

            if (cancelToken.isCanceled())
            {
                outCanceled = true;
                return false;
            }

            ElapsedTimer timer;
            timer.start();

            while (true)
            {
                if (cancelToken.isCanceled())
                {
                    outCanceled = true;
                    return false;
                }

                const int remaining = computeRemainingMs(timer, timeoutMs);
                if (timeoutMs >= 0 && remaining <= 0)
                    return false;

                const int stepMs = (remaining < 0) ? 15 : std::min(remaining, 15);
                const bool ready = writable ? waitSocketWritable(handle, stepMs) : waitSocketReadable(handle, stepMs);
                if (ready)
                    return true;
            }
        }

    protected:
        void pumpIncoming()
        {
            ScopedSocketUse ioGuard(*this);
            if (ioGuard.handle == Detail::kInvalidSocket)
                return;

            Array<char, 4096> temp{};
            while (true)
            {
                const std::size_t maxBytes = maxReadBufferBytes.load();
                std::size_t maxToRead = temp.size();
                {
                    MutexLocker lock(bufferMutex);
                    if (maxBytes > 0 && readBuffer.size() >= maxBytes)
                        break;
                    if (maxBytes > 0)
                        maxToRead = std::min<std::size_t>(temp.size(), maxBytes - readBuffer.size());
                }

                const auto received = ::recv(ioGuard.handle, temp.data(), static_cast<int>(maxToRead), 0);
                if (received > 0)
                {
                    if (sock.load() == Detail::kInvalidSocket)
                        break;
                    MutexLocker lock(bufferMutex);
                    readBuffer.append(temp.data(), static_cast<std::size_t>(received));
                    continue;
                }
                if (received == 0)
                {
                    const Detail::SocketHandle closed = sock.exchange(Detail::kInvalidSocket);
                    currentState.store(UnconnectedState);
                    closeOrDeferSocket(closed);
                    break;
                }
#ifdef _WIN32
                const int err = WSAGetLastError();
                if (err == WSAEWOULDBLOCK)
                    break;
#else
                if (errno == EAGAIN || errno == EWOULDBLOCK)
                    break;
#endif
                const Detail::SocketHandle closed = sock.exchange(Detail::kInvalidSocket);
                currentState.store(UnconnectedState);
                closeOrDeferSocket(closed);
                break;
            }
        }

        Detail::SocketHandle nativeSocketDescriptor() const noexcept
        {
            return sock.load();
        }

        void setError(SocketError err, const char* msg) noexcept
        {
            lastErr.store(err);
            lastErrMsg.store(msg);
        }

        void clearUnencryptedBuffer() noexcept
        {
            MutexLocker lock(bufferMutex);
            readBuffer.clear();
        }

    private:
        struct ScopedSocketUse
        {
            const TcpSocket& owner;
            Detail::SocketHandle handle = Detail::kInvalidSocket;

            explicit ScopedSocketUse(const TcpSocket& target) noexcept : owner(target)
            {
                owner.activeIoOps.fetch_add(1);
                handle = owner.sock.load();
            }

            ScopedSocketUse(const ScopedSocketUse&) = delete;
            ScopedSocketUse& operator=(const ScopedSocketUse&) = delete;

            ~ScopedSocketUse() noexcept
            {
                if (owner.activeIoOps.fetch_sub(1) == 1)
                {
                    const Detail::SocketHandle toClose = owner.deferredCloseSock.exchange(Detail::kInvalidSocket);
                    if (toClose != Detail::kInvalidSocket)
                        Detail::closeSocket(toClose);
                }
            }
        };

        void closeOrDeferSocket(Detail::SocketHandle oldSock) const noexcept
        {
            if (oldSock == Detail::kInvalidSocket)
                return;
#ifdef _WIN32
            shutdown(oldSock, SD_BOTH);
#else
            ::shutdown(oldSock, SHUT_RDWR);
#endif
            const Detail::SocketHandle prevDeferred = deferredCloseSock.exchange(oldSock);
            if (prevDeferred != Detail::kInvalidSocket)
                Detail::closeSocket(prevDeferred);
            if (activeIoOps.load() == 0)
            {
                const Detail::SocketHandle toClose = deferredCloseSock.exchange(Detail::kInvalidSocket);
                if (toClose != Detail::kInvalidSocket)
                    Detail::closeSocket(toClose);
            }
        }

        Atomic<Detail::SocketHandle> sock{Detail::kInvalidSocket};
        mutable Atomic<Detail::SocketHandle> deferredCloseSock{Detail::kInvalidSocket};
        mutable AtomicInt activeIoOps{0};
        Atomic<SocketState> currentState{UnconnectedState};
        Atomic<SocketError> lastErr{UnknownSocketError};
        Atomic<const char*> lastErrMsg{nullptr};
        AtomicSize maxReadBufferBytes{16u * 1024u * 1024u};
        CancelToken cancelTokenState = CancelToken::none();
        mutable Mutex bufferMutex;
        ByteArray readBuffer;
    };

    /// @brief Cross-platform IPv4/IPv6 TCP listener accepting incoming TcpSocket connections.
    ///
    /// @code
    /// TcpServer server;
    /// if (server.listen(HostAddress::Any, 9000) && server.waitForNewConnection(5000))
    ///     auto client = server.nextPendingConnection();
    /// @endcode
    class TcpServer
    {
    public:
        TcpServer()
        {
            Detail::ensureNetworkInitialized();
        }

        TcpServer(const TcpServer&) = delete;
        TcpServer& operator=(const TcpServer&) = delete;

        TcpServer(TcpServer&& other) noexcept
            : serverSock(other.serverSock.exchange(Detail::kInvalidSocket)), lastErr(other.lastErr.load()),
              lastErrMsg(other.lastErrMsg.exchange(nullptr)), maxPending(other.maxPending.load()),
              cancelTokenState(std::move(other.cancelTokenState))
        {
        }

        TcpServer& operator=(TcpServer&& other) noexcept
        {
            if (this != &other)
            {
                close();
                serverSock.store(other.serverSock.exchange(Detail::kInvalidSocket));
                lastErr.store(other.lastErr.load());
                lastErrMsg.store(other.lastErrMsg.exchange(nullptr));
                maxPending.store(other.maxPending.load());
                cancelTokenState = std::move(other.cancelTokenState);
            }
            return *this;
        }

        ~TcpServer()
        {
            close();
        }

        bool isListening() const noexcept
        {
            return serverSock.load() != Detail::kInvalidSocket;
        }

        TcpSocket::SocketError serverError() const noexcept
        {
            return lastErr.load();
        }

        String errorString() const
        {
            const char* msg = lastErrMsg.load();
            return msg ? String(msg) : String();
        }

        void close() noexcept
        {
            acceptingPaused.store(false);
            const Detail::SocketHandle sock = serverSock.exchange(Detail::kInvalidSocket);
            if (sock != Detail::kInvalidSocket)
                Detail::closeSocket(sock);
        }

        void pauseAccepting() noexcept
        {
            acceptingPaused.store(true);
        }

        void resumeAccepting() noexcept
        {
            acceptingPaused.store(false);
        }

        bool isAcceptingPaused() const noexcept
        {
            return acceptingPaused.load();
        }

        void setMaxPendingConnections(int numConnections) noexcept
        {
            maxPending.store(numConnections < 1 ? 1 : numConnections);
        }

        int maxPendingConnections() const noexcept
        {
            return maxPending.load();
        }

        void setCancelToken(CancelToken token) noexcept
        {
            cancelTokenState = std::move(token);
        }

        CancelToken cancelToken() const noexcept
        {
            return cancelTokenState;
        }

        bool isCanceled() const noexcept
        {
            return cancelTokenState.isCanceled();
        }

        bool hasPendingConnections() const noexcept
        {
            if (acceptingPaused.load())
                return false;
            const Detail::SocketHandle sock = serverSock.load();
            if (sock == Detail::kInvalidSocket)
                return false;
#ifdef _WIN32
            WSAPOLLFD pfd{};
            pfd.fd = sock;
            pfd.events = POLLRDNORM;
            return WSAPoll(&pfd, 1, 0) > 0 && (pfd.revents & POLLRDNORM) != 0;
#else
            struct pollfd pfd
            {
            };

            pfd.fd = sock;
            pfd.events = POLLIN;
            return ::poll(&pfd, 1, 0) > 0 && (pfd.revents & POLLIN) != 0;
#endif
        }

        bool listen(const HostAddress& address = HostAddress::Any, uint16 port = 0, int backlog = -1)
        {
            Detail::ensureNetworkInitialized();
            close();
            const int effectiveBacklog = (backlog > 0) ? backlog : maxPending.load();

            const bool useIpv6 =
                (address.protocol() == HostAddress::IPv6Protocol || address.protocol() == HostAddress::AnyIPProtocol);
            const int family = useIpv6 ? AF_INET6 : AF_INET;

            Detail::SocketHandle candidate = ::socket(family, SOCK_STREAM, IPPROTO_TCP);
            if (candidate == Detail::kInvalidSocket)
            {
                setError(TcpSocket::SocketResourceError, "Failed to create server socket");
                return false;
            }

            int reuse = 1;
            ::setsockopt(candidate, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

            if (useIpv6 && address.protocol() == HostAddress::AnyIPProtocol)
            {
                int v6Only = 0;
                ::setsockopt(
                    candidate, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char*>(&v6Only), sizeof(v6Only)
                );
            }

            Detail::setSocketCloseOnExec(candidate);
            Detail::setSocketNonBlocking(candidate, true);

            struct sockaddr_storage ss
            {
            };

            socklen_t addrLen = 0;

            if (useIpv6)
            {
                auto* sin6 = reinterpret_cast<struct sockaddr_in6*>(&ss);
                sin6->sin6_family = AF_INET6;
                sin6->sin6_port = htons(port);
                if (address.protocol() == HostAddress::AnyIPProtocol || address == HostAddress::AnyIPv6)
                {
                    sin6->sin6_addr = in6addr_any;
                }
                else
                {
                    const String ipStr = address.toString();
                    ::inet_pton(AF_INET6, ipStr.c_str(), &sin6->sin6_addr);
                }
                addrLen = sizeof(struct sockaddr_in6);
            }
            else
            {
                auto* sin = reinterpret_cast<struct sockaddr_in*>(&ss);
                sin->sin_family = AF_INET;
                sin->sin_port = htons(port);
                sin->sin_addr.s_addr = (address.isNull() || address == HostAddress::AnyIPv4)
                                           ? htonl(INADDR_ANY)
                                           : htonl(address.toIPv4Address());
                addrLen = sizeof(struct sockaddr_in);
            }

            if (::bind(candidate, reinterpret_cast<const struct sockaddr*>(&ss), addrLen) != 0)
            {
                Detail::closeSocket(candidate);
                setError(TcpSocket::AddressInUseError, "Failed to bind server socket");
                return false;
            }

            if (::listen(candidate, effectiveBacklog) != 0)
            {
                Detail::closeSocket(candidate);
                setError(TcpSocket::OperationError, "Failed to listen on server socket");
                return false;
            }

            serverSock.store(candidate);
            lastErr.store(TcpSocket::UnknownSocketError);
            lastErrMsg.store(nullptr);
            return true;
        }

        uint16 serverPort() const noexcept
        {
            const Detail::SocketHandle sock = serverSock.load();
            if (sock == Detail::kInvalidSocket)
                return 0;

            struct sockaddr_storage ss
            {
            };

            socklen_t len = sizeof(ss);
            if (::getsockname(sock, reinterpret_cast<struct sockaddr*>(&ss), &len) != 0)
                return 0;
            return Detail::portFromSockaddr(reinterpret_cast<const struct sockaddr*>(&ss));
        }

        HostAddress serverAddress() const
        {
            const Detail::SocketHandle sock = serverSock.load();
            if (sock == Detail::kInvalidSocket)
                return {};

            struct sockaddr_storage ss
            {
            };

            socklen_t len = sizeof(ss);
            if (::getsockname(sock, reinterpret_cast<struct sockaddr*>(&ss), &len) != 0)
                return {};
            return Detail::addressFromSockaddr(reinterpret_cast<const struct sockaddr*>(&ss));
        }

        bool waitForNewConnection(int msecs = 3000, bool* timedOut = nullptr)
        {
            if (timedOut)
                *timedOut = false;
            if (isCanceled())
            {
                setError(TcpSocket::OperationError, "Server wait canceled");
                return false;
            }
            const Detail::SocketHandle sock = serverSock.load();
            if (sock == Detail::kInvalidSocket)
            {
                setError(TcpSocket::OperationError, "Server is not listening");
                return false;
            }

            if (acceptingPaused.load())
            {
                const int waitStepMs = 10;
                int waited = 0;
                while (acceptingPaused.load())
                {
                    if (isCanceled())
                    {
                        setError(TcpSocket::OperationError, "Server wait canceled");
                        return false;
                    }
                    if (msecs >= 0 && waited >= msecs)
                    {
                        if (timedOut)
                            *timedOut = true;
                        setError(TcpSocket::SocketTimeoutError, "Server accepting is paused");
                        return false;
                    }
                    const int step = (msecs < 0) ? waitStepMs : std::min(waitStepMs, msecs - waited);
                    if (step > 0)
                    {
                        Thread::msleep(step);
                        waited += step;
                    }
                }
            }

            bool canceled = false;
            if (TcpSocket::waitSocketEventCancelable(sock, false, msecs, cancelTokenState, canceled))
                return true;

            if (canceled || isCanceled())
            {
                setError(TcpSocket::OperationError, "Server wait canceled");
                return false;
            }
            if (timedOut)
                *timedOut = true;
            setError(TcpSocket::SocketTimeoutError, "Timed out waiting for connection");
            return false;
        }

        std::unique_ptr<TcpSocket> nextPendingConnection()
        {
            if (acceptingPaused.load())
                return nullptr;
            const Detail::SocketHandle sock = serverSock.load();
            if (sock == Detail::kInvalidSocket)
                return nullptr;

            struct sockaddr_storage clientAddr
            {
            };

            socklen_t addrLen = sizeof(clientAddr);
            Detail::SocketHandle clientSock = ::accept(
                sock, reinterpret_cast<struct sockaddr*>(&clientAddr), &addrLen
            );

            if (clientSock == Detail::kInvalidSocket)
                return nullptr;

            Detail::setSocketCloseOnExec(clientSock);
            return std::make_unique<TcpSocket>(clientSock);
        }

    private:
        void setError(TcpSocket::SocketError err, const char* msg) noexcept
        {
            lastErr.store(err);
            lastErrMsg.store(msg);
        }

        Atomic<Detail::SocketHandle> serverSock{Detail::kInvalidSocket};
        Atomic<TcpSocket::SocketError> lastErr{TcpSocket::UnknownSocketError};
        Atomic<const char*> lastErrMsg{nullptr};
        AtomicInt maxPending{30};
        AtomicBool acceptingPaused{false};
        CancelToken cancelTokenState = CancelToken::none();
    };

    struct NetworkDatagram
    {
        ByteArray data;
        HostAddress senderAddress;
        uint16 senderPort = 0;
        bool valid = false;

        NetworkDatagram() = default;

        NetworkDatagram(ByteArray data, HostAddress senderAddress = {}, uint16 senderPort = 0)
            : data(std::move(data)), senderAddress(std::move(senderAddress)), senderPort(senderPort), valid(true)
        {
        }

        bool isValid() const noexcept
        {
            return valid;
        }
    };

    /// @brief Cross-platform IPv4/IPv6 UDP datagram socket with multicast group support.
    ///
    /// @code
    /// UdpSocket udp;
    /// udp.bind(HostAddress::Any, 5000);
    /// udp.writeDatagram(ByteArrayView("HELLO"), HostAddress::LocalHost, 5001);
    /// @endcode
    class UdpSocket
    {
    public:
        UdpSocket()
        {
            Detail::ensureNetworkInitialized();
        }

        UdpSocket(const UdpSocket&) = delete;
        UdpSocket& operator=(const UdpSocket&) = delete;

        UdpSocket(UdpSocket&& other) noexcept
            : udpSock(other.udpSock.exchange(Detail::kInvalidSocket)), boundFamily(other.boundFamily.load()),
              lastErr(other.lastErr.load()), lastErrMsg(other.lastErrMsg.exchange(nullptr)),
              cancelTokenState(std::move(other.cancelTokenState))
        {
        }

        UdpSocket& operator=(UdpSocket&& other) noexcept
        {
            if (this != &other)
            {
                close();
                udpSock.store(other.udpSock.exchange(Detail::kInvalidSocket));
                boundFamily.store(other.boundFamily.load());
                lastErr.store(other.lastErr.load());
                lastErrMsg.store(other.lastErrMsg.exchange(nullptr));
                cancelTokenState = std::move(other.cancelTokenState);
            }
            return *this;
        }

        ~UdpSocket()
        {
            close();
        }

        void setCancelToken(CancelToken token) noexcept
        {
            cancelTokenState = std::move(token);
        }

        CancelToken cancelToken() const noexcept
        {
            return cancelTokenState;
        }

        bool isCanceled() const noexcept
        {
            return cancelTokenState.isCanceled();
        }

        bool isValid() const noexcept
        {
            return udpSock.load() != Detail::kInvalidSocket;
        }

        TcpSocket::SocketError error() const noexcept
        {
            return lastErr.load();
        }

        String errorString() const
        {
            const char* msg = lastErrMsg.load();
            return msg ? String(msg) : String();
        }

        void close() noexcept
        {
            const Detail::SocketHandle oldSock = udpSock.exchange(Detail::kInvalidSocket);
            if (oldSock != Detail::kInvalidSocket)
                Detail::closeSocket(oldSock);
            boundFamily.store(AF_INET);
        }

        bool bind(const HostAddress& address = HostAddress::AnyIPv4, uint16 port = 0)
        {
            Detail::ensureNetworkInitialized();
            close();

            const bool useIpv6 =
                (address.protocol() == HostAddress::IPv6Protocol || address.protocol() == HostAddress::AnyIPProtocol);
            const int family = useIpv6 ? AF_INET6 : AF_INET;

            Detail::SocketHandle candidate = ::socket(family, SOCK_DGRAM, IPPROTO_UDP);
            if (candidate == Detail::kInvalidSocket)
            {
                setError(TcpSocket::SocketResourceError, "Failed to create UDP socket");
                return false;
            }

            int reuse = 1;
            ::setsockopt(candidate, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
            Detail::setSocketCloseOnExec(candidate);
            Detail::setSocketNonBlocking(candidate, true);

            struct sockaddr_storage ss
            {
            };

            socklen_t addrLen = 0;

            if (useIpv6)
            {
                auto* sin6 = reinterpret_cast<struct sockaddr_in6*>(&ss);
                sin6->sin6_family = AF_INET6;
                sin6->sin6_port = htons(port);
                if (address.protocol() == HostAddress::AnyIPProtocol || address == HostAddress::AnyIPv6)
                {
                    sin6->sin6_addr = in6addr_any;
                }
                else
                {
                    const String ipStr = address.toString();
                    ::inet_pton(AF_INET6, ipStr.c_str(), &sin6->sin6_addr);
                }
                addrLen = sizeof(struct sockaddr_in6);
            }
            else
            {
                auto* sin = reinterpret_cast<struct sockaddr_in*>(&ss);
                sin->sin_family = AF_INET;
                sin->sin_port = htons(port);
                sin->sin_addr.s_addr = (address.isNull() || address == HostAddress::AnyIPv4)
                                           ? htonl(INADDR_ANY)
                                           : htonl(address.toIPv4Address());
                addrLen = sizeof(struct sockaddr_in);
            }

            if (::bind(candidate, reinterpret_cast<const struct sockaddr*>(&ss), addrLen) != 0)
            {
                Detail::closeSocket(candidate);
                setError(TcpSocket::AddressInUseError, "Failed to bind UDP socket");
                return false;
            }

            udpSock.store(candidate);
            boundFamily.store(family);
            lastErr.store(TcpSocket::UnknownSocketError);
            lastErrMsg.store(nullptr);
            return true;
        }

        uint16 localPort() const noexcept
        {
            const Detail::SocketHandle s = udpSock.load();
            if (s == Detail::kInvalidSocket)
                return 0;

            struct sockaddr_storage ss
            {
            };

            socklen_t len = sizeof(ss);
            if (::getsockname(s, reinterpret_cast<struct sockaddr*>(&ss), &len) != 0)
                return 0;
            return Detail::portFromSockaddr(reinterpret_cast<const struct sockaddr*>(&ss));
        }

        bool waitForReadyRead(int msecs = 3000)
        {
            if (isCanceled())
            {
                setError(TcpSocket::OperationError, "UDP read canceled");
                return false;
            }
            const Detail::SocketHandle s = udpSock.load();
            if (s == Detail::kInvalidSocket)
            {
                setError(TcpSocket::OperationError, "UDP socket is not bound");
                return false;
            }

            bool canceled = false;
            if (TcpSocket::waitSocketEventCancelable(s, false, msecs, cancelTokenState, canceled))
                return true;

            if (canceled || isCanceled())
            {
                setError(TcpSocket::OperationError, "UDP read canceled");
                return false;
            }
            setError(TcpSocket::SocketTimeoutError, "UDP read timed out");
            return false;
        }

        bool hasPendingDatagrams() const noexcept
        {
            const Detail::SocketHandle s = udpSock.load();
            if (s == Detail::kInvalidSocket)
                return false;
#ifdef _WIN32
            WSAPOLLFD pfd{};
            pfd.fd = s;
            pfd.events = POLLRDNORM;
            return WSAPoll(&pfd, 1, 0) > 0;
#else
            struct pollfd pfd
            {
            };

            pfd.fd = s;
            pfd.events = POLLIN;
            return ::poll(&pfd, 1, 0) > 0;
#endif
        }

        int64 writeDatagram(const void* data, std::size_t size, const HostAddress& host, uint16 port)
        {
            Detail::ensureNetworkInitialized();
            if (!data && size > 0)
                return -1;

            const bool targetIpv6 = (host.protocol() == HostAddress::IPv6Protocol);
            const int targetFamily = targetIpv6 ? AF_INET6 : AF_INET;

            Detail::SocketHandle s = udpSock.load();
            if (s == Detail::kInvalidSocket)
            {
                Detail::SocketHandle candidate = ::socket(targetFamily, SOCK_DGRAM, IPPROTO_UDP);
                if (candidate == Detail::kInvalidSocket)
                {
                    setError(TcpSocket::SocketResourceError, "Failed to create UDP socket");
                    return -1;
                }
                Detail::setSocketCloseOnExec(candidate);
                Detail::setSocketNonBlocking(candidate, true);
                Detail::SocketHandle expected = Detail::kInvalidSocket;
                if (udpSock.compare_exchange_strong(expected, candidate))
                {
                    boundFamily.store(targetFamily);
                    s = candidate;
                }
                else
                {
                    Detail::closeSocket(candidate);
                    s = expected;
                }
            }

            struct sockaddr_storage ss
            {
            };

            socklen_t addrLen = 0;

            if (targetIpv6)
            {
                auto* sin6 = reinterpret_cast<struct sockaddr_in6*>(&ss);
                sin6->sin6_family = AF_INET6;
                sin6->sin6_port = htons(port);
                const String ipStr = host.toString();
                ::inet_pton(AF_INET6, ipStr.c_str(), &sin6->sin6_addr);
                addrLen = sizeof(struct sockaddr_in6);
            }
            else
            {
                auto* sin = reinterpret_cast<struct sockaddr_in*>(&ss);
                sin->sin_family = AF_INET;
                sin->sin_port = htons(port);
                sin->sin_addr.s_addr = htonl(host.toIPv4Address());
                addrLen = sizeof(struct sockaddr_in);
            }

            const auto sent = ::sendto(
                s,
                static_cast<const char*>(data),
                static_cast<int>(size),
                0,
                reinterpret_cast<const struct sockaddr*>(&ss),
                addrLen
            );

            if (sent < 0)
            {
                setError(TcpSocket::NetworkError, "sendto failed");
                return -1;
            }

            return static_cast<int64>(sent);
        }

        int64 writeDatagram(ByteArrayView datagram, const HostAddress& host, uint16 port)
        {
            return writeDatagram(datagram.data(), datagram.size(), host, port);
        }

        int64 writeDatagram(const ByteArray& datagram, const HostAddress& host, uint16 port)
        {
            return writeDatagram(datagram.view(), host, port);
        }

        ByteArray readDatagram(HostAddress& sender, uint16& senderPort, std::size_t maxSize = 65535)
        {
            return readDatagram(&sender, &senderPort, maxSize);
        }

        ByteArray readDatagram(HostAddress* sender = nullptr, uint16* senderPort = nullptr, std::size_t maxSize = 65535)
        {
            const Detail::SocketHandle s = udpSock.load();
            if (s == Detail::kInvalidSocket || maxSize == 0)
                return {};

            const std::size_t cappedSize = std::min<std::size_t>(maxSize, 65535u);
            ByteArray buffer;
            buffer.resizeUninitialized(cappedSize);

            struct sockaddr_storage ss
            {
            };

            socklen_t addrLen = sizeof(ss);

            const auto received = ::recvfrom(
                s,
                reinterpret_cast<char*>(buffer.data()),
                static_cast<int>(buffer.size()),
                0,
                reinterpret_cast<struct sockaddr*>(&ss),
                &addrLen
            );

            if (received < 0)
            {
#ifdef _WIN32
                if (WSAGetLastError() != WSAEWOULDBLOCK)
                    setError(TcpSocket::NetworkError, "recvfrom failed");
#else
                if (errno != EAGAIN && errno != EWOULDBLOCK)
                    setError(TcpSocket::NetworkError, "recvfrom failed");
#endif
                return {};
            }

            if (sender)
                *sender = Detail::addressFromSockaddr(reinterpret_cast<const struct sockaddr*>(&ss));
            if (senderPort)
                *senderPort = Detail::portFromSockaddr(reinterpret_cast<const struct sockaddr*>(&ss));

            buffer.resizeUninitialized(static_cast<sizetype>(received));
            return buffer;
        }

        NetworkDatagram receiveDatagram(sizetype maxSize = static_cast<sizetype>(-1))
        {
            const Detail::SocketHandle s = udpSock.load();
            if (s == Detail::kInvalidSocket)
                return {};

            const std::size_t effectiveMax = std::min<std::size_t>(static_cast<std::size_t>(maxSize), 65535u);
            const std::size_t allocSize = (effectiveMax == 0) ? 1u : effectiveMax;
            ByteArray buffer;
            buffer.resizeUninitialized(allocSize);

            struct sockaddr_storage ss
            {
            };
            socklen_t addrLen = sizeof(ss);

            const auto received = ::recvfrom(
                s,
                reinterpret_cast<char*>(buffer.data()),
                static_cast<int>(effectiveMax),
                0,
                reinterpret_cast<struct sockaddr*>(&ss),
                &addrLen
            );

            if (received < 0)
            {
#ifdef _WIN32
                if (WSAGetLastError() != WSAEWOULDBLOCK)
                    setError(TcpSocket::NetworkError, "recvfrom failed");
#else
                if (errno != EAGAIN && errno != EWOULDBLOCK)
                    setError(TcpSocket::NetworkError, "recvfrom failed");
#endif
                return {};
            }

            buffer.resizeUninitialized(static_cast<sizetype>(received));
            NetworkDatagram result;
            result.data = std::move(buffer);
            result.senderAddress = Detail::addressFromSockaddr(reinterpret_cast<const struct sockaddr*>(&ss));
            result.senderPort = Detail::portFromSockaddr(reinterpret_cast<const struct sockaddr*>(&ss));
            result.valid = true;
            return result;
        }

        bool joinMulticastGroup(const HostAddress& groupAddress)
        {
            return setMulticastMembership(groupAddress, true);
        }

        bool leaveMulticastGroup(const HostAddress& groupAddress)
        {
            return setMulticastMembership(groupAddress, false);
        }

    private:
        bool setMulticastMembership(const HostAddress& groupAddress, bool join)
        {
            const Detail::SocketHandle s = udpSock.load();
            if (s == Detail::kInvalidSocket || groupAddress.isNull() || !groupAddress.isMulticast())
            {
                setError(TcpSocket::OperationError, "Invalid socket or multicast group address");
                return false;
            }

            if (groupAddress.protocol() == HostAddress::IPv4Protocol)
            {
                struct ip_mreq mreq
                {
                };
                mreq.imr_multiaddr.s_addr = htonl(groupAddress.toIPv4Address());
                mreq.imr_interface.s_addr = htonl(INADDR_ANY);
                const int opt = join ? IP_ADD_MEMBERSHIP : IP_DROP_MEMBERSHIP;
                if (::setsockopt(s, IPPROTO_IP, opt, reinterpret_cast<const char*>(&mreq), sizeof(mreq)) != 0)
                {
                    setError(TcpSocket::NetworkError, join ? "Failed to join IPv4 multicast group" : "Failed to leave IPv4 multicast group");
                    return false;
                }
                return true;
            }

            if (groupAddress.protocol() == HostAddress::IPv6Protocol)
            {
                struct ipv6_mreq mreq6
                {
                };
                const String addrStr = groupAddress.toString();
                if (::inet_pton(AF_INET6, addrStr.c_str(), &mreq6.ipv6mr_multiaddr) != 1)
                {
                    setError(TcpSocket::OperationError, "Invalid IPv6 multicast address");
                    return false;
                }
                mreq6.ipv6mr_interface = 0;
                const int opt = join ? IPV6_JOIN_GROUP : IPV6_LEAVE_GROUP;
                if (::setsockopt(s, IPPROTO_IPV6, opt, reinterpret_cast<const char*>(&mreq6), sizeof(mreq6)) != 0)
                {
                    setError(TcpSocket::NetworkError, join ? "Failed to join IPv6 multicast group" : "Failed to leave IPv6 multicast group");
                    return false;
                }
                return true;
            }

            setError(TcpSocket::OperationError, "Unsupported multicast protocol");
            return false;
        }

        void setError(TcpSocket::SocketError err, const char* msg) noexcept
        {
            lastErr.store(err);
            lastErrMsg.store(msg);
        }

        Atomic<Detail::SocketHandle> udpSock{Detail::kInvalidSocket};
        AtomicInt boundFamily{AF_INET};
        Atomic<TcpSocket::SocketError> lastErr{TcpSocket::UnknownSocketError};
        Atomic<const char*> lastErrMsg{nullptr};
        CancelToken cancelTokenState = CancelToken::none();
    };

    inline TextStream TcpSocket::connectStream(StringView hostName, uint16 port, int timeoutMs)
    {
        auto sock = std::make_shared<TcpSocket>();
        if (!sock->connectToHost(hostName, port, timeoutMs))
            return {};
        return TextStream::fromOwnedDevice(std::move(sock));
    }

    inline TextStream TcpSocket::connectStream(const HostAddress& address, uint16 port, int timeoutMs)
    {
        auto sock = std::make_shared<TcpSocket>();
        if (!sock->connectToHost(address, port, timeoutMs))
            return {};
        return TextStream::fromOwnedDevice(std::move(sock));
    }

    namespace NetworkDetail
    {
        struct ConnectStreamOptions
        {
            int connectTimeoutMs = 5000;
            bool hasLineTimeout = false;
            int lineTimeoutMs = 3000;
            CancelToken cancelToken = CancelToken::none();
        };

        inline void applyConnectOption(ConnectStreamOptions& opts, Timeout timeout) noexcept
        {
            opts.connectTimeoutMs = timeout.milliseconds;
        }

        inline void applyConnectOption(ConnectStreamOptions& opts, LineTimeout timeout) noexcept
        {
            opts.hasLineTimeout = true;
            opts.lineTimeoutMs = timeout.milliseconds;
        }

        inline void applyConnectOption(ConnectStreamOptions& opts, CancelToken token) noexcept
        {
            opts.cancelToken = std::move(token);
        }
    } // namespace NetworkDetail

    template <typename... Opts>
        requires(sizeof...(Opts) > 0 && (!std::is_integral_v<std::remove_cvref_t<Opts>> && ...))
    inline TextStream TcpSocket::connectStream(StringView hostName, uint16 port, Opts&&... opts)
    {
        NetworkDetail::ConnectStreamOptions parsed;
        (NetworkDetail::applyConnectOption(parsed, std::forward<Opts>(opts)), ...);

        auto sock = std::make_shared<TcpSocket>();
        if (parsed.cancelToken.isValid())
            sock->setCancelToken(parsed.cancelToken);
        if (!sock->connectToHost(hostName, port, parsed.connectTimeoutMs))
            return {};

        const CancelToken streamToken = parsed.cancelToken;
        TextStream stream = TextStream::fromOwnedDevice(std::move(sock));
        if (parsed.hasLineTimeout)
            stream.setLineTimeout(parsed.lineTimeoutMs);
        if (streamToken.isValid())
            stream.setCancelToken(streamToken);
        return stream;
    }

    template <typename... Opts>
        requires(sizeof...(Opts) > 0 && (!std::is_integral_v<std::remove_cvref_t<Opts>> && ...))
    inline TextStream TcpSocket::connectStream(const HostAddress& address, uint16 port, Opts&&... opts)
    {
        NetworkDetail::ConnectStreamOptions parsed;
        (NetworkDetail::applyConnectOption(parsed, std::forward<Opts>(opts)), ...);

        auto sock = std::make_shared<TcpSocket>();
        if (parsed.cancelToken.isValid())
            sock->setCancelToken(parsed.cancelToken);
        if (!sock->connectToHost(address, port, parsed.connectTimeoutMs))
            return {};

        const CancelToken streamToken = parsed.cancelToken;
        TextStream stream = TextStream::fromOwnedDevice(std::move(sock));
        if (parsed.hasLineTimeout)
            stream.setLineTimeout(parsed.lineTimeoutMs);
        if (streamToken.isValid())
            stream.setCancelToken(streamToken);
        return stream;
    }
} // namespace Kite
