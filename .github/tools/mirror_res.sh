#!/usr/bin/env bash
# Mirror a project's release binaries from its upstream GitHub release to the
# xlings-res/<project> resource repo on GitHub AND GitCode, so `XLINGS_RES`
# downloads (esp. the CN path, which is GitCode-only for package binaries)
# resolve for ALL platforms.
#
# Generic over <project> — currently `xlings` and `mcpp`. Tag scheme on
# xlings-res/<project> is the BARE version (e.g. 0.4.63 / 0.0.82); the upstream
# source tag is v<version>. Asset filenames are identical on both ends (the
# xlings-res convention `<project>-<ver>-<platform>.<ext>` matches upstream).
#
# Usage: tools/mirror_res.sh <project> <version>      # e.g. mcpp 0.0.82
# Auth:  GitHub  XLINGS_RES_TOKEN (write to xlings-res), or a `gh` login.
#        GitCode a gitany account: GITANY_TOKEN_GITCODE (an environment
#                account, the way CI passes it) or MIRROR_GITCODE_ACCOUNT, the
#                name of one configured in gitany (`gitany auth list`).
#        gitany on PATH (xlings install xim:gitany) for the GitCode leg.
# Env:   MIRROR_HOSTS=both|gh|gitcode  which hosts this run must complete
#        SRC_REPO / GH_DST / GITCODE_DST / ASSETS (space-separated) override
#        the per-project defaults below.
#
# The GitCode leg is one gitany plan: ensure the release, upload every asset,
# read each back and compare its sha256 (`gitany mirror`). It is run up to
# three times (a finished step is `unchanged` the second time), and ends with
# an anonymous `--verify` of the same plan, which is the leg's completeness
# gate: the digest of the bytes a user downloads, not an HTTP status. gtc, which
# this leg used until 2026.12.7.2, reported success for uploads that had not
# landed and failure for uploads that had, so the script had to prove every
# upload by probing; gitany states each step's result and its exit status.
set -euo pipefail

PROJ="${1:?usage: mirror_res.sh <project> <version>}"
VER="${2:?usage: mirror_res.sh <project> <version>}"

# ── Per-project defaults (source repo + platform asset list) ──────
case "$PROJ" in
  xlings)
    : "${SRC_REPO:=openxlings/xlings}"
    DEFAULT_ASSETS="xlings-${VER}-linux-x86_64.tar.gz xlings-${VER}-linux-aarch64.tar.gz xlings-${VER}-macosx-arm64.tar.gz xlings-${VER}-windows-x86_64.zip"
    ;;
  mcpp)
    : "${SRC_REPO:=mcpp-community/mcpp}"
    # mcpp ships a .sha256 sidecar next to each archive; mirror both so the
    # xlings-res/mcpp release stays byte-for-byte equivalent to upstream.
    p="mcpp-${VER}"
    DEFAULT_ASSETS="${p}-linux-x86_64.tar.gz ${p}-linux-x86_64.tar.gz.sha256 ${p}-linux-aarch64.tar.gz ${p}-linux-aarch64.tar.gz.sha256 ${p}-macosx-arm64.tar.gz ${p}-macosx-arm64.tar.gz.sha256 ${p}-windows-x86_64.zip ${p}-windows-x86_64.zip.sha256"
    ;;
  *)
    echo "[mirror] unknown project '$PROJ' (expected xlings|mcpp)" >&2
    exit 2
    ;;
esac
: "${GH_DST:=xlings-res/$PROJ}"
: "${GITCODE_DST:=xlings-res/$PROJ}"
read -r -a ASSETS <<< "${ASSETS:-$DEFAULT_ASSETS}"

info() { echo "[mirror] $*"; }

