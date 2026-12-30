# 09 — Commands by Scenario

**Reader:** someone who knows the nouns and wants the verb.

**The question this chapter answers:** which command does the thing at hand —
reclaiming disk, explaining a resolution, validating a descriptor, diagnosing an
environment.

**Not here:** what each command means in depth. A scenario names the command and
links to the chapter that owns it. Before: [08 — Testing](08-testing.md).

The command reference is `mcpp --help`, and each subcommand carries its own
`--help` (`mcpp help <command>` is the same); `mcpp --agent-skill-doc` and
`mcpp <command> --agent-skill-doc` print the usage sheets the binary carries
([52](52-driving-mcpp-from-a-program.md)). This chapter answers a different question: which command applies to a
situation that has already arisen — a build directory that keeps growing, a
resolution nobody expected, a descriptor about to be published, an index that
may be stale. The commands collected here are the ones whose name does not
announce the situation they belong to.

Related documents: [01 — Getting Started](01-getting-started.md) for the
everyday build/test loop, [20 — Toolchain Management](20-toolchains.md),
[11 — Publishing a Library](11-publishing-a-library.md),
[50 — Machine-Readable Output](50-machine-output.md).

Every output below was produced by the version of mcpp this chapter ships with.

## Where a build leaves its files (2026.12.29.1+)

| path | holds | changes with |
|---|---|---|
| `target/<target>/<profile>/bin/` | the products: programs and libraries, with the files the build puts beside them; a workspace member's are in `bin/<member>/` | the target and the profile asked for, and nothing else |
| `target/.build/<key>/` | the engine's own: objects, module interfaces, the graph, records; one directory for each configuration | toolchain, flags, features, versions |
| `target/dist/` | what `mcpp pack` makes | the package |

```
$ mcpp build --release
    Finished release [optimized] in 1.42s → target/x86_64-linux-gnu/release/bin/hello
```

The first path is the one to write in a script, a debugger's configuration or a
CI step: a change of compiler, of a flag or of mcpp itself does not move it, and it
always holds the last build of that target and profile. The target is written for
a build for this machine too. The files are placed once a build has succeeded, so
a build that fails leaves the previous ones; a product no target makes any more is
removed. `mcpp run` starts the same program, and the machine-readable records state
the path (`productPath`, [50](50-machine-output.md)). A script written for an
earlier mcpp, `target/*/*/bin/hello`, finds it as before, and now finds one file
for each profile rather than one for each configuration ever built.

`target/.build/` is not an interface: its names and layout may change with any
release. What an editor or a tool needs from it, the compile database among them,
is in the record of the last build (`target/.last-result.json`).

A project that wants its products elsewhere states it in one line of its build
program ([30](30-build-mcpp.md), `place_products`); the directories of Cargo and of
xmake are plugins, `mcpp.plugins` with the feature `layout-cargo` or `layout-xmake`.

The first build after an upgrade from an earlier mcpp moves the directories it
finds beside the target's name into `target/.build/` and runs each step of the
graph once; units whose inputs did not change come from the build cache.

## Reclaiming disk without forcing a rebuild

Two stores grow, they grow for different reasons, and one command each empties
them. Confusing them costs a full rebuild.

| Store | Scope | Growth trigger | Emptied by |
|---|---|---|---|
| `target/.build/<key>/`, `target/.build-mcpp/{out,host}/` | one project | a configuration fingerprint changes and opens a new directory; a build program's outputs and the build programs are kept per configuration | `mcpp clean`, `mcpp clean --stale` |
| the build cache (`mcpp cache dir`) | the whole machine | any project compiles a dependency or a `std` module, or builds a host tool, or compiles the `mcpp` module its build program imports | collected after a build when unused for `[cache] unused_days`; `mcpp cache gc`, `mcpp cache prune`, `mcpp cache clean` |
| the work directories of plans (`<home>/cache/{build-database,pack-formats,publish-plan}/`) | the whole machine, one per project | `mcpp emit build-database`, `mcpp pack --list-formats` or `mcpp publish` plans a project | collected with the build cache's entries, by last use; `mcpp cache clean --all` |

`mcpp clean` removes `target/` entirely, with the products placed elsewhere in the
project, and the next build recompiles everything. `mcpp clean --keep-latest`
keeps of each target and profile the configuration its last build used and
removes the others (2026.12.29.1+); `[build] reproducibility = "relaxed"` does so
after every build ([04](04-mcpp-toml.md)). `mcpp clean --stale` removes only the fingerprint directories that
no recorded build still uses, so the configurations in use survive. Each
configuration directory names in `uses.list` the generated-source directories
(`.build-mcpp/out/<hash>`) and build-program groups (`.build-mcpp/host/<group>`)
it uses; `--stale` also removes those no kept configuration names
(2026.10.31.3+). A configuration's new fingerprint takes over the directory of
its lineage instead of opening another (docs/04 §2.9), and after a build or a
test run, at most once a day, `--stale` runs by itself with the window `[build]
keep_days` (config.toml; default 3 days). Within a configuration that is
kept, `--stale` removes the plans of selections (`plans/<key>/`, docs/07 §5.5)
no recorded build names and no build has used within the window, and each
package instance (`obj/<package>/<digest>/` and its BMIs) no plan uses and no
build has used within the window. A plan's `uses.list` states what it uses: its
instances, the generated sources and build programs above and its entries of the
build cache, which no longer count as used once the plan is gone; the time of
the file is the plan's last use, and a build that runs the graph without
planning renews it (2026.12.29.1+; before, a plan stayed as long as its
configuration, and of the instances those of the plan that wrote the graph last
were kept whatever the window). A configuration another build holds is left as
it is. `mcpp clean --report` gives the size of each configuration's objects,
BMIs and products, of each package instance and plan with the days since a
build used it, and of each `.build-mcpp` area, and removes nothing:

