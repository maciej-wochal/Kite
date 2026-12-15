// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "DateTime.h"
#include "Json.h"
#include "Library.h"
#include "String.h"
#include "Thread.h"
#include "Timer.h"
#include "Variant.h"

#include <chrono>
#include <concepts>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <span>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#ifdef KITE_STATIC_SQL_DRIVERS
#ifdef KITE_ENABLE_SQLITE
#include <sqlite3.h>
#endif

#ifdef KITE_ENABLE_MYSQL
#include <mysql.h>
#endif

#ifdef KITE_ENABLE_POSTGRES
#include <libpq-fe.h>
#endif
#endif

namespace Kite
{
    struct HostName
    {
        String value;

        explicit HostName(String v) : value(std::move(v)) {}
    };

    struct DatabaseName
    {
        String value;

        explicit DatabaseName(String v) : value(std::move(v)) {}
    };

    struct UserName
    {
        String value;

        explicit UserName(String v) : value(std::move(v)) {}
    };

    struct Password
    {
        String value;

        explicit Password(String v) : value(std::move(v)) {}
    };

    struct Port
    {
        int value = 0;

        constexpr explicit Port(int p) noexcept : value(p) {}
    };

    struct PoolSize
    {
        int min = 1;
        int max = 8;

        constexpr PoolSize(int maxCount) noexcept : min(1), max(maxCount > 0 ? maxCount : 1) {}

        constexpr PoolSize(int minCount, int maxCount) noexcept
            : min(minCount >= 0 ? minCount : 0), max(maxCount > 0 ? maxCount : 1)
        {
        }
    };

    struct MaxIdleTime
    {
        int64 milliseconds = 0;

        constexpr explicit MaxIdleTime(int64 ms) noexcept : milliseconds(ms) {}

        template <typename Rep, typename Period>
        constexpr explicit MaxIdleTime(std::chrono::duration<Rep, Period> d) noexcept
            : milliseconds(std::chrono::duration_cast<std::chrono::milliseconds>(d).count())
        {
        }
    };

    struct MaxConnectionLifetime
    {
        int64 milliseconds = 0;

        constexpr explicit MaxConnectionLifetime(int64 ms) noexcept : milliseconds(ms) {}

        template <typename Rep, typename Period>
        constexpr explicit MaxConnectionLifetime(std::chrono::duration<Rep, Period> d) noexcept
            : milliseconds(std::chrono::duration_cast<std::chrono::milliseconds>(d).count())
        {
        }
    };

    struct AcquireTimeout
    {
        int64 milliseconds = 0;

        constexpr explicit AcquireTimeout(int64 ms) noexcept : milliseconds(ms) {}

        template <typename Rep, typename Period>
        constexpr explicit AcquireTimeout(std::chrono::duration<Rep, Period> d) noexcept
            : milliseconds(std::chrono::duration_cast<std::chrono::milliseconds>(d).count())
        {
        }
    };

    struct ConnectTimeout
    {
        int64 milliseconds = 0;

        constexpr explicit ConnectTimeout(int64 ms) noexcept : milliseconds(ms) {}

        template <typename Rep, typename Period>
        constexpr explicit ConnectTimeout(std::chrono::duration<Rep, Period> d) noexcept
            : milliseconds(std::chrono::duration_cast<std::chrono::milliseconds>(d).count())
        {
        }
    };

    struct AutoReconnect
    {
        bool value = true;

        constexpr explicit AutoReconnect(bool v = true) noexcept : value(v) {}
    };

    struct MaxRetryAttempts
    {
        int count = 3;

        constexpr explicit MaxRetryAttempts(int c) noexcept : count(c) {}
    };

    struct RetryForever
    {
        bool value = true;

        constexpr explicit RetryForever(bool v = true) noexcept : value(v) {}
    };

#ifndef KITE_SORT_ORDER_DEFINED
#define KITE_SORT_ORDER_DEFINED
    enum SortOrder
    {
        AscendingOrder = 0,
        DescendingOrder = 1
    };
#endif

    struct SqlError
    {
        enum ErrorType
        {
            NoError = 0,
            ConnectionError,
            StatementError,
            TransactionError,
            UnknownError
        };

        ErrorType type = NoError;
        String text;
        int nativeErrorCode = 0;
        bool connectionLost = false;

        bool isValid() const noexcept
        {
            return type != NoError;
        }
    };

    struct SqlConnectOptions
    {
        String driverName;
        String connectionName = "default";
        String hostName = "127.0.0.1";
        int port = 0;
        String databaseName;
        String userName;
        String password;
        int minPoolSize = 1;
        int maxPoolSize = 8;
        int64 maxIdleTimeMs = 10LL * 60LL * 1000LL;
        int64 maxLifetimeMs = 60LL * 60LL * 1000LL;
        int64 acquireTimeoutMs = 30LL * 1000LL;
        int64 connectTimeoutMs = 5000;
        int busyTimeoutMs = 5000;
        bool autoReconnect = true;
        int maxRetryAttempts = 3;
    };

    template <typename T> struct SqlColumn;

    class SqlRecord
    {
    public:
        SqlRecord() = default;

        explicit SqlRecord(std::shared_ptr<const StringList> sharedNames) : m_data(std::make_shared<Data>())
        {
            m_data->names = std::move(sharedNames);
        }

        void appendValue(Variant val)
        {
            detach();
            m_data->values.append(std::move(val));
        }

        void append(String name, Variant val)
        {
            detach();
            auto mutableNames = m_data->names ? std::make_shared<StringList>(*m_data->names)
                                              : std::make_shared<StringList>();
            mutableNames->append(std::move(name));
            m_data->names = std::move(mutableNames);
            m_data->values.append(std::move(val));
        }

        int count() const noexcept
        {
            return m_data ? m_data->values.count() : 0;
        }

        bool isEmpty() const noexcept
        {
            return count() == 0;
        }

        String fieldName(int index) const
        {
            if (!m_data || !m_data->names || index < 0 || index >= m_data->names->count())
                return {};
            return (*m_data->names)[index];
        }

        int indexOf(StringView name) const
        {
            if (!m_data || !m_data->names)
                return -1;
            for (int i = 0; i < m_data->names->count(); ++i)
            {
                if ((*m_data->names)[i].compare(name, CaseInsensitive) == 0)
                    return i;
            }
            return -1;
        }

        bool contains(StringView name) const
        {
            return indexOf(name) >= 0;
        }

        Variant value(int index) const
        {
            if (!m_data || index < 0 || index >= m_data->values.count())
                return {};
            return m_data->values[index];
        }

        Variant value(StringView name) const
        {
            return value(indexOf(name));
        }

        Variant operator[](int index) const
        {
            return value(index);
        }

        Variant operator[](StringView name) const
        {
            return value(name);
        }

        template <typename T> T operator[](const SqlColumn<T>& col) const;

        DateTime dateTime(int index) const;
        DateTime dateTime(StringView name) const { return dateTime(indexOf(name)); }
        Date date(int index) const;
        Date date(StringView name) const { return date(indexOf(name)); }
        Time time(int index) const;
        Time time(StringView name) const { return time(indexOf(name)); }

        void setQualifiedNames(std::shared_ptr<const StringList> qNames)
        {
            detach();
            m_data->qualifiedNames = std::move(qNames);
        }

        int indexOfQualified(StringView qualifiedName, StringView fallbackName) const
        {
            if (m_data && m_data->qualifiedNames && !qualifiedName.isEmpty())
            {
                for (int i = 0; i < m_data->qualifiedNames->count(); ++i)
                {
                    if ((*m_data->qualifiedNames)[i].compare(qualifiedName, CaseInsensitive) == 0)
                        return i;
                }
            }
            return indexOf(fallbackName);
        }

        Map<String, Variant> toMap() const
        {
            Map<String, Variant> map;
            if (!m_data || !m_data->names)
                return map;
            const int n = std::min(m_data->names->count(), m_data->values.count());
            for (int i = 0; i < n; ++i)
                map.insert((*m_data->names)[i], m_data->values[i]);
            return map;
        }

        std::map<String, Variant> toStdMap() const
        {
            const auto m = toMap();
            return std::map<String, Variant>(m.begin(), m.end());
        }

        std::unordered_map<String, Variant> toStdUnorderedMap() const
        {
            std::unordered_map<String, Variant> map;
            if (!m_data || !m_data->names)
                return map;
            const int n = std::min(m_data->names->count(), m_data->values.count());
            map.reserve(static_cast<std::size_t>(n));
            for (int i = 0; i < n; ++i)
                map.emplace((*m_data->names)[i], m_data->values[i]);
            return map;
        }

        JsonObject toJson() const
        {
            JsonObject obj;
            if (!m_data || !m_data->names)
                return obj;
            const int n = std::min(m_data->names->count(), m_data->values.count());
            for (int i = 0; i < n; ++i)
                obj.insert((*m_data->names)[i], JsonValue::fromVariant(m_data->values[i]));
            return obj;
        }

        template <typename T> T to() const
        {
            return T::fromSql(*this);
        }

    private:
        struct Data
        {
            std::shared_ptr<const StringList> names;
            std::shared_ptr<const StringList> qualifiedNames;
            List<Variant> values;
        };

        void detach()
        {
            if (!m_data)
                m_data = std::make_shared<Data>();
            else if (m_data.use_count() > 1)
                m_data = std::make_shared<Data>(*m_data);
        }

        std::shared_ptr<Data> m_data;
    };

    struct SqlExecutionResult
    {
        bool ok = false;
        SqlError error;
        List<SqlRecord> rows;
        int64 rowsAffected = 0;
        Variant lastInsertId;
    };

    struct SqlMigrationStep
    {
        int64 version = 0;
        StringView sql;
    };

    class SqlDriverConnection
    {
    public:
        virtual ~SqlDriverConnection() = default;
        virtual bool open(const SqlConnectOptions& opts, SqlError& outError) = 0;
        virtual void close() = 0;
        virtual bool isOpen() const = 0;
        virtual bool ping() = 0;
        virtual SqlExecutionResult execute(StringView sql, const List<Variant>& params) = 0;
        virtual bool beginTransaction(SqlError& outError) = 0;
        virtual bool commitTransaction(SqlError& outError) = 0;
        virtual bool rollbackTransaction(SqlError& outError) = 0;
    };

    namespace SqlDetail
    {
        constexpr bool isValidIdentifier(StringView ident) noexcept
        {
            if (ident.isEmpty())
                return false;
            bool prevDot = true;
            for (sizetype i = 0; i < ident.size(); ++i)
            {
                const char c = ident[i];
                const bool isAlpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
                const bool isDigit = (c >= '0' && c <= '9');
                if (c == '.')
                {
                    if (prevDot || i + 1 == ident.size())
                        return false;
                    prevDot = true;
                    continue;
                }
                if (prevDot && isDigit)
                    return false;
                if (!isAlpha && !isDigit)
                    return false;
                prevDot = false;
            }
            return true;
        }

        constexpr bool isValidTableRef(StringView ref) noexcept
        {
            if (ref.isEmpty())
                return false;
            sizetype spacePos = StringView::npos;
            for (sizetype i = 0; i < ref.size(); ++i)
            {
                if (ref[i] == ' ')
                {
                    if (spacePos != StringView::npos)
                        return false;
                    spacePos = i;
                }
            }
            if (spacePos == StringView::npos)
                return isValidIdentifier(ref);
            if (spacePos == 0 || spacePos + 1 >= ref.size())
                return false;
            return isValidIdentifier(ref.left(spacePos)) && isValidIdentifier(ref.sliced(spacePos + 1));
        }
    } // namespace SqlDetail

    namespace SqlDetail
    {
        template <typename T>
        concept RvalueOwningString = !std::is_lvalue_reference_v<T> &&
            (std::same_as<std::remove_cvref_t<T>, String> || std::same_as<std::remove_cvref_t<T>, std::string>);

        inline void appendSubsecondDigits(String& out, int64 microsInSecond, int fractionalPrecision)
        {
            if (fractionalPrecision <= 0)
                return;
            if (fractionalPrecision > 6)
                fractionalPrecision = 6;
            const int64 clamped = (microsInSecond < 0) ? 0 : (microsInSecond > 999999 ? 999999 : microsInSecond);
            out.append('.');
            int64 div = 100000;
            for (int i = 0; i < fractionalPrecision; ++i)
            {
                out.append(static_cast<char>('0' + (clamped / div) % 10));
                div /= 10;
            }
        }

        inline Variant dateTimeToSqlVariant(const DateTime& dt, int fractionalPrecision = 3)
        {
            if (!dt.isValid())
                return Variant();
            const DateTime utcDt = dt.toUTC();
            String base = utcDt.toString("yyyy-MM-dd HH:mm:ss");
            if (fractionalPrecision <= 0)
                return Variant(std::move(base));

            const auto totalUs =
                std::chrono::duration_cast<std::chrono::microseconds>(utcDt.toTimePoint().time_since_epoch()).count();
            int64 microsInSec = totalUs % 1000000LL;
            if (microsInSec < 0)
                microsInSec += 1000000LL;
            appendSubsecondDigits(base, microsInSec, fractionalPrecision);
            return Variant(std::move(base));
        }

        inline DateTime dateTimeFromSqlVariant(const Variant& v)
        {
            if (!v.isValid() || v.isNull())
                return DateTime();
            const String raw = v.toString().trimmed();
            if (raw.isEmpty())
                return DateTime();
            DateTime parsed = DateTime::fromIsoString(raw);
            if (!parsed.isValid())
                return DateTime();

            if (parsed.timeSpec() == TimeSpec::LocalTime)
                parsed.setTimeSpec(TimeSpec::UTC);

            const sizetype dotPos = raw.indexOf('.');
            if (dotPos != String::npos)
            {
                sizetype p = dotPos + 1;
                int subMsMicros = 0;
                int scale = 100;
                int digitIdx = 0;
                while (p < raw.size() && raw[p] >= '0' && raw[p] <= '9')
                {
                    if (digitIdx >= 3 && digitIdx < 6)
                    {
                        subMsMicros += (raw[p] - '0') * scale;
                        scale /= 10;
                    }
                    ++digitIdx;
                    ++p;
                }
                if (subMsMicros > 0)
                    parsed.setTime(parsed.toTimePoint() + std::chrono::microseconds(subMsMicros));
            }
            return parsed;
        }

        inline Variant dateToSqlVariant(const Date& d)
        {
            return d.isValid() ? Variant(d.toString(DateFormat::ISODate)) : Variant();
        }

        inline Date dateFromSqlVariant(const Variant& v)
        {
            if (!v.isValid() || v.isNull())
                return Date();
            const String raw = v.toString().trimmed();
            return (raw.size() >= 10) ? Date::fromString(raw.left(10), DateFormat::ISODate) : Date();
        }

        inline Variant timeToSqlVariant(const Time& t, int fractionalPrecision = 3)
        {
            if (!t.isValid())
                return Variant();
            String base = t.toString("HH:mm:ss");
            if (fractionalPrecision <= 0)
                return Variant(std::move(base));
            appendSubsecondDigits(base, static_cast<int64>(t.msec()) * 1000LL, fractionalPrecision);
            return Variant(std::move(base));
        }

        inline Time timeFromSqlVariant(const Variant& v)
        {
            if (!v.isValid() || v.isNull())
                return Time();
            String raw = v.toString().trimmed();
            if (raw.isEmpty())
                return Time();
            if (raw.size() >= 19 && raw[4] == '-' && raw[7] == '-' &&
                (raw[10] == ' ' || raw[10] == 'T' || raw[10] == 't'))
            {
                raw = raw.mid(11);
            }
            return Time::fromString(raw, DateFormat::ISODateWithMs);
        }

        inline Variant reformatTemporalVariant(const Variant& v, int targetPrecision, bool isTimeOnly)
        {
            if (!v.isValid() || v.isNull())
                return v;
            const int prec = targetPrecision < 0 ? 3 : (targetPrecision > 6 ? 6 : targetPrecision);
            if (isTimeOnly)
            {
                const Time t = timeFromSqlVariant(v);
                return t.isValid() ? timeToSqlVariant(t, prec) : v;
            }
            const DateTime dt = dateTimeFromSqlVariant(v);
            return dt.isValid() ? dateTimeToSqlVariant(dt, prec) : v;
        }

        inline int parseTemporalPrecisionFromSqlType(StringView rawSqlType, StringView driverName)
        {
            const String t = rawSqlType.trimmed().toUpper();
            if (t.isEmpty())
                return 3;
            if (t == "DATE" || t.startsWith("DATE ") || t.startsWith("DATE("))
                return 0;

            const bool isTemporal = t.contains("DATETIME") || t.contains("TIMESTAMP") ||
                                    t == "TIME" || t.startsWith("TIME ") || t.startsWith("TIME(") ||
                                    t.startsWith("TIMETZ");
            if (!isTemporal)
                return -1;

            const sizetype openParen = t.indexOf('(');
            const sizetype closeParen = (openParen != String::npos) ? t.indexOf(')', openParen + 1) : String::npos;
            if (openParen != String::npos && closeParen != String::npos && closeParen > openParen + 1)
            {
                bool ok = false;
                const int parsed = t.mid(openParen + 1, closeParen - openParen - 1).trimmed().toInt(&ok);
                if (ok && parsed >= 0)
                    return parsed > 6 ? 6 : parsed;
            }

            const String drv = driverName.trimmed().toUpper();
            if (drv.contains("MYSQL"))
                return 0;
            if (drv.contains("PSQL") || drv.contains("POSTGRES"))
                return 6;
            return 3;
        }

        template <typename T>
        inline Variant toSqlBoundVariant(const T& val)
        {
            using Decayed = std::remove_cvref_t<T>;
            if constexpr (std::is_same_v<Decayed, DateTime>)
                return dateTimeToSqlVariant(val, 3);
            else if constexpr (std::is_same_v<Decayed, Date>)
                return dateToSqlVariant(val);
            else if constexpr (std::is_same_v<Decayed, Time>)
                return timeToSqlVariant(val, 3);
            else if constexpr (std::is_same_v<Decayed, std::nullopt_t> || std::is_same_v<Decayed, std::nullptr_t>)
                return Variant();
            else
                return Variant(val);
        }

        template <typename T>
        inline Variant toSqlBoundVariant(const std::optional<T>& opt)
        {
            return opt.has_value() ? toSqlBoundVariant(*opt) : Variant();
        }
    } // namespace SqlDetail

    struct SqlValidatedIdent
    {
        StringView value{};
        bool valid = false;

        constexpr SqlValidatedIdent() noexcept = default;
        constexpr explicit SqlValidatedIdent(StringView raw) noexcept
            : value(raw.trimmed()), valid(SqlDetail::isValidIdentifier(value))
        {
        }
        template <SqlDetail::RvalueOwningString S>
        explicit SqlValidatedIdent(S&&) = delete;

        constexpr StringView view() const noexcept { return valid ? value : StringView{}; }
        constexpr bool isValid() const noexcept { return valid; }
        constexpr explicit operator bool() const noexcept { return valid; }
    };

    struct SqlValidatedTableRef
    {
        StringView value{};
        bool valid = false;

        constexpr SqlValidatedTableRef() noexcept = default;
        constexpr explicit SqlValidatedTableRef(StringView raw) noexcept
            : value(raw.trimmed()), valid(SqlDetail::isValidTableRef(value))
        {
        }
        template <SqlDetail::RvalueOwningString S>
        explicit SqlValidatedTableRef(S&&) = delete;

        constexpr StringView view() const noexcept { return valid ? value : StringView{}; }
        constexpr bool isValid() const noexcept { return valid; }
        constexpr explicit operator bool() const noexcept { return valid; }
    };

    namespace Sql
    {
        struct IdentToken
        {
            String value;
            bool valid = false;
        };

        struct RawToken
        {
            String value;
        };

        inline IdentToken ident(StringView name)
        {
            const StringView trimmed = name.trimmed();
            return IdentToken{trimmed.toString(), SqlDetail::isValidIdentifier(trimmed)};
        }

        inline RawToken raw(StringView sqlFragment)
        {
            return RawToken{sqlFragment.toString()};
        }

        inline Variant toSqlVariant(const DateTime& dt, int fractionalPrecision = 3)
        {
            return SqlDetail::dateTimeToSqlVariant(dt, fractionalPrecision);
        }

        inline Variant toSqlVariant(const Date& d)
        {
            return SqlDetail::dateToSqlVariant(d);
        }

        inline Variant toSqlVariant(const Time& t, int fractionalPrecision = 3)
        {
            return SqlDetail::timeToSqlVariant(t, fractionalPrecision);
        }

        inline DateTime parseDateTime(const Variant& v)
        {
            return SqlDetail::dateTimeFromSqlVariant(v);
        }

        inline Date parseDate(const Variant& v)
        {
            return SqlDetail::dateFromSqlVariant(v);
        }

        inline Time parseTime(const Variant& v)
        {
            return SqlDetail::timeFromSqlVariant(v);
        }
    } // namespace Sql
} // namespace Kite

namespace Kite
{
    namespace SqlDetail
    {
#ifdef KITE_ENABLE_SQLITE
#ifndef KITE_STATIC_SQL_DRIVERS
        struct sqlite3;
        struct sqlite3_stmt;
        using sqlite3_int64 = int64;
        using sqlite3_destructor_type = void (*)(void*);

        inline constexpr int SQLITE_OK = 0;
        inline constexpr int SQLITE_BUSY = 5;
        inline constexpr int SQLITE_LOCKED = 6;
        inline constexpr int SQLITE_ROW = 100;
        inline constexpr int SQLITE_DONE = 101;
        inline constexpr int SQLITE_INTEGER = 1;
        inline constexpr int SQLITE_FLOAT = 2;
        inline constexpr int SQLITE_TEXT = 3;
        inline constexpr int SQLITE_BLOB = 4;
        inline constexpr int SQLITE_NULL = 5;
        inline constexpr int SQLITE_OPEN_READWRITE = 0x00000002;
        inline constexpr int SQLITE_OPEN_CREATE = 0x00000004;
        inline constexpr int SQLITE_OPEN_URI = 0x00000040;
        inline constexpr int SQLITE_OPEN_FULLMUTEX = 0x00010000;

        inline sqlite3_destructor_type sqliteTransientDestructor() noexcept
        {
            return reinterpret_cast<sqlite3_destructor_type>(~static_cast<decltype(sizeof(0))>(0));
        }
#define SQLITE_TRANSIENT (::Kite::SqlDetail::sqliteTransientDestructor())
#endif

        struct SqliteApi
        {
            bool loaded = false;
            String loadError;
            Library* lib = nullptr;

            int (*open_v2)(const char*, sqlite3**, int, const char*) = nullptr;
            int (*close_v2)(sqlite3*) = nullptr;
            const char* (*errmsg)(sqlite3*) = nullptr;
            int (*busy_timeout)(sqlite3*, int) = nullptr;
            int (*exec)(sqlite3*, const char*, int (*)(void*, int, char**, char**), void*, char**) = nullptr;
            int (*prepare_v2)(sqlite3*, const char*, int, sqlite3_stmt**, const char**) = nullptr;
            int (*finalize)(sqlite3_stmt*) = nullptr;
            int (*bind_null)(sqlite3_stmt*, int) = nullptr;
            int (*bind_int)(sqlite3_stmt*, int, int) = nullptr;
            int (*bind_int64)(sqlite3_stmt*, int, sqlite3_int64) = nullptr;
            int (*bind_double)(sqlite3_stmt*, int, double) = nullptr;
            int (*bind_blob)(sqlite3_stmt*, int, const void*, int, sqlite3_destructor_type) = nullptr;
            int (*bind_text)(sqlite3_stmt*, int, const char*, int, sqlite3_destructor_type) = nullptr;
            int (*column_count)(sqlite3_stmt*) = nullptr;
            const char* (*column_name)(sqlite3_stmt*, int) = nullptr;
            int (*step)(sqlite3_stmt*) = nullptr;
            int (*column_type)(sqlite3_stmt*, int) = nullptr;
            sqlite3_int64 (*column_int64)(sqlite3_stmt*, int) = nullptr;
            double (*column_double)(sqlite3_stmt*, int) = nullptr;
            const void* (*column_blob)(sqlite3_stmt*, int) = nullptr;
            const unsigned char* (*column_text)(sqlite3_stmt*, int) = nullptr;
            int (*column_bytes)(sqlite3_stmt*, int) = nullptr;
            int (*changes)(sqlite3*) = nullptr;
            sqlite3_int64 (*last_insert_rowid)(sqlite3*) = nullptr;
        };

        inline const SqliteApi& sqliteApi()
        {
            static SqliteApi api;
            static std::once_flag once;
            static Mutex initMutex;
            std::call_once(
                once,
                [&]()
                {
                    MutexLocker lock(initMutex);
#ifdef KITE_STATIC_SQL_DRIVERS
                    api.open_v2 = &::sqlite3_open_v2;
                    api.close_v2 = &::sqlite3_close_v2;
                    api.errmsg = &::sqlite3_errmsg;
                    api.busy_timeout = &::sqlite3_busy_timeout;
                    api.exec = &::sqlite3_exec;
                    api.prepare_v2 = &::sqlite3_prepare_v2;
                    api.finalize = &::sqlite3_finalize;
                    api.bind_null = &::sqlite3_bind_null;
                    api.bind_int = &::sqlite3_bind_int;
                    api.bind_int64 = &::sqlite3_bind_int64;
                    api.bind_double = &::sqlite3_bind_double;
                    api.bind_blob = &::sqlite3_bind_blob;
                    api.bind_text = &::sqlite3_bind_text;
                    api.column_count = &::sqlite3_column_count;
                    api.column_name = &::sqlite3_column_name;
                    api.step = &::sqlite3_step;
                    api.column_type = &::sqlite3_column_type;
                    api.column_int64 = &::sqlite3_column_int64;
                    api.column_double = &::sqlite3_column_double;
                    api.column_blob = &::sqlite3_column_blob;
                    api.column_text = &::sqlite3_column_text;
                    api.column_bytes = &::sqlite3_column_bytes;
                    api.changes = &::sqlite3_changes;
                    api.last_insert_rowid = &::sqlite3_last_insert_rowid;
                    api.loaded = true;
#else
                    api.lib = new Library();
                    const char* candidates[] = {"libsqlite3.so.0", "libsqlite3.so", "sqlite3.dll", "libsqlite3.dylib", "sqlite3"};
                    String lastErr;
                    for (const char* name : candidates)
                    {
                        api.lib->setFileName(String(name));
                        if (!api.lib->load())
                        {
                            lastErr = api.lib->errorString();
                            continue;
                        }
                        api.open_v2 = api.lib->resolve<decltype(api.open_v2)>("sqlite3_open_v2");
                        api.close_v2 = api.lib->resolve<decltype(api.close_v2)>("sqlite3_close_v2");
                        api.errmsg = api.lib->resolve<decltype(api.errmsg)>("sqlite3_errmsg");
                        api.busy_timeout = api.lib->resolve<decltype(api.busy_timeout)>("sqlite3_busy_timeout");
                        api.exec = api.lib->resolve<decltype(api.exec)>("sqlite3_exec");
                        api.prepare_v2 = api.lib->resolve<decltype(api.prepare_v2)>("sqlite3_prepare_v2");
                        api.finalize = api.lib->resolve<decltype(api.finalize)>("sqlite3_finalize");
                        api.bind_null = api.lib->resolve<decltype(api.bind_null)>("sqlite3_bind_null");
                        api.bind_int = api.lib->resolve<decltype(api.bind_int)>("sqlite3_bind_int");
                        api.bind_int64 = api.lib->resolve<decltype(api.bind_int64)>("sqlite3_bind_int64");
                        api.bind_double = api.lib->resolve<decltype(api.bind_double)>("sqlite3_bind_double");
                        api.bind_blob = api.lib->resolve<decltype(api.bind_blob)>("sqlite3_bind_blob");
                        api.bind_text = api.lib->resolve<decltype(api.bind_text)>("sqlite3_bind_text");
                        api.column_count = api.lib->resolve<decltype(api.column_count)>("sqlite3_column_count");
                        api.column_name = api.lib->resolve<decltype(api.column_name)>("sqlite3_column_name");
                        api.step = api.lib->resolve<decltype(api.step)>("sqlite3_step");
                        api.column_type = api.lib->resolve<decltype(api.column_type)>("sqlite3_column_type");
                        api.column_int64 = api.lib->resolve<decltype(api.column_int64)>("sqlite3_column_int64");
                        api.column_double = api.lib->resolve<decltype(api.column_double)>("sqlite3_column_double");
                        api.column_blob = api.lib->resolve<decltype(api.column_blob)>("sqlite3_column_blob");
                        api.column_text = api.lib->resolve<decltype(api.column_text)>("sqlite3_column_text");
                        api.column_bytes = api.lib->resolve<decltype(api.column_bytes)>("sqlite3_column_bytes");
                        api.changes = api.lib->resolve<decltype(api.changes)>("sqlite3_changes");
                        api.last_insert_rowid = api.lib->resolve<decltype(api.last_insert_rowid)>("sqlite3_last_insert_rowid");

                        if (api.open_v2 && api.close_v2 && api.errmsg && api.busy_timeout && api.exec &&
                            api.prepare_v2 && api.finalize && api.bind_null && api.bind_int && api.bind_int64 &&
                            api.bind_double && api.bind_blob && api.bind_text && api.column_count &&
                            api.column_name && api.step && api.column_type && api.column_int64 &&
                            api.column_double && api.column_blob && api.column_text && api.column_bytes &&
                            api.changes && api.last_insert_rowid)
                        {
                            api.loaded = true;
                            api.loadError.clear();
                            return;
                        }
                        lastErr = api.lib->errorString();
                        api.lib->unload();
                    }
                    api.loadError = lastErr.isEmpty()
                                        ? String("SQLite3 runtime library could not be loaded")
                                        : ("SQLite3 runtime library could not be loaded: " + lastErr);
#endif
                }
            );
            return api;
        }

        class SqliteDriverConnection final : public SqlDriverConnection
        {
        public:
            ~SqliteDriverConnection() override
            {
                close();
            }

            bool open(const SqlConnectOptions& opts, SqlError& outError) override
            {
                close();
                const SqliteApi& api = sqliteApi();
                if (!api.loaded)
                {
                    outError.type = SqlError::ConnectionError;
                    outError.text = api.loadError;
                    return false;
                }
                const String target = opts.databaseName.isEmpty() ? String(":memory:") : opts.databaseName;
                const int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX | SQLITE_OPEN_URI;
                const int rc = api.open_v2(target.c_str(), &m_db, flags, nullptr);
                if (rc != SQLITE_OK)
                {
                    outError.type = SqlError::ConnectionError;
                    outError.nativeErrorCode = rc;
                    outError.text = m_db ? String(api.errmsg(m_db)) : String("sqlite3_open_v2 failed");
                    close();
                    return false;
                }
                if (opts.busyTimeoutMs > 0)
                    api.busy_timeout(m_db, opts.busyTimeoutMs);
                api.exec(m_db, "PRAGMA foreign_keys = ON;", nullptr, nullptr, nullptr);
                return true;
            }

            void close() override
            {
                if (m_db)
                {
                    sqliteApi().close_v2(m_db);
                    m_db = nullptr;
                }
            }

            bool isOpen() const override
            {
                return m_db != nullptr;
            }

            bool ping() override
            {
                if (!m_db)
                    return false;
                return sqliteApi().exec(m_db, "SELECT 1;", nullptr, nullptr, nullptr) == SQLITE_OK;
            }

