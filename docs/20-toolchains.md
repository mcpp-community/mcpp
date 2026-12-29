# 20 — Toolchain Management

**Reader:** anyone for whom which compiler runs matters — a version floor, a
second toolchain, a machine that must not use its own.

**The question this chapter answers:** which compiler will build this project,
how is it installed, and how do I choose another.

**Not here:** how the resolution is implemented, which is
[91 — Toolchain Internals](91-toolchain-internals.md), and how a target is
named, which is [21 — The Target Triple](21-the-target-triple.md).

> mcpp maintains an independent toolchain sandbox, fully isolated from the system PATH.

## Motivation

C++23 modules are fairly sensitive to compiler versions, and different releases of GCC / Clang differ noticeably in how they handle module semantics. The versions shipped by system package managers tend to lag behind, and keeping multiple versions side by side carries a maintenance burden. mcpp installs all toolchains into a single sandbox directory (`~/.mcpp/registry/data/xpkgs/`), letting each project pick the version it needs without touching the system environment.

## Automatic Installation

On the first `mcpp build` with no toolchain configured, mcpp
installs and persists a default pair for the current host. The choice is
host-aware:

- Linux x86_64 uses `gcc@16.2.0` for the native glibc ABI, so X11, OpenGL, and
  system libraries work out of the box.
- Linux aarch64 uses `llvm@23.1.3` for the native glibc ABI (2026.10.8.1+).
- Other Linux architectures use `gcc@16.2.0-musl`, a self-contained static
  toolchain.
- macOS uses `llvm@23.1.3`.
- Windows with a usable MSVC installation uses `llvm@23.1.3` for the MSVC ABI.
  Without usable MSVC, it uses `gcc@16.2.0` with target
  `x86_64-windows-gnu` (MinGW-w64, static by default), says which half of the
  MSVC ABI is missing — Visual Studio's C++ tools or the Windows SDK — and where
  it looked, and records the pair as the machine's default. Once both halves
  are present, `mcpp toolchain default llvm@23.1.3` moves the machine to the
  MSVC ABI.
- Windows on ARM64 *(2026.12.20.1+)* with a usable MSVC uses `msvc@system`,
  Visual Studio's own compiler (`Hostarm64/arm64`), for the MSVC ABI
  (`aarch64-windows-msvc`). `llvm@23.1.3` builds for the same ABI, `import std`
  included *(2026.12.27.1+; before, it stopped at Visual Studio 2026's `std`
  module)*, and assembles GNU-syntax `.S` sources, which `cl.exe` does not.
  Without usable MSVC it
  uses `llvm@23.1.3`, native, with target `aarch64-windows-gnu` (the MinGW-w64
  base package: UCRT, libc++, static by default); no GCC payload runs there
  unless one is declared (`gcc@17.0.0-<date>`, below).
- Android (Termux) uses the default of GNU/Linux on its architecture: on
  aarch64, `llvm@23.1.3` with the managed glibc. Android 10 or later is
  required (the shell is reached as `/bin/sh`), with xlings 2026.10.10.2 or
  later, which unpacks payloads in the app sandbox, where hard links cannot be
  created.

A toolchain that was specified — in `mcpp.toml`, with `--toolchain`, or as the
machine's default — is never replaced by MinGW-w64. When it needs the MSVC ABI
and Visual Studio's C++ tools or the Windows SDK is missing, the build is
refused at planning with the missing half, the places searched and the
options: install the missing part or set `WindowsSdkDir`,
`mcpp toolchain install msvc` (a managed MSVC with its own SDK), or choose
MinGW-w64 with `--toolchain` or in `mcpp.toml`.

Fully static musl output remains one flag away on a Linux host:
`mcpp build --target x86_64-linux-musl`.

Subsequent builds do not trigger this process again.

> [!TIP]
> In CI, set `MCPP_NO_AUTO_INSTALL=1` to disable only automatic toolchain
> installation. For a fully offline command, use `mcpp --offline` or
> `MCPP_OFFLINE=1`; these also prevent index refreshes and downloads.

## The Identity Model: Toolchain × Target

Two orthogonal axes name everything:

- **toolchain** = `family@version`, family ∈ `gcc | llvm | msvc | emsdk | android-ndk` — *who compiles*
- **target** = a triple `arch-os[-env]` (e.g. `x86_64-linux-musl`,
  `x86_64-windows-gnu`, `aarch64-macos`) — *what it produces for*

Variants live in the target's `env` segment (`gnu | musl | msvc`), never in
the toolchain name. "Cross" is not a name either — it's just the relation
`host ≠ target`, and the same command works for both. Legacy spellings
(`musl-gcc`, `gcc@15.1.0-musl`, `mingw`, `mingw-cross`, `clang`,
`x86_64-w64-mingw32`) are **permanently accepted aliases** that normalize to
this model with a one-line `note:` hint.

## Manual Installation

```bash
mcpp toolchain install gcc 16.2.0           # host target (GNU libc on Linux)
mcpp toolchain install llvm 23.1.3          # LLVM/Clang, default on macOS and Windows with usable MSVC
mcpp toolchain install gcc 16 --target x86_64-linux-musl    # musl target payload
mcpp toolchain install --target x86_64-windows-gnu          # family omitted → the
                                            # target's convention pin (gcc@16.2.0)
```

Explicit installation is mostly for CI cache warm-up and offline prep —
`mcpp build --target <triple>` auto-installs whatever the target needs.

Version numbers support partial matching, resolved as described in
[Resolution and the lock](#resolution-and-the-lock-202611211):

```bash
mcpp toolchain install gcc 15               # the newest 15.x.y release of the index
mcpp toolchain install gcc@16               # the @ form works too
```

### A newer packaging of an installed toolchain (2026.10.17.1+)

The index raises a version's packaging `revision` when what it installs changes
under the same upstream version (a cfg regenerated for a new glibc layout, hard
links removed for Android). Builds keep using an installed payload while it is
*usable*; a build does not download a newer packaging of a toolchain it already
has. `mcpp index update` lists the installed payloads the refreshed index
packages anew, `mcpp toolchain list` marks them, and installing the toolchain by
name takes the new packaging:

```text
$ mcpp toolchain list
Toolchains:
  *  llvm 23.1.3             (default)  (packaging revision 1 available: `mcpp toolchain install llvm 23.1.3`)
$ mcpp toolchain install llvm 23.1.3
    Updating llvm@23.1.3  packaging revision 0 → 1
```

When a revision fixes something every installed payload has, the index also
raises the version's `floor`, and the next build replaces an installed payload
below it, saying why. A replacement that fails leaves the installed payload in
place; `mcpp toolchain install` then fails and names the revision still in use.

## The package behind a family's name, and any package as a toolchain (2026.11.13.1+)

A family's name (`gcc@16.1.0`, `llvm@23.1.3`) is a shorthand. Which package of
the index it installs for a target on a host is data: the `[[toolchain.payload]]`
entries of `modules/toolchain-model/data/builtin.toml`, tried in order, the first
that serves the target on this machine taken. `gcc` for `x86_64-linux-musl` on a
Linux x86_64 machine is `musl-gcc`, on any other machine `x86_64-linux-musl-gcc`;
`gcc` for `x86_64-windows-gnu` is `mingw-gcc` on Windows and `mingw-cross-gcc`
elsewhere; `gcc` for `aarch64-windows-gnu` is `arm-mingw-gcc`, Arm's GNU toolchain for
Windows on Arm64 (a weekly snapshot pinned by its version, `gcc@17.0.0-<date>`; exceptions
by SJLJ), on Windows on ARM64; Arm's cross toolchains for Linux and macOS arm64 need the
host's libraries (glibc 2.38, libz and libzstd; Homebrew's libzstd), and are not payloads
*(2026.12.20.1+)*. A payload's own name (`musl-gcc@16.1.0`, `emsdk@6.0.9`) is accepted
where an entry states it, and `mcpp toolchain list` reads an installed payload
through the same entries.

A platform package adds entries of its own with the same keys
(`[[platform.payload]]`, [35 — Platforms](35-platforms.md)); a build that selects the
platform asks its entries before the built-in ones, so a distribution of a compiler
reaches a target without a new mcpp *(2026.12.20.1+)*.

A version of a family is the index's, not the engine's: once the index publishes
it, a manifest or `--toolchain` names it without a new mcpp. A partial version
takes the newest release of it (`gcc@16.2` is 16.2.0). A trunk snapshot is
written as GCC reports it, `<major>.0.0-<YYYYMMDD>`; the date is a prerelease
part, so `gcc@17` does not select it and only the whole version does:

```toml
[toolchain]
default = "gcc@16.2"                    # the newest 16.2.x release
# default = "xim:gcc@17.0.0-20261108"   # GCC's trunk of 2026-11-08 (experimental)
```

Any other package of the index is a toolchain when it describes itself.
`xim:<name>@<version>` installs it and resolves it as `path:<root>` with the
table its `.mcpp-toolchain.json` states (schema 2), the keys of a manifest's
`{ path = ... }` table, each relative to the payload and refused if it leaves it:

```json
{ "schema": 2, "family": "gcc", "prefix": "riscv64-elf-",
  "sysroot": "riscv64-elf", "tools": { "cxx": "bin/riscv64-elf-g++" } }
```

`family` is the option vocabulary of its drivers (`gcc` or `llvm`); without it
the family is the C++ driver's name. A package without the file is refused,
naming the file. Without `xim:` an unknown name is refused, and the message
lists the families, the payloads of the table and this form.

### A compiler without C++ modules (2026.11.13.1+)

A GCC before 14 has neither `-fmodules` nor P1689 scanning (DJGPP's GCC 12.2.0,
measured). With it, mcpp builds the C++ units that declare and import no module
as translation units without module flags, from its own scan of the sources,
and the C units as with any compiler. A unit that declares a module, is a
module unit or imports one (`import std;` included) is refused at planning,
naming the file and what it needs.

## Resolution and the lock (2026.11.21.1+)

A request for a packaged toolchain has one answer, the same in
`mcpp toolchain install`, `mcpp toolchain default` and a build:

| Request | Answer |
|---|---|
| a full version (`gcc@16.1.0`) | that version |
| a partial version (`gcc@16`, `gcc@16.2`) | the newest release of the local index whose version it is a prefix of; a build installs it when it is absent |
| a prerelease (`xim:gcc@17.0.0-20261108`) | selected by its full key only; a partial version never selects it |
| any request, with no index entry for the package | the newest installed match, reported as degraded: a newer release is not considered |

A partial version written in `mcpp.toml` (`[toolchain]`,
`[workspace.toolchain]`, `[target.<triple>] toolchain`) is recorded in
`mcpp.lock`, and later builds take the recorded version:

```toml
[toolchain."xim:gcc@16"]
version = "16.2.0"
```

- A full version is its own record and writes none; a toolchain chosen by
  `--toolchain`, by the machine's default or by mcpp is not recorded either.
- `mcpp update` drops every record; `mcpp update gcc` (or `mcpp update
  xim:gcc@16`) drops that toolchain's. The next build resolves it again.
- Under `--locked` and `--frozen` the lock is kept as it is. A lock written
  before the record has none for the request: the build resolves it, says so
  in a note, and does not refuse.

A project that states no toolchain follows the machine's default
(`mcpp toolchain default`) or mcpp's own. When that default answers another
toolchain than the one the project last built with, the build says so once:

```
note: the default toolchain (`mcpp toolchain default`) is now gcc@16.2.0; this project last built with gcc@16.1.0
  help: to keep a version, state it in mcpp.toml: [toolchain] default = "gcc@16.1.0"
```

The toolchain a project last built with is kept, per target, in
`target/.mcpp-notices`; a project's first build, and the first after
`mcpp clean`, has nothing to compare with. A `--toolchain` build is neither
compared nor remembered.

## Companions (2026.11.21.1+)

A managed toolchain's companions -- the binutils GCC assembles and links with,
the Linux kernel headers of the glibc base, GCC's runtime libraries -- are the
versions its payload declares as runtime dependencies for this host. Two
descriptors declare them, read in order: the one the payload was installed with,
which the installer keeps beside it, then the index's current one; the first
declaration the store holds decides *(2026.11.22.1+)*. An index update that moves the
declaration does not take the companions from an installed toolchain; before,
an installed GCC lost its binutils when xim's recipe moved to a version the
store did not hold. A home that links the payload from an `[xlings] upstream`
holds the companions the index names, beside the upstream's descriptor, and
takes those. A store that holds several versions answers with the declared one;
without a declaration, with the newest. Declarations the store holds none of
are reported as a degradation; `mcpp toolchain install` installs what they
name.

A project may state the binutils beside a GCC:

```toml
[toolchain]
default = { package = "gcc@16.2.0", companions = { binutils = "xim:binutils@2.47" } }
```

The build installs the package, says `Companion binutils 2.47 (<dir>)`, and
passes its directory to the driver. A binutils older than the one the GCC
payload declares is refused (`companion-too-old`): GCC chose its assembler
features by that binutils when it was built. `companions` names binutils only;
the kernel headers are the target's `kernel-abi` layer, stated with
`[target.<selector>.layers] kernel-abi` ([22 — The Target
Side](22-target-side.md)); without a statement, over a base that carries none,
they follow the toolchain payload's declaration (mcpp 2026.11.23.1+).

## Switching the Default Toolchain

The default is a *pair* — toolchain axis + target axis (target omitted = host):

```bash
mcpp toolchain default gcc@16.1.0
mcpp toolchain default gcc 15               # partial version → the newest 15.x.y release, which must be installed
mcpp toolchain default gcc@16 --target x86_64-linux-musl   # "default to fully-static musl"
```

A partial version is resolved as a build resolves it, and the full version is
what is written. The pair persists as `[toolchain] default = "gcc@16.1.0"` +
`default_target = "x86_64-linux-musl"` in `~/.mcpp/config.toml`. (Older
configs with combined spellings like `default = "gcc@15.1.0-musl"` keep
working unchanged.)

