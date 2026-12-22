#!/usr/bin/env python3
"""The lanes of a CI run, from .github/ci.toml (design 2026-12-22 §4.2).

    ci_lanes.py select --set S --part P [--github-output FILE]
        The run's lanes. S is `pr`, `full` or `main`; P is `all` (every lane of the set runs
        here), `main` or `mirror` (the lanes that repository owns). Writes
          lanes=<JSON list>          the ci.yml jobs that run, the builds they need included
          toolchains_<host>=<list>   what the host's build job installs, `;` between two
    ci_lanes.py get KEY
        A value of the file (`xlings`, `repositories.mirror`).
    ci_lanes.py check [--floor VERSION]
        The file, ci.yml and the workflows agree:
          - every lane is a job of ci.yml that starts by its name in the run's lanes, and every
            such job is a lane;
          - every lane has one owner, a known set and known hosts;
          - the mirror runs half of the macOS jobs or more, and five or more;
          - no workflow ci.yml calls reads `github.event_name`: a run in the mirror is always a
            push, so what a job does follows from the outputs of `changes`;
          - every workflow a schedule, a tag, a label or another run starts names the repository it
            runs in: the mirror holds every workflow file;
          - xlings is installed by .github/actions/setup-xlings alone, `latest` where the lane's
            subject is a new machine, and the pin is not below FLOOR.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SETS = ("pr", "full", "main")
OWNERS = ("main", "mirror")
BUILDS = {"linux-x86_64": "build-linux", "linux-aarch64": "build-linux-arm",
          "macos-arm64": "build-macos", "windows-x86_64": "build-windows"}
# Where an xlings is installed without the pin: the subject is what a new user's machine gets, or
# the repository is another one's (project-test).
UNPINNED = {
    ".github/actions/setup-xlings/action.yml", ".github/actions/project-test/action.yml",
    ".github/workflows/ci-bootstrap.yml", ".github/workflows/ci-fresh-install.yml",
    ".github/workflows/ci-aarch64-fresh-install.yml", ".github/workflows/ci-reuse.yml",
    ".github/workflows/ci-arm64-published-cn.yml", ".github/workflows/bootstrap-macos.yml",
    ".github/workflows/release.yml", ".github/workflows/aur-publish.yml",
    ".github/workflows/pypi-publish.yml",
}


def load(root: Path = ROOT) -> dict:
    return tomllib.loads((root / ".github/ci.toml").read_text(encoding="utf-8"))


def select(config: dict, chosen: str, part: str) -> list[str]:
    lanes = {n: l for n, l in config["lanes"].items()
             if chosen in l["sets"] and (part == "all" or l["in"] == part)}
    builds = {h for l in lanes.values() for h in l["builds"]}
    if chosen == "main":
        # Each repository keeps the caches of every host its full set builds.
        builds |= {h for l in config["lanes"].values()
                   if part in ("all", l["in"]) and "full" in l["sets"] for h in l["builds"]}
    return [job for host, job in BUILDS.items() if host in builds] + list(lanes)


def outputs(config: dict, chosen: str, part: str) -> dict[str, str]:
    out = {"lanes": json.dumps(select(config, chosen, part))}
    for host, specs in config["toolchains"].items():
        out[f"toolchains_{host.replace('-', '_')}"] = "; ".join(specs)
    return out


def version(text: str) -> tuple[int, ...]:
    return tuple(int(x) for x in re.findall(r"\d+", text))


def called(root: Path, ci: dict) -> set[str]:
    """The workflows ci.yml calls, and those they call."""
    import yaml
    seen: set[str] = set()
    todo = [ci]
    while todo:
        for job in (todo.pop().get("jobs") or {}).values():
            uses = str(job.get("uses", ""))
            if uses.startswith("./") and uses not in seen:
                seen.add(uses)
                todo.append(yaml.safe_load((root / uses).read_text(encoding="utf-8")))
    return seen


def without_comments(text: str) -> str:
    return "\n".join(l for l in text.splitlines() if not l.lstrip().startswith("#"))


def check(root: Path, floor: str | None) -> list[str]:
    import yaml
    config, wrong = load(root), []
    lanes = config["lanes"]
    for name, lane in lanes.items():
        if lane.get("in") not in OWNERS:
            wrong.append(f"ci.toml: lane {name} states no owner (in = \"main\" or \"mirror\")")
        for s in lane.get("sets", []) or [""]:
            if s not in SETS:
                wrong.append(f"ci.toml: lane {name} names no known set: {s!r}")
        for h in lane.get("builds", []):
            if h not in BUILDS:
                wrong.append(f"ci.toml: lane {name} needs the build of an unknown host: {h}")
        unknown = set(lane) - {"in", "sets", "builds", "macos"}
        if unknown:
            wrong.append(f"ci.toml: lane {name}: unknown key(s) {', '.join(sorted(unknown))}")
    macos = {o: sum(l.get("macos", 0) for l in lanes.values() if l["in"] == o and "full" in l["sets"])
             for o in OWNERS}
    if macos["mirror"] < 5 or macos["mirror"] < macos["main"]:
        wrong.append(f"ci.toml: the mirror runs {macos['mirror']} macOS jobs and the main repository "
                     f"{macos['main']}: the mirror takes half or more, and five or more")

    ci = yaml.safe_load((root / ".github/workflows/ci.yml").read_text(encoding="utf-8"))
    starts = {}
    for job, body in ci["jobs"].items():
        m = re.search(r"contains\(fromJSON\(needs\.lanes\.outputs\.lanes \|\| '\[\]'\), '([^']+)'\)", str(body.get("if", "")))
        if m:
            starts[job] = m.group(1)
    for job, lane in starts.items():
        if job != lane:
            wrong.append(f"ci.yml: the job {job} starts by the lane {lane}")
        if job not in lanes and job not in BUILDS.values():
            wrong.append(f"ci.yml: the job {job} is no lane of ci.toml")
    for name in [*lanes, *BUILDS.values()]:
        if name not in starts:
            wrong.append(f"ci.yml: no job starts by the lane {name}")
        elif name not in str(ci["jobs"].get("verdict", {}).get("needs", "")):
            wrong.append(f"ci.yml: the verdict does not need the lane {name}")

    for path in sorted(called(root, ci)):
        for n, line in enumerate((root / path).read_text(encoding="utf-8").splitlines(), 1):
            if "github.event_name" in line and not line.lstrip().startswith("#"):
                wrong.append(f"{path[2:]}:{n}: reads github.event_name; a run in the mirror is a push "
                             "whatever it verifies: take `set` or `writes` from `changes`")

    for path in sorted((root / ".github/workflows").glob("*.yml")):
        body = yaml.safe_load(path.read_text(encoding="utf-8"))
        on = body.get("on", body.get(True)) or {}
        on = on if isinstance(on, dict) else {on: None}
        rel = path.relative_to(root).as_posix()
        if path.name != "ci.yml" and set(on) & {"schedule", "push", "workflow_run", "release", "pull_request"}:
            for job, spec in body["jobs"].items():
                if not spec.get("needs") and "github.repository" not in str(spec.get("if", "")):
                    wrong.append(f"{rel}: the job {job} starts without naming the repository it runs in "
                                 "(if: github.repository == '...'); the mirror holds this file too")
    for path in [*(root / ".github/workflows").glob("*.yml"), *(root / ".github/actions").glob("*/action.yml")]:
        rel = path.relative_to(root).as_posix()
        if rel not in UNPINNED and "openxlings/setup-xlings@" in without_comments(path.read_text(encoding="utf-8")):
            wrong.append(f"{rel}: installs xlings itself; use ./.github/actions/setup-xlings, which takes "
                         "the version from .github/ci.toml")
    if floor and version(config["xlings"]) < version(floor):
        wrong.append(f"ci.toml: xlings = \"{config['xlings']}\" is below the package index's floor {floor}: "
                     "the index answers it from an older snapshot; raise the key `xlings`")
    return wrong


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command", required=True)
    s = sub.add_parser("select")
    s.add_argument("--set", required=True, choices=SETS)
    s.add_argument("--part", required=True, choices=("all", *OWNERS))
    s.add_argument("--github-output")
    g = sub.add_parser("get")
    g.add_argument("key")
    c = sub.add_parser("check")
    c.add_argument("--floor")
    args = parser.parse_args()
    if args.command == "get":
        value = load()
        for part in args.key.split("."):
            value = value[part]
        print(value)
        return 0
    if args.command == "select":
        found = outputs(load(), args.set, args.part)
        for key, value in found.items():
            print(f"{key}={value}")
        if args.github_output:
            with open(args.github_output, "a", encoding="utf-8") as out:
                out.writelines(f"{k}={v}\n" for k, v in found.items())
        return 0
    wrong = check(ROOT, args.floor)
    for w in wrong:
        print(f"::error::{w}")
    if not wrong:
        print("OK: ci.toml, ci.yml and the workflows agree")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
