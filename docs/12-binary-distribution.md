# 12 — Distributing a Prebuilt Library

**English** | [简体中文](zh/12-binary-distribution.md)

**Reader:** a publisher who ships compiled artifacts rather than source.

**The question this chapter answers:** how do I ship binaries, and how does a
consumer's build decide whether one of them fits.

**Not here:** publishing source, which is
[11 — Publishing a Library](11-publishing-a-library.md), and the accelerator
field of a compatibility tag, which is
[42 — Heterogeneous Builds](42-heterogeneous-builds.md).

> Ship a library as **interface + prebuilt binaries** instead of as source.
> It applies to closed-source distribution, offline environments, and builds whose
> artifacts a build farm has already produced.
>
> Related: [10 - Packaging & Release](10-pack-and-release.md) covers bundling an
> *application*. [11 - Publishing a Library](11-publishing-a-library.md) is the
> source route.

`mcpp pack <library> --verbose` displays the compiler commands of the library
builds it runs (since 2026.12.7.1). Without `--verbose`, those builds retain their normal
output. A cached build that compiles nothing has no compiler command to display.

## Overview

`mcpp pack <target>` builds a library target and writes a directory that is an
**ordinary mcpp package** — a normal `mcpp.toml`, the interface a consumer must
compile, and the binaries it then links. Consumers use it exactly like any
other dependency. There is no new manifest section, no new archive format, and
no new resolution path.

```bash
mcpp pack mathkit                              # a static library package
mcpp pack mathkit-shared                       # a dynamic one (ELF, Mach-O, PE/MinGW)
mcpp pack mathkit --target x86_64-linux-gnu \
                  --target aarch64-linux-gnu   # one package, two legs
```

## What determines the package contents

`[targets.<name>].kind`, and nothing else:

| `kind` | `mcpp pack <name>` produces | `--mode` |
|---|---|---|
| `bin` | an application bundle (see [10](10-pack-and-release.md)) | the four depths |
| `lib` | a **static library package** | — |
| `shared` | a **dynamic library package** | — |

There is no `--lib` flag and no `--artifact static\|shared`. `kind` is already
where mcpp records what an artifact is; a flag would be a second place to say
it, and two places can disagree. A project that publishes both forms declares
both targets — which it must do for `mcpp build` to produce both anyway:

```toml
[targets.mathkit]
kind = "lib"

[targets.mathkit-shared]
kind   = "shared"
soname = "libmathkit.so.1"
```

Run `mcpp pack` with no name and mcpp picks the only packable target, or tells
the candidates it found.

## The two interface modes

A package can carry both, and a consumer may use either or both.

```
mathkit-0.1.0-x86_64-linux-gnu-gcc16-libstdcxx16-c++23/
├── mcpp.toml
├── include/          ← TEXT interface: #include, never compiled
├── interface/        ← MODULE interface: the consumer compiles it
└── lib/<triple>/     ← the artifacts
```

| | `include/` | `interface/` |
|---|---|---|
| whose input is it | the preprocessor's | the **compiler's** |
| does the consumer compile it | no | **yes**, to get a BMI |
| what it constrains | the libc ABI | compiler, C++ stdlib, C++ level |
| trimmable | **no** — see below | **no**, it is computed |

`lib/` is keyed by **triple**, not by OS. MinGW and MSVC are both Windows and
produce `libfoo.a` and `foo.lib` respectively.

A **shared** package carries the library under *both* of its names: a consumer
links `lib<target>.so` and the loader then asks for the `SONAME`. A declared
`soname` makes those two different filenames, and shipping only the built file
links cleanly and then fails to start. A library that declares no `soname`
records its file name as its `SONAME` (mcpp 2026.9.14.2+), so its two names are
one file.

### The reason neither set may be trimmed

A **source** distribution of the same package puts every one of its
`include_dirs` on its consumers' include path. If a binary package shipped a
subset, the same library would have a different public surface depending on how
it was delivered. "Which headers are public" is already answered by the layout:
`include/` is public, `src/` is not. A private header under `include/` is a
project-layout mistake, not a packaging option.

### What a package gives its consumer (mcpp 2026.12.26.1+)

A project that uses a package is given what one that uses the source is given:

- every public header directory, merged into `include/` where their file names
  are distinct and otherwise kept apart as `include/`, `include-2/`, …, and the
  directories searched after the system's as `include-after/`. A directory that
  holds sources, as the project root does, contributes its headers and the files
  they include, never its translation units. Where a header includes with quotes
  a file outside its directory, as a forwarding header does
  (`#include "../../lib/x.h"`), the files keep their places relative to one
  another below `include/`, and the package states each directory where it lies;
- the files a published module unit includes with quotes from its own directory
  or below (`#include "detail/names.inc"`), in `interface/` under the same path.
  A quoted include that leads out of the unit's directory is served by a header
  directory of the package, or the pack is refused;
- the system libraries the library links (`-l…`, `-pthread`) and its frameworks;
- the interface macros (`[defines]`), each with the value the package was built
  with. Another value is refused where the macro is an integer;
- the files the library places beside a program (`[runtime] deploy`), its licence
  for example, in `deploy/`, and the statement that places them;
- what the package states of its place in a graph: `provides`, `exclusive` and
  `requires` of `[package]`, where every leg states the same.

