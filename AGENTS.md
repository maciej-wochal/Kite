# AGENTS.md — Project Guidelines for AI Agents (Kite C++20)

This file defines the canonical architecture, code style, security rules, and development workflow in the **Kite** repository. It applies to both the local repository agent and external AI coding assistants (Claude Code, Codex, Cursor, Windsurf, Aider).

---

## 1. Architecture & Core Philosophy
- **100% Header-Only C++20**: All library code lives in `include/Kite/*.h`. Do not create `.cpp` files inside `include/Kite/`.
- **Zero Required External Dependencies**: All code must compile in standard C++20 without OpenSSL, zlib, libarchive, or SQL client libraries (support for these libraries is optional behind `KITE_ENABLE_SSL`, `KITE_ENABLE_ZLIB`, `KITE_ENABLE_LIBARCHIVE`, `KITE_ENABLE_SQLITE`, `KITE_ENABLE_MYSQL`, `KITE_ENABLE_POSTGRES`).
- **Cross-Platform (Linux, macOS, Windows)**:
  - The internal path separator across the entire API (`Dir`, `FileInfo`, `File`, `Archive`) is always `/` (`generic_string()`).
  - At the OS boundary, use `Dir::toNativeSeparators()` / `Dir::fromNativeSeparators()` and `std::filesystem::path`.
  - Wrap tests relying on POSIX tools (`/bin/sh`, `/bin/sleep`, `openpty`) in `#if !defined(_WIN32)`.
- **Single Entry Point**: Applications include `#include <Kite/Kite.h>` (or `#include <Kite/Core.h>` for lightweight core utilities without networking/SQL/TLS). Every new public type or function in `namespace Kite` must have a corresponding `using Kite::...;` declaration in `Core.h` or `Kite.h` (inside `#ifndef KITE_NO_GLOBAL_USING`).

---

## 2. Canonical Kite Types & Idioms (Instead of Raw STL)
Detailed rules on type selection and STL/OpenCV interop are documented in [`docs/DATA_TYPES.md`](docs/DATA_TYPES.md). In library code, tests, and examples, prefer native Kite types:
- **Integer & Size Types**: `int8`, `uint8`, `int16`, `uint16`, `int32`, `uint32`, `int64`, `uint64`, `uint`, `sizetype` (`std::size_t` for in-memory containers), `int64` (for I/O layers returning `-1` on error).
- **Text & Bytes**: `String` (native UTF-8), `StringView`, `StringList`, `StringListView`, `ByteArray`, `ByteArrayView`, `ByteArrayList`, `SecureByteArray` (for secrets/keys — zeroes memory in its destructor). Default to `StringView` / `ByteArrayView` for read-only function parameters (exceptions: `const T&` for complex structs without a view type, and by-value + `std::move(...)` for large buffers taken by ownership).
- **Containers**: `List<T>`, `Set<T>`, `HashSet<T>`, `FlatHashSet<T>`, `Map<K, V>`, `HashMap<K, V>`, `FlatHashMap<K, V>`, `RingBuffer<T, N>`, `Span<T>`, `Span2D<T>`.
- **Concurrency & Time**: `Thread`, `ThreadPool`, `ThreadGroup`, `Mutex`, `RecursiveMutex`, `MutexLocker`, `WaitCondition`, `AtomicInt`, `AtomicBool`, `Timer`, `ElapsedTimer`, `Timeout{ms}`.
- **Logical & Bitwise Operators**:
  - In library headers, tests, and tools (`include/Kite/`, `tests/`, `tools/`): use standard C++ symbolic operators `!`, `&&`, `||` (do not use `not`, `and`, `or`, `bitand`, `bitor`).
  - In examples (`examples/`): use alternative logical keywords `not`, `and`, `or` (instead of `!`, `&&`, `||`), while always using `&` and `|` for bitwise operations (never `bitand`, `bitor`).
- **Declarative `Requests` / `CPR`-Style API** (variadic functions with strongly-typed options):
  - HTTP/HTTPS: `Get`, `Post`, `Put`, `Patch`, `Delete` (`Timeout`, `Body`, `Header`, `Parameters`, `Payload`, `Multipart`, `Cookies`, `Authentication`, `Bearer`, `Proxy`, `DownloadTo`, `UploadFrom`).
  - Processes: `Run(program, Args{...}, WorkDir{...}, Env{...}, StdIn{...}, Timeout{...})`.
  - SMTP Email: `SendMail(SmtpHost{...}, SmtpPort{...}, SmtpAuth{...}, From{...}, To{...}, Subject{...}, TextBody{...}, Attachment{...})`.
  - Serial Port: `OpenSerial(portName, BaudRate{...}, SerialPort::Data8, SerialPort::NoParity, SerialPort::OneStop, SerialMode{...})`.
  - Archives: `Pack(archivePath, Source{...}, Exclude{...}, IncludeHidden{...}, Archive::TarGz)` and `Unpack(archivePath, Destination{...}, MaxUnpackedSize{...})`.

---

## 3. Security Rules (Mandatory for Every PR / Commit)
1. **OOM / DoS Protection**: Never pre-allocate (`reserve()`) a large buffer solely based on an untrusted network header (`Content-Length`) before receiving data — grow incrementally (e.g., max 64 KB initially).
2. **Parser Limits**: JSON, XML, CSV, decompression, and archive parsers must enforce configurable input/output size limits and maximum nesting depth.
3. **Path Traversal Protection (Zip Slip / Symlink Traversal)**: Before creating directories (`mkpath`) during archive extraction, validate relative and canonical paths (`std::filesystem::weakly_canonical`).
4. **Secure IPC & Socket Files**: Before unlinking an existing path in `LocalServer::listen`, verify `S_ISSOCK(st.st_mode)`; create `shm_open` and `semget` objects with `0600` permissions and `O_CLOEXEC`.
5. **No Secret Leaks**: Store keys and passwords in `SecureByteArray`, compare secrets in constant time (`CRYPTO_memcmp`), and keep TLS/SMTP certificate and SNI verification enabled by default.

---

## 4. Development Workflow & Verification
1. **Small, Atomic Changes**: Edit at most 1–3 related files per step.
2. **Pre-Commit Verification**: Always build the project (`cmake --build build`) and run the full test suite (`ctest --test-dir build --output-on-failure`, including `StdUsageAudit`) with zero compiler warnings (`-Wall -Wextra -Wpedantic`).
3. **Unit Tests**: Add unit tests in `tests/<Module>Tests.cpp` for every new feature or security fix (including negative tests for malformed inputs and limits).
4. **Task Synchronization**: Track active work in `.agent/tasks.md` (local agent workspace, excluded from Git).
5. **Code Coverage**: Measure header coverage for `include/Kite/` using `./scripts/run_coverage.sh` (which uses the `coverage` CMake preset in `build-cov` with `KITE_ENABLE_PCH=OFF`). You can pass specific test suite names (e.g., `./scripts/run_coverage.sh SqlTests DateTimeTests`) as well as flags `--clean` (rebuild from scratch), `--keep` (preserve existing `.gcda` data to accumulate coverage across multiple runs), and `--report-only` (generate a combined report from existing `.gcda` files without recompiling or re-running tests).
6. **Tool Naming in Descriptions**: In prose descriptions and examples, refer to agent tools using backticked names (e.g., `build`, `ctest`, `git_status`) rather than literal invocation tags unless executing them immediately.
7. **Built-in Tools Over Ad-Hoc Scripts**: Prefer built-in agent/project tools (`build`, `ctest`, `git_status`, `read`, `grep`, `backups`) instead of creating temporary helper scripts.
