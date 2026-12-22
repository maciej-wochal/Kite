#include <Kite/Core.h>
#include <Kite/WebSocket.h>

#include "TestAssert.h"
#include <cstdint>

using namespace Kite;

int runWebSocketExtendedTests()
{
    // 7. CancelToken dla WebSocket (ws://) oraz MqttClient
    {
        CancelToken preWsToken;
        preWsToken.cancel();
        WebSocket preWs;
        preWs.setCancelToken(preWsToken);
        assert(preWs.isCanceled());
        assert(!preWs.open(Url("ws://127.0.0.1:12345/ws"), 1000));
        assert(preWs.errorString().contains("canceled"));

        // Anulowanie WebSocket::open w trakcie handshake HTTP Upgrade przez CancelToken
        TcpServer stallWsSrv;
        assert(stallWsSrv.listen(HostAddress::LocalHost, 0));
        const uint16_t stallWsPort = stallWsSrv.serverPort();
        AtomicBool acceptedWs{false};
        AtomicBool stopStallWs{false};
        auto stallWsThread = Thread::create(
            [&](Thread&)
            {
                if (!stallWsSrv.waitForNewConnection(2000))
                    return;
                auto peer = stallWsSrv.nextPendingConnection();
                if (!peer)
                    return;
                acceptedWs.store(true);
                while (!stopStallWs.load())
                    Thread::msleep(10);
                peer->disconnectFromHost();
            }
        );
        stallWsThread->start();

        CancelToken midWsToken;
        WebSocket midWs;
        midWs.setCancelToken(midWsToken);
        AtomicBool wsOpenOk{true};
        ElapsedTimer wsTimer;
        wsTimer.start();
        auto wsOpenThread = Thread::create(
            [&](Thread&)
            {
                wsOpenOk.store(midWs.open(Url("ws://127.0.0.1:" + String::number(stallWsPort) + "/chat"), 4000));
            }
        );
        wsOpenThread->start();
        for (int i = 0; i < 200 && !acceptedWs.load(); ++i)
            Thread::msleep(5);
        assert(acceptedWs.load());
        Thread::msleep(20);
        midWsToken.cancel();
        wsOpenThread->wait();
        const Kite::int64 wsCancelMs = wsTimer.elapsed();
        stopStallWs.store(true);
        stallWsThread->wait();
        stallWsSrv.close();

        assert(!wsOpenOk.load());
        assert(midWs.isCanceled());
        assert(wsCancelMs < 1500);

        // MqttClient z MqttConnectOptions::cancelToken (anulowanie w trakcie oczekiwania na CONNACK)
        TcpServer stallMqttSrv;
        assert(stallMqttSrv.listen(HostAddress::LocalHost, 0));
        const uint16_t stallMqttPort = stallMqttSrv.serverPort();
        AtomicBool acceptedMqtt{false};
        AtomicBool stopStallMqtt{false};
        auto stallMqttThread = Thread::create(
            [&](Thread&)
            {
                if (!stallMqttSrv.waitForNewConnection(2000))
                    return;
                auto peer = stallMqttSrv.nextPendingConnection();
                if (!peer)
                    return;
                acceptedMqtt.store(true);
                while (!stopStallMqtt.load())
                    Thread::msleep(10);
                peer->disconnectFromHost();
            }
        );
        stallMqttThread->start();

        CancelToken mqttToken;
        MqttConnectOptions mqttOpts;
        mqttOpts.clientId = "cancel-mqtt-client";
        mqttOpts.autoReconnect = false;
        mqttOpts.connectTimeoutMs = 4000;
        mqttOpts.cancelToken = mqttToken;

        MqttClient mqttClient;
        AtomicBool mqttOk{true};
        ElapsedTimer mqttTimer;
        mqttTimer.start();
        auto mqttConnectThread = Thread::create(
            [&](Thread&)
            {
                mqttOk.store(mqttClient.connect("127.0.0.1", stallMqttPort, mqttOpts));
            }
        );
        mqttConnectThread->start();
        for (int i = 0; i < 200 && !acceptedMqtt.load(); ++i)
            Thread::msleep(5);
        assert(acceptedMqtt.load());
        Thread::msleep(20);
        mqttToken.cancel();
        mqttConnectThread->wait();
        const Kite::int64 mqttCancelMs = mqttTimer.elapsed();
        stopStallMqtt.store(true);
        stallMqttThread->wait();
        stallMqttSrv.close();

        assert(!mqttOk.load());
        assert(mqttClient.isCanceled());
        assert(mqttClient.lastError().contains("canceled"));
        assert(mqttCancelMs < 1500);
    }

    // 8. State getters, frame/message options, URL errors, pendingConnections, and maxClients limit in WebSocketServer
    {
        WebSocket badWs;
        assert(!badWs.open(Url()));
        assert(badWs.errorString().contains("Invalid"));
        assert(!badWs.open(Url("http://127.0.0")));
        assert(badWs.errorString().contains("scheme"));
        assert(badWs.sendTextMessage("x") == -1);
        assert(badWs.sendBinaryMessage(ByteArray("x")) == -1);
        badWs.ping();

        badWs.setMaxFrameSize(512);
        assert(badWs.maxFrameSize() == 1024);
        badWs.setMaxFrameSize(65536);
        assert(badWs.maxFrameSize() == 65536);

        badWs.setMaxMessageSize(512);
        assert(badWs.maxMessageSize() == 1024);
        badWs.setMaxMessageSize(1048576);
        assert(badWs.maxMessageSize() == 1048576);

        badWs.setAutoReconnect(true, 100, 1000);
        assert(badWs.autoReconnect());
        badWs.setAutoReconnect(false);
        assert(!badWs.autoReconnect());

        CancelToken tok;
        badWs.setCancelToken(tok);
        assert(!badWs.cancelToken().isCanceled());
        badWs.cancel();
        assert(badWs.isCanceled());

        // Server without onNewConnection -> hasPendingConnections() / nextPendingConnection(), broadcastText, and maxClients
        WebSocketServer queueSrv("QueueWsServer");
        assert(queueSrv.serverName() == "QueueWsServer");
        assert(queueSrv.secureMode() == WebSocketServer::NonSecureMode);
        assert(!queueSrv.hasPendingConnections());
        assert(queueSrv.nextPendingConnection() == nullptr);

        queueSrv.setMaxClients(1);
        assert(queueSrv.maxClients() == 1);
        assert(queueSrv.listen(HostAddress::LocalHost, 0));
        assert(queueSrv.serverAddress() == HostAddress::LocalHost);

        WebSocket c1;
        c1.setRequestHeaders({{"X-Custom-Header", "KiteVal"}});
        const Url qUrl("ws://127.0.0.1:" + String::number(queueSrv.serverPort()) + "/q");
        assert(c1.open(qUrl, 2000));
        assert(c1.requestUrl().path() == "/q");
        assert(c1.peerPort() == queueSrv.serverPort());
        assert(!c1.peerAddress().isNull());
        assert(c1.bytesToWrite() == 0);

        for (int i = 0; i < 100 && !queueSrv.hasPendingConnections(); ++i)
            Thread::msleep(10);
        assert(queueSrv.hasPendingConnections());
        auto accepted1 = queueSrv.nextPendingConnection();
        assert(accepted1 != nullptr);
        assert(queueSrv.activeClientCount() == 1);

        // Drugi klient przekracza maxClients=1
        WebSocket c2;
        if (c2.open(qUrl, 500))
        {
            Thread::msleep(30);
            c2.close();
        }

        String gotBroadcast;
        Mutex bMutex;
        c1.onTextMessageReceived = [&](const String& m)
        {
            MutexLocker l(bMutex);
            gotBroadcast = m;
        };
        queueSrv.broadcastText("hello-all");
        for (int i = 0; i < 100; ++i)
        {
            {
                MutexLocker l(bMutex);
                if (gotBroadcast == "hello-all")
                    break;
            }
            Thread::msleep(10);
        }
        {
            MutexLocker l(bMutex);
            assert(gotBroadcast == "hello-all");
        }

        c1.close(WebSocket::CloseCodeNormal, "Done");
        assert(c1.closeCode() == WebSocket::CloseCodeNormal);
        assert(c1.closeReason() == "Done");
        accepted1->close();
        queueSrv.close();
        assert(queueSrv.errorString().isEmpty());
    }

    // 9. Frame fragmentation (FIN=0 + 0x00 continuation) and rejecting frames violating RFC 6455 (RSV1 != 0, maxFrameSize)
    {
        auto sendRawServerFrames =
            [](const ByteArray& serverFrames, int maxFrameSz, String& outText, bool& outDisconnected)
        {
            TcpServer rawSrv;
            assert(rawSrv.listen(HostAddress::LocalHost, 0));
            const uint16_t rawPort = rawSrv.serverPort();

            auto srvThread = Thread::create(
                [&](Thread&)
                {
                    if (!rawSrv.waitForNewConnection(2000))
                        return;
                    auto sock = rawSrv.nextPendingConnection();
                    if (!sock)
                        return;
                    ByteArray req;
                    while (req.indexOf("\r\n\r\n") == ByteArray::npos)
                    {
                        ByteArray chunk = sock->read(4096, 1000);
                        if (chunk.isEmpty())
                            break;
                        req.append(chunk);
                    }
                    String key;
                    for (const auto& line : req.toString().split("\r\n"))
                    {
                        if (line.toLower().startsWith("sec-websocket-key:"))
                            key = line.mid(18).trimmed();
                    }
                    const String accept = Kite::WebSocketDetail::computeAcceptKey(key);
                    const String resp = "HTTP/1.1 101 Switching Protocols\r\n"
                                        "Upgrade: websocket\r\n"
                                        "Connection: Upgrade\r\n"
                                        "Sec-WebSocket-Accept: " +
                                        accept + "\r\n\r\n";
                    sock->write(resp.constData(), resp.size(), 1000);
                    Thread::msleep(20);
                    sock->write(serverFrames.constData(), serverFrames.size(), 1000);
                    Thread::msleep(60);
                    sock->disconnectFromHost();
                }
            );
            srvThread->start();

            WebSocket ws;
            ws.setMaxFrameSize(maxFrameSz);
            Mutex m;
            AtomicBool disconnected{false};
            ws.onTextMessageReceived = [&](const String& msg)
            {
                MutexLocker l(m);
                outText = msg;
            };
            ws.onDisconnected = [&]()
            {
                disconnected.store(true);
            };
            assert(ws.open(Url("ws://127.0.0.1:" + String::number(rawPort) + "/frag"), 2000));
            Thread::msleep(80);
            outDisconnected = disconnected.load() || (ws.state() == WebSocket::UnconnectedState);
            ws.close();
            srvThread->wait();
            rawSrv.close();
        };

        // 1) Fragmented text message: "Hel" (FIN=0, op=1) + "lo" (FIN=1, op=0)
        ByteArray fragFrames;
        fragFrames.append(static_cast<uint8>(0x01));
        fragFrames.append(static_cast<uint8>(0x03));
        fragFrames.append("Hel", 3);
        fragFrames.append(static_cast<uint8>(0x80));
        fragFrames.append(static_cast<uint8>(0x02));
        fragFrames.append("lo", 2);

        String fragText;
        bool fragDisc = false;
        sendRawServerFrames(fragFrames, 65536, fragText, fragDisc);
        assert(fragText == "Hello");

        // 2) Non-zero RSV1 bit (0xC1) -> disconnect with CloseCodeProtocolError
        ByteArray rsvFrame;
        rsvFrame.append(static_cast<uint8>(0xC1));
        rsvFrame.append(static_cast<uint8>(0x01));
        rsvFrame.append("x", 1);

        String rsvText;
        bool rsvDisc = false;
        sendRawServerFrames(rsvFrame, 65536, rsvText, rsvDisc);
        assert(rsvDisc);

        // 3) Frame larger than maxFrameSize (2048 > 1024) -> disconnect with CloseCodeTooMuchData
        ByteArray bigHeader;
        bigHeader.append(static_cast<uint8>(0x81));
        bigHeader.append(static_cast<uint8>(126));
        bigHeader.append(static_cast<uint8>(0x08));
        bigHeader.append(static_cast<uint8>(0x00));

        String bigText;
        bool bigDisc = false;
        sendRawServerFrames(bigHeader, 1024, bigText, bigDisc);
        assert(bigDisc);

        // 4) Ramka kontrolna Ping z FIN=0 (0x09) -> CloseCodeProtocolError (linia 1097)
        ByteArray badCtrlFrame;
        badCtrlFrame.append(static_cast<uint8>(0x09));
        badCtrlFrame.append(static_cast<uint8>(0x01));
        badCtrlFrame.append("p", 1);

        String ctrlText;
        bool ctrlDisc = false;
        sendRawServerFrames(badCtrlFrame, 65536, ctrlText, ctrlDisc);
        assert(ctrlDisc);

        // 5) Unexpected continuation frame (FIN=1, op=0x00) without an active message -> CloseCodeProtocolError (line 1196)
        ByteArray orphanContFrame;
        orphanContFrame.append(static_cast<uint8>(0x80));
        orphanContFrame.append(static_cast<uint8>(0x02));
        orphanContFrame.append("ok", 2);

        String contText;
        bool contDisc = false;
        sendRawServerFrames(orphanContFrame, 65536, contText, contDisc);
        assert(contDisc);
    }

    // 10. HTTP handshake rejection (403 Forbidden), invalid Sec-WebSocket-Accept, canceled CancelToken, and invalid MQTT URL
    {
        auto testRawHttpHandshake = [](const String& rawHttpResponse, String& outErr)
        {
            TcpServer badHsSrv;
            assert(badHsSrv.listen(HostAddress::LocalHost, 0));
            const uint16_t port = badHsSrv.serverPort();

            auto srvThread = Thread::create(
                [&](Thread&)
                {
                    if (!badHsSrv.waitForNewConnection(2000))
                        return;
                    auto sock = badHsSrv.nextPendingConnection();
                    if (!sock)
                        return;
                    ByteArray req;
                    while (req.indexOf("\r\n\r\n") == ByteArray::npos)
                    {
                        ByteArray chunk = sock->read(4096, 1000);
                        if (chunk.isEmpty())
                            break;
                        req.append(chunk);
                    }
                    sock->write(rawHttpResponse.constData(), rawHttpResponse.size(), 1000);
                    Thread::msleep(30);
                    sock->disconnectFromHost();
                }
            );
            srvThread->start();

            WebSocket ws;
            assert(!ws.open(Url("ws://127.0.0.1:" + String::number(port) + "/reject"), 2000));
            outErr = ws.errorString();
            srvThread->wait();
            badHsSrv.close();
        };

        String err403;
        testRawHttpHandshake("HTTP/1.1 403 Forbidden\r\nConnection: close\r\n\r\n", err403);
        assert(err403.contains("403"));

        String errBadAccept;
        testRawHttpHandshake(
            "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: wrong_key\r\n\r\n",
            errBadAccept
        );
        assert(errBadAccept.contains("Invalid WebSocket handshake"));

        String errHugeHeader = "HTTP/1.1 101 Switching Protocols\r\nX-Pad: " + String(70000, 'A') + "\r\n\r\n";
        String outHugeErr;
        testRawHttpHandshake(errHugeHeader, outHugeErr);
        assert(outHugeErr.contains("too large"));

        // Canceling WebSocket connection via pre-canceled CancelToken
        CancelToken canceledTok;
        canceledTok.cancel();
        WebSocket canceledWs;
        canceledWs.setCancelToken(canceledTok);
        assert(!canceledWs.open(Url("ws://127.0.0.1:1/canceled"), 1000));
        assert(canceledWs.errorString().contains("canceled"));

        // URL and missing connection validation in MqttClient
        Kite::MqttClient mqtt;
        assert(!mqtt.connect(Url("http://127.0.0.1:1883")));
        assert(mqtt.lastError().contains("Unsupported MQTT URL scheme"));
        assert(!mqtt.connect(Url("mqtt://:1883")));
        assert(!mqtt.publish("test/topic", ByteArray("v")));
        assert(!mqtt.subscribe("test/#"));
        assert(!mqtt.unsubscribe("test/#"));

        CancelToken mqttTok;
        mqttTok.cancel();
        mqtt.setCancelToken(mqttTok);
        assert(!mqtt.connect(Url("mqtt://127.0.0.1:1883")));
        assert(mqtt.lastError().contains("canceled"));
    }

    // 11. Exceeding maxMessageSize (single and multi-frame), SecureMode without certificates, HTTP 400 in WebSocketServer, and MQTT session (CONNACK, QoS 1 PUBACK, UNSUBSCRIBE)
    {
        // a) Exceeding maxMessageSize in a single frame and in a multi-frame message
        {
            TcpServer maxMsgSrv;
            assert(maxMsgSrv.listen(HostAddress::LocalHost, 0));
            const uint16_t maxMsgPort = maxMsgSrv.serverPort();

            auto srvThr = Thread::create(
                [&](Thread&)
                {
                    for (int step = 0; step < 2; ++step)
                    {
                        if (!maxMsgSrv.waitForNewConnection(2000))
                            return;
                        auto sock = maxMsgSrv.nextPendingConnection();
                        if (!sock)
                            return;
                        ByteArray req;
                        while (req.indexOf("\r\n\r\n") == ByteArray::npos)
                        {
                            ByteArray ch = sock->read(4096, 1000);
                            if (ch.isEmpty())
                                break;
                            req.append(ch);
                        }
                        String key;
                        for (const auto& line : req.toString().split("\r\n"))
                        {
                            if (line.toLower().startsWith("sec-websocket-key:"))
                                key = line.mid(18).trimmed();
                        }
                        const String resp = "HTTP/1.1 101 Switching Protocols\r\n"
                                            "Upgrade: websocket\r\n"
                                            "Connection: Upgrade\r\n"
                                            "Sec-WebSocket-Accept: " +
                                            Kite::WebSocketDetail::computeAcceptKey(key) + "\r\n\r\n";
                        sock->write(resp.constData(), resp.size(), 1000);
                        Thread::msleep(15);

                        if (step == 0)
                        {
                            ByteArray f;
                            f.append(static_cast<uint8>(0x81));
                            f.append(static_cast<uint8>(32));
                            f.append(ByteArray(32, 'X'));
                            sock->write(f.constData(), f.size(), 1000);
                        }
                        else
                        {
                            ByteArray f1;
                            f1.append(static_cast<uint8>(0x01));
                            f1.append(static_cast<uint8>(12));
                            f1.append(ByteArray(12, 'A'));
                            ByteArray f2;
                            f2.append(static_cast<uint8>(0x80));
                            f2.append(static_cast<uint8>(12));
                            f2.append(ByteArray(12, 'B'));
                            sock->write(f1.constData(), f1.size(), 1000);
                            sock->write(f2.constData(), f2.size(), 1000);
                        }
                        Thread::msleep(60);
                        sock->disconnectFromHost();
                    }
                }
            );
            srvThr->start();

            for (int step = 0; step < 2; ++step)
            {
                WebSocket ws;
                ws.setMaxMessageSize(16);
                assert(ws.open(Url("ws://127.0.0.1:" + String::number(maxMsgPort) + "/limit"), 2000));
                ElapsedTimer waitClose;
                waitClose.start();
                while (ws.state() != WebSocket::UnconnectedState && !waitClose.hasExpired(1000))
                {
                    Thread::msleep(10);
                }
                assert(ws.state() == WebSocket::UnconnectedState);
                ws.close();
            }
            srvThr->wait();
            maxMsgSrv.close();
        }

        // b) WebSocketServer SecureMode without certificates and HTTP 400 Bad Request for a plain HTTP client
        {
            WebSocketServer badSecureSrv("BadSecure", WebSocketServer::SecureMode);
            assert(!badSecureSrv.listen(HostAddress::LocalHost, 0));
#ifdef KITE_ENABLE_SSL
            assert(badSecureSrv.errorString().contains("SSL certificate"));
#else
            assert(badSecureSrv.errorString().contains("KITE_ENABLE_SSL"));
#endif

            WebSocketServer plainSrv;
            assert(plainSrv.listen(HostAddress::LocalHost, 0));
            const uint16_t srvPort = plainSrv.serverPort();

            Kite::TcpSocket rawHttpCli;
            assert(rawHttpCli.connectToHost(HostAddress::LocalHost, srvPort, 1000));
            rawHttpCli.write("GET / HTTP/1.1\r\nHost: localhost\r\n\r\n");
            const ByteArray httpReply = rawHttpCli.read(512, 1000);
            assert(httpReply.toString().contains("400 Bad Request"));
            rawHttpCli.disconnectFromHost();
            plainSrv.close();
        }

        // c) Kompletna sesja MqttClient z lokalnym mockiem brokera (CONNACK, SUBSCRIBE + aktualizacja handlera, PUBLISH QoS 1 + PUBACK, UNSUBSCRIBE + UNSUBACK)
        {
            TcpServer mqttBroker;
            assert(mqttBroker.listen(HostAddress::LocalHost, 0));
            const uint16_t brokerPort = mqttBroker.serverPort();

            Kite::AtomicBool gotClientPubAck{false};
            auto brokerThr = Thread::create(
                [&](Thread&)
                {
                    if (!mqttBroker.waitForNewConnection(2000))
                        return;
                    auto sock = mqttBroker.nextPendingConnection();
                    if (!sock)
                        return;

                    // 1. Receive CONNECT and send back CONNACK (0x20 0x02 0x00 0x00)
                    (void)sock->read(256, 1000);
                    const uint8 connack[4] = {0x20, 0x02, 0x00, 0x00};
                    sock->write(reinterpret_cast<const char*>(connack), 4, 1000);

                    // 2. Receive SUBSCRIBE and send back SUBACK (0x90 0x03 pktIdHi pktIdLo 0x01)
                    const ByteArray subPkt = sock->read(256, 1000);
                    if (subPkt.size() >= 4)
                    {
                        const uint8 suback[5] = {
                            0x90, 0x03, static_cast<uint8>(subPkt[2]), static_cast<uint8>(subPkt[3]), 0x01
                        };
                        sock->write(reinterpret_cast<const char*>(suback), 5, 1000);
                    }

                    // 3. Send PUBLISH QoS 1 (0x32) to client on topic "sensors/temp" with packetId=7 and payload "23.5"
                    ByteArray pub;
                    pub.append(static_cast<uint8>(0x32));
                    const String topic = "sensors/temp";
                    const String payload = "23.5";
                    const uint8 remLen = static_cast<uint8>(2 + topic.size() + 2 + payload.size());
                    pub.append(remLen);
                    pub.append(static_cast<uint8>(0x00));
                    pub.append(static_cast<uint8>(topic.size()));
                    pub.append(topic.constData(), topic.size());
                    pub.append(static_cast<uint8>(0x00));
                    pub.append(static_cast<uint8>(0x07));
                    pub.append(payload.constData(), payload.size());
                    sock->write(pub.constData(), pub.size(), 1000);

                    // 4. Odbierz PUBACK (0x40 0x02 0x00 0x07)
                    const ByteArray ack = sock->read(64, 1000);
                    if (ack.size() >= 4 && static_cast<uint8>(ack[0]) == 0x40 && static_cast<uint8>(ack[3]) == 0x07)
                        gotClientPubAck.store(true);

                    // 5. Receive UNSUBSCRIBE (0xA2) and send back UNSUBACK (0xB0 0x02 pktIdHi pktIdLo)
                    const ByteArray unsubPkt = sock->read(256, 1000);
                    if (unsubPkt.size() >= 4 && static_cast<uint8>(unsubPkt[0]) == 0xA2)
                    {
                        const uint8 unsuback[4] = {
                            0xB0, 0x02, static_cast<uint8>(unsubPkt[2]), static_cast<uint8>(unsubPkt[3])
                        };
                        sock->write(reinterpret_cast<const char*>(unsuback), 4, 1000);
                    }
                    Thread::msleep(40);
                    sock->disconnectFromHost();
                }
            );
            brokerThr->start();

            Kite::MqttClient cli;
            Kite::MqttConnectOptions opts;
            opts.connectTimeoutMs = 2000;
            opts.keepAliveSeconds = 30;
            assert(cli.connect(Url("mqtt://127.0.0.1:" + String::number(brokerPort)), opts));
            assert(cli.isConnected());

            Kite::AtomicBool gotQos1Msg{false};
            assert(cli.subscribe(
                "sensors/#",
                Kite::MqttQoS::AtLeastOnce,
                [&](const Kite::MqttMessage& msg)
                {
                    if (msg.topic == "sensors/temp" && msg.payload.toString() == "23.5")
                        gotQos1Msg.store(true);
                }
            ));

            for (int i = 0; i < 100 && (!gotQos1Msg.load() || !gotClientPubAck.load()); ++i)
                Thread::msleep(10);
            assert(gotQos1Msg.load());
            assert(gotClientPubAck.load());

            assert(cli.unsubscribe("sensors/#"));
            // Publikacja > 127 B (wielobajtowe Remaining Length)
            assert(cli.publish("sensors/bulk", ByteArray(256, 'M'), Kite::MqttQoS::AtMostOnce));
            cli.disconnect();
            brokerThr->wait();
            mqttBroker.close();
        }

        // 13. WebSocket onError, CancelToken przy connect, setMaxClients(1) na serwerze oraz limit rozmiaru w ramkach pofragmentowanych
        {
            Kite::AtomicBool gotWsError{false};
            WebSocket failWs;
            failWs.onError = [&](const String& err) {
                if (!err.isEmpty())
                    gotWsError.store(true);
            };
            assert(!failWs.open(Url("ws://127.0.0.1:1/ws"), 100));
            assert(gotWsError.load());

            CancelToken preCancelWs;
            preCancelWs.cancel();
            WebSocket canceledWs;
            canceledWs.setCancelToken(preCancelWs);
            assert(!canceledWs.open(Url("ws://127.0.0.1:1/ws"), 100));
            assert(canceledWs.errorString().contains("canceled"));

            // WebSocketServer z limitem maxClients = 1 -> drugi klient odrzucony z CloseCodeGoingAway
            WebSocketServer limitedSrv;
            limitedSrv.setMaxClients(1);
            assert(limitedSrv.listen(HostAddress::LocalHost, 0));
            const Kite::uint16 limPort = limitedSrv.serverPort();

            WebSocket cli1;
            assert(cli1.open(Url("ws://127.0.0.1:" + String::number(limPort) + "/lim"), 1500));
            assert(cli1.state() == WebSocket::ConnectedState);

            Kite::AtomicBool secondClosed{false};
            WebSocket cli2;
            cli2.onDisconnected = [&]() { secondClosed.store(true); };
            if (cli2.open(Url("ws://127.0.0.1:" + String::number(limPort) + "/lim"), 1000))
            {
                for (int i = 0; i < 100 && !secondClosed.load(); ++i)
                    Thread::msleep(10);
                assert(secondClosed.load());
            }
            cli1.close();
            cli2.close();
            limitedSrv.close();

            // Fragmented message exceeding maxMessageSize (0x01 + 0x00 frames > 20 B)
            TcpServer rawOverflowSrv;
            assert(rawOverflowSrv.listen(HostAddress::LocalHost, 0));
            const Kite::uint16 ovfPort = rawOverflowSrv.serverPort();
            auto ovfThr = Thread::create([&](Thread&) {
                if (!rawOverflowSrv.waitForNewConnection(1500))
                    return;
                auto conn = rawOverflowSrv.nextPendingConnection();
                if (!conn)
                    return;
                ByteArray hs;
                while (hs.indexOf("\r\n\r\n") == ByteArray::npos)
                {
                    const ByteArray chunk = conn->read(2048, 1000);
                    if (chunk.isEmpty())
                        return;
                    hs.append(chunk);
                }
                String wsKey;
                for (const auto& line : hs.toString().split("\r\n"))
                {
                    if (line.startsWith("Sec-WebSocket-Key:"))
                        wsKey = line.sliced(18).trimmed();
                }
                const String resp = "HTTP/1.1 101 Switching Protocols\r\n"
                                    "Upgrade: websocket\r\n"
                                    "Connection: Upgrade\r\n"
                                    "Sec-WebSocket-Accept: " +
                                    Kite::WebSocketDetail::computeAcceptKey(wsKey.view()) + "\r\n\r\n";
                conn->write(resp.view(), 1000);

                ByteArray f1 = Kite::WebSocketDetail::encodeFrame(0x01u, "1234567890", 10, false);
                f1[0] = static_cast<char>(static_cast<unsigned char>(f1[0]) & 0x7Fu);
                const ByteArray f2 = Kite::WebSocketDetail::encodeFrame(0x00u, "ABCDEFGHIJKLMNO", 15, false);
                conn->write(f1, 1000);
                conn->write(f2, 1000);
                Thread::msleep(50);
                conn->disconnectFromHost();
            });
            ovfThr->start();

            Kite::AtomicBool ovfClosed{false};
            WebSocket ovfCli;
            ovfCli.setMaxMessageSize(20);
            ovfCli.onDisconnected = [&]() { ovfClosed.store(true); };
            assert(ovfCli.open(Url("ws://127.0.0.1:" + String::number(ovfPort) + "/ovf"), 1500));
            for (int i = 0; i < 100 && !ovfClosed.load(); ++i)
                Thread::msleep(10);
            assert(ovfClosed.load());
            assert(ovfCli.state() == WebSocket::UnconnectedState);
            ovfCli.close();
            ovfThr->wait();
            rawOverflowSrv.close();

            // MqttClient StringView connect("mqtt://..." / "mqtts://..."), pusty topicFilter oraz aktualizacja subskrypcji
            Kite::MqttClient edgeMqtt;
            assert(!edgeMqtt.subscribe("", Kite::MqttQoS::AtMostOnce));
            assert(!edgeMqtt.subscribe("sensors/#", Kite::MqttQoS::AtMostOnce, [&](const Kite::MqttMessage&) {}));
            assert(!edgeMqtt.subscribe("sensors/#", Kite::MqttQoS::AtLeastOnce, [&](const Kite::MqttMessage&) {}));
            assert(!edgeMqtt.connect(StringView("mqtt://127.0.0.1:1")));
            assert(!edgeMqtt.connect(StringView("mqtts://127.0.0.1:1")));
        }
    }

    return 0;
}