On native Linux aarch64 (2026.10.8.1+), an explicit migration selects both
LLVM 23.1.3 and the GNU target after the native payload is published:

```bash
mcpp toolchain install llvm 23.1.3
mcpp toolchain default llvm@23.1.3 --target aarch64-linux-gnu
```

The command records `llvm@23.1.3` and `aarch64-linux-gnu` as the default pair.
Existing configurations remain effective until explicitly changed; project
manifest declarations retain their precedence.

### Compiler selection for a build

Five things can name it. They are ranked, and the rank is what makes the two
statements a project can write outrank everything mcpp keeps on its own:

| | source | may mcpp revise it |
|---|---|---|
| 1 | `[target.<triple>] toolchain` in `mcpp.toml` | no |
| 2 | `[toolchain] default` in `mcpp.toml` (or `MCPP_TOOLCHAIN`) | no |
| 3 | `requires = ["mcpp:compiler=<family>"]` from a dependency | — |
| 4 | the target row's pin, when the row's payload supplies the target side | yes |
| 5 | `mcpp toolchain default`, then mcpp's first-run default | yes |

**A dependency may require a compiler family.** A C++ runtime is configured for
one family and records that configuration in the headers it ships, so a package
supplying one states which compiler it was built for. When that requirement
differs from a value at rank 4 or 5 — answers mcpp derived itself — mcpp takes
the required family for that build:

```
$ mcpp build
   Resolving toolchain
    Resolved llvm@23.1.3 → …/xim-x-llvm/23.1.3/bin/clang++
             required by openkal-llvm-runtime@0.1.3 (`requires = ["mcpp:compiler=llvm"]`),
             not your gcc@16.1.0 — this project only
```

**Nothing is written.** Not `~/.mcpp/config.toml`, not the project's
`mcpp.toml`. The requirement is a property of this build, so it applies to this
build; the machine's default stays whatever it was, for every other project.
The version comes from what is already installed — the same resolution
`mcpp toolchain default <family>` performs — and only from the ecosystem's own
pin when nothing of that family is present. That pin is read from the rows whose
payload is the one the requirement names: `llvm` takes the `llvm@…` pins and not
the Android NDK's or emsdk's, which are llvm-family compilers of other payloads,
and `mcpp:compiler=emsdk` or `mcpp:compiler=android-ndk` takes its own payload's
pin (mcpp 2026.9.15.2+).

**A compiler the project states is not revised.** At ranks 1–2 the project has
said what it builds with, and a dependency disagreeing is a real contradiction:

```
error: `openkal-llvm-runtime@0.1.3` requires the compiler to be `llvm`.
         compiler          gcc            (16.1.0, payload)
         required          llvm           (required by openkal-llvm-runtime@0.1.3)
       This build's compiler is stated in [toolchain] in mcpp.toml, and a compiler
       the project states outranks one its dependencies ask for.
       Change it to `llvm`, or remove it — with nothing stated, mcpp takes the
       compiler the graph requires and changes no configuration to do it.
```

**Two dependencies requiring different families is an error, not a pick.** One
build has one compiler; resolving by graph-traversal order would decide it by an
order the author neither writes nor can predict, and would satisfy one package
while failing the other inside a header.

## Inspecting Toolchain Status

```bash
mcpp toolchain list
```

The output has two blocks — one per axis:

```
Toolchains:
  *  gcc 16.1.0              (default)
     gcc 15.1.0
     llvm 23.1.3

Targets:
     TARGET                  NOTE                  TOOLCHAIN         STATUS
     x86_64-linux-gnu        host                  gcc 16.1.0        installed
  *  x86_64-linux-musl       static                gcc 16.1.0        installed
     x86_64-windows-gnu      PE, static, cross     gcc 16.1.0        installed
     aarch64-linux-musl      static, cross         gcc 16.1.0        available
     riscv64-linux-musl      static, cross         gcc 16.1.0        available

Available toolchains (run `mcpp toolchain install <family> <version>`):
     gcc 15.1.0 / 13.3.0 / 11.5.0 / 9.4.0
     llvm 20.1.7 / 22.1.8
```

`*` marks the default pair. The Targets block is the live view of the target
vocabulary, in four statuses:

| Status | Meaning | Next step |
|---|---|---|
| `installed` | a payload here already produces it | nothing |
| `available` | a payload exists for this host | `mcpp toolchain install` |
| `via dependency graph` | the compiler is here; the target's system is not, and packages can supply it | depend on an implementation of the target's kernel interface and C library |
| `planned` | registered in the vocabulary, not yet shipped | name a toolchain for the build, or choose a platform that serves the row |

A `planned` row is built when the build names its toolchain
(`[target.<row>] toolchain`, `--toolchain`), or when the platform chosen for the
request (`--platform`, `[target.<row>] platform`, the configuration) lists the
row with a toolchain: among `[platform] targets` beside its `toolchain`, or in a
`[[platform.provider]]` that names one (2026.11.14.1+). The platform's
statement decides, and a platform that does not list the row is named in the
refusal. A set of targets (`--target openkal`) is served leg by leg the same
way.

**A target absent from this block cannot be built here at all** — and that
is a narrower statement than it used to be. Until mcpp 2026.8.25.2 the block
listed only what a payload served, so a target whose system comes from a
dependency graph was missing while the same host produced real artefacts for
it. `x86_64-windows-msvc` and `aarch64-macos` remain absent on a Linux host,
correctly: MSVC and the macOS SDK are host-only and no dependency substitutes
for them.

## Windows PE via MinGW-w64 (`x86_64-windows-gnu`, no Visual Studio required)

**This is the Windows default when no Visual Studio is present.** Windows ships
the UCRT runtime DLLs but not the MSVC STL or the Windows SDK — those come with
Visual Studio's "Desktop development with C++" workload. Since llvm on Windows
targets the MSVC ABI and needs both, mcpp checks for a usable MSVC (STL **and**
SDK — half of one is the trap) on first run and falls back here when it finds
none, persisting the choice so later builds are silent. Nothing to install or
configure.

The same check also repairs an existing setup: if a `[toolchain] default` mcpp
chose earlier can no longer work on this machine, it is revised in place, with
a line saying so. An explicit `[toolchain]` in `mcpp.toml` (or a
`[target.X].toolchain`) is never overruled — a project that needs the MSVC ABI
to link vcpkg-built `.lib` files gets an error naming the alternative, not a
silent ABI swap.

"MinGW" in mcpp is a **target**, not a toolchain name: `x86_64-windows-gnu`
— GCC producing Windows PE with the GNU CRT. The same identity works from
both hosts; which self-contained payload serves it is resolved automatically
(Windows host → winlibs UCRT build; Linux host → the from-source MSVCRT
cross toolchain, wine-verified in CI):

```bash
mcpp build --target x86_64-windows-gnu       # from Windows OR Linux
mcpp toolchain default gcc@16 --target x86_64-windows-gnu
# legacy spellings still accepted: mingw@16.1.0, mingw-cross@16.1.0,
# --target x86_64-w64-mingw32
```

