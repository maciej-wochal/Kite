// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "Environment.h"
#include "String.h"
#include "TextStream.h"
#include "Thread.h"
#include "Timer.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <utility>

#ifdef _WIN32
#include <string>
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
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace Kite
{
    /// @brief Cross-platform child process runner with pipe redirection, streaming callbacks, and CancelToken.
    ///
    /// @code
    /// auto res = Run("git", Args{"status", "--short"}, Timeout{3000});
    /// if (res.ok())
    ///     println("{}", res.outputText());
    /// @endcode
    class Process
    {
    public:
        enum ProcessState
        {
            NotRunning = 0,
            Starting,
            Running
        };

        enum ExitStatus
        {
            NormalExit = 0,
            CrashExit
        };

        enum ProcessChannelMode
        {
            SeparateChannels = 0,
            MergedChannels
        };

        using OutputCallback = std::function<void(ByteArrayView)>;

        Process() = default;
        Process(const Process&) = delete;
        Process& operator=(const Process&) = delete;

        ~Process()
        {
            if (state() != NotRunning)
            {
                kill();
                waitForFinished(1000);
            }
            stopPumpThread();
            MutexLocker lock(m_ioMutex);
            cleanupHandles();
        }

        void setProgram(StringView program)
        {
            programName = String(program);
        }

        String program() const
        {
            return programName;
        }

        void setArguments(const StringList& arguments)
        {
            programArgs = arguments;
        }

        StringList arguments() const
        {
            return programArgs;
        }

        void setWorkingDirectory(StringView dir)
        {
            workDir = String(dir);
        }

        String workingDirectory() const
        {
            return workDir;
        }

        void setEnvironment(const Map<String, String>& env)
        {
            customEnv = env;
            hasCustomEnv = true;
        }

        void clearEnvironment()
        {
            customEnv.clear();
            hasCustomEnv = false;
        }

        void setProcessChannelMode(ProcessChannelMode mode) noexcept
        {
            channelMode = mode;
        }

        ProcessChannelMode processChannelMode() const noexcept
        {
            return channelMode;
        }

        void setStandardOutputProcess(Process* destination) noexcept
        {
            MutexLocker lock(m_ioMutex);
            m_stdOutTarget = (destination == this) ? nullptr : destination;
        }

        void pipeTo(Process& destination) noexcept
        {
            setStandardOutputProcess(&destination);
        }

        Process* standardOutputProcess() const noexcept
        {
            MutexLocker lock(m_ioMutex);
            return m_stdOutTarget;
        }

        void setStandardInputFile(StringView fileName)
        {
            stdInFile = String(fileName);
        }

        String standardInputFile() const
        {
            return stdInFile;
        }

        void setStandardOutputFile(StringView fileName, bool append = false)
        {
            stdOutFile = String(fileName);
            stdOutAppend = append;
        }

        String standardOutputFile() const
        {
            return stdOutFile;
        }

        bool isStandardOutputFileAppended() const noexcept
        {
            return stdOutAppend;
        }

        void setStandardErrorFile(StringView fileName, bool append = false)
        {
            stdErrFile = String(fileName);
            stdErrAppend = append;
        }

        String standardErrorFile() const
        {
            return stdErrFile;
        }

        bool isStandardErrorFileAppended() const noexcept
        {
            return stdErrAppend;
        }

        void onReadyReadStandardOutput(OutputCallback callback)
        {
            MutexLocker lock(m_ioMutex);
            m_onReadyReadStdOut = std::move(callback);
        }

        void onReadyReadStandardError(OutputCallback callback)
        {
            MutexLocker lock(m_ioMutex);
            m_onReadyReadStdErr = std::move(callback);
        }

        void setMaxOutputBufferSize(std::size_t maxBytes) noexcept
        {
            maxOutputBufferBytes = maxBytes;
        }

        std::size_t maxOutputBufferSize() const noexcept
        {
            return maxOutputBufferBytes;
        }

        void setCancelToken(CancelToken token) noexcept
        {
            cancelTok = std::move(token);
        }

        CancelToken cancelToken() const noexcept
        {
            return cancelTok;
        }

        bool isCanceled() const noexcept
        {
            return wasCanceled || cancelTok.isCanceled();
        }

        ProcessState state() const
        {
            const_cast<Process*>(this)->pollProcess(0);
            MutexLocker lock(m_ioMutex);
            return currentState;
        }

        int exitCode() const noexcept
        {
            MutexLocker lock(m_ioMutex);
            return lastExitCode;
        }

        ExitStatus exitStatus() const noexcept
        {
            MutexLocker lock(m_ioMutex);
            return lastExitStatus;
        }

        int64 processId() const noexcept
        {
            MutexLocker lock(m_ioMutex);
            return pid;
        }

        String errorString() const
        {
            MutexLocker lock(m_ioMutex);
            return lastErr;
        }

        bool start(String program, const StringList& arguments = {})
        {
            setProgram(std::move(program));
            setArguments(arguments);
            return start();
        }

        static TextStream startStream(String program, const StringList& arguments = {},
                                      ProcessChannelMode mode = SeparateChannels);

        bool start()
        {
            if (state() != NotRunning)
            {
                MutexLocker lock(m_ioMutex);
                lastErr = "Process is already running";
                return false;
            }

            stopPumpThread();
            {
                MutexLocker lock(m_ioMutex);
                cleanupHandles();
                stdoutBuf.clear();
                stderrBuf.clear();
                m_stdOutClosed = false;
                lastErr.clear();
                lastExitCode = 0;
                lastExitStatus = NormalExit;
                pid = 0;
            }

            if (programName.isEmpty())
            {
                MutexLocker lock(m_ioMutex);
                lastErr = "Program name is empty";
                return false;
            }
            if (!validateProcessInputs(programName, programArgs, workDir, hasCustomEnv ? &customEnv : nullptr) ||
                hasNulByte(stdInFile) || hasNulByte(stdOutFile) || hasNulByte(stdErrFile))
            {
                MutexLocker lock(m_ioMutex);
                lastErr = "Process arguments, redirection paths, or environment contain invalid NUL bytes";
                return false;
            }

            {
                MutexLocker lock(m_ioMutex);
                currentState = Starting;
            }

#ifdef _WIN32
            const bool ok = startWin32();
#else
            const bool ok = startPosix();
#endif
            if (ok)
                startPumpThreadIfNeeded();
            return ok;
        }

        bool waitForStarted(int msecs = 30000)
        {
            const auto snapshotState = [this]() noexcept {
                MutexLocker lock(m_ioMutex);
                return currentState;
            };
            ProcessState st = snapshotState();
            if (st == Running)
                return true;
            if (st == NotRunning)
                return false;

            ElapsedTimer timer;
            timer.start();
            while ((st = snapshotState()) == Starting)
            {
                pollProcess(10);
                st = snapshotState();
                if (st == Running)
                    return true;
                if (st == NotRunning)
                    return false;
                if (msecs >= 0 && timer.hasExpired(msecs))
                {
                    MutexLocker lock(m_ioMutex);
                    lastErr = "Timed out waiting for process to start";
                    return false;
                }
            }
            return st == Running;
        }

        bool waitForFinished(int msecs = 30000)
        {
            if (state() == NotRunning)
            {
                stopPumpThread();
                return true;
            }

            ElapsedTimer timer;
            timer.start();
            while (state() != NotRunning)
            {
                if (cancelTok.isCanceled())
                {
                    wasCanceled = true;
                    {
                        MutexLocker lock(m_ioMutex);
                        lastErr = "Process canceled";
                    }
                    kill();
                    ElapsedTimer killTimer;
                    killTimer.start();
                    while (state() != NotRunning && killTimer.elapsed() < 2000)
                        pollProcess(10);
                    stopPumpThread();
                    return false;
                }
                int slice = 20;
                if (msecs >= 0)
                {
                    const auto rem = static_cast<int64>(msecs) - timer.elapsed();
                    if (rem <= 0)
                    {
                        pollProcess(0);
                        if (state() == NotRunning)
                        {
                            stopPumpThread();
                            return true;
                        }
                        MutexLocker lock(m_ioMutex);
                        lastErr = "Timed out waiting for process to finish";
                        return false;
                    }
                    slice = static_cast<int>(rem < 20 ? rem : 20);
                }
                pollProcess(slice);
            }
            stopPumpThread();
            return true;
        }

        int64 write(ByteArrayView data)
        {
            return write(data.data(), data.size());
        }

        int64 write(const ByteArray& data)
        {
            return write(data.view());
        }

        int64 writeBytes(ByteArrayView data)
        {
            return write(data);
        }

        int64 write(StringView text)
        {
            return write(text.data(), text.size());
        }

        int64 write(const String& text)
        {
            return write(text.view());
        }

        int64 write(const char* text)
        {
            return write(StringView(text));
        }

        int64 writeLine(StringView line = {})
        {
            String payload(line);
            payload.append('\n');
            return write(payload.data(), payload.size());
        }

        int64 write(const void* data, sizetype size)
        {
            if (!data || size == 0)
                return 0;

            MutexLocker lock(m_ioMutex);
#ifdef _WIN32
            if (!stdinWriteHandle)
                return -1;
            DWORD written = 0;
            if (!::WriteFile(stdinWriteHandle, data, static_cast<DWORD>(size), &written, nullptr))
            {
                lastErr = "Failed to write to process stdin";
                return -1;
            }
            return static_cast<int64>(written);
#else
            if (stdinFd < 0)
                return -1;
            const auto* ptr = static_cast<const char*>(data);
            std::size_t total = 0;
            while (total < size)
            {
                const ssize_t n = ::write(stdinFd, ptr + total, size - total);
                if (n < 0)
                {
                    if (errno == EINTR)
                        continue;
                    lastErr = std::strerror(errno);
                    return total > 0 ? static_cast<int64>(total) : -1;
                }
                total += static_cast<std::size_t>(n);
            }
            return static_cast<int64>(total);
#endif
        }

        void closeWriteChannel()
        {
            MutexLocker lock(m_ioMutex);
#ifdef _WIN32
            if (stdinWriteHandle)
            {
                ::CloseHandle(stdinWriteHandle);
                stdinWriteHandle = nullptr;
            }
#else
            if (stdinFd >= 0)
            {
                ::close(stdinFd);
                stdinFd = -1;
            }
#endif
        }

        ByteArray readAllStandardOutput()
        {
            pollProcess(0);
            MutexLocker lock(m_ioMutex);
            ByteArray out = std::move(stdoutBuf);
            stdoutBuf.clear();
            return out;
        }

        ByteArray readAllStandardError()
        {
            pollProcess(0);
            MutexLocker lock(m_ioMutex);
            ByteArray err = std::move(stderrBuf);
            stderrBuf.clear();
            return err;
        }

        void terminate()
        {
            if (state() == NotRunning)
                return;
            MutexLocker lock(m_ioMutex);
#ifdef _WIN32
            if (processHandle)
                ::TerminateProcess(processHandle, 1);
#else
            if (pid > 0)
                ::kill(static_cast<pid_t>(pid), SIGTERM);
#endif
        }

        void kill()
        {
            if (state() == NotRunning)
                return;
            MutexLocker lock(m_ioMutex);
#ifdef _WIN32
            if (processHandle)
            {
                if (!::TerminateProcess(processHandle, 9) && jobHandle)
                    ::TerminateJobObject(jobHandle, 9);
            }
            else if (jobHandle)
            {
                ::TerminateJobObject(jobHandle, 9);
            }
#else
            if (pid > 0)
                ::kill(static_cast<pid_t>(pid), SIGKILL);
#endif
        }

        bool killProcessTree()
        {
            if (state() == NotRunning)
                return false;
            MutexLocker lock(m_ioMutex);
#ifdef _WIN32
            if (jobHandle)
                return ::TerminateJobObject(jobHandle, 9) != FALSE;
            if (processHandle)
                return ::TerminateProcess(processHandle, 9) != FALSE;
            return false;
#else
            if (pid <= 0)
                return false;
            const pid_t targetPid = static_cast<pid_t>(pid);
            if (::killpg(targetPid, SIGKILL) == 0)
                return true;
            return ::kill(targetPid, SIGKILL) == 0;
#endif
        }

        static String nullDevice()
        {
#ifdef _WIN32
            return String("NUL");
#else
            return String("/dev/null");
#endif
        }

        static StringList splitCommand(StringView command)
        {
            StringList args;
            String current;
            bool inToken = false;
            char quote = '\0';

            const auto isSpace = [](char ch) noexcept {
                return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\v' || ch == '\f';
            };

            const sizetype len = command.size();
            for (sizetype i = 0; i < len; ++i)
            {
                const char ch = command[i];
                if (quote != '\0')
                {
                    if (ch == quote)
                    {
                        quote = '\0';
                    }
                    else if (quote == '"' && ch == '\\' && i + 1 < len)
                    {
                        const char next = command[i + 1];
                        if (next == '"' || next == '\\' || next == '$' || next == '`')
                        {
                            current.append(next);
                            ++i;
                        }
                        else
                        {
                            current.append(ch);
                        }
                    }
                    else
                    {
                        current.append(ch);
                    }
                }
                else
                {
                    if (isSpace(ch))
                    {
                        if (inToken)
                        {
                            args.append(std::move(current));
                            current.clear();
                            inToken = false;
                        }
                    }
                    else if (ch == '\'' || ch == '"')
                    {
                        quote = ch;
                        inToken = true;
                    }
                    else if (ch == '\\')
                    {
                        inToken = true;
                        if (i + 1 < len)
                        {
                            current.append(command[++i]);
                        }
                        else
                        {
                            current.append('\\');
                        }
                    }
                    else
                    {
                        current.append(ch);
                        inToken = true;
                    }
                }
            }

            if (inToken)
                args.append(std::move(current));

            return args;
        }

        static int execute(String program, const StringList& arguments = {}, int timeoutMs = 30000)
        {
            Process proc;
            if (!proc.start(std::move(program), arguments))
                return -2;
            if (!proc.waitForFinished(timeoutMs))
            {
                proc.kill();
                proc.waitForFinished(1000);
                return -1;
            }
            return proc.exitCode();
        }

        static bool
        startDetached(StringView program, const StringList& arguments = {}, StringView workingDir = {})
        {
            if (program.isEmpty() || !validateProcessInputs(program, arguments, workingDir, nullptr))
                return false;

#ifdef _WIN32
            const std::wstring cmdLine = buildWin32CommandLine(program, arguments);
            List<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
            cmdBuf.append(L'\0');

            STARTUPINFOW si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};

            const std::wstring wDir = utf8ToWide(workingDir);
            const BOOL ok = ::CreateProcessW(
                nullptr,
                cmdBuf.data(),
                nullptr,
                nullptr,
                FALSE,
                CREATE_NEW_PROCESS_GROUP | DETACHED_PROCESS,
                nullptr,
                workingDir.isEmpty() ? nullptr : wDir.c_str(),
                &si,
                &pi
            );

            if (!ok)
                return false;

            ::CloseHandle(pi.hThread);
            ::CloseHandle(pi.hProcess);
            return true;
#else
            const String workDirStr(workingDir);
            const pid_t child = ::fork();
            if (child < 0)
                return false;
            if (child == 0)
            {
                ::setsid();
                const pid_t grandChild = ::fork();
                if (grandChild != 0)
                    ::_exit(grandChild < 0 ? 127 : 0);

                if (!workDirStr.isEmpty())
                {
                    if (::chdir(workDirStr.c_str()) != 0)
                        ::_exit(127);
                }
                const int devNull = ::open("/dev/null", O_RDWR);
                if (devNull >= 0)
                {
                    ::dup2(devNull, STDIN_FILENO);
                    ::dup2(devNull, STDOUT_FILENO);
                    ::dup2(devNull, STDERR_FILENO);
                }
                closeInheritedFds(-1);

                StringList storage;
                storage.reserve(arguments.size() + 1);
                storage.append(program);
                for (const auto& a : arguments)
                    storage.append(a);

                List<char*> argv;
                argv.reserve(storage.size() + 1);
                for (auto& s : storage)
                    argv.append(s.data());
                argv.append(nullptr);

                ::execvp(argv.first(), argv.data());
                ::_exit(127);
            }
            int status = 0;
            ::waitpid(child, &status, 0);
            return true;
#endif
        }

    private:
        static bool hasNulByte(StringView sv) noexcept
        {
            return sv.contains('\0');
        }

        static bool validateProcessInputs(
            StringView prog, const StringList& args, StringView dir, const Map<String, String>* env
        ) noexcept
        {
            if (hasNulByte(prog) || hasNulByte(dir))
                return false;
            for (const auto& a : args)
            {
                if (hasNulByte(a))
                    return false;
            }
            if (env)
            {
                for (const auto& kv : *env)
                {
                    if (kv.first.isEmpty() || kv.first.contains('=') || hasNulByte(kv.first) || hasNulByte(kv.second))
                        return false;
                }
            }
            return true;
        }

#ifdef _WIN32
        static std::wstring utf8ToWide(StringView s)
        {
            if (s.isEmpty())
                return {};
            const int len = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
            if (len <= 0)
                return {};
            std::wstring out(static_cast<std::size_t>(len), L'\0');
            ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
            return out;
        }

        static std::wstring quoteWin32Arg(const std::wstring& arg)
        {
            if (arg.empty())
                return L"\"\"";
            if (arg.find_first_of(L" \t\n\v\"") == std::wstring::npos)
                return arg;

            std::wstring out(1, L'"');
            for (auto it = arg.begin();; ++it)
            {
                std::size_t backslashes = 0;
                while (it != arg.end() && *it == L'\\')
                {
                    ++it;
                    ++backslashes;
                }
                if (it == arg.end())
                {
                    out.append(backslashes * 2, L'\\');
                    break;
                }
                if (*it == L'"')
                {
                    out.append(backslashes * 2 + 1, L'\\');
                    out.push_back(L'"');
                }
                else
                {
                    out.append(backslashes, L'\\');
                    out.push_back(*it);
                }
            }
            out.push_back(L'"');
            return out;
        }

        static std::wstring buildWin32CommandLine(StringView program, const StringList& args)
        {
            std::wstring cmd = quoteWin32Arg(utf8ToWide(program));
            for (const auto& arg : args)
            {
                cmd.push_back(L' ');
                cmd += quoteWin32Arg(utf8ToWide(arg));
            }
            return cmd;
        }

        bool startWin32()
        {
            SECURITY_ATTRIBUTES sa{};
            sa.nLength = sizeof(sa);
            sa.bInheritHandle = TRUE;

            HANDLE stdinRead = nullptr;
            HANDLE stdoutWrite = nullptr;
            HANDLE stderrWrite = nullptr;

            if (!stdInFile.isEmpty())
            {
                const std::wstring wInPath = utf8ToWide(stdInFile);
                stdinRead = ::CreateFileW(
                    wInPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, nullptr
                );
                if (stdinRead == INVALID_HANDLE_VALUE)
                {
                    lastErr = "Failed to open standard input file";
                    cleanupHandles();
                    currentState = NotRunning;
                    return false;
                }
            }
            else if (!::CreatePipe(&stdinRead, &stdinWriteHandle, &sa, 0) ||
                     !::SetHandleInformation(stdinWriteHandle, HANDLE_FLAG_INHERIT, 0))
            {
                if (stdinRead)
                    ::CloseHandle(stdinRead);
                lastErr = "Failed to create stdin pipe";
                cleanupHandles();
                currentState = NotRunning;
                return false;
            }

            if (!stdOutFile.isEmpty())
            {
                const std::wstring wOutPath = utf8ToWide(stdOutFile);
                stdoutWrite = ::CreateFileW(
                    wOutPath.c_str(), stdOutAppend ? FILE_APPEND_DATA : GENERIC_WRITE,
                    FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, stdOutAppend ? OPEN_ALWAYS : CREATE_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, nullptr
                );
                if (stdoutWrite == INVALID_HANDLE_VALUE)
                {
                    ::CloseHandle(stdinRead);
                    lastErr = "Failed to open standard output file";
                    cleanupHandles();
                    currentState = NotRunning;
                    return false;
                }
            }
            else if (!::CreatePipe(&stdoutReadHandle, &stdoutWrite, &sa, 0) ||
                     !::SetHandleInformation(stdoutReadHandle, HANDLE_FLAG_INHERIT, 0))
            {
                ::CloseHandle(stdinRead);
                if (stdoutWrite)
                    ::CloseHandle(stdoutWrite);
                lastErr = "Failed to create stdout pipe";
                cleanupHandles();
                currentState = NotRunning;
                return false;
            }

            if (channelMode == MergedChannels)
            {
                ::DuplicateHandle(
                    ::GetCurrentProcess(), stdoutWrite, ::GetCurrentProcess(), &stderrWrite, 0, TRUE,
                    DUPLICATE_SAME_ACCESS
                );
            }
            else if (!stdErrFile.isEmpty())
            {
                const std::wstring wErrPath = utf8ToWide(stdErrFile);
                stderrWrite = ::CreateFileW(
                    wErrPath.c_str(), stdErrAppend ? FILE_APPEND_DATA : GENERIC_WRITE,
                    FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, stdErrAppend ? OPEN_ALWAYS : CREATE_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, nullptr
                );
                if (stderrWrite == INVALID_HANDLE_VALUE)
                {
                    ::CloseHandle(stdinRead);
                    ::CloseHandle(stdoutWrite);
                    lastErr = "Failed to open standard error file";
                    cleanupHandles();
                    currentState = NotRunning;
                    return false;
                }
            }
            else if (!::CreatePipe(&stderrReadHandle, &stderrWrite, &sa, 0) ||
                     !::SetHandleInformation(stderrReadHandle, HANDLE_FLAG_INHERIT, 0))
            {
                ::CloseHandle(stdinRead);
                ::CloseHandle(stdoutWrite);
                if (stderrWrite)
                    ::CloseHandle(stderrWrite);
                lastErr = "Failed to create stderr pipe";
                cleanupHandles();
                currentState = NotRunning;
                return false;
            }

            STARTUPINFOW si{};
            si.cb = sizeof(si);
            si.dwFlags = STARTF_USESTDHANDLES;
            si.hStdInput = stdinRead;
            si.hStdOutput = stdoutWrite;
            si.hStdError = stderrWrite;

            PROCESS_INFORMATION pi{};
            const std::wstring cmdLine = buildWin32CommandLine(programName, programArgs);
            List<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
            cmdBuf.append(L'\0');

            std::wstring envBlock;
            void* envPtr = nullptr;
            DWORD creationFlags = CREATE_NO_WINDOW | CREATE_SUSPENDED;
            if (hasCustomEnv)
            {
                for (const auto& kv : customEnv)
                {
                    envBlock += utf8ToWide(kv.first) + L"=" + utf8ToWide(kv.second);
                    envBlock.push_back(L'\0');
                }
                envBlock.push_back(L'\0');
                envPtr = envBlock.data();
                creationFlags |= CREATE_UNICODE_ENVIRONMENT;
            }

            const std::wstring wDir = utf8ToWide(workDir);
            const BOOL ok = ::CreateProcessW(
                nullptr,
                cmdBuf.data(),
                nullptr,
                nullptr,
                TRUE,
                creationFlags,
                envPtr,
                workDir.isEmpty() ? nullptr : wDir.c_str(),
                &si,
                &pi
            );

            ::CloseHandle(stdinRead);
            ::CloseHandle(stdoutWrite);
            ::CloseHandle(stderrWrite);

            if (!ok)
            {
                MutexLocker lock(m_ioMutex);
                lastErr = "CreateProcessW failed (error " + String::number(static_cast<int>(::GetLastError())) + ")";
                cleanupHandles();
                currentState = NotRunning;
                return false;
            }

            HANDLE job = ::CreateJobObjectW(nullptr, nullptr);
            if (job)
            {
                JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
                jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                if (::SetInformationJobObject(job, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli)) &&
                    ::AssignProcessToJobObject(job, pi.hProcess))
                {
                    MutexLocker lock(m_ioMutex);
                    jobHandle = job;
                }
                else
                {
                    ::CloseHandle(job);
                }
            }

            ::ResumeThread(pi.hThread);
            ::CloseHandle(pi.hThread);
            {
                MutexLocker lock(m_ioMutex);
                processHandle = pi.hProcess;
                pid = static_cast<int64>(pi.dwProcessId);
                currentState = Running;
            }
            return true;
        }

        static void drainWin32Pipe(HANDLE pipe, ByteArray& target, std::size_t maxBytes)
        {
            if (!pipe)
                return;
            DWORD available = 0;
            while (::PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr) && available > 0)
            {
                Array<char, 4096> buf{};
                const DWORD toRead = available < buf.size() ? available : static_cast<DWORD>(buf.size());
                DWORD bytesRead = 0;
                if (::ReadFile(pipe, buf.data(), toRead, &bytesRead, nullptr) && bytesRead > 0)
                {
                    if (maxBytes == 0 || target.size() < maxBytes)
                    {
                        const std::size_t allowed = (maxBytes == 0)
                                                        ? static_cast<std::size_t>(bytesRead)
                                                        : std::min<std::size_t>(bytesRead, maxBytes - target.size());
                        target.append(buf.data(), allowed);
                    }
                }
                else
                    break;
            }
        }

        void pollProcess(int timeoutMs)
        {
            HANDLE procH = nullptr;
            {
                MutexLocker lock(m_ioMutex);
                if (currentState == NotRunning || !processHandle)
                    return;
                procH = processHandle;
            }

            if (timeoutMs > 0)
                ::WaitForSingleObject(procH, static_cast<DWORD>(timeoutMs));

            ByteArray outChunk;
            ByteArray errChunk;
            Process* pipeDest = nullptr;
            bool closeDestStdin = false;
            ReadyReadCallback outCb;
            ReadyReadCallback errCb;

            {
                MutexLocker lock(m_ioMutex);
                if (currentState == NotRunning || !processHandle)
                    return;

                const sizetype prevOutSize = stdoutBuf.size();
                const sizetype prevErrSize = stderrBuf.size();

                drainWin32Pipe(stdoutReadHandle, stdoutBuf, maxOutputBufferBytes);
                drainWin32Pipe(stderrReadHandle, stderrBuf, maxOutputBufferBytes);

                const DWORD waitRes = ::WaitForSingleObject(processHandle, 0);
                drainWin32Pipe(stdoutReadHandle, stdoutBuf, maxOutputBufferBytes);
                drainWin32Pipe(stderrReadHandle, stderrBuf, maxOutputBufferBytes);

                if (stdoutBuf.size() > prevOutSize)
                {
                    outChunk = stdoutBuf.mid(prevOutSize);
                    if (m_stdOutTarget)
                        stdoutBuf.resize(prevOutSize);
                }
                if (stderrBuf.size() > prevErrSize)
                    errChunk = stderrBuf.mid(prevErrSize);

                if (waitRes == WAIT_OBJECT_0)
                {
                    DWORD code = 0;
                    ::GetExitCodeProcess(processHandle, &code);
                    lastExitCode = static_cast<int>(code);
                    lastExitStatus = (code >= 0xC0000000UL) ? CrashExit : NormalExit;
                    currentState = NotRunning;
                    cleanupHandles();
                }

                pipeDest = m_stdOutTarget;
                if (pipeDest && currentState == NotRunning && !m_stdOutClosed)
                {
                    m_stdOutClosed = true;
                    closeDestStdin = true;
                }
                outCb = m_onReadyReadStdOut;
                errCb = m_onReadyReadStdErr;
            }

            if (pipeDest && !outChunk.isEmpty())
                pipeDest->writeBytes(outChunk.view());
            if (pipeDest && closeDestStdin)
                pipeDest->closeWriteChannel();
            if (outCb && !outChunk.isEmpty())
                outCb(outChunk.view());
            if (errCb && !errChunk.isEmpty())
                errCb(errChunk.view());
        }

        void cleanupHandles()
        {
            if (stdinWriteHandle)
            {
                ::CloseHandle(stdinWriteHandle);
                stdinWriteHandle = nullptr;
            }
            if (stdoutReadHandle)
            {
                ::CloseHandle(stdoutReadHandle);
                stdoutReadHandle = nullptr;
            }
            if (stderrReadHandle)
            {
                ::CloseHandle(stderrReadHandle);
                stderrReadHandle = nullptr;
            }
            if (processHandle)
            {
                ::CloseHandle(processHandle);
                processHandle = nullptr;
            }
            if (jobHandle)
            {
                ::CloseHandle(jobHandle);
                jobHandle = nullptr;
            }
        }

        HANDLE processHandle = nullptr;
        HANDLE jobHandle = nullptr;
        HANDLE stdinWriteHandle = nullptr;
        HANDLE stdoutReadHandle = nullptr;
        HANDLE stderrReadHandle = nullptr;