# ── Budget: one deadline per HOST LEG, not per asset ────────────────────────
# The old per-asset cap (180s, abandon-on-expiry) failed four releases in a row
# — 0.0.94 / 0.0.97 / 0.0.105 / 2026.7.28.2 — and was tuned three times without
# anyone measuring what it was capping. Measured (probe PR #301):
#
#   GitHub US runner -> file.gitcode.com  0.012 MB/s   <- the failing path
#   same runner      <- file.gitcode.com  3.87  MB/s
#   same runner      -> github.com       16     MB/s
#   mainland-CN host -> file.gitcode.com  1.84  MB/s
#
# file.gitcode.com is a single Huawei Cloud origin in Beijing; it is the
# inbound-to-CN direction that is shaped, not the host and not the client
# (curl and urllib measure identically). At 0.012 MB/s a 34.8MB asset needs
# ~45 MINUTES, so no per-asset value in the 180s neighbourhood was ever going
# to work. The rate also varies ~4.6x run to run (0.011-0.051 MB/s), which
# rules out ANY fixed per-asset cap being simultaneously safe and useful.
#
# So: bound the LEG, and let each upload have whatever is left of it. A leg
# that overruns fails the completeness gate exactly as before.
#
# The v0.0.90 rule still binds: never kill a slow-but-PROGRESSING upload and
# then retry it — a restart resumes from byte zero (the presigned OBS PUT has
# no multipart/resume; see #301). Here nothing is killed and retried within a
# round: the deadline ends the leg.
: "${MIRROR_LEG_DEADLINE_GH:=600}"       # github is fast; 10min is already absurd
: "${MIRROR_LEG_DEADLINE_GITCODE:=2400}" # gitcode: shaped inbound, needs headroom

# Assets are uploaded CONCURRENTLY within a leg. Measured on the same probe:
# the shaping is per-CONNECTION, so concurrency scales almost linearly —
# 1/4/8 concurrent 1MB uploads took 76s/80s/93s wall (0.013/0.050/0.086 MB/s
# aggregate, 6.6x at N=8). Concurrency does raise the error rate (one 502 in
# the N=4 round), which the rounds absorb. gitany's `-P` takes the same number.
: "${MIRROR_MAX_PARALLEL:=8}"

# The pause between two runs of the GitCode plan. gitany records that GitCode
# answered an upload host's PUT with 401 after five to nine uploads in one run
# and accepted the same token minutes later (gitany#28): the pause is that wait.
: "${MIRROR_RETRY_PAUSE:=60}"

DL="$(mktemp -d)"; trap 'rm -rf "$DL"' EXIT

human_size() { # path → e.g. 31.9MB
  local b; b=$(stat -c %s "$1" 2>/dev/null || stat -f %z "$1" 2>/dev/null || echo 0)
  awk -v b="$b" 'BEGIN{ if (b>=1048576) printf "%.1fMB", b/1048576; else if (b>=1024) printf "%.1fKB", b/1024; else printf "%dB", b }'
}

# Upload one asset to GitHub with whatever is left of the leg deadline, timing it.
# 0 = the command returned inside the budget (NOT proof it landed — the probe /
# gate remains the only source of truth); 1 = the leg deadline fired.
#
# Runs in a SUBSHELL under the parallel launcher, so it must not rely on any
# state surviving the call; everything it produces goes to stdout/stderr, which
# the launcher collects per asset and replays in order.
upload_asset() { # asset deadline_epoch → 0 returned / 1 out of budget
  local a="$1" deadline="$2" start elapsed rc=0 sz budget
  sz=$(human_size "$DL/$a")
  budget=$(( deadline - SECONDS ))
  if (( budget <= 0 )); then
    info "WARN: github $a ($sz) not attempted — leg deadline already spent"
    return 1
  fi
  start=$SECONDS
  GH_TOKEN="${XLINGS_RES_TOKEN:-}" timeout "$budget" \
    gh release upload "$VER" "$DL/$a" -R "$GH_DST" --clobber >/dev/null 2>&1 || rc=$?
  elapsed=$((SECONDS - start))
  if [[ $rc == 124 || $rc == 137 ]]; then
    info "WARN: github $a ($sz) hit the leg deadline after ${elapsed}s — abandoning (the verify gate below decides the release)"
    return 1
  fi
  info "github $a ($sz) uploaded in ${elapsed}s"
  return 0
}

info "downloading $SRC_REPO v$VER assets ($PROJ)"
for a in "${ASSETS[@]}"; do
  gh release download "v$VER" -R "$SRC_REPO" -D "$DL" -p "$a" 2>/dev/null || { echo "[mirror] FAIL: missing $a in $SRC_REPO v$VER" >&2; exit 1; }
done

