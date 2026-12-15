// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Containers.h"
#include "DateTime.h"
#include "Settings.h"
#include "String.h"
#include "Thread.h"
#include "Timer.h"

#include <chrono>
#include <functional>
#include <memory>
#include <type_traits>

namespace Kite
{
    struct AllowOverlap
    {
        bool value = false;

        constexpr explicit AllowOverlap(bool v = true) noexcept : value(v) {}
    };

    class CronExpression
    {
    public:
        CronExpression() noexcept = default;

        static CronExpression parse(StringView expr, bool* ok = nullptr)
        {
            auto setOk = [ok](bool v)
            {
                if (ok)
                    *ok = v;
            };

            String cleaned = expr.toString().trimmed().toLower();
            if (cleaned.isEmpty())
            {
                setOk(false);
                return {};
            }

            if (cleaned == "@yearly" || cleaned == "@annually")
                cleaned = "0 0 1 1 *";
            else if (cleaned == "@monthly")
                cleaned = "0 0 1 * *";
            else if (cleaned == "@weekly")
                cleaned = "0 0 * * 0";
            else if (cleaned == "@daily" || cleaned == "@midnight")
                cleaned = "0 0 * * *";
            else if (cleaned == "@hourly")
                cleaned = "0 * * * *";

            const StringList fields = cleaned.split(' ', SkipEmptyParts);
            if (fields.size() != 5)
            {
                setOk(false);
                return {};
            }

            CronExpression result;
            if (!parseField(fields[0], 0, 59, result.m_minutes) || !parseField(fields[1], 0, 23, result.m_hours) ||
                !parseField(fields[2], 1, 31, result.m_daysOfMonth) || !parseField(fields[3], 1, 12, result.m_months) ||
                !parseField(fields[4], 0, 7, result.m_daysOfWeek))
            {
                setOk(false);
                return {};
            }

            // In cron syntax, both 0 and 7 represent Sunday
            if (result.m_daysOfWeek.contains(7))
            {
                result.m_daysOfWeek.removeAll(7);
                if (!result.m_daysOfWeek.contains(0))
                    result.m_daysOfWeek.append(0);
            }

            result.m_valid = true;
            setOk(true);
            return result;
        }

        bool isValid() const noexcept
        {
            return m_valid;
        }

        bool matches(const DateTime& dt) const
        {
            if (!m_valid || !dt.isValid())
                return false;

            const Date d = dt.date();
            const Time t = dt.time();
            // Qt/Kite dayOfWeek: 1 (Mon)..7 (Sun) -> cron: 0 (Sun)..6 (Sat)
            const int dow = (d.dayOfWeek() == 7) ? 0 : d.dayOfWeek();

            return m_minutes.contains(t.minute()) && m_hours.contains(t.hour()) && m_daysOfMonth.contains(d.day()) &&
                   m_months.contains(d.month()) && m_daysOfWeek.contains(dow);
        }

        DateTime nextRunAfter(const DateTime& from) const
        {
            if (!m_valid || !from.isValid())
                return {};

            // Start from the next full minute
            DateTime candidate = from.addSecs(60 - from.time().second());
            // Search up to 4 years ahead (accounts for leap years)
            constexpr int maxMinutes = 4 * 366 * 24 * 60;
            for (int i = 0; i < maxMinutes; ++i)
            {
                if (matches(candidate))
                    return candidate;
                candidate = candidate.addSecs(60);
            }
            return {};
        }

    private:
        static bool parseField(StringView field, int minVal, int maxVal, List<int>& outValues)
        {
            outValues.clear();
            bool hasAnyPart = false;

            for (StringView partRaw : field.splitView(',', String::SkipEmptyParts))
            {
                hasAnyPart = true;
                const StringView part = partRaw.trimmed();
                int step = 1;
                StringView rangePart = part;

                const auto slashCut = part.splitOnce('/');
                if (slashCut)
                {
                    bool stepOk = false;
                    step = slashCut.second.toInt(&stepOk);
                    if (!stepOk || step <= 0)
                        return false;
                    rangePart = slashCut.first.trimmed();
                }

                int start = minVal;
                int end = maxVal;

                if (rangePart != "*")
                {
                    const auto dashCut = rangePart.splitOnce('-');
                    if (dashCut)
                    {
                        bool okA = false;
                        bool okB = false;
                        start = dashCut.first.toInt(&okA);
                        end = dashCut.second.toInt(&okB);
                        if (!okA || !okB || start < minVal || end > maxVal || start > end)
                            return false;
                    }
                    else
                    {
                        bool okSingle = false;
                        start = rangePart.toInt(&okSingle);
                        if (!okSingle || start < minVal || start > maxVal)
                            return false;
                        end = slashCut ? maxVal : start;
                    }
                }

                for (int v = start; v <= end; v += step)
                {
                    if (!outValues.contains(v))
                        outValues.append(v);
                }
            }

            return hasAnyPart && !outValues.isEmpty();
        }

