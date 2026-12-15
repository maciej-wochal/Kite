// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "Dir.h"
#include "String.h"
#include "TextStream.h"
#include "Thread.h"
#include "Timer.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef ERROR
#undef ERROR
#endif
#ifdef DELETE
#undef DELETE
#endif
#else
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#ifdef __APPLE__
#include <IOKit/serial/ioss.h>
#endif
#endif

namespace Kite
{
    class SerialPortInfo
    {
    public:
        SerialPortInfo() = default;

        SerialPortInfo(String portName, String systemLocation, String description = {})
            : name(std::move(portName)), location(std::move(systemLocation)), desc(std::move(description))
        {
        }

        const String& portName() const noexcept
        {
            return name;
        }

        const String& systemLocation() const noexcept
        {
            return location;
        }

        const String& description() const noexcept
        {
            return desc;
        }

        bool isNull() const noexcept
        {
            return name.isEmpty() && location.isEmpty();
        }

        static List<SerialPortInfo> availablePorts()
        {
            List<SerialPortInfo> ports;
#ifdef _WIN32
            HKEY hKey = nullptr;
            if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ, &hKey) ==
                ERROR_SUCCESS)
            {
                DWORD index = 0;
                char valueName[256];
                BYTE data[256];
                while (true)
                {
                    DWORD valueNameLen = sizeof(valueName);
                    DWORD dataLen = sizeof(data);
                    DWORD type = 0;
                    if (RegEnumValueA(hKey, index++, valueName, &valueNameLen, nullptr, &type, data, &dataLen) !=
                        ERROR_SUCCESS)
                        break;
                    if (type == REG_SZ && dataLen > 0)
                    {
                        const std::size_t strLen = (data[dataLen - 1] == '\0') ? (dataLen - 1) : dataLen;
                        String comName(reinterpret_cast<const char*>(data), strLen);
                        String sysLoc = String("\\\\.\\") + comName;
                        ports.emplace_back(std::move(comName), std::move(sysLoc), String(valueName, valueNameLen));
                    }
                }
                RegCloseKey(hKey);
            }
#else
            const Dir devDir("/dev");
            if (devDir.exists())
            {
                for (const auto& fname : devDir.entryList(Dir::AllEntries | Dir::NoDotAndDotDot))
                {
                    const StringView sv(fname);
#ifdef __APPLE__
                    const bool match = sv.startsWith("cu.");
#else
                    const bool match = sv.startsWith("ttyUSB") || sv.startsWith("ttyACM") || sv.startsWith("ttyAMA") ||
                                       sv.startsWith("ttyS") || sv.startsWith("rfcomm");
#endif
                    if (match)
                        ports.emplace_back(fname, devDir.filePath(sv), String("Serial Device"));
                }
            }
#endif
            std::sort(
                ports.begin(),
                ports.end(),
                [](const SerialPortInfo& a, const SerialPortInfo& b) { return a.portName() < b.portName(); }
            );
            return ports;
        }

    private:
        String name;
        String location;
        String desc;
    };

    /// @brief Cross-platform RS-232/RS-485/USB-UART serial port with framing, line readers, and transact().
    ///
    /// @code
    /// SerialPort port("ttyUSB0");
    /// port.setBaudRate(115200);
    /// if (port.open(SerialPort::ReadWrite))
    ///     ByteArray reply = port.transact(ByteArrayView("AT\r\n"), 500);
    /// @endcode
    class SerialPort
    {
    public:
        enum OpenMode
        {
            ReadOnly = 1,
            WriteOnly = 2,
            ReadWrite = 3
        };

        enum Direction
        {
            Input = 1,
            Output = 2,
            AllDirections = Input | Output
        };

        enum BaudRate : uint32
        {
            Baud1200 = 1200,
            Baud2400 = 2400,
            Baud4800 = 4800,
            Baud9600 = 9600,
            Baud19200 = 19200,
            Baud38400 = 38400,
            Baud57600 = 57600,
            Baud115200 = 115200
        };

        enum DataBits
        {
            Data5 = 5,
            Data6 = 6,
            Data7 = 7,
            Data8 = 8
        };

        enum Parity
        {
            NoParity = 0,
            EvenParity = 2,
            OddParity = 3,
            SpaceParity = 4,
            MarkParity = 5
        };

        enum StopBits
        {
            OneStop = 1,
            OneAndHalfStop = 3,
            TwoStop = 2
        };

        enum FlowControl
        {
            NoFlowControl = 0,
            HardwareControl = 1,
            SoftwareControl = 2
        };

        enum SerialPortError
        {
            NoError = 0,
            DeviceNotFoundError,
            PermissionError,
            OpenError,
            WriteError,
            ReadError,
            ResourceError,
            UnsupportedOperationError,
            TimeoutError,
            NotOpenError,
            UnknownError
        };

        enum PinoutSignal : unsigned int
        {
            NoSignal = 0x00,
            DataTerminalReadySignal = 0x04,
            DataCarrierDetectSignal = 0x08,
            DataSetReadySignal = 0x10,
            RingIndicatorSignal = 0x20,
            RequestToSendSignal = 0x40,
            ClearToSendSignal = 0x80
        };

        SerialPort() = default;

        explicit SerialPort(StringView name) : port(name) {}

        explicit SerialPort(const SerialPortInfo& info)
            : port(info.systemLocation().isEmpty() ? info.portName() : info.systemLocation())
        {
        }

        SerialPort(StringView name, OpenMode mode) : port(name)
        {
            open(mode);
        }

        SerialPort(const SerialPortInfo& info, OpenMode mode) : SerialPort(info)
        {
            open(mode);
        }

        static TextStream openStream(StringView name, int baudRate = 9600, OpenMode mode = ReadWrite);
        static TextStream openStream(const SerialPortInfo& info, int baudRate = 9600, OpenMode mode = ReadWrite);

        template <typename... Opts>
            requires(sizeof...(Opts) > 0 && (!std::is_integral_v<std::remove_cvref_t<Opts>> && ...))
        static TextStream openStream(StringView name, Opts&&... opts);

        template <typename... Opts>
            requires(sizeof...(Opts) > 0 && (!std::is_integral_v<std::remove_cvref_t<Opts>> && ...))
        static TextStream openStream(const SerialPortInfo& info, Opts&&... opts);

        SerialPort(const SerialPort&) = delete;
        SerialPort& operator=(const SerialPort&) = delete;

        SerialPort(SerialPort&& other) noexcept
            : port(std::move(other.port)), baud(other.baud), dataBitsValue(other.dataBitsValue),
              parityValue(other.parityValue), stopBitsValue(other.stopBitsValue),
              flowControlValue(other.flowControlValue), openModeValue(other.openModeValue),
              dtrState(std::exchange(other.dtrState, false)), rtsState(std::exchange(other.rtsState, false)),
              breakState(std::exchange(other.breakState, false)), lastError(other.lastError),
              lastErrorString(std::move(other.lastErrorString)),
              cancelTokenState(std::move(other.cancelTokenState)),
              handle(std::exchange(other.handle, invalidHandle()))
        {
        }

        SerialPort& operator=(SerialPort&& other) noexcept
        {
            if (this != &other)
            {
                close();
                port = std::move(other.port);
                baud = other.baud;
                dataBitsValue = other.dataBitsValue;
                parityValue = other.parityValue;
                stopBitsValue = other.stopBitsValue;
                flowControlValue = other.flowControlValue;
                openModeValue = other.openModeValue;
                dtrState = std::exchange(other.dtrState, false);
                rtsState = std::exchange(other.rtsState, false);
                breakState = std::exchange(other.breakState, false);
                lastError = other.lastError;
                lastErrorString = std::move(other.lastErrorString);
                cancelTokenState = std::move(other.cancelTokenState);
                handle = std::exchange(other.handle, invalidHandle());
            }
            return *this;
        }

        ~SerialPort()
        {
            close();
        }

        void setPortName(StringView name)
        {
            port = name;
        }

        void setPort(const SerialPortInfo& info)
        {
            port = info.systemLocation().isEmpty() ? info.portName() : info.systemLocation();
        }

        String portName() const
        {
            return port;
        }

        bool setBaudRate(uint32 baudRate)
        {
            baud = baudRate;
            return isOpen() ? applyConfiguration() : true;
        }

        uint32 baudRate() const noexcept
        {
            return baud;
        }

        bool setDataBits(DataBits bits)
        {
            dataBitsValue = bits;
            return isOpen() ? applyConfiguration() : true;
        }

        DataBits dataBits() const noexcept
        {
            return dataBitsValue;
        }

        bool setParity(Parity parity)
        {
            parityValue = parity;
            return isOpen() ? applyConfiguration() : true;
        }

        Parity parity() const noexcept
        {
            return parityValue;
        }

        bool setStopBits(StopBits stopBits)
        {
            stopBitsValue = stopBits;
            return isOpen() ? applyConfiguration() : true;
        }

        StopBits stopBits() const noexcept
        {
            return stopBitsValue;
        }

        bool setFlowControl(FlowControl flow)
        {
            flowControlValue = flow;
            return isOpen() ? applyConfiguration() : true;
        }

        FlowControl flowControl() const noexcept
        {
            return flowControlValue;
        }

        bool setDataTerminalReady(bool set)
        {
            if (!isOpen())
            {
                setError(NotOpenError, "Serial port is not open");
                return false;
            }
#ifdef _WIN32
            if (!EscapeCommFunction(handle, set ? SETDTR : CLRDTR))
            {
                setError(ResourceError, "Failed to change DTR state");
                return false;
            }
#else
            int flag = TIOCM_DTR;
            if (::ioctl(handle, set ? TIOCMBIS : TIOCMBIC, &flag) != 0)
            {
                setError(ResourceError, "Failed to change DTR state");
                return false;
            }
#endif
            dtrState = set;
            clearError();
            return true;
        }

        bool isDataTerminalReady() const noexcept
        {
            return dtrState;
        }

        bool setRequestToSend(bool set)
        {
            if (!isOpen())
            {
                setError(NotOpenError, "Serial port is not open");
                return false;
            }
#ifdef _WIN32
            if (!EscapeCommFunction(handle, set ? SETRTS : CLRRTS))
            {
                setError(ResourceError, "Failed to change RTS state");
                return false;
            }
#else
            int flag = TIOCM_RTS;
            if (::ioctl(handle, set ? TIOCMBIS : TIOCMBIC, &flag) != 0)
            {
                setError(ResourceError, "Failed to change RTS state");
                return false;
            }
#endif
            rtsState = set;
            clearError();
            return true;
        }

        bool isRequestToSend() const noexcept
        {
            return rtsState;
        }

        unsigned int pinoutSignals() const
        {
            if (!isOpen())
                return NoSignal;

            unsigned int signals = NoSignal;
            if (dtrState)
                signals |= DataTerminalReadySignal;
            if (rtsState)
                signals |= RequestToSendSignal;
#ifdef _WIN32
            DWORD modemStat = 0;
            if (GetCommModemStatus(handle, &modemStat))
            {
                if ((modemStat & MS_CTS_ON) != 0)
                    signals |= ClearToSendSignal;
                if ((modemStat & MS_DSR_ON) != 0)
                    signals |= DataSetReadySignal;
                if ((modemStat & MS_RLSD_ON) != 0)
                    signals |= DataCarrierDetectSignal;
                if ((modemStat & MS_RING_ON) != 0)
                    signals |= RingIndicatorSignal;
            }
#else
            int status = 0;
            if (::ioctl(handle, TIOCMGET, &status) == 0)
            {
                if ((status & TIOCM_DTR) != 0)
                    signals |= DataTerminalReadySignal;
                if ((status & TIOCM_RTS) != 0)
                    signals |= RequestToSendSignal;
                if ((status & TIOCM_CTS) != 0)
                    signals |= ClearToSendSignal;
                if ((status & TIOCM_DSR) != 0)
                    signals |= DataSetReadySignal;
                if ((status & TIOCM_CAR) != 0)
                    signals |= DataCarrierDetectSignal;
                if ((status & TIOCM_RNG) != 0)
                    signals |= RingIndicatorSignal;
            }
#endif
            return signals;
        }

        bool setBreakEnabled(bool set = true)
        {
            if (!isOpen())
            {
                setError(NotOpenError, "Serial port is not open");
                return false;
            }
#ifdef _WIN32
            const BOOL ok = set ? SetCommBreak(handle) : ClearCommBreak(handle);
            if (!ok)
            {
                setError(ResourceError, "Failed to change break state");
                return false;
            }
#else
            if (::ioctl(handle, set ? TIOCSBRK : TIOCCBRK) != 0)
            {
                setError(ResourceError, "Failed to change break state");
                return false;
            }
#endif
            breakState = set;
            clearError();
            return true;
        }

        bool isBreakEnabled() const noexcept
        {
            return breakState;
        }

        SerialPortError error() const noexcept
        {
            return lastError;
        }

        String errorString() const
        {
            return lastErrorString;
        }

        void clearError() noexcept
        {
            lastError = NoError;
            lastErrorString.clear();
        }

        void setCancelToken(CancelToken token) noexcept
        {
            cancelTokenState = std::move(token);
        }

        CancelToken cancelToken() const noexcept
        {
            return cancelTokenState;
        }

        bool isCanceled() const noexcept
        {
            return cancelTokenState.isCanceled();
        }

        bool isOpen() const noexcept
        {
            return handle != invalidHandle();
        }

        bool open(StringView name, OpenMode mode = ReadWrite)
        {
            setPortName(name);
            return open(mode);
        }

        bool open(const SerialPortInfo& info, OpenMode mode = ReadWrite)
        {
            setPort(info);
            return open(mode);
        }

        bool open(OpenMode mode = ReadWrite)
        {
            close();
            clearError();
            if (isCanceled())
            {
                setError(UnsupportedOperationError, "Serial port open canceled");
                return false;
            }
            if (port.isEmpty())
            {
                setError(DeviceNotFoundError, "Port name is empty");
                return false;
            }
            if (port.indexOf('\0') != String::npos)
            {
                setError(DeviceNotFoundError, "Port name contains invalid NUL byte");
                return false;
            }
            openModeValue = mode;
            const String devicePath = normalizeDevicePath(port);
#ifdef _WIN32
            DWORD access = 0;
            if ((mode & ReadOnly) != 0)
                access |= GENERIC_READ;
            if ((mode & WriteOnly) != 0)
                access |= GENERIC_WRITE;
            HANDLE h = CreateFileA(devicePath.c_str(), access, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (h == INVALID_HANDLE_VALUE)
            {
                const DWORD err = GetLastError();
                if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND)
                    setError(DeviceNotFoundError, "Serial device not found");
                else if (err == ERROR_ACCESS_DENIED)
                    setError(PermissionError, "Access denied to serial device");
                else
                    setError(OpenError, "Failed to open serial device");
                return false;
            }
            ::SetHandleInformation(h, HANDLE_FLAG_INHERIT, 0);
            handle = h;
#else
            int flags = O_NOCTTY | O_NONBLOCK | O_CLOEXEC;
            if (mode == ReadOnly)
                flags |= O_RDONLY;
            else if (mode == WriteOnly)
                flags |= O_WRONLY;
            else
                flags |= O_RDWR;

            const int fd = ::open(devicePath.c_str(), flags);
            if (fd < 0)
            {
                if (errno == ENOENT)
                    setError(DeviceNotFoundError, "Serial device not found");
                else if (errno == EACCES || errno == EBUSY)
                    setError(PermissionError, "Permission denied or port busy");
                else
                    setError(OpenError, "Failed to open serial device");
                return false;
            }
            handle = fd;
#endif
            if (!applyConfiguration())
            {
                const SerialPortError savedErr = lastError;
                const String savedMsg = lastErrorString;
                close();
                lastError = savedErr;
                lastErrorString = savedMsg;
                return false;
            }
            return true;
        }

        void close() noexcept
        {
            if (handle != invalidHandle())
            {
#ifdef _WIN32
                CloseHandle(handle);
#else
                ::close(handle);
#endif
                handle = invalidHandle();
            }
            dtrState = false;
            rtsState = false;
            breakState = false;
        }

        bool clear(Direction directions = AllDirections)
        {
            if (!isOpen())
            {
                setError(NotOpenError, "Serial port is not open");
                return false;
            }
#ifdef _WIN32
            DWORD flags = 0;
            if ((directions & Input) != 0)
                flags |= PURGE_RXCLEAR | PURGE_RXABORT;
            if ((directions & Output) != 0)
                flags |= PURGE_TXCLEAR | PURGE_TXABORT;
            if (!PurgeComm(handle, flags))
            {
                setError(ResourceError, "PurgeComm failed");
                return false;
            }
#else
            int queueSelector = TCIOFLUSH;
            if (directions == Input)
                queueSelector = TCIFLUSH;
            else if (directions == Output)
                queueSelector = TCOFLUSH;
            if (::tcflush(handle, queueSelector) != 0)
            {
                setError(ResourceError, "tcflush failed");
                return false;
            }
#endif
            clearError();
            return true;
        }

        int64 bytesAvailable() const
        {
            if (!isOpen())
                return 0;
#ifdef _WIN32
            DWORD errors = 0;
            COMSTAT stat{};
            return ClearCommError(handle, &errors, &stat) ? static_cast<int64>(stat.cbInQue) : 0;
#else
            int bytes = 0;
            return (::ioctl(handle, FIONREAD, &bytes) >= 0 && bytes > 0) ? static_cast<int64>(bytes) : 0;
#endif
        }

        bool waitForReadyRead(int msecs = 1000)
        {
            if (isCanceled())
            {
                setError(UnsupportedOperationError, "Serial read canceled");
                return false;
            }
            if (!isOpen())
            {
                setError(NotOpenError, "Serial port is not open");
                return false;
            }
            if ((openModeValue & ReadOnly) == 0)
            {
                setError(UnsupportedOperationError, "Port not opened for reading");
                return false;
            }
            if (bytesAvailable() > 0)
            {
                clearError();
                return true;
            }
#ifdef _WIN32
            ElapsedTimer timer;
            timer.start();
            while (true)
            {
                if (isCanceled())
                {
                    setError(UnsupportedOperationError, "Serial read canceled");
                    return false;
                }
                if (bytesAvailable() > 0)
                {
                    clearError();
                    return true;
                }
                if (msecs == 0 || (msecs > 0 && timer.hasExpired(msecs)))
                {
                    setError(TimeoutError, "Operation timed out");
                    return false;
                }
                Sleep(1);
            }
#else
            struct pollfd pfd
            {
            };

            pfd.fd = handle;
            pfd.events = POLLIN;
            ElapsedTimer timer;
            timer.start();
            while (true)
            {
                if (isCanceled())
                {
                    setError(UnsupportedOperationError, "Serial read canceled");
                    return false;
                }
                int remaining = msecs;
                if (msecs >= 0)
                {
                    const auto elapsed = timer.elapsed();
                    remaining = elapsed >= msecs ? 0 : static_cast<int>(msecs - elapsed);
                }
                const int waitMs = cancelTokenState.isValid()
                                       ? (remaining < 0 ? 15 : std::min(remaining, 15))
                                       : remaining;

                const int ret = ::poll(&pfd, 1, waitMs);
                if (ret > 0)
                {
                    if ((pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0 && (pfd.revents & POLLIN) == 0)
                    {
                        setError(ResourceError, "Serial device disconnected or error");
                        return false;
                    }
                    clearError();
                    return true;
                }
                if (ret == 0)
                {
                    if (isCanceled())
                    {
                        setError(UnsupportedOperationError, "Serial read canceled");
                        return false;
                    }
                    if (cancelTokenState.isValid() && (msecs < 0 || timer.elapsed() < msecs))
                        continue;
                    setError(TimeoutError, "Operation timed out");
                    return false;
                }
                if (errno == EINTR)
                    continue;
                setError(ReadError, "poll() failed while waiting for data");
                return false;
            }
#endif
        }

        bool waitForBytesWritten(int msecs = 1000)
        {
            if (isCanceled())
            {
                setError(UnsupportedOperationError, "Serial write canceled");
                return false;
            }
            if (!isOpen())
            {
                setError(NotOpenError, "Serial port is not open");
                return false;
            }
            if ((openModeValue & WriteOnly) == 0)
            {
                setError(UnsupportedOperationError, "Port not opened for writing");
                return false;
            }
#ifdef _WIN32
            (void)msecs;
            if (!FlushFileBuffers(handle))
            {
                setError(WriteError, "FlushFileBuffers failed");
                return false;
            }
            clearError();
            return true;
#else
            struct pollfd pfd
            {
            };

            pfd.fd = handle;
            pfd.events = POLLOUT;
            ElapsedTimer timer;
            timer.start();
            while (true)
            {
                if (isCanceled())
                {
                    setError(UnsupportedOperationError, "Serial write canceled");
                    return false;
                }
                int remaining = msecs;
                if (msecs >= 0)
                {
                    const auto elapsed = timer.elapsed();
                    remaining = elapsed >= msecs ? 0 : static_cast<int>(msecs - elapsed);
                }
                const int waitMs = cancelTokenState.isValid()
                                       ? (remaining < 0 ? 15 : std::min(remaining, 15))
                                       : remaining;

                const int ret = ::poll(&pfd, 1, waitMs);
                if (ret > 0)
                {
                    ::tcdrain(handle);
                    clearError();
                    return true;
                }
                if (ret == 0)
                {
                    if (isCanceled())
                    {
                        setError(UnsupportedOperationError, "Serial write canceled");
                        return false;
                    }
                    if (cancelTokenState.isValid() && (msecs < 0 || timer.elapsed() < msecs))
                        continue;
                    setError(TimeoutError, "Write wait timed out");
                    return false;
                }
                if (errno == EINTR)
                    continue;
                setError(WriteError, "poll() failed while waiting to write");
                return false;
            }
#endif
        }

        int64 write(const void* data, sizetype size)
        {
            if (!isOpen())
            {
                setError(NotOpenError, "Serial port is not open");
                return -1;
            }
            if ((openModeValue & WriteOnly) == 0)
            {
                setError(UnsupportedOperationError, "Port not opened for writing");
                return -1;
            }
            if (!data || size == 0)
            {
                clearError();
                return 0;
            }
#ifdef _WIN32
            DWORD written = 0;
            if (!WriteFile(handle, data, static_cast<DWORD>(size), &written, nullptr))
            {
                setError(WriteError, "WriteFile failed");
                return -1;
            }
            clearError();
            return static_cast<int64>(written);
#else
            const ssize_t written = ::write(handle, data, size);
            if (written < 0)
            {
                if (errno == EAGAIN || errno == EWOULDBLOCK)
                {
                    setError(TimeoutError, "Write would block");
                    return 0;
                }
                setError(WriteError, "write() failed on serial port");
                return -1;
            }
            clearError();
            return static_cast<int64>(written);
#endif
        }

        int64 write(const char* text)
        {
            return text ? write(StringView(text)) : 0;
        }

        int64 write(ByteArrayView data)
        {
            return write(data.data(), data.size());
        }

        int64 write(StringView text)
        {
            return write(text.data(), text.size());
        }

        int64 writeLine(StringView line = {})
        {
            String payload(line);
            payload.append('\n');
            return write(payload.data(), payload.size());
        }

        ByteArray read(sizetype maxSize, int timeoutMs = 0)
        {
            ByteArray result;
            if (!isOpen())
            {
                setError(NotOpenError, "Serial port is not open");
                return result;
            }
            if ((openModeValue & ReadOnly) == 0)
            {
                setError(UnsupportedOperationError, "Port not opened for reading");
                return result;
            }
            if (maxSize == 0)
            {
                clearError();
                return result;
            }

            if (timeoutMs > 0 && bytesAvailable() == 0)
            {
                if (!waitForReadyRead(timeoutMs))
                    return result;
            }

            const std::size_t cappedAlloc = std::min<std::size_t>(maxSize, 65536u);
            result.resizeUninitialized(cappedAlloc);
#ifdef _WIN32
            DWORD bytesRead = 0;
            if (!ReadFile(handle, result.data(), static_cast<DWORD>(cappedAlloc), &bytesRead, nullptr))
            {
                result.clear();
                setError(ReadError, "ReadFile failed");
                return result;
            }
            if (bytesRead == 0)
            {
                result.clear();
                setError(TimeoutError, "No data available");
                return result;
            }
            clearError();
            result.resizeUninitialized(static_cast<sizetype>(bytesRead));
            return result;
#else
            const ssize_t bytesRead = ::read(handle, result.data(), cappedAlloc);
            if (bytesRead < 0)
            {
                result.clear();
                if (errno == EAGAIN || errno == EWOULDBLOCK)
                {
                    setError(TimeoutError, "No data available");
                    return result;
                }
                setError(ReadError, "read() failed on serial port");
                return result;
            }
            if (bytesRead == 0)
            {
                result.clear();
                setError(ResourceError, "End of stream or device disconnected");
                return result;
            }
            clearError();
            result.resizeUninitialized(static_cast<sizetype>(bytesRead));
            return result;
#endif
        }

        ByteArray readAll(int initialTimeoutMs = 0)
        {
            ByteArray result;
            if (!isOpen())
            {
                setError(NotOpenError, "Serial port is not open");
                return result;
            }
            if (initialTimeoutMs > 0 && bytesAvailable() == 0)
            {
                if (!waitForReadyRead(initialTimeoutMs))
                    return result;
            }
            while (true)
            {
                const int64 avail = bytesAvailable();
                ByteArray chunk = read(avail > 0 ? static_cast<sizetype>(avail) : 256, 0);
                if (chunk.isEmpty())
                    break;
                result.append(chunk);
                if (bytesAvailable() == 0)
                    break;
            }
            if (!result.isEmpty())
                clearError();
            return result;
        }

        ByteArray readExact(sizetype expectedBytes, int totalTimeoutMs = 1000, int interByteTimeoutMs = 50)
        {
            ByteArray result;
            if (!isOpen())
            {
                setError(NotOpenError, "Serial port is not open");
                return result;
            }
            if (expectedBytes == 0)
            {
                clearError();
                return result;
            }

            result.reserve(expectedBytes);
            ElapsedTimer timer;
            timer.start();

            while (result.size() < expectedBytes)
            {
                const auto elapsed = timer.elapsed();
                if (totalTimeoutMs >= 0 && elapsed >= totalTimeoutMs)
                {
                    setError(TimeoutError, "Timed out waiting for expected byte count");
                    return result;
                }
                int stepTimeout = totalTimeoutMs < 0 ? -1 : static_cast<int>(totalTimeoutMs - elapsed);
                if (!result.isEmpty() && interByteTimeoutMs >= 0 &&
                    (stepTimeout < 0 || interByteTimeoutMs < stepTimeout))
                    stepTimeout = interByteTimeoutMs;

                if (!waitForReadyRead(stepTimeout))
                    return result;

                ByteArray chunk = read(expectedBytes - result.size(), 0);
                if (chunk.isEmpty())
                    return result;
                result.append(chunk);
            }
            clearError();
            return result;
        }

        ByteArray readLine(sizetype maxSize = 4096, int timeoutMs = 1000)
        {
            ByteArray line;
            if (!isOpen())
            {
                setError(NotOpenError, "Serial port is not open");
                return line;
            }

            ElapsedTimer timer;
            timer.start();
            while (line.size() < maxSize)
            {
                int remaining = timeoutMs;
                if (timeoutMs >= 0)
                {
                    const auto elapsed = timer.elapsed();
                    if (elapsed >= timeoutMs)
                    {
                        setError(TimeoutError, "Timed out waiting for line ending");
                        return line;
                    }
                    remaining = static_cast<int>(timeoutMs - elapsed);
                }
                if (!waitForReadyRead(remaining))
                    return line;
                ByteArray ch = read(1, 0);
                if (ch.isEmpty())
                    return line;
                line.append(ch);
                if (ch.size() == 1 && *ch.constData() == static_cast<ByteArray::value_type>('\n'))
                {
                    clearError();
                    return line;
                }
            }
            clearError();
            return line;
        }

        ByteArray transact(
            ByteArrayView request,
            int responseTimeoutMs = 1000,
            int interByteTimeoutMs = 20,
            bool flushInputBeforeSend = true
        )
        {
            if (!isOpen())
            {
                setError(NotOpenError, "Serial port is not open");
                return {};
            }
            if (flushInputBeforeSend)
                clear(Input);
            if (write(request) < 0)
                return {};
            if (!waitForReadyRead(responseTimeoutMs))
                return {};

            ByteArray response = readAll(0);
            while (interByteTimeoutMs > 0 && waitForReadyRead(interByteTimeoutMs))
            {
                ByteArray more = readAll(0);
                if (more.isEmpty())
                    break;
                response.append(more);
            }
            clearError();
            return response;
        }

    private:
#ifdef _WIN32
        using NativeHandle = HANDLE;

        static NativeHandle invalidHandle() noexcept
        {
            return INVALID_HANDLE_VALUE;
        }
#else
        using NativeHandle = int;

        static constexpr NativeHandle invalidHandle() noexcept
        {
            return -1;
        }
#endif

        static String normalizeDevicePath(StringView raw)
        {
#ifdef _WIN32
            if (!raw.startsWith("\\\\.\\") && (raw.startsWith("COM") || raw.startsWith("com")))
                return "\\\\.\\" + String(raw);
            return String(raw);
#else
            if (raw.indexOf('/') == StringView::npos)
                return "/dev/" + String(raw);
            return String(raw);
#endif
        }

        void setError(SerialPortError err, const char* message)
        {
            lastError = err;
            lastErrorString = String(message);
        }

        bool applyConfiguration()
        {
#ifdef _WIN32
            DCB dcb{};
            dcb.DCBlength = sizeof(DCB);
            if (!GetCommState(handle, &dcb))
            {
                setError(UnsupportedOperationError, "GetCommState failed");
                return false;
            }

            dcb.BaudRate = static_cast<DWORD>(baud);
            dcb.ByteSize = static_cast<BYTE>(dataBitsValue);
            dcb.fBinary = TRUE;

            switch (parityValue)
            {
                case NoParity:
                    dcb.fParity = FALSE;
                    dcb.Parity = NOPARITY;
                    break;
                case EvenParity:
                    dcb.fParity = TRUE;
                    dcb.Parity = EVENPARITY;
                    break;
                case OddParity:
                    dcb.fParity = TRUE;
                    dcb.Parity = ODDPARITY;
                    break;
                case SpaceParity:
                    dcb.fParity = TRUE;
                    dcb.Parity = SPACEPARITY;
                    break;
                case MarkParity:
                    dcb.fParity = TRUE;
                    dcb.Parity = MARKPARITY;
                    break;
            }
            switch (stopBitsValue)
            {
                case OneStop: dcb.StopBits = ONESTOPBIT; break;
                case OneAndHalfStop: dcb.StopBits = ONE5STOPBITS; break;
                case TwoStop: dcb.StopBits = TWOSTOPBITS; break;
            }

            dcb.fOutxCtsFlow = (flowControlValue == HardwareControl) ? TRUE : FALSE;
            dcb.fRtsControl = (flowControlValue == HardwareControl) ? RTS_CONTROL_HANDSHAKE : RTS_CONTROL_ENABLE;
            dcb.fOutX = (flowControlValue == SoftwareControl) ? TRUE : FALSE;
            dcb.fInX = (flowControlValue == SoftwareControl) ? TRUE : FALSE;

            if (!SetCommState(handle, &dcb))
            {
                setError(UnsupportedOperationError, "SetCommState failed");
                return false;
            }

            COMMTIMEOUTS timeouts{};
            timeouts.ReadIntervalTimeout = MAXDWORD;
            timeouts.ReadTotalTimeoutMultiplier = 0;
            timeouts.ReadTotalTimeoutConstant = 0;
            timeouts.WriteTotalTimeoutMultiplier = 0;
            timeouts.WriteTotalTimeoutConstant = 1000;

            if (!SetCommTimeouts(handle, &timeouts))
            {
                setError(UnsupportedOperationError, "SetCommTimeouts failed");
                return false;
            }
            clearError();
            return true;
#else
            struct termios tty
            {
            };

            if (::tcgetattr(handle, &tty) != 0)
            {
                setError(UnsupportedOperationError, "tcgetattr failed");
                return false;
            }

            ::cfmakeraw(&tty);
            tty.c_cflag |= (CLOCAL | CREAD);
            tty.c_cflag &= ~CSIZE;
            switch (dataBitsValue)
            {
                case Data5: tty.c_cflag |= CS5; break;
                case Data6: tty.c_cflag |= CS6; break;
                case Data7: tty.c_cflag |= CS7; break;
                case Data8: tty.c_cflag |= CS8; break;
            }

            tty.c_cflag &= ~(PARENB | PARODD);
            tty.c_iflag &= ~(INPCK | ISTRIP);
            if (parityValue == EvenParity)
            {
                tty.c_cflag |= PARENB;
                tty.c_iflag |= INPCK;
            }
            else if (parityValue == OddParity)
            {
                tty.c_cflag |= (PARENB | PARODD);
                tty.c_iflag |= INPCK;
            }

            if (stopBitsValue == TwoStop)
                tty.c_cflag |= CSTOPB;
            else
                tty.c_cflag &= ~CSTOPB;

#ifdef CRTSCTS
            if (flowControlValue == HardwareControl)
                tty.c_cflag |= CRTSCTS;
            else
                tty.c_cflag &= ~CRTSCTS;
#endif
            if (flowControlValue == SoftwareControl)
                tty.c_iflag |= (IXON | IXOFF);
            else
                tty.c_iflag &= ~(IXON | IXOFF | IXANY);

            tty.c_cc[VMIN] = 0;
            tty.c_cc[VTIME] = 0;

            const speed_t speed = mapBaudRate(baud);
            if (speed != B0)
            {
                ::cfsetispeed(&tty, speed);
                ::cfsetospeed(&tty, speed);
                if (::tcsetattr(handle, TCSANOW, &tty) != 0)
                {
                    setError(UnsupportedOperationError, "tcsetattr failed");
                    return false;
                }
            }
            else
            {
                if (baud == 0)
                {
                    setError(UnsupportedOperationError, "Invalid baud rate 0");
                    return false;
                }
                if (::tcsetattr(handle, TCSANOW, &tty) != 0)
                {
                    setError(UnsupportedOperationError, "tcsetattr failed");
                    return false;
                }
                if (!applyCustomBaudRate(baud))
                {
                    setError(UnsupportedOperationError, "Unsupported custom baud rate");
                    return false;
                }
            }

            clearError();
            return true;
#endif
        }

#ifndef _WIN32
        bool applyCustomBaudRate(uint32 customBaud) noexcept
        {
#ifdef __APPLE__
            speed_t speed = static_cast<speed_t>(customBaud);
            return ::ioctl(handle, IOSSIOSPEED, &speed) == 0;
#elif defined(__linux__)
            // Minimal Linux termios2 ABI layout for TCGETS2 / TCSETS2 + BOTHER
            struct LinuxTermios2
            {
                unsigned int c_iflag;
                unsigned int c_oflag;
                unsigned int c_cflag;
                unsigned int c_lflag;
                unsigned char c_line;
                Array<unsigned char, 19> c_cc;
                unsigned int c_ispeed;
                unsigned int c_ospeed;
            };

            constexpr unsigned int kBother = 0010000;
            constexpr unsigned int kCbaud = 0010017;
            constexpr unsigned long kTcgets2 = _IOR('T', 0x2A, LinuxTermios2);
            constexpr unsigned long kTcsets2 = _IOW('T', 0x2B, LinuxTermios2);

            LinuxTermios2 tio{};
            if (::ioctl(handle, kTcgets2, &tio) != 0)
                return false;

            tio.c_cflag &= ~kCbaud;
            tio.c_cflag |= kBother;
            tio.c_ispeed = customBaud;
            tio.c_ospeed = customBaud;

            return ::ioctl(handle, kTcsets2, &tio) == 0;
#else
            (void)customBaud;
            return false;
#endif
        }
#endif

#ifndef _WIN32
        static speed_t mapBaudRate(uint32 baudRate) noexcept
        {
            switch (baudRate)
            {
                case 1200: return B1200;
                case 2400: return B2400;
                case 4800: return B4800;
                case 9600: return B9600;
                case 19200: return B19200;
                case 38400: return B38400;
                case 57600: return B57600;
                case 115200: return B115200;
#ifdef B230400
                case 230400: return B230400;
#endif
#ifdef B460800
                case 460800: return B460800;
#endif
#ifdef B921600
                case 921600: return B921600;
#endif
                default: return B0;
            }
        }
#endif

        String port;
        uint32 baud = Baud9600;
        DataBits dataBitsValue = Data8;
        Parity parityValue = NoParity;
        StopBits stopBitsValue = OneStop;
        FlowControl flowControlValue = NoFlowControl;
        OpenMode openModeValue = ReadWrite;
        bool dtrState = false;
        bool rtsState = false;
        bool breakState = false;
        SerialPortError lastError = NoError;
        String lastErrorString;
        CancelToken cancelTokenState = CancelToken::none();
        NativeHandle handle = invalidHandle();
    };

    struct BaudRate
    {
        uint32 value = 115200;

        explicit constexpr BaudRate(uint32 rate) noexcept : value(rate) {}
    };

    struct SerialMode
    {
        SerialPort::OpenMode mode = SerialPort::ReadWrite;

        explicit constexpr SerialMode(SerialPort::OpenMode m) noexcept : mode(m) {}
    };

    namespace SerialDetail
    {
        struct OpenSerialOptions
        {
            SerialPort::OpenMode mode = SerialPort::ReadWrite;
            uint32 baudRate = 115200;
            SerialPort::DataBits dataBits = SerialPort::Data8;
            SerialPort::Parity parity = SerialPort::NoParity;
            SerialPort::StopBits stopBits = SerialPort::OneStop;
            SerialPort::FlowControl flowControl = SerialPort::NoFlowControl;
            bool hasDtr = false;
            bool dtr = false;
            bool hasRts = false;
            bool rts = false;
            bool hasLineTimeout = false;
            int lineTimeoutMs = 3000;
            CancelToken cancelToken = CancelToken::none();
        };

        inline void applySerialOption(OpenSerialOptions& opts, BaudRate b) noexcept
        {
            opts.baudRate = b.value;
        }

        inline void applySerialOption(OpenSerialOptions& opts, SerialPort::DataBits d) noexcept
        {
            opts.dataBits = d;
        }

        inline void applySerialOption(OpenSerialOptions& opts, SerialPort::Parity p) noexcept
        {
            opts.parity = p;
        }

        inline void applySerialOption(OpenSerialOptions& opts, SerialPort::StopBits s) noexcept
        {
            opts.stopBits = s;
        }

        inline void applySerialOption(OpenSerialOptions& opts, SerialPort::FlowControl f) noexcept
        {
            opts.flowControl = f;
        }

        inline void applySerialOption(OpenSerialOptions& opts, SerialPort::OpenMode m) noexcept
        {
            opts.mode = m;
        }

        inline void applySerialOption(OpenSerialOptions& opts, SerialMode m) noexcept
        {
            opts.mode = m.mode;
        }

        inline void applySerialOption(OpenSerialOptions& opts, CancelToken token) noexcept
        {
            opts.cancelToken = std::move(token);
        }

        inline void applySerialOption(OpenSerialOptions& opts, LineTimeout timeout) noexcept
        {
            opts.hasLineTimeout = true;
            opts.lineTimeoutMs = timeout.milliseconds;
        }
    } // namespace SerialDetail

    template <typename... Opts> inline SerialPort OpenSerial(StringView portName, Opts&&... opts)
    {
        SerialDetail::OpenSerialOptions parsed;
        (SerialDetail::applySerialOption(parsed, std::forward<Opts>(opts)), ...);

        SerialPort port(portName);
        if (parsed.cancelToken.isValid())
            port.setCancelToken(parsed.cancelToken);
        port.setBaudRate(parsed.baudRate);
        port.setDataBits(parsed.dataBits);
        port.setParity(parsed.parity);
        port.setStopBits(parsed.stopBits);
        port.setFlowControl(parsed.flowControl);
        port.open(parsed.mode);
        return port;
    }

    template <typename... Opts> inline SerialPort OpenSerial(const SerialPortInfo& info, Opts&&... opts)
    {
        return OpenSerial(
            info.systemLocation().isEmpty() ? info.portName() : info.systemLocation(), std::forward<Opts>(opts)...
        );
    }

    inline TextStream SerialPort::openStream(StringView name, int baudRate, OpenMode mode)
    {
        auto owned = std::make_shared<SerialPort>(name);
        owned->setBaudRate(baudRate);
        if (!owned->open(mode))
            return {};
        return TextStream::fromOwnedDevice(std::move(owned));
    }

    inline TextStream SerialPort::openStream(const SerialPortInfo& info, int baudRate, OpenMode mode)
    {
        auto owned = std::make_shared<SerialPort>(info);
        owned->setBaudRate(baudRate);
        if (!owned->open(mode))
            return {};
        return TextStream::fromOwnedDevice(std::move(owned));
    }

    template <typename... Opts>
        requires(sizeof...(Opts) > 0 && (!std::is_integral_v<std::remove_cvref_t<Opts>> && ...))
    inline TextStream SerialPort::openStream(StringView name, Opts&&... opts)
    {
        SerialDetail::OpenSerialOptions parsed;
        (SerialDetail::applySerialOption(parsed, std::forward<Opts>(opts)), ...);

        auto owned = std::make_shared<SerialPort>(name);
        if (parsed.cancelToken.isValid())
            owned->setCancelToken(parsed.cancelToken);
        owned->setBaudRate(parsed.baudRate);
        owned->setDataBits(parsed.dataBits);
        owned->setParity(parsed.parity);
        owned->setStopBits(parsed.stopBits);
        owned->setFlowControl(parsed.flowControl);
        if (!owned->open(parsed.mode))
            return {};

        const CancelToken streamToken = parsed.cancelToken;
        TextStream stream = TextStream::fromOwnedDevice(std::move(owned));
        if (parsed.hasLineTimeout)
            stream.setLineTimeout(parsed.lineTimeoutMs);
        if (streamToken.isValid())
            stream.setCancelToken(streamToken);
        return stream;
    }

    template <typename... Opts>
        requires(sizeof...(Opts) > 0 && (!std::is_integral_v<std::remove_cvref_t<Opts>> && ...))
    inline TextStream SerialPort::openStream(const SerialPortInfo& info, Opts&&... opts)
    {
        return openStream(
            info.systemLocation().isEmpty() ? info.portName() : info.systemLocation(), std::forward<Opts>(opts)...
        );
    }
} // namespace Kite
