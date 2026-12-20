// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Network.h"

#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>

#ifdef _WIN32
#include <wincrypt.h>
#ifdef _MSC_VER
#pragma comment(lib, "crypt32.lib")
#endif
#endif

namespace Kite
{
    class SslSocket : public TcpSocket
    {
    public:
        enum SslMode
        {
            UnencryptedMode = 0,
            SslClientMode,
            SslServerMode
        };

        enum PeerVerifyMode
        {
            VerifyNone = 0,
            VerifyPeer = 1
        };

        SslSocket() = default;

        explicit SslSocket(Detail::SocketHandle existingDescriptor) : TcpSocket(existingDescriptor) {}

        SslSocket(const SslSocket&) = delete;
        SslSocket& operator=(const SslSocket&) = delete;

        ~SslSocket() override
        {
            cleanupSsl();
            TcpSocket::abort();
        }

        SslMode mode() const noexcept
        {
            return sslMode;
        }

        bool isEncrypted() const noexcept override
        {
            return encrypted;
        }

        void setPeerVerifyMode(PeerVerifyMode mode) noexcept
        {
            verifyMode = mode;
        }

        PeerVerifyMode peerVerifyMode() const noexcept
        {
            return verifyMode;
        }

        void setServerName(StringView hostName)
        {
            serverName = hostName;
        }

        String peerVerifyName() const
        {
            return serverName;
        }

        void setLocalCertificate(StringView certificateFilePath)
        {
            certPath = certificateFilePath;
        }

        void setPrivateKey(StringView privateKeyFilePath)
        {
            keyPath = privateKeyFilePath;
        }

        void setCaCertificates(StringView caFilePath)
        {
            caPath = caFilePath;
        }

        void setCancelToken(CancelToken token) noexcept
        {
            cancelFlag = token.flag;
            TcpSocket::setCancelToken(std::move(token));
        }

        CancelToken cancelToken() const noexcept
        {
            return TcpSocket::cancelToken();
        }

        bool isCanceled() const noexcept
        {
            return TcpSocket::isCanceled() || isHandshakeCanceled();
        }

        void setCancelFlag(std::shared_ptr<AtomicBool> flag) noexcept
        {
            cancelFlag = flag;
            TcpSocket::setCancelToken(CancelToken(std::move(flag)));
        }

        void abort() noexcept override
        {
            cleanupSsl();
            TcpSocket::abort();
        }

        void disconnectFromHost() noexcept override
        {
            if (ssl && encrypted)
                ::SSL_shutdown(ssl);
            cleanupSsl();
            TcpSocket::disconnectFromHost();
        }

        bool connectToHostEncrypted(StringView hostName, uint16 port, int timeoutMs = 5000)
        {
            if (isCanceled())
            {
                setError(OperationError, "TLS connection canceled");
                return false;
            }
            if (serverName.isEmpty())
                serverName = String(hostName);

            if (!connectToHost(String(hostName), port, timeoutMs))
                return false;

            return startClientEncryption(timeoutMs);
        }

        bool connectToHostEncrypted(const HostAddress& address, uint16 port, int timeoutMs = 5000)
        {
            return connectToHostEncrypted(address.toString(), port, timeoutMs);
        }

        bool startClientEncryption(int timeoutMs = 5000)
        {
            if (!isOpen())
            {
                setError(OperationError, "Socket is not connected");
                return false;
            }
            if (encrypted)
                return true;

            cleanupSsl();
            clearUnencryptedBuffer();

            ctx = ::SSL_CTX_new(::TLS_client_method());
            if (!ctx)
            {
                setError(SslHandshakeError, "Failed to create TLS client context");
                return false;
            }

            ::SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
            ::SSL_CTX_set_options(
                ctx, SSL_OP_NO_SSLv2 | SSL_OP_NO_SSLv3 | SSL_OP_NO_TLSv1 | SSL_OP_NO_TLSv1_1 | SSL_OP_NO_COMPRESSION
            );

            if (verifyMode == VerifyPeer)
            {
                ::SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, nullptr);
                if (!caPath.isEmpty())
                {
                    if (::SSL_CTX_load_verify_locations(ctx, caPath.c_str(), nullptr) != 1)
                    {
                        cleanupSsl();
                        setError(SslHandshakeError, "Failed to load CA certificates");
                        return false;
                    }
                }
                else
                {
                    ::SSL_CTX_set_default_verify_paths(ctx);
#ifdef _WIN32
                    loadWindowsSystemRootCertificates(ctx);
#endif
                }
            }
            else
            {
                ::SSL_CTX_set_verify(ctx, SSL_VERIFY_NONE, nullptr);
            }

