#!/usr/bin/env python3
"""The index entry a release proposes (.github/tools/index_pr.py), and the order
in which the release publishes (release.yml `publish-ecosystem`); offline, no
pull request."""

from __future__ import annotations

import importlib.util
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SCRIPT = ROOT / ".github/tools/index_pr.py"
spec = importlib.util.spec_from_file_location("index_pr", SCRIPT)
index_pr = importlib.util.module_from_spec(spec)
spec.loader.exec_module(index_pr)

RECIPE = '''package = {
    xpm = {
        linux = {
            ["latest"] = { ref = "2026.11.12.1" },
            ["2026.11.12.1"] = {
                x86_64 = {
                    url = { GLOBAL = "g", CN = "c" },
                    sha256 = "old",
                },
            },
        },
        macosx = {
            ["latest"] = { ref = "2026.11.12.1" },
        },
        windows = {
            ["latest"] = { ref = "2026.11.12.1" },
        },
    },
}
'''

MANIFEST = {
    "schema": 2,
    "version": "2026.11.13.1",
    "tag": "v2026.11.13.1",
    "assets": [
        {"form": "bundle", "name": "mcpp-2026.11.13.1-openkal-bundle.tar.gz", "sha256": "a" * 64,
         "hosts": ["linux-aarch64", "linux-x86_64", "macos-aarch64", "macos-x86_64", "windows-x86_64"],
         "arches": ["aarch64", "x86_64"]},
        {"form": "okb", "name": "mcpp-2026.11.13.1.okb", "sha256": "c" * 64},
    ],
}


class IndexEntry(unittest.TestCase):
    def edited(self) -> str:
        return index_pr.edit(RECIPE, "mcpp", MANIFEST["version"], index_pr.entries(MANIFEST))

    def test_each_table_gains_the_version_and_its_latest(self):
        text = self.edited()
        self.assertEqual(text.count('["2026.11.13.1"] = {'), 3)
        self.assertEqual(text.count('["latest"] = { ref = "2026.11.13.1" }'), 3)
        self.assertNotIn('["latest"] = { ref = "2026.11.12.1" }', text)
        self.assertIn('sha256 = "old"', text)  # an existing version is unchanged

    def test_the_entry_is_the_okb_on_both_mirrors_with_its_digest(self):
        text = self.edited()
        # Written out, per architecture: the index's updater compares the url with its declared
        # matrix and does not expand a template (xim-pkgindex#2181).
        self.assertIn('GLOBAL = "https://github.com/xlings-res/mcpp/releases/download/2026.11.13.1/mcpp-2026.11.13.1.okb"', text)
        self.assertIn('CN = "https://gitcode.com/xlings-res/mcpp/releases/download/2026.11.13.1/mcpp-2026.11.13.1.okb"', text)
        self.assertNotIn("${", text.split('["2026.11.13.1"] = {', 1)[1])
        self.assertNotIn("a" * 64, text)  # the bundle is not the index's
        self.assertEqual(text.count('sha256 = "' + "c" * 64 + '"'), 5)

    def test_a_table_lists_the_architectures_the_bundle_runs_on(self):
        tables = index_pr.entries(MANIFEST)
        self.assertEqual(sorted(tables), ["linux", "macosx", "windows"])
        self.assertEqual(sorted(tables["macosx"][0]), ["aarch64", "x86_64"])
        self.assertEqual(tables["windows"][0], ["x86_64"])
        windows = self.edited().split("        windows = {")[1]
        self.assertIn('                x86_64 = {', windows)
        self.assertNotIn("aarch64", windows)

    def test_a_table_keeps_to_the_architectures_its_recipe_serves(self):
        # The recipe's autoupdate URL table states what the index serves: xlings has no build for
        # macOS x86_64, so the bundle's runner there is not written into the index.
        autoupdate = '''    extensions = {
        autoupdate = {
            GLOBAL = {
                url = {
                    linux = {
                        aarch64 = "https://example.invalid/a.okb",
                        x86_64 = "https://example.invalid/a.okb",
                    },
                    macosx = {
                        aarch64 = "https://example.invalid/a.okb",
                    },
                    windows = {
                        x86_64 = "https://example.invalid/a.okb",
                    },
                },
            },
        },
    },
'''
        recipe = RECIPE.replace("package = {\n", "package = {\n" + autoupdate, 1)
        self.assertEqual(index_pr.served(recipe)["macosx"], {"aarch64"})
        text = index_pr.edit(recipe, "mcpp", MANIFEST["version"], index_pr.entries(MANIFEST))
        text = text.split("    xpm = {", 1)[1]
        macosx = text.split("        macosx = {")[1].split("        windows = {")[0]
        self.assertIn('                aarch64 = {', macosx)
        self.assertNotIn("x86_64", macosx)
        linux = text.split("        linux = {")[1].split("        macosx = {")[0]
        self.assertIn("x86_64", linux)

    def test_a_recipe_with_a_table_of_images_gets_the_version_there_alone(self):
        recipe = RECIPE.replace("        linux = {\n", """        openkal = {
            ["latest"] = { ref = "2026.11.12.2" },
        },
        linux = {
            inherits = "openkal",
""", 1)
        text = index_pr.edit(recipe, "mcpp", MANIFEST["version"], index_pr.entries(MANIFEST))
        self.assertEqual(text.count('["2026.11.13.1"] = {'), 1)
        images = text.split("        openkal = {")[1].split("        linux = {")[0]
        self.assertIn('["latest"] = { ref = "2026.11.13.1" }', images)
        self.assertEqual(images.count('sha256 = "' + "c" * 64 + '"'), 2)
        self.assertEqual(text.split("        linux = {")[1], recipe.split("        linux = {")[1])

    def test_a_schema_1_manifest_is_refused(self):
        with self.assertRaises(SystemExit):
            index_pr.entries({"schema": 1, "version": "1", "assets": []})

    def test_a_second_edit_changes_nothing(self):
        once = self.edited()
        self.assertEqual(index_pr.edit(once, "mcpp", MANIFEST["version"], index_pr.entries(MANIFEST)), once)

    def test_the_marker_is_the_updaters(self):
        self.assertEqual(index_pr.marker("mcpp", "2026.11.13.1"),
                         '<!-- xpkgindex-update: {"id":"xim:mcpp","candidate":"2026.11.13.1"} -->')


