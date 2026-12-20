#include <Kite/Core.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            std::fprintf(stderr, "Test failed at line %d: %s\n", __LINE__, #condition);                                \
            std::exit(1);                                                                                              \
        }                                                                                                              \
    } while (false)

namespace
{
    void testRandomGeneratorConstructorsAndSeeding()
    {
        // 1. Default constructor and uint32 / uint64 seeds
        RandomGenerator gDefault;
        RandomGenerator gOne(1u);
        RandomGenerator gReSeed(999u);
        gReSeed.seed();
        for (int i = 0; i < 16; ++i)
        {
            const uint64 v = gDefault.generate64();
            CHECK(v == gOne.generate64());
            CHECK(v == gReSeed.generate64());
        }

        // Different seeds produce different sequences
        RandomGenerator gSeedA(12345u);
        RandomGenerator gSeedB(12346u);
        CHECK(gSeedA.generate64() != gSeedB.generate64());

        // 64-bit seed
        const uint64 bigSeed = static_cast<uint64>(0x0123456789ABCDEFULL);
        RandomGenerator g64a(bigSeed);
        RandomGenerator g64b(0u);
        g64b.seed(bigSeed);
        for (int i = 0; i < 16; ++i)
        {
            CHECK(g64a.generate() == g64b.generate());
            CHECK(g64a.generate64() == g64b.generate64());
        }

        // 2. Seed from uint32 array and Span<const uint32> (len != 8 and len == 8)
        const uint32 seedBuf3[] = {0x12345678u, 0x9ABCDEF0u, 0x0F0E0D0Cu};
        RandomGenerator sBuf1(seedBuf3, 3);
        RandomGenerator sBuf2(Span<const uint32>(seedBuf3, 3));
        for (int i = 0; i < 16; ++i)
            CHECK(sBuf1.generate64() == sBuf2.generate64());

        // Empty / null buffer case: seed(nullptr, 0) -> seed(1u)
        RandomGenerator sNull(nullptr, 0);
        RandomGenerator sEmpty(Span<const uint32>{});
        RandomGenerator sFallback(1u);
        for (int i = 0; i < 8; ++i)
        {
            const uint64 ref = sFallback.generate64();
            CHECK(sNull.generate64() == ref);
            CHECK(sEmpty.generate64() == ref);
        }

        // 3. Full 256-bit seed (8 x uint32 == 4 x uint64 == 32 bytes)
        const Array<uint32, 8> keyWords32 = {
            {0x01234567u, 0x89ABCDEFu, 0xFEDCBA98u, 0x76543210u, 0x11223344u, 0x55667788u, 0x99AABBCCu, 0xDDEEFF00u}
        };
        Array<uint8, 32> rawKeyBytes{};
        std::memcpy(rawKeyBytes.data(), keyWords32.data(), 32);
        Array<uint64, 4> keyWords64{};
        std::memcpy(keyWords64.data(), keyWords32.data(), 32);

        RandomGenerator k32(keyWords32.data(), 8);
        RandomGenerator kSpan32(Span<const uint32>(keyWords32.data(), 8));
        RandomGenerator kSpan64(Span<const uint64>(keyWords64.data(), 4));
        ByteArray keyBa(reinterpret_cast<const char*>(rawKeyBytes.data()), 32);
        RandomGenerator kView(ByteArrayView(keyBa.constData(), keyBa.size()));

        for (int i = 0; i < 24; ++i)
        {
            const uint64 expected = k32.generate64();
            CHECK(kSpan32.generate64() == expected);
            CHECK(kSpan64.generate64() == expected);
            CHECK(kView.generate64() == expected);
        }

        // Byte seed with length != 32 (SplitMix64 branch in seedBytes)
        ByteArray shortKey("KrotkiKlucz13B");
        RandomGenerator kShort1(ByteArrayView(shortKey.constData(), shortKey.size()));
        RandomGenerator kShort2(1u);
        kShort2.seedBytes(Span<const uint8>(reinterpret_cast<const uint8*>(shortKey.constData()), shortKey.size()));
        for (int i = 0; i < 16; ++i)
            CHECK(kShort1.generate64() == kShort2.generate64());
    }

