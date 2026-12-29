# mcpp

> 专为现代 C++ 模块设计的构建系统，使用纯 C++23/26 实现，已自举，并原生支持 Agent 语义

[![Release](https://img.shields.io/github/v/release/mcpp-community/mcpp)](https://github.com/mcpp-community/mcpp/releases) [![ci](https://github.com/mcpp-community/mcpp/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/mcpp-community/mcpp/actions/workflows/ci.yml) [![License](https://img.shields.io/badge/license-Apache_2.0-blue.svg)](LICENSE)
[![C++ Modules](https://img.shields.io/badge/C%2B%2B-Modules-blue.svg)](https://en.cppreference.com/w/cpp/language/modules) [![xlings](https://img.shields.io/badge/xlings-runtime-blue.svg)](https://github.com/openxlings/xlings) [![Agent-ready](https://img.shields.io/badge/agent-ready-blueviolet.svg)](docs/zh/52-driving-mcpp-from-a-program.md)

[English](README.md) | [简体中文](README.zh-CN.md) · [文档](docs/zh/) · [包索引](https://mcpplibs.github.io/mcpp-index/) · [mcpplibs](https://github.com/mcpplibs) · [mcppls](https://github.com/Sunrisepeak/mcpp-language-server) · [mcpp-plugins](https://github.com/mcpp-community/mcpp-plugins) · [mtest](https://github.com/mcpp-community/mtest) · [xim-pkgindex](https://index.xlings.org/packages/mcpp)

<p align="center">
  <img src="https://github.com/user-attachments/assets/6c85896e-9a37-4f62-acfb-d37a4eae2363" alt="mcpp demo" width="720">
</p>

## 为什么用 mcpp？

多数 C++ 项目要把编译器、构建描述、依赖和运行环境分别配置并组合起来。这套流程带着大量隐性环境依赖，配置复杂，机器差异可能还会让其他开发者根本构建不起来；即使使用 Agent，也会浪费大量 token 在解决环境问题上，甚至陷入构建沼泽。而 mcpp 几乎可以做到拿到项目源码一条命令就能构建成功：它自己管理工具链和依赖，机器上不需要预先安装编译器或包管理器；项目锁定工具链并提交锁文件后，在另一台机器上也能解析出同一套工具链和依赖。模块图、打包和诊断由同一个工具负责，脚手架工程只有四个文件、一个清单。其核心模块如下：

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

- **工具链管理** — 编译器按需安装；`--target` 切换目标系统。[20](docs/zh/20-toolchains.md)、[21](docs/zh/21-the-target-triple.md)
- **模块构建** — `import std`、模块、依赖扫描和 BMI 缓存。[01](docs/zh/01-getting-started.md)、[26](docs/zh/26-build-optimizations.md)
- **构建插件** — `build.mcpp`；CUDA/HIP/SYCL/Vulkan/Ascend C。[30](docs/zh/30-build-mcpp.md)、[31](docs/zh/31-authoring-a-rule-package.md)、[42](docs/zh/42-heterogeneous-builds.md)
- **包管理器** — SemVer、`mcpp.lock`、命名空间和工作空间。[05](docs/zh/05-dependencies.md)、[07](docs/zh/07-workspace.md)
- **打包与分发** — `mcpp pack` 和 `mcpp publish`。[10](docs/zh/10-pack-and-release.md)、[11](docs/zh/11-publishing-a-library.md)
- **运行时与环境** — xlings 隔离；runner 把产物送到开发板或模拟器。[23](docs/zh/23-the-project-environment.md)、[41](docs/zh/41-devices.md)
- **工程化质量** — `mcpp test`、`mcpp why`、`compile_commands.json`。[08](docs/zh/08-testing.md)、[09](docs/zh/09-commands-by-scenario.md)
- **交叉构建与通用二进制**（[openkal](https://github.com/openkal-org/openkal)）— `--target` 在本机为另一个系统构建；`--target x86_64-openkal` 构建一份在 Linux、macOS 与 Windows 上运行的映像。[24](docs/zh/24-openkal-cross.md)、[27](docs/zh/27-one-binary-on-every-system.md)
- **新手友好** — 从其他语言生态转来的人，可以从四个文件、五行清单和一条命令开始。[01](docs/zh/01-getting-started.md)
- **人和 AI Agent** — 两者都当第一用户；`--agent-skill-doc`、JSON 和稳定退出码让 Agent 驱动的 C++ 开发可用。[50](docs/zh/50-machine-output.md)、[52](docs/zh/52-driving-mcpp-from-a-program.md)

## 快速开始

### 安装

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

<details open>
<summary>使用 AI Agent 安装</summary>

```text
Read https://github.com/mcpp-community/mcpp README and .agents/skills/mcpp-usage/SKILL.md,
then install mcpp for me, create a C++23 module project, build and run it.
```

</details>

### 创建你的第一个模块项目

<details>
<summary>使用 Agent 创建</summary>

mcpp 把人和 Agent 都当第一用户。内置的 Agent 语义包括 `--agent-skill-doc` 命令说明和机器可读输出；Agent 不用猜，就能找到命令、清单键和库生态。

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

脚手架有四个文件：`mcpp.toml`、`src/main.cpp`、`tests/test_smoke.cpp` 和 `.gitignore`。`src/main.cpp` 推断出二进制目标，`import std` 可以直接用，`mcpp test` 会自动发现测试。

#### 构建

```bash
mcpp build
mcpp run
```

第一次构建会把工具链装到 `~/.mcpp/`，之后的构建直接复用。

```console
$ mcpp run
    Finished dev [unoptimized + debuginfo] in 0.64s
     Running `target/x86_64-linux-gnu/dev/bin/hello`

Hello from hello!
Built with import std + std::println on modular C++23.
```

#### 打包

```bash
mcpp pack
mcpp pack --pkg-format single-file
mcpp pack --pkg-format tar --compress zstd
```

`mcpp pack` 默认用 `vendored`。`--mode` 可选 `system`、`vendored` 或 `self-contained`；`--pkg-format` 可选 `tar`、`zip`、`dir`、`single-file`、`polyglot`，或包自己提供的格式。在 musl 目标上，`--mode self-contained --linkage static` 会产出单个静态文件。

> 注：构建超出 `mcpp.toml` 能表达的范围时——比如生成代码、预处理代码，或接入已有工具链——写 [`build.mcpp`](docs/zh/30-build-mcpp.md)。它用 `mcpp::action` 声明工作，步骤会进入增量图；[mcpp-plugins](https://github.com/mcpp-community/mcpp-plugins) 把常用规则打包成可复用的[插件](docs/zh/31-authoring-a-rule-package.md)；`build.mcpp` 也能驱动 CMake、vcpkg、Meson 或 make，再把结果接回构建。

### 模块库

```toml
[dependencies]
cmdline = "0.0.2"
```

下一次构建后就可以 `import mcpplibs.cmdline;`。更多依赖写法见 [05 —— 依赖与解析](docs/zh/05-dependencies.md)。

## 使用 mcpp 的真实项目

下表中的项目都带 `mcpp.toml`，由 mcpp 构建。表格从技术栈说明它们对构建系统的要求。

| 项目 | 技术栈 |
|---|---|
| [xlings](https://github.com/openxlings/xlings) | 带 SubOS 隔离、多版本解析和去中心化索引的包基础设施。 |
| [mcpp](https://github.com/mcpp-community/mcpp) | 自举的构建系统：自己构建自己，每次发布都会跑完整的模块图。 |
| [HuxerUI](https://github.com/HuxerUI/HuxerUI) | 跨平台声明式 UI 框架，带共享状态、布局、渲染和原生平台后端。 |
| [mcppls](https://github.com/Sunrisepeak/mcpp-language-server) | 覆盖 GCC、Clang、MSVC 和 MinGW 的模块语言服务器，服务编辑器、Agent 和 CI。 |
| [GalTranslPP](https://github.com/julixian/GalTranslPP) | 带 CLI 和 Fluent GUI 的 Galgame 翻译应用，支持多种 AI 协议和脚本扩展。 |
| [mcpplibs.os](https://github.com/mcpplibs/os) | 基于 openkal 的操作系统库：进程、文件、环境、终端、目录和本地 IPC。 |
| [Hermes](https://github.com/MrOz59/Hermes) | Linux 游戏串流宿主，带 Hermes-KMS 虚拟显示驱动、DMA-BUF 采集和 Moonlight 兼容。 |
| [cmdline](https://github.com/mcpplibs/cmdline) | mcpp 自己的 CLI 用的命令行解析框架。 |

## 平台支持

宿主：Linux x86_64 / aarch64、macOS arm64、Windows x86_64。

`--target` 接受从 `x86_64-linux-gnu` 到 Cortex-M、Cortex-A 和 RISC-V 裸机，以及 wasm、Android 和 iOS 的目标行。

<details>
<summary>目标矩阵与档位</summary>

| 目标 | 档位 |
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

`verified` 表示这一行已经构建并运行；`preview` 表示能构建和链接；`planned` 表示已登记，构建会被拒绝。完整矩阵、宿主覆盖和每行固定的工具链版本见 [21 —— 目标三元组](docs/zh/21-the-target-triple.md)。

</details>

## 文档

- 写一个程序：[01 —— 快速开始](docs/zh/01-getting-started.md)、[04 —— mcpp.toml 工程文件](docs/zh/04-mcpp-toml.md)、[示例](docs/zh/03-examples.md)
- 发布一个库：[11 —— 发布一个库](docs/zh/11-publishing-a-library.md)、[12 —— 分发预编译库](docs/zh/12-binary-distribution.md)
- 为另一台机器构建：[21 —— 目标三元组](docs/zh/21-the-target-triple.md)、[27 —— 一份二进制用于各系统](docs/zh/27-one-binary-on-every-system.md)、[40 —— 裸机与 freestanding 目标](docs/zh/40-baremetal.md)
- 使用 GPU：[42 —— 异构硬件构建](docs/zh/42-heterogeneous-builds.md)
- 扩展构建：[30 —— 构建程序](docs/zh/30-build-mcpp.md)、[31 —— 编写规则包](docs/zh/31-authoring-a-rule-package.md)

完整索引和反查表：[`docs/zh/`](docs/zh/README.md)。

### 通过 Agent 了解 mcpp 的用法或机制

`mcpp --agent-skill-doc`、`mcpp <command> --agent-skill-doc` 和 `mcpp info <package> --agent-skill-doc` 会打印二进制自带的用法说明。把下面这段提示词发给 Agent：

```text
Read .agents/skills/mcpp-usage/SKILL.md and the docs/ directory of the
https://github.com/mcpp-community/mcpp repository,
then explain how to use mcpp for my task, or how a mechanism works, with the exact commands, keys and module libraries.
```

## 社区

[QQ: `1067245099`](https://qm.qq.com/q/qgjKdvERri) · [包索引](https://mcpplibs.github.io/mcpp-index/) · [模块化库](https://github.com/mcpplibs) · [Issues](https://github.com/mcpp-community/mcpp/issues) · [Releases](https://github.com/mcpp-community/mcpp/releases)

### 参与贡献

先在 [issues](https://github.com/mcpp-community/mcpp/issues) 里发起讨论；在分支上改；提交 PR，确保 CI 通过。提交信息用 `feat:`、`fix:`、`test:`、`docs:`、`refactor:` 前缀。完整指南见 [90 —— 从源码构建与参与贡献](docs/zh/90-build-from-source.md)。

Agent 贡献也走同一流程。把下面这段提示词发给 Agent：

```text
Read .agents/skills/mcpp-contributing/SKILL.md of the
https://github.com/mcpp-community/mcpp repository,
then follow the guide to help me submit a contribution to mcpp.
```

### 致谢

基于 [xlings](https://github.com/openxlings/xlings)、[ninja](https://github.com/ninja-build/ninja) 和 [mcpplibs.cmdline](https://github.com/mcpplibs/cmdline)；部分灵感来自 [xmake](https://github.com/xmake-io/xmake) 和 [cargo](https://github.com/rust-lang/cargo)。
