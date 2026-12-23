// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "HttpSecurity.h"
#include "HttpServer.h"
#include "String.h"
#include "Thread.h"
#include "Url.h"

#ifdef KITE_ENABLE_SSL
#include "SslSocket.h"
#else
#include "Network.h"
#endif

#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>

namespace Kite
{
    enum class LoadBalancePolicy
    {
        RoundRobin,
        LeastConnections
    };

    struct UpstreamServer
    {
        String url;
        int weight = 1;
        int maxFails = 3;
        int failTimeoutMs = 10000;
        bool backup = false;
    };

    struct UpstreamGroup
    {
        String name;
        LoadBalancePolicy policy = LoadBalancePolicy::RoundRobin;
        List<UpstreamServer> servers;
    };

    /// @brief Configuration options for a single reverse proxy route.
    struct ProxyOptions
    {
        /// @brief Remove matched route prefix before forwarding (e.g. "/webrtc/stream" -> "/stream").
        bool stripPrefix = true;
        /// @brief Rewrite relative upstream Location headers to include the matched prefix (like nginx proxy_redirect / /prefix/;).
        bool rewriteLocationRedirects = true;
        /// @brief Preserve original Host header instead of rewriting it to upstream host.
        bool preserveHost = false;
        /// @brief Add X-Forwarded-For, X-Forwarded-Proto, X-Forwarded-Host, and X-Real-IP headers.
        bool addForwardedHeaders = true;
        /// @brief Allow HTTP Upgrade (e.g. WebSocket signaling for WebRTC).
        bool allowWebSocketUpgrade = true;
        /// @brief Verify upstream TLS certificate when upstream URL uses https:// or wss://.
        bool verifyUpstreamSsl = true;
        /// @brief TCP connect timeout in milliseconds.
        int connectTimeoutMs = 5000;
        /// @brief Socket read/write timeout in milliseconds for regular HTTP/HLS transfers.
        int ioTimeoutMs = 15000;
        /// @brief Compress eligible uncompressed upstream responses (e.g. .m3u8, JSON, HTML) with gzip when client supports it.
        bool enableGzip = true;
        /// @brief Minimum response payload size in bytes required to trigger gzip compression.
        sizetype gzipMinLength = 1024;
        /// @brief Reuse idle HTTP/1.1 keep-alive TCP connections to upstream servers.
        bool keepAliveUpstream = true;
        /// @brief Maximum idle pooled sockets per upstream host:port.
        sizetype maxIdleConnectionsPerHost = 16;
        /// @brief Idle timeout in milliseconds before pooled upstream sockets are closed.
        int idleConnectionTimeoutMs = 30000;
        /// @brief Failover to next upstream node on connect/write/timeout errors or HTTP 502/504.
        bool failoverOnError = true;
        /// @brief Additional or overridden upstream request headers (nginx proxy_set_header).
        KeyValueList extraHeaders{};
        /// @brief Optional request-time dynamic header resolver (used by WebServerConfig variable expansion).
        std::function<KeyValueList(const HttpRequest&, bool isHttps)> dynamicHeaders{};
        /// @brief Optional response-time dynamic header resolver (nginx add_header / CORS headers).
        std::function<KeyValueList(const HttpRequest&, bool isHttps, int statusCode)> dynamicResponseHeaders{};
        /// @brief Optional per-route CIDR ACL rules (first-match semantics).
        List<Pair<AccessControlList::Action, String>> aclRules{};
        /// @brief Optional per-route rate limit in requests/sec (<= 0 disables).
        double rateLimitPerSecond = 0.0;
        /// @brief Burst capacity for per-route leaky bucket rate limiter.
        double rateLimitBurst = 0.0;
        /// @brief Optional per-route authentication guard (populates outChallenge on failure).
        std::function<bool(const HttpRequest&, HttpResponse* outChallenge)> routeAuthGuard{};
        /// @brief Optional per-route completion observer for access logging (statusCode, bytesSent, elapsedSeconds).
        std::function<void(const HttpRequest&, int statusCode, uint64 bytesSent, double elapsedSeconds)> onRequestCompleted{};
    };

    namespace HttpProxyDetail
    {
        inline bool isHopByHopHeader(StringView name) noexcept
        {
            return HttpDetail::equalsIgnoreCase(name, "Connection") ||
                   HttpDetail::equalsIgnoreCase(name, "Keep-Alive") ||
                   HttpDetail::equalsIgnoreCase(name, "Proxy-Authenticate") ||
                   HttpDetail::equalsIgnoreCase(name, "Proxy-Authorization") ||
                   HttpDetail::equalsIgnoreCase(name, "TE") ||
                   HttpDetail::equalsIgnoreCase(name, "Trailers") ||
                   HttpDetail::equalsIgnoreCase(name, "Transfer-Encoding") ||
                   HttpDetail::equalsIgnoreCase(name, "Upgrade");
        }

        inline bool headerContainsToken(StringView headerValue, StringView token) noexcept
        {
            sizetype start = 0;
            while (start <= headerValue.size())
            {
                const sizetype comma = headerValue.indexOf(',', start);
                const StringView part = (comma == StringView::npos)
                                            ? headerValue.sliced(start).trimmed()
                                            : headerValue.sliced(start, comma - start).trimmed();
                if (HttpDetail::equalsIgnoreCase(part, token))
                    return true;
                if (comma == StringView::npos)
                    break;
                start = comma + 1;
            }
            return false;
        }

        inline String buildUpstreamTarget(const HttpRequest& req, const Url& upstreamBase, bool stripPrefix)
        {
            String basePath = upstreamBase.path();
            if (basePath == "/")
                basePath.clear();
            while (basePath.endsWith("/"))
                basePath = basePath.left(basePath.size() - 1);

            String forwardPath = stripPrefix ? req.subPath() : req.path();
            if (forwardPath.isEmpty())
                forwardPath = "/";
            else if (!forwardPath.startsWith("/"))
                forwardPath = "/" + forwardPath;

            String fullTarget = basePath + forwardPath;
            if (fullTarget.isEmpty())
                fullTarget = "/";

            const StringView rawTarget = req.rawTarget().view();
            const auto qCut = rawTarget.splitOnce('?');
            if (qCut && !qCut.second.isEmpty())
                fullTarget += "?" + String(qCut.second);

            return fullTarget;
        }

        inline void bridgeBidirectionalTunnel(TcpSocket& client, TcpSocket& upstream, const AtomicBool& stopFlag)
        {
            Array<char, 16384> ioBuf{};

            while (!stopFlag.load())
            {
                bool didWork = false;

                if (client.bytesAvailable() > 0 || client.waitForReadyRead(5))
                {
                    const sizetype n = client.readInto(ioBuf.data(), ioBuf.size(), 0);
                    if (n == 0)
                        break;
                    if (upstream.write(ioBuf.data(), n, 5000) < 0)
                        break;
                    didWork = true;
                }
                else if (client.state() != TcpSocket::ConnectedState && client.bytesAvailable() == 0)
                {
                    break;
                }

                if (upstream.bytesAvailable() > 0 || upstream.waitForReadyRead(didWork ? 0 : 5))
                {
                    const sizetype n = upstream.readInto(ioBuf.data(), ioBuf.size(), 0);
                    if (n == 0)
                        break;
                    if (client.write(ioBuf.data(), n, 5000) < 0)
                        break;
                    didWork = true;
                }
                else if (upstream.state() != TcpSocket::ConnectedState && upstream.bytesAvailable() == 0)
                {
                    break;
                }
            }

            client.abort();
            upstream.abort();
        }

