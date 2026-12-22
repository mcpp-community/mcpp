#!/usr/bin/env python3
"""Remove the Actions caches a run replaced (design 2026-12-22 §4.4).

    prune_caches.py [--ref REF] [--dry-run]

A cache is never overwritten: each run that saves writes a new generation beside the last, and the
repository's 10 GB hold the newest by use, not the newest of each lane. For REF (GITHUB_REF) the
newest generation of each lane is kept; on main the caches of closed pull requests go as well.
Reads GITHUB_REPOSITORY and GH_TOKEN (`actions: write`).
"""
import argparse
import json
import os
import re
import subprocess
import sys

# What precedes the part of a key that differs between two generations of one cache.
LINEAGES = (r"mcpp-compiled-.+?(?=-[0-9a-f]{40}-\d+-\d+$)", r"mcpp-sandbox-.+?-ci3", r"mcpp-hermetic3",
            r"setup-xlings-1-[^-]+-[^-]+")


def lineage(key: str) -> str | None:
    if key.startswith("setup-xlings-"):
        # setup-xlings-1-<os>-<arch>-<version>-<packages>-<our key>
        m = re.match(r"(setup-xlings-1-[^-]+-[^-]+)-[0-9.]+-[0-9a-f]+-(.*?)-?[0-9a-f]{64}$", key)
        return f"{m[1]}-{m[2]}" if m else None
    for pattern in LINEAGES[:3]:
        if m := re.match(pattern, key):
            return m[0]
    return None


def superseded(caches: list[dict], ref: str, closed) -> list[dict]:
    """The caches to remove: older generations on `ref`, and those of a ref `closed` answers for."""
    out, newest = [], {}
    for c in sorted(caches, key=lambda c: c["created_at"], reverse=True):
        if c["ref"] == ref:
            line = lineage(c["key"])
            if line is None:
                continue
            if newest.setdefault(line, c) is not c:
                out.append(c)
        elif closed(c["ref"]):
            out.append(c)
    return out


def gh(*args: str) -> str:
    return subprocess.run(["gh", "api", *args], check=True, capture_output=True, text=True).stdout


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--ref", default=os.environ.get("GITHUB_REF", "refs/heads/main"))
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()
    repo = os.environ["GITHUB_REPOSITORY"]
    caches = [json.loads(line) for line in
              gh("--paginate", f"repos/{repo}/actions/caches?per_page=100", "--jq", ".actions_caches[]").splitlines()]
    states: dict[str, bool] = {}

    def closed(ref: str) -> bool:
        m = re.match(r"refs/pull/(\d+)/merge$", ref)
        if not m or args.ref != "refs/heads/main":
            return False
        if ref not in states:
            states[ref] = gh(f"repos/{repo}/pulls/{m[1]}", "--jq", ".state").strip() == "closed"
        return states[ref]

    gone = superseded(caches, args.ref, closed)
    total = sum(c["size_in_bytes"] for c in caches)
    for c in gone:
        print(f"{'would remove' if args.dry_run else 'removed'} {c['size_in_bytes'] / 1e6:.0f} MB {c['ref']} {c['key']}")
        if not args.dry_run:
            subprocess.run(["gh", "api", "-X", "DELETE", f"repos/{repo}/actions/caches/{c['id']}"], capture_output=True)
        total -= c["size_in_bytes"]
    print(f"{len(caches) - len(gone)} caches, {total / 1e9:.1f} GB of the repository's 10")
    if total > 9e9:
        print("::warning::the caches hold more than 9 GB: GitHub removes those used longest ago")
    return 0


if __name__ == "__main__":
    sys.exit(main())
