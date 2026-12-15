#include <Kite/Core.h>
#include <Kite/Json.h>
#include <Kite/Sql.h>

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QMap>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QStringView>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <any>
#include <charconv>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <new>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#if defined(_MSC_VER)
#include <intrin.h>
#include <malloc.h>
#elif defined(__unix__) || defined(__APPLE__)
#include <dlfcn.h>
#endif

namespace
{
    inline std::atomic<std::size_t> g_allocCount{0};
    inline std::atomic<std::size_t> g_liveBytes{0};
    inline std::atomic<bool> g_trackAllocs{false};

    struct AllocHeader
    {
        std::size_t userSize;
        std::size_t alignment;
        std::size_t offset;
        std::size_t magic;
    };

    constexpr std::size_t kAllocMagic = 0x435554454D454DULL;

    void* allocTracked(std::size_t size, std::size_t alignment) noexcept
    {
        const std::size_t userSize = size;
        if (size == 0)
            size = 1;
        const std::size_t effAlign = (alignment < alignof(std::max_align_t)) ? alignof(std::max_align_t) : alignment;
        const std::size_t total = sizeof(AllocHeader) + effAlign + size;
        void* raw = std::malloc(total);
        if (!raw)
            return nullptr;

        const std::uintptr_t baseAddr = reinterpret_cast<std::uintptr_t>(raw) + sizeof(AllocHeader);
        const std::uintptr_t alignedAddr = (baseAddr + (effAlign - 1)) & ~(effAlign - 1);
        auto* hdr = reinterpret_cast<AllocHeader*>(alignedAddr - sizeof(AllocHeader));
        hdr->userSize = userSize;
        hdr->alignment = effAlign;
        hdr->offset = static_cast<std::size_t>(alignedAddr - reinterpret_cast<std::uintptr_t>(raw));
        hdr->magic = kAllocMagic;

        if (g_trackAllocs.load(std::memory_order_relaxed))
            g_allocCount.fetch_add(1, std::memory_order_relaxed);
        g_liveBytes.fetch_add(userSize, std::memory_order_relaxed);
        return reinterpret_cast<void*>(alignedAddr);
    }

    void freeTracked(void* ptr) noexcept
    {
        if (!ptr)
            return;
        auto* hdr = reinterpret_cast<AllocHeader*>(reinterpret_cast<std::uintptr_t>(ptr) - sizeof(AllocHeader));
        if (hdr->magic == kAllocMagic)
        {
            g_liveBytes.fetch_sub(hdr->userSize, std::memory_order_relaxed);
            hdr->magic = 0;
            void* raw = reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(ptr) - hdr->offset);
            std::free(raw);
            return;
        }
        std::free(ptr);
    }
} // namespace

void* operator new(std::size_t size)
{
    if (void* p = allocTracked(size, alignof(std::max_align_t)))
        return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size)
{
    if (void* p = allocTracked(size, alignof(std::max_align_t)))
        return p;
    throw std::bad_alloc();
}
void* operator new(std::size_t size, std::align_val_t al)
{
    if (void* p = allocTracked(size, static_cast<std::size_t>(al)))
        return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size, std::align_val_t al)
{
    if (void* p = allocTracked(size, static_cast<std::size_t>(al)))
        return p;
    throw std::bad_alloc();
}
void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    return allocTracked(size, alignof(std::max_align_t));
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return allocTracked(size, alignof(std::max_align_t));
}
void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept
{
    return allocTracked(size, static_cast<std::size_t>(al));
}
void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept
{
    return allocTracked(size, static_cast<std::size_t>(al));
}