        class TunnelMultiplexer
        {
        public:
            TunnelMultiplexer() = default;
            ~TunnelMultiplexer() { stop(); }
            TunnelMultiplexer(const TunnelMultiplexer&) = delete;
            TunnelMultiplexer& operator=(const TunnelMultiplexer&) = delete;

            void addTunnel(
                Detail::SocketHandle clientFd,
                Detail::SocketHandle upstreamFd,
                ByteArray initialToUpstream,
                ByteArray initialToClient,
                bool bidirectional
            )
            {
                if (clientFd == Detail::kInvalidSocket || upstreamFd == Detail::kInvalidSocket)
                {
                    if (clientFd != Detail::kInvalidSocket)
                        Detail::closeSocket(clientFd);
                    if (upstreamFd != Detail::kInvalidSocket)
                        Detail::closeSocket(upstreamFd);
                    return;
                }
                Detail::setSocketNonBlocking(clientFd, true);
                Detail::setSocketNonBlocking(upstreamFd, true);

                Thread::Ptr threadToJoin;
                {
                    MutexLocker lock(mutex);
                    if (stopping.load())
                    {
                        Detail::closeSocket(clientFd);
                        Detail::closeSocket(upstreamFd);
                        return;
                    }
                    TunnelSession session;
                    session.clientFd = clientFd;
                    session.upstreamFd = upstreamFd;
                    session.toUpstream = std::move(initialToUpstream);
                    session.toClient = std::move(initialToClient);
                    session.bidirectional = bidirectional;
                    sessions.append(std::move(session));

                    if (!loopRunning)
                    {
                        if (loopThread)
                            threadToJoin = std::move(loopThread);
                        loopRunning = true;
                        loopThread = Thread::create([this](Thread&) { runLoop(); });
                        loopThread->start();
                    }
                }
                if (threadToJoin)
                    threadToJoin->wait();
            }

            std::size_t activeCount() const noexcept
            {
                MutexLocker lock(mutex);
                return sessions.size();
            }

            void stop()
            {
                Thread::Ptr threadToJoin;
                {
                    MutexLocker lock(mutex);
                    stopping.store(true);
                    for (auto& s : sessions)
                        closeSessionLocked(s);
                    sessions.clear();
                    threadToJoin = std::move(loopThread);
                }
                if (threadToJoin)
                    threadToJoin->wait();
            }

        private:
            struct TunnelSession
            {
                Detail::SocketHandle clientFd = Detail::kInvalidSocket;
                Detail::SocketHandle upstreamFd = Detail::kInvalidSocket;
                ByteArray toUpstream;
                sizetype toUpstreamOffset = 0;
                ByteArray toClient;
                sizetype toClientOffset = 0;
                bool bidirectional = true;
            };

            static void closeSessionLocked(TunnelSession& s) noexcept
            {
                if (s.clientFd != Detail::kInvalidSocket)
                {
                    Detail::closeSocket(s.clientFd);
                    s.clientFd = Detail::kInvalidSocket;
                }
                if (s.upstreamFd != Detail::kInvalidSocket)
                {
                    Detail::closeSocket(s.upstreamFd);
                    s.upstreamFd = Detail::kInvalidSocket;
                }
            }

            static bool wouldBlockError() noexcept
            {
#ifdef _WIN32
                const int err = WSAGetLastError();
                return err == WSAEWOULDBLOCK || err == WSAEINTR;
#else
                return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
#endif
            }

            static int sendRaw(Detail::SocketHandle fd, const void* data, sizetype len) noexcept
            {
#ifdef _WIN32
                return ::send(fd, reinterpret_cast<const char*>(data), static_cast<int>(len), 0);
#else
#    ifdef MSG_NOSIGNAL
                return static_cast<int>(::send(fd, data, len, MSG_NOSIGNAL));
#    else
                return static_cast<int>(::send(fd, data, len, 0));
#    endif
#endif
            }

            static int flushBuffer(Detail::SocketHandle fd, ByteArray& buf, sizetype& offset) noexcept
            {
                while (offset < buf.size())
                {
                    const sizetype rem = buf.size() - offset;
                    const int sent = sendRaw(fd, buf.constData() + offset, rem);
                    if (sent > 0)
                        offset += static_cast<sizetype>(sent);
                    else if (sent < 0 && wouldBlockError())
                        return 0;
                    else
                        return -1;
                }
                buf = ByteArray{};
                offset = 0;
                return 1;
            }

            static int pumpDirection(
                Detail::SocketHandle srcFd,
                Detail::SocketHandle dstFd,
                ByteArray& pendingBuf,
                sizetype& pendingOffset,
                char* scratchBuf,
                sizetype scratchCap
            ) noexcept
            {
                if (pendingOffset < pendingBuf.size())
                {
                    const int flushRes = flushBuffer(dstFd, pendingBuf, pendingOffset);
                    if (flushRes <= 0)
                        return flushRes;
                }

#ifdef _WIN32
                const int n = ::recv(srcFd, scratchBuf, static_cast<int>(scratchCap), 0);
#else
                const ssize_t n = ::recv(srcFd, scratchBuf, scratchCap, 0);
#endif
                if (n == 0)
                    return -1;
                if (n < 0)
                    return wouldBlockError() ? 0 : -1;

                sizetype written = 0;
                const sizetype total = static_cast<sizetype>(n);
                while (written < total)
                {
                    const int sent = sendRaw(dstFd, scratchBuf + written, total - written);
                    if (sent > 0)
                        written += static_cast<sizetype>(sent);
                    else if (sent < 0 && wouldBlockError())
                    {
                        pendingBuf = ByteArray(scratchBuf + written, total - written);
                        pendingOffset = 0;
                        return 0;
                    }
                    else
                        return -1;
                }
                return 1;
            }

            void runLoop();

            mutable Mutex mutex;
            List<TunnelSession> sessions;
            Thread::Ptr loopThread;
            bool loopRunning = false;
            AtomicBool stopping{false};
        };