#else
        static void setNonBlocking(int fd) noexcept
        {
            const int flags = ::fcntl(fd, F_GETFL, 0);
            if (flags >= 0)
                ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        }

        static void closeInheritedFds(int keepFd) noexcept
        {
            long maxFd = ::sysconf(_SC_OPEN_MAX);
            if (maxFd <= 0 || maxFd > 65536)
                maxFd = 4096;
            for (int fd = 3; fd < static_cast<int>(maxFd); ++fd)
            {
                if (fd != keepFd)
                    ::close(fd);
            }
        }

        bool startPosix()
        {
            Array<int, 2> inPipe{{-1, -1}};
            Array<int, 2> outPipe{{-1, -1}};
            Array<int, 2> errPipe{{-1, -1}};
            Array<int, 2> execErrPipe{{-1, -1}};
            int inFileFd = -1;
            int outFileFd = -1;
            int errFileFd = -1;

            const auto closeSetupFds = [&]() noexcept {
                if (inFileFd >= 0)
                    ::close(inFileFd);
                if (outFileFd >= 0)
                    ::close(outFileFd);
                if (errFileFd >= 0)
                    ::close(errFileFd);
                if (inPipe.at(0) >= 0)
                {
                    ::close(inPipe.at(0));
                    ::close(inPipe.at(1));
                }
                if (outPipe.at(0) >= 0)
                {
                    ::close(outPipe.at(0));
                    ::close(outPipe.at(1));
                }
                if (errPipe.at(0) >= 0)
                {
                    ::close(errPipe.at(0));
                    ::close(errPipe.at(1));
                }
                if (execErrPipe.at(0) >= 0)
                {
                    ::close(execErrPipe.at(0));
                    ::close(execErrPipe.at(1));
                }
            };

            if (!stdInFile.isEmpty())
            {
                inFileFd = ::open(stdInFile.c_str(), O_RDONLY);
                if (inFileFd < 0)
                {
                    lastErr = std::strerror(errno);
                    closeSetupFds();
                    currentState = NotRunning;
                    return false;
                }
            }
            else if (::pipe(inPipe.data()) != 0)
            {
                lastErr = std::strerror(errno);
                closeSetupFds();
                currentState = NotRunning;
                return false;
            }

            if (!stdOutFile.isEmpty())
            {
                const int flags = O_WRONLY | O_CREAT | (stdOutAppend ? O_APPEND : O_TRUNC);
                outFileFd = ::open(stdOutFile.c_str(), flags, 0666);
                if (outFileFd < 0)
                {
                    lastErr = std::strerror(errno);
                    closeSetupFds();
                    currentState = NotRunning;
                    return false;
                }
            }
            else if (::pipe(outPipe.data()) != 0)
            {
                lastErr = std::strerror(errno);
                closeSetupFds();
                currentState = NotRunning;
                return false;
            }

            if (channelMode == SeparateChannels)
            {
                if (!stdErrFile.isEmpty())
                {
                    const int flags = O_WRONLY | O_CREAT | (stdErrAppend ? O_APPEND : O_TRUNC);
                    errFileFd = ::open(stdErrFile.c_str(), flags, 0666);
                    if (errFileFd < 0)
                    {
                        lastErr = std::strerror(errno);
                        closeSetupFds();
                        currentState = NotRunning;
                        return false;
                    }
                }
                else if (::pipe(errPipe.data()) != 0)
                {
                    lastErr = std::strerror(errno);
                    closeSetupFds();
                    currentState = NotRunning;
                    return false;
                }
            }

            if (::pipe(execErrPipe.data()) != 0)
            {
                lastErr = std::strerror(errno);
                closeSetupFds();
                currentState = NotRunning;
                return false;
            }
            ::fcntl(execErrPipe.at(1), F_SETFD, FD_CLOEXEC);

            const pid_t child = ::fork();
            if (child < 0)
            {
                lastErr = std::strerror(errno);
                closeSetupFds();
                currentState = NotRunning;
                return false;
            }

            if (child == 0)
            {
                ::setpgid(0, 0);

                if (inPipe.at(1) >= 0)
                    ::close(inPipe.at(1));
                if (outPipe.at(0) >= 0)
                    ::close(outPipe.at(0));
                if (errPipe.at(0) >= 0)
                    ::close(errPipe.at(0));
                ::close(execErrPipe.at(0));

                const int targetIn = (inFileFd >= 0) ? inFileFd : inPipe.at(0);
                const int targetOut = (outFileFd >= 0) ? outFileFd : outPipe.at(1);
                const int targetErr = (channelMode == MergedChannels)
                                          ? targetOut
                                          : ((errFileFd >= 0) ? errFileFd : errPipe.at(1));

                if (targetIn != STDIN_FILENO)
                    ::dup2(targetIn, STDIN_FILENO);
                if (targetOut != STDOUT_FILENO)
                    ::dup2(targetOut, STDOUT_FILENO);
                if (targetErr != STDERR_FILENO)
                    ::dup2(targetErr, STDERR_FILENO);

                closeInheritedFds(execErrPipe.at(1));

                if (!workDir.isEmpty() && ::chdir(workDir.c_str()) != 0)
                {
                    const int err = errno;
                    const ssize_t ignored = ::write(execErrPipe.at(1), &err, sizeof(err));
                    (void)ignored;
                    ::_exit(127);
                }

                StringList storage;
                storage.reserve(programArgs.size() + 1);
                storage.append(programName);
                for (const auto& a : programArgs)
                    storage.append(a);

                List<char*> argv;
                argv.reserve(storage.size() + 1);
                for (auto& s : storage)
                    argv.append(s.data());
                argv.append(nullptr);

                if (hasCustomEnv)
                {
                    StringList envStorage;
                    envStorage.reserve(customEnv.size());
                    for (const auto& kv : customEnv)
                        envStorage.append(kv.first + "=" + kv.second);

                    List<char*> envp;
                    envp.reserve(envStorage.size() + 1);
                    for (auto& e : envStorage)
                        envp.append(e.data());
                    envp.append(nullptr);
#if defined(__APPLE__)
                    extern char** environ;
                    environ = envp.data();
                    ::execvp(argv.front(), argv.data());
#else
                    ::execvpe(argv.front(), argv.data(), envp.data());
#endif
                }
                else
                {
                    ::execvp(argv.front(), argv.data());
                }

                const int err = errno;
                const ssize_t ignored = ::write(execErrPipe.at(1), &err, sizeof(err));
                (void)ignored;
                ::_exit(127);
            }

            ::setpgid(child, child);

            if (inFileFd >= 0)
                ::close(inFileFd);
            if (outFileFd >= 0)
                ::close(outFileFd);
            if (errFileFd >= 0)
                ::close(errFileFd);
            if (inPipe.at(0) >= 0)
                ::close(inPipe.at(0));
            if (outPipe.at(1) >= 0)
                ::close(outPipe.at(1));
            if (errPipe.at(1) >= 0)
                ::close(errPipe.at(1));
            ::close(execErrPipe.at(1));

            int execErrno = 0;
            const ssize_t errBytes = ::read(execErrPipe.at(0), &execErrno, sizeof(execErrno));
            ::close(execErrPipe.at(0));

            if (errBytes > 0)
            {
                int status = 0;
                ::waitpid(child, &status, 0);
                if (inPipe.at(1) >= 0)
                    ::close(inPipe.at(1));
                if (outPipe.at(0) >= 0)
                    ::close(outPipe.at(0));
                if (errPipe.at(0) >= 0)
                    ::close(errPipe.at(0));
                MutexLocker lock(m_ioMutex);
                lastErr = std::strerror(execErrno);
                currentState = NotRunning;
                return false;
            }

            if (outPipe.at(0) >= 0)
                setNonBlocking(outPipe.at(0));
            if (channelMode == SeparateChannels && errPipe.at(0) >= 0)
                setNonBlocking(errPipe.at(0));

            {
                MutexLocker lock(m_ioMutex);
                stdinFd = inPipe.at(1);
                stdoutFd = outPipe.at(0);
                stderrFd = (channelMode == SeparateChannels) ? errPipe.at(0) : -1;
                pid = static_cast<int64>(child);
                currentState = Running;
            }
            return true;
        }

        static void drainPosixFd(int& fd, ByteArray& target, std::size_t maxBytes)
        {
            if (fd < 0)
                return;
            Array<char, 4096> buf{};
            while (true)
            {
                const ssize_t n = ::read(fd, buf.data(), buf.size());
                if (n > 0)
                {
                    if (maxBytes == 0 || target.size() < maxBytes)
                    {
                        const std::size_t allowed = (maxBytes == 0)
                                                        ? static_cast<std::size_t>(n)
                                                        : std::min<std::size_t>(
                                                              static_cast<std::size_t>(n), maxBytes - target.size()
                                                          );
                        target.append(buf.data(), allowed);
                    }
                }
                else if (n == 0)
                {
                    ::close(fd);
                    fd = -1;
                    break;
                }
                else
                {
                    if (errno == EINTR)
                        continue;
                    break;
                }
            }
        }

        void pollProcess(int timeoutMs)
        {
            Array<struct pollfd, 2> fds{};
            nfds_t nfds = 0;
            {
                MutexLocker lock(m_ioMutex);
                if (currentState == NotRunning)
                    return;
                if (stdoutFd >= 0)
                    fds.at(nfds++) = {stdoutFd, POLLIN, 0};
                if (stderrFd >= 0)
                    fds.at(nfds++) = {stderrFd, POLLIN, 0};
            }
            if (nfds > 0 && timeoutMs > 0)
                ::poll(fds.data(), nfds, timeoutMs);
            else if (timeoutMs > 0)
                Thread::msleep(timeoutMs);

            ByteArray outChunk;
            ByteArray errChunk;
            Process* pipeDest = nullptr;
            bool closeDestStdin = false;
            OutputCallback outCb;
            OutputCallback errCb;
            {
                MutexLocker lock(m_ioMutex);
                if (currentState == NotRunning)
                    return;
                const sizetype prevOut = stdoutBuf.size();
                const sizetype prevErr = stderrBuf.size();
                drainPosixFd(stdoutFd, stdoutBuf, maxOutputBufferBytes);
                drainPosixFd(stderrFd, stderrBuf, maxOutputBufferBytes);
                if (pid > 0)
                {
                    int status = 0;
                    const pid_t w = ::waitpid(static_cast<pid_t>(pid), &status, WNOHANG);
                    if (w == static_cast<pid_t>(pid))
                    {
                        drainPosixFd(stdoutFd, stdoutBuf, maxOutputBufferBytes);
                        drainPosixFd(stderrFd, stderrBuf, maxOutputBufferBytes);
                        if (WIFEXITED(status))
                        {
                            lastExitCode = WEXITSTATUS(status);
                            lastExitStatus = NormalExit;
                        }
                        else if (WIFSIGNALED(status))
                        {
                            lastExitCode = 128 + WTERMSIG(status);
                            lastExitStatus = CrashExit;
                        }
                        currentState = NotRunning;
                        cleanupHandles();
                    }
                }
                if (stdoutBuf.size() > prevOut)
                {
                    outChunk = stdoutBuf.mid(prevOut);
                    if (m_stdOutTarget)
                        stdoutBuf.resize(prevOut);
                }
                if (stderrBuf.size() > prevErr)
                    errChunk = stderrBuf.mid(prevErr);
                pipeDest = m_stdOutTarget;
                if (pipeDest && (stdoutFd < 0 || currentState == NotRunning) && !m_stdOutClosed)
                {
                    m_stdOutClosed = true;
                    closeDestStdin = true;
                }
                outCb = m_onReadyReadStdOut;
                errCb = m_onReadyReadStdErr;
            }
            if (pipeDest && !outChunk.isEmpty())
                pipeDest->writeBytes(outChunk.view());
            if (pipeDest && closeDestStdin)
                pipeDest->closeWriteChannel();
            if (outCb && !outChunk.isEmpty())
                outCb(outChunk.view());
            if (errCb && !errChunk.isEmpty())
                errCb(errChunk.view());
        }

        void cleanupHandles()
        {
            if (stdinFd >= 0)
            {
                ::close(stdinFd);
                stdinFd = -1;
            }
            if (stdoutFd >= 0)
            {
                ::close(stdoutFd);
                stdoutFd = -1;
            }
            if (stderrFd >= 0)
            {
                ::close(stderrFd);
                stderrFd = -1;
            }
        }

        int stdinFd = -1;
        int stdoutFd = -1;
        int stderrFd = -1;
