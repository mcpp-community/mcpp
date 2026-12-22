#!/usr/bin/env python3
"""The part of a full set the mirror runs, seen from the main repository (design 2026-12-22 §4.3).

    mirror_run.py find <repository> <sha>
        The ci.yml run a push of <sha> started there, waited for two minutes. Prints nothing when
        there is none.
    mirror_run.py follow <repository> <run> <sha>
        Follows the run to its end. Each lane the mirror takes (.github/ci.toml) is a commit status
        `mcpp-ci / <lane>` of <sha>, the pull request's own commit, written when it changes: how many
        of its jobs passed, or the job that failed with its page. The step's summary lists every
        job. Exits 0 when the run passed.

The mirror holds no credential of this repository, so it cannot report: its public results are read
here, with GH_TOKEN (`statuses: write`). An answer that cannot be read (the API gave 502 while this
was measured) is asked for again. Of the token's 1000 requests an hour one round takes about three.
"""
from __future__ import annotations

import json
import os
import re
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ci_lanes  # noqa: E402

ROUND = 60
BAD = ("failure", "cancelled", "timed_out", "startup_failure", "action_required")


def ask(*args: str, attempts: int = 10) -> str | None:
    for attempt in range(attempts):
        done = subprocess.run(["gh", "api", *args], capture_output=True, text=True)
        if done.returncode == 0:
            return done.stdout
        if attempt + 1 < attempts:
            time.sleep(ROUND / 2)
    return None


def jobs_of(root: Path) -> dict[str, list[re.Pattern]]:
    """For each lane, the names of the jobs its workflow starts, an expression matching anything."""
    import yaml
    ci = yaml.safe_load((root / ".github/workflows/ci.yml").read_text(encoding="utf-8"))
    out = {}
    for lane, body in ci["jobs"].items():
        if "uses" not in body:
            continue
        called = yaml.safe_load((root / body["uses"]).read_text(encoding="utf-8"))
        out[lane] = [re.compile(".*".join(re.escape(p) for p in re.split(r"\$\{\{.*?\}\}", str(j.get("name", i)))))
                     for i, j in called["jobs"].items()]
    return out


def lane_states(lanes: list[str], expected: dict[str, list[re.Pattern]], jobs: list[dict], over: bool) -> dict[str, dict]:
    """The status of each lane from the run's jobs. A job that waits for another of its workflow is
    not listed before it starts, so a lane has passed when every job its workflow names is listed
    and complete, or the run is over."""
    states = {}
    for lane in lanes:
        mine = [(j["name"].partition(" / ")[2], j) for j in jobs if j["name"].startswith(lane + " / ")]
        ran = [(n, j) for n, j in mine if j["conclusion"] != "skipped"]
        bad = [(n, j) for n, j in ran if j["conclusion"] in BAD]
        passed = sum(j["conclusion"] == "success" for _, j in ran)
        waiting = [p for p in expected.get(lane, []) if not any(p.fullmatch(n) for n, _ in mine)]
        if bad:
            name, job = bad[0]
            more = f" (+{len(bad) - 1})" if len(bad) > 1 else ""
            states[lane] = {"state": "failure", "description": f"{job['conclusion']}: {name}{more}", "url": job["html_url"]}
        elif over or (ran and not waiting and passed == len(ran)):
            states[lane] = {"state": "success" if passed or not over else "failure",
                            "description": f"{passed} job(s) passed" if passed else "it did not run", "url": None}
        elif not mine:
            states[lane] = {"state": "pending", "description": "waits for its builds", "url": None}
        else:
            running = next((j for _, j in ran if j["status"] == "in_progress"), None)
            states[lane] = {"state": "pending", "description": f"{passed} passed, {len(ran) - passed} to end"
                            + (", more to start" if waiting else ""), "url": running and running["html_url"]}
    return states


def summary(jobs: list[dict], url: str) -> str:
    rows = [f"## The mirror's part: [{url.rsplit('/', 1)[-1]}]({url})", "", "| job | result | minutes |", "|---|---|---|"]
    for j in sorted((j for j in jobs if j["conclusion"] != "skipped"), key=lambda j: (j["conclusion"] == "success", j["name"])):
        minutes = "" if not j.get("completed_at") else f"{(seconds(j['completed_at']) - seconds(j['started_at'])) / 60:.0f}"
        rows.append(f"| [{j['name']}]({j['html_url']}) | {j['conclusion'] or j['status']} | {minutes} |")
    return "\n".join(rows) + "\n"


def seconds(stamp: str) -> float:
    return time.mktime(time.strptime(stamp, "%Y-%m-%dT%H:%M:%SZ"))


def find(repo: str, sha: str) -> int:
    for _ in range(12):
        run = ask(f"repos/{repo}/actions/runs?head_sha={sha}&event=push&per_page=20", "--jq",
                  '[.workflow_runs[] | select(.path | startswith(".github/workflows/ci.yml"))][0].id // empty', attempts=1)
        if run and run.strip():
            print(run.strip())
            return 0
        time.sleep(10)
    return 0


def follow(repo: str, run: str, sha: str) -> int:
    here, url = os.environ["GITHUB_REPOSITORY"], f"https://github.com/{repo}/actions/runs/{run}"
    lanes = ci_lanes.select(ci_lanes.load(), "full", "mirror")
    expected, said = jobs_of(ci_lanes.ROOT), {}
    while True:
        state = ask(f"repos/{repo}/actions/runs/{run}", "--jq", "[.status, .conclusion]")
        listed = ask("--paginate", f"repos/{repo}/actions/runs/{run}/jobs?per_page=40", "--jq",
                     ".jobs[] | {id, name, status, conclusion, html_url, started_at, completed_at}")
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
            if ask("-X", "POST", f"repos/{here}/statuses/{sha}", "-f", f"state={now['state']}", "-f", f"context=mcpp-ci / {lane}",
                   "-f", f"description={now['description'][:140]}", "-f", f"target_url={now['url'] or url}", attempts=3) is None:
                print(f"::warning::the status of {lane} could not be written")
        if status == "completed":
            break
        time.sleep(ROUND)
    if "GITHUB_STEP_SUMMARY" in os.environ:
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as out:
            out.write(summary(jobs, url))
    if conclusion == "success":
        print(f"the mirror's run passed: {url}")
        return 0
    print(f"::error::the mirror's run ended as {conclusion}: {url} (run its failed jobs again there, then this job)")
    for job in jobs:
        if job["conclusion"] not in BAD:
            continue
        print(f"::error::{job['name']}: {job['conclusion']}: {job['html_url']}")
        log = subprocess.run(["gh", "api", f"repos/{repo}/actions/jobs/{job['id']}/logs"], capture_output=True, text=True, errors="replace")
        if log.returncode == 0:
            print(f"::group::the end of its log\n" + "\n".join(log.stdout.splitlines()[-60:]) + "\n::endgroup::")
    return 1


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "find":
        sys.exit(find(*sys.argv[2:]))
    if len(sys.argv) == 5 and sys.argv[1] == "follow":
        sys.exit(follow(*sys.argv[2:]))
    print(__doc__, file=sys.stderr)
    sys.exit(2)
