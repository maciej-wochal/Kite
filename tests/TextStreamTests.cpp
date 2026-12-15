#include <Kite/Debug.h>
#include <Kite/Dir.h>
#include <Kite/Network.h>
#include <Kite/Process.h>
#include <Kite/SerialPort.h>
#include <Kite/TextStream.h>

using Kite::ByteArray;
using Kite::DateTime;
using Kite::Dir;
using Kite::endl;
using Kite::File;
using Kite::format;
using Kite::Item;
using Kite::print;
using Kite::println;
using Kite::String;
using Kite::TextStream;
using Kite::Variant;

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
    // 1. Kite::format with {{ }} escaping and various Core types
    const String formatted = format("Port: {}, Host: {}, OK: {}, {{raw}}", 8080, String("localhost"), true);
    CHECK(formatted == "Port: 8080, Host: localhost, OK: true, {raw}");

    // 2. TextStream on a String object by reference (writing and reading lines / tokens)
    String buffer;
    TextStream strStream(buffer);
    strStream << "Linia 1: " << 42 << '\n';
    strStream << "Linia 2: " << String("abc") << " " << 3.5;

    CHECK(strStream.readLine() == "Linia 1: 42");
    String tok1, tok2, tok3;
    double dVal = 0.0;
    strStream >> tok1 >> tok2 >> tok3 >> dVal;
    CHECK(tok1 == "Linia");
    CHECK(tok2 == "2:");
    CHECK(tok3 == "abc");
    CHECK(dVal == 3.5);
    CHECK(strStream.atEnd());

    // 3. TextStream on a Kite::File object by reference
    const String tempPath = Dir::tempPath() + "/core_textstream_test.txt";
    {
        File outFile(tempPath);
        CHECK(outFile.open(File::WriteOnly));
        TextStream out(outFile);
        out << "Pierwsza" << endl;
        out << "Druga: " << 99 << endl;
    }

    {
        File inFile(tempPath);
        CHECK(inFile.open(File::ReadOnly));
        CHECK(inFile.lastModified().isValid());
        CHECK(inFile.birthTime().isValid());
        CHECK(inFile.lastRead().isValid());
        CHECK(inFile.metadataChangeTime().isValid());

        TextStream in(inFile);
        CHECK(in.readLine() == "Pierwsza");
        CHECK(in.readLine() == "Druga: 99");
        CHECK(in.atEnd());
    }
    File(tempPath).remove();

    // 4. Format specifiers in Kite::format (floats, hex, bin, alignment)
    CHECK(format("{:.2f}", 3.14159) == "3.14");
    CHECK(format("{:.3g}", 3.14159) == "3.14");
    CHECK(format("{:04d}", 42) == "0042");
    CHECK(format("{:x} {:X} {:#x}", 255, 255, 255) == "ff FF 0xff");
    CHECK(format("{:b} {:#b}", 10, 10) == "1010 0b1010");
    CHECK(format("[{:<6}] [{:>6}]", "hi", 7) == "[hi    ] [     7]");

    // 5. All stringifyArg overloads and format specifiers
    const char* nullCStr = nullptr;
    CHECK(format("{} {} {} {} {} {}",
                 Kite::StringView("sv"),
                 "cstr",
                 nullCStr,
                 ByteArray("ba"),
                 DateTime(),
                 Variant(77)) == "sv cstr (null) ba Invalid 77");
    const DateTime validDt = DateTime::fromIsoString("2026-05-01T12:00:00Z");
    CHECK(format("{}", validDt).startsWith("2026-05-01"));

    CHECK(format("[{:*^6}] [{:>5}]", "ok", "x") == "[**ok**] [    x]");
    CHECK(format("{:05d}", -42) == "-0042");
    CHECK(format("{:.2e} {:.2E} {:.2G}", 12.5, 12.5, 12.5) == "1.25e+01 1.25E+01 12");
    CHECK(format("{:o} {:#o} {:#B}", 8, 8, 5) == "10 010 0B101");
    CHECK(format("{:.3}", "abcdef") == "abc");
    CHECK(format("{{esc}} trailing {{") == "{esc} trailing {");

    // 6. Direct output to stdout/stderr (print / println / eprint / eprintln)
    print("Test stdout: ");
    println("wartosc={}", 123);
    Kite::println();
    Kite::eprint("Test stderr: ");
    Kite::eprintln("err={}", 456);

    // 7. TextStream with std::FILE*, setString / setDevice / setFile, readAll, operator>>(int&), and empty stream
    {
        TextStream emptyStream;
        CHECK(emptyStream.atEnd());
        CHECK(emptyStream.readLine().isEmpty());
        CHECK(emptyStream.readAll().isEmpty());
        emptyStream.flush();

        String sBuf;
        emptyStream.setString(sBuf);
        emptyStream << "A\r\nB\nRest" << Kite::flush;
        CHECK(emptyStream.readLine() == "A");
        CHECK(emptyStream.readLine() == "B");
        CHECK(emptyStream.readAll() == "Rest");
        CHECK(emptyStream.atEnd());

        std::FILE* tmp = std::tmpfile();
        CHECK(tmp != nullptr);
        TextStream cStream(tmp);
        cStream << "LiniaCRLF\r\n" << 42 << " tekst\nOstatnia" << Kite::flush;
        std::rewind(tmp);

        CHECK(!cStream.atEnd());
        CHECK(cStream.readLine() == "LiniaCRLF");
        int parsedInt = 0;
        String parsedWord;
        cStream >> parsedInt >> parsedWord;
        CHECK(parsedInt == 42);
        CHECK(parsedWord == "tekst");
        CHECK(cStream.readAll() == "Ostatnia");
        CHECK(cStream.atEnd());

        cStream.setFile(nullptr);
        CHECK(cStream.atEnd());
        std::fclose(tmp);

        File fDev(tempPath);
        CHECK(fDev.open(File::WriteOnly));
        cStream.setDevice(fDev);
        cStream << "LineFromFile\n";
        cStream.flush();
        fDev.close();

        CHECK(fDev.open(File::ReadOnly));
        cStream.setDevice(fDev);
        CHECK(cStream.readAll() == "LineFromFile\n");
        fDev.close();
        File(tempPath).remove();
    }

    // 8. New RAII factories and println/print methods on TextStream
    {
        const String factoryPath = Dir::tempPath() + "/kite_textstream_factory_test.txt";
        File(factoryPath).remove();

        if (auto out = File::writeStream(factoryPath))
        {
            out.println("Naglowek: {}", 100);
            out.print("Wartosc={:.2f}", 3.14159);
            out.println();
        }
        else
        {
            CHECK(false);
        }

        if (auto app = File::appendStream(factoryPath))
        {
            app.println("Dopisana linia");
        }
        else
        {
            CHECK(false);
        }

        if (auto in = File::readStream(factoryPath))
        {
            CHECK(in.readLine() == "Naglowek: 100");
            CHECK(in.readLine() == "Wartosc=3.14");
            CHECK(in.readLine() == "Dopisana linia");
            CHECK(in.atEnd());
        }
        else
        {
            CHECK(false);
        }

        // Default range-based for loop (String) and zero-copy lineViews() loop (StringView)
        Kite::StringList collected;
        for (const auto& line : File::readStream(factoryPath))
            collected.append(line);
        CHECK(collected.size() == 3);
        CHECK(collected[0] == "Naglowek: 100");
        CHECK(collected[1] == "Wartosc=3.14");
        CHECK(collected[2] == "Dopisana linia");

        Kite::StringList viewed;
        for (auto view : File::readStream(factoryPath).lineViews())
            viewed.append(String(view));
        CHECK(viewed == collected);

        // File::openRead + TextLine (including empty line and EOF) + File::lineViews + Bytes
        File::writeText(factoryPath, "A\n\nB\n");
        Kite::StringList fileReadLines;
        if (auto f = File::openRead(factoryPath))
        {
            while (auto line = f.readLine())
                fileReadLines.append(line);
        }
        CHECK(fileReadLines.size() == 3);
        CHECK(fileReadLines[0] == "A");
        CHECK(fileReadLines[1].isEmpty());
        CHECK(fileReadLines[2] == "B");

        Kite::StringList fileViewed;
        for (auto v : File::lineViews(factoryPath))
            fileViewed.append(String(v));
        CHECK(fileViewed == fileReadLines);

        // Declarative pipelines with Item / Item::String (without lambdas or intermediate allocations)
        File::writeText(factoryPath,
                        "  1: ERROR: disk full  \n"
                        "  2: ERROR: TIMEOUT on socket  \n"
                        "   \t \n"
                        "\n"
                        "  3: ERROR: invalid checksum  \n"
                        "  4: ERROR: second match  \n");

        Kite::StringList filteredErrors;
        for (auto line : File::lineViews(factoryPath)
                             .where(!Item.isBlank()
                                    && Item.split(':').first().trimmed().toInt() > 2
                                    && Item.contains("ERROR:")
                                    && !Item.contains("TIMEOUT"))
                             .trimmed()
                             .limit(1))
        {
            filteredErrors.append(String(line));
        }
        CHECK(filteredErrors.size() == 1);
        CHECK(filteredErrors[0] == "3: ERROR: invalid checksum");

        // Safe first() / at(2) fallback on empty or short lines
        Kite::StringList safeSplit;
        auto streamForView = File::readStream(factoryPath);
        for (auto line : streamForView.lineViews()
                             .where(Item.split(':').at(2) == " invalid checksum  "))
        {
            safeSplit.append(String(line.trimmed()));
        }
        CHECK(safeSplit.size() == 1);
        CHECK(safeSplit[0] == "3: ERROR: invalid checksum");

        // List<int> + Item.between(...)
        Kite::List<int> nums = {1, 5, 10, 15, 20, 25};
        const auto midNums = nums.where(Item.between(5, 20) && Item != 10).limit(2);
        CHECK(midNums.size() == 2);
        CHECK(midNums[0] == 5);
        CHECK(midNums[1] == 15);

        // Signed/unsigned integer comparisons in Item DSL (std::cmp_* without -Wsign-compare)
        Kite::List<Kite::uint64> u64Sizes = {0ULL, 128ULL, 2048ULL, 8192ULL};
        CHECK(u64Sizes.count(Item == 2048) == 1);
        CHECK(u64Sizes.count(Item != 2048) == 3);
        CHECK(u64Sizes.count(Item > -1) == 4);
        CHECK(u64Sizes.count(Item >= -5 && Item <= 2048) == 3);
        CHECK(u64Sizes.count(Item < -1) == 0);
        CHECK(u64Sizes.count(Item.between(-10, 2048)) == 3);
        CHECK(u64Sizes.count(Item.in(-1, 128, 2048)) == 2);

        // Flat Item on FileInfo
        Kite::List<Kite::FileInfo> infos = {
            Kite::FileInfo(factoryPath), Kite::FileInfo(Dir::tempPath() + "/kite_no_such_file_987.txt")
        };
        const auto existingFiles = infos.where(Item.exists() && Item.isFile() && Item.size() > 0);
        CHECK(existingFiles.size() == 1);
        CHECK(existingFiles[0].filePath() == factoryPath);

        // Item.split(...).toDateTime() < DateTime::now().addDays(-7) (including safely ignoring empty/invalid lines)
        const DateTime oldStamp = DateTime::now().addDays(-10);
        const DateTime freshStamp = DateTime::now().addDays(-1);
        File::writeText(factoryPath,
                        oldStamp.toIsoString() + " | old event\n"
                        "\n"
                        "invalid-date | ignored\n"
                        + freshStamp.toIsoString() + " | recent event\n");

        Kite::StringList staleLogs;
        for (auto line : File::lineViews(factoryPath)
                             .where(Item.split('|').first().trimmed().toDateTime() < DateTime::now().addDays(-7))
                             .trimmed())
        {
            staleLogs.append(String(line));
        }
        CHECK(staleLogs.size() == 1);
        CHECK(staleLogs[0].endsWith("| old event"));

        // Flat Item on DateTime
        Kite::List<DateTime> stamps = {oldStamp, DateTime{}, freshStamp};
        const auto validRecent = stamps.where(Item.isValid() && Item > DateTime::now().addDays(-3));
        CHECK(validRecent.size() == 1);
        CHECK(validRecent[0] == freshStamp);

        // Item.split(...).toDate() / toTime() and flat Item on Date / Time
        File::writeText(factoryPath,
                        "2026-11-30 | 07:30:00 | early\n"
                        "2026-12-10 | 09:15:30 | match\n"
                        "2026-12-11 | 06:00:00 | morning\n");

        Kite::StringList dateTimeFiltered;
        for (auto line : File::lineViews(factoryPath)
                             .where(Item.split('|').first().trimmed().toDate() >= Kite::Date(2026, 12, 1)
                                    && Item.split('|').at(1).trimmed().toTime() > Kite::Time(8, 0, 0))
                             .trimmed())
        {
            dateTimeFiltered.append(String(line));
        }
        CHECK(dateTimeFiltered.size() == 1);
        CHECK(dateTimeFiltered[0] == "2026-12-10 | 09:15:30 | match");

        Kite::List<Kite::Date> dates = {Kite::Date(2025, 1, 1), Kite::Date(2026, 12, 10)};
        CHECK(dates.where(Item.year() == 2026 && Item.month() == 12).size() == 1);

        Kite::List<Kite::Time> times = {Kite::Time(6, 0, 0), Kite::Time(14, 30, 0)};
        CHECK(times.where(Item.hour() >= 12).size() == 1);

        // Set<T>, Span<T>, JsonArray .where(...) i .limit(n)
        Kite::Set<int> idSet = {1, 5, 10, 20, 30};
        const auto subSet = idSet.where(Item.between(5, 25)).limit(2);
        CHECK(subSet.size() == 2);
        CHECK(subSet.contains(5) && subSet.contains(10));

        const auto spanFiltered = Kite::where(Kite::asSpan(nums), Item > 5).limit(2);
        CHECK(spanFiltered.size() == 2);
        CHECK(spanFiltered[0] == 10 && spanFiltered[1] == 15);
        CHECK(Kite::limit(Kite::asSpan(nums), 2).size() == 2);

        Kite::JsonArray jArr;
        jArr.append(Kite::JsonObject{{"name", "a"}, {"ok", true}});
        jArr.append(Kite::JsonObject{{"name", "b"}, {"ok", false}});
        jArr.append(Kite::JsonObject{{"name", "c"}, {"ok", true}});
        const auto activeJson = jArr.where(Item["ok"] == true).limit(1);
        CHECK(activeJson.size() == 1);
        CHECK(activeJson[0]["name"].toString() == "a");

        // Map, HashMap, FlatHashMap, JsonObject .where(Item.Key... && Item.Value...) i .limit(n)
        Kite::Map<String, int> metrics = {{"cpu_load", 85}, {"cpu_temp", 62}, {"mem_used", 90}};
        const auto highCpu = metrics.where(Item.Key.startsWith("cpu_") && Item.Value > 70);
        CHECK(highCpu.size() == 1);
        CHECK(highCpu.contains("cpu_load") && highCpu.value("cpu_load") == 85);

        Kite::HashMap<String, int> hMetrics = {{"cpu_a", 75}, {"cpu_b", 80}, {"disk", 95}};
        const auto topCpu = hMetrics.where(Item.Key.startsWith("cpu_") && Item.Value >= 75).limit(1);
        CHECK(topCpu.size() == 1);

        Kite::FlatHashMap<String, int> fMetrics = {{"cpu_0", 88}, {"ram_0", 92}};
        const auto hotCpu = fMetrics.where(Item.Key.startsWith("cpu_") && Item.Value > 80);
        CHECK(hotCpu.size() == 1 && hotCpu.value("cpu_0") == 88);

        Kite::JsonObject jObj{
            {"sensor_1", Kite::JsonObject{{"active", true}}},
            {"sensor_2", Kite::JsonObject{{"active", false}}},
            {"other_1", Kite::JsonObject{{"active", true}}}
        };
        const auto activeSensors = jObj.where(Item.Key.startsWith("sensor_") && Item.Value["active"] == true);
        CHECK(activeSensors.size() == 1);
        CHECK(activeSensors.contains("sensor_1"));

        // .count(pred) / .any(pred) / .all(pred) na List, Set, Map, HashMap, FlatHashMap, JsonArray i JsonObject
        CHECK(nums.count(Item > 5) == static_cast<Kite::List<int>::size_type>(nums.where(Item > 5).size()));
        CHECK(nums.any(Item == 15));
        CHECK(!nums.any(Item > 100));
        CHECK(nums.all(Item > 0));
        CHECK(!nums.all(Item > 10));

        CHECK(idSet.count(Item >= 10) == 3);
        CHECK(idSet.any(Item == 20));
        CHECK(idSet.all(Item >= 1));

        CHECK(metrics.count(Item.Key.startsWith("cpu_") && Item.Value > 60) == 2);
        CHECK(metrics.any(Item.Value > 80));
        CHECK(metrics.all(Item.Value > 0));
        CHECK(hMetrics.count(Item.Value >= 80) == 2);
        CHECK(fMetrics.any(Item.Key.startsWith("ram_")));

        CHECK(jArr.count(Item["ok"] == true) == 2);
        CHECK(jArr.any(Item["name"] == "b"));
        CHECK(!jArr.all(Item["ok"] == true));
        CHECK(jObj.count(Item.Key.startsWith("sensor_")) == 2);
        CHECK(jObj.any(Item.Value["active"] == false));

        // File::lines().first() + File::lineViews().where(Item.index > 0 && Item.split(',')...) + .toList()
        const String csvTmpPath = Dir::tempPath() + "/kite_textstream_views_test.csv";
        CHECK(File::writeText(csvTmpPath, "name,Y,X\nalpha,10,1.5\nbeta,20,3.2\ngamma,30,2.0\ndelta,40,9.8\n"));
        const auto cols = File::lines(csvTmpPath).first().split(',');
        const Kite::StringList matchedCsv = File::lineViews(csvTmpPath)
            .where(Item.index > 0 && Item.split(',').at(cols.indexOf("X")).toDouble() > 2.0)
            .toList();
        CHECK(matchedCsv.size() == 2);
        CHECK(matchedCsv[0] == "beta,20,3.2");
        CHECK(matchedCsv[1] == "delta,40,9.8");
        CHECK(File::lineViews(csvTmpPath)
            .where(Item.index > 0 && Item.split(',')[cols.indexOf("X")].toDouble() > 2.0)
            .limit(1)
            .first() == "beta,20,3.2");

        // Nested loop: rows in outer loop (File::lineViews), columns in inner loop (StringView::splitView)
        const auto xCol = static_cast<Kite::sizetype>(cols.indexOf("X"));
        Kite::List<double> xOverTwo;
        for (Kite::StringView line : File::lineViews(csvTmpPath).where(Item.index > 0))
        {
            for (Kite::StringView cell : line.splitView(',').where(Item.index == xCol && Item.toDouble() > 2.0))
                xOverTwo.append(cell.toDouble());
        }
        CHECK(xOverTwo.size() == 2);
        CHECK(xOverTwo[0] > 3.1 && xOverTwo[0] < 3.3);
        CHECK(xOverTwo[1] > 9.7 && xOverTwo[1] < 9.9);

        // StringView::splitView with .trimmed(), .limit(), .first(), .toList(), and Item.index in List::where(...)
        const Kite::StringView rawRow = "  a , b , , c  ";
        CHECK(rawRow.splitView(',').trimmed().limit(2).toList() == Kite::StringList({"a", "b"}));
        CHECK(rawRow.splitView(',', Kite::String::SkipEmptyParts).trimmed().first() == "a");
        CHECK(rawRow.split(',').where(Item.index == 1).first().trimmed() == "b");

        // File::lineViews().rows(',').where(Item["X"].toDouble() > 2.0)
        Kite::StringList headerMatched;
        for (auto row : File::lineViews(csvTmpPath).rows(',').where(Item["X"].toDouble() > 2.0))
        {
            headerMatched.append(String(row.line()));
        }
        CHECK(headerMatched.size() == 2);
        CHECK(headerMatched[0] == "beta,20,3.2");
        CHECK(headerMatched[1] == "delta,40,9.8");
        CHECK(File::lineViews(csvTmpPath).rows(",").where(Item["X"].toDouble() > 2.0).limit(1).toList().size() == 1);

        // .select(...) jedno- i wielokolumnowe + agregaty (.sum, .avg, .min, .max, .count, .any, .all, .skip)
        const auto xPipe = File::lineViews(csvTmpPath).rows(",").where(Item["X"].toDouble() > 2.0).select(Item["X"].toDouble());
        CHECK(File::lineViews(csvTmpPath).rows(",").where(Item["X"].toDouble() > 2.0).count() == 2);
        CHECK(File::lineViews(csvTmpPath).rows(",").any(Item["name"] == "delta"));
        CHECK(!File::lineViews(csvTmpPath).rows(",").all(Item["X"].toDouble() > 2.0));
        CHECK(File::lineViews(csvTmpPath).rows(",").skip(1).count() == 3);

        const double sumX = File::lineViews(csvTmpPath).rows(",").where(Item["X"].toDouble() > 2.0).select(Item["X"].toDouble()).sum();
        const double avgX = File::lineViews(csvTmpPath).rows(",").where(Item["X"].toDouble() > 2.0).select(Item["X"].toDouble()).avg();
        const auto minX = File::lineViews(csvTmpPath).rows(",").where(Item["X"].toDouble() > 2.0).select(Item["X"].toDouble()).min();
        const auto maxX = File::lineViews(csvTmpPath).rows(",").where(Item["X"].toDouble() > 2.0).select(Item["X"].toDouble()).max();
        CHECK(sumX > 12.9 && sumX < 13.1);
        CHECK(avgX > 6.4 && avgX < 6.6);
        CHECK(minX.has_value() && *minX > 3.1 && *minX < 3.3);
        CHECK(maxX.has_value() && *maxX > 9.7 && *maxX < 9.9);
        (void)xPipe;

        Kite::StringList selectedNames;
        double selectedSum = 0.0;
        for (auto [name, x] : File::lineViews(csvTmpPath)
                 .rows(",")
                 .where(Item["X"].toDouble() > 2.0)
                 .select(Item["name"], Item["X"].toDouble()))
        {
            selectedNames.append(String(name));
            selectedSum += x;
        }
        CHECK(selectedNames == Kite::StringList({"beta", "delta"}));
        CHECK(selectedSum > 12.9 && selectedSum < 13.1);

        const String pipeCsvPath = Dir::tempPath() + "/kite_textstream_pipe_sep_test.csv";
        CHECK(File::writeText(pipeCsvPath, "name | X\na | 1.0\nb | 4.5\n"));
        CHECK(File::lineViews(pipeCsvPath).rows(" | ").where(Item["X"].toDouble() > 2.0).toList() == Kite::StringList({"b | 4.5"}));
        File::remove(pipeCsvPath);

        File::remove(csvTmpPath);

        CHECK(!File::readStream(Dir::tempPath() + "/kite_nonexistent_stream_file_xyz.txt"));
        File(factoryPath).remove();

        // Standardowe strumienie oraz TcpSocket::connectStream / SerialPort::openStream / Process::startStream
        CHECK(TextStream::fromStdin().isOpen());
        CHECK(TextStream::fromStdout().isOpen());
        CHECK(TextStream::fromStderr().isOpen());

        Kite::TcpServer server;
        if (server.listen(Kite::HostAddress::LocalHost, 0))
        {
            Kite::CancelToken netCancel;
            auto clientStream = Kite::TcpSocket::connectStream(
                "127.0.0.1",
                server.serverPort(),
                Kite::Timeout{1000},
                Kite::LineTimeout{40},
                netCancel
            );
            CHECK(clientStream.isOpen());
            CHECK(clientStream.lineTimeout() == 40);
            CHECK(server.waitForNewConnection(1000));
            auto accepted = server.nextPendingConnection();
            CHECK(accepted != nullptr);
            clientStream.println("PING {}", 7);
            clientStream.flush();
            CHECK(accepted->waitForReadyRead(1000));
            CHECK(accepted->readLine().toString().trimmed() == "PING 7");

            // Weryfikacja ochrony przed zawieszeniem (LineTimeout{40})
            const String incomplete = clientStream.readLine();
            CHECK(incomplete.isEmpty());
            CHECK(clientStream.timedOut());

            // Weryfikacja CancelToken i operator bool() strumienia
            CHECK(static_cast<bool>(clientStream));
            netCancel.cancel();
            CHECK(clientStream.isCanceled());
            CHECK(!static_cast<bool>(clientStream));
            CHECK(!clientStream.readLine());
        }

        Kite::CancelToken serialCancel;
        CHECK(!Kite::SerialPort::openStream(
            "/dev/kite_nonexistent_tty_xyz",
            Kite::BaudRate{115200},
            Kite::LineTimeout{500},
            serialCancel
        ));

#ifdef _WIN32
        auto procStream = Kite::Process::startStream("cmd.exe", {"/C", "echo", "hello_stream"});
#else
        auto procStream = Kite::Process::startStream("/bin/echo", {"hello_stream"});
#endif
        if (procStream)
        {
            CHECK(procStream.readLine().trimmed() == "hello_stream");
        }
    }

    return 0;
}
