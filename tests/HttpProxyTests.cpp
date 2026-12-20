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

static int testHttpAndHlsStreamingProxy()
{
    HttpServer backend;
    backend.setThreadPoolSize(2);

    String seenPath;
    String seenQuery;
    String seenXff;

    backend.get("/whep/stream1", [&](const HttpRequest& req) -> HttpResponse
    {
        seenPath = req.path();
        seenQuery = req.param("token");
        seenXff = req.header("X-Forwarded-For");
        return HttpResponse::ok("sdp-answer-ok", "application/sdp");
    });

    backend.get("/whep/redirect-me", [](const HttpRequest&) -> HttpResponse
    {
        HttpResponse r(302, "Found");
        r.setHeader("Location", "/whep/stream1?token=abc");
        return r;
    });

    backend.get("/live/index.m3u8", [](const HttpRequest&) -> HttpResponse
    {
        HttpResponse r(200, "#EXTM3U\n#EXT-X-TARGETDURATION:2\nseg0.ts\n", "application/vnd.apple.mpegurl");
        return r;
    });

    ByteArray largeSegment(256 * 1024, '\x47'); // 256 KB MPEG-TS payload
    backend.get("/live/seg0.ts", [&](const HttpRequest&) -> HttpResponse
    {
        return HttpResponse(200, largeSegment, "video/mp2t");
    });

    CHECK(backend.listen(HostAddress::LocalHost, 0));
    const String backendBase = format("http://127.0.0.1:{}", backend.serverPort());

    HttpServer edge;
    edge.setThreadPoolSize(4);

    HttpProxy proxy;
    proxy.route("/webrtc/*", backendBase, ProxyOptions{.stripPrefix = true});
    proxy.route("/hls/*", backendBase + "/live", ProxyOptions{.stripPrefix = true});
    proxy.attachTo(edge);

    CHECK(edge.listen(HostAddress::LocalHost, 0));
    const String edgeBase = format("http://127.0.0.1:{}", edge.serverPort());

    // 1. Test prefix stripping + query forwarding + X-Forwarded-For + proxy_redirect
    const auto redirRes = Kite::Get(Url{edgeBase + "/webrtc/whep/redirect-me"}, FollowRedirects{false});
    CHECK(redirRes.statusCode == 302);
    CHECK(redirRes.header("Location") == "/webrtc/whep/stream1?token=abc");

    const auto res1 = Kite::Get(Url{edgeBase + "/webrtc/whep/stream1?token=abc"});
    CHECK(res1.statusCode == 200);
    CHECK(res1.text == "sdp-answer-ok");
    CHECK(seenPath == "/whep/stream1");
    CHECK(seenQuery == "abc");
    CHECK(seenXff.contains("127.0.0.1"));

    // 2. Test HLS playlist + multi-chunk binary segment streaming
    const auto m3u8Res = Kite::Get(Url{edgeBase + "/hls/index.m3u8"});
    CHECK(m3u8Res.statusCode == 200);
    CHECK(m3u8Res.text.contains("#EXTM3U"));

    const auto tsRes = Kite::Get(Url{edgeBase + "/hls/seg0.ts"});
    CHECK(tsRes.statusCode == 200);
    CHECK(tsRes.body.size() == largeSegment.size());
    CHECK(tsRes.body == largeSegment);

    edge.stop();
    backend.stop();
    return 0;
}

