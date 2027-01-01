# 22 — The Target Side

**Reader:** an author whose one manifest must serve several targets.

**The question this chapter answers:** how does a manifest say "only there", and
what may be conditioned that way.

**Not here:** the vocabulary of target names, which is
[21 — The Target Triple](21-the-target-triple.md), and the accelerator axis,
which resolves after the graph and is
[42 — Heterogeneous Builds](42-heterogeneous-builds.md).

A build must answer one question before it can emit a command line: where the
target's compiler runtime, platform interface, C library and C++ runtime come
from. mcpp resolves that question once, after the dependency graph is known,
and every later stage reads the single resolved value.

This document specifies the model, the rules that govern it, what a project
writes, and what a package declares.

## The Five Layers

The target side of a build consists of five layers.

| Layer | Content | Implementations |
|---|---|---|
| `compiler` | the program that compiles | `llvm`, `gcc`, `msvc` |
| `compiler-runtime` | the compiler's own runtime: integer and floating-point builtins, the unwinder | `compiler-rt` with `libunwind`, `libgcc` |
| `kernel-abi` | the platform interface, or its equivalent | `linux`, `windows`, `darwin`, `openkal` |
| `c-abi` | the C library | `glibc`, `musl`, `picolibc`, `ucrt`, `libSystem` |
| `c++-abi` | the C++ library and its ABI runtime | `libc++` with `libc++abi`, `libstdc++`, MSVC STL |

### Membership Criteria

A component is a layer when three conditions hold simultaneously: at least two
interchangeable implementations exist; it can be replaced independently of its
neighbours; and it stands in a definite "was configured for" relation to the
layer beneath it. A component failing any one of the three belongs to an
adjacent layer rather than to one of its own.

`compiler-runtime` is separate from `c++-abi` because the builtins are what a
C program requires. Treating them as part of the C++ runtime asserts that a C
program needs no integer division, and that assertion has already produced a
measured defect: a C program cross-compiled to macOS was asked whether a C++
runtime was present, answered that none was, and the link line consequently
retained the compiler payload's own `libc++`.

`kernel-abi` is unnamed on a conventional stack, where a C library issues
system calls or invokes platform entry points directly. Naming the seam is what
permits one C library implementation to sit above several platforms.

## The Four Origins

Each layer is supplied from one of four origins.

| Origin | Meaning | Known |
|---|---|---|
| `payload` | the compiler payload carries it | before dependency resolution |
| `prebuilt` | a named prebuilt payload supplies it | before dependency resolution |
| `graph` | a package in the dependency graph supplies it | after dependency resolution |
| `—` | nothing supplies it, and that is a statement | — |

Two origins are knowable before dependency resolution and two only after it.
The target side is therefore resolved exactly once, at the point where the
graph exists. Any earlier derivation is an inference about a fact that does not
yet exist, and independent inferences about such a fact do not agree.

An absent layer is an answer rather than a gap. A bare-metal target has no
kernel; a project that depends on no C library has no C library.

## The Rules

### One Supplier Per Layer

A C library, a platform interface and a C++ runtime are mutually exclusive
choices rather than additive contributions. Two suppliers for one layer is an
error, reported during resolution and naming both packages together with how
each entered the graph.

The failure mode motivates the strictness: selecting the wrong supplier does
not fail the link. It produces a program that runs and intermittently does not.

### Configured For The Layer Beneath

