#include <Kite/Core.h>

#include <cstdio>
#include <ctime>
#ifdef _WIN32
#include <sys/utime.h>
#else
#include <utime.h>
#endif

namespace
{
    struct CapturedLog
    {
        Kite::MsgType type;
        String file;
        int line = 0;
        String function;
        String category;
        String message;
    };

    struct CustomPoint
    {
        int x = 0;
        int y = 0;
    };

    std::ostream& operator<<(std::ostream& os, const CustomPoint& pt)
    {
        os << "Point(" << pt.x << ',' << pt.y << ')';
        return os;
    }

} // namespace

namespace Kite
{
    template <typename T>
    std::ostream& operator<<(std::ostream& os, const List<T>& list)
    {
        os << '[';
        for (sizetype i = 0; i < list.size(); ++i)
        {
            if (i > 0)
                os << ", ";
            os << list[i];
        }
        os << ']';
        return os;
    }

    template <typename K, typename V>
    std::ostream& operator<<(std::ostream& os, const Map<K, V>& map)
    {
        os << '{';
        bool first = true;
        for (const auto& [k, v] : map)
        {
            if (!first)
                os << ", ";
            first = false;
            os << k << ": " << v;
        }
        os << '}';
        return os;
    }

    template <typename T>
    std::ostream& operator<<(std::ostream& os, const Set<T>& set)
    {
        os << '{';
        bool first = true;
        for (const auto& item : set)
        {
            if (!first)
                os << ", ";
            first = false;
            os << item;
        }
        os << '}';
        return os;
    }

    template <typename A, typename B>
    std::ostream& operator<<(std::ostream& os, const Pair<A, B>& p)
    {
        os << '(' << p.first << ", " << p.second << ')';
        return os;
    }

    std::ostream& operator<<(std::ostream& os, const Date& d)
    {
        os << d.toString();
        return os;
    }

    std::ostream& operator<<(std::ostream& os, const Time& t)
    {
        os << t.toString();
        return os;
    }