class Publication(unittest.TestCase):
    """release.yml: GitHub mirror, then the index pull request, then GitCode only when asked."""

    def job(self) -> str:
        text = (ROOT / ".github/workflows/release.yml").read_text()
        return text.split("\n  publish-ecosystem:\n")[1]

    def steps(self) -> list[str]:
        return self.job().split("\n      - name: ")[1:]

    def test_gitcode_is_an_input_off_by_default(self):
        text = (ROOT / ".github/workflows/release.yml").read_text()
        block = text.split("\n      gitcode:\n")[1].split("\n      tag:")[0].split("\njobs:")[0]
        self.assertIn("type: boolean", block)
        self.assertIn("default: false", block)
        self.assertIn("WITH_GITCODE: ${{ github.event_name == 'workflow_dispatch' && inputs.gitcode }}", self.job())

    def test_the_order_is_github_index_gitcode(self):
        names = [s.splitlines()[0] for s in self.steps()]
        github = names.index("Mirror the archives to xlings-res/mcpp on GitHub")
        index = names.index("Open the index pull request (xim-pkgindex)")
        gitcode = names.index("Mirror the archives to GitCode")
        self.assertLess(github, index)
        self.assertLess(index, gitcode)

    def test_only_the_gitcode_step_reaches_gitcode(self):
        for step in self.steps():
            name = step.splitlines()[0]
            if name == "Mirror the archives to GitCode":
                self.assertIn("env.WITH_GITCODE == 'true'", step)
                self.assertIn("MIRROR_HOSTS: gitcode", step)
                self.assertIn("GITANY_TOKEN_GITCODE: ${{ secrets.GITCODE_TOKEN }}", step)
            else:
                self.assertNotIn("GITANY_TOKEN_GITCODE", step, name)
                if "mirror_res.sh" in step:
                    self.assertIn("MIRROR_HOSTS: gh", step, name)

    def test_gitany_is_installed_at_one_version_before_the_gitcode_step(self):
        names = [s.splitlines()[0] for s in self.steps()]
        install = names.index("Install gitany")
        self.assertLess(install, names.index("Mirror the archives to GitCode"))
        step = self.steps()[install]
        self.assertIn("env.WITH_GITCODE == 'true'", step)
        self.assertIn("uses: openxlings/setup-xlings@v1", step)
        self.assertIn("packages: xim:gitany@${{ env.GITANY_VERSION }} -g -u", step)
        self.assertRegex(self.job(), r"\n      GITANY_VERSION: '\d{4}\.\d+\.\d+\.\d+'\n")

    def test_no_vendored_gtc_remains(self):
        self.assertFalse((ROOT / ".github/tools/gtc").exists())
        self.assertNotIn("gtc", self.job())

    def test_the_index_reads_the_sealed_manifest(self):
        step = next(s for s in self.steps() if s.startswith("Open the index pull request"))
        self.assertIn("index_pr.py --manifest sealed/mcpp-release.json", step)
        self.assertNotIn("bump_index.sh", self.job())


if __name__ == "__main__":
    unittest.main()
