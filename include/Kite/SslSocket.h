// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Network.h"

#ifndef KITE_INLINE
#    ifdef KITE_COMPILED_LIB
#        define KITE_INLINE
#    else
#        define KITE_INLINE inline
#    endif
#endif

#ifndef KITE_API
#    if defined(KITE_COMPILED_LIB) && defined(KITE_SHARED_LIB)
#        if defined(_WIN32)
#            ifdef KITE_BUILDING_LIB
#                define KITE_API __declspec(dllexport)
#            else
#                define KITE_API __declspec(dllimport)
#            endif
#        else
#            define KITE_API __attribute__((visibility("default")))
#        endif
#    else
#        define KITE_API
#    endif
#endif

struct ssl_ctx_st;
typedef struct ssl_ctx_st SSL_CTX;
struct ssl_st;
typedef struct ssl_st SSL;

namespace Kite
{
    class KITE_API SslSocket : public TcpSocket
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

        struct SniCertificateEntry
        {
            String pattern;
            String certPath;
            String keyPath;
        };

        SslSocket() = default;

        explicit SslSocket(Detail::SocketHandle existingDescriptor) : TcpSocket(existingDescriptor) {}

        /// @brief Verifies that certPath and keyPath exist, are valid PEM files, and match cryptographically.
        static bool verifyCertificateAndKey(StringView certPath, StringView keyPath, String* outError = nullptr);

        SslSocket(const SslSocket&) = delete;
        SslSocket& operator=(const SslSocket&) = delete;

        ~SslSocket() override;

        SslMode mode() const noexcept { return sslMode; }
        bool isEncrypted() const noexcept override { return encrypted; }
        void setPeerVerifyMode(PeerVerifyMode mode) noexcept { verifyMode = mode; }
        PeerVerifyMode peerVerifyMode() const noexcept { return verifyMode; }
        void setServerName(StringView hostName) { serverName = hostName; }
        String peerVerifyName() const { return serverName; }
        void setLocalCertificate(StringView certificateFilePath) { certPath = certificateFilePath; }
        void setPrivateKey(StringView privateKeyFilePath) { keyPath = privateKeyFilePath; }

        void addSniCertificate(StringView pattern, StringView certFilePath, StringView keyFilePath)
        {
            sniEntries.push_back(SniCertificateEntry{pattern.toString(), certFilePath.toString(), keyFilePath.toString()});
        }

        void setSniCertificates(List<SniCertificateEntry> entries) { sniEntries = std::move(entries); }
        String negotiatedServerName() const noexcept;
        void setCaCertificates(StringView caFilePath) { caPath = caFilePath; }

        void setCancelToken(CancelToken token) noexcept
        {
            cancelFlag = token.flag;
            TcpSocket::setCancelToken(std::move(token));
        }

        CancelToken cancelToken() const noexcept { return TcpSocket::cancelToken(); }

        bool isCanceled() const noexcept { return TcpSocket::isCanceled() || isHandshakeCanceled(); }

        void setCancelFlag(std::shared_ptr<AtomicBool> flag) noexcept
        {
            cancelFlag = flag;
            TcpSocket::setCancelToken(CancelToken(std::move(flag)));
        }

        void abort() noexcept override;
        void disconnectFromHost() noexcept override;

        bool connectToHostEncrypted(StringView hostName, uint16 port, int timeoutMs = 5000);
        bool connectToHostEncrypted(const HostAddress& address, uint16 port, int timeoutMs = 5000);
        bool startClientEncryption(int timeoutMs = 5000);
        bool startServerEncryption(int timeoutMs = 5000);

        bool waitForReadyRead(int msecs = 3000) override;

        using TcpSocket::write;

        int64 write(const void* data, std::size_t size, int timeoutMs = 3000) override;
        ByteArray read(std::size_t maxSize, int timeoutMs = 0) override;
        sizetype readInto(void* dst, std::size_t maxSize, int timeoutMs = 0) override;
        ByteArray readAll(int initialTimeoutMs = 0) override;
        ByteArray readLine(std::size_t maxSize = 8192, int timeoutMs = 3000) override;

    private:
        bool isHandshakeCanceled() const noexcept { return cancelFlag && cancelFlag->load(); }
        bool performHandshake(bool isClient, int timeoutMs);
        void pumpSslIncoming();

#ifdef _WIN32
        static void loadWindowsSystemRootCertificates(SSL_CTX* targetCtx) noexcept;
#endif

        static int matchSniPatternScore(StringView host, StringView pattern) noexcept;
        static int onTlsServerNameCallback(SSL* s, int* ad, void* arg);
        void cleanupSsl() noexcept;

        SSL_CTX* ctx = nullptr;
        SSL_CTX* sniCtx = nullptr;
        SSL* ssl = nullptr;
        List<SniCertificateEntry> sniEntries;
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

#ifndef KITE_COMPILED_LIB
#    include "SslSocket.ipp"
#endif
