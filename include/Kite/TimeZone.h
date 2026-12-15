// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "Environment.h"
#include "File.h"
#include "Locale.h"
#include "String.h"

#include <ctime>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifdef max
#undef max
#endif
#ifdef min
#undef min
#endif
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

namespace Kite
{
    class DateTime;

    class TimeZone
    {
    public:
        enum Initialization
        {
            LocalTime = 0,
            UTC = 1
        };

        enum TimeType
        {
            StandardTime = 0,
            DaylightTime = 1,
            GenericTime = 2
        };

        enum NameType
        {
            DefaultName = 0,
            LongName = 1,
            ShortName = 2,
            OffsetName = 3
        };

        TimeZone() = default;

        TimeZone(Initialization spec)
        {
            if (spec == UTC)
            {
                m_mode = Mode::Utc;
                m_id = "UTC";
                m_fixedOffset = 0;
                m_valid = true;
            }
            else
            {
                *this = systemTimeZone();
            }
        }

        explicit TimeZone(StringView ianaId)
        {
            initFromId(ianaId);
        }

        explicit TimeZone(const char* ianaId)
        {
            if (ianaId)
                initFromId(StringView(ianaId));
        }

        explicit TimeZone(int offsetSeconds)
        {
            *this = fromSecondsAheadOfUtc(offsetSeconds);
        }

        static TimeZone utc()
        {
            return TimeZone(UTC);
        }

        static TimeZone systemTimeZone()
        {
            TimeZone tz;
            tz.m_mode = Mode::SystemLocal;
            tz.m_valid = true;

            const String sysId = systemTimeZoneId();
            if (!sysId.isEmpty())
            {
                TimeZone named;
                if (named.loadIanaZone(sysId))
                {
                    named.m_isSystemDefault = true;
                    return named;
                }
                tz.m_id = sysId;
            }
#ifndef _WIN32
            if (tz.loadTzifFile("/etc/localtime", tz.m_id.isEmpty() ? StringView("Local") : StringView(tz.m_id)))
            {
                tz.m_isSystemDefault = true;
                return tz;
            }
#endif
            if (tz.m_id.isEmpty())
                tz.m_id = "Local";
            tz.m_isSystemDefault = true;
            return tz;
        }

        static String systemTimeZoneId()
        {
            const String tzEnv = Env::get("TZ");
            if (!tzEnv.isEmpty())
            {
                String cleaned = tzEnv.trimmed();
                if (cleaned.startsWith(':'))
                    cleaned = cleaned.sliced(1);
                if (!cleaned.isEmpty() && cleaned.indexOf(',') == String::npos)
                    return cleaned;
            }
#ifdef _WIN32
            DYNAMIC_TIME_ZONE_INFORMATION dtzi{};
            if (GetDynamicTimeZoneInformation(&dtzi) != TIME_ZONE_ID_INVALID && dtzi.TimeZoneKeyName[0] != L'\0')
            {
                const int needed = WideCharToMultiByte(
                    CP_UTF8, 0, dtzi.TimeZoneKeyName, -1, nullptr, 0, nullptr, nullptr
                );
                if (needed > 1)
                {
                    String utf8(static_cast<sizetype>(needed - 1), '\0');
                    WideCharToMultiByte(CP_UTF8, 0, dtzi.TimeZoneKeyName, -1, utf8.data(), needed, nullptr, nullptr);
                    return utf8;
                }
            }
#else
            const String target = File::symLinkTarget("/etc/localtime");
            if (!target.isEmpty())
            {
                const auto idx = target.indexOf("zoneinfo/");
                if (idx != String::npos)
                    return target.sliced(idx + 9);
            }
            File tzFile("/etc/timezone", File::ReadOnly);
            if (tzFile.isOpen())
            {
                const String line = tzFile.readAll().trimmed();
                if (!line.isEmpty())
                    return line;
            }
#endif
            return {};
        }

