#!/usr/bin/env python3
import json
import os
import re
import sys
from pathlib import Path


def strip_comments_and_strings(source: str) -> str:
    out = []
    i = 0
    n = len(source)
    state = "NORMAL"

    while i < n:
        ch = source[i]
        nxt = source[i + 1] if i + 1 < n else ""

        if state == "NORMAL":
            if ch == "/" and nxt == "/":
                state = "LINE_COMMENT"
                out.append("  ")
                i += 2
            elif ch == "/" and nxt == "*":
                state = "BLOCK_COMMENT"
                out.append("  ")
                i += 2
            elif ch == '"':
                state = "STRING"
                out.append('"')
                i += 1
            elif ch == "'":
                state = "CHAR"
                out.append("'")
                i += 1
            else:
                out.append(ch)
                i += 1
        elif state == "LINE_COMMENT":
            if ch == "\n":
                state = "NORMAL"
                out.append("\n")
            else:
                out.append(" ")
            i += 1
        elif state == "BLOCK_COMMENT":
            if ch == "*" and nxt == "/":
                state = "NORMAL"
                out.append("  ")
                i += 2
            elif ch == "\n":
                out.append("\n")
                i += 1
            else:
                out.append(" ")
                i += 1
        elif state == "STRING":
            if ch == "\\" and i + 1 < n:
                out.append("  ")
                i += 2
            elif ch == '"':
                state = "NORMAL"
                out.append('"')
                i += 1
            elif ch == "\n":
                out.append("\n")
                i += 1
            else:
                out.append(" ")
                i += 1
        elif state == "CHAR":
            if ch == "\\" and i + 1 < n:
                out.append("  ")
                i += 2
            elif ch == "'":
                state = "NORMAL"
                out.append("'")
                i += 1
            elif ch == "\n":
                out.append("\n")
                i += 1
            else:
                out.append(" ")
                i += 1

    return "".join(out)


def compute_win32_lines(lines: list[str]) -> set[int]:
    win32_lines: set[int] = set()
    stack: list[bool] = []
    win32_re = re.compile(r"^\s*#\s*(?:if\s+defined\s*\(\s*_WIN32\s*\)|ifdef\s+_WIN32)\b")
    if_re = re.compile(r"^\s*#\s*(?:if|ifdef|ifndef)\b")
    else_re = re.compile(r"^\s*#\s*(?:else|elif)\b")
    endif_re = re.compile(r"^\s*#\s*endif\b")

    for line_no, line in enumerate(lines, start=1):
        if win32_re.match(line):
            stack.append(True)
        elif if_re.match(line):
            stack.append(False)
        elif else_re.match(line):
            if stack:
                stack[-1] = False
        elif endif_re.match(line):
            if stack:
                stack.pop()

        if any(stack):
            win32_lines.add(line_no)

    return win32_lines


_TOKEN_RE = re.compile(
    r"""
    (?P<PREPROC>^[ \t]*\#[^\n]*)
    |(?P<LINE_COMMENT>//[^\n]*)
    |(?P<BLOCK_COMMENT>/\*[\s\S]*?\*/)
    |(?P<RAW_STRING>R"(?P<RAW_DELIM>[^ ()\\\t\r\n]{0,16})\([\s\S]*?\)(?P=RAW_DELIM)")

    |(?P<STRING>"(?:\\.|[^"\\\n])*")
    |(?P<CHAR>'(?:\\.|[^'\\\n])*')
    |(?P<IDENT>[A-Za-z_]\w*)
    |(?P<NUMBER>\d+(?:\.\d+)?(?:[eE][+-]?\d+)?[uUlLfF]*)

    |(?P<OP>&&|\|\||!=|==|<=|>=|->|::|\.\.\.|[()\[\]{}<>.,;:?!&|~^=+\-*/%])
    """,
    re.MULTILINE | re.VERBOSE,
)

_TYPE_KEYWORDS = {
    "auto", "bool", "char", "char8_t", "char16_t", "char32_t", "wchar_t",
    "short", "int", "long", "float", "double", "void", "const", "volatile",
    "signed", "unsigned", "typename", "class", "struct", "enum", "union",
}


def _is_rvalue_ref(tokens: list[tuple[str, str, int, int]], idx: int) -> bool:
    prev_tok = tokens[idx - 1] if idx > 0 else None
    next_tok = tokens[idx + 1] if idx + 1 < len(tokens) else None
    if prev_tok is None:
        return False
    p_kind, p_text = prev_tok[0], prev_tok[1]
    n_kind = next_tok[0] if next_tok else ""
    n_text = next_tok[1] if next_tok else ""

    if p_text == "operator":
        return True
    if n_text in (")", ",", ">", "...", "="):
        return True
    if p_kind == "IDENT" and p_text in _TYPE_KEYWORDS:
        return True
    if p_text == ">" and n_kind == "IDENT":
        return True
    if p_kind == "IDENT" and p_text[0].isupper() and n_kind == "IDENT":
        return True
    return False


