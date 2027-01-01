# 01 — Getting Started

**Reader:** a newcomer with nothing installed yet.

**The question this chapter answers:** how do I get a program compiling and
running, from an empty machine.

**Not here:** what mcpp's parts are — that is
[00 — What mcpp Is](00-what-mcpp-is.md), which this chapter assumes rather
than repeats — and every field a manifest may hold, which is
[04 — The mcpp.toml Manifest](04-mcpp-toml.md). After: [03 — Examples](03-examples.md).

> Go from install → new → build → run → pack in 5 minutes.

## Installation

Supported hosts are Linux x86_64 / aarch64, macOS ARM64, and Windows x86_64 / ARM64
(ARM64 from 2026.12.20.1).
GCC, xlings and every other build dependency are installed by mcpp; none of them
has to be there first.

**The recommended way is [xlings](https://xlings.d2learn.org)**, which keeps
mcpp isolated from the system environment:

```bash
xlings install mcpp -y
```

<details>
<summary>Other ways: the standalone script, and what the first run installs</summary>

On Linux x86_64/aarch64 or macOS (Apple silicon and Intel) a one-line installer
unpacks mcpp's openkal bundle into `~/.mcpp/`, which is then mcpp's home: mcpp
as an ok image, and the runner of each system it supports (2026.12.20.1+;
before it, a per-platform archive with xlings inside). It does not support
Windows, where the PowerShell xlings command in the README is the way in; the
bundle's `bin\mcpp.exe` also starts mcpp where the archive is unpacked by hand.

```bash
curl -fsSL https://github.com/mcpp-community/mcpp/releases/latest/download/install.sh | bash
```

On its first run mcpp installs a default toolchain into `~/.mcpp/`, chosen for
the host:

| host | default |
|---|---|
| Linux x86_64 | `gcc@16.2.0` |
| Linux aarch64 | `llvm@23.1.3` |
| other Linux architectures | `gcc@16.2.0-musl` |
| macOS | `llvm@23.1.3` |
| Windows with usable MSVC | `llvm@23.1.3` |
| Windows without it | `gcc@16.2.0` for `x86_64-windows-gnu` |
| Windows on ARM64 with usable MSVC | `msvc@system` |
| Windows on ARM64 without it | `llvm@23.1.3` for `aarch64-windows-gnu` |
| A system that starts images itself (releases after 2026.12.31.2) | `llvm@23.1.3` for `<arch>-openkal` |

The Linux aarch64 default applies from 2026.10.8.1, and gcc 16.2.0 from
2026.11.21.1. Existing configured toolchains and targets remain in effect; a
project that last built with the earlier default is told once (20 — Toolchains,
"Resolution and the lock").

Full installation instructions, including Windows, are in the
["Installation" section of the README](../README.md#install).

</details>

Once installation is complete, start a new shell session, then verify:

```bash
mcpp --version
# mcpp <installed version>
```

> [!TIP]
> If the Unix release installer reports `command not found`, `~/.mcpp/bin` has
> not yet been added to the current shell's PATH. Restart your terminal, or run
> `source ~/.bashrc` (use `~/.zshrc` for zsh, or `exec fish` for fish) to apply
> the change; `~/.mcpp/bin/mcpp` is the direct path for that installer. If you
> installed through xlings, use the active xlings bin directory instead. On
> Windows, install through the PowerShell xlings command, restart PowerShell
> rather than using `source`, and verify the active command with
> `Get-Command mcpp.exe`.

### Shell completion (2026.11.27.1+)

`mcpp self completion` writes the completion script of a shell -- `bash`,
`zsh`, `fish` or `powershell`, named as the argument, taken from `SHELL`, or
`powershell` where `SHELL` is unset and `PSModulePath` is set -- into
`<home>/config/shell/`, and prints the line that loads it. That line goes
into the shell's own configuration, which mcpp does not edit:

```
$ mcpp self completion bash
✓  Wrote /home/user/.mcpp/config/shell/mcpp.bash
source '/home/user/.mcpp/config/shell/mcpp.bash'   # in ~/.bashrc
```

The script holds no command of mcpp's: it passes the words before the cursor to
`mcpp __complete`, and mcpp answers from its own command tree, so a later
release that adds a command or an option completes it with the same script.
Beside subcommands and options, the answer holds the profiles and members of
the manifest in the current directory, the dependencies `mcpp remove` takes,
the targets mcpp has rows for, the toolchains installed in the home
(`gcc@16.1.0`) and the packages of the local index copies, each spelled as a
dependency key spells it: a package of the default namespace by its bare name,
and by its qualified name once the word begins with `mcpplibs.`. A completion
reads only what is on disk: it initializes no home, writes nothing and fetches
nothing. `--print` writes the script to standard output instead of the home.

## Creating a Project

```bash
mcpp new hello && cd hello
```

This generates the following directory structure:

```
hello/
├── .git/                ← a repository, nothing added or committed
├── .gitignore
├── mcpp.toml            ← project manifest
├── src/
│   └── main.cpp
└── tests/
    └── test_smoke.cpp   ← runs with `mcpp test`
```

The project is a git repository in which nothing is added or committed
(2026.12.4.1+). `--vcs none` makes none, and `--vcs git` makes one; the
machine's default is `[new] vcs = "git" | "none"` in `config.toml`. Inside
another git work tree, or inside a directory holding an `mcpp.toml`, no
repository is made unless one of the two states it, so a member created in a
workspace stays part of the workspace's repository. Without git the project is
made and a warning says it is not a repository; with `--vcs git` the command
fails with `[vcs-unavailable]` and the project is kept.

The generated manifest contains only package metadata; mcpp infers a binary target from `src/main.cpp`. By default, that file is a C++23 modular hello world:

```cpp
import std;

int main() {
    std::println("Hello from hello!");
    std::println("Built with import std + std::println on modular C++23.");
}
```

The test is a file of [mtest](https://github.com/mcpp-community/mtest)'s cases
with no `main`, and the manifest names it a dev-dependency. Each object is one
case; its type is its kind (`UTest`, `E2E`, `CTS`, `Bench`), and the attributes
after its name state how it runs (resources, time limit, isolation, retries):

```cpp
import mcpplibs.mtest;
using namespace mcpplibs::mtest;

UTest smoke{"the project builds and its test runs", [] { expect(eq(1 + 1, 2)); }};
```

### Creating a library

```bash
mcpp new acme.greeting --template lib
```

```
acme.greeting/
├── mcpp.toml
├── src/
│   ├── greeting.cppm    ← export module acme.greeting;  export import :hello;
│   ├── hello.cppm       ← export module acme.greeting:hello;  the declaration
│   └── hello.cpp        ← module acme.greeting;  the definition
└── tests/
    └── hello.cpp        ← mtest's cases for hello
```

The module is the package's qualified name, with `-` written `_`; a consumer
writes `import acme.greeting;`. The partition holds one function's declaration
and the implementation unit its definition; more functions are more partitions
the module exports.

### Creating from a package template

`mcpp new --template` uses the same exact package-selector style as `mcpp add`:

```bash
mcpp new gui-demo --template ocornut.imgui@1.92.8:docking
mcpp new --list-templates ocornut.imgui@1.92.8
```

The grammar is `[namespace.]name[@version][:template]`. The namespace, version,
and template name are independently optional; omitting the namespace means the
single default namespace `mcpplibs`, not an index-wide short-name search. If the
template name is omitted, mcpp uses the sole `default = true` declaration, or
automatically uses the package's only template when none is explicitly marked.
Multiple templates without one default are an error that points to
`--list-templates`. There is no separate `--variant` vocabulary.

The `@version` of the command line is read as written (2026.11.21.1+): `@1.19.0`
selects the highest published key that starts with it, such as a packaging
revision `1.19.0.2`; `@=1.19.0.1` selects that key alone; `@^1.19` is a
requirement, read as in `mcpp.toml`. A manifest's version string keeps the
manifest's reading (docs/05).

A package template can use a module wrapper for a traditional header library.
The module name and the C++ API namespace are independent: importing a wrapper
does not rename the upstream types or functions. Use the package's published
identity and version when selecting its template. The
[wrapper specification](https://github.com/mcpplibs/mcpp-index/blob/main/docs/mwrap.md)
documents the `mcpplibs.mwrap` naming and interface contract.

The package identity, version, and template are fully resolved before the
destination is committed. A failed download, render, hook, or validation leaves
no half-created project directory.

## Building and Running

```bash
mcpp build
# Compiling hello v0.1.0 (.)

mcpp run
# Hello from hello!
# Built with import std + std::println on modular C++23.
```

The first build downloads the host-aware default toolchain, showing progress and speed along the way. Once downloaded, all mcpp projects share the same sandbox.

### Configure an editor before the first successful build

If the source is not buildable yet, generate the compilation database without
compiling ordinary translation units or linking final targets:

```bash
mcpp build --configure-only
# Configured hello (... compile commands)
```

The command resolves the same package, workspace member, profile, features,
capability providers, target and toolchain as a real build. Its
`compile_commands.json` covers regular sources and `tests/**/*.cpp`, including
test-only dependencies and matching `[build].flags`, so clangd/ccls can index
the project while it is still being edited. It is a configuration operation,
not a read-only operation: `build.mcpp`, missing dependencies or toolchains,
lock/resolution metadata and build-directory metadata may still be updated.
Run it only in a trusted workspace. The process exit code and the resulting
`compile_commands.json` are the stable integration contract; stdout remains
human-readable.

Each configuration's database is written at
`target/.build/<key>/compile_commands.json` — the directory the
toolchain, target, profile and features together name, and the directory the
compiler actually runs in. Every command that plans in that configuration
(`build`, `test`, `run`, `--configure-only`) merges its fresh plan into that
one file, so a unit `mcpp test` added stays listed after a plain `mcpp
build`. Its location is in the result record (`compileDatabase` in
`target/.last-result.json`'s record, [50](50-machine-output.md) §9), which is
where an editor finds it. A copy at the project root is written only when
`[build] compile_commands` names one (2026.10.26.1+;
[04](04-mcpp-toml.md#compile_commands--where-the-projects-compile-database-is-published-mcpp-202610261)).
That copy is never merged: it is replaced whole with the
configuration's file, and left untouched when the two already agree, so
switching `--toolchain` or `--profile` switches the whole root file and
switching back restores that configuration's entries, test units included. A
symlink at the project root is followed, and the copy lands at its target.
When the replaced root file held entries mcpp did not write, one warning
states how many; the file then holds this project's own configuration.
Deleting the root file is not a way to reset it: the next build (even one
that finds nothing to recompile) restores it from the configuration's
database.

A project that imports `std` also finds an entry for the toolchain's
standard-library units, in both `compile_commands.json` and the S1 document
`emit build-database` prints — see below. Because a BMI is readable only by
the compiler that built it, listing the unit lets a reader whose toolchain
differs from the one mcpp built with compile its own copy of `std` instead of
failing on a version mismatch.

An editor that must not write into the project asks for the same plan on stdout
*(mcpp 2026.9.15.1+)*:

```bash
mcpp emit build-database --format json
```

The document is an S1 build database: every translation unit with its compile
command, the modules it provides and requires, the toolchain and the standard
library units. `--spec compile-commands` prints `compile_commands.json` entries
instead. The fields are listed in [50 — Machine-Readable Output](50-machine-output.md),
and the rules in [SPEC-005](specs/build-database.md).

## Incremental Compilation and Testing

```bash
mcpp build              # incremental build
mcpp clean              # clean target/
mcpp clean --stale      # drop only target/.build/<key>/ dirs no build still uses
                        # (--dry-run lists and deletes nothing; --older-than 3d keeps newer unrecorded ones)
mcpp clean --report     # where target/ holds its bytes, per configuration and area
mcpp test               # compile and run tests/**/*.cpp — one binary per file,
                        # framework-agnostic (bare main, or gtest via [dev-dependencies])
mcpp test <pattern>     # only tests whose name contains <pattern>
mcpp test --list        # enumerate tests without building
mcpp test --timeout 30  # kill a test still RUNNING after 30s (default 300; 0 = no limit)
mcpp test --build-timeout 120   # kill a compile/link still running after 120s (off by default)
```

The *run* half is bounded by default so an unattended CI job cannot be consumed by
a single hung test. The two deadlines cover different halves and neither implies
the other: `--timeout` bounds the test *process*, `--build-timeout` bounds one
ninja drive (the package build, the bulk test build, and each per-test build are
timed separately). **A link that never returns is a `--build-timeout` case; no
`--timeout` value stops it.**

`--build-timeout` is off by default, and the asymmetry is measured rather than
stylistic: a test binary running over five minutes is unusual, a cold dependency
build running over fifteen is ordinary (one mcpp-index member builds OpenCV from
source in 1019s on Linux and 1289s on Windows). A default ceiling would turn
slow-but-correct builds red. How long a build may take is a property of the
project, so the project says it. POSIX-only — the deadline runner has no
kill-by-handle path on Windows, where the value is ignored.

## Adding Dependencies

Declare dependencies in `mcpp.toml`:

```toml
[dependencies]
"mcpplibs.cmdline" = "^0.0.1"
```

`mcpp build` automatically resolves SemVer constraints against the
[mcpp-index](https://github.com/mcpplibs/mcpp-index), fetches the source,
and adds it to the build graph. For a complete example, see `02-with-deps` in
[03 — Examples](03-examples.md).

## Producing a Release Package

`mcpp pack` bundles your build artifacts and runtime dependencies into a self-contained tarball that can be distributed independently:

```bash
mcpp pack                          # vendored by default: bundle project third-party .so files
mcpp pack --mode system            # rely on target-system libraries
mcpp pack --mode static            # fully static musl build
mcpp pack --mode self-contained    # bundle loader, libc, and dependencies
```

For the differences between the four modes and their artifact layouts, see [10 — Packaging and Release](10-pack-and-release.md). `bundle-project` and `bundle-all` remain accepted aliases for `vendored` and `self-contained`.

## Further Reading

- [03 — Examples](03-examples.md) — a collection of ready-to-run minimal projects
- [10 — Packaging and Release](10-pack-and-release.md) — building distributable artifacts
- [20 — Toolchain Management](20-toolchains.md) — switching compilers and managing multiple versions
- The full set of options for any command is available via `mcpp <cmd> --help`


## More Entry Points

- GUI quickstart: `mcpp new myapp --template ocornut.imgui@1.92.8:docking`
  (templates are distributed with the package; omit `:docking` for its declared
  default/sole template, or run `mcpp new --list-templates ocornut.imgui@1.92.8`).
- Explaining default decisions: `mcpp why [toolchain|runtime|deps]`; host capability checkup: `mcpp self doctor`;
  machine-readable resolution manifest: the build artifact `target/.build/<key>/resolution.json`.
- Offline operation: `mcpp --offline` or `MCPP_OFFLINE=1` prevents index refreshes, downloads, and toolchain installation. In a home that has never been used it also skips the first-use sandbox bootstrap (index clone, ninja, patchelf), announces the skip once, and leaves the home un-bootstrapped; commands that need those tools report it.

