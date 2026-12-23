#!/usr/bin/env bash
# tested_run.sh -- print the runs whose test records are the measured history: the runs of the last
# full set that passed, one word `<repository>@<run>` each (the main repository's, and the mirror's
# when it ran a part; design 2026-12-22 §4.4). Prints nothing when none is kept. Reads GH_TOKEN.
#
# ci.yml's verdict of a full set leaves them as the artifact `tested-full`, in the main repository
# whichever repository asks. The stores those runs keep live as long as it does (90 days): a
# set without them divides its tests by count, and the programs that take half an hour then share a
# machine and reach their own limits (2026-12-22). A run of another repository's commit (a fork's
# pull request) is not read.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
main=$(sed -n 's/^main *= *"\([^"]*\)".*/\1/p' "$here/../ci.toml" | head -1)
run=$(gh api "repos/$main/actions/artifacts?name=tested-full&per_page=10" --jq '[.artifacts[]
        | select((.expired | not) and .workflow_run.head_repository_id == .workflow_run.repository_id)][0].workflow_run.id // empty' \
        2>/dev/null || true)
[ -n "$run" ] || exit 0
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
gh run download "$run" -R "$main" -n tested-full -D "$tmp" > /dev/null 2>&1 || exit 0
tr '\n' ' ' < "$tmp/runs" | sed 's/ *$//'
echo
