#!/usr/bin/env bash
set -euo pipefail

KEEP_GCDA=0
REPORT_ONLY=0
UNCOVERED_MODE=0
while [ "$#" -gt 0 ]; do
    case "$1" in
        --clean)
            rm -rf build-cov
            shift
            ;;
        --keep)
            KEEP_GCDA=1
            shift
            ;;
        --report-only)
            REPORT_ONLY=1
            KEEP_GCDA=1
            shift
            ;;
        --uncovered)
            UNCOVERED_MODE=1
            shift
            break
            ;;
        *)
            break
            ;;
    esac
done

if [ "$UNCOVERED_MODE" -eq 1 ]; then
    python3 - "$@" <<'PY'
import glob, os, re, sys

headers = sys.argv[1:]
out_dir = "build-cov/gcov_out"
for h in headers:
    files = sorted([
        os.path.join(out_dir, fn) for fn in os.listdir(out_dir)
        if fn.endswith(".gcov") and not fn.endswith("Tests.cpp.gcov")
        and (fn.endswith(f"__{h}.gcov") or fn.endswith(f"#{h}.gcov") or fn == f"{h}.gcov")
    ]) if os.path.isdir(out_dir) else []
    if not files and os.path.isdir(out_dir):
        files = sorted([
            os.path.join(out_dir, fn) for fn in os.listdir(out_dir)
            if fn.endswith(".gcov") and ("#" + h + ".gcov" in fn or "__" + h + ".gcov" in fn)
        ])
    if not files:
        sample = sorted(os.listdir(out_dir))[:5] if os.path.isdir(out_dir) else []
        print(f"=== {h}: brak danych gcov (sample={sample}) ===")
        continue
    hits = {}
    texts = {}
    for p in files:
        with open(p, "r", encoding="utf-8", errors="replace") as f:
            for line in f:
                m = re.match(r"^\s*([0-9]+|#####):\s*([1-9][0-9]*):(.*)$", line)
                if not m:
                    continue
                lno = int(m.group(2))
                hit = 0 if m.group(1) == "#####" else int(m.group(1))
                if hit > hits.get(lno, 0):
                    hits[lno] = hit
                elif lno not in hits:
                    hits[lno] = 0
                texts.setdefault(lno, m.group(3).rstrip())
    uncovered = [lno for lno, v in sorted(hits.items()) if v == 0]
    inst = len(hits)
    exe = inst - len(uncovered)
    pct = (100.0 * exe / inst) if inst else 100.0
    print(f"=== {h} ({exe}/{inst} = {pct:.1f}%, brakuje {len(uncovered)} linii) ===")
    for lno in uncovered:
        print(f"  {lno:>4}: {texts.get(lno, '')}")
PY
    exit 0
fi

if [ "$#" -eq 0 ]; then
    set -- \
        StringTests StringListTests FileTests DateTests TimeTests DateTimeTests TimeZoneTests \
        ByteArrayTests VariantTests DirFileInfoTests SettingsTests SerialPortTests NetworkTests \
        HttpClientTests HttpServerTests SmtpClientTests ThreadTests DebugTests ApplicationTests \
        TextStreamTests TimerTests ProcessTests CsvTests JsonTests UrlTests XmlTests \
        UuidTests RandomGeneratorTests RegularExpressionTests FileSystemWatcherTests StorageInfoTests \
        StandardPathsTests EnvironmentTests CommandLineParserTests LocaleTests LibraryTests \
        WebSocketTests CompressionTests ArchiveTests SharedMemoryTests LocalSocketTests \
        ServiceTests SchedulerTests SqlTests KiteHeaderTests StdParityTests SslSocketTests CryptoTests
fi

