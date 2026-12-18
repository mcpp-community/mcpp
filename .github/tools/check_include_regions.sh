#!/usr/bin/env bash
# check_include_regions.sh — headers are included, and the preprocessor
# chooses, only where a system has no module for what is needed (design
# 2026-11-07 D10; design 2026-11-08 S4).
#
# mcpp imports the standard library (`import std`), its dependencies as modules
# (nlohmann.json, mcpplibs.os, the mwrap wrappers of zlib, zstd, xz and of the
# C library's macros), and nothing else. `src/` and `modules/` hold no
# `#include` directive: a header is one a module should provide; depend on the
# package that wraps it, or wrap it (mcpp-index docs/mwrap.md). The file lock,
# the last region that included the operating system's headers, is
# mcpplibs.os's since design 2026-12-18 D28.
#
# The same holds for a conditional directive (`#if`, `#ifdef`, `#ifndef`,
# `#elif`) and a macro definition (`#define`): a platform is chosen by
# `if constexpr` over mcpplibs.os, or at run time by its `host()`, never by the
# preprocessor.
#
# Text that only looks like a directive is not one: a raw string (the source
# mcpp writes for a launcher or a template) and a comment are skipped. Tests
# (`tests/`, a module's `tests/`) are outside the rule.
set -euo pipefail
cd "$(dirname "$0")/../.."
python3 - <<'PY'
import re, sys
from pathlib import Path

DIRECTIVE = re.compile(r'#\s*(include|if|ifdef|ifndef|elif|elifdef|elifndef|define)\b')
RAW = re.compile(r'(?:u8|u|U|L)?R"([^()\\ ]{0,16})\(')

def directives(text):
    """(line, directive) of each preprocessor directive outside comments and raw strings."""
    out, i, n, line = [], 0, len(text), 1
    at_line_start = True
    while i < n:
        c = text[i]
        if c == '\n':
            line += 1; at_line_start = True; i += 1; continue
        if text.startswith('//', i):
            j = text.find('\n', i); i = n if j < 0 else j; continue
        if text.startswith('/*', i):
            j = text.find('*/', i + 2); j = n if j < 0 else j + 2
            line += text.count('\n', i, j); i = j; continue
        m = RAW.match(text, i)
        if m and (i == 0 or not (text[i - 1].isalnum() or text[i - 1] == '_')):
            end = text.find(')' + m.group(1) + '"', m.end()); end = n if end < 0 else end + len(m.group(1)) + 2
            line += text.count('\n', i, end); i = end; at_line_start = False; continue
        if c == '"':
            j = i + 1
            while j < n and text[j] not in '"\n':
                j += 2 if text[j] == '\\' else 1
            i = j + 1; at_line_start = False; continue
        if at_line_start and c == '#':
            d = DIRECTIVE.match(text, i)
            if d: out.append((line, d.group(1)))
        if not c.isspace(): at_line_start = False
        i += 1
    return out

bad = 0
for path in sorted(list(Path("src").rglob("*.cpp*")) + list(Path("modules").rglob("*.cpp*"))):
    if "tests" in path.parts or "test" in path.parts:
        continue
    for line, d in directives(path.read_text(encoding="utf-8", errors="replace")):
        hint = "import a module instead" if d == "include" else "choose with if constexpr or the host at run time"
        print(f"{path}:{line}: #{d}; {hint}")
        bad += 1
print(f"check_include_regions: {bad} problem(s)")
sys.exit(1 if bad else 0)
PY