void operator delete(void* ptr) noexcept { freeTracked(ptr); }
void operator delete[](void* ptr) noexcept { freeTracked(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { freeTracked(ptr); }
void operator delete[](void* ptr, std::size_t) noexcept { freeTracked(ptr); }
void operator delete(void* ptr, std::align_val_t) noexcept { freeTracked(ptr); }
void operator delete[](void* ptr, std::align_val_t) noexcept { freeTracked(ptr); }
void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept { freeTracked(ptr); }
void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept { freeTracked(ptr); }
void operator delete(void* ptr, const std::nothrow_t&) noexcept { freeTracked(ptr); }
void operator delete[](void* ptr, const std::nothrow_t&) noexcept { freeTracked(ptr); }
void operator delete(void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { freeTracked(ptr); }
void operator delete[](void* ptr, std::align_val_t, const std::nothrow_t&) noexcept { freeTracked(ptr); }

namespace
{
    using Clock = std::chrono::steady_clock;

    template <typename T>
    void doNotOptimize(const T& value)
    {
#if defined(_MSC_VER)
        volatile const T* sink = &value;
        (void)sink;
        _ReadWriteBarrier();
#elif defined(__GNUC__) || defined(__clang__)
        asm volatile("" : : "r,m"(value) : "memory");
#else
        volatile const T* sink = &value;
        (void)sink;
#endif
    }

    struct VariantSpec
    {
        const char* name;
        std::function<std::uint64_t()> fn;
    };

    struct VariantStats
    {
        const char* name = "";
        double medianMs = 0.0;
        double p90Ms = 0.0;
        double minMs = 0.0;
        std::size_t maxAllocs = 0;
        std::uint64_t checksum = 0;
    };

    inline const char* g_suiteFilter = nullptr;

    std::vector<VariantStats> runSuite(const char* scenario, std::initializer_list<VariantSpec> variantList,
                                       int warmupRounds = 4, int measureRounds = 15)
    {
        if (g_suiteFilter && std::strstr(scenario, g_suiteFilter) == nullptr)
            return {};
        const VariantSpec* variants = variantList.begin();
        const std::size_t n = variantList.size();
        std::vector<std::vector<double>> samples(n);
        std::vector<std::size_t> maxAllocs(n, 0);
        std::vector<std::uint64_t> checksums(n, 0);

        for (int w = 0; w < warmupRounds; ++w)
        {
            for (std::size_t v = 0; v < n; ++v)
            {
                const std::size_t idx = (static_cast<std::size_t>(w) + v) % n;
                doNotOptimize(variants[idx].fn());
            }
        }

        for (int r = 0; r < measureRounds; ++r)
        {
            for (std::size_t v = 0; v < n; ++v)
            {
                const std::size_t idx = (static_cast<std::size_t>(r) + v) % n;
                g_allocCount.store(0, std::memory_order_relaxed);
                g_trackAllocs.store(true, std::memory_order_seq_cst);
                const auto t0 = Clock::now();
                const std::uint64_t cs = variants[idx].fn();
                const auto t1 = Clock::now();
                g_trackAllocs.store(false, std::memory_order_seq_cst);

                doNotOptimize(cs);
                const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
                const std::size_t allocs = g_allocCount.load(std::memory_order_relaxed);

                samples[idx].push_back(ms);
                if (allocs > maxAllocs[idx])
                    maxAllocs[idx] = allocs;
                checksums[idx] = cs;
            }
        }

        std::vector<VariantStats> out(n);
        for (std::size_t i = 0; i < n; ++i)
        {
            std::sort(samples[i].begin(), samples[i].end());
            const std::size_t sz = samples[i].size();
            const double med = (sz % 2 == 1) ? samples[i][sz / 2] : 0.5 * (samples[i][sz / 2 - 1] + samples[i][sz / 2]);
            const std::size_t p90Idx = (sz * 90) / 100;
            out[i] = VariantStats{variants[i].name, med, samples[i][p90Idx], samples[i].front(), maxAllocs[i], checksums[i]};
        }

        const double qtBase = out.empty() ? 1.0 : out[0].medianMs;
        double stdBase = 0.0;
        for (const auto& s : out)
        {
            if (std::strncmp(s.name, "STD", 3) == 0)
            {
                stdBase = s.medianMs;
                break;
            }
        }
        for (const auto& s : out)
        {
            const double ratioQt = (qtBase > 0.0) ? (s.medianMs / qtBase) : 1.0;
            std::cout << std::left << std::setw(32) << scenario
                      << std::setw(34) << s.name
                      << std::right << std::setw(8) << std::fixed << std::setprecision(3) << s.medianMs << " ms"
                      << std::setw(8) << std::setprecision(3) << s.p90Ms << " ms"
                      << std::setw(8) << std::setprecision(3) << s.minMs << " ms"
                      << std::setw(7) << std::setprecision(2) << ratioQt << "x";
            if (stdBase > 0.0)
                std::cout << std::setw(8) << std::setprecision(2) << (s.medianMs / stdBase) << "x";
            else
                std::cout << std::setw(9) << "n/a";
            std::cout << std::setw(10) << s.maxAllocs << " allocs\n";
        }
        std::cout << "\n";
        return out;
    }
} // namespace
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    (void)app;
    if (argc > 1 && argv[1] && argv[1][0] != '\0')
        g_suiteFilter = argv[1];

    constexpr std::size_t kCount = 25000;
    constexpr std::size_t kLookupRounds = 6;

    std::vector<std::string> rawKeys;
    QList<QString> qtKeys;
    std::vector<Kite::String> cuteKeys;
    rawKeys.reserve(kCount);
    qtKeys.reserve(static_cast<qsizetype>(kCount));
    cuteKeys.reserve(kCount);

    for (std::size_t i = 0; i < kCount; ++i)
    {
        std::string k = "cluster.node.region_eu_01.service.endpoint_" + std::to_string(i);
        qtKeys.append(QString::fromUtf8(k.data(), static_cast<qsizetype>(k.size())));
        cuteKeys.emplace_back(k);
        rawKeys.emplace_back(std::move(k));
    }

    String variantLabelStr = Kite::qEnvironmentVariable("KITE_BENCH_VARIANT");
#if defined(KITE_BENCH_VARIANT_LABEL)
    if (variantLabelStr.isEmpty())
        variantLabelStr = KITE_BENCH_VARIANT_LABEL;
#endif
    std::cout << "=== Kite vs QtCore vs C++ STD Benchmark (4 warmup + 15 rotated runs) ===\n";
    if (!variantLabelStr.isEmpty())
        std::cout << "Variant     : " << variantLabelStr.toStdStringView() << "\n";
#if defined(__VERSION__)
    std::cout << "Compiler    : " << __VERSION__ << "\n";
#endif
    std::cout << "Target ISA  : "
#if defined(__AVX512F__)
              << "AVX-512 "
#elif defined(__AVX2__)
              << "AVX2 "
#elif defined(__AVX__)
              << "AVX "
#elif defined(__SSE4_2__)
              << "SSE4.2 "
#else
              << "baseline "
#endif
#if defined(__OPTIMIZE__)
              << "(optimized)"
#else
              << "(unoptimized)"
#endif
              << "\n";
    std::cout << "Qt Runtime  : Qt " << qVersion();
#if defined(__unix__) || defined(__APPLE__)
    {
        Dl_info dlInfo{};
        if (dladdr(reinterpret_cast<const void*>(&qVersion), &dlInfo) != 0 && dlInfo.dli_fname)
            std::cout << " [" << dlInfo.dli_fname << "]";
    }
#endif
    std::cout << "\n\n";
    std::cout << "--- PART 1: Core Types & Containers ---\n";
    std::cout << std::left << std::setw(32) << "Scenario"
              << std::setw(34) << "Variant"
              << std::right << std::setw(11) << "Median"
              << std::setw(11) << "p90"
              << std::setw(11) << "Min"
              << std::setw(8) << "vs Qt"
              << std::setw(9) << "vs STD"
              << std::setw(17) << "Max Allocs\n"
              << std::string(133, '-') << "\n";

    // 1. QString vs Kite::String (budowa + formatowanie + zamiana + wyszukiwanie)
    runSuite("1. String build & ops (40k)", {
        {"Qt QString", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            const QString tag = QStringLiteral("NODE_");
            const QString sep = QStringLiteral("::");
            for (std::size_t i = 0; i < 40000; ++i)
            {
                QString s = tag + QString::number(i) + sep + QStringLiteral("status_ok_payload_item");
                s.replace(QStringLiteral("status_ok"), QStringLiteral("healthy"));
                if (s.contains(QStringLiteral("healthy")))
                    acc += static_cast<std::uint64_t>(s.size());
            }
            return acc;
        }},
        {"STD std::string", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            const std::string tag = "NODE_";
            const std::string sep = "::";
            for (std::size_t i = 0; i < 40000; ++i)
            {
                std::string s = tag + std::to_string(i) + sep + "status_ok_payload_item";
                if (const std::size_t pos = s.find("status_ok"); pos != std::string::npos)
                    s.replace(pos, 9, "healthy");
                if (s.find("healthy") != std::string::npos)
                    acc += static_cast<std::uint64_t>(s.size());
            }
            return acc;
        }},
        {"Kite::String", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            const Kite::String tag("NODE_");
            const Kite::String sep("::");
            for (std::size_t i = 0; i < 40000; ++i)
            {
                Kite::String s = tag + Kite::String::number(static_cast<Kite::int64>(i)) + sep + "status_ok_payload_item";
                s.replace("status_ok", "healthy");
                if (s.contains("healthy"))
                    acc += static_cast<std::uint64_t>(s.size());
            }
            return acc;
        }}
    });

    // 2. QByteArray vs Kite::ByteArray (ramka binarna + kodowanie Hex)
    runSuite("2. ByteArray & Hex (30k)", {
        {"Qt QByteArray", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            const QByteArray hdr("PKT_HDR_01:", 11);
            const QByteArray payload(128, '\x5A');
            for (std::size_t i = 0; i < 30000; ++i)
            {
                QByteArray frame;
                frame.reserve(160);
                frame.append(hdr);
                frame.append(payload);
                const QByteArray hex = frame.toHex();
                acc += static_cast<std::uint64_t>(hex.size());
            }
            return acc;
        }},
        {"STD vector<u8> + hex", [&]() -> std::uint64_t {
            static constexpr char kHex[] = "0123456789abcdef";
            std::uint64_t acc = 0;
            const std::string_view hdr("PKT_HDR_01:", 11);
            const std::vector<std::uint8_t> payload(128, 0x5A);
            for (std::size_t i = 0; i < 30000; ++i)
            {
                std::vector<std::uint8_t> frame;
                frame.reserve(160);
                frame.insert(frame.end(), reinterpret_cast<const std::uint8_t*>(hdr.data()),
                             reinterpret_cast<const std::uint8_t*>(hdr.data()) + hdr.size());
                frame.insert(frame.end(), payload.begin(), payload.end());
                std::string hex(frame.size() * 2, '\0');
                for (std::size_t j = 0; j < frame.size(); ++j)
                {
                    hex[j * 2] = kHex[frame[j] >> 4];
                    hex[j * 2 + 1] = kHex[frame[j] & 0x0F];
                }
                acc += static_cast<std::uint64_t>(hex.size());
            }
            return acc;
        }},
        {"Kite::ByteArray", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            const Kite::ByteArray hdr("PKT_HDR_01:", 11);
            const Kite::ByteArray payload(128, static_cast<Kite::uint8>(0x5A));
            for (std::size_t i = 0; i < 30000; ++i)
            {
                Kite::ByteArray frame;
                frame.reserve(160);
                frame.append(hdr);
                frame.append(payload);
                const Kite::String hex = frame.toHex();
                acc += static_cast<std::uint64_t>(hex.size());
            }
            return acc;
        }}
    });

    // 3. QList<uint64> vs Kite::List<uint64> (budowa z reserve + skanowanie)
    runSuite("3. List build+scan (200k)", {
        {"Qt QList<uint64>", [&]() -> std::uint64_t {
            QList<std::uint64_t> list;
            list.reserve(200000);
            for (std::size_t i = 0; i < 200000; ++i)
                list.append(i * 3u + 1u);
            std::uint64_t sum = 0;
            for (std::uint64_t v : list)
                sum += v;
            return sum;
        }},
        {"STD std::vector<uint64>", [&]() -> std::uint64_t {
            std::vector<std::uint64_t> list;
            list.reserve(200000);
            for (std::size_t i = 0; i < 200000; ++i)
                list.push_back(i * 3u + 1u);
            std::uint64_t sum = 0;
            for (std::uint64_t v : list)
                sum += v;
            return sum;
        }},
        {"Kite::List<uint64>", [&]() -> std::uint64_t {
            Kite::List<Kite::uint64> list;
            list.reserve(200000);
            for (std::size_t i = 0; i < 200000; ++i)
                list.append(i * 3u + 1u);
            std::uint64_t sum = 0;
            for (Kite::uint64 v : list)
                sum += v;
            return sum;
        }}
    });

    // 4. QHash vs STD unordered_map vs Kite::HashMap (150k lookup queries)
    struct TransparentStrHash
    {
        using is_transparent = void;
        std::size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
        std::size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
    };
    QHash<QString, std::uint64_t> qtHash;
    qtHash.reserve(static_cast<qsizetype>(kCount));
    std::unordered_map<std::string, std::uint64_t, TransparentStrHash, std::equal_to<>> stdHash;
    stdHash.reserve(kCount);
    Kite::HashMap<Kite::String, Kite::uint64> cuteHash;
    cuteHash.reserve(kCount);
    Kite::FlatHashMap<Kite::String, Kite::uint64> flatHash;
    flatHash.reserve(kCount);
    for (std::size_t i = 0; i < kCount; ++i)
    {
        qtHash.insert(qtKeys[static_cast<qsizetype>(i)], i + 1u);
        stdHash.emplace(rawKeys[i], i + 1u);
        cuteHash.insert(cuteKeys[i], i + 1u);
        flatHash.insert(cuteKeys[i], i + 1u);
    }

    runSuite("4. Hash lookup (150k)", {
        {"Qt QHash<QString>", [&]() -> std::uint64_t {
            std::uint64_t sum = 0;
            for (std::size_t r = 0; r < kLookupRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = qtHash.constFind(qtKeys[static_cast<qsizetype>(i)]); it != qtHash.constEnd())
                        sum += it.value();
            return sum;
        }},
        {"STD unordered_map<str>", [&]() -> std::uint64_t {
            std::uint64_t sum = 0;
            for (std::size_t r = 0; r < kLookupRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = stdHash.find(rawKeys[i]); it != stdHash.end())
                        sum += it->second;
            return sum;
        }},
        {"Kite::HashMap<String>", [&]() -> std::uint64_t {
            std::uint64_t sum = 0;
            for (std::size_t r = 0; r < kLookupRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = cuteHash.find(cuteKeys[i]); it != cuteHash.end())
                        sum += it->second;
            return sum;
        }},
        {"Kite::HashMap (sv zero-copy)", [&]() -> std::uint64_t {
            std::uint64_t sum = 0;
            for (std::size_t r = 0; r < kLookupRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = cuteHash.find(std::string_view(rawKeys[i])); it != cuteHash.end())
                        sum += it->second;
            return sum;
        }},
        {"Kite::FlatHashMap<String>", [&]() -> std::uint64_t {
            std::uint64_t sum = 0;
            for (std::size_t r = 0; r < kLookupRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = flatHash.find(cuteKeys[i]); it != flatHash.end())
                        sum += it->second;
            return sum;
        }},
        {"Kite::FlatHashMap (sv zero-copy)", [&]() -> std::uint64_t {
            std::uint64_t sum = 0;
            for (std::size_t r = 0; r < kLookupRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = flatHash.find(std::string_view(rawKeys[i])); it != flatHash.end())
                        sum += it->second;
            return sum;
        }}
    });

    // 4b. Apple-to-apple 1-byte buffer keys: QHash<QByteArray> vs Kite::FlatHashMap<ByteArray>
    QList<QByteArray> qtBytesKeys;
    Kite::List<Kite::ByteArray> kiteBytesKeys;
    QHash<QByteArray, std::uint64_t> qtBytesHash;
    Kite::HashMap<Kite::ByteArray, Kite::uint64> kiteBytesHash;
    Kite::FlatHashMap<Kite::ByteArray, Kite::uint64> kiteBytesFlat;
    qtBytesKeys.reserve(static_cast<qsizetype>(kCount));
    kiteBytesKeys.reserve(kCount);
    qtBytesHash.reserve(static_cast<qsizetype>(kCount));
    kiteBytesHash.reserve(kCount);
    kiteBytesFlat.reserve(kCount);
    for (std::size_t i = 0; i < kCount; ++i)
    {
        qtBytesKeys.append(QByteArray(rawKeys[i].data(), static_cast<qsizetype>(rawKeys[i].size())));
        kiteBytesKeys.append(Kite::ByteArray(rawKeys[i].data(), rawKeys[i].size()));
        qtBytesHash.insert(qtBytesKeys.last(), i + 1u);
        kiteBytesHash.insert(kiteBytesKeys.last(), i + 1u);
        kiteBytesFlat.insert(kiteBytesKeys.last(), i + 1u);
    }

    runSuite("4b. ByteArray hash (150k)", {
        {"Qt QHash<QByteArray>", [&]() -> std::uint64_t {
            std::uint64_t sum = 0;
            for (std::size_t r = 0; r < kLookupRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = qtBytesHash.constFind(qtBytesKeys[static_cast<qsizetype>(i)]); it != qtBytesHash.constEnd())
                        sum += it.value();
            return sum;
        }},
        {"Kite::HashMap<ByteArray>", [&]() -> std::uint64_t {
            std::uint64_t sum = 0;
            for (std::size_t r = 0; r < kLookupRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = kiteBytesHash.find(kiteBytesKeys[i]); it != kiteBytesHash.end())
                        sum += it->second;
            return sum;
        }},
        {"Kite::FlatHashMap<ByteArray>", [&]() -> std::uint64_t {
            std::uint64_t sum = 0;
            for (std::size_t r = 0; r < kLookupRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = kiteBytesFlat.find(kiteBytesKeys[i]); it != kiteBytesFlat.end())
                        sum += it->second;
            return sum;
        }},
        {"Kite::FlatHashMap (ByteArrayView)", [&]() -> std::uint64_t {
            std::uint64_t sum = 0;
            for (std::size_t r = 0; r < kLookupRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = kiteBytesFlat.find(Kite::ByteArrayView(rawKeys[i])); it != kiteBytesFlat.end())
                        sum += it->second;
            return sum;
        }}
    });

    // 4c. Real-world UTF-8 wire lookup (raw UTF-8 input -> lookup)
    runSuite("4c. UTF-8 wire lookup (150k)", {
        {"Qt QHash (fromUtf8 + find)", [&]() -> std::uint64_t {
            std::uint64_t sum = 0;
            for (std::size_t r = 0; r < kLookupRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = qtHash.constFind(QString::fromUtf8(rawKeys[i].data(), static_cast<qsizetype>(rawKeys[i].size()))); it != qtHash.constEnd())
                        sum += it.value();
            return sum;
        }},
        {"Kite::FlatHashMap (sv zero-copy)", [&]() -> std::uint64_t {
            std::uint64_t sum = 0;
            for (std::size_t r = 0; r < kLookupRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = flatHash.find(Kite::StringView(rawKeys[i])); it != flatHash.end())
                        sum += it->second;
            return sum;
        }}
    });

    // 5. QMap vs STD map vs Kite::Map (ordered tree, 100k queries)
    QMap<QString, std::uint64_t> qtMap;
    std::map<std::string, std::uint64_t, std::less<>> stdMap;
    Kite::Map<Kite::String, Kite::uint64> cuteMap;
    for (std::size_t i = 0; i < kCount; ++i)
    {
        qtMap.insert(qtKeys[static_cast<qsizetype>(i)], i + 5u);
        stdMap.emplace(rawKeys[i], i + 5u);
        cuteMap.insert(cuteKeys[i], i + 5u);
    }

    runSuite("5. Map lookup (100k)", {
        {"Qt QMap<QString>", [&]() -> std::uint64_t {
            std::uint64_t sum = 0;
            for (std::size_t r = 0; r < 4; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = qtMap.constFind(qtKeys[static_cast<qsizetype>(i)]); it != qtMap.constEnd())
                        sum += it.value();
            return sum;
        }},
        {"STD std::map<string>", [&]() -> std::uint64_t {
            std::uint64_t sum = 0;
            for (std::size_t r = 0; r < 4; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = stdMap.find(rawKeys[i]); it != stdMap.end())
                        sum += it->second;
            return sum;
        }},
        {"Kite::Map<String>", [&]() -> std::uint64_t {
            std::uint64_t sum = 0;
            for (std::size_t r = 0; r < 4; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = cuteMap.find(cuteKeys[i]); it != cuteMap.end())
                        sum += it->second;
            return sum;
        }},
        {"Kite::Map (sv zero-copy)", [&]() -> std::uint64_t {
            std::uint64_t sum = 0;
            for (std::size_t r = 0; r < 4; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = cuteMap.find(std::string_view(rawKeys[i])); it != cuteMap.end())
                        sum += it->second;
            return sum;
        }}
    });
    std::cout << "--- PART 2: End-to-End Operations (JSON, Settings, SQL, Text) ---\n";

    // 6. Parsowanie + odczyt + serializacja JSON (10k iteracji)
    const std::string rawJson =
        R"({"service":"telemetry-ingest","version":4,"active":true,"region":"eu-central-1",)"
        R"("limits":{"maxBatch":512,"timeoutMs":1500,"retry":3},)"
        R"("nodes":["node-alpha-01","node-beta-02","node-gamma-03","node-delta-04"]})";
    const QByteArray qtJsonBytes(rawJson.data(), static_cast<qsizetype>(rawJson.size()));
    const Kite::ByteArray cuteJsonBytes(rawJson.data(), rawJson.size());

    runSuite("6. JSON parse+read+dump (10k)", {
        {"Qt QJsonDocument", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            for (std::size_t i = 0; i < 10000; ++i)
            {
                const QJsonDocument doc = QJsonDocument::fromJson(qtJsonBytes);
                const QJsonObject root = doc.object();
                const QJsonObject limits = root.value(QStringLiteral("limits")).toObject();
                const QJsonArray nodes = root.value(QStringLiteral("nodes")).toArray();
                acc += static_cast<std::uint64_t>(limits.value(QStringLiteral("maxBatch")).toInt() + nodes.size());
                const QByteArray out = doc.toJson(QJsonDocument::Compact);
                acc += static_cast<std::uint64_t>(out.size());
            }
            return acc;
        }},
        {"Kite JsonDocument", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            for (std::size_t i = 0; i < 10000; ++i)
            {
                const Kite::JsonDocument doc = Kite::JsonDocument::fromJson(cuteJsonBytes);
                const Kite::JsonObject root = doc.object();
                const Kite::JsonObject limits = root.value("limits").toObject();
                const Kite::JsonArray nodes = root.value("nodes").toArray();
                acc += static_cast<std::uint64_t>(limits.value("maxBatch").toInt() + nodes.size());
                const Kite::String out = doc.toJson(Kite::JsonDocument::Compact);
                acc += static_cast<std::uint64_t>(out.size());
            }
            return acc;
        }}
    });

    // 7. Odczyt konfiguracji INI (QSettings vs Kite::Settings, 3k iteracji)
    const std::filesystem::path iniPath = std::filesystem::temp_directory_path() / "kite_qt_bench_config.ini";
    {
        const char* iniContent =
            "[database]\n"
            "host=db.internal.cluster.local\n"
            "port=5432\n"
            "pool_size=32\n"
            "ssl=true\n"
            "[http]\n"
            "bind=0.0.0.0\n"
            "workers=8\n"
            "timeout_ms=2500\n";
        Kite::File::write(Kite::String(iniPath.string()), iniContent);
    }
    const QString qtIniPath = QString::fromStdString(iniPath.string());
    const Kite::String cuteIniPath(iniPath.string());

    runSuite("7. Settings INI read (3k)", {
        {"Qt QSettings (IniFormat)", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            for (std::size_t i = 0; i < 3000; ++i)
            {
                QSettings s(qtIniPath, QSettings::IniFormat);
                const QString host = s.value(QStringLiteral("database/host")).toString();
                const int port = s.value(QStringLiteral("database/port")).toInt();
                const int pool = s.value(QStringLiteral("database/pool_size")).toInt();
                const int workers = s.value(QStringLiteral("http/workers")).toInt();
                acc += static_cast<std::uint64_t>(host.size() + port + pool + workers);
            }
            return acc;
        }},
        {"Kite::Settings (IniFormat)", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            for (std::size_t i = 0; i < 3000; ++i)
            {
                Kite::Settings s(cuteIniPath, Kite::Settings::IniFormat);
                const Kite::String host = s.value("database/host").toString();
                const int port = s.value("database/port").toInt();
                const int pool = s.value("database/pool_size").toInt();
                const int workers = s.value("http/workers").toInt();
                acc += static_cast<std::uint64_t>(host.size() + port + pool + workers);
            }
            return acc;
        }}
    });
    std::filesystem::remove(iniPath);

    // 8. Budowanie zapytania SQL z warunkami i parametrami (25k iteracji)
    runSuite("8. SQL query build (25k)", {
        {"Qt QString + QStringList", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            for (std::size_t i = 0; i < 25000; ++i)
            {
                QStringList cols{QStringLiteral("u.id"), QStringLiteral("u.email"), QStringLiteral("o.total")};
                QStringList conds;
                QVariantList params;
                conds << QStringLiteral("u.active = ?");
                params << true;
                conds << QStringLiteral("o.total >= ?");
                params << 100.5;
                conds << QStringLiteral("u.region = ?");
                params << QStringLiteral("eu-central") << 50;
                const QString sql = QStringLiteral("SELECT ") + cols.join(QStringLiteral(", ")) +
                                    QStringLiteral(" FROM users u INNER JOIN orders o ON o.user_id = u.id WHERE ") +
                                    conds.join(QStringLiteral(" AND ")) +
                                    QStringLiteral(" ORDER BY o.created_at DESC LIMIT ?");
                acc += static_cast<std::uint64_t>(sql.size() + params.size());
            }
            return acc;
        }},
        {"STD string + vector<variant>", [&]() -> std::uint64_t {
            using StdParam = std::variant<std::nullptr_t, bool, std::int64_t, double, std::string>;
            std::uint64_t acc = 0;
            for (std::size_t i = 0; i < 25000; ++i)
            {
                std::vector<std::string> cols{"u.id", "u.email", "o.total"};
                std::vector<std::string> conds;
                std::vector<StdParam> params;
                conds.emplace_back("u.active = ?"); params.emplace_back(true);
                conds.emplace_back("o.total >= ?"); params.emplace_back(100.5);
                conds.emplace_back("u.region = ?"); params.emplace_back(std::string("eu-central"));
                params.emplace_back(std::int64_t{50});
                std::string sql = "SELECT " + cols[0] + ", " + cols[1] + ", " + cols[2] +
                                  " FROM users u INNER JOIN orders o ON o.user_id = u.id WHERE " +
                                  conds[0] + " AND " + conds[1] + " AND " + conds[2] +
                                  " ORDER BY o.created_at DESC LIMIT ?";
                acc += static_cast<std::uint64_t>(sql.size() + params.size());
            }
            return acc;
        }},
        {"Kite::String + List<Var>", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            for (std::size_t i = 0; i < 25000; ++i)
            {
                Kite::StringList cols{"u.id", "u.email", "o.total"};
                Kite::StringList conds;
                Kite::List<Kite::Variant> params;
                conds.append("u.active = ?"); params.append(Kite::Variant(true));
                conds.append("o.total >= ?"); params.append(Kite::Variant(100.5));
                conds.append("u.region = ?"); params.append(Kite::Variant("eu-central"));
                params.append(Kite::Variant(50));
                const Kite::String sql = "SELECT " + cols.join(", ") +
                                         " FROM users u INNER JOIN orders o ON o.user_id = u.id WHERE " +
                                         conds.join(" AND ") + " ORDER BY o.created_at DESC LIMIT ?";
                acc += static_cast<std::uint64_t>(sql.size() + params.size());
            }
            return acc;
        }},
        {"Kite::SqlBuilder (struct)", [&]() -> std::uint64_t {
            struct UsersTbl : Kite::SqlTableBase<UsersTbl, Kite::SqlRecord, Kite::SqlRecord> {
                constexpr UsersTbl() noexcept : SqlTableBase("users u") {}
                Kite::SqlColumn<int> id{"id", "u"};
                Kite::SqlColumn<Kite::String> email{"email", "u"};
                Kite::SqlColumn<bool> active{"active", "u"};
                Kite::SqlColumn<Kite::String> region{"region", "u"};
            };
            struct OrdersTbl : Kite::SqlTableBase<OrdersTbl, Kite::SqlRecord, Kite::SqlRecord> {
                constexpr OrdersTbl() noexcept : SqlTableBase("orders o") {}
                Kite::SqlColumn<int> user_id{"user_id", "o"};
                Kite::SqlColumn<double> total{"total", "o"};
                Kite::SqlColumn<Kite::String> created_at{"created_at", "o"};
            };
            static constexpr UsersTbl u{};
            static constexpr OrdersTbl o{};
            std::uint64_t acc = 0;
            for (std::size_t i = 0; i < 25000; ++i)
            {
                const auto built = u.select(u.id, u.email, o.total)
                    .join(o, o.user_id == u.id)
                    .where(u.active == true && o.total >= 100.5 && u.region == "eu-central")
                    .orderBy(o.created_at.desc()).limit(50).toSubquery();
                acc += static_cast<std::uint64_t>(built.sql.size() + built.params.size());
            }
            return acc;
        }},
        {"Kite::SqlBuilder (funcs)", [&]() -> std::uint64_t {
            struct OrdersTbl : Kite::SqlTableBase<OrdersTbl, Kite::SqlRecord, Kite::SqlRecord> {
                constexpr OrdersTbl() noexcept : SqlTableBase("orders o") {}
            };
            static constexpr OrdersTbl o{};
            static constexpr Kite::SqlValidatedTableRef usersTbl("users u");
            static constexpr Kite::SqlColumn<int> colUId("id", "u");
            static constexpr Kite::SqlColumn<Kite::String> colUEmail("email", "u");
            static constexpr Kite::SqlColumn<double> colOTotal("total", "o");
            std::uint64_t acc = 0;
            for (std::size_t i = 0; i < 25000; ++i)
            {
                Kite::SqlSelectBuilder<Kite::SqlRecord, void> qb(Kite::String(), usersTbl);
                qb.column(colUId).column(colUEmail).column(colOTotal)
                  .join(o, Kite::SqlExpr("o.user_id = u.id"))
                  .where("u.active = ?", Kite::Variant(true)).where("o.total >= ?", Kite::Variant(100.5))
                  .where("u.region = ?", Kite::Variant("eu-central")).orderBy(Kite::SqlOrder("o.created_at", false)).limit(50);
                const auto built = qb.toSubquery();
                acc += static_cast<std::uint64_t>(built.sql.size() + built.params.size());
            }
            return acc;
        }},
        {"Kite::SqlBuilder (self-join)", [&]() -> std::uint64_t {
            struct EmployeesTbl : Kite::SqlTableBase<EmployeesTbl, Kite::SqlRecord, Kite::SqlRecord> {
                constexpr EmployeesTbl() noexcept : SqlTableBase("employees") {}
                Kite::SqlColumn<int> id{"id", "employees"};
                Kite::SqlColumn<int> manager_id{"manager_id", "employees"};
                Kite::SqlColumn<Kite::String> email{"email", "employees"};
                Kite::SqlColumn<bool> active{"active", "employees"};
                Kite::SqlColumn<double> salary{"salary", "employees"};
                Kite::SqlColumn<Kite::String> region{"region", "employees"};
                Kite::SqlColumn<Kite::String> created_at{"created_at", "employees"};

                struct Alias : Kite::SqlTableAlias<EmployeesTbl> {
                    constexpr Alias(const EmployeesTbl& base, Kite::StringView al) noexcept
                        : Kite::SqlTableAlias<EmployeesTbl>(base, al) {}
                    Kite::SqlColumn<int> id{baseTable().id.validatedName, validatedAlias()};
                    Kite::SqlColumn<int> manager_id{baseTable().manager_id.validatedName, validatedAlias()};
                    Kite::SqlColumn<Kite::String> email{baseTable().email.validatedName, validatedAlias()};
                    Kite::SqlColumn<bool> active{baseTable().active.validatedName, validatedAlias()};
                    Kite::SqlColumn<double> salary{baseTable().salary.validatedName, validatedAlias()};
                    Kite::SqlColumn<Kite::String> region{baseTable().region.validatedName, validatedAlias()};
                    Kite::SqlColumn<Kite::String> created_at{baseTable().created_at.validatedName, validatedAlias()};
                };
            };
            static constexpr EmployeesTbl employees{};
            std::uint64_t acc = 0;
            for (std::size_t i = 0; i < 25000; ++i)
            {
                const auto e = employees.as("e");
                const auto m = employees.as("m");
                const auto built = e.select(e.id, e.email, m.salary)
                    .join(m, m.manager_id == e.id)
                    .where(e.active == true && m.salary >= 100.5 && e.region == "eu-central")
                    .orderBy(m.created_at.desc()).limit(50).toSubquery();
                acc += static_cast<std::uint64_t>(built.sql.size() + built.params.size());
            }
            return acc;
        }}
    });

    // 8b. SQL overhead stage breakdown: AST construction vs SQL text serialization vs end-to-end (25k iterations)
    {
        struct UsersTbl : Kite::SqlTableBase<UsersTbl, Kite::SqlRecord, Kite::SqlRecord> {
            constexpr UsersTbl() noexcept : SqlTableBase("users u") {}
            Kite::SqlColumn<int> id{"id", "u"};
            Kite::SqlColumn<Kite::String> email{"email", "u"};
            Kite::SqlColumn<bool> active{"active", "u"};
            Kite::SqlColumn<Kite::String> region{"region", "u"};
        };
        struct OrdersTbl : Kite::SqlTableBase<OrdersTbl, Kite::SqlRecord, Kite::SqlRecord> {
            constexpr OrdersTbl() noexcept : SqlTableBase("orders o") {}
            Kite::SqlColumn<int> user_id{"user_id", "o"};
            Kite::SqlColumn<double> total{"total", "o"};
            Kite::SqlColumn<Kite::String> created_at{"created_at", "o"};
        };
        static constexpr UsersTbl u{};
        static constexpr OrdersTbl o{};

        const auto prebuiltAst = u.select(u.id, u.email, o.total)
            .join(o, o.user_id == u.id)
            .where(u.active == true && o.total >= 100.5 && u.region == "eu-central")
            .orderBy(o.created_at.desc()).limit(50);

        runSuite("8b. SQL pipeline stages (25k)", {
            {"Stage 1: AST build only", [&]() -> std::uint64_t {
                std::uint64_t acc = 0;
                for (std::size_t i = 0; i < 25000; ++i)
                {
                    auto ast = u.select(u.id, u.email, o.total)
                        .join(o, o.user_id == u.id)
                        .where(u.active == true && o.total >= 100.5 && u.region == "eu-central")
                        .orderBy(o.created_at.desc()).limit(50);
                    acc += static_cast<std::uint64_t>(ast.connectionName().size() + 1);
                }
                return acc;
            }},
            {"Stage 2: SQL emit only", [&]() -> std::uint64_t {
                std::uint64_t acc = 0;
                for (std::size_t i = 0; i < 25000; ++i)
                {
                    const auto built = prebuiltAst.toSubquery();
                    acc += static_cast<std::uint64_t>(built.sql.size() + built.params.size());
                }
                return acc;
            }},
            {"Stage 3: End-to-End (AST+emit)", [&]() -> std::uint64_t {
                std::uint64_t acc = 0;
                for (std::size_t i = 0; i < 25000; ++i)
                {
                    const auto built = u.select(u.id, u.email, o.total)
                        .join(o, o.user_id == u.id)
                        .where(u.active == true && o.total >= 100.5 && u.region == "eu-central")
                        .orderBy(o.created_at.desc()).limit(50).toSubquery();
                    acc += static_cast<std::uint64_t>(built.sql.size() + built.params.size());
                }
                return acc;
            }}
        });
    }

    // 8c. Identical self-join comparison and stage overhead breakdown (AST vs emit vs E2E)
    {
        struct EmployeesTbl : Kite::SqlTableBase<EmployeesTbl, Kite::SqlRecord, Kite::SqlRecord> {
            constexpr EmployeesTbl() noexcept : SqlTableBase("employees") {}
            Kite::SqlColumn<int> id{"id", "employees"};
            Kite::SqlColumn<int> manager_id{"manager_id", "employees"};
            Kite::SqlColumn<Kite::String> email{"email", "employees"};
            Kite::SqlColumn<bool> active{"active", "employees"};
            Kite::SqlColumn<double> salary{"salary", "employees"};
            Kite::SqlColumn<Kite::String> region{"region", "employees"};
            Kite::SqlColumn<Kite::String> created_at{"created_at", "employees"};

            struct Alias : Kite::SqlTableAlias<EmployeesTbl> {
                constexpr Alias(const EmployeesTbl& base, Kite::StringView al) noexcept
                    : Kite::SqlTableAlias<EmployeesTbl>(base, al) {}
                Kite::SqlColumn<int> id{baseTable().id.validatedName, validatedAlias()};
                Kite::SqlColumn<int> manager_id{baseTable().manager_id.validatedName, validatedAlias()};
                Kite::SqlColumn<Kite::String> email{baseTable().email.validatedName, validatedAlias()};
                Kite::SqlColumn<bool> active{baseTable().active.validatedName, validatedAlias()};
                Kite::SqlColumn<double> salary{baseTable().salary.validatedName, validatedAlias()};
                Kite::SqlColumn<Kite::String> region{baseTable().region.validatedName, validatedAlias()};
                Kite::SqlColumn<Kite::String> created_at{baseTable().created_at.validatedName, validatedAlias()};
            };
        };
        static constexpr EmployeesTbl employees{};
        const auto prebuiltE = employees.as("e");
        const auto prebuiltM = employees.as("m");
        const auto prebuiltSelfJoinAst = prebuiltE.select(prebuiltE.id, prebuiltE.email, prebuiltM.salary)
            .join(prebuiltM, prebuiltM.manager_id == prebuiltE.id)
            .where(prebuiltE.active == true && prebuiltM.salary >= 100.5 && prebuiltE.region == "eu-central")
            .orderBy(prebuiltM.created_at.desc()).limit(50);

        runSuite("8c. SQL self-join pipeline (25k)", {
            {"Qt QString (self-join)", [&]() -> std::uint64_t {
                std::uint64_t acc = 0;
                for (std::size_t i = 0; i < 25000; ++i)
                {
                    QStringList cols{QStringLiteral("e.id"), QStringLiteral("e.email"), QStringLiteral("m.salary")};
                    QStringList conds;
                    QVariantList params;
                    conds << QStringLiteral("e.active = ?");
                    params << true;
                    conds << QStringLiteral("m.salary >= ?");
                    params << 100.5;
                    conds << QStringLiteral("e.region = ?");
                    params << QStringLiteral("eu-central") << 50;
                    const QString sql = QStringLiteral("SELECT ") + cols.join(QStringLiteral(", ")) +
                                        QStringLiteral(" FROM employees e JOIN employees m ON m.manager_id = e.id WHERE ") +
                                        conds.join(QStringLiteral(" AND ")) +
                                        QStringLiteral(" ORDER BY m.created_at DESC LIMIT ?");
                    acc += static_cast<std::uint64_t>(sql.size() + params.size());
                }
                return acc;
            }},
            {"Self-join Stage 1: AST build", [&]() -> std::uint64_t {
                std::uint64_t acc = 0;
                for (std::size_t i = 0; i < 25000; ++i)
                {
                    const auto e = employees.as("e");
                    const auto m = employees.as("m");
                    auto ast = e.select(e.id, e.email, m.salary)
                        .join(m, m.manager_id == e.id)
                        .where(e.active == true && m.salary >= 100.5 && e.region == "eu-central")
                        .orderBy(m.created_at.desc()).limit(50);
                    acc += static_cast<std::uint64_t>(ast.connectionName().size() + 1);
                }
                return acc;
            }},
            {"Self-join Stage 2: SQL emit", [&]() -> std::uint64_t {
                std::uint64_t acc = 0;
                for (std::size_t i = 0; i < 25000; ++i)
                {
                    const auto built = prebuiltSelfJoinAst.toSubquery();
                    acc += static_cast<std::uint64_t>(built.sql.size() + built.params.size());
                }
                return acc;
            }},
            {"Self-join Stage 3: End-to-End", [&]() -> std::uint64_t {
                std::uint64_t acc = 0;
                for (std::size_t i = 0; i < 25000; ++i)
                {
                    const auto e = employees.as("e");
                    const auto m = employees.as("m");
                    const auto built = e.select(e.id, e.email, m.salary)
                        .join(m, m.manager_id == e.id)
                        .where(e.active == true && m.salary >= 100.5 && e.region == "eu-central")
                        .orderBy(m.created_at.desc()).limit(50).toSubquery();
                    acc += static_cast<std::uint64_t>(built.sql.size() + built.params.size());
                }
                return acc;
            }}
        });
    }

    // 9. Przetwarzanie tekstu: split + trim + filtracja (80k iteracji)
    const QString qtLine = QStringLiteral("  alpha_01 , beta_02 , gamma_03 , delta_04 , epsilon_05 , zeta_06  ");
    const std::string stdLine("  alpha_01 , beta_02 , gamma_03 , delta_04 , epsilon_05 , zeta_06  ");
    const Kite::String cuteLine("  alpha_01 , beta_02 , gamma_03 , delta_04 , epsilon_05 , zeta_06  ");

    runSuite("9. Text view tokenize (80k)", {
        {"Qt QStringView tokenize", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            const QStringView full(qtLine);
            for (std::size_t iter = 0; iter < 80000; ++iter)
            {
                qsizetype start = 0;
                while (start <= full.size())
                {
                    const qsizetype comma = full.indexOf(u',', start);
                    QStringView part = (comma < 0) ? full.mid(start) : full.mid(start, comma - start);
                    part = part.trimmed();
                    if (part.startsWith(u"gamma_") || part.startsWith(u"zeta_"))
                        acc += static_cast<std::uint64_t>(part.size());
                    if (comma < 0)
                        break;
                    start = comma + 1;
                }
            }
            return acc;
        }},
        {"STD string_view tokenize", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            const std::string_view full(stdLine);
            for (std::size_t iter = 0; iter < 80000; ++iter)
            {
                std::size_t start = 0;
                while (start <= full.size())
                {
                    const std::size_t comma = full.find(',', start);
                    std::string_view part = (comma == std::string_view::npos) ? full.substr(start) : full.substr(start, comma - start);
                    while (!part.empty() && (part.front() == ' ' || part.front() == '\t'))
                        part.remove_prefix(1);
                    while (!part.empty() && (part.back() == ' ' || part.back() == '\t'))
                        part.remove_suffix(1);
                    if (part.starts_with("gamma_") || part.starts_with("zeta_"))
                        acc += static_cast<std::uint64_t>(part.size());
                    if (comma == std::string_view::npos)
                        break;
                    start = comma + 1;
                }
            }
            return acc;
        }},
        {"Kite::StringView tokenize", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            const Kite::StringView full = cuteLine.view();
            for (std::size_t iter = 0; iter < 80000; ++iter)
            {
                Kite::sizetype start = 0;
                while (start <= full.size())
                {
                    const Kite::sizetype comma = full.indexOf(',', start);
                    Kite::StringView part = (comma == Kite::StringView::npos) ? full.mid(start) : full.mid(start, comma - start);
                    part = part.trimmed();
                    if (part.startsWith("gamma_") || part.startsWith("zeta_"))
                        acc += static_cast<std::uint64_t>(part.size());
                    if (comma == Kite::StringView::npos)
                        break;
                    start = comma + 1;
                }
            }
            return acc;
        }}
    });
    std::cout << "--- PART 3: Memory Footprint (sizeof + C++ operator new Heap Bytes for N=0, 1k, 100k) ---\n";
    std::cout << "Note: Qt5 QArrayData/QMapData allocate raw payloads via std::malloc (outside C++ operator new),\n"
              << "      so Qt heap column shows only C++ operator new allocations while STD & Kite show 100% of heap bytes.\n\n";
    std::cout << "Empty stack object sizeof:\n";
    std::cout << "  String     : QString = " << sizeof(QString) << " B | std::string   = " << sizeof(std::string) << " B | Kite::String    = " << sizeof(Kite::String) << " B\n";
    std::cout << "  ByteArray  : QByteArray = " << sizeof(QByteArray) << " B | std::vector   = " << sizeof(std::vector<std::uint8_t>) << " B | Kite::ByteArray = " << sizeof(Kite::ByteArray) << " B\n";
    std::cout << "  List<u64>  : QList<u64> = " << sizeof(QList<std::uint64_t>) << " B | std::vector   = " << sizeof(std::vector<std::uint64_t>) << " B | Kite::List<u64> = " << sizeof(Kite::List<Kite::uint64>) << " B\n";
    std::cout << "  Hash<S,u64>: QHash      = " << sizeof(QHash<QString, std::uint64_t>) << " B | unordered_map = " << sizeof(std::unordered_map<std::string, std::uint64_t>) << " B | Kite::HashMap   = " << sizeof(Kite::HashMap<Kite::String, Kite::uint64>) << " B\n";
    std::cout << "  Map<S,u64> : QMap       = " << sizeof(QMap<QString, std::uint64_t>) << " B | std::map      = " << sizeof(std::map<std::string, std::uint64_t>) << " B | Kite::Map       = " << sizeof(Kite::Map<Kite::String, Kite::uint64>) << " B\n\n";

    auto printHeapDiff = [](const char* label, std::size_t qtBytes, std::size_t stdBytes, std::size_t cuteBytes) {
        const double ratioQt = (qtBytes > 0) ? (static_cast<double>(cuteBytes) / static_cast<double>(qtBytes)) : 1.0;
        const double ratioStd = (stdBytes > 0) ? (static_cast<double>(cuteBytes) / static_cast<double>(stdBytes)) : 1.0;
        std::cout << std::left << std::setw(32) << label
                  << "Qt: " << std::right << std::setw(9) << qtBytes << " B"
                  << " | STD: " << std::setw(9) << stdBytes << " B"
                  << " | Kite: " << std::setw(9) << cuteBytes << " B"
                  << " | Kite/Qt: " << std::fixed << std::setprecision(2) << ratioQt << "x"
                  << " | Kite/STD: " << std::setprecision(2) << ratioStd << "x\n";
    };

    // N = 0 (puste kontenery)
    {
        const std::size_t b0 = g_liveBytes.load(std::memory_order_seq_cst);
        QList<std::uint64_t> qL;
        QHash<QString, std::uint64_t> qH;
        QMap<QString, std::uint64_t> qM;
        doNotOptimize(qL);
        doNotOptimize(qH);
        doNotOptimize(qM);
        const std::size_t qtEmpty = g_liveBytes.load(std::memory_order_seq_cst) - b0;

        const std::size_t bS = g_liveBytes.load(std::memory_order_seq_cst);
        std::vector<std::uint64_t> sL;
        std::unordered_map<std::string, std::uint64_t> sH;
        std::map<std::string, std::uint64_t> sM;
        doNotOptimize(sL);
        doNotOptimize(sH);
        doNotOptimize(sM);
        const std::size_t stdEmpty = g_liveBytes.load(std::memory_order_seq_cst) - bS;

        const std::size_t b1 = g_liveBytes.load(std::memory_order_seq_cst);
        Kite::List<Kite::uint64> cL;
        Kite::HashMap<Kite::String, Kite::uint64> cH;
        Kite::Map<Kite::String, Kite::uint64> cM;
        doNotOptimize(cL);
        doNotOptimize(cH);
        doNotOptimize(cM);
        const std::size_t cuteEmpty = g_liveBytes.load(std::memory_order_seq_cst) - b1;
        printHeapDiff("Empty (List+Hash+Map, N=0)", qtEmpty, stdEmpty, cuteEmpty);
    }

    // N = 1 000 oraz N = 100 000
    for (const std::size_t nElems : {std::size_t(1000), std::size_t(100000)})
    {
        const std::string tag = "N=" + std::to_string(nElems);

        // List<uint64>
        std::size_t qtListBytes = 0;
        std::size_t cuteListBytes = 0;
        {
            const std::size_t b0 = g_liveBytes.load(std::memory_order_seq_cst);
            QList<std::uint64_t> qL;
            qL.reserve(static_cast<qsizetype>(nElems));
            for (std::size_t i = 0; i < nElems; ++i)
                qL.append(i);
            doNotOptimize(qL);
            qtListBytes = g_liveBytes.load(std::memory_order_seq_cst) - b0;
        }
        {
            const std::size_t b0 = g_liveBytes.load(std::memory_order_seq_cst);
            Kite::List<Kite::uint64> cL;
            cL.reserve(nElems);
            for (std::size_t i = 0; i < nElems; ++i)
                cL.append(i);
            doNotOptimize(cL);
            cuteListBytes = g_liveBytes.load(std::memory_order_seq_cst) - b0;
        }
        std::size_t stdListBytes = 0;
        {
            const std::size_t b0 = g_liveBytes.load(std::memory_order_seq_cst);
            std::vector<std::uint64_t> sL;
            sL.reserve(nElems);
            for (std::size_t i = 0; i < nElems; ++i)
                sL.push_back(i);
            doNotOptimize(sL);
            stdListBytes = g_liveBytes.load(std::memory_order_seq_cst) - b0;
        }
        printHeapDiff(("List<uint64> (" + tag + ")").c_str(), qtListBytes, stdListBytes, cuteListBytes);

        // Hash<String, uint64> (48-byte keys outside SSO)
        std::size_t qtHashBytes = 0;
        std::size_t cuteHashBytes = 0;
        std::size_t stdHashBytes = 0;
        {
            const std::size_t b0 = g_liveBytes.load(std::memory_order_seq_cst);
            QHash<QString, std::uint64_t> qH;
            qH.reserve(static_cast<qsizetype>(nElems));
            for (std::size_t i = 0; i < nElems; ++i)
            {
                const std::string k = "tenant.prod.eu.service.worker_instance_" + std::to_string(i);
                qH.insert(QString::fromUtf8(k.data(), static_cast<qsizetype>(k.size())), i);
            }
            doNotOptimize(qH);
            qtHashBytes = g_liveBytes.load(std::memory_order_seq_cst) - b0;
        }
        {
            const std::size_t b0 = g_liveBytes.load(std::memory_order_seq_cst);
            std::unordered_map<std::string, std::uint64_t> sH;
            sH.reserve(nElems);
            for (std::size_t i = 0; i < nElems; ++i)
            {
                std::string k = "tenant.prod.eu.service.worker_instance_" + std::to_string(i);
                sH.emplace(std::move(k), i);
            }
            doNotOptimize(sH);
            stdHashBytes = g_liveBytes.load(std::memory_order_seq_cst) - b0;
        }
        {
            const std::size_t b0 = g_liveBytes.load(std::memory_order_seq_cst);
            Kite::HashMap<Kite::String, Kite::uint64> cH;
            cH.reserve(nElems);
            for (std::size_t i = 0; i < nElems; ++i)
            {
                const std::string k = "tenant.prod.eu.service.worker_instance_" + std::to_string(i);
                cH.insert(Kite::String(k), i);
            }
            doNotOptimize(cH);
            cuteHashBytes = g_liveBytes.load(std::memory_order_seq_cst) - b0;
        }
        printHeapDiff(("Hash<String,u64> (" + tag + ")").c_str(), qtHashBytes, stdHashBytes, cuteHashBytes);

        // Map<String, uint64>
        std::size_t qtMapBytes = 0;
        std::size_t cuteMapBytes = 0;
        std::size_t stdMapBytes = 0;
        {
            const std::size_t b0 = g_liveBytes.load(std::memory_order_seq_cst);
            QMap<QString, std::uint64_t> qM;
            for (std::size_t i = 0; i < nElems; ++i)
            {
                const std::string k = "tenant.prod.eu.service.worker_instance_" + std::to_string(i);
                qM.insert(QString::fromUtf8(k.data(), static_cast<qsizetype>(k.size())), i);
            }
            doNotOptimize(qM);
            qtMapBytes = g_liveBytes.load(std::memory_order_seq_cst) - b0;
        }
        {
            const std::size_t b0 = g_liveBytes.load(std::memory_order_seq_cst);
            std::map<std::string, std::uint64_t> sM;
            for (std::size_t i = 0; i < nElems; ++i)
            {
                std::string k = "tenant.prod.eu.service.worker_instance_" + std::to_string(i);
                sM.emplace(std::move(k), i);
            }
            doNotOptimize(sM);
            stdMapBytes = g_liveBytes.load(std::memory_order_seq_cst) - b0;
        }
        {
            const std::size_t b0 = g_liveBytes.load(std::memory_order_seq_cst);
            Kite::Map<Kite::String, Kite::uint64> cM;
            for (std::size_t i = 0; i < nElems; ++i)
            {
                const std::string k = "tenant.prod.eu.service.worker_instance_" + std::to_string(i);
                cM.insert(Kite::String(k), i);
            }
            doNotOptimize(cM);
            cuteMapBytes = g_liveBytes.load(std::memory_order_seq_cst) - b0;
        }
        printHeapDiff(("Map<String,u64> (" + tag + ")").c_str(), qtMapBytes, stdMapBytes, cuteMapBytes);
        std::cout << "\n";
    }

    return 0;
}
