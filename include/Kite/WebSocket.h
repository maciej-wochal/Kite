// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "Network.h"
#include "RandomGenerator.h"
#include "String.h"
#include "Thread.h"
#include "Timer.h"
#include "Url.h"
#include "Uuid.h"

#ifdef KITE_ENABLE_SSL
#include "SslSocket.h"
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
#include <utility>

namespace Kite
{
    namespace WebSocketDetail
    {
        inline Array<uint8, 20> sha1Digest(StringView input) noexcept
        {
            uint32 h0 = 0x67452301u;
            uint32 h1 = 0xEFCDAB89u;
            uint32 h2 = 0x98BADCFEu;
            uint32 h3 = 0x10325476u;
            uint32 h4 = 0xC3D2E1F0u;

            List<uint8> msg(input.begin(), input.end());
            const uint64 bitLen = static_cast<uint64>(msg.size()) * 8u;
            msg.append(0x80u);
            while ((msg.size() % 64u) != 56u)
                msg.append(0x00u);

            for (int shift = 56; shift >= 0; shift -= 8)
                msg.append(static_cast<uint8>((bitLen >> shift) & 0xFFu));

            auto rotl = [](uint32 value, int bits) noexcept -> uint32
            {
                return (value << bits) | (value >> (32 - bits));
            };

            uint32 w[80]{};
            for (sizetype chunk = 0; chunk < msg.size(); chunk += 64u)
            {
                for (sizetype i = 0; i < 16; ++i)
                {
                    const sizetype off = chunk + i * 4u;
                    w[i] = (static_cast<uint32>(msg[off]) << 24) | (static_cast<uint32>(msg[off + 1]) << 16) |
                           (static_cast<uint32>(msg[off + 2]) << 8) | static_cast<uint32>(msg[off + 3]);
                }
                for (int i = 16; i < 80; ++i)
                    w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

                uint32 a = h0;
                uint32 b = h1;
                uint32 c = h2;
                uint32 d = h3;
                uint32 e = h4;

                for (int i = 0; i < 80; ++i)
                {
                    uint32 f = 0;
                    uint32 k = 0;
                    if (i < 20)
                    {
                        f = (b & c) | ((~b) & d);
                        k = 0x5A827999u;
                    }
                    else if (i < 40)
                    {
                        f = b ^ c ^ d;
                        k = 0x6ED9EBA1u;
                    }
                    else if (i < 60)
                    {
                        f = (b & c) | (b & d) | (c & d);
                        k = 0x8F1BBCDCu;
                    }
                    else
                    {
                        f = b ^ c ^ d;
                        k = 0xCA62C1D6u;
                    }

                    const uint32 temp = rotl(a, 5) + f + e + k + w[i];
                    e = d;
                    d = c;
                    c = rotl(b, 30);
                    b = a;
                    a = temp;
                }

                h0 += a;
                h1 += b;
                h2 += c;
                h3 += d;
                h4 += e;
            }

            Array<uint8, 20> out{};
            const uint32 hs[5] = {h0, h1, h2, h3, h4};
            for (sizetype i = 0; i < 5; ++i)
            {
                out[i * 4u] = static_cast<uint8>((hs[i] >> 24) & 0xFFu);
                out[i * 4u + 1u] = static_cast<uint8>((hs[i] >> 16) & 0xFFu);
                out[i * 4u + 2u] = static_cast<uint8>((hs[i] >> 8) & 0xFFu);
                out[i * 4u + 3u] = static_cast<uint8>(hs[i] & 0xFFu);
            }
            return out;
        }

        inline String computeAcceptKey(StringView clientKey)
        {
            String combined(clientKey);
            combined.append("258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
            const auto digest = sha1Digest(combined);
            return ByteArray(digest.data(), digest.size()).toBase64();
        }

        inline String generateClientKey()
        {
            Array<uint8, 16> raw{};
            RandomGenerator::system()->fillRange(raw);
            return ByteArray(raw.data(), raw.size()).toBase64();
        }

        inline ByteArray encodeFrame(uint8 opcode, const void* payload, std::size_t size, bool maskPayload)
        {
            ByteArray frame;
            frame.reserve(size + 14);
            frame.append(static_cast<uint8>(0x80u | (opcode & 0x0Fu)));

            const uint8 maskBit = maskPayload ? 0x80u : 0x00u;
            if (size <= 125u)
            {
                frame.append(static_cast<uint8>(maskBit | static_cast<uint8>(size)));
            }
            else if (size <= 0xFFFFu)
            {
                frame.append(static_cast<uint8>(maskBit | 126u));
                frame.append(static_cast<uint8>((size >> 8) & 0xFFu));
                frame.append(static_cast<uint8>(size & 0xFFu));
            }
            else
            {
                frame.append(static_cast<uint8>(maskBit | 127u));
                const uint64 len64 = size;
                for (int shift = 56; shift >= 0; shift -= 8)
                    frame.append(static_cast<uint8>((len64 >> shift) & 0xFFu));
            }

            const auto* bytes = static_cast<const uint8*>(payload);
            if (maskPayload)
            {
                const uint32 r = RandomGenerator::system()->generate();
                const Array<uint8, 4> mask = {
                    static_cast<uint8>((r >> 24) & 0xFFu),
                    static_cast<uint8>((r >> 16) & 0xFFu),
                    static_cast<uint8>((r >> 8) & 0xFFu),
                    static_cast<uint8>(r & 0xFFu)};
                frame.append(mask.data(), mask.size());
                if (bytes && size > 0)
                {
                    const std::size_t oldSize = frame.size();
                    frame.resize(oldSize + size);
                    auto* dst = frame.dataPtr() + oldSize;
                    for (std::size_t i = 0; i < size; ++i)
                        dst[i] = bytes[i] ^ mask[i & 3u];
                }
            }
            else if (bytes && size > 0)
            {
                frame.append(bytes, size);
            }

            return frame;
        }
    } // namespace WebSocketDetail

    class WebSocketServer;

    /// @brief RFC 6455 WebSocket client and server session with auto-reconnect and ping/pong.
    ///
    /// @code
    /// WebSocket ws;
    /// ws.onTextMessage([](StringView msg) { println("WS: {}", msg); });
    /// ws.open(Url{"ws://localhost:8080/ws"});
    /// ws.sendTextMessage("hello");
    /// @endcode
    class WebSocket : public std::enable_shared_from_this<WebSocket>
    {
    public:
        enum CloseCode : uint16
        {
            CloseCodeNormal = 1000,
            CloseCodeGoingAway = 1001,
            CloseCodeProtocolError = 1002,
            CloseCodeDatatypeNotSupported = 1003,
            CloseCodeMissingStatusCode = 1005,
            CloseCodeAbnormalDisconnection = 1006,
            CloseCodeWrongDatatype = 1007,
            CloseCodePolicyViolated = 1008,
            CloseCodeTooMuchData = 1009,
            CloseCodeMissingExtension = 1010,
            CloseCodeBadOperation = 1011
        };

        enum State
        {
            UnconnectedState = 0,
            ConnectingState = 1,
            ConnectedState = 2,
            ClosingState = 3
        };

        WebSocket() = default;

        WebSocket(const WebSocket&) = delete;
        WebSocket& operator=(const WebSocket&) = delete;

        ~WebSocket()
        {
            m_autoReconnect.store(false);
            close(CloseCodeNormal);
        }

        std::function<void()> onConnected;
        std::function<void()> onDisconnected;
        std::function<void(const String&)> onTextMessageReceived;
        std::function<void(const ByteArray&)> onBinaryMessageReceived;
        std::function<void(int64 elapsedMs, const ByteArray& payload)> onPong;
        std::function<void(const String&)> onError;

        void setVerifySsl(bool verify) noexcept
        {
            m_verifySsl = verify;
        }

        bool verifySsl() const noexcept
        {
            return m_verifySsl;
        }

        void setCaCertificates(StringView caFilePath)
        {
            MutexLocker lock(m_mutex);
            m_caCertificatePath = String(caFilePath);
        }

        String caCertificates() const
        {
            MutexLocker lock(m_mutex);
            return m_caCertificatePath;
        }

        void cancel() noexcept
        {
            m_connectCanceled.store(true);
            close();
        }

        void setCancelToken(CancelToken token) noexcept
        {
            MutexLocker lock(m_mutex);
            m_cancelToken = std::move(token);
        }

        CancelToken cancelToken() const noexcept
        {
            MutexLocker lock(m_mutex);
            return m_cancelToken;
        }

        bool isCanceled() const noexcept
        {
            if (m_connectCanceled.load() || m_manualClose.load())
                return true;
            MutexLocker lock(m_mutex);
            return m_cancelToken.isCanceled();
        }

        void setMaxFrameSize(sizetype maxBytes) noexcept
        {
            m_maxFrameSize = (maxBytes < 1024) ? 1024 : maxBytes;
        }

        sizetype maxFrameSize() const noexcept
        {
            return m_maxFrameSize;
        }

        void setMaxMessageSize(sizetype maxBytes) noexcept
        {
            m_maxMessageSize = (maxBytes < 1024) ? 1024 : maxBytes;
        }

        sizetype maxMessageSize() const noexcept
        {
            return m_maxMessageSize;
        }

        void setRequestHeaders(List<Pair<String, String>> headers)
        {
            MutexLocker lock(m_mutex);
            m_extraHeaders = std::move(headers);
        }

        void setAutoReconnect(bool enabled, int initialDelayMs = 1000, int maxDelayMs = 30000) noexcept
        {
            m_autoReconnect.store(enabled);
            m_reconnectInitialMs = std::max(50, initialDelayMs);
            m_reconnectMaxMs = std::max(m_reconnectInitialMs, maxDelayMs);
        }

        bool autoReconnect() const noexcept
        {
            return m_autoReconnect.load();
        }