```
$ mcpp clean --stale --dry-run
   would remove target/.build/0123456789abcdef   0.0 B
✓  Would remove 1 stale directory   0.0 B
```

"In use" means recorded in `target/.build_cache`, which `mcpp build` writes and
the fast paths read. Three consequences follow from that definition:

- A directory no record names is not deleted merely for that. `mcpp test`
  builds through a path that writes no record, and so does a `--no-cache`
  build. An unrecorded directory written within `--older-than` is kept; older
  than that it goes, and the cost of being wrong is one rebuild of a
  configuration nothing has touched since. The default window is `[build]
  keep_days` of `config.toml` (3 days), the window the sweep after a build
  uses, so the two agree on what is recent (2026.11). When it kept a
  directory, the summary says how many and within what window.
- With no record at all the command refuses rather than guess. One
  `mcpp build` establishes what is current.
- Directories under `target/` that are not fingerprint directories — `dist/`
  from `mcpp pack`, among others — are never visited.

`--dry-run` lists and deletes nothing. `--stale`, `--dry-run` and
`--older-than` each select this mode: `mcpp clean --older-than 3d` is a scoped
request and is not read as a full wipe. `--older-than 0` keeps no unrecorded
directory; a negative duration is refused.

The build cache is machine-wide, so a project-local command must not empty it —
`--stale` and `--bmi-cache` are refused together. `mcpp cache list` shows what
occupies it. The rows carry no order, and a `0.0 B  (incomplete)` row is an
entry an interrupted build left behind:

```
$ mcpp cache list
key               kind      size  last used  package
8a150ad49d666f94  std   29.6 MiB     6d ago  std gcc@16.1.0 c++23 libstdc++
9234eed9ef786c13  std      0.0 B     2d ago  std  incomplete
```

`mcpp cache gc` collects now what a build collects by itself, by the limits of
config.toml (`[cache] unused_days` and `max_size`,
[25](25-home-indices-and-store.md)), or by
`--max-size`, `--older-than` or both (2026.12.29.1+; before, one of the two was
required). By size the entries used least recently go first. A `std` BMI is
shared by every project on the machine and is excluded from it: rebuilding one
trades a lot of time for a little disk. `mcpp cache clean --std` is the explicit
way to remove it. `mcpp cache stats` states what the cache holds by kind and what
it occupies, and `mcpp cache info <name or key>` one entry of any kind: what it
was keyed by, what it shares with others, and when it is collected. `gc` then asks the newest
`okrun` among the host tools it built to reclaim the runner's own cache (`okrun
cache gc`): an ok image's prepared copies and snapshots for another boot
(openkal-image 0.4, 2026.11.3.1+).

After a successful build, at most every three hours, every entry -- package, host tool
or `std` -- that no build has used for `[cache] unused_days` days (config.toml;
default 30, `0` turns it off) is removed, and then, while the cache occupies more
than `[cache] max_size` (default 50 GiB, `0` turns it off; 2026.12.29.1+), the
entries used least recently. A hit marks an entry used. A `path`
host tool's or `path` dependency's entry records the trees that use it, one
file per tree in the entry's `users/` (2026.11.27.1+). When a tree changes, the
build that writes or hits the entry of its new content withdraws the tree from
the entries of the same package under the previous digests, and removes an
entry left with no user; an entry another tree still uses is kept (host tools
2026.10.31.3+, dependencies and the content digest 2026.11.19.1+, the users
2026.11.27.1+). The `source` record an earlier mcpp wrote is read as the first
user and is not rewritten, so an earlier mcpp sharing the home removes none of
the new entries. A tree whose checkout is deleted is never withdrawn; its
entries go by last use. Before a build, mcpp warns when the file system it writes to
has less free space than the larger of 2 GiB and 1.25 times what the
configuration's last build wrote (recorded in `<output>/.mcpp-written`); the
warning states both (2026.11.8.1+). `mcpp cache prune` and `mcpp cache gc
--older-than` collect `std` module entries by age as well; `gc --max-size`
budgets packages and host tools, not `std` modules (2026.11.8.1+).

**The store's payloads (2026.11.23.1+).** A build holds each payload of mcpp's
package store that its graph names -- the toolchain, its base and companions,
the packages and tools it wires -- as a **root**: a link
`registry/data/roots/mcpp/<store-name>@<version>` to the payload, renewed by
every build of that graph, so that its time is the payload's last use. `mcpp
toolchain install` holds the toolchain it installs. A home from before has a
root made for every payload it holds, once. After the cache, `mcpp cache gc`
asks the package provider to collect the store (`xlings self clean`): a payload
nothing references -- no environment, no link of one, no dependency of a kept
payload, no root -- is removed. With `--older-than`, the roots no build used
for that long are released first. A link that an interrupted build left beside
the roots is released after an hour (2026.12.26.1+). `--dry-run` says what would
be collected and removes nothing.

```bash
mcpp cache gc --older-than 60d --dry-run   # what would go, cache and store
mcpp cache gc --older-than 60d
```

`mcpp emit build-database`, `mcpp pack --list-formats` and `mcpp publish`'s
check of a library's pins plan a project without writing into it, each in a work directory of the home, one
per project: `<home>/cache/build-database/`, `cache/pack-formats/` and
`cache/publish-plan/`. A plan records its use in the directory's `.mcpp-plan`,
whose one line is the project root. `mcpp cache list` shows each directory as
an entry of kind `work`, named by the command and that project; the
collection after a build, `mcpp cache prune`, `mcpp cache gc --older-than` and
`gc --max-size` collect it by last use, as they collect a package entry.
`mcpp cache clean --all` removes every entry of the cache, these and the
outputs of build programs, the units and the patched variants included; the
flags `--deps`, `--std` and `--tools` each remove one kind and leave them. A
directory written before the record is dated by its own time. Removing one costs the
next plan of that project nothing but writing it again (mcpp#969).

## Finding a package, and reading one

`mcpp search <word>` lists the packages whose name or description holds the
word, one line each -- the name to copy, the newest version, the description --
in two sections *(2026.12.6.1+)*: libraries, which `mcpp add` writes to a
dependency table and code imports, and tools and runtimes, which `mcpp add`
writes to `[xlings.workspace]` ([23](23-the-project-environment.md)):

```
$ mcpp search imgui
   Libraries (4)
   mcpplibs.imgui        1.93.0  C++23 module package for Dear ImGui core and GLFW/OpenGL3 backends
   compat.imgui          1.93.0  Dear ImGui immediate-mode GUI library core sources
   mcpplibs.mwrap.imgui  1.93.0  imgui-m upstream-preserving C++23 module wrapper
   ocornut.imgui         1.93.0  Dear ImGui 1.92.8 core and GLFW/OpenGL3 backend modules for mcpp (import imgui.core;)
