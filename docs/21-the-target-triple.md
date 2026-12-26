# 21 — The Target Triple

**Reader:** someone building for a machine that is not this one.

**The question this chapter answers:** how is a target named, which targets are
supported and at what tier, and which build hosts can serve each.

**Not here:** how a manifest conditions on a target, which is
[22 — The Target Side](22-target-side.md), and targets with no operating
system, which are [40 — Bare-Metal](40-baremetal.md).

A target triple is written `<arch>-<os>` or `<arch>-<os>-<env>`. This chapter
states what each segment means, when the third may be declined, and why the
answer differs between two systems that mcpp supports at the same time.

## Two Systems, One Spelling

mcpp resolves the target side — the platform interface, the C library, the
compiler runtime and the C++ runtime — in one of two ways, and a project
usually uses one of them without choosing explicitly.

**The prebuilt system.** A toolchain payload is built for one target and
carries that target's C library with it. Selecting `x86_64-linux-musl` selects
the musl-gcc payload; selecting `x86_64-linux-gnu` selects a glibc one. The
triple's third segment is load-bearing at resolution time, because it is how
the payload is chosen.

**The build-time system.** The target side arrives as packages in the
dependency graph and is compiled from source by whichever compiler is running.
The third segment selects nothing, because the graph has already decided. This
is what [chapter 15](24-openkal-cross.md) describes.

The two differ in what the third segment *does*, not in how it is spelled. A
project does not declare which system it is in; the dependency graph decides,
and the build reports what it resolved.

## The Segments

| Segment | Content | Example |
|---|---|---|
| `arch` | instruction set | `x86_64`, `aarch64`, `riscv64`, `wasm32` |
| `os` | operating system, or `none` | `linux`, `windows`, `macos`, `ios`, `emscripten`, `none` |
| `env` | see below — it is a different axis per platform | `gnu`, `musl`, `msvc`, `android`, `elf` |

The architecture is spelled the GNU way. Three other spellings are accepted and
written in it when the triple is read, so a `[target.<triple>]` section and a
`--target` match whichever was used: `amd64` is `x86_64`, `arm64` is `aarch64`,
and MSVC's `x86` is `i686` (2026.10.5.3+; no LLVM tool accepts `x86` as an
architecture). `i386`, `i486` and `i586` keep their own meaning, because each
selects a different baseline CPU.

The third segment is the one that repays attention, because it does not name
the same kind of thing everywhere:

| Platform | `env` names | Values |
|---|---|---|
| `linux` | the **C library** | `gnu` (glibc), `musl`, `android` (bionic) |
| `windows` | the **object ABI** | `gnu` (Itanium C++ ABI), `msvc` (Microsoft's) |
| `none` | the **object format** | `elf` |
| `ios` | the **device or the simulator** | `sim` (simulator), absent (device) |
| `macos`, `emscripten` | nothing; the platform carries no segment | — |

`sim` is the one Apple row with a segment, and it names neither a C library nor
an ABI: a simulator build has its own SDK (`iPhoneSimulator.sdk`), produces its
own object, and takes `-mios-simulator-version-min` where the device takes
`-miphoneos-version-min`. Two targets, so two identities. Apple spells it with
a trailing `-simulator` on the OS segment and Rust with `aarch64-apple-ios-sim`;
both spellings parse here, and both canonicalise to `aarch64-ios-sim`.

`android` is a **C library** and therefore sits where `musl` sits, on a `linux`
OS. That placement is the whole of the modelling decision: the kernel *is*
Linux, so ELF, the `unix` family and `nasm -f elf64` are already right, and an
`os = "android"` would have made every one of them wrong by default and needed
a new answer at each site. What differs from `gnu` is bionic, the loader path
and the SDK — which is exactly what an `env` value is for.

On Windows the segment is frequently misread, because the word `gnu` suggests a
C library that is not there. Measured on an artefact built for
`x86_64-windows-gnu` over the build-time system:

| Observation | Value |
|---|---|
| imported libraries | `ntdll`, `KERNEL32`, `SHELL32` — no `msvcrt`, no `ucrtbase` |
| Itanium-mangled symbols (`_Z…`) | 4507 |
| MSVC-mangled symbols (`?…`) | 0 |

Nothing GNU is present: the compiler is clang, the linker lld, the compiler
runtime compiler-rt, the C library musl, the C++ runtime libc++, the platform
openkal. `gnu` is LLVM's label for the non-MSVC ABI, inherited from MinGW, and
clang requires that spelling to select the right internal toolchain. mcpp
cannot rename it.

### The object format is an axis, not a derivation

A triple's binary format used to be nothing at all: it was re-derived from `os`
wherever it was needed. `is_pe()` asked `os == "windows"`, artifact naming asked
again, the packer asked a third time. That is affordable while the answer has
two values.

`wasm32` is the first target in mcpp's vocabulary whose format is neither, and a
third value turns those derivations into an addition **at every such site** — and
a site that is missed does not fail. It silently answers ELF, because ELF is
what every `else` branch in the tree assumes. So the format is now one answer:

| target | format |
|---|---|
| `x86_64-linux-gnu`, `aarch64-linux-android`, `riscv64-none-elf`, `x86_64-openkal` | ELF |
| `aarch64-macos`, `aarch64-ios` | Mach-O |
| `x86_64-windows-gnu`, `x86_64-windows-msvc`, `i686-windows-msvc`, `aarch64-windows-msvc` | PE |
| `wasm32-emscripten` | wasm |

It is **not** the same question as "is there an operating system to link
against". A bare-metal RISC-V image is ELF with no OS; a wasm module has an
OS-like layer (Emscripten's POSIX emulation) and is not ELF. Merging the two
axes is the mistake this replaces.

## The wasm artifact contract

`artifact_naming`'s rule is the same sentence on every row: the executable is
*the file a runner executes*, named in the row's own convention. On
`wasm32-emscripten` that file is the JavaScript launcher — the file the
payload's `node` runs and a browser loads — so the row's convention for it is
`bin/<name>.js`, not the bare, host-borrowed name the row used before
mcpp 2026.9.12.3. Both authoritative build systems that target Emscripten fix
the same suffix for the same reason: Emscripten's own CMake toolchain sets
`CMAKE_EXECUTABLE_SUFFIX ".js"`, and Rust's `wasm32-unknown-emscripten` target
spec sets `exe_suffix: ".js"`.

| kind | file | notes |
|---|---|---|
| `bin`, `app` | `bin/<name>.js` | `bin/<name>.wasm` is an implicit output of the same link edge, staged with it. Any further file emcc writes with the same stem (`<name>.data` from `--preload-file`, `<name>.worker.js`, `<name>.wasm.map`) travels exactly when the link produced it |
| `lib` | `lib/lib<name>.a` | — |
| `shared` | refused, naming `-sSIDE_MODULE` | a wasm side module needs a link contract mcpp does not render |

A modularised Web program whose page calls an exported factory has no
program start: it states `main = false` on the Web row (2026.11.20.1+), and
mcpp links it with `--no-entry`, the row's `link-without-main`
([04 — `main = false`](04-mcpp-toml.md)). `-sMODULARIZE`,
`-sEXPORT_NAME` and `-sEXPORTED_FUNCTIONS` stay ordinary
`[target.'cfg(os = "emscripten")'.build] ldflags` entries; mcpp does not
interpret `ldflags`, so a `main` file that defines no `main()` linked with
`--no-entry` on its own `ldflags` line builds the same module.

The runner that executes `bin/<name>.js` comes from the payload descriptor
(`.mcpp-toolchain.json`), the project's `[target.<triple>] runner`, or a
dependency's `mcpp::runner(...)` — the same resolution order every row uses.
A `.js` file carries no shebang, so an emsdk payload installed before its
descriptor gained a `runner` field needs the index refresh
[chapter 20](20-toolchains.md) describes before `mcpp run` finds one.

## Declining The Third Segment: A Request Names A System (2026.11.9.1+)

A target written whole is an **identity**: the output directory, the cache key
and the subject of a `cfg()` predicate. A target that names only `<arch>-<os>`
is a **request**: it reaches every identity of that system, and the build takes
the first one whose **provider** -- the toolchain and the target side that
serve it -- is available on this machine (SPEC-016 §4).

```bash
mcpp build --target x86_64-linux      # x86_64-linux-gnu on Linux; -musl where no glibc payload is
mcpp build --target x86_64-windows    # -msvc with MSVC installed, else -musl (openkal-platform)
mcpp build --target aarch64-macos     # the Apple identity on macOS, else aarch64-macos-musl
mcpp build --target riscv64-none      # = riscv64-none-elf
```

The candidates are ordered by the providers' priorities (data the engine ships:
a system's own toolchain and C library first, openkal-platform next, other
conventions after), then by the rows' order. The report says which identity
was taken, and why when the first candidate is not available here:

```text
      Target x86_64-windows → x86_64-windows-musl
             msvc is not available on linux-x86_64
```

`mcpp why target [--target <t>]` lists the candidates in order with their
priorities and availability (`--format json` for scripts). A project changes
the order with `[target.<selector>.priority] <provider> = <n>`, or chooses a
built-in provider by name with `platform = "builtin:<name>"`. A written
identity is never replaced: `--target x86_64-linux-gnu` builds that identity or
is refused naming what is missing. `mcpp.lock` records the identity each
request was given, and `--locked` refuses a build that selects another.

A declared compiler family keeps the providers that pair with it, also when
none of them is available here (2026.12.20.1+): the candidate taken is then the
first that pairs with the family, and the refusal lists every candidate with
the reason it is not available (`host-cannot-serve`). A toolchain named by path
(`path:<dir>`, `{ path = … }`) is not refused for that reason: like
`[target.<triple>] toolchain`, it is a toolchain the project supplies for the
target, so `--toolchain path:<dir> --target aarch64-windows-gnu` with Arm's GCC
in `<dir>` builds on a host the `mingw-gcc-aarch64` provider does not list.

When the dependency graph supplies the C library (`mcpp:c-abi`) and the request
names none, the identity is the C library's: `x86_64-linux` over a graph's musl
builds `x86_64-linux-musl`. A written segment the graph contradicts is reported
and kept.

### The Spelling To Use

**Under the build-time system, decline it.** The graph supplies the C library
and the runtimes, so the segment states a request that is not consulted. Under
this system `x86_64-windows` is not merely shorter than `x86_64-windows-gnu` —
it is more accurate, because nothing GNU is involved.

**Under the prebuilt system, write it when the choice matters.**
`x86_64-linux-musl` and `x86_64-linux-gnu` select different payloads and produce
different artefacts. Writing the segment is how that choice is made.

**On Windows, write `msvc` when Microsoft's ABI is wanted.** `gnu` is the
default fill, and `msvc` is a different object ABI rather than a different C
library, so the segment is meaningful there in both systems.

## A Build That Requests No Target (2026.12.26.1+)

The target of a build is the first of `--target`, `[build] target`, the
configured default target, the target of the chosen toolchain, and this
machine. A toolchain has a target of its own where its name or its payload
states one: `musl-gcc` builds for `x86_64-linux-musl`, and GCC on Windows is
MinGW-w64's and builds for `x86_64-windows-gnu`. Every condition of the build is
read for that target, and so are the `[target.<triple>]` rows, the
`mcpp::target_*()` of a build program and the leg of a library package:

```toml
[toolchain]
windows = "gcc@16"

[target.'cfg(env = "gnu")'.build]   # selected on Windows: this toolchain builds for x86_64-windows-gnu
ldflags = ["-lws2_32"]
```

The `toolchain` that the row of this machine states is taken first: it stands
over `[toolchain]` and the configured default, and `--toolchain` over it. A row
of this machine that names such a toolchain says that the builds here are for
the toolchain's target. What the row states, and the tables written beneath it,
belong to these builds; the row the target has of its own applies after it:

```toml
[target.x86_64-linux-gnu]
toolchain = "gcc@16.1.0-musl"       # builds on this machine are x86_64-linux-musl's

[target.x86_64-linux-gnu.build]     # and these flags are theirs
cxxflags = ["-DSTATIC_BUILD"]
```

Earlier versions read the conditions for this machine where `--target` was not
written. A toolchain named by path and a compiler of this machine state no
target before they are asked; a build whose conditions depend on it names it
with `--target`.

## Target Sets (mcpp 2026.10.30.1+)

A `--target` whose first segment is a system word — `linux`, `macos`,
`windows`, `openkal`, `emscripten`, `ios`, `android`, `none` — names a **target
set**: every row of the target table with that system and environment that
this mcpp builds. The environment is completed as above (`linux` is
`linux-gnu`, `windows` is `windows-gnu`); `none` has no default and is refused.

| Set | Members (2026.10.30.1, openkal-platform 0.18.0) |
|---|---|
| `openkal` | `x86_64-openkal`, `aarch64-openkal` |
| `linux-musl` | `x86_64-linux-musl`, `aarch64-linux-musl`, `riscv64-linux-musl` |
| `linux` | `x86_64-linux-gnu`, `aarch64-linux-gnu` |

Every member must select the same platform; a set whose members select
different platforms is refused, and the message lists each member's. A command
acts once per member, each member a **leg**: `build` builds every leg, `run`
runs the first leg this machine reaches (its own architecture first), `test`
runs the legs it reaches and fails when none ran, and `pack` packs the legs
as [10](10-pack-and-release.md) describes. Reports and machine output name the
members, never the set. `[build] target` takes one target; a set belongs on the
command line and in `[pack] targets`. The rules are
[SPEC-015](specs/target-sets.md).

## The Build Report

The report heads with the target as written and resolves it to the compiler's
own spelling:

```
      Target x86_64-windows → x86_64-w64-windows-gnu
             kernel-abi        openkal        (openkal-windows@0.1.3, graph)
             c-abi             musl           (openkal-musl@0.3.3, graph)
             c++-abi           libc++         (openkal-llvm-runtime@0.1.2, graph)
```

Two diagnostics attach to the third segment, and which one applies follows from
the table above.

**Where the segment names a C library and the graph supplies a different one,
the build reports the disagreement.** The graph decides, so this is a report
rather than a refusal — the artefact is the same either way, and only the name
is inaccurate:

```
warning: the target name asks for the `gnu` C ABI and the dependency graph supplies `musl`.
       The graph decides, so the build below uses `musl` — the name is what is inaccurate,
       not the artifact. Drop the segment to say what is actually meant:
           --target x86_64-linux
```

**Where the segment names something else, the report says what.** A warning
would be wrong there: it would fire on every legitimate MinGW build and would
describe an axis the name never addressed. The gloss appears only when the
segment was written out, and names the ABI itself rather than any layer:

```
Target x86_64-windows-gnu → x86_64-w64-windows-gnu   (gnu selects the Itanium C++ ABI, not a C library)
```

That correspondence is to no row of the report, and the absence is the point.
The five layers record who **supplies** each layer; the segment names a
convention the **objects follow**, which several layers must agree on. Reading
it as `c++-abi libc++` is a second wrong answer, since libstdc++ sits on the
same ABI.

## Three Vocabularies, And The Reason They Differ

A triple is written by three parties that do not share a convention, and mcpp
translates between them. Knowing which one a string belongs to removes most of
the confusion the third segment causes.

### The shape

```
<arch> - <vendor> - <os> - <env>
```

Every field may be omitted and the compiler fills what is missing. `vendor` is
historical and carries almost nothing today — it is filled as `unknown` unless
the target has a reason to say otherwise:

```
x86_64-linux-gnu   →  x86_64-unknown-linux-gnu
aarch64-macos      →  aarch64-unknown-macos
```

A three-field spelling is a four-field one with a field elided, and which field
was elided follows from what parses.

The vendor field is any word (2026.11.21.1+), as GNU `config.sub` reads it: the
field after the architecture, when a system field follows, names whoever built
the compiler. A distribution's compiler reports its own (`x86_64-redhat-linux`,
`x86_64-suse-linux`), and that is `x86_64-linux-gnu`. The fields after it are
read strictly. A compiler named by path whose target mcpp cannot read is
reported as a degradation (`toolchain/triple`): the settings that follow the
target are not applied to that build.