            SqlExecutionResult execute(StringView sql, const List<Variant>& params) override
            {
                SqlExecutionResult res;
                const SqliteApi& api = sqliteApi();
                if (!m_db || !api.loaded)
                {
                    res.error.type = SqlError::ConnectionError;
                    res.error.text = "SQLite database is not open";
                    res.error.connectionLost = true;
                    return res;
                }

                sqlite3_stmt* stmt = nullptr;
                const int prepRc = api.prepare_v2(m_db, sql.data(), static_cast<int>(sql.size()), &stmt, nullptr);
                if (prepRc != SQLITE_OK || !stmt)
                {
                    res.error.type = SqlError::StatementError;
                    res.error.nativeErrorCode = prepRc;
                    res.error.text = api.errmsg(m_db);
                    return res;
                }

                struct StmtGuard
                {
                    const SqliteApi* fn;
                    sqlite3_stmt* s;

                    ~StmtGuard()
                    {
                        if (s && fn)
                            fn->finalize(s);
                    }
                } guard{&api, stmt};

                for (int i = 0; i < params.count(); ++i)
                {
                    const int bindIdx = i + 1;
                    const Variant& v = params[i];
                    int bindRc = SQLITE_OK;
                    if (!v.isValid() || v.isNull())
                    {
                        bindRc = api.bind_null(stmt, bindIdx);
                    }
                    else if (v.isBool())
                    {
                        bindRc = api.bind_int(stmt, bindIdx, v.toBool() ? 1 : 0);
                    }
                    else if (v.isInt() || v.isUInt())
                    {
                        bindRc = api.bind_int64(stmt, bindIdx, static_cast<sqlite3_int64>(v.toLongLong()));
                    }
                    else if (v.isDouble())
                    {
                        bindRc = api.bind_double(stmt, bindIdx, v.toDouble());
                    }
                    else if (v.isByteArray())
                    {
                        const ByteArray ba = v.toByteArray();
                        bindRc = api.bind_blob(
                            stmt, bindIdx, ba.constData(), static_cast<int>(ba.size()), SQLITE_TRANSIENT
                        );
                    }
                    else
                    {
                        const String s = v.toString();
                        bindRc = api.bind_text(
                            stmt, bindIdx, s.c_str(), static_cast<int>(s.size()), SQLITE_TRANSIENT
                        );
                    }

                    if (bindRc != SQLITE_OK)
                    {
                        res.error.type = SqlError::StatementError;
                        res.error.nativeErrorCode = bindRc;
                        res.error.text = api.errmsg(m_db);
                        return res;
                    }
                }

                const int colCount = api.column_count(stmt);
                std::shared_ptr<StringList> sharedCols;
                if (colCount > 0)
                {
                    sharedCols = std::make_shared<StringList>();
                    for (int c = 0; c < colCount; ++c)
                    {
                        const char* rawName = api.column_name(stmt, c);
                        sharedCols->append(rawName ? String(rawName) : String::number(c));
                    }
                }

                while (true)
                {
                    const int stepRc = api.step(stmt);
                    if (stepRc == SQLITE_ROW)
                    {
                        SqlRecord rec(sharedCols);
                        for (int c = 0; c < colCount; ++c)
                        {
                            const int colType = api.column_type(stmt, c);
                            if (colType == SQLITE_NULL)
                            {
                                rec.appendValue(Variant());
                            }
                            else if (colType == SQLITE_INTEGER)
                            {
                                rec.appendValue(Variant(static_cast<int64>(api.column_int64(stmt, c))));
                            }
                            else if (colType == SQLITE_FLOAT)
                            {
                                rec.appendValue(Variant(api.column_double(stmt, c)));
                            }
                            else if (colType == SQLITE_BLOB)
                            {
                                const void* blobPtr = api.column_blob(stmt, c);
                                const int blobLen = api.column_bytes(stmt, c);
                                ByteArray ba;
                                if (blobPtr && blobLen > 0)
                                    ba = ByteArray(static_cast<const char*>(blobPtr), blobLen);
                                rec.appendValue(Variant(std::move(ba)));
                            }
                            else
                            {
                                const unsigned char* txt = api.column_text(stmt, c);
                                const int txtLen = api.column_bytes(stmt, c);
                                String s;
                                if (txt && txtLen > 0)
                                    s = String(reinterpret_cast<const char*>(txt), txtLen);
                                rec.appendValue(Variant(std::move(s)));
                            }
                        }
                        res.rows.append(std::move(rec));
                    }
                    else if (stepRc == SQLITE_DONE)
                    {
                        res.ok = true;
                        res.rowsAffected = api.changes(m_db);
                        const sqlite3_int64 lastId = api.last_insert_rowid(m_db);
                        if (lastId > 0)
                            res.lastInsertId = Variant(static_cast<int64>(lastId));
                        break;
                    }
                    else
                    {
                        res.error.type = SqlError::StatementError;
                        res.error.nativeErrorCode = stepRc;
                        res.error.text = api.errmsg(m_db);
                        res.error.connectionLost = (stepRc == SQLITE_BUSY || stepRc == SQLITE_LOCKED);
                        break;
                    }
                }

                return res;
            }

            bool beginTransaction(SqlError& outError) override
            {
                auto r = execute("BEGIN IMMEDIATE TRANSACTION;", {});
                outError = r.error;
                return r.ok;
            }

            bool commitTransaction(SqlError& outError) override
            {
                auto r = execute("COMMIT;", {});
                outError = r.error;
                return r.ok;
            }

            bool rollbackTransaction(SqlError& outError) override
            {
                auto r = execute("ROLLBACK;", {});
                outError = r.error;
                return r.ok;
            }

        private:
            sqlite3* m_db = nullptr;
        };
#ifndef KITE_STATIC_SQL_DRIVERS
#undef SQLITE_TRANSIENT
#endif
#endif
    } // namespace SqlDetail
} // namespace Kite

namespace Kite
{
    namespace SqlDetail
    {
#ifdef KITE_ENABLE_MYSQL
#ifndef KITE_STATIC_SQL_DRIVERS
        struct MYSQL;
        struct MYSQL_RES;
        struct MYSQL_FIELD
        {
            char* name;
        };
        using MYSQL_ROW = char**;
        using my_ulonglong = unsigned long long;

        enum mysql_option
        {
            MYSQL_OPT_CONNECT_TIMEOUT = 0,
            MYSQL_SET_CHARSET_NAME = 7
        };
#endif

        struct MysqlApi
        {
            bool loaded = false;
            String loadError;
            Library* lib = nullptr;

            MYSQL* (*init)(MYSQL*) = nullptr;
            int (*options)(MYSQL*, mysql_option, const void*) = nullptr;
            MYSQL* (*real_connect)(MYSQL*, const char*, const char*, const char*, const char*, unsigned int, const char*, unsigned long) = nullptr;
            unsigned int (*errno_fn)(MYSQL*) = nullptr;
            const char* (*error)(MYSQL*) = nullptr;
            void (*close)(MYSQL*) = nullptr;
            int (*ping)(MYSQL*) = nullptr;
            int (*real_query)(MYSQL*, const char*, unsigned long) = nullptr;
            my_ulonglong (*affected_rows)(MYSQL*) = nullptr;
            my_ulonglong (*insert_id)(MYSQL*) = nullptr;
            MYSQL_RES* (*store_result)(MYSQL*) = nullptr;
            unsigned int (*num_fields)(MYSQL_RES*) = nullptr;
            MYSQL_FIELD* (*fetch_field_direct)(MYSQL_RES*, unsigned int) = nullptr;
            MYSQL_ROW (*fetch_row)(MYSQL_RES*) = nullptr;
            unsigned long* (*fetch_lengths)(MYSQL_RES*) = nullptr;
            void (*free_result)(MYSQL_RES*) = nullptr;
            unsigned long (*real_escape_string)(MYSQL*, char*, const char*, unsigned long) = nullptr;
        };

        inline const MysqlApi& mysqlApi()
        {
            static MysqlApi api;
            static std::once_flag once;
            static Mutex initMutex;
            std::call_once(
                once,
                [&]()
                {
                    MutexLocker lock(initMutex);
#ifdef KITE_STATIC_SQL_DRIVERS
                    api.init = &::mysql_init;
                    api.options = &::mysql_options;
                    api.real_connect = &::mysql_real_connect;
                    api.errno_fn = &::mysql_errno;
                    api.error = &::mysql_error;
                    api.close = &::mysql_close;
                    api.ping = &::mysql_ping;
                    api.real_query = &::mysql_real_query;
                    api.affected_rows = &::mysql_affected_rows;
                    api.insert_id = &::mysql_insert_id;
                    api.store_result = &::mysql_store_result;
                    api.num_fields = &::mysql_num_fields;
                    api.fetch_field_direct = &::mysql_fetch_field_direct;
                    api.fetch_row = &::mysql_fetch_row;
                    api.fetch_lengths = &::mysql_fetch_lengths;
                    api.free_result = &::mysql_free_result;
                    api.real_escape_string = &::mysql_real_escape_string;
                    api.loaded = true;
#else
                    api.lib = new Library();
                    const char* candidates[] = {
                        "libmariadb.so.3",
                        "libmariadb.so",
                        "libmariadb.dll",
                        "libmariadb.dylib",
                        "libmysqlclient.so.21",
                        "libmysqlclient.so",
                        "libmysql.dll",
                        "libmysqlclient.dylib"
                    };
                    String lastErr;
                    for (const char* name : candidates)
                    {
                        api.lib->setFileName(String(name));
                        if (!api.lib->load())
                        {
                            lastErr = api.lib->errorString();
                            continue;
                        }
                        api.init = api.lib->resolve<decltype(api.init)>("mysql_init");
                        api.options = api.lib->resolve<decltype(api.options)>("mysql_options");
                        api.real_connect = api.lib->resolve<decltype(api.real_connect)>("mysql_real_connect");
                        api.errno_fn = api.lib->resolve<decltype(api.errno_fn)>("mysql_errno");
                        api.error = api.lib->resolve<decltype(api.error)>("mysql_error");
                        api.close = api.lib->resolve<decltype(api.close)>("mysql_close");
                        api.ping = api.lib->resolve<decltype(api.ping)>("mysql_ping");
                        api.real_query = api.lib->resolve<decltype(api.real_query)>("mysql_real_query");
                        api.affected_rows = api.lib->resolve<decltype(api.affected_rows)>("mysql_affected_rows");
                        api.insert_id = api.lib->resolve<decltype(api.insert_id)>("mysql_insert_id");
                        api.store_result = api.lib->resolve<decltype(api.store_result)>("mysql_store_result");
                        api.num_fields = api.lib->resolve<decltype(api.num_fields)>("mysql_num_fields");
                        api.fetch_field_direct = api.lib->resolve<decltype(api.fetch_field_direct)>("mysql_fetch_field_direct");
                        api.fetch_row = api.lib->resolve<decltype(api.fetch_row)>("mysql_fetch_row");
                        api.fetch_lengths = api.lib->resolve<decltype(api.fetch_lengths)>("mysql_fetch_lengths");
                        api.free_result = api.lib->resolve<decltype(api.free_result)>("mysql_free_result");
                        api.real_escape_string = api.lib->resolve<decltype(api.real_escape_string)>("mysql_real_escape_string");

                        if (api.init && api.options && api.real_connect && api.errno_fn && api.error &&
                            api.close && api.ping && api.real_query && api.affected_rows && api.insert_id &&
                            api.store_result && api.num_fields && api.fetch_field_direct && api.fetch_row &&
                            api.fetch_lengths && api.free_result && api.real_escape_string)
                        {
                            api.loaded = true;
                            api.loadError.clear();
                            return;
                        }
                        lastErr = api.lib->errorString();
                        api.lib->unload();
                    }
                    api.loadError = lastErr.isEmpty()
                                        ? String("MariaDB/MySQL client runtime library could not be loaded")
                                        : ("MariaDB/MySQL client runtime library could not be loaded: " + lastErr);
#endif
                }
            );
            return api;
        }

        class MysqlDriverConnection final : public SqlDriverConnection
        {
        public:
            ~MysqlDriverConnection() override
            {
                close();
            }

            bool open(const SqlConnectOptions& opts, SqlError& outError) override
            {
                close();
                const MysqlApi& api = mysqlApi();
                if (!api.loaded)
                {
                    outError.type = SqlError::ConnectionError;
                    outError.text = api.loadError;
                    return false;
                }
                m_conn = api.init(nullptr);
                if (!m_conn)
                {
                    outError.type = SqlError::ConnectionError;
                    outError.text = "mysql_init failed";
                    return false;
                }
                const unsigned int port = opts.port > 0 ? static_cast<unsigned int>(opts.port) : 3306U;
                api.options(m_conn, MYSQL_SET_CHARSET_NAME, "utf8mb4");
                if (opts.connectTimeoutMs > 0)
                {
                    const unsigned int timeoutSec = static_cast<unsigned int>(std::max<int64>(1, opts.connectTimeoutMs / 1000));
                    api.options(m_conn, MYSQL_OPT_CONNECT_TIMEOUT, &timeoutSec);
                }
                if (!api.real_connect(
                        m_conn,
                        opts.hostName.c_str(),
                        opts.userName.c_str(),
                        opts.password.c_str(),
                        opts.databaseName.c_str(),
                        port,
                        nullptr,
                        0
                    ))
                {
                    outError.type = SqlError::ConnectionError;
                    outError.nativeErrorCode = static_cast<int>(api.errno_fn(m_conn));
                    outError.text = api.error(m_conn);
                    close();
                    return false;
                }
                return true;
            }

            void close() override
            {
                if (m_conn)
                {
                    mysqlApi().close(m_conn);
                    m_conn = nullptr;
                }
            }

            bool isOpen() const override
            {
                return m_conn != nullptr;
            }

            bool ping() override
            {
                if (!m_conn)
                    return false;
                return mysqlApi().ping(m_conn) == 0;
            }

            SqlExecutionResult execute(StringView sql, const List<Variant>& params) override
            {
                SqlExecutionResult res;
                const MysqlApi& api = mysqlApi();
                if (!m_conn || !api.loaded)
                {
                    res.error.type = SqlError::ConnectionError;
                    res.error.text = "MySQL connection is not open";
                    res.error.connectionLost = true;
                    return res;
                }

                String finalSql = sql.toString();
                if (!params.isEmpty())
                {
                    String built;
                    int pIdx = 0;
                    for (sizetype i = 0; i < finalSql.size(); ++i)
                    {
                        if (finalSql[i] == '?' && pIdx < params.count())
                            built.append(escapeVariant(params[pIdx++]));
                        else
                            built.append(finalSql[i]);
                    }
                    finalSql = std::move(built);
                }

                if (api.real_query(m_conn, finalSql.c_str(), static_cast<unsigned long>(finalSql.size())) != 0)
                {
                    const unsigned int err = api.errno_fn(m_conn);
                    res.error.type = SqlError::StatementError;
                    res.error.nativeErrorCode = static_cast<int>(err);
                    res.error.text = api.error(m_conn);
                    res.error.connectionLost = (err == 2006 || err == 2013 || err == 4031);
                    return res;
                }

                res.ok = true;
                res.rowsAffected = static_cast<int64>(api.affected_rows(m_conn));
                const my_ulonglong insertId = api.insert_id(m_conn);
                if (insertId > 0)
                    res.lastInsertId = Variant(static_cast<int64>(insertId));

                MYSQL_RES* result = api.store_result(m_conn);
                if (result)
                {
                    const unsigned int numFields = api.num_fields(result);
                    auto sharedCols = std::make_shared<StringList>();
                    for (unsigned int i = 0; i < numFields; ++i)
                    {
                        MYSQL_FIELD* field = api.fetch_field_direct(result, i);
                        sharedCols->append(field && field->name ? String(field->name) : String::number(i));
                    }

                    MYSQL_ROW row;
                    while ((row = api.fetch_row(result)) != nullptr)
                    {
                        unsigned long* lengths = api.fetch_lengths(result);
                        SqlRecord rec(sharedCols);
                        for (unsigned int i = 0; i < numFields; ++i)
                        {
                            if (!row[i])
                                rec.appendValue(Variant());
                            else
                                rec.appendValue(Variant(String(row[i], static_cast<sizetype>(lengths[i]))));
                        }
                        res.rows.append(std::move(rec));
                    }
                    api.free_result(result);
                }
                return res;
            }

            bool beginTransaction(SqlError& outError) override
            {
                auto r = execute("START TRANSACTION;", {});
                outError = r.error;
                return r.ok;
            }

            bool commitTransaction(SqlError& outError) override
            {
                auto r = execute("COMMIT;", {});
                outError = r.error;
                return r.ok;
            }

            bool rollbackTransaction(SqlError& outError) override
            {
                auto r = execute("ROLLBACK;", {});
                outError = r.error;
                return r.ok;
            }

        private:
            String escapeVariant(const Variant& v)
            {
                if (!v.isValid() || v.isNull())
                    return "NULL";
                if (v.isBool())
                    return v.toBool() ? "1" : "0";
                if (v.isInt() || v.isUInt())
                    return String::number(v.toLongLong());
                if (v.isDouble())
                    return String::number(v.toDouble());
                const String raw = v.toString();
                ByteArray buf(raw.size() * 2 + 1, '\0');
                const unsigned long len = mysqlApi().real_escape_string(
                    m_conn, reinterpret_cast<char*>(buf.data()), raw.c_str(), static_cast<unsigned long>(raw.size())
                );
                String quoted("'");
                quoted.append(StringView(reinterpret_cast<const char*>(buf.data()), len));
                quoted.append('\'');
                return quoted;
            }

            MYSQL* m_conn = nullptr;
        };
#endif

        inline String convertQuestionMarksToPgParams(StringView sql)
        {
            String out;
            out.reserve(sql.size() + 16);
            int paramIdx = 1;
            bool inSingleQuote = false;
            bool inDoubleQuote = false;
            for (sizetype i = 0; i < sql.size(); ++i)
            {
                const char ch = sql[i];
                if (ch == '\'' && !inDoubleQuote)
                {
                    if (inSingleQuote && i + 1 < sql.size() && sql[i + 1] == '\'')
                    {
                        out.append("''");
                        ++i;
                        continue;
                    }
                    inSingleQuote = !inSingleQuote;
                    out.append(ch);
                }
                else if (ch == '"' && !inSingleQuote)
                {
                    inDoubleQuote = !inDoubleQuote;
                    out.append(ch);
                }
                else if (ch == '?' && !inSingleQuote && !inDoubleQuote)
                {
                    out.append('$');
                    out.append(String::number(paramIdx++));
                }
                else
                {
                    out.append(ch);
                }
            }
            return out;
        }

#ifdef KITE_ENABLE_POSTGRES
#ifndef KITE_STATIC_SQL_DRIVERS
        struct PGconn;
        struct PGresult;
        using Oid = unsigned int;

        enum ConnStatusType
        {
            CONNECTION_OK = 0,
            CONNECTION_BAD = 1
        };

        enum ExecStatusType
        {
            PGRES_EMPTY_QUERY = 0,
            PGRES_COMMAND_OK = 1,
            PGRES_TUPLES_OK = 2
        };

        inline constexpr int PG_DIAG_SQLSTATE = 'C';
#endif

        struct PostgresApi
        {
            bool loaded = false;
            String loadError;
            Library* lib = nullptr;

            PGconn* (*connectdbParams)(const char* const*, const char* const*, int) = nullptr;
            ConnStatusType (*status)(const PGconn*) = nullptr;
            char* (*errorMessage)(const PGconn*) = nullptr;
            void (*finish)(PGconn*) = nullptr;
            PGresult* (*exec)(PGconn*, const char*) = nullptr;
            PGresult* (*execParams)(PGconn*, const char*, int, const Oid*, const char* const*, const int*, const int*, int) = nullptr;
            ExecStatusType (*resultStatus)(const PGresult*) = nullptr;
            char* (*resultErrorMessage)(const PGresult*) = nullptr;
            char* (*resultErrorField)(const PGresult*, int) = nullptr;
            void (*clear)(PGresult*) = nullptr;
            char* (*cmdTuples)(PGresult*) = nullptr;
            int (*nfields)(const PGresult*) = nullptr;
            int (*ntuples)(const PGresult*) = nullptr;
            char* (*fname)(const PGresult*, int) = nullptr;
            int (*getisnull)(const PGresult*, int, int) = nullptr;
            char* (*getvalue)(const PGresult*, int, int) = nullptr;
            int (*getlength)(const PGresult*, int, int) = nullptr;
            Oid (*ftype)(const PGresult*, int) = nullptr;
        };

        inline const PostgresApi& postgresApi()
        {
            static PostgresApi api;
            static std::once_flag once;
            static Mutex initMutex;
            std::call_once(
                once,
                [&]()
                {
                    MutexLocker lock(initMutex);
#ifdef KITE_STATIC_SQL_DRIVERS
                    api.connectdbParams = &::PQconnectdbParams;
                    api.status = &::PQstatus;
                    api.errorMessage = &::PQerrorMessage;
                    api.finish = &::PQfinish;
                    api.exec = &::PQexec;
                    api.execParams = &::PQexecParams;
                    api.resultStatus = &::PQresultStatus;
                    api.resultErrorMessage = &::PQresultErrorMessage;
                    api.resultErrorField = &::PQresultErrorField;
                    api.clear = &::PQclear;
                    api.cmdTuples = &::PQcmdTuples;
                    api.nfields = &::PQnfields;
                    api.ntuples = &::PQntuples;
                    api.fname = &::PQfname;
                    api.getisnull = &::PQgetisnull;
                    api.getvalue = &::PQgetvalue;
                    api.getlength = &::PQgetlength;
                    api.ftype = &::PQftype;
                    api.loaded = true;
#else
                    api.lib = new Library();
                    const char* candidates[] = {"libpq.so.5", "libpq.so", "libpq.dll", "libpq.dylib"};
                    String lastErr;
                    for (const char* name : candidates)
                    {
                        api.lib->setFileName(String(name));
                        if (!api.lib->load())
                        {
                            lastErr = api.lib->errorString();
                            continue;
                        }
                        api.connectdbParams = api.lib->resolve<decltype(api.connectdbParams)>("PQconnectdbParams");
                        api.status = api.lib->resolve<decltype(api.status)>("PQstatus");
                        api.errorMessage = api.lib->resolve<decltype(api.errorMessage)>("PQerrorMessage");
                        api.finish = api.lib->resolve<decltype(api.finish)>("PQfinish");
                        api.exec = api.lib->resolve<decltype(api.exec)>("PQexec");
                        api.execParams = api.lib->resolve<decltype(api.execParams)>("PQexecParams");
                        api.resultStatus = api.lib->resolve<decltype(api.resultStatus)>("PQresultStatus");
                        api.resultErrorMessage = api.lib->resolve<decltype(api.resultErrorMessage)>("PQresultErrorMessage");
                        api.resultErrorField = api.lib->resolve<decltype(api.resultErrorField)>("PQresultErrorField");
                        api.clear = api.lib->resolve<decltype(api.clear)>("PQclear");
                        api.cmdTuples = api.lib->resolve<decltype(api.cmdTuples)>("PQcmdTuples");
                        api.nfields = api.lib->resolve<decltype(api.nfields)>("PQnfields");
                        api.ntuples = api.lib->resolve<decltype(api.ntuples)>("PQntuples");
                        api.fname = api.lib->resolve<decltype(api.fname)>("PQfname");
                        api.getisnull = api.lib->resolve<decltype(api.getisnull)>("PQgetisnull");
                        api.getvalue = api.lib->resolve<decltype(api.getvalue)>("PQgetvalue");
                        api.getlength = api.lib->resolve<decltype(api.getlength)>("PQgetlength");
                        api.ftype = api.lib->resolve<decltype(api.ftype)>("PQftype");

                        if (api.connectdbParams && api.status && api.errorMessage && api.finish &&
                            api.exec && api.execParams && api.resultStatus && api.resultErrorMessage &&
                            api.resultErrorField && api.clear && api.cmdTuples && api.nfields &&
                            api.ntuples && api.fname && api.getisnull && api.getvalue &&
                            api.getlength && api.ftype)
                        {
                            api.loaded = true;
                            api.loadError.clear();
                            return;
                        }
                        lastErr = api.lib->errorString();
                        api.lib->unload();
                    }
                    api.loadError = lastErr.isEmpty()
                                        ? String("PostgreSQL (libpq) runtime library could not be loaded")
                                        : ("PostgreSQL (libpq) runtime library could not be loaded: " + lastErr);
#endif
                }
            );
            return api;
        }

        class PostgresDriverConnection final : public SqlDriverConnection
        {
        public:
            ~PostgresDriverConnection() override { close(); }

            bool open(const SqlConnectOptions& opts, SqlError& outError) override
            {
                close();
                const PostgresApi& api = postgresApi();
                if (!api.loaded)
                {
                    outError.type = SqlError::ConnectionError;
                    outError.text = api.loadError;
                    return false;
                }
                const String portStr = String::number(opts.port > 0 ? opts.port : 5432);
                const String timeoutSec = opts.connectTimeoutMs > 0
                                              ? String::number(std::max<int64>(1, opts.connectTimeoutMs / 1000))
                                              : String("5");

                const char* keywords[8];
                const char* values[8];
                int n = 0;
                if (!opts.hostName.isEmpty()) { keywords[n] = "host"; values[n++] = opts.hostName.c_str(); }
                keywords[n] = "port"; values[n++] = portStr.c_str();
                if (!opts.databaseName.isEmpty()) { keywords[n] = "dbname"; values[n++] = opts.databaseName.c_str(); }
                if (!opts.userName.isEmpty()) { keywords[n] = "user"; values[n++] = opts.userName.c_str(); }
                if (!opts.password.isEmpty()) { keywords[n] = "password"; values[n++] = opts.password.c_str(); }
                keywords[n] = "connect_timeout"; values[n++] = timeoutSec.c_str();
                keywords[n] = "client_encoding"; values[n++] = "UTF8";
                keywords[n] = nullptr; values[n] = nullptr;

                m_conn = api.connectdbParams(keywords, values, 0);
                if (!m_conn || api.status(m_conn) != CONNECTION_OK)
                {
                    outError.type = SqlError::ConnectionError;
                    outError.text = m_conn ? String(api.errorMessage(m_conn)).trimmed() : String("PQconnectdbParams failed");
                    close();
                    return false;
                }
                return true;
            }

            void close() override
            {
                if (m_conn)
                {
                    postgresApi().finish(m_conn);
                    m_conn = nullptr;
                }
            }

            bool isOpen() const override
            {
                if (!m_conn)
                    return false;
                const PostgresApi& api = postgresApi();
                return api.loaded && api.status(m_conn) == CONNECTION_OK;
            }

            bool ping() override
            {
                const PostgresApi& api = postgresApi();
                if (!m_conn || !api.loaded || api.status(m_conn) != CONNECTION_OK)
                    return false;
                PGresult* r = api.exec(m_conn, "SELECT 1");
                if (!r)
                    return false;
                const bool ok = api.resultStatus(r) == PGRES_TUPLES_OK;
                api.clear(r);
                return ok;
            }

            SqlExecutionResult execute(StringView sql, const List<Variant>& params) override
            {
                SqlExecutionResult res;
                const PostgresApi& api = postgresApi();
                if (!m_conn || !api.loaded || api.status(m_conn) != CONNECTION_OK)
                {
                    res.error.type = SqlError::ConnectionError;
                    res.error.text = "PostgreSQL connection is not open";
                    res.error.connectionLost = true;
                    return res;
                }

                const String pgSql = convertQuestionMarksToPgParams(sql);
                const int nParams = params.count();

                List<String> strParams;
                List<ByteArray> blobParams;
                List<const char*> paramValues;
                List<int> paramLengths;
                List<int> paramFormats;

                for (int i = 0; i < nParams; ++i)
                {
                    const Variant& v = params[i];
                    if (!v.isValid() || v.isNull())
                    {
                        paramValues.append(nullptr);
                        paramLengths.append(0);
                        paramFormats.append(0);
                    }
                    else if (v.isBool())
                    {
                        strParams.append(v.toBool() ? String("true") : String("false"));
                        paramValues.append(strParams.back().c_str());
                        paramLengths.append(strParams.back().count());
                        paramFormats.append(0);
                    }
                    else if (v.isByteArray())
                    {
                        blobParams.append(v.toByteArray());
                        paramValues.append(blobParams.back().constCharData());
                        paramLengths.append(blobParams.back().count());
                        paramFormats.append(1);
                    }
                    else
                    {
                        strParams.append(v.toString());
                        paramValues.append(strParams.back().c_str());
                        paramLengths.append(strParams.back().count());
                        paramFormats.append(0);
                    }
                }

                PGresult* pgRes = api.execParams(
                    m_conn, pgSql.c_str(), nParams, nullptr,
                    nParams > 0 ? paramValues.data() : nullptr,
                    nParams > 0 ? paramLengths.data() : nullptr,
                    nParams > 0 ? paramFormats.data() : nullptr, 0
                );

                if (!pgRes)
                {
                    res.error.type = SqlError::StatementError;
                    res.error.text = String(api.errorMessage(m_conn)).trimmed();
                    res.error.connectionLost = (api.status(m_conn) != CONNECTION_OK);
                    return res;
                }

                const ExecStatusType st = api.resultStatus(pgRes);
                if (st != PGRES_COMMAND_OK && st != PGRES_TUPLES_OK)
                {
                    res.error.type = SqlError::StatementError;
                    res.error.text = String(api.resultErrorMessage(pgRes)).trimmed();
                    const char* sqlState = api.resultErrorField(pgRes, PG_DIAG_SQLSTATE);
                    if (sqlState && StringView(sqlState).startsWith("08"))
                        res.error.connectionLost = true;
                    if (api.status(m_conn) != CONNECTION_OK)
                        res.error.connectionLost = true;
                    api.clear(pgRes);
                    return res;
                }

                res.ok = true;
                const char* cmdTuples = api.cmdTuples(pgRes);
                if (cmdTuples && cmdTuples[0] != '\0')
                    res.rowsAffected = String(cmdTuples).toLongLong();

                if (st == PGRES_TUPLES_OK)
                {
                    const int numFields = api.nfields(pgRes);
                    const int numRows = api.ntuples(pgRes);
                    auto sharedCols = std::make_shared<StringList>();
                    for (int c = 0; c < numFields; ++c)
                    {
                        const char* fName = api.fname(pgRes, c);
                        sharedCols->append(fName ? String(fName) : String::number(c));
                    }

                    for (int r = 0; r < numRows; ++r)
                    {
                        SqlRecord rec(sharedCols);
                        for (int c = 0; c < numFields; ++c)
                        {
                            if (api.getisnull(pgRes, r, c))
                                rec.appendValue(Variant());
                            else
                            {
                                const char* val = api.getvalue(pgRes, r, c);
                                const int len = api.getlength(pgRes, r, c);
                                if (api.ftype(pgRes, c) == 16)
                                    rec.appendValue(Variant(len > 0 && (val[0] == 't' || val[0] == 'T' || val[0] == '1')));
                                else
                                    rec.appendValue(Variant(String(val, static_cast<sizetype>(len))));
                            }
                        }
                        res.rows.append(std::move(rec));
                    }

                    if (!res.rows.isEmpty() && res.rows.first().contains("id"))
                        res.lastInsertId = res.rows.first()["id"];
                }

                api.clear(pgRes);
                return res;
            }

            bool beginTransaction(SqlError& outError) override
            {
                auto r = execute("BEGIN;", {});
                outError = r.error;
                return r.ok;
            }

            bool commitTransaction(SqlError& outError) override
            {
                auto r = execute("COMMIT;", {});
                outError = r.error;
                return r.ok;
            }

            bool rollbackTransaction(SqlError& outError) override
            {
                auto r = execute("ROLLBACK;", {});
                outError = r.error;
                return r.ok;
            }

        private:
            PGconn* m_conn = nullptr;
        };
#endif
    } // namespace SqlDetail
} // namespace Kite

namespace Kite
{
    namespace SqlDetail
    {
        class SqlPool
        {
        public:
            using DriverFactory = std::function<std::unique_ptr<SqlDriverConnection>()>;

            struct PooledSlot
            {
                std::unique_ptr<SqlDriverConnection> conn;
                DateTime createdAt;
                DateTime lastUsedAt;
            };

            SqlPool(SqlConnectOptions opts, DriverFactory factory)
                : m_opts(std::move(opts)), m_factory(std::move(factory))
            {
            }

            ~SqlPool()
            {
                closeAll();
            }

            const SqlConnectOptions& options() const noexcept
            {
                return m_opts;
            }

            bool warmup(SqlError& outError)
            {
                const int target = m_opts.minPoolSize > 0 ? m_opts.minPoolSize : 1;
                for (int i = 0; i < target; ++i)
                {
                    auto slot = createSlot(outError);
                    if (!slot.conn)
                        return false;
                    MutexLocker lock(m_mutex);
                    m_idle.append(std::move(slot));
                    ++m_totalCount;
                }
                return true;
            }

            PooledSlot acquire(SqlError& outError, const CancelToken& cancelToken = CancelToken::none())
            {
                const DateTime now = DateTime::now();
                ElapsedTimer timer;
                timer.start();
                while (true)
                {
                    if (cancelToken.isCanceled())
                    {
                        outError.type = SqlError::ConnectionError;
                        outError.text = "Database operation canceled";
                        return {};
                    }

                    PooledSlot candidate;
                    bool hadIdle = false;
                    {
                        MutexLocker lock(m_mutex);
                        if (!m_idle.isEmpty())
                        {
                            candidate = std::move(m_idle.back());
                            m_idle.removeLast();
                            hadIdle = true;
                        }
                    }

                    if (hadIdle)
                    {
                        const bool idleExpired = m_opts.maxIdleTimeMs > 0 &&
                                                 candidate.lastUsedAt.msecsTo(now) > m_opts.maxIdleTimeMs;
                        const bool lifeExpired = m_opts.maxLifetimeMs > 0 &&
                                                 candidate.createdAt.msecsTo(now) > m_opts.maxLifetimeMs;
                        if (!idleExpired && !lifeExpired && candidate.conn && candidate.conn->isOpen() &&
                            candidate.conn->ping())
                        {
                            candidate.lastUsedAt = now;
                            return candidate;
                        }
                        {
                            MutexLocker lock(m_mutex);
                            if (m_totalCount > 0)
                                --m_totalCount;
                        }
                        continue;
                    }

                    bool canCreate = false;
                    {
                        MutexLocker lock(m_mutex);
                        if (m_totalCount < m_opts.maxPoolSize)
                        {
                            ++m_totalCount;
                            canCreate = true;
                        }
                    }

                    if (canCreate)
                    {
                        auto fresh = createSlot(outError);
                        if (!fresh.conn)
                        {
                            MutexLocker lock(m_mutex);
                            if (m_totalCount > 0)
                                --m_totalCount;
                            return {};
                        }
                        return fresh;
                    }

                    if (cancelToken.isCanceled())
                    {
                        outError.type = SqlError::ConnectionError;
                        outError.text = "Database operation canceled";
                        return {};
                    }

                    if (m_opts.acquireTimeoutMs > 0 && timer.elapsed() >= m_opts.acquireTimeoutMs)
                    {
                        outError.type = SqlError::ConnectionError;
                        outError.text = "Timed out waiting for an available connection from pool: " + m_opts.connectionName;
                        return {};
                    }

                    Thread::msleep(5);
                }
            }

            void release(PooledSlot slot, bool healthy = true)
            {
                if (!slot.conn)
                    return;
                if (!healthy || !slot.conn->isOpen())
                {
                    slot.conn->close();
                    MutexLocker lock(m_mutex);
                    if (m_totalCount > 0)
                        --m_totalCount;
                    return;
                }
                slot.lastUsedAt = DateTime::now();
                MutexLocker lock(m_mutex);
                m_idle.append(std::move(slot));
            }

