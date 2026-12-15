#include <Kite/Core.h>
#include <Kite/Time.h>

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
    CHECK(Time().isNull());
    CHECK(!Time().isValid());
    CHECK(!Time(24, 0, 0).isValid());
    CHECK(!Time(12, 60, 0).isValid());
    CHECK(!Time(12, 0, 60).isValid());
    CHECK(!Time(12, 0, 0, 1000).isValid());

    // Midnight wrap-around in addSecs / addMSecs and day boundaries
    const Time late(23, 59, 59, 500);
    CHECK(late.addSecs(2) == Time(0, 0, 1, 500));
    CHECK(late.addMSecs(600) == Time(0, 0, 0, 100));

    const Time early(0, 0, 1, 0);
    CHECK(early.addSecs(-2) == Time(23, 59, 59, 0));
    CHECK(early.addMSecs(-1500) == Time(23, 59, 59, 500));

    CHECK(Time::fromMSecsSinceStartOfDay(0) == Time(0, 0, 0, 0));
    CHECK(Time::fromMSecsSinceStartOfDay(86399999) == Time(23, 59, 59, 999));
    CHECK(!Time::fromMSecsSinceStartOfDay(-1).isValid());
    CHECK(!Time::fromMSecsSinceStartOfDay(86400000).isValid());

    // Formaty Qt oraz ISODate vs ISODateWithMs
    const Time tIso = Time::fromString("14:30:45.789", DateFormat::ISODate);
    CHECK(tIso.isValid());
    CHECK(tIso.msec() == 0);
    const Time tIsoMs = Time::fromString("14:30:45.789", DateFormat::ISODateWithMs);
    CHECK(tIsoMs.isValid());
    CHECK(tIsoMs.msec() == 789);
    CHECK(tIsoMs.toString(DateFormat::ISODate) == "14:30:45");
    CHECK(tIsoMs.toString(DateFormat::ISODateWithMs) == "14:30:45.789");
    CHECK(Time::fromString("09:05:03.007", "HH:mm:ss.zzz") == Time(9, 5, 3, 7));
    CHECK(tIsoMs.toString(DateFormat::TextDate) == "14:30:45");
    CHECK(tIsoMs.toString(DateFormat::RFC2822Date) == "14:30:45");
    CHECK(Time::fromString("14:30:45", DateFormat::TextDate) == Time(14, 30, 45));
    CHECK(Time().toString(DateFormat::ISODate).isEmpty());
    CHECK(Time().toString("HH:mm").isEmpty());
    CHECK(!Time::fromString("", "HH:mm").isValid());

    // msecsSinceStartOfDay, secsTo, msecsTo oraz Time::currentTime()
    CHECK(Time(1, 2, 3, 4).msecsSinceStartOfDay() == ((1 * 3600 + 2 * 60 + 3) * 1000 + 4));
    CHECK(Time().msecsSinceStartOfDay() == 0);
    CHECK(Time(10, 0, 0).secsTo(Time(11, 30, 0)) == 5400);
    CHECK(Time(10, 0, 0).msecsTo(Time(10, 0, 1, 250)) == 1250);
    CHECK(Time().secsTo(Time(10, 0, 0)) == 0);
    CHECK(Time().msecsTo(Time(10, 0, 0)) == 0);
    CHECK(Time::currentTime().isValid());

    // Time::start / elapsed / restart (std::chrono::steady_clock)
    Time stopwatch;
    CHECK(stopwatch.elapsed() == 0);
    CHECK(stopwatch.restart() == 0);
    Thread::msleep(15);
    const int elapsed1 = stopwatch.elapsed();
    CHECK(elapsed1 >= 10);
    const int restarted = stopwatch.restart();
    CHECK(restarted >= elapsed1);
    CHECK(stopwatch.elapsed() >= 0);

    return 0;
}
