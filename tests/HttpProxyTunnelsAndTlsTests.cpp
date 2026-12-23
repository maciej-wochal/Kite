// SPDX-License-Identifier: Apache-2.0
#include <Kite/Dir.h>
#include <Kite/File.h>
#include <Kite/Format.h>
#include <Kite/HttpClient.h>
#include <Kite/HttpProxy.h>
#include <Kite/HttpServer.h>
#include <Kite/WebSocket.h>

#ifdef KITE_ENABLE_SSL
#    include <openssl/bio.h>
#    include <openssl/pem.h>
#    include <openssl/rsa.h>
#    include <openssl/x509.h>
#endif

using namespace Kite;

#define CHECK(expr)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(expr))                                                                                                   \
        {                                                                                                              \
            eprintln("CHECK failed at {}:{} -> {}", __FILE__, __LINE__, #expr);                                        \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (false)

static int testMultiplexedTunnelsOnSingleWorkerThread()
{
    constexpr int kTunnelCount = 12;

    Kite::TcpServer backend;
    CHECK(backend.listen(HostAddress::LocalHost, 0));
    const uint16_t backendPort = backend.serverPort();

    Kite::AtomicBool stopBackend{false};
    auto backendLoop = Thread::create(
        [&](Thread&)
        {
            List<std::unique_ptr<TcpSocket>> peers;
            while (!stopBackend.load())
            {
                if (backend.waitForNewConnection(peers.isEmpty() ? 10 : 1))
                {
                    auto sock = backend.nextPendingConnection();
                    if (sock)
                    {
                        const ByteArray reqLine = sock->readLine(2048, 500);
                        while (true)
                        {
                            const ByteArray hdr = sock->readLine(2048, 500);
                            if (hdr.isEmpty() || hdr.view().trimmed().isEmpty())
                                break;
                        }
                        if (!reqLine.isEmpty())
                        {
                            sock->write(
                                "HTTP/1.1 101 Switching Protocols\r\n"
                                "Upgrade: websocket\r\n"
                                "Connection: Upgrade\r\n\r\n"
                            );
                            peers.append(std::move(sock));
                        }
                    }
                }

                for (auto& peer : peers)
                {
                    if (peer && peer->bytesAvailable() > 0)
                    {
                        const ByteArray msg = peer->readAll(0);
                        if (!msg.isEmpty())
                            peer->write(ByteArray("ECHO:") + msg);
                    }
                }
            }
            for (auto& peer : peers)
            {
                if (peer)
                    peer->close();
            }
        }
    );
    backendLoop->start();

    HttpServer edge;
    edge.setThreadPoolSize(1);
    HttpProxy proxy;
    proxy.route("/ws/*", String("http://127.0.0.1:") + String::number(backendPort));
    proxy.attachTo(edge);
    CHECK(edge.listen(HostAddress::LocalHost, 0));
    const uint16_t edgePort = edge.serverPort();

    List<TcpSocket> clients(kTunnelCount);
    for (int i = 0; i < kTunnelCount; ++i)
    {
        CHECK(clients[i].connectToHost(HostAddress::LocalHost, edgePort, 1000));
        const String upgradeReq =
            "GET /ws/cam_" + String::number(i) + " HTTP/1.1\r\n"
            "Host: localhost\r\n"
            "Connection: Upgrade\r\n"
            "Upgrade: websocket\r\n\r\n";
        CHECK(clients[i].write(upgradeReq.view(), 1000) == static_cast<Kite::int64>(upgradeReq.size()));
        CHECK(clients[i].waitForReadyRead(1000));
        const String handshakeResp = clients[i].readAll(0).toString();
        CHECK(handshakeResp.startsWith("HTTP/1.1 101"));
    }

    println("[HttpProxyTests] 3a-1/6 handshakes done, activeTunnelCount={}", proxy.activeTunnelCount());
    CHECK(proxy.activeTunnelCount() == static_cast<std::size_t>(kTunnelCount));

    for (int i = 0; i < kTunnelCount; ++i)
    {
        const String payload = "ping_" + String::number(i);
        CHECK(clients[i].write(payload.view(), 1000) == static_cast<Kite::int64>(payload.size()));
        CHECK(clients[i].waitForReadyRead(1000));
        CHECK(clients[i].readAll(0).toString() == ("ECHO:" + payload));
    }

    println("[HttpProxyTests] 3a-2/6 echo roundtrips done, closing clients");
    for (int i = 0; i < kTunnelCount; ++i)
        clients[i].close();

    for (int i = 0; i < 50 && proxy.activeTunnelCount() > 0; ++i)
        Thread::msleep(10);

    println("[HttpProxyTests] 3a-3/6 clients closed, activeTunnelCount={}", proxy.activeTunnelCount());
    CHECK(proxy.activeTunnelCount() == 0);

    stopBackend.store(true);
    backendLoop->wait();
    proxy.stop();
    edge.stop();
    backend.close();
    return 0;
}

#ifdef KITE_ENABLE_SSL
static bool generateTestSelfSignedCert(const String& certFile, const String& keyFile)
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
    bool ok = false;
    if (keyBio != nullptr && certBio != nullptr &&
        ::PEM_write_bio_PrivateKey(keyBio, pkey, nullptr, nullptr, 0, nullptr, nullptr) == 1 &&
        ::PEM_write_bio_X509(certBio, x509) == 1)
    {
        char* keyPtr = nullptr;
        const long keyLen = ::BIO_get_mem_data(keyBio, &keyPtr);
        char* certPtr = nullptr;
        const long certLen = ::BIO_get_mem_data(certBio, &certPtr);
        if (keyLen > 0 && certLen > 0)
        {
            ok = File::writeBytes(keyFile, ByteArray(keyPtr, static_cast<Kite::sizetype>(keyLen))) &&
                 File::writeBytes(certFile, ByteArray(certPtr, static_cast<Kite::sizetype>(certLen)));
        }
    }
    if (keyBio)
        ::BIO_free(keyBio);
    if (certBio)
        ::BIO_free(certBio);

    ::X509_free(x509);
    ::EVP_PKEY_free(pkey);
    return ok;
}

static int testHttpsEdgeTerminationAndForwardedProto()
{
    const String tmpDir = Dir::tempPath();
    const String certPath = tmpDir + "/kite_http_proxy_ssl_cert.pem";
    const String keyPath = tmpDir + "/kite_http_proxy_ssl_key.pem";
    CHECK(generateTestSelfSignedCert(certPath, keyPath));

    HttpServer backend;
    backend.setThreadPoolSize(2);
    String seenProto;
    backend.get("/api/secure-check", [&](const HttpRequest& req) -> HttpResponse
    {
        seenProto = req.header("X-Forwarded-Proto");
        return HttpResponse::ok("tls-terminated-ok", "text/plain");
    });
    CHECK(backend.listen(HostAddress::LocalHost, 0));

    HttpServer httpsEdge;
    httpsEdge.setThreadPoolSize(2);
    HttpProxy proxy;
    ProxyOptions opts;
    opts.stripPrefix = false;
    proxy.route("/api/*", String("http://127.0.0.1:") + String::number(backend.serverPort()), opts);
    proxy.attachTo(httpsEdge);

    CHECK(!httpsEdge.listenSsl(HostAddress::LocalHost, 0, tmpDir + "/missing_cert.pem", keyPath));
    CHECK(!httpsEdge.errorString().isEmpty());
    CHECK(httpsEdge.listenSsl(HostAddress::LocalHost, 0, certPath, keyPath));
    CHECK(httpsEdge.isSslEnabled());

    const auto resp = Kite::Get(
        String("https://127.0.0.1:") + String::number(httpsEdge.serverPort()) + "/api/secure-check",
        VerifySsl{false}
    );

    httpsEdge.stop();
    backend.stop();
    File::remove(certPath);
    File::remove(keyPath);

    CHECK(resp.statusCode == 200);
    CHECK(resp.body == "tls-terminated-ok");
    CHECK(seenProto == "https");
    return 0;
}
#endif

int runHttpProxyTunnelsAndTlsTests()
{
    println("[HttpProxyTests] 3a/6 testMultiplexedTunnelsOnSingleWorkerThread");
    int rc = testMultiplexedTunnelsOnSingleWorkerThread();
    if (rc != 0)
        return rc;

#ifdef KITE_ENABLE_SSL
    println("[HttpProxyTests] 3b/6 testHttpsEdgeTerminationAndForwardedProto");
    rc = testHttpsEdgeTerminationAndForwardedProto();
    if (rc != 0)
        return rc;
#endif

    return 0;
}
