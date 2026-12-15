// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Application.h"
#include "ByteArray.h"
#include "Compression.h"
#include "Dir.h"
#include "Environment.h"
#include "File.h"
#include "FileInfo.h"
#include "Process.h"
#include "Settings.h"
#include "String.h"
#include "Thread.h"
#include "Timer.h"

#include <concepts>
#include <csignal>
#include <functional>
#include <type_traits>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winsvc.h>
#ifdef ERROR
#undef ERROR
#endif
#ifdef DELETE
#undef DELETE
#endif
#else
#include <sys/socket.h>
#include <sys/un.h>
#include <syslog.h>
#include <unistd.h>
#endif

namespace Kite
{
    enum class SystemSignal
    {
        Interrupt,
        Terminate,
        Reload,
        Pause,
        Continue,
        User1,
        User2,
        Custom
    };

    struct SignalEvent
    {
        SystemSignal signal = SystemSignal::Terminate;
        int nativeCode = 0;
        uint32 customCode = 0;
    };

    enum class ServiceStartType
    {
        AutoStart,
        ManualStart,
        Disabled
    };

    enum class ServiceState
    {
        Stopped,
        Starting,
        Running,
        Paused,
        Stopping
    };

    struct DisplayName
    {
        String value;

        explicit DisplayName(String v) : value(std::move(v)) {}
    };

    struct Description
    {
        String value;

        explicit Description(String v) : value(std::move(v)) {}
    };

    struct ServiceArgs
    {
        StringList value;

        explicit ServiceArgs(StringList v) : value(std::move(v)) {}

        ServiceArgs(std::initializer_list<String> list) : value(list) {}
    };

    struct ServiceWorkDir
    {
        String value;

        explicit ServiceWorkDir(String v) : value(std::move(v)) {}
    };

    struct AutoStart
    {
        ServiceStartType value = ServiceStartType::AutoStart;

        constexpr AutoStart() noexcept = default;

        constexpr explicit AutoStart(bool enabled) noexcept
            : value(enabled ? ServiceStartType::AutoStart : ServiceStartType::ManualStart)
        {
        }

        constexpr explicit AutoStart(ServiceStartType type) noexcept : value(type) {}
    };

    struct ManualStart
    {
    };

    struct DisabledStart
    {
    };

    struct UserScope
    {
        bool value = true;

        explicit UserScope(bool v = true) noexcept : value(v) {}
    };

    struct Dependencies
    {
        StringList value;

        explicit Dependencies(StringList v) : value(std::move(v)) {}

        Dependencies(std::initializer_list<String> list) : value(list) {}
    };

    struct ServiceAccount
    {
        String value;

        explicit ServiceAccount(String v) : value(std::move(v)) {}
    };

    struct LogFile
    {
        String value;

        explicit LogFile(String v) : value(std::move(v)) {}
    };

    struct SystemLog
    {
        bool value = true;

        explicit SystemLog(bool v = true) noexcept : value(v) {}
    };

    struct WatchdogInterval
    {
        int milliseconds = 0;

        explicit WatchdogInterval(int ms) noexcept : milliseconds(ms) {}
    };

    struct AutoWatchdog
    {
    };

    struct MinLogLevel
    {
        LogLevel value = LogLevel::Debug;

        constexpr explicit MinLogLevel(LogLevel lvl) noexcept : value(lvl) {}
    };

    struct SystemLogLevel
    {
        LogLevel value = LogLevel::Debug;

        constexpr explicit SystemLogLevel(LogLevel lvl) noexcept : value(lvl) {}
    };

    struct FileLogLevel
    {
        LogLevel value = LogLevel::Debug;

        constexpr explicit FileLogLevel(LogLevel lvl) noexcept : value(lvl) {}
    };

    struct ErrorLogFile
    {
        String value;

        explicit ErrorLogFile(String v) : value(std::move(v)) {}
    };

    struct MaxLogFileSize
    {
        uint64 bytes = 0;

        constexpr explicit MaxLogFileSize(uint64 b) noexcept : bytes(b) {}
    };

    struct MaxLogFiles
    {
        int count = 5;

        constexpr explicit MaxLogFiles(int c) noexcept : count(c) {}
    };

    enum class LogRotationSchedule
    {
        None,
        Hourly,
        Daily,
        Weekly
    };

    struct MaxLogFileAge
    {
        int64 milliseconds = 0;
        LogRotationSchedule schedule = LogRotationSchedule::None;

        constexpr explicit MaxLogFileAge(int64 ms) noexcept : milliseconds(ms) {}

        constexpr explicit MaxLogFileAge(LogRotationSchedule sched) noexcept : schedule(sched) {}

        template <typename Rep, typename Period>
        constexpr explicit MaxLogFileAge(std::chrono::duration<Rep, Period> d) noexcept
            : milliseconds(std::chrono::duration_cast<std::chrono::milliseconds>(d).count())
        {
        }
    };

    struct LogRetention
    {
        int64 milliseconds = 0;

        constexpr explicit LogRetention(int64 ms) noexcept : milliseconds(ms) {}

        template <typename Rep, typename Period>
        constexpr explicit LogRetention(std::chrono::duration<Rep, Period> d) noexcept
            : milliseconds(std::chrono::duration_cast<std::chrono::milliseconds>(d).count())
        {
        }
    };

    struct CompressRotatedLogs
    {
        bool value = true;

        constexpr explicit CompressRotatedLogs(bool v = true) noexcept : value(v) {}
    };

    struct ServiceConfig
    {
        String name;
        String displayName;
        String description;
        String executablePath;
        StringList arguments;
        String workingDirectory;
        StringList dependencies;
        String account;
        String logFilePath;
        String errorLogFilePath;
        uint64 maxLogFileSize = 0;
        int64 maxLogFileAgeMs = 0;
        int64 logRetentionMs = 0;
        int maxLogFiles = 5;
        int watchdogIntervalMs = 0;
        ServiceStartType startType = ServiceStartType::AutoStart;
        LogRotationSchedule rotationSchedule = LogRotationSchedule::None;
        LogLevel minLogLevel = LogLevel::Debug;
        LogLevel systemLogLevel = LogLevel::Debug;
        LogLevel fileLogLevel = LogLevel::Debug;
        bool userScope = false;
        bool systemLog = false;
        bool compressRotatedLogs = false;
    };

    /// @brief Cross-platform background daemon / Windows Service manager with systemd and watchdog support.
    ///
    /// @code
    /// Service svc("telemetry-agent", DisplayName{"Telemetry Agent"}, AutoStart{true});
    /// svc.onStart([]() { kInfo() << "Service started"; });
    /// return svc.run(argc, argv);
    /// @endcode
    class Service
    {
    public:
        using StartCallback = std::function<bool()>;
        using StopCallback = std::function<void()>;
        using EventCallback = std::function<void()>;
        using SignalCallback = std::function<void(SystemSignal)>;
        using SignalEventCallback = std::function<void(const SignalEvent&)>;

        Service() = default;

        explicit Service(String serviceName, String display = {}, String desc = {})
        {
            m_config.name = std::move(serviceName);
            m_config.displayName = std::move(display);
            m_config.description = std::move(desc);
        }

        template <typename... Options>

        requires(sizeof...(Options) > 0) explicit Service(String serviceName, Options&&... options)
        {
            m_config.name = std::move(serviceName);
            (applyOption(std::forward<Options>(options)), ...);
        }

        explicit Service(ServiceConfig config) : m_config(std::move(config)) {}

        ~Service()
        {
            MutexLocker lock(stateMutex());
            if (activeService() == this)
                activeService() = nullptr;
        }

        Service(const Service&) = delete;
        Service& operator=(const Service&) = delete;

        void setConfig(ServiceConfig config)
        {
            m_config = std::move(config);
        }

        const ServiceConfig& config() const noexcept
        {
            return m_config;
        }

        void setServiceName(String name)
        {
            m_config.name = std::move(name);
        }

        const String& serviceName() const noexcept
        {
            return m_config.name;
        }

        void setDisplayName(String displayName)
        {
            m_config.displayName = std::move(displayName);
        }

        const String& displayName() const noexcept
        {
            return m_config.displayName;
        }

        void setDescription(String description)
        {
            m_config.description = std::move(description);
        }

        const String& description() const noexcept
        {
            return m_config.description;
        }

        void setStartType(ServiceStartType type) noexcept
        {
            m_config.startType = type;
        }

        ServiceStartType startType() const noexcept
        {
            return m_config.startType;
        }

        void setUserScope(bool userScope) noexcept
        {
            m_config.userScope = userScope;
        }

        bool isUserScope() const noexcept
        {
            return m_config.userScope;
        }

        Service& setDependencies(StringList deps)
        {
            m_config.dependencies = std::move(deps);
            return *this;
        }

        const StringList& dependencies() const noexcept
        {
            return m_config.dependencies;
        }

        Service& setServiceAccount(String account)
        {
            m_config.account = std::move(account);
            return *this;
        }

        const String& serviceAccount() const noexcept
        {
            return m_config.account;
        }

        Service& setLogFilePath(String path)
        {
            m_config.logFilePath = std::move(path);
            return *this;
        }

