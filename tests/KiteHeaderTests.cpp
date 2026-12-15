#include <Kite/Core.h>
#include <Kite/Kite.h>

#include "TestAssert.h"

int main()
{
    // Verify availability of core value types (Kite/Core.h)
    String s("Kite C++");
    StringList list{"Core", "Network", "SerialPort"};
    ByteArray bytes(s.view());
    DateTime now = DateTime::now();
    Variant var(42);
    ElapsedTimer timer;
    timer.start();
    Url url;
    url.setScheme("https");
    url.setHost("localhost");
    url.setPort(8443);
    Uuid uuid = Uuid::createUuid();
    RegularExpression rx("^Kite\\s+C\\+\\+$");
    FileSystemWatcher watcher;
    StorageInfo storage = StorageInfo::root();
    Locale locale = Locale::system();
    CommandLineParser parser;
    Library lib;
    Service service("cute-header-test");
    Scheduler scheduler;
    assert(scheduler.taskCount() == 0);

    assert(s == "Kite C++");
    assert(list.size() == 3);
    assert(bytes.size() == 8);
    assert(bytes.compressed(CompressionFormat::Gzip).uncompressed() == bytes);
    assert(now.isValid());
    assert(var.toInt() == 42);
    assert(timer.elapsed() >= 0);
    assert(url.port() == 8443);
    assert(!uuid.isNull());
    assert(rx.match(s).hasMatch());
    assert(watcher.files().isEmpty());
    assert(!locale.name().isEmpty());
    assert(!lib.isLoaded());
    assert(service.state() == ServiceState::Stopped);
    (void)storage;
    (void)parser;

    // Verify availability of full-library types from Kite/Kite.h without Kite:: prefix
    Archive arc(Archive::TarGz);
    arc.addData("hello.txt", bytes);
    Archive arcReader(arc.toByteArray());
    assert(arcReader.isOpen() && arcReader.read("hello.txt") == bytes);

    JsonObject obj;
    obj.insert("library", "Kite");
    JsonDocument doc(obj);
    assert(doc.toJson(JsonDocument::Compact).contains("Kite"));

    SoapEnvelope env(SoapEnvelope::Soap12, "s");
    env.addBodyElement("Ping");
    assert(env.toXml().contains("Ping"));

    HostAddress addr = HostAddress::LocalHost;
    assert(!addr.isNull());

    HttpServer http;
    (void)http;

    SmtpClient smtp;
    (void)smtp;

    HttpSession session;
    Proxy proxy;
    (void)session;
    (void)proxy;

    WebSocket ws;
    WebSocketServer wsServer;
    assert(!ws.isValid());
    assert(!wsServer.isListening());

    MqttClient mqtt;
    assert(!mqtt.isConnected());
    assert(MqttTopicMatcher::matches("factory/+/temp", "factory/line1/temp"));

    SerialPort serial;
    assert(!serial.isOpen());

#ifdef KITE_ENABLE_SSL
    SslSocket ssl;
    assert(!ssl.isEncrypted());

    ByteArray digest = Hash::hash(ByteArray("abc"), Hash::Sha256);
    assert(!digest.isEmpty());
#endif

    // Parytet metod kontenerow (length, value, move, swapItemsAt, startsWith/endsWith, fill, key, firstKey/lastKey)
    Array<int, 3> arr{};
    arr.fill(7);
    assert(arr.length() == 3);
    assert(arr.value(1) == 7);
    assert(arr.value(99, -1) == -1);

    List<int> seq{10, 20, 30, 40};
    assert(seq.length() == 4);
    assert(seq.startsWith(10));
    assert(seq.endsWith(40));
    seq.move(0, 2);
    assert((seq == List<int>{20, 30, 10, 40}));
    seq.swapItemsAt(1, 3);
    assert((seq == List<int>{20, 40, 10, 30}));
    seq.fill(9, 2);
    assert((seq == List<int>{9, 9}));

    Set<int> numSet{1, 2, 3};
    assert(numSet.length() == 3);
    assert(numSet.toList().length() == 3);

    Map<String, int> m{{"b", 2}, {"a", 1}};
    assert(m.length() == 2);
    assert(m.firstKey() == "a" && m.first() == 1);
    assert(m.lastKey() == "b" && m.last() == 2);
    assert(m.key(2) == "b");
    assert(m.key(99, "none") == "none");
    m.insert(Map<String, int>{{"c", 3}});
    assert(m.length() == 3 && m.lastKey() == "c");

    HashMap<String, int> hm{{"x", 10}, {"y", 20}};
    assert(hm.length() == 2);
    assert(hm.key(20) == "y");
    assert(hm.key(99, "missing") == "missing");
    hm.insert(HashMap<String, int>{{"z", 30}});
    assert(hm.length() == 3 && hm.value("z") == 30);

    // Weryfikacja MimeType oraz MimeDatabase
    {
        MimeType invalidMime;
        assert(!invalidMime.isValid());
        assert(!invalidMime.isDefault());
        assert(invalidMime.name().isEmpty());
        assert(invalidMime.preferredSuffix().isEmpty());
        assert(invalidMime.suffixes().isEmpty());

        MimeDatabase mimeDb;
        const List<MimeType> allTypes = mimeDb.allMimeTypes();
        assert(allTypes.size() >= 14);

        const MimeType pngType = mimeDb.mimeTypeForName("image/png");
        assert(pngType.isValid());
        assert(!pngType.isDefault());
        assert(pngType.name() == "image/png");
        assert(pngType.preferredSuffix() == "png");
        assert(pngType.suffixes() == (StringList{"png"}));
        assert(!pngType.comment().isEmpty());

        const MimeType jpegType = mimeDb.mimeTypeForName("image/jpeg");
        assert(jpegType.isValid());
        assert(jpegType.preferredSuffix() == "jpg");
        assert(jpegType.suffixes().contains("jpeg"));

        assert(mimeDb.mimeTypeForName("application/x-sqlite3").name() == "application/vnd.sqlite3");
        assert(mimeDb.mimeTypeForName("text/xml").name() == "application/xml");
        assert(!mimeDb.mimeTypeForName("unknown/non-existent-mime").isValid());

        const MimeType fallbackType = mimeDb.mimeTypeForName("application/octet-stream");
        assert(fallbackType.isValid());
        assert(fallbackType.isDefault());

        // Magic bytes: PNG, JPEG, WebP, GIF, PDF, ZIP, GZIP, SQLite
        const ByteArray pngMagic{0x89u, 0x50u, 0x4Eu, 0x47u, 0x0Du, 0x0Au, 0x1Au, 0x0Au, 0x00u};
        assert(mimeDb.mimeTypeForData(pngMagic.view()).name() == "image/png");

        const ByteArray jpegMagic{0xFFu, 0xD8u, 0xFFu, 0xE0u, 0x00u, 0x10u};
        assert(mimeDb.mimeTypeForData(jpegMagic.view()).name() == "image/jpeg");

        const ByteArray webpMagic{'R', 'I', 'F', 'F', 0x24u, 0x00u, 0x00u, 0x00u, 'W', 'E', 'B', 'P', 'V', 'P', '8'};
        assert(mimeDb.mimeTypeForData(webpMagic.view()).name() == "image/webp");

        const ByteArray gifMagic{'G', 'I', 'F', '8', '9', 'a', 0x01u, 0x00u};
        assert(mimeDb.mimeTypeForData(gifMagic.view()).name() == "image/gif");

        const ByteArray pdfMagic{'%', 'P', 'D', 'F', '-', '1', '.', '7', '\n'};
        assert(mimeDb.mimeTypeForData(pdfMagic.view()).name() == "application/pdf");

        const ByteArray zipMagic{'P', 'K', 0x03u, 0x04u, 0x14u, 0x00u};
        assert(mimeDb.mimeTypeForData(zipMagic.view()).name() == "application/zip");

        const ByteArray gzipMagic{0x1Fu, 0x8Bu, 0x08u, 0x00u};
        assert(mimeDb.mimeTypeForData(gzipMagic.view()).name() == "application/gzip");

        const ByteArray sqliteMagic{
            'S', 'Q', 'L', 'i', 't', 'e', ' ', 'f', 'o', 'r', 'm', 'a', 't', ' ', '3', 0x00u, 0x10u
        };
        assert(mimeDb.mimeTypeForData(sqliteMagic.view()).name() == "application/vnd.sqlite3");

        // JSON, XML, HTML, TXT oraz fallback binarny
        assert(mimeDb.mimeTypeForData(ByteArrayView("  {\"ok\": true}")).name() == "application/json");
        assert(mimeDb.mimeTypeForData(ByteArrayView("<?xml version=\"1.0\"?><root/>")).name() == "application/xml");
        assert(mimeDb.mimeTypeForData(ByteArrayView("<!DOCTYPE html><html></html>")).name() == "text/html");
        assert(mimeDb.mimeTypeForData(ByteArrayView("Zwykly tekst w pliku")).name() == "text/plain");

        const ByteArray rawBinary{0x00u, 0x01u, 0x02u, 0x03u, 0xFFu};
        assert(mimeDb.mimeTypeForData(rawBinary.view()).isDefault());
        assert(mimeDb.mimeTypeForData(ByteArrayView{}).isDefault());

        // mimeTypeForFileNameAndData oraz mimeTypeForFile
        assert(mimeDb.mimeTypeForFileNameAndData("dane.csv", ByteArrayView("id;name\n1;Kite")).name() == "text/csv");
        assert(mimeDb.mimeTypeForFileNameAndData("fake.txt", pngMagic.view()).name() == "image/png");
        assert(mimeDb.mimeTypeForFile("nieistniejacy_raport.pdf").name() == "application/pdf");
        assert(mimeDb.mimeTypeForFile("nieznane_rozszerzenie.xyz123").isDefault());

        const String tmpProbePath = Kite::Dir::tempPath() + "/kite_mime_probe_no_ext";
        Kite::File::remove(tmpProbePath);
        assert(Kite::File::writeBytes(tmpProbePath, pngMagic.view()));
        assert(mimeDb.mimeTypeForFile(tmpProbePath.view()).name() == "image/png");
        assert(mimeDb.mimeTypeForFile(tmpProbePath.view(), MimeDatabase::MatchContent).name() == "image/png");
        assert(mimeDb.mimeTypeForFile(tmpProbePath.view(), MimeDatabase::MatchExtension).isDefault());
        Kite::File::remove(tmpProbePath);
    }

#if defined(__has_include)
// cppcheck-suppress preprocessorErrorDirective
#if __has_include(<format>)
    {
        namespace fmt_ns = std;
        assert(String(fmt_ns::format("str={}", String("Kite"))) == "str=Kite");
        assert(String(fmt_ns::format("sv={:>6}", StringView("view"))) == "sv=  view");

        const ByteArray ba("bytes");
        assert(String(fmt_ns::format("ba={}", ba)) == "ba=bytes");
        assert(String(fmt_ns::format("bav={}", ba.view())) == "bav=bytes");

        const Date d(2026, 12, 10);
        assert(String(fmt_ns::format("date={}", d)) == "date=2026-12-10");

        const Time t(5, 36, 42);
        assert(String(fmt_ns::format("time={}", t)) == "time=05:36:42");

        const DateTime dt(Date(2026, 12, 10), Time(5, 36, 42), TimeSpec::UTC);
        assert(String(fmt_ns::format("dt={}", dt)) == "dt=2026-12-10 05:36:42");

        const Url fmtUrl("https://example.com");
        assert(String(fmt_ns::format("url={}", fmtUrl)) == "url=https://example.com");

        const Uuid fmtUuid = Uuid::fromString("550e8400-e29b-41d4-a716-446655440000");
        assert(String(fmt_ns::format("uuid={}", fmtUuid)) == "uuid=550e8400-e29b-41d4-a716-446655440000");
    }
#endif
#endif

    // Weryfikacja makr i constexpr API wersji (Kite/Version.h)
    static_assert(KITE_VERSION_MAJOR == 0);
    static_assert(KITE_VERSION_MINOR == 1);
    static_assert(KITE_VERSION_PATCH == 0);
    static_assert(KITE_VERSION_CHECK(0, 1, 0) == 100);
    static_assert(Kite::versionMajor() == 0);
    static_assert(Kite::versionMinor() == 1);
    static_assert(Kite::versionPatch() == 0);
    static_assert(Kite::versionCheck(0, 0, 9));
    static_assert(Kite::versionCheck(0, 1, 0));
    static_assert(!Kite::versionCheck(0, 1, 1));
    static_assert(!Kite::versionCheck(1, 0, 0));
    static_assert(Kite::version().size() == 5);
    static_assert(Kite::version()[0] == '0' && Kite::version()[2] == '1' && Kite::version()[4] == '0');

    assert(versionMajor() == KITE_VERSION_MAJOR);
    assert(versionMinor() == KITE_VERSION_MINOR);
    assert(versionPatch() == KITE_VERSION_PATCH);
    assert(versionCheck(0, 1, 0));
    assert(!versionCheck(0, 2, 0));
    assert(version() == StringView(KITE_VERSION_STR));
    assert(version() == "0.1.0");

    return 0;
}