A compiler's version is the one its driver states for machines: GCC's
`-dumpfullversion` (GCC 7 and later, else `-dumpversion`) and clang's
`-dumpversion`. The `--version` banner names the family; a distribution's banner
ends in its own release number (`(Red Hat 16.2.1-3)`), which is not the
compiler's version.

### GCC and clang do not select targets the same way

| | GCC | clang |
|---|---|---|
| target | fixed when the compiler was **built** | chosen at **run time** |
| how to ask | `-dumpmachine` | `-dumpmachine`, or `--target=` |
| to cross-compile | use a **different executable** | pass a flag |

Measured:

```
g++                     →  x86_64-linux-gnu       (emits nothing else)
x86_64-w64-mingw32-g++  →  x86_64-w64-mingw32     (emits nothing else)
clang++                 →  x86_64-unknown-linux-gnu, and --target= changes it
```

This is why the prebuilt system passes no `--target`: the payload's compiler
is named after the one target it can emit, and choosing a target means choosing
a payload. It is also why the build-time system needs only one compiler.

### MinGW names itself in the GCC convention

MinGW's own triple is `x86_64-w64-mingw32`:

| Field | Value | Reason |
|---|---|---|
| arch | `x86_64` | |
| vendor | `w64` | the project is `mingw-w64`, distinguishing it from the stalled original `mingw32` |
| os | **`mingw32`** | MinGW puts *itself* in the OS field |
| env | (absent) | three fields is the whole name |

