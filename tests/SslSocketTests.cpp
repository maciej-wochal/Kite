#include <Kite/Debug.h>
#include <Kite/Dir.h>
#include <Kite/File.h>
#include <Kite/SslSocket.h>
#include <Kite/Thread.h>

#include <cstdint>
#include <cstdio>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>

using Kite::ByteArray;
using Kite::Dir;
using Kite::File;
using Kite::HostAddress;
using Kite::SslSocket;
using Kite::String;
using Kite::TcpServer;
using Kite::Thread;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

static bool generateSelfSignedCert(const String& certFile, const String& keyFile)
{
    EVP_PKEY* pkey = ::EVP_RSA_gen(2048);
    if (!pkey)
        return false;

    X509* x509 = ::X509_new();
    ::ASN1_INTEGER_set(::X509_get_serialNumber(x509), 1);
    ::X509_gmtime_adj(::X509_getm_notBefore(x509), 0);
    ::X509_gmtime_adj(::X509_getm_notAfter(x509), 3600);
    ::X509_set_pubkey(x509, pkey);

    X509_NAME* name = ::X509_get_subject_name(x509);
    ::X509_NAME_add_entry_by_txt(
        name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>("localhost"), -1, -1, 0
    );
    ::X509_set_issuer_name(x509, name);
    ::X509_sign(x509, pkey, ::EVP_sha256());

    BIO* keyBio = ::BIO_new(::BIO_s_mem());
    BIO* certBio = ::BIO_new(::BIO_s_mem());
    bool ok = keyBio && certBio &&
              ::PEM_write_bio_PrivateKey(keyBio, pkey, nullptr, nullptr, 0, nullptr, nullptr) == 1 &&
              ::PEM_write_bio_X509(certBio, x509) == 1;
    if (ok)
    {
        char* keyPtr = nullptr;
        const long keyLen = ::BIO_get_mem_data(keyBio, &keyPtr);
        char* certPtr = nullptr;
        const long certLen = ::BIO_get_mem_data(certBio, &certPtr);
        Kite::File kf(keyFile);
        Kite::File cf(certFile);
        ok = keyPtr && keyLen > 0 && certPtr && certLen > 0 &&
             kf.open(Kite::File::WriteOnly) &&
             kf.writeBytes(Kite::ByteArrayView(keyPtr, static_cast<Kite::sizetype>(keyLen))) &&
             cf.open(Kite::File::WriteOnly) &&
             cf.writeBytes(Kite::ByteArrayView(certPtr, static_cast<Kite::sizetype>(certLen)));
    }
    if (keyBio)
        ::BIO_free(keyBio);
    if (certBio)
        ::BIO_free(certBio);

    ::X509_free(x509);
    ::EVP_PKEY_free(pkey);
    return ok;
}