It uses the regular GCC module pipeline (`gcm.cache`, `import std` via
libstdc++'s `bits/std.cc`). The target's default linkage is **static** —
the produced `.exe` is fully self-contained (no `libstdc++-6.dll` to ship,
runs directly under wine). To opt out, set it on the target section —
`linkage` is exact-triple only (§2.7 of [mcpp.toml](04-mcpp-toml.md)), and a
`[build] linkage` key does not exist and is silently ignored:

```toml
[target.x86_64-windows-gnu]
linkage = "dynamic"
```

In a manifest:

```toml
[toolchain]
windows = "gcc@16"            # gcc family on Windows = MinGW-w64
# legacy value "mingw@16.1.0" keeps working
```

Artifact names follow the **target**, and for static libraries the convention
splits on the *env* segment, not on the OS:

| Target | `kind = "lib"` produces |
|---|---|
| `x86_64-windows-gnu` | `libfoo.a` (GNU convention) |
| `x86_64-windows-msvc` | `foo.lib` (MSVC convention) |

Before 2026.8.3.3 a mingw build on a Windows host emitted `foo.lib` — a GNU
archive wearing an MSVC name, which MSVC cannot consume. A script
that globs `*.lib` out of a `windows-gnu` build, it needs to glob `*.a` now.

### clang with the MinGW-w64 payload (2026.11.9.1+)

The MinGW-w64 provider pairs with gcc and with llvm. With llvm declared
(`--toolchain llvm@<v>`, or `[target.x86_64-windows-gnu] toolchain`), the
payload is installed as for gcc and becomes clang's sysroot: its C library,
libstdc++ (whose `bits/std.cc` is the std module, so `import std` works) and
the GCC runtime, linked by lld. The build reports `Pairs clang ... with the
gcc@<v> payload`.

## Linux ELF from Windows (`x86_64-linux-musl`, no WSL required)

The mirror of the section above: a Windows machine producing a **fully static
Linux binary**, with no WSL, no container, and nothing installed system-wide.

```bash
mcpp build --target x86_64-linux-musl        # from Windows OR Linux
```

The command is spelled *identically* on both hosts, because "cross" is not a
name in mcpp — it is just the relation `host ≠ target`. Which payload serves
the target is resolved automatically: a Linux x86_64 host installs the native
`musl-gcc`; a Windows host installs a **canadian-cross** GCC
(built `x86_64-linux-gnu` → runs on `x86_64-w64-mingw32` → emits
`x86_64-linux-musl`). Both are GCC 16.1.0 and both ship `bits/std.cc`, so
`import std` works the same either way.

The output is a fully static ELF with no `PT_INTERP` — it runs on any Linux
distribution regardless of its libc, which is exactly why musl is the target
that got wired up first:

```console
$ file mcpp
mcpp: ELF 64-bit LSB executable, x86-64, statically linked, stripped
```

`x86_64-linux-gnu` from Windows is **not** supported: a glibc target needs the
`xim:glibc` and `xim:linux-headers` sysroot payloads, which are published for
Linux hosts only. The musl target is self-contained and needs neither.

Cross-arch from Windows (e.g. `aarch64-linux-musl`) is not available either —
the canadian-cross payload is built per host arch. **A macOS host has no
Linux-targeting payload at all**, so no Linux target is reachable from there.

You do not have to memorize any of this: `mcpp toolchain list` shows only what
the current host can actually install, so if a target is missing from the
Targets block, that host genuinely cannot serve it (implemented by
`toolchain::host_can_serve`).

## MSVC (Windows)

An MSVC toolset reaches a build one of two ways, and the **version axis of the
spec** says which:

| Spec | Origin | Compiler resolved |
|---|---|---|
| `msvc@system` (or bare `msvc`) | the machine's own Visual Studio | the machine's default toolset (order below) |
| `msvc@<toolset>` (e.g. `msvc@14.44.35207`) | an installed toolset of that version, else an xlings payload mcpp installs (2026.9.24.1+) | the named toolset |
| `xim:msvc@<toolset>` | an xlings payload mcpp installs (2026.9.24.1+) | the named toolset, with the SDK installed beside it |

They are not alternatives to pick between once — they answer different
questions. `msvc@system` asks *"use what this developer already has"*;
`msvc@14.44.35207` asks *"build this project with exactly this compiler"*.
Pinned toolsets coexist with each other and with a system Visual Studio.

> **`@system` is an MSVC-only spelling.** There is no `gcc@system` or
> `llvm@system`, and that is deliberate rather than an omission: mcpp is built
> on xlings, a user-space OS, and the design drives host dependencies to a
> minimum — a toolchain comes from a payload the manifest names, so every
> machine builds with the same compiler. Windows is the one place where
> refusing to use what is already installed would cost more than it buys:
> Visual Studio is very often present and cannot always be redistributed.
> `<family>@system` for any other family is an error that names both things
> that may have been intended.

### `[toolchain] … = "system"` — refused

**mcpp builds only with toolchains it manages.** A compiler taken from `PATH` is
not supported, and the configuration is refused rather than warned about:

```
error: [toolchain] linux = "system" is not supported: mcpp builds only with
       toolchains it manages.
       A compiler taken from PATH cannot be identified or reproduced, so
       `import std` availability, the runtime closure and "the same build on
       another machine" all stop being things mcpp can promise.
       Name one instead — mcpp installs it on first use:

         [toolchain]
         linux = "gcc@16.1.0"

       or set a machine default with `mcpp toolchain default gcc@16.1.0`, and
       see `mcpp toolchain list` for what is available.
```

`msvc@system` is **the one exception** and is a different spelling: it names a
*family* whose installation mcpp locates and identifies, on the one platform
where the compiler cannot be redistributed. See the section above.

#### The reason the toolchain and the libraries differ

mcpp's rule about host dependence is not uniform across axes, and the split is
deliberate:

- **mcpp itself, and everything the mcpp ecosystem publishes, depends on no
  host.** Toolchains and payloads come through xlings — the xim index or
  mcpp-index. This is what makes a build reproducible across machines and Linux
  distributions.
- **The toolchain is part of that contract, so it is not the project's to take
  from the host.** Everything mcpp promises — `import std` availability, a
  computable runtime closure, the same build on a teammate's machine and in CI
  — is a statement about a compiler mcpp resolved and can name. A `PATH`
  compiler makes all of it unverifiable, which is why this one is a refusal.
- **The libraries a program links are the program's own business.** A project
  may link a host library or its own `.so`. mcpp says what that costs and names
  the supported route — declare the provider so it resolves from mcpp-index, and
  if the index does not carry it yet, contributing the package is the path — but
  it does not refuse, as long as the result builds and runs. The developer owns
  the artifact and guarantees it.

A build that provably *cannot* run stays an error on either axis: a runtime
closure that cannot be satisfied is refused, because the artifact will not
start. See [binary distribution](12-binary-distribution.md).

### `{ path = … }` — a toolchain this machine already has (2026.10.1.3+)

A toolchain mcpp did not install — a self-built LLVM, a vendor cross toolchain,
an extracted release package — is named by path:

```toml
[toolchain]
default = { path = "/opt/llvm-trunk" }

# A cross toolchain whose drivers and tools carry a prefix, with its own sysroot
# and a tool the tree does not keep where the layout expects it:
[toolchain.linux]
path     = "/opt/acme-gcc"
prefix   = "aarch64-none-linux-gnu-"
sysroot  = "/opt/acme-sysroot"
family   = "gcc"                                 # checked against the drivers
launcher = "ccache"                              # prefixes every compile
tools    = { ar = "/opt/acme-gcc/bin/gcc-ar" }   # cc, cxx, ar, ranlib, nm, objcopy, strip, as, scan-deps
```

Or for one build, without editing the manifest:

```bash
MCPP_TOOLCHAIN=path:/opt/llvm-trunk mcpp build
```

**The layout.** The drivers live in `<path>/bin`: `clang++` (llvm) or `g++`
(gcc), under `prefix` when there is one. Their family is read from which of the
two is present, and the version, the target triple, the standard library and
whether `import std` is available are read from the driver itself. The tools
beside them are found as `<prefix><tool>`, then `llvm-<tool>`, then `<tool>`;
`tools` names any the tree does not have. `scan-deps` (2026.12.22.1+) is the
program that writes a unit's P1689 record on its standard output, given
clang-scan-deps' command line; unstated, it is `clang-scan-deps` beside a clang
driver. A payload states the same table of itself, in its descriptor
(`.mcpp-toolchain.json`, `tools`) or in its built-in entry, and a role the
project states wins over both.

`tools = { ld = … }` is read by a clang tree, which hands the linker to the
driver by its address, in the form the target's link reads
([SPEC-006 §3.12](specs/toolchain-management.md)). On the MSVC ABI a linker whose
file name is `link` or `lld` is refused: the driver takes those two names for
programs it finds by its own rules. A gcc tree that states `ld` is refused: gcc
chooses its linker by the name `ld` inside a directory it is given with `-B`, so
a program under any other name could not be selected, and a stated tool that
took no part in the build is what this mechanism exists to prevent.

**What the tree can do is stated or probed (2026.12.4.1+).** A managed payload's
shape is the index's data; a tree's is read from the tree:

| Fact | Taken from |
|---|---|
| archiver | `tools.ar`; else the tree (`<prefix>ar`, `llvm-ar`, `ar`); else the same names on `PATH`, reported as `build/archiver-from-host` (a degradation, refused under `--strict`); none anywhere is refused with `[toolchain-has-no-archiver]` |
| response files | asked of the archiver once; one that reads `@file` as a member's name is given the expanded words, in batches when they exceed the host's command line |
| linker (clang) | `tools.ld`; else the tree's lld of the link's flavour (`ld.lld`, `ld64.lld`, `wasm-ld`, `lld-link`), named by its address; else the driver's default |
| compiler runtime, unwinder (clang) | `--rtlib=compiler-rt` and `--unwindlib=libunwind` only when the driver names the library |
| C++ modules (clang) | a two-line module unit compiled once; a driver that refuses it builds the units that use no module, and a unit that declares or imports one is refused with `[compiler-without-modules]`, naming the file |

The project's links and the build programs' links take the same words. Every
command mcpp starts gives a clang driver `-no-canonical-prefixes`, so the driver
of a tree of links finds its resource directory and programs in the tree it was
started from, not in the tree its links lead to
([SPEC-020 §9](specs/paths.md)). Each answer is kept under the program's identity, and `mcpp why toolchain` lists each
fact with its source; the layer report writes `custom` for the layers the tree
supplies. A tree that holds both `clang++` and `g++` with no `family` stated is
noted once (`toolchain/tree-holds-two-families`), naming the one used.

**What mcpp does with it.** The same as with a payload it installed: its own
link line, its own hermetic check, its own `import std` decision. It writes
nothing into the tree — the generated `clang++.cfg` of a managed payload is
mcpp's own file, and a tree mcpp does not own does not get one.

**Identity.** The driver, each tool named by `tools` and the launcher enter the
build's fingerprint by path, size and modification time, with every other field
of the table, so rebuilding the toolchain in place rebuilds what it produced,
and a build records them beside its output so the fast paths decline once one
of them changed.

**Build programs.** Without `bootstrap`, a native build compiles its build
programs with the same table: the workspace mcpp writes for them states it as
`[workspace.toolchain]`, every path absolute, and the programs' builds read it
as any project reads its own (2026.12.4.1+). The launcher, the sysroot and the
stated tools therefore apply to `build.mcpp` as they apply to the project's
units, and the programs are compiled again when any of them changes. A driver
that needs a fixed word is named by `tools.cxx` as a script that adds it, and
the script serves both kinds of compile. A machine that does not have
the tree is told so by name — the declaration is refused where it is read —
rather than building with another toolchain.

This is not the `system` compiler of the section above. `system` is whatever
`PATH` happens to hold; this is a tree the project names, that mcpp identifies
and records, in the shape `msvc@system` has always had.

### `bootstrap` — the toolchain that builds build programs (2026.10.1.3+)

```toml
[toolchain]
default   = { path = "/opt/llvm-trunk" }
bootstrap = "llvm@23.1.3"
```

Build programs (`build.mcpp`), their libraries and host tools are compiled and run
on the machine doing the build. `bootstrap` names the toolchain that does that
when it should not be the one building the project — a toolchain under
development, say, which has to be able to fail without stopping the program that
chose it. With no `bootstrap` the behaviour is unchanged: a native build uses
its own toolchain, and a cross build resolves a host one.

A `--target` of this machine's architecture and system is no cross build for the
build programs: a toolchain named by path that builds for it compiles them, as
it does without `--target` (2026.12.22.1+). `--target aarch64-windows-gnu` beside
Arm's GCC for Windows on Arm64 names the target that GCC builds for anyway. A
toolchain named by path that builds for another machine cannot compile programs
that run here, and the refusal names `bootstrap`.

### `{ configure = "build.mcpp" }` — the build program states the toolchain (2026.10.1.3+)

A toolchain a manifest cannot express — parts from several places, a vendor
SDK's environment script, a version picked by looking at the machine — is
stated by the root build program:

```toml
[toolchain]
default = { configure = "build.mcpp" }
```

```cpp
import mcpp;
import mcpp.plugins.toolchain;             // mcpp:plugins, feature plugins-toolchain
namespace tc = mcpp::plugins::toolchain;

int main() {
    if (tc::configure([] {
            auto d = tc::layout(tc::env("ACME_LLVM", "/opt/acme-llvm"));
            tc::use(tc::with_launcher(d, "ccache"));
        }))
        return 0;
    // the ordinary build phase
}
```

The program runs twice. Its **toolchain phase** runs first, compiled with the
bootstrap toolchain, before the dependency graph is resolved; `mcpp::phase()` is
`"toolchain"` there, and the only thing it may state is the toolchain — a flag,
a source or an action in that phase is refused, naming the directive. Its
**build phase** then runs as any build program does, with the toolchain it
stated.

The keys are the ones a `[toolchain]` table takes (`spec` for a managed one,
or `path`, `prefix`, `sysroot`, `family`, `launcher`, `tool.<role>`), so what a
manifest can say and what a program can say are one vocabulary.

### `msvc@system` — the machine's own Visual Studio

mcpp locates and identifies an installed Visual Studio / Build Tools; it never
installs, updates, or removes one.

```bash
mcpp toolchain default msvc
```

mcpp takes the first complete toolset in this order (2026.9.24.1+):

1. the toolset **`VCToolsInstallDir`** names — set by a developer command
   prompt, including one opened with `vcvarsall … -vcvars_ver=<toolset>`;
2. the default toolset of the instance **`VSINSTALLDIR`** (or `VCINSTALLDIR`)
   names;
3. the toolset of the first `cl.exe` on `PATH`;
4. the default toolset of the newest Visual Studio instance that has the C++
   tools, as `vswhere.exe` reports them (prerelease/Insiders included);
5. without `vswhere.exe`, the standard
   `Program Files\Microsoft Visual Studio\<year>\<edition>` paths.

`vswhere.exe` is looked for under `%ProgramFiles(x86)%`, and the standard
paths under `%ProgramFiles%` and `%ProgramFiles(x86)%`, then under `C:`
(2026.10.10.1+).

The Windows SDK is taken from, in order: `WindowsSdkDir` (with
`WindowsSdkVersion`), the SDK installed beside a managed toolset, the root the
SDK installer recorded (`HKLM\SOFTWARE\Microsoft\Windows Kits\Installed
Roots`, `KitsRoot10`, in either registry view), and `Windows Kits\10` under
`%ProgramFiles(x86)%` and `%ProgramFiles%`, then under `C:`. An SDK installed
on another drive is therefore found without a developer command prompt
(2026.10.10.1+).

An instance's default toolset is the one its
`VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt` names. A toolset is
complete when it has `include\`, `lib\x64\` and, for cl.exe builds, `cl.exe`.

It then identifies the versions involved and persists the stable spec
`msvc@system`:

```
Detected   msvc 19.44.35211 (VS 2022 BuildTools) (VC tools 14.44.35207)
           cl: C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64\cl.exe
           import std: available (std.ixx)
Default    set to msvc@system (was: llvm@20.1.7)
```

If no Visual Studio is installed, mcpp says so and offers both routes — a
pinned toolset it can install, or the Visual Studio Installer /
`winget install Microsoft.VisualStudio.2022.BuildTools`.

`mcpp toolchain list` shows the detected MSVC in a separate `System:` section,
and `mcpp self doctor` reports its status on Windows. In a manifest:

```toml
[toolchain]
windows = "msvc@system"
```

### `msvc@<toolset>` — a toolset mcpp installs and pins

```bash
mcpp toolchain list --available msvc     # what can be pinned
mcpp toolchain install msvc 14.44.35207
```

A pinned toolset that this machine already has is used where it is installed
(2026.9.24.1+): mcpp looks through every Visual Studio instance for a complete
toolset of that version, and only when none has it does it install the
payload. A partial version (`msvc@14.44`) takes the highest match. The
environment (`VCToolsInstallDir`, `VSINSTALLDIR`) takes no part in a pinned
choice, and a variable that would have chosen a different toolset is reported
in a `note:`. `mcpp toolchain list` shows the machine's toolsets under
`installed toolsets`.

`xim:msvc@<toolset>` asks for the payload only, whatever the machine has.
The payload is downloaded into mcpp's own store, several toolsets coexist,
`mcpp toolchain remove msvc@<toolset>` uninstalls one, and a manifest that
names one gets it installed automatically on first build.

```toml
[toolchain]
windows = "msvc@14.44.35207"       # an installed 14.44.35207 first, else the payload
# windows = "xim:msvc@14.44.35207" # the payload only
```

`xim:` is accepted on every family; for gcc and llvm, whose toolchains always
come from payloads, `xim:gcc@16.1.0` and `gcc@16.1.0` are the same toolchain.
It is the only namespace a toolchain spelling accepts: earlier releases
stripped any `<ns>:` prefix silently, and another namespace is now refused.

**The version is the toolset directory name** (`14.44.35207` — what
`VC\Tools\MSVC\` is named and what `-vcvars_ver` takes), *not* the cl banner
version (`19.44.35211`) and not the product year. Nothing needs to be
installed on the machine: the payload brings the compiler, the STL, and — via
its `xim:windows-sdk` dependency — the ucrt/um headers and libraries.

> **Changed:** `msvc@19.44` used to mean "use the system MSVC and verify its
> banner starts with 19.44", which was checked by `mcpp toolchain default` and
> silently ignored by builds. The version axis now names a toolset everywhere.
> A `19.x` spelling gets an error naming both replacements — `msvc@system` or
> the toolset version that machine actually has.

### Native cl.exe builds

Since 0.0.90 these work on both origins: mcpp synthesizes the INCLUDE/LIB
environment from the VC tools + Windows SDK (no `vcvarsall` involved), stages
`std.ixx`/`std.compat.ixx` as `.ifc` BMIs, compiles `.cppm` module units via
`/interface /TP /ifcOutput`, scans with `/scanDependencies`, and links with
`link.exe`/`lib.exe` through response files.

**The headers a compile read, and the compiler's text, in any language**
*(2026.11.19.1+)*. Each compile writes cl.exe's `/sourceDependencies` record,
whose paths mcpp gives ninja as the compile's dependencies, so an edit of a header
rebuilds the units that include it whatever language the installed Visual
Studio speaks and whatever code page the console uses. cl.exe, link.exe,
lib.exe and rc.exe write their text in the code page of the console they run
in (with no console, the system's ANSI code page), and mcpp reads it as such,
so their diagnostics reach the terminal and `result.json` as written. mcpp does
not set `VSLANG`: the compiler speaks the language of the user's environment
(`VSLANG`, else Visual Studio's), and `VSLANG=1033` asks for English where the
English resources are installed. A character the console's code page cannot
represent arrives as `?` from cl.exe itself; a console in UTF-8
(`chcp 65001`) keeps every character.

**Words of the GNU drivers** *(2026.12.26.1+)*. A package's flags reach the
compiler as they are written, and cl.exe and link.exe ignore a word they do not
know and go on without the header or the library it named. mcpp warns of such a
word with the package that states it and with what states the same
(`build/msvc-foreign-word`): `-l<name>` is `[runtime] libraries`, `-L<dir>` is
`[runtime] link_library_dirs`, both for every linker, and `-include <file>` is
cl.exe's `/FI<file>`, stated for that compiler:

```toml
[target.'cfg(compiler = "msvc")'.build]
cxxflags = ["/FIcstdlib"]

[target.'cfg(not(compiler = "msvc"))'.build]
cxxflags = ["-include", "cstdlib"]
```

**The Windows SDK follows the origin**, because the two origins answer
different questions and so must the SDK:

| origin | SDK selection |
|---|---|
| a payload toolset | the `xim:windows-sdk` payload installed **with that toolset**, in mcpp's own store. `WindowsSdkDir` / `WindowsSdkVersion` in the environment are **ignored**, and mcpp prints a `note:` saying so. |
| an installed toolset (`msvc@system`, or `msvc@<toolset>` found on the machine) | **`WindowsSdkDir`** (+ `WindowsSdkVersion`) if declared, then `C:\Program Files (x86)\Windows Kits\10`. |

The asymmetry is the point. A pinned toolset is a promise that two machines
compile the same source against the same headers; an environment variable that
can quietly redirect it turns the pin into a preference. A machine's own SDK,
on the other hand, can only be found by looking, and there a declared answer
outranks a scan — the same precedence `VSINSTALLDIR` has over `vswhere`.

If a pinned toolset has no SDK payload beside it (an older install, say), mcpp
falls back to the machine's SDK rather than failing — and says so, because that
build is no longer reproducible and nothing else would record it.

A root only counts as an SDK when it has **both** halves — `Include\<v>\ucrt\
corecrt.h` *and* `Lib\<v>\um\<arch>\kernel32.lib`. A root with headers and no
import libraries is skipped rather than selected, so a partially unpacked
payload cannot outrank the machine's complete SDK and turn into
`LNK1104: cannot open file 'kernel32.lib'` at the very end of a build.

The resolved SDK version is part of the build's **runtime identity**
(`ucrt@10.0.26100.0`) and therefore of the fingerprint that keys the build
cache: changing SDK changes the cache key, exactly as changing compiler does.
It is a **compatibility floor declaration**, not a payload binding like
`glibc@2.39` on Linux — `ucrtbase.dll` is a Windows component and mcpp neither
ships nor substitutes it.

**CRT model.** `/MD` by default, with the toolset's own redistributable staged
beside the artifact (`toolchain-coupled` — see [On the MSVC
runtime](#on-the-msvc-runtime) below for the full model, which applies to `cl`
and to clang++ on this ABI alike); `/MT` when either

```toml
[target.x86_64-windows-msvc]
linkage     = "static"           # the libc axis — TARGET section, or `--static`

[build]
cxx_runtime = "self-contained"   # the C++ runtime axis
```

is written down. Note which section each one lives in: `linkage` is
exact-triple only and **there is no `[build] linkage` key** — writing one gets
an "unsupported key (ignored)" warning and no static CRT. (This page said
exactly that a few sections up, and then showed the wrong form here.) On the MSVC ABI these are one physical switch — `/MT` links
the C and C++ runtimes out of the same library — so both spellings select it
and mean the same thing. It is a **whole-project** property: one `std` module
is built per project and cl bakes `_MSVC_MT`/`_MSVC_MD` into it, so a
per-role override (`cxx_runtime = { tests = … }`) is refused with a message
saying so rather than producing a module mismatch inside the ucrt headers.

### Clang on the MSVC ABI: the toolset is the sysroot

When the compiler is clang (`windows = "llvm@<version>"`, the default on a
machine with Visual Studio), the MSVC toolset is what clang compiles against:
its STL, its CRT and the Windows SDK that follows it. The target row names it
with `sysroot`, using the same spellings (2026.9.24.1+):

```toml
[toolchain]
windows = "llvm@23.1.3"

[target.x86_64-windows-msvc]
sysroot = "msvc@14.44.35207"     # or "msvc@system" (the default), or "xim:msvc@14.44.35207"
```

mcpp resolves the toolset and its SDK once, by the rules above, and passes
them to clang as `-Xmicrosoft-visualc-tools-root`,
`-Xmicrosoft-windows-sdk-root` and `-Xmicrosoft-windows-sdk-version` on every
compile, link and `std` module precompile; `std.ixx` comes from the same
toolset. The build prints the choice:

```
    Resolved sysroot msvc@system → MSVC 14.44.35207 (system: Visual Studio Community 2022) · Windows SDK 10.0.26100.0
```

and records it in `resolution.json` (`msvc_toolset`, `windows_sdk`). The
toolset directory and the SDK version are part of the build cache key, and the
SDK version is the row's runtime identity (`ucrt@<version>`), as on the cl.exe
row. On a cl.exe row a `sysroot` that names a different toolset than the
compiler is refused.

**Earlier engines** (measured with 2026.9.21.3 on a Windows runner) refuse the
whole manifest for `msvc@system` and `msvc@<toolset>`, with "is not an xpkg
reference". They accept `xim:msvc@<toolset>` but do not act on it: nothing is
installed, clang builds against the machine's toolset, and the build output
names the value as the c-abi layer. A project that depends on the toolset it
names pins mcpp 2026.9.24.1 or later, for example under `[dependencies]` of its
`xlings.toml`.

## SDK Toolchains (`emsdk`, `android-ndk`)

Two of the five toolchain spellings name an **SDK** rather than a bare
compiler: `emsdk` and `android-ndk`. Their compiler *is* clang -- so they are
not a separate compiler family, and mcpp does not pretend they are -- but the
archive brings its own sysroot, its own C library and, for both of these, its
own generated `std` module surface. That difference is what the rest of this
section is about.

### Nothing has to be declared

A target row names its own payload, and that pin is the default. Neither of
these needs a line in `mcpp.toml`:

```bash
mcpp build --target wasm32-emscripten     # resolves emsdk@6.0.9
mcpp build --target aarch64-linux-android # resolves android-ndk@30.0.16248370
```

The payload is **installed on demand** the first time a target needs it, the
same way a gcc or llvm payload is. `mcpp toolchain list` shows the pin beside
the row, and the build reports which archive answered:

```
Resolved emsdk@6.0.9 → wasm32-emscripten → …/xim-x-emsdk/6.0.9/emscripten/em++
Resolved android-ndk@30.0.16248370 → aarch64-linux-android → …/prebuilt/linux-x86_64/bin/clang++
```

### Declaring one anyway

The ordinary per-target key works, and naming the row's own payload is always
accepted:

```toml
[target.aarch64-linux-android]
toolchain = "android-ndk@30.0.16248370"

[target.wasm32-emscripten]
toolchain = "emsdk@6.0.9"
```

Use it to pin a version across machines, or to opt into a payload newer than
the row's convention. The **version** is free -- anything the index publishes
resolves -- so this is how a project moves ahead of, or stays behind, the
default.

### What cannot be overridden, and why

For these rows the pin is a **capability** rather than a convention: it is not
mcpp's preference among several payloads that could serve the target, it is the
only thing that can. So the payload NAME is fixed while the version is open:

```toml
[target.aarch64-linux-android]
toolchain = "llvm@23.1.3"        # refused
```

```
error: target 'aarch64-linux-android' cannot be emitted by 'llvm@23.1.3'.
       An Android target needs bionic, not just an aarch64 or x86_64 back end:
       its headers, its per-API-level stubs and its loader path are inside the
       NDK, and no package adds them to another compiler.
```

The refusal is not about code generation. A stock clang emits aarch64 ELF
perfectly well; what it cannot supply is the SYSTEM. Saying so at the
declaration is better than resolving llvm and failing deep inside the build,
which is what happened before this gate existed -- first `'__config' file not
found`, then `Unversioned target triples are not supported!` from bionic's own
header, neither of them naming the toolchain that could not serve the row.

`wasm32-emscripten` refuses on the same rule with its own sentence: nothing but
Emscripten emits WebAssembly.

### What belongs to the project instead

The toolchain is the SDK's; the **deployment floor** is the project's, and it
has its own key per platform -- see
[04 — mcpp.toml](04-mcpp-toml.md) §2.7.3:

```toml
[target.aarch64-linux-android]
min_api_level = 24               # Android
```

```toml
[package]
macos_deployment_target = "14.0" # Apple
```

One NDK serves a range of API levels, so the level is a project decision and
naming `android-ndk@<version>` does not pin one. Left out, mcpp reads the floor
the NDK itself declares in `meta/platforms.json`.

### The dependency scan and the archiver of emsdk

emsdk keeps `em++` in `emscripten/` and LLVM's programs in `bin/`, so neither
its scan program nor its archiver is beside its frontend. Its built-in entry
states both by role (2026.12.22.1+): `scan-deps` is `emscripten/emscan-deps`
(emsdk 4.0.3 and later), clang-scan-deps given em++'s command line, and `ar`
and `ranlib` are the payload's `bin/llvm-ar` and `bin/llvm-ranlib`. The
`wasm32-emscripten` row therefore scans each unit as the other clang rows do,
and a unit whose imports stand inside a preprocessor condition is read by the
scan; a static library is archived by the payload's archiver. A payload without
the program builds as before, without a scan edge, and such a unit is refused
naming the path the role states and `[build] scan_overrides`.
`MCPP_NINJA_DYNDEP=0` builds without the scan edges on every row.

### Running what they produce

Neither the emulator nor a device is part of the toolchain axis. A wasm module
needs an interpreter rather than an emulator, and the payload names it:
`xim:emsdk` writes `.mcpp-toolchain.json` beside itself, and its `runner` key is
the `node` of the `xim:node` payload it depends on. `mcpp run` and `mcpp test`
use that program when neither the project nor a dependency declares a runner,
so no `node` on PATH is involved. A payload's runner is one program with the
artefact path appended; it is either relative to the payload or absolute inside
the package store that holds the payload, and a path outside that store is
ignored. A payload installed before its recipe wrote the key has no descriptor,
and its artefact runs through its own `#!/usr/bin/env node` line as before. To
give such a payload a descriptor, refresh the index first and then reinstall:
`mcpp index update`, then `mcpp toolchain remove <spec>` and
`mcpp toolchain install <spec>`. A reinstall alone installs from the same recipe
again, because the index is refreshed when a resolution misses and not because a
recipe changed; measured in the sandbox verification of 2026.9.12.2. Until then
the failure is the interpreter's own (`/usr/bin/env: 'node': No such file or
directory`). Before `mcpp run` and `mcpp test` execute an artefact directly,
they read its `#!` line, and when the program it names is not there (`node` on
no directory of the artefact's PATH) a note names that program and gives these
three steps as a `help:` line, with the spec of the toolchain the build used.

For a target whose artifact runs elsewhere, the `runner` key is an argv prefix
and the session belongs to a package rather than to the engine:

```toml
[target.x86_64-linux-android]
runner = ["adb-run"]             # a program from xim:android-platform-tools

[target.aarch64-ios-sim]
runner = ["simctl-run"]          # a program from xim:apple-simulator-tools
```

A runner is an argv prefix and a *session* is not. Running a program on an iOS
simulator means choosing a device, booting it if it is not booted, waiting for
the boot, spawning, and returning the program's own exit status; a manifest
line has no beginning and no end, which is why that work lives in a package.

## The Apple SDKs Are Located, Not Installed

The three iOS rows -- `aarch64-ios`, `aarch64-ios-sim` and `x86_64-ios-sim` --
are the other shape a platform can take, and they are worth reading beside the
two SDK toolchains above because they answer the same question differently.

**The compiler is ours; only the SDK is Apple's.** Any sufficiently new clang
emits arm64 Mach-O for an iOS deployment target, so these rows pin
`llvm@23.1.3` -- the ordinary payload, the same one `aarch64-macos` uses. What
cannot be packaged is the iPhoneOS and iPhoneSimulator SDK: it ships inside
Xcode and is not redistributable. So mcpp **locates** it, through
`xcrun --sdk <name> --show-sdk-path`, exactly as it has always located the
macOS SDK.

That is why these rows carry no `sysroot` column entry: that column names a
package, and a located directory is not one. A project names the SDK through
the row's `sysroot` key instead -- `iphonesimulator@system` (the default),
`iphonesimulator@<version>`, or `{ path = "..." }` -- and `SDKROOT` is read on
every host, so an SDK a developer produced from their own Xcode.xip on Linux
(with xtool, for example) is located the way one inside Xcode is. mcpp locates
it and never distributes it. The SDK's own `libSystem.tbd` says which
architectures it carries, and a row whose slice is missing is refused naming it.

```bash
mcpp build --target aarch64-ios        # resolves llvm@23.1.3 + the iPhoneOS SDK
mcpp build --target aarch64-ios-sim    # resolves llvm@23.1.3 + the Simulator SDK
```

## The target base: `sysroot` (2026.10.24.1+)

A sysroot is not a layer. It is the **prebuilt supplier** of a target's lower
layers ([docs/22](22-target-side.md)): a directory organised the way the target's
driver expects, supplying `c-abi`, usually `kernel-abi`, and possibly `c++-abi`,
`compiler-runtime` and platform libraries. mcpp calls it the **target base** and
keeps the key name `sysroot`. One statement of it is resolved once, and every
reader uses that result: the compile and link lines, the dependency scan, the
`std` module, the artifact's loader and run path, closure validation, the
fingerprint, the reports, `mcpp pack` and the runner.

### Spellings

```toml
[target.x86_64-linux-gnu]
sysroot = "xim:glibc@2.39"                    # a package (a team's private index works too)
sysroot = "glibc@system"                      # this machine's own root
sysroot = { path = "third_party/sysroot" }    # a directory, relative to this file
sysroot = { path = "/opt/exotic", provides = ["mcpp:c-abi=glibc"] }
sysroot = ""                                  # no prebuilt C library

[target.aarch64-ios-sim]
sysroot = "iphonesimulator@18.5"              # a located SDK of a given version
```

The locator families are the industry's words: `glibc`, `musl`, `msvc`, and
xcrun's SDK names `macosx`, `iphoneos`, `iphonesimulator`. A family must agree
with the row (`musl@system` on a `-gnu` row is refused, naming the spellings the
row accepts). `glibc@<version>` without a namespace is the package
`xim:glibc@<version>`. `{ path = "/" }` is the same statement as `<libc>@system`.
The table has two keys, `path` and `provides`. Which spellings each row takes is
listed in [SPEC-006 appendix A](specs/toolchain-management.md).

### Precedence of statements

The first of four tiers applies:

| Tier | Source |
|---|---|
| override | `--sysroot`; `MCPP_TARGET_<TRIPLE>_SYSROOT`; `MCPP_SYSROOT` (`none` = `""`, empty = unset) |
| project | `[target.<triple>].sysroot` in `mcpp.toml`; then `[toolchain] { path, sysroot }`, or a toolchain phase that states `sysroot` |
| machine default | `[target.<triple>].sysroot` in `~/.mcpp/config.toml`, then the system `config.toml` |
| engine default | the target row's own column, or the ecosystem's base |

A team states its base in `mcpp.toml`. A sysroot a project names is the project's
to provide, and when it is missing the error says so and lists three ways to make
it exist: publish it as a package in the team's index, keep it in the repository
at that relative path, or agree on a path for the team. A machine that needs a
different one sets `MCPP_TARGET_<TRIPLE>_SYSROOT` or writes it in its own
`config.toml`. Build programs and host tools are built on the host's own base and
never read a target's.

### Measurement

The driver is asked where the C runtime is (`-print-file-name=crt1.o`), and the
preprocessor which C library and which version (`__GLIBC__`, `__BIONIC__`,
`__PICOLIBC__`, `_NEWLIB_VERSION`, `__EMSCRIPTEN__`; musl by its loader). The one
layout rule mcpp knows is Debian multiarch: a gcc built without multiarch support
finds no `crt1.o` in `/usr/lib/<tuple>`, and mcpp then supplies the tuple's
directories to that driver only. `provides` checks a measurement, or stands in for
one that cannot be made; a directory with neither is a library prefix, and is
refused.

The runtime of the C++ library a build uses has a floor. gcc 16's
`libstdc++.so.6` needs `GLIBC_2.38`, so a glibc 2.31 base is refused before
anything compiles; the libc++ of llvm 20 to 23 needs `GLIBC_2.34`:

```
error: [target.x86_64-linux-gnu].sysroot (mcpp.toml:7): gcc 16.1.0's runtime requires glibc >= 2.38
       (libstdc++.so.6: GLIBC_2.38), and this sysroot provides glibc 2.31.
```

### The artifact's runtime

A native, dynamically linked artifact **binds** its base: PT_INTERP is the base's
loader and RUNPATH names the base's C library directory, so the program runs on
the C library it was compiled against. `glibc@system` binds through the host's
standard loader and adds no RUNPATH. A cross target and the Apple and MSVC rows
treat the base as a **floor**. The base's identity -- its statement, its root and
the size and time of the files it was measured by -- enters the fingerprint, so a
sysroot rewritten in place rebuilds. For such a build `mcpp pack` reports the highest glibc the
program and its packed libraries need and writes it to `HOST-REQUIREMENTS`.

```
       Using sysroot glibc 2.31 ← third_party/sysroot  [custom · mcpp.toml:12]
```

`mcpp why sysroot` prints the whole resolution; `resolution.json` carries it as
`base`. mcpp never writes into a sysroot it did not create.

### The base of the `*-openkal` rows (2026.12.26.1+)

`ld.lld` links an ok image itself, so there is no driver that knows a sysroot. The
base of these rows is a package that mcpp reads as a package of the dependency
graph: its headers, its `[c-abi]` table and its `std` module mean what they mean
for any other supplier of a layer ([22](22-target-side.md)). The platform names it,
and a build takes its layers from there unless something says otherwise:

| Statement | Origin of the C library, the C++ run-time and the compiler's |
|---|---|
| none | the base package the platform names, built already |
| `sysroot = "source"` | the platform's own packages of the three layers, compiled by this build |
| a dependency, or `[target.'cfg(os = "openkal")'.layers]`, that supplies one of them | that supplier, and the platform's packages for the others |

```toml
[target.'cfg(os = "openkal")']
sysroot = "source"
```

The base is one library, so it is taken whole or not at all: the platform's gives
way to another supplier of one of its layers, and one that the project names itself
beside such a supplier is refused (reason `target-base`). Both origins give the
same headers and conventions, and an archive made over one links over the other.
`sysroot` is accepted under a `cfg(...)` selector on every row *(2026.12.26.1+)*; a
table named by the triple comes before it.

## The source of each tool (2026.10.1.3+)

A build uses a toolchain, the payloads its plugins declare, and the tools those
plugins run. Each of them has one source, and a build whose sources are all the
ecosystem's prints exactly what it printed before this existed.

| class | meaning |
|---|---|
| `managed` | the ecosystem's default: nothing was written |
| `pinned` | a managed payload or toolchain at a version a manifest or the machine default chose |
| `custom` | a path stated in `mcpp.toml`, an environment variable, or `config.toml` |
| `program` | decided by a build program |
| `host` | found on `PATH`, with its version stated by nobody |

Anything but the first two gets a line of its own, naming what it is, where it
came from, and the statement that chose it:

```
   Resolving toolchain
   Bootstrap llvm@23.1.3 → @mcpp/registry/data/xpkgs/xim-x-llvm/23.1.3/bin/clang++
       Using toolchain clang 23.0.0git ← /opt/acme-llvm   [program · build.mcpp:9]
      Target x86_64-unknown-linux-gnu
       Using xim:cmake ← /usr/bin/cmake                   [custom · mcpp.toml:22]
   Compiling app v0.1.0 (.)
    Finished dev [unoptimized + debuginfo] in 2.51s · custom: xim:cmake; program: toolchain
```

The tag carries the whole statement, so the line reads the same without colour.
A tool a plugin took from an overridden payload is the same statement as that
override, and is reported once.

`mcpp why sources` lists every source with what was consulted for it;
`mcpp why tool <name>` and `mcpp why payload <ns:name>` narrow it to one.
`--format json` answers the same as `mcpp.why.sources`, and every build writes
the record into `target/.build/<key>/resolution.json`.

### `--managed-only` — refuse anything but the ecosystem's

```bash
mcpp build --managed-only          # or MCPP_MANAGED_ONLY=1
```

A build whose toolchain, payload or plugin tool came from anywhere else is
refused, naming each one and where it was stated. It is what a release build or
a reproducibility audit asks for; the fast paths decline under it, because the
sources are decided by the resolution it skips.

## The host surface mcpp keeps, and the reason for each

The rule this engine is arranged around: **a build is reproducible only if the
tools that made it came from somewhere the next machine can get them from.**
Every tool a build uses therefore comes from the dependency graph or from
xlings, and the list below is the whole of what does not -- each entry with the
reason it cannot.

| item | route | the reason it is not the ecosystem's |
|---|---|---|
| **the machine's xlings** | only where a home's provider is it (`[xlings] provider = "xlings"`, decided once when the home is initialized; [25](25-home-indices-and-store.md) §5). Otherwise the registry is written by the libxlings mcpp links, and no xlings program takes part *(2026.12.20.1+)*. | A person's own xlings home is reused rather than duplicated. The decision is recorded, and the program is checked against mcpp's requirement table on every run. |
| **an Apple SDK** | located through `xcrun`, never installed | Not redistributable. There is nothing to package, and the refusal says so before any payload is resolved. |
| **the iOS simulator runtime** | `simctl`, through `xim:apple-simulator-tools` | The same. |
| **an assembler (`nasm`)** | the pinned `xim:nasm` first; the host's only when that route could not serve, and **named in the build report** when it is used | An offline machine that already has a usable assembler can still build. It used to be the other way round -- see below. |
| **a C++ compiler on PATH (`$CXX`, else `g++`)** | `mcpp self env` only | That command's job is to report on the host. `mcpp self doctor` reports the toolchain a build in the current directory resolves instead (2026.10.17.1). The build path sets the compiler from a resolved payload at every branch that reaches the probe, and refuses when the payload cannot be resolved rather than falling through to PATH. |
| **a command interpreter (`/bin/sh`, `cmd.exe` on Windows)** | `run_shell_deadline` for `[hooks]`, `run_streaming_bounded` for the xlings CLI, and on POSIX the detached codegen command (on Windows that command reaches CreateProcess as ninja's rules do, 2026.12.20.1+) | A hook is a line the USER wrote in shell syntax. Shipping a shell would change the language that line is read in, so the thing mcpp depends on here is not a tool it could package -- it is the host's agreement about what that line means. |
| **the MSVC toolset and the Windows SDK** | `msvc@system`, which a user names; a pinned `msvc@<toolset>` found installed on the machine; or a managed toolset that has no SDK payload beside it | Not redistributable, the same category as the Apple SDK. A managed toolset BINDS its SDK and ignores `WindowsSdkDir` even when set, because a pin the environment can overwrite is not a pin; the fallback to the machine's SDK works, is not reproducible, and carries a note saying so (`SdkChoice::note`, which the caller must surface). |

That list is meant to be exhaustive, and it is derived rather than remembered.
Four sweeps over `src/` and `modules/` reach it. Every PATH lookup
(`invocation::which`) -- each is a row above, a tool `[build] allow_host_tools`
admits (ninja, patchelf), or a program the user named by its name (a local
toolchain, a source of a program, a runner): `toolchain/probe` for `$CXX`,
`provider/decision` for xlings, and `xlings/xlings` for the assembler. Every string literal rooted at `/usr`, `/bin`, `/opt` or
`/etc`. Every `cmd.exe` and `COMSPEC` use. And every `getenv` naming something
a host toolchain sets -- `CXX`, `SDKROOT`, `WindowsSdkDir`,
`WindowsSdkVersion`, `VSINSTALLDIR`, `MACOSX_DEPLOYMENT_TARGET` (the other
`getenv` reads are mcpp's own `MCPP_*` knobs and `HOME`, which name no host
tool). The first version of this table
was written from the first sweep alone and was missing the last two rows; the
sweeps are written down here so that the next reader checks the list rather
than trusting it.

Two results of those sweeps are worth naming because they point the other way.
`mcpp.toolchain.registry` REFUSES a payload descriptor whose `frontend` names
`/usr/bin/g++` or climbs out with `../` -- and validates it as a string rather
than through `std::filesystem::path`, because `path("/usr/bin/g++")
.is_absolute()` is false on Windows, where the guard therefore did not look
(measured 2026-09-11). And `src/runtime/elf` writes `/usr/lib` and `/usr/lib64`
only to MODEL what a loader will search at run time; mcpp reads nothing there.

Everything else comes from the graph or from xlings, including the ones most
often assumed to be the host's: the compiler and the linker (a payload), the
C library and the C++ runtime (packages), ninja (a library mcpp links; the
`ninja` program build programs are told of is a payload), `patchelf` (xlings), and
`ar` / `strip` / `objcopy` (derived from the resolved toolchain's own
directory, never a bare name -- `mcpp.toolchain.registry::binutils_tool`
returns an existing absolute path or nothing).

**The assembler was the one that pointed the wrong way, and it is worth
recording rather than quietly turning around (2026.9.20.1).**
`find_usable_nasm` asked PATH before it looked in the sandbox. A machine with
an assembler installed assembled with that one; a machine without downloaded
the pinned copy. Three machines could produce three different objects from one
source tree, and no line of either build said which assembler it used. The
order is now the other way, and when the host copy is the one that served, the
build says so:

```
warning: the assembler for this build is the host's ('/usr/bin/nasm'), not the one this engine pins
  impact: two machines can assemble the same source with different assemblers, and the build records only this line
  help: run `xlings install nasm` so the pinned copy is used
```

**A host tool that reaches a build is not by itself the defect. A host tool
that reaches a build silently is.** That is why the entries above are a table
rather than a prohibition: each is reachable, each has a reason, and each says
so where it is used.

### System headers: none are the host's (2026.10.8.1+)

A build on a managed C library searches no system header directory of the
host. The managed glibc and `linux-headers` supply the whole system header
surface, and each compiler family is closed against the host's copy:

- **clang** carries `-nostdlibinc` on the native Linux rows. The driver keeps
  its own resource headers and stops its fallback to `/usr/include`, including
  when the driver configuration file is bypassed. A directly invoked
  `clang++` reads the same token from the configuration file mcpp regenerates
  after installation.
- **GCC** compiles with `--sysroot=<the xlings subos>`, so its search ends at
  the subos's `usr/include`. When no usable subos exists, it falls back to the
  payload layout and receives `-isysroot <the C library payload>`, which
  replaces the sysroot recorded when the compiler was built: that recorded
  path belongs to the machine that built the compiler and is otherwise
  searched wherever it happens to exist.

A header that only the host has is therefore not found. A project that needs
one names the directory in its own manifest, where the dependency on the host
is visible:

```toml
[build]
cflags   = ["-idirafter", "/usr/include"]
cxxflags = ["-idirafter", "/usr/include"]
```

`-idirafter` places the directory after the managed headers, so the C library
the build links against still supplies its own declarations. `allow_host_libs`
does not change the header search: it concerns the libraries a link may
resolve from the host.

### The host surface this adds, named and bounded

Four items, all macOS-only, all in the category a proprietary runtime that
exists only on its own operating system occupies; the last two serve the device
row alone:

| the item | reached through | the permission |
|---|---|---|
| the iPhoneOS / iPhoneSimulator SDK | `xcrun` | not redistributable; there is nothing to package |
| the simulator runtime | `simctl`, via `xim:apple-simulator-tools` | the same |
| signing (device rows) | `codesign`, through the `dist-apple` plugin | the same: Apple's tool, with the developer's identity in the keychain |
| a device | `devicectl`, through `xim:apple-device-tools` (`devicectl-run`) | the same; part of Xcode |

Everything else is ecosystem: the compiler, the C++ runtime, the linker and the
packaging. No item is reached by a fallthrough -- each is asked for
deliberately, and its absence is a refusal that names it:

```
error: target aarch64-ios needs the iphoneos SDK, which this machine does not provide.
       It is not redistributable, so mcpp LOCATES it rather than installing it:
       `xcrun --sdk iphoneos --show-sdk-path` must answer, which needs Xcode on
       macOS (not the Command Line Tools alone -- those ship the macOS SDK only).
       Check `xcode-select -p`, and note that the compiler is not what is
       missing: these rows pin `xim:llvm`, which every other Apple row also uses.
```

The refusal arrives **before** any payload is resolved. An Apple SDK is not
something a dependency can supply, so there is nothing a later step could learn
that would change the answer -- and a machine without Xcode should not download
a compiler before being told the compiler is not what is missing.

### The C++ runtime and the compiler runtime are packages on these rows

The payload's static libc++ is a macOS object, which ld64 refuses in an iOS
link, and its resource directory carries `libclang_rt.osx.a` and no `ios` or
`iossim` archive. Both layers therefore come from the dependency graph, as
the C library and the builtins do on the bare-metal rows:

```toml
[target.'cfg(os = "ios")'.dependencies]
llvm.libcxx               = "22.1.8.2"   # libc++ and libc++abi as source, with the std module
llvm.compiler-rt-builtins = "22.1.8.5"   # __isPlatformVersionAtLeast and the generic routines
```

A framework declares the two lines once and every application inherits them.
The report names both layers as the graph's, the link carries `-nostdlib++`,
and the artifact's load commands name no `libc++.1.dylib`: the headers a
translation unit is compiled against, the module it imports and the objects it
links are one release by construction.

Without the first declaration the runtime is the SDK's libc++. A program that
does not import `std` then takes the SDK's headers too
(`-nostdinc++ -isystem <sdk>/usr/include/c++/v1`) and links `-lc++`. A program
that imports `std` keeps the payload's module and headers over the SDK's
dylib, as every iOS build did before this release; the two are different
releases of libc++, and prepare reports the pairing once, naming the two lines
above, because it links until an inline path in the newer headers names an
export the older dylib lacks. Without the second declaration, prepare reports
once that the payload has no compiler runtime for the platform; a program that
never reaches an availability check links regardless.

### The deployment target

`[build] ios_deployment_target` sits beside `macos_deployment_target`, and the
two are separate keys for one reason: `"14.0"` is a macOS version and means
nothing to an iOS SDK. Only one of them can apply to any given target, so they
share a single slot in the build fingerprint.

```toml
[build]
ios_deployment_target = "18.0"
```

It is carried by the **effective triple** and nowhere else:

```
Target aarch64-ios     → arm64-apple-ios18.0
Target aarch64-ios-sim → arm64-apple-ios18.0-simulator
```

which are Apple's own spellings. No `-miphoneos-version-min` flag is emitted:
the triple fully determines the platform and the minimum, and a flag would be a
second place answering a question the triple already answers. Leaving the key
unset is legal and means the located SDK's own version, which mcpp reads from
`xcrun --sdk <name> --show-sdk-version` and writes into the same slot: clang's
own default for an unversioned iOS triple is older than any SDK on the machine
(it refused thread-local storage, which libc++abi uses; measured on Xcode
16.4), so the triple is versioned before the driver sees it. Android differs
in the other direction: bionic refuses an unversioned triple outright.

### The simulator's shape, and its boundary

The simulator is two rows and not a flag on the device row. A simulator build
has its own SDK, produces an object naming its own platform
(`LC_BUILD_VERSION` reports `IOSSIMULATOR` rather than `IOS`), and takes a
different deployment-target segment. Both architectures exist because the
simulator runs the **host's** architecture: an Apple-silicon machine needs
`aarch64-ios-sim` and an Intel one needs `x86_64-ios-sim`.

The device row keeps `runner` unset. An artifact cannot be run off an iOS
device without a signature the developer owns, which is not something a build
tool can supply.

## The standard library modules: `std` and `std.compat`

A toolchain provides `import std` when its standard library ships the module
source, and `import std.compat` when it ships the second one beside it. The two
are read from one directory and offered as a pair (2026.10.5.2+):

| Standard library | `std` | `std.compat` |
|---|---|---|
| libstdc++ (GCC 15 and later) | `bits/std.cc` | `bits/std.compat.cc` (2026.10.5.2+) |
| libc++ | `std.cppm` | `std.compat.cppm` |
| MSVC STL (cl.exe and the llvm row on the MSVC ABI) | `modules/std.ixx` | `modules/std.compat.ixx` (llvm row 2026.10.5.1+) |
| a package (`[package] std-module`) | its `std-module` | its `std-compat-module`, or none |

Each module is compiled once per configuration into the global cache, and
`std.compat` only when a unit of the build imports it (2026.10.5.2+). A build
that imports `std.compat` from a library that does not provide it is refused
before any compile, naming the library.

A clang driver is asked where its `std` module source is: the module manifest
(`-print-library-module-manifest-path`), then the directory of `libc++.a`, then
`share/libc++/v1/` beside the driver. A build asks with the words the module's
precompile is given (its `--target`, its base, `-stdlib=libc++`), and takes an
answer only inside the toolchain's tree (the directory a path-named toolchain
names, or the one above the driver's `bin/` and the one its driver resolves
to) or the target base; `[build] allow_host_libs = true` takes any answer, and a
compiler of the host, neither managed nor named by path, is not held. An answer
outside is not taken and the next question is asked. When no answer is taken,
`import std` is refused naming each answer not taken (2026.12.4.1+).

A GCC's `std` module source is looked for under `include/c++/<version>/` above
the driver, then under `<triple>/include/c++/` for a driver named
`<triple>-g++`; where neither holds it, the driver is asked for libstdc++'s
module manifest (`-print-file-name=libstdc++.modules.json`, GCC 15 and later),
whose `source-path` names the file (2026.12.20.1+). The manifest answers a
toolchain whose headers lie under `lib/gcc/<triple>/<version>/include/c++/`,
as in Arm's GCC for `aarch64-windows-gnu`.

## Project-Level Version Pinning

If a project needs to pin a specific version rather than rely on the global default, declare it in the project's `mcpp.toml`:

```toml
[toolchain]
default = "gcc@16.1.0"
linux   = "gcc@16.1.0"
macos   = "llvm@23.1.3"
```

A project-level declaration takes precedence over the global default configuration.

## Targets & Cross Builds

```bash
mcpp build --target x86_64-linux-musl        # fully static ELF
mcpp build --target aarch64-linux-musl       # cross-arch (aarch64 on x86_64)
mcpp build --target x86_64-windows-gnu       # Windows PE from Linux
```

`--target` is validated against the known-target vocabulary (see the README
platform table, which mirrors it): a typo is a **hard error with a
suggestion** (`did you mean 'x86_64-linux-musl'?`) — never a silent host
build. Custom triples outside the vocabulary are allowed when an explicit
`[target.<triple>]` section declares them in `mcpp.toml`.

Each known target carries a convention: its pinned toolchain (installed on
demand) and its default linkage (`*-linux-musl` and `x86_64-windows-gnu`
default to static). An explicit `[target.<triple>]` section overrides both:

```toml
[target.x86_64-linux-musl]
toolchain = "gcc@16.1.0"
linkage   = "static"
```

### A convention may be overridden. A capability may not.

The pin on a **hosted** row answers *which payload supplies this target's C
library*, so a project that supplies one itself may name any compiler — that is
the escape hatch the whole openkal ecosystem is built on. What it may not do is
name a different compiler and supply nothing:

```
$ mcpp build --target x86_64-linux-musl        # [toolchain] default = "llvm@…"
error: target 'x86_64-linux-musl' takes its C library from the 'gcc@16.1.0'
       payload, and 'llvm@23.1.3' has none here.
```

Two rows answer a different question, and their pin cannot be overridden at all:

| row | reason |
|---|---|
| every `*-none-elf` | no per-host cross payload exists; clang and lld are cross-compilers by construction and gcc is not |
| `x86_64-windows-musl` | no gcc payload emits a PE with a musl C library — the mingw payload emits PE with the MinGW CRT, which is the separate `-gnu` row |

```
$ mcpp build --target riscv64-none-elf         # [toolchain] default = "gcc@…"
error: target 'riscv64-none-elf' cannot be emitted by 'gcc@16.1.0'.
```

**Both refusals are decided where the decision is made**, not left to the
compiler. Before 2026.8.26.1 the first ran the whole build and died at the link
on `crtbeginT.o (bare name)`, and the second produced
`g++: error: unrecognized argument in option '-mabi=lp64d'` — a message about an
option, for a decision made a hundred lines earlier.

A program classifying these reads `data.reason` from
`mcpp why toolchain --format json` (`convention-unreplaced` / `capability-pin`)
rather than the sentence — see [chapter 11](50-machine-output.md).

A project can set its *default* build target — this is where "this project
ships fully-static" belongs (static output is a product property, not a
compiler-family property):