The convention descends from autoconf's `config.guess`, where the OS field names
the target's runtime environment — and in the GNU toolchain's view MinGW *is* a
distinct environment, with its own headers, its own C runtime and its own
`configure` branches. The `32` is historical; `w64` is what says the name refers
to the 64-bit-capable project.

LLVM does not accept that view. It holds that the OS is `windows` and that MinGW
is one ABI environment on top of it, so it re-spells the name — measured:

```
x86_64-w64-mingw32  →  x86_64-w64-windows-gnu
x86_64-pc-mingw32   →  x86_64-pc-windows-gnu
```

```
GCC   x86_64 - w64     - mingw32 - (none)
                ^vendor   ^os
LLVM  x86_64 - unknown - windows - gnu
                ^vendor   ^os       ^env
```

**`mingw32` is split out of the OS field into `windows` plus `gnu`.** The
value `gnu` exists because LLVM needed a name for the half that was left over.
Its meaning is "the MinGW/Itanium ABI lineage" and it has never meant "the C
library is glibc" on Windows — the same word carries different duties under
different operating systems, and that is LLVM's vocabulary rather than mcpp's
invention.

### What mcpp keeps

| Vocabulary | Example | Read by |
|---|---|---|
| GCC / autoconf | `x86_64-w64-mingw32` | the prebuilt payload's compiler, by its file name |
| LLVM | `x86_64-w64-windows-gnu` | `clang --target=` |
| **mcpp** | `x86_64-windows-gnu` | the target table, the output directory, `cfg()`, a packed ABI tag |

mcpp's own form must map onto both. The arrow in the build report is that
mapping, from the third vocabulary to the second:

```
Target x86_64-windows-gnu → x86_64-w64-windows-gnu
       ^ mcpp                ^ LLVM
```

Keeping the third vocabulary separate is what lets mcpp name something LLVM
cannot. Measured on llvm 23.1.3 (2026-10-07; unchanged from the 22.1.8
reading), `windows` with a `musl` environment is accepted by the triple parser
and crashes the compiler:

```
clang++ --target=x86_64-pc-windows-musl -c t.cpp
    #5  llvm::MCWinCOFFStreamer::emitCGProfileEntry(...)
```

The crash is in the COFF writer: clang has decided the output is COFF and has no
Windows-musl path to configure the streamer with. Of the four non-MSVC Windows
environments it knows — `gnu`, `cygnus`, `itanium`, `musl` — the first three
compile and only `musl` dies, and the predefined macros show why the environment
was never modelled:

| Triple | Macros |
|---|---|
| `…-windows-gnu` | `__GNUC__` `__MINGW32__` `_WIN32` |
| `…-windows-msvc` | `_MSC_VER` `_WIN32` |
| `…-windows-musl` | `__GNUC__` `_WIN32` — **no `__MINGW32__`** |

So a musl C library on Windows cannot be named to clang, and must still be named
by mcpp, because mcpp's name answers a different question: **which C library**,
where LLVM's answers **which object ABI**. Both are needed and they are not the
same string.

## The Compiler And The C Library Are Two Axes

A target names a machine. It does not name who compiles for it, and it does not
name where its C library comes from — those are two further choices, and the
same target string means a different build under each.

**"From the payload" is not one payload.** It is whichever payload the
chosen compiler brings, and gcc and clang bring them differently: gcc has one
payload per target, with a triple-prefixed driver, while one `clang++` emits
every target it was built with. Measured on one host, one source:

| toolchain | target | driver that ran | c-abi | c++-abi |
|---|---|---|---|---|
| `gcc@16.1.0` | `x86_64-linux-musl` | `xim-x-musl-gcc/…/x86_64-linux-musl-g++` | musl | libstdc++ |
| `gcc@16.1.0` | `x86_64-windows-gnu` | `xim-x-mingw-cross-gcc/…/x86_64-w64-mingw32-g++` | gnu | libstdc++ |
| `llvm@23.1.3` | `x86_64-linux-musl` | `xim-x-llvm/…/clang++` | musl | libc++ |
| `llvm@23.1.3` | `x86_64-windows-gnu` | `xim-x-llvm/…/clang++` | gnu | libc++ |

clang does not reach into gcc's payload for a C library, and gcc does not reach
into clang's. Each brings its own.

### Choosing the other compiler means supplying the other C library

Each hosted row names a toolchain, and that name is a convention rather than a
capability: it answers *which payload supplies this target's C library*, so a
project that supplies one itself may name a different compiler. What it may not
do is name a different compiler and supply nothing.

```toml
[toolchain]
default = "llvm@23.1.3"        # x86_64-linux-musl's row names gcc
```

```
$ mcpp build --target x86_64-linux-musl
error: target 'x86_64-linux-musl' takes its C library from the 'gcc@16.1.0'
       payload, and 'llvm@23.1.3' has none here.
```

**Before 2026.8.26.1 this ran the whole build and failed at the link**, with
`crtbeginT.o (bare name — the linker cannot resolve it)` — accurate about the
symptom and silent about the decision. clang is retargetable and brings no C
library, so it reached for a gcc installation; on a machine that happens to have
a system one, the same spelling for `x86_64-windows-gnu` reached
`/usr/lib/gcc/x86_64-w64-mingw32/…` instead, which is worse than failing.

Adding the replacement is the whole difference:

