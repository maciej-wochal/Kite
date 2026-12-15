#include <Kite/Core.h>
#include <Kite/TimeZone.h>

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
    // 1. Default constructors, UTC, LocalTime, and validation against invalid zone names
    const TimeZone emptyTz;
    CHECK(!emptyTz.isValid());
    CHECK(emptyTz.id().isEmpty());
    CHECK(emptyTz.offsetFromUtcAtEpoch(1767267296LL) == 0);
    CHECK(emptyTz.standardTimeOffsetAtEpoch(1767267296LL) == 0);
    CHECK(emptyTz.daylightTimeOffsetAtEpoch(1767267296LL) == 0);
    CHECK(!emptyTz.isDaylightTimeAtEpoch(1767267296LL));
    CHECK(!emptyTz.hasDaylightTime());
    CHECK(emptyTz.abbreviationAtEpoch(1767267296LL).isEmpty());

    CHECK(!TimeZone(static_cast<const char*>(nullptr)).isValid());
    CHECK(!TimeZone("").isValid());
    CHECK(!TimeZone("../etc/passwd").isValid());
    CHECK(!TimeZone("Europe\\Warsaw").isValid());
    CHECK(!TimeZone("/etc/localtime").isValid());
    CHECK(!TimeZone("UTC+25:00").isValid());
    CHECK(!TimeZone("UTC+01:99").isValid());

    const TimeZone utcTz = TimeZone::utc();
    CHECK(utcTz.isValid());
    CHECK(utcTz.id() == "UTC");
    CHECK(!utcTz.hasDaylightTime());
    CHECK(!utcTz.isDaylightTimeAtEpoch(1767267296LL));
    CHECK(utcTz.offsetFromUtcAtEpoch(1767267296LL) == 0);
    CHECK(utcTz.standardTimeOffsetAtEpoch(1767267296LL) == 0);
    CHECK(utcTz.daylightTimeOffsetAtEpoch(1767267296LL) == 0);
    CHECK(utcTz.abbreviationAtEpoch(1767267296LL) == "UTC");

    CHECK(TimeZone("Z").isValid());
    CHECK(TimeZone("GMT").isValid());

    const TimeZone sysTz = TimeZone::systemTimeZone();
    CHECK(sysTz.isValid());
    CHECK(!sysTz.id().isEmpty());
    CHECK(!sysTz.abbreviationAtEpoch(1767267296LL).isEmpty());
    const TimeZone localInitTz(TimeZone::LocalTime);
    CHECK(localInitTz.isValid());

    // 2. Fixed-offset time zones (fromSecondsAheadOfUtc, int ctor, string offsets)
    const TimeZone zeroFromSec = TimeZone::fromSecondsAheadOfUtc(0);
    CHECK(zeroFromSec.isValid());
    CHECK(zeroFromSec.id() == "UTC");

    const TimeZone negSecTz(-19800); // -05:30
    CHECK(negSecTz.isValid());
    CHECK(negSecTz.id() == "UTC-05:30");
    CHECK(negSecTz.offsetFromUtcAtEpoch(1767267296LL) == -19800);
    CHECK(negSecTz.standardTimeOffsetAtEpoch(1767267296LL) == -19800);

    const TimeZone secPrecTz = TimeZone::fromSecondsAheadOfUtc(3661); // +01:01:01
    CHECK(secPrecTz.isValid());
    CHECK(secPrecTz.id() == "UTC+01:01:01");
    CHECK(secPrecTz.offsetFromUtcAtEpoch(1767267296LL) == 3661);

    CHECK(TimeZone("+02").offsetFromUtcAtEpoch(1767267296LL) == 7200);
    CHECK(TimeZone("-0430").offsetFromUtcAtEpoch(1767267296LL) == -(4 * 3600 + 30 * 60));
    CHECK(TimeZone("+05:45:30").offsetFromUtcAtEpoch(1767267296LL) == (5 * 3600 + 45 * 60 + 30));
    CHECK(TimeZone("GMT-03:00").offsetFromUtcAtEpoch(1767267296LL) == -10800);

    const TimeZone fixedTz("UTC+02:30");
    CHECK(fixedTz.isValid());
    CHECK(fixedTz.id() == "UTC+02:30");
    CHECK(!fixedTz.hasDaylightTime());
    CHECK(fixedTz.offsetFromUtcAtEpoch(1767267296LL) == 9000);
    CHECK(fixedTz.standardTimeOffsetAtEpoch(1767267296LL) == 9000);
    CHECK(fixedTz.daylightTimeOffsetAtEpoch(1767267296LL) == 0);
    CHECK(fixedTz.abbreviationAtEpoch(1767267296LL) == "UTC+02:30");

    const TimeZone warsawTz("Europe/Warsaw");
    if (warsawTz.isValid())
    {
        CHECK(warsawTz.hasDaylightTime());

        // Winter vs summer in Europe/Warsaw
        const int64 winterEpoch = DateTime::fromUtcComponents(2026, 1, 15, 12, 0, 0).toUnixTimestamp();
        const int64 summerEpoch = DateTime::fromUtcComponents(2026, 7, 15, 12, 0, 0).toUnixTimestamp();
        CHECK(!warsawTz.isDaylightTimeAtEpoch(winterEpoch));
        CHECK(warsawTz.isDaylightTimeAtEpoch(summerEpoch));
        CHECK(warsawTz.offsetFromUtcAtEpoch(winterEpoch) == 3600);
        CHECK(warsawTz.offsetFromUtcAtEpoch(summerEpoch) == 7200);
        CHECK(warsawTz.standardTimeOffsetAtEpoch(winterEpoch) == 3600);
        CHECK(warsawTz.standardTimeOffsetAtEpoch(summerEpoch) == 3600);
        CHECK(warsawTz.daylightTimeOffsetAtEpoch(winterEpoch) == 0);
        CHECK(warsawTz.daylightTimeOffsetAtEpoch(summerEpoch) == 3600);
        CHECK(warsawTz.abbreviationAtEpoch(winterEpoch) == "CET");
        CHECK(warsawTz.abbreviationAtEpoch(summerEpoch) == "CEST");

        // Exact DST spring-forward boundary (2026-03-29 01:00:00Z: 01:59:59+01 -> 03:00:00+02)
        const DateTime beforeSpringDst = DateTime::fromUtcComponents(2026, 3, 29, 0, 59, 59).toTimeZone(warsawTz);
        const DateTime afterSpringDst = DateTime::fromUtcComponents(2026, 3, 29, 1, 0, 0).toTimeZone(warsawTz);
        CHECK(beforeSpringDst.timeSpec() == TimeSpec::TimeZone);
        CHECK(beforeSpringDst.toString(DateFormat::ISODate) == "2026-03-29T01:59:59+01:00");
        CHECK(afterSpringDst.toString(DateFormat::ISODate) == "2026-03-29T03:00:00+02:00");

        // DateTime(Date, Time, TimeZone) constructor and overloads accepting DateTime
        const DateTime constructedWaw(Date(2026, 7, 15), Time(14, 0, 0), warsawTz);
        CHECK(constructedWaw.isValid());
        CHECK(constructedWaw.toUnixTimestamp() == summerEpoch);

        CHECK(warsawTz.offsetFromUtc(constructedWaw) == 7200);
        CHECK(warsawTz.standardTimeOffset(constructedWaw) == 3600);
        CHECK(warsawTz.daylightTimeOffset(constructedWaw) == 3600);
        CHECK(warsawTz.isDaylightTime(constructedWaw));
        CHECK(warsawTz.abbreviation(constructedWaw) == "CEST");

        CHECK(TimeZone::isTimeZoneIdAvailable("Europe/Warsaw"));
        CHECK(!TimeZone::isTimeZoneIdAvailable("Invalid/Zone_XYZ"));
        CHECK(warsawTz == TimeZone("Europe/Warsaw"));
        CHECK(warsawTz != utcTz);
        CHECK(emptyTz == TimeZone());
        CHECK(emptyTz != utcTz);
        CHECK(fixedTz == TimeZone(9000));
    }

    const TimeZone tokyoTz("Asia/Tokyo");
    if (tokyoTz.isValid())
    {
        CHECK(!tokyoTz.hasDaylightTime());
        const int64 janEpoch = DateTime::fromUtcComponents(2026, 1, 15, 12, 0, 0).toUnixTimestamp();
        CHECK(tokyoTz.offsetFromUtcAtEpoch(janEpoch) == 9 * 3600);
        CHECK(tokyoTz.standardTimeOffsetAtEpoch(janEpoch) == 9 * 3600);
        CHECK(tokyoTz.daylightTimeOffsetAtEpoch(janEpoch) == 0);
        CHECK(tokyoTz.abbreviationAtEpoch(janEpoch) == "JST");
    }

    // 3. Southern hemisphere (Australia/Sydney: DST from October to April) and systemTimeZone() from TZ
    const TimeZone sydneyTz("Australia/Sydney");
    if (sydneyTz.isValid())
    {
        CHECK(sydneyTz.hasDaylightTime());
        const int64 janSummerSouth = DateTime::fromUtcComponents(2026, 1, 15, 12, 0, 0).toUnixTimestamp();
        const int64 julWinterSouth = DateTime::fromUtcComponents(2026, 7, 15, 12, 0, 0).toUnixTimestamp();
        CHECK(sydneyTz.isDaylightTimeAtEpoch(janSummerSouth));
        CHECK(!sydneyTz.isDaylightTimeAtEpoch(julWinterSouth));
        CHECK(sydneyTz.standardTimeOffsetAtEpoch(janSummerSouth) == 10 * 3600);
        CHECK(sydneyTz.daylightTimeOffsetAtEpoch(janSummerSouth) == 3600);
    }

    const String prevTz = Kite::Env::get("TZ");

    Kite::Env::set("TZ", ":Europe/Warsaw");
    const TimeZone envSysTz = TimeZone::systemTimeZone();
    CHECK(envSysTz.isValid());
    CHECK(envSysTz.id() == "Europe/Warsaw");

    Kite::Env::set("TZ", "Invalid/Nonexistent_Zone_XYZ");
    const TimeZone fallbackLocalTz = TimeZone::systemTimeZone();
    CHECK(fallbackLocalTz.isValid());
    const int64 probeEpoch = DateTime::fromUtcComponents(2026, 6, 15, 12, 0, 0).toUnixTimestamp();
    (void)fallbackLocalTz.offsetFromUtcAtEpoch(probeEpoch);
    (void)fallbackLocalTz.standardTimeOffsetAtEpoch(probeEpoch);
    (void)fallbackLocalTz.isDaylightTimeAtEpoch(probeEpoch);
    CHECK(!fallbackLocalTz.abbreviationAtEpoch(probeEpoch).isEmpty());

    // 4. Tests for TZDIR, corrupted and minimal TZif files, and offset parser edge cases
    {
        CHECK(!TimeZone("UTC+1").isValid());
        CHECK(!TimeZone("UTC+123").isValid());
        CHECK(!TimeZone("UTC+1234567").isValid());
        CHECK(!TimeZone("UTC+ab").isValid());
        CHECK(!TimeZone("UTC+0160").isValid());
        CHECK(!TimeZone("UTC+01:00:60").isValid());

        const String tzSandbox = Dir::tempPath() + "/KiteTzifSandbox";
        Dir::removeRecursively(tzSandbox);
        CHECK(Dir::makePath(tzSandbox));
        const String prevTzDir = Kite::Env::get("TZDIR");
        Kite::Env::set("TZDIR", tzSandbox);

        // File too short (< 44 B)
        CHECK(File::write(tzSandbox + "/TooShort", "TZif2short"));
        CHECK(!TimeZone("TooShort").isValid());

        // Invalid header magic signature
        CHECK(File::write(tzSandbox + "/BadMagic", ByteArray(64, 'X')));
        CHECK(!TimeZone("BadMagic").isValid());

        // Valid TZif signature, but tzh_typecnt == 0
        ByteArray zeroTypes(44, '\0');
        zeroTypes[0] = 'T';
        zeroTypes[1] = 'Z';
        zeroTypes[2] = 'i';
        zeroTypes[3] = 'f';
        CHECK(File::write(tzSandbox + "/ZeroTypes", zeroTypes));
        CHECK(!TimeZone("ZeroTypes").isValid());

        // Truncated payload (tzh_typecnt = 1, but missing type data after header)
        ByteArray truncPayload(44, '\0');
        truncPayload[0] = 'T';
        truncPayload[1] = 'Z';
        truncPayload[2] = 'i';
        truncPayload[3] = 'f';
        truncPayload[39] = 1; // tzh_typecnt = 1
        CHECK(File::write(tzSandbox + "/TruncPayload", truncPayload));
        CHECK(!TimeZone("TruncPayload").isValid());

        // Minimal valid TZif v1 file with 1 transition (t = 1000) and 2 types (STD +3600 "STD", DST +7200 "DST")
        ByteArray validV1(44 + 4 + 1 + 12 + 8, '\0');
        validV1[0] = 'T';
        validV1[1] = 'Z';
        validV1[2] = 'i';
        validV1[3] = 'f';
        validV1[35] = 1; // tzh_timecnt = 1
        validV1[39] = 2; // tzh_typecnt = 2
        validV1[43] = 8; // tzh_charcnt = 8 ("STD\0DST\0")
        // transition[0] = 1000 (big-endian int32)
        validV1[46] = 0x03;
        validV1[47] = 0xE8;
        // typeIndex[0] = 1 (DST)
        validV1[48] = 1;
        // type[0]: gmtoff = 3600 (0x00000E10), isdst = 0, abbrIndex = 0
        validV1[51] = 0x0E;
        validV1[52] = 0x10;
        validV1[53] = 0;
        validV1[54] = 0;
        // type[1]: gmtoff = 7200 (0x00001C20), isdst = 1, abbrIndex = 4
        validV1[57] = 0x1C;
        validV1[58] = 0x20;
        validV1[59] = 1;
        validV1[60] = 4;
        // abbrevs: "STD\0DST\0"
        validV1[61] = 'S';
        validV1[62] = 'T';
        validV1[63] = 'D';
        validV1[65] = 'D';
        validV1[66] = 'S';
        validV1[67] = 'T';
        CHECK(File::write(tzSandbox + "/CustomV1", validV1));

        const TimeZone customTz("CustomV1");
        CHECK(customTz.isValid());
        // Epoch before the first transition (< 1000) selects the first non-DST type
        CHECK(customTz.offsetFromUtcAtEpoch(500) == 3600);
        CHECK(!customTz.isDaylightTimeAtEpoch(500));
        CHECK(customTz.abbreviationAtEpoch(500) == "STD");
        // Epoch after the transition (>= 1000) selects DST +7200, while standardTimeOffset falls back to STD +3600
        CHECK(customTz.offsetFromUtcAtEpoch(2000) == 7200);
        CHECK(customTz.isDaylightTimeAtEpoch(2000));
        CHECK(customTz.standardTimeOffsetAtEpoch(2000) == 3600);
        CHECK(customTz.abbreviationAtEpoch(2000) == "DST");

        // TZif v1 file with first transition DST (t=1000) followed by STD (t=2000) -> nextType lookup in standardTimeOffset
        ByteArray dstFirstV1(44 + 8 + 2 + 12 + 8, '\0');
        dstFirstV1[0] = 'T';
        dstFirstV1[1] = 'Z';
        dstFirstV1[2] = 'i';
        dstFirstV1[3] = 'f';
        dstFirstV1[35] = 2; // tzh_timecnt = 2
        dstFirstV1[39] = 2; // tzh_typecnt = 2
        dstFirstV1[43] = 8; // tzh_charcnt = 8
        // transition[0] = 1000, transition[1] = 2000
        dstFirstV1[46] = 0x03;
        dstFirstV1[47] = 0xE8;
        dstFirstV1[50] = 0x07;
        dstFirstV1[51] = 0xD0;
        // typeIndices: [1 (DST), 0 (STD)]
        dstFirstV1[52] = 1;
        dstFirstV1[53] = 0;
        // type[0]: gmtoff = 3600, isdst = 0, abbrIndex = 0
        dstFirstV1[56] = 0x0E;
        dstFirstV1[57] = 0x10;
        // type[1]: gmtoff = 7200, isdst = 1, abbrIndex = 4
        dstFirstV1[62] = 0x1C;
        dstFirstV1[63] = 0x20;
        dstFirstV1[64] = 1;
        dstFirstV1[65] = 4;
        dstFirstV1[66] = 'S';
        dstFirstV1[67] = 'T';
        dstFirstV1[68] = 'D';
        dstFirstV1[70] = 'D';
        dstFirstV1[71] = 'S';
        dstFirstV1[72] = 'T';
        CHECK(File::write(tzSandbox + "/DstFirstV1", dstFirstV1));
        const TimeZone dstFirstTz("DstFirstV1");
        CHECK(dstFirstTz.isValid());
        CHECK(dstFirstTz.standardTimeOffsetAtEpoch(1500) == 3600);

        // TZif v1 file containing only a DST type (gmtoff = 7200, isdst = 1) -> fallback info.gmtoff - 3600
        ByteArray onlyDstV1(44 + 4 + 1 + 6 + 4, '\0');
        onlyDstV1[0] = 'T';
        onlyDstV1[1] = 'Z';
        onlyDstV1[2] = 'i';
        onlyDstV1[3] = 'f';
        onlyDstV1[35] = 1; // tzh_timecnt = 1
        onlyDstV1[39] = 1; // tzh_typecnt = 1
        onlyDstV1[43] = 4; // tzh_charcnt = 4
        onlyDstV1[46] = 0x03;
        onlyDstV1[47] = 0xE8;
        onlyDstV1[48] = 0;
        onlyDstV1[51] = 0x1C;
        onlyDstV1[52] = 0x20;
        onlyDstV1[53] = 1;
        onlyDstV1[55] = 'D';
        onlyDstV1[56] = 'S';
        onlyDstV1[57] = 'T';
        CHECK(File::write(tzSandbox + "/OnlyDstV1", onlyDstV1));
        const TimeZone onlyDstTz("OnlyDstV1");
        CHECK(onlyDstTz.isValid());
        CHECK(onlyDstTz.offsetFromUtcAtEpoch(500) == 7200);
        CHECK(onlyDstTz.standardTimeOffsetAtEpoch(1500) == 3600);

        // TZif v2 file with a corrupted second header -> fallback to v1 block
        ByteArray brokenV2 = validV1;
        brokenV2[4] = '2';
        brokenV2.append("INVALID_V2_HEADER_DATA");
        CHECK(File::write(tzSandbox + "/BrokenV2Fallback", brokenV2));
        const TimeZone fallbackV1Tz("BrokenV2Fallback");
        CHECK(fallbackV1Tz.isValid());
        CHECK(fallbackV1Tz.offsetFromUtcAtEpoch(2000) == 7200);

        Kite::Env::set("TZDIR", prevTzDir);
        Dir::removeRecursively(tzSandbox);

        // systemTimeZone() fallback when TZ is empty or points to a nonexistent zone
        Kite::Env::set("TZ", "");
        const TimeZone localFallback = TimeZone::systemTimeZone();
        CHECK(localFallback.isValid());

        Kite::Env::set("TZ", "Nieistniejaca/Strefa_Fallback");
        const TimeZone unknownTzFallback = TimeZone::systemTimeZone();
        CHECK(unknownTzFallback.isValid());

        // Invalid TimeZone object -> fallback to local system time (systemLocalOffsetAtEpoch, civilToDays, localtime_r)
        const TimeZone invalidTz("Nieistniejaca/Strefa_Lokalna");
        CHECK(!invalidTz.isValid());
        const DateTime sampleAfter1970(Date(2024, 7, 15), Time(12, 0, 0), DateTime::UTC);
        const DateTime sampleBefore1970(Date(1965, 1, 10), Time(6, 30, 0), DateTime::UTC);
        (void)invalidTz.offsetFromUtc(sampleAfter1970);
        (void)invalidTz.offsetFromUtc(sampleBefore1970);
        (void)invalidTz.standardTimeOffset(sampleAfter1970);
        (void)invalidTz.isDaylightTime(sampleAfter1970);
        CHECK(invalidTz.abbreviation(sampleAfter1970) == invalidTz.id());

        // TimeZone::availableTimeZoneIds and TimeZone::displayName
        const StringList availableIds = TimeZone::availableTimeZoneIds();
        CHECK(!availableIds.isEmpty());
        CHECK(availableIds.contains("UTC"));
#if !defined(_WIN32)
        if (warsawTz.isValid())
            CHECK(availableIds.contains("Europe/Warsaw"));
#else
        const String sysTzId = TimeZone::systemTimeZoneId();
        if (!sysTzId.isEmpty() && TimeZone::isTimeZoneIdAvailable(sysTzId))
            CHECK(availableIds.contains(sysTzId));
#endif

        CHECK(emptyTz.displayName(TimeZone::StandardTime).isEmpty());
        CHECK(emptyTz.displayName(sampleAfter1970).isEmpty());

        CHECK(utcTz.displayName(TimeZone::StandardTime, TimeZone::DefaultName) == "UTC");
        CHECK(utcTz.displayName(TimeZone::StandardTime, TimeZone::LongName) == "Coordinated Universal Time");
        CHECK(utcTz.displayName(TimeZone::StandardTime, TimeZone::ShortName) == "UTC");
        CHECK(utcTz.displayName(TimeZone::StandardTime, TimeZone::OffsetName) == "UTC");
        CHECK(utcTz.displayName(sampleAfter1970, TimeZone::ShortName) == "UTC");

        CHECK(fixedTz.displayName(TimeZone::StandardTime, TimeZone::OffsetName) == "UTC+02:30");
        CHECK(fixedTz.displayName(sampleAfter1970, TimeZone::DefaultName) == "UTC+02:30");

        if (warsawTz.isValid())
        {
            CHECK(warsawTz.displayName(TimeZone::StandardTime, TimeZone::ShortName) == "CET");
            CHECK(warsawTz.displayName(TimeZone::DaylightTime, TimeZone::ShortName) == "CEST");
            CHECK(warsawTz.displayName(TimeZone::StandardTime, TimeZone::OffsetName) == "UTC+01:00");
            CHECK(warsawTz.displayName(TimeZone::DaylightTime, TimeZone::OffsetName) == "UTC+02:00");
            CHECK(warsawTz.displayName(TimeZone::GenericTime, TimeZone::DefaultName) == "Europe/Warsaw");
            CHECK(warsawTz.displayName(TimeZone::DaylightTime, TimeZone::LongName) == "Europe/Warsaw (CEST)");

            const DateTime summerUtc(Date(2026, 7, 15), Time(12, 0, 0), DateTime::UTC);
            const DateTime winterUtc(Date(2026, 1, 15), Time(12, 0, 0), DateTime::UTC);
            CHECK(warsawTz.displayName(summerUtc, TimeZone::ShortName) == "CEST");
            CHECK(warsawTz.displayName(winterUtc, TimeZone::ShortName) == "CET");
        }
    }

    Kite::Env::set("TZ", prevTz);

    return 0;
}
