// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "String.h"
#include "TimeZone.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <sstream>

namespace Kite
{
    enum class DateFormat
    {
        TextDate = 0,
        ISODate = 1,
        RFC2822Date = 8,
        ISODateWithMs = 9
    };

    enum class TimeSpec
    {
        LocalTime = 0,
        UTC = 1,
        OffsetFromUTC = 2,
        TimeZone = 3
    };

    /// @brief Proleptic Gregorian calendar date (year, month, day) with ISO formatting and arithmetic.
    ///
    /// @code
    /// Date today = Date::currentDate();
    /// Date nextWeek = today.addDays(7);
    /// @endcode
    class Date
    {
    public:
        using DateFormat = Kite::DateFormat;
        static constexpr DateFormat TextDate = DateFormat::TextDate;
        static constexpr DateFormat ISODate = DateFormat::ISODate;
        static constexpr DateFormat RFC2822Date = DateFormat::RFC2822Date;
        static constexpr DateFormat ISODateWithMs = DateFormat::ISODateWithMs;

        Date() = default;

        Date(int y, int m, int d) noexcept
        {
            setDate(y, m, d);
        }

        bool isNull() const noexcept
        {
            return !valid;
        }

        bool isValid() const noexcept
        {
            return valid;
        }

        static constexpr bool isLeapYear(int year) noexcept
        {
            return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
        }

        static constexpr bool isValid(int year, int month, int day) noexcept
        {
            if (month < 1 || month > 12 || day < 1)
                return false;
            int maxDay = 31;
            switch (month)
            {
                case 4:
                case 6:
                case 9:
                case 11: maxDay = 30; break;
                case 2: maxDay = isLeapYear(year) ? 29 : 28; break;
                default: break;
            }
            return day <= maxDay;
        }

        bool setDate(int year, int month, int day) noexcept
        {
            if (!isValid(year, month, day))
            {
                valid = false;
                y = m = d = 0;
                return false;
            }
            y = year;
            m = month;
            d = day;
            valid = true;
            return true;
        }

        int year() const noexcept
        {
            return valid ? y : 0;
        }

        int month() const noexcept
        {
            return valid ? m : 0;
        }

        int day() const noexcept
        {
            return valid ? d : 0;
        }

        void getDate(int* year, int* month, int* day) const noexcept
        {
            if (year)
                *year = valid ? y : 0;
            if (month)
                *month = valid ? m : 0;
            if (day)
                *day = valid ? d : 0;
        }

        int weekNumber(int* yearNumber = nullptr) const noexcept
        {
            if (!valid)
            {
                if (yearNumber)
                    *yearNumber = 0;
                return 0;
            }
            const int dow = dayOfWeek(); // 1 = Monday .. 7 = Sunday
            const Date thursday = addDays(4 - dow);
            const int isoYear = thursday.y;
            if (yearNumber)
                *yearNumber = isoYear;
            const int64 jan1Days = civilToDays(isoYear, 1, 1);
            const int64 thursdayDays = civilToDays(thursday.y, thursday.m, thursday.d);
            return static_cast<int>((thursdayDays - jan1Days) / 7) + 1;
        }

        int daysInMonth() const noexcept
        {
            if (!valid)
                return 0;
            switch (m)
            {
                case 4:
                case 6:
                case 9:
                case 11: return 30;
                case 2: return isLeapYear(y) ? 29 : 28;
                default: return 31;
            }
        }

        int daysInYear() const noexcept
        {
            return valid ? (isLeapYear(y) ? 366 : 365) : 0;
        }

        int dayOfWeek() const noexcept
        {
            if (!valid)
                return 0;
            int dow = static_cast<int>((civilToDays(y, m, d) + 3) % 7);
            if (dow < 0)
                dow += 7;
            return dow + 1;
        }

        int dayOfYear() const noexcept
        {
            return valid ? static_cast<int>(civilToDays(y, m, d) - civilToDays(y, 1, 1) + 1) : 0;
        }

        int64 toJulianDay() const noexcept
        {
            return valid ? (civilToDays(y, m, d) + 2440588) : 0;
        }

        static Date fromJulianDay(int64 jd) noexcept
        {
            return daysToCivil(jd - 2440588);
        }

        Date addDays(int64 days) const noexcept
        {
            return valid ? daysToCivil(civilToDays(y, m, d) + days) : Date();
        }

        Date addMonths(int months) const noexcept
        {
            if (!valid)
                return {};
            const int totalMonths = y * 12 + (m - 1) + months;
            int ny = totalMonths / 12;
            int rem = totalMonths % 12;
            if (rem < 0)
            {
                rem += 12;
                --ny;
            }
            const int nm = rem + 1;
            int maxDay = 31;
            switch (nm)
            {
                case 4:
                case 6:
                case 9:
                case 11: maxDay = 30; break;
                case 2: maxDay = isLeapYear(ny) ? 29 : 28; break;
                default: break;
            }
            return Date(ny, nm, d > maxDay ? maxDay : d);
        }

        Date addYears(int years) const noexcept
        {
            if (!valid)
                return {};
            const int ny = y + years;
            return Date(ny, m, (m == 2 && d == 29 && !isLeapYear(ny)) ? 28 : d);
        }

        int64 daysTo(const Date& other) const noexcept
        {
            return (valid && other.valid) ? (civilToDays(other.y, other.m, other.d) - civilToDays(y, m, d)) : 0;
        }

        Date operator+(std::chrono::days amount) const noexcept
        {
            return addDays(amount.count());
        }

        Date operator-(std::chrono::days amount) const noexcept
        {
            return addDays(-amount.count());
        }

        Date& operator+=(std::chrono::days amount) noexcept
        {
            *this = addDays(amount.count());
            return *this;
        }

        Date& operator-=(std::chrono::days amount) noexcept
        {
            *this = addDays(-amount.count());
            return *this;
        }

        std::chrono::days operator-(const Date& other) const noexcept
        {
            return std::chrono::days(other.daysTo(*this));
        }

        DateTime startOfDay(TimeSpec spec = TimeSpec::LocalTime) const;
        DateTime endOfDay(TimeSpec spec = TimeSpec::LocalTime) const;
        DateTime startOfDay(const TimeZone& zone) const;
        DateTime endOfDay(const TimeZone& zone) const;

        String toString(DateFormat format = ISODate) const;
        String toString(StringView format) const;
        static Date fromString(StringView text, DateFormat format = ISODate);
        static Date fromString(StringView text, StringView format);
        static Date currentDate();
        bool isToday() const;

        bool operator==(const Date& o) const noexcept
        {
            return valid == o.valid && (!valid || (y == o.y && m == o.m && d == o.d));
        }

        bool operator!=(const Date& o) const noexcept
        {
            return !(*this == o);
        }

        bool operator<(const Date& o) const noexcept
        {
            return valid && o.valid && toJulianDay() < o.toJulianDay();
        }

        bool operator>(const Date& o) const noexcept
        {
            return o < *this;
        }

        bool operator<=(const Date& o) const noexcept
        {
            return *this == o || *this < o;
        }

        bool operator>=(const Date& o) const noexcept
        {
            return *this == o || *this > o;
        }

    private:
        static constexpr int64 civilToDays(int year, int month, int day) noexcept
        {
            int yr = year;
            const unsigned mo = static_cast<unsigned>(month);
            const unsigned dy = static_cast<unsigned>(day);
            yr -= (mo <= 2) ? 1 : 0;
            const int era = (yr >= 0 ? yr : yr - 399) / 400;
            const unsigned yoe = static_cast<unsigned>(yr - era * 400);
            const unsigned doy = (153u * (mo + (mo > 2 ? static_cast<unsigned>(-3) : 9u)) + 2u) / 5u + dy - 1u;
            const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
            return static_cast<int64>(era) * 146097 + static_cast<int64>(doe) - 719468;
        }

        static Date daysToCivil(int64 z) noexcept
        {
            z += 719468;
            const int64 era = (z >= 0 ? z : z - 146096) / 146097;
            const unsigned doe = static_cast<unsigned>(z - era * 146097);
            const unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
            const int64 yr = static_cast<int64>(yoe) + era * 400;
            const unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
            const unsigned mp = (5u * doy + 2u) / 153u;
            const unsigned dy = doy - (153u * mp + 2u) / 5u + 1u;
            const unsigned mo = mp + (mp < 10u ? 3u : static_cast<unsigned>(-9));
            return Date(static_cast<int>(yr + (mo <= 2u ? 1 : 0)), static_cast<int>(mo), static_cast<int>(dy));
        }

        int y = 0, m = 0, d = 0;
        bool valid = false;
    };

    /// @brief Wall-clock time of day (hours, minutes, seconds, milliseconds).
    ///
    /// @code
    /// Time t(14, 30, 0);
    /// println("{}", t.addSecs(90).toString());
    /// @endcode
    class Time
    {
    public:
        using DateFormat = Kite::DateFormat;
        static constexpr DateFormat TextDate = DateFormat::TextDate;
        static constexpr DateFormat ISODate = DateFormat::ISODate;
        static constexpr DateFormat RFC2822Date = DateFormat::RFC2822Date;
        static constexpr DateFormat ISODateWithMs = DateFormat::ISODateWithMs;

        Time() = default;

        Time(int h, int m, int s = 0, int ms = 0) noexcept
        {
            setHMS(h, m, s, ms);
        }

        bool isNull() const noexcept
        {
            return !valid;
        }

        bool isValid() const noexcept
        {
            return valid;
        }

        static constexpr bool isValid(int h, int m, int s, int ms = 0) noexcept
        {
            return h >= 0 && h <= 23 && m >= 0 && m <= 59 && s >= 0 && s <= 59 && ms >= 0 && ms <= 999;
        }

        bool setHMS(int h, int m, int s, int ms = 0) noexcept
        {
            if (!isValid(h, m, s, ms))
            {
                valid = false;
                hr = mn = sc = msc = 0;
                return false;
            }
            hr = h;
            mn = m;
            sc = s;
            msc = ms;
            valid = true;
            return true;
        }

        int hour() const noexcept
        {
            return valid ? hr : -1;
        }

        int minute() const noexcept
        {
            return valid ? mn : -1;
        }

        int second() const noexcept
        {
            return valid ? sc : -1;
        }