        static TimeZone fromSecondsAheadOfUtc(int offsetSeconds)
        {
            TimeZone tz;
            tz.m_mode = (offsetSeconds == 0) ? Mode::Utc : Mode::FixedOffset;
            tz.m_fixedOffset = offsetSeconds;
            tz.m_valid = true;
            if (offsetSeconds == 0)
            {
                tz.m_id = "UTC";
            }
            else
            {
                const char sign = (offsetSeconds < 0) ? '-' : '+';
                const int absOff = (offsetSeconds < 0) ? -offsetSeconds : offsetSeconds;
                const int hh = absOff / 3600;
                const int mm = (absOff % 3600) / 60;
                const int ss = absOff % 60;
                String id("UTC");
                id.append(sign);
                id.append(static_cast<char>('0' + (hh / 10) % 10));
                id.append(static_cast<char>('0' + (hh % 10)));
                id.append(':');
                id.append(static_cast<char>('0' + (mm / 10) % 10));
                id.append(static_cast<char>('0' + (mm % 10)));
                if (ss != 0)
                {
                    id.append(':');
                    id.append(static_cast<char>('0' + (ss / 10) % 10));
                    id.append(static_cast<char>('0' + (ss % 10)));
                }
                tz.m_id = id;
            }
            return tz;
        }

        bool isValid() const noexcept
        {
            return m_valid;
        }

        String id() const
        {
            return m_id;
        }

        int offsetFromUtcAtEpoch(int64 epochSecs) const noexcept
        {
            if (!m_valid || m_mode == Mode::Utc)
                return 0;
            if (m_mode == Mode::FixedOffset)
                return m_fixedOffset;
            if (m_mode == Mode::IanaTzif)
                return lookupTzif(epochSecs).gmtoff;
            return systemLocalOffsetAtEpoch(epochSecs);
        }

        int standardTimeOffsetAtEpoch(int64 epochSecs) const noexcept
        {
            if (!m_valid || m_mode == Mode::Utc)
                return 0;
            if (m_mode == Mode::FixedOffset)
                return m_fixedOffset;
            if (m_mode == Mode::IanaTzif)
            {
                const TzType info = lookupTzif(epochSecs);
                if (!info.isdst)
                    return info.gmtoff;
                const sizetype transIdx = findTransitionIndex(epochSecs);
                if (transIdx != static_cast<sizetype>(-1))
                {
                    for (sizetype step = 1; step <= m_typeIndices.size(); ++step)
                    {
                        if (transIdx >= step)
                        {
                            const uint8 prevType = m_typeIndices[transIdx - step];
                            if (prevType < m_types.size() && !m_types[prevType].isdst)
                                return m_types[prevType].gmtoff;
                        }
                        if (transIdx + step < m_typeIndices.size())
                        {
                            const uint8 nextType = m_typeIndices[transIdx + step];
                            if (nextType < m_types.size() && !m_types[nextType].isdst)
                                return m_types[nextType].gmtoff;
                        }
                    }
                }
                for (sizetype i = m_types.size(); i > 0; --i)
                {
                    if (!m_types[i - 1].isdst)
                        return m_types[i - 1].gmtoff;
                }
                return info.gmtoff - 3600;
            }
            return offsetFromUtcAtEpoch(epochSecs) - (isDaylightTimeAtEpoch(epochSecs) ? 3600 : 0);
        }

        int daylightTimeOffsetAtEpoch(int64 epochSecs) const noexcept
        {
            return isDaylightTimeAtEpoch(epochSecs) ? 3600 : 0;
        }

        bool isDaylightTimeAtEpoch(int64 epochSecs) const noexcept
        {
            if (!m_valid || m_mode == Mode::Utc || m_mode == Mode::FixedOffset)
                return false;
            if (m_mode == Mode::IanaTzif)
                return lookupTzif(epochSecs).isdst;
            const std::time_t ts = static_cast<std::time_t>(epochSecs);
            std::tm localTm{};
#ifdef _WIN32
            if (localtime_s(&localTm, &ts) != 0)
                return false;
#else
            if (localtime_r(&ts, &localTm) == nullptr)
                return false;
#endif
            return localTm.tm_isdst > 0;
        }

