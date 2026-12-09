# mcpp

> 面向现代 C++ 的模块优先构建系统 —— 用纯 C++23/26 编写并自举

[English](README.md) | [简体中文](README.zh-CN.md) · [文档](docs/zh/) · [包索引](https://mcpplibs.github.io/mcpp-index/) · [mcpplibs](https://github.com/mcpplibs) · [mcppls](https://github.com/Sunrisepeak/mcpp-language-server) · [xim-pkgindex](https://index.xlings.org/packages/mcpp)

[![Release](https://img.shields.io/github/v/release/mcpp-community/mcpp)](https://github.com/mcpp-community/mcpp/releases)
[![ci](https://github.com/mcpp-community/mcpp/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/mcpp-community/mcpp/actions/workflows/ci.yml)
[![License](https://img.shields.io/badge/license-Apache_2.0-blue.svg)](LICENSE)

<p align="center">
  <img src="https://github.com/user-attachments/assets/6c85896e-9a37-4f62-acfb-d37a4eae2363" alt="mcpp demo" width="720">
</p>

> 早期版本：接口与行为可能变化；issue 与 PR 均受欢迎。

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

## 选择 mcpp 的理由

一个 C++ 工程通常从多套工具中拼出构建系统、包管理器、编译器与运行环境。mcpp 把它们合成一个程序：

```text
mcpp = toolchain management
     + module build system
     + package manager
     + packaging and distribution
     + engineering quality
     + agent-facing contracts
```

- **工具链管理** — 宿主默认工具链（`gcc@16.2.0` 或 `llvm@23.1.3`）按需安装；`--target` 把同一次构建应用到另一套系统。[20](docs/zh/20-toolchains.md)、[21](docs/zh/21-the-target-triple.md)
- **模块** — `import std`、模块接口单元与分区都是构建输入；依赖扫描与 BMI 缓存自动完成。[01](docs/zh/01-getting-started.md)、[26](docs/zh/26-build-optimizations.md)
- **打包** — `mcpp pack` 生成可分发产物；在 musl 目标上配合静态链接，产物是单个文件，`mcpp publish` 写入索引条目。[10](docs/zh/10-pack-and-release.md)、[11](docs/zh/11-publishing-a-library.md)
- **工程化质量** — `mcpp test`、`mcpp why`、`compile_commands.json`、`mcpp emit sbom` 与 `mcpp emit build-database` 记录并解释一次构建。[08](docs/zh/08-testing.md)、[50](docs/zh/50-machine-output.md)
- **新手友好** — `mcpp new` 写出四个文件，清单五行，首次构建会安装编译器；从其他语言生态转来的开发者不必先组装 C++ 工具链。[01](docs/zh/01-getting-started.md)
- **Agent 可读** — 稳定的退出码、JSON 记录与有文档的机器契约，让 Agent 读取构建结果，而不是解析散文。[50](docs/zh/50-machine-output.md)、[52](docs/zh/52-driving-mcpp-from-a-program.md)

## 基准测试

在 2026-08-14 的标准运行中，对 hub 接口做一次仅注释修改耗时 0.40 s，cmake 为 83.21 s，xmake 为 82.15 s。默认构建在接口 BMI 未变时跳过模块级联。

<details>
<summary>基准数据与方法</summary>

| 场景 | `mcpp` | `cmake` | `xmake` |
|---|---|---|---|
| `cold` | 86.69s | 91.74s | 90.54s |
| `noop` | 0.16s | 0.32s | 0.38s |
| `touch-hub` | 0.42s | 83.21s | 82.48s |
| `edit-body` | 80.87s | 85.30s | 84.33s |
| `edit-comment` | 0.40s | 83.21s | 82.15s |

测量于 2026-08-14，`mcpp@2026.8.13.1`，Linux x86_64，gcc 16.1.0；`mcpp` 为默认构建（`bmi_schedule` 关闭）。固定工作负载为 `mcpp-2026.8.11.3`（137 个模块、57k 行）。方法与原始数据见 [`bench/README.zh-CN.md`](bench/README.zh-CN.md)。

</details>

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

<details>
<summary>使用 mcpp 的项目、贡献与致谢</summary>

**使用 mcpp 的项目**

| 项目 | 说明 |
|---|---|
| [mcpp](https://github.com/mcpp-community/mcpp) | mcpp 自身，由 C++23 模块写成并自举 |
| [tinyhttps](https://github.com/mcpplibs/tinyhttps) | 支持 SSE 流式传输的 C++23 HTTP/HTTPS 客户端 |
| [llmapi](https://github.com/mcpplibs/llmapi) | 兼容 OpenAI 的 C++ LLM 客户端 |
| [imgui-m](https://github.com/mcpplibs/imgui-m) | 以 C++23 模块包形式提供的 Dear ImGui |
| [cmdline](https://github.com/mcpplibs/cmdline) | mcpp 使用的命令行解析库 |

**参与贡献**

先在 [issues](https://github.com/mcpp-community/mcpp/issues) 中发起讨论；在分支上实现改动；提交 PR 并确保 CI 通过。提交信息使用 `feat:`、`fix:`、`test:`、`docs:`、`refactor:` 前缀。Agent 贡献流程与完整指南见 [`.agents/skills/mcpp-contributing/SKILL.md`](.agents/skills/mcpp-contributing/SKILL.md) 与 [90 —— 从源码构建与参与贡献](docs/zh/90-build-from-source.md)。

**致谢**

基于 [xlings](https://github.com/openxlings/xlings)、[ninja](https://github.com/ninja-build/ninja) 与 [mcpplibs.cmdline](https://github.com/mcpplibs/cmdline)；灵感来自 [xmake](https://github.com/xmake-io/xmake) 与 [cargo](https://github.com/rust-lang/cargo)。

</details>
