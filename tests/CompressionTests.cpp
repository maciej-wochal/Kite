#include <Kite/Kite.h>

#include "TestAssert.h"
#include <cstdint>

int main()
{
    // 1. Puste dane
    {
        ByteArray empty;
        const ByteArray gzEmpty = empty.compressed(CompressionFormat::Gzip);
        assert(!gzEmpty.isEmpty());
        assert(gzEmpty.uncompressed().isEmpty());
    }

    // 2. Compression and format auto-detection: Zlib, Gzip, Qt (qCompress), and Deflate
    String text;
    for (int i = 0; i < 400; ++i)
        text += "Kite C++ compression test line " + String::number(i % 10) + "\n";
    const ByteArray raw(text.view());

    const ByteArray zlibPacked = raw.compressed(CompressionFormat::Zlib, 6);
    const ByteArray gzipPacked = raw.compressed(CompressionFormat::Gzip, 6);
    const ByteArray qtPacked = raw.compressed(CompressionFormat::Qt, 6);
    const ByteArray rawDeflate = raw.compressed(CompressionFormat::Deflate, 6);
    const ByteArray storedPacked = raw.compressed(CompressionFormat::Zlib, 0);

    assert(zlibPacked.size() < raw.size() / 4);
    assert(gzipPacked.size() < raw.size() / 4);
    assert(qtPacked.size() < raw.size() / 4);

    // Auto-detection (CompressionFormat::Auto)
    assert(zlibPacked.uncompressed() == raw);
    assert(gzipPacked.uncompressed() == raw);
    assert(qtPacked.uncompressed() == raw);
    assert(rawDeflate.uncompressed(CompressionFormat::Deflate) == raw);
    assert(storedPacked.uncompressed() == raw);

    // Free functions Kite::compress / Kite::uncompress
    assert(Kite::uncompress(Kite::compress(raw, CompressionFormat::Gzip)) == raw);

    // 3. Verify 4-byte Qt big-endian size header
    assert(qtPacked.size() >= 10);
    const uint32_t qtHdrSize = (static_cast<uint32_t>(static_cast<uint8_t>(qtPacked[0])) << 24) |
                               (static_cast<uint32_t>(static_cast<uint8_t>(qtPacked[1])) << 16) |
                               (static_cast<uint32_t>(static_cast<uint8_t>(qtPacked[2])) << 8) |
                               static_cast<uint32_t>(static_cast<uint8_t>(qtPacked[3]));
    assert(qtHdrSize == static_cast<uint32_t>(raw.size()));

    // 4. Reject corrupted data (CRC32 / Adler32)
    ByteArray corrupted = gzipPacked;
    corrupted[corrupted.size() - 5] ^= 0xFF;
    assert(corrupted.uncompressed(CompressionFormat::Gzip).isEmpty());

    // 5. Integration with HttpServer (setCompressedBody) and HttpClient (auto-decompression gzip)
    HttpServer server;
    server.get(
        "/compressed",
        [&raw](const HttpRequest& req)
        {
            assert(req.header("Accept-Encoding").contains("gzip"));
            HttpResponse resp(200);
            resp.setCompressedBody(raw, "text/plain; charset=utf-8", CompressionFormat::Gzip);
            return resp;
        }
    );
    assert(server.listen(HostAddress::LocalHost, 0));

    const String url = "http://127.0.0.1:" + String::number(server.serverPort()) + "/compressed";
    const ClientResponse resp = Get(Url(url));
    assert(resp.statusCode == 200);
    assert(resp.body == raw);
    assert(resp.text == text);

    server.stop();

    // 6. Compression security tests:
    assert(gzipPacked.uncompressed(CompressionFormat::Gzip, 128).isEmpty());
    assert(qtPacked.uncompressed(CompressionFormat::Qt, 128).isEmpty());
    ByteArray withTrailing = gzipPacked;
    withTrailing.append("GARBAGE", 7);
    assert(withTrailing.uncompressed(CompressionFormat::Gzip).isEmpty());

    return 0;
}