        bool hasDaylightTime() const noexcept
        {
            if (!m_valid || m_mode == Mode::Utc || m_mode == Mode::FixedOffset)
                return false;
            const std::time_t nowTs = std::time(nullptr);
            std::tm tmNow{};
#ifdef _WIN32
            if (gmtime_s(&tmNow, &nowTs) != 0)
                return false;
#else
            if (gmtime_r(&nowTs, &tmNow) == nullptr)
                return false;
#endif
            const int64 jan1 = civilToDays(tmNow.tm_year + 1900, 1, 1) * 86400;
            const int64 jul1 = civilToDays(tmNow.tm_year + 1900, 7, 1) * 86400;
            return isDaylightTimeAtEpoch(jan1) != isDaylightTimeAtEpoch(jul1);
        }

        String abbreviationAtEpoch(int64 epochSecs) const
        {
            if (!m_valid)
                return {};
            if (m_mode == Mode::Utc)
                return "UTC";
            if (m_mode == Mode::FixedOffset)
                return m_id;
            if (m_mode == Mode::IanaTzif)
            {
                const TzType info = lookupTzif(epochSecs);
                if (info.abbrIndex < m_abbrevs.size())
                    return String(m_abbrevs.c_str() + info.abbrIndex);
            }
#ifndef _WIN32
            const std::time_t ts = static_cast<std::time_t>(epochSecs);
            std::tm localTm{};
            if (localtime_r(&ts, &localTm) != nullptr && localTm.tm_zone != nullptr && *localTm.tm_zone != '\0')
                return String(localTm.tm_zone);
#endif
            return m_id;
        }

        int offsetFromUtc(const DateTime& atDateTime) const noexcept;
        int standardTimeOffset(const DateTime& atDateTime) const noexcept;
        int daylightTimeOffset(const DateTime& atDateTime) const noexcept;
        bool isDaylightTime(const DateTime& atDateTime) const noexcept;
        String abbreviation(const DateTime& atDateTime) const;
        String displayName(
            const DateTime& atDateTime, NameType nameType = DefaultName, const Locale& locale = Locale()
        ) const;

        String displayName(
            TimeType timeType, NameType nameType = DefaultName, const Locale& locale = Locale()
        ) const
        {
            (void)locale;
            if (!m_valid)
                return {};

            const int64 repEpoch = representativeEpochForTimeType(timeType);
            if (nameType == OffsetName)
                return formatUtcOffset(offsetFromUtcAtEpoch(repEpoch));

            if (nameType == ShortName)
                return abbreviationAtEpoch(repEpoch);

            if (m_mode == Mode::Utc)
                return (nameType == LongName) ? String("Coordinated Universal Time") : String("UTC");

            if (m_mode == Mode::FixedOffset)
                return m_id;

            if (nameType == LongName)
            {
                const String abbr = abbreviationAtEpoch(repEpoch);
                if (!abbr.isEmpty() && abbr != m_id)
                    return m_id + " (" + abbr + ")";
            }
            return m_id;
        }

        static StringList availableTimeZoneIds()
        {
            Set<String> uniqueIds;
            uniqueIds.insert(String("UTC"));

            const String sysId = systemTimeZoneId();
            if (!sysId.isEmpty() && isTimeZoneIdAvailable(sysId))
                uniqueIds.insert(sysId);

            StringList roots;
            const String tzDir = Env::get("TZDIR");
            if (!tzDir.isEmpty())
                roots.append(tzDir);
            roots.append(String("/usr/share/zoneinfo"));
            roots.append(String("/var/db/timezone/zoneinfo"));
            roots.append(String("/usr/lib/zoneinfo"));

            for (const auto& root : roots)
            {
                const sizetype beforeCount = uniqueIds.size();
                scanZoneInfoDir(root, String(), uniqueIds, 0);
                if (uniqueIds.size() > beforeCount)
                    break;
            }

            StringList result;
            result.reserve(uniqueIds.size());
            for (const auto& zoneId : uniqueIds)
                result.append(zoneId);
            result.sort();
            return result;
        }

        static bool isTimeZoneIdAvailable(StringView ianaId)
        {
            return TimeZone(ianaId).isValid();
        }

        bool operator==(const TimeZone& other) const noexcept
        {
            if (m_valid != other.m_valid)
                return false;
            if (!m_valid)
                return true;
            if (m_mode == Mode::Utc && other.m_mode == Mode::Utc)
                return true;
            if (m_mode == Mode::FixedOffset && other.m_mode == Mode::FixedOffset)
                return m_fixedOffset == other.m_fixedOffset;
            return m_id == other.m_id && m_mode == other.m_mode;
        }

