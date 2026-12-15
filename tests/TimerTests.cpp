#include <Kite/Core.h>

using Kite::AtomicBool;
using Kite::AtomicInt;
using Kite::Days;
using Kite::ElapsedTimer;
using Kite::Hours;
using Kite::Milliseconds;
using Kite::Minutes;
using Kite::Seconds;
using Kite::String;
using Kite::Thread;
using Kite::BackoffPolicy;
using Kite::RateLimiter;
using Kite::Timeout;
using Kite::Timer;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

namespace
{
    int testParseDurationMs()
    {
        bool ok = true;

        // Puste i niepoprawne napisy
        CHECK(Kite::parseDurationMs("", &ok) == 0 && !ok);
        ok = true;
        CHECK(Kite::parseDurationMs("   \t\n  ", &ok) == 0 && !ok);
        ok = true;
        CHECK(Kite::parseDurationMs("ms", &ok) == 0 && !ok);
        ok = true;
        CHECK(Kite::parseDurationMs("-10s", &ok) == 0 && !ok);
        ok = true;
        CHECK(Kite::parseDurationMs("10unknown", &ok) == 0 && !ok);
        ok = true;
        CHECK(Kite::parseDurationMs("1.2.3s", &ok) == 0 && !ok);
        ok = true;
        CHECK(Kite::parseDurationMs(".s", &ok) == 0 && !ok);

        // Integer units and unit name aliases
        ok = false;
        CHECK(Kite::parseDurationMs("250ms", &ok) == 250 && ok);
        CHECK(Kite::parseDurationMs("  40 msec ", &ok) == 40 && ok);
        CHECK(Kite::parseDurationMs("15 MSECS", &ok) == 15 && ok);

        CHECK(Kite::parseDurationMs("5", &ok) == 5000 && ok);
        CHECK(Kite::parseDurationMs("3s", &ok) == 3000 && ok);
        CHECK(Kite::parseDurationMs("4 sec", &ok) == 4000 && ok);
        CHECK(Kite::parseDurationMs("2 secs", &ok) == 2000 && ok);
        CHECK(Kite::parseDurationMs("1 second", &ok) == 1000 && ok);
        CHECK(Kite::parseDurationMs("6 seconds", &ok) == 6000 && ok);

        CHECK(Kite::parseDurationMs("2m", &ok) == 120000 && ok);
        CHECK(Kite::parseDurationMs("3 min", &ok) == 180000 && ok);
        CHECK(Kite::parseDurationMs("4 mins", &ok) == 240000 && ok);
        CHECK(Kite::parseDurationMs("1 minute", &ok) == 60000 && ok);
        CHECK(Kite::parseDurationMs("5 minutes", &ok) == 300000 && ok);

        CHECK(Kite::parseDurationMs("1h", &ok) == 3600000 && ok);
        CHECK(Kite::parseDurationMs("2 hr", &ok) == 7200000 && ok);
        CHECK(Kite::parseDurationMs("3 hrs", &ok) == 10800000 && ok);
        CHECK(Kite::parseDurationMs("1 hour", &ok) == 3600000 && ok);
        CHECK(Kite::parseDurationMs("2 hours", &ok) == 7200000 && ok);

        CHECK(Kite::parseDurationMs("1d", &ok) == 86400000 && ok);
        CHECK(Kite::parseDurationMs("1 day", &ok) == 86400000 && ok);
        CHECK(Kite::parseDurationMs("2 days", &ok) == 172800000 && ok);

        CHECK(Kite::parseDurationMs("1w", &ok) == 604800000 && ok);
        CHECK(Kite::parseDurationMs("1 wk", &ok) == 604800000 && ok);
        CHECK(Kite::parseDurationMs("1 week", &ok) == 604800000 && ok);
        CHECK(Kite::parseDurationMs("2 weeks", &ok) == 1209600000 && ok);

        // Floating-point values
        CHECK(Kite::parseDurationMs("1.5s", &ok) == 1500 && ok);
        CHECK(Kite::parseDurationMs("0.25m", &ok) == 15000 && ok);
        CHECK(Kite::parseDurationMs("2.5h", &ok) == 9000000 && ok);
        CHECK(Kite::parseDurationMs(".5s", &ok) == 500 && ok);

        // Calling with ok == nullptr
        CHECK(Kite::parseDurationMs("750ms") == 750);
        CHECK(Kite::parseDurationMs("invalid") == 0);

        return 0;
    }

