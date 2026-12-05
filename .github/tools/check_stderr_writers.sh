#!/usr/bin/env bash
# The narrative stream has one writer (design 2026-11-27, ecosystem boundary §3.11.2 point 4).
#
# A line written to standard error outside mcpp.ui and mcpp.log does not erase the live region
# first and does not redraw it: the region's bookkeeping is one line short, and the line above it
# (a progress bar) stays on the screen. Measured 2026-12-04: the provider's `Source <package>
# <host>` line, written once per download, left one stale progress bar per dependency.
#
# Each file's count of direct writes to standard error is at most its line in
# stderr-writers.baseline, and a file not listed has none. The baseline only falls; the
# fetch, prepare and build paths of the process that draws the live region are not on it.
# The programs ninja starts (compiler supervisors, link-output and the other internal
# commands) write to their own standard error, which the build captures; they are listed.
set -u
cd "$(dirname "$0")/../.."

baseline=.github/tools/stderr-writers.baseline
[ -f "$baseline" ] || { echo "::error::missing $baseline"; exit 1; }

pattern='libc::stderr\(\)|std::cerr|[(,][[:space:]]*stderr[[:space:]]*[,)]|STDERR_FILENO'
current=$(grep -rnE "$pattern" src modules --include='*.cppm' --include='*.cpp' \
              | grep -vE '^(src/ui\.cppm|src/ui/[^:]*|modules/log/src/[^:]*|modules/[^/]+/tests/[^:]*):' \
              | grep -vE '^[^:]+:[0-9]+:[[:space:]]*//' \
              | cut -d: -f1 | sort | uniq -c | awk '{ print $2, $1 }')

rc=0
while read -r file n; do
    [ -n "$file" ] || continue
    allowed=$(awk -v f="$file" '$1 == f { print $2 }' "$baseline")
    if [ -z "$allowed" ]; then
        echo "::error::$file writes to standard error directly $n time(s); write through mcpp::ui (status, info, block, error) or mcpp::diag"
        rc=1
    elif [ "$n" -gt "$allowed" ]; then
        echo "::error::$file writes to standard error directly $n times, more than the $allowed of $baseline"
        rc=1
    elif [ "$n" -lt "$allowed" ]; then
        echo "::error::$file writes to standard error directly $n times, fewer than the $allowed of $baseline; lower its line"
        rc=1
    fi
done <<< "$current"
while read -r file allowed; do
    case "$file" in ''|'#'*) continue ;; esac
    if ! grep -q "^$file " <<< "$current"; then
        echo "::error::$file no longer writes to standard error directly; remove its line from $baseline"
        rc=1
    fi
done < "$baseline"
[ "$rc" = 0 ] && echo "OK: standard error is written through mcpp.ui and mcpp.log, and $baseline is exact"
exit "$rc"