        int msec() const noexcept
        {
            return valid ? msc : -1;
        }

        int msecsSinceStartOfDay() const noexcept
        {
            return valid ? (((hr * 60 + mn) * 60 + sc) * 1000 + msc) : 0;
        }

        static Time fromMSecsSinceStartOfDay(int msecs) noexcept
        {
            if (msecs < 0 || msecs >= 86400000)
                return {};
            const int h = msecs / 3600000;
            msecs %= 3600000;
            const int m = msecs / 60000;
            msecs %= 60000;
            return Time(h, m, msecs / 1000, msecs % 1000);
        }

        Time addSecs(int secs) const noexcept
        {
            return addMSecs(static_cast<int64>(secs) * 1000);
        }

        Time addMSecs(int64 ms) const noexcept
        {
            if (!valid)
                return {};
            int64 total = (static_cast<int64>(msecsSinceStartOfDay()) + ms) % 86400000LL;
            if (total < 0)
                total += 86400000LL;
            return fromMSecsSinceStartOfDay(static_cast<int>(total));
        }

        int secsTo(const Time& other) const noexcept
        {
            return (valid && other.valid) ? ((other.msecsSinceStartOfDay() / 1000) - (msecsSinceStartOfDay() / 1000))
                                          : 0;
        }

        int msecsTo(const Time& other) const noexcept
        {
            return (valid && other.valid) ? (other.msecsSinceStartOfDay() - msecsSinceStartOfDay()) : 0;
        }

        template <typename Rep, typename Period>
        Time operator+(std::chrono::duration<Rep, Period> amount) const noexcept
        {
            return addMSecs(static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(amount).count()));
        }

        template <typename Rep, typename Period>
        Time operator-(std::chrono::duration<Rep, Period> amount) const noexcept
        {
            return addMSecs(static_cast<int>(-std::chrono::duration_cast<std::chrono::milliseconds>(amount).count()));
        }

        template <typename Rep, typename Period> Time& operator+=(std::chrono::duration<Rep, Period> amount) noexcept
        {
            *this = *this + amount;
            return *this;
        }

        template <typename Rep, typename Period> Time& operator-=(std::chrono::duration<Rep, Period> amount) noexcept
        {
            *this = *this - amount;
            return *this;
        }

        std::chrono::milliseconds operator-(const Time& other) const noexcept
        {
            return std::chrono::milliseconds(other.msecsTo(*this));
        }

        template <typename Unit> Unit durationTo(const Time& other) const noexcept
        {
            return (valid && other.valid) ? std::chrono::duration_cast<Unit>(std::chrono::milliseconds(msecsTo(other)))
                                          : Unit{};
        }

        void start() noexcept
        {
            timerStart = std::chrono::steady_clock::now();
            timerRunning = true;
        }