        bool open(const Url& url, int timeoutMs = 5000, const std::shared_ptr<AtomicBool>& externalCancelFlag = nullptr)
        {
            if (!url.isValid() || url.isEmpty())
            {
                setError("Invalid WebSocket URL");
                return false;
            }
            const String scheme = url.scheme().toLower();
            if (scheme != "ws" && scheme != "wss")
            {
                setError("WebSocket URL scheme must be ws or wss");
                return false;
            }

            m_manualClose.store(false);
            m_connectCanceled.store(false);
            stopPumpThread();

            auto combinedCancel = std::make_shared<AtomicBool>(false);
            {
                MutexLocker lock(m_mutex);
                m_url = url;
                m_isServerSide = false;
                m_closeCode = CloseCodeNormal;
                m_closeReason.clear();
                m_errorString.clear();
                m_outQueue.clear();
                m_queuedBytes.store(0);
                m_hasPendingPing = false;
                m_latencyMs.store(-1);
                m_activeCancelFlag = combinedCancel;
            }

            if (!connectAndHandshakeClient(url, timeoutMs, combinedCancel, externalCancelFlag))
            {
                MutexLocker lock(m_mutex);
                m_activeCancelFlag.reset();
                return false;
            }

            {
                MutexLocker lock(m_mutex);
                m_activeCancelFlag.reset();
            }

            startPumpThread();
            invokeOnConnected();
            return true;
        }

        int64 sendTextMessage(StringView message)
        {
            if (m_state.load() != ConnectedState)
                return -1;

            ByteArray frame = WebSocketDetail::encodeFrame(0x01u, message.data(), message.size(), !m_isServerSide);
            enqueueFrame(std::move(frame));
            return static_cast<int64>(message.size());
        }

        int64 sendBinaryMessage(ByteArrayView data)
        {
            if (m_state.load() != ConnectedState)
                return -1;

            ByteArray frame = WebSocketDetail::encodeFrame(0x02u, data.data(), data.size(), !m_isServerSide);
            enqueueFrame(std::move(frame));
            return static_cast<int64>(data.size());
        }

        void ping(ByteArrayView payload = {})
        {
            if (m_state.load() != ConnectedState)
                return;

            const std::size_t len = std::min<std::size_t>(payload.size(), 125u);
            {
                MutexLocker lock(m_mutex);
                m_pingTimer.start();
                m_hasPendingPing = true;
            }
            ByteArray frame = WebSocketDetail::encodeFrame(0x09u, payload.bytesData(), len, !m_isServerSide);
            enqueueFrame(std::move(frame));
        }

        void close(CloseCode code = CloseCodeNormal, StringView reason = {})
        {
            m_manualClose.store(true);
            m_connectCanceled.store(true);
            {
                MutexLocker lock(m_mutex);
                if (m_activeCancelFlag)
                    m_activeCancelFlag->store(true);
            }
            State expected = ConnectedState;
            const bool initiatedClose = m_state.compare_exchange_strong(expected, ClosingState);
            if (initiatedClose)
            {
                ByteArray closePayload;
                closePayload.append(static_cast<uint8>((static_cast<uint16>(code) >> 8) & 0xFFu));
                closePayload.append(static_cast<uint8>(static_cast<uint16>(code) & 0xFFu));
                if (!reason.isEmpty())
                {
                    const sizetype rlen = std::min<sizetype>(reason.size(), 123u);
                    closePayload.append(reason.data(), rlen);
                }
                enqueueFrame(
                    WebSocketDetail::encodeFrame(0x08u, closePayload.constData(), closePayload.size(), !m_isServerSide)
                );
            }

            if (Thread::currentThreadId() != m_pumpThreadId.load())
            {
                if (initiatedClose)
                {
                    ElapsedTimer flushTimer;
                    flushTimer.start();
                    while (m_queuedBytes.load() > 0 && flushTimer.elapsed() < 100)
                        Thread::msleep(2);
                }
                stopPumpThread();
                closeUnderlyingSocket();
                {
                    MutexLocker lock(m_mutex);
                    if (initiatedClose)
                    {
                        m_closeCode = code;
                        m_closeReason = reason;
                    }
                    m_outQueue.clear();
                    m_queuedBytes.store(0);
                }
                m_state.store(UnconnectedState);
                if (m_isServerSide)
                    clearCallbacks();
            }
        }

        State state() const noexcept
        {
            return m_state.load();
        }

        bool isValid() const noexcept
        {
            return m_state.load() == ConnectedState;
        }

        std::size_t bytesToWrite() const noexcept
        {
            return m_queuedBytes.load();
        }

        int64_t latencyMs() const noexcept
        {
            return m_latencyMs.load();
        }

        Url requestUrl() const
        {
            MutexLocker lock(m_mutex);
            return m_url;
        }

        HostAddress peerAddress() const
        {
            MutexLocker lock(m_mutex);
            return m_peerAddress;
        }

        uint16 peerPort() const noexcept
        {
            MutexLocker lock(m_mutex);
            return m_peerPort;
        }

        CloseCode closeCode() const noexcept
        {
            MutexLocker lock(m_mutex);
            return m_closeCode;
        }

        String closeReason() const
        {
            MutexLocker lock(m_mutex);
            return m_closeReason;
        }

        String errorString() const
        {
            MutexLocker lock(m_mutex);
            return m_errorString;
        }

    private:
        friend class WebSocketServer;

        static std::shared_ptr<WebSocket>
        createServerSession(std::unique_ptr<TcpSocket> sock, const Url& reqUrl, ByteArrayView initialBytes = {})
        {
            auto ws = std::make_shared<WebSocket>();
            ws->m_isServerSide = true;
            ws->m_url = reqUrl;
            ws->m_peerAddress = sock->peerAddress();
            ws->m_peerPort = sock->peerPort();
            ws->m_tcpSocket = std::move(sock);
            if (!initialBytes.isEmpty())
                ws->m_rxBuffer.append(initialBytes.data(), initialBytes.size());
            ws->m_state.store(ConnectedState);
            return ws;
        }

        void clearCallbacks() noexcept
        {
            MutexLocker lock(m_callbackMutex);
            onConnected = nullptr;
            onDisconnected = nullptr;
            onTextMessageReceived = nullptr;
            onBinaryMessageReceived = nullptr;
            onPong = nullptr;
            onError = nullptr;
        }

        void invokeOnConnected()
        {
            std::function<void()> cb;
            {
                MutexLocker lock(m_callbackMutex);
                cb = onConnected;
            }
            if (cb)
                cb();
        }

        void invokeOnDisconnected()
        {
            std::function<void()> cb;
            {
                MutexLocker lock(m_callbackMutex);
                cb = onDisconnected;
            }
            if (cb)
                cb();
        }

        void invokeOnTextMessage(const String& msg)
        {
            std::function<void(const String&)> cb;
            {
                MutexLocker lock(m_callbackMutex);
                cb = onTextMessageReceived;
            }
            if (cb)
                cb(msg);
        }

        void invokeOnBinaryMessage(const ByteArray& bin)
        {
            std::function<void(const ByteArray&)> cb;
            {
                MutexLocker lock(m_callbackMutex);
                cb = onBinaryMessageReceived;
            }
            if (cb)
                cb(bin);
        }

        void invokeOnPong(int64 elapsedMs, const ByteArray& payload)
        {
            std::function<void(int64, const ByteArray&)> cb;
            {
                MutexLocker lock(m_callbackMutex);
                cb = onPong;
            }
            if (cb)
                cb(elapsedMs, payload);
        }

        void enqueueFrame(ByteArray&& frame)
        {
            const std::size_t sz = frame.size();
            MutexLocker lock(m_mutex);
            m_outQueue.push_back(std::move(frame));
            m_queuedBytes.fetch_add(sz);
        }

        void setError(StringView err)
        {
            const String errStr(err);
            {
                MutexLocker lock(m_mutex);
                m_errorString = errStr;
            }
            std::function<void(const String&)> cb;
            {
                MutexLocker lock(m_callbackMutex);
                cb = onError;
            }
            if (cb)
                cb(errStr);
        }

