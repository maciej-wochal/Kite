// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Locale.h"
#include "String.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

namespace Kite
{
    class Date;
    class Time;
    class DateTime;
    class Url;
    class Uuid;

    class Variant
    {
    public:
        using Storage = std::variant<std::monostate, bool, int64, uint64, double, String, ByteArray>;

        Variant() = default;

        Variant(std::nullptr_t) noexcept {}

        Variant(std::nullopt_t) noexcept {}

        template <typename T> Variant(const std::optional<T>& opt)
        {
            if (opt.has_value())
                *this = Variant(*opt);
        }

        Variant(bool value) : data(value) {}

        template <
            typename T,
            typename = std::enable_if_t<std::is_integral_v<T> && !std::is_same_v<std::remove_cv_t<T>, bool>>>
        Variant(T value)
        {
            if constexpr (std::is_signed_v<T>)
                data = static_cast<int64>(value);
            else
                data = static_cast<uint64>(value);
        }

        template <typename T, typename = std::enable_if_t<std::is_floating_point_v<T>>, typename = void>
        Variant(T value) : data(static_cast<double>(value))
        {
        }

        Variant(const String& value) : data(value) {}

        Variant(String&& value) : data(std::move(value)) {}

        Variant(const std::string& value) : data(String(value)) {}

        Variant(std::string&& value) : data(String(std::move(value))) {}

        Variant(std::string_view value) : data(String(value)) {}

        Variant(const char* value) : data(String(value)) {}

        Variant(StringView value) : data(String(value)) {}

        Variant(const ByteArray& value) : data(value) {}

        Variant(ByteArray&& value) : data(std::move(value)) {}

        Variant(ByteArrayView value) : data(ByteArray(value)) {}

        Variant(const Locale& value) : data(value.toString()) {}
        Variant(const Date& value);
        Variant(const Time& value);
        Variant(const DateTime& value);
        Variant(const Url& value);
        Variant(const Uuid& value);

        template <typename T>
        static Variant fromValue(T&& value)
        {
            using Value = std::remove_cv_t<std::remove_reference_t<T>>;
            if constexpr (std::is_same_v<Value, Variant>)
                return std::forward<T>(value);
            else
                return Variant(std::forward<T>(value));
        }

        const char* typeName() const noexcept
        {
            if (std::holds_alternative<std::monostate>(data))
                return "null";
            if (std::holds_alternative<bool>(data))
                return "bool";
            if (std::holds_alternative<int64>(data))
                return "qlonglong";
            if (std::holds_alternative<uint64>(data))
                return "qulonglong";
            if (std::holds_alternative<double>(data))
                return "double";
            if (std::holds_alternative<String>(data))
                return "String";
            if (std::holds_alternative<ByteArray>(data))
                return "ByteArray";
            return "unknown";
        }

        bool isEmpty() const noexcept
        {
            return std::holds_alternative<std::monostate>(data);
        }

        bool isNull() const noexcept
        {
            return isEmpty();
        }

        bool isValid() const noexcept
        {
            return !isEmpty();
        }

        bool isBool() const noexcept
        {
            return std::holds_alternative<bool>(data);
        }

        bool isInt() const noexcept
        {
            return std::holds_alternative<int64>(data);
        }

        bool isUInt() const noexcept
        {
            return std::holds_alternative<uint64>(data);
        }

        bool isDouble() const noexcept
        {
            return std::holds_alternative<double>(data);
        }

        bool isString() const noexcept
        {
            return std::holds_alternative<String>(data);
        }

        bool isByteArray() const noexcept
        {
            return std::holds_alternative<ByteArray>(data);
        }

        void clear() noexcept
        {
            data.emplace<std::monostate>();
        }

        std::size_t typeIndex() const noexcept
        {
            return data.index();
        }

        template <typename T> bool is() const noexcept
        {
            using Value = std::remove_cv_t<std::remove_reference_t<T>>;

            if constexpr (std::is_same_v<Value, bool>)
                return std::holds_alternative<bool>(data);
            else if constexpr (std::is_integral_v<Value> && std::is_signed_v<Value>)
                return std::holds_alternative<int64>(data);
            else if constexpr (std::is_integral_v<Value> && std::is_unsigned_v<Value>)
                return std::holds_alternative<uint64>(data);
            else if constexpr (std::is_floating_point_v<Value>)
                return std::holds_alternative<double>(data);
            else if constexpr (std::is_same_v<Value, String>)
                return std::holds_alternative<String>(data);
            else if constexpr (std::is_same_v<Value, ByteArray>)
                return std::holds_alternative<ByteArray>(data);
            else
                return false;
        }

