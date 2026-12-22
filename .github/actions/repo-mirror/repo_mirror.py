#!/usr/bin/env python3
"""repo-mirror: a second repository that holds the same commits and, when asked, runs a part of the CI.

    repo_mirror.py sync   --config F [--branch B]
    repo_mirror.py plan   --config F --set S [--branch B] [--alone]
    repo_mirror.py follow --config F --run R --sha C [--context NAME] [--artifacts GLOBS --path DIR]
    repo_mirror.py times  --config F [--run R]
    repo_mirror.py check  --config F

Each is one of the actions beside this file (`sync/`, `plan/`, `follow/`, `times/`,
`check/`); README.md says what they do and what the configuration states. The key of the mirror is
read from REPO_MIRROR_KEY, the token from GH_TOKEN. It needs `git`, `gh`, Python 3.11 and PyYAML,
which GitHub's Linux images hold.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
import time
import tomllib
from pathlib import Path

ROUND = 60  # seconds between two readings of the mirror's run
AGAIN = 8   # readings after which a run that lost a job to no machine is not started again
BAD = ("failure", "cancelled", "timed_out", "startup_failure", "action_required")
STARTS = r"contains\(fromJSON\(needs\.[\w-]+\.outputs\.lanes \|\| '\[\]'\), '([^']+)'\)"
STARTING_EVENTS = {"schedule", "push", "pull_request", "pull_request_target", "workflow_run", "release", "issue_comment"}


# ── the configuration ────────────────────────────────────────────────────────

def load(path: Path) -> dict:
    config = tomllib.loads(path.read_text(encoding="utf-8"))
    split = {"shared": "full", "separate": ["main"], "workflow": "ci.yml", "branches": "full/", "verdict": "",
             "pull_request": False,
             **config.get("split", {})}
    return {**config, "split": split, "lanes": config.get("lanes", {})}


def select(config: dict, chosen: str, part: str) -> list[str]:
    """The jobs a run starts: the lanes of the set `chosen` this part owns, and those they need."""
    lanes, out = config["lanes"], []

    def add(name: str) -> None:
        if name not in out:
            for needed in lanes.get(name, {}).get("needs", []):
                add(needed)
            out.append(name)

    for name, lane in lanes.items():
        if chosen in lane.get("sets", []) and (part == "all" or lane["in"] in (part, "both")):
            add(name)
    return out


# ── GitHub and git ───────────────────────────────────────────────────────────

def ask(*args: str, attempts: int = 10) -> str | None:
    """`gh api`, asked again when it fails: a 502 is no answer about the run."""
    for attempt in range(attempts):
        done = subprocess.run(["gh", "api", *args], capture_output=True, text=True)
        if done.returncode == 0:
            return done.stdout
        if attempt + 1 < attempts:
            time.sleep(ROUND / 2)
    return None


def git(*argv: str) -> subprocess.CompletedProcess | None:
    """git with the mirror's deploy key, github.com held to the host keys GitHub states."""
    hosts = ask("meta", "--jq", '.ssh_keys[] | "github.com \\(.)"')
    if hosts is None:
        print("::error::GitHub's host keys cannot be read")
        return None
    with tempfile.TemporaryDirectory() as directory:
        key, known = Path(directory, "key"), Path(directory, "known_hosts")
        key.touch(mode=0o600)
        key.write_text(os.environ["REPO_MIRROR_KEY"].strip() + "\n", encoding="utf-8")
        known.write_text(hosts, encoding="utf-8")
        ssh = f"ssh -i {key} -o IdentitiesOnly=yes -o UserKnownHostsFile={known}"
        env = {k: v for k, v in os.environ.items() if k != "REPO_MIRROR_KEY"} | {"GIT_SSH_COMMAND": ssh}
        return subprocess.run(["git", *argv], env=env, stdout=subprocess.PIPE, text=True)


def push(mirror: str, *refspecs: str) -> bool:
    done = git("push", "--force", f"git@github.com:{mirror}.git", *refspecs)
    return done is not None and done.returncode == 0


def output(**values: str) -> None:
    for key, value in values.items():
        print(f"{key}={value}")
    if "GITHUB_OUTPUT" in os.environ:
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as out:
            out.writelines(f"{k}={v}\n" for k, v in values.items())