        bool connectAndHandshakeClient(
            const Url& url,
            int timeoutMs,
            const std::shared_ptr<AtomicBool>& internalCancelFlag = nullptr,
            const std::shared_ptr<AtomicBool>& externalCancelFlag = nullptr
        )
        {
            CancelToken userToken = cancelToken();
            auto isCanceled = [&]() noexcept
            {
                return m_connectCanceled.load() || m_manualClose.load() || userToken.isCanceled() ||
                       (internalCancelFlag && internalCancelFlag->load()) ||
                       (externalCancelFlag && externalCancelFlag->load());
            };

            if (isCanceled())
            {
                m_state.store(UnconnectedState);
                setError("WebSocket connection canceled");
                return false;
            }

            m_state.store(ConnectingState);
            const bool isSecure = (url.scheme().toLower() == "wss");
            const uint16 port = static_cast<uint16>(url.port(isSecure ? 443 : 80));

            String caPathCopy;
            {
                MutexLocker lock(m_mutex);
                caPathCopy = m_caCertificatePath;
            }

            std::unique_ptr<TcpSocket> sock;
            if (isSecure)
            {
#ifdef KITE_ENABLE_SSL
                auto ssl = std::make_unique<SslSocket>();
                ssl->setPeerVerifyMode(m_verifySsl ? SslSocket::VerifyPeer : SslSocket::VerifyNone);
                ssl->setServerName(url.host());
                if (!caPathCopy.isEmpty())
                    ssl->setCaCertificates(caPathCopy);
                if (userToken.isValid())
                    ssl->setCancelToken(userToken);
                else
                    ssl->setCancelFlag(externalCancelFlag ? externalCancelFlag : internalCancelFlag);
                if (!ssl->connectToHostEncrypted(url.host(), port, timeoutMs))
                {
                    m_state.store(UnconnectedState);
                    if (isCanceled())
                        setError("WebSocket connection canceled");
                    else
                        setError(ssl->errorString().isEmpty() ? String("WSS connection failed") : ssl->errorString());
                    return false;
                }
                sock = std::move(ssl);
#else
                m_state.store(UnconnectedState);
                setError("WSS requires KITE_ENABLE_SSL (OpenSSL)");
                return false;
#endif
            }
            else
            {
                auto plain = std::make_unique<TcpSocket>();
                if (userToken.isValid())
                    plain->setCancelToken(userToken);
                if (!plain->connectToHost(url.host(), port, timeoutMs))
                {
                    m_state.store(UnconnectedState);
                    if (isCanceled())
                        setError("WebSocket connection canceled");
                    else
                        setError(plain->errorString().isEmpty() ? String("WS connection failed") : plain->errorString());
                    return false;
                }
                sock = std::move(plain);
            }

            if (isCanceled())
            {
                sock->disconnectFromHost();
                m_state.store(UnconnectedState);
                setError("WebSocket connection canceled");
                return false;
            }

            const String wsKey = WebSocketDetail::generateClientKey();
            const String expectedAccept = WebSocketDetail::computeAcceptKey(wsKey.view());

            String req;
            req.append("GET ");
            req.append(url.pathWithQuery());
            req.append(" HTTP/1.1\r\nHost: ");
            req.append(url.host());
            if ((!isSecure && port != 80) || (isSecure && port != 443))
            {
                req.append(':');
                req.append(String::number(port));
            }
            req.append("\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: ");
            req.append(wsKey);
            req.append("\r\nSec-WebSocket-Version: 13\r\n");

            {
                MutexLocker lock(m_mutex);
                for (const auto& kv : m_extraHeaders)
                {
                    if (kv.first.isEmpty() || kv.first.contains('\r') || kv.first.contains('\n') ||
                        kv.first.contains(':'))
                        continue;
                    String cleanVal;
                    for (char c : kv.second)
                        if (c != '\r' && c != '\n' && c != '\0')
                            cleanVal.append(c);
                    req.append(kv.first);
                    req.append(": ");
                    req.append(cleanVal);
                    req.append("\r\n");
                }
            }
            req.append("\r\n");

            if (sock->write(req.view(), timeoutMs) < 0)
            {
                m_state.store(UnconnectedState);
                setError("WebSocket handshake write failed");
                return false;
            }

            ByteArray rawResp;
            ElapsedTimer timer;
            timer.start();
            while (rawResp.indexOf("\r\n\r\n") == ByteArray::npos)
            {
                if (isCanceled())
                {
                    sock->disconnectFromHost();
                    m_state.store(UnconnectedState);
                    setError("WebSocket connection canceled");
                    return false;
                }
                const int remaining = std::max(1, timeoutMs - static_cast<int>(timer.elapsed()));
                const ByteArray chunk = sock->read(4096, remaining);
                if (chunk.isEmpty())
                {
                    m_state.store(UnconnectedState);
                    if (isCanceled())
                        setError("WebSocket connection canceled");
                    else
                        setError("Incomplete WebSocket handshake response");
                    return false;
                }
                rawResp.append(chunk);
                if (rawResp.size() > 16384)
                {
                    m_state.store(UnconnectedState);
                    setError("WebSocket handshake header too large");
                    return false;
                }
            }

            const auto [headerBlock, extraStr] = rawResp.toStringView().splitOnce("\r\n\r\n");
            const ByteArrayView extraBytes = extraStr.toByteArrayView();

            const auto [statusLine, headerLines] = headerBlock.splitOnce("\r\n");
            if (!statusLine.contains("101"))
            {
                m_state.store(UnconnectedState);
                setError("WebSocket handshake rejected: " + statusLine.toString());
                return false;
            }

            String acceptVal;
            bool hasUpgradeHdr = false;
            bool hasConnectionUpgrade = false;
            for (StringView line : headerLines.lineViews(String::SkipEmptyParts))
            {
                if (const auto hdrCut = line.splitOnce(':'))
                {
                    const StringView k = hdrCut.first.trimmed();
                    const StringView v = hdrCut.second.trimmed();
                    if (String::equalsIgnoreCase(k, "Sec-WebSocket-Accept"))
                        acceptVal = v.toString();
                    else if (String::equalsIgnoreCase(k, "Upgrade") && v.contains("websocket", CaseInsensitive))
                        hasUpgradeHdr = true;
                    else if (String::equalsIgnoreCase(k, "Connection") && v.contains("upgrade", CaseInsensitive))
                        hasConnectionUpgrade = true;
                }
            }

            if (!hasUpgradeHdr || !hasConnectionUpgrade || acceptVal != expectedAccept)
            {
                m_state.store(UnconnectedState);
                setError("Invalid WebSocket handshake response headers");
                return false;
            }

            {
                MutexLocker lock(m_mutex);
                m_peerAddress = sock->peerAddress();
                m_peerPort = sock->peerPort();
                m_rxBuffer.clear();
                if (!extraBytes.isEmpty())
                    m_rxBuffer.append(extraBytes.data(), extraBytes.size());
            }
            {
                MutexLocker ioLock(m_ioMutex);
                m_tcpSocket = std::move(sock);
            }

            m_state.store(ConnectedState);
            return true;
        }

        void closeUnderlyingSocket()
        {
            std::unique_ptr<TcpSocket> sock;
            {
                MutexLocker lock(m_ioMutex);
                sock = std::move(m_tcpSocket);
            }
            if (sock)
                sock->disconnectFromHost();
        }

        void startPumpThread()
        {
            MutexLocker lock(m_threadMutex);
            m_stopPump.store(false);
            m_pumpThread = Thread::create([this](Thread&) { pumpLoop(); });
            m_pumpThread->start();
        }

        void stopPumpThread()
        {
            m_stopPump.store(true);
            Thread::Ptr threadToWait;
            {
                MutexLocker lock(m_threadMutex);
                if (m_pumpThread && Thread::currentThreadId() != m_pumpThreadId.load())
                    threadToWait = std::move(m_pumpThread);
            }
            if (threadToWait)
                threadToWait->wait();
        }

        void pumpLoop()
        {
            auto selfGuard = weak_from_this().lock();
            m_pumpThreadId.store(Thread::currentThreadId());
            uint8 fragOpcode = 0;
            ByteArray fragBuffer;

            while (!m_stopPump.load())
            {
                if (m_state.load() != ConnectedState && m_state.load() != ClosingState)
                {
                    if (!m_isServerSide && m_autoReconnect.load() && !m_manualClose.load())
                    {
                        int delay = m_reconnectInitialMs;
                        while (!m_stopPump.load() && !m_manualClose.load() && m_autoReconnect.load())
                        {
                            Thread::msleep(static_cast<unsigned long>(delay));
                            if (m_stopPump.load() || m_manualClose.load())
                                return;

                            Url target;
                            {
                                MutexLocker lock(m_mutex);
                                target = m_url;
                            }
                            if (connectAndHandshakeClient(target, 5000))
                            {
                                fragOpcode = 0;
                                fragBuffer.clear();
                                invokeOnConnected();
                                break;
                            }
                            delay = std::min(delay * 2, m_reconnectMaxMs);
                        }
                        if (m_state.load() != ConnectedState)
                            return;
                    }
                    else
                    {
                        return;
                    }
                }

                while (true)
                {
                    ByteArray batch;
                    std::size_t dequeuedBytes = 0;
                    {
                        MutexLocker lock(m_mutex);
                        if (m_outQueue.empty())
                            break;
                        batch = std::move(m_outQueue.front());
                        m_outQueue.pop_front();
                        dequeuedBytes = batch.size();
                        constexpr std::size_t kMaxCoalesceBytes = 65536u;
                        while (!m_outQueue.empty() && dequeuedBytes + m_outQueue.front().size() <= kMaxCoalesceBytes)
                        {
                            batch.append(m_outQueue.front());
                            dequeuedBytes += m_outQueue.front().size();
                            m_outQueue.pop_front();
                        }
                    }

                    int64 written = -1;
                    {
                        MutexLocker ioLock(m_ioMutex);
                        if (m_tcpSocket)
                            written = m_tcpSocket->write(batch.constData(), dequeuedBytes, 5000);
                    }
                    m_queuedBytes.fetch_sub(dequeuedBytes);

                    if (written < 0)
                    {
                        handleUnexpectedDisconnect("WebSocket write failed");
                        break;
                    }
                }

                if (m_state.load() == ClosingState && m_queuedBytes.load() == 0)
                {
                    closeUnderlyingSocket();
                    m_state.store(UnconnectedState);
                    invokeOnDisconnected();
                    if (m_isServerSide)
                        clearCallbacks();
                    return;
                }

                ByteArray incoming;
                bool socketClosed = false;
                const int pollMs = (m_queuedBytes.load() > 0) ? 0 : 2;
                {
                    MutexLocker ioLock(m_ioMutex);
                    if (!m_tcpSocket)
                    {
                        socketClosed = true;
                    }
                    else
                    {
                        incoming = m_tcpSocket->read(65536, pollMs);
                        if (incoming.isEmpty() && !m_tcpSocket->isOpen())
                            socketClosed = true;
                    }
                }

                if (!incoming.isEmpty())
                {
                    if (m_rxBuffer.isEmpty())
                        m_rxBuffer = std::move(incoming);
                    else
                        m_rxBuffer.append(incoming);
                    if (!processRxBuffer(fragOpcode, fragBuffer))
                        continue;
                }

                if (socketClosed)
                    handleUnexpectedDisconnect("Remote peer closed WebSocket connection");
            }
        }

        void handleUnexpectedDisconnect(StringView reason)
        {
            closeUnderlyingSocket();
            {
                MutexLocker lock(m_mutex);
                m_outQueue.clear();
                m_queuedBytes.store(0);
                m_rxBuffer.clear();
            }
            const bool wasConnected = (m_state.exchange(UnconnectedState) == ConnectedState);
            if (wasConnected)
            {
                if (!m_manualClose.load())
                    setError(reason);
                invokeOnDisconnected();
                if (m_isServerSide)
                    clearCallbacks();
            }
        }