```toml
[build]
target = "x86_64-linux-musl"                 # ≙ cargo's build.target
```

Combined with `mcpp pack --mode static` this produces a fully static release
package; for a complete example, see
[`examples/03-pack-static`](../examples/03-pack-static/).

## Uninstalling

```bash
mcpp toolchain remove gcc@16.1.0
```

## Resetting the Sandbox

```bash
rm -rf ~/.mcpp                              # remove the entire sandbox
mcpp build                                  # the next build triggers first-run installation again
```

## Environment Variables

mcpp's runtime behavior can be adjusted with the following environment variables:

| Variable | Purpose |
|---|---|
| `MCPP_HOME` | Override the sandbox location (default `~/.mcpp/`); an absolute path takes top priority |
| `MCPP_NO_AUTO_INSTALL=1` | Disable automatic toolchain installation; useful for CI and offline environments |
| `MCPP_OFFLINE=1` | Never touch the network; equivalent to global `--offline` |
| `MCPP_NO_COLOR=1` / `NO_COLOR=1` | Disable colored output |
| `MCPP_LOG_LEVEL=debug\|info\|warn\|error\|off` | Log level |
| `MCPP_TOOLCHAIN=path:<dir>` | Build with the toolchain in that directory, for this build |
| `MCPP_XLINGS_OVERRIDE_<NS>_<NAME>` | Where that payload comes from (`path:<name>` looks it up on PATH) |
| `MCPP_MANAGED_ONLY=1` | Refuse a build whose sources are not the ecosystem's |

