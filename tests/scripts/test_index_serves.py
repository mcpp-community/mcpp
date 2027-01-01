#!/usr/bin/env python3
"""Whether the package index serves a release (.github/tools/index_serves.py),
and the verdict the callers act on; offline, the three sources are fixtures."""

from __future__ import annotations

import datetime
import hashlib
import http.client
import importlib.util
import io
import json
import subprocess
import sys
import tarfile
import tempfile
import unittest
import unittest.mock
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SCRIPT = ROOT / ".github/tools/index_serves.py"
spec = importlib.util.spec_from_file_location("index_serves", SCRIPT)
serves = importlib.util.module_from_spec(spec)
spec.loader.exec_module(serves)

OLD, NEW = "2026.12.5.3", "2026.12.7.1"


def recipe(latest: str, versions: list[str], tables=("linux", "macosx", "windows")) -> str:
    body = "".join(
        f'        {t} = {{\n            ["latest"] = {{ ref = "{latest}" }},\n'
        + "".join(f'            ["{v}"] = {{ url = "XLINGS_RES" }},\n' for v in versions)
        + "        },\n"
        for t in tables)
    # The autoupdate block names the platform tables too: they are not the xpm's.
    return ('package = {\n    extensions = {\n        autoupdate = {\n            url = {\n'
            '                linux = {\n                    x86_64 = "u",\n                },\n'
            '            },\n        },\n    },\n    xpm = {\n        source = "xlings-res",\n'
            + body + "    },\n}\n")


class Fixture:
    """A pointer file, the artifact it names, and the releases API of the repository."""

    def __init__(self, root: Path):
        self.root = root
        self.pointers = root / "pointers.json"
        self.artifacts = root / "artifacts"
        self.releases = root / "releases"
        (self.releases / "tags").mkdir(parents=True)

    def index(self, text: str | None, *, index_version="abc12345", sha=None, fmt=2, entry=None) -> None:
        name = f"xim-index-{index_version}.tar.gz"
        blob = io.BytesIO()
        with tarfile.open(fileobj=blob, mode="w:gz") as tar:
            if text is not None:
                data = text.encode()
                info = tarfile.TarInfo("./pkgs/m/mcpp.lua")
                info.size = len(data)
                tar.addfile(info, io.BytesIO(data))
        data = blob.getvalue()
        (self.artifacts / f"v{index_version}").mkdir(parents=True, exist_ok=True)
        (self.artifacts / f"v{index_version}" / name).write_bytes(data)
        doc = {"format_version": fmt, "indexes": {"xim": entry if entry is not None else {
            "index_version": index_version,
            "artifact": {"name": name, "sha256": sha or hashlib.sha256(data).hexdigest()}}}}
        self.pointers.write_text(json.dumps(doc))

    def release(self, version: str, age_hours: float) -> None:
        when = datetime.datetime.now(datetime.timezone.utc) - datetime.timedelta(hours=age_hours)
        (self.releases / "tags" / f"v{version}.json").write_text(
            json.dumps({"tag_name": f"v{version}", "published_at": when.strftime("%Y-%m-%dT%H:%M:%SZ")}))

    def ask(self, version: str, *, latest=False, grace=6.0) -> tuple[int, dict]:
        return serves.evaluate(version, latest, grace, str(self.pointers), str(self.artifacts), str(self.releases))