            if (!certPath.isEmpty())
            {
                if (::SSL_CTX_use_certificate_chain_file(ctx, certPath.c_str()) <= 0)
                {
                    cleanupSsl();
                    setError(SslHandshakeError, "Failed to load client TLS certificate");
                    return false;
                }
            }
            if (!keyPath.isEmpty())
            {
                if (::SSL_CTX_use_PrivateKey_file(ctx, keyPath.c_str(), SSL_FILETYPE_PEM) <= 0 ||
                    (!certPath.isEmpty() && ::SSL_CTX_check_private_key(ctx) != 1))
                {
                    cleanupSsl();
                    setError(SslHandshakeError, "Failed to load or verify client TLS private key");
                    return false;
                }
            }

            ssl = ::SSL_new(ctx);
            if (!ssl)
            {
                cleanupSsl();
                setError(SslHandshakeError, "Failed to allocate SSL structure");
                return false;
            }

            String effectiveHost = serverName.trimmed();
            if (effectiveHost.isEmpty())
                effectiveHost = peerAddress().toString();

            if (!effectiveHost.isEmpty())
            {
                ::SSL_set_tlsext_host_name(ssl, effectiveHost.c_str());
                if (verifyMode == VerifyPeer && ::SSL_set1_host(ssl, effectiveHost.c_str()) != 1)
                {
                    cleanupSsl();
                    setError(SslHandshakeError, "Failed to set expected TLS hostname");
                    return false;
                }
            }
            else if (verifyMode == VerifyPeer)
            {
                cleanupSsl();
                setError(SslHandshakeError, "Peer verification enabled but server hostname is empty");
                return false;
            }

            ::SSL_set_fd(ssl, static_cast<int>(nativeSocketDescriptor()));
            sslMode = SslClientMode;

            if (!performHandshake(true, timeoutMs))
            {
                cleanupSsl();
                return false;
            }

            encrypted = true;
            return true;
        }

        bool startServerEncryption(int timeoutMs = 5000)
        {
            if (!isOpen())
            {
                setError(OperationError, "Socket is not connected");
                return false;
            }
            if (encrypted)
                return true;

            cleanupSsl();
            clearUnencryptedBuffer();

            ctx = ::SSL_CTX_new(::TLS_server_method());
            if (!ctx)
            {
                setError(SslHandshakeError, "Failed to create TLS server context");
                return false;
            }

            ::SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
            ::SSL_CTX_set_options(
                ctx, SSL_OP_NO_SSLv2 | SSL_OP_NO_SSLv3 | SSL_OP_NO_TLSv1 | SSL_OP_NO_TLSv1_1 | SSL_OP_NO_COMPRESSION
            );

            if (certPath.isEmpty() || keyPath.isEmpty())
            {
                cleanupSsl();
                setError(SslHandshakeError, "Server certificate or private key path is empty");
                return false;
            }

            if (::SSL_CTX_use_certificate_chain_file(ctx, certPath.c_str()) <= 0 ||
                ::SSL_CTX_use_PrivateKey_file(ctx, keyPath.c_str(), SSL_FILETYPE_PEM) <= 0 ||
                ::SSL_CTX_check_private_key(ctx) != 1)
            {
                cleanupSsl();
                setError(SslHandshakeError, "Failed to load server TLS certificate or private key");
                return false;
            }

            ssl = ::SSL_new(ctx);
            if (!ssl)
            {
                cleanupSsl();
                setError(SslHandshakeError, "Failed to allocate SSL structure");
                return false;
            }

            ::SSL_set_fd(ssl, static_cast<int>(nativeSocketDescriptor()));
            sslMode = SslServerMode;

            if (!performHandshake(false, timeoutMs))
            {
                cleanupSsl();
                return false;
            }

            encrypted = true;
            return true;
        }

