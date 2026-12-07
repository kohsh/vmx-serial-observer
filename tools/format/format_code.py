#!/usr/bin/env python3
"""Canonical C11 & C++20 code formatter for VMX Serial Observer.

Runs LLVM `clang-format` according to `.clang-format` and, for `.c` / `.cpp` /
`.mm` source files, places the opening `(` of top-level function definitions on
its own line right below the function name (matching `docs/coding_style.md`).
"""

from __future__ import annotations

import argparse
import difflib
import fnmatch
import os
import platform
import re
import shutil
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
IS_MACOS = platform.system() == "Darwin"
IS_WINDOWS = platform.system() == "Windows"

SOURCE_EXTS = {".c", ".cpp", ".mm"}
ALL_EXTS = {".c", ".h", ".cpp", ".hpp", ".mm"}

CONTROL_OR_MACRO_HEADS = {
    "if",
    "for",
    "while",
    "switch",
    "catch",
    "sizeof",
    "alignof",
    "typeof",
    "return",
    "static_assert",
    "_Static_assert",
    "TEST",
    "TEST_F",
    "TEST_P",
    "TYPED_TEST",
    "TYPED_TEST_P",
    "INSTANTIATE_TEST_SUITE_P",
    "MOCK_METHOD",
    "extern",
    "namespace",
    "typedef",
}

FUNC_OPEN_RE = re.compile(
    r"^(?P<head>[A-Za-z_~][A-Za-z0-9_:<>, ~*&+=!/%^|\[\]-]*)\("
    r"(?P<trail>(?:\s*(?://.*|/\*.*\*/))?)$"
)
FUNC_CLOSE_RE = re.compile(
    r"^\)(?:\s*(?:(?:const|volatile|override|final|noexcept(?:\([^)]*\))?)"
    r"|->\s*.+))*(?:\s*(?://.*|/\*.*\*/))?$"
)


def find_clang_format(override: str = "") -> str | None:
    """Locate modern LLVM clang-format, preferring Homebrew LLVM on macOS."""
    if override:
        return override
    exe = "clang-format.exe" if IS_WINDOWS else "clang-format"
    if IS_MACOS:
        for cand in (
            f"/opt/homebrew/opt/llvm/bin/{exe}",
            f"/usr/local/opt/llvm/bin/{exe}",
            f"/opt/homebrew/bin/{exe}",
            f"/usr/local/bin/{exe}",
        ):
            if Path(cand).is_file():
                return cand
    found = shutil.which("clang-format")
    if found:
        return found
    if IS_WINDOWS:
        local = os.environ.get("LOCALAPPDATA", "")
        prog_data = os.environ.get("ProgramData", "")
        candidates = [
            rf"C:\Program Files\LLVM\bin\{exe}",
            rf"C:\Program Files (x86)\LLVM\bin\{exe}",
        ]
        if local:
            candidates.append(str(Path(local) / "Programs/LLVM/bin" / exe))
        if prog_data:
            candidates.append(str(Path(prog_data) / "chocolatey/bin" / exe))
        for cand in candidates:
            if Path(cand).is_file():
                return cand
    return None


def load_ignore_patterns() -> list[str]:
    """Read glob exclusions from `.clang-format-ignore`."""
    patterns: list[str] = []
    ignore_file = REPO_ROOT / ".clang-format-ignore"
    if ignore_file.is_file():
        for raw in ignore_file.read_text(encoding="utf-8").splitlines():
            line = raw.strip()
            if line and not line.startswith("#"):
                patterns.append(line)
    return patterns


def collect_project_files(explicit: list[str]) -> list[Path]:
    """Collect project C/C++ files under `src/` and `tests/`, honoring ignores."""
    ignore_patterns = load_ignore_patterns()
    if explicit:
        files: list[Path] = []
        for raw in explicit:
            p = Path(raw)
            if not p.is_absolute():
                p = REPO_ROOT / p
            if p.is_file():
                files.append(p.resolve())
        return files

    files = []
    for root_name in ("src", "tests"):
        root_dir = REPO_ROOT / root_name
        if not root_dir.is_dir():
            continue
        for p in sorted(root_dir.rglob("*")):
            if not p.is_file() or p.suffix not in ALL_EXTS:
                continue
            rel = p.relative_to(REPO_ROOT).as_posix()
            if any(fnmatch.fnmatch(rel, pat) for pat in ignore_patterns):
                continue
            files.append(p)
    return files


def _is_comment_or_blank(line: str) -> bool:
    stripped = line.lstrip()
    return (
        not stripped
        or stripped.startswith("//")
        or stripped.startswith("/*")
        or stripped.startswith("*")
    )