class IndexServes(unittest.TestCase):
    def setUp(self):
        self._dir = tempfile.TemporaryDirectory()
        self.addCleanup(self._dir.cleanup)
        self.fx = Fixture(Path(self._dir.name))

    def test_served_when_every_table_carries_the_version(self):
        self.fx.index(recipe(NEW, [NEW, OLD]))
        self.fx.release(NEW, 1)
        code, out = self.fx.ask(NEW, latest=True)
        self.assertEqual((code, out["verdict"], out["served"], out["reason"]), (0, "served", True, ""))
        self.assertEqual(out["index_version"], "abc12345")

    def test_a_version_the_recipe_lacks_is_lagging_within_the_grace(self):
        self.fx.index(recipe(OLD, [OLD]))
        self.fx.release(NEW, 1)
        code, out = self.fx.ask(NEW)
        self.assertEqual((code, out["verdict"]), (1, "lagging"))
        self.assertIn("linux, macosx, windows", out["reason"])

    def test_one_table_without_the_version_is_not_served(self):
        text = recipe(NEW, [NEW])
        # drop the version from the windows table only
        head, _, tail = text.rpartition("        windows = {")
        text = head + "        windows = {" + tail.replace(f'            ["{NEW}"] = {{ url = "XLINGS_RES" }},\n', "")
        self.fx.index(text)
        self.fx.release(NEW, 1)
        code, out = self.fx.ask(NEW)
        self.assertEqual((code, out["verdict"]), (1, "lagging"))
        self.assertTrue(out["reason"].endswith("in windows"), out["reason"])

    def test_a_version_in_the_table_of_the_images_is_there_for_every_system(self):
        images = recipe(NEW, [NEW], tables=("openkal",))
        systems = "".join(f'        {t} = {{\n            inherits = "openkal",\n            ["{OLD}"] = {{ }},\n        }},\n'
                          for t in ("linux", "macosx", "windows"))
        beside = images.replace("        openkal = {\n", systems + "        openkal = {\n")
        after = images.replace("        },\n    },\n}\n", "        },\n" + systems + "    },\n}\n")
        for text in (images, beside, after):
            self.assertEqual(serves.lag(text, NEW, True), "")
            self.assertIn("linux, macosx, windows", serves.lag(text, "2026.12.9.1", False))
        self.assertEqual(serves.lag(beside, OLD, False), "")
        self.assertIn("latest is not", serves.lag(beside, OLD, True))

    def test_latest_still_naming_the_old_version_fails_only_with_the_flag(self):
        self.fx.index(recipe(OLD, [NEW, OLD]))
        self.fx.release(NEW, 1)
        self.assertEqual(self.fx.ask(NEW)[0], 0)
        code, out = self.fx.ask(NEW, latest=True)
        self.assertEqual((code, out["verdict"]), (1, "lagging"))
        self.assertIn(f"latest is not {NEW}", out["reason"])

    def test_a_digest_that_differs_from_the_pointer_is_lagging(self):
        self.fx.index(recipe(NEW, [NEW]), sha="0" * 64)
        self.fx.release(NEW, 1)
        code, out = self.fx.ask(NEW)
        self.assertEqual((code, out["verdict"]), (1, "lagging"))
        self.assertIn("sha256", out["reason"])

    def test_older_than_the_grace_is_overdue(self):
        self.fx.index(recipe(OLD, [OLD]))
        self.fx.release(NEW, 7)
        code, out = self.fx.ask(NEW)
        self.assertEqual((code, out["verdict"]), (3, "overdue"))
        self.assertGreaterEqual(out["age_hours"], 7)
        self.assertEqual(self.fx.ask(NEW, grace=8)[0], 1)

    def test_served_is_served_at_any_age(self):
        self.fx.index(recipe(NEW, [NEW]))
        self.fx.release(NEW, 900)
        self.assertEqual(self.fx.ask(NEW)[0], 0)

    def test_an_unknown_pointer_format_is_undetermined_not_lagging(self):
        self.fx.index(recipe(NEW, [NEW]), fmt=3)
        self.fx.release(NEW, 1)
        code, out = self.fx.ask(NEW)
        self.assertEqual((code, out["verdict"]), (2, "undetermined"))
        self.assertIn("format_version 3", out["reason"])

    def test_a_pointer_without_the_artifact_fields_is_undetermined(self):
        self.fx.index(recipe(NEW, [NEW]), entry={"index_version": "abc12345"})
        self.fx.release(NEW, 1)
        code, out = self.fx.ask(NEW)
        self.assertEqual((code, out["verdict"]), (2, "undetermined"))
        self.assertIn("artifact", out["reason"])

    def test_a_recipe_without_latest_references_is_undetermined_with_the_flag(self):
        text = recipe(NEW, [NEW]).replace(f'            ["latest"] = {{ ref = "{NEW}" }},\n', "")
        self.fx.index(text)
        self.fx.release(NEW, 1)
        self.assertEqual(self.fx.ask(NEW)[0], 0)
        code, out = self.fx.ask(NEW, latest=True)
        self.assertEqual((code, out["verdict"]), (2, "undetermined"))
        self.assertIn("no latest reference", out["reason"])

    def test_a_recipe_missing_a_platform_table_is_undetermined(self):
        self.fx.index(recipe(NEW, [NEW], tables=("linux", "windows")))
        self.fx.release(NEW, 1)
        code, out = self.fx.ask(NEW)
        self.assertEqual((code, out["verdict"]), (2, "undetermined"))
        self.assertIn("no macosx table", out["reason"])

    def test_an_artifact_without_the_recipe_is_undetermined(self):
        self.fx.index(None)
        self.fx.release(NEW, 1)
        code, out = self.fx.ask(NEW)
        self.assertEqual((code, out["verdict"]), (2, "undetermined"))
        self.assertIn("pkgs/m/mcpp.lua", out["reason"])

    def test_the_autoupdate_block_is_not_a_platform_table(self):
        # Its `linux = {` precedes the xpm: a version listed only there is not served.
        text = recipe(OLD, [OLD]).replace('x86_64 = "u"', f'["{NEW}"] = "u"')
        self.fx.index(text)
        self.fx.release(NEW, 1)
        self.assertEqual(self.fx.ask(NEW)[0], 1)

    def test_an_unreadable_source_is_undetermined(self):
        self.fx.release(NEW, 1)
        code, out = self.fx.ask(NEW)  # no pointer file was written
        self.assertEqual((code, out["verdict"]), (2, "undetermined"))
        code, out = serves.evaluate(NEW, False, 6.0, str(self.fx.pointers), str(self.fx.artifacts),
                                    str(self.fx.releases / "absent"))
        self.assertEqual(code, 2)

    def test_a_response_cut_short_is_undetermined_after_the_retries(self):
        with unittest.mock.patch("urllib.request.urlopen", side_effect=http.client.IncompleteRead(b"x", 5)), \
             unittest.mock.patch("time.sleep"):
            self.fx.release(NEW, 1)
            code, out = serves.evaluate(NEW, False, 6.0, "https://example.invalid/p.json",
                                        str(self.fx.artifacts), "https://example.invalid/r")
        self.assertEqual((code, out["verdict"]), (2, "undetermined"))

    def test_an_error_nobody_foresaw_is_undetermined_never_lagging(self):
        # Exit 1 means "not yet": a traceback (also 1) must not be read as that.
        self.fx.index(recipe(NEW, [NEW]))
        self.fx.release(NEW, 1)
        with unittest.mock.patch.object(serves, "pointer", side_effect=ValueError("boom")):
            code, out = self.fx.ask(NEW)
        self.assertEqual((code, out["verdict"]), (2, "undetermined"))
        self.assertIn("ValueError", out["reason"])

    def test_the_command_line_prints_one_json_object_and_the_status(self):
        self.fx.index(recipe(OLD, [OLD]))
        self.fx.release(NEW, 1)
        run = subprocess.run(
            [sys.executable, "-I", str(SCRIPT), f"v{NEW}", "--pointers", str(self.fx.pointers),
             "--artifacts", str(self.fx.artifacts), "--releases", str(self.fx.releases)],
            capture_output=True, text=True)
        self.assertEqual(run.returncode, 1)
        out = json.loads(run.stdout)
        self.assertEqual((out["version"], out["verdict"]), (NEW, "lagging"))


if __name__ == "__main__":
    unittest.main()