        inline void TunnelMultiplexer::runLoop()
        {
            struct LoopExitGuard
            {
                Mutex& mtx;
                bool& runningFlag;
                ~LoopExitGuard()
                {
                    MutexLocker lock(mtx);
                    runningFlag = false;
                }
            } exitGuard{mutex, loopRunning};

            Array<char, 8192> ioBuf{};
#ifdef _WIN32
            List<WSAPOLLFD> pfds;
            const short errMask = POLLERR | POLLNVAL;
            const short inMask = POLLRDNORM | POLLHUP;
            const short outMask = POLLWRNORM;
#else
            List<struct pollfd> pfds;
            const short errMask = POLLERR | POLLNVAL;
            const short inMask = POLLIN | POLLHUP;
            const short outMask = POLLOUT;
#endif
            while (!stopping.load())
            {
                pfds.clear();
                {
                    MutexLocker lock(mutex);
                    if (sessions.isEmpty())
                        return;

                    pfds.reserve(sessions.size() * 2);
                    for (const auto& s : sessions)
                    {
#ifdef _WIN32
                        WSAPOLLFD cPfd{};
                        cPfd.fd = s.clientFd;
                        cPfd.events = (s.bidirectional && s.toUpstreamOffset >= s.toUpstream.size()) ? POLLRDNORM : 0;
                        if (s.toClientOffset < s.toClient.size())
                            cPfd.events |= POLLWRNORM;
                        pfds.append(cPfd);

                        WSAPOLLFD uPfd{};
                        uPfd.fd = s.upstreamFd;
                        uPfd.events = (s.toClientOffset >= s.toClient.size()) ? POLLRDNORM : 0;
                        if (s.toUpstreamOffset < s.toUpstream.size())
                            uPfd.events |= POLLWRNORM;
                        pfds.append(uPfd);
#else
                        struct pollfd cPfd{};
                        cPfd.fd = s.clientFd;
                        cPfd.events = (s.bidirectional && s.toUpstreamOffset >= s.toUpstream.size()) ? POLLIN : 0;
                        if (s.toClientOffset < s.toClient.size())
                            cPfd.events |= POLLOUT;
                        pfds.append(cPfd);

                        struct pollfd uPfd{};
                        uPfd.fd = s.upstreamFd;
                        uPfd.events = (s.toClientOffset >= s.toClient.size()) ? POLLIN : 0;
                        if (s.toUpstreamOffset < s.toUpstream.size())
                            uPfd.events |= POLLOUT;
                        pfds.append(uPfd);
#endif
                    }
                }

#ifdef _WIN32
                const int ready = ::WSAPoll(pfds.data(), static_cast<ULONG>(pfds.size()), 10);
#else
                const int ready = ::poll(pfds.data(), static_cast<nfds_t>(pfds.size()), 10);
#endif
                if (ready < 0)
                {
                    if (!wouldBlockError())
                        Thread::msleep(5);
                    continue;
                }

                MutexLocker lock(mutex);
                sizetype pfdPairIdx = 0;
                const sizetype maxPairs = pfds.size() / 2;
                for (sizetype i = 0; i < sessions.size() && pfdPairIdx < maxPairs; ++pfdPairIdx)
                {
                    auto& s = sessions[i];
                    const auto& cPfd = pfds[pfdPairIdx * 2];
                    const auto& uPfd = pfds[pfdPairIdx * 2 + 1];
                    bool closed = ((cPfd.revents & errMask) != 0 || (uPfd.revents & errMask) != 0);

                    if (!closed && s.toUpstreamOffset < s.toUpstream.size() && (uPfd.revents & outMask) != 0)
                        closed = (flushBuffer(s.upstreamFd, s.toUpstream, s.toUpstreamOffset) < 0);

                    if (!closed && s.bidirectional && s.toUpstreamOffset >= s.toUpstream.size() && (cPfd.revents & inMask) != 0)
                        closed = (pumpDirection(s.clientFd, s.upstreamFd, s.toUpstream, s.toUpstreamOffset, ioBuf.data(), ioBuf.size()) < 0);

                    if (!closed && s.toClientOffset < s.toClient.size() && (cPfd.revents & outMask) != 0)
                        closed = (flushBuffer(s.clientFd, s.toClient, s.toClientOffset) < 0);

                    if (!closed && s.toClientOffset >= s.toClient.size() && (uPfd.revents & inMask) != 0)
                        closed = (pumpDirection(s.upstreamFd, s.clientFd, s.toClient, s.toClientOffset, ioBuf.data(), ioBuf.size()) < 0);

                    if (!closed && ((cPfd.revents & POLLHUP) != 0 || (uPfd.revents & POLLHUP) != 0) &&
                        s.toClientOffset >= s.toClient.size() && s.toUpstreamOffset >= s.toUpstream.size())
                    {
                        closed = true;
                    }

                    if (closed)
                    {
                        closeSessionLocked(s);
                        sessions.removeAt(i);
                    }
                    else
                    {
                        ++i;
                    }
                }
            }
        }
        class UpstreamConnectionPool
        {
        public:
            std::unique_ptr<TcpSocket> acquire(const String& key, int idleTimeoutMs)
            {
                MutexLocker lock(mutex);
                auto it = buckets.find(key);
                if (it == buckets.end())
                    return nullptr;

                auto& list = it->second;
                while (!list.isEmpty())
                {
                    PooledEntry entry = std::move(list.back());
                    list.pop_back();
                    if (entry.socket && entry.socket->state() == TcpSocket::ConnectedState &&
                        entry.idleTimer.elapsed() <= idleTimeoutMs)
                    {
                        // If the idle socket already has readability (EOF/FIN or stray bytes), discard it immediately.
                        if (!entry.socket->waitForReadyRead(0))
                            return std::move(entry.socket);
                    }
                }
                return nullptr;
            }

            void release(const String& key, std::unique_ptr<TcpSocket> socket, sizetype maxPerHost)
            {
                if (!socket || maxPerHost == 0 || socket->state() != TcpSocket::ConnectedState)
                    return;

                MutexLocker lock(mutex);
                auto& list = buckets[key];
                while (list.size() >= maxPerHost)
                    list.removeAt(0);
                PooledEntry entry;
                entry.socket = std::move(socket);
                entry.idleTimer.start();
                list.append(std::move(entry));
            }

            sizetype totalPooled() const
            {
                MutexLocker lock(mutex);
                sizetype total = 0;
                for (const auto& kv : buckets)
                    total += kv.second.size();
                return total;
            }

            void clear()
            {
                MutexLocker lock(mutex);
                buckets.clear();
            }

        private:
            struct PooledEntry
            {
                std::unique_ptr<TcpSocket> socket;
                ElapsedTimer idleTimer;
            };

            mutable Mutex mutex;
            HashMap<String, List<PooledEntry>> buckets;
        };
    } // namespace HttpProxyDetail

    /// @brief Lightweight HTTP/HLS streaming reverse proxy with upstream load balancing, keep-alive pooling, ACL, rate limiting, and WebSocket tunneling.
    class HttpProxy
    {
    public:
        using AuthGuard = std::function<bool(const HttpRequest&)>;
        using AccessLogger = std::function<void(const String& method, const String& clientPath, const String& upstreamTarget, int statusCode)>;

        struct RouteRule
        {
            String pattern;
            StringList methods;
            Url upstream;
            String upstreamGroupName;
            ProxyOptions options;
            std::shared_ptr<AccessControlList> routeAcl;
            std::shared_ptr<LeakyBucketRateLimiter> routeLimiter;
        };

        HttpProxy() = default;
        ~HttpProxy()
        {
            stop();
        }