    void testRandomGeneratorBoundedAndDouble()
    {
        RandomGenerator rng(static_cast<uint64>(20261208ULL));

        // Boundary values for bounded()
        CHECK(rng.bounded(0u) == 0u);
        CHECK(rng.bounded(1u) == 0u);
        CHECK(rng.bounded(-10) == 0);
        CHECK(rng.bounded(0) == 0);
        CHECK(rng.bounded(1) == 0);
        CHECK(rng.bounded(10, 10) == 10);
        CHECK(rng.bounded(10, 5) == 10);
        CHECK(rng.bounded(42u, 42u) == 42u);
        CHECK(rng.bounded(50u, 10u) == 50u);
        CHECK(rng.bounded(int64(-100), int64(-100)) == int64(-100));
        CHECK(rng.bounded(int64(100), int64(-100)) == int64(100));
        CHECK(rng.bounded(uint64(77), uint64(77)) == uint64(77));
        CHECK(rng.bounded(uint64(99), uint64(10)) == uint64(99));
        CHECK(rng.bounded(0.0) == 0.0);
        CHECK(rng.bounded(-3.5) == 0.0);

        // Single-point intervals [low, low + 1)
        for (int i = 0; i < 16; ++i)
        {
            CHECK(rng.bounded(-5, -4) == -5);
            CHECK(rng.bounded(100u, 101u) == 100u);
            CHECK(rng.bounded(int64(-9000000000LL), int64(-8999999999LL)) == int64(-9000000000LL));
            CHECK(rng.bounded(uint64(9000000000ULL), uint64(9000000001ULL)) == uint64(9000000000ULL));
        }

        // Standard and wide ranges (including negative and > 32-bit bounds)
        for (int i = 0; i < 400; ++i)
        {
            const uint32 u1 = rng.bounded(17u);
            CHECK(u1 < 17u);

            const uint32 u2 = rng.bounded(1000u, 1025u);
            CHECK(u2 >= 1000u && u2 < 1025u);

            const int i1 = rng.bounded(33);
            CHECK(i1 >= 0 && i1 < 33);

            const int i2 = rng.bounded(-25, 15);
            CHECK(i2 >= -25 && i2 < 15);

            const int64 lo64 = -5000000000LL;
            const int64 hi64 = 5000000000LL;
            const int64 v64 = rng.bounded(lo64, hi64);
            CHECK(v64 >= lo64 && v64 < hi64);

            const uint64 ulo64 = 10000000000ULL;
            const uint64 uhi64 = 20000000000ULL;
            const uint64 vu64 = rng.bounded(ulo64, uhi64);
            CHECK(vu64 >= ulo64 && vu64 < uhi64);

            const double d01 = rng.generateDouble();
            CHECK(d01 >= 0.0 && d01 < 1.0);

            const double dScaled = rng.bounded(12.25);
            CHECK(dScaled >= 0.0 && dScaled < 12.25);
        }
    }

