# 35 — Platforms

**Reader:** someone building for a target a platform package configures (an ok
image, `<arch>-openkal`), changing part of that configuration, or writing a
platform package for a class of targets.

**The question this chapter answers:** how a class of targets is configured as
one package, how a build selects it, and how a project overrides or replaces it.

**Not here:** the target-side layers a platform names, which are
[22 — The Target Side](22-target-side.md); openkal's model and its hosted
cross-compilation, which are [24 — Cross-Compilation Over openkal](24-openkal-cross.md);
packaging a program, which is [10 — Packaging an Application for Release](10-pack-and-release.md);
the exact rules, which are [SPEC-013](specs/platforms.md).

Before: [34 — Authoring a Board-Support Package](34-authoring-a-bsp.md).
After: [40 — Bare-Metal and Freestanding Targets](40-baremetal.md).

A **platform** is one versioned package that states everything a class of
targets needs: the toolchain, the package that provides each target-side layer,
the tools the build runs on this machine, the compile and link conventions, the
name and seal of an artifact, and the runner. A project states none of it. The
target table selects `mcpplibs.openkal-platform` for `x86_64-openkal` and
`aarch64-openkal` (2026.10.27.1+), which is what built-in support for those two
targets is. An image is a release form, and a native row is a build target with
the same guarantees; neither ranks above the other ([24](24-openkal-cross.md),
"Two Roles, No Ranking").

## The shortest run

A project that names only its sources:

```toml
[package]
name    = "app"
version = "0.1.0"
```

```sh
mcpp run --target x86_64-openkal
```

```
    Resolved llvm@23.1.3 → x86_64-openkal → …/xim-x-llvm/23.1.3/bin/clang++
             the platform's (openkal-platform 0.34.8), replacing your gcc@16.1.0 — override with `[target.x86_64-openkal] toolchain`
      Target x86_64-openkal → x86_64-unknown-none-elf
             compiler-runtime  compiler-rt    (libokrt-dev@1.0.1, platform)
             c-abi             musl           (libokrt-dev@1.0.1, platform)
             c++-abi           libc++         (libokrt-dev@1.0.1, platform)
    Platform openkal-platform 0.34.8 (built-in)
             tools             okld, okprof, okrun (openkal-tools@0.10.2, platform)
             runner            okrun (platform)
             runner debuggee   okrun --debugger {} (platform)
             link              lld, start ok_main (platform)
   Compiling app v0.1.0 (.)
     Running `okrun … target/x86_64-openkal/dev/bin/app.oke`
```

