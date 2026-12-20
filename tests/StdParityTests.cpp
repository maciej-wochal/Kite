#include <Kite/Core.h>
#include <Kite/Json.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iterator>
#include <map>
#include <new>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>



using namespace Kite;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "StdParityTest failed at line" << __LINE__ << ":" << #condition;                            \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

namespace
{
    std::string stdRoundTripString(std::string_view input)
    {
        return std::string(input) + "_std";
    }

    String cuteAcceptStringView(StringView input)
    {
        return String(input) + "_cute";
    }

    std::vector<int> stdTransformVector(std::span<const int> input)
    {
        std::vector<int> out;
        out.reserve(input.size());
        for (int v : input)
            out.push_back(v * 2);
        return out;
    }

    List<int> cuteAcceptList(const List<int>& items)
    {
        List<int> out = items;
        out.append(99);
        return out;
    }

    std::map<std::string, int> stdTransformMap(const std::map<std::string, int>& m)
    {
        std::map<std::string, int> copy = m;
        copy["added"] = 42;
        return copy;
    }

    std::unordered_map<std::string, int> stdTransformUnorderedMap(const std::unordered_map<std::string, int>& m)
    {
        std::unordered_map<std::string, int> copy = m;
        copy["hash_added"] = 77;
        return copy;
    }

    std::vector<std::uint8_t> stdTransformBytes(std::span<const std::byte> data)
    {
        std::vector<std::uint8_t> out;
        out.reserve(data.size());
        for (std::byte b : data)
            out.push_back(static_cast<std::uint8_t>(std::to_integer<unsigned int>(b) ^ 0xFFu));
        return out;
    }

    String cuteAcceptByteArrayView(ByteArrayView view)
    {
        return ByteArray(view).toHex();
    }

    std::array<std::uint8_t, 16> stdEchoUuidBytes(std::span<const std::uint8_t, 16> raw)
    {
        std::array<std::uint8_t, 16> out{};
        for (std::size_t i = 0; i < 16; ++i)
            out[i] = raw[i];
        return out;
    }

    std::filesystem::path stdAppendChild(const std::filesystem::path& base, const std::string_view& child)
    {
        return base / child;
    }

    std::chrono::system_clock::time_point stdAddHour(std::chrono::system_clock::time_point tp)
    {
        return tp + std::chrono::hours(1);
    }
} // namespace