        bool waitForReadyRead(int msecs = 3000) override
        {
            if (!sslReadBuffer.isEmpty())
                return true;
            if (!encrypted)
                return TcpSocket::waitForReadyRead(msecs);

            ElapsedTimer timer;
            timer.start();
            while (true)
            {
                pumpSslIncoming();
                if (!sslReadBuffer.isEmpty())
                    return true;

                if (!isOpen() || !encrypted)
                {
                    setError(RemoteHostClosedError, "Encrypted connection closed");
                    return false;
                }

                const int remaining = computeRemainingMs(timer, msecs);
                if (msecs >= 0 && remaining <= 0)
                {
                    setError(SocketTimeoutError, "Encrypted read timed out");
                    return false;
                }

                if (!waitSocketReadable(nativeSocketDescriptor(), remaining))
                {
                    setError(SocketTimeoutError, "Encrypted read timed out");
                    return false;
                }
            }
        }

        using TcpSocket::write;

        int64 write(const void* data, std::size_t size, int timeoutMs = 3000) override
        {
            if (!encrypted)
                return TcpSocket::write(data, size, timeoutMs);

            if (!ssl || !isOpen())
            {
                setError(OperationError, "Encrypted socket is not connected");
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
                const int remaining = computeRemainingMs(timer, timeoutMs);
                if (timeoutMs >= 0 && remaining == 0)
                {
                    setError(SocketTimeoutError, "Encrypted write timed out");
                    if (totalSent == 0)
                        return -1;
                    break;
                }

                const auto toWrite = static_cast<int>(std::min<std::size_t>(size - totalSent, 65536));
                const int ret = ::SSL_write(ssl, bytes + totalSent, toWrite);
                if (ret > 0)
                {
                    totalSent += static_cast<std::size_t>(ret);
                    continue;
                }

                const int sslErr = ::SSL_get_error(ssl, ret);
                if (sslErr == SSL_ERROR_WANT_WRITE)
                {
                    if (!waitSocketWritable(nativeSocketDescriptor(), remaining))
                    {
                        setError(SocketTimeoutError, "Encrypted write timed out");
                        return totalSent > 0 ? static_cast<int64>(totalSent) : -1;
                    }
                    continue;
                }
                if (sslErr == SSL_ERROR_WANT_READ)
                {
                    if (!waitSocketReadable(nativeSocketDescriptor(), remaining))
                    {
                        setError(SocketTimeoutError, "Encrypted write timed out");
                        return totalSent > 0 ? static_cast<int64>(totalSent) : -1;
                    }
                    continue;
                }

                setError(RemoteHostClosedError, "SSL_write failed");
                abort();
                return totalSent > 0 ? static_cast<int64>(totalSent) : -1;
            }

            return static_cast<int64>(totalSent);
        }

        ByteArray read(std::size_t maxSize, int timeoutMs = 0) override
        {
            if (!encrypted && sslReadBuffer.isEmpty())
                return TcpSocket::read(maxSize, timeoutMs);

            if (maxSize == 0)
                return {};

            if (encrypted)
            {
                pumpSslIncoming();
                if (sslReadBuffer.isEmpty() && timeoutMs > 0)
                    waitForReadyRead(timeoutMs);
            }

            if (sslReadBuffer.isEmpty())
                return {};

            const std::size_t count = std::min(maxSize, sslReadBuffer.size());
            ByteArray out = sslReadBuffer.left(count);
            sslReadBuffer.remove(0, count);
            if (sslReadBuffer.isEmpty() && sslReadBuffer.capacity() > 16384u)
                sslReadBuffer = ByteArray{};
            return out;
        }

