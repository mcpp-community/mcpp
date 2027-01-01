#!/usr/bin/env python3
"""THE INDEX ENTRY OF A RELEASE, PROPOSED DIRECTLY (design 2026-11-14
release-publication §1.2 B2).

    index_pr.py --manifest mcpp-release.json [--gitcode pending|absent] [--dry-run]
    index_pr.py --manifest mcpp-release.json --edit <recipe.lua>     # edit a file in place, no PR

Reads the sealed release manifest (`mcpp-release.json`, schema 2: the okb and
its sha256, and the hosts the bundle carries a runner for), appends the version
to openxlings/xim-pkgindex `pkgs/<p>/<project>.lua` as an okb entry -- in the
recipe's `openkal` table, which the systems inherit (design 2027-01-01 §5.7),
and in a recipe without one in its `linux`, `macosx` and `windows` tables; for
each architecture a table lists, the GLOBAL url on github.com/xlings-res, the CN url
on gitcode.com/xlings-res and the digest, one for all of them since the `.okb`
is one file (the shape the index's updater writes and verifies) -- moves each table's
`latest` to it, and opens a pull request from the branch
`auto/bump-xim-<project>`.

The digests are the sealed manifest's: nothing is downloaded or computed
again. The pull request body starts with the index updater's marker
(`xpkgindex-update`), by which that updater knows the proposal exists and makes
none of its own. A pull request with the marker, open or merged, ends the
script with nothing done, so a run started again changes nothing. It used to
ask the updater to propose (`bump_index.sh`), which requires both mirrors and
so waited on the GitCode upload; v2026.11.13.1's updater run failed.

Auth: PKGINDEX_TOKEN (Contents and Pull requests on openxlings/xim-pkgindex).
"""
from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

INDEX_REPO = os.environ.get("INDEX_REPO", "openxlings/xim-pkgindex")
RES_OWNER = "xlings-res"
# The manifest's system words, as the recipe's tables name them.
TABLE = {"linux": "linux", "macos": "macosx", "windows": "windows"}
# The platform of the okb itself: its images start on every system.
IMAGES = "openkal"


def entries(manifest: dict) -> dict[str, tuple[list[str], str]]:
    """Each recipe table's architectures and the okb's digest: a table for each system the
    bundle carries a runner for, an architecture for each of its runners there."""
    if manifest.get("schema") != 2:
        raise SystemExit(f"index_pr: expected release manifest schema 2, got {manifest.get('schema')!r}")
    forms = {a["form"]: a for a in manifest["assets"]}
    okb, bundle = forms["okb"], forms["bundle"]
    out: dict[str, tuple[list[str], str]] = {}
    for host in bundle["hosts"]:
        system, arch = host.split("-", 1)
        out.setdefault(TABLE[system], ([], okb["sha256"]))[0].append(arch)
    return out


def version_block(project: str, version: str, arches: list[str], sha: str) -> str:
    """One table per architecture with its GLOBAL and CN url, written out, and the okb's digest:
    the entry the index's updater writes for a recipe that declares `extensions.autoupdate`, and
    the one its verification compares with the recipe's declared matrix. A url left as a template
    (`${name}-${version}`) read there as another url, and test_mcpp.py found no architecture of
    `latest` (xim-pkgindex#2181)."""
    base = f"releases/download/{version}/{project}-{version}.okb"
    lines = [f'            ["{version}"] = {{']
    for arch in sorted(arches):
        lines += [
            f"                {arch} = {{",
            "                    url = {",
            f'                        GLOBAL = "https://github.com/{RES_OWNER}/{project}/{base}",',
            f'                        CN = "https://gitcode.com/{RES_OWNER}/{project}/{base}",',
            "                    },",
            f'                    sha256 = "{sha}",',
            "                },",
        ]
    lines.append("            },")
    return "\n".join(lines) + "\n"


def served(text: str) -> dict[str, set[str]]:
    """The architectures each table of the recipe serves, as its autoupdate URL table (the
    first, GLOBAL) states them: a client the index's xlings has no build for cannot install the
    package (xlings has no door for macOS x86_64, where mcpp's bundle has a runner). Empty: the
    recipe states none, and every architecture the bundle runs on is written."""
    head = text.split("    xpm = {", 1)[0]
    out: dict[str, set[str]] = {}
    for table in (IMAGES, *TABLE.values()):
        m = re.search(rf"^\s+{table} = \{{\n((?:\s+\w+ = \"https?://[^\"]+\",\n)+)\s+\}}", head, re.M)
        if m:
            out[table] = set(re.findall(r"^\s+(\w+) = ", m.group(1), re.M))
    return out