        const String& logFilePath() const noexcept
        {
            return m_config.logFilePath;
        }

        Service& setSystemLogEnabled(bool enabled) noexcept
        {
            m_config.systemLog = enabled;
            return *this;
        }

        bool isSystemLogEnabled() const noexcept
        {
            return m_config.systemLog;
        }

        Service& setErrorLogFilePath(String path)
        {
            m_config.errorLogFilePath = std::move(path);
            return *this;
        }

        const String& errorLogFilePath() const noexcept
        {
            return m_config.errorLogFilePath;
        }

        Service& setMinLogLevel(LogLevel level) noexcept
        {
            m_config.minLogLevel = level;
            return *this;
        }

        LogLevel minLogLevel() const noexcept
        {
            return m_config.minLogLevel;
        }

        Service& setSystemLogLevel(LogLevel level) noexcept
        {
            m_config.systemLogLevel = level;
            return *this;
        }

        LogLevel systemLogLevel() const noexcept
        {
            return m_config.systemLogLevel;
        }

        Service& setFileLogLevel(LogLevel level) noexcept
        {
            m_config.fileLogLevel = level;
            return *this;
        }

        LogLevel fileLogLevel() const noexcept
        {
            return m_config.fileLogLevel;
        }

        Service& setMaxLogFileSize(uint64 bytes) noexcept
        {
            m_config.maxLogFileSize = bytes;
            return *this;
        }

        uint64 maxLogFileSize() const noexcept
        {
            return m_config.maxLogFileSize;
        }

        Service& setMaxLogFiles(int count) noexcept
        {
            m_config.maxLogFiles = count > 0 ? count : 1;
            return *this;
        }

        int maxLogFiles() const noexcept
        {
            return m_config.maxLogFiles;
        }

        Service& setCompressRotatedLogs(bool enabled) noexcept
        {
            m_config.compressRotatedLogs = enabled;
            return *this;
        }

        bool compressRotatedLogs() const noexcept
        {
            return m_config.compressRotatedLogs;
        }

        Service& setMaxLogFileAge(int64 milliseconds) noexcept
        {
            m_config.maxLogFileAgeMs = milliseconds > 0 ? milliseconds : 0;
            return *this;
        }

        template <typename Rep, typename Period>
        Service& setMaxLogFileAge(std::chrono::duration<Rep, Period> d) noexcept
        {
            const int64 ms = std::chrono::duration_cast<std::chrono::milliseconds>(d).count();
            m_config.maxLogFileAgeMs = ms > 0 ? ms : 0;
            return *this;
        }

        int64 maxLogFileAgeMs() const noexcept
        {
            return m_config.maxLogFileAgeMs;
        }

        Service& setLogRotationSchedule(LogRotationSchedule schedule) noexcept
        {
            m_config.rotationSchedule = schedule;
            return *this;
        }

        LogRotationSchedule logRotationSchedule() const noexcept
        {
            return m_config.rotationSchedule;
        }

        Service& setLogRetention(int64 milliseconds) noexcept
        {
            m_config.logRetentionMs = milliseconds > 0 ? milliseconds : 0;
            return *this;
        }

        template <typename Rep, typename Period> Service& setLogRetention(std::chrono::duration<Rep, Period> d) noexcept
        {
            const int64 ms = std::chrono::duration_cast<std::chrono::milliseconds>(d).count();
            m_config.logRetentionMs = ms > 0 ? ms : 0;
            return *this;
        }

        int64 logRetentionMs() const noexcept
        {
            return m_config.logRetentionMs;
        }

        Service& applyLoggingSettings(const Settings& settings, StringView group = "logging")
        {
            if (settings.status() != Settings::NoError)
                return *this;

            LoggingCategory::loadFilterRules(settings, group);

            String cleanGroup = group.toString().trimmed();
            while (cleanGroup.startsWith('/'))
                cleanGroup = cleanGroup.mid(1);
            while (cleanGroup.endsWith('/'))
                cleanGroup.chop(1);

            const String prefix = cleanGroup.isEmpty() ? String() : (cleanGroup + "/");
            auto parseLevelStr = [](StringView raw, LogLevel fallback) -> LogLevel
            {
                const String lower = raw.toString().trimmed().toLower();
                if (lower == "debug")
                    return LogLevel::Debug;
                if (lower == "info")
                    return LogLevel::Info;
                if (lower == "warning" || lower == "warn")
                    return LogLevel::Warning;
                if (lower == "critical" || lower == "error")
                    return LogLevel::Critical;
                return fallback;
            };

            if (settings.contains(prefix + "min_level"))
                m_config.minLogLevel = parseLevelStr(
                    settings.value(prefix + "min_level").toString(), m_config.minLogLevel
                );

            if (settings.contains(prefix + "file_level"))
                m_config.fileLogLevel = parseLevelStr(
                    settings.value(prefix + "file_level").toString(), m_config.fileLogLevel
                );

            if (settings.contains(prefix + "system_level"))
                m_config.systemLogLevel = parseLevelStr(
                    settings.value(prefix + "system_level").toString(), m_config.systemLogLevel
                );

            const String maxSizeKey = settings.contains(prefix + "max_size") ? (prefix + "max_size")
                                                                             : (prefix + "max_file_size");
            if (settings.contains(maxSizeKey))
            {
                bool okSize = false;
                const uint64 parsed = parseByteSize(settings.value(maxSizeKey).toString(), &okSize);
                if (okSize)
                    m_config.maxLogFileSize = parsed;
            }

            const String maxFilesKey = settings.contains(prefix + "max_files") ? (prefix + "max_files")
                                                                               : (prefix + "backup_count");
            if (settings.contains(maxFilesKey))
            {
                bool okCount = false;
                const int count = settings.value(maxFilesKey).toInt(&okCount);
                if (okCount && count > 0)
                    m_config.maxLogFiles = count;
            }

            const String compressKey = settings.contains(prefix + "compress") ? (prefix + "compress")
                                                                              : (prefix + "compress_rotated");
            if (settings.contains(compressKey))
                m_config.compressRotatedLogs = settings.value(compressKey).toBool();

            const String maxAgeKey = settings.contains(prefix + "max_age") ? (prefix + "max_age")
                                                                           : (prefix + "rotation_interval");
            if (settings.contains(maxAgeKey))
            {
                const String rawAge = settings.value(maxAgeKey).toString().trimmed().toLower();
                if (rawAge == "hourly")
                {
                    m_config.rotationSchedule = LogRotationSchedule::Hourly;
                    m_config.maxLogFileAgeMs = 0;
                }
                else if (rawAge == "daily")
                {
                    m_config.rotationSchedule = LogRotationSchedule::Daily;
                    m_config.maxLogFileAgeMs = 0;
                }
                else if (rawAge == "weekly")
                {
                    m_config.rotationSchedule = LogRotationSchedule::Weekly;
                    m_config.maxLogFileAgeMs = 0;
                }
                else if (rawAge == "none" || rawAge == "off" || rawAge == "0")
                {
                    m_config.rotationSchedule = LogRotationSchedule::None;
                    m_config.maxLogFileAgeMs = 0;
                }
                else
                {
                    bool okAge = false;
                    const int64 ageMs = parseDurationMs(rawAge, &okAge);
                    if (okAge)
                    {
                        m_config.maxLogFileAgeMs = ageMs;
                        m_config.rotationSchedule = LogRotationSchedule::None;
                    }
                }
            }

            const String retentionKey = settings.contains(prefix + "retention") ? (prefix + "retention")
                                                                                : (prefix + "max_retention");
            if (settings.contains(retentionKey))
            {
                bool okRet = false;
                const int64 retMs = parseDurationMs(settings.value(retentionKey).toString(), &okRet);
                if (okRet)
                    m_config.logRetentionMs = retMs;
            }

            return *this;
        }

        Service& setWatchdogInterval(int milliseconds) noexcept
        {
            m_config.watchdogIntervalMs = milliseconds;
            return *this;
        }

        int watchdogInterval() const noexcept
        {
            return m_config.watchdogIntervalMs;
        }

        static bool redirectStdIoToFile(StringView filePath)
        {
            if (filePath.trimmed().isEmpty())
                return false;
            const String path(filePath);
            const String parent = FileInfo(path).dirPath();
            if (!parent.isEmpty())
                Dir().mkpath(parent);
            FILE* outFp = std::freopen(path.c_str(), "a", stdout);
            FILE* errFp = std::freopen(path.c_str(), "a", stderr);
            return outFp != nullptr && errFp != nullptr;
        }

        static void installSystemLogHandler(String serviceName, String logFilePath = {}, bool alsoStderr = false)
        {
            ServiceConfig cfg;
            cfg.name = std::move(serviceName);
            cfg.logFilePath = std::move(logFilePath);
            cfg.systemLog = true;
            installConfiguredLogHandler(cfg, alsoStderr, nullptr);
        }

        void installConfiguredLogHandler(bool alsoStderr)
        {
            installConfiguredLogHandler(m_config, alsoStderr, this);
        }