        bool processRxBuffer(uint8& fragOpcode, ByteArray& fragBuffer)
        {
            sizetype consumedBytes = 0;
            auto compactRxBuffer = [&]()
            {
                if (consumedBytes == 0)
                    return;
                if (consumedBytes >= m_rxBuffer.size())
                    m_rxBuffer.clear();
                else
                    m_rxBuffer.remove(0, consumedBytes);
                consumedBytes = 0;
            };

            while (m_rxBuffer.size() - consumedBytes >= 2)
            {
                const sizetype avail = m_rxBuffer.size() - consumedBytes;
                const auto* buf = m_rxBuffer.constData() + consumedBytes;
                const uint8 b0 = *buf;
                const uint8 b1 = *(buf + 1);
                const bool fin = (b0 & 0x80u) != 0;
                const uint8 opcode = b0 & 0x0Fu;
                const bool masked = (b1 & 0x80u) != 0;
                uint64 payloadLen = b1 & 0x7Fu;
                std::size_t headerSize = 2;

                if (payloadLen == 126u)
                {
                    if (avail < 4)
                        break;
                    payloadLen = (static_cast<uint64>(*(buf + 2)) << 8) | static_cast<uint64>(*(buf + 3));
                    headerSize = 4;
                }
                else if (payloadLen == 127u)
                {
                    if (avail < 10)
                        break;
                    payloadLen = 0;
                    for (int i = 0; i < 8; ++i)
                        payloadLen = (payloadLen << 8) | static_cast<uint64>(*(buf + 2 + i));
                    headerSize = 10;
                }

                if (masked)
                    headerSize += 4;

                auto failProtocol = [&](CloseCode code, const String& errMsg) -> bool
                {
                    if (m_state.load() == ConnectedState)
                    {
                        Array<uint8, 2> closePayload{
                            static_cast<uint8>((static_cast<uint16>(code) >> 8) & 0xFFu),
                            static_cast<uint8>(static_cast<uint16>(code) & 0xFFu)};
                        ByteArray closeFrame = WebSocketDetail::encodeFrame(
                            0x08u, closePayload.data(), closePayload.size(), !m_isServerSide
                        );
                        MutexLocker ioLock(m_ioMutex);
                        if (m_tcpSocket)
                            m_tcpSocket->write(closeFrame.constData(), closeFrame.size(), 500);
                    }
                    m_manualClose.store(true);
                    handleUnexpectedDisconnect(errMsg);
                    return false;
                };

                // RFC 6455 §5.2: RSV1..RSV3 MUST be 0 when no extension is negotiated
                if ((b0 & 0x70u) != 0)
                    return failProtocol(CloseCodeProtocolError, "Non-zero RSV bits without negotiated extension");

                // RFC 6455 §5.1: Server MUST reject unmasked client frames
                if (m_isServerSide && !masked)
                    return failProtocol(CloseCodeProtocolError, "Unmasked WebSocket frame from client");

                // RFC 6455 §5.5: Control frames MUST NOT be fragmented and MUST have payload <= 125 bytes
                if (opcode >= 0x08u && (!fin || payloadLen > 125u))
                    return failProtocol(CloseCodeProtocolError, "Invalid WebSocket control frame");

                // DoS / OOM protection: reject oversized frames before buffering
                if (payloadLen > m_maxFrameSize)
                    return failProtocol(CloseCodeTooMuchData, "WebSocket frame exceeds maxFrameSize");

                if (avail < headerSize + payloadLen)
                    break;

                ByteArray payload;
                if (payloadLen > 0)
                {
                    const auto* src = buf + headerSize;
                    if (masked)
                    {
                        const auto* mask = buf + (headerSize - 4);
                        payload.resize(payloadLen);
                        auto* dst = payload.dataPtr();
                        for (sizetype i = 0; i < payloadLen; ++i)
                            dst[i] = src[i] ^ mask[i & 3u];
                    }
                    else
                    {
                        payload.append(src, payloadLen);
                    }
                }

                consumedBytes += static_cast<sizetype>(headerSize + payloadLen);

                if (opcode == 0x08u)
                {
                    CloseCode code = CloseCodeNormal;
                    String reason;
                    if (payload.size() >= 2)
                    {
                        const auto* pData = payload.constData();
                        code = static_cast<CloseCode>(
                            (static_cast<uint16>(*pData) << 8) | static_cast<uint16>(*(pData + 1))
                        );
                        if (payload.size() > 2)
                            reason = payload.mid(2).toString();
                    }
                    {
                        MutexLocker lock(m_mutex);
                        m_closeCode = code;
                        m_closeReason = reason;
                    }
                    if (m_state.load() == ConnectedState)
                    {
                        ByteArray echoClose = WebSocketDetail::encodeFrame(
                            0x08u, payload.constData(), payload.size(), !m_isServerSide
                        );
                        MutexLocker ioLock(m_ioMutex);
                        if (m_tcpSocket)
                            m_tcpSocket->write(echoClose.constData(), echoClose.size(), 1000);
                    }
                    m_manualClose.store(true);
                    closeUnderlyingSocket();
                    m_state.store(UnconnectedState);
                    invokeOnDisconnected();
                    if (m_isServerSide)
                        clearCallbacks();
                    return false;
                }
                else if (opcode == 0x09u)
                {
                    enqueueFrame(
                        WebSocketDetail::encodeFrame(0x0Au, payload.constData(), payload.size(), !m_isServerSide)
                    );
                }
                else if (opcode == 0x0Au)
                {
                    int64 elapsed = 0;
                    {
                        MutexLocker lock(m_mutex);
                        if (m_hasPendingPing)
                        {
                            elapsed = m_pingTimer.elapsed();
                            m_hasPendingPing = false;
                            m_latencyMs.store(elapsed);
                        }
                    }
                    invokeOnPong(elapsed, payload);
                }
                else if (opcode == 0x01u || opcode == 0x02u || opcode == 0x00u)
                {
                    if (opcode != 0x00u)
                    {
                        if (fragOpcode != 0)
                            return failProtocol(
                                CloseCodeProtocolError, "New data frame received while fragmented message is active"
                            );
                        if (payload.size() > m_maxMessageSize)
                            return failProtocol(CloseCodeTooMuchData, "WebSocket message exceeds maxMessageSize");
                        fragOpcode = opcode;
                        fragBuffer = std::move(payload);
                    }
                    else
                    {
                        if (fragOpcode == 0)
                            return failProtocol(CloseCodeProtocolError, "Unexpected WebSocket continuation frame");
                        if (fragBuffer.size() + payload.size() > m_maxMessageSize)
                        {
                            m_manualClose.store(true);
                            handleUnexpectedDisconnect("Fragmented WebSocket message exceeds maxMessageSize");
                            return false;
                        }
                        fragBuffer.append(payload);
                    }

                    if (fin)
                    {
                        if (fragOpcode == 0x01u)
                            invokeOnTextMessage(fragBuffer.toString());
                        else if (fragOpcode == 0x02u)
                            invokeOnBinaryMessage(fragBuffer);
                        fragOpcode = 0;
                        fragBuffer.clear();
                    }
                }
            }
            compactRxBuffer();
            return true;
        }

        mutable Mutex m_mutex;
        mutable Mutex m_ioMutex;
        mutable Mutex m_threadMutex;
        mutable Mutex m_callbackMutex;
        Url m_url;
        HostAddress m_peerAddress;
        uint16 m_peerPort = 0;
        std::unique_ptr<TcpSocket> m_tcpSocket;
        std::deque<ByteArray> m_outQueue;
        ByteArray m_rxBuffer;
        List<Pair<String, String>> m_extraHeaders;
        String m_closeReason;
        String m_errorString;
        CloseCode m_closeCode = CloseCodeNormal;
        ElapsedTimer m_pingTimer;
        AtomicInt64 m_latencyMs{-1};
        bool m_hasPendingPing = false;
        bool m_isServerSide = false;
        bool m_verifySsl = true;
        std::size_t m_maxFrameSize = 16u * 1024u * 1024u;
        std::size_t m_maxMessageSize = 64u * 1024u * 1024u;
        int m_reconnectInitialMs = 1000;
        int m_reconnectMaxMs = 30000;
        Atomic<State> m_state{UnconnectedState};
        AtomicSize m_queuedBytes{0};
        String m_caCertificatePath;
        CancelToken m_cancelToken = CancelToken::none();
        std::shared_ptr<AtomicBool> m_activeCancelFlag;
        AtomicBool m_stopPump{false};
        AtomicBool m_manualClose{false};
        AtomicBool m_connectCanceled{false};
        AtomicBool m_autoReconnect{false};
        Atomic<std::uintptr_t> m_pumpThreadId{0};
        Thread::Ptr m_pumpThread;
    };

    class WebSocketServer
    {
    public:
        enum SslMode
        {
            NonSecureMode = 0,
            SecureMode = 1
        };

        explicit WebSocketServer(String serverName = "KiteWebSocketServer", SslMode secureMode = NonSecureMode)
            : m_serverName(std::move(serverName)), m_sslMode(secureMode)
        {
        }

        WebSocketServer(const WebSocketServer&) = delete;
        WebSocketServer& operator=(const WebSocketServer&) = delete;

        ~WebSocketServer()
        {
            close();
        }

        std::function<void(std::shared_ptr<WebSocket>)> onNewConnection;

        String serverName() const
        {
            return m_serverName;
        }

        SslMode secureMode() const noexcept
        {
            return m_sslMode;
        }

#ifdef KITE_ENABLE_SSL
        void setCertificateFiles(String certPath, String keyPath)
        {
            m_certPath = std::move(certPath);
            m_keyPath = std::move(keyPath);
        }
#endif

