#!/usr/bin/env python3
"""The GitCode leg of the release mirror (.github/tools/mirror_res.sh): the plan it
hands to gitany, the rounds it runs, and the gate it ends with; offline, `gh` and
`gitany` are stubs on PATH."""

from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SCRIPT = ROOT / ".github/tools/mirror_res.sh"
VER = "2026.1.2.3"
ASSETS = [f"mcpp-{VER}-{p}{s}" for p in ("linux-x86_64.tar.gz", "linux-aarch64.tar.gz",
                                         "macosx-arm64.tar.gz", "windows-x86_64.zip")
          for s in ("", ".sha256")]

GH = r"""#!/usr/bin/env bash
# gh release download v<ver> -R <repo> -D <dir> -p <name>
if [ "$1 $2" = "release download" ]; then
  while [ $# -gt 0 ]; do case "$1" in -D) dir=$2; shift ;; -p) name=$2; shift ;; esac; shift; done
  [ "$name" = "${STUB_MISSING:-}" ] && exit 1
  printf 'bytes of %s' "$name" > "$dir/$name"
  exit 0
fi
exit 0
"""

GITANY = r"""#!/usr/bin/env bash
echo "$*" >> "$STUB_DIR/gitany.log"
case " $* " in
  *" auth test "*) exit "${STUB_AUTH:-0}" ;;
  *" --verify"*) exit "${STUB_VERIFY:-0}" ;;
  *" mirror "*)
    while [ $# -gt 0 ]; do [ "$1" = --plan ] && plan=$2; shift; done
    n=$(cat "$STUB_DIR/n" 2>/dev/null || echo 0); n=$((n + 1)); echo "$n" > "$STUB_DIR/n"
    cp "$plan" "$STUB_DIR/plan.$n.json"
    set -- ${STUB_EXITS:-0}
    code=${!n:-${STUB_LAST:-0}}
    exit "$code" ;;
esac
exit 0
"""


