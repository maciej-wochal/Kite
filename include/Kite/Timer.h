// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Containers.h"
#include "Thread.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <type_traits>
#include <utility>

namespace Kite
{
    using Milliseconds = std::chrono::milliseconds;
    using Milliseconds = std::chrono::milliseconds;
    using Seconds = std::chrono::seconds;
    using Minutes = std::chrono::minutes;
    using Hours = std::chrono::hours;
    using Days = std::chrono::days;

    inline int64 parseDurationMs(StringView text, bool* ok = nullptr)
    {
        auto setOk = [ok](bool v)
        {
            if (ok)
                *ok = v;
        };

        const String trimmed = text.trimmed().toString();
        if (trimmed.isEmpty())
        {
            setOk(false);
            return 0;
        }

        sizetype numEnd = 0;
        bool hasDot = false;
        while (numEnd < trimmed.size())
        {
            const char c = trimmed[numEnd];
            if (std::isdigit(static_cast<unsigned char>(c)))
            {
                ++numEnd;
            }
            else if (c == '.' && !hasDot)
            {
                hasDot = true;
                ++numEnd;
            }
            else
            {
                break;
            }
        }

        if (numEnd == 0)
        {
            setOk(false);
            return 0;
        }

        const String numPart = trimmed.left(numEnd);
        const String unitPart = trimmed.mid(numEnd).trimmed().toLower();

        int64 multiplierMs = 1000LL;
        if (unitPart == "ms" || unitPart == "msec" || unitPart == "msecs")
            multiplierMs = 1LL;
        else if (unitPart.isEmpty() || unitPart == "s" || unitPart == "sec" || unitPart == "secs" || unitPart == "second" || unitPart == "seconds")
            multiplierMs = 1000LL;
        else if (unitPart == "m" || unitPart == "min" || unitPart == "mins" || unitPart == "minute" || unitPart == "minutes")
            multiplierMs = 60LL * 1000LL;
        else if (unitPart == "h" || unitPart == "hr" || unitPart == "hrs" || unitPart == "hour" || unitPart == "hours")
            multiplierMs = 3600LL * 1000LL;
        else if (unitPart == "d" || unitPart == "day" || unitPart == "days")
            multiplierMs = 86400LL * 1000LL;
        else if (unitPart == "w" || unitPart == "wk" || unitPart == "week" || unitPart == "weeks")
            multiplierMs = 7LL * 86400LL * 1000LL;
        else
        {
            setOk(false);
            return 0;
        }

        if (!hasDot)
        {
            bool numOk = false;
            const int64 base = numPart.toLongLong(&numOk);
            if (!numOk || base < 0)
            {
                setOk(false);
                return 0;
            }
            setOk(true);
            return base * multiplierMs;
        }

        bool dblOk = false;
        const double baseDbl = numPart.toDouble(&dblOk);
        if (!dblOk || baseDbl < 0.0)
        {
            setOk(false);
            return 0;
        }
        setOk(true);
        return static_cast<int64>(baseDbl * static_cast<double>(multiplierMs) + 0.5);
    }

    class ElapsedTimer
    {
    public:
        using Clock = std::chrono::steady_clock;

        ElapsedTimer() noexcept = default;

        void start() noexcept
        {
            startTime = Clock::now();
            valid = true;
        }

        int64 restart() noexcept
        {
            const auto now = Clock::now();
            const int64 ms = valid ? std::chrono::duration_cast<std::chrono::milliseconds>(now - startTime).count() : 0;
            startTime = now;
            valid = true;
            return ms;
        }

        void invalidate() noexcept
        {
            valid = false;
        }

        bool isValid() const noexcept
        {
            return valid;
        }

        int64 nsecsElapsed() const noexcept
        {
            if (!valid)
                return 0;
            return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - startTime).count();
        }