            void closeAll()
            {
                MutexLocker lock(m_mutex);
                for (auto& s : m_idle)
                {
                    if (s.conn)
                        s.conn->close();
                }
                m_idle.clear();
                m_totalCount = 0;
            }

            int idleCount() const
            {
                MutexLocker lock(m_mutex);
                return m_idle.count();
            }

        private:
            PooledSlot createSlot(SqlError& outError)
            {
                if (!m_factory)
                {
                    outError.type = SqlError::ConnectionError;
                    outError.text = "SQL driver factory is null";
                    return {};
                }
                auto conn = m_factory();
                if (!conn || !conn->open(m_opts, outError))
                    return {};
                const DateTime now = DateTime::now();
                return PooledSlot{std::move(conn), now, now};
            }

            SqlConnectOptions m_opts;
            DriverFactory m_factory;
            mutable Mutex m_mutex;
            List<PooledSlot> m_idle;
            int m_totalCount = 0;
        };

        class SqlRegistry
        {
        public:
            using DriverFactory = SqlPool::DriverFactory;

            static SqlRegistry& instance()
            {
                static SqlRegistry reg;
                return reg;
            }

            void registerDriver(String name, DriverFactory factory)
            {
                MutexLocker lock(m_mutex);
                m_drivers.insert(name.trimmed().toUpper(), std::move(factory));
            }

            StringList drivers() const
            {
                Set<String> names;
                {
                    MutexLocker lock(m_mutex);
                    for (const auto& k : m_drivers.keys())
                        names.insert(k);
                }
#ifdef KITE_ENABLE_SQLITE
                names.insert(String("QSQLITE"));
#endif
#ifdef KITE_ENABLE_MYSQL
                names.insert(String("QMYSQL"));
#endif
#ifdef KITE_ENABLE_POSTGRES
                names.insert(String("QPSQL"));
#endif
                StringList result;
                result.reserve(names.size());
                for (const auto& n : names)
                    result.append(n);
                result.sort();
                return result;
            }

            DriverFactory driverFactory(StringView name) const
            {
                const String key = name.trimmed().toUpper();
                MutexLocker lock(m_mutex);
                if (m_drivers.contains(key))
                    return m_drivers.value(key);
#ifdef KITE_ENABLE_SQLITE
                if (key == "QSQLITE" || key == "SQLITE" || key == "SQLITE3")
                    return []()
                    {
                        return std::make_unique<SqliteDriverConnection>();
                    };
#endif
#ifdef KITE_ENABLE_MYSQL
                if (key == "QMYSQL" || key == "MYSQL" || key == "MARIADB")
                    return []()
                    {
                        return std::make_unique<MysqlDriverConnection>();
                    };
#endif
#ifdef KITE_ENABLE_POSTGRES
                if (key == "QPSQL" || key == "POSTGRES" || key == "POSTGRESQL")
                    return []()
                    {
                        return std::make_unique<PostgresDriverConnection>();
                    };
#endif
                return {};
            }

            void setPool(String name, std::shared_ptr<SqlPool> pool)
            {
                const String key = name.isEmpty() ? String("default") : name;
                std::shared_ptr<SqlPool> oldPool;
                {
                    MutexLocker lock(m_mutex);
                    if (m_pools.contains(key))
                        oldPool = m_pools.value(key);
                    m_pools.insert(key, std::move(pool));
                    clearPrecisionCacheLocked(key);
                }
                if (oldPool)
                    oldPool->closeAll();
            }

            std::shared_ptr<SqlPool> pool(StringView name, SqlError* outError = nullptr) const
            {
                const String key = name.isEmpty() ? String("default") : name.toString();
                MutexLocker lock(m_mutex);
                if (m_pools.contains(key))
                    return m_pools.value(key, nullptr);

                if (key == "default")
                {
                    if (m_pools.count() == 1)
                        return m_pools.values().first();

                    if (outError)
                    {
                        outError->type = SqlError::ConnectionError;
                        if (m_pools.isEmpty())
                        {
                            outError->text = "No database connections registered (requested 'default')";
                        }
                        else
                        {
                            StringList connNames;
                            for (const auto& k : m_pools.keys())
                                connNames.append(k);
                            outError->text = "Ambiguous 'default' database connection: " +
                                             String::number(m_pools.count()) +
                                             " named connections are registered (" + connNames.join(", ") +
                                             "); specify connection explicitly via db(Table) or Table.on(db)";
                        }
                    }
                    return nullptr;
                }

                if (outError)
                {
                    outError->type = SqlError::ConnectionError;
                    outError->text = "Database connection not registered: " + key;
                }
                return nullptr;
            }

            void removePool(StringView name)
            {
                const String key = name.isEmpty() ? String("default") : name.toString();
                std::shared_ptr<SqlPool> oldPool;
                {
                    MutexLocker lock(m_mutex);
                    if (m_pools.contains(key))
                    {
                        oldPool = m_pools.value(key);
                        m_pools.remove(key);
                    }
                    clearPrecisionCacheLocked(key);
                }
                if (oldPool)
                    oldPool->closeAll();
            }

            bool contains(StringView name) const
            {
                const String key = name.isEmpty() ? String("default") : name.toString();
                MutexLocker lock(m_mutex);
                return m_pools.contains(key);
            }

            void clearPrecisionCache(StringView connectionName = {})
            {
                MutexLocker lock(m_mutex);
                if (connectionName.isEmpty())
                {
                    m_tablePrecisionCache.clear();
                    return;
                }
                clearPrecisionCacheLocked(connectionName);
            }

            bool lookupCachedTablePrecisions(
                StringView resolvedConnKey, StringView normalizedTable, Map<String, int>& outCols
            ) const
            {
                const String fullKey = resolvedConnKey.toString() + "|" + normalizedTable.toString();
                MutexLocker lock(m_mutex);
                if (!m_tablePrecisionCache.contains(fullKey))
                    return false;
                outCols = m_tablePrecisionCache.value(fullKey);
                return true;
            }

            void storeCachedTablePrecisions(
                StringView resolvedConnKey, StringView normalizedTable, Map<String, int> cols
            )
            {
                const String fullKey = resolvedConnKey.toString() + "|" + normalizedTable.toString();
                MutexLocker lock(m_mutex);
                m_tablePrecisionCache.insert(fullKey, std::move(cols));
            }

            String resolveEffectiveConnectionKey(StringView name) const
            {
                const String key = name.isEmpty() ? String("default") : name.toString();
                MutexLocker lock(m_mutex);
                if (m_pools.contains(key))
                    return key;
                if (key == "default" && m_pools.count() == 1)
                    return m_pools.keys().first();
                return key;
            }

        private:
            void clearPrecisionCacheLocked(StringView connKey)
            {
                const String prefix = connKey.toString() + "|";
                StringList toRemove;
                for (const auto& k : m_tablePrecisionCache.keys())
                {
                    if (k.startsWith(prefix))
                        toRemove.append(k);
                }
                for (const auto& k : toRemove)
                    m_tablePrecisionCache.remove(k);
            }

            mutable Mutex m_mutex;
            Map<String, DriverFactory> m_drivers;
            Map<String, std::shared_ptr<SqlPool>> m_pools;
            Map<String, Map<String, int>> m_tablePrecisionCache;
        };

        inline String normalizeTableLookupName(StringView rawTableName)
        {
            String clean = rawTableName.trimmed().toString();
            if (clean.isEmpty())
                return clean;
            const sizetype spaceIdx = clean.indexOf(' ');
            if (spaceIdx != String::npos)
                clean = clean.left(spaceIdx).trimmed();
            const sizetype dotIdx = clean.lastIndexOf('.');
            if (dotIdx != String::npos)
                clean = clean.mid(dotIdx + 1).trimmed();
            clean.remove('"');
            clean.remove('`');
            clean.remove('[');
            clean.remove(']');
            return clean;
        }
    } // namespace SqlDetail
} // namespace Kite

namespace Kite
{
    namespace SqlDetail
    {
        struct ActiveTxSlot;
    }

    class SqlDatabase;
    class SqlTransaction;

    class SqlQuery
    {
    public:
        explicit SqlQuery(StringView connectionName = "default")
            : m_connectionName(connectionName.isEmpty() ? String("default") : connectionName.toString())
        {
        }

        explicit SqlQuery(const SqlDatabase& db);
        explicit SqlQuery(const SqlTransaction& tx);

        void clear()
        {
            m_sql.clear();
            m_params.clear();
            m_namedParams.clear();
            m_rows.clear();
            m_cursor = -1;
            m_executed = false;
            m_rowsAffected = 0;
            m_lastInsertId = Variant();
            m_lastError = SqlError{};
            m_invalidIdent = false;
        }

        void prepare(StringView sql)
        {
            clear();
            m_sql = sql.toString();
        }

        void bindValue(Variant val)
        {
            m_params.append(std::move(val));
        }

        void bindValue(StringView placeholder, Variant val)
        {
            String key = placeholder.trimmed().toString();
            if (!key.isEmpty())
                m_namedParams.insert(std::move(key), std::move(val));
        }

        Map<String, Variant> boundValues() const
        {
            Map<String, Variant> result = m_namedParams;
            for (int i = 0; i < m_params.count(); ++i)
                result.insert(String::number(i), m_params[i]);
            return result;
        }

        template <size_t N> SqlQuery& operator<<(const char (&literal)[N])
        {
            m_sql.append(StringView(literal, N > 0 ? N - 1 : 0));
            return *this;
        }

        SqlQuery& operator<<(Sql::IdentToken ident)
        {
            if (!ident.valid)
            {
                m_invalidIdent = true;
                m_lastError.type = SqlError::StatementError;
                m_lastError.text = "Invalid SQL identifier: " + ident.value;
                return *this;
            }
            m_sql.append(ident.value);
            return *this;
        }

        SqlQuery& operator<<(Sql::RawToken rawSql)
        {
            m_sql.append(rawSql.value);
            return *this;
        }

        SqlQuery& operator<<(std::nullptr_t)
        {
            m_sql.append('?');
            m_params.append(Variant());
            return *this;
        }

        SqlQuery& operator<<(std::nullopt_t)
        {
            m_sql.append('?');
            m_params.append(Variant());
            return *this;
        }

        SqlQuery& operator<<(const DateTime& dt)
        {
            m_sql.append('?');
            m_params.append(SqlDetail::dateTimeToSqlVariant(dt, 3));
            return *this;
        }

        SqlQuery& operator<<(const Date& d)
        {
            m_sql.append('?');
            m_params.append(SqlDetail::dateToSqlVariant(d));
            return *this;
        }

        SqlQuery& operator<<(const Time& t)
        {
            m_sql.append('?');
            m_params.append(SqlDetail::timeToSqlVariant(t, 3));
            return *this;
        }

        template <typename T> SqlQuery& operator<<(const std::optional<T>& opt)
        {
            m_sql.append('?');
            m_params.append(SqlDetail::toSqlBoundVariant(opt));
            return *this;
        }

        template <typename T> SqlQuery& operator<<(std::span<const T> items)
        {
            if (items.empty())
            {
                m_sql.append("(NULL)");
                return *this;
            }
            m_sql.append('(');
            for (sizetype i = 0; i < items.size(); ++i)
            {
                if (i > 0)
                    m_sql.append(", ");
                m_sql.append('?');
                m_params.append(SqlDetail::toSqlBoundVariant(items[i]));
            }
            m_sql.append(')');
            return *this;
        }

        template <typename T> SqlQuery& operator<<(const std::vector<T>& items)
        {
            return (*this) << std::span<const T>(items);
        }

        template <typename T> SqlQuery& operator<<(const List<T>& items)
        {
            return (*this) << items.toStdSpan();
        }

        SqlQuery& operator<<(const StringList& items)
        {
            if (items.isEmpty())
            {
                m_sql.append("(NULL)");
                return *this;
            }
            m_sql.append('(');
            for (sizetype i = 0; i < items.size(); ++i)
            {
                if (i > 0)
                    m_sql.append(", ");
                m_sql.append('?');
                m_params.append(Variant(items[i]));
            }
            m_sql.append(')');
            return *this;
        }

        template <typename T>

        requires(!std::is_same_v<std::decay_t<T>, Sql::IdentToken> && !std::is_same_v<std::decay_t<T>, Sql::RawToken> && !std::is_same_v<std::decay_t<T>, std::nullptr_t> && !std::is_same_v<std::decay_t<T>, std::nullopt_t> && !std::is_same_v<std::decay_t<T>, StringList>)
            SqlQuery&
            operator<<(const T& value)
        {
            m_sql.append('?');
            m_params.append(Variant(value));
            return *this;
        }

        bool insert(StringView table, std::initializer_list<Pair<StringView, Variant>> fields)
        {
            clear();
            const auto tbl = Sql::ident(table);
            if (!tbl.valid || fields.size() == 0)
            {
                m_invalidIdent = true;
                m_lastError.type = SqlError::StatementError;
                m_lastError.text = "Invalid INSERT table or empty fields";
                return false;
            }
            m_sql = "INSERT INTO ";
            m_sql.append(tbl.value);
            m_sql.append(" (");
            String placeholders = " VALUES (";
            bool first = true;
            for (const auto& [colName, val] : fields)
            {
                const auto col = Sql::ident(colName);
                if (!col.valid)
                {
                    m_invalidIdent = true;
                    m_lastError.type = SqlError::StatementError;
                    m_lastError.text = "Invalid INSERT column: " + col.value;
                    return false;
                }
                if (!first)
                {
                    m_sql.append(", ");
                    placeholders.append(", ");
                }
                first = false;
                m_sql.append(col.value);
                placeholders.append('?');
                m_params.append(val);
            }
            m_sql.append(')');
            placeholders.append(')');
            m_sql.append(placeholders);
            return exec();
        }

        template <typename... WhereArgs>
        bool update(
            StringView table,
            std::initializer_list<Pair<StringView, Variant>> fields,
            StringView whereClause,
            WhereArgs&&... whereArgs
        )
        {
            clear();
            const auto tbl = Sql::ident(table);
            if (!tbl.valid || fields.size() == 0)
            {
                m_invalidIdent = true;
                m_lastError.type = SqlError::StatementError;
                m_lastError.text = "Invalid UPDATE table or empty fields";
                return false;
            }
            m_sql = "UPDATE ";
            m_sql.append(tbl.value);
            m_sql.append(" SET ");
            bool first = true;
            for (const auto& [colName, val] : fields)
            {
                const auto col = Sql::ident(colName);
                if (!col.valid)
                {
                    m_invalidIdent = true;
                    m_lastError.type = SqlError::StatementError;
                    m_lastError.text = "Invalid UPDATE column: " + col.value;
                    return false;
                }
                if (!first)
                    m_sql.append(", ");
                first = false;
                m_sql.append(col.value);
                m_sql.append(" = ?");
                m_params.append(val);
            }
            if (!whereClause.isEmpty())
            {
                m_sql.append(" WHERE ");
                m_sql.append(whereClause);
                (m_params.append(Variant(std::forward<WhereArgs>(whereArgs))), ...);
            }
            return exec();
        }

        SqlQuery& orderBy(StringView column, SortOrder order = AscendingOrder)
        {
            const auto id = Sql::ident(column);
            if (!id.valid)
            {
                m_invalidIdent = true;
                m_lastError.type = SqlError::StatementError;
                m_lastError.text = "Invalid ORDER BY column: " + id.value;
                return *this;
            }
            m_sql.append(" ORDER BY ");
            m_sql.append(id.value);
            m_sql.append(order == AscendingOrder ? " ASC" : " DESC");
            return *this;
        }

        SqlQuery& limit(int64 count, int64 offset = -1)
        {
            m_sql.append(" LIMIT ?");
            m_params.append(Variant(count));
            if (offset >= 0)
            {
                m_sql.append(" OFFSET ?");
                m_params.append(Variant(offset));
            }
            return *this;
        }

        bool exec();

        bool exec(StringView sql)
        {
            prepare(sql);
            return exec();
        }

        bool next()
        {
            if (!m_executed && !exec())
                return false;
            if (m_cursor + 1 >= m_rows.count())
                return false;
            ++m_cursor;
            return true;
        }

        Variant value(int index) const
        {
            if (m_cursor < 0 || m_cursor >= m_rows.count())
                return {};
            return m_rows[m_cursor].value(index);
        }

        Variant value(StringView name) const
        {
            if (m_cursor < 0 || m_cursor >= m_rows.count())
                return {};
            return m_rows[m_cursor].value(name);
        }

        const SqlRecord& currentRecord() const
        {
            return m_rows[m_cursor];
        }

        const List<SqlRecord>& rows() const noexcept
        {
            return m_rows;
        }

        int rowCount() const noexcept
        {
            return m_rows.count();
        }

        int64 rowsAffected() const noexcept
        {
            return m_rowsAffected;
        }

        int64 numRowsAffected() const noexcept
        {
            return rowsAffected();
        }

        Variant lastInsertId() const
        {
            return m_lastInsertId;
        }

        SqlError lastError() const
        {
            return m_lastError;
        }

        String executedQuery() const
        {
            return m_sql;
        }

        class Iterator
        {
        public:
            using iterator_category = std::forward_iterator_tag;
            using iterator_concept = std::forward_iterator_tag;
            using difference_type = std::ptrdiff_t;
            using value_type = SqlRecord;
            using pointer = const SqlRecord*;
            using reference = const SqlRecord&;

            Iterator() noexcept = default;
            Iterator(const List<SqlRecord>* rows, int index) noexcept : m_rows(rows), m_index(index) {}

            const SqlRecord& operator*() const
            {
                return (*m_rows)[m_index];
            }

            const SqlRecord* operator->() const
            {
                return &(*m_rows)[m_index];
            }

            Iterator& operator++() noexcept
            {
                ++m_index;
                return *this;
            }

            Iterator operator++(int) noexcept
            {
                Iterator tmp = *this;
                ++(*this);
                return tmp;
            }

            bool operator==(const Iterator& other) const noexcept
            {
                return m_rows == other.m_rows && m_index == other.m_index;
            }

            bool operator!=(const Iterator& other) const noexcept
            {
                return !(*this == other);
            }

        private:
            const List<SqlRecord>* m_rows = nullptr;
            int m_index = 0;
        };

        Iterator begin()
        {
            if (!m_executed)
                exec();
            return Iterator(&m_rows, 0);
        }

        Iterator end() const noexcept
        {
            return Iterator(&m_rows, m_rows.count());
        }

        template <typename T> List<T> as()
        {
            if (!m_executed)
                exec();
            if constexpr (std::is_same_v<std::remove_cv_t<T>, SqlRecord>)
            {
                return m_rows;
            }
            else
            {
                List<T> out;
                out.reserve(m_rows.size());
                for (const auto& rec : m_rows)
                    out.append(T::fromSql(rec));
                return out;
            }
        }

        template <typename T> List<T> toList()
        {
            return as<T>();
        }

        template <typename T> std::vector<T> toStdVector()
        {
            return as<T>().takeStdVector();
        }

        void applyQualifiedColumnNames(std::shared_ptr<const StringList> qNames)
        {
            if (!qNames || qNames->isEmpty())
                return;
            for (auto& rec : m_rows)
                rec.setQualifiedNames(qNames);
        }

        void setCancelToken(CancelToken token) noexcept
        {
            m_cancelToken = std::move(token);
        }

        CancelToken cancelToken() const noexcept
        {
            return m_cancelToken;
        }

        bool isCanceled() const noexcept
        {
            return m_cancelToken.isCanceled();
        }

        void setTransactionSlot(std::shared_ptr<SqlDetail::ActiveTxSlot> txSlot);

    private:
        friend class SqlDatabase;
        friend class SqlTransaction;

        String m_connectionName = "default";
        CancelToken m_cancelToken = CancelToken::none();
        std::shared_ptr<SqlDetail::ActiveTxSlot> m_txSlot;
        void resolveEffectiveQuery(String& outSql, List<Variant>& outParams) const
        {
            if (m_namedParams.isEmpty())
            {
                outSql = m_sql;
                outParams = m_params;
                return;
            }

            outSql.clear();
            outParams.clear();
            int positionalIdx = 0;
            bool inSingleQuote = false;
            bool inDoubleQuote = false;
            const sizetype n = m_sql.size();
            for (sizetype i = 0; i < n; ++i)
            {
                const char ch = m_sql[i];
                if (ch == '\'' && !inDoubleQuote)
                {
                    inSingleQuote = !inSingleQuote;
                    outSql.append(ch);
                    continue;
                }
                if (ch == '"' && !inSingleQuote)
                {
                    inDoubleQuote = !inDoubleQuote;
                    outSql.append(ch);
                    continue;
                }
                if (!inSingleQuote && !inDoubleQuote)
                {
                    if (ch == '?')
                    {
                        outSql.append('?');
                        if (positionalIdx < m_params.count())
                            outParams.append(m_params[positionalIdx++]);
                        else
                            outParams.append(Variant());
                        continue;
                    }
                    if (ch == ':' && i + 1 < n && (i == 0 || m_sql[i - 1] != ':'))
                    {
                        const char nxt = m_sql[i + 1];
                        const bool isIdentStart = (nxt >= 'a' && nxt <= 'z') || (nxt >= 'A' && nxt <= 'Z') || nxt == '_';
                        if (isIdentStart)
                        {
                            sizetype end = i + 2;
                            while (end < n)
                            {
                                const char c = m_sql[end];
                                const bool isIdentChar = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                                         (c >= '0' && c <= '9') || c == '_';
                                if (!isIdentChar)
                                    break;
                                ++end;
                            }
                            const String token = m_sql.mid(i, end - i);
                            const String bareName = token.mid(1);
                            outSql.append('?');
                            if (m_namedParams.contains(token))
                                outParams.append(m_namedParams.value(token));
                            else if (m_namedParams.contains(bareName))
                                outParams.append(m_namedParams.value(bareName));
                            else
                                outParams.append(Variant());
                            i = end - 1;
                            continue;
                        }
                    }
                }
                outSql.append(ch);
            }
        }

        String m_sql;
        List<Variant> m_params;
        Map<String, Variant> m_namedParams;
        List<SqlRecord> m_rows;
        int m_cursor = -1;
        bool m_executed = false;
        bool m_invalidIdent = false;
        int64 m_rowsAffected = 0;
        Variant m_lastInsertId;
        SqlError m_lastError;
    };
} // namespace Kite

namespace Kite
{
    class SqlTransaction;

    namespace SqlDetail
    {
        struct ActiveTxSlot
        {
            String connectionName;
            std::shared_ptr<SqlPool> pool;
            SqlPool::PooledSlot slot;
            Mutex mutex;
            int savepointDepth = 0;
            bool healthy = true;

            SqlExecutionResult execute(StringView sql, const List<Variant>& params = {})
            {
                MutexLocker lock(mutex);
                if (!slot.conn)
                {
                    SqlExecutionResult errRes;
                    errRes.error.type = SqlError::TransactionError;
                    errRes.error.text = "Transaction connection is closed";
                    return errRes;
                }
                const auto res = slot.conn->execute(sql, params);
                if (!res.ok && res.error.connectionLost)
                    healthy = false;
                return res;
            }
        };

        inline List<std::shared_ptr<ActiveTxSlot>>& threadTransactions()
        {
            thread_local List<std::shared_ptr<ActiveTxSlot>> stack;
            return stack;
        }

        inline std::shared_ptr<ActiveTxSlot> currentTransactionFor(StringView connectionName)
        {
            const String target = connectionName.isEmpty() ? String("default") : connectionName.toString();
            auto& stack = threadTransactions();
            for (int i = stack.count() - 1; i >= 0; --i)
            {
                if (stack[i]->connectionName == target)
                    return stack[i];
            }
            if (target == "default" && !stack.isEmpty())
                return stack.back();
            return nullptr;
        }
    } // namespace SqlDetail

    class SqlCommand
    {
    public:
        using Executor = std::function<bool(const std::shared_ptr<SqlDetail::ActiveTxSlot>&, SqlError&)>;

        SqlCommand() = default;

        explicit SqlCommand(Executor execFn, bool autoExecuteOnDestroy = true)
            : m_exec(std::move(execFn)), m_autoExecute(autoExecuteOnDestroy)
        {
        }

        SqlCommand(SqlCommand&& other) noexcept
            : m_exec(std::move(other.m_exec)), m_autoExecute(other.m_autoExecute), m_executed(other.m_executed),
              m_ok(other.m_ok), m_lastError(std::move(other.m_lastError))
        {
            other.m_autoExecute = false;
            other.m_executed = true;
        }

        SqlCommand& operator=(SqlCommand&& other) noexcept
        {
            if (this != &other)
            {
                if (m_autoExecute && !m_executed && std::uncaught_exceptions() == 0)
                    execute();
                m_exec = std::move(other.m_exec);
                m_autoExecute = other.m_autoExecute;
                m_executed = other.m_executed;
                m_ok = other.m_ok;
                m_lastError = std::move(other.m_lastError);
                other.m_autoExecute = false;
                other.m_executed = true;
            }
            return *this;
        }

        SqlCommand(const SqlCommand&) = delete;
        SqlCommand& operator=(const SqlCommand&) = delete;

        ~SqlCommand()
        {
            if (m_autoExecute && !m_executed && std::uncaught_exceptions() == 0)
                execute();
        }

        bool execute(const std::shared_ptr<SqlDetail::ActiveTxSlot>& txSlot = nullptr)
        {
            if (m_executed)
                return m_ok;
            m_executed = true;
            m_autoExecute = false;
            if (!m_exec)
            {
                m_ok = true;
                return true;
            }
            m_ok = m_exec(txSlot, m_lastError);
            return m_ok;
        }

        bool ok()
        {
            return execute();
        }

        operator bool()
        {
            return execute();
        }

        SqlError lastError() const
        {
            return m_lastError;
        }

    private:
        Executor m_exec;
        bool m_autoExecute = false;
        bool m_executed = false;
        bool m_ok = true;
        SqlError m_lastError;
    };

    /// @brief Connection-pooled SQL database interface supporting SQLite, PostgreSQL, MySQL, and type-safe DSL.
    ///
    /// @code
    /// SqlDatabase::addDatabase("QSQLITE", DatabaseName{"app.db"});
    /// SqlDatabase db;
    /// db.exec("CREATE TABLE IF NOT EXISTS kv (k TEXT PRIMARY KEY, v TEXT)");
    /// @endcode
    class SqlDatabase
    {
    public:
        SqlDatabase() = default;

        explicit SqlDatabase(StringView connectionName)
            : m_connectionName(connectionName.isEmpty() ? String("default") : connectionName.toString())
        {
        }

        static void registerDriver(String driverName, SqlDetail::SqlPool::DriverFactory factory)
        {
            SqlDetail::SqlRegistry::instance().registerDriver(std::move(driverName), std::move(factory));
        }

        static StringList drivers()
        {
            return SqlDetail::SqlRegistry::instance().drivers();
        }

        template <typename FirstOption, typename... RestOptions>

        requires(!std::is_convertible_v<FirstOption, StringView>) static bool addDatabase(
            StringView driverName, FirstOption&& first, RestOptions&&... rest
        )
        {
            return addDatabase(
                driverName, StringView("default"), std::forward<FirstOption>(first), std::forward<RestOptions>(rest)...
            );
        }

        static bool addDatabase(StringView driverName)
        {
            return addDatabase(driverName, StringView("default"));
        }

        template <typename... Options>
        static bool addDatabase(StringView driverName, StringView connectionName, Options&&... options)
        {
            SqlError err;
            return addDatabaseWithError(err, driverName, connectionName, std::forward<Options>(options)...);
        }

        static SqlDatabase database(StringView connectionName = "default")
        {
            return SqlDatabase(connectionName);
        }

        // Single-argument shortcut for the default connection ("default"), e.g., SqlDatabase::database("QSQLITE", "app.db")
        template <typename... Options>
        static SqlDatabase database(StringView driverName, StringView dbNameOrHost, Options&&... options)
        {
            if constexpr (sizeof...(Options) == 0)
            {
                return openDatabaseShortcut(driverName, "default", DatabaseName{dbNameOrHost.toString()});
            }
            else
            {
                return databasePositional(driverName, dbNameOrHost, std::forward<Options>(options)...);
            }
        }

        // Positional shortcut with connection name and optional arguments:
        // - SQLite: SqlDatabase::database("QSQLITE", "primary", "primary.db")
        // - MySQL:  SqlDatabase::database("QMYSQL", "remote", "10.0.0.5", "prod", "app", "secret", 3307)
        template <typename... ExtraOptions>
        static SqlDatabase databasePositional(
            StringView driverName,
            StringView connectionName,
            StringView dbNameOrHost,
            StringView mysqlDbName = {},
            StringView userName = {},
            StringView password = {},
            int port = 0,
            ExtraOptions&&... extraOptions
        )
        {
            const String drvUpper = driverName.trimmed().toUpper();
            if (drvUpper.contains("SQLITE") && mysqlDbName.isEmpty() && userName.isEmpty() && password.isEmpty() &&
                port == 0)
            {
                return openDatabaseShortcut(
                    driverName,
                    connectionName,
                    DatabaseName{dbNameOrHost.toString()},
                    std::forward<ExtraOptions>(extraOptions)...
                );
            }
            return openDatabaseShortcut(
                driverName,
                connectionName,
                HostName{dbNameOrHost.toString()},
                DatabaseName{mysqlDbName.toString()},
                UserName{userName.toString()},
                Password{password.toString()},
                Port{port},
                std::forward<ExtraOptions>(extraOptions)...
            );
        }

        // Option-tagged overload, e.g., SqlDatabase::database("QMYSQL", "remote", HostName{...}, DatabaseName{...})
        template <typename FirstOption, typename... RestOptions>
        requires(!std::is_convertible_v<FirstOption, StringView>)
        static SqlDatabase database(
            StringView driverName, StringView connectionName, FirstOption&& first, RestOptions&&... rest
        )
        {
            return openDatabaseShortcut(
                driverName, connectionName, std::forward<FirstOption>(first), std::forward<RestOptions>(rest)...
            );
        }

        static void removeDatabase(StringView connectionName = "default")
        {
            SqlDetail::SqlRegistry::instance().removePool(connectionName);
        }

        static bool contains(StringView connectionName = "default")
        {
            return SqlDetail::SqlRegistry::instance().contains(connectionName);
        }

        String connectionName() const
        {
            return m_connectionName;
        }

        bool isValid() const
        {
            return SqlDetail::SqlRegistry::instance().pool(m_connectionName) != nullptr;
        }

        bool isOpen() const
        {
            auto pool = SqlDetail::SqlRegistry::instance().pool(m_connectionName);
            if (!pool)
                return false;
            SqlError err;
            auto slot = pool->acquire(err);
            if (!slot.conn)
                return false;
            const bool ok = slot.conn->isOpen();
            pool->release(std::move(slot), ok);
            return ok;
        }

        void setCancelToken(CancelToken token) noexcept
        {
            m_cancelToken = std::move(token);
        }

        CancelToken cancelToken() const noexcept
        {
            return m_cancelToken;
        }

        bool isCanceled() const noexcept
        {
            return m_cancelToken.isCanceled();
        }

        SqlError lastError() const
        {
            return m_lastError;
        }

        SqlQuery query() const
        {
            SqlQuery q(m_connectionName);
            if (m_cancelToken.isValid())
                q.setCancelToken(m_cancelToken);
            return q;
        }

        bool exec(StringView sql)
        {
            SqlQuery q = query();
            q.prepare(sql);
            const bool ok = q.exec();
            m_lastError = q.lastError();
            return ok;
        }

        template <typename FirstArg, typename... RestArgs>

        requires(!std::is_same_v<std::decay_t<FirstArg>, SqlError>) bool exec(
            StringView sqlWithPlaceholders, FirstArg&& first, RestArgs&&... rest
        )
        {
            SqlQuery q(m_connectionName);
            q.prepare(sqlWithPlaceholders);
            q.bindValue(SqlDetail::toSqlBoundVariant(std::forward<FirstArg>(first)));
            (q.bindValue(SqlDetail::toSqlBoundVariant(std::forward<RestArgs>(rest))), ...);
            const bool ok = q.exec();
            m_lastError = q.lastError();
            return ok;
        }

        SqlQuery select(StringView sql) const
        {
            SqlQuery q(m_connectionName);
            q.prepare(sql);
            q.exec();
            return q;
        }

        template <typename FirstArg, typename... RestArgs>
        SqlQuery select(StringView sqlWithPlaceholders, FirstArg&& first, RestArgs&&... rest) const
        {
            SqlQuery q(m_connectionName);
            q.prepare(sqlWithPlaceholders);
            q.bindValue(SqlDetail::toSqlBoundVariant(std::forward<FirstArg>(first)));
            (q.bindValue(SqlDetail::toSqlBoundVariant(std::forward<RestArgs>(rest))), ...);
            q.exec();
            return q;
        }

        Variant scalar(StringView sql) const
        {
            SqlQuery q = select(sql);
            return q.rowCount() > 0 ? q.rows().first().value(0) : Variant();
        }

        template <typename FirstArg, typename... RestArgs>
        Variant scalar(StringView sqlWithPlaceholders, FirstArg&& first, RestArgs&&... rest) const
        {
            SqlQuery q = select(sqlWithPlaceholders, std::forward<FirstArg>(first), std::forward<RestArgs>(rest)...);
            return q.rowCount() > 0 ? q.rows().first().value(0) : Variant();
        }

        JsonArray queryJson(StringView sql) const
        {
            SqlQuery q = select(sql);
            JsonArray arr;
            for (const auto& row : q.rows())
                arr.append(row.toJson());
            return arr;
        }

        template <typename FirstArg, typename... RestArgs>
        JsonArray queryJson(StringView sqlWithPlaceholders, FirstArg&& first, RestArgs&&... rest) const
        {
            SqlQuery q = select(sqlWithPlaceholders, std::forward<FirstArg>(first), std::forward<RestArgs>(rest)...);
            JsonArray arr;
            for (const auto& row : q.rows())
                arr.append(row.toJson());
            return arr;
        }