        bool m_valid = false;
        List<int> m_minutes;
        List<int> m_hours;
        List<int> m_daysOfMonth;
        List<int> m_months;
        List<int> m_daysOfWeek;
    };

    /// @brief Background cron and interval task scheduler with overlap control and retry policies.
    ///
    /// @code
    /// Scheduler sched;
    /// sched.every(Seconds(30), []() { kInfo() << "Heartbeat"; });
    /// sched.start();
    /// @endcode
    class Scheduler
    {
    public:
        using TaskCallback = std::function<void()>;

        Scheduler() = default;

        ~Scheduler()
        {
            stop();
        }

        Scheduler(const Scheduler&) = delete;
        Scheduler& operator=(const Scheduler&) = delete;

        bool every(StringView cronExpr, String name, TaskCallback callback, AllowOverlap overlap = AllowOverlap{false})
        {
            bool ok = false;
            const CronExpression parsed = CronExpression::parse(cronExpr, &ok);
            if (!ok || !callback)
                return false;

            MutexLocker lock(m_mutex);
            auto task = std::make_shared<TaskEntry>();
            task->name = std::move(name);
            task->cron = parsed;
            task->isCron = true;
            task->allowOverlap = overlap.value;
            task->callback = std::move(callback);
            task->nextRun = parsed.nextRunAfter(DateTime::now());
            m_tasks.append(std::move(task));
            return true;
        }

        template <typename Rep, typename Period>
        bool every(
            std::chrono::duration<Rep, Period> interval,
            String name,
            TaskCallback callback,
            AllowOverlap overlap = AllowOverlap{false}
        )
        {
            const int64 ms = std::chrono::duration_cast<std::chrono::milliseconds>(interval).count();
            if (ms <= 0 || !callback)
                return false;

            MutexLocker lock(m_mutex);
            auto task = std::make_shared<TaskEntry>();
            task->name = std::move(name);
            task->intervalMs = ms;
            task->isCron = false;
            task->allowOverlap = overlap.value;
            task->callback = std::move(callback);
            task->nextRun = DateTime::now().addMSecs(ms);
            m_tasks.append(std::move(task));
            return true;
        }

        template <typename Receiver, typename Method>
        requires std::is_member_function_pointer_v<Method>

        bool every(
            StringView cronExpr,
            String name,
            Receiver* receiver,
            Method method,
            AllowOverlap overlap = AllowOverlap{false}
        )
        {
            if (!receiver || !method)
                return false;
            return every(
                cronExpr, std::move(name), [receiver, method]() { (receiver->*method)(); }, overlap
            );
        }

        template <typename Rep, typename Period, typename Receiver, typename Method>
        requires std::is_member_function_pointer_v<Method>

        bool every(
            std::chrono::duration<Rep, Period> interval,
            String name,
            Receiver* receiver,
            Method method,
            AllowOverlap overlap = AllowOverlap{false}
        )
        {
            if (!receiver || !method)
                return false;
            return every(
                interval, std::move(name), [receiver, method]() { (receiver->*method)(); }, overlap
            );
        }

        void pause() noexcept
        {
            m_paused.store(true);
        }

        void resume() noexcept
        {
            m_paused.store(false);
        }

        bool isPaused() const noexcept
        {
            return m_paused.load();
        }

        bool removeTask(StringView name)
        {
            MutexLocker lock(m_mutex);
            const sizetype removed = m_tasks.removeIf([&](const std::shared_ptr<TaskEntry>& t)
                                                      { return t->name == name; });
            return removed > 0;
        }

        void clear()
        {
            MutexLocker lock(m_mutex);
            m_tasks.clear();
        }

        sizetype taskCount() const
        {
            MutexLocker lock(m_mutex);
            return m_tasks.size();
        }

