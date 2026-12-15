#include <Kite/Core.h>
#include <Kite/Csv.h>
#include <cmath>

using namespace Kite;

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
    // 1. Basic parsing with headers and access by column name or index
    const String sample = "id,name,score,active,note\n"
                          "1,Alice,95.5,true,\"Loves \"\"Kite\"\" C++\"\n"
                          "2,\"Bob, Jr.\",82.0,false,\"Line 1\nLine 2\"\n";

    CsvParseError err;
    CsvDocument doc(sample, &err);
    CHECK(!err);

    const ByteArray sampleBytes(sample.view());
    CsvParseError viewErr;
    CsvDocument docFromView(sampleBytes.view(), &viewErr);
    CHECK(!viewErr);
    CHECK(docFromView.rowCount() == 2);
    CHECK(docFromView[0]["name"] == "Alice");
    CHECK(doc.hasHeader());
    CHECK(doc.headers() == (StringList{"id", "name", "score", "active", "note"}));
    CHECK(doc.rowCount() == 2);
    CHECK(doc.columnCount() == 5);

    CHECK(doc[0].toInt("id") == 1);
    CHECK(doc[0]["name"] == "Alice");
    CHECK(std::fabs(doc[0].toDouble("score") - 95.5) < 1e-6);
    CHECK(doc[0].toBool("active") == true);
    CHECK(doc[0]["note"] == "Loves \"Kite\" C++");

    CHECK(doc[1].toInt(0) == 2);
    CHECK(doc[1]["name"] == "Bob, Jr.");
    CHECK(doc[1].toBool("active") == false);
    CHECK(doc[1]["note"] == "Line 1\nLine 2");

    // 2. Columns and row search
    CHECK(doc.column("name") == (StringList{"Alice", "Bob, Jr."}));
    const auto activeRows = doc.findRows("active", "true");
    CHECK(activeRows.size() == 1);
    CHECK(activeRows[0]["name"] == "Alice");

    // 3. Delimiter auto-detection (Excel semicolon / TSV tab) + UTF-8 BOM
    ByteArray bomCsv;
    bomCsv.append("\xEF\xBB\xBF", 3);
    bomCsv.append("produkt;cena;ilosc\r\nKawa;29.99;3\r\nHerbata;14.50;5\r\n");

    CsvDocument semiDoc(bomCsv, &err);
    CHECK(!err);
    CHECK(semiDoc.rowCount() == 2);
    CHECK(semiDoc[0]["produkt"] == "Kawa");
    CHECK(std::fabs(semiDoc[0].toDouble("cena") - 29.99) < 1e-6);
    CHECK(semiDoc[1].toInt("ilosc") == 5);

    // 4. Round-trip serialization and file write/read
    CsvDocument created(StringList{"city", "comment"});
    created.appendRow(StringList{"Częstochowa", "Miasto z, przecinkiem"});
    created.appendRow(StringList{"Warszawa", "Cytat \"test\""});
    created.insertRow(1, StringList{"Kraków", "Bez znaków"});
    CHECK(created.rowCount() == 3);
    created.removeRow(1);
    CHECK(created.rowCount() == 2);

    const String tmpPath = Dir::tempPath() + "/kite_csv_test.csv";
    CHECK(created.toFile(tmpPath, CsvOptions::excel(), true));

    CsvDocument loaded = CsvDocument::fromFile(tmpPath, CsvOptions::excel(), &err);
    CHECK(!err);
    CHECK(loaded.rowCount() == 2);
    CHECK(loaded[0]["city"] == "Częstochowa");
    CHECK(loaded[0]["comment"] == "Miasto z, przecinkiem");
    CHECK(loaded[1]["comment"] == "Cytat \"test\"");
    File::remove(tmpPath);

    // 5. Headerless mode and comments
    CsvOptions noHeaderOpts;
    noHeaderOpts.hasHeader = false;
    noHeaderOpts.commentChar = '#';
    noHeaderOpts.trimWhitespace = true;
    const CsvDocument plain = CsvDocument::fromCsv("# komentarz\n  10 , 20 , 30 \n40, 50, 60\n", noHeaderOpts, &err);
    CHECK(!err);
    CHECK(!plain.hasHeader());
    CHECK(plain.rowCount() == 2);
    CHECK(plain[0].toInt(1) == 20);
    CHECK(plain[1].toInt(2) == 60);

    // 6. Error diagnostics (both via CsvParseError* and directly on CsvDocument)
    const CsvDocument broken("a,b\n1,\"niezamkniety\n2,3");
    CHECK(broken.hasError());
    CHECK(!broken.isValid());
    CHECK(!static_cast<bool>(broken));
    CHECK(!broken.errorString().isEmpty());
    CHECK(broken.error().line == 2);
    CHECK(broken.error().column == 3);
    CHECK(broken.isEmpty());

    // 7. Constructor accepting a File object
    {
        const String fileObjPath = Dir::tempPath() + "/kite_csv_file_ctor.csv";
        CHECK(created.toFile(fileObjPath));
        const CsvDocument fromFileObj{File(fileObjPath)};
        CHECK(fromFileObj.isValid());
        CHECK(static_cast<bool>(fromFileObj));
        CHECK(fromFileObj.rowCount() == 2);
        CHECK(fromFileObj[0]["city"] == "Częstochowa");
        File::remove(fileObjPath);
    }

    // 8. Regression test for zero-copy views (non-null-terminated ByteArrayView / StringView)
    {
        const String paddedCsv = "###k1,k2\nv1,v2\n@@@";
        const StringView csvSlice = paddedCsv.view().sliced(3, paddedCsv.size() - 6);
        const CsvDocument fromSlice = CsvDocument::fromBytes(ByteArrayView(csvSlice), &err);
        CHECK(!err && fromSlice.isValid());
        CHECK(fromSlice.rowCount() == 1);
        CHECK(fromSlice[0]["k1"] == "v1" && fromSlice[0]["k2"] == "v2");

        const String paddedPath = "<<<" + Dir::tempPath() + "/kite_csv_view_path.csv>>>";
        const StringView pathSlice = paddedPath.view().sliced(3, paddedPath.size() - 6);
        CHECK(fromSlice.toFile(pathSlice));
        const CsvDocument loadedFromSlice = CsvDocument::fromFile(pathSlice, &err);
        CHECK(!err && loadedFromSlice.isValid() && loadedFromSlice[0]["k2"] == "v2");
        File::remove(pathSlice);
    }

    // 9. Streaming CsvReader: RFC 4180 (multiline LF/CRLF fields, "", UTF-8 BOM, readNext, readAll, readAsMap)
    {
        ByteArray streamData;
        streamData.append("\xEF\xBB\xBF", 3);
        streamData.append("id;name;bio\r\n"
                          "1;\"Jan \"\"Kowal\"\"\";\"Linia 1\r\nLinia 2\nLinia 3\"\r\n"
                          "2;\"Anna; Nowak\";\"Prosty opis\"\r\n");

        CsvReader reader(streamData);
        CHECK(!reader.hasError());
        CHECK(reader.delimiter() == ';');
        CHECK(reader.hasHeader());
        CHECK(reader.headers() == (StringList{"id", "name", "bio"}));
        CHECK(!reader.atEnd());

        CsvRow firstRow;
        CHECK(reader.readNext(firstRow));
        CHECK(firstRow["id"] == "1");
        CHECK(firstRow["name"] == "Jan \"Kowal\"");
        CHECK(firstRow["bio"] == "Linia 1\r\nLinia 2\nLinia 3");

        Map<String, String> secondMap;
        CHECK(reader.readAsMap(secondMap));
        CHECK(secondMap.value("id") == "2");
        CHECK(secondMap.value("name") == "Anna; Nowak");
        CHECK(secondMap.value("bio") == "Prosty opis");
        CHECK(reader.atEnd());
        CHECK(!reader.readNext(firstRow));
    }

    // 10. Streaming CsvReader: TSV, headerless mode, readAll, headerless readAsMap, and RFC 4180 errors
    {
        const String tsv = "colA\tcolB\n10\t20\n30\t40\n";
        CsvReader tsvReader(tsv, CsvOptions::tsv());
        const List<CsvRow> rows = tsvReader.readAll();
        CHECK(!tsvReader.hasError());
        CHECK(rows.size() == 2);
        CHECK(rows[0]["colA"] == "10" && rows[1]["colB"] == "40");

        CsvReader noHeaderReader("alfa,beta\ngamma,delta\n", CsvOptions::withDelimiter(',', false));
        CHECK(!noHeaderReader.hasHeader());
        const Map<String, String> m1 = noHeaderReader.readAsMap();
        CHECK(m1.value("0") == "alfa" && m1.value("1") == "beta");
        const Map<String, String> m2 = noHeaderReader.readAsMap();
        CHECK(m2.value("0") == "gamma" && m2.value("1") == "delta");

        CsvReader badReader("h1,h2\n1,\"niezamkniete pole");
        CsvRow dummy;
        CHECK(!badReader.readNext(dummy));
        CHECK(badReader.hasError());
        CHECK(badReader.error().line == 2);
        CHECK(badReader.error().column == 3);
    }

    // 11. Streaming CsvWriter + CsvReader on File (round-trip with writeMap and writeRow)
    {
        const String streamPath = Dir::tempPath() + "/kite_csv_stream_rw.csv";
        {
            File outFile(streamPath, File::WriteOnly);
            CHECK(outFile.isOpen());
            CsvWriter writer(outFile, CsvOptions::excel(), true);
            writer.setHeaders(StringList{"id", "title", "notes"});

            Map<String, String> r1;
            r1.insert("id", "100");
            r1.insert("title", "Raport \"Q4\"; 2026");
            r1.insert("notes", "Wiersz A\r\nWiersz B");
            CHECK(writer.writeMap(r1));
            CHECK(writer.writeRow(StringList{"101", "Zwykly", "Bez znakow"}));
            CHECK(writer.flush());
            CHECK(!writer.hasError());
        }

        {
            File inFile(streamPath, File::ReadOnly);
            CHECK(inFile.isOpen());
            CsvReader fileReader(inFile, CsvOptions::excel());
            CHECK(!fileReader.hasError());
            CHECK(fileReader.headers() == (StringList{"id", "title", "notes"}));

            const Map<String, String> loaded1 = fileReader.readAsMap();
            CHECK(loaded1.value("id") == "100");
            CHECK(loaded1.value("title") == "Raport \"Q4\"; 2026");
            CHECK(loaded1.value("notes") == "Wiersz A\r\nWiersz B");

            CsvRow loaded2;
            CHECK(fileReader.readNext(loaded2));
            CHECK(loaded2["id"] == "101" && loaded2["title"] == "Zwykly");
            CHECK(fileReader.atEnd());
        }

        File::remove(streamPath);
    }

    // 12. Streaming CsvWriter to String and ByteArray + setMaxRecordSize limit in CsvReader
    {
        String outStr;
        CsvWriter strWriter(outStr, CsvOptions::withDelimiter(',', true));
        CHECK(strWriter.writeHeader(StringList{"k", "v"}));
        CHECK(!strWriter.writeHeader(StringList{"dup"}));
        CHECK(strWriter.hasError());

        ByteArray outBytes;
        CsvWriter bytesWriter(outBytes, CsvOptions::withDelimiter(',', true), true);
        bytesWriter.setHeaders(StringList{"col1", "col2"});
        CHECK(bytesWriter.writeRow(StringList{"a,b", "c\"d"}));
        CHECK(bytesWriter.writeRow(CsvRow(StringList{"e\nf", "g"})));
        CHECK(outBytes.startsWith("\xEF\xBB\xBF"));

        CsvReader roundTrip(outBytes);
        const List<CsvRow> parsed = roundTrip.readAll();
        CHECK(!roundTrip.hasError());
        CHECK(parsed.size() == 2);
        CHECK(parsed[0]["col1"] == "a,b" && parsed[0]["col2"] == "c\"d");
        CHECK(parsed[1]["col1"] == "e\nf" && parsed[1]["col2"] == "g");

        CsvReader limitedReader("h1,h2\n1234567890,abcdef\n");
        limitedReader.setMaxRecordSize(8);
        CHECK(limitedReader.maxRecordSize() == 8);
        CsvRow overLimitRow;
        CHECK(!limitedReader.readNext(overLimitRow));
        CHECK(limitedReader.hasError());
        CHECK(!limitedReader.errorString().isEmpty());
    }

    // 13. Full CsvRow coverage (numeric/bool conversions, set, contains, iterators)
    {
        CsvRow emptyRow;
        CHECK(emptyRow.isEmpty() && emptyRow.size() == 0 && emptyRow.count() == 0);
        CHECK(emptyRow.value("missing", "fallback") == "fallback");
        CHECK(!emptyRow.contains("missing"));
        emptyRow.set("missing", "ignored");
        emptyRow.set(2, "third");
        CHECK(emptyRow.size() == 3 && emptyRow[0].isEmpty() && emptyRow[2] == "third");
        emptyRow.append("fourth");
        CHECK(emptyRow.size() == 4 && emptyRow.at(10).isEmpty());

        const CsvDocument typedDoc("i,ll,d,b_yes,b_no,b_bad\n42,9000000000,3.25,yes,off,maybe\n");
        CHECK(typedDoc.isValid());
        CsvRow r = typedDoc.row(0);
        CHECK(r.contains("i") && !r.contains("unknown"));
        r.set("i", "77");
        r.set("unknown", "x");
        CHECK(r["i"] == "77");

        bool ok = false;
        CHECK(r.toInt("i", -1, &ok) == 77 && ok);
        CHECK(r.toInt("b_bad", -1, &ok) == -1 && !ok);
        CHECK(r.toInt("unknown", -2, &ok) == -2 && !ok);
        CHECK(r.toInt(99, -3, &ok) == -3 && !ok);

        CHECK(r.toLongLong("ll", 0, &ok) == 9000000000LL && ok);
        CHECK(r.toLongLong("b_bad", -1, &ok) == -1 && !ok);
        CHECK(r.toLongLong("unknown", -2, &ok) == -2 && !ok);
        CHECK(r.toLongLong(99, -3, &ok) == -3 && !ok);

        CHECK(std::fabs(r.toDouble("d", 0.0, &ok) - 3.25) < 1e-6 && ok);
        CHECK(r.toDouble("b_bad", -1.5, &ok) == -1.5 && !ok);
        CHECK(r.toDouble("unknown", -2.5, &ok) == -2.5 && !ok);
        CHECK(r.toDouble(99, -3.5, &ok) == -3.5 && !ok);

        CHECK(r.toBool("b_yes", false) == true);
        CHECK(r.toBool("b_no", true) == false);
        CHECK(r.toBool("b_bad", true) == true);
        CHECK(r.toBool("unknown", false) == false);
        CHECK(r.toBool(99, true) == true);

        int iterated = 0;
        for (const auto& cell : r)
        {
            (void)cell;
            ++iterated;
        }
        CHECK(iterated == 6);
    }

    // 14. CsvDocument: empty inputs, file open errors, skipEmptyLines=false, clear(), row(), findRows(), pipe '|'
    {
        CsvParseError emptyErr;
        const CsvDocument emptyDoc = CsvDocument::fromCsv("", &emptyErr);
        CHECK(!emptyErr && emptyDoc.isEmpty() && emptyDoc.columnCount() == 0);

        const CsvDocument emptyBytesDoc = CsvDocument::fromBytes(ByteArrayView{}, &emptyErr);
        CHECK(!emptyErr && emptyBytesDoc.isEmpty());

        const CsvDocument missingFileDoc = CsvDocument::fromFile(Dir::tempPath() + "/nie_istnieje_kite_csv_999.csv", &emptyErr);
        CHECK(missingFileDoc.hasError() && emptyErr.hasError());
        CHECK(missingFileDoc.errorString().contains("Cannot open CSV file"));

        CsvOptions keepEmptyOpts = CsvOptions::withDelimiter('|', true);
        keepEmptyOpts.skipEmptyLines = false;
        keepEmptyOpts.trimWhitespace = true;
        keepEmptyOpts.commentChar = '#';
        const CsvDocument pipeDoc("k1|k2\n# kom\na| b \n\nc|d", keepEmptyOpts, &emptyErr);
        CHECK(!emptyErr && pipeDoc.rowCount() == 3);
        CHECK(pipeDoc[0]["k2"] == "b");
        CHECK(pipeDoc[1].size() == 1 && pipeDoc[1][0].isEmpty());
        CHECK(pipeDoc[2]["k1"] == "c");

        const String serializedPipe = pipeDoc.toCsv(keepEmptyOpts);
        CHECK(serializedPipe.contains("k1|k2"));

        CsvDocument mutableDoc = pipeDoc;
        mutableDoc.row(0).set("k1", "A_MOD");
        CHECK(mutableDoc.row(0)["k1"] == "A_MOD");
        const CsvDocument& constDocRef = mutableDoc;
        CHECK(constDocRef.row(0)["k1"] == "A_MOD");
        CHECK(constDocRef.rows().size() == 3);

        sizetype iterCount = 0;
        for (const auto& r : constDocRef)
        {
            if (!r.isEmpty())
                ++iterCount;
        }
        CHECK(iterCount == 3);

        CHECK(constDocRef.column("brak").isEmpty());
        CHECK(constDocRef.findRows("brak", "x").isEmpty());

        CsvDocument noHdrDoc("x,y\n1,2\n", CsvOptions::withDelimiter(',', false));
        CHECK(noHdrDoc.column("x").isEmpty());
        CHECK(noHdrDoc.findRows("x", "1").isEmpty());
        CHECK(noHdrDoc.columnCount() == 2);

        mutableDoc.clear();
        CHECK(mutableDoc.isEmpty() && !mutableDoc.hasHeader() && !mutableDoc.hasError());

        CsvDocument rowObjDoc(StringList{"c1", "c2"});
        rowObjDoc.appendRow(CsvRow(StringList{"v1", "v2"}));
        rowObjDoc.insertRow(10, StringList{"v3", "v4"});
        CHECK(rowObjDoc.rowCount() == 2);
        CHECK(rowObjDoc[0]["c1"] == "v1" && rowObjDoc[1]["c2"] == "v4");
    }

    // 15. CsvReader & CsvWriter: constructors, file open/write errors, comments, skipEmptyLines=false, >8KB buffer
    {
        const CsvReader emptyStrReader(String(""));
        CHECK(emptyStrReader.atEnd() && !emptyStrReader.hasHeader());

        File closedInFile(Dir::tempPath() + "/kite_csv_closed_in.csv");
        CsvReader closedFileReader(closedInFile);
        CHECK(closedFileReader.hasError());
        CHECK(!closedFileReader.errorString().isEmpty());
        CHECK(closedFileReader.atEnd());

        CsvOptions readerOpts = CsvOptions::withDelimiter(',', true);
        readerOpts.skipEmptyLines = false;
        readerOpts.commentChar = '#';
        readerOpts.trimWhitespace = true;
        CsvReader streamOptsReader("h1,h2,h3\n# komentarz\n\n  val1 , val2 \n", readerOpts);
        const CsvRow blankRow = streamOptsReader.readNext();
        CHECK(blankRow.size() == 1 && blankRow[0].isEmpty());

        Map<String, String> shortMap;
        CHECK(streamOptsReader.readAsMap(shortMap));
        CHECK(shortMap.value("h1") == "val1");
        CHECK(shortMap.value("h2") == "val2");
        CHECK(shortMap.value("h3").isEmpty());
        CHECK(streamOptsReader.maxRecordSize() == CsvReader::DefaultMaxRecordSize);

        const String bigFilePath = Dir::tempPath() + "/kite_csv_big_buffer.csv";
        {
            File bigOut(bigFilePath, File::WriteOnly);
            CHECK(bigOut.isOpen());
            CsvWriter bigWriter(bigOut);
            bigWriter.setHeaders(StringList{"idx", "payload"});
            const String payload(120, 'X');
            for (int i = 0; i < 100; ++i)
                CHECK(bigWriter.writeRow(StringList{String::number(i), payload}));
            CHECK(bigWriter.flush());
        }
        {
            File bigIn(bigFilePath, File::ReadOnly);
            CHECK(bigIn.isOpen());
            CsvReader bigReader(bigIn);
            const List<CsvRow> allBig = bigReader.readAll();
            CHECK(!bigReader.hasError() && allBig.size() == 100);
            CHECK(allBig[99]["idx"] == "99");
        }
        File::remove(bigFilePath);

        File closedOutFile(Dir::tempPath() + "/kite_csv_closed_out.csv");
        CsvWriter closedWriter(closedOutFile, CsvOptions::excel(), true);
        CHECK(!closedWriter.writeRow(StringList{"1", "2"}));
        CHECK(closedWriter.hasError());
        CHECK(!closedWriter.errorString().isEmpty());

        String autoHdrOut;
        CsvWriter autoMapWriter(autoHdrOut);
        autoMapWriter.setOptions(CsvOptions::withDelimiter(';', true));
        CHECK(autoMapWriter.options().delimiter == ';');
        Map<String, String> autoRow;
        autoRow.insert("alpha", "1");
        autoRow.insert("beta", " two ");
        CHECK(autoMapWriter.writeMap(autoRow));
        CHECK(autoMapWriter.headers().size() == 2);
        CHECK(autoMapWriter.flush());
        CHECK(autoHdrOut.contains("\" two \""));

        // Overloads taking CsvParseError& reference
        CsvParseError refOkErr;
        CsvDocument refDoc(String("a,b\n1,2\n"), refOkErr);
        CHECK(!refOkErr);
        CHECK(refDoc.rowCount() == 1 && refDoc[0]["b"] == "2");

        CsvParseError refBadErr;
        CsvDocument badDoc("a,b\n1,\"unterminated\n", refBadErr);
        CHECK(refBadErr);
        CHECK(!badDoc);

        // Path-based RAII CsvWriter + variadic writeHeader/writeRow
        const String raiiCsvPath = Dir::tempPath() + "/kite_csv_raii_writer.csv";
        {
            CsvWriter writer(raiiCsvPath);
            if (writer)
            {
                CHECK(writer.open()); // idempotent when already open
                CHECK(writer.writeHeader("timestamp", "sensor", "value", "ok"));
                CHECK(writer.writeRow("2026-12-12T01:00:00Z", "temp_1", 21.5, true));
                CHECK(writer.writeRow("2026-12-12T01:01:00Z", "temp_2", 19, false));
            }
            else
            {
                CHECK(false);
            }
        }
        CsvParseError raiiErr;
        CsvDocument raiiLoaded = CsvDocument::fromFile(raiiCsvPath, raiiErr);
        CHECK(!raiiErr);
        CHECK(raiiLoaded.rowCount() == 2);
        CHECK(raiiLoaded[0]["sensor"] == "temp_1");
        CHECK(std::fabs(raiiLoaded[0].toDouble("value") - 21.5) < 1e-6);
        CHECK(raiiLoaded[0].toBool("ok") == true);
        CHECK(raiiLoaded[1].toInt("value") == 19);
        CHECK(raiiLoaded[1].toBool("ok") == false);

        // Variant with default constructor + writer.open(path) + writer.close()
        CsvWriter explicitWriter;
        CHECK(explicitWriter.open(raiiCsvPath));
        CHECK(explicitWriter.writeHeader("a", "b"));
        CHECK(explicitWriter.writeRow(10, 20));
        explicitWriter.close();
        CHECK(!explicitWriter.isOpen());
        CsvDocument explicitLoaded = CsvDocument::fromFile(raiiCsvPath, raiiErr);
        CHECK(!raiiErr && explicitLoaded.rowCount() == 1 && explicitLoaded[0].toInt("b") == 20);

        // CsvReader::fromFile + range-based for loop (const auto& row : CsvReader::fromFile(...))
        int loopedRows = 0;
        for (const auto& row : CsvReader::fromFile(raiiCsvPath))
        {
            CHECK(row.toInt("a") == 10 && row.toInt("b") == 20);
            ++loopedRows;
        }
        CHECK(loopedRows == 1);

        // Streaming query pipeline on CsvReader: .where(...).select(...).sum() / .avg() / .min() / .max()
        {
            CsvWriter qWriter(raiiCsvPath);
            CHECK(qWriter.writeHeader("sensor", "value", "note"));
            CHECK(qWriter.writeRow("temp_1", 10.0, "ok"));
            CHECK(qWriter.writeRow("temp_2", 50.0, "ignore"));
            CHECK(qWriter.writeRow("temp_1", 20.0, "line 1\nline 2"));
            CHECK(qWriter.writeRow("temp_1", 30.0, "ok"));
        }

        const double sumT1 = CsvReader::fromFile(raiiCsvPath)
            .where(Item["sensor"] == "temp_1")
            .select(Item["value"].toDouble())
            .sum();
        const double avgT1 = CsvReader::fromFile(raiiCsvPath)
            .where(Item["sensor"] == "temp_1")
            .select(Item["value"].toDouble())
            .avg();
        const auto minT1 = CsvReader::fromFile(raiiCsvPath)
            .where(Item["sensor"] == "temp_1")
            .select(Item["value"].toDouble())
            .min();
        const auto maxT1 = CsvReader::fromFile(raiiCsvPath)
            .where(Item["sensor"] == "temp_1")
            .select(Item["value"].toDouble())
            .max();
        CHECK(std::fabs(sumT1 - 60.0) < 1e-6);
        CHECK(std::fabs(avgT1 - 20.0) < 1e-6);
        CHECK(minT1.has_value() && std::fabs(*minT1 - 10.0) < 1e-6);
        CHECK(maxT1.has_value() && std::fabs(*maxT1 - 30.0) < 1e-6);
        CHECK(CsvReader::fromFile(raiiCsvPath).where(Item["sensor"] == "temp_1").skip(1).limit(1).count() == 1);

        File::remove(raiiCsvPath);
    }

    return 0;
}