        template <typename T> T get() const
        {
            using Value = std::remove_cv_t<std::remove_reference_t<T>>;

            static_assert(
                std::is_same_v<Value, bool> || (std::is_integral_v<Value> && !std::is_same_v<Value, bool>) ||
                    std::is_floating_point_v<Value> || std::is_same_v<Value, String> ||
                    std::is_same_v<Value, ByteArray>,
                "Unsupported Variant type"
            );

            if constexpr (std::is_same_v<Value, bool>)
                return std::get<bool>(data);
            else if constexpr (std::is_integral_v<Value> && std::is_signed_v<Value>)
            {
                const auto value = std::get<int64>(data);

                if (value < static_cast<int64>(std::numeric_limits<Value>::lowest()) ||
                    value > static_cast<int64>(std::numeric_limits<Value>::max()))
                    throw std::out_of_range("Variant value is outside the target type range");

                return static_cast<Value>(value);
            }
            else if constexpr (std::is_integral_v<Value> && std::is_unsigned_v<Value>)
            {
                const auto value = std::get<uint64>(data);

                if (value > static_cast<uint64>(std::numeric_limits<Value>::max()))
                    throw std::out_of_range("Variant value is outside the target type range");

                return static_cast<Value>(value);
            }
            else if constexpr (std::is_floating_point_v<Value>)
            {
                const double value = std::get<double>(data);
                if constexpr (std::is_same_v<Value, double>)
                    return value;

                if (value < static_cast<double>(std::numeric_limits<Value>::lowest()) ||
                    value > static_cast<double>(std::numeric_limits<Value>::max()))
                    throw std::out_of_range("Variant value is outside the target type range");

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4756)
#endif
                return static_cast<Value>(value);
#ifdef _MSC_VER
#pragma warning(pop)
#endif
            }
            else if constexpr (std::is_same_v<Value, String>)
                return std::get<String>(data);
            else
                return std::get<ByteArray>(data);
        }

        template <typename T> bool canConvert() const noexcept;

        template <typename T> T value() const;

        bool toBool() const noexcept
        {
            if (const auto* b = std::get_if<bool>(&data))
                return *b;
            if (const auto* i = std::get_if<int64>(&data))
                return *i != 0;
            if (const auto* u = std::get_if<uint64>(&data))
                return *u != 0;
            if (const auto* d = std::get_if<double>(&data))
                return *d != 0.0 && !std::isnan(*d);
            if (const auto* s = std::get_if<String>(&data))
            {
                const String lower = s->trimmed().toLower();
                return !lower.isEmpty() && lower != "0" && lower != "false";
            }
            if (const auto* ba = std::get_if<ByteArray>(&data))
            {
                const String lower = ba->toString().trimmed().toLower();
                return !lower.isEmpty() && lower != "0" && lower != "false";
            }
            return false;
        }

        int64 toLongLong(bool* ok = nullptr) const
        {
            auto setOk = [ok](bool success)
            {
                if (ok)
                    *ok = success;
            };

            if (const auto* b = std::get_if<bool>(&data))
            {
                setOk(true);
                return *b ? 1 : 0;
            }
            if (const auto* i = std::get_if<int64>(&data))
            {
                setOk(true);
                return *i;
            }
            if (const auto* u = std::get_if<uint64>(&data))
            {
                if (*u > static_cast<uint64>(std::numeric_limits<int64>::max()))
                {
                    setOk(false);
                    return 0;
                }
                setOk(true);
                return static_cast<int64>(*u);
            }
            if (const auto* d = std::get_if<double>(&data))
            {
                if (!std::isfinite(*d) || *d < static_cast<double>(std::numeric_limits<int64>::lowest()) ||
                    *d >= 9223372036854775808.0)
                {
                    setOk(false);
                    return 0;
                }
                setOk(true);
                return static_cast<int64>(*d);
            }
            if (const auto* s = std::get_if<String>(&data))
            {
                bool okParse = false;
                const long long parsed = s->toLongLong(&okParse);
                if (okParse)
                {
                    setOk(true);
                    return static_cast<int64>(parsed);
                }
            }
            if (const auto* ba = std::get_if<ByteArray>(&data))
            {
                bool okParse = false;
                const long long parsed = ba->toLongLong(&okParse);
                if (okParse)
                {
                    setOk(true);
                    return static_cast<int64>(parsed);
                }
            }

            setOk(false);
            return 0;
        }

