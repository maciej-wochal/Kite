#include <Kite/Core.h>
#include <Kite/HttpClient.h>
#include <Kite/Json.h>
#include <Kite/Sql.h>
#include <Kite/Xml.h>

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

#if defined(__SANITIZE_ADDRESS__)
#define KITE_TEST_HAS_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define KITE_TEST_HAS_ASAN 1
#endif
#endif

namespace
{
    inline std::size_t g_heapAllocCount = 0;
    inline bool g_trackHeapAllocs = false;
} // namespace

#if !defined(KITE_TEST_HAS_ASAN)
void* operator new(std::size_t size)
{
    if (g_trackHeapAllocs)
        ++g_heapAllocCount;
    if (size == 0)
        size = 1;
    if (void* ptr = std::malloc(size))
        return ptr;
    throw std::bad_alloc();
}

void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}
#endif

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

    // 10. Sql <-> std::ranges, std::span, std::vector, std::map, std::unordered_map
    {
        static_assert(std::ranges::forward_range<SqlQuery>);
        static_assert(std::ranges::input_range<SqlSelectBuilder<SqlRecord, void>>);

        struct AuditItem
        {
            int id = 0;
            String name;
            static AuditItem fromSql(const SqlRecord& r)
            {
                return AuditItem{r["id"].toInt(), r["name"].toString()};
            }
        };

        struct AuditPatch {};
        struct AuditTable : SqlTableBase<AuditTable, SqlRecord, AuditPatch>
        {
            AuditTable() : SqlTableBase("audit_items") {}
            SqlColumn<int> id{"id", "audit_items"};
            SqlColumn<String> name{"name", "audit_items"};
        } table;

#ifdef KITE_ENABLE_SQLITE
        CHECK(SqlDatabase::addDatabase("QSQLITE", "std_parity_sql_conn", DatabaseName{":memory:"}));
        auto db = SqlDatabase::database("std_parity_sql_conn");
        CHECK(db.isOpen());
        CHECK(db.exec("CREATE TABLE audit_items (id INTEGER PRIMARY KEY, name TEXT)"));
        CHECK(db.exec("INSERT INTO audit_items (id, name) VALUES (1, 'one'), (2, 'two'), (3, 'three'), (4, 'four')"));

        SqlQuery q = db.select("SELECT id, name FROM audit_items ORDER BY id");
        int idSum = 0;
#if !(defined(__clang__) && defined(_GLIBCXX_RELEASE) && _GLIBCXX_RELEASE <= 11)
        for (const auto& row : q | std::views::take(3))
            idSum += row["id"].toInt();
#else
        int taken = 0;
        for (const auto& row : q)
        {
            idSum += row["id"].toInt();
            if (++taken == 3)
                break;
        }
#endif
        CHECK(idSum == 6);

        const auto firstRec = *q.begin();
        CHECK(firstRec.toStdMap().at("name").toString() == "one");
        CHECK(firstRec.toStdUnorderedMap().at("id").toInt() == 1);

        const std::vector<int> filterIds = {2, 4};
        SqlQuery qIn(db);
        qIn << "SELECT id, name FROM audit_items WHERE id IN " << filterIds << " ORDER BY id";
        const auto vecRows = qIn.toStdVector<AuditItem>();
        CHECK(vecRows.size() == 2);
        CHECK(vecRows[0].name == "two");
        CHECK(vecRows[1].name == "four");

        const std::set<int> targetSet = {1, 3, 4};
        auto sel = db(table).select(table.id, table.name).where(table.id.in(targetSet)).orderBy(table.id.asc());
        const auto builderVec = sel.toStdVector();
        CHECK(builderVec.size() == 3);

        int rangeCount = 0;
#if !(defined(__clang__) && defined(_GLIBCXX_RELEASE) && _GLIBCXX_RELEASE <= 11)
        for (const auto& rec : sel | std::views::filter([](const SqlRecord& r) { return r["id"].toInt() >= 3; }))
        {
            (void)rec;
            ++rangeCount;
        }
#else
        for (const auto& rec : sel)
        {
            if (rec["id"].toInt() >= 3)
                ++rangeCount;
        }
#endif
        CHECK(rangeCount == 2);

        SqlDatabase::removeDatabase("std_parity_sql_conn");
#endif
    }

    // 11. HttpClient & Url <-> std::string, std::string_view, std::span, std::map, std::unordered_map
    {
        const std::string stdUrlStr = "https://example.com";
        const std::string_view stdUrlSv = stdUrlStr;
        Url u1(stdUrlStr);
        Url u2(stdUrlSv);
        CHECK(u1.isValid());
        CHECK(u1 == u2);
        CHECK(u1.host() == "example.com");

        const std::string bodyStr = R"({"hello":"world"})";
        const std::string_view bodySv = bodyStr;
        Body b1(bodyStr);
        Body b2(bodySv);
        CHECK(b1.value == b2.value);

        const std::vector<std::uint8_t> binVec = {0x01, 0x02, 0x03};
        Body bVec{binVec};
        Body bSpan{std::span<const std::uint8_t>(binVec)};
        Body bByteSpan{std::as_bytes(std::span<const std::uint8_t>(binVec))};
        CHECK(bVec.value.size() == 3);
        CHECK(bSpan.value == bVec.value);
        CHECK(bByteSpan.value == bVec.value);

        const std::map<std::string, std::string> stdHeaders = {{"X-Test", "123"}, {"Accept", "application/json"}};
        const std::unordered_map<std::string, std::string> stdParams = {{"q", "cute"}};
        Header hdr(stdHeaders);
        Parameters params(stdParams);
        Payload payload(stdHeaders);
        Cookies cookies(stdParams);
        CHECK(hdr.values.size() == 2);
        CHECK(params.values.size() == 1);
        CHECK(payload.values.size() == 2);
        CHECK(cookies.values.size() == 1);

        HttpSession session;
        session.setBaseUrl(std::string_view("https://example.com"));
        session.setHeader(std::string_view("X-Custom"), std::string("abc"));
        session.setCookie(std::string("sid"), std::string_view("xyz"));

        ClientResponse resp;
        resp.body = ByteArray("payload_bytes");
        resp.text = "payload_bytes";
        resp.headers.emplace_back("Content-Type", "text/plain");
        CHECK(resp.bodySpan().size() == 13);
        CHECK(resp.textView() == "payload_bytes");
        CHECK(resp.headersStdMap().at("Content-Type") == "text/plain");
    }

    // 12. Thread & Channel <-> std::ranges, std::chrono::duration, std::vector, std::span
    {
        static_assert(std::ranges::input_range<Channel<int>>);

        Channel<int> ch(16);
        const std::vector<int> inputBatch = {10, 20, 30, 40};
        CHECK(ch.sendAll(inputBatch) == 4);

        auto drained = ch.drainStdVector();
        CHECK(drained == inputBatch);
        CHECK(ch.isEmpty());

        CHECK(ch.send(1, std::chrono::milliseconds(50)));
        CHECK(ch.send(2, std::chrono::milliseconds(50)));
        CHECK(ch.send(3, std::chrono::milliseconds(50)));
        ch.close();

        int chSum = 0;
#if !(defined(__clang__) && defined(_GLIBCXX_RELEASE) && _GLIBCXX_RELEASE <= 11)
        for (int v : ch | std::views::take(3))
            chSum += v;
#else
        int chTaken = 0;
        for (int v : ch)
        {
            chSum += v;
            if (++chTaken == 3)
                break;
        }
#endif
        CHECK(chSum == 6);

        auto fut = Async([]() { return 123; });
        CHECK(fut.waitFor(std::chrono::milliseconds(500)));
        const auto optVal = fut.get(std::chrono::milliseconds(500));
        CHECK(optVal.has_value() && *optVal == 123);

        AtomicInt ticks{0};
        auto worker = Thread::loop(
            [&ticks]() -> bool
            {
                return ticks.fetch_add(1) < 1;
            },
            std::chrono::milliseconds(5)
        );
        worker->wait();
        CHECK(ticks.load() >= 2);
    }

    // 13. Transparent Lookup in Map, HashMap, and JsonObject + hash consistency and zero heap allocations
    {
        static_assert(requires { typename Map<String, int>::key_compare::is_transparent; });
        static_assert(requires { typename HashMap<String, int>::hasher::is_transparent; });
        static_assert(requires { typename HashMap<String, int>::key_equal::is_transparent; });
        static_assert(std::is_same_v<Map<std::string, int>::key_compare, std::less<std::string>>);

        const std::string longStdKey(96, 'k');
        const std::string_view longStdSv(longStdKey);
        const String longKiteStr(longStdKey);
        const StringView longKiteSv = longKiteStr.view();
        const char* longCStr = longStdKey.c_str();

        // 1) Verify 100% hash value parity across all text types
        const std::size_t expectedHash = std::hash<std::string_view>{}(longStdSv);
        CHECK(std::hash<String>{}(longKiteStr) == expectedHash);
        CHECK(std::hash<StringView>{}(longKiteSv) == expectedHash);
        CHECK(std::hash<std::string>{}(longStdKey) == expectedHash);

        Kite::Detail::TransparentHash<String> tHash;
        CHECK(tHash(longKiteStr) == expectedHash);
        CHECK(tHash(longKiteSv) == expectedHash);
        CHECK(tHash(longStdKey) == expectedHash);
        CHECK(tHash(longStdSv) == expectedHash);
        CHECK(tHash(longCStr) == expectedHash);

        // 2) Kite::Map<String, int> — lookup, count, read, and erase without heap allocations
        Map<String, int> orderedMap;
        orderedMap.insert(longKiteStr, 42);
        orderedMap.insert(String("other_key_for_tree_lookup"), 99);

        g_heapAllocCount = 0;
        g_trackHeapAllocs = true;

        CHECK(orderedMap.contains(longKiteSv));
        CHECK(orderedMap.contains(longStdSv));
        CHECK(orderedMap.contains(longStdKey));
        CHECK(orderedMap.contains(longCStr));
        CHECK(orderedMap.count(longStdSv) == 1);
        CHECK(orderedMap.value(longStdSv) == 42);
        CHECK(orderedMap.find(longStdSv) != orderedMap.end());
        const auto& constOrderedMap = orderedMap;
        CHECK(constOrderedMap.find(longKiteSv) != constOrderedMap.end());
        CHECK(orderedMap.erase(longStdSv) == 1);
        CHECK(!orderedMap.contains(longKiteSv));

        g_trackHeapAllocs = false;
        CHECK(g_heapAllocCount == 0);

        // 3) Kite::HashMap<String, int> — lookup, count, read, and erase without heap allocations
        HashMap<String, int> hashMap;
        hashMap.insert(longKiteStr, 777);
        hashMap.insert(String("another_long_key_in_hash_map_bucket"), 888);

        g_heapAllocCount = 0;
        g_trackHeapAllocs = true;

        CHECK(hashMap.contains(longKiteSv));
        CHECK(hashMap.contains(longStdSv));
        CHECK(hashMap.contains(longStdKey));
        CHECK(hashMap.contains(longCStr));
        CHECK(hashMap.count(longStdSv) == 1);
        CHECK(hashMap.value(longStdSv) == 777);
        CHECK(hashMap.find(longStdSv) != hashMap.end());
        const auto& constHashMap = hashMap;
        CHECK(constHashMap.find(longKiteSv) != constHashMap.end());
        CHECK(hashMap.erase(longStdSv) == 1);
        CHECK(!hashMap.contains(longKiteSv));

        g_trackHeapAllocs = false;
        CHECK(g_heapAllocCount == 0);

        // 4) JsonObject — contains(), value(), operator[], remove(), and take() without heap allocations
        JsonObject jsonObj;
        jsonObj.insert(longKiteStr, JsonValue(12345));
        jsonObj.insert(String("secondary_json_field_key"), JsonValue(54321));
        (void)jsonObj.value("warmup_static_undef");

        g_heapAllocCount = 0;
        g_trackHeapAllocs = true;

        CHECK(jsonObj.contains(longKiteSv));
        CHECK(jsonObj.contains(longStdSv));
        CHECK(jsonObj.value(longStdSv).toInt() == 12345);
        const auto& constJsonObj = jsonObj;
        CHECK(constJsonObj[longStdSv].toInt() == 12345);
        jsonObj.remove(StringView("secondary_json_field_key"));
        CHECK(!jsonObj.contains(StringView("secondary_json_field_key")));

        g_trackHeapAllocs = false;
        CHECK(g_heapAllocCount == 0);

        const JsonValue taken = jsonObj.take(longStdSv);
        CHECK(taken.toInt() == 12345);
        CHECK(!jsonObj.contains(longStdSv));
        CHECK(jsonObj.isEmpty());

        // 5) Direct char[N] string literals (outside SSO, 96 chars) in Map, HashMap, and JsonObject — 0 heap allocations
        static constexpr char kLongLiteral[] =
            "literal_key_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_0123456789_end!";
        static_assert(sizeof(kLongLiteral) > 64);

        CHECK(tHash(kLongLiteral) == std::hash<std::string_view>{}(kLongLiteral));

        Map<String, int> literalMap;
        literalMap.insert(String(kLongLiteral), 101);
        literalMap.insert(String("literal_map_second_long_key_outside_sso_buffer_1234567890"), 202);

        HashMap<String, int> literalHashMap;
        literalHashMap.insert(String(kLongLiteral), 303);
        literalHashMap.insert(String("literal_hashmap_second_long_key_outside_sso_buffer_123456"), 404);

        JsonObject literalJson;
        literalJson.insert(String(kLongLiteral), JsonValue(505));
        literalJson.insert(String("literal_json_second_long_key_outside_sso_buffer_123456789"), JsonValue(606));

        g_heapAllocCount = 0;
        g_trackHeapAllocs = true;

        CHECK(literalMap.contains(kLongLiteral));
        CHECK(literalMap.count(kLongLiteral) == 1);
        CHECK(literalMap.value(kLongLiteral) == 101);
        CHECK(literalMap.find(kLongLiteral) != literalMap.end());
        CHECK(literalMap.take(kLongLiteral) == 101);
        CHECK(literalMap.remove("literal_map_second_long_key_outside_sso_buffer_1234567890"));
        CHECK(literalMap.isEmpty());

        CHECK(literalHashMap.contains(kLongLiteral));
        CHECK(literalHashMap.count(kLongLiteral) == 1);
        CHECK(literalHashMap.value(kLongLiteral) == 303);
        CHECK(literalHashMap.find(kLongLiteral) != literalHashMap.end());
        CHECK(literalHashMap.take(kLongLiteral) == 303);
        CHECK(literalHashMap.erase("literal_hashmap_second_long_key_outside_sso_buffer_123456") == 1);
        CHECK(literalHashMap.isEmpty());

        const auto& constLiteralJson = literalJson;
        CHECK(literalJson.contains(kLongLiteral));
        CHECK(literalJson.value(kLongLiteral).toInt() == 505);
        CHECK(constLiteralJson[kLongLiteral].toInt() == 505);
        literalJson.remove("literal_json_second_long_key_outside_sso_buffer_123456789");
        CHECK(!literalJson.contains("literal_json_second_long_key_outside_sso_buffer_123456789"));

        g_trackHeapAllocs = false;
        CHECK(g_heapAllocCount == 0);

        CHECK(literalJson.take(kLongLiteral).toInt() == 505);
        CHECK(literalJson.isEmpty());

        // 6) Edge cases: empty string literal "", empty view, and nullptr in TextViewExtractor
        const char* nullCStr = nullptr;
        const std::size_t emptyHash = std::hash<std::string_view>{}(std::string_view{});
        CHECK(tHash("") == emptyHash);
        CHECK(tHash(nullCStr) == emptyHash);
        CHECK(tHash(StringView{}) == emptyHash);

        Map<String, int> emptyKeyMap;
        emptyKeyMap.insert(String(), 7);

        HashMap<String, int> emptyKeyHashMap;
        emptyKeyHashMap.insert(String(), 8);

        JsonObject emptyKeyJson;
        emptyKeyJson.insert(String(), JsonValue(9));

        g_heapAllocCount = 0;
        g_trackHeapAllocs = true;

        CHECK(emptyKeyMap.contains(""));
        CHECK(emptyKeyMap.contains(nullCStr));
        CHECK(emptyKeyMap.value(nullCStr) == 7);
        CHECK(emptyKeyMap.take("") == 7);
        CHECK(!emptyKeyMap.contains(nullCStr));

        CHECK(emptyKeyHashMap.contains(""));
        CHECK(emptyKeyHashMap.contains(nullCStr));
        CHECK(emptyKeyHashMap.value(nullCStr) == 8);
        CHECK(emptyKeyHashMap.erase("") == 1);
        CHECK(!emptyKeyHashMap.contains(nullCStr));

        const auto& constEmptyKeyJson = emptyKeyJson;
        CHECK(emptyKeyJson.contains(""));
        CHECK(emptyKeyJson.contains(nullCStr));
        CHECK(constEmptyKeyJson[nullCStr].toInt() == 9);

        g_trackHeapAllocs = false;
        CHECK(g_heapAllocCount == 0);

        CHECK(emptyKeyJson.take("").toInt() == 9);
        CHECK(!emptyKeyJson.contains(nullCStr));
    }

    // FlatHashMap: open-addressing, transparent StringView lookup, backward-shift erase, conversions
    {
        FlatHashMap<String, int> flat = {{"alfa", 1}, {"beta", 2}};
        flat.insert("gamma", 3);
        flat["delta"] = 4;
        CHECK(flat.size() == 4);
        CHECK(flat.contains(StringView("beta")));
        CHECK(flat.value(StringView("gamma")) == 3);
        CHECK(flat.value(StringView("missing"), -1) == -1);
        CHECK(flat.at("delta") == 4);

        for (int i = 0; i < 64; ++i)
            flat.insert("key_" + String::number(i), i * 10);
        CHECK(flat.size() == 68);
        CHECK(flat.value(StringView("key_42")) == 420);

        CHECK(flat.remove(StringView("beta")));
        CHECK(!flat.contains("beta"));
        CHECK(flat.take(StringView("gamma")) == 3);
        CHECK(!flat.contains("gamma"));
        CHECK(flat.size() == 66);

        const Map<String, int> ordered = flat.toMap();
        const HashMap<String, int> nodeMap = flat.toHashMap();
        CHECK(ordered.size() == flat.size());
        CHECK(nodeMap.size() == flat.size());
        CHECK(ordered.value("key_42") == 420);
        CHECK(nodeMap.value("key_42") == 420);
        CHECK(ordered.toFlatHashMap() == flat);
        CHECK(nodeMap.toFlatHashMap() == flat);
        CHECK(ordered.toHashMap() == nodeMap);
        CHECK(nodeMap.toMap() == ordered);
    }

    // Map range queries (lowerBound, upperBound, firstNKeys, lastNKeys, takeKeysBefore, takeKeysAfter)
    {
        Map<String, int> logs = {
            {"2025-11-01_14-39-10", 1},
            {"2025-11-01_14-39-18", 2},
            {"2025-11-01_14-39-25", 3},
            {"2025-11-01_14-40-02", 4},
            {"2025-11-01_14-41-00", 5}
        };
        CHECK(logs.firstNKeys(2) == List<String>({"2025-11-01_14-39-10", "2025-11-01_14-39-18"}));
        CHECK(logs.lastNKeys(2) == List<String>({"2025-11-01_14-41-00", "2025-11-01_14-40-02"}));
        CHECK(logs.takeKeysAfter(StringView("2025-11-01_14-39-18"), 2) ==
              List<String>({"2025-11-01_14-39-18", "2025-11-01_14-39-25"}));
        CHECK(logs.takeKeysAfter(StringView("2025-11-01_14-39-18"), 2, false) ==
              List<String>({"2025-11-01_14-39-25", "2025-11-01_14-40-02"}));
        CHECK(logs.takeKeysBefore(StringView("2025-11-01_14-39-25"), 2) ==
              List<String>({"2025-11-01_14-39-25", "2025-11-01_14-39-18"}));
        CHECK(logs.takeKeysBefore(StringView("2025-11-01_14-39-25"), 2, false) ==
              List<String>({"2025-11-01_14-39-18", "2025-11-01_14-39-10"}));
        CHECK(logs.lowerBound(StringView("2025-11-01_14-39-20"))->first == "2025-11-01_14-39-25");
        CHECK(logs.upperBound(StringView("2025-11-01_14-39-25"))->first == "2025-11-01_14-40-02");

        // Map::equalRange (non-const and const, including transparent StringView key and missing key)
        auto [eqFirst, eqSecond] = logs.equalRange(StringView("2025-11-01_14-39-25"));
        CHECK(eqFirst != logs.end() && eqFirst->first == "2025-11-01_14-39-25" && eqFirst->second == 3);
        CHECK(eqSecond != logs.end() && eqSecond->first == "2025-11-01_14-40-02");

        const auto& constLogs = logs;
        const auto [cEqFirst, cEqSecond] = constLogs.equalRange(StringView("2025-11-01_14-39-20"));
        CHECK(cEqFirst == cEqSecond);
        CHECK(cEqFirst != constLogs.end() && cEqFirst->first == "2025-11-01_14-39-25");

        // Map::unite
        Map<String, int> extraLogs = {
            {"2025-11-01_14-39-25", 300},
            {"2025-11-01_14-42-00", 6}
        };
        logs.unite(extraLogs);
        CHECK(logs.size() == 6);
        CHECK(logs.value("2025-11-01_14-39-25") == 300);
        CHECK(logs.value("2025-11-01_14-42-00") == 6);
        logs.unite(logs);
        CHECK(logs.size() == 6);
    }

    // HashSet (alias for Set) and FlatHashSet (open addressing, set operations, and conversions)
    {
        static_assert(std::is_same_v<Kite::HashSet<String>, Set<String>>);

        Kite::HashSet<String> hset = {"alpha", "beta"};
        CHECK(hset.insert("gamma"));
        CHECK(!hset.insert("beta"));
        CHECK(hset.contains("alpha"));
        CHECK(hset.size() == 3);

        Kite::FlatHashSet<String> fset = {"alfa", "beta"};
        CHECK(fset.insert("gamma"));
        CHECK(!fset.insert("beta"));
        fset << "delta";
        CHECK(fset.size() == 4);
        CHECK(!fset.isEmpty());
        CHECK(fset.contains(StringView("beta")));
        CHECK(fset.count(StringView("gamma")) == 1);
        CHECK(fset.find(StringView("missing")) == fset.end());

        for (int i = 0; i < 64; ++i)
            CHECK(fset.insert("item_" + String::number(i)));
        CHECK(fset.size() == 68);
        CHECK(fset.contains(StringView("item_42")));

        // Transparent lookup without heap allocations
        const String longElem(std::string(96, 's'));
        const StringView longElemView = longElem.view();
        fset.insert(longElem);

        g_heapAllocCount = 0;
        g_trackHeapAllocs = true;
        CHECK(fset.contains(longElemView));
        CHECK(fset.find(longElemView) != fset.end());
        CHECK(fset.remove(longElemView));
        CHECK(!fset.contains(longElemView));
        g_trackHeapAllocs = false;
        CHECK(g_heapAllocCount == 0);

        CHECK(fset.remove(StringView("beta")));
        CHECK(!fset.contains("beta"));
        CHECK(fset.size() == 67);

        const Set<String> asSet = fset.toSet();
        CHECK(asSet.size() == fset.size());
        CHECK(asSet.toFlatHashSet() == fset);
        CHECK(fset.values().size() == fset.size());
        CHECK(fset.toList().size() == fset.size());

        // unite, intersect, subtract
        Kite::FlatHashSet<int> a = {1, 2, 3, 4};
        Kite::FlatHashSet<int> b = {3, 4, 5, 6};

        Kite::FlatHashSet<int> u = a;
        u.unite(b);
        CHECK(u == (Kite::FlatHashSet<int>{1, 2, 3, 4, 5, 6}));

        Kite::FlatHashSet<int> inter = a;
        inter.intersect(b);
        CHECK(inter == (Kite::FlatHashSet<int>{3, 4}));

        Kite::FlatHashSet<int> diff = a;
        diff.subtract(b);
        CHECK(diff == (Kite::FlatHashSet<int>{1, 2}));

        Kite::FlatHashSet<int> moved = std::move(diff);
        CHECK(moved == (Kite::FlatHashSet<int>{1, 2}));
        CHECK(diff.isEmpty());

        moved.clear();
        CHECK(moved.isEmpty());
    }

    // RingBuffer<T, InlineCapacity> (stack-allocated and dynamic allocation-free) and ByteRingBuffer
    {
        // 1. Inline variant (on stack, InlineCapacity > 0) — zero heap allocations
        g_heapAllocCount = 0;
        g_trackHeapAllocs = true;

        Kite::RingBuffer<int, 4> inlineRb;
        CHECK(inlineRb.capacity() == 4);
        CHECK(inlineRb.isEmpty());
        CHECK(!inlineRb.isFull());
        CHECK(inlineRb.available() == 0);
        CHECK(inlineRb.freeSpace() == 4);
        CHECK(inlineRb.peek() == nullptr);
        CHECK(!inlineRb.pop());

        CHECK(inlineRb.push(10));
        CHECK(inlineRb.push(20));
        CHECK(inlineRb.push(30));
        CHECK(inlineRb.push(40));
        CHECK(!inlineRb.push(50)); // full -> false without overwriting
        CHECK(inlineRb.isFull());
        CHECK(inlineRb.available() == 4);
        CHECK(inlineRb.freeSpace() == 0);
        CHECK(inlineRb.peek() != nullptr && *inlineRb.peek() == 10);

        int outVal = 0;
        CHECK(inlineRb.pop(outVal) && outVal == 10);
        CHECK(inlineRb.pop(outVal) && outVal == 20);
        CHECK(inlineRb.available() == 2);
        CHECK(inlineRb.freeSpace() == 2);

        // Write pointer wrap-around past the end of the buffer
        CHECK(inlineRb.push(50));
        CHECK(inlineRb.push(60));
        CHECK(inlineRb.isFull());

        CHECK(inlineRb.pop(outVal) && outVal == 30);
        CHECK(inlineRb.pop(outVal) && outVal == 40);
        CHECK(inlineRb.pop(outVal) && outVal == 50);
        CHECK(inlineRb.pop(outVal) && outVal == 60);
        CHECK(inlineRb.isEmpty());
        CHECK(!inlineRb.pop(outVal));

        g_trackHeapAllocs = false;
        CHECK(g_heapAllocCount == 0);

        // 2. Wariant z nietrywialnymi obiektami (String) — poprawna destrukcja, kopiowanie i przenoszenie
        Kite::RingBuffer<String, 3> strRb;
        CHECK(strRb.push(String("first_long_string_payload")));
        CHECK(strRb.push(String("second_long_string_payload")));
        CHECK(strRb.pop());
        CHECK(strRb.push(String("third_long_string_payload")));
        CHECK(strRb.push(String("fourth_long_string_payload")));
        CHECK(strRb.isFull());

        auto strRbCopy = strRb;
        CHECK(strRbCopy.available() == 3);
        String poppedStr;
        CHECK(strRbCopy.pop(poppedStr) && poppedStr == "second_long_string_payload");
        CHECK(strRbCopy.pop(poppedStr) && poppedStr == "third_long_string_payload");
        CHECK(strRbCopy.pop(poppedStr) && poppedStr == "fourth_long_string_payload");
        CHECK(strRbCopy.isEmpty());

        strRb.clear();
        CHECK(strRb.isEmpty());
        CHECK(strRb.freeSpace() == 3);

        // 3. ByteRingBuffer (dynamic capacity allocated once in constructor) — 0 allocations during operations
        Kite::ByteRingBuffer byteRb(8);
        CHECK(byteRb.capacity() == 8);
        CHECK(byteRb.isEmpty());
        CHECK(byteRb.freeSpace() == 8);

        const ByteArray chunk1("ABCDE");
        const ByteArray chunk2("123456789");

        g_heapAllocCount = 0;
        g_trackHeapAllocs = true;

        CHECK(byteRb.writeBytes(chunk1) == 5);
        CHECK(byteRb.available() == 5);
        CHECK(byteRb.freeSpace() == 3);
        CHECK(byteRb.peek() != nullptr && *byteRb.peek() == static_cast<uint8>('A'));

        Kite::Array<uint8, 3> out3{};
        CHECK(byteRb.readBytes(out3.toStdSpan()) == 3);
        CHECK(out3[0] == 'A' && out3[1] == 'B' && out3[2] == 'C');
        CHECK(byteRb.available() == 2);
        CHECK(byteRb.freeSpace() == 6);

        // Write crossing the end of the array (2-segment wrap-around) and clamping to freeSpace()
        CHECK(byteRb.writeBytes(ByteArrayView(chunk2)) == 6);
        CHECK(byteRb.isFull());
        CHECK(byteRb.available() == 8);
        CHECK(byteRb.freeSpace() == 0);

        Kite::Array<uint8, 8> outAll{};
        CHECK(byteRb.readBytes(outAll.toStdSpan()) == 8);
        const ByteArrayView readView(outAll.data(), outAll.size());
        CHECK(readView.toStdStringView() == "DE123456");
        CHECK(byteRb.isEmpty());

        byteRb.clear();
        CHECK(byteRb.isEmpty());
        CHECK(byteRb.freeSpace() == 8);

        g_trackHeapAllocs = false;
        CHECK(g_heapAllocCount == 0);

        // Verify ByteArray readBytes(maxBytes)
        CHECK(byteRb.writeBytes(ByteArray("HELLO")) == 5);
        const ByteArray fetched = byteRb.readBytes(3);
        CHECK(fetched == ByteArray("HEL"));
        CHECK(byteRb.available() == 2);
        CHECK(byteRb.readBytes(10) == ByteArray("LO"));
        CHECK(byteRb.isEmpty());

        // Stack-allocated variant BasicByteRingBuffer<16>
        Kite::BasicByteRingBuffer<16> stackBytes;
        CHECK(stackBytes.capacity() == 16);
        CHECK(stackBytes.writeBytes(ByteArrayView("KiteRing")) == 8);
        CHECK(stackBytes.readBytes(4) == ByteArray("Kite"));
        CHECK(stackBytes.readBytes(8) == ByteArray("Ring"));
        CHECK(stackBytes.isEmpty());
    }

    // Kite::Error and Kite::Result<T, E> / Result<void, E> (exception-free error handling + monadic helpers)
    {
        Error emptyErr;
        CHECK(!emptyErr);
        CHECK(emptyErr.code == 0);

        Error ioErr{404, "Resource not found", "http"};
        CHECK(static_cast<bool>(ioErr));
        CHECK(ioErr.code == 404);
        CHECK(ioErr.message == "Resource not found");
        CHECK(ioErr.category == "http");

        // 1. Success Result<int>
        Result<int> okRes = 21;
        CHECK(okRes.hasValue());
        CHECK(okRes.isOk());
        CHECK(!okRes.isErr());
        CHECK(static_cast<bool>(okRes));
        CHECK(okRes.value() == 21);
        CHECK(*okRes == 21);
        CHECK(okRes.valueOr(0) == 21);

        // 2. Error Result<int>
        Result<int> errRes = ioErr;
        CHECK(!errRes.hasValue());
        CHECK(!errRes.isOk());
        CHECK(errRes.isErr());
        CHECK(!static_cast<bool>(errRes));
        CHECK(errRes.valueOr(99) == 99);
        CHECK(errRes.error().code == 404);
        CHECK(errRes.error().category == "http");

        bool threwOnErrValue = false;
        try
        {
            (void)errRes.value();
        }
        catch (const std::logic_error&)
        {
            threwOnErrValue = true;
        }
        CHECK(threwOnErrValue);

        bool threwOnOkError = false;
        try
        {
            (void)okRes.error();
        }
        catch (const std::logic_error&)
        {
            threwOnOkError = true;
        }
        CHECK(threwOnOkError);

        // 3. Monadic chains: map(), andThen(), orElse()
        const auto chainedOk = okRes
                                   .map([](int v) { return v * 2; })
                                   .andThen(
                                       [](int v) -> Result<String>
                                       {
                                           if (v == 42)
                                               return String("answer_42");
                                           return Error{500, "Unexpected value", "logic"};
                                       }
                                   );
        CHECK(chainedOk.isOk());
        CHECK(chainedOk.value() == "answer_42");

        const auto chainedErr = errRes
                                    .map([](int v) { return v * 10; })
                                    .andThen([](int v) -> Result<int> { return v + 1; });
        CHECK(chainedErr.isErr());
        CHECK(chainedErr.error().code == 404);

        const auto recovered = errRes.orElse(
            [](const Error& e) -> Result<int>
            {
                if (e.code == 404)
                    return 0;
                return e;
            }
        );
        CHECK(recovered.isOk());
        CHECK(recovered.value() == 0);

        // 4. When T and E share the same type (e.g. Result<String, String>)
        auto sameTypeOk = Result<String, String>::ok("valid");
        auto sameTypeErr = Result<String, String>::err("failure");
        CHECK(sameTypeOk.isOk() && sameTypeOk.value() == "valid");
        CHECK(sameTypeErr.isErr() && sameTypeErr.error() == "failure");

        // 5. Specjalizacja Result<void, E>
        Result<void> voidOk = Result<void>::ok();
        CHECK(voidOk.isOk() && voidOk.hasValue() && !voidOk.isErr());
        voidOk.value();

        const auto voidMapped = voidOk.map([]() { return 123; });
        CHECK(voidMapped.isOk() && voidMapped.value() == 123);

        Result<void> voidErr = Error{13, "Permission denied", "os"};
        CHECK(voidErr.isErr() && !voidErr.isOk());
        CHECK(voidErr.error().code == 13);

        const auto voidAndThen = voidErr.andThen([]() -> Result<int> { return 1; });
        CHECK(voidAndThen.isErr() && voidAndThen.error().code == 13);

        const auto voidRecovered = voidErr.orElse([](const Error&) -> Result<void> { return Result<void>::ok(); });
        CHECK(voidRecovered.isOk());

        // 6. Brak alokacji sterty dla Result<int, Error> przy braku dynamicznych danych w Error
        g_heapAllocCount = 0;
        g_trackHeapAllocs = true;
        {
            Result<int> stackOk = Result<int>::ok(77);
            Result<int> stackErr = Result<int>::err(Error{5, {}, {}});
            const auto r1 = stackOk.map([](int x) { return x + 3; });
            const auto r2 = stackErr.orElse([](const Error&) -> Result<int> { return 80; });
            CHECK(r1.value() == 80);
            CHECK(r2.value() == 80);
        }
        g_trackHeapAllocs = false;
#if !defined(_MSC_VER) || !defined(_DEBUG)
        // W trybie MSVC Debug (_ITERATOR_DEBUG_LEVEL == 2) pusty std::string w Error alokuje _Container_proxy na stercie.
        CHECK(g_heapAllocCount == 0);
#endif

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L
        std::expected<int, Error> stdExp = okRes;
        CHECK(stdExp.has_value() && *stdExp == 21);
        Result<int> backFromExp = stdExp;
        CHECK(backFromExp.isOk() && backFromExp.value() == 21);

        std::expected<void, Error> stdVoidExp = voidErr;
        CHECK(!stdVoidExp.has_value() && stdVoidExp.error().code == 13);
        Result<void> backVoidFromExp = stdVoidExp;
        CHECK(backVoidFromExp.isErr() && backVoidFromExp.error().code == 13);
#endif
    }

    return 0;
}
