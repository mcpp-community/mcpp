# mcpp

> 面向现代 C++ 的模块优先构建系统 —— 用纯 C++23/26 编写并自举

[![Release](https://img.shields.io/github/v/release/mcpp-community/mcpp)](https://github.com/mcpp-community/mcpp/releases) [![ci](https://github.com/mcpp-community/mcpp/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/mcpp-community/mcpp/actions/workflows/ci.yml) [![License](https://img.shields.io/badge/license-Apache_2.0-blue.svg)](LICENSE)
[![C++ Modules](https://img.shields.io/badge/C%2B%2B-Modules-blue.svg)](https://en.cppreference.com/w/cpp/language/modules) [![xlings](https://img.shields.io/badge/xlings-runtime-blue.svg)](https://github.com/openxlings/xlings) [![Agent-ready](https://img.shields.io/badge/agent-ready-blueviolet.svg)](docs/zh/52-driving-mcpp-from-a-program.md)

[English](README.md) | [简体中文](README.zh-CN.md) · [文档](docs/zh/) · [包索引](https://mcpplibs.github.io/mcpp-index/) · [mcpplibs](https://github.com/mcpplibs) · [mcppls](https://github.com/Sunrisepeak/mcpp-language-server) · [mcpp-plugins](https://github.com/mcpp-community/mcpp-plugins) · [mtest](https://github.com/mcpp-community/mtest) · [xim-pkgindex](https://index.xlings.org/packages/mcpp)

<p align="center">
  <img src="https://github.com/user-attachments/assets/6c85896e-9a37-4f62-acfb-d37a4eae2363" alt="mcpp demo" width="720">
</p>

## 为什么是 mcpp？

C++ 工程通常先从多套工具中拼出编译器、构建描述、依赖与运行环境。Agent 在编译第一行之前，会把上下文与 token 花在这套环境准备上。mcpp 把它合成一个程序。

默认路径覆盖编译器、模块图、依赖解析、打包与诊断，因此新工程的部件更少，清单也更短。组合如下：

```text
mcpp = toolchain management             | analogous: rustup, nvm
     + module build system              | analogous: CMake + Ninja
     + build plugins                    | analogous: Zig build, xmake rules
     + package manager                  | analogous: vcpkg, Conan
     + packaging and distribution       | analogous: cargo-dist, Conan packages
     + runtime and environment          | analogous: conda, Nix
     + engineering quality              | analogous: CTest, cargo test
     + Human x Agent first-class users  | TUI x agent semantics; built-in --agent-skill-doc
```

- **工具链管理** — 编译器按需安装；`--target` 切换目标系统。[20](docs/zh/20-toolchains.md)、[21](docs/zh/21-the-target-triple.md)
- **模块构建** — `import std`、模块、依赖扫描与 BMI 缓存。[01](docs/zh/01-getting-started.md)、[26](docs/zh/26-build-optimizations.md)
- **构建插件** — `build.mcpp`；CUDA/HIP/SYCL/Vulkan/Ascend C。[30](docs/zh/30-build-mcpp.md)、[31](docs/zh/31-authoring-a-rule-package.md)、[42](docs/zh/42-heterogeneous-builds.md)
- **包管理器** — SemVer、`mcpp.lock`、命名空间与工作空间。[05](docs/zh/05-dependencies.md)、[07](docs/zh/07-workspace.md)
- **打包与分发** — `mcpp pack` 与 `mcpp publish`。[10](docs/zh/10-pack-and-release.md)、[11](docs/zh/11-publishing-a-library.md)
- **运行时与环境** — xlings 隔离；runner 送到开发板或模拟器。[23](docs/zh/23-the-project-environment.md)、[41](docs/zh/41-devices.md)
- **工程化质量** — `mcpp test`、`mcpp why`、`compile_commands.json`。[08](docs/zh/08-testing.md)、[09](docs/zh/09-commands-by-scenario.md)
- **新手友好** — 四个文件、五行清单、一条命令。[01](docs/zh/01-getting-started.md)
- **Human 与 AI Agent** — 两者都是第一用户；`--agent-skill-doc`、JSON 与稳定退出码让 Agent 驱动的 C++ 开发可用。[50](docs/zh/50-machine-output.md)、[52](docs/zh/52-driving-mcpp-from-a-program.md)

## 快速开始

### 安装

<details open>
<summary>使用 AI Agent 安装</summary>

```text
Read https://github.com/mcpp-community/mcpp README and .agents/skills/mcpp-usage/SKILL.md,
then install mcpp for me, create a C++23 module project, build and run it.
```

</details>

**使用 xlings 安装**

```bash
xlings install mcpp -y
```

<details>
<summary>尚未安装 xlings？点击查看安装命令</summary>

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
<summary>其他安装方式</summary>

1. `curl -fsSL https://github.com/mcpp-community/mcpp/releases/latest/download/install.sh | bash`
2. `brew install mcpp-community/mcpp/mcpp-m`
3. `yay -S mcpp-bin`
4. `pip install mcpp-bin`
5. `nix profile add github:mcpp-community/nix-mcpp`
6. AI 助手：`Read .agents/skills/mcpp-usage/SKILL.md, install mcpp, then create, build and run a C++23 module project.`

</details>

### 创建你的第一个模块项目

<details>
<summary>使用 Agent 创建</summary>

mcpp 把 Human 与 Agent 都作为第一用户。内置的 agent 语义——`--agent-skill-doc` 命令说明与机器可读输出——让 Agent 不必猜测就能发现命令面、清单键与相关库生态。

```text
Read https://github.com/mcpp-community/mcpp and .agents/skills/mcpp-usage/SKILL.md,
run `mcpp --agent-skill-doc`, then create a C++23 module project, build and run it,
report what you did, and assess how well mcpp's agent semantics support agent-driven development.
```

</details>

#### 创建

```bash
mcpp new hello && cd hello
```

脚手架包含四个文件：`mcpp.toml`、`src/main.cpp`、`tests/test_smoke.cpp` 与 `.gitignore`。`src/main.cpp` 推断出二进制目标，`import std` 直接可用，`mcpp test` 自动发现测试。

#### 构建

```bash
mcpp build
mcpp run
```

首次构建会把工具链安装到 `~/.mcpp/`，后续构建复用。

```console
$ mcpp run
    Finished dev [unoptimized + debuginfo] in 0.64s
     Running `target/x86_64-linux-gnu/<hash>/bin/hello`

Hello from hello!
Built with import std + std::println on modular C++23.
```

#### 打包

```bash
mcpp pack
mcpp pack --pkg-format single-file
mcpp pack --pkg-format tar --compress zstd
```

`mcpp pack` 默认使用 `vendored`。`--mode` 可选 `system`、`vendored` 或 `self-contained`；`--pkg-format` 可选 `tar`、`zip`、`dir`、`single-file`、`polyglot`，或包提供的格式。在 musl 目标上，`--mode self-contained --linkage static` 产出单个静态文件。

> 注：当构建超出 `mcpp.toml` 的表达——代码生成、代码预处理或接入现有工具链——写 [`build.mcpp`](docs/zh/30-build-mcpp.md)。它用 `mcpp::action` 声明工作，步骤因此进入增量图；[mcpp-plugins](https://github.com/mcpp-community/mcpp-plugins) 把常用规则打包成可复用的[插件](docs/zh/31-authoring-a-rule-package.md)，`build.mcpp` 也可以驱动 CMake、vcpkg、Meson 或 make，并把结果接回构建。

### 模块库

```toml
[dependencies]
cmdline = "0.0.2"
```

下一次构建后即可 `import mcpplibs.cmdline;`。更多依赖写法见 [05 —— 依赖与解析](docs/zh/05-dependencies.md)。

## 使用 mcpp 的真实项目

下表中的项目都带有 `mcpp.toml`，由 mcpp 构建。表格从技术栈说明它们对构建系统的要求。

| 项目 | 技术栈 |
|---|---|
| [xlings](https://github.com/openxlings/xlings) | 带 SubOS 隔离、多版本解析与去中心化索引的包基础设施。 |
| [mcpp](https://github.com/mcpp-community/mcpp) | 自举的构建系统；由自己构建，每次发布都会走完整的模块图。 |
| [HuxerUI](https://github.com/HuxerUI/HuxerUI) | 跨平台声明式 UI 框架，包含共享状态、布局、渲染与原生平台后端。 |
| [mcppls](https://github.com/Sunrisepeak/mcpp-language-server) | 覆盖 GCC、Clang、MSVC 与 MinGW 的模块语言服务器，服务编辑器、Agent 与 CI。 |
| [GalTranslPP](https://github.com/julixian/GalTranslPP) | 带 CLI 与 Fluent GUI 的 Galgame 翻译应用，支持多种 AI 协议与脚本扩展。 |
| [mcpplibs.os](https://github.com/mcpplibs/os) | 基于 openkal 的操作系统库：进程、文件、环境、终端、目录与本地 IPC。 |
| [Hermes](https://github.com/MrOz59/Hermes) | Linux 游戏串流宿主，包含 Hermes-KMS 虚拟显示驱动、DMA-BUF 采集与 Moonlight 兼容。 |
| [cmdline](https://github.com/mcpplibs/cmdline) | mcpp 自身 CLI 使用的命令行解析框架。 |

## 平台支持

宿主：Linux x86_64 / aarch64、macOS arm64、Windows x86_64。

`--target` 接受从 `x86_64-linux-gnu` 到 Cortex-M、Cortex-A 与 RISC-V 裸机，以及 wasm、Android 与 iOS 的目标行。

<details>
<summary>目标矩阵与档位</summary>

| 目标 | 档位 | 说明 |
|---|---|---|
| `x86_64-linux-gnu` | verified | Linux 宿主默认 |
| `x86_64-linux-musl` | verified | 全静态 Linux |
| `x86_64-windows-gnu` | verified | MinGW-w64，不需要 Visual Studio |
| `aarch64-macos` | verified | macOS 宿主默认 |
| `riscv64-none-elf` | verified | RISC-V 裸机 |
| `thumbv7em-none-eabihf` | verified | Cortex-M4F / M7F 硬浮点 |
| `wasm32-emscripten` | verified | 使用 Emscripten 自带 sysroot 的 wasm |
| `aarch64-linux-android` | verified | Android NDK |
| `aarch64-ios-sim` | verified | iOS 模拟器 |

`verified` 表示该行已构建并运行；`preview` 表示可以构建和链接；`planned` 表示已登记、构建会被拒绝。完整矩阵、宿主覆盖与每行工具链的固定版本见 [21 —— 目标三元组](docs/zh/21-the-target-triple.md)。

</details>

## 文档

- 写一个程序：[01 —— 快速开始](docs/zh/01-getting-started.md)、[04 —— mcpp.toml 工程文件](docs/zh/04-mcpp-toml.md)、[示例](docs/zh/03-examples.md)
- 发布一个库：[11 —— 发布一个库](docs/zh/11-publishing-a-library.md)、[12 —— 分发预编译库](docs/zh/12-binary-distribution.md)
- 为另一台机器构建：[21 —— 目标三元组](docs/zh/21-the-target-triple.md)、[40 —— 裸机目标](docs/zh/40-baremetal.md)
- 使用 GPU：[42 —— 异构构建](docs/zh/42-heterogeneous-builds.md)
- 扩展构建：[30 —— 构建程序](docs/zh/30-build-mcpp.md)、[31 —— 规则包](docs/zh/31-authoring-a-rule-package.md)

完整索引与反查表：[`docs/zh/`](docs/zh/README.md)。

### 通过 Agent 了解 mcpp 的用法或机制

`mcpp --agent-skill-doc`、`mcpp <command> --agent-skill-doc` 与 `mcpp info <package> --agent-skill-doc` 打印二进制自带的用法说明。发送以下提示词：

```text
Read .agents/skills/mcpp-usage/SKILL.md and the docs/ directory of the
https://github.com/mcpp-community/mcpp repository,
then explain how to use mcpp for my task, or how a mechanism works, with the exact commands, keys and module libraries.
```

## 社区

[社区论坛](https://forum.d2learn.org/category/20) · [包索引](https://mcpplibs.github.io/mcpp-index/) · [模块化库](https://github.com/mcpplibs) · [Issues](https://github.com/mcpp-community/mcpp/issues) · [Releases](https://github.com/mcpp-community/mcpp/releases)

### 参与贡献

先在 [issues](https://github.com/mcpp-community/mcpp/issues) 中发起讨论；在分支上实现改动；提交 PR 并确保 CI 通过。提交信息使用 `feat:`、`fix:`、`test:`、`docs:`、`refactor:` 前缀。完整指南见 [90 —— 从源码构建与参与贡献](docs/zh/90-build-from-source.md)。

Agent 贡献遵循同一流程。发送以下提示词：

```text
Read .agents/skills/mcpp-contributing/SKILL.md of the
https://github.com/mcpp-community/mcpp repository,
then follow the guide to help me submit a contribution to mcpp.
```

### 致谢

基于 [xlings](https://github.com/openxlings/xlings)、[ninja](https://github.com/ninja-build/ninja) 与 [mcpplibs.cmdline](https://github.com/mcpplibs/cmdline)；灵感来自 [xmake](https://github.com/xmake-io/xmake) 与 [cargo](https://github.com/rust-lang/cargo)。
