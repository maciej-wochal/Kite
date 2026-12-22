# Kite — Modern C++20 Utility Library

**C++20 that reads like Python—with compile-time type safety and zero-overhead native speed.**

Writing high-performance C++ shouldn't mean drowning in 20 lines of boilerplate just to parse a config file, query a database, or send an HTTP request. **Kite** brings declarative, pipeline-first ergonomics and familiar Qt-inspired class names (`String`, `File`, `TcpSocket`) to modern C++20—without `moc`, `QObject`, or heavy framework runtimes.

* **Expressive, script-like readability:** Chainable `Item` queries, reverse-chunked `File::lineViews`, and auto-closing one-liners (`File::writeLine`, `TcpSocket::connectStream`, `Get`, `Run`, `Pack`) that eliminate routine plumbing.
* **Compile-time & runtime safety:** Strongly typed options (`Timeout{5_s}`), build-time C++20 schema generators for SQL/JSON/XML/CSV/INI, RAII resource lifetime management, and built-in size, depth, and path-traversal limits.
* **Zero-overhead native performance:** Zero-copy `StringView` / `ByteArrayView` pipelines, cache-friendly containers (`FlatHashMap`), and multi-threading with no GIL or interpreter overhead.

[![CI](https://github.com/maciej-wochal/Kite/actions/workflows/ci.yml/badge.svg)](https://github.com/maciej-wochal/Kite/actions/workflows/ci.yml)
[![Coverage](https://img.shields.io/endpoint?url=https://raw.githubusercontent.com/maciej-wochal/Kite/badges/coverage-badge.json)](https://github.com/maciej-wochal/Kite/actions/workflows/ci.yml)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](https://en.cppreference.com/w/cpp/20)
[![Header-Only](https://img.shields.io/badge/header--only-100%25-brightgreen.svg)](#installation--integration)
[![License](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)
[![Platforms](https://img.shields.io/badge/platforms-Linux%20%7C%20macOS%20%7C%20Windows-lightgrey.svg)](#installation--integration)



## Key Features

* **100% Header-Only (C++20)**: Include `#include <Kite/Kite.h>` for the entire library, or `#include <Kite/Core.h>` for lightweight core utilities without networking, SQL, or TLS dependencies.
* **Zero Required External Dependencies**: Every core module — including Gzip/Zlib/Deflate compression, ZIP/TAR/TAR.GZ archives, JSON/XML/CSV parsers, HTTP/WebSocket/MQTT/SMTP clients & servers, and AES-256-CTR CSPRNG — builds and runs out of the box using only standard C++20 and native OS APIs.
* **Optional System Library Integrations**: Enable **OpenSSL 3.x** (`SslSocket`, HTTPS, `SmtpClient` TLS, `Crypto`), **zlib** (`Compression` & `Archive` acceleration), **libarchive** (RAR/RAR5, 7z, ZIP64, XZ, BZ2 extraction), and **SQLite3 / MariaDB (MySQL) / PostgreSQL** (`SqlDatabase`).
* **Consistent Cross-Platform API**: Identical source code compiles cleanly on **Linux**, **macOS**, and **Windows**.

## Real-World Performance

*High-level library ergonomics should hurt performance — right? Not when built around zero-copy views, cache-friendly containers, and lock-free threading primitives.*

* **4K JPEG Encoding Benchmark:** A custom SIMD/AVX2 JPEG encoder built directly on Kite's data types, memory buffers, and thread pool outperforms `libjpeg-turbo`'s hand-written assembly by **~15% on a single thread** and scales to **6.5x–8.9x faster across 16 threads** at 4K resolution.
* **Computer Vision Experiment (LPR Module):** Replacing OpenCV and Dlib with a custom vision pipeline built directly on Kite's data types, buffers, and concurrency primitives in a core module of a commercial License Plate Recognition engine ([programaster.pl](https://programaster.pl)) reduced the module's binary footprint by **90%** while improving throughput.

---

## Quick Examples

### 1. Zero-Copy Views & Declarative Queries (`Item`, `File`, `Dir`, `ThreadGroup`)

```cpp
#include <Kite/Kite.h>

int main(int argc, char* argv[])
{
    // 1. Reverse-read large logs in 16 KB chunks and stop on mismatch
    StringList recentLogs = File::lineViews("app.log")
        .reversed()
        .takeWhile(Item.startsWith("2026-12-12"))
        .toList();

    // 2. Slice a [Database] section without manual state flags
    StringList dbSection = File::lineViews("config.ini")
        .skipWhile(Item != "[Database]")
        .skip(1)
        .takeWhile(not Item.startsWith("["))
        .where(not Item.isEmpty() and not Item.startsWith("#"))
        .toList();

    // 3. Directory aggregation, filtered batch copy & deadline cleanup
    uint64 headerBytes = Dir("include").walk({"*.h"}, Dir::Files)
        .totalSize();
    auto copied = Dir("include").walk({"*.h"}, Dir::Files)
        .where(Item.size() > 10 * KB)
        .copyTo("dist/include/", Overwrite{true}, CancelToken(Timeout{5000}));
    auto cleaned = Dir("build/").walk()
        .where(Item.isFile() and Item.name().endsWith(".tmp"))
        .removeAll();
    println("Headers: {} B, copied: {}, cleaned: {}",
            headerBytes, copied.count, cleaned.count);

    // 4. Streaming log filtering without intermediate StringList allocations
    File::writeText("errors_only.log",
        File::lineViews("app.log")
            .where(Item.contains("[ERROR]"))
            .join("\n"));

    // 5. Declarative actions on ThreadGroup and custom user structs
    ThreadGroup<> workers;
    bool anyActive = workers.any(Item.isRunning());
    workers.stopWhere(Item.name().startsWith("Sync"));

    struct Order { int amount = 0; bool paid = false; };
    List<Order> orders = {{50, true}, {250, false}};
    List<Order> unpaidBig = orders.where(
        not Item(&Order::paid) and Item(&Order::amount) >= 100
    );

    // 6. Zero-copy HTTP header extraction & UTF-8 code-point filtering
    ByteArray rawPacket(
        "GET /api HTTP/1.1\r\n"
        "Host: example.com\r\n"
        "Authorization: Bearer tok123\r\n\r\n{}"
    );
    auto [headerBlock, body] = rawPacket.toStringView()
        .splitOnce("\r\n\r\n");
    StringView auth = headerBlock.lineViews(String::SkipEmptyParts)
        .skip(1)
        .where(Item.startsWith("Authorization:", CaseInsensitive))
        .first()
        .splitOnce(':')
        .second
        .trimmed();

    String rawTag = "🚀Łódź-2026-Мир-Ω!";
    // 8 letters: Ł, ó, d, ź, М, и, р, Ω
    sizetype letterCount = rawTag.chars().count(Item.isLetter());
    // "ŁódźМирΩ"
    String lettersOnly = rawTag.chars().where(Item.isLetter()).join();
    bool validToken = StringView("KITE-2026-OK")
        .splitView('-')
        .all(not Item.isEmpty() and Item.isAlphaNumeric());

    // 7. Named regex groups, FileSystemWatcher, Library & CLI options
    RegularExpression endpointRx(R"((?<host>[\w.-]+):(?<port>\d+))");
    if (auto m = endpointRx.match("broker=10.0.0.5:1883"))
        println("Host={}, Port={}", m.captured("host"), m.captured("port"));

    auto watcher = Watch(
        "configs/", NameFilters{"*.toml", "*.json"}, PollInterval(50),
        [](const FileChange& ev) {
            println("{}: {}", ev.isCreated() ? "Created" : "Updated", ev.path);
        }
    );

    auto res = Library::tryCall<int(int, int)>(
        "libmath_plugin", "add", 19, 23
    );
    if (res.hasValue())
        println("Plugin add = {}", res.value());

    CommandLineParser cli;
    cli.flag("-d,--debug", "Enable verbose logs");
    cli.option("-p,--port", "Listen port", "8080");
    if (cli.parse(argc, argv))
        println("Debug={}, Port={}",
                cli.boolValue("debug"), cli.intValue("port", 8080));
    return 0;
}
```

### 2. Compile-Time C++20 Schema Generators (`SQL`, `JSON`, `XML`, `CSV`, `INI/TOML/YAML`)

Generate zero-overhead, strongly typed C++20 structs and SQL tables at build time via CLI tools or CMake helpers (`kite_add_sql_schema`, `kite_add_json_schema`, `kite_add_xml_schema`, `kite_add_csv_schema`, `kite_add_settings_schema` — also exported via `find_package(Kite)`; see `examples/typed_schemas/`):

```bash
# SQLite / MariaDB / PostgreSQL schema & versioned migrations
# (prompts for password without echo if --pass is omitted)
./build/kite_sql_gen --driver QSQLITE --migrations-dir migrations/ \
  --db app.db --namespace Db::Telemetry --connection telemetry \
  --out TelemetrySchema.h

./build/kite_sql_gen --driver QPSQL --host 127.0.0.1 --port 5432 \
  --db prod --user app --out ProdSchema.h

# Typed C++20 models from sample JSON, XML, CSV, or INI/TOML/YAML files
./build/kite_json_gen --in cluster.json --namespace AppModels \
  --root ClusterConfig --out ClusterSchema.h

./build/kite_xml_gen --in profile.xml --namespace AppModels \
  --out ProfileSchema.h

./build/kite_csv_gen --in sensors.csv --namespace AppModels \
  --row-name SensorReading --table-name SensorTable \
  --out SensorsCsvSchema.h

./build/kite_settings_gen --in service.ini --namespace AppModels \
  --root ServiceConfig --out ServiceSettingsSchema.h
```

```cpp
#include <Kite/Kite.h>
#include "TelemetrySchema.h"
#include "ClusterSchema.h"
#include "SensorsCsvSchema.h"
#include "ServiceSettingsSchema.h"

int main()
{
    // 1. Versioned migrations & type-safe SQL DSL -> generated structs
    SqlDatabase::addDatabase(
        "QSQLITE", "telemetry", DatabaseName{"app.db"}, Timeout{5000}
    );
    // Applies pending 001_*.sql -> 002_*.sql inside atomic transactions
    Db::Telemetry::migrate();

    auto d = Db::Telemetry::Devices;
    d.insert().name("PLC-01").port(502).active(true);
    d.update().port(1502).where(d.name == "PLC-01");

    auto devices = d.select()
        .where(d.active == true and d.name.like("%PLC%"))
        .orderBy(d.name.desc())
        .limit(25)
        .toList();
    for (auto dev : devices)
        println("{}: port {}", dev.name, dev.port);

    // 2. Generated JSON, CSV & INI/TOML/YAML models with dot-access
    auto cluster = AppModels::ClusterConfig::fromFile("cluster.json");
    cluster.nodes[0].net.port = 5020;

    auto table = AppModels::SensorTable::fromFile("sensors.csv");
    for (const auto& row : table.rows)
        println("Sensor #{}: {} = {} C",
                row.sensorId, row.location, row.temperature);

    auto cfg = AppModels::ServiceConfig::fromFile("service.ini");
    println("Listening on {}:{}", cfg.network.host, cfg.network.port);
    return 0;
}

// Output:
// PLC-01: port 1502
// Sensor #101: Boiler Room = 72.4 C
// Sensor #102: Roof North = 18.9 C
// Listening on 0.0.0.0:8080
```

### 3. Multithreading, Async Futures, Channels & Cooperative Cancellation

```cpp
#include <Kite/Kite.h>

int computeAnswer()
{
    println("[worker 1] computing...");
    Thread::msleep(80);
    println("[worker 1] done");
    return 42;
}

String fetchDeviceName()
{
    println("[worker 2] querying device...");
    Thread::msleep(30);
    println("[worker 2] done");
    return "PLC-01";
}

void produceReadings(Channel<int> ch)
{
    for (int v : {10, 20})
    {
        Thread::msleep(30);
        println("[producer] sending {}", v);
        ch.send(v);
    }
    println("[producer] closing channel");
    ch.close();
}

void cancelAfterDelay(CancelToken token)
{
    Thread::msleep(50);
    println("[watchdog] requesting cancel");
    token.cancel();
}

int main()
{
    // 1. Concurrent Async + waitForResults() (default or custom pool)
    auto f1 = Async(computeAnswer);
    auto f2 = Async(fetchDeviceName);
    auto [answer, device] = waitForResults(f1, f2);
    println("[main] Device {}: answer = {}", device, answer);

    // 2. Multi-threaded producer-consumer Channel<T> (shared handle)
    Channel<int> ch(4);
    auto producer = Async(produceReadings, ch);
    for (int v : ch)
        println("[consumer] received {}", v);
    producer.wait();

    // 3. CancelToken: manual cancellation OR automatic deadline
    CancelToken token;
    auto stopper = Async(cancelAfterDelay, token);
    ProcessResult proc = Run("sleep", Args{"10"}, token);
    stopper.wait();
    println("[main] manual canceled={}, isCanceled={}",
            proc.canceled, token.isCanceled());

    CancelToken deadline(Timeout{100});
    ProcessResult timed = Run("sleep", Args{"10"}, deadline);
    println("[main] deadline canceled={}, isExpired={}",
            timed.canceled, deadline.isExpired());
    return 0;
}

// Output:
// [worker 1] computing...
// [worker 2] querying device...
// [worker 2] done
// [worker 1] done
// [main] Device PLC-01: answer = 42
// [producer] sending 10
// [consumer] received 10
// [producer] sending 20
// [consumer] received 20
// [producer] closing channel
// [watchdog] requesting cancel
// [main] manual canceled=true, isCanceled=true
// [main] deadline canceled=true, isExpired=true
```

### 4. HTTP Server & Declarative HTTP Client (HttpServer + Get/Post)

```cpp
#include <Kite/Kite.h>

HttpResponse handleStatus(const HttpRequest& req)
{
    HttpResponse res = HttpResponse::json(R"({"status":"ok"})");
    if (req.cookie("session").isEmpty())
        res.setCookie("session", "abc123", 3600, "/", true); // HttpOnly
    return res;
}

int main()
{
    HttpServer server;
    server.get("/api/status", handleStatus);
    server.listen(HostAddress::Any, 8080);

    auto reply = Get(Url{"http://localhost:8080/api/status"}, Timeout{2000});
    if (reply.ok())
        println("Response: {}", reply.text);

    server.stop();
    return 0;
}
```

> Building a full production edge server with virtual hosts, TLS SNI, upstream load balancing, rate limiting, Basic/JWT auth, and live config hot-reload alongside zero-overhead C++ routes? See **[`WebServer` (`docs/WEB_SERVER.md`)](docs/WEB_SERVER.md)**:
> ```cpp
> CoreApplication app(argc, argv);
> WebServer web;
> web.enableAutoReload(true); // Watches server.conf, includes & TLS certs on disk
> web.get("/api/health", [](const HttpRequest&) { return HttpResponse::json(R"({"status":"ok"})"); });
> web.setFallbackHandler([](const HttpRequest& req) { return HttpResponse::ok("Dynamic: " + req.path()); });
> if (web.loadFromFile("server.conf") && web.listen(HostAddress::Any, 8080))
>     app.exec();
> ```

### 5. Shared Memory & Process Semaphore (SharedMemory + SystemSemaphore)

```cpp
#include <Kite/Kite.h>

struct Telemetry
{
    uint64 seq = 0;
    double temp = 0.0;
};

int main()
{
    // Single-instance lock (released by OS kernel even on SIGKILL)
    SystemSemaphore instanceLock("telemetry_daemon");
    auto guard = instanceLock.tryLock();
    if (not guard)
    {
        kWarning() << "Daemon is already running!";
        return 0;
    }

    SharedMemory shm("telemetry_bus");
    if (shm.create(4 * MiB))
    {
        shm.write(Telemetry{101, 23.7}, "Sensors");
        shm.write(ByteArray("ONLINE"), "Status");

        Telemetry tel;
        if (shm.read(tel, "Sensors", Timeout{1000}, MaxAge{5000}))
            kInfo() << "Telemetry #" << tel.seq << "temp:" << tel.temp;
    }
    return 0;
}
```

### 6. JSON, Cryptography & Archives (JsonDocument, Hash/Cipher, Pack/Unpack)

```cpp
#include <Kite/Kite.h>

int main()
{
    // RFC 8259 JSON serialization (Compact format is the default)
    JsonObject payload;
    payload["device"] = "PLC-01";
    payload["online"] = true;
    String jsonText = payload.toString();

    auto doc = JsonDocument::fromJson(jsonText);
    if (doc.isObject())
        println("Device: {}", doc.atPath("device").toString());

    // Direct path lookup across nested objects and arrays
    auto cluster = JsonDocument::fromJson(
        R"({"nodes":[{"name":"PLC-01","net":{"port":502}}]})"
    );
    int port = cluster.atPath("nodes[0].net.port").toInt(); // 502

    // Symmetric AES-256-GCM encryption & Ed25519 digital signatures
    SecureByteArray key = Cipher::generateSecureKey();
    ByteArray encrypted = Cipher::encrypt(
        jsonText.toByteArrayView(), key, Cipher::Aes256Gcm
    );
    ByteArray decrypted = Cipher::decrypt(encrypted, key, Cipher::Aes256Gcm);

    PrivateKey signKey = PrivateKey::generateEd25519();
    ByteArray signature = signKey.signMessage(decrypted);
    bool validSig = signKey.toPublicKey().verifyMessage(
        decrypted, signature
    );
    println("Decrypted: {}, valid sig: {}",
            decrypted.toStringView(), validSig);

    // Lazy directory packing & selective extraction with logging
    Dir("dist/").walk()
        .where(Item.isFile() and not Item.name().endsWith(".tmp"))
        .log("[{}] Packing: {} ({} B)",
             Item.index + 1, Item.path(), Item.size())
        .packTo("backup.tar.gz");
    Unpack("backup.tar.gz", Destination{"restored/"});

    // Lazy archive inspection & selective extraction with logging
    ArchiveResult res = Archive::fromFile("backup.tar.gz").entryViews()
        .where(Item.isFile() and Item.name().endsWith(".txt")
               and Item.size() < 1 * MiB)
        .log("[{}/{}] Extracting: {} ({} B)",
             Item.index + 1, Item.total, Item.path(), Item.size())
        .extractTo("restored_txt/");

    if (not res.ok)
        kWarning() << "Extraction failed:" << res.errorString;
    return 0;
}
```
### 7. Text Formatting, File Helpers & Structured Logging

```cpp
#include <Kite/Kite.h>

int main()
{
    // String + int concatenation works directly
    String url = String("http://localhost:") + 8080 + "/api";
    println("URL: {}, temp: {:.2f} °C, code: {:#x}, seq: {:04d}",
            url, 21.456, 255, 7);

    kInfo() << "Starting in:" << Application::applicationDirPath();

    // One-liner UTF-8 text & line file helpers
    File::writeText("note.txt", "Quick text write\n");
    String text = File::readText("note.txt");

    // Stream-based I/O (RAII file, process, socket & line loops)
    if (auto out = File::writeStream("report.txt"))
    {
        out.println("Timestamp: {}", DateTime::now().toIsoString());
        out.println("Status: OK ({:.1f}%)", 100.0);
    }

    for (auto line : File::readStream("report.txt"))
        println("Line: {}", line);

    // Zero-allocation pipeline: cheap filter first, .limit(10) early
    const DateTime cutoff = DateTime::now().addDays(-7);
    auto staleErrors = File::lineViews("server.log")
        .where(Item.contains("ERROR:")
               and Item.split('|').first().trimmed().toDateTime() < cutoff)
        .limit(10)
        .trimmed();
    for (auto line : staleErrors)
        println("Stale error: {}", line);

    // Process stream with 1000 ms per-line read timeout
    if (auto proc = Process::startStream("git", {"status", "-s"}))
    {
        for (auto line : proc.lines(1000))
            println("Git: {}", line);
    }

    return 0;
}
```

Explore runnable examples in **[`examples/`](examples/)**, including [`typed_schemas`](examples/typed_schemas/), [`concurrency_showcase`](examples/concurrency_showcase/), [`http_proxy_demo`](examples/http_proxy_demo/), [`websocket_mjpeg`](examples/websocket_mjpeg/), [`shared_memory_ipc`](examples/shared_memory_ipc/), [`background_service`](examples/background_service/), [`sql_typed_dsl`](examples/sql_typed_dsl/), [`sql_migrations`](examples/sql_migrations/), and [`onvif_rtsp`](examples/onvif_rtsp/).

---

## Installation & Integration

### 1. CMake FetchContent (Recommended)

Add **Kite** directly to your `CMakeLists.txt` without manual installation:

```cmake
include(FetchContent)

FetchContent_Declare(
    Kite
    GIT_REPOSITORY https://github.com/maciej-wochal/Kite.git
    GIT_TAG        v0.1.0
)
FetchContent_MakeAvailable(Kite)

add_executable(my_app main.cpp)

# Use Kite::Core for core-only builds
target_link_libraries(my_app PRIVATE Kite::Kite)
```

### 2. System Installation & find_package(Kite REQUIRED)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
cmake --install build --prefix /usr/local
```

Then in your project:

```cmake
find_package(Kite REQUIRED)
target_link_libraries(my_app PRIVATE Kite::Kite)
```

#### Available CMake Options

* `KITE_BUILD_COMPILED` (`OFF`) — Compiles heavy modules (`Compression`, `Archive`, `Sql`, `SslSocket`, `Crypto`) into static libraries (`KITE_COMPILED_LIB`), speeding up rebuilds and keeping third-party headers (`OpenSSL`, `zlib`, `libarchive`, SQL drivers) isolated from consumer code.
* `KITE_ENABLE_SSL` (`ON`) — Enables OpenSSL (`SslSocket`, HTTPS in `HttpServer`, TLS in `SmtpClient`, `Crypto`).
* `KITE_ENABLE_ZLIB` (`ON`) — Enables `ZLIB::ZLIB` acceleration for `Compression` and `Archive`.
* `KITE_ENABLE_LIBARCHIVE` (`ON`) — Enables `LibArchive::LibArchive` support in `Archive` (RAR/RAR5, 7z, ZIP64, TAR.XZ, TAR.BZ2, ISO, CAB).
* `KITE_ENABLE_SQLITE` (`ON`) — Enables `SQLite::SQLite3` driver in `SqlDatabase`.
* `KITE_ENABLE_MYSQL` (`ON`) — Enables MySQL / MariaDB (`mysqlclient` / `mariadb`) in `SqlDatabase`.
* `KITE_ENABLE_POSTGRES` (`ON`) — Enables PostgreSQL (`libpq`) in `SqlDatabase`.
* `KITE_STATIC_SQL_DRIVERS` (`OFF`) — Links SQL client libraries (`sqlite3`, `mariadb`/`mysqlclient`, `pq`) statically at build time instead of loading them dynamically at runtime.

> **Note on Runtime vs. Compile-Time Dependencies (C ABI):**
> SQL drivers (`QSQLITE`, `QMYSQL`/`QMARIADB`, `QPSQL`) are loaded dynamically at runtime via `dlopen` / `LoadLibrary` against their stable C ABIs. Consequently, **compiling succeeds even without database `-dev` headers installed**, but the corresponding shared libraries (`libsqlite3.so`, `libmariadb.so` / `libmysqlclient.so`, `libpq.so` / `.dll`) must be present on the target system when `SqlDatabase::open()` is called (or pass `-DKITE_STATIC_SQL_DRIVERS=ON` to resolve symbols at link time). Similarly, `Archive` supports ZIP/TAR/Gzip out of the box without external libraries, while RAR/7z/XZ/BZ2 require `libarchive` (`-DKITE_ENABLE_LIBARCHIVE=ON`).

To build strictly with zero third-party libraries:

```bash
cmake -S . -B build \
  -DKITE_ENABLE_SSL=OFF \
  -DKITE_ENABLE_ZLIB=OFF \
  -DKITE_ENABLE_LIBARCHIVE=OFF \
  -DKITE_ENABLE_SQLITE=OFF \
  -DKITE_ENABLE_MYSQL=OFF \
  -DKITE_ENABLE_POSTGRES=OFF
```

### 3. qmake (Kite.pri)

```qmake
include(path/to/Kite/Kite.pri)

CONFIG += kite_compiled   # Compile heavy modules as separate translation units (defines KITE_COMPILED_LIB)
CONFIG += kite_ssl        # OpenSSL (-lssl -lcrypto)
CONFIG += kite_zlib       # zlib (-lz)
CONFIG += kite_libarchive # libarchive (-larchive)
CONFIG += kite_sqlite     # SQLite3 driver (runtime dlopen)
CONFIG += kite_mysql      # MySQL driver (runtime dlopen)
CONFIG += kite_mariadb    # MariaDB driver (runtime dlopen)
CONFIG += kite_postgres   # PostgreSQL driver (runtime dlopen)
CONFIG += kite_static_sql # Static SQL client linking
CONFIG += kite_opencv     # Optional <Kite/OpenCV.h> helpers
```

---

## Documentation & Guides

| Guide | Topics Covered |
| :--- | :--- |
| **[`docs/WEB_SERVER.md`](docs/WEB_SERVER.md)** | `WebServer` production HTTP/HTTPS edge server & reverse proxy: hybrid in-memory C++ routes + `server.conf`, programmatic `loadConfig(WebServerConfig)`, TLS SNI, `upstream` pools, `map`, rate limiting, Basic/JWT auth, live reload, and complete directive reference. |
| **[`docs/HTTP_PROXY_AND_SECURITY.md`](docs/HTTP_PROXY_AND_SECURITY.md)** | Programmatic `HttpProxy` (`UpstreamGroup` load balancing, keep-alive pools, WebSocket tunneling), CIDR `AccessControlList`, `LeakyBucketRateLimiter`, `HtpasswdVerifier`, `JwtSigner`/`JwtVerifier` (`HS256`/`RS256`/`ES256`), and `OAuth2Client` PKCE + SMTP `XOAUTH2`. |
| **[`docs/CONCURRENCY_AND_SERVICES.md`](docs/CONCURRENCY_AND_SERVICES.md)** | Elastic `ThreadPool`, `Async`/`Future<T>`/`.then()`/`whenAll()`, bounded `Channel<T>`, declarative `ThreadGroup`, cooperative `CancelToken`, cross-platform `Service` (Windows SCM / `systemd` / `launchd`), and `Scheduler` + `CronExpression`. |
| **[`docs/IPC_AND_REALTIME.md`](docs/IPC_AND_REALTIME.md)** | Multi-channel `SharedMemory` (`SkipUnmodified`, `MaxAge`, `readAny`), `SystemSemaphore`, `LocalSocket`/`LocalServer` (Unix domain sockets / Named Pipes), RFC 6455 `WebSocket`/`WebSocketServer`, and `MqttClient`. |
| **[`docs/SERIALIZATION_AND_SCHEMAS.md`](docs/SERIALIZATION_AND_SCHEMAS.md)** | `JsonDocument`, `XmlDocument` & SOAP/WS-Security, `CsvDocument`, multi-format `Settings`, zero-copy `Archive` (`Pack`/`Unpack`/`entryViews`), and CMake build-time C++20 schema generators (`kite_*_gen`). |
| **[`docs/SQL_MULTI_DB.md`](docs/SQL_MULTI_DB.md)** | Single & multi-database connection pooling (`SqlDatabase`, `SqlPool`), RAII `SqlTransaction`, typed C++20 query DSL (`SqlTableBase`), schema migrations, and `kite_sql_gen`. |
| **[`docs/DATA_TYPES.md`](docs/DATA_TYPES.md)** | Native Kite types (`String`, `StringView`, `ByteArray`, `List`, `Map`, `Span`, `sizetype`, `int64`), C++20 interop, and API conventions. |
| **[`docs/QT_MIGRATION.md`](docs/QT_MIGRATION.md)** | Side-by-side Qt 6 $\rightarrow$ Kite class & method migration cheat sheet. |

---

## Module Overview

### 1. Umbrella Headers

| Header | Contents | Description |
| :--- | :--- | :--- |
| `Kite/Kite.h` | *Full library (recommended)* | Single umbrella header (`Core.h` + `Csv`, `Json`, `Xml`, `Archive`, `LocalSocket`, `Network`, `HttpClient`, `HttpServer`, `WebSocket`, `SmtpClient`, `SerialPort`, `Sql`, and optional `SslSocket` & `Crypto`). |
| `Kite/Core.h` | *Core bundle (lightweight)* | Core types, containers, files, threads, processes, IPC, and compression without networking (`ws2_32`), OpenSSL, archives, or JSON/XML parsers. |

### 2. Core Types, Text & Data Serialization

| Header                     | Bundle   | Main Classes & Functions                                                    | Description                                                                                                                                                                  |
| :------------------------- | :------- | :-------------------------------------------------------------------------- | :--------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `Kite/Containers.h`        | `Core.h` | `List<T>`, `Set<T>`, `Map<K, V>`, `HashMap<K, V>`, `Array<T, N>`, `Span<T>` | Value-semantic containers with Qt-inspired helpers (`append`, `prepend`, `first`, `last`, `contains`, `sliced`, `mid`, `removeIf`, `keys`, `values`, `value`).               |
| `Kite/String.h`            | `Core.h` | `String`, `StringList`, `StringListView`, `StringView`                      | Native UTF-8 string (`split`, `join`, `arg`, `trimmed`, `reversed`, `chars()`, `toByteArrayView`) and O(1) zero-copy view pipelines (`splitOnce`, `splitView`, `lineViews`). |
| `Kite/ByteArray.h`         | `Core.h` | `ByteArray`, `ByteArrayView`, `ByteArrayList`, `SecureByteArray`            | Binary buffer (`toHex`/`fromHex`, `toBase64`/`fromBase64`, `sliced`, `trimmed`, `toStringView`) and RAII secret buffer zeroed on destruction.                                |
| `Kite/Variant.h`           | `Core.h` | `Variant`                                                                   | Type-safe value union over `std::variant` (`bool`, integers, `double`, `String` with `toInt`, `toDouble`, `toString`, `value<T>()`, `canConvert<T>()`).                      |
| `Kite/DateTime.h`          | `Core.h` | `Date`, `Time`, `DateTime`, `TimeZone`, `ElapsedTimer`                      | Calendar dates, wall clocks, ISO 8601 / RFC 2822 formatting, IANA time zones, and monotonic elapsed timers.                                                                  |
| `Kite/Csv.h`               | `Kite.h` | `CsvDocument`, `CsvRow`, `CsvOptions`, `CsvParseError`                      | RFC 4180 CSV parser & writer with delimiter auto-detection, `CsvOptions::excel`/`tsv`, UTF-8 BOM support, and column-name access.                                            |
| `Kite/Json.h`              | `Kite.h` | `JsonDocument`, `JsonObject`, `JsonArray`, `JsonValue`, `JsonFormat`        | RFC 8259 JSON parser & serializer (`fromJson`, `toJson`, `fromFile`/`toFile`, `Compact`/`Indented`, Unicode `\uXXXX`, size/depth limits).                                    |
| `Kite/Xml.h`               | `Kite.h` | `XmlDocument`, `XmlElement`, `SoapEnvelope`                                 | DOM XML parser/writer with XXE protection and SOAP 1.1/1.2 + WS-Security (`PasswordDigest`/`PasswordText`) support.                                                          |
| `Kite/RegularExpression.h` | `Core.h` | `RegularExpression`, `RegularExpressionMatch`                               | Regular expressions with named captures (`captured("name")`, `capturedMap()`), `isMatch`, `extract`, `split`, and `replaceIn`.                                              |
| `Kite/Url.h`               | `Core.h` | `Url`                                                                       | URL parsing and construction (`scheme`, `host`, `port`, `path`, `queryItems`, `percentEncode`/`percentDecode`, `fromLocalFile`/`toLocalFile`, IPv6).                         |
| `Kite/Uuid.h`              | `Core.h` | `Uuid`                                                                      | UUID v4 generation & parsing (`createUuid()`, `fromString()`, `toString()`, `WithBraces` / `WithoutBraces` / `Id128`).                                                       |
| `Kite/RandomGenerator.h`   | `Core.h` | `RandomGenerator`, `QtRandomGenerator`                                      | Cryptographic **AES-256-CTR** CSPRNG with 256-bit seeding and runtime AES-NI dispatch (~7.6 GiB/s) plus bit-exact `QtRandomGenerator`.                                       |

### 3. Application, Concurrency, IPC, Networking & SQL

| Header | Bundle | Main Classes & Functions | Description |
| :--- | :--- | :--- | :--- |
| `Kite/Application.h` | `Core.h` | `Application`, `CoreApplication`, `CommandLineParser` | CLI arguments (`parse(argc, argv)`, `flag()`, `option()`, `intValue()`, `boolValue()`, subcommands), app metadata, and `SIGINT`/`SIGTERM` event loop. |
| `Kite/Service.h` | `Core.h` | `Service`, `Scheduler`, `CronExpression` | Cross-platform daemon/service lifecycle (**Windows SCM**, **systemd** `Type=notify`, **launchd**), rotating logs, and cron/interval task scheduler. |
| `Kite/TextStream.h` | `Core.h` | `TextStream`, `format`, `print`, `println`, `eprintln` | Python/`std::format`-style formatting (`{}`, `{:.2f}`, `{:#x}`) and file/console streams. |
| `Kite/Debug.h` | `Core.h` | `kDebug()`, `kInfo()`, `kWarning()`, `kCritical()`, `Logger`, `LoggingCategory` | Thread-safe categorized logging, structured JSON/text sinks (`RotatingFileSink`), and filter rules. |
| `Kite/Thread.h` | `Core.h` | `Thread`, `ThreadGroup<T>`, `ThreadPool`, `Channel<T>`, `Async`, `CancelToken` | Subclassable and lambda threads, thread pools, bounded channels, `.then()`/`whenAll()` futures, and cooperative `CancelToken`. |
| `Kite/Process.h` | `Core.h` | `Process`, `Run`, `Args`, `WorkDir`, `Env`, `StdIn`, `Timeout` | Cross-platform child process execution with stdout/stderr capture, timeouts, and declarative `Kite::Run(...)`. |
| `Kite/File.h` / `Dir.h` | `Core.h` | `File`, `Dir`, `FileInfo`, `FileSystemWatcher`, `Watch`, `StorageInfo`, `Library` | File I/O (`readText`/`writeText`), directory traversal, `Watch()` (`FileChange`, `NameFilters`), volume info, and dynamic libraries (`resolve<Sig>()`, `tryCall<Sig>()`). |
| `Kite/Settings.h` | `Core.h` | `Settings`, `StandardPaths`, `Environment`, `Locale` | INI, YAML, TOML, and native Windows Registry (`HKCU`/`HKLM`) configuration plus standard OS directory locations. |
| `Kite/SharedMemory.h` | `Core.h` | `SharedMemory`, `SystemSemaphore`, `LocalSocket`, `LocalServer` | Multi-channel shared memory IPC (`shm_open` / `CreateFileMappingW`), Unix domain sockets / Named Pipes, and process semaphores. |
| `Kite/Compression.h` | `Core.h` | `CompressionFormat`, `ByteArray::compressed`, `ByteArray::uncompressed` | Pure C++20 Deflate, Zlib, Gzip, and `qCompress` with optional `zlib` acceleration. |
| `Kite/Archive.h` | `Kite.h` | `Archive`, `ArchiveEntryView`, `Pack`, `Unpack` | ZIP/TAR/TAR.GZ creation, lazy zero-copy `entryViews()` queries & selective extraction, Zip-Slip protection, and optional `libarchive` (RAR/7z/ZIP64/XZ/BZ2). |
| `Kite/Network.h` | `Kite.h` | `TcpSocket`, `TcpServer`, `UdpSocket`, `SslSocket` | IPv4/IPv6 sockets and OpenSSL TLS sockets with `CancelToken` support. |
| `Kite/HttpClient.h` | `Kite.h` | `HttpClient`, `HttpSession`, `Get`, `Post`, `Put`, `Patch`, `Delete` | Declarative HTTP/HTTPS client with connection pooling, multipart uploads, cookies, retries, and progress callbacks. |
| `Kite/HttpServer.h` | `Kite.h` | `HttpServer`, `HttpRequest`, `HttpResponse` | Multi-threaded HTTP/HTTPS server with path parameters, body size limits, and per-route timeouts. |
| `Kite/HttpProxy.h` / `HttpSecurity.h` | `Kite.h` | `HttpProxy`, `UpstreamGroup`, `AccessControlList`, `LeakyBucketRateLimiter`, `HtpasswdVerifier`, `JwtVerifier` | Reverse proxy with upstream health checks, CIDR ACLs, leaky-bucket rate limiting, Basic/JWT auth, and `X-Forwarded-*` headers. |
| `Kite/WebServer.h` | `Kite.h` | `WebServer`, `WebServerConfig`, `WebServerVirtualHost` | Production HTTP/HTTPS web server & reverse proxy combining in-memory C++ routes with declarative config (`loadFromFile` / `loadConfig`), TLS SNI, `upstream` pools, auth, and live hot-reload ([guide](docs/WEB_SERVER.md)). |
| `Kite/WebSocket.h` | `Kite.h` | `WebSocket`, `WebSocketServer`, `MqttClient` | RFC 6455 WebSocket client/server and MQTT 3.1.1 client with auto-reconnect and topic wildcards. |
| `Kite/SmtpClient.h` | `Kite.h` | `SmtpClient`, `SendMail`, `MailMessage` | SMTP client with STARTTLS / SMTPS, PLAIN/LOGIN authentication, HTML bodies, and attachments. |
| `Kite/Crypto.h` | `Kite.h` | `Hash`, `Cipher`, `PublicKey`, `PrivateKey` | OpenSSL cryptography (`SHA-256/512`, `HMAC`, `AES-256-GCM`, `ChaCha20-Poly1305`, `PBKDF2`, `RSA-OAEP/PSS`, Ed25519, X25519) ([guide](docs/CRYPTO_AND_TLS.md)). |
| `Kite/SerialPort.h` | `Kite.h` | `SerialPort`, `SerialPortInfo`, `OpenSerial` | Cross-platform RS-232 / USB-UART serial communication (`termios` / Win32 `DCB`). |
| `Kite/Sql.h` | `Kite.h` | `SqlDatabase`, `SqlQuery`, `SqlTransaction`, `SqlTableBase` | Multi-database connection pool (SQLite, MySQL, PostgreSQL), schema migrations, typed C++20 DSL, and `kite_sql_gen` ([guide](docs/SQL_MULTI_DB.md)). |
| `Kite/OpenCV.h` | *Optional standalone* | `writeMat`, `readMat`, `readAnyMat`, `toSpan`, `toSpan2D`, `toByteArrayView`, `toByteArray`, `matFromBuffer`, `matFromSpan2D` | Opt-in zero-copy `cv::Mat` $\leftrightarrow$ `Span`/`Span2D`/`ByteArray` views and multi-channel `SharedMemory` frame IPC (never pulled in by `Kite.h` or `Core.h`) ([guide](docs/OPENCV_AND_VISION.md)). |

---

## Choosing an IPC Mechanism in Kite

| Mechanism | Best For | Latency / Throughput | Key Benefits |
| :--- | :--- | :--- | :--- |
| **`LocalSocket` / `LocalServer`** (`Kite/LocalSocket.h`) | Commands, events, message queues, JSON-RPC between background services and CLI/GUI apps | ~5–15 µs (2–3× faster than `127.0.0.1` TCP), ~3–8 GB/s | Guaranteed ordering, zero message loss, disconnect detection, no open network ports or firewall prompts |
| **`SharedMemory`** (`Kite/SharedMemory.h`) | High-rate sensor frames (`cv::Mat`), binary telemetry, latest-state snapshots | < 1–2 µs, ~25–50 GB/s (RAM speed) | Zero kernel syscall overhead on reads, named multi-channel pool (`readAny`), automatic duplicate skipping & `MaxAge` expiration |
| **`TcpSocket` / `TcpServer`** (`Kite/Network.h`) | Cross-machine LAN / Internet communication | ~15–40 µs local | Full IPv4/IPv6 networking and OpenSSL TLS encryption (`SslSocket`) |

---

## Code Style & Security Defaults

* **Single Entry Point (or Per-Module Headers)**: Include `<Kite/Kite.h>` for the full library, `<Kite/Core.h>` for lightweight core-only builds, or individual module headers (such as `<Kite/String.h>`, `<Kite/Json.h>`, `<Kite/Csv.h>`) for minimal compile times. Core classes are exported into the global namespace unless `KITE_NO_GLOBAL_USING` is defined.
* **Native Value Types & Zero-Copy Views**: Prefer `String`, `StringView`, `ByteArray`, `ByteArrayView`, `List<T>`, `Set<T>`, `Map<K, V>`, and `HashMap<K, V>` (or `FlatHashMap<K, V>` for cache-friendly open-addressing lookups when pointer/reference stability across insertions is not needed). Pass `StringView` / `ByteArrayView` to parsers (`JsonDocument::fromJson`, `XmlDocument::fromXml`, `CsvDocument::fromCsv`) to avoid heap allocations.
* **Secure Defaults Built In (Configurable Globally or Per Call)**:
  * JSON, XML, and decompression/archive engines enforce input/output size caps (`64 MB` JSON/XML, `256 MB` decompression & archive extraction) and nesting depth limits (`256`).
  * Override limits globally via `JsonDocument::setDefaultMaxDocumentSize(bytes)`, `XmlDocument::setDefaultMaxDocumentSize(bytes)`, and `Archive::setDefaultMaxUnpackedSize(bytes)`, or per call via `maxBytes` / `MaxUnpackedSize{2_GiB}`.
  * `Archive::extract` / `extractAll` validates relative and canonical (`weakly_canonical`) target paths before creating directories to prevent *Zip Slip* and *symlink traversal*.
  * `HttpServer` and `WebSocketServer` enforce header size limits, incremental body buffering, per-route timeouts, and maximum concurrent client limits (`setMaxClients`).

---

## Author & Commercial Consulting

Created and maintained by **Maciej Wochal** ([LinkedIn](https://www.linkedin.com/in/maciej-wochal-9498b0108/) · [programaster.pl](https://programaster.pl)).

Need help with high-performance C++20 architecture, low-latency IPC/networking, or industrial computer vision systems? Feel free to connect on LinkedIn or reach out via [programaster.pl](https://programaster.pl).

---

## License

Licensed under the **Apache License, Version 2.0**. See [LICENSE](LICENSE) and [NOTICE](NOTICE) for details.