What a library package has no place for is named by the pack
(`pack/statement-not-carried`): the requirements of the machine in `[runtime]`,
the tools of a run (`when = "run"` in `[xlings.dependencies]`), and the
capabilities a feature requires. A project that
takes the package by `try-prebuilt` has them from the source's index entry.
A word of the package's link other than a system library and a framework is named
the same way; a program that links the package is linked without it.

The manifest also states, in `[distribution]`, what the package was made from
and what each leg requires: the C library's version as read from the objects
(`glibc >=2.34`), the C++ standard library and level, the MSVC toolset and CRT,
and the macOS deployment target. A leg packed only as a static library is
linked once more as a shared library, which is not published, to read the C
library's versions.

### Packing a package of an index (mcpp 2026.12.26.1+)

```bash
mcpp pack --from compat.zlib@1.3.2
```

`--from <package>@<version>` packs a library of an index instead of the
project's own. The package is resolved with the project's `[indices]` and built
from its own directory, with the manifest it carries or the one its index
descriptor states for the target of each leg; nothing is written into that
directory. `--features`, `[pack]` and the target name are read for that package. The result is written to the
project's `target/dist/`, and `[distribution]` states the index's identity and,
where the index entry has one, the source digest. A publisher of prebuilt
packages needs no copy of the source and no manifest of their own.

## Interface units included in the package

The **module closure of the lib root** — `src/<package-tail>.cppm` by
convention, or `[lib].path`; where neither is written, the file of the
conventional name that the package's build program generated (mcpp 2026.12.26.1+).
Whatever that unit's purview imports, transitively, is published; everything
else is not.

```
src/mathkit.cppm    export module mathkit;  export import :api;   → published
src/api.cppm        export module mathkit:api;                    → published
src/secret.cppm     module mathkit:secret;         ← implementation partition
src/impl.cpp        module mathkit;                                → withheld
```

`mcpp pack` prints both lists:

```
   Interface mathkit.cppm, api.cppm
    Withheld capi.c, impl.cpp, secret.cppm
```

**The second row is the one that matters for closed-source distribution.**

> **`.m.o` is not the rule.** An implementation partition produces a BMI and an
> object exactly like an interface unit does. Selecting sources by "does it
> produce a BMI" would publish `secret.cppm`.

If the published interface *does* import an implementation partition, a
consumer cannot compile it without that source — so `mcpp pack` stops:

```
error: the published interface imports mathkit:secret , which no unit in this
       build provides.
```

Restructure so the interface does not reach it, or make it an `export module`
partition and accept that its source is published.

### Public modules, and what `mcpp pack` and `mcpp build` report (mcpp 2026.9.28.3+)

A package's public modules are the lib root's module and what it re-exports
with `export import`, transitively (SPEC-008). They are what a consumer may
import; the published closure also carries what they import without
re-exporting, because a consumer needs it to build their interfaces. The
"Withheld" row lists every unit that is not published, including when the
package has no lib root. The three conditions below are warnings: a library may
implement itself in modules and publish only headers, and only its author can
state which it means.

| Condition | Reported by | Consequence stated |
|---|---|---|
| a `lib` target exports modules and has no lib root | `mcpp build`, for the package being built | `mcpp pack` publishes the library without a module interface |
| exported modules that the packed form does not ship | `mcpp pack`, naming each module | a consumer of the packed form cannot import them |
| the package being built imports a module of a dependency that has a lib root, outside its public modules; the dependency is not a member of the package's own workspace, whose members are built from source with it | `mcpp build`, naming the module and the public ones | the build succeeds from source and fails against the packed form |

## The compatibility tag

Every artifact records the toolchain it was built for:

```
x86_64-linux-gnu-gcc16-libstdcxx16-c++23      # a C++ module interface
x86_64-linux-gnu                              # an extern "C" interface only
```

`<arch>-<os>-<env>` then, when the interface is C++, `<compiler><major>`,
`<stdlib><major>`, `c++<level>`.

**A shorter tag is a real statement, not a missing one.** A library whose whole
interface is `extern "C"` constrains the libc ABI and not the C++ one, so it
publishes a triple and stops — and links into any compiler. Unnamed dimensions
are don't-care, so one tag per triple instead of one per triple per compiler.
Nothing to configure: the shape is the statement.

The `c++` level is compared as a **floor**, not for equality: building at a
higher level is fine, lower is not.

## Consumer-side build checks

Two things, both of which fail silently without a check:

**The interface still matches its binaries.**

```
error: acme.mathkit@0.1.0: 'interface' does not match what was packaged.
  recorded fnv1a:25b2cf2a79d71c40
  found    fnv1a:fe404d5be85118ff
```

This exists because the alternative was measured. Swap two `int` members of a
struct in a shipped interface — the Itanium ABI does not mangle field order —
and the consumer compiles, links, runs, and prints transposed data, with no
diagnostic from any tool. A digest cannot stop a publisher from shipping a
mismatched pair (only producing both in one command does that), but it does
catch the pair coming apart afterwards.

**The binaries were built for this toolchain.**

```
error: acme.mathkit@0.1.0: no prebuilt artifact matches this toolchain.
  your toolchain : x86_64-linux-gnu-gcc16-libstdcxx16-c++23
  published tags :
                   x86_64-linux-gnu-gcc15-libstdcxx15-c++23
  closest is x86_64-linux-gnu-gcc15-libstdcxx15-c++23, and it differs on:
    compiler  needs gcc15, this build has gcc16
    stdlib    needs libstdcxx15, this build has libstdcxx16
```

