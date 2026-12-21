# Filesystem Pipelines, File Watching, Processes & Dynamic Libraries (`File`, `Dir`, `Watch`, `Process`, `Library`)

Kite replaces verbose C++ `<filesystem>`, `std::ifstream`, `fork`/`exec`, `CreateProcess`, and `dlopen`/`LoadLibrary` boilerplate with concise, declarative, cross-platform APIs in `<Kite/Core.h>`:

- **`Kite::File`** (`#include <Kite/File.h>`) — One-line file reads/writes (`readText`, `writeText`, `readAll`, `writeLine`), atomic file replacement (`replaceAtomic`), and zero-copy forward/reverse chunked `lineViews()` pipelines.
- **`Kite::Dir` & `FileInfo`** (`#include <Kite/Dir.h>`) — Declarative directory traversal (`walk()`), predicate filtering (`where(Item...)`), batch copy/removal (`copyTo`, `removeAll`) with `CancelToken` deadlines, and recursive directory removal.
- **`Kite::Watch` & `FileSystemWatcher`** (`#include <Kite/Dir.h>`) — Native OS file/directory monitoring (`inotify` on Linux, `kqueue` on macOS, `ReadDirectoryChangesW` on Windows) with event filtering (`FileChange::Modified`, `NameFilters`) and lambda callbacks.
- **`Kite::Process` & `Kite::Run`** (`#include <Kite/Process.h>`) — Cross-platform child process execution with `Args`, `WorkDir`, `Env`, `StdIn`, `Timeout` / `CancelToken`, process piping (`pipeTo`), streaming output callbacks, and process-tree termination.
- **`Kite::Library`** (`#include <Kite/Library.h>`) — Cross-platform shared library loader (`.so` / `.dylib` / `.dll`) with typed `resolve<Sig>("symbol")` and one-line `tryCall<Sig>(...)`.

---

## 1. Zero-Copy File & Log Pipelines (`Kite::File`)

`File::lineViews()` reads multi-gigabyte log files in 16 KiB pages and yields `StringView` slices without heap-allocating a `String` per line. Combined with `.reversed()`, `.skipWhile()`, and `.takeWhile()`, you can scan the tail of a 5 GB log file in microseconds:

```cpp
#include <Kite/Core.h>

int main()
{
    // 1. Read recent log lines from the end of a huge file until date changes
    StringList todayLogs = File::lineViews("/var/log/app.log")
        .reversed()
        .takeWhile(Item.startsWith("2026-12-21"))
        .toList();

    // 2. Extract only [ERROR] lines to a separate file without loading the input into RAM
    File::lines("/var/log/app.log")
        .where(Item.contains("[ERROR]"))
        .writeTo("errors_today.log");

    // 3. Slice a specific INI section declaratively
    StringList dbLines = File::lineViews("settings.ini")
        .skipWhile(Item != "[Database]")
        .skip(1)
        .takeWhile(not Item.startsWith("["))
        .where(not Item.isEmpty() and not Item.startsWith("#"))
        .toList();

    // 4. Atomic file write (writes temp file + fsync + atomic rename)
    File::writeTextAtomic("config.json", R"({"version":2})");
    return 0;
}
```

---

## 2. Declarative Directory Queries & Batch Operations (`Kite::Dir`)

`Dir::walk()` traverses directory trees lazily and supports predicate filtering (`where`), total byte aggregation (`totalSize`), batch copying (`copyTo`), and deadline-bounded cleanup (`removeAll`):

```cpp
#include <Kite/Core.h>
using namespace Kite::Literals;

int main()
{
    // 1. Sum sizes of all C++ headers under include/
    const uint64 totalHeaderBytes = Dir("include").walk({"*.h"}, Dir::Files).totalSize();
    println("Total header bytes: {} B", totalHeaderBytes);

    // 2. Copy headers larger than 10 KiB with a 5-second cooperative deadline
    auto copyStats = Dir("include").walk({"*.h"}, Dir::Files)
        .where(Item.size() > 10 * KB)
        .copyTo("dist/include/", Overwrite{true}, CancelToken::withTimeout(5_s));
    println("Copied {} files ({} bytes)", copyStats.count, copyStats.bytes);

    // 3. Remove stale temporary artifacts matching a predicate
    auto cleanStats = Dir("build/").walk()
        .where(Item.isFile() and (Item.name().endsWith(".tmp") or Item.name().endsWith(".bak")))
        .removeAll();
    println("Removed {} temporary files", cleanStats.count);

    return 0;
}
```

