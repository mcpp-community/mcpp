# mcpp

> A C++23 module-first build tool and package manager, written in C++23 and self-hosted.

[English](README.md) | [简体中文](README.zh-CN.md) · [Documentation](docs/) · [Getting Started](docs/01-getting-started.md) · [Examples](docs/03-examples.md) · [Package index](https://mcpplibs.github.io/mcpp-index/) · [Language server](https://github.com/Sunrisepeak/mcpp-language-server) · [Community](https://forum.d2learn.org/category/20)

[![Release](https://img.shields.io/github/v/release/mcpp-community/mcpp)](https://github.com/mcpp-community/mcpp/releases)
[![ci](https://github.com/mcpp-community/mcpp/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/mcpp-community/mcpp/actions/workflows/ci.yml)
[![License](https://img.shields.io/badge/license-Apache_2.0-blue.svg)](LICENSE)

> Early-stage project: interfaces and behavior may change; issues and pull requests are welcome.

## Quick start

### Install

```bash
xlings install mcpp -y
```

Without xlings: [Linux/macOS installer](https://d2learn.org/xlings-install.sh) · [Windows PowerShell](https://d2learn.org/xlings-install.ps1.txt).

<details>
<summary>Other installation options</summary>

- **Standalone script** (Linux x86_64/aarch64, macOS ARM64): `curl -fsSL https://github.com/mcpp-community/mcpp/releases/latest/download/install.sh | bash`. It installs into `~/.mcpp/`, adds that directory to `PATH`, and does not support Windows; deleting `~/.mcpp` uninstalls it.
- **Homebrew** (macOS 14+ on Apple silicon, Linux): `brew install mcpp-community/mcpp/mcpp-m`. The formula is named `mcpp-m` because Homebrew's `mcpp` is an unrelated C preprocessor; the command it installs is still `mcpp`. Homebrew 6 refuses other spellings until `brew trust mcpp-community/mcpp`.
- **Arch Linux**: `yay -S mcpp-bin` installs the release binary; `yay -S mcpp-m` builds from source. Stable-release automation reconciles `mcpp-bin` only; `mcpp-m` and `mcpp-git` are maintained by hand and may lag.
- **pip**: `pip install mcpp-bin`; `pipx install mcpp-bin` gives it its own environment. The wheels carry the release binary for Linux x86_64/aarch64, macOS 14+ on Apple silicon and Windows x86_64; user data stays in `~/.mcpp/`.
- **Nix**: `nix run github:mcpp-community/nix-mcpp -- --version`; install with `nix profile add github:mcpp-community/nix-mcpp` on Nix 2.30+, or `nix profile install` before it. The flake follows each stable release and its overlay provides `pkgs.mcpp-bin`.

On Homebrew, AUR and nixpkgs the name `mcpp` belongs to an unrelated C preprocessor; on PyPI it belongs to an unrelated project. The packages above are named to avoid it. Getting Started: [01 — Getting Started](docs/01-getting-started.md#installation).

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

## Positioning

A C++ project needs a build description, dependencies, a compiler and an environment. mcpp provides them as one program. The table places the closest tool for each part; each tool does more in its own area.

| mcpp | closest tool |
|---|---|
| build system | CMake + Ninja |
| build plugins | Zig's `build.zig`, xmake rules |
| package manager | vcpkg, Conan |
| toolchain manager | rustup, nvm |
| environment and runtime | conda, Nix |

## Capabilities

The same model covers C++ modules, dependencies, toolchains, cross-compilation, devices and packaging. Each row names the chapter that owns it.

<details>
<summary>Capabilities by area</summary>

| Area | What it provides | Docs |
|---|---|---|
| Build | C++20/23/26 modules, `import std`, incremental BMIs, `compile_commands.json` | [01](docs/01-getting-started.md), [26](docs/26-build-optimizations.md) |
| Dependencies | SemVer constraints, `mcpp.lock`, namespaces, workspaces | [05](docs/05-dependencies.md), [07](docs/07-workspace.md) |
| Toolchains and targets | host defaults installed on demand, `--target`, cross and bare metal | [20](docs/20-toolchains.md), [21](docs/21-the-target-triple.md), [40](docs/40-baremetal.md) |
| Devices | CUDA, HIP, SYCL, Vulkan/SPIR-V and Ascend C rule packages; runners | [41](docs/41-devices.md), [42](docs/42-heterogeneous-builds.md) |
| Distribution | `mcpp pack`, static musl, `mcpp publish`, SBOM | [10](docs/10-pack-and-release.md), [11](docs/11-publishing-a-library.md), [12](docs/12-binary-distribution.md) |
| Extensibility | `build.mcpp`, rule packages, board-support packages | [30](docs/30-build-mcpp.md), [31](docs/31-authoring-a-rule-package.md), [34](docs/34-authoring-a-bsp.md) |

</details>

## Benchmark

On the 2026-08-14 standard run, a comment-only edit to a hub interface finished in 0.40 s, against 83.21 s for cmake and 82.15 s for xmake. The default build suppresses the module cascade when an interface's BMI is unchanged.

<details>
<summary>Benchmark data and methodology</summary>

| scenario | `mcpp` | `cmake` | `xmake` |
|---|---|---|---|
| `cold` | 86.69s | 91.74s | 90.54s |
| `noop` | 0.16s | 0.32s | 0.38s |
| `touch-hub` | 0.42s | 83.21s | 82.48s |
| `edit-body` | 80.87s | 85.30s | 84.33s |
| `edit-comment` | 0.40s | 83.21s | 82.15s |

Measured 2026-08-14 on `mcpp@2026.8.13.1`, Linux x86_64, gcc 16.1.0; `mcpp` is the default build (`bmi_schedule` off). The pinned workload is `mcpp-2026.8.11.3` (137 modules, 57k lines). Method and raw data: [`bench/README.md`](bench/README.md).

</details>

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

<details>
<summary>Projects, contribution and credits</summary>

**Projects using mcpp**

| Project | Description |
|---|---|
| [mcpp](https://github.com/mcpp-community/mcpp) | mcpp itself, written in C++23 modules and self-hosted |
| [tinyhttps](https://github.com/mcpplibs/tinyhttps) | C++23 HTTP/HTTPS client with SSE streaming |
| [llmapi](https://github.com/mcpplibs/llmapi) | OpenAI-compatible C++ LLM client |
| [imgui-m](https://github.com/mcpplibs/imgui-m) | Dear ImGui as a C++23 module package |
| [cmdline](https://github.com/mcpplibs/cmdline) | command-line parsing library used by mcpp |

**Contribution**

Open an issue first; implement the change on a branch; open a pull request and make CI pass. Commit prefixes: `feat:`, `fix:`, `test:`, `docs:`, `refactor:`. The agent workflow and the full contributor guide are in [`.agents/skills/mcpp-contributing/SKILL.md`](.agents/skills/mcpp-contributing/SKILL.md) and [90 — Building from Source and Contributing](docs/90-build-from-source.md).

**Credits**

Built on [xlings](https://github.com/openxlings/xlings), [ninja](https://github.com/ninja-build/ninja) and [mcpplibs.cmdline](https://github.com/mcpplibs/cmdline); inspired by [xmake](https://github.com/xmake-io/xmake) and [cargo](https://github.com/rust-lang/cargo).

</details>
