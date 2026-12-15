#include <Kite/Core.h>

#include "TestAssert.h"
#include <chrono>
#include <stdexcept>

namespace
{
    AtomicInt gFreeFunctionHits{0};

    void freeFunctionJob()
    {
        gFreeFunctionHits.fetch_add(1);
    }

    struct WorkerObject
    {
        AtomicInt methodHits{0};
        AtomicInt intervalMethodHits{0};

        void runSync()
        {
            methodHits.fetch_add(1);
        }

        void runIntervalSync()
        {
            intervalMethodHits.fetch_add(1);
        }
    };

    void testCronExpressionParsingAndMatching()
    {
        // Default invalid object
        const CronExpression defaultCron;
        assert(!defaultCron.isValid());
        assert(!defaultCron.matches(DateTime(Date(2026, 12, 7), Time(3, 15, 0))));
        assert(!defaultCron.nextRunAfter(DateTime(Date(2026, 12, 7), Time(3, 15, 0))).isValid());

        // Invalid DateTime in matches and nextRunAfter
        bool ok = false;
        const CronExpression everyMin = CronExpression::parse("* * * * *", &ok);
        assert(ok && everyMin.isValid());
        assert(!everyMin.matches(DateTime()));
        assert(!everyMin.nextRunAfter(DateTime()).isValid());

        // Lists, ranges, steps (/5, 10-30/5, 5/15)
        const CronExpression complex = CronExpression::parse("10-30/5,5/15 */6 1,15,20-22 3,6,12 1-5", &ok);
        assert(ok && complex.isValid());
        // 2026-06-15 is Monday (dow = 1), time 12:20
        assert(complex.matches(DateTime(Date(2026, 6, 15), Time(12, 20, 0))));
        assert(complex.matches(DateTime(Date(2026, 6, 15), Time(12, 5, 0))));
        assert(complex.matches(DateTime(Date(2026, 6, 15), Time(12, 35, 0))));
        assert(!complex.matches(DateTime(Date(2026, 6, 15), Time(13, 20, 0))));
        assert(!complex.matches(DateTime(Date(2026, 6, 14), Time(12, 20, 0)))); // Sunday

        // Sunday as 0 and as 7
        const CronExpression sunSeven = CronExpression::parse("0 8 * * 7", &ok);
        assert(ok && sunSeven.isValid());
        assert(sunSeven.matches(DateTime(Date(2026, 12, 6), Time(8, 0, 0))));
        assert(!sunSeven.matches(DateTime(Date(2026, 12, 7), Time(8, 0, 0))));

        const CronExpression sunZero = CronExpression::parse("0 8 * * 0,7", &ok);
        assert(ok && sunZero.isValid());
        assert(sunZero.matches(DateTime(Date(2026, 12, 6), Time(8, 0, 0))));

        // All macros: @yearly, @annually, @monthly, @weekly, @daily, @midnight, @hourly
        assert(CronExpression::parse("@yearly", &ok).matches(DateTime(Date(2026, 1, 1), Time(0, 0, 0))) && ok);
        assert(CronExpression::parse("@annually", &ok).matches(DateTime(Date(2026, 1, 1), Time(0, 0, 0))) && ok);
        assert(!CronExpression::parse("@yearly", &ok).matches(DateTime(Date(2026, 2, 1), Time(0, 0, 0))));

        assert(CronExpression::parse("@monthly", &ok).matches(DateTime(Date(2026, 5, 1), Time(0, 0, 0))) && ok);
        assert(!CronExpression::parse("@monthly", &ok).matches(DateTime(Date(2026, 5, 2), Time(0, 0, 0))));

        assert(CronExpression::parse("@weekly", &ok).matches(DateTime(Date(2026, 12, 6), Time(0, 0, 0))) && ok);
        assert(!CronExpression::parse("@weekly", &ok).matches(DateTime(Date(2026, 12, 7), Time(0, 0, 0))));

        assert(CronExpression::parse("@daily", &ok).matches(DateTime(Date(2026, 12, 7), Time(0, 0, 0))) && ok);
        assert(CronExpression::parse("@midnight", &ok).matches(DateTime(Date(2026, 12, 7), Time(0, 0, 0))) && ok);

        assert(CronExpression::parse("@hourly", &ok).matches(DateTime(Date(2026, 12, 7), Time(14, 0, 0))) && ok);
        assert(!CronExpression::parse("@hourly", &ok).matches(DateTime(Date(2026, 12, 7), Time(14, 1, 0))));

        // nextRunAfter: year-end rollover and impossible date (February 31)
        const CronExpression newYear = CronExpression::parse("30 2 1 1 *", &ok);
        assert(ok);
        const DateTime nextNy = newYear.nextRunAfter(DateTime(Date(2026, 12, 31), Time(23, 59, 10)));
        assert(nextNy.isValid());
        assert(nextNy.date() == Date(2027, 1, 1));
        assert(nextNy.time() == Time(2, 30, 0));

        const CronExpression feb31 = CronExpression::parse("0 0 31 2 *", &ok);
        assert(ok && feb31.isValid());
        assert(!feb31.nextRunAfter(DateTime(Date(2026, 1, 1), Time(0, 0, 0))).isValid());

        // Parsing errors (with ok != nullptr and ok == nullptr)
        const char* invalidExprs[] = {
            "",
            "   ",
            "* * * *",
            "* * * * * *",
            "60 * * * *",
            "-1 * * * *",
            "* 24 * * *",
            "* * 0 * *",
            "* * 32 * *",
            "* * * 0 *",
            "* * * 13 *",
            "* * * * 8",
            "*/0 * * * *",
            "*/-2 * * * *",
            "*/abc * * * *",
            "10-5 * * * *",
            "1-65 * * * *",
            "a-5 * * * *",
            "1-b * * * *",
            "abc * * * *",
            ",,, * * * *",
            "JAN * * * *",
            "* * * * MON"
        };
        for (const char* bad : invalidExprs)
        {
            bool badOk = true;
            assert(!CronExpression::parse(bad, &badOk).isValid());
            assert(!badOk);
            assert(!CronExpression::parse(bad, nullptr).isValid());
        }
    }
} // namespace
namespace
{
    void testSchedulerLifecycleAndTasks()
    {
        using namespace std::chrono_literals;

        gFreeFunctionHits.store(0);
        AtomicInt intervalHits{0};
        WorkerObject worker;

        Scheduler scheduler;
        assert(!scheduler.isRunning());
        assert(scheduler.taskCount() == 0);

        // Invalid task registrations
        assert(!scheduler.every("invalid cron", "bad-cron", freeFunctionJob));
        assert(!scheduler.every("0 3 * * *", "null-cb", Scheduler::TaskCallback{}));
        assert(!scheduler.every(0ms, "zero-interval", freeFunctionJob));
        assert(!scheduler.every(-5ms, "neg-interval", freeFunctionJob));
        assert(!scheduler.every(20ms, "null-interval-cb", Scheduler::TaskCallback{}));

        WorkerObject* nullWorker = nullptr;
        void (WorkerObject::*nullMethod)() = nullptr;
        assert(!scheduler.every("0 3 * * *", "null-recv", nullWorker, &WorkerObject::runSync));
        assert(!scheduler.every("0 3 * * *", "null-method", &worker, nullMethod));
        assert(!scheduler.every(20ms, "null-recv-int", nullWorker, &WorkerObject::runIntervalSync));
        assert(!scheduler.every(20ms, "null-method-int", &worker, nullMethod));
        assert(scheduler.taskCount() == 0);

        // Valid registrations: free function, cron method, interval method, interval lambda
        assert(scheduler.every("0 3 * * *", "free-job", freeFunctionJob));
        assert(scheduler.every("0 4 * * *", "method-job", &worker, &WorkerObject::runSync));
        assert(scheduler.every(15ms, "method-interval", &worker, &WorkerObject::runIntervalSync));
        assert(scheduler.every(15ms, "fast-interval", [&]() { intervalHits.fetch_add(1); }));
        assert(scheduler.taskCount() == 4);

        // Manual triggering and task removal
        assert(scheduler.triggerNow("free-job"));
        assert(scheduler.triggerNow("method-job"));
        assert(!scheduler.triggerNow("unknown-job"));

        assert(!scheduler.removeTask("unknown-job"));
        assert(scheduler.removeTask("free-job"));
        assert(scheduler.taskCount() == 3);

        // Start (including calling start() again when already running and small pollInterval <= 5ms)
        scheduler.start(2);
        assert(scheduler.isRunning());
        scheduler.start(2);
        assert(scheduler.isRunning());

        for (int i = 0; i < 60 && (intervalHits.load() < 3 || worker.intervalMethodHits.load() < 2 ||
                                   gFreeFunctionHits.load() < 1 || worker.methodHits.load() < 1);
             ++i)
        {
            Thread::msleep(10);
        }

        assert(gFreeFunctionHits.load() >= 1);
        assert(worker.methodHits.load() >= 1);
        assert(worker.intervalMethodHits.load() >= 2);
        assert(intervalHits.load() >= 3);

        // Clearing and stopping (including repeated stop())
        scheduler.clear();
        assert(scheduler.taskCount() == 0);

        scheduler.stop();
        assert(!scheduler.isRunning());
        scheduler.stop();
        assert(!scheduler.isRunning());
    }