---

## 3. Live File & Directory Watching (`Kite::Watch` / `FileSystemWatcher`)

`Watch(...)` sets up a background `FileSystemWatcher` in a single expression with event type filters (`FileChange::Created`, `FileChange::Modified`, `FileChange::Removed`) and wildcard `NameFilters`:

```cpp
#include <Kite/Core.h>

int main()
{
    auto watcher = Watch(
        "conf.d/",
        FileChange::Modified | FileChange::Created,
        NameFilters{"*.conf", "*.json"},
        [](const String& path, FileChange change) {
            println("Config changed: {} (event={})", path, static_cast<int>(change));
        }
    );

    // Or manage multiple paths explicitly with FileSystemWatcher
    FileSystemWatcher fsw;
    fsw.addPath("server.conf");
    fsw.addPath("certs/fullchain.pem");
    fsw.onFileChanged([](const String& changedPath) {
        println("Watched file updated: {}", changedPath);
    });

    return 0;
}
```

---

## 4. Child Processes & Declarative `Kite::Run(...)` (`Kite::Process`)

`Kite::Run(...)` executes external commands safely (without shell-injection vulnerabilities) using strongly typed arguments (`Args`, `WorkDir`, `Env`, `StdIn`, `Timeout`). For long-running or piped processes, use `Kite::Process` directly:

```cpp
#include <Kite/Core.h>
using namespace Kite::Literals;

int main()
{
    // 1. One-line declarative execution with timeout and working directory
    ProcessResult gitRes = Kite::Run(
        "git",
        Args{"log", "-n", "5", "--oneline"},
        WorkDir{"."},
        Timeout{5_s}
    );

    if (gitRes.ok())
        println("Recent commits:\n{}", gitRes.outputText());
    else
        eprintln("git failed (exit {}): {}", gitRes.exitCode, gitRes.errorText());

    // 2. Feed stdin to an external tool
    ProcessResult grepRes = Kite::Run(
        "grep",
        Args{"-i", "error"},
        StdIn{"INFO: boot\nERROR: sensor timeout\nINFO: recovered\n"},
        Timeout{2_s}
    );
    println("Matched line: {}", grepRes.outputText().trimmed());

    // 3. Streaming stdout/stderr callbacks for long-running builds
    Process buildProc;
    buildProc.setProgram("cmake");
    buildProc.setArguments({"--build", "build", "-j"});
    buildProc.onReadyReadStandardOutput([](ByteArrayView chunk) {
        print("{}", chunk.toStringView());
    });
    buildProc.start();
    buildProc.waitForFinished(60000);

    return 0;
}
```

---

## 5. Cross-Platform Dynamic Libraries (`Kite::Library`)

`Kite::Library` resolves `.so`, `.dylib`, or `.dll` modules across platform naming conventions (`libfoo.so`, `libfoo.dylib`, `foo.dll`) and provides type-safe function pointer resolution via `resolve<Signature>()` and `tryCall<Signature>()`:

```cpp
#include <Kite/Core.h>

int main()
{
    // 1. One-shot safe call if library and symbol exist
    auto version = Library::tryCall<const char*()>("sqlite3", "sqlite3_libversion");
    if (version)
        println("Loaded SQLite runtime version: {}", *version);

    // 2. Persistent Library handle with multiple bound symbols
    Library plugin("vision_plugin");
    if (!plugin.load())
    {
        eprintln("Plugin load failed: {}", plugin.errorString());
        return 1;
    }

    using ProcessFrameFn = int (*)(const uint8*, int, int);
    if (auto fn = plugin.resolve<ProcessFrameFn>("process_frame"))
    {
        const int detections = fn(nullptr, 1920, 1080);
        println("Detections: {}", detections);
    }

    plugin.unload();
    return 0;
}
```
