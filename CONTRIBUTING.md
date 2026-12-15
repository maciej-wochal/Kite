# Contributing to Kite

Thank you for your interest in contributing to **Kite**!

## Development Setup

Kite is a 100% header-only C++20 library (`include/Kite/*.h`) with zero required external dependencies.

### Prerequisites
- CMake `3.16+`
- A C++20 compiler (`GCC 11+`, `Clang 14+`, or `MSVC 2022+`)
- Python `3.8+` (for `StdUsageAudit`)
- Optional libraries for full test coverage: `OpenSSL 3.x`, `zlib`, `libarchive`, `SQLite3`

### Building and Running Tests

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DKITE_BUILD_TESTS=ON -DKITE_BUILD_EXAMPLES=ON
cmake --build build -j4
ctest --test-dir build --output-on-failure
```

## Coding Guidelines

- **Header-only core**: All library code belongs in `include/Kite/*.h`. Do not add `.cpp` files under `include/Kite/`.
- **Zero required dependencies**: New features must compile when optional third-party libraries (`OpenSSL`, `zlib`, `libarchive`, SQL clients) are disabled.
- **Kite types & conventions**: Use native Kite types (`String`, `StringView`, `ByteArray`, `ByteArrayView`, `List`, `Map`, `HashMap`, `FlatHashMap`, `int8`..`uint64`, `sizetype`) rather than raw STL types in public APIs. Run `python3 scripts/std_audit.py` (also included in `ctest` as `StdUsageAudit`) to verify compliance.
- **Compiler warnings**: Code must compile cleanly with `-Wall -Wextra -Wpedantic` (GCC/Clang) and `/W4` (MSVC).
- **Tests**: Add unit tests in `tests/<Module>Tests.cpp` for every new feature or bug fix, including edge cases and malformed inputs.

## Pull Request Process

1. Fork the repository and create a feature branch from `main`.
2. Implement your changes and add unit tests.
3. Ensure `ctest` (including `StdUsageAudit`) passes with zero warnings.
4. Open a Pull Request describing the motivation and summary of changes.
