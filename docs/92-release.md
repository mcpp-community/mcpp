# 92 — Releasing mcpp

**Reader:** a maintainer cutting a release of mcpp itself.

**The question this chapter answers:** what steps take a commit to a released
version users can install, and how is each one verified.

**Not here:** publishing a package to the index, which is
[11 — Publishing a Library](11-publishing-a-library.md), and what may change
between releases, which is [51](51-supported-versions.md).

How a release of **mcpp itself** reaches users. This is maintainer-facing; for
packaging an *ordinary* project see [10 — Packaging for Release](10-pack-and-release.md).

Until now this process lived only in commit messages and workflow comments. One
of those commit messages contains a misdiagnosis that is corrected in §5.

## 1. Three persistent version sites, plus one derived CI value

| Site | Group | Moves when |
|---|---|---|
| `mcpp.toml` `[package].version` | **being built** | work starts on a new version |
| `modules/versioning/src/version.cppm` `MCPP_VERSION` | **being built** | same commit as above (compiled-in copy) |
| `xlings.toml` `[dependencies] mcpp` | **bootstrapped from** | separately, *after* a release is installable |
| `ci-fresh-install.yml` `MCPP_PIN` | **version under test** | **nothing — it is derived at run time** (§5) |

`.github/tools/check_version_pins.sh` machine-checks the persistent
relationships: the two "being built" sites must be equal, and the bootstrap pin
must never be **newer** than the version being built.

```bash
bash .github/tools/check_version_pins.sh
```

Run it with **bash**, not `sh`. It uses process substitution (`done < <(...)`),
which POSIX `sh`/dash cannot parse — `sh check_version_pins.sh` fails with
`Syntax error: redirection unexpected` around line 95. That is the invoking
shell, not a defect in the script: its shebang is `#!/usr/bin/env bash` and CI
invokes it as `bash`.

The two groups are deliberately allowed to differ. Bumping them together is what
an earlier revision of the pin checker required, and it sent every CI job to
install a version that did not exist yet.

## 2. The pipeline

`release.yml` (tag push, or `workflow_dispatch` with no input, which derives the
tag from `mcpp.toml`) does all of this:

```
find: the tag's commit and tree, and the ci.yml run that verified the tree
  → promote that run's release-openkal artifact (checksums and version checked)
    or, with `unverified` or when its assets are gone, release-build: pack on one Linux machine, candidates on six hosts
    or, without such a run, refuse
  [canaries beside them, when started by hand with `canaries`]
  → create-release: GitHub Release v<version> with the bundle, its alias, the okb + .sha256 sidecars
  → recompute every payload hash and publish immutable mcpp-release.json
  → mirror to xlings-res/mcpp on GitHub
  → open the index PR against openxlings/xim-pkgindex from the sealed manifest
  → [mirror to xlings-res/mcpp on GitCode, when started by hand with `gitcode`]
  → workflow_run hook fires ci-fresh-install (its gate runs the matrix once the index serves the release)
```

GitCode is mirrored by the release only when it is started with `gitcode`
(`gh workflow run release.yml -f gitcode=true`; 2026.11.14.1+). A GitHub runner
uploads to GitCode at about 0.012 MB/s: v2026.11.13.1 spent 713 s there, 604 s
per archive, against 64 s for all eight assets on GitHub (the platform archives of that release). Otherwise the owner
mirrors GitCode from a host with a usable route, with the same script, and
merges the index PR after that (§3):

```bash
MIRROR_GITCODE_ACCOUNT=<account> MIRROR_HOSTS=gitcode bash .github/tools/mirror_res.sh mcpp <version>   # gitany on PATH
```

