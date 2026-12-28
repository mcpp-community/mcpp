---
name: mcpp-contributing
description: Use when contributing to the mcpp project — submitting bug fixes, new features, code optimizations, documentation improvements, or any PR. Covers issue creation, branch conventions, build verification, CI requirements, and PR workflow using gh and git.
---

# mcpp 项目开发贡献规范

## Overview

mcpp 项目的贡献流程：先创建 Issue → 切分支 → 实现改动 → 在 fork 中通过 CI → 提交 PR → CI 通过 → Review 合入。

- 仓库：https://github.com/mcpp-community/mcpp
- 构建：`mcpp build`（C++23 模块自举）
- 测试：`mcpp test` 覆盖 `tests/**/*.cpp`，`tests/e2e/` 提供真实二进制的端到端脚本
- CI：GitHub Actions，base 为 `main` 的 PR 触发分平台构建、测试与 E2E 检查

## 核心原则

### 禁止直接 push main

**所有改动必须通过 PR 合入 main**，无论改动大小。这包括：
- 代码改动（feat / fix / refactor）
- 文档改动（docs / skills / .agents/）
- 配置改动（mcpp.toml / xlings.toml / CI workflow）
- 版本号 bump（必须通过 PR，不能直接 push）

**唯一例外**：紧急 hotfix 需要 `--admin` 合入，但也必须先创建 PR。

违规示例（不允许）：
```bash
# ✗ 直接 push 到 main
git commit -m "docs: add skill" && git push origin main

# ✗ 绕过分支保护
git push origin feature:main
```

正确做法：
```bash
# ✓ 始终走 PR 流程
git checkout -b docs/add-release-skill
git commit -m "docs: add release skill"
git push -u origin docs/add-release-skill
gh pr create --title "docs: add release skill" --body "..."
# 等 CI 通过后合入
```

## 贡献流程

### 1. 创建 Issue（必须）

所有贡献先创建 Issue，特别是新功能。避免重复工作，留下讨论记录。

以仓库的模板创建，逐节填写；`What was tried` 与 `Research` 是必填的两节，没有结果时写明做过什么、查过何处：

```bash
gh issue create -R mcpp-community/mcpp --template bug.md       # 缺陷
gh issue create -R mcpp-community/mcpp --template feature.md   # 新能力
```

