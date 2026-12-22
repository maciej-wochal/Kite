#include <Kite/Core.h>
#include <Kite/Json.h>
#include <Kite/Xml.h>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLocale>
#include <QRegularExpression>
#include <QTimeZone>
#include <QUrl>
#include <QUuid>
#include <QXmlStreamReader>

using namespace Kite;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "QtParityTest failed at line" << __LINE__ << ":" << #condition;                             \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

int runQtParityCoreTypesTests(bool verbose)
{
    if (verbose)
        Kite::println("=== Mode: DateTime vs QDateTime ===");
    int dtDiffs = 0;
    {
        const QDateTime qDt(QDate(2024, 2, 29), QTime(14, 35, 50), Qt::UTC);
        const Kite::DateTime cDt = Kite::DateTime::fromUtcComponents(2024, 2, 29, 14, 35, 50);

        if (!qDt.isValid() || !cDt.isValid() || qDt.toSecsSinceEpoch() != cDt.toUnixTimestamp() ||
            qDt.date().dayOfWeek() != cDt.dayOfWeek() || qDt.date().dayOfYear() != cDt.dayOfYear())
        {
            ++dtDiffs;
            Kite::println(
                "DIFF DateTime(2024-02-29): Qt epoch={} vs Kite epoch={}", qDt.toSecsSinceEpoch(), cDt.toUnixTimestamp()
            );
        }
        else if (verbose)
        {
            Kite::println(
                "OK   DateTime(2024-02-29T14:35:50Z): epoch={} dow={} doy={}",
                cDt.toUnixTimestamp(),
                cDt.dayOfWeek(),
                cDt.dayOfYear()
            );
        }

        const QDateTime qPlus = qDt.addDays(10).addSecs(3665);
        const Kite::DateTime cPlus = cDt.addDays(10).addSecs(3665);
        if (qPlus.toSecsSinceEpoch() != cPlus.toUnixTimestamp())
        {
            ++dtDiffs;
            Kite::println(
                "DIFF DateTime::addDays/addSecs: Qt={} vs Kite={}", qPlus.toSecsSinceEpoch(), cPlus.toUnixTimestamp()
            );
        }
        else if (verbose)
        {
            Kite::println("OK   DateTime::addDays(10).addSecs(3665): epoch={}", cPlus.toUnixTimestamp());
        }

        // Non-leap 2025-02-29 must be invalid in both
        const QDateTime qInvalid(QDate(2025, 2, 29), QTime(12, 0, 0), Qt::UTC);
        const Kite::DateTime cInvalid = Kite::DateTime::fromUtcComponents(2025, 2, 29, 12, 0, 0);
        if (qInvalid.isValid() != cInvalid.isValid())
        {
            ++dtDiffs;
            Kite::println(
                "DIFF DateTime(2025-02-29 invalid): Qt={} vs Kite={}", qInvalid.isValid(), cInvalid.isValid()
            );
        }
        else if (verbose)
        {
            Kite::println("OK   DateTime(2025-02-29 invalid): both invalid");
        }

        // ISO, ISO+ms, RFC2822 formats and Qt patterns
        const QDateTime qMs(QDate(2024, 2, 29), QTime(14, 35, 50, 123), Qt::UTC);
        const Kite::DateTime cMs = Kite::DateTime::fromUtcComponents(2024, 2, 29, 14, 35, 50, 123);

        const String qIso(qMs.toString(Qt::ISODate).toUtf8().constData());
        const String cIso = cMs.toString(Kite::DateTime::ISODate);
        const String qIsoMs(qMs.toString(Qt::ISODateWithMs).toUtf8().constData());
        const String cIsoMs = cMs.toString(Kite::DateTime::ISODateWithMs);
        const String qRfc(qMs.toString(Qt::RFC2822Date).toUtf8().constData());
        const String cRfc = cMs.toString(Kite::DateTime::RFC2822Date);

        if (qIso != cIso || qIsoMs != cIsoMs || qRfc != cRfc || cMs.msec() != 123)
        {
            ++dtDiffs;
            Kite::println(
                "DIFF DateTime ISO/RFC2822: Qt=({},{},{}) vs Kite=({},{},{})", qIso, qIsoMs, qRfc, cIso, cIsoMs, cRfc
            );
        }
        else if (verbose)
        {
            Kite::println("OK   DateTime formats: ISO='{}' ISO+ms='{}' RFC2822='{}'", cIso, cIsoMs, cRfc);
        }

        // Qt patterns (yyyy-MM-dd HH:mm:ss.zzz, dd.MM.yyyy, h:m:s AP, single quotes)
        const char* qtPatterns[] = {"yyyy-MM-dd HH:mm:ss.zzz", "dd.MM.yyyy", "h:m:s AP", "yyyy-MM-dd'T'HH:mm:ss'Z'"};
        for (const char* pat : qtPatterns)
        {
            const String qFmt(qMs.toString(QString::fromUtf8(pat)).toUtf8().constData());
            const String cFmt = cMs.toString(pat);
            if (qFmt != cFmt)
            {
                ++dtDiffs;
                Kite::println("DIFF DateTime pattern ['{}']: Qt='{}' vs Kite='{}'", pat, qFmt, cFmt);
            }
            else if (verbose)
            {
                Kite::println("OK   DateTime pattern ['{}']: '{}'", pat, cFmt);
            }
        }

        // ISO 8601 parsing with timezone offsets (+02:00, Z)
        const QDateTime qParsedOff = QDateTime::fromString(
            QStringLiteral("2024-02-29T16:35:50.123+02:00"), Qt::ISODateWithMs
        );
        const Kite::DateTime cParsedOff = Kite::DateTime::fromIsoString("2024-02-29T16:35:50.123+02:00");
        if (!qParsedOff.isValid() || !cParsedOff.isValid() ||
            qParsedOff.toMSecsSinceEpoch() != cParsedOff.toMSecsSinceEpoch() ||
            qParsedOff.offsetFromUtc() != cParsedOff.offsetFromUtc() ||
            String(qParsedOff.toString(Qt::ISODateWithMs).toUtf8().constData()) !=
                cParsedOff.toString(Kite::DateTime::ISODateWithMs))
        {
            ++dtDiffs;
            Kite::println(
                "DIFF DateTime ISO offset parse: Qt ms={} off={} str='{}' vs Kite ms={} off={} str='{}'",
                qParsedOff.toMSecsSinceEpoch(),
                qParsedOff.offsetFromUtc(),
                String(qParsedOff.toString(Qt::ISODateWithMs).toUtf8().constData()),
                cParsedOff.toMSecsSinceEpoch(),
                cParsedOff.offsetFromUtc(),
                cParsedOff.toString(Kite::DateTime::ISODateWithMs)
            );
        }
        else if (verbose)
        {
            Kite::println(
                "OK   DateTime ISO offset parse: '{}' (ms={}, offset={}s)",
                cParsedOff.toString(Kite::DateTime::ISODateWithMs),
                cParsedOff.toMSecsSinceEpoch(),
                cParsedOff.offsetFromUtc()
            );
        }

        // Current local and UTC time: QDateTime::currentDateTime() & currentDateTimeUtc()
        const QDateTime qNow = QDateTime::currentDateTime();
        const Kite::DateTime cNow = Kite::DateTime::currentDateTime();
        const QDateTime qNowUtc = QDateTime::currentDateTimeUtc();
        const Kite::DateTime cNowUtc = Kite::DateTime::currentDateTimeUtc();

        const int64 diffNowMs = std::abs(qNow.toMSecsSinceEpoch() - cNow.toMSecsSinceEpoch());
        const int64 diffUtcMs = std::abs(qNowUtc.toMSecsSinceEpoch() - cNowUtc.toMSecsSinceEpoch());

        // Compare formatting for the exact same local timestamp (avoids second-boundary race)
        const int64 snapMs = qNow.toMSecsSinceEpoch();
        const QDateTime qSnapLocal = QDateTime::fromMSecsSinceEpoch(snapMs, Qt::LocalTime);
        const Kite::DateTime cSnapLocal = Kite::DateTime::fromMSecsSinceEpoch(snapMs, Kite::DateTime::LocalTime);

        const String qLocalIso(qSnapLocal.toString(Qt::ISODate).toUtf8().constData());
        const String cLocalIso = cSnapLocal.toString(Kite::DateTime::ISODate);
        const String qLocalRfc(qSnapLocal.toString(Qt::RFC2822Date).toUtf8().constData());
        const String cLocalRfc = cSnapLocal.toString(Kite::DateTime::RFC2822Date);
        const String qLocalText(
            QLocale::c().toString(qSnapLocal, QStringLiteral("ddd MMM d HH:mm:ss yyyy")).toUtf8().constData()
        );
        const String cLocalText = cSnapLocal.toString(Kite::DateTime::TextDate);

        if (!cNow.isValid() || !cNowUtc.isValid() || diffNowMs > 100 || diffUtcMs > 100 ||
            qNow.offsetFromUtc() != cNow.offsetFromUtc() || qLocalIso != cLocalIso || qLocalRfc != cLocalRfc ||
            qLocalText != cLocalText)
        {
            ++dtDiffs;
            Kite::println(
                "DIFF currentDateTime(): diffMs={} offsetQt={} vs Kite={}, ISO='{}' vs '{}', RFC='{}' vs '{}', "
                "Text='{}' vs '{}'",
                diffNowMs,
                qNow.offsetFromUtc(),
                cNow.offsetFromUtc(),
                qLocalIso,
                cLocalIso,
                qLocalRfc,
                cLocalRfc,
                qLocalText,
                cLocalText
            );
        }
        else if (verbose)
        {
            Kite::println(
                "OK   currentDateTime(): localISO='{}' RFC2822='{}' TextDate='{}' (offset={}s, delta={}ms)",
                cLocalIso,
                cLocalRfc,
                cLocalText,
                cNow.offsetFromUtc(),
                diffNowMs
            );
        }

        // Przeliczanie stref czasowych: tekst (+02:00) -> UTC -> offset (-05:00) -> LocalTime -> timestamp -> tekst ->
        // timestamp
        {
            const QDateTime qSrc = QDateTime::fromString(
                QStringLiteral("2024-07-15T18:30:45.250+02:00"), Qt::ISODateWithMs
            );
            const Kite::DateTime cSrc = Kite::DateTime::fromIsoString("2024-07-15T18:30:45.250+02:00");

            const QDateTime qUtc = qSrc.toUTC();
            const Kite::DateTime cUtc = cSrc.toUTC();

            const QDateTime qNy = qSrc.toOffsetFromUtc(-5 * 3600);
            const Kite::DateTime cNy = cSrc.toOffsetFromUtc(-5 * 3600);

            const QDateTime qLoc = qSrc.toLocalTime();
            const Kite::DateTime cLoc = cSrc.toLocalTime();

            const String qUtcStr(qUtc.toString(Qt::ISODateWithMs).toUtf8().constData());
            const String cUtcStr = cUtc.toString(Kite::DateTime::ISODateWithMs);
            const String qNyStr(qNy.toString(Qt::ISODateWithMs).toUtf8().constData());
            const String cNyStr = cNy.toString(Kite::DateTime::ISODateWithMs);
            const String qLocStr(qLoc.toString(Qt::ISODateWithMs).toUtf8().constData());
            const String cLocStr = cLoc.toString(Kite::DateTime::ISODateWithMs);

            // Round-trip: timestamp -> UTC+3 -> tekst ISO -> ponowne parsowanie -> timestamp
            const int64 baseEpoch = 1721061045; // 2024-07-15T16:30:45Z
            const QDateTime qFromTs = QDateTime::fromSecsSinceEpoch(baseEpoch, Qt::OffsetFromUTC, 3 * 3600);
            const Kite::DateTime cFromTs = Kite::DateTime::fromSecsSinceEpoch(
                baseEpoch, Kite::DateTime::OffsetFromUTC, 3 * 3600
            );
            const String qTsIso(qFromTs.toString(Qt::ISODate).toUtf8().constData());
            const String cTsIso = cFromTs.toString(Kite::DateTime::ISODate);
            const Kite::DateTime cRoundTrip = Kite::DateTime::fromIsoString(cTsIso);

            if (qUtcStr != cUtcStr || qNyStr != cNyStr || qLocStr != cLocStr || qTsIso != cTsIso ||
                cRoundTrip.toUnixTimestamp() != baseEpoch || cRoundTrip.offsetFromUtc() != 3 * 3600 ||
                qLoc.time().hour() != cLoc.hour() || qNy.time().hour() != cNy.hour())
            {
                ++dtDiffs;
                Kite::println(
                    "DIFF Timezone conversion: UTC=('{}' vs '{}') NY=('{}' vs '{}') LOC=('{}' vs '{}') TS=('{}' vs "
                    "'{}')",
                    qUtcStr,
                    cUtcStr,
                    qNyStr,
                    cNyStr,
                    qLocStr,
                    cLocStr,
                    qTsIso,
                    cTsIso
                );
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   Timezone conversions (+02:00 -> UTC '{}' -> -05:00 '{}' -> Local '{}' -> TS round-trip '{}')",
                    cUtcStr,
                    cNyStr,
                    cLocStr,
                    cTsIso
                );
            }
        }

        // Exact user scenario: fromString("yyyy-MM-dd_hh-mm-ss-zzz" and "yyyy-MM-ddTHH:mm:ss.zzzZ") +
        // setTimeSpec(UTC) + toLocalTime() + msecsTo()
        {
            const StringList cParts = String("2024-07-15_18-30-00-250").split('_');
            const QStringList qParts = QStringLiteral("2024-07-15_18-30-00-250").split('_');

            QDateTime qFstart = QDateTime::fromString(
                qParts[0] + "_" + qParts[1], QStringLiteral("yyyy-MM-dd_hh-mm-ss-zzz")
            );
            qFstart.setTimeSpec(Qt::UTC);

            Kite::DateTime cFstart = Kite::DateTime::fromString(cParts[0] + "_" + cParts[1], "yyyy-MM-dd_hh-mm-ss-zzz");
            cFstart.setTimeSpec(Kite::DateTime::UTC);

            const char* startStr = "2024-07-15T18:32:15.750Z";
            const char* endStr = "2024-07-15T19:00:00.000Z";

            QDateTime qStart = QDateTime::fromString(
                QString::fromUtf8(startStr), QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzzZ")
            );
            qStart.setTimeSpec(Qt::UTC);
            const auto qLocalStart = qStart.toLocalTime();

            QDateTime qEnd = QDateTime::fromString(
                QString::fromUtf8(endStr), QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzzZ")
            );
            qEnd.setTimeSpec(Qt::UTC);
            qEnd = qEnd.toLocalTime();

            Kite::DateTime cStart = Kite::DateTime::fromString(startStr, "yyyy-MM-ddTHH:mm:ss.zzzZ");
            cStart.setTimeSpec(Kite::DateTime::UTC);
            const auto cLocalStart = cStart.toLocalTime();

            Kite::DateTime cEnd = Kite::DateTime::fromString(endStr, "yyyy-MM-ddTHH:mm:ss.zzzZ");
            cEnd.setTimeSpec(Kite::DateTime::UTC);
            cEnd = cEnd.toLocalTime();

            const int64 qDeltaMs = qFstart.msecsTo(qStart);
            const int64 cDeltaMs = cFstart.msecsTo(cStart);

            if (!qFstart.isValid() || !cFstart.isValid() || !qStart.isValid() || !cStart.isValid() ||
                qFstart.toMSecsSinceEpoch() != cFstart.toMSecsSinceEpoch() ||
                qStart.toMSecsSinceEpoch() != cStart.toMSecsSinceEpoch() || qDeltaMs != cDeltaMs ||
                String(qLocalStart.toString(Qt::ISODateWithMs).toUtf8().constData()) !=
                    cLocalStart.toString(Kite::DateTime::ISODateWithMs) ||
                String(qEnd.toString(Qt::ISODateWithMs).toUtf8().constData()) !=
                    cEnd.toString(Kite::DateTime::ISODateWithMs))
            {
                ++dtDiffs;
                Kite::println(
                    "DIFF setTimeSpec(UTC) + toLocalTime(): qDelta={} vs cDelta={}, qLoc='{}' vs cLoc='{}'",
                    qDeltaMs,
                    cDeltaMs,
                    String(qLocalStart.toString(Qt::ISODateWithMs).toUtf8().constData()),
                    cLocalStart.toString(Kite::DateTime::ISODateWithMs)
                );
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   setTimeSpec(UTC) + toLocalTime() + msecsTo(): delta={}ms localStart='{}' localEnd='{}'",
                    cDeltaMs,
                    cLocalStart.toString(Kite::DateTime::ISODateWithMs),
                    cEnd.toString(Kite::DateTime::ISODateWithMs)
                );
            }
        }

        // QDateTime::fromString("2026-01-01T12:34:56.789", Qt::ISODateWithMs)
        {
            const QDateTime qDtMs = QDateTime::fromString(QStringLiteral("2026-01-01T12:34:56.789"), Qt::ISODateWithMs);
            const Kite::DateTime cDtMs = Kite::DateTime::fromString(
                "2026-01-01T12:34:56.789", Kite::DateTime::ISODateWithMs
            );
            if (!qDtMs.isValid() || !cDtMs.isValid() || qDtMs.toMSecsSinceEpoch() != cDtMs.toMSecsSinceEpoch() ||
                qDtMs.time().msec() != cDtMs.msec() ||
                String(qDtMs.toString(Qt::ISODateWithMs).toUtf8().constData()) !=
                    cDtMs.toString(Kite::DateTime::ISODateWithMs))
            {
                ++dtDiffs;
                Kite::println(
                    "DIFF fromString('2026-01-01T12:34:56.789', ISODateWithMs): Qt='{}' vs Kite='{}'",
                    String(qDtMs.toString(Qt::ISODateWithMs).toUtf8().constData()),
                    cDtMs.toString(Kite::DateTime::ISODateWithMs)
                );
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   fromString('2026-01-01T12:34:56.789', ISODateWithMs): '{}' (ms={})",
                    cDtMs.toString(Kite::DateTime::ISODateWithMs),
                    cDtMs.msec()
                );
            }
        }

        // Kite::Date vs QDate and Kite::Time vs QTime + composing DateTime(Date, Time)
        {
            const QDate qD1(2024, 1, 31);
            const Kite::Date cD1(2024, 1, 31);
            const QDate qD2(2025, 1, 31);
            const Kite::Date cD2(2025, 1, 31);

            const QDate qLeapNext = qD1.addMonths(1);
            const Kite::Date cLeapNext = cD1.addMonths(1);
            const QDate qNonLeapNext = qD2.addMonths(1);
            const Kite::Date cNonLeapNext = cD2.addMonths(1);
            const QDate qYearLater = qLeapNext.addYears(1);
            const Kite::Date cYearLater = cLeapNext.addYears(1);

            if (qLeapNext.day() != cLeapNext.day() || qNonLeapNext.day() != cNonLeapNext.day() ||
                qYearLater.day() != cYearLater.day() || qLeapNext.toJulianDay() != cLeapNext.toJulianDay() ||
                qD1.daysTo(qD2) != cD1.daysTo(cD2) ||
                String(qLeapNext.toString(QStringLiteral("dd.MM.yyyy")).toUtf8().constData()) !=
                    cLeapNext.toString("dd.MM.yyyy"))
            {
                ++dtDiffs;
                Kite::println("DIFF Date vs QDate");
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   Date vs QDate: 2024-01-31+1m='{}' 2025-01-31+1m='{}' jd={} daysTo={}",
                    cLeapNext.toString(),
                    cNonLeapNext.toString(),
                    cLeapNext.toJulianDay(),
                    cD1.daysTo(cD2)
                );
            }

            const QTime qT1(23, 50, 0, 500);
            const Kite::Time cT1(23, 50, 0, 500);
            const QTime qTWrap = qT1.addSecs(900);
            const Kite::Time cTWrap = cT1.addSecs(900);
            const QTime qTBack = QTime(0, 5, 0, 0).addSecs(-600);
            const Kite::Time cTBack = Kite::Time(0, 5, 0, 0).addSecs(-600);

            const QTime qTParsed = QTime::fromString(QStringLiteral("12:34:56.789"), Qt::ISODateWithMs);
            const Kite::Time cTParsed = Kite::Time::fromString("12:34:56.789", Kite::Time::ISODateWithMs);

            if (qTWrap.hour() != cTWrap.hour() || qTWrap.minute() != cTWrap.minute() ||
                qTWrap.msec() != cTWrap.msec() || qTBack.hour() != cTBack.hour() ||
                qTBack.minute() != cTBack.minute() ||
                qTParsed.msecsSinceStartOfDay() != cTParsed.msecsSinceStartOfDay() ||
                String(qTParsed.toString(Qt::ISODateWithMs).toUtf8().constData()) !=
                    cTParsed.toString(Kite::Time::ISODateWithMs))
            {
                ++dtDiffs;
                Kite::println("DIFF Time vs QTime");
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   Time vs QTime: wrap='{}' back='{}' parsed='{}'",
                    cTWrap.toString(Kite::Time::ISODateWithMs),
                    cTBack.toString(),
                    cTParsed.toString(Kite::Time::ISODateWithMs)
                );
            }

            // Composing DateTime(Date, Time) + toOffsetFromUtc(offsetFromUtc()).toString(ISODate)
            const QDateTime qCombined(QDate(2026, 1, 1), QTime(12, 34, 56, 789));
            const Kite::DateTime cCombined(Kite::Date(2026, 1, 1), Kite::Time(12, 34, 56, 789));
            const QDateTime qWithOff = qCombined.toOffsetFromUtc(qCombined.offsetFromUtc());
            const Kite::DateTime cWithOff = cCombined.toOffsetFromUtc(cCombined.offsetFromUtc());

            if (qCombined.toMSecsSinceEpoch() != cCombined.toMSecsSinceEpoch() ||
                cCombined.date() != Kite::Date(2026, 1, 1) || cCombined.time() != Kite::Time(12, 34, 56, 789) ||
                String(qWithOff.toString(Qt::ISODate).toUtf8().constData()) !=
                    cWithOff.toString(Kite::DateTime::ISODate))
            {
                ++dtDiffs;
                Kite::println("DIFF DateTime(Date, Time) / toOffsetFromUtc(offsetFromUtc())");
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   DateTime(Date, Time) + toOffsetFromUtc: '{}'", cWithOff.toString(Kite::DateTime::ISODate)
                );
            }

            // fromMSecsSinceEpoch, fromSecsSinceEpoch, fromTime_t / toTime_t
            const int64 epochMs = 1767267296789LL; // 2026-01-01T11:34:56.789Z
            const uint epochSec = 1767267296u;

            const QDateTime qFromMs = QDateTime::fromMSecsSinceEpoch(epochMs, Qt::UTC);
            const Kite::DateTime cFromMs = Kite::DateTime::fromMSecsSinceEpoch(epochMs, Kite::DateTime::UTC);

            const QDateTime qFromSec = QDateTime::fromSecsSinceEpoch(epochSec, Qt::LocalTime);
            const Kite::DateTime cFromSec = Kite::DateTime::fromSecsSinceEpoch(epochSec, Kite::DateTime::LocalTime);

            const QDateTime qFromTt = QDateTime::fromTime_t(epochSec, Qt::OffsetFromUTC, 7200);
            const Kite::DateTime cFromTt = Kite::DateTime::fromTime_t(epochSec, Kite::DateTime::OffsetFromUTC, 7200);

            if (String(qFromMs.toString(Qt::ISODateWithMs).toUtf8().constData()) !=
                    cFromMs.toString(Kite::DateTime::ISODateWithMs) ||
                String(qFromSec.toString(Qt::ISODate).toUtf8().constData()) !=
                    cFromSec.toString(Kite::DateTime::ISODate) ||
                String(qFromTt.toString(Qt::ISODate).toUtf8().constData()) !=
                    cFromTt.toString(Kite::DateTime::ISODate) ||
                qFromTt.toTime_t() != cFromTt.toTime_t() || QDateTime().toTime_t() != Kite::DateTime().toTime_t())
            {
                ++dtDiffs;
                Kite::println("DIFF fromMSecsSinceEpoch / fromSecsSinceEpoch / fromTime_t");
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   Epoch constructors: fromMSecs='{}' fromSecs='{}' fromTime_t='{}' toTime_t={}",
                    cFromMs.toString(Kite::DateTime::ISODateWithMs),
                    cFromSec.toString(Kite::DateTime::ISODate),
                    cFromTt.toString(Kite::DateTime::ISODate),
                    cFromTt.toTime_t()
                );
            }

            // TimeZone vs QTimeZone (UTC, Europe/Warsaw winter and summer DST, America/New_York, setTimeZone, toTimeZone)
            const QTimeZone qWaw("Europe/Warsaw");
            const Kite::TimeZone cWaw("Europe/Warsaw");
            const QTimeZone qNyTz("America/New_York");
            const Kite::TimeZone cNyTz("America/New_York");

            // 1. Winter: 2026-01-15 12:00:00 in Europe/Warsaw (+01:00, CET, no DST)
            QDateTime qWinter(QDate(2026, 1, 15), QTime(12, 0, 0), QTimeZone::utc());
            qWinter.setTimeZone(qWaw);
            Kite::DateTime cWinter(Kite::Date(2026, 1, 15), Kite::Time(12, 0, 0), Kite::TimeZone::UTC);
            cWinter.setTimeZone(cWaw);

            // 2. Lato: 2026-07-15 12:00:00 w Europe/Warsaw (+02:00, CEST, aktywny DST)
            QDateTime qSummer(QDate(2026, 7, 15), QTime(12, 0, 0), QTimeZone::utc());
            qSummer.setTimeZone(qWaw);
            Kite::DateTime cSummer(Kite::Date(2026, 7, 15), Kite::Time(12, 0, 0), Kite::TimeZone::UTC);
            cSummer.setTimeZone(cWaw);

            // 3. Przeliczenie tego samego momentu z Europe/Warsaw na America/New_York oraz UTC
            const QDateTime qSummerNy = qSummer.toTimeZone(qNyTz);
            const Kite::DateTime cSummerNy = cSummer.toTimeZone(cNyTz);

            QDateTime qUtcMode = cSummer.isValid() ? QDateTime(QDate(2026, 7, 15), QTime(12, 0, 0)) : QDateTime();
            qUtcMode.setTimeZone(QTimeZone::utc());
            Kite::DateTime cUtcMode(Kite::Date(2026, 7, 15), Kite::Time(12, 0, 0));
            cUtcMode.setTimeZone(Kite::TimeZone::UTC);

            if (!qWaw.isValid() || !cWaw.isValid() || qWinter.offsetFromUtc() != cWinter.offsetFromUtc() ||
                qSummer.offsetFromUtc() != cSummer.offsetFromUtc() ||
                qWaw.isDaylightTime(qWinter) != cWaw.isDaylightTime(cWinter) ||
                qWaw.isDaylightTime(qSummer) != cWaw.isDaylightTime(cSummer) ||
                String(qWinter.toString(Qt::ISODate).toUtf8().constData()) !=
                    cWinter.toString(Kite::DateTime::ISODate) ||
                String(qSummer.toString(Qt::ISODate).toUtf8().constData()) !=
                    cSummer.toString(Kite::DateTime::ISODate) ||
                String(qSummerNy.toString(Qt::ISODate).toUtf8().constData()) !=
                    cSummerNy.toString(Kite::DateTime::ISODate) ||
                String(qUtcMode.toString(Qt::ISODate).toUtf8().constData()) !=
                    cUtcMode.toString(Kite::DateTime::ISODate))
            {
                ++dtDiffs;
                Kite::println(
                    "DIFF TimeZone vs QTimeZone: utc=('{}' vs '{}') dstW=({} vs {}) dstS=({} vs {})",
                    String(qUtcMode.toString(Qt::ISODate).toUtf8().constData()),
                    cUtcMode.toString(Kite::DateTime::ISODate),
                    qWaw.isDaylightTime(qWinter),
                    cWaw.isDaylightTime(cWinter),
                    qWaw.isDaylightTime(qSummer),
                    cWaw.isDaylightTime(cSummer)
                );
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   TimeZone vs QTimeZone: winter='{}' ({}) summer='{}' ({}) -> NY='{}'",
                    cWinter.toString(Kite::DateFormat::ISODate),
                    cWaw.abbreviation(cWinter),
                    cSummer.toString(Kite::DateFormat::ISODate),
                    cWaw.abbreviation(cSummer),
                    cSummerNy.toString(Kite::DateFormat::ISODate)
                );
            }

            // 4. Exact spring DST transition boundary (2026-03-29 00:59:59Z -> 01:00:00Z) and pre-1970 date
            const QDateTime qDstBefore =
                QDateTime(QDate(2026, 3, 29), QTime(0, 59, 59), QTimeZone::utc()).toTimeZone(qWaw);
            const Kite::DateTime cDstBefore =
                Kite::DateTime::fromUtcComponents(2026, 3, 29, 0, 59, 59).toTimeZone(cWaw);
            const QDateTime qDstAfter =
                QDateTime(QDate(2026, 3, 29), QTime(1, 0, 0), QTimeZone::utc()).toTimeZone(qWaw);
            const Kite::DateTime cDstAfter = Kite::DateTime::fromUtcComponents(2026, 3, 29, 1, 0, 0).toTimeZone(cWaw);

            const QDateTime qPreEpoch(QDate(1969, 7, 20), QTime(20, 17, 40), Qt::UTC);
            const Kite::DateTime cPreEpoch = Kite::DateTime::fromUtcComponents(1969, 7, 20, 20, 17, 40);

            if (String(qDstBefore.toString(Qt::ISODate).toUtf8().constData()) !=
                    cDstBefore.toString(Kite::DateFormat::ISODate) ||
                String(qDstAfter.toString(Qt::ISODate).toUtf8().constData()) !=
                    cDstAfter.toString(Kite::DateFormat::ISODate) ||
                cDstAfter.timeSpec() != Kite::TimeSpec::TimeZone ||
                qPreEpoch.toSecsSinceEpoch() != cPreEpoch.toUnixTimestamp() ||
                String(qPreEpoch.toString(Qt::ISODate).toUtf8().constData()) !=
                    cPreEpoch.toString(Kite::DateFormat::ISODate))
            {
                ++dtDiffs;
                Kite::println(
                    "DIFF DST/pre1970: before=('{}' vs '{}') after=('{}' vs '{}') spec={} pre=('{}' {} vs '{}' {})",
                    String(qDstBefore.toString(Qt::ISODate).toUtf8().constData()),
                    cDstBefore.toString(Kite::DateFormat::ISODate),
                    String(qDstAfter.toString(Qt::ISODate).toUtf8().constData()),
                    cDstAfter.toString(Kite::DateFormat::ISODate),
                    static_cast<int>(cDstAfter.timeSpec()),
                    String(qPreEpoch.toString(Qt::ISODate).toUtf8().constData()),
                    qPreEpoch.toSecsSinceEpoch(),
                    cPreEpoch.toString(Kite::DateFormat::ISODate),
                    cPreEpoch.toUnixTimestamp()
                );
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   DST boundary & pre-1970: '{}' -> '{}', pre1970='{}'",
                    cDstBefore.toString(Kite::DateFormat::ISODate),
                    cDstAfter.toString(Kite::DateFormat::ISODate),
                    cPreEpoch.toString(Kite::DateFormat::ISODate)
                );
            }
        }
    }
    CHECK(dtDiffs == 0);

    if (verbose)
        Kite::println("=== Mode: RegularExpression vs QRegularExpression ===");
    int rxDiffs = 0;
    {
        const QString qPat = QStringLiteral("([a-z]+)-(\\d+)");
        const QString qSub = QStringLiteral("Order: item-42 and box-108!");
        const QRegularExpression qRx(qPat, QRegularExpression::CaseInsensitiveOption);
        const Kite::RegularExpression cRx("([a-z]+)-(\\d+)", Kite::RegularExpression::CaseInsensitiveOption);

        const QRegularExpressionMatch qm = qRx.match(qSub);
        const Kite::RegularExpressionMatch cm = cRx.match("Order: item-42 and box-108!");

        if (qm.hasMatch() != cm.hasMatch() || String(qm.captured(0).toUtf8().constData()) != cm.captured(0) ||
            String(qm.captured(1).toUtf8().constData()) != cm.captured(1) ||
            String(qm.captured(2).toUtf8().constData()) != cm.captured(2) ||
            static_cast<std::size_t>(qm.capturedStart(1)) != cm.capturedStart(1) ||
            static_cast<std::size_t>(qm.capturedLength(1)) != cm.capturedLength(1) ||
            static_cast<std::size_t>(qm.capturedEnd(2)) != cm.capturedEnd(2))
        {
            ++rxDiffs;
            Kite::println("DIFF RegularExpression match/captures");
        }
        else if (verbose)
        {
            Kite::println(
                "OK   RegularExpression::match: full='{}' g1='{}' g2='{}' start={} end={}",
                cm.captured(0),
                cm.captured(1),
                cm.captured(2),
                cm.capturedStart(1),
                cm.capturedEnd(2)
            );
        }

        // Global match
        StringList qAll;
        auto it = qRx.globalMatch(qSub);
        while (it.hasNext())
            qAll.append(String(it.next().captured(0).toUtf8().constData()));

        StringList cAll;
        for (const auto& mItem : cRx.globalMatch("Order: item-42 and box-108!"))
            cAll.append(mItem.captured(0));

        if (qAll != cAll)
        {
            ++rxDiffs;
            Kite::println(
                "DIFF RegularExpression::globalMatch: Qt=[{}] vs Kite=[{}]", qAll.join(", "), cAll.join(", ")
            );
        }
        else if (verbose)
        {
            Kite::println("OK   RegularExpression::globalMatch: [{}]", cAll.join(", "));
        }
    }
    CHECK(rxDiffs == 0);

    if (verbose)
        Kite::println("=== Mode: JsonDocument vs QJsonDocument ===");
    int jsonDiffs = 0;
    {
        const char* rawJson =
            R"({"city":"Częstochowa","count":42,"pi":3.14,"ok":true,"empty":null,"tags":["qt","cute","c++20"]})";
        QJsonParseError qErr{};
        const QJsonDocument qDoc = QJsonDocument::fromJson(QByteArray(rawJson), &qErr);
        Kite::JsonParseError cErr{};
        const Kite::JsonDocument cDoc = Kite::JsonDocument::fromJson(rawJson, &cErr);

        if (qDoc.isNull() || !cDoc.isValid() || !qDoc.isObject() || !cDoc.isObject())
        {
            ++jsonDiffs;
            Kite::println("DIFF JsonDocument parse validity");
        }
        else
        {
            const QJsonObject qo = qDoc.object();
            const Kite::JsonObject co = cDoc.object();

            const String qCity(qo.value("city").toString().toUtf8().constData());
            const String cCity = co.value("city").toString();
            const int qCount = qo.value("count").toInt();
            const int cCount = co.value("count").toInt();
            const bool qOk = qo.value("ok").toBool();
            const bool cOk = co.value("ok").toBool();
            const bool qIsNull = qo.value("empty").isNull();
            const bool cIsNull = co.value("empty").isNull();
            const int qArrSize = qo.value("tags").toArray().size();
            const int cArrSize = static_cast<int>(co.value("tags").toArray().size());

            // Cross round-trip: Kite -> compact JSON -> QJsonDocument
            const String cuteCompact = cDoc.toJson(Kite::JsonDocument::Compact);
            const QJsonDocument qFromKite = QJsonDocument::fromJson(
                QByteArray(cuteCompact.c_str(), static_cast<int>(cuteCompact.size()))
            );

            if (qCity != cCity || qCount != cCount || qOk != cOk || qIsNull != cIsNull || qArrSize != cArrSize ||
                qFromKite != qDoc)
            {
                ++jsonDiffs;
                Kite::println("DIFF JsonDocument fields or cross-roundtrip mismatch");
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   JsonDocument: city='{}' count={} tags={} + cross-roundtrip identical", cCity, cCount, cArrSize
                );
            }
        }
    }
    CHECK(jsonDiffs == 0);

    if (verbose)
        Kite::println("=== Mode: XmlDocument vs QXmlStreamReader ===");
    int xmlDiffs = 0;
    {
        const char* rawXml =
            R"(<?xml version="1.0" encoding="UTF-8"?><root env="prod"><item id="1">A &amp; B</item><note><![CDATA[raw <tag> text]]></note></root>)";
        Kite::XmlParseError xErr{};
        const Kite::XmlDocument cXml = Kite::XmlDocument::fromXml(rawXml, &xErr);
        CHECK(!xErr.hasError && !cXml.root().isNull());

        // Cross round-trip: Kite::XmlDocument::toXml -> QXmlStreamReader
        const String serialized = cXml.toXml(Kite::XmlDocument::Compact, true);
        QXmlStreamReader xr(QString::fromUtf8(serialized.c_str(), static_cast<int>(serialized.size())));

        String qtRootTag;
        String qtRootEnv;
        String qtItemText;
        String qtNoteText;

        while (!xr.atEnd())
        {
            xr.readNext();
            if (xr.isStartElement())
            {
                const String tag(xr.name().toUtf8().constData());
                if (tag == "root")
                {
                    qtRootTag = tag;
                    qtRootEnv = String(xr.attributes().value("env").toUtf8().constData());
                }
                else if (tag == "item")
                {
                    qtItemText = String(xr.readElementText().toUtf8().constData());
                }
                else if (tag == "note")
                {
                    qtNoteText = String(xr.readElementText().toUtf8().constData());
                }
            }
        }

        const Kite::XmlElement* cItem = cXml.root().firstChild("item");
        const Kite::XmlElement* cNote = cXml.root().firstChild("note");

        if (xr.hasError() || qtRootTag != cXml.root().tagName() || qtRootEnv != cXml.root().attribute("env") ||
            !cItem || qtItemText != cItem->text() || !cNote || qtNoteText != cNote->text())
        {
            ++xmlDiffs;
            Kite::println("DIFF XmlDocument vs QXmlStreamReader");
        }
        else if (verbose)
        {
            Kite::println(
                "OK   XmlDocument vs QXmlStreamReader: root='{}' env='{}' item='{}' note='{}'",
                qtRootTag,
                qtRootEnv,
                qtItemText,
                qtNoteText
            );
        }
    }
    CHECK(xmlDiffs == 0);

    // Parytet String::simplified, String::section oraz Url::fromLocalFile/toLocalFile z natywnym Qt
    {
        const QString qRaw("  \t Alpha \r\n   Beta\t\tGamma  ");
        const String cRaw("  \t Alpha \r\n   Beta\t\tGamma  ");
        CHECK(String(qRaw.simplified().toUtf8().constData()) == cRaw.simplified());

        const QString qSec("one::two::three::four");
        const String cSec("one::two::three::four");
        CHECK(String(qSec.section("::", 1, 2).toUtf8().constData()) == cSec.section("::", 1, 2));
        CHECK(String(qSec.section("::", -2, -1).toUtf8().constData()) == cSec.section("::", -2, -1));

        const QUrl qLocal = QUrl::fromLocalFile("/tmp/kite_parity_test.txt");
        const Url cLocal = Url::fromLocalFile("/tmp/kite_parity_test.txt");
        CHECK(String(qLocal.toLocalFile().toUtf8().constData()) == cLocal.toLocalFile());
        CHECK(qLocal.isLocalFile() == cLocal.isLocalFile());
    }

    // Parytet QDate::weekNumber, QUuid::toRfc4122, QFileInfo::dir, QDir::relativeFilePath
    {
        int qYear = 0;
        int cYear = 0;
        CHECK(QDate(2020, 12, 31).weekNumber(&qYear) == Date(2020, 12, 31).weekNumber(&cYear));
        CHECK(qYear == cYear);
        CHECK(QDate(2021, 1, 1).weekNumber(&qYear) == Date(2021, 1, 1).weekNumber(&cYear));
        CHECK(qYear == cYear);

        const QUuid qUuid = QUuid::createUuid();
        const QByteArray qRfc = qUuid.toRfc4122();
        const Uuid cUuid = Uuid::fromRfc4122(ByteArrayView(qRfc.constData(), static_cast<sizetype>(qRfc.size())));
        const ByteArray cRfc = cUuid.toRfc4122();
        CHECK(cRfc.size() == static_cast<sizetype>(qRfc.size()));
        CHECK(cRfc == ByteArray(qRfc.constData(), static_cast<sizetype>(qRfc.size())));

        const QFileInfo qtFileInfo(QStringLiteral("/tmp/kite_parity_sub/example.txt"));
        const FileInfo cuteFileInfo("/tmp/kite_parity_sub/example.txt");
        CHECK(String(qtFileInfo.dir().path().toUtf8().constData()) == cuteFileInfo.dir().path());

        const QDir qBase{QStringLiteral("/tmp/kite_parity_base")};
        const Dir cBase("/tmp/kite_parity_base");
        CHECK(
            String(qBase.relativeFilePath(QStringLiteral("nested/data.json")).toUtf8().constData()) ==
            cBase.relativeFilePath("nested/data.json")
        );
    }

    if (verbose)
        Kite::println("=== Summary: 0 diffs ===");
    return 0;
}
