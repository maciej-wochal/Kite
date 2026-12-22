# Data Types and Conversions Guide in Kite C++20

This document defines the standard for choosing data types in the **Kite** library as well as in applications built with Kite, **STL**, and third-party libraries (such as **OpenCV**). The goal is to preserve the readability and ergonomics familiar from **Qt 5/6** while eliminating unnecessary casts and conversion overhead.

---

## 1. Integer and Size Types

Throughout Kite's public API, we avoid raw `std::int*_t`, `std::uint*_t`, `std::size_t`, and `std::ptrdiff_t` types. Instead, we use concise aliases defined in `<Kite/Containers.h>` (automatically exported by `<Kite/Core.h>` and `<Kite/Kite.h>`):

| Kite Type | C++ Definition | Qt Equivalent | Use Case |
| :--- | :--- | :--- | :--- |
| `int8` / `uint8` | `std::int8_t` / `std::uint8_t` | `qint8` / `quint8` | Raw bytes, image/network buffers, hardware registers |
| `int16` / `uint16` | `std::int16_t` / `std::uint16_t` | `qint16` / `quint16` | Network ports (`uint16`), PCM audio, binary protocols |
| `int32` / `uint32` | `std::int32_t` / `std::uint32_t` | `qint32` / `quint32` | Protocol counters, error codes, CRC32 checksums |
| `int64` / `uint64` | `std::int64_t` / `std::uint64_t` | `qint64` / `quint64` | **I/O Layer** (file sizes, bytes read/written, timestamps) |
| `uint` | `unsigned int` | `uint` | Bit flags, general unsigned indices |
| `sizetype` | `std::size_t` | `qsizetype` | **In-memory container sizes and indices** (`List`, `String`, `ByteArray`) |
| `int` | `int` | `int` | Thread counts (`ThreadPool`), HTTP status codes, small values |

### Why sizetype (Containers) vs int64 (I/O)?
1. **Containers and views (`sizetype == std::size_t`):**
   Unlike Qt 6 (where `qsizetype` is a signed `ptrdiff_t`), `sizetype` in Kite is an exact alias for `std::size_t`. As a result, `list.size()`, `bytes.size()`, and `str.length()` interoperate **without casts and without `-Wsign-compare` warnings** with standard containers (`std::span`, `std::vector`) and external libraries (such as OpenCV).
   Missing matches in search methods (`indexOf`, `lastIndexOf`) are signaled via the `npos` constant (`sizetype(-1)`).
2. **Files, sockets, and serial ports (`int64`):**
   I/O layer methods (`File::size()`, `bytesAvailable()`, `read()`, `write()`) use the signed `int64` type because they must signal errors with `-1` (identical to `qint64` in `QIODevice`) and support files larger than 4 GB even on 32-bit architectures.

---

## 2. Text and Binary Data (String vs ByteArray)

| Type | Memory Ownership | Encoding / Role | When to Use |
| :--- | :--- | :--- | :--- |
| `String` | Owning (`std::string`) | Native **UTF-8** | Storing and mutating text, paths, JSON/XML, UI |
| `StringView` | Non-owning view (`std::string_view`) | Native **UTF-8** | Read-only function parameters (`void parse(StringView text)`) |
| `ByteArray` | Owning (`List<uint8>`) | Raw bytes (`uint8`) | Network packets, compression, cryptography, binary files |
| `ByteArrayView` | Non-owning view | Raw bytes (`const char*`) | Zero-allocation binary parameters (`Hash::sha256(ByteArrayView)`) |
| `SecureByteArray` | Owning (zeroed in `~dtor`) | Raw bytes (sensitive) | Cryptographic keys, passwords, session tokens |

### Parameter Passing Rules (The 95% Rule)
* **Default to StringView / ByteArrayView:** This is the simplest, canonical choice for most functions accepting text or raw bytes (`void log(StringView msg)`, `bool open(StringView path)`). It accepts string literals `"..."`, `String`, `ByteArray`, `.sliced(...)` views, and `std::string_view` in a single signature without heap allocations.
* **Two simple exceptions:**
  * **Complex non-view types** (`List`, `Map`, `JsonObject`, `Url`, `DateTime`) → pass by `const T&`.
  * **Large buffers taken by ownership** (e.g., `ByteArray` attachments or message bodies in `MailMessage`) → accept by value `T` and move with `std::move(...)` to avoid copies when invoked with an rvalue (`std::move(bytes)`).
