# Changelog

All notable changes to **Kite** will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com),
and this project adheres to [Semantic Versioning](https://semver.org).

## [0.1.0] - 2026-12-16

### Added
- **Core & Containers (`<Kite/Core.h>`)**:
  - Value-semantic `List<T>`, `Set<T>`, `Map<K, V>`, `HashMap<K, V>`, open-addressing `FlatHashMap<K, V>` / `FlatHashSet<T>`, fixed `Array<T, N>`, `Span<T>`, `Span2D<T>`, and lock-free/bounded `RingBuffer` / `ByteRingBuffer`.
  - Native UTF-8 `String` (with 64-byte SSO), zero-copy `StringView` / `ByteArrayView` pipelines (`splitOnce`, `splitView`, `lineViews`, `chars()`), `ByteArray`, `SecureByteArray`, and `Variant`.
  - Declarative, macro-free `Item` query pipelines (`where`, `select`, `takeWhile`, `skipWhile`, `limit`, `any`, `all`, `count`, `log`).
  - `Date`, `Time`, `DateTime`, `TimeZone`, `ElapsedTimer`, `RegularExpression`, `Url`, `Uuid`, and AES-256-CTR `RandomGenerator` with runtime AES-NI dispatch.
- **Files, Concurrency, Processes & IPC**:
  - Auto-closing `File` helpers, reverse chunked `File::lineViews().reversed()`, `Dir::walk()`, `FileSystemWatcher` / `Watch()`, `Settings` (INI/YAML/TOML/Windows Registry), `StandardPaths`, `Environment`, and `Locale`.
  - `Thread`, `ThreadGroup<T>`, `ThreadPool`, `Channel<T>`, `Async` futures (`.then()`, `whenAll()`, `waitForResults()`), `CancelToken` (manual + deadline), `Process` / `Run()`, `Service`, and `Scheduler` (`CronExpression`).
  - Cross-platform IPC via `SharedMemory`, `SystemSemaphore`, `LocalSocket`, and `LocalServer`.
- **Serialization, Compression & Archives (`<Kite/Kite.h>`)**:
  - RFC 8259 `JsonDocument` / `JsonObject` / `JsonArray`, RFC 4180 `CsvDocument`, and XXE-safe `XmlDocument` / `SoapEnvelope`.
  - Pure C++20 `Compression` (Deflate, Zlib, Gzip) with optional `zlib` acceleration and `Archive` (`Pack` / `Unpack`, Zip-Slip protection, optional `libarchive`).
- **Networking, Cryptography, Serial & SQL**:
  - `TcpSocket`, `TcpServer`, `UdpSocket`, OpenSSL `SslSocket`, `HttpClient` (`Get`, `Post`, `Put`, `Patch`, `Delete`), multi-threaded `HttpServer`, `WebSocket`, `WebSocketServer`, `MqttClient`, `SmtpClient` (`SendMail`), `Crypto` (`Hash`, `Cipher`, `PublicKey`, `PrivateKey`), and `SerialPort`.
  - Multi-driver `SqlDatabase` (`QSQLITE`, `QMYSQL` / `QMARIADB`, `QPSQL`) with runtime C ABI loading, transactions, migrations, and typed C++20 DSL.
- **Build-Time Code Generators & Packaging**:
  - CLI generators and CMake helpers (`kite_sql_gen`, `kite_json_gen`, `kite_xml_gen`, `kite_csv_gen`, `kite_settings_gen`).
  - CMake `FetchContent` & `find_package(Kite)` export, `Kite.pri` (qmake), `vcpkg.json`, and `conanfile.py`.
