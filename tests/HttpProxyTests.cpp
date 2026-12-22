// SPDX-License-Identifier: Apache-2.0
#include <Kite/Dir.h>
#include <Kite/File.h>
#include <Kite/Format.h>
#include <Kite/HttpClient.h>
#include <Kite/HttpProxy.h>
#include <Kite/HttpServer.h>
#include <Kite/WebSocket.h>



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
    Mutex serverConnMutex;
    std::shared_ptr<WebSocket> serverConn;
    auto backendWorker = Thread::create([&](Thread&)
    {
        while (!stopBackendWorker.load())
        {
            if (wsBackend.hasPendingConnections())
            {
                auto conn = wsBackend.nextPendingConnection();
                if (conn)
                {
                    conn->onTextMessageReceived = [raw = conn.get()](const String& msg)
                    {
                        raw->sendTextMessage(String("answer:") + msg);
                    };
                    MutexLocker lock(serverConnMutex);
                    serverConn = std::move(conn);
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
    for (int i = 0; i < 50; ++i)
    {
        {
            MutexLocker lock(serverConnMutex);
            if (serverConn)
                break;
        }
        Thread::msleep(5);
    }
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
    {
        MutexLocker lock(serverConnMutex);
        if (serverConn)
            serverConn->close();
    }
    proxy.stop();
    edge.stop();
    wsBackend.close();

    CHECK(receivedReply == "answer:v=0\r\no=webrtc-offer");
    return 0;
}


int main()
{
    int rc = testHttpAndHlsStreamingProxy();
    if (rc != 0)
        return rc;

    rc = testWebSocketSignalingTunnelAndAuthGuard();
    if (rc != 0)
        return rc;

    extern int runHttpProxyTunnelsAndTlsTests();
    rc = runHttpProxyTunnelsAndTlsTests();
    if (rc != 0)
        return rc;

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
