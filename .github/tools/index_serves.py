#!/usr/bin/env python3
"""DOES THE PACKAGE INDEX SERVE A RELEASE? (design 2026-12-07 index-readiness §3)

    index_serves.py <version> [--latest] [--grace-hours N]

The one implementation of the question "can `xlings install mcpp@<version>` find
it", asked of the channel clients read: the pointer file `xim-index-pointers.json`
of xlings-res/xim-index names the index artifact (release `v<index_version>`);
the artifact's `pkgs/m/mcpp.lua` carries a `["<version>"]` entry for each system
in its `xpm` (the system's table, or the images' one), and, with --latest, a `["latest"]` reference to that version.
The artifact's sha256 must equal the pointer's: a CDN edge that still serves the
previous object fails it.

Prints one JSON object on stdout: version, served, reason, index_version,
age_hours, verdict. Exit status:

    0  served
    1  lagging       not served yet; the release is younger than --grace-hours
    3  overdue       not served, and the release is older than --grace-hours
    2  undetermined  the channel could not be read or has a shape this script does
                     not know (a changed format is a fault, not a delay: waiting
                     on it never ends)

A caller that cannot wait treats 1 as "check again later" and 2 and 3 as failure.
The release's age is the time since the release was published, not the time a
caller has been waiting.

The sources are arguments so that a fixture can stand in for the network:
    --pointers  URL or file of the pointer file
    --artifacts URL or directory holding <tag>/<artifact name>
    --releases  URL or directory holding tags/v<version>[.json] (the GitHub
                releases API of this repository)
"""
from __future__ import annotations

import argparse
import datetime
import hashlib
import http.client
import io
import json
import os
import re
import sys
import tarfile
import time
import urllib.error
import urllib.request
from pathlib import Path

POINTERS = "https://raw.githubusercontent.com/xlings-res/xim-index/main/xim-index-pointers.json"
ARTIFACTS = "https://github.com/xlings-res/xim-index/releases/download"
RELEASES = "https://api.github.com/repos/mcpp-community/mcpp/releases"
INDEX = "xim"
RECIPE = "pkgs/m/mcpp.lua"
# The tables of the recipe's `xpm` a release must appear in: one per platform
# archive the release publishes.
TABLES = ("linux", "macosx", "windows")
# The table of the images, which start on every system: a system reads it beside its own (xpkg 4.10), and a release
# that is an okb is written there alone.
IMAGES = "openkal"
POINTER_FORMATS = (2,)
GRACE_HOURS = 6.0
ATTEMPTS = 3


class Undetermined(Exception):
    """The channel could not be read, or is not shaped as this script knows."""


def read(source: str, name: str = "") -> bytes:
    """The bytes of `source[/name]`: an http(s) URL (retried) or a file path."""
    if not source.startswith(("http://", "https://")):
        path = Path(source) / name if name else Path(source)
        try:
            return path.read_bytes()
        except OSError as e:
            raise Undetermined(f"cannot read {path}: {e.strerror}") from e
    url = f"{source}/{name}" if name else source
    request = urllib.request.Request(url, headers={"User-Agent": "mcpp-index-serves"})
    token = os.environ.get("GITHUB_TOKEN") or os.environ.get("GH_TOKEN")
    if token and url.startswith("https://api.github.com/"):
        request.add_header("Authorization", f"Bearer {token}")
    last = ""
    for attempt in range(ATTEMPTS):
        if attempt:
            time.sleep(2 * attempt)
        try:
            with urllib.request.urlopen(request, timeout=60) as response:
                return response.read()
        except urllib.error.HTTPError as e:
            last = f"HTTP {e.code}"
            if e.code == 404:
                break
        except (urllib.error.URLError, http.client.HTTPException, TimeoutError, OSError) as e:
            # A response cut short (IncompleteRead) is one of these: retried, then undetermined.
            last = str(getattr(e, "reason", e)) or type(e).__name__
    raise Undetermined(f"cannot read {url}: {last}")


def document(source: str, name: str) -> dict:
    """A JSON document of `source`; a directory source names it with `.json`."""
    web = source.startswith(("http://", "https://"))
    raw = read(source, name if web else f"{name}.json")
    try:
        value = json.loads(raw)
    except ValueError as e:
        raise Undetermined(f"{name} is not JSON: {e}") from e
    if not isinstance(value, dict):
        raise Undetermined(f"{name} is not a JSON object")
    return value


def pointer(source: str) -> dict:
    """The official index's entry of the pointer file, checked for the fields used."""
    raw = read(source)
    try:
        doc = json.loads(raw)
    except ValueError as e:
        raise Undetermined(f"the pointer file is not JSON: {e}") from e
    if not isinstance(doc, dict) or doc.get("format_version") not in POINTER_FORMATS:
        got = doc.get("format_version") if isinstance(doc, dict) else None
        raise Undetermined(f"the pointer file has format_version {got!r}; this script knows {POINTER_FORMATS}")
    try:
        entry = doc["indexes"][INDEX]
        fields = (str(entry["index_version"]), str(entry["artifact"]["name"]), str(entry["artifact"]["sha256"]))
    except (KeyError, TypeError) as e:
        raise Undetermined(f"the pointer file has no {e} for the {INDEX} index") from e
    return {"index_version": fields[0], "name": fields[1], "sha256": fields[2]}


