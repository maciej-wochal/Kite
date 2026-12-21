# Migrating from Qt 5/6 to Kite C++20

This guide is a practical reference for porting C++ projects from **Qt (Qt5 / Qt6)** to the lightweight, 100% header-only **Kite** library. Migrating removes the `moc` preprocessor, `QObject` runtime overhead, and heavy shared-library dependencies while providing modern **C++20** value semantics.

---

## 1. Philosophy & Key Architectural Differences

| Area | Qt 5 / Qt 6 | Kite C++20 | Migration Benefit |
| :--- | :--- | :--- | :--- |
| **Build Model** | Requires `moc`, `qmake`/`cmake` automoc, `.so`/`.dll` runtime libraries | **100% Header-Only (`C++20`)**, single `#include <Kite/Kite.h>` | Instant integration, no ABI mismatches or DLL deployment issues |
| **Memory Management** | Parent-child object trees (`QObject* parent`), `QSharedPointer` | Value semantics (RAII) and standard `std::unique_ptr` / `std::shared_ptr` | Deterministic cleanup, move semantics, and `constexpr` friendliness |
| **Events & Callbacks** | `signals:` / `slots:` + `QObject::connect` | Typed lambdas / `onReadyRead(...)`, `onTimeout(...)` | No `Q_OBJECT` macros, full compile-time type checking |
| **String Encoding** | `QString` (UTF-16 `QChar`) | `String` (native **UTF-8** `char`) | Zero `.toUtf8()` conversions across JSON, HTTP, SQL, and filesystem APIs |
| **External Dependencies** | Requires QtCore, QtNetwork, QtSerialPort | **Zero required dependencies** (optional OpenSSL, zlib, libarchive, SQLite/MySQL/PostgreSQL) | Ideal for minimal containers, CLI tools, services, and embedded targets |

---

## 2. Class Mapping (Q* to Kite::*)

### 2.1. Containers, Strings & Value Types
* `QString` → `String` (native UTF-8; `arg()`, `split()`, `join()`, `trimmed()`, `simplified()`, `section()`, `sliced()`, `mid()`, `chopped()`, `replace()`, `toInt()`, `toDouble()`)
* `QStringView` → `StringView`
* `QStringList` → `StringList` (and zero-copy `StringListView`)
* `QByteArray` → `ByteArray` (and `SecureByteArray` zeroed on destruction)
* `QByteArrayView` → `ByteArrayView`
* `QList<T>` / `QVector<T>` → `List<T>` (`append`, `prepend`, `first`, `last`, `takeAt`, `sliced`, `mid`, `removeOne`, `removeAll`, `removeIf`)
* `QSet<T>` → `Set<T>` (`unite`, `intersect`, `subtract`, `contains`)
* `QMap<K, V>` → `Map<K, V>` (`keys`, `values`, `value`, `contains`)
* `QHash<K, V>` → `HashMap<K, V>`
* `QVariant` → `Variant`
* `QDate` / `QTime` / `QDateTime` → `Date`, `Time`, `DateTime` (`isNull()`, `getDate()`, `weekNumber()`, `now()`, `toIsoString()`, `fromIsoString()`, `toUnixTimestamp()`, `secsTo()`, `msecsTo()`)
* `QUrl` → `Url`
* `QUuid` → `Uuid` (`createUuid()`, `fromString()`, `toString()`, `toRfc4122()`, `fromRfc4122()`)
* `QRegularExpression` → `RegularExpression` & `RegularExpressionMatch`
* `QRandomGenerator` → `RandomGenerator` (AES-256-CTR CSPRNG) or `QtRandomGenerator` (bit-exact `MT19937` matching Qt 5/6)

### 2.2. Filesystem, Processes, Concurrency & IPC
* `QFile` → `File` (plus one-liners `File::readText`, `File::writeText`, `File::readLines`, `File::lines()`)
* `QFileInfo` → `FileInfo`
* `QDir` → `Dir`
* `QSettings` → `Settings` (`IniFormat`, `YamlFormat`, `TomlFormat`, `RegistryFormat`)
* `QFileSystemWatcher` → `FileSystemWatcher`
* `QStorageInfo` → `StorageInfo`
* `QTextStream` → `TextStream` plus `Kite::format`, `Kite::print`, `Kite::println`
* `QProcess` → `Process` or declarative `Kite::Run(program, Args{...}, WorkDir{...}, Env{...}, StdIn{...}, Timeout{...})`
* `QThread` / `QThreadPool` → `Thread`, `ThreadPool`, `ThreadGroup<T>`, `Channel<T>`, `Async` / `Future<T>`, `whenAll`
* `QMutex` / `QMutexLocker` / `QWaitCondition` → `Mutex`, `RecursiveMutex`, `MutexLocker`, `WaitCondition`, `CancelToken`
* `QTimer` / `QElapsedTimer` → `Timer`, `ElapsedTimer`
* `QSharedMemory` → `SharedMemory` (multi-channel `shm_open` / `CreateFileMappingW` IPC)
* `QSystemSemaphore` → `SystemSemaphore`
* `QLocalSocket` / `QLocalServer` → `LocalSocket` / `LocalServer`