        sizetype readInto(void* dst, std::size_t maxSize, int timeoutMs = 0) override
        {
            if (!encrypted && sslReadBuffer.isEmpty())
                return TcpSocket::readInto(dst, maxSize, timeoutMs);

            if (!dst || maxSize == 0)
                return 0;

            if (encrypted)
            {
                pumpSslIncoming();
                if (sslReadBuffer.isEmpty() && timeoutMs > 0)
                    waitForReadyRead(timeoutMs);
            }

            if (sslReadBuffer.isEmpty())
                return 0;

            const std::size_t count = std::min(maxSize, sslReadBuffer.size());
            std::memcpy(dst, sslReadBuffer.data(), count);
            sslReadBuffer.remove(0, count);
            if (sslReadBuffer.isEmpty() && sslReadBuffer.capacity() > 16384u)
                sslReadBuffer = ByteArray{};
            return count;
        }

        ByteArray readAll(int initialTimeoutMs = 0) override
        {
            if (!encrypted && sslReadBuffer.isEmpty())
                return TcpSocket::readAll(initialTimeoutMs);

            if (encrypted)
            {
                pumpSslIncoming();
                if (sslReadBuffer.isEmpty() && initialTimeoutMs > 0)
                    waitForReadyRead(initialTimeoutMs);
            }

            ByteArray out = std::move(sslReadBuffer);
            sslReadBuffer.clear();
            return out;
        }

        ByteArray readLine(std::size_t maxSize = 8192, int timeoutMs = 3000) override
        {
            if (!encrypted && sslReadBuffer.isEmpty())
                return TcpSocket::readLine(maxSize, timeoutMs);

            ElapsedTimer timer;
            timer.start();

            while (true)
            {
                pumpSslIncoming();
                const auto nlPos = sslReadBuffer.indexOf('\n');
                if (nlPos != ByteArray::npos)
                {
                    const std::size_t lineLen = std::min(maxSize, nlPos + 1);
                    ByteArray line = sslReadBuffer.left(lineLen);
                    sslReadBuffer.remove(0, lineLen);
                    return line;
                }

                if (sslReadBuffer.size() >= maxSize)
                {
                    ByteArray line = sslReadBuffer.left(maxSize);
                    sslReadBuffer.remove(0, maxSize);
                    return line;
                }

                if (!isOpen() && sslReadBuffer.isEmpty())
                    break;

                const int remaining = computeRemainingMs(timer, timeoutMs);
                if (timeoutMs >= 0 && remaining <= 0)
                {
                    setError(SocketTimeoutError, "Timed out waiting for encrypted line");
                    break;
                }

                if (!waitForReadyRead(remaining))
                    break;
            }

            return {};
        }

    private:
        bool isHandshakeCanceled() const noexcept
        {
            return cancelFlag && cancelFlag->load();
        }

        bool performHandshake(bool isClient, int timeoutMs)
        {
            ElapsedTimer timer;
            timer.start();

            while (true)
            {
                if (isHandshakeCanceled())
                {
                    setError(OperationError, "TLS handshake canceled");
                    return false;
                }

                const int ret = isClient ? ::SSL_connect(ssl) : ::SSL_accept(ssl);
                if (ret == 1)
                    return true;

                const int sslErr = ::SSL_get_error(ssl, ret);
                const int remaining = computeRemainingMs(timer, timeoutMs);
                if (timeoutMs >= 0 && remaining <= 0)
                {
                    setError(SocketTimeoutError, "TLS handshake timed out");
                    return false;
                }

                const int waitStepMs = (cancelFlag)
                                           ? ((remaining < 0) ? 15 : std::min(remaining, 15))
                                           : remaining;

                if (sslErr == SSL_ERROR_WANT_READ)
                {
                    if (!waitSocketReadable(nativeSocketDescriptor(), waitStepMs))
                    {
                        if (isHandshakeCanceled())
                        {
                            setError(OperationError, "TLS handshake canceled");
                            return false;
                        }
                        if (cancelFlag && (timeoutMs < 0 || computeRemainingMs(timer, timeoutMs) > 0))
                            continue;
                        setError(SocketTimeoutError, "TLS handshake timed out");
                        return false;
                    }
                    continue;
                }

                if (sslErr == SSL_ERROR_WANT_WRITE)
                {
                    if (!waitSocketWritable(nativeSocketDescriptor(), waitStepMs))
                    {
                        if (isHandshakeCanceled())
                        {
                            setError(OperationError, "TLS handshake canceled");
                            return false;
                        }
                        if (cancelFlag && (timeoutMs < 0 || computeRemainingMs(timer, timeoutMs) > 0))
                            continue;
                        setError(SocketTimeoutError, "TLS handshake timed out");
                        return false;
                    }
                    continue;
                }

                ::ERR_clear_error();
                setError(SslHandshakeError, "TLS handshake failed");
                return false;
            }
        }

