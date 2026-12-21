#!/usr/bin/env python3
"""Compile-checks all ```cpp code blocks in README.md and docs/*.md against include/Kite."""

import argparse
import glob
import os
import re
import subprocess
import sys
import tempfile


def collect_snippets(md_files: list[str]) -> tuple[str, int]:
    parts = ["#include <Kite/Kite.h>\n"]
    snip_idx = 0

    for path in md_files:
        with open(path, "r", encoding="utf-8") as f:
            lines = f.readlines()

        in_block = False
        start_line = 0
        buf: list[str] = []

        for idx, line in enumerate(lines, 1):
            stripped = line.strip()
            if not in_block and stripped.startswith("```cpp"):
                in_block = True
                start_line = idx + 1
                buf = []
            elif in_block and stripped.startswith("```"):
                in_block = False
                code = "".join(buf)
                if (
                    "QCoreApplication" in code
                    or "Kite/OpenCV.h" in code
                    or "TelemetrySchema.h" in code
                    or "ProfileSchema.h" in code
                    or "DbSchema.h" in code
                    or "Db::" in code
                ):
                    continue

                cleaned_lines = [
                    line_item if not line_item.lstrip().startswith("#include") else "// " + line_item
                    for line_item in buf
                ]
                cleaned_code = "".join(cleaned_lines)
                has_main = re.search(r"\bint\s+main\s*\(", cleaned_code) is not None

                parts.append(f"\nnamespace DocSnip_{snip_idx} {{\n")
                if not has_main:
                    parts.append("void __test_fn(int argc = 0, char* argv[] = nullptr) {\n")
                    parts.append("HttpServer server; WebServer web; HttpRequest req;\n")
                    parts.append(f'#line {start_line} "{path}"\n')
                    parts.append(cleaned_code)
                    parts.append("\n}\n")
                else:
                    parts.append(f'#line {start_line} "{path}"\n')
                    parts.append(cleaned_code)
                parts.append(f"\n}} // namespace DocSnip_{snip_idx}\n")
                snip_idx += 1
            elif in_block:
                buf.append(line)

    return "".join(parts), snip_idx


def main() -> int:
    parser = argparse.ArgumentParser(description="Verify C++ examples in Kite Markdown documentation.")
    parser.add_argument("--compiler", default=os.environ.get("CXX", "g++"), help="C++20 compiler command")
    parser.add_argument("--include-dir", default="include", help="Path to Kite include directory")
    args = parser.parse_args()

    md_files = ["README.md"] + sorted(glob.glob("docs/*.md"))
    combined_source, count = collect_snippets(md_files)

    with tempfile.TemporaryDirectory(prefix="kite_doc_audit_") as tmp_dir:
        cpp_path = os.path.join(tmp_dir, "all_docs.cpp")
        with open(cpp_path, "w", encoding="utf-8") as out:
            out.write(combined_source)

        cmd = [
            args.compiler,
            "-std=c++20",
            "-fsyntax-only",
            "-fmax-errors=100",
            "-DKITE_ENABLE_SSL=1",
            f"-I{args.include_dir}",
            cpp_path,
        ]
        res = subprocess.run(cmd, capture_output=True, text=True)

    print(f"Checked {count} C++ snippets across {len(md_files)} documentation files.")
    if res.returncode != 0:
        print(res.stderr.strip(), file=sys.stderr)
        return res.returncode

    print("All documentation C++ snippets compiled cleanly!")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
