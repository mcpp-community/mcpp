# 25 — The Home, Its Indices and Its Store

**Reader:** someone who decides where mcpp keeps what it installs: a developer
with an existing `~/.xlings`, an administrator of a shared machine, a Luban
system.

**The question this chapter answers:** what is in an mcpp home, which program
owns each part, and how a home reuses packages another home already has.

**Not here:** choosing a toolchain, which is [20 — Toolchain
Management](20-toolchains.md), and a project's own build environment, which is
[23 — The Project Environment](23-the-project-environment.md).

mcpp installs toolchains and packages through xlings, its package provider. A
payload — an installed package version — is written by the provider alone and
is never modified afterwards: mcpp does not patch, mark or copy it. Whatever a
build needs that a payload does not hold (a loader, a run path, a sysroot) is
stated on the build's own command lines.

## 1. The layout

```
~/.mcpp/                    (MCPP_HOME)
  config.toml
  indices/<name>/           the data of each index mcpp serves (mcpplibs, [index.repos.<name>])
  xpkgs/                    the payloads those indices serve
  registry/                 the builtin provider's home: its index (xim), its runtime environments, its store, its entry (okrun)
    data/xpkgs/             toolchains and tools; an entry may be a link to an upstream's payload
  scope/                    mcpp's scope in a reused xlings home (§5): xlings.toml and its state
  build-cache/  cache/  provisioned/ …

<project>/.mcpp/
  .gitignore                `*`: the directory ignores itself (2026.11.8.1+)
  compiler-runs/<hash>/     the locks of a build's generated sources
  indices/<name>/           the data of the project's own [indices]
  xpkgs/                    the payloads they serve
```

Processes share a home. Writing the provider's state is one process at a time
(2026.11.10.1+): a process takes the state turn before it installs a package,
adds or removes an index repository, or changes the runtime; it keeps the turn
for the package's own dependencies, and a process that waited for it looks for
the package again first, so a package two builds ask for at once is installed
once. A build with nothing to install takes no turn and waits for nobody's
install (2026.12.24.1+). The turn is the lock `.mcpp-state.lock` in the real directory of the
state (`registry/subos`, every link resolved; 2026.11.13.1+), so homes that
reach one state through a link take one turn. Releases before 2026.11.13.1
took `registry/.install.lock`, for installs only.

`<project>/.mcpp/` is the machine's state of the project, never its sources.
mcpp writes `.gitignore` with the one line `*` into it whenever it creates or
uses it, so version control ignores it in a project whose own ignore file does
not name it.

Ownership follows the index. An index mcpp serves keeps its data and its
payloads in mcpp's home; the provider's own indexes (`xim` and the ones it adds)
stay under `registry/`. A local path index (`path = "…"`) is read where it is.
A relative `path` is relative to the manifest that states it (in
`[workspace.indices]`, to the workspace root). A host tool reads the index its
own package's manifest states, and a changed `path` is followed by the next
build *(2026.12.26.1+; before, a host tool did not find a dependency that such
an index alone holds, and a changed `path` kept the directory of the first
build)*.

A project's `[indices] <namespace> = { url = "…" }` names a repository, at a
`rev`, a `tag` or a `branch`, or at the remote's default branch without one:

```toml
[indices]
acme = { url = "https://git.example.org/acme/index.git", rev = "1a2b3c4" }
```