```toml
[dependencies]
openkal-llvm-runtime = "0.1.3"   # → openkal-musl → openkal-<os>
[toolchain]
default = "llvm@23.1.3"
```

That is [`examples/06-openkal-cross`](../examples/06-openkal-cross), and it is
why the refusal names openkal in its own text.

**A bare-metal row's toolchain is not a convention, and neither is
`x86_64-windows-musl`'s** — no gcc payload emits a PE with a musl C library, so
those rows cannot be overridden at all. See [chapter 03](20-toolchains.md).

### And a dependency graph replaces that axis entirely

The same three targets, with `openkal-musl` and `openkal-llvm-runtime` in the
graph — measured the same way:

| target | kernel-abi | c-abi | c++-abi |
|---|---|---|---|
| `x86_64-linux-musl` | openkal (openkal-linux, graph) | musl (graph) | libc++ (graph) |
| `x86_64-windows-gnu` | openkal (openkal-windows, graph) | musl (graph) | libc++ (graph) |
| `x86_64-windows-musl` | openkal (openkal-windows, graph) | musl (graph) | libc++ (graph) |

**Look at `x86_64-windows-gnu` in both tables.** Its C library is `gnu` — the
MinGW CRT — when a payload supplies it, and `musl` when the graph does. One
target string, two different C libraries, and until 2026.8.24.6 mcpp had no way
to say which: the same `--target x86_64-windows-gnu` produced artefacts that
differed by 16.7× in size and named entirely different DLLs.

That is why `x86_64-windows-musl` exists as a separate name. It maps to the same
LLVM triple as `x86_64-windows-gnu` — LLVM cannot spell it — so the two are
indistinguishable to the compiler, and the whole difference is which C library
is in use. A payload for it does not exist on any host; its system can only come
from a dependency graph, which is what `toolchain list` reports as
`via dependency graph`.

### A declared environment can move the compiled triple, never the linked one (mcpp 2026.9.18+)

