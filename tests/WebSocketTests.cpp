#include <Kite/Kite.h>

#include "TestAssert.h"
#include <cstdint>

#ifdef KITE_ENABLE_SSL
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

static bool generateWssTestCert(const String& certFile, const String& keyFile, const char* commonName, const char* sanList)
{
    EVP_PKEY* pkey = ::EVP_RSA_gen(2048);
    if (!pkey)
        return false;

    X509* x509 = ::X509_new();
    ::X509_set_version(x509, 2);
    ::ASN1_INTEGER_set(::X509_get_serialNumber(x509), 1);
    ::X509_gmtime_adj(::X509_getm_notBefore(x509), 0);
    ::X509_gmtime_adj(::X509_getm_notAfter(x509), 3600);
    ::X509_set_pubkey(x509, pkey);

    X509_NAME* name = ::X509_get_subject_name(x509);
    ::X509_NAME_add_entry_by_txt(
        name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>(commonName), -1, -1, 0
    );
    ::X509_set_issuer_name(x509, name);

    if (sanList && sanList[0] != '\0')
    {
        X509V3_CTX ctx;
        X509V3_set_ctx_nodb(&ctx);
        ::X509V3_set_ctx(&ctx, x509, x509, nullptr, nullptr, 0);
        X509_EXTENSION* ext = ::X509V3_EXT_conf_nid(nullptr, &ctx, NID_subject_alt_name, sanList);
        if (ext)
        {
            ::X509_add_ext(x509, ext, -1);
            ::X509_EXTENSION_free(ext);
        }
    }

    ::X509_sign(x509, pkey, ::EVP_sha256());

    BIO* keyBio = ::BIO_new(::BIO_s_mem());
    BIO* certBio = ::BIO_new(::BIO_s_mem());
    bool ok = keyBio && certBio && ::PEM_write_bio_PrivateKey(keyBio, pkey, nullptr, nullptr, 0, nullptr, nullptr) == 1 &&
              ::PEM_write_bio_X509(certBio, x509) == 1;
    if (ok)
    {
        char* kData = nullptr;
        const long kLen = ::BIO_get_mem_data(keyBio, &kData);
        char* cData = nullptr;
        const long cLen = ::BIO_get_mem_data(certBio, &cData);
        File kf(keyFile);
        File cf(certFile);
        ok = kf.open(File::WriteOnly) && kf.writeBytes(Kite::ByteArrayView(kData, static_cast<Kite::sizetype>(kLen))) &&
             cf.open(File::WriteOnly) && cf.writeBytes(Kite::ByteArrayView(cData, static_cast<Kite::sizetype>(cLen)));
    }
    if (keyBio)
        ::BIO_free(keyBio);
    if (certBio)
        ::BIO_free(certBio);
    ::X509_free(x509);
    ::EVP_PKEY_free(pkey);
    return ok;
}
#endif