        template <typename TableType> auto operator()(const TableType& table) const
        {
            return table.on(*this);
        }

        SqlTransaction transaction() const;

        template <typename Fn>
        requires std::invocable<Fn, SqlTransaction&> bool transaction(Fn&& fn);

        SqlCommand transaction(std::initializer_list<SqlCommand> commands);

        int64 schemaVersion();
        bool migrate(const List<SqlMigrationStep>& steps);

        bool migrate(std::span<const SqlMigrationStep> steps)
        {
            return migrate(List<SqlMigrationStep>(steps));
        }

        bool migrate(std::initializer_list<SqlMigrationStep> steps)
        {
            return migrate(std::span<const SqlMigrationStep>(steps.begin(), steps.size()));
        }

        template <typename... Tables>
        bool verifyTables(const Tables&... tables) const
        {
            m_lastError = SqlError{};
            return (verifyOneTable(tables) && ...);
        }

        StringList tables() const;
        SqlRecord record(StringView tableName) const;
        int columnTimePrecision(StringView tableName, StringView columnName) const;

        void clearSchemaCache() const
        {
            const String resolvedKey = SqlDetail::SqlRegistry::instance().resolveEffectiveConnectionKey(m_connectionName);
            SqlDetail::SqlRegistry::instance().clearPrecisionCache(resolvedKey);
        }

    private:
        template <typename... Options>
        static bool addDatabaseWithError(
            SqlError& outErr, StringView driverName, StringView connectionName, Options&&... options
        )
        {
            SqlConnectOptions opts;
            opts.driverName = driverName.trimmed().toString();
            opts.connectionName = connectionName.isEmpty() ? String("default") : connectionName.toString();
            (applyOption(opts, std::forward<Options>(options)), ...);

            auto factory = SqlDetail::SqlRegistry::instance().driverFactory(opts.driverName);
            if (!factory)
            {
                outErr.type = SqlError::ConnectionError;
                outErr.text = "SQL driver not registered: " + opts.driverName;
                return false;
            }

            auto pool = std::make_shared<SqlDetail::SqlPool>(opts, std::move(factory));
            if (!pool->warmup(outErr))
                return false;

            SqlDetail::SqlRegistry::instance().setPool(opts.connectionName, std::move(pool));
            return true;
        }

        template <typename... Options>
        static SqlDatabase openDatabaseShortcut(StringView driverName, StringView connectionName, Options&&... options)
        {
            SqlError err;
            const String resolvedConn = connectionName.isEmpty() ? String("default") : connectionName.toString();
            const bool ok = addDatabaseWithError(err, driverName, resolvedConn, std::forward<Options>(options)...);
            SqlDatabase db(resolvedConn);
            if (!ok)
                db.m_lastError = std::move(err);
            return db;
        }

        static void applyOption(SqlConnectOptions& opts, const HostName& o)
        {
            opts.hostName = o.value;
        }

        static void applyOption(SqlConnectOptions& opts, Port o)
        {
            opts.port = o.value;
        }

        static void applyOption(SqlConnectOptions& opts, const DatabaseName& o)
        {
            opts.databaseName = o.value;
        }

        static void applyOption(SqlConnectOptions& opts, const UserName& o)
        {
            opts.userName = o.value;
        }

        static void applyOption(SqlConnectOptions& opts, const Password& o)
        {
            opts.password = o.value;
        }

        static void applyOption(SqlConnectOptions& opts, PoolSize o)
        {
            opts.minPoolSize = o.min;
            opts.maxPoolSize = o.max;
        }

        static void applyOption(SqlConnectOptions& opts, MaxIdleTime o)
        {
            opts.maxIdleTimeMs = o.milliseconds;
        }

        static void applyOption(SqlConnectOptions& opts, MaxConnectionLifetime o)
        {
            opts.maxLifetimeMs = o.milliseconds;
        }

        static void applyOption(SqlConnectOptions& opts, AcquireTimeout o)
        {
            opts.acquireTimeoutMs = o.milliseconds;
        }

        static void applyOption(SqlConnectOptions& opts, ConnectTimeout o)
        {
            opts.connectTimeoutMs = o.milliseconds;
        }

        static void applyOption(SqlConnectOptions& opts, Timeout o)
        {
            opts.busyTimeoutMs = static_cast<int>(o.milliseconds);
        }

        static void applyOption(SqlConnectOptions& opts, AutoReconnect o)
        {
            opts.autoReconnect = o.value;
        }

        static void applyOption(SqlConnectOptions& opts, MaxRetryAttempts o)
        {
            opts.maxRetryAttempts = o.count;
        }

        static void applyOption(SqlConnectOptions& opts, RetryForever o)
        {
            if (o.value)
            {
                opts.autoReconnect = true;
                opts.maxRetryAttempts = -1;
            }
        }

        template <typename TableType>
        bool verifyOneTable(const TableType& table) const
        {
            const String tbl = table.tableName().toString();
            const auto identTok = Sql::ident(tbl);
            if (!identTok.valid)
            {
                m_lastError.type = SqlError::StatementError;
                m_lastError.text = "Invalid table identifier: " + tbl;
                return false;
            }

            StringList expectedCols;
            if constexpr (requires { TableType::columnNames(); })
            {
                expectedCols = TableType::columnNames();
            }

            if (expectedCols.isEmpty())
            {
                SqlQuery probe = select("SELECT * FROM " + identTok.value + " WHERE 1 = 0");
                if (probe.lastError().isValid())
                {
                    m_lastError = probe.lastError();
                    return false;
                }
                return true;
            }

            String colList;
            for (sizetype i = 0; i < expectedCols.size(); ++i)
            {
                const auto cTok = Sql::ident(expectedCols[i]);
                if (!cTok.valid)
                {
                    m_lastError.type = SqlError::StatementError;
                    m_lastError.text = "Invalid column identifier: " + expectedCols[i];
                    return false;
                }
                if (i > 0)
                    colList.append(", ");
                colList.append(cTok.value);
            }

            SqlQuery probe = select("SELECT " + colList + " FROM " + identTok.value + " WHERE 1 = 0");
            if (probe.lastError().isValid())
            {
                m_lastError = probe.lastError();
                return false;
            }
            return true;
        }

        String m_connectionName = "default";
        CancelToken m_cancelToken = CancelToken::none();
        mutable SqlError m_lastError;
    };

    inline SqlQuery::SqlQuery(const SqlDatabase& db)
        : m_connectionName(db.connectionName()), m_cancelToken(db.cancelToken())
    {
    }
} // namespace Kite

namespace Kite
{
    inline bool SqlQuery::exec()
    {
        m_executed = true;
        m_rows.clear();
        m_cursor = -1;
        m_rowsAffected = 0;
        m_lastInsertId = Variant();

        if (m_invalidIdent)
            return false;

        if (m_cancelToken.isCanceled())
        {
            m_lastError.type = SqlError::ConnectionError;
            m_lastError.text = "Database query canceled";
            return false;
        }

        m_lastError = SqlError{};

        String effectiveSql;
        List<Variant> effectiveParams;
        resolveEffectiveQuery(effectiveSql, effectiveParams);

        auto activeTx = m_txSlot ? m_txSlot : SqlDetail::currentTransactionFor(m_connectionName);
        if (activeTx)
        {
            const auto res = activeTx->execute(effectiveSql, effectiveParams);
            if (!res.ok)
            {
                m_lastError = res.error;
                return false;
            }
            m_rows = res.rows;
            m_rowsAffected = res.rowsAffected;
            m_lastInsertId = res.lastInsertId;
            return true;
        }

        auto pool = SqlDetail::SqlRegistry::instance().pool(m_connectionName, &m_lastError);
        if (!pool)
            return false;

        const SqlConnectOptions opts = pool->options();
        const bool unlimitedRetries = opts.autoReconnect && opts.maxRetryAttempts < 0;
        const int maxAttempts = opts.autoReconnect ? (opts.maxRetryAttempts > 0 ? opts.maxRetryAttempts : 1) : 1;

        for (int attempt = 0; unlimitedRetries || attempt < maxAttempts; ++attempt)
        {
            if (m_cancelToken.isCanceled())
            {
                m_lastError.type = SqlError::ConnectionError;
                m_lastError.text = "Database query canceled";
                return false;
            }

            const int delayMs = (attempt < 50) ? (20 * (attempt + 1)) : 1000;
            SqlError acquireErr;
            auto slot = pool->acquire(acquireErr, m_cancelToken);
            if (!slot.conn)
            {
                m_lastError = acquireErr;
                if (m_cancelToken.isCanceled())
                    return false;
                if (unlimitedRetries || attempt + 1 < maxAttempts)
                {
                    int slept = 0;
                    while (slept < delayMs)
                    {
                        if (m_cancelToken.isCanceled())
                        {
                            m_lastError.type = SqlError::ConnectionError;
                            m_lastError.text = "Database query canceled";
                            return false;
                        }
                        const int step = std::min(15, delayMs - slept);
                        Thread::msleep(step);
                        slept += step;
                    }
                    continue;
                }
                return false;
            }

            const auto res = slot.conn->execute(effectiveSql, effectiveParams);
            if (res.ok)
            {
                pool->release(std::move(slot), true);
                m_rows = res.rows;
                m_rowsAffected = res.rowsAffected;
                m_lastInsertId = res.lastInsertId;
                return true;
            }

            const bool shouldRetry = opts.autoReconnect && res.error.connectionLost &&
                                     (unlimitedRetries || attempt + 1 < maxAttempts);
            pool->release(std::move(slot), !res.error.connectionLost);
            m_lastError = res.error;

            if (shouldRetry)
            {
                int slept = 0;
                while (slept < delayMs)
                {
                    if (m_cancelToken.isCanceled())
                    {
                        m_lastError.type = SqlError::ConnectionError;
                        m_lastError.text = "Database query canceled";
                        return false;
                    }
                    const int step = std::min(15, delayMs - slept);
                    Thread::msleep(step);
                    slept += step;
                }
                continue;
            }
            return false;
        }

        return false;
    }

    class SqlTransaction
    {
    public:
        explicit SqlTransaction(StringView connectionName = "default")
            : m_connectionName(connectionName.isEmpty() ? String("default") : connectionName.toString())
        {
            begin();
        }

        explicit SqlTransaction(const SqlDatabase& db) : SqlTransaction(db.connectionName()) {}

        explicit SqlTransaction(std::shared_ptr<SqlDetail::ActiveTxSlot> parentSlot)
        {
            if (parentSlot)
            {
                m_connectionName = parentSlot->connectionName;
                beginNested(std::move(parentSlot));
            }
        }

        SqlTransaction& on(StringView connectionName) &
        {
            if (m_active)
                rollback();
            m_committed = false;
            m_lastError = SqlError{};
            m_connectionName = connectionName.isEmpty() ? String("default") : connectionName.toString();
            begin();
            return *this;
        }

        SqlTransaction on(StringView connectionName) &&
        {
            on(connectionName);
            return std::move(*this);
        }

        SqlTransaction& on(const SqlDatabase& db) &
        {
            return on(db.connectionName());
        }

        SqlTransaction on(const SqlDatabase& db) &&
        {
            on(db.connectionName());
            return std::move(*this);
        }

        SqlTransaction(SqlTransaction&& other) noexcept
            : m_connectionName(std::move(other.m_connectionName)), m_txSlot(std::move(other.m_txSlot)),
              m_savepointId(other.m_savepointId), m_isNested(other.m_isNested),
              m_registeredInThread(other.m_registeredInThread), m_active(other.m_active),
              m_committed(other.m_committed), m_lastError(std::move(other.m_lastError))
        {
            other.m_active = false;
            other.m_registeredInThread = false;
            other.m_txSlot.reset();
        }

        SqlTransaction& operator=(SqlTransaction&& other) noexcept
        {
            if (this != &other)
            {
                if (m_active && !m_committed)
                    rollback();
                m_connectionName = std::move(other.m_connectionName);
                m_txSlot = std::move(other.m_txSlot);
                m_savepointId = other.m_savepointId;
                m_isNested = other.m_isNested;
                m_registeredInThread = other.m_registeredInThread;
                m_active = other.m_active;
                m_committed = other.m_committed;
                m_lastError = std::move(other.m_lastError);
                other.m_active = false;
                other.m_registeredInThread = false;
                other.m_txSlot.reset();
            }
            return *this;
        }

        ~SqlTransaction()
        {
            if (m_active && !m_committed)
                rollback();
        }

        SqlTransaction(const SqlTransaction&) = delete;
        SqlTransaction& operator=(const SqlTransaction&) = delete;

        bool isActive() const noexcept { return m_active; }
        String connectionName() const { return m_connectionName; }
        std::shared_ptr<SqlDetail::ActiveTxSlot> slot() const noexcept { return m_txSlot; }
        SqlError lastError() const { return m_lastError; }

        template <typename TableType> auto operator()(const TableType& table) const
        {
            return table.on(*this);
        }

        SqlQuery query() const { return SqlQuery(*this); }

        bool exec(StringView sql)
        {
            SqlQuery q(*this);
            q.prepare(sql);
            const bool ok = q.exec();
            m_lastError = q.lastError();
            return ok;
        }

        template <typename FirstArg, typename... RestArgs>
        bool exec(StringView sqlWithPlaceholders, FirstArg&& first, RestArgs&&... rest)
        {
            SqlQuery q(*this);
            q.prepare(sqlWithPlaceholders);
            q.bindValue(SqlDetail::toSqlBoundVariant(std::forward<FirstArg>(first)));
            (q.bindValue(SqlDetail::toSqlBoundVariant(std::forward<RestArgs>(rest))), ...);
            const bool ok = q.exec();
            m_lastError = q.lastError();
            return ok;
        }

        SqlQuery select(StringView sql) const
        {
            SqlQuery q(*this);
            q.prepare(sql);
            q.exec();
            return q;
        }

        template <typename FirstArg, typename... RestArgs>
        SqlQuery select(StringView sqlWithPlaceholders, FirstArg&& first, RestArgs&&... rest) const
        {
            SqlQuery q(*this);
            q.prepare(sqlWithPlaceholders);
            q.bindValue(SqlDetail::toSqlBoundVariant(std::forward<FirstArg>(first)));
            (q.bindValue(SqlDetail::toSqlBoundVariant(std::forward<RestArgs>(rest))), ...);
            q.exec();
            return q;
        }

        Variant scalar(StringView sql) const
        {
            SqlQuery q = select(sql);
            return q.rowCount() > 0 ? q.rows().first().value(0) : Variant();
        }

        template <typename FirstArg, typename... RestArgs>
        Variant scalar(StringView sqlWithPlaceholders, FirstArg&& first, RestArgs&&... rest) const
        {
            SqlQuery q = select(sqlWithPlaceholders, std::forward<FirstArg>(first), std::forward<RestArgs>(rest)...);
            return q.rowCount() > 0 ? q.rows().first().value(0) : Variant();
        }

        bool commit();
        bool rollback();

    private:
        void begin();
        void beginNested(std::shared_ptr<SqlDetail::ActiveTxSlot> parentSlot);
        void cleanup();

        String m_connectionName = "default";
        std::shared_ptr<SqlDetail::ActiveTxSlot> m_txSlot;
        int m_savepointId = 0;
        bool m_isNested = false;
        bool m_registeredInThread = false;
        bool m_active = false;
        bool m_committed = false;
        SqlError m_lastError;
    };

    inline bool SqlTransaction::commit()
    {
        if (!m_active || !m_txSlot)
            return false;
        bool ok = false;
        if (m_isNested)
        {
            const String spName = "kite_sp_" + String::number(m_savepointId);
            const auto res = m_txSlot->execute("RELEASE SAVEPOINT " + spName);
            ok = res.ok;
            if (!ok)
                m_lastError = res.error;
        }
        else
        {
            MutexLocker lock(m_txSlot->mutex);
            ok = m_txSlot->slot.conn && m_txSlot->slot.conn->commitTransaction(m_lastError);
            if (!ok)
                m_txSlot->healthy = false;
        }
        m_committed = ok;
        cleanup();
        return ok;
    }

    inline bool SqlTransaction::rollback()
    {
        if (!m_active || !m_txSlot)
            return false;
        bool ok = false;
        if (m_isNested)
        {
            const String spName = "kite_sp_" + String::number(m_savepointId);
            const auto rbRes = m_txSlot->execute("ROLLBACK TO SAVEPOINT " + spName);
            const auto relRes = m_txSlot->execute("RELEASE SAVEPOINT " + spName);
            ok = rbRes.ok && relRes.ok;
            if (!rbRes.ok)
                m_lastError = rbRes.error;
            else if (!relRes.ok)
                m_lastError = relRes.error;
        }
        else
        {
            MutexLocker lock(m_txSlot->mutex);
            ok = m_txSlot->slot.conn && m_txSlot->slot.conn->rollbackTransaction(m_lastError);
            if (!ok)
                m_txSlot->healthy = false;
        }
        cleanup();
        return ok;
    }

    inline void SqlTransaction::begin()
    {
        if (auto existing = SqlDetail::currentTransactionFor(m_connectionName))
        {
            beginNested(std::move(existing));
            return;
        }

        auto pool = SqlDetail::SqlRegistry::instance().pool(m_connectionName, &m_lastError);
        if (!pool)
            return;

        auto slot = pool->acquire(m_lastError);
        if (!slot.conn)
            return;

        if (!slot.conn->beginTransaction(m_lastError))
        {
            pool->release(std::move(slot), false);
            return;
        }

        m_txSlot = std::make_shared<SqlDetail::ActiveTxSlot>();
        m_txSlot->connectionName = m_connectionName;
        m_txSlot->pool = std::move(pool);
        m_txSlot->slot = std::move(slot);
        m_isNested = false;
        SqlDetail::threadTransactions().append(m_txSlot);
        m_registeredInThread = true;
        m_active = true;
    }

    inline void SqlTransaction::beginNested(std::shared_ptr<SqlDetail::ActiveTxSlot> parentSlot)
    {
        int spId = 0;
        {
            MutexLocker lock(parentSlot->mutex);
            spId = ++parentSlot->savepointDepth;
        }
        const String spName = "kite_sp_" + String::number(spId);
        const auto res = parentSlot->execute("SAVEPOINT " + spName);
        if (!res.ok)
        {
            m_lastError = res.error;
            return;
        }
        m_txSlot = std::move(parentSlot);
        m_savepointId = spId;
        m_isNested = true;
        m_registeredInThread = false;
        m_active = true;
    }

    inline void SqlTransaction::cleanup()
    {
        if (!m_active)
            return;
        m_active = false;
        if (m_registeredInThread)
        {
            auto& stack = SqlDetail::threadTransactions();
            stack.removeIf([&](const std::shared_ptr<SqlDetail::ActiveTxSlot>& item) { return item == m_txSlot; });
            m_registeredInThread = false;
        }
        if (!m_isNested && m_txSlot && m_txSlot->pool)
        {
            MutexLocker lock(m_txSlot->mutex);
            m_txSlot->pool->release(std::move(m_txSlot->slot), m_txSlot->healthy);
        }
        m_txSlot.reset();
    }

    inline SqlQuery::SqlQuery(const SqlTransaction& tx)
        : m_connectionName(tx.connectionName()), m_txSlot(tx.slot())
    {
    }

    inline void SqlQuery::setTransactionSlot(std::shared_ptr<SqlDetail::ActiveTxSlot> txSlot)
    {
        if (txSlot)
            m_connectionName = txSlot->connectionName;
        m_txSlot = std::move(txSlot);
    }

    inline SqlTransaction SqlDatabase::transaction() const
    {
        return SqlTransaction(*this);
    }

    template <typename Fn>
    requires std::invocable<Fn, SqlTransaction&> inline bool SqlDatabase::transaction(Fn&& fn)
    {
        SqlTransaction tx(*this);
        if (!tx.isActive())
        {
            m_lastError = tx.lastError();
            return false;
        }
        using Ret = std::invoke_result_t<Fn, SqlTransaction&>;
        if constexpr (std::is_same_v<Ret, bool>)
        {
            if (!std::invoke(std::forward<Fn>(fn), tx))
            {
                tx.rollback();
                m_lastError = tx.lastError();
                return false;
            }
        }
        else
        {
            std::invoke(std::forward<Fn>(fn), tx);
        }
        if (!tx.commit())
        {
            m_lastError = tx.lastError();
            return false;
        }
        return true;
    }

    inline SqlCommand SqlDatabase::transaction(std::initializer_list<SqlCommand> commands)
    {
        auto cmdList = std::make_shared<List<SqlCommand>>();
        for (const auto& c : commands)
        {
            auto& mutableCmd = const_cast<SqlCommand&>(c);
            cmdList->append(std::move(mutableCmd));
        }

        const String connName = m_connectionName;
        return SqlCommand(
            [connName, cmdList](const std::shared_ptr<SqlDetail::ActiveTxSlot>& parentSlot, SqlError& outErr) -> bool
            {
                SqlTransaction tx = (parentSlot && parentSlot->connectionName == connName)
                                        ? SqlTransaction(parentSlot)
                                        : SqlTransaction(connName);
                if (!tx.isActive())
                {
                    outErr = tx.lastError();
                    return false;
                }
                for (auto& cmd : *cmdList)
                {
                    if (!cmd.execute(tx.slot()))
                    {
                        outErr = cmd.lastError();
                        tx.rollback();
                        return false;
                    }
                }
                if (!tx.commit())
                {
                    outErr = tx.lastError();
                    return false;
                }
                return true;
            },
            true
        );
    }

    namespace SqlDetail
    {
        inline StringList splitSqlStatements(StringView script)
        {
            StringList statements;
            String current;
            bool inSingleQuote = false;
            bool inDoubleQuote = false;
            bool inLineComment = false;

            for (sizetype i = 0; i < script.size(); ++i)
            {
                const char ch = script[i];
                const char next = (i + 1 < script.size()) ? script[i + 1] : '\0';

                if (inLineComment)
                {
                    if (ch == '\n')
                        inLineComment = false;
                    current.append(ch);
                    continue;
                }

                if (!inSingleQuote && !inDoubleQuote && ch == '-' && next == '-')
                {
                    inLineComment = true;
                    current.append(ch);
                    continue;
                }

                if (ch == '\'' && !inDoubleQuote)
                {
                    if (inSingleQuote && next == '\'')
                    {
                        current.append(ch);
                        current.append(next);
                        ++i;
                        continue;
                    }
                    inSingleQuote = !inSingleQuote;
                    current.append(ch);
                    continue;
                }

                if (ch == '"' && !inSingleQuote)
                {
                    inDoubleQuote = !inDoubleQuote;
                    current.append(ch);
                    continue;
                }

                if (ch == ';' && !inSingleQuote && !inDoubleQuote)
                {
                    const String trimmed = current.trimmed();
                    if (!trimmed.isEmpty())
                        statements.append(trimmed);
                    current.clear();
                    continue;
                }

                current.append(ch);
            }

            const String tail = current.trimmed();
            if (!tail.isEmpty())
                statements.append(tail);
            return statements;
        }
    } // namespace SqlDetail

    inline int64 SqlDatabase::schemaVersion()
    {
        if (!exec("CREATE TABLE IF NOT EXISTS _kite_migrations ("
                  "version INTEGER PRIMARY KEY, "
                  "applied_at TEXT NOT NULL)"))
        {
            return -1;
        }
        return scalar("SELECT COALESCE(MAX(version), 0) FROM _kite_migrations").toLongLong();
    }

    inline bool SqlDatabase::migrate(const List<SqlMigrationStep>& steps)
    {
        const int64 currentVersion = schemaVersion();
        if (currentVersion < 0)
            return false;

        List<SqlMigrationStep> ordered = steps;
        std::sort(
            ordered.begin(),
            ordered.end(),
            [](const SqlMigrationStep& a, const SqlMigrationStep& b) { return a.version < b.version; }
        );

        for (const auto& step : ordered)
        {
            if (step.version <= currentVersion)
                continue;

            SqlTransaction tx(m_connectionName);
            if (!tx.isActive())
            {
                m_lastError = tx.lastError();
                return false;
            }

            const StringList stmts = SqlDetail::splitSqlStatements(step.sql);
            for (const String& stmt : stmts)
            {
                if (!exec(stmt))
                {
                    tx.rollback();
                    return false;
                }
            }

            const String appliedAt = DateTime::nowUtc().toIsoString();
            if (!exec("INSERT INTO _kite_migrations (version, applied_at) VALUES (?, ?)", step.version, appliedAt))
            {
                tx.rollback();
                return false;
            }

            if (!tx.commit())
            {
                m_lastError = tx.lastError();
                return false;
            }
        }

        clearSchemaCache();
        return true;
    }

    inline DateTime SqlRecord::dateTime(int index) const
    {
        return SqlDetail::dateTimeFromSqlVariant(value(index));
    }

    inline Date SqlRecord::date(int index) const
    {
        return SqlDetail::dateFromSqlVariant(value(index));
    }

    inline Time SqlRecord::time(int index) const
    {
        return SqlDetail::timeFromSqlVariant(value(index));
    }

    namespace SqlDetail
    {
        inline int resolveColumnTemporalPrecision(
            StringView connectionName,
            StringView rawTableName,
            StringView columnName,
            const std::shared_ptr<ActiveTxSlot>& overrideTx = nullptr
        )
        {
            const String cleanTable = normalizeTableLookupName(rawTableName);
            const String normTable = cleanTable.toLower();
            const String normCol = columnName.trimmed().toLower();
            if (normTable.isEmpty() || normCol.isEmpty())
                return 3;

            auto& reg = SqlRegistry::instance();
            const String resolvedConn = reg.resolveEffectiveConnectionKey(connectionName);
            Map<String, int> cachedCols;
            if (reg.lookupCachedTablePrecisions(resolvedConn, normTable, cachedCols))
            {
                if (cachedCols.contains(normCol))
                    return cachedCols.value(normCol);
                return 3;
            }

            auto pool = reg.pool(resolvedConn);
            if (!pool)
                return 3;

            const String drv = pool->options().driverName.toUpper();
            const auto identTok = Sql::ident(cleanTable);
            if (!identTok.valid)
                return 3;

            Map<String, int> discovered;
            bool queryOk = false;

            if (drv.contains("SQLITE"))
            {
                SqlQuery q(resolvedConn);
                if (overrideTx)
                    q.setTransactionSlot(overrideTx);
                q.prepare("PRAGMA table_info(" + identTok.value + ")");
                if (q.exec())
                {
                    queryOk = true;
                    for (const auto& r : q.rows())
                    {
                        const String cName = r["name"].toString().trimmed().toLower();
                        const int prec = parseTemporalPrecisionFromSqlType(r["type"].toString(), drv);
                        if (!cName.isEmpty() && prec >= 0)
                            discovered.insert(cName, prec);
                    }
                }
            }
            else if (drv.contains("PSQL") || drv.contains("POSTGRES"))
            {
                SqlQuery q(resolvedConn);
                if (overrideTx)
                    q.setTransactionSlot(overrideTx);
                q.prepare(
                    "SELECT column_name, data_type, datetime_precision "
                    "FROM information_schema.columns "
                    "WHERE table_schema = current_schema() AND lower(table_name) = ?"
                );
                q.bindValue(Variant(normTable));
                if (q.exec())
                {
                    queryOk = true;
                    for (const auto& r : q.rows())
                    {
                        const String cName = r["column_name"].toString().trimmed().toLower();
                        const Variant precVar = r["datetime_precision"];
                        int prec = -1;
                        if (precVar.isValid() && !precVar.isNull() && !precVar.toString().trimmed().isEmpty())
                        {
                            bool ok = false;
                            const int pVal = precVar.toString().trimmed().toInt(&ok);
                            if (ok && pVal >= 0)
                                prec = pVal > 6 ? 6 : pVal;
                        }
                        if (prec < 0)
                            prec = parseTemporalPrecisionFromSqlType(r["data_type"].toString(), drv);
                        if (!cName.isEmpty() && prec >= 0)
                            discovered.insert(cName, prec);
                    }
                }
            }
            else
            {
                SqlQuery q(resolvedConn);
                if (overrideTx)
                    q.setTransactionSlot(overrideTx);
                q.prepare(
                    "SELECT COLUMN_NAME, COLUMN_TYPE, DATETIME_PRECISION "
                    "FROM INFORMATION_SCHEMA.COLUMNS "
                    "WHERE TABLE_SCHEMA = DATABASE() AND LOWER(TABLE_NAME) = ?"
                );
                q.bindValue(Variant(normTable));
                if (q.exec())
                {
                    queryOk = true;
                    for (const auto& r : q.rows())
                    {
                        const String cName = r["COLUMN_NAME"].toString().trimmed().toLower();
                        const Variant precVar = r["DATETIME_PRECISION"];
                        int prec = -1;
                        if (precVar.isValid() && !precVar.isNull() && !precVar.toString().trimmed().isEmpty())
                        {
                            bool ok = false;
                            const int pVal = precVar.toString().trimmed().toInt(&ok);
                            if (ok && pVal >= 0)
                                prec = pVal > 6 ? 6 : pVal;
                        }
                        if (prec < 0)
                            prec = parseTemporalPrecisionFromSqlType(r["COLUMN_TYPE"].toString(), drv);
                        if (!cName.isEmpty() && prec >= 0)
                            discovered.insert(cName, prec);
                    }
                }
            }

            if (queryOk)
            {
                reg.storeCachedTablePrecisions(resolvedConn, normTable, discovered);
                if (discovered.contains(normCol))
                    return discovered.value(normCol);
            }
            return 3;
        }
    } // namespace SqlDetail

    inline StringList SqlDatabase::tables() const
    {
        StringList result;
        auto& reg = SqlDetail::SqlRegistry::instance();
        const String resolvedConn = reg.resolveEffectiveConnectionKey(m_connectionName);
        auto pool = reg.pool(resolvedConn);
        if (!pool)
            return result;

        const String drv = pool->options().driverName.toUpper();
        SqlQuery q(resolvedConn);
        if (drv.contains("SQLITE"))
        {
            q.prepare("SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%' ORDER BY name");
            if (q.exec())
            {
                for (const auto& r : q.rows())
                    result.append(r["name"].toString());
            }
        }
        else if (drv.contains("PSQL") || drv.contains("POSTGRES"))
        {
            q.prepare(
                "SELECT table_name FROM information_schema.tables "
                "WHERE table_schema = current_schema() AND table_type = 'BASE TABLE' ORDER BY table_name"
            );
            if (q.exec())
            {
                for (const auto& r : q.rows())
                    result.append(r["table_name"].toString());
            }
        }
        else
        {
            q.prepare(
                "SELECT TABLE_NAME FROM INFORMATION_SCHEMA.TABLES "
                "WHERE TABLE_SCHEMA = DATABASE() AND TABLE_TYPE = 'BASE TABLE' ORDER BY TABLE_NAME"
            );
            if (q.exec())
            {
                for (const auto& r : q.rows())
                    result.append(r["TABLE_NAME"].toString());
            }
        }
        return result;
    }

    inline SqlRecord SqlDatabase::record(StringView tableName) const
    {
        SqlRecord rec;
        const String cleanTable = SqlDetail::normalizeTableLookupName(tableName);
        if (cleanTable.isEmpty() || !SqlDetail::isValidTableRef(cleanTable))
            return rec;

        auto& reg = SqlDetail::SqlRegistry::instance();
        const String resolvedConn = reg.resolveEffectiveConnectionKey(m_connectionName);
        auto pool = reg.pool(resolvedConn);
        if (!pool)
            return rec;

        const String drv = pool->options().driverName.toUpper();
        const auto identTok = Sql::ident(cleanTable);
        if (!identTok.valid)
            return rec;

        SqlQuery q(resolvedConn);
        if (drv.contains("SQLITE"))
        {
            q.prepare("PRAGMA table_info(" + identTok.value + ")");
            if (q.exec())
            {
                for (const auto& r : q.rows())
                    rec.append(r["name"].toString(), Variant());
            }
        }
        else if (drv.contains("PSQL") || drv.contains("POSTGRES"))
        {
            q.prepare(
                "SELECT column_name FROM information_schema.columns "
                "WHERE table_schema = current_schema() AND lower(table_name) = ? ORDER BY ordinal_position"
            );
            q.bindValue(Variant(cleanTable.toLower()));
            if (q.exec())
            {
                for (const auto& r : q.rows())
                    rec.append(r["column_name"].toString(), Variant());
            }
        }
        else
        {
            q.prepare(
                "SELECT COLUMN_NAME FROM INFORMATION_SCHEMA.COLUMNS "
                "WHERE TABLE_SCHEMA = DATABASE() AND LOWER(TABLE_NAME) = ? ORDER BY ORDINAL_POSITION"
            );
            q.bindValue(Variant(cleanTable.toLower()));
            if (q.exec())
            {
                for (const auto& r : q.rows())
                    rec.append(r["COLUMN_NAME"].toString(), Variant());
            }
        }
        return rec;
    }

    inline int SqlDatabase::columnTimePrecision(StringView tableName, StringView columnName) const
    {
        return SqlDetail::resolveColumnTemporalPrecision(m_connectionName, tableName, columnName);
    }

    struct SqlOrder
    {
        String columnSql;
        bool ascending = true;
        StringView tableView{};
        StringView columnView{};

        SqlOrder() noexcept = default;
        SqlOrder(String colSql, bool asc = true) noexcept : columnSql(std::move(colSql)), ascending(asc) {}
        SqlOrder(StringView tbl, StringView col, bool asc = true) noexcept
            : ascending(asc), tableView(tbl), columnView(col)
        {
        }