Every value is reported with its source. `mcpp test`, `mcpp pack` and
`--target aarch64-openkal` need nothing more; an image of another architecture
than this machine's runs through an execution host
([24](24-openkal-cross.md)). `mcpp.lock` records the packages
the platform added with `origin = "platform"`, and each entry's configurations
in `targets` (absent for this machine's native configuration alone), so a build
for this machine and one for an ok image leave each other's entries in place.

## What a platform states

| Group | Keys | Effect |
|---|---|---|
| the targets | `targets`, `toolchain`, `sysroot` | which triples it serves, the toolchain they use, a prebuilt target base |
| the layers | `[platform.layers]` | the package for `c-abi`, `c++-abi`, `compiler-runtime`, `kernel-abi`, or `false` |
| the tools | `[platform.tools]` | programs built for this machine, or found (`{ program = "<name>" }`) |
| the compile | `[platform.build]`, `[platform.build.'cfg(…)']` | flags for every unit of the target, the std module included (2026.11.3.1) |
| the link | `[platform.link]` | `driver`, `flags`, `start`, `script`, `inputs`, the names `exe` and `shared`, the `seal` steps |
| the run | `runner`, `runners` | how `mcpp run` and `mcpp test` start an artifact, and named device actions |
| the carrier | `carrier` | the program `mcpp pack` builds of a loaded artifact for a system: a self-contained tree's runner, a single file; a table or a list of tables, each serving the `<os>-<arch>` pairs of its `hosts` |
| where the runner exists | `runner.hosts` | the `<os>-<arch>` pairs the runner's program exists for: where a package that needs it runs (`runs_on.with`, [10](10-pack-and-release.md)) |
| the code | `plugin` | a build program run in the platform phase, for what depends on the graph |
| the group | `[platform.versions]` | one version of each package of a family |
| the host part | `[platform.hosted]` | what a host triple takes when it selects the platform |

## Overriding part of a platform

A project overrides a field under `[target.<selector>]` with the platform's own
key name. `cfg(platform = "openkal")` matches the platform whatever the
architecture:

```toml
[target.'cfg(platform = "openkal")'.layers]
c-abi = { path = "../openkal-musl" }         # a working tree in place of the release

[target.'cfg(platform = "openkal")'.tools]
okld = { path = "../openkal-image/tools" }

[target.'cfg(platform = "openkal")']
runner = ["my-okrun", "{}"]
```

| Field | Rule |
|---|---|
| compile flags, `link.flags` | appended after the platform's; a convention cannot be removed |
| `link.inputs`, `link.seal` | replaced whole |
| `layers`, `tools` | replaced key by key; `<layer> = false` leaves the layer out |
| `runner`, each of `runners` | `cmd`, `requires` and `enabled` are replaced together, and a runner whose `cmd` is replaced is enabled unless stated; `host`, `hosts`, `exclusive` and `longlived` are kept unless stated; a table without `cmd` in `config.toml` or the project adjusts the keys it writes (2026.11.16.1) |
| every other field | replaced |

The same tables are accepted in `~/.mcpp/config.toml` for one machine. A layer
a package of the graph already provides is left to that package and reported
`graph`. The package of the C++ run-time also provides the compiler run-time, so
`"c++-abi" = false` takes effect only with `compiler-runtime = false` beside it.

The tables apply on a row without a platform too (mcpp 2026.11.23.1): such a row
has an empty platform statement, and `layers`, `tools` and `link` written for
it complete the graph and reach the link as they would over a platform. Before,
they were accepted and had no effect. `carrier` is a form of a platform's image,
so on such a row it is reported as a warning (`platform/carrier`) and not used.

## Selecting a platform, or none

The first of these that answers selects the target's platform:

| Source | Spelling |
|---|---|
| the command line | `--platform openkal-platform@0.24.1`, a series `--platform openkal-platform@^0.24`, `--platform path:../openkal-platform`, `--platform none` |
| the environment | `MCPP_TARGET_X86_64_OPENKAL_PLATFORM=…` |
| the project | `[target.<selector>] platform = "openkal-platform@0.24.0"`, or `{ path = "…" }` |
| this machine | the same key in `~/.mcpp/config.toml` |
| the target table | the platform column (`mcpp toolchain list`), then the package index (below) |

`platform` is not accepted under a `cfg(platform = …)` selector. `none` builds
with the engine's conventions for the target and nothing else.

## The host graph's platform

Build programs and the tools the build runs are compiled for this machine by
its own conventions. `[host] platform` selects a platform for them instead:

```toml
[host]
platform = "openkal-platform@0.24.0"
```

```
        Host platform openkal-platform 0.24.0 (mcpp.toml:2): build programs are x86_64-openkal images run by okrun
```

Every build program then compiles as an ok image of this machine's
architecture, with one toolchain on Linux, macOS and Windows, and runs through
the platform's runner. The platform's own tools are still built natively.

A build program's dependencies may have build programs of their own. Under a
platform that states its C library and C++ run-time in a prebuilt form
(`sysroot`), these are images as well, at every level: in the graph of a build
program the platform is its data -- its `plugin` does not run there -- and the C
library and the run-time are the prebuilt ones. A platform without a prebuilt
form builds the nested programs for the machine. A platform that serves as the
host graph's therefore states in its manifest everything its images need, its
seal steps included.
`--host-platform` and `MCPP_HOST_PLATFORM` select it for one run, and
`[host]` in `~/.mcpp/config.toml` for one machine.

**On a system that starts images itself** (releases after 2026.12.31.2) -- mcpp
is then an image the system started, without a loader -- the machine is
`<arch>-openkal`: the default toolchain is the one of the platform of ok images,
a platform's tools are taken as published programs and not built (a tool states
its program beside its source, `okld = { name = "openkal-tools", version =
"0.10.8", published = "xim:okld@0.10.9" }`; such a system acquires that package
as it acquires one of `[xlings]`, and every other machine builds the source and
does not read the key), and images of
the machine's architecture are started directly, not through the platform's
runner. The commands mcpp writes for a build are split into words by their
quoting and started without a shell; one that holds a shell operator is reported
as failed, naming it. Hooks and environment scripts of the project are still read
by a shell. No such system is released yet.

## The target follows the environment

The environment states the order of platforms packages are taken from: a
project's `xlings.toml`, the environment in `XLINGS_HOME` that
`XLINGS_ACTIVE_SUBOS` names, or a Luban system (xpkg 4.10):

```toml
[subos]
platforms = ["openkal", "host"]
```

Where openkal comes first, a build that states no target builds for
`<arch>-openkal` (releases after 2026.12.31.2), and the `Target` line says why
(`the environment's order: openkal, linux`). `--target`, `[build] target`, the
configured default target and a stated toolchain that decides one -- one that
names a target of its own, or that builds no ok image, such as GCC -- keep the
target they name. Host tools and build programs are built for the host.

### The starter beside an image

