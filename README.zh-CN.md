# mcpp

> 面向现代 C++ 的模块优先构建系统 —— 用纯 C++23/26 编写并自举

[English](README.md) | [简体中文](README.zh-CN.md) · [文档](docs/zh/) · [包索引](https://mcpplibs.github.io/mcpp-index/) · [mcpplibs](https://github.com/mcpplibs) · [mcppls](https://github.com/Sunrisepeak/mcpp-language-server) · [xim-pkgindex](https://index.xlings.org/packages/mcpp)

[![Release](https://img.shields.io/github/v/release/mcpp-community/mcpp)](https://github.com/mcpp-community/mcpp/releases)
[![ci](https://github.com/mcpp-community/mcpp/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/mcpp-community/mcpp/actions/workflows/ci.yml)
[![License](https://img.shields.io/badge/license-Apache_2.0-blue.svg)](LICENSE)

<p align="center">
  <img src="https://github.com/user-attachments/assets/6c85896e-9a37-4f62-acfb-d37a4eae2363" alt="mcpp demo" width="720">
</p>

## 为什么是 mcpp？

一个 C++ 工程通常从多套工具中拼出构建系统、包管理器、编译器与运行环境。mcpp 把它们合成一个程序：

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

- **工具链管理** — 宿主默认工具链（`gcc@16.2.0` 或 `llvm@23.1.3`）按需安装；`--target` 把同一次构建应用到另一套系统。[20](docs/zh/20-toolchains.md)、[21](docs/zh/21-the-target-triple.md) | 类似 rustup、nvm
- **模块构建** — `import std`、模块接口单元与分区都是构建输入；依赖扫描与 BMI 缓存自动完成。[01](docs/zh/01-getting-started.md)、[26](docs/zh/26-build-optimizations.md) | 类似 CMake + Ninja
- **构建插件** — `build.mcpp` 与规则包扩展构建；CUDA、HIP、SYCL、Vulkan/SPIR-V 与 Ascend C 都是规则包。[30](docs/zh/30-build-mcpp.md)、[31](docs/zh/31-authoring-a-rule-package.md)、[42](docs/zh/42-heterogeneous-builds.md) | 类似 Zig build、xmake rules
- **包管理器** — SemVer 约束、`mcpp.lock`、命名空间与工作空间。[05](docs/zh/05-dependencies.md)、[07](docs/zh/07-workspace.md) | 类似 vcpkg、Conan
- **打包与分发** — `mcpp pack` 生成可分发产物；在 musl 目标上配合静态链接，产物是单个文件，`mcpp publish` 写入索引条目。[10](docs/zh/10-pack-and-release.md)、[11](docs/zh/11-publishing-a-library.md) | 类似 cargo-dist、Conan packages
- **运行时与环境** — xlings 把工具链与依赖留在隔离的用户态环境中；runner 把产物送到开发板或模拟器。[23](docs/zh/23-the-project-environment.md)、[41](docs/zh/41-devices.md) | 类似 conda、Nix
- **工程化质量** — `mcpp test`、`mcpp why` 与 `compile_commands.json` 记录并解释一次构建。[08](docs/zh/08-testing.md)、[09](docs/zh/09-commands-by-scenario.md) | 类似 CTest、cargo test
- **新手友好** — `mcpp new` 写出四个文件，清单五行，首次构建会安装编译器；从其他语言生态转来的开发者不必先组装 C++ 工具链。[01](docs/zh/01-getting-started.md) | 类似 cargo new
- **Agent 可读** — `mcpp emit sbom`、`mcpp emit build-database`、稳定的退出码与 JSON 记录，让 Agent 读取构建结果，而不是解析散文。[50](docs/zh/50-machine-output.md)、[52](docs/zh/52-driving-mcpp-from-a-program.md) | 类似 cargo metadata

`|` 后的名字只是帮助定位的类比；每个工具在自己的领域内都比 mcpp 做得更多。

## 快速开始

### 安装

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

### 第一个项目

```bash
mcpp new hello && cd hello
mcpp build
mcpp run
```

首次构建会把工具链安装到 `~/.mcpp/`，后续构建复用。脚手架包含四个文件：`mcpp.toml`、`src/main.cpp`、`tests/test_smoke.cpp` 与 `.gitignore`。`src/main.cpp` 推断出二进制目标，`import std` 直接可用，`mcpp test` 自动发现测试。

```console
$ mcpp run
    Finished dev [unoptimized + debuginfo] in 0.64s
     Running `target/x86_64-linux-gnu/<hash>/bin/hello`

Hello from hello!
Built with import std + std::println on modular C++23.
```

### 模块库

```toml
[dependencies]
cmdline = "0.0.2"
```

下一次构建后即可 `import mcpplibs.cmdline;`。更多依赖写法见 [05 —— 依赖与解析](docs/zh/05-dependencies.md)。

## 使用 mcpp 的项目

下表中的项目都带有 `mcpp.toml`，由 mcpp 构建。表格从复杂度说明它们对构建系统的要求。

| 项目 | 复杂度 |
|---|---|
| [xlings](https://github.com/openxlings/xlings) | 带 SubOS 隔离、多版本解析与去中心化索引的包基础设施 |
| [mcpp](https://github.com/mcpp-community/mcpp) | 构建工具自身；由自己构建，每次发布都会走完整的模块图 |
| [HuxerUI](https://github.com/HuxerUI/HuxerUI) | 跨平台声明式 UI 框架，包含共享状态、布局、渲染与原生平台后端 |
| [mcppls](https://github.com/Sunrisepeak/mcpp-language-server) | 模块语言服务器；在 GCC、Clang、MSVC 与 MinGW 上维持同一套模块语义，服务编辑器、Agent 与 CI |
| [GalTranslPP](https://github.com/julixian/GalTranslPP) | 带 CLI 与 Fluent GUI 的 Galgame 翻译应用，支持多种 AI 协议、翻译缓存与脚本扩展 |
| [mcpplibs.os](https://github.com/mcpplibs/os) | 基于 openkal 的操作系统库：进程、文件、环境、终端、目录与本地 IPC，并提供编译期平台常量 |
| [Hermes](https://github.com/MrOz59/Hermes) | Linux 游戏串流宿主，包含 Hermes-KMS 虚拟显示驱动、DMA-BUF 采集与 Sunshine/Moonlight 兼容 |
| [cmdline](https://github.com/mcpplibs/cmdline) | mcpp 自身 CLI 使用的命令行解析框架 |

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

## 社区

[社区论坛](https://forum.d2learn.org/category/20) · [包索引](https://mcpplibs.github.io/mcpp-index/) · [模块化库](https://github.com/mcpplibs) · [Issues](https://github.com/mcpp-community/mcpp/issues) · [Releases](https://github.com/mcpp-community/mcpp/releases)

## 参与贡献

先在 [issues](https://github.com/mcpp-community/mcpp/issues) 中发起讨论；在分支上实现改动；提交 PR 并确保 CI 通过。提交信息使用 `feat:`、`fix:`、`test:`、`docs:`、`refactor:` 前缀。Agent 贡献流程与完整指南见 [`.agents/skills/mcpp-contributing/SKILL.md`](.agents/skills/mcpp-contributing/SKILL.md) 与 [90 —— 从源码构建与参与贡献](docs/zh/90-build-from-source.md)。

## 致谢

基于 [xlings](https://github.com/openxlings/xlings)、[ninja](https://github.com/ninja-build/ninja) 与 [mcpplibs.cmdline](https://github.com/mcpplibs/cmdline)；灵感来自 [xmake](https://github.com/xmake-io/xmake) 与 [cargo](https://github.com/rust-lang/cargo)。