        static void installConfiguredLogHandler(
            const ServiceConfig& initialCfg, bool alsoStderr, const Service* liveService = nullptr
        )
        {
            const String effectiveName = initialCfg.name.isEmpty() ? String("cute-service") : initialCfg.name;
            auto ensureParent = [](const String& filePath)
            {
                if (!filePath.isEmpty())
                {
                    const String parent = FileInfo(filePath).dirPath();
                    if (!parent.isEmpty())
                        Dir().mkpath(parent);
                }
            };
            ensureParent(initialCfg.logFilePath);
            ensureParent(initialCfg.errorLogFilePath);

            installMessageHandler(
                [effectiveName, initialCfg, alsoStderr, liveService](
                    MsgType type, const MessageContext& ctx, const String& msg
                )
                {
                    const ServiceConfig& cfg = liveService ? liveService->m_config : initialCfg;
                    const int lvl = static_cast<int>(type);
                    if (lvl < static_cast<int>(cfg.minLogLevel))
                        return;

                    const bool hasCustomCat = ctx.category && ctx.category[0] != '\0' &&
                                              std::strcmp(ctx.category, "default") != 0;

                    String formattedMsg;
                    if (hasCustomCat)
                    {
                        formattedMsg.append('[');
                        formattedMsg.append(ctx.category);
                        formattedMsg.append("] ");
                    }
                    formattedMsg.append(msg);

                    if (cfg.systemLog && lvl >= static_cast<int>(cfg.systemLogLevel))
                    {
                        writeSystemLogEntry(effectiveName, type, formattedMsg);
                    }

                    auto pruneExpiredArchives = [&](const String& targetPath, const DateTime& nowDt)
                    {
                        if (cfg.logRetentionMs <= 0)
                            return;
                        const FileInfo baseInfo(targetPath);
                        const String dirPath = baseInfo.dirPath();
                        const String baseName = baseInfo.fileName();
                        if (dirPath.isEmpty() || baseName.isEmpty())
                            return;

                        const String archivePrefix = baseName + ".";
                        const StringList entries = Dir(dirPath).entryList(Dir::Files | Dir::NoDotAndDotDot);
                        for (const auto& entry : entries)
                        {
                            if (!entry.startsWith(archivePrefix))
                                continue;
                            const String archivePath = dirPath + "/" + entry;
                            const FileInfo archInfo(archivePath);
                            const DateTime modDt = archInfo.lastModified();
                            if (modDt.isValid() && modDt.msecsTo(nowDt) > cfg.logRetentionMs)
                                File::remove(archivePath);
                        }
                    };

                    auto rotateLogFileIfNeeded = [&](const String& targetPath, uint64 incomingBytes)
                    {
                        const DateTime nowDt = DateTime::now();
                        const FileInfo info(targetPath);
                        if (!info.exists())
                            return;

                        bool shouldRotate = false;
                        if (cfg.maxLogFileSize > 0)
                        {
                            const uint64 currentSize = static_cast<uint64>(info.size() > 0 ? info.size() : 0);
                            if (currentSize + incomingBytes > cfg.maxLogFileSize)
                                shouldRotate = true;
                        }

                        if (!shouldRotate &&
                            (cfg.maxLogFileAgeMs > 0 || cfg.rotationSchedule != LogRotationSchedule::None))
                        {
                            const DateTime refDt = info.birthTime().isValid() ? info.birthTime() : info.lastModified();
                            if (refDt.isValid())
                            {
                                if (cfg.maxLogFileAgeMs > 0 && refDt.msecsTo(nowDt) >= cfg.maxLogFileAgeMs)
                                {
                                    shouldRotate = true;
                                }
                                else if (cfg.rotationSchedule == LogRotationSchedule::Hourly)
                                {
                                    shouldRotate =
                                        (refDt.date() != nowDt.date() || refDt.time().hour() != nowDt.time().hour());
                                }
                                else if (cfg.rotationSchedule == LogRotationSchedule::Daily)
                                {
                                    shouldRotate = (refDt.date() != nowDt.date());
                                }
                                else if (cfg.rotationSchedule == LogRotationSchedule::Weekly)
                                {
                                    int refYear = 0;
                                    int nowYear = 0;
                                    shouldRotate =
                                        (refDt.date().weekNumber(&refYear) != nowDt.date().weekNumber(&nowYear) ||
                                         refYear != nowYear);
                                }
                            }
                        }

                        if (!shouldRotate)
                            return;

                        pruneExpiredArchives(targetPath, nowDt);

                        const int keepCount = cfg.maxLogFiles > 0 ? cfg.maxLogFiles : 1;
                        const String archiveSuffix = cfg.compressRotatedLogs ? String(".gz") : String();

                        const String oldestPath = targetPath + "." + String::number(keepCount) + archiveSuffix;
                        File::remove(oldestPath);
                        File::remove(targetPath + "." + String::number(keepCount));

                        for (int idx = keepCount - 1; idx >= 1; --idx)
                        {
                            const String src = targetPath + "." + String::number(idx) + archiveSuffix;
                            const String dst = targetPath + "." + String::number(idx + 1) + archiveSuffix;
                            if (FileInfo(src).exists())
                            {
                                File::remove(dst);
                                File::rename(src, dst);
                            }
                        }

                        if (cfg.compressRotatedLogs)
                        {
                            const ByteArray rawBytes = File::readFile(targetPath);
                            const ByteArray gzBytes = rawBytes.compressed(CompressionFormat::Gzip);
                            const String firstGzPath = targetPath + ".1.gz";
                            File::remove(firstGzPath);
                            File gzOut(firstGzPath);
                            if (gzOut.open(File::WriteOnly))
                            {
                                const bool okWrite = gzOut.writeBytes(gzBytes);
                                gzOut.close();
                                if (okWrite)
                                {
                                    File::remove(targetPath);
                                    return;
                                }
                            }
                        }

                        const String firstPlainPath = targetPath + ".1";
                        File::remove(firstPlainPath);
                        File::rename(targetPath, firstPlainPath);
                    };

                    auto appendLineToFile = [&](const String& targetPath)
                    {
                        if (targetPath.isEmpty())
                            return;
                        String line = DateTime::now().toIsoString();
                        line.append(' ');
                        line.append(DebugDetail::levelPrefix(type));
                        line.append(formattedMsg);
                        line.append('\n');

                        MutexLocker fileLock(logFileMutex());
                        rotateLogFileIfNeeded(targetPath, static_cast<uint64>(line.size()));
                        File f(targetPath);
                        if (f.open(File::Append))
                        {
                            f.write(line);
                            f.close();
                        }
                    };

                    if (!cfg.logFilePath.isEmpty() && lvl >= static_cast<int>(cfg.fileLogLevel))
                        appendLineToFile(cfg.logFilePath);

                    if (!cfg.errorLogFilePath.isEmpty() && type == CriticalMsg)
                        appendLineToFile(cfg.errorLogFilePath);

                    if (alsoStderr)
                        eprintln("{}{}", DebugDetail::levelPrefix(type), formattedMsg);
                }
            );
        }

        static void restoreDefaultLogHandler()
        {
            installMessageHandler(nullptr);
        }

        static bool isRunningAsService() noexcept
        {
#ifdef _WIN32
            return winStatusHandle() != nullptr;
#else
            return !Env::get("NOTIFY_SOCKET").isEmpty() || !Env::get("INVOCATION_ID").isEmpty() || ::getppid() == 1;
#endif
        }

        Service& onStart(StartCallback cb)
        {
            m_onStart = std::move(cb);
            return *this;
        }

        template <typename Fn>

        requires std::invocable<Fn> && std::is_void_v<std::invoke_result_t<Fn>> Service& onStart(Fn&& cb)
        {
            m_onStart = [fn = std::forward<Fn>(cb)]() mutable
            {
                fn();
                return true;
            };
            return *this;
        }

        Service& onStop(StopCallback cb)
        {
            m_onStop = std::move(cb);
            return *this;
        }

        Service& onReload(EventCallback cb)
        {
            m_onReload = std::move(cb);
            return *this;
        }

        Service& onPause(EventCallback cb)
        {
            m_onPause = std::move(cb);
            return *this;
        }

        Service& onContinue(EventCallback cb)
        {
            m_onContinue = std::move(cb);
            return *this;
        }

        template <typename Fn>

        requires std::invocable<Fn, SystemSignal> &&(!std::invocable<Fn, const SignalEvent&>)Service& onSignal(Fn&& cb)
        {
            m_onSignal = std::forward<Fn>(cb);
            return *this;
        }

        template <typename Fn>

        requires std::invocable<Fn, const SignalEvent&> Service& onSignal(Fn&& cb)
        {
            m_onSignalEvent = std::forward<Fn>(cb);
            return *this;
        }

        ServiceState state() const noexcept
        {
            return static_cast<ServiceState>(m_state.load());
        }

        bool isRunning() const noexcept
        {
            return state() == ServiceState::Running;
        }

        bool isPaused() const noexcept
        {
            return state() == ServiceState::Paused;
        }