Where the build is for `<arch>-openkal` and the environment takes openkal first,
the products' directory holds, beside each program's image (`hello.oke`), a
starter named as the program (`hello`): the POSIX launcher `mcpp pack` writes,
which starts the image through the platform's runner found on `PATH`, and holds
no path of the build (releases after 2026.12.31.2). The image remains the
product. The starter is listed among the products, so `mcpp clean` removes it,
and it goes when a build no longer makes it; `mcpp run` and `mcpp test` do not
use it. No starter is written on a host that starts images itself, nor on
Windows: a `.cmd` is not generated (SPEC-014 §4.2), and the Windows launcher is
a program that would have to be built, so `mcpp run` starts the image there. A
runner stated as a path gets no starter, and the build says so.

## The hosted arrangement

A host triple that selects a platform takes only the platform's
`[platform.hosted]` part: its toolchain and its layers. With openkal-platform
that is the family's C library and C++ run-time over the system's own openkal
implementation:

```toml
[target.'cfg(any(linux, macos, windows))']
platform = "openkal-platform@0.24.0"
```

On Windows the arrangement is the GNU ABI's row (`--target x86_64-windows-gnu`);
a triple outside `[platform.hosted] targets` is refused, naming the row of the
same system and architecture that it serves.

A C library of the graph (`mcpp:c-abi`) leads a Mach-O image's link
(2026.11.9.1+). The loader of that format runs an image's initialisers before
its entry, in link order, and the C library is brought up by an initialiser of
its own; with its objects first, it is up before any global constructor of the
program runs, as a C runtime's start objects precede a program on ELF.

## The version group

`[platform.versions]` names one version of each package of a family. From mcpp
2026.11.7.1 the group chooses: the platform is the first package the graph
resolves, and each later request of a package the group lists, by version,
resolves to the group's version when its constraint admits it, though the index
holds a newer patch. openkal's packages name one another by compatible ranges
(`openkal-musl = "^0.28.0"`), so the group's choice is what a build links. A
request the group's version does not satisfy is refused before anything
compiles:

```
error: openkal-musl is requested as '^0.27.0' by app, and the platform openkal-platform 0.24.1 is a version group
       that names openkal-musl 0.28.1.
       The group chooses one version of each package of the family for a
       build. Either select the platform release of the version you need
       ([target.<selector>] platform = "openkal-platform@<version>"), or admit 0.28.1 where
       it is requested (openkal-musl = "^0.28.1").
```

A package built for this machine only (a tool's) and a package taken from a
directory or a repository are not bound by the group. An mcpp before
2026.11.7.1 checks the group after resolution instead; a family released as one
index change resolves the same either way.

The group's version is a constraint of the request it binds and takes part in
every merge of the target *(mcpp 2026.11.19.1+)*. Where no version satisfies
every request the refusal lists each request and its requester, the group's
under the platform's name. A build program's request is resolved after the
target's and takes the version the target holds when it admits it: a build
program's `>=1.0, <2.0` beside the group's `=1.1.0` gives 1.1.0 to both, in
whichever order the two are declared. A build program resolves its own build
dependencies (05 — Dependencies), so a package only build programs use, or a
version the target's does not admit, is not bound by the group.

**The plugin and the project's `build.mcpp` are two programs *(mcpp
2026.11.19.1+)*.** Each resolves its own build dependencies: the platform's
plugin may use `mcpp.plugins` 0.26.1 while the project's `build.mcpp` uses
0.22.1, and a project no longer copies the versions of the platform's internal
build tools. `mcpp.lock` records the second version as an entry
`<name>+b<digest>` with `programs = ["build:<package>@<version>"]`.

## The built-in platform is one release

The target table selects one openkal-platform release for the two ok-image
targets, the one this mcpp was qualified with: 0.25.0 for mcpp 2026.11.10.1,
0.24.4 for 2026.11.8.1 and 2026.11.9.1, 0.24.3 for 2026.11.7.2 (2026.11.7.1 selected the series `^0.24`). A project that states no platform
builds the same versions at any time, with or without `mcpp.lock`; when the lock
records another release, the build takes the default and says which release the
lock recorded. A newer platform needs no new mcpp: a project selects it in its
manifest,

```toml
[target.'cfg(os = "openkal")']
platform = "openkal-platform@0.28.0"     # a release, or a series: "openkal-platform@^0.28"
```

and a build that fails while the default is in use and the synced index holds a
newer release ends with a `tip:` naming both and this line.

A series takes its newest release whose `[package] mcpp` floor this mcpp meets,
naming each release it skips for a newer engine, and `mcpp.lock` records it; the
next build takes the recorded release while the series admits it. `mcpp update`
(or `mcpp update openkal-platform`) drops the record, and the build after it
takes the newest release again.

A series also skips a release whose version group a request of the build does
not admit *(mcpp 2026.11.19.1+)*: the build is planned again with the series
below it, and the report names the release and the request,

