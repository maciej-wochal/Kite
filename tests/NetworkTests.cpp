#include <Kite/Debug.h>
#include <Kite/Network.h>
#include <Kite/Thread.h>

using Kite::ByteArray;
using Kite::CancelToken;
using Kite::HostAddress;
using Kite::NetworkDatagram;
using Kite::String;
using Kite::TcpServer;
using Kite::TcpSocket;
using Kite::UdpSocket;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

namespace
{
    int testHostAddressAllPaths()
    {
        HostAddress emptyAddr;
        CHECK(emptyAddr.isNull());
        CHECK(emptyAddr.protocol() == HostAddress::UnknownNetworkLayerProtocol);
        CHECK(!emptyAddr.isLoopback());
        CHECK(!emptyAddr.isMulticast());
        CHECK(!emptyAddr.isLinkLocal());
        CHECK(!emptyAddr.isGlobal());
        CHECK(emptyAddr.toString().isEmpty());

        HostAddress nullSpec(HostAddress::Null);
        CHECK(nullSpec.isNull());
        CHECK(nullSpec == emptyAddr);
        CHECK(!(nullSpec != emptyAddr));

        HostAddress bcast(HostAddress::Broadcast);
        CHECK(bcast.protocol() == HostAddress::IPv4Protocol);
        CHECK(bcast.toIPv4Address() == 0xFFFFFFFFu);
        CHECK(bcast.toString() == "255.255.255.255");
        CHECK(!bcast.isGlobal());

        HostAddress lo(HostAddress::LocalHost);
        CHECK(lo.protocol() == HostAddress::IPv4Protocol);
        CHECK(lo.isLoopback());
        CHECK(lo.toIPv4Address() == 0x7F000001u);
        CHECK(lo.toString() == "127.0.0.1");
        CHECK(!lo.isGlobal());

        HostAddress lo6(HostAddress::LocalHostIPv6);
        CHECK(lo6.protocol() == HostAddress::IPv6Protocol);
        CHECK(lo6.isLoopback());
        CHECK(lo6.toString() == "::1");
        CHECK(!lo6.isGlobal());
        CHECK(lo != lo6);

        HostAddress any4(HostAddress::AnyIPv4);
        CHECK(any4.protocol() == HostAddress::IPv4Protocol);
        CHECK(any4.toString() == "0.0.0.0");
        CHECK(!any4.isGlobal());

        HostAddress any6(HostAddress::AnyIPv6);
        CHECK(any6.protocol() == HostAddress::IPv6Protocol);
        CHECK(any6.toString() == "::");
        CHECK(!any6.isGlobal());
        CHECK(!any6.isLoopback());

        HostAddress anyDual(HostAddress::Any);
        CHECK(anyDual.protocol() == HostAddress::AnyIPProtocol);
        CHECK(!anyDual.isNull());
        CHECK(!anyDual.isGlobal());
        CHECK(anyDual.toString() == "0.0.0.0");
        CHECK(anyDual != any4);

        HostAddress fromUint(0x0A010203u);
        CHECK(fromUint.protocol() == HostAddress::IPv4Protocol);
        CHECK(fromUint.toString() == "10.1.2.3");
        CHECK(fromUint.isGlobal());

        const char* nullPtr = nullptr;
        HostAddress fromNullPtr(nullPtr);
        CHECK(fromNullPtr.isNull());

        HostAddress parsed4("  192.168.1.42  ");
        CHECK(!parsed4.isNull());
        CHECK(!parsed4.isLoopback());
        CHECK(parsed4.toString() == "192.168.1.42");
        CHECK(parsed4 != fromUint);

        HostAddress invalidAddr;
        CHECK(!invalidAddr.setAddress("not_an_ip_address"));
        CHECK(invalidAddr.isNull());

        const HostAddress mcast4("239.255.255.250");
        CHECK(mcast4.isMulticast() && !mcast4.isLinkLocal() && !mcast4.isGlobal());

        const HostAddress ll4("169.254.10.20");
        CHECK(ll4.isLinkLocal() && !ll4.isMulticast() && !ll4.isGlobal());

        const HostAddress pub4("8.8.8.8");
        CHECK(pub4.isGlobal() && !pub4.isMulticast() && !pub4.isLinkLocal());

        const HostAddress mcast6("ff02::1");
        CHECK(mcast6.isMulticast() && !mcast6.isGlobal());

        const HostAddress ll6("fe80::1");
        CHECK(ll6.isLinkLocal() && !ll6.isGlobal());

        const HostAddress pub6("2001:4860:4860::8888");
        CHECK(pub6.isGlobal() && !pub6.isMulticast() && !pub6.isLinkLocal());
        HostAddress pub6Copy("2001:4860:4860::8888");
        CHECK(pub6 == pub6Copy);

        return 0;
    }
} // namespace
namespace
{
    int testTcpSocketAndServer()
    {
        // Pre-connection state
        TcpSocket idleSock;
        CHECK(!idleSock.isValid());
        CHECK(!idleSock.isOpen());
        CHECK(idleSock.state() == TcpSocket::UnconnectedState);
        CHECK(idleSock.localAddress().isNull());
        CHECK(idleSock.localPort() == 0);
        CHECK(idleSock.peerAddress().isNull());
        CHECK(idleSock.peerPort() == 0);
        CHECK(idleSock.errorString().isEmpty());
        CHECK(idleSock.write("abc") == -1);
        CHECK(idleSock.error() == TcpSocket::OperationError);
        CHECK(!idleSock.errorString().isEmpty());
        CHECK(!idleSock.waitForReadyRead(10));
        CHECK(idleSock.error() == TcpSocket::OperationError);

        // connectToHost errors: empty host, port 0, HostNotFoundError, ConnectionRefused/Timeout
        CHECK(!idleSock.connectToHost("", 80, 100));
        CHECK(idleSock.error() == TcpSocket::HostNotFoundError);
        CHECK(!idleSock.connectToHost("127.0.0.1", 0, 100));
        CHECK(idleSock.error() == TcpSocket::HostNotFoundError);
        CHECK(!idleSock.connectToHost("nonexistent.invalid.cute.local", 80, 200));
        CHECK(idleSock.error() == TcpSocket::HostNotFoundError);

        TcpServer idleSrv;
        CHECK(!idleSrv.isListening());
        CHECK(idleSrv.serverPort() == 0);
        CHECK(idleSrv.serverAddress().isNull());
        CHECK(idleSrv.errorString().isEmpty());
        CHECK(!idleSrv.waitForNewConnection(10));
        CHECK(idleSrv.serverError() == TcpSocket::OperationError);
        CHECK(!idleSrv.errorString().isEmpty());
        CHECK(idleSrv.nextPendingConnection() == nullptr);

        idleSrv.setMaxPendingConnections(0);
        CHECK(idleSrv.maxPendingConnections() == 1);
        idleSrv.setMaxPendingConnections(8);
        CHECK(idleSrv.maxPendingConnections() == 8);
        CHECK(!idleSrv.hasPendingConnections());

        CHECK(idleSrv.listen(HostAddress::LocalHost, 0, 4));
        CHECK(idleSrv.isListening());
        CHECK(idleSrv.serverAddress() == HostAddress(HostAddress::LocalHost));
        const Kite::uint16 port = idleSrv.serverPort();
        CHECK(port > 0);

        bool timedOut = false;
        CHECK(!idleSrv.waitForNewConnection(15, &timedOut));
        CHECK(timedOut);
        CHECK(idleSrv.serverError() == TcpSocket::SocketTimeoutError);

        // Connection via "localhost" and all write/readLine/canReadLine variants
        TcpSocket client;
        CHECK(client.connectToHost("localhost", port, 1000));
        CHECK(client.isValid());
        CHECK(client.isOpen());
        CHECK(client.state() == TcpSocket::ConnectedState);
        CHECK(client.localPort() > 0);
        CHECK(!client.localAddress().isNull());
        CHECK(client.peerPort() == port);
        CHECK(!client.peerAddress().isNull());

        timedOut = true;
        CHECK(idleSrv.waitForNewConnection(1000, &timedOut));
        CHECK(!timedOut);
        CHECK(idleSrv.hasPendingConnections());
        auto peer = idleSrv.nextPendingConnection();
        CHECK(peer != nullptr);
        CHECK(!idleSrv.hasPendingConnections());
        CHECK(peer->peerAddress() == HostAddress(HostAddress::LocalHost));
        CHECK(peer->peerPort() == client.localPort());

        CHECK(!client.waitForReadyRead(20));
        CHECK(client.error() == TcpSocket::SocketTimeoutError);

        CHECK(client.write(nullptr, 0) == 0);
        CHECK(client.write("GET / HTTP/1.1\r\n") == 16);
        CHECK(peer->waitForReadyRead(500));
        CHECK(peer->canReadLine());
        CHECK(peer->readLine(256, 500).toString() == "GET / HTTP/1.1\r\n");
        CHECK(!peer->canReadLine());

        const ByteArray baPart("BA_");
        const String strPart("STR_");
        CHECK(client.write(baPart) == 3);
        CHECK(client.write(Kite::StringView("SV_")) == 3);
        CHECK(client.write(strPart) == 4);
        CHECK(client.writeLine("END") == 4);
        CHECK(client.writeLine() == 1);

        CHECK(peer->waitForReadyRead(500));
        CHECK(peer->readLine(256, 500).toString() == "BA_SV_STR_END\n");
        CHECK(peer->readLine(256, 500).toString() == "\n");

        CHECK(peer->read(0).isEmpty());
        CHECK(client.write("0123456789") == 10);
        CHECK(peer->waitForReadyRead(500));
        CHECK(peer->bytesAvailable() == 10);
        CHECK(peer->readLine(4, 500).toString() == "0123");
        CHECK(peer->readAll().toString() == "456789");
        CHECK(peer->bytesAvailable() == 0);
        CHECK(peer->readLine(64, 15).isEmpty());
        CHECK(peer->error() == TcpSocket::SocketTimeoutError);

        // readBufferSize / setReadBufferSize and receive buffer capping
        peer->setReadBufferSize(6);
        CHECK(peer->readBufferSize() == 6);
        CHECK(client.write("1234567890") == 10);
        CHECK(peer->waitForReadyRead(500));
        CHECK(peer->bytesAvailable() == 6);
        CHECK(peer->readAll().toString() == "123456");
        peer->setReadBufferSize(0);
        CHECK(peer->waitForReadyRead(500));
        CHECK(peer->readAll().toString() == "7890");

        // read(maxSize, timeoutMs > 0) and readAll(initialTimeoutMs > 0)
        CHECK(client.write("ABCD") == 4);
        CHECK(peer->read(2, 500).toString() == "AB");
        CHECK(peer->readAll(500).toString() == "CD");
        CHECK(peer->read(5, 10).isEmpty());
        CHECK(peer->readAll(10).isEmpty());

        // Write with canceled CancelToken
        Kite::CancelToken writeCancel;
        peer->setCancelToken(writeCancel);
        writeCancel.cancel();
        CHECK(peer->write("NOPE", 4) == -1);
        CHECK(peer->error() == TcpSocket::OperationError);
        peer->setCancelToken(Kite::CancelToken::none());

        // Move semantics + releaseSocketDescriptor
        TcpSocket movedClient(std::move(client));
        CHECK(movedClient.isOpen());
        CHECK(!client.isOpen());

        TcpSocket assignedClient;
        assignedClient = std::move(movedClient);
        CHECK(assignedClient.isOpen());

        TcpServer movedSrv(std::move(idleSrv));
        CHECK(movedSrv.isListening());
        TcpServer assignedSrv;
        assignedSrv = std::move(movedSrv);
        CHECK(assignedSrv.isListening());

        const auto fd = assignedClient.releaseSocketDescriptor();
        CHECK(!assignedClient.isValid());
        TcpSocket adopted(fd);
        CHECK(adopted.isOpen());
        adopted.close();

        CHECK(!peer->waitForReadyRead(200));
        CHECK(peer->state() == TcpSocket::UnconnectedState);
        peer->disconnectFromHost();

        // Remote close during waitForReadyRead -> RemoteHostClosedError
        TcpSocket client2;
        CHECK(client2.connectToHost(HostAddress::LocalHost, port, 1000));
        CHECK(assignedSrv.waitForNewConnection(1000));
        auto peer2 = assignedSrv.nextPendingConnection();
        CHECK(peer2 != nullptr);
        auto closer = Kite::Thread::create([&client2]()
        {
            Kite::Thread::msleep(30);
            client2.disconnectFromHost();
        });
        closer->start();
        CHECK(!peer2->waitForReadyRead(500));
        closer->wait();
        CHECK(peer2->error() == TcpSocket::RemoteHostClosedError);
        assignedSrv.close();

        TcpSocket refused;
        CHECK(!refused.connectToHost(HostAddress::LocalHost, port, 100));
        return 0;
    }