int main()
{
    WebSocketServer server("KiteTestWsServer");
    AtomicInt serverTextCount{0};
    AtomicInt serverBinCount{0};

    server.onNewConnection = [&](auto client)
    {
        client->onTextMessageReceived = [client, &serverTextCount](const String& msg)
        {
            serverTextCount.fetch_add(1);
            client->sendTextMessage("echo:" + msg);
        };
        client->onBinaryMessageReceived = [client, &serverBinCount](const ByteArray& bin)
        {
            serverBinCount.fetch_add(1);
            ByteArray reply("BIN:");
            reply.append(bin);
            client->sendBinaryMessage(reply);
        };
    };

    assert(server.listen(HostAddress::LocalHost, 0));
    assert(server.isListening());
    const uint16_t port = server.serverPort();
    assert(port > 0);

    WebSocket client;
    AtomicBool connected{false};
    AtomicBool pongReceived{false};
    String lastText;
    ByteArray lastBinary;
    Mutex dataMutex;

    client.onConnected = [&]()
    {
        connected.store(true);
    };
    client.onTextMessageReceived = [&](const String& msg)
    {
        MutexLocker lock(dataMutex);
        lastText = msg;
    };
    client.onBinaryMessageReceived = [&](const ByteArray& bin)
    {
        MutexLocker lock(dataMutex);
        lastBinary = bin;
    };
    client.onPong = [&](int64_t, const ByteArray& payload)
    {
        if (payload.toString() == "hb")
            pongReceived.store(true);
    };

    const Url wsUrl("ws://127.0.0.1:" + String::number(port) + "/live");
    assert(client.open(wsUrl, 3000));
    assert(connected.load());
    assert(client.isValid());

    assert(client.sendTextMessage("Hello WebSocket!") > 0);
    for (int i = 0; i < 100; ++i)
    {
        {
            MutexLocker lock(dataMutex);
            if (lastText == "echo:Hello WebSocket!")
                break;
        }
        Thread::msleep(10);
    }
    {
        MutexLocker lock(dataMutex);
        assert(lastText == "echo:Hello WebSocket!");
    }

    ByteArray largePayload(70000, '\x5A');
    largePayload.prepend(static_cast<uint8_t>(0xFF));
    largePayload.append(static_cast<uint8_t>(0xD9));
    assert(client.sendBinaryMessage(largePayload) == 70002);
    for (int i = 0; i < 150; ++i)
    {
        {
            MutexLocker lock(dataMutex);
            if (lastBinary.size() == 70006)
                break;
        }
        Thread::msleep(10);
    }
    {
        MutexLocker lock(dataMutex);
        assert(lastBinary.size() == 70006);
        assert(lastBinary.startsWith('B'));
        assert(lastBinary.endsWith(static_cast<uint8_t>(0xD9)));
    }

    client.ping(ByteArray("hb"));
    for (int i = 0; i < 100 && !pongReceived.load(); ++i)
        Thread::msleep(10);
    assert(pongReceived.load());

    assert(server.clients().size() == 1);
    const sizetype broadcasted = server.broadcastBinary(ByteArray("FRAME_1"), 1024 * 1024);
    assert(broadcasted == 1);
    for (int i = 0; i < 100; ++i)
    {
        {
            MutexLocker lock(dataMutex);
            if (lastBinary == ByteArray("FRAME_1"))
                break;
        }
        Thread::msleep(10);
    }
    {
        MutexLocker lock(dataMutex);
        assert(lastBinary == ByteArray("FRAME_1"));
    }

    client.close();
    assert(!client.isValid());

    // Reopening the same client (preserving callbacks)
    connected.store(false);
    assert(client.open(wsUrl, 3000));
    assert(connected.load());
    assert(client.sendTextMessage("Again") == 5);
    for (int i = 0; i < 100; ++i)
    {
        {
            MutexLocker lock(dataMutex);
            if (lastText == "echo:Again")
                break;
        }
        Thread::msleep(10);
    }
    {
        MutexLocker lock(dataMutex);
        assert(lastText == "echo:Again");
    }

    client.close();
    assert(!client.isValid());

    // RFC 6455 security tests: server rejects unmasked client frames (1002) and oversized Ping frames (>125
    // B)
    {
        TcpSocket rawAttacker;
        assert(rawAttacker.connectToHost(HostAddress::LocalHost, server.serverPort(), 2000));
        const String hs = "GET / HTTP/1.1\r\n"
                          "Host: localhost\r\n"
                          "Upgrade: websocket\r\n"
                          "Connection: Upgrade\r\n"
                          "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                          "Sec-WebSocket-Version: 13\r\n\r\n";
        assert(rawAttacker.write(hs.view(), 2000) > 0);
        const ByteArray hsResp = rawAttacker.read(1024, 2000);
        assert(hsResp.toString().contains("101 Switching Protocols"));

        // Send an unmasked text frame (FIN=1, opcode=1, MASK=0, len=2, "hi") -> server must reply with Close (0x88)
        // and disconnect
        const ByteArray unmaskedFrame{0x81, 0x02, 'h', 'i'};
        assert(rawAttacker.write(unmaskedFrame, 2000) > 0);
        const ByteArray reply = rawAttacker.read(64, 2000);
        assert(!reply.isEmpty() && reply[0] == 0x88);
        rawAttacker.disconnectFromHost();
    }

    server.close();
    assert(!server.isListening());

    // End-to-end verification of WebSocketMjpegExample (if built)
#ifdef _WIN32
    const String mjpegBin = "examples/websocket_mjpeg/WebSocketMjpegExample.exe";
#else
    const String mjpegBin = "examples/websocket_mjpeg/WebSocketMjpegExample";
#endif
    if (FileInfo(mjpegBin).exists())
    {
        Process proc;
        proc.start(mjpegBin, {"--http-port", "18088", "--ws-port", "19088", "--fps", "25"});
        assert(proc.waitForStarted(3000));

        // Wait until HttpServer starts responding
        const Url pageUrl(
            "http://" + HostAddress(HostAddress::LocalHost).toString() + ":" + String::number(18088) + "/"
        );
        ClientResponse htmlResp;
        for (int i = 0; i < 40; ++i)
        {
            htmlResp = Get(pageUrl, Timeout{500}, Proxy{});
            if (htmlResp.statusCode == 200)
                break;
            Thread::msleep(25);
        }
        assert(htmlResp.statusCode == 200);
        assert(htmlResp.text.contains("<canvas"));

        // Receive 3 binary JPEG frames over WebSocket
        WebSocket mjpegClient;
        AtomicInt jpegFrames{0};
        mjpegClient.onBinaryMessageReceived = [&](const ByteArray& frame)
        {
            if (frame.size() > 4 && frame[0] == 0xFF && frame[1] == 0xD8 && frame[frame.size() - 2] == 0xFF &&
                frame[frame.size() - 1] == 0xD9)
            {
                jpegFrames.fetch_add(1);
            }
        };
        assert(mjpegClient.open(Url("ws://127.0.0.1:19088/mjpeg"), 3000));
        for (int i = 0; i < 100 && jpegFrames.load() < 3; ++i)
            Thread::msleep(15);
        assert(jpegFrames.load() >= 3);

        mjpegClient.close();
        proc.terminate();
        proc.waitForFinished(3000);
    }

    // 4. Test m_maxClients limit in WebSocketServer (regression after use-after-move fix)
    {
        WebSocketServer limitedServer;
        limitedServer.setMaxClients(1);
        assert(limitedServer.listen(HostAddress::LocalHost, 0));
        const uint16 limitedPort = limitedServer.serverPort();
        const Url url("ws://127.0.0.1:" + String::number(limitedPort) + "/limit");

        WebSocket client1;
        assert(client1.open(url, 2000));
        Thread::msleep(30);
        assert(limitedServer.activeClientCount() == 1);

        WebSocket client2;
        const bool secondConnected = client2.open(url, 500);
        if (secondConnected)
        {
            Thread::msleep(50);
            assert(limitedServer.activeClientCount() <= 1);
            client2.close();
        }

        client1.close();
        limitedServer.close();
    }

    // 5. Wildcard matcher MQTT 3.1.1 (MqttTopicMatcher: '+', '#', exact, '$SYS')
    {
        assert(MqttTopicMatcher::matches("sensors/+/temperature", "sensors/room1/temperature"));
        assert(!MqttTopicMatcher::matches("sensors/+/temperature", "sensors/room1/humidity"));
        assert(!MqttTopicMatcher::matches("sensors/+/temperature", "sensors/room1/floor2/temperature"));
        assert(MqttTopicMatcher::matches("sensors/#", "sensors/room1/floor2/temperature"));
        assert(MqttTopicMatcher::matches("sensors/#", "sensors"));
        assert(!MqttTopicMatcher::matches("#", "$SYS/broker/clients"));
        assert(MqttTopicMatcher::matches("$SYS/#", "$SYS/broker/clients"));
    }

    // 6. Full MQTT 3.1.1 client (CONNECT/CONNACK, Will, SUBSCRIBE with wildcards, PUBLISH QoS 0/1 + PUBACK, KeepAlive PINGREQ, AutoReconnect)
    {
        namespace MqttDetail = Kite::MqttDetail;
        TcpServer broker;
        assert(broker.listen(HostAddress::LocalHost, 0));
        const uint16 brokerPort = broker.serverPort();

        AtomicBool stopBroker{false};
        AtomicInt connectCount{0};
        AtomicInt pingCount{0};
        AtomicBool dropFirstConnection{true};
        String lastConnectClientId;
        String lastConnectUser;
        String lastWillTopic;
        ByteArray lastWillPayload;
        Mutex brokerMutex;

        auto readMqttPacket = [](TcpSocket& sock, int timeoutMs, uint8& hdr, ByteArray& body) -> bool {
            ByteArray buf;
            ElapsedTimer t;
            t.start();
            auto fill = [&](sizetype n) -> bool {
                while (buf.size() < n)
                {
                    const int rem = timeoutMs - static_cast<int>(t.elapsed());
                    if (rem <= 0 || !sock.waitForReadyRead(rem))
                        return false;
                    ByteArray chunk = sock.read(4096, 0);
                    if (chunk.isEmpty())
                        return false;
                    buf.append(chunk);
                }
                return true;
            };
            if (!fill(2))
                return false;
            uint32 remLen = 0;
            uint32 mult = 1;
            sizetype lenBytes = 0;
            for (sizetype i = 0; i < 4; ++i)
            {
                if (!fill(1 + i + 1))
                    return false;
                const uint8 b = static_cast<uint8>(buf[1 + i]);
                remLen += static_cast<uint32>(b & 0x7Fu) * mult;
                ++lenBytes;
                if ((b & 0x80u) == 0)
                    break;
                mult *= 128u;
            }
            if (!fill(1 + lenBytes + remLen))
                return false;
            hdr = static_cast<uint8>(buf[0]);
            body = buf.mid(1 + lenBytes, remLen);
            return true;
        };

        auto brokerThread = Thread::create([&](Thread&) {
            while (!stopBroker.load())
            {
                if (!broker.waitForNewConnection(50))
                    continue;
                auto clientSock = broker.nextPendingConnection();
                if (!clientSock)
                    continue;

                uint8 hdr = 0;
                ByteArray body;
                if (!readMqttPacket(*clientSock, 1000, hdr, body) || (hdr >> 4) != 1u)
                    continue;

                sizetype pos = 0;
                String proto;
                MqttDetail::readUtf8(body.view(), pos, proto);
                pos += 1;
                const uint8 flags = static_cast<uint8>(body[pos++]);
                pos += 2;

                String cid;
                MqttDetail::readUtf8(body.view(), pos, cid);
                String wTopic;
                ByteArray wPayload;
                if (flags & 0x04u)
                {
                    MqttDetail::readUtf8(body.view(), pos, wTopic);
                    MqttDetail::readBinary(body.view(), pos, wPayload);
                }
                String user;
                if (flags & 0x80u)
                    MqttDetail::readUtf8(body.view(), pos, user);

                {
                    MutexLocker lock(brokerMutex);
                    lastConnectClientId = cid;
                    lastConnectUser = user;
                    lastWillTopic = wTopic;
                    lastWillPayload = wPayload;
                }
                const int connNum = ++connectCount;

                const uint8 connack[4] = {0x20u, 0x02u, 0x00u, 0x00u};
                clientSock->write(connack, 4, 1000);

                while (!stopBroker.load() && clientSock->isOpen())
                {
                    if (!readMqttPacket(*clientSock, 100, hdr, body))
                        continue;
                    const uint8 type = static_cast<uint8>(hdr >> 4);
                    if (type == 8u)
                    {
                        sizetype p = 0;
                        uint16 pktId = 0;
                        MqttDetail::readUint16(body.view(), p, pktId);
                        const uint8 suback[5] = {
                            0x90u, 0x03u,
                            static_cast<uint8>((pktId >> 8) & 0xFFu),
                            static_cast<uint8>(pktId & 0xFFu),
                            0x01u
                        };
                        clientSock->write(suback, 5, 1000);

                        if (connNum >= 2)
                        {
                            ByteArray rawPubBody;
                            MqttDetail::appendUtf8(rawPubBody, "plant/line1/status");
                            rawPubBody.append("ONLINE");
                            ByteArray pubPkt;
                            pubPkt.append(static_cast<char>(0x30u));
                            MqttDetail::appendRemainingLength(pubPkt, static_cast<uint32>(rawPubBody.size()));
                            pubPkt.append(rawPubBody);
                            clientSock->write(pubPkt.view(), 1000);
                        }
                    }
                    else if (type == 3u)
                    {
                        const uint8 qos = static_cast<uint8>((hdr >> 1) & 0x03u);
                        sizetype p = 0;
                        String topic;
                        MqttDetail::readUtf8(body.view(), p, topic);
                        uint16 pktId = 0;
                        if (qos > 0)
                        {
                            MqttDetail::readUint16(body.view(), p, pktId);
                            const uint8 puback[4] = {
                                0x40u, 0x02u,
                                static_cast<uint8>((pktId >> 8) & 0xFFu),
                                static_cast<uint8>(pktId & 0xFFu)
                            };
                            clientSock->write(puback, 4, 1000);
                        }

                        const ByteArray payload = body.mid(p);
                        ByteArray echoBody;
                        MqttDetail::appendUtf8(echoBody, topic);
                        echoBody.append(payload);
                        ByteArray echoPkt;
                        echoPkt.append(static_cast<char>(0x30u));
                        MqttDetail::appendRemainingLength(echoPkt, static_cast<uint32>(echoBody.size()));
                        echoPkt.append(echoBody);
                        clientSock->write(echoPkt.view(), 1000);

                        if (payload == ByteArray("DROP_NOW") && dropFirstConnection.exchange(false))
                        {
                            clientSock->abort();
                            break;
                        }
                    }
                    else if (type == 12u)
                    {
                        ++pingCount;
                        const uint8 pingresp[2] = {0xD0u, 0x00u};
                        clientSock->write(pingresp, 2, 1000);
                    }
                    else if (type == 14u)
                    {
                        clientSock->abort();
                        break;
                    }
                }
            }
        });
        brokerThread->start();

        MqttConnectOptions opts;
        opts.clientId = "plc-gateway-01";
        opts.username = "operator";
        opts.password = "secret";
        opts.keepAliveSeconds = 1;
        opts.autoReconnect = true;
        opts.reconnectDelayMs = 50;
        opts.will = MqttWill{"plant/line1/lwt", ByteArray("OFFLINE"), MqttQoS::AtLeastOnce, true};

        MqttClient mqtt;
        assert(mqtt.connectToHost("127.0.0.1", brokerPort, opts));
        assert(mqtt.isConnected());

        {
            MutexLocker lock(brokerMutex);
            assert(lastConnectClientId == "plc-gateway-01");
            assert(lastConnectUser == "operator");
            assert(lastWillTopic == "plant/line1/lwt");
            assert(lastWillPayload == ByteArray("OFFLINE"));
        }

        AtomicInt wildcardHits{0};
        const bool subOk = mqtt.subscribe("plant/+/status", MqttQoS::AtLeastOnce, [&](const MqttMessage& msg) {
            if (msg.topic == "plant/line1/status")
                ++wildcardHits;
        });
        assert(subOk);

        assert(mqtt.publish("plant/line1/status", "READY", MqttQoS::AtLeastOnce, true));
        const auto firstMsg = mqtt.messages().receive(Timeout{1000});
        assert(firstMsg.has_value());
        assert(firstMsg->topic == "plant/line1/status");
        assert(firstMsg->payloadText() == "READY");
        assert(wildcardHits.load() >= 1);

        Thread::msleep(650);
        assert(pingCount.load() >= 1);

        assert(mqtt.publish("plant/line1/cmd", "DROP_NOW", MqttQoS::AtMostOnce));
        const auto echoedDropMsg = mqtt.messages().receive(Timeout{1000});
        assert(echoedDropMsg.has_value());
        assert(echoedDropMsg->payloadText() == "DROP_NOW");

        const auto afterReconnectMsg = mqtt.messages().receive(Timeout{2000});
        assert(afterReconnectMsg.has_value());
        assert(afterReconnectMsg->payloadText() == "ONLINE");
        assert(connectCount.load() >= 2);

        mqtt.disconnect();
        assert(!mqtt.isConnected());

        // Connection verification via URL (connectToHost / connectToUrl with user:pass@host:port)
        MqttConnectOptions urlOpts;
        urlOpts.clientId = "url-client-02";
        urlOpts.autoReconnect = false;
        assert(mqtt.connect("mqtt://urluser:urlpass@127.0.0.1:" + String::number(brokerPort), urlOpts));
        assert(mqtt.isConnected());
        {
            MutexLocker lock(brokerMutex);
            assert(lastConnectClientId == "url-client-02");
            assert(lastConnectUser == "urluser");
        }
        mqtt.disconnect();
        assert(!mqtt.isConnected());

        stopBroker.store(true);
        brokerThread->wait();
    }

    // 4. RFC 6455 message fragmentation, large frames (256 KB), heavy traffic, and concurrent close()
    {
        WebSocketServer fragServer("FragAndStressServer");
        AtomicInt fragMessagesReceived{0};
        fragServer.onNewConnection = [&](auto srvClient)
        {
            srvClient->onTextMessageReceived = [srvClient, &fragMessagesReceived](const String& msg)
            {
                fragMessagesReceived.fetch_add(1);
                srvClient->sendTextMessage(msg);
            };
            srvClient->onBinaryMessageReceived = [srvClient](const ByteArray& bin)
            {
                srvClient->sendBinaryMessage(bin);
            };
        };
        assert(fragServer.listen(HostAddress::LocalHost, 0));
        const uint16_t fPort = fragServer.serverPort();

        {
            TcpSocket rawWs;
            assert(rawWs.connectToHost(HostAddress::LocalHost, fPort, 2000));
            const String wsKey = Kite::WebSocketDetail::generateClientKey();
            const String hs = "GET /frag HTTP/1.1\r\n"
                              "Host: 127.0.0.1\r\n"
                              "Upgrade: websocket\r\n"
                              "Connection: Upgrade\r\n"
                              "Sec-WebSocket-Key: " +
                              wsKey +
                              "\r\n"
                              "Sec-WebSocket-Version: 13\r\n\r\n";
            assert(rawWs.write(hs.view(), 2000) > 0);
            ByteArray hsResp;
            while (hsResp.indexOf("\r\n\r\n") == ByteArray::npos)
            {
                ByteArray chunk = rawWs.read(4096, 1000);
                assert(!chunk.isEmpty());
                hsResp.append(chunk);
            }
            assert(hsResp.contains("101 Switching Protocols"));

            auto makeMaskedRawFrame = [](uint8_t firstByte, StringView payload) -> ByteArray
            {
                ByteArray out;
                out.append(firstByte);
                out.append(static_cast<uint8_t>(0x80u | static_cast<uint8_t>(payload.size())));
                const uint8_t mask[4] = {0x12u, 0x34u, 0x56u, 0x78u};
                out.append(mask, 4);
                for (sizetype i = 0; i < payload.size(); ++i)
                    out.append(static_cast<uint8_t>(static_cast<uint8_t>(payload[i]) ^ mask[i & 3u]));
                return out;
            };

            ByteArray combinedFragments;
            combinedFragments.append(makeMaskedRawFrame(0x01u, "Part1_"));
            combinedFragments.append(makeMaskedRawFrame(0x00u, "Part2_"));
            combinedFragments.append(makeMaskedRawFrame(0x80u, "Part3_END"));
            assert(rawWs.write(combinedFragments.view(), 2000) == static_cast<int64>(combinedFragments.size()));

            ByteArray echoWire;
            while (echoWire.size() < 2 + 15)
            {
                ByteArray c = rawWs.read(4096, 1000);
                assert(!c.isEmpty());
                echoWire.append(c);
            }
            assert(echoWire.contains("Part1_Part2_Part3_END"));
            rawWs.disconnectFromHost();
        }

        {
            WebSocket stressClient;
            AtomicInt recvCount{0};
            ByteArray bigEcho;
            Mutex echoMtx;

            stressClient.onTextMessageReceived = [&](const String&) { recvCount.fetch_add(1); };
            stressClient.onBinaryMessageReceived = [&](const ByteArray& b)
            {
                MutexLocker lock(echoMtx);
                bigEcho = b;
            };

            assert(stressClient.open(Url("ws://127.0.0.1:" + String::number(fPort) + "/stress"), 2000));

            ByteArray hugeFrame(256 * 1024, '\x7E');
            assert(stressClient.sendBinaryMessage(hugeFrame) == 256 * 1024);
            for (int i = 0; i < 200; ++i)
            {
                {
                    MutexLocker lock(echoMtx);
                    if (bigEcho.size() == 256 * 1024)
                        break;
                }
                Thread::msleep(5);
            }
            {
                MutexLocker lock(echoMtx);
                assert(bigEcho.size() == 256 * 1024);
            }

            for (int i = 0; i < 200; ++i)
                assert(stressClient.sendTextMessage("msg_" + String::number(i)) > 0);

            for (int i = 0; i < 200 && recvCount.load() < 200; ++i)
                Thread::msleep(5);
            assert(recvCount.load() == 200);

            auto closer1 = Thread::create([&](Thread&) { stressClient.close(WebSocket::CloseCodeNormal, "c1"); });
            auto closer2 = Thread::create([&](Thread&) { stressClient.close(WebSocket::CloseCodeGoingAway, "c2"); });
            auto sender = Thread::create(
                [&](Thread&)
                {
                    for (int i = 0; i < 20; ++i)
                        stressClient.sendTextMessage("race_msg");
                }
            );
            closer1->start();
            closer2->start();
            sender->start();
            closer1->wait();
            closer2->wait();
            sender->wait();
            stressClient.close();
            assert(stressClient.state() == WebSocket::UnconnectedState);
        }

        fragServer.close();
    }

#ifdef KITE_ENABLE_SSL
    // 5. Kompleksowe testy WSS (WebSocket Secure) na lokalnym serwerze TLS
    {
        const String tmpDir = Dir::tempPath();
        const String trustedCert = tmpDir + "/kite_wss_trusted_cert.pem";
        const String trustedKey = tmpDir + "/kite_wss_trusted_key.pem";
        const String untrustedCert = tmpDir + "/kite_wss_untrusted_cert.pem";
        const String untrustedKey = tmpDir + "/kite_wss_untrusted_key.pem";
        const String wrongHostCert = tmpDir + "/kite_wss_wronghost_cert.pem";
        const String wrongHostKey = tmpDir + "/kite_wss_wronghost_key.pem";

        assert(generateWssTestCert(trustedCert, trustedKey, "localhost", "DNS:localhost,IP:127.0.0.1"));
        assert(generateWssTestCert(untrustedCert, untrustedKey, "localhost", "DNS:localhost,IP:127.0.0.1"));
        assert(generateWssTestCert(wrongHostCert, wrongHostKey, "other.invalid", "DNS:other.invalid"));

        // 5a. Handshake WSS + komunikacja tekstowa i binarna + PING/PONG
        WebSocketServer wssServer("KiteWssTestServer", WebSocketServer::SecureMode);
        wssServer.setCertificateFiles(trustedCert, trustedKey);
        wssServer.onNewConnection = [&](std::shared_ptr<WebSocket> srvClient)
        {
            srvClient->onTextMessageReceived = [srvClient](const String& msg)
            {
                srvClient->sendTextMessage("wss-echo:" + msg);
            };
            srvClient->onBinaryMessageReceived = [srvClient](const ByteArray& bin)
            {
                ByteArray out("WSSBIN:");
                out.append(bin);
                srvClient->sendBinaryMessage(out);
            };
        };
        assert(wssServer.listen(HostAddress::LocalHost, 0));
        const Kite::uint16 wssPort = wssServer.serverPort();

        {
            WebSocket wssClient;
            wssClient.setCaCertificates(trustedCert);
            AtomicBool wssConnected{false};
            AtomicBool wssPong{false};
            Mutex wssMtx;
            String gotText;
            ByteArray gotBin;

            wssClient.onConnected = [&]() { wssConnected.store(true); };
            wssClient.onTextMessageReceived = [&](const String& msg)
            {
                MutexLocker lock(wssMtx);
                gotText = msg;
            };
            wssClient.onBinaryMessageReceived = [&](const ByteArray& bin)
            {
                MutexLocker lock(wssMtx);
                gotBin = bin;
            };
            wssClient.onPong = [&](Kite::int64 rtt, const ByteArray& payload)
            {
                if (rtt >= 0 && payload.toString() == "wss-hb")
                    wssPong.store(true);
            };

            assert(wssClient.open(Url("wss://localhost:" + String::number(wssPort) + "/chat"), 3000));
            assert(wssConnected.load());
            assert(wssClient.state() == WebSocket::ConnectedState);

            assert(wssClient.sendTextMessage("Zażółć gęślą jaźń WSS") > 0);
            for (int i = 0; i < 150; ++i)
            {
                {
                    MutexLocker lock(wssMtx);
                    if (gotText == "wss-echo:Zażółć gęślą jaźń WSS")
                        break;
                }
                Thread::msleep(5);
            }
            {
                MutexLocker lock(wssMtx);
                assert(gotText == "wss-echo:Zażółć gęślą jaźń WSS");
            }

            ByteArray bigBin(64 * 1024, '\0');
            for (Kite::sizetype i = 0; i < bigBin.size(); ++i)
                bigBin[i] = static_cast<char>((i * 29) & 0xFF);
            assert(wssClient.sendBinaryMessage(bigBin) == static_cast<Kite::int64>(bigBin.size()));
            for (int i = 0; i < 200; ++i)
            {
                {
                    MutexLocker lock(wssMtx);
                    if (gotBin.size() == bigBin.size() + 7)
                        break;
                }
                Thread::msleep(5);
            }
            {
                MutexLocker lock(wssMtx);
                assert(gotBin.size() == bigBin.size() + 7);
                assert(gotBin.sliced(0, 7).toString() == "WSSBIN:");
                assert(gotBin.sliced(7) == bigBin);
            }

            wssClient.ping(ByteArray("wss-hb"));
            for (int i = 0; i < 150 && !wssPong.load(); ++i)
                Thread::msleep(5);
            assert(wssPong.load());

            wssClient.close();
            assert(wssClient.state() == WebSocket::UnconnectedState);
        }

        // 5b. Message fragmentation over WSS (multi-frame text and binary messages over TLS)
        {
            TcpServer rawFragWss;
            assert(rawFragWss.listen(HostAddress::LocalHost, 0));
            const Kite::uint16 fragPort = rawFragWss.serverPort();

            auto fragThread = Thread::create(
                [&](Thread&)
                {
                    if (!rawFragWss.waitForNewConnection(2000))
                        return;
                    auto raw = rawFragWss.nextPendingConnection();
                    if (!raw)
                        return;
                    const Kite::Detail::SocketHandle fd = raw->releaseSocketDescriptor();
                    Kite::SslSocket srvSsl(fd);
                    srvSsl.setLocalCertificate(trustedCert);
                    srvSsl.setPrivateKey(trustedKey);
                    if (!srvSsl.startServerEncryption(2000))
                        return;

                    ByteArray hs;
                    while (hs.indexOf("\r\n\r\n") == ByteArray::npos)
                    {
                        const ByteArray ch = srvSsl.read(4096, 1000);
                        if (ch.isEmpty())
                            return;
                        hs.append(ch);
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
                    srvSsl.write(resp.view(), 1000);

                    auto makeFragFrame = [](Kite::uint8 opcode, const void* data, std::size_t sz, bool fin)
                    {
                        ByteArray f = Kite::WebSocketDetail::encodeFrame(opcode, data, sz, false);
                        if (!fin && !f.isEmpty())
                            f[0] = static_cast<char>(static_cast<unsigned char>(f[0]) & 0x7Fu);
                        return f;
                    };

                    const String p1 = "WSS_FRAG_";
                    const String p2 = "MSG_";
                    const String p3 = "DONE";
                    srvSsl.write(makeFragFrame(0x01u, p1.data(), p1.size(), false), 1000);
                    srvSsl.write(makeFragFrame(0x00u, p2.data(), p2.size(), false), 1000);
                    srvSsl.write(makeFragFrame(0x00u, p3.data(), p3.size(), true), 1000);

                    ByteArray b1(4096, '\x1A');
                    ByteArray b2(4096, '\x2B');
                    ByteArray b3(4096, '\x3C');
                    srvSsl.write(makeFragFrame(0x02u, b1.constData(), b1.size(), false), 1000);
                    srvSsl.write(makeFragFrame(0x00u, b2.constData(), b2.size(), false), 1000);
                    srvSsl.write(makeFragFrame(0x00u, b3.constData(), b3.size(), true), 1000);

                    Thread::msleep(100);
                    srvSsl.disconnectFromHost();
                }
            );
            fragThread->start();

            WebSocket fragClient;
            fragClient.setCaCertificates(trustedCert);
            Mutex fragMtx;
            String reText;
            ByteArray reBin;
            fragClient.onTextMessageReceived = [&](const String& m)
            {
                MutexLocker lock(fragMtx);
                reText = m;
            };
            fragClient.onBinaryMessageReceived = [&](const ByteArray& b)
            {
                MutexLocker lock(fragMtx);
                reBin = b;
            };

            assert(fragClient.open(Url("wss://localhost:" + String::number(fragPort) + "/frag"), 3000));
            for (int i = 0; i < 200; ++i)
            {
                {
                    MutexLocker lock(fragMtx);
                    if (reText == "WSS_FRAG_MSG_DONE" && reBin.size() == 12288)
                        break;
                }
                Thread::msleep(5);
            }
            {
                MutexLocker lock(fragMtx);
                assert(reText == "WSS_FRAG_MSG_DONE");
                assert(reBin.size() == 12288);
                assert(reBin[0] == '\x1A');
                assert(reBin[4096] == '\x2B');
                assert(reBin[8192] == '\x3C');
            }
            fragClient.close();
            fragThread->wait();
            rawFragWss.close();
        }

        // 5c. Concurrent close() and message reception over WSS
        {
            AtomicBool stopFlood{false};
            Thread::Ptr floodThread;
            wssServer.onNewConnection = [&](std::shared_ptr<WebSocket> srvClient)
            {
                floodThread = Thread::create(
                    [srvClient, &stopFlood](Thread&)
                    {
                        for (int i = 0; i < 200 && !stopFlood.load(); ++i)
                        {
                            if (srvClient->state() != WebSocket::ConnectedState)
                                break;
                            srvClient->sendTextMessage("flood_" + String::number(i));
                            srvClient->sendBinaryMessage(ByteArray(512, static_cast<char>(i & 0xFF)));
                            Thread::msleep(1);
                        }
                    }
                );
                floodThread->start();
            };

            WebSocket raceWssClient;
            raceWssClient.setCaCertificates(trustedCert);
            AtomicInt rxTextCnt{0};
            AtomicInt rxBinCnt{0};
            raceWssClient.onTextMessageReceived = [&](const String&) { rxTextCnt.fetch_add(1); };
            raceWssClient.onBinaryMessageReceived = [&](const ByteArray&) { rxBinCnt.fetch_add(1); };

            assert(raceWssClient.open(Url("wss://localhost:" + String::number(wssPort) + "/flood"), 3000));
            for (int i = 0; i < 100 && (rxTextCnt.load() < 5 || rxBinCnt.load() < 5); ++i)
                Thread::msleep(5);

            auto closerA = Thread::create([&](Thread&) { raceWssClient.close(WebSocket::CloseCodeNormal, "cA"); });
            auto closerB = Thread::create([&](Thread&) { raceWssClient.close(WebSocket::CloseCodeGoingAway, "cB"); });
            closerA->start();
            closerB->start();
            closerA->wait();
            closerB->wait();

            stopFlood.store(true);
            if (floodThread)
                floodThread->wait();
            assert(raceWssClient.state() == WebSocket::UnconnectedState);
        }

        wssServer.close();

        // 5d. WSS certificate errors (untrusted certificate and mismatched hostname)
        {
            WebSocketServer untrustedWss("UntrustedWss", WebSocketServer::SecureMode);
            untrustedWss.setCertificateFiles(untrustedCert, untrustedKey);
            assert(untrustedWss.listen(HostAddress::LocalHost, 0));

            WebSocket badClient;
            badClient.setCaCertificates(trustedCert);
            badClient.setVerifySsl(true);
            assert(!badClient.open(Url("wss://localhost:" + String::number(untrustedWss.serverPort()) + "/"), 2000));
            assert(badClient.state() == WebSocket::UnconnectedState);
            assert(!badClient.errorString().isEmpty());

            badClient.setVerifySsl(false);
            assert(badClient.open(Url("wss://localhost:" + String::number(untrustedWss.serverPort()) + "/"), 2000));
            badClient.close();
            untrustedWss.close();

            WebSocketServer wrongHostWss("WrongHostWss", WebSocketServer::SecureMode);
            wrongHostWss.setCertificateFiles(wrongHostCert, wrongHostKey);
            assert(wrongHostWss.listen(HostAddress::LocalHost, 0));

            WebSocket wrongHostClient;
            wrongHostClient.setCaCertificates(wrongHostCert);
            wrongHostClient.setVerifySsl(true);
            assert(!wrongHostClient.open(Url("wss://localhost:" + String::number(wrongHostWss.serverPort()) + "/"), 2000));
            assert(wrongHostClient.state() == WebSocket::UnconnectedState);
            wrongHostWss.close();
        }

        // 5e. Canceling WSS connection during TLS handshake
        {
            TcpServer stallWssSrv;
            assert(stallWssSrv.listen(HostAddress::LocalHost, 0));
            const Kite::uint16 stallWssPort = stallWssSrv.serverPort();
            AtomicBool tcpAccepted{false};
            AtomicBool stopStallWss{false};

            auto stallWssThread = Thread::create(
                [&](Thread&)
                {
                    if (!stallWssSrv.waitForNewConnection(2000))
                        return;
                    auto raw = stallWssSrv.nextPendingConnection();
                    if (!raw)
                        return;
                    tcpAccepted.store(true);
                    for (int i = 0; i < 200 && !stopStallWss.load(); ++i)
                        Thread::msleep(10);
                    raw->disconnectFromHost();
                }
            );
            stallWssThread->start();

            WebSocket cancelWssClient;
            cancelWssClient.setCaCertificates(trustedCert);
            auto cancelFlag = std::make_shared<AtomicBool>(false);
            AtomicBool openResult{true};
            ElapsedTimer wssCancelTimer;
            wssCancelTimer.start();

            auto openThread = Thread::create(
                [&](Thread&)
                {
                    openResult.store(
                        cancelWssClient.open(
                            Url("wss://127.0.0.1:" + String::number(stallWssPort) + "/cancel"), 5000, cancelFlag
                        )
                    );
                }
            );
            openThread->start();

            for (int i = 0; i < 200 && !tcpAccepted.load(); ++i)
                Thread::msleep(5);
            assert(tcpAccepted.load());
            Thread::msleep(15);
            cancelFlag->store(true);

            openThread->wait();
            const Kite::int64 cancelMs = wssCancelTimer.elapsed();
            stopStallWss.store(true);
            stallWssThread->wait();
            stallWssSrv.close();

            assert(!openResult.load());
            assert(cancelWssClient.state() == WebSocket::UnconnectedState);
            assert(cancelMs < 1500);
        }
        File::remove(trustedCert);
        File::remove(trustedKey);
        File::remove(untrustedCert);
        File::remove(untrustedKey);
        File::remove(wrongHostCert);
        File::remove(wrongHostKey);
    }
#endif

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