```
    Platform plat v0.2.0 is not usable by this build: its version group names fam 1.2.0, and proj requests '~1.1.0'
    Platform plat ^0 → v0.1.0 (the newest this build can use)
```

so a platform release that moves its group does not stop a project that selects
the series. With no release left the build is refused
(`platform-version-group`), listing each release and the request that refused
it. A release written exactly, or recorded in `mcpp.lock`, is taken as written,
and its group's refusal is the build's.

## A row the index names (2026.11.17.1+)

A row the built-in table has no platform for — a row the engine does not know,
such as `x86_64-uefi`, a `planned` one, such as `i686-linux-musl`, or one the
table holds with no platform and no built-in provider here, such as
`x86_64-freebsd`, whose system a platform's sysroot provides — takes the
platform whose index entry lists it:

```lua
package = {
    namespace     = "mcpplibs",
    name          = "openkal-platform",
    platform_rows = { "x86_64-uefi", "i686-dos-musl", "i686-linux-musl", "i686-openkal" },
    -- ...
}
```

`mcpp build --target x86_64-uefi` then needs no line in `mcpp.toml`. The row
selects the package as a series (`openkal-platform@*`), so the release is chosen,
locked and updated as above, and the build reports the source as `index`. A
project's own `[target.<selector>] platform` still comes first, and so do the
project's own `[indices]` before the shared ones. The list is generated from the
platform's manifest by the index's tools; engines before 2026.11.17.1 ignore it.

A row the local copy of the index does not list, and that would otherwise be
refused (a row the engine does not know, or a `planned` one), is an index miss
like a dependency's *(2026.11.19.1+, mcpp#967)*: the index is refreshed once
under the same controls (`--offline`, `[index] auto_refresh`, the debounce, at
most one sync per command, [05](05-dependencies.md)) and the column is read
again. A refusal that follows says whether the index was refreshed, and why not.
Before, a row listed after the local copy was taken was refused as an unknown
target until `mcpp index update`.

A request that is built without a platform is not refused, so a miss of the
column for it does not refresh the index *(2026.11.22.1+, mcpp#996)*: a custom triple
a `[target.<triple>]` section defines, a `planned` row built with a named
toolchain (`[target.<row>] toolchain`, `--toolchain`), and a request a table
answers with `platform = "none"`, which ends the lookup as `--platform none`
does. The column is still read for the first two. Before, each such build more
than the debounce apart refreshed the index.

## Writing a platform package

A platform package is a package with a `[platform]` section. openkal-platform,
abridged:

```toml
[package]
namespace = "mcpplibs"
name      = "openkal-platform"
version   = "0.24.0"
mcpp      = ">=2026.11.3.1"

[platform]
targets   = ["x86_64-openkal", "aarch64-openkal"]
toolchain = "llvm@23.1.3"
runner    = {
    cmd   = ["okrun", "{}"],
    argv0 = ["--argv0={}"],
    host  = "same-arch",
    hosts = ["linux-x86_64", "linux-aarch64", "macos-aarch64", "windows-x86_64"],
}
carrier   = { package = "openkal-run@0.5.0", section = ".oke", main = "carrier/main.cpp" }
plugin    = "build.mcpp"

[platform.layers]
compiler-runtime = "openkal-llvm-runtime@0.19.0"
"c++-abi"        = "openkal-llvm-runtime@0.19.0"
c-abi            = {
    name             = "openkal-musl",
    version          = "0.28.0",
    default-features = false,
    features         = ["posix", "malloc-mimalloc"],
}

[platform.tools]
okld  = "openkal-tools@0.5.0"
okprof = "openkal-tools@0.5.0"
okrun = "openkal-tools@0.5.0"

[platform.build]
cxxflags = ["-fPIC", "-femulated-tls", "-fvisibility=hidden", "-fasynchronous-unwind-tables", "-Xclang", "-fstack-clash-protection", "-ffunction-sections", "-fdata-sections", "-fno-omit-frame-pointer", "-mno-omit-leaf-frame-pointer", "-fstack-protector-strong", "-mstack-protector-guard=global", "-ftrivial-auto-var-init=zero", "-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST"]

[platform.build.'cfg(arch = "aarch64")']
cxxflags = ["-ffixed-x18", "-mno-outline-atomics", "-mbranch-protection=pac-ret+bti"]

[platform.link]
driver = "lld"
start  = "ok_main"
flags  = ["-shared", "-z", "max-page-size=65536", "-z", "pack-relative-relocs", "-z", "now", "-z", "noexecstack", "--hash-style=both", "--gc-sections", "--icf=safe", "--eh-frame-hdr", "--build-id=sha1", "--emit-relocs", "-mllvm", "-emulated-tls"]
inputs = [{ from = ["okld", "note-source"], as = "ok-notes.S" }]
exe    = "{name}.oke"
shared = "lib{name}.okso"
seal   = [["okld", "note", "{}"], ["okld", "place", "{}"], ["okld", "check", "{}", "--with", "{needed}"]]
```

- **Programs are named, not located.** `okld` in `inputs` and `seal` is found among
  the programs the graph built for this machine, then in declared payloads, then
  on `PATH`.
- **A program of the toolchain is named by its role.** `{tool:<role>}` in a seal
  step is the target toolchain's program: `cc`, `cxx`, `ld`, `ar`, `rc`, `as`,
  `mt` (the roles of `mcpp::tool()`), `ranlib`, `nm`, `objcopy`, `strip`, or
  `llvm-<utility>` for the utility of an LLVM toolchain, for example
  `["{tool:llvm-objcopy}", "--strip-debug", "{}"]`. A name that is no role is
  refused; a toolchain without the program refuses the build before it links.
- **`{}` is the artifact.** In a seal step `{needed}` expands to the shared images
  the artifact needs; a preceding `--with` is repeated before each.
- **A seal step that fails publishes nothing.** The artifact published by the
  last successful build stays in place.
- **A direct link takes the dependencies' statements** (2026.12.26.1+). With
  `driver = "lld"`, a dependency's `[build] ldflags` (`-Wl,` written as the
  words it carries), `link_library_dirs` and `libraries` reach the `ld.lld`
  line. No run-time search path is written.