The tags it *does* have are part of the message: "not found" would send the
reader looking for a package that is already on disk.

The artifact checked is the one this build links (mcpp 2026.12.26.1+): the files
the package's link statement names are matched against its artifacts, and a
linked one whose tag refuses the toolchain is refused and named, even when
another artifact of the package would fit.

A package that states `[distribution]` is held to the ranges of the leg this build links (the C++ standard
library and its major version at least, glibc, the CRT, the deployment target), and not to the compiler it
was built with: a library built by GCC with libstdc++ links into a Clang build that uses libstdc++.
The C++ library is asked for by a leg whose interface is C++ — module units, or public headers of a library
that holds C++ objects, where one of them includes a header of the standard library — and by a static library
that holds C++ objects, whatever its interface: the program's link supplies what they use. A library of C, and
a shared library with a C interface, ask for none.
A program or test that states no `cxx_runtime` and links a packaged shared library with a C++ interface,
where that library itself needs the shared C++ run-time (`libstdc++.so.6`, `libc++.so.1`), takes the shared
C++ run-time, as it does for a shared library of its own build: a process has one C++ run-time. Where it
runs, the program then needs that run-time; `[build] cxx_runtime = "self-contained"` keeps a copy of its
own. A library that holds its own copy, or has a C interface, changes nothing.

## Consuming a package

Three spellings, one code path:

```toml
# a directory (copied directly to a colleague)
mathkit = { path = "vendor/mathkit-0.1.0-x86_64-linux-gnu-gcc16-libstdcxx16-c++23" }

# a private git repo
mathkit = { git = "ssh://git@internal/mathkit-dist.git", tag = "v0.1.0" }

# an index entry — identical in shape to a source package's
mathkit = "0.1.0"
```

Nothing about the consumer's manifest says "this one is prebuilt".

## Distribution packages

A library package can be handed to a package format provider the same way a
program's staged tree is:

```bash
mcpp pack mathkit --pkg-format deb -o target/packages/
```

One leg is staged at `target/dist/<name>-<version>-<tag>/` with `mcpp.toml`,
`mcpp-package.json`, `interface/`, `include/`, `lib/<triple>/`, the package's
license files under `share/licenses/<package>/`, the root `README`/`README.md`
and `[pack] include` files, and a sibling `.stage-manifest` recorded as
`closure = not-walked` with the library reason. In a second pass the graph is
prepared with that tree stated as the packed stage, the package declaring the
format submits its `role = "artifact"` action, and the action's terminal outputs
are the package. A provider that installs into distribution directories reads
those paths from `${mcpp.stage_dir}` — it decides the installation layout
(`/usr/lib/<multiarch>`, `/usr/include`, ...) and the package's architecture.
Several legs are staged as one tree at `target/dist/<name>-<version>/` for the
built-in containers; a provided format is refused for them.

`--pkg-format` takes one format for a library target: a list of containers,
`--pkg-format single-file` and `--pkg-format polyglot` are refused, since those
pack a program. A provided format is also refused for a library with more than
one leg before compilation, because a provider consumes one single-architecture
staged tree; the message gives the way out, either
`--target <triple> --pkg-format <name>` or a built-in container (`tar`, `zip`,
`dir`). The provided format set is the union of what every leg's graph
declares, so a format declared only on a second leg is found as well.
`--output <directory>/` writes each terminal output below it under its own name,
and `--message-format json` reports every reported artifact with the resolved
format — the command line's `--pkg-format`, else `[pack] format`, else the
built-in default.

### The index entry is written by a command (2026.12.4.1+)

A library package carries `mcpp-package.json`, as a program's package does:
each leg's triple, each file with its role (`library`, `interface`, `metadata`)
and digest, and, for a shared leg, its run-time lower bounds (the highest
`GLIBC_` version it names; the builder's GCC major when it names libstdc++).
The entry is written from the archive:

```bash
mcpp pack mathkit --pkg-format tar
mcpp emit xpkg --package target/dist/mathkit-0.1.0-<tag>.tar.gz --url https://example.org/v0.1.0
```

The entry takes the address and the sha256 from the archive, lists the systems
and architectures its legs cover, states each shared leg's lower bounds as
`deps`, and names the manifest with `mcpp = "mcpp.toml"`: a consumer's build
reads the rest from the package. Several legs are several `--package`
arguments, combined into one entry. A compiler is not written into `deps`; the
consumer states its own.

`emit xpkg` refuses, naming the file the user gave:

| Case | Reason token |
|---|---|
| an archive `mcpp pack` did not write | `not-a-package-of-mcpp-pack` |
| a library package an earlier mcpp wrote, without `mcpp-package.json` | `package-without-description` |
| `emit xpkg` without `--package` in a library package's directory | `emit-inside-a-package` |
| `--name` with a word that is not a package name | `package-name-form` |
| a package built with a toolchain named by path | `package-built-outside-the-ecosystem` |

A package built with a toolchain named by path holds for consumers that build
with the same toolchain; `mcpp pack` notes it, and it is delivered by `path` or
`git`.

### For build systems other than mcpp (2026.12.4.1+)

Each leg of a package with a header interface carries a pkg-config
description, `lib/<triple>/pkgconfig/<identity>.pc` (`<namespace>.<name>.pc`
with a namespace). Everything in it comes from the package's own link intent:

```
prefix=${pcfiledir}/../../..
includedir=${prefix}/include
libdir=${prefix}/lib/x86_64-linux-gnu
mcpp_abi=x86_64-linux-gnu-gcc16-libstdcxx16-c++23

Name: mathkit
Cflags: -I${includedir}
Libs: -L${libdir} -lmathkit
Libs.private: -lm
Requires.private: <the package's dependencies, by identity>
```

The staged shape is the contract a distribution format that reinstalls the
tree reads (SPEC-014 §6, §8.1): the tree's directories are `interface/`,
`include/`, `lib/<triple>/` (with `pkgconfig/` and `cps/`),
`share/licenses/<package>/`, the root release files, `mcpp.toml` and
`mcpp-package.json`; the `.pc` places `prefix=${pcfiledir}/../../..` and
`libdir=${prefix}/lib/<triple>`, and the `.cps` paths begin
`@prefix@/lib/<triple>/`, the one of the module list
`@prefix@/interface/`. A provider rewriting those paths validates the shape
and refuses a description that lacks it rather than installing staging paths.
It installs `interface/<unit>` files from the metadata's `role = "interface"`
entries into the distribution's module directory (for `dist-deb` and
`dist-rpm`, `/usr/include/<name>/`) and installs none of the package's own
`mcpp.toml` or `mcpp-package.json`. The normative form of the contract is
SPEC-014 §6 and §8.1.