tip: `mcpp info <name>` shows a package; `mcpp add <name>` adds it
```

Within a section, the name that is the word comes first, then names that begin
with it, hold it, and description matches. `--all-versions` adds every version
the package publishes, merged across its descriptor's per-OS tables; an alias
such as `latest` is not a version. A search reads the local index when it cannot
refresh a stale one, and says how old it is.

`mcpp info <name>[@<version>]` shows one package as a card: its versions and
systems, license and repository, index, and the `mcpp add` line; for a library
also its kind, features, dependencies and, once the payload is in the home, the
modules its sources declare and its sheet (2026.12.4.1+; graded by what the home
holds 2026.12.6.1+). Nothing is fetched by default; the last line says what
`--fetch` adds, and `--fetch` downloads that one package, no dependency and no
build. Inside a project the version shown is the one `mcpp.lock` holds.
`mcpp info <name> --agent-skill-doc` prints the usage its author wrote for an
agent ([04](04-mcpp-toml.md) `agent_skill_doc`), fetching the payload when the
home does not hold it.

`mcpp add` carries the same information when a name does not resolve. The
suggestion names the namespace to write and the versions behind it:

```
  a package with this name exists under another namespace:
    compat.eui-neo (0.5.6, 0.5.5, 0.5.3)
```

This scan runs only after a lookup has already failed, and its result reaches
error text and search output only. A bare name never resolves across namespaces
on the strength of it.

## Another toolchain for one invocation

`mcpp build`, `mcpp run`, `mcpp test` and `mcpp pack` take `--toolchain <spec>`,
which selects the compiler for that invocation and writes nothing:

```bash
mcpp test --toolchain llvm@23.1.3
mcpp run --toolchain gcc@16.1.0
mcpp pack --toolchain llvm@23.1.3 --pkg-format dir
```

For that invocation the option takes the place of `[toolchain] default` in
`mcpp.toml`, at the rank [20 — Toolchain Management](20-toolchains.md) gives
`MCPP_TOOLCHAIN`. Each toolchain builds into its own output directory, and a
recorded build is replayed only for the toolchain request that recorded it.

A recorded build is replayed only by the engine that recorded it. The record
names the engine by version and by the path of its executable, because the
build graph names that executable and starts it. After an upgrade, or once the
executable has moved or been removed, the next `mcpp build` plans the graph
again and writes the record anew; nothing under `target/` needs to be deleted
by hand.

`--platform <spec>` and `--host-platform <spec>` select the target's platform
and the build programs' platform for one invocation in the same way
(2026.10.27.1+, [35](35-platforms.md)); `--platform none` builds with the
target's conventions alone, and `mcpp self env --target <triple>` reports the
configuration a build would use.

## Explaining a resolution

`mcpp why` reports what a build would resolve, and builds nothing:

```
$ mcpp why toolchain
toolchain: gcc 16.1.0 (x86_64-linux-gnu)
  abi(libc)=glibc  cxxstdlib=libstdc++  arch=x86_64  os=linux  triple=x86_64-linux-gnu
  source: pinned · [toolchain]
  reason: [toolchain] in mcpp.toml
```

`mcpp why sources` reports where each tool a build uses came from
(2026.10.1.3+): the toolchain, every payload, and every tool a plugin runs, with
what was consulted for it. `mcpp why tool <name>` and
`mcpp why payload <ns:name>` narrow it to one:

```
$ mcpp why payload cmake
sources:
  payload:xim:cmake  /usr/bin/cmake
      custom · mcpp.toml:22  for mcpp:plugins
      considered: payload xim:cmake@>=3.31 (not installed: overridden)
```

`mcpp why sysroot` reports the target base (2026.10.24.1+): what was stated
and where, what was measured there, what an artifact loads, and the execution
host's wrapper when there is one:

```
$ mcpp why sysroot
sysroot: path:/work/app/third_party/sysroot
  address=gnu-sysroot  runtime=binding  root=/work/app/third_party/sysroot
  c-abi=glibc 2.31
  loader=/work/app/third_party/sysroot/lib64/ld-linux-x86-64.so.2
  runtime dir /work/app/third_party/sysroot/lib64
  identity=3d9bbfa57f6acda6
  source: custom · mcpp.toml:12
```

`mcpp why deps` lists the resolved dependency graph before the lines of
`mcpp.lock` (2026.9.14.2+): every package, the key and the table each request
was written with, and a library's link form with the reason for it. A `path`
dependency, which the lock does not record, is listed too:

```
$ mcpp why deps
dependency graph:
  mcpplibs.app@0.1.0  (root)  path+/work/app
  huxdemo.fw@0.1.0  path+/work/fw
      requested by mcpplibs.app@0.1.0 as 'huxdemo.fw' in [dependencies]
      requested by huxdemo.comp@0.1.0 as 'fw' in [dependencies]
      linked static (default)
      instances: target
      root: /work/fw
