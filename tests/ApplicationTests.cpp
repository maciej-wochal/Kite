#include <Kite/Application.h>
#include <Kite/Debug.h>
#include <Kite/Environment.h>
#include <Kite/FileInfo.h>
#include <Kite/Network.h>
#include <Kite/SerialPort.h>
#include <Kite/StandardPaths.h>
#include <Kite/Thread.h>

#include <csignal>

using Kite::Application;
using Kite::CoreApplication;
using Kite::Env;
using Kite::FileInfo;
using Kite::StandardPaths;
using Kite::String;
using Kite::StringList;
using Kite::Thread;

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
    // 1. Initial state before constructing an Application instance
    CHECK(Application::instance() == nullptr);
    CHECK(CoreApplication::instance() == nullptr);
    CHECK(Application::arguments().isEmpty());

    // 2. Construction with full arguments, singleton verification, and application paths
    const char* fakeArgv[] = {"/usr/local/bin/my_service", "--port", "8080"};
    CoreApplication app(3, const_cast<char**>(fakeArgv));

    CHECK(Application::instance() == &app);
    CHECK(CoreApplication::instance() == &app);

    const StringList args = CoreApplication::arguments();
    CHECK(args.size() == 3);
    CHECK(args.at(0) == "/usr/local/bin/my_service");
    CHECK(args.at(1) == "--port");
    CHECK(args.at(2) == "8080");

    const String exePath = CoreApplication::applicationFilePath();
    const String dirPath = CoreApplication::applicationDirPath();
    CHECK(!exePath.isEmpty());
    CHECK(!dirPath.isEmpty());
    CHECK(exePath.startsWith(dirPath.view()));
    CHECK(FileInfo(exePath).dirPath() == dirPath);

    // 3. Application metadata: applicationName, applicationVersion, organizationName, and StandardPaths integration
    Application::setApplicationName("");
    const String defaultAppName = Application::applicationName();
    CHECK(!defaultAppName.isEmpty());
    CHECK(defaultAppName == FileInfo(exePath).baseName());

    Application::setApplicationName("KiteServiceApp");
    CHECK(Application::applicationName() == "KiteServiceApp");

    Application::setApplicationVersion("2.4.1-rc1");
    CHECK(Application::applicationVersion() == "2.4.1-rc1");

    Application::setOrganizationName("KiteSystems");
    CHECK(Application::organizationName() == "KiteSystems");

    const String appDataLoc = StandardPaths::writableLocation(StandardPaths::AppDataLocation);
    CHECK(appDataLoc.contains("KiteSystems"));
    CHECK(appDataLoc.contains("KiteServiceApp"));

    // Reset metadata to empty and verify fallback application name again
    Application::setApplicationVersion("");
    Application::setOrganizationName("");
    Application::setApplicationName("");
    CHECK(Application::applicationVersion().isEmpty());
    CHECK(Application::organizationName().isEmpty());
    CHECK(Application::applicationName() == defaultAppName);

    // 4. Environment variable (Env) interoperability
    const String envKey = "KITE_APP_TEST_MODE";
    Env::unset(envKey);
    CHECK(!Env::isSet(envKey));
    CHECK(Env::set(envKey, "integration"));
    CHECK(Env::isSet(envKey));
    CHECK(Env::get(envKey) == "integration");
    Env::unset(envKey);
    CHECK(!Env::isSet(envKey));

    // 5. Event loop exec(), quit(code), resetQuit(), and polling interval edge cases
    CHECK(!CoreApplication::isQuitRequested());
    Kite::ThreadPool::globalInstance()->start(
        []()
        {
            Thread::msleep(20);
            CoreApplication::quit(42);
        }
    );
    const int code = CoreApplication::exec(0); // <= 0 should normalize to 10 ms
    CHECK(code == 42);
    CHECK(CoreApplication::isQuitRequested());

    // Calling exec() again without resetQuit() should immediately return the stored exit code
    CHECK(CoreApplication::exec(15) == 42);

    // resetQuit() clears the quit flag and resets the exit code to 0
    CoreApplication::resetQuit();
    CHECK(!CoreApplication::isQuitRequested());

    // Default quit() exit code == 0
    Kite::ThreadPool::globalInstance()->start(
        []()
        {
            Thread::msleep(15);
            CoreApplication::quit();
        }
    );
    CHECK(CoreApplication::exec() == 0);
    CHECK(CoreApplication::isQuitRequested());

    // 6. POSIX signal handling (SIGINT and SIGTERM) and destructor lifecycle
    {
        const char* nullEntryArgv[] = {"app_bin", nullptr, "--flag"};
        CoreApplication app2(3, const_cast<char**>(nullEntryArgv));
        CHECK(Application::instance() == &app2);
        CHECK(!CoreApplication::isQuitRequested());

        // nullptr entries inside argv are safely skipped
        const StringList filteredArgs = CoreApplication::arguments();
        CHECK(filteredArgs.size() == 2);
        CHECK(filteredArgs.at(0) == "app_bin");
        CHECK(filteredArgs.at(1) == "--flag");

        ::raise(SIGINT);
        CHECK(CoreApplication::isQuitRequested());

        CoreApplication::resetQuit();
        CHECK(!CoreApplication::isQuitRequested());
        ::raise(SIGTERM);
        CHECK(CoreApplication::isQuitRequested());
    }
    // After leaving scope, ~Application() cleared the singleton instance pointer
    CHECK(Application::instance() == nullptr);

    // 7. Construction with argc == 0 and argv == nullptr
    {
        Application emptyArgsApp(0, nullptr);
        CHECK(Application::instance() == &emptyArgsApp);
        CHECK(Application::arguments().isEmpty());
        CHECK(!Application::applicationFilePath().isEmpty());
        CHECK(Application::running());
    }
    CHECK(Application::instance() == nullptr);

    // 8. Automatic interruption of Thread (`while (running)`, `sleep(10)`) and CancelToken on Application::quit()
    {
        struct SleepWorker : public Thread
        {
            Kite::AtomicBool enteredLoop{false};
            Kite::AtomicBool cleanedUp{false};

        protected:
            void run() override
            {
                while (running)
                {
                    enteredLoop.store(true);
                    Thread::sleep(10); // long sleep should wake up immediately upon Application::quit()
                }
                cleanedUp.store(true);
            }
        };

        Application workerApp(0, nullptr);
        CHECK(Application::running());

        Kite::CancelToken ioToken;
        CHECK(!ioToken.isCanceled());

        SleepWorker worker;
        worker.start();
        while (!worker.enteredLoop.load())
            Thread::msleep(2);

        Thread::msleep(10);
        Application::quit(7);
        CHECK(!Application::running());
        CHECK(ioToken.isCanceled());

        worker.wait();
        CHECK(worker.cleanedUp.load());

        Application::resetQuit();
        CHECK(Application::running());
        CHECK(!ioToken.isCanceled());
    }

    // 9. Nested threads (parent -> child with sleep(10)) + automatic interruption of TcpServer and SerialPort on SIGINT
    {
        struct ChildWorker : public Thread
        {
            Kite::AtomicBool childStarted{false};
            Kite::AtomicBool childCleanedUp{false};

        protected:
            void run() override
            {
                while (running)
                {
                    childStarted.store(true);
                    sleep(10); // unqualified call inside Thread subclass
                }
                childCleanedUp.store(true);
            }
        };

        struct ParentWorker : public Thread
        {
            Kite::AtomicBool parentStarted{false};
            Kite::AtomicBool parentCleanedUp{false};
            Kite::AtomicBool childCleanedBeforeParentExit{false};

        protected:
            void run() override
            {
                ChildWorker child;
                child.start();
                while (!child.childStarted.load() && running)
                    msleep(2);

                while (running)
                {
                    parentStarted.store(true);
                    sleep(10);
                }

                // Explicit or RAII child shutdown before parent cleanup phase
                child.wait();
                childCleanedBeforeParentExit.store(child.childCleanedUp.load());
                parentCleanedUp.store(true);
            }
        };

        Application nestedApp(0, nullptr);
        CHECK(Application::running());

        // TcpServer and SerialPort without manually passing CancelToken
        Kite::TcpServer server;
        CHECK(server.listen(Kite::HostAddress::LocalHost, 0));
        CHECK(!server.isCanceled());

        Kite::SerialPort serial;
        CHECK(!serial.isCanceled());

        ParentWorker parent;
        parent.start();
        while (!parent.parentStarted.load())
            Thread::msleep(2);

        // Raw SIGINT signal without Application::exec() loop
        ::raise(SIGINT);
        CHECK(!Application::running());
        CHECK(server.isCanceled());
        CHECK(serial.isCanceled());
        CHECK(!server.waitForNewConnection(5000));

        parent.wait();
        CHECK(parent.childCleanedBeforeParentExit.load());
        CHECK(parent.parentCleanedUp.load());

        Application::resetQuit();
    }

    return 0;
}