        bool listen(const HostAddress& address = HostAddress::Any, uint16 port = 0)
        {
            if (isListening())
                return true;

            if (m_sslMode == SecureMode)
            {
#ifndef KITE_ENABLE_SSL
                m_errorString = "SecureMode requires KITE_ENABLE_SSL (OpenSSL)";
                return false;
#else
                if (m_certPath.isEmpty() || m_keyPath.isEmpty())
                {
                    m_errorString = "SSL certificate and key files must be set for SecureMode";
                    return false;
                }
#endif
            }

            if (!m_tcpServer.listen(address, port))
            {
                m_errorString = m_tcpServer.errorString();
                return false;
            }

            m_running.store(true);
            m_acceptThread = Thread::create([this](Thread&) { acceptLoop(); });
            m_acceptThread->start();
            return true;
        }

        void close()
        {
            m_running.store(false);
            m_tcpServer.close();
            if (m_acceptThread)
            {
                m_acceptThread->wait();
                m_acceptThread.reset();
            }

            List<std::shared_ptr<WebSocket>> activeClients;
            {
                MutexLocker lock(m_mutex);
                activeClients = std::move(m_activeClients);
                m_activeClients.clear();
                m_pendingConnections.clear();
            }
            for (auto& c : activeClients)
            {
                if (c)
                    c->close(WebSocket::CloseCodeGoingAway, "Server shutting down");
            }
        }

        bool isListening() const noexcept
        {
            return m_running.load() && m_tcpServer.isListening();
        }

        uint16 serverPort() const noexcept
        {
            return m_tcpServer.serverPort();
        }

        HostAddress serverAddress() const noexcept
        {
            return m_tcpServer.serverAddress();
        }

        bool hasPendingConnections() const noexcept
        {
            MutexLocker lock(m_mutex);
            return !m_pendingConnections.empty();
        }

        std::shared_ptr<WebSocket> nextPendingConnection()
        {
            MutexLocker lock(m_mutex);
            if (m_pendingConnections.empty())
                return nullptr;
            auto conn = std::move(m_pendingConnections.front());
            m_pendingConnections.pop_front();
            return conn;
        }

        List<std::shared_ptr<WebSocket>> clients() const
        {
            MutexLocker lock(m_mutex);
            List<std::shared_ptr<WebSocket>> alive;
            alive.reserve(m_activeClients.size());
            for (const auto& c : m_activeClients)
            {
                if (c && c->isValid())
                    alive.push_back(c);
            }
            return alive;
        }

        void broadcastText(StringView message)
        {
            pruneDisconnectedClients();
            for (auto& c : clients())
                c->sendTextMessage(message);
        }

        std::size_t broadcastBinary(ByteArrayView data, std::size_t maxClientQueueBytes = 0)
        {
            pruneDisconnectedClients();
            std::size_t sentCount = 0;
            for (auto& c : clients())
            {
                if (maxClientQueueBytes > 0 && c->bytesToWrite() > maxClientQueueBytes)
                    continue;
                if (c->sendBinaryMessage(data) >= 0)
                    ++sentCount;
            }
            return sentCount;
        }

        String errorString() const
        {
            return m_errorString;
        }

        void setMaxClients(sizetype maxClients)
        {
            MutexLocker lock(m_mutex);
            m_maxClients = maxClients;
        }

        sizetype maxClients() const
        {
            MutexLocker lock(m_mutex);
            return m_maxClients;
        }

        sizetype activeClientCount() const
        {
            MutexLocker lock(m_mutex);
            return m_activeClients.size();
        }

    private:
        void pruneDisconnectedClients()
        {
            MutexLocker lock(m_mutex);
            m_activeClients.removeIf([](const std::shared_ptr<WebSocket>& c) { return !c || !c->isValid(); });
        }

        void acceptLoop()
        {
            while (m_running.load())
            {
                if (!m_tcpServer.waitForNewConnection(50))
                    continue;

                auto rawClient = m_tcpServer.nextPendingConnection();
                if (!rawClient)
                    continue;

                std::unique_ptr<TcpSocket> clientSock;
                if (m_sslMode == SecureMode)
                {
#ifdef KITE_ENABLE_SSL
                    const Detail::SocketHandle rawFd = rawClient->releaseSocketDescriptor();
                    if (rawFd == Detail::kInvalidSocket)
                        continue;
                    auto ssl = std::make_unique<SslSocket>(rawFd);
                    ssl->setLocalCertificate(m_certPath);
                    ssl->setPrivateKey(m_keyPath);
                    if (!ssl->startServerEncryption(5000))
                        continue;
                    clientSock = std::move(ssl);
#else
                    continue;
#endif
                }
                else
                {
                    clientSock = std::move(rawClient);
                }

                ByteArray rawReq;
                ElapsedTimer timer;
                timer.start();
                while (rawReq.indexOf("\r\n\r\n") == ByteArray::npos && timer.elapsed() < 5000)
                {
                    const ByteArray chunk = clientSock->read(4096, 500);
                    if (chunk.isEmpty())
                        break;
                    rawReq.append(chunk);
                    if (rawReq.size() > 16384)
                        break;
                }

                const auto reqCut = rawReq.toStringView().splitOnce("\r\n\r\n");
                if (!reqCut)
                {
                    clientSock->disconnectFromHost();
                    continue;
                }

                const StringView headerBlock = reqCut.first;
                const ByteArrayView extraBytes = reqCut.second.toByteArrayView();

                const auto [reqLine, headerLines] = headerBlock.splitOnce("\r\n");
                String path = "/";
                if (const auto methodCut = reqLine.splitOnce(' '))
                    path = methodCut.second.splitOnce(' ').first.toString();

                String wsKey;
                String hostHeader = "localhost";
                bool hasUpgrade = false;
                for (StringView line : headerLines.lineViews(String::SkipEmptyParts))
                {
                    if (const auto hdrCut = line.splitOnce(':'))
                    {
                        const StringView k = hdrCut.first.trimmed();
                        const StringView v = hdrCut.second.trimmed();
                        if (String::equalsIgnoreCase(k, "Sec-WebSocket-Key"))
                            wsKey = v.toString();
                        else if (String::equalsIgnoreCase(k, "Host"))
                            hostHeader = v.toString();
                        else if (String::equalsIgnoreCase(k, "Upgrade") && v.contains("websocket", CaseInsensitive))
                            hasUpgrade = true;
                    }
                }

                if (!hasUpgrade || wsKey.isEmpty())
                {
                    const StringView badReq = "HTTP/1.1 400 Bad Request\r\nConnection: close\r\n\r\n";
                    clientSock->write(badReq, 1000);
                    clientSock->disconnectFromHost();
                    continue;
                }

                const String acceptKey = WebSocketDetail::computeAcceptKey(wsKey);
                String resp;
                resp.append("HTTP/1.1 101 Switching Protocols\r\n");
                resp.append("Upgrade: websocket\r\n");
                resp.append("Connection: Upgrade\r\n");
                resp.append("Sec-WebSocket-Accept: ");
                resp.append(acceptKey);
                resp.append("\r\n");
                if (!m_serverName.isEmpty())
                {
                    resp.append("Server: ");
                    resp.append(m_serverName);
                    resp.append("\r\n");
                }
                resp.append("\r\n");

                if (clientSock->write(resp.view(), 2000) < 0)
                {
                    clientSock->disconnectFromHost();
                    continue;
                }

                pruneDisconnectedClients();
                {
                    MutexLocker lock(m_mutex);
                    if (m_activeClients.size() >= m_maxClients)
                    {
                        clientSock->disconnectFromHost();
                        continue;
                    }
                }

                const String scheme = (m_sslMode == SecureMode) ? "wss" : "ws";
                const Url fullUrl(scheme + "://" + hostHeader + path);
                auto wsClient = WebSocket::createServerSession(std::move(clientSock), fullUrl, extraBytes);

                {
                    MutexLocker lock(m_mutex);
                    if (m_activeClients.size() >= m_maxClients)
                    {
                        wsClient->close(WebSocket::CloseCodeGoingAway, "Server client limit reached");
                        continue;
                    }
                    m_activeClients.append(wsClient);
                    if (!onNewConnection)
                        m_pendingConnections.push_back(wsClient);
                }

                if (onNewConnection)
                    onNewConnection(wsClient);

                wsClient->startPumpThread();
            }
        }

        String m_serverName;
        SslMode m_sslMode = NonSecureMode;
        String m_certPath;
        String m_keyPath;
        String m_errorString;
        TcpServer m_tcpServer;
        AtomicBool m_running{false};
        Thread::Ptr m_acceptThread;
        mutable Mutex m_mutex;
        std::size_t m_maxClients = 1024;
        std::deque<std::shared_ptr<WebSocket>> m_pendingConnections;
        List<std::shared_ptr<WebSocket>> m_activeClients;
    };

    enum class MqttQoS : uint8
    {
        AtMostOnce = 0,
        AtLeastOnce = 1,
        ExactlyOnce = 2
    };

    struct MqttWill
    {
        String topic;
        ByteArray payload;
        MqttQoS qos = MqttQoS::AtMostOnce;
        bool retain = false;
    };

    struct MqttMessage
    {
        String topic;
        ByteArray payload;
        MqttQoS qos = MqttQoS::AtMostOnce;
        bool retain = false;
        bool duplicate = false;
        uint16 packetId = 0;

        String payloadText() const
        {
            return String(payload.toStdStringView());
        }
    };

    struct MqttConnectOptions
    {
        String clientId;
        String username;
        String password;
        uint16 keepAliveSeconds = 60;
        bool cleanSession = true;
        int connectTimeoutMs = 5000;
        int ackTimeoutMs = 3000;
        bool autoReconnect = true;
        int reconnectDelayMs = 1000;
        bool useTls = false;
        bool verifyPeer = true;
        String caCertificatesPath;
        String clientCertificatePath;
        String privateKeyPath;
        String serverName;
        MqttWill will;
        CancelToken cancelToken = CancelToken::none();
    };