`Libs.private` holds the `-l` words of the package's `ldflags`. The prefix is
relative to the file, so a consumer that uses the package by path reads it as
it is.

The entry `mcpp emit xpkg --package` writes installs through the index's
`xim.pkgindex.library`: it names the leg each system's environment is shown,
and the module moves the package into place, makes the leg's `.pc` and `.cps`
absolute and declares them. Its `deps` list the lower bound of the C library
and, for each dependency whose index entry states `mcpp_prebuilt`, that
package, at its version where the dependency compiles C++ and at that version
or later where it compiles C. A dependency without one is named by
`emit/no-prebuilt-dependency`. A package with two legs for one system and
architecture (two C libraries, two C++ libraries) shows the environment no
`.pc` and no `.cps`, which `emit xpkg` notes (`emit/two-legs-for-one-system`).

Images are the same file on every system, so one archive of them serves every
system their runner exists on, and the entry names it for each (2026.12.26.1+).
A system that has a library of its own in the package is given the archive that
holds it; pack that system's leg and the images together (`mcpp pack --target
x86_64-linux-gnu --target x86_64-openkal`). An image that provides interfaces to
the programs that open it, a plugin, is registered in the environment under
each of them, `lib/openkal/plugins/<interface>/<package>/`.

Beside it, each leg carries a CPS description,
`lib/<triple>/cps/<identity>/<identity>.cps`, from the same facts: one
component named after the package (`archive` or `dylib`, with the import
library as `link_location` on PE), `@prefix@/include`, the `-l` words as
`link_libraries`, the dependencies as requirements on their own components,
the leg's platform (`isa`, `kernel`, the C and C++ run-time vendors) and the
tag as `x_mcpp_abi`. Since mcpp 2026.12.30.1 it names the package's module
units in `interface/<identity>.modules.json` under a component of their own,
`modules`, and a package of modules alone has a `.cps`. CMake 4.3 and later finds
it with `CMAKE_PREFIX_PATH=<package>/lib/<triple>`, and a program links
`<identity>::<name>` for the headers or `<identity>::modules` for the modules;
[14 — The Common Package Specification](14-cps.md) states both directions. The
entry gives the `.cps` its absolute prefix and places it into the
environment's `usr/lib/cps/` with `relocate_cps` and `declare_cps`, as it does
the `.pc`. `[pack] descriptions` selects which of the two are written
(default both).

Three limits hold. The `.pc` describes the header interface: a package that
publishes only module interfaces has none, noted as
`pack/no-header-interface`. pkg-config and CMake have no ABI check: `mcpp_abi`
and `x_mcpp_abi` are readable, and the check is mcpp's alone. A static library's package does not carry its dependencies' binaries: a
consumer outside mcpp needs them and their descriptions in its environment,
noted as `pack/closure-not-in-package`; a shared library that links its
dependencies into itself carries the closure.

### Building inside a package is refused

```
error: … is a distribution package produced by `mcpp pack`, not a source tree.
```

Its `interface/` holds declarations whose definitions are in the archive beside
them. Building there compiles the declarations, produces a near-empty library
and reports success.

## One package, several targets

`--target` is repeatable. The generated manifest gets one conditional block per
leg, and the consumer's build picks its own:

```toml
[target.'cfg(all(arch = "x86_64", os = "linux", env = "gnu"))'.build]
ldflags = ["-Llib/x86_64-linux-gnu", "-lmathkit"]