```

`root` is the package's root as the build reads it, a patched dependency's
being its variant's (2026.11.9.1+; docs/05). `instances` states whether the package is compiled for the target, for the
build programs, or for both (2026.10.11.1+). `mcpp why build-programs` lists the
build programs' graphs: each program, the libraries it uses, the identity it
was compiled from and its binary. `mcpp why compat` lists every use of a
deprecated reading with the release that removes it (51 — Supported Versions).
`mcpp why features` lists each package with the features it declares and those
the build activates (2026.11.21.1+; docs/06).

The same graph is recorded under `graph` in
`target/.build/<key>/resolution.json`, one entry per package with the root
first: `package` (canonical identity, namespace, name, version, source),
`root`, `requested_by` (`requester`, `key`, `table`), `manifest_dir` (the
package's root), `features` (those the build activates) and `feature_list`
(those the package declares, 2026.11.21.1+), and, for a library, `link`
(`form`, `reason`).

`mcpp why target` lists a request's candidates in order (docs/21), `mcpp why
flags [<unit>]` each word of a unit's command line with the layer that gave it,
and `mcpp why platform` the rows a platform defines and the identities it
serves (docs/35); the last two, and `features`, are not part of the report
without a topic (2026.11.9.1+).

The topic is `toolchain`, `runtime`, `deps` or `runners`, and all four report
when none is named. `--target` and `--toolchain` turn the report into a query
about a pair the current directory does not use, which is how a target matrix
asks one cell at a time.

A code expands through `mcpp explain` (also `mcpp self explain`): an `E` code,
the `MCPP_*` code of a JSON diagnostic, or the reason token a refusal ends with
in brackets. The answer states what the code means and what to do; a code it
does not hold is answered with the closest codes it holds (2026.12.4.1+):

```
$ mcpp explain layer-cycle
layer-cycle: the packages that supply the layers require one another in a circle (...)

Remove one of the requires edges the message names.
```

## Index freshness and offline builds

`mcpp index status` answers whether the local index copies are current without
touching the network:

```
$ mcpp index status
index     state  refreshed  revision  path
xim       fresh  28s ago    1f4b39d0  /home/user/.mcpp/registry/data/xim-pkgindex
mcpplibs  fresh  28s ago    d4b36d71  /home/user/.mcpp/registry/data/mcpplibs
tip: `mcpp index update` refreshes them
```

`mcpp index update` refreshes them. A package published minutes ago and still
absent after a refresh is a propagation question, not a naming one — indices
reach clients as artifacts rather than git clones.

An index can require a newer mcpp than the one running (`index.toml`
`min_mcpp`). That is not an error of the run (2026.9.28.1+). A refresh that
brings in such an index keeps the previous copy, and the run ends with one line:

```
tip: the refreshed package index `mcpplibs` requires a newer mcpp; this run used the previous index. It requires mcpp >= 2026.10.1.1; this is mcpp 2026.9.28.1. Upgrade: mcpp self update
```

A run that did not refresh an index says nothing about it. A run that fails
because a package is served only by such an index names E0006 in the message
that stops it. `mcpp self doctor` lists every index whose floor the running mcpp
does not meet. Earlier versions printed the E0006 text as `error:` at the start
of any run that read such an index, including runs that then succeeded.

`--offline` (or `MCPP_OFFLINE=1`, or `[build] offline = true` in `mcpp.toml` or
`config.toml`) forbids the network and fails rather than fetch; a payload the
home lacks comes from a named archive directory, if any. `mcpp fetch` puts
what a build needs in the home beforehand, `mcpp fetch --to <dir>` writes it
into a directory and `mcpp fetch --from <dir>` takes that directory into
another machine's home (2026.11.21.1+; 05 — Dependencies, "Offline builds and
mcpp fetch"). `--locked` fails when resolution differs from
`mcpp.lock` instead of rewriting it, which is the shape a CI job wants.
`mcpp index pin <name> [<rev>]` records a commit for a custom index in
`mcpp.toml`, the one in use when none is given *(2026.12.22.3+)*;
`mcpp index unpin` removes it. Both edit an `[indices]` entry
written on one line, and refuse one whose inline table spans several lines.

## Download progress

Every acquisition is reported by one renderer (2026.9.28.1+):

- a toolchain or payload install;
- a library package from an index;
- an `[xlings]` payload;
- an index refresh;
- the clone of a `git` dependency;
- the sandbox's first-run tools.

On a terminal each item is a bar drawn in place. When standard error is not a
terminal, as in a CI log or when it is redirected, each item prints one line
when it starts, with its size when known, and one line when it finishes, with
its duration. That output carries no carriage return and no erase sequence.
`--quiet` prints neither. The bars are narration, and narration is written to
standard error (see "Output streams" below).

An index refresh is reported step by step when the xlings that mcpp drives
emits progress events for it (xlings 2026.9.28.1+). With an older xlings it
shows its status line and finishes silently, as before.

## How a command answers

A command that builds -- `build`, `run`, `test`, `pack`, `publish`, `emit` and
`fetch` -- narrates its work, as the next section describes. Every other command
answers (2026.12.31.1+): what it did behind a mark, tables, labels with their
values, and a problem with the commands that follow from it. On a terminal:

```
 ⠢⠊ Added mcpplibs.cmdline@0.8.0 to [dependencies]
 ⠕  mcpp info mcpplibs.cmdline --agent-skill-doc   prints its usage