### 2.3. Networking, Serialization & Cryptography
* `QHostAddress` / `QTcpSocket` / `QTcpServer` / `QUdpSocket` → `HostAddress`, `TcpSocket`, `TcpServer`, `UdpSocket`
* `QSslSocket` → `SslSocket`
* `QNetworkAccessManager` → Declarative `Kite::Get`, `Kite::Post`, `Kite::Put`, `Kite::Patch`, `Kite::Delete` and `HttpSession`
* `QHttpServer` → `HttpServer`
* `QWebSocket` / `QWebSocketServer` → `WebSocket` / `WebSocketServer`
* `QSerialPort` / `QSerialPortInfo` → `SerialPort` / `SerialPortInfo` and `Kite::OpenSerial(...)`
* `QJsonDocument` / `QJsonObject` / `QJsonArray` → `JsonDocument`, `JsonObject`, `JsonArray`, `JsonValue`
* `QDomDocument` / `QXmlStreamReader` → `XmlDocument`, `XmlElement`, `SoapEnvelope`
* `QCA` → `Hash`, `Cipher` (AES-256-GCM, ChaCha20-Poly1305), `PublicKey`, `PrivateKey`

---

## 3. Before & After Code Examples

### 3.1. Text Formatting, File I/O & Logging

**Qt:**
```cpp
QCoreApplication app(argc, argv);
QString msg = QString("Value: %1, hex: 0x%2").arg(3.14159, 0, 'f', 2).arg(255, 0, 16);
qInfo() << msg;

QFile file("output.txt");
if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
    QTextStream out(&file);
    out << msg << "\n";
}
```

**Kite C++20:**
```cpp
#include <Kite/Kite.h>

int main(int argc, char** argv)
{
    CoreApplication app(argc, argv);
    String msg = Kite::format("Value: {:.2f}, hex: {:#x}", 3.14159, 255);
    kInfo() << msg;

    File::writeText("output.txt", msg + "\n");
    return 0;
}
```

### 3.2. HTTP POST with JSON & Bearer Auth

**Kite C++20 (single declarative call):**
```cpp
#include <Kite/Kite.h>

JsonObject obj;
obj["name"] = "Sensor";
obj["value"] = 42;

auto res = Post(
    Url{"https://example.com"},
    Bearer{"secret_token"},
    Header{{"Content-Type", "application/json"}},
    Body{JsonDocument(obj).toJson(JsonDocument::Compact)},
    Timeout{5000}
);

if (res.statusCode == 200) {
    println("Response: {}", res.text);
}
```

### 3.3. Child Processes (`QProcess` vs `Kite::Run`)

```cpp
#include <Kite/Kite.h>

auto proc = Run("git", Args{"status", "--short"}, WorkDir{"/tmp"}, Timeout{5000});
if (proc.exitCode == 0 && !proc.timedOut) {
    println("Changes:\n{}", proc.outputText());
}
```

---

## 4. Common Pitfalls When Porting from Qt

1. **No `Q_OBJECT`, `signals:`, or `slots:`** — Replace signal-slot connections with lambda callbacks (`timer.onTimeout([&]() { ... });`).
2. **String Indexing (`UTF-8` vs `UTF-16`)** — `QString::length()` counts UTF-16 `QChar` units, whereas `Kite::String::size()` counts UTF-8 bytes (matching `std::string`). Use `StringView` (`sliced`, `mid`, `chopped`) for zero-copy slicing.
3. **Path Separators** — `Dir`, `FileInfo`, and `File` normalize paths internally to `/`. Convert via `Dir::toNativeSeparators(path)` at Win32 API boundaries.
4. **Deterministic Qt PRNG** — If legacy tests require the exact sequence produced by `QRandomGenerator(seed)`, use `QtRandomGenerator(seed)` rather than the cryptographic `RandomGenerator(seed)`.
5. **Built-in Security Limits** — `HttpServer`, `WebSocketServer`, `JsonDocument`, `XmlDocument`, and `Archive` enforce size/depth limits and *Zip Slip* protection out of the box. Override explicitly (e.g. `MaxUnpackedSize`, `MaxBodySize`) when processing larger payloads.

---

## 5. File Migration Checklist

- [ ] Replace `#include <Q...>` headers with `#include <Kite/Kite.h>` (or `#include <Kite/Core.h>`).
- [ ] Remove `QObject` inheritance and `Q_OBJECT` macros where runtime reflection is not needed.
- [ ] Replace `QString::number(...)` with `String::number(...)` or `Kite::format(...)`.
- [ ] Replace `qDebug()` / `qWarning()` / `qCritical()` with `kDebug()` / `kWarning()` / `kCritical()`.
- [ ] Store secrets and keys in `SecureByteArray` instead of plain `ByteArray`.
- [ ] Follow [`docs/DATA_TYPES.md`](DATA_TYPES.md) (`sizetype` for containers, `int64` for I/O, `StringView` / `ByteArrayView` for read-only parameters).
- [ ] Run `ctest` — `StdUsageAudit` automatically verifies adherence to Kite's type conventions.