        bool triggerNow(StringView name)
        {
            std::shared_ptr<TaskEntry> target;
            {
                MutexLocker lock(m_mutex);
                for (const auto& t : m_tasks)
                {
                    if (t->name == name)
                    {
                        target = t;
                        break;
                    }
                }
            }
            if (!target)
                return false;
            dispatchTask(target);
            return true;
        }

        void applyScheduleSettings(const Settings& settings, StringView group = "tasks")
        {
            if (settings.status() != Settings::NoError)
                return;

            String cleanGroup = group.toString().trimmed();
            while (cleanGroup.startsWith('/'))
                cleanGroup = cleanGroup.mid(1);
            while (cleanGroup.endsWith('/'))
                cleanGroup.chop(1);

            const String prefix = cleanGroup.isEmpty() ? String() : (cleanGroup + "/");
            const DateTime now = DateTime::now();

            MutexLocker lock(m_mutex);
            for (const auto& task : m_tasks)
            {
                const String key = prefix + task->name;
                if (!settings.contains(key))
                    continue;

                const String rawSpec = settings.value(key).toString().trimmed();
                if (rawSpec.isEmpty() || rawSpec.toLower() == "off" || rawSpec.toLower() == "disabled")
                {
                    task->enabled = false;
                    continue;
                }
                bool okCron = false;
                const CronExpression newCron = CronExpression::parse(rawSpec, &okCron);
                if (okCron)
                {
                    task->isCron = true;
                    task->cron = newCron;
                    task->enabled = true;
                    task->nextRun = newCron.nextRunAfter(now);
                    continue;
                }
                bool okDur = false;
                const int64 newMs = parseDurationMs(rawSpec, &okDur);
                if (okDur && newMs > 0)
                {
                    task->isCron = false;
                    task->intervalMs = newMs;
                    task->enabled = true;
                    task->nextRun = now.addMSecs(newMs);
                }
            }
        }

        void start(int pollIntervalMs = 100)
        {
            if (m_running.exchange(true))
                return;

            const int stepMs = pollIntervalMs > 5 ? pollIntervalMs : 5;
            m_worker = Thread::create(
                [this, stepMs](Thread&)
                {
                    while (m_running.load())
                    {
                        if (!m_paused.load())
                            tick();
                        Thread::msleep(stepMs);
                    }
                }
            );
            m_worker->start();
        }

        void stop()
        {
            m_running.store(false);
            if (m_worker)
            {
                m_worker->wait();
                m_worker.reset();
            }
            while (m_activeJobs.load(std::memory_order_acquire) > 0)
                Thread::msleep(2);
        }

        bool isRunning() const noexcept
        {
            return m_running.load();
        }

    private:
        struct TaskEntry
        {
            String name;
            CronExpression cron;
            int64 intervalMs = 0;
            bool isCron = false;
            bool allowOverlap = false;
            bool enabled = true;
            AtomicBool running{false};
            DateTime nextRun;
            TaskCallback callback;
        };

        void tick()
        {
            const DateTime now = DateTime::now();
            List<std::shared_ptr<TaskEntry>> dueTasks;

            {
                MutexLocker lock(m_mutex);
                for (const auto& task : m_tasks)
                {
                    if (!task->enabled || !task->nextRun.isValid())
                        continue;
                    if (now >= task->nextRun)
                    {
                        dueTasks.append(task);
                        task->nextRun = task->isCron ? task->cron.nextRunAfter(now) : now.addMSecs(task->intervalMs);
                    }
                }
            }

            for (const auto& task : dueTasks)
                dispatchTask(task);
        }

        void dispatchTask(const std::shared_ptr<TaskEntry>& task)
        {
            if (!task->allowOverlap && task->running.exchange(true))
                return;

            m_activeJobs.fetch_add(1, std::memory_order_acq_rel);
            AtomicInt* activeCounter = &m_activeJobs;
            ThreadPool::globalInstance()->start(
                [task, activeCounter]()
                {
                    try
                    {
                        task->callback();
                    }
                    catch (...)
                    {
                    }
                    task->running.store(false);
                    activeCounter->fetch_sub(1, std::memory_order_acq_rel);
                }
            );
        }

        mutable Mutex m_mutex;
        List<std::shared_ptr<TaskEntry>> m_tasks;
        std::unique_ptr<Thread> m_worker;
        AtomicBool m_running{false};
        AtomicBool m_paused{false};
        AtomicInt m_activeJobs{0};
    };
} // namespace Kite