def summarise(text: str) -> None:
    if "GITHUB_STEP_SUMMARY" in os.environ:
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as out:
            out.write(text + "\n")


# ── sync ─────────────────────────────────────────────────────────────────────

def sync(config: dict, branch: str) -> int:
    main, mirror = config["repositories"]["main"], config["repositories"]["mirror"]
    if os.environ["GITHUB_REPOSITORY"] != main:
        print(f"only {main} is mirrored: nothing to do in {os.environ['GITHUB_REPOSITORY']}")
        return 0
    if not os.environ.get("REPO_MIRROR_KEY", "").strip():
        print(f"::error::no key of {mirror}: state the input `key` (README, \"Setting it up\")")
        return 1
    if not push(mirror, f"HEAD:refs/heads/{branch}"):
        return 1
    if config["lanes"]:
        tidy(main, mirror, config["split"]["branches"])
    return 0


def tidy(main: str, mirror: str, prefix: str) -> None:
    """The branches of shared sets that are over are removed: a pull request's once it is closed, a
    run's once it is complete. GitHub then closes the mirror's pull requests of them; the runs, their
    logs and their artifacts stay."""
    listed = git("ls-remote", "--heads", f"git@github.com:{mirror}.git", f"refs/heads/{prefix}*")
    over = []
    for line in (listed.stdout.splitlines() if listed and listed.returncode == 0 else []):
        ref = line.split("\t")[1]
        m = re.fullmatch(r"(pr|run)-(\d+)", ref.removeprefix(f"refs/heads/{prefix}"))
        if not m:
            continue
        of = f"repos/{main}/pulls/{m[2]}" if m[1] == "pr" else f"repos/{main}/actions/runs/{m[2]}"
        state = ask(of, "--jq", ".state // .status", attempts=2)
        if state and state.strip() in ("closed", "completed"):
            over.append(ref)
    if over and not push(mirror, *(f":{ref}" for ref in over)):
        print(f"::warning::{mirror}: {len(over)} branch(es) of sets that are over could not be removed")
    print(f"{len(over)} branch(es) of sets that are over removed")


# ── plan ─────────────────────────────────────────────────────────────────────

def find(mirror: str, workflow: str, sha: str) -> str:
    """The run a push of `sha` started in the mirror, waited for two minutes."""
    for _ in range(12):
        run = ask(f"repos/{mirror}/actions/runs?head_sha={sha}&event=push&per_page=20", "--jq",
                  f'[.workflow_runs[] | select(.path | startswith(".github/workflows/{workflow}"))][0].id // empty', attempts=1)
        if run and run.strip():
            return run.strip()
        time.sleep(10)
    return ""


def pull_request(main: str, mirror: str, branch: str, prefix: str) -> None:
    """The mirror's own pull request of the branch it runs, opened by its own run: the key of the
    main repository pushes and can open none. A draft, never merged; one a branch."""
    if ask(f"repos/{mirror}/pulls?head={mirror.partition('/')[0]}:{branch}&state=open", "--jq", ".[0].number // empty") not in (None, "", "\n"):
        return
    kind, _, number = branch.removeprefix(prefix).partition("-")
    title, of = f"{main}: run {number}", f"https://github.com/{main}/actions/runs/{number}"
    if kind == "pr":
        told = ask(f"repos/{main}/pulls/{number}", "--jq", ".title", attempts=3)
        title, of = f"#{number} {told.strip()}" if told else f"#{number}", f"{main}#{number}"
    body = (f"The mirror's part of {of}. Its lanes run here and are reported there.\n\n"
            "Not to be merged: the branch follows that pull request, and is removed when it is closed.")
    done = subprocess.run(["gh", "api", "-X", "POST", f"repos/{mirror}/pulls", "-f", f"title={title[:250]}", "-f", f"head={branch}",
                           "-f", "base=main", "-f", f"body={body}", "-F", "draft=true", "--jq", ".html_url"], capture_output=True, text=True)
    if done.returncode == 0:
        print(f"the mirror's pull request: {done.stdout.strip()}")
    else:
        print(f"::warning::{mirror} opened no pull request for {branch}: {(done.stdout + done.stderr).strip()[:300]} (README, \"A pull request in the mirror\")")