    void testRandomGeneratorStreamBytesAndDiscard()
    {
        // Verify AES-256-CTR stream across varying request sizes
        // (covers cacheOffset < 64, blocks >= 64B via AES-NI/SW, and remainder < 64B)
        RandomGenerator rngA(static_cast<uint64>(424242ULL));
        RandomGenerator rngB(static_cast<uint64>(424242ULL));

        const ByteArray fullStream = rngA.generateBytes(211);
        CHECK(fullStream.size() == 211);

        ByteArray alignedChunked(211, static_cast<uint8>(0));
        auto* alignedDst = reinterpret_cast<uint8*>(alignedChunked.data());
        rngB.fillBytes(alignedDst + 0, 64);
        rngB.fillBytes(alignedDst + 64, 64);
        rngB.fillBytes(alignedDst + 128, 83);
        CHECK(fullStream == alignedChunked);

        RandomGenerator rngMixed(static_cast<uint64>(424242ULL));
        ByteArray mixedStream(211, static_cast<uint8>(0xCC));
        auto* dst = reinterpret_cast<uint8*>(mixedStream.data());
        rngMixed.fillBytes(dst + 0, 5);
        rngMixed.fillBytes(dst + 5, 19);
        rngMixed.fillBytes(dst + 24, 64);
        rngMixed.fillBytes(dst + 88, 73);
        rngMixed.fillBytes(dst + 161, 50);
        bool anyChanged = false;
        for (sizetype i = 0; i < mixedStream.size(); ++i)
            if (static_cast<uint8>(mixedStream[i]) != 0xCCu)
                anyChanged = true;
        CHECK(anyChanged);

        // operator()(), global(), system(), and securelySeeded()
        RandomGenerator op1(static_cast<uint64>(777888ULL));
        RandomGenerator op2(static_cast<uint64>(777888ULL));
        for (int i = 0; i < 8; ++i)
            CHECK(op1() == op2.generate64());

        RandomGenerator* gPtr1 = RandomGenerator::global();
        RandomGenerator* gPtr2 = RandomGenerator::global();
        RandomGenerator* sPtr1 = RandomGenerator::system();
        RandomGenerator* sPtr2 = RandomGenerator::system();
        CHECK(gPtr1 != nullptr && gPtr1 == gPtr2);
        CHECK(sPtr1 != nullptr && sPtr1 == sPtr2);
        CHECK(gPtr1 != sPtr1);
        const ByteArray globBytes = gPtr1->generateBytes(96);
        const ByteArray sysBytes = sPtr1->generateBytes(96);
        CHECK(globBytes.size() == 96 && sysBytes.size() == 96);
        CHECK(globBytes != sysBytes);

        RandomGenerator sec1 = RandomGenerator::securelySeeded();
        RandomGenerator sec2 = RandomGenerator::securelySeeded();
        CHECK(sec1.generate64() != sec2.generate64());

        // fillRange on Kite containers
        Array<uint64, 6> arr64{};
        rngA.fillRange(arr64);
        bool anyNonZero = false;
        for (uint64 val : arr64)
            if (val != 0ULL)
                anyNonZero = true;
        CHECK(anyNonZero);

        List<uint32> list32(10, 0u);
        rngA.fillRange(list32);
        bool listNonZero = false;
        for (uint32 val : list32)
            if (val != 0u)
                listNonZero = true;
        CHECK(listNonZero);
    }

    void testXorWithAndXorBytes()
    {
        const Array<uint32, 8> key256 = {
            {0x01234567u, 0x89ABCDEFu, 0xFEDCBA98u, 0x76543210u, 0x11223344u, 0x55667788u, 0x99AABBCCu, 0xDDEEFF00u}};

        // No-op for empty inputs
        RandomGenerator noopGen(key256.data(), 8);
        noopGen.xorBytes(nullptr, 16);
        ByteArray emptyBuf;
        noopGen.xorWith(emptyBuf);
        CHECK(emptyBuf.isEmpty());

        // Single-block encryption and decryption (> 128 bytes: covers HW AES-NI + SW tail)
        ByteArray msg(
            "Kompleksowy test szyfrowania strumieniowego AES-256-CTR w bibliotece Kite — ponad 150 bajtow tekstu "
            "pokrywajacych zarowno bloki 64B, jak i niepelne ogony!"
        );
        CHECK(msg.size() > 140);
        const ByteArray original = msg;

        RandomGenerator enc(key256.data(), 8);
        enc.xorWith(msg);
        CHECK(msg != original);

        RandomGenerator dec(key256.data(), 8);
        dec.xorWith(msg);
        CHECK(msg == original);

        // Chunked xorBytes on 64B boundaries produces identical ciphertext to single-shot xorWith
        ByteArray alignedChunked = original;
        RandomGenerator alignedEnc(key256.data(), 8);
        auto* ap = reinterpret_cast<uint8*>(alignedChunked.data());
        const sizetype total = alignedChunked.size();
        alignedEnc.xorBytes(ap, 64);
        alignedEnc.xorBytes(ap + 64, 64);
        alignedEnc.xorBytes(ap + 128, total - 128);

        ByteArray singleShot = original;
        RandomGenerator singleEnc(key256.data(), 8);
        singleEnc.xorWith(singleShot);
        CHECK(alignedChunked == singleShot);

        // Arbitrary xorBytes chunking (7B, 25B, 64B, remainder) is symmetric on decryption
        ByteArray mixedChunked = original;
        RandomGenerator mixedEnc(key256.data(), 8);
        auto* mp = reinterpret_cast<uint8*>(mixedChunked.data());
        mixedEnc.xorBytes(mp, 7);
        mixedEnc.xorBytes(mp + 7, 25);
        mixedEnc.xorBytes(mp + 32, 64);
        mixedEnc.xorBytes(mp + 96, total - 96);
        CHECK(mixedChunked != original);

        RandomGenerator mixedDec(key256.data(), 8);
        mixedDec.xorBytes(mp, 7);
        mixedDec.xorBytes(mp + 7, 25);
        mixedDec.xorBytes(mp + 32, 64);
        mixedDec.xorBytes(mp + 96, total - 96);
        CHECK(mixedChunked == original);
    }

