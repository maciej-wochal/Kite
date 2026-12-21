// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "File.h"
#include "SslSocket.h"

#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/pem.h>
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
    namespace SslDetail
    {
        inline bool readPemFileBytes(StringView path, ByteArray& outBytes)
        {
            File file(path);
            if (!file.open(File::ReadOnly))
                return false;
            outBytes = file.readBytes();
            return !outBytes.isEmpty() && outBytes.size() <= static_cast<sizetype>(std::numeric_limits<int>::max());
        }

        inline bool loadCaCertificatesFromPemFile(SSL_CTX* targetCtx, StringView caFilePath)
        {
            ByteArray pem;
            if (!readPemFileBytes(caFilePath, pem))
                return false;
            BIO* bio = ::BIO_new_mem_buf(pem.constData(), static_cast<int>(pem.size()));
            if (!bio)
                return false;
            STACK_OF(X509_INFO)* infoStack = ::PEM_X509_INFO_read_bio(bio, nullptr, nullptr, nullptr);
            ::BIO_free(bio);
            if (!infoStack)
            {
                ::ERR_clear_error();
                return false;
            }
            X509_STORE* store = ::SSL_CTX_get_cert_store(targetCtx);
            int added = 0;
            const int count = sk_X509_INFO_num(infoStack);
            for (int i = 0; i < count; ++i)
            {
                X509_INFO* item = sk_X509_INFO_value(infoStack, i);
                if (item && item->x509)
                {
                    if (::X509_STORE_add_cert(store, item->x509) == 1)
                        ++added;
                    else
                        ::ERR_clear_error();
                }
            }
            sk_X509_INFO_pop_free(infoStack, ::X509_INFO_free);
            ::ERR_clear_error();
            return added > 0;
        }

        inline bool loadCertificateChainFromPemFile(SSL_CTX* targetCtx, StringView certFilePath)
        {
            ByteArray pem;
            if (!readPemFileBytes(certFilePath, pem))
                return false;
            BIO* bio = ::BIO_new_mem_buf(pem.constData(), static_cast<int>(pem.size()));
            if (!bio)
                return false;
            X509* leaf = ::PEM_read_bio_X509_AUX(bio, nullptr, nullptr, nullptr);
            if (!leaf)
            {
                ::BIO_free(bio);
                ::ERR_clear_error();
                return false;
            }
            if (::SSL_CTX_use_certificate(targetCtx, leaf) != 1)
            {
                ::X509_free(leaf);
                ::BIO_free(bio);
                ::ERR_clear_error();
                return false;
            }
            ::X509_free(leaf);

            while (X509* ca = ::PEM_read_bio_X509(bio, nullptr, nullptr, nullptr))
            {
                if (::SSL_CTX_add_extra_chain_cert(targetCtx, ca) != 1)
                {
                    ::X509_free(ca);
                    ::BIO_free(bio);
                    ::ERR_clear_error();
                    return false;
                }
            }
            ::ERR_clear_error();
            ::BIO_free(bio);
            return true;
        }

        inline bool loadPrivateKeyFromPemFile(SSL_CTX* targetCtx, StringView keyFilePath)
        {
            ByteArray pem;
            if (!readPemFileBytes(keyFilePath, pem))
                return false;
            BIO* bio = ::BIO_new_mem_buf(pem.constData(), static_cast<int>(pem.size()));
            if (!bio)
                return false;
            EVP_PKEY* pkey = ::PEM_read_bio_PrivateKey(bio, nullptr, nullptr, nullptr);
            ::BIO_free(bio);
            if (!pkey)
            {
                ::ERR_clear_error();
                return false;
            }
            const int rc = ::SSL_CTX_use_PrivateKey(targetCtx, pkey);
            ::EVP_PKEY_free(pkey);
            ::ERR_clear_error();
            return rc == 1;
        }
    } // namespace SslDetail

    KITE_INLINE bool SslSocket::verifyCertificateAndKey(StringView certPath, StringView keyPath, String* outError)
    {
        if (certPath.isEmpty() || keyPath.isEmpty())
        {
            if (outError)
                *outError = "Both ssl_certificate and ssl_certificate_key must be specified";
            return false;
        }
        SSL_CTX* testCtx = ::SSL_CTX_new(::TLS_server_method());
        if (!testCtx)
        {
            if (outError)
                *outError = "Failed to allocate OpenSSL verification context";
            return false;
        }
        const String certStr = certPath.toString();
        const String keyStr = keyPath.toString();
        bool ok = true;
        if (!SslDetail::loadCertificateChainFromPemFile(testCtx, certStr))
        {
            ok = false;
            if (outError)
                *outError = "Invalid or unreadable ssl_certificate PEM file: " + certStr;
        }
        else if (!SslDetail::loadPrivateKeyFromPemFile(testCtx, keyStr))
        {
            ok = false;
            if (outError)
                *outError = "Invalid or unreadable ssl_certificate_key PEM file: " + keyStr;
        }
        else if (::SSL_CTX_check_private_key(testCtx) != 1)
        {
            ok = false;
            if (outError)
                *outError = "ssl_certificate_key does not match ssl_certificate: " + keyStr;
        }
        ::ERR_clear_error();
        ::SSL_CTX_free(testCtx);
        if (ok && outError)
            outError->clear();
        return ok;
    }

    KITE_INLINE SslSocket::~SslSocket()
    {
        cleanupSsl();
        TcpSocket::abort();
    }

    KITE_INLINE String SslSocket::negotiatedServerName() const noexcept
    {
        if (!ssl)
            return {};
        const char* name = ::SSL_get_servername(ssl, TLSEXT_NAMETYPE_host_name);
        return name ? String(name) : String{};
    }

    KITE_INLINE void SslSocket::abort() noexcept
    {
        cleanupSsl();
        TcpSocket::abort();
    }

    KITE_INLINE void SslSocket::disconnectFromHost() noexcept
    {
        if (ssl && encrypted)
            ::SSL_shutdown(ssl);
        cleanupSsl();
        TcpSocket::disconnectFromHost();
    }

    KITE_INLINE bool SslSocket::connectToHostEncrypted(StringView hostName, uint16 port, int timeoutMs)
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

    KITE_INLINE bool SslSocket::connectToHostEncrypted(const HostAddress& address, uint16 port, int timeoutMs)
    {
        return connectToHostEncrypted(address.toString(), port, timeoutMs);
    }

    KITE_INLINE bool SslSocket::startClientEncryption(int timeoutMs)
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
                if (!SslDetail::loadCaCertificatesFromPemFile(ctx, caPath))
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
            if (!SslDetail::loadCertificateChainFromPemFile(ctx, certPath))
            {
                cleanupSsl();
                setError(SslHandshakeError, "Failed to load client TLS certificate");
                return false;
            }
        }
        if (!keyPath.isEmpty())
        {
            if (!SslDetail::loadPrivateKeyFromPemFile(ctx, keyPath) ||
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

    KITE_INLINE bool SslSocket::startServerEncryption(int timeoutMs)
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

        if (!SslDetail::loadCertificateChainFromPemFile(ctx, certPath) ||
            !SslDetail::loadPrivateKeyFromPemFile(ctx, keyPath) ||
            ::SSL_CTX_check_private_key(ctx) != 1)
        {
            cleanupSsl();
            setError(SslHandshakeError, "Failed to load server TLS certificate or private key");
            return false;
        }

        if (!sniEntries.empty())
        {
            ::SSL_CTX_set_tlsext_servername_callback(ctx, &SslSocket::onTlsServerNameCallback);
            ::SSL_CTX_set_tlsext_servername_arg(ctx, this);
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

    KITE_INLINE bool SslSocket::waitForReadyRead(int msecs)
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

    KITE_INLINE int64 SslSocket::write(const void* data, std::size_t size, int timeoutMs)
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

    KITE_INLINE ByteArray SslSocket::read(std::size_t maxSize, int timeoutMs)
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

    KITE_INLINE sizetype SslSocket::readInto(void* dst, std::size_t maxSize, int timeoutMs)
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

    KITE_INLINE ByteArray SslSocket::readAll(int initialTimeoutMs)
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

    KITE_INLINE ByteArray SslSocket::readLine(std::size_t maxSize, int timeoutMs)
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

    KITE_INLINE bool SslSocket::performHandshake(bool isClient, int timeoutMs)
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

    KITE_INLINE void SslSocket::pumpSslIncoming()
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
    KITE_INLINE void SslSocket::loadWindowsSystemRootCertificates(SSL_CTX* targetCtx) noexcept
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

    KITE_INLINE int SslSocket::matchSniPatternScore(StringView host, StringView pattern) noexcept
    {
        if (host.isEmpty() || pattern.isEmpty())
            return 0;
        if (pattern.startsWith("*."))
        {
            const StringView suffix = pattern.mid(1);
            if (host.size() > suffix.size() && host.endsWith(suffix))
                return 200 + static_cast<int>(suffix.size());
            return 0;
        }
        if (pattern.endsWith(".*"))
        {
            const StringView prefix = pattern.left(pattern.size() - 1);
            if (host.size() > prefix.size() && host.startsWith(prefix))
                return 100 + static_cast<int>(prefix.size());
            return 0;
        }
        if (host == pattern)
            return 300 + static_cast<int>(pattern.size());
        return 0;
    }

    KITE_INLINE int SslSocket::onTlsServerNameCallback(SSL* s, int* /*ad*/, void* arg)
    {
        auto* self = static_cast<SslSocket*>(arg);
        if (!self || !s)
            return SSL_TLSEXT_ERR_NOACK;
        const char* rawName = ::SSL_get_servername(s, TLSEXT_NAMETYPE_host_name);
        if (!rawName || rawName[0] == '\0')
            return SSL_TLSEXT_ERR_NOACK;

        const String hostLower = String(rawName).toLower();
        int bestScore = 0;
        const SniCertificateEntry* bestEntry = nullptr;
        for (const auto& entry : self->sniEntries)
        {
            const int sc = matchSniPatternScore(hostLower.view(), entry.pattern.toLower().view());
            if (sc > bestScore)
            {
                bestScore = sc;
                bestEntry = &entry;
            }
        }
        if (!bestEntry || bestEntry->certPath.isEmpty() || bestEntry->keyPath.isEmpty())
            return SSL_TLSEXT_ERR_OK;

        SSL_CTX* nextCtx = ::SSL_CTX_new(::TLS_server_method());
        if (!nextCtx)
            return SSL_TLSEXT_ERR_ALERT_FATAL;
        ::SSL_CTX_set_min_proto_version(nextCtx, TLS1_2_VERSION);
        ::SSL_CTX_set_options(
            nextCtx, SSL_OP_NO_SSLv2 | SSL_OP_NO_SSLv3 | SSL_OP_NO_TLSv1 | SSL_OP_NO_TLSv1_1 | SSL_OP_NO_COMPRESSION
        );
        if (!SslDetail::loadCertificateChainFromPemFile(nextCtx, bestEntry->certPath) ||
            !SslDetail::loadPrivateKeyFromPemFile(nextCtx, bestEntry->keyPath) ||
            ::SSL_CTX_check_private_key(nextCtx) != 1)
        {
            ::SSL_CTX_free(nextCtx);
            return SSL_TLSEXT_ERR_ALERT_FATAL;
        }
        ::SSL_set_SSL_CTX(s, nextCtx);
        if (self->sniCtx)
            ::SSL_CTX_free(self->sniCtx);
        self->sniCtx = nextCtx;
        return SSL_TLSEXT_ERR_OK;
    }

    KITE_INLINE void SslSocket::cleanupSsl() noexcept
    {
        if (ssl)
        {
            ::SSL_free(ssl);
            ssl = nullptr;
        }
        if (sniCtx)
        {
            ::SSL_CTX_free(sniCtx);
            sniCtx = nullptr;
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
} // namespace Kite
