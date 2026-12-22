#include <Kite/Core.h>

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

class CounterThread : public Thread
{
public:
    AtomicInt ticks{0};

protected:
    void run() override
    {
        while (isRunning())
        {
            ++ticks;
            msleep(5);
        }
    }
};

int main()
{
    // 0. CancelToken with automatic expiration (timeout / deadline)
    {
        CancelToken neverExpires;
        CHECK(!neverExpires.isCanceled());
        CHECK(!neverExpires.isExpired());

        CancelToken timedToken(std::chrono::milliseconds(35));
        CancelToken timedCopy = timedToken;
        CHECK(!timedToken.isCanceled());
        CHECK(!timedToken.isExpired());
        CHECK(timedToken.remainingTime().count() > 0);

        Thread::msleep(55);
        CHECK(timedToken.isExpired());
        CHECK(timedToken.isCanceled());
        CHECK(timedCopy.isCanceled());
        CHECK(timedToken.remainingTime().count() == 0);

        CancelToken deferredToken;
        CHECK(!deferredToken.isCanceled());
        deferredToken.cancelAfter(std::chrono::milliseconds(25));
        Thread::msleep(45);
        CHECK(deferredToken.isExpired());
        CHECK(deferredToken.isCanceled());

        CancelToken infiniteToken(std::chrono::milliseconds(-1));
        CHECK(!infiniteToken.isExpired());
        CHECK(!infiniteToken.isCanceled());
    }

    // 1. Mutex and MutexLocker (&mutex and mutex, unlock/relock) + mutex array
    Mutex m;
    {
        MutexLocker locker(&m);
        CHECK(locker.isLocked());
        locker.unlock();
        CHECK(!locker.isLocked());
        locker.relock();
        CHECK(locker.isLocked());
    }
    CHECK(m.tryLock());
    m.unlock();

    List<Mutex> mutexArray(4);
    {
        MutexLocker l0(mutexArray[0]);
        MutexLocker l3(&mutexArray[3]);
        CHECK(l0.isLocked() && l3.isLocked());
    }

    // 2. RecursiveMutex
    RecursiveMutex rm;
    {
        MutexLocker<RecursiveMutex> outer(&rm);
        MutexLocker<RecursiveMutex> inner(&rm);
        CHECK(outer.isLocked() && inner.isLocked());
    }

    // 3. Subclassing Thread + run() + msleep() + isRunning() + stop()
    CounterThread worker;
    worker.start();
    Thread::msleep(25);
    worker.stop();
    CHECK(worker.isFinished());
    CHECK(worker.ticks.load() >= 1);

    // 4. ThreadPool + waitForDone()
    ThreadPool pool(4);
    AtomicInt sum{0};
    for (int i = 1; i <= 20; ++i)
    {
        pool.start([&sum, i]() { sum.fetch_add(i); });
    }
    pool.waitForDone();
    CHECK(sum.load() == 210);

    // 5. Thread::create + named map + ThreadGroup<CounterThread> and ThreadGroup<>
    ThreadGroup<CounterThread> typedGroup;
    typedGroup.add();
    typedGroup.add(new CounterThread());
    typedGroup.startAll();
    Thread::msleep(20);
    typedGroup.stopAll();
    CHECK(typedGroup.size() == 2);
    CHECK(typedGroup[0]->ticks.load() >= 1);
    CHECK(typedGroup[1]->ticks.load() >= 1);

    AtomicInt groupTicks{0};
    ThreadGroup<> group;
    group.addTyped<CounterThread>();
    group.add(
        [&groupTicks](Thread& self)
        {
            while (self.isRunning())
            {
                ++groupTicks;
                self.msleep(5);
            }
        }
    );
    group.startAll();
    Thread::msleep(20);
    group.stopAll();
    CHECK(groupTicks.load() >= 1);

    HashMap<String, Thread::Ptr> namedWorkers;
    namedWorkers["worker_a"] = Thread::create(
        [](Thread& self)
        {
            while (self.isRunning())
            {
                self.msleep(5);
            }
        }
    );
    namedWorkers["worker_a"]->start();
    Thread::msleep(15);
    namedWorkers["worker_a"]->stop();
    CHECK(namedWorkers["worker_a"]->isFinished());

    // ThreadPool::setMaxThreadCount()
    {
        ThreadPool customPool(4);
        CHECK(customPool.maxThreadCount() == 4);
        customPool.setMaxThreadCount(2);
        CHECK(customPool.maxThreadCount() == 2);

        AtomicInt completed{0};
        for (int i = 0; i < 8; ++i)
        {
            customPool.start(
                [&completed]()
                {
                    Thread::msleep(5);
                    ++completed;
                }
            );
        }
        CHECK(customPool.waitForDone(5000));
        CHECK(completed.load() == 8);

        customPool.setMaxThreadCount(0);
        CHECK(customPool.maxThreadCount() == 1);
    }

    // 5b. Elastic ThreadPool: lazy spawning, thread reuse, and expiryTimeout retirement
    {
        ThreadPool elasticPool(8);
        elasticPool.setExpiryTimeout(300);
        CHECK(elasticPool.runningThreadCount() == 0);

        // Sequential tasks should reuse the single spawned worker thread
        for (int i = 0; i < 5; ++i)
        {
            elasticPool.start([]() { Thread::msleep(2); });
            CHECK(elasticPool.waitForDone(2000));
        }
        CHECK(elasticPool.runningThreadCount() == 1);

        // Wait past expiryTimeout -> idle worker should retire automatically down to minThreadCount (0)
        for (int i = 0; i < 80 && elasticPool.runningThreadCount() > 0; ++i)
            Thread::msleep(10);
        CHECK(elasticPool.runningThreadCount() == 0);

        // With minThreadCount = 2, warm threads stay alive past expiryTimeout
        elasticPool.setMinThreadCount(2);
        CHECK(elasticPool.runningThreadCount() == 2);
        Thread::msleep(350);
        CHECK(elasticPool.runningThreadCount() == 2);
    }

    // 6. Channel<T>: bounded backpressure, trySend/tryReceive, receive(Timeout), close(), and range-based for loop
    {
        Channel<int> ch(2);
        CHECK(ch.capacity() == 2);
        CHECK(ch.isEmpty());
        CHECK(ch.trySend(10));
        CHECK(ch.trySend(20));
        CHECK(!ch.trySend(30));
        CHECK(!ch.send(30, Timeout{10}));

        auto first = ch.tryReceive();
        CHECK(first.has_value() && *first == 10);
        CHECK(ch.send(30));

        auto producer = Thread::create([ch](Thread&) mutable {
            ch.send(40);
            ch.send(50);
            ch.close();
        });
        producer->start();

        List<int> received;
        for (int v : ch)
            received.append(v);

        producer->wait();
        CHECK(ch.isClosed());
        CHECK(received == (List<int>{20, 30, 40, 50}));
        CHECK(!ch.send(99));
        CHECK(!ch.receive(Timeout{5}).has_value());
    }

    // 7. Async(...), Future<T>::get(Timeout), .then(...), exception propagation, and whenAll(...)
    {
        auto slowFuture = Async([]() -> int {
            Thread::msleep(40);
            return 21;
        });
        CHECK(!slowFuture.get(Timeout{5}).has_value());
        const auto val = slowFuture.get(Timeout{2000});
        CHECK(val.has_value() && *val == 21);

        auto chained = Async([](int a, int b) { return a + b; }, 10, 11)
            .then([](int x) { return x * 2; })
            .then([](int x) { return String::number(x); });
        CHECK(chained.get() == "42");

        List<Future<int>> batch;
        for (int i = 1; i <= 5; ++i)
            batch.append(Async([i]() { return i * i; }));
        const List<int> squares = whenAll(batch).get();
        CHECK(squares == (List<int>{1, 4, 9, 16, 25}));

        auto heterogenous = whenAll(
            Async([]() -> int { return 7; }),
            Async([]() -> String { return "ok"; })
        ).get();
        CHECK(std::get<0>(heterogenous) == 7);
        CHECK(std::get<1>(heterogenous) == "ok");

        auto failing = Async([]() -> int {
            throw std::runtime_error("async failure");
        });
        bool caught = false;
        try
        {
            (void)failing.get();
        }
        catch (const std::runtime_error& e)
        {
            caught = (String(e.what()) == "async failure");
        }
        CHECK(caught);
    }

    // 8. Thread::id(), Thread::self(), Thread::running(), Thread::loop, ThreadGroup GC + start(id)/stop(id)/stop() i Channel::waitForSpace
    {
        static AtomicInt hits101{0};
        static AtomicInt hits102{0};
        static AtomicInt seenSelfId{0};
        hits101.store(0);
        hits102.store(0);
        seenSelfId.store(0);

        struct LocalHelpers
        {
            static void workerFn(int id)
            {
                if (Thread::self())
                    seenSelfId.store(Thread::self()->id());
                if (id == 101)
                    hits101.fetch_add(1, std::memory_order_relaxed);
                else if (id == 102)
                    hits102.fetch_add(1, std::memory_order_relaxed);
            }

            static bool selfStoppingFn(int id)
            {
                if (id == 201)
                    hits101.fetch_add(1, std::memory_order_relaxed);
                return false; // self-terminates after 1 step
            }
        };

        ThreadGroup loopGroup;
        // Long 5000 ms interval — verify that stop(101) wakes the thread immediately (< 500 ms)
        loopGroup.loop(LocalHelpers::workerFn, 101, 5000);
        loopGroup.loop(LocalHelpers::workerFn, 102, 10);

        Thread::msleep(40);
        CHECK(hits101.load() >= 1);
        CHECK(hits102.load() >= 2);
        CHECK(seenSelfId.load() == 101 || seenSelfId.load() == 102);

        ElapsedTimer stopTimer;
        stopTimer.start();
        CHECK(loopGroup.stop(101));
        CHECK(stopTimer.elapsed() < 500);
        CHECK(loopGroup.byId(101) != nullptr);
        CHECK(!loopGroup.byId(101)->running());
        CHECK(loopGroup.byId(102)->running());

        // Resume thread 101 via start(101)
        const int beforeRestart = hits101.load();
        CHECK(loopGroup.start(101));
        Thread::msleep(30);
        CHECK(hits101.load() > beforeRestart);

        // Mini-GC and reusing the same ID after self-termination (return false)
        loopGroup.loop(LocalHelpers::selfStoppingFn, 201, 10);
        Thread::msleep(30);
        CHECK(loopGroup.collectFinished() == 1);
        CHECK(loopGroup.byId(201) == nullptr);

        // Restarting a worker with the same ID 201
        loopGroup.loop(LocalHelpers::selfStoppingFn, 201, 10);
        Thread::msleep(30);
        loopGroup.stop();

        // Subclassing Thread + step() returning bool
        class CustomWorker : public Thread
        {
        public:
            CustomWorker(int id, Channel<int> out) : Thread(id), m_out(std::move(out))
            {
                setInterval(5);
            }

        protected:
            bool step() override
            {
                if (!m_out.waitForSpace(Timeout{50}))
                    return true;
                ++m_count;
                m_out.trySend(id() * 10 + m_count);
                return m_count < 3;
            }

        private:
            Channel<int> m_out;
            int m_count = 0;
        };

        Channel<int> ch(1);
        CHECK(ch.waitForSpace(Timeout{10}));
        {
            ThreadGroup<CustomWorker> customTypedGroup;
            customTypedGroup.add(5, ch);
            customTypedGroup.start(5);

            CHECK(ch.receive(Timeout{500}) == 51);
            CHECK(ch.receive(Timeout{500}) == 52);
            CHECK(ch.receive(Timeout{500}) == 53);
            Thread::msleep(20);
            CHECK(customTypedGroup.collectFinished() == 1);
        }

        // Deterministic verification of Channel::waitForSpace(Timeout) when buffer is full
        Channel<int> cap1(1);
        CHECK(cap1.waitForSpace(Timeout{10}));
        CHECK(cap1.trySend(99));
        CHECK(!cap1.waitForSpace(Timeout{10}));
        CHECK(cap1.receive() == 99);
        CHECK(cap1.waitForSpace(Timeout{10}));
    }

    // 9. CancelToken + AtomicInt + AtomicBool
    {
        CancelToken empty = CancelToken::none();
        CHECK(!empty.isValid());
        CHECK(!empty.isCanceled());
        empty.cancel();
        CHECK(!empty.isCanceled());

        CancelToken token;
        CHECK(token.isValid());
        CHECK(!token.isCanceled());
        CancelToken copy = token;
        token.cancel();
        CHECK(token.isCanceled());
        CHECK(copy.isCanceled());

        AtomicInt counter{10};
        CHECK(counter.load() == 10);
        counter.store(15);
        CHECK(counter.exchange(20) == 15);
        int expected = 20;
        CHECK(counter.compare_exchange_strong(expected, 25));
        CHECK(counter.load() == 25);

        AtomicBool flag{false};
        CHECK(!flag.load());
        flag.store(true);
        CHECK(flag.exchange(false));
        CHECK(!flag.load());
    }

    // 10. Mutex, RecursiveMutex, and MutexLocker (mutex(), nullptr, tryLock while mutex is locked)
    {
        Mutex mtx;
        MutexLocker<Mutex> nullLocker(static_cast<Mutex*>(nullptr));
        CHECK(!nullLocker.isLocked());
        CHECK(nullLocker.mutex() == nullptr);
        nullLocker.unlock();
        nullLocker.relock();
        CHECK(!nullLocker.isLocked());

        MutexLocker locker(&mtx);
        CHECK(locker.mutex() == &mtx);
        CHECK(locker.isLocked());
        CHECK(!mtx.tryLock());
        locker.unlock();
        CHECK(!locker.isLocked());
        CHECK(mtx.tryLock());
        mtx.unlock();
        locker.relock();
        CHECK(locker.isLocked());

        RecursiveMutex rmtx;
        CHECK(rmtx.tryLock());
        rmtx.lock();
        rmtx.unlock();
        rmtx.unlock();
        MutexLocker<RecursiveMutex> rlock(rmtx);
        CHECK(rlock.mutex() == &rmtx);
        CHECK(rlock.isLocked());
    }

    // 11. WaitCondition: wait(mutex), wait(mutex, pred), wait(mutex, timeMs), wait(mutex, timeMs, pred), wakeOne, wakeAll
    {
        Mutex mtx;
        WaitCondition cv;
        bool ready = false;
        int wokenCount = 0;

        {
            MutexLocker lock(mtx);
            CHECK(!cv.wait(mtx, 10UL));
            CHECK(!cv.wait(mtx, 10UL, [&ready]() { return ready; }));
        }

        auto waiter1 = Thread::create([&]() {
            MutexLocker lock(mtx);
            cv.wait(mtx, [&ready]() { return ready; });
            ++wokenCount;
        });
        auto waiter2 = Thread::create([&]() {
            MutexLocker lock(mtx);
            while (!ready)
                cv.wait(mtx);
            ++wokenCount;
        });
        waiter1->start();
        waiter2->start();
        Thread::msleep(15);

        {
            MutexLocker lock(mtx);
            ready = true;
        }
        cv.wakeAll();
        waiter1->wait();
        waiter2->wait();
        CHECK(wokenCount == 2);

        bool singleReady = false;
        auto singleWaiter = Thread::create([&]() {
            MutexLocker lock(mtx);
            const bool ok = cv.wait(mtx, 500UL, [&singleReady]() { return singleReady; });
            if (ok)
                ++wokenCount;
        });
        singleWaiter->start();
        Thread::msleep(15);
        {
            MutexLocker lock(mtx);
            singleReady = true;
        }
        cv.wakeOne();
        singleWaiter->wait();
        CHECK(wokenCount == 3);
    }

    // 12. Thread: id/setId, name/setName, interval/setInterval, idealThreadCount, currentThreadId, sleep/msleep/usleep, loop, step, self-wait
    {
        CHECK(Thread::idealThreadCount() >= 1u);
        const auto mainTid = Thread::currentThreadId();
        CHECK(mainTid != 0);

        Thread::sleep(0);
        Thread::msleep(0);
        Thread::msleep(2);
        Thread::usleep(0);
        Thread::usleep(500);

        Thread plain(77);
        CHECK(plain.id() == 77);
        plain.setId(88);
        CHECK(plain.id() == 88);
        CHECK(plain.name().isEmpty());
        plain.setName("plain-worker");
        CHECK(plain.name() == "plain-worker");
        CHECK(plain.interval() == 0);
        plain.setInterval(-5);
        CHECK(plain.interval() == 0);
        plain.setInterval(std::chrono::milliseconds(12));
        CHECK(plain.interval() == 12);
        CHECK(plain.isFinished());
        CHECK(!plain.isRunning());
        CHECK(!plain.isInterruptionRequested());

        // Default Thread::run() + default step() returning false
        plain.start();
        plain.wait();
        CHECK(plain.isFinished());
        CHECK(plain.isInterruptionRequested());

        // Thread with void() task, inspecting currentThreadId, and calling wait() from inside the thread itself
        AtomicBool differentTid{false};
        AtomicBool selfWaitCalled{false};
        Thread::Ptr selfWaitThread;
        selfWaitThread = Thread::create([&]() {
            differentTid.store(Thread::currentThreadId() != mainTid);
            if (Thread::self())
            {
                Thread::self()->wait();
                selfWaitCalled.store(true);
            }
        });
        selfWaitThread->start();
        for (int i = 0; i < 200 && !selfWaitCalled.load(); ++i)
            Thread::msleep(5);
        CHECK(differentTid.load());
        CHECK(selfWaitCalled.load());
        while (!selfWaitThread->isFinished())
            Thread::msleep(2);

        // Duplicate start() on a running thread (no-op) + requestInterruption()
        AtomicInt loopHits{0};
        auto t1 = Thread::create([&](Thread& self) {
            while (!self.isInterruptionRequested())
            {
                ++loopHits;
                Thread::msleep(2);
            }
        });
        t1->start();
        t1->start();
        Thread::msleep(10);
        t1->requestInterruption();
        t1->wait();
        CHECK(t1->isFinished());
        CHECK(loopHits.load() >= 1);

        // Thread::loop overloads (without id, with duration, returning void/bool)
        AtomicInt anonHits{0};
        auto anonLoop = Thread::loop([&]() -> bool {
            ++anonHits;
            return false;
        }, 5);
        anonLoop->wait();
        CHECK(anonHits.load() == 1);

        AtomicInt durHits{0};
        auto durLoop = Thread::loop([&](Thread& self) {
            ++durHits;
            self.requestInterruption();
        }, 303, std::chrono::milliseconds(5));
        durLoop->wait();
        CHECK(durHits.load() == 1);

        AtomicInt durAnonHits{0};
        auto durAnonLoop = Thread::loop([&]() {
            ++durAnonHits;
            return false;
        }, std::chrono::milliseconds(5));
        durAnonLoop->wait();
        CHECK(durAnonHits.load() == 1);
    }

    // 13. ThreadPool: globalInstance, activeThreadCount, waitForDone(timeout), ThreadPool(0), start(nullptr)
    {
        ThreadPool* global = ThreadPool::globalInstance();
        CHECK(global != nullptr);
        CHECK(global->maxThreadCount() >= 1);

        AtomicInt globalRan{0};
        global->start([&globalRan]() { ++globalRan; });
        CHECK(global->waitForDone(2000));
        CHECK(globalRan.load() == 1);

        ThreadPool zeroPool(0);
        CHECK(zeroPool.maxThreadCount() == 1);
        zeroPool.start(nullptr);
        CHECK(zeroPool.activeThreadCount() == 0);

        AtomicBool insideTask{false};
        AtomicInt observedActive{0};
        zeroPool.start([&]() {
            observedActive.store(zeroPool.activeThreadCount());
            insideTask.store(true);
            Thread::msleep(45);
        });
        while (!insideTask.load())
            Thread::msleep(2);
        CHECK(observedActive.load() >= 1);
        CHECK(!zeroPool.waitForDone(5));
        CHECK(zeroPool.waitForDone(2000));
        CHECK(zeroPool.activeThreadCount() == 0);
    }

    // 14. ThreadGroup: isEmpty, begin/end, byName, start(name), stop(name), waitAll, clear, add(unique_ptr), loop(fn, ms)
    {
        ThreadGroup<> grp;
        CHECK(grp.isEmpty());
        CHECK(grp.begin() == grp.end());
        CHECK(grp.byId(9999) == nullptr);
        CHECK(grp.byName("missing") == nullptr);
        CHECK(!grp.start(9999));
        CHECK(!grp.start("missing"));
        CHECK(!grp.stop(9999));
        CHECK(!grp.stop("missing"));

        CHECK(grp.add(static_cast<Thread*>(nullptr)) == nullptr);
        CHECK(grp.add(Thread::Ptr{}) == nullptr);

        AtomicInt namedHits{0};
        auto namedPtr = Thread::create([&namedHits](Thread& self) {
            while (self.isRunning())
            {
                ++namedHits;
                self.msleep(5);
            }
        });
        namedPtr->setName("alpha");
        Thread* rawAlpha = grp.add(std::move(namedPtr));
        CHECK(rawAlpha != nullptr);
        CHECK(!grp.isEmpty());
        CHECK(grp.byName("alpha") == rawAlpha);

        int iterCount = 0;
        for (const auto& item : grp)
        {
            if (item)
                ++iterCount;
        }
        CHECK(iterCount == 1);

        CHECK(grp.start("alpha"));
        Thread::msleep(18);
        CHECK(grp.stop("alpha"));
        CHECK(namedHits.load() >= 1);

        AtomicInt loopHits{0};
        grp.loop([&loopHits]() { ++loopHits; }, 5);
        grp.loop([&loopHits](int) { ++loopHits; }, 555, 5000);
        grp.loop([&loopHits](int) { ++loopHits; }, 555, 5);
        Thread::msleep(18);
        grp.clear();
        CHECK(grp.isEmpty());
        CHECK(loopHits.load() >= 1);

        AtomicInt oneshotDone{0};
        grp.add([&oneshotDone](Thread&) { ++oneshotDone; });
        grp.add([&oneshotDone](Thread&) { ++oneshotDone; });
        grp.startAll();
        grp.waitAll();
        CHECK(oneshotDone.load() == 2);
    }

    // 15. Channel: warianty chrono::duration, sendAll, drain, drainStdVector, compactIfNeededLocked, capacity == 0
    {
        Channel<int> unbounded;
        CHECK(unbounded.capacity() == 0);
        CHECK(unbounded.waitForSpace());
        CHECK(unbounded.waitForSpace(Timeout{10}));
        CHECK(unbounded.waitForSpace(std::chrono::milliseconds(10)));

        List<int> items{1, 2, 3, 4};
        CHECK(unbounded.sendAll(items) == 4);
        CHECK(unbounded.size() == 4);
        CHECK(unbounded.drain() == (List<int>{1, 2, 3, 4}));
        CHECK(unbounded.isEmpty());

        unbounded.send(10);
        unbounded.send(20);
        auto vec = unbounded.drainStdVector();
        CHECK(vec.size() == 2 && vec[0] == 10 && vec[1] == 20);

        for (int i = 0; i < 80; ++i)
            CHECK(unbounded.trySend(i));
        for (int i = 0; i < 80; ++i)
        {
            auto v = unbounded.tryReceive();
            CHECK(v.has_value() && *v == i);
        }
        CHECK(unbounded.isEmpty());

        Channel<int> bounded(1);
        CHECK(bounded.send(11, std::chrono::milliseconds(20)));
        CHECK(!bounded.send(22, std::chrono::milliseconds(5)));
        CHECK(!bounded.waitForSpace(std::chrono::milliseconds(5)));
        auto r1 = bounded.receive(std::chrono::milliseconds(20));
        CHECK(r1.has_value() && *r1 == 11);
        CHECK(!bounded.receive(std::chrono::milliseconds(5)).has_value());
        CHECK(bounded.send(33, Timeout{-1}));
        auto r2 = bounded.receive(std::chrono::milliseconds(-1));
        CHECK(r2.has_value() && *r2 == 33);

        unbounded.close();
        CHECK(unbounded.sendAll(items) == 0);
        CHECK(!unbounded.waitForSpace());
        CHECK(!unbounded.waitForSpace(Timeout{5}));
        CHECK(!unbounded.waitForSpace(std::chrono::milliseconds(5)));
    }

    // 16. Future<void>, Future<T> with chrono::duration and custom thread pool, and whenAll(List<Future<void>>)
    {
        Future<int> invalidInt;
        CHECK(!invalidInt.isValid());
        CHECK(!invalidInt.isReady());
        invalidInt.wait();
        CHECK(!invalidInt.waitFor(Timeout{5}));
        CHECK(!invalidInt.waitFor(std::chrono::milliseconds(5)));

        Future<void> invalidVoid;
        CHECK(!invalidVoid.isValid());
        CHECK(!invalidVoid.isReady());
        invalidVoid.wait();
        CHECK(!invalidVoid.waitFor(Timeout{5}));
        CHECK(!invalidVoid.waitFor(std::chrono::milliseconds(5)));

        ThreadPool dedicatedPool(2);
        AtomicInt voidSteps{0};
        auto vfSlow = Async(dedicatedPool, [&voidSteps]() {
            Thread::msleep(35);
            ++voidSteps;
        });
        CHECK(vfSlow.isValid());
        CHECK(!vfSlow.get(Timeout{5}));
        CHECK(!vfSlow.get(std::chrono::milliseconds(5)));
        CHECK(vfSlow.get(std::chrono::milliseconds(2000)));
        CHECK(vfSlow.isReady());
        CHECK(voidSteps.load() == 1);

        auto vfChained = Async([&voidSteps]() { ++voidSteps; })
            .then(dedicatedPool, [&voidSteps]() { ++voidSteps; })
            .then([&voidSteps]() { ++voidSteps; });
        vfChained.get();
        CHECK(voidSteps.load() == 4);

        auto vfNeg = Async([]() {});
        CHECK(vfNeg.waitFor(Timeout{-1}));
        CHECK(vfNeg.waitFor(std::chrono::milliseconds(-1)));

        auto intFut = Async(dedicatedPool, []() {
            Thread::msleep(30);
            return 15;
        }).then(dedicatedPool, [](int x) { return x + 27; });
        auto maybeInt = intFut.get(std::chrono::milliseconds(2000));
        CHECK(maybeInt.has_value() && *maybeInt == 42);
        CHECK(intFut.waitFor(Timeout{-1}));
        CHECK(intFut.waitFor(std::chrono::milliseconds(-1)));

        AtomicInt batchVoidCount{0};
        List<Future<void>> voidBatch;
        for (int i = 0; i < 4; ++i)
            voidBatch.append(Async([&batchVoidCount]() { ++batchVoidCount; }));
        whenAll(voidBatch).get();
        CHECK(batchVoidCount.load() == 4);

        auto failingVoid = Async([]() {
            throw std::runtime_error("void failure");
        });
        bool caughtVoidErr = false;
        try
        {
            failingVoid.get();
        }
        catch (const std::runtime_error& e)
        {
            caughtVoidErr = (String(e.what()) == "void failure");
        }
        CHECK(caughtVoidErr);
    }

    // 14. ThreadGroup::where / any / all / count / first with flat Item and Item(&Class::field)
    {
        struct TaskRecord
        {
            int priority = 0;
            bool active = false;
        };
        using Kite::Item;
        const List<TaskRecord> records{{1, false}, {5, true}, {9, true}};
        const auto highActive = records.where(Item(&TaskRecord::active) && Item(&TaskRecord::priority) >= 5);
        CHECK(highActive.size() == 2);

        ThreadGroup<> queryGroup;
        auto* t1 = queryGroup.add([](Thread&) {});
        t1->setName("SyncWorker-1");
        auto* t2 = queryGroup.add([](Thread&) {});
        t2->setName("BgWorker-2");

        t1->setId(101);
        t2->setId(202);

        CHECK(queryGroup.any(Item.name().startsWith("Sync")));
        CHECK(!queryGroup.all(Item.name().startsWith("Sync")));
        CHECK(queryGroup.count(Item.name().contains("Worker")) == 2);
        CHECK(queryGroup.first(Item.name() == "BgWorker-2") == t2);
        CHECK(queryGroup.where(Item.name().startsWith("Sync")).size() == 1);
        CHECK(queryGroup.ids() == (Kite::List<int>{101, 202}));
        CHECK(queryGroup.ids(Item.name().startsWith("Bg")) == (Kite::List<int>{202}));
    }

    return 0;
}