    void testDiscardAndSoftwareEngineConsistency()
    {
        // 1. discard(0) does not alter generator state
        RandomGenerator g0A(314159u);
        RandomGenerator g0B(314159u);
        g0A.discard(0);
        CHECK(g0A.generate64() == g0B.generate64());

        // 2. Small discard (within 64B cache), large (>= 64B), and after partial cache consumption
        RandomGenerator gRef(271828u);
        RandomGenerator gDisc(271828u);

        (void)gRef.generate64();
        gDisc.discard(1);
        CHECK(gRef.generate64() == gDisc.generate64());

        for (int i = 0; i < 19; ++i)
            (void)gRef.generate64();
        gDisc.discard(19);
        CHECK(gRef.generate64() == gDisc.generate64());

        // Partial cache consumption (3 bytes) + discard(5) (= 40 bytes)
        Array<uint8, 3> tmpRef{};
        Array<uint8, 3> tmpDisc{};
        gRef.fillBytes(tmpRef.data(), tmpRef.size());
        gDisc.fillBytes(tmpDisc.data(), tmpDisc.size());
        CHECK(tmpRef == tmpDisc);

        for (int i = 0; i < 5; ++i)
            (void)gRef.generate64();
        gDisc.discard(5);
        CHECK(gRef.generate64() == gDisc.generate64());

        // 3. Consistency between software AES-256-CTR implementation (swProcess) and RandomGenerator::fillBytes / xorBytes
        const Array<uint32, 8> key256 = {
            {0xCAFEBABEu, 0xDEADBEEFu, 0x13579BDFu, 0x2468ACE0u, 0x0F1E2D3Cu, 0x4B5A6978u, 0x8796A5B4u, 0xC3D2E1F0u}};

        Kite::RandomDetail::Aes256CtrEngine swGenEngine;
        swGenEngine.setKey256(reinterpret_cast<const uint8*>(key256.data()));
        ByteArray swOut(137, static_cast<uint8>(0));
        swGenEngine.swProcess(reinterpret_cast<uint8*>(swOut.data()), swOut.size(), false);

        RandomGenerator apiGen(key256.data(), 8);
        const ByteArray apiOut = apiGen.generateBytes(137);
        CHECK(swOut == apiOut);

        Kite::RandomDetail::Aes256CtrEngine swXorEngine;
        swXorEngine.setKey256(reinterpret_cast<const uint8*>(key256.data()));
        ByteArray swXorBuf(137, static_cast<uint8>(0x5A));
        swXorEngine.swProcess(reinterpret_cast<uint8*>(swXorBuf.data()), swXorBuf.size(), true);

        RandomGenerator apiXorGen(key256.data(), 8);
        ByteArray apiXorBuf(137, static_cast<uint8>(0x5A));
        apiXorGen.xorWith(apiXorBuf);
        CHECK(swXorBuf == apiXorBuf);
    }