    std::ostream& operator<<(std::ostream& os, const Url& u)
    {
        os << u.toString();
        return os;
    }
} // namespace Kite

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
    // 0. Konwersje poziomow i prefiksow
    CHECK(Kite::toLogLevel(Kite::DebugMsg) == Kite::LogLevel::Debug);
    CHECK(Kite::toLogLevel(Kite::InfoMsg) == Kite::LogLevel::Info);
    CHECK(Kite::toLogLevel(Kite::WarningMsg) == Kite::LogLevel::Warning);
    CHECK(Kite::toLogLevel(Kite::CriticalMsg) == Kite::LogLevel::Critical);
    CHECK(Kite::toMsgType(Kite::LogLevel::Debug) == Kite::DebugMsg);
    CHECK(Kite::toMsgType(Kite::LogLevel::Info) == Kite::InfoMsg);
    CHECK(Kite::toMsgType(Kite::LogLevel::Warning) == Kite::WarningMsg);
    CHECK(Kite::toMsgType(Kite::LogLevel::Critical) == Kite::CriticalMsg);

    CHECK(String(Kite::DebugDetail::levelPrefix(Kite::DebugMsg)) == "[DEBUG] ");
    CHECK(String(Kite::DebugDetail::levelPrefix(Kite::InfoMsg)) == "[INFO] ");
    CHECK(String(Kite::DebugDetail::levelPrefix(Kite::WarningMsg)) == "[WARN] ");
    CHECK(String(Kite::DebugDetail::levelPrefix(Kite::CriticalMsg)) == "[ERROR] ");
    CHECK(String(Kite::DebugDetail::levelPrefix(static_cast<Kite::MsgType>(99))).isEmpty());
    CHECK(String(Kite::DebugDetail::levelPrefix(Kite::LogLevel::Warning)) == "[WARN] ");

    List<CapturedLog> captured;

    const auto previousHandler = Kite::installMessageHandler(
        [&](Kite::MsgType type, const Kite::MessageContext& ctx, const String& msg)
        {
            captured.push_back(CapturedLog{
                type,
                String(ctx.file ? ctx.file : ""),
                ctx.line,
                String(ctx.function ? ctx.function : ""),
                String(ctx.category ? ctx.category : "default"),
                msg
            });
        }
    );
    CHECK(!previousHandler);

    // 4. Manipulators space(), nospace(), quote(), noquote(), and mid-stream switching
    captured.clear();
    cInfo().nospace().noquote() << "ID=" << 42 << ";HOST=" << String("srv1");
    CHECK(captured.size() == 1);
    CHECK(captured[0].message == "ID=42;HOST=srv1");

    captured.clear();
    {
        Kite::Debug dbg = cDebug().nospace();
        dbg << "key" << '=' << 7;
        dbg.space() << "quoted:" << String("abc");
        dbg.noquote() << String("raw");
        dbg.quote() << 'Z';
        dbg.noquote() << 'W';
    }
    CHECK(captured.size() == 1);
    CHECK(captured[0].message == R"("key""="7 "quoted:" "abc" raw "Z" W)");

    // 5. Type formatting: String, StringView, StringList, StringViewList, ByteArray, DateTime, Date, Time, Url,
    //    List, Map, Set, Pair, Variant, and std::ostream types
    captured.clear();
    const char* nullPtrStr = nullptr;
    const String strVal("hello");
    const StringView svVal("view");
    const StringList emptyStrList;
    const StringList singleStrList = {"only"};
    const StringList multiStrList = {"a", "b"};
    const StringViewList emptySvList;
    StringViewList multiSvList;
    multiSvList.append(StringView("v1"));
    multiSvList.append(StringView("v2"));
    const ByteArray emptyBytes;
    const ByteArray bytes("AB");
    const DateTime validDt = DateTime::fromIsoString("2026-11-25T12:00:00");
    const DateTime invalidDt;
    const Date dateVal(2026, 11, 25);
    const Time timeVal(14, 35, 59);
    const Url urlVal("https://example.com");

    cWarning().noquote() << nullPtrStr << strVal << svVal << emptyStrList << singleStrList << multiStrList
                         << emptySvList << multiSvList << emptyBytes << bytes << validDt << invalidDt
                         << dateVal.toString() << timeVal.toString() << urlVal.toString();

    CHECK(captured.size() == 1);
    CHECK(captured[0].type == Kite::WarningMsg);
    CHECK(
        captured[0].message ==
        R"((null) hello view () ("only") ("a", "b") () ("v1", "v2")  4142 2026-11-25T12:00:00 DateTime(Invalid) 2026-11-25 14:35:59 https://example.com)"
    );

    // Formatting Variant (bool, int64, uint64, double, String, ByteArray, null) and List, Map, Set, Pair, ostream
    captured.clear();
    List<int> intList = {10, 20, 30};
    Map<String, int> sampleMap;
    sampleMap.insert("alpha", 1);
    sampleMap.insert("beta", 2);
    Set<String> sampleSet;
    sampleSet.insert("tag1");
    sampleSet.insert("tag2");
    const Pair<String, int> samplePair = makePair(String("port"), 9000);

    const CustomPoint pt{3, -4};
    cDebug().noquote() << Variant() << Variant(99) << Variant(static_cast<Kite::uint64>(1234)) << Variant(2.5)
                       << Variant(true) << Variant(String("vstr")) << Variant(ByteArray("ok")) << intList
                       << sampleMap << sampleSet << samplePair << dateVal << timeVal << urlVal << pt;

    CHECK(captured.size() == 1);
    CHECK(captured[0].message.contains("99 1234"));
    CHECK(captured[0].message.contains("true vstr ok [10, 20, 30] {alpha: 1, beta: 2}"));
    CHECK(captured[0].message.contains("tag1"));
    CHECK(captured[0].message.contains("tag2"));
    CHECK(captured[0].message.contains("(port, 9000)"));
    CHECK(captured[0].message.contains(dateVal.toString()));
    CHECK(captured[0].message.contains(timeVal.toString()));
    CHECK(captured[0].message.contains(urlVal.toString()));
    CHECK(captured[0].message.endsWith(" Point(3,-4)"));

    // 6. Copying and moving Debug object and setEnabled / isEnabled
    captured.clear();
    {
        Kite::Debug d1 = cInfo().noquote();
        CHECK(d1.isEnabled());
        d1 << "part1";
        {
            Kite::Debug d2 = d1;
            d2 << "part2";
            Kite::Debug d3 = std::move(d2);
            d3 << "part3";
        }
        CHECK(captured.isEmpty());
    }
    CHECK(captured.size() == 1);
    CHECK(captured[0].message == "part1 part2 part3");

    captured.clear();
    {
        Kite::Debug disabledStream = cDebug();
        disabledStream.setEnabled(false);
        CHECK(!disabledStream.isEnabled());
        disabledStream << "should-not-appear" << 123;
    }
    CHECK(captured.isEmpty());

    // 7. Ad-hoc cDebug("cat") categories and object-based LoggingCategory (all levels and defaultLevel)
    captured.clear();
    cDebug("http").noquote() << "GET /health";
    cInfo("http").noquote() << "200 OK";
    cWarning("http").noquote() << "Slow response";
    cCritical("http").noquote() << "502 Bad Gateway";

    CHECK(captured.size() == 4);
    CHECK(captured[0].type == Kite::DebugMsg);
    CHECK(captured[1].type == Kite::InfoMsg);
    CHECK(captured[2].type == Kite::WarningMsg);
    CHECK(captured[3].type == Kite::CriticalMsg);
    for (sizetype i = 0; i < captured.size(); ++i)
        CHECK(captured[i].category == "http");

    constexpr LoggingCategory lcNull(nullptr);
    CHECK(String(lcNull.categoryName()) == "default");
    CHECK(lcNull.defaultLevel() == LogLevel::Debug);

    constexpr LoggingCategory lcDb("db");
    CHECK(String(lcDb.categoryName()) == "db");
    CHECK(lcDb.defaultLevel() == LogLevel::Debug);
    CHECK(lcDb.isDebugEnabled());
    CHECK(lcDb.isInfoEnabled());
    CHECK(lcDb.isWarningEnabled());
    CHECK(lcDb.isCriticalEnabled());

    captured.clear();
    lcDb.debug().noquote() << "db-d";
    lcDb.info().noquote() << "db-i";
    lcDb.warning().noquote() << "db-w";
    lcDb.critical().noquote() << "db-c";
    cDebug(lcDb).noquote() << "macro-d";
    cInfo(lcDb).noquote() << "macro-i";
    cWarning(lcDb).noquote() << "macro-w";
    cCritical(lcDb).noquote() << "macro-c";
    CHECK(captured.size() == 8);
    for (sizetype i = 0; i < captured.size(); ++i)
        CHECK(captured[i].category == "db");

    // Category with elevated defaultLevel = LogLevel::Warning
    constexpr LoggingCategory lcTls("net.tls", LogLevel::Warning);
    CHECK(lcTls.defaultLevel() == LogLevel::Warning);
    CHECK(!lcTls.isDebugEnabled());
    CHECK(!lcTls.isInfoEnabled());
    CHECK(lcTls.isWarningEnabled());
    CHECK(lcTls.isCriticalEnabled());

    captured.clear();
    lcTls.debug() << "hidden-tls-debug";
    lcTls.info() << "hidden-tls-info";
    lcTls.warning().noquote() << "visible-tls-warn";
    lcTls.critical().noquote() << "visible-tls-crit";
    CHECK(captured.size() == 2);
    CHECK(captured[0].type == Kite::WarningMsg);
    CHECK(captured[1].type == Kite::CriticalMsg);

    // 8. Filter rules: wildcards *, prefixes, level masks, addFilterRules, setCategoryLevel, clearFilterRules
    LoggingCategory::setFilterRules(R"(
        # Komentarz nagłówkowy
        *.debug=false; *.info=0
        net.*.debug=yes
        net.tls.info=on
        noisy=off
        "quoted.cat.warning" = "false"
        'single.cat.critical' = 'no'
        invalid_line_without_separator
        =missing_lhs
        unknown.debug=maybe
    )");

    constexpr LoggingCategory lcNetHttp("net.http");
    CHECK(!lcDb.isDebugEnabled());
    CHECK(!lcDb.isInfoEnabled());
    CHECK(lcDb.isWarningEnabled());
    CHECK(lcDb.isCriticalEnabled());

    CHECK(lcNetHttp.isDebugEnabled());
    CHECK(!lcNetHttp.isInfoEnabled());

    CHECK(lcTls.isDebugEnabled());
    CHECK(lcTls.isInfoEnabled());

    constexpr LoggingCategory lcNoisy("noisy");
    CHECK(!lcNoisy.isDebugEnabled());
    CHECK(!lcNoisy.isInfoEnabled());
    CHECK(!lcNoisy.isWarningEnabled());
    CHECK(!lcNoisy.isCriticalEnabled());

    constexpr LoggingCategory lcQuoted("quoted.cat");
    CHECK(!lcQuoted.isWarningEnabled());
    CHECK(lcQuoted.isCriticalEnabled());

    constexpr LoggingCategory lcSingle("single.cat");
    CHECK(!lcSingle.isCriticalEnabled());

    LoggingCategory::addFilterRules("noisy.critical=1\ndb.DEBUG=TRUE");
    CHECK(lcNoisy.isCriticalEnabled());
    CHECK(!lcNoisy.isWarningEnabled());
    CHECK(lcDb.isDebugEnabled());

    LoggingCategory::setCategoryLevel("", LogLevel::Critical);
    LoggingCategory::setCategoryLevel("service.*", LogLevel::Warning);
    constexpr LoggingCategory lcSvcAuth("service.auth");
    CHECK(!lcSvcAuth.isDebugEnabled());
    CHECK(!lcSvcAuth.isInfoEnabled());
    CHECK(lcSvcAuth.isWarningEnabled());
    CHECK(lcSvcAuth.isCriticalEnabled());

    LoggingCategory::clearFilterRules();
    CHECK(lcNoisy.isDebugEnabled());
    CHECK(lcSvcAuth.isDebugEnabled());

    // 9. Globalny setLogLevel(LogLevel) i setLogLevel(MsgType) oraz logLevel()
    CHECK(Kite::logLevel() == LogLevel::Debug);
    Kite::setLogLevel(LogLevel::Warning);
    CHECK(Kite::logLevel() == LogLevel::Warning);
    CHECK(!lcDb.isDebugEnabled());
    CHECK(!lcDb.isInfoEnabled());
    CHECK(lcDb.isWarningEnabled());
    CHECK(lcDb.isCriticalEnabled());

    captured.clear();
    cDebug("db") << "suppressed-by-global";
    cInfo("db") << "suppressed-by-global";
    cWarning("db").noquote() << "allowed-warn";
    cCritical("db").noquote() << "allowed-crit";
    CHECK(captured.size() == 2);

    Kite::setLogLevel(Kite::CriticalMsg);
    CHECK(Kite::logLevel() == LogLevel::Critical);
    CHECK(!lcDb.isWarningEnabled());
    CHECK(lcDb.isCriticalEnabled());

    Kite::setLogLevel(LogLevel::Debug);
    CHECK(Kite::logLevel() == LogLevel::Debug);

    // 10. Loading filter rules from .ini, .toml, and .yaml files (loadFilterRulesFromFile and loadFilterRules)
    CHECK(!LoggingCategory::loadFilterRulesFromFile(""));
    CHECK(!LoggingCategory::loadFilterRulesFromFile("   "));
    CHECK(!LoggingCategory::loadFilterRulesFromFile(Dir::tempPath() + "/nieistniejacy_plik_regul_987654.ini"));

    // 10a. Plik .ini z sekcjami [network], [logging], [rules], [logging.rules] oraz replaceExisting=false
    const String rulesIniPath = Dir::tempPath() + "/kite_logging_rules_test.ini";
    {
        File f(rulesIniPath);
        CHECK(f.open(File::WriteOnly));
        f.write(
            "[network]\n"
            "port=8080\n"
            "*.critical=false\n"
            "\n"
            "[logging]\n"
            "*.debug=false\n"
            "auth.debug=true\n"
            "\n"
            "[rules]\n"
            "cache.debug=true\n"
            "\n"
            "[logging.rules]\n"
            "level=info\n"
        );
        f.close();
    }
    CHECK(LoggingCategory::loadFilterRulesFromFile(rulesIniPath));
    CHECK(Kite::logLevel() == LogLevel::Info);
    Kite::setLogLevel(LogLevel::Debug);
    CHECK(LoggingCategory("db").isCriticalEnabled());
    CHECK(!LoggingCategory("http").isDebugEnabled());
    CHECK(LoggingCategory("auth").isDebugEnabled());
    CHECK(LoggingCategory("cache").isDebugEnabled());

    const String extraIniPath = Dir::tempPath() + "/kite_logging_rules_extra.ini";
    {
        File f(extraIniPath);
        CHECK(f.open(File::WriteOnly));
        f.write("http.debug=true\nlevel=warn\n");
        f.close();
    }
    CHECK(LoggingCategory::loadFilterRulesFromFile(extraIniPath, false));
    CHECK(Kite::logLevel() == LogLevel::Warning);
    Kite::setLogLevel(LogLevel::Debug);
    CHECK(LoggingCategory("http").isDebugEnabled());
    CHECK(LoggingCategory("auth").isDebugEnabled());
    File::remove(rulesIniPath);
    File::remove(extraIniPath);

    // 10b. Direct .yaml file with indented logging: section, '-' list items, and section exit
    const String rawYamlPath = Dir::tempPath() + "/kite_raw_rules_test.yaml";
    {
        File f(rawYamlPath);
        CHECK(f.open(File::WriteOnly));
        f.write(
            "network:\n"
            "  *.critical: false\n"
            "logging:\n"
            "  *.debug: false\n"
            "  - worker.debug: true\n"
            "  level: error\n"
            "other:\n"
            "  worker.debug: false\n"
        );
        f.close();
    }
    CHECK(LoggingCategory::loadFilterRulesFromFile(rawYamlPath));
    CHECK(Kite::logLevel() == LogLevel::Critical);
    Kite::setLogLevel(LogLevel::Debug);
    CHECK(LoggingCategory("worker").isDebugEnabled());
    CHECK(!LoggingCategory("db").isDebugEnabled());
    CHECK(LoggingCategory("db").isCriticalEnabled());
    File::remove(rawYamlPath);

    // 10c. .toml and .yaml files written by Settings (loadFilterRulesFromFile and loadFilterRules)
    {
        const String tomlCfgPath = Dir::tempPath() + "/kite_logging_rules_test.toml";
        File::remove(tomlCfgPath);
        {
            Settings s(tomlCfgPath);
            s.setValue("network/port", 8080);
            s.setValue("logging/*.debug", false);
            s.setValue("logging/grpc.debug", true);
            CHECK(s.sync());
        }
        CHECK(LoggingCategory::loadFilterRulesFromFile(tomlCfgPath));
        File::remove(tomlCfgPath);

        captured.clear();
        cDebug("http") << "Ukryty w TOML";
        cDebug("grpc").noquote() << "Widoczny w TOML";
        CHECK(captured.size() == 1);
        CHECK(captured[0].category == "grpc");

        const String yamlCfgPath = Dir::tempPath() + "/kite_logging_rules_test.yaml";
        File::remove(yamlCfgPath);
        {
            Settings s(yamlCfgPath);
            s.setValue("network/port", 8080);
            s.setValue("logging/*.debug", false);
            s.setValue("logging/metrics.debug", true);
            CHECK(s.sync());
        }
        Settings yamlSettings(yamlCfgPath);
        CHECK(LoggingCategory::loadFilterRules(yamlSettings));
        File::remove(yamlCfgPath);

        captured.clear();
        cDebug("grpc") << "Ukryty po przeladowaniu YAML";
        cDebug("metrics").noquote() << "Widoczny w YAML";
        CHECK(captured.size() == 1);
        CHECK(captured[0].category == "metrics");
    }

    // 11. Restoring the previous handler via installMessageHandler and verifying stderr output
    Kite::setLogLevel(LogLevel::Debug);
    LoggingCategory::clearFilterRules();

    const Kite::MessageHandler prevActive = Kite::installMessageHandler(nullptr);
    CHECK(static_cast<bool>(prevActive));

