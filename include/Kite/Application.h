// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "FileInfo.h"
#include "String.h"
#include "Thread.h"

#include <csignal>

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
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <unistd.h>
#else
#include <unistd.h>
#endif

namespace Kite
{
    /// @brief Application lifecycle, executable path discovery, and cooperative event loop.
    ///
    /// @code
    /// Application app(argc, argv);
    /// println("Bin dir: {}", Application::applicationDirPath());
    /// @endcode
    class Application
    {
    public:
        Application(int argc, char** argv)
        {
            MutexLocker lock(stateMutex());
            instancePtr() = this;
            Detail::appRunningFlag().store(true, std::memory_order_release);
            exitCodeVal().store(0);

            StringList parsed;
            if (argc > 0 && argv != nullptr)
            {
                for (int i = 0; i < argc; ++i)
                {
                    if (argv[i] != nullptr)
                        parsed.append(String(argv[i]));
                }
            }
            storedArgs() = std::move(parsed);
            installSignalHandlers();
        }

        Application(const Application&) = delete;
        Application& operator=(const Application&) = delete;

        ~Application()
        {
            MutexLocker lock(stateMutex());
            if (instancePtr() == this)
                instancePtr() = nullptr;
        }

        static Application* instance() noexcept
        {
            MutexLocker lock(stateMutex());
            return instancePtr();
        }

        static StringList arguments()
        {
            MutexLocker lock(stateMutex());
            return storedArgs();
        }

        static String applicationFilePath()
        {
#ifdef _WIN32
            char buf[MAX_PATH]{};
            const DWORD len = ::GetModuleFileNameA(nullptr, buf, MAX_PATH);
            if (len > 0 && len < MAX_PATH)
            {
                String normalized(buf, len);
                normalized.replace('\\', '/');
                return normalized;
            }
#elif defined(__APPLE__)
            uint32_t size = 0;
            ::_NSGetExecutablePath(nullptr, &size);
            if (size > 0)
            {
                String buf(size, '\0');
                if (::_NSGetExecutablePath(buf.data(), &size) == 0)
                {
                    const String abs = FileInfo(buf.c_str()).absoluteFilePath();
                    return abs.isEmpty() ? String(buf.c_str()) : abs;
                }
            }
#else
            const String exePath = FileInfo("/proc/self/exe").symLinkTarget();
            if (!exePath.isEmpty())
                return exePath;
#endif
            const StringList args = arguments();
            if (!args.isEmpty())
            {
                const String abs = FileInfo(args.first()).absoluteFilePath();
                return abs.isEmpty() ? args.first() : abs;
            }
            return {};
        }

        static String applicationDirPath()
        {
            const String exe = applicationFilePath();
            if (exe.isEmpty())
                return {};
            return FileInfo(exe).dirPath();
        }

        static void setApplicationName(String name)
        {
            MutexLocker lock(stateMutex());
            appName() = std::move(name);
        }

        static String applicationName()
        {
            MutexLocker lock(stateMutex());
            if (!appName().isEmpty())
                return appName();
            const String exe = applicationFilePath();
            return exe.isEmpty() ? String() : FileInfo(exe).baseName();
        }

        static void setApplicationVersion(String version)
        {
            MutexLocker lock(stateMutex());
            appVersion() = std::move(version);
        }

        static String applicationVersion()
        {
            MutexLocker lock(stateMutex());
            return appVersion();
        }

        static void setOrganizationName(String name)
        {
            MutexLocker lock(stateMutex());
            orgName() = std::move(name);
        }

        static String organizationName()
        {
            MutexLocker lock(stateMutex());
            return orgName();
        }

        /// @brief Returns true while the application has not been requested to quit (and no SIGINT/SIGTERM was received).
        static bool running() noexcept
        {
            return Detail::appRunningFlag().load(std::memory_order_acquire);
        }

        static bool isQuitRequested() noexcept
        {
            return !Detail::appRunningFlag().load(std::memory_order_acquire);
        }

        static void quit(int returnCode = 0) noexcept
        {
            exitCodeVal().store(returnCode);
            Detail::appRunningFlag().store(false, std::memory_order_release);
            Thread::notifyAllThreads();
        }

        static void resetQuit() noexcept
        {
            exitCodeVal().store(0);
            Detail::appRunningFlag().store(true, std::memory_order_release);
        }

        static int exec(int pollIntervalMs = 20)
        {
            if (pollIntervalMs <= 0)
                pollIntervalMs = 10;

            while (running())
            {
                Thread::msleep(pollIntervalMs);
            }
            Thread::notifyAllThreads();
            return exitCodeVal().load();
        }

    private:
        static Mutex& stateMutex()
        {
            static Mutex mtx;
            return mtx;
        }

        static Application*& instancePtr() noexcept
        {
            static Application* ptr = nullptr;
            return ptr;
        }

        static StringList& storedArgs()
        {
            static StringList list;
            return list;
        }

        static String& appName()
        {
            static String name;
            return name;
        }

        static String& appVersion()
        {
            static String version;
            return version;
        }

        static String& orgName()
        {
            static String org;
            return org;
        }

        static AtomicInt& exitCodeVal() noexcept
        {
            static AtomicInt code{0};
            return code;
        }

        static void handlePosixSignal(int /*sig*/) noexcept
        {
            Detail::appRunningFlag().store(false, std::memory_order_release);
        }

        static void installSignalHandlers() noexcept
        {
            std::signal(SIGINT, &Application::handlePosixSignal);
            std::signal(SIGTERM, &Application::handlePosixSignal);
        }
    };

    using CoreApplication = Application;
} // namespace Kite
