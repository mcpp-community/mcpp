# mcpp

> A module-first build system for modern C++ — written in pure C++23/26 and self-hosting

[English](README.md) | [简体中文](README.zh-CN.md) · [Docs](docs/) · [Package Index](https://mcpplibs.github.io/mcpp-index/) · [mcpplibs](https://github.com/mcpplibs) · [mcppls](https://github.com/Sunrisepeak/mcpp-language-server) · [xim-pkgindex](https://index.xlings.org/packages/mcpp)

[![Release](https://img.shields.io/github/v/release/mcpp-community/mcpp)](https://github.com/mcpp-community/mcpp/releases)
[![ci](https://github.com/mcpp-community/mcpp/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/mcpp-community/mcpp/actions/workflows/ci.yml)
[![License](https://img.shields.io/badge/license-Apache_2.0-blue.svg)](LICENSE)

<p align="center">
  <img src="https://github.com/user-attachments/assets/3778c1d6-9341-43b0-b344-1d0943ec7d2a" alt="mcpp demo" width="720">
</p>

## Why mcpp ?

A C++ project normally assembles a build system, a package manager, a compiler and an environment from separate tools. mcpp makes them one program:

```text
mcpp = toolchain management
     + module build system
     + build plugins
     + package manager
     + packaging and distribution
     + runtime and environment
     + engineering quality
     + agent-facing contracts
```

- **Toolchain management** — the host default (`gcc@16.2.0` or `llvm@23.1.3`) is installed on demand; `--target` applies the same build to another system. [20](docs/20-toolchains.md), [21](docs/21-the-target-triple.md) | closest to rustup, nvm
- **Module build system** — `import std`, module interface units and partitions are build inputs; dependency scanning and the BMI cache are automatic. [01](docs/01-getting-started.md), [26](docs/26-build-optimizations.md) | closest to CMake + Ninja
- **Build plugins** — `build.mcpp` and rule packages extend the build; CUDA, HIP, SYCL, Vulkan/SPIR-V and Ascend C are rule packages. [30](docs/30-build-mcpp.md), [31](docs/31-authoring-a-rule-package.md), [42](docs/42-heterogeneous-builds.md) | closest to Zig build, xmake rules
- **Package manager** — SemVer constraints, `mcpp.lock`, namespaces and workspaces. [05](docs/05-dependencies.md), [07](docs/07-workspace.md) | closest to vcpkg, Conan
- **Packaging and distribution** — `mcpp pack` writes a distributable; on a musl target with static linkage it is one file, and `mcpp publish` writes the index entry. [10](docs/10-pack-and-release.md), [11](docs/11-publishing-a-library.md) | closest to cargo-dist, Conan packages
- **Runtime and environment** — xlings keeps toolchains and dependencies in an isolated user-space environment; runners reach a board or an emulator. [23](docs/23-the-project-environment.md), [41](docs/41-devices.md) | closest to conda, Nix
- **Engineering quality** — `mcpp test`, `mcpp why` and `compile_commands.json` record and explain a build. [08](docs/08-testing.md), [09](docs/09-commands-by-scenario.md) | closest to CTest, cargo test
- **Newcomer-friendly** — `mcpp new` writes four files, the manifest is five lines, and the first build installs the compiler; a developer arriving from another ecosystem does not assemble a C++ toolchain first. [01](docs/01-getting-started.md) | closest to cargo new
- **Agent-ready** — `mcpp emit sbom`, `mcpp emit build-database`, stable exit codes and JSON records let an agent read a build result instead of parsing prose. [50](docs/50-machine-output.md), [52](docs/52-driving-mcpp-from-a-program.md) | closest to cargo metadata

The names after `|` are analogies for orientation; each tool does more in its own area.

## Quick start

### Install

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

### First project

```bash
mcpp new hello && cd hello
mcpp build
mcpp run
```

The first build installs a toolchain into `~/.mcpp/`; later builds reuse it. The scaffold is four files: `mcpp.toml`, `src/main.cpp`, `tests/test_smoke.cpp` and `.gitignore`. `src/main.cpp` infers the binary target, `import std` works as written, and `mcpp test` discovers the test.

```console
$ mcpp run
    Finished dev [unoptimized + debuginfo] in 0.64s
     Running `target/x86_64-linux-gnu/<hash>/bin/hello`

Hello from hello!
Built with import std + std::println on modular C++23.
```

### Module library

```toml
[dependencies]
cmdline = "0.0.2"
```

After the next build, `import mcpplibs.cmdline;` is available. More dependency forms: [05 — Dependencies and Resolution](docs/05-dependencies.md).

## Projects using mcpp

Each project has an `mcpp.toml` and builds with mcpp. The table samples what the build is asked to handle.

| Project | Complexity |
|---|---|
| [xlings](https://github.com/openxlings/xlings) | package infrastructure with SubOS isolation, multi-version resolution and a decentralized index |
| [mcpp](https://github.com/mcpp-community/mcpp) | the build tool itself; it builds itself, so each release exercises the full module graph |
| [HuxerUI](https://github.com/HuxerUI/HuxerUI) | a cross-platform declarative UI framework with shared state, layout, rendering and native platform backends |
| [mcppls](https://github.com/Sunrisepeak/mcpp-language-server) | a modules language server that keeps one set of module semantics across GCC, Clang, MSVC and MinGW for editors, agents and CI |
| [GalTranslPP](https://github.com/julixian/GalTranslPP) | a Galgame translation application with a CLI and a Fluent GUI, multiple AI protocols, translation caches and script extensions |
| [mcpplibs.os](https://github.com/mcpplibs/os) | an OS library over openkal: processes, files, environment, terminals, directories and local IPC, with compile-time platform constants |
| [Hermes](https://github.com/MrOz59/Hermes) | a Linux game-streaming host with a Hermes-KMS virtual display driver, DMA-BUF capture and Sunshine/Moonlight compatibility |
| [cmdline](https://github.com/mcpplibs/cmdline) | the command-line parsing framework used by mcpp's own CLI |

## Platform support

Hosts: Linux x86_64 / aarch64, macOS arm64, Windows x86_64.

`--target` accepts the target rows from `x86_64-linux-gnu` to Cortex-M, Cortex-A and RISC-V bare metal, and to wasm, Android and iOS.

<details>
<summary>Target matrix and tiers</summary>

| target | tier | what it is |
|---|---|---|
| `x86_64-linux-gnu` | verified | Linux host default |
| `x86_64-linux-musl` | verified | fully static Linux |
| `x86_64-windows-gnu` | verified | MinGW-w64, no Visual Studio required |
| `aarch64-macos` | verified | macOS host default |
| `riscv64-none-elf` | verified | RISC-V bare metal |
| `thumbv7em-none-eabihf` | verified | Cortex-M4F / M7F hard float |
| `wasm32-emscripten` | verified | wasm with Emscripten's own sysroot |
| `aarch64-linux-android` | verified | Android NDK |
| `aarch64-ios-sim` | verified | iOS simulator |

`verified` builds and runs the row; `preview` builds and links it; `planned` is registered and refused. The full matrix, host coverage and per-row toolchain pins are in [21 — The Target Triple](docs/21-the-target-triple.md).

</details>

## Documentation

- Write a program: [01 — Getting Started](docs/01-getting-started.md), [04 — The mcpp.toml Manifest](docs/04-mcpp-toml.md), [Examples](docs/03-examples.md)
- Publish a library: [11 — Publishing a Library](docs/11-publishing-a-library.md), [12 — Binary Distribution](docs/12-binary-distribution.md)
- Build for another machine: [21 — The Target Triple](docs/21-the-target-triple.md), [40 — Bare-Metal](docs/40-baremetal.md)
- Use a GPU: [42 — Heterogeneous Builds](docs/42-heterogeneous-builds.md)
- Extend the build: [30 — Build Programs](docs/30-build-mcpp.md), [31 — Rule Packages](docs/31-authoring-a-rule-package.md)

The full index and reverse lookup: [`docs/`](docs/README.md).

## Community

[Forum](https://forum.d2learn.org/category/20) · [Package index](https://mcpplibs.github.io/mcpp-index/) · [Module libraries](https://github.com/mcpplibs) · [Issues](https://github.com/mcpp-community/mcpp/issues) · [Releases](https://github.com/mcpp-community/mcpp/releases)

## Contribution

Open an issue first; implement the change on a branch; open a pull request and make CI pass. Commit prefixes: `feat:`, `fix:`, `test:`, `docs:`, `refactor:`. The agent workflow and the full contributor guide are in [`.agents/skills/mcpp-contributing/SKILL.md`](.agents/skills/mcpp-contributing/SKILL.md) and [90 — Building from Source and Contributing](docs/90-build-from-source.md).

## Credits

Built on [xlings](https://github.com/openxlings/xlings), [ninja](https://github.com/ninja-build/ninja) and [mcpplibs.cmdline](https://github.com/mcpplibs/cmdline); inspired by [xmake](https://github.com/xmake-io/xmake) and [cargo](https://github.com/rust-lang/cargo).