#if defined(__unix__) || defined(__APPLE__)
    std::fflush(stderr);
    const int savedStderr = ::dup(STDERR_FILENO);
    CHECK(savedStderr >= 0);
    std::FILE* tmpErr = std::tmpfile();
    CHECK(tmpErr != nullptr);
    CHECK(::dup2(::fileno(tmpErr), STDERR_FILENO) >= 0);

    cDebug().noquote() << "stderr-d";
    cInfo("api").noquote() << "stderr-i";
    cWarning().noquote() << "stderr-w";
    cCritical("core").noquote() << "stderr-c";
    std::fflush(stderr);

    ::dup2(savedStderr, STDERR_FILENO);
    ::close(savedStderr);

    std::rewind(tmpErr);
    char buf[512] = {};
    const std::size_t nRead = std::fread(buf, 1, sizeof(buf) - 1, tmpErr);
    std::fclose(tmpErr);

    const String stderrOut(buf, static_cast<sizetype>(nRead));
    CHECK(stderrOut.contains("[DEBUG] stderr-d\n"));
    CHECK(stderrOut.contains("[INFO] [api] stderr-i\n"));
    CHECK(stderrOut.contains("[WARN] stderr-w\n"));
    CHECK(stderrOut.contains("[ERROR] [core] stderr-c\n"));