```

- One blank line stands between two blocks, and around an answer of more than one
  line. What is waited on is one row below the output, which the next block
  replaces.
- A row is broken at the width of the window and nowhere else. A column that does
  not fit moves to a line of its own in every row alike; a command or a version is
  never broken.
- The marks are drawn with dots. A terminal whose locale is not UTF-8, the Linux
  console and the console window of Windows get ASCII.
- A pipe, a file, a CI log and an agent get the same data as plain text, without
  blank lines and never broken: `✓` marks what is done, `✗` what failed and `▸`
  the one in use or the next command; a problem is said as `error:`, `warning:`
  or `note:` with its `help:` lines, as in a build. A program reads `--format json` ([50](50-machine-output.md)).

## What a build prints

A build names each package when it does work, and one status row states the
build while it runs (2026.9.30.1+):

```console
$ mcpp build
   Workspace building member 'xlings'
  build.mcpp mcpplibs.xpkg v0.0.59        ran 0.64s
      Cached compat.ftxui v6.1.9 (73 units)
      Cached mcpplibs.cmdline v0.0.2 (3 units)
   Compiling cancellation v0.1.0 (modules/cancellation)
   Compiling platform v0.1.0 (modules/platform)
   Compiling mcpplibs.xpkg v0.0.59
   Compiling xlings v2026.9.29.1 (.)

    Finished dev [unoptimized + debuginfo] in 1m08s · plan 16.90s · programs 0.98s · build 50.99s
```

- A package's line is written when the first of its steps finishes (a
  dependency scan does not count), or when its first `check` or `prepare`
  action starts, and it does not change. `Cached` names a dependency whose
  units the global build cache supplied, with their number. A package with
  nothing to do has no line.
- A package inside the project (the root, a workspace member, a path
  dependency under the project root) is named by its short name, version and
  directory. Any other package is named by its identity: an index package by
  its namespace and name, followed by `(index <name>)` when an index the
  project declares serves it; a git dependency with its reference; a path
  outside the project with its relative directory. On a terminal the name's
  colour states the source: the official index cyan, another index magenta,
  a git repository blue, and the project's own packages the default colour.
- A build program has a line when it runs or fails, with its time. A program
  whose result is reused has one under `--verbose`.
- A failed step is reported when it fails: `error: build failed in
  <package>`, then its diagnostics, while ninja waits for the steps still
  running.
- `Finished` states the profile and the whole command's time, whether the
  build had work to do or not, and after ` → ` where the products are: the file
  of one, the directory and the count of several (2026.12.29.1+). A command of a minute or more also states how
  the time was spent, and names the step that took at least a quarter of the
  build when there is one: a compile by its source file, relative to its
  package, and an action by its label.

On a terminal one status row is drawn below the output and updated in place:

```
   Compiling platform v0.1.0 (modules/platform)
    Building ⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⢾⡷⠀⠰⣿⠆⠄⠄⠄⠄⠄⠄⠄⠄ 612/707 · 0:35 · gpp.gui: CMAKE ElaWidgetTools 6:10
```

- The phase (`Planning`, `Running` for the build programs, `Scanning` for the
  dependency scans, `Building`, `Stopping` after a failure, `Checking`) is
  aligned with the verbs above it. Five seconds into `Stopping`, each step
  still running is written once, with its process, so a wait that does not end
  names what to look at *(2026.12.20.1+)*.
- Beside it, a screen of 24 braille cells plays one of four animations,
  chosen per command: a chomper whose position is the progress, a snake that
  eats a food in the colour of each package that starts, Tetris on its side
  whose stack is the progress, and an emitter whose ions build the progress
  bar. An animation moves slowly while mcpp works and faster as steps finish,
  and it stands still while the build waits.
- Then come the steps finished and planned, and the time since the command
  started. When no step is left to start, `last N running` follows. The
  steps of `Building` are the work of the build: its compiles, links,
  archives and actions (2026.9.30.2+). Placing what the global cache serves is
  reported by the `Cached` lines and not counted, and the dependency scans run
  first, as `Scanning` with a count of their own; a scan that waits for a
  package's `prepare` or `check` action runs with the build and is counted
  there.
- Last comes the longest-running `check` or `prepare` action. ninja reports
  every other step only when it finishes.
- The row is drawn on standard error, and is first drawn half a second into the
  command. Every change leaves in one write that overwrites the row in place,
  so the row never flickers.

`MCPP_PROGRESS` chooses the screen:

- `random`, the default;
- an animation: `chomp`, `snake`, `stack` or `ions`;
- `plain`: the row without the screen;
- `off`: no live row, only the lines of a log.

The screen needs a terminal that draws braille: a UTF-8 locale, or Windows
Terminal. Elsewhere the row is plain. When standard error is not a terminal (a
CI log, a redirection), only final lines are written, and the status row is
written when the output has been silent for a minute. `TERM=dumb` selects that
form on a terminal too.

`--play-game` plays a game on the screen while the build runs. It is accepted
by `build`, `run` and `test`, and `--play-game=NAME` names the game;
otherwise one is chosen:

- `snake`: the arrows steer;
- `stack`: up and down move the piece, left drops it, right or space turns
  it, and a filled column clears;
- `runner`: space or up jumps.

```console
$ mcpp build --play-game=snake
    Building ⠀⠀⠀⢲⠈⠀⠀⠀⠀⠀⠠⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀ 3/7 · 0:12 · snake 4
...
    Finished dev [unoptimized + debuginfo] in 41.20s
      Played snake · best 9