A `c-abi` package's `[c-abi]` block ([22 — The C Environment](22-target-side.md#the-c-environment-a-c-abi-package-presents-mcpp-2026918))
can change what `--target=` a COMPILE receives — `x86_64-windows-gnu` compiles
as `x86_64-pc-cygwin` when the graph's C library declares `presents =
"posix"` — without changing the triple this chapter is otherwise about. The
resolved triple (`mcpp toolchain list`'s spelling, the output directory name,
the `Target` report's head line, the LINK line) stays exactly what the graph
and the toolchain resolved; only the compiler's own `--target=` token, on
compile commands, is substituted, because that is the one place the
declaration's environment-identity macros and data model come from. A reader
who greps a `compile_commands.json` for `--target=` and finds a spelling this
chapter never lists is looking at exactly this — see docs/22 for what
triggered it and why.

## The Build Host Is A Third Axis

The two axes above — which compiler, and where the C library comes from — are
choices a project makes. The third is not: it is the machine the build runs on.

**The axis is the set mcpp ships for, and it is (os, arch) rather than os.**
`release.yml` publishes four host binaries:

| build host | release asset | CI runner |
|---|---|---|
| `linux-x86_64` | `mcpp-<v>-linux-x86_64.tar.gz` | `ubuntu-24.04` |
| `linux-aarch64` | `mcpp-<v>-linux-aarch64.tar.gz` | `ubuntu-24.04-arm` |
| `macos-arm64` | `mcpp-<v>-macosx-arm64.tar.gz` | `macos-14` |
| `windows-x86_64` | `mcpp-<v>-windows-x86_64.zip` | `windows-2022` |

**The two Linux hosts are not one host.** `x86_64-linux-gnu` needs the
host-native `xim:glibc` and `xim:linux-headers` payloads, which exist for the
host's own architecture only — so that row is reachable from `linux-x86_64` and
not from `linux-aarch64`, while `aarch64-linux-gnu` is served natively by
`linux-aarch64`. Collapsing them to `linux` would let one overwrite the
other's rows.

`aarch64-linux-gnu` has a second, cross arrangement (2026.11.12.1+): on
`linux-x86_64` the provider `glibc-sysroot` serves it from a base package
([22](22-target-side.md)). It stands below the musl entries, so `--target
aarch64-linux` is still answered by `aarch64-linux-musl` there and the whole
identity selects the glibc cross; `mcpp run` starts its artifacts through the
provider's runner ([41](41-devices.md)).

### Build hosts and the targets they serve

| target | tier | pin | linux-x86_64 | linux-aarch64 | macos-arm64 | windows-x86_64 |
|---|---|---|---|---|---|---|
| `x86_64-linux-gnu` | verified | — | payload | — | — | — |
| `aarch64-linux-gnu` | preview | `llvm@23.1.3` | base package | payload | — | — |
| `x86_64-linux-musl` | verified | `gcc@16.1.0` | payload | payload | — | payload |
| `aarch64-linux-musl` | verified | `gcc@16.1.0` | payload | payload | — | — |
| `riscv64-linux-musl` | preview | `gcc@16.1.0` | payload | — | — | — |
| `i686-linux-musl`, `i686-linux-gnu` | planned | — | planned | planned | planned | planned |
| `x86_64-windows-gnu` | verified | `gcc@16.1.0` | payload | payload | base | payload |
| `aarch64-windows-gnu` | preview | `llvm@23.1.3` | base | base | base | base |
| `x86_64-windows-musl` | preview | `llvm@23.1.3` | graph | graph | graph | payload |
| `x86_64-windows-msvc` | verified | — | — | — | — | system |
| `i686-windows-msvc` | preview | — | — | — | — | system |
| `aarch64-windows-msvc` | preview | — | — | — | — | system |
| `aarch64-macos` | verified | — | — | — | SDK | — |
| `x86_64-macos` | planned | — | planned | planned | planned | planned |
| `aarch64-macos-musl` | preview | `llvm@23.1.3` | graph | graph | graph | graph |
| `x86_64-macos-musl` | preview | `llvm@23.1.3` | graph | graph | graph | graph |
| `x86_64-freebsd`, `aarch64-freebsd` | preview | — | platform | platform | platform | platform |
| `x86_64-freebsd-musl`, `aarch64-freebsd-musl` | preview | `llvm@23.1.3` | graph | graph | graph | graph |
| `riscv64-none-elf` | verified | `llvm@23.1.3` | payload | payload | payload | payload |
| `riscv32-none-elf` | verified | `llvm@23.1.3` | payload | payload | payload | payload |
| `aarch64-none-elf` | preview | `llvm@23.1.3` | payload | payload | payload | payload |
| `x86_64-none-elf` | preview | `llvm@23.1.3` | payload | payload | payload | payload |
| `i686-none-elf` | preview | `llvm@23.1.3` | payload | payload | payload | payload |
| `thumbv6m-none-eabi` | verified | `llvm@23.1.3` | payload | payload | payload | payload |
| `thumbv7m-none-eabi` | verified | `llvm@23.1.3` | payload | payload | payload | payload |
| `thumbv7em-none-eabi` | preview | `llvm@23.1.3` | payload | payload | payload | payload |
| `thumbv7em-none-eabihf` | verified | `llvm@23.1.3` | payload | payload | payload | payload |
| `thumbv8m.base-none-eabi` | preview | `llvm@23.1.3` | payload | payload | payload | payload |
| `thumbv8m.main-none-eabi` | verified | `llvm@23.1.3` | payload | payload | payload | payload |
| `thumbv8m.main-none-eabihf` | preview | `llvm@23.1.3` | payload | payload | payload | payload |
| `armv7a-none-eabi` | verified | `llvm@23.1.3` | payload | payload | payload | payload |
| `armv7a-none-eabihf` | verified | `llvm@23.1.3` | payload | payload | payload | payload |
| `aarch64-linux-android` | verified | `android-ndk@30.0.16248370` | payload | payload | payload | — |
| `x86_64-linux-android` | verified | `android-ndk@30.0.16248370` | payload | payload | payload | — |
| `aarch64-ios` | preview | `llvm@23.1.3` | — | — | SDK | — |
| `aarch64-ios-sim` | verified | `llvm@23.1.3` | — | — | SDK | — |
| `x86_64-ios-sim` | verified | `llvm@23.1.3` | — | — | SDK | — |
| `wasm32-emscripten` | verified | `emsdk@6.0.9` | payload | payload | payload | payload |
| `x86_64-openkal` | verified | `llvm@23.1.3` | payload | payload | payload | payload |
| `aarch64-openkal` | verified | `llvm@23.1.3` | payload | payload | payload | payload |
| `i686-openkal` | planned | — | planned | planned | planned | planned |

`payload` a toolchain payload here produces it · `graph` no payload, but a
dependency can supply the system · `system` located on the machine, not
installed by mcpp · `SDK` the platform's own · `base` a base package the provider
names, installed from the index (2026.11.10.1+) · `platform` served by a platform the
project selects · `—` unreachable from this host · `planned` registered in the
vocabulary, nothing wired yet.

### The rule behind the columns

| target class | the build hosts that serve it | reason |
|---|---|---|
| `*-linux-musl` | Linux (any arch), Windows (same arch only) | the musl payloads are self-contained |
| `*-linux-gnu` | Linux, same arch only | additionally needs the host-native `xim:glibc` / `xim:linux-headers` |
| `x86_64-windows-gnu` | Linux and Windows by the gcc payload; every host by the MinGW-w64 base package | one identity, host-split at the distribution layer; the `mingw-llvm` provider serves it with clang and `xim:mingw-w64-sysroot` (llvm-mingw's target side: MinGW-w64 on UCRT, libc++, compiler-rt) where no gcc payload exists |
| `aarch64-windows-gnu` | every host by the MinGW-w64 base package under llvm; with a declared gcc, Windows on ARM64 by the `arm-mingw-gcc` payload | the `mingw-gcc-aarch64` provider (*2026.12.20.1+*) serves gcc there: Arm's GNU toolchain for Windows on Arm64, or another GCC of its own arrangement named by `path:` |
| `*-freebsd` | every host, through a platform | the rows are built-in; a platform names each identity's FreeBSD base package (`xim:x86_64-freebsd-sysroot`, `xim:aarch64-freebsd-sysroot`) and is selected with `[target.<row>] platform`, or by any selector the row meets (`[target.freebsd]`, `cfg(os = "freebsd")`); another platform package's provider does not compete with the chosen platform |
| `*-freebsd-musl` | every host, through the graph | openkal-platform's hosted part (0.28.0): openkal-musl over openkal-freebsd standalone, one static program; a request of `<arch>-freebsd` with no platform selected for it takes this identity (2026.11.10.2+), as `aarch64-macos` takes the musl identity on a host that is not a Mac |
| `x86_64-windows-msvc` | Windows | MSVC is located on the machine |
| `i686-windows-msvc` | Windows | the same; x86_64 Windows runs the programs (WOW64), and under clang 23 its `import std` builds at C++20 only ([20](20-toolchains.md)) |
| `aarch64-windows-msvc` | Windows | the same: the toolset's `Hostarm64/arm64` on an ARM64 machine, `Hostx64/arm64` from an x86_64 one *(2026.12.20.1+)* |
| `x86_64-windows-musl` | Windows by payload; anywhere by graph | no gcc emits PE+musl, and LLVM cannot spell the triple |
| `aarch64-macos` | macOS | the SDK is the machine's |
| `*-none-elf` | every host | clang and lld are cross-compilers by construction |
| `*-openkal` | every host | the same; the image is compiled for no operating system and runs on every system through `okrun` ([24](24-openkal-cross.md)); the target table selects `openkal-platform` for both rows ([35](35-platforms.md)) |
| `wasm32-emscripten`, `*-linux-android` | every host | the SDK ships its own sysroot and upstream publishes it per host; one archive serves every guest arch |

**A `—` is about payloads, not about possibility.** `host_can_serve` answers
"does a payload here produce it", and a dependency graph can supply the system
instead — which is why `x86_64-windows-musl` reads `via dependency graph` on
Linux and produces a real PE32+ there.

**And for the two Android rows the `—` on Windows is the INDEX's answer, so
`mcpp toolchain list` still shows them there.** Google publishes a Windows NDK
and it downloads; what it does not contain is the libc++ module surface
(measured: no `std.cppm` and no `std/*.inc`, against 110 on the other two
hosts), so `xim:android-ndk` declares no Windows table — an entry that can
never serve a module-first build is worse than none. The engine does not encode
that: which hosts an index serves changes without an engine release, and a
constant stating it here is what the wasm row's own history shows going stale.
A Windows user therefore sees the row, the pin resolves, and xim refuses with
`no payload for this platform` before anything is fetched, naming the package.

**Both Android rows are `verified`, by different vehicles.** An x86_64
artefact executes on the platform's own emulator. The device row's artefact runs
under qemu-user over the system image's own bionic, which is the route that
works from an x86_64 host -- the platform emulator refuses a foreign guest
(`QEMU2 emulator does not support arm64 CPU architecture`). A tier states that
an artefact was built and RUN; it does not state which emulator ran it.

**`aarch64-ios` is `preview`: CI builds and links it, and nothing runs it.** An
iOS device starts only a signed bundle, and no emulator runs the device row's
artefact. The row becomes `verified` when
`tests/e2e/1180_an_app_runs_on_an_attached_ios_device.sh` passes on a Mac with a
device attached: the bundle is signed, installed and started, its output and
exit status return, and its `.ipa` verifies ([41](41-devices.md)).

**Both `*-openkal` rows are `verified` (2026.11.8.1).** Every host builds both
rows, and each system runs the image of its own architecture: Linux and Windows
x86_64 run `x86_64-openkal`, macOS arm64 runs `aarch64-openkal`, with the
platform's C library and C++ run-time (`import std`). Test 1033 does this, and
`tests/e2e/host-requirements.tsv` requires it to pass on Linux, macOS and
Windows, so the claim fails CI when a system stops running images. Before, the
rows' run tests declared `llvm`, which only the Linux shards grant, and mcpp's
own CI ran images on Linux alone.

On these two rows, `kind = "app"` links as a shared library rather than as an
executable ([04 §2.2](04-mcpp-toml.md)) — the form `application_form` answers
for `env == "android"`, the same test `is_android()` uses.

### And CI measures every one of them

[`ci-target-matrix.yml`](../.github/workflows/ci-target-matrix.yml) runs on all
four hosts. Each scans every row it lists, twice — the payload alone, then with
`openkal-musl` + `openkal-llvm-runtime` in the graph — and compares against
[`tests/matrix/expected.tsv`](../tests/matrix/expected.tsv), which is keyed on
`(mode, host, target, compiler)`.

What a runner resolves as its own target is not what its name suggests:

| runner | host target it resolves |
|---|---|
| `ubuntu-24.04` | `x86_64-unknown-linux-gnu` |
| `ubuntu-24.04-arm` | `aarch64-unknown-linux-gnu` |
| `macos-14` | `arm64-apple-darwin23.6.0` — **ARM**, not x86_64 |
| `windows-2022` | `x86_64-pc-windows-msvc` — **msvc**, while a mingw gcc there targets `-gnu` |

Three of this chapter's criteria assumed the Linux coincidence and had to be
corrected on the other hosts.

**The cell count per host is not a constant.** It follows from what that
machine has installed, and the same runner has been measured with different
toolchains on consecutive runs. The comparison therefore asserts *the scan
produced rows* and *every row the expected table names was reached*, rather than
a total: a cell that vanishes because a payload was not restored is otherwise
indistinguishable from a cell that passed.

## The macros mcpp defines

`src/toolchain/predefines.cppm` is the specification and the implementation of
this table at once: the contract is data in that module, the emission is a
function beside it, and `tests/unit/test_predefines.cpp` asserts the two agree
in both directions. A macro emitted and unlisted, or listed and never emitted,
fails a build rather than drifting into a release.

| macro | when | owned |
|---|---|---|
| `__MCPP_TARGET_<OS>__` | one per build, spelt from the triple's `os` field | yes |
| `__OPENKAL__` | the resolved `kernel-abi` layer's interface name is `openkal` | yes |
| `__unix__` | the `[c-abi]` realisation supplies it where the toolchain would not | no |

**An engine should not define macros, and each row has to justify itself.** A
package states what it needs in its manifest and the engine answers by
RESOLUTION — `cfg(os = "windows")`, `cfg(c-abi = "musl")`, a capability, a
feature. That path is testable, reportable, and visible to a reader of the
manifest; a macro is none of those. Two justifications have survived:

1. **The source is not ours to edit** and asks in the preprocessor. Upstream C
   selects platform behaviour with `#if`, and no manifest key reaches inside a
   third-party `.c`.
2. **The reader is an installed header.** A package's own build defines can be
   spelled in its manifest, but a header it INSTALLS is read by an
   application's own compile, which those defines never reach.

**`__MCPP_TARGET_<OS>__` — the rule.** Defined for every target-side
translation unit, always, one per build. The spelling is the triple's own `os`
field, upper-cased, so `x86_64-linux-gnu` gives `__MCPP_TARGET_LINUX__`,
`x86_64-windows-gnu` gives `__MCPP_TARGET_WINDOWS__`, and `riscv64-none-elf`
gives `__MCPP_TARGET_NONE__`. The engine learns no operating-system name: a
target added to the triple parser gets its macro with no engine change.

*Allowed:* learning the target's operating system where the C environment
presented above it has suppressed the platform's own macros, and sizing a
record by the target's ABI. A Windows target presenting POSIX has no `_WIN32`
on purpose — while the calling convention is still Win64, which is what
`openkal-musl`'s `bits/setjmp.h` and `openkal-llvm-runtime`'s
`__libunwind_config.h` each size a record by.

*Forbidden:* selecting a header the manifest could select, or standing in for
`cfg(os = …)` in a package this project controls.

**It is defined always, not only where something is suppressed.** Conditional
emission would make its absence ambiguous: "not Windows" and "Windows, but
nothing hid its macros" would read the same. A macro whose absence means one
thing is worth one `-D`.

**Naming.** UPPER CASE, `__`-wrapped, words separated by `_`; the names mcpp
owns carry `__MCPP_`.

The convention in the wild splits by **what a name is**, not by who writes it.
A vendor or product name is upper — `__APPLE__`, `_WIN32`, `__MINGW32__`,
`__GNUC__`. A kind-of-system name is lower — `__linux__`, `__unix__`,
`__gnu_linux__`. Every row mcpp OWNS is of the first kind: it names mcpp, or
it names openkal. The kind-of-system question is answered by `__linux__` and
its family, which mcpp SUPPLIES rather than owns and which therefore keep
their lower-case spelling, for that exact reason.

The lower-case spelling shipped first, and the reasoning that produced it is
worth keeping because the mistake is easy to repeat: these names sit beside
`__linux__` in real guards, so matching it looked like consistency. **That
confuses adjacency with kind.** `__APPLE__` sits in those same guards and is
upper, because it belongs to somebody — as does every other name in them that
belongs to somebody.

The `__MCPP_` prefix is load-bearing, and it is a prefix rather than the whole
rule: a name mcpp owns means what mcpp says it means, while `__OPENKAL__` is
owned and names *openkal* rather than mcpp. The alternative — borrowing —
was tried. `__CYGWIN__` was left defined so that code needing "PE object
format, POSIX C environment" would have a name, and a 30-member measurement
found members reading it as *Win32 is available* and reaching `#include
<windows.h>`, which is what upstream means by it. **A borrowed name means what
the lender's history made it mean**, not what the borrower intended.

**That count was four and it is two** (corrected 2026-09-21 against the
re-measurement on the release that withdrew the name). `archive` (through xz)
and `sqlite3` read it; both cleared. The other two were grouped with them
because all four stopped at `windows.h`, and their guards differ: `c-ares`
reaches the header through `#ifdef HAVE_WINDOWS_H`, which this ecosystem's own
recipe defines in its Windows branch, and `mimalloc` no longer reaches a
header at all — it fails in the code generator on a builtin LLVM does not
implement for the substitute triple's OS. **Grouping by diagnostic is not
grouping by cause**, and a count collected that way overstates what a
withdrawal can fix.

`__unix__` is the exception that proves the rule: mcpp SUPPLIES it rather than
owning it, so it keeps the standard spelling and mcpp may not change its
meaning. Read it exactly as on any other POSIX system.

**Stability.** An entry here is a published interface, and withdrawing one is
SILENT: a `#if` selects the other branch and compiles, on a machine nobody is
watching. No mechanism available to a build tool makes that loud — a
preprocessor cannot be told to complain about a name it does not find.

So a withdrawal is never decided by reading. It is decided by **a measurement
that enumerates readers**, and what the measurement finds sets how many steps
the withdrawal takes. Both withdrawals this project has performed are on the
record, and they came out differently:

| withdrawn | readers found | steps |
|---|---|---|
| `__CYGWIN__` (2026.9.21.1) | four third-party members, plus six sites in the two headers this ecosystem installs | three: publish the replacement, move consumers, stop defining |
| `__mcpp_target_<os>__`, `__openkal__` (2026.9.21.2) | none — no source file and no manifest in any repository of this ecosystem | one |

The rule did not change between those two; the count did. The second row is
cheap for a reason worth stating: both names were invented here, so no
upstream code can be holding one, and the exposure was three days for
`__openkal__` and a single release for the target macro. A withdrawal argued
from anything other than a count is an argument this project has already got
wrong once.

## Custom Targets


A triple outside mcpp's table needs an explicit section, which is also how a
board declares facts no default can supply:

```toml
[target.riscv64-none-elf]
sysroot = ""
runner  = ["qemu-system-riscv64", "-machine", "virt", "-nographic",
           "-no-reboot", "-bios", "default", "-kernel"]
```

`sysroot = ""` selects the zero-libc tier: no C library on the compile line and
none on the link. An absent `sysroot` key is a different answer — it inherits
the target row's own default. See [chapter 13](40-baremetal.md).

## Reference

[chapter 14](22-target-side.md) for the five layers and who supplies them.
[chapter 15](24-openkal-cross.md) for the build-time system in full.
[chapter 03](20-toolchains.md) for the toolchain axis, which is separate: a
target does not determine a compiler.

## Current limitations

- A row at the `planned` tier is **registered in the vocabulary and nothing is
  wired yet**. Naming such a target is accepted by the parser and refused by the
  build, unless the build names a toolchain for it: `[target.X] toolchain`, or
  `--toolchain` (or `MCPP_TOOLCHAIN`, its statement in the environment;
  2026.11.13.1+).
- `host_can_serve` decides whether this machine can produce a target, and it is
  a different question from the tier. A target mcpp supports may still be
  unreachable from this host; the escape hatch is an explicit
  `[target.X] toolchain = "…"`.