def recipe_text(artifact: bytes) -> str:
    try:
        with tarfile.open(fileobj=io.BytesIO(artifact), mode="r:gz") as tar:
            for member in tar.getmembers():
                if member.isfile() and os.path.normpath(member.name).endswith(RECIPE):
                    return tar.extractfile(member).read().decode("utf-8")
    except (tarfile.TarError, OSError, UnicodeDecodeError) as e:
        raise Undetermined(f"the index artifact cannot be read: {e}") from e
    raise Undetermined(f"the index artifact has no {RECIPE}")


def tables(text: str) -> dict[str, str]:
    """What each system reads of the recipe's `xpm`: its own table, and the images' after it."""
    head = re.search(r"^\s*xpm\s*=\s*\{\s*$", text, re.M)
    if not head:
        raise Undetermined(f"{RECIPE} has no xpm table")
    body = text[head.end():]
    starts = [(m.group(1), m.end()) for m in re.finditer(r"^\s*(\w+)\s*=\s*\{\s*$", body, re.M)
              if m.group(1) in (IMAGES, *TABLES)]
    out = {}
    for i, (name, begin) in enumerate(starts):
        out[name] = body[begin:starts[i + 1][1] if i + 1 < len(starts) else len(body)]
    if images := out.pop(IMAGES, None):
        out = {t: out.get(t, "") + images for t in TABLES}
    missing = [t for t in TABLES if t not in out]
    if missing:
        raise Undetermined(f"{RECIPE} has no {', '.join(missing)} table in its xpm")
    return out


def lag(text: str, version: str, latest: bool) -> str:
    """Why the recipe does not serve `version`, or "" when it does."""
    has_entry = re.compile(r'\["' + re.escape(version) + r'"\]\s*=')
    ref = re.compile(r'\["latest"\]\s*=\s*\{\s*ref\s*=\s*"([^"]+)"')
    absent, behind = [], []
    for name, table in tables(text).items():
        if not has_entry.search(table):
            absent.append(name)
        if latest:
            found = ref.search(table)
            if not found:
                raise Undetermined(f"the {name} table of {RECIPE} has no latest reference")
            if found.group(1) != version:
                behind.append(f"{name} ({found.group(1)})")
    if absent:
        return f"{RECIPE} has no entry {version} in {', '.join(absent)}"
    if behind:
        return f"latest is not {version} in {', '.join(behind)}"
    return ""


def published_hours(releases: str, version: str) -> float:
    """Hours since the release `v<version>` was published."""
    release = document(releases, f"tags/v{version}")
    try:
        when = datetime.datetime.fromisoformat(str(release["published_at"]).replace("Z", "+00:00"))
    except (KeyError, ValueError) as e:
        raise Undetermined(f"release v{version} has no readable published_at") from e
    return (datetime.datetime.now(datetime.timezone.utc) - when).total_seconds() / 3600


def evaluate(version: str, latest: bool, grace: float, pointers: str, artifacts: str, releases: str) -> tuple[int, dict]:
    result = {"version": version, "served": False, "reason": "", "index_version": "", "age_hours": None, "verdict": "undetermined"}
    code = 2
    try:
        result["age_hours"] = round(published_hours(releases, version), 2)
        point = pointer(pointers)
        result["index_version"] = point["index_version"]
        blob = read(artifacts, f"v{point['index_version']}/{point['name']}")
        digest = hashlib.sha256(blob).hexdigest()
        if digest != point["sha256"]:
            result["reason"] = f"the artifact {point['name']} has sha256 {digest[:12]}, the pointer says {point['sha256'][:12]}"
        else:
            result["reason"] = lag(recipe_text(blob), version, latest)
        result["served"] = not result["reason"]
        code, result["verdict"] = (0, "served") if result["served"] else \
            (1, "lagging") if result["age_hours"] < grace else (3, "overdue")
    except Undetermined as e:
        result["reason"] = str(e)
    except Exception as e:  # noqa: BLE001 -- an exit status of 1 means "lagging": never by accident
        result["reason"] = f"unexpected {type(e).__name__}: {e}"
    return code, result


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("version")
    ap.add_argument("--latest", action="store_true", help="also require each table's latest to be the version")
    ap.add_argument("--grace-hours", type=float, default=GRACE_HOURS)
    ap.add_argument("--pointers", default=POINTERS)
    ap.add_argument("--artifacts", default=ARTIFACTS)
    ap.add_argument("--releases", default=RELEASES)
    args = ap.parse_args(argv)
    code, result = evaluate(args.version.removeprefix("v"), args.latest, args.grace_hours,
                            args.pointers, args.artifacts, args.releases)
    print(json.dumps(result))
    return code


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