        bool operator!=(const TimeZone& other) const noexcept
        {
            return !(*this == other);
        }

    private:
        friend class DateTime;
        enum class Mode
        {
            Invalid,
            Utc,
            FixedOffset,
            IanaTzif,
            SystemLocal
        };

        struct TzType
        {
            int32 gmtoff = 0;
            bool isdst = false;
            uint8 abbrIndex = 0;
        };

        static uint32 readBE32(const uint8* p) noexcept
        {
            return (static_cast<uint32>(p[0]) << 24) | (static_cast<uint32>(p[1]) << 16) |
                   (static_cast<uint32>(p[2]) << 8) | static_cast<uint32>(p[3]);
        }

        static int64 readBE64(const uint8* p) noexcept
        {
            return static_cast<int64>((static_cast<uint64>(readBE32(p)) << 32) | readBE32(p + 4));
        }

        static int systemLocalOffsetAtEpoch(int64 epochSecs) noexcept
        {
            const std::time_t ts = static_cast<std::time_t>(epochSecs);
            std::tm localTm{}, utcTm{};
#ifdef _WIN32
            if (localtime_s(&localTm, &ts) != 0 || gmtime_s(&utcTm, &ts) != 0)
                return 0;
#else
            if (localtime_r(&ts, &localTm) == nullptr || gmtime_r(&ts, &utcTm) == nullptr)
                return 0;
#endif
            const int64 localSecs = civilToDays(localTm.tm_year + 1900, localTm.tm_mon + 1, localTm.tm_mday) * 86400 +
                                    localTm.tm_hour * 3600 + localTm.tm_min * 60 + localTm.tm_sec;
            const int64 utcSecs = civilToDays(utcTm.tm_year + 1900, utcTm.tm_mon + 1, utcTm.tm_mday) * 86400 +
                                  utcTm.tm_hour * 3600 + utcTm.tm_min * 60 + utcTm.tm_sec;
            return static_cast<int>(localSecs - utcSecs);
        }

        static constexpr int64 civilToDays(int year, int month, int day) noexcept
        {
            int yr = year;
            const unsigned mo = static_cast<unsigned>(month), dy = static_cast<unsigned>(day);
            yr -= (mo <= 2) ? 1 : 0;
            const int era = (yr >= 0 ? yr : yr - 399) / 400;
            const unsigned yoe = static_cast<unsigned>(yr - era * 400);
            const unsigned doy = (153u * (mo + (mo > 2 ? static_cast<unsigned>(-3) : 9u)) + 2u) / 5u + dy - 1u;
            const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
            return static_cast<int64>(era) * 146097 + static_cast<int64>(doe) - 719468;
        }

        void initFromId(StringView rawId)
        {
            const String trimmed(rawId.trimmed());
            if (trimmed.isEmpty())
                return;
            if (trimmed == "UTC" || trimmed == "GMT" || trimmed == "Z" || trimmed == "Etc/UTC" || trimmed == "Etc/GMT")
            {
                m_mode = Mode::Utc;
                m_id = trimmed;
                m_fixedOffset = 0;
                m_valid = true;
                return;
            }
            if (trimmed.startsWith("UTC+") || trimmed.startsWith("UTC-") || trimmed.startsWith("GMT+") ||
                trimmed.startsWith("GMT-"))
            {
                const int sign = (trimmed.at(3) == '-') ? -1 : 1;
                int hh = 0, mm = 0, ss = 0;
                if (parseOffsetParts(StringView(trimmed).sliced(4), hh, mm, ss))
                {
                    *this = fromSecondsAheadOfUtc(sign * (hh * 3600 + mm * 60 + ss));
                    m_id = trimmed;
                    return;
                }
            }
            if (trimmed.at(0) == '+' || trimmed.at(0) == '-')
            {
                const int sign = (trimmed.at(0) == '-') ? -1 : 1;
                int hh = 0, mm = 0, ss = 0;
                if (parseOffsetParts(StringView(trimmed).sliced(1), hh, mm, ss))
                {
                    *this = fromSecondsAheadOfUtc(sign * (hh * 3600 + mm * 60 + ss));
                    return;
                }
            }
            loadIanaZone(trimmed);
        }

