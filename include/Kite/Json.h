// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Containers.h"

#include "ByteArray.h"
#include "File.h"
#include "String.h"
#include "Variant.h"

#include "Thread.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <concepts>
#include <initializer_list>
#include <map>
#include <memory>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace Kite
{
    class JsonObject;
    class JsonArray;
    class JsonValue;

    using VariantList = List<Variant>;
    using VariantMap = Map<String, Variant>;

    enum class JsonFormat
    {
        Indented = 0,
        Compact
    };

    struct JsonParseError
    {
        enum ParseError : int
        {
            NoError = 0,
            UnterminatedObject,
            MissingNameSeparator,
            UnterminatedArray,
            MissingValueSeparator,
            IllegalValue,
            TerminationByNumber,
            IllegalNumber,
            IllegalEscapeSequence,
            IllegalUTF8String,
            UnterminatedString,
            MissingObject,
            DeepNesting,
            DocumentTooLarge,
            GarbageAtEnd
        };

        ParseError error = NoError;
        sizetype offset = 0;

        String errorString() const
        {
            switch (error)
            {
                case NoError: return "No error";
                case UnterminatedObject: return "Unterminated object";
                case MissingNameSeparator: return "Missing name separator ':'";
                case UnterminatedArray: return "Unterminated array";
                case MissingValueSeparator: return "Missing value separator ','";
                case IllegalValue: return "Illegal value";
                case TerminationByNumber: return "Termination by number";
                case IllegalNumber: return "Illegal number";
                case IllegalEscapeSequence: return "Illegal escape sequence";
                case IllegalUTF8String: return "Illegal UTF-8 string";
                case UnterminatedString: return "Unterminated string";
                case MissingObject: return "Missing root object or array";
                case DeepNesting: return "Document nested too deeply";
                case DocumentTooLarge: return "Document too large";
                case GarbageAtEnd: return "Garbage at end of document";
                default: return "Unknown JSON parse error";
            }
        }
    };

    class JsonValue
    {
    public:
        enum Type
        {
            Null = 0,
            Bool,
            Number,
            StringType,
            Array,
            Object,
            Undefined = 0x80
        };

        JsonValue(Type t = Null) noexcept : valueType(t) {}

        JsonValue(std::nullptr_t) noexcept : valueType(Null) {}

        JsonValue(bool b) noexcept : valueType(Bool), boolVal(b) {}

        template <typename T>
        requires(std::is_integral_v<std::remove_cvref_t<T>> && !std::is_same_v<std::remove_cvref_t<T>, bool> && !std::is_same_v<std::remove_cvref_t<T>, char>)
            JsonValue(T v)
        noexcept : valueType(Number), doubleVal(static_cast<double>(v)), intVal(static_cast<int64>(v)), isInteger(true)
        {
        }

        JsonValue(double v) noexcept
            : valueType(Number), doubleVal(v),
              intVal((std::isfinite(v) && v >= -9223372036854775808.0 && v < 9223372036854775808.0)
                         ? static_cast<int64>(v)
                         : 0),
              isInteger(false)
        {
        }

        JsonValue(const char* s) : valueType(StringType), strVal(s ? s : "") {}

        JsonValue(String s) : valueType(StringType), strVal(std::move(s)) {}

        JsonValue(const std::string& s) : valueType(StringType), strVal(s) {}

        JsonValue(std::string&& s) : valueType(StringType), strVal(std::move(s)) {}

        JsonValue(std::string_view sv) : valueType(StringType), strVal(sv) {}

        JsonValue(StringView sv) : valueType(StringType), strVal(sv) {}

        JsonValue(const JsonArray& arr);
        JsonValue(JsonArray&& arr) noexcept;
        JsonValue(const JsonObject& obj);
        JsonValue(JsonObject&& obj) noexcept;

        JsonValue(const JsonValue& other);
        JsonValue(JsonValue&& other) noexcept = default;
        JsonValue& operator=(const JsonValue& other);
        JsonValue& operator=(JsonValue&& other) noexcept = default;

        static JsonValue fromVariant(const Variant& v)
        {
            if (v.isNull())
                return JsonValue(Null);
            if (v.isBool())
                return JsonValue(v.toBool());
            if (v.isInt())
                return JsonValue(v.toLongLong());
            if (v.isUInt())
                return JsonValue(static_cast<int64>(v.toULongLong()));
            if (v.isDouble())
                return JsonValue(v.toDouble());
            return JsonValue(v.toString());
        }

        Variant toVariant() const
        {
            switch (valueType)
            {
                case Bool: return Variant(boolVal);
                case Number: return isInteger ? Variant(intVal) : Variant(doubleVal);
                case StringType: return Variant(strVal);
                default: return Variant();
            }
        }

        Type type() const noexcept
        {
            return valueType;
        }

        bool isNull() const noexcept
        {
            return valueType == Null;
        }

        bool isUndefined() const noexcept
        {
            return valueType == Undefined;
        }

        bool isBool() const noexcept
        {
            return valueType == Bool;
        }

        bool isNumber() const noexcept
        {
            return valueType == Number;
        }

        bool isInt() const noexcept
        {
            return valueType == Number && isInteger;
        }

        bool isDouble() const noexcept
        {
            return valueType == Number;
        }

        bool isString() const noexcept
        {
            return valueType == StringType;
        }

        bool isArray() const noexcept
        {
            return valueType == Array;
        }

        bool isObject() const noexcept
        {
            return valueType == Object;
        }

        bool toBool(bool defaultValue = false) const
        {
            if (valueType == Bool)
                return boolVal;
            if (valueType == Number)
                return doubleVal != 0.0;
            if (valueType == StringType)
            {
                const String lower = strVal.trimmed().toLower();
                return lower == "true" || lower == "1";
            }
            return defaultValue;
        }

        int toInt(int defaultValue = 0) const noexcept
        {
            return static_cast<int>(toLongLong(defaultValue));
        }

        int64 toLongLong(int64 defaultValue = 0) const noexcept
        {
            if (valueType == Number)
                return isInteger ? intVal : static_cast<int64>(doubleVal);
            if (valueType == Bool)
                return boolVal ? 1 : 0;
            if (valueType == StringType)
            {
                const StringView sv(strVal);
                int64 parsed = 0;
                const auto res = std::from_chars(sv.data(), sv.data() + sv.size(), parsed);
                return (res.ec == std::errc{} && res.ptr == sv.data() + sv.size()) ? parsed : defaultValue;
            }
            return defaultValue;
        }

        double toDouble(double defaultValue = 0.0) const noexcept
        {
            if (valueType == Number)
                return doubleVal;
            if (valueType == Bool)
                return boolVal ? 1.0 : 0.0;
            if (valueType == StringType)
            {
                double parsed = 0.0;
                return strVal.toDouble(parsed) ? parsed : defaultValue;
            }
            return defaultValue;
        }

        String toString(const String& defaultValue = {}) const
        {
            if (valueType == StringType)
                return strVal;
            if (valueType == Bool)
                return boolVal ? String("true") : String("false");
            if (valueType == Number)
                return isInteger ? String::number(intVal) : String::number(doubleVal, 12);
            return defaultValue;
        }

        const JsonArray& toArray() const;
        const JsonObject& toObject() const;

        const JsonValue& operator[](const String& key) const;
        const JsonValue& operator[](std::size_t index) const;

        /// @brief Resolves a dot/bracket/slash path such as `"services[0].endpoint.port"` or `"/nodes/2/name"`.
        const JsonValue& atPath(StringView path) const;

        bool operator==(const JsonValue& other) const;

        bool operator!=(const JsonValue& other) const
        {
            return !(*this == other);
        }

    private:
        Type valueType = Null;
        bool boolVal = false;
        double doubleVal = 0.0;
        int64 intVal = 0;
        bool isInteger = false;
        String strVal;
        std::shared_ptr<JsonArray> arrayPtr;
        std::shared_ptr<JsonObject> objectPtr;
    };

    /// @brief Ordered list of JSON values with initializer-list and indexed access.
    ///
    /// @code
    /// JsonArray tags = {"sensor", "modbus", 42};
    /// String json = tags.toString(); // ["sensor","modbus",42]
    /// @endcode
    class JsonArray
    {
    public:
        JsonArray() = default;

        JsonArray(std::initializer_list<JsonValue> init) : items(init) {}

        explicit JsonArray(std::span<const JsonValue> values) : items(values) {}

        template <std::ranges::input_range R>
        requires(!std::same_as<std::remove_cvref_t<R>, JsonArray> &&
                 !std::same_as<std::remove_cvref_t<R>, std::initializer_list<JsonValue>> &&
                 std::convertible_to<std::ranges::range_reference_t<R>, JsonValue>)
        explicit JsonArray(R&& range)
        {
            if constexpr (std::ranges::sized_range<R>)
                items.reserve(std::ranges::size(range));
            for (auto&& elem : range)
                items.append(JsonValue(std::forward<decltype(elem)>(elem)));
        }

        const std::vector<JsonValue>& toStdVector() const noexcept
        {
            return items.toStdVector();
        }

        std::size_t size() const noexcept
        {
            return items.size();
        }

        bool isEmpty() const noexcept
        {
            return items.empty();
        }

        void append(const JsonValue& value)
        {
            items.push_back(value);
        }

        void append(JsonValue&& value)
        {
            items.push_back(std::move(value));
        }

        void prepend(const JsonValue& value)
        {
            items.insert(items.begin(), value);
        }

        void insert(std::size_t index, const JsonValue& value)
        {
            if (index >= items.size())
                items.push_back(value);
            else
                items.insert(items.begin() + static_cast<std::ptrdiff_t>(index), value);
        }

        void insert(std::size_t index, JsonValue&& value)
        {
            if (index >= items.size())
                items.push_back(std::move(value));
            else
                items.insert(items.begin() + static_cast<std::ptrdiff_t>(index), std::move(value));
        }

        void removeAt(std::size_t index)
        {
            if (index < items.size())
                items.erase(items.begin() + static_cast<std::ptrdiff_t>(index));
        }

        JsonValue takeAt(std::size_t index)
        {
            if (index >= items.size())
                return JsonValue(JsonValue::Undefined);
            JsonValue val = std::move(items[index]);
            items.erase(items.begin() + static_cast<std::ptrdiff_t>(index));
            return val;
        }

        bool contains(const JsonValue& value) const
        {
            for (const auto& item : items)
            {
                if (item == value)
                    return true;
            }
            return false;
        }

        const JsonValue& at(std::size_t index) const
        {
            static const JsonValue undef(JsonValue::Undefined);
            return index < items.size() ? items[index] : undef;
        }

        JsonValue& operator[](std::size_t index)
        {
            return items[index];
        }

        const JsonValue& operator[](std::size_t index) const
        {
            return at(index);
        }

        const JsonValue& first() const
        {
            return at(0);
        }

        const JsonValue& last() const
        {
            return items.empty() ? at(0) : items.back();
        }

        auto begin() noexcept
        {
            return items.begin();
        }

        auto end() noexcept
        {
            return items.end();
        }

        auto begin() const noexcept
        {
            return items.begin();
        }

        auto end() const noexcept
        {
            return items.end();
        }

        template <typename Pred>
            requires std::predicate<Pred, const JsonValue&>
        JsonArray where(Pred pred) const
        {
            JsonArray out;
            for (const auto& item : items)
            {
                if (pred(item))
                    out.append(item);
            }
            return out;
        }

        JsonArray limit(std::size_t maxCount) const
        {
            JsonArray out;
            const std::size_t n = maxCount < items.size() ? maxCount : items.size();
            out.items.reserve(n);
            for (std::size_t i = 0; i < n; ++i)
                out.append(items[i]);
            return out;
        }

        template <typename Pred>
            requires std::predicate<Pred, const JsonValue&>
        std::size_t count(Pred pred) const
        {
            std::size_t matches = 0;
            for (const auto& item : items)
            {
                if (pred(item))
                    ++matches;
            }
            return matches;
        }

        template <typename Pred>
            requires std::predicate<Pred, const JsonValue&>
        bool any(Pred pred) const
        {
            for (const auto& item : items)
            {
                if (pred(item))
                    return true;
            }
            return false;
        }

        template <typename Pred>
            requires std::predicate<Pred, const JsonValue&>
        bool all(Pred pred) const
        {
            for (const auto& item : items)
            {
                if (!pred(item))
                    return false;
            }
            return true;
        }

        bool operator==(const JsonArray& other) const
        {
            return items == other.items;
        }

        bool operator!=(const JsonArray& other) const
        {
            return !(*this == other);
        }

        VariantList toVariantList() const
        {
            VariantList result;
            result.reserve(items.size());
            for (const auto& item : items)
                result.append(item.toVariant());
            return result;
        }

        static JsonArray fromVariantList(const VariantList& list)
        {
            JsonArray arr;
            arr.items.reserve(list.size());
            for (const auto& value : list)
                arr.append(JsonValue::fromVariant(value));
            return arr;
        }

        JsonValue atPath(StringView path) const;

        String toString(JsonFormat format = JsonFormat::Compact) const;
        ByteArray toByteArray(JsonFormat format = JsonFormat::Compact) const;

    private:
        List<JsonValue> items;
    };

    /// @brief Key-value JSON object supporting subscript assignment and direct serialization.
    ///
    /// @code
    /// JsonObject obj;
    /// obj["device"] = "PLC-01";
    /// obj["online"] = true;
    /// String compact = obj.toString();
    /// @endcode
    class JsonObject
    {
    public:
        JsonObject() = default;

        JsonObject(std::initializer_list<Pair<String, JsonValue>> init)
        {
            for (const auto& kv : init)
                entries[kv.first] = kv.second;
        }

        std::size_t size() const noexcept
        {
            return entries.size();
        }

        bool isEmpty() const noexcept
        {
            return entries.empty();
        }

        bool contains(StringView key) const
        {
            return entries.contains(key);
        }

        void insert(String key, const JsonValue& value)
        {
            entries[std::move(key)] = value;
        }

        void insert(String key, JsonValue&& value)
        {
            entries[std::move(key)] = std::move(value);
        }

        void remove(StringView key)
        {
            entries.erase(key);
        }

        JsonValue take(StringView key)
        {
            const auto it = entries.find(key);
            if (it == entries.end())
                return JsonValue(JsonValue::Undefined);
            JsonValue val = std::move(it->second);
            entries.erase(it);
            return val;
        }

        StringList keys() const
        {
            StringList list;
            for (const auto& kv : entries)
                list.append(kv.first);
            return list;
        }

        const JsonValue& value(StringView key) const
        {
            static const JsonValue undef(JsonValue::Undefined);
            const auto it = entries.find(key);
            return it != entries.end() ? it->second : undef;
        }

        JsonValue& operator[](const String& key)
        {
            return entries[key];
        }

        const JsonValue& operator[](StringView key) const
        {
            return value(key);
        }

        const Map<String, JsonValue>::storage_type& toStdMap() const noexcept
        {
            return entries.toStdMap();
        }

        auto begin() noexcept
        {
            return entries.begin();
        }

        auto end() noexcept
        {
            return entries.end();
        }

        auto begin() const noexcept
        {
            return entries.begin();
        }

        auto end() const noexcept
        {
            return entries.end();
        }

        template <typename Pred>
            requires std::predicate<Pred, const Pair<const String, JsonValue>&>
        JsonObject where(Pred pred) const
        {
            JsonObject out;
            for (const auto& kv : entries)
            {
                if (pred(kv))
                    out.insert(kv.first, kv.second);
            }
            return out;
        }

        JsonObject limit(std::size_t maxCount) const
        {
            JsonObject out;
            std::size_t count = 0;
            for (const auto& kv : entries)
            {
                if (count >= maxCount)
                    break;
                out.insert(kv.first, kv.second);
                ++count;
            }
            return out;
        }

        template <typename Pred>
            requires std::predicate<Pred, const Pair<const String, JsonValue>&>
        std::size_t count(Pred pred) const
        {
            std::size_t matches = 0;
            for (const auto& kv : entries)
            {
                if (pred(kv))
                    ++matches;
            }
            return matches;
        }

        template <typename Pred>
            requires std::predicate<Pred, const Pair<const String, JsonValue>&>
        bool any(Pred pred) const
        {
            for (const auto& kv : entries)
            {
                if (pred(kv))
                    return true;
            }
            return false;
        }

        template <typename Pred>
            requires std::predicate<Pred, const Pair<const String, JsonValue>&>
        bool all(Pred pred) const
        {
            for (const auto& kv : entries)
            {
                if (!pred(kv))
                    return false;
            }
            return true;
        }

        bool operator==(const JsonObject& other) const
        {
            return entries == other.entries;
        }

        bool operator!=(const JsonObject& other) const
        {
            return !(*this == other);
        }

        VariantMap toVariantMap() const
        {
            VariantMap result;
            for (const auto& [key, val] : entries)
                result.insert(key, val.toVariant());
            return result;
        }

        static JsonObject fromVariantMap(const VariantMap& map)
        {
            JsonObject obj;
            for (const auto& [key, val] : map)
                obj.insert(key, JsonValue::fromVariant(val));
            return obj;
        }

        JsonValue atPath(StringView path) const;

        String toString(JsonFormat format = JsonFormat::Compact) const;
        ByteArray toByteArray(JsonFormat format = JsonFormat::Compact) const;

    private:
        Map<String, JsonValue> entries;
    };

    inline JsonValue::JsonValue(const JsonArray& arr) : valueType(Array), arrayPtr(std::make_shared<JsonArray>(arr)) {}

    inline JsonValue::JsonValue(JsonArray&& arr) noexcept
        : valueType(Array), arrayPtr(std::make_shared<JsonArray>(std::move(arr)))
    {
    }

    inline JsonValue::JsonValue(const JsonObject& obj) : valueType(Object), objectPtr(std::make_shared<JsonObject>(obj))
    {
    }

    inline JsonValue::JsonValue(JsonObject&& obj) noexcept
        : valueType(Object), objectPtr(std::make_shared<JsonObject>(std::move(obj)))
    {
    }

    inline JsonValue::JsonValue(const JsonValue& other)
        : valueType(other.valueType), boolVal(other.boolVal), doubleVal(other.doubleVal), intVal(other.intVal),
          isInteger(other.isInteger), strVal(other.strVal),
          arrayPtr(other.arrayPtr ? std::make_shared<JsonArray>(*other.arrayPtr) : nullptr),
          objectPtr(other.objectPtr ? std::make_shared<JsonObject>(*other.objectPtr) : nullptr)
    {
    }

    inline JsonValue& JsonValue::operator=(const JsonValue& other)
    {
        if (this != &other)
        {
            valueType = other.valueType;
            boolVal = other.boolVal;
            doubleVal = other.doubleVal;
            intVal = other.intVal;
            isInteger = other.isInteger;
            strVal = other.strVal;
            arrayPtr = other.arrayPtr ? std::make_shared<JsonArray>(*other.arrayPtr) : nullptr;
            objectPtr = other.objectPtr ? std::make_shared<JsonObject>(*other.objectPtr) : nullptr;
        }
        return *this;
    }

    inline const JsonArray& JsonValue::toArray() const
    {
        static const JsonArray emptyArr;
        return (valueType == Array && arrayPtr) ? *arrayPtr : emptyArr;
    }

    inline const JsonObject& JsonValue::toObject() const
    {
        static const JsonObject emptyObj;
        return (valueType == Object && objectPtr) ? *objectPtr : emptyObj;
    }

    inline const JsonValue& JsonValue::operator[](const String& key) const
    {
        static const JsonValue undef(Undefined);
        return (valueType == Object && objectPtr) ? objectPtr->value(key) : undef;
    }

    inline const JsonValue& JsonValue::operator[](std::size_t index) const
    {
        static const JsonValue undef(Undefined);
        return (valueType == Array && arrayPtr) ? arrayPtr->at(index) : undef;
    }

    inline const JsonValue& JsonValue::atPath(StringView path) const
    {
        static const JsonValue undef(Undefined);
        StringView rem = path.trimmed();
        while (rem.startsWith('/') || rem.startsWith('.'))
            rem = rem.mid(1);
        if (rem.isEmpty())
            return *this;

        const JsonValue* cur = this;
        while (!rem.isEmpty())
        {
            while (rem.startsWith('.') || rem.startsWith('/'))
                rem = rem.mid(1);
            if (rem.isEmpty())
                break;

            if (rem.startsWith('['))
            {
                rem = rem.mid(1);
                const sizetype closePos = rem.indexOf(']');
                if (closePos == StringView::npos)
                    return undef;
                const StringView idxSv = rem.left(closePos).trimmed();
                rem = rem.mid(closePos + 1);
                std::size_t idx = 0;
                const auto res = std::from_chars(idxSv.data(), idxSv.data() + idxSv.size(), idx);
                if (res.ec != std::errc{} || res.ptr != idxSv.data() + idxSv.size() || !cur->isArray())
                    return undef;
                cur = &(*cur)[idx];
                continue;
            }

            sizetype nextDelim = rem.size();
            for (sizetype i = 0; i < rem.size(); ++i)
            {
                const char ch = rem[i];
                if (ch == '.' || ch == '/' || ch == '[')
                {
                    nextDelim = i;
                    break;
                }
            }

            const StringView seg = rem.left(nextDelim);
            rem = rem.mid(nextDelim);

            if (cur->isArray())
            {
                std::size_t idx = 0;
                const auto res = std::from_chars(seg.data(), seg.data() + seg.size(), idx);
                if (res.ec != std::errc{} || res.ptr != seg.data() + seg.size())
                    return undef;
                cur = &(*cur)[idx];
            }
            else if (cur->isObject())
            {
                cur = &(*cur)[seg];
            }
            else
            {
                return undef;
            }

            if (cur->isUndefined())
                return undef;
        }
        return *cur;
    }

    inline JsonValue JsonArray::atPath(StringView path) const
    {
        return JsonValue(*this).atPath(path);
    }

    inline JsonValue JsonObject::atPath(StringView path) const
    {
        return JsonValue(*this).atPath(path);
    }

    inline bool JsonValue::operator==(const JsonValue& other) const
    {
        if (valueType != other.valueType)
            return false;
        switch (valueType)
        {
            case Null:
            case Undefined: return true;
            case Bool: return boolVal == other.boolVal;
            case Number:
                return isInteger && other.isInteger ? (intVal == other.intVal)
                                                    : (std::fabs(doubleVal - other.doubleVal) < 1e-12);
            case StringType: return strVal == other.strVal;
            case Array: return toArray() == other.toArray();
            case Object: return toObject() == other.toObject();
            default: return false;
        }
    }

    namespace JsonDetail
    {
        inline void escapeString(StringView s, String& out)
        {
            out.append('"');
            for (char ch : s)
            {
                const auto c = static_cast<unsigned char>(ch);
                switch (c)
                {
                    case '"': out.append("\\\""); break;
                    case '\\': out.append("\\\\"); break;
                    case '\b': out.append("\\b"); break;
                    case '\f': out.append("\\f"); break;
                    case '\n': out.append("\\n"); break;
                    case '\r': out.append("\\r"); break;
                    case '\t': out.append("\\t"); break;
                    default:
                        if (c < 0x20)
                        {
                            Array<char, 8> buf{};
                            std::snprintf(buf.data(), buf.size(), "\\u%04x", static_cast<unsigned int>(c));
                            out.append(buf.data());
                        }
                        else
                        {
                            out.append(ch);
                        }
                        break;
                }
            }
            out.append('"');
        }

        inline void serializeValue(const JsonValue& v, String& out, bool indented, int depth)
        {
            switch (v.type())
            {
                case JsonValue::Null:
                case JsonValue::Undefined: out.append("null"); break;
                case JsonValue::Bool: out.append(v.toBool() ? "true" : "false"); break;
                case JsonValue::Number:
                {
                    if (!v.isInt() && !std::isfinite(v.toDouble()))
                        out.append("null");
                    else
                        out.append(v.toString());
                    break;
                }
                case JsonValue::StringType: escapeString(v.toString(), out); break;
                case JsonValue::Array:
                {
                    const auto& arr = v.toArray();
                    if (arr.isEmpty())
                    {
                        out.append("[]");
                        break;
                    }
                    out.append('[');
                    for (std::size_t i = 0; i < arr.size(); ++i)
                    {
                        if (i > 0)
                            out.append(',');
                        if (indented)
                        {
                            out.append('\n');
                            out.append(String(static_cast<std::size_t>(depth + 1) * 4, ' '));
                        }
                        serializeValue(arr.at(i), out, indented, depth + 1);
                    }
                    if (indented)
                    {
                        out.append('\n');
                        out.append(String(static_cast<std::size_t>(depth) * 4, ' '));
                    }
                    out.append(']');
                    break;
                }
                case JsonValue::Object:
                {
                    const auto& obj = v.toObject();
                    if (obj.isEmpty())
                    {
                        out.append("{}");
                        break;
                    }
                    out.append('{');
                    bool first = true;
                    for (const auto& kv : obj)
                    {
                        if (!first)
                            out.append(',');
                        first = false;
                        if (indented)
                        {
                            out.append('\n');
                            out.append(String(static_cast<std::size_t>(depth + 1) * 4, ' '));
                        }
                        escapeString(kv.first, out);
                        out.append(indented ? ": " : ":");
                        serializeValue(kv.second, out, indented, depth + 1);
                    }
                    if (indented)
                    {
                        out.append('\n');
                        out.append(String(static_cast<std::size_t>(depth) * 4, ' '));
                    }
                    out.append('}');
                    break;
                }
            }
        }
    } // namespace JsonDetail

    inline String JsonArray::toString(JsonFormat format) const
    {
        String out;
        JsonDetail::serializeValue(JsonValue(*this), out, format == JsonFormat::Indented, 0);
        if (format == JsonFormat::Indented)
            out.append('\n');
        return out;
    }

    inline ByteArray JsonArray::toByteArray(JsonFormat format) const
    {
        return ByteArray(toString(format));
    }

    inline String JsonObject::toString(JsonFormat format) const
    {
        String out;
        JsonDetail::serializeValue(JsonValue(*this), out, format == JsonFormat::Indented, 0);
        if (format == JsonFormat::Indented)
            out.append('\n');
        return out;
    }

    inline ByteArray JsonObject::toByteArray(JsonFormat format) const
    {
        return ByteArray(toString(format));
    }

    namespace JsonDetail
    {
        class Parser
        {
        public:
            Parser(StringView input, JsonParseError& err) noexcept : src(input), error(err) {}

            JsonValue parseRoot()
            {
                skipWs();
                if (pos >= src.size())
                {
                    fail(JsonParseError::MissingObject);
                    return {};
                }
                if (src[pos] != '{' && src[pos] != '[')
                {
                    fail(JsonParseError::MissingObject);
                    return {};
                }
                JsonValue root = parseValue(0);
                if (error.error != JsonParseError::NoError)
                    return {};
                skipWs();
                if (pos != src.size())
                {
                    fail(JsonParseError::GarbageAtEnd);
                    return {};
                }
                return root;
            }

        private:
            void skipWs() noexcept
            {
                while (pos < src.size() && (src[pos] == ' ' || src[pos] == '\t' || src[pos] == '\n' || src[pos] == '\r')
                )
                    ++pos;
            }

            void fail(JsonParseError::ParseError code) noexcept
            {
                if (error.error == JsonParseError::NoError)
                {
                    error.error = code;
                    error.offset = pos;
                }
            }

            static void appendUtf8(String& out, uint32 cp)
            {
                if (cp <= 0x7F)
                    out.append(static_cast<char>(cp));
                else if (cp <= 0x7FF)
                {
                    out.append(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
                    out.append(static_cast<char>(0x80 | (cp & 0x3F)));
                }
                else if (cp <= 0xFFFF)
                {
                    out.append(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
                    out.append(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                    out.append(static_cast<char>(0x80 | (cp & 0x3F)));
                }
                else
                {
                    out.append(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
                    out.append(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                    out.append(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                    out.append(static_cast<char>(0x80 | (cp & 0x3F)));
                }
            }

            bool parseHex4(uint16& out) noexcept
            {
                if (pos + 4 > src.size())
                    return false;
                uint16 val = 0;
                for (int i = 0; i < 4; ++i)
                {
                    const char c = src[pos + static_cast<std::size_t>(i)];
                    val <<= 4;
                    if (c >= '0' && c <= '9')
                        val |= static_cast<uint16>(c - '0');
                    else if (c >= 'a' && c <= 'f')
                        val |= static_cast<uint16>(10 + c - 'a');
                    else if (c >= 'A' && c <= 'F')
                        val |= static_cast<uint16>(10 + c - 'A');
                    else
                        return false;
                }
                pos += 4;
                out = val;
                return true;
            }

            String parseRawString()
            {
                ++pos; // '"'
                const sizetype firstStart = pos;
                while (pos < src.size())
                {
                    const unsigned char uc = static_cast<unsigned char>(src[pos]);
                    if (uc == '"')
                    {
                        const StringView clean = src.sliced(firstStart, pos - firstStart);
                        ++pos;
                        return String(clean);
                    }
                    if (uc == '\\')
                        break;
                    if (uc < 0x20)
                    {
                        fail(JsonParseError::IllegalUTF8String);
                        return {};
                    }
                    ++pos;
                }

                if (pos >= src.size())
                {
                    fail(JsonParseError::UnterminatedString);
                    return {};
                }

                String out(src.sliced(firstStart, pos - firstStart));
                while (pos < src.size())
                {
                    const sizetype chunkStart = pos;
                    while (pos < src.size())
                    {
                        const unsigned char uc = static_cast<unsigned char>(src[pos]);
                        if (uc == '"' || uc == '\\' || uc < 0x20)
                            break;
                        ++pos;
                    }
                    if (pos > chunkStart)
                        out.append(src.sliced(chunkStart, pos - chunkStart));

                    if (pos >= src.size())
                        break;

                    const char c = src[pos++];
                    if (c == '"')
                        return out;
                    if (static_cast<unsigned char>(c) < 0x20)
                    {
                        fail(JsonParseError::IllegalUTF8String);
                        return {};
                    }

                    // c == '\\'
                    if (pos >= src.size())
                    {
                        fail(JsonParseError::UnterminatedString);
                        return {};
                    }
                    const char esc = src[pos++];
                    switch (esc)
                    {
                        case '"': out.append('"'); break;
                        case '\\': out.append('\\'); break;
                        case '/': out.append('/'); break;
                        case 'b': out.append('\b'); break;
                        case 'f': out.append('\f'); break;
                        case 'n': out.append('\n'); break;
                        case 'r': out.append('\r'); break;
                        case 't': out.append('\t'); break;
                        case 'u':
                        {
                            uint16 u1 = 0;
                            if (!parseHex4(u1))
                            {
                                fail(JsonParseError::IllegalEscapeSequence);
                                return {};
                            }
                            if (u1 >= 0xD800 && u1 <= 0xDBFF)
                            {
                                if (pos + 2 > src.size() || src[pos] != '\\' || src[pos + 1] != 'u')
                                {
                                    fail(JsonParseError::IllegalEscapeSequence);
                                    return {};
                                }
                                pos += 2;
                                uint16 u2 = 0;
                                if (!parseHex4(u2) || u2 < 0xDC00 || u2 > 0xDFFF)
                                {
                                    fail(JsonParseError::IllegalEscapeSequence);
                                    return {};
                                }
                                const uint32 cp = 0x10000 + (((static_cast<uint32>(u1) - 0xD800) << 10) |
                                                             (static_cast<uint32>(u2) - 0xDC00));
                                appendUtf8(out, cp);
                            }
                            else if (u1 >= 0xDC00 && u1 <= 0xDFFF)
                            {
                                fail(JsonParseError::IllegalEscapeSequence);
                                return {};
                            }
                            else
                            {
                                appendUtf8(out, u1);
                            }
                            break;
                        }
                        default: fail(JsonParseError::IllegalEscapeSequence); return {};
                    }
                }
                fail(JsonParseError::UnterminatedString);
                return {};
            }

            JsonValue parseNumber()
            {
                const std::size_t start = pos;
                bool isFloat = false;
                if (src[pos] == '-')
                    ++pos;
                if (pos >= src.size() || src[pos] < '0' || src[pos] > '9')
                {
                    fail(JsonParseError::IllegalNumber);
                    return {};
                }
                if (src[pos] == '0')
                    ++pos;
                else
                    while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9')
                        ++pos;

                if (pos < src.size() && src[pos] == '.')
                {
                    isFloat = true;
                    ++pos;
                    if (pos >= src.size() || src[pos] < '0' || src[pos] > '9')
                    {
                        fail(JsonParseError::IllegalNumber);
                        return {};
                    }
                    while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9')
                        ++pos;
                }
                if (pos < src.size() && (src[pos] == 'e' || src[pos] == 'E'))
                {
                    isFloat = true;
                    ++pos;
                    if (pos < src.size() && (src[pos] == '+' || src[pos] == '-'))
                        ++pos;
                    if (pos >= src.size() || src[pos] < '0' || src[pos] > '9')
                    {
                        fail(JsonParseError::IllegalNumber);
                        return {};
                    }
                    while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9')
                        ++pos;
                }

                const StringView numSv = src.sliced(start, pos - start);
                if (!isFloat)
                {
                    int64 iv = 0;
                    const auto res = std::from_chars(numSv.data(), numSv.data() + numSv.size(), iv);
                    if (res.ec == std::errc{} && res.ptr == numSv.data() + numSv.size())
                        return JsonValue(iv);
                }
                bool ok = false;
                const double dv = numSv.toDouble(&ok);
                if (!ok)
                {
                    fail(JsonParseError::IllegalNumber);
                    return {};
                }
                return JsonValue(dv);
            }

            JsonValue parseValue(int depth)
            {
                if (depth > 256)
                {
                    fail(JsonParseError::DeepNesting);
                    return {};
                }
                skipWs();
                if (pos >= src.size())
                {
                    fail(JsonParseError::IllegalValue);
                    return {};
                }

                const char c = src[pos];
                if (c == '"')
                    return JsonValue(parseRawString());
                if (c == '{')
                    return parseObject(depth + 1);
                if (c == '[')
                    return parseArray(depth + 1);
                if (c == '-' || (c >= '0' && c <= '9'))
                    return parseNumber();
                if (src.sliced(pos, 4) == "true")
                {
                    pos += 4;
                    return JsonValue(true);
                }
                if (src.sliced(pos, 5) == "false")
                {
                    pos += 5;
                    return JsonValue(false);
                }
                if (src.sliced(pos, 4) == "null")
                {
                    pos += 4;
                    return JsonValue(JsonValue::Null);
                }

                fail(JsonParseError::IllegalValue);
                return {};
            }

            JsonValue parseObject(int depth)
            {
                ++pos;
                JsonObject obj;
                skipWs();
                if (pos < src.size() && src[pos] == '}')
                {
                    ++pos;
                    return JsonValue(std::move(obj));
                }

                while (pos < src.size())
                {
                    skipWs();
                    if (pos >= src.size() || src[pos] != '"')
                    {
                        fail(JsonParseError::UnterminatedObject);
                        return {};
                    }
                    String key = parseRawString();
                    if (error.error != JsonParseError::NoError)
                        return {};

                    skipWs();
                    if (pos >= src.size() || src[pos] != ':')
                    {
                        fail(JsonParseError::MissingNameSeparator);
                        return {};
                    }
                    ++pos;

                    JsonValue val = parseValue(depth);
                    if (error.error != JsonParseError::NoError)
                        return {};
                    obj.insert(key, std::move(val));

                    skipWs();
                    if (pos >= src.size())
                    {
                        fail(JsonParseError::UnterminatedObject);
                        return {};
                    }
                    if (src[pos] == '}')
                    {
                        ++pos;
                        return JsonValue(std::move(obj));
                    }
                    if (src[pos] != ',')
                    {
                        fail(JsonParseError::MissingValueSeparator);
                        return {};
                    }
                    ++pos;
                }
                fail(JsonParseError::UnterminatedObject);
                return {};
            }

            JsonValue parseArray(int depth)
            {
                ++pos;
                JsonArray arr;
                skipWs();
                if (pos < src.size() && src[pos] == ']')
                {
                    ++pos;
                    return JsonValue(std::move(arr));
                }

                while (pos < src.size())
                {
                    JsonValue val = parseValue(depth);
                    if (error.error != JsonParseError::NoError)
                        return {};
                    arr.append(std::move(val));

                    skipWs();
                    if (pos >= src.size())
                    {
                        fail(JsonParseError::UnterminatedArray);
                        return {};
                    }
                    if (src[pos] == ']')
                    {
                        ++pos;
                        return JsonValue(std::move(arr));
                    }
                    if (src[pos] != ',')
                    {
                        fail(JsonParseError::MissingValueSeparator);
                        return {};
                    }
                    ++pos;
                }
                fail(JsonParseError::UnterminatedArray);
                return {};
            }

            StringView src;
            JsonParseError& error;
            std::size_t pos = 0;
        };
    } // namespace JsonDetail

    /// @brief RFC 8259 JSON parser and serializer with size/depth limits and file helpers.
    ///
    /// @code
    /// auto doc = JsonDocument::fromJson(R"({"port":502,"active":true})");
    /// if (doc.isObject())
    ///     int port = doc.object().value("port").toInt();
    /// @endcode
    class JsonDocument
    {
    public:
        using JsonFormat = Kite::JsonFormat;
        static constexpr JsonFormat Indented = Kite::JsonFormat::Indented;
        static constexpr JsonFormat Compact = Kite::JsonFormat::Compact;

        JsonDocument() = default;

        explicit JsonDocument(const JsonObject& object) : rootValue(object) {}

        explicit JsonDocument(const JsonArray& array) : rootValue(array) {}

        explicit JsonDocument(
            StringView json, JsonParseError* error = nullptr, sizetype maxBytes = kDefaultMaxJsonBytes
        )
            : JsonDocument(fromJson(json, error, maxBytes))
        {
        }

        explicit JsonDocument(
            const ByteArray& json, JsonParseError* error = nullptr, sizetype maxBytes = kDefaultMaxJsonBytes
        )
            : JsonDocument(fromJson(ByteArrayView(json), error, maxBytes))
        {
        }

        explicit JsonDocument(
            std::span<const uint8> json, JsonParseError* error = nullptr, sizetype maxBytes = kDefaultMaxJsonBytes
        )
            : JsonDocument(fromJson(ByteArrayView(json), error, maxBytes))
        {
        }

        explicit JsonDocument(
            std::span<const std::byte> json, JsonParseError* error = nullptr, sizetype maxBytes = kDefaultMaxJsonBytes
        )
            : JsonDocument(fromJson(ByteArrayView(json), error, maxBytes))
        {
        }

        explicit JsonDocument(const File& file, JsonParseError* error = nullptr)
            : JsonDocument(fromFile(file.fileName(), error))
        {
        }

        static constexpr sizetype kDefaultMaxJsonBytes = 64u * 1024u * 1024u;

        static void setDefaultMaxDocumentSize(sizetype maxBytes) noexcept
        {
            defaultMaxDocumentSizeStorage().store(maxBytes, std::memory_order_relaxed);
        }

        static sizetype defaultMaxDocumentSize() noexcept
        {
            return defaultMaxDocumentSizeStorage().load(std::memory_order_relaxed);
        }

        static JsonDocument
        fromJson(StringView json, JsonParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize())
        {
            JsonDocument doc;
            if (maxBytes > 0 && json.size() > maxBytes)
            {
                doc.lastErr.error = JsonParseError::DocumentTooLarge;
                doc.lastErr.offset = maxBytes;
                if (error)
                    *error = doc.lastErr;
                return doc;
            }
            JsonDetail::Parser parser(json, doc.lastErr);
            JsonValue parsed = parser.parseRoot();
            if (error)
                *error = doc.lastErr;
            if (doc.lastErr.error != JsonParseError::NoError)
                return doc;
            doc.rootValue = std::move(parsed);
            return doc;
        }

        static JsonDocument fromJson(StringView json, JsonParseError& error)
        {
            return fromJson(json, &error);
        }

        static JsonDocument
        fromJson(const char* json, JsonParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromJson(json ? StringView(json) : StringView{}, error, maxBytes);
        }

        static JsonDocument
        fromJson(const char* json, JsonParseError& error, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromJson(json, &error, maxBytes);
        }

        static JsonDocument
        fromJson(const String& json, JsonParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromJson(StringView(json), error, maxBytes);
        }

        static JsonDocument
        fromJson(const String& json, JsonParseError& error, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromJson(StringView(json), &error, maxBytes);
        }

        static JsonDocument
        fromJson(ByteArrayView json, JsonParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromJson(json.toStringView(), error, maxBytes);
        }

        static JsonDocument fromJson(ByteArrayView json, JsonParseError& error)
        {
            return fromJson(json.toStringView(), &error);
        }

        static JsonDocument
        fromJson(const ByteArray& json, JsonParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromJson(ByteArrayView(json), error, maxBytes);
        }

        static JsonDocument fromJson(const ByteArray& json, JsonParseError& error)
        {
            return fromJson(json, &error);
        }

        static JsonDocument
        fromJson(std::string_view json, JsonParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromJson(StringView(json), error, maxBytes);
        }

        static JsonDocument fromJson(std::string_view json, JsonParseError& error)
        {
            return fromJson(StringView(json), &error);
        }

        static JsonDocument
        fromJson(const std::string& json, JsonParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromJson(StringView(json), error, maxBytes);
        }

        static JsonDocument fromJson(const std::string& json, JsonParseError& error)
        {
            return fromJson(StringView(json), &error);
        }

        static JsonDocument
        fromJson(std::span<const uint8> json, JsonParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromJson(ByteArrayView(json), error, maxBytes);
        }

        static JsonDocument fromJson(std::span<const uint8> json, JsonParseError& error)
        {
            return fromJson(ByteArrayView(json), &error);
        }

        static JsonDocument
        fromJson(
            std::span<const std::byte> json,
            JsonParseError* error = nullptr,
            sizetype maxBytes = defaultMaxDocumentSize()
        )
        {
            return fromJson(ByteArrayView(json), error, maxBytes);
        }

        static JsonDocument fromJson(std::span<const std::byte> json, JsonParseError& error)
        {
            return fromJson(ByteArrayView(json), &error);
        }

        String toJson(JsonFormat format = Indented) const
        {
            if (isNull())
                return {};
            String out;
            JsonDetail::serializeValue(rootValue, out, format == Indented, 0);
            if (format == Indented)
                out.append('\n');
            return out;
        }

        ByteArray toJsonBytes(JsonFormat format = Indented) const
        {
            return ByteArray(toJson(format));
        }

        static JsonDocument fromFile(const String& path, JsonParseError* error = nullptr)
        {
            bool ok = false;
            const String content = File::readText(path, &ok);
            if (!ok)
            {
                JsonDocument doc;
                doc.lastErr.error = JsonParseError::MissingObject;
                doc.lastErr.offset = 0;
                if (error)
                    *error = doc.lastErr;
                return doc;
            }
            return fromJson(content, error);
        }

        bool toFile(const String& path, JsonFormat format = Indented) const
        {
            return File::writeText(path, toJson(format));
        }

        bool isValid() const noexcept
        {
            return lastErr.error == JsonParseError::NoError && !isNull();
        }

        explicit operator bool() const noexcept
        {
            return isValid();
        }

        const JsonParseError& parseError() const noexcept
        {
            return lastErr;
        }

        String errorString() const
        {
            return lastErr.error == JsonParseError::NoError ? String() : lastErr.errorString();
        }

        bool isNull() const noexcept
        {
            return !rootValue.isObject() && !rootValue.isArray();
        }

        bool isObject() const noexcept
        {
            return rootValue.isObject();
        }

        bool isArray() const noexcept
        {
            return rootValue.isArray();
        }

        const JsonObject& object() const
        {
            return rootValue.toObject();
        }

        const JsonArray& array() const
        {
            return rootValue.toArray();
        }

        void setObject(const JsonObject& object)
        {
            rootValue = JsonValue(object);
        }

        void setArray(const JsonArray& array)
        {
            rootValue = JsonValue(array);
        }

        const JsonValue& operator[](const String& key) const
        {
            return rootValue[key];
        }

        const JsonValue& operator[](std::size_t index) const
        {
            return rootValue[index];
        }

        const JsonValue& atPath(StringView path) const
        {
            return rootValue.atPath(path);
        }

        Variant toVariant() const
        {
            return rootValue.toVariant();
        }

        static JsonDocument fromVariant(const Variant& variant)
        {
            JsonDocument doc;
            doc.rootValue = JsonValue::fromVariant(variant);
            return doc;
        }

    private:
        static AtomicSize& defaultMaxDocumentSizeStorage() noexcept
        {
            static AtomicSize limit{kDefaultMaxJsonBytes};
            return limit;
        }

        JsonValue rootValue{JsonValue::Null};
        JsonParseError lastErr{};
    };

} // namespace Kite