        static void installSignalHandlers() noexcept
        {
            std::signal(SIGINT, &Service::posixSignalTrampoline);
            std::signal(SIGTERM, &Service::posixSignalTrampoline);
#ifdef SIGHUP
            std::signal(SIGHUP, &Service::posixSignalTrampoline);
#endif
#ifdef SIGTSTP
            std::signal(SIGTSTP, &Service::posixSignalTrampoline);
#endif
#ifdef SIGCONT
            std::signal(SIGCONT, &Service::posixSignalTrampoline);
#endif
#ifdef SIGUSR1
            std::signal(SIGUSR1, &Service::posixSignalTrampoline);
#endif
#ifdef SIGUSR2
            std::signal(SIGUSR2, &Service::posixSignalTrampoline);
#endif
#ifdef _WIN32
            ::SetConsoleCtrlHandler(&Service::winConsoleCtrlHandler, TRUE);
#endif
        }

        static void triggerSignal(SystemSignal sig, int nativeCode = 0, uint32 customCode = 0) noexcept
        {
            switch (sig)
            {
                case SystemSignal::Interrupt:
                    pendingInterruptNative().store(nativeCode);
                    pendingInterrupt().store(true);
                    pendingStop().store(true);
                    Application::quit(0);
                    break;
                case SystemSignal::Terminate:
                    pendingTerminateNative().store(nativeCode);
                    pendingTerminate().store(true);
                    pendingStop().store(true);
                    Application::quit(0);
                    break;
                case SystemSignal::Reload:
                    pendingReloadNative().store(nativeCode);
                    pendingReload().store(true);
                    break;
                case SystemSignal::Pause:
                    pendingPauseNative().store(nativeCode);
                    pendingPause().store(true);
                    break;
                case SystemSignal::Continue:
                    pendingContinueNative().store(nativeCode);
                    pendingContinue().store(true);
                    break;
                case SystemSignal::User1:
                    pendingUser1Native().store(nativeCode);
                    pendingUser1().store(true);
                    break;
                case SystemSignal::User2:
                    pendingUser2Native().store(nativeCode);
                    pendingUser2().store(true);
                    break;
                case SystemSignal::Custom:
                    pendingCustomNative().store(nativeCode);
                    pendingCustomCode().store(customCode);
                    pendingCustom().store(true);
                    break;
            }
        }

        static void triggerCustomControl(uint32 customCode, int nativeCode = 0) noexcept
        {
            triggerSignal(SystemSignal::Custom, nativeCode, customCode);
        }

        static bool notifySystemd(StringView message) noexcept
        {
#ifdef _WIN32
            (void)message;
            return false;
#else
            const String socketPath = Env::get("NOTIFY_SOCKET");
            if (socketPath.isEmpty())
                return false;

#ifdef SOCK_CLOEXEC
            const int fd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
#else
            const int fd = ::socket(AF_UNIX, SOCK_DGRAM, 0);
#endif
            if (fd < 0)
                return false;

            struct sockaddr_un addr
            {
            };

            addr.sun_family = AF_UNIX;
            const sizetype maxLen = sizeof(addr.sun_path) - 1;
            if (socketPath.size() > maxLen)
            {
                ::close(fd);
                return false;
            }

            if (socketPath.startsWith('@'))
            {
                addr.sun_path[0] = '\0';
                for (sizetype i = 1; i < socketPath.size(); ++i)
                    addr.sun_path[i] = socketPath[i];
                const socklen_t addrLen = static_cast<socklen_t>(
                    offsetof(struct sockaddr_un, sun_path) + socketPath.size()
                );
                const ssize_t sent = ::sendto(
                    fd, message.data(), message.size(), 0, reinterpret_cast<const struct sockaddr*>(&addr), addrLen
                );
                ::close(fd);
                return sent == static_cast<ssize_t>(message.size());
            }

            for (sizetype i = 0; i < socketPath.size(); ++i)
                addr.sun_path[i] = socketPath[i];
            addr.sun_path[socketPath.size()] = '\0';

            const ssize_t sent = ::sendto(
                fd,
                message.data(),
                message.size(),
                0,
                reinterpret_cast<const struct sockaddr*>(&addr),
                static_cast<socklen_t>(sizeof(addr))
            );
            ::close(fd);
            return sent == static_cast<ssize_t>(message.size());
#endif
        }

        static bool notifyReady(StringView statusText = {})
        {
            if (statusText.isEmpty())
                return notifySystemd("READY=1");
            String payload("READY=1\nSTATUS=");
            payload.append(statusText);
            return notifySystemd(payload);
        }

        static bool notifyReloading(StringView statusText = {})
        {
            if (statusText.isEmpty())
                return notifySystemd("RELOADING=1");
            String payload("RELOADING=1\nSTATUS=");
            payload.append(statusText);
            return notifySystemd(payload);
        }

        static bool notifyStopping(StringView statusText = {})
        {
            if (statusText.isEmpty())
                return notifySystemd("STOPPING=1");
            String payload("STOPPING=1\nSTATUS=");
            payload.append(statusText);
            return notifySystemd(payload);
        }

        static bool notifyWatchdog() noexcept
        {
            return notifySystemd("WATCHDOG=1");
        }

        void stop(int returnCode = 0) noexcept
        {
            m_exitCode.store(returnCode);
            pendingStop().store(true);
            Application::quit(returnCode);
        }

        int runConsole(int pollIntervalMs = 20)
        {
            if (pollIntervalMs <= 0)
                pollIntervalMs = 10;

            clearPendingSignals();
            installSignalHandlers();

            {
                MutexLocker lock(stateMutex());
                activeService() = this;
            }

            if (m_config.systemLog || !m_config.logFilePath.isEmpty() || !m_config.errorLogFilePath.isEmpty())
            {
                const bool echoStderr = !isRunningAsService();
                installConfiguredLogHandler(echoStderr);
            }

            m_exitCode.store(0);
            m_state.store(static_cast<int>(ServiceState::Starting));

            if (m_onStart && !m_onStart())
            {
                m_state.store(static_cast<int>(ServiceState::Stopped));
                return 1;
            }

            m_state.store(static_cast<int>(ServiceState::Running));
            notifyReady("Running");

            const int effectiveWatchdogMs = resolveWatchdogIntervalMs(m_config.watchdogIntervalMs);
            ElapsedTimer watchdogTimer;
            if (effectiveWatchdogMs > 0)
                watchdogTimer.start();

            while (!pendingStop().load() && !Application::isQuitRequested())
            {
                dispatchPendingEvents();
                if (effectiveWatchdogMs > 0 && watchdogTimer.elapsed() >= effectiveWatchdogMs)
                {
                    notifyWatchdog();
                    watchdogTimer.restart();
                }
                Thread::msleep(pollIntervalMs);
            }

            dispatchPendingEvents();
            m_state.store(static_cast<int>(ServiceState::Stopping));
            notifyStopping("Stopping");

            if (m_onStop)
                m_onStop();

            m_state.store(static_cast<int>(ServiceState::Stopped));
            return m_exitCode.load();
        }

        int run(int argc, char** argv, int pollIntervalMs = 20)
        {
            Application app(argc, argv);
            if (m_config.name.isEmpty())
                m_config.name = Application::applicationName();
            if (m_config.displayName.isEmpty())
                m_config.displayName = m_config.name;
            if (m_config.executablePath.isEmpty())
                m_config.executablePath = Application::applicationFilePath();

            int cliExit = 0;
            bool forceConsole = false;
            if (handleCommandLine(argc, argv, &cliExit, &forceConsole))
                return cliExit;

#ifdef _WIN32
            if (!forceConsole)
            {
                {
                    MutexLocker lock(stateMutex());
                    activeService() = this;
                    winPollIntervalMs().store(pollIntervalMs > 0 ? pollIntervalMs : 20);
                }
                const std::wstring wName = toWide(m_config.name);
                SERVICE_TABLE_ENTRYW dispatchTable[] = {
                    {const_cast<LPWSTR>(wName.c_str()), &Service::winServiceMain}, {nullptr, nullptr}};
                if (::StartServiceCtrlDispatcherW(dispatchTable))
                    return m_exitCode.load();

                if (::GetLastError() != ERROR_FAILED_SERVICE_CONTROLLER_CONNECT)
                    return 1;
            }
#else
            (void)forceConsole;
#endif
            return runConsole(pollIntervalMs);
        }

