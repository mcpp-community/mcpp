#!/usr/bin/env python3
"""repo-mirror over a project of its own: the split, the statuses, a push with a key, and `check`."""
import contextlib
import importlib.util
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

PROGRAM = Path(__file__).resolve().parents[1] / "repo_mirror.py"
spec = importlib.util.spec_from_file_location("repo_mirror", PROGRAM)
rm = importlib.util.module_from_spec(spec)
spec.loader.exec_module(rm)

CONFIG = """
note = "a value of the workflow's own"
[repositories]
main   = "acme/engine"
mirror = "acme-ci/engine-ci"
[split]
verdict = "verdict"
[lanes.build]
in   = "both"
sets = ["main"]
[lanes.linux]
in    = "main"
sets  = ["pr", "full"]
needs = ["build"]
[lanes.macos]
in    = "mirror"
sets  = ["pr", "full"]
needs = ["build"]
macos = 2
[lanes.nightly]
in    = "mirror"
sets  = ["full"]
"""
START = "    if: ${{{{ contains(fromJSON(needs.lanes.outputs.lanes || '[]'), '{0}') }}}}\n"


def workflow(*lanes: str) -> str:
    text = "on:\n  push:\njobs:\n  lanes:\n    runs-on: x\n"
    for lane in lanes:
        text += f"  {lane}:\n    needs: lanes\n{START.format(lane)}    uses: ./.github/workflows/part.yml\n"
    return text + f"  verdict:\n    needs: [{', '.join(lanes)}]\n    runs-on: x\n"


PART = """on:
  workflow_call:
jobs:
  one:
    name: tests (${{ matrix.os }})
    runs-on: x
  two:
    needs: one
    runs-on: x
"""
OWN = "on:\n  schedule:\n    - cron: '1 1 * * *'\njobs:\n  a:\n    if: github.repository == 'acme/engine'\n    runs-on: x\n"