[target.'cfg(all(arch = "x86_64", os = "linux", env = "musl"))'.build]
ldflags = ["-Llib/x86_64-linux-musl", "-lmathkit"]
```

Because selection happens in the **consumer's** build, where the resolved
target is known, a multi-target package cross-compiles correctly with no index-side or
installer-side support at all.

### Several C++ libraries (2026.12.26.1+)

`--toolchain` is repeatable, and `[pack] toolchains` states the publisher's set;
each target is built by each toolchain. Where the builds of one triple use
different C++ libraries, each lies under `lib/<triple>/<library>/` and is
selected by a condition on the layer:

```toml
[pack]
toolchains = ["gcc@16.1.0", "llvm@23.1.3"]
```

```
lib/x86_64-linux-gnu/libstdcxx/libmathkit.a
lib/x86_64-linux-gnu/libcxx/libmathkit.a
```

```toml
[target.'cfg(all(arch = "x86_64", os = "linux", env = "gnu", c++-abi = "libc++"))'.build]
ldflags = ["-Llib/x86_64-linux-gnu/libcxx", "-lmathkit"]
```

The shared forms of the two have one file name, so each leg states its own
directory in `[target.<selector>.runtime] runtime_search_dirs`, which is searched
first: a program that links the shared library loads that of its own C++ library.
An mcpp before 2026.12.26.1 reads the top-level list alone, and finds the first.

Two toolchains of one C++ library are refused: a consumer's build could not
choose between them. The toolchain of the older library is the one whose build
more consumers accept.

### The toolchain a leg is built with (2026.12.26.1+)

`mcpp pack` writes into the package's `mcpp.toml` what each leg requires of a build, read from the leg:

```toml
[distribution.legs."x86_64-linux-gnu/libstdcxx"]
built    = "gcc 15.1.0"
requires = ["libstdc++ >=15", "c++ >=23", "glibc >=2.38"]
```

A leg serves the versions it was built with and the later ones, and none before them. The oldest toolchain that
compiles the library therefore serves the most builds, and one leg for each C++ library of a target is enough.

| Range | Follows from | An earlier one is had by |
|---|---|---|
| `libstdc++`, `libc++` | the major version of the C++ library | an older GCC or LLVM |
| `msvc-stl` | the MSVC toolset Clang builds over | an older Visual Studio |
| `msvc` | the version of `cl.exe` | an older Visual Studio |
| `glibc` | of an archive, the release that first has every name it takes; of a shared library, the newest symbol version it was linked with | an older `sysroot` ([20](20-toolchains.md)) |
| `macos` | the deployment target | `[build] macos_deployment_target` |
| `c++` | `standard`, where the interface is C++ | an earlier `standard` |

`msvc-crt` is an equality: `/MD` and `/MT` do not mix.

- **The interface of modules is compiled by the publisher's toolchain first.** GCC 15 refuses a module interface that
  exposes a name with internal linkage of a header (`exposes TU-local entity`); GCC 16 accepts it, and is then the
  oldest GCC such a library is built with.
- **glibc.** The C++ run-time that a program links has a bound of its own, below which an older `sysroot` serves no
  build: 2.38 for libstdc++ of the index's GCC 15 and 16, 2.34 for libc++ of its LLVM 20 to 23. Over the headers of
  glibc 2.38 or later, a source compiled with `_GNU_SOURCE`, which GCC and Clang define for C++ on Linux, takes
  `strtol` and its family as names of glibc 2.38. The oldest glibc of the index is 2.34
  (`sysroot = "xim:glibc@2.34"`), for C and for C++ over libc++, both by Clang; the default one serves the rest.
- **A trial** uses the package from a project with the oldest and with the newest toolchain a leg states: the
  consumer's compiler compiles the interface.

### Both forms (2026.12.26.1+)

`--linkage static,shared`, or `[pack] linkage = ["static", "shared"]`, writes a
library in both forms in one pack. The archive lies in the leg's directory, the
shared library (and on PE its import library) in the leg's `shared/`. A
consumer links the archive; a dependency that states `linkage = "shared"`, or a
graph that states `[build] dependency_linkage = "shared"`, links the shared
library. `--linkage shared` alone writes only the shared library, of a
`kind = "lib"` target too.

The shared library of a `kind = "lib"` target, and of a package that `--from`
takes from an index, is named as a build that depends on the package names it
([04](04-mcpp-toml.md)): `mathkit` packs `shared/libmathkit.so`, and
`mathkit` of the namespace `acme` packs `shared/libacme_mathkit.so`. A library
packed over `acme.mathkit` was linked with a file of that name, and a program
that takes both packages holds it. A target the project states as
`kind = "shared"` keeps its own name, `lib<target>.so`; its `soname` is the name
it is loaded by in either case. The archive keeps the target's name.

> The blocks are `cfg(...)` and never a bare `[target.'<triple>']` key. Before
> mcpp 2026.8.18.1 the bare form was inert without an explicit `--target`, so a
> package using it would work in CI and silently drop its flags on a
> developer's machine. mcpp generates the spelling that means the same thing on
> every client.

## Dependencies

A static archive does **not** carry its dependencies' code, so the package
records them and the consumer resolves them:

```toml
[dependencies]
"compat.zlib" = "1.3.2"
```

What every leg has is stated there. What only some legs have, as a source that
writes `[target.'cfg(env = "musl")'.dependencies]` gives its musl leg, is stated
in `[target.<selector>.dependencies]` of those legs' targets, and the versions a
leg alone was made with in its `[distribution.legs]` table. A dependency with
another requirement or other features in two legs is stated for each. One that
asks features, or `default-features = false`, is written as a table with them
(mcpp 2026.12.26.1+).

A `path` or a `git` source is not recorded: it addresses the publisher's disk or a
commit, and republishing it hands the consumer an address that means something
else. Such a dependency is recorded by the version it is published under, where one
is stated beside it, as `mcpp publish` records it (mcpp 2026.12.26.1+):

```toml
acme.net = { path = "../net", version = "0.3.0" }    # recorded as "acme.net" = "0.3.0"
```

One that states none is left out, and `mcpp pack` says so where a consumer lacks its
modules or its code (`pack/dependency-not-named`). Its headers, where the library
shows them, are in the package.

A shared library holds the code of the dependencies it links, as its build does, and
needs them only where one is a library of its own: the project states
`linkage = "shared"`, or the platform's libraries serve the programs of other
systems (below).

A library built for a platform that adds packages for the C library and the C++
run-time, such as an image platform, does not list those packages: the
consumer's platform adds its own (mcpp 2026.12.26.1+).

## Libraries of image platforms (2026.12.26.1+)

For a target such as `x86_64-openkal`, `mcpp pack` writes a static or a shared
package that a consumer links and runs as written:

- the shared library takes the platform's name (`lib<name>.okso`); a `soname`
  written in the ELF form is reported and not used;
- the image exports the library's own functions, although the platform compiles
  with `-fvisibility=hidden` ([35](35-platforms.md));
- the shared image is stripped before it is sealed;
- the manifest names the image by its file, the consumer's seal is given it, and
  it is placed beside the consumer's programs.

### Programs of Linux, macOS and Windows use the image

Where the platform names a program for it ([35](35-platforms.md)), as
openkal-platform does, the package also carries an **interface**: headers or
modules of the library's own names, and sources that pass each call on to the
image. A library packed for such a target has both forms unless `--linkage` or
`[pack] linkage` states one, and the interface is made of the shared one:

```bash
mcpp pack mathkit --target x86_64-openkal --target aarch64-openkal
```

```text
  Generating the interface of mathkit's images for native programs
      Native complete on linux, macos, windows