def plan(config: dict, chosen: str, branch: str, alone: bool) -> int:
    here, split = os.environ["GITHUB_REPOSITORY"], config["split"]
    main, mirror = config["repositories"]["main"], config["repositories"]["mirror"]
    part, run = "all", ""
    if here == mirror:
        part = "mirror"
        ref = os.environ.get("GITHUB_REF", "").removeprefix("refs/heads/")
        if split["pull_request"] and ref.startswith(split["branches"]):
            pull_request(main, mirror, ref, split["branches"])
    elif here == main and chosen in split["separate"]:
        part = "main"
    elif here == main and chosen == split["shared"] and not alone:
        why = ""
        if not os.environ.get("REPO_MIRROR_KEY", "").strip():
            why = f"this run holds no key of {mirror} (a fork's pull request holds no secret)"
        elif not push(mirror, f"HEAD:refs/heads/{branch}"):
            why = f"{mirror} did not take the commit"
        else:
            sha = subprocess.run(["git", "rev-parse", "HEAD"], check=True, capture_output=True, text=True).stdout.strip()
            run = find(mirror, split["workflow"], sha)
            why = "" if run else f"no run started in {mirror} within two minutes"
        if run:
            part = "main"
            summarise(f"The mirror's part: https://github.com/{mirror}/actions/runs/{run}")
        else:
            print(f"::warning::{why}: every lane runs here")
    output(part=part, mirror=mirror, run=run, lanes=json.dumps(select(config, chosen, part)),
           config=json.dumps(config, separators=(",", ":")))
    return 0


# ── follow ───────────────────────────────────────────────────────────────────

def workflow_jobs(root: Path, workflow: str) -> dict[str, list[re.Pattern]]:
    """For each job that calls a workflow of the repository, the names of the jobs that one starts
    (an expression in a name matches anything); for another job, none."""
    import yaml
    body = yaml.safe_load((root / ".github/workflows" / workflow).read_text(encoding="utf-8"))
    out = {}
    for job, spec in body["jobs"].items():
        out[job] = []
        if str(spec.get("uses", "")).startswith("./"):
            called = yaml.safe_load((root / spec["uses"]).read_text(encoding="utf-8"))
            out[job] = [re.compile(".*".join(re.escape(p) for p in re.split(r"\$\{\{.*?\}\}", str(j.get("name", i)))))
                        for i, j in called["jobs"].items()]
    return out


def lane_states(lanes: list[str], expected: dict[str, list[re.Pattern]], jobs: list[dict], over: bool) -> dict[str, dict]:
    """The status of each lane from the run's jobs. A job that waits for another of its workflow is
    not listed before it starts, so a lane has passed when every job its workflow names is listed
    and complete, or the run is over."""
    states = {}
    for lane in lanes:
        mine = [(j["name"].partition(" / ")[2] or j["name"], j) for j in jobs
                if j["name"] == lane or j["name"].startswith(lane + " / ")]
        ran = [(n, j) for n, j in mine if j["conclusion"] != "skipped"]
        bad = [(n, j) for n, j in ran if j["conclusion"] in BAD]
        passed = sum(j["conclusion"] == "success" for _, j in ran)
        waiting = [p for p in expected.get(lane, []) if not any(p.fullmatch(n) for n, _ in mine)]
        url = None
        if bad:
            name, job = bad[0]
            more = f" (+{len(bad) - 1})" if len(bad) > 1 else ""
            state, text, url = "failure", f"{job['conclusion']}: {name}{more}", job["html_url"]
        elif ran and passed == len(ran) and (over or not waiting):
            state, text = "success", f"{passed} job{'s' if passed > 1 else ''} passed"
        elif over:
            state, text = "failure", "it did not run"
        elif not mine:
            state, text = "pending", "waits for the jobs it needs"
        else:
            running = next((j for _, j in ran if j["status"] == "in_progress"), None)
            state, url = "pending", running and running["html_url"]
            text = f"{passed} passed, {len(ran) - passed} to end" + (", more to start" if waiting else "")
        states[lane] = {"state": state, "description": text[:140], "url": url}
    return states


def seconds(stamp: str) -> float:
    return time.mktime(time.strptime(stamp, "%Y-%m-%dT%H:%M:%SZ"))