class Project(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        self.root = Path(self.dir.name)
        (self.root / ".github/workflows").mkdir(parents=True)
        self.write("ci.toml", CONFIG)
        self.write("workflows/ci.yml", workflow("build", "linux", "macos", "nightly"))
        self.write("workflows/part.yml", PART)
        self.write("workflows/nightly.yml", OWN)

    def write(self, name, text):
        (self.root / ".github" / name).write_text(text, encoding="utf-8")

    @property
    def config(self):
        return rm.load(self.root / ".github/ci.toml")


class Split(Project):
    def test_the_two_parts_are_the_whole_set(self):
        whole, main, mirror = (rm.select(self.config, "full", p) for p in ("all", "main", "mirror"))
        self.assertEqual(whole, ["build", "linux", "macos", "nightly"])
        self.assertEqual((main, mirror), (["build", "linux"], ["build", "macos", "nightly"]))

    def test_another_set_runs_in_one_repository(self):
        self.assertEqual(rm.select(self.config, "pr", "all"), ["build", "linux", "macos"])
        self.assertEqual(rm.select(self.config, "main", "mirror"), ["build"])


class Plan(Project):
    def plan(self, chosen, *, here="acme/engine", key="k", pushed=True, run="7", alone=False):
        env = {"GITHUB_REPOSITORY": here, "REPO_MIRROR_KEY": key}
        out = io.StringIO()
        with mock.patch.dict(os.environ, env), mock.patch.object(rm, "push", return_value=pushed) as push, \
                mock.patch.object(rm, "find", return_value=run), contextlib.redirect_stdout(out), \
                mock.patch.object(rm.subprocess, "run", return_value=mock.Mock(stdout="abc\n")):
            os.environ.pop("GITHUB_OUTPUT", None), os.environ.pop("GITHUB_STEP_SUMMARY", None)
            self.assertEqual(rm.plan(self.config, chosen, "full/pr-1", alone), 0)
        said = dict(l.split("=", 1) for l in out.getvalue().splitlines() if "=" in l and not l.startswith("::"))
        return said["part"], json.loads(said["lanes"]), said["run"], push.called, out.getvalue()

    def test_the_shared_set_is_split_once_the_mirror_runs(self):
        part, lanes, run, pushed, _ = self.plan("full")
        self.assertEqual((part, lanes, run, pushed), ("main", ["build", "linux"], "7", True))

    def test_the_mirror_takes_its_own_part_and_pushes_nothing(self):
        part, lanes, run, pushed, _ = self.plan("full", here="acme-ci/engine-ci", key="")
        self.assertEqual((part, lanes, run, pushed), ("mirror", ["build", "macos", "nightly"], "", False))

    def test_without_the_mirror_every_lane_runs_here_and_the_reason_is_said(self):
        for reason, how in (("holds no key", {"key": ""}), ("did not take the commit", {"pushed": False}),
                            ("no run started", {"run": ""})):
            part, lanes, run, _, text = self.plan("full", **how)
            self.assertEqual((part, len(lanes), run), ("all", 4, ""))
            self.assertIn("::warning::", text)
            self.assertIn(reason, text)

    def test_the_sets_that_are_not_shared(self):
        self.assertEqual(self.plan("pr")[:4], ("all", ["build", "linux", "macos"], "", False))
        self.assertEqual(self.plan("main")[:4], ("main", ["build"], "", False))

    def test_a_run_may_leave_the_mirror_alone(self):
        self.assertEqual(self.plan("full", alone=True)[:4], ("all", ["build", "linux", "macos", "nightly"], "", False))

    def test_a_fork_runs_everything_itself(self):
        self.assertEqual(self.plan("full", here="someone/engine")[:2], ("all", ["build", "linux", "macos", "nightly"]))


class Push(Project):
    def test_the_key_reaches_git_alone_and_is_removed(self):
        seen = {}

        def git(argv, env, **_):
            words = env["GIT_SSH_COMMAND"].split()
            key = Path(words[words.index("-i") + 1])
            seen.update(argv=argv, text=key.read_text(), mode=key.stat().st_mode & 0o777, path=key, env=env)
            return mock.Mock(returncode=0)
        with mock.patch.dict(os.environ, {"REPO_MIRROR_KEY": "secret\n"}), mock.patch.object(rm, "ask", return_value="github.com ssh-ed25519 A\n"), \
                mock.patch.object(rm.subprocess, "run", side_effect=git):
            self.assertTrue(rm.push("acme-ci/engine-ci", "HEAD:refs/heads/main"))
        self.assertEqual(seen["argv"][-2:], ["git@github.com:acme-ci/engine-ci.git", "HEAD:refs/heads/main"])
        self.assertEqual((seen["text"], seen["mode"]), ("secret\n", 0o600))
        self.assertNotIn("REPO_MIRROR_KEY", seen["env"])
        self.assertFalse(seen["path"].exists())

    def test_only_the_main_repository_is_mirrored(self):
        with mock.patch.dict(os.environ, {"GITHUB_REPOSITORY": "acme-ci/engine-ci"}), mock.patch.object(rm, "push") as push, \
                contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(rm.sync(self.config, "main"), 0)
        push.assert_not_called()


class Branches(Project):
    def test_the_branches_of_sets_that_are_over_are_removed(self):
        heads = "".join(f"abc\trefs/heads/full/{b}\n" for b in ("pr-1", "pr-2", "run-8", "run-9", "kept"))
        states = {"repos/acme/engine/pulls/1": "closed\n", "repos/acme/engine/pulls/2": "open\n",
                  "repos/acme/engine/actions/runs/8": "completed\n", "repos/acme/engine/actions/runs/9": "in_progress\n"}
        with mock.patch.object(rm, "git", return_value=mock.Mock(returncode=0, stdout=heads)), \
                mock.patch.object(rm, "ask", side_effect=lambda path, *a, **k: states[path]), \
                mock.patch.object(rm, "push", return_value=True) as push, contextlib.redirect_stdout(io.StringIO()):
            rm.tidy("acme/engine", "acme-ci/engine-ci", "full/")
        push.assert_called_once_with("acme-ci/engine-ci", ":refs/heads/full/pr-1", ":refs/heads/full/run-8")

    def opened(self, *, config, ref, existing=""):
        """The arguments of the pull request the mirror's run opens, or None."""
        self.write("ci.toml", CONFIG.replace('verdict = "verdict"', f'verdict = "verdict"\npull_request = {config}'))
        answers = lambda path, *a, **k: existing if "/pulls?" in path else "Faster links\n"
        with mock.patch.dict(os.environ, {"GITHUB_REPOSITORY": "acme-ci/engine-ci", "GITHUB_REF": ref}), \
                mock.patch.object(rm, "ask", side_effect=answers), contextlib.redirect_stdout(io.StringIO()), \
                mock.patch.object(rm.subprocess, "run", return_value=mock.Mock(returncode=0, stdout="u", stderr="")) as run:
            os.environ.pop("GITHUB_OUTPUT", None)
            rm.plan(self.config, "full", "", False)
        return run.call_args and " ".join(run.call_args.args[0])

    def test_the_mirror_opens_one_pull_request_a_branch_when_asked(self):
        said = self.opened(config="true", ref="refs/heads/full/pr-12")
        for part in ("repos/acme-ci/engine-ci/pulls", "title=#12 Faster links", "head=full/pr-12", "base=main", "acme/engine#12", "draft=true"):
            self.assertIn(part, said)
        self.assertIsNone(self.opened(config="true", ref="refs/heads/full/pr-12", existing="3\n"))
        self.assertIsNone(self.opened(config="true", ref="refs/heads/main"))
        self.assertIsNone(self.opened(config="false", ref="refs/heads/full/pr-12"))


class Statuses(Project):
    def job(self, name, conclusion=None):
        return {"name": name, "conclusion": conclusion, "status": "completed" if conclusion else "in_progress",
                "html_url": "https://x/" + name}

    def state(self, *jobs, over=False, lane="macos"):
        expected = rm.workflow_jobs(self.root, "ci.yml")
        return rm.lane_states([lane], expected, list(jobs), over)[lane]

    def test_a_lane_waits_runs_and_passes(self):
        self.assertEqual(self.state()["description"], "waits for the jobs it needs")
        one = self.job("macos / tests (15)", "success")
        self.assertEqual(self.state(self.job("macos / tests (15)"))["description"], "0 passed, 1 to end, more to start")
        # `two` waits for `one` and is not listed yet: the lane has not passed.
        self.assertEqual(self.state(one)["state"], "pending")
        done = self.state(one, self.job("macos / two", "success"))
        self.assertEqual((done["state"], done["description"]), ("success", "2 jobs passed"))

    def test_a_failure_is_said_at_once_and_linked(self):
        s = self.state(self.job("macos / tests (15)", "failure"), self.job("macos / tests (26)"))
        self.assertEqual((s["state"], s["description"], s["url"]),
                         ("failure", "failure: tests (15)", "https://x/macos / tests (15)"))

    def test_a_lane_that_never_ran_has_not_passed(self):
        self.assertEqual(self.state(over=True)["state"], "failure")
        self.assertEqual(self.state(self.job("macos", "skipped"), over=True)["state"], "failure")

    def test_a_lane_is_not_the_one_its_name_begins(self):
        self.assertEqual(self.state(self.job("macos-27 / two", "failure"))["state"], "pending")


class Again(unittest.TestCase):
    """A run that lost a job to no machine is followed through its second attempt."""

    def follow(self, *readings):
        """`readings`: the run's state and its one job's conclusion and machine, one a reading; the last stays."""
        left, posted = list(readings), []

        def ask(*args, attempts=10):
            if "POST" in args:
                posted.append(args[args.index("-f") + 1])
                return ""
            now = left[0]
            if args[-1] == "[.status, .conclusion]":
                return json.dumps(now[0])
            if len(left) > 1:
                left.pop(0)
            return json.dumps({"id": 1, "name": "macos", "html_url": "u", "started_at": None, "completed_at": None,
                               "status": now[0][0], "conclusion": now[1], "runner_name": now[2]})
        config = {"repositories": {"main": "a/b", "mirror": "c/d"}, "lanes": {"macos": {"in": "mirror", "sets": ["full"]}},
                  "split": {"shared": "full", "workflow": "ci.yml"}}
        with mock.patch.object(rm, "ask", ask), mock.patch.object(rm, "workflow_jobs", lambda *_: {}), \
                mock.patch.object(rm.time, "sleep") as slept, mock.patch.object(rm.subprocess, "run"), \
                mock.patch.dict(os.environ, {"GITHUB_REPOSITORY": "a/b"}), contextlib.redirect_stdout(io.StringIO()):
            return rm.follow(config, Path("."), "7", "sha", ""), posted, slept.call_count

    LOST = (["completed", "cancelled"], "cancelled", "")

    def test_the_second_attempt_is_the_result(self):
        code, posted, _ = self.follow(self.LOST, (["in_progress", None], None, ""), (["completed", "success"], "success", "m"))
        self.assertEqual((code, posted[-1]), (0, "state=success"))

    def test_a_run_nobody_starts_again_is_over(self):
        code, _, slept = self.follow(self.LOST)
        self.assertEqual((code, slept), (1, rm.AGAIN))

    def test_a_failure_of_its_own_is_over_at_once(self):
        code, _, slept = self.follow((["completed", "failure"], "failure", "m"))
        self.assertEqual((code, slept), (1, 0))


class Actions(unittest.TestCase):
    def test_every_action_can_be_read(self):
        import yaml
        found = sorted(PROGRAM.parent.glob("*/action.yml"))
        self.assertEqual([p.parent.name for p in found], ["check", "follow", "plan", "sync", "times"])
        for path in found:
            body = yaml.safe_load(path.read_text(encoding="utf-8"))
            self.assertEqual((body["name"], body["runs"]["using"]), (f"repo-mirror {path.parent.name}", "composite"))
            self.assertIn(f"({path.parent.name}/action.yml)", (PROGRAM.parent / "README.md").read_text(encoding="utf-8"))


class Times(unittest.TestCase):
    def job(self, name, created, started, ended, label="ubuntu-24.04", **more):
        at = lambda m: m is not None and f"2026-01-01T{m // 60:02}:{m % 60:02}:00Z" or None
        return {"name": name, "conclusion": "success", "html_url": "u", "created_at": at(created), "started_at": at(started),
                "completed_at": at(ended), "runner_name": "r", "labels": [label], **more}

    def test_each_part_and_both(self):
        main = [self.job("build", 1, 1, 11), self.job("tests", 11, 14, 34), self.job("none", 1, 1, 1, conclusion="skipped")]
        mirror = [self.job("mac", 2, 12, 72, "macos-15"), self.job("lost", 2, 17, 17, "macos-15", conclusion="cancelled", runner_name="")]
        text = rm.times({"acme/engine": main, "acme-ci/engine-ci": mirror}, 0)
        self.assertIn("## Time: 1 h 11 min", text)
        self.assertIn("| acme/engine | 33 min | 30 min | 2 (0) | 3 min, 3 min |", text)
        self.assertIn("| acme-ci/engine-ci | 1 h 10 min | 1 h 00 min | 1 (1) | 10 min, 10 min |", text)
        self.assertIn("| **both** | 1 h 11 min | 1 h 30 min | 3 (1) | 3 min, 10 min |", text)
        self.assertIn("| [mac](u) | acme-ci/engine-ci | 1 h 00 min | 11 min |", text.splitlines()[10])

    def test_one_part_has_no_sum_and_no_job_no_report(self):
        self.assertNotIn("both", rm.times({"acme/engine": [self.job("build", 1, 1, 11)]}, 0))
        self.assertEqual(rm.times({"acme/engine": []}, 0), "")


class Check(Project):
    def wrong(self):
        return rm.check(self.config, self.root, "ci.toml")

    def test_a_project_that_agrees(self):
        self.assertEqual(self.wrong(), [])
        ran = subprocess.run([sys.executable, str(PROGRAM), "check"], cwd=self.root, capture_output=True, text=True)
        self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
        self.assertIn("mirror: 3 lane(s) of the set full, 2 macOS job(s)", ran.stdout)

    def test_a_mirror_without_a_split_needs_no_lanes(self):
        self.write("ci.toml", CONFIG[:CONFIG.index("[split]")])
        self.assertEqual(self.wrong(), [])

    def test_a_mirror_with_pull_requests_starts_its_jobs_once(self):
        self.write("ci.toml", CONFIG.replace('verdict = "verdict"', 'verdict = "verdict"\npull_request = true'))
        ci = workflow("build", "linux", "macos", "nightly").replace("  push:\n", "  push:\n  pull_request:\n")
        self.write("workflows/ci.yml", ci)
        self.assertIn("the job lanes would start twice in the mirror", "\n".join(self.wrong()))
        self.write("workflows/ci.yml", ci.replace("  lanes:\n", "  lanes:\n    if: github.repository == 'acme/engine'\n"))
        self.assertEqual(self.wrong(), [])

    def test_each_fault_is_named(self):
        self.write("ci.toml", CONFIG.replace('in    = "main"', 'in    = "elsewhere"').replace('macos = 2', 'mac = 2')
                   + '[lanes.ghost]\nin = "main"\nsets = ["pr"]\nneeds = ["nobody"]\n')
        self.write("workflows/ci.yml", workflow("build", "linux", "macos", "nightly", "extra").replace("[build, ", "["))
        self.write("workflows/part.yml", PART + "    if: github.event_name == 'push'\n")
        self.write("workflows/nightly.yml", OWN.replace("    if: github.repository == 'acme/engine'\n", ""))
        text = "\n".join(self.wrong())
        for part in ("lane linux states no owner", "lane macos: unknown key(s) mac", "lane ghost needs nobody",
                     "no job starts by the lane ghost", "the job extra is no lane", "verdict does not need the lane build",
                     "part.yml:10: reads github.event_name", "nightly.yml: the job a starts without naming the repository"):
            self.assertIn(part, text)


if __name__ == "__main__":
    unittest.main()