        void pumpSslIncoming()
        {
            if (!ssl || !encrypted)
                return;

            constexpr std::size_t kMaxSslReadBuffer = 16u * 1024u * 1024u;
            Array<char, 4096> temp{};
            while (sslReadBuffer.size() < kMaxSslReadBuffer)
            {
                const int received = ::SSL_read(ssl, temp.data(), static_cast<int>(temp.size()));
                if (received > 0)
                {
                    sslReadBuffer.append(temp.data(), static_cast<std::size_t>(received));
                    continue;
                }

                const int sslErr = ::SSL_get_error(ssl, received);
                if (sslErr == SSL_ERROR_WANT_READ || sslErr == SSL_ERROR_WANT_WRITE)
                    break;

                // Preserve already-decrypted unread bytes in sslReadBuffer on peer close_notify/EOF
                TcpSocket::abort();
                if (ssl)
                {
                    ::SSL_free(ssl);
                    ssl = nullptr;
                }
                if (ctx)
                {
                    ::SSL_CTX_free(ctx);
                    ctx = nullptr;
                }
                encrypted = false;
                sslMode = UnencryptedMode;
                break;
            }
        }

#ifdef _WIN32
        static void loadWindowsSystemRootCertificates(SSL_CTX* targetCtx) noexcept
        {
            if (!targetCtx)
                return;

            X509_STORE* store = ::SSL_CTX_get_cert_store(targetCtx);
            if (!store)
                return;

            const char* storeNames[] = {"ROOT", "CA"};
            for (const char* storeName : storeNames)
            {
                HCERTSTORE hStore = ::CertOpenSystemStoreA(0, storeName);
                if (!hStore)
                    continue;

                PCCERT_CONTEXT pContext = nullptr;
                while ((pContext = ::CertEnumCertificatesInStore(hStore, pContext)) != nullptr)
                {
                    if (pContext->dwCertEncodingType != X509_ASN_ENCODING)
                        continue;

                    const unsigned char* encoded = pContext->pbCertEncoded;
                    X509* x509 = ::d2i_X509(nullptr, &encoded, static_cast<long>(pContext->cbCertEncoded));
                    if (x509)
                    {
                        ::X509_STORE_add_cert(store, x509);
                        ::X509_free(x509);
                    }
                }
                ::CertCloseStore(hStore, 0);
            }
        }
#endif

        void cleanupSsl() noexcept
        {
            if (ssl)
            {
                ::SSL_free(ssl);
                ssl = nullptr;
            }
            if (ctx)
            {
                ::SSL_CTX_free(ctx);
                ctx = nullptr;
            }
            ::ERR_clear_error();
#if OPENSSL_VERSION_NUMBER >= 0x10100000L
            ::OPENSSL_thread_stop();
#endif
            encrypted = false;
            sslMode = UnencryptedMode;
            sslReadBuffer.clear();
        }

        SSL_CTX* ctx = nullptr;
        SSL* ssl = nullptr;
        SslMode sslMode = UnencryptedMode;
        PeerVerifyMode verifyMode = VerifyPeer;
        bool encrypted = false;
        String serverName;
        String certPath;
        String keyPath;
        String caPath;
        std::shared_ptr<AtomicBool> cancelFlag;
        ByteArray sslReadBuffer;
    };
} // namespace Kite
