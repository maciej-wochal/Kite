// SPDX-License-Identifier: Apache-2.0
#include <Kite/Kite.h>
#include "TestAssert.h"
#include <cstdio>

using namespace Kite;

namespace
{
    double timerMs(const ElapsedTimer& timer)
    {
        return static_cast<double>(timer.nsecsElapsed()) / 1000000.0;
    }

    void runFlatHashMapPerfAndChurn()
    {
        constexpr int N = 50000;
        List<String> keys;
        keys.reserve(N);
        for (int i = 0; i < N; ++i)
            keys.append("kite_perf_key_long_prefix_" + String::number(i) + "_payload");

        ElapsedTimer timer;
        timer.start();
        FlatHashMap<String, int> map;
        map.reserve(N);
        for (int i = 0; i < N; ++i)
            map.insert(keys[i], i);
        const double insertMs = timerMs(timer);

        timer.restart();
        int64 sum = 0;
        for (int r = 0; r < 4; ++r)
        {
            for (int i = 0; i < N; ++i)
            {
                const auto it = map.find(keys[i].view());
                assert(it != map.end());
                sum += it->second;
            }
        }
        const double lookupMs = timerMs(timer);
        assert(sum == 4LL * (static_cast<int64>(N) * (N - 1) / 2));

        timer.restart();
        for (int i = 0; i < N; i += 2)
            assert(map.remove(keys[i].view()));
        assert(map.size() == N / 2);

        for (int i = 0; i < N; i += 2)
            map.insert(keys[i], i * 10);
        assert(map.size() == N);

        for (int i = 0; i < N; ++i)
        {
            const auto it = map.find(keys[i].view());
            assert(it != map.end() && it->second == ((i % 2 == 0) ? i * 10 : i));
        }
        const double churnMs = timerMs(timer);

        std::printf("[1] FlatHashMap (N=%d): insert=%.2f ms | 200k zero-copy lookup=%.2f ms (%.2f Mops/s) | churn=%.2f ms\n",
                    N, insertMs, lookupMs, (4.0 * N) / (lookupMs * 1000.0), churnMs);
    }

    void runRingBufferStreamingStress()
    {
        constexpr sizetype Cap = 65536;
        constexpr uint64 Total = 16ULL * 1024ULL * 1024ULL;
        ByteRingBuffer ring(Cap);
        ByteArray wBuf(4096, '\0'), rBuf(4096, '\0');
        RandomGenerator rng(uint64{0xC0FFEE123456789ULL});

        uint64 written = 0, read = 0, wSum = 0, rSum = 0;
        uint8 seq = 0;
        ElapsedTimer timer;
        timer.start();
        while (read < Total)
        {
            if (written < Total && ring.freeSpace() > 0)
            {
                const sizetype maxW = static_cast<sizetype>(std::min<uint64>(Total - written, std::min<sizetype>(4096, ring.freeSpace())));
                const sizetype req = (maxW <= 1) ? maxW : static_cast<sizetype>(1 + (rng.generate64() % static_cast<uint64>(maxW)));
                uint8* dst = reinterpret_cast<uint8*>(wBuf.data());
                for (sizetype i = 0; i < req; ++i)
                {
                    dst[i] = seq++;
                    wSum += dst[i];
                }
                assert(ring.writeBytes(Span<const uint8>(dst, req)) == req);
                written += req;
            }
            if (!ring.isEmpty())
            {
                const sizetype maxR = std::min<sizetype>(4096, ring.available());
                const sizetype req = (maxR <= 1) ? maxR : static_cast<sizetype>(1 + (rng.generate64() % static_cast<uint64>(maxR)));
                uint8* src = reinterpret_cast<uint8*>(rBuf.data());
                assert(ring.readBytes(Span<uint8>(src, req)) == req);
                for (sizetype i = 0; i < req; ++i)
                    rSum += src[i];
                read += req;
            }
        }
        const double ms = timerMs(timer);
        assert(ring.isEmpty() && wSum == rSum);
        std::printf("[2] ByteRingBuffer (16 MB variable chunks): %.2f ms (%.1f MB/s)\n",
                    ms, (static_cast<double>(Total) / (1024.0 * 1024.0)) / (ms / 1000.0));
    }
    void runConcurrencyStress()
    {
        constexpr int Workers = 8, Tasks = 4000;
        ThreadPool pool(Workers);
        Mutex mtx;
        FlatHashMap<int, int> counts;
        counts.reserve(256);
        RateLimiter limiter(1000000.0, 1000000.0);
        AtomicInt done{0};

        ElapsedTimer timer;
        timer.start();
        List<Future<int>> futures;
        futures.reserve(Tasks);
        for (int i = 0; i < Tasks; ++i)
        {
            futures.append(Async(pool, [&, i]() -> int {
                (void)limiter.tryAcquire(1.0);
                const int b = i % 128;
                {
                    MutexLocker lock(&mtx);
                    if (auto it = counts.find(b); it != counts.end())
                        it->second += 1;
                    else
                        counts.insert(b, 1);
                }
                done.fetch_add(1);
                return b;
            }));
        }
        int64 bSum = 0;
        for (int i = 0; i < Tasks; ++i)
            bSum += futures[i].get();
        assert(pool.waitForDone(5000) && done.load() == Tasks && bSum >= 0);

        int total = 0;
        for (int b = 0; b < 128; ++b)
        {
            const auto it = counts.find(b);
            assert(it != counts.end());
            total += it->second;
        }
        assert(total == Tasks);
        const double ms = timerMs(timer);
        std::printf("[3] ThreadPool + Async (%d tasks, %d threads): %.2f ms (%.1f kTasks/s)\n",
                    Tasks, Workers, ms, Tasks / ms);
    }

