#!/usr/bin/env python3
"""CI installs one xlings, the one .github/ci.toml pins (design 2026-12-22, D5).

    check_xlings_pin.py [FLOOR]

A workflow or an action that installs xlings itself takes another version, and a pin below FLOOR, the
package index's (xim-pkgindex index-compat.json), is answered from an older snapshot of the index.
"""
import re
import sys
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# Where the newest is what the lane is about (a new user's machine), or the repository is another's.
NEWEST = {
    ".github/actions/setup-xlings/action.yml", ".github/actions/project-test/action.yml",
    ".github/workflows/ci-bootstrap.yml", ".github/workflows/ci-fresh-install.yml",
    ".github/workflows/ci-aarch64-fresh-install.yml", ".github/workflows/ci-reuse.yml",
    ".github/workflows/ci-arm64-published-cn.yml", ".github/workflows/bootstrap-macos.yml",
    ".github/workflows/release.yml", ".github/workflows/aur-publish.yml",
    ".github/workflows/pypi-publish.yml",
}


def version(text: str) -> tuple[int, ...]:
    return tuple(int(x) for x in re.findall(r"\d+", text))


def check(root: Path, floor: str = "") -> list[str]:
    wrong = []
    for path in sorted([*(root / ".github/workflows").glob("*.yml"), *(root / ".github/actions").glob("*/action.yml")]):
        rel = path.relative_to(root).as_posix()
        lines = path.read_text(encoding="utf-8").splitlines()
        if rel not in NEWEST and any("openxlings/setup-xlings@" in l and not l.lstrip().startswith("#") for l in lines):
            wrong.append(f"{rel}: installs xlings itself; use ./.github/actions/setup-xlings, which takes the "
                         "version from .github/ci.toml")
    pin = tomllib.loads((root / ".github/ci.toml").read_text(encoding="utf-8"))["xlings"]
    if floor and version(pin) < version(floor):
        wrong.append(f".github/ci.toml: xlings = \"{pin}\" is below the package index's floor {floor}: the index "
                     "answers it from an older snapshot; raise the key `xlings`")
    return wrong


if __name__ == "__main__":
    found = check(ROOT, *sys.argv[1:2])
    for w in found:
        print(f"::error::{w}")
    print("OK: CI installs the xlings of .github/ci.toml" if not found else "", end="\n" if not found else "")
    sys.exit(1 if found else 0)