    int testElapsedTimer()
    {
        ElapsedTimer et;
        CHECK(!et.isValid());
        CHECK(et.elapsed() == 0);
        CHECK(et.usecsElapsed() == 0);
        CHECK(et.nsecsElapsed() == 0);
        CHECK(et.secsElapsed() == 0.0);
        CHECK(et.hasExpired(100));

        // restart() on an invalid ElapsedTimer returns 0 and starts it
        CHECK(et.restart() == 0);
        CHECK(et.isValid());

        et.invalidate();
        CHECK(!et.isValid());

        et.start();
        CHECK(et.isValid());
        CHECK(!et.hasExpired(5000));

        Thread::msleep(20);
        CHECK(et.elapsed() >= 15);
        CHECK(et.usecsElapsed() >= 15000);
        CHECK(et.nsecsElapsed() >= 15000000);
        CHECK(et.secsElapsed() >= 0.015);
        CHECK(et.hasExpired(10));

        const auto prev = et.restart();
        CHECK(prev >= 15);
        CHECK(et.isValid());
        CHECK(et.elapsed() < 50);

        et.invalidate();
        CHECK(!et.isValid());
        CHECK(et.elapsed() == 0);
        CHECK(et.hasExpired(5000));

        return 0;
    }

    int testTimerLifecycleAndModes()
    {
        // Default settings and getters/setters
        Timer timer;
        CHECK(!timer.isActive());
        CHECK(!timer.isSingleShot());
        CHECK(timer.interval() == 100);

        timer.setInterval(25);
        CHECK(timer.interval() == 25);
        timer.setInterval(0);
        CHECK(timer.interval() == 1);
        timer.setInterval(-10);
        CHECK(timer.interval() == 1);

        timer.setSingleShot(true);
        CHECK(timer.isSingleShot());
        timer.setSingleShot(false);
        CHECK(!timer.isSingleShot());

        // onTimeout() + zero-argument start()
        AtomicInt ticks{0};
        timer.setInterval(10);
        timer.onTimeout([&ticks]() { ticks.fetch_add(1); });
        timer.start();
        CHECK(timer.isActive());
        Thread::msleep(45);

        // Dynamic interval change while running
        timer.setInterval(12);
        CHECK(timer.interval() == 12);
        Thread::msleep(30);

        timer.stop();
        CHECK(!timer.isActive());
        const int countAtStop = ticks.load();
        CHECK(countAtStop >= 2);

        // Counter stops incrementing after stop(); repeated stop() is safe
        Thread::msleep(25);
        timer.stop();
        CHECK(ticks.load() == countAtStop);

        // Restarting an active timer with a new callback
        AtomicInt secondTicks{0};
        timer.start(10, [&secondTicks]() { secondTicks.fetch_add(1); });
        CHECK(timer.isActive());
        Thread::msleep(15);
        timer.start(10, [&secondTicks]() { secondTicks.fetch_add(10); });
        CHECK(timer.isActive());
        Thread::msleep(35);
        timer.stop();
        CHECK(secondTicks.load() >= 10);

        // Timer without a callback set (no crash in runLoop)
        Timer emptyCbTimer;
        emptyCbTimer.start(8);
        CHECK(emptyCbTimer.isActive());
        Thread::msleep(20);
        emptyCbTimer.stop();
        CHECK(!emptyCbTimer.isActive());

        // SingleShot on a Timer instance
        AtomicInt singleCount{0};
        Timer single;
        single.setSingleShot(true);
        CHECK(single.isSingleShot());
        single.start(10, [&singleCount]() { singleCount.fetch_add(1); });
        Thread::msleep(40);
        CHECK(singleCount.load() == 1);
        CHECK(!single.isActive());

        // Static Timer::singleShot
        Timer::singleShot(5, nullptr);
        AtomicBool staticFired{false};
        Timer::singleShot(12, [&staticFired]() { staticFired.store(true); });
        ElapsedTimer waitStatic;
        waitStatic.start();
        while (!staticFired.load() && !waitStatic.hasExpired(1000))
            Thread::msleep(5);
        CHECK(staticFired.load());

        // Destructor of an active timer
        AtomicInt scopedTicks{0};
        {
            Timer scopedTimer;
            scopedTimer.start(8, [&scopedTicks]() { scopedTicks.fetch_add(1); });
            CHECK(scopedTimer.isActive());
            Thread::msleep(20);
        }
        const int afterDestroy = scopedTicks.load();
        CHECK(afterDestroy >= 1);
        Thread::msleep(20);
        CHECK(scopedTicks.load() == afterDestroy);

        return 0;
    }

    int testDurationTypesAndTimeout()
    {
        const Timeout tMs(250);
        CHECK(tMs.milliseconds == 250);

        const Timeout tChronoMs(Milliseconds(150));
        CHECK(tChronoMs.milliseconds == 150);

        const Timeout tSec(Seconds(3));
        CHECK(tSec.milliseconds == 3000);

        const Timeout tMin(Minutes(2));
        CHECK(tMin.milliseconds == 120000);

        const Timeout tHour(Hours(1));
        CHECK(tHour.milliseconds == 3600000);

        const Timeout tDay(Days(1));
        CHECK(tDay.milliseconds == 86400000);

        const Milliseconds combined = Minutes(1) + Seconds(30) + Milliseconds(500);
        CHECK(combined.count() == 90500);

        return 0;
    }