def table(jobs: list[dict], url: str) -> str:
    rows = [f"## The mirror's part: [{url.rsplit('/', 1)[-1]}]({url})", "", "| job | result | minutes |", "|---|---|---|"]
    for j in sorted((j for j in jobs if j["conclusion"] != "skipped"), key=lambda j: (j["conclusion"] == "success", j["name"])):
        minutes = f"{(seconds(j['completed_at']) - seconds(j['started_at'])) / 60:.0f}" if j.get("completed_at") else ""
        rows.append(f"| [{j['name']}]({j['html_url']}) | {j['conclusion'] or j['status']} | {minutes} |")
    return "\n".join(rows)


def unserved(jobs: list[dict]) -> list[str]:
    """The jobs GitHub cancelled because no hosted machine took them within 15 minutes. The mirror
    may start them again (README, "A job no machine took"), so a run with one is not over yet."""
    return [j["name"] for j in jobs if j["conclusion"] == "cancelled" and not j.get("runner_name")]


def follow(config: dict, root: Path, run: str, sha: str, context: str) -> int:
    here, mirror = os.environ["GITHUB_REPOSITORY"], config["repositories"]["mirror"]
    url, context = f"https://github.com/{mirror}/actions/runs/{run}", context or mirror.partition("/")[2]
    lanes = select(config, config["split"]["shared"], "mirror")
    expected, said, waited = workflow_jobs(root, config["split"]["workflow"]), {}, 0
    while True:
        state = ask(f"repos/{mirror}/actions/runs/{run}", "--jq", "[.status, .conclusion]")
        listed = ask("--paginate", f"repos/{mirror}/actions/runs/{run}/jobs?per_page=40", "--jq",
                     ".jobs[] | {id, name, status, conclusion, html_url, started_at, completed_at, runner_name}")
        if state is None or listed is None:
            print(f"::error::the mirror's run cannot be read: {url}")
            return 1
        status, conclusion = json.loads(state)
        jobs = [json.loads(line) for line in listed.splitlines()]
        for lane, now in lane_states(lanes, expected, jobs, status == "completed").items():
            if said.get(lane) == now:
                continue
            said[lane] = now
            print(f"{lane}: {now['state']}: {now['description']}", flush=True)
            if ask("-X", "POST", f"repos/{here}/statuses/{sha}", "-f", f"state={now['state']}", "-f", f"context={context} / {lane}",
                   "-f", f"description={now['description']}", "-f", f"target_url={now['url'] or url}", attempts=3) is None:
                print(f"::warning::the status of {lane} could not be written (the job needs `statuses: write`)")
        if status != "completed":
            waited = 0
        elif conclusion == "success" or waited == AGAIN or not unserved(jobs):
            break
        else:
            waited += 1
        time.sleep(ROUND)
    summarise(table(jobs, url))
    if conclusion == "success":
        print(f"the mirror's run passed: {url}")
        return 0
    print(f"::error::the mirror's run ended as {conclusion}: {url} (run its failed jobs again there, then this job)")
    for job in jobs:
        if job["conclusion"] not in BAD:
            continue
        print(f"::error::{job['name']}: {job['conclusion']}: {job['html_url']}")
        log = subprocess.run(["gh", "api", f"repos/{mirror}/actions/jobs/{job['id']}/logs"], capture_output=True, text=True, errors="replace")
        if log.returncode == 0:
            print("::group::the end of its log\n" + "\n".join(log.stdout.splitlines()[-60:]) + "\n::endgroup::")
    return 1


def take(mirror: str, run: str, globs: list[str], into: Path) -> int:
    """The run's artifacts that match, one directory each below `into`. None is no fault."""
    kept = ask("--paginate", f"repos/{mirror}/actions/runs/{run}/artifacts?per_page=100", "--jq",
               ".artifacts[] | select(.expired | not) | .name")
    if kept is None:
        print(f"::error::the artifacts of the mirror's run {run} cannot be listed")
        return 1
    from fnmatch import fnmatchcase
    names = [n for n in kept.splitlines() if any(fnmatchcase(n, g) for g in globs)]
    into.mkdir(parents=True, exist_ok=True)
    for name in names:
        for attempt in range(3):
            if subprocess.run(["gh", "run", "download", run, "-R", mirror, "-n", name, "-D", str(into / name)]).returncode == 0:
                break
            time.sleep(15)
        else:
            print(f"::error::the mirror's artifact {name} cannot be downloaded")
            return 1
    print(f"{len(names)} artifact(s) of the mirror's run in {into}")
    return 0


# ── times ────────────────────────────────────────────────────────────────────