    class MqttTopicMatcher
    {
    public:
        static bool matches(StringView filter, StringView topic)
        {
            if (filter.isEmpty() || topic.isEmpty())
                return false;

            // MQTT 3.1.1 [MQTT-4.7.2-1]: '+' or '#' at root must not match '$'-prefixed topics
            if (topic.startsWith("$") && (filter.startsWith("+") || filter.startsWith("#")))
                return false;

            const String filterStr(filter);
            const String topicStr(topic);
            const StringList filterLevels = filterStr.split('/', KeepEmptyParts);
            const StringList topicLevels = topicStr.split('/', KeepEmptyParts);

            const sizetype fCount = filterLevels.size();
            const sizetype tCount = topicLevels.size();

            for (sizetype i = 0; i < fCount; ++i)
            {
                const String& fLevel = filterLevels[i];
                if (fLevel == "#")
                    return (i + 1 == fCount);

                if (i >= tCount)
                    return false;

                if (fLevel != "+" && fLevel != topicLevels[i])
                    return false;
            }

            return fCount == tCount;
        }
    };

    namespace MqttDetail
    {
        inline void appendUint16(ByteArray& out, uint16 v)
        {
            out.append(static_cast<char>((v >> 8) & 0xFFu));
            out.append(static_cast<char>(v & 0xFFu));
        }

        inline void appendUtf8(ByteArray& out, StringView str)
        {
            const uint16 len = static_cast<uint16>(std::min<sizetype>(str.size(), 65535u));
            appendUint16(out, len);
            if (len > 0)
                out.append(str.data(), len);
        }

        inline void appendBinary(ByteArray& out, ByteArrayView data)
        {
            const uint16 len = static_cast<uint16>(std::min<sizetype>(data.size(), 65535u));
            appendUint16(out, len);
            if (len > 0)
                out.append(data.data(), len);
        }

        inline void appendRemainingLength(ByteArray& out, uint32 length)
        {
            do
            {
                uint8 encoded = static_cast<uint8>(length % 128u);
                length /= 128u;
                if (length > 0)
                    encoded |= 0x80u;
                out.append(static_cast<char>(encoded));
            } while (length > 0);
        }

        inline bool readUint16(ByteArrayView buf, sizetype& pos, uint16& out) noexcept
        {
            if (pos + 2u > buf.size())
                return false;
            out = (static_cast<uint16>(static_cast<uint8>(buf[pos])) << 8) |
                  static_cast<uint8>(buf[pos + 1u]);
            pos += 2u;
            return true;
        }

        inline bool readUtf8(ByteArrayView buf, sizetype& pos, String& out)
        {
            uint16 len = 0;
            if (!readUint16(buf, pos, len))
                return false;
            if (pos + len > buf.size())
                return false;
            out = String(buf.data() + pos, len);
            pos += len;
            return true;
        }

        inline bool readBinary(ByteArrayView buf, sizetype& pos, ByteArray& out)
        {
            uint16 len = 0;
            if (!readUint16(buf, pos, len))
                return false;
            if (pos + len > buf.size())
                return false;
            out = ByteArray(buf.data() + pos, len);
            pos += len;
            return true;
        }
    } // namespace MqttDetail

    /// @brief MQTT 3.1.1 client supporting QoS 0/1/2, topic wildcards, and channel or callback delivery.
    ///
    /// @code
    /// MqttClient mqtt;
    /// mqtt.onMessage([](const MqttMessage& m) { println("{}: {}", m.topic, m.payloadText()); });
    /// mqtt.connectToHost("localhost", 1883);
    /// mqtt.subscribe("sensors/#");
    /// @endcode
    class MqttClient
    {
    public:
        using MessageHandler = std::function<void(const MqttMessage&)>;

        MqttClient() = default;
        MqttClient(const MqttClient&) = delete;
        MqttClient& operator=(const MqttClient&) = delete;

        ~MqttClient() { disconnect(); }

        void onMessage(MessageHandler handler)
        {
            MutexLocker lock(m_mutex);
            m_globalHandler = std::move(handler);
        }

        void onConnected(std::function<void()> handler)
        {
            MutexLocker lock(m_mutex);
            m_onConnected = std::move(handler);
        }

        void onDisconnected(std::function<void()> handler)
        {
            MutexLocker lock(m_mutex);
            m_onDisconnected = std::move(handler);
        }

        void setCancelToken(CancelToken token) noexcept
        {
            MutexLocker lock(m_mutex);
            m_cancelToken = std::move(token);
        }

        CancelToken cancelToken() const noexcept
        {
            MutexLocker lock(m_mutex);
            return m_cancelToken;
        }

        bool isCanceled() const noexcept
        {
            MutexLocker lock(m_mutex);
            return m_cancelToken.isCanceled() || m_options.cancelToken.isCanceled();
        }

        Channel<MqttMessage> messages() const noexcept { return m_channel; }
        bool isConnected() const noexcept { return m_connected.load(); }

        String lastError() const
        {
            MutexLocker lock(m_mutex);
            return m_lastError;
        }

        bool connect(const Url& url, MqttConnectOptions options = {})
        {
            const String scheme = url.scheme().trimmed().toLower();
            if (!url.isValid() || url.host().trimmed().isEmpty())
            {
                setLastError("Invalid MQTT URL");
                return false;
            }
            if (!scheme.isEmpty() && scheme != "mqtt" && scheme != "mqtts" && scheme != "tcp" && scheme != "ssl" && scheme != "tls")
            {
                setLastError("Unsupported MQTT URL scheme: " + url.scheme());
                return false;
            }

            if (scheme == "mqtts" || scheme == "ssl" || scheme == "tls")
                options.useTls = true;
            else if (scheme == "mqtt" || scheme == "tcp")
                options.useTls = false;

            if (!url.userName().isEmpty() && options.username.isEmpty())
                options.username = url.userName();
            if (!url.password().isEmpty() && options.password.isEmpty())
                options.password = url.password();

            const int defaultPort = options.useTls ? 8883 : 1883;
            const uint16 resolvedPort = static_cast<uint16>(url.port(defaultPort));
            return connectToHostImpl(url.host(), resolvedPort, std::move(options));
        }

        bool connect(StringView hostOrUrl, uint16 port = 1883, MqttConnectOptions options = {})
        {
            const StringView trimmed = hostOrUrl.trimmed();
            if (trimmed.contains("://"))
                return connect(Url(trimmed), std::move(options));
            return connectToHostImpl(trimmed, port, std::move(options));
        }

        bool connectToHost(StringView hostOrUrl, uint16 port = 1883, MqttConnectOptions options = {})
        {
            return connect(hostOrUrl, port, std::move(options));
        }

        void disconnect()
        {
            m_stopRequested.store(true);
            {
                MutexLocker lock(m_ioMutex);
                if (m_socket && m_socket->isOpen() && m_connected.load())
                {
                    const uint8 pkt[2] = {0xE0u, 0x00u};
                    (void)m_socket->write(pkt, sizeof(pkt), 500);
                }
                if (m_socket)
                    m_socket->abort();
            }
            m_connected.store(false);
            m_ackCv.wakeAll();
            if (m_worker)
            {
                m_worker->wait();
                m_worker.reset();
            }
            {
                MutexLocker lock(m_ioMutex);
                m_socket.reset();
            }
        }

        bool publish(
            StringView topic,
            ByteArrayView payload,
            MqttQoS qos = MqttQoS::AtMostOnce,
            bool retain = false,
            Timeout timeout = Timeout{5000}
        )
        {
            if (!m_connected.load() || topic.isEmpty())
                return false;

            const uint16 pktId = (qos == MqttQoS::AtMostOnce) ? 0 : nextPacketId();
            uint8 header = 0x30u | static_cast<uint8>((static_cast<uint8>(qos) & 0x03u) << 1);
            if (retain)
                header |= 0x01u;

            ByteArray body;
            MqttDetail::appendUtf8(body, topic);
            if (qos != MqttQoS::AtMostOnce)
                MqttDetail::appendUint16(body, pktId);
            body.append(payload.data(), payload.size());

            ByteArray packet;
            packet.append(static_cast<char>(header));
            MqttDetail::appendRemainingLength(packet, static_cast<uint32>(body.size()));
            packet.append(body);

            if (qos != MqttQoS::AtMostOnce)
            {
                MutexLocker lock(m_mutex);
                m_pendingPubAcks.remove(pktId);
            }
            {
                MutexLocker ioLock(m_ioMutex);
                if (!m_socket || !m_socket->isOpen())
                    return false;
                if (m_socket->write(packet.view(), timeout.milliseconds) != static_cast<int64>(packet.size()))
                    return false;
                m_lastTxTimer.start();
            }

            if (qos == MqttQoS::AtMostOnce)
                return true;

            MutexLocker lock(m_mutex);
            const unsigned long waitMs = timeout.milliseconds < 0 ? 30000UL : static_cast<unsigned long>(timeout.milliseconds);
            return m_ackCv.wait(m_mutex, waitMs, [this, pktId]() {
                return m_stopRequested.load() || !m_connected.load() || m_pendingPubAcks.contains(pktId);
            }) && m_pendingPubAcks.contains(pktId);
        }

        bool publish(
            StringView topic,
            const char* payload,
            MqttQoS qos = MqttQoS::AtMostOnce,
            bool retain = false,
            Timeout timeout = Timeout{5000}
        )
        {
            return publish(topic, ByteArrayView(payload), qos, retain, timeout);
        }

        bool publish(
            StringView topic,
            const String& payload,
            MqttQoS qos = MqttQoS::AtMostOnce,
            bool retain = false,
            Timeout timeout = Timeout{5000}
        )
        {
            return publish(topic, ByteArrayView(payload.data(), payload.size()), qos, retain, timeout);
        }

