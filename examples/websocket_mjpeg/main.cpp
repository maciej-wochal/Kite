#include <Kite/Kite.h>

#include <cmath>

namespace
{
    // Minimal zero-dependency baseline JPEG encoder (8x8 MCU grayscale) for generating
    // valid live JPEG frames in pure C++ when no --dir directory is provided.
    class TinyJpegWriter
    {
    public:
        static ByteArray encodeGrayscale(int width, int height, const List<uint8>& gray)
        {
            List<uint8> out;
            out.reserve(static_cast<sizetype>(width * height / 2 + 1024));

            auto put8 = [&](uint8 b)
            {
                out.push_back(b);
            };
            auto put16 = [&](uint16 w)
            {
                out.push_back(static_cast<uint8>((w >> 8) & 0xFFu));
                out.push_back(static_cast<uint8>(w & 0xFFu));
            };

            // SOI
            put16(0xFFD8u);

            // APP0 JFIF
            put16(0xFFE0u);
            put16(16);
            out.insert(out.end(), {'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0});

            // DQT (8x8 quantization table)
            // clang-format off
            static constexpr uint8 kQuant[64] = {
                 8,  6,  6,  7,  6,  5,  8,  7,
                 7,  7,  9,  9,  8, 10, 12, 20,
                13, 12, 11, 11, 12, 25, 18, 19,
                15, 20, 29, 26, 31, 30, 29, 26,
                28, 28, 32, 36, 46, 39, 32, 34,
                44, 35, 28, 28, 40, 55, 41, 44,
                48, 49, 52, 52, 52, 31, 39, 57,
                61, 56, 50, 60, 46, 51, 52, 50
            };
            // clang-format on
            put16(0xFFDBu);
            put16(67);
            put8(0);
            for (int i = 0; i < 64; ++i)
                put8(kQuant[kZigZag[i]]);

            // SOF0 (Baseline DCT, single Y luminance component)
            put16(0xFFC0u);
            put16(11);
            put8(8);
            put16(static_cast<uint16>(height));
            put16(static_cast<uint16>(width));
            put8(1);
            put8(1);
            put8(0x11);
            put8(0);

            // DHT DC
            static constexpr uint8 kDcBits[16] = {0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0};
            static constexpr uint8 kDcVals[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
            put16(0xFFC4u);
            put16(31);
            put8(0x00);
            for (uint8 b : kDcBits)
                out.push_back(b);
            for (uint8 v : kDcVals)
                out.push_back(v);

            // DHT AC
            static constexpr uint8 kAcBits[16] = {0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7D};
            static constexpr uint8 kAcVals[162] = {
                0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22,
                0x71, 0x14, 0x32, 0x81, 0x91, 0xA1, 0x08, 0x23, 0x42, 0xB1, 0xC1, 0x15, 0x52, 0xD1, 0xF0, 0x24, 0x33,
                0x62, 0x72, 0x82, 0x09, 0x0A, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x34,
                0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4A, 0x53, 0x54, 0x55,
                0x56, 0x57, 0x58, 0x59, 0x5A, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x73, 0x74, 0x75, 0x76,
                0x77, 0x78, 0x79, 0x7A, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x92, 0x93, 0x94, 0x95, 0x96,
                0x97, 0x98, 0x99, 0x9A, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5,
                0xB6, 0xB7, 0xB8, 0xB9, 0xBA, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3, 0xD4,
                0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xF1,
                0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9, 0xFA};
            put16(0xFFC4u);
            put16(181);
            put8(0x10);
            for (uint8 b : kAcBits)
                out.push_back(b);
            for (uint8 v : kAcVals)
                out.push_back(v);

            // SOS
            put16(0xFFDAu);
            put16(8);
            put8(1);
            put8(1);
            put8(0x00);
            put8(0);
            put8(63);
            put8(0);

            Array<uint16, 12> dcCode{};
            Array<uint8, 12> dcLen{};
            buildHuffTable(kDcBits, kDcVals, dcCode.data(), dcLen.data());

            Array<uint16, 256> acCode{};
            Array<uint8, 256> acLen{};
            buildHuffTable(kAcBits, kAcVals, acCode.data(), acLen.data());

            uint32 bitBuf = 0;
            int bitCnt = 0;
            auto writeBits = [&](uint16 code, int len)
            {
                bitBuf = (bitBuf << len) | code;
                bitCnt += len;
                while (bitCnt >= 8)
                {
                    bitCnt -= 8;
                    const uint8 byte = static_cast<uint8>((bitBuf >> bitCnt) & 0xFFu);
                    out.push_back(byte);
                    if (byte == 0xFFu)
                        out.push_back(0x00u);
                }
            };

            auto encodeSignedVal = [&](int val, uint16& outBits, int& outCat)
            {
                int absVal = val < 0 ? -val : val;
                outCat = 0;
                while (absVal > 0)
                {
                    ++outCat;
                    absVal >>= 1;
                }
                if (outCat == 0)
                {
                    outBits = 0;
                }
                else if (val < 0)
                {
                    outBits = static_cast<uint16>((1 << outCat) - 1 + val);
                }
                else
                {
                    outBits = static_cast<uint16>(val);
                }
            };

            int prevDc = 0;
            float block[64]{};
            int qBlock[64]{};

            for (int by = 0; by < height; by += 8)
            {
                for (int bx = 0; bx < width; bx += 8)
                {
                    for (int y = 0; y < 8; ++y)
                    {
                        const int sy = std::min(by + y, height - 1);
                        for (int x = 0; x < 8; ++x)
                        {
                            const int sx = std::min(bx + x, width - 1);
                            block[y * 8 + x] = static_cast<float>(gray[static_cast<std::size_t>(sy * width + sx)]) -
                                               128.0f;
                        }
                    }

                    fdct8x8(block);
                    for (int i = 0; i < 64; ++i)
                    {
                        const int zi = kZigZag[i];
                        const float scaled = block[zi] / static_cast<float>(kQuant[zi]);
                        qBlock[i] = static_cast<int>(scaled >= 0.0f ? (scaled + 0.5f) : (scaled - 0.5f));
                    }

                    const int diff = qBlock[0] - prevDc;
                    prevDc = qBlock[0];
                    uint16 vBits = 0;
                    int cat = 0;
                    encodeSignedVal(diff, vBits, cat);
                    writeBits(dcCode[static_cast<std::size_t>(cat)], dcLen[static_cast<std::size_t>(cat)]);
                    if (cat > 0)
                        writeBits(vBits, cat);

                    int zeroRun = 0;
                    for (int i = 1; i < 64; ++i)
                    {
                        if (qBlock[i] == 0)
                        {
                            ++zeroRun;
                        }
                        else
                        {
                            while (zeroRun >= 16)
                            {
                                writeBits(acCode[0xF0], acLen[0xF0]);
                                zeroRun -= 16;
                            }
                            encodeSignedVal(qBlock[i], vBits, cat);
                            const uint8 sym = static_cast<uint8>((zeroRun << 4) | cat);
                            writeBits(acCode[sym], acLen[sym]);
                            writeBits(vBits, cat);
                            zeroRun = 0;
                        }
                    }
                    if (zeroRun > 0)
                        writeBits(acCode[0x00], acLen[0x00]);
                }
            }

            if (bitCnt > 0)
                writeBits(static_cast<uint16>((1u << (8 - bitCnt)) - 1u), 8 - bitCnt);

            // EOI
            put16(0xFFD9u);
            return ByteArray(out.data(), out.size());
        }

    private:
        // clang-format off
        static constexpr uint8 kZigZag[64] = {
             0,  1,  8, 16,  9,  2,  3, 10,
            17, 24, 32, 25, 18, 11,  4,  5,
            12, 19, 26, 33, 40, 48, 41, 34,
            27, 20, 13,  6,  7, 14, 21, 28,
            35, 42, 49, 56, 57, 50, 43, 36,
            29, 22, 15, 23, 30, 37, 44, 51,
            58, 59, 52, 45, 38, 31, 39, 46,
            53, 60, 61, 54, 47, 55, 62, 63
        };

        // clang-format on

        static void buildHuffTable(const uint8* bits, const uint8* vals, uint16* codes, uint8* lens)
        {
            uint16 code = 0;
            int idx = 0;
            for (int len = 1; len <= 16; ++len)
            {
                for (int i = 0; i < bits[len - 1]; ++i)
                {
                    const uint8 sym = vals[idx++];
                    codes[sym] = code;
                    lens[sym] = static_cast<uint8>(len);
                    ++code;
                }
                code <<= 1;
            }
        }

        static void fdct8x8(float* data)
        {
            static constexpr float kPi = 3.14159265358979323846f;
            float tmp[64]{};
            for (int y = 0; y < 8; ++y)
            {
                for (int u = 0; u < 8; ++u)
                {
                    const float cu = (u == 0) ? 0.70710678f : 1.0f;
                    float sum = 0.0f;
                    for (int x = 0; x < 8; ++x)
                        sum += data[y * 8 + x] * std::cos((2.0f * x + 1.0f) * u * kPi / 16.0f);
                    tmp[y * 8 + u] = 0.5f * cu * sum;
                }
            }
            for (int x = 0; x < 8; ++x)
            {
                for (int v = 0; v < 8; ++v)
                {
                    const float cv = (v == 0) ? 0.70710678f : 1.0f;
                    float sum = 0.0f;
                    for (int y = 0; y < 8; ++y)
                        sum += tmp[y * 8 + x] * std::cos((2.0f * y + 1.0f) * v * kPi / 16.0f);
                    data[v * 8 + x] = 0.5f * cv * sum;
                }
            }
        }
    };

    ByteArray generateProceduralFrame(int width, int height, int frameNum)
    {
        List<uint8> gray(static_cast<sizetype>(width * height), 24);
        const float t = static_cast<float>(frameNum) * 0.08f;
        const int cx = static_cast<int>(width * 0.5f + std::cos(t) * (width * 0.30f));
        const int cy = static_cast<int>(height * 0.5f + std::sin(t * 1.3f) * (height * 0.28f));

        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                const int dx = x - cx;
                const int dy = y - cy;
                const int distSq = dx * dx + dy * dy;
                uint8 val = static_cast<uint8>(25 + ((x + y + frameNum * 3) & 0x1F));
                if (distSq < 900)
                    val = 245;
                else if (distSq < 1300)
                    val = 140;
                if (y >= height - 10 and x < ((frameNum * 6) % width))
                    val = 220;
                gray[static_cast<sizetype>(y * width + x)] = val;
            }
        }
        return TinyJpegWriter::encodeGrayscale(width, height, gray);
    }