mcpp checks it out at that reference into `<project>/.mcpp/indices/<namespace>`
*(2026.12.22.3+; earlier versions read the repository at its head)*, and the
copy states which url and reference it is of. The first build that needs it fetches it, and so does one after the
entry changed or the copy was removed. A build does not move a copy that is
there: `mcpp index update` does, for an entry without a `rev` or a `tag`, and
`mcpp index pin <name>` writes the commit in use into the entry. Offline, or
with `auto_refresh = false`, the copy that is there serves when it is of the
declared url and reference; another one is refused. The machine needs no `git`
([05](05-dependencies.md#how-a-git-repository-is-read-202612241)).

A project's `[indices] <namespace> = { path = "…" }` serves the whole namespace
from that directory: the published index is not read for it. With
`overlay = true` *(2026.12.20.1+)* the directory serves the packages it holds and
the rest of the namespace comes from where it would come without the entry, so a
repository can stage a descriptor before the index publishes it. A package both
serve is refused, naming the overlay: an overlay adds packages and does not
replace one. `[workspace.indices]` takes the same key. `overlay` belongs to a
`path` index; with `url` it is refused. A key an index entry does not have is
reported. An earlier mcpp does not read `overlay` and serves the namespace from
the directory alone; a manifest that relies on it states the floor in
`[package] mcpp`.

A package of a project's own index is installed through the project's
environment, and so is what it needs at run time (its descriptor's
`deps.runtime`). That environment's library view follows the machine's on the
run-time search a link writes and the post-link validation reads *(2026.12.20.1+)*;
before, a library installed there was reported unreachable and was not found
when the program ran.

A home created by an earlier mcpp keeps working. Its index data moves to
`indices/<name>` once, on the first run; payloads already installed under
`registry/data/xpkgs` stay where they are and are still found, and what was
built against them keeps running. The markers an earlier mcpp wrote into
payloads (`.mcpp_ok`, `.mcpp-fixup.json`) are no longer read.

### Selecting the home (2026.10.19.1+)

Choose a directory before the first initialization:

```powershell
mcpp self init --home D:\mcpp
```

The selection persists across processes without setting an environment variable.
The original home is chosen by `MCPP_HOME`, then a portable installation root,
then the user's `.mcpp`. Its `home.toml` names the effective home; mcpp reads
that file once. By default the original and effective directories are the same.
A locator in the target directory is ignored. `MCPP_HOME` is never rewritten.

An existing initialized home requires an explicit switch:

```powershell
mcpp self init --force --home E:\mcpp
```

This saves the new default and initializes it. Old data and existing target data
remain in place. `mcpp self config` and `mcpp self doctor` report the original,
effective and previous directories when relevant. The previous path is a report,
not a migration or automatic cleanup instruction. Nested original/target homes
are refused. Selecting the original directory removes its locator.

On Windows, the first explicit `self init` may offer `D:\mcpp` and the user's
`.mcpp` when D is a writable local fixed drive and stdin/stderr are terminals.
An existing `D:\mcpp` that is a file or reparse point is not suggested; an explicit
`--home` still selects a custom path. Enter selects D; only `1`, `2` and an empty line are accepted. Other input exits
with a `--home` hint. There is no menu on Linux, macOS or noninteractive runs,
or when an environment, portable installation or saved selection supplies home.

`self init --force` without `--home` retains its registry/cache reset semantics.
For a redirected home it names the effective target before resetting it.
`--system self init --home` is refused. The exact selection and persistence
rules are in [SPEC-010](specs/home-initialization.md).

**A path keeps the spelling it is given (home 2026.11.27.1+, every path
2026.12.7.1+).** A home, a project, a path dependency, a toolchain tree or a
directory the system reports (the temporary and runtime directories) named
through a symbolic link, a junction, a `subst` drive or an AppContainer's
drive letter is used under that name: mcpp makes the path absolute and
lexically normal, and opens files and starts programs under it, so `mcpp self
env` and every path handed to a tool show the directory the user named. Whether
two paths are one object -- a home borrowed from an upstream, a project inside
the home, two declarations of one path dependency -- is answered with their
links followed and then by the objects' identities, which the system reads
without opening any parent directory by another spelling. When an identity
cannot be read, the question is decided by the spelling and the build reports
it as degraded, naming the question. A key built from a path (a cache entry's
user, a plan's work directory) uses the spelling: two spellings of one tree
make two keys, which costs one more entry and gives no wrong result. A process
granted a tree through a drive alias whose parents it may not open builds as
any other process does. [SPEC-020](specs/paths.md) states the rules; a check in
CI holds the calls that resolve a path to its physical spelling to the one
module that prints it in a diagnostic.

### Initialization and network diagnosis (2026.10.19.1+)

`self env`, `self config`, `self doctor` and `toolchain list` read local state
without installing tools. `self config --mirror CN|GLOBAL|auto` updates only local
configuration, so it remains usable while the network is broken.

The builtin registry is made when an operation first needs it, never by reading
the configuration: making it fetches the index. Until then, the indexes, the
mirror and the upstreams mcpp states are its record,
`registry/.mcpp-registry.json`, and the registry is made with them, so its first
download goes to the mirror chosen. An offline run makes no registry. When the
file that holds them lost one of them (left empty as the machine stopped, or a
slip in it), the next operation states them again from the record, offline too;
the packages stay, and the file as it was is kept beside it *(2026.12.24.1+)*.

The mirror is the region downloads are taken from first: `CN` (GitCode) or
`GLOBAL` (GitHub), each falling back to the other. It is chosen once, when the
home is made *(2026.12.4.1+)*: `CN` where the time zone, or the locale's region
when the zone is UTC or unknown, is mainland China's, and `GLOBAL` otherwise;
the first network check keeps that choice unless its region was not reached
and the other was. `self config --mirror CN|GLOBAL` states it; `--mirror auto`
chooses again. A home that stated `auto` is given the chosen value once.
`self config` and `self doctor` show the mirror and what it was chosen by; a
run with no network problem says nothing about it.

The network check of a new home is one line, `Network  4/4 reachable`; each
source it asked is listed under `--verbose`. A network problem is said once,
with `help: check the network or proxy, or choose a mirror: mcpp self config
--mirror <CN|GLOBAL> (now GLOBAL)` (`xlings config --mirror` in a home that
reuses the machine's xlings, §5), and the run ends with one `tip:` line; it
never stops a download. The problems are a source the check did not reach and
a download that stopped (`MCPP_NETWORK_UNREACHABLE`), downloads below 100 KB/s
over 30 s (`MCPP_NETWORK_SLOW`), and an install that failed on the network.

`mcpp self config` shows the configuration a run of the home is given
*(2026.12.4.1+)*: `config.toml`, the mirror and what it was chosen by, each
index, the retention keys, and the provider those keys choose -- its version
and protocol, whether it is the one mcpp ships, its home, its upstreams and
archive directories, and the path of its own record. The record's contents, the
provider's install state, are not shown. The lines are the command's result on
standard output; `--format json` writes them as `mcpp.config`
([50](50-machine-output.md) §8).

An install tracks byte progress and source changes separately for each active
download. Time spent waiting for a download slot does not consume that budget.
Progress on another file does not renew a stalled file's budget.
From 2026.11.7.1, a stalled-download diagnostic names the file, elapsed interval
and source attempt. Provider preparation and process timeouts are reported
separately. Mirror selection
uses `mcpp self config --mirror auto`, `CN` or `GLOBAL`.

### Host inputs (2026.11.21.1+)

A build takes its toolchain, its base and its bootstrap tools from the store,
and the machine only where a statement says so:

| Input | Enabled by |
|---|---|
| the machine's toolchain | `[toolchain] default = { path = … }`, `msvc@system` |
| the machine's C library | `sysroot = "glibc@system"` |
| the machine's libraries | `[build] allow_host_libs = true`, `MCPP_ALLOW_HOST_LIBS` |
| a dependency's tool | `[xlings.overrides]`, `MCPP_XLINGS_OVERRIDE_<NS>_<NAME>` |
| a bootstrap tool | `[build] allow_host_tools = ["ninja", "patchelf"]` |

`allow_host_tools` is read from `MCPP_ALLOW_HOST_TOOLS` (a comma list, `none`
for none), else the project's `[build]`, else `config.toml`'s `[build]`. A tool
it names is taken from `PATH` when it is there, and from the store otherwise.
patchelf is run by mcpp only when it packs; a build does not require it.

mcpp links ninja as a library and runs a build's graph in its own process
*(2026.12.24.1+)*. `"ninja"` lets the machine's program run the graph instead. Both
write the same logs, so a build directory goes on under either. The store's
ninja is the program a build program is told of (`mcpp::ninja_program()`, 30).

Each input is a note once per project, and again when its path or version
changes:

```
note: ninja (bootstrap) is this machine's (1.11.1 /usr/bin/ninja), not the store's
  help: another machine may build differently; docs/25, "Host inputs"
```

When `mcpp.toml` states the input, the note adds that the statement holds only
on machines like this one, and that a machine's input belongs in `config.toml`.

### Archive directories (2026.11.21.1+)

An archive directory holds the archives payloads are installed from, found by
their sha256 whatever their file name: a directory `mcpp fetch --to` wrote, a
mirror on a shared volume.

```toml
# ~/.mcpp/config.toml
[xlings]
archives = ["/srv/mcpp-archives"]
```

The list is read from `MCPP_ARCHIVES` (separated as `PATH` is), else the
project's `[xlings] archives` (relative to `mcpp.toml`), else `config.toml`'s
(relative to it), and is passed to xlings, which asks its download cache, then
these directories, then the network. Offline (`--offline`, `[build] offline`),
the network is not asked: a payload the home lacks is installed from the cache
or a directory, and one no source holds is refused
(`artifact-unavailable-offline`, 05 — Dependencies, "Offline builds and mcpp
fetch"). A directory outside the project named in `mcpp.toml` is a note once:
another machine lacks it, and a machine's directory belongs in `config.toml`.
The same note (`machine-path-in-manifest`) is given once for a patch that a
project's manifest names by an absolute path (05 — Dependencies, "A dependency's
patches"): the manifest cannot move to another machine, and a patch is named
relative to the manifest that declares it.

An upstream (§3) and an archive directory are sources of different things, and
both hold: an upstream's installed payloads are published by link; an archive
is verified and installed.

### Retention of build outputs (2026.10.31.3+)

The build cache under `build-cache/v1/` is shared by every project of the home;
a project's `target/` is its own. Each has a retention, in config.toml:

| key | default | removed |
|---|---|---|
| `[cache] unused_days` | 30 | after a build, at most once a day: cache entries (packages, `std` modules, host tools, units, build programs' outputs) no build used for that many days |
| `[cache] max_size` | `"20GiB"` | a string: `"Infinity"` for no size budget, `"None"` to disable the build cache for this home, or a positive size such as `"20GiB"` (B bytes, b bits; case-sensitive). With a size, after a build and at most once a day, non-`std` entries are collected to `low_watermark * max_size` when their total passes `high_watermark * max_size` (2026.12.27.1+). Any other value is refused |
| `[cache] high_watermark` | 0.90 | the fraction of `max_size` at which the budget begins collecting (2026.12.27.1+) |
| `[cache] low_watermark` | 0.80 | the fraction of `max_size` collection stops at (2026.12.27.1+) |
| `[cache] compress` | false | compress cold package and unit payloads with zstd (2026.12.27.1+); `mcpp cache compress` does it by hand |
| `[cache] compress_after_days` | 14 | after a build, when `compress` is on: entries unused for this many days are compressed (2026.12.27.1+) |
| `[build] keep_days` | 3 | after `mcpp build` or `mcpp test`, at most once a day per project: build directories, and in those that stay the selection plans and package instances, no build used for that many days |
| `[build] target_budget` | none | after every `mcpp build` or `mcpp test` whose `target/` holds more than this size (`"20GiB"`, `"512MiB"`): every build directory no configuration records as current, whatever its age (2026.11.8.1+) |

`unused_days = 0` and `keep_days = 0` keep everything; for the size budget the
value is `max_size = "Infinity"` (2026.12.27.1+). The magnitude of a size and
its optional `i` are read in either case, but the final `B`/`b` is
case-sensitive: `"20MiB"` is 20 mebibytes of bytes and `"20Mib"` is 20 mebibits
(one eighth as many bytes); a size must be a whole number of bytes greater than
zero. Any value other than `"Infinity"`, `"None"` or such a size is refused.
`max_size = "None"` disables the build cache for this home: builds use the
`local` cache mode (no global dependency or unit cache, `target/` is not
cleared), automatic collection and compression after builds do not run, existing
cache files are kept, and explicit `mcpp cache` commands still work. An explicit
`--cache`, `MCPP_BUILD_CACHE` or project `[build] cache` keeps its higher place
in the precedence order.

`target_budget` is read from the project's (or
workspace root's) `mcpp.toml`, else from config.toml. When the directories still
in use hold more than the budget, the build warns and names the three largest;
nothing in use is removed. `mcpp self config --cache-unused-days <N>` and
`--keep-days <N>` write them; `mcpp self config` shows them.

Payload files (BMI, objects) are stored once under `build-cache/v1/blobs/` by
their SHA-256, and the entries holding the same bytes link to that blob rather
than keep another copy (2026.12.27.1+). A file system that refuses a hard link
leaves the entry as it was. Collection removes an incomplete entry first and
keeps the most recently used toolchain generation, warning when the budget
cannot be met without it; `mcpp cache stats` reports logical and physical bytes,
deduplication savings, toolchain generations and reclaimable entries, and
`mcpp cache dedup` shares bytes written before blobs existed (2026.12.27.1+).
The daily collection also links payload files of entries written before blobs
existed, examining only files with no second link; after the first pass the
check is one stat per file. A unit entry records its project root; one whose
project tree is gone and unused for a day is collected early. The size budget
counts physical bytes (a shared blob is attributed once across its entries) and
removing an entry is charged only the bytes it really releases; under budget
pressure the entries that would be evicted are compressed first, and eviction
runs only when compression is not enough (2026.12.27.1+). `mcpp cache list
--sort size|used|package|key --kind <kind>` sorts and filters entries and
`mcpp cache stats --top <n>` limits its largest-entry list.

With `[cache] compress = true` (off by default), package and unit payloads
unused for `compress_after_days` days (14 by default) are stored as zstd frames
beside their names (`<file>.mcpp.zst`) when no other entry shares their blob.
A shared blob is kept uncompressed while another entry still reads it. The
entry keeps a `.mcpp-compressed` marker; a probe, a unit-cache hit or a
`stage_file` expands the sidecar before reading it and links the restored file
back into the blob store, so a later entry holding the same bytes shares it
without `cache dedup`; `cache stats` reports the compressed entries. `mcpp cache compress [--older-than N] [--dry-run]`
performs the same compression without enabling it for later builds
(2026.12.27.1+).

A cache entry's files never change after they are written, and a file system
mounted `noatime` or `relatime` does not record reads, so mcpp states a use: it
sets the time of the entry's record file (`entry.json`, `std-module.json`) to
now when a build uses the entry, at most once in ten minutes, so a use costs one
`stat`. An entry's own payload is never rewritten in place: a rebuild unlinks the
old file before the compiler writes its replacement, because the old inode may
be a blob other entries read. A build that replays its graph without planning
does not reach the cache; each configuration directory names the entries it used
in `uses.list`, and the sweep after a build marks them used.

Before a missing bootstrap tool requires network access, initialization displays
bounded checks of the provider's configured resources. `self doctor` reports the
same checks as warnings; local errors keep their meaning. `--offline` skips the
checks and acquisition. Installed tools and cached packages remain usable.
A failed probe does not disable a source or block local reuse.

The locator is saved after local validation, before acquisition. An incomplete
offline or failed-network init returns 1 while retaining the chosen directory.
Rerunning `self init` continues there.

### Waiting for a lock (2026.12.4.1+)

Runs that share a home, or a project, take turns on what one of them writes: a
build directory, an install into the home, a standard library module, an index
refresh. A run that waits says so after 300 ms, naming what it waits for, the
lock file, the last recorded holder and whether that process is visible on this
machine; it repeats one line at 10 s, 30 s, 60 s and then each minute. A holder
that is not visible is not known to be gone: it may run in another process
namespace, a container, or on another machine that shares the home, and the
report names the command that lists the file's holders on this system.

A run waits as long as the holder holds, unless a limit is stated. The limit is
a duration (`30s`, `2m`, `1h`; `0` does not wait), taken from the first of:

| tier | statement |
|---|---|
| override | `--lock-wait <duration>`, `MCPP_LOCK_WAIT` |
| project | `[build] lock_wait` in `mcpp.toml` |
| machine | `[build] lock_wait` in `config.toml` |

The project's limit is the build's root's, as every configuration key is: in a
workspace, the selected member's. A workspace root without `[package]` states
none; its `[build]` acts on no package and is reported.

Past the limit the run is refused with `[lock-wait-exceeded]`, naming the
holder and where the limit was stated. The provider's own locks are bounded by
the same limit (`XLINGS_LOCK_TIMEOUT`). A lock file the system cannot lock -- a
directory without write permission, a read-only or lockless file system, no
descriptor left -- is refused at once with `[lock-unavailable]`, the system's
reason and a remedy: waiting would not end. A standard library module that is
complete is read without its lock. The contract is
[SPEC-011](specs/concurrency.md).

### After the machine stopped during a build (2026.12.26.1+)

A power cut or a crash of the system leaves the files written in the last
seconds empty under their names. A build states in its configuration's directory
the boot of the machine it runs in, and the next build tells the two ends apart:
a process that was ended wrote whole files, and its directory is continued; a
machine that stopped did not, and the directory is emptied and built again, which
one line says:

```
Replaced target/x86_64-linux-gnu/d1c5a2f07b3e4c68 (41.2 MiB): the machine stopped during its last build, and nothing compiled there is reused
```

Dependencies and unchanged units come back from the caches of the home. An entry
of a cache states the size of its files, and one whose files are missing or cut
short is made again. No `mcpp clean` is needed.

## 2. Refreshing an index

An index mcpp owns is fetched into a staging directory beside it, checked there
against the floor it declares (`index.toml` `min_mcpp`), and exchanged with the
copy in use only when this mcpp can read it. A refreshed index that needs a
newer mcpp leaves the previous copy in place and is reported once, after the
command's own output.

## 3. Reusing another home: upstreams

```toml
# ~/.mcpp/config.toml
[xlings]
upstream = ["~/.xlings"]
```

An upstream is a home whose payloads this home installs from **by link**: a
payload of the same identity — namespace, name, version and the recipe's
revision — that is complete there is published in this home's store as a
symbolic link (a junction on Windows). Nothing is downloaded and the upstream is
never written to. Removing the package here removes the link only. When the
upstream's payload disappears, the next install puts a payload of its own at the
same path, so what was built against that path keeps working; with `--offline`
that install cannot happen and the command fails.

| upstream | provides |
|---|---|
| an xlings home (`~/.xlings`, `/xlings`) | the provider's own packages (`xim`) |
| an mcpp home (another `~/.mcpp`, the system home) | its registry's `xim` packages, and the packages of mcpp's indices in its `xpkgs` |

mcpp's own packages are taken only from an mcpp home, never from an xlings home.

**Trust.** An upstream belongs to the current user or to the system (root; on
Windows also Administrators and SYSTEM), and when it is not the user's own the
user cannot write it. A home that fails this is refused when the configuration
is read: using another person's home means running programs that person can
replace. An upstream that does not exist, or is neither kind of home, is
reported as a degradation (no reuse this run).

**Where it is read.** `upstream` in the user's `config.toml`; when absent, the
system-level configuration (`/etc/mcpp/config.toml`; Windows
`%ProgramData%\mcpp\config.toml`); when absent too, none — the default, a
self-contained home.

**A home that already has copies.** `mcpp self store dedupe` lists the payloads
this home installed itself that an upstream has the same of;
`mcpp self store dedupe --apply` replaces each with a link, atomically.

## 4. A machine's system home

On a machine shared by several users an administrator maintains one home for
all of them:

```bash
sudo mcpp --system self init
sudo mcpp --system toolchain install gcc 16.1.0
```

| | |
|---|---|
| location | `[system] home` of the system configuration; else `/var/lib/mcpp` (macOS `/Library/Application Support/mcpp`, Windows `%ProgramData%\mcpp`) |
| written by | `mcpp --system` with one of `self init`, `self doctor`, `self store`, `toolchain install`, `toolchain remove`, `toolchain default`, `index update` |
| refused | `--system` with any other command (a build as root would write root's files into a user's project); `--system` without write access to the system home (the message names `sudo`) |
| written as | files readable by every user (umask 022) except lock files, which are their writer's alone, one writer at a time, the caller's `HOME` and `MCPP_HOME` ignored |
| marked by | `.mcpp-home` with `mode = "system"` |

Users read it without root. The system configuration names it as their
upstream, and may name a default toolchain:

```toml
# /etc/mcpp/config.toml
[xlings]
upstream = ["/var/lib/mcpp"]

[toolchain]
default = "gcc@16.1.0"
default_target = "x86_64-linux-gnu"
```

Each user keeps a home of their own: their index data, their build cache (never
shared between users) and links into the system home's payloads. An index of
the user's that resolves a newer version installs it into the user's home.

On Luban OS the system configuration names `/xlings` as well, so a payload the
machine already has exists on it once.

`config.toml` (the user's, then the system's) may also state a machine's
defaults for one target (2026.10.24.1+): its base and how its artifacts reach
the machine that runs them. A project's `mcpp.toml` outranks both, and
`MCPP_TARGET_<TRIPLE>_SYSROOT` / `_RUN_UNDER` override all three; a relative
`path` is relative to the `config.toml` that writes it.

```toml
# ~/.mcpp/config.toml
[target.x86_64-ios-sim]
run_under = ["remote-run", "macvm", "--"]   # only this machine reaches a Mac this way

[target.x86_64-linux-gnu]
sysroot = { path = "/opt/acme/sysroot" }    # the team's agreed path, on a machine without it in the repo
```

The table takes `sysroot`, `run_under` and the keys a machine states of a
[platform](35-platforms.md): `platform`, `layers`, `tools`, `carrier`, `link`,
`runner` and `runners`. Everything else about a target belongs to the project. See [20 — Toolchains](20-toolchains.md)
and [04 — mcpp.toml](04-mcpp-toml.md).

## 5. The provider

A home's provider is one of two, decided once, when the home is initialized
*(2026.12.20.1+)*:

| `[xlings] provider` | The provider's home | Its writer |
|---|---|---|
| `"builtin"` | `registry/` of the mcpp home, or the directory `[xlings] home` names | the xlings library mcpp links, in mcpp's own process |
| `"xlings"` | the home of this machine's xlings, `[xlings] home` | that xlings, asked through `xlings interface` |

At initialization mcpp looks for an xlings: the one of the home whose store holds
the running mcpp, else `xlings` on `PATH`, else the one of `~/.xlings`. It is
reused when its handshake (`xlings interface --version`) meets mcpp's
requirement table, it names the home it uses for the person (`xlings interface
env`), that home belongs to the person or to the system and nobody else can
write it, and the person can install into it. Otherwise the home uses the
builtin registry, and a note says once what was found and what it lacks
(`provider-not-adopted`). The decision is written into `config.toml`. A home
initialized before the key existed records `provider = "builtin"` and behaves as
before.

`MCPP_XLINGS_PROVIDER` and `MCPP_XLINGS_HOME` state the two keys for a run;
`mcpp self init --provider builtin|xlings [--xlings-home <path>]` changes them.
`--provider builtin` asks nothing of the machine's xlings, so it works whatever
state that home is in; toolchains are then downloaded once more, which naming
the earlier home as an upstream avoids (§3).

**The registry's entry** *(2026.12.20.1+)*. The builtin registry's entry is okrun,
at the version the built-in table pins (`[[default]] of = "okrun"`), installed
with the registry: every name an environment of the registry provides is a link
to okrun with a launch record beside it (`<name>.okrun`), which okrun reads when
it is started under that name. The registry holds no xlings program. A registry
an earlier mcpp made takes the entry on its first run: okrun is installed, the
names follow it, and `registry/bin/xlings` is removed. A change of the entry's
version, or an xlings library linked into mcpp newer than the one that last laid
out the names *(2026.12.22.1+; the record beside the registry states it)*, has
the names laid out again on the first run: a name that is a link to another
version of okrun the registry holds follows the entry. A run that changes
neither lays nothing out. A host for which okrun is
not published keeps a registry without an entry, said once (`provider/runner`):
its environments provide no program by name, and builds, which use payloads by
their paths, are unaffected. The release before this one (2026.12.13.2) shares
the home: it puts its own xlings program back and installs through it. An mcpp
before 2026.10.16.1 does not: it takes a payload without `.mcpp_ok` for an
interrupted install and installs through the xlings it ships, which answers from
the home's record and installs nothing, so the build fails with `xpkg payload
missing`; a payload without a top-level `bin`, `lib` or `include` is removed on
the way, and the next run of this release installs it again.

**Reuse.** Every run checks the recorded xlings: its entry `<home>/bin/xlings`,
its handshake against the requirement table (kept by the program's identity)
and its home. One that is not there is the error `provider-unavailable`, naming
which and the two ways out: update or reinstall xlings, or `mcpp self init
--provider builtin` (`MCPP_XLINGS_PROVIDER=builtin` for one run). mcpp does not
fall back by itself: that would move every payload without anyone deciding.

What mcpp installs for the machine goes into its scope, `<MCPP_HOME>/scope/`: a
generated `xlings.toml` declares mcpp's indexes, their data and payloads in the
mcpp home, and the scope's state is beside it. An install there selects no
version, since mcpp uses a payload by its path, so no command of the reused
home's environments changes. Into that home mcpp writes payloads and their
version records, through xlings, and its roots (`data/roots/mcpp/`). The
builtin registry is mcpp's own: what mcpp installs there is selected in its
default environment, whose programs the install hooks of later packages run.

The operations on the home itself are its xlings':

| | builtin | xlings |
|---|---|---|
| creating and upgrading the home | mcpp, through the library | xlings |
| the mirror | `mcpp self config --mirror` | the same command, after a confirmation: a prompt on a terminal, `-y` elsewhere *(mcpp 2026.12.22.2+)* |
| collecting the store | `mcpp cache gc` | `mcpp cache gc` names `xlings self clean` |
| `[xlings] upstream`, `[index.repos.<a provider index>]` | used | not used, said each run (`upstream-not-applicable`) |

The mirror of the machine's xlings belongs to every program that uses it. `mcpp self
config --mirror` therefore states that home, the present value and the new one, and asks
`[y/N]`; `-y` confirms in advance, and without a terminal the command is refused
(`provider-not-owned`) unless `-y` is given. A value that is in effect already changes
nothing. With mcpp's own registry the command asks nothing, and `-y` has no effect.

A failure of the reused xlings ends with what xlings said, `mcpp self doctor`,
and `mcpp self init --provider builtin`: an install it failed in its home is
`provider-home-problem`, a payload still incomplete after its install
`provider-payload-unusable`. `mcpp self env` shows the provider and the scope;
`mcpp self doctor` checks the program, the handshake, the home's trust and the
scope. A payload removed from that home is installed again by the next build
that needs it. The scope's state is derived: one that xlings cannot read
(xlings 2026.12.19.1+) is kept beside itself as `.xlings.json.unreadable` and
rebuilt as installs register their payloads again, without a download, and the
run says so once.

`[xlings] binary` and `MCPP_VENDORED_XLINGS` are deprecated and ignored
*(2026.12.20.1+)*: the registry is written by the library mcpp links
([51](51-supported-versions.md)).

A package the provider refuses on this machine (no artifact for it, a recipe
newer than the provider) fails its install with the provider's reason and is not
retried. What a package's install hooks say to the user is stated after the
install, as `note: <package>: <text> (its <hook> hook)`, at most eight lines a
package; the rest is in the hook's log, which the last line names.

With the builtin provider, `[xlings] home` moves the registry; it names a home
mcpp made. A home mcpp did not make (an `~/.xlings`) is refused there: reusing
its packages is what `provider = "xlings"` and `upstream` are for (§3).
A registry that already exists keeps the places of its indices as the home that
made it recorded them: a second home that names it reads those indices and
stores and records none of its own there (2026.11.10.1). A home whose
`registry` is a link to another home's borrows that registry the same way
(2026.11.13.1): it writes neither the places of the indices, nor the
upstreams, nor its `[index.repos]` tables' places into it.

## 6. Filesystems and long paths

A home may be on any filesystem. mcpp measures what the one holding its home
can do — an atomic rename that refuses an existing name, an atomic exchange,
hard links, symbolic links — and publishes by what it measured.
`mcpp self doctor` shows the answer, and whether reuse from an upstream is
possible there (it needs symbolic links).

On Windows a path is limited to 260 characters unless the system enables long
paths (`LongPathsEnabled` = 1). `mcpp.exe` declares itself long-path aware. When
long paths are off and `MCPP_HOME` is long enough that a toolchain's deepest
file would pass the limit, mcpp reports a degradation naming the two remedies:
enable long paths, or use a shorter `MCPP_HOME`. mcpp does not change the
setting; `mcpp self doctor` reports it.

A program's own manifest states whether it is long-path aware:
`windows_long_paths` ([04](04-mcpp-toml.md)).

## 7. Updating mcpp (2026.12.20.1+)

A newer mcpp is installed through xlings. `mcpp self update` runs
`xlings update mcpp -y` with the xlings of the home whose store holds the running
mcpp (`<home>/data/xpkgs/xim-x-mcpp/<version>/`): that home's
`subos/current/bin/xlings`, then its `bin/xlings`, else `xlings` on `PATH`. The
command runs in that home, with `XLINGS_HOME` naming it and outside any project
of xlings, and exits with the status of xlings. An xlings before 2026.12.23.1
keeps a package at the version its home declares; `mcpp self update` runs
`xlings self update` first there *(2026.12.24.1+)*. `--format json` writes the
`mcpp.self.update` envelope ([50](50-machine-output.md)).

| The running mcpp | `mcpp self update` |
|---|---|
| installed by xlings | runs `xlings update mcpp -y` |
| installed by xlings, no xlings found | refused (`self-update-no-xlings`): the message gives the host's xlings installer and `xlings install mcpp` |
| installed by another channel: Homebrew, Nix, PyPI, a system package (a distribution's or the AUR's), the release bundle's install script, a development build | refused (`self-update-other-channel`): the message names the channel, which updates that copy, and the steps to an mcpp xlings installs |

| Host | xlings installer |
|---|---|
| Linux, macOS | `curl -fsSL https://raw.githubusercontent.com/openxlings/xlings/main/tools/other/quick_install.sh \| bash` |
| Windows | `irm https://raw.githubusercontent.com/openxlings/xlings/main/tools/other/quick_install.ps1 \| iex` |

A diagnostic that asks for a newer mcpp names `mcpp self update`: an index that
requires a newer mcpp (`E0006`), a `build.mcpp` directive or protocol this mcpp
does not know, and a bundle of a newer format.

**The notice of a newer release.** At the end of a command that refreshed the
package index (`mcpp index update`, the first initialization of a home, a
resolution that refreshed), mcpp reads the newest `mcpp` the provider's index
offers the host. When that release is newer than the running mcpp, one line is
written to standard error:

```
tip: mcpp 2026.12.22.1 is available (this is mcpp 2026.12.20.1); `mcpp self update` installs it
```

The line is written only when standard error is a terminal, no machine-readable
output was asked for (`--format json`, `--message-format json`), `--quiet` is
absent and `CI` is empty; when the running mcpp was installed by xlings and no
project of xlings whose declaration names mcpp chose it (`XLINGS_PROJECT_DIR`);
and when that release was not told in the last seven days (a release newer than
the last one told is told at once). The release told and its time are kept in
`$MCPP_HOME/state/notices.json`. The notice makes no network access of its own.
`[notices] update = false` in `config.toml` (`mcpp self config --update-notice
false`) turns it off; `MCPP_UPDATE_NOTICE=0` or `1` decides for one run.

## Current limitations

The home locator follows one hop only. It does not migrate or remove old data, and nested original/target directories are refused. The Windows drive picker is limited to a first explicit terminal initialization; a custom path uses `--home`. Network probes diagnose a resource at that moment and cannot guarantee a later download.

Failure categories depend on the transport details available to the provider. Some TLS handshake failures appear as `connect`; that status does not prove that TCP itself was refused.

Status queries require the provider's `read_only_queries` feature. A custom older provider without it is skipped with a diagnostic warning; local checks continue without installing a replacement. The binary handshake runs in an isolated temporary home.
