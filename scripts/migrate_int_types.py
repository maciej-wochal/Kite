#!/usr/bin/env python3
import os
import re
from pathlib import Path

repo_root = Path(__file__).resolve().parent.parent
pattern = re.compile(r"\bstd::(u?int(?:8|16|32|64))_t\b")

changed_files = 0
total_replacements = 0

for rel_dir in ["include/Kite", "tests", "examples"]:
    base = repo_root / rel_dir
    for root, _, files in os.walk(base):
        for fname in sorted(files):
            fpath = Path(root) / fname
            if fpath.suffix not in {".h", ".hpp", ".cpp", ".cc"}:
                continue
            rel = fpath.relative_to(repo_root).as_posix()
            if rel == "include/Kite/Containers.h":
                continue

            original = fpath.read_text(encoding="utf-8")
            updated, count = pattern.subn(r"\1", original)
            if count > 0:
                fpath.write_text(updated, encoding="utf-8")
                changed_files += 1
                total_replacements += count
                print(f"Updated {rel}: {count} replacements")

print(f"Done: {total_replacements} replacements across {changed_files} files.")