#else
    cCritical().noquote() << "Test zapisu na stderr (flush)";
#endif

    // 12. RotatingFileSink: size-based rotation (app.log -> app.log.1 -> app.log.2), maxBackupFiles, and daily rotation
    {
        const String baseLog = "kite_debug_rot.log";
        const String rot1 = "kite_debug_rot.log.1";
        const String rot2 = "kite_debug_rot.log.2";
        const String rot3 = "kite_debug_rot.log.3";
        File::remove(baseLog);
        File::remove(rot1);
        File::remove(rot2);
        File::remove(rot3);

        {
            Kite::RotatingFileSink sink(baseLog, 45, 2, false);
            CHECK(sink.isOpen());
            CHECK(sink.filePath() == baseLog);
            CHECK(sink.maxFileSize() == 45);
            CHECK(sink.maxBackupFiles() == 2);
            CHECK(!sink.rotateDaily());

            CHECK(sink.writeLine("entry-01-payload-aaaa"));
            CHECK(sink.writeLine("entry-02-payload-bbbb"));
            CHECK(!File::exists(rot1));

            CHECK(sink.writeLine("entry-03-payload-cccc"));
            CHECK(File::exists(rot1));
            CHECK(!File::exists(rot2));

            CHECK(sink.writeLine("entry-04-payload-dddd"));
            CHECK(sink.writeLine("entry-05-payload-eeee"));
            CHECK(File::exists(rot1));
            CHECK(File::exists(rot2));
            CHECK(!File::exists(rot3));

            const String activeContent = File::readText(baseLog);
            const String backup1Content = File::readText(rot1);
            const String backup2Content = File::readText(rot2);
            CHECK(activeContent.contains("entry-05-payload-eeee"));
            CHECK(backup1Content.contains("entry-03-payload-cccc"));
            CHECK(backup2Content.contains("entry-01-payload-aaaa"));
        }

        File::remove(baseLog);
        File::remove(rot1);
        File::remove(rot2);
        File::remove(rot3);

        const String dailyLog = "kite_debug_daily.log";
        const String dailyRot1 = "kite_debug_daily.log.1";
        File::remove(dailyLog);
        File::remove(dailyRot1);
        {
            CHECK(File::writeText(dailyLog, "yesterday-entry\n"));
            const std::time_t yesterdaySec = std::time(nullptr) - 86400;
#ifdef _WIN32
            struct _utimbuf tb{yesterdaySec, yesterdaySec};
            CHECK(::_utime(dailyLog.c_str(), &tb) == 0);
#else
            struct utimbuf tb{yesterdaySec, yesterdaySec};
            CHECK(::utime(dailyLog.c_str(), &tb) == 0);
#endif

            Kite::RotatingFileSink dailySink(dailyLog, 1024 * 1024, 3, true);
            CHECK(dailySink.rotateDaily());
            CHECK(dailySink.writeLine("today-entry"));
            dailySink.flush();

            CHECK(File::exists(dailyRot1));
            CHECK(File::readText(dailyRot1).contains("yesterday-entry"));
            CHECK(File::readText(dailyLog).contains("today-entry"));
        }
        File::remove(dailyLog);
        File::remove(dailyRot1);
    }

    // 13. Structured Logger (Text and Json), level filtering, multithreading, and installAsMessageHandler()
    {
        Kite::Logger logger("auth");
        logger.enableConsole(false);
        CHECK(!logger.isConsoleEnabled());
        CHECK(logger.category() == "auth");
        logger.setCategory("billing");
        CHECK(logger.category() == "billing");

        List<String> lines;
        List<Kite::JsonObject> records;
        logger.addSink([&](Kite::LogLevel, StringView formatted, const Kite::JsonObject& rec) {
            lines.append(formatted.toString());
            records.append(rec);
        });

        logger.setMinLevel(Kite::LogLevel::Warning);
        CHECK(logger.minLevel() == Kite::LogLevel::Warning);
        logger.trace("ignored-trace");
        logger.debug("ignored-debug");
        logger.info("ignored-info");
        CHECK(lines.isEmpty());

        logger.setFormat(Kite::LogFormat::Text);
        CHECK(logger.format() == Kite::LogFormat::Text);
        logger.warning("Slow query", {{"ms", Kite::Variant(250)}, {"table", Kite::Variant("invoices")}});
        CHECK(lines.size() == 1);
        CHECK(lines[0].contains("[WARN] [billing] Slow query"));
        CHECK(lines[0].contains("ms=250"));
        CHECK(lines[0].contains("table=invoices"));

        lines.clear();
        records.clear();
        logger.setMinLevel(Kite::LogLevel::Debug);
        logger.setFormat(Kite::LogFormat::Json);
        logger.error("Payment failed", {{"code", Kite::Variant(502)}, {"retry", Kite::Variant(true)}});
        logger.fatal("Database unreachable", {{"shard", Kite::Variant(3)}});
        CHECK(lines.size() == 2);
        CHECK(records.size() == 2);
        CHECK(records[0].value("level").toString() == "ERROR");
        CHECK(records[0].value("category").toString() == "billing");
        CHECK(records[0].value("message").toString() == "Payment failed");
        CHECK(records[0].value("code").toInt() == 502);
        CHECK(records[0].value("retry").toBool());
        CHECK(records[1].value("level").toString() == "FATAL");
        CHECK(records[1].value("shard").toInt() == 3);

        const String mtLogPath = "kite_debug_mt.log";
        const String mtRot1 = "kite_debug_mt.log.1";
        File::remove(mtLogPath);
        File::remove(mtRot1);
        lines.clear();
        records.clear();

        CHECK(logger.setFileSink(mtLogPath, 64 * 1024, 2, false));
        List<Kite::Thread::Ptr> workers;
        for (int t = 0; t < 4; ++t)
        {
            auto thr = Kite::Thread::create([&logger, t]() {
                for (int i = 0; i < 25; ++i)
                {
                    logger.info("worker-msg", {{"worker", Kite::Variant(t)}, {"iter", Kite::Variant(i)}});
                }
            });
            thr->start();
            workers.append(std::move(thr));
        }
        for (auto& w : workers)
            w->wait();
        logger.flush();
        CHECK(lines.size() == 100);
        CHECK(File::exists(mtLogPath));

        logger.clearSinks();
        File::remove(mtLogPath);
        File::remove(mtRot1);

        List<Kite::JsonObject> bridged;
        logger.addSink([&](Kite::LogLevel, StringView, const Kite::JsonObject& rec) {
            bridged.append(rec);
        });
        const auto oldHandler = logger.installAsMessageHandler();
        cInfo("network").noquote() << "Connected peer";
        cWarning("storage").noquote() << "Low space";
        Kite::installMessageHandler(oldHandler);

        CHECK(bridged.size() == 2);
        CHECK(bridged[0].value("level").toString() == "INFO");
        CHECK(bridged[0].value("category").toString() == "network");
        CHECK(bridged[0].value("message").toString() == "Connected peer");
        CHECK(bridged[1].value("level").toString() == "WARN");
        CHECK(bridged[1].value("category").toString() == "storage");
        CHECK(bridged[1].value("message").toString() == "Low space");
    }

    return 0;
}