    int testUdpSocketAllPaths()
    {
        UdpSocket unbound;
        CHECK(!unbound.isValid());
        CHECK(unbound.localPort() == 0);
        CHECK(!unbound.hasPendingDatagrams());
        CHECK(!unbound.waitForReadyRead(10));
        CHECK(unbound.error() == TcpSocket::OperationError);
        CHECK(!unbound.errorString().isEmpty());
        CHECK(unbound.readDatagram().isEmpty());
        CHECK(unbound.writeDatagram(nullptr, 4, HostAddress::LocalHost, 12345) == -1);

        UdpSocket rx;
        CHECK(rx.bind(HostAddress::LocalHost, 0));
        CHECK(rx.isValid());
        const Kite::uint16 rxPort = rx.localPort();
        CHECK(rxPort > 0);
        CHECK(!rx.waitForReadyRead(15));
        CHECK(rx.error() == TcpSocket::SocketTimeoutError);

        // Lazy socket creation in writeDatagram
        UdpSocket tx;
        const ByteArray payload("UDP_PING_123");
        CHECK(tx.writeDatagram(payload, HostAddress::LocalHost, rxPort) == static_cast<Kite::int64>(payload.size()));
        CHECK(tx.isValid());

        CHECK(rx.waitForReadyRead(500));
        CHECK(rx.hasPendingDatagrams());
        HostAddress sender;
        Kite::uint16 senderPort = 0;
        const ByteArray received = rx.readDatagram(sender, senderPort);
        CHECK(received == payload);
        CHECK(sender == HostAddress(HostAddress::LocalHost));
        CHECK(senderPort == tx.localPort());
        CHECK(!rx.hasPendingDatagrams());
        CHECK(rx.readDatagram(nullptr, nullptr, 0).isEmpty());
        CHECK(rx.readDatagram().isEmpty());

        // Move semantics for UdpSocket
        UdpSocket movedRx(std::move(rx));
        CHECK(movedRx.isValid());
        CHECK(!rx.isValid());
        UdpSocket assignedRx;
        assignedRx = std::move(movedRx);
        CHECK(assignedRx.isValid());
        assignedRx.close();

        // IPv6 UDP loopback (if available)
        UdpSocket rx6;
        if (rx6.bind(HostAddress::LocalHostIPv6, 0))
        {
            const Kite::uint16 port6 = rx6.localPort();
            UdpSocket tx6;
            const ByteArray msg6("UDP6_OK");
            CHECK(tx6.writeDatagram(msg6.view(), HostAddress::LocalHostIPv6, port6) == static_cast<Kite::int64>(msg6.size()));
            if (rx6.waitForReadyRead(300))
            {
                HostAddress s6;
                Kite::uint16 sp6 = 0;
                CHECK(rx6.readDatagram(&s6, &sp6) == msg6);
                CHECK(s6.isLoopback());
            }
        }

        return 0;
    }

