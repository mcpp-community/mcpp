#!/usr/bin/env bash
# The engine's calls on the host go through mcpplibs.os (design 2026-12-21 D4).
#
# The released engine is an ok image whose C library answers some POSIX calls differently
# from a native build's: it keeps no mode on a copy, and refuses most mode changes. A call
# whose answer differs is made through the primitive that has one definition in both forms.
# host-calls.tsv states the calls and their primitives, host-calls-allowed.tsv the direct
# calls admitted and why; a call that matches the first and not the second is an error. A
# new kind of call is a row, not a script.
set -u
cd "$(dirname "$0")/../.."
here=.github/tools

rows() { grep -v '^#' "$1" | grep -v '^[[:space:]]*$'; }

failed=0
while IFS=$'\t' read -r pattern replacement reason; do
    found=$(grep -rnE "$pattern" src modules --include='*.cpp' --include='*.cppm' 2>/dev/null \
            | grep -v '/tests/')
    while IFS=$'\t' read -r file allowed _; do
        [ "$allowed" = "$pattern" ] || continue
        found=$(printf '%s\n' "$found" | grep -v "^$file:")
    done < <(rows "$here/host-calls-allowed.tsv")
    found=$(printf '%s\n' "$found" | grep -v '^$')
    if [ -n "$found" ]; then
        echo "::error::a host call made directly, where $replacement is the primitive:"
        echo "$found"
        echo "  why: $reason"
        failed=1
    fi
done < <(rows "$here/host-calls.tsv")

# A row admitted that matches nothing any more is removed.
while IFS=$'\t' read -r file pattern _; do
    if ! grep -qE "$pattern" "$file" 2>/dev/null; then
        echo "::error::host-calls-allowed.tsv admits '$pattern' in $file, which makes no such call"
        failed=1
    fi
done < <(rows "$here/host-calls-allowed.tsv")

[ "$failed" = 0 ] && echo "OK: the host calls of host-calls.tsv are made through their primitives"
exit "$failed"
