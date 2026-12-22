#!/usr/bin/env bash
# run_artifacts.sh <runs> <glob> <dir> -- download the artifacts of workflow runs
# whose names match <glob>, one directory each below <dir>. <runs> is a run of
# GITHUB_REPOSITORY, or words `<repository>@<run>` (tested_run.sh). Runs that kept
# no such artifact leave <dir> absent and exit 0; one that kept some that cannot
# be read after three attempts exits 1. The caller tells "nothing to read" from
# "could not read" by that difference, never by a silenced failure: the e2e
# shards each divide the suite by what they read, and a shard that read less
# than the others divided it differently (CI, 2026-11-23). Reads GH_TOKEN.
set -uo pipefail
runs="${1:?run_artifacts.sh: no run}"
glob="${2:?run_artifacts.sh: no name pattern}"
dir="${3:?run_artifacts.sh: no directory}"

list() {   # $1 = repository, $2 = run: the names it keeps
    local names attempt
    for attempt in 1 2 3; do
        names=$(gh api --paginate "repos/$1/actions/runs/$2/artifacts?per_page=100" \
                  -q '.artifacts[] | select(.expired | not) | .name') && { echo "$names"; return 0; }
        [ "$attempt" = 3 ] || sleep 15
    done
    echo "::error::the artifacts of run $1@$2 cannot be listed" >&2
    return 1
}

take() {   # $1 = repository, $2 = run
    local names name attempt matched=0 part
    names=$(list "$1" "$2") || return 1
    while read -r name; do
        # shellcheck disable=SC2053  # the pattern is a glob by intent
        [[ -n "$name" && "$name" == $glob ]] && matched=1
    done <<<"$names"
    [ "$matched" = 1 ] || return 0
    part=$(mktemp -d)
    for attempt in 1 2 3; do
        rm -rf "$part"
        if gh run download "$2" -R "$1" -p "$glob" -D "$part"; then
            mkdir -p "$dir" && cp -R "$part"/. "$dir"/ && rm -rf "$part"
            return 0
        fi
        sleep 15
    done
    rm -rf "$part"
    echo "::error::run $1@$2 keeps artifacts matching '$glob', and they cannot be downloaded"
    return 1
}

rm -rf "$dir"
for word in $runs; do
    case "$word" in
        *@*) take "${word%@*}" "${word##*@}" || exit 1 ;;
        *)   take "${GITHUB_REPOSITORY:?run_artifacts.sh: GITHUB_REPOSITORY is not set}" "$word" || exit 1 ;;
    esac
done