```

The shared library of a `kind = "lib"` target then takes each dependency the
package names, and what that dependency uses, as an image of its own, so that a
process has one of each; a dependency the package cannot name is linked into it. A
target the project states as `kind = "shared"` holds all of them, for it is used
where nothing resolves dependencies: a plugin is one file that needs the run-time
alone.

One pair of images serves the programs of every system. The consumer writes the
dependency and nothing else:

```toml
[dependencies]
mathkit = { path = "third_party/mathkit-0.1.0" }
```

```text
    Prebuilt mathkit 0.1.0  openkal image, carried in the program
```

- **When it is used.** The package has no leg of the target; the interface is
  complete on the target's system; the build's compiler is one that compiles it;
  and every library below the package can be used the same way, so that a process
  has one copy of each. Otherwise the package is refused, with the reason.
- **What is compiled** is the interface, by the project's own compiler and with
  its own C++ library. The project needs no toolchain of the images' target.
- **Where the images are.** In the program, with the run-time they need, so the
  program is one file as before. With `linkage = "shared"` on the dependency they
  are files beside it, and `mcpp pack` takes them along.
- **What the interface lacks** is reported by `mcpp pack` for each system, and
  listed with its place and reason in `mcpp-package.json`
  (`interface.missing`). A package is not used on a system where something is
  missing.
- **What the headers do not say**, such as how many arguments follow in a
  variadic call, is stated in the library's metadata table `interface`:
  `[package.metadata.interface]` of its manifest, or `metadata = { interface = { … } }`
  in the images' platform block of an index descriptor
  ([11 — Publishing a library](11-publishing-a-library.md)). Most libraries need none:
  `mcpp pack` says what is missing. Its keys are those of the program that makes the
  interface; nothing else reads them, a build from source included.

The rules are SPEC-014 §4.10 and §6.1.

## Behaviour of older mcpp releases

**It builds against them.** Every key in the generated manifest already
existed, so an older client reads the package and links it. What it does not do
is run the two checks above — it has no way to know that `provenance =
"mcpp-pack …"` means anything.

That is a degradation, not a break, and it is the right direction. But it means
**the gate protects new clients only**, which belongs in the release notes of any
package published to a mixed-version audience.

## The package contents, and the deliberate exclusions

A published package must work on a machine that is not the publisher's. Two
steps enforce that, and both run on every artifact the packer stages.

### The build machine's loader paths are removed

A dev build bakes the toolchain's own directories into every shared object:

```text
DT_RUNPATH = <home>/registry/data/xpkgs/xim-x-glibc/2.44/lib64
           : <home>/registry/data/xpkgs/xim-x-gcc/16.1.0/lib64
           : <home>/registry/subos/default/lib