* **Explicit text ↔ bytes boundary (zero-copy & owning):**
  * Zero-copy views: `bytes.toStringView()` (`ByteArray` / `ByteArrayView` → `StringView`) and `str.toByteArrayView()` (`String` / `StringView` → `ByteArrayView`, deleted for rvalues).
  * Owning conversions: `str.toByteArray()` / `view.toByteArray()` and `bytes.toString()` / `view.toString()`.
  * The `ByteArray(const char*)` constructor is `explicit`, preventing accidental treatment of string literals as raw byte buffers without an explicit decision.

---

## 3. Containers, 2D Views, and Result

| Kite Type | Qt / C++ Equivalent | STL Equivalent | Practical Notes |
| :--- | :--- | :--- | :--- |
| `List<T>` | `QList<T>` / `QVector<T>` | `std::vector<T>` | Contiguous memory (`data()`, `constData()`, `asSpan()`, `subspan()`, `sliced()`) |
| `Array<T, N>` | `std::array<T, N>` | `std::array<T, N>` | Fixed-size stack array (`size()`, `fill()`, `data()`) |
| `Span<T>` | `QSpan<T>` | `std::span<T>` | Lightweight 1D view over contiguous memory (`uint8`, pixels, frames) |
| `Span2D<T>` | — | `std::mdspan` (2D) | Strided 2D view (`width()`, `height()`, `strideBytes()`, `row(y)`, `subrect()`) |
| `RingBuffer<T, N>` | `QContiguousCache` | — | Allocation-free ring buffer (stack `N > 0` or dynamic; alias `ByteRingBuffer`) |
| `Map<K, V>` | `QMap<K, V>` | `std::map<K, V>` | Ordered key-value dictionary (`equalRange()`, `unite()`, `lowerBound()`) |
| `HashMap<K, V>` | `QHash<K, V>` | `std::unordered_map<K, V>` | Hash map with pointer/reference stability |
| `FlatHashMap<K, V>` | `absl::flat_hash_map` | — | High-speed open-addressing hash table with *zero-copy* lookup (`StringView`) |
| `Set<T>` / `HashSet<T>` | `QSet<T>` | `std::unordered_set<T>` | Set of unique elements (`unite()`, `intersect()`, `subtract()`) |
| `FlatHashSet<T>` | `absl::flat_hash_set` | — | Cache-friendly open-addressing hash set |
| `Pair<A, B>` | `QPair<A, B>` | `std::pair<A, B>` | Value pair + helper `makePair(a, b)` |
| `Variant` | `QVariant` | `std::variant` | Dynamic value type with `fromValue<T>()`, `value<T>()`, `toDateTime()`, `toUrl()`, `toUuid()` |
| `Result<T, E>` | — | `std::expected<T, E>` | Exception-free error handling (`map()`, `andThen()`, `orElse()`, C++23 interop) |

---

## 4. Integration with STL and OpenCV (`<Kite/OpenCV.h>`)

Kite is designed so it never builds a wall around standard C++ or image/data processing libraries. OpenCV integration lives in an opt-in header **`<Kite/OpenCV.h>`** (not pulled in by `<Kite/Kite.h>` or `<Kite/Core.h>`), so builds without OpenCV pay zero compile-time overhead and require no preprocessor macros (in `qmake`, add `CONFIG += kite_opencv`):

```cpp
#include <Kite/OpenCV.h>

// 1. Wrapping a ByteArray buffer in cv::Mat (zero-copy)
ByteArray frameBuffer(width * height * 3, 0);
cv::Mat image = matFromBuffer(frameBuffer, height, width, CV_8UC3);

// 2. Zero-copy Span<uint8>, Span2D<uint8> (strided, ROI-safe), and ByteArrayView over cv::Mat
Span<uint8> rawPixels = toSpan(image);
Span2D<uint8> planeView = toSpan2D(image);
ByteArrayView view = toByteArrayView(image);
ByteArray roiCopy = toByteArray(image(cv::Rect(0, 0, 16, 16)));

// 3. Multi-channel SharedMemory IPC for cv::Mat frames (handles non-continuous ROIs)
SharedMemory shm("CameraStream");
shm.create(4 * 1024 * 1024);
writeMat(shm, image, "CameraFront");

cv::Mat received;
readMat(shm, received, "CameraFront", Timeout(50));

// 4. Kite views (.view()) vs explicit transition to STL (.toStdStringView())
String path = "/tmp/frame.png";
StringView kiteView = path.view();                 // Kite-native view (zero-copy)
std::string_view stdView = path.toStdStringView(); // explicit transition to STL
```