    int testRateLimiter()
    {
        RateLimiter limiter(10.0, 3.0);
        CHECK(limiter.ratePerSecond() == 10.0);
        CHECK(limiter.burstCapacity() == 3.0);
        CHECK(limiter.availableTokens() >= 2.99 && limiter.availableTokens() <= 3.01);
        CHECK(limiter.waitTimeMs(1.0) == 0);

        CHECK(limiter.tryAcquire());
        CHECK(limiter.tryAcquire(2.0));
        CHECK(!limiter.tryAcquire());
        CHECK(!limiter.tryAcquire(0.5));

        CHECK(!limiter.tryAcquire(4.0));
        CHECK(limiter.waitTimeMs(4.0) == -1);
        CHECK(limiter.acquire(4.0) == -1);

        const Kite::int64 estWait = limiter.waitTimeMs(1.0);
        CHECK(estWait > 0 && estWait <= 150);

        const Kite::int64 waited = limiter.acquire(1.0);
        CHECK(waited >= 80);
        CHECK(!limiter.tryAcquire());

        limiter.reset();
        CHECK(limiter.availableTokens() >= 2.99);
        CHECK(limiter.tryAcquire(3.0));
        CHECK(!limiter.tryAcquire());

        RateLimiter mtLimiter(10.0, 5.0);
        AtomicInt acquiredCount{0};
        Kite::List<Thread::Ptr> threads;
        for (int t = 0; t < 4; ++t)
        {
            threads.append(Thread::create(
                [&mtLimiter, &acquiredCount]()
                {
                    for (int i = 0; i < 5; ++i)
                    {
                        if (mtLimiter.tryAcquire(1.0))
                            acquiredCount.fetch_add(1);
                    }
                }
            ));
            threads.last()->start();
        }
        for (auto& th : threads)
            th->wait();
        CHECK(acquiredCount.load() == 5);

        return 0;
    }

    int testBackoffPolicy()
    {
        BackoffPolicy fixedPolicy(4, 10, 100, 2.0, BackoffPolicy::JitterMode::None);
        CHECK(fixedPolicy.nextDelayMs(0) == 10);
        CHECK(fixedPolicy.nextDelayMs(1) == 20);
        CHECK(fixedPolicy.nextDelayMs(2) == 40);
        CHECK(fixedPolicy.nextDelayMs(3) == 80);
        CHECK(fixedPolicy.nextDelayMs(4) == 100);
        CHECK(fixedPolicy.nextDelayMs(10) == 100);

        BackoffPolicy fullJitter(3, 20, 200, 2.0, BackoffPolicy::JitterMode::Full);
        for (int i = 0; i < 20; ++i)
        {
            const Kite::int64 d = fullJitter.nextDelayMs(2);
            CHECK(d >= 0 && d <= 80);
        }

        BackoffPolicy partialJitter(3, 20, 200, 2.0, BackoffPolicy::JitterMode::Partial);
        for (int i = 0; i < 20; ++i)
        {
            const Kite::int64 d = partialJitter.nextDelayMs(2);
            CHECK(d >= 40 && d <= 80);
        }

        BackoffPolicy retryExec(4, 5, 20, 2.0, BackoffPolicy::JitterMode::None);
        int attempts = 0;
        const int result = retryExec.execute(
            [&attempts]()
            {
                ++attempts;
                return attempts * 10;
            },
            [](int val) { return val < 30; }
        );
        CHECK(result == 30);
        CHECK(attempts == 3);

        int failAttempts = 0;
        const int failRes = retryExec.execute(
            [&failAttempts]()
            {
                ++failAttempts;
                return -1;
            },
            [](int val) { return val < 0; }
        );
        CHECK(failRes == -1);
        CHECK(failAttempts == 5);

        BackoffPolicy boolPolicy(3, 5, 15, 2.0, BackoffPolicy::JitterMode::None);
        int boolCalls = 0;
        const bool ok = boolPolicy.execute(
            [&boolCalls]()
            {
                ++boolCalls;
                return boolCalls >= 2;
            }
        );
        CHECK(ok);
        CHECK(boolCalls == 2);

        return 0;
    }
} // namespace

int main()
{
    int rc = 0;
    if ((rc = testParseDurationMs()) != 0)
        return rc;
    if ((rc = testElapsedTimer()) != 0)
        return rc;
    if ((rc = testTimerLifecycleAndModes()) != 0)
        return rc;
    if ((rc = testDurationTypesAndTimeout()) != 0)
        return rc;
    if ((rc = testRateLimiter()) != 0)
        return rc;
    if ((rc = testBackoffPolicy()) != 0)
        return rc;

    return 0;
}