```

The game runs at its own speed; the counts beside it state the build. Keys
are read without echo, and Ctrl-C still stops the build. The terminal's mode
is restored when the build ends or is interrupted; a process killed outright
cannot restore it, and `stty sane` does. The game needs standard input and
standard error (where the screen is drawn) on a terminal, with mcpp in its
foreground (not a background job); otherwise one line says why, and the build
proceeds.

`--verbose` names every package: `Fresh` for those with nothing to do, and
`Compiled` with the steps and span of each that did work. It also states each
build program's compile and run times, and prints every step as ninja reports
it (`[f/t] <command>` and its output). It applies to every build a command
runs: `build`, `run`, `test` and `pack` alike. A build program's own inner build
prints its steps only when `MCPP_TOOL_BUILD_VERBOSE` is set. `--quiet` prints
none of this. Machine output (`--message-format json`) is unchanged.

## Output streams

Every command writes its **narration** to standard error and its **result** to
standard output (mcpp 2026.9.30.2 and earlier wrote the narration to standard
output). The narration is what says what the command is doing: the status lines
that begin with a verb, the progress bars, the status row, `Finished`, and the
blank line after `Running`. The result is what the command was asked to
produce:

- under `mcpp run`, what the program prints, and nothing else;
- a document or a listing: `mcpp run --list-runners`, `mcpp toolchain list`,
  `mcpp cache list`, `mcpp search`, `mcpp test --list`, `mcpp emit`;
- for `mcpp test`, the report: each test's verdict, the output of a test that
  failed, the `test result` line, and for `--workspace` the `workspace result`
  line.

```console
$ mcpp run -q 2>/dev/null > out.txt        # out.txt holds the program's output, byte for byte
$ mcpp build >/dev/null                    # the steps and Finished are still shown
$ mcpp build 2>&1 | tee build.log          # record the steps: both streams on one pipe
```

- `mcpp build | tee build.log` no longer records the steps, which are on
  standard error; write `mcpp build 2>&1 | tee build.log`. A CI log captures
  both streams and is unaffected.
- `--quiet` suppresses the narration. Warnings, errors and compiler
  diagnostics are written to standard error as before, and `--quiet` leaves
  them.
- Both streams keep the order of the writes on one pipe, and on a terminal.
- On a terminal the status row is drawn on standard error. `mcpp build | less`
  (standard output a pipe) draws it; `mcpp build 2>log` (standard error a file)
  does not.
- Machine output (`--message-format json`, `--format json`) is unchanged:
  standard output carries the document alone
  ([50 — Machine-Readable Output](50-machine-output.md)).

### The exit status of `mcpp run`

`mcpp run` exits with the program's own status, passed through unchanged. A
`run` whose planning or build failed did not start the program, and exits
**101**, which is the status a failed `cargo run` build has:

```console
$ mcpp run            # a compile error
error: build failed in app v0.1.0 (.)
$ echo $?
101
$ mcpp run -- 1       # a program that returns 1
$ echo $?
1
```

A program that could not be started keeps the status of the refusal (`127`
not found, `126` not executable, `125` otherwise), and `mcpp build`, `mcpp
test` and `mcpp pack` keep their statuses. A program, or a runner
(`--runner`, `[target.<triple>].runner`), that itself returns 101 reads as a
failed build; [50 — Machine-Readable Output](50-machine-output.md) §6 gives the
bands.

### The files of one run (`--file`, 2026.11.17.1+)

`--file FROM[=TO]` (repeatable) copies FROM, a file or a directory relative to
where `mcpp run` is started, into the run's working directory as TO, which is
FROM's name when omitted; it is dirun's `--file HOST=GUEST`. With it, the
program runs in a directory of the build tree, `run/<id>/`, removed after the
program ends, so a relative path after `--` names a file there, not in the
directory `mcpp run` was started from; `-v` writes the directory's path. A
runner receives the files with the program's runtime files
(`MCPP_RUN_CLOSURE`'s `run_files`, `MCPP_RUNTIME_FILES`), and one whose program
has a file system of its own delivers them beside the program:

```sh
mcpp run --target x86_64-uefi --file tests/t.bat=TEST.BAT -- /c TEST.BAT
```

With `--file`, `mcpp` waits for the program in order to remove the directory,
rather than being replaced by it.

### The program and the terminal *(2026.10.5.1+)*

The program `mcpp run` starts owns the terminal as it would if the shell had
started it: it reads the terminal's input, and Ctrl-C, Ctrl-\ and Ctrl-Z reach
the program, which decides what they mean. The same holds for a runner and for
the named runners (`--runner`).

- On Linux and macOS, `mcpp` is replaced by the program once the build is done.
  The program runs with the process id the shell started, and nothing of `mcpp`
  remains: a `timeout` or a closed terminal reaches the program directly.
- A program that ends by a signal is seen by the caller as ending by that
  signal, as in a direct run: a shell reports `128+n`, and Python's
  `subprocess` reports `-n`.
- The released ok image (the openkal bundle) cannot be replaced by another
  program. There `mcpp` runs the program bound to itself, holding the
  terminal's foreground, and passes on a request to end `mcpp` (a `timeout`'s
  TERM) to the program. `mcpp` ends as the program ended: as the request ends a
  program when it passed one on, and otherwise with `128+n` for a program a
  signal ended (2026.12.20.2; earlier the bare `n`).
- On Windows, the program runs in the same console and process group, and
  `mcpp` returns its exit code.
- A notice concerning the whole command (a `tip:` line, for example an index
  that requires a newer mcpp) is printed before the `Running` line, since no
  output of `mcpp` follows the program.

```console
$ mcpp run -q
> hello
read: hello
> ^C                  # the program's SIGINT handler runs
$ echo $?
3                     # the status the handler returned
```

## Validating a descriptor before publishing

`mcpp xpkg parse` reads a descriptor with the resolver's own grammar, so what
it reports is what resolution will see:

```
$ mcpp xpkg parse mcpp.plugins.lua
   package           mcpp.plugins   namespace 'mcpp'
   versions linux    0.1.1, 0.1.0, latest
   versions macosx   0.1.1, 0.1.0, latest
   versions windows  0.1.1, 0.1.0, latest
   form              A   no mcpp segment: the build is the source's mcpp.toml