---

## 5. Time Conventions (`Timeout`, `timeoutMs` vs `msecs`)

* **`Kite::Timeout` (e.g., `Timeout{5000}`):** Recommended type in high-level declarative calls (`Kite::Get`, `Kite::Post`, `Kite::Run`, `Kite::SendMail`, `HttpServer` routes).
* **`int timeoutMs`:** Standard parameter name in Kite extension methods (`read(sizetype maxSize, int timeoutMs)`).
* **`int msecs`:** Preserved in methods mirroring Qt APIs 1:1 (`Timer::start(int msecs)`, `waitForReadyRead(int msecs)`, `waitForBytesWritten(int msecs)`).

---

## 6. UTF-8 Handling (`String`, `chars()`, `Locale`) and Deliberate Non-ICU Boundaries

`String` and `StringView` store text in native **UTF-8** without depending on the external ICU library (~30 MB of data tables). To preserve $O(1)$ complexity for network, file, and JSON/SQL operations, default indexing (`size()`, `sliced()`, `indexOf()`) operates on byte offsets, while Unicode code-point operations are exposed explicitly:

* **Unicode character view (`s.chars()`):** Zero-copy `Utf8CharView` iterating over complete UTF-8 code points (`1–4` bytes, including emoji) with full `TextViewRangeBase` pipeline support:
  * `s.chars().at(charIndex)`, `s.chars()[i]`, `s.chars().atByte(bytePos)`, `s.chars().first()`, `s.chars().last()`
  * `s.chars().left(n)`, `s.chars().right(n)`, `s.chars().sliced(charPos, charCount)` and shorthands `s.leftChars(n)`, `s.rightChars(n)`, `s.slicedChars(pos, count)`
  * `s.chars().indexOf(...)` and `s.chars().lastIndexOf(...)` (returning Unicode code-point indices)
  * Declarative pipelines & terminals: `s.chars().where(Item.isLetter()).join()`, `s.chars().count(Item.isLetter())`, `.any(...)`, `.all(...)`, `.toList()`
* **Unicode transformations and classification:**
  * `toUpper()`, `toLower()`, `capitalized()`, `reversed()`, `leftJustified()`, `rightJustified()`, `trimmed()` (also handles non-breaking space `U+00A0`), `charCount()`, `isValidUtf8()`
  * Full `CaseInsensitive` support (`contains`, `startsWith`, `endsWith`, `indexOf`, `lastIndexOf`, `replace`, `remove`, `split`, `matchesWildcard`) for European languages (including Polish, German, French, Czech, Scandinavian, Turkish `İ`/`ı`), Greek, and Cyrillic
  * Single-character classification on `StringView`: `isLetter()` (Latin, Greek, Cyrillic, Hebrew `U+0590..U+05FF`, Arabic/Persian `U+0600..U+06FF`), `isDigit()`, `isAlphaNumeric()`, `isSpace()`
* **Locale-sensitive rules (`Locale` and `StringList::sort`):**
  * `Locale::toUpper(text)` and `Locale::toLower(text)` — maps `'i'` $\leftrightarrow$ `'İ'` and `'I'` $\leftrightarrow$ `'ı'` for Turkish and Azerbaijani (`tr` / `az`)
  * `Locale::compare(a, b)`, `words.sort(locale, SortOrder)`, and `words.sorted(locale, SortOrder)` (`AscendingOrder` / `DescendingOrder`) — dictionary collation supporting diacritical marks
  * `Locale::isRightToLeft()`, `Locale::isLeftToRight()`, `Locale::htmlDirection()` (`"rtl"` / `"ltr"`), `Locale::code()` (e.g., `"pl-PL"`), `Locale::toString()`, and `Variant::toLocale()`

