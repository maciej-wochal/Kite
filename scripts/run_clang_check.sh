#!/usr/bin/env bash
set -e
CLANG_BIN=""
for cand in clang++-18 clang++-17 clang++-16 clang++-15 clang++-14 clang++; do
    if command -v "$cand" >/dev/null 2>&1; then
        CLANG_BIN="$cand"
        break
    fi
done
if [ -z "$CLANG_BIN" ]; then
    echo "No clang++ compiler found"
    exit 1
fi
EXTRA_CXX=""
EXTRA_B=""
EXTRA_LD=""
for gcc_ver in 13 12 11; do
    if [ -f "/usr/lib/gcc/x86_64-linux-gnu/$gcc_ver/libstdc++.so" ] || [ -f "/usr/lib/gcc/x86_64-linux-gnu/$gcc_ver/libstdc++.a" ]; then
        EXTRA_B="-B/usr/lib/gcc/x86_64-linux-gnu/$gcc_ver"
        EXTRA_LD="-B/usr/lib/gcc/x86_64-linux-gnu/$gcc_ver -L/usr/lib/gcc/x86_64-linux-gnu/$gcc_ver"
        if [ -d "/usr/include/c++/$gcc_ver" ]; then
            EXTRA_CXX="-isystem /usr/include/c++/$gcc_ver -isystem /usr/include/x86_64-linux-gnu/c++/$gcc_ver"
        fi
        break
    fi
done
if [ "${1:-}" = "--clean" ]; then
    rm -rf build-clang
    shift
fi
echo "Clang compiler: $CLANG_BIN ($($CLANG_BIN --version | head -n1))"
if [ ! -f build-clang/build.ninja ]; then
    if ! cmake --preset clang-debug \
        -DCMAKE_CXX_COMPILER="$CLANG_BIN" \
        -DCMAKE_CXX_FLAGS="$EXTRA_CXX $EXTRA_B" \
        -DCMAKE_EXE_LINKER_FLAGS="$EXTRA_LD" \
        -DCMAKE_SHARED_LINKER_FLAGS="$EXTRA_LD" >/tmp/clang_cmake.log 2>&1; then
        cat /tmp/clang_cmake.log
        exit 1
    fi
fi
if [ "$#" -gt 0 ]; then
    if ! cmake --build --preset clang-debug --target "$@" -j >/tmp/clang_build.log 2>&1; then
        cat /tmp/clang_build.log
        exit 1
    fi
else
    if ! cmake --build --preset clang-debug -j >/tmp/clang_build.log 2>&1; then
        cat /tmp/clang_build.log
        exit 1
    fi
fi
echo "Clang build passed!"