```

That is correct for a dev build and fatal for a package (issue #460), because
of one rule in the ELF loader: **an object that carries any `DT_RUNPATH` makes
the loader skip the entire inherited `DT_RPATH` chain when resolving that
object's own dependencies.** The consumer's `DT_RPATH` — payload, package
directory, SubOS farm, all computed on the machine that will actually run it —
is therefore not consulted, and the program dies with

```text
error while loading shared libraries: libstdc++.so.6: cannot open shared object file
```

**`$ORIGIN` is not the fix.** Measured on a real package with the build
machine's store made unreachable:

| state on the shipped `.so` | inheritance of the consumer's `DT_RPATH` | result |
|---|---|---|
| stale absolute `DT_RUNPATH` | no | fails |
| **no tag at all** | **yes** | **runs** |
| `DT_RUNPATH = $ORIGIN` | no | fails |
| `DT_RUNPATH = ""` | no | fails |

It is the tag's *presence* that disables inheritance, not its contents. So
`mcpp pack` removes the entry rather than rewriting it — and removing it is not
a compromise, it is the right answer: the consumer's own `DT_RPATH` is the same
closure, resolved where it means something.

The path *string* stays in `.dynstr`, unreferenced. `.dynstr` is tail-merged by
the linker, so a shorter live string can begin inside the dead one and deleting
those bytes cannot be shown safe; `patchelf --remove-rpath` leaves the identical
residue at the identical file size. **A guard for this must therefore read the
dynamic entries, never `grep` the file's bytes** — see
`tests/e2e/_elf_tag.sh`.

On Mach-O the packer reads `LC_RPATH` and warns when a package would carry one;
rewriting it (`install_name_tool -delete_rpath`) is not automated yet, because
no test in this suite produces a `.dylib` to measure the edit on.

### Debug information is removed

See [docs/10](10-pack-and-release.md) for the flags, the per-shape table, and
`--debug-symbols`. The rule that matters for a *library* package: a static
archive is only ever `--strip-debug`ed, because `--strip-all` removes the
archive symbol index and the consumer's link then fails with `archive has no
index; run ranlib to add one`.

### LTO intermediate code is not shipped (2026.10.5.2+)

A profile with `lto = true` compiles a packed static library's objects without
LTO: no `-flto` intermediate code, and no `/GL` objects on cl.exe. Such code is
readable only by the compiler release that wrote it, and a prebuilt archive is
consumed by other releases. The build reports this once and its summary reads
`+ lto (partial)`. Programs and shared libraries in the same build keep LTO.

## Current limitations

| | status |
|---|---|
| `kind = "lib"` (static) | every target, tested on all three |
| `kind = "shared"` on Linux/ELF | — the package carries both the link name and the SONAME, and no build-machine loader path |
| `kind = "shared"` on PE / MinGW (`*-windows-gnu`) | — the package carries the `.dll` **and** its import library |
| `kind = "shared"` on Mach-O (`*-macos`) | — install name is `@rpath/<file>`, so the `.dylib` relocates. `LC_RPATH` is reported, not yet rewritten |
| `kind = "shared"` on PE / MSVC (`*-windows-msvc`) | — mcpp generates the `.def`; see below |
| `kind = "shared"` on `*-musl` | a musl target links statically |
| one package carrying two ABIs for the same triple (gcc **and** clang) | leg selection is `cfg(arch/os/env)`; publish one package per ABI |
| shipping prebuilt BMIs | not attempted; BMIs are compiler-build-exact |
| bundling dependencies into the package | declare them instead (above) |
| consuming a package with **native `cl.exe`** | — via the neutral link intent; see below |

### Exports on the MSVC ABI

MSVC exports nothing from a DLL unless the source says `__declspec(dllexport)` or
a `.def` file lists the symbols. Without either, the import library comes out
empty and every consumer fails with unresolved externals for symbols that are
plainly in the object files. MinGW's linker auto-exports and hides this
entirely; lld-link's MSVC flavour does not, deliberately, because PE caps
exports at 65535.

mcpp generates the `.def` from the objects, which is what CMake's
`WINDOWS_EXPORT_ALL_SYMBOLS` has done since 3.4. It is a build-graph node whose
inputs are the same objects the link consumes, so the exported surface cannot
drift from what was compiled. Ordinary COFF objects are read directly. LLVM
bitcode inspection (unreleased source builds) uses the selected LLVM compiler
and the `llvm-nm` beside it; both FullLTO and ThinLTO are accepted.

**Two limits survive that no tool can remove**, and they are the same two CMake
documents for the same mechanism:

| | |
|---|---|
| exported **data** | the consumer still needs `__declspec(dllimport)` on its declaration; without it the linker reads a call thunk instead of the value |
| a class whose **vtable** is referenced | the whole class must be marked, e.g. in a delegating constructor of a class with virtual functions |

Both are answered by annotation, and **annotation wins**: an object that already
carries `/EXPORT:` directives — which is what `__declspec(dllexport)` emits —
makes mcpp write an empty `EXPORTS` section. Adding a list on top would export the
same names twice (`LNK4197`) and export everything else besides, replacing a
chosen public surface with all of it. Bitcode's `dllexport` storage class and
linker-option metadata express the same intent. Export intent is checked before
candidate enumeration. The per-target
[`windows_auto_export`](04-mcpp-toml.md#windows_auto_export--export-discovery-on-the-msvc-abi-mcpp-20261051)
key disables discovery, and [`exports`](04-mcpp-toml.md#exports--the-artifacts-published-symbol-set-mcpp-2026965)
narrows what it finds.

Past 65535 exportable symbols mcpp refuses rather than truncating. A truncated
export table links cleanly and then fails at whichever consumer needed the symbol
that fell off the end.

### A package's link flags are GNU-spelled

The generated manifest selects each leg with

```toml
[target.'cfg(all(arch = "x86_64", os = "windows", env = "msvc"))'.build]
ldflags = ["-Llib/x86_64-windows-msvc", "-lmathkit"]
```

Every driver mcpp uses accepts that — including clang on the MSVC ABI, which is
Windows' default here. **Native `cl.exe` does not**: it rejects `-L`. So the
package carries the same statement a second time, without a dialect:

```toml
[target.'cfg(all(arch = "x86_64", os = "windows", env = "msvc"))'.runtime]
link_library_dirs = ["lib/x86_64-windows-msvc"]
libraries         = ["mathkit"]
```

mcpp renders those as `/LIBPATH:` + `<name>.lib` or `-L` + `-l<name>` from the
target, so a `cl.exe` consumer links the package. They are not new vocabulary —
`[runtime]` has had both keys at the top level all along; this makes them
per-target.

**Both spellings are emitted, and a newer mcpp drops the leg's library
references rather than adding to them.** An older mcpp reads only the `ldflags`
and silently ignores the `runtime` block, so dropping the `ldflags` would leave
every older client with no link line at all; adding both would put `-L` back on
the `cl` command line, which is the thing being avoided.

One leg is deliberately left out of this: a **PE/MinGW shared** leg links with
`-L… -Wl,-Bdynamic -lmathkit`, and `-Wl,-Bdynamic` only works immediately before
the `-l` it enables — mcpp gives PE executables `-static`, which otherwise leaves
the linker in static-only mode where it refuses an import library. The neutral
form cannot say "switch link mode first", so that leg keeps the spelling that
works. It costs nothing: a PE/MinGW leg is not an MSVC-ABI leg, and `cl.exe`
never reads it.

Naming the file by path instead (`lib/<triple>/mathkit.lib`) is the spelling
every driver takes, and it does not work either: ninja runs link commands with
cwd = the output directory, and only the include-family prefixes (`-I`, `-L`, …)
are absolutized against the package root, so a prefix-less token is looked for
in the wrong place — `ld: cannot find lib/x86_64-windows-gnu/libmathkit.a`. A
manifest cannot carry an absolute path and stay relocatable.

The dialect-neutral channel does exist — `[runtime] link_library_dirs` and
`libraries`, which mcpp renders as `/LIBPATH:` + `name.lib` or `-L` + `-lname`
depending on the target — but only at the top level, and a package needs it
**per leg**. Measured: a previous mcpp reads `[target.'cfg(…)'.runtime]` without
complaint and silently ignores it. That is the wrong kind of tolerance for this
purpose — moving a leg's link flags there would leave every older client with no
link flags at all, so closing this properly means either carrying both spellings
(and linking the library twice on new clients) or giving these packages a version
floor.

### Implementation partitions

`mcpp pack` treats an implementation partition (`module M:part;`, no `export`)
as private: its source stays behind, its object ships inside the archive.

If the published interface *imports* one, the consumer cannot build the BMI
without that source, so it IS published — and `mcpp pack` says so:

```
warning: secret.cppm is an implementation partition, and the published interface
         reaches it — so its SOURCE is being published.