def clock(span: float) -> str:
    minutes = round(span / 60)
    return f"{minutes // 60} h {minutes % 60:02} min" if minutes >= 60 else f"{minutes} min"


def times(parts: dict[str, list[dict]], now: float) -> str:
    """What the parts of a run took. A job still running counts until now; a skipped one, and one
    that never got a machine, count as no machine time."""
    rows, everything = [], []
    for name, jobs in parts.items():
        ran = [{"part": name, "name": j["name"], "url": j["html_url"], "start": seconds(j["started_at"]),
                "end": seconds(j["completed_at"]) if j.get("completed_at") else now,
                "wait": max(0.0, seconds(j["started_at"]) - seconds(j["created_at"])),
                "macos": any("macos" in l or "xcode" in l for l in j.get("labels") or [])}
               for j in jobs if j["conclusion"] != "skipped" and j.get("started_at") and j.get("runner_name")]
        rows.append((name, ran))
        everything += ran
    if not everything:
        return ""
    if len(rows) > 1:
        rows.append(("**both**", everything))
    first = min(j["start"] - j["wait"] for j in everything)
    out = [f"## Time: {clock(max(j['end'] for j in everything) - first)}", "",
           "| part | from start to end | machine time | jobs (macOS) | waited for a machine: median, longest |", "|---|---|---|---|---|"]
    for name, ran in rows:
        if not ran:
            continue
        waits = sorted(j["wait"] for j in ran)
        out.append(f"| {name} | {clock(max(j['end'] for j in ran) - min(j['start'] - j['wait'] for j in ran))} "
                   f"| {clock(sum(j['end'] - j['start'] for j in ran))} | {len(ran)} ({sum(j['macos'] for j in ran)}) "
                   f"| {clock(waits[len(waits) // 2])}, {clock(waits[-1])} |")
    out += ["", "| the longest jobs | part | took | started after |", "|---|---|---|---|"]
    out += [f"| [{j['name']}]({j['url']}) | {j['part']} | {clock(j['end'] - j['start'])} | {clock(j['start'] - first)} |"
            for j in sorted(everything, key=lambda j: j["start"] - j["end"])[:10]]
    return "\n".join(out)


def jobs_of(repo: str, run: str) -> list[dict]:
    listed = ask("--paginate", f"repos/{repo}/actions/runs/{run}/jobs?per_page=40", "--jq",
                 ".jobs[] | {name, conclusion, html_url, created_at, started_at, completed_at, runner_name, labels}", attempts=4)
    return [json.loads(line) for line in (listed or "").splitlines()]


def spent(config: dict, run: str, out: list[str]) -> int:
    here, mirror = os.environ["GITHUB_REPOSITORY"], config["repositories"]["mirror"]
    parts = {here: jobs_of(here, os.environ["GITHUB_RUN_ID"])}
    if run:
        parts[mirror] = jobs_of(mirror, run)
    text = times({name: [j for j in jobs if j["name"] not in out] for name, jobs in parts.items()}, time.mktime(time.gmtime()))
    print(text or "::warning::the jobs of this run cannot be read: its times are not reported")
    summarise(text)
    return 0


# ── check ────────────────────────────────────────────────────────────────────

def called(root: Path, body: dict) -> set[str]:
    """The workflows of the repository a workflow calls, and those they call."""
    import yaml
    seen: set[str] = set()
    todo = [body]
    while todo:
        for job in (todo.pop().get("jobs") or {}).values():
            uses = str(job.get("uses", ""))
            if uses.startswith("./") and uses not in seen:
                seen.add(uses)
                todo.append(yaml.safe_load((root / uses).read_text(encoding="utf-8")))
    return seen