- **A library stated by name has a source** (releases after 2026.12.31.2). An
  artifact linked so has no library of a system. A name the graph's C library
  contains (`m`, `pthread`, `dl`, `rt` and the others of musl, and the names a
  C library's package states in `[c-abi-link]`) is answered and adds no word to
  the link. Any other name is a file in a directory the build holds, one an
  action of the build makes, or a library target of a package of the graph.
  Otherwise the build is refused before the link (`library-not-at-hand`),
  naming the package that stated it: depend on a package that provides it, or
  state it only where a system has it
  (`[target.'cfg(not(os = "openkal"))'.build]`).
- **Words of a compiler driver in `ldflags`** (releases after 2026.12.31.2).
  `ld.lld` is started for itself, so `-Wl,` is unwrapped, `-pthread` is written as
  `-lpthread` (answered by the C library's names) and `-rdynamic` as
  `--export-dynamic`. Words that only steer a driver or its compiler
  (`-fuse-ld=`, `-flto*`, `-fPIC`, `-fno-*`, `-fstack-*`, `-fvisibility*`,
  `-march=`, `-std=`, `-stdlib=`, warnings and the like) are left out of the
  link. A word that asks for a library, a run-time or a form of link that
  needs a driver (`-fopenmp`, `-fsanitize*`, `-fprofile*`, `-static-libgcc`,
  `-rtlib=`, `-m32`, `--target=` and the like) refuses the build before the
  link (`driver-word-in-link`), naming the package that stated it. What `-Wl,`
  and `-Xlinker` carry is the linker's own (SPEC-013 §9.2).
- **Images that packages carry** (2026.12.26.1+). A shared image that a
  dependency's link statement names, with the suffix of `shared`, is part of
  `{needed}`; with `driver = "lld"` it is also placed beside the programs.
- **Exports under `-fvisibility=hidden`** (2026.12.26.1+). The export list of
  an ELF shared library is made from its package's objects: the definitions the
  library marks with default visibility, or, when it marks none, every
  definition of its own without the C++ run-time's names. `exports` patterns
  narrow it. Under LTO these packages are compiled without it. A library whose
  link names a version script (`--version-script`) states its export list
  itself, and none is made.
- **An interface for programs of a system** (2026.12.26.1+).
  `interface = ["openkal-interface", "{request}"]` names the program that makes,
  for a library packed for the platform, what programs of Linux, macOS and
  Windows compile to use its images ([12](12-binary-distribution.md); SPEC-014
  §6.1). `{request}` is the path of the request. The program is named in
  `[platform.tools]` like the others and is built only when a library is packed.
- **A sealed image is not stripped** (2026.12.26.1+). `mcpp pack` strips what
  the linker wrote and seals that; `--no-strip` packs the built image.
- **`soname` and `shared`.** A `soname` in the ELF `.so` form is not used where
  `shared` names another suffix; the build says so (`build/soname`).
- **What depends on the graph is code.** `plugin = "build.mcpp"` runs in the
  platform phase (`mcpp::phase()` is `"platform"`) and may state flags, link
  fields and runners (`mcpp::link_driver`, `mcpp::link_input_from`,
  `mcpp::artifact_name`, `mcpp::seal`, `mcpp::run_host`); any other directive is
  refused, except the package formats the platform provides (`pack-format` and
  `artifact` actions, which make e.g. an `okb` from the staged tree). A
  board-support package's build program states the same fields in its build
  phase ([34](34-authoring-a-bsp.md)).
- **A program that only packing needs says so.** `plugin_phases = ["pack"]` runs
  the platform's program in the preparations of `mcpp pack` and in no other
  build, which then neither compiles nor runs it; `"build"` is every other
  preparation, and without the key the program runs in every build. A platform
  that states the key states `[package] mcpp` as well: an mcpp that does not know
  the key runs the program in every build.
- **The carrier's entry reads what it carries.** mcpp places the carried bytes
  between `mcpp_carried_begin` and `mcpp_carried_end` (the entry's name at
  `mcpp_carried_name`): nothing, when the program is a self-contained tree's
  runner and runs the image its first argument names; the image itself; or a
  stored zip of the images (`PK\x03\x04`, each aligned to 64 KiB) for a
  single file of an image that names others ([SPEC-013](specs/platforms.md)
  §11).

During development a project selects the working tree with
`--platform path:<dir>` or `platform = { path = "<dir>" }`. `mcpp test` in the
platform package, with no `--target`, builds its tests for each of its
`targets` with the package as the platform, runs those of this machine's
architecture and those an execution host is named for (2026.10.29.1+), and
reports the others as built and not run.

## Defining targets and providers (2026.11.9.1+)

A platform may serve a system no built-in row names. `[[platform.define]]`
states the row, `[[platform.provider]]` the provider that serves it:

```toml
[[platform.define]]
triple        = "x86_64-haiku"
clang-triple  = "x86_64-unknown-haiku"
object-format = "elf"
family        = "unix"
execution     = "haiku"            # the system its programs run on

[[platform.provider]]
serves   = ["x86_64-haiku"]        # patterns: `*` is any one segment
priority = 100
hosted   = true                    # the C environment has `main`
```

With the platform selected (`[target.x86_64-haiku] platform = {...}` or
`--platform`), `--target x86_64-haiku` builds into `target/x86_64-haiku/`,
`cfg(os = "haiku")` holds (and `cfg(haiku)`, `cfg(unix)` by the row's `family`, 2026.11.10.2+), and a program whose system is not this machine's
is built, not run, until a runner states how it runs (docs/41). The row's
machine description is the platform's: a target whose machine differs from a
built-in row is another row. `[platform]` and `[platform.hosted]` remain the two
shorthands of a provider.

A table whose selector names the row by its words selects the platform for
every row it matches, though the row is defined only by the platform: before
the row is defined, `cfg(...)` is answered by the triple as written
(`<arch>-<os>[-<env>]`), so one table serves several rows (2026.11.17.1+):

```toml
[target.'cfg(any(os = "netbsd", os = "openbsd"))']
platform = { path = "../platforms" }
```

**A row's companions and exception model (2026.11.16.1+).** `companions = [".wasm"]`
names the files the link may write beside a program, named after it: they are removed
before each link, staged when the link wrote one, and not an error when it did not.
`exceptions` is the model of the row's builds when the project states no
`[target.<sel>.abi] exceptions`; under `"wasm"` the long-jump model is `"wasm"` too
(the built-in `wasm32-emscripten` row states `"wasm"`). `exe-suffix-fixed = true`
(2026.11.17.1+) states that the row's executable suffix is part of loading its
programs: a name template (`artifact_name("exe", "{name}")`, `link.exe`) decides
what precedes the suffix, and the name ends in it once. The built-in
`wasm32-emscripten` row states it, so a program named `{name}` is still `app.js`
beside `app.wasm`. `link-without-main` (2026.11.20.1+) gives the link words of an
executable with no program start (`main = false`, see 04 — `main = false`); a
row that states none refuses `main = false` for its executables. The built-in
`wasm32-emscripten` row states `["--no-entry"]`. `dlopen-static-tls`
(2026.11.27.1+) is the number of bytes of the static TLS block the row's loader
serves an image loaded by `dlopen` whose objects use the initial-exec model
(`DF_STATIC_TLS`): a shared image above it is reported after the link, and
refused when its exact `exports` say a host loads it by name. A row that states
none is not checked; the built-in glibc rows state 512. A machine
runs another architecture's programs only where the execution table states it
(`[[platform.executes]]`, SPEC-016 §2.4); there a `same-arch` runner is built for
the artifact's architecture and started on this machine, where its `hosts` state
that pair or state none (2026.12.20.1; otherwise the artifact is built, not run).

**A runner's `argv0` (since 2026.12.20.1).** The words that tell the artifact the name it
was started under, `{}` being the name: `argv0 = ["--argv0={}"]`. A package's
launcher places them after the runner's program with the name it was itself
started under, so a program that dispatches by its name (a multi-call program, a
package manager's shims) runs through a link to the launcher
([10](10-pack-and-release.md)). They belong to the command: a statement that
replaces `cmd` replaces them.

**A runner's `package` and `floor` (since 2026.12.24.1).** The package a machine has the
runner from, and the command that says which release of it an artifact needs:
`package = "xim:okrun", floor = ["okld", "inspect", "{}"]`. The program of `floor`
is one of `[platform.tools]`, `{}` is the artifact, and the line of its answer
that begins with the runner's program holds `>=<version>`, or another word where
any release runs the artifact. `mcpp pack` asks it of every image and writes the
highest into the package's description and its index entry
([10](10-pack-and-release.md)). They belong to the command, as `argv0` does.

**A defined row is read as a built-in one (2026.11.10.1+).** Its `march`, `mabi`,
`code-model` and `flags` reach every compile of the target, the `std` module included, and
its `link-emulation` an `ld.lld` link (`mcpp why flags` marks them `row`); each stands
without the others, and an item of `flags` is one word of the command, a blank in it
included (2026.12.31.2+); nothing the toolchain payload built for its own host — its libc++ headers,
its runtime directories, the host's `-L` and RPATH — reaches the row; and the host
loader's closure and symbol checks apply only when the row's execution system is
this machine's. The same holds for a built-in row no built-in provider serves.

**A system the built-in rows name is served, not defined (2026.11.10.1+).**
FreeBSD's rows are built-in (`x86_64-freebsd`, `aarch64-freebsd`); a platform that
serves them states a provider and a base for each, and defining them again is an error.
A provider's `sysroot` (a package, or `{ path = "<dir>" }` relative to the platform's
manifest) is that identity's base, ahead of the platform's own `sysroot`:

```toml
[platform]
toolchain = "llvm@23.1.3"

[[platform.provider]]
serves  = ["x86_64-freebsd"]
sysroot = "xim:x86_64-freebsd-sysroot@14.5"     # a base package ([22](22-target-side.md))
hosted  = true

[[platform.provider]]
serves  = ["aarch64-freebsd"]
sysroot = "xim:aarch64-freebsd-sysroot@14.5"
hosted  = true

[platform.build]
ldflags = ["-pthread"]

[platform.link]
driver = "compiler"
```

**`[platform.link] flags` are words for ld.lld (2026.11.10.1+).** A platform whose
`driver` is `"compiler"` gives them to no program, and the build says so, naming
`[platform.build] ldflags`, whose words reach the compiler's link.

**A provider states how its artifacts start, and what a system is called
(2026.11.12.1+).** Three keys of a provider entry and one table:

```toml
[[platform.provider]]
serves         = ["x86_64-haiku"]
tier           = "preview"                       # of this arrangement; unset: the row's
system-headers = "xim:haiku-headers@1.0"         # the system's own interfaces, for a step that compiles against them
runner         = { cmd = ["dirun", "--profile", "{pkg:haiku-disk-image}/dirun.toml", "--", "{}"],
                   hosts = ["linux-x86_64", "macos-aarch64"],
                   requires = ["xim:dirun@0.2.0", "xim:haiku-disk-image@1.0"] }

[[platform.system]]
name  = "haiku"
uname = "Haiku"                                  # what `uname -s` answers there
```

**Object format and file names (2026.11.18.1+).** A row's `object-format`,
`exe-suffix` and `shared-suffix` are read in three steps, the first statement
taken: the row, the row's system (`[[platform.system]]` accepts the same three
keys for what its rows share), and the convention of the object format. The
same reading serves the built-in rows, whose statements are data of the
built-in table; the build machine's naming answers for no row, so a target has
one set of file names on every host.

| Format | Program | Static library | Shared library |
|---|---|---|---|
| `elf` (when neither states one) | no suffix | `lib<name>.a` | `.so` |
| `mach-o` | no suffix | `lib<name>.a` | `.dylib` |
| `pe` | `.exe` | `lib<name>.a`; `<name>.lib` under the `msvc` env | `.dll` with an import library |
| `coff` | no suffix | `lib<name>.a` | `.so` |
| `wasm` | no suffix | `lib<name>.a` | not supported |

A row whose program has another suffix states it (`exe-suffix = ".efi"`). A
row that states no `object-format` takes its system's, then ELF.

A provider's `runner` is the lowest tier of the runner statement: a build
program's, this machine's `config.toml`, the project's `[target.<selector>]
runner` and `MCPP_TARGET_<TRIPLE>_RUNNER` each replace it. The platform's own
`runner` belongs to `[platform] targets` and does not replace it (2026.11.13.1):
a provider states the runner, the link (`link`) and the base (`sysroot`) of the
identities it serves, with `base = "platform"` and with `base = "none"` alike,
so one platform states rows whose conventions differ (the openkal platform's ok
images and `x86_64-uefi`). `hosts` are the machines the runner exists on (unset: any). In the
template `{}` is the artifact, `{sysroot}` the base the artifact was linked
against, and `{pkg:<name>}` the root of the package of that name among
`requires`; the template's program is looked for in the required packages
before `PATH`. The packages of `requires` are installed by the first `mcpp
run` or `mcpp test` that needs them, never by a build.

`[platform.tools]` are built for the building machine, and a build provisions
the tools its row carries (2026.11.13.1). A provider with `base = "none"` carries
those its own link, seal and runner name; every other row carries every tool
but those only such a provider names. So the openkal platform's DOS row
(`i686-dos-musl`, whose seal is `okdos`) builds `okdos` alone, and its ok images
do not build it.

One provider entry states one arrangement of payloads: a native arrangement and
a cross one are two entries, each with its `hosts`, base and priority. A new
entry does not change the answer of a request that was answered before it, so
it enters below the entries that answer `<arch>-<os>` today
([SPEC-016 §4](specs/targets-and-providers.md)).

A system that states a `uname` joins a file that carries one program per
system (`mcpp pack --pkg-format single-file`); the system that states none
leads the file as its PE. A system whose loader reads a program's resource
section states `resources = true` (the built-in `windows` entry): a project's
`[resources]` compile into the programs of its rows, and not into a PE image
another system loads, such as a UEFI application (2026.11.16.1). A platform whose runner is built for several systems
states the identity of each:

```toml
[platform]
runner = { cmd = ["okrun", "{}"], hosts = ["linux-x86_64", "freebsd-x86_64"],
           built-as = { "freebsd-x86_64" = "x86_64-freebsd-musl" } }
```

`mcpp pack --systems all` takes every system of the table, and writes a pair no
program is built for as not covered.

`mcpp new <name> --template platform` writes a platform package defining
`<arch>-<name>`. Reading a platform's manifest checks its statement against the
rows: a definition of a built-in row, or a row defined twice, is an error
wherever the platform is read; a provider that serves no row, and two providers
that serve one identity at one priority, are warnings of the platform's own
build. `mcpp why platform` lists the rows the platform defines and the
identities it serves, each with its provider and priority: in the platform's
directory its own, in a project the one its target selects (`--target`;
`--format json`).

### The package behind a toolchain (2026.12.20.1+)

A provider names its toolchain by family and version (`toolchain = "gcc@17.0.0-2026.12.19"`);
which package of the index that is for a row on a host is a toolchain payload entry.
A platform states its own with the keys of the engine's table
([20 — Toolchains](20-toolchains.md)):

```toml
[[platform.payload]]
name       = "toy-mingw-gcc"            # the package of the index
family     = "gcc"                      # gcc, llvm or msvc
serves     = ["aarch64-windows-gnu"]    # the rows it is the family's toolchain for
hosts      = ["linux-aarch64"]          # the machines it runs on; unset: any
frontends  = ["aarch64-w64-mingw32-g++"]
builds-for = "aarch64-windows-gnu"      # what a request naming it builds for
```

`name`, `family`, `serves` and `frontends` are required; `aliases`, `frontend-dir`
and `family-version` are as in the engine's table. A build that selects the platform
asks its entries before the built-in ones: the platform is the package's tier, above
the engine's data, and the built-in table ends in entries that serve every row.
Without the platform the built-in table answers as before. With the platform
selected and the package not installed, `--offline` refuses the build naming the
package (`toy-mingw-gcc@17.0.0-2026.12.19`).

## Inspecting a configuration

```sh
mcpp self env --target x86_64-openkal                 # toolchain, platform, tools, runner, and why runs are refused here
mcpp self env --target x86_64-openkal --format json
mcpp self env --host                                  # the host graph, its runner and tools once its build programs were built
mcpp toolchain list                                   # the PLATFORM column
mcpp toolchain install --target x86_64-openkal        # fetch and build what the target needs
```

`--message-format json` carries `platform` and `hostPlatform` in the `plan`
event and in `result.json` ([50](50-machine-output.md)).

## Refusals

| Reason | Cause | Remedy |
|---|---|---|
| `platform-not-a-platform` | the selected package has no `[platform]` | select a platform package, or `none` |
| `platform-target-unserved` | the platform does not serve the triple | build for one of its `targets`, or for the host row it names |
| `platform-tool-absent` | a program of the link or the seal is neither built nor found | name its package under `[target.'cfg(platform = "…")'.tools]` |
| `platform-version-group` | another version of a family package is in the graph, or no release of a series admits the build's requests | select the platform release of that version, or pin the group's version |
| `platform-phase-directive` | the plugin stated a directive the platform phase does not take | state it from the package's own build program |
| `lld-required-absent` | the platform links with `ld.lld` and the toolchain has none | use the platform's toolchain |

## Current limitations

- A platform states one value per field; a field that differs per architecture
  is written under `[platform.build.'cfg(arch = "…")']` for flags only.
- The host graph's platform is selected per run or per project; its default is
  the host conventions.
- `[host]` accepts `platform` only.