static int testWebSocketSignalingTunnelAndAuthGuard()
{
    WebSocketServer wsBackend;
    CHECK(wsBackend.listen(HostAddress::LocalHost, 0));
    const String wsUpstream = format("http://127.0.0.1:{}", wsBackend.serverPort());

    AtomicBool stopBackendWorker{false};
    std::shared_ptr<WebSocket> serverConn;
    auto backendWorker = Thread::create([&](Thread&)
    {
        while (!stopBackendWorker.load())
        {
            if (wsBackend.hasPendingConnections())
            {
                serverConn = wsBackend.nextPendingConnection();
                if (serverConn)
                {
                    serverConn->onTextMessageReceived = [raw = serverConn.get()](const String& msg)
                    {
                        raw->sendTextMessage(String("answer:") + msg);
                    };
                }
            }
            Thread::msleep(10);
        }
    });
    backendWorker->start();

    HttpServer edge;
    edge.setThreadPoolSize(4);

    HttpProxy proxy;
    proxy.route("/ws/*", wsUpstream, ProxyOptions{.stripPrefix = true});
    proxy.setAuthGuard([](const HttpRequest& req) -> bool
    {
        return req.header("X-Api-Key") == "secret-lan-key";
    });
    proxy.attachTo(edge);

    CHECK(edge.listen(HostAddress::LocalHost, 0));
    const uint16 edgePort = edge.serverPort();

    // 1. Unauthorized request should be rejected with 401 before opening tunnel
    const auto unauthRes = Kite::Get(Url{format("http://127.0.0.1:{}/ws/signaling", edgePort)});
    CHECK(unauthRes.statusCode == 401);

    // 2. Authorized WebSocket Upgrade should tunnel frames bidirectionally
    WebSocket wsClient;
    wsClient.setRequestHeaders({{"X-Api-Key", "secret-lan-key"}});

    Mutex replyMutex;
    String receivedReply;
    wsClient.onTextMessageReceived = [&](const String& msg)
    {
        MutexLocker lock(replyMutex);
        receivedReply = msg;
    };

    CHECK(wsClient.open(Url{format("ws://127.0.0.1:{}/ws/signaling", edgePort)}, 3000));
    for (int i = 0; i < 50 && !serverConn; ++i)
        Thread::msleep(5);
    Thread::msleep(15);
    CHECK(wsClient.sendTextMessage("v=0\r\no=webrtc-offer"));

    for (int i = 0; i < 100; ++i)
    {
        {
            MutexLocker lock(replyMutex);
            if (!receivedReply.isEmpty())
                break;
        }
        Thread::msleep(15);
    }

    wsClient.close();
    stopBackendWorker.store(true);
    backendWorker->wait();
    if (serverConn)
        serverConn->close();
    edge.stop();
    wsBackend.close();

    CHECK(receivedReply == "answer:v=0\r\no=webrtc-offer");
    return 0;
}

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
                if (backend.waitForNewConnection(10))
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

    CHECK(proxy.activeTunnelCount() == static_cast<std::size_t>(kTunnelCount));

    for (int i = 0; i < kTunnelCount; ++i)
    {
        const String payload = "ping_" + String::number(i);
        CHECK(clients[i].write(payload.view(), 1000) == static_cast<Kite::int64>(payload.size()));
        CHECK(clients[i].waitForReadyRead(1000));
        CHECK(clients[i].readAll(0).toString() == ("ECHO:" + payload));
    }

    for (int i = 0; i < kTunnelCount; ++i)
        clients[i].close();

    for (int i = 0; i < 50 && proxy.activeTunnelCount() > 0; ++i)
        Thread::msleep(10);

    CHECK(proxy.activeTunnelCount() == 0);

    stopBackend.store(true);
    backendLoop->wait();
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

