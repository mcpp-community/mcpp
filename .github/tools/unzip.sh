#!/usr/bin/env bash
# unzip.sh [-t] <archive.zip> [dir] — open a zip without depending on `unzip`.
#
# The Windows images' Git for Windows (2.56) no longer brings `unzip` into its bash: on windows-latest,
# windows-2025 and windows-2022 alike `unzip: command not found` (probe of 2026-12-12), and every
# step that said `unzip -q x.zip` stopped there. fetch_release.sh read that as "the archive does not
# open" and retried a download that was whole.
#
#     unzip.sh <zip> [dir]    extract into dir (default: the current directory)
#     unzip.sh -t <zip>       exit 0 when the archive is readable
#
# `unzip` when there is one, else 7-Zip (on every GitHub Windows image), else Python's zipfile.
set -euo pipefail

mode=extract
if [ "${1:-}" = "-t" ]; then mode=test; shift; fi
zip="${1:?usage: unzip.sh [-t] <archive.zip> [dir]}"
dir="${2:-.}"
mkdir -p "$dir"

# Native tools on Windows read Windows paths; git-bash only converts a whole argument.
native() { if command -v cygpath >/dev/null 2>&1; then cygpath -w "$1"; else printf '%s' "$1"; fi; }

if command -v unzip >/dev/null 2>&1; then
    if [ "$mode" = test ]; then unzip -tqq "$zip" >/dev/null; else unzip -qo "$zip" -d "$dir"; fi
elif command -v 7z >/dev/null 2>&1; then
    z="$(native "$zip")"
    if [ "$mode" = test ]; then 7z t -bso0 -bsp0 "$z" >/dev/null; else 7z x -y -bso0 -bsp0 "-o$(native "$dir")" "$z"; fi
elif command -v python3 >/dev/null 2>&1; then
    if [ "$mode" = test ]; then
        python3 -I -c 'import sys,zipfile; sys.exit(1 if zipfile.ZipFile(sys.argv[1]).testzip() else 0)' "$zip"
    else
        python3 -I -c 'import sys,zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])' "$zip" "$dir"
    fi
else
    echo "unzip.sh: none of unzip, 7z or python3 is on the PATH" >&2
    exit 127
fi
