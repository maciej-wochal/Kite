#include <Kite/Core.h>

#include "TestAssert.h"
#include <utility>

int main()
{
    // String
    String text = "Hello;World;;Qt";

    assert(text.size() == 15);
    assert(text.contains("World"));
    assert(text.startsWith("Hello"));
    assert(text.endsWith("Qt"));

    assert(text.left(5) == "Hello");
    assert(text.right(2) == "Qt");
    assert(text.mid(6, 5) == "World");
    assert(text.mid(100, 5).isEmpty());

    assert(String("  Hello  ").trimmed() == "Hello");
    assert(String("hello").toUpper() == "HELLO");
    assert(String("HELLO").toLower() == "hello");

    // StringList
    StringList parts = text.split(";");

    assert(parts.size() == 4);
    assert(parts[0] == "Hello");
    assert(parts[1] == "World");
    assert(parts[2] == "");
    assert(parts[3] == "Qt");

    assert(parts.join(",") == "Hello,World,,Qt");

    // Copying
    String copy = text;
    assert(copy == text);

    StringList copiedParts = parts;
    assert(copiedParts.join(";") == text);

    // Modifying a copy does not affect the original
    copiedParts[0] = "Changed";
    assert(parts[0] == "Hello");

    // Moving
    String moved = std::move(copy);
    assert(moved == text);

    StringList movedParts = std::move(copiedParts);
    assert(movedParts[0] == "Changed");

    // List initialization
    StringList fruits = {"Apple", "Banana", "Orange"};

    assert(fruits.contains("Banana"));
    assert(fruits.join(" + ") == "Apple + Banana + Orange");

    // Empty and edge cases
    assert(String("").split(",").size() == 1);
    assert(String("a,").split(",").size() == 2);
    assert(String(",a").split(",").size() == 2);
    assert(String("abc").split("").size() == 1);

    // SplitBehavior (KeepEmptyParts / SkipEmptyParts), char, and caseSensitive
    const StringList skipped = String(",a,,b,").split(',', String::SkipEmptyParts);
    assert(skipped.size() == 2);
    assert(skipped[0] == "a");
    assert(skipped[1] == "b");
    assert(String(",,").split(',', String::SkipEmptyParts).isEmpty());
    assert(String("").split(',', String::SkipEmptyParts).isEmpty());

    const StringList ciParts = String("oneSEPtwoSepTHREE").split("sep", String::KeepEmptyParts, false);
    assert(ciParts.size() == 3);
    assert(ciParts[0] == "one");
    assert(ciParts[1] == "two");
    assert(ciParts[2] == "THREE");

    // Searching
    assert(String("Hello World").indexOf("World") == 6);
    assert(String("Hello Hello").lastIndexOf("Hello") == 6);
    assert(String("Hello").indexOf("Missing") == String::npos);

    // Modifying
    String modified = "Hello World";
    modified.replace("World", "Core");
    assert(modified == "Hello Core");

    modified.remove(" Core");
    assert(modified == "Hello");

    modified.insert(5, "!");
    assert(modified == "Hello!");
    modified.insert(100, "?");
    assert(modified == "Hello!?");

    // Numeric conversion
    bool integerConversion = false;
    int integer = String("123").toInt(&integerConversion);
    assert(integerConversion);
    assert(integer == 123);

    bool hexConversion = false;
    integer = String("FF").toInt(&hexConversion, 16);
    assert(hexConversion);
    assert(integer == 255);

    bool invalidIntegerConversion = false;
    String("123abc").toInt(&invalidIntegerConversion);
    assert(!invalidIntegerConversion);

    double decimal = 0;
    const bool decimalConversion = String("123.45").toDouble(decimal);
    assert(decimalConversion);
    assert(decimal > 123.44 && decimal < 123.46);

    const bool invalidDecimalConversion = String("abc").toDouble(decimal);
    assert(!invalidDecimalConversion);
    assert(String("123.45").isNumber());
    assert(!String("hello").isNumber());

    // Number formatting
    assert(String::number(255, 16) == "ff");
    assert(String::number(123) == "123");
    assert(String::number(12.5, 3) == "12.5");
    assert(String::number(true) == "1");
    assert(String::number(false) == "0");

    // Reserve and capacity
    String reserved;
    reserved.reserve(128);
    assert(reserved.capacity() >= 128);

    reserved.append("Hello");
    reserved.append(" World");
    assert(reserved == "Hello World");

    // StringList operations
    StringList list;
    list.reserve(16);
    assert(list.capacity() >= 16);

    list.append("Banana");
    list.prepend("Apple");
    list.append("Orange");

    assert(list.first() == "Apple");
    assert(list.last() == "Orange");

    list.removeAt(1);
    assert(list.size() == 2);
    assert(list[0] == "Apple");
    assert(list[1] == "Orange");

    bool threwOutOfRange = false;
    try
    {
        list.removeAt(100);
    }
    catch (const std::out_of_range&)
    {
        threwOutOfRange = true;
    }
    assert(threwOutOfRange);
    assert(list.size() == 2);

    assert(list.join(",") == "Apple,Orange");

    // Case-insensitive search & prefix/suffix
    assert(String("Hello World").contains("world", false));
    assert(!String("Hello World").contains("world", true));
    assert(String("Hello World").startsWith("hello", false));
    assert(String("Hello World").endsWith("WORLD", false));

    // arg(), repeated(), chop(), truncate(), justified()
    assert(String("User %1 has %2 points").arg("Alice").arg(42) == "User Alice has 42 points");
    assert(String("%2 before %1").arg("first").arg("second") == "second before first");
    assert(String("ab").repeated(3) == "ababab");
    assert(String("ab").repeated(0).isEmpty());

    String chopped = "abcdef";
    chopped.chop(2);
    assert(chopped == "abcd");
    chopped.truncate(2);
    assert(chopped == "ab");

    assert(String("42").rightJustified(5, '0') == "00042");
    assert(String("hi").leftJustified(5, '.') == "hi...");

    // Overloads for single char ('\\', '/', etc.)
    const String winPath = "C:\\plugins\\demo.dll";
    assert(winPath.indexOf('\\') == 2);
    assert(winPath.lastIndexOf('\\') == 10);
    assert(winPath.contains('\\'));
    assert(winPath.startsWith('C'));
    assert(winPath.startsWith('c', false));
    assert(winPath.endsWith('l'));
    assert(winPath.endsWith('L', false));
    assert(winPath.contains('D', false));

    // Iterators, reversed / reversedView, prepend, sliced, chopped, and extended numeric conversions
    String iterStr = "ABCD";
    assert(iterStr.first() == 'A' && iterStr.last() == 'D');
    assert(iterStr.reversed() == "DCBA");
    String revFromView;
    for (char ch : iterStr.reversedView())
        revFromView.append(ch);
    assert(revFromView == "DCBA");

    iterStr.prepend("0-");
    assert(iterStr == "0-ABCD");
    assert(iterStr.sliced(2, 3) == "ABC");
    assert(iterStr.chopped(2) == "0-AB");

    bool okFlag = false;
    assert(String("9876543210").toLongLong(&okFlag) == 9876543210LL && okFlag);
    assert(String("42").toUInt(&okFlag) == 42u && okFlag);
    assert(String("bad").toInt(&okFlag) == 0 && !okFlag);
    assert(String("3.5").toFloat(&okFlag) > 3.49f && okFlag);

    // String <-> ByteArray and String + number
    const String portMsg = String("Port: ") + 8080 + ", temp: " + 21.5;
    assert(portMsg == "Port: 8080, temp: 21.5");
    String acc = "ID=";
    acc += 42;
    acc += '!';
    assert(acc == "ID=42!");

    const ByteArray rawFromStr = acc.toByteArray();
    assert(rawFromStr == ByteArray(acc));
    assert(String::fromByteArray(rawFromStr) == "ID=42!");

    // Zero-copy StringView and StringViewList (zero std:: in user code!)
    const String csvSample("id,name,val\r\n1,alpha,10\n2,beta,20\n");
    const StringViewList rows = csvSample.splitLinesView(String::SkipEmptyParts);
    assert(rows.size() == 3);
    assert(rows[0] == "id,name,val" && rows[1] == "1,alpha,10" && rows[2] == "2,beta,20");
    const StringViewList cols = rows[2].split(',');
    assert(cols.size() == 3 && cols[0] == "2" && cols[1].trimmed() == "beta" && cols[2].toInt() == 20);

    // Performance check for 1 MB CSV: splitLinesView() + StringView::split() vs allocating String::split()
    String bigCsv;
    bigCsv.reserve(1050000);
    for (int i = 0; i < 20000; ++i)
        bigCsv.append("1001,Czujnik_Temperatury_Salon,21.75,OK\n");

    ElapsedTimer timer;
    timer.start();
    const StringViewList fastRows = bigCsv.splitLinesView(String::SkipEmptyParts);
    long long fastColsTotal = 0;
    for (StringView row : fastRows)
        fastColsTotal += row.split(',').size();
    const long long fastNs = timer.nsecsElapsed();

    timer.restart();
    const StringList slowRows = bigCsv.split('\n', String::SkipEmptyParts);
    long long slowColsTotal = 0;
    for (const String& row : slowRows)
        slowColsTotal += row.split(',').size();
    const long long slowNs = timer.nsecsElapsed();

    assert(fastRows.size() == 20000 && fastColsTotal == 80000 && slowColsTotal == 80000);
    assert(fastNs >= 0 && slowNs >= 0);
    assert(fastRows[0].data() == bigCsv.constData());
    assert(fastRows[1].data() > bigCsv.constData() && fastRows[1].data() < bigCsv.constData() + bigCsv.size());

    const StringView svNum("  -9876543210  ");
    assert(svNum.indexOf('9') == 3 && svNum.indexOf("654") == 6 && svNum.indexOf('z') == StringView::npos);
    assert(svNum.toLongLong() == -9876543210LL);
    assert(StringView(" 3.5 ").toDouble() == 3.5);

    const String sizedPrefix("abcdef", 3);
    assert(sizedPrefix == "abc");
    assert(String(nullptr, 5).isEmpty());

    String filled(4, 'x');
    assert(filled == "xxxx");
    filled.data()[1] = 'Y';
    assert(filled == "xYxx");

    const std::string stdConverted = std::string(filled);
    assert(stdConverted == "xYxx");

    std::ostringstream streamOut;
    streamOut << filled;
    assert(streamOut.str() == "xYxx");

    const String label("42");
    assert(label.leftJustified(5, '.') == "42...");
    assert(label.rightJustified(5, '0') == "00042");
    assert(label.leftJustified(1, '.', false) == "42");
    assert(label.leftJustified(1, '.', true) == "4");
    assert(label.rightJustified(1, '.', true) == "4");

    List<int> nums{10, 20, 30, 40, 50};
    const List<int> midNums = nums.mid(1, 3);
    assert(midNums.size() == 3);
    assert(midNums[0] == 20 && midNums[2] == 40);

    String regPath("HKEY_CURRENT_USER\\Software\\MyOrg\\MyApp");
    regPath.replace('\\', '/');
    assert(regPath == "HKEY_CURRENT_USER/Software/MyOrg/MyApp");
    regPath.remove('_');
    assert(regPath == "HKEYCURRENTUSER/Software/MyOrg/MyApp");

    // Qt parity: CaseSensitivity, simplified, section, compare, fill, toShort/toUShort, StringView chop/truncate
    String csText("Hello Kite World");
    assert(csText.length() == 16);
    assert(csText.contains("KITE", CaseInsensitive));
    assert(!csText.contains("KITE", CaseSensitive));
    assert(csText.startsWith("hello", CaseInsensitive));
    assert(csText.endsWith("WORLD", CaseInsensitive));
    assert(csText.indexOf("KITE", 0, CaseInsensitive) == 6);
    assert(csText.lastIndexOf("O", String::npos, CaseInsensitive) == 12);
    assert(String::compare("abc", "ABC", CaseInsensitive) == 0);
    assert(String("abc").compare("ABD", CaseInsensitive) < 0);

    String repStr("Foo bar FOO");
    repStr.replace("foo", "baz", CaseInsensitive);
    assert(repStr == "baz bar baz");
    repStr.remove('B', CaseInsensitive);
    assert(repStr == "az ar az");

    assert(String("  \t Hello   \r\n  Kite \t World!  \n").simplified() == "Hello Kite World!");
    assert(String("   \t\n  ").simplified().isEmpty());

    const String csvLine("alpha:beta:gamma:delta");
    assert(csvLine.section(':', 1, 1) == "beta");
    assert(csvLine.section(':', 1, 2) == "beta:gamma");
    assert(csvLine.section(':', -2, -1) == "gamma:delta");
    assert(csvLine.section(":", 2) == "gamma:delta");

    String fillStr("abc");
    fillStr.fill('*', 5);
    assert(fillStr == "*****");

    bool okShort = false;
    assert(String("-12345").toShort(&okShort) == -12345 && okShort);
    assert(String("60000").toUShort(&okShort) == 60000u && okShort);

    StringView svMut("abcdef");
    assert(svMut.contains("CDE", CaseInsensitive));
    assert(svMut.startsWith("AB", CaseInsensitive));
    assert(svMut.endsWith("EF", CaseInsensitive));
    svMut.chop(2);
    assert(svMut == "abcd");
    svMut.truncate(2);
    assert(svMut == "ab");

    // Implicit conversion StringView -> String and toUInt / toULongLong + Pair/makePair
    const StringView svOwnedSource("hello_cute");
    const String autoConverted = svOwnedSource;
    assert(autoConverted == "hello_cute");

    bool okUnsigned = false;
    assert(StringView("4000000000").toUInt(&okUnsigned) == 4000000000u && okUnsigned);
    assert(StringView("-1").toUInt(&okUnsigned) == 0u && !okUnsigned);
    assert(StringView("18446744073709551615").toULongLong(&okUnsigned) == 18446744073709551615ull && okUnsigned);

    const auto p = makePair(String("key"), 7);
    assert(p.first == "key" && p.second == 7);

    ProcessResult okProc;
    okProc.started = true;
    okProc.exitCode = 0;
    assert(okProc.ok() && static_cast<bool>(okProc));

    // Buffer reuse on operator=(StringView) and assign(StringView)
    {
        String reusable;
        reusable.reserve(128);
        const auto capBefore = reusable.capacity();
        reusable = StringView("nowa_wartosc_z_widoku");
        assert(reusable == "nowa_wartosc_z_widoku" && reusable.capacity() >= capBefore);
        reusable.assign(StringView("inna_wartosc"));
        assert(reusable == "inna_wartosc" && reusable.capacity() >= capBefore);
    }

    // Single char handling and const char* assignment
    {
        String single('a');
        assert(single == 'a' && 'a' == single && single != 'b' && 'b' != single);
        single = 'Z';
        assert(single == "Z" && single == 'Z');
        single.assign('!');
        assert(single == "!");
        assert(('[' + single + ']') == "[!]");
        single = "nowy_literal";
        assert(single == "nowy_literal");
    }

    // String::trimmedView(): zero-allocation view, boundary conditions, and rvalue handling within a full expression
    {
        static_assert(requires(const String& cs) {
            { cs.trimmedView() } noexcept -> std::same_as<StringView>;
        });
        static_assert(requires(String& s) {
            { s.trimmedView() } noexcept -> std::same_as<StringView>;
        });
        static_assert(requires(String s) {
            { std::move(s).trimmedView() } noexcept -> std::same_as<StringView>;
        });

        const String emptyStr;
        assert(emptyStr.trimmedView().isEmpty());

        const String onlySpaces(" \t\r\n\v\f ");
        assert(onlySpaces.trimmedView().isEmpty());

        const String noSpaces("KiteCore");
        const StringView noSpacesView = noSpaces.trimmedView();
        assert(noSpacesView == "KiteCore");
        assert(noSpacesView.data() == noSpaces.data());

        const String padded(" \t\n  Hello Kite! \r\n ");
        const StringView trimmedV = padded.trimmedView();
        assert(trimmedV == "Hello Kite!");
        assert(trimmedV.size() == 11);
        assert(trimmedV.data() == padded.data() + 5);
    }

    // Rozszerzone pokrycie String: arg(), number(), konwersje liczbowe, CaseInsensitive, section(), split()
    {
        assert(String("No placeholders").arg("ignored") == "No placeholders");
        assert(String("%01 and %10 and %2").arg("A").arg("B").arg("C") == "A and C and B");
        const String argObj("Obj");
        assert(String("Value: %1").arg(argObj) == "Value: Obj");
        assert(String("Null: %1").arg(static_cast<const char*>(nullptr)) == "Null: ");

        assert(String::number(42, 1).isEmpty());
        assert(String::number(42, 37).isEmpty());
        assert(String::number(12.3456, -1).isEmpty());
        assert(String::number(std::numeric_limits<double>::quiet_NaN(), 2).isEmpty());

        bool ok = true;
        assert(String("").toInt(&ok) == 0 && !ok);
        ok = true;
        assert(String("10").toInt(&ok, 1) == 0 && !ok);
        ok = true;
        assert(String("10").toInt(&ok, 37) == 0 && !ok);
        ok = true;
        assert(String("99999").toShort(&ok) == 0 && !ok);
        ok = true;
        assert(String("-1").toUShort(&ok) == 0u && !ok);
        ok = true;
        assert(String("-5").toUInt(&ok) == 0u && !ok);
        ok = true;
        assert(String("not_a_ll").toLongLong(&ok) == 0LL && !ok);
        ok = true;
        assert(String("-99").toULongLong(&ok) == 0ULL && !ok);

        assert(String("2.5").toDouble() == 2.5);
        assert(String("bad").toDouble() == 0.0);
        ok = false;
        assert(String("7.25").toDouble(&ok) == 7.25 && ok);
        assert(String("").toDouble(&ok) == 0.0 && !ok);
        assert(String("1e500").toDouble(&ok) == 0.0 && !ok);

        assert(String("1.5").toFloat() == 1.5f);
        assert(String("bad").toFloat() == 0.0f);
        ok = true;
        assert(String("bad").toFloat(&ok) == 0.0f && !ok);
        ok = true;
        assert(String("1e50").toFloat(&ok) == 0.0f && !ok);

        const String sample("AbCdEfAbCdEf");
        assert(sample.indexOf('d', 0, CaseInsensitive) == 3);
        assert(sample.indexOf('d', 4, CaseInsensitive) == 9);
        assert(sample.indexOf('d', 100, CaseInsensitive) == String::npos);
        assert(sample.indexOf('z', 0, CaseInsensitive) == String::npos);
        assert(String().lastIndexOf('a', String::npos, CaseInsensitive) == String::npos);
        assert(sample.lastIndexOf('c', 5, CaseInsensitive) == 2);
        assert(sample.lastIndexOf('z', String::npos, CaseInsensitive) == String::npos);

        assert(sample.indexOf("cde", 0, CaseInsensitive) == 2);
        assert(sample.indexOf("cde", 3, CaseInsensitive) == 8);
        assert(sample.indexOf("cde", 100, CaseInsensitive) == String::npos);
        assert(sample.indexOf("", 4, CaseInsensitive) == 4);
        assert(sample.indexOf("abcdefghijklmnop", 0, CaseInsensitive) == String::npos);
        assert(sample.indexOf("xyz", 0, CaseInsensitive) == String::npos);

        assert(sample.lastIndexOf("cde", String::npos, CaseInsensitive) == 8);
        assert(sample.lastIndexOf("cde", 5, CaseInsensitive) == 2);
        assert(sample.lastIndexOf("", 3, CaseInsensitive) == 3);
        assert(sample.lastIndexOf("abcdefghijklmnop", String::npos, CaseInsensitive) == String::npos);
        assert(sample.lastIndexOf("xyz", String::npos, CaseInsensitive) == String::npos);

        assert(String::compare("abc", "abc", CaseSensitive) == 0);
        assert(String::compare("abc", "abd", CaseSensitive) < 0);
        assert(String::compare("abd", "abc", CaseSensitive) > 0);
        assert(String::compare("abc", "ABCD", CaseInsensitive) < 0);
        assert(String::compare("ABCD", "abc", CaseInsensitive) > 0);
        assert(String("abc") < String("abd"));
        assert(String("abc") <= String("abc"));
        assert(String("abd") > String("abc"));
        assert(String("abd") >= String("abd"));
        assert(String("abc") != String("def"));

        String mod("aAbBaA");
        mod.replace('a', 'a', CaseSensitive);
        assert(mod == "aAbBaA");
        mod.replace('a', 'x', CaseInsensitive);
        assert(mod == "xxbBxx");
        mod.replace("", "ignored");
        assert(mod == "xxbBxx");
        mod.remove('x', CaseSensitive);
        assert(mod == "bB");

        const String secStr("one::two::three");
        assert(secStr.section("", 0, 1).isEmpty());
        assert(secStr.section("::", -10, 10) == "one::two::three");
        assert(secStr.section("::", 2, 1).isEmpty());
        assert(String("A_sep_B_SEP_C").section("_sep_", 1, 2, CaseInsensitive) == "B_sep_C");

        const StringList enumSplitStr = String("a::b::::c").split("::", String::SkipEmptyParts, CaseSensitive);
        assert(enumSplitStr.size() == 3 && enumSplitStr[1] == "b");
        const StringList enumSplitChar = String("x,,y,").split(',', String::SkipEmptyParts, CaseSensitive);
        assert(enumSplitChar.size() == 2 && enumSplitChar[0] == "x" && enumSplitChar[1] == "y");

        assert(String().repeated(5).isEmpty());
        assert(String("abc").chopped(10).isEmpty());
        String truncAndChop("hello");
        truncAndChop.truncate(100);
        assert(truncAndChop == "hello");
        truncAndChop.chop(100);
        assert(truncAndChop.isEmpty());
        truncAndChop.fill('z');
        assert(truncAndChop.isEmpty());

        String bufStr;
        bufStr.append(static_cast<const char*>(nullptr));
        bufStr.append("abcdef", 3);
        bufStr.push_back('!');
        bufStr.prepend(String(">>"));
        bufStr.prepend('<');
        bufStr.prepend(static_cast<const char*>(nullptr));
        assert(bufStr == "<>>abc!");
        assert(bufStr.count() == 7);
        assert(bufStr.at(0) == '<');
        const String& constBufRef = bufStr;
        assert(constBufRef.at(1) == '>');
        assert(constBufRef.first() == '<' && constBufRef.last() == '!');
        assert(constBufRef.constData()[0] == '<');
        assert(constBufRef.c_str()[0] == '<');
        assert(!constBufRef.toStdString().empty());
        assert(constBufRef.toStdStringView().size() == 7);
        bufStr.resize(9, '.');
        assert(bufStr == "<>>abc!..");
        bufStr.clear();
        assert(bufStr.isEmpty());
    }

    {
        const StringView sv("  Hello Kite View  ");
        assert(sv.count() == 19 && sv.at(2) == 'H');
        assert(sv.trimmed().first() == 'H' && sv.trimmed().last() == 'w');
        assert(sv.simplified() == "Hello Kite View");
        assert(sv.sliced(2, 5) == "Hello" && sv.mid(8, 4) == "Kite" && sv.sliced(100).isEmpty());
        assert(sv.left(7) == "  Hello" && sv.right(6) == "View  " && sv.right(100) == sv);
        assert(sv.chopped(2) == "  Hello Kite View" && sv.chopped(100).isEmpty());

        const StringView word("AbCdEf");
        assert(word.startsWith('A') && word.startsWith('a', CaseInsensitive));
        assert(word.endsWith('f') && word.endsWith('F', CaseInsensitive));
        assert(word.contains('C') && word.contains("CdE"));
        assert(word.lastIndexOf('d') == 3 && word.lastIndexOf("Cd") == 2);
        assert(word != StringView("other") && word == "AbCdEf" && word != "xyz");

        bool svOk = false;
        assert(StringView("123").toInt(&svOk) == 123 && svOk);
        assert(StringView("bad").toInt(&svOk) == 0 && !svOk);
        assert(StringView("bad").toLongLong(&svOk) == 0LL && !svOk);
        assert(StringView("bad").toDouble(&svOk) == 0.0 && !svOk);
        assert(StringView("bad").toULongLong(&svOk) == 0ULL && !svOk);

        const StringViewList keepLines = StringView("a\n\nb").splitLines(String::KeepEmptyParts);
        assert(keepLines.count() == 3 && !keepLines.isEmpty());
        assert(keepLines.at(0) == "a" && keepLines.first() == "a" && keepLines.last() == "b");
        assert(keepLines.toStringList().size() == 3);

        StringViewList customViews;
        customViews.reserve(4);
        customViews.append(StringView("one"));
        customViews.clear();
        assert(customViews.isEmpty());

        const String itemsArr[4] = {"alpha", "beta", "gamma", "delta"};
        const StringListView emptyListView;
        assert(emptyListView.isEmpty() && emptyListView.count() == 0 && emptyListView.join(",") == "");

        const StringListView listView(itemsArr, 4);
        assert(listView.size() == 4 && listView.count() == 4 && !listView.isReversed());
        assert(listView.first() == "alpha" && listView.last() == "delta" && listView.at(1) == "beta");
        assert(listView.first(2).join("-") == "alpha-beta");
        assert(listView.last(2).join("-") == "gamma-delta");
        assert(listView.sliced(1, 2).join("-") == "beta-gamma");
        assert(listView.chopped(1).join("-") == "alpha-beta-gamma");
        assert(listView.skipFirst(10).isEmpty() && listView.skipLast(10).isEmpty());
        assert(listView.first(0).isEmpty() && listView.last(0).isEmpty());
        assert(listView.first(10).size() == 4 && listView.last(10).size() == 4);

        const StringListView revView = listView.reversed();
        assert(revView.isReversed() && revView.first() == "delta" && revView.last() == "alpha");
        assert(revView.first(2).join(",") == "delta,gamma");
        assert(revView.last(2).join(",") == "beta,alpha");
        assert(revView.toList().size() == 4 && revView.toList()[0] == "delta");

        bool threwViewOutOfRange = false;
        try { (void)listView.at(99); } catch (const std::out_of_range&) { threwViewOutOfRange = true; }
        assert(threwViewOutOfRange);

        using namespace Kite::Literals;
        assert(2_KiB == 2048ULL && 1_MiB == 1048576ULL && 1_GiB == 1073741824ULL && 1_TiB == 1099511627776ULL);
        assert(3_KB == 3000ULL && 1_MB == 1000000ULL && 1_GB == 1000000000ULL && 1_TB == 1000000000000ULL);

        // Dopasowanie wildcard (* oraz ?) na StringView oraz String
        assert(StringView("").matchesWildcard(""));
        assert(StringView("").matchesWildcard("*"));
        assert(!StringView("").matchesWildcard("?"));
        assert(!StringView("abc").matchesWildcard(""));
        assert(StringView("XZ1234A").matchesWildcard("XZ*A"));
        assert(StringView("XZ1234A").matchesWildcard("XZ????A"));
        assert(!StringView("XZ123A").matchesWildcard("XZ????A"));
        assert(!StringView("xz1234a").matchesWildcard("XZ*A", CaseSensitive));
        assert(StringView("xz1234a").matchesWildcard("XZ*A", CaseInsensitive));
        assert(StringView("abacabacab").matchesWildcard("*acab"));
        assert(!StringView("abacabacac").matchesWildcard("*acab"));

        const String plate("XZ1234A");
        assert(plate.matchesWildcard("XZ*"));
        assert(plate.matchesWildcard(String("xz*a"), CaseInsensitive));
        assert(!plate.matchesWildcard(String("xz*a"), CaseSensitive));

        // UTF-8 case conversion and CaseInsensitive matching (Polish, German, French, Greek, Cyrillic)
        assert(String("ą").toUpper() == "Ą");
        assert(String("Ą").toLower() == "ą");
        assert(String("Zażółć gęślą jaźń").toUpper() == "ZAŻÓŁĆ GĘŚLĄ JAŹŃ");
        assert(String("ZAŻÓŁĆ GĘŚLĄ JAŹŃ").toLower() == "zażółć gęślą jaźń");
        assert(String("Straße").toUpper() == "STRASSE");
        assert(String("Été & Übung").toUpper() == "ÉTÉ & ÜBUNG");
        assert(String("été & übung").toLower() == "été & übung");
        assert(String("Привет Мир").toUpper() == "ПРИВЕТ МИР");
        assert(String("ПРИВЕТ МИР").toLower() == "привет мир");
        assert(String("Ελλάδα").toUpper() == "ΕΛΛΆΔΑ");

        const String plText("Zażółć gęślą jaźń");
        assert(plText.contains("GĘŚLĄ", CaseInsensitive));
        assert(!plText.contains("GĘŚLĄ", CaseSensitive));
        assert(plText.startsWith("ZAŻÓŁĆ", CaseInsensitive));
        assert(plText.endsWith("JAŹŃ", CaseInsensitive));
        assert(String::equalsIgnoreCase("Łódź", "ŁÓDŹ"));
        assert(plText.indexOf("GĘŚLĄ", 0, CaseInsensitive) == 11);
        assert(plText.lastIndexOf("JAŹŃ", String::npos, CaseInsensitive) == 20);
        assert(String("Łódź łódź").replace("ŁÓDŹ", "Gdańsk", CaseInsensitive) == "Gdańsk Gdańsk");
        assert(StringView("Łódź").matchesWildcard("ł?dź", CaseInsensitive));

        // UTF-8 code-point aware reversed(), charCount(), isValidUtf8(), justified(), trimmed()
        assert(String("łąka").reversed() == "akął");
        assert(String("łąka").size() == 6 && String("łąka").charCount() == 4);
        assert(String("🚀Kite").reversed() == "etiK🚀");
        assert(String("🚀Kite").charCount() == 5);
        assert(String("Łódź").leftJustified(6, '.') == "Łódź..");
        assert(String("Łódź").rightJustified(6, '.') == "..Łódź");
        assert(String("Łódź").leftJustified(2, '.', true) == "Łó");
        assert(String("łąka").isValidUtf8());
        assert(!String("\xFF\xFE").isValidUtf8());
        assert(String("\xC2\xA0  Łódź \xC2\xA0").trimmed() == "Łódź");

        // Zero-copy UTF-8 charAt(charIndex), charAtByte(bytePos), firstChar(), lastChar(), chars()
        const String utfWord("łąka🚀");
        assert(utfWord.charAt(0) == "ł");
        assert(utfWord.charAt(1) == "ą");
        assert(utfWord.charAt(2) == "k");
        assert(utfWord.charAt(3) == "a");
        assert(utfWord.charAt(4) == "🚀");
        assert(utfWord.charAtByte(2) == "ą");
        assert(utfWord.charAtByte(6) == "🚀");
        assert(utfWord.view().charAt(1) == "ą");
        assert(utfWord.view().indexOf("Ą", 0, CaseInsensitive) == 2);
        assert(utfWord.view().lastIndexOf("KA", StringView::npos, CaseInsensitive) == 4);
        assert(utfWord.view().charAtByte(utfWord.view().indexOf("ą")) == "ą");
        assert(utfWord.charAt(1).toUpper() == "Ą");
        assert(utfWord.charAt(0).toUpper() == "Ł");
        const String lodz("Łódź");
        const String lodzUpper("ŁÓDŹ");
        const String emptyStr;
        assert(lodzUpper.charAt(0).toLower() == "ł");
        assert(utfWord.view().toString() == "łąka🚀");
        assert(utfWord.view().toByteArray().toString() == "łąka🚀");
        assert(utfWord.firstChar() == "ł" && utfWord.lastChar() == "🚀");
        assert(lodz.lastChar() == "ź");
        assert(emptyStr.firstChar().isEmpty() && emptyStr.lastChar().isEmpty());

        StringList collectedChars;
        for (StringView ch : utfWord.chars())
            collectedChars.append(ch.toUpper());
        assert(collectedChars.size() == 5);
        assert(collectedChars[0] == "Ł" && collectedChars[1] == "Ą" && collectedChars[4] == "🚀");
        assert(utfWord.chars().size() == 5);
        assert(utfWord.chars().at(1).toUpper() == "Ą");
        assert(utfWord.chars()[4] == "🚀");
        assert(utfWord.chars().atByte(utfWord.indexOf("ą")).toUpper() == "Ą");
        assert(utfWord.chars().first() == "ł" && utfWord.chars().last() == "🚀");
        assert(utfWord.leftChars(2) == "łą" && utfWord.chars().left(2) == "łą");
        assert(utfWord.rightChars(2) == "a🚀" && utfWord.chars().right(2) == "a🚀");
        assert(utfWord.slicedChars(1, 2) == "ąk" && utfWord.chars().sliced(1, 2) == "ąk");
        assert(utfWord.chars().indexOf("ka") == 2);
        assert(utfWord.chars().indexOf("KA", CaseInsensitive) == 2);
        assert(utfWord.chars().sliced(utfWord.chars().indexOf("ka"), 2) == "ka");
        const String twoMeadows("łąka łąka");
        assert(twoMeadows.chars().lastIndexOf("ŁĄKA", CaseInsensitive) == 5);
        const StringList utfSplit = String("aĄbąC").split("ą", KeepEmptyParts, CaseInsensitive);
        assert(utfSplit.size() == 3 && utfSplit[0] == "a" && utfSplit[1] == "b" && utfSplit[2] == "C");
        assert(utfWord.capitalized() == "Łąka🚀");
        assert(emptyStr.capitalized().isEmpty());
        assert(utfWord.firstChar().isLetter() && utfWord.firstChar().isAlphaNumeric());
        assert(!utfWord.lastChar().isLetter());
        assert(StringView("7").isDigit() && StringView("7").isAlphaNumeric());
        assert(StringView("\xC2\xA0").isSpace() && StringView(" ").isSpace());
        assert(StringView("م").isLetter()); // Arabic letter
        assert(StringView("ש").isLetter()); // Hebrew letter
        assert(String("İ").toLower() == "i");
        assert(String("ı").toUpper() == "I");
        bool threwCharAt = false;
        try { (void)utfWord.charAt(99); } catch (const std::out_of_range&) { threwCharAt = true; }
        assert(threwCharAt);

        // String::toHtmlEscaped(), String::toCaseFolded() oraz String::localeAwareCompare()
        const String rawHtml(R"(<div class="x" data-q='a&b'>1 < 2 && 3 > 1</div>)");
        assert(rawHtml.toHtmlEscaped() ==
               "&lt;div class=&quot;x&quot; data-q=&#39;a&amp;b&#39;&gt;1 &lt; 2 &amp;&amp; 3 &gt; 1&lt;/div&gt;");
        assert(String("plain text 123").toHtmlEscaped() == "plain text 123");
        assert(String().toHtmlEscaped().isEmpty());

        assert(String("ŁÓDŹ-ABC_ς").toCaseFolded() == "łódź-abc_σ");
        assert(String("ΟΔΟΣ").toCaseFolded() == String("οδος").toCaseFolded());
        assert(String("ΟΔΌΣ").toCaseFolded() == String("οδός").toCaseFolded());
        assert(String().toCaseFolded().isEmpty());

        assert(String("a").localeAwareCompare("b") < 0);
        assert(String("ą").localeAwareCompare("b") < 0);
        assert(String("b").localeAwareCompare("ą") > 0);
        assert(String("Łódź").localeAwareCompare("łódź") != 0);
        assert(String("Łódź").localeAwareCompare("Łukasz") < 0);
        assert(String("łódź").localeAwareCompare("Łukasz") < 0);
        assert(String::localeAwareCompare("cafe", "café") < 0);
        assert(String::localeAwareCompare("Kite", "Kite") == 0);

        // SplitViewRange: reversed(), takeWhile(), skipWhile(), inspect(), and flat Item
        const StringView logBlob("2026.11.30 old\n2026.12.01 first\n2026.12.02 second");
        int tapped = 0;
        const StringList revRecent = logBlob.splitView('\n')
            .reversed()
            .inspect([&tapped](StringView) { ++tapped; })
            .takeWhile(Kite::Item.startsWith("2026.12"))
            .toList();
        assert(revRecent == (StringList{"2026.12.02 second", "2026.12.01 first"}));
        assert(tapped == 3);

        const StringList afterSkip = StringView("skip1\nskip2\nkeep1\nkeep2").splitView('\n')
            .skipWhile(Kite::Item.startsWith("skip"))
            .toList();
        assert(afterSkip == (StringList{"keep1", "keep2"}));

        // T-12.3: Item.left / Item.right / Item.mid and kB constant / _kB literal
        using namespace Kite::Literals;
        static_assert(Kite::kB == 1000ULL);
        static_assert(Kite::kB == Kite::KB);
        static_assert(4_kB == 4000ULL);
        assert(2 * Kite::kB == 2000ULL);
        assert(10_kB > 9_kB);

        const StringView codesBlob("ERR-1042-DISK\nOK-200-NET\nERR-5030-SRV");
        const List<StringView> errCodes = codesBlob.splitView('\n')
            .where(Kite::Item.left(3) == "ERR")
            .select(Kite::Item.mid(4, 4))
            .toList();
        assert(errCodes == (List<StringView>{"1042", "5030"}));

        const StringList diskLines = codesBlob.splitView('\n')
            .where(Kite::Item.right(4) == "DISK")
            .toList();
        assert(diskLines == (StringList{"ERR-1042-DISK"}));

        // Zero-copy views: splitOnce, splitOnceAny, splitViewAny, lineViews, isBlank, ByteArray::toStringView
        {
            const auto hdr = StringView("Authorization: Bearer abc=123=").splitOnce(':');
            assert(hdr && hdr.first == "Authorization" && hdr.second.trimmed() == "Bearer abc=123=");

            const auto flagOnly = StringView("debug_mode").splitOnce('=');
            assert(!flagOnly && flagOnly.first == "debug_mode" && flagOnly.second.isEmpty());

            const auto sepMulti = StringView("alpha::beta::gamma").splitOnce("::");
            assert(sepMulti && sepMulti.first == "alpha" && sepMulti.second == "beta::gamma");

            const auto pathCut = StringView("dir\\sub/file.txt").splitOnceAny("/\\");
            assert(pathCut && pathCut.first == "dir" && pathCut.second == "sub/file.txt");

            const StringList segs = StringView("/var\\log//app/").splitViewAny("/\\", String::SkipEmptyParts).toList();
            assert(segs == (StringList{"var", "log", "app"}));

            const StringList parsedLines = StringView("Host: localhost\r\n   \r\nX-Test: 1\n")
                .lineViews()
                .where(!Kite::Item.isBlank())
                .toList();
            assert(parsedLines == (StringList{"Host: localhost", "X-Test: 1"}));

            const ByteArray rawBytes("k1=v1&k2=v2");
            const auto firstParam = rawBytes.view().splitOnce('&');
            assert(firstParam && firstParam.first.toStringView() == "k1=v1" && firstParam.second.toStringView() == "k2=v2");
            assert(rawBytes.toStringView() == "k1=v1&k2=v2");
            assert(firstParam.first.toStringView().toString() == "k1=v1");

            const String symText("Kite-UTF8");
            assert(symText.toByteArrayView().toStringView() == "Kite-UTF8");
            assert(symText.view().toByteArrayView().size() == 9);

            // Shared TextViewRangeBase mixin + Utf8CharView (s.chars()) + multibyte UTF-8 (Polish, Cyrillic, Greek, emoji)
            const String mixed("🚀Łódź-2026-Мир-Ω!");
            assert(mixed.chars().count(Kite::Item.isLetter()) == 8); // Ł, ó, d, ź, М, и, р, Ω
            assert(mixed.chars().count(Kite::Item.isDigit()) == 4);
            assert(mixed.chars().where(Kite::Item.isLetter()).join() == "ŁódźМирΩ");
            assert(StringView("12345").chars().all(Kite::Item.isDigit()));
            assert(StringView("🚀-Ł-Ω").chars().where(Kite::Item != "-").join() == "🚀ŁΩ");
            assert(StringView("one, two, three").splitView(',').trimmed().join(" | ") == "one | two | three");
            assert(StringView("a:b:c:d").splitView(':').at(2) == "c");
            assert(StringView("a:b:c:d").splitView(':').last() == "d");
            assert(StringView("/var/log/../etc").splitView('/').any(Kite::Item == ".."));

            assert(String("  name  ").trimmedView() == "name");
            assert(ByteArray("  name  ").trimmedView() == "name");
            assert(String("Łódź").chars().count() == 4);
            assert(String("abc").toByteArrayView().size() == 3);
            assert(String("Łódź").charAt(1) == "ó");
            assert((StringList{"a", "b"}.reversedView().first() == "b"));
            assert((List<int>{1, 2, 3}.asSpan().size() == 3));
        }
    }

    return 0;
}
