// SPDX-License-Identifier: Apache-2.0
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

    return 0;
}
