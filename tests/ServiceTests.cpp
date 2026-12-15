#include <Kite/Core.h>

#include "TestAssert.h"

int main()
{
    ServiceConfig cfg;
    cfg.name = "cute-demo-daemon";
    cfg.displayName = "Kite Demo Daemon";
    cfg.description = "Wieloplatformowa usluga demonstracyjna Kite";
    cfg.executablePath = "/usr/local/bin/kite_demo";
    cfg.arguments = {"--port", "8080"};
    cfg.workingDirectory = "/var/lib/cute-demo";
    cfg.startType = ServiceStartType::AutoStart;
    cfg.userScope = true;

    const String unit = Service::generateSystemdUnit(cfg);
    assert(unit.contains("Description=Kite Demo Daemon"));
    assert(unit.contains("Type=notify"));
    assert(unit.contains("ExecStart=\"/usr/local/bin/kite_demo\" \"--port\" \"8080\""));
    assert(unit.contains("WorkingDirectory=/var/lib/cute-demo"));
    assert(unit.contains("WantedBy=default.target"));

    Service declarativeSvc(
        "cute-tag-demo",
        DisplayName{"Kite Tag Service"},
        Description{"Opis deklaratywny"},
        ServiceArgs{"--verbose"},
        ManualStart{},
        UserScope{true}
    );
    assert(declarativeSvc.serviceName() == "cute-tag-demo");
    assert(declarativeSvc.displayName() == "Kite Tag Service");
    assert(declarativeSvc.description() == "Opis deklaratywny");
    assert(declarativeSvc.config().arguments.size() == 1);
    assert(declarativeSvc.startType() == ServiceStartType::ManualStart);
    assert(declarativeSvc.isUserScope());

    Service svc(cfg);
    assert(svc.state() == ServiceState::Stopped);
    assert(!svc.isRunning());

    AtomicBool started{false};
    AtomicBool stopped{false};
    AtomicInt reloadCount{0};
    AtomicInt pauseCount{0};
    AtomicInt continueCount{0};
    AtomicInt signalEvents{0};

    svc.onStart(
           [&]()
           {
               started.store(true);
               return true;
           }
    )
        .onReload([&]() { reloadCount.fetch_add(1); })
        .onPause([&]() { pauseCount.fetch_add(1); })
        .onContinue([&]() { continueCount.fetch_add(1); })
        .onSignal([&](SystemSignal) { signalEvents.fetch_add(1); })
        .onStop([&]() { stopped.store(true); });

    auto driver = Thread::create(
        [&](Thread&)
        {
            while (!svc.isRunning())
                Thread::msleep(5);

            Service::triggerSignal(SystemSignal::Reload);
            while (reloadCount.load() < 1)
                Thread::msleep(5);

            Service::triggerSignal(SystemSignal::Pause);
            while (!svc.isPaused())
                Thread::msleep(5);

            Service::triggerSignal(SystemSignal::Continue);
            while (!svc.isRunning())
                Thread::msleep(5);

            svc.stop(0);
        }
    );

    driver->start();
    const int exitCode = svc.runConsole(5);
    driver->wait();

    assert(exitCode == 0);
    assert(started.load());
    assert(stopped.load());
    assert(reloadCount.load() == 1);
    assert(pauseCount.load() == 1);
    assert(continueCount.load() == 1);
    assert(signalEvents.load() == 3);
    assert(svc.state() == ServiceState::Stopped);

    static AtomicInt freeFnStartCount{0};
    static AtomicInt freeFnSignalCount{0};
    static AtomicInt capturedCustomCode{0};
    static AtomicInt capturedNativeCode{0};

    struct FreeCallbacks
    {
        static bool onStartFn()
        {
            freeFnStartCount.fetch_add(1);
            return true;
        }

        static void onSignalEventFn(const SignalEvent& ev)
        {
            freeFnSignalCount.fetch_add(1);
            if (ev.signal == SystemSignal::Custom)
            {
                capturedCustomCode.store(static_cast<int>(ev.customCode));
                capturedNativeCode.store(ev.nativeCode);
            }
        }
    };

    Service freeSvc("cute-free-fn-test");
    freeSvc.onStart(&FreeCallbacks::onStartFn).onSignal(&FreeCallbacks::onSignalEventFn);

    auto freeDriver = Thread::create(
        [&](Thread&)
        {
            while (!freeSvc.isRunning())
                Thread::msleep(5);

            Service::triggerSignal(SystemSignal::User1, 10);
            Service::triggerCustomControl(135u, 135);
            int waitedMs = 0;
            while (capturedCustomCode.load() != 135 && waitedMs < 2000)
            {
                Thread::msleep(5);
                waitedMs += 5;
            }

            freeSvc.stop(0);
        }
    );

    freeDriver->start();
    assert(freeSvc.runConsole(5) == 0);
    freeDriver->wait();

    assert(freeFnStartCount.load() == 1);
    assert(freeFnSignalCount.load() == 2);
    assert(capturedCustomCode.load() == 135);
    assert(capturedNativeCode.load() == 135);

    assert(!Service::isInstalled("cute-nonexistent-service-xyz-12345", true));
    assert(!Service::isServiceRunning("cute-nonexistent-service-xyz-12345", true));

    char arg0[] = "kite_service_test";
    char arg1[] = "--console";
    char* argv[] = {arg0, arg1, nullptr};
    int cliCode = -1;
    bool forceConsole = false;
    assert(!svc.handleCommandLine(2, argv, &cliCode, &forceConsole));
    assert(forceConsole);

    qunsetenv("NOTIFY_SOCKET");
    assert(!Service::notifyReady("Ready"));
    assert(!Service::notifyWatchdog());

    // 5. Dependencies, service account, WatchdogSec, and log redirection to file (LogFile)
    ServiceConfig prodCfg;
    prodCfg.name = "cute-prod-svc";
    prodCfg.displayName = "Kite Production Service";
    prodCfg.executablePath = "/usr/local/bin/kite_prod";
    prodCfg.dependencies = {"postgresql.service", "redis.service"};
    prodCfg.account = "cute-svc";
    prodCfg.watchdogIntervalMs = 5000;

    const String prodUnit = Service::generateSystemdUnit(prodCfg);
    assert(prodUnit.contains("After=network-online.target postgresql.service redis.service"));
    assert(prodUnit.contains("Wants=network-online.target"));
    assert(prodUnit.contains("Requires=postgresql.service redis.service"));
    assert(prodUnit.contains("User=cute-svc"));
    assert(prodUnit.contains("WatchdogSec=10s"));

    const String tmpLogPath = Dir::tempPath() + "/kite_service_log_" +
                              Uuid::createUuid().toString(Uuid::WithoutBraces) + ".log";
    Service loggedSvc(
        "cute-logged-svc",
        LogFile{tmpLogPath},
        WatchdogInterval{20},
        Dependencies{"Tcpip"},
        ServiceAccount{"NT AUTHORITY\\NetworkService"},
        ServiceStartType::ManualStart
    );
    assert(loggedSvc.config().dependencies.size() == 1);
    assert(loggedSvc.config().account == "NT AUTHORITY\\NetworkService");
    assert(loggedSvc.config().watchdogIntervalMs == 20);
    assert(loggedSvc.config().startType == ServiceStartType::ManualStart);

    Service autoSvc("cute-auto-svc", AutoStart{true});
    assert(autoSvc.config().startType == ServiceStartType::AutoStart);

    Service manualAutoSvc("cute-manual-auto-svc", AutoStart{false});
    assert(manualAutoSvc.config().startType == ServiceStartType::ManualStart);

    loggedSvc
        .onStart(
            [&]()
            {
                cInfo() << "Start uslugi z logiem plikowym";
                return true;
            }
        )
        .onStop([&]() { cWarning() << "Stop uslugi z logiem plikowym"; });

    auto logDriver = Thread::create(
        [&](Thread&)
        {
            while (!loggedSvc.isRunning())
                Thread::msleep(5);
            Thread::msleep(35);
            loggedSvc.stop(0);
        }
    );
    logDriver->start();
    assert(loggedSvc.runConsole(5) == 0);
    logDriver->wait();

    Service::restoreDefaultLogHandler();
    const String logContent = File::readText(tmpLogPath);
    assert(logContent.contains("[INFO] \"Start uslugi z logiem plikowym\""));
    assert(logContent.contains("[WARN] \"Stop uslugi z logiem plikowym\""));
    File::remove(tmpLogPath);

    // 6. Independent log levels (SystemLogLevel, FileLogLevel, ErrorLogFile) and categories
    const String mainLogPath = Dir::tempPath() + "/kite_svc_main_" + Uuid::createUuid().toString(Uuid::WithoutBraces) +
                               ".log";
    const String errLogPath = Dir::tempPath() + "/kite_svc_err_" + Uuid::createUuid().toString(Uuid::WithoutBraces) +
                              ".log";

    Service tieredSvc(
        "cute-tiered-svc",
        SystemLog{false},
        SystemLogLevel{LogLevel::Warning},
        LogFile{mainLogPath},
        FileLogLevel{LogLevel::Info},
        ErrorLogFile{errLogPath}
    );
    assert(tieredSvc.systemLogLevel() == LogLevel::Warning);
    assert(tieredSvc.fileLogLevel() == LogLevel::Info);

    tieredSvc
        .onStart(
            [&]()
            {
                cDebug("http") << "Ukryty debug przy FileLogLevel::Info";
                cInfo("http") << "Widoczne info z kategoria http";
                tieredSvc.setFileLogLevel(LogLevel::Debug);
                cDebug("http") << "Widoczny debug po zmianie progu w locie";
                cCritical("db") << "Krytyczny blad bazy danych";
                return true;
            }
        )
        .onStop([]() {});

    auto tierDriver = Thread::create(
        [&](Thread&)
        {
            while (!tieredSvc.isRunning())
                Thread::msleep(5);
            Thread::msleep(20);
            tieredSvc.stop(0);
        }
    );
    tierDriver->start();
    assert(tieredSvc.runConsole(5) == 0);
    tierDriver->wait();

    Service::restoreDefaultLogHandler();
    const String mainContent = File::readText(mainLogPath);
    const String errContent = File::readText(errLogPath);
    assert(!mainContent.contains("Ukryty debug przy FileLogLevel::Info"));
    assert(mainContent.contains("[INFO] [http] \"Widoczne info z kategoria http\""));
    assert(mainContent.contains("[DEBUG] [http] \"Widoczny debug po zmianie progu w locie\""));
    assert(mainContent.contains("[ERROR] [db] \"Krytyczny blad bazy danych\""));
    assert(!errContent.contains("Widoczne info z kategoria http"));
    assert(errContent.contains("[ERROR] [db] \"Krytyczny blad bazy danych\""));
    File::remove(mainLogPath);
    File::remove(errLogPath);

    // 7. Log file rotation test (both uncompressed and .gz compressed) and applyLoggingSettings
    {
        using namespace Kite::Literals;
        assert(10_KiB == 10240ULL);
        assert(2_MiB == 2097152ULL);
        assert(parseByteSize("10 MiB") == 10ULL * MiB);
        assert(parseByteSize("512 KiB") == 512ULL * KiB);
        assert(parseByteSize("25 MB") == 25ULL * MB);

        const String rotLogPath = Dir::tempPath() + "/kite_service_rot.log";
        const String rotCfgPath = Dir::tempPath() + "/kite_service_rot.yaml";
        for (int i = 1; i <= 4; ++i)
        {
            File::remove(rotLogPath + "." + String::number(i));
            File::remove(rotLogPath + "." + String::number(i) + ".gz");
        }
        File::remove(rotLogPath);
        File::remove(rotCfgPath);

        {
            Settings s(rotCfgPath);
            s.setValue("logging/file_level", "info");
            s.setValue("logging/max_size", "160 B");
            s.setValue("logging/max_files", 2);
            s.setValue("logging/compress", true);
            assert(s.sync());
        }

        Service rotSvc("cute-rot-test", LogFile{rotLogPath});
        Settings loadedCfg(rotCfgPath);
        rotSvc.applyLoggingSettings(loadedCfg);
        assert(rotSvc.maxLogFileSize() == 160ULL);
        assert(rotSvc.maxLogFiles() == 2);
        assert(rotSvc.compressRotatedLogs() == true);

        rotSvc
            .onStart(
                [&]()
                {
                    for (int i = 0; i < 6; ++i)
                        cInfo("rot") << "Wpis rotacyjny numer" << i << "wypelniajacy bufor pliku";
                    return true;
                }
            )
            .onStop([]() {});

        auto rotDriver = Thread::create(
            [&](Thread&)
            {
                while (!rotSvc.isRunning())
                    Thread::msleep(5);
                Thread::msleep(20);
                rotSvc.stop(0);
            }
        );
        rotDriver->start();
        assert(rotSvc.runConsole(5) == 0);
        rotDriver->wait();

        Service::restoreDefaultLogHandler();
        assert(FileInfo(rotLogPath).exists());
        assert(FileInfo(rotLogPath + ".1.gz").exists());
        assert(FileInfo(rotLogPath + ".2.gz").exists());
        assert(!FileInfo(rotLogPath + ".3.gz").exists());

        const ByteArray decompressed1 = File::readFile(rotLogPath + ".1.gz").uncompressed(CompressionFormat::Gzip);
        assert(decompressed1.toString().contains("Wpis rotacyjny numer"));

        for (int i = 1; i <= 3; ++i)
        {
            File::remove(rotLogPath + "." + String::number(i));
            File::remove(rotLogPath + "." + String::number(i) + ".gz");
        }
        File::remove(rotLogPath);
        File::remove(rotCfgPath);
    }

    // 8. Time-based rotation test (Hours/Days/Seconds, parseDurationMs, daily) and archive retention (LogRetention)
    {
        assert(Hours(12) == std::chrono::hours(12));
        assert(Days(30) == std::chrono::days(30));
        assert(Minutes(15) == std::chrono::minutes(15));
        assert(Seconds(45) == std::chrono::seconds(45));
        assert(parseDurationMs("12h") == 12LL * 3600LL * 1000LL);
        assert(parseDurationMs("30d") == 30LL * 86400LL * 1000LL);
        assert(parseDurationMs("15 min") == 15LL * 60LL * 1000LL);

        const String ageLogPath = Dir::tempPath() + "/kite_service_age.log";
        const String ageCfgPath = Dir::tempPath() + "/kite_service_age.yaml";
        for (int i = 1; i <= 4; ++i)
        {
            File::remove(ageLogPath + "." + String::number(i));
            File::remove(ageLogPath + "." + String::number(i) + ".gz");
        }
        File::remove(ageLogPath);
        File::remove(ageCfgPath);

        {
            Settings s(ageCfgPath);
            s.setValue("logging/max_age", "daily");
            s.setValue("logging/retention", "30d");
            s.setValue("logging/max_files", 10);
            assert(s.sync());
        }

        Service ageSvc("cute-age-test", LogFile{ageLogPath}, MaxLogFileAge{Hours(12)}, LogRetention{Days(30)});
        assert(ageSvc.maxLogFileAgeMs() == 12LL * 3600LL * 1000LL);
        assert(ageSvc.logRetentionMs() == 30LL * 86400LL * 1000LL);

        Settings loadedAgeCfg(ageCfgPath);
        ageSvc.applyLoggingSettings(loadedAgeCfg);
        assert(ageSvc.logRotationSchedule() == LogRotationSchedule::Daily);
        assert(ageSvc.maxLogFileAgeMs() == 0);
        assert(ageSvc.logRetentionMs() == 30LL * 86400LL * 1000LL);

        // Verify log rotation after a short elapsed time (MaxLogFileAge{10ms}) and retention cleanup
        ageSvc.setLogRotationSchedule(LogRotationSchedule::None);
        ageSvc.setMaxLogFileAge(10);
        ageSvc.setLogRetention(1);

        File::write(ageLogPath, "Pierwsza stara linia\n");
        File::write(ageLogPath + ".expired_old", "Przeterminowane archiwum\n");
        Thread::msleep(25);

        ageSvc
            .onStart(
                [&]()
                {
                    cInfo("age") << "Nowy wpis wyzwalajacy rotacje czasowa i czyszczenie retencji";
                    return true;
                }
            )
            .onStop([]() {});

        auto ageDriver = Thread::create(
            [&](Thread&)
            {
                while (!ageSvc.isRunning())
                    Thread::msleep(5);
                Thread::msleep(20);
                ageSvc.stop(0);
            }
        );
        ageDriver->start();
        assert(ageSvc.runConsole(5) == 0);
        ageDriver->wait();

        Service::restoreDefaultLogHandler();
        assert(FileInfo(ageLogPath).exists());
        assert(FileInfo(ageLogPath + ".1").exists());
        assert(!FileInfo(ageLogPath + ".expired_old").exists());

        for (int i = 1; i <= 4; ++i)
        {
            File::remove(ageLogPath + "." + String::number(i));
            File::remove(ageLogPath + "." + String::number(i) + ".gz");
        }
        File::remove(ageLogPath);
        File::remove(ageCfgPath);
    }

    // 6. Gettery/settery, generateSystemdUnit, handleCommandLine oraz notifySystemd (AF_UNIX)
    {
        Service cfgSvc("kite_cov_svc");
        cfgSvc.setDisplayName("Kite Coverage Service");
        cfgSvc.setDescription("Service coverage test");
        cfgSvc.setStartType(ServiceStartType::ManualStart);
        cfgSvc.setUserScope(true);
        cfgSvc.setDependencies({"postgresql.service", " ", "redis.service"});
        cfgSvc.setServiceAccount("cuteuser");
        cfgSvc.setLogFilePath("/tmp/kite_cov.log");
        cfgSvc.setSystemLogEnabled(false);
        cfgSvc.setErrorLogFilePath("/tmp/kite_cov.err");
        cfgSvc.setMinLogLevel(LogLevel::Info);
        cfgSvc.setSystemLogLevel(LogLevel::Warning);
        cfgSvc.setFileLogLevel(LogLevel::Debug);
        cfgSvc.setMaxLogFileSize(4096);
        cfgSvc.setMaxLogFiles(3);
        cfgSvc.setCompressRotatedLogs(true);
        cfgSvc.setWatchdogInterval(2500);

        assert(cfgSvc.serviceName() == "kite_cov_svc");
        assert(cfgSvc.displayName() == "Kite Coverage Service");
        assert(cfgSvc.description() == "Service coverage test");
        assert(cfgSvc.startType() == ServiceStartType::ManualStart);
        assert(cfgSvc.isUserScope());
        assert(cfgSvc.dependencies().size() == 3);
        assert(cfgSvc.serviceAccount() == "cuteuser");
        assert(cfgSvc.logFilePath() == "/tmp/kite_cov.log");
        assert(!cfgSvc.isSystemLogEnabled());
        assert(cfgSvc.errorLogFilePath() == "/tmp/kite_cov.err");
        assert(cfgSvc.minLogLevel() == LogLevel::Info);
        assert(cfgSvc.systemLogLevel() == LogLevel::Warning);
        assert(cfgSvc.fileLogLevel() == LogLevel::Debug);
        assert(cfgSvc.maxLogFileSize() == 4096);
        assert(cfgSvc.maxLogFiles() == 3);
        assert(cfgSvc.compressRotatedLogs());
        assert(cfgSvc.watchdogInterval() == 2500);

        ServiceConfig snap = cfgSvc.config();
        snap.executablePath = "/usr/bin/cute cov";
        snap.arguments = {"--flag", "hello 'world'"};
        snap.workingDirectory = "/tmp";
        cfgSvc.setConfig(snap);

        const String snapUnit = Service::generateSystemdUnit(snap);
        assert(snapUnit.contains("Description=Kite Coverage Service"));
        assert(snapUnit.contains("Requires=postgresql.service redis.service"));
        assert(snapUnit.contains("User=cuteuser"));
        assert(snapUnit.contains("WatchdogSec=5s"));
        assert(snapUnit.contains("WorkingDirectory=/tmp"));

        char svcArg0[] = "svc_bin";
        char argConsole[] = "--console";
        char argStatus[] = "--status";
        char* consoleArgv[] = {svcArg0, argConsole};
        bool snapForceConsole = false;
        int cmdExit = -1;
        assert(!cfgSvc.handleCommandLine(2, consoleArgv, &cmdExit, &snapForceConsole));
        assert(snapForceConsole);

        cfgSvc.setServiceName("kite_nonexistent_unit_" + Uuid::createUuid().toString(Uuid::Id128));
        char* statusArgv[] = {svcArg0, argStatus};
        assert(cfgSvc.handleCommandLine(2, statusArgv, &cmdExit, &snapForceConsole));
        assert(cmdExit == 4);

        const String prevNotify = Env::get("NOTIFY_SOCKET");
        Env::unset("NOTIFY_SOCKET");
        assert(!Service::notifyReady());
        assert(!Service::notifyReady("booting"));
        assert(!Service::notifyReloading());
        assert(!Service::notifyReloading("cfg"));
        assert(!Service::notifyStopping());
        assert(!Service::notifyStopping("bye"));
        assert(!Service::notifyWatchdog());

#ifndef _WIN32
        const String sockPath = "/tmp/kite_notify_" + Uuid::createUuid().toString(Uuid::Id128) + ".sock";
        const int rxFd = ::socket(AF_UNIX, SOCK_DGRAM, 0);
        if (rxFd >= 0)
        {
            struct sockaddr_un addr
            {
            };
            addr.sun_family = AF_UNIX;
            for (Kite::sizetype i = 0; i < sockPath.size() && i + 1 < sizeof(addr.sun_path); ++i)
                addr.sun_path[i] = sockPath[i];
            File::remove(sockPath);
            if (::bind(rxFd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == 0)
            {
                Env::set("NOTIFY_SOCKET", sockPath);
                assert(Service::notifyReady("ok"));
                assert(Service::notifyWatchdog());
            }
            ::close(rxFd);
            File::remove(sockPath);
        }
#endif
        if (prevNotify.isEmpty())
            Env::unset("NOTIFY_SOCKET");
        else
            Env::set("NOTIFY_SOCKET", prevNotify);
    }

    // 11. applyLoggingSettings (poziomy logowania i harmonogramy rotacji), abstrakcyjny NOTIFY_SOCKET oraz handleCommandLine (--install/--uninstall)
    {
        const String cfgPath = Dir::tempPath() + "/kite_svc_levels_" + Uuid::createUuid().toString(Uuid::WithoutBraces) + ".yaml";
        {
            Settings s(cfgPath);
            s.setValue("logging/min_level", "debug");
            s.setValue("logging/system_level", "warning");
            s.setValue("logging/max_age", "hourly");
            assert(s.sync());
        }
        Service lvlSvc("cute-cfg-levels");
        Settings loaded1(cfgPath);
        lvlSvc.applyLoggingSettings(loaded1);
        assert(lvlSvc.systemLogLevel() == LogLevel::Warning);
        assert(lvlSvc.minLogLevel() == LogLevel::Debug);

        {
            Settings s(cfgPath);
            s.setValue("logging/min_level", "critical");
            s.setValue("logging/system_level", "unknown_fallback");
            s.setValue("logging/max_age", "weekly");
            assert(s.sync());
        }
        Settings loaded2(cfgPath);
        lvlSvc.applyLoggingSettings(loaded2);
        assert(lvlSvc.minLogLevel() == LogLevel::Critical);

        {
            Settings s(cfgPath);
            s.setValue("logging/max_age", "off");
            assert(s.sync());
        }
        Settings loaded3(cfgPath);
        lvlSvc.applyLoggingSettings(loaded3);

        {
            Settings s(cfgPath);
            s.setValue("logging/max_age", "12h");
            assert(s.sync());
        }
        Settings loaded4(cfgPath);
        lvlSvc.applyLoggingSettings(loaded4);
        File::remove(cfgPath);

#ifndef _WIN32
        // Test systemd NOTIFY_SOCKET z abstrakcyjnym gniazdem UNIX (@...)
        const String absName = "@kite_abs_notify_" + Uuid::createUuid().toString(Uuid::Id128);
        const int absFd = ::socket(AF_UNIX, SOCK_DGRAM, 0);
        if (absFd >= 0)
        {
            struct sockaddr_un absAddr{};
            absAddr.sun_family = AF_UNIX;
            absAddr.sun_path[0] = '\0';
            for (Kite::sizetype i = 1; i < absName.size() && i < sizeof(absAddr.sun_path); ++i)
                absAddr.sun_path[i] = absName[i];
            const socklen_t absLen = static_cast<socklen_t>(offsetof(struct sockaddr_un, sun_path) + absName.size());
            if (::bind(absFd, reinterpret_cast<const struct sockaddr*>(&absAddr), absLen) == 0)
            {
                const String prevNotify2 = Env::get("NOTIFY_SOCKET");
                Env::set("NOTIFY_SOCKET", absName);
                assert(Service::notifyReady());
                char dgramBuf[64] = {};
                const ssize_t n = ::recv(absFd, dgramBuf, sizeof(dgramBuf) - 1, MSG_DONTWAIT);
                assert(n > 0);
                assert(String(dgramBuf, static_cast<sizetype>(n)).contains("READY=1"));
                if (prevNotify2.isEmpty())
                    Env::unset("NOTIFY_SOCKET");
                else
                    Env::set("NOTIFY_SOCKET", prevNotify2);
            }
            ::close(absFd);
        }
#endif

        // Test --install / --uninstall / --start / --stop in --user mode within an isolated HOME directory (without touching user files)
        const String fakeHome = Dir::tempPath() + "/kite_home_svc_" + Uuid::createUuid().toString(Uuid::WithoutBraces);
        Dir::removeRecursively(fakeHome);
        assert(Dir::makePath(fakeHome));
        const String prevHome = Env::get("HOME");
        Env::set("HOME", fakeHome);

        // Validation of empty parameters for install / uninstall / startService / stopService
        String emptyErr;
        ServiceConfig emptyCfg;
        emptyCfg.name = "";
        assert(!Service::install(emptyCfg, &emptyErr) && !emptyErr.isEmpty());
        emptyErr.clear();
        assert(!Service::uninstall("", true, &emptyErr) && !emptyErr.isEmpty());
        emptyErr.clear();
        assert(!Service::startService("", true, &emptyErr) && !emptyErr.isEmpty());
        emptyErr.clear();
        assert(!Service::stopService("", true, &emptyErr) && !emptyErr.isEmpty());

#ifndef _WIN32
        Service cliSvc("cute-sandbox-unit", UserScope{true});
        cliSvc.setStartType(ServiceStartType::ManualStart);
        char binArg[] = "svc_bin";
        char installArg[] = "--install";
        char uninstallArg[] = "--uninstall";
        char startArg[] = "--start";
        char stopArg[] = "--stop";
        char userArg[] = "--user";
        char* installArgv[] = {binArg, installArg, userArg};
        char* uninstallArgv[] = {binArg, uninstallArg, userArg};
        char* startArgv[] = {binArg, startArg, userArg};
        char* stopArgv[] = {binArg, stopArg, userArg};
        bool cliForceConsole = false;

        int codeInstall = -1;
        assert(cliSvc.handleCommandLine(3, installArgv, &codeInstall, &cliForceConsole));
        assert(codeInstall == 0);
        assert(Service::isInstalled("cute-sandbox-unit", true));
        assert(File::exists(fakeHome + "/.config/systemd/user/cute-sandbox-unit.service"));

        // Attempting to start/stop a nonexistent unit via CLI (--start / --stop)
        Service missingCliSvc("kite_nonexistent_unit_cli_999", UserScope{true});
        int codeStart = 0;
        assert(missingCliSvc.handleCommandLine(3, startArgv, &codeStart, &cliForceConsole));
        assert(codeStart != 0);
        int codeStop = 0;
        assert(missingCliSvc.handleCommandLine(3, stopArgv, &codeStop, &cliForceConsole));
        assert(codeStop != 0);

        int codeUninstall = -1;
        assert(cliSvc.handleCommandLine(3, uninstallArgv, &codeUninstall, &cliForceConsole));
        assert(codeUninstall == 0);
        assert(!Service::isInstalled("cute-sandbox-unit", true));
        assert(!File::exists(fakeHome + "/.config/systemd/user/cute-sandbox-unit.service"));
#else
        assert(!Service::isInstalled("kite_nonexistent_unit_win_999", false));
        String winErr;
        assert(!Service::startService("kite_nonexistent_unit_win_999", false, &winErr) && !winErr.isEmpty());
        winErr.clear();
        assert(!Service::stopService("kite_nonexistent_unit_win_999", false, &winErr) && !winErr.isEmpty());
        winErr.clear();
        assert(!Service::uninstall("kite_nonexistent_unit_win_999", false, &winErr) && !winErr.isEmpty());

        Service missingWinCliSvc("kite_nonexistent_unit_win_999");
        char binArg[] = "svc_bin.exe";
        char startArg[] = "--start";
        char stopArg[] = "--stop";
        char* startArgv[] = {binArg, startArg};
        char* stopArgv[] = {binArg, stopArg};
        bool cliForceConsole = false;
        int codeStart = 0;
        assert(missingWinCliSvc.handleCommandLine(2, startArgv, &codeStart, &cliForceConsole));
        assert(codeStart != 0);
        int codeStop = 0;
        assert(missingWinCliSvc.handleCommandLine(2, stopArgv, &codeStop, &cliForceConsole));
        assert(codeStop != 0);
#endif

        if (prevHome.isEmpty())
            Env::unset("HOME");
        else
            Env::set("HOME", prevHome);
        Dir::removeRecursively(fakeHome);

        // Interrupt / Terminate / User2 signals and runConsole with onStart returning false
        Service::triggerSignal(SystemSignal::User2, 12);
        Service::triggerSignal(SystemSignal::Interrupt, 2);
        Service::triggerSignal(SystemSignal::Terminate, 15);

        Service failStartSvc("cute-fail-start");
        failStartSvc.onStart([]() { return false; });
        assert(failStartSvc.runConsole(0) == 1);
        assert(failStartSvc.state() == ServiceState::Stopped);
    }

    return 0;
}
