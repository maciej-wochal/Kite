#!/usr/bin/env bash
set -e
cmake --preset release -DKITE_BUILD_QT_PARITY_TESTS=OFF -DKITE_BUILD_EXAMPLES=OFF >/dev/null
cmake --build --preset release --target StdBenchmarkTests -j >/dev/null
./build-release/StdBenchmarkTests
