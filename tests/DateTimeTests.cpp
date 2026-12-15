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

int main()
{
    DateTime current = DateTime::now();
    CHECK(current.isValid());
    CHECK(!current.toString().isEmpty());

    DateTime date = DateTime::fromString("2026-11-25 14:30:00");
    CHECK(date.isValid());
    CHECK(date.toString() == "2026-11-25 14:30:00");

    DateTime invalid = DateTime::fromString("invalid");
    CHECK(!invalid.isValid());
    CHECK(invalid.toString().isEmpty());

    // Walidacja dat kalendarzowych
    CHECK(DateTime::fromString("2024-02-29 12:00:00").isValid());
    CHECK(DateTime::fromString("2026-01-31 12:00:00").isValid());

    CHECK(!DateTime::fromString("2023-02-29 12:00:00").isValid());
    CHECK(!DateTime::fromString("2026-02-30 12:00:00").isValid());
    CHECK(!DateTime::fromString("2026-04-31 12:00:00").isValid());
    CHECK(!DateTime::fromString("2026-13-01 12:00:00").isValid());
    CHECK(!DateTime::fromString("2026-00-01 12:00:00").isValid());

    // Walidacja czasu
    CHECK(!DateTime::fromString("2026-11-25 25:00:00").isValid());
    CHECK(!DateTime::fromString("2026-11-25 14:60:00").isValid());
    CHECK(!DateTime::fromString("2026-11-25 14:30:60").isValid());

    // End-of-input validation
    CHECK(!DateTime::fromString("2026-11-25 14:30:00xyz").isValid());

    DateTime modified = date.addSeconds(DateTime::Seconds(60));
    CHECK(date.toString() == "2026-11-25 14:30:00"); // original remains unchanged (like QDateTime)
    CHECK(modified.toString() == "2026-11-25 14:31:00");

    modified = modified.addMinutes(DateTime::Minutes(29));
    CHECK(modified.toString() == "2026-11-25 15:00:00");

    modified = modified.addHours(DateTime::Hours(2));
    CHECK(modified.toString() == "2026-11-25 17:00:00");

    modified = date.addDays(1);
    CHECK(modified.toString() == "2026-11-26 14:30:00");
    CHECK(date.addSecs(3600).toString() == "2026-11-25 15:30:00");
    CHECK(date.secsTo(modified) == 86400);
    CHECK(date.msecsTo(modified) == 86400000LL);

    CHECK(date.secondsTo(modified) == DateTime::Hours(24));
    CHECK(date.minutesTo(modified) == DateTime::Minutes(1440));
    CHECK(date.hoursTo(modified) == DateTime::Hours(24));
    CHECK(date.daysTo(modified) == 1);
    CHECK(date.durationTo<Hours>(modified) == Hours(24));
    CHECK(date.durationTo<Days>(modified) == Days(1));

    CHECK(date < modified);
    CHECK(modified > date);
    CHECK(date != modified);
    CHECK(date == date);
    CHECK(date <= modified);
    CHECK(modified >= date);

    CHECK(date.toString("%Y") == "2026");
    CHECK(date.toString("%H:%M") == "14:30");

    CHECK(!invalid.isValid());
    CHECK(invalid.secondsTo(date) == DateTime::Seconds(0));
    CHECK(date.toString(nullptr).isEmpty());
    CHECK(!DateTime::fromString("", "%Y-%m-%d").isValid());
    CHECK(!DateTime::fromString("2026-11-25", "").isValid());

    // Date components, ISO-8601, and Unix timestamp
    DateTime utcBuilt = DateTime::fromUtcComponents(2026, 11, 25, 18, 5, 30);
    CHECK(utcBuilt.isValid());
    CHECK(utcBuilt.toUtcString("%Y-%m-%dT%H:%M:%SZ") == "2026-11-25T18:05:30Z");

    DateTime built = DateTime::fromComponents(2026, 11, 25, 18, 5, 30);
    CHECK(built.isValid());
    CHECK(built.year() == 2026);
    CHECK(built.month() == 11);
    CHECK(built.day() == 25);
    CHECK(built.hour() == 18);
    CHECK(built.minute() == 5);
    CHECK(built.second() == 30);
    CHECK(built.dayOfWeek() == 3); // Wednesday = 3
    CHECK(built.dayOfYear() == 329);
    CHECK(!DateTime::fromComponents(2026, 2, 30).isValid());

    const Kite::String iso = built.toIsoString();
    CHECK(iso == "2026-11-25T18:05:30");
    CHECK(DateTime::fromIsoString(iso.view()) == built);

    const long long ts = built.toUnixTimestamp();
    CHECK(ts > 0);
    CHECK(DateTime::fromUnixTimestamp(ts) == built);

    // Qt formats and TimeSpec (UTC, OffsetFromUTC, pre-1970 dates)
    const DateTime qtDt = DateTime::fromString("2026-07-15 09:05:03.125", "yyyy-MM-dd HH:mm:ss.zzz");
    CHECK(qtDt.isValid());
    CHECK(qtDt.toString("yyyy-MM-dd HH:mm:ss.zzz") == "2026-07-15 09:05:03.125");
    CHECK(qtDt.toString("dd MMM yyyy") == "15 Jul 2026");

    CHECK(utcBuilt.timeSpec() == TimeSpec::UTC);
    const DateTime offsetDt(Date(2026, 11, 25), Time(20, 5, 30), TimeSpec::OffsetFromUTC, 7200);
    CHECK(offsetDt.isValid());
    CHECK(offsetDt.timeSpec() == TimeSpec::OffsetFromUTC);
    CHECK(offsetDt.toUnixTimestamp() == utcBuilt.toUnixTimestamp());

    const DateTime preEpochUtc = DateTime::fromUtcComponents(1969, 12, 31, 23, 59, 59);
    CHECK(preEpochUtc.isValid());
    CHECK(preEpochUtc.toUnixTimestamp() == -1);
    CHECK(DateTime::fromUnixTimestamp(-1) == preEpochUtc);

    // 32-bit toTime_t() range
    CHECK(utcBuilt.toTime_t() == static_cast<uint32>(utcBuilt.toUnixTimestamp()));
    const DateTime farFuture = DateTime::fromUtcComponents(2150, 1, 1, 0, 0, 0);
    CHECK(farFuture.toTime_t() == static_cast<uint32>(-1));

    // DateTime::isNull()
    CHECK(DateTime().isNull());
    CHECK(!DateTime().isValid());
    CHECK(!utcBuilt.isNull());
    CHECK(utcBuilt.isValid());

    // DateTime::nowUtc()
    const DateTime u1 = DateTime::nowUtc();
    const DateTime u2 = DateTime::currentDateTimeUtc();
    CHECK(u1.isValid());
    CHECK(u1.timeSpec() == TimeSpec::UTC);
    CHECK(u1.offsetFromUtc() == 0);
    CHECK(u1.msecsTo(u2) >= 0 && u1.msecsTo(u2) < 1000);

    // Arithmetic with time units (Milliseconds, Seconds, Minutes, Hours, Days)
    DateTime base = DateTime::fromUtcComponents(2026, 5, 10, 12, 0, 0, 0);
    CHECK((base + Milliseconds(250)).time().msec() == 250);
    CHECK((Milliseconds(500) + base).time().msec() == 500);
    CHECK((base + Seconds(45)).time().second() == 45);
    CHECK((base + Minutes(15)).time().minute() == 15);
    CHECK((base + Hours(3)).time().hour() == 15);
    CHECK((base + Days(2)).date() == Date(2026, 5, 12));
    CHECK((base - Hours(12)).date() == Date(2026, 5, 10));
    CHECK((base - Hours(12)).time() == Time(0, 0, 0));

    DateTime mutableDt = base;
    mutableDt += Minutes(30);
    mutableDt -= Milliseconds(500);
    CHECK(mutableDt - base == Milliseconds(30 * 60 * 1000 - 500));

    // Symmetric std::chrono operators for Date and Time and Qt-compatible DateTime::daysTo
    Date d1(2026, 5, 10);
    Date d2 = d1 + Days(5);
    CHECK(d2 == Date(2026, 5, 15));
    CHECK(Days(5) + d1 == d2);
    CHECK(d2 - Days(3) == Date(2026, 5, 12));
    CHECK(d2 - d1 == Days(5));
    d1 += Days(2);
    d1 -= Days(1);
    CHECK(d1 == Date(2026, 5, 11));

    Time t1(10, 15, 0);
    Time t2 = t1 + Minutes(45);
    CHECK(t2 == Time(11, 0, 0));
    CHECK(Minutes(45) + t1 == t2);
    CHECK(t2 - Seconds(30) == Time(10, 59, 30));
    CHECK(t2 - t1 == Minutes(45));
    CHECK(t1.durationTo<Minutes>(t2) == Minutes(45));

    // DateTime::daysTo counts calendar days in the target time zone like QDateTime::daysTo
    const DateTime lateNight = DateTime::fromUtcComponents(2026, 5, 10, 23, 30, 0);
    const DateTime earlyNextMorning = DateTime::fromUtcComponents(2026, 5, 11, 0, 30, 0);
    CHECK(lateNight.daysTo(earlyNextMorning) == 1);
    CHECK(lateNight.durationTo<Days>(earlyNextMorning) == Days(0));

    // Epoch and time zone conversions (toUTC, toLocalTime, toOffsetFromUtc, timeZone) and mutators (setDate, setTime, setTimeSpec)
    const DateTime fromSec = DateTime::fromSecsSinceEpoch(1767267296LL, TimeSpec::UTC);
    CHECK(fromSec.isValid());
    CHECK(fromSec.toSecsSinceEpoch() == 1767267296LL);
    CHECK(DateTime::fromTime_t(1767267296LL, TimeSpec::UTC) == fromSec);

    const DateTime fromMs = DateTime::fromMSecsSinceEpoch(1767267296450LL, TimeSpec::UTC);
    CHECK(fromMs.toMSecsSinceEpoch() == 1767267296450LL);
    CHECK(fromMs.msec() == 450);
    CHECK(fromMs.addMSecs(550).msec() == 0);

    const DateTime asOffset = fromSec.toOffsetFromUtc(7200);
    CHECK(asOffset.timeSpec() == TimeSpec::OffsetFromUTC);
    CHECK(asOffset.offsetFromUtc() == 7200);
    CHECK(asOffset.timeZone() == TimeZone::fromSecondsAheadOfUtc(7200));
    CHECK(asOffset.toUTC() == fromSec);
    CHECK(asOffset.toLocalTime().toUnixTimestamp() == fromSec.toUnixTimestamp());

    DateTime mutSpec = DateTime::fromUtcComponents(2026, 6, 15, 10, 20, 30);
    CHECK(mutSpec.timeZone() == TimeZone::utc());
    mutSpec.setDate(Date(2026, 6, 20));
    CHECK(mutSpec.date() == Date(2026, 6, 20));
    mutSpec.setTime(Time(14, 15, 16, 250));
    CHECK(mutSpec.time() == Time(14, 15, 16, 250));
    mutSpec.setTimeSpec(TimeSpec::LocalTime);
    CHECK(mutSpec.timeSpec() == TimeSpec::LocalTime);
    CHECK(mutSpec.hour() == 14 && mutSpec.minute() == 15);
    mutSpec.setTimeZone(TimeZone::utc());
    CHECK(mutSpec.timeSpec() == TimeSpec::TimeZone);
    CHECK(mutSpec.offsetFromUtc() == 0);

    // DateFormat formats (TextDate, RFC2822Date, ISODateWithMs) and ISO-8601 offset variants
    const DateTime isoZ = DateTime::fromIsoString("2026-08-10T12:30:45,125Z");
    CHECK(isoZ.isValid());
    CHECK(isoZ.timeSpec() == TimeSpec::UTC);
    CHECK(isoZ.msec() == 125);
    CHECK(isoZ.toString(DateFormat::ISODateWithMs) == "2026-08-10T12:30:45.125Z");
    CHECK(isoZ.toString(DateFormat::RFC2822Date) == "10 Aug 2026 12:30:45 +0000");
    CHECK(!isoZ.toString(DateFormat::TextDate).isEmpty());

    const DateTime isoPlus = DateTime::fromIsoString("2026-08-10T14:30:45+02:00");
    CHECK(isoPlus.isValid());
    CHECK(isoPlus.timeSpec() == TimeSpec::OffsetFromUTC);
    CHECK(isoPlus.offsetFromUtc() == 7200);
    CHECK(isoPlus.toUnixTimestamp() == DateTime::fromUtcComponents(2026, 8, 10, 12, 30, 45).toUnixTimestamp());

    // Static current timestamp shortcuts: isoString(), localIsoString(), sqlTimestamp()
    const String curIso = DateTime::isoString();
    CHECK(curIso.endsWith("Z"));
    CHECK(curIso.size() == 20);
    CHECK(DateTime::fromIsoString(curIso).isValid());

    const String curIsoMs = DateTime::isoString(true);
    CHECK(curIsoMs.endsWith("Z"));
    CHECK(curIsoMs.size() == 24);
    CHECK(DateTime::fromIsoString(curIsoMs).isValid());

    const String curLocal = DateTime::localIsoString();
    CHECK(!curLocal.endsWith("Z"));
    CHECK(curLocal.size() == 19);
    CHECK(DateTime::fromIsoString(curLocal).isValid());

    const String curSql = DateTime::sqlTimestamp();
    CHECK(curSql.size() == 19);
    CHECK(curSql.at(10) == ' ');
    CHECK(DateTime::fromString(curSql, "yyyy-MM-dd HH:mm:ss").isValid());

    const String curSqlMs = DateTime::sqlTimestamp(true);
    CHECK(curSqlMs.size() == 23);
    CHECK(DateTime::fromString(curSqlMs, "yyyy-MM-dd HH:mm:ss.zzz").isValid());

    // Qt tokens (MMMM/dddd/12h AP/ap/literals), RFC2822 round-trip, setOffsetFromUtc, and Date/Time formats
    {
        for (int m = 1; m <= 12; ++m)
        {
            const DateTime sample = DateTime::fromUtcComponents(2026, m, (m < 7) ? m : 7, 15, 4, 5, 7);
            const String formatted = sample.toString("dddd, dddd MMMM MMM dd yyyy 'at' hh:mm:ss.zzz AP ''");
            CHECK(!formatted.isEmpty());
        }

        const DateTime amDt = DateTime::fromString("2026-03-05 09:15:20 am", "yyyy-MM-dd hh:mm:ss ap");
        CHECK(amDt.isValid() && amDt.hour() == 9 && amDt.minute() == 15);
        const DateTime pmDt = DateTime::fromString("2026-03-05 09:15:20 PM", "yyyy-MM-dd hh:mm:ss AP");
        CHECK(pmDt.isValid() && pmDt.hour() == 21);
        const DateTime noonDt = DateTime::fromString("2026-03-05 12:00:00 PM", "yyyy-MM-dd hh:mm:ss AP");
        CHECK(noonDt.isValid() && noonDt.hour() == 12);
        const DateTime midnDt = DateTime::fromString("2026-03-05 12:00:00 AM", "yyyy-MM-dd hh:mm:ss AP");
        CHECK(midnDt.isValid() && midnDt.hour() == 0);

        const DateTime rfc1 = DateTime::fromString("Mon, 10 Aug 2026 14:30:45 +0200", DateFormat::RFC2822Date);
        CHECK(rfc1.isValid() && rfc1.offsetFromUtc() == 7200);
        const DateTime rfc2 = DateTime::fromString("10 Aug 2026 12:30:45 GMT", DateFormat::RFC2822Date);
        CHECK(rfc2.isValid() && rfc2.toUnixTimestamp() == rfc1.toUnixTimestamp());
        const DateTime rfc3 = DateTime::fromString("10 Aug 2026 07:30:45 -0500", DateFormat::RFC2822Date);
        CHECK(rfc3.isValid() && rfc3.toUnixTimestamp() == rfc1.toUnixTimestamp());

        DateTime offMut = DateTime::fromUtcComponents(2026, 8, 10, 12, 0, 0);
        offMut.setOffsetFromUtc(3600);
        CHECK(offMut.timeSpec() == TimeSpec::OffsetFromUTC && offMut.offsetFromUtc() == 3600);
        const DateTime plusMs = offMut.addMilliseconds(Milliseconds(250));
        CHECK(offMut.millisecondsTo(plusMs) == Milliseconds(250));

        CHECK(DateTime::nowUtc().isValid());
        CHECK(DateTime::currentDateTime().isValid());
        CHECK(DateTime::currentDateTimeUtc().isValid());

        const Date d(2026, 9, 14);
        CHECK(Date::fromString(d.toString("yyyy-MM-dd"), "yyyy-MM-dd") == d);
        CHECK(!d.toString(DateFormat::TextDate).isEmpty());
        CHECK(Date::currentDate().isValid());

        const Time t(8, 9, 10, 45);
        CHECK(Time::fromString(t.toString("HH:mm:ss.zzz"), "HH:mm:ss.zzz") == t);
        CHECK(t.toString(DateFormat::ISODateWithMs) == "08:09:10.045");
        CHECK(Time::currentTime().isValid());

        // Time zones (TimeZone, toTimeZone, toUTC, toLocalTime, toOffsetFromUtc, setTimeZone, setTimeSpec)
        const TimeZone warsaw("Europe/Warsaw");
        if (warsaw.isValid())
        {
            DateTime zonedDt(Date(2026, 7, 15), Time(14, 30, 0), warsaw);
            CHECK(zonedDt.isValid());
            CHECK(zonedDt.timeSpec() == TimeSpec::TimeZone);
            CHECK(zonedDt.timeZone().id() == "Europe/Warsaw");
            CHECK(zonedDt.offsetFromUtc() == 7200);

            const DateTime asUtc = zonedDt.toUTC();
            CHECK(asUtc.timeSpec() == TimeSpec::UTC && asUtc.hour() == 12);
            CHECK(asUtc.timeZone().id() == "UTC");

            const DateTime asLocal = asUtc.toLocalTime();
            CHECK(asLocal.timeSpec() == TimeSpec::LocalTime);
            CHECK(asLocal.timeZone().isValid());

            const DateTime asOff = asUtc.toOffsetFromUtc(3600);
            CHECK(asOff.timeSpec() == TimeSpec::OffsetFromUTC && asOff.hour() == 13);
            CHECK(asOff.timeZone().offsetFromUtc(asOff) == 3600);

            const DateTime backToWarsaw = asUtc.toTimeZone(warsaw);
            CHECK(backToWarsaw.hour() == 14);

            DateTime mutTz = DateTime::fromUtcComponents(2026, 1, 15, 10, 0, 0);
            mutTz.setTimeZone(warsaw);
            CHECK(mutTz.timeSpec() == TimeSpec::TimeZone);
            mutTz.setTimeSpec(TimeSpec::UTC);
            CHECK(mutTz.timeSpec() == TimeSpec::UTC);
        }

        // Short and named Qt parser tokens (yy, MMMM, MMM, M, dddd, ddd, d, H, m, s, z)
        const DateTime namedParsed = DateTime::fromString("Monday, 5 August 2026 7:8:9.42", "dddd, d MMMM yyyy H:m:s.z");
        CHECK(namedParsed.isValid());
        CHECK(namedParsed.year() == 2026 && namedParsed.month() == 8 && namedParsed.day() == 5);
        CHECK(namedParsed.hour() == 7 && namedParsed.minute() == 8 && namedParsed.second() == 9 && namedParsed.msec() == 42);

        const DateTime shortParsed = DateTime::fromString("Tue 3 Mar 26 4:5:6", "ddd d MMM yy H:m:s");
        CHECK(shortParsed.isValid() && (shortParsed.year() == 2026 || shortParsed.year() == 1926) &&
              shortParsed.month() == 3 && shortParsed.day() == 3);

        const DateTime singleMonthParsed = DateTime::fromString("2026-9-4 01:02:03", "yyyy-M-d HH:mm:ss");
        CHECK(singleMonthParsed.isValid() && singleMonthParsed.month() == 9 && singleMonthParsed.day() == 4);

        // 4. Operations on invalid Date / Time / DateTime objects and negative offsetFromUtc
        {
            const Kite::Date invalidDate;
            CHECK(!invalidDate.isValid());
            CHECK(invalidDate.dayOfWeek() == 0);
            CHECK(!invalidDate.addDays(5).isValid());
            CHECK(!invalidDate.addMonths(1).isValid());
            CHECK(!invalidDate.addYears(1).isValid());
            CHECK(invalidDate.toString("yyyy-MM-dd").isEmpty());
            CHECK(invalidDate.daysInMonth() == 0);
            CHECK(Kite::Date(2024, 2, 10).daysInMonth() == 29);

            const Kite::Time invalidTime;
            CHECK(!invalidTime.isValid());
            CHECK(invalidTime.hour() == -1);
            CHECK(invalidTime.msec() == -1);
            CHECK(invalidTime.toString("HH:mm:ss").isEmpty());

            Kite::DateTime invalidDt;
            CHECK(!invalidDt.isValid());
            CHECK(invalidDt.year() == 0);
            CHECK(invalidDt.month() == 0);
            CHECK(invalidDt.day() == 0);
            CHECK(invalidDt.hour() == 0);
            CHECK(invalidDt.minute() == 0);
            CHECK(invalidDt.second() == 0);
            CHECK(invalidDt.msec() == 0);
            CHECK(invalidDt.offsetFromUtc() == 0);
            CHECK(!invalidDt.addDays(1).isValid());
            CHECK(!invalidDt.addSecs(10).isValid());
            CHECK(!invalidDt.addMilliseconds(Kite::Milliseconds(10)).isValid());
            CHECK(invalidDt.toString(Kite::DateFormat::ISODate).isEmpty());
            CHECK(invalidDt.toString("yyyy-MM-dd").isEmpty());
            CHECK(invalidDt.secsTo(amDt) == 0);

            invalidDt.setDate(Kite::Date());
            invalidDt.setTime(Kite::Time());
            invalidDt.setTimeZone(Kite::TimeZone());
            CHECK(!invalidDt.isValid());

            DateTime negOffDt = DateTime::fromUtcComponents(2026, 8, 10, 12, 0, 0);
            negOffDt.setOffsetFromUtc(-5400);
            negOffDt.setOffsetFromUtc(-5400);
            CHECK(negOffDt.toString(Kite::DateFormat::ISODate).endsWith("-01:30"));
            CHECK(negOffDt.toString(Kite::DateFormat::RFC2822Date).endsWith("-0130"));
        }

        // 5. LocalTime (offsetFromUtc, toString, toUTC) and ISO / TextDate / invalid parser format variants
        {
            const DateTime localDt(Kite::Date(2026, 7, 15), Kite::Time(12, 30, 0), Kite::TimeSpec::LocalTime);
            CHECK(localDt.isValid());
            (void)localDt.offsetFromUtc();
            CHECK(!localDt.toString(Kite::DateFormat::TextDate).isEmpty());
            CHECK(localDt.toUTC().isValid());

            const DateTime isoNoSec = DateTime::fromString("2026-08-10T14:30Z", Kite::DateFormat::ISODate);
            CHECK(isoNoSec.isValid() && isoNoSec.hour() == 14 && isoNoSec.minute() == 30 && isoNoSec.second() == 0);

            const DateTime isoShortOff = DateTime::fromString("2026-08-10T14:30:00+02", Kite::DateFormat::ISODate);
            const DateTime isoCompactOff = DateTime::fromString("2026-08-10T14:30:00+0200", Kite::DateFormat::ISODate);
            const DateTime isoColonOff = DateTime::fromString("2026-08-10T14:30:00+02:00", Kite::DateFormat::ISODate);
            CHECK(isoShortOff.isValid() && isoCompactOff.isValid() && isoColonOff.isValid());
            CHECK(isoShortOff.toUnixTimestamp() == isoColonOff.toUnixTimestamp());

            const DateTime textParsed =
                DateTime::fromString("Mon Aug 10 14:30:45 2026", Kite::DateFormat::TextDate);
            CHECK(textParsed.isValid() && textParsed.year() == 2026 && textParsed.month() == 8);

            // Formatting with single tokens (yy M h m s z ap '') and escaped apostrophe in parser
            const DateTime singleTokDt = DateTime::fromUtcComponents(2026, 3, 5, 0, 4, 7, 9);
            const String singleFmt = singleTokDt.toString("yy M h m s z ap ''");
            CHECK(singleFmt == "26 3 12 4 7 9 am '");

            const DateTime quotedParsed = DateTime::fromString("2026 ' 03", "yyyy '' MM");
            CHECK(quotedParsed.isValid() && quotedParsed.year() == 2026 && quotedParsed.month() == 3);

            // Invalid input strings in DateTime / Date / Time parser
            CHECK(!DateTime::fromString("2026-13-01T00:00:00Z", Kite::DateFormat::ISODate).isValid());
            CHECK(!DateTime::fromString("2026-08-10T25:00:00Z", Kite::DateFormat::ISODate).isValid());
            CHECK(!DateTime::fromString("2026-08-10T12:30:00+99:00", Kite::DateFormat::ISODate).isValid());
            CHECK(!DateTime::fromString("2026-08-10T12:30:00+0", Kite::DateFormat::ISODate).isValid());
            CHECK(!DateTime::fromString("2026-08-10T12:30:00+02:99", Kite::DateFormat::ISODate).isValid());
            CHECK(!DateTime::fromString("2026-08-10T12:30:00+020", Kite::DateFormat::ISODate).isValid());
            CHECK(!DateTime::fromString("bad", "yyyy-MM-dd").isValid());
            CHECK(!DateTime::fromString("2026x08-10", "yyyy-MM-dd").isValid());
            CHECK(!DateTime::fromString("2026 ' 03", "yyyy ' MM").isValid());
            CHECK(!DateTime::fromString("2026 ' 03", "yyyy ''XMM").isValid());
            CHECK(!DateTime::fromString("2026-99-01", "yyyy-MM-dd").isValid());
            CHECK(!DateTime::fromString("2026-01-99", "yyyy-MM-dd").isValid());
            CHECK(!DateTime::fromString("2026-01-01 99:00:00", "yyyy-MM-dd HH:mm:ss").isValid());
            CHECK(!DateTime::fromString("2026-01-01 00:99:00", "yyyy-MM-dd HH:mm:ss").isValid());
            CHECK(!DateTime::fromString("2026-01-01 00:00:99", "yyyy-MM-dd HH:mm:ss").isValid());
            CHECK(!DateTime::fromString("NotADay 1 Jan 2026", "ddd d MMM yyyy").isValid());
            CHECK(!DateTime::fromString("Mon 1 NotAMonth 2026", "ddd d MMM yyyy").isValid());
            CHECK(!DateTime::fromString("2026-01-01 13:00:00 PM", "yyyy-MM-dd hh:mm:ss AP").isValid());
            CHECK(!DateTime::fromString("2026-01-01 09:00:00 XX", "yyyy-MM-dd hh:mm:ss AP").isValid());

            // DateTime constructor with fixed-offset TimeZone, leap year addYears/addMonths, and adding seconds in TimeZone
            const DateTime fixedZoneDt(
                Kite::Date(2026, 5, 10), Kite::Time(8, 15, 0), Kite::TimeZone::fromSecondsAheadOfUtc(7200)
            );
            CHECK(fixedZoneDt.isValid() && fixedZoneDt.timeSpec() == TimeSpec::OffsetFromUTC &&
                  fixedZoneDt.offsetFromUtc() == 7200);

            const Kite::Date leapDay(2024, 2, 29);
            CHECK(leapDay.addYears(1) == Kite::Date(2025, 2, 28));
            const Kite::Date marchEnd(2026, 3, 31);
            CHECK(marchEnd.addMonths(-11) == Kite::Date(2025, 4, 30));

            const TimeZone wawZone("Europe/Warsaw");
            if (wawZone.isValid())
            {
                const DateTime zDt(Kite::Date(2026, 6, 1), Kite::Time(10, 0, 0), wawZone);
                const DateTime zPlus = zDt.addSecs(120);
                const DateTime zPlusMs = zDt.addMilliseconds(Kite::Milliseconds(500));
                CHECK(zPlus.isValid() && zPlus.minute() == 2);
                CHECK(zPlusMs.isValid() && zPlusMs.msec() == 500);
                CHECK(zDt == zDt.toUTC());

                // daysTo across different time zones (OffsetFromUTC and TimeZone)
                const DateTime nextDayUtc = DateTime::fromUtcComponents(2026, 6, 2, 12, 0, 0);
                CHECK(zDt.daysTo(nextDayUtc) == 1);
                CHECK(fixedZoneDt.daysTo(nextDayUtc) == 23);
                CHECK(DateTime().daysTo(nextDayUtc) == 0);
            }

            // DateTime constructor with TimeZone::systemTimeZone() (m_isSystemDefault -> LocalTime)
            const DateTime sysZoneDt(Kite::Date(2026, 6, 15), Kite::Time(9, 45, 0), TimeZone::systemTimeZone());
            CHECK(sysZoneDt.isValid() && sysZoneDt.timeSpec() == TimeSpec::LocalTime);

            // Sunday (dayOfWeek == 7) and single-letter A/a (AM/PM) tokens
            const DateTime sundayDt = DateTime::fromString("Sunday, 16 August 2026 03:05:00 PM", "dddd, d MMMM yyyy hh:mm:ss A");
            CHECK(sundayDt.isValid() && sundayDt.date().dayOfWeek() == 7 && sundayDt.hour() == 15);
            CHECK(sundayDt.toString("dddd A a") == "Sunday PM pm");

            // RFC2822Date parsing (valid variants and error handling)
            const DateTime rfcPlus = DateTime::fromString("Mon, 15 Jun 2026 14:30:00 +0200", Kite::DateFormat::RFC2822Date);
            const DateTime rfcGmt = DateTime::fromString("15 Jun 2026 12:30:00 GMT", Kite::DateFormat::RFC2822Date);
            const DateTime rfcBare = DateTime::fromString("15 Jun 2026 12:30:00", Kite::DateFormat::RFC2822Date);
            CHECK(rfcPlus.isValid() && rfcGmt.isValid() && rfcBare.isValid());
            CHECK(rfcPlus.toUnixTimestamp() == rfcGmt.toUnixTimestamp());
            CHECK(rfcGmt.toUnixTimestamp() == rfcBare.toUnixTimestamp());

            CHECK(!DateTime::fromString("short", Kite::DateFormat::RFC2822Date).isValid());
            CHECK(!DateTime::fromString("99 Jun 2026 12:30:00 GMT", Kite::DateFormat::RFC2822Date).isValid());
            CHECK(!DateTime::fromString("15 Xxx 2026 12:30:00 GMT", Kite::DateFormat::RFC2822Date).isValid());
            CHECK(!DateTime::fromString("15 Jun 2026 99:30:00 GMT", Kite::DateFormat::RFC2822Date).isValid());
            CHECK(!DateTime::fromString("15 Jun 2026 12:30:00+0200", Kite::DateFormat::RFC2822Date).isValid());
            CHECK(!DateTime::fromString("15 Jun 2026 12:30:00 +9900", Kite::DateFormat::RFC2822Date).isValid());
            CHECK(!DateTime::fromString("15 Jun 2026 12:30:00 XYZ", Kite::DateFormat::RFC2822Date).isValid());

            // Additional invalid ISODate variants (wrong separator, truncated seconds/fraction, trailing chars after Z, unknown zone sign)
            CHECK(!DateTime::fromString("2026-08-10X14:30:00Z", Kite::DateFormat::ISODate).isValid());
            CHECK(!DateTime::fromString("2026-08-10T14", Kite::DateFormat::ISODate).isValid());
            CHECK(!DateTime::fromString("2026-08-10T14:30:9Z", Kite::DateFormat::ISODate).isValid());
            CHECK(!DateTime::fromString("2026-08-10T14:30:00.Z", Kite::DateFormat::ISODate).isValid());
            CHECK(!DateTime::fromString("2026-08-10T14:30:00Z1", Kite::DateFormat::ISODate).isValid());
            CHECK(!DateTime::fromString("2026-08-10T14:30:00@02", Kite::DateFormat::ISODate).isValid());
            CHECK(!DateTime::fromString("2026-08-10T14:30:00+99", Kite::DateFormat::ISODate).isValid());

            // DateTime::addMonths, addYears, startOfDay, endOfDay, and timeZoneAbbreviation
            const DateTime janEnd(Date(2024, 1, 31), Time(15, 45, 12, 345), DateTime::UTC);
            const DateTime febLeap = janEnd.addMonths(1);
            CHECK(febLeap.isValid());
            CHECK(febLeap.date() == Date(2024, 2, 29));
            CHECK(febLeap.time() == Time(15, 45, 12, 345));
            CHECK(febLeap.timeSpec() == DateTime::UTC);

            const DateTime nextYear = febLeap.addYears(1);
            CHECK(nextYear.isValid());
            CHECK(nextYear.date() == Date(2025, 2, 28));
            CHECK(nextYear.time() == Time(15, 45, 12, 345));

            const DateTime prevMonth = febLeap.addMonths(-1);
            CHECK(prevMonth.date() == Date(2024, 1, 29));

            const DateTime sod = janEnd.startOfDay();
            CHECK(sod.isValid());
            CHECK(sod.date() == Date(2024, 1, 31));
            CHECK(sod.time() == Time(0, 0, 0, 0));
            CHECK(sod.timeSpec() == DateTime::UTC);

            const DateTime eod = janEnd.endOfDay();
            CHECK(eod.isValid());
            CHECK(eod.date() == Date(2024, 1, 31));
            CHECK(eod.time() == Time(23, 59, 59, 999));
            CHECK(eod.timeSpec() == DateTime::UTC);

            CHECK(janEnd.abbreviation() == "UTC");
            CHECK(janEnd.timeZoneAbbreviation() == "UTC");
            CHECK(!janEnd.isDaylightTime());

            const DateTime plusTwoDt(Date(2026, 6, 10), Time(8, 0, 0), TimeZone(7200));
            CHECK(plusTwoDt.startOfDay().time() == Time(0, 0, 0, 0));
            CHECK(plusTwoDt.endOfDay().time() == Time(23, 59, 59, 999));
            CHECK(plusTwoDt.timeZoneAbbreviation() == plusTwoDt.abbreviation());
            CHECK(plusTwoDt.timeZoneAbbreviation() == "UTC+02:00");

            CHECK(!DateTime().addMonths(1).isValid());
            CHECK(!DateTime().addYears(1).isValid());
            CHECK(!DateTime().startOfDay().isValid());
            CHECK(!DateTime().endOfDay().isValid());
            CHECK(DateTime().timeZoneAbbreviation().isEmpty());

            // T-12.3: Date::isToday() and DateTime::isToday() with time zone support and Item queries
            const Date today = Date::currentDate();
            CHECK(today.isToday());
            CHECK(!today.addDays(-1).isToday());
            CHECK(!today.addDays(1).isToday());
            CHECK(!Date().isToday());

            const DateTime nowLocal = DateTime::currentDateTime();
            const DateTime nowUtc = DateTime::currentDateTimeUtc();
            const DateTime nowOffset = nowUtc.toOffsetFromUtc(7200);
            CHECK(nowLocal.isToday());
            CHECK(nowUtc.isToday());
            CHECK(nowOffset.isToday());
            CHECK(!nowLocal.addDays(-1).isToday());
            CHECK(!nowUtc.addDays(1).isToday());
            CHECK(!DateTime().isToday());

            if (wawZone.isValid())
            {
                const DateTime nowWaw = nowUtc.toTimeZone(wawZone);
                CHECK(nowWaw.isToday());
                CHECK(!nowWaw.addDays(-2).isToday());
            }

            const List<Date> dates{today.addDays(-1), today, today.addDays(1)};
            CHECK(dates.where(Kite::Item.isToday()).size() == 1);

            const List<DateTime> timestamps{nowUtc.addDays(-1), nowUtc, nowLocal};
            CHECK(timestamps.where(Kite::Item.isToday()).size() == 2);
        }
    }

    return 0;
}