int main()
{
    // 1. String & StringView <-> std::string & std::string_view
    {
        const std::string stdSrc = "hello";
        const std::string_view stdViewSrc = stdSrc;

        String fromStdStr(stdSrc);
        String fromStdView(stdViewSrc);
        CHECK(fromStdStr == "hello");
        CHECK(fromStdView == "hello");

        String fromStdFn = stdRoundTripString(fromStdStr.toStdStringView());
        CHECK(fromStdFn == "hello_std");

        CHECK(cuteAcceptStringView(stdSrc) == "hello_cute");
        CHECK(cuteAcceptStringView(stdViewSrc) == "hello_cute");

        const std::string explicitStr = static_cast<std::string>(fromStdStr);
        const std::string_view explicitSv = static_cast<std::string_view>(fromStdStr);
        CHECK(explicitStr == "hello");
        CHECK(explicitSv == "hello");

        StringView svFromStd(stdSrc);
        std::string_view roundView = svFromStd;
        CHECK(roundView == "hello");
    }

    // 2. ByteArray & ByteArrayView <-> std::vector<uint8_t>, std::span<uint8_t>, std::span<std::byte>
    {
        const std::vector<std::uint8_t> vec = {0x10, 0x20, 0x30, 0x40};
        ByteArray ba(vec);
        CHECK(ba.size() == 4);
        CHECK(ba.toStdVector() == vec);

        ByteArray inverted(stdTransformBytes(ba.toStdByteSpan()));
        CHECK(inverted.size() == 4);
        CHECK(inverted[0] == 0xEF);
        CHECK(inverted[3] == 0xBF);

        auto mutableSpan = ba.toStdSpan();
        mutableSpan[1] = 0x99;
        CHECK(ba[1] == 0x99);

        const std::array<std::uint8_t, 2> rawArr = {0xAB, 0xCD};
        ByteArrayView viewFromSpan{std::span<const std::uint8_t>(rawArr)};
        CHECK(cuteAcceptByteArrayView(viewFromSpan) == "abcd");

        const auto byteSpan = std::as_bytes(std::span<const std::uint8_t>(rawArr));
        ByteArrayView viewFromByteSpan(byteSpan);
        CHECK(viewFromByteSpan.toStdSpan().size() == 2);
        CHECK(viewFromByteSpan.toStdByteSpan().size() == 2);

        ByteArray movedBa(std::vector<std::uint8_t>{1, 2, 3});
        CHECK(movedBa.size() == 3);
    }

    // 3. List<T> & Array<T, N> <-> std::vector<T>, std::array<T, N>, std::span<T>
    {
        std::vector<int> stdVec = {1, 2, 3, 4};
        List<int> listCopy(stdVec);
        CHECK(listCopy.toStdVector() == stdVec);

        List<int> doubled(stdTransformVector(listCopy.toStdSpan()));
        CHECK(doubled.size() == 4);
        CHECK(doubled[0] == 2);
        CHECK(doubled[3] == 8);

        List<int> extended = cuteAcceptList(stdVec);
        CHECK(extended.size() == 5);
        CHECK(extended.last() == 99);

        List<int> movedIn(std::vector<int>{7, 8, 9});
        std::vector<int> takenOut = movedIn.takeStdVector();
        CHECK(takenOut.size() == 3);
        CHECK(takenOut[2] == 9);
        CHECK(movedIn.isEmpty());

        const std::array<int, 3> stdArr = {10, 20, 30};
        const auto cuteArr = Array<int, 3>::fromStdArray(stdArr);
        CHECK(cuteArr.toStdArray() == stdArr);
        CHECK(cuteArr.toStdSpan().size() == 3);
        CHECK(cuteArr.toStdSpan()[1] == 20);
    }

    // 4. Set<T>, Map<K, V>, HashMap<K, V> <-> std::set, std::unordered_set, std::map, std::unordered_map
    {
        const std::set<int> stdOrderedSet = {3, 1, 2};
        Set<int> cuteSet(stdOrderedSet);
        CHECK(cuteSet.size() == 3);
        CHECK(cuteSet.contains(2));
        CHECK(cuteSet.toStdSet() == stdOrderedSet);

        const std::unordered_set<int> stdUnorderedSet = {10, 20};
        Set<int> cuteSetFromUnordered(stdUnorderedSet);
        CHECK(cuteSetFromUnordered.toStdUnorderedSet() == stdUnorderedSet);

        const std::map<std::string, int> stdMap = {{"a", 1}, {"b", 2}};
        Map<std::string, int> cuteMap(stdMap);
        CHECK(cuteMap.toStdMap() == stdMap);
        Map<std::string, int> updatedMap(stdTransformMap(cuteMap.toStdMap()));
        CHECK(updatedMap.size() == 3);
        CHECK(updatedMap.value("added") == 42);

        const std::unordered_map<std::string, int> stdHash = {{"k1", 11}};
        HashMap<std::string, int> cuteHash(stdHash);
        CHECK(cuteHash.toStdUnorderedMap() == stdHash);
        HashMap<std::string, int> updatedHash(stdTransformUnorderedMap(cuteHash.toStdUnorderedMap()));
        CHECK(updatedHash.size() == 2);
        CHECK(updatedHash.value("hash_added") == 77);
    }

    // 5. Variant <-> std::string, std::string_view, std::optional, std::variant
    {
        const std::string s = "variant_std";
        const std::string_view sv = "variant_sv";

        Variant v1(s);
        Variant v2(sv);
        Variant v3(std::string("moved_std"));
        CHECK(v1.isString());
        CHECK(v1.toStdString() == "variant_std");
        CHECK(v2.toStdString() == "variant_sv");
        CHECK(v3.toStdString() == "moved_std");

        std::optional<std::string> optPresent = std::string("opt_val");
        std::optional<std::string> optEmpty = std::nullopt;
        Variant vOpt(optPresent);
        Variant vNull(optEmpty);
        CHECK(vOpt.toStdString() == "opt_val");
        CHECK(vNull.isNull());
        CHECK(std::holds_alternative<String>(vOpt.storage()));
    }

    // 6. Uuid <-> std::array<uint8_t, 16> & std::span<const uint8_t, 16>
    {
        const std::array<std::uint8_t, 16> rawUuid = {
            0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0x4C, 0xDE, 0x8F, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16};
        const Uuid u(rawUuid);
        CHECK(!u.isNull());
        CHECK(u.toStdArray() == rawUuid);

        const auto echoed = stdEchoUuidBytes(u.toStdSpan());
        const Uuid u2 = Uuid::fromStdSpan(echoed);
        CHECK(u == u2);
    }

    // 7. File, Dir, FileInfo <-> std::filesystem::path
    {
        const std::filesystem::path basePath = std::filesystem::temp_directory_path();
        Dir dir(basePath);
        CHECK(dir.toStdPath() == basePath);

        const String dirStr = dir.path();
        Dir dirFromString(dirStr);
        CHECK(!dirFromString.path().isEmpty());

        const std::filesystem::path childPath = stdAppendChild(dir.toStdPath(), "kite_std_parity_probe.txt");
        File file(childPath);
        CHECK(file.toStdPath() == childPath);

        FileInfo info(childPath);
        CHECK(info.toStdPath() == childPath);
    }

    // 8. DateTime <-> std::chrono::system_clock::time_point
    {
        const DateTime dt = DateTime::fromUnixTimestamp(1700000000);
        const auto tp = dt.toTimePoint();
        const auto tpPlus1h = stdAddHour(tp);
        const DateTime dtPlus1h(tpPlus1h, DateTime::UTC);
        CHECK(dtPlus1h.toUnixTimestamp() == 1700003600);
    }

    // 9. Json <-> std::string, std::string_view, std::span, std::vector, std::map, std::ranges
    {
        static_assert(std::ranges::range<JsonArray>);
        static_assert(std::ranges::range<JsonObject>);

        const std::string sKey = "greeting";
        const std::string_view svVal = "hello_json";
        JsonValue vCopy(sKey);
        JsonValue vMove(std::string("moved_json"));
        JsonValue vView(svVal);
        CHECK(vCopy.toString() == "greeting");
        CHECK(vMove.toString() == "moved_json");
        CHECK(vView.toString() == "hello_json");

        std::vector<JsonValue> stdVals = {JsonValue(10), JsonValue(20), JsonValue(30)};
#if !(defined(__clang__) && defined(_GLIBCXX_RELEASE) && _GLIBCXX_RELEASE <= 11)
        JsonArray arrFromRange(stdVals | std::views::transform([](const JsonValue& v) { return JsonValue(v.toInt() + 1); }));
        CHECK(arrFromRange.size() == 3);
        CHECK(arrFromRange.toStdVector().size() == 3);
        CHECK(arrFromRange[1].toInt() == 21);

        int rangeSum = 0;
        for (const auto& item : arrFromRange | std::views::filter([](const JsonValue& v) { return v.toInt() > 15; }))
            rangeSum += item.toInt();
        CHECK(rangeSum == 52);
#else
        JsonArray arrFromRange(stdVals);
        CHECK(arrFromRange.size() == 3);
        CHECK(arrFromRange.toStdVector().size() == 3);
        CHECK(arrFromRange[1].toInt() == 20);
#endif

        JsonObject obj;
        obj.insert("alpha", JsonValue(1));
        obj.insert("beta", JsonValue(2));
        CHECK(obj.value(std::string_view("alpha")).toInt() == 1);
        CHECK(obj[std::string_view("beta")].toInt() == 2);
        CHECK(obj.toStdMap().size() == 2);

        const std::string jsonStr = R"({"ok":true,"nums":[1,2,3]})";
        const std::string_view jsonSv = jsonStr;
        JsonParseError err1;
        JsonDocument docFromSv = JsonDocument::fromJson(jsonSv, err1);
        CHECK(err1.error == JsonParseError::NoError);
        CHECK(docFromSv.isValid());

        const auto jsonBytes = std::as_bytes(std::span<const char>(jsonStr.data(), jsonStr.size()));
        JsonParseError err2;
        JsonDocument docFromSpan = JsonDocument::fromJson(jsonBytes, err2);
        CHECK(err2.error == JsonParseError::NoError);
        CHECK(docFromSpan["ok"].toBool());
    }

    extern int runStdParityExtendedTests();
    return runStdParityExtendedTests();
}