When `MCPP_HOME` is not set explicitly, mcpp locates the sandbox automatically based on the parent directory of the binary (after a release tarball is extracted to `~/.mcpp/`, `~/.mcpp/` is the home), so the release build runs without any environment variable configuration.


## ABI Capability Enforcement

A dependency can declare an `abi:<name>` capability (for example, `compat.glfw` declares `abi:glibc`). When the resolved toolchain's ABI does not satisfy any dependency's abi requirement, the build **fails early** with a suggested fix (for example, a musl-static toolchain encountering an abi:glibc dependency), replacing deeper link/header errors. Inspect with: `mcpp why toolchain`.

## Known Toolchain Hazard: Operator Templates in Module Interfaces (Clang 20+)

A module that exports **replacement operator templates** can poison name
lookup for that operator in every importer when compiled by Clang 20 or 22:
any translation unit that `import`s the module and uses that operator — **on
any type at all** — crashes the frontend (SIGSEGV). GCC 16 and Clang 18 are
unaffected, so this is a regression somewhere between Clang 18 and 20.

This bites the module-package pattern directly. Wrapping an upstream header
whose operators are `static inline` templates, and mirroring their signatures
with a trivially-true constraint (the standard mixed-TU subsumption recipe),
is exactly how it is reached.

**The rule of thumb:** every template parameter should be pinned by the
**first** function argument. Shapes that break this are the poisonous ones:

```cpp
// Poisonous — `n` and `l` are not determined by argument 1
template<typename T, int m, int n, int l>
Matx<T, m, n> operator*(const Matx<T, m, l>& a, const Matx<T, l, n>& b);

// Poisonous — second typename appears only in argument 2
template<typename T1, typename T2, int n>
Vec<T1, n>& operator+=(Vec<T1, n>& a, const Vec<T2, n>& b);

// Fine — every parameter is pinned by argument 1
template<typename T, int m, int n>
Matx<T, m, n> operator+(const Matx<T, m, n>& a, const Matx<T, m, n>& b);
```

The crash is **name-keyed**: one poisoned `operator*` declaration makes every
`x * y` in every importer crash, for entirely unrelated types. The function
body is irrelevant.

**The workaround** is to deduce whole operand types and constrain them,
rather than destructuring them in the parameter list. It stays
call-compatible, and mixed-TU semantics survive because the upstream
exact-pattern `static inline` remains more specialized and still wins there:

```cpp
template<typename MA, typename MB>
    requires pick<typename MA::value_type>
          && __is_same(MA, typename MA::mat_type)
          && __is_same(MB, Matx<typename MB::value_type,
                               (int)MA::rows, (int)MA::cols>)
inline MA& operator+=(MA& a, const MB& b);
```