        void stop()
        {
            shutdownFlag.store(true);
            upstreamPool.clear();
            tunnelMux.stop();
        }

        std::size_t activeTunnelCount() const noexcept
        {
            return tunnelMux.activeCount();
        }

        sizetype pooledUpstreamConnections() const
        {
            return upstreamPool.totalPooled();
        }

        HttpProxy(const HttpProxy&) = delete;
        HttpProxy& operator=(const HttpProxy&) = delete;

        void addUpstream(UpstreamGroup group)
        {
            if (group.name.isEmpty())
                return;
            auto rt = std::make_shared<UpstreamGroupRuntime>();
            rt->group = std::move(group);
            rt->nodes.resize(rt->group.servers.size());
            MutexLocker lock(mutex);
            upstreams.insert(rt->group.name, std::move(rt));
        }

        void clearConfiguration()
        {
            MutexLocker lock(mutex);
            rules.clear();
            upstreams.clear();
            globalAcl.clear();
            globalLimiter.reset();
            upstreamPool.clear();
        }

        void route(StringView pattern, StringView upstreamUrl, ProxyOptions options = {}, StringList methods = {})
        {
            RouteRule rule;
            rule.pattern = String(pattern);
            rule.methods = std::move(methods);
            rule.upstream = Url(upstreamUrl);
            rule.options = options;
            initRouteSecurity(rule);

            String hostCandidate = rule.upstream.host();
            if (hostCandidate.isEmpty())
            {
                StringView sv = upstreamUrl.trimmed();
                const auto schemeCut = sv.splitOnce("://");
                if (schemeCut)
                    sv = schemeCut.second;
                const auto slashCut = sv.splitOnce('/');
                sv = slashCut ? slashCut.first : sv;
                const auto colonCut = sv.splitOnce(':');
                hostCandidate = String(colonCut ? colonCut.first : sv).trimmed();
            }

            MutexLocker lock(mutex);
            if (!hostCandidate.isEmpty() && upstreams.contains(hostCandidate))
                rule.upstreamGroupName = hostCandidate;
            rules.append(std::move(rule));
        }

        void routeToUpstream(StringView pattern, StringView upstreamGroupName, ProxyOptions options = {}, StringList methods = {})
        {
            RouteRule rule;
            rule.pattern = String(pattern);
            rule.methods = std::move(methods);
            rule.upstreamGroupName = String(upstreamGroupName);
            rule.upstream = Url("http://" + rule.upstreamGroupName + "/");
            rule.options = options;
            initRouteSecurity(rule);

            MutexLocker lock(mutex);
            rules.append(std::move(rule));
        }

        bool allowIp(StringView cidrSpec)
        {
            return globalAcl.addRule(AccessControlList::Action::Allow, cidrSpec);
        }

        bool denyIp(StringView cidrSpec)
        {
            return globalAcl.addRule(AccessControlList::Action::Deny, cidrSpec);
        }

        void setRateLimit(double requestsPerSecond, double burstCapacity = 0.0)
        {
            MutexLocker lock(mutex);
            if (requestsPerSecond <= 0.0)
            {
                globalLimiter.reset();
                return;
            }
            const double burst = burstCapacity > 0.0 ? burstCapacity : (requestsPerSecond * 2.0);
            if (!globalLimiter)
                globalLimiter = std::make_shared<LeakyBucketRateLimiter>(requestsPerSecond, burst);
            else
                globalLimiter->configure(requestsPerSecond, burst);
        }

        void setAuthGuard(AuthGuard guard)
        {
            MutexLocker lock(mutex);
            authGuard = std::move(guard);
        }

        void setAccessLogger(AccessLogger logger)
        {
            MutexLocker lock(mutex);
            accessLogger = std::move(logger);
        }

        void attachTo(HttpServer& server)
        {
            List<RouteRule> snapshot;
            {
                MutexLocker lock(mutex);
                snapshot = rules;
            }

            for (const auto& rule : snapshot)
            {
                server.rawRoute(
                    rule.methods,
                    {rule.pattern},
                    [this, rule](const HttpRequest& req, TcpSocket& clientSocket)
                    {
                        forwardRequest(req, clientSocket, rule);
                    });
            }
        }

    private:
        struct UpstreamNodeState
        {
            int failCount = 0;
            bool unhealthy = false;
            int failTimeoutMs = 10000;
            ElapsedTimer failTimer;
            sizetype activeConns = 0;
        };

        struct UpstreamGroupRuntime
        {
            UpstreamGroup group;
            AtomicSize rrCursor{0};
            Mutex nodeMutex;
            List<UpstreamNodeState> nodes;
        };

        struct UpstreamCandidate
        {
            Url url;
            std::shared_ptr<UpstreamGroupRuntime> runtime;
            sizetype nodeIndex = 0;
        };

        static void initRouteSecurity(RouteRule& rule)
        {
            if (!rule.options.aclRules.isEmpty())
            {
                rule.routeAcl = std::make_shared<AccessControlList>();
                for (const auto& item : rule.options.aclRules)
                    rule.routeAcl->addRule(item.first, item.second.view());
            }
            if (rule.options.rateLimitPerSecond > 0.0)
            {
                const double burst = rule.options.rateLimitBurst > 0.0 ? rule.options.rateLimitBurst
                                                                       : (rule.options.rateLimitPerSecond * 2.0);
                rule.routeLimiter = std::make_shared<LeakyBucketRateLimiter>(rule.options.rateLimitPerSecond, burst);
            }
        }

        List<UpstreamCandidate> selectUpstreamCandidates(const RouteRule& rule)
        {
            List<UpstreamCandidate> result;
            std::shared_ptr<UpstreamGroupRuntime> rt;
            if (!rule.upstreamGroupName.isEmpty())
            {
                MutexLocker lock(mutex);
                auto it = upstreams.find(rule.upstreamGroupName);
                if (it != upstreams.end())
                    rt = it->second;
            }

            if (!rt || rt->group.servers.isEmpty())
            {
                UpstreamCandidate single;
                single.url = rule.upstream;
                result.append(std::move(single));
                return result;
            }

            const sizetype n = rt->group.servers.size();
            List<sizetype> healthyPrimary;
            List<sizetype> healthyBackup;
            List<sizetype> unhealthyAll;

            {
                MutexLocker nlock(rt->nodeMutex);
                for (sizetype i = 0; i < n; ++i)
                {
                    auto& st = rt->nodes[i];
                    if (st.unhealthy && st.failTimer.elapsed() >= st.failTimeoutMs)
                    {
                        st.unhealthy = false;
                        st.failCount = 0;
                    }
                    if (st.unhealthy)
                        unhealthyAll.append(i);
                    else if (rt->group.servers[i].backup)
                        healthyBackup.append(i);
                    else
                        healthyPrimary.append(i);
                }

                auto orderIndices = [&](List<sizetype>& indices) {
                    if (indices.size() <= 1)
                        return;
                    if (rt->group.policy == LoadBalancePolicy::LeastConnections)
                    {
                        for (sizetype i = 0; i < indices.size(); ++i)
                        {
                            for (sizetype j = i + 1; j < indices.size(); ++j)
                            {
                                if (rt->nodes[indices[j]].activeConns < rt->nodes[indices[i]].activeConns)
                                {
                                    const sizetype tmp = indices[i];
                                    indices[i] = indices[j];
                                    indices[j] = tmp;
                                }
                            }
                        }
                    }
                    else
                    {
                        const sizetype start = rt->rrCursor.fetch_add(1) % indices.size();
                        List<sizetype> rotated;
                        rotated.reserve(indices.size());
                        for (sizetype k = 0; k < indices.size(); ++k)
                            rotated.append(indices[(start + k) % indices.size()]);
                        indices = std::move(rotated);
                    }
                };

                orderIndices(healthyPrimary);
                orderIndices(healthyBackup);
            }

            auto appendIndices = [&](const List<sizetype>& indices) {
                for (sizetype idx : indices)
                {
                    UpstreamCandidate cand;
                    cand.url = Url(rt->group.servers[idx].url);
                    cand.runtime = rt;
                    cand.nodeIndex = idx;
                    result.append(std::move(cand));
                }
            };

            appendIndices(healthyPrimary);
            appendIndices(healthyBackup);
            if (result.isEmpty())
                appendIndices(unhealthyAll);
            return result;
        }

