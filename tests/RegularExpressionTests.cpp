#include <Kite/RegularExpression.h>

#include "TestAssert.h"

using Kite::CaseSensitive;
using Kite::RegularExpression;
using Kite::RegularExpressionMatch;
using Kite::String;
using Kite::StringList;
using Kite::StringView;

namespace
{
    void testConstructorsAndProperties()
    {
        const RegularExpression defaultRx;
        assert(!defaultRx.isValid());
        assert(defaultRx.pattern().isEmpty());
        assert(defaultRx.patternOptions() == RegularExpression::NoPatternOption);
        assert(defaultRx.errorString().isEmpty());

        const RegularExpression nullPtrRx(static_cast<const char*>(nullptr));
        assert(nullPtrRx.isValid());
        assert(nullPtrRx.pattern().isEmpty());

        const StringView svPattern(R"([a-z]+)");
        RegularExpression svRx(svPattern, RegularExpression::CaseInsensitiveOption);
        assert(svRx.isValid());
        assert(svRx.pattern() == "[a-z]+");
        assert(svRx.patternOptions() == RegularExpression::CaseInsensitiveOption);

        svRx.setPattern(R"(^line\d+$)");
        assert(svRx.isValid());
        assert(svRx.pattern() == R"(^line\d+$)");
        assert(!svRx.match("first\nLINE2\nthird").hasMatch());

        svRx.setPatternOptions(RegularExpression::CaseInsensitiveOption | RegularExpression::MultilineOption);
        assert(svRx.isValid());
        assert(
            svRx.patternOptions()
            == (RegularExpression::CaseInsensitiveOption | RegularExpression::MultilineOption)
        );
        const RegularExpressionMatch mlMatch = svRx.match("first\nLINE2\nthird");
        assert(mlMatch.hasMatch());
        assert(static_cast<bool>(mlMatch));
        assert(mlMatch.captured(0) == "LINE2");
    }

    void testMatchAndCapturedAccessors()
    {
        const RegularExpressionMatch emptyMatch;
        assert(!emptyMatch.hasMatch());
        assert(!static_cast<bool>(emptyMatch));
        assert(emptyMatch.lastCapturedIndex() == -1);
        assert(emptyMatch.captured(0).isEmpty());
        assert(emptyMatch.capturedTexts().isEmpty());
        assert(emptyMatch.capturedStart(0) == String::npos);
        assert(emptyMatch.capturedLength(0) == 0);
        assert(emptyMatch.capturedEnd(0) == String::npos);

        const RegularExpression rx(R"((\d{4})-(\d{2})-(\d{2}))");
        assert(rx.isValid());

        const RegularExpressionMatch m = rx.match("Data: 2026-11-26, godzina 06:15");
        assert(m.hasMatch());
        assert(static_cast<bool>(m));
        assert(m.lastCapturedIndex() == 3);
        assert(m.captured(0) == "2026-11-26");
        assert(m.captured(1) == "2026");
        assert(m.captured(2) == "11");
        assert(m.captured(3) == "26");
        assert(m.capturedStart(1) == 6);
        assert(m.capturedLength(1) == 4);
        assert(m.capturedEnd(1) == 10);

        // Poza zakresem grup
        assert(m.captured(-1).isEmpty());
        assert(m.captured(99).isEmpty());
        assert(m.capturedStart(-1) == String::npos);
        assert(m.capturedStart(99) == String::npos);
        assert(m.capturedLength(-1) == 0);
        assert(m.capturedLength(99) == 0);
        assert(m.capturedEnd(-1) == String::npos);
        assert(m.capturedEnd(99) == String::npos);

        const StringList texts = m.capturedTexts();
        assert(texts.size() == 4);
        assert(texts[0] == "2026-11-26");
        assert(texts[1] == "2026");
        assert(texts[2] == "11");
        assert(texts[3] == "26");

        // Opcjonalna niedopasowana grupa przechwytujaca
        const RegularExpression optRx(R"((opt-)?value)");
        const RegularExpressionMatch optMatch = optRx.match("value");
        assert(optMatch.hasMatch());
        assert(optMatch.lastCapturedIndex() == 1);
        assert(optMatch.captured(0) == "value");
        assert(optMatch.captured(1).isEmpty());
        assert(optMatch.capturedStart(1) == String::npos);
        assert(optMatch.capturedLength(1) == 0);
        assert(optMatch.capturedEnd(1) == String::npos);

        // Dopasowanie z offsetem oraz przypadki brzegowe
        const RegularExpressionMatch offsetMatch = rx.match("2025-01-01 i 2026-12-31", 11);
        assert(offsetMatch.hasMatch());
        assert(offsetMatch.captured(0) == "2026-12-31");
        assert(offsetMatch.capturedStart(0) == 13);

        assert(!rx.match("abc", 100).hasMatch());
        assert(!rx.match(static_cast<const char*>(nullptr)).hasMatch());
    }