Tracked as [mcpp#256](https://github.com/mcpp-community/mcpp/issues/256).
`tests/e2e/150_clang_module_operator_template.sh` is a canary over the
bundled LLVM toolchains, so a future Clang bump that fixes — or re-breaks —
this becomes visible instead of silently changing what packages can express.

## Known Toolchain Hazard: `std::find` Over a Wide Trivially Comparable Type (clang + MSVC STL 14.51)

A translation unit that calls `std::find` over a trivially copyable type wider
than eight bytes fails to compile inside the standard library when the compiler
is clang and the standard library is the MSVC STL at 14.51 (Visual Studio 18):

```text
xutility:320:23: error: static assertion failed: unexpected size
xutility:6542:49: note: in instantiation of function template specialization
  'std::_Find_vectorized<const T, T>' requested here
```

This is the shape of mcpp's default Windows toolchain, clang targeting
`x86_64-pc-windows-msvc`, so the failure surfaces through `mcpp build` although
nothing in mcpp or in the program is wrong. The MSVC STL admits the type to its
vectorized path through a clang-only trait that has no upper size bound, and
the function it dispatches to implements 1-, 2-, 4- and 8-byte elements only.
MSVC's own front end never takes that path. The same source compiles against the
MSVC STL 14.3x that `windows-2022` ships.

The defect is upstream, tracked as
[microsoft/STL#6294](https://github.com/microsoft/STL/issues/6294). Two
workarounds were measured downstream:

- Give the element type a user-written `operator==` instead of a defaulted one.
  The type is then not trivially equality-comparable, and the STL keeps its
  scalar path.
- Build on an image whose MSVC STL predates 14.51, such as `windows-2022`.

Tracked as [mcpp#609](https://github.com/mcpp-community/mcpp/issues/609).

## Known Toolchain Limitation: Coroutines on the 32-bit x86 Microsoft ABI (clang 23)

clang 23 does not support C++20 coroutines on `i686-pc-windows-msvc`. It does
not predefine `__cpp_impl_coroutine` for that target, and it reports code that
uses coroutines there with `-Wcoroutines-unsupported-target`. clang 22.1.8 and
every other target mcpp builds for, including `x86_64-pc-windows-msvc` and
`i686-pc-windows-gnu`, still predefine the macro.

The MSVC STL keys `<coroutine>` on that macro, so the header is empty on this
target. Two failures follow:

- **The C++23 std module.** `std.ixx` includes `<generator>` under C++23, and
  `<generator>` uses `coroutine_handle` and `suspend_always` without checking
  for them. The precompile stops inside `generator`.
- **Code that uses coroutines.** The compile stops at `use of undeclared
  identifier 'std'` and `std::coroutine_traits type was not found`, before
  clang's own coroutine diagnostic is reached.

mcpp follows the compiler. It does not define the macro and does not alter the
std module; it appends a note to either failure, naming the cause and the
options. The note is decided after the failure, from the failed command and a
`-dM -E` probe of the same compiler and target, so a build that succeeds is not
affected and the note disappears when the compiler or the STL changes.

The options, in the order the note gives them:

- Build the package as C++20. `import std` and `import std.compat` do not
  include `<generator>` there and build on this target. This does not make
  coroutines available.
- Name an LLVM that still enables coroutines for this target:

  ```toml
  [target.i686-windows-msvc]
  toolchain = "llvm@22.1.8"
  ```

  The newer compiler treats coroutines on this ABI as unsupported; code that
  uses them on this target does so at its own risk.

Defining `__cpp_impl_coroutine` in a project is not a workaround and is not
recommended. It switches on a feature the compiler has declared unsupported for
this ABI, and mcpp gives no guarantee about the result. A project that defines
it anyway writes it in `dialect_cxxflags`, which reaches the std module's
precompile, the scan and every C++ unit ([04 — mcpp.toml](04-mcpp-toml.md)):

```toml
[target.i686-windows-msvc.build]
dialect_cxxflags = ["-D__cpp_impl_coroutine=201902L"]
```

In `cxxflags` the std module's precompile does not see it.

`i686-windows-msvc` is a `preview` row of the target table *(2026.11.22.1+,
mcpp#996)*, served by the msvc provider as `x86_64-windows-msvc` is; x86_64
Windows runs its programs (WOW64). A project needs no `[target.i686-windows-msvc]`
section to build it. Before, it was a custom triple that required the section.

## Known Toolchain Limitation: GCC Modules Under a Non-ASCII Path (gcc 16)

GCC's module mapper protocol (libcody) cannot parse its own encoding of a byte
outside ASCII. When the gcc toolchain lives under such a path -- an mcpp home
under `/home/张三/` or `…/家/` -- every `#include` of the standard library fails
while the `std` module is precompiled:

```
error: cannot determine '#include' translation of …/家/…/bits/stdc++.h:
       malformed string 'ERROR 'unrecognized \'INCLUDE-TRANSLATE…
```

A path with a space builds. mcpp names the cause after that error (2026.10.24.1+);
the remedies are a home on an ASCII path (`mcpp self init --home <dir>`) or the
llvm toolchain, whose modules do not use that protocol.

## The C++ runtime contract (`cxx_runtime`)

`cxx_runtime` states what the produced artifact promises about the machine that
runs it. It is a **distribution** property, not a build one — it describes the
runtime dependency set, and the flags that deliver it differ per platform.

> **A target with no C++ in it has no C++ runtime contract to honour.** mcpp
> links such a target with the C driver and leaves the C++ runtime flags off the
> line entirely, so a pure-C shared library does not acquire a dependency on
> `libstdc++`/`libc++` it has no use for. One C++ translation unit anywhere in
> the target puts the whole target back on the C++ driver. This is derived from
> the sources — there is no key for it.

```toml
[build]
cxx_runtime = "self-contained"          # applies to every target (the default)

# or, per role:
[build.cxx_runtime]
default = "self-contained"              # executables
tests   = "host-coupled"                # test binaries never leave this machine
shared  = "self-contained"              # shared libraries (see below — the
                                        # default differs by target format)

# or, per target triple — beside `linkage`, which is the same axis:
[target.x86_64-linux-gnu]
cxx_runtime = "host-coupled"            # e.g. this build is for a distro package
```

| value | the artifact needs, at run time | typical use |
|---|---|---|
| `self-contained` (default) | no C++ runtime outside itself | shipping a binary |
| `toolchain-coupled` | the C++ runtime of the toolchain mcpp installed | local iteration |
| `host-coupled` | whatever the driver resolves by default (the system runtime) | distro packaging, `dlopen` plugins that must share a runtime with their host |

**Self-contained by default (portable by default)**: on macOS this statically
links LLVM's bundled libc++/libc++abi — the system libc++ would otherwise pin the
runnable version to the build machine's OS (older systems lack newer symbols, e.g.
the support symbols behind `std::print`), and only static linking can truly deliver
the `macos_deployment_target` floor. On Linux/MinGW it is `-static-libstdc++` (GCC)
or the whole-link `-static` (MinGW); on a Linux clang/libc++ toolchain it links
libc++.a/libc++abi.a/libunwind.a explicitly. A lower macOS floor (11–13) requires a
self-built libc++ archive (already verified to work, a data-level switch, available
on request).

**Shared libraries are the one role whose default depends on the target format**,
because the hazard does. A `.so`/`.dylib`/`.dll` is not a small executable — it is
loaded *into* a process that already has a C++ runtime.

| target | default for `kind = "shared"` | reason |
|---|---|---|
| ELF (Linux, …) | `toolchain-coupled` | ELF has one global symbol namespace and the first definition loaded wins. A `.so` that statically embedded libstdc++ **exports** it, and the executable linking that library binds *its* `std::` references there — its own `self-contained` contract silently becomes a no-op, and its C++ runtime is whichever build of that library happens to load. |
| Mach-O | `self-contained` | the mechanism there is already `-load_hidden`, i.e. hidden visibility, so dyld never unifies those symbols; and toolchain-coupled is not available on macOS at all (see the note below). |
| PE, GNU ABI (MinGW) | `self-contained` | PE has no global symbol namespace — imports resolve per-DLL by name, so a DLL's private runtime cannot be picked up by anything else. The MSVC ABI's own default is a separate rule — see [On the MSVC runtime](#on-the-msvc-runtime) below. |

Setting `shared = "self-contained"` on ELF is supported and does exactly what it
says: the library embeds the runtime. mcpp additionally passes
`-Wl,--exclude-libs` for the standard-library archives, so the embedded copy stays
out of the library's dynamic symbol table and cannot be picked up by anything that
links it. Template instantiations emitted by the consuming code (weak/COMDAT `std::string`
symbols and the like) are still exported — that is the intended C++ ABI behaviour
and is not the leak this guards against.

A project-wide `cxx_runtime = "…"` (or `static_stdlib = false`) applies to shared
libraries too: a human said what the whole project promises. The format-specific
default applies only when nobody said anything.

**The contract is that of the package being built.** `cxx_runtime` is a key of the
whole build and is read from its root alone
([SPEC-004 §2](specs/manifest-semantics.md)). A program's statement is therefore
that of every shared library it is built with, and a dependency's own statement
acts in the builds that package is the root of: a library needs no value that
defers to its consumer. A program that shares the system's runtime with its C++
libraries on macOS states so once, for all of them:

```toml
[target.'cfg(os = "macos")']
cxx_runtime = "host-coupled"
```

**A program that loads a C++ shared library** (mcpp 2026.9.16.1+). On ELF the two
defaults above disagree inside one process: a self-contained program over a
toolchain-coupled C++ shared library holds a static C++ runtime and a shared one.
The executable exports the runtime symbols the library references, the library
binds some of them to the program's copy and keeps the rest, and the halves
disagree about shared state; measured with `llvm@22.1.8`, such a program aborted
with `std::bad_cast` the first time the library formatted a string, and with
`gcc@16.1.0` it ran with 900 libstdc++ symbols interposed. So on ELF a program or
test whose contract nobody stated takes the shared library's contract when it
loads a C++ shared library the build makes, directly or through another one. The
process already needs that runtime through the library's own `NEEDED` entry, so
no deployment gains a requirement; `resolution.json` records the resulting
contract under `runtime.cxx_runtime_by_role`.

A stated contract is never changed. A program or test that **states**
`self-contained` while loading a C++ shared library coupled to a shared runtime
is refused before compiling (reason `program-cxx-runtime-split`,
[50](50-machine-output.md)); the ways out are to remove the statement, or to give
the shared library a private copy with `cxx_runtime = { shared = "self-contained" }`,
which keeps each runtime inside its own image.

**On Mach-O every image carries its own runtime** (mcpp 2026.9.16.1+). The
default there is self-contained for every role, and each image embeds the
payload's `libc++.a` with hidden visibility, so the type information of a
standard library class exists once per image and libc++ compares it by address.
Measured on macos-15: with the default, a `std::runtime_error` thrown in a dylib
is not caught by `catch (const std::runtime_error&)` in the program and two
`std::error_code` categories compare unequal; with `cxx_runtime = "host-coupled"`
for every role, both hold. The default is unchanged, because it is what every
macOS build ships, and a build whose program loads a C++ dylib of its own is told
once (`build/cxx-runtime-identity`): keep such objects within one image.
`host-coupled` gives the process one runtime, but compiles against the
toolchain's libc++ headers and links the system's `libc++.1.dylib`, so a program
that uses what the system's libc++ lacks fails to link (mcpp#1091, LLVM 23). The
SDK's own headers do not build the toolchain's `std` module (Xcode 16.4 with
LLVM 23: `<flat_map>` is missing), so no contract pairs one runtime with its own
headers on macOS, and the note names host-coupled with that limit rather than as
the remedy *(2026.12.20.1+)*.

**A dependency's shared library over a C++ runtime that is a package** (mcpp
2026.9.15.2+). When a package in the graph supplies the C++ layer (`llvm.libcxx`,
[22](22-target-side.md)), its objects are linked into the program, and it compiles
them with hidden visibility, so a dependency built as a C++ shared library cannot
resolve against the program's copy. mcpp refuses such a build before compiling
(reason `shared-library-cxx-runtime`, [50](50-machine-output.md)) and names two
ways out: link the dependency static with `linkage = "static"` on its edge, which is
offered only when the dependency's own manifest does not constrain it to the shared
form, or state a private copy for shared libraries:

```toml
[build]
cxx_runtime = { shared = "self-contained" }
```

Under that statement each such shared library links the runtime package's objects
itself. Each image then holds its own type information for the runtime's classes:
an exception of a standard library class thrown in the shared library is not caught
by that class in the program, while a class the shared library defines is. A
default never selects the private copy; only the statement does. On Mach-O every
unit of a graph whose C++ runtime is a package is compiled with hidden visibility,
so that the runtime's instantiations are never coalesced with the system's libc++;
a shared library there exports the declarations its sources mark
`[[gnu::visibility("default")]]` and nothing else.

**On the `*-openkal` rows the contract covers the C library too** (mcpp
2026.12.26.1+). The C library and the C++ run-time are one library there, in two
forms, and a target with no C++ in it has the contract as well.

| Artifact | Default | Linked form |
|---|---|---|
| a program that loads no shared library | `self-contained` | the archive: the image holds its run-time |
| a shared library (`.okso`) | `toolchain-coupled` | the shared form, which the process holds once |
| a program or test that loads a shared library, of the build or of a package | the library's contract | the shared form |

The build places the shared form beside the artifacts that use it. Two C libraries
in one process share neither memory nor streams, so any shared library counts here,
not only one that holds C++. A program that opens images itself (`dlopen`, a plugin)
and passes them C++ objects states `cxx_runtime = "toolchain-coupled"`.

A program that an index installs can use the run-time the machine holds.
`cxx_runtime = "host-coupled"` links it over the shared form, `mcpp pack --mode system`
leaves that out, and `mcpp emit xpkg` names what the machine has to have: the run-time
and the runner it needs (`xim:libokrt@>=1.0`, `xim:okrun@>=0.10.0`). One run-time then
serves every such program, and its update reaches all of them
([10](10-pack-and-release.md)).

The shared form comes from the base package only, for `x86_64` and `aarch64`. A
statement of `toolchain-coupled` on a target without it -- `i686-openkal`, or a build
with `sysroot = "source"` -- is refused before compiling (reason
`runtime-form-absent`, [50](50-machine-output.md)); a dependency's shared library
there needs the stated private copy, as over any run-time that is linked as objects.

`static_stdlib` is the older spelling and still works: `true` means
`self-contained`, `false` means `host-coupled`. An explicit `cxx_runtime` wins.

**A contract that cannot be honored is reported, never silently downgraded.** If a
toolchain ships no `libc++.a`, or a contract has no mechanism on that platform,
the build prints what it fell back to instead of quietly producing a different
artifact than the manifest asked for.

### On the MSVC runtime

The CRT model is a property of the **target ABI**, not of the compiler: `cl`
and clang++ targeting `*-windows-msvc` (the `llvm` row) receive the *same*
model, each spelling it for its own driver. It is also a **whole-project**
switch: `cl` bakes `_MSVC_MT`/`_MSVC_MD` into the one `std` module a project
builds, so a per-role contract that disagrees with the project's cannot be
honoured and is reported rather than ignored.

| value | meaning on the MSVC ABI | `cl` spelling | clang++ spelling |
|---|---|---|---|
| `self-contained` (or `linkage = "static"`) | the static CRT | `/MT` | `-fms-runtime-lib=static` |
| `toolchain-coupled` (**default**) | the dynamic CRT, with the toolset's own copy of `vcruntime140.dll`/`msvcp140.dll` staged beside the artifact | `/MD` | `-fms-runtime-lib=dll` |
| `host-coupled` | the dynamic CRT, with nothing staged — the target provides those DLLs itself (Visual Studio, or the redistributable installer) | `/MD` | `-fms-runtime-lib=dll` |

**`toolchain-coupled` is the default**, whatever `cxx_runtime` says, for every
role. This is worth spelling out, because the obvious reading of "portable by
default" is wrong here: `ucrtbase.dll` *is* a Windows component (since Windows
10) and mcpp never ships it, but `vcruntime140.dll` and `msvcp140.dll` are
**not** — every MSVC toolset carries them under
`VC\Redist\MSVC\<version>\<arch>\`, exactly the way a gcc payload carries
`libstdc++.so`. Under this contract mcpp stages them beside the artifact
(on the `mcpp build` output directory) and puts the same directory on the
`mcpp run`/`mcpp test` search path — which is what makes the default build
runnable on a machine that has only the pinned toolset and no Visual Studio
at all.

**Which copy is placed is decided by one rule, not by search order**
(SPEC-006 §3.7.1). The MSVC C++ runtime is one versioned set, and the files
beside a program are the toolset's set unless a runtime search directory
offers the complete set at a strictly newer version, in which case that set is
placed and a note says so. A dependency that ships a copy of the runtime which
is not placed is stated once, as a packaging fault: a library package does not
carry the compiler's runtime. A runtime file the project declares itself
(`[runtime] deploy`) is placed as declared, with a warning when it is older
than the toolset's runtime the program was compiled against; a version that
cannot be read decides nothing. Under `host-coupled` no copy is placed, and a
declared one is refused. `mcpp pack` carries the files the build placed.

**Every action runs with the toolset's runtime first on `PATH`.** A build for
the MSVC ABI puts the toolset's redistributable directory first on the `PATH`
of each action it runs, as it already does for `mcpp run` and `mcpp test`, so a
host tool that a dependency ships without a runtime (Qt's `moc.exe`) starts.
The Windows loader searches the system directory before `PATH`, so a machine
with the VC++ redistributable installed still uses that copy; `PATH` supplies
the runtime where the system has none.

A resolved toolset that carries no `VC\Redist\MSVC` directory (measured on
some `msvc@system` installs) cannot deliver `toolchain-coupled`. The
undeclared default then resolves to `host-coupled` instead, silently — this is
a property of the row, stated once here, not a warning on every build of it.
An **explicit** `cxx_runtime = "toolchain-coupled"` on such a row is refused,
naming the missing directory: an explicit statement a toolset cannot meet is
an error, never a silent downgrade.

The debug CRT (`vcruntime140d.dll` and friends, under `debug_nonredist\`) is
never staged: it may not be redistributed, and mcpp's `dev` profile does not
select it — it states debug information, not a different CRT. That axis stays
deferred until a consumer needs it.

Combining `toolchain-coupled` or `host-coupled` with `/MT` (`linkage =
"static"`, or `self-contained`) is a contradiction rather than a missing
feature — a static CRT leaves no DLL to couple to — so it is reported and
resolved to `self-contained`. `mcpp pack` enforces the other half: a mode
that bundles nothing (`--mode static` or `--mode system`) together with an
*explicit* `toolchain-coupled` cannot deliver it and refuses; `--mode system`
on a project that never stated a contract resolves the default to
`host-coupled` instead, since an explicit mode outranks a default.

**A free-form CRT word is always a second statement.** Every MSVC-ABI build
now states its own CRT, so a literal `/MT`, `/MD`, `/MTd`, `/MDd` or
`-fms-runtime-lib=*` (either dash) in `[build] cxxflags` or `dialect_cxxflags`
can never be the only voice. One that **agrees** with the resolved model is
warned as redundant, naming the key (`cxx_runtime` or `linkage`) to write
instead; one that **contradicts** it is refused, naming the word, the key it
was found in, and the value it corresponds to. A dependency's `[build]
cxxflags` are checked too, since they reach that package's own units: a
contradicting word is refused, naming the package, and an agreeing one is
not warned, because `cxx_runtime` is the root's key. A debug word (`/MTd`,
`/MDd`, `-fms-runtime-lib=*_dbg`) is always refused: the model has no debug
axis, and the standard library module and the link use the release CRT. The
engine never lets the last word on the command line decide silently.

**`-nostdlib` does not remove the CRT on the MSVC ABI.** In `[build] ldflags` it
drops the `-defaultlib:` words the driver adds to the link, and each object
still names the default libraries of the CRT model, which the linker reads. A
note says so once (`build/msvc-nostdlib`); the build is otherwise unchanged. A
program built without the CRT also states `-fms-omit-default-lib` (clang) or
`/Zl` (cl) in its compile flags.

> **Upgrading to 2026.9.28.2?** A program whose runtime search directories
> hold an older copy of the MSVC C++ runtime now receives the toolset's copy,
> where it received the directory's; the difference is stated once as a note
> instead of warned on every link. A manifest that declares a runtime file
> under `host-coupled` is refused.
>
> **Upgrading to 2026.9.28.1?** `cl`-row projects are unchanged apart from
> gaining the staged DLLs beside their programs. **LLVM-row programs move
> from the static to the dynamic CRT**: before this release clang++ on the
> MSVC ABI received no model at all and linked `libcmt` regardless of
> `cxx_runtime`; now it receives the same model `cl` does, defaulting to
> `toolchain-coupled`. A project that links a prebuilt `/MT` library on this
> row now fails to link (`LNK2038`, a CRT mismatch) and should state
> `cxx_runtime = "self-contained"` to restore the static CRT it had before.
> Two manifests that built before this release are refused after it: a
> free-form CRT word that contradicts the resolved model, and an explicit
> `toolchain-coupled` on a row whose toolset ships no redistributable — see
> above for both.
>
> **Upgrading from 2026.8.15 or earlier?** This key used to be **inert** on the
> MSVC ABI — it reported `not implemented for the MSVC runtime yet` and every
> value fell back to `/MD`. Since 2026.8.16 it is honoured, so a manifest that
> carries `cxx_runtime = "self-contained"` from that era **changes CRT model on
> upgrade**, from `/MD` to `/MT`. It is not a stricter version of the same
> model, and the switch is silent because the value was always valid. A project
> that set it while the key did nothing should re-confirm the intended value.

**Scope.** The contract governs the C++ runtime only. Static **libc** is a separate
axis (`linkage = "static"` / `--static`, e.g. a musl target), and the deployment
floor is a third — `macos_deployment_target` in `[package]` for Apple targets,
`min_api_level` under `[target.<triple>]` for Android. Both feed one parameter
of `llvm_triple()` and one slot in the build fingerprint, because a target is
either Apple or Android and the two answer the same question. Also, `host-coupled` means mcpp adds
nothing to embed a C++ runtime; it does not strip the toolchain rpath the link
carries for other reasons, so on ELF such an artifact may still find the
toolchain's libraries first.

> **macOS + `self-contained` and static initialization order.** Mach-O has no
> priority-ordered initializer section and libc++'s `<iostream>` carries no
> `ios_base::Init` guard of its own (unlike libstdc++ and the MSVC STL), so a
> stream initializer pulled out of `libc++.a` would otherwise run *after* the
> program's own global constructors — a global whose constructor touches
> `std::cout` would read an unconstructed stream and crash at process start. mcpp
> links a tiny generated object first to force the streams up; nothing is required
> of the calling code. See mcpp-community/mcpp#336.

`defines` takes **bare** macro names (no `-D`) and desugars each entry to `-D<x>` on
both the C and C++ compile channels. It reaches every TU in the package — module
interface units included — so it also reaches the compiler's own P1689 module scan.

> **A macro-guarded `import` follows its condition (2026.11.27.1+).** mcpp's
> lexical pre-scan marks a unit whose `import` stands inside an `#if` / `#ifdef`
> block, and that unit's imports are taken from the compiler's dependency scan,
> run with the unit's own compile words, `defines` included. A
> `#ifdef FOO` / `import bar;` pair therefore imports `bar` exactly when `FOO`
> is defined (on GCC, and on Clang through `clang-scan-deps`; refused under
> MSVC, which has no scan at planning). Header units are still refused. Before
> 2026.11.27.1 the pre-scan refused every such unit (mcpp#421, mcpp#1026).

Assembly units pick `defines` up too. It is a build input like any other, so
`[target.'cfg(...)'.build]` can carry it:

```toml
[build]
defines = ["APP_NAME=\"demo\""]

[target.'cfg(windows)'.build]
defines = ["USE_WIN32", "WINVER=0x0A00"]
```

Picking the right axis:

| You want the macro on… | Use |
|---|---|
| every TU of this package | `[build].defines` (here) |
| one binary's own entry source only | `[targets.<name>].defines` |
| a specific set of files | `[build].flags` with a `glob` + `defines` |
| every TU **and** every consumer's TUs | `[features.<name>].defines` (an interface contribution) |

`[build].defines` is private to the package: it does not propagate to consumers.

Unsupported keys under `[build]` are reported as a warning (an error under
`--strict`) rather than silently ignored.

Do not configure the C++ standard via `build.cxxflags = ["-std=..."]`. Instead use:

```toml
[package]
standard = "c++26"
```

The statement reaches the compile command, the module scan and
`compile_commands.json` of every unit of the package; the units that use modules,
and the standard library BMI build for `import std`, have the root package's
([04 — mcpp.toml](04-mcpp-toml.md) §2.1). A `-std=` among the `cxxflags` of a
`flags = [{ glob = ... }]` entry is deprecated: it states for single files what
the key states for the package.

**glob exclusion** (`!` prefix, mcpp 0.0.4+):

```toml
[build]
sources = [
    "src/**/*.cpp",
    "!src/**/*_test.cpp",       # Exclude test files
    "!src/**/*_fuzzer.cpp",     # Exclude fuzzers
]
```

**Per-glob flags** (mcpp 0.0.95+): `[build] flags` is an ordered array of
inline tables attaching extra compile flags to exactly the sources a glob
matches — the tool for SIMD dispatch TUs and vendored-code warning isolation:

```toml
[build]
flags = [
  { glob = "third_party/**",            cflags = ["-w"], cxxflags = ["-w"] },
  { glob = "src/simd/**/*.avx2.cpp",    cxxflags = ["-mavx2"], defines = ["HAVE_AVX2"] },
  { glob = "src/x86/**/*.asm",          asmflags = ["-DPREFIX"] },
]
```

Keys per entry: `glob` (package-root-relative, required) plus `cflags` /
`cxxflags` / `asmflags` / `defines` (no `ldflags` — linking has no per-TU
scope). Declaration order is application order: a later entry's flags land
later on the command line, so with GNU "last flag wins" a narrower glob
placed after a broader one overrides it. All matching entries apply. These
are private build flags — they never propagate to consumers. A glob that
matches no source file prints a warning (a typo'd glob must not silently do
nothing).

**Generated files** (mcpp 0.0.95+): `[generated_files]` maps a relative path
to file contents (TOML multiline strings supported). Entries are written
into the project tree before source globs expand — the same mechanism index
descriptors use to synthesize module wrappers — and the content enters the
fingerprint, so editing it rebuilds:

```toml
[generated_files]
"src/gen/wrap.cppm" = """
module;
#include <vendored.h>
export module wrap;
"""
```

Paths must stay inside the project root (`..` / absolute paths are parse
errors).

**Assembly sources** (mcpp 0.0.95+): `.S`/`.s` (GAS — preprocessed by the C
driver, covers ARM and AT&T-syntax x86) and `.asm` (NASM — Intel-syntax x86)
are first-class sources: default-globbed, fingerprinted, built incrementally
in parallel, and linked like any other object. The NASM output format is
derived from the target triple (`elf64`/`win64`/`macho64`/... — cross builds
just work), and `nasm` itself is resolved lazily only when `.asm` units exist:
`PATH` first, then the mcpp sandbox, then `xlings install nasm`; if none
yields nasm ≥ 2.16 the build **fails hard** (assembly is never silently
skipped). Limits: `.asm` targets x86 only (hard error elsewhere — gate the
files off other targets), `.S` is unavailable on the MSVC toolchain, and
`.asm` means NASM syntax (MASM sources should be `!`-excluded).

## Current limitations

- **A macOS host has no Linux-targeting payload at all**, so no Linux target is
  reachable from there. This is a publishing boundary rather than an engine one.
- An explicit `[toolchain]` in the manifest, or a `[target.X].toolchain`, is
  **never overruled**. A project that pins one and then meets a target the pin
  cannot serve is refused rather than silently given another compiler.