if [ "$REPORT_ONLY" -eq 0 ]; then
    echo "==> Konfiguracja presetu CMake 'coverage' (GCC --coverage, KITE_ENABLE_PCH=OFF)..."
    cmake --preset coverage >/tmp/cov_cmake.log 2>&1 || { cat /tmp/cov_cmake.log; exit 1; }

    echo "==> Kompilacja testow..."
    cmake --build --preset coverage --target "$@" -j >/tmp/cov_build.log 2>&1 || { cat /tmp/cov_build.log; exit 1; }

    if [ "$KEEP_GCDA" -eq 0 ]; then
        find build-cov -name '*.gcda' -delete
    fi
    rm -rf build-cov/gcov_out

    echo "==> Uruchamianie CTest..."
    REGEX=$(IFS='|'; echo "$*")
    ctest --preset coverage --output-on-failure -R "^(${REGEX})$"
else
    rm -rf build-cov/gcov_out
fi

if command -v gcovr >/dev/null 2>&1; then
    echo "==> Generowanie raportu gcovr dla include/Kite/..."
    gcovr -r . \
        --object-directory build-cov \
        --filter 'include/Kite/' \
        --exclude-unreachable-branches \
        --print-summary \
        --html-details build-cov/coverage.html
    echo "Raport HTML zapisany w: build-cov/coverage.html"
elif command -v lcov >/dev/null 2>&1; then
    echo "==> Generowanie raportu lcov dla include/Kite/..."
    lcov --capture --directory build-cov --output-file build-cov/raw.info --ignore-errors mismatch,gcov --quiet
    lcov --extract build-cov/raw.info '*/include/Kite/*' --output-file build-cov/cute.info --quiet
    lcov --list build-cov/cute.info
    if command -v genhtml >/dev/null 2>&1; then
        genhtml build-cov/cute.info --output-directory build-cov/html --quiet
        echo "Raport HTML zapisany w: build-cov/html/index.html"
    fi
else
    echo "==> Brak gcovr/lcov — uruchamiam bezposrednio gcov dla include/Kite/*.h:"
    mkdir -p build-cov/gcov_out
    python3 - "$@" <<'PY'
import glob, os, re, subprocess, sys

targets = sys.argv[1:]
gcno_files = []
for t in targets:
    gcno_files.extend(glob.glob(f"build-cov/CMakeFiles/{t}.dir/**/*.gcno", recursive=True))

by_header = {}
out_dir = "build-cov/gcov_out"
for idx, gcno in enumerate(sorted(gcno_files)):
    for f in glob.glob(os.path.join(out_dir, "#*.gcov")):
        os.remove(f)
    subprocess.run(
        ["gcov", "-b", "-p", os.path.abspath(gcno)],
        cwd=out_dir,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        check=False,
    )
    for path in sorted(glob.glob(os.path.join(out_dir, "*include#Kite#*.gcov"))):
        header = path.split("include#Kite#", 1)[1][:-5]
        line_hits = by_header.setdefault(header, {})
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            for line in f:
                m = re.match(r"^\s*([0-9]+|#####):\s*([1-9][0-9]*):", line)
                if not m:
                    continue
                lno = int(m.group(2))
                hit = 0 if m.group(1) == "#####" else int(m.group(1))
                if hit > line_hits.get(lno, 0):
                    line_hits[lno] = hit
                elif lno not in line_hits:
                    line_hits[lno] = 0
        if len(gcno_files) > 1:
            os.replace(path, os.path.join(out_dir, f"{idx:03d}__{header}.gcov"))

total_exec = 0
total_lines = 0
print(f"{'Naglowek (include/Kite/)':<32} {'Wykonane':>10} {'Wszystkie':>10} {'Pokrycie':>10}")
print("-" * 66)
for header in sorted(by_header):
    hits = by_header[header]
    inst = len(hits)
    exe = sum(1 for v in hits.values() if v > 0)
    total_exec += exe
    total_lines += inst
    pct = (100.0 * exe / inst) if inst else 100.0
    print(f"{header:<32} {exe:>10} {inst:>10} {pct:>9.1f}%")
print("-" * 66)
if total_lines:
    print(f"{'RAZEM':<32} {total_exec:>10} {total_lines:>10} {100.0 * total_exec / total_lines:>9.1f}%")
PY
fi