新能力先回答它能否是一个构建插件（[SPEC-007 §0](../../../docs/specs/build-plugins.md)“插件优先”）：能，则在
[mcpp-plugins](https://github.com/mcpp-community/mcpp-plugins) 提出；缺少接口时，向引擎提出的是接口。库的问题在
[mcpp-index](https://github.com/mcpplibs/mcpp-index)，工具与运行时的问题在
[xim-pkgindex](https://github.com/openxlings/xim-pkgindex)。

### 2. 创建分支

**必须从最新 main 创建分支，禁止在 main 上直接开发。**

```bash
git checkout main && git pull origin main
git checkout -b <type>/<short-description>
# type: feat / fix / refactor / test / docs / chore
```

分支命名规范：
- `feat/xxx` — 新功能
- `fix/xxx` — Bug 修复
- `refactor/xxx` — 重构
- `test/xxx` — 测试
- `docs/xxx` — 文档
- `chore/xxx` — 版本 bump、配置、依赖更新

### 3. 实现改动

**开发要求**
- 遵循现有代码风格（查看相邻代码）
- 模块导入用 `import std;` 和 `import mcpp.xxx;`
- 只改需要改的，不顺手重构不相关代码
- **循环嵌套不超过两层**：第三层改为具名的辅助函数、一次扁平的遍历（例如带深度的
  `recursive_directory_iterator`）或先收集再处理；确有必要保留三层时，在该处注释写明理由
- 平台相关代码放在 `modules/platform/`
- **接口在前，其余在私有片段**：一个 `.cppm` 在 `module :private;` 之前只写导出的接口与它所需的导入（导出的
  模板、`constexpr` 与推导返回类型的函数连同函数体）；非导出的声明、全部实现与只有实现用到的导入写在片段之后。
  实现单元（`module X;` 的 `.cpp`）并入其 `.cppm` 的片段；
  `build/prepare/*.cpp` 保持独立，它们用到的非导出声明留在片段之前。片段之前不写预处理指令、未命名的命名空间、
  命名空间作用域的 `static` 与 using 指令（自举版本按原样构建这样的源文件，GCC 不能构建）。片段使 BMI 只含接口：
  GCC 16 读取 `import mcpp.cli` 的递归随导入图的深度增长，在 8 MiB 的栈上溢出（mcpp#1027 UP-11）。`modules/manifest`、
  `build/execute` 等仍按原样书写：改动它们的 BMI 触发 GCC 16 读取 BMI 的缺陷（`Bad file data`、隐式析构函数的
  异常规格），见 mcpp#1027 UP-12

**构建验证**

```bash
# 用现有 bootstrap mcpp 自举构建
mcpp build
# 选择刚生成的 target/**/bin/mcpp（Windows 为 mcpp.exe），不要硬编码宿主 triple
<fresh-mcpp-binary> --version
```

**测试**

```bash
# C++ 单元/集成测试：由刚构建的二进制发现 tests/**/*.cpp
<fresh-mcpp-binary> test
# 端到端测试：显式把刚构建的二进制交给脚本
# 路径必须是刚构建产物的绝对路径；Windows 使用 mcpp.exe。
MCPP=<absolute-path-to-fresh-mcpp-or-mcpp.exe> bash tests/e2e/01_help_and_version.sh
MCPP=<absolute-path-to-fresh-mcpp-or-mcpp.exe> bash tests/e2e/<relevant-test>.sh
# 新功能按变更契约补充 focused unit/integration 和/或 E2E 覆盖
```

E2E 并不保证完全离线：部分脚本需要工具链、索引或 capability provider。
按 CI 等价方式设置 `MCPP_HOME`、镜像和其他 capability 后再运行；不要让缓存命中
或空 workspace 选择冒充行为覆盖。

C++ 端到端用例的写法（`tests/support`，设计 2026-11-20）：

- 等待被测程序给出的事件（一行输出、一个文件、退出），不等待时间；`sleep_for` 与 shell `sleep <n>` 的次数只减不增
  （`.github/tools/check_waits.sh`、`waits.baseline`）。只为改变修改时间的等待改用 `s::touch(file)`。
- 断言只在其 home 不被别人改写时成立的用例（回放的构建、快速路径）调用 `s::own_home()`，在自己的 home 中运行 mcpp，
  而不持有 `machine`；改写 home 配置的用例写自己 home 的 `config.toml`，不写共享 home 的。
- 继承的 home（`home::inherited`、`_inherit_toolchain.sh`）以用户的 home 为 upstream，不链接其载荷，不复制 subos。
- 每个 E2E 组带 `s::home_fixture`：共享的 home 是运行夹具，其填充记在夹具上。
- 形式本身是契约的输出（`--protocol-version`、`emit surface`）以 golden 文件整段比较；改变它的拉取请求以
  `MTEST_GOLDEN=update` 更新文件，审阅读取更新给出的改动。
- 程序写出的 `warning:` 与 `error:` 行由用例以 `e2e::expect_diagnostic` 声明；kit 以 `report` 方式统计未声明的行。
- 不变量（无改动的重建、第二个工程）以构建记录（`MCPP_BUILD_RECORD`）计数，以指标与界限陈述。

### 4. 提交 PR

**先在 fork 中验证。** 只改文档的 PR 除外。

1. fork 仓库，在 fork 的 Actions 页启用工作流；
2. 把分支推到 fork，以 PR 提交到 **fork 自己的 `main`**：`ci.yml` 在 fork 中运行同一组检查，不需要批准，也不占用主仓库的机器；
3. 检查通过之后，把同一个提交作为 PR 提交到主仓库，简介的 `Verified` 一节写出 fork 的 PR 与运行的链接。没有分到 macOS 机器的
   任务写明即可。

fork 中的结果由贡献者控制，只用于减少往返；主仓库的 CI 是合入的依据。维护者在主仓库的分支以标签 `ci:full` 取得同样的检查。

```bash
gh repo fork mcpp-community/mcpp --clone=false
git push -u <fork> <branch>
gh pr create -R <你的用户名>/mcpp --base main --head <branch> --title "<type>: 简短描述" --body-file pr.md   # fork 中的验证
gh pr create -R mcpp-community/mcpp --base main --head <你的用户名>:<branch> --title "<type>: 简短描述" --body-file pr.md
```

**PR 简介以 [`.github/pull_request_template.md`](../../../.github/pull_request_template.md) 为唯一格式**：`Summary`、`Verified`、
`Criteria`、`Intersections`、`Compatibility`、`Checks before merging`。标题与简介用英文；关联 Issue（`Closes #N`）；一个 PR
只做一件事，不混入无关改动。

### 5. CI 必须通过

CI 不通过的 PR 不会被合入。

```bash
gh pr checks <pr-number>           # 查看状态
gh run view <run-id> --log-failed  # 查看失败日志
```

一次提交的 CI 是 `ci.yml` 的一次运行，分段执行（设计见 `.agents/docs/2026-10-02-pr-ci-acceleration-and-the-toolchain-specification-design.md` 第二部分）：
| 阶段 | 内容 |
|------|------|
| `changes` | 按改动路径分类；只改了没有任何脚本、测试或源码读取的文档时，只跑 `docs` |
| `docs` | 不需要二进制的检查（版本钉、文档风格与结构、工作流断言等） |
| `lanes` | 本次运行的线，取自 `.github/ci.toml`（action [`repo-mirror`](../../../.github/actions/repo-mirror/README.md)）；完整集合把提交推送到镜像 `speak-agent/mcpp-mirror`，两边各运行自己的线 |
| `build-*` | 每个宿主构建一次 mcpp（`build.yml`），上传为 `mcpp-built-<host>` |
| `linux` / `linux-e2e`、`macos` / `macos-e2e` / `macos-ios`、`windows` / `windows-e2e` / `windows-msvc-xlings`、`cross`、`windows-cross`、`target-matrix`、`openkal` 等 | 各领域的可复用工作流（原来的 `ci-*.yml`），通过 `.github/actions/use-built-mcpp` 使用上面那次构建，不再各自构建 |
| `mirror-result` | 逐线写出镜像的部分（PR 上的状态 `mcpp-mirror / <线>`，链接到那里的任务），并取回它的测试记录，供报告与台账使用 |
| `e2e-coverage` | 每个 e2e 测试都在某个宿主上运行、由专门 job 运行，或在 `tests/e2e/coverage-exceptions.tsv` 中写明原因 |

`ci-aarch64-fresh-install`、`measure-windows-tool-crt` 与 `pypi-publish` 仍是按路径触发的独立工作流。每周的 `ci-weekly.yml`
运行从零构建的线（bootstrap、Windows 上 mcpp 的交叉构建）；改动 `xlings.toml` 的钉版时手动运行一次：
`gh workflow run ci-weekly.yml -R speak-agent/mcpp-mirror`。

**缓存。** 沙箱（工具链与索引）只由 main 保存；编译的结果（`.github/actions/compile-cache`）由 main 与完整集合保存，按内容寻址，
换沙箱或升 xlings 之后仍然有效。CI 使用的 xlings 钉在 `.github/ci.toml` 的 `xlings`；索引抬高下限时，`docs` 任务的检查点名这个键。

**选集、完整集合与 main。** 普通 PR 只跑受改动影响的用例（`pr`）；合入 main 只构建并保存缓存（`main`）。完整集合（`full`）由以下三种
情形启动：改动版本的 PR（发布，草稿除外）、带标签 `ci:full` 的 PR、手动 `gh workflow run ci.yml --ref <分支>`。合入前需要完整集合的
改动（引擎的改动），先打 `ci:full` 标签，后推送：标签在 push 启动运行时读取。结果直接显示在 PR 的检查中，所以不要为同一个 PR 再手动启动
一次。新增或移动一条线时改动 `.github/ci.toml` 与 `ci.yml`，`python3 .github/actions/repo-mirror/repo_mirror.py check` 核对两者。

**镜像中的失败。** PR 上变红的 `mcpp-mirror / <线>` 直接链接到失败的任务。在那次运行中重跑它，然后在主仓库重跑 `mirror-result`，状态随之更新。镜像不可用时，以
`gh workflow run ci.yml --ref <分支> -f mirror=false` 让全部线在主仓库运行。

**没有得到机器的任务。** GitHub 在 15 分钟后取消没有机器接手的任务，多为 ARM64 的 macOS；`ci-again.yml` 在运行结束后重新启动它们，至多三次。
`target-matrix`、`upgrade` 与 `openkal` 不等待 macOS 的构建成功：缺少它时，它们的 macOS 部分失败，其他宿主的部分照常运行。

面的账本（`mcpp emit surface` 的每一项由通过的用例用到或豁免）是全部用例的性质，只由 `full` 的门禁判定；`pr` 的门禁
判定失败与预算，并注明没有判定账本（mtest 0.11.3）。新增命令、选项、清单键或原因标记的 PR 以 `ci:full` 确认它有
通过的用例。

```bash
gh pr edit <pr-number> --add-label ci:full   # 先打标签
git push                                     # 再推送：这次运行跑 full
```

**以 PR 实际 required checks 为准，所有未跳过的 required checks 必须通过。** 如果某个平台失败：
1. 下载日志分析原因
2. 修复后 push 到同一分支，CI 自动重跑
3. 如果是 flaky test，在 PR 中说明

### 6. Review & 合入

维护者 review → 反馈修改 → CI 重跑 → 合入。

合入方式是 **Squash merge**，并明确给出提交的标题与正文（英文，不含署名尾注），GitHub 不从分支的提交拼出它：

```bash
gh pr merge <pr-number> --squash --subject "<标题> (#<pr-number>)" --body-file merge.md
```

## Agent 开发规范

Agent（Claude Code 等）在执行任务时，**同样必须遵守 PR 流程**：

### Agent 必须做的
- 从最新 main 切新分支
- 所有改动通过 PR 提交
- 等 CI 通过后再请求合入
- 合入前先确认 PR 无冲突

### Agent 禁止做的
- 直接 push 到 main（即使有 admin 权限）
- 绕过 CI 检查合入
- 在已合入的分支上继续开发（应切新分支）
- 一个 PR 混入不相关的改动

### Agent 的典型工作流

## Language of commits, pull requests, CHANGELOG entries and release notes

Commit messages (subject and body), squash-merge messages, pull-request titles
and descriptions, CHANGELOG entries and release notes are written in English,
in declarative sentences, with no emoji and no attribution trailers. A release's
notes are its `## [<version>]` section of CHANGELOG.md (release.yml extracts it),
so an English CHANGELOG entry is an English release. Entries before 2026.9.28.3
remain as written. The user-facing documentation keeps both languages
(docs/ and docs/zh/).

```bash
# 1. 从最新 main 切分支
git checkout main && git pull origin main
git checkout -b <type>/<description>

# 2. 实现改动
# ... edit files ...

# 3. 提交并推送
git add <files>
git commit -m "<type>: <description>"
git push -u origin <type>/<description>

# 4. 创建 PR
gh pr create --title "<type>: <description>" --body-file pr.md   # 按模板，见第 4 步

# 5. 等 CI 通过
# 每 60s 检查一次，失败则分析修复
gh run list --branch <branch> --limit 3

# 6. CI 全部通过后，请求用户 review 合入
# 或者用户授权后：
gh pr merge <pr-number> --squash --subject "..." --body-file merge.md
```

## 项目结构

**`modules/` 放会被链进二进制的独立包，`src/` 放还没分出去的骨架，缩小 `src/`
就是方向。** 单位是**子系统**不是文件——一文件一包只会把目录列表写成 N 份清单。

```
modules/                   ← 独立包，各带 mcpp.toml，由 path 引用，依赖显式声明
├── libs/                  ← json + toml：文本格式解析器（vendored 与自写）
├── log/                   ← 分级日志
├── versioning/            ← mcpp.version + mcpp.version_req
├── source-kind/           ← 源文件角色表
├── dyndep/                ← ninja dyndep 发射
├── platform/              ← 平台抽象层（所有平台相关代码）
├── manifest/              ← manifest 模型、TOML/xpkg 解析 + 它们所用的词汇
├── toolchain-model/       ← 工具链「是什么」：triple / model / dialect /
│                            cppfly / fingerprint / linkmodel
└── buildmcpp/             ← build.mcpp 契约：协议、指令表、provision、tool store
src/
├── cli.cppm              ← 命令行入口
├── config.cppm           ← 全局配置
├── build/                ← 构建系统（ninja 后端、prepare/plan/execute）
├── pm/                   ← 包管理子系统
├── toolchain/            ← 工具链「在哪」：探测、registry、gcc/clang/msvc/llvm
├── modgraph/             ← 模块图扫描验证
├── pack/                 ← 打包发布
├── runtime/              ← 运行时契约（binding、ELF 事实）
├── compat/               ← 引擎内部的兼容（`COMPAT(internal:<topic>)`）：每个模块写明读起的版本与
│                            移除的版本；在别处的标注是只减不增的基线
│                            （`.github/tools/compat_internal_baseline.txt`）
└── xlings/               ← xlings 集成
tests/unit/                ← 跨层单测（`mcpp test`）
modules/<x>/tests/         ← 子系统单测（`mcpp test -p <x>`，CI 逐个跑）
tests/e2e/                 ← E2E 测试脚本 (`MCPP=...` + `run_all.sh`)
docs/                     ← 用户文档
.agents/docs/             ← 设计文档
.agents/skills/           ← Agent 技能文档
```

## 路径窄化不变式（走查得到的 path 不得直接 `.string()`）

Windows 上 `std::filesystem::path::string()` 会把 native（宽）名经**进程 ANSI 代码页**
转换，遇到该代码页拼不出的字符就抛 `std::system_error`。**非 Windows 上同一个调用只是
一次拷贝，永不失败**——所以这个隐患在 Linux/macOS 上（包括它们的测试里）完全不可见。

它已经付过两次代价，每次戴着不同的面具：#230 抛出后逃到 `std::terminate`，git-bash
显示为**裸 exit 127**（看起来像"命令找不到"）；#516 逃到 `main()` 的 catch，显示为
`internal: unhandled exception`（看起来像下载器的**解压/编码缺陷**）。#231 加固了三处
调用点，漏掉了同一个 walk 循环里**早一行**执行的第四处。

规则（按用途选，不是三选一的风格问题）：

| 用途 | 写法 |
|---|---|
| 与 ASCII 字面量比较 | **按 `path` 比**，根本不窄化 |
| 需要稳定身份（hash / key / digest） | `p.u8string()` —— 各平台都是 UTF-8，不碰代码页 |
| 需要交给编译器 / ninja / CDB | `mcpp::modgraph::try_narrow(p)`，并处理 `nullopt` |

`try_narrow` 返回 `nullopt` 表示"这个文件没法出现在任何交给工具链的字符串里"。
**跳过它，并且必须报出来**——`mcpp.diag` 的批次不变式对此已有规定：因为前提不满足而
少做事，必须走 `diag::degraded()` 并给出 `impact`。静默丢弃是这类缺陷藏身的地方。

`src/modgraph/` 与 `src/manifest/` 是 leaf 层（全仓没有一条到 `mcpp.ui` / `mcpp.diag`
的 import 边），所以它们**记录**（`note_unnarrowable_path`），由 CLI 层排空上报。

`.github/tools/check_narrow_conversions.sh` 是硬门，但它只扫 `src/modgraph`、
`src/scaffold`——**通过不等于已审计**。确有把握的站点用 `// NARROW-OK: <理由>` 标注，
理由必须写出"为什么这个输入不可能带这种名字"。

**测试只有跑在 Windows CI 上才有意义**，且必须自己检查 `GetACP()`：runner 镜像哪天默认
UTF-8 ACP（65001），这类用例会静默变成永远绿的装饰品。参见
`tests/unit/test_modgraph.cpp` 的 `Scanner.GlobWalkSurvivesNamesTheCodePageCannotSpell`。

## 路径的用途（SPEC-020）

写下一个路径的用法之前，先判定它属于哪一种用途，再用 `mcpp.libs.path_identity` 中对应的函数；规则本身见
[SPEC-020](../../../docs/specs/paths.md)，此处只列判断的步骤。

1. 打开它、交给程序、写进记录：地址，`given(p)`。
2. 作为缓存条目或记录中的键：`key(p)`。
3. 问两个路径是否同一对象、一个对象是否在某目录下：`same`、`within`、`beneath`；问一个**名字**是否在某目录下
   （不问对象）：`mcpplibs::os::fs::within`。
4. 遍历时去环、去重：`object(p)` 作集合的键；内存中以路径为键的映射：`resolved(p)`。
5. 要的是链接指向的文件（soname 链、加载器）：`resolved(p)`。
6. 只为在诊断中给出物理路径：`describe(p)`。

`canonical` 与 `weakly_canonical`（`std::filesystem` 与 mcpplibs.os）只出现在路径模块中：
`.github/tools/check_path_identity.sh` 在其他位置为零，没有基线。clang 驱动的每条命令带上
`driver_self_words(tc)`（`-no-canonical-prefixes`）；新增一处探测时一并加上。

## 注意事项

- C++23 模块项目，修改模块时注意 import 依赖顺序
- 平台相关代码统一放 `modules/platform/`，不在其他模块中直接使用 `#if defined`
- **新增 `modules/` 包要改四处**（包自己的 mcpp.toml、根的
  `[dependencies.mcpp]`、根的 `[workspace] members`、两份 xmake 源文件清单），
  其中三处的遗漏都在**很远的地方**才失败——最坏的一处只在没有 mcpp 的 macOS
  自举机器上。`.github/tools/check_modules_wiring.sh` 守住它，会在 CI 里跑
- **import 要指向类型的提供者，不是它的某个消费者。** 一条为拿 `Toolchain` 而
  `import mcpp.toolchain.detect` 的边（`model` 才是定义处，`detect` 只是转发）
  把整个 build.mcpp 契约压在了包管理器之上。一行 import 就是「能不能成为独立
  模块」的全部距离
- **子系统的单测放 `modules/<x>/tests/`**，跨层的放 `tests/unit/`。前者构建在
  「只有它自己和它声明的依赖」这个配置里——那是根构建从不产生的配置，也是唯一
  能抓到「悄悄依赖了未声明之物」的地方。
  ⚠️ `mcpp test -p <x>` 对没有测试的成员**退 0**
- **用户可见的提示只有一个汇点 `mcpp.diag`**：`warning`、`degraded`、`note`、`notice`
  与收尾的 `closing`/`on_failure`。`mcpp::ui::warning`、`note`、`tip` 只由 `mcpp.diag`
  渲染使用，其他地方直接调用或向 stderr 写 `warning:`/`note:`/`tip:` 都由
  `.github/tools/check_diag_sink.sh` 在 CI 中拒绝。领域即代码：`build-program/reads-outside`
  在机器输出中是 `MCPP_BUILD_PROGRAM_READS_OUTSIDE`
- **策略不是缺省（每次都说）的提示先登记**：`modules/notice` 的 `kKinds` 一行陈述领域、
  策略（`once`：一个工程每个对象只说一次，记在 `target/.mcpp-notices`）与文档位置，调用
  `mcpp::diag::notice(..., subject, ...)`；多个对象合并为一条时用带 `scope` 与对象列表的形式。
  改变这次构建结果的事实（降级、弃用的读法、未知的键）不登记为 `once`
- E2E 测试应声明所需 capability，并使用隔离的 `MCPP_HOME`；需要网络/索引的脚本
  不得被描述为完全离线
- 不确定方向时先在 Issue 讨论再动手
- **永远走 PR 流程，不直接 push main**
