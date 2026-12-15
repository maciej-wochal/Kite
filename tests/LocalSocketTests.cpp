#include <Kite/Core.h>
#include <Kite/LocalSocket.h>

#include "TestAssert.h"

using Kite::LocalServer;
using Kite::LocalSocket;

int main(int argc, char** argv)
{
    if (argc >= 3 && StringView(argv[1]) == "--client")
    {
        LocalSocket sock;
        assert(sock.connectToServer(String(argv[2]), 3000));
        assert(sock.writeLine("PING_IPC") > 0);
        assert(sock.waitForReadyRead(3000));
        assert(sock.readLine().trimmed() == ByteArray("PONG_IPC"));
        return 0;
    }

    const String srvName = "kite_local_test_" + Uuid::createUuid().toString(Uuid::Id128);
    LocalServer::removeServer(srvName);

    LocalServer server;
    assert(server.listen(srvName));
    assert(server.isListening());

    // 1. Komunikacja lokalna w tym samym procesie
    {
        LocalSocket client;
        assert(client.connectToServer(srvName, 2000));
        assert(client.isOpen());

        assert(server.waitForNewConnection(2000));
        auto peer = server.nextPendingConnection();
        assert(peer != nullptr && peer->isOpen());

        assert(client.writeLine("HELLO_LOCAL") > 0);
        assert(peer->waitForReadyRead(2000));
        assert(peer->readLine().trimmed() == ByteArray("HELLO_LOCAL"));

        assert(peer->write(ByteArray("ACK_OK\n")) > 0);
        assert(client.waitForReadyRead(2000));
        assert(client.readAll().trimmed() == ByteArray("ACK_OK"));
    }

    // 2. Prawdziwa komunikacja miedzyprocesowa (IPC) przez Process
    {
        Process child;
        assert(child.start(String(argv[0]), {"--client", srvName}));
        assert(child.waitForStarted(3000));

        assert(server.waitForNewConnection(3000));
        auto peer = server.nextPendingConnection();
        assert(peer != nullptr);

        assert(peer->waitForReadyRead(3000));
        assert(peer->readLine().trimmed() == ByteArray("PING_IPC"));
        assert(peer->writeLine("PONG_IPC") > 0);

        assert(child.waitForFinished(3000));
        assert(child.exitCode() == 0);
    }

    // 3. CancelToken dla LocalServer i LocalSocket
    {
        CancelToken preToken;
        preToken.cancel();
        LocalSocket preSock;
        preSock.setCancelToken(preToken);
        assert(preSock.isCanceled());
        assert(!preSock.connectToServer(srvName, 1000));
        assert(preSock.error() == LocalSocket::OperationError);

        CancelToken srvToken;
        server.setCancelToken(srvToken);
        auto cancelSrvWorker = Thread::create(
            [srvToken](Thread&)
            {
                Thread::msleep(35);
                srvToken.cancel();
            }
        );
        cancelSrvWorker->start();
        ElapsedTimer timer;
        timer.start();
        bool timedOut = false;
        assert(!server.waitForNewConnection(2000, &timedOut));
        assert(!timedOut);
        assert(server.isCanceled());
        assert(server.serverError() == LocalSocket::OperationError);
        assert(timer.elapsed() < 1000);
        cancelSrvWorker->wait();

        server.setCancelToken(CancelToken::none());
        LocalSocket client;
        assert(client.connectToServer(srvName, 1000));
        assert(server.waitForNewConnection(1000));
        auto peer = server.nextPendingConnection();
        assert(peer != nullptr);

        CancelToken readToken;
        client.setCancelToken(readToken);
        auto cancelReadWorker = Thread::create(
            [readToken](Thread&)
            {
                Thread::msleep(35);
                readToken.cancel();
            }
        );
        cancelReadWorker->start();
        timer.restart();
        assert(!client.waitForReadyRead(2000));
        assert(client.isCanceled());
        assert(client.error() == LocalSocket::OperationError);
        assert(timer.elapsed() < 1000);
        cancelReadWorker->wait();
    }

    // 4. Metody stanu, przenoszenia (move), czytania/pisania i wykrycia zamkniecia przez peer
    {
        LocalSocket client;
        assert(!client.isValid());
        assert(client.state() == LocalSocket::UnconnectedState);
        assert(client.write(nullptr, 5) == -1);
        assert(client.error() == LocalSocket::OperationError);
        assert(!client.errorString().isEmpty());
        assert(client.write(nullptr, 0) == 0);
        assert(client.write(static_cast<const char*>(nullptr)) == 0);

        client.setReadBufferSize(4096);
        assert(client.readBufferSize() == 4096);

        assert(client.connectToServer(srvName, 2000));
        assert(client.isValid());
        assert(client.state() == LocalSocket::ConnectedState);
        assert(client.serverName() == srvName);
        assert(!client.fullServerName().isEmpty());
        assert(!client.cancelToken().isValid());

        assert(server.waitForNewConnection(2000));
        auto peer = server.nextPendingConnection();
        assert(peer != nullptr);
        assert(!server.hasPendingConnections());
        assert(server.nextPendingConnection() == nullptr);

        LocalSocket movedCtor(std::move(client));
        assert(!client.isValid());
        assert(movedCtor.isOpen());

        LocalSocket movedAssign;
        movedAssign = std::move(movedCtor);
        assert(!movedCtor.isValid());
        assert(movedAssign.isOpen());

        assert(movedAssign.write("PART1_") == 6);
        assert(movedAssign.write(ByteArrayView("PART2\nLINE2\n", 12)) == 12);
        assert(peer->waitForReadyRead(2000));
        assert(peer->bytesAvailable() >= 12);
        assert(peer->canReadLine());
        assert(peer->read(6) == ByteArray("PART1_"));
        assert(peer->readLine() == ByteArray("PART2\n"));
        assert(peer->readLine(64, 500) == ByteArray("LINE2\n"));
        assert(peer->read(10, 15).isEmpty());
        assert(peer->readLine(64, 15).isEmpty());
        assert(peer->read(0).isEmpty());
        assert(peer->readLine(0).isEmpty());

        peer->close();
        assert(!peer->isOpen());
        assert(!movedAssign.waitForReadyRead(200));
        assert(movedAssign.error() == LocalSocket::PeerClosedError);
        assert(movedAssign.state() == LocalSocket::UnconnectedState);
        movedAssign.disconnectFromServer();
    }

    // 5. Timeout serwera oraz walidacja nazw, sciezek i ochrony S_ISSOCK
    {
        assert(server.serverName() == srvName);
        assert(!server.fullServerName().isEmpty());
        assert(!server.cancelToken().isValid());

        bool timedOut = false;
        assert(!server.waitForNewConnection(15, &timedOut));
        assert(timedOut);

        LocalServer badServer;
        assert(!badServer.listen("   "));
        assert(badServer.serverError() == LocalSocket::ServerNotFoundError);
        assert(!badServer.errorString().isEmpty());
        assert(!badServer.hasPendingConnections());
        assert(!badServer.waitForNewConnection(10));
        assert(badServer.nextPendingConnection() == nullptr);
        assert(!LocalServer::removeServer(""));

        LocalSocket badClient;
        assert(!badClient.connectToServer("", 100));
        assert(badClient.error() == LocalSocket::ServerNotFoundError);
        assert(!badClient.connectToServer("nonexistent_kite_ipc_" + Uuid::createUuid().toString(Uuid::Id128), 100));
        assert(badClient.error() == LocalSocket::ConnectionRefusedError);

#ifndef _WIN32
        const String tooLongName(200, 'x');
        assert(!badServer.listen(tooLongName));
        assert(badServer.serverError() == LocalSocket::UnsupportedSocketOperationError);
        assert(!badClient.connectToServer(tooLongName, 100));
        assert(badClient.error() == LocalSocket::UnsupportedSocketOperationError);

        const String nonSockPath = Dir::tempPath() + "/kite_non_sock_" + Uuid::createUuid().toString(Uuid::Id128);
        {
            File f(nonSockPath);
            assert(f.open(File::WriteOnly));
            assert(f.write("SAFE_CONTENT"));
        }
        LocalServer nonSockServer;
        assert(!nonSockServer.listen(nonSockPath));
        assert(nonSockServer.serverError() == LocalSocket::SocketAccessError);
        assert(File::exists(nonSockPath));
        File::remove(nonSockPath);
#endif
    }

    // 6. Nazwy specjalne i bezwzgledne, hasPendingConnections()==true, nadpisanie osieroconego gniazda oraz blad bind()
    {
        // Nazwa ze znakami specjalnymi sanityzowana przez resolveFullServerName
        const String specialName = "cute/special@srv:" + Uuid::createUuid().toString(Uuid::Id128);
        LocalServer::removeServer(specialName);
        LocalServer specialSrv;
        assert(specialSrv.listen(specialName, 16));
        assert(specialSrv.isListening());
#ifdef _WIN32
        assert(specialSrv.fullServerName().startsWith("\\\\.\\pipe\\"));
#else
        assert(specialSrv.fullServerName().endsWith(".sock"));
#endif

        LocalSocket c1;
        assert(c1.connectToServer(specialName, 2000));
        assert(specialSrv.waitForNewConnection(2000));
        assert(specialSrv.hasPendingConnections());
        auto p1 = specialSrv.nextPendingConnection();
        assert(p1 != nullptr && p1->isOpen());
        assert(!specialSrv.hasPendingConnections());
        c1.disconnectFromServer();
        specialSrv.close();
        assert(!specialSrv.removeServer(specialName));

#ifndef _WIN32
        // Sciezka bezwzgledna i nadpisanie osieroconego pliku gniazda (S_ISSOCK -> unlink)
        const String absSockPath = Dir::tempPath() + "/kite_abs_" + Uuid::createUuid().toString(Uuid::Id128) + ".sock";
        LocalServer::removeServer(absSockPath);
        {
            LocalServer firstAbs;
            assert(firstAbs.listen(absSockPath));
            assert(firstAbs.fullServerName() == absSockPath);
            // Simulate an existing socket file before calling listen() again
            LocalServer secondAbs;
            assert(secondAbs.listen(absSockPath));
            assert(secondAbs.isListening());
            secondAbs.close();
        }
        assert(!LocalServer::removeServer(absSockPath));

        // bind() failure in a nonexistent directory
        LocalServer invalidDirSrv;
        assert(!invalidDirSrv.listen("/nonexistent_kite_ipc_dir_99999/socket.sock"));
        assert(invalidDirSrv.serverError() == LocalSocket::ConnectionError ||
               invalidDirSrv.serverError() == LocalSocket::SocketAccessError);
        assert(!invalidDirSrv.errorString().isEmpty());
#else
        // Explicit \\.\pipe\ path and connection error on non-existent pipe
        const String explicitPipe = "\\\\.\\pipe\\kite_explicit_" + Uuid::createUuid().toString(Uuid::Id128);
        assert(!LocalServer::removeServer(explicitPipe));
        {
            LocalServer pipeSrv;
            assert(pipeSrv.listen(explicitPipe));
            assert(pipeSrv.fullServerName() == explicitPipe);
            assert(LocalServer::removeServer(explicitPipe));
            pipeSrv.close();
        }
        assert(!LocalServer::removeServer(explicitPipe));

        LocalSocket missingPipeClient;
        assert(!missingPipeClient.connectToServer(explicitPipe, 50));
        assert(missingPipeClient.error() == LocalSocket::ConnectionRefusedError);
        assert(!missingPipeClient.errorString().isEmpty());

        // Collision when a second LocalServer listens on the same active pipe name
        const String busyPipeName = "kite_busy_pipe_" + Uuid::createUuid().toString(Uuid::Id128);
        {
            LocalServer activeSrv;
            assert(activeSrv.listen(busyPipeName));
            assert(activeSrv.isListening());

            LocalServer duplicateSrv;
            assert(!duplicateSrv.listen(busyPipeName));
            assert(!duplicateSrv.isListening());
            assert(duplicateSrv.serverError() != LocalSocket::UnknownSocketError);
            assert(!duplicateSrv.errorString().isEmpty());
            activeSrv.close();
        }
#endif
    }

    // 7. Ograniczenie bufora odczytu (setReadBufferSize), canReadLine()==false, opoznione read/readLine, duzy zapis (>256 KB) i CancelToken przed wait
    {
        LocalSocket disconnected;
        assert(!disconnected.waitForReadyRead(10));
        assert(disconnected.error() == LocalSocket::UnknownSocketError);

        CancelToken preSrvCancel;
        preSrvCancel.cancel();
        server.setCancelToken(preSrvCancel);
        bool timedOutFlag = true;
        assert(!server.waitForNewConnection(10, &timedOutFlag));
        assert(!timedOutFlag);
        assert(server.serverError() == LocalSocket::OperationError);
        server.setCancelToken(CancelToken::none());

        LocalSocket client;
        client.setReadBufferSize(16);
        assert(client.readBufferSize() == 16);
        assert(client.connectToServer(srvName, 2000));
        assert(server.waitForNewConnection(2000));
        auto peer = server.nextPendingConnection();
        assert(peer != nullptr);

        // Wysylamy 40 bajtow do klienta o limicie bufora 16 bajtow
        const ByteArray payload40("0123456789ABCDEFGHIJ0123456789abcdefghij");
        assert(peer->write(payload40) == 40);
        assert(client.waitForReadyRead(2000));
        assert(client.bytesAvailable() == 16);
        assert(!client.canReadLine());
        // Kolejne pumpIncoming nie przekracza 16 bajtow
        assert(client.bytesAvailable() == 16);
        assert(client.read(16) == ByteArray("0123456789ABCDEF"));
        // Po oproznieniu bufora reszta danych zostaje doczytana
        assert(client.waitForReadyRead(2000));
        assert(client.read(16) == ByteArray("GHIJ0123456789ab"));
        assert(client.waitForReadyRead(2000));
        assert(client.readAll() == ByteArray("cdefghij"));

        // Timeout na waitForReadyRead dla polaczonego gniazda
        assert(!client.waitForReadyRead(15));
        assert(client.error() == LocalSocket::SocketTimeoutError);

        // Opoznione wysylanie z osobnego watku dla read(maxSize, timeoutMs) oraz readLine(maxSize, timeoutMs)
        client.setReadBufferSize(1024 * 1024);
        auto delayedSender = Thread::create([&peer](Thread&) {
            Thread::msleep(20);
            peer->write(StringView("DELAYED_CHUNK"));
            Thread::msleep(25);
            peer->writeLine();
            peer->writeLine("SECOND_VERY_LONG_LINE");
        });
        delayedSender->start();
        const ByteArray delayedPart = client.read(13, 2000);
        assert(delayedPart == ByteArray("DELAYED_CHUNK"));
        const ByteArray emptyLine = client.readLine(64, 2000);
        assert(emptyLine == ByteArray("\n"));
        // Odczyt z ograniczeniem maxSize mniejszym niz dlugosc linii (bez '\n')
        const ByteArray truncatedLine = client.readLine(6, 2000);
        assert(truncatedLine == ByteArray("SECOND"));
        const ByteArray restOfLine = client.readLine(64, 2000);
        assert(restOfLine == ByteArray("_VERY_LONG_LINE\n"));
        delayedSender->wait();

        // Transfer duzego bloku danych (> 512 KB) w celu przetestowania EAGAIN/POLLOUT w write()
        const ByteArray bigBlock(512 * 1024, 'Z');
        AtomicInt totalReceived{0};
        auto bigReader = Thread::create([&peer, &totalReceived](Thread&) {
            while (totalReceived.load() < 512 * 1024)
            {
                if (!peer->waitForReadyRead(3000))
                    break;
                const ByteArray chunk = peer->readAll();
                totalReceived.fetch_add(static_cast<int>(chunk.size()));
            }
        });
        bigReader->start();
        const Kite::int64 writtenBig = client.write(bigBlock);
        assert(writtenBig == static_cast<Kite::int64>(bigBlock.size()));
        bigReader->wait();
        assert(totalReceived.load() == 512 * 1024);

        // Przypisanie move na juz otwarte gniazdo (zamyka poprzedni uchwyt)
        LocalSocket extraClient;
        assert(extraClient.connectToServer(srvName, 2000));
        assert(server.waitForNewConnection(2000));
        auto extraPeer = server.nextPendingConnection();
        assert(extraPeer != nullptr);
        extraClient = std::move(client);
        assert(!client.isValid());
        assert(extraClient.isOpen());
    }

    // 8. Wiele jednoczesnych klientow obslugiwanych wielowatkowo (Kite::Thread)
    {
        constexpr int kClients = 6;
        AtomicInt servedCount{0};

        auto acceptWorker = Thread::create([&server, &servedCount](Thread&) {
            while (servedCount.load() < kClients)
            {
                if (!server.waitForNewConnection(2000))
                    continue;
                while (server.hasPendingConnections())
                {
                    auto conn = server.nextPendingConnection();
                    if (!conn)
                        continue;
                    if (conn->waitForReadyRead(2000))
                    {
                        const ByteArray req = conn->readLine().trimmed();
                        conn->writeLine(
                            "ECHO:" + String(StringView(reinterpret_cast<const char*>(req.data()), req.size()))
                        );
                    }
                    ++servedCount;
                }
            }
        });
        acceptWorker->start();

        Kite::List<Thread::Ptr> clientThreads;
        AtomicInt okClients{0};
        for (int i = 0; i < kClients; ++i)
        {
            clientThreads.append(Thread::create([&srvName, &okClients, i](Thread&) {
                LocalSocket s;
                if (!s.connectToServer(srvName, 3000))
                    return;
                const String msg = "CLIENT_" + String::number(i);
                if (s.writeLine(msg) <= 0)
                    return;
                if (!s.waitForReadyRead(3000))
                    return;
                const ByteArray resp = s.readLine().trimmed();
                if (resp == ByteArray(("ECHO:" + msg).view()))
                    ++okClients;
                s.disconnectFromServer();
            }));
        }
        for (auto& t : clientThreads)
            t->start();
        for (auto& t : clientThreads)
            t->wait();
        acceptWorker->wait();

        assert(servedCount.load() == kClients);
        assert(okClients.load() == kClients);
    }

    // 9. Dodatkowe sciezki: connectToServer z CancelToken i backlog=1 (EINPROGRESS/poll),
    //    waitForReadyRead/waitForNewConnection z aktywnym CancelToken i msecs=-1,
    //    connectToServer na katalog/zwykly plik oraz LocalSocket(kInvalidLocalHandle)
    {
        LocalSocket invalidFdSock(Kite::LocalDetail::kInvalidLocalHandle, "none", "");
        assert(!invalidFdSock.isValid());
        assert(invalidFdSock.state() == LocalSocket::UnconnectedState);

#ifndef _WIN32
        // connectToServer na katalog (blad != EINPROGRESS -> linia 539-545)
        LocalSocket dirConn;
        assert(!dirConn.connectToServer(Dir::tempPath(), 100));
        assert(dirConn.state() == LocalSocket::UnconnectedState);
        assert(!dirConn.errorString().isEmpty());
#endif

        // Serwer z backlog=0 (uzywa domyslnego 64) i waitForNewConnection(-1) z aktywnym CancelToken
        const String srvName2 = "kite_local_cov2_" + Uuid::createUuid().toString(Uuid::Id128);
        LocalServer::removeServer(srvName2);
        LocalServer srv2;
        assert(srv2.listen(srvName2, 0));

        CancelToken srvWaitTok;
        srv2.setCancelToken(srvWaitTok);
        auto delayedConnector = Thread::create([&srvName2](Thread&) {
            Thread::msleep(45);
            CancelToken connTok;
            LocalSocket c;
            c.setCancelToken(connTok);
            if (c.connectToServer(srvName2, -1))
            {
                Thread::msleep(45);
                c.writeLine("AFTER_POLL_SLICE");
                Thread::msleep(20);
            }
        });
        delayedConnector->start();

        // msecs = -1 przy aktywnym CancelToken przechodzi przez wielokrotne 15ms wywolania poll()
        assert(srv2.waitForNewConnection(-1));
        auto accepted = srv2.nextPendingConnection();
        assert(accepted != nullptr && accepted->isOpen());

        CancelToken readSliceTok;
        accepted->setCancelToken(readSliceTok);
        assert(accepted->waitForReadyRead(-1));
        assert(accepted->readLine().trimmed() == ByteArray("AFTER_POLL_SLICE"));
        delayedConnector->wait();

        // Sprawdzenie readLine(maxSize, timeoutMs) gdy nadchodza czastkowe dane bez '\n' przed timeoutem
        LocalSocket partialClient;
        assert(partialClient.connectToServer(srvName2, 2000));
        assert(srv2.waitForNewConnection(2000));
        auto partialPeer = srv2.nextPendingConnection();
        assert(partialPeer != nullptr);
        assert(partialClient.write("NO_NEWLINE") == 10);
        const ByteArray partialRead = partialPeer->readLine(64, 30);
        assert(partialRead == ByteArray("NO_NEWLINE"));

        // Pelny backlog (listen(..., 1)) i jednoczesne connectToServer z wielu watkow -> EINPROGRESS + poll(POLLOUT)
        const String backlogSrvName = "kite_local_backlog_" + Uuid::createUuid().toString(Uuid::Id128);
        LocalServer::removeServer(backlogSrvName);
        LocalServer backlogSrv;
        assert(backlogSrv.listen(backlogSrvName, 1));

        Kite::List<Thread::Ptr> burstClients;
        AtomicInt connectedBurst{0};
        for (int i = 0; i < 8; ++i)
        {
            burstClients.append(Thread::create([&backlogSrvName, &connectedBurst](Thread&) {
                LocalSocket s;
                if (s.connectToServer(backlogSrvName, 1500))
                {
                    ++connectedBurst;
                    Thread::msleep(15);
                }
            }));
        }
        for (auto& t : burstClients)
            t->start();
        for (int i = 0; i < 8; ++i)
        {
            if (backlogSrv.waitForNewConnection(1500))
            {
                auto p = backlogSrv.nextPendingConnection();
                (void)p;
            }
        }
        for (auto& t : burstClients)
            t->wait();
        assert(connectedBurst.load() >= 1);

        // Wymuszenie SocketTimeoutError podczas connectToServer przy zapelnionym backlogu bez accept()
        LocalServer fullQueueSrv;
        const String fullQueueName = "kite_local_fullq_" + Uuid::createUuid().toString(Uuid::Id128);
        LocalServer::removeServer(fullQueueName);
        assert(fullQueueSrv.listen(fullQueueName, 1));
        Kite::List<LocalSocket> saturatingClients;
        for (int i = 0; i < 200; ++i)
        {
            LocalSocket s;
            if (s.connectToServer(fullQueueName, 1))
                saturatingClients.append(std::move(s));
            else
                break;
        }
        assert(!saturatingClients.isEmpty());
        saturatingClients.clear();
        fullQueueSrv.close();

        // Zapis po zamknieciu przez druga strone (ConnectionError w LocalSocket::write)
        LocalSocket writerClient;
        assert(writerClient.connectToServer(srvName2, 2000));
        assert(srv2.waitForNewConnection(2000));
        auto closedPeer = srv2.nextPendingConnection();
        assert(closedPeer != nullptr);
        closedPeer->abort();
        Thread::msleep(10);
        int64 lastWriteRes = 1;
        for (int attempt = 0; attempt < 5 && lastWriteRes > 0; ++attempt)
            lastWriteRes = writerClient.write("AFTER_PEER_CLOSE");
        assert(lastWriteRes == -1);
        assert(writerClient.error() == LocalSocket::ConnectionError);

        // read(maxSize, 0), readLine(maxSize, 0) oraz readLine(maxSize, timeoutMs) z opozniona linia '\n'
        LocalSocket lateLineClient;
        assert(lateLineClient.connectToServer(srvName2, 2000));
        assert(srv2.waitForNewConnection(2000));
        auto lateLinePeer = srv2.nextPendingConnection();
        assert(lateLinePeer != nullptr);
        assert(lateLinePeer->read(16, 0).isEmpty());
        assert(lateLinePeer->readLine(64, 0).isEmpty());

        auto lateLineSender = Thread::create([&lateLineClient](Thread&) {
            Thread::msleep(20);
            lateLineClient.writeLine("ARRIVED_WITH_NEWLINE");
        });
        lateLineSender->start();
        assert(lateLinePeer->readLine(64, 1000) == ByteArray("ARRIVED_WITH_NEWLINE\n"));
        lateLineSender->wait();

        backlogSrv.close();
        backlogSrv.close();
        srv2.close();
        srv2.close();
    }

    server.close();
    return 0;
}