```

> Until mcpp 2026.8.18.1 the scanner recorded `module M:part;` as *requiring*
> `M:part` and providing nothing, so a file required its own name and the graph
> held no edge from the unit importing a partition to the unit defining it.
> Build order was unconstrained: GCC and macOS clang recovered through their own
> dependency scan, Windows clang failed with `failed to read compiled module`.
> Implementation partitions were unusable on Windows for this reason.

### Partitions whose kind cannot be determined

`[scan_overrides."<glob>"]` says which modules a file provides and has nowhere to
say whether the declaration carries `export`; a P1689 scanner may omit
`is-interface`. Either way the source is published — the consumer cannot build the
BMI without it — and `mcpp pack` reports which of the two situations applies:

```
warning: secret.cppm provides a module PARTITION and mcpp cannot tell which kind:
         the unit is declared in `[scan_overrides]`, which has nowhere to say
         whether the declaration carries `export`, …
```

> Until 2026.8.18.1 that arrived as "it is an interface" — the answer that
> produces **no** warning — so an implementation partition declared that way was
> published in silence. Publishing too few sources fails the consumer's compile
> and names the module; publishing too many ships private source and nothing
> fails at all. Unknown has to be loud.

## Verification scope

The e2e suite gates each test on host capabilities, so "the suite is green" and
"this ran" are different statements. What runs where:

| claim | linux | macOS | windows |
|---|---|---|---|
| layout, both interface modes, closure, the two gates, workspace root, named target, `sources = []`, bare-triple predicate | yes | | yes |
| multi-target package, two legs one artifact name (`gnu` + `musl`) | yes | *impossible* | — |
| multi-target package, two legs **two** artifact names (`msvc` + `mingw`) | — | *impossible* | yes |
| multi-target package crossing an OS boundary (a PE leg) | yes | — | — |
| CMake importing the modules of a package by its `.cps` | yes | — | — |
| PE shared library: build, pack, link, run | (wine) | — | — |
| Mach-O shared library relocating out of its build tree | — | yes | — |
| MSVC refusing `kind = "shared"` for the export reason | — | — | yes |
| a released mcpp consuming a package this one produced | local only | local only | local only |
| a packed `.so` carries no build-machine loader path, **and the guard can see the defect when it is put back** | yes | — | — |
| a stripped static archive still links; a stripped shared library still loads; `--no-strip` / `[pack] strip` / `--debug-symbols` from both sides | yes | — | — |
| the ELF editor on ELF32 and big-endian | unit test | unit test | unit test |

*impossible* is not a gap: a macOS host can serve exactly one target
(`host_can_serve`, `registry.cppm`), so a package with two legs cannot be produced
there at all.

The last row is honest about a real hole: each CI job bootstraps from a released
mcpp, but that entry is an xvm **shim**, and under the e2e suite's environment it
answers "not installed". So the static half of the old-client check (the generated
manifest uses no section a previous mcpp cannot read) runs everywhere, and the
real half — build against the package with the previous release — has been run by
hand, not by CI.