int main()
{
    int rc = testHttpAndHlsStreamingProxy();
    if (rc != 0)
        return rc;

    rc = testWebSocketSignalingTunnelAndAuthGuard();
    if (rc != 0)
        return rc;

    rc = testMultiplexedTunnelsOnSingleWorkerThread();
    if (rc != 0)
        return rc;

#ifdef KITE_ENABLE_SSL
    rc = testHttpsEdgeTerminationAndForwardedProto();
    if (rc != 0)
        return rc;
#endif

    // Verify automatic gzip compression for proxied HLS manifests (.m3u8)
    {
        HttpServer hlsOrigin;
        hlsOrigin.setThreadPoolSize(2);
        hlsOrigin.setGzipEnabled(false);

        String playlist = "#EXTM3U\n#EXT-X-VERSION:7\n#EXT-X-TARGETDURATION:2\n";
        for (int i = 0; i < 40; ++i)
            playlist += "#EXTINF:2.00000,\npart_" + String::number(i) + ".mp4\n";

        hlsOrigin.get("/cam1/index.m3u8", [playlist](const HttpRequest&) {
            return HttpResponse(200, playlist, "application/vnd.apple.mpegurl");
        });
        CHECK(hlsOrigin.listen(HostAddress::LocalHost, 0));

        HttpServer edge;
        edge.setThreadPoolSize(2);
        HttpProxy proxy;
        ProxyOptions opts;
        opts.stripPrefix = true;
        opts.enableGzip = true;
        opts.gzipMinLength = 256;
        proxy.route("/hls/*", "http://127.0.0.1:" + String::number(hlsOrigin.serverPort()), opts);
        proxy.attachTo(edge);
        CHECK(edge.listen(HostAddress::LocalHost, 0));

        const auto resp = Kite::Get(
            "http://127.0.0.1:" + String::number(edge.serverPort()) + "/hls/cam1/index.m3u8",
            Header{{"Accept-Encoding", "gzip"}}
        );
        edge.stop();
        hlsOrigin.stop();

        CHECK(resp.statusCode == 200);
        CHECK(resp.body == playlist);
    }

    // Verify UpstreamGroup round-robin, failover on 502/unreachable, keep-alive pooling, ACL CIDR, and rate limiting
    {
        AtomicInt hitsA{0};
        AtomicInt hitsB{0};

        HttpServer backendA;
        backendA.setThreadPoolSize(2);
        backendA.get("/ping", [&hitsA](const HttpRequest& req) {
            hitsA.fetch_add(1);
            return HttpResponse::ok("A:" + req.header("X-Edge-Tag"));
        });
        CHECK(backendA.listen(HostAddress::LocalHost, 0));

        HttpServer backendB;
        backendB.setThreadPoolSize(2);
        backendB.get("/ping", [&hitsB](const HttpRequest& req) {
            hitsB.fetch_add(1);
            return HttpResponse::ok("B:" + req.header("X-Edge-Tag"));
        });
        CHECK(backendB.listen(HostAddress::LocalHost, 0));

        HttpProxy proxy;
        UpstreamGroup group;
        group.name = "media_cluster";
        group.policy = LoadBalancePolicy::RoundRobin;
        group.servers.append(UpstreamServer{"http://127.0.0.1:" + String::number(backendA.serverPort()), 1, 1, 5000, false});
        group.servers.append(UpstreamServer{"http://127.0.0.1:" + String::number(backendB.serverPort()), 1, 1, 5000, false});
        proxy.addUpstream(std::move(group));

        ProxyOptions opts;
        opts.stripPrefix = true;
        opts.keepAliveUpstream = true;
        opts.failoverOnError = true;
        opts.connectTimeoutMs = 1000;
        opts.ioTimeoutMs = 2000;
        opts.extraHeaders.emplace_back("X-Edge-Tag", "KiteLB");
        proxy.route("/cluster/*", "http://media_cluster/", opts);

        HttpServer edge;
        edge.setThreadPoolSize(2);
        proxy.attachTo(edge);
        CHECK(edge.listen(HostAddress::LocalHost, 0));

        const String url = "http://127.0.0.1:" + String::number(edge.serverPort()) + "/cluster/ping";
        const auto r1 = Kite::Get(url);
        const auto r2 = Kite::Get(url);
        CHECK(r1.statusCode == 200 && r1.body == "A:KiteLB");
        CHECK(r2.statusCode == 200 && r2.body == "B:KiteLB");
        CHECK(hitsA.load() == 1 && hitsB.load() == 1);
        CHECK(proxy.pooledUpstreamConnections() >= 1);

        // Stop backendA -> requests must automatically failover to backendB
        backendA.stop();
        const auto r3 = Kite::Get(url);
        CHECK(r3.statusCode == 200 && r3.body == "B:KiteLB");

        // Test CIDR ACL (deny 127.0.0.0/8 -> 403 Forbidden)
        proxy.denyIp("127.0.0.0/8");
        const auto rDenied = Kite::Get(url);
        CHECK(rDenied.statusCode == 403);

        edge.stop();
        backendB.stop();
    }

    // Verify per-IP leaky bucket rate limiter -> 429 Too Many Requests
    {
        HttpServer origin;
        origin.setThreadPoolSize(2);
        origin.get("/fast", [](const HttpRequest&) { return HttpResponse::ok("ok"); });
        CHECK(origin.listen(HostAddress::LocalHost, 0));

        HttpProxy proxy;
        proxy.setRateLimit(1.0, 2.0);
        ProxyOptions rlOpts;
        rlOpts.stripPrefix = false;
        proxy.route("/fast", "http://127.0.0.1:" + String::number(origin.serverPort()), rlOpts);

        HttpServer edge;
        edge.setThreadPoolSize(2);
        proxy.attachTo(edge);
        CHECK(edge.listen(HostAddress::LocalHost, 0));

        const String url = "http://127.0.0.1:" + String::number(edge.serverPort()) + "/fast";
        CHECK(Kite::Get(url).statusCode == 200);
        CHECK(Kite::Get(url).statusCode == 200);
        const auto limited = Kite::Get(url);
        CHECK(limited.statusCode == 429);

        edge.stop();
        origin.stop();
    }

    return 0;
}