        static void markCandidateStart(const UpstreamCandidate& cand)
        {
            if (!cand.runtime)
                return;
            MutexLocker lock(cand.runtime->nodeMutex);
            if (cand.nodeIndex < cand.runtime->nodes.size())
                cand.runtime->nodes[cand.nodeIndex].activeConns += 1;
        }

        static void markCandidateFinished(const UpstreamCandidate& cand, bool failed)
        {
            if (!cand.runtime)
                return;
            MutexLocker lock(cand.runtime->nodeMutex);
            if (cand.nodeIndex >= cand.runtime->nodes.size())
                return;
            auto& st = cand.runtime->nodes[cand.nodeIndex];
            if (st.activeConns > 0)
                st.activeConns -= 1;

            const auto& srv = cand.runtime->group.servers[cand.nodeIndex];
            if (failed)
            {
                st.failCount += 1;
                st.failTimeoutMs = srv.failTimeoutMs > 0 ? srv.failTimeoutMs : 10000;
                const int maxF = srv.maxFails > 0 ? srv.maxFails : 1;
                if (st.failCount >= maxF)
                {
                    st.unhealthy = true;
                    st.failTimer.start();
                }
            }
            else
            {
                st.failCount = 0;
                st.unhealthy = false;
            }
        }

        static String buildUpstreamRequestHeaders(
            const HttpRequest& req,
            const TcpSocket& clientSocket,
            const RouteRule& rule,
            const Url& candUrl,
            bool useTls,
            bool isWebSocketUpgrade,
            bool wantKeepAlive,
            StringView upstreamTarget
        )
        {
            const String host = candUrl.host();
            const uint16 port = static_cast<uint16>(candUrl.port(useTls ? 443 : 80));
            String outReq;
            outReq.reserve(1024);
            outReq += req.method() + " " + String(upstreamTarget) + " HTTP/1.1\r\n";

            const String defaultHost = ((useTls && port == 443) || (!useTls && port == 80))
                                           ? host
                                           : (host + ":" + String::number(port));
            const String origHost = req.header("Host");
            outReq += "Host: " + (rule.options.preserveHost && !origHost.isEmpty() ? origHost : defaultHost) + "\r\n";

            KeyValueList resolvedExtras = rule.options.extraHeaders;
            if (rule.options.dynamicHeaders)
            {
                const KeyValueList dyn = rule.options.dynamicHeaders(req, clientSocket.isEncrypted());
                for (const auto& d : dyn)
                    resolvedExtras.emplace_back(d.first, d.second);
            }

            String existingForwardedFor;
            for (const auto& kv : req.headers())
            {
                if (HttpDetail::equalsIgnoreCase(kv.first.view(), "Host") ||
                    HttpDetail::equalsIgnoreCase(kv.first.view(), "Content-Length"))
                    continue;
                if (HttpDetail::equalsIgnoreCase(kv.first.view(), "X-Forwarded-For"))
                {
                    existingForwardedFor = kv.second;
                    continue;
                }
                if (HttpProxyDetail::isHopByHopHeader(kv.first.view()))
                    continue;
                bool overridden = false;
                for (const auto& extra : resolvedExtras)
                {
                    if (HttpDetail::equalsIgnoreCase(extra.first.view(), kv.first.view()))
                    {
                        overridden = true;
                        break;
                    }
                }
                if (!overridden)
                    outReq += kv.first + ": " + kv.second + "\r\n";
            }

            for (const auto& extra : resolvedExtras)
            {
                if (!extra.first.isEmpty() && !extra.second.isEmpty())
                    outReq += extra.first + ": " + extra.second + "\r\n";
            }

            if (rule.options.addForwardedHeaders)
            {
                const String clientIp = req.peerAddress().toString();
                if (!clientIp.isEmpty())
                {
                    const String xff = existingForwardedFor.isEmpty() ? clientIp : (existingForwardedFor + ", " + clientIp);
                    outReq += "X-Forwarded-For: " + xff + "\r\n";
                    outReq += "X-Real-IP: " + clientIp + "\r\n";
                }
                if (!origHost.isEmpty())
                    outReq += "X-Forwarded-Host: " + origHost + "\r\n";
                outReq += String("X-Forwarded-Proto: ") + (clientSocket.isEncrypted() ? "https" : "http") + "\r\n";
            }

            if (isWebSocketUpgrade)
            {
                outReq += "Connection: Upgrade\r\n";
                outReq += "Upgrade: " + req.header("Upgrade") + "\r\n";
            }
            else
            {
                outReq += wantKeepAlive ? "Connection: keep-alive\r\n" : "Connection: close\r\n";
                if (!req.body().isEmpty() || req.method() == "POST" || req.method() == "PUT" || req.method() == "PATCH")
                    outReq += "Content-Length: " + String::number(req.body().size()) + "\r\n";
            }
            outReq += "\r\n";
            return outReq;
        }

        static std::unique_ptr<TcpSocket> openFreshUpstreamSocket(
            const String& host,
            uint16 port,
            bool useTls,
            const ProxyOptions& options
        )
        {
#ifdef KITE_ENABLE_SSL
            if (useTls)
            {
                auto ssl = std::make_unique<SslSocket>();
                ssl->setPeerVerifyMode(options.verifyUpstreamSsl ? SslSocket::VerifyPeer : SslSocket::VerifyNone);
                ssl->setServerName(host);
                if (!ssl->connectToHostEncrypted(host, port, options.connectTimeoutMs))
                    return nullptr;
                ssl->setReadBufferSize(65536);
                return ssl;
            }
#else
            if (useTls)
                return nullptr;
#endif
            auto tcp = std::make_unique<TcpSocket>();
            if (!tcp->connectToHost(host, port, options.connectTimeoutMs))
                return nullptr;
            tcp->setReadBufferSize(65536);
            return tcp;
        }