    void testSchedulerSettingsOverlapExceptionsAndDestructor()
    {
        using namespace std::chrono_literals;

        AtomicInt backupHits{0};
        AtomicInt disabledHits{0};
        AtomicInt rootGroupHits{0};
        AtomicInt pausedTickHits{0};
        AtomicInt overlapBlockedConcurrent{0};
        AtomicInt overlapBlockedMax{0};
        AtomicInt overlapAllowedConcurrent{0};
        AtomicInt overlapAllowedMax{0};
        AtomicInt throwingJobRuns{0};

        Scheduler scheduler;
        assert(scheduler.every("0 2 * * *", "backup", [&]() { backupHits.fetch_add(1); }));
        assert(scheduler.every(15ms, "disabled-job", [&]() { disabledHits.fetch_add(1); }));
        assert(scheduler.every(15ms, "unconfigured-job", [&]() {}));

        // Invalid Settings file (status != NoError) -> early return
        const String badCfgPath = Dir::tempPath() + "/kite_scheduler_bad.ini";
        File::remove(badCfgPath);
        assert(File::writeText(badCfgPath, "broken_ini_without_equals\n"));
        {
            Settings badSettings(badCfgPath, Settings::IniFormat);
            scheduler.applyScheduleSettings(badSettings);
        }
        File::remove(badCfgPath);

        // Settings with a group containing leading/trailing slashes
        const String cfgPath = Dir::tempPath() + "/kite_scheduler_test.yaml";
        File::remove(cfgPath);
        {
            Settings s(cfgPath);
            s.setValue("custom_tasks/backup", "15ms");
            s.setValue("custom_tasks/disabled-job", "off");
            assert(s.sync());
        }
        {
            Settings loaded(cfgPath);
            scheduler.applyScheduleSettings(loaded, "/custom_tasks/");
        }
        File::remove(cfgPath);

        // Settings with empty group (""), new cron rule, "disabled", and invalid value
        const String rootCfgPath = Dir::tempPath() + "/kite_scheduler_root.yaml";
        File::remove(rootCfgPath);
        {
            Scheduler rootScheduler;
            assert(rootScheduler.every(20ms, "cron-reloaded", [&]() { rootGroupHits.fetch_add(1); }));
            assert(rootScheduler.every(20ms, "off-job", [&]() {}));
            assert(rootScheduler.every(20ms, "bad-val-job", [&]() {}));

            Settings s(rootCfgPath);
            s.setValue("cron-reloaded", "* * * * *");
            s.setValue("off-job", "DISABLED");
            s.setValue("bad-val-job", "not_valid_spec");
            assert(s.sync());

            Settings loaded(rootCfgPath);
            rootScheduler.applyScheduleSettings(loaded, "");
        }
        File::remove(rootCfgPath);

        // pause() and resume()
        assert(scheduler.every(15ms, "ticker", [&]() { pausedTickHits.fetch_add(1); }));
        scheduler.start(10);
        scheduler.pause();
        assert(scheduler.isPaused());
        const int beforePause = pausedTickHits.load();
        Thread::msleep(45);
        assert(pausedTickHits.load() == beforePause);
        assert(disabledHits.load() == 0);

        scheduler.resume();
        assert(!scheduler.isPaused());
        for (int i = 0; i < 40 && (pausedTickHits.load() <= beforePause || backupHits.load() < 1); ++i)
            Thread::msleep(10);
        assert(pausedTickHits.load() > beforePause);
        assert(backupHits.load() >= 1);
        assert(disabledHits.load() == 0);

        // AllowOverlap{false}
        assert(scheduler.every(
            10ms,
            "no-overlap",
            [&]()
            {
                const int cur = overlapBlockedConcurrent.fetch_add(1) + 1;
                if (cur > overlapBlockedMax.load())
                    overlapBlockedMax.store(cur);
                Thread::msleep(35);
                overlapBlockedConcurrent.fetch_sub(1);
            },
            AllowOverlap{false}
        ));

        // AllowOverlap{true}
        assert(scheduler.every(
            10ms,
            "allow-overlap",
            [&]()
            {
                const int cur = overlapAllowedConcurrent.fetch_add(1) + 1;
                if (cur > overlapAllowedMax.load())
                    overlapAllowedMax.store(cur);
                Thread::msleep(40);
                overlapAllowedConcurrent.fetch_sub(1);
            },
            AllowOverlap{true}
        ));

        // Exception handling inside task (does not stop scheduler, allows subsequent executions)
        assert(scheduler.every(
            15ms,
            "throwing-job",
            [&]()
            {
                throwingJobRuns.fetch_add(1);
                throw std::runtime_error("test exception inside task");
            }
        ));

        for (int i = 0; i < 50 && (throwingJobRuns.load() < 2 || overlapAllowedMax.load() < 2); ++i)
            Thread::msleep(10);

        scheduler.stop();
        assert(overlapBlockedMax.load() == 1);
        assert(overlapAllowedMax.load() >= 2);
        assert(throwingJobRuns.load() >= 2);

        // Destructor of an actively running scheduler
        {
            AtomicInt activeDtorHits{0};
            Scheduler activeScheduler;
            assert(activeScheduler.every(10ms, "active-dtor", [&]() { activeDtorHits.fetch_add(1); }));
            activeScheduler.start(10);
            for (int i = 0; i < 30 && activeDtorHits.load() < 1; ++i)
                Thread::msleep(10);
            assert(activeScheduler.isRunning());
            assert(activeDtorHits.load() >= 1);
        }
    }
} // namespace

int main()
{
    testCronExpressionParsingAndMatching();
    testSchedulerLifecycleAndTasks();
    testSchedulerSettingsOverlapExceptionsAndDestructor();
    return 0;
}
