import argparse
import subprocess
import tempfile
import time

CXX = "g++"
BASE_FLAGS = [
    "-std=c++20",
    "-O2",
    "-Iinclude",
    "-DKITE_ENABLE_SSL",
    "-DKITE_ENABLE_ZLIB",
    "-DKITE_ENABLE_LIBARCHIVE",
    "-DKITE_ENABLE_SQLITE",
    "-DKITE_ENABLE_MYSQL",
    "-DKITE_ENABLE_POSTGRES",
]

HEADERS = [
    "Kite/Crypto.h",
    "Kite/SslSocket.h",
    "Kite/Sql.h",
    "Kite/Archive.h",
    "Kite/Compression.h",
]

def count_pp_lines(header: str, compiled_mode: bool) -> int:
    flags = list(BASE_FLAGS)
    if compiled_mode:
        flags.append("-DKITE_COMPILED_LIB")
    code = f"#include <{header}>\nint dummy = 0;\n"
    res = subprocess.run(
        [CXX, *flags, "-E", "-x", "c++", "-"],
        input=code,
        text=True,
        capture_output=True,
        check=True,
    )
    return len(res.stdout.splitlines())

def time_compile_all(compiled_mode: bool, repeats: int = 3) -> float:
    flags = list(BASE_FLAGS)
    if compiled_mode:
        flags.append("-DKITE_COMPILED_LIB")
    code = "\n".join(f"#include <{h}>" for h in HEADERS) + "\nint main() { return 0; }\n"
    times = []
    with tempfile.NamedTemporaryFile(suffix=".o", delete=True) as out_obj:
        for _ in range(repeats):
            t0 = time.perf_counter()
            res = subprocess.run(
                [CXX, *flags, "-c", "-x", "c++", "-", "-o", out_obj.name],
                input=code,
                text=True,
                capture_output=True,
            )
            if res.returncode != 0:
                raise RuntimeError(res.stderr)
            times.append((time.perf_counter() - t0) * 1000.0)
    return min(times)

def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Measure preprocessor line count and compile time savings for KITE_COMPILED_LIB."
    )
    parser.add_argument("--cxx", default=CXX, help="C++ compiler binary (default: g++)")
    parser.add_argument("--repeats", type=int, default=3, help="Number of compile runs per mode (default: 3)")
    parser.add_argument(
        "headers",
        nargs="*",
        default=HEADERS,
        help="Headers relative to include/ to measure (default: modularized headers)",
    )
    return parser.parse_args()

if __name__ == "__main__":
    args = parse_args()
    CXX = args.cxx
    HEADERS = args.headers

    print("=== Preprocessor line count per translation unit ===")
    for h in HEADERS:
        ho = count_pp_lines(h, False)
        co = count_pp_lines(h, True)
        diff = ho - co
        pct = (diff / ho * 100.0) if ho else 0.0
        print(f"  {h:<22} header-only: {ho:7d} lines | compiled: {co:7d} lines (-{diff:6d}, -{pct:4.1f}%)")

    t_ho = time_compile_all(False, repeats=args.repeats)
    t_co = time_compile_all(True, repeats=args.repeats)
    speedup = t_ho / t_co if t_co > 0 else 0.0
    print(f"\n=== Single TU compile time including {len(HEADERS)} headers (best of {args.repeats}, -O2) ===")
    print(f"  Header-only mode : {t_ho:7.1f} ms")
    print(f"  Compiled mode    : {t_co:7.1f} ms ({speedup:.2f}x faster per .cpp file)")
