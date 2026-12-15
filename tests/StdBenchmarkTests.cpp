#include <Kite/Core.h>
#include <Kite/Json.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(_MSC_VER)
#include <intrin.h>
#include <malloc.h>
#endif

namespace
{
    inline std::atomic<std::size_t> g_allocCount{0};
    inline std::atomic<bool> g_trackAllocs{false};

    void* allocTracked(std::size_t size, std::size_t alignment) noexcept
    {
        if (g_trackAllocs.load(std::memory_order_relaxed))
            g_allocCount.fetch_add(1, std::memory_order_relaxed);
        if (size == 0)
            size = 1;
        if (alignment <= alignof(std::max_align_t))
            return std::malloc(size);
#if defined(_WIN32)
        return _aligned_malloc(size, alignment);
#else
        const std::size_t effAlign = (alignment < sizeof(void*)) ? sizeof(void*) : alignment;
        const std::size_t padded = (size + effAlign - 1) & ~(effAlign - 1);
        void* ptr = nullptr;
        if (posix_memalign(&ptr, effAlign, padded) != 0)
            return nullptr;
        return ptr;
#endif
    }

    void freeTracked(void* ptr, std::size_t alignment) noexcept
    {
        if (!ptr)
            return;
#if defined(_WIN32)
        if (alignment > alignof(std::max_align_t))
        {
            _aligned_free(ptr);
            return;
        }
#else
        (void)alignment;
#endif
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

void operator delete(void* ptr) noexcept { freeTracked(ptr, alignof(std::max_align_t)); }
void operator delete[](void* ptr) noexcept { freeTracked(ptr, alignof(std::max_align_t)); }
void operator delete(void* ptr, std::size_t) noexcept { freeTracked(ptr, alignof(std::max_align_t)); }
void operator delete[](void* ptr, std::size_t) noexcept { freeTracked(ptr, alignof(std::max_align_t)); }
void operator delete(void* ptr, std::align_val_t al) noexcept { freeTracked(ptr, static_cast<std::size_t>(al)); }
void operator delete[](void* ptr, std::align_val_t al) noexcept { freeTracked(ptr, static_cast<std::size_t>(al)); }
void operator delete(void* ptr, std::size_t, std::align_val_t al) noexcept { freeTracked(ptr, static_cast<std::size_t>(al)); }
void operator delete[](void* ptr, std::size_t, std::align_val_t al) noexcept { freeTracked(ptr, static_cast<std::size_t>(al)); }
void operator delete(void* ptr, const std::nothrow_t&) noexcept { freeTracked(ptr, alignof(std::max_align_t)); }
void operator delete[](void* ptr, const std::nothrow_t&) noexcept { freeTracked(ptr, alignof(std::max_align_t)); }
void operator delete(void* ptr, std::align_val_t al, const std::nothrow_t&) noexcept { freeTracked(ptr, static_cast<std::size_t>(al)); }
void operator delete[](void* ptr, std::align_val_t al, const std::nothrow_t&) noexcept { freeTracked(ptr, static_cast<std::size_t>(al)); }

using namespace Kite;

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

    std::vector<VariantStats> runSuite(const char* scenario, const std::vector<VariantSpec>& variants,
                                       int warmupRounds = 4, int measureRounds = 21)
    {
        const std::size_t n = variants.size();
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

        const double baseMed = out.empty() ? 1.0 : out[0].medianMs;
        for (const auto& s : out)
        {
            const double ratio = (baseMed > 0.0) ? (s.medianMs / baseMed) : 1.0;
            std::cout << std::left << std::setw(30) << scenario
                      << std::setw(28) << s.name
                      << std::right << std::setw(8) << std::fixed << std::setprecision(3) << s.medianMs << " ms"
                      << std::setw(8) << std::setprecision(3) << s.p90Ms << " ms"
                      << std::setw(8) << std::setprecision(3) << s.minMs << " ms"
                      << std::setw(7) << std::setprecision(2) << ratio << "x"
                      << std::setw(10) << s.maxAllocs << " allocs\n";
        }
        std::cout << "\n";
        return out;
    }
} // namespace
int main()
{
    constexpr std::size_t kCount = 30000;
    constexpr std::size_t kHashRounds = 8;
    constexpr std::size_t kTreeRounds = 4;

    std::vector<std::string> stdKeys;
    std::vector<String> cuteKeys;
    stdKeys.reserve(kCount);
    cuteKeys.reserve(kCount);
    for (std::size_t i = 0; i < kCount; ++i)
    {
        std::string k = "service.cluster.node.region_eu_central_01.endpoint_key_" + std::to_string(i);
        cuteKeys.emplace_back(k);
        stdKeys.emplace_back(std::move(k));
    }

    std::unordered_map<std::string, std::uint64_t> stlHash;
    stlHash.reserve(kCount);
    HashMap<String, std::uint64_t> cuteHash;
    cuteHash.reserve(kCount);
    for (std::size_t i = 0; i < kCount; ++i)
    {
        stlHash.emplace(stdKeys[i], i + 1u);
        cuteHash.insert(cuteKeys[i], i + 1u);
    }

    const auto& cuteRawMap = cuteHash.toStdUnorderedMap();
    std::cout << "=== Kite vs STL vs Mixed Benchmark (N=" << kCount << ", keys > SSO, 4 warmup + 21 rotated runs) ===\n";
    std::cout << "HashMap meta: STL(hash=std::hash<std::string>, buckets=" << stlHash.bucket_count()
              << ", lf=" << std::fixed << std::setprecision(2) << stlHash.load_factor()
              << ") | Kite(hash=TransparentHash<String>->std::hash<std::string_view>, buckets="
              << cuteRawMap.bucket_count() << ", lf=" << cuteRawMap.load_factor() << ")\n";
    std::cout << "TreeMap meta: STL(std::map RB-tree, less<std::string>) | Kite(Map<String> RB-tree, TransparentLess<String>)\n\n";

    std::cout << std::left << std::setw(30) << "Scenario" << std::setw(28) << "Variant"
              << std::right << std::setw(11) << "Median" << std::setw(11) << "p90" << std::setw(11) << "Min"
              << std::setw(8) << "vs STL" << std::setw(17) << "Max Allocs\n"
              << std::string(116, '-') << "\n";

    // 1. HashMap find (240k lookups)
    const auto hStats = runSuite("1. HashMap find (240k)", {
        {"STL unordered_map", [&]() -> std::uint64_t {
            std::uint64_t s = 0;
            for (std::size_t r = 0; r < kHashRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = stlHash.find(stdKeys[i]); it != stlHash.end())
                        s += it->second;
            return s;
        }},
        {"Kite HashMap", [&]() -> std::uint64_t {
            std::uint64_t s = 0;
            for (std::size_t r = 0; r < kHashRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = cuteHash.find(cuteKeys[i]); it != cuteHash.end())
                        s += it->second;
            return s;
        }},
        {"Mixed zero-copy (sv)", [&]() -> std::uint64_t {
            std::uint64_t s = 0;
            for (std::size_t r = 0; r < kHashRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = cuteHash.find(std::string_view(stdKeys[i])); it != cuteHash.end())
                        s += it->second;
            return s;
        }},
        {"Mixed copy (String(str))", [&]() -> std::uint64_t {
            std::uint64_t s = 0;
            for (std::size_t r = 0; r < kHashRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = cuteHash.find(String(stdKeys[i])); it != cuteHash.end())
                        s += it->second;
            return s;
        }}
    });
    if (hStats[0].checksum != hStats[1].checksum || hStats[0].checksum != hStats[2].checksum ||
        hStats[0].checksum != hStats[3].checksum || hStats[2].maxAllocs != 0)
        return 1;

    // 2. Tree Map find (120k lookups)
    std::map<std::string, std::uint64_t> stlTree;
    Map<String, std::uint64_t> cuteTree;
    for (std::size_t i = 0; i < kCount; ++i)
    {
        stlTree.emplace(stdKeys[i], i + 7u);
        cuteTree.insert(cuteKeys[i], i + 7u);
    }

    const auto tStats = runSuite("2. Tree Map find (120k)", {
        {"STL std::map", [&]() -> std::uint64_t {
            std::uint64_t s = 0;
            for (std::size_t r = 0; r < kTreeRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = stlTree.find(stdKeys[i]); it != stlTree.end())
                        s += it->second;
            return s;
        }},
        {"Kite Map<String>", [&]() -> std::uint64_t {
            std::uint64_t s = 0;
            for (std::size_t r = 0; r < kTreeRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = cuteTree.find(cuteKeys[i]); it != cuteTree.end())
                        s += it->second;
            return s;
        }},
        {"Mixed zero-copy (sv)", [&]() -> std::uint64_t {
            std::uint64_t s = 0;
            for (std::size_t r = 0; r < kTreeRounds; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = cuteTree.find(std::string_view(stdKeys[i])); it != cuteTree.end())
                        s += it->second;
            return s;
        }}
    });
    if (tStats[0].checksum != tStats[1].checksum || tStats[0].checksum != tStats[2].checksum || tStats[2].maxAllocs != 0)
        return 2;

    // 3. Text views: split + trim + prefix (symmetric view creation before loop)
    const std::string stdCsv =
        "  alpha_token_001 , beta_token_002 , gamma_token_003 , delta_token_004 , epsilon_token_005 , zeta_token_006  ";
    const String cuteCsv(stdCsv);

    const auto vStats = runSuite("3. Text view parse (120k)", {
        {"STL std::string_view", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            const std::string_view full(stdCsv);
            for (std::size_t iter = 0; iter < 120000; ++iter)
            {
                std::size_t start = 0;
                while (start <= full.size())
                {
                    const std::size_t comma = full.find(',', start);
                    std::string_view part = (comma == std::string_view::npos) ? full.substr(start) : full.substr(start, comma - start);
                    while (!part.empty() && part.front() == ' ') part.remove_prefix(1);
                    while (!part.empty() && part.back() == ' ') part.remove_suffix(1);
                    if (part.starts_with("gamma_") || part.starts_with("zeta_")) acc += part.size();
                    if (comma == std::string_view::npos) break;
                    start = comma + 1;
                }
            }
            return acc;
        }},
        {"Kite StringView", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            const StringView full = cuteCsv.view();
            for (std::size_t iter = 0; iter < 120000; ++iter)
            {
                sizetype start = 0;
                while (start <= full.size())
                {
                    const sizetype comma = full.indexOf(',', start);
                    StringView part = (comma == StringView::npos) ? full.mid(start) : full.mid(start, comma - start);
                    part = part.trimmed();
                    if (part.startsWith("gamma_") || part.startsWith("zeta_")) acc += part.size();
                    if (comma == StringView::npos) break;
                    start = comma + 1;
                }
            }
            return acc;
        }},
        {"Mixed std<->Kite view", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            const StringView full(stdCsv);
            for (std::size_t iter = 0; iter < 120000; ++iter)
            {
                sizetype start = 0;
                while (start <= full.size())
                {
                    const sizetype comma = full.indexOf(',', start);
                    StringView part = (comma == StringView::npos) ? full.mid(start) : full.mid(start, comma - start);
                    const std::string_view sv = part.trimmed().view();
                    if (sv.starts_with("gamma_") || sv.starts_with("zeta_")) acc += sv.size();
                    if (comma == StringView::npos) break;
                    start = comma + 1;
                }
            }
            return acc;
        }}
    });
    if (vStats[0].checksum != vStats[1].checksum || vStats[0].checksum != vStats[2].checksum || vStats[2].maxAllocs != 0)
        return 3;

    // 4. L2/L3 cache-resident buffer (32768 x uint64 = 256 KB, 256 iterations): native vs std::span interop
    std::vector<std::uint64_t> stlVec(32768, 3u);
    List<std::uint64_t> cuteList(stlVec);
    auto sumSpan = [](std::span<const std::uint64_t> s) noexcept -> std::uint64_t {
        std::uint64_t total = 0;
        for (std::uint64_t x : s) total += x;
        return total;
    };

    const auto sStats = runSuite("4. L2/L3 Span sum (256 KB)", {
        {"Native: STL vector->span", [&]() -> std::uint64_t {
            std::uint64_t t = 0;
            for (int r = 0; r < 256; ++r) t += sumSpan(std::span<const std::uint64_t>(stlVec));
            return t;
        }},
        {"Native: Kite List range-for", [&]() -> std::uint64_t {
            std::uint64_t t = 0;
            for (int r = 0; r < 256; ++r)
                for (std::uint64_t x : cuteList) t += x;
            return t;
        }},
        {"Interop: List::toStdSpan()", [&]() -> std::uint64_t {
            std::uint64_t t = 0;
            for (int r = 0; r < 256; ++r) t += sumSpan(cuteList.toStdSpan());
            return t;
        }}
    });
    if (sStats[0].checksum != sStats[1].checksum || sStats[0].checksum != sStats[2].checksum || sStats[2].maxAllocs != 0)
        return 4;

    return 0;
}