    void testGlobalMatchAndZeroLength()
    {
        const RegularExpression numRx(R"(\d+)");
        const auto allNums = numRx.globalMatch("a=10, b=205, c=7");
        assert(allNums.size() == 3);
        assert(allNums[0].captured(0) == "10");
        assert(allNums[1].captured(0) == "205");
        assert(allNums[2].captured(0) == "7");

        const auto offsetNums = numRx.globalMatch("a=10, b=205, c=7", 5);
        assert(offsetNums.size() == 2);
        assert(offsetNums[0].captured(0) == "205");
        assert(offsetNums[1].captured(0) == "7");

        assert(numRx.globalMatch("abc", 50).isEmpty());
        assert(numRx.globalMatch(static_cast<const char*>(nullptr)).isEmpty());

        // Dopasowania o zerowej dlugosci (len == 0 i koniec lancucha)
        const RegularExpression zeroLenRx("a*");
        const auto zeroMatches = zeroLenRx.globalMatch("b");
        assert(zeroMatches.size() == 2);
        assert(zeroMatches[0].capturedLength(0) == 0);
        assert(zeroMatches[1].capturedLength(0) == 0);
    }

    void testReplaceEscapeAndInvalidPattern()
    {
        const RegularExpression ciRx("error", RegularExpression::CaseInsensitiveOption);
        assert(ciRx.match("Critical ERROR detected").hasMatch());
        assert(ciRx.replaceIn("Error: minor error", "WARN") == "WARN: minor WARN");
        assert(ciRx.replaceIn(static_cast<const char*>(nullptr), "WARN").isEmpty());
        assert(ciRx.replaceIn("error", static_cast<const char*>(nullptr)).isEmpty());

        const String allMeta = R"(\^$.|?*+()[]{}abc)";
        const String escaped = RegularExpression::escape(allMeta);
        assert(escaped == R"(\\\^\$\.\|\?\*\+\(\)\[\]\{\}abc)");

        const RegularExpression broken("[unclosed");
        assert(!broken.isValid());
        assert(!broken.errorString().isEmpty());
        assert(broken.captureCount() == -1);
        assert(broken.namedCaptureGroups().isEmpty());
        assert(!broken.match("test").hasMatch());
        assert(broken.globalMatch("test").isEmpty());
        assert(broken.replaceIn("unchanged", "X") == "unchanged");
    }

    void testAnchoredAndWildcard()
    {
        assert(RegularExpression::anchoredPattern("foo|bar") == "^(?:foo|bar)$");
        const RegularExpression anchoredRx(RegularExpression::anchoredPattern("foo|bar"));
        assert(anchoredRx.isValid());
        assert(anchoredRx.match("foo").hasMatch());
        assert(anchoredRx.match("bar").hasMatch());
        assert(!anchoredRx.match("foobar").hasMatch());
        assert(!anchoredRx.match("xfoo").hasMatch());

        const String wcRxStr = RegularExpression::wildcardToRegularExpression("file_?.txt*");
        assert(wcRxStr == R"(^(?:file_.\.txt.*)$)");

        const RegularExpression wcDefault = RegularExpression::fromWildcard("*.CPP");
        assert(wcDefault.isValid());
        assert(wcDefault.match("main.cpp").hasMatch());
        assert(wcDefault.match("MAIN.CPP").hasMatch());
        assert(!wcDefault.match("main.cpp.bak").hasMatch());

        const RegularExpression wcSensitive = RegularExpression::fromWildcard("*.CPP", CaseSensitive);
        assert(wcSensitive.isValid());
        assert(!wcSensitive.match("main.cpp").hasMatch());
        assert(wcSensitive.match("MAIN.CPP").hasMatch());
    }