    String buildHtmlPage(uint16 wsPort)
    {
        return String(R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Kite C++ WebSocket MJPEG Live</title>
<style>
  body { font-family: system-ui, sans-serif; background: #111827; color: #f3f4f6; display: flex; flex-direction: column; align-items: center; padding: 24px; }
  canvas { border: 2px solid #374151; border-radius: 8px; background: #000; max-width: 100%; }
  .hud { margin-top: 12px; display: flex; gap: 18px; font-size: 14px; color: #9ca3af; }
  .badge { padding: 2px 10px; border-radius: 999px; font-weight: 600; }
  .ok { background: #065f46; color: #a7f3d0; }
  .err { background: #7f1d1d; color: #fecaca; }
</style>
</head>
<body>
  <h2>Live MJPEG Stream via <code>Kite::WebSocketServer</code></h2>
  <canvas id="view" width="320" height="240"></canvas>
  <div class="hud">
    <span id="status" class="badge err">Connecting...</span>
    <span id="fps">FPS: 0</span>
    <span id="size">Frame: 0 KB</span>
    <span id="dropped">Dropped (slow link): 0</span>
  </div>
<script>
const canvas = document.getElementById("view");
const ctx = canvas.getContext("2d");
const statusEl = document.getElementById("status");
const fpsEl = document.getElementById("fps");
const sizeEl = document.getElementById("size");
const droppedEl = document.getElementById("dropped");

let frames = 0;
let rendering = false;
setInterval(() => { fpsEl.textContent = "FPS: " + frames; frames = 0; }, 1000);

function connectWs() {
  const ws = new WebSocket("ws://" + location.hostname + ":)HTML") +
               String::number(wsPort) + String(R"HTML(/mjpeg");
  ws.binaryType = "arraybuffer";
  let delay = 1000;

  ws.onopen = () => {
    delay = 1000;
    statusEl.textContent = "Connected (WS)";
    statusEl.className = "badge ok";
  };

  ws.onmessage = async (ev) => {
    if (typeof ev.data === "string") {
      const msg = JSON.parse(ev.data);
      if (msg.dropped !== undefined) droppedEl.textContent = "Dropped (slow link): " + msg.dropped;
      return;
    }
    if (rendering) return;
    rendering = true;
    try {
      sizeEl.textContent = "Frame: " + (ev.data.byteLength / 1024).toFixed(1) + " KB";
      const blob = new Blob([ev.data], { type: "image/jpeg" });
      const bmp = await createImageBitmap(blob);
      canvas.width = bmp.width;
      canvas.height = bmp.height;
      ctx.drawImage(bmp, 0, 0);
      bmp.close();
      frames++;
    } finally {
      rendering = false;
    }
  };

  ws.onclose = () => {
    statusEl.textContent = "Disconnected — reconnecting...";
    statusEl.className = "badge err";
    setTimeout(connectWs, delay + Math.random() * 400);
    delay = Math.min(delay * 2, 15000);
  };
  ws.onerror = () => ws.close();
}
connectWs();
</script>
</body>
</html>)HTML");
    }
} // namespace

int main(int argc, char** argv)
{
    Application app(argc, argv);

    CommandLineParser cli;
    cli.setApplicationDescription(
        "Live MJPEG streaming to a browser over WebSocketServer with slow-client frame dropping."
    );
    cli.addHelpOption();
    cli.option("-H,--http-port", "HTTP server port (default: 8080).", "8080");
    cli.option("-W,--ws-port", "WebSocket server port (default: 9001).", "9001");
    cli.option("-f,--fps", "Target frames per second (default: 20).", "20");
    cli.option("-d,--dir", "Optional directory of .jpg files to stream in a loop.");
    if (not cli.parse(argc, argv))
        return 1;

    const uint16 httpPort = static_cast<uint16>(cli.intValue("http-port", 8080));
    const uint16 wsPort = static_cast<uint16>(cli.intValue("ws-port", 9001));
    const int rawFps = cli.intValue("fps", 20);
    const int targetFps = rawFps < 1 ? 1 : (rawFps > 60 ? 60 : rawFps);

    ByteArrayList diskFrames;
    if (cli.isSet("dir"))
    {
        const String dirPath = cli.value("dir");
        for (const auto& entry : Dir(dirPath).entries({"*.jpg", "*.jpeg"}, Dir::Files))
            diskFrames.push_back(File::readBytes(entry.filePath()));
        println("Loaded {} JPEG files from directory: {}", diskFrames.size(), dirPath);
    }

    WebSocketServer wsServer("KiteMjpegStreamer");
    wsServer.onNewConnection = [](std::shared_ptr<WebSocket> client)
    {
        println("[WS] New client connected: {}:{}", client->peerAddress().toString(), client->peerPort());
        client->onDisconnected = [client]()
        {
            println("[WS] Client disconnected: {}:{}", client->peerAddress().toString(), client->peerPort());
        };
    };

    if (not wsServer.listen(HostAddress::Any, wsPort))
    {
        eprintln("Failed to start WebSocketServer on port {}: {}", wsPort, wsServer.errorString());
        return 1;
    }

    HttpServer httpServer;
    httpServer.get(
        "/",
        [wsPort](const HttpRequest&)
        {
            HttpResponse resp(200, buildHtmlPage(wsPort));
            resp.setHeader("Content-Type", "text/html; charset=utf-8");
            return resp;
        }
    );

    if (not httpServer.listen(HostAddress::Any, httpPort))
    {
        eprintln("Failed to start HttpServer on port {}: {}", httpPort, httpServer.errorString());
        return 1;
    }

    println("Open in browser:  http://127.0.0.1:{}", httpPort);
    println("WebSocket stream: ws://127.0.0.1:{}/mjpeg ({} FPS)", wsPort, targetFps);
    println("Press Ctrl+C to exit.");

    AtomicBool running{true};
    auto streamThread = Thread::create(
        [&](Thread&)
        {
            int frameIndex = 0;
            uint64 droppedFrames = 0;
            const unsigned long intervalMs = static_cast<unsigned long>(1000 / targetFps);

            while (running.load())
            {
                const auto clients = wsServer.clients();
                if (not clients.empty())
                {
                    const ByteArray jpeg = not diskFrames.empty()
                                               ? diskFrames[static_cast<sizetype>(frameIndex) % diskFrames.size()]
                                               : generateProceduralFrame(320, 240, frameIndex);

                    const sizetype maxBacklogBytes = jpeg.size() * 2 + 1024;
                    for (const auto& client : clients)
                    {
                        if (client->bytesToWrite() > maxBacklogBytes)
                        {
                            ++droppedFrames;
                            continue;
                        }
                        client->sendBinaryMessage(jpeg);
                    }

                    if ((frameIndex % targetFps) == 0 and droppedFrames > 0)
                    {
                        wsServer.broadcastText(
                            "{\"dropped\":" + String::number(static_cast<int64>(droppedFrames)) + "}"
                        );
                    }
                    ++frameIndex;
                }
                Thread::msleep(intervalMs);
            }
        }
    );
    streamThread->start();

    const int rc = app.exec();
    running.store(false);
    streamThread->wait();
    wsServer.close();
    httpServer.stop();
    return rc;
}