        uint64 toULongLong(bool* ok = nullptr) const
        {
            auto setOk = [ok](bool success)
            {
                if (ok)
                    *ok = success;
            };

            if (const auto* b = std::get_if<bool>(&data))
            {
                setOk(true);
                return *b ? 1u : 0u;
            }
            if (const auto* u = std::get_if<uint64>(&data))
            {
                setOk(true);
                return *u;
            }
            if (const auto* i = std::get_if<int64>(&data))
            {
                if (*i < 0)
                {
                    setOk(false);
                    return 0;
                }
                setOk(true);
                return static_cast<uint64>(*i);
            }
            if (const auto* d = std::get_if<double>(&data))
            {
                if (!std::isfinite(*d) || *d < 0.0 || *d >= 18446744073709551616.0)
                {
                    setOk(false);
                    return 0;
                }
                setOk(true);
                return static_cast<uint64>(*d);
            }
            if (const auto* s = std::get_if<String>(&data))
            {
                bool okParse = false;
                const unsigned long long parsed = s->toULongLong(&okParse);
                if (okParse)
                {
                    setOk(true);
                    return static_cast<uint64>(parsed);
                }
            }
            if (const auto* ba = std::get_if<ByteArray>(&data))
            {
                bool okParse = false;
                const unsigned long long parsed = ba->toULongLong(&okParse);
                if (okParse)
                {
                    setOk(true);
                    return static_cast<uint64>(parsed);
                }
            }

            setOk(false);
            return 0;
        }

        int toInt(bool* ok = nullptr) const
        {
            bool localOk = false;
            const int64 value = toLongLong(&localOk);
            if (!localOk || value < std::numeric_limits<int>::lowest() || value > std::numeric_limits<int>::max())
            {
                if (ok)
                    *ok = false;
                return 0;
            }
            if (ok)
                *ok = true;
            return static_cast<int>(value);
        }

        unsigned int toUInt(bool* ok = nullptr) const
        {
            bool localOk = false;
            const uint64 value = toULongLong(&localOk);
            if (!localOk || value > std::numeric_limits<unsigned int>::max())
            {
                if (ok)
                    *ok = false;
                return 0u;
            }
            if (ok)
                *ok = true;
            return static_cast<unsigned int>(value);
        }

        double toDouble(bool* ok = nullptr) const
        {
            auto setOk = [ok](bool success)
            {
                if (ok)
                    *ok = success;
            };

            if (const auto* b = std::get_if<bool>(&data))
            {
                setOk(true);
                return *b ? 1.0 : 0.0;
            }
            if (const auto* i = std::get_if<int64>(&data))
            {
                setOk(true);
                return static_cast<double>(*i);
            }
            if (const auto* u = std::get_if<uint64>(&data))
            {
                setOk(true);
                return static_cast<double>(*u);
            }
            if (const auto* d = std::get_if<double>(&data))
            {
                setOk(true);
                return *d;
            }
            if (const auto* s = std::get_if<String>(&data))
            {
                double parsed = 0.0;
                if (s->toDouble(parsed))
                {
                    setOk(true);
                    return parsed;
                }
            }
            if (const auto* ba = std::get_if<ByteArray>(&data))
            {
                bool okParse = false;
                const double parsed = ba->toDouble(&okParse);
                if (okParse)
                {
                    setOk(true);
                    return parsed;
                }
            }

            setOk(false);
            return 0.0;
        }

        String toString() const
        {
            if (const auto* b = std::get_if<bool>(&data))
                return *b ? String("true") : String("false");
            if (const auto* i = std::get_if<int64>(&data))
                return String::number(*i);
            if (const auto* u = std::get_if<uint64>(&data))
                return String::number(*u);
            if (const auto* d = std::get_if<double>(&data))
                return String::number(*d);
            if (const auto* s = std::get_if<String>(&data))
                return *s;
            if (const auto* ba = std::get_if<ByteArray>(&data))
                return ba->toString();
            return {};
        }

        ByteArray toByteArray() const
        {
            if (const auto* ba = std::get_if<ByteArray>(&data))
                return *ba;
            return toString().toByteArray();
        }

        Locale toLocale() const
        {
            return Locale::fromString(toString());
        }

        Date toDate() const;
        Time toTime() const;
        DateTime toDateTime() const;
        Url toUrl() const;
        Uuid toUuid() const;

        std::string toStdString() const
        {
            return toString().toStdString();
        }

        const Storage& storage() const noexcept
        {
            return data;
        }

        bool operator==(const Variant& other) const
        {
            return data == other.data;
        }

        bool operator!=(const Variant& other) const
        {
            return !(*this == other);
        }

    private:
        Storage data;
    };
} // namespace Kite

#include "DateTime.h"
#include "Url.h"
#include "Uuid.h"

namespace Kite
{
    inline Variant::Variant(const Date& value) : data(value.toString(DateFormat::ISODate)) {}

    inline Variant::Variant(const Time& value) : data(value.toString(DateFormat::ISODate)) {}

    inline Variant::Variant(const DateTime& value) : data(value.toString(DateFormat::ISODate)) {}