### Deliberate Boundaries of the Non-ICU Model
1. **German `ß` → `SS`:** `String("Straße").toUpper()` correctly returns `"STRASSE"`, whereas the reverse `"STRASSE".toLower()` returns `"strasse"` (both forms are valid in German, and restoring `ß` from `SS` unambiguously is impossible without a dictionary).
2. **Grapheme clusters (ZWJ sequences and NFD combining marks):** `charCount()` and `chars()` count individual Unicode code points, so multi-code-point emoji sequences (e.g., `👨‍👩‍👧‍👦`) or decomposed NFD accents (`e` + `\u0301`) are treated as multiple code points.
3. **Unicode normalization (NFC / NFD / NFKC):** Equality comparison (`==`) compares UTF-8 bytes directly without automatic canonical normalization.

---

## 7. Lazy View Pipelines & Choosing Between `lineViews().rows()`, `CsvDocument`, and `SqlDatabase`

Kite provides composable, zero-allocation lazy pipelines on `File::lineViews(...)` and `StringView::splitView(...)` using declarative `Item` predicates and projections.

### Pipeline Stage Ordering
Pipeline stages execute left-to-right during iteration, so **filtering must precede column projection**:

```cpp
// Recommended order: Source -> Header mapping -> Filter -> Paging -> Projection -> Terminal
for (auto [name, x] : File::lineViews("data.csv")
         .rows(",")
         .where(Item["X"].toDouble() > 2.0)
         .select(Item["name"], Item["X"].toDouble())
         .skip(1)
         .limit(10))
{
    println("{} -> {}", name, x);
}
```

1. **`.rows(",")` / `.splitView(",")` / `.splitViewAny("/\\")` / `.lineViews()`:** Parses headers once (for `.rows(...)`) and yields non-owning `StringView` / `RowView` elements lazily (for single key-value cuts, use `splitOnce(...)` / `splitOnceAny(...)`).
2. **`.where(...)` / `.trimmed()` / `.takeWhile(...)` / `.skipWhile(...)`:** Evaluates predicates against full `RowView` / `StringView` elements (including `Item["col"]` and `Item.index`) before projecting columns.
3. **`.skip(n)` / `.limit(n)`:** Skips or stops reading from disk immediately once `n` matching items are produced.
4. **Materialization terminals:** `.toList()` (`StringList` / `List<T>`), `.join(sep = {})` (`String`), `.first()`, `.last()`, `.at(idx)`, `.count(...)`, `.any(...)`, and `.all(...)`.
4. **`.select(proj1, proj2, ...)`:** Narrows each element to a single value or `std::tuple` (must appear **after** `.where(...)`).
5. **Terminals (`.toList()`, `.first()`, `.count()`, `.any()`, `.all()`, `.sum()`, `.avg()`, `.min()`, `.max()`):** Materialize or aggregate results in a single streaming pass.

### Choosing the Right Tabular Tool

| Tool | Memory Model | Best Use Case | Trade-offs |
| :--- | :--- | :--- | :--- |
| **`File::lineViews().rows(",")`** | **Zero-allocation streaming** (1 line in RAM) | Filtering, projecting, and aggregating (`sum`, `avg`, `count`) large flat CSV/TSV/log files | Single-line records only; no multiline quoted fields or relational joins |
| **`CsvDocument`** | **Full in-memory DOM** (`List<CsvRow>`) | Strict **RFC 4180** CSVs with quoted multiline cells, escaping, and random-access editing | Loads the entire file into memory |
| **`SqlDatabase` / `SqlQuery`** | **Relational engine** (SQLite / MySQL / PostgreSQL) | Multi-table `JOIN`, `GROUP BY`, complex `ORDER BY`, transactions, and indexed lookups | Requires schema/database setup (`:memory:` SQLite or external DB) |

---

## 8. Automated Verification (`StdUsageAudit`)

The repository includes an automated **`StdUsageAudit`** test (`scripts/std_audit.py` + `scripts/std_audit_rules.json`), executed as part of `ctest`. It ensures that raw STL types (`std::string`, `std::vector`, `std::int64_t`, `std::filesystem`, etc.) do not appear in headers, tests, or examples wherever idiomatic **Kite** equivalents exist.