        bool isZeroCopy() const noexcept
        {
            return columnSql.isEmpty() && !columnView.isEmpty();
        }

        sizetype estimatedLength() const noexcept
        {
            if (isZeroCopy())
                return tableView.isEmpty() ? columnView.size() : (tableView.size() + 1 + columnView.size());
            return columnSql.size();
        }

        void appendColumnTo(String& out) const
        {
            if (isZeroCopy())
            {
                if (!tableView.isEmpty())
                {
                    out.append(tableView);
                    out.append('.');
                }
                out.append(columnView);
            }
            else
            {
                out.append(columnSql);
            }
        }
    };

    namespace SqlDetail
    {
        template <sizetype InlineBytes>
        class InlineSqlBuffer
        {
            static_assert(InlineBytes >= 32, "InlineBytes must be >= 32");

        public:
            InlineSqlBuffer() noexcept = default;

            InlineSqlBuffer(String s)
            {
                if (s.size() <= InlineBytes)
                {
                    m_size = s.size();
                    if (m_size > 0)
                        std::memcpy(m_buf, s.data(), m_size);
                }
                else
                {
                    m_onHeap = true;
                    m_heap = std::move(s);
                }
            }

            InlineSqlBuffer(const InlineSqlBuffer& other)
            {
                if (other.m_onHeap)
                {
                    m_onHeap = true;
                    m_heap = other.m_heap;
                }
                else
                {
                    m_size = other.m_size;
                    if (m_size > 0)
                        std::memcpy(m_buf, other.m_buf, m_size);
                }
            }

            InlineSqlBuffer(InlineSqlBuffer&& other) noexcept
            {
                if (other.m_onHeap)
                {
                    m_onHeap = true;
                    m_heap = std::move(other.m_heap);
                    other.m_onHeap = false;
                    other.m_size = 0;
                }
                else
                {
                    m_size = other.m_size;
                    if (m_size > 0)
                        std::memcpy(m_buf, other.m_buf, m_size);
                    other.m_size = 0;
                }
            }

            InlineSqlBuffer& operator=(const InlineSqlBuffer& other)
            {
                if (this == &other)
                    return *this;
                if (other.m_onHeap)
                {
                    m_onHeap = true;
                    m_size = 0;
                    m_heap = other.m_heap;
                }
                else
                {
                    if (m_onHeap)
                    {
                        m_heap.clear();
                        m_onHeap = false;
                    }
                    m_size = other.m_size;
                    if (m_size > 0)
                        std::memcpy(m_buf, other.m_buf, m_size);
                }
                return *this;
            }

            InlineSqlBuffer& operator=(InlineSqlBuffer&& other) noexcept
            {
                if (this == &other)
                    return *this;
                if (other.m_onHeap)
                {
                    m_onHeap = true;
                    m_size = 0;
                    m_heap = std::move(other.m_heap);
                    other.m_onHeap = false;
                }
                else
                {
                    if (m_onHeap)
                    {
                        m_heap.clear();
                        m_onHeap = false;
                    }
                    m_size = other.m_size;
                    if (m_size > 0)
                        std::memcpy(m_buf, other.m_buf, m_size);
                    other.m_size = 0;
                }
                return *this;
            }

            bool isEmpty() const noexcept
            {
                return m_onHeap ? m_heap.isEmpty() : (m_size == 0);
            }

            sizetype size() const noexcept
            {
                return m_onHeap ? m_heap.size() : m_size;
            }

            StringView view() const noexcept
            {
                return m_onHeap ? StringView(m_heap) : StringView(m_buf, m_size);
            }

            void reserve(sizetype cap)
            {
                if (!m_onHeap && cap > InlineBytes)
                    spill(cap);
                else if (m_onHeap)
                    m_heap.reserve(cap);
            }

            void append(StringView sv)
            {
                if (sv.isEmpty())
                    return;
                if (!m_onHeap)
                {
                    if (m_size + sv.size() <= InlineBytes)
                    {
                        std::memcpy(m_buf + m_size, sv.data(), sv.size());
                        m_size += sv.size();
                        return;
                    }
                    spill(m_size + sv.size());
                }
                m_heap.append(sv);
            }

            void append(char ch)
            {
                if (!m_onHeap)
                {
                    if (m_size + 1 <= InlineBytes)
                    {
                        m_buf[m_size++] = ch;
                        return;
                    }
                    spill(m_size + 1);
                }
                m_heap.append(ch);
            }

            void appendBinaryWrapped(StringView op, StringView rhs)
            {
                const sizetype needed = size() + op.size() + rhs.size() + 2;
                if (!m_onHeap)
                {
                    if (needed <= InlineBytes)
                    {
                        if (m_size > 0)
                            std::memmove(m_buf + 1, m_buf, m_size);
                        m_buf[0] = '(';
                        sizetype pos = m_size + 1;
                        std::memcpy(m_buf + pos, op.data(), op.size());
                        pos += op.size();
                        if (!rhs.isEmpty())
                        {
                            std::memcpy(m_buf + pos, rhs.data(), rhs.size());
                            pos += rhs.size();
                        }
                        m_buf[pos++] = ')';
                        m_size = pos;
                        return;
                    }
                    spill(needed);
                }
                m_heap.reserve(needed);
                m_heap.insert(0, "(");
                m_heap.append(op);
                m_heap.append(rhs);
                m_heap.append(')');
            }

            const String& asString() const
            {
                if (!m_onHeap)
                {
                    m_heap.assign(StringView(m_buf, m_size));
                    m_onHeap = true;
                    m_size = 0;
                }
                return m_heap;
            }

            String& mutableString()
            {
                if (!m_onHeap)
                    spill(m_size);
                return m_heap;
            }

        private:
            void spill(sizetype cap) const
            {
                m_heap.reserve(std::max<sizetype>(cap, InlineBytes * 2));
                if (m_size > 0)
                    m_heap.assign(StringView(m_buf, m_size));
                m_size = 0;
                m_onHeap = true;
            }

            mutable char m_buf[InlineBytes]{};
            mutable sizetype m_size = 0;
            mutable bool m_onHeap = false;
            mutable String m_heap{};
        };

        template <typename T, sizetype InlineCap>
        class InlineSmallList
        {
            static_assert(InlineCap > 0, "InlineCap must be > 0");

        public:
            InlineSmallList() noexcept = default;

            InlineSmallList(std::initializer_list<T> init)
            {
                reserve(init.size());
                for (const auto& item : init)
                    append(item);
            }

            InlineSmallList(const List<T>& list)
            {
                reserve(list.size());
                for (const auto& item : list)
                    append(item);
            }

            InlineSmallList(List<T>&& list)
            {
                if (list.size() <= InlineCap)
                {
                    for (auto& item : list)
                        append(std::move(item));
                }
                else
                {
                    m_onHeap = true;
                    m_heap = std::move(list);
                }
            }

            template <sizetype OtherCap>
            requires(OtherCap != InlineCap)
            InlineSmallList(const InlineSmallList<T, OtherCap>& other)
            {
                const sizetype n = other.size();
                reserve(n);
                for (sizetype i = 0; i < n; ++i)
                    append(other[i]);
            }

            template <sizetype OtherCap>
            requires(OtherCap != InlineCap)
            InlineSmallList(InlineSmallList<T, OtherCap>&& other)
            {
                const sizetype n = other.size();
                reserve(n);
                for (sizetype i = 0; i < n; ++i)
                    append(std::move(other[i]));
            }

            InlineSmallList(const InlineSmallList& other)
            {
                const sizetype n = other.size();
                if (n <= InlineCap)
                {
                    const T* src = other.data();
                    for (sizetype i = 0; i < n; ++i)
                    {
                        new (inlinePtr(i)) T(src[i]);
                        ++m_inlineCount;
                    }
                }
                else
                {
                    m_onHeap = true;
                    m_heap.reserve(n);
                    const T* src = other.data();
                    for (sizetype i = 0; i < n; ++i)
                        m_heap.append(src[i]);
                }
            }

            InlineSmallList(InlineSmallList&& other) noexcept(std::is_nothrow_move_constructible_v<T>)
            {
                if (other.m_onHeap)
                {
                    m_onHeap = true;
                    m_heap = std::move(other.m_heap);
                    other.m_onHeap = false;
                }
                else
                {
                    for (sizetype i = 0; i < other.m_inlineCount; ++i)
                    {
                        new (inlinePtr(i)) T(std::move(*other.inlinePtr(i)));
                        ++m_inlineCount;
                    }
                    other.destroyInline();
                }
            }

            InlineSmallList& operator=(const InlineSmallList& other)
            {
                if (this != &other)
                {
                    clear();
                    const sizetype n = other.size();
                    reserve(n);
                    const T* src = other.data();
                    for (sizetype i = 0; i < n; ++i)
                        append(src[i]);
                }
                return *this;
            }

            InlineSmallList& operator=(InlineSmallList&& other) noexcept(std::is_nothrow_move_constructible_v<T>)
            {
                if (this != &other)
                {
                    clear();
                    if (other.m_onHeap)
                    {
                        m_onHeap = true;
                        m_heap = std::move(other.m_heap);
                        other.m_onHeap = false;
                    }
                    else
                    {
                        for (sizetype i = 0; i < other.m_inlineCount; ++i)
                        {
                            new (inlinePtr(i)) T(std::move(*other.inlinePtr(i)));
                            ++m_inlineCount;
                        }
                        other.destroyInline();
                    }
                }
                return *this;
            }

            ~InlineSmallList()
            {
                destroyInline();
            }

            sizetype size() const noexcept
            {
                return m_onHeap ? m_heap.size() : m_inlineCount;
            }

            bool isEmpty() const noexcept
            {
                return size() == 0;
            }

            void clear() noexcept
            {
                if (m_onHeap)
                {
                    m_heap.clear();
                    m_onHeap = false;
                }
                else
                {
                    destroyInline();
                }
            }

            void reserve(sizetype cap)
            {
                if (cap <= InlineCap && !m_onHeap)
                    return;
                if (!m_onHeap)
                    promoteToHeap(cap);
                else
                    m_heap.reserve(cap);
            }

            void append(const T& value)
            {
                if (!m_onHeap)
                {
                    if (m_inlineCount < InlineCap)
                    {
                        new (inlinePtr(m_inlineCount)) T(value);
                        ++m_inlineCount;
                        return;
                    }
                    promoteToHeap(InlineCap * 2);
                }
                m_heap.append(value);
            }

            void append(T&& value)
            {
                if (!m_onHeap)
                {
                    if (m_inlineCount < InlineCap)
                    {
                        new (inlinePtr(m_inlineCount)) T(std::move(value));
                        ++m_inlineCount;
                        return;
                    }
                    promoteToHeap(InlineCap * 2);
                }
                m_heap.append(std::move(value));
            }

            T& operator[](sizetype idx) noexcept
            {
                return m_onHeap ? m_heap[idx] : *inlinePtr(idx);
            }

            const T& operator[](sizetype idx) const noexcept
            {
                return m_onHeap ? m_heap[idx] : *inlinePtr(idx);
            }

            T* data() noexcept
            {
                return m_onHeap ? m_heap.data() : inlinePtr(0);
            }

            const T* data() const noexcept
            {
                return m_onHeap ? m_heap.data() : inlinePtr(0);
            }

            T* begin() noexcept { return data(); }
            T* end() noexcept { return data() + size(); }
            const T* begin() const noexcept { return data(); }
            const T* end() const noexcept { return data() + size(); }

            List<T> toList() const
            {
                List<T> out;
                const sizetype n = size();
                out.reserve(n);
                const T* src = data();
                for (sizetype i = 0; i < n; ++i)
                    out.append(src[i]);
                return out;
            }

        private:
            T* inlinePtr(sizetype idx) noexcept
            {
                return std::launder(reinterpret_cast<T*>(m_inlineStorage + idx * sizeof(T)));
            }

            const T* inlinePtr(sizetype idx) const noexcept
            {
                return std::launder(reinterpret_cast<const T*>(m_inlineStorage + idx * sizeof(T)));
            }

            void destroyInline() noexcept
            {
                for (sizetype i = m_inlineCount; i > 0; --i)
                    inlinePtr(i - 1)->~T();
                m_inlineCount = 0;
            }

            void promoteToHeap(sizetype targetCap)
            {
                m_heap.reserve(targetCap);
                for (sizetype i = 0; i < m_inlineCount; ++i)
                    m_heap.append(std::move(*inlinePtr(i)));
                destroyInline();
                m_onHeap = true;
            }

            alignas(T) unsigned char m_inlineStorage[InlineCap * sizeof(T)];
            sizetype m_inlineCount = 0;
            bool m_onHeap = false;
            List<T> m_heap;
        };
    } // namespace SqlDetail

    struct SqlCteDefinition
    {
        String name;
        String sql;
        SqlDetail::InlineSmallList<Variant, 8> params;
    };

    struct SqlSubqueryData
    {
        String sql;
        SqlDetail::InlineSmallList<Variant, 8> params;
        List<SqlCteDefinition> ctes;
    };

    enum class SqlLockMode : Kite::uint8
    {
        None = 0,
        ForUpdate,
        ForUpdateNoWait,
        ForUpdateSkipLocked,
        ForShare,
        ForShareNoWait,
        ForShareSkipLocked
    };

    struct SqlUnionBranch
    {
        String sql;
        SqlDetail::InlineSmallList<Variant, 4> params;
        bool all = false;
    };

    template <typename RowType, typename Derived = void> class SqlSelectBuilder;
    template <typename T> struct SqlColumn;

    template <typename RowType = SqlRecord>
    class SqlWith
    {
    public:
        template <typename Subquery>
        requires requires(const Subquery& sq)
        {
            sq.toSubquery();
        }
        SqlWith(StringView cteName, const Subquery& subquery, StringView connectionName = {})
            : m_name(cteName.toString()), m_validatedName(m_name)
        {
            initFromSubquery(subquery, connectionName);
        }

        template <typename Subquery>
        requires requires(const Subquery& sq)
        {
            sq.toSubquery();
        }
        explicit SqlWith(const Subquery& subquery, StringView connectionName = {})
            : m_name("_kite_cte_" + String::number(nextAutoId())), m_validatedName(m_name)
        {
            initFromSubquery(subquery, connectionName);
        }

        SqlWith(const SqlWith& other)
            : m_name(other.m_name), m_validatedName(m_name),
              m_connectionName(other.m_connectionName), m_definition(other.m_definition)
        {
        }

        SqlWith(SqlWith&& other) noexcept
            : m_name(std::move(other.m_name)), m_validatedName(m_name),
              m_connectionName(std::move(other.m_connectionName)), m_definition(std::move(other.m_definition))
        {
            other.m_validatedName = SqlValidatedIdent{};
        }

        SqlWith& operator=(const SqlWith& other)
        {
            if (this != &other)
            {
                m_name = other.m_name;
                m_validatedName = SqlValidatedIdent(m_name);
                m_connectionName = other.m_connectionName;
                m_definition = other.m_definition;
            }
            return *this;
        }

        SqlWith& operator=(SqlWith&& other) noexcept
        {
            if (this != &other)
            {
                m_name = std::move(other.m_name);
                m_validatedName = SqlValidatedIdent(m_name);
                other.m_validatedName = SqlValidatedIdent{};
                m_connectionName = std::move(other.m_connectionName);
                m_definition = std::move(other.m_definition);
            }
            return *this;
        }

        StringView tableName() const noexcept { return m_name; }
        SqlValidatedTableRef validatedTableName() const noexcept
        {
            SqlValidatedTableRef ref;
            ref.value = m_validatedName.value;
            ref.valid = m_validatedName.valid;
            return ref;
        }
        StringView connectionName() const noexcept { return m_connectionName; }
        const SqlCteDefinition& definition() const noexcept { return m_definition; }
        const List<SqlCteDefinition>& prerequisites() const noexcept { return m_prerequisites; }

        template <typename T>
        SqlColumn<T> operator()(const SqlColumn<T>& tableCol) const noexcept;

        SqlColumn<Variant> operator[](StringView colName) const noexcept;

        template <typename T = Variant>
        SqlColumn<T> col(StringView colName) const noexcept;

        SqlSelectBuilder<RowType> select() const;

        template <typename FirstCol, typename... RestCols>
        SqlSelectBuilder<RowType> select(FirstCol&& firstCol, RestCols&&... restCols) const;

    private:
        static int64 nextAutoId() noexcept
        {
            static AtomicInt counter{0};
            return counter.fetch_add(1) + 1;
        }

        template <typename Subquery>
        void initFromSubquery(const Subquery& subquery, StringView connectionName)
        {
            if (!connectionName.isEmpty())
                m_connectionName = connectionName.toString();
            else if constexpr (requires(const Subquery& sq) { sq.connectionName(); })
                m_connectionName = subquery.connectionName();
            else
                m_connectionName = "default";

            const SqlSubqueryData sub = subquery.toSubquery();
            m_definition.name = m_name;
            m_definition.sql = sub.sql;
            m_definition.params = sub.params;
            m_prerequisites = sub.ctes;
        }

        String m_name;
        SqlValidatedIdent m_validatedName;
        String m_connectionName;
        SqlCteDefinition m_definition;
        List<SqlCteDefinition> m_prerequisites;
    };

    struct SqlTemporalParamHint
    {
        sizetype paramIndex = 0;
        StringView tableName{};
        StringView columnName{};
        int8 explicitPrecision = -1;
        bool isTimeOnly = false;
    };

    class SqlExpr
    {
    public:
        using ParamStorage = SqlDetail::InlineSmallList<Variant, 4>;

        SqlExpr() = default;

        SqlExpr(String sql, ParamStorage params = {}) : m_sql(std::move(sql)), m_params(std::move(params)) {}

        SqlExpr(String sql, Variant singleParam) : m_sql(std::move(sql))
        {
            m_params.append(std::move(singleParam));
        }

        SqlExpr(StringView tableView, StringView colView, StringView opSuffix)
        {
            if (!tableView.isEmpty())
            {
                m_sql.append(tableView);
                m_sql.append('.');
            }
            m_sql.append(colView);
            m_sql.append(opSuffix);
        }

        void addTemporalHint(SqlTemporalParamHint hint)
        {
            m_temporalHints.append(hint);
        }

        const List<SqlTemporalParamHint>& temporalHints() const noexcept
        {
            return m_temporalHints;
        }

        void resolveTemporalParams(
            StringView connectionName,
            StringView fallbackTableName = {},
            const std::shared_ptr<SqlDetail::ActiveTxSlot>& txSlot = nullptr
        )
        {
            if (m_temporalHints.isEmpty())
                return;
            for (const auto& h : m_temporalHints)
            {
                if (h.paramIndex >= m_params.size())
                    continue;
                int prec = h.explicitPrecision;
                if (prec < 0)
                {
                    const StringView tbl = h.tableName.isEmpty() ? fallbackTableName : h.tableName;
                    prec = SqlDetail::resolveColumnTemporalPrecision(connectionName, tbl, h.columnName, txSlot);
                }
                m_params[h.paramIndex] = SqlDetail::reformatTemporalVariant(m_params[h.paramIndex], prec, h.isTimeOnly);
            }
            m_temporalHints.clear();
        }

        bool isEmpty() const noexcept
        {
            return m_sql.isEmpty();
        }

        StringView sqlView() const noexcept
        {
            return m_sql.view();
        }

        const String& sql() const
        {
            return m_sql.asString();
        }

        String& mutableSql()
        {
            return m_sql.mutableString();
        }

        const ParamStorage& params() const noexcept
        {
            return m_params;
        }

        ParamStorage& mutableParams() noexcept
        {
            return m_params;
        }

        const List<SqlCteDefinition>& ctes() const noexcept
        {
            return m_ctes;
        }

        List<SqlCteDefinition>& mutableCtes() noexcept
        {
            return m_ctes;
        }

        void setCtes(List<SqlCteDefinition> ctes)
        {
            m_ctes = std::move(ctes);
        }

        void appendUniqueCtes(const List<SqlCteDefinition>& otherCtes)
        {
            for (const auto& cte : otherCtes)
            {
                bool exists = false;
                const StringView target = StringView(cte.name).trimmed();
                for (const auto& cur : m_ctes)
                {
                    if (StringView(cur.name).trimmed() == target)
                    {
                        exists = true;
                        break;
                    }
                }
                if (!exists)
                    m_ctes.append(cte);
            }
        }

        void appendUniqueCtes(List<SqlCteDefinition>&& otherCtes)
        {
            for (auto& cte : otherCtes)
            {
                bool exists = false;
                const StringView target = StringView(cte.name).trimmed();
                for (const auto& cur : m_ctes)
                {
                    if (StringView(cur.name).trimmed() == target)
                    {
                        exists = true;
                        break;
                    }
                }
                if (!exists)
                    m_ctes.append(std::move(cte));
            }
        }

        void appendAnd(const SqlExpr& rhs)
        {
            if (rhs.isEmpty())
                return;
            if (isEmpty())
            {
                *this = rhs;
                return;
            }
            m_sql.appendBinaryWrapped(" AND ", rhs.m_sql.view());
            const sizetype baseParamOffset = m_params.size();
            if (!rhs.m_params.isEmpty())
            {
                m_params.reserve(m_params.size() + rhs.m_params.size());
                for (const auto& p : rhs.m_params)
                    m_params.append(p);
            }
            for (auto h : rhs.m_temporalHints)
            {
                h.paramIndex += baseParamOffset;
                m_temporalHints.append(h);
            }
            if (!rhs.m_ctes.isEmpty())
                appendUniqueCtes(rhs.m_ctes);
        }

        void appendAnd(SqlExpr&& rhs)
        {
            if (rhs.isEmpty())
                return;
            if (isEmpty())
            {
                *this = std::move(rhs);
                return;
            }
            m_sql.appendBinaryWrapped(" AND ", rhs.m_sql.view());
            const sizetype baseParamOffset = m_params.size();
            if (!rhs.m_params.isEmpty())
            {
                m_params.reserve(m_params.size() + rhs.m_params.size());
                for (auto& p : rhs.m_params)
                    m_params.append(std::move(p));
            }
            for (auto h : rhs.m_temporalHints)
            {
                h.paramIndex += baseParamOffset;
                m_temporalHints.append(h);
            }
            if (!rhs.m_ctes.isEmpty())
                appendUniqueCtes(std::move(rhs.m_ctes));
        }

        SqlExpr operator&&(const SqlExpr& rhs) const &
        {
            if (isEmpty())
                return rhs;
            if (rhs.isEmpty())
                return *this;
            SqlExpr out = *this;
            out.appendAnd(rhs);
            return out;
        }

        SqlExpr operator&&(const SqlExpr& rhs) &&
        {
            if (isEmpty())
                return rhs;
            if (rhs.isEmpty())
                return std::move(*this);
            appendAnd(rhs);
            return std::move(*this);
        }

        SqlExpr operator&&(SqlExpr&& rhs) &&
        {
            if (isEmpty())
                return std::move(rhs);
            if (rhs.isEmpty())
                return std::move(*this);
            appendAnd(std::move(rhs));
            return std::move(*this);
        }

        SqlExpr operator||(const SqlExpr& rhs) const &
        {
            if (isEmpty())
                return rhs;
            if (rhs.isEmpty())
                return *this;
            ParamStorage combined;
            combined.reserve(m_params.size() + rhs.m_params.size());
            for (const auto& p : m_params)
                combined.append(p);
            for (const auto& p : rhs.m_params)
                combined.append(p);
            SqlExpr out = *this;
            out.m_sql.appendBinaryWrapped(" OR ", rhs.m_sql.view());
            out.m_params = std::move(combined);
            out.m_hasTopLevelOr = true;
            const sizetype baseParamOffset = m_params.size();
            for (auto h : rhs.m_temporalHints)
            {
                h.paramIndex += baseParamOffset;
                out.m_temporalHints.append(h);
            }
            if (!rhs.m_ctes.isEmpty())
                out.appendUniqueCtes(rhs.m_ctes);
            return out;
        }

        SqlExpr operator||(SqlExpr&& rhs) &&
        {
            if (isEmpty())
                return std::move(rhs);
            if (rhs.isEmpty())
                return std::move(*this);
            m_sql.appendBinaryWrapped(" OR ", rhs.m_sql.view());
            const sizetype baseParamOffset = m_params.size();
            if (!rhs.m_params.isEmpty())
            {
                m_params.reserve(m_params.size() + rhs.m_params.size());
                for (auto& p : rhs.m_params)
                    m_params.append(std::move(p));
            }
            for (auto h : rhs.m_temporalHints)
            {
                h.paramIndex += baseParamOffset;
                m_temporalHints.append(h);
            }
            if (!rhs.m_ctes.isEmpty())
                appendUniqueCtes(std::move(rhs.m_ctes));
            m_hasTopLevelOr = true;
            return std::move(*this);
        }

        SqlExpr operator!() const &
        {
            if (isEmpty())
                return *this;
            const StringView inner = m_sql.view();
            SqlExpr out;
            out.m_sql.reserve(inner.size() + 6);
            out.m_sql.append("NOT (");
            out.m_sql.append(inner);
            out.m_sql.append(')');
            out.m_params = m_params;
            out.m_temporalHints = m_temporalHints;
            if (!m_ctes.isEmpty())
                out.setCtes(m_ctes);
            return out;
        }

        SqlExpr operator!() &&
        {
            if (isEmpty())
                return std::move(*this);
            const StringView inner = m_sql.view();
            SqlDetail::InlineSqlBuffer<64> wrapped;
            wrapped.reserve(inner.size() + 6);
            wrapped.append("NOT (");
            wrapped.append(inner);
            wrapped.append(')');
            m_sql = std::move(wrapped);
            m_hasTopLevelOr = false;
            return std::move(*this);
        }

    private:
        SqlDetail::InlineSqlBuffer<64> m_sql;
        ParamStorage m_params;
        List<SqlTemporalParamHint> m_temporalHints;
        List<SqlCteDefinition> m_ctes;
        bool m_hasTopLevelOr = false;
    };

    template <typename Subquery>
    requires requires(const Subquery& sq)
    {
        sq.toSubquery();
    }
    inline SqlExpr SqlExists(const Subquery& subquery)
    {
        SqlSubqueryData sub = subquery.toSubquery();
        SqlExpr out("EXISTS (" + sub.sql + ")", std::move(sub.params));
        if (!sub.ctes.isEmpty())
            out.setCtes(std::move(sub.ctes));
        return out;
    }

    template <typename Subquery>
    requires requires(const Subquery& sq)
    {
        sq.toSubquery();
    }
    inline SqlExpr SqlNotExists(const Subquery& subquery)
    {
        SqlSubqueryData sub = subquery.toSubquery();
        SqlExpr out("NOT EXISTS (" + sub.sql + ")", std::move(sub.params));
        if (!sub.ctes.isEmpty())
            out.setCtes(std::move(sub.ctes));
        return out;
    }

    struct SqlColumnRef
    {
        StringView table;
        StringView name;
        SqlValidatedIdent validatedTable{};
        SqlValidatedIdent validatedName{};
        String customSql{};

        SqlColumnRef() noexcept = default;
        SqlColumnRef(StringView tbl, StringView col) noexcept
            : table(tbl), name(col), validatedTable(tbl), validatedName(col)
        {
        }
        template <typename S1, typename S2>
        requires(SqlDetail::RvalueOwningString<S1> || SqlDetail::RvalueOwningString<S2>)
        SqlColumnRef(S1&&, S2&&) = delete;
        SqlColumnRef(SqlValidatedIdent tbl, SqlValidatedIdent col) noexcept
            : table(tbl.value), name(col.value), validatedTable(tbl), validatedName(col)
        {
        }

        static SqlColumnRef raw(String exprSql)
        {
            SqlColumnRef ref;
            ref.customSql = std::move(exprSql);
            return ref;
        }

        constexpr StringView columnName() const noexcept { return name; }

        String qualifiedName() const
        {
            if (!customSql.isEmpty())
                return customSql;
            const StringView colId = validatedName.view();
            if (table.isEmpty())
                return colId.toString();
            const StringView tblId = validatedTable.view();
            String out;
            out.reserve(tblId.size() + colId.size() + 1);
            out.append(tblId);
            out.append('.');
            out.append(colId);
            return out;
        }
    };

    struct SqlAggregate
    {
        String exprSql;
        String aliasName;

        explicit SqlAggregate(String sql, String alias = {}) : exprSql(std::move(sql)), aliasName(std::move(alias)) {}

        SqlAggregate as(String alias) const
        {
            return SqlAggregate(exprSql, std::move(alias));
        }

        operator SqlColumnRef() const
        {
            if (aliasName.isEmpty())
                return SqlColumnRef::raw(exprSql);
            return SqlColumnRef::raw(exprSql + " AS " + Sql::ident(aliasName).value);
        }

        template <typename U> SqlExpr operator==(const U& val) const { return SqlExpr(exprSql + " = ?", {Variant(val)}); }
        template <typename U> SqlExpr operator!=(const U& val) const { return SqlExpr(exprSql + " != ?", {Variant(val)}); }
        template <typename U> SqlExpr operator<(const U& val) const { return SqlExpr(exprSql + " < ?", {Variant(val)}); }
        template <typename U> SqlExpr operator<=(const U& val) const { return SqlExpr(exprSql + " <= ?", {Variant(val)}); }
        template <typename U> SqlExpr operator>(const U& val) const { return SqlExpr(exprSql + " > ?", {Variant(val)}); }
        template <typename U> SqlExpr operator>=(const U& val) const { return SqlExpr(exprSql + " >= ?", {Variant(val)}); }
    };

    inline SqlAggregate SqlCount(StringView alias = "count")
    {
        return SqlAggregate("COUNT(*)", alias.toString());
    }

    template <typename ColType>
    requires(!std::is_convertible_v<ColType, StringView>)
    inline SqlAggregate SqlCount(const ColType& col, StringView alias = "count")
    {
        return SqlAggregate("COUNT(" + SqlColumnRef(col).qualifiedName() + ")", alias.toString());
    }

    template <typename ColType> inline SqlAggregate SqlSum(const ColType& col, StringView alias = "sum")
    {
        return SqlAggregate("SUM(" + SqlColumnRef(col).qualifiedName() + ")", alias.toString());
    }

    template <typename ColType> inline SqlAggregate SqlAvg(const ColType& col, StringView alias = "avg")
    {
        return SqlAggregate("AVG(" + SqlColumnRef(col).qualifiedName() + ")", alias.toString());
    }

    template <typename ColType> inline SqlAggregate SqlMin(const ColType& col, StringView alias = "min")
    {
        return SqlAggregate("MIN(" + SqlColumnRef(col).qualifiedName() + ")", alias.toString());
    }

    template <typename ColType> inline SqlAggregate SqlMax(const ColType& col, StringView alias = "max")
    {
        return SqlAggregate("MAX(" + SqlColumnRef(col).qualifiedName() + ")", alias.toString());
    }

    struct SqlColumnPairExpr
    {
        SqlValidatedIdent lhsTable{};
        SqlValidatedIdent lhsCol{};
        SqlValidatedIdent rhsTable{};
        SqlValidatedIdent rhsCol{};

        constexpr sizetype estimatedSqlSize() const noexcept
        {
            const StringView lt = lhsTable.view();
            const StringView lc = lhsCol.view();
            const StringView rt = rhsTable.view();
            const StringView rc = rhsCol.view();
            return (lt.isEmpty() ? 0 : (lt.size() + 1)) + lc.size() + 3 + (rt.isEmpty() ? 0 : (rt.size() + 1)) + rc.size();
        }

        void appendTo(String& out) const
        {
            const StringView lt = lhsTable.view();
            const StringView lc = lhsCol.view();
            const StringView rt = rhsTable.view();
            const StringView rc = rhsCol.view();
            if (!lt.isEmpty())
            {
                out.append(lt);
                out.append('.');
            }
            out.append(lc);
            out.append(" = ");
            if (!rt.isEmpty())
            {
                out.append(rt);
                out.append('.');
            }
            out.append(rc);
        }

        String toSqlString() const
        {
            String s;
            s.reserve(estimatedSqlSize());
            appendTo(s);
            return s;
        }

        operator SqlExpr() const { return SqlExpr(toSqlString()); }
        SqlExpr operator&&(const SqlExpr& rhs) const { SqlExpr l = *this; l.appendAnd(rhs); return l; }
        SqlExpr operator&&(SqlExpr&& rhs) const { SqlExpr l = *this; l.appendAnd(std::move(rhs)); return l; }
        SqlExpr operator||(const SqlExpr& rhs) const { return static_cast<SqlExpr>(*this) || rhs; }
        SqlExpr operator||(SqlExpr&& rhs) const { return static_cast<SqlExpr>(*this) || std::move(rhs); }
        SqlExpr operator!() const { return !static_cast<SqlExpr>(*this); }
    };