    inline Variant::Variant(const Url& value) : data(value.toString()) {}

    inline Variant::Variant(const Uuid& value) : data(value.toString(Uuid::WithoutBraces)) {}

    inline Date Variant::toDate() const
    {
        const String s = toString().trimmed();
        if (s.isEmpty())
            return {};
        const Date d = Date::fromString(s, DateFormat::ISODate);
        if (d.isValid())
            return d;
        return DateTime::fromString(s, DateFormat::ISODate).date();
    }

    inline Time Variant::toTime() const
    {
        const String s = toString().trimmed();
        if (s.isEmpty())
            return {};
        const Time t = Time::fromString(s, DateFormat::ISODate);
        if (t.isValid())
            return t;
        return DateTime::fromString(s, DateFormat::ISODate).time();
    }

    inline DateTime Variant::toDateTime() const
    {
        const String s = toString().trimmed();
        if (s.isEmpty())
            return {};
        const DateTime dt = DateTime::fromString(s, DateFormat::ISODate);
        if (dt.isValid())
            return dt;
        return DateTime::fromString(s);
    }

    inline Url Variant::toUrl() const
    {
        const String s = toString().trimmed();
        if (s.isEmpty())
            return {};
        return Url(s);
    }

    inline Uuid Variant::toUuid() const
    {
        if (const auto* ba = std::get_if<ByteArray>(&data))
        {
            if (ba->size() == 16)
            {
                Array<uint8, 16> raw{};
                std::memcpy(raw.data(), ba->constData(), 16);
                return Uuid(raw);
            }
        }
        return Uuid::fromString(toString());
    }

    template <typename T>
    inline bool Variant::canConvert() const noexcept
    {
        using Value = std::remove_cv_t<std::remove_reference_t<T>>;
        if (isEmpty())
            return false;
        if constexpr (std::is_same_v<Value, bool>)
            return true;
        else if constexpr (std::is_integral_v<Value> && !std::is_same_v<Value, bool>)
        {
            bool ok = false;
            if constexpr (std::is_signed_v<Value>)
            {
                const int64 v = toLongLong(&ok);
                return ok && v >= static_cast<int64>(std::numeric_limits<Value>::lowest()) &&
                       v <= static_cast<int64>(std::numeric_limits<Value>::max());
            }
            else
            {
                const uint64 v = toULongLong(&ok);
                return ok && v <= static_cast<uint64>(std::numeric_limits<Value>::max());
            }
        }
        else if constexpr (std::is_floating_point_v<Value>)
        {
            bool ok = false;
            (void)toDouble(&ok);
            return ok;
        }
        else if constexpr (std::is_same_v<Value, String> || std::is_same_v<Value, ByteArray> ||
                           std::is_same_v<Value, Locale>)
            return true;
        else if constexpr (std::is_same_v<Value, Date>)
            return toDate().isValid();
        else if constexpr (std::is_same_v<Value, Time>)
            return toTime().isValid();
        else if constexpr (std::is_same_v<Value, DateTime>)
            return toDateTime().isValid();
        else if constexpr (std::is_same_v<Value, Url>)
            return toUrl().isValid();
        else if constexpr (std::is_same_v<Value, Uuid>)
            return !toUuid().isNull();
        else
            return false;
    }

    template <typename T>
    inline T Variant::value() const
    {
        using Value = std::remove_cv_t<std::remove_reference_t<T>>;
        if constexpr (std::is_same_v<Value, bool>)
            return toBool();
        else if constexpr (std::is_same_v<Value, int>)
            return toInt();
        else if constexpr (std::is_same_v<Value, unsigned int>)
            return toUInt();
        else if constexpr (std::is_same_v<Value, int64> || std::is_same_v<Value, long long>)
            return static_cast<Value>(toLongLong());
        else if constexpr (std::is_same_v<Value, uint64> || std::is_same_v<Value, unsigned long long>)
            return static_cast<Value>(toULongLong());
        else if constexpr (std::is_floating_point_v<Value>)
            return static_cast<Value>(toDouble());
        else if constexpr (std::is_same_v<Value, String>)
            return toString();
        else if constexpr (std::is_same_v<Value, ByteArray>)
            return toByteArray();
        else if constexpr (std::is_same_v<Value, Locale>)
            return toLocale();
        else if constexpr (std::is_same_v<Value, Date>)
            return toDate();
        else if constexpr (std::is_same_v<Value, Time>)
            return toTime();
        else if constexpr (std::is_same_v<Value, DateTime>)
            return toDateTime();
        else if constexpr (std::is_same_v<Value, Url>)
            return toUrl();
        else if constexpr (std::is_same_v<Value, Uuid>)
            return toUuid();
        else
            return get<Value>();
    }
} // namespace Kite