        bool handleCommandLine(int argc, char** argv, int* exitCodeOut = nullptr, bool* forceConsoleOut = nullptr)
        {
            if (m_config.name.isEmpty())
                m_config.name = Application::applicationName();
            if (m_config.displayName.isEmpty())
                m_config.displayName = m_config.name;
            if (m_config.executablePath.isEmpty())
                m_config.executablePath = Application::applicationFilePath();

            for (int i = 1; i < argc; ++i)
            {
                if (argv[i] == nullptr)
                    continue;
                const StringView arg(argv[i]);
                if (arg == "--console" || arg == "-c")
                {
                    if (forceConsoleOut)
                        *forceConsoleOut = true;
                }
                else if (arg == "--install" || arg == "--install-service")
                {
                    String err;
                    const bool ok = install(m_config, &err);
                    if (!ok && !err.isEmpty())
                        eprintln("Service install failed: {}", err);
                    if (exitCodeOut)
                        *exitCodeOut = ok ? 0 : 1;
                    return true;
                }
                else if (arg == "--uninstall" || arg == "--uninstall-service")
                {
                    String err;
                    const bool ok = uninstall(m_config.name, m_config.userScope, &err);
                    if (!ok && !err.isEmpty())
                        eprintln("Service uninstall failed: {}", err);
                    if (exitCodeOut)
                        *exitCodeOut = ok ? 0 : 1;
                    return true;
                }
                else if (arg == "--start" || arg == "--start-service")
                {
                    String err;
                    const bool ok = startService(m_config.name, m_config.userScope, &err);
                    if (!ok && !err.isEmpty())
                        eprintln("Service start failed: {}", err);
                    if (exitCodeOut)
                        *exitCodeOut = ok ? 0 : 1;
                    return true;
                }
                else if (arg == "--stop" || arg == "--stop-service")
                {
                    String err;
                    const bool ok = stopService(m_config.name, m_config.userScope, &err);
                    if (!ok && !err.isEmpty())
                        eprintln("Service stop failed: {}", err);
                    if (exitCodeOut)
                        *exitCodeOut = ok ? 0 : 1;
                    return true;
                }
                else if (arg == "--status" || arg == "--service-status")
                {
                    const bool inst = isInstalled(m_config.name, m_config.userScope);
                    const bool runFlag = inst && isServiceRunning(m_config.name, m_config.userScope);
                    println("{}: installed={}, running={}", m_config.name, inst ? "yes" : "no", runFlag ? "yes" : "no");
                    if (exitCodeOut)
                        *exitCodeOut = runFlag ? 0 : (inst ? 3 : 4);
                    return true;
                }
            }
            return false;
        }

        static String generateSystemdUnit(const ServiceConfig& cfg)
        {
            const String svcName = cfg.name.isEmpty() ? Application::applicationName() : cfg.name;
            const String disp = cfg.displayName.isEmpty() ? svcName : cfg.displayName;
            const String exe = cfg.executablePath.isEmpty() ? Application::applicationFilePath()
                                                            : cfg.executablePath;

            String execLine = quotePosixArg(exe);
            for (const auto& a : cfg.arguments)
            {
                execLine.append(' ');
                execLine.append(quotePosixArg(a));
            }

            String afterLine("network-online.target");
            String requiresLine;
            for (const auto& dep : cfg.dependencies)
            {
                if (dep.trimmed().isEmpty())
                    continue;
                afterLine.append(' ');
                afterLine.append(dep.trimmed());
                if (!requiresLine.isEmpty())
                    requiresLine.append(' ');
                requiresLine.append(dep.trimmed());
            }

            String out;
            out.append("[Unit]\n");
            out.append("Description=").append(disp).append("\n");
            out.append("After=").append(afterLine).append("\n");
            out.append("Wants=network-online.target\n");
            if (!requiresLine.isEmpty())
                out.append("Requires=").append(requiresLine).append("\n");
            out.append("\n[Service]\n");
            out.append("Type=notify\n");
            if (!cfg.account.trimmed().isEmpty())
                out.append("User=").append(cfg.account.trimmed()).append("\n");
            out.append("ExecStart=").append(execLine).append("\n");
            out.append("ExecReload=/bin/kill -HUP $MAINPID\n");
            out.append("Restart=on-failure\n");
            out.append("RestartSec=3\n");
            if (cfg.watchdogIntervalMs > 0)
            {
                const int sec = (cfg.watchdogIntervalMs * 2 + 999) / 1000;
                out.append("WatchdogSec=").append(String::number(sec)).append("s\n");
            }
            if (!cfg.workingDirectory.isEmpty())
                out.append("WorkingDirectory=").append(cfg.workingDirectory).append("\n");
            out.append("\n[Install]\n");
            out.append("WantedBy=").append(cfg.userScope ? "default.target\n" : "multi-user.target\n");
            return out;
        }

        static bool install(const ServiceConfig& rawCfg, String* errorOut = nullptr)
        {
            ServiceConfig cfg = rawCfg;
            if (cfg.displayName.isEmpty())
                cfg.displayName = cfg.name;
            if (cfg.executablePath.isEmpty())
                cfg.executablePath = Application::applicationFilePath();

            if (cfg.name.isEmpty() || cfg.executablePath.isEmpty())
            {
                if (errorOut)
                    *errorOut = "Service name or executable path is empty";
                return false;
            }

#ifdef _WIN32
            SC_HANDLE scm = ::OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE);
            if (!scm)
            {
                if (errorOut)
                    *errorOut = winErrorString(::GetLastError());
                return false;
            }

            String cmdLine = "\"" + cfg.executablePath + "\"";
            for (const auto& arg : cfg.arguments)
            {
                cmdLine.append(" \"");
                cmdLine.append(arg);
                cmdLine.append('"');
            }

            DWORD startMode = SERVICE_AUTO_START;
            if (cfg.startType == ServiceStartType::ManualStart)
                startMode = SERVICE_DEMAND_START;
            else if (cfg.startType == ServiceStartType::Disabled)
                startMode = SERVICE_DISABLED;

            const std::wstring wName = toWide(cfg.name);
            const std::wstring wDisp = toWide(cfg.displayName);
            const std::wstring wCmd = toWide(cmdLine);

            std::wstring wDeps;
            for (const auto& dep : cfg.dependencies)
            {
                const String trimmed = dep.trimmed();
                if (trimmed.isEmpty())
                    continue;
                wDeps.append(toWide(trimmed));
                wDeps.push_back(L'\0');
            }
            if (!wDeps.empty())
                wDeps.push_back(L'\0');

            const std::wstring wAccount = toWide(cfg.account.trimmed());

            SC_HANDLE svc = ::CreateServiceW(
                scm,
                wName.c_str(),
                wDisp.c_str(),
                SERVICE_ALL_ACCESS,
                SERVICE_WIN32_OWN_PROCESS,
                startMode,
                SERVICE_ERROR_NORMAL,
                wCmd.c_str(),
                nullptr,
                nullptr,
                wDeps.empty() ? nullptr : wDeps.c_str(),
                wAccount.empty() ? nullptr : wAccount.c_str(),
                nullptr
            );

            if (!svc)
            {
                const DWORD err = ::GetLastError();
                ::CloseServiceHandle(scm);
                if (errorOut)
                    *errorOut = winErrorString(err);
                return false;
            }

            if (!cfg.description.isEmpty())
            {
                std::wstring wDesc = toWide(cfg.description);
                SERVICE_DESCRIPTIONW sd{};
                sd.lpDescription = wDesc.data();
                ::ChangeServiceConfig2W(svc, SERVICE_CONFIG_DESCRIPTION, &sd);
            }

            ::CloseServiceHandle(svc);
            ::CloseServiceHandle(scm);
            return true;
#elif defined(__APPLE__)
            const String dirPath = cfg.userScope ? (Dir::homePath() + "/Library/LaunchAgents")
                                                 : String("/Library/LaunchDaemons");
            if (!Dir().mkpath(dirPath))
            {
                if (errorOut)
                    *errorOut = "Failed to create LaunchAgents/LaunchDaemons directory";
                return false;
            }
            const String plistPath = dirPath + "/" + cfg.name + ".plist";
            String plist;
            plist.append("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
            plist.append("<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                         "\"http://apple.com\">\n");
            plist.append("<plist version=\"1.0\">\n<dict>\n");
            plist.append("  <key>Label</key>\n  <string>").append(cfg.name).append("</string>\n");
            plist.append("  <key>ProgramArguments</key>\n  <array>\n");
            plist.append("    <string>").append(cfg.executablePath).append("</string>\n");
            for (const auto& a : cfg.arguments)
                plist.append("    <string>").append(a).append("</string>\n");
            plist.append("  </array>\n");
            plist.append("  <key>RunAtLoad</key>\n  <")
                .append(cfg.startType == ServiceStartType::AutoStart ? "true" : "false")
                .append("/>\n");
            if (!cfg.workingDirectory.isEmpty())
                plist.append("  <key>WorkingDirectory</key>\n  <string>")
                    .append(cfg.workingDirectory)
                    .append("</string>\n");
            plist.append("</dict>\n</plist>\n");

            if (!File::writeText(plistPath, plist))
            {
                if (errorOut)
                    *errorOut = "Failed to write launchd plist: " + plistPath;
                return false;
            }
            return true;
#else
            const String unitDir = cfg.userScope ? (Dir::homePath() + "/.config/systemd/user")
                                                 : String("/etc/systemd/system");
            if (!Dir().mkpath(unitDir))
            {
                if (errorOut)
                    *errorOut = "Failed to create systemd unit directory: " + unitDir;
                return false;
            }

            const String unitPath = unitDir + "/" + cfg.name + ".service";
            if (!File::writeText(unitPath, generateSystemdUnit(cfg)))
            {
                if (errorOut)
                    *errorOut = "Failed to write systemd unit file: " + unitPath;
                return false;
            }

            StringList reloadArgs;
            if (cfg.userScope)
                reloadArgs.append("--user");
            reloadArgs.append("daemon-reload");
            (void)Run("systemctl", Args(reloadArgs));

            if (cfg.startType == ServiceStartType::AutoStart)
            {
                StringList enableArgs;
                if (cfg.userScope)
                    enableArgs.append("--user");
                enableArgs.append("enable");
                enableArgs.append(cfg.name + ".service");
                const ProcessResult res = Run("systemctl", Args(enableArgs));
                if (res.exitCode != 0)
                {
                    if (errorOut)
                        *errorOut = res.errorText().trimmed();
                    return false;
                }
            }
            return true;
#endif
        }

