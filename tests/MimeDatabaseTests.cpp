#include <Kite/Dir.h>
#include <Kite/MimeDatabase.h>

#include "TestAssert.h"

using Kite::ByteArray;
using Kite::ByteArrayView;
using Kite::File;
using Kite::List;
using Kite::MimeDatabase;
using Kite::MimeType;
using Kite::String;
using Kite::StringList;
using Kite::StringView;

int main()
{
    // 1. Niepoprawny / domyslny MimeType
    MimeType invalidMime;
    assert(!invalidMime.isValid());
    assert(!invalidMime.isDefault());
    assert(invalidMime.name().isEmpty());
    assert(invalidMime.preferredSuffix().isEmpty());
    assert(invalidMime.suffixes().isEmpty());
    assert(invalidMime.comment().isEmpty());

    MimeDatabase db;
    const List<MimeType> allTypes = db.allMimeTypes();
    assert(allTypes.size() >= 14);

    // 2. Wyszukiwanie po nazwie i aliasach (mimeTypeForName)
    const MimeType pngType = db.mimeTypeForName("image/png");
    assert(pngType.isValid());
    assert(!pngType.isDefault());
    assert(pngType.name() == "image/png");
    assert(pngType.preferredSuffix() == "png");
    assert(pngType.suffixes() == (StringList{"png"}));
    assert(!pngType.comment().isEmpty());

    const MimeType jpegType = db.mimeTypeForName("IMAGE/JPEG");
    assert(jpegType.isValid());
    assert(jpegType.preferredSuffix() == "jpg");
    assert(jpegType.suffixes().contains("jpeg"));
    assert(jpegType.suffixes().contains("jpe"));

    assert(db.mimeTypeForName("application/x-sqlite3").name() == "application/vnd.sqlite3");
    assert(db.mimeTypeForName("text/xml").name() == "application/xml");
    assert(db.mimeTypeForName("application/x-gzip").name() == "application/gzip");
    assert(!db.mimeTypeForName("unknown/non-existent-mime").isValid());
    assert(!db.mimeTypeForName("").isValid());

    const MimeType fallbackType = db.mimeTypeForName("application/octet-stream");
    assert(fallbackType.isValid());
    assert(fallbackType.isDefault());

    // 3. Wykrywanie magic bytes (PNG, JPEG, WebP, GIF, PDF, ZIP, GZIP, SQLite)
    const ByteArray pngMagic{0x89u, 0x50u, 0x4Eu, 0x47u, 0x0Du, 0x0Au, 0x1Au, 0x0Au, 0x00u};
    assert(db.mimeTypeForData(pngMagic.view()).name() == "image/png");

    const ByteArray jpegMagic{0xFFu, 0xD8u, 0xFFu, 0xE0u, 0x00u, 0x10u};
    assert(db.mimeTypeForData(jpegMagic.view()).name() == "image/jpeg");

    const ByteArray webpMagic{'R', 'I', 'F', 'F', 0x24u, 0x00u, 0x00u, 0x00u, 'W', 'E', 'B', 'P', 'V', 'P', '8'};
    assert(db.mimeTypeForData(webpMagic.view()).name() == "image/webp");

    const ByteArray gif87Magic{'G', 'I', 'F', '8', '7', 'a', 0x01u, 0x00u};
    assert(db.mimeTypeForData(gif87Magic.view()).name() == "image/gif");

    const ByteArray gif89Magic{'G', 'I', 'F', '8', '9', 'a', 0x01u, 0x00u};
    assert(db.mimeTypeForData(gif89Magic.view()).name() == "image/gif");

    const ByteArray pdfMagic{'%', 'P', 'D', 'F', '-', '1', '.', '7', '\n'};
    assert(db.mimeTypeForData(pdfMagic.view()).name() == "application/pdf");

    const ByteArray zipMagic{'P', 'K', 0x03u, 0x04u, 0x14u, 0x00u};
    assert(db.mimeTypeForData(zipMagic.view()).name() == "application/zip");

    const ByteArray gzipMagic{0x1Fu, 0x8Bu, 0x08u, 0x00u};
    assert(db.mimeTypeForData(gzipMagic.view()).name() == "application/gzip");

    const ByteArray sqliteMagic{
        'S', 'Q', 'L', 'i', 't', 'e', ' ', 'f', 'o', 'r', 'm', 'a', 't', ' ', '3', 0x00u, 0x10u
    };
    assert(db.mimeTypeForData(sqliteMagic.view()).name() == "application/vnd.sqlite3");

    // 4. Wykrywanie formatow tekstowych (JSON, XML, HTML, TXT) i fallback application/octet-stream
    assert(db.mimeTypeForData(ByteArrayView("  {\"ok\": true}")).name() == "application/json");
    assert(db.mimeTypeForData(ByteArrayView("\xEF\xBB\xBF[1, 2, 3]")).name() == "application/json");
    assert(db.mimeTypeForData(ByteArrayView("<?xml version=\"1.0\"?><root/>")).name() == "application/xml");
    assert(db.mimeTypeForData(ByteArrayView("<!DOCTYPE html><html></html>")).name() == "text/html");
    assert(db.mimeTypeForData(ByteArrayView("<html><body>Kite</body></html>")).name() == "text/html");
    assert(db.mimeTypeForData(ByteArrayView("Zwykly tekst w pliku\nDruga linia")).name() == "text/plain");

    const ByteArray rawBinary{0x00u, 0x01u, 0x02u, 0x03u, 0xFFu};
    assert(db.mimeTypeForData(rawBinary.view()).isDefault());
    assert(db.mimeTypeForData(ByteArrayView{}).isDefault());

    // 5. Wykrywanie laczne po nazwie i danych (mimeTypeForFileNameAndData) oraz po sciezce/pliku (mimeTypeForFile)
    assert(db.mimeTypeForFileNameAndData("dane.csv", ByteArrayView("id;name\n1;Kite")).name() == "text/csv");
    assert(db.mimeTypeForFileNameAndData("fake.txt", pngMagic.view()).name() == "image/png");
    assert(db.mimeTypeForFileNameAndData("unknown.bin", rawBinary.view()).isDefault());
    assert(db.suffixForFileName("folder/raport.CSV") == "csv");

    assert(db.mimeTypeForFile("nieistniejacy_raport.pdf").name() == "application/pdf");
    assert(db.mimeTypeForFile("nieznane_rozszerzenie.xyz123").isDefault());

    const String tmpProbePath = Kite::Dir::tempPath() + "/kite_mime_probe_no_ext";
    File::remove(tmpProbePath);
    assert(File::writeBytes(tmpProbePath, pngMagic.view()));
    assert(db.mimeTypeForFile(tmpProbePath.view()).name() == "image/png");
    assert(db.mimeTypeForFile(tmpProbePath.view(), MimeDatabase::MatchContent).name() == "image/png");
    assert(db.mimeTypeForFile(tmpProbePath.view(), MimeDatabase::MatchExtension).isDefault());
    File::remove(tmpProbePath);

    return 0;
}