    void testQtRandomGeneratorCompatibilityAndApi()
    {
        // Default constructor vs explicit seed 1u
        QtRandomGenerator qtDef;
        QtRandomGenerator qtOne(1u);
        for (int i = 0; i < 20; ++i)
            CHECK(qtDef.generate() == qtOne.generate());

        // 1:1 reference vectors matching QRandomGenerator(42u) in Qt 5/6
        QtRandomGenerator qt42A(42u);
        QtRandomGenerator qt42B(42u);
        CHECK(qt42A.generate() == 2614276261u);
        CHECK(qt42A.generate() == 2440701700u);
        CHECK(qt42A.generate64() == ((static_cast<uint64>(2674054459u) << 32) | 3212928052u));
        CHECK(qt42B.generate() == 2614276261u);

        // 1:1 reference vectors matching QRandomGenerator(seedArr, 4) in Qt 5/6
        const uint32 qtSeedArr[] = {0x12345678u, 0x9ABCDEF0u, 0x0F0E0D0Cu, 0x13579BDFu};
        QtRandomGenerator qtBuf1(qtSeedArr, 4);
        QtRandomGenerator qtBuf2(Span<const uint32>(qtSeedArr, 4));
        CHECK(qtBuf1.generate() == 3346739215u);
        CHECK(qtBuf1.generate() == 3540606049u);
        CHECK(qtBuf1.generate64() == 3194414666396815852ULL);
        CHECK(qtBuf2.generate() == 3346739215u);
        CHECK(qtBuf2.generate() == 3540606049u);
        CHECK(qtBuf2.generate64() == 3194414666396815852ULL);

        // Null / len == 0 seeding
        QtRandomGenerator qtNullA(nullptr, 0);
        QtRandomGenerator qtNullB;
        qtNullB.seed(qtSeedArr, 0);
        CHECK(qtNullA.generate() == qtNullB.generate());

        // Long seed sequence > StateSize (624)
        List<uint32> longSeed(700, 0u);
        for (sizetype i = 0; i < longSeed.size(); ++i)
            longSeed[i] = static_cast<uint32>(i * 2654435761u + 17u);
        QtRandomGenerator qtLongA(longSeed.data(), longSeed.size());
        QtRandomGenerator qtLongB(Span<const uint32>(longSeed.data(), longSeed.size()));
        for (int i = 0; i < 32; ++i)
            CHECK(qtLongA.generate() == qtLongB.generate());

        // Full MT19937 cycle wrap-around (StateSize = 624 -> multiple twists)
        QtRandomGenerator qtTwistA(7777u);
        QtRandomGenerator qtTwistB(7777u);
        for (int i = 0; i < 1500; ++i)
            CHECK(qtTwistA() == qtTwistB.generate());

        // discard(z)
        QtRandomGenerator qtDiscA(999u);
        QtRandomGenerator qtDiscB(999u);
        for (int i = 0; i < 650; ++i)
            (void)qtDiscA.generate();
        qtDiscB.discard(650);
        CHECK(qtDiscA.generate64() == qtDiscB.generate64());

        // bounded(), generateDouble(), and boundary cases
        CHECK(qtDiscA.bounded(0u) == 0u);
        CHECK(qtDiscA.bounded(0) == 0);
        CHECK(qtDiscA.bounded(-5) == 0);
        CHECK(qtDiscA.bounded(10, 10) == 10);
        CHECK(qtDiscA.bounded(10, 3) == 10);
        CHECK(qtDiscA.bounded(20u, 20u) == 20u);
        CHECK(qtDiscA.bounded(20u, 5u) == 20u);

        for (int i = 0; i < 300; ++i)
        {
            const uint32 u1 = qtDiscA.bounded(50u);
            CHECK(u1 < 50u);

            const uint32 u2 = qtDiscA.bounded(10u, 40u);
            CHECK(u2 >= 10u && u2 < 40u);

            const int i1 = qtDiscA.bounded(25);
            CHECK(i1 >= 0 && i1 < 25);

            const int i2 = qtDiscA.bounded(-30, 15);
            CHECK(i2 >= -30 && i2 < 15);

            const double d0 = qtDiscA.generateDouble();
            CHECK(d0 >= 0.0 && d0 < 1.0);

            const double d1 = qtDiscA.bounded(8.5);
            CHECK(d1 >= 0.0 && d1 < 8.5);
        }

        // fillRange(uint32*, sizetype) and fillRange(Container&) with alignment and trailing bytes
        qtDiscA.fillRange(nullptr, 4);
        Array<uint32, 4> rawArr = {{1u, 2u, 3u, 4u}};
        qtDiscA.fillRange(rawArr.data(), 0);
        CHECK(rawArr[0] == 1u && rawArr[3] == 4u);

        QtRandomGenerator qtFill1(1234u);
        QtRandomGenerator qtFill2(1234u);
        Array<uint32, 5> filledWords{};
        qtFill1.fillRange(filledWords.data(), filledWords.size());
        for (sizetype i = 0; i < filledWords.size(); ++i)
            CHECK(filledWords[i] == qtFill2.generate());

        List<uint8> emptyBytes;
        qtFill1.fillRange(emptyBytes);
        CHECK(emptyBytes.isEmpty());

        Array<uint8, 7> oddBytes{};
        qtFill1.fillRange(oddBytes);
        bool oddNonZero = false;
        for (uint8 b : oddBytes)
            if (b != 0u)
                oddNonZero = true;
        CHECK(oddNonZero);
    }
} // namespace

    void testAes256CtrConvenienceWrapper()
    {
        using Kite::Aes256Ctr;

        ByteArray key32(32, static_cast<uint8>(0x5Au));
        for (sizetype i = 0; i < key32.size(); ++i)
            key32[i] = static_cast<uint8>(0x10u + i);

        // Invalid key sizes rejected
        Aes256Ctr invalidShort(ByteArray("short"), 0);
        CHECK(!invalidShort.isValid());
        CHECK(invalidShort.process(ByteArrayView("hello")).isEmpty());
        CHECK(Aes256Ctr::encrypt(ByteArrayView("hello"), ByteArray("16-byte-key-only")).isEmpty());

        // Valid round-trip (encrypt == decrypt in CTR mode)
        const ByteArray plain("Kite::Aes256Ctr header-only stream cipher test payload!");
        const ByteArray cipherText = Aes256Ctr::encrypt(plain, key32, 3);
        CHECK(cipherText.size() == plain.size());
        CHECK(cipherText != plain);
        const ByteArray decrypted = Aes256Ctr::decrypt(cipherText, key32, 3);
        CHECK(decrypted == plain);

        // Different initialCounter produces different keystream
        const ByteArray cipherOtherCtr = Aes256Ctr::encrypt(plain, key32, 4);
        CHECK(cipherOtherCtr != cipherText);

        // Chunked streaming + discard parity
        Aes256Ctr streamEnc(key32, 0);
        CHECK(streamEnc.isValid());
        streamEnc.discard(32); // 2 blocks = counter 2
        ByteArray part1 = streamEnc.process(ByteArrayView(plain).first(17));
        ByteArray part2 = streamEnc.process(ByteArrayView(plain).sliced(17));
        CHECK(ByteArrayView(plain).last(8) == "payload!");
        CHECK(plain.first(4) == ByteArray("Kite"));
        CHECK(plain.last(8) == ByteArray("payload!"));
        CHECK(String("Kite::Aes256Ctr").first(4) == "Kite");
        CHECK(String("Kite::Aes256Ctr").last(3) == "Ctr");
        CHECK(StringView("Kite::Aes256Ctr").first(4) == "Kite");
        CHECK(StringView("Kite::Aes256Ctr").last(3) == "Ctr");
        ByteArray combined = part1 + part2;
        CHECK(combined == Aes256Ctr::encrypt(plain, key32, 2));
    }

int main()
{
    testRandomGeneratorConstructorsAndSeeding();
    testRandomGeneratorBoundedAndDouble();
    testRandomGeneratorStreamBytesAndDiscard();
    testXorWithAndXorBytes();
    testDiscardAndSoftwareEngineConsistency();
    testQtRandomGeneratorCompatibilityAndApi();
    testAes256CtrConvenienceWrapper();
    return 0;
}
