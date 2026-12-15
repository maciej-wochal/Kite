#!/usr/bin/env bash
set -e
CXX_BIN="g++"
EXTRA_CXX=""
EXTRA_LD=""
PROBE_SRC=$'#include <ranges>\n#include <string_view>\nint main(){ const std::string_view sv("ab"); auto v = std::ranges::subrange(sv.rbegin(), sv.rend()); return v.empty(); }'
for cand in clang++-18 clang++-17 clang++-16 clang++-15 clang++-14 clang++; do
    if command -v "$cand" >/dev/null 2>&1; then
        if printf '%s\n' "$PROBE_SRC" | "$cand" -x c++ -std=gnu++20 - -fsanitize=thread -o /tmp/tsan_probe 2>/dev/null; then
            CXX_BIN="$cand"
            rm -f /tmp/tsan_probe
            break
        fi
        if printf '%s\n' "$PROBE_SRC" | "$cand" -x c++ -std=gnu++20 -stdlib=libc++ - -fsanitize=thread -o /tmp/tsan_probe 2>/dev/null; then
            CXX_BIN="$cand"
            EXTRA_CXX="-stdlib=libc++"
            EXTRA_LD="-stdlib=libc++"
            rm -f /tmp/tsan_probe
            break
        fi
        for gcc_ver in 13 12 11; do
            if [ -d "/usr/include/c++/$gcc_ver" ] && printf '%s\n' "$PROBE_SRC" | "$cand" -x c++ -std=gnu++20 - -isystem "/usr/include/c++/$gcc_ver" -isystem "/usr/include/x86_64-linux-gnu/c++/$gcc_ver" -B"/usr/lib/gcc/x86_64-linux-gnu/$gcc_ver" -L"/usr/lib/gcc/x86_64-linux-gnu/$gcc_ver" -fsanitize=thread -o /tmp/tsan_probe 2>/dev/null; then
                CXX_BIN="$cand"
                EXTRA_CXX="-isystem /usr/include/c++/$gcc_ver -isystem /usr/include/x86_64-linux-gnu/c++/$gcc_ver"
                EXTRA_LD="-B/usr/lib/gcc/x86_64-linux-gnu/$gcc_ver -L/usr/lib/gcc/x86_64-linux-gnu/$gcc_ver"
                rm -f /tmp/tsan_probe
                break 2
            fi
        done
    fi
done
if [ "${1:-}" = "--clean" ]; then
    rm -rf build-tsan
    shift
fi
echo "TSan compiler: $CXX_BIN ($($CXX_BIN --version | head -n1))"
TSAN_CXX_FLAGS="-fsanitize=thread -fno-omit-frame-pointer -g -U_GLIBCXX_USE_PTHREAD_COND_CLOCKWAIT -D_GLIBCXX_USE_PTHREAD_COND_CLOCKWAIT=0 -U_GLIBCXX_USE_PTHREAD_MUTEX_CLOCKLOCK -D_GLIBCXX_USE_PTHREAD_MUTEX_CLOCKLOCK=0 $EXTRA_CXX $EXTRA_LD"
TSAN_LD_FLAGS="-fsanitize=thread $EXTRA_LD"
if [ ! -f build-tsan/build.ninja ]; then
    if ! cmake --preset tsan \
        -DCMAKE_CXX_COMPILER="$CXX_BIN" \
        -DCMAKE_CXX_FLAGS="$TSAN_CXX_FLAGS" \
        -DCMAKE_EXE_LINKER_FLAGS="$TSAN_LD_FLAGS" \
        -DCMAKE_SHARED_LINKER_FLAGS="$TSAN_LD_FLAGS" >/tmp/tsan_cmake.log 2>&1; then
        cat /tmp/tsan_cmake.log
        exit 1
    fi
fi
if [ "$#" -gt 0 ]; then
    TARGETS=("$@")
else
    TARGETS=(ThreadTests SqlTests HttpClientTests HttpServerTests WebSocketTests NetworkTests SslSocketTests SmtpClientTests ProcessTests SchedulerTests TimerTests LocalSocketTests SharedMemoryTests FileSystemWatcherTests ServiceTests SerialPortTests ApplicationTests LibraryTests CryptoTests StdParityTests)
fi
if ! cmake --build --preset tsan --target "${TARGETS[@]}" -j >/tmp/tsan_build.log 2>&1; then
    cat /tmp/tsan_build.log
    exit 1
fi
for t in "${TARGETS[@]}"; do
    echo "Running TSan: $t"
    if command -v setarch >/dev/null 2>&1 && setarch "$(uname -m)" -R true 2>/dev/null; then
        setarch "$(uname -m)" -R "./build-tsan/$t"
    else
        "./build-tsan/$t"
    fi
done
echo "All TSan targets passed!"