    void runHttpServerLoadStress()
    {
        HttpServer server;
        server.setThreadPoolSize(4);
        AtomicInt handled{0};
        server.get("/ping", [&](const HttpRequest& req) -> HttpResponse {
            handled.fetch_add(1);
            return HttpResponse::ok("pong:" + req.param("id"), "text/plain");
        });
        server.post("/echo", [&](const HttpRequest& req) -> HttpResponse {
            handled.fetch_add(1);
            return HttpResponse::ok(req.body().toString(), "application/octet-stream");
        });
        assert(server.listen(HostAddress::LocalHost, 0));
        const uint16 port = server.serverPort();

        constexpr int Clients = 6, Reqs = 40;
        AtomicInt ok{0};
        ThreadPool clientPool(Clients);
        List<Future<void>> list;
        ElapsedTimer timer;
        timer.start();
        for (int c = 0; c < Clients; ++c)
        {
            list.append(Async(clientPool, [&, c]() {
                for (int r = 0; r < Reqs; ++r)
                {
                    TcpSocket sock;
                    if (!sock.connectToHost(HostAddress::LocalHost, port, 2000))
                        continue;
                    String raw, suffix;
                    if ((r & 1) == 0)
                    {
                        const String id = String::number(c * 1000 + r);
                        raw = "GET /ping?id=" + id + " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
                        suffix = "pong:" + id;
                    }
                    else
                    {
                        const String body = "payload_" + String::number(c) + "_" + String::number(r);
                        raw = "POST /echo HTTP/1.1\r\nHost: localhost\r\nContent-Length: " +
                              String::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
                        suffix = body;
                    }
                    sock.write(raw.view());
                    ByteArray resp;
                    while (sock.waitForReadyRead(2000))
                    {
                        ByteArray chunk = sock.readAll(0);
                        if (chunk.isEmpty())
                            break;
                        resp.append(chunk);
                    }
                    const String s = resp.toString();
                    if (s.contains("200 OK") && s.endsWith(suffix))
                        ok.fetch_add(1);
                }
            }));
        }
        for (auto& f : list)
            f.get();
        server.stop();
        const double ms = timerMs(timer);
        constexpr int TotalReqs = Clients * Reqs;
        assert(ok.load() == TotalReqs && handled.load() == TotalReqs);
        std::printf("[4] HttpServer Load (%d concurrent reqs, %d clients): %.2f ms (%.1f req/s)\n",
                    TotalReqs, Clients, ms, TotalReqs / (ms / 1000.0));
    }

    void runParsersFuzzStress()
    {
        RandomGenerator rng(uint64{0x5EED1234ABCD9876ULL});
        constexpr int Iters = 1000;
        const char* seeds[] = {
            R"({"user":"Zażółć gęślą jaźń","items":[1,2,3.14,true,null,{"nested":[[]]}]})",
            R"(<root attr="v&amp;1"><item id="42">Tekst <![CDATA[raw <data>]]></item></root>)",
            "col1,col2,col3\n\"quoted,val\",123,true\nline2,\"unterminated\n",
            "https://example.com"
        };

        ElapsedTimer timer;
        timer.start();
        for (int iter = 0; iter < Iters; ++iter)
        {
            const String base(seeds[iter % 4]);
            ByteArray mut(base.data(), base.size());
            const sizetype ops = 1 + static_cast<sizetype>(rng.generate64() % 6);
            for (sizetype k = 0; k < ops && !mut.isEmpty(); ++k)
            {
                const sizetype pos = static_cast<sizetype>(rng.generate64() % static_cast<uint64>(mut.size()));
                const uint64 mode = rng.generate64() % 4;
                if (mode == 0)
                    mut[pos] = static_cast<char>(rng.generate64() & 0xFFu);
                else if (mode == 1)
                    mut.resize(pos);
                else if (mode == 2)
                    mut.append(static_cast<char>(0x80u | (rng.generate64() & 0x7Fu)));
                else
                    mut[pos] = (rng.generate64() & 1u) ? '{' : '[';
            }
            const String s = mut.toString();
            (void)s.isValidUtf8();
            (void)s.toLower();
            (void)s.toUpper();
            JsonParseError jErr;
            (void)JsonDocument::fromJson(s.view(), &jErr);
            XmlParseError xErr;
            (void)XmlDocument::fromXml(s.view(), &xErr);
            CsvParseError cErr;
            CsvDocument csvDoc(s, &cErr);
            (void)csvDoc.rowCount();
            (void)Url::fromUserInput(s);
        }

        ByteArray deepJson;
        for (int i = 0; i < 600; ++i)
            deepJson.append('[');
        deepJson.append('1');
        for (int i = 0; i < 600; ++i)
            deepJson.append(']');
        JsonParseError deepErr;
        (void)JsonDocument::fromJson(deepJson.toString().view(), &deepErr);

        std::printf("[5] Parsers & UTF-8 Fuzz (%d mutations + 600-deep JSON): %.2f ms\n",
                    Iters, timerMs(timer));
    }
} // namespace

int main()
{
    std::printf("=== Kite Stress & Performance Suite ===\n");
    runFlatHashMapPerfAndChurn();
    runRingBufferStreamingStress();
    runConcurrencyStress();
    runHttpServerLoadStress();
    runParsersFuzzStress();
    std::printf("=== ALL STRESS & PERF CHECKS PASSED ===\n");
    return 0;
}