        bool subscribe(
            StringView topicFilter,
            MqttQoS maxQos = MqttQoS::AtLeastOnce,
            MessageHandler handler = nullptr,
            Timeout timeout = Timeout{5000}
        )
        {
            if (topicFilter.isEmpty())
                return false;

            const String filterStr(topicFilter);
            {
                MutexLocker lock(m_mutex);
                bool updated = false;
                for (auto& sub : m_subscriptions)
                {
                    if (sub.filter == filterStr)
                    {
                        sub.qos = maxQos;
                        if (handler)
                            sub.handler = std::move(handler);
                        updated = true;
                        break;
                    }
                }
                if (!updated)
                    m_subscriptions.append(SubscriptionEntry{filterStr, maxQos, std::move(handler)});
            }

            if (!m_connected.load())
                return false;

            return sendSubscribeAndWait(filterStr, maxQos, timeout.milliseconds);
        }

        bool unsubscribe(StringView topicFilter, Timeout timeout = Timeout{5000})
        {
            const String filterStr(topicFilter);
            {
                MutexLocker lock(m_mutex);
                for (sizetype i = 0; i < m_subscriptions.size(); ++i)
                {
                    if (m_subscriptions[i].filter == filterStr)
                    {
                        m_subscriptions.removeAt(i);
                        break;
                    }
                }
            }

            if (!m_connected.load())
                return false;

            const uint16 pktId = nextPacketId();
            ByteArray body;
            MqttDetail::appendUint16(body, pktId);
            MqttDetail::appendUtf8(body, filterStr);

            ByteArray packet;
            packet.append(static_cast<ByteArray::value_type>(0xA2u));
            MqttDetail::appendRemainingLength(packet, static_cast<uint32>(body.size()));
            packet.append(body);

            {
                MutexLocker lock(m_mutex);
                m_pendingUnsubAcks.remove(pktId);
            }
            {
                MutexLocker ioLock(m_ioMutex);
                if (!m_socket || !m_socket->isOpen())
                    return false;
                if (m_socket->write(packet.view(), timeout.milliseconds) != static_cast<int64>(packet.size()))
                    return false;
                m_lastTxTimer.start();
            }

            MutexLocker lock(m_mutex);
            const unsigned long waitMs = timeout.milliseconds < 0 ? 30000UL : static_cast<unsigned long>(timeout.milliseconds);
            return m_ackCv.wait(m_mutex, waitMs, [this, pktId]() {
                return m_stopRequested.load() || !m_connected.load() || m_pendingUnsubAcks.contains(pktId);
            }) && m_pendingUnsubAcks.contains(pktId);
        }

    private:
        bool connectToHostImpl(StringView host, uint16 port, MqttConnectOptions options)
        {
            disconnect();
            {
                MutexLocker lock(m_mutex);
                m_host = host.trimmed().toString();
                m_port = (port == 0) ? (options.useTls ? 8883 : 1883) : port;
                m_options = std::move(options);
                if (m_options.clientId.trimmed().isEmpty())
                    m_options.clientId = "cute-" + Uuid::createUuid().toString(Uuid::WithoutBraces);
                m_lastError.clear();
                m_stopRequested.store(false);
                m_rxBuffer.clear();
            }

            if (!establishSession())
                return false;

            m_worker = Thread::create([this](Thread&) { ioLoop(); });
            m_worker->start();
            return true;
        }

        struct SubscriptionEntry
        {
            String filter;
            MqttQoS qos = MqttQoS::AtLeastOnce;
            MessageHandler handler;
        };

        uint16 nextPacketId() noexcept
        {
            uint16 id = static_cast<uint16>(m_packetIdCounter.fetch_add(1) & 0xFFFFu);
            if (id == 0)
                id = static_cast<uint16>(m_packetIdCounter.fetch_add(1) & 0xFFFFu);
            return id == 0 ? 1 : id;
        }

        void setLastError(String err)
        {
            MutexLocker lock(m_mutex);
            m_lastError = std::move(err);
        }

        static ByteArray encodeConnectPacket(const MqttConnectOptions& opts)
        {
            ByteArray varHeader;
            MqttDetail::appendUtf8(varHeader, "MQTT");
            varHeader.append(static_cast<char>(0x04u));

            uint8 connectFlags = 0;
            if (opts.cleanSession)
                connectFlags |= 0x02u;
            if (!opts.will.topic.isEmpty())
            {
                connectFlags |= 0x04u;
                connectFlags |= static_cast<uint8>((static_cast<uint8>(opts.will.qos) & 0x03u) << 3);
                if (opts.will.retain)
                    connectFlags |= 0x20u;
            }
            if (!opts.password.isEmpty())
                connectFlags |= 0x40u;
            if (!opts.username.isEmpty())
                connectFlags |= 0x80u;

            varHeader.append(static_cast<char>(connectFlags));
            MqttDetail::appendUint16(varHeader, opts.keepAliveSeconds);

            ByteArray payload;
            MqttDetail::appendUtf8(payload, opts.clientId);
            if (!opts.will.topic.isEmpty())
            {
                MqttDetail::appendUtf8(payload, opts.will.topic);
                MqttDetail::appendBinary(payload, opts.will.payload.view());
            }
            if (!opts.username.isEmpty())
                MqttDetail::appendUtf8(payload, opts.username);
            if (!opts.password.isEmpty())
                MqttDetail::appendUtf8(payload, opts.password);

            ByteArray packet;
            packet.append(static_cast<char>(0x10u));
            MqttDetail::appendRemainingLength(packet, static_cast<uint32>(varHeader.size() + payload.size()));
            packet.append(varHeader);
            packet.append(payload);
            return packet;
        }

        bool sendSubscribeAndWait(const String& filter, MqttQoS maxQos, int timeoutMs)
        {
            const uint16 pktId = nextPacketId();
            ByteArray body;
            MqttDetail::appendUint16(body, pktId);
            MqttDetail::appendUtf8(body, filter);
            body.append(static_cast<char>(static_cast<uint8>(maxQos) & 0x03u));

            ByteArray packet;
            packet.append(static_cast<ByteArray::value_type>(0x82u));
            MqttDetail::appendRemainingLength(packet, static_cast<uint32>(body.size()));
            packet.append(body);

            {
                MutexLocker lock(m_mutex);
                m_pendingSubAcks.remove(pktId);
            }
            {
                MutexLocker ioLock(m_ioMutex);
                if (!m_socket || !m_socket->isOpen())
                    return false;
                if (m_socket->write(packet.view(), timeoutMs) != static_cast<int64>(packet.size()))
                    return false;
                m_lastTxTimer.start();
            }

            MutexLocker lock(m_mutex);
            const unsigned long waitMs = timeoutMs < 0 ? 30000UL : static_cast<unsigned long>(timeoutMs);
            return m_ackCv.wait(m_mutex, waitMs, [this, pktId]() {
                return m_stopRequested.load() || !m_connected.load() || m_pendingSubAcks.contains(pktId);
            }) && m_pendingSubAcks.contains(pktId);
        }

        bool establishSession()
        {
            String host;
            uint16 port = 1883;
            MqttConnectOptions opts;
            {
                MutexLocker lock(m_mutex);
                host = m_host;
                port = m_port;
                opts = m_options;
            }
            CancelToken clientToken = cancelToken();

            CancelToken effectiveToken = opts.cancelToken.isValid() ? opts.cancelToken : clientToken;
            auto checkCanceled = [&]() noexcept
            {
                return effectiveToken.isCanceled() || clientToken.isCanceled() || opts.cancelToken.isCanceled();
            };

            if (checkCanceled())
            {
                setLastError("MQTT connection canceled");
                return false;
            }

            std::unique_ptr<TcpSocket> sock;
            if (opts.useTls)
            {
#ifdef KITE_ENABLE_SSL
                auto sslSock = std::make_unique<SslSocket>();
                sslSock->setPeerVerifyMode(opts.verifyPeer ? SslSocket::VerifyPeer : SslSocket::VerifyNone);
                sslSock->setServerName(opts.serverName.isEmpty() ? host : opts.serverName);
                if (!opts.caCertificatesPath.isEmpty())
                    sslSock->setCaCertificates(opts.caCertificatesPath);
                if (!opts.clientCertificatePath.isEmpty())
                    sslSock->setLocalCertificate(opts.clientCertificatePath);
                if (!opts.privateKeyPath.isEmpty())
                    sslSock->setPrivateKey(opts.privateKeyPath);
                sslSock->setCancelToken(effectiveToken);
                if (!sslSock->connectToHostEncrypted(host, port, opts.connectTimeoutMs))
                {
                    if (checkCanceled())
                        setLastError("MQTT connection canceled");
                    else
                        setLastError(sslSock->errorString().isEmpty() ? String("TLS connection failed") : sslSock->errorString());
                    return false;
                }
                sock = std::move(sslSock);
#else
                setLastError("TLS requested but Kite was built without KITE_ENABLE_SSL");
                return false;
#endif
            }
            else
            {
                auto tcpSock = std::make_unique<TcpSocket>();
                tcpSock->setCancelToken(effectiveToken);
                if (!tcpSock->connectToHost(host, port, opts.connectTimeoutMs))
                {
                    if (checkCanceled())
                        setLastError("MQTT connection canceled");
                    else
                        setLastError(tcpSock->errorString().isEmpty() ? String("TCP connection failed") : tcpSock->errorString());
                    return false;
                }
                sock = std::move(tcpSock);
            }

            if (checkCanceled())
            {
                setLastError("MQTT connection canceled");
                return false;
            }

            const ByteArray connectPkt = encodeConnectPacket(opts);
            if (sock->write(connectPkt.view(), opts.connectTimeoutMs) != static_cast<int64>(connectPkt.size()))
            {
                if (checkCanceled())
                    setLastError("MQTT connection canceled");
                else
                    setLastError("Failed to send MQTT CONNECT packet");
                return false;
            }

            m_rxBuffer.clear();
            uint8 pktHeader = 0;
            ByteArray pktBody;
            if (!readOnePacketFromSocket(*sock, opts.connectTimeoutMs, pktHeader, pktBody) ||
                (pktHeader >> 4) != 2u || pktBody.size() < 2)
            {
                if (checkCanceled())
                    setLastError("MQTT connection canceled");
                else
                    setLastError("Invalid or timed out MQTT CONNACK");
                return false;
            }

            const uint8 returnCode = static_cast<uint8>(pktBody[1]);
            if (returnCode != 0)
            {
                setLastError("MQTT broker refused connection (code " + String::number(returnCode) + ")");
                return false;
            }

            {
                MutexLocker ioLock(m_ioMutex);
                m_socket = std::move(sock);
                m_lastTxTimer.start();
            }
            m_connected.store(true);

            std::function<void()> onConnCb;
            {
                MutexLocker lock(m_mutex);
                onConnCb = m_onConnected;
            }
            if (onConnCb)
                onConnCb();
            return true;
        }