#if 0

    // 2. Tree Map find (120k lookups)
    std::map<std::string, std::uint64_t> stlTree;
    Map<String, std::uint64_t> cuteTree;
    for (std::size_t i = 0; i < kCount; ++i)
    {
        stlTree.emplace(stdKeys[i], i + 7u);
        cuteTree.insert(cuteKeys[i], i + 7u);
    }

    const auto tStats = runSuite("2. Tree Map find (120k)", {
        {"STL std::map (native)", [&]() -> std::uint64_t {
            std::uint64_t s = 0;
            for (std::size_t r = 0; r < 4; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = stlTree.find(stdKeys[i]); it != stlTree.end())
                        s += it->second;
            return s;
        }},
        {"Kite Map<String> (native)", [&]() -> std::uint64_t {
            std::uint64_t s = 0;
            for (std::size_t r = 0; r < 4; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = cuteTree.find(cuteKeys[i]); it != cuteTree.end())
                        s += it->second;
            return s;
        }},
        {"Mixed zero-copy (sv)", [&]() -> std::uint64_t {
            std::uint64_t s = 0;
            for (std::size_t r = 0; r < 4; ++r)
                for (std::size_t i = 0; i < kCount; ++i)
                    if (auto it = cuteTree.find(std::string_view(stdKeys[i])); it != cuteTree.end())
                        s += it->second;
            return s;
        }}
    });

    if (tStats[0].checksum != tStats[1].checksum ||
        tStats[0].checksum != tStats[2].checksum ||
        tStats[2].maxAllocs != 0)
        return 2;
    // 3. Symmetric text views test (all views created once before loop)
    const std::string stdCsv =
        "  alpha_token_001 , beta_token_002 , gamma_token_003 , delta_token_004 , epsilon_token_005 , zeta_token_006  ";
    const String cuteCsv(stdCsv);
    const std::string_view stlFullView(stdCsv);
    const StringView cuteFullView = cuteCsv.view();
    const StringView mixedFullView(stdCsv);

    const auto vStats = runSuite("3. Text view parse (120k)", {
        {"STL std::string_view", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            for (std::size_t iter = 0; iter < 120000; ++iter)
            {
                std::size_t start = 0;
                while (start <= stlFullView.size())
                {
                    const std::size_t comma = stlFullView.find(',', start);
                    std::string_view part = (comma == std::string_view::npos)
                                                ? stlFullView.substr(start)
                                                : stlFullView.substr(start, comma - start);
                    while (!part.empty() && part.front() == ' ') part.remove_prefix(1);
                    while (!part.empty() && part.back() == ' ') part.remove_suffix(1);
                    if (part.starts_with("gamma_") || part.starts_with("zeta_")) acc += part.size();
                    if (comma == std::string_view::npos) break;
                    start = comma + 1;
                }
            }
            return acc;
        }},
        {"Kite StringView (native)", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            for (std::size_t iter = 0; iter < 120000; ++iter)
            {
                sizetype start = 0;
                while (start <= cuteFullView.size())
                {
                    const sizetype comma = cuteFullView.indexOf(',', start);
                    StringView part = (comma == StringView::npos)
                                          ? cuteFullView.mid(start)
                                          : cuteFullView.mid(start, comma - start);
                    part = part.trimmed();
                    if (part.startsWith("gamma_") || part.startsWith("zeta_")) acc += part.size();
                    if (comma == StringView::npos) break;
                    start = comma + 1;
                }
            }
            return acc;
        }},
        {"Mixed std<->Kite view", [&]() -> std::uint64_t {
            std::uint64_t acc = 0;
            for (std::size_t iter = 0; iter < 120000; ++iter)
            {
                sizetype start = 0;
                while (start <= mixedFullView.size())
                {
                    const sizetype comma = mixedFullView.indexOf(',', start);
                    StringView part = (comma == StringView::npos)
                                          ? mixedFullView.mid(start)
                                          : mixedFullView.mid(start, comma - start);
                    const std::string_view sv = part.trimmed().view();
                    if (sv.starts_with("gamma_") || sv.starts_with("zeta_")) acc += sv.size();
                    if (comma == StringView::npos) break;
                    start = comma + 1;
                }
            }
            return acc;
        }}
    });

    if (vStats[0].checksum != vStats[1].checksum ||
        vStats[0].checksum != vStats[2].checksum ||
        vStats[2].maxAllocs != 0)
        return 3;

    // 4. Cache-resident Span (32 768 elems = 256 KB w L2/L3 cache x 256 rund = 8.39M elems)
    constexpr std::size_t kCacheElems = 32768;
    constexpr int kCachePasses = 256;
    std::vector<std::uint64_t> stlVec(kCacheElems, 3u);
    List<std::uint64_t> cuteList(stlVec);

    auto sumSpan = [](std::span<const std::uint64_t> s) noexcept -> std::uint64_t {
        std::uint64_t total = 0;
        for (std::uint64_t x : s) total += x;
        return total;
    };

    const auto sStats = runSuite("4. L2/L3 Span sum (8.4M)", {
        {"STL vector -> span (native)", [&]() -> std::uint64_t {
            std::uint64_t t = 0;
            for (int r = 0; r < kCachePasses; ++r)
                t += sumSpan(std::span<const std::uint64_t>(stlVec));
            return t;
        }},
        {"Kite List range-for (native)", [&]() -> std::uint64_t {
            std::uint64_t t = 0;
            for (int r = 0; r < kCachePasses; ++r)
                for (std::uint64_t x : cuteList) t += x;
            return t;
        }},
        {"Mixed List::toStdSpan()", [&]() -> std::uint64_t {
            std::uint64_t t = 0;
            for (int r = 0; r < kCachePasses; ++r)
                t += sumSpan(cuteList.toStdSpan());
            return t;
        }}
    });

    if (sStats[0].checksum != sStats[1].checksum ||
        sStats[0].checksum != sStats[2].checksum ||
        sStats[2].maxAllocs != 0)
        return 4;

    return 0;
}
#endif