        std::unique_ptr<TcpSocket> sendToCandidate(
            const UpstreamCandidate& cand,
            const HttpRequest& req,
            const TcpSocket& clientSocket,
            const RouteRule& rule,
            bool isWebSocketUpgrade,
            bool wantKeepAlive,
            String& outPoolKey,
            bool& outUseTls,
            String& outUpstreamTarget,
            ByteArray& outStatusLine,
            int& outStatusCode
        )
        {
            const String scheme = cand.url.scheme().toLower();
            outUseTls = (scheme == "https" || scheme == "wss");
            const String host = cand.url.host();
            const uint16 port = static_cast<uint16>(cand.url.port(outUseTls ? 443 : 80));
            if (host.isEmpty())
                return nullptr;

            outPoolKey = scheme + "://" + host + ":" + String::number(port);
            outUpstreamTarget = HttpProxyDetail::buildUpstreamTarget(req, cand.url, rule.options.stripPrefix);
            const String outReq = buildUpstreamRequestHeaders(
                req, clientSocket, rule, cand.url, outUseTls, isWebSocketUpgrade, wantKeepAlive, outUpstreamTarget.view()
            );

            for (int attempt = 0; attempt < 2; ++attempt)
            {
                std::unique_ptr<TcpSocket> sock;
                bool fromPool = false;
                if (attempt == 0 && wantKeepAlive)
                {
                    sock = upstreamPool.acquire(outPoolKey, rule.options.idleConnectionTimeoutMs);
                    fromPool = (sock != nullptr);
                }
                if (!sock)
                    sock = openFreshUpstreamSocket(host, port, outUseTls, rule.options);
                if (!sock)
                    return nullptr;

                if (sock->write(outReq.view(), rule.options.ioTimeoutMs) < 0 ||
                    (!req.body().isEmpty() && sock->write(req.body().view(), rule.options.ioTimeoutMs) < 0))
                {
                    if (fromPool)
                        continue;
                    return nullptr;
                }

                outStatusLine = sock->readLine(8192, rule.options.ioTimeoutMs);
                if (outStatusLine.isEmpty())
                {
                    if (fromPool)
                        continue;
                    return nullptr;
                }

                outStatusCode = 0;
                const auto sp1 = outStatusLine.toStringView().trimmed().splitOnce(' ');
                if (sp1)
                {
                    const auto sp2 = sp1.second.trimmed().splitOnce(' ');
                    outStatusCode = String(sp2.first).toInt();
                }
                return sock;
            }
            return nullptr;
        }