An implementation is usable only above the layer it was configured for. A
`libc++` build records that configuration in its `__config_site`; a `libgcc`
build is configured for GCC. The relation is declared rather than inferred —
see [`requires`](#requires) below.

Two consequences follow. The compiler payload's C++ runtime is eligible only
when the C library is also the payload's. A compiler runtime must belong to the
compiler's own family, since a build in which the two disagree resolves
`__udivti3` differently from every other link in the same program.

A graph that supplies the C library and no C++ ABI is refused at planning
(2026.11.27.1+). When the `c-abi` supplier comes from the graph, no package
supplies `c++-abi`, a unit imports the standard library module, the toolchain
has one, and the manifest states no `[build] cxx_runtime`, the plan stops with
`[layer-requirement]` before anything is compiled:

```
error: the graph supplies the C library (musl, acme.musl@1.2.5) and no package supplies the C++ ABI.
       The standard library module is compiled with the toolchain's C++ library, which is
       built against another C library.
       help: add a dependency that provides `mcpp:c++-abi`, or state [build] cxx_runtime = "host-coupled"
```

The remedy names the capability rather than a package: which package provides
it is a fact of the index. A toolchain with no standard library module for the
target is refused by the target's own reason instead (on a row whose loader
supplies the operating system: a C++ run-time inside the program). Before, the
standard library module's precompile failed inside the toolchain's headers
(`features.h` not found under GCC 16.1, `__config` under LLVM 23.1), and nothing
named the decision (mcpp#898).

### Cross-Origin Wiring

The engine wires two layers together only when they come from different
origins.

| Combination | Relation expressed by | Engine |
|---|---|---|
| both from `graph` | ordinary dependencies between packages | no involvement |
| both from `payload` | the payload is internally consistent | no involvement |
| one prebuilt, one from the graph | only the engine knows both addresses | wiring required |

Moving a layer from a prebuilt payload into the dependency graph therefore
removes engine work rather than adding it. This is the mechanism by which one
source reaches several platforms without an engine change.

### A Link Over A Graph-Supplied C Library Searches No Host Directory (mcpp 2026.9.26.1+)

When the `c-abi` layer comes from the graph, the library search of the link is
the graph's as well. On an ELF target linked by clang, the link receives
`--sysroot` naming an empty directory inside the build directory, which removes
every library directory the driver would otherwise derive from the host
(`/usr/lib`, `/lib` and their multiarch forms). The hermetic check then refuses
a `-L` that names a directory outside the toolchain store, the build directory
and the packages of the graph; `[build] allow_host_libs = true` lifts the
refusal.

A `-l` that nothing in the graph answers therefore fails with the linker's own
message, and mcpp adds a note naming the libraries. musl answers `m`, `rt`,
`pthread`, `crypt`, `util`, `xnet`, `resolv` and `dl` from `libc.a` itself and
installs an empty archive under each of those names; openkal-musl 0.19.2 ships
the eight archives, and the note names that release when every missing name is
one of them.

Before mcpp 2026.9.26.1 such a link searched the host's directories after the
graph's, so a `-lm` on `x86_64-linux-musl` linked the host's glibc objects into a
musl image without a diagnostic, and failed on other targets with an unrelated
message (mcpp#696).

### Layer Names Are Fixed, Implementations Are Not

The five layer names are a closed set compiled into the engine. The
implementations filling them appear in package manifests and in the index, and
in no line of engine code.

Layer names may be fixed because the layers are determined by the C and C++
build model and do not grow. Implementations may not, because growth is
precisely what they do: an ecosystem's combinations are the product of its
implementations while its packages are their sum.

## What A Project Writes

Layer names do not appear in a project manifest. A project expresses its target
side through three existing mechanisms.

### The Target Triple

`--target <triple>`, or `[build] target`. The OS field selects the platform
interface. The environment field states a request for a C library; it is a
request rather than the answer, and the resolved value is reported by the
build.

Omitting the field declines to state one: `x86_64-linux` asks for whatever
supplies that layer, and `x86_64-linux-musl` asks for musl. When the dependency
graph supplies a different one the graph decides, and the build reports that the
name is inaccurate together with the spelling to use instead. The request is
ignored rather than violated, so the artifact is the same either way.

### The Toolchain

`mcpp toolchain default <family>@<version>`, `[toolchain]` in the manifest, or
`[target.<triple>].toolchain` for one target. This selects the `compiler`
layer, which is the one layer no package may supply.

A target row may carry a convention — a toolchain whose payload supplies that
target's C library. The convention applies when the manifest states nothing for
that target AND nothing in the dependency graph supplies the target's system.
The second condition is knowable only after resolution, so the toolchain is
resolved there rather than before it.

### Dependencies

Every other layer is selected by depending on a package that supplies it. A
single dependency may supply several layers, and may bring further suppliers
through its own dependencies.

```toml
[dependencies]
openkal-llvm-runtime = "0.1"
```

## What The Build Reports

The build prints what it resolved. A manifest line states an intention that
goes stale when the packages beneath it change; a report states the outcome and
cannot.

By default the report lists only the layers the compiler payload did not
supply. A zero-configuration build resolves all five from one payload, and five
lines reading `(payload)` answer a question nobody asked.

```
      Target x86_64-linux-gnu
```

```
      Target x86_64-windows-gnu → x86_64-w64-windows-gnu
             kernel-abi        openkal        (openkal-windows@0.1.3, graph)
             c-abi             musl           (openkal-musl@0.3.3, graph)
             c++-abi           libc++         (openkal-llvm-runtime@0.1.1, graph)
```

`MCPP_VERBOSE=1` lists all five. Diagnostics always list every layer the
decision rested on, including the ordinary ones, because an error that omits
its evidence cannot be checked by its reader.

Interface and implementation are separate columns. `openkal` is an interface
and `openkal-windows` an implementation of it; collapsing the two would conceal
why one source reaches several machines.

The source column reads `graph` for a package the project's graph supplied and
`platform` for one the target's platform added (2026.10.27.1+,
[35](35-platforms.md)); a platform's report follows on a `Platform` line.

## Closure Visibility

The five-layer report above answers "where does each layer come from"; it
says nothing about the OTHER packages in the graph — a dependency bound to
one platform's SDK is exactly as invisible to it as an ordinary one. Two
mechanisms close that gap (design 2026-09-18 §6).

**What counts as a platform dependency, precisely.** A package brings one if
and only if it says so — `provides = ["platform-sdk"]`, an ordinary,
unprefixed capability. Nothing here is inferred from header paths, link
flags or a dependency's `visibility`: inference would have exactly the
silent-typo failure mode the reserved `mcpp:` prefix exists to avoid for the
five layers, applied to a fact this engine cannot otherwise observe. [06 —
A platform SDK dependency stays private](06-features-and-capabilities.md#a-platform-sdk-dependency-stays-private)
is the pattern such a package's own manifest follows.

**The report.** A build's `Target` report gains a line naming every package
in the graph that declares `platform-sdk`, empty when none:

```
      Target              platform-deps     —
```

```
      Target              platform-deps     some.windows-headers@1.0.0
```

Printed under the same visibility rule as the five layers: only when there
is something to report, or always under `MCPP_VERBOSE`.

**The refusal.** `[build] platform-dependencies = "refuse"` fails the build
outright when the graph contains one — the machine-checkable form of "this
build is a closure entirely on its kernel-abi implementation and nothing
else":

```toml
[build]
platform-dependencies = "refuse"
```

The only accepted value is `"refuse"`; absent (the default) allows platform
dependencies, today's behaviour.

## What A Package Declares

### provides

A package supplying a layer declares it in the reserved `mcpp:` namespace.

```toml
provides = ["mcpp:compiler-runtime=compiler-rt", "mcpp:c++-abi=libc++"]
```

The grammar is `mcpp:<layer>[=<implementation>]`. The layer name is validated
against the closed set; a misspelling is an error rather than a silently
disabled behaviour. Names outside the prefix belong to the feature system and
pass through unexamined.

`mcpp:compiler` may be required but not provided. A compiler is a payload this
engine installs and drives, and the differences between families — flag
spellings, the module model, the BMI format, the driver configuration file —
are facts the engine must hold rather than data a package can describe.

### requires

`requires` is the symmetric half, and the mechanism by which the layering rule
is enforced without an implementation name in the engine.

```toml
requires = ["mcpp:compiler=llvm"]
```

A C++ runtime built from `libc++` sources is compiled, and its module compiled,
by Clang. That fact belongs to the package. The engine checks a relation it can
state generically — the named layer must resolve to the named implementation —
and reports a mismatch by naming both, which a table of families compiled into
the engine could not do for a family it had never heard of.

The check runs before compilation begins. The combination it rejects otherwise
fails inside the runtime's own headers, in a message naming a file the reader
has never opened and no decision mcpp made.

### Default providers (2026.11.9.1+)

A package that requires a capability states the providers it takes when nothing
else provides it, per target (SPEC-002 §3.6):

```toml
[package]
requires = ["mcpp:kernel-abi=openkal"]

[defaults."mcpp:kernel-abi=openkal"]
linux   = "openkal-linux@^0.25"
macos   = "openkal-macos@^0.25"
"*"     = "openkal-posix@^0.25"
```

A provider in the graph -- the consumer's dependency, or the package the
platform adds for its layer -- is used instead; otherwise the default whose
selector matches the target joins the graph as the package's dependency, and
the build reports it (`Default ... for ... of ...`). A selector that names the
target wins over `*`. The graph is the target's: a package only a build program
holds provides nothing to it, and the build programs' own graph chooses its
defaults when it is prepared (mcpp 2026.11.19.1+).

The same statement is the recipe for a package whose install hook compiles a
static library from source. The library is compiled against one C++ standard
library and cannot be linked into a program that uses another, and the store
directory it is installed into is keyed by package and version, not by that
choice. Such a package declares the implementation it was built for:

```toml
requires = ["mcpp:c++-abi=libstdc++"]
```

A project whose toolchain resolves another `c++-abi` is then refused, naming
both implementations, instead of failing at the link. The check runs once the
toolchain is resolved, which is after the dependency graph is installed, so the
install hook has already run; the hook receives the build's target but no
toolchain values ([32 — Authoring a Payload](32-authoring-a-payload.md)). It
must not build a different variant into the same store directory, because the
first consumer would then decide the variant for every later one.

### `requires` as a table, and on a target (mcpp 2026.10.26.1+)

An entry of `requires` may be a table:

```toml
requires = [{ layer = "mcpp:c++-abi=libstdc++", visibility = "private" }]
```

A string is the table with `visibility = "public"`. `private` states that the
requirement holds for this package's own code and does not cross its boundary:
the package's C++ runtime lives behind a C interface (an island, below). It is
accepted for the `c++-abi` layer only; on any other layer the manifest is
refused with `requires-private-layer`, because a second C library in one image
is two C libraries, not an island.

`requires` may also be written under a target selector, and the requirement set
is the union of `[package] requires` and every matching selector's, as for
`requires_abi`:

```toml
[target.'cfg(os = "linux")']
requires = [{ layer = "mcpp:c++-abi=libstdc++", visibility = "private" }]
```

An engine older than 2026.10.26.1 refuses the table form; a package that uses it
states the floor (`[build-dependencies.mcpp] version = ">= 2026.10.26.1"`, or
`mcpp = ">= 2026.10.26.1"` in an index descriptor).

A selector may name a layer, and the requirement then holds where that layer
resolved as named. It is checked once the layers are resolved and before
anything is compiled (mcpp 2026.11.3.1; an older engine does not check it):

```toml
# the compiler's runtime on PE under clang is the graph's (openkal-musl)
[target.'cfg(all(windows, compiler = "llvm"))']
requires = ["mcpp:compiler-runtime=compiler-rt"]
```

### observes: told of a layer, requiring nothing (mcpp 2026.12.13.1+)

A package whose build program describes the build it is part of, and which is
also built where nothing provides the layer, observes it instead of requiring it:

```toml
[package]
observes = ["mcpp:kernel-abi"]
```

Its build program reads what a requiring package's reads ([30](30-build-mcpp.md)):
`MCPP_KERNEL_ABI` (the implementation, `openkal`), `MCPP_KERNEL_ABI_PROVIDER` (the
package, `openkal-linux@0.28.0`) and `MCPP_KERNEL_ABI_INTERFACES`, each empty where
nothing in the build supplies them. Nothing is checked or added: no default
provider joins the graph, and a build without a provider is not refused. openkal
observes the layer for `openkal.buildinfo`, the constants of the implementation a
program was built over; a library built from the specification alone reads empty
values. The entry is the layer's name alone, and `mcpp:kernel-abi` is the one a
build program is told of; anything else is refused where the manifest is read.

### One C++ runtime per process (mcpp 2026.10.26.1+)

Two Itanium C++ runtimes — libstdc++, and libc++ with libc++abi — define the
same ABI names: `__cxa_*`, `__gxx_personality_v0`, the type information and
virtual tables of `std::exception` and its family, `operator new` and
`delete`. In one process's global symbol space they end up each serving half of
an exception (mcpp#838: thrown by one, caught by the other, and only
`catch (...)` matches), and `std::runtime_error` has a different layout in each.
No link line makes several images, two runtimes and exceptions that cross the
images reliable. So the engine holds a build to one of three modes:

| mode | when | the engine's obligation |
|---|---|---|
| **U, unified** (default) | the process has one C++ runtime, the one supplier of `c++-abi` (the compiler's payload, a target base, or a package of the graph) | a `requires` the build does not satisfy is refused before compilation, with the remedy |
| **I, island** | a component's C++ runtime lives only behind its C interface, and a package declares it with `visibility = "private"` | every condition below is verified; a build that fails one is refused |
| **H, host decides** | a Python extension, a JNI library, a host's plug-in: the target base states the `c++-abi` | the package follows the base |

An island stands when all of these hold:

1. the build has one C++ image: no C++ shared library among the root's targets,
   or the plan is refused with `[cxx-runtime-island]`;
2. one unwinder, `--unwindlib=libgcc`;
3. the foreign runtime comes after the build's own runtime on the link line —
   the engine places it there; a rule package does not write it into `ldflags`;
4. the island's objects reference no layout-dependent member of the collision
   set (the constructors, destructors and `what` of the `std::exception`
   family other than `std::exception` itself);
5. the linked image imports no ABI-layer symbol at a `GLIBCXX_*` or `CXXABI_*`
   version;
6. no type information the image references or defines is also exported by a
   shared library built on the foreign runtime — a typed `catch` across two
   runtimes never matches.

Conditions 4 to 6 are checked after the link and reported as
`[cxx-runtime-collision]`, naming the symbols. A foreign runtime is recognised
by type, never by a substring of the link flags: a runtime library named on the
link line (`-l:libstdc++.so.6`), or a shared library on it whose `DT_NEEDED`
names one (`libstdc++.so.*`, `libc++.so.*`, `libc++abi.so.*`). One that no
package declares is verified as an island; when it stands, the build proceeds
with a warning (the compatibility reading `undeclared-cxx-runtime`,
[51](51-supported-versions.md)), and when it does not, the build is refused.

A SYCL program is never an island: its units catch `sycl::exception`, which
`libsycl.so` defines and throws on libstdc++ (condition 6). It builds in mode U —
with gcc, or with llvm and a libstdc++ supplied by the graph:

```toml
[dependencies]
gcc.libstdcxx = "16.1.0"      # provides mcpp:c++-abi=libstdc++

[toolchain]
default = "llvm@22.1.8"       # selects the compiler only
```

With a graph-supplied libstdc++ under clang, the engine compiles with
`-nostdinc++` and the supplier's headers, precompiles `std` from its
`std-module`, links with `-stdlib=libstdc++` (the compiler runtime stays
`compiler-rt`, the unwinder `libgcc`), and gives build programs
`MCPP_CXX_STDLIB=libstdc++` and `MCPP_CXX_ABI_ROOT`, the supplier's root, so a
rule package points a second compiler at the same library. The contract is
[SPEC-002 §7](specs/target-side.md).

### The C Environment A `c-abi` Package Presents (mcpp 2026.9.18+)

A traditional stack never has to say this: the compiler payload's target
triple already implies the environment a C program compiles against. The
moment a package supplies the C library instead, that stops being true —
openkal-musl on `x86_64-windows-gnu` generates PE/Win64 code while
presenting a POSIX environment to source, because it is a musl port and
every `#ifdef _WIN32` in the libraries above it is asking the wrong layer.
The `[c-abi]` block is how the C library states, once, what it actually
presents — and only the package that supplies the layer may state it.

```toml
# openkal-musl's manifest
[package]
provides = ["mcpp:c-abi=musl"]

[c-abi]
presents   = "posix"        # posix | windows | none
data-model = "arch-default"  # arch-default | lp64 | llp64 | ilp32
wchar      = 32               # 16 | 32
builtins   = "iso"            # iso | platform (default platform)
```

**Who may declare it.** A package that writes `[c-abi]` without also listing
`mcpp:c-abi=<impl>` in `provides` is stating a fact about a layer it does not
supply, and that is always wrong rather than merely unusual — it is refused
at manifest parse time, naming the missing `provides` entry.

**The four keys, and their closed value sets.**

| Key | Values | Answers |
|---|---|---|
| `presents` | `posix` / `windows` / `none` | which environment-identity macros source sees (`__unix__` vs `_WIN32` vs neither) |
| `data-model` | `arch-default` / `lp64` / `llp64` / `ilp32` | how wide `long` is |
| `wchar` | `16` / `32` | how wide `wchar_t` is |
| `builtins` | `iso` / `platform` (default) | whether the compiler may assume the platform C library's own extensions |

`presents`, `data-model` and `wchar` carry no default: a block that omits one
of them is refused naming the missing key, because "absent" is not the same
statement as any of the three closed values could make. `builtins` alone
defaults to `platform`, today's behaviour. An unrecognised key or an
unrecognised value is always a parse error naming the key — never silently
ignored. **A package that declares no `[c-abi]` block changes nothing**: the
resolved target side, every compile command and every cache key are
byte-identical to a build before this feature existed.

**`presents` IS FROZEN AT THREE VALUES, AND IT ANSWERS NO QUESTION ABOUT
CAPABILITY.** It states which environment-identity macros source sees. It does
not state that any interface, any header or any path is available, and a
package that infers one from it has read a fact it was not given: a
POSIX-presenting environment on a Windows target has no `fork`, no `/proc` and
no `epoll`, and says so by the ordinary means — the definition is absent at the
link. The value set does not grow, for the reason openkal's own specification
gives for closing its core set (SPEC 0.14 §3.2): a name that describes a CLASS
of environment is falsified by an environment nobody had in mind, and openkal
withdrew the one such name it had shipped (`hosted`) within a release of
naming it. A fourth value here would be that name again. What a package needs
in order to know whether a capability is present is answered where the answer
first exists, at dependency resolution, by the interface enumeration below.

Three facts, kept separate, because none of them implies another: `presents`
picks the source branch, `data-model`/`wchar` pick the ABI. POSIX does not
imply LP64 (it is ILP32 on a 32-bit architecture), and LP64 does not imply
POSIX.

**Realisation.** Once the `c-abi` layer resolves to a package that declares
this block, mcpp turns the request into compiler configuration for every
target-side unit — the C library itself, the C++ runtime, the compiler
runtime's builtins, and every ordinary package in the graph — covering C,
C++ and assembly compiles, the dependency scan, and the `std` module
precompile alike. Assembly (`.S`/`.s`) needs its own broadcast channel to get
this: a `.S` unit's command line is assembled independently of a `.c`/`.cpp`
unit's (`mcpp.build.flags::CompileFlags::as`, not `::cc`/`::cxx`), and only
takes the `-D`/`-U`/`-I` words out of a package's C flags on purpose — a
`-std=` or `-O` token meant for the C compiler is meaningless to GAS — so the
realised environment tokens (`--target=`, `-f[no-]short-wchar`, and anything
`builtins = "iso"` adds) are broadcast a second time, verbatim, into that
narrower channel (found missing, and fixed, by the openkal-musl spike: a
`.c` unit in a package saw `_WIN32` undefined while a `.S` unit in the SAME
package — real code, like `okm_setjmp.S` and upstream libunwind's
`assembly.h`, selects register-save sets on it — still saw it defined). mcpp
holds one mapping table from request to triple and flags, generic knowledge
that names no C library:

| Target | Request | Realisation |
|---|---|---|
| Linux | `posix` / `arch-default` | the default triple already satisfies it |
| FreeBSD, NetBSD | `posix` / `arch-default` | as Linux: the ELF triple predefines `__unix__` and is LP64 with a 32-bit `wchar_t` (`<arch>-freebsd-musl`, a C library above openkal-freebsd) |
| macOS | `posix` / `arch-default` | one token, `-D__unix__` — Apple's clang predefines `__APPLE__`/`__MACH__` on its default triple, never `__unix__` |
| freestanding | `posix` / `arch-default` | the same one token, `-D__unix__`, for the same reason: nothing here defines it either |
| Windows | `posix` / `arch-default` | Cygwin-flavoured: `--target=x86_64-pc-cygwin` on the compile line only; plus `-D__MCPP_TARGET_WINDOWS__` (see the note below); `data-model` becomes LP64 as a consequence of the triple, not a separate flag |
| any | `builtins = "iso"` | turns off code-generation idioms that assume a platform C library — `-fno-builtin` on Apple targets, because the per-function spelling was measured to be a silent no-op for the one idiom that matters (`memset_pattern16` is an LLVM TargetLibraryInfo libfunc, not a clang builtin); see `src/toolchain/cenv.cppm` for the A/B and the measured cost |
| anything else | | refused, naming the target, the request and what is missing — never a silent downgrade |

**The macOS and freestanding rows are a correction, not the design's original
text (coordinator revision, caught by real builds within a day of
2026.9.18.1 shipping).** The rule realising `presents = "posix"` follows is:
the SAME observable fact on every target — `__unix__` defined, `_WIN32`
not — and targets differ only in what realising it COSTS. The original text
assumed macOS's default triple already presented it, the way Linux's does;
the verification probe (below) caught that assumption as false on a real
build — declared defined, measured undefined — which is precisely the class
of error that probe exists to catch. The original text also refused a
freestanding target outright for asking `presents = "posix"` at all, which
blocked a whole target (`riscv64-none-elf`, openkal-llvm-runtime) rather
than realising a fact this engine can in fact deliver: a freestanding target
starts with neither macro defined, exactly like macOS's default triple, so
the fix costs it the identical token. Known cost, left to the mcpp-index
30-member measurement to weigh: portable code written
`#ifdef __unix__ ... #elif defined(__APPLE__)` now takes the Unix branch on
macOS too, correct only if that branch is written to also be correct there.

**A compiler is refused only when the realisation actually needs a token it
cannot take — not merely because `[c-abi]` is declared.** `cenv::realise`
(above) runs first, as a pure function of the declaration and the target;
the Clang-only requirement is checked second, and only fires when the
resulting tokens are non-empty. openkal-musl's own declaration on Linux —
`presents = "posix", data-model = "arch-default", wchar = 32` — realises to
nothing at all (the first row of the table above), so GCC is accepted there
and the verification probe confirms it, exactly as it would for any other
empty realisation. The Windows case is unchanged: the Cygwin-flavoured
substitution is non-empty, so a non-Clang compiler is still refused there,
naming what it cannot do.

The Windows row is the flagship case: `x86_64-w64-windows-gnu` and
`x86_64-pc-cygwin` produce IDENTICAL machine code — same PE format, same
Win64 calling convention, same SEH — and differ only in what the
preprocessor sees and how wide `long` is. Realisation therefore touches only
the **compile** line; the **link** line keeps the triple the graph resolved,
because nothing about the object format changed.

**`__MCPP_TARGET_WINDOWS__` is defined here, and `__CYGWIN__` still is too
(2026.9.21.1; the name was spelt in lower case in that one release and
re-spelt in 2026.9.21.2, before it had a consumer).**

The substitution suppresses `_WIN32` on purpose — that is what presenting
POSIX means. But the **ABI did not change with the environment**: the calling
convention is still Win64 and the register save areas are still its. Two
INSTALLED headers in this ecosystem size records by that fact:

| package | header | sizes |
|---|---|---|
| openkal-musl | `port/include/bits/setjmp.h` | `jmp_buf` |
| openkal-llvm-runtime | `__libunwind_config.h` | `unw_context_t`, `unw_cursor_t` |

An installed header is read by an **application's own compile**, so neither
can use a package-private define. `__MCPP_TARGET_WINDOWS__` is mcpp's own
name for the question they ask — is this target Windows, whatever C
environment is presented above it — and being mcpp's own, its meaning is not
decided by anyone else's history. It is emitted only under this substitution;
an ordinary Windows build still has `_WIN64`.

**`__CYGWIN__` is still defined, and that is a sequence rather than a
decision to keep it.** The 30-member measurement settled that the borrowed
name costs members that stop at `#include <windows.h>`, reached through
`#if defined(_WIN32) || defined(__CYGWIN__)`. Upstream means *Win32 is
available* by it — sqlite3 lists it under `SQLITE_OS_WIN`. **A borrowed name
means what the lender's history made it mean**, not what the borrower
intended.

**The count was four and it is two** (corrected 2026-09-21). `archive`
(through xz) and `sqlite3` read the name; both cleared on the release that
withdrew it. `c-ares` and `mimalloc` were grouped with them because all four
stopped at `windows.h`, and neither was this name's doing: `c-ares` reaches
the header through `#ifdef HAVE_WINDOWS_H`, a macro mcpp-index's own recipe
defines in its Windows branch, and `mimalloc` no longer reaches a header —
it fails in the code generator with *Target OS doesn't support
`__builtin_thread_pointer()` yet*, which is a property of the substitute
triple rather than of any macro. **Grouping by diagnostic is not grouping by
cause.**

Withdrawing it was tried and broke the two headers above, which read it for
want of any other target-wide name. libunwind's `static_assert` failed
loudly; `setjmp.h`'s equivalent would not have — its own comment says *a
mismatch nothing reports until the record overruns*. So the withdrawal is
three steps, and each intermediate state builds:

1. 2026.9.21.1 defines `__MCPP_TARGET_WINDOWS__` as well — purely additive;
2. those packages read the new name, keeping `|| defined(__CYGWIN__)` so they
   build on both engines;
3. a later release stops defining the borrowed one.

Taking step three first would leave every **published** copy of those headers
falling to its `#else`: the wrong record size, reported by nothing.

**A `kernel-abi` provider's own units are INFERRED onto the platform boundary
— it never has to say so (mcpp 2026.9.18+, a mid-PR revision from the
openkal-musl spike).** A package that provides `mcpp:kernel-abi=<impl>`
(openkal-windows, say) has to see the platform's own environment — it
includes platform declarations and `_WIN32` must be true for it — and it
always will, by definition: such a package's whole job is to speak the
platform's ABI, so it can never be the package that wants the graph's
*presented* `[c-abi]` environment instead of the triple's own. mcpp does not
wait to be told this. Any package whose `provides` names
`mcpp:kernel-abi=<impl>` gets `c-environment = "platform"` as its default,
with no key of its own:

```toml
[package]
provides = ["mcpp:kernel-abi=openkal"]
# no [package] c-environment line — the boundary is inferred from `provides`
```

**Why inference and not just the flag.** The flag alone works; what it
cannot do is retroactively fix a package that has already shipped without
it. openkal-windows 0.8.0, openkal-macos 0.10.0, openkal-linux 0.13.0, and
every future kernel-abi implementation, get the boundary right — with no new
release and no coordinated version bump across repositories — because
`provides = ["mcpp:kernel-abi=<impl>"]` is the one fact they already state.
The failure this closes was measured, not hypothetical: openkal-windows,
compiled under the POSIX substitution like everything else in its graph,
got a 32-bit `wchar_t` from `-fno-short-wchar` while the Win32 calls it
makes hand back genuine 16-bit UTF-16 — a `wchar_t*` loop then read two
UTF-16 units as one code point. Making the boundary a default rather than a
manifest key a package must remember turns that failure class
unrepresentable rather than merely documented.

**Precedence: an explicit `c-environment` in the package's own manifest
always wins over the inference.** The inference only fills `cEnvironment`
when the package wrote nothing — a package that, after all, needs the
presented environment can still say so explicitly (there is no way today to
write "not platform" back, because `"platform"` remains the only value this
key accepts). The explicit key also stays the ONLY mechanism for §5.3's
other category — an ordinary package that is not the kernel-abi boundary but
still has platform-bound units of its own — where the author really is
making a choice mcpp cannot infer:

```toml
[package]
# an ORDINARY package, not a kernel-abi provider — the engine cannot infer
# this one; the author states it because platform-bound units are a real
# minority of what this package builds (design §5.3)
c-environment = "platform"
```

This is a boundary rule, documented rather than enforced by the engine
beyond the flag itself: the interface such a package exposes to the rest of
the graph must still cross in fixed-width types only (SPEC §5.4).

**Verification, not trust.** A declaration is checked, never trusted — the
same rule openkal applies to its own conformance claims. Once the tokens
above are known, mcpp compiles one syntax-only probe (`-E -dM`, a predefined-
macro dump — cheap, and it needs no execution, which matters because the
realised environment is routinely a cross target) with them and reads back
`__SIZEOF_LONG__`, `__SIZEOF_WCHAR_T__` and which environment-identity
macros are defined, comparing them against the declaration. A mismatch fails
the build and prints both the declared and the measured values. The result
is cached per configuration (compiler binary identity + exact flags), so a
build that resolves the same configuration twice pays for the probe once.

**The probe's command line selects the target, and for a freestanding target
it once did not (mcpp 2026.9.20.1).** Clang is one binary that emits every
target it was built with, so a command line naming no target answers for the
machine it runs on. A hosted cross target reaches the probe through
`--target=`; a freestanding target's selection travels with the ISA flags that
must accompany it, in the freestanding compile prefix, and the probe was never
given it. Every freestanding build therefore verified its declaration against
the build host: on a Linux host that host happens to satisfy `__unix__`
defined, `_WIN32` undefined and a 32-bit `wchar_t`, so the check passed for
the wrong reason; on a Windows host it reported `_WIN32` defined and a 16-bit
`wchar_t` and the build failed.

2026.9.18.3 read that Windows failure as the `--target=` substitution failing
to strip host predefines, and added a `hostStripMacros` list of `-U<name>`
tokens the caller prepended to the `-dM` command. Clang's predefines follow
the target rather than the host — `--target=riscv64-none-elf` reports
`__riscv`, no `__linux__`, and `__SIZEOF_WCHAR_T__` 4 on a Linux host — so
there was no substitution to fail. That list is removed, and its removal is
the point rather than a tidy-up: it deleted the one piece of evidence that
said the probe was measuring the wrong machine.

The assembly refuses the omission instead of each call site remembering not to
make it. `cenv_probe::assemble_argv` returns a refusal when a freestanding
target's argv selects no target, and accepts an argv with none for a native
hosted build, where the host IS the target and the absence is the decision
rather than its omission.

The matching defect on `__SIZEOF_WCHAR_T__` remains closed on the realisation
side, and independently of the above: `cenv::realise` always emits
`-fno-short-wchar` for `decl.wcharBits = 32` regardless of what a toolchain
would default to, so the compile produces the width the declaration states
rather than inheriting one.

**Which interfaces of a layer a package provides, and which it requires
(mcpp 2026.9.20.1).** A capability is present or absent, and a package needs to
be able to state what it needs before it is built. openkal's own specification
(0.14 §3.3) withdrew the one name it had given to a SET of interfaces
(`hosted`) on the grounds that a name describing a class of environment is
falsified by an environment nobody had in mind, and replaced it with
enumeration by the consumer, in the consumer's own package. mcpp carries that
enumeration for the `kernel-abi` layer:

```toml
# the implementation
[package]
provides = ["mcpp:kernel-abi=openkal"]

[kernel-abi]
provides-interfaces = ["openkal.abort", "openkal.stream", "openkal.memory",
                       "openkal.env", "openkal.time", "openkal.fs"]

# a consumer
[kernel-abi]
requires-interfaces = ["openkal.fs", "openkal.net"]
```

`provides-interfaces` may be stated only by a package that provides the layer,
the rule `[c-abi]` follows and for the same reason. `requires-interfaces` has
no such restriction: it is a statement about the package making it.

**The engine knows no member of either set.** The only operation performed on
them is a set difference, so a specification may add an interface without a
release of mcpp, and a misspelling produces a refusal naming the string rather
than a silently disabled check — a name that is not provided is missing
whether or not it exists.

**The question is answered at dependency resolution because that is the
earliest time it can be answered.** openkal SPEC 0.14 §6.2 tabulates three
times at which information about a capability becomes available and states
that each is the earliest at which it exists: resolution answers "may this
program be built against this implementation", the link answers "was an
interface used that the implementation does not provide", a property word
answers "how does it behave within an interface it provides". Source asking
the same question with `#ifdef` asks it during preprocessing, which is earlier
than any answer exists.

**A provider that states nothing is not a provider that provides nothing.**
A graph whose implementation carries no `provides-interfaces` builds
unchanged; the key postdates the packages, and the link still reports an
absence in the vocabulary it always did.

**It says so, though (mcpp 2026.9.21.2).** Three situations exist and two of
them build — the provider states a list containing the requirement, states a
list without it (refused), or states nothing at all — and until this note the
first and the third produced identical output:

```
        note kernel-abi interfaces: fakekernel@0.1.0 states none, 2 requirements unchecked
```

**A requirement nobody answered reads exactly like a confirmed one**, which is
the failure this closes: a consumer inspecting a green build could not tell
"checked and agreed" from "never asked". The note names the resolved
implementation, because a reader told only that something went unchecked
cannot act on it. It is absent whenever the provider does state its list, and
`tests/e2e/743` asserts both directions — without the second leg the first
would pass against an engine that printed the line unconditionally.

**What a C library does not supply (`[c-abi-absent]`, mcpp 2026.9.20.1).**
The set of names a C library supplies is not enumerable in a manifest — POSIX
has about twelve hundred — and enumerating it is the mistake §3.3 records
withdrawing. The exceptions are enumerable:

```toml
[c-abi-absent]
fork      = { form = "link" }
mprotect  = { form = "enosys", note = "openkal has no operation upon a mapping's protection" }
tcsetattr = { form = "accepted-no-effect", note = "the fields openkal does not name are not applied" }
```

`form` is required and closed. `link` is the shape openkal's own capability
model requires of an implementation (§6.1 calls a run-time report of
unsupportedness a defect); the other two are departures from it, and they are
named so that a departure is something that can be counted. mcpp reads the
list back when a link names one of the `link`-shaped entries, so
`undefined reference to 'fork'` arrives with the sentence that says whether it
is a defect or a limit of the environment this program was built for.

**Names a C library contains (`[c-abi-link]`, releases after 2026.12.31.2).**
A link that a platform drives with `ld.lld` has no library of a system, so a
library stated by name is either answered by the C library, supplied by the
graph, or refused (see [platforms](35-platforms.md)). Which names the C library
contains is data: the engine's table states musl's (`c`, `m`, `rt`, `pthread`,
`crypt`, `util`, `xnet`, `resolv`, `dl`), and the package that supplies the C
library may add its own:

```toml
[c-abi-link]
names = ["m", "pthread"]
```

Only a package whose `provides` lists `mcpp:c-abi=<name>` may write the table,
and it is top-level for the reason below.

**An engine that predates these keys, and why both tables are top-level.**
An older mcpp ignores an unknown TOP-LEVEL table and refuses an unknown MEMBER
of a table it knows --- the second is what keeps a misspelled `presents` from
silently disabling a declaration. Both new tables are therefore top-level, and
for `[c-abi-absent]` that placement is a measurement rather than a preference.

Written as `[c-abi].absent`, which reads better, every mcpp older than
2026.9.20.1 refuses the whole manifest on every target with `[c-abi] has no
member 'absent'`. Measured against the genuine published 2026.9.18.3 archive
--- the index floor at the time --- on the exact manifest openkal-musl 0.17.0
publishes. Everything this table does is diagnostic: it annotates a link that
has already failed, and no flag, link line or artifact depends on it. So an
engine that ignores it produces exactly the linker error it produces today,
while an engine that refuses it takes the package away entirely, and would
have forced the index floor up to this release --- taking the whole index
away from every client stopped below it, for a note they merely would not
have received.

The consequence for a package: adopting either table requires nothing of the
index floor, and a graph resolved by an older engine keeps building. What it
loses is the check and the note, which is the behaviour that release already
had. Writing `absent` inside `[c-abi]` is refused with a message naming the
top-level spelling.

**Fingerprint.** The realised environment participates in the build's
fingerprint (`compileFlags`, §92's field 7): two builds whose C library
declares `lp64` and `llp64` compile the same source into objects whose
`long` disagrees in width, so they never share an output directory, and
neither can reuse a cached object the other produced.

**The global build cache's key also covers it (mcpp 2026.9.18+, a mid-PR
fix, not the design's original text).** `~/.mcpp/build-cache/v1` — the
cache an ordinary dependency compile reuses across projects and across an
`mcpp` upgrade — is a SEPARATE mechanism from the build fingerprint above,
keyed per package from exactly the axes that reach that package's own
compile command line (`mcpp.build.cache_key`). The realised environment
reaches a package's command line entirely through an engine BROADCAST (the
same channel `targetSideUsage` and `-D__OPENKAL__` use, never the package's
own declared `[build] cflags`/`cxxflags`), so the key's own derivation had
to be told to read the broadcast, not only the declaration — found exactly
that way (coordinator report, openkal-musl spike): upgrading `mcpp` in
place, with the cache directory left in place, served objects compiled
under the OLD realised environment into an image built under the new one,
two C environments in one image, with no diagnosis at all. `fill_package_
config` now folds in `PackageRoot::privateBuild.cflags`/`cxxflags`/
`asmflags` — the post-broadcast values — alongside the package's own
declared flags, exactly as it already did for include directories.
`--cache=off`, or clearing the cache directory, was never a sign the key
was RIGHT; both routes bypass it entirely.

**This release also bumps the cache's epoch, orphaning every existing
entry — the first build after upgrading is cold.** A corrected key does not
by itself make an entry written under the old, wrong derivation safe to
keep: an entry is poisoned exactly when its recorded key and its actual
compiled inputs already disagreed, and the package MOST likely to still
show an unchanged key after the fix is the one this same revision newly
exempts from the realisation (a `kernel-abi` provider inferred into
`c-environment = "platform"`, above) — its `privateBuild.cflags` is now
empty, so the new key is computed from nothing, matching the OLD key, which
was also computed from nothing, while the object on disk was compiled WITH
the substitution. No cheaper check tells a pre-fix entry from a post-fix
one, so `mcpp.build.cache_key::kCacheEpoch` moves (2 → 3), which orphans
the whole cache unconditionally rather than trust a key equality that
cannot be trusted for exactly the entries that matter most.

**Store key — not yet closed, and here is exactly what that means (checked
against the code path that populates it, mcpp 2026.9.18+).** A package's
*install hook* CAN and does compile target-side code — object code, a
static library — and the shared store it installs into is keyed by package
and version only, the same gap [requires](#requires) already documents for
a C++ runtime selection. What makes this different from the build-cache key
above, and NOT something this PR could close the same way: an install hook
runs BEFORE the toolchain resolves, by a real ordering constraint, not an
oversight. `install_hook_env`'s toolchain fields are unconditionally empty
on the ordinary path — `prepare.cppm` resolves `tc` only *after* the
dependency graph installs, because resolving the target side can itself
depend on which package the graph turns out to supply a layer from (the
`c-abi` provider is a member of that same graph). A hook has no realised
environment to consult because, at the moment it runs, none has been
computed yet — there is nothing to pass it, not merely something mcpp
forgot to pass.

**The failure mode, plainly, not as a line in a gap table:** a hook that
compiles environment-sensitive C code (anything whose correctness depends
on `wchar_t` width, the data model, or which environment-identity macros
are defined) has no way to ask what this build realised, so it can only
compile against ONE assumption and hope every consumer shares it. A project
whose graph declares a `[c-abi]` that disagrees produces objects sized for
one `wchar_t` linked against headers sized for another, with **nothing
checking it** — the store records no environment for what it holds, so
there is no mismatch to detect, only a silently wrong link. This is the
identical shape the C++-runtime `requires` check above already accepts as a
documented limit, not a new one this PR introduces; `[c-abi]` inherits it
because it inherits the same store.

**What closing it for real would take:** either (a) a two-phase install —
defer any target-side compilation an install hook performs until after
target-side resolution, re-invoking the hook (or a second, later hook) once
an environment is known, which changes the install/resolve ordering this
whole codebase currently treats as fixed; or (b) extend the `c++-abi`
`requires`-shaped check's pattern to `c-abi`/`c-environment` — a package
states the environment its store artifact was built for, checked once the
toolchain resolves, refused on mismatch — which is designed (this section)
but not implemented in this PR. Until one of them lands, the interim
discipline is the same the C++-runtime case already requires: such a
package's install hook must not build more than one environment's variant
into one store directory.

### Standard Library Module Sources

A package that is a standard library states where its `std` module source is
and what that source requires.

```toml
[build]
std-module        = "llvm-generated/std.cppm"
std-compat-module = "llvm-generated/std.compat.cppm"
std-module-flags  = ["--no-default-config", "-nostdinc", "-nostdinc++"]
```

These keys belong to `[build]` because the module source is one of the
package's translation units: it is compiled with the package's include
directories and definitions. Membership of `[build]` also makes the flags
conditional, which a package supplying one C++ runtime over several C libraries
requires.

```toml
[target.'cfg(c-abi = "musl")'.build]
std-module-flags = ["-D_GNU_SOURCE"]
```

Declaring `std-module` without a matching `provides` entry is an error: the
package describes a library it does not supply.

The `[package]` spelling of these three keys remains accepted and is not
conditional.

### The Standard Library's Own Language Level (mcpp 2026.9.15.2+)

A package's units that neither provide nor import a module are compiled at the
standard the package states ([04 — mcpp.toml](04-mcpp-toml.md) §2.1), and a
package that provides the C++ layer (`hosted-standard-library` or
`mcpp:c++-abi=<impl>`) is the first that needs it: a standard library is built
at its own level and consumed at every other. libc++ is compiled at C++23
upstream, and libc++ 22's sources do not compile at C++20.

```toml
[package]
standard = "c++23"
provides = ["hosted-standard-library", "mcpp:c++-abi=libc++"]
```

The package's module units, the `std` and `std.compat` modules included, stay at
the graph's level, so no module is split. The level is appended to each covered
unit's own flags and therefore reaches the compile command, the dependency scan,
`compile_commands.json` and `mcpp emit build-database` alike. For a package that
provides the C++ layer the statement is also read from the spellings before the
key, `[language] standard` and a descriptor's `language`; a provider that states
none is compiled at the graph's level.

### Adaptation To The Resolved Target Side

A package supplying a layer frequently supports several implementations of the
layer beneath it. It queries the resolved target side rather than being told.

```toml
[target.'cfg(c-abi = "musl")'.build]
include_dirs = ["config/musl"]

[target.'cfg(c-abi = "picolibc")'.build]
include_dirs = ["config/picolibc"]
```

Requiring a feature selection for this would oblige a project to restate what
the target triple or its dependency graph has already established, and permit
the two statements to disagree.

**When a layer is supplied by the graph, the compiler no longer searches that
layer's host locations.** `mcpp.toolchain.hostflags` reads each layer's origin
and closes the corresponding driver search: a graph-supplied `c-abi` drops the
compiler's own C-library search path (`-nostdlibinc`), and a graph-supplied
`c++-abi` drops its C++ search path (`-nostdinc++`) — both independently of
whether the *other* layer is also the graph's, and of whether the toolchain
payload has a driver configuration file beside it *(2026.11.19.1+, mcpp#965)*. Before this, a package that
happened to compile only because a host header filled a gap the graph did not
would build on one machine and fail, differently, on another; the two
determined outcomes now are "found in the graph" and "not found", never "found
on this machine's copy of the SDK". A package adapts to this by the layer
predicate below, never by relying on what a host happens to have installed.

The predicate keys are the five layer names, and their values are the interface
names in the table at the top of this chapter — the same strings the `Target`
report prints. They combine with the triple keys under `all`/`any`/`not`:

```toml
[target.'cfg(all(linux, c-abi = "musl"))'.build]
cxxflags = ["-D_GNU_SOURCE"]
```

**A layer names the library, not the triple's env segment.** They coincide
for `musl` and diverge for `gnu`: on Linux that segment asks for glibc, and on
Windows it names the MinGW flavour of the toolchain, whose C runtime is the same
UCRT the MSVC flavour links. Both Windows payloads answer `ucrt` (the MSVC one
from 2026.11.10.2), so a package that needs the Win32 C runtime states
`requires = ["mcpp:c-abi=ucrt"]` once. The spelling is `c-abi = "glibc"`, never
`c-abi = "gnu"`; the request, as opposed to the answer, is `env = "gnu"` — a
different question (`docs/specs/target-side.md` §3.4).

**`env` and `c-abi` are not interchangeable.** `env` is what the triple
*asked* for; `c-abi` is what the graph and the payload *answered*. An
`openkal-musl` in the dependency graph supplies musl under an `x86_64-linux-gnu`
triple, and only `c-abi` sees that.

These predicates are available in `[build]` sections only. The target side is
resolved after dependency resolution, so a dependency selected by one would
form a cycle; `[target.'cfg(<layer> = …)'.dependencies]` is reported and
ignored rather than silently dropped. A package whose C libraries require
different dependencies is split per C library, or depends on the union and
selects sources in `[build]`.

A key mcpp does not know — a typo, or a predicate from a newer mcpp — is
reported as a schema warning and the section does not apply. It used to
evaluate to false in silence, which reads exactly like a section that correctly
did not match.

## Diagnostics

Five conditions are reported by the engine rather than by a compiler.

| Condition | Report |
|---|---|
| a required implementation is not what resolved | names both, and the command that selects it |
| two packages supply one layer | names both, and how each entered the graph |
| a layer has no supplier | names the layer, and the capability to depend on |
| the payload's C++ runtime sits above a foreign C library | names both, and the two ways out |
| the suppliers of the layers require one another in a circle (2026.11.10.1+) | names each package, the layer it supplies and the layer it requires; `layer-cycle` |

A message from a compiler or a linker about a target-side combination
indicates a missing diagnostic. The engine knows the combination is untenable
before any command line is emitted.

## Compatibility

Three provisions preserve existing manifests and existing builds.

The capability `hosted-standard-library` continues to denote the C++ layer. A
package carrying both spellings is one supplier, and the entry naming an
interface is the one reported.

The toolchain family spelling `openkal-llvm` normalises to `llvm`. It named the
same payload and carried a fact about the target side, which the model above
resolves from what packages declare.

An unknown name inside the reserved prefix is an error in the root project's own
manifest and a warning in a dependency's. The first is a misspelling the author
is looking at; the second is a manifest written against a newer engine, and
refusing it would mean the layer vocabulary could never be extended by a
published package. An unknown key elsewhere in a manifest is ignored.

That provision governs future engines only. A package declaring a layer name
still requires its consumers to run an engine no older than the release that
introduced the name.

## `[target.*]` — Platform-Conditional Dependencies & Flags

Scope dependencies and build flags to a platform with a `[target.<sel>]` table.
The selector `<sel>` has three forms:

| Selector | Meaning | Example |
|---|---|---|
| **bare OS alias** | a single OS / family — the concise, common form | `[target.windows]`, `[target.unix]` |
| **`cfg(...)` predicate** | a compound condition (arch / env / combinators) | `[target.'cfg(all(linux, not(arch = "aarch64")))']` |
| **exact triple** | one specific target (also carries `toolchain` / `linkage` / `sysroot` / `runner` / `min_api_level`; see [04 §2.7.3](04-mcpp-toml.md)) | `[target.x86_64-linux-musl]` |

A selector may carry platform-conditional **dependencies** and **build flags**:

```toml
# Concise bare-alias form — pull OpenBLAS and link it only on Windows.
[target.windows.dependencies]
compat.openblas = "0.3.33"
[target.windows.build]
ldflags = ["-Llib", "-llibopenblas"]

# cfg(...) for compound predicates (grammar: all/any/not over os/arch/family/env,
# plus barewords: `unix` and the name of a system).
[target.'cfg(all(linux, not(arch = "aarch64")))'.build]
cxxflags = ["-march=x86-64-v2"]
```

`[target.windows]` is exactly equivalent to `[target.'cfg(windows)']`. A bareword
is data rather than a list: `unix` is `family = "unix"`, and any other word without a
dash is `os = "<word>"` (`linux`, `macos`, `windows`, `freebsd`, or the system of a
row a platform defines). A row states its family (`family` in the row table), so
FreeBSD is of the `unix` family. A target triple always contains a dash, so a
bareword is never a triple. A word that names no row's system is reported, as an
unknown key is. Use the bare form for a single OS/family; use `cfg(...)` for arch/env
conditions and combinators. mcpp before 2026.11.10.2 reads only `linux`, `macos`,
`windows` and `unix` as barewords; a package read by such a release writes
`cfg(os = "<system>")` for any other system.

- **Keys**: `dependencies` / `dev-dependencies` / `build-dependencies` /
  `feature-deps.<feature>` (mcpp 2026.8.6.2+ — see [30 — build.mcpp](30-build-mcpp.md); the feature is
  registered unconditionally, only its dependency set is scoped), and
  `build` with `cflags` / `cxxflags` / `ldflags` / `sources` (mcpp 0.0.95+ —
  conditional source globs, e.g. gating `src/x86/**/*.asm` behind
  `cfg(arch = "x86_64")`; `!`-exclusion globs work here too), plus `flags` and
  `include_dirs` / `include_dirs_after` (mcpp 0.0.102+), plus
  `private_include_dirs` and `std-module-flags` (mcpp 2026.9.1.1+), and
  `runtime` with `frameworks` / `libraries` / `link_library_dirs`
  (mcpp 2026.8.29.1+; `frameworks` since 2026.9.12.3), and `targets.<name>`
  with `kind` (mcpp 2026.9.14.2+; see
  [`targets.<name> kind`](#targetsname-kind--a-librarys-form-on-one-row-mcpp-20269142)).
- **A sub-table that mcpp does not read is reported** (mcpp 2026.9.14.2+): a
  misspelled `[target.<sel>.dependecies]` is a warning naming the sections a
  `[target.<sel>]` table has, and `--strict` makes it an error.
- **A conditional declaration of a dependency replaces the unconditional one**
  (mcpp 2026.9.14.2+). On a row the selector matches, the declaration of an
  identity in `[target.<sel>.dependencies]` is the declaration of that
  identity, and the unconditional declaration does not apply there. A
  dependency that one row links differently is written twice, each time with
  its source:

  ```toml
  [dependencies]
  huxerui.huxerui = { version = "0.3.0" }

  [target.'cfg(env = "android")'.dependencies]
  huxerui.huxerui = { version = "0.3.0", linkage = "shared" }
  ```

  The same rule applies to `dev-dependencies`, `build-dependencies` and
  `feature-deps.<feature>`, and several matching sections apply in order of
  selector specificity, the most specific last and therefore winning: a
  triple after an OS, an OS after a family, with the selector text breaking a
  tie (SPEC-004 §3.1.1, 2026.9.28.2+; earlier releases applied them in the
  text order of their selectors). `mcpp why deps` names the table each request
  came from ([09 — Commands by Scenario](09-commands-by-scenario.md)). A table
  that writes options without a source, `huxerui.huxerui = { linkage =
  "shared" }`, declares a dependency on a package named
  `huxerui.huxerui.linkage`: mcpp reports the line with the dependency
  restated, and the resolution fails. An engine before 2026.9.14.2 keeps the
  unconditional declaration.
- **`runtime` is the dialect-neutral half of a link line.** `build.ldflags` is
  spelled the GNU way, and a native `cl.exe` rejects `-L`. These keys say the
  same thing without committing to a spelling: mcpp renders `libraries` /
  `link_library_dirs` as `-L<dir>` + `-l<name>` or `/LIBPATH:<dir>` +
  `<name>.lib` according to the target, and `frameworks` as
  `-framework <name>` on Mach-O rows, nothing on the others. They are the same
  keys `[runtime]` (§2.11 of [04 — mcpp.toml](04-mcpp-toml.md)) already has at
  the top level; this makes them per-target and invents no vocabulary. An
  entry here is appended after the top-level list, never a replacement — the
  way a manifest keeps `UIKit` off the macOS link and `AppKit` off the iOS one
  while sharing every framework both need at the top level. Any other
  `[runtime]` key is reported here and ignored, because the rest are not
  per-target.

  ```toml
  # Linked only on Windows, and spelled correctly for whichever compiler builds it.
  [target.windows.runtime]
  libraries = ["user32", "gdi32"]
  ```

  A predicate whose only content is this table is applied like any other. Until
  mcpp 2026.9.9.1 it was not: the block was parsed and then discarded unless
  something else appeared under the same predicate.
- **A relative search path in `build.ldflags` belongs to the package that wrote
  it.** `-L<dir>` and `-Wl,-rpath,<dir>` — here, in the top-level
  `[build] ldflags`, and from `mcpp::link_flag` — reach the link as absolute
  paths under that package's directory, also when a dependency's flags reach
  its consumer. An entry that begins with a token the loader expands is passed
  as written: `$ORIGIN` and every other `$`-token, and `@executable_path`,
  `@loader_path` and `@rpath` (mcpp 2026.9.14.2+).
- **What `build` accepts is exactly the set of *additive build inputs*** — the
  things that combine by appending and are consumed after the predicate is
  evaluated, which is the member list of `BuildInputs`. `linkage`, `target`,
  and the profile knobs are deliberately not among them: they are *inputs to*
  target selection (conditioning `target` on a predicate evaluated against
  `target` is circular), or they need override-rather-than-append semantics.
  A key outside the set is reported and ignored; the message lists the set it
  checked against, so it cannot drift from the check.
- **Evaluated against the resolved target** — the `--target` triple for a cross
  build, otherwise the host. So a native Linux build never even *downloads* a
  `[target.windows]` dependency.
- **Predicate keys**: `os`, `arch`, `family`, `env` — the triple's coordinates;
  `object-format` (mcpp 2026.11.13.1), the row's container (`elf`, `pe`,
  `mach-o`, `wasm`, `coff`), which a package selects by when what it needs is a
  convention every system of the container shares (the PE rows: the Microsoft
  x64 calling convention, COFF sections) rather than a system — and, from mcpp 2026.9.1.1, the five target-side layer names `compiler`,
  `compiler-runtime`, `kernel-abi`, `c-abi`, `c++-abi`
  ([22 — The Target Side](22-target-side.md)). `accelerator` is a key here too
  and is answered from this build's own `accel` — the backend names in
  `--accel` or `[build] accel` — so it is a membership test over a set, and
  `accelerator = "none"` is how a section says "this build named no backend"
  without enumerating the ones it is not. `interface` (mcpp 2026.11.13.1) is the kernel-abi
  layer's second answer: an interface its provider states in `[kernel-abi]
  provides-interfaces`, or, where the layer is the system itself, the system
  row's `interfaces` (mcpp 2026.11.23.1), compared by membership as `accelerator`
  is. A provider or a system that states no list provides every interface; a
  graph without the layer provides none. On `aarch64-ios` the answer for
  `openkal.process` is false: an application of iOS starts no program. A package selects its sources by what the implementation
  beneath it provides, and names no implementation:
  `[target.'cfg(not(interface = "openkal.fs"))'.build] sources = [...]`. Barewords `linux` / `macos` /
  `windows` / `unix` are sugar for the matching `os` / `family` test. A key
  outside this set is reported as a schema warning and the section does not
  apply — it used to answer false in silence, which is indistinguishable from
  a section that correctly did not match.
- **A resolved-layer predicate cannot select dependencies.** A layer is
  resolved *from* the dependency graph, so a dependency chosen by one would
  decide the answer it is asking for. `[target.'cfg(c-abi = "musl")'.dependencies]`
  is reported and ignored; the `build` inputs under the same predicate do apply.
  `accelerator` is not one of these (mcpp 2026.9.6.5): it is an input to the
  build rather than an answer from the graph, so
  `[target.'cfg(accelerator = "cuda")'.dependencies]` applies.
- **Precedence**: a more specific table applies later, so it wins: an
  exact-triple table over an OS table, an OS table over a family table
  (SPEC-004 §3.1.1). Multiple matching tables have their flags concatenated in
  that order, and their dependency declarations applied in it. Conditional entries
  are appended **after** the unconditional `[build]` ones, so under GNU
  "last flag wins" a conditional rule overrides a broader unconditional one.
  That is what makes a per-OS **removal** expressible:

  ```toml
  [build]
  flags = [{ glob = "third_party/zlib/**", defines = ["HAVE_UNISTD_H=1"] }]

  # clang-MSVC has no <unistd.h>: undo the base define, add the windows one.
  [target.'cfg(windows)'.build]
  flags = [{ glob = "third_party/zlib/**",
             defines = ["NO_FSEEKO"], cflags = ["-UHAVE_UNISTD_H"] }]
  ```

- **A conditional `flags` entry that does not match the current target does not
  exist at all**, so it cannot produce a "glob matched no source file" warning.
  One manifest can therefore carry all three OSes' flag tables without any of
  them generating noise on the other two — the same way an inactive feature's
  entries simply are not there. A zero-hit glob in the *unconditional* table
  still warns, because there it is a real defect.
- **`toolchain` / `linkage` / `sysroot` are exact-triple only** — they describe
  one specific cross target, so put them under `[target.<triple>]` (above), not
  under a bare alias or `cfg(...)`.

### `sysroot` — the target's C library

`sysroot` (mcpp 2026.8.20.2+) overrides the C library the target table binds to
a triple, on the same axis as `toolchain` overriding the compiler pin: one names
the compiler a target resolves, the other names its C library, and both were
engine-only until a project had a reason to disagree.

```toml
[target.riscv64-none-elf]
sysroot = "xim:newlib-riscv@4.4"     # a different C library
```

```toml
[target.riscv64-none-elf]
sysroot = ""                          # no C library at all
```

**An absent key and an empty one are different answers.** Absent inherits the
target table's C library. Present-and-empty is the **zero-libc tier**: no C
library is resolved, no include or library path is added, and the link carries
only what the project and its dependencies supply. `#include <stdio.h>` stops
resolving. A kernel or a bootloader wants exactly that, and collapsing the two
cases would silently hand such a project the target's C library back.

The value is a package reference, a locator (`glibc@system`, `iphoneos@18.5`),
a table `{ path = "<dir>", provides = [...] }`, or the empty string
(2026.10.24.1+); a bare name is rejected when the manifest is parsed, because
accepting it would install nothing and then fail much later naming a missing
libc. A stated base is a supplier of `c-abi` under rule one: a graph package
that also provides `mcpp:c-abi` is refused, naming both. The payload's C++
runtime stays usable over a base measured to supply the C library it was
configured for, at a version its runtime accepts (rule two's measurable floor).
[20 — Toolchains](20-toolchains.md) gives the spellings each row takes, their
precedence and what is measured.

On an MSVC-ABI row (`*-windows-msvc`) the sysroot is the MSVC toolset, and the
value is an msvc spelling (2026.9.24.1+): `msvc@system` (the default when the
key is absent), `msvc@<toolset>` (an installed toolset of that version, else
the payload), or `xim:msvc@<toolset>` (the payload only). With clang the row
also takes `{ path = "<dir>" }` (2026.10.24.1+): an unpacked Visual Studio tree
or clang's `/winsysroot` layout, whose `Windows Kits/10` is used when present.
Any other value on such a row is rejected. See
[20 — Clang on the MSVC ABI](20-toolchains.md#clang-on-the-msvc-abi-the-toolset-is-the-sysroot).

#### Base packages: a sysroot that states its layers (2026.11.10.1+)

A sysroot can say what it holds beside its C library. A **base package** is a sysroot whose root
carries an ordinary package manifest: `provides` names the layers it supplies, and `[build]`
states them with the keys any layer supplier uses, relative to the package root, which is the
sysroot:

```toml
[package]
name     = "x86_64-freebsd-sysroot"
version  = "14.5"
provides = ["mcpp:c-abi=freebsd-libc", "mcpp:c++-abi=libc++", "mcpp:compiler-runtime=libgcc",
            "hosted-standard-library"]

[build]
include_dirs      = ["usr/include/c++/v1"]   # the C++ library's headers
ldflags           = ["-lc++", "-lcxxrt"]     # the C++ libraries the link names
std-module        = "usr/share/libc++/v1/std.cppm"
std-compat-module = "usr/share/libc++/v1/std.compat.cppm"
std-module-flags  = ["-D__fenv_static="]
# compiler_runtime_dir = "compiler-rt"       # where the compiler runtime stands
```

Named as any sysroot is (`sysroot = "xim:x86_64-freebsd-sysroot@14.5"`, `{ path = "…" }`, a
platform's or a provider's `sysroot`), the base answers the layers it states:

- the report shows them as `prebuilt`, with the base's `<name>@<version>`;
- the C++ headers, the `std` module and the C++ libraries of the link are the base's; the
  toolchain payload's C++ runtime and its archives, built for the payload's own host, take no
  part. A base that states no `std-module` leaves the build without `import std`. Under clang
  every unit and the `std` module's precompile carry `-nostdinc++` and the base's
  `include_dirs`, with `-stdlib=` naming the layer's library, on every host: whether the
  payload has a driver configuration file beside it (the Windows LLVM payload has none)
  decides only whether `--no-default-config` is written *(2026.11.19.1+; before, a Windows
  host gave a libstdc++ base's `std` module neither, mcpp#965)*;
- a package that supplies the `c++-abi` layer instead (a dependency's `provides`, a platform's
  or a provider's `layers`) takes the base's place for that layer alone: the base's C++ headers
  leave the compile and its `ldflags` leave the link, so an image has one C++ runtime, while
  the C library and the compiler runtime stay the base's (2026.11.17.1+). A system whose own
  C++ library ships no module sources (NetBSD's libstdc++) gets `import std` this way, from
  libc++ built over its C library;
- `compiler_runtime_dir` (a `[build]` key, 2026.11.10.1+) names the directory of the compiler
  runtime: clang reads it as its resource directory, gcc through `-B`.

A base package is the sysroot of one identity. A platform gives each identity its own base
through each provider's `sysroot` ([35](35-platforms.md)); a system whose driver tells its
architectures apart inside one root (MinGW-w64) is served by one package.

**A base package has one reading (2026.11.12.1+).** Its manifest states that the package root
is the sysroot, and it is rendered as one (`--sysroot=<root>`) whatever its directories are
called; the directory layout is probed only for a directory that carries no manifest. Where
this machine does not load the artifact — the base is another architecture's or another
system's — the link takes nothing of the toolchain payload's own run-time directories, a dynamic
artifact names the row's `loader` as its program interpreter (`/lib/ld-linux-aarch64.so.1`), and
no directory of this machine enters its RUNPATH. Such an artifact runs through a runner, which
is given the base as `{sysroot}` ([41](41-devices.md)). A native dynamic artifact names the
base's own loader, where it stands.

The index carries `xim:x86_64-freebsd-sysroot` and `xim:aarch64-freebsd-sysroot` (FreeBSD's base
system, with libc++'s module sources) and `xim:mingw-w64-sysroot` (llvm-mingw's target side:
MinGW-w64 on UCRT, libc++, libunwind and compiler-rt, for x86_64 and aarch64). On a
`*-windows-gnu` row the latter is clang's sysroot; the `mingw-llvm` provider names it, so every
host builds the GNU-ABI Windows rows ([21](21-the-target-triple.md)). It also carries
`xim:aarch64-linux-gnu-sysroot` (glibc for arm64 with the kernel headers, libc++ with its module
sources, and compiler-rt), which the `glibc-sysroot` provider names: on linux-x86_64,
`--target aarch64-linux-gnu` builds C, C++ and `import std` programs over it, dynamically or
statically (2026.11.12.1+).

A build program can ask which C library **payload** supplies the sysroot:
`mcpp::target_libc()` returns that package's name and
`mcpp::target_libc_profile()` the sub-directory for the target's ISA profile.
Both are empty on the zero-libc tier. See
[40 — Bare-Metal and Freestanding Targets](40-baremetal.md).

**That is not the same question as "which C library did the target side
resolve to".** `target_libc()` names the payload mcpp installed, and that value
is an *input* to target-side resolution — a package in the dependency graph can
supply the C library instead, in which case the resolved `c-abi` is not what
this returns. To branch on the resolved layer, use a layer predicate:
`[target.'cfg(c-abi = "musl")'.build]` ([22 — The Target
Side](22-target-side.md)). This paragraph said "which C library was resolved"
until 2026.9.1.1, which was the wrong one of the two.

### `layers.kernel-abi` — the kernel headers (mcpp 2026.11.23.1+)

Linux publishes its kernel headers apart from its C library, so on a Linux row
they are a prebuilt supplier of the `kernel-abi` layer and can be stated:

```toml
[target.x86_64-linux-gnu.layers]
kernel-abi = "xim:linux-headers@6.18.64"     # an ecosystem payload, always with its version
# kernel-abi = { path = "third_party/uapi" }  # or a header directory (no mcpp.toml in it)
```

The statement is read from the project, then this machine's `config.toml`, then
the platform, key by key; it applies whether or not the row has a platform. With
no statement, and a C library from a prebuilt base, the build takes the first
of two answers: the base's own headers (a stated sysroot, a toolchain's own
sysroot such as `musl-gcc`'s, the host's root), then the version the
toolchain's payload declares (gcc 16.2.0 declares 6.18.64; the bundled LLVM
5.11.1). The home's shared view is not an answer: it is shared by toolchains
that declare different versions. With neither, the build is refused before it
compiles and names the statement to write.
`kernel-abi = false` states that the build has no such layer (a freestanding
arrangement): no headers are decided or measured.

The headers in effect are measured, as the C library is: the compiler
preprocesses a unit that includes `<linux/version.h>` with the build's search
path, and the report shows the result:

```
      Target x86_64-linux-gnu
             kernel-abi        linux 6.18.64  (xim:linux-headers@6.18.64, mcpp.toml:10, prebuilt)
```

A stated version that the measurement contradicts is refused. The directories
are given to every unit and to the std module with `-isystem`, ahead of the
base; a header the supplier lacks (`<scsi/sg.h>`, which glibc ships) is still
the base's. A payload that carries each architecture's headers
(`arch/<arch>/include`, linux-headers 6.18.64 revision 1 and 7.3.5) serves a
cross build too; one that carries its installing machine's only is refused for
another architecture, with the remedy.

The forms are refused where they do not apply (`target-base`): on macOS,
Windows and FreeBSD the kernel interface is part of the base (`sysroot`), and no
other layer takes a prebuilt form. On an openkal row the layer is the openkal
implementation: a second supplier is refused by rule one. A manifest that uses
the forms states `[package] mcpp = ">=2026.11.23.1"`; an older mcpp ignores the
key on a row without a platform.

### `abi` — a switch the whole artefact shares (mcpp 2026.9.12.2+)

```toml
[target.'cfg(os = "emscripten")'.abi]
threads    = true
exceptions = true
```

Some properties of a target are not a flag a translation unit may choose. Thread
support is one: on WebAssembly every object, the precompiled standard library
module and the link must agree on shared memory and atomics, and one translation
unit built without them makes the link fail or the module refuse to load.
Exceptions are the same shape: clang records the exception model in a BMI and
refuses an importer that disagrees. Such a property is written as a typed
member of `[target.<selector>.abi]` rather than as a flag in `cxxflags`, so the
engine applies it to every unit that has to agree and compares it with what a
package needs.

| Member | Type | Renders as | Reaches |
|---|---|---|---|
| `threads` | boolean | `-pthread` on a target that is neither PE nor freestanding; nothing on PE and on freestanding targets | the standard library module prebuild, the dependency scan, every C and C++ translation unit of every package, and the link |
| `exceptions` *(mcpp 2026.9.12.3+)* | boolean, or `"wasm"` / `"js"` *(2026.10.30.1+)* | on `os = "emscripten"` only, on the compile line through the dialect flags and on the link: `"wasm"` is `-fwasm-exceptions`, WebAssembly's own exception handling; `"js"` and `true` are `-fexceptions`, the JavaScript-based model; `false` states none. Unstated, the row's own model: `"wasm"` on `wasm32-emscripten` (2026.11.16.1; before, none). Nothing on every other target, where exceptions are already the default | the same set `threads` reaches |
| `longjmp` *(mcpp 2026.11.12.1+)* | `"wasm"` or `"js"` | on `os = "emscripten"` only, on the compile line of every C and C++ translation unit and on the link: `"wasm"` is `-sSUPPORT_LONGJMP=wasm`, WebAssembly's own stack switching; `"js"` is `-sSUPPORT_LONGJMP=emscripten`, the JavaScript model and the toolchain's default. Declared on any other row, it is refused. An absent member renders nothing | the same set `threads` reaches |

All three members enter the dependency cache key through the flags they render, so a
dependency built without one is never reused by a build with it, and one built
with one exception model is never reused by a build with the other. An unknown
member, and a value outside the table, are refused naming the values.

**`"wasm"` is the model to choose for a new program.** Its code is smaller and
faster than the JavaScript model's, and it needs a host with WebAssembly
exception handling: Safari 15.2, Firefox 100, Chrome 95, Node 17 or later.
`true` keeps the meaning it has had since 2026.9.12.3, the JavaScript model. A
dependency's `requires_abi = { exceptions = true }` asks for exceptions and not
for a model; the root's choice serves it.

**Without `exceptions`, the observed failure is at run time, not at link.** A
Web program that throws across an `import std` boundary builds and links with
no complaint — Emscripten's compile-time exception support does not depend on
the flag — and aborts only when the `throw` executes:

```
Aborted(Assertion failed: Exception thrown, but exception catching is not
enabled. Compile with -sNO_DISABLE_EXCEPTION_CATCHING or
-sEXCEPTION_CATCHING_ALLOWED=[..] to catch.)
```

**`longjmp = "wasm"` is what makes C's `sigsetjmp`/`siglongjmp` work under
Emscripten.** With the toolchain's default JavaScript model the pair compiles
into a stack copy, and a non-local exit over two call levels reads past the
module's stack and dies at run time. With `-sSUPPORT_LONGJMP=wasm` on both the
compiles and the link, the pair round-trips. A program whose non-local exits
run deep also wants a bigger stack; that is a project knob of its own
(`ldflags = ["-sSTACK_SIZE=..."]`), not an ABI fact, so the engine does not
render it.

**`longjmp` and `exceptions` name one mechanism.** WebAssembly's exception
handling carries both the throw and the long jump, and the JavaScript model
carries both. An unstated `longjmp` follows `exceptions`: under the
WebAssembly model it is rendered as `-sSUPPORT_LONGJMP=wasm`, whether the
model is the row's default or the project's statement, and under the
JavaScript model it is the SDK's default (2026.12.4.1+; before, an explicit
`exceptions = "wasm"` left C's `setjmp` on the JavaScript model and the link
failed with `undefined symbol: emscripten_longjmp`, mcpp#1029). A build that
states one model for `exceptions` and the other for `longjmp` is refused with
both statements, before any compile. A declared `longjmp` is part of the
configuration's key; a project that does not state it keeps the key it had.

**One record, rendered in every package.** The three members are resolved once
into the root's record and rendered by one function: `threads` and `longjmp`
reach the C units of the root and of every dependency, every member reaches the
C++ units through the graph's dialect set, and every member reaches the link
(2026.12.4.1+). Before, `longjmp` reached the root's C units only, and a
dependency's C unit that calls `setjmp` failed the link under the row's default
(mcpp#1029).

**Only the root manifest decides.** The switch belongs to the artefact, and the
root is the only package that builds one. A dependency that writes
`[target.<selector>.abi]` is reported (`abi/dependency-table`) and changes
nothing; a row a workspace member inherits from its build's
`[workspace.target.<selector>.abi]` is the root's and is not reported
([workspace](07-workspace.md)). A dependency states what it needs instead:

```toml
[package]
requires_abi = { threads = true }          # the package needs threads

[features]
mt = { requires_abi = { threads = true } } # only this feature needs them
```

A requirement the root does not satisfy is refused before anything compiles,
naming the package and what required the switch:

```
error: `wasmrt` requires the artefact's ABI to have threads (feature `mt`), and this build does not state it.
       Add to the root manifest, for the targets that need it:

           [target.'cfg(os = "<os>")'.abi]
           threads = true
```

Without the refusal the mismatch surfaces as a precompiled-module configuration
error that names neither the package nor the switch.

### `requires_abi` on the target axis (mcpp 2026.9.12.3+)

`[package] requires_abi` and `[features.<f>] requires_abi` are unconditional:
they ask for a switch on every target this package builds for. A dependency
whose need is scoped to a platform — threads on every hosted row, none on the
Web — states that directly on the selector that already carries its sources:

```toml
[target.'cfg(linux)']
requires_abi = { threads = true }

# the per-feature form, named after feature-deps and feature-xlings
[target.'cfg(linux)'.feature-requires-abi]
mt = { threads = true }
```

The requirement set is the union of `[package] requires_abi`, the active
features' tables, and every matching selector's — more than one selector may
ask for the same member, and every one of them is a true statement. It is
unioned only for a selector that matches the resolved target: a requirement
under `[target.'cfg(windows)']` imposes nothing on a Linux build, in either
direction — present or absent, that build is unaffected. A requirement the
root does not satisfy is refused before anything compiles, naming the selector
exactly as written:

```
error: `wasmrt` requires the artefact's ABI to have threads ([target.'cfg(linux)']), and this build does not state it.
       Add to the root manifest, for the targets that need it:

           [target.'cfg(os = "<os>")'.abi]
           threads = true
```

**An engine older than 2026.9.12.3 reads this key silently — neither a warning
nor an error.** `[target.<sel>] requires_abi` is a table-valued key under a
target selector, and the schema sweep an older engine runs skips every
table-valued key on the assumption that a table is the conditional channel;
`requires_abi` there is an inline table, the same TOML shape, and falls
through the same sweep unreported. A package that relies on the refusal above
to protect an unconditional threads build must therefore state its own engine
floor (`[build-dependencies.mcpp] version = ">= 2026.9.12.3"`), rather than
relying on an older client to notice the gap.

A Web module with no `main` states `main = false` on the Web row, and mcpp
links it with `--no-entry` (2026.11.20.1+); see
[21 — The Target Triple](21-the-target-triple.md#the-wasm-artifact-contract).

### `targets.<name> kind` — a library's form on one row (mcpp 2026.9.14.2+)

```toml
[targets.huxerui]
kind = "lib"

[target.'cfg(env = "android")'.targets.huxerui]
kind = "shared"
```

The per-row form of `[targets.<name>] kind`
([04 — mcpp.toml](04-mcpp-toml.md) §2.2). A framework that is linked into its
application on the desktop rows and must be one shared library on Android
states it once, in its own manifest; every consumer keeps one unconditional
dependency line.

- A row states `kind`, which chooses between the two library forms, `lib`
  and `shared`, or *(2026.9.15.2+)* `linkage`, which states the library's
  default form on those rows without constraining it; the two in one row are
  refused, and a later matching statement replaces an earlier one, including
  the unconditional table's. A name that is not a library target of the package
  (declared or inferred), a program target, or another kind is refused.
- On a matching row the package is constrained to the shared form exactly as
  `[targets.<name>] kind = "shared"` constrains it (`dependency_linkage` in
  [04 — mcpp.toml](04-mcpp-toml.md)): a consumer that writes no `linkage`
  receives the shared library, and a consumer that writes `linkage =
  "static"` receives a warning naming this line, which `--strict` turns into
  an error. `mcpp why deps` reports the form with the reason `row-kind`. A
  row's `linkage = "shared"` gives a silent consumer the shared library with the
  reason `package-default`, and honours a consumer's `linkage = "static"` with an
  information line instead of a warning.
- A selector that names a target-side layer cannot carry it; the table is
  reported and ignored, because a library's form is decided while the graph
  that answers the layer is resolved.
- An engine before 2026.9.14.2 does not read the table and reports nothing. A
  package that relies on it states that engine floor.

## Current limitations

- **A dependency cannot be conditioned on the accelerator.** The accelerator
  layer is resolved from the dependency graph, so a dependency chosen by it would
  decide the answer it is asking for. mcpp reports the predicate and ignores it;
  packages are unconditional or conditioned on the platform, and `[build]
  sources` is what the accelerator selects.
- A layer cannot select a dependency for the same reason, in the general case:
  any derivation earlier than the graph is an inference about a fact that does
  not yet exist.
