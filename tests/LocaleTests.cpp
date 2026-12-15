#include <Kite/Core.h>

#include "TestAssert.h"

namespace
{
    struct EnvSnapshot
    {
        bool hadLcAll = false;
        String lcAll;
        bool hadLcMessages = false;
        String lcMessages;
        bool hadLang = false;
        String lang;

        EnvSnapshot()
            : hadLcAll(Env::contains("LC_ALL"))
            , lcAll(Env::get("LC_ALL"))
            , hadLcMessages(Env::contains("LC_MESSAGES"))
            , lcMessages(Env::get("LC_MESSAGES"))
            , hadLang(Env::contains("LANG"))
            , lang(Env::get("LANG"))
        {
        }

        ~EnvSnapshot()
        {
            restore("LC_ALL", hadLcAll, lcAll);
            restore("LC_MESSAGES", hadLcMessages, lcMessages);
            restore("LANG", hadLang, lang);
        }

        static void restore(StringView name, bool existed, const String& value)
        {
            if (existed)
                Env::set(name, value);
            else
                Env::unset(name);
        }
    };

    void testCAndSpecialNames()
    {
        const Locale cLoc = Locale::c();
        assert(cLoc.name() == "C");
        assert(cLoc.bcp47Name() == "en");
        assert(cLoc.languageCode() == "C");
        assert(cLoc.countryCode().isEmpty());
        assert(cLoc.territoryCode().isEmpty());
        assert(cLoc.decimalPoint() == '.');
        assert(cLoc.groupSeparator() == ',');

        const Locale emptyLoc("");
        assert(emptyLoc == cLoc);
        assert(emptyLoc.name() == "C");
        assert(emptyLoc.bcp47Name() == "en");

        const Locale posixLoc("  POSIX  ");
        assert(posixLoc == cLoc);

        const Locale explicitCLoc("C");
        assert(explicitCLoc == cLoc);

        const Locale onlySeparators("___");
        assert(onlySeparators == cLoc);
        assert(onlySeparators.name() == "C");

        const Locale onlyDashes("---");
        assert(onlyDashes == cLoc);
    }

    void testParsingAndFormatting()
    {
        const Locale pl("  pl_PL.UTF-8@euro  ");
        assert(pl.name() == "pl_PL");
        assert(pl.bcp47Name() == "pl-PL");
        assert(pl.languageCode() == "pl");
        assert(pl.countryCode() == "PL");
        assert(pl.territoryCode() == "PL");
        assert(pl.decimalPoint() == ',');
        assert(pl.groupSeparator() == ' ');

        const Locale us("en-US");
        assert(us.name() == "en_US");
        assert(us.bcp47Name() == "en-US");
        assert(us.languageCode() == "en");
        assert(us.countryCode() == "US");
        assert(us.territoryCode() == "US");
        assert(us.decimalPoint() == '.');
        assert(us.groupSeparator() == ',');
        assert(us.code() == "en-US");
        assert(us.toString() == "en_US");
        assert(Locale::fromString("pl-PL") == pl);
        assert(Locale::fromBcp47("en-US") == us);

        const Variant locVar(pl);
        assert(locVar.toLocale() == pl);
        assert(Variant("tr-TR").toLocale().code() == "tr-TR");

        const Locale tr("tr_TR");
        assert(tr.toUpper("istanbul") == "İSTANBUL");
        assert(pl.toUpper("istanbul") == "ISTANBUL");
        assert(tr.toLower("IĞDIR") == "ığdır");
        assert(tr.equalsIgnoreCase("istanbul", "İSTANBUL"));

        const Locale ar("ar_SA");
        const Locale fa("fa_IR");
        const Locale he("he_IL");
        assert(ar.isRightToLeft() && ar.htmlDirection() == "rtl");
        assert(fa.isRightToLeft() && he.isRightToLeft());
        assert(pl.isLeftToRight() && pl.htmlDirection() == "ltr");

        StringList words = {"zebra", "ącki", "żaba", "alfa", "ćma", "łódź"};
        words.sort(pl);
        assert(words[0] == "alfa" && words[1] == "ącki" && words[2] == "ćma" &&
               words[3] == "łódź" && words[4] == "zebra" && words[5] == "żaba");
        const StringList descWords = words.sorted(pl, DescendingOrder);
        assert(words.sorted(pl, Descending)[0] == "żaba");
        assert(descWords[0] == "żaba" && descWords[5] == "alfa");

        const Locale langOnly("de.UTF-8@euro");
        assert(langOnly.name() == "de");
        assert(langOnly.bcp47Name() == "de");
        assert(langOnly.languageCode() == "de");
        assert(langOnly.countryCode().isEmpty());
        assert(langOnly.territoryCode().isEmpty());
        assert(langOnly.decimalPoint() == ',');
        assert(langOnly.groupSeparator() == ' ');

        const Locale threePart("zh-Hans-CN");
        assert(threePart.name() == "zh_CN");
        assert(threePart.bcp47Name() == "zh-CN");
        assert(threePart.languageCode() == "zh");
        assert(threePart.countryCode() == "CN");
        assert(threePart.decimalPoint() == '.');
        assert(threePart.groupSeparator() == ',');

        const Locale ja("ja_JP");
        assert(ja.decimalPoint() == '.');
        assert(ja.groupSeparator() == ',');

        const Locale ko("ko_KR");
        assert(ko.decimalPoint() == '.');
        assert(ko.groupSeparator() == ',');
    }

    void testComparisons()
    {
        const Locale pl1("pl_PL");
        const Locale pl2("PL-pl.UTF-8");
        const Locale plNoCountry("pl");
        const Locale de("de_DE");

        assert(pl1 == pl2);
        assert(!(pl1 != pl2));
        assert(pl1 != plNoCountry);
        assert(!(pl1 == plNoCountry));
        assert(pl1 != de);
    }

    void testSystemAndDefaultConstructor()
    {
        const EnvSnapshot snapshot;

        Env::unset("LC_ALL");
        Env::unset("LC_MESSAGES");
        Env::set("LANG", "fr_FR.UTF-8");

        const Locale sysFromLang = Locale::system();
        assert(sysFromLang.name() == "fr_FR");

        const Locale defaultFromLang;
        assert(defaultFromLang == sysFromLang);
        assert(defaultFromLang.bcp47Name() == "fr-FR");
        assert(defaultFromLang.decimalPoint() == ',');
        assert(defaultFromLang.groupSeparator() == ' ');

        Env::set("LC_MESSAGES", "es_ES");
        assert(Locale::system().name() == "es_ES");

        Env::set("LC_ALL", "it_IT");
        assert(Locale::system().name() == "it_IT");

        Env::set("LC_ALL", "POSIX");
        Env::unset("LC_MESSAGES");
        Env::set("LANG", "POSIX");
        const Locale fallbackC = Locale::system();
        assert(fallbackC.name() == "C");
        assert(fallbackC == Locale::c());

        Env::unset("LC_ALL");
        Env::unset("LC_MESSAGES");
        Env::unset("LANG");
        const Locale fallbackUnset = Locale::system();
#ifdef _WIN32
        assert(!fallbackUnset.name().isEmpty());
#else
        assert(fallbackUnset.name() == "C");
#endif
    }
} // namespace

int main()
{
    testCAndSpecialNames();
    testParsingAndFormatting();
    testComparisons();
    testSystemAndDefaultConstructor();
    return 0;
}
