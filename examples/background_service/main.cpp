#include <Kite/Kite.h>

void runDailyCleanup()
{
    kInfo("cron") << "Running nightly temporary data cleanup...";
}

int main(int argc, char** argv)
{
    HttpServer server;
    Scheduler scheduler;
    int port = 8080;

    scheduler.every("0 3 * * *", "cleanup", runDailyCleanup);
    scheduler.every(Minutes(5), "metrics", [&]() { kDebug("cron") << "Collecting service metrics on port" << port; });

    Service service(
        "kite-http-gateway",
        DisplayName{"Kite HTTP Gateway"},
        Description{"Cross-platform HTTP/REST background service powered by Kite C++20"},
        Dependencies{"postgresql.service"},
        WatchdogInterval{5000},
        SystemLog{true},
        SystemLogLevel{LogLevel::Warning},
        FileLogLevel{LogLevel::Info},
        AutoStart{true}
    );

    auto loadConfig = [&]()
    {
        Settings settings(CoreApplication::applicationDirPath() + "/gateway.yaml");
        port = settings.value("network/port", 8080).toInt();
        service.applyLoggingSettings(settings);
        scheduler.applyScheduleSettings(settings);
    };

    server.get(
        "/health",
        [&](const HttpRequest&)
        {
            kDebug("http") << "Handling GET /health request on port" << port;
            return HttpResponse::json({{"status", "ok"}, {"service", "kite-http-gateway"}, {"port", port}});
        }
    );

    return service
        .onStart(
            [&]()
            {
                loadConfig();
                if (not server.listen(HostAddress::Any, port))
                {
                    kCritical("http") << "Failed to bind HttpServer on port" << port;
                    return false;
                }
                scheduler.start();
                kInfo("http") << "Service and scheduler started on port" << port;
                return true;
            }
        )
        .onReload(
            [&]()
            {
                kInfo("service") << "Received configuration reload signal (SIGHUP / SCM 128)";
                const int oldPort = port;
                loadConfig();
                if (port != oldPort)
                {
                    kInfo("http") << "Changing HTTP server port from" << oldPort << "to" << port;
                    if (not server.listen(HostAddress::Any, port))
                        kCritical("http") << "Failed to bind HttpServer on new port" << port;
                }
            }
        )
        .onSignal(
            [&](const SignalEvent& ev)
            {
                if (ev.signal == SystemSignal::Pause)
                    scheduler.pause();
                else if (ev.signal == SystemSignal::Continue)
                    scheduler.resume();
                else if (ev.signal == SystemSignal::User1 or ev.signal == SystemSignal::Custom)
                    kInfo("service") << "Diagnostic event: nativeCode=" << ev.nativeCode
                                     << "customCode=" << ev.customCode;
            }
        )
        .onStop(
            [&]()
            {
                kInfo("service") << "Stopping scheduler and HTTP server...";
                scheduler.stop();
                server.stop();
            }
        )
        .run(argc, argv);
}