    template <typename T> struct SqlColumn
    {
        StringView name;
        StringView table{};
        SqlValidatedIdent validatedName{};
        SqlValidatedIdent validatedTable{};
        int8 precision = -1;

        constexpr explicit SqlColumn(StringView colName, StringView tblName = {}, int8 colPrecision = -1) noexcept
            : name(colName), table(tblName), validatedName(colName), validatedTable(tblName), precision(colPrecision)
        {
        }
        constexpr SqlColumn(SqlValidatedIdent colName, SqlValidatedIdent tblName = {}, int8 colPrecision = -1) noexcept
            : name(colName.value), table(tblName.value), validatedName(colName), validatedTable(tblName),
              precision(colPrecision)
        {
        }
        template <typename S1, typename S2 = StringView>
        requires(SqlDetail::RvalueOwningString<S1> || SqlDetail::RvalueOwningString<S2>)
        explicit SqlColumn(S1&&, S2&& = {}, int8 = -1) = delete;

        constexpr SqlColumn withPrecision(int8 colPrecision) const noexcept
        {
            return SqlColumn{validatedName, validatedTable, colPrecision};
        }

        template <typename U>
        static constexpr bool isTemporalParamType() noexcept
        {
            using Decayed = std::remove_cvref_t<U>;
            return std::is_same_v<Decayed, DateTime> || std::is_same_v<Decayed, Date> || std::is_same_v<Decayed, Time>;
        }

        template <typename U>
        static constexpr bool isAllowedComparisonValue() noexcept
        {
            using Decayed = std::remove_cvref_t<U>;
            return !std::is_same_v<Decayed, std::nullptr_t> &&
                   (std::constructible_from<Variant, const U&> || isTemporalParamType<U>());
        }

        template <typename U>
        Variant bindColumnParam(const U& val, SqlExpr* outExpr = nullptr, sizetype paramIdx = 0) const
        {
            using Decayed = std::remove_cvref_t<U>;
            if constexpr (std::is_same_v<Decayed, DateTime>)
            {
                if (outExpr && precision < 0)
                {
                    outExpr->addTemporalHint({paramIdx, table, name, -1, false});
                    return SqlDetail::dateTimeToSqlVariant(val, 6);
                }
                return SqlDetail::dateTimeToSqlVariant(val, precision >= 0 ? precision : 3);
            }
            else if constexpr (std::is_same_v<Decayed, Date>)
            {
                return SqlDetail::dateToSqlVariant(val);
            }
            else if constexpr (std::is_same_v<Decayed, Time>)
            {
                if (outExpr && precision < 0)
                {
                    outExpr->addTemporalHint({paramIdx, table, name, -1, true});
                    return SqlDetail::timeToSqlVariant(val, 6);
                }
                return SqlDetail::timeToSqlVariant(val, precision >= 0 ? precision : 3);
            }
            else
            {
                return Variant(val);
            }
        }

        operator SqlColumnRef() const noexcept
        {
            return SqlColumnRef{validatedTable, validatedName};
        }

        String buildExprWithSuffix(StringView suffix) const
        {
            const StringView colId = validatedName.view();
            if (table.isEmpty())
            {
                String s;
                s.reserve(colId.size() + suffix.size());
                s.append(colId);
                s.append(suffix);
                return s;
            }
            const StringView tblId = validatedTable.view();
            String s;
            s.reserve(tblId.size() + 1 + colId.size() + suffix.size());
            s.append(tblId);
            s.append('.');
            s.append(colId);
            s.append(suffix);
            return s;
        }

        String qualifiedName() const
        {
            return buildExprWithSuffix({});
        }

        SqlOrder asc() const noexcept
        {
            return SqlOrder{table.isEmpty() ? StringView{} : validatedTable.view(), validatedName.view(), true};
        }

        SqlOrder desc() const noexcept
        {
            return SqlOrder{table.isEmpty() ? StringView{} : validatedTable.view(), validatedName.view(), false};
        }

        operator SqlOrder() const
        {
            return asc();
        }

        SqlExpr operator==(std::nullptr_t) const
        {
            return isNull();
        }

        SqlExpr operator!=(std::nullptr_t) const
        {
            return isNotNull();
        }

        template <typename U>
        requires(isAllowedComparisonValue<U>())
        SqlExpr operator==(const U& val) const
        {
            SqlExpr expr(table.isEmpty() ? StringView{} : validatedTable.view(), validatedName.view(), " = ?");
            expr.mutableParams().append(bindColumnParam(val, &expr, 0));
            return expr;
        }

        template <typename U>
        requires(isAllowedComparisonValue<U>())
        SqlExpr operator!=(const U& val) const
        {
            SqlExpr expr(table.isEmpty() ? StringView{} : validatedTable.view(), validatedName.view(), " != ?");
            expr.mutableParams().append(bindColumnParam(val, &expr, 0));
            return expr;
        }

        template <typename U>
        requires(isAllowedComparisonValue<U>())
        SqlExpr operator<(const U& val) const
        {
            SqlExpr expr(table.isEmpty() ? StringView{} : validatedTable.view(), validatedName.view(), " < ?");
            expr.mutableParams().append(bindColumnParam(val, &expr, 0));
            return expr;
        }

        template <typename U>
        requires(isAllowedComparisonValue<U>())
        SqlExpr operator<=(const U& val) const
        {
            SqlExpr expr(table.isEmpty() ? StringView{} : validatedTable.view(), validatedName.view(), " <= ?");
            expr.mutableParams().append(bindColumnParam(val, &expr, 0));
            return expr;
        }

        template <typename U>
        requires(isAllowedComparisonValue<U>())
        SqlExpr operator>(const U& val) const
        {
            SqlExpr expr(table.isEmpty() ? StringView{} : validatedTable.view(), validatedName.view(), " > ?");
            expr.mutableParams().append(bindColumnParam(val, &expr, 0));
            return expr;
        }

        template <typename U>
        requires(isAllowedComparisonValue<U>())
        SqlExpr operator>=(const U& val) const
        {
            SqlExpr expr(table.isEmpty() ? StringView{} : validatedTable.view(), validatedName.view(), " >= ?");
            expr.mutableParams().append(bindColumnParam(val, &expr, 0));
            return expr;
        }

        template <typename U> constexpr SqlColumnPairExpr operator==(const SqlColumn<U>& other) const noexcept
        {
            return SqlColumnPairExpr{
                table.isEmpty() ? SqlValidatedIdent{} : validatedTable,
                validatedName,
                other.table.isEmpty() ? SqlValidatedIdent{} : other.validatedTable,
                other.validatedName
            };
        }

        SqlExpr like(StringView pattern) const
        {
            return SqlExpr(qualifiedName() + " LIKE ?", {Variant(pattern)});
        }

        SqlExpr notLike(StringView pattern) const
        {
            return SqlExpr(qualifiedName() + " NOT LIKE ?", {Variant(pattern)});
        }

        SqlExpr contains(StringView text) const
        {
            String escaped;
            for (sizetype i = 0; i < text.size(); ++i)
            {
                const char ch = text[i];
                if (ch == '%' || ch == '_' || ch == '\\')
                    escaped.append('\\');
                escaped.append(ch);
            }
            return SqlExpr(qualifiedName() + " LIKE ? ESCAPE '\\'", {Variant("%" + escaped + "%")});
        }

        SqlExpr isNull() const
        {
            return SqlExpr(qualifiedName() + " IS NULL");
        }

        SqlExpr isNotNull() const
        {
            return SqlExpr(qualifiedName() + " IS NOT NULL");
        }

        template <typename U>
        requires(isAllowedComparisonValue<U>())
        SqlExpr between(const U& low, const U& high) const
        {
            SqlExpr expr(qualifiedName() + " BETWEEN ? AND ?");
            expr.mutableParams().append(bindColumnParam(low, &expr, 0));
            expr.mutableParams().append(bindColumnParam(high, &expr, 1));
            return expr;
        }

        template <std::ranges::input_range R>
        requires(!std::same_as<std::remove_cvref_t<R>, String> &&
                 !std::same_as<std::remove_cvref_t<R>, StringView> &&
                 !std::same_as<std::remove_cvref_t<R>, ByteArray> &&
                 !std::same_as<std::remove_cvref_t<R>, ByteArrayView> &&
                 !std::same_as<std::remove_cvref_t<R>, std::string> &&
                 !std::same_as<std::remove_cvref_t<R>, std::string_view> &&
                 !requires(const R& sq) { sq.toSubquery(); } &&
                 isAllowedComparisonValue<std::ranges::range_reference_t<R>>())
        SqlExpr in(R&& items) const
        {
            String s = qualifiedName() + " IN (";
            SqlExpr expr;
            sizetype idx = 0;
            for (auto&& item : items)
            {
                if (idx > 0)
                    s.append(", ");
                s.append('?');
                expr.mutableParams().append(bindColumnParam(item, &expr, idx));
                ++idx;
            }
            if (idx == 0)
                return SqlExpr("1 = 0");
            s.append(')');
            expr.mutableSql() = std::move(s);
            return expr;
        }

        template <typename Item> SqlExpr in(std::initializer_list<Item> items) const
        {
            return in(std::span<const Item>(items.begin(), items.size()));
        }

        template <typename Subquery>
        requires requires(const Subquery& sq)
        {
            sq.toSubquery();
        }
        SqlExpr in(const Subquery& subquery) const
        {
            SqlSubqueryData sub = subquery.toSubquery();
            SqlExpr out(qualifiedName() + " IN (" + sub.sql + ")", std::move(sub.params));
            if (!sub.ctes.isEmpty())
                out.setCtes(std::move(sub.ctes));
            return out;
        }

        template <std::ranges::input_range R>
        requires(!std::same_as<std::remove_cvref_t<R>, String> &&
                 !std::same_as<std::remove_cvref_t<R>, StringView> &&
                 !std::same_as<std::remove_cvref_t<R>, ByteArray> &&
                 !std::same_as<std::remove_cvref_t<R>, ByteArrayView> &&
                 !std::same_as<std::remove_cvref_t<R>, std::string> &&
                 !std::same_as<std::remove_cvref_t<R>, std::string_view> &&
                 !requires(const R& sq) { sq.toSubquery(); } &&
                 isAllowedComparisonValue<std::ranges::range_reference_t<R>>())
        SqlExpr notIn(R&& items) const
        {
            String s = qualifiedName() + " NOT IN (";
            SqlExpr expr;
            sizetype idx = 0;
            for (auto&& item : items)
            {
                if (idx > 0)
                    s.append(", ");
                s.append('?');
                expr.mutableParams().append(bindColumnParam(item, &expr, idx));
                ++idx;
            }
            if (idx == 0)
                return SqlExpr("1 = 1");
            s.append(')');
            expr.mutableSql() = std::move(s);
            return expr;
        }

        template <typename Item> SqlExpr notIn(std::initializer_list<Item> items) const
        {
            return notIn(std::span<const Item>(items.begin(), items.size()));
        }

        template <typename Subquery>
        requires requires(const Subquery& sq)
        {
            sq.toSubquery();
        }
        SqlExpr notIn(const Subquery& subquery) const
        {
            SqlSubqueryData sub = subquery.toSubquery();
            SqlExpr out(qualifiedName() + " NOT IN (" + sub.sql + ")", std::move(sub.params));
            if (!sub.ctes.isEmpty())
                out.setCtes(std::move(sub.ctes));
            return out;
        }

        template <typename Subquery>
        requires requires(const Subquery& sq)
        {
            sq.toSubquery();
        }
        SqlExpr operator==(const Subquery& subquery) const
        {
            SqlSubqueryData sub = subquery.toSubquery();
            SqlExpr out(qualifiedName() + " = (" + sub.sql + ")", std::move(sub.params));
            if (!sub.ctes.isEmpty())
                out.setCtes(std::move(sub.ctes));
            return out;
        }

        template <typename Subquery>
        requires requires(const Subquery& sq)
        {
            sq.toSubquery();
        }
        SqlExpr operator!=(const Subquery& subquery) const
        {
            SqlSubqueryData sub = subquery.toSubquery();
            SqlExpr out(qualifiedName() + " != (" + sub.sql + ")", std::move(sub.params));
            if (!sub.ctes.isEmpty())
                out.setCtes(std::move(sub.ctes));
            return out;
        }

        template <typename Subquery>
        requires requires(const Subquery& sq)
        {
            sq.toSubquery();
        }
        SqlExpr operator<(const Subquery& subquery) const
        {
            SqlSubqueryData sub = subquery.toSubquery();
            SqlExpr out(qualifiedName() + " < (" + sub.sql + ")", std::move(sub.params));
            if (!sub.ctes.isEmpty())
                out.setCtes(std::move(sub.ctes));
            return out;
        }

        template <typename Subquery>
        requires requires(const Subquery& sq)
        {
            sq.toSubquery();
        }
        SqlExpr operator<=(const Subquery& subquery) const
        {
            SqlSubqueryData sub = subquery.toSubquery();
            SqlExpr out(qualifiedName() + " <= (" + sub.sql + ")", std::move(sub.params));
            if (!sub.ctes.isEmpty())
                out.setCtes(std::move(sub.ctes));
            return out;
        }

        template <typename Subquery>
        requires requires(const Subquery& sq)
        {
            sq.toSubquery();
        }
        SqlExpr operator>(const Subquery& subquery) const
        {
            SqlSubqueryData sub = subquery.toSubquery();
            SqlExpr out(qualifiedName() + " > (" + sub.sql + ")", std::move(sub.params));
            if (!sub.ctes.isEmpty())
                out.setCtes(std::move(sub.ctes));
            return out;
        }

        template <typename Subquery>
        requires requires(const Subquery& sq)
        {
            sq.toSubquery();
        }
        SqlExpr operator>=(const Subquery& subquery) const
        {
            SqlSubqueryData sub = subquery.toSubquery();
            SqlExpr out(qualifiedName() + " >= (" + sub.sql + ")", std::move(sub.params));
            if (!sub.ctes.isEmpty())
                out.setCtes(std::move(sub.ctes));
            return out;
        }
    };

    template <typename T> T SqlRecord::operator[](const SqlColumn<T>& col) const
    {
        const int idx = indexOfQualified(col.qualifiedName(), col.name);
        const Variant v = value(idx);
        if constexpr (std::is_same_v<T, String>)
            return v.toString();
        else if constexpr (std::is_same_v<T, int64>)
            return v.toLongLong();
        else if constexpr (std::is_same_v<T, int>)
            return v.toInt();
        else if constexpr (std::is_same_v<T, double>)
            return v.toDouble();
        else if constexpr (std::is_same_v<T, bool>)
            return v.toBool();
        else if constexpr (std::is_same_v<T, ByteArray>)
            return v.toByteArray();
        else if constexpr (std::is_same_v<T, DateTime>)
            return SqlDetail::dateTimeFromSqlVariant(v);
        else if constexpr (std::is_same_v<T, Date>)
            return SqlDetail::dateFromSqlVariant(v);
        else if constexpr (std::is_same_v<T, Time>)
            return SqlDetail::timeFromSqlVariant(v);
        else
            return v.template value<T>();
    }

    template <typename RowType, typename Derived> class SqlSelectBuilder
    {
    public:
        using row_type = RowType;

    private:
        using Self = std::conditional_t<std::is_void_v<Derived>, SqlSelectBuilder<RowType, void>, Derived>;

        Self& self() & noexcept
        {
            return static_cast<Self&>(*this);
        }

        Self&& self() && noexcept
        {
            return static_cast<Self&&>(*this);
        }

    public:
        struct SelectColumnEntry
        {
            StringView table{};
            StringView col{};
            String customSql{};

            SelectColumnEntry() noexcept = default;
            SelectColumnEntry(String sql) : customSql(std::move(sql)) {}
            SelectColumnEntry(const SqlColumnRef& ref)
            {
                if (!ref.customSql.isEmpty())
                    customSql = ref.customSql;
                else
                {
                    if (!ref.table.isEmpty())
                        table = ref.validatedTable.view();
                    col = ref.validatedName.view();
                }
            }

            sizetype estimatedSqlSize() const noexcept
            {
                if (!customSql.isEmpty())
                    return customSql.size();
                return table.isEmpty() ? col.size() : (table.size() + 1 + col.size());
            }

            void appendTo(String& out) const
            {
                if (!customSql.isEmpty())
                    out.append(customSql);
                else if (!table.isEmpty())
                {
                    out.append(table);
                    out.append('.');
                    out.append(col);
                }
                else
                    out.append(col);
            }

            String toQualifiedString() const
            {
                if (!customSql.isEmpty())
                    return customSql;
                if (table.isEmpty())
                    return col.toString();
                String out;
                out.reserve(table.size() + 1 + col.size());
                out.append(table);
                out.append('.');
                out.append(col);
                return out;
            }
        };

        struct SimpleJoinEntry
        {
            bool isLeft = false;
            StringView table{};
            StringView alias{};
            SqlColumnPairExpr onCols{};

            constexpr sizetype estimatedSqlSize() const noexcept
            {
                const sizetype kwLen = isLeft ? 15 : 10;
                const sizetype targetLen = (!table.isEmpty() && !alias.isEmpty()) ? (table.size() + 1 + alias.size()) : table.size();
                return kwLen + targetLen + onCols.estimatedSqlSize();
            }

            void appendTo(String& out) const
            {
                out.append(isLeft ? StringView(" LEFT JOIN ") : StringView(" JOIN "));
                out.append(table);
                if (!alias.isEmpty())
                {
                    out.append(' ');
                    out.append(alias);
                }
                out.append(" ON ");
                onCols.appendTo(out);
            }
        };

        using ColumnStorage = SqlDetail::InlineSmallList<SelectColumnEntry, 8>;

        SqlSelectBuilder(
            String connectionName,
            String tableName,
            ColumnStorage columns = {},
            std::shared_ptr<SqlDetail::ActiveTxSlot> txSlot = nullptr,
            bool tableValidated = false
        )
            : m_connectionName(std::move(connectionName)), m_tableName(std::move(tableName)),
              m_columns(std::move(columns)), m_txSlot(std::move(txSlot)), m_tableValidated(tableValidated)
        {
        }

        SqlSelectBuilder(
            String connectionName,
            SqlValidatedTableRef validatedTable,
            ColumnStorage columns = {},
            std::shared_ptr<SqlDetail::ActiveTxSlot> txSlot = nullptr
        )
            : m_connectionName(std::move(connectionName)), m_tableName(validatedTable.view().toString()),
              m_columns(std::move(columns)), m_txSlot(std::move(txSlot)), m_tableValidated(true)
        {
        }

        SqlSelectBuilder(
            String connectionName,
            SqlValidatedTableRef validatedTable,
            SqlValidatedIdent validatedAlias,
            ColumnStorage columns = {},
            std::shared_ptr<SqlDetail::ActiveTxSlot> txSlot = nullptr
        )
            : m_connectionName(std::move(connectionName)), m_columns(std::move(columns)),
              m_txSlot(std::move(txSlot)), m_tableValidated(true)
        {
            const StringView tbl = validatedTable.view();
            const StringView al = validatedAlias.view();
            if (!tbl.isEmpty() && !al.isEmpty())
            {
                m_tableName.reserve(tbl.size() + 1 + al.size());
                m_tableName.append(tbl);
                m_tableName.append(' ');
                m_tableName.append(al);
            }
        }

        Self& distinct(bool enabled = true) & noexcept
        {
            m_distinct = enabled;
            return self();
        }

        Self distinct(bool enabled = true) && noexcept
        {
            m_distinct = enabled;
            return std::move(self());
        }

        void appendUniqueCte(const SqlCteDefinition& def)
        {
            const StringView target = StringView(def.name).trimmed();
            for (const auto& cur : m_ctes)
            {
                if (StringView(cur.name).trimmed() == target)
                    return;
            }
            m_ctes.append(def);
        }

        void appendUniqueCte(SqlCteDefinition&& def)
        {
            const StringView target = StringView(def.name).trimmed();
            for (const auto& cur : m_ctes)
            {
                if (StringView(cur.name).trimmed() == target)
                    return;
            }
            m_ctes.append(std::move(def));
        }

        void appendUniqueCtes(const List<SqlCteDefinition>& defs)
        {
            for (const auto& def : defs)
                appendUniqueCte(def);
        }

        void appendUniqueCtes(List<SqlCteDefinition>&& defs)
        {
            for (auto& def : defs)
                appendUniqueCte(std::move(def));
        }

        template <typename CteRow>
        Self& with(const SqlWith<CteRow>& cte) &
        {
            appendUniqueCtes(cte.prerequisites());
            appendUniqueCte(cte.definition());
            return self();
        }

        template <typename CteRow>
        Self with(const SqlWith<CteRow>& cte) &&
        {
            with(cte);
            return std::move(self());
        }

        template <typename Subquery>
        requires requires(const Subquery& sq)
        {
            sq.toSubquery();
        }
        Self& with(StringView cteName, const Subquery& subquery) &
        {
            SqlSubqueryData sub = subquery.toSubquery();
            appendUniqueCtes(std::move(sub.ctes));
            appendUniqueCte(SqlCteDefinition{cteName.toString(), std::move(sub.sql), std::move(sub.params)});
            return self();
        }

        template <typename Subquery>
        requires requires(const Subquery& sq)
        {
            sq.toSubquery();
        }
        Self with(StringView cteName, const Subquery& subquery) &&
        {
            with(cteName, subquery);
            return std::move(self());
        }

        Self& column(const SqlColumnRef& col) &
        {
            m_columns.append(SelectColumnEntry(col));
            return self();
        }

        Self column(const SqlColumnRef& col) &&
        {
            column(col);
            return std::move(self());
        }

        template <typename OtherTable> static constexpr StringView resolveJoinTableView(const OtherTable& other) noexcept
        {
            if constexpr (requires { other.validatedTableName(); })
                return other.validatedTableName().view();
            else
                return SqlValidatedTableRef(other.tableName()).view();
        }

        template <typename OtherTable>
        static void appendJoinTarget(String& clause, const OtherTable& other)
        {
            if constexpr (requires { other.validatedTableName(); other.validatedAlias(); })
            {
                const StringView tbl = other.validatedTableName().view();
                const StringView al = other.validatedAlias().view();
                if (!tbl.isEmpty() && !al.isEmpty())
                {
                    clause.append(tbl);
                    clause.append(' ');
                    clause.append(al);
                }
            }
            else
            {
                clause.append(resolveJoinTableView(other));
            }
        }

        template <typename OtherTable>
        static constexpr sizetype estimateJoinTargetSize(const OtherTable& other) noexcept
        {
            if constexpr (requires { other.validatedTableName(); other.validatedAlias(); })
            {
                const StringView tbl = other.validatedTableName().view();
                const StringView al = other.validatedAlias().view();
                return (!tbl.isEmpty() && !al.isEmpty()) ? (tbl.size() + 1 + al.size()) : 0;
            }
            else
            {
                return resolveJoinTableView(other).size();
            }
        }

        template <typename OtherTable>
        static SimpleJoinEntry makeSimpleJoin(bool isLeft, const OtherTable& other, const SqlColumnPairExpr& onCols) noexcept
        {
            if constexpr (requires { other.validatedTableName(); other.validatedAlias(); })
                return SimpleJoinEntry{isLeft, other.validatedTableName().view(), other.validatedAlias().view(), onCols};
            else
                return SimpleJoinEntry{isLeft, resolveJoinTableView(other), StringView{}, onCols};
        }

        template <typename OtherTable> Self& join(const OtherTable& other, const SqlColumnPairExpr& onCols) &
        {
            if (m_joinsSql.isEmpty())
                m_simpleJoins.append(makeSimpleJoin(false, other, onCols));
            else
            {
                m_joinsSql.reserve(m_joinsSql.size() + 10 + estimateJoinTargetSize(other) + onCols.estimatedSqlSize());
                m_joinsSql.append(" JOIN ");
                appendJoinTarget(m_joinsSql, other);
                m_joinsSql.append(" ON ");
                onCols.appendTo(m_joinsSql);
            }
            return self();
        }

        template <typename OtherTable> Self join(const OtherTable& other, const SqlColumnPairExpr& onCols) &&
        {
            join(other, onCols);
            return std::move(self());
        }

        template <typename OtherTable> Self& join(const OtherTable& other, const SqlExpr& onExpr) &
        {
            m_joinsSql.reserve(m_joinsSql.size() + 10 + estimateJoinTargetSize(other) + onExpr.sql().size());
            m_joinsSql.append(" JOIN ");
            appendJoinTarget(m_joinsSql, other);
            m_joinsSql.append(" ON ");
            m_joinsSql.append(onExpr.sql());
            for (const auto& p : onExpr.params())
                m_joinParams.append(p);
            return self();
        }

        template <typename OtherTable> Self join(const OtherTable& other, const SqlExpr& onExpr) &&
        {
            join(other, onExpr);
            return std::move(self());
        }

        template <typename OtherTable> Self& leftJoin(const OtherTable& other, const SqlColumnPairExpr& onCols) &
        {
            m_joinsSql.reserve(m_joinsSql.size() + 15 + estimateJoinTargetSize(other) + onCols.estimatedSqlSize());
            m_joinsSql.append(" LEFT JOIN ");
            appendJoinTarget(m_joinsSql, other);
            m_joinsSql.append(" ON ");
            onCols.appendTo(m_joinsSql);
            return self();
        }

        template <typename OtherTable> Self leftJoin(const OtherTable& other, const SqlColumnPairExpr& onCols) &&
        {
            leftJoin(other, onCols);
            return std::move(self());
        }

        template <typename OtherTable> Self& leftJoin(const OtherTable& other, const SqlExpr& onExpr) &
        {
            m_joinsSql.reserve(m_joinsSql.size() + 15 + estimateJoinTargetSize(other) + onExpr.sql().size());
            m_joinsSql.append(" LEFT JOIN ");
            appendJoinTarget(m_joinsSql, other);
            m_joinsSql.append(" ON ");
            m_joinsSql.append(onExpr.sql());
            for (const auto& p : onExpr.params())
                m_joinParams.append(p);
            return self();
        }

        template <typename OtherTable> Self leftJoin(const OtherTable& other, const SqlExpr& onExpr) &&
        {
            leftJoin(other, onExpr);
            return std::move(self());
        }

        Self& where(const SqlExpr& expr) &
        {
            if (!expr.isEmpty())
            {
                SqlExpr resolved = expr;
                resolved.resolveTemporalParams(m_connectionName, m_tableName, m_txSlot);
                appendAndClause(m_whereSql, resolved.sqlView());
                for (const auto& p : resolved.params())
                    m_whereParams.append(p);
                if (!resolved.ctes().isEmpty())
                    appendUniqueCtes(resolved.ctes());
            }
            return self();
        }

        Self& where(SqlExpr&& expr) &
        {
            if (!expr.isEmpty())
            {
                expr.resolveTemporalParams(m_connectionName, m_tableName, m_txSlot);
                appendAndClause(m_whereSql, expr.sqlView());
                for (auto& p : expr.mutableParams())
                    m_whereParams.append(std::move(p));
                if (!expr.ctes().isEmpty())
                    appendUniqueCtes(std::move(expr.mutableCtes()));
            }
            return self();
        }

        Self where(const SqlExpr& expr) &&
        {
            where(expr);
            return std::move(self());
        }

        Self where(SqlExpr&& expr) &&
        {
            where(std::move(expr));
            return std::move(self());
        }

        template <typename... Orders> Self& orderBy(Orders&&... orders) &
        {
            (appendOrder(SqlOrder(std::forward<Orders>(orders))), ...);
            return self();
        }

        template <typename... Orders> Self orderBy(Orders&&... orders) &&
        {
            (appendOrder(SqlOrder(std::forward<Orders>(orders))), ...);
            return std::move(self());
        }

        Self& limit(int64 count, int64 offset = -1) &
        {
            m_limit = count;
            m_offset = offset;
            return self();
        }

        Self limit(int64 count, int64 offset = -1) &&
        {
            limit(count, offset);
            return std::move(self());
        }

        Self& lock(SqlLockMode mode) & noexcept
        {
            m_lockMode = mode;
            return self();
        }

        Self lock(SqlLockMode mode) && noexcept
        {
            m_lockMode = mode;
            return std::move(self());
        }

        Self& forUpdate() & noexcept { return lock(SqlLockMode::ForUpdate); }
        Self forUpdate() && noexcept { return std::move(*this).lock(SqlLockMode::ForUpdate); }

        Self& forUpdateNoWait() & noexcept { return lock(SqlLockMode::ForUpdateNoWait); }
        Self forUpdateNoWait() && noexcept { return std::move(*this).lock(SqlLockMode::ForUpdateNoWait); }

        Self& forUpdateSkipLocked() & noexcept { return lock(SqlLockMode::ForUpdateSkipLocked); }
        Self forUpdateSkipLocked() && noexcept { return std::move(*this).lock(SqlLockMode::ForUpdateSkipLocked); }

        Self& forShare() & noexcept { return lock(SqlLockMode::ForShare); }
        Self forShare() && noexcept { return std::move(*this).lock(SqlLockMode::ForShare); }

        Self& forShareNoWait() & noexcept { return lock(SqlLockMode::ForShareNoWait); }
        Self forShareNoWait() && noexcept { return std::move(*this).lock(SqlLockMode::ForShareNoWait); }

        Self& forShareSkipLocked() & noexcept { return lock(SqlLockMode::ForShareSkipLocked); }
        Self forShareSkipLocked() && noexcept { return std::move(*this).lock(SqlLockMode::ForShareSkipLocked); }

        template <typename Subquery>
        requires requires(const Subquery& sq)
        {
            sq.toSubquery();
        }
        Self& unionWith(const Subquery& subquery) &
        {
            SqlSubqueryData sub = subquery.toSubquery();
            if (!sub.ctes.isEmpty())
                appendUniqueCtes(std::move(sub.ctes));
            SqlUnionBranch branch;
            branch.sql = std::move(sub.sql);
            branch.all = false;
            for (auto& p : sub.params)
                branch.params.append(std::move(p));
            m_unions.append(std::move(branch));
            return self();
        }

        template <typename Subquery>
        requires requires(const Subquery& sq)
        {
            sq.toSubquery();
        }
        Self unionWith(const Subquery& subquery) &&
        {
            unionWith(subquery);
            return std::move(self());
        }

        template <typename Subquery>
        requires requires(const Subquery& sq)
        {
            sq.toSubquery();
        }
        Self& unionAll(const Subquery& subquery) &
        {
            SqlSubqueryData sub = subquery.toSubquery();
            if (!sub.ctes.isEmpty())
                appendUniqueCtes(std::move(sub.ctes));
            SqlUnionBranch branch;
            branch.sql = std::move(sub.sql);
            branch.all = true;
            for (auto& p : sub.params)
                branch.params.append(std::move(p));
            m_unions.append(std::move(branch));
            return self();
        }

        template <typename Subquery>
        requires requires(const Subquery& sq)
        {
            sq.toSubquery();
        }
        Self unionAll(const Subquery& subquery) &&
        {
            unionAll(subquery);
            return std::move(self());
        }

        Self& where(StringView sql, Variant singleParam) &
        {
            if (!sql.isEmpty())
            {
                appendAndClause(m_whereSql, sql);
                m_whereParams.append(std::move(singleParam));
            }
            return self();
        }

        Self where(StringView sql, Variant singleParam) &&
        {
            where(sql, std::move(singleParam));
            return std::move(self());
        }

        Self& paginate(int64 page, int64 pageSize) &
        {
            const int64 safePage = page > 1 ? page : 1;
            const int64 safeSize = pageSize > 0 ? pageSize : 1;
            m_limit = safeSize;
            m_offset = (safePage - 1) * safeSize;
            return self();
        }

        Self paginate(int64 page, int64 pageSize) &&
        {
            paginate(page, pageSize);
            return std::move(self());
        }

        template <typename ColType, typename ValType>
        Self& after(const ColType& col, const ValType& cursorVal) &
        {
            const SqlColumnRef ref(col);
            where(SqlExpr(ref.qualifiedName() + " > ?", {Variant(cursorVal)}));
            if (m_orders.isEmpty())
                m_orders.append(SqlOrder{ref.qualifiedName(), true});
            m_reverseFetchedRows = false;
            return self();
        }

        template <typename ColType, typename ValType>
        Self after(const ColType& col, const ValType& cursorVal) &&
        {
            after(col, cursorVal);
            return std::move(self());
        }

        template <typename ColType, typename ValType>
        Self& before(const ColType& col, const ValType& cursorVal) &
        {
            const SqlColumnRef ref(col);
            where(SqlExpr(ref.qualifiedName() + " < ?", {Variant(cursorVal)}));
            if (m_orders.isEmpty())
                m_orders.append(SqlOrder{ref.qualifiedName(), false});
            m_reverseFetchedRows = true;
            return self();
        }

        template <typename ColType, typename ValType>
        Self before(const ColType& col, const ValType& cursorVal) &&
        {
            before(col, cursorVal);
            return std::move(self());
        }

        template <typename... Cols> Self& groupBy(Cols&&... cols) &
        {
            (appendGroupByCol(SqlColumnRef(std::forward<Cols>(cols)).qualifiedName()), ...);
            return self();
        }

        template <typename... Cols> Self groupBy(Cols&&... cols) &&
        {
            groupBy(std::forward<Cols>(cols)...);
            return std::move(self());
        }

        Self& having(const SqlExpr& expr) &
        {
            if (!expr.isEmpty())
            {
                SqlExpr resolved = expr;
                resolved.resolveTemporalParams(m_connectionName, m_tableName, m_txSlot);
                appendAndClause(m_havingSql, resolved.sql());
                for (const auto& p : resolved.params())
                    m_havingParams.append(p);
                if (!resolved.ctes().isEmpty())
                    appendUniqueCtes(resolved.ctes());
            }
            return self();
        }

        Self& having(SqlExpr&& expr) &
        {
            if (!expr.isEmpty())
            {
                expr.resolveTemporalParams(m_connectionName, m_tableName, m_txSlot);
                if (m_havingSql.isEmpty())
                    m_havingSql = std::move(expr.mutableSql());
                else
                    appendAndClause(m_havingSql, expr.sql());
                for (auto& p : expr.mutableParams())
                    m_havingParams.append(std::move(p));
                if (!expr.ctes().isEmpty())
                    appendUniqueCtes(std::move(expr.mutableCtes()));
            }
            return self();
        }

        Self having(const SqlExpr& expr) &&
        {
            having(expr);
            return std::move(self());
        }

        Self having(SqlExpr&& expr) &&
        {
            having(std::move(expr));
            return std::move(self());
        }

        const String& connectionName() const noexcept
        {
            return m_connectionName;
        }

        SqlSubqueryData toSubquery() const
        {
            SqlSubqueryData out;
            out.sql = buildSql(out.params, false);
            out.ctes = m_ctes;
            return out;
        }

        SqlQuery exec() const
        {
            SqlDetail::InlineSmallList<Variant, 8> params;
            const String sql = buildSql(params);
            SqlQuery q(m_connectionName);
            if (m_txSlot)
                q.setTransactionSlot(m_txSlot);
            q.prepare(sql);
            for (const auto& p : params)
                q.bindValue(p);
            q.exec();
            if (!m_columns.isEmpty())
            {
                auto qNames = std::make_shared<StringList>();
                qNames->reserve(m_columns.size());
                for (const auto& c : m_columns)
                    qNames->append(c.toQualifiedString());
                q.applyQualifiedColumnNames(std::move(qNames));
            }
            return q;
        }

        List<RowType> as() const
        {
            List<RowType> list = exec().template as<RowType>();
            if (m_reverseFetchedRows && list.size() > 1)
                std::reverse(list.begin(), list.end());
            return list;
        }

        std::vector<RowType> toStdVector() const
        {
            return as().takeStdVector();
        }

        template <typename CustomRow> List<CustomRow> as() const
        {
            List<CustomRow> list = exec().template as<CustomRow>();
            if (m_reverseFetchedRows && list.size() > 1)
                std::reverse(list.begin(), list.end());
            return list;
        }

        List<RowType> toList() const
        {
            return as();
        }

        template <typename CustomRow> List<CustomRow> toList() const
        {
            return as<CustomRow>();
        }

        std::optional<RowType> first() const
        {
            SqlSelectBuilder copy = *this;
            copy.limit(1);
            const auto rows = copy.as();
            if (rows.isEmpty())
                return std::nullopt;
            return rows.first();
        }

        int64 count() const
        {
            List<Variant> params;
            String sql = buildWithPrefix(params);
            if (m_distinct)
            {
                if (m_columns.size() == 1 && m_groupBySql.isEmpty() && m_havingSql.isEmpty())
                {
                    sql.append("SELECT COUNT(DISTINCT ");
                    m_columns[0].appendTo(sql);
                    sql.append(") FROM ");
                    sql.append(Sql::ident(m_tableName).value);
                    for (const auto& j : m_simpleJoins)
                        j.appendTo(sql);
                    sql.append(m_joinsSql);
                    for (const auto& p : m_joinParams)
                        params.append(p);
                    if (!m_whereSql.isEmpty())
                    {
                        sql.append(" WHERE ");
                        sql.append(m_whereSql.view());
                        for (const auto& p : m_whereParams)
                            params.append(p);
                    }
                }
                else
                {
                    SqlSelectBuilder copy = *this;
                    copy.m_ctes.clear();
                    copy.m_orders.clear();
                    copy.m_limit = -1;
                    copy.m_offset = -1;
                    const String subSql = copy.buildSql(params);
                    sql.append("SELECT COUNT(*) FROM (" + subSql + ") AS _kite_distinct_cnt");
                }
            }
            else
            {
                sql.append("SELECT COUNT(*) FROM " + Sql::ident(m_tableName).value);
                for (const auto& j : m_simpleJoins)
                    j.appendTo(sql);
                sql.append(m_joinsSql);
                for (const auto& p : m_joinParams)
                    params.append(p);
                if (!m_whereSql.isEmpty())
                {
                    sql.append(" WHERE ");
                    sql.append(m_whereSql.view());
                    for (const auto& p : m_whereParams)
                        params.append(p);
                }
            }
            SqlQuery q(m_connectionName);
            if (m_txSlot)
                q.setTransactionSlot(m_txSlot);
            q.prepare(sql);
            for (const auto& p : params)
                q.bindValue(p);
            if (!q.exec() || q.rowCount() == 0)
                return 0;
            return q.rows().first().value(0).toLongLong();
        }

        bool exists() const
        {
            List<Variant> params;
            String sql = buildWithPrefix(params);
            sql.append("SELECT 1 FROM " + Sql::ident(m_tableName).value);
            for (const auto& j : m_simpleJoins)
                j.appendTo(sql);
            sql.append(m_joinsSql);
            for (const auto& p : m_joinParams)
                params.append(p);
            if (!m_whereSql.isEmpty())
            {
                sql.append(" WHERE ");
                sql.append(m_whereSql.view());
                for (const auto& p : m_whereParams)
                    params.append(p);
            }
            sql.append(" LIMIT 1");
            SqlQuery q(m_connectionName);
            if (m_txSlot)
                q.setTransactionSlot(m_txSlot);
            q.prepare(sql);
            for (const auto& p : params)
                q.bindValue(p);
            return q.exec() && q.rowCount() > 0;
        }

        JsonArray toJson() const
        {
            JsonArray arr;
            List<SqlRecord> fetched = exec().rows();
            if (m_reverseFetchedRows && fetched.size() > 1)
                std::reverse(fetched.begin(), fetched.end());
            for (const auto& row : fetched)
                arr.append(row.toJson());
            return arr;
        }

        String toJson(JsonFormat format) const
        {
            return toJson().toString(format);
        }

        class Iterator
        {
        public:
            using iterator_category = std::input_iterator_tag;
            using iterator_concept = std::input_iterator_tag;
            using difference_type = std::ptrdiff_t;
            using value_type = SqlRecord;
            using pointer = const SqlRecord*;
            using reference = const SqlRecord&;

            Iterator() noexcept = default;

            Iterator(std::shared_ptr<const List<SqlRecord>> rows, int index) noexcept
                : m_rows(std::move(rows)), m_index(index)
            {
            }

            const SqlRecord& operator*() const
            {
                return (*m_rows)[m_index];
            }

            const SqlRecord* operator->() const
            {
                return &(*m_rows)[m_index];
            }

            Iterator& operator++() noexcept
            {
                ++m_index;
                return *this;
            }

            void operator++(int) noexcept
            {
                ++(*this);
            }

            bool operator==(const Iterator& other) const noexcept
            {
                const bool thisAtEnd = (m_rows == nullptr || m_index < 0 || m_index >= m_rows->count());
                const bool otherAtEnd = (other.m_rows == nullptr || other.m_index < 0 || other.m_index >= other.m_rows->count());
                if (thisAtEnd && otherAtEnd)
                    return true;
                if (thisAtEnd != otherAtEnd)
                    return false;
                return m_rows == other.m_rows && m_index == other.m_index;
            }

            bool operator!=(const Iterator& other) const noexcept
            {
                return !(*this == other);
            }

        private:
            std::shared_ptr<const List<SqlRecord>> m_rows;
            int m_index = -1;
        };

        Iterator begin() const
        {
            List<SqlRecord> fetched = exec().rows();
            if (m_reverseFetchedRows && fetched.size() > 1)
                std::reverse(fetched.begin(), fetched.end());
            auto rowsPtr = std::make_shared<List<SqlRecord>>(std::move(fetched));
            return Iterator(std::move(rowsPtr), 0);
        }

        static Iterator end() noexcept
        {
            return Iterator(nullptr, -1);
        }

    private:
        static void appendAndClause(String& targetSql, StringView clauseSql)
        {
            if (targetSql.isEmpty())
            {
                targetSql.assign(clauseSql);
                return;
            }
            String combined;
            combined.reserve(targetSql.size() + clauseSql.size() + 7);
            combined.append('(');
            combined.append(targetSql);
            combined.append(" AND ");
            combined.append(clauseSql);
            combined.append(')');
            targetSql = std::move(combined);
        }

        template <sizetype BufCap>
        static void appendAndClause(SqlDetail::InlineSqlBuffer<BufCap>& targetSql, StringView clauseSql)
        {
            if (targetSql.isEmpty())
            {
                targetSql.append(clauseSql);
                return;
            }
            targetSql.appendBinaryWrapped(" AND ", clauseSql);
        }

        void appendGroupByCol(const String& qName)
        {
            if (!m_groupBySql.isEmpty())
                m_groupBySql.append(", ");
            m_groupBySql.append(qName);
        }

        void appendOrder(SqlOrder ord)
        {
            m_orders.append(std::move(ord));
        }

        template <typename ParamList>
        void appendWithPrefix(String& outSql, ParamList& outParams) const
        {
            if (m_ctes.isEmpty())
                return;
            outSql.append("WITH ");
            for (sizetype i = 0; i < m_ctes.size(); ++i)
            {
                if (i > 0)
                    outSql.append(", ");
                outSql.append(m_ctes[i].name.trimmed());
                outSql.append(" AS (");
                outSql.append(m_ctes[i].sql);
                outSql.append(')');
                for (const auto& p : m_ctes[i].params)
                    outParams.append(p);
            }
            outSql.append(' ');
        }

        template <typename ParamList>
        String buildWithPrefix(ParamList& outParams) const
        {
            if (m_ctes.isEmpty())
                return {};
            String prefix;
            appendWithPrefix(prefix, outParams);
            return prefix;
        }

        template <typename ParamList>
        String buildSql(ParamList& outParams, bool includeCtes = true) const
        {
            const StringView cleanTable = m_tableValidated ? StringView(m_tableName) : SqlValidatedTableRef(m_tableName).view();
            sizetype joinsLen = m_joinsSql.size();
            for (const auto& j : m_simpleJoins)
                joinsLen += j.estimatedSqlSize();
            sizetype ordersLen = 0;
            if (!m_orders.isEmpty())
            {
                ordersLen = 10;
                for (sizetype i = 0; i < m_orders.size(); ++i)
                    ordersLen += m_orders[i].estimatedLength() + (m_orders[i].ascending ? 4 : 5) + (i > 0 ? 2 : 0);
            }
            sizetype estSqlLen = 32 + cleanTable.size() + joinsLen + m_whereSql.size() +
                                 (m_groupBySql.isEmpty() ? 0 : (10 + m_groupBySql.size())) +
                                 (m_havingSql.isEmpty() ? 0 : (8 + m_havingSql.size())) +
                                 ordersLen;
            for (const auto& c : m_columns)
                estSqlLen += c.estimatedSqlSize() + 2;

            sizetype estParams = m_joinParams.size() + m_whereParams.size() + m_havingParams.size() +
                                 (m_limit >= 0 ? (m_offset >= 0 ? 2 : 1) : 0);
            for (const auto& u : m_unions)
            {
                estSqlLen += (u.all ? 11 : 7) + u.sql.size();
                estParams += u.params.size();
            }
            if (m_lockMode != SqlLockMode::None)
                estSqlLen += 24;
            if (includeCtes)
            {
                for (const auto& cte : m_ctes)
                {
                    estSqlLen += cte.name.size() + cte.sql.size() + 10;
                    estParams += cte.params.size();
                }
            }

            String sql;
            sql.reserve(estSqlLen);
            if (estParams > 0)
                outParams.reserve(outParams.size() + estParams);

            if (includeCtes)
                appendWithPrefix(sql, outParams);
            sql.append(m_distinct ? "SELECT DISTINCT " : "SELECT ");
            if (m_columns.isEmpty())
            {
                sql.append(cleanTable);
                sql.append(".*");
            }
            else
            {
                for (sizetype i = 0; i < m_columns.size(); ++i)
                {
                    if (i > 0)
                        sql.append(", ");
                    m_columns[i].appendTo(sql);
                }
            }
            sql.append(" FROM ");
            sql.append(cleanTable);
            for (const auto& j : m_simpleJoins)
                j.appendTo(sql);
            sql.append(m_joinsSql);
            for (const auto& p : m_joinParams)
                outParams.append(p);

            if (!m_whereSql.isEmpty())
            {
                sql.append(" WHERE ");
                sql.append(m_whereSql.view());
                for (const auto& p : m_whereParams)
                    outParams.append(p);
            }
            if (!m_groupBySql.isEmpty())
            {
                sql.append(" GROUP BY ");
                sql.append(m_groupBySql);
            }
            if (!m_havingSql.isEmpty())
            {
                sql.append(" HAVING ");
                sql.append(m_havingSql);
                for (const auto& p : m_havingParams)
                    outParams.append(p);
            }
            for (const auto& u : m_unions)
            {
                sql.append(u.all ? " UNION ALL " : " UNION ");
                sql.append(u.sql);
                for (const auto& p : u.params)
                    outParams.append(p);
            }
            if (!m_orders.isEmpty())
            {
                sql.append(" ORDER BY ");
                for (sizetype i = 0; i < m_orders.size(); ++i)
                {
                    if (i > 0)
                        sql.append(", ");
                    m_orders[i].appendColumnTo(sql);
                    sql.append(m_orders[i].ascending ? StringView(" ASC") : StringView(" DESC"));
                }
            }
            if (m_limit >= 0)
            {
                sql.append(" LIMIT ?");
                outParams.append(Variant(m_limit));
                if (m_offset >= 0)
                {
                    sql.append(" OFFSET ?");
                    outParams.append(Variant(m_offset));
                }
            }
            switch (m_lockMode)
            {
            case SqlLockMode::None:
                break;
            case SqlLockMode::ForUpdate:
                sql.append(" FOR UPDATE");
                break;
            case SqlLockMode::ForUpdateNoWait:
                sql.append(" FOR UPDATE NOWAIT");
                break;
            case SqlLockMode::ForUpdateSkipLocked:
                sql.append(" FOR UPDATE SKIP LOCKED");
                break;
            case SqlLockMode::ForShare:
                sql.append(" FOR SHARE");
                break;
            case SqlLockMode::ForShareNoWait:
                sql.append(" FOR SHARE NOWAIT");
                break;
            case SqlLockMode::ForShareSkipLocked:
                sql.append(" FOR SHARE SKIP LOCKED");
                break;
            }
            return sql;
        }

        String m_connectionName;
        String m_tableName;
        ColumnStorage m_columns;
        std::shared_ptr<SqlDetail::ActiveTxSlot> m_txSlot;
        SqlDetail::InlineSmallList<SimpleJoinEntry, 4> m_simpleJoins;
        String m_joinsSql;
        SqlDetail::InlineSmallList<Variant, 4> m_joinParams;
        SqlDetail::InlineSqlBuffer<160> m_whereSql;
        SqlDetail::InlineSmallList<Variant, 8> m_whereParams;
        String m_groupBySql;
        String m_havingSql;
        SqlDetail::InlineSmallList<Variant, 4> m_havingParams;
        SqlDetail::InlineSmallList<SqlOrder, 4> m_orders;
        List<SqlCteDefinition> m_ctes;
        List<SqlUnionBranch> m_unions;
        int64 m_limit = -1;
        int64 m_offset = -1;
        SqlLockMode m_lockMode = SqlLockMode::None;
        bool m_distinct = false;
        bool m_reverseFetchedRows = false;
        bool m_tableValidated = false;
    };