        static bool parseOffsetParts(StringView sv, int& hh, int& mm, int& ss) noexcept
        {
            hh = mm = ss = 0;
            if (sv.size() == 2)
                return parse2(sv, hh) && hh <= 23;
            if (sv.size() == 4)
                return parse2(sv.sliced(0, 2), hh) && parse2(sv.sliced(2, 2), mm) && hh <= 23 && mm <= 59;
            if (sv.size() == 5 && sv.at(2) == ':')
                return parse2(sv.sliced(0, 2), hh) && parse2(sv.sliced(3, 2), mm) && hh <= 23 && mm <= 59;
            if (sv.size() == 8 && sv.at(2) == ':' && sv.at(5) == ':')
                return parse2(sv.sliced(0, 2), hh) && parse2(sv.sliced(3, 2), mm) && parse2(sv.sliced(6, 2), ss) &&
                       hh <= 23 && mm <= 59 && ss <= 59;
            return false;
        }

        static bool parse2(StringView sv, int& out) noexcept
        {
            if (sv.size() != 2)
                return false;
            const char a = sv.at(0), b = sv.at(1);
            if (a < '0' || a > '9' || b < '0' || b > '9')
                return false;
            out = (a - '0') * 10 + (b - '0');
            return true;
        }

        bool loadIanaZone(StringView zoneId)
        {
            if (zoneId.isEmpty() || zoneId.contains("..") || zoneId.contains('\\') ||
                zoneId.contains('\0') || zoneId.startsWith('/'))
            {
                return false;
            }
            const String zoneStr(zoneId);
            const String tzDir = Env::get("TZDIR");
            if (!tzDir.isEmpty() && loadTzifFile(tzDir + "/" + zoneStr, zoneId))
                return true;
            if (loadTzifFile("/usr/share/zoneinfo/" + zoneStr, zoneId))
                return true;
            if (loadTzifFile("/var/db/timezone/zoneinfo/" + zoneStr, zoneId))
                return true;
            if (loadTzifFile("/usr/lib/zoneinfo/" + zoneStr, zoneId))
                return true;
            return false;
        }

        bool loadTzifFile(StringView filePath, StringView zoneId)
        {
            File file(filePath, File::ReadOnly);
            if (!file.isOpen())
                return false;
            const ByteArray raw = file.readAllBytes();
            if (raw.size() < 44)
                return false;
            const auto* data = reinterpret_cast<const uint8*>(raw.constData());
            const sizetype len = raw.size();
            if (!raw.startsWith("TZif"))
                return false;
            const char ver = static_cast<char>(*(data + 4));
            const bool isV2Plus = (ver == '2' || ver == '3' || ver == '4');

            auto parseBlock = [&](sizetype headerOffset, bool wide64, sizetype& nextOffset) -> bool
            {
                if (headerOffset + 44 > len ||
                    !ByteArrayView(raw.constData() + headerOffset, len - headerOffset).startsWith("TZif"))
                    return false;
                const uint32 tzh_ttisutcnt = readBE32(data + headerOffset + 20);
                const uint32 tzh_ttisstdcnt = readBE32(data + headerOffset + 24);
                const uint32 tzh_leapcnt = readBE32(data + headerOffset + 28);
                const uint32 tzh_timecnt = readBE32(data + headerOffset + 32);
                const uint32 tzh_typecnt = readBE32(data + headerOffset + 36);
                const uint32 tzh_charcnt = readBE32(data + headerOffset + 40);
                if (tzh_typecnt == 0 || tzh_typecnt > 4096 || tzh_timecnt > 100000 || tzh_charcnt > 65536)
                    return false;

                const sizetype timeSize = wide64 ? 8 : 4;
                const sizetype leapSize = wide64 ? 12 : 8;
                sizetype p = headerOffset + 44;
                const sizetype needed = static_cast<sizetype>(tzh_timecnt) * (timeSize + 1) +
                                        static_cast<sizetype>(tzh_typecnt) * 6 + static_cast<sizetype>(tzh_charcnt) +
                                        static_cast<sizetype>(tzh_leapcnt) * leapSize +
                                        static_cast<sizetype>(tzh_ttisstdcnt) + static_cast<sizetype>(tzh_ttisutcnt);
                if (p + needed > len)
                    return false;

                m_transitions.clear();
                m_transitions.reserve(tzh_timecnt);
                for (uint32 i = 0; i < tzh_timecnt; ++i)
                    m_transitions.append(
                        wide64 ? readBE64(data + p + i * 8)
                               : static_cast<int64>(static_cast<int32>(readBE32(data + p + i * 4)))
                    );
                p += static_cast<sizetype>(tzh_timecnt) * timeSize;

                m_typeIndices.clear();
                m_typeIndices.reserve(tzh_timecnt);
                for (uint32 i = 0; i < tzh_timecnt; ++i)
                    m_typeIndices.append(data[p + i]);
                p += tzh_timecnt;

                m_types.clear();
                m_types.reserve(tzh_typecnt);
                for (uint32 i = 0; i < tzh_typecnt; ++i)
                {
                    TzType tt;
                    tt.gmtoff = static_cast<int32>(readBE32(data + p + i * 6));
                    tt.isdst = (data[p + i * 6 + 4] != 0);
                    tt.abbrIndex = data[p + i * 6 + 5];
                    m_types.append(tt);
                }
                p += static_cast<sizetype>(tzh_typecnt) * 6;
                m_abbrevs = String(reinterpret_cast<const char*>(data + p), tzh_charcnt);
                nextOffset = headerOffset + 44 + needed;
                return true;
            };

            sizetype secondHeader = 0;
            if (!parseBlock(0, false, secondHeader))
                return false;
            if (isV2Plus && secondHeader + 44 <= len)
            {
                sizetype afterSecond = 0;
                parseBlock(secondHeader, true, afterSecond);
            }
            m_mode = Mode::IanaTzif;
            m_id = String(zoneId);
            m_valid = true;
            return true;
        }

