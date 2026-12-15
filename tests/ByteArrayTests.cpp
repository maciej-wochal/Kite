#include <Kite/Core.h>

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

int main()
{
    ByteArray bytes;

    CHECK(bytes.isEmpty());
    CHECK(bytes.size() == 0);

    // Inicjalizacja
    ByteArray initial = {0x41, 0x42, 0x43};
    CHECK(initial.size() == 3);
    CHECK(initial[0] == 0x41);

    // Appending
    initial.append("DE");
    CHECK(initial.size() == 5);
    CHECK(initial.toHex() == "4142434445");

    // Appending raw bytes
    const unsigned char extra[] = {0x46, 0x47};
    initial.append(extra, sizeof(extra));
    CHECK(initial.toHex() == "41424344454647");

    // Removing
    initial.remove(1, 2);
    CHECK(initial.toHex() == "4144454647");

    // HEX conversion
    ByteArray hex = ByteArray::fromHex("48656c6c6f");
    CHECK(hex.toString() == "Hello");
    CHECK(hex.toHex() == "48656c6c6f");

    // Uppercase letters and whitespace
    CHECK(ByteArray::fromHex("48 45 4C 4C 4F").toString() == "HELLO");

    // Invalid HEX
    CHECK(ByteArray::fromHex("123XZ").isEmpty());
    CHECK(ByteArray::fromHex("123").isEmpty());

    // Binary data
    const unsigned char binary[] = {0x00, 0xFF, 0x10};
    ByteArray binaryData;
    binaryData.append(binary, sizeof(binary));

    CHECK(binaryData.size() == 3);
    CHECK(binaryData.toHex() == "00ff10");

    // Comparison
    ByteArray copy = binaryData;
    CHECK(copy == binaryData);

    copy[0] = 0x01;
    CHECK(copy != binaryData);

    // Concatenation
    ByteArray first = {0x01, 0x02};
    ByteArray second = {0x03, 0x04};
    ByteArray combined = first + second;

    CHECK(combined.toHex() == "01020304");

    // Self-append
    ByteArray selfAppend = {0x01, 0x02, 0x03};
    selfAppend.append(selfAppend);

    CHECK(selfAppend.toHex() == "010203010203");

    // Appending a slice of own memory
    ByteArray partialAppend = {0x10, 0x20, 0x30, 0x40};
    partialAppend.append(partialAppend.dataPtr() + 1, 2);

    CHECK(partialAppend.toHex() == "102030402030");

    // Prepending a slice of own memory
    ByteArray partialPrepend = {0x10, 0x20, 0x30, 0x40};
    partialPrepend.prepend(partialPrepend.dataPtr() + 1, 2);

    CHECK(partialPrepend.toHex() == "203010203040");

    // Empty data and nullptr
    ByteArray emptyOperations = {0xAA, 0xBB};

    emptyOperations.append(nullptr, 10);
    emptyOperations.prepend(nullptr, 10);
    emptyOperations.append(nullptr, 0);
    emptyOperations.prepend(nullptr, 0);

    CHECK(emptyOperations.toHex() == "aabb");

    ByteArray empty;
    empty.append(empty);
    empty.prepend(nullptr, 0);

    CHECK(empty.isEmpty());

    // Memory reservation and capacity
    ByteArray reserved;
    reserved.reserve(128);
    CHECK(reserved.capacity() >= 128);

    reserved.clear();
    CHECK(reserved.isEmpty());

    // Single bytes, sub-buffers, and searching
    ByteArray buf = {0x10, 0x20, 0x30};
    buf.append(static_cast<ByteArray::value_type>(0x40));
    buf.prepend(static_cast<ByteArray::value_type>(0x05));
    CHECK(buf.toHex() == "0510203040");
    CHECK(buf.left(2).toHex() == "0510");
    CHECK(buf.right(2).toHex() == "3040");
    CHECK(buf.mid(1, 3).toHex() == "102030");
    CHECK(buf.mid(99).isEmpty());
    CHECK(buf.indexOf(0x20) == 2);
    CHECK(buf.indexOf(ByteArray{0x20, 0x30}) == 2);
    CHECK(buf.contains(ByteArray{0x30, 0x40}));
    CHECK(!buf.contains(0xFF));

    const ByteArray pathBytes("C:\\plugins\\test.bin");
    CHECK(pathBytes.indexOf('\\') == 2);
    CHECK(pathBytes.lastIndexOf('\\') == 10);
    CHECK(pathBytes.contains('\\'));
    CHECK(pathBytes.startsWith('C'));
    CHECK(pathBytes.endsWith('n'));

    // Base64
    ByteArray rawText("Hello Core!");
    String b64 = rawText.toBase64();
    CHECK(b64 == "SGVsbG8gQ29yZSE=");
    CHECK(ByteArray::fromBase64(b64.view()) == rawText);
    CHECK(ByteArray::fromBase64("SGVs bG8g\nQ29yZSE=").toString() == "Hello Core!");
    CHECK(ByteArray::fromBase64("invalid!").isEmpty());
    CHECK(ByteArray::fromBase64("YWJj").toString() == "abc");

    // Split + ByteArrayList::join
    ByteArray packet("A\nB\n");
    ByteArrayList chunks = packet.split('\n');
    CHECK(chunks.size() == 3);
    CHECK(chunks[0].toString() == "A");
    CHECK(chunks[1].toString() == "B");
    CHECK(chunks[2].isEmpty());
    CHECK(chunks.contains(ByteArray("A")));
    CHECK(!chunks.contains(ByteArray("Z")));
    CHECK(chunks.join('\n') == packet);
    CHECK((ByteArrayList{ByteArray("foo"), ByteArray("bar"), ByteArray("baz")}.join(", ") == ByteArray("foo, bar, baz"))
    );
    CHECK((ByteArrayList{ByteArray("foo"), ByteArray("bar")}.join(ByteArray("::")) == ByteArray("foo::bar")));
    CHECK((ByteArrayList{ByteArray("a"), ByteArray("b")}.join() == ByteArray("ab")));
    CHECK(ByteArrayList{}.join(",") == ByteArray());

    const ByteArray seq("ABCD");
    CHECK(seq.reversed() == ByteArray("DCBA"));

    ByteArray revViewCopy;
    for (auto b : seq.reversedView())
        revViewCopy.append(b);
    CHECK(revViewCopy == ByteArray("DCBA"));

    // Mirrored API with String (trimmed, sliced, chopped, chop, truncate, startsWith/endsWith, replace, conversions)
    ByteArray rawMsg("  Hello Kite World!  ");
    ByteArray trimmedMsg = rawMsg.trimmed();
    CHECK(trimmedMsg == ByteArray("Hello Kite World!"));
    CHECK(trimmedMsg.startsWith("Hello"));
    CHECK(trimmedMsg.endsWith("World!"));
    CHECK(trimmedMsg.sliced(6, 4) == ByteArray("Kite"));
    CHECK(trimmedMsg.chopped(7) == ByteArray("Hello Kite"));

    trimmedMsg.replace("Kite", "C++20");
    CHECK(trimmedMsg == ByteArray("Hello C++20 World!"));
    trimmedMsg.chop(7);
    CHECK(trimmedMsg == ByteArray("Hello C++20"));
    trimmedMsg.truncate(5);
    CHECK(trimmedMsg == ByteArray("Hello"));
    trimmedMsg.prepend("Say ");
    CHECK(trimmedMsg == ByteArray("Say Hello"));

    bool okNum = false;
    CHECK(ByteArray(" 255 ").toInt(&okNum) == 255 && okNum);
    CHECK(ByteArray("123456789012").toLongLong(&okNum) == 123456789012LL && okNum);
    CHECK(ByteArray::number(1024) == ByteArray("1024"));

    // SecureByteArray: RAII with automatic memory wiping and move-only semantics
    {
        ByteArray rawSecret("SuperTajnyKlucz256");
        SecureByteArray sec1(std::move(rawSecret));
        CHECK(rawSecret.isEmpty());
        CHECK(sec1.size() == 18);
        CHECK(sec1.toString() == "SuperTajnyKlucz256");

        SecureByteArray sec2("SuperTajnyKlucz256");
        CHECK(sec1 == sec2);

        SecureByteArray moved = std::move(sec1);
        CHECK(sec1.isEmpty());
        CHECK(moved.size() == 18);

        moved.wipe();
        CHECK(moved.isEmpty());
    }

    // ByteArrayView: zero-copy view and conversion to StringView / std::string_view
    {
        const ByteArray raw("  48656c6c6f  ");
        const ByteArrayView trimmedView = ByteArrayView(raw).trimmed();
        CHECK(trimmedView.size() == 10);
        CHECK(trimmedView.startsWith("4865"));
        CHECK(trimmedView.endsWith("6c6f"));

        const ByteArray decodedHex = ByteArray::fromHex(trimmedView);
        CHECK(decodedHex == ByteArray("Hello"));

        ByteArray combinedViewBytes;
        combinedViewBytes.append(ByteArrayView(decodedHex));
        combinedViewBytes.append(ByteArrayView(" World").sliced(0, 6));
        CHECK(combinedViewBytes == ByteArray("Hello World"));

        ByteArrayView subView("  alpha_beta_gamma  ");
        CHECK(subView.length() == 20);
        subView = subView.trimmed();
        CHECK(subView.left(5) == StringView("alpha"));
        CHECK(subView.right(5) == StringView("gamma"));
        CHECK(subView.mid(6, 4) == StringView("beta"));
        CHECK(subView.chopped(6) == StringView("alpha_beta"));
        CHECK(subView.contains('_'));
        CHECK(subView.contains("beta"));
        CHECK(subView.lastIndexOf('_') == 10);
        CHECK(subView.lastIndexOf("alpha") == 0);
        subView.chop(6);
        CHECK(subView == StringView("alpha_beta"));
        subView.truncate(5);
        CHECK(subView == StringView("alpha"));
        const auto subStdView = subView.toStdStringView();
        const auto decStdView = decodedHex.toStdStringView();
        CHECK(subStdView == "alpha" && subStdView.size() == 5);
        CHECK(decStdView == "Hello" && decStdView.size() == 5);

        // Buffer reuse on operator=(ByteArrayView) and assign(ByteArrayView)
        ByteArray reusableBytes;
        reusableBytes.reserve(128);
        const auto bytesCap = reusableBytes.capacity();
        reusableBytes = ByteArrayView("payload_from_view");
        CHECK(reusableBytes == ByteArray("payload_from_view") && reusableBytes.capacity() >= bytesCap);
        reusableBytes.assign(ByteArrayView("short"));
        CHECK(reusableBytes == ByteArray("short") && reusableBytes.capacity() >= bytesCap);
        reusableBytes.assign(ByteArrayView{});
        CHECK(reusableBytes.isEmpty());
    }

    // ByteArray: length, toLower, toUpper, simplified, fill, toShort, toUShort
    {
        ByteArray mixed("  HeLLo\t\n  WoRLd!  ");
        CHECK(mixed.length() == 19);
        CHECK(mixed.simplified() == ByteArray("HeLLo WoRLd!"));
        CHECK(mixed.simplified().toLower() == ByteArray("hello world!"));
        CHECK(mixed.simplified().toUpper() == ByteArray("HELLO WORLD!"));

        ByteArray filled;
        filled.fill('X', 4);
        CHECK(filled == ByteArray("XXXX"));
        filled.fill('Y');
        CHECK(filled == ByteArray("YYYY"));

        bool okShort = false;
        CHECK(ByteArray("-32000").toShort(&okShort) == -32000 && okShort);
        CHECK(ByteArray("65000").toUShort(&okShort) == 65000u && okShort);
        CHECK(ByteArray("70000").toUShort(&okShort) == 0u && !okShort);

        // Implicit conversion ByteArrayView -> ByteArray and numeric/encoding helpers
        const ByteArrayView numView("  4294967295  ");
        const ByteArray ownedFromView = numView;
        CHECK(ownedFromView == numView.toByteArray());
        bool okViewNum = false;
        CHECK(numView.toUInt(&okViewNum) == 4294967295u && okViewNum);
        CHECK(numView.toULongLong(&okViewNum) == 4294967295ull && okViewNum);
        CHECK(ByteArrayView("  -42  ").toInt(&okViewNum) == -42 && okViewNum);
        CHECK(ByteArrayView("  3.5  ").toDouble(&okViewNum) == 3.5 && okViewNum);
        CHECK(ByteArrayView("AB").toHex() == "4142");
        CHECK(ByteArrayView("AB").toBase64() == "QUI=");
        CHECK(ByteArrayView("  a   b  ").simplified() == ByteArray("a b"));
        CHECK(ByteArrayView("Hello").equalsIgnoreCase("HELLO"));

        // Single char handling and const char* assignment
        ByteArray singleChar('a');
        CHECK(singleChar == ByteArray("a") && singleChar.size() == 1);
        singleChar = 'Z';
        CHECK(singleChar == ByteArray("Z"));
        singleChar.assign('!');
        CHECK(singleChar == ByteArray("!"));
        singleChar = "raw_literal";
        CHECK(singleChar == ByteArray("raw_literal"));
    }

    // ByteArray::trimmedView(): zero-allocation view, boundary conditions, and rvalue handling within a full expression
    {
        static_assert(requires(const ByteArray& cba) {
            { cba.trimmedView() } noexcept -> std::same_as<ByteArrayView>;
        });
        static_assert(requires(ByteArray& ba) {
            { ba.trimmedView() } noexcept -> std::same_as<ByteArrayView>;
        });
        static_assert(requires(ByteArray ba) {
            { std::move(ba).trimmedView() } noexcept -> std::same_as<ByteArrayView>;
        });

        const ByteArray emptyBytes;
        CHECK(emptyBytes.trimmedView().isEmpty());

        const ByteArray onlySpaces(" \t\r\n\v\f ");
        CHECK(onlySpaces.trimmedView().isEmpty());

        const ByteArray noSpaces("RawPayload");
        const ByteArrayView noSpacesView = noSpaces.trimmedView();
        CHECK(noSpacesView == StringView("RawPayload"));
        CHECK(noSpacesView.data() == noSpaces.constCharData());

        const ByteArray padded(" \t\n  Binary Data \r\n ");
        const ByteArrayView trimmedV = padded.trimmedView();
        CHECK(trimmedV == StringView("Binary Data"));
        CHECK(trimmedV.size() == 11);
        CHECK(trimmedV.data() == padded.constCharData() + 5);
        CHECK(trimmedV.bytesData() == padded.constData() + 5);
    }

    // ByteArray::toPercentEncoding() and ByteArray::fromPercentEncoding()
    {
        const ByteArray unreserved("ABCxyz019-._~");
        CHECK(unreserved.toPercentEncoding() == unreserved);

        const ByteArray raw("Hello World! /path?a=1&b=2%");
        const ByteArray encoded = raw.toPercentEncoding();
        CHECK(encoded == ByteArray("Hello%20World%21%20%2Fpath%3Fa%3D1%26b%3D2%25"));
        CHECK(ByteArray::fromPercentEncoding(encoded) == raw);

        // exclude, include, and custom percent character parameters
        const ByteArray uri("proto:/host/a b/c~d");
        const ByteArray uriEncoded = uri.toPercentEncoding(ByteArrayView(":/"), ByteArrayView("~"));
        CHECK(uriEncoded == ByteArray("proto:/host/a%20b/c%7Ed"));
        CHECK(ByteArray::fromPercentEncoding(uriEncoded) == uri);

        const ByteArray customPct = ByteArray("a b+c").toPercentEncoding({}, {}, '=');
        CHECK(customPct == ByteArray("a=20b=2Bc"));
        CHECK(ByteArray::fromPercentEncoding(customPct, '=') == ByteArray("a b+c"));

        // Incomplete or invalid % sequences remain unchanged
        CHECK(ByteArray::fromPercentEncoding(ByteArrayView("100% ok %2G %2")) == ByteArray("100% ok %2G %2"));
        CHECK(ByteArray::fromPercentEncoding(ByteArrayView("lower%2fhex%3a")) == ByteArray("lower/hex:"));
        CHECK(ByteArray().toPercentEncoding().isEmpty());
        CHECK(ByteArray::fromPercentEncoding(ByteArrayView{}).isEmpty());
    }

    // ByteArray::resizeUninitialized(): resize without zeroing new memory while preserving prefix
    {
        ByteArray uninitBuf("ABCD");
        uninitBuf.resizeUninitialized(8);
        CHECK(uninitBuf.size() == 8);
        CHECK(uninitBuf[0] == 'A' && uninitBuf[1] == 'B' && uninitBuf[2] == 'C' && uninitBuf[3] == 'D');
        uninitBuf[4] = 'E';
        uninitBuf[5] = 'F';
        uninitBuf[6] = 'G';
        uninitBuf[7] = 'H';
        CHECK(uninitBuf == ByteArray("ABCDEFGH"));

        uninitBuf.resizeUninitialized(3);
        CHECK(uninitBuf == ByteArray("ABC"));

        uninitBuf.resizeUninitialized(0);
        CHECK(uninitBuf.isEmpty());
    }

    return 0;
}