    template <typename Subquery>
    requires requires { typename std::remove_cvref_t<Subquery>::row_type; }
    SqlWith(StringView, const Subquery&, StringView = {})
        -> SqlWith<typename std::remove_cvref_t<Subquery>::row_type>;

    template <typename Subquery>
    requires requires { typename std::remove_cvref_t<Subquery>::row_type; }
    SqlWith(const Subquery&, StringView = {})
        -> SqlWith<typename std::remove_cvref_t<Subquery>::row_type>;

    template <typename Subquery>
    requires(!requires { typename std::remove_cvref_t<Subquery>::row_type; })
    SqlWith(StringView, const Subquery&, StringView = {}) -> SqlWith<SqlRecord>;

    template <typename Subquery>
    requires(!requires { typename std::remove_cvref_t<Subquery>::row_type; })
    SqlWith(const Subquery&, StringView = {}) -> SqlWith<SqlRecord>;

    template <typename RowType>
    template <typename T>
    inline SqlColumn<T> SqlWith<RowType>::operator()(const SqlColumn<T>& tableCol) const noexcept
    {
        return SqlColumn<T>{tableCol.name, m_name};
    }

    template <typename RowType>
    inline SqlColumn<Variant> SqlWith<RowType>::operator[](StringView colName) const noexcept
    {
        return SqlColumn<Variant>{colName, m_name};
    }

    template <typename RowType>
    template <typename T>
    inline SqlColumn<T> SqlWith<RowType>::col(StringView colName) const noexcept
    {
        return SqlColumn<T>{colName, m_name};
    }

    template <typename RowType>
    inline SqlSelectBuilder<RowType> SqlWith<RowType>::select() const
    {
        SqlSelectBuilder<RowType> builder(m_connectionName, m_name);
        builder.with(*this);
        return builder;
    }

    template <typename RowType>
    template <typename FirstCol, typename... RestCols>
    inline SqlSelectBuilder<RowType> SqlWith<RowType>::select(FirstCol&& firstCol, RestCols&&... restCols) const
    {
        typename SqlSelectBuilder<RowType>::ColumnStorage colNames;
        colNames.reserve(1 + sizeof...(RestCols));
        colNames.append(typename SqlSelectBuilder<RowType>::SelectColumnEntry(SqlColumnRef(std::forward<FirstCol>(firstCol))));
        (colNames.append(typename SqlSelectBuilder<RowType>::SelectColumnEntry(SqlColumnRef(std::forward<RestCols>(restCols)))), ...);
        SqlSelectBuilder<RowType> builder(m_connectionName, m_name, std::move(colNames));
        builder.with(*this);
        return builder;
    }

    template <typename DerivedBuilder = void> class SqlInsertBuilder
    {
        using Self = std::conditional_t<std::is_void_v<DerivedBuilder>, SqlInsertBuilder, DerivedBuilder>;

        Self& self() & noexcept { return static_cast<Self&>(*this); }
        Self&& self() && noexcept { return static_cast<Self&&>(*this); }

    public:
        SqlInsertBuilder(
            String connectionName,
            String tableName,
            List<Pair<StringView, Variant>> fields = {},
            std::shared_ptr<SqlDetail::ActiveTxSlot> txSlot = nullptr
        )
            : m_connectionName(std::move(connectionName)), m_tableName(std::move(tableName)),
              m_fields(std::move(fields)), m_txSlot(std::move(txSlot))
        {
        }

        SqlInsertBuilder(SqlInsertBuilder&& other) noexcept
            : m_connectionName(std::move(other.m_connectionName)), m_tableName(std::move(other.m_tableName)),
              m_fields(std::move(other.m_fields)), m_completedRows(std::move(other.m_completedRows)),
              m_autoPrecisionCols(std::move(other.m_autoPrecisionCols)),
              m_orIgnore(other.m_orIgnore), m_upsertDoNothing(other.m_upsertDoNothing),
              m_upsertConflictCols(std::move(other.m_upsertConflictCols)),
              m_upsertUpdateCols(std::move(other.m_upsertUpdateCols)),
              m_returningCols(std::move(other.m_returningCols)), m_returnedRows(std::move(other.m_returnedRows)),
              m_txSlot(std::move(other.m_txSlot)), m_executed(other.m_executed), m_ok(other.m_ok),
              m_lastInsertId(std::move(other.m_lastInsertId)), m_lastError(std::move(other.m_lastError))
        {
            other.m_executed = true;
        }

        SqlInsertBuilder(const SqlInsertBuilder&) = delete;
        SqlInsertBuilder& operator=(const SqlInsertBuilder&) = delete;

        ~SqlInsertBuilder()
        {
            if (!m_executed && (!m_fields.isEmpty() || !m_completedRows.isEmpty()) && std::uncaught_exceptions() == 0)
                exec();
        }

        Self& field(StringView colName, Variant val) &
        {
            m_fields.append({colName, std::move(val)});
            return self();
        }

        Self field(StringView colName, Variant val) &&
        {
            field(colName, std::move(val));
            return std::move(self());
        }

        Self& field(StringView colName, const DateTime& dt) &
        {
            recordAutoPrecisionCol(colName, false);
            m_fields.append({colName, SqlDetail::dateTimeToSqlVariant(dt, 6)});
            return self();
        }

        Self field(StringView colName, const DateTime& dt) &&
        {
            field(colName, dt);
            return std::move(self());
        }

        Self& field(StringView colName, const DateTime& dt, int precision) &
        {
            m_fields.append({colName, SqlDetail::dateTimeToSqlVariant(dt, precision)});
            return self();
        }

        Self field(StringView colName, const DateTime& dt, int precision) &&
        {
            field(colName, dt, precision);
            return std::move(self());
        }

        Self& field(StringView colName, const Date& d) &
        {
            m_fields.append({colName, SqlDetail::dateToSqlVariant(d)});
            return self();
        }

        Self field(StringView colName, const Date& d) &&
        {
            field(colName, d);
            return std::move(self());
        }

        Self& field(StringView colName, const Time& t) &
        {
            recordAutoPrecisionCol(colName, true);
            m_fields.append({colName, SqlDetail::timeToSqlVariant(t, 6)});
            return self();
        }

        Self field(StringView colName, const Time& t) &&
        {
            field(colName, t);
            return std::move(self());
        }

        Self& field(StringView colName, const Time& t, int precision) &
        {
            m_fields.append({colName, SqlDetail::timeToSqlVariant(t, precision)});
            return self();
        }

        Self field(StringView colName, const Time& t, int precision) &&
        {
            field(colName, t, precision);
            return std::move(self());
        }

        Self& field(StringView colName, const std::optional<DateTime>& optDt) &
        {
            if (optDt.has_value())
                return field(colName, *optDt);
            m_fields.append({colName, Variant()});
            return self();
        }

        Self field(StringView colName, const std::optional<DateTime>& optDt) &&
        {
            field(colName, optDt);
            return std::move(self());
        }

        Self& field(StringView colName, const std::optional<Date>& optD) &
        {
            m_fields.append({colName, optD.has_value() ? SqlDetail::dateToSqlVariant(*optD) : Variant()});
            return self();
        }

        Self field(StringView colName, const std::optional<Date>& optD) &&
        {
            field(colName, optD);
            return std::move(self());
        }

        Self& field(StringView colName, const std::optional<Time>& optT) &
        {
            if (optT.has_value())
                return field(colName, *optT);
            m_fields.append({colName, Variant()});
            return self();
        }

        Self field(StringView colName, const std::optional<Time>& optT) &&
        {
            field(colName, optT);
            return std::move(self());
        }

        Self& row() &
        {
            if (!m_fields.isEmpty())
            {
                m_completedRows.append(std::move(m_fields));
                m_fields.clear();
            }
            return self();
        }

        Self row() &&
        {
            row();
            return std::move(self());
        }

        Self& newRow() & { return row(); }
        Self newRow() && { return std::move(*this).row(); }

        Self& addRow(List<Pair<StringView, Variant>> rowFields) &
        {
            if (!m_fields.isEmpty())
            {
                m_completedRows.append(std::move(m_fields));
                m_fields.clear();
            }
            if (!rowFields.isEmpty())
                m_completedRows.append(std::move(rowFields));
            return self();
        }

        Self addRow(List<Pair<StringView, Variant>> rowFields) &&
        {
            addRow(std::move(rowFields));
            return std::move(self());
        }

        Self& orIgnore(bool enable = true) & noexcept
        {
            m_orIgnore = enable;
            return self();
        }

        Self orIgnore(bool enable = true) && noexcept
        {
            m_orIgnore = enable;
            return std::move(self());
        }

        Self& onConflictDoNothing(bool enable = true) & noexcept
        {
            return orIgnore(enable);
        }

        Self onConflictDoNothing(bool enable = true) && noexcept
        {
            return std::move(*this).orIgnore(enable);
        }

        class OnConflictClause
        {
        public:
            explicit OnConflictClause(Self& builder) noexcept : m_builder(builder) {}

            template <typename... UpdateCols>
            Self& doUpdate(UpdateCols&&... updateCols)
            {
                m_builder.m_upsertDoNothing = false;
                m_builder.m_upsertUpdateCols.clear();
                (m_builder.m_upsertUpdateCols.append(SqlColumnRef(std::forward<UpdateCols>(updateCols)).columnName()), ...);
                return m_builder;
            }

            Self& doNothing() noexcept
            {
                m_builder.m_upsertDoNothing = true;
                m_builder.m_upsertUpdateCols.clear();
                return m_builder;
            }

        private:
            Self& m_builder;
        };

        class OwningOnConflictClause
        {
        public:
            explicit OwningOnConflictClause(Self&& builder) noexcept : m_builder(std::move(builder)) {}

            template <typename... UpdateCols>
            Self doUpdate(UpdateCols&&... updateCols) &&
            {
                m_builder.m_upsertDoNothing = false;
                m_builder.m_upsertUpdateCols.clear();
                (m_builder.m_upsertUpdateCols.append(SqlColumnRef(std::forward<UpdateCols>(updateCols)).columnName()), ...);
                return std::move(m_builder);
            }

            Self doNothing() && noexcept
            {
                m_builder.m_upsertDoNothing = true;
                m_builder.m_upsertUpdateCols.clear();
                return std::move(m_builder);
            }

        private:
            Self m_builder;
        };

        template <typename... ConflictCols>
        OnConflictClause onConflict(ConflictCols&&... conflictCols) &
        {
            m_upsertDoNothing = false;
            m_upsertConflictCols.clear();
            (m_upsertConflictCols.append(SqlColumnRef(std::forward<ConflictCols>(conflictCols)).columnName()), ...);
            return OnConflictClause(self());
        }

        template <typename... ConflictCols>
        OwningOnConflictClause onConflict(ConflictCols&&... conflictCols) &&
        {
            m_upsertDoNothing = false;
            m_upsertConflictCols.clear();
            (m_upsertConflictCols.append(SqlColumnRef(std::forward<ConflictCols>(conflictCols)).columnName()), ...);
            return OwningOnConflictClause(std::move(self()));
        }

        template <typename... ConflictCols>
        Self& onConflictUpdate(ConflictCols&&... conflictCols) &
        {
            m_upsertDoNothing = false;
            m_upsertConflictCols.clear();
            (m_upsertConflictCols.append(SqlColumnRef(std::forward<ConflictCols>(conflictCols)).columnName()), ...);
            return self();
        }

        template <typename... ConflictCols>
        Self onConflictUpdate(ConflictCols&&... conflictCols) &&
        {
            onConflictUpdate(std::forward<ConflictCols>(conflictCols)...);
            return std::move(self());
        }

        template <typename... RetCols>
        Self& returning(RetCols&&... retCols) &
        {
            m_returningCols.clear();
            if constexpr (sizeof...(RetCols) == 0)
                m_returningCols.append("*");
            else
                (m_returningCols.append(SqlColumnRef(std::forward<RetCols>(retCols)).qualifiedName()), ...);
            return self();
        }

        template <typename... RetCols>
        Self returning(RetCols&&... retCols) &&
        {
            returning(std::forward<RetCols>(retCols)...);
            return std::move(self());
        }

        const List<SqlRecord>& returnedRows()
        {
            if (!m_executed)
                exec();
            return m_returnedRows;
        }

        template <typename RowType>
        List<RowType> returnedAs()
        {
            if (!m_executed)
                exec();
            List<RowType> out;
            for (const auto& r : m_returnedRows)
                out.append(RowType::fromSql(r));
            return out;
        }

        bool exec(const std::shared_ptr<SqlDetail::ActiveTxSlot>& overrideTx = nullptr)
        {
            if (m_executed)
                return m_ok;
            m_executed = true;

            List<List<Pair<StringView, Variant>>> allRows = std::move(m_completedRows);
            if (!m_fields.isEmpty())
            {
                allRows.append(std::move(m_fields));
                m_fields.clear();
            }

            if (allRows.isEmpty())
            {
                m_ok = true;
                return true;
            }

            if (overrideTx && !m_connectionName.isEmpty() && m_connectionName != "default" &&
                m_connectionName != overrideTx->connectionName)
            {
                m_lastError.type = SqlError::TransactionError;
                m_lastError.text = "Command bound to connection '" + m_connectionName +
                                   "' cannot execute inside transaction on '" + overrideTx->connectionName + "'";
                m_ok = false;
                return false;
            }

            const auto& firstRow = allRows.first();
            if (firstRow.isEmpty())
            {
                m_ok = false;
                return false;
            }

            String colNamesSql;
            String singleTupleSql = "(";
            for (sizetype c = 0; c < firstRow.size(); ++c)
            {
                if (c > 0)
                {
                    colNamesSql.append(", ");
                    singleTupleSql.append(", ");
                }
                colNamesSql.append(Sql::ident(firstRow[c].first).value);
                singleTupleSql.append('?');
            }
            singleTupleSql.append(')');

            for (sizetype r = 1; r < allRows.size(); ++r)
            {
                const auto& rowFields = allRows[r];
                if (rowFields.size() != firstRow.size())
                {
                    m_lastError.type = SqlError::StatementError;
                    m_lastError.text = "Batch INSERT row " + String::number(r) + " has " +
                                       String::number(rowFields.size()) + " columns, expected " +
                                       String::number(firstRow.size());
                    m_ok = false;
                    return false;
                }
                for (sizetype c = 0; c < firstRow.size(); ++c)
                {
                    if (rowFields[c].first != firstRow[c].first)
                    {
                        m_lastError.type = SqlError::StatementError;
                        m_lastError.text = "Batch INSERT row " + String::number(r) + " column mismatch ('" +
                                           rowFields[c].first.toString() + "' vs '" + firstRow[c].first.toString() +
                                           "')";
                        m_ok = false;
                        return false;
                    }
                }
            }

            const String effectiveConn = overrideTx ? overrideTx->connectionName : m_connectionName;
            const auto effectiveTx = overrideTx ? overrideTx : m_txSlot;
            if (!m_autoPrecisionCols.isEmpty())
            {
                for (const auto& autoCol : m_autoPrecisionCols)
                {
                    const int prec =
                        SqlDetail::resolveColumnTemporalPrecision(effectiveConn, m_tableName, autoCol.first, effectiveTx);
                    for (auto& rowFields : allRows)
                    {
                        for (auto& kv : rowFields)
                        {
                            if (kv.first.compare(autoCol.first, CaseInsensitive) == 0)
                                kv.second = SqlDetail::reformatTemporalVariant(kv.second, prec, autoCol.second);
                        }
                    }
                }
            }
            auto pool = SqlDetail::SqlRegistry::instance().pool(effectiveConn);
            const String drv = pool ? pool->options().driverName.toUpper() : String("QSQLITE");
            const bool isMysql = drv.contains("MYSQL");
            const bool isPostgres = drv.contains("PSQL") || drv.contains("POSTGRES");

            String insertPrefix = "INSERT INTO ";
            String upsertSuffix;
            if (m_orIgnore && m_upsertConflictCols.isEmpty())
            {
                if (isMysql)
                    insertPrefix = "INSERT IGNORE INTO ";
                else if (isPostgres)
                    upsertSuffix = " ON CONFLICT DO NOTHING";
                else
                    insertPrefix = "INSERT OR IGNORE INTO ";
            }

            if (!m_upsertConflictCols.isEmpty())
            {
                StringList colsToUpdate = m_upsertUpdateCols;
                if (colsToUpdate.isEmpty())
                {
                    for (sizetype c = 0; c < firstRow.size(); ++c)
                    {
                        const String col = firstRow[c].first.toString();
                        if (!m_upsertConflictCols.contains(col))
                            colsToUpdate.append(col);
                    }
                }

                if (isMysql)
                {
                    if (!colsToUpdate.isEmpty())
                    {
                        upsertSuffix = " ON DUPLICATE KEY UPDATE ";
                        for (sizetype c = 0; c < colsToUpdate.size(); ++c)
                        {
                            if (c > 0)
                                upsertSuffix.append(", ");
                            const String qCol = Sql::ident(colsToUpdate[c]).value;
                            upsertSuffix.append(qCol + " = VALUES(" + qCol + ")");
                        }
                    }
                }
                else
                {
                    String conflictList;
                    for (sizetype c = 0; c < m_upsertConflictCols.size(); ++c)
                    {
                        if (c > 0)
                            conflictList.append(", ");
                        conflictList.append(Sql::ident(m_upsertConflictCols[c]).value);
                    }
                    if (m_upsertDoNothing || colsToUpdate.isEmpty())
                    {
                        upsertSuffix = " ON CONFLICT(" + conflictList + ") DO NOTHING";
                    }
                    else
                    {
                        upsertSuffix = " ON CONFLICT(" + conflictList + ") DO UPDATE SET ";
                        for (sizetype c = 0; c < colsToUpdate.size(); ++c)
                        {
                            if (c > 0)
                                upsertSuffix.append(", ");
                            const String qCol = Sql::ident(colsToUpdate[c]).value;
                            upsertSuffix.append(qCol + " = excluded." + qCol);
                        }
                    }
                }
            }

            const sizetype colsPerRow = firstRow.size() > 0 ? firstRow.size() : 1;
            const sizetype maxRowsPerChunk = std::max<sizetype>(1, 900 / colsPerRow);

            for (sizetype start = 0; start < allRows.size(); start += maxRowsPerChunk)
            {
                const sizetype end = std::min(allRows.size(), start + maxRowsPerChunk);
                String sql = insertPrefix + Sql::ident(m_tableName).value + " (" + colNamesSql + ") VALUES ";
                for (sizetype r = start; r < end; ++r)
                {
                    if (r > start)
                        sql.append(", ");
                    sql.append(singleTupleSql);
                }
                if (!upsertSuffix.isEmpty())
                    sql.append(upsertSuffix);
                if (!m_returningCols.isEmpty())
                    sql.append(" RETURNING " + m_returningCols.join(", "));

                SqlQuery q(m_connectionName);
                if (overrideTx)
                    q.setTransactionSlot(overrideTx);
                else if (m_txSlot)
                    q.setTransactionSlot(m_txSlot);
                q.prepare(sql);
                for (sizetype r = start; r < end; ++r)
                {
                    for (sizetype c = 0; c < allRows[r].size(); ++c)
                        q.bindValue(allRows[r][c].second);
                }
                if (!q.exec())
                {
                    m_lastError = q.lastError();
                    m_ok = false;
                    return false;
                }
                m_lastInsertId = q.lastInsertId();
                if (!m_returningCols.isEmpty())
                {
                    for (const auto& retRow : q.rows())
                        m_returnedRows.append(retRow);
                }
            }

            m_ok = true;
            return true;
        }

        operator bool() { return exec(); }

        Variant lastInsertId()
        {
            if (!m_executed)
                exec();
            return m_lastInsertId;
        }

        SqlError lastError() const { return m_lastError; }

        operator SqlCommand() &&
        {
            m_executed = true;
            String conn = std::move(m_connectionName);
            String tbl = std::move(m_tableName);
            auto flds = std::move(m_fields);
            auto rows = std::move(m_completedRows);
            const bool ignoreDup = m_orIgnore;
            const bool doNothingDup = m_upsertDoNothing;
            auto conflictCols = std::move(m_upsertConflictCols);
            auto updateCols = std::move(m_upsertUpdateCols);
            auto slot = std::move(m_txSlot);
            return SqlCommand(
                [conn = std::move(conn), tbl = std::move(tbl), flds = std::move(flds), rows = std::move(rows),
                 ignoreDup, doNothingDup, conflictCols = std::move(conflictCols), updateCols = std::move(updateCols),
                 slot = std::move(slot)](
                    const std::shared_ptr<SqlDetail::ActiveTxSlot>& parentSlot, SqlError& outErr
                ) mutable -> bool
                {
                    SqlInsertBuilder<> runner(std::move(conn), std::move(tbl), std::move(flds), std::move(slot));
                    runner.m_completedRows = std::move(rows);
                    runner.m_orIgnore = ignoreDup;
                    runner.m_upsertDoNothing = doNothingDup;
                    runner.m_upsertConflictCols = std::move(conflictCols);
                    runner.m_upsertUpdateCols = std::move(updateCols);
                    const bool ok = runner.exec(parentSlot);
                    if (!ok)
                        outErr = runner.lastError();
                    return ok;
                },
                false
            );
        }

    private:
        template <typename> friend class SqlInsertBuilder;
        template <typename, typename, typename> friend class SqlTableBase;

        void recordAutoPrecisionCol(StringView colName, bool isTimeOnly)
        {
            for (auto& entry : m_autoPrecisionCols)
            {
                if (entry.first.compare(colName, CaseInsensitive) == 0)
                {
                    entry.second = isTimeOnly;
                    return;
                }
            }
            m_autoPrecisionCols.append({colName, isTimeOnly});
        }

        String m_connectionName;
        String m_tableName;
        List<Pair<StringView, Variant>> m_fields;
        List<List<Pair<StringView, Variant>>> m_completedRows;
        List<Pair<StringView, bool>> m_autoPrecisionCols;
        bool m_orIgnore = false;
        bool m_upsertDoNothing = false;
        StringList m_upsertConflictCols;
        StringList m_upsertUpdateCols;
        StringList m_returningCols;
        List<SqlRecord> m_returnedRows;
        std::shared_ptr<SqlDetail::ActiveTxSlot> m_txSlot;
        bool m_executed = false;
        bool m_ok = false;
        Variant m_lastInsertId;
        SqlError m_lastError;
    };