# ── Probes (GitHub) ─────────────────────────────────────────────────
# Wait-loop probe: a RANGED GET (first byte). It's a real object read — HEAD
# lies (the 0.0.75/76 github phantom assets HEAD'd fine) — but it doesn't
# download multi-MB assets on every poll. The final completeness gate below
# still does FULL GETs.
probe() { # url → 0 iff the object serves bytes
  local code
  code=$(curl -fsS -o /dev/null -w '%{http_code}' -r 0-0 -L \
              --retry 3 --retry-all-errors --retry-delay 2 --max-time 60 \
              "$1" 2>/dev/null)
  [[ "$code" == 200 || "$code" == 206 ]]
}

# Shared-deadline batch verify: ONE ~2min propagation clock sweeps ALL
# pending assets (per-asset serial 120s waits stacked up to 16min in the
# v0.0.90 incident). Echoes the still-missing set; empty output = all good.
verify_batch() { # base_url asset... → prints assets still not serving
  local base="$1"; shift
  local deadline=$((SECONDS + 150))
  local pending=("$@")
  while ((${#pending[@]})) && ((SECONDS < deadline)); do
    local still=()
    for a in "${pending[@]}"; do
      probe "${base}/${a}" || still+=("$a")
    done
    pending=("${still[@]}")
    ((${#pending[@]})) && sleep 5
  done
  ((${#pending[@]})) && echo "${pending[*]}"
  return 0
}

# The GitHub leg: probe → SKIP whatever already serves → upload only the
# missing, then batch-verify with propagation patience, up to 3 rounds.
#
# HARD RULE: this script issues NO delete operations, on either host.
# (The gh `--clobber` below is an overwrite-upload that can only fire after
# the download probe already said the asset is NOT serving — it can repair a
# phantom record but can never touch a serving asset, which is skipped
# before any upload is attempted.)
#
# Hard-won rules (0.0.86 / 0.0.89 / 0.0.90 postmortems):
#  - NEVER delete on a verify timeout — the eager 404→delete loop repeatedly
#    deleted GOOD uploads whose propagation was merely slow.
#  - NEVER kill a slow-but-progressing upload AND RETRY IT. v0.0.90 wrapped
#    uploads in `timeout 300`, so every cross-border PUT >5min was SIGKILLed
#    at 60%% and restarted from byte zero — the 20min job ceiling fell to
#    this. Nothing is killed-and-retried inside a round now: an upload gets
#    the remaining LEG budget, and exhausting it ends the leg.
#
# Assets within a leg upload CONCURRENTLY (the shaping is per-connection —
# see the deadline block at the top). Each upload runs in its own subshell
# writing to its own log, which is replayed in asset order after the wait, so
# concurrent progress lines don't interleave into unreadable soup.
mirror_github() { # base_url deadline_seconds
  local base="$1" budget="$2" try a
  local pending failed
  local -A lost=()
  local host_start=$SECONDS
  local deadline=$((SECONDS + budget))
  local wdir; wdir=$(mktemp -d)
  info "github leg budget ${budget}s, up to ${MIRROR_MAX_PARALLEL} concurrent uploads"
  for try in 1 2 3; do
    # Step 1: probe first — anything already serving is mirrored and must
    # never be re-uploaded.
    local todo=()
    for a in "${ASSETS[@]}"; do
      [[ -n "${lost[$a]:-}" ]] && continue
      if probe "${base}/${a}"; then
        [[ $try == 1 ]] && info "github $a already mirrored, skipping"
        continue
      fi
      todo+=("$a")
    done
    [[ ${#todo[@]} == 0 ]] && break

    # Step 2: upload the missing ones concurrently, bounded by a live count of
    # running children (not a hand-kept counter — that mis-books as soon as one
    # finishes early). `if/else` around upload_asset so the subshell's own
    # errexit can't swallow the rc file.
    local i=0
    for a in "${todo[@]}"; do
      while (( $(jobs -rp | wc -l) >= MIRROR_MAX_PARALLEL )); do sleep 1; done
      ( if upload_asset "$a" "$deadline" >"$wdir/$i.log" 2>&1
        then echo 0; else echo 1; fi >"$wdir/$i.rc" ) &
      i=$((i + 1))
    done
    wait

    pending=()
    for i in "${!todo[@]}"; do
      a="${todo[$i]}"
      cat "$wdir/$i.log" 2>/dev/null || true
      if [[ "$(cat "$wdir/$i.rc" 2>/dev/null || echo 1)" == 0 ]]; then
        pending+=("$a")
      else
        lost[$a]=1
      fi
      rm -f "$wdir/$i.log" "$wdir/$i.rc"
    done

    [[ ${#pending[@]} == 0 ]] && break
    failed=$(verify_batch "$base" "${pending[@]}")
    [[ -z "$failed" ]] && break
    info "github not serving after patience (try $try): $failed — re-uploading (no delete)"
  done
  rm -rf "$wdir"
  ((${#lost[@]})) && info "WARN: github abandoned ${#lost[@]} asset(s) at the ${budget}s leg deadline: ${!lost[*]}"
  info "github mirror leg finished in $((SECONDS - host_start))s"
  return 0  # the completeness gate below is the real pass/fail
}

# ── The GitCode leg: one gitany plan ────────────────────────────────────────
# The plan is two entries: the release (a tag is the bare version), then every
# asset under the name it has on GitHub, with the sha256 of the bytes just
# downloaded. gitany ensures the release (an existing one is left as it is),
# uploads each asset (the same name and digest is `unchanged`; the same name
# with other bytes is a conflict, exit 8, and is never overwritten — this
# script deletes and overwrites nothing), and reads each back against the digest.
GITCODE_PLAN="$DL/gitcode-plan.json"
write_gitcode_plan() {
  python3 -I - "$DL" "$GITCODE_DST" "$VER" "${ASSETS[@]}" <<'PY'
import hashlib, json, pathlib, sys
dl, dst, tag, *assets = sys.argv[1:]
org, repo = dst.split("/", 1)
release = {"platform": "gitcode", "org": org, "repo": repo, "tag": tag}
files = [{"file": a, "path": f"{dl}/{a}",
          "sha256": hashlib.sha256(pathlib.Path(dl, a).read_bytes()).hexdigest()} for a in assets]
pathlib.Path(dl, "gitcode-plan.json").write_text(json.dumps([release, dict(release, after=0, assets=files)]))
PY
}

# Flags every gitany call of this script carries: `--ci` in CI, which refuses
# the options that would put a token in a log.
GITANY_CI=()
[[ -n "${GITHUB_ACTIONS:-}" ]] && GITANY_CI=(--ci)

gitcode_account() { # prints the gitany account the plan runs as, or nothing
  if [[ -n "${MIRROR_GITCODE_ACCOUNT:-}" ]]; then echo "$MIRROR_GITCODE_ACCOUNT"
  elif [[ -n "${GITANY_TOKEN_GITCODE:-}" ]]; then echo "env:gitcode"
  fi
}

mirror_gitcode() { # account deadline_seconds
  local acct="$1" budget="$2" round rc=1 left
  local deadline=$((SECONDS + budget)) start=$SECONDS
  info "gitcode leg budget ${budget}s, up to ${MIRROR_MAX_PARALLEL} concurrent uploads (account $acct)"
  for round in 1 2 3; do
    left=$((deadline - SECONDS))
    (( left > 0 )) || { info "WARN: gitcode leg deadline spent before round $round"; break; }
    if gitany ${GITANY_CI[@]+"${GITANY_CI[@]}"} --account "$acct" -P "$MIRROR_MAX_PARALLEL" \
         --timeout "$left" mirror --plan "$GITCODE_PLAN"; then
      rc=0; break
    else
      rc=$?
    fi
    case "$rc" in
      2) info "WARN: gitany refused the plan (exit 2): a defect of this script"; break ;;
      8) info "WARN: GitCode holds an asset of that name with other bytes (exit 8); nothing is overwritten — find out why before running again"; break ;;
    esac
    (( round < 3 )) && { info "gitcode round $round ended with exit $rc; the plan runs again in ${MIRROR_RETRY_PAUSE}s (finished steps are unchanged)"; sleep "$MIRROR_RETRY_PAUSE"; }
  done
  info "gitcode mirror leg finished in $((SECONDS - start))s (exit $rc)"
  return 0  # the completeness gate below is the real pass/fail
}

# ── WHICH HOSTS THIS RUN MUST COMPLETE, STATED BEFORE ANYTHING IS PROBED ──
#
# The verify gate below iterates the hosts that turned out to be ENABLED, so
# until this variable existed its denominator came from the same enumeration
# as its numerator and could not tell "both hosts serve every asset" from
# "one host was skipped and the other serves every asset". Measured, 2026-09-21:
# a local top-up run exited 0 and printed `all assets mirrored + verified on
# 1 host(s)` with a skip notice one line above it, and nothing had reached
# GitCode at all.
#
# `both` is the default because that is what this script is for: the two hosts
# serve the GLOBAL and CN install paths, and an incomplete mirror surfaces as
# a 404 in the first user's install. Wanting one leg is legitimate --- topping
# GitCode up by hand from a CN host is the reason this runs locally at all ---
# but it has to be asked for.
: "${MIRROR_HOSTS:=both}"
case "$MIRROR_HOSTS" in
  both|gh|gitcode) ;;
  gtc) echo "[mirror] MIRROR_HOSTS=gtc was renamed: GitCode is mirrored with gitany; pass MIRROR_HOSTS=gitcode" >&2; exit 2 ;;
  *) echo "[mirror] MIRROR_HOSTS must be both|gh|gitcode, not '$MIRROR_HOSTS'" >&2; exit 2 ;;
esac
WANT_GH=0; WANT_GITCODE=0
[[ "$MIRROR_HOSTS" == both || "$MIRROR_HOSTS" == gh     ]] && WANT_GH=1
[[ "$MIRROR_HOSTS" == both || "$MIRROR_HOSTS" == gitcode ]] && WANT_GITCODE=1

GH_ENABLED=0
if [[ "$WANT_GH" == 1 ]]; then
  if [[ -n "${XLINGS_RES_TOKEN:-}" ]] || gh auth status >/dev/null 2>&1; then
    GH_ENABLED=1
    info "GitHub $GH_DST tag $VER"
    GH_TOKEN="${XLINGS_RES_TOKEN:-}" gh release view "$VER" -R "$GH_DST" >/dev/null 2>&1 \
      || GH_TOKEN="${XLINGS_RES_TOKEN:-}" gh release create "$VER" -R "$GH_DST" --title "$VER" --notes "$PROJ $VER (mirror of $SRC_REPO)"
  else
    echo "[mirror] FAIL: this run must mirror to GitHub and there is no auth for it." >&2
    echo "[mirror]   set XLINGS_RES_TOKEN, or run \`gh auth login\`," >&2
    echo "[mirror]   or pass MIRROR_HOSTS=gitcode to mirror only GitCode." >&2
    exit 2
  fi
else
  info "MIRROR_HOSTS=$MIRROR_HOSTS: not mirroring to GitHub"
fi

# CAN gitany AUTHENTICATE AS A GITCODE ACCOUNT, NOT IS A VARIABLE SET.
# `gitany auth test` asks the platform who the token is, so a refused or
# expired token stops the run here, before an upload, with the platform's own
# answer, and a configured account is as good as the environment's.
GITCODE_ENABLED=0
GITCODE_ACCOUNT=""
if [[ "$WANT_GITCODE" == 1 ]]; then
  GITCODE_ACCOUNT=$(gitcode_account)
  if ! command -v gitany >/dev/null 2>&1; then
    echo "[mirror] FAIL: this run must mirror to GitCode and gitany is not on PATH." >&2
    echo "[mirror]   xlings install xim:gitany -y -g -u" >&2
    echo "[mirror]   or pass MIRROR_HOSTS=gh to mirror only GitHub." >&2
    exit 2
  elif [[ -z "$GITCODE_ACCOUNT" ]]; then
    echo "[mirror] FAIL: this run must mirror to GitCode and there is no gitany account for it." >&2
    echo "[mirror]   set GITANY_TOKEN_GITCODE, or name a configured account (\`gitany auth list\`)" >&2
    echo "[mirror]   in MIRROR_GITCODE_ACCOUNT, or pass MIRROR_HOSTS=gh to mirror only GitHub." >&2
    exit 2
  elif ! gitany ${GITANY_CI[@]+"${GITANY_CI[@]}"} auth test "$GITCODE_ACCOUNT" >&2; then
    echo "[mirror] FAIL: the gitany account '$GITCODE_ACCOUNT' is refused by GitCode (see above)." >&2
    exit 2
  fi
  GITCODE_ENABLED=1
  info "GitCode $GITCODE_DST tag $VER"
  write_gitcode_plan
else
  info "MIRROR_HOSTS=$MIRROR_HOSTS: not mirroring to GitCode"
fi

# Both legs IN PARALLEL: they are fully independent, and the GitCode leg is
# cross-border-slow — serializing them doubled wall time for nothing.
GH_PID=""; GITCODE_PID=""
if [[ "$GH_ENABLED" == 1 ]]; then
  mirror_github "https://github.com/${GH_DST}/releases/download/${VER}" "$MIRROR_LEG_DEADLINE_GH" &
  GH_PID=$!
fi
if [[ "$GITCODE_ENABLED" == 1 ]]; then
  mirror_gitcode "$GITCODE_ACCOUNT" "$MIRROR_LEG_DEADLINE_GITCODE" &
  GITCODE_PID=$!
fi
[[ -n "$GH_PID"     ]] && wait "$GH_PID"
[[ -n "$GITCODE_PID" ]] && wait "$GITCODE_PID"

# ── Completeness gate: verify every asset on every ENABLED host ──
# A4: this is the mirror's definition of done. The caller must treat a
# non-zero exit as a hard failure (release.yml does since the 0.0.85
# incident — the old `|| echo non-blocking` swallowed exactly this).
info "verify:"
rc=0
hosts=()
if [[ "$GH_ENABLED" == 1 ]]; then
  hosts+=("github.com/$GH_DST")
  for a in "${ASSETS[@]}"; do
    # RETRIED, BECAUSE A MIRROR CAN ANSWER 502 FOR AN ASSET IT HOLDS.
    # v2026.8.25.1 failed here twice: every one of the 16 assets reported
    # "already mirrored, skipping", and the gate then failed one of them on a
    # single 502 from the edge. Fetched by hand a minute later it was
    # 5,772,395 bytes with the published sha256 — the file was never missing.
    #
    # `--retry-all-errors` and not `--retry`: plain `--retry` covers transient
    # HTTP codes but not the transport-layer failures this path also sees, and
    # this repository has paid for that distinction before (ci-curl-52).
    #
    # `|| echo ERR` APPENDS, it does not replace — `-f` makes curl exit
    # non-zero on 502 while `-w` has already written the code, so the variable
    # read `502ERR` and the log could not be grepped for a status. Substituted
    # only when curl printed nothing at all.
    url="https://github.com/${GH_DST}/releases/download/${VER}/${a}"
    code=$(curl -fsS -o /dev/null -w '%{http_code}' -L \
                --retry 3 --retry-all-errors --retry-delay 3 --max-time 120 \
                "$url" 2>/dev/null)
    [[ -n "$code" ]] || code=ERR
    echo "  $code  $url"
    [[ "$code" == 200 ]] || { rc=1; echo "[mirror] FAIL: missing/unverified: $url" >&2; }
  done
fi
if [[ "$GITCODE_ENABLED" == 1 ]]; then
  hosts+=("gitcode.com/$GITCODE_DST")
  # Anonymous, as a user reads it: each asset is downloaded from the public
  # URL and its sha256 compared with the digest of the bytes uploaded. gitany
  # reads a stale CDN object again, up to five times, before it calls a mismatch.
  if ! gitany ${GITANY_CI[@]+"${GITANY_CI[@]}"} --anonymous -P "$MIRROR_MAX_PARALLEL" --timeout 900 \
         mirror --plan "$GITCODE_PLAN" --verify; then
    rc=1
    echo "[mirror] FAIL: GitCode does not serve every asset with the uploaded digest (see above)." >&2
  fi
fi
if [[ $rc != 0 ]]; then
  echo "[mirror] hint: if an asset above was WARNed at a leg deadline, raise MIRROR_LEG_DEADLINE_GH/GITCODE for this run; the run is repeatable: a finished asset is left as it is." >&2
fi
[[ $rc == 0 ]] && info "all assets mirrored + verified on ${#hosts[@]} host(s) (${hosts[*]}) in ${SECONDS}s"
exit $rc
