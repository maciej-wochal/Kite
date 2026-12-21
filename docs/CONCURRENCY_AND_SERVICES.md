# Concurrency, Background Services & Scheduling (`Thread`, `Service`, `Scheduler`)

Kite includes a complete, cross-platform concurrency and background daemon stack built directly on native OS primitives (`pthreads` on Linux/macOS and Win32 threads/SCM on Windows) with zero external dependencies:

- **`Kite::ThreadPool`, `ThreadGroup<T>`, `Channel<T>`, `Async`, `Future<T>`, `CancelToken`** (`#include <Kite/Thread.h>`) — Elastic worker pools with compact stacks, bounded producer-consumer channels, composable futures (`then` / `whenAll` / `waitForResults`), declarative thread-group queries, and cooperative deadlines.
- **`Kite::Service`** (`#include <Kite/Service.h>`) — Unified cross-platform background daemon framework supporting **Windows Service Control Manager (SCM)**, **Linux `systemd` (`sd_notify` + watchdog)**, **macOS `launchd`**, interactive console mode, built-in CLI management (`--install`, `--uninstall`, `--start`, `--stop`, `--status`), and automatic log rotation.
- **`Kite::Scheduler` & `CronExpression`** (`#include <Kite/Scheduler.h>`) — Interval and 5-field cron job scheduler (`* * * * *`) with overlap protection and `Settings` integration.

---

## 1. Elastic `ThreadPool` & Memory Footprint Tuning

`Kite::ThreadPool` dynamically scales worker threads between `minThreadCount` and `maxThreadCount`, retires idle threads after `expiryTimeout`, uses compact 512 KiB stacks by default (`Thread::setStackSize`), and trims allocator arenas (`trimProcessHeap()`) when burst workers spin down:

```cpp
#include <Kite/Core.h>
using namespace Kite::Literals;

int main()
{
    ThreadPool pool;
    pool.setMinThreadCount(2);
    pool.setMaxThreadCount(16);
    pool.setExpiryTimeout(10_s);

    for (int i = 0; i < 32; ++i)
    {
        pool.start([i] {
            println("Task {} running on thread {}", i, Thread::currentThreadId());
            Thread::sleep(20_ms);
        });
    }

    pool.waitForDone();
    return 0;
}
```

---

## 2. `Async`, `Future<T>`, `.then()` & `whenAll()`

`Async(...)` schedules tasks on the global (or a custom) `ThreadPool` and returns a `Future<T>` supporting continuations (`.then(...)`), heterogeneous tuple joins (`waitForResults(...)`), and homogeneous collection joins (`whenAll(...)`):

```cpp
#include <Kite/Core.h>
using namespace Kite::Literals;

int fetchOrderCount()
{
    Thread::sleep(25_ms);
    return 14;
}

double fetchRevenue()
{
    Thread::sleep(40_ms);
    return 3890.50;
}

int main()
{
    // 1. Chained continuation (.then)
    Future<String> summary = Async(fetchOrderCount).then([](int count) {
        return format("Processed {} orders today", count);
    });
    println("{}", summary.get());

    // 2. Heterogeneous parallel join (waitForResults)
    auto [orders, revenue] = waitForResults(Async(fetchOrderCount), Async(fetchRevenue));
    println("Orders: {}, Revenue: {:.2f}", orders, revenue);

    // 3. Homogeneous batch join (whenAll)
    List<Future<int>> batch;
    for (int i = 1; i <= 5; ++i)
        batch.append(Async([i] { return i * i; }));

    List<int> squares = whenAll(batch).get(); // {1, 4, 9, 16, 25}
    return 0;
}
```

---

## 3. Bounded `Channel<T>` & Cooperative `CancelToken`

`Channel<T>` is a thread-safe, bounded MPMC (multi-producer, multi-consumer) queue that supports range-based `for` loops, `trySend` / `tryReceive`, `drain()`, and cooperative `CancelToken` timeouts:

```cpp
#include <Kite/Core.h>
using namespace Kite::Literals;

int main()
{
    Channel<String> jobs(8); // Capacity = 8 items
    CancelToken deadline = CancelToken::withTimeout(2_s);

    auto producer = Async([jobs, deadline]() mutable {
        for (int i = 1; i <= 5; ++i)
        {
            if (!jobs.send(format("job-{}", i), deadline))
                break;
        }
        jobs.close(); // Unblocks waiting consumers cleanly
    });

    // Range-based loop consumes until closed and drained
    for (const String& job : jobs)
    {
        println("Worker picked up: {}", job);
    }

    producer.wait();
    return 0;
}
```