        void forwardRequest(const HttpRequest& req, TcpSocket& clientSocket, const RouteRule& rule)
        {
            ElapsedTimer reqTimer;
            reqTimer.start();
            int loggedStatus = 502;
            uint64 loggedBytes = 0;
            bool skipScopeLog = false;
            struct CompletionGuard
            {
                const RouteRule& ruleRef;
                const HttpRequest& reqRef;
                ElapsedTimer& timerRef;
                int& statusRef;
                uint64& bytesRef;
                bool& skipRef;
                ~CompletionGuard()
                {
                    if (!skipRef && ruleRef.options.onRequestCompleted)
                    {
                        const double elapsedSec = static_cast<double>(timerRef.elapsed()) / 1000.0;
                        ruleRef.options.onRequestCompleted(reqRef, statusRef, bytesRef, elapsedSec);
                    }
                }
            } completionGuard{rule, req, reqTimer, loggedStatus, loggedBytes, skipScopeLog};

            const String clientIpStr = req.peerAddress().toString();
            if (!globalAcl.isEmpty() && !globalAcl.isAllowed(clientIpStr.view()))
            {
                loggedStatus = 403;
                loggedBytes = 9;
                clientSocket.write(HttpResponse(403, "Forbidden").serialize(true));
                return;
            }
            if (rule.routeAcl && !rule.routeAcl->isEmpty() && !rule.routeAcl->isAllowed(clientIpStr.view()))
            {
                loggedStatus = 403;
                loggedBytes = 9;
                clientSocket.write(HttpResponse(403, "Forbidden").serialize(true));
                return;
            }

            std::shared_ptr<LeakyBucketRateLimiter> globalLimiterCopy;
            AuthGuard guardCopy;
            {
                MutexLocker lock(mutex);
                globalLimiterCopy = globalLimiter;
                guardCopy = authGuard;
            }

            int retryAfter = 0;
            if (globalLimiterCopy && !globalLimiterCopy->allow(clientIpStr.view(), &retryAfter))
            {
                loggedStatus = 429;
                loggedBytes = 17;
                HttpResponse resp(429, "Too Many Requests");
                resp.setHeader("Retry-After", String::number(retryAfter));
                clientSocket.write(resp.serialize(true));
                return;
            }
            if (rule.routeLimiter && !rule.routeLimiter->allow(clientIpStr.view(), &retryAfter))
            {
                loggedStatus = 429;
                loggedBytes = 17;
                HttpResponse resp(429, "Too Many Requests");
                resp.setHeader("Retry-After", String::number(retryAfter));
                clientSocket.write(resp.serialize(true));
                return;
            }

            if (guardCopy && !guardCopy(req))
            {
                loggedStatus = 401;
                loggedBytes = 12;
                HttpResponse unauth(401, "Unauthorized");
                clientSocket.write(unauth.serialize(true));
                return;
            }
            if (rule.options.routeAuthGuard)
            {
                HttpResponse challenge(401, "Unauthorized");
                if (!rule.options.routeAuthGuard(req, &challenge))
                {
                    loggedStatus = challenge.statusCode();
                    loggedBytes = challenge.body().size();
                    clientSocket.write(challenge.serialize(true));
                    return;
                }
            }

            clientSocket.setReadBufferSize(65536);

            const String upgradeVal = req.header("Upgrade");
            const String connVal = req.header("Connection");
            const bool isWebSocketUpgrade =
                rule.options.allowWebSocketUpgrade &&
                HttpDetail::equalsIgnoreCase(upgradeVal.view(), "websocket") &&
                HttpProxyDetail::headerContainsToken(connVal.view(), "Upgrade");

            const List<UpstreamCandidate> candidates = selectUpstreamCandidates(rule);
            if (candidates.isEmpty())
            {
                clientSocket.write(HttpResponse(502, "Bad Gateway: empty upstream").serialize(true));
                return;
            }

            const bool wantKeepAlive = !isWebSocketUpgrade && rule.options.keepAliveUpstream;
            std::unique_ptr<TcpSocket> upstreamSocket;
            UpstreamCandidate activeCandidate;
            String poolKey;
            bool useTls = false;
            String upstreamTarget;
            ByteArray statusLine;
            int statusCode = 0;

            for (sizetype candIdx = 0; candIdx < candidates.size(); ++candIdx)
            {
                const UpstreamCandidate& cand = candidates[candIdx];
                const bool hasNext = rule.options.failoverOnError && (candIdx + 1 < candidates.size());
                markCandidateStart(cand);
                upstreamSocket = sendToCandidate(
                    cand, req, clientSocket, rule, isWebSocketUpgrade, wantKeepAlive, poolKey, useTls, upstreamTarget,
                    statusLine, statusCode
                );
                if (!upstreamSocket)
                {
                    markCandidateFinished(cand, true);
                    if (hasNext)
                        continue;
                    clientSocket.write(HttpResponse(502, "Bad Gateway: upstream unreachable").serialize(true));
                    return;
                }
                if ((statusCode == 502 || statusCode == 504) && hasNext)
                {
                    upstreamSocket.reset();
                    markCandidateFinished(cand, true);
                    continue;
                }
                activeCandidate = cand;
                break;
            }

            String respHeaderBlock;
            respHeaderBlock.reserve(1024);
            respHeaderBlock += statusLine.toString();

            bool upstreamChunked = false;
            bool upstreamSentClose = false;
            bool hasContentLength = false;
            sizetype contentLength = 0;
            bool upstreamHasContentEncoding = false;
            bool upstreamHasContentRange = false;
            bool upstreamHasVary = false;
            String upstreamContentType;

            while (true)
            {
                const ByteArray line = upstreamSocket->readLine(8192, rule.options.ioTimeoutMs);
                if (line.isEmpty())
                {
                    markCandidateFinished(activeCandidate, true);
                    clientSocket.write(HttpResponse(502, "Bad Gateway: truncated upstream headers").serialize(true));
                    return;
                }
                const StringView trimmed = line.toStringView().trimmed();
                if (trimmed.isEmpty())
                    break;

                const auto cut = trimmed.splitOnce(':');
                if (!cut)
                    continue;

                const StringView hName = cut.first.trimmed();
                const StringView hVal = cut.second.trimmed();

                if (HttpDetail::equalsIgnoreCase(hName, "Connection") &&
                    HttpProxyDetail::headerContainsToken(hVal, "close"))
                {
                    upstreamSentClose = true;
                }
                else if (HttpDetail::equalsIgnoreCase(hName, "Transfer-Encoding") &&
                         HttpDetail::equalsIgnoreCase(hVal, "chunked"))
                {
                    upstreamChunked = true;
                }
                else if (HttpDetail::equalsIgnoreCase(hName, "Content-Length"))
                {
                    sizetype parsedLen = 0;
                    if (HttpDetail::parseStrictContentLength(hVal, parsedLen))
                    {
                        hasContentLength = true;
                        contentLength = parsedLen;
                    }
                    continue;
                }
                else if (HttpDetail::equalsIgnoreCase(hName, "Content-Encoding"))
                {
                    upstreamHasContentEncoding = true;
                }
                else if (HttpDetail::equalsIgnoreCase(hName, "Content-Range"))
                {
                    upstreamHasContentRange = true;
                }
                else if (HttpDetail::equalsIgnoreCase(hName, "Content-Type"))
                {
                    upstreamContentType = String(hVal);
                }
                else if (HttpDetail::equalsIgnoreCase(hName, "Vary"))
                {
                    upstreamHasVary = true;
                }

                if (statusCode == 101 && isWebSocketUpgrade)
                {
                    respHeaderBlock += line.toString();
                }
                else if (rule.options.stripPrefix && rule.options.rewriteLocationRedirects &&
                         (HttpDetail::equalsIgnoreCase(hName, "Location") ||
                          HttpDetail::equalsIgnoreCase(hName, "Content-Location")) &&
                         hVal.startsWith("/") && !hVal.startsWith("//"))
                {
                    String prefix = rule.pattern;
                    if (prefix.endsWith("/*"))
                        prefix = prefix.left(prefix.size() - 2);
                    while (prefix.endsWith("/"))
                        prefix = prefix.left(prefix.size() - 1);

                    respHeaderBlock += String(hName) + ": " + prefix + String(hVal) + "\r\n";
                }
                else if (!HttpProxyDetail::isHopByHopHeader(hName))
                {
                    respHeaderBlock += line.toString();
                }
            }

            loggedStatus = statusCode;
            if (hasContentLength)
                loggedBytes = contentLength;

            if (rule.options.dynamicResponseHeaders)
            {
                const KeyValueList respExtra =
                    rule.options.dynamicResponseHeaders(req, clientSocket.isEncrypted(), statusCode);
                for (const auto& h : respExtra)
                    respHeaderBlock += h.first + ": " + h.second + "\r\n";
            }

            AccessLogger loggerCopy;
            {
                MutexLocker lock(mutex);
                loggerCopy = accessLogger;
            }
            if (loggerCopy)
                loggerCopy(req.method(), req.path(), upstreamTarget, statusCode);

            if (statusCode == 101 && isWebSocketUpgrade)
            {
                respHeaderBlock += "\r\n";
                if (clientSocket.write(respHeaderBlock.view(), rule.options.ioTimeoutMs) < 0)
                    return;

                if (!useTls && !clientSocket.isEncrypted())
                {
                    ByteArray initToUpstream = clientSocket.readAll(0);
                    ByteArray initToClient = upstreamSocket->readAll(0);
                    const Detail::SocketHandle clientFd = clientSocket.releaseSocketDescriptor();
                    const Detail::SocketHandle upstreamFd = upstreamSocket->releaseSocketDescriptor();
                    tunnelMux.addTunnel(
                        clientFd, upstreamFd, std::move(initToUpstream), std::move(initToClient), true
                    );
                    return;
                }

                HttpProxyDetail::bridgeBidirectionalTunnel(clientSocket, *upstreamSocket, shutdownFlag);
                return;
            }

            const bool isHeadReq = HttpDetail::equalsIgnoreCase(req.method().view(), "HEAD");
            constexpr sizetype kMaxProxyAutoGzipBytes = 2u * 1024u * 1024u;
            const bool canAutoGzip =
                rule.options.enableGzip && !isHeadReq && statusCode == 200 && hasContentLength && !upstreamChunked &&
                !upstreamHasContentEncoding && !upstreamHasContentRange && contentLength >= rule.options.gzipMinLength &&
                contentLength <= kMaxProxyAutoGzipBytes &&
                HttpDetail::acceptsGzipEncoding(req.header("Accept-Encoding").view()) &&
                HttpDetail::isCompressibleContentType(upstreamContentType.view());

            if (canAutoGzip)
            {
                ByteArray rawUpstream;
                rawUpstream.reserve(contentLength);
                Array<char, 16384> readBuf{};
                sizetype remaining = contentLength;
                while (remaining > 0 && !shutdownFlag.load())
                {
                    const sizetype toRead = std::min<sizetype>(remaining, readBuf.size());
                    const sizetype n = upstreamSocket->readInto(readBuf.data(), toRead, rule.options.ioTimeoutMs);
                    if (n == 0)
                        break;
                    rawUpstream.append(readBuf.data(), n);
                    remaining -= n;
                }

                const ByteArray gz = Kite::compress(rawUpstream.view(), CompressionFormat::Gzip);
                if (!gz.isEmpty() && gz.size() < rawUpstream.size())
                {
                    respHeaderBlock += "Content-Encoding: gzip\r\n";
                    respHeaderBlock += "Content-Length: " + String::number(gz.size()) + "\r\n";
                    if (!upstreamHasVary)
                        respHeaderBlock += "Vary: Accept-Encoding\r\n";
                    respHeaderBlock += "Connection: close\r\n\r\n";
                    if (clientSocket.write(respHeaderBlock.view(), rule.options.ioTimeoutMs) >= 0)
                        clientSocket.write(gz.view(), rule.options.ioTimeoutMs);
                }
                else
                {
                    respHeaderBlock += "Content-Length: " + String::number(rawUpstream.size()) + "\r\n";
                    respHeaderBlock += "Connection: close\r\n\r\n";
                    if (clientSocket.write(respHeaderBlock.view(), rule.options.ioTimeoutMs) >= 0)
                        clientSocket.write(rawUpstream.view(), rule.options.ioTimeoutMs);
                }
                const bool transferComplete = (rawUpstream.size() == contentLength);
                markCandidateFinished(activeCandidate, !transferComplete);
                if (wantKeepAlive && transferComplete && !upstreamSentClose && !shutdownFlag.load())
                    upstreamPool.release(poolKey, std::move(upstreamSocket), rule.options.maxIdleConnectionsPerHost);
                clientSocket.disconnectFromHost();
                return;
            }

            if (hasContentLength && !upstreamChunked)
                respHeaderBlock += "Content-Length: " + String::number(contentLength) + "\r\n";

            if (upstreamChunked)
                respHeaderBlock += "Transfer-Encoding: chunked\r\n";

            respHeaderBlock += "Connection: close\r\n\r\n";
            if (clientSocket.write(respHeaderBlock.view(), rule.options.ioTimeoutMs) < 0)
                return;

            if (isHeadReq || statusCode == 204 || statusCode == 304)
                return;

            if (upstreamChunked)
            {
                while (!shutdownFlag.load())
                {
                    const ByteArray sizeLine = upstreamSocket->readLine(256, rule.options.ioTimeoutMs);
                    if (sizeLine.isEmpty())
                        break;
                    const ByteArrayView hexView = sizeLine.view().trimmed().splitOnce(';').first.trimmed();
                    if (hexView.isEmpty())
                        break;
                    sizetype chunkBytes = 0;
                    bool validHex = true;
                    for (sizetype i = 0; i < hexView.size(); ++i)
                    {
                        const char c = hexView[i];
                        sizetype nib = 0;
                        if (c >= '0' && c <= '9')
                            nib = static_cast<sizetype>(c - '0');
                        else if (c >= 'a' && c <= 'f')
                            nib = static_cast<sizetype>(10 + (c - 'a'));
                        else if (c >= 'A' && c <= 'F')
                            nib = static_cast<sizetype>(10 + (c - 'A'));
                        else
                        {
                            validHex = false;
                            break;
                        }
                        chunkBytes = (chunkBytes << 4u) | nib;
                    }
                    if (!validHex)
                        break;
                    if (clientSocket.write(sizeLine.view(), rule.options.ioTimeoutMs) < 0)
                        return;
                    if (chunkBytes == 0)
                    {
                        while (true)
                        {
                            const ByteArray tr = upstreamSocket->readLine(1024, rule.options.ioTimeoutMs);
                            if (tr.isEmpty())
                            {
                                clientSocket.write("\r\n", rule.options.ioTimeoutMs);
                                break;
                            }
                            if (clientSocket.write(tr.view(), rule.options.ioTimeoutMs) < 0)
                                return;
                            if (tr.view().trimmed().isEmpty())
                                break;
                        }
                        break;
                    }
                    Array<char, 16384> streamBuf{};
                    sizetype remaining = chunkBytes;
                    while (remaining > 0)
                    {
                        const sizetype toRead = std::min<sizetype>(remaining, streamBuf.size());
                        const sizetype n = upstreamSocket->readInto(streamBuf.data(), toRead, rule.options.ioTimeoutMs);
                        if (n == 0)
                            return;
                        if (clientSocket.write(streamBuf.data(), n, rule.options.ioTimeoutMs) < 0)
                            return;
                        remaining -= n;
                    }
                    const ByteArray crlf = upstreamSocket->readLine(16, rule.options.ioTimeoutMs);
                    if (crlf.isEmpty())
                        break;
                    if (clientSocket.write(crlf.view(), rule.options.ioTimeoutMs) < 0)
                        return;
                }
            }
            else if (hasContentLength)
            {
                Array<char, 16384> streamBuf{};
                sizetype remaining = contentLength;
                bool clientWriteOk = true;
                while (remaining > 0 && !shutdownFlag.load())
                {
                    const sizetype toRead = std::min<sizetype>(remaining, streamBuf.size());
                    const sizetype n = upstreamSocket->readInto(streamBuf.data(), toRead, rule.options.ioTimeoutMs);
                    if (n == 0)
                        break;
                    if (clientSocket.write(streamBuf.data(), n, rule.options.ioTimeoutMs) < 0)
                    {
                        clientWriteOk = false;
                        break;
                    }
                    remaining -= n;
                }
                const bool transferComplete = (remaining == 0);
                markCandidateFinished(activeCandidate, !transferComplete);
                if (wantKeepAlive && transferComplete && clientWriteOk && !upstreamSentClose && !shutdownFlag.load())
                    upstreamPool.release(poolKey, std::move(upstreamSocket), rule.options.maxIdleConnectionsPerHost);
                clientSocket.disconnectFromHost();
                return;
            }
            else if (!useTls && !clientSocket.isEncrypted())
            {
                ByteArray initToClient = upstreamSocket->readAll(0);
                const Detail::SocketHandle clientFd = clientSocket.releaseSocketDescriptor();
                const Detail::SocketHandle upstreamFd = upstreamSocket->releaseSocketDescriptor();
                tunnelMux.addTunnel(clientFd, upstreamFd, ByteArray{}, std::move(initToClient), false);
                return;
            }
            else
            {
                Array<char, 8192> streamBuf{};
                while (!shutdownFlag.load())
                {
                    const sizetype n = upstreamSocket->readInto(streamBuf.data(), streamBuf.size(), rule.options.ioTimeoutMs);
                    if (n == 0)
                        break;
                    if (clientSocket.write(streamBuf.data(), n, rule.options.ioTimeoutMs) < 0)
                        break;
                }
            }
            clientSocket.disconnectFromHost();
        }

        Mutex mutex;
        List<RouteRule> rules;
        HashMap<String, std::shared_ptr<UpstreamGroupRuntime>> upstreams;
        AccessControlList globalAcl;
        std::shared_ptr<LeakyBucketRateLimiter> globalLimiter;
        AuthGuard authGuard;
        AccessLogger accessLogger;
        AtomicBool shutdownFlag{false};
        HttpProxyDetail::UpstreamConnectionPool upstreamPool;
        HttpProxyDetail::TunnelMultiplexer tunnelMux;
    };
} // namespace Kite