        int elapsed() const noexcept
        {
            if (!timerRunning)
                return 0;
            const auto diff = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - timerStart
            );
            return static_cast<int>(diff.count());
        }

        int restart() noexcept
        {
            const auto nowTp = std::chrono::steady_clock::now();
            const int ms = timerRunning
                               ? static_cast<int>(
                                     std::chrono::duration_cast<std::chrono::milliseconds>(nowTp - timerStart).count()
                                 )
                               : 0;
            timerStart = nowTp;
            timerRunning = true;
            return ms;
        }

        String toString(DateFormat format = ISODate) const;
        String toString(StringView format) const;
        static Time fromString(StringView text, DateFormat format = ISODate);
        static Time fromString(StringView text, StringView format);
        static Time currentTime();

        bool operator==(const Time& o) const noexcept
        {
            return valid == o.valid && (!valid || msecsSinceStartOfDay() == o.msecsSinceStartOfDay());
        }

        bool operator!=(const Time& o) const noexcept
        {
            return !(*this == o);
        }

        bool operator<(const Time& o) const noexcept
        {
            return valid && o.valid && msecsSinceStartOfDay() < o.msecsSinceStartOfDay();
        }

        bool operator>(const Time& o) const noexcept
        {
            return o < *this;
        }

        bool operator<=(const Time& o) const noexcept
        {
            return *this == o || *this < o;
        }

        bool operator>=(const Time& o) const noexcept
        {
            return *this == o || *this > o;
        }

    private:
        int hr = 0, mn = 0, sc = 0, msc = 0;
        bool valid = false;
        std::chrono::steady_clock::time_point timerStart{};
        bool timerRunning = false;
    };

    /// @brief Timezone-aware date and time value supporting ISO 8601, RFC 2822, and custom formats.
    ///
    /// @code
    /// DateTime now = DateTime::nowUtc();
    /// println("ISO: {}", now.toIsoString());
    /// @endcode
    class DateTime
    {
    public:
        using Clock = std::chrono::system_clock;
        using TimePoint = Clock::time_point;
        using Seconds = std::chrono::seconds;
        using Minutes = std::chrono::minutes;
        using Hours = std::chrono::hours;
        using Days = std::chrono::duration<long long, std::ratio<86400>>;

        using DateFormat = Kite::DateFormat;
        static constexpr DateFormat TextDate = DateFormat::TextDate;
        static constexpr DateFormat ISODate = DateFormat::ISODate;
        static constexpr DateFormat RFC2822Date = DateFormat::RFC2822Date;
        static constexpr DateFormat ISODateWithMs = DateFormat::ISODateWithMs;

        using TimeSpec = Kite::TimeSpec;
        static constexpr TimeSpec LocalTime = TimeSpec::LocalTime;
        static constexpr TimeSpec UTC = TimeSpec::UTC;
        static constexpr TimeSpec OffsetFromUTC = TimeSpec::OffsetFromUTC;
        static constexpr TimeSpec TimeZoneSpec = TimeSpec::TimeZone;

        DateTime() = default;

        explicit DateTime(TimePoint value, TimeSpec spec = LocalTime, int offsetSeconds = 0)
            : value(value), valid(true), spec(spec), utcOffsetSecs(spec == OffsetFromUTC ? offsetSeconds : 0)
        {
        }

        DateTime(TimePoint value, const TimeZone& zone)
        {
            if (!zone.isValid())
                return;
            this->value = value;
            valid = true;
            applyZoneMeta(zone);
        }

        DateTime(const Date& date, const Time& time, const TimeZone& zone)
        {
            if (!date.isValid() || !time.isValid() || !zone.isValid())
                return;
            const DateTime approxUtc = fromUtcComponents(
                date.year(), date.month(), date.day(), time.hour(), time.minute(), time.second(), time.msec()
            );
            if (!approxUtc.isValid())
                return;
            const int64 approxEpoch = approxUtc.toUnixTimestamp();
            const int off1 = zone.offsetFromUtcAtEpoch(approxEpoch);
            const int off2 = zone.offsetFromUtcAtEpoch(approxEpoch - off1);
            this->value = approxUtc.value - std::chrono::seconds(off2);
            valid = true;
            applyZoneMeta(zone);
        }

        DateTime(const Date& date, const Time& time, TimeSpec spec = LocalTime, int offsetSeconds = 0)
        {
            if (!date.isValid() || !time.isValid())
                return;
            if (spec == UTC)
            {
                *this = fromUtcComponents(
                    date.year(), date.month(), date.day(), time.hour(), time.minute(), time.second(), time.msec()
                );
            }
            else if (spec == OffsetFromUTC)
            {
                const DateTime utcBase = fromUtcComponents(
                    date.year(), date.month(), date.day(), time.hour(), time.minute(), time.second(), time.msec()
                );
                if (utcBase.isValid())
                    *this = DateTime(utcBase.value - std::chrono::seconds(offsetSeconds), OffsetFromUTC, offsetSeconds);
            }
            else
            {
                *this = fromComponents(
                    date.year(), date.month(), date.day(), time.hour(), time.minute(), time.second(), time.msec()
                );
            }
        }

        static DateTime now()
        {
            return DateTime(Clock::now(), LocalTime, 0);
        }

        static DateTime nowUtc()
        {
            return DateTime(Clock::now(), UTC, 0);
        }

        static DateTime currentDateTime()
        {
            return now();
        }

        static DateTime currentDateTimeUtc()
        {
            return nowUtc();
        }

        static String isoString(bool withMs = false)
        {
            return nowUtc().toString(withMs ? ISODateWithMs : ISODate);
        }

        static String localIsoString(bool withMs = false)
        {
            return now().toString(withMs ? ISODateWithMs : ISODate);
        }

        static String sqlTimestamp(bool withMs = false)
        {
            return nowUtc().toUtcString(withMs ? "yyyy-MM-dd HH:mm:ss.zzz" : "yyyy-MM-dd HH:mm:ss");
        }

        TimeSpec timeSpec() const noexcept
        {
            return spec;
        }

        TimeZone timeZone() const
        {
            if (!valid)
                return {};
            if (spec == UTC)
                return TimeZone::utc();
            if (spec == OffsetFromUTC)
                return TimeZone::fromSecondsAheadOfUtc(utcOffsetSecs);
            if (spec == TimeZoneSpec && zoneObj.isValid())
                return zoneObj;
            return TimeZone::systemTimeZone();
        }

        int offsetFromUtc() const noexcept
        {
            if (!valid)
                return 0;
            if (spec == UTC)
                return 0;
            if (spec == OffsetFromUTC)
                return utcOffsetSecs;
            if (spec == TimeZoneSpec && zoneObj.isValid())
                return zoneObj.offsetFromUtcAtEpoch(toUnixTimestamp());
            std::tm localTm{};
            std::tm utcTm{};
            if (!toLocalTm(localTm) || !toUtcTm(utcTm))
                return 0;
            const int64 localSecs = civilToDays(localTm.tm_year + 1900, localTm.tm_mon + 1, localTm.tm_mday) * 86400 +
                                    localTm.tm_hour * 3600 + localTm.tm_min * 60 + localTm.tm_sec;
            const int64 utcSecs = civilToDays(utcTm.tm_year + 1900, utcTm.tm_mon + 1, utcTm.tm_mday) * 86400 +
                                  utcTm.tm_hour * 3600 + utcTm.tm_min * 60 + utcTm.tm_sec;
            return static_cast<int>(localSecs - utcSecs);
        }

        DateTime toUTC() const noexcept
        {
            if (!valid)
                return {};
            return DateTime(value, UTC, 0);
        }

        DateTime toLocalTime() const noexcept
        {
            if (!valid)
                return {};
            return DateTime(value, LocalTime, 0);
        }

        DateTime toOffsetFromUtc(int offsetSeconds) const noexcept
        {
            if (!valid)
                return {};
            return DateTime(value, OffsetFromUTC, offsetSeconds);
        }

        DateTime toTimeZone(const TimeZone& zone) const
        {
            if (!valid || !zone.isValid())
                return {};
            return DateTime(value, zone);
        }

        void setTimeZone(const TimeZone& zone)
        {
            if (!valid || !zone.isValid())
            {
                valid = false;
                return;
            }
            const Date d = date();
            const Time t = time();
            *this = DateTime(d, t, zone);
        }

        void setTimeSpec(TimeSpec newSpec) noexcept
        {
            if (!valid)
                return;
            const int targetOffset = (newSpec == OffsetFromUTC) ? utcOffsetSecs : 0;
            if (spec == newSpec && utcOffsetSecs == targetOffset)
                return;

            std::tm tm{};
            if (!toSpecTm(tm))
                return;

            const int yr = tm.tm_year + 1900;
            const int mo = tm.tm_mon + 1;
            const int dy = tm.tm_mday;
            const int hr = tm.tm_hour;
            const int mn = tm.tm_min;
            const int sc = tm.tm_sec;
            const int ms = msec();
            const auto subMs = value - std::chrono::floor<std::chrono::milliseconds>(value);

            if (newSpec == UTC)
            {
                const DateTime rebuilt = fromUtcComponents(yr, mo, dy, hr, mn, sc, ms);
                if (rebuilt.isValid())
                {
                    value = rebuilt.value + subMs;
                    spec = UTC;
                    utcOffsetSecs = 0;
                }
            }
            else if (newSpec == OffsetFromUTC)
            {
                const DateTime utcBase = fromUtcComponents(yr, mo, dy, hr, mn, sc, ms);
                if (utcBase.isValid())
                {
                    value = utcBase.value + subMs - std::chrono::seconds(targetOffset);
                    spec = OffsetFromUTC;
                    utcOffsetSecs = targetOffset;
                }
            }
            else
            {
                const DateTime rebuilt = fromComponents(yr, mo, dy, hr, mn, sc, ms);
                if (rebuilt.isValid())
                {
                    value = rebuilt.value + subMs;
                    spec = LocalTime;
                    utcOffsetSecs = 0;
                }
            }
        }

        void setOffsetFromUtc(int offsetSeconds) noexcept
        {
            if (!valid)
                return;
            utcOffsetSecs = offsetSeconds;
            setTimeSpec(OffsetFromUTC);
        }

        static DateTime fromString(StringView text, DateFormat format)
        {
            if (text.isEmpty())
                return {};
            switch (format)
            {
                case ISODate:
                case ISODateWithMs: return fromIsoString(text);
                case TextDate: return parseQtFormat(text, "ddd MMM d HH:mm:ss yyyy");
                case RFC2822Date: return parseRfc2822(text);
                default: return {};
            }
        }

        static DateTime fromString(StringView text, StringView format = "%Y-%m-%d %H:%M:%S")
        {
            if (format.isEmpty() || text.isEmpty())
                return {};

            if (format.indexOf('%') == StringView::npos)
                return parseQtFormat(text, format);

            String fmtStr(format);
            String normalizedText(text);

            // MSVC std::get_time("%y") rejects 2-digit years in C locale — expand %y -> %Y before parsing.
            if (fmtStr.contains("%y"))
            {
                String expandedFmt;
                String expandedText;
                sizetype fi = 0;
                sizetype ti = 0;
                while (fi < fmtStr.size())
                {
                    if (fmtStr[fi] == '%' && fi + 1 < fmtStr.size() && fmtStr[fi + 1] == '%')
                    {
                        expandedFmt.append("%%");
                        if (ti < normalizedText.size() && normalizedText[ti] == '%')
                        {
                            expandedText.append('%');
                            ++ti;
                        }
                        fi += 2;
                    }
                    else if (fmtStr[fi] == '%' && fi + 1 < fmtStr.size() && fmtStr[fi + 1] == 'y')
                    {
                        expandedFmt.append("%Y");
                        if (ti + 1 < normalizedText.size() && normalizedText[ti] >= '0' && normalizedText[ti] <= '9' &&
                            normalizedText[ti + 1] >= '0' && normalizedText[ti + 1] <= '9')
                        {
                            const int yy = (normalizedText[ti] - '0') * 10 + (normalizedText[ti + 1] - '0');
                            expandedText.append((yy <= 69) ? "20" : "19");
                            expandedText.append(normalizedText[ti]);
                            expandedText.append(normalizedText[ti + 1]);
                            ti += 2;
                        }
                        fi += 2;
                    }
                    else if (fmtStr[fi] == '%' && fi + 1 < fmtStr.size())
                    {
                        const char spec = fmtStr[fi + 1];
                        expandedFmt.append('%');
                        expandedFmt.append(spec);
                        fi += 2;
                        if (spec == 'a' || spec == 'A' || spec == 'b' || spec == 'B')
                        {
                            while (ti < normalizedText.size() &&
                                   ((normalizedText[ti] >= 'A' && normalizedText[ti] <= 'Z') ||
                                    (normalizedText[ti] >= 'a' && normalizedText[ti] <= 'z')))
                            {
                                expandedText.append(normalizedText[ti]);
                                ++ti;
                            }
                        }
                        else if (spec == 'd' || spec == 'm' || spec == 'H' || spec == 'I' || spec == 'M' || spec == 'S')
                        {
                            int digits = 0;
                            while (ti < normalizedText.size() && digits < 2 && normalizedText[ti] >= '0' &&
                                   normalizedText[ti] <= '9')
                            {
                                expandedText.append(normalizedText[ti]);
                                ++ti;
                                ++digits;
                            }
                        }
                        else if (spec == 'Y')
                        {
                            int digits = 0;
                            while (ti < normalizedText.size() && digits < 4 && normalizedText[ti] >= '0' &&
                                   normalizedText[ti] <= '9')
                            {
                                expandedText.append(normalizedText[ti]);
                                ++ti;
                                ++digits;
                            }
                        }
                    }
                    else
                    {
                        expandedFmt.append(fmtStr[fi]);
                        if (ti < normalizedText.size())
                        {
                            expandedText.append(normalizedText[ti]);
                            ++ti;
                        }
                        ++fi;
                    }
                }
                while (ti < normalizedText.size())
                {
                    expandedText.append(normalizedText[ti]);
                    ++ti;
                }
                fmtStr = std::move(expandedFmt);
                normalizedText = std::move(expandedText);
            }

            std::tm tm{};
            tm.tm_isdst = -1;

            std::istringstream stream{normalizedText.toStdString()};
            stream >> std::get_time(&tm, fmtStr.c_str());

            if (stream.fail())
                return {};

            stream >> std::ws;

            if (!stream.eof())
                return {};

            const std::tm requested = tm;
            const std::time_t timestamp = std::mktime(&tm);

            std::tm normalized{};

#ifdef _WIN32
            if (localtime_s(&normalized, &timestamp) != 0)
                return {};
#else
            if (localtime_r(&timestamp, &normalized) == nullptr)
                return {};
#endif

            if (normalized.tm_year != requested.tm_year || normalized.tm_mon != requested.tm_mon ||
                normalized.tm_mday != requested.tm_mday || normalized.tm_hour != requested.tm_hour ||
                normalized.tm_min != requested.tm_min || normalized.tm_sec != requested.tm_sec)
            {
                return {};
            }

            return DateTime(Clock::from_time_t(timestamp), LocalTime, 0);
        }

        static DateTime fromString(StringView text, std::nullptr_t) noexcept
        {
            (void)text;
            return {};
        }

        static DateTime
        fromComponents(int year, int month, int day, int hour = 0, int minute = 0, int second = 0, int msec = 0)
        {
            if (msec < 0 || msec > 999)
                return {};

            std::tm tm{};
            tm.tm_year = year - 1900;
            tm.tm_mon = month - 1;
            tm.tm_mday = day;
            tm.tm_hour = hour;
            tm.tm_min = minute;
            tm.tm_sec = second;
            tm.tm_isdst = -1;

            const std::tm requested = tm;
            const std::time_t timestamp = std::mktime(&tm);

            std::tm normalized{};
#ifdef _WIN32
            if (localtime_s(&normalized, &timestamp) != 0)
                return {};
#else
            if (localtime_r(&timestamp, &normalized) == nullptr)
                return {};
#endif

            if (normalized.tm_year != requested.tm_year || normalized.tm_mon != requested.tm_mon ||
                normalized.tm_mday != requested.tm_mday || normalized.tm_hour != requested.tm_hour ||
                normalized.tm_min != requested.tm_min || normalized.tm_sec != requested.tm_sec)
            {
                return {};
            }

            const auto tp = Clock::from_time_t(timestamp) + std::chrono::milliseconds(msec);
            return DateTime(tp, LocalTime, 0);
        }

        static DateTime
        fromUtcComponents(int year, int month, int day, int hour = 0, int minute = 0, int second = 0, int msec = 0)
        {
            if (!isValidDate(year, month, day) || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 ||
                second > 60 || msec < 0 || msec > 999)
            {
                return {};
            }

            const int64 daysSinceEpoch = civilToDays(year, month, day);
            const int64 totalSecs = daysSinceEpoch * 86400 + static_cast<int64>(hour) * 3600 +
                                    static_cast<int64>(minute) * 60 + static_cast<int64>(second);

            const int64 totalMs = totalSecs * 1000 + msec;
            return DateTime(TimePoint(std::chrono::milliseconds(totalMs)), UTC, 0);
        }

        static DateTime fromUnixTimestamp(int64 seconds)
        {
            return DateTime(Clock::from_time_t(static_cast<std::time_t>(seconds)), UTC, 0);
        }

        static DateTime fromSecsSinceEpoch(int64 seconds, TimeSpec spec = LocalTime, int offsetSeconds = 0)
        {
            return DateTime(Clock::from_time_t(static_cast<std::time_t>(seconds)), spec, offsetSeconds);
        }

        static DateTime fromTime_t(int64 seconds, TimeSpec spec = LocalTime, int offsetSeconds = 0)
        {
            return fromSecsSinceEpoch(seconds, spec, offsetSeconds);
        }

        uint32 toTime_t() const noexcept
        {
            if (!valid)
                return static_cast<uint32>(-1);
            const int64 secs = toUnixTimestamp();
            if (secs < 0 || secs > 0xFFFFFFFFLL)
                return static_cast<uint32>(-1);
            return static_cast<uint32>(secs);
        }

        int64 toUnixTimestamp() const noexcept
        {
            if (!valid)
                return 0;

            return static_cast<int64>(floorTimeT());
        }

        int64 toSecsSinceEpoch() const noexcept
        {
            return toUnixTimestamp();
        }

        static DateTime fromMSecsSinceEpoch(int64 msecs, TimeSpec spec = LocalTime, int offsetSeconds = 0)
        {
            return DateTime(TimePoint(std::chrono::milliseconds(msecs)), spec, offsetSeconds);
        }

        int64 toMSecsSinceEpoch() const noexcept
        {
            if (!valid)
                return 0;

            return std::chrono::duration_cast<std::chrono::milliseconds>(value.time_since_epoch()).count();
        }

        String toIsoString() const
        {
            return toString(ISODate);
        }

        static DateTime fromIsoString(StringView text)
        {
            text = text.trimmed();
            if (text.size() < 10)
                return {};

            int year = 0, month = 0, day = 0;
            if (!parseFixedDigits(text.sliced(0, 4), year) || text.at(4) != '-' ||
                !parseFixedDigits(text.sliced(5, 2), month) || text.at(7) != '-' ||
                !parseFixedDigits(text.sliced(8, 2), day))
            {
                return {};
            }
            if (!isValidDate(year, month, day))
                return {};

            if (text.size() == 10)
                return fromComponents(year, month, day, 0, 0, 0, 0);

            const char sep = text.at(10);
            if (sep != 'T' && sep != 't' && sep != ' ')
                return {};

            if (text.size() < 16)
                return {};

            int hour = 0, minute = 0, second = 0, msec = 0;
            if (!parseFixedDigits(text.sliced(11, 2), hour) || text.at(13) != ':' ||
                !parseFixedDigits(text.sliced(14, 2), minute))
            {
                return {};
            }

            std::size_t pos = 16;
            if (pos < text.size() && text.at(pos) == ':')
            {
                if (pos + 3 > text.size() || !parseFixedDigits(text.sliced(pos + 1, 2), second))
                    return {};
                pos += 3;

                if (pos < text.size() && (text.at(pos) == '.' || text.at(pos) == ','))
                {
                    ++pos;
                    const std::size_t fracStart = pos;
                    while (pos < text.size() && text.at(pos) >= '0' && text.at(pos) <= '9')
                        ++pos;
                    const std::size_t fracLen = pos - fracStart;
                    if (fracLen == 0)
                        return {};
                    int scale = 100;
                    for (std::size_t i = 0; i < fracLen && scale > 0; ++i)
                    {
                        msec += (text.at(fracStart + i) - '0') * scale;
                        scale /= 10;
                    }
                }
            }

            if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 60)
                return {};

            if (pos == text.size())
                return fromComponents(year, month, day, hour, minute, second, msec);

            const char tzChar = text.at(pos);
            if (tzChar == 'Z' || tzChar == 'z')
            {
                if (pos + 1 != text.size())
                    return {};
                return fromUtcComponents(year, month, day, hour, minute, second, msec);
            }

            if (tzChar == '+' || tzChar == '-')
            {
                const int sign = (tzChar == '-') ? -1 : 1;
                ++pos;
                const StringView tzRest = text.sliced(pos);
                int offH = 0, offM = 0;
                if (tzRest.size() == 2)
                {
                    if (!parseFixedDigits(tzRest, offH))
                        return {};
                }
                else if (tzRest.size() == 4)
                {
                    if (!parseFixedDigits(tzRest.sliced(0, 2), offH) || !parseFixedDigits(tzRest.sliced(2, 2), offM))
                        return {};
                }
                else if (tzRest.size() == 5 && tzRest.at(2) == ':')
                {
                    if (!parseFixedDigits(tzRest.sliced(0, 2), offH) || !parseFixedDigits(tzRest.sliced(3, 2), offM))
                        return {};
                }
                else
                {
                    return {};
                }

                if (offH < 0 || offH > 23 || offM < 0 || offM > 59)
                    return {};

                const int offsetSecs = sign * (offH * 3600 + offM * 60);
                const DateTime utcBase = fromUtcComponents(year, month, day, hour, minute, second, msec);
                if (!utcBase.isValid())
                    return {};
                return DateTime(utcBase.value - std::chrono::seconds(offsetSecs), OffsetFromUTC, offsetSecs);
            }

            return {};
        }

        int year() const noexcept
        {
            std::tm tm{};
            return toSpecTm(tm) ? (tm.tm_year + 1900) : 0;
        }

        int month() const noexcept
        {
            std::tm tm{};
            return toSpecTm(tm) ? (tm.tm_mon + 1) : 0;
        }

        int day() const noexcept
        {
            std::tm tm{};
            return toSpecTm(tm) ? tm.tm_mday : 0;
        }

        int hour() const noexcept
        {
            std::tm tm{};
            return toSpecTm(tm) ? tm.tm_hour : 0;
        }

        int minute() const noexcept
        {
            std::tm tm{};
            return toSpecTm(tm) ? tm.tm_min : 0;
        }

        int second() const noexcept
        {
            std::tm tm{};
            return toSpecTm(tm) ? tm.tm_sec : 0;
        }

        int msec() const noexcept
        {
            if (!valid)
                return 0;
            int64 rem = toMSecsSinceEpoch() % 1000;
            if (rem < 0)
                rem += 1000;
            return static_cast<int>(rem);
        }

        int dayOfWeek() const noexcept
        {
            std::tm tm{};
            if (!toSpecTm(tm))
                return 0;
            return tm.tm_wday == 0 ? 7 : tm.tm_wday;
        }

        int dayOfYear() const noexcept
        {
            std::tm tm{};
            return toSpecTm(tm) ? (tm.tm_yday + 1) : 0;
        }

        Date date() const noexcept
        {
            if (!valid)
                return {};
            return Date(year(), month(), day());
        }

        Time time() const noexcept
        {
            if (!valid)
                return {};
            return Time(hour(), minute(), second(), msec());
        }

        void setDate(const Date& newDate)
        {
            if (!newDate.isValid())
            {
                valid = false;
                return;
            }
            const Time curTime = valid ? time() : Time(0, 0, 0, 0);
            *this = DateTime(newDate, curTime, spec, utcOffsetSecs);
        }

        void setTime(const Time& newTime)
        {
            if (!newTime.isValid() || !valid)
            {
                valid = false;
                return;
            }
            *this = DateTime(date(), newTime, spec, utcOffsetSecs);
        }

        bool isNull() const noexcept
        {
            return !valid;
        }

        bool isValid() const noexcept
        {
            return valid;
        }

        bool isToday() const;

        void setTime(TimePoint time) noexcept
        {
            value = time;
            valid = true;
        }

        TimePoint toTimePoint() const noexcept
        {
            return value;
        }

        String toString(DateFormat format) const
        {
            if (!valid)
                return {};
            switch (format)
            {
                case TextDate: return formatQtPattern("ddd MMM d HH:mm:ss yyyy");
                case ISODate:
                {
                    String s = formatQtPattern("yyyy-MM-dd'T'HH:mm:ss");
                    appendIsoZoneSuffix(s);
                    return s;
                }
                case ISODateWithMs:
                {
                    String s = formatQtPattern("yyyy-MM-dd'T'HH:mm:ss.zzz");
                    appendIsoZoneSuffix(s);
                    return s;
                }
                case RFC2822Date:
                {
                    String s = formatQtPattern("dd MMM yyyy HH:mm:ss ");
                    const int off = offsetFromUtc();
                    const char sign = (off < 0) ? '-' : '+';
                    const int absOff = (off < 0) ? -off : off;
                    s.append(sign);
                    append2Digits(s, absOff / 3600);
                    append2Digits(s, (absOff % 3600) / 60);
                    return s;
                }
                default: return {};
            }
        }

        String toString(StringView format = "%Y-%m-%d %H:%M:%S") const
        {
            if (!valid || format.isEmpty())
                return {};
            if (format.indexOf('%') == StringView::npos)
                return formatQtPattern(format);

            const String fmtStr(format);
            std::tm tm{};
            if (!toSpecTm(tm))
                return {};
            Array<char, 128> buf{};
            const std::size_t written = std::strftime(buf.data(), buf.size(), fmtStr.c_str(), &tm);
            return (written > 0) ? String(buf.data(), static_cast<sizetype>(written)) : String();
        }

        String toString(const char* format) const
        {
            return format ? toString(StringView(format)) : String();
        }

        String toUtcString(StringView format = "%Y-%m-%d %H:%M:%S") const
        {
            if (!valid || format.isEmpty())
                return {};
            if (format.indexOf('%') == StringView::npos)
                return toUTC().formatQtPattern(format);

            const String fmtStr(format);
            std::tm tm{};
            if (!toUtcTm(tm))
                return {};
            Array<char, 128> buf{};
            const std::size_t written = std::strftime(buf.data(), buf.size(), fmtStr.c_str(), &tm);
            return (written > 0) ? String(buf.data(), static_cast<sizetype>(written)) : String();
        }

        DateTime addMSecs(int64 msecs) const
        {
            return valid ? DateTime(value + std::chrono::milliseconds(msecs), spec, utcOffsetSecs) : DateTime();
        }

        DateTime addSecs(int64 secs) const
        {
            return valid ? DateTime(value + std::chrono::seconds(secs), spec, utcOffsetSecs) : DateTime();
        }

        DateTime addDays(int64 days) const
        {
            return valid ? shiftedBy(Days(days)) : DateTime();
        }

        DateTime addMonths(int months) const
        {
            if (!valid)
                return {};
            const Date shiftedDate = date().addMonths(months);
            if (!shiftedDate.isValid())
                return {};
            const Time curTime = time();
            const auto subMs = value - std::chrono::floor<std::chrono::milliseconds>(value);
            DateTime rebuilt = (spec == TimeZoneSpec && zoneObj.isValid())
                                   ? DateTime(shiftedDate, curTime, zoneObj)
                                   : DateTime(shiftedDate, curTime, spec, utcOffsetSecs);
            if (!rebuilt.isValid() && spec == LocalTime)
                rebuilt = DateTime(shiftedDate, curTime.addSecs(3600), LocalTime, 0);
            if (!rebuilt.isValid())
                return {};
            rebuilt.value += subMs;
            return rebuilt;
        }

        DateTime addYears(int years) const
        {
            if (!valid)
                return {};
            const Date shiftedDate = date().addYears(years);
            if (!shiftedDate.isValid())
                return {};
            const Time curTime = time();
            const auto subMs = value - std::chrono::floor<std::chrono::milliseconds>(value);
            DateTime rebuilt = (spec == TimeZoneSpec && zoneObj.isValid())
                                   ? DateTime(shiftedDate, curTime, zoneObj)
                                   : DateTime(shiftedDate, curTime, spec, utcOffsetSecs);
            if (!rebuilt.isValid() && spec == LocalTime)
                rebuilt = DateTime(shiftedDate, curTime.addSecs(3600), LocalTime, 0);
            if (!rebuilt.isValid())
                return {};
            rebuilt.value += subMs;
            return rebuilt;
        }

        DateTime startOfDay() const
        {
            if (!valid)
                return {};
            if (spec == TimeZoneSpec && zoneObj.isValid())
                return DateTime(date(), Time(0, 0, 0, 0), zoneObj);
            return DateTime(date(), Time(0, 0, 0, 0), spec, utcOffsetSecs);
        }

        DateTime endOfDay() const
        {
            if (!valid)
                return {};
            if (spec == TimeZoneSpec && zoneObj.isValid())
                return DateTime(date(), Time(23, 59, 59, 999), zoneObj);
            return DateTime(date(), Time(23, 59, 59, 999), spec, utcOffsetSecs);
        }

        bool isDaylightTime() const noexcept
        {
            return valid ? timeZone().isDaylightTime(*this) : false;
        }

        String abbreviation() const
        {
            return valid ? timeZone().abbreviation(*this) : String();
        }

        String timeZoneAbbreviation() const
        {
            return abbreviation();
        }

        DateTime addSeconds(std::chrono::seconds amount) const
        {
            return valid ? DateTime(value + amount, spec, utcOffsetSecs) : DateTime();
        }

        DateTime addMinutes(std::chrono::minutes amount) const
        {
            return valid ? DateTime(value + amount, spec, utcOffsetSecs) : DateTime();
        }

        DateTime addHours(std::chrono::hours amount) const
        {
            return valid ? DateTime(value + amount, spec, utcOffsetSecs) : DateTime();
        }

        DateTime addMilliseconds(std::chrono::milliseconds amount) const
        {
            return shiftedBy(amount);
        }

        DateTime addDays(Days amount) const
        {
            return shiftedBy(amount);
        }

        template <typename Rep, typename Period> DateTime operator+(std::chrono::duration<Rep, Period> amount) const
        {
            return shiftedBy(std::chrono::duration_cast<TimePoint::duration>(amount));
        }

        template <typename Rep, typename Period> DateTime operator-(std::chrono::duration<Rep, Period> amount) const
        {
            return shiftedBy(-std::chrono::duration_cast<TimePoint::duration>(amount));
        }

        template <typename Rep, typename Period> DateTime& operator+=(std::chrono::duration<Rep, Period> amount)
        {
            *this = *this + amount;
            return *this;
        }

        template <typename Rep, typename Period> DateTime& operator-=(std::chrono::duration<Rep, Period> amount)
        {
            *this = *this - amount;
            return *this;
        }

        std::chrono::milliseconds operator-(const DateTime& other) const noexcept
        {
            return (valid && other.valid) ? std::chrono::duration_cast<std::chrono::milliseconds>(value - other.value)
                                          : std::chrono::milliseconds{};
        }

        std::chrono::milliseconds millisecondsTo(const DateTime& other) const noexcept
        {
            return (valid && other.valid) ? std::chrono::duration_cast<std::chrono::milliseconds>(other.value - value)
                                          : std::chrono::milliseconds{};
        }

        int64 msecsTo(const DateTime& other) const noexcept
        {
            return millisecondsTo(other).count();
        }

        int64 secsTo(const DateTime& other) const noexcept
        {
            return secondsTo(other).count();
        }

        std::chrono::seconds secondsTo(const DateTime& other) const noexcept
        {
            return (valid && other.valid) ? std::chrono::duration_cast<std::chrono::seconds>(other.value - value)
                                          : std::chrono::seconds{};
        }

        std::chrono::minutes minutesTo(const DateTime& other) const noexcept
        {
            return std::chrono::duration_cast<std::chrono::minutes>(secondsTo(other));
        }

        std::chrono::hours hoursTo(const DateTime& other) const noexcept
        {
            return std::chrono::duration_cast<std::chrono::hours>(secondsTo(other));
        }

        template <typename Unit> Unit durationTo(const DateTime& other) const noexcept
        {
            return (valid && other.valid) ? std::chrono::duration_cast<Unit>(other.value - value) : Unit{};
        }

        int64 daysTo(const DateTime& other) const
        {
            if (!valid || !other.valid)
                return 0;
            DateTime otherInSpec = other;
            if (spec == UTC)
                otherInSpec = other.toUTC();
            else if (spec == OffsetFromUTC)
                otherInSpec = other.toOffsetFromUtc(utcOffsetSecs);
            else if (spec == TimeZoneSpec && zoneObj.isValid())
                otherInSpec = other.toTimeZone(zoneObj);
            else
                otherInSpec = other.toLocalTime();
            return date().daysTo(otherInSpec.date());
        }

        bool operator==(const DateTime& other) const noexcept
        {
            return valid == other.valid && (!valid || value == other.value);
        }

        bool operator!=(const DateTime& other) const noexcept
        {
            return !(*this == other);
        }

        bool operator<(const DateTime& other) const noexcept
        {
            return valid && other.valid && value < other.value;
        }

        bool operator>(const DateTime& other) const noexcept
        {
            return other < *this;
        }

        bool operator<=(const DateTime& other) const noexcept
        {
            return *this == other || *this < other;
        }

        bool operator>=(const DateTime& other) const noexcept
        {
            return *this == other || *this > other;
        }

    private:
        static constexpr bool isLeapYear(int y) noexcept
        {
            return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
        }

        static constexpr int daysInMonth(int y, int m) noexcept
        {
            switch (m)
            {
                case 1:
                case 3:
                case 5:
                case 7:
                case 8:
                case 10:
                case 12: return 31;
                case 4:
                case 6:
                case 9:
                case 11: return 30;
                case 2: return isLeapYear(y) ? 29 : 28;
                default: return 0;
            }
        }

        static constexpr bool isValidDate(int y, int m, int d) noexcept
        {
            return m >= 1 && m <= 12 && d >= 1 && d <= daysInMonth(y, m);
        }

        static constexpr int64 civilToDays(int year, int month, int day) noexcept
        {
            int y = year;
            const unsigned m = static_cast<unsigned>(month);
            const unsigned d = static_cast<unsigned>(day);
            y -= (m <= 2) ? 1 : 0;
            const int era = (y >= 0 ? y : y - 399) / 400;
            const unsigned yoe = static_cast<unsigned>(y - era * 400);
            const unsigned doy = (153u * (m + (m > 2 ? static_cast<unsigned>(-3) : 9u)) + 2u) / 5u + d - 1u;
            const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
            return static_cast<int64>(era) * 146097 + static_cast<int64>(doe) - 719468;
        }

        static bool parseFixedDigits(StringView sv, int& out) noexcept
        {
            if (sv.isEmpty())
                return false;
            int val = 0;
            for (char c : sv)
            {
                if (c < '0' || c > '9')
                    return false;
                val = val * 10 + (c - '0');
            }
            out = val;
            return true;
        }

        static int
        parseNumber(StringView text, std::size_t& pos, std::size_t minDigits, std::size_t maxDigits, bool& ok) noexcept
        {
            std::size_t count = 0;
            int val = 0;
            while (pos < text.size() && count < maxDigits && text.at(pos) >= '0' && text.at(pos) <= '9')
            {
                val = val * 10 + (text.at(pos) - '0');
                ++pos;
                ++count;
            }
            ok = (count >= minDigits);
            return ok ? val : 0;
        }

        static constexpr const char* shortMonthName(int m) noexcept
        {
            switch (m)
            {
                case 1: return "Jan";
                case 2: return "Feb";
                case 3: return "Mar";
                case 4: return "Apr";
                case 5: return "May";
                case 6: return "Jun";
                case 7: return "Jul";
                case 8: return "Aug";
                case 9: return "Sep";
                case 10: return "Oct";
                case 11: return "Nov";
                case 12: return "Dec";
                default: return "";
            }
        }

        static constexpr const char* longMonthName(int m) noexcept
        {
            switch (m)
            {
                case 1: return "January";
                case 2: return "February";
                case 3: return "March";
                case 4: return "April";
                case 5: return "May";
                case 6: return "June";
                case 7: return "July";
                case 8: return "August";
                case 9: return "September";
                case 10: return "October";
                case 11: return "November";
                case 12: return "December";
                default: return "";
            }
        }

        static constexpr const char* shortDayName(int isoDow) noexcept
        {
            switch (isoDow)
            {
                case 1: return "Mon";
                case 2: return "Tue";
                case 3: return "Wed";
                case 4: return "Thu";
                case 5: return "Fri";
                case 6: return "Sat";
                case 7: return "Sun";
                default: return "";
            }
        }

        static constexpr const char* longDayName(int isoDow) noexcept
        {
            switch (isoDow)
            {
                case 1: return "Monday";
                case 2: return "Tuesday";
                case 3: return "Wednesday";
                case 4: return "Thursday";
                case 5: return "Friday";
                case 6: return "Saturday";
                case 7: return "Sunday";
                default: return "";
            }
        }

        static void append2Digits(String& out, int v)
        {
            const int x = (v < 0) ? -v : v;
            out.append(static_cast<char>('0' + ((x / 10) % 10)));
            out.append(static_cast<char>('0' + (x % 10)));
        }

        static void append3Digits(String& out, int v)
        {
            const int x = (v < 0) ? -v : v;
            out.append(static_cast<char>('0' + ((x / 100) % 10)));
            out.append(static_cast<char>('0' + ((x / 10) % 10)));
            out.append(static_cast<char>('0' + (x % 10)));
        }

        static void append4Digits(String& out, int v)
        {
            const int x = (v < 0) ? -v : v;
            out.append(static_cast<char>('0' + ((x / 1000) % 10)));
            out.append(static_cast<char>('0' + ((x / 100) % 10)));
            out.append(static_cast<char>('0' + ((x / 10) % 10)));
            out.append(static_cast<char>('0' + (x % 10)));
        }

        void appendIsoZoneSuffix(String& out) const
        {
            if (spec == UTC)
            {
                out.append('Z');
            }
            else if (spec == OffsetFromUTC || spec == TimeZoneSpec)
            {
                const int off = offsetFromUtc();
                const char sign = (off < 0) ? '-' : '+';
                const int absOff = (off < 0) ? -off : off;
                out.append(sign);
                append2Digits(out, absOff / 3600);
                out.append(':');
                append2Digits(out, (absOff % 3600) / 60);
            }
        }

        String formatQtPattern(StringView fmt) const
        {
            std::tm tm{};
            if (!toSpecTm(tm))
                return {};

            const int yr = tm.tm_year + 1900;
            const int mo = tm.tm_mon + 1;
            const int dy = tm.tm_mday;
            const int hr24 = tm.tm_hour;
            const int mn = tm.tm_min;
            const int sc = tm.tm_sec;
            const int ms = msec();
            const int isoDow = (tm.tm_wday == 0) ? 7 : tm.tm_wday;

            bool hasAmPm = false;
            for (std::size_t i = 0; i < fmt.size(); ++i)
            {
                if (fmt.at(i) == '\'')
                {
                    ++i;
                    while (i < fmt.size() && fmt.at(i) != '\'')
                        ++i;
                    continue;
                }
                if (fmt.at(i) == 'a' || fmt.at(i) == 'A')
                {
                    hasAmPm = true;
                    break;
                }
            }

            String out;
            out.reserve(fmt.size() + 16);
            std::size_t i = 0;
            while (i < fmt.size())
            {
                const char ch = fmt.at(i);
                if (ch == '\'')
                {
                    ++i;
                    if (i < fmt.size() && fmt.at(i) == '\'')
                    {
                        out.append('\'');
                        ++i;
                        continue;
                    }
                    while (i < fmt.size())
                    {
                        if (fmt.at(i) == '\'')
                        {
                            if (i + 1 < fmt.size() && fmt.at(i + 1) == '\'')
                            {
                                out.append('\'');
                                i += 2;
                                continue;
                            }
                            ++i;
                            break;
                        }
                        out.append(fmt.at(i++));
                    }
                    continue;
                }

                std::size_t run = 1;
                while (i + run < fmt.size() && fmt.at(i + run) == ch)
                    ++run;

                if (ch == 'y')
                {
                    if (run >= 4)
                    {
                        append4Digits(out, yr);
                        i += 4;
                        continue;
                    }
                    if (run >= 2)
                    {
                        append2Digits(out, ((yr % 100) + 100) % 100);
                        i += 2;
                        continue;
                    }
                }
                else if (ch == 'M')
                {
                    if (run >= 4)
                    {
                        out.append(longMonthName(mo));
                        i += 4;
                        continue;
                    }
                    if (run == 3)
                    {
                        out.append(shortMonthName(mo));
                        i += 3;
                        continue;
                    }
                    if (run == 2)
                    {
                        append2Digits(out, mo);
                        i += 2;
                        continue;
                    }
                    out.append(String::number(mo));
                    i += 1;
                    continue;
                }
                else if (ch == 'd')
                {
                    if (run >= 4)
                    {
                        out.append(longDayName(isoDow));
                        i += 4;
                        continue;
                    }
                    if (run == 3)
                    {
                        out.append(shortDayName(isoDow));
                        i += 3;
                        continue;
                    }
                    if (run == 2)
                    {
                        append2Digits(out, dy);
                        i += 2;
                        continue;
                    }
                    out.append(String::number(dy));
                    i += 1;
                    continue;
                }
                else if (ch == 'H' || ch == 'h')
                {
                    int hVal = hr24;
                    if (ch == 'h' && hasAmPm)
                    {
                        hVal = hr24 % 12;
                        if (hVal == 0)
                            hVal = 12;
                    }
                    if (run >= 2)
                    {
                        append2Digits(out, hVal);
                        i += 2;
                        continue;
                    }
                    out.append(String::number(hVal));
                    i += 1;
                    continue;
                }
                else if (ch == 'm')
                {
                    if (run >= 2)
                    {
                        append2Digits(out, mn);
                        i += 2;
                        continue;
                    }
                    out.append(String::number(mn));
                    i += 1;
                    continue;
                }
                else if (ch == 's')
                {
                    if (run >= 2)
                    {
                        append2Digits(out, sc);
                        i += 2;
                        continue;
                    }
                    out.append(String::number(sc));
                    i += 1;
                    continue;
                }
                else if (ch == 'z')
                {
                    if (run >= 3)
                    {
                        append3Digits(out, ms);
                        i += 3;
                        continue;
                    }
                    out.append(String::number(ms));
                    i += run;
                    continue;
                }
                else if (ch == 'A' || ch == 'a')
                {
                    const bool isPm = (hr24 >= 12);
                    out.append(ch == 'A' ? (isPm ? "PM" : "AM") : (isPm ? "pm" : "am"));
                    i += (i + 1 < fmt.size() && (fmt.at(i + 1) == 'P' || fmt.at(i + 1) == 'p')) ? 2 : 1;
                    continue;
                }

                out.append(ch);
                ++i;
            }
            return out;
        }

        static DateTime parseQtFormat(StringView text, StringView fmt)
        {
            int year = 1900, month = 1, day = 1, hour = 0, minute = 0, second = 0, ms = 0, amPm = -1;
            std::size_t fi = 0, ti = 0;

            while (fi < fmt.size())
            {
                const char ch = fmt.at(fi);
                if (ch == '\'')
                {
                    ++fi;
                    if (fi < fmt.size() && fmt.at(fi) == '\'')
                    {
                        if (ti >= text.size() || text.at(ti) != '\'')
                            return {};
                        ++fi;
                        ++ti;
                        continue;
                    }
                    while (fi < fmt.size())
                    {
                        if (fmt.at(fi) == '\'')
                        {
                            if (fi + 1 < fmt.size() && fmt.at(fi + 1) == '\'')
                            {
                                if (ti >= text.size() || text.at(ti) != '\'')
                                    return {};
                                fi += 2;
                                ++ti;
                                continue;
                            }
                            ++fi;
                            break;
                        }
                        if (ti >= text.size() || text.at(ti) != fmt.at(fi))
                            return {};
                        ++fi;
                        ++ti;
                    }
                    continue;
                }

                std::size_t run = 1;
                while (fi + run < fmt.size() && fmt.at(fi + run) == ch)
                    ++run;

                bool ok = false;
                if (ch == 'y')
                {
                    if (run >= 4)
                    {
                        year = parseNumber(text, ti, 4, 4, ok);
                        if (!ok)
                            return {};
                        fi += 4;
                        continue;
                    }
                    if (run >= 2)
                    {
                        const int y2 = parseNumber(text, ti, 2, 2, ok);
                        if (!ok)
                            return {};
                        year = (y2 <= 69) ? (2000 + y2) : (1900 + y2);
                        fi += 2;
                        continue;
                    }
                }
                else if (ch == 'M')
                {
                    if (run >= 4)
                    {
                        int mFound = 0;
                        for (int m = 1; m <= 12; ++m)
                        {
                            const StringView n(longMonthName(m));
                            if (text.sliced(ti, n.size()) == n)
                            {
                                mFound = m;
                                ti += n.size();
                                break;
                            }
                        }
                        if (!mFound)
                            return {};
                        month = mFound;
                        fi += 4;
                        continue;
                    }
                    if (run == 3)
                    {
                        int mFound = 0;
                        for (int m = 1; m <= 12; ++m)
                        {
                            const StringView n(shortMonthName(m));
                            if (text.sliced(ti, n.size()) == n)
                            {
                                mFound = m;
                                ti += n.size();
                                break;
                            }
                        }
                        if (!mFound)
                            return {};
                        month = mFound;
                        fi += 3;
                        continue;
                    }
                    if (run == 2)
                    {
                        month = parseNumber(text, ti, 2, 2, ok);
                        if (!ok)
                            return {};
                        fi += 2;
                        continue;
                    }
                    month = parseNumber(text, ti, 1, 2, ok);
                    if (!ok)
                        return {};
                    fi += 1;
                    continue;
                }
                else if (ch == 'd')
                {
                    if (run >= 4)
                    {
                        bool dFound = false;
                        for (int d = 1; d <= 7; ++d)
                        {
                            const StringView n(longDayName(d));
                            if (text.sliced(ti, n.size()) == n)
                            {
                                ti += n.size();
                                dFound = true;
                                break;
                            }
                        }
                        if (!dFound)
                            return {};
                        fi += 4;
                        continue;
                    }
                    if (run == 3)
                    {
                        bool dFound = false;
                        for (int d = 1; d <= 7; ++d)
                        {
                            const StringView n(shortDayName(d));
                            if (text.sliced(ti, n.size()) == n)
                            {
                                ti += n.size();
                                dFound = true;
                                break;
                            }
                        }
                        if (!dFound)
                            return {};
                        fi += 3;
                        continue;
                    }
                    if (run == 2)
                    {
                        day = parseNumber(text, ti, 2, 2, ok);
                        if (!ok)
                            return {};
                        fi += 2;
                        continue;
                    }
                    day = parseNumber(text, ti, 1, 2, ok);
                    if (!ok)
                        return {};
                    fi += 1;
                    continue;
                }
                else if (ch == 'H' || ch == 'h')
                {
                    if (run >= 2)
                    {
                        hour = parseNumber(text, ti, 2, 2, ok);
                        if (!ok)
                            return {};
                        fi += 2;
                        continue;
                    }
                    hour = parseNumber(text, ti, 1, 2, ok);
                    if (!ok)
                        return {};
                    fi += 1;
                    continue;
                }
                else if (ch == 'm')
                {
                    if (run >= 2)
                    {
                        minute = parseNumber(text, ti, 2, 2, ok);
                        if (!ok)
                            return {};
                        fi += 2;
                        continue;
                    }
                    minute = parseNumber(text, ti, 1, 2, ok);
                    if (!ok)
                        return {};
                    fi += 1;
                    continue;
                }
                else if (ch == 's')
                {
                    if (run >= 2)
                    {
                        second = parseNumber(text, ti, 2, 2, ok);
                        if (!ok)
                            return {};
                        fi += 2;
                        continue;
                    }
                    second = parseNumber(text, ti, 1, 2, ok);
                    if (!ok)
                        return {};
                    fi += 1;
                    continue;
                }
                else if (ch == 'z')
                {
                    if (run >= 3)
                    {
                        ms = parseNumber(text, ti, 3, 3, ok);
                        if (!ok)
                            return {};
                        fi += 3;
                        continue;
                    }
                    ms = parseNumber(text, ti, 1, 3, ok);
                    if (!ok)
                        return {};
                    fi += run;
                    continue;
                }
                else if (ch == 'A' || ch == 'a')
                {
                    const StringView tok = text.sliced(ti, 2);
                    if (tok == "AM" || tok == "am")
                        amPm = 0;
                    else if (tok == "PM" || tok == "pm")
                        amPm = 1;
                    else
                        return {};
                    ti += 2;
                    fi += (fi + 1 < fmt.size() && (fmt.at(fi + 1) == 'P' || fmt.at(fi + 1) == 'p')) ? 2 : 1;
                    continue;
                }

                if (ti >= text.size() || text.at(ti) != ch)
                    return {};
                ++fi;
                ++ti;
            }

            if (ti != text.size())
                return {};
            if (amPm != -1)
            {
                if (hour < 1 || hour > 12)
                    return {};
                if (amPm == 0 && hour == 12)
                    hour = 0;
                else if (amPm == 1 && hour < 12)
                    hour += 12;
            }
            return fromComponents(year, month, day, hour, minute, second, ms);
        }

        static DateTime parseRfc2822(StringView text)
        {
            text = text.trimmed();
            const auto comma = text.indexOf(',');
            if (comma != StringView::npos)
                text = text.sliced(comma + 1).trimmed();
            if (text.size() < 20)
                return {};

            std::size_t pos = 0;
            bool ok = false;
            const int day = parseNumber(text, pos, 1, 2, ok);
            if (!ok || pos >= text.size() || text.at(pos) != ' ')
                return {};
            ++pos;

            if (pos + 4 > text.size() || text.at(pos + 3) != ' ')
                return {};
            const StringView monStr = text.sliced(pos, 3);
            int month = 0;
            for (int m = 1; m <= 12; ++m)
            {
                if (monStr == shortMonthName(m))
                {
                    month = m;
                    break;
                }
            }
            if (month == 0)
                return {};
            pos += 4;

            const int year = parseNumber(text, pos, 4, 4, ok);
            if (!ok || pos >= text.size() || text.at(pos) != ' ')
                return {};
            ++pos;

            if (pos + 8 > text.size() || text.at(pos + 2) != ':' || text.at(pos + 5) != ':')
                return {};
            int hour = 0, minute = 0, second = 0;
            if (!parseFixedDigits(text.sliced(pos, 2), hour) || !parseFixedDigits(text.sliced(pos + 3, 2), minute) ||
                !parseFixedDigits(text.sliced(pos + 6, 2), second))
                return {};
            pos += 8;

            if (pos == text.size())
                return fromUtcComponents(year, month, day, hour, minute, second, 0);
            if (text.at(pos) != ' ')
                return {};
            ++pos;

            const StringView tz = text.sliced(pos).trimmed();
            int offsetSecs = 0;
            if (tz == "GMT" || tz == "UT" || tz == "UTC" || tz == "Z")
            {
                offsetSecs = 0;
            }
            else if (tz.size() == 5 && (tz.at(0) == '+' || tz.at(0) == '-'))
            {
                const int sign = (tz.at(0) == '-') ? -1 : 1;
                int oh = 0, om = 0;
                if (!parseFixedDigits(tz.sliced(1, 2), oh) || !parseFixedDigits(tz.sliced(3, 2), om))
                    return {};
                if (oh > 23 || om > 59)
                    return {};
                offsetSecs = sign * (oh * 3600 + om * 60);
            }
            else
            {
                return {};
            }

            const DateTime utcBase = fromUtcComponents(year, month, day, hour, minute, second, 0);
            if (!utcBase.isValid())
                return {};
            return DateTime(utcBase.value - std::chrono::seconds(offsetSecs), OffsetFromUTC, offsetSecs);
        }

        void applyZoneMeta(const TimeZone& zone)
        {
            if (zone.m_mode == TimeZone::Mode::FixedOffset)
            {
                spec = OffsetFromUTC;
                utcOffsetSecs = zone.m_fixedOffset;
                zoneObj = zone;
            }
            else if (zone.m_isSystemDefault)
            {
                spec = LocalTime;
                utcOffsetSecs = 0;
                zoneObj = zone;
            }
            else
            {
                spec = TimeZoneSpec;
                utcOffsetSecs = 0;
                zoneObj = zone;
            }
        }

        std::time_t floorTimeT() const noexcept
        {
            return static_cast<std::time_t>(
                std::chrono::floor<std::chrono::seconds>(value.time_since_epoch()).count()
            );
        }

        static bool civilTmFromUnixSeconds(int64 unixSecs, std::tm& out) noexcept
        {
            std::memset(&out, 0, sizeof(std::tm));
            constexpr int64 kSecsPerDay = 86400;
            int64 days = unixSecs / kSecsPerDay;
            int64 rem = unixSecs % kSecsPerDay;
            if (rem < 0)
            {
                rem += kSecsPerDay;
                --days;
            }

            const std::chrono::sys_days sysDays{std::chrono::days{days}};
            const std::chrono::year_month_day ymd{sysDays};
            if (!ymd.ok())
                return false;

            const int year = static_cast<int>(ymd.year());
            const unsigned month = static_cast<unsigned>(ymd.month());
            const unsigned day = static_cast<unsigned>(ymd.day());
            const std::chrono::weekday wd{sysDays};
            const std::chrono::sys_days jan1{ymd.year() / std::chrono::January / 1};

            out.tm_year = year - 1900;
            out.tm_mon = static_cast<int>(month) - 1;
            out.tm_mday = static_cast<int>(day);
            out.tm_wday = static_cast<int>(wd.c_encoding());
            out.tm_yday = static_cast<int>((sysDays - jan1).count());
            out.tm_hour = static_cast<int>(rem / 3600);
            out.tm_min = static_cast<int>((rem % 3600) / 60);
            out.tm_sec = static_cast<int>(rem % 60);
            out.tm_isdst = 0;
            return true;
        }

        bool toSpecTm(std::tm& out) const noexcept
        {
            if (!valid)
                return false;
            if (spec == UTC)
                return toUtcTm(out);
            if (spec == OffsetFromUTC || spec == TimeZoneSpec)
            {
                const int64 shifted = static_cast<int64>(floorTimeT()) + static_cast<int64>(offsetFromUtc());
                return civilTmFromUnixSeconds(shifted, out);
            }
            return toLocalTm(out);
        }

        bool toLocalTm(std::tm& out) const noexcept
        {
            if (!valid)
                return false;
            const std::time_t timestamp = floorTimeT();
#ifdef _WIN32
            return localtime_s(&out, &timestamp) == 0;
#else
            return localtime_r(&timestamp, &out) != nullptr;
#endif
        }

        bool toUtcTm(std::tm& out) const noexcept
        {
            if (!valid)
                return false;
            return civilTmFromUnixSeconds(static_cast<int64>(floorTimeT()), out);
        }

        DateTime shiftedBy(TimePoint::duration amount) const
        {
            if (!valid)
                return {};
            if (spec == TimeZoneSpec && zoneObj.isValid())
                return DateTime(value + amount, zoneObj);
            return DateTime(value + amount, spec, utcOffsetSecs);
        }

        TimePoint value{};
        bool valid = false;
        TimeSpec spec = LocalTime;
        int utcOffsetSecs = 0;
        TimeZone zoneObj{};
    };

    inline Date operator+(std::chrono::days amount, const Date& d) noexcept
    {
        return d + amount;
    }

    template <typename Rep, typename Period>
    inline Time operator+(std::chrono::duration<Rep, Period> amount, const Time& t) noexcept
    {
        return t + amount;
    }

    template <typename Rep, typename Period>
    inline DateTime operator+(std::chrono::duration<Rep, Period> amount, const DateTime& dt)
    {
        return dt + amount;
    }

    inline int TimeZone::offsetFromUtc(const DateTime& atDateTime) const noexcept
    {
        return atDateTime.isValid() ? offsetFromUtcAtEpoch(atDateTime.toUnixTimestamp()) : 0;
    }

    inline int TimeZone::standardTimeOffset(const DateTime& atDateTime) const noexcept
    {
        return atDateTime.isValid() ? standardTimeOffsetAtEpoch(atDateTime.toUnixTimestamp()) : 0;
    }

    inline int TimeZone::daylightTimeOffset(const DateTime& atDateTime) const noexcept
    {
        return atDateTime.isValid() ? daylightTimeOffsetAtEpoch(atDateTime.toUnixTimestamp()) : 0;
    }

    inline bool TimeZone::isDaylightTime(const DateTime& atDateTime) const noexcept
    {
        return atDateTime.isValid() ? isDaylightTimeAtEpoch(atDateTime.toUnixTimestamp()) : false;
    }

    inline String TimeZone::abbreviation(const DateTime& atDateTime) const
    {
        return atDateTime.isValid() ? abbreviationAtEpoch(atDateTime.toUnixTimestamp()) : String();
    }

    inline String TimeZone::displayName(const DateTime& atDateTime, NameType nameType, const Locale& locale) const
    {
        (void)locale;
        if (!m_valid || !atDateTime.isValid())
            return {};
        const int64 epochSecs = atDateTime.toUnixTimestamp();
        if (nameType == OffsetName)
            return formatUtcOffset(offsetFromUtcAtEpoch(epochSecs));
        if (nameType == ShortName)
            return abbreviationAtEpoch(epochSecs);
        if (m_mode == Mode::Utc)
            return (nameType == LongName) ? String("Coordinated Universal Time") : String("UTC");
        if (m_mode == Mode::FixedOffset)
            return m_id;
        const String abbr = abbreviationAtEpoch(epochSecs);
        if (nameType == LongName && !abbr.isEmpty() && abbr != m_id)
            return m_id + " (" + abbr + ")";
        return m_id;
    }

    inline DateTime Date::startOfDay(TimeSpec spec) const
    {
        if (!valid)
            return {};
        return DateTime(*this, Time(0, 0, 0, 0), spec, 0);
    }

    inline DateTime Date::endOfDay(TimeSpec spec) const
    {
        if (!valid)
            return {};
        return DateTime(*this, Time(23, 59, 59, 999), spec, 0);
    }

    inline DateTime Date::startOfDay(const TimeZone& zone) const
    {
        if (!valid || !zone.isValid())
            return {};
        return DateTime(*this, Time(0, 0, 0, 0), zone);
    }

    inline DateTime Date::endOfDay(const TimeZone& zone) const
    {
        if (!valid || !zone.isValid())
            return {};
        return DateTime(*this, Time(23, 59, 59, 999), zone);
    }

    inline String Date::toString(DateFormat format) const
    {
        if (!valid)
            return {};
        const DateTime dt = DateTime::fromUtcComponents(y, m, d, 0, 0, 0, 0);
        switch (format)
        {
            case ISODate:
            case ISODateWithMs: return dt.toString("yyyy-MM-dd");
            case TextDate: return dt.toString("ddd MMM d yyyy");
            case RFC2822Date: return dt.toString("dd MMM yyyy");
            default: return {};
        }
    }

    inline String Date::toString(StringView format) const
    {
        if (!valid || format.isEmpty())
            return {};
        return DateTime::fromUtcComponents(y, m, d, 0, 0, 0, 0).toString(format);
    }

    inline Date Date::fromString(StringView text, DateFormat format)
    {
        text = text.trimmed();
        if (text.isEmpty())
            return {};
        switch (format)
        {
            case ISODate:
            case ISODateWithMs:
            {
                if (text.size() != 10 || text.at(4) != '-' || text.at(7) != '-')
                    return {};
                auto parseDigits = [](StringView sv, int& out) noexcept -> bool
                {
                    int acc = 0;
                    for (std::size_t i = 0; i < sv.size(); ++i)
                    {
                        const char ch = sv.at(i);
                        if (ch < '0' || ch > '9')
                            return false;
                        acc = acc * 10 + (ch - '0');
                    }
                    out = acc;
                    return !sv.isEmpty();
                };
                int year = 0, month = 0, day = 0;
                if (!parseDigits(text.sliced(0, 4), year) ||
                    !parseDigits(text.sliced(5, 2), month) ||
                    !parseDigits(text.sliced(8, 2), day))
                {
                    return {};
                }
                return Date(year, month, day);
            }
            case TextDate: return fromString(text, "ddd MMM d yyyy");
            case RFC2822Date: return fromString(text, "dd MMM yyyy");
            default: return {};
        }
    }

    inline Date Date::fromString(StringView text, StringView format)
    {
        if (text.isEmpty() || format.isEmpty())
            return {};
        const DateTime dt = DateTime::fromString(text, format);
        return dt.isValid() ? Date(dt.year(), dt.month(), dt.day()) : Date();
    }

    inline Date Date::currentDate()
    {
        return DateTime::currentDateTime().date();
    }

    inline bool Date::isToday() const
    {
        return valid && (*this == currentDate());
    }

    inline bool DateTime::isToday() const
    {
        if (!valid)
            return false;
        if (spec == UTC)
            return date() == currentDateTimeUtc().date();
        if (spec == OffsetFromUTC)
            return date() == currentDateTimeUtc().toOffsetFromUtc(utcOffsetSecs).date();
        if (spec == TimeZoneSpec && zoneObj.isValid())
            return date() == currentDateTimeUtc().toTimeZone(zoneObj).date();
        return date() == Date::currentDate();
    }

    inline String Time::toString(DateFormat format) const
    {
        if (!valid)
            return {};
        const DateTime dt = DateTime::fromUtcComponents(2000, 1, 1, hr, mn, sc, msc);
        switch (format)
        {
            case ISODate:
            case TextDate:
            case RFC2822Date: return dt.toString("HH:mm:ss");
            case ISODateWithMs: return dt.toString("HH:mm:ss.zzz");
            default: return {};
        }
    }

    inline String Time::toString(StringView format) const
    {
        if (!valid || format.isEmpty())
            return {};
        return DateTime::fromUtcComponents(2000, 1, 1, hr, mn, sc, msc).toString(format);
    }

    inline Time Time::fromString(StringView text, DateFormat format)
    {
        text = text.trimmed();
        if (text.isEmpty())
            return {};
        String full("2000-01-01T");
        full.append(text);
        const DateTime dt = DateTime::fromIsoString(full);
        if (!dt.isValid())
            return {};
        if (format == ISODate && text.indexOf('.') != StringView::npos)
            return Time(dt.hour(), dt.minute(), dt.second(), 0);
        return Time(dt.hour(), dt.minute(), dt.second(), dt.msec());
    }

    inline Time Time::fromString(StringView text, StringView format)
    {
        if (text.isEmpty() || format.isEmpty())
            return {};
        String fullFmt("yyyy-MM-dd'T'");
        fullFmt.append(format);
        String fullText("2000-01-01T");
        fullText.append(text);
        const DateTime dt = DateTime::fromString(fullText, fullFmt);
        return dt.isValid() ? Time(dt.hour(), dt.minute(), dt.second(), dt.msec()) : Time();
    }

    inline Time Time::currentTime()
    {
        return DateTime::currentDateTime().time();
    }

    namespace Detail
    {
        template <typename Fn>
        constexpr auto TextQueryProj<Fn>::toDateTime() const
        {
            return makeQueryProj([fn = fn](const auto& item) -> Kite::DateTime
                                 { return Kite::DateTime::fromIsoString(StringView(extractTextView(fn(item)))); });
        }

        template <typename Fn>
        constexpr auto TextQueryProj<Fn>::toDateTime(StringView format) const
        {
            return makeQueryProj([fn = fn, format](const auto& item) -> Kite::DateTime
                                 { return Kite::DateTime::fromString(StringView(extractTextView(fn(item))), format); });
        }

        template <typename Fn>
        constexpr auto TextQueryProj<Fn>::toDate() const
        {
            return makeQueryProj([fn = fn](const auto& item) -> Kite::Date
                                 { return Kite::Date::fromString(StringView(extractTextView(fn(item))), Kite::DateFormat::ISODate); });
        }

        template <typename Fn>
        constexpr auto TextQueryProj<Fn>::toDate(StringView format) const
        {
            return makeQueryProj([fn = fn, format](const auto& item) -> Kite::Date
                                 { return Kite::Date::fromString(StringView(extractTextView(fn(item))), format); });
        }

        template <typename Fn>
        constexpr auto TextQueryProj<Fn>::toTime() const
        {
            return makeQueryProj([fn = fn](const auto& item) -> Kite::Time
                                 { return Kite::Time::fromString(StringView(extractTextView(fn(item))), Kite::DateFormat::ISODateWithMs); });
        }

        template <typename Fn>
        constexpr auto TextQueryProj<Fn>::toTime(StringView format) const
        {
            return makeQueryProj([fn = fn, format](const auto& item) -> Kite::Time
                                 { return Kite::Time::fromString(StringView(extractTextView(fn(item))), format); });
        }

        template <typename Fn>
        constexpr auto QueryProj<Fn>::toDateTime() const
        {
            return chain([](const auto& x) -> Kite::DateTime
                         { return Kite::DateTime::fromIsoString(StringView(extractTextView(x))); });
        }

        template <typename Fn>
        template <typename Fmt>
        constexpr auto QueryProj<Fn>::toDateTime(Fmt format) const
        {
            return chain([fmt = std::move(format)](const auto& x) -> Kite::DateTime
                         { return Kite::DateTime::fromString(StringView(extractTextView(x)), fmt); });
        }

        template <typename Fn>
        constexpr auto QueryProj<Fn>::toDate() const
        {
            return chain([](const auto& x) -> Kite::Date
                         { return Kite::Date::fromString(StringView(extractTextView(x)), Kite::DateFormat::ISODate); });
        }

        template <typename Fn>
        template <typename Fmt>
        constexpr auto QueryProj<Fn>::toDate(Fmt format) const
        {
            return chain([fmt = std::move(format)](const auto& x) -> Kite::Date
                         { return Kite::Date::fromString(StringView(extractTextView(x)), fmt); });
        }

        template <typename Fn>
        constexpr auto QueryProj<Fn>::toTime() const
        {
            return chain([](const auto& x) -> Kite::Time
                         { return Kite::Time::fromString(StringView(extractTextView(x)), Kite::DateFormat::ISODateWithMs); });
        }

        template <typename Fn>
        template <typename Fmt>
        constexpr auto QueryProj<Fn>::toTime(Fmt format) const
        {
            return chain([fmt = std::move(format)](const auto& x) -> Kite::Time
                         { return Kite::Time::fromString(StringView(extractTextView(x)), fmt); });
        }

    } // namespace Detail

    constexpr auto ItemExpr::toDateTime() const { return selfProj().toDateTime(); }
    template <typename Fmt> constexpr auto ItemExpr::toDateTime(Fmt format) const { return selfProj().toDateTime(std::move(format)); }
    constexpr auto ItemExpr::toDate() const { return selfProj().toDate(); }
    template <typename Fmt> constexpr auto ItemExpr::toDate(Fmt format) const { return selfProj().toDate(std::move(format)); }
    constexpr auto ItemExpr::toTime() const { return selfProj().toTime(); }
    template <typename Fmt> constexpr auto ItemExpr::toTime(Fmt format) const { return selfProj().toTime(std::move(format)); }
} // namespace Kite

#define KITE_DATETIME_DEFINED
#ifdef KITE_FILE_DEFINED
#include "FileInfo.h"
#endif
