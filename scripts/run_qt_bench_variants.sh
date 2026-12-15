#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

MODE="${1:-all}"
QT_O3_PREFIX="${2:-${KITE_QT_O3_PREFIX:-}}"
QT_O3_NATIVE_PREFIX="${3:-${KITE_QT_O3_NATIVE_PREFIX:-}}"
OUT_DIR="$ROOT_DIR/.agent/bench_variants"
mkdir -p "$OUT_DIR"

NPROC="$(nproc 2>/dev/null || echo 4)"
GENERATOR="Unix Makefiles"
if command -v ninja >/dev/null 2>&1; then
    GENERATOR="Ninja"
fi

QT_SYS_VER="$(qmake -query QT_VERSION 2>/dev/null || qmake6 -query QT_VERSION 2>/dev/null || echo "5.15.3")"

measure_footprint() {
    local build_dir="$1"
    local ld_path="${2:-}"
    local tmp_kite="/tmp/kite_only_bin_$$"
    local tmp_qt="/tmp/kite_plus_qt_bin_$$"
    cp "$build_dir/StdParityTests" "$tmp_kite"
    cp "$build_dir/QtBenchmarkTests" "$tmp_qt"
    strip "$tmp_kite" "$tmp_qt"
    echo "--- Binary Size & Shared Library Footprint (stripped) ---"
    echo "Kite-only executable (stripped) : $(stat -c%s "$tmp_kite") bytes"
    echo "Qt+Kite executable (stripped)   : $(stat -c%s "$tmp_qt") bytes"
    echo "Kite-only external .so deps     :"
    ldd "$tmp_kite" | grep -E "Qt|Kite" || echo "  (none - 100% header-only, zero Qt runtime .so)"
    echo "QtCore shared library size      :"
    LD_LIBRARY_PATH="$ld_path" ldd "$tmp_qt" | grep -E "libQt[56]Core\.so" | awk '{print "  " $1 " -> " $3}' | while read -r line; do
        so_path=$(echo "$line" | awk '{print $3}')
        if [ -f "$so_path" ]; then
            real_so=$(readlink -f "$so_path")
            echo "$line ($(stat -c%s "$real_so") bytes)"
        fi
    done
    rm -f "$tmp_kite" "$tmp_qt"
}



run_variant() {
    local var_id="$1"
    local label="$2"
    local cxx_flags="$3"
    local qt_prefix="${4:-}"
    local report_path="$5"
    local build_dir="$ROOT_DIR/build-bench-$var_id"

    echo ">>> Building & running $label ..."

    local cmake_args=(
        -G "$GENERATOR"
        -B "$build_dir"
        -S "$ROOT_DIR"
        -DCMAKE_BUILD_TYPE=Release
        "-DCMAKE_CXX_FLAGS_RELEASE=$cxx_flags -DNDEBUG"
        -DKITE_BUILD_QT_PARITY_TESTS=ON
        -DKITE_BUILD_EXAMPLES=OFF
        "-DKITE_BENCH_VARIANT_LABEL=$label"
    )
    if [ -n "$qt_prefix" ]; then
        cmake_args+=("-DCMAKE_PREFIX_PATH=$qt_prefix")
    fi

    cmake "${cmake_args[@]}" >/dev/null
    cmake --build "$build_dir" --target QtBenchmarkTests StdParityTests -j"$NPROC" >/dev/null

    local ld_path=""
    if [ -n "$qt_prefix" ]; then
        ld_path="$qt_prefix/lib"
    fi

    {
        LD_LIBRARY_PATH="$ld_path" "$build_dir/QtBenchmarkTests"
        echo ""
        measure_footprint "$build_dir" "$ld_path"
    } | tee "$report_path"
}

case "$MODE" in
    A|a|all)
        run_variant "varA" "Variant A: Kite (-O2) vs Ubuntu System Qt $QT_SYS_VER (-O2)" "-O2" "" "$OUT_DIR/variant_a.txt"
        ;;
esac

case "$MODE" in
    B|b|all)
        if [ -n "$QT_O3_PREFIX" ]; then
            run_variant "varB" "Variant B: Kite (-O3) vs Local Qt $QT_SYS_VER (-O3)" "-O3" "$QT_O3_PREFIX" "$OUT_DIR/variant_b.txt"
        else
            run_variant "varB" "Variant B: Kite (-O3) vs Installed Qt $QT_SYS_VER" "-O3" "" "$OUT_DIR/variant_b.txt"
        fi
        ;;
esac

case "$MODE" in
    C|c|all)
        if [ -n "$QT_O3_NATIVE_PREFIX" ]; then
            run_variant "varC" "Variant C: Kite (-O3 -march=native) vs Local Qt $QT_SYS_VER (-O3 -march=native)" "-O3 -march=native" "$QT_O3_NATIVE_PREFIX" "$OUT_DIR/variant_c.txt"
        else
            run_variant "varC" "Variant C: Kite (-O3 -march=native) vs Installed Qt $QT_SYS_VER" "-O3 -march=native" "" "$OUT_DIR/variant_c.txt"
        fi
        ;;
esac

if [ -f "$OUT_DIR/variant_a.txt" ] || [ -f "$OUT_DIR/variant_b.txt" ] || [ -f "$OUT_DIR/variant_c.txt" ]; then
    python3 "$ROOT_DIR/scripts/summarize_qt_bench.py" \
        "$OUT_DIR/variant_a.txt" \
        "$OUT_DIR/variant_b.txt" \
        "$OUT_DIR/variant_c.txt" | tee "$OUT_DIR/summary.txt"
fi