        bool readOnePacketFromSocket(TcpSocket& sock, int timeoutMs, uint8& outHeader, ByteArray& outBody)
        {
            ElapsedTimer deadline;
            deadline.start();

            auto ensureBytes = [&](sizetype needed) -> bool {
                while (m_rxBuffer.size() < needed)
                {
                    if (m_stopRequested.load())
                        return false;
                    int rem = timeoutMs;
                    if (timeoutMs >= 0)
                    {
                        rem = static_cast<int>(timeoutMs - deadline.elapsed());
                        if (rem <= 0)
                            return false;
                    }
                    if (!sock.waitForReadyRead(rem))
                        return false;
                    ByteArray chunk = sock.read(65536, 0);
                    if (chunk.isEmpty() && !sock.isOpen())
                        return false;
                    if (!chunk.isEmpty())
                        m_rxBuffer.append(chunk);
                }
                return true;
            };

            if (!ensureBytes(2))
                return false;

            uint32 remainingLen = 0;
            sizetype lenBytes = 0;
            while (true)
            {
                if (!ensureBytes(1 + lenBytes + 1))
                    return false;
                uint32 multiplier = 1;
                remainingLen = 0;
                lenBytes = 0;
                bool complete = false;
                for (sizetype i = 1; i < m_rxBuffer.size() && lenBytes < 4; ++i)
                {
                    const uint8 encodedByte = static_cast<uint8>(m_rxBuffer[i]);
                    remainingLen += static_cast<uint32>(encodedByte & 0x7Fu) * multiplier;
                    ++lenBytes;
                    if ((encodedByte & 0x80u) == 0)
                    {
                        complete = true;
                        break;
                    }
                    multiplier *= 128u;
                }
                if (complete)
                    break;
                if (lenBytes >= 4)
                    return false;
            }

            const sizetype totalPacketBytes = 1 + lenBytes + static_cast<sizetype>(remainingLen);
            if (!ensureBytes(totalPacketBytes))
                return false;

            outHeader = static_cast<uint8>(m_rxBuffer[0]);
            outBody = m_rxBuffer.mid(1 + lenBytes, static_cast<sizetype>(remainingLen));
            m_rxBuffer = m_rxBuffer.mid(totalPacketBytes);
            return true;
        }

        void handleIncomingPacket(uint8 header, const ByteArray& body)
        {
            const uint8 packetType = static_cast<uint8>(header >> 4);
            if (packetType == 3u)
            {
                const uint8 qosVal = static_cast<uint8>((header >> 1) & 0x03u);
                sizetype pos = 0;
                String topic;
                if (!MqttDetail::readUtf8(body.view(), pos, topic))
                    return;

                uint16 pktId = 0;
                if (qosVal > 0)
                {
                    if (!MqttDetail::readUint16(body.view(), pos, pktId))
                        return;
                    if (qosVal == 1)
                    {
                        const uint8 pubAck[4] = {
                            0x40u, 0x02u,
                            static_cast<uint8>((pktId >> 8) & 0xFFu),
                            static_cast<uint8>(pktId & 0xFFu)
                        };
                        MutexLocker ioLock(m_ioMutex);
                        if (m_socket && m_socket->isOpen())
                        {
                            (void)m_socket->write(pubAck, sizeof(pubAck), 1000);
                            m_lastTxTimer.start();
                        }
                    }
                }

                MqttMessage msg;
                msg.topic = std::move(topic);
                msg.payload = body.mid(pos);
                msg.qos = static_cast<MqttQoS>(qosVal);
                msg.retain = (header & 0x01u) != 0;
                msg.duplicate = (header & 0x08u) != 0;
                msg.packetId = pktId;

                List<MessageHandler> matchedHandlers;
                MessageHandler globalCb;
                {
                    MutexLocker lock(m_mutex);
                    globalCb = m_globalHandler;
                    for (const auto& sub : m_subscriptions)
                    {
                        if (sub.handler && MqttTopicMatcher::matches(sub.filter, msg.topic))
                            matchedHandlers.append(sub.handler);
                    }
                }
                for (const auto& h : matchedHandlers)
                    h(msg);
                if (globalCb)
                    globalCb(msg);
                (void)m_channel.trySend(std::move(msg));
            }
            else if (packetType == 4u || packetType == 9u || packetType == 11u)
            {
                sizetype pos = 0;
                uint16 pktId = 0;
                if (MqttDetail::readUint16(body.view(), pos, pktId))
                {
                    MutexLocker lock(m_mutex);
                    if (packetType == 4u)
                        m_pendingPubAcks.insert(pktId);
                    else if (packetType == 9u)
                        m_pendingSubAcks.insert(pktId);
                    else
                        m_pendingUnsubAcks.insert(pktId);
                    m_ackCv.wakeAll();
                }
            }
        }

        void ioLoop()
        {
            while (!m_stopRequested.load())
            {
                if (isCanceled())
                {
                    m_stopRequested.store(true);
                    break;
                }
                TcpSocket* activeSock = nullptr;
                {
                    MutexLocker ioLock(m_ioMutex);
                    activeSock = m_socket.get();
                }

                if (!activeSock || !activeSock->isOpen())
                {
                    const bool wasConnected = m_connected.exchange(false);
                    m_ackCv.wakeAll();
                    if (wasConnected)
                    {
                        std::function<void()> onDiscCb;
                        {
                            MutexLocker lock(m_mutex);
                            onDiscCb = m_onDisconnected;
                        }
                        if (onDiscCb)
                            onDiscCb();
                    }

                    MqttConnectOptions opts;
                    {
                        MutexLocker lock(m_mutex);
                        opts = m_options;
                    }
                    if (!opts.autoReconnect || m_stopRequested.load())
                        break;

                    int delayMs = opts.reconnectDelayMs > 0 ? opts.reconnectDelayMs : 500;
                    while (!m_stopRequested.load())
                    {
                        Thread::msleep(static_cast<unsigned long>(delayMs));
                        if (m_stopRequested.load())
                            break;
                        if (establishSession())
                        {
                            List<Pair<String, MqttQoS>> subsToRestore;
                            {
                                MutexLocker lock(m_mutex);
                                for (const auto& s : m_subscriptions)
                                    subsToRestore.append(makePair(s.filter, s.qos));
                            }
                            for (const auto& item : subsToRestore)
                            {
                                const uint16 pktId = nextPacketId();
                                ByteArray body;
                                MqttDetail::appendUint16(body, pktId);
                                MqttDetail::appendUtf8(body, item.first);
                                body.append(static_cast<char>(static_cast<uint8>(item.second) & 0x03u));

                                ByteArray subPkt;
                                subPkt.append(static_cast<ByteArray::value_type>(0x82u));
                                MqttDetail::appendRemainingLength(subPkt, static_cast<uint32>(body.size()));
                                subPkt.append(body);

                                MutexLocker ioLock(m_ioMutex);
                                if (m_socket && m_socket->isOpen())
                                {
                                    (void)m_socket->write(subPkt.view(), opts.connectTimeoutMs);
                                    m_lastTxTimer.start();
                                }
                            }
                            break;
                        }
                        delayMs = std::min(delayMs * 2, 10000);
                    }
                    continue;
                }

                uint16 keepAliveSec = 60;
                {
                    MutexLocker lock(m_mutex);
                    keepAliveSec = m_options.keepAliveSeconds;
                }
                if (keepAliveSec > 0)
                {
                    const int64 pingThresholdMs = static_cast<int64>(keepAliveSec) * 500;
                    MutexLocker ioLock(m_ioMutex);
                    if (m_socket && m_socket->isOpen() && m_lastTxTimer.isValid() && m_lastTxTimer.elapsed() >= pingThresholdMs)
                    {
                        const uint8 pingReq[2] = {0xC0u, 0x00u};
                        if (m_socket->write(pingReq, sizeof(pingReq), 1000) == 2)
                            m_lastTxTimer.start();
                    }
                }

                uint8 header = 0;
                ByteArray body;
                if (readOnePacketFromSocket(*activeSock, 100, header, body))
                    handleIncomingPacket(header, body);
            }
        }

        mutable Mutex m_mutex;
        mutable Mutex m_ioMutex;
        WaitCondition m_ackCv;
        String m_host;
        uint16 m_port = 1883;
        MqttConnectOptions m_options;
        String m_lastError;
        ByteArray m_rxBuffer;
        CancelToken m_cancelToken = CancelToken::none();
        std::unique_ptr<TcpSocket> m_socket;
        Thread::Ptr m_worker;
        ElapsedTimer m_lastTxTimer;
        AtomicBool m_connected{false};
        AtomicBool m_stopRequested{false};
        AtomicInt m_packetIdCounter{1};
        Set<uint16> m_pendingPubAcks;
        Set<uint16> m_pendingSubAcks;
        Set<uint16> m_pendingUnsubAcks;
        List<SubscriptionEntry> m_subscriptions;
        MessageHandler m_globalHandler;
        std::function<void()> m_onConnected;
        std::function<void()> m_onDisconnected;
        Channel<MqttMessage> m_channel;
    };
} // namespace Kite
