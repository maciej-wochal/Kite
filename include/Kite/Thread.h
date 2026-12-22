// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Containers.h"
#include "String.h"

#include <atomic>
#include <chrono>
#include <concepts>
#include <condition_variable>
#include <cstddef>
#ifdef _WIN32
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    include <process.h>
#    include <windows.h>
#else
#    include <ctime>
#    if defined(__linux__) && defined(__GLIBC__)
#        include <malloc.h>
#    elif defined(__APPLE__)
#        include <malloc/malloc.h>
#    endif
#endif
#if !defined(_WIN32)
#    include <errno.h>
#    include <pthread.h>
#endif
#include <exception>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <ranges>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace Kite
{
    struct Timeout;
    template <typename T>
    using Atomic = std::atomic<T>;
    using AtomicInt = std::atomic<int>;
    using AtomicInt64 = std::atomic<int64>;
    using AtomicBool = std::atomic<bool>;
    using AtomicUInt64 = std::atomic<uint64>;
    using AtomicSize = std::atomic<sizetype>;

    namespace Detail
    {
        inline AtomicBool& appRunningFlag() noexcept
        {
            static AtomicBool flag{true};
            return flag;
        }
    } // namespace Detail

    /// @brief Thread-safe cooperative cancellation token shared across I/O, HTTP, SQL, and Process calls.
    ///
    /// Automatically reports canceled when Application::running() becomes false (e.g., on SIGINT, SIGTERM, or Application::quit()).
    ///
    /// @code
    /// CancelToken token;
    /// auto worker = Thread::create([token]() { while (!token.isCanceled()) Thread::msleep(20); });
    /// worker->start();
    /// token.cancel();
    /// @endcode
    struct CancelToken
    {
        std::shared_ptr<AtomicBool> flag;
        std::shared_ptr<std::atomic<int64>> deadlineNs;

        CancelToken() : flag(std::make_shared<AtomicBool>(false)) {}
        explicit CancelToken(std::shared_ptr<AtomicBool> existing) noexcept : flag(std::move(existing)) {}

        template <typename Rep, typename Period>
        explicit CancelToken(std::chrono::duration<Rep, Period> timeout)
            : flag(std::make_shared<AtomicBool>(false))
        {
            cancelAfter(timeout);
        }

        template <typename TimeoutLike>
            requires requires(const TimeoutLike& t) { t.milliseconds; }
        explicit CancelToken(const TimeoutLike& timeout)
            : CancelToken(std::chrono::milliseconds(timeout.milliseconds))
        {
        }

        static CancelToken none() noexcept
        {
            return CancelToken(nullptr);
        }

        template <typename Rep, typename Period>
        static CancelToken withTimeout(std::chrono::duration<Rep, Period> timeout)
        {
            return CancelToken(timeout);
        }

        template <typename Rep, typename Period>
        void cancelAfter(std::chrono::duration<Rep, Period> timeout)
        {
            if (!flag)
                flag = std::make_shared<AtomicBool>(false);
            const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(timeout).count();
            if (ns < 0)
            {
                if (deadlineNs)
                    deadlineNs->store(0, std::memory_order_release);
                return;
            }
            if (ns == 0)
            {
                cancel();
                return;
            }
            const int64 target = nowSteadyNs() + static_cast<int64>(ns);
            if (!deadlineNs)
                deadlineNs = std::make_shared<std::atomic<int64>>(target);
            else
                deadlineNs->store(target, std::memory_order_release);
        }

        template <typename TimeoutLike>
            requires requires(const TimeoutLike& t) { t.milliseconds; }
        void cancelAfter(const TimeoutLike& timeout)
        {
            cancelAfter(std::chrono::milliseconds(timeout.milliseconds));
        }

        void cancel() const noexcept
        {
            if (flag)
                flag->store(true, std::memory_order_release);
        }

        bool isExpired() const noexcept
        {
            if (!deadlineNs)
                return false;
            const int64 target = deadlineNs->load(std::memory_order_acquire);
            return target > 0 && nowSteadyNs() >= target;
        }

        std::chrono::milliseconds remainingTime() const noexcept
        {
            if (isCanceled())
                return std::chrono::milliseconds(0);
            if (!deadlineNs)
                return (std::chrono::milliseconds::max)();
            const int64 target = deadlineNs->load(std::memory_order_acquire);
            if (target <= 0)
                return (std::chrono::milliseconds::max)();
            const int64 diffNs = target - nowSteadyNs();
            return diffNs > 0
                       ? std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::nanoseconds(diffNs))
                       : std::chrono::milliseconds(0);
        }

        int64 remainingMs() const noexcept
        {
            if (isCanceled())
                return 0;
            if (!deadlineNs)
                return -1;
            const int64 target = deadlineNs->load(std::memory_order_acquire);
            if (target <= 0)
                return -1;
            const int64 diffNs = target - nowSteadyNs();
            return diffNs > 0 ? (diffNs / 1000000LL) : 0;
        }

        bool isCanceled() const noexcept
        {
            if (!Detail::appRunningFlag().load(std::memory_order_acquire))
                return true;
            if (flag && flag->load(std::memory_order_acquire))
                return true;
            if (isExpired())
            {
                if (flag)
                    flag->store(true, std::memory_order_release);
                return true;
            }
            return false;
        }

        bool isValid() const noexcept
        {
            return static_cast<bool>(flag);
        }

    private:
        static int64 nowSteadyNs() noexcept
        {
#if defined(_WIN32)
            static const double ticksToNs = []() noexcept {
                LARGE_INTEGER freq{};
                ::QueryPerformanceFrequency(&freq);
                return freq.QuadPart > 0 ? (1000000000.0 / static_cast<double>(freq.QuadPart)) : 1.0;
            }();
            LARGE_INTEGER now{};
            ::QueryPerformanceCounter(&now);
            return static_cast<int64>(static_cast<double>(now.QuadPart) * ticksToNs);
#else
            timespec ts{};
            ::clock_gettime(CLOCK_MONOTONIC, &ts);
            return static_cast<int64>(ts.tv_sec) * 1000000000LL + static_cast<int64>(ts.tv_nsec);
#endif
        }
    };

    namespace detail
    {
#if defined(__SANITIZE_THREAD__) && defined(__GNUC__) && !defined(__clang__) && defined(__unix__)
        class ThreadCondVar
        {
        public:
            ThreadCondVar() noexcept
            {
                pthread_condattr_t attr;
                pthread_condattr_init(&attr);
                pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
                pthread_cond_init(&cond, &attr);
                pthread_condattr_destroy(&attr);
            }

            ThreadCondVar(const ThreadCondVar&) = delete;
            ThreadCondVar& operator=(const ThreadCondVar&) = delete;

            ~ThreadCondVar() noexcept
            {
                pthread_cond_destroy(&cond);
            }

            void notify_one() noexcept
            {
                pthread_cond_signal(&cond);
            }

            void notify_all() noexcept
            {
                pthread_cond_broadcast(&cond);
            }

            void wait(std::unique_lock<std::mutex>& lock) noexcept
            {
                pthread_cond_wait(&cond, lock.mutex()->native_handle());
            }

            template <typename Predicate>
            void wait(std::unique_lock<std::mutex>& lock, Predicate pred)
            {
                while (!pred())
                    wait(lock);
            }

            template <typename Rep, typename Period>
            std::cv_status wait_for(
                std::unique_lock<std::mutex>& lock,
                const std::chrono::duration<Rep, Period>& relTime
            ) noexcept
            {
                if (relTime <= std::chrono::duration<Rep, Period>::zero())
                    return std::cv_status::timeout;
                const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(relTime).count();
                timespec ts{};
                clock_gettime(CLOCK_MONOTONIC, &ts);
                ts.tv_sec += static_cast<time_t>(ns / 1000000000LL);
                ts.tv_nsec += static_cast<long>(ns % 1000000000LL);
                if (ts.tv_nsec >= 1000000000L)
                {
                    ts.tv_sec += 1;
                    ts.tv_nsec -= 1000000000L;
                }
                const int rc = pthread_cond_timedwait(&cond, lock.mutex()->native_handle(), &ts);
                return rc == ETIMEDOUT ? std::cv_status::timeout : std::cv_status::no_timeout;
            }

            template <typename Rep, typename Period, typename Predicate>
            bool wait_for(
                std::unique_lock<std::mutex>& lock,
                const std::chrono::duration<Rep, Period>& relTime,
                Predicate pred
            )
            {
                const auto totalNs = std::chrono::duration_cast<std::chrono::nanoseconds>(relTime).count();
                timespec startTs{};
                clock_gettime(CLOCK_MONOTONIC, &startTs);
                const long long startNs =
                    static_cast<long long>(startTs.tv_sec) * 1000000000LL + static_cast<long long>(startTs.tv_nsec);
                const long long deadlineNs = startNs + (totalNs > 0 ? totalNs : 0);
                while (!pred())
                {
                    timespec nowTs{};
                    clock_gettime(CLOCK_MONOTONIC, &nowTs);
                    const long long nowNs =
                        static_cast<long long>(nowTs.tv_sec) * 1000000000LL + static_cast<long long>(nowTs.tv_nsec);
                    if (nowNs >= deadlineNs)
                        return pred();
                    if (wait_for(lock, std::chrono::nanoseconds(deadlineNs - nowNs)) == std::cv_status::timeout)
                        return pred();
                }
                return true;
            }

        private:
            pthread_cond_t cond{};
        };
#else
        using ThreadCondVar = std::condition_variable;
#endif
    } // namespace detail

    class Mutex
    {
    public:
        Mutex() = default;
        Mutex(const Mutex&) = delete;
        Mutex& operator=(const Mutex&) = delete;

        void lock()
        {
            mtx.lock();
        }

        bool tryLock() noexcept
        {
            return mtx.try_lock();
        }

        void unlock() noexcept
        {
            mtx.unlock();
        }

        // Compatibility with standard C++ lock primitives (e.g., std::unique_lock)
        void try_lock() = delete;

        std::mutex& nativeMutex() noexcept
        {
            return mtx;
        }

    private:
        std::mutex mtx;
    };

    class RecursiveMutex
    {
    public:
        RecursiveMutex() = default;
        RecursiveMutex(const RecursiveMutex&) = delete;
        RecursiveMutex& operator=(const RecursiveMutex&) = delete;

        void lock()
        {
            mtx.lock();
        }

        bool tryLock() noexcept
        {
            return mtx.try_lock();
        }

        void unlock() noexcept
        {
            mtx.unlock();
        }

        std::recursive_mutex& nativeMutex() noexcept
        {
            return mtx;
        }

    private:
        std::recursive_mutex mtx;
    };

    template <typename MutexType = Mutex> class MutexLocker
    {
    public:
        explicit MutexLocker(MutexType* mutex) : target(mutex)
        {
            if (target)
            {
                target->lock();
                locked = true;
            }
        }

        explicit MutexLocker(MutexType& mutex) : MutexLocker(&mutex) {}

        MutexLocker(const MutexLocker&) = delete;
        MutexLocker& operator=(const MutexLocker&) = delete;

        ~MutexLocker()
        {
            unlock();
        }

        void unlock() noexcept
        {
            if (target && locked)
            {
                target->unlock();
                locked = false;
            }
        }

        void relock()
        {
            if (target && !locked)
            {
                target->lock();
                locked = true;
            }
        }

        bool isLocked() const noexcept
        {
            return locked;
        }

        MutexType* mutex() const noexcept
        {
            return target;
        }

    private:
        MutexType* target = nullptr;
        bool locked = false;
    };

    class WaitCondition
    {
    public:
        WaitCondition() = default;
        WaitCondition(const WaitCondition&) = delete;
        WaitCondition& operator=(const WaitCondition&) = delete;

        void wakeOne() noexcept
        {
            cv.notify_one();
        }

        void wakeAll() noexcept
        {
            cv.notify_all();
        }

        void wait(Mutex& mutex)
        {
            std::unique_lock<std::mutex> lock(mutex.nativeMutex(), std::adopt_lock);
            try
            {
                cv.wait(lock);
                lock.release();
            }
            catch (...)
            {
                lock.release();
                throw;
            }
        }

        template <typename Predicate> void wait(Mutex& mutex, Predicate pred)
        {
            std::unique_lock<std::mutex> lock(mutex.nativeMutex(), std::adopt_lock);
            try
            {
                cv.wait(lock, pred);
                lock.release();
            }
            catch (...)
            {
                lock.release();
                throw;
            }
        }

        bool wait(Mutex& mutex, unsigned long timeMs)
        {
            std::unique_lock<std::mutex> lock(mutex.nativeMutex(), std::adopt_lock);
            try
            {
                const auto status = cv.wait_for(lock, std::chrono::milliseconds(timeMs));
                lock.release();
                return status == std::cv_status::no_timeout;
            }
            catch (...)
            {
                lock.release();
                throw;
            }
        }

        template <typename Predicate> bool wait(Mutex& mutex, unsigned long timeMs, Predicate pred)
        {
            std::unique_lock<std::mutex> lock(mutex.nativeMutex(), std::adopt_lock);
            try
            {
                const bool ok = cv.wait_for(lock, std::chrono::milliseconds(timeMs), pred);
                lock.release();
                return ok;
            }
            catch (...)
            {
                lock.release();
                throw;
            }
        }

    private:
        detail::ThreadCondVar cv;
    };

    class Thread
    {
    public:
        using Ptr = std::unique_ptr<Thread>;

        /// @brief Read-only running proxy supporting both `while (running)` and `while (running())`.
        struct RunningProxy
        {
            const Thread* owner = nullptr;

            explicit operator bool() const noexcept
            {
                return owner != nullptr && owner->isRunning();
            }

            bool operator()() const noexcept
            {
                return owner != nullptr && owner->isRunning();
            }
        };

        /// @brief Cooperative running status combining thread state, interruption requests, and Application::running().
        RunningProxy running{this};

        explicit Thread(int id = 0)
            : threadId(id == 0 ? nextAutoId() : id)
        {
            registerActiveThread(this);
        }

        Thread(const Thread&) = delete;
        Thread& operator=(const Thread&) = delete;

        int id() const noexcept
        {
            return threadId.load();
        }

        void setId(int id) noexcept
        {
            threadId.store(id);
        }

        String name() const
        {
            MutexLocker lock(metaMutex);
            return threadName;
        }

        void setName(StringView name)
        {
            MutexLocker lock(metaMutex);
            threadName = String(name);
        }

        int interval() const noexcept
        {
            return intervalMs.load();
        }

        void setInterval(int ms) noexcept
        {
            intervalMs.store(ms < 0 ? 0 : ms);
        }

        template <typename Rep, typename Period>
        void setInterval(std::chrono::duration<Rep, Period> duration) noexcept
        {
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();
            setInterval(ms <= 0 ? 0 : static_cast<int>(ms));
        }

        static Thread* self() noexcept
        {
            return currentThreadSlot();
        }

        static Ptr create(std::function<void(Thread&)> fn)
        {
            auto t = std::make_unique<Thread>();
            if (fn)
            {
                Thread* raw = t.get();
                t->task = [raw, f = std::move(fn)]()
                {
                    f(*raw);
                };
            }
            return t;
        }

        static Ptr create(std::function<void()> fn)
        {
            auto t = std::make_unique<Thread>();
            if (fn)
                t->task = std::move(fn);
            return t;
        }

        template <typename Fn>
        [[nodiscard]] static Ptr loop(Fn&& fn, int id, int intervalMs)
        {
            auto t = std::make_unique<Thread>(id);
            t->setInterval(intervalMs);
            Thread* raw = t.get();
            t->task = [raw, f = std::forward<Fn>(fn)]() mutable
            {
                while (raw->running())
                {
                    bool keepGoing = true;
                    if constexpr (std::is_invocable_v<Fn&, Thread&>)
                    {
                        if constexpr (std::is_convertible_v<std::invoke_result_t<Fn&, Thread&>, bool>)
                            keepGoing = static_cast<bool>(f(*raw));
                        else
                            f(*raw);
                    }
                    else if constexpr (std::is_invocable_v<Fn&, int>)
                    {
                        if constexpr (std::is_convertible_v<std::invoke_result_t<Fn&, int>, bool>)
                            keepGoing = static_cast<bool>(f(raw->id()));
                        else
                            f(raw->id());
                    }
                    else
                    {
                        if constexpr (std::is_convertible_v<std::invoke_result_t<Fn&>, bool>)
                            keepGoing = static_cast<bool>(f());
                        else
                            f();
                    }

                    if (!keepGoing)
                    {
                        raw->autoCleanup.store(true);
                        raw->requestInterruption();
                        break;
                    }
                    if (!raw->waitInterval())
                        break;
                }
            };
            t->start();
            return t;
        }

        template <typename Fn>
        [[nodiscard]] static Ptr loop(Fn&& fn, int intervalMs)
        {
            return loop(std::forward<Fn>(fn), 0, intervalMs);
        }

        template <typename Fn, typename Rep, typename Period>
        [[nodiscard]] static Ptr loop(Fn&& fn, int id, std::chrono::duration<Rep, Period> interval)
        {
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(interval).count();
            return loop(std::forward<Fn>(fn), id, ms <= 0 ? 0 : static_cast<int>(ms));
        }

        template <typename Fn, typename Rep, typename Period>
        [[nodiscard]] static Ptr loop(Fn&& fn, std::chrono::duration<Rep, Period> interval)
        {
            return loop(std::forward<Fn>(fn), 0, interval);
        }

        virtual ~Thread()
        {
            stop();
            unregisterActiveThread(this);
        }

        void setStackSize(sizetype bytes) noexcept
        {
            stackSizeBytes.store(bytes);
        }

        sizetype stackSize() const noexcept
        {
            return stackSizeBytes.load();
        }

        void start()
        {
            if (runningFlag.load())
                return;

            if (worker.joinable())
                worker.join();

            autoCleanup.store(false);
            interruptionRequested.store(false);
            runningFlag.store(true);
            MutexLocker lock(stopMutex);

            auto entryLambda = [this]()
            {
                struct CurrentGuard
                {
                    Thread* prev;
                    explicit CurrentGuard(Thread* cur) noexcept : prev(currentThreadSlot())
                    {
                        currentThreadSlot() = cur;
                    }
                    ~CurrentGuard() noexcept
                    {
                        currentThreadSlot() = prev;
                    }
                } guard(this);

                try
                {
                    run();
                }
                catch (...)
                {
                    runningFlag.store(false);
                    throw;
                }
                runningFlag.store(false);
            };

            const sizetype reqStack = stackSizeBytes.load();
            if (reqStack > 0)
            {
                struct CustomStackCtx
                {
                    decltype(entryLambda) fn;
                };
                auto* ctx = new CustomStackCtx{std::move(entryLambda)};
#ifdef _WIN32
                const unsigned stackArg = reqStack > static_cast<sizetype>(0x7FFFFFFFu)
                                              ? 0x7FFFFFFFu
                                              : static_cast<unsigned>(reqStack);
                unsigned tid = 0;
                const uintptr_t h = ::_beginthreadex(
                    nullptr,
                    stackArg,
                    [](void* arg) -> unsigned
                    {
                        std::unique_ptr<CustomStackCtx> holder(static_cast<CustomStackCtx*>(arg));
                        holder->fn();
                        return 0u;
                    },
                    ctx,
                    STACK_SIZE_PARAM_IS_A_RESERVATION,
                    &tid
                );
                if (h != 0)
                {
                    winHandle = reinterpret_cast<HANDLE>(h);
                    winThreadId = static_cast<DWORD>(tid);
                    return;
                }
#else
                pthread_attr_t attr;
                ::pthread_attr_init(&attr);
                const sizetype minStack = static_cast<sizetype>(PTHREAD_STACK_MIN);
                const sizetype effectiveStack = reqStack < minStack ? minStack : reqStack;
                ::pthread_attr_setstacksize(&attr, effectiveStack);

                pthread_t pt{};
                const int rc = ::pthread_create(
                    &pt,
                    &attr,
                    [](void* arg) -> void*
                    {
                        std::unique_ptr<CustomStackCtx> holder(static_cast<CustomStackCtx*>(arg));
                        holder->fn();
                        return nullptr;
                    },
                    ctx
                );
                ::pthread_attr_destroy(&attr);
                if (rc == 0)
                {
                    posixHandle = pt;
                    hasPosixHandle = true;
                    return;
                }
#endif
                auto fallbackFn = std::move(ctx->fn);
                delete ctx;
                worker = std::thread(std::move(fallbackFn));
                return;
            }
            worker = std::thread(std::move(entryLambda));
        }

        void requestInterruption() noexcept
        {
            {
                MutexLocker lock(stopMutex);
                interruptionRequested.store(true);
            }
            stopCv.wakeAll();
        }

        bool isInterruptionRequested() const noexcept
        {
            return interruptionRequested.load() || !Detail::appRunningFlag().load(std::memory_order_acquire);
        }

        bool isRunning() const noexcept
        {
            return runningFlag.load() && !isInterruptionRequested();
        }

        static void notifyAllThreads() noexcept
        {
            MutexLocker regLock(registryMutex());
            for (Thread* t : activeThreads())
            {
                if (t != nullptr)
                {
                    MutexLocker lock(t->stopMutex);
                    t->stopCv.wakeAll();
                }
            }
        }

        bool isFinished() const noexcept
        {
            return !runningFlag.load();
        }

        void wait()
        {
#ifdef _WIN32
            HANDLE winToJoin = nullptr;
#else
            pthread_t ptToJoin{};
            bool joinPosix = false;
#endif
            std::thread toJoin;
            {
                MutexLocker lock(stopMutex);
#ifdef _WIN32
                if (winHandle != nullptr)
                {
                    winToJoin = winHandle;
                    winHandle = nullptr;
                    const DWORD curTid = ::GetCurrentThreadId();
                    if (currentThreadSlot() == this || curTid == winThreadId)
                    {
                        ::CloseHandle(winToJoin);
                        return;
                    }
                }
                else
#else
                if (hasPosixHandle)
                {
                    hasPosixHandle = false;
                    if (currentThreadSlot() == this || ::pthread_equal(::pthread_self(), posixHandle) != 0)
                    {
                        ::pthread_detach(posixHandle);
                        return;
                    }
                    ptToJoin = posixHandle;
                    joinPosix = true;
                }
                else
#endif
                {
                    if (!worker.joinable())
                        return;
                    if (currentThreadSlot() == this || std::this_thread::get_id() == worker.get_id())
                    {
                        worker.detach();
                        return;
                    }
                    toJoin = std::move(worker);
                }
            }
#ifdef _WIN32
            if (winToJoin != nullptr)
            {
                ::WaitForSingleObject(winToJoin, INFINITE);
                ::CloseHandle(winToJoin);
                return;
            }
#else
            if (joinPosix)
            {
                ::pthread_join(ptToJoin, nullptr);
                return;
            }
#endif
            if (toJoin.joinable())
                toJoin.join();
        }

        void stop()
        {
            requestInterruption();
            wait();
        }

        static void sleep(unsigned long secs)
        {
            msleep(secs * 1000UL);
        }

        static void sleep(int secs)
        {
            if (secs > 0)
                sleep(static_cast<unsigned long>(secs));
        }

        static void msleep(unsigned long msecs)
        {
            if (msecs == 0)
                return;
            if (Thread* selfThread = currentThreadSlot(); selfThread != nullptr)
            {
                MutexLocker lock(selfThread->stopMutex);
                unsigned long remaining = msecs;
                while (remaining > 0)
                {
                    if (selfThread->isInterruptionRequested())
                        return;
                    const unsigned long slice = remaining > 25UL ? 25UL : remaining;
                    selfThread->stopCv.wait(selfThread->stopMutex, slice, [selfThread]() {
                        return selfThread->isInterruptionRequested();
                    });
                    if (selfThread->isInterruptionRequested())
                        return;
                    remaining -= slice;
                }
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(msecs));
        }

        static void msleep(int msecs)
        {
            if (msecs > 0)
                msleep(static_cast<unsigned long>(msecs));
        }

        static void usleep(unsigned long usecs)
        {
            if (usecs == 0)
                return;
            if (Thread* selfThread = currentThreadSlot(); selfThread != nullptr)
            {
                const unsigned long ms = (usecs + 999UL) / 1000UL;
                msleep(ms);
                return;
            }
            std::this_thread::sleep_for(std::chrono::microseconds(usecs));
        }

        static void usleep(int usecs)
        {
            if (usecs > 0)
                usleep(static_cast<unsigned long>(usecs));
        }

        static unsigned int idealThreadCount() noexcept
        {
            const unsigned int count = std::thread::hardware_concurrency();
            return count == 0 ? 1u : count;
        }

        static std::uintptr_t currentThreadId() noexcept
        {
            return static_cast<std::uintptr_t>(std::hash<std::thread::id>{}(std::this_thread::get_id()));
        }

    protected:
        virtual bool step()
        {
            return false;
        }

        virtual void run()
        {
            if (task)
            {
                task();
                return;
            }
            while (running())
            {
                if (!step())
                {
                    autoCleanup.store(true);
                    requestInterruption();
                    break;
                }
                if (!waitInterval())
                    break;
            }
        }

        bool waitInterval()
        {
            const int ms = intervalMs.load();
            if (ms <= 0)
                return isRunning();
            MutexLocker lock(stopMutex);
            if (isInterruptionRequested())
                return false;
            stopCv.wait(stopMutex, static_cast<unsigned long>(ms), [this]() {
                return isInterruptionRequested();
            });
            return !isInterruptionRequested();
        }

    private:
        template <typename T> friend class ThreadGroup;
        friend class ThreadRunner;

        static Mutex& registryMutex() noexcept
        {
            static Mutex* mtx = new Mutex;
            return *mtx;
        }

        static List<Thread*>& activeThreads()
        {
            static List<Thread*>* list = new List<Thread*>;
            return *list;
        }

        static void registerActiveThread(Thread* t)
        {
            MutexLocker lock(registryMutex());
            activeThreads().append(t);
        }

        static void unregisterActiveThread(Thread* t) noexcept
        {
            MutexLocker lock(registryMutex());
            auto& list = activeThreads();
            for (sizetype i = 0; i < list.size(); ++i)
            {
                if (list[i] == t)
                {
                    list[i] = list.last();
                    list.removeLast();
                    break;
                }
            }
        }

        static int nextAutoId() noexcept
        {
            static AtomicInt counter{0};
            return counter.fetch_add(1, std::memory_order_relaxed) + 1;
        }

        static Thread*& currentThreadSlot() noexcept
        {
            static thread_local Thread* current = nullptr;
            return current;
        }

        std::function<void()> task;
        std::thread worker;
#ifdef _WIN32
        HANDLE winHandle = nullptr;
        DWORD winThreadId = 0;
#else
        pthread_t posixHandle{};
        bool hasPosixHandle = false;
#endif
        mutable Mutex metaMutex;
        String threadName;
        Mutex stopMutex;
        WaitCondition stopCv;
        AtomicSize stackSizeBytes{0};
        AtomicInt threadId{0};
        AtomicInt intervalMs{0};
        AtomicBool runningFlag{false};
        AtomicBool interruptionRequested{false};
        AtomicBool autoCleanup{false};
    };

    /// @brief Elastic worker thread pool supporting Async() tasks, Future::then(), and whenAll().
    template <typename T>
    class Future;

    class ThreadPool
    {
    public:
        explicit ThreadPool(std::size_t maxThreads = Thread::idealThreadCount())
        {
            maxThreadsLimit = maxThreads == 0 ? 1u : maxThreads;
        }

        ThreadPool(const ThreadPool&) = delete;
        ThreadPool& operator=(const ThreadPool&) = delete;

        ~ThreadPool()
        {
            shutdown();
        }

        static ThreadPool* globalInstance()
        {
            static ThreadPool instance;
            return &instance;
        }

        void setMinThreadCount(int minThreads)
        {
            const sizetype target = minThreads < 0 ? 0u : static_cast<sizetype>(minThreads);
            {
                MutexLocker lock(queueMutex);
                minThreadsLimit = target;
                if (maxThreadsLimit < minThreadsLimit)
                    maxThreadsLimit = minThreadsLimit;
                if (!stopping.load() && runningWorkers < minThreadsLimit)
                    spawnWorkersLocked(minThreadsLimit - runningWorkers);
            }
            queueCv.wakeAll();
        }

        int minThreadCount() const noexcept
        {
            MutexLocker lock(queueMutex);
            return static_cast<int>(minThreadsLimit);
        }

        void setMaxThreadCount(int maxThreads)
        {
            const sizetype target = maxThreads < 1 ? 1u : static_cast<sizetype>(maxThreads);
            {
                MutexLocker lock(queueMutex);
                maxThreadsLimit = target;
                if (minThreadsLimit > maxThreadsLimit)
                    minThreadsLimit = maxThreadsLimit;
                if (!stopping.load() && idleWorkers == 0 && !tasks.isEmpty() && runningWorkers < maxThreadsLimit)
                {
                    const sizetype freeSlots = maxThreadsLimit - runningWorkers;
                    const sizetype needed = tasks.size() < freeSlots ? tasks.size() : freeSlots;
                    spawnWorkersLocked(needed);
                }
            }
            queueCv.wakeAll();
        }

        int maxThreadCount() const noexcept
        {
            MutexLocker lock(queueMutex);
            return static_cast<int>(maxThreadsLimit);
        }

        void setExpiryTimeout(int msecs) noexcept
        {
            expiryTimeoutMs.store(msecs);
            queueCv.wakeAll();
        }

        int expiryTimeout() const noexcept
        {
            return expiryTimeoutMs.load();
        }

        int activeThreadCount() const noexcept
        {
            return static_cast<int>(activeTasks.load());
        }

        int runningThreadCount() const noexcept
        {
            MutexLocker lock(queueMutex);
            return static_cast<int>(runningWorkers);
        }

        template <typename... Ts>
            requires(sizeof...(Ts) >= 1 && (!std::is_void_v<Ts> && ...))
        Future<Tuple<Ts...>> whenAll(Future<Ts>... futures);

        void start(std::function<void()> task)
        {
            if (!task)
                return;

            List<Thread::Ptr> retiredToJoin;
            bool shouldNotify = false;
            {
                MutexLocker lock(queueMutex);
                if (stopping.load())
                    return;

                collectFinishedWorkersLocked(retiredToJoin);
                tasks.append(std::move(task));
                ++unfinishedTasks;

                const sizetype busyWorkers = static_cast<sizetype>(activeTasks.load());
                const sizetype availableWorkers = (runningWorkers > busyWorkers) ? (runningWorkers - busyWorkers) : 0;
                if (availableWorkers >= tasks.size())
                    shouldNotify = true;
                else if (runningWorkers < maxThreadsLimit)
                    spawnWorkersLocked(1);
                else if (idleWorkers > 0)
                    shouldNotify = true;
            }

            if (shouldNotify)
                queueCv.wakeOne();

            bool shouldTrimHeap = false;
            if (!retiredToJoin.isEmpty())
            {
                for (auto& w : retiredToJoin)
                {
                    if (w)
                        w->wait();
                }
                MutexLocker lock(queueMutex);
                shouldTrimHeap = (runningWorkers <= minThreadsLimit && tasks.isEmpty());
            }
            if (shouldTrimHeap)
                trimProcessHeap();
        }

        bool waitForDone(int msecs = -1)
        {
            MutexLocker lock(queueMutex);
            if (msecs < 0)
            {
                doneCv.wait(queueMutex, [this]() { return unfinishedTasks == 0; });
                return true;
            }
            return doneCv.wait(queueMutex, static_cast<unsigned long>(msecs), [this]() { return unfinishedTasks == 0; });
        }

    private:
        friend class HttpServer;

        void restart()
        {
            shutdown();
            MutexLocker lock(queueMutex);
            stopping.store(false);
            if (minThreadsLimit > 0)
                spawnWorkersLocked(minThreadsLimit);
        }

        void collectFinishedWorkersLocked(List<Thread::Ptr>& outFinished)
        {
            for (sizetype idx = 0; idx < workers.size();)
            {
                if (workers[idx] && workers[idx]->isFinished())
                {
                    outFinished.append(std::move(workers[idx]));
                    workers.removeAt(idx);
                }
                else
                {
                    ++idx;
                }
            }
        }

        void spawnWorkersLocked(sizetype count)
        {
#if defined(__linux__) && defined(__GLIBC__)
            static bool arenaConfigured = []() noexcept
            {
                ::mallopt(M_ARENA_MAX, 2);
                return true;
            }();
            (void)arenaConfigured;
#endif
            workers.reserve(workers.size() + count);
            for (sizetype i = 0; i < count; ++i)
            {
                ++runningWorkers;
                auto w = Thread::create(
                    [this](Thread&)
                    {
                        while (true)
                        {
                            std::function<void()> job;
                            {
                                MutexLocker lock(queueMutex);
                                ++idleWorkers;
                                const int timeoutMs = expiryTimeoutMs.load();
                                auto wakePred = [this]()
                                { return stopping.load() || !tasks.isEmpty() || runningWorkers > maxThreadsLimit; };

                                bool wokeByPred = false;
                                if (timeoutMs < 0)
                                {
                                    queueCv.wait(queueMutex, wakePred);
                                    wokeByPred = true;
                                }
                                else
                                {
                                    wokeByPred = queueCv.wait(
                                        queueMutex, static_cast<unsigned long>(timeoutMs), wakePred
                                    );
                                }
                                --idleWorkers;

                                if ((stopping.load() && tasks.isEmpty()) ||
                                    (runningWorkers > maxThreadsLimit && tasks.isEmpty()) ||
                                    (!wokeByPred && tasks.isEmpty() && runningWorkers > minThreadsLimit))
                                {
                                    --runningWorkers;
                                    const bool shouldTrim = !stopping.load();
                                    lock.unlock();
                                    if (shouldTrim)
                                        trimProcessHeap();
                                    return;
                                }
                                if (tasks.isEmpty())
                                    continue;

                                job = std::move(tasks.front());
                                tasks.removeAt(0);
                            }

                            ++activeTasks;
                            try
                            {
                                job();
                            }
                            catch (...)
                            {
                                --activeTasks;
                                finishOneTask();
                                throw;
                            }
                            --activeTasks;
                            finishOneTask();
                        }
                    }
                );
                w->setStackSize(512u * 1024u);
                w->start();
                workers.append(std::move(w));
            }
        }

        void finishOneTask()
        {
            MutexLocker lock(queueMutex);
            if (unfinishedTasks > 0)
                --unfinishedTasks;
            if (unfinishedTasks == 0)
                doneCv.wakeAll();
        }

        void shutdown()
        {
            List<Thread::Ptr> toJoin;
            {
                MutexLocker lock(queueMutex);
                stopping.store(true);
                toJoin = std::move(workers);
                workers.clear();
                tasks.clear();
                unfinishedTasks = 0;
                runningWorkers = 0;
                idleWorkers = 0;
            }
            queueCv.wakeAll();
            doneCv.wakeAll();
            for (auto& w : toJoin)
            {
                if (w)
                    w->wait();
            }
            if (!toJoin.isEmpty())
                trimProcessHeap();
        }

        static void trimProcessHeap() noexcept
        {
#if defined(__linux__) && defined(__GLIBC__)
            ::malloc_trim(0);
#elif defined(__APPLE__)
            ::malloc_zone_pressure_relief(nullptr, 0);
#elif defined(_WIN32)
            ::HeapCompact(::GetProcessHeap(), 0);
#endif
        }

        List<Thread::Ptr> workers;
        List<std::function<void()>> tasks;
        mutable Mutex queueMutex;
        WaitCondition queueCv;
        WaitCondition doneCv;
        AtomicBool stopping{false};
        AtomicInt expiryTimeoutMs{30000};
        AtomicSize activeTasks{0};
        sizetype unfinishedTasks = 0;
        sizetype minThreadsLimit = 0;
        sizetype maxThreadsLimit = 0;
        sizetype runningWorkers = 0;
        sizetype idleWorkers = 0;
    };

    template <typename T = Thread> class ThreadGroup
    {
    public:
        ThreadGroup() = default;
        ThreadGroup(const ThreadGroup&) = delete;
        ThreadGroup& operator=(const ThreadGroup&) = delete;

        ~ThreadGroup()
        {
            stopAll();
        }

        template <typename... Args, std::enable_if_t<std::is_constructible_v<T, Args...>, int> = 0>
        T* add(Args&&... args)
        {
            auto ptr = std::make_unique<T>(std::forward<Args>(args)...);
            T* raw = ptr.get();
            items.push_back(std::move(ptr));
            return raw;
        }

        template <typename DerivedThread, std::enable_if_t<std::is_base_of_v<T, DerivedThread>, int> = 0>
        DerivedThread* add(DerivedThread* rawPtr)
        {
            if (!rawPtr)
                return nullptr;
            items.emplace_back(rawPtr);
            return rawPtr;
        }

        template <typename DerivedThread, std::enable_if_t<std::is_base_of_v<T, DerivedThread>, int> = 0>
        DerivedThread* add(std::unique_ptr<DerivedThread> ptr)
        {
            if (!ptr)
                return nullptr;
            items.push_back(std::move(ptr));
            return static_cast<DerivedThread*>(items.back().get());
        }

        template <typename DerivedThread, typename... Args> DerivedThread* addTyped(Args&&... args)
        {
            items.push_back(std::make_unique<DerivedThread>(std::forward<Args>(args)...));
            return static_cast<DerivedThread*>(items.back().get());
        }

        T* add(std::function<void(Thread&)> fn)
        {
            items.push_back(Thread::create(std::move(fn)));
            return items.back().get();
        }

        T* add(StringView name, std::function<void(Thread&)> fn)
        {
            auto ptr = Thread::create(std::move(fn));
            ptr->setName(name);
            items.push_back(std::move(ptr));
            return items.back().get();
        }

        T* operator[](std::size_t index) const noexcept
        {
            return items[index].get();
        }

        std::size_t size() const noexcept
        {
            return items.size();
        }

        bool isEmpty() const noexcept
        {
            return items.empty();
        }

        auto begin() const noexcept
        {
            return items.begin();
        }

        auto end() const noexcept
        {
            return items.end();
        }

        template <typename Pred>
            requires std::predicate<Pred, const T&>
        List<T*> where(Pred pred) const
        {
            List<T*> out;
            for (const auto& ptr : items)
            {
                if (ptr && pred(*ptr))
                    out.append(ptr.get());
            }
            return out;
        }

        template <typename Pred>
            requires std::predicate<Pred, const T&>
        bool any(Pred pred) const
        {
            for (const auto& ptr : items)
            {
                if (ptr && pred(*ptr))
                    return true;
            }
            return false;
        }

        template <typename Pred>
            requires std::predicate<Pred, const T&>
        bool all(Pred pred) const
        {
            for (const auto& ptr : items)
            {
                if (ptr && !pred(*ptr))
                    return false;
            }
            return true;
        }

        template <typename Pred>
            requires std::predicate<Pred, const T&>
        sizetype count(Pred pred) const
        {
            sizetype total = 0;
            for (const auto& ptr : items)
            {
                if (ptr && pred(*ptr))
                    ++total;
            }
            return total;
        }

        template <typename Pred>
            requires std::predicate<Pred, const T&>
        sizetype startWhere(Pred pred)
        {
            sizetype started = 0;
            for (const auto& ptr : items)
            {
                if (ptr && pred(*ptr))
                {
                    ptr->start();
                    ++started;
                }
            }
            return started;
        }

        template <typename Pred>
            requires std::predicate<Pred, const T&>
        sizetype stopWhere(Pred pred)
        {
            sizetype stopped = 0;
            for (const auto& ptr : items)
            {
                if (ptr && pred(*ptr))
                {
                    ptr->requestInterruption();
                    ++stopped;
                }
            }
            return stopped;
        }

        template <typename Pred>
            requires std::predicate<Pred, const T&>
        T* first(Pred pred) const
        {
            for (const auto& ptr : items)
            {
                if (ptr && pred(*ptr))
                    return ptr.get();
            }
            return nullptr;
        }

        List<int> ids() const
        {
            List<int> matched;
            for (const auto& ptr : items)
            {
                if (ptr)
                    matched.append(ptr->id());
            }
            return matched;
        }

        template <typename Pred>
            requires std::predicate<Pred, const T&>
        List<int> ids(Pred pred) const
        {
            List<int> matched;
            for (const auto& ptr : items)
            {
                if (ptr && pred(*ptr))
                    matched.append(ptr->id());
            }
            return matched;
        }

        template <typename Fn>
        T* loop(Fn&& fn, int id, int intervalMs)
        {
            collectFinished();
            if (id != 0)
                removeById(id);
            auto ptr = Thread::loop(std::forward<Fn>(fn), id, intervalMs);
            T* raw = ptr.get();
            items.push_back(std::move(ptr));
            return raw;
        }

        template <typename Fn>
        T* loop(Fn&& fn, int intervalMs)
        {
            return loop(std::forward<Fn>(fn), 0, intervalMs);
        }

        T* byId(int id)
        {
            collectFinished();
            for (auto& t : items)
            {
                if (t && t->id() == id)
                    return t.get();
            }
            return nullptr;
        }

        T* byName(StringView name)
        {
            collectFinished();
            for (auto& t : items)
            {
                if (t && t->name() == name)
                    return t.get();
            }
            return nullptr;
        }

        bool start(int id)
        {
            if (T* t = byId(id))
            {
                t->start();
                return true;
            }
            return false;
        }

        bool start(StringView name)
        {
            if (T* t = byName(name))
            {
                t->start();
                return true;
            }
            return false;
        }

        bool stop(int id)
        {
            if (T* t = byId(id))
            {
                t->stop();
                return true;
            }
            return false;
        }

        bool stop(StringView name)
        {
            if (T* t = byName(name))
            {
                t->stop();
                return true;
            }
            return false;
        }

        void start()
        {
            collectFinished();
            for (auto& t : items)
                t->start();
        }

        void wait()
        {
            for (auto& t : items)
                t->wait();
        }

        void stop()
        {
            for (auto& t : items)
                t->requestInterruption();
            for (auto& t : items)
                t->wait();
        }

        void startAll() { start(); }
        void waitAll() { wait(); }
        void stopAll() { stop(); }

        sizetype collectFinished()
        {
            sizetype removed = 0;
            auto it = items.begin();
            while (it != items.end())
            {
                if (*it && (*it)->autoCleanup.load() && (*it)->isFinished())
                {
                    (*it)->wait();
                    it = items.erase(it);
                    ++removed;
                }
                else
                {
                    ++it;
                }
            }
            return removed;
        }

        void clear()
        {
            stop();
            items.clear();
        }

    private:
        void removeById(int id)
        {
            auto it = items.begin();
            while (it != items.end())
            {
                if (*it && (*it)->id() == id)
                {
                    (*it)->stop();
                    it = items.erase(it);
                }
                else
                {
                    ++it;
                }
            }
        }

        std::vector<std::unique_ptr<T>> items;
    };

    /// @brief Bounded thread-safe producer-consumer queue with range-for consumption.
    ///
    /// @code
    /// Channel<int> ch(4);
    /// ch.send(10);
    /// ch.close();
    /// for (int v : ch)
    ///     println("{}", v);
    /// @endcode
    template <typename T>
    class Channel
    {
    private:
        struct SharedState
        {
            explicit SharedState(sizetype cap) : capacity(cap) {}

            Mutex mutex;
            WaitCondition notEmpty;
            WaitCondition notFull;
            List<T> queue;
            sizetype headIndex = 0;
            sizetype capacity = 0;
            bool closed = false;

            sizetype countLocked() const noexcept
            {
                return queue.size() - headIndex;
            }

            void compactIfNeededLocked()
            {
                if (headIndex > 0 && (headIndex >= 64 || headIndex * 2 >= queue.size()))
                {
                    if (headIndex >= queue.size())
                        queue.clear();
                    else
                        queue = queue.sliced(headIndex);
                    headIndex = 0;
                }
            }
        };

    public:
        explicit Channel(sizetype capacity = 0)
            : m_state(std::make_shared<SharedState>(capacity))
        {
        }

        sizetype capacity() const noexcept { return m_state ? m_state->capacity : 0; }

        bool isClosed() const
        {
            if (!m_state)
                return true;
            MutexLocker lock(m_state->mutex);
            return m_state->closed;
        }

        sizetype size() const
        {
            if (!m_state)
                return 0;
            MutexLocker lock(m_state->mutex);
            return m_state->countLocked();
        }

        bool isEmpty() const { return size() == 0; }

        void close()
        {
            if (!m_state)
                return;
            MutexLocker lock(m_state->mutex);
            m_state->closed = true;
            m_state->notEmpty.wakeAll();
            m_state->notFull.wakeAll();
        }

        bool send(T value)
        {
            if (!m_state)
                return false;
            MutexLocker lock(m_state->mutex);
            if (m_state->capacity > 0)
            {
                m_state->notFull.wait(m_state->mutex, [this]() {
                    return m_state->closed || m_state->countLocked() < m_state->capacity;
                });
            }
            if (m_state->closed)
                return false;
            m_state->queue.append(std::move(value));
            m_state->notEmpty.wakeOne();
            return true;
        }

        bool trySend(T value)
        {
            if (!m_state)
                return false;
            MutexLocker lock(m_state->mutex);
            if (m_state->closed)
                return false;
            if (m_state->capacity > 0 && m_state->countLocked() >= m_state->capacity)
                return false;
            m_state->queue.append(std::move(value));
            m_state->notEmpty.wakeOne();
            return true;
        }

        template <typename TimeoutType>
        requires requires(const TimeoutType& t) { t.milliseconds; }
        bool send(T value, TimeoutType timeout)
        {
            if (!m_state)
                return false;
            if (timeout.milliseconds < 0)
                return send(std::move(value));

            MutexLocker lock(m_state->mutex);
            if (m_state->capacity > 0)
            {
                const unsigned long waitMs =
                    timeout.milliseconds == 0 ? 0UL : static_cast<unsigned long>(timeout.milliseconds);
                const bool ok = m_state->notFull.wait(m_state->mutex, waitMs, [this]() {
                    return m_state->closed || m_state->countLocked() < m_state->capacity;
                });
                if (!ok)
                    return false;
            }
            if (m_state->closed)
                return false;
            m_state->queue.append(std::move(value));
            m_state->notEmpty.wakeOne();
            return true;
        }

        template <typename Rep, typename Period>
        bool send(T value, std::chrono::duration<Rep, Period> timeout)
        {
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count();
            if (ms < 0)
                return send(std::move(value));
            if (!m_state)
                return false;
            MutexLocker lock(m_state->mutex);
            if (m_state->capacity > 0)
            {
                const unsigned long waitMs = static_cast<unsigned long>(ms);
                const bool ok = m_state->notFull.wait(m_state->mutex, waitMs, [this]() {
                    return m_state->closed || m_state->countLocked() < m_state->capacity;
                });
                if (!ok)
                    return false;
            }
            if (m_state->closed)
                return false;
            m_state->queue.append(std::move(value));
            m_state->notEmpty.wakeOne();
            return true;
        }

        template <std::ranges::input_range R>
        requires std::convertible_to<std::ranges::range_reference_t<R>, T>
        sizetype sendAll(R&& range)
        {
            sizetype sent = 0;
            for (auto&& item : range)
            {
                if (!send(T(std::forward<decltype(item)>(item))))
                    break;
                ++sent;
            }
            return sent;
        }

        bool waitForSpace() const
        {
            if (!m_state)
                return false;
            MutexLocker lock(m_state->mutex);
            if (m_state->closed)
                return false;
            if (m_state->capacity == 0)
                return true;
            m_state->notFull.wait(m_state->mutex, [this]() {
                return m_state->closed || m_state->countLocked() < m_state->capacity;
            });
            return !m_state->closed;
        }

        template <typename TimeoutType>
        requires requires(const TimeoutType& t) { t.milliseconds; }
        bool waitForSpace(TimeoutType timeout) const
        {
            if (!m_state)
                return false;
            if (timeout.milliseconds < 0)
                return waitForSpace();
            MutexLocker lock(m_state->mutex);
            if (m_state->closed)
                return false;
            if (m_state->capacity == 0)
                return true;
            const unsigned long waitMs =
                timeout.milliseconds == 0 ? 0UL : static_cast<unsigned long>(timeout.milliseconds);
            const bool ready = m_state->notFull.wait(m_state->mutex, waitMs, [this]() {
                return m_state->closed || m_state->countLocked() < m_state->capacity;
            });
            return ready && !m_state->closed;
        }

        template <typename Rep, typename Period>
        bool waitForSpace(std::chrono::duration<Rep, Period> timeout) const
        {
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count();
            if (ms < 0)
                return waitForSpace();
            if (!m_state)
                return false;
            MutexLocker lock(m_state->mutex);
            if (m_state->closed)
                return false;
            if (m_state->capacity == 0)
                return true;
            const unsigned long waitMs = static_cast<unsigned long>(ms);
            const bool ready = m_state->notFull.wait(m_state->mutex, waitMs, [this]() {
                return m_state->closed || m_state->countLocked() < m_state->capacity;
            });
            return ready && !m_state->closed;
        }

        std::optional<T> receive()
        {
            if (!m_state)
                return std::nullopt;
            MutexLocker lock(m_state->mutex);
            m_state->notEmpty.wait(m_state->mutex, [this]() {
                return m_state->countLocked() > 0 || m_state->closed;
            });
            if (m_state->countLocked() == 0)
                return std::nullopt;
            T item = std::move(m_state->queue[m_state->headIndex]);
            ++m_state->headIndex;
            m_state->compactIfNeededLocked();
            if (m_state->capacity > 0)
                m_state->notFull.wakeOne();
            return item;
        }

        std::optional<T> tryReceive()
        {
            if (!m_state)
                return std::nullopt;
            MutexLocker lock(m_state->mutex);
            if (m_state->countLocked() == 0)
                return std::nullopt;
            T item = std::move(m_state->queue[m_state->headIndex]);
            ++m_state->headIndex;
            m_state->compactIfNeededLocked();
            if (m_state->capacity > 0)
                m_state->notFull.wakeOne();
            return item;
        }

        template <typename TimeoutType>
        requires requires(const TimeoutType& t) { t.milliseconds; }
        std::optional<T> receive(TimeoutType timeout)
        {
            if (!m_state)
                return std::nullopt;
            if (timeout.milliseconds < 0)
                return receive();

            MutexLocker lock(m_state->mutex);
            const unsigned long waitMs =
                timeout.milliseconds == 0 ? 0UL : static_cast<unsigned long>(timeout.milliseconds);
            const bool ready = m_state->notEmpty.wait(m_state->mutex, waitMs, [this]() {
                return m_state->countLocked() > 0 || m_state->closed;
            });
            if (!ready || m_state->countLocked() == 0)
                return std::nullopt;
            T item = std::move(m_state->queue[m_state->headIndex]);
            ++m_state->headIndex;
            m_state->compactIfNeededLocked();
            if (m_state->capacity > 0)
                m_state->notFull.wakeOne();
            return item;
        }

        template <typename Rep, typename Period>
        std::optional<T> receive(std::chrono::duration<Rep, Period> timeout)
        {
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count();
            if (ms < 0)
                return receive();
            if (!m_state)
                return std::nullopt;
            MutexLocker lock(m_state->mutex);
            const unsigned long waitMs = static_cast<unsigned long>(ms);
            const bool ready = m_state->notEmpty.wait(m_state->mutex, waitMs, [this]() {
                return m_state->countLocked() > 0 || m_state->closed;
            });
            if (!ready || m_state->countLocked() == 0)
                return std::nullopt;
            T item = std::move(m_state->queue[m_state->headIndex]);
            ++m_state->headIndex;
            m_state->compactIfNeededLocked();
            if (m_state->capacity > 0)
                m_state->notFull.wakeOne();
            return item;
        }

        List<T> drain()
        {
            List<T> out;
            if (!m_state)
                return out;
            MutexLocker lock(m_state->mutex);
            const sizetype n = m_state->countLocked();
            if (n == 0)
                return out;
            out.reserve(n);
            for (sizetype i = m_state->headIndex; i < m_state->queue.size(); ++i)
                out.append(std::move(m_state->queue[i]));
            m_state->queue.clear();
            m_state->headIndex = 0;
            if (m_state->capacity > 0)
                m_state->notFull.wakeAll();
            return out;
        }

        std::vector<T> drainStdVector()
        {
            return drain().takeStdVector();
        }

        class Iterator
        {
        public:
            using iterator_category = std::input_iterator_tag;
            using iterator_concept = std::input_iterator_tag;
            using difference_type = std::ptrdiff_t;
            using value_type = T;

            Iterator() = default;
            explicit Iterator(Channel* ch) : m_channel(ch) { advance(); }

            const T& operator*() const noexcept { return *m_current; }
            Iterator& operator++() { advance(); return *this; }
            void operator++(int) { advance(); }
            bool operator==(const Iterator& other) const noexcept { return m_channel == other.m_channel; }
            bool operator!=(const Iterator& other) const noexcept { return m_channel != other.m_channel; }

        private:
            void advance()
            {
                if (!m_channel)
                    return;
                m_current = m_channel->receive();
                if (!m_current.has_value())
                    m_channel = nullptr;
            }

            Channel* m_channel = nullptr;
            std::optional<T> m_current;
        };

        Iterator begin() { return Iterator(this); }
        Iterator end() noexcept { return Iterator(); }

    private:
        std::shared_ptr<SharedState> m_state;
    };

    namespace Detail
    {
        template <typename T>
        struct FutureState
        {
            Mutex mutex;
            WaitCondition readyCv;
            bool ready = false;
            std::exception_ptr error;
            std::optional<T> value;

            void setValue(T val)
            {
                MutexLocker lock(mutex);
                if (ready)
                    return;
                value.emplace(std::move(val));
                ready = true;
                readyCv.wakeAll();
            }

            void setException(std::exception_ptr ep)
            {
                MutexLocker lock(mutex);
                if (ready)
                    return;
                error = std::move(ep);
                ready = true;
                readyCv.wakeAll();
            }
        };

        template <>
        struct FutureState<void>
        {
            Mutex mutex;
            WaitCondition readyCv;
            bool ready = false;
            std::exception_ptr error;

            void setValue()
            {
                MutexLocker lock(mutex);
                if (ready)
                    return;
                ready = true;
                readyCv.wakeAll();
            }

            void setException(std::exception_ptr ep)
            {
                MutexLocker lock(mutex);
                if (ready)
                    return;
                error = std::move(ep);
                ready = true;
                readyCv.wakeAll();
            }
        };
    } // namespace Detail

    template <typename T>
    class Future;

    template <typename Fn, typename... Args>
    auto Async(ThreadPool& pool, Fn&& fn, Args&&... args)
        -> Future<std::invoke_result_t<std::decay_t<Fn>, std::decay_t<Args>...>>;

    template <typename Fn, typename... Args>
    auto Async(Fn&& fn, Args&&... args)
        -> Future<std::invoke_result_t<std::decay_t<Fn>, std::decay_t<Args>...>>;

    template <typename T>
    class Future
    {
    public:
        Future() = default;
        explicit Future(std::shared_ptr<Detail::FutureState<T>> state) : m_state(std::move(state)) {}

        bool isValid() const noexcept { return static_cast<bool>(m_state); }

        bool isReady() const
        {
            if (!m_state)
                return false;
            MutexLocker lock(m_state->mutex);
            return m_state->ready;
        }

        void wait() const
        {
            if (!m_state)
                return;
            MutexLocker lock(m_state->mutex);
            m_state->readyCv.wait(m_state->mutex, [this]() { return m_state->ready; });
        }

        template <typename TimeoutType>
        requires requires(const TimeoutType& t) { t.milliseconds; }
        bool waitFor(TimeoutType timeout) const
        {
            if (!m_state)
                return false;
            if (timeout.milliseconds < 0)
            {
                wait();
                return true;
            }
            MutexLocker lock(m_state->mutex);
            const unsigned long waitMs =
                timeout.milliseconds == 0 ? 0UL : static_cast<unsigned long>(timeout.milliseconds);
            return m_state->readyCv.wait(m_state->mutex, waitMs, [this]() { return m_state->ready; });
        }

        template <typename Rep, typename Period>
        bool waitFor(std::chrono::duration<Rep, Period> timeout) const
        {
            if (!m_state)
                return false;
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count();
            if (ms < 0)
            {
                wait();
                return true;
            }
            MutexLocker lock(m_state->mutex);
            const unsigned long waitMs = static_cast<unsigned long>(ms);
            return m_state->readyCv.wait(m_state->mutex, waitMs, [this]() { return m_state->ready; });
        }

        T get() const
        {
            wait();
            MutexLocker lock(m_state->mutex);
            if (m_state->error)
                std::rethrow_exception(m_state->error);
            return *m_state->value;
        }

        template <typename TimeoutType>
        requires requires(const TimeoutType& t) { t.milliseconds; }
        std::optional<T> get(TimeoutType timeout) const
        {
            if (!waitFor(timeout))
                return std::nullopt;
            MutexLocker lock(m_state->mutex);
            if (m_state->error)
                std::rethrow_exception(m_state->error);
            return *m_state->value;
        }

        template <typename Rep, typename Period>
        std::optional<T> get(std::chrono::duration<Rep, Period> timeout) const
        {
            if (!waitFor(timeout))
                return std::nullopt;
            MutexLocker lock(m_state->mutex);
            if (m_state->error)
                std::rethrow_exception(m_state->error);
            return *m_state->value;
        }

        template <typename Fn>
        auto then(ThreadPool& pool, Fn&& fn) const
            -> Future<std::invoke_result_t<std::decay_t<Fn>, T>>
        {
            Future<T> prev = *this;
            return Async(pool, [prev = std::move(prev), f = std::forward<Fn>(fn)]() mutable {
                return std::invoke(std::move(f), prev.get());
            });
        }

        template <typename Fn>
        auto then(Fn&& fn) const
            -> Future<std::invoke_result_t<std::decay_t<Fn>, T>>
        {
            return then(*ThreadPool::globalInstance(), std::forward<Fn>(fn));
        }

    private:
        std::shared_ptr<Detail::FutureState<T>> m_state;
    };

    template <>
    class Future<void>
    {
    public:
        Future() = default;
        explicit Future(std::shared_ptr<Detail::FutureState<void>> state) : m_state(std::move(state)) {}

        bool isValid() const noexcept { return static_cast<bool>(m_state); }

        bool isReady() const
        {
            if (!m_state)
                return false;
            MutexLocker lock(m_state->mutex);
            return m_state->ready;
        }

        void wait() const
        {
            if (!m_state)
                return;
            MutexLocker lock(m_state->mutex);
            m_state->readyCv.wait(m_state->mutex, [this]() { return m_state->ready; });
        }

        template <typename TimeoutType>
        requires requires(const TimeoutType& t) { t.milliseconds; }
        bool waitFor(TimeoutType timeout) const
        {
            if (!m_state)
                return false;
            if (timeout.milliseconds < 0)
            {
                wait();
                return true;
            }
            MutexLocker lock(m_state->mutex);
            const unsigned long waitMs =
                timeout.milliseconds == 0 ? 0UL : static_cast<unsigned long>(timeout.milliseconds);
            return m_state->readyCv.wait(m_state->mutex, waitMs, [this]() { return m_state->ready; });
        }

        template <typename Rep, typename Period>
        bool waitFor(std::chrono::duration<Rep, Period> timeout) const
        {
            if (!m_state)
                return false;
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count();
            if (ms < 0)
            {
                wait();
                return true;
            }
            MutexLocker lock(m_state->mutex);
            const unsigned long waitMs = static_cast<unsigned long>(ms);
            return m_state->readyCv.wait(m_state->mutex, waitMs, [this]() { return m_state->ready; });
        }

        void get() const
        {
            wait();
            MutexLocker lock(m_state->mutex);
            if (m_state->error)
                std::rethrow_exception(m_state->error);
        }

        template <typename TimeoutType>
        requires requires(const TimeoutType& t) { t.milliseconds; }
        bool get(TimeoutType timeout) const
        {
            if (!waitFor(timeout))
                return false;
            MutexLocker lock(m_state->mutex);
            if (m_state->error)
                std::rethrow_exception(m_state->error);
            return true;
        }

        template <typename Rep, typename Period>
        bool get(std::chrono::duration<Rep, Period> timeout) const
        {
            if (!waitFor(timeout))
                return false;
            MutexLocker lock(m_state->mutex);
            if (m_state->error)
                std::rethrow_exception(m_state->error);
            return true;
        }

        template <typename Fn>
        auto then(ThreadPool& pool, Fn&& fn) const
            -> Future<std::invoke_result_t<std::decay_t<Fn>>>
        {
            Future<void> prev = *this;
            return Async(pool, [prev = std::move(prev), f = std::forward<Fn>(fn)]() mutable {
                prev.get();
                return std::invoke(std::move(f));
            });
        }

        template <typename Fn>
        auto then(Fn&& fn) const
            -> Future<std::invoke_result_t<std::decay_t<Fn>>>
        {
            return then(*ThreadPool::globalInstance(), std::forward<Fn>(fn));
        }

    private:
        std::shared_ptr<Detail::FutureState<void>> m_state;
    };

    template <typename Fn, typename... Args>
    inline auto Async(ThreadPool& pool, Fn&& fn, Args&&... args)
        -> Future<std::invoke_result_t<std::decay_t<Fn>, std::decay_t<Args>...>>
    {
        using R = std::invoke_result_t<std::decay_t<Fn>, std::decay_t<Args>...>;
        auto state = std::make_shared<Detail::FutureState<R>>();
        auto bound = [state, f = std::forward<Fn>(fn), tup = std::make_tuple(std::forward<Args>(args)...)]() mutable {
            try
            {
                if constexpr (std::is_void_v<R>)
                {
                    std::apply(std::move(f), std::move(tup));
                    state->setValue();
                }
                else
                {
                    state->setValue(std::apply(std::move(f), std::move(tup)));
                }
            }
            catch (...)
            {
                state->setException(std::current_exception());
            }
        };
        pool.start(std::move(bound));
        return Future<R>(std::move(state));
    }

    template <typename Fn, typename... Args>
    inline auto Async(Fn&& fn, Args&&... args)
        -> Future<std::invoke_result_t<std::decay_t<Fn>, std::decay_t<Args>...>>
    {
        return Async(*ThreadPool::globalInstance(), std::forward<Fn>(fn), std::forward<Args>(args)...);
    }

    template <typename T>
    inline Future<List<T>> whenAll(const List<Future<T>>& futures)
    {
        return Async([futures]() -> List<T> {
            List<T> results;
            results.reserve(futures.size());
            for (const auto& f : futures)
                results.append(f.get());
            return results;
        });
    }

    inline Future<void> whenAll(const List<Future<void>>& futures)
    {
        return Async([futures]() {
            for (const auto& f : futures)
                f.get();
        });
    }

    template <typename... Ts>
        requires(sizeof...(Ts) >= 1 && (!std::is_void_v<Ts> && ...))
    inline Future<Tuple<Ts...>> ThreadPool::whenAll(Future<Ts>... futures)
    {
        return Async(*this, [tup = makeTuple(std::move(futures)...)]() -> Tuple<Ts...> {
            return std::apply([](const auto&... fs) {
                return makeTuple(fs.get()...);
            }, tup);
        });
    }

    template <typename... Ts>
    requires(sizeof...(Ts) >= 1 && (!std::is_void_v<Ts> && ...))
    inline Future<Tuple<Ts...>> whenAll(Future<Ts>... futures)
    {
        return ThreadPool::globalInstance()->whenAll(std::move(futures)...);
    }

    template <typename... Ts>
    requires(sizeof...(Ts) >= 1 && (!std::is_void_v<Ts> && ...))
    inline Tuple<Ts...> waitForResults(const Future<Ts>&... futures)
    {
        return makeTuple(futures.get()...);
    }
} // namespace Kite
