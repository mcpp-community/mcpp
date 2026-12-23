#!/usr/bin/env python3
"""CI's layout: .github/ci.toml, the caches a run keeps and replaces, and the mirror's records.

The actions that read the lanes have tests of their own (.github/actions/repo-mirror/tests).
"""
import importlib.util
import json
import os
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def module(path):
    spec = importlib.util.spec_from_file_location(Path(path).stem, ROOT / path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


caches = module(".github/tools/prune_caches.py")
mirror = module(".github/actions/repo-mirror/repo_mirror.py")
pin = module(".github/tools/check_xlings_pin.py")


class Layout(unittest.TestCase):
    config = mirror.load(ROOT / ".github/ci.toml")
    builds = {"build-linux", "build-linux-arm", "build-macos", "build-windows"}

    def lanes(self, chosen, part):
        return set(mirror.select(self.config, chosen, part))

    def test_the_two_repositories_share_a_full_set(self):
        main, other = self.lanes("full", "main"), self.lanes("full", "mirror")
        self.assertEqual(main | other, self.lanes("full", "all"))
        self.assertLessEqual(main & other, self.builds)

    def test_the_mirror_runs_half_of_the_macos_jobs_or_more(self):
        count = {o: sum(l.get("macos", 0) for l in self.config["lanes"].values() if l["in"] == o) for o in ("main", "mirror")}
        self.assertGreaterEqual(count["mirror"], max(5, count["main"]), count)

    def test_a_pull_request_builds_every_host_and_tests_what_it_affects(self):
        run = self.lanes("pr", "all")
        self.assertLessEqual(self.builds | {"unit-linux", "linux-e2e", "windows", "windows-e2e", "macos", "macos-e2e"}, run)
        self.assertFalse(run & {"macos-27", "target-matrix", "release-form", "openkal"}, run)

    def test_a_push_to_main_builds_for_the_caches_and_tests_nothing(self):
        for part, builds in (("main", self.builds - {"build-linux-arm"}), ("mirror", self.builds)):
            run = self.lanes("main", part)
            self.assertEqual(run & self.builds, builds)
            self.assertFalse(run & {"unit-linux", "windows-e2e", "macos-e2e", "target-matrix", "upgrade"}, run)

    def test_the_xlings_pin(self):
        self.assertEqual(pin.check(ROOT), [])
        self.assertIn("raise the key `xlings`", pin.check(ROOT, "2999.1.1.1")[0])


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
            records = {"std/a": "std-module.json", "unit/57/k/m": "manifest.tsv", "pkg/ns/p@1/key": "entry.json"}
            for entry, record in records.items():
                (cache / entry).mkdir(parents=True)
                (cache / entry / record).write_text("x")
                # Saved by a run an hour ago: mcpp states a use at most once in 12 hours.
                os.utime(cache / entry / record, (time.time() - 3600,) * 2)
            subprocess.run(["bash", tool, "mark", str(cache), state], check=True, capture_output=True)
            os.utime(state, (time.time() - 60,) * 2)
            used = cache / "std/a/std-module.json"
            self.assertGreater(time.time() - used.stat().st_mtime, 12 * 3600)
            self.assertLess(time.time() - used.stat().st_mtime, 30 * 86400)  # not old enough to be collected
            os.utime(used)
            (cache / "unit/58/k/m").mkdir(parents=True)
            (cache / "unit/58/k/m/manifest.tsv").write_text("x")
            out = subprocess.run(["bash", tool, "trim", str(cache), state], check=True, capture_output=True, text=True)
            self.assertEqual(out.stdout.strip(), "new=1")
            left = sorted(p.parent.relative_to(cache).as_posix() for p in cache.rglob("*") if p.is_file())
            self.assertEqual(left, ["std/a", "unit/58/k/m"])  # and no package


class History(unittest.TestCase):
    def test_the_records_live_as_long_as_the_mark_that_names_them(self):
        places = {"workflows/ci.yml": ("name: tested-full", "name: mirror-records"),
                  "actions/test-report/action.yml": ("name: ${{ inputs.name }}",),
                  **{f"workflows/ci-{host}-e2e.yml": ("name: e2e-store-",) for host in ("linux", "macos", "windows")}}
        for path, names in places.items():
            text = (ROOT / ".github" / path).read_text(encoding="utf-8")
            for name in names:
                with self.subTest(path=path, name=name):
                    self.assertRegex(text[text.index(name):][:400], r"^[^\0]*?retention-days: 90\b")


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