    int testCancelTokenAndIpv6Tcp()
    {
        CancelToken tok;

        TcpServer srv;
        srv.setCancelToken(tok);
        CHECK(!srv.isCanceled());
        CHECK(srv.cancelToken().isValid());

        TcpSocket sock;
        sock.setCancelToken(tok);
        CHECK(!sock.isCanceled());
        CHECK(sock.cancelToken().isValid());

        UdpSocket udp;
        udp.setCancelToken(tok);
        CHECK(!udp.isCanceled());
        CHECK(udp.cancelToken().isValid());

        tok.cancel();
        CHECK(srv.isCanceled());
        CHECK(sock.isCanceled());
        CHECK(udp.isCanceled());
        CHECK(!srv.waitForNewConnection(50));
        CHECK(!sock.connectToHost(HostAddress::LocalHost, 80, 50));
        CHECK(!udp.waitForReadyRead(50));

        // Dual-stack Any + IPv6 AnyIPv6 UDP/TCP
        TcpServer srvAny;
        if (srvAny.listen(HostAddress::Any, 0))
        {
            CHECK(srvAny.isListening());
            srvAny.close();
        }
        UdpSocket udpAny6;
        if (udpAny6.bind(HostAddress::AnyIPv6, 0))
        {
            CHECK(udpAny6.isValid());
            udpAny6.close();
        }

        // IPv6 TcpServer + TcpSocket (if available in environment)
        TcpServer srv6;
        if (srv6.listen(HostAddress::LocalHostIPv6, 0))
        {
            const Kite::uint16 p6 = srv6.serverPort();
            CHECK(srv6.serverAddress() == HostAddress(HostAddress::LocalHostIPv6));
            TcpSocket c6;
            if (c6.connectToHost(HostAddress::LocalHostIPv6, p6, 500))
            {
                auto peer6 = srv6.nextPendingConnection();
                if (!peer6 && srv6.waitForNewConnection(500))
                    peer6 = srv6.nextPendingConnection();
                CHECK(peer6 != nullptr);
                CHECK(peer6->peerAddress().isLoopback());
                CHECK(c6.write("V6") == 2);
                CHECK(peer6->waitForReadyRead(500));
                CHECK(peer6->read(2).toString() == "V6");
            }
        }

        return 0;
    }