class Mirror(unittest.TestCase):
    def setUp(self):
        self._dir = tempfile.TemporaryDirectory()
        self.addCleanup(self._dir.cleanup)
        self.dir = Path(self._dir.name)
        self.bin = self.dir / "bin"
        self.bin.mkdir()
        (self.bin / "gh").write_text(GH)
        (self.bin / "gitany").write_text(GITANY)
        for f in self.bin.iterdir():
            f.chmod(0o755)
        python = Path(shutil.which("python3")).parent
        self.path = f"{self.bin}:{python}:/usr/bin:/bin"

    def run_script(self, *, gitany=True, **env) -> subprocess.CompletedProcess:
        if not gitany:
            (self.bin / "gitany").unlink()
        base = {"PATH": self.path, "HOME": str(self.dir), "STUB_DIR": str(self.dir),
                "MIRROR_HOSTS": "gitcode", "MIRROR_RETRY_PAUSE": "0"}
        return subprocess.run(["bash", str(SCRIPT), "mcpp", VER], capture_output=True, text=True,
                              env={**base, **env})

    def calls(self) -> list[str]:
        log = self.dir / "gitany.log"
        return log.read_text().splitlines() if log.exists() else []

    def mirrors(self) -> list[str]:
        return [c for c in self.calls() if " mirror " in f" {c} " and "--verify" not in c]

    def test_the_plan_is_the_release_then_every_asset_with_the_digest_of_its_bytes(self):
        run = self.run_script(GITANY_TOKEN_GITCODE="t")
        self.assertEqual(run.returncode, 0, run.stderr)
        plan = json.loads((self.dir / "plan.1.json").read_text())
        self.assertEqual(plan[0], {"platform": "gitcode", "org": "xlings-res", "repo": "mcpp", "tag": VER})
        self.assertEqual({k: v for k, v in plan[1].items() if k != "assets"}, {**plan[0], "after": 0})
        files = plan[1]["assets"]
        self.assertEqual([f["file"] for f in files], ASSETS)
        for f in files:
            self.assertEqual(Path(f["path"]).name, f["file"])
            self.assertEqual(f["sha256"], hashlib.sha256(f"bytes of {f['file']}".encode()).hexdigest())

    def test_an_environment_account_runs_the_plan_and_an_anonymous_verify_ends_it(self):
        run = self.run_script(GITANY_TOKEN_GITCODE="t")
        self.assertEqual(run.returncode, 0, run.stderr)
        calls = self.calls()
        self.assertEqual(calls[0], "auth test env:gitcode")
        self.assertRegex(calls[1], r"^--account env:gitcode -P 8 --timeout \d+ mirror --plan \S+gitcode-plan\.json$")
        self.assertRegex(calls[-1], r"^--anonymous -P 8 --timeout 900 mirror --plan \S+ --verify$")
        self.assertEqual(len(calls), 3)

    def test_a_configured_account_is_named(self):
        run = self.run_script(MIRROR_GITCODE_ACCOUNT="xlings-res")
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(self.calls()[0], "auth test xlings-res")
        self.assertIn("--account xlings-res", self.mirrors()[0])

    def test_ci_is_stated_to_every_gitany_call_in_a_workflow(self):
        run = self.run_script(GITANY_TOKEN_GITCODE="t", GITHUB_ACTIONS="true")
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertTrue(all(c.startswith("--ci ") for c in self.calls()), self.calls())

    def test_a_refused_plan_run_is_repeated_up_to_three_rounds(self):
        run = self.run_script(GITANY_TOKEN_GITCODE="t", STUB_EXITS="3 5 0")
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(len(self.mirrors()), 3)
        run = self.run_script(GITANY_TOKEN_GITCODE="t", STUB_EXITS="3", STUB_LAST="3", STUB_VERIFY="7")
        self.assertNotEqual(run.returncode, 0)

    def test_every_round_that_fails_leaves_the_gate_to_decide(self):
        self.run_script(GITANY_TOKEN_GITCODE="t", STUB_EXITS="3", STUB_LAST="3")
        self.assertEqual(len(self.mirrors()), 3)
        self.assertIn("--verify", self.calls()[-1])

    def test_a_conflict_and_a_refused_plan_are_not_repeated(self):
        for code in ("8", "2"):
            (self.dir / "gitany.log").unlink(missing_ok=True)
            (self.dir / "n").unlink(missing_ok=True)
            run = self.run_script(GITANY_TOKEN_GITCODE="t", STUB_EXITS=code, STUB_VERIFY="7")
            self.assertEqual(len(self.mirrors()), 1, code)
            self.assertNotEqual(run.returncode, 0)

    def test_the_gate_is_the_verify_of_the_plan(self):
        run = self.run_script(GITANY_TOKEN_GITCODE="t", STUB_VERIFY="6")
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("does not serve every asset", run.stderr)

    def test_the_old_host_word_is_refused_naming_the_new_one(self):
        run = self.run_script(MIRROR_HOSTS="gtc", GITANY_TOKEN_GITCODE="t")
        self.assertEqual(run.returncode, 2)
        self.assertIn("MIRROR_HOSTS=gitcode", run.stderr)
        self.assertEqual(self.calls(), [])

    def test_no_account_stops_before_any_upload_and_names_the_remedies(self):
        run = self.run_script()
        self.assertEqual(run.returncode, 2)
        self.assertIn("GITANY_TOKEN_GITCODE", run.stderr)
        self.assertIn("MIRROR_GITCODE_ACCOUNT", run.stderr)
        self.assertEqual(self.mirrors(), [])

    def test_a_refused_token_stops_before_any_upload(self):
        run = self.run_script(GITANY_TOKEN_GITCODE="t", STUB_AUTH="3")
        self.assertEqual(run.returncode, 2)
        self.assertEqual(self.mirrors(), [])

    def test_no_gitany_names_the_install(self):
        run = self.run_script(gitany=False, GITANY_TOKEN_GITCODE="t")
        self.assertEqual(run.returncode, 2)
        self.assertIn("xlings install xim:gitany", run.stderr)

    def test_an_asset_the_source_release_lacks_ends_the_run_before_any_host(self):
        run = self.run_script(GITANY_TOKEN_GITCODE="t", STUB_MISSING=ASSETS[3])
        self.assertEqual(run.returncode, 1)
        self.assertIn("missing", run.stderr)
        self.assertEqual(self.calls(), [])

    def test_nothing_in_the_script_deletes_or_overwrites(self):
        text = SCRIPT.read_text()
        self.assertNotIn("--replace", text)
        self.assertNotIn("asset delete", text)
        code = [l for l in text.splitlines() if not l.lstrip().startswith("#") and "gtc" in l]
        self.assertEqual(len(code), 1, code)  # the refusal that names the new word
        self.assertIn("was renamed", code[0])


if __name__ == "__main__":
    unittest.main()
