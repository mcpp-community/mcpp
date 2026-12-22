#!/usr/bin/env bash
# The part of a full set another repository runs (design 2026-12-22 §4.3).
#
#   mirror_run.sh find <repository> <sha>    the ci.yml run a push of <sha> started there, waited
#                                            for two minutes; prints nothing when there is none
#   mirror_run.sh wait <repository> <run>    waits for its end; exits 0 when it passed, else 1 with
#                                            the jobs that did not pass and their pages
#
# Only public results are read, with this repository's own token (GH_TOKEN). An answer that could
# not be read (the API returned 502 while this was measured) is asked for again.
set -uo pipefail
[ $# = 3 ] || { sed -n '2,12p' "$0"; exit 2; }
repo="$2"

ask() {   # gh api, ten attempts within five minutes
    local attempt out
    for attempt in 1 2 3 4 5 6 7 8 9 10; do
        out=$(gh api "$@" 2>/dev/null) && { printf '%s\n' "$out"; return 0; }
        sleep "${MIRROR_POLL:-30}"
    done
    echo "::error::$repo cannot be read" >&2
    return 1
}

case "$1" in
  find)
    for _ in 1 2 3 4 5 6 7 8 9 10 11 12; do
        run=$(gh api "repos/$repo/actions/runs?head_sha=$3&event=push&per_page=20" \
                --jq '[.workflow_runs[] | select(.path | startswith(".github/workflows/ci.yml"))][0].id // empty' 2>/dev/null || true)
        [ -z "$run" ] || { echo "$run"; exit 0; }
        sleep "$((${MIRROR_POLL:-30} / 3))"
    done ;;
  wait)
    while :; do
        state=$(ask "repos/$repo/actions/runs/$3" --jq '"\(.status) \(.conclusion)"') || exit 1
        [ "${state%% *}" != completed ] || break
        sleep "${MIRROR_POLL:-30}"
    done
    url="https://github.com/$repo/actions/runs/$3"
    if [ "${state#* }" = success ]; then echo "the mirror's run passed: $url"; exit 0; fi
    echo "::error::the mirror's run ended as ${state#* }: $url (re-run its failed jobs there, then this job)"
    ask --paginate "repos/$repo/actions/runs/$3/jobs?per_page=40" \
        --jq '.jobs[] | select(.conclusion != "success" and .conclusion != "skipped") | "\(.name): \(.conclusion) \(.html_url)"'
    exit 1 ;;
  *) echo "mirror_run.sh: $1: find or wait" >&2; exit 2 ;;
esac