def audit_or_fix_logic_ops(raw_text: str, is_example: bool, fix: bool) -> tuple[list[tuple[int, str]], str]:
    tokens: list[tuple[str, str, int, int]] = []
    for m in _TOKEN_RE.finditer(raw_text):
        kind = m.lastgroup or ""
        if kind in ("LINE_COMMENT", "BLOCK_COMMENT", "RAW_STRING", "STRING", "CHAR", "PREPROC"):
            continue
        tokens.append((kind, m.group(0), m.start(), m.end()))

    issues: list[tuple[int, str]] = []
    edits: list[tuple[int, int, str]] = []

    for idx, (kind, text, start, end) in enumerate(tokens):
        prev_text = tokens[idx - 1][1] if idx > 0 else ""
        if kind == "IDENT" and text in ("bitand", "bitor"):
            sym = "&" if text == "bitand" else "|"
            line_no = raw_text.count("\n", 0, start) + 1
            issues.append((line_no, f"zabronione '{text}' -> uzyj '{sym}'"))
            continue

        if is_example:
            if kind == "OP" and text == "!" and prev_text != "operator":
                line_no = raw_text.count("\n", 0, start) + 1
                issues.append((line_no, "w przykladach uzyj 'not' zamiast '!'"))
                if fix:
                    next_tok = tokens[idx + 1] if idx + 1 < len(tokens) else None
                    need_space = next_tok is not None and next_tok[0] in ("IDENT", "NUMBER")
                    edits.append((start, end, "not " if need_space else "not"))
            elif kind == "OP" and text == "||" and prev_text != "operator":
                line_no = raw_text.count("\n", 0, start) + 1
                issues.append((line_no, "w przykladach uzyj 'or' zamiast '||'"))
                if fix:
                    edits.append((start, end, "or"))
            elif kind == "OP" and text == "&&" and not _is_rvalue_ref(tokens, idx):
                line_no = raw_text.count("\n", 0, start) + 1
                issues.append((line_no, "w przykladach uzyj 'and' zamiast '&&'"))
                if fix:
                    edits.append((start, end, "and"))
        else:
            if kind == "IDENT" and text in ("not", "and", "or") and prev_text != "operator":
                repl = {"not": "!", "and": "&&", "or": "||"}[text]
                line_no = raw_text.count("\n", 0, start) + 1
                issues.append((line_no, f"w bibliotece/testach uzyj '{repl}' zamiast '{text}'"))
                if fix:
                    end_fix = end
                    if text == "not" and end < len(raw_text) and raw_text[end] == " ":
                        end_fix = end + 1
                    edits.append((start, end_fix, repl))

    if fix and edits:
        out = []
        cursor = 0
        for s, e, repl in edits:
            out.append(raw_text[cursor:s])
            out.append(repl)
            cursor = e
        out.append(raw_text[cursor:])
        return issues, "".join(out)

    return issues, raw_text


def main() -> int:
    repo_root = Path(__file__).resolve().parent.parent
    args = [a for a in sys.argv[1:] if a != "--fix"]
    fix_mode = "--fix" in sys.argv[1:]
    rules_path = Path(args[0]) if args else repo_root / "scripts" / "std_audit_rules.json"

    with open(rules_path, "r", encoding="utf-8") as f:
        rules = json.load(f)

    forbidden_map: dict[str, str] = rules.get("forbidden_symbols", {})
    allowed_files: dict[str, list[str]] = rules.get("allowed_files", {})
    scan_paths: list[str] = rules.get("scan_paths", [])
    extensions: set[str] = set(rules.get("extensions", [".h", ".hpp", ".cpp", ".cc"]))
    allow_wstring_win32: bool = bool(rules.get("allow_wstring_in_win32_blocks", True))

    sorted_symbols = sorted(forbidden_map.keys(), key=len, reverse=True)
    parts = []
    for sym in sorted_symbols:
        escaped = re.escape(sym)
        if sym.startswith("::"):
            parts.append(r"(?<![\w:])" + escaped + r"\b")
        else:
            parts.append(r"\b" + escaped + r"\b")
    pattern = re.compile("(" + "|".join(parts) + ")")

    violations: list[str] = []
    scanned_files = 0

    for rel_dir in scan_paths:
        base_dir = repo_root / rel_dir
        if not base_dir.exists():
            continue
        for root, _, files in os.walk(base_dir):
            for fname in sorted(files):
                fpath = Path(root) / fname
                if fpath.suffix not in extensions:
                    continue
                rel_path = fpath.relative_to(repo_root).as_posix()
                scanned_files += 1

                raw_text = fpath.read_text(encoding="utf-8")
                is_example = rel_path.startswith("examples/")
                logic_issues, updated_text = audit_or_fix_logic_ops(raw_text, is_example=is_example, fix=fix_mode)
                if fix_mode and updated_text != raw_text:
                    fpath.write_text(updated_text, encoding="utf-8")
                    raw_text = updated_text
                    logic_issues, _ = audit_or_fix_logic_ops(raw_text, is_example=is_example, fix=False)

                for line_no, msg in logic_issues:
                    violations.append(f"{rel_path}:{line_no}: {msg}")

                cleaned = strip_comments_and_strings(raw_text)
                lines = cleaned.splitlines()
                win32_lines = compute_win32_lines(lines) if allow_wstring_win32 else set()
                allowed_for_file = set(allowed_files.get(rel_path, []))

                for line_no, line in enumerate(lines, start=1):
                    for match in pattern.finditer(line):
                        sym = match.group(1)
                        if sym in allowed_for_file:
                            continue
                        if sym == "std::wstring" and line_no in win32_lines:
                            continue
                        suggestion = forbidden_map[sym]
                        violations.append(
                            f"{rel_path}:{line_no}: zabronione '{sym}' -> uzyj {suggestion}"
                        )

    if violations:
        print(f"[StdUsageAudit] BLEDY ({len(violations)} naruszen w {scanned_files} plikach):", file=sys.stderr)
        for v in violations:
            print(f"  - {v}", file=sys.stderr)
        return 1

    print(f"[StdUsageAudit] OK: zweryfikowano {scanned_files} plikow, 0 naruszen regul STD i operatorow logicznych.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
