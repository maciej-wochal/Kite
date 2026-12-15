#include <Kite/Debug.h>
#include <Kite/File.h>
#include <Kite/SerialPort.h>

#ifndef _WIN32
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>
#endif

using Kite::ByteArray;
using Kite::SerialPort;
using Kite::SerialPortInfo;
using Kite::StringView;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

int main()
{
    SerialPort port;
    CHECK(!port.isOpen());
    CHECK(port.error() == SerialPort::NoError);
    CHECK(port.setBaudRate(SerialPort::Baud115200));
    CHECK(port.baudRate() == 115200);
    CHECK(!port.open());
    CHECK(port.error() == SerialPort::DeviceNotFoundError);

    port.setPortName("nonexistent_serial_device_xyz");
    CHECK(!port.open());
    CHECK(port.error() == SerialPort::DeviceNotFoundError);

    port.setPortName(StringView("ttyS0\0evil", 10));
    CHECK(!port.open());
    CHECK(port.error() == SerialPort::DeviceNotFoundError);
    CHECK(port.write("test") == -1);
    CHECK(port.error() == SerialPort::NotOpenError);
    CHECK(!port.setDataTerminalReady(true));
    CHECK(port.error() == SerialPort::NotOpenError);
    CHECK(!port.setRequestToSend(true));
    CHECK(port.error() == SerialPort::NotOpenError);
    CHECK(!port.setBreakEnabled(true));
    CHECK(port.error() == SerialPort::NotOpenError);

    const auto available = SerialPortInfo::availablePorts();
    (void)available;

    // SerialPortInfo + getters/setters and errors on a closed port
    {
        SerialPortInfo emptyInfo;
        CHECK(emptyInfo.isNull());
        CHECK(emptyInfo.portName().isEmpty());
        CHECK(emptyInfo.systemLocation().isEmpty());
        CHECK(emptyInfo.description().isEmpty());

        SerialPortInfo customInfo("ttyTEST0", "/dev/ttyTEST0", "Virtual Port");
        CHECK(!customInfo.isNull());
        CHECK(customInfo.portName() == "ttyTEST0");
        CHECK(customInfo.systemLocation() == "/dev/ttyTEST0");
        CHECK(customInfo.description() == "Virtual Port");

        SerialPort fromInfo(customInfo);
        CHECK(fromInfo.portName() == "/dev/ttyTEST0");

        SerialPortInfo fallbackInfo("ttyFALLBACK", "");
        fromInfo.setPort(fallbackInfo);
        CHECK(fromInfo.portName() == "ttyFALLBACK");

        CHECK(fromInfo.setDataBits(SerialPort::Data5));
        CHECK(fromInfo.dataBits() == SerialPort::Data5);
        CHECK(fromInfo.setParity(SerialPort::OddParity));
        CHECK(fromInfo.parity() == SerialPort::OddParity);
        CHECK(fromInfo.setStopBits(SerialPort::OneStop));
        CHECK(fromInfo.stopBits() == SerialPort::OneStop);
        CHECK(fromInfo.setFlowControl(SerialPort::SoftwareControl));
        CHECK(fromInfo.flowControl() == SerialPort::SoftwareControl);

        CHECK(!fromInfo.clear());
        CHECK(fromInfo.error() == SerialPort::NotOpenError);
        CHECK(!fromInfo.errorString().isEmpty());
        fromInfo.clearError();
        CHECK(fromInfo.error() == SerialPort::NoError);

        CHECK(fromInfo.bytesAvailable() == 0);
        CHECK(fromInfo.read(8).isEmpty());
        CHECK(fromInfo.error() == SerialPort::NotOpenError);
        CHECK(fromInfo.readAll().isEmpty());
        CHECK(fromInfo.error() == SerialPort::NotOpenError);
        CHECK(fromInfo.readExact(4, 10, 5).isEmpty());
        CHECK(fromInfo.error() == SerialPort::NotOpenError);
        CHECK(fromInfo.readLine(16, 10).isEmpty());
        CHECK(fromInfo.error() == SerialPort::NotOpenError);
        CHECK(fromInfo.transact(ByteArray("X"), 10, 5).isEmpty());
        CHECK(fromInfo.error() == SerialPort::NotOpenError);
        CHECK(!fromInfo.isDataTerminalReady());
        CHECK(!fromInfo.isRequestToSend());
        CHECK(!fromInfo.isBreakEnabled());
        CHECK(fromInfo.pinoutSignals() == 0u);
    }

#ifndef _WIN32
    int masterFd = ::posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (masterFd >= 0)
    {
        CHECK(::grantpt(masterFd) == 0);
        CHECK(::unlockpt(masterFd) == 0);
        const char* slaveName = ::ptsname(masterFd);
        CHECK(slaveName != nullptr);

        SerialPort client(slaveName);
        CHECK(client.setBaudRate(250000)); // Custom baud rate
        CHECK(client.open(SerialPort::ReadWrite));
        CHECK(client.baudRate() == 250000);

        // DTR / RTS line control and pinout signal readback (physical hardware vs PTY)
        if (client.setDataTerminalReady(true))
        {
            CHECK(client.isDataTerminalReady());
            CHECK(client.setRequestToSend(true));
            CHECK(client.isRequestToSend());
            const unsigned int sigs = client.pinoutSignals();
            CHECK((sigs & SerialPort::DataTerminalReadySignal) != 0);
            CHECK((sigs & SerialPort::RequestToSendSignal) != 0);
            CHECK(client.setDataTerminalReady(false));
            CHECK(!client.isDataTerminalReady());
        }
        else
        {
            CHECK(client.error() == SerialPort::ResourceError);
        }

        // 1. No response from device (TimeoutError)
        CHECK(!client.waitForReadyRead(25));
        CHECK(client.error() == SerialPort::TimeoutError);
        CHECK(client.isOpen());
        CHECK(client.transact(ByteArray("PING\n"), 25, 10).isEmpty());
        CHECK(client.error() == SerialPort::TimeoutError);

        // Drain the "PING\n" request on the device side
        char drainBuf[32] = {};
        const ssize_t drainedBytes = ::read(masterFd, drainBuf, sizeof(drainBuf));
        CHECK(drainedBytes >= 0);

        // 2. Partial frame and timeout
        const ByteArray partial = {0x01, 0x03};
        CHECK(::write(masterFd, partial.constData(), partial.size()) == 2);
        CHECK(client.readExact(5, 35, 15).size() == 2);
        CHECK(client.error() == SerialPort::TimeoutError);

        // 3. Valid request-response communication
        CHECK(client.write(ByteArray("HELLO\n")) == 6);
        CHECK(client.waitForBytesWritten(100));

        struct pollfd mpfd
        {
            masterFd, POLLIN, 0
        };

        CHECK(::poll(&mpfd, 1, 200) > 0);
        char buf[32] = {};
        CHECK(::read(masterFd, buf, sizeof(buf)) == 6);
        CHECK(::write(masterFd, "WORLD\n", 6) == 6);
        CHECK(client.readLine(64, 200).toString() == "WORLD\n");
        CHECK(client.error() == SerialPort::NoError);

        client.close();

        // 4. Deklaratywne API w stylu Requests: Kite::OpenSerial(...)
        auto declPort = Kite::OpenSerial(
            Kite::String(slaveName),
            Kite::BaudRate{9600},
            Kite::SerialPort::Data7,
            Kite::SerialPort::EvenParity,
            Kite::SerialPort::TwoStop,
            Kite::SerialMode{Kite::SerialPort::ReadWrite}
        );
        CHECK(declPort.isOpen());
        CHECK(declPort.baudRate() == 9600u);
        CHECK(declPort.dataBits() == Kite::SerialPort::Data7);
        CHECK(declPort.parity() == Kite::SerialPort::EvenParity);
        CHECK(declPort.stopBits() == Kite::SerialPort::TwoStop);
        // 5. CancelToken dla SerialPort::waitForReadyRead oraz Kite::OpenSerial
        {
            Kite::CancelToken serialToken;
            auto cancelPort = Kite::OpenSerial(
                Kite::String(slaveName),
                Kite::BaudRate{115200},
                Kite::SerialMode{Kite::SerialPort::ReadWrite},
                serialToken
            );
            CHECK(cancelPort.isOpen());
            auto cancelWorker = Kite::Thread::create(
                [serialToken](Kite::Thread&)
                {
                    Kite::Thread::msleep(35);
                    serialToken.cancel();
                }
            );
            cancelWorker->start();
            Kite::ElapsedTimer timer;
            timer.start();
            CHECK(!cancelPort.waitForReadyRead(2000));
            CHECK(cancelPort.isCanceled());
            CHECK(cancelPort.error() == SerialPort::UnsupportedOperationError);
            CHECK(timer.elapsed() < 1000);
            cancelWorker->wait();
            cancelPort.close();
        }

        // 6. Configuration on an open port: baud rates, data bits, parity, stop bits, flow control
        {
            const Kite::uint32 stdBauds[] = {1200, 2400, 4800, 19200, 38400, 57600, 230400, 460800, 921600};
            for (const Kite::uint32 b : stdBauds)
            {
                if (!declPort.setBaudRate(b))
                    CHECK(declPort.error() == SerialPort::UnsupportedOperationError);
            }
            CHECK(!declPort.setBaudRate(0));
            CHECK(declPort.error() == SerialPort::UnsupportedOperationError);
            CHECK(declPort.setBaudRate(115200));

            for (const auto bits : {SerialPort::Data5, SerialPort::Data6, SerialPort::Data8})
            {
                if (!declPort.setDataBits(bits))
                    CHECK(declPort.error() == SerialPort::UnsupportedOperationError);
                CHECK(declPort.dataBits() == bits);
            }
            CHECK(declPort.setParity(SerialPort::OddParity));
            CHECK(declPort.setParity(SerialPort::NoParity));
            CHECK(declPort.setStopBits(SerialPort::OneStop));
            CHECK(declPort.setFlowControl(SerialPort::SoftwareControl));
            CHECK(declPort.setFlowControl(SerialPort::HardwareControl));
            CHECK(declPort.setFlowControl(SerialPort::NoFlowControl));
        }

        // 7. clear(), writeLine(), bytesAvailable(), readAll(), transact() with response, move semantics
        {
            CHECK(declPort.clear(SerialPort::Input));
            CHECK(declPort.clear(SerialPort::Output));
            CHECK(declPort.clear(SerialPort::AllDirections));

            CHECK(declPort.write(static_cast<const char*>(nullptr)) == 0);
            CHECK(declPort.write("AB") == 2);
            CHECK(declPort.writeLine("CD") == 3);

            struct pollfd mpfd2
            {
                masterFd, POLLIN, 0
            };
            CHECK(::poll(&mpfd2, 1, 200) > 0);
            char rxBuf[32] = {};
            const ssize_t rxLen = ::read(masterFd, rxBuf, sizeof(rxBuf));
            CHECK(rxLen == 5);

            CHECK(declPort.read(0).isEmpty());
            CHECK(declPort.error() == SerialPort::NoError);

            CHECK(::write(masterFd, "CHUNK123", 8) == 8);
            CHECK(declPort.waitForReadyRead(200));
            CHECK(declPort.bytesAvailable() >= 8);
            const ByteArray all = declPort.readAll(50);
            CHECK(all.toString() == "CHUNK123");

            // Break signal (on PTY may return ResourceError — test both paths)
            if (declPort.setBreakEnabled(true))
            {
                CHECK(declPort.isBreakEnabled());
                CHECK(declPort.setBreakEnabled(false));
                CHECK(!declPort.isBreakEnabled());
            }
            else
            {
                CHECK(declPort.error() == SerialPort::ResourceError);
            }

            // WriteOnly mode disallows read()
            SerialPort woPort(slaveName, SerialPort::WriteOnly);
            CHECK(woPort.isOpen());
            CHECK(woPort.read(4).isEmpty());
            CHECK(woPort.error() == SerialPort::UnsupportedOperationError);

            // Constructor from SerialPortInfo + OpenMode and move constructor / move assignment
            SerialPortInfo slaveInfo("pts", slaveName);
            SerialPort movedA(slaveInfo, SerialPort::ReadWrite);
            CHECK(movedA.isOpen());
            SerialPort movedB(std::move(movedA));
            CHECK(!movedA.isOpen());
            CHECK(movedB.isOpen());
            movedB = std::move(woPort);
            CHECK(!woPort.isOpen());
            CHECK(movedB.isOpen());
            movedB.close();

            // ReadOnly mode disallows write() / waitForBytesWritten()
            SerialPort roPort(slaveName, SerialPort::ReadOnly);
            CHECK(roPort.isOpen());
            CHECK(roPort.write("NO") == -1);
            CHECK(roPort.error() == SerialPort::UnsupportedOperationError);
            CHECK(!roPort.waitForBytesWritten(50));
            CHECK(roPort.error() == SerialPort::UnsupportedOperationError);

            // DTR / RTS / pinoutSignals
            if (roPort.setDataTerminalReady(true))
            {
                CHECK(roPort.isDataTerminalReady());
                CHECK((roPort.pinoutSignals() & SerialPort::DataTerminalReadySignal) != 0);
            }
            else
            {
                CHECK(roPort.error() == SerialPort::ResourceError);
            }
            if (roPort.setRequestToSend(true))
            {
                CHECK(roPort.isRequestToSend());
                CHECK((roPort.pinoutSignals() & SerialPort::RequestToSendSignal) != 0);
            }
            else
            {
                CHECK(roPort.error() == SerialPort::ResourceError);
            }

            // readExact with partial data -> TimeoutError, and readLine without '\n' -> TimeoutError
            CHECK(::write(masterFd, "PART", 4) == 4);
            const ByteArray partialExact = roPort.readExact(8, 30);
            CHECK(partialExact.size() == 4);
            CHECK(roPort.error() == SerialPort::TimeoutError);

            CHECK(::write(masterFd, "NO_EOL", 6) == 6);
            const ByteArray noEolLine = roPort.readLine(64, 30);
            CHECK(noEolLine.toString() == "NO_EOL");
            CHECK(roPort.error() == SerialPort::TimeoutError);

            // transact with interByteTimeoutMs > 0 and empty request (on ReadWrite port)
            CHECK(declPort.transact(ByteArray(), 50, 10).isEmpty());
            auto replyThr = Kite::Thread::create(
                [masterFd](Kite::Thread&)
                {
                    Kite::Thread::msleep(15);
                    const ssize_t w = ::write(masterFd, "FAST", 4);
                    if (w != 4)
                        std::abort();
                }
            );
            replyThr->start();
            const ByteArray ibResp = declPort.transact(ByteArray("Q"), 200, 15);
            replyThr->wait();
            CHECK(ibResp.toString() == "FAST");

            // Additional error paths for open, CancelToken, read timeouts, and multi-chunk transact
            {
                // 1) Opening a directory -> OpenError (EISDIR), opening a regular file -> applyConfiguration failure (ENOTTY)
                SerialPort dirPort("/tmp");
                CHECK(!dirPort.open(SerialPort::ReadWrite));
                CHECK(dirPort.error() == SerialPort::OpenError);

                const Kite::String regFilePath = "/tmp/kite_not_a_tty_test.tmp";
                CHECK(Kite::File::writeText(regFilePath, "not-a-tty"));
                SerialPort regFilePort(regFilePath);
                CHECK(!regFilePort.open(SerialPort::ReadWrite));
                CHECK(regFilePort.error() == SerialPort::UnsupportedOperationError);
                Kite::File::remove(regFilePath);

                // 2) WriteOnly port calling waitForReadyRead -> UnsupportedOperationError
                SerialPort woCheck(slaveName, SerialPort::WriteOnly);
                CHECK(woCheck.isOpen());
                CHECK(!woCheck.waitForReadyRead(10));
                CHECK(woCheck.error() == SerialPort::UnsupportedOperationError);

                // 3) Pre-canceled CancelToken on an open port (waitForReadyRead and waitForBytesWritten)
                Kite::CancelToken preCancelIo;
                preCancelIo.cancel();
                woCheck.setCancelToken(preCancelIo);
                CHECK(!woCheck.waitForBytesWritten(20));
                CHECK(woCheck.error() == SerialPort::UnsupportedOperationError);
                woCheck.close();

                roPort.setCancelToken(preCancelIo);
                CHECK(!roPort.waitForReadyRead(20));
                CHECK(roPort.error() == SerialPort::UnsupportedOperationError);

                // 4) Canceling CancelToken while waiting inside waitForReadyRead
                Kite::CancelToken midCancelIo;
                roPort.setCancelToken(midCancelIo);
                auto cancelIoThr = Kite::Thread::create(
                    [&midCancelIo](Kite::Thread&)
                    {
                        Kite::Thread::msleep(20);
                        midCancelIo.cancel();
                    }
                );
                cancelIoThr->start();
                CHECK(!roPort.waitForReadyRead(200));
                CHECK(roPort.error() == SerialPort::UnsupportedOperationError);
                cancelIoThr->wait();
                roPort.setCancelToken(Kite::CancelToken{});

                // 5) Timeouts for read(maxSize, timeoutMs > 0), readAll(initialTimeoutMs > 0), readExact(0), successful readExact, readLine(maxSize)
                CHECK(roPort.read(8, 15).isEmpty());
                CHECK(roPort.error() == SerialPort::TimeoutError);
                CHECK(roPort.readAll(15).isEmpty());
                CHECK(roPort.error() == SerialPort::TimeoutError);
                CHECK(roPort.readExact(0, 15, 5).isEmpty());
                CHECK(roPort.error() == SerialPort::NoError);

                CHECK(::write(masterFd, "EXACT4", 6) == 6);
                const ByteArray exactOk = roPort.readExact(6, 150, 30);
                CHECK(exactOk.toString() == "EXACT4");
                CHECK(roPort.error() == SerialPort::NoError);

                CHECK(::write(masterFd, "ABCD", 4) == 4);
                const ByteArray maxLine = roPort.readLine(4, 150);
                CHECK(maxLine.toString() == "ABCD");
                CHECK(roPort.error() == SerialPort::NoError);

                // 6) transact on ReadOnly port (write error) and receiving 2 chunks within interByteTimeoutMs loop
                CHECK(roPort.transact(ByteArray("X"), 30, 10).isEmpty());
                CHECK(roPort.error() == SerialPort::UnsupportedOperationError);

                auto multiChunkThr = Kite::Thread::create(
                    [masterFd](Kite::Thread&)
                    {
                        Kite::Thread::msleep(10);
                        const ssize_t w1 = ::write(masterFd, "PART1_", 6);
                        Kite::Thread::msleep(15);
                        const ssize_t w2 = ::write(masterFd, "PART2", 5);
                        if (w1 != 6 || w2 != 5)
                            std::abort();
                    }
                );
                multiChunkThr->start();
                const ByteArray multiResp = declPort.transact(ByteArray("GO"), 250, 60);
                multiChunkThr->wait();
                CHECK(multiResp.toString() == "PART1_PART2");
                CHECK(declPort.error() == SerialPort::NoError);
            }

            roPort.close();
            // Operations on closed port -> NotOpenError
            CHECK(!roPort.waitForReadyRead(10));
            CHECK(roPort.error() == SerialPort::NotOpenError);
            CHECK(!roPort.waitForBytesWritten(10));
            CHECK(roPort.error() == SerialPort::NotOpenError);
        }

        declPort.close();
        ::close(masterFd);
    }
#else
    {
        const auto ports = SerialPortInfo::availablePorts();
        (void)ports;

        SerialPort winPort("COM250");
        CHECK(winPort.setBaudRate(250000));
        CHECK(winPort.baudRate() == 250000);
        CHECK(winPort.setDataBits(SerialPort::Data8));
        CHECK(winPort.setParity(SerialPort::NoParity));
        CHECK(winPort.setStopBits(SerialPort::OneStop));
        CHECK(winPort.setFlowControl(SerialPort::NoFlowControl));

        CHECK(!winPort.waitForReadyRead(10));
        CHECK(winPort.error() == SerialPort::NotOpenError);
        CHECK(!winPort.waitForBytesWritten(10));
        CHECK(winPort.error() == SerialPort::NotOpenError);
    }
#endif

    // Open non-existent port via Kite::OpenSerial (and pre-canceled CancelToken)
    {
#ifdef _WIN32
        const Kite::String missingPortName = "COM250";
#else
        const Kite::String missingPortName = "/dev/nonexistent_kite_tty_999";
#endif
        Kite::CancelToken preToken;
        preToken.cancel();
        auto canceledOpen = Kite::OpenSerial(missingPortName, Kite::BaudRate{115200}, preToken);
        CHECK(!canceledOpen.isOpen());
        CHECK(canceledOpen.isCanceled());
        CHECK(canceledOpen.error() == SerialPort::UnsupportedOperationError);

        auto invalidPort = Kite::OpenSerial(missingPortName, Kite::BaudRate{115200});
        CHECK(!invalidPort.isOpen());
        CHECK(invalidPort.error() != SerialPort::NoError);
    }

    return 0;
}
