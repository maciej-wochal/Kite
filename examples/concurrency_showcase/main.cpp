#include <Kite/Kite.h>

using namespace Kite;

struct WorkItem
{
    int id = 0;
    String source;
    int payloadCostMs = 0;
};

struct WorkReport
{
    int id = 0;
    String workerName;
    uint64 threadId = 0;
    bool ok = false;
};

int main()
{
    println("=== Kite C++20: Concurrency Showcase (ThreadPool, Channel<T>, Future<T>, CancelToken) ===");

    // 1. Asynchronous tasks on ThreadPool: Async + .then() + whenAll()
    println("\n[1] Async / Future<T> / .then() / whenAll():");
    ThreadPool pool(4);

    auto fConfig = Async(pool, []() -> String {
        Thread::msleep(20);
        return "prod-eu-central";
    }).then(pool, [](const String& region) -> String {
        return format("region={}", region);
    });

    auto fMetrics = Async(pool, []() -> int {
        Thread::msleep(30);
        return 42;
    });

    auto fBackgroundPing = Async(pool, []() {
        Thread::msleep(15);
    });

    // Await a heterogeneous set of value-returning tasks together
    auto [cfgLabel, activeNodes] = whenAll(fConfig, fMetrics).get();
    fBackgroundPing.wait();
    println("  Results: {} | active_nodes={}", cfgLabel, activeNodes);

    // 2. Producer -> Bounded Channel (backpressure) -> Consumers (ThreadGroup)
    println("\n[2] Channel<WorkItem> (capacity=3) + Consumer ThreadGroup:");
    Channel<WorkItem> queue(3); // bounded capacity enforces natural backpressure
    Channel<WorkReport> results;
    AtomicInt processedCount{0};

    ThreadGroup<Thread> consumers;
    for (int i = 0; i < 2; ++i)
    {
        auto* worker = consumers.add([&, i](Thread& self) {
            const String workerName = format("{} (#{})", self.name(), i + 1);
            // Range-based loop drains Channel<T> until queue.close() is called
            for (WorkItem item : queue)
            {
                Thread::msleep(item.payloadCostMs);
                ++processedCount;
                results.send(WorkReport{
                    .id = item.id,
                    .workerName = workerName,
                    .threadId = Thread::currentThreadId(),
                    .ok = true
                });
            }
        });
        worker->setName(format("consumer-{}", i + 1));
    }
    consumers.startAll();

    // Producer sends 6 items (channel capacity = 3 -> natural backpressure)
    auto producer = Thread::create([&]() {
        for (int id = 1; id <= 6; ++id)
        {
            WorkItem item{
                .id = id,
                .source = format("sensor-{}", id),
                .payloadCostMs = 15
            };
            if (queue.send(std::move(item)))
            {
                println("  [Producer] Sent item #{} (queued: {})", id, queue.size());
            }
        }
        queue.close(); // signal end-of-stream to all consumers
    });
    producer->start();
    producer->wait();
    consumers.waitAll();
    results.close();

    for (const WorkReport& rep : results)
    {
        println("  [Report] Item #{} processed by {} (tid={})",
                rep.id, rep.workerName, rep.threadId);
    }
    println("  Total items processed: {}.", processedCount.load());

    // 3. Shared CancelToken aborting parallel blocking I/O operations
    println("\n[3] Shared CancelToken across I/O modules (TcpSocket + Process):");
    CancelToken sharedCancel;

    TcpServer dummyServer;
    dummyServer.listen(HostAddress::LocalHost, 0);
    const uint16 serverPort = dummyServer.serverPort();

    ElapsedTimer cancelTimer;
    cancelTimer.start();

    // Watchdog thread cancels the shared token after 60 ms
    auto watchdog = Thread::create([sharedCancel]() mutable {
        Thread::msleep(60);
        println("  [Watchdog] Triggering sharedCancel.cancel()!");
        sharedCancel.cancel();
    });
    watchdog->start();

    // Task A: TCP socket waiting for data from an idle server
    auto fTcp = Async(pool, [serverPort, sharedCancel]() -> bool {
        TcpSocket sock;
        sock.setCancelToken(sharedCancel);
        if (not sock.connectToHost("127.0.0.1", serverPort, 2000))
            return false;
        const bool gotData = sock.waitForReadyRead(10000); // aborts after ~60 ms
        return gotData;
    });

    // Task B: Child process aborted via the same shared CancelToken
    auto fProc = Async(pool, [sharedCancel]() -> ProcessResult {
#ifdef _WIN32
        return Run("cmd", Args{"/C", "ping -n 10 127.0.0.1 > nul"}, Timeout{10000}, sharedCancel);
#else
        return Run("sleep", Args{"10"}, Timeout{10000}, sharedCancel);
#endif
    });

    const bool tcpGotData = fTcp.get();
    const ProcessResult procRes = fProc.get();
    watchdog->wait();
    dummyServer.close();

    println("  All tasks aborted in {} ms (tcpGotData={}, procCanceled={})",
            cancelTimer.elapsed(), tcpGotData, procRes.canceled);

    return (not tcpGotData and procRes.canceled and processedCount.load() == 6) ? 0 : 1;
}