    int testPauseResumeAcceptingAndUdpMulticastDatagram()
    {
        TcpServer server;
        CHECK(!server.isAcceptingPaused());
        CHECK(server.listen(HostAddress::LocalHost, 0));
        const Kite::uint16 port = server.serverPort();
        CHECK(port != 0);

        server.pauseAccepting();
        CHECK(server.isAcceptingPaused());

        TcpSocket client;
        CHECK(client.connectToHost(HostAddress::LocalHost, port, 1000));

        bool timedOut = false;
        CHECK(!server.hasPendingConnections());
        CHECK(!server.waitForNewConnection(25, &timedOut));
        CHECK(timedOut);
        CHECK(server.nextPendingConnection() == nullptr);

        server.resumeAccepting();
        CHECK(!server.isAcceptingPaused());
        CHECK(server.waitForNewConnection(1000, &timedOut));
        auto accepted = server.nextPendingConnection();
        CHECK(accepted != nullptr);
        accepted->close();
        client.close();
        server.close();

        // UdpSocket::receiveDatagram oraz joinMulticastGroup / leaveMulticastGroup
        UdpSocket rx;
        CHECK(!rx.receiveDatagram().isValid());
        CHECK(!rx.joinMulticastGroup(HostAddress("239.255.0.1")));
        CHECK(rx.bind(HostAddress::AnyIPv4, 0));
        const Kite::uint16 rxPort = rx.localPort();
        CHECK(rxPort != 0);

        CHECK(!rx.joinMulticastGroup(HostAddress::LocalHost)); // nie jest adresem multicast
        const HostAddress mcastGroup("239.255.42.99");
        if (rx.joinMulticastGroup(mcastGroup))
            CHECK(rx.leaveMulticastGroup(mcastGroup));

        UdpSocket tx;
        CHECK(tx.bind(HostAddress::LocalHost, 0));
        const ByteArray payload("datagram_struct_ok");
        CHECK(tx.writeDatagram(payload, HostAddress::LocalHost, rxPort) == static_cast<Kite::int64>(payload.size()));
        CHECK(rx.waitForReadyRead(1000));

        const NetworkDatagram dgram = rx.receiveDatagram();
        CHECK(dgram.isValid());
        CHECK(dgram.data == payload);
        CHECK(dgram.senderAddress == HostAddress::LocalHost);
        CHECK(dgram.senderPort == tx.localPort());

        return 0;
    }
} // namespace

int main()
{
    if (const int rc = testHostAddressAllPaths(); rc != 0)
        return rc;
    if (const int rc = testTcpSocketAndServer(); rc != 0)
        return rc;
    if (const int rc = testUdpSocketAllPaths(); rc != 0)
        return rc;
    if (const int rc = testCancelTokenAndIpv6Tcp(); rc != 0)
        return rc;
    if (const int rc = testPauseResumeAcceptingAndUdpMulticastDatagram(); rc != 0)
        return rc;
    return 0;
}