        sizetype findTransitionIndex(int64 epochSecs) const noexcept
        {
            if (m_transitions.isEmpty() || epochSecs < m_transitions[0])
                return static_cast<sizetype>(-1);
            sizetype lo = 0, hi = m_transitions.size();
            while (lo + 1 < hi)
            {
                const sizetype mid = lo + (hi - lo) / 2;
                if (m_transitions[mid] <= epochSecs)
                    lo = mid;
                else
                    hi = mid;
            }
            return lo;
        }

        TzType lookupTzif(int64 epochSecs) const noexcept
        {
            if (m_types.isEmpty())
                return {};
            const sizetype lo = findTransitionIndex(epochSecs);
            if (lo == static_cast<sizetype>(-1))
            {
                for (sizetype i = 0; i < m_types.size(); ++i)
                {
                    if (!m_types[i].isdst)
                        return m_types[i];
                }
                return m_types[0];
            }
            const uint8 typeIdx = (lo < m_typeIndices.size()) ? m_typeIndices[lo] : 0;
            return (typeIdx < m_types.size()) ? m_types[typeIdx] : m_types[0];
        }

        static String formatUtcOffset(int offsetSeconds)
        {
            if (offsetSeconds == 0)
                return String("UTC");
            const char sign = (offsetSeconds < 0) ? '-' : '+';
            const int absSec = (offsetSeconds < 0) ? -offsetSeconds : offsetSeconds;
            const int hh = absSec / 3600;
            const int mm = (absSec % 3600) / 60;
            const int ss = absSec % 60;
            char buf[32]{};
            if (ss != 0)
                std::snprintf(buf, sizeof(buf), "UTC%c%02d:%02d:%02d", sign, hh, mm, ss);
            else
                std::snprintf(buf, sizeof(buf), "UTC%c%02d:%02d", sign, hh, mm);
            return String(buf);
        }

        int64 representativeEpochForTimeType(TimeType timeType) const noexcept
        {
            const int64 jan1 = civilToDays(2025, 1, 15) * 86400;
            const int64 jul1 = civilToDays(2025, 7, 15) * 86400;
            if (timeType == DaylightTime)
            {
                if (isDaylightTimeAtEpoch(jul1))
                    return jul1;
                if (isDaylightTimeAtEpoch(jan1))
                    return jan1;
                return jul1;
            }
            if (!isDaylightTimeAtEpoch(jan1))
                return jan1;
            if (!isDaylightTimeAtEpoch(jul1))
                return jul1;
            return jan1;
        }

