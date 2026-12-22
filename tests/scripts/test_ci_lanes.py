#!/usr/bin/env python3
"""The lanes of a CI run (.github/tools/ci_lanes.py) and the caches a run replaces (prune_caches.py)."""
import copy
import importlib.util
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def module(name):
    spec = importlib.util.spec_from_file_location(name, ROOT / f".github/tools/{name}.py")
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


lanes, caches = module("ci_lanes"), module("prune_caches")


class Lanes(unittest.TestCase):
    config = lanes.load()

    def test_two_parts_of_a_full_set_are_the_whole_set(self):
        whole = lanes.select(self.config, "full", "all")
        main, mirror = (lanes.select(self.config, "full", p) for p in ("main", "mirror"))
        builds = set(lanes.BUILDS.values())
        self.assertEqual(set(main) | set(mirror), set(whole))
        self.assertEqual((set(main) & set(mirror)) - builds, set())
        self.assertEqual(len(whole), len(set(whole)))

    def test_each_part_builds_what_its_lanes_need(self):
        for part in ("all", "main", "mirror"):
            for chosen in lanes.SETS:
                run = lanes.select(self.config, chosen, part)
                for lane in run:
                    for host in self.config["lanes"].get(lane, {}).get("builds", []):
                        self.assertIn(lanes.BUILDS[host], run, f"{chosen}/{part}: {lane}")

    def test_a_pull_request_runs_in_one_repository(self):
        run = lanes.select(self.config, "pr", "all")
        for lane in ("unit-linux", "linux-e2e", "windows", "windows-e2e", "macos", "macos-e2e", "linux"):
            self.assertIn(lane, run)
        for lane in ("macos-27", "target-matrix", "release-form", "openkal"):
            self.assertNotIn(lane, run)

    def test_main_tests_nothing_and_builds_every_host_its_full_set_needs(self):
        for part, builds in (("main", {"build-linux", "build-macos", "build-windows"}),
                             ("mirror", set(lanes.BUILDS.values()))):
            run = set(lanes.select(self.config, "main", part))
            self.assertEqual(run & set(lanes.BUILDS.values()), builds)
            self.assertEqual(run & {"unit-linux", "windows-e2e", "macos-e2e", "target-matrix"}, set())

    def test_the_repository_agrees(self):
        self.assertEqual(lanes.check(ROOT, None), [])

    def test_a_pin_below_the_floor_is_named(self):
        wrong = lanes.check(ROOT, "2999.1.1.1")
        self.assertEqual(len(wrong), 1)
        self.assertIn("raise the key `xlings`", wrong[0])

    def test_faults_are_found(self):
        config = copy.deepcopy(self.config)
        config["lanes"]["nowhere"] = {"in": "elsewhere", "sets": ["pr"], "builds": ["amiga"]}
        config["lanes"]["macos-27-e2e"]["in"] = "main"
        load, lanes.load = lanes.load, lambda root=ROOT: config
        try:
            text = "\n".join(lanes.check(ROOT, None))
        finally:
            lanes.load = load
        for part in ("lane nowhere states no owner", "unknown host: amiga", "no job starts by the lane nowhere",
                     "the mirror takes half or more"):
            self.assertIn(part, text)


class Caches(unittest.TestCase):
    sha = "0123456789abcdef0123456789abcdef01234567"

    def cache(self, key, ref="refs/heads/main", at="1"):
        return {"key": key, "ref": ref, "created_at": at, "size_in_bytes": 1, "id": key}

    def test_the_newest_generation_of_each_lane_stays(self):
        kept = self.cache(f"mcpp-compiled-Linux-X64-tests-{self.sha}-12-1", at="3")
        old = self.cache(f"mcpp-compiled-Linux-X64-tests-{self.sha}-11-1", at="2")
        other = self.cache(f"mcpp-compiled-Linux-X64-tests-macos-15-{self.sha}-11-1", at="1")
        box = self.cache("mcpp-sandbox-Linux-X64-ci3-xl2026.12.22.1-aa", at="2")
        older = self.cache("mcpp-sandbox-Linux-X64-ci3-xl2026.12.21.1-bb", at="1")
        foreign = self.cache("somebody-elses", at="0")
        gone = caches.superseded([old, kept, other, box, older, foreign], "refs/heads/main", lambda ref: False)
        self.assertEqual([c["id"] for c in gone], [old["id"], older["id"]])

    def test_the_caches_of_a_closed_pull_request_go(self):
        a, b = (self.cache(f"mcpp-compiled-Linux-X64-build-{self.sha}-1-1", ref=f"refs/pull/{n}/merge") for n in (1, 2))
        gone = caches.superseded([a, b], "refs/heads/main", lambda ref: ref == "refs/pull/1/merge")
        self.assertEqual(gone, [a])


class CompileCache(unittest.TestCase):
    def test_unused_entries_are_left_out_and_new_ones_counted(self):
        tool = str(ROOT / ".github/tools/compile_cache.sh")
        with tempfile.TemporaryDirectory() as d:
            cache, state = Path(d, "v1"), str(Path(d, "state"))
            import os
            records = {"std/a": "std-module.json", "unit/57/k/m": "manifest.tsv", "pkg/ns/p@1/key": "entry.json"}
            for entry, record in records.items():
                (cache / entry).mkdir(parents=True)
                (cache / entry / record).write_text("x")
                os.utime(cache / entry / record, (1e9, 1e9))
            subprocess.run(["bash", tool, "mark", str(cache), state], check=True, capture_output=True)
            os.utime(state, (1.1e9, 1.1e9))
            os.utime(cache / "std/a/std-module.json", (1.2e9, 1.2e9))
            (cache / "unit/58/k/m").mkdir(parents=True)
            (cache / "unit/58/k/m/manifest.tsv").write_text("x")
            out = subprocess.run(["bash", tool, "trim", str(cache), state], check=True, capture_output=True, text=True)
            self.assertEqual(out.stdout.strip(), "new=1")
            left = sorted(p.parent.relative_to(cache).as_posix() for p in cache.rglob("*") if p.is_file())
            self.assertEqual(left, ["std/a", "unit/58/k/m"])


class Regroup(unittest.TestCase):
    def test_the_mirrors_runs_join_the_group(self):
        with tempfile.TemporaryDirectory() as d:
            store = Path(d)
            (store / "runs/r1").mkdir(parents=True)
            run = {"id": "r1", "group": "7", "ms": 3}
            (store / "runs/r1/run.json").write_text(json.dumps(run))
            (store / "index.ndjson").write_text(json.dumps(run) + "\n" + json.dumps({"id": "r0", "group": "1"}) + "\n")
            subprocess.run([sys.executable, str(ROOT / ".github/tools/test_history.py"), "regroup", d, "7", "9"],
                           check=True, capture_output=True)
            groups = [json.loads(l)["group"] for l in (store / "index.ndjson").read_text().splitlines()]
            self.assertEqual(groups, ["9", "1"])
            self.assertEqual(json.loads((store / "runs/r1/run.json").read_text())["group"], "9")


if __name__ == "__main__":
    unittest.main()
