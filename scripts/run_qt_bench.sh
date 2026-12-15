#!/usr/bin/env bash
set -e
cmake --preset release -DKITE_BUILD_QT_PARITY_TESTS=ON -DKITE_BUILD_EXAMPLES=OFF >/dev/null
cmake --build --preset release --target QtBenchmarkTests StdParityTests -j >/dev/null
./build-release/QtBenchmarkTests

echo ""
echo "--- PART 4: Binary Size & Shared Library Footprint (Release, stripped copies) ---"
cp ./build-release/StdParityTests /tmp/kite_only_bin
cp ./build-release/QtBenchmarkTests /tmp/kite_plus_qt_bin
strip /tmp/kite_only_bin /tmp/kite_plus_qt_bin
echo "Kite-only executable (stripped) : $(stat -c%s /tmp/kite_only_bin) bytes"
echo "Qt+Kite executable (stripped)   : $(stat -c%s /tmp/kite_plus_qt_bin) bytes"
echo "Kite-only external .so deps     :"
ldd /tmp/kite_only_bin | grep -E "Qt|Kite" || echo "  (none - 100% header-only, zero Qt runtime .so)"
echo "QtCore shared library size      :"
ldd /tmp/kite_plus_qt_bin | grep -E "libQt[56]Core\.so" | awk '{print "  " $1 " -> " $3}' | while read -r line; do
    so_path=$(echo "$line" | awk '{print $3}')
    if [ -f "$so_path" ]; then
        real_so=$(readlink -f "$so_path")
        echo "$line ($(stat -c%s "$real_so") bytes)"
    fi
done
rm -f /tmp/kite_only_bin /tmp/kite_plus_qt_bin
