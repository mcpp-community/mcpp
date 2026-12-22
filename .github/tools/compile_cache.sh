#!/usr/bin/env bash
# The compile cache a CI lane keeps (.github/actions/compile-cache; design 2026-12-22 §4.4).
#
#   compile_cache.sh mark <cache> <state>   the entries the lane starts from, written to <state>
#   compile_cache.sh trim <cache> <state>   the entries the lane did not use removed; prints
#                                           `new=<count>`, the entries it added
#
# <cache> is `<home>/build-cache/v1`. An entry is a directory with a record, whose time is the
# entry's last use (`mcpp::home::mark_used`): `std/<key>/std-module.json`,
# `unit/<shard>/<key>/<manifest>/manifest.tsv`. What has no record is left as it is.
#
# `mark` STATES EVERY RECORD UNUSED FOR TWO DAYS. mcpp states a use on a record at most once in 12
# hours (mcpp::home::mark_used), so an entry a run saved an hour ago is used without a trace: `trim`
# removed the standard module, the run after compiled another, and every unit that names its bytes
# was compiled again (more than 30 minutes instead of 4, 2026-12-22).
#
# THE PACKAGE CACHE IS NOT KEPT. A unit is named by the BMIs it read, and mcpp names a BMI by the
# compile that made it, or by its bytes when it came from the package cache. With both kept, the
# run after the one that compiled a dependency took it from `pkg`, named it otherwise, and compiled
# every unit of mcpp again (376 of them, 12 minutes, 2026-12-22). From the unit cache alone a
# dependency has one name in every run.
# In sh terms bash 3.2 and BSD find have, and no Python: the hermetic container has none.
set -euo pipefail
[ $# = 3 ] || { sed -n '2,10p' "$0"; exit 2; }
cache="${2/#\~/$HOME}"; state="$3"

records() { [ ! -d "$cache" ] || find "$cache" \( -name std-module.json -o -name manifest.tsv \) -type f "$@"; }
directories() { sed 's|/[^/]*$||' | LC_ALL=C sort -u; }

rm -rf "${cache:?}/pkg"
case "$1" in
  mark)
    aged=$(date -d '2 days ago' +%Y%m%d%H%M 2>/dev/null || date -v-2d +%Y%m%d%H%M)
    records -exec touch -t "$aged" {} +
    records | directories > "$state"
    echo "the lane starts from $(grep -c . "$state" || true) compiled entries" ;;
  trim)
    records | directories > "$state.now"
    records -newer "$state" | directories > "$state.used"
    LC_ALL=C comm -23 "$state" "$state.used" > "$state.unused"
    new=$(LC_ALL=C comm -13 "$state" "$state.now" | grep -c . || true)
    tr '\n' '\0' < "$state.unused" | xargs -0 rm -rf
    echo "$(LC_ALL=C comm -12 "$state" "$state.used" | grep -c . || true) entries used again," \
         "$(grep -c . "$state.unused" || true) unused and removed, $new new" >&2
    echo "new=$new" ;;
  *) echo "compile_cache.sh: $1: mark or trim" >&2; exit 2 ;;
esac