    void testCaptureCountAndNamedGroups()
    {
        const RegularExpression noGroups(R"(\d+)");
        assert(noGroups.isValid());
        assert(noGroups.captureCount() == 0);
        const StringList noGroupNames = noGroups.namedCaptureGroups();
        assert(noGroupNames.size() == 1);
        assert(noGroupNames[0].isEmpty());

        const RegularExpression multiGroups(R"((\d{4})-(?:\d{2})-(\d{2})|\(ignored\)|[(])");
        assert(multiGroups.isValid());
        assert(multiGroups.captureCount() == 2);
        const StringList multiNames = multiGroups.namedCaptureGroups();
        assert(multiNames.size() == 3);
        assert(multiNames[0].isEmpty());
        assert(multiNames[1].isEmpty());
        assert(multiNames[2].isEmpty());

        const RegularExpression namedRx(R"((?<year>\d{4})-(\d{2})-(?:day:)(?<day>\d{2}))");
        assert(namedRx.isValid());
        assert(namedRx.pattern() == R"((?<year>\d{4})-(\d{2})-(?:day:)(?<day>\d{2}))");
        assert(namedRx.captureCount() == 3);
        const StringList names = namedRx.namedCaptureGroups();
        assert(names.size() == 4);
        assert(names[0].isEmpty());
        assert(names[1] == "year");
        assert(names[2].isEmpty());
        assert(names[3] == "day");

        const RegularExpressionMatch m = namedRx.match("2026-12-day:10");
        assert(m.hasMatch());
        assert(m.hasCaptured(1));
        assert(m.hasCaptured("year"));
        assert(m.hasCaptured("day"));
        assert(!m.hasCaptured("missing"));
        assert(m.captured(1) == "2026");
        assert(m.captured("year") == "2026");
        assert(m.captured(2) == "12");
        assert(m.captured(3) == "10");
        assert(m.captured("day") == "10");
        assert(m.captured("missing", "fallback") == "fallback");
        assert(m.capturedStart("day") == 12);
        assert(m.capturedLength("day") == 2);
        assert(m.capturedEnd("day") == 14);
        assert(m.capturedStart("missing") == String::npos);
        assert(m.capturedLength("missing") == 0);
        assert(m.capturedEnd("missing") == String::npos);

        const auto map = m.capturedMap();
        assert(map.size() == 2);
        assert(map.value("year") == "2026");
        assert(map.value("day") == "10");
    }

    void testErgonomicHelpers()
    {
        const RegularExpression rx(R"((?<key>[a-z]+)=(?<val>\d+))");
        assert(rx.isMatch("host=127, port=8080"));
        assert(rx.containsMatch("port=8080"));
        assert(!rx.isMatch("no_digits_here"));
        assert(!rx.isMatch(static_cast<const char*>(nullptr)));

        assert(rx.extract("port=8080", "key") == "port");
        assert(rx.extract("port=8080", "val") == "8080");
        assert(rx.extract("port=8080", 2) == "8080");
        assert(rx.extract("invalid", "val", "80") == "80");

        const RegularExpression sepRx(R"(\s*[,;]\s*)");
        const StringList allParts = sepRx.split("a, b ; c,,d");
        assert(allParts.size() == 5);
        assert(allParts[0] == "a");
        assert(allParts[1] == "b");
        assert(allParts[2] == "c");
        assert(allParts[3].isEmpty());
        assert(allParts[4] == "d");

        const StringList nonEmpty = sepRx.split("a, b ; c,,d", Kite::SkipEmptyParts);
        assert(nonEmpty.size() == 4);
        assert(nonEmpty[3] == "d");
    }
} // namespace

int main()
{
    testConstructorsAndProperties();
    testMatchAndCapturedAccessors();
    testGlobalMatchAndZeroLength();
    testReplaceEscapeAndInvalidPattern();
    testAnchoredAndWildcard();
    testCaptureCountAndNamedGroups();
    testErgonomicHelpers();
    return 0;
}