def check(config: dict, root: Path, name: str) -> list[str]:
    import yaml
    wrong, lanes, split = [], config["lanes"], config["split"]
    for key in ("main", "mirror"):
        if not re.fullmatch(r"[\w.-]+/[\w.-]+", str(config.get("repositories", {}).get(key, ""))):
            wrong.append(f"{name}: [repositories] {key} names no repository (<owner>/<name>)")
    for lane, spec in lanes.items():
        if spec.get("in") not in ("main", "mirror", "both"):
            wrong.append(f"{name}: lane {lane} states no owner (in = \"main\", \"mirror\" or \"both\")")
        if unknown := set(spec) - {"in", "sets", "needs", "macos"}:
            wrong.append(f"{name}: lane {lane}: unknown key(s) {', '.join(sorted(unknown))}")
        for needed in spec.get("needs", []):
            if needed not in lanes:
                wrong.append(f"{name}: lane {lane} needs {needed}, which is no lane")

    workflows = root / ".github/workflows"
    if lanes:
        ci_name = f".github/workflows/{split['workflow']}"
        ci = yaml.safe_load((root / ci_name).read_text(encoding="utf-8"))
        starts = {job: m[1] for job, body in ci["jobs"].items() if (m := re.search(STARTS, str(body.get("if", ""))))}
        for job, lane in starts.items():
            if job != lane:
                wrong.append(f"{ci_name}: the job {job} starts by the lane {lane}")
            if job not in lanes:
                wrong.append(f"{ci_name}: the job {job} is no lane of {name}")
        verdict = ci["jobs"].get(split["verdict"], {}).get("needs", [])
        for lane in lanes:
            if lane not in starts:
                wrong.append(f"{ci_name}: no job starts by the lane {lane}")
            elif split["verdict"] and lane not in verdict:
                wrong.append(f"{ci_name}: the job {split['verdict']} does not need the lane {lane}")
        on = ci.get("on", ci.get(True)) or {}
        if split["pull_request"] and "pull_request" in on:
            for job, body in ci["jobs"].items():
                if not body.get("needs") and "github.repository" not in str(body.get("if", "")):
                    wrong.append(f"{ci_name}: the job {job} would start twice in the mirror, by the push and by the pull "
                                 "request of its branch (if: github.event_name != 'pull_request' || github.repository == '...')")
        for path in sorted(called(root, ci)):
            for n, line in enumerate((root / path).read_text(encoding="utf-8").splitlines(), 1):
                if "github.event_name" in line and not line.lstrip().startswith("#"):
                    wrong.append(f"{path[2:]}:{n}: reads github.event_name; the mirror's run is a push whatever it "
                                 "verifies: pass what the job does as an input")
    for path in sorted(workflows.glob("*.y*ml")):
        body = yaml.safe_load(path.read_text(encoding="utf-8"))
        on = body.get("on", body.get(True)) or {}
        on = {on} if isinstance(on, str) else set(on)
        if path.name == split["workflow"] or not on & STARTING_EVENTS:
            continue
        for job, spec in body["jobs"].items():
            if not spec.get("needs") and "github.repository" not in str(spec.get("if", "")):
                wrong.append(f".github/workflows/{path.name}: the job {job} starts without naming the repository it runs "
                             "in (if: github.repository == '...'); the mirror holds this file too")
    return wrong


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("command", choices=("sync", "plan", "follow", "times", "check"))
    parser.add_argument("--config", default=".github/ci.toml", type=Path)
    parser.add_argument("--set", default="")
    parser.add_argument("--branch", default="")
    parser.add_argument("--alone", action="store_true")
    parser.add_argument("--run", default="")
    parser.add_argument("--sha", default="")
    parser.add_argument("--context", default="")
    parser.add_argument("--artifacts", default="")
    parser.add_argument("--leave-out", default="")
    parser.add_argument("--path", default="mirror-artifacts", type=Path)
    args = parser.parse_args()
    config = load(args.config)
    if args.command == "sync":
        return sync(config, args.branch)
    if args.command == "plan":
        return plan(config, args.set, args.branch, args.alone)
    if args.command == "times":
        return spent(config, args.run, args.leave_out.splitlines())
    if args.command == "follow":
        passed = follow(config, Path.cwd(), args.run, args.sha, args.context)
        globs = args.artifacts.split()
        return (take(config["repositories"]["mirror"], args.run, globs, args.path) if globs else 0) or passed
    wrong = check(config, Path.cwd(), args.config.as_posix())
    for w in wrong:
        print(f"::error::{w}")
    if not wrong:
        shared = config["split"]["shared"]
        for owner in ("main", "mirror"):
            jobs = sum(l.get("macos", 0) for l in config["lanes"].values() if l["in"] in (owner, "both") and shared in l["sets"])
            print(f"{owner}: {len(select(config, shared, owner))} lane(s) of the set {shared}, {jobs} macOS job(s)")
        print(f"OK: {args.config} and the workflows agree")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