def edit(text: str, project: str, version: str, tables: dict[str, tuple[list[str], str]]) -> str:
    """The recipe with the version appended to each table and `latest` moved to it, for the
    architectures the recipe serves. A table that already holds the version is left as it is.
    A recipe with a table of images gets the version there alone, for every architecture the
    okb holds."""
    serves = served(text)
    if re.search(rf"^        {IMAGES} = \{{\n", text, re.M):
        tables = {IMAGES: (sorted({a for arches, _ in tables.values() for a in arches}), next(iter(tables.values()))[1])}
    for table, (arches, sha) in tables.items():
        if table in serves:
            arches = [a for a in arches if a in serves[table]]
        if not arches:
            continue
        start = re.search(rf"^        {table} = \{{\n", text, re.M)
        if not start:
            raise SystemExit(f"index_pr: the recipe has no `{table}` table")
        end = text.index("\n        },\n", start.end()) + 1
        body = text[start.end():end]
        if f'["{version}"] = {{' in body:
            continue
        body = re.sub(r'\["latest"\] = \{ ref = "[^"]*" \}', f'["latest"] = {{ ref = "{version}" }}', body, count=1)
        body += version_block(project, version, arches, sha)
        text = text[:start.end()] + body + text[end:]
    return text


def marker(project: str, version: str) -> str:
    return f'<!-- xpkgindex-update: {{"id":"xim:{project}","candidate":"{version}"}} -->'


def sh(*args: str, cwd: Path | None = None, capture: bool = False) -> str:
    r = subprocess.run(args, cwd=cwd, check=True, text=True,
                       stdout=subprocess.PIPE if capture else None)
    return r.stdout or ""


def existing_pr(project: str, version: str) -> str:
    out = sh("gh", "pr", "list", "-R", INDEX_REPO, "--state", "all", "--limit", "50",
             "--json", "url,body,state", capture=True)
    for pr in json.loads(out):
        if pr["state"] != "CLOSED" and pr["body"].startswith(marker(project, version)):
            return pr["url"]
    return ""


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--manifest", required=True, type=Path)
    ap.add_argument("--project", default="mcpp")
    # `pending`: the release run mirrors GitCode after this pull request.
    ap.add_argument("--gitcode", choices=["pending", "absent"], default="absent")
    ap.add_argument("--edit", type=Path, help="edit this recipe in place and open no pull request")
    ap.add_argument("--dry-run", action="store_true")
    a = ap.parse_args()

    manifest = json.loads(a.manifest.read_text())
    version, tables = manifest["version"], entries(manifest)
    if a.edit:
        a.edit.write_text(edit(a.edit.read_text(), a.project, version, tables))
        return 0

    if url := existing_pr(a.project, version):
        print(f"[index] proposed already: {url}")
        return 0
    recipe = f"pkgs/{a.project[0]}/{a.project}.lua"
    branch = f"auto/bump-xim-{a.project}"
    with tempfile.TemporaryDirectory() as tmp:
        repo = Path(tmp) / "index"
        sh("gh", "repo", "clone", INDEX_REPO, str(repo), "--", "--depth", "1", "--quiet")
        path = repo / recipe
        path.write_text(edit(path.read_text(), a.project, version, tables))
        if not sh("git", "status", "--porcelain", cwd=repo, capture=True).strip():
            print(f"[index] {recipe} holds {version} already")
            return 0
        title = f"{a.project} {version}; latest"
        cn = ("The release run mirrors GitCode after this pull request: merge once its "
              "`publish-ecosystem` job is green." if a.gitcode == "pending" else
              "The release run did not mirror GitCode (the `gitcode` input): the CN urls are "
              "served once the okb is uploaded there (`MIRROR_HOSTS=gitcode .github/tools/mirror_res.sh`, which uses gitany). "
              "Merge after that.")
        body = "\n".join([
            marker(a.project, version),
            f"Append `xim:{a.project}@{version}`, the release's okb, to the recipe (`xpm.openkal`, or the table of "
            "each system) and move `latest` to it. Existing versions are unchanged.",
            "",
            f"The digests are those of the sealed release manifest (`mcpp-release.json` of "
            f"{manifest.get('tag', version)}, commit {manifest.get('commit', '?')}).",
            "",
            cn,
        ])
        if a.dry_run:
            print(sh("git", "diff", cwd=repo, capture=True))
            print(body)
            return 0
        sh("git", "switch", "-c", branch, cwd=repo)
        sh("git", "-c", "user.name=mcpp-release", "-c", "user.email=mcpp-release@users.noreply.github.com",
           "commit", "-q", "-am", title, cwd=repo)
        sh("git", "push", "-q", "-f", "origin", branch, cwd=repo)
        # An open pull request of an earlier version from the same branch now
        # carries this commit: it is retitled, not duplicated.
        stale = json.loads(sh("gh", "pr", "list", "-R", INDEX_REPO, "--head", branch, "--state", "open",
                              "--json", "url", capture=True))
        if stale:
            url = stale[0]["url"]
            sh("gh", "pr", "edit", url, "--title", title, "--body", body)
            print(f"[index] updated {url}")
        else:
            url = sh("gh", "pr", "create", "-R", INDEX_REPO, "--base", "main", "--head", branch,
                     "--title", title, "--body", body, capture=True).strip()
            print(f"[index] opened {url}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