        static bool uninstall(StringView serviceName, bool userScope = false, String* errorOut = nullptr)
        {
            if (serviceName.isEmpty())
            {
                if (errorOut)
                    *errorOut = "Service name is empty";
                return false;
            }

#ifdef _WIN32
            (void)userScope;
            SC_HANDLE scm = ::OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
            if (!scm)
            {
                if (errorOut)
                    *errorOut = winErrorString(::GetLastError());
                return false;
            }
            const std::wstring wName = toWide(String(serviceName));
            constexpr DWORD kDeleteRight = 0x00010000L;
            SC_HANDLE svc = ::OpenServiceW(scm, wName.c_str(), SERVICE_STOP | kDeleteRight | SERVICE_QUERY_STATUS);
            if (!svc)
            {
                const DWORD err = ::GetLastError();
                ::CloseServiceHandle(scm);
                if (errorOut)
                    *errorOut = winErrorString(err);
                return false;
            }
            SERVICE_STATUS status{};
            ::ControlService(svc, SERVICE_CONTROL_STOP, &status);
            const BOOL ok = ::DeleteService(svc);
            const DWORD err = ok ? 0 : ::GetLastError();
            ::CloseServiceHandle(svc);
            ::CloseServiceHandle(scm);
            if (!ok && errorOut)
                *errorOut = winErrorString(err);
            return ok != FALSE;
#elif defined(__APPLE__)
            const String plistPath = (userScope ? (Dir::homePath() + "/Library/LaunchAgents")
                                                : String("/Library/LaunchDaemons")) +
                                     "/" + String(serviceName) + ".plist";
            (void)Run("launchctl", Args{"unload", plistPath});
            if (FileInfo(plistPath).exists() && !File::remove(plistPath))
            {
                if (errorOut)
                    *errorOut = "Failed to remove plist: " + plistPath;
                return false;
            }
            return true;
#else
            StringList disableArgs;
            if (userScope)
                disableArgs.append("--user");
            disableArgs.append("disable");
            disableArgs.append("--now");
            disableArgs.append(String(serviceName) + ".service");
            (void)Run("systemctl", Args(disableArgs));

            const String unitPath = (userScope ? (Dir::homePath() + "/.config/systemd/user")
                                               : String("/etc/systemd/system")) +
                                    "/" + String(serviceName) + ".service";
            if (FileInfo(unitPath).exists() && !File::remove(unitPath))
            {
                if (errorOut)
                    *errorOut = "Failed to remove unit file: " + unitPath;
                return false;
            }

            StringList reloadArgs;
            if (userScope)
                reloadArgs.append("--user");
            reloadArgs.append("daemon-reload");
            (void)Run("systemctl", Args(reloadArgs));
            return true;
#endif
        }

        static bool startService(StringView serviceName, bool userScope = false, String* errorOut = nullptr)
        {
            if (serviceName.isEmpty())
            {
                if (errorOut)
                    *errorOut = "Service name is empty";
                return false;
            }

#ifdef _WIN32
            (void)userScope;
            SC_HANDLE scm = ::OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
            if (!scm)
            {
                if (errorOut)
                    *errorOut = winErrorString(::GetLastError());
                return false;
            }
            const std::wstring wName = toWide(String(serviceName));
            SC_HANDLE svc = ::OpenServiceW(scm, wName.c_str(), SERVICE_START);
            if (!svc)
            {
                const DWORD err = ::GetLastError();
                ::CloseServiceHandle(scm);
                if (errorOut)
                    *errorOut = winErrorString(err);
                return false;
            }
            const BOOL ok = ::StartServiceW(svc, 0, nullptr);
            const DWORD err = ok ? 0 : ::GetLastError();
            ::CloseServiceHandle(svc);
            ::CloseServiceHandle(scm);
            if (!ok && errorOut)
                *errorOut = winErrorString(err);
            return ok != FALSE;
#elif defined(__APPLE__)
            (void)userScope;
            const ProcessResult res = Run("launchctl", Args{"start", String(serviceName)});
            if (res.exitCode != 0 && errorOut)
                *errorOut = res.errorText().trimmed();
            return res.exitCode == 0;
#else
            StringList args;
            if (userScope)
                args.append("--user");
            args.append("start");
            args.append(String(serviceName) + ".service");
            const ProcessResult res = Run("systemctl", Args(args));
            if (res.exitCode != 0 && errorOut)
                *errorOut = res.errorText().trimmed();
            return res.exitCode == 0;
#endif
        }

        static bool stopService(StringView serviceName, bool userScope = false, String* errorOut = nullptr)
        {
            if (serviceName.isEmpty())
            {
                if (errorOut)
                    *errorOut = "Service name is empty";
                return false;
            }

#ifdef _WIN32
            (void)userScope;
            SC_HANDLE scm = ::OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
            if (!scm)
            {
                if (errorOut)
                    *errorOut = winErrorString(::GetLastError());
                return false;
            }
            const std::wstring wName = toWide(String(serviceName));
            SC_HANDLE svc = ::OpenServiceW(scm, wName.c_str(), SERVICE_STOP);
            if (!svc)
            {
                const DWORD err = ::GetLastError();
                ::CloseServiceHandle(scm);
                if (errorOut)
                    *errorOut = winErrorString(err);
                return false;
            }
            SERVICE_STATUS status{};
            const BOOL ok = ::ControlService(svc, SERVICE_CONTROL_STOP, &status);
            const DWORD err = ok ? 0 : ::GetLastError();
            ::CloseServiceHandle(svc);
            ::CloseServiceHandle(scm);
            if (!ok && errorOut)
                *errorOut = winErrorString(err);
            return ok != FALSE;
#elif defined(__APPLE__)
            (void)userScope;
            const ProcessResult res = Run("launchctl", Args{"stop", String(serviceName)});
            if (res.exitCode != 0 && errorOut)
                *errorOut = res.errorText().trimmed();
            return res.exitCode == 0;
#else
            StringList args;
            if (userScope)
                args.append("--user");
            args.append("stop");
            args.append(String(serviceName) + ".service");
            const ProcessResult res = Run("systemctl", Args(args));
            if (res.exitCode != 0 && errorOut)
                *errorOut = res.errorText().trimmed();
            return res.exitCode == 0;
#endif
        }

        static bool isInstalled(StringView serviceName, bool userScope = false)
        {
            if (serviceName.isEmpty())
                return false;
#ifdef _WIN32
            (void)userScope;
            SC_HANDLE scm = ::OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
            if (!scm)
                return false;
            const std::wstring wName = toWide(String(serviceName));
            SC_HANDLE svc = ::OpenServiceW(scm, wName.c_str(), SERVICE_QUERY_STATUS);
            const bool found = (svc != nullptr);
            if (svc)
                ::CloseServiceHandle(svc);
            ::CloseServiceHandle(scm);
            return found;
#elif defined(__APPLE__)
            const String plistPath = (userScope ? (Dir::homePath() + "/Library/LaunchAgents")
                                                : String("/Library/LaunchDaemons")) +
                                     "/" + String(serviceName) + ".plist";
            return FileInfo(plistPath).exists();
#else
            const String unitPath = (userScope ? (Dir::homePath() + "/.config/systemd/user")
                                               : String("/etc/systemd/system")) +
                                    "/" + String(serviceName) + ".service";
            return FileInfo(unitPath).exists();
#endif
        }

        static bool isServiceRunning(StringView serviceName, bool userScope = false)
        {
            if (serviceName.isEmpty())
                return false;
#ifdef _WIN32
            (void)userScope;
            SC_HANDLE scm = ::OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
            if (!scm)
                return false;
            const std::wstring wName = toWide(String(serviceName));
            SC_HANDLE svc = ::OpenServiceW(scm, wName.c_str(), SERVICE_QUERY_STATUS);
            if (!svc)
            {
                ::CloseServiceHandle(scm);
                return false;
            }
            SERVICE_STATUS_PROCESS ssp{};
            DWORD needed = 0;
            const BOOL ok = ::QueryServiceStatusEx(
                svc, SC_STATUS_PROCESS_INFO, reinterpret_cast<LPBYTE>(&ssp), sizeof(ssp), &needed
            );
            ::CloseServiceHandle(svc);
            ::CloseServiceHandle(scm);
            return ok != FALSE && ssp.dwCurrentState == SERVICE_RUNNING;
#elif defined(__APPLE__)
            (void)userScope;
            const ProcessResult res = Run("launchctl", Args{"list", String(serviceName)});
            return res.exitCode == 0;
#else
            StringList args;
            if (userScope)
                args.append("--user");
            args.append("is-active");
            args.append("--quiet");
            args.append(String(serviceName) + ".service");
            return Run("systemctl", Args(args)).exitCode == 0;
#endif
        }