#endif

        String programName;
        StringList programArgs;
        String workDir;
        String stdInFile;
        String stdOutFile;
        String stdErrFile;
        bool stdOutAppend = false;
        bool stdErrAppend = false;
        Map<String, String> customEnv;
        bool hasCustomEnv = false;
        ProcessChannelMode channelMode = SeparateChannels;

        ProcessState currentState = NotRunning;
        int lastExitCode = 0;
        ExitStatus lastExitStatus = NormalExit;
        int64 pid = 0;
        String lastErr;
        CancelToken cancelTok = CancelToken::none();
        bool wasCanceled = false;

        using ReadyReadCallback = OutputCallback;

        void startPumpThreadIfNeeded()
        {
            bool needPump = false;
            {
                MutexLocker lock(m_ioMutex);
                needPump = (m_stdOutTarget != nullptr) || static_cast<bool>(m_onReadyReadStdOut) ||
                           static_cast<bool>(m_onReadyReadStdErr);
            }
            if (!needPump)
                return;
            m_pumpStop.store(false, std::memory_order_release);
            m_pumpThread = Thread::create([this]() {
                while (!m_pumpStop.load(std::memory_order_acquire))
                {
                    {
                        MutexLocker lock(m_ioMutex);
                        if (currentState == NotRunning)
                            break;
                    }
                    pollProcess(10);
                }
            });
            m_pumpThread->start();
        }

        void stopPumpThread()
        {
            m_pumpStop.store(true, std::memory_order_release);
            if (m_pumpThread)
            {
                m_pumpThread->wait();
                m_pumpThread.reset();
            }
        }

        mutable Mutex m_ioMutex;
        Thread::Ptr m_pumpThread;
        AtomicBool m_pumpStop{false};
        Process* m_stdOutTarget = nullptr;
        bool m_stdOutClosed = false;
        OutputCallback m_onReadyReadStdOut;
        OutputCallback m_onReadyReadStdErr;

        std::size_t maxOutputBufferBytes = 64u * 1024u * 1024u;
        ByteArray stdoutBuf;
        ByteArray stderrBuf;
    };

    struct Args
    {
        StringList values;
        Args() = default;

        Args(StringList list) : values(std::move(list)) {}

        Args(std::initializer_list<String> list) : values(list) {}
    };

    struct WorkDir
    {
        String path;

        explicit WorkDir(String p) : path(std::move(p)) {}

        explicit WorkDir(const char* p) : path(p ? p : "") {}
    };

    using WorkingDir = WorkDir;

    struct StdIn
    {
        ByteArray data;
        StdIn() = default;

        explicit StdIn(ByteArray bytes) : data(std::move(bytes)) {}

        explicit StdIn(StringView text) : data(text) {}

        explicit StdIn(const char* text) : data(text ? StringView(text) : StringView{}) {}
    };

    using ExecTimeout = Timeout;

    struct ProcessResult
    {
        int exitCode = -1;
        ByteArray stdOut;
        ByteArray stdErr;
        bool started = false;
        bool timedOut = false;
        bool canceled = false;
        String errorString;

        String outputText() const
        {
            return stdOut.toString();
        }

        String errorText() const
        {
            return stdErr.toString();
        }

        bool ok() const noexcept
        {
            return started && !timedOut && !canceled && exitCode == 0;
        }

        explicit operator bool() const noexcept
        {
            return ok();
        }
    };

    namespace ProcessDetail
    {
        struct RunOptions
        {
            StringList args;
            String workingDir;
            Map<String, String> env;
            bool hasEnv = false;
            ByteArray stdInData;
            bool hasStdIn = false;
            int timeoutMs = 30000;
            Process::ProcessChannelMode channelMode = Process::SeparateChannels;
            CancelToken cancelToken = CancelToken::none();
        };

        inline void applyRunOption(RunOptions& opts, Args&& v)
        {
            opts.args = std::move(v.values);
        }

        inline void applyRunOption(RunOptions& opts, const Args& v)
        {
            opts.args = v.values;
        }

        inline void applyRunOption(RunOptions& opts, WorkDir&& v)
        {
            opts.workingDir = std::move(v.path);
        }

        inline void applyRunOption(RunOptions& opts, const WorkDir& v)
        {
            opts.workingDir = v.path;
        }

        inline void applyRunOption(RunOptions& opts, Env&& v)
        {
            opts.env = std::move(v.values);
            opts.hasEnv = true;
        }

        inline void applyRunOption(RunOptions& opts, const Env& v)
        {
            opts.env = v.values;
            opts.hasEnv = true;
        }

        inline void applyRunOption(RunOptions& opts, StdIn&& v)
        {
            opts.stdInData = std::move(v.data);
            opts.hasStdIn = true;
        }

        inline void applyRunOption(RunOptions& opts, const StdIn& v)
        {
            opts.stdInData = v.data;
            opts.hasStdIn = true;
        }

        inline void applyRunOption(RunOptions& opts, Timeout v) noexcept
        {
            opts.timeoutMs = v.milliseconds;
        }

        inline void applyRunOption(RunOptions& opts, Process::ProcessChannelMode mode) noexcept
        {
            opts.channelMode = mode;
        }

        inline void applyRunOption(RunOptions& opts, const CancelToken& token) noexcept
        {
            opts.cancelToken = token;
        }
    } // namespace ProcessDetail

    /// @brief Executes an external program declaratively with Args, WorkDir, StdIn, Timeout, or CancelToken.
    ///
    /// @code
    /// ProcessResult res = Run("cmake", Args{"--version"}, Timeout{2000});
    /// @endcode
    template <typename... Opts> inline ProcessResult Run(String program, Opts&&... opts)
    {
        ProcessDetail::RunOptions parsed;
        (ProcessDetail::applyRunOption(parsed, std::forward<Opts>(opts)), ...);

        ProcessResult res;
        if (parsed.cancelToken.isCanceled())
        {
            res.canceled = true;
            res.exitCode = -1;
            res.errorString = "Process canceled";
            return res;
        }

        Process proc;
        proc.setProgram(std::move(program));
        proc.setArguments(parsed.args);
        if (!parsed.workingDir.isEmpty())
            proc.setWorkingDirectory(parsed.workingDir);
        if (parsed.hasEnv)
            proc.setEnvironment(parsed.env);
        proc.setProcessChannelMode(parsed.channelMode);
        proc.setCancelToken(parsed.cancelToken);

        if (!proc.start())
        {
            res.exitCode = -2;
            res.errorString = proc.errorString();
            return res;
        }
        res.started = true;

        if (parsed.hasStdIn)
        {
            if (!parsed.stdInData.isEmpty())
                proc.write(parsed.stdInData);
            proc.closeWriteChannel();
        }

        if (!proc.waitForFinished(parsed.timeoutMs))
        {
            if (proc.isCanceled())
            {
                res.canceled = true;
                res.exitCode = -1;
                res.errorString = "Process canceled";
            }
            else
            {
                res.timedOut = true;
                res.exitCode = -1;
                res.errorString = proc.errorString().isEmpty() ? String("Process timed out") : proc.errorString();
                proc.kill();
                proc.waitForFinished(1000);
            }
            res.stdOut = proc.readAllStandardOutput();
            res.stdErr = proc.readAllStandardError();
            return res;
        }

        res.exitCode = proc.exitCode();
        res.stdOut = proc.readAllStandardOutput();
        res.stdErr = proc.readAllStandardError();
        res.errorString = proc.errorString();
        return res;
    }

    inline TextStream Process::startStream(String program, const StringList& arguments, ProcessChannelMode mode)
    {
        auto owned = std::make_shared<Process>();
        owned->setProcessChannelMode(mode);
        if (!owned->start(std::move(program), arguments))
            return {};
        return TextStream::fromOwnedDevice(std::move(owned));
    }
} // namespace Kite