        int64 usecsElapsed() const noexcept
        {
            if (!valid)
                return 0;
            return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - startTime).count();
        }

        int64 elapsed() const noexcept
        {
            if (!valid)
                return 0;
            return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - startTime).count();
        }

        double secsElapsed() const noexcept
        {
            if (!valid)
                return 0.0;
            return std::chrono::duration<double>(Clock::now() - startTime).count();
        }

        bool hasExpired(int64 timeoutMs) const noexcept
        {
            if (!valid)
                return true;
            return elapsed() >= timeoutMs;
        }

    private:
        Clock::time_point startTime{};
        bool valid = false;
    };

    /// @brief Single-shot or repeating periodic timer executing a callback on a background thread.
    ///
    /// @code
    /// Timer::singleShot(250, []() { println("Fired!"); });
    /// @endcode
    class Timer
    {
    public:
        Timer() = default;
        Timer(const Timer&) = delete;
        Timer& operator=(const Timer&) = delete;

        ~Timer()
        {
            stop();
        }

        void setInterval(int msec) noexcept
        {
            MutexLocker lock(mtx);
            intervalMs = msec > 0 ? msec : 1;
            cv.wakeAll();
        }

        int interval() const noexcept
        {
            MutexLocker lock(mtx);
            return intervalMs;
        }

        void setSingleShot(bool single) noexcept
        {
            MutexLocker lock(mtx);
            singleShotMode = single;
        }

        bool isSingleShot() const noexcept
        {
            MutexLocker lock(mtx);
            return singleShotMode;
        }

        bool isActive() const noexcept
        {
            return active.load();
        }

        void onTimeout(std::function<void()> cb)
        {
            MutexLocker lock(mtx);
            callback = std::move(cb);
        }

        void start(int msec, std::function<void()> cb = nullptr)
        {
            stop();
            {
                MutexLocker lock(mtx);
                if (msec > 0)
                    intervalMs = msec;
                if (cb)
                    callback = std::move(cb);
                stopRequested = false;
                active.store(true);
            }
            worker = Thread::create([this](Thread&) { runLoop(); });
            worker->start();
        }

        void start()
        {
            start(-1, nullptr);
        }

        void stop()
        {
            {
                MutexLocker lock(mtx);
                stopRequested = true;
                active.store(false);
            }
            cv.wakeAll();
            if (worker)
            {
                worker->stop();
                worker.reset();
            }
        }

        static void singleShot(int msec, std::function<void()> cb)
        {
            if (!cb)
                return;
            ThreadPool::globalInstance()->start(
                [msec, fn = std::move(cb)]()
                {
                    Thread::msleep(msec);
                    fn();
                }
            );
        }

    private:
        void runLoop()
        {
            ElapsedTimer clock;
            clock.start();
            int64 nextTargetMs = 0;

            while (true)
            {
                std::function<void()> fn;
                bool single = false;

                {
                    MutexLocker lock(mtx);
                    if (stopRequested)
                        break;

                    const int delay = intervalMs > 0 ? intervalMs : 1;
                    nextTargetMs += delay;
                    const int64 waitMs = nextTargetMs - clock.elapsed();

                    if (waitMs > 0)
                        cv.wait(mtx, static_cast<unsigned long>(waitMs), [this]() { return stopRequested; });

                    if (stopRequested)
                        break;

                    fn = callback;
                    single = singleShotMode;
                }

                if (fn)
                    fn();

                if (single)
                {
                    MutexLocker lock(mtx);
                    stopRequested = true;
                    active.store(false);
                    break;
                }
            }
        }

        mutable Mutex mtx;
        WaitCondition cv;
        Thread::Ptr worker;
        std::function<void()> callback;
        int intervalMs = 100;
        bool singleShotMode = false;
        bool stopRequested = true;
        AtomicBool active{false};
    };

    struct Timeout
    {
        int milliseconds = 30000;

        constexpr explicit Timeout(int ms) noexcept : milliseconds(ms) {}

        template <typename Rep, typename Period>
        constexpr explicit Timeout(std::chrono::duration<Rep, Period> d) noexcept
            : milliseconds(static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(d).count()))
        {
        }
    };

    class RateLimiter
    {
    public:
        RateLimiter(double ratePerSecond, double burstCapacity) noexcept
            : m_ratePerSecond(ratePerSecond > 0.0 ? ratePerSecond : 0.0),
              m_burstCapacity(burstCapacity > 0.0 ? burstCapacity : 0.0),
              m_tokens(burstCapacity > 0.0 ? burstCapacity : 0.0)
        {
            m_clock.start();
        }

        double ratePerSecond() const noexcept { return m_ratePerSecond; }
        double burstCapacity() const noexcept { return m_burstCapacity; }

        bool tryAcquire(double tokens = 1.0) noexcept
        {
            if (tokens <= 0.0)
                return true;

            MutexLocker lock(m_mtx);
            refillLocked();
            if (m_tokens + 1e-12 >= tokens)
            {
                m_tokens = m_tokens > tokens ? (m_tokens - tokens) : 0.0;
                return true;
            }
            return false;
        }

        int64 waitTimeMs(double tokens = 1.0) noexcept
        {
            if (tokens <= 0.0)
                return 0;

            MutexLocker lock(m_mtx);
            refillLocked();
            return computeWaitMsLocked(tokens);
        }

        int64 acquire(double tokens = 1.0) noexcept
        {
            if (tokens <= 0.0)
                return 0;

            ElapsedTimer totalWait;
            totalWait.start();

            while (true)
            {
                int64 sleepMs = 0;
                {
                    MutexLocker lock(m_mtx);
                    refillLocked();
                    if (m_tokens + 1e-12 >= tokens)
                    {
                        m_tokens = m_tokens > tokens ? (m_tokens - tokens) : 0.0;
                        return totalWait.elapsed();
                    }
                    if (m_ratePerSecond <= 0.0 || tokens > m_burstCapacity + 1e-12)
                        return -1;

                    sleepMs = computeWaitMsLocked(tokens);
                    if (sleepMs <= 0)
                        sleepMs = 1;
                }
                Thread::msleep(static_cast<unsigned long>(sleepMs));
            }
        }

        double availableTokens() noexcept
        {
            MutexLocker lock(m_mtx);
            refillLocked();
            return m_tokens;
        }

        void reset() noexcept
        {
            MutexLocker lock(m_mtx);
            m_tokens = m_burstCapacity;
            m_clock.restart();
        }

    private:
        void refillLocked() noexcept
        {
            const double elapsedSecs = m_clock.secsElapsed();
            if (elapsedSecs <= 0.0)
                return;

            m_clock.restart();
            if (m_ratePerSecond > 0.0 && m_tokens < m_burstCapacity)
            {
                m_tokens += elapsedSecs * m_ratePerSecond;
                if (m_tokens > m_burstCapacity)
                    m_tokens = m_burstCapacity;
            }
        }

        int64 computeWaitMsLocked(double tokens) const noexcept
        {
            if (m_tokens + 1e-12 >= tokens)
                return 0;
            if (m_ratePerSecond <= 0.0 || tokens > m_burstCapacity + 1e-12)
                return -1;

            const double deficit = tokens - m_tokens;
            const double waitMs = std::ceil((deficit / m_ratePerSecond) * 1000.0);
            return waitMs > 0.0 ? static_cast<int64>(waitMs) : 0;
        }

        mutable Mutex m_mtx;
        ElapsedTimer m_clock;
        double m_ratePerSecond = 0.0;
        double m_burstCapacity = 0.0;
        double m_tokens = 0.0;
    };

    struct BackoffPolicy
    {
        enum class JitterMode
        {
            None = 0,
            Full = 1,
            Partial = 2
        };

        int maxRetries = 3;
        int64 baseDelayMs = 100;
        int64 maxDelayMs = 10000;
        double multiplier = 2.0;
        bool jitter = true;
        JitterMode jitterMode = JitterMode::Full;

        BackoffPolicy() noexcept = default;

        explicit BackoffPolicy(
            int retries,
            int64 baseMs = 100,
            int64 maxMs = 10000,
            double mult = 2.0,
            JitterMode mode = JitterMode::Full
        ) noexcept
            : maxRetries(retries < 0 ? 0 : retries),
              baseDelayMs(baseMs < 0 ? 0 : baseMs),
              maxDelayMs(maxMs < 0 ? 0 : maxMs),
              multiplier(mult < 1.0 ? 1.0 : mult),
              jitter(mode != JitterMode::None),
              jitterMode(mode)
        {
        }

        explicit BackoffPolicy(
            int retries,
            int64 baseMs,
            int64 maxMs,
            double mult,
            bool withJitter
        ) noexcept
            : maxRetries(retries < 0 ? 0 : retries),
              baseDelayMs(baseMs < 0 ? 0 : baseMs),
              maxDelayMs(maxMs < 0 ? 0 : maxMs),
              multiplier(mult < 1.0 ? 1.0 : mult),
              jitter(withJitter),
              jitterMode(withJitter ? JitterMode::Full : JitterMode::None)
        {
        }

        int64 nextDelayMs(int attempt) const noexcept
        {
            const int64 effectiveBase = baseDelayMs < 0 ? 0 : baseDelayMs;
            const int64 effectiveMax = maxDelayMs < 0 ? 0 : maxDelayMs;
            if (effectiveBase == 0 || effectiveMax == 0)
                return 0;

            const int clampedAttempt = attempt < 0 ? 0 : attempt;
            const double effMult = multiplier < 1.0 ? 1.0 : multiplier;

            double rawDelay = static_cast<double>(effectiveBase);
            for (int i = 0; i < clampedAttempt; ++i)
            {
                rawDelay *= effMult;
                if (rawDelay >= static_cast<double>(effectiveMax))
                {
                    rawDelay = static_cast<double>(effectiveMax);
                    break;
                }
            }

            const int64 capMs = rawDelay >= static_cast<double>(effectiveMax)
                                    ? effectiveMax
                                    : static_cast<int64>(rawDelay);
            if (capMs <= 0)
                return 0;

            if (!jitter || jitterMode == JitterMode::None)
                return capMs;

            if (jitterMode == JitterMode::Partial)
            {
                const int64 half = capMs / 2;
                const int64 span = capMs - half;
                const int64 rnd = span > 0 ? static_cast<int64>(nextJitterBounded(static_cast<uint64>(span + 1))) : 0;
                return half + rnd;
            }

            return static_cast<int64>(nextJitterBounded(static_cast<uint64>(capMs + 1)));
        }

        template <typename Fn, typename Predicate>
        auto execute(Fn&& fn, Predicate&& shouldRetry) const -> decltype(fn())
        {
            using ResultType = decltype(fn());
            const int retries = maxRetries < 0 ? 0 : maxRetries;

            if constexpr (std::is_void_v<ResultType>)
            {
                for (int attempt = 0;; ++attempt)
                {
                    fn();
                    if (attempt >= retries || !shouldRetry())
                        return;
                    const int64 delay = nextDelayMs(attempt);
                    if (delay > 0)
                        Thread::msleep(static_cast<unsigned long>(delay));
                }
            }
            else
            {
                for (int attempt = 0;; ++attempt)
                {
                    ResultType result = fn();
                    if (attempt >= retries || !shouldRetry(result))
                        return result;
                    const int64 delay = nextDelayMs(attempt);
                    if (delay > 0)
                        Thread::msleep(static_cast<unsigned long>(delay));
                }
            }
        }

        template <typename Fn>
        auto execute(Fn&& fn) const -> decltype(fn())
        {
            using ResultType = decltype(fn());
            if constexpr (std::is_void_v<ResultType>)
            {
                fn();
            }
            else if constexpr (std::is_same_v<std::remove_cvref_t<ResultType>, bool>)
            {
                return execute(std::forward<Fn>(fn), [](bool ok) noexcept { return !ok; });
            }
            else
            {
                return execute(std::forward<Fn>(fn), [](const auto& res) noexcept { return !static_cast<bool>(res); });
            }
        }

    private:
        static uint64 nextJitterBounded(uint64 upperExclusive) noexcept
        {
            if (upperExclusive <= 1ULL)
                return 0ULL;

            static AtomicInt s_seq{1};
            const uint64 ticks = static_cast<uint64>(ElapsedTimer::Clock::now().time_since_epoch().count());
            const uint64 seq = static_cast<uint64>(static_cast<uint32>(s_seq.fetch_add(1)));
            uint64 z = ticks ^ (seq * 0x9E3779B97F4A7C15ULL);
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            z ^= (z >> 31);
            return z % upperExclusive;
        }
    };
} // namespace Kite
