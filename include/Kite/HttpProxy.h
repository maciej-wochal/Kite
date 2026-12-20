// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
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
                    if (loopThread && loopThread->isFinished())
                        threadToJoin = std::move(loopThread);

                    TunnelSession session;
                    session.clientFd = clientFd;
                    session.upstreamFd = upstreamFd;
                    session.toUpstream = std::move(initialToUpstream);
                    session.toClient = std::move(initialToClient);
                    session.bidirectional = bidirectional;
                    sessions.append(std::move(session));

                    if (!loopThread)
                    {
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
            AtomicBool stopping{false};
        };

        inline void TunnelMultiplexer::runLoop()
        {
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
                    {
                        loopThread.reset();
                        return;
                    }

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

                    if (!closed && !s.bidirectional && (cPfd.revents & POLLHUP) != 0)
                        closed = true;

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
    } // namespace HttpProxyDetail
    /// @brief Lightweight HTTP/HLS streaming reverse proxy with WebSocket Upgrade tunneling (e.g. WebRTC signaling).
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
            ProxyOptions options;
        };

        HttpProxy() = default;
        ~HttpProxy()
        {
            shutdownFlag.store(true);
            tunnelMux.stop();
        }

        /// @brief Number of active WebSocket/SSE tunnels currently multiplexed by the poll() loop.
        std::size_t activeTunnelCount() const noexcept
        {
            return tunnelMux.activeCount();
        }

        HttpProxy(const HttpProxy&) = delete;
        HttpProxy& operator=(const HttpProxy&) = delete;

        /// @brief Register a reverse proxy route (e.g. "/webrtc/*" -> "http://127.0.0.1:8889").
        void route(StringView pattern, StringView upstreamUrl, ProxyOptions options = {}, StringList methods = {})
        {
            RouteRule rule;
            rule.pattern = String(pattern);
            rule.methods = std::move(methods);
            rule.upstream = Url(upstreamUrl);
            rule.options = options;

            MutexLocker lock(mutex);
            rules.append(std::move(rule));
        }

        /// @brief Optional authorization callback invoked before opening an upstream connection.
        void setAuthGuard(AuthGuard guard)
        {
            MutexLocker lock(mutex);
            authGuard = std::move(guard);
        }

        /// @brief Optional callback invoked after receiving the upstream HTTP status code.
        void setAccessLogger(AccessLogger logger)
        {
            MutexLocker lock(mutex);
            accessLogger = std::move(logger);
        }

        /// @brief Attach all configured proxy routes to an HttpServer instance.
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
        void forwardRequest(const HttpRequest& req, TcpSocket& clientSocket, const RouteRule& rule)
        {
            AuthGuard guardCopy;
            {
                MutexLocker lock(mutex);
                guardCopy = authGuard;
            }
            if (guardCopy && !guardCopy(req))
            {
                clientSocket.write(HttpResponse(401, "Unauthorized").serialize(true));
                return;
            }

            const String scheme = rule.upstream.scheme().toLower();
            const bool useTls = (scheme == "https" || scheme == "wss");
            const String host = rule.upstream.host();
            const uint16 port = rule.upstream.port(useTls ? 443 : 80);

            if (host.isEmpty())
            {
                clientSocket.write(HttpResponse(502, "Bad Gateway: invalid upstream URL").serialize(true));
                return;
            }

            std::unique_ptr<TcpSocket> upstreamSocket;
#ifdef KITE_ENABLE_SSL
            if (useTls)
            {
                auto ssl = std::make_unique<SslSocket>();
                ssl->setPeerVerifyMode(rule.options.verifyUpstreamSsl ? SslSocket::VerifyPeer : SslSocket::VerifyNone);
                ssl->setServerName(host);
                if (!ssl->connectToHostEncrypted(host, port, rule.options.connectTimeoutMs))
                {
                    clientSocket.write(HttpResponse(502, "Bad Gateway: upstream TLS handshake failed").serialize(true));
                    return;
                }
                upstreamSocket = std::move(ssl);
            }
            else
#else
            if (useTls)
            {
                clientSocket.write(HttpResponse(502, "Bad Gateway: SSL support disabled").serialize(true));
                return;
            }
#endif
            {
                auto tcp = std::make_unique<TcpSocket>();
                if (!tcp->connectToHost(host, port, rule.options.connectTimeoutMs))
                {
                    clientSocket.write(HttpResponse(502, "Bad Gateway: upstream unreachable").serialize(true));
                    return;
                }
                upstreamSocket = std::move(tcp);
            }

            // Cap internal socket read buffers to 64 KiB so large HLS/MP4 segments stream without inflating glibc arenas.
            upstreamSocket->setReadBufferSize(65536);
            clientSocket.setReadBufferSize(65536);

            const String upgradeVal = req.header("Upgrade");
            const String connVal = req.header("Connection");
            const bool isWebSocketUpgrade =
                rule.options.allowWebSocketUpgrade &&
                HttpDetail::equalsIgnoreCase(upgradeVal.view(), "websocket") &&
                HttpProxyDetail::headerContainsToken(connVal.view(), "Upgrade");

            const String upstreamTarget =
                HttpProxyDetail::buildUpstreamTarget(req, rule.upstream, rule.options.stripPrefix);

            String outReq;
            outReq.reserve(1024);
            outReq += req.method() + " " + upstreamTarget + " HTTP/1.1\r\n";

            const String defaultHost = ((useTls && port == 443) || (!useTls && port == 80))
                                           ? host
                                           : (host + ":" + String::number(port));
            const String origHost = req.header("Host");
            outReq += "Host: " + (rule.options.preserveHost && !origHost.isEmpty() ? origHost : defaultHost) + "\r\n";

            String existingForwardedFor;
            for (const auto& kv : req.headers())
            {
                if (HttpDetail::equalsIgnoreCase(kv.first.view(), "Host") ||
                    HttpDetail::equalsIgnoreCase(kv.first.view(), "Content-Length"))
                {
                    continue;
                }
                if (HttpDetail::equalsIgnoreCase(kv.first.view(), "X-Forwarded-For"))
                {
                    existingForwardedFor = kv.second;
                    continue;
                }
                if (HttpProxyDetail::isHopByHopHeader(kv.first.view()))
                    continue;

                outReq += kv.first + ": " + kv.second + "\r\n";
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
                outReq += "Upgrade: " + upgradeVal + "\r\n";
            }
            else
            {
                outReq += "Connection: close\r\n";
                if (!req.body().isEmpty() || req.method() == "POST" || req.method() == "PUT" || req.method() == "PATCH")
                    outReq += "Content-Length: " + String::number(req.body().size()) + "\r\n";
            }

            outReq += "\r\n";

            if (upstreamSocket->write(outReq.view(), rule.options.ioTimeoutMs) < 0)
            {
                clientSocket.write(HttpResponse(502, "Bad Gateway: failed to write request").serialize(true));
                return;
            }
            if (!req.body().isEmpty() && upstreamSocket->write(req.body().view(), rule.options.ioTimeoutMs) < 0)
            {
                clientSocket.write(HttpResponse(502, "Bad Gateway: failed to write body").serialize(true));
                return;
            }
            const ByteArray statusLine = upstreamSocket->readLine(8192, rule.options.ioTimeoutMs);
            if (statusLine.isEmpty())
            {
                clientSocket.write(HttpResponse(504, "Gateway Timeout").serialize(true));
                return;
            }

            int statusCode = 0;
            const auto sp1 = statusLine.toStringView().trimmed().splitOnce(' ');
            if (sp1)
            {
                const auto sp2 = sp1.second.trimmed().splitOnce(' ');
                statusCode = String(sp2.first).toInt();
            }

            String respHeaderBlock;
            respHeaderBlock.reserve(1024);
            respHeaderBlock += statusLine.toString();

            bool upstreamChunked = false;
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

                if (HttpDetail::equalsIgnoreCase(hName, "Transfer-Encoding") &&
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
                while (remaining > 0 && !shutdownFlag.load())
                {
                    const sizetype toRead = std::min<sizetype>(remaining, streamBuf.size());
                    const sizetype n = upstreamSocket->readInto(streamBuf.data(), toRead, rule.options.ioTimeoutMs);
                    if (n == 0)
                        break;
                    if (clientSocket.write(streamBuf.data(), n, rule.options.ioTimeoutMs) < 0)
                        break;
                    remaining -= n;
                }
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
        AuthGuard authGuard;
        AccessLogger accessLogger;
        AtomicBool shutdownFlag{false};
        HttpProxyDetail::TunnelMultiplexer tunnelMux;
    };
} // namespace Kite