    template <typename DerivedBatch = void> class SqlInsertBatch
    {
        using Self = std::conditional_t<std::is_void_v<DerivedBatch>, SqlInsertBatch, DerivedBatch>;

        Self& self() & noexcept { return static_cast<Self&>(*this); }
        Self&& self() && noexcept { return static_cast<Self&&>(*this); }

    public:
        SqlInsertBatch() = default;

        Self& field(StringView colName, Variant val) &
        {
            m_fields.append({colName, std::move(val)});
            return self();
        }

        Self field(StringView colName, Variant val) &&
        {
            field(colName, std::move(val));
            return std::move(self());
        }

        Self& field(StringView colName, const DateTime& dt) &
        {
            recordAutoPrecisionCol(colName, false);
            m_fields.append({colName, SqlDetail::dateTimeToSqlVariant(dt, 6)});
            return self();
        }

        Self field(StringView colName, const DateTime& dt) &&
        {
            field(colName, dt);
            return std::move(self());
        }

        Self& field(StringView colName, const DateTime& dt, int precision) &
        {
            m_fields.append({colName, SqlDetail::dateTimeToSqlVariant(dt, precision)});
            return self();
        }

        Self field(StringView colName, const DateTime& dt, int precision) &&
        {
            field(colName, dt, precision);
            return std::move(self());
        }

        Self& field(StringView colName, const Date& d) &
        {
            m_fields.append({colName, SqlDetail::dateToSqlVariant(d)});
            return self();
        }

        Self field(StringView colName, const Date& d) &&
        {
            field(colName, d);
            return std::move(self());
        }

        Self& field(StringView colName, const Time& t) &
        {
            recordAutoPrecisionCol(colName, true);
            m_fields.append({colName, SqlDetail::timeToSqlVariant(t, 6)});
            return self();
        }

        Self field(StringView colName, const Time& t) &&
        {
            field(colName, t);
            return std::move(self());
        }

        Self& field(StringView colName, const Time& t, int precision) &
        {
            m_fields.append({colName, SqlDetail::timeToSqlVariant(t, precision)});
            return self();
        }

        Self field(StringView colName, const Time& t, int precision) &&
        {
            field(colName, t, precision);
            return std::move(self());
        }

        Self& field(StringView colName, const std::optional<DateTime>& optDt) &
        {
            if (optDt.has_value())
                return field(colName, *optDt);
            m_fields.append({colName, Variant()});
            return self();
        }

        Self field(StringView colName, const std::optional<DateTime>& optDt) &&
        {
            field(colName, optDt);
            return std::move(self());
        }

        Self& field(StringView colName, const std::optional<Date>& optD) &
        {
            m_fields.append({colName, optD.has_value() ? SqlDetail::dateToSqlVariant(*optD) : Variant()});
            return self();
        }

        Self field(StringView colName, const std::optional<Date>& optD) &&
        {
            field(colName, optD);
            return std::move(self());
        }

        Self& field(StringView colName, const std::optional<Time>& optT) &
        {
            if (optT.has_value())
                return field(colName, *optT);
            m_fields.append({colName, Variant()});
            return self();
        }

        Self field(StringView colName, const std::optional<Time>& optT) &&
        {
            field(colName, optT);
            return std::move(self());
        }

        Self& row() &
        {
            if (!m_fields.isEmpty())
            {
                m_completedRows.append(std::move(m_fields));
                m_fields.clear();
            }
            return self();
        }

        Self row() &&
        {
            row();
            return std::move(self());
        }

        Self& newRow() & { return row(); }
        Self newRow() && { return std::move(*this).row(); }

        bool isEmpty() const noexcept { return m_fields.isEmpty() && m_completedRows.isEmpty(); }

        sizetype rowCount() const noexcept
        {
            return m_completedRows.size() + (m_fields.isEmpty() ? 0 : 1);
        }

        List<List<Pair<StringView, Variant>>> toRows() const
        {
            List<List<Pair<StringView, Variant>>> out = m_completedRows;
            if (!m_fields.isEmpty())
                out.append(m_fields);
            return out;
        }

        const List<Pair<StringView, bool>>& autoPrecisionColumns() const noexcept
        {
            return m_autoPrecisionCols;
        }

    private:
        void recordAutoPrecisionCol(StringView colName, bool isTimeOnly)
        {
            for (auto& entry : m_autoPrecisionCols)
            {
                if (entry.first.compare(colName, CaseInsensitive) == 0)
                {
                    entry.second = isTimeOnly;
                    return;
                }
            }
            m_autoPrecisionCols.append({colName, isTimeOnly});
        }

        List<Pair<StringView, Variant>> m_fields;
        List<List<Pair<StringView, Variant>>> m_completedRows;
        List<Pair<StringView, bool>> m_autoPrecisionCols;
    };

    template <typename DerivedBuilder = void> class SqlUpdateBuilder
    {
        using Self = std::conditional_t<std::is_void_v<DerivedBuilder>, SqlUpdateBuilder, DerivedBuilder>;

        Self& self() & noexcept { return static_cast<Self&>(*this); }
        Self&& self() && noexcept { return static_cast<Self&&>(*this); }

    public:
        SqlUpdateBuilder(
            String connectionName,
            String tableName,
            List<Pair<StringView, Variant>> fields = {},
            std::shared_ptr<SqlDetail::ActiveTxSlot> txSlot = nullptr
        )
            : m_connectionName(std::move(connectionName)), m_tableName(std::move(tableName)),
              m_fields(std::move(fields)), m_txSlot(std::move(txSlot))
        {
        }

        SqlUpdateBuilder(SqlUpdateBuilder&& other) noexcept
            : m_connectionName(std::move(other.m_connectionName)), m_tableName(std::move(other.m_tableName)),
              m_fields(std::move(other.m_fields)), m_autoPrecisionCols(std::move(other.m_autoPrecisionCols)),
              m_where(std::move(other.m_where)), m_allowAll(other.m_allowAll),
              m_returningCols(std::move(other.m_returningCols)), m_returnedRows(std::move(other.m_returnedRows)),
              m_txSlot(std::move(other.m_txSlot)), m_executed(other.m_executed), m_ok(other.m_ok),
              m_lastError(std::move(other.m_lastError))
        {
            other.m_executed = true;
        }

        SqlUpdateBuilder(const SqlUpdateBuilder&) = delete;
        SqlUpdateBuilder& operator=(const SqlUpdateBuilder&) = delete;

        ~SqlUpdateBuilder()
        {
            if (!m_executed && !m_fields.isEmpty() && (!m_where.isEmpty() || m_allowAll) &&
                std::uncaught_exceptions() == 0)
                exec();
        }

        Self& field(StringView colName, Variant val) &
        {
            m_fields.append({colName, std::move(val)});
            return self();
        }

        Self field(StringView colName, Variant val) &&
        {
            field(colName, std::move(val));
            return std::move(self());
        }

        Self& field(StringView colName, const DateTime& dt) &
        {
            recordAutoPrecisionCol(colName, false);
            m_fields.append({colName, SqlDetail::dateTimeToSqlVariant(dt, 6)});
            return self();
        }

        Self field(StringView colName, const DateTime& dt) &&
        {
            field(colName, dt);
            return std::move(self());
        }

        Self& field(StringView colName, const DateTime& dt, int precision) &
        {
            m_fields.append({colName, SqlDetail::dateTimeToSqlVariant(dt, precision)});
            return self();
        }

        Self field(StringView colName, const DateTime& dt, int precision) &&
        {
            field(colName, dt, precision);
            return std::move(self());
        }

        Self& field(StringView colName, const Date& d) &
        {
            m_fields.append({colName, SqlDetail::dateToSqlVariant(d)});
            return self();
        }

        Self field(StringView colName, const Date& d) &&
        {
            field(colName, d);
            return std::move(self());
        }

        Self& field(StringView colName, const Time& t) &
        {
            recordAutoPrecisionCol(colName, true);
            m_fields.append({colName, SqlDetail::timeToSqlVariant(t, 6)});
            return self();
        }

        Self field(StringView colName, const Time& t) &&
        {
            field(colName, t);
            return std::move(self());
        }

        Self& field(StringView colName, const Time& t, int precision) &
        {
            m_fields.append({colName, SqlDetail::timeToSqlVariant(t, precision)});
            return self();
        }

        Self field(StringView colName, const Time& t, int precision) &&
        {
            field(colName, t, precision);
            return std::move(self());
        }

        Self& field(StringView colName, const std::optional<DateTime>& optDt) &
        {
            if (optDt.has_value())
                return field(colName, *optDt);
            m_fields.append({colName, Variant()});
            return self();
        }

        Self field(StringView colName, const std::optional<DateTime>& optDt) &&
        {
            field(colName, optDt);
            return std::move(self());
        }

        Self& field(StringView colName, const std::optional<Date>& optD) &
        {
            m_fields.append({colName, optD.has_value() ? SqlDetail::dateToSqlVariant(*optD) : Variant()});
            return self();
        }

        Self field(StringView colName, const std::optional<Date>& optD) &&
        {
            field(colName, optD);
            return std::move(self());
        }

        Self& field(StringView colName, const std::optional<Time>& optT) &
        {
            if (optT.has_value())
                return field(colName, *optT);
            m_fields.append({colName, Variant()});
            return self();
        }

        Self field(StringView colName, const std::optional<Time>& optT) &&
        {
            field(colName, optT);
            return std::move(self());
        }

        Self& where(const SqlExpr& expr) &
        {
            if (!expr.isEmpty())
            {
                SqlExpr resolved = expr;
                resolved.resolveTemporalParams(m_connectionName, m_tableName, m_txSlot);
                m_where = m_where.isEmpty() ? std::move(resolved) : (m_where && std::move(resolved));
            }
            return self();
        }

        Self where(const SqlExpr& expr) &&
        {
            where(expr);
            return std::move(self());
        }

        Self& all() & noexcept
        {
            m_allowAll = true;
            return self();
        }

        Self all() && noexcept
        {
            m_allowAll = true;
            return std::move(self());
        }

        template <typename... RetCols>
        Self& returning(RetCols&&... retCols) &
        {
            m_returningCols.clear();
            if constexpr (sizeof...(RetCols) == 0)
                m_returningCols.append("*");
            else
                (m_returningCols.append(SqlColumnRef(std::forward<RetCols>(retCols)).qualifiedName()), ...);
            return self();
        }

        template <typename... RetCols>
        Self returning(RetCols&&... retCols) &&
        {
            returning(std::forward<RetCols>(retCols)...);
            return std::move(self());
        }

        const List<SqlRecord>& returnedRows()
        {
            if (!m_executed)
                exec();
            return m_returnedRows;
        }

        template <typename RowType>
        List<RowType> returnedAs()
        {
            if (!m_executed)
                exec();
            List<RowType> out;
            for (const auto& r : m_returnedRows)
                out.append(RowType::fromSql(r));
            return out;
        }

        bool exec(const std::shared_ptr<SqlDetail::ActiveTxSlot>& overrideTx = nullptr)
        {
            if (m_executed)
                return m_ok;
            m_executed = true;
            if (m_fields.isEmpty() || (m_where.isEmpty() && !m_allowAll))
            {
                m_ok = false;
                return false;
            }
            if (overrideTx && !m_connectionName.isEmpty() && m_connectionName != "default" &&
                m_connectionName != overrideTx->connectionName)
            {
                m_lastError.type = SqlError::TransactionError;
                m_lastError.text = "Command bound to connection '" + m_connectionName +
                                   "' cannot execute inside transaction on '" + overrideTx->connectionName + "'";
                m_ok = false;
                return false;
            }
            const String effectiveConn = overrideTx ? overrideTx->connectionName : m_connectionName;
            const auto effectiveTx = overrideTx ? overrideTx : m_txSlot;
            if (!m_autoPrecisionCols.isEmpty())
            {
                for (const auto& autoCol : m_autoPrecisionCols)
                {
                    const int prec =
                        SqlDetail::resolveColumnTemporalPrecision(effectiveConn, m_tableName, autoCol.first, effectiveTx);
                    for (auto& kv : m_fields)
                    {
                        if (kv.first.compare(autoCol.first, CaseInsensitive) == 0)
                            kv.second = SqlDetail::reformatTemporalVariant(kv.second, prec, autoCol.second);
                    }
                }
            }
            if (!m_where.isEmpty())
                m_where.resolveTemporalParams(effectiveConn, m_tableName, effectiveTx);

            SqlQuery q(m_connectionName);
            if (overrideTx)
                q.setTransactionSlot(overrideTx);
            else if (m_txSlot)
                q.setTransactionSlot(m_txSlot);
            String sql = "UPDATE " + Sql::ident(m_tableName).value + " SET ";
            List<Variant> params;
            for (sizetype i = 0; i < m_fields.size(); ++i)
            {
                if (i > 0)
                    sql.append(", ");
                sql.append(Sql::ident(m_fields[i].first).value + " = ?");
                params.append(m_fields[i].second);
            }
            if (!m_where.isEmpty())
            {
                sql.append(" WHERE " + m_where.sql());
                for (const auto& p : m_where.params())
                    params.append(p);
            }
            if (!m_returningCols.isEmpty())
                sql.append(" RETURNING " + m_returningCols.join(", "));
            q.prepare(sql);
            for (const auto& p : params)
                q.bindValue(p);
            m_ok = q.exec();
            m_lastError = q.lastError();
            if (m_ok && !m_returningCols.isEmpty())
                m_returnedRows = q.rows();
            return m_ok;
        }

        operator bool() { return exec(); }
        SqlError lastError() const { return m_lastError; }

        operator SqlCommand() &&
        {
            m_executed = true;
            String conn = std::move(m_connectionName);
            String tbl = std::move(m_tableName);
            auto flds = std::move(m_fields);
            SqlExpr whr = std::move(m_where);
            const bool allowAll = m_allowAll;
            auto slot = std::move(m_txSlot);
            return SqlCommand(
                [conn = std::move(conn), tbl = std::move(tbl), flds = std::move(flds), whr = std::move(whr), allowAll,
                 slot = std::move(slot)](const std::shared_ptr<SqlDetail::ActiveTxSlot>& parentSlot, SqlError& outErr) mutable -> bool
                {
                    SqlUpdateBuilder<> runner(std::move(conn), std::move(tbl), std::move(flds), std::move(slot));
                    if (!whr.isEmpty())
                        runner.where(whr);
                    if (allowAll)
                        runner.all();
                    const bool ok = runner.exec(parentSlot);
                    if (!ok)
                        outErr = runner.lastError();
                    return ok;
                },
                false
            );
        }

    private:
        void recordAutoPrecisionCol(StringView colName, bool isTimeOnly)
        {
            for (auto& entry : m_autoPrecisionCols)
            {
                if (entry.first.compare(colName, CaseInsensitive) == 0)
                {
                    entry.second = isTimeOnly;
                    return;
                }
            }
            m_autoPrecisionCols.append({colName, isTimeOnly});
        }

        String m_connectionName;
        String m_tableName;
        List<Pair<StringView, Variant>> m_fields;
        List<Pair<StringView, bool>> m_autoPrecisionCols;
        SqlExpr m_where;
        bool m_allowAll = false;
        StringList m_returningCols;
        List<SqlRecord> m_returnedRows;
        std::shared_ptr<SqlDetail::ActiveTxSlot> m_txSlot;
        bool m_executed = false;
        bool m_ok = false;
        SqlError m_lastError;
    };

    class SqlDeleteBuilder
    {
    public:
        SqlDeleteBuilder(
            String connectionName, String tableName, std::shared_ptr<SqlDetail::ActiveTxSlot> txSlot = nullptr
        )
            : m_connectionName(std::move(connectionName)), m_tableName(std::move(tableName)),
              m_txSlot(std::move(txSlot))
        {
        }

        SqlDeleteBuilder(SqlDeleteBuilder&& other) noexcept
            : m_connectionName(std::move(other.m_connectionName)), m_tableName(std::move(other.m_tableName)),
              m_where(std::move(other.m_where)), m_allowAll(other.m_allowAll),
              m_returningCols(std::move(other.m_returningCols)), m_returnedRows(std::move(other.m_returnedRows)),
              m_txSlot(std::move(other.m_txSlot)), m_executed(other.m_executed), m_ok(other.m_ok),
              m_lastError(std::move(other.m_lastError))
        {
            other.m_executed = true;
        }

        SqlDeleteBuilder(const SqlDeleteBuilder&) = delete;
        SqlDeleteBuilder& operator=(const SqlDeleteBuilder&) = delete;

        ~SqlDeleteBuilder()
        {
            if (!m_executed && (!m_where.isEmpty() || m_allowAll) && std::uncaught_exceptions() == 0)
                exec();
        }

        SqlDeleteBuilder& where(const SqlExpr& expr) &
        {
            if (!expr.isEmpty())
            {
                SqlExpr resolved = expr;
                resolved.resolveTemporalParams(m_connectionName, m_tableName, m_txSlot);
                m_where = m_where.isEmpty() ? std::move(resolved) : (m_where && std::move(resolved));
            }
            return *this;
        }

        SqlDeleteBuilder where(const SqlExpr& expr) &&
        {
            where(expr);
            return std::move(*this);
        }

        SqlDeleteBuilder& all() & noexcept
        {
            m_allowAll = true;
            return *this;
        }

        SqlDeleteBuilder all() && noexcept
        {
            m_allowAll = true;
            return std::move(*this);
        }

        template <typename... RetCols>
        SqlDeleteBuilder& returning(RetCols&&... retCols) &
        {
            m_returningCols.clear();
            if constexpr (sizeof...(RetCols) == 0)
                m_returningCols.append("*");
            else
                (m_returningCols.append(SqlColumnRef(std::forward<RetCols>(retCols)).qualifiedName()), ...);
            return *this;
        }

        template <typename... RetCols>
        SqlDeleteBuilder returning(RetCols&&... retCols) &&
        {
            returning(std::forward<RetCols>(retCols)...);
            return std::move(*this);
        }

        const List<SqlRecord>& returnedRows()
        {
            if (!m_executed)
                exec();
            return m_returnedRows;
        }

        template <typename RowType>
        List<RowType> returnedAs()
        {
            if (!m_executed)
                exec();
            List<RowType> out;
            for (const auto& r : m_returnedRows)
                out.append(RowType::fromSql(r));
            return out;
        }

        bool exec(const std::shared_ptr<SqlDetail::ActiveTxSlot>& overrideTx = nullptr)
        {
            if (m_executed)
                return m_ok;
            m_executed = true;
            if (m_where.isEmpty() && !m_allowAll)
            {
                m_ok = false;
                return false;
            }
            if (overrideTx && !m_connectionName.isEmpty() && m_connectionName != "default" &&
                m_connectionName != overrideTx->connectionName)
            {
                m_lastError.type = SqlError::TransactionError;
                m_lastError.text = "Command bound to connection '" + m_connectionName +
                                   "' cannot execute inside transaction on '" + overrideTx->connectionName + "'";
                m_ok = false;
                return false;
            }
            SqlQuery q(m_connectionName);
            if (overrideTx)
                q.setTransactionSlot(overrideTx);
            else if (m_txSlot)
                q.setTransactionSlot(m_txSlot);
            String sql = "DELETE FROM " + Sql::ident(m_tableName).value;
            if (!m_where.isEmpty())
                sql.append(" WHERE " + m_where.sql());
            if (!m_returningCols.isEmpty())
                sql.append(" RETURNING " + m_returningCols.join(", "));
            q.prepare(sql);
            if (!m_where.isEmpty())
            {
                for (const auto& p : m_where.params())
                    q.bindValue(p);
            }
            m_ok = q.exec();
            m_lastError = q.lastError();
            if (m_ok && !m_returningCols.isEmpty())
                m_returnedRows = q.rows();
            return m_ok;
        }

        operator bool() { return exec(); }
        SqlError lastError() const { return m_lastError; }

        operator SqlCommand() &&
        {
            m_executed = true;
            String conn = std::move(m_connectionName);
            String tbl = std::move(m_tableName);
            SqlExpr whr = std::move(m_where);
            const bool allowAll = m_allowAll;
            auto slot = std::move(m_txSlot);
            return SqlCommand(
                [conn = std::move(conn), tbl = std::move(tbl), whr = std::move(whr), allowAll,
                 slot = std::move(slot)](const std::shared_ptr<SqlDetail::ActiveTxSlot>& parentSlot, SqlError& outErr) mutable -> bool
                {
                    SqlDeleteBuilder runner(std::move(conn), std::move(tbl), std::move(slot));
                    if (!whr.isEmpty())
                        runner.where(whr);
                    if (allowAll)
                        runner.all();
                    const bool ok = runner.exec(parentSlot);
                    if (!ok)
                        outErr = runner.lastError();
                    return ok;
                },
                false
            );
        }

    private:
        String m_connectionName;
        String m_tableName;
        SqlExpr m_where;
        bool m_allowAll = false;
        StringList m_returningCols;
        List<SqlRecord> m_returnedRows;
        std::shared_ptr<SqlDetail::ActiveTxSlot> m_txSlot;
        bool m_executed = false;
        bool m_ok = false;
        SqlError m_lastError;
    };

    namespace SqlDetail
    {
        struct ConstexprTxSlotHolder
        {
            std::shared_ptr<ActiveTxSlot>* m_holder = nullptr;

            constexpr ConstexprTxSlotHolder() noexcept = default;

            ConstexprTxSlotHolder(std::shared_ptr<ActiveTxSlot> p)
                : m_holder(p ? new std::shared_ptr<ActiveTxSlot>(std::move(p)) : nullptr)
            {
            }

            constexpr ConstexprTxSlotHolder(const ConstexprTxSlotHolder& other)
                : m_holder(other.m_holder ? new std::shared_ptr<ActiveTxSlot>(*other.m_holder) : nullptr)
            {
            }

            ConstexprTxSlotHolder& operator=(const ConstexprTxSlotHolder& other)
            {
                if (this != &other)
                {
                    reset();
                    if (other.m_holder)
                        m_holder = new std::shared_ptr<ActiveTxSlot>(*other.m_holder);
                }
                return *this;
            }

            constexpr ~ConstexprTxSlotHolder() noexcept
            {
                if (!std::is_constant_evaluated())
                    delete m_holder;
            }

            void reset() noexcept
            {
                delete m_holder;
                m_holder = nullptr;
            }

            std::shared_ptr<ActiveTxSlot> get() const noexcept { return m_holder ? *m_holder : nullptr; }
        };

        inline StringView internConnectionName(StringView connName)
        {
            static Mutex s_mutex;
            static HashMap<String, bool> s_names;
            MutexLocker lock(&s_mutex);
            auto it = s_names.find(connName);
            if (it == s_names.end())
            {
                s_names.insert(connName.toString(), true);
                it = s_names.find(connName);
            }
            return StringView(it->first);
        }
    } // namespace SqlDetail

    template <typename DerivedTable>
    class SqlTableAlias
    {
    public:
        using row_type = typename DerivedTable::row_type;

        constexpr SqlTableAlias(const DerivedTable& table, StringView aliasName) noexcept
            : m_table(&table), m_alias(aliasName)
        {
        }
        template <SqlDetail::RvalueOwningString S>
        SqlTableAlias(const DerivedTable&, S&&) = delete;

        constexpr const DerivedTable& baseTable() const noexcept { return *m_table; }
        constexpr StringView tableName() const noexcept { return m_table->tableName(); }
        constexpr StringView aliasName() const noexcept { return m_alias.view(); }
        constexpr SqlValidatedTableRef validatedTableName() const noexcept { return m_table->validatedTableName(); }
        constexpr SqlValidatedIdent validatedAlias() const noexcept { return m_alias; }
        constexpr StringView connectionName() const noexcept { return m_table->connectionName(); }

        template <typename T>
        constexpr SqlColumn<T> operator()(const SqlColumn<T>& tableCol) const noexcept
        {
            return SqlColumn<T>{tableCol.validatedName, m_alias};
        }

        template <typename T = Variant>
        constexpr SqlColumn<T> col(StringView colName) const noexcept
        {
            return SqlColumn<T>{SqlValidatedIdent(colName), m_alias};
        }

        template <typename FirstCol, typename... RestCols>
        SqlSelectBuilder<row_type> select(FirstCol&& firstCol, RestCols&&... restCols) const
        {
            typename SqlSelectBuilder<row_type>::ColumnStorage colNames;
            colNames.reserve(1 + sizeof...(RestCols));
            colNames.append(SqlColumnRef(std::forward<FirstCol>(firstCol)).qualifiedName());
            (colNames.append(SqlColumnRef(std::forward<RestCols>(restCols)).qualifiedName()), ...);
            return SqlSelectBuilder<row_type>(
                connectionName().toString(), m_table->validatedTableName(), m_alias, std::move(colNames), m_table->txSlot()
            );
        }

        SqlSelectBuilder<row_type> select() const
        {
            return SqlSelectBuilder<row_type>(
                connectionName().toString(), m_table->validatedTableName(), m_alias, {}, m_table->txSlot()
            );
        }

    protected:
        const DerivedTable* m_table = nullptr;
        SqlValidatedIdent m_alias{};
    };

    template <typename DerivedTable, typename RowType, typename PatchType> class SqlTableBase
    {
    public:
        using row_type = RowType;
        using patch_type = PatchType;

        constexpr explicit SqlTableBase(StringView tblName, StringView connName = "default") noexcept
            : m_tableName(tblName), m_validatedTable(tblName), m_connectionName(connName)
        {
        }
        template <SqlDetail::RvalueOwningString S>
        explicit SqlTableBase(S&&, StringView = "default") = delete;

        constexpr StringView tableName() const noexcept { return m_tableName; }
        constexpr SqlValidatedTableRef validatedTableName() const noexcept { return m_validatedTable; }
        constexpr StringView connectionName() const noexcept { return m_connectionName; }
        std::shared_ptr<SqlDetail::ActiveTxSlot> txSlot() const noexcept { return m_txSlot.get(); }

        constexpr auto as(StringView aliasName) const noexcept
        {
            const auto& derived = static_cast<const DerivedTable&>(*this);
            if constexpr (requires { typename DerivedTable::Alias; })
                return typename DerivedTable::Alias(derived, aliasName);
            else
                return SqlTableAlias<DerivedTable>(derived, aliasName);
        }
        template <SqlDetail::RvalueOwningString S>
        auto as(S&&) const = delete;

        DerivedTable on(StringView connName) const
        {
            DerivedTable copy = static_cast<const DerivedTable&>(*this);
            copy.m_connectionName = SqlDetail::internConnectionName(connName);
            copy.m_txSlot.reset();
            return copy;
        }

        DerivedTable on(const SqlDatabase& db) const
        {
            return on(db.connectionName());
        }

        DerivedTable on(const SqlTransaction& tx) const
        {
            DerivedTable copy = static_cast<const DerivedTable&>(*this);
            copy.m_connectionName = SqlDetail::internConnectionName(tx.connectionName());
            copy.m_txSlot = tx.slot();
            return copy;
        }

        template <typename FirstCol, typename... RestCols>
        SqlSelectBuilder<RowType> select(FirstCol&& firstCol, RestCols&&... restCols) const
        {
            typename SqlSelectBuilder<RowType>::ColumnStorage colNames;
            colNames.reserve(1 + sizeof...(RestCols));
            colNames.append(SqlColumnRef(std::forward<FirstCol>(firstCol)).qualifiedName());
            (colNames.append(SqlColumnRef(std::forward<RestCols>(restCols)).qualifiedName()), ...);
            return SqlSelectBuilder<RowType>(
                connectionName().toString(), m_validatedTable, std::move(colNames), m_txSlot.get()
            );
        }

        SqlSelectBuilder<RowType> select() const
        {
            return SqlSelectBuilder<RowType>(connectionName().toString(), m_validatedTable, {}, m_txSlot.get());
        }

        bool insert(const PatchType& patch) const
        {
            SqlInsertBuilder<> builder(
                connectionName().toString(), m_tableName.toString(), patch.toFields(), m_txSlot.get()
            );
            return builder.exec();
        }

        SqlInsertBuilder<> insert() const
        {
            return SqlInsertBuilder<>(connectionName().toString(), m_tableName.toString(), {}, m_txSlot.get());
        }

        SqlInsertBuilder<> insertBatch(const List<PatchType>& patches) const
        {
            SqlInsertBuilder<> builder(connectionName().toString(), m_tableName.toString(), {}, m_txSlot.get());
            for (const auto& p : patches)
                builder.addRow(p.toFields());
            return builder;
        }

        SqlInsertBuilder<> insertBatch(std::initializer_list<PatchType> patches) const
        {
            SqlInsertBuilder<> builder(connectionName().toString(), m_tableName.toString(), {}, m_txSlot.get());
            for (const auto& p : patches)
                builder.addRow(p.toFields());
            return builder;
        }

        SqlInsertBatch<> rows() const noexcept
        {
            return SqlInsertBatch<>{};
        }

        template <typename BatchType>
        requires requires(const BatchType& b) { b.toRows(); }
        SqlInsertBuilder<> insertBatch(const BatchType& batch) const
        {
            SqlInsertBuilder<> builder(connectionName().toString(), m_tableName.toString(), {}, m_txSlot.get());
            builder.m_completedRows = batch.toRows();
            if constexpr (requires { batch.autoPrecisionColumns(); })
                builder.m_autoPrecisionCols = batch.autoPrecisionColumns();
            return builder;
        }

        SqlUpdateBuilder<> update(const PatchType& patch) const
        {
            return SqlUpdateBuilder<>(
                connectionName().toString(), m_tableName.toString(), patch.toFields(), m_txSlot.get()
            );
        }

        SqlUpdateBuilder<> update() const
        {
            return SqlUpdateBuilder<>(connectionName().toString(), m_tableName.toString(), {}, m_txSlot.get());
        }

        SqlDeleteBuilder remove() const
        {
            return SqlDeleteBuilder(connectionName().toString(), m_tableName.toString(), m_txSlot.get());
        }

        bool verifySchema() const
        {
            return SqlDatabase(connectionName()).verifyTables(static_cast<const DerivedTable&>(*this));
        }

        bool createTable() const
        {
            if constexpr (requires { DerivedTable::createTableSql; })
            {
                if (!DerivedTable::createTableSql.isEmpty())
                {
                    SqlQuery q(connectionName());
                    if (auto slot = m_txSlot.get())
                        q.setTransactionSlot(std::move(slot));
                    return q.exec(DerivedTable::createTableSql);
                }
            }
            return false;
        }

    protected:
        StringView m_tableName;
        SqlValidatedTableRef m_validatedTable;
        StringView m_connectionName;
        SqlDetail::ConstexprTxSlotHolder m_txSlot;
    };
} // namespace Kite
