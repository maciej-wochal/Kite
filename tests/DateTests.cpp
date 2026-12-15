#include <Kite/Core.h>
#include <Kite/Date.h>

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
    CHECK(Date().isNull());
    CHECK(!Date().isValid());
    CHECK(!Date(2025, 2, 29).isValid());
    CHECK(Date(2024, 2, 29).isValid());
    CHECK(Date::isLeapYear(2000));
    CHECK(!Date::isLeapYear(1900));

    // End-of-month clamping in addMonths / addYears (QDate parity)
    CHECK(Date(2024, 1, 31).addMonths(1) == Date(2024, 2, 29));
    CHECK(Date(2025, 1, 31).addMonths(1) == Date(2025, 2, 28));
    CHECK(Date(2024, 3, 31).addMonths(-1) == Date(2024, 2, 29));
    CHECK(Date(2024, 2, 29).addYears(1) == Date(2025, 2, 28));

    // Day of week, day of year, Julian day, and pre-Unix epoch dates (before 1970)
    const Date epoch(1970, 1, 1);
    CHECK(epoch.dayOfWeek() == 4); // Thursday = 4
    CHECK(epoch.dayOfYear() == 1);
    CHECK(Date::fromJulianDay(epoch.toJulianDay()) == epoch);

    const Date preEpoch(1969, 7, 20);
    CHECK(preEpoch.isValid());
    CHECK(Date::fromJulianDay(preEpoch.toJulianDay()) == preEpoch);
    CHECK(preEpoch.daysTo(epoch) == 165);

    // Date parsing and formatting
    const Date parsed = Date::fromString("2026-11-29", DateFormat::ISODate);
    CHECK(parsed == Date(2026, 11, 29));
    CHECK(parsed.toString(DateFormat::ISODate) == "2026-11-29");
    CHECK(parsed.toString("dd.MM.yyyy") == "29.11.2026");
    CHECK(Date::fromString("29.11.2026", "dd.MM.yyyy") == parsed);

    // Date::getDate() and Date::weekNumber() (ISO-8601)
    int gy = -1;
    int gm = -1;
    int gd = -1;
    parsed.getDate(&gy, &gm, &gd);
    CHECK(gy == 2026 && gm == 11 && gd == 29);
    parsed.getDate(nullptr, &gm, nullptr);
    CHECK(gm == 11);

    Date().getDate(&gy, &gm, &gd);
    CHECK(gy == 0 && gm == 0 && gd == 0);
    CHECK(Date().weekNumber(&gy) == 0 && gy == 0);

    int isoYear = 0;
    CHECK(Date(2020, 12, 31).weekNumber(&isoYear) == 53 && isoYear == 2020);
    CHECK(Date(2021, 1, 1).weekNumber(&isoYear) == 53 && isoYear == 2020);
    CHECK(Date(2021, 1, 4).weekNumber(&isoYear) == 1 && isoYear == 2021);
    CHECK(Date(2025, 12, 29).weekNumber(&isoYear) == 1 && isoYear == 2026);

    // daysInMonth, daysInYear, currentDate, TextDate / RFC2822Date, and comparison operators
    CHECK(Date(2024, 2, 10).daysInMonth() == 29);
    CHECK(Date(2025, 2, 10).daysInMonth() == 28);
    CHECK(Date(2025, 4, 10).daysInMonth() == 30);
    CHECK(Date(2025, 7, 10).daysInMonth() == 31);
    CHECK(Date().daysInMonth() == 0);

    CHECK(Date(2024, 1, 1).daysInYear() == 366);
    CHECK(Date(2025, 1, 1).daysInYear() == 365);
    CHECK(Date().daysInYear() == 0);

    const Date today = Date::currentDate();
    CHECK(today.isValid());
    CHECK(today.year() >= 2024);

    CHECK(parsed.toString(DateFormat::RFC2822Date) == "29 Nov 2026");
    CHECK(Date::fromString("29 Nov 2026", DateFormat::RFC2822Date) == parsed);
    CHECK(!parsed.toString(DateFormat::TextDate).isEmpty());
    CHECK(Date::fromString(parsed.toString(DateFormat::TextDate), DateFormat::TextDate) == parsed);
    CHECK(Date::fromString("", "yyyy-MM-dd").isNull());

    CHECK(Date(2026, 1, 1) < Date(2026, 1, 2));
    CHECK(Date(2026, 1, 1) <= Date(2026, 1, 1));
    CHECK(Date(2026, 1, 2) > Date(2026, 1, 1));
    CHECK(Date(2026, 1, 2) >= Date(2026, 1, 2));
    CHECK(Date(2026, 1, 1) != Date(2026, 1, 2));

    // Date::startOfDay / endOfDay
    const Date sampleDate(2026, 5, 18);
    const DateTime sodLocal = sampleDate.startOfDay();
    CHECK(sodLocal.isValid());
    CHECK(sodLocal.date() == sampleDate);
    CHECK(sodLocal.time() == Time(0, 0, 0, 0));
    CHECK(sodLocal.timeSpec() == TimeSpec::LocalTime);

    const DateTime eodUtc = sampleDate.endOfDay(TimeSpec::UTC);
    CHECK(eodUtc.isValid());
    CHECK(eodUtc.date() == sampleDate);
    CHECK(eodUtc.time() == Time(23, 59, 59, 999));
    CHECK(eodUtc.timeSpec() == TimeSpec::UTC);

    const DateTime sodFixed = sampleDate.startOfDay(TimeZone(3600));
    CHECK(sodFixed.isValid());
    CHECK(sodFixed.time() == Time(0, 0, 0, 0));
    CHECK(sodFixed.offsetFromUtc() == 3600);

    CHECK(!Date().startOfDay().isValid());
    CHECK(!Date().endOfDay().isValid());

    return 0;
}