int main()
{
    const String tmpDir = Dir::tempPath();
    const String certPath = tmpDir + "/core_ssl_test_cert.pem";
    const String keyPath = tmpDir + "/core_ssl_test_key.pem";
    CHECK(generateSelfSignedCert(certPath, keyPath));

    // Test STARTTLS: najpierw nieszyfrowane powitanie, potem uaktualnienie do TLS
    TcpServer server;
    CHECK(server.listen(HostAddress::LocalHost, 0));
    const uint16_t port = server.serverPort();

    bool serverOk = false;
    auto serverThread = Thread::create(
        [&](Thread&)
        {
            if (!server.waitForNewConnection(2000))
                return;
            auto rawClient = server.nextPendingConnection();
            if (!rawClient)
                return;
            rawClient->write("220 Ready\r\n");
            const ByteArray cmd = rawClient->readLine(128, 1000);
            if (cmd.toString() != "STARTTLS\r\n")
                return;
            rawClient->write("220 Go ahead\r\n");
            serverOk = true;
        }
    );
    serverThread->start();

    SslSocket client;
    client.setPeerVerifyMode(SslSocket::VerifyNone);
    CHECK(client.connectToHost(HostAddress::LocalHost, port, 1000));
    CHECK(!client.isEncrypted());
    CHECK(client.readLine(128, 1000).toString() == "220 Ready\r\n");
    CHECK(client.write("STARTTLS\r\n") == 10);
    CHECK(client.readLine(128, 1000).toString() == "220 Go ahead\r\n");

    serverThread->wait();
    CHECK(serverOk);
    server.close();

    // Full encrypted TLS connection test (connectToHostEncrypted <-> startServerEncryption)
    TcpServer tlsServer;
    CHECK(tlsServer.listen(HostAddress::LocalHost, 0));
    const uint16_t tlsPort = tlsServer.serverPort();

    bool tlsServerOk = false;
    auto tlsThread = Thread::create(
        [&](Thread&)
        {
            if (!tlsServer.waitForNewConnection(2000))
                return;
            auto accepted = tlsServer.nextPendingConnection();
            if (!accepted)
                return;
            SslSocket sslPeer(accepted->releaseSocketDescriptor());
            sslPeer.setLocalCertificate(certPath);
            sslPeer.setPrivateKey(keyPath);
            if (!sslPeer.startServerEncryption(2000))
                return;
            const ByteArray msg = sslPeer.readLine(128, 1000);
            if (msg.toString() != "SECRET_HELLO\r\n")
                return;
            sslPeer.write("SECRET_ACK\r\n");
            sslPeer.disconnectFromHost();
            tlsServerOk = true;
        }
    );
    tlsThread->start();

    SslSocket tlsClient;
    tlsClient.setPeerVerifyMode(SslSocket::VerifyNone);
    CHECK(tlsClient.connectToHostEncrypted(HostAddress::LocalHost, tlsPort, 2000));
    CHECK(tlsClient.isEncrypted());
    CHECK(tlsClient.write("SECRET_HELLO\r\n") == 14);
    CHECK(tlsClient.readLine(128, 1000).toString() == "SECRET_ACK\r\n");
    tlsClient.disconnectFromHost();

    tlsThread->wait();
    CHECK(tlsServerOk);

    // TLS security tests:
    // 1. Non-existent CA file must return an error
    {
        TcpServer dummySrv;
        CHECK(dummySrv.listen(HostAddress::LocalHost, 0));
        SslSocket badCaClient;
        badCaClient.setPeerVerifyMode(SslSocket::VerifyPeer);
        badCaClient.setServerName("localhost");
        badCaClient.setCaCertificates(tmpDir + "/nonexistent_ca.pem");
        CHECK(!badCaClient.connectToHostEncrypted(HostAddress::LocalHost, dummySrv.serverPort(), 1000));
        CHECK(badCaClient.errorString().contains("CA certificates"));
        dummySrv.close();
    }

    // 2. VerifyPeer with valid CA + matching hostname ("localhost") succeeds
    {
        TcpServer verifySrv;
        CHECK(verifySrv.listen(HostAddress::LocalHost, 0));
        const uint16_t vPort = verifySrv.serverPort();

        auto srvThread = Thread::create(
            [&](Thread&)
            {
                if (!verifySrv.waitForNewConnection(2000))
                    return;
                auto acc = verifySrv.nextPendingConnection();
                if (!acc)
                    return;
                SslSocket peer(acc->releaseSocketDescriptor());
                peer.setLocalCertificate(certPath);
                peer.setPrivateKey(keyPath);
                if (peer.startServerEncryption(2000))
                {
                    peer.write("VERIFIED_OK\r\n");
                    peer.disconnectFromHost();
                }
            }
        );
        srvThread->start();

        SslSocket verifiedClient;
        verifiedClient.setPeerVerifyMode(SslSocket::VerifyPeer);
        verifiedClient.setServerName("localhost");
        verifiedClient.setCaCertificates(certPath);
        CHECK(verifiedClient.connectToHostEncrypted(HostAddress::LocalHost, vPort, 2000));
        CHECK(verifiedClient.readLine(64, 1000).toString() == "VERIFIED_OK\r\n");
        verifiedClient.disconnectFromHost();
        srvThread->wait();
        verifySrv.close();
    }

    // 7. SslSocket CancelToken (pre-canceled and mid-handshake cancellation)
    {
        Kite::CancelToken preToken;
        preToken.cancel();
        SslSocket preSsl;
        preSsl.setCancelToken(preToken);
        CHECK(preSsl.isCanceled());
        CHECK(!preSsl.connectToHostEncrypted(HostAddress::LocalHost, 443, 2000));
        CHECK(preSsl.error() == SslSocket::OperationError);

        Kite::TcpServer rawSrv;
        CHECK(rawSrv.listen(HostAddress::LocalHost, 0));
        const Kite::uint16 rawPort = rawSrv.serverPort();

        auto holdThread = Kite::Thread::create(
            [&](Kite::Thread&)
            {
                if (!rawSrv.waitForNewConnection(2000))
                    return;
                auto peer = rawSrv.nextPendingConnection();
                Kite::Thread::msleep(250);
                if (peer)
                    peer->abort();
            }
        );
        holdThread->start();

        Kite::CancelToken midToken;
        SslSocket midSsl;
        midSsl.setCancelToken(midToken);
        auto canceler = Kite::Thread::create(
            [&](Kite::Thread&)
            {
                Kite::Thread::msleep(35);
                midToken.cancel();
            }
        );
        canceler->start();

        Kite::ElapsedTimer t;
        t.start();
        CHECK(!midSsl.connectToHostEncrypted(HostAddress::LocalHost, rawPort, 3000));
        CHECK(t.elapsed() < 1500);
        CHECK(midSsl.isCanceled());
        CHECK(midSsl.error() == SslSocket::OperationError);

        canceler->wait();
        holdThread->wait();
        rawSrv.close();
    }

    // 8. Getters, start*Encryption on closed socket, readAll/read(0)/readLine(maxSize)/timeout/abort
    {
        SslSocket idle;
        CHECK(idle.mode() == SslSocket::UnencryptedMode);
        CHECK(!idle.isEncrypted());
        idle.setPeerVerifyMode(SslSocket::VerifyNone);
        CHECK(idle.peerVerifyMode() == SslSocket::VerifyNone);
        idle.setServerName("sni.local");
        CHECK(idle.peerVerifyName() == "sni.local");

        Kite::CancelToken flagSource;
        idle.setCancelFlag(flagSource.flag);
        CHECK(!idle.isCanceled());
        CHECK(idle.cancelToken().flag == flagSource.flag);

        CHECK(!idle.startClientEncryption(100));
        CHECK(idle.error() == SslSocket::OperationError);
        CHECK(!idle.startServerEncryption(100));
        CHECK(idle.error() == SslSocket::OperationError);

        CHECK(idle.read(8, 0).isEmpty());
        CHECK(idle.readAll(0).isEmpty());
        CHECK(idle.readLine(16, 0).isEmpty());

        Kite::TcpServer tlsSrv;
        CHECK(tlsSrv.listen(HostAddress::LocalHost, 0));
        const Kite::uint16 serverModePort = tlsSrv.serverPort();

        Kite::AtomicBool serverModeOk(false);
        auto srvThread = Kite::Thread::create(
            [&](Kite::Thread&)
            {
                if (!tlsSrv.waitForNewConnection(2000))
                    return;
                auto acc = tlsSrv.nextPendingConnection();
                if (!acc)
                    return;
                SslSocket peer(acc->releaseSocketDescriptor());
                peer.setLocalCertificate(certPath);
                peer.setPrivateKey(keyPath);
                if (peer.startServerEncryption(2000))
                {
                    serverModeOk.store(peer.mode() == SslSocket::SslServerMode);
                    peer.write("0123456789ABCDEF");
                    Kite::Thread::msleep(60);
                    peer.write("TAIL");
                    Kite::Thread::msleep(80);
                    peer.abort();
                }
            }
        );
        srvThread->start();

        SslSocket cli;
        cli.setPeerVerifyMode(SslSocket::VerifyNone);
        CHECK(cli.connectToHostEncrypted(HostAddress::LocalHost, serverModePort, 2000));
        CHECK(cli.mode() == SslSocket::SslClientMode);
        CHECK(cli.read(0, 0).isEmpty());
        CHECK(cli.readLine(6, 1000).toString() == "012345");
        CHECK(cli.readAll(500).toString().contains("6789ABCDEF"));
        CHECK(cli.readLine(32, 30).isEmpty());
        cli.abort();

        srvThread->wait();
        CHECK(serverModeOk.load());
        tlsSrv.close();
    }

    // 9. TLS error paths: canceled CancelToken, invalid CA, missing/corrupted server certificate, repeated start*Encryption, and waitForReadyRead
    {
        Kite::CancelToken preCanceled;
        preCanceled.cancel();
        SslSocket canceledSock;
        canceledSock.setCancelToken(preCanceled);
        CHECK(!canceledSock.connectToHostEncrypted("127.0.0.1", 12345, 500));
        CHECK(canceledSock.error() == SslSocket::OperationError);

        SslSocket unreachableSock;
        CHECK(!unreachableSock.connectToHostEncrypted("127.0.0.1", 1, 200));

        // Invalid CA path with VerifyPeer
        TcpServer tcpOnlySrv;
        CHECK(tcpOnlySrv.listen(HostAddress::LocalHost, 0));
        const Kite::uint16 tcpOnlyPort = tcpOnlySrv.serverPort();
        auto acceptHolder = Kite::Thread::create(
            [&](Kite::Thread&)
            {
                if (!tcpOnlySrv.waitForNewConnection(1000))
                    return;
                auto p = tcpOnlySrv.nextPendingConnection();
                Kite::Thread::msleep(60);
                if (p)
                    p->disconnectFromHost();
            }
        );
        acceptHolder->start();

        SslSocket badCaCli;
        badCaCli.setPeerVerifyMode(SslSocket::VerifyPeer);
        badCaCli.setCaCertificates("/nonexistent_kite_ca_file.pem");
        CHECK(!badCaCli.connectToHostEncrypted(HostAddress::LocalHost, tcpOnlyPort, 1000));
        CHECK(badCaCli.error() == SslSocket::SslHandshakeError);
        acceptHolder->wait();
        tcpOnlySrv.close();

        // Server without certificate and with non-existent certificate
        TcpServer badSrv;
        CHECK(badSrv.listen(HostAddress::LocalHost, 0));
        const Kite::uint16 badSrvPort = badSrv.serverPort();
        Kite::AtomicBool serverErrorsOk{false};
        auto badSrvThread = Kite::Thread::create(
            [&](Kite::Thread&)
            {
                if (!badSrv.waitForNewConnection(1000))
                    return;
                auto p1 = badSrv.nextPendingConnection();
                if (!p1)
                    return;
                SslSocket s1(p1->releaseSocketDescriptor());
                const bool emptyCertFailed = !s1.startServerEncryption(500);
                s1.setLocalCertificate("/nonexistent_srv_cert.pem");
                s1.setPrivateKey("/nonexistent_srv_key.pem");
                const bool missingCertFailed = !s1.startServerEncryption(500);
                serverErrorsOk.store(emptyCertFailed && missingCertFailed);
                s1.abort();
            }
        );
        badSrvThread->start();
        Kite::TcpSocket probe;
        probe.connectToHost(HostAddress::LocalHost, badSrvPort, 500);
        Kite::Thread::msleep(50);
        probe.disconnectFromHost();
        badSrvThread->wait();
        CHECK(serverErrorsOk.load());
        badSrv.close();

        // Ponowne startClientEncryption / startServerEncryption oraz waitForReadyRead / write(nullptr, 0) na aktywnym TLS
        TcpServer idempSrv;
        CHECK(idempSrv.listen(HostAddress::LocalHost, 0));
        const Kite::uint16 idempPort = idempSrv.serverPort();
        Kite::AtomicBool srvIdempOk{false};
        auto idempThread = Kite::Thread::create(
            [&](Kite::Thread&)
            {
                if (!idempSrv.waitForNewConnection(2000))
                    return;
                auto p = idempSrv.nextPendingConnection();
                if (!p)
                    return;
                SslSocket srvSsl(p->releaseSocketDescriptor());
                srvSsl.setLocalCertificate(certPath);
                srvSsl.setPrivateKey(keyPath);
                if (srvSsl.startServerEncryption(2000))
                {
                    srvIdempOk.store(srvSsl.startServerEncryption(500) && srvSsl.write(nullptr, 0) == 0);
                    Kite::Thread::msleep(60);
                    srvSsl.write("PING\n");
                    Kite::Thread::msleep(40);
                }
                srvSsl.disconnectFromHost();
            }
        );
        idempThread->start();

        SslSocket cliSsl;
        cliSsl.setPeerVerifyMode(SslSocket::VerifyNone);
        CHECK(cliSsl.connectToHostEncrypted(HostAddress::LocalHost, idempPort, 2000));
        CHECK(cliSsl.startClientEncryption(500));
        CHECK(!cliSsl.waitForReadyRead(25));
        CHECK(cliSsl.waitForReadyRead(1000));
        CHECK(cliSsl.readLine(64, 500).toString() == "PING\n");
        cliSsl.disconnectFromHost();

        idempThread->wait();
        CHECK(srvIdempOk.load());
        idempSrv.close();
    }

    // 10. Client cert/key errors, VerifyPeer with IP and empty hostname, write() on disconnected socket, and TLS handshake timeout
    {
        SslSocket disconnectedWrite;
        CHECK(disconnectedWrite.write("abc", 3, 100) == -1);
        CHECK(disconnectedWrite.error() == SslSocket::OperationError);

        TcpServer silentTcpSrv;
        CHECK(silentTcpSrv.listen(HostAddress::LocalHost, 0));
        const Kite::uint16 silentPort = silentTcpSrv.serverPort();

        Kite::AtomicBool serverSideEmptyVerifyOk{false};
        auto silentThr = Thread::create(
            [&](Thread&)
            {
                // 1. Connection with invalid client certificate
                if (silentTcpSrv.waitForNewConnection(1000))
                {
                    auto c1 = silentTcpSrv.nextPendingConnection();
                    Thread::msleep(30);
                    if (c1)
                        c1->abort();
                }
                // 2. Connection with invalid client private key
                if (silentTcpSrv.waitForNewConnection(1000))
                {
                    auto c2 = silentTcpSrv.nextPendingConnection();
                    Thread::msleep(30);
                    if (c2)
                        c2->abort();
                }
                // 3. Connection for VerifyPeer test with IP (without setServerName)
                if (silentTcpSrv.waitForNewConnection(1000))
                {
                    auto c3 = silentTcpSrv.nextPendingConnection();
                    Thread::msleep(30);
                    if (c3)
                        c3->abort();
                }
                // 4. Connection for empty hostname test with VerifyPeer
                if (silentTcpSrv.waitForNewConnection(1000))
                {
                    auto c4 = silentTcpSrv.nextPendingConnection();
                    if (c4)
                    {
                        SslSocket preSock(c4->releaseSocketDescriptor());
                        preSock.setPeerVerifyMode(SslSocket::VerifyPeer);
                        const bool emptyNameFailed = !preSock.startClientEncryption(100);
                        serverSideEmptyVerifyOk.store(
                            emptyNameFailed && preSock.error() == SslSocket::SslHandshakeError
                        );
                        preSock.abort();
                    }
                }
                // 5. Connection for TLS handshake timeout test (server stays completely silent for 200 ms)
                if (silentTcpSrv.waitForNewConnection(1000))
                {
                    auto c5 = silentTcpSrv.nextPendingConnection();
                    Thread::msleep(200);
                    if (c5)
                        c5->abort();
                }
            }
        );
        silentThr->start();

        SslSocket badCliCert;
        badCliCert.setPeerVerifyMode(SslSocket::VerifyNone);
        badCliCert.setLocalCertificate("/nonexistent_client_cert.pem");
        CHECK(!badCliCert.connectToHostEncrypted(HostAddress::LocalHost, silentPort, 1000));
        CHECK(badCliCert.error() == SslSocket::SslHandshakeError);

        SslSocket badCliKey;
        badCliKey.setPeerVerifyMode(SslSocket::VerifyNone);
        badCliKey.setLocalCertificate(certPath);
        badCliKey.setPrivateKey("/nonexistent_client_key.pem");
        CHECK(!badCliKey.connectToHostEncrypted(HostAddress::LocalHost, silentPort, 1000));
        CHECK(badCliKey.error() == SslSocket::SslHandshakeError);

        SslSocket ipVerifyCli;
        ipVerifyCli.setPeerVerifyMode(SslSocket::VerifyPeer);
        ipVerifyCli.setCaCertificates(certPath);
        ipVerifyCli.setLocalCertificate(certPath);
        ipVerifyCli.setPrivateKey(keyPath);
        CHECK(!ipVerifyCli.connectToHostEncrypted(HostAddress::LocalHost, silentPort, 500));
        CHECK(ipVerifyCli.error() == SslSocket::SslHandshakeError);

        Kite::TcpSocket rawProbe;
        CHECK(rawProbe.connectToHost(HostAddress::LocalHost, silentPort, 500));
        Thread::msleep(40);
        rawProbe.disconnectFromHost();

        SslSocket timeoutCli;
        timeoutCli.setPeerVerifyMode(SslSocket::VerifyNone);
        CHECK(!timeoutCli.connectToHostEncrypted(HostAddress::LocalHost, silentPort, 40));
        CHECK(timeoutCli.error() == SslSocket::SocketTimeoutError);

        silentThr->wait();
        CHECK(serverSideEmptyVerifyOk.load());
        silentTcpSrv.close();
    }

    // 10. Additional SslSocket edge cases: VerifyPeer without host, mid-flight handshake cancellation, and large TLS write
    {
        Kite::TcpServer rawSrv;
        CHECK(rawSrv.listen(HostAddress::LocalHost, 0));
        const Kite::uint16 rawPort = rawSrv.serverPort();

        Kite::AtomicBool serverEchoOk{false};
        auto rawThr = Kite::Thread::create(
            [&](Kite::Thread&)
            {
                // 1. Connection for empty hostname test with VerifyPeer
                if (rawSrv.waitForNewConnection(1000))
                {
                    auto c1 = rawSrv.nextPendingConnection();
                    Kite::Thread::msleep(30);
                    if (c1)
                        c1->abort();
                }
                // 2. Silent connection for mid-flight handshake cancellation test
                if (rawSrv.waitForNewConnection(1000))
                {
                    auto c2 = rawSrv.nextPendingConnection();
                    Kite::Thread::msleep(150);
                    if (c2)
                        c2->abort();
                }
                // 3. TLS connection for receiving large buffer (160 KB) and read() timeout test
                if (rawSrv.waitForNewConnection(1000))
                {
                    auto c3 = rawSrv.nextPendingConnection();
                    if (!c3)
                        return;
                    SslSocket peer(c3->releaseSocketDescriptor());
                    peer.setLocalCertificate(certPath);
                    peer.setPrivateKey(keyPath);
                    if (peer.startServerEncryption(2000))
                    {
                        Kite::ByteArray received;
                        while (received.size() < 163840)
                        {
                            const Kite::ByteArray chunk = peer.read(32768, 1000);
                            if (chunk.isEmpty())
                                break;
                            received.append(chunk);
                        }
                        serverEchoOk.store(received.size() == 163840);
                        Kite::Thread::msleep(60);
                        peer.abort();
                    }
                }
            }
        );
        rawThr->start();

        // 1. VerifyPeer without hostname set on a raw-TCP connected socket
        {
            SslSocket noHostCli;
            CHECK(noHostCli.connectToHost(HostAddress::LocalHost, rawPort, 1000));
            noHostCli.setPeerVerifyMode(SslSocket::VerifyPeer);
            CHECK(!noHostCli.startClientEncryption(500));
            CHECK(noHostCli.error() == SslSocket::SslHandshakeError);
            noHostCli.abort();
        }

        // 2. Canceling CancelToken during TLS handshake
        {
            Kite::CancelToken midCancel;
            SslSocket cancelCli;
            cancelCli.setPeerVerifyMode(SslSocket::VerifyNone);
            cancelCli.setCancelToken(midCancel);

            auto cancelTrigger = Kite::Thread::create(
                [&](Kite::Thread&)
                {
                    Kite::Thread::msleep(30);
                    midCancel.cancel();
                }
            );
            cancelTrigger->start();
            CHECK(!cancelCli.connectToHostEncrypted(HostAddress::LocalHost, rawPort, 1000));
            CHECK(cancelCli.error() == SslSocket::OperationError);
            cancelTrigger->wait();
            cancelCli.abort();
        }

        // 3. Large TLS write (160 KB) + read(16, 25) timeout
        {
            SslSocket bulkCli;
            bulkCli.setPeerVerifyMode(SslSocket::VerifyNone);
            CHECK(bulkCli.connectToHostEncrypted(HostAddress::LocalHost, rawPort, 2000));
            const Kite::ByteArray bigPayload(163840, 'M');
            CHECK(bulkCli.write(bigPayload) == 163840);
            CHECK(bulkCli.read(16, 25).isEmpty());
            bulkCli.abort();
        }

        rawThr->wait();
        CHECK(serverEchoOk.load());
        rawSrv.close();
    }

    // 11. Canceling startServerEncryption via CancelToken and write after peer closes connection
    {
        Kite::TcpServer srvCancelListen;
        CHECK(srvCancelListen.listen(HostAddress::LocalHost, 0));
        const Kite::uint16 pCancel = srvCancelListen.serverPort();

        Kite::AtomicBool serverCancelCaught{false};
        auto srvCancelThr = Kite::Thread::create(
            [&](Kite::Thread&)
            {
                if (!srvCancelListen.waitForNewConnection(1000))
                    return;
                auto conn = srvCancelListen.nextPendingConnection();
                if (!conn)
                    return;
                Kite::CancelToken srvTok;
                SslSocket srvSock(conn->releaseSocketDescriptor());
                srvSock.setLocalCertificate(certPath);
                srvSock.setPrivateKey(keyPath);
                srvSock.setCancelToken(srvTok);

                auto killer = Kite::Thread::create(
                    [&](Kite::Thread&)
                    {
                        Kite::Thread::msleep(25);
                        srvTok.cancel();
                    }
                );
                killer->start();
                const bool ok = srvSock.startServerEncryption(1000);
                killer->wait();
                serverCancelCaught.store(!ok && srvSock.error() == SslSocket::OperationError);
                srvSock.abort();
            }
        );
        srvCancelThr->start();

        Kite::TcpSocket silentClient;
        CHECK(silentClient.connectToHost(HostAddress::LocalHost, pCancel, 1000));
        Kite::Thread::msleep(80);
        silentClient.abort();
        srvCancelThr->wait();
        CHECK(serverCancelCaught.load());
        srvCancelListen.close();
    }

    // 12. VerifyPeer without host on empty descriptor and SSL_write error after peer close
    {
        Kite::TcpSocket emptyDescSock;
        SslSocket emptyHostSsl(emptyDescSock.releaseSocketDescriptor());
        emptyHostSsl.setPeerVerifyMode(SslSocket::VerifyPeer);
        CHECK(!emptyHostSsl.startClientEncryption(100));
        CHECK(!emptyHostSsl.errorString().isEmpty());

        TcpServer closeWriteSrv;
        CHECK(closeWriteSrv.listen(HostAddress::LocalHost, 0));
        const Kite::uint16 cwPort = closeWriteSrv.serverPort();

        auto cwThr = Thread::create(
            [&](Thread&)
            {
                if (!closeWriteSrv.waitForNewConnection(1500))
                    return;
                auto conn = closeWriteSrv.nextPendingConnection();
                if (!conn)
                    return;
                SslSocket peer(conn->releaseSocketDescriptor());
                peer.setLocalCertificate(certPath);
                peer.setPrivateKey(keyPath);
                if (!peer.startServerEncryption(1500))
                    return;
                Thread::msleep(30);
                peer.abort();
            }
        );
        cwThr->start();

        SslSocket cwCli;
        cwCli.setPeerVerifyMode(SslSocket::VerifyNone);
        CHECK(cwCli.connectToHostEncrypted(HostAddress::LocalHost, cwPort, 1500));
        cwThr->wait();
        Thread::msleep(30);
        // First or subsequent write after peer close triggers SSL_write error (RemoteHostClosedError)
        const Kite::ByteArray probeChunk(4096, 'W');
        for (int i = 0; i < 8; ++i)
        {
            if (cwCli.write(probeChunk, 100) < 0)
                break;
            Thread::msleep(10);
        }
        CHECK(cwCli.error() == SslSocket::RemoteHostClosedError || !cwCli.isOpen());
        closeWriteSrv.close();
    }

    // 11. waitForReadyRead(0) timeout, write timeout (SSL_ERROR_WANT_WRITE), and TLS handshake timeout
    {
        TcpServer stallSrv;
        CHECK(stallSrv.listen(HostAddress::LocalHost, 0));
        const Kite::uint16 stallPort = stallSrv.serverPort();

        Kite::AtomicBool stopStall{false};
        auto stallThr = Thread::create(
            [&](Thread&)
            {
                if (!stallSrv.waitForNewConnection(1500))
                    return;
                auto conn = stallSrv.nextPendingConnection();
                if (!conn)
                    return;
                SslSocket peer(conn->releaseSocketDescriptor());
                peer.setLocalCertificate(certPath);
                peer.setPrivateKey(keyPath);
                if (!peer.startServerEncryption(1500))
                    return;
                // Do not read from socket to fill client send buffer and force SSL_ERROR_WANT_WRITE
                for (int i = 0; i < 1000 && !stopStall.load(); ++i)
                    Thread::msleep(10);
                peer.abort();
            }
        );
        stallThr->start();

        SslSocket stallCli;
        stallCli.setPeerVerifyMode(SslSocket::VerifyNone);
        CHECK(stallCli.connectToHostEncrypted(HostAddress::LocalHost, stallPort, 1500));

        // Immediate timeout on waitForReadyRead(0)
        CHECK(!stallCli.waitForReadyRead(0));
        CHECK(stallCli.error() == SslSocket::SocketTimeoutError);

        // Sending large block (4 MB) with short timeout -> SSL_ERROR_WANT_WRITE + SocketTimeoutError
        const Kite::ByteArray bigBlob(4 * 1024 * 1024, 'Z');
        const Kite::int64 sent = stallCli.write(bigBlob, 15);
        CHECK(sent < static_cast<Kite::int64>(bigBlob.size()));
        CHECK(stallCli.error() == SslSocket::SocketTimeoutError);

        stopStall.store(true);
        stallCli.abort();
        stallThr->wait();
        stallSrv.close();

        // Timeout during startClientEncryption (TCP server accepts connection, but does not send TLS ServerHello)
        TcpServer silentSrv;
        CHECK(silentSrv.listen(HostAddress::LocalHost, 0));
        const Kite::uint16 silentPort = silentSrv.serverPort();
        auto silentThr = Thread::create(
            [&](Thread&)
            {
                if (!silentSrv.waitForNewConnection(1000))
                    return;
                auto conn = silentSrv.nextPendingConnection();
                Thread::msleep(80);
                if (conn)
                    conn->abort();
            }
        );
        silentThr->start();

        SslSocket timeoutCli;
        timeoutCli.setPeerVerifyMode(SslSocket::VerifyNone);
        CHECK(!timeoutCli.connectToHostEncrypted(HostAddress::LocalHost, silentPort, 20));
        CHECK(timeoutCli.error() == SslSocket::SocketTimeoutError);
        silentThr->wait();
        silentSrv.close();
    }

    File(certPath).remove();
    File(keyPath).remove();
    return 0;
}