✓  parse OK
```

The per-OS lists are printed separately on purpose: a version added to one
platform table and forgotten in the others reads as "not found" on the
platforms that lack it, against a file that contains the version string.
`--json` emits the same facts for a script:

```
$ mcpp xpkg parse mcpp.plugins.lua --json
{"namespace":"mcpp","name":"plugins","versions":{"linux":["0.1.1","0.1.0","latest"],"macosx":["0.1.1","0.1.0","latest"],"windows":["0.1.1","0.1.0","latest"]},"form":"A"}
```

Without an option it reads the entry as this machine would; `--all-os` reads each
platform's block of the `mcpp` table, those of `openkal`, `emscripten`, `ios` and bare
metal included (2026.12.26.1+). A block that leaves out a key of the one its platform
read before is named (`xpkg/platform-block`).

`mcpp emit xpkg` generates the entry to submit. See
[11 — Publishing a Library](11-publishing-a-library.md) for the full path.

## Environment diagnosis

`mcpp self doctor` checks the toolchain, the `std` module, the registry, cache
health, the last runtime-closure verdict, and installed GCC payloads for
fixincludes-frozen headers left over from the build machine that produced
them, and reports what it found rather than only what failed. It changes
nothing: the toolchain it reports is the one a build in the current directory
resolves (the configured default outside a package), with its payload's
packaging revision; when that build would install or replace a package first,
doctor says so instead of doing it. It also reports whether mcpp's package home
holds records that point at nothing (2026.10.17.1+):

```
$ mcpp self doctor
    Checking toolchain
          ok llvm 23.1.3 (x86_64-unknown-linux-gnu) at ~/.mcpp/registry/data/xpkgs/xim-x-llvm/23.1.3/bin/clang++ (what a build here uses)
          ok payload llvm@23.1.3, packaging revision 1 (current)
    Checking package home
          ok consistent
    Checking cache health
          ok the build cache occupies 2.5 GiB of 50.0 GiB
warning: pre-v1 cache at '/home/user/.mcpp/bmi' occupies 167.5 MiB and is no longer used — `mcpp cache clean --legacy` reclaims it
```

`mcpp self env` prints the paths and the resolved toolchain, `--format json`
included. `mcpp self config --mirror CN|GLOBAL` selects the download mirror;
a new home is given one by its time zone and its locale's region, and
`--mirror auto` chooses it again ([25](25-home-indices-and-store.md)). mcpp and
xlings hold this setting separately, so selecting it for one does not select it
for the other.

## Reusing another home, and a machine's system home

With `[xlings] upstream` set ([25](25-home-indices-and-store.md) §3), installs
link an upstream's payloads instead of downloading them. A home that installed
copies before can trade them for links:

```bash
mcpp self store dedupe            # list what an upstream has the same of
mcpp self store dedupe --apply    # replace each by a link, atomically
```

An administrator maintains the machine's system home with `--system`, which
only the maintenance commands take ([25](25-home-indices-and-store.md) §4):

```bash
sudo mcpp --system self init
sudo mcpp --system toolchain install gcc 16.1.0
sudo mcpp --system index update
```

## `[hooks]` — Project Build Lifecycle Commands (experimental)

> **Experimental.** A hook cannot currently decide whether a build succeeded.
> Every hook failure is reported as a **warning** and `mcpp build` keeps the
> result it earned on its own; `side_effect = true` is refused with an error
> rather than honoured. The key stays in the schema so that manifests written
> today do not have to change when the feature is promoted. Two further limits
> are permanent rather than provisional: only the root project's hooks run, and
> only `mcpp build` runs them.

A hook is a command `mcpp build` **owns for an interval**, and the event names
the interval:

```toml
[hooks]
build_start = "echo build started"
build_failed = "notify-send 'build failed'"
build_finished = "notify-send 'build finished'"

# Optional; these are the defaults.
timeout_seconds = 10
enabled = true
side_effect = false           # `true` is refused while this is experimental
```

| Key | Type | Default | The interval it names |
|---|---|---:|---|
| `build_start` | command | — | Opens after project preparation, closes when the command exits |
| `build_finished` | command | — | Opens after a build that succeeded, closes when the command exits |
| `build_failed` | command | — | Opens after a build that failed, closes when the command exits |
| `during_build` | command | — | Opens before the build, closes after it |
| `timeout_seconds` | integer, 1–86400 | `10` | Bounds one run of a command |
| `enabled` | bool | `true` | Enables all commands in this table |
| `side_effect` | bool | `false` | Whether a hook failure makes the build fail. **Reserved** — only `false` is accepted while this is experimental |

The first three intervals are **self-closing** — they end when the command
does. "Synchronous" is not a separate mode here; it is what a self-closing
interval looks like. `during_build` is the one interval closed by something
else, and the two keys that only make sense for one shape follow from that
rather than being exceptions.

A command is a string, or a table when it needs options:

| Table key | Applies to | Meaning |
|---|---|---|
| `cmd` | every event | The command. Required. |
| `timeout_seconds` | self-closing events | Overrides the table default for this event |
| `loop` | `during_build` | Restart the command if it exits before the build ends |

`loop` on a self-closing event and `timeout_seconds` on `during_build` are both
**errors**, not ignored keys: a self-closing interval ends when its command
exits, so there is nothing to restart, and `during_build` is already bounded by
the build. A key that is accepted and does nothing reads as a broken feature.

Commands run through the host shell (`/bin/sh` or `cmd.exe`), with the
**project root** as their working directory — not the directory `mcpp build`
was typed in, so a relative path in a hook means the same thing wherever the
build was started. A self-closing command keeps ordinary terminal
input/output. Missing event commands are skipped.

The lifecycle is:

```text
during_build opens
build_start
    ├─ build succeeds → during_build closes → build_finished
    └─ build fails    → during_build closes → build_failed