    private:
        void applyOption(DisplayName opt)
        {
            m_config.displayName = std::move(opt.value);
        }

        void applyOption(Description opt)
        {
            m_config.description = std::move(opt.value);
        }

        void applyOption(ServiceArgs opt)
        {
            m_config.arguments = std::move(opt.value);
        }

        void applyOption(ServiceWorkDir opt)
        {
            m_config.workingDirectory = std::move(opt.value);
        }

        void applyOption(AutoStart opt) noexcept
        {
            m_config.startType = opt.value;
        }

        void applyOption(ManualStart) noexcept
        {
            m_config.startType = ServiceStartType::ManualStart;
        }

        void applyOption(DisabledStart) noexcept
        {
            m_config.startType = ServiceStartType::Disabled;
        }

        void applyOption(ServiceStartType type) noexcept
        {
            m_config.startType = type;
        }

        void applyOption(UserScope opt) noexcept
        {
            m_config.userScope = opt.value;
        }

        void applyOption(Dependencies opt)
        {
            m_config.dependencies = std::move(opt.value);
        }

        void applyOption(ServiceAccount opt)
        {
            m_config.account = std::move(opt.value);
        }

        void applyOption(LogFile opt)
        {
            m_config.logFilePath = std::move(opt.value);
        }

        void applyOption(SystemLog opt) noexcept
        {
            m_config.systemLog = opt.value;
        }

        void applyOption(WatchdogInterval opt) noexcept
        {
            m_config.watchdogIntervalMs = opt.milliseconds;
        }

        void applyOption(AutoWatchdog) noexcept
        {
            if (m_config.watchdogIntervalMs == 0)
                m_config.watchdogIntervalMs = -1;
        }

        void applyOption(MinLogLevel opt) noexcept
        {
            m_config.minLogLevel = opt.value;
        }

        void applyOption(SystemLogLevel opt) noexcept
        {
            m_config.systemLogLevel = opt.value;
        }

        void applyOption(FileLogLevel opt) noexcept
        {
            m_config.fileLogLevel = opt.value;
        }

        void applyOption(ErrorLogFile opt)
        {
            m_config.errorLogFilePath = std::move(opt.value);
        }

        void applyOption(MaxLogFileSize opt) noexcept
        {
            m_config.maxLogFileSize = opt.bytes;
        }

        void applyOption(MaxLogFiles opt) noexcept
        {
            m_config.maxLogFiles = opt.count > 0 ? opt.count : 1;
        }

        void applyOption(CompressRotatedLogs opt) noexcept
        {
            m_config.compressRotatedLogs = opt.value;
        }

        void applyOption(MaxLogFileAge opt) noexcept
        {
            if (opt.schedule != LogRotationSchedule::None)
            {
                m_config.rotationSchedule = opt.schedule;
                m_config.maxLogFileAgeMs = 0;
            }
            else
            {
                m_config.maxLogFileAgeMs = opt.milliseconds > 0 ? opt.milliseconds : 0;
            }
        }

        void applyOption(LogRotationSchedule sched) noexcept
        {
            m_config.rotationSchedule = sched;
        }

        void applyOption(LogRetention opt) noexcept
        {
            m_config.logRetentionMs = opt.milliseconds > 0 ? opt.milliseconds : 0;
        }

        static int resolveWatchdogIntervalMs(int configuredMs) noexcept
        {
            if (configuredMs > 0)
                return configuredMs;
#ifndef _WIN32
            const String wdUsecStr = Env::get("WATCHDOG_USEC");
            if (!wdUsecStr.isEmpty())
            {
                bool ok = false;
                const uint64 usec = wdUsecStr.toULongLong(&ok);
                if (ok && usec > 0)
                {
                    const int halfMs = static_cast<int>(usec / 2000ULL);
                    return halfMs > 0 ? halfMs : 1;
                }
            }
#endif
            return 0;
        }

        static void writeSystemLogEntry(const String& serviceName, MsgType type, const String& msg)
        {
#ifdef _WIN32
            const std::wstring wName = toWide(serviceName);
            HANDLE hEventLog = ::RegisterEventSourceW(nullptr, wName.c_str());
            if (!hEventLog)
                return;

            WORD eventType = EVENTLOG_INFORMATION_TYPE;
            if (type == WarningMsg)
                eventType = EVENTLOG_WARNING_TYPE;
            else if (type == CriticalMsg)
                eventType = EVENTLOG_ERROR_TYPE;

            const std::wstring wMsg = toWide(msg);
            LPCWSTR strings[1] = {wMsg.c_str()};
            ::ReportEventW(hEventLog, eventType, 0, 0x1000, nullptr, 1, 0, strings, nullptr);
            ::DeregisterEventSource(hEventLog);
#else
            int priority = LOG_INFO;
            if (type == DebugMsg)
                priority = LOG_DEBUG;
            else if (type == WarningMsg)
                priority = LOG_WARNING;
            else if (type == CriticalMsg)
                priority = LOG_ERR;

            ::openlog(serviceName.c_str(), LOG_PID | LOG_NDELAY, LOG_DAEMON);
            ::syslog(priority, "%s", msg.c_str());
            ::closelog();
#endif
        }

        void emitSignalEvent(SystemSignal sig, int nativeCode, uint32 customCode = 0)
        {
            if (m_onSignal)
                m_onSignal(sig);
            if (m_onSignalEvent)
                m_onSignalEvent(SignalEvent{sig, nativeCode, customCode});
        }

        void dispatchPendingEvents()
        {
            if (pendingInterrupt().exchange(false))
                emitSignalEvent(SystemSignal::Interrupt, pendingInterruptNative().load());
            if (pendingTerminate().exchange(false))
                emitSignalEvent(SystemSignal::Terminate, pendingTerminateNative().load());
            if (pendingReload().exchange(false))
            {
                notifyReloading("Reloading configuration");
                if (m_onReload)
                    m_onReload();
                emitSignalEvent(SystemSignal::Reload, pendingReloadNative().load());
                notifyReady("Running");
            }
            if (pendingPause().exchange(false))
            {
                m_state.store(static_cast<int>(ServiceState::Paused));
                if (m_onPause)
                    m_onPause();
                emitSignalEvent(SystemSignal::Pause, pendingPauseNative().load());
            }
            if (pendingContinue().exchange(false))
            {
                m_state.store(static_cast<int>(ServiceState::Running));
                if (m_onContinue)
                    m_onContinue();
                emitSignalEvent(SystemSignal::Continue, pendingContinueNative().load());
            }
            if (pendingUser1().exchange(false))
                emitSignalEvent(SystemSignal::User1, pendingUser1Native().load(), 1u);
            if (pendingUser2().exchange(false))
                emitSignalEvent(SystemSignal::User2, pendingUser2Native().load(), 2u);
            if (pendingCustom().exchange(false))
            {
                emitSignalEvent(
                    SystemSignal::Custom, pendingCustomNative().load(), static_cast<uint32>(pendingCustomCode().load())
                );
            }
        }

        static void clearPendingSignals() noexcept
        {
            Application::resetQuit();
            pendingStop().store(false);
            pendingInterrupt().store(false);
            pendingTerminate().store(false);
            pendingReload().store(false);
            pendingPause().store(false);
            pendingContinue().store(false);
            pendingUser1().store(false);
            pendingUser2().store(false);
            pendingCustom().store(false);
        }

        static void posixSignalTrampoline(int sig) noexcept
        {
            switch (sig)
            {
                case SIGINT: triggerSignal(SystemSignal::Interrupt, sig); break;
                case SIGTERM: triggerSignal(SystemSignal::Terminate, sig); break;
#ifdef SIGHUP
                case SIGHUP: triggerSignal(SystemSignal::Reload, sig); break;
#endif
#ifdef SIGTSTP
                case SIGTSTP: triggerSignal(SystemSignal::Pause, sig); break;
#endif
#ifdef SIGCONT
                case SIGCONT: triggerSignal(SystemSignal::Continue, sig); break;
#endif
#ifdef SIGUSR1
                case SIGUSR1: triggerSignal(SystemSignal::User1, sig, 1u); break;
#endif
#ifdef SIGUSR2
                case SIGUSR2: triggerSignal(SystemSignal::User2, sig, 2u); break;
#endif
                default: break;
            }
        }

        static String quotePosixArg(StringView arg)
        {
            String out;
            out.append('"');
            for (sizetype i = 0; i < arg.size(); ++i)
            {
                const char c = arg[i];
                if (c == '"' || c == '\\' || c == '$' || c == '`')
                    out.append('\\');
                out.append(c);
            }
            out.append('"');
            return out;
        }

#ifdef _WIN32
        static std::wstring toWide(const String& utf8)
        {
            if (utf8.isEmpty())
                return {};
            const int len = ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
            if (len <= 0)
                return {};
            std::wstring out(static_cast<std::size_t>(len), L'\0');
            ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
            return out;
        }

