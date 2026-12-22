#include <Kite/Core.h>

#include <cmath>
#include <cstring>
#include <exception>
#include <limits>
#include <optional>
#include <utility>

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

namespace
{
    int testConstructorsAndPredicates()
    {
        // 1. Pusty / null / nullopt / optional
        Variant empty;
        CHECK(empty.isEmpty());
        CHECK(empty.isNull());
        CHECK(!empty.isValid());
        CHECK(empty.typeIndex() == 0);
        CHECK(!empty.isBool());
        CHECK(!empty.isInt());
        CHECK(!empty.isUInt());
        CHECK(!empty.isDouble());
        CHECK(!empty.isString());
        CHECK(!empty.isByteArray());
        CHECK(!empty.is<int>());
        CHECK(!empty.is<void*>());

        Variant fromNullptr(nullptr);
        CHECK(fromNullptr.isEmpty());
        CHECK(fromNullptr.isNull());
        CHECK(!fromNullptr.isValid());

        Variant fromNullopt(std::nullopt);
        CHECK(fromNullopt.isEmpty());
        CHECK(fromNullopt.isNull());

        std::optional<int> emptyOpt;
        Variant fromEmptyOpt(emptyOpt);
        CHECK(fromEmptyOpt.isEmpty());

        std::optional<int> filledOpt = 777;
        Variant fromFilledOpt(filledOpt);
        CHECK(fromFilledOpt.isValid());
        CHECK(fromFilledOpt.isInt());
        CHECK(fromFilledOpt.get<int>() == 777);

        // 2. bool
        Variant vBoolTrue(true);
        Variant vBoolFalse(false);
        CHECK(vBoolTrue.isValid());
        CHECK(vBoolTrue.isBool());
        CHECK(vBoolTrue.is<bool>());
        CHECK(vBoolTrue.is<const bool&>());
        CHECK(vBoolTrue.get<bool>() == true);
        CHECK(vBoolFalse.get<bool>() == false);

        // 3. Signed integer types: int8, int16, int32, int64
        Variant vI8(static_cast<int8>(-12));
        Variant vI16(static_cast<int16>(-1234));
        Variant vI32(static_cast<int32>(-123456));
        Variant vI64(static_cast<int64>(-9007199254740993LL));
        CHECK(vI8.isInt() && vI8.is<int8>() && vI8.get<int8>() == -12);
        CHECK(vI16.isInt() && vI16.is<int16>() && vI16.get<int16>() == -1234);
        CHECK(vI32.isInt() && vI32.is<int32>() && vI32.get<int32>() == -123456);
        CHECK(vI64.isInt() && vI64.is<int64>() && vI64.get<int64>() == static_cast<int64>(-9007199254740993LL));

        // 4. Unsigned integer types: uint8, uint16, uint32, uint64
        Variant vU8(static_cast<uint8>(200u));
        Variant vU16(static_cast<uint16>(60000u));
        Variant vU32(static_cast<uint32>(4000000000u));
        Variant vU64(static_cast<uint64>(18000000000000000000ULL));
        CHECK(vU8.isUInt() && vU8.is<uint8>() && vU8.get<uint8>() == 200u);
        CHECK(vU16.isUInt() && vU16.is<uint16>() && vU16.get<uint16>() == 60000u);
        CHECK(vU32.isUInt() && vU32.is<uint32>() && vU32.get<uint32>() == 4000000000u);
        CHECK(vU64.isUInt() && vU64.is<uint64>() && vU64.get<uint64>() == 18000000000000000000ULL);

        // 5. Floating-point types: float and double
        Variant vFloat(2.5f);
        Variant vDouble(3.14159265358979);
        CHECK(vFloat.isDouble() && vFloat.is<float>() && vFloat.get<float>() == 2.5f);
        CHECK(vDouble.isDouble() && vDouble.is<double>() && vDouble.get<double>() == 3.14159265358979);

        // 6. Text types: String, String&&, StringView, const char*, std adapters without forbidden type names
        String sCopy("KiteString");
        Variant vStrCopy(sCopy);
        String sMove("MovedKiteString");
        Variant vStrMove(std::move(sMove));
        Variant vStrView(StringView("KiteView"));
        Variant vCStr("CStringLiteral");

        const auto stdStr = String("StdString").toStdString();
        Variant vStdStrCopy(stdStr);
        Variant vStdStrMove(String("StdStringMoved").toStdString());
        Variant vStdView(StringView("StdStringView").toStdStringView());

        CHECK(vStrCopy.isString() && vStrCopy.is<String>() && vStrCopy.get<String>() == "KiteString");
        CHECK(vStrMove.isString() && vStrMove.get<String>() == "MovedKiteString");
        CHECK(vStrView.isString() && vStrView.get<String>() == "KiteView");
        CHECK(vCStr.isString() && vCStr.get<String>() == "CStringLiteral");
        CHECK(vStdStrCopy.isString() && vStdStrCopy.get<String>() == "StdString");
        CHECK(vStdStrMove.isString() && vStdStrMove.get<String>() == "StdStringMoved");
        CHECK(vStdView.isString() && vStdView.get<String>() == "StdStringView");

        // 7. Binarne: ByteArray, ByteArray&&, ByteArrayView
        ByteArray baCopy{0x01, 0x02, 0x03};
        Variant vBaCopy(baCopy);
        ByteArray baMove{0x0A, 0x0B};
        Variant vBaMove(std::move(baMove));
        Variant vBaView(ByteArrayView("RAW_VIEW"));

        CHECK(vBaCopy.isByteArray() && vBaCopy.is<ByteArray>() && vBaCopy.get<ByteArray>() == baCopy);
        CHECK(vBaMove.isByteArray() && vBaMove.get<ByteArray>() == (ByteArray{0x0A, 0x0B}));
        CHECK(vBaView.isByteArray() && vBaView.get<ByteArray>() == ByteArray("RAW_VIEW"));

        // 8. Kopiowanie, przypisanie, clear(), storage(), operatory == oraz !=
        Variant copied = vStrCopy;
        CHECK(copied == vStrCopy);
        CHECK(!(copied != vStrCopy));
        CHECK(copied != vI32);
        CHECK(Variant(1) != Variant(1u));
        CHECK(Variant() == Variant(nullptr));

        copied.clear();
        CHECK(copied.isEmpty());
        CHECK(copied.isNull());
        CHECK(copied == empty);

        const auto& rawStorage = vI32.storage();
        CHECK(rawStorage.index() == vI32.typeIndex());

        // 9. Overflows and mismatched type categories in get<T>()
        auto throwsException = [](auto&& fn) -> bool
        {
            try
            {
                (void)fn();
                return false;
            }
            catch (const std::exception&)
            {
                return true;
            }
        };

        CHECK(throwsException([] { return Variant(static_cast<int64>(128)).get<int8>(); }));
        CHECK(throwsException([] { return Variant(static_cast<int64>(-129)).get<int8>(); }));
        CHECK(throwsException([] { return Variant(static_cast<uint64>(256)).get<uint8>(); }));
        volatile double tooBigFloat = 1e50;
        volatile double tooSmallFloat = -1e50;
        CHECK(throwsException([&] { return Variant(static_cast<double>(tooBigFloat)).get<float>(); }));
        CHECK(throwsException([&] { return Variant(static_cast<double>(tooSmallFloat)).get<float>(); }));
        CHECK(throwsException([] { return Variant(-1).get<unsigned int>(); }));
        CHECK(throwsException([] { return Variant().get<int>(); }));
        CHECK(throwsException([] { return Variant("txt").get<double>(); }));
        CHECK(throwsException([] { return Variant("txt").get<ByteArray>(); }));
        CHECK(throwsException([] { return Variant(1).get<bool>(); }));

        return 0;
    }
} // namespace
namespace
{
    int testConversionsCanConvertAndValue()
    {
        bool ok = false;

        // 1. toBool() for every type and edge cases
        CHECK(!Variant().toBool());
        CHECK(Variant(true).toBool());
        CHECK(!Variant(false).toBool());
        CHECK(Variant(1).toBool());
        CHECK(Variant(-99).toBool());
        CHECK(!Variant(0).toBool());
        CHECK(Variant(1u).toBool());
        CHECK(!Variant(0u).toBool());
        CHECK(Variant(0.25).toBool());
        CHECK(!Variant(0.0).toBool());
        CHECK(!Variant(-0.0).toBool());
        CHECK(!Variant(std::numeric_limits<double>::quiet_NaN()).toBool());

        CHECK(!Variant("").toBool());
        CHECK(!Variant("   ").toBool());
        CHECK(!Variant("0").toBool());
        CHECK(!Variant("false").toBool());
        CHECK(!Variant("  FALSE  ").toBool());
        CHECK(Variant("1").toBool());
        CHECK(Variant("true").toBool());
        CHECK(Variant("yes").toBool());

        CHECK(!Variant(ByteArray()).toBool());
        CHECK(!Variant(ByteArray("0")).toBool());
        CHECK(!Variant(ByteArray("False")).toBool());
        CHECK(Variant(ByteArray("1")).toBool());
        CHECK(Variant(ByteArray("payload")).toBool());

        // 2. toLongLong() for all types and edge cases
        CHECK(Variant().toLongLong(&ok) == 0 && !ok);
        CHECK(Variant(true).toLongLong(&ok) == 1 && ok);
        CHECK(Variant(false).toLongLong(&ok) == 0 && ok);
        CHECK(Variant(static_cast<int64>(-9876543210LL)).toLongLong(&ok) == -9876543210LL && ok);
        CHECK(Variant(static_cast<uint64>(42u)).toLongLong(&ok) == 42 && ok);
        CHECK(Variant(std::numeric_limits<uint64>::max()).toLongLong(&ok) == 0 && !ok);

        CHECK(Variant(42.9).toLongLong(&ok) == 42 && ok);
        CHECK(Variant(-19.9).toLongLong(&ok) == -19 && ok);
        CHECK(Variant(std::numeric_limits<double>::quiet_NaN()).toLongLong(&ok) == 0 && !ok);
        CHECK(Variant(std::numeric_limits<double>::infinity()).toLongLong(&ok) == 0 && !ok);
        CHECK(Variant(-std::numeric_limits<double>::infinity()).toLongLong(&ok) == 0 && !ok);
        CHECK(Variant(1e30).toLongLong(&ok) == 0 && !ok);
        CHECK(Variant(-1e30).toLongLong(&ok) == 0 && !ok);

        CHECK(Variant(" -1234567890123 ").toLongLong(&ok) == -1234567890123LL && ok);
        CHECK(Variant("not_a_number").toLongLong(&ok) == 0 && !ok);
        CHECK(Variant("").toLongLong(&ok) == 0 && !ok);

        CHECK(Variant(ByteArray("9876543210")).toLongLong(&ok) == 9876543210LL && ok);
        CHECK(Variant(ByteArray("bad_bytes")).toLongLong(&ok) == 0 && !ok);

        // 3. toULongLong() for all types and edge cases
        CHECK(Variant().toULongLong(&ok) == 0u && !ok);
        CHECK(Variant(true).toULongLong(&ok) == 1u && ok);
        CHECK(Variant(false).toULongLong(&ok) == 0u && ok);
        CHECK(Variant(std::numeric_limits<uint64>::max()).toULongLong(&ok) == std::numeric_limits<uint64>::max() && ok);
        CHECK(Variant(100).toULongLong(&ok) == 100u && ok);
        CHECK(Variant(-1).toULongLong(&ok) == 0u && !ok);

        CHECK(Variant(123.7).toULongLong(&ok) == 123u && ok);
        CHECK(Variant(-0.5).toULongLong(&ok) == 0u && !ok);
        CHECK(Variant(std::numeric_limits<double>::quiet_NaN()).toULongLong(&ok) == 0u && !ok);
        CHECK(Variant(std::numeric_limits<double>::infinity()).toULongLong(&ok) == 0u && !ok);
        CHECK(Variant(1e30).toULongLong(&ok) == 0u && !ok);

        CHECK(Variant("18446744073709551615").toULongLong(&ok) == std::numeric_limits<uint64>::max() && ok);
        CHECK(Variant("-5").toULongLong(&ok) == 0u && !ok);
        CHECK(Variant("invalid").toULongLong(&ok) == 0u && !ok);

        CHECK(Variant(ByteArray("54321")).toULongLong(&ok) == 54321u && ok);
        CHECK(Variant(ByteArray("-10")).toULongLong(&ok) == 0u && !ok);
        CHECK(Variant(ByteArray("invalid")).toULongLong(&ok) == 0u && !ok);

        // 4. toInt() and toUInt() with overflows and ok == nullptr
        CHECK(Variant(std::numeric_limits<int>::lowest()).toInt(&ok) == std::numeric_limits<int>::lowest() && ok);
        CHECK(Variant(std::numeric_limits<int>::max()).toInt(&ok) == std::numeric_limits<int>::max() && ok);
        CHECK(Variant(static_cast<int64>(2147483648LL)).toInt(&ok) == 0 && !ok);
        CHECK(Variant(static_cast<int64>(-2147483649LL)).toInt(&ok) == 0 && !ok);
        CHECK(Variant("bad").toInt() == 0);

        CHECK(Variant(std::numeric_limits<unsigned int>::max()).toUInt(&ok) == std::numeric_limits<unsigned int>::max() && ok);
        CHECK(Variant(static_cast<uint64>(4294967296ULL)).toUInt(&ok) == 0u && !ok);
        CHECK(Variant(-5).toUInt(&ok) == 0u && !ok);
        CHECK(Variant("bad").toUInt() == 0u);

        // 5. toDouble() for all types
        CHECK(Variant().toDouble(&ok) == 0.0 && !ok);
        CHECK(Variant(true).toDouble(&ok) == 1.0 && ok);
        CHECK(Variant(false).toDouble(&ok) == 0.0 && ok);
        CHECK(Variant(-50).toDouble(&ok) == -50.0 && ok);
        CHECK(Variant(50u).toDouble(&ok) == 50.0 && ok);
        CHECK(Variant(6.25).toDouble(&ok) == 6.25 && ok);
        CHECK(Variant("-12.5").toDouble(&ok) == -12.5 && ok);
        CHECK(Variant("not_double").toDouble(&ok) == 0.0 && !ok);
        CHECK(Variant(ByteArray("2.5")).toDouble(&ok) == 2.5 && ok);
        CHECK(Variant(ByteArray("not_double")).toDouble(&ok) == 0.0 && !ok);

        // 6. toString(), toByteArray(), toStdString()
        CHECK(Variant().toString().isEmpty());
        CHECK(Variant(true).toString() == "true");
        CHECK(Variant(false).toString() == "false");
        CHECK(Variant(-123).toString() == "-123");
        CHECK(Variant(456u).toString() == "456");
        CHECK(Variant(3.25).toString() == "3.25");
        CHECK(Variant("abc").toString() == "abc");
        CHECK(Variant(ByteArray("xyz")).toString() == "xyz");

        CHECK(Variant(ByteArray("raw")).toByteArray() == ByteArray("raw"));
        CHECK(Variant(789).toByteArray() == ByteArray("789"));
        CHECK(Variant().toByteArray().isEmpty());
        CHECK(Variant("std_check").toStdString() == "std_check");

        // 7. canConvert<T>() for all type categories
        CHECK(!Variant().canConvert<bool>());
        CHECK(!Variant().canConvert<int>());
        CHECK(!Variant().canConvert<unsigned int>());
        CHECK(!Variant().canConvert<double>());
        CHECK(!Variant().canConvert<String>());
        CHECK(!Variant().canConvert<ByteArray>());
        CHECK(!Variant().canConvert<void*>());

        CHECK(Variant("anything").canConvert<bool>());
        CHECK(Variant(123).canConvert<String>());
        CHECK(Variant(123).canConvert<ByteArray>());
        CHECK(!Variant(123).canConvert<void*>());

        CHECK(Variant(127).canConvert<int8>());
        CHECK(!Variant(128).canConvert<int8>());
        CHECK(!Variant(-129).canConvert<int8>());
        CHECK(Variant("42").canConvert<int>());
        CHECK(!Variant("abc").canConvert<int>());

        CHECK(Variant(255).canConvert<uint8>());
        CHECK(!Variant(256).canConvert<uint8>());
        CHECK(!Variant(-1).canConvert<uint8>());
        CHECK(Variant("42").canConvert<unsigned int>());
        CHECK(!Variant("-42").canConvert<unsigned int>());

        CHECK(Variant("3.14").canConvert<double>());
        CHECK(Variant("3.14").canConvert<float>());
        CHECK(!Variant("not_a_number").canConvert<double>());

        // 8. Templated value<T>() for built-in types and else -> get<T>() branch
        CHECK(Variant(1).value<bool>() == true);
        CHECK(Variant("77").value<int>() == 77);
        CHECK(Variant("88").value<unsigned int>() == 88u);
        CHECK(Variant("9000000000").value<int64>() == static_cast<int64>(9000000000LL));
        CHECK(Variant("9000000000").value<long long>() == 9000000000LL);
        CHECK(Variant("18000000000").value<uint64>() == static_cast<uint64>(18000000000ULL));
        CHECK(Variant("18000000000").value<unsigned long long>() == 18000000000ULL);
        CHECK(Variant("2.5").value<double>() == 2.5);
        CHECK(Variant("2.5").value<float>() == 2.5f);
        CHECK(Variant(55).value<String>() == "55");
        CHECK(Variant(55).value<ByteArray>() == ByteArray("55"));
        CHECK(Variant(static_cast<int16>(320)).value<int16>() == 320);

        // 9. typeName(), fromValue(), and conversions toDate(), toTime(), toDateTime(), toUrl(), toUuid()
        CHECK(std::strcmp(Variant().typeName(), "null") == 0);
        CHECK(std::strcmp(Variant(true).typeName(), "bool") == 0);
        CHECK(std::strcmp(Variant(-42).typeName(), "qlonglong") == 0);
        CHECK(std::strcmp(Variant(42u).typeName(), "qulonglong") == 0);
        CHECK(std::strcmp(Variant(3.5).typeName(), "double") == 0);
        CHECK(std::strcmp(Variant("text").typeName(), "String") == 0);
        CHECK(std::strcmp(Variant(ByteArray("bin")).typeName(), "ByteArray") == 0);

        const Variant fvInt = Variant::fromValue(1234);
        CHECK(fvInt.isInt() && fvInt.toInt() == 1234);
        const Variant fvCopy = Variant::fromValue(fvInt);
        CHECK(fvCopy == fvInt);
        const Variant fvMoved = Variant::fromValue(Variant("moved_val"));
        CHECK(fvMoved.isString() && fvMoved.toString() == "moved_val");

        const Date d(2026, 12, 10);
        const Variant vDate = Variant::fromValue(d);
        CHECK(vDate.canConvert<Date>());
        CHECK(vDate.toDate() == d);
        CHECK(vDate.value<Date>() == d);
        CHECK(Variant("2026-12-10").toDate() == d);
        CHECK(!Variant("not-a-date").toDate().isValid());
        CHECK(!Variant().toDate().isValid());

        const Time t(4, 45, 30);
        const Variant vTime = Variant::fromValue(t);
        CHECK(vTime.canConvert<Time>());
        CHECK(vTime.toTime() == t);
        CHECK(vTime.value<Time>() == t);
        CHECK(Variant("04:45:30").toTime() == t);
        CHECK(!Variant("not-a-time").toTime().isValid());
        CHECK(!Variant().toTime().isValid());

        const DateTime dt(d, t, TimeSpec::UTC);
        const Variant vDt = Variant::fromValue(dt);
        CHECK(vDt.canConvert<DateTime>());
        CHECK(vDt.toDateTime() == dt);
        CHECK(vDt.value<DateTime>() == dt);
        CHECK(vDt.toDate() == d);
        CHECK(vDt.toTime() == t);
        CHECK(!Variant("invalid-datetime").toDateTime().isValid());

        const Url u("https://example.org");
        const Variant vUrl = Variant::fromValue(u);
        CHECK(vUrl.canConvert<Url>());
        CHECK(vUrl.toUrl() == u);
        CHECK(vUrl.value<Url>() == u);
        CHECK(!Variant().toUrl().isValid());

        const Uuid id = Uuid::fromString("550e8400-e29b-41d4-a716-446655440000");
        const Variant vUuid = Variant::fromValue(id);
        CHECK(vUuid.canConvert<Uuid>());
        CHECK(vUuid.toUuid() == id);
        CHECK(vUuid.value<Uuid>() == id);
        CHECK(Variant("{550e8400-e29b-41d4-a716-446655440000}").toUuid() == id);

        const auto rawBytes = id.toByteArray();
        const Variant vUuidBytes = Variant::fromValue(rawBytes);
        CHECK(vUuidBytes.toUuid() == id);
        CHECK(Variant("not-a-uuid").toUuid().isNull());
        CHECK(!Variant("not-a-uuid").canConvert<Uuid>());

        return 0;
    }
} // namespace

int main()
{
    int rc = testConstructorsAndPredicates();
    if (rc != 0)
        return rc;

    rc = testConversionsCanConvertAndValue();
    if (rc != 0)
        return rc;

    return 0;
}