```

`during_build` closes **before** the terminal hook, so the two commands never
overlap.

`build_failed` and `build_finished` are mutually exclusive, and both are
reachable only after `build_start` has run. A project that cannot be *prepared*
— an invalid manifest, an unresolvable dependency, no usable toolchain — fires
nothing: it has not started building, and its hook program may be exactly what
preparation would have installed.

A hook command that cannot start, returns non-zero, or exceeds its timeout is a
hook failure. For `during_build` there is one more: a looped command that
**fails to stay up** — five consecutive runs ending unsuccessfully within a
second — stops being restarted and is reported. (A command that finishes
quickly and *successfully* is doing exactly what `loop` was asked to repeat,
and is not a failure.) Every one of those is reported as a **warning**, and the
build keeps the result it earned on its own — while `[hooks]` is experimental
it does not get a vote. A hook's own failure does not trigger another hook.

`side_effect = true` is what will change that, and asking for it today is an
error:

```text
error: mcpp.toml: error: [hooks].side_effect = true is not available yet:
[hooks] is experimental and cannot decide whether a build succeeded. …
```

Refused rather than quietly downgraded, because both silent options are worse:
honouring it would give an experimental feature a veto over every build, and
ignoring it would leave a project believing its build is gated on a notifier
when nothing is. When the feature is promoted, `true` will mean "a hook failure
fails the build" — and a build that failed on its own will still keep its own
exit code, so `mcpp build` never reports a compile error as a notifier problem.

Two things are worth knowing about a `during_build` command specifically:

- **Its output is discarded**, because it writes concurrently with the build
  and would otherwise land in the middle of a compiler diagnostic. Run
  `mcpp build --verbose` to see it.
- **It is stopped as a process tree**, not as a process. `player & wait` makes
  the player a grandchild of the command mcpp started, and stopping only the
  latter would leave the audio device held after the build. mcpp puts the
  command in its own process group (a job object on Windows) and stops that,
  including when the build is interrupted with Ctrl-C.

Scope, precisely:

- Only `mcpp build` runs hooks. `mcpp run`, `mcpp test` and
  `mcpp build --configure-only` build too, and deliberately do not.
- Hooks belong to the **package being built**. In a workspace fan-out that is
  each member in turn — its own `[hooks]`, around its own build, in its own
  root. A *virtual* workspace root (`[workspace]` with no `[package]`) builds
  nothing, so a `[hooks]` table there never fires.
- A dependency's `[hooks]` is **skipped**, always. Only the root project's run.
  Every manifest mcpp parses carries the section, a dependency's included, and
  nothing reads it — which is what keeps `mcpp add` from meaning "run this
  author's shell command on my next build". This is a property of the design,
  not a default awaiting a switch.
- Declaring an active hook opts the project out of the no-op fast path, because
  `build_start` is specified to run after preparation. Expect `mcpp build` on an
  already-current hooked project to cost a preparation pass rather than
  milliseconds.

An unrecognised key in `[hooks]`, or inside one event's table, is a warning (an
error under `--strict`), so a manifest written for a newer mcpp still loads. An
unrecognised *value* — a missing or non-string `cmd`, a `timeout_seconds`
outside 1–86400, a key offered to the wrong interval — is a manifest error.

> **A hook is code, and `mcpp.toml` is part of the repository.** Building a
> freshly cloned project runs whatever its `[hooks]` say, with the privileges
> of whoever invoked `mcpp build`. This is the same trust `build.mcpp` already
> asks for ([30 — build.mcpp](30-build-mcpp.md)); `[hooks]` widens its reach
> rather than introducing it.

Hook programs can be installed as ordinary xlings dependencies. For example,
an audio notifier can keep its sound files inside its own executable rather
than adding media handling to mcpp:

```toml
[hooks]
build_finished = "mcpp-hooks-audioplayer niulai-mm"
build_failed = "mcpp-hooks-audioplayer niulai-niulai"
side_effect = false

[xlings.workspace]
"xim:mcpp-hooks-audioplayer" = "0.0.1"
```

A different sound for a successful or failed build. `side_effect = false` is
written out rather than left to the default: it is the value this manifest
wants on its own terms — a missing audio device should never fail a build — so
it will still say so once the key has more than one accepted value.

## The stage a failure belongs to

A build crosses several stages, and a message names the one that failed. Reading
that first saves opening the wrong chapter.

| a message about | the stage | the chapter to read |
|---|---|---|
| a package name, a version, or "no candidate" | resolution | [05](05-dependencies.md), [11](11-publishing-a-library.md) |
| a download, a payload, or a version floor | provisioning | [20](20-toolchains.md), [23](23-the-project-environment.md) |
| a triple, or "unsupported target" | the target | [21](21-the-target-triple.md) |
| a module that cannot be read or is not provided | the module graph | [30](30-build-mcpp.md) |
| a compile or link error inside a file of the project | none of them | the compiler's own message |

The last row is the useful one: when the error is about the code, no part of
mcpp is involved and its documentation will not help.

## Current limitations

- `mcpp why --format json` is defined for the `toolchain`, `sources`, `tool`,
  `payload`, `build-programs`, `compat`, `features`, `target`, `flags` and `platform` topics. The other topics report
  `'<topic>' has no machine-readable shape yet` and exit non-zero.
- `mcpp search` matches a substring; there is no field selector, and no way to
  restrict a search to one namespace.
- `mcpp clean --stale` reads `target/.build_cache`, which holds a bounded number
  of recent entries. A project built across more (target, profile) pairs than it
  holds loses its oldest entries, and a directory whose entry has been evicted
  is then treated as unrecorded — kept while it is newer than `--older-than`,
  removed after that.
- `mcpp cache gc --older-than 0` is rejected with `bad --older-than value '0'
  (expected <N>{s,m,h,d})`, while `mcpp clean --stale --older-than 0` accepts it.
  The two options share a parser but not this case.

`mcpp emit xpkg` writes a key `mcpp xpkg parse` does not know. For a package
that keeps its own `mcpp.toml`, the emitted `mcpp` segment ends with
`manifest = "mcpp.toml"`, and the descriptor parser reports it as unknown:

```
error: unknown mcpp-segment key 'manifest' — silently ignored at build time
       by this mcpp version
error: synthesised manifest missing sources (mcpp segment must declare
       `sources = { ... }`)
```

The second error follows from the first: the ignored key means no sources are
derived from the manifest it names. Adding `sources = { … }` by hand removes the
second and not the first, and `mcpp xpkg parse` still exits 1.

No descriptor in `mcpp-index` uses that key — 0 of 218. A package that keeps its
own `mcpp.toml` omits the `mcpp` field entirely, and mcpp looks the manifest up
under the version directory. Measured on 2026.9.8.1.