        static String winErrorString(DWORD err)
        {
            LPWSTR buf = nullptr;
            const DWORD len = ::FormatMessageW(
                FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                nullptr,
                err,
                0,
                reinterpret_cast<LPWSTR>(&buf),
                0,
                nullptr
            );
            if (len == 0 || !buf)
                return String("Win32 error ") + String::number(static_cast<uint64>(err));
            const int utf8Len = ::WideCharToMultiByte(
                CP_UTF8, 0, buf, static_cast<int>(len), nullptr, 0, nullptr, nullptr
            );
            String res;
            if (utf8Len > 0)
            {
                res.resize(static_cast<sizetype>(utf8Len));
                ::WideCharToMultiByte(CP_UTF8, 0, buf, static_cast<int>(len), res.data(), utf8Len, nullptr, nullptr);
            }
            ::LocalFree(buf);
            return res.trimmed();
        }

        static BOOL WINAPI winConsoleCtrlHandler(DWORD ctrlType) noexcept
        {
            switch (ctrlType)
            {
                case CTRL_C_EVENT:
                case CTRL_BREAK_EVENT: triggerSignal(SystemSignal::Interrupt, static_cast<int>(ctrlType)); return TRUE;
                case CTRL_CLOSE_EVENT:
                case CTRL_LOGOFF_EVENT:
                case CTRL_SHUTDOWN_EVENT:
                    triggerSignal(SystemSignal::Terminate, static_cast<int>(ctrlType));
                    return TRUE;
                default: return FALSE;
            }
        }

        static void
        reportWinServiceStatus(DWORD currentState, DWORD win32ExitCode = NO_ERROR, DWORD waitHint = 0) noexcept
        {
            SERVICE_STATUS_HANDLE h = winStatusHandle();
            if (!h)
                return;
            SERVICE_STATUS st{};
            st.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
            st.dwCurrentState = currentState;
            st.dwWin32ExitCode = win32ExitCode;
            st.dwWaitHint = waitHint;
            st.dwCheckPoint = (currentState == SERVICE_START_PENDING || currentState == SERVICE_STOP_PENDING)
                                  ? ++winCheckPoint()
                                  : 0;
            st.dwControlsAccepted = (currentState == SERVICE_RUNNING || currentState == SERVICE_PAUSED)
                                        ? (SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN | SERVICE_ACCEPT_PAUSE_CONTINUE
                                          )
                                        : 0;
            ::SetServiceStatus(h, &st);
        }

        static DWORD WINAPI
        winServiceCtrlHandlerEx(DWORD control, DWORD /*eventType*/, LPVOID /*eventData*/, LPVOID /*context*/) noexcept
        {
            switch (control)
            {
                case SERVICE_CONTROL_STOP:
                case SERVICE_CONTROL_SHUTDOWN:
                    reportWinServiceStatus(SERVICE_STOP_PENDING, NO_ERROR, 5000);
                    triggerSignal(SystemSignal::Terminate, static_cast<int>(control));
                    return NO_ERROR;
                case SERVICE_CONTROL_PAUSE:
                    triggerSignal(SystemSignal::Pause, static_cast<int>(control));
                    reportWinServiceStatus(SERVICE_PAUSED);
                    return NO_ERROR;
                case SERVICE_CONTROL_CONTINUE:
                    triggerSignal(SystemSignal::Continue, static_cast<int>(control));
                    reportWinServiceStatus(SERVICE_RUNNING);
                    return NO_ERROR;
                case 128: triggerSignal(SystemSignal::Reload, static_cast<int>(control), 128u); return NO_ERROR;
                case SERVICE_CONTROL_INTERROGATE: return NO_ERROR;
                default:
                    if (control > 128 && control <= 255)
                    {
                        triggerSignal(SystemSignal::Custom, static_cast<int>(control), static_cast<uint32>(control));
                        return NO_ERROR;
                    }
                    return ERROR_CALL_NOT_IMPLEMENTED;
            }
        }

        static void WINAPI winServiceMain(DWORD /*argc*/, LPWSTR* /*argv*/)
        {
            Service* svc = nullptr;
            {
                MutexLocker lock(stateMutex());
                svc = activeService();
            }
            if (!svc)
                return;

            const std::wstring wName = toWide(svc->m_config.name);
            winStatusHandle(
            ) = ::RegisterServiceCtrlHandlerExW(wName.c_str(), &Service::winServiceCtrlHandlerEx, nullptr);
            if (!winStatusHandle())
                return;

            clearPendingSignals();
            if (svc->m_config.systemLog || !svc->m_config.logFilePath.isEmpty() ||
                !svc->m_config.errorLogFilePath.isEmpty())
                svc->installConfiguredLogHandler(false);

            svc->m_exitCode.store(0);
            svc->m_state.store(static_cast<int>(ServiceState::Starting));
            reportWinServiceStatus(SERVICE_START_PENDING, NO_ERROR, 3000);

            if (svc->m_onStart && !svc->m_onStart())
            {
                svc->m_state.store(static_cast<int>(ServiceState::Stopped));
                reportWinServiceStatus(SERVICE_STOPPED, ERROR_SERVICE_SPECIFIC_ERROR);
                return;
            }

            svc->m_state.store(static_cast<int>(ServiceState::Running));
            reportWinServiceStatus(SERVICE_RUNNING);

            const int pollMs = winPollIntervalMs().load();
            while (!pendingStop().load() && !CoreApplication::isQuitRequested())
            {
                svc->dispatchPendingEvents();
                Thread::msleep(pollMs);
            }

            svc->dispatchPendingEvents();
            svc->m_state.store(static_cast<int>(ServiceState::Stopping));
            reportWinServiceStatus(SERVICE_STOP_PENDING, NO_ERROR, 5000);

            if (svc->m_onStop)
                svc->m_onStop();

            svc->m_state.store(static_cast<int>(ServiceState::Stopped));
            const int code = svc->m_exitCode.load();
            reportWinServiceStatus(SERVICE_STOPPED, code == 0 ? NO_ERROR : ERROR_SERVICE_SPECIFIC_ERROR);
        }

        static SERVICE_STATUS_HANDLE& winStatusHandle() noexcept
        {
            static SERVICE_STATUS_HANDLE h = nullptr;
            return h;
        }

        static DWORD& winCheckPoint() noexcept
        {
            static DWORD cp = 0;
            return cp;
        }

        static AtomicInt& winPollIntervalMs() noexcept
        {
            static AtomicInt ms{20};
            return ms;
        }
#endif

        static Mutex& stateMutex()
        {
            static Mutex mtx;
            return mtx;
        }

        static Mutex& logFileMutex()
        {
            static Mutex mtx;
            return mtx;
        }

        static Service*& activeService() noexcept
        {
            static Service* ptr = nullptr;
            return ptr;
        }

        static AtomicBool& pendingStop() noexcept
        {
            static AtomicBool f{false};
            return f;
        }

        static AtomicBool& pendingInterrupt() noexcept
        {
            static AtomicBool f{false};
            return f;
        }

        static AtomicBool& pendingTerminate() noexcept
        {
            static AtomicBool f{false};
            return f;
        }

        static AtomicBool& pendingReload() noexcept
        {
            static AtomicBool f{false};
            return f;
        }

        static AtomicBool& pendingPause() noexcept
        {
            static AtomicBool f{false};
            return f;
        }

        static AtomicBool& pendingContinue() noexcept
        {
            static AtomicBool f{false};
            return f;
        }

        static AtomicBool& pendingUser1() noexcept
        {
            static AtomicBool f{false};
            return f;
        }

        static AtomicBool& pendingUser2() noexcept
        {
            static AtomicBool f{false};
            return f;
        }

        static AtomicBool& pendingCustom() noexcept
        {
            static AtomicBool f{false};
            return f;
        }

        static AtomicInt& pendingInterruptNative() noexcept
        {
            static AtomicInt v{0};
            return v;
        }

        static AtomicInt& pendingTerminateNative() noexcept
        {
            static AtomicInt v{0};
            return v;
        }

        static AtomicInt& pendingReloadNative() noexcept
        {
            static AtomicInt v{0};
            return v;
        }

        static AtomicInt& pendingPauseNative() noexcept
        {
            static AtomicInt v{0};
            return v;
        }

        static AtomicInt& pendingContinueNative() noexcept
        {
            static AtomicInt v{0};
            return v;
        }

        static AtomicInt& pendingUser1Native() noexcept
        {
            static AtomicInt v{0};
            return v;
        }

        static AtomicInt& pendingUser2Native() noexcept
        {
            static AtomicInt v{0};
            return v;
        }

        static AtomicInt& pendingCustomNative() noexcept
        {
            static AtomicInt v{0};
            return v;
        }

        static AtomicInt& pendingCustomCode() noexcept
        {
            static AtomicInt v{0};
            return v;
        }

        ServiceConfig m_config;
        StartCallback m_onStart;
        StopCallback m_onStop;
        EventCallback m_onReload;
        EventCallback m_onPause;
        EventCallback m_onContinue;
        SignalCallback m_onSignal;
        SignalEventCallback m_onSignalEvent;
        AtomicInt m_state{static_cast<int>(ServiceState::Stopped)};
        AtomicInt m_exitCode{0};
    };
} // namespace Kite
