# mcpp

> A module-first build system for modern C++ — written in pure C++23/26, self-hosting, and agent-native

[![Release](https://img.shields.io/github/v/release/mcpp-community/mcpp)](https://github.com/mcpp-community/mcpp/releases) [![ci](https://github.com/mcpp-community/mcpp/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/mcpp-community/mcpp/actions/workflows/ci.yml) [![License](https://img.shields.io/badge/license-Apache_2.0-blue.svg)](LICENSE)
[![C++ Modules](https://img.shields.io/badge/C%2B%2B-Modules-blue.svg)](https://en.cppreference.com/w/cpp/language/modules) [![xlings](https://img.shields.io/badge/xlings-runtime-blue.svg)](https://github.com/openxlings/xlings) [![Agent-ready](https://img.shields.io/badge/agent-ready-blueviolet.svg)](docs/52-driving-mcpp-from-a-program.md)

[English](README.md) | [简体中文](README.zh-CN.md) · [Docs](docs/) · [Package Index](https://mcpplibs.github.io/mcpp-index/) · [mcpplibs](https://github.com/mcpplibs) · [mcppls](https://github.com/Sunrisepeak/mcpp-language-server) · [mcpp-plugins](https://github.com/mcpp-community/mcpp-plugins) · [mtest](https://github.com/mcpp-community/mtest) · [xim-pkgindex](https://index.xlings.org/packages/mcpp)

<p align="center">
  <img src="https://github.com/user-attachments/assets/3778c1d6-9341-43b0-b344-1d0943ec7d2a" alt="mcpp demo" width="720">
</p>

## Why mcpp ?

Most C++ projects configure a compiler, build description, dependencies and runtime environment separately and then combine them. That setup carries hidden environment dependencies, is complex, and machine differences can leave another developer unable to build; even an agent spends a large amount of tokens on environment problems and can get stuck in the build swamp. With mcpp, a checkout is almost always one command away from a successful build: it manages the toolchain and dependencies itself, so the machine needs no preinstalled compiler or package manager, and a project that pins its toolchain and commits its lockfile resolves the same set on another machine. The module graph, packaging and diagnostics are handled by the same tool, so the scaffold has only four files and one manifest. Its core modules are:

```text
mcpp = toolchain management                   | analogous: rustup, nvm
     + module build system                    | analogous: CMake + Ninja
     + build plugins                          | analogous: Zig build, xmake rules
     + package manager                        | analogous: vcpkg, Conan
     + packaging and distribution             | analogous: cargo-dist, Conan packages
     + runtime and environment                | analogous: conda, Nix
     + engineering quality                    | analogous: CTest, cargo test
     + cross-building, one binary by openkal  | analogous: zig cc, Cosmopolitan, MinGW
     + Human x Agent first-class users        | TUI x agent semantics; built-in --agent-skill-doc
```

- **Toolchain management** — compilers installed on demand; `--target` switches the system. [20](docs/20-toolchains.md), [21](docs/21-the-target-triple.md)
- **Module build system** — `import std`, modules, dependency scan and BMI cache. [01](docs/01-getting-started.md), [26](docs/26-build-optimizations.md)
- **Build plugins** — `build.mcpp`; CUDA/HIP/SYCL/Vulkan/Ascend C. [30](docs/30-build-mcpp.md), [31](docs/31-authoring-a-rule-package.md), [42](docs/42-heterogeneous-builds.md)
- **Package manager** — SemVer, `mcpp.lock`, namespaces and workspaces. [05](docs/05-dependencies.md), [07](docs/07-workspace.md)
- **Packaging and distribution** — `mcpp pack` and `mcpp publish`. [10](docs/10-pack-and-release.md), [11](docs/11-publishing-a-library.md)
- **Runtime and environment** — xlings isolation; runners reach a board or emulator. [23](docs/23-the-project-environment.md), [41](docs/41-devices.md)
- **Engineering quality** — `mcpp test`, `mcpp why`, `compile_commands.json`. [08](docs/08-testing.md), [09](docs/09-commands-by-scenario.md)
- **Cross-building and portable binaries** ([openkal](https://github.com/openkal-org/openkal)) — `--target` builds for another system from this machine; `--target x86_64-openkal` builds one image that runs on Linux, macOS and Windows. [24](docs/24-openkal-cross.md), [27](docs/27-one-binary-on-every-system.md)
- **Newcomer-friendly** — four files, a five-line manifest and one command. [01](docs/01-getting-started.md)
- **Human and AI Agent** — both are first-class users; `--agent-skill-doc`, JSON and stable exit codes make agent-driven C++ practical. [50](docs/50-machine-output.md), [52](docs/52-driving-mcpp-from-a-program.md)

## Quick start

### Install

**Install with xlings**

```bash
xlings install mcpp -y
```

<details>
<summary>Don't have xlings yet? Click for the install command</summary>

**Linux / macOS**

```bash
curl -fsSL https://d2learn.org/xlings-install.sh | bash
```

**Windows — PowerShell**

```powershell
irm https://d2learn.org/xlings-install.ps1.txt | iex
```

</details>

<details>
<summary>Other installation options</summary>

1. `curl -fsSL https://github.com/mcpp-community/mcpp/releases/latest/download/install.sh | bash`
2. `brew install mcpp-community/mcpp/mcpp-m`
3. `yay -S mcpp-bin`
4. `pip install mcpp-bin`
5. `nix profile add github:mcpp-community/nix-mcpp`
6. AI assistant: `Read .agents/skills/mcpp-usage/SKILL.md, install mcpp, then create, build and run a C++23 module project.`

</details>

<details open>
<summary>Install with an AI Agent</summary>

```text
Read https://github.com/mcpp-community/mcpp README and .agents/skills/mcpp-usage/SKILL.md,
then install mcpp for me, create a C++23 module project, build and run it.
```

</details>

### Create your first module project

<details>
<summary>With an Agent</summary>

mcpp treats humans and agents as first-class users. Its built-in agent semantics — `--agent-skill-doc` command sheets and machine-readable output — let an agent discover the command surface, manifest keys and library ecosystem without guessing.

```text
Read https://github.com/mcpp-community/mcpp and .agents/skills/mcpp-usage/SKILL.md,
run `mcpp --agent-skill-doc`, then create a C++23 module project, build and run it,
report what you did, and assess how well mcpp's agent semantics support agent-driven development.
```

</details>

#### Create

```bash
mcpp new hello && cd hello
```

The scaffold is four files: `mcpp.toml`, `src/main.cpp`, `tests/test_smoke.cpp` and `.gitignore`. `src/main.cpp` infers the binary target, `import std` works as written, and `mcpp test` discovers the test.

#### Build

```bash
mcpp build
mcpp run
```

The first build installs a toolchain into `~/.mcpp/`; later builds reuse it.

```console
$ mcpp run
    Finished dev [unoptimized + debuginfo] in 0.64s
     Running `target/x86_64-linux-gnu/dev/bin/hello`

Hello from hello!
Built with import std + std::println on modular C++23.
```

#### Package

```bash
mcpp pack
mcpp pack --pkg-format single-file
mcpp pack --pkg-format tar --compress zstd
```

`mcpp pack` defaults to `vendored`. `--mode` selects `system`, `vendored` or `self-contained`; `--pkg-format` selects `tar`, `zip`, `dir`, `single-file`, `polyglot` or a format a package provides. On a musl target, `--mode self-contained --linkage static` produces one static file.

> Note: when a build needs more than `mcpp.toml` — code generation, preprocessing or an existing toolchain — write [`build.mcpp`](docs/30-build-mcpp.md). It declares work as `mcpp::action`, so the step joins the incremental graph; [mcpp-plugins](https://github.com/mcpp-community/mcpp-plugins) packages common rules as reusable [plugins](docs/31-authoring-a-rule-package.md), and a `build.mcpp` can drive CMake, vcpkg, Meson or make and feed the result back into the build.

### Module library

```toml
[dependencies]
cmdline = "0.0.2"
```

After the next build, `import mcpplibs.cmdline;` is available. More dependency forms: [05 — Dependencies and Resolution](docs/05-dependencies.md).

## Real projects using mcpp

Each project has an `mcpp.toml` and builds with mcpp. The table samples what the build is asked to handle.

| Project | Stack |
|---|---|
| [xlings](https://github.com/openxlings/xlings) | Package infrastructure with SubOS isolation, multi-version resolution and a decentralized index. |
| [mcpp](https://github.com/mcpp-community/mcpp) | A self-hosted build system that builds itself, exercising the full module graph on every release. |
| [HuxerUI](https://github.com/HuxerUI/HuxerUI) | A cross-platform declarative UI framework with shared state, layout, rendering and native backends. |
| [mcppls](https://github.com/Sunrisepeak/mcpp-language-server) | A modules language server spanning GCC, Clang, MSVC and MinGW for editors, agents and CI. |
| [GalTranslPP](https://github.com/julixian/GalTranslPP) | A Galgame translation application with a CLI, a Fluent GUI, multiple AI protocols and script extensions. |
| [mcpplibs.os](https://github.com/mcpplibs/os) | An OS library over openkal: processes, files, environment, terminals, directories and local IPC. |
| [Hermes](https://github.com/MrOz59/Hermes) | A Linux game-streaming host with a Hermes-KMS virtual display driver, DMA-BUF capture and Moonlight compatibility. |
| [cmdline](https://github.com/mcpplibs/cmdline) | The command-line parsing framework used by mcpp's own CLI. |

## Platform support

Hosts: Linux x86_64 / aarch64, macOS arm64, Windows x86_64.

`--target` accepts the target rows from `x86_64-linux-gnu` to Cortex-M, Cortex-A and RISC-V bare metal, and to wasm, Android and iOS.

<details>
<summary>Target matrix and tiers</summary>

| target | tier |
|---|---|
| `x86_64-linux-gnu` | verified |
| `aarch64-linux-gnu` | preview |
| `x86_64-linux-musl` | verified |
| `aarch64-linux-musl` | verified |
| `riscv64-linux-musl` | preview |
| `i686-linux-musl`, `i686-linux-gnu` | planned |
| `x86_64-windows-gnu` | verified |
| `aarch64-windows-gnu` | preview |
| `x86_64-windows-musl` | preview |
| `x86_64-windows-msvc` | verified |
| `i686-windows-msvc` | preview |
| `aarch64-windows-msvc` | preview |
| `aarch64-macos` | verified |
| `x86_64-macos` | planned |
| `aarch64-macos-musl` | preview |
| `x86_64-macos-musl` | preview |
| `x86_64-freebsd`, `aarch64-freebsd` | preview |
| `x86_64-freebsd-musl`, `aarch64-freebsd-musl` | preview |
| `riscv64-none-elf` | verified |
| `riscv32-none-elf` | verified |
| `aarch64-none-elf` | preview |
| `x86_64-none-elf` | preview |
| `i686-none-elf` | preview |
| `thumbv6m-none-eabi` | verified |
| `thumbv7m-none-eabi` | verified |
| `thumbv7em-none-eabi` | preview |
| `thumbv7em-none-eabihf` | verified |
| `thumbv8m.base-none-eabi` | preview |
| `thumbv8m.main-none-eabi` | verified |
| `thumbv8m.main-none-eabihf` | preview |
| `armv7a-none-eabi` | verified |
| `armv7a-none-eabihf` | verified |
| `aarch64-linux-android` | verified |
| `x86_64-linux-android` | verified |
| `aarch64-ios` | preview |
| `aarch64-ios-sim` | verified |
| `x86_64-ios-sim` | verified |
| `wasm32-emscripten` | verified |
| `x86_64-openkal` | verified |
| `aarch64-openkal` | verified |
| `i686-openkal` | planned |

`verified` builds and runs the row; `preview` builds and links it; `planned` is registered and refused. The full matrix, host coverage and per-row toolchain pins are in [21 — The Target Triple](docs/21-the-target-triple.md).

</details>

## Documentation

- Write a program: [01 — Getting Started](docs/01-getting-started.md), [04 — The mcpp.toml Manifest](docs/04-mcpp-toml.md), [Examples](docs/03-examples.md)
- Publish a library: [11 — Publishing a Library](docs/11-publishing-a-library.md), [12 — Distributing a Prebuilt Library](docs/12-binary-distribution.md)
- Build for another machine: [21 — The Target Triple](docs/21-the-target-triple.md), [27 — One Binary On Every System](docs/27-one-binary-on-every-system.md), [40 — Bare-Metal](docs/40-baremetal.md)
- Use a GPU: [42 — Heterogeneous Builds](docs/42-heterogeneous-builds.md)
- Extend the build: [30 — Build Programs](docs/30-build-mcpp.md), [31 — Authoring a Rule Package](docs/31-authoring-a-rule-package.md)

The full index and reverse lookup: [`docs/`](docs/README.md).

### Learn mcpp through an Agent

`mcpp --agent-skill-doc`, `mcpp <command> --agent-skill-doc` and `mcpp info <package> --agent-skill-doc` print the usage sheets the binary carries. Send this prompt:

```text
Read .agents/skills/mcpp-usage/SKILL.md and the docs/ directory of the
https://github.com/mcpp-community/mcpp repository,
then explain how to use mcpp for my task, or how a mechanism works, with the exact commands, keys and module libraries.
```

## Community

[QQ: `1067245099`](https://qm.qq.com/q/qgjKdvERri) · [Package index](https://mcpplibs.github.io/mcpp-index/) · [Module libraries](https://github.com/mcpplibs) · [Issues](https://github.com/mcpp-community/mcpp/issues) · [Releases](https://github.com/mcpp-community/mcpp/releases)

### Contribution

Open an issue first; implement the change on a branch; open a pull request and make CI pass. Commit prefixes: `feat:`, `fix:`, `test:`, `docs:`, `refactor:`. The full guide is [90 — Building from Source and Contributing](docs/90-build-from-source.md).

Agent-driven contributions follow the same rules. Send this prompt:

```text
Read .agents/skills/mcpp-contributing/SKILL.md of the
https://github.com/mcpp-community/mcpp repository,
then follow the guide to help me submit a contribution to mcpp.
```

### Credits

Built on [xlings](https://github.com/openxlings/xlings), [ninja](https://github.com/ninja-build/ninja) and [mcpplibs.cmdline](https://github.com/mcpplibs/cmdline); partly inspired by [xmake](https://github.com/xmake-io/xmake) and [cargo](https://github.com/rust-lang/cargo).
