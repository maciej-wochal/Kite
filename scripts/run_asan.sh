#!/usr/bin/env bash
set -e
if [ "${1:-}" = "--clean" ]; then
    rm -rf build-asan
    shift
fi
if [ ! -f build-asan/build.ninja ]; then
    if ! cmake --preset asan-ubsan >/tmp/asan_cmake.log 2>&1; then
        cat /tmp/asan_cmake.log
        exit 1
    fi
fi
if [ "$#" -gt 0 ]; then
    TARGETS=("$@")
else
    TARGETS=(
        StringTests StringListTests FileTests DateTests TimeTests DateTimeTests TimeZoneTests
        ByteArrayTests VariantTests DirFileInfoTests SettingsTests SerialPortTests
        NetworkTests HttpClientTests HttpServerTests SmtpClientTests ThreadTests DebugTests
        ApplicationTests TextStreamTests TimerTests ProcessTests CsvTests JsonTests UrlTests
        XmlTests UuidTests RandomGeneratorTests RegularExpressionTests FileSystemWatcherTests
        StorageInfoTests StandardPathsTests EnvironmentTests CommandLineParserTests
        LocaleTests LibraryTests WebSocketTests CompressionTests ArchiveTests
        SharedMemoryTests LocalSocketTests ServiceTests SchedulerTests SqlTests
        KiteHeaderTests StdParityTests SslSocketTests CryptoTests
    )
fi
if ! cmake --build --preset asan-ubsan --target "${TARGETS[@]}" -j >/tmp/asan_build.log 2>&1; then
    cat /tmp/asan_build.log
    exit 1
fi
for t in "${TARGETS[@]}"; do
    echo "Running ASan+UBSan: $t"
    "./build-asan/$t"
done
echo "All ASan+UBSan targets passed!"