The GitCode leg is one [gitany](https://github.com/Sunrisepeak/gitany) plan
(2026.12.7.2+; before it, `gtc`): ensure the release, upload each asset, read
it back and compare its sha256. The release workflow installs the gitany named
by `GITANY_VERSION` (2026.12.6.3) with the xlings this repository pins and gives
it the account `GITANY_TOKEN_GITCODE` (the secret `GITCODE_TOKEN`); a local run
names an account configured in gitany, `MIRROR_GITCODE_ACCOUNT`
(`gitany auth list`). The script checks the account with `gitany auth test`
before it uploads, runs the plan up to three times (a finished asset is
`unchanged` the next time; a same-named asset with other bytes is a conflict,
exit 8, and nothing is overwritten), and ends with an anonymous `--verify` of
the plan: each asset is downloaded from its public URL and its sha256 compared
with the digest of the bytes uploaded. That verification, not an HTTP status,
is the gate. The run is repeatable, and `MIRROR_HOSTS=gtc` is refused with the
new value.

**The two forms (2026.12.20.1+).** A release is mcpp's ok images in two
containers (design 2026-12-18 §5.6):

| Asset | Contents | Installed by |
| --- | --- | --- |
| `mcpp-<version>-openkal-bundle.tar.gz` | the images of x86_64 and aarch64 (`lib/<arch>/mcpp.oke`), the runner of each host (`libexec/okrun/<os>-<arch>/okrun`: Linux and macOS on both architectures, Windows on x86_64) and the launchers `bin/mcpp` (POSIX) and `bin/mcpp.exe` | `install.sh`, Homebrew, the AUR `mcpp-bin`, Nix, PyPI (cut per host) |
| `mcpp-openkal-bundle.tar.gz` | the same bytes, the versionless name `install.sh` asks the latest release for | `install.sh` |
| `mcpp-<version>.okb` | the images as one ok package | xlings (`xim:mcpp`) |

Each has a `.sha256` sidecar. A release before it published an archive per
platform (`mcpp-<version>-<platform>-<arch>.tar.gz|.zip`).

**Promoted or built (2026.11.21.1+).** `release-build.yml` makes both forms,
and a full set of `ci.yml` runs it. Its `pack` job packs, with this tree's
engine as `build.yml` built it, the bundle
(`--target x86_64-openkal --target aarch64-openkal --mode self-contained
--systems linux,macos,windows`) and the okb with it on one Linux machine, checks
the bundle's files and that the images carry no path of the machine that built
them, and keeps everything as the artifact `release-openkal`. Its `candidate`
job installs the bundle on Linux x86_64 and aarch64, macOS arm64 and x86_64 and
Windows x86_64 (`.github/tools/candidate_smoke.sh`): over the previous release
where one served the host, the launcher answers the version, the unpacked tree
is the home, a new project builds and runs, and this host's runner runs the
okb. A full set that passes leaves the artifact `verified-<tree>`. `find`
reads the tag's tree: when a run verified it and still keeps its
`release-openkal` artifact (seven days), `promote` takes it, checks each
`.sha256` sidecar, and the release ships what that run tested. The run's summary
states which it did.

**A tree no full set verified is refused (2026.12.22.2+).** An ordinary pull
request runs the tests its change affects, and a push to main tests nothing, so
no other run has exercised the release's forms and channels. The message names
the two ways on: run the full set on that commit (`gh workflow run ci.yml --ref
<ref>`), or start the release with `-f unverified=true`, which builds it and
holds it to its candidates alone.

**The full set runs in two repositories at once (2026.12.22.2+).** A pull request
that changes the version runs it, as does one labelled `ci:full` and a run
started by hand. `ci.yml` pushes the commit to `speak-agent/mcpp-mirror`, whose run of
the same file takes the lanes [`.github/ci.toml`](../.github/ci.toml) gives it;
`mirror-result` shows each of those lanes on the pull request as the status
`mcpp-mirror / <lane>`, and only when both parts pass is the tree marked.
A job that failed in the mirror is run again there, and then `mirror-result`
here. When the mirror cannot be used, every lane runs in the main repository and
a warning says why. Nothing moves main between that run and the merge.

`create-release` creates the release with every asset once the pack and every
candidate have passed, so no release exists with a form or a host missing
(2026.11.13.1+). The
ecosystem canaries (xlings, mcppls; `.github/release-canaries.toml`) build with
the candidate only in a release started by hand with `canaries`
(`gh workflow run release.yml -f canaries=true`), and then gate the creation of
the release; their build took 48 of the 109 minutes of v2026.11.12.1, and each
project's own CI validates the release after it.

### 2.1 The immutable release manifest

`release-manifest` waits for `create-release`. It downloads the
final non-draft, non-prerelease GitHub Release, recomputes the SHA256 of each
form, verifies the corresponding `.sha256` sidecar, and publishes
`mcpp-release.json` schema 2 (2026.12.20.1+):

```json
{
  "schema": 2,
  "version": "<version>",
  "tag": "v<version>",
  "commit": "<full-tag-commit>",
  "assets": [
    {
      "form": "bundle",
      "name": "mcpp-<version>-openkal-bundle.tar.gz",
      "sha256": "<recomputed-sha256>",
      "hosts": ["linux-aarch64", "linux-x86_64", "macos-aarch64", "macos-x86_64", "windows-x86_64"],
      "arches": ["aarch64", "x86_64"]
    },
    {
      "form": "okb",
      "name": "mcpp-<version>.okb",
      "sha256": "<recomputed-sha256>"
    }
  ]
}
```

The array holds the bundle, then the okb, both required. `hosts` and `arches`
are read from the bundle itself: the hosts it has a runner for and the
architectures it has an image of. The versionless alias and the source archive
are intentionally not desired-state rows. Schema 1, which releases up to
2026.12.18.1 carry, listed one row per platform archive (`platform`, `arch`,
`name`, `sha256`).

The workflow then downloads the public release again, regenerates the manifest,
and requires a byte-for-byte match. A workflow rerun accepts an existing
manifest only when it is already byte-identical; it never overwrites different
bytes for the same tag. Downstream release consumers (notably the `mcpp-bin`
PyPI wheel builder in `tools/pypi/`, the index
entry (`index_pr.py`), the package notification (`tools/release/notify_packages.py`)
and the Nix flake) must consume this manifest instead of guessing completeness
from a moving workspace or from a subset of release assets.

Two steps are **not** automated:

- **merging the xim-pkgindex index PR** — a maintainer does it. Until it lands,
  the released version is downloadable but not installable via `xlings install`.
- **bumping `xlings.toml`** — see §4.

The index PR is written by the release itself (`.github/tools/index_pr.py`,
2026.11.14.1+; it used to ask the index's updater, which waited for both
mirrors): branch `auto/bump-xim-mcpp`, commits by `mcpp-release`, the digests
those of the sealed `mcpp-release.json`, and a diff that is invariably +17/-1:
`xpm.openkal`, the table of the images every system starts, gains the version as
an okb entry -- the GLOBAL and CN urls of `mcpp-<version>.okb` and its digest, for
each of the two architectures -- and the recipe's `install` keeps the okb as
`mcpp.okb` and registers it with `format = "ok"`, which the index's client floor
(xlings 2026.12.18.1) reads.
Its body starts with the updater's marker
(`<!-- xpkgindex-update: {"id":"xim:mcpp","candidate":"<version>"} -->`), by
which the updater makes no proposal of its own, and states whether the run
mirrored GitCode. A run started again finds the marker and opens nothing. The
deletion is the load-bearing part — the script *replaces* the table's
`["latest"]` line rather than adding one. A hand-written index PR is not
an equivalent shortcut, and filing one alongside the release's carries two
distinct costs, both incurred on 2026-09-05 by `xim-pkgindex#764`:

- The hand-written diff appended `["latest"] = { ref = "<new>" }` above the
  existing line instead of replacing it, leaving two `["latest"]` keys in each
  table the recipe then had. A Lua table constructor takes the last assignment, so `latest`
  resolved back to the previous release. The exact-version entry was present and
  correct, so every pinned consumer stayed green — mcpp's own CI pins exactly and
  never saw it. Only `xlings install mcpp` without a version served the stale
  binary.
- Landing ahead of the generated PR left that PR conflicting. The resolution is to
  take the generated branch's side of `pkgs/m/mcpp.lua`; it differs from the
  hand-written `main` only by the stale `["latest"]` lines.

A merged index PR is therefore confirmed by what `latest` resolves to, which the
presence of the version string elsewhere in the file does not answer:

```bash
curl -fsSL https://raw.githubusercontent.com/openxlings/xim-pkgindex/main/pkgs/m/mcpp.lua \
  | grep -n '\["latest"\]'
```

Exactly one line comes back, that of `xpm.openkal`, and it names the version just
released: the okb is the images every system starts, and the tables of the systems
inherit it. A second line, or one naming the previous release, is the duplicate-key
defect above.

### 2.2 The Arch Linux packages

`aur-publish.yml` brings two packages of the AUR to the latest release with
[`mcpp-community/aur-publish`](https://github.com/mcpp-community/aur-publish):
`mcpp-bin`, which installs the bundle's files of the machine's architecture, and
`mcpp-m`, which builds them from the source archive `mcpp-<version>.tar.gz` by the
release's steps, with the mcpp the release pins in `xlings.toml`. It runs after
`release`, every six hours and on request. Before a push the package is built,
installed and checked on both architectures (`tools/aur/check.sh`), and `mcpp-m`
is pushed only when its image and runner are the release's byte for byte. The
templates, the switches and the key are described in
[`tools/aur/README.md`](../tools/aur/README.md).

## 3. Verifying a release

The mirror script verifies its own uploads, but the checks worth doing by hand
are the ones that do not trust a sidecar:

```bash
V=<version>
# both hosts serve both forms, byte-exact
for a in openkal-bundle.tar.gz okb; do
  n="mcpp-$V-$a"; [ "$a" = okb ] && n="mcpp-$V.okb"
  for h in github.com gitcode.com; do
    curl -fsSL -o /dev/null -w "$h $n %{http_code} %{size_download}\n" \
      "https://$h/xlings-res/mcpp/releases/download/$V/$n"
  done
done
# the index's sha256 values match the okb (recompute; do not read the sidecar)
curl -fsSL -o /tmp/p.okb "https://github.com/xlings-res/mcpp/releases/download/$V/mcpp-$V.okb"
sha256sum /tmp/p.okb   # compare against pkgs/m/mcpp.lua in xim-pkgindex
```

To repeat the release gate locally against the public GitHub inventory:

```bash
V=<version>
TAG="v$V"
AUDIT=$(mktemp -d)
mkdir -p "$AUDIT/assets"
gh api "repos/mcpp-community/mcpp/releases/tags/$TAG" > "$AUDIT/release.json"
gh release download "$TAG" -R mcpp-community/mcpp --dir "$AUDIT/assets"
python3 tools/release/generate_manifest.py \
  --release-json "$AUDIT/release.json" \
  --assets-dir "$AUDIT/assets" \
  --version "$V" \
  --tag "$TAG" \
  --commit "$(git rev-list -n 1 "$TAG")" \
  --output "$AUDIT/expected.json"
cmp "$AUDIT/assets/mcpp-release.json" "$AUDIT/expected.json"
```

This command recomputes payload hashes; it does not copy hashes out of the
published manifest or blindly trust the sidecars.

Then a real install, in a **clean-room `XLINGS_HOME`** — never the machine's own
`~/.xlings`, which can mask a broken index with cached state:

```bash
export XLINGS_HOME=$(mktemp -d)
xlings update
xlings install mcpp@$V -y
"$XLINGS_HOME/subos/default/bin/mcpp" --version   # the shim starts the okb with the runner
```

**Index propagation is not instant.** `xim-pkgindex` reaches clients as a CDN
artifact, not a git clone, so a freshly merged bump is invisible for a while
(measured at ~5 min on 2026-07-30; the documented worst case is ~40 min). A
clean-room that still reports the old `latest` has not failed — it has not caught
up.

Whether the index serves a version is one script, `.github/tools/index_serves.py
<version> [--latest]`, read through the channel clients read: the pointer file
`xim-index-pointers.json` of `xlings-res/xim-index` names the index artifact (the
release `v<index_version>`); the script checks the artifact's sha256 against the
pointer's and requires `pkgs/m/mcpp.lua` to carry the version for each system, in
its table or in `xpm.openkal` (with `--latest`, also as the `latest` the system
reads). It prints one JSON object
and exits 0 (served), 1 (lagging: the release is younger than 6 hours), 3
(overdue) or 2 (the channel could not be read or has a shape the script does not
know; a changed format is a fault, not a delay). `ci-fresh-install` and the
`latest` job of `ci-bootstrap` both ask it; neither waits.

`ci-fresh-install` starts with a `gate` job of a few seconds. On the release
workflow's completion and then at minute 17 of every hour it resolves the newest
release, ends if the commit of the release's tag carries a `ci-fresh-install`
commit status (the version was verified), and otherwise asks the script. Served:
the install matrix runs, and its `record` job writes the commit status, success
or failure. Lagging: the run ends green with a notice, and the next hourly run
asks again. Overdue or undetermined: the run fails and names the remedy (merge
the xim-pkgindex pull request; check that the index repository's release train
published). A failure is recorded as well and ends the automatic runs for that
release; a manual run (`gh workflow run ci-fresh-install.yml`) runs the matrix
whatever the index says, and `-f mode=auto` decides as the hourly run does. The
daily 06:00 run is the health check: it runs the matrix again on a release that
is verified, and asks the script first, so that it neither tests nor records a
release that the index does not serve yet.

## 4. The bootstrap pin: its definition and its update conditions

`[dependencies] mcpp` of `xlings.toml` is the **starting point of self-hosting** —
the released mcpp that `xlings install` puts in the project so CI can build
mcpp from source. It is also what a developer builds with: inside a clone, the
`mcpp` shim runs this version and no other, and refuses to run until
`xlings install` has installed it. Its only requirement is that it can build the
**current** tree.

**It does not have to move with every release.** The index retains every
published version (105 entries at the time of writing, back to the 0.0.x series),
so an older pin keeps resolving indefinitely — verified by installing a
two-releases-old version against the current index.

**It moves when the tree needs it**: when `mcpp.toml` or the sources use something
the pinned mcpp does not have — a key, a table, a toolchain line. CI tells when
that moment has come, because the pinned mcpp builds the tree with `--strict`,
which makes a key it does not know an error. Without it the pinned mcpp warns,
drops the key, builds something other than the manifest describes, and exits 0
(2026.9.24.1 against the `[test] windows_code_page` of 2026.10.5.2). Three jobs build
the tree on every pull request that changes code:

| Job | mcpp | Installation and build |
| --- | --- | --- |
| `build.yml` (four hosts) | the pin | installed globally by `install_pinned_mcpp.sh`, `mcpp build --strict` |
| `ci-bootstrap.yml` `developer` (Linux, macOS, Windows) | the pin | a cold clone: `xlings install` in the checkout, then `mcpp build --strict` through the shim |
| `ci-bootstrap.yml` `latest` (Linux) | the newest release | only while the pin lags it |

A pull request that needs a newer pin fails there, and moves the pin in the same
pull request.

**The one hard constraint is direction**: the pin must never name a version that
is not yet installable. Bump it only after the release is published, mirrored,
**and merged into xim-pkgindex** — otherwise every CI job fails with
`package 'mcpp@<unreleased>' not found`. Once its syntax issue is repaired,
`check_version_pins.sh` enforces the weaker "never newer than the version being
built"; the index condition requires human judgement.

"Merged into xim-pkgindex" is necessary but not sufficient: clients read a CDN
artifact, not the git tree. On 2026-09-05 the pin commit reached `main` 19
seconds before the index PR merged, and the CI jobs it triggered resolved the
index 51 seconds *after* the new pointer asset had been replaced — and still
received the previous artifact. All nine workflows failed at bootstrap, none of
them having compiled a line. The observable condition is the pointer itself:

```bash
curl -fsSL https://raw.githubusercontent.com/xlings-res/xim-index/main/xim-index-pointers.json \
  | python3 -c 'import json,sys; n=json.load(sys.stdin)["indexes"]["xim"]; print(n["index_version"], n["source_commit"])'
```

`index_version` must equal the short SHA of xim-pkgindex `main` before the pin is
pushed. Nothing enforces this, and in the job log the resulting failure is
indistinguishable from a genuinely wrong version name. For the release itself the
condition is `python3 .github/tools/index_serves.py <version> --latest` (§3).

## 5. `MCPP_PIN` is derived, and the consequence

`ci-fresh-install.yml` used to carry a second hand-edited copy of the pin. It was
never the same thing: `MCPP_PIN` is the version **under test** — always the newest
published release — while `xlings.toml` names the version **bootstrapped from**.

It is now derived once, by the `gate` job, from the releases API, and every
install job consumes that single output. Two properties had to hold, and the
hardcoded literal only bought the first:

1. **The version must be explicit.** Bare `xlings install mcpp` resolves "newest
   in the runner's index copy", so a lagging runner silently tests an *older*
   binary and reports green. Naming the version makes a lagging index fail loudly
   with `version not found`. A derived string is every bit as explicit as a
   literal one.
2. **The gate and the jobs must name the same version.** On 2026-07-21 they did
   not: the index guard reported "index tracks 0.0.102" while the jobs installed
   0.0.100 ten seconds later, meeting an index whose floor was 0.0.101 (#265).
   The guard was already deriving the right answer and throwing it away. Feeding
   both from one value makes that disagreement structurally impossible.

`check_version_pins.sh` rejects a literal `MCPP_PIN:`. Do not reintroduce one: a literal
would again let the gate and the installed version drift apart.

> **Correction.** Commit `3b1cb6b` ("bootstrap pin -> 2026.7.29.2") states *"the
> index no longer serves .1"* and quotes `version '2026.7.29.1' not found`. That
> diagnosis is wrong: `2026.7.29.1` installs fine from the current index. The real
> cause was a **stale local index copy** — the same propagation lag described in
> §3, seen from the other side. Nothing about a release removes older versions,
> and no reasoning should be built on the idea that it does.

> **The same misdiagnosis, again (2026-08-06).** `ci-aarch64-fresh-install`
> failed with `xlings: version '2026.8.5.3' not found for 'mcpp' — available:
> 2026.8.6.1`, and the fix commit again claimed the index had dropped the
> version. It had not: both `openxlings/xim-pkgindex` and `d2learn/xim-pkgindex`
> list 63 mcpp versions including `2026.8.5.3`. Note what `available:` actually
> enumerated — a single version, the one that job had just installed — which is
> the shape of an *installed-versions* view, not an index listing. That step
> resolves the **project's** pin, and a project-scoped resolve is
> the documented scope trap.
>
> The bump itself was fine (§4 endorses it, and it did unblock the job). The
> lesson is narrower and keeps being relearned: **before concluding "the index
> dropped it", read the index.** One `curl` of `pkgs/m/mcpp.lua` settles it.

## 6. Checklist

```
[ ] version bumped in mcpp.toml + fingerprint.cppm (one commit)
[ ] CHANGELOG entry, in English (it is the release notes; commits and pull requests are English too)
[ ] `bash .github/tools/check_version_pins.sh` passes (verifies `mcpp.toml` = `MCPP_VERSION`, and `xlings.toml` is not newer)
[ ] the release pull request passes a full set, its last commit included (it leaves `verified-<tree>`)
[ ] merge to main with no later change; main's run builds, saves the caches and pushes main to the mirror
[ ] gh workflow run release.yml --ref main
[ ] release.yml green; its summary says "Promoted" (else it built, and says why)
[ ] release.yml green (the bundle, its alias and the okb + immutable manifest + publish-ecosystem)
[ ] downloaded mcpp-release.json regenerates byte-identically from public assets
[ ] GitCode mirrored (release started with `gitcode`, or `MIRROR_HOSTS=gitcode mirror_res.sh` locally: it ends with the anonymous digest verification)
[ ] mirrors serve the bundle and the okb on BOTH hosts, sha256 recomputed
[ ] merge the xim-pkgindex index PR
[ ] index `latest` resolves to the new version in all three platform tables
[ ] the `xim` `index_version` of xim-index-pointers.json equals xim-pkgindex `main`
[ ] `python3 .github/tools/index_serves.py <version> --latest` exits 0
[ ] the commit of the release's tag carries the status `ci-fresh-install` (success), written by the hourly run
[ ] clean-room XLINGS_HOME: xlings install mcpp@<version> succeeds
[ ] (optional) bump xlings.toml — only now, never earlier
```