def split_func_def_open_paren(text: str) -> str:
    """Place `(` on its own line below column-0 function definition names."""
    had_trailing_nl = text.endswith("\n")
    lines = text.splitlines()
    out: list[str] = []
    i = 0
    in_block_comment = False

    while i < len(lines):
        line = lines[i]
        stripped = line.lstrip()

        if in_block_comment:
            if "*/" in line:
                in_block_comment = False
            out.append(line)
            i += 1
            continue

        if stripped.startswith("/*") and "*/" not in stripped:
            in_block_comment = True
            out.append(line)
            i += 1
            continue

        # Only inspect top-level (column-0) non-comment/non-preprocessor lines.
        if (
            not line
            or line[0] in (" ", "\t", "#", "}", ":", ",", '"')
            or line.startswith("//")
            or line.startswith("/*")
            or line.startswith("*")
        ):
            out.append(line)
            i += 1
            continue

        m = FUNC_OPEN_RE.match(line)
        if not m:
            out.append(line)
            i += 1
            continue

        head = m.group("head").rstrip()
        first_word = head.split("(", 1)[0].split()[-1] if head else ""
        if (
            not head
            or first_word in CONTROL_OR_MACRO_HEADS
            or "=" in head.split("operator", 1)[0]
        ):
            out.append(line)
            i += 1
            continue

        # Scan forward to the matching col-0 `)` closing line.
        j = i + 1
        found_close = False
        while j < len(lines):
            cand = lines[j]
            if not cand:
                j += 1
                continue
            if cand[0] in (" ", "\t", "#") or _is_comment_or_blank(cand):
                j += 1
                continue
            if FUNC_CLOSE_RE.match(cand):
                found_close = True
            break

        if not found_close:
            out.append(line)
            i += 1
            continue

        # Confirm the next column-0 non-comment line after `)` (+ ctor init list)
        # is `{`, ensuring declarations ending in `;` are untouched.
        k = j + 1
        is_def = False
        while k < len(lines):
            after = lines[k]
            if _is_comment_or_blank(after):
                k += 1
                continue
            if after[0] in (" ", "\t", ":", ","):
                k += 1
                continue
            is_def = after.rstrip() == "{"
            break

        if not is_def:
            out.append(line)
            i += 1
            continue

        trail = m.group("trail")
        out.append(f"{head}{trail}")
        out.append("(")
        i += 1

    result = "\n".join(out)
    if had_trailing_nl:
        result += "\n"
    return result


def format_text(cf_bin: str, text: str, assume_filename: str) -> str:
    """Run clang-format followed by source-file opening-paren splitting."""
    proc = subprocess.run(
        [cf_bin, f"--assume-filename={assume_filename}"],
        input=text,
        text=True,
        capture_output=True,
        cwd=REPO_ROOT,
        check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(
            f"clang-format failed for {assume_filename}: {proc.stderr.strip()}"
        )
    formatted = proc.stdout
    if Path(assume_filename).suffix in SOURCE_EXTS:
        formatted = split_func_def_open_paren(formatted)
    return formatted


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Format or check VMX Serial Observer C/C++ files."
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="Verify formatting without modifying files (exits non-zero on diffs).",
    )
    parser.add_argument(
        "--diff",
        action="store_true",
        help="Print unified diff for files needing formatting (with --check).",
    )
    parser.add_argument(
        "--clang-format",
        default="",
        help="Explicit path to clang-format binary.",
    )
    parser.add_argument(
        "--stdin",
        action="store_true",
        help="Read code from stdin and print formatted output to stdout.",
    )
    parser.add_argument(
        "--assume-filename",
        default="",
        help="Filename used for .clang-format lookup and source extension check with --stdin.",
    )
    parser.add_argument(
        "files",
        nargs="*",
        help="Optional file paths (default: all tracked C/C++ files under src/ and tests/).",
    )
    args = parser.parse_args()

    cf_bin = find_clang_format(args.clang_format)
    if not cf_bin:
        print("Error: clang-format binary not found.", file=sys.stderr)
        return 1

    if args.stdin:
        if not args.assume_filename:
            print("Error: --assume-filename is required with --stdin.", file=sys.stderr)
            return 2
        src_text = sys.stdin.read()
        sys.stdout.write(format_text(cf_bin, src_text, args.assume_filename))
        return 0

    files = collect_project_files(args.files)
    if not files:
        return 0

    dirty_paths: list[str] = []
    for path in files:
        try:
            rel = path.relative_to(REPO_ROOT).as_posix()
        except ValueError:
            rel = str(path)
        original = path.read_text(encoding="utf-8")
        formatted = format_text(cf_bin, original, rel)
        if formatted != original:
            if args.check:
                dirty_paths.append(rel)
                if args.diff:
                    diff = difflib.unified_diff(
                        original.splitlines(keepends=True),
                        formatted.splitlines(keepends=True),
                        fromfile=f"a/{rel}",
                        tofile=f"b/{rel}",
                    )
                    sys.stdout.writelines(diff)
            else:
                path.write_text(formatted, encoding="utf-8")
                dirty_paths.append(rel)

    if args.check and dirty_paths:
        print(
            f"Formatting check failed for {len(dirty_paths)} file(s):",
            file=sys.stderr,
        )
        for rel in dirty_paths:
            print(f"  {rel}", file=sys.stderr)
        return 1

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