---

## 4. Declarative `ThreadGroup<T>`

`ThreadGroup<T>` manages collections of `Thread` (or custom `Thread` subclasses) with `Item` predicates:

```cpp
ThreadGroup workers;
workers.add(Thread::create([](Thread& self) {
    while (!self.isInterruptionRequested())
        Thread::sleep(50_ms);
}), "SyncWorker");

workers.add(Thread::create([](Thread& self) {
    while (!self.isInterruptionRequested())
        Thread::sleep(50_ms);
}), "MetricsWorker");

workers.startAll();

if (workers.any(Item.isRunning()))
    workers.stopWhere(Item.name().startsWith("Sync"));

workers.stopAll();
workers.waitAll();
```

---

## 5. Cross-Platform Background Services (`Kite::Service`)

`Kite::Service` turns a single executable into both a console application (with `Ctrl+C` / `SIGINT` handling) and a native OS background service:

- **Linux:** Generates and installs `systemd` unit files, reports `READY=1`, `RELOADING=1`, `STOPPING=1`, and `WATCHDOG=1` via `sd_notify`, and dispatches `SIGHUP` / `SIGUSR1` / `SIGUSR2`.
- **Windows:** Integrates with the Windows Service Control Manager (`StartServiceCtrlDispatcher`, `SERVICE_CONTROL_STOP`, `PAUSE`, `CONTINUE`, `PARAMCHANGE`).
- **macOS:** Generates and manages `launchd` `.plist` agents/daemons.
- **Built-in Rotating File & System Logging:** Automatically routes `kDebug()` / `kInfo()` / `kWarning()` / `kCritical()` to size/age/cron-rotated log files (with optional Gzip compression) and Windows Event Log / `syslog`.

```cpp
#include <Kite/Kite.h>
using namespace Kite::Literals;

int main(int argc, char* argv)
{
    Service svc(
        "telemetry-agent",
        DisplayName{"Kite Telemetry Agent"},
        Description{"Collects industrial sensor telemetry and forwards batches"},
        AutoStart{},
        LogFile{"/var/log/kite/telemetry.log"},
        MaxLogFileSize{10 * MB},
        MaxLogFiles{5},
        CompressRotatedLogs{true},
        SystemLog{true},
        WatchdogInterval{15_s},
        AutoWatchdog
    );

    svc.onStart([](Service& self) {
        kInfo() << "Service started";
        while (self.isRunning())
        {
            // Perform periodic work...
            Thread::sleep(250_ms);
        }
    });

    svc.onReload([](Service&) {
        kInfo() << "Reloading configuration on SIGHUP / service reload";
    });

    svc.onStop([](Service&) {
        kInfo() << "Service shutting down cleanly";
    });

    // Handles --install, --uninstall, --start, --stop, --status, --console automatically
    int cliResult = 0;
    if (svc.handleCommandLine(argc, argv, &cliResult))
        return cliResult;

    return svc.run(argc, argv);
}
```

---

## 6. Interval & Cron Job `Scheduler`

`Kite::Scheduler` runs periodic tasks on a dedicated background thread using fixed intervals or standard 5-field cron expressions (`minute hour day-of-month month day-of-week`), skipping overlapping runs by default unless `AllowOverlap{true}` is passed:

```cpp
#include <Kite/Kite.h>
using namespace Kite::Literals;

int main()
{
    Scheduler scheduler;

    // Fixed-interval task (non-overlapping by default)
    scheduler.every(30_s, [] {
        kInfo() << "Running 30-second health check";
    });

    // Standard 5-field cron expression (every day at 02:15)
    scheduler.every("15 2 * * *", [] {
        kInfo() << "Running nightly database maintenance";
    });

    // Cron expression with overlap explicitly allowed
    scheduler.every("*/5 * * * *", AllowOverlap{true}, [] {
        kInfo() << "Syncing external feed every 5 minutes";
    });

    scheduler.start();
    // ... application runs ...
    scheduler.stop();
    return 0;
}
```