        static bool hasTzifMagic(StringView filePath)
        {
            File f(filePath, File::ReadOnly);
            if (!f.isOpen())
                return false;
            const ByteArray hdr = f.readBytes(4);
            return hdr.size() == 4 && hdr[0] == 'T' && hdr[1] == 'Z' && hdr[2] == 'i' && hdr[3] == 'f';
        }

        static void scanZoneInfoDir(const String& dirPath, const String& prefix, Set<String>& out, int depth)
        {
            if (depth > 4 || dirPath.isEmpty())
                return;
#ifdef _WIN32
            const String pattern = dirPath + "\\*";
            const int wLen = MultiByteToWideChar(CP_UTF8, 0, pattern.c_str(), static_cast<int>(pattern.size()), nullptr, 0);
            if (wLen <= 0)
                return;
            std::wstring wPattern(static_cast<std::size_t>(wLen), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, pattern.c_str(), static_cast<int>(pattern.size()), wPattern.data(), wLen);

            WIN32_FIND_DATAW fd{};
            HANDLE hFind = FindFirstFileW(wPattern.c_str(), &fd);
            if (hFind == INVALID_HANDLE_VALUE)
                return;
            do
            {
                const int uLen = WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, nullptr, 0, nullptr, nullptr);
                if (uLen <= 1)
                    continue;
                String name(static_cast<sizetype>(uLen - 1), '\0');
                WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name.data(), uLen, nullptr, nullptr);
                if (name == "." || name == ".." || name.startsWith('.') || name.startsWith('+'))
                    continue;
                const String fullPath = dirPath + "/" + name;
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
                {
                    if (depth == 0 && (name == "posix" || name == "right"))
                        continue;
                    const String nextPrefix = prefix.isEmpty() ? name : (prefix + "/" + name);
                    scanZoneInfoDir(fullPath, nextPrefix, out, depth + 1);
                }
                else
                {
                    if (name == "localtime" || name == "posixrules" || name == "leapseconds" ||
                        name == "leap-seconds.list" || name == "tzdata.zi" || name == "SECURITY" ||
                        name.endsWith(".tab") || name.endsWith(".list"))
                    {
                        continue;
                    }
                    if (hasTzifMagic(fullPath))
                        out.insert(prefix.isEmpty() ? name : (prefix + "/" + name));
                }
            } while (FindNextFileW(hFind, &fd) != 0);
            FindClose(hFind);
#else
            DIR* dir = ::opendir(dirPath.c_str());
            if (!dir)
                return;
            while (struct dirent* ent = ::readdir(dir))
            {
                const String name(ent->d_name);
                if (name == "." || name == ".." || name.startsWith('.') || name.startsWith('+'))
                    continue;
                const String fullPath = dirPath + "/" + name;
                struct stat st{};
                if (::stat(fullPath.c_str(), &st) != 0)
                    continue;
                if (S_ISDIR(st.st_mode))
                {
                    if (depth == 0 && (name == "posix" || name == "right"))
                        continue;
                    const String nextPrefix = prefix.isEmpty() ? name : (prefix + "/" + name);
                    scanZoneInfoDir(fullPath, nextPrefix, out, depth + 1);
                }
                else if (S_ISREG(st.st_mode))
                {
                    if (name == "localtime" || name == "posixrules" || name == "leapseconds" ||
                        name == "leap-seconds.list" || name == "tzdata.zi" || name == "SECURITY" ||
                        name.endsWith(".tab") || name.endsWith(".list"))
                    {
                        continue;
                    }
                    if (hasTzifMagic(fullPath))
                        out.insert(prefix.isEmpty() ? name : (prefix + "/" + name));
                }
            }
            ::closedir(dir);
#endif
        }

        Mode m_mode = Mode::Invalid;
        String m_id;
        int m_fixedOffset = 0;
        bool m_valid = false;
        bool m_isSystemDefault = false;
        List<int64> m_transitions;
        List<uint8> m_typeIndices;
        List<TzType> m_types;
        String m_abbrevs;
    };
} // namespace Kite
