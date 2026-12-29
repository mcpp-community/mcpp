---
subject: engine
status: landed
---

# 产物的固定路径、插件优先与贡献规范：下一版本的方案

**日期：** 2026-12-28 · **状态：** 已实现（mcpp 2026.12.29.1、mcpp.plugins 0.33.0、mtest 0.11.8） · **涉及仓库：** mcpp、mcpp-plugins、mcpplibs.cmdline、mtest（各一个 PR） ·
**规范：** SPEC-004 §9、SPEC-007、SPEC-011、SPEC-012 ·
**来源：** mcpp#1137、#1144、#1151、#1153、#1155、#1156、#1163、#1164

## 1. 摘要

- **产物有一个固定路径。** `target/<目标>/<profile>/bin/<名>`，由目标与 profile 决定，与级别、编译器、指纹和构建次序无关；各系统
  规则相同。带指纹的构建目录成为引擎的内部细节，移到 `target/.build/`。
- **构建分严格、缺省、宽松三级。** 级别只决定接受哪些输入与保留多少内部目录，不影响路径。指纹不能关闭。
- **布局由官方插件提供。** 引擎为此只有一项机制：放置产物。固定路径是它的缺省用法，`layout-*` 插件是另外的用法。
- **插件优先写入规范。** 新能力先进入插件；引擎只接受同时满足三个条件的能力（第 3 节）。
- **文档面向人与 agent 补齐。** `mcpp --agent-skill-doc <词>` 以一个入口回答命令、主题与包；根页只放核心规范与索引。README 把
  “交叉构建与一份二进制”列为核心点。
- **贡献规范。** 外部贡献先在 fork 中以 PR 通过 CI，再提交到主仓库并附上链接；issue 与 PR 各有一份统一的格式。
- **同期修复**：#1151、#1144、#1137、#1155、#1164、盘根的名字、未知的 profile 名、全新安装的持续集成。

## 2. 构建目录与产物

### 2.1 现状

`target/<三元组>/<指纹>/` 是一个配置的目录，中间文件与产物在一起。指纹取自编译器家族、目标、标准库、标准与编译选项；同一配置
随时间沿用同一个目录，升级 mcpp 不产生新目录。三天未被使用的配置由构建自行清理（`keep_days`），`target_budget` 限制总量。

产物的路径因此含有一段无法预知的十六进制文字，`mcpp build` 结束时也不说明产物在何处。调试器的配置、脚本与容器文件只能使用
通配符。#1156 与 #1163 的共同需求即在于此。在一个工程中依次以 `dev`、`release` 与另一个编译器构建之后，
`target/*/*/bin/hello` 匹配多个文件，`cp` 随即失败（实测）。

### 2.2 第一稿被推翻之处

| 第一稿 | 问题 | 现稿 |
|---|---|---|
| `target/latest` 指向最近一次构建 | 含义随上一条命令改变：同一路径先后是 `dev` 与 `release`、`hello` 与 `hello.exe`，不能写入脚本 | 取消；每个目标与 profile 各有固定路径 |
| 指针是指向目录的链接 | 工作空间的两个成员使用不同的 `standard` 时，一次构建使用两个目录（实测），一个链接不能同时指向两者 | 放置文件，不建立目录链接 |
| 宽松一级另有目录规则 `target/<profile>/` | 路径随级别改变，三级之间语义不一致 | 级别不影响路径 |
| 引擎为布局增加三项机制 | 两项可以由同一机制给出，工作空间级的构建程序不必要 | 一项机制：放置产物 |
| 开启布局特性即生效，不需改动引擎 | 引擎只为含有对应源文件的工程生成构建程序（取自源码） | 放宽 `rule_module` 的条件（2.9 节） |

### 2.3 基础模型

| 概念 | 决定因素 | 用途 |
|---|---|---|
| 构建目录 `target/.build/<指纹>/` | 配置的全部内容 | 引擎的内部细节：中间文件、BMI、记录。名称与内容不作承诺 |
| 产物路径 `target/<目标>/<profile>/` | 目标与 profile | 对外的接口：人、脚本、调试器、文档 |
| 放置 | 产物 → 路径 | 两者之间唯一的联系；布局插件使用同一机制 |

```text
target/
├── x86_64-linux-gnu/
│   ├── dev/bin/hello
│   └── release/bin/hello
├── x86_64-windows-gnu/release/bin/hello.exe
├── x86_64-openkal/release/bin/hello.oke
├── dist/                      mcpp pack 的结果
└── .build/                    引擎的内部目录
```

把对外的产物与内部的中间文件分开，与 Cargo 自 1.91 起区分 `target-dir` 与 `build-dir` 的方向相同。

### 2.4 产物路径（D1、D2）

**D1。** 一次构建成功之后，引擎把各配置目录中 `bin/` 的内容放到 `target/<目标>/<profile>/bin/`，相对位置不变。规则如下：

1. **路径是请求的函数。** 编译器、标准库、编译选项与级别都不出现在路径中。文件的内容是该目标与 profile 最近一次成功构建的
   产物。
2. **失败的构建不改变任何产物路径。** 每个文件以改名的方式替换，读者不会看到写了一半的文件。
3. **是真实文件，不是链接。** 以硬链接放置，文件系统不支持时复制；可以直接复制、打包、放入容器镜像。放置 200 个 4.8 MB 的程序用时
   0.1 秒，不占额外空间（实测）。没有变化的构建凭记录跳过这一步。就地改写产物（例如 `strip`）的影响与现在相同，因为它仍是
   同一个文件。
4. **切换配置后内容正确。** 放置时记录来源的配置与文件的身份，不以修改时间判断。先以 gcc、再以 clang 构建，后者没有重新编译时，
   路径中仍换成 clang 的产物。
5. **不留下旧产物。** 改名或删除的目标，其旧文件由该包的下一次构建删除；未参与构建的成员不受影响。自动清理只涉及内部目录，已放置的产物保留到 `mcpp clean`。
6. **工作空间沿用成员的产物目录**：`target/<目标>/<profile>/bin/<成员>/<名>`。成员属于不同配置时互不影响。

`mcpp run`、`mcpp test` 与 `result.json` 中的 `path` 仍使用配置目录中的确切文件，因此两个终端以不同编译器构建时各自运行自己的
产物；`result.json` 增加一个字段给出产物路径，终端输出显示产物路径。

**D2。** `Finished` 一行写明产物：

```text
Finished dev [unoptimized + debuginfo] in 0.64s → target/x86_64-linux-gnu/dev/bin/hello
```

一次构建有多个产物时写明所在的目录与个数。

**兼容。**

| 现有用法 | 结果 |
|---|---|
| `target/*/*/bin/<名>`、`target/<三元组>/*/bin/<名>` | 继续有效，并且每个 profile 只匹配一个文件 |
| `target/*/*/build.ninja`、`resolution.json`、`compile_commands.json` | 不再匹配；由 `target/.last-result.json` 给出确切路径。生态中有 mcpp-plugins 的五处，在同一轮修改 |
| `[build] compile_commands` 所写的数据库 | 不变 |
| 已有的配置目录 | 由现有的接续机制改名到新位置。升级后的第一次构建把图中每一步执行一次：各步骤以引擎所在目录的绝对路径启动引擎（实测，见第 9 节）；输入未变的单元取自构建缓存 |

### 2.5 多平台

路径规则在每个系统上相同，不因是否为本机目标而改变。

| 目标 | 产物 |
|---|---|
| Linux 上构建本机程序 | `target/x86_64-linux-gnu/dev/bin/hello` |
| macOS 上构建本机程序 | `target/aarch64-macos/dev/bin/hello` |
| 任一系统上为 Windows 构建 | `target/x86_64-windows-gnu/release/bin/hello.exe` |
| 任一系统上构建通用镜像 | `target/x86_64-openkal/release/bin/hello.oke` |

- 目录名是目标的规范写法，与 `--target` 相同；文件的后缀由目标平台决定，不由构建所在的系统决定。
- Cargo 对本机目标省略三元组，对交叉目标保留。此处不采用：同一命令加上 `--target <本机>` 后路径会改变。
- 代价是本机路径因机器而异。需要各机器相同的短路径时使用布局插件（`target/debug/hello`），或使用 `mcpp run`。
- 多个系统共用一份检出时，产物路径互不相同。

### 2.6 三级构建（D11）

现在的指纹已经不是“一有改动就新开目录”。在一个工程中逐项改动，目录的变化如下（mcpp 2026.12.27.2，除注明者外为实测）：

| 改动 | 内部目录 |
|---|---|
| `[build]` 的 `defines`、`cxxflags`、`cflags`、`ldflags`，`cfg(...)` 下的 `cxxflags`，环境变量 `CXXFLAGS`，`--static`，`mcpp test` | 原目录中重建 |
| profile 的 `opt`、`debug`、`lto`；`dialect_cxxflags`；`standard` | 新目录 |
| `--release`、换编译器；标准库、`--target`、`sysroot`（取自源码） | 新目录 |

一个键选择三级，`[build] reproducibility`：

| | `"strict"` | `"default"` | `"relaxed"` |
|---|---|---|---|
| 用途 | 发布、审计、持续集成 | 日常开发 | 磁盘紧张、不在配置之间来回切换 |
| 产物路径 | `target/<目标>/<profile>/` | 相同 | 相同 |
| 输入的来源 | 只允许 mcpp 与 xlings 生态，其他来源拒绝 | 生态优先，使用宿主的部分写入报告 | 同缺省 |
| 依赖的版本 | 必须与 `mcpp.lock` 一致 | 按清单解析并更新锁 | 同缺省 |
| 降级与清单警告 | 视为错误 | 报告 | 报告 |
| 产物中的路径 | 去除（`trim_paths`） | 由 profile 决定 | 由 profile 决定 |
| 内部目录的划分 | 完整指纹：编译器的构建、mcpp 的版本、锁、标准库模块、基座的内容，任一不同即为另一个目录 | 配置的谱系，其余在原目录中演进 | 同缺省 |
| 内部目录的保留 | `keep_days`，缺省三天 | `keep_days`，缺省三天 | 每个目标与 profile 只保留本次构建所用的 |
| 改动编译选项之后 | 重新编译 | 重新编译 | 重新编译 |

- **严格一级由已有的开关组成**：`--managed-only`、`--locked`、`--strict` 与 `trim_paths`，新增的只有内部目录的划分与合在一起的
  一个词。`--strict` 单独使用时仍只表示把警告视为错误。不可再分发的 Apple SDK 与 Windows SDK 是仅有的例外，版本与内容写入
  构建记录。同一工程在两个目录中的 release 产物现在已经逐字节相同（实测）；dev 不同，因为调试信息记录了路径，严格一级因此去除路径。
- **宽松一级不忽略编译选项。** 不重新编译会得到与清单不符的程序。xmake 把编译选项记入每个目标文件的依赖信息，Cargo 把
  `RUSTFLAGS` 记入指纹，两者在选项改变后都重新编译。
- **宽松一级不改变划分，只改变保留**，因此与缺省一级产生相同的产物，没有额外的正确性风险。代价是换回另一个编译器或另一组
  profile 取值时重新构建。
- **取值的四层与其他键相同**：`--reproducibility`、环境变量，工程的 `mcpp.toml`，本机的 `config.toml`，引擎的缺省。持续集成以
  命令行选择严格，不改动工程。

**指纹不提供关闭的开关。** 它说明“哪些目标文件可以放在一起”，不是一项优化。`gcc` 与 `clang`、不同标准库的 BMI 与目标文件互不相容；
共用一个目录只能清空重建，或产生错误的程序。

### 2.7 只保留最近的配置（D10）

`mcpp clean --keep-latest` 对整个工程执行一次宽松一级的保留规则：每个目标与 profile 只保留最近一次构建所用的内部目录。正在被另一次
构建使用的目录保留并说明。`mcpp build --reproducibility relaxed` 是同一规则在一次构建中的用法，因此不再为 `mcpp build` 另设
`--keep-latest`。

### 2.8 profile 的名称（D12）

`debug` 现在已经是内建名称，与 `dev` 的设置相同，两者使用同一个目录（实测）。产物路径含有 profile 的名称，因此一个概念只能有一个
规范写法。

**保留 `dev` 为规范名称，`debug` 是它的另一种写法**：`--profile debug` 得到 `target/<目标>/dev/`。工程自己声明了
`[profile.debug]` 时，它是工程的 profile，使用自己的名称。

| 理由 | |
|---|---|
| 含义 | `dev`、`release`、`dist` 说明用途：开发、运行、分发。`debug` 说明一项性质，而该性质已经是键：`[profile.release] debug = true` 是合法且常见的写法 |
| 规则 | 已发布的名称不改名（AGENTS.md §3）。`--dev`、`[profile.dev]`、`default-profile = "dev"` 已在使用 |
| 一致 | Cargo 的 profile 名为 `dev` 而目录名为 `debug`，是历史遗留；此处目录名与 profile 名相同 |

习惯 `debug` 的使用者不受影响：`--profile debug` 继续有效，`layout-cargo` 与 `layout-xmake` 使用原工具的目录名 `debug`。

**未知的 profile 名改为拒绝。** `mcpp build --profile relase` 现在显示 `Finished relase [optimized]` 并以 0 结束（实测）。改为拒绝，
列出可用的名称与最接近的一个。profile 的名称须能在每个系统上用作目录名。

### 2.9 布局插件（D3、D4）

**D4。引擎的一项机制：放置产物。** 构建程序声明一个目录，引擎在构建成功后把该包的产物及其运行时文件放到其中：

```cpp
mcpp::place_products("target/debug");
```

缺省的产物路径由引擎以同一机制给出，因此第 2.4 节的保证（失败不改变、原子替换、切换配置后正确、不留旧文件、硬链接）对插件同样
成立。另有三条规则：

- 两条声明给出同一个文件时拒绝，指明双方；现在后写者静默生效。
- 不覆盖不是由放置产生的文件；路径须在工程之内。
- `mcpp clean` 删除有记录且未被改动的文件，包括 `target/` 之外的。

**D3。** mcpp-plugins 增加第五族 `layout-*`，回答“产物另外放到哪里”。它与 `dist-*` 分开：`dist-*` 面向安装者，由 `mcpp pack` 写入
`target/dist/`；`layout-*` 面向开发者，每次构建生效。模块名为 `mcpp.layout.<风格>`，`layout` 加入 `mcpp.` 之下的保留段。族名为
一个词，与 `rules-*`、`tools-*`、`dist-*`、`deps-*` 一致；不用 `target-layout-*`，因为 `target` 在 mcpp 中指目标平台
（`--target`、`[target.…]`）与构建目标（`[targets.…]`）。

```toml
[build-dependencies]
mcpp.plugins = { version = "…", features = ["layout-cargo"] }   # 或 layout-xmake
```

开启特性即生效，已有 `build.mcpp` 的工程增加一行调用 `mcpp::layout::cargo::apply()`。这需要放宽一条现有规则：引擎只在工程含有规则所
处理的源文件时为它生成构建程序，并且拒绝只写 `rule_module` 而不写 `device_extensions` 的特性（取自源码）。布局不处理任何源文件。
放宽后的规则是：写明处理对象的模块在有对象时以 `compile()` 调用；不写处理对象的模块没有条件，总是以 `apply()` 调用。旧版本的 mcpp
会拒绝这样的清单，因此这一版 mcpp-plugins 以 `[package] mcpp` 写明所需的最低版本，旧版本继续取得之前的插件。

工作空间在 `[workspace.dependencies]` 中写一次版本与特性，各成员以 `mcpp.plugins.workspace = true` 取用
（现有机制，已实测），引擎不为此增加工作空间级的构建程序。

| 特性 | 产物的位置 |
|---|---|
| `layout-cargo` | `target/debug/<名>`、`target/release/<名>`；交叉构建为 `target/<三元组>/debug/<名>` 与 `target/<三元组>/release/<名>` |
| `layout-xmake` | `build/<系统>/<架构>/<模式>/<名>` |

只求基本形态与原工具相近，不求逐项一致。插件不知道级别与内部目录；开启布局之后，产物路径仍然存在，插件只增加它声明的位置。

### 2.10 各方面的核对

| 方面 | 依据 |
|---|---|
| 通用构建引擎 | 引擎内只有“配置、产物、放置”三个概念，不含任何工具的布局风格 |
| 正确性 | 内部目录的划分不变；放置以记录的身份判断，不以修改时间判断 |
| 语义 | 路径由请求决定，不由历史决定；三级、各平台、本机与交叉使用同一条规则 |
| 简洁 | 不增加 `latest`，不增加 `mcpp build` 的选项，不增加工作空间级的构建程序；三项机制合为一项 |
| 复用 | 硬链接与原子替换使用 `mcpp.build.stage`；目录改名使用现有的接续；保留使用现有的清理 |
| 兼容 | 含 `bin/` 的通配符继续有效；已有目录改名接续；`path` 字段的含义不变 |
| 用户与 agent | 文档、skill 与调试器配置写同一个可以预知的路径 |

## 3. 插件优先（D5）

写入 SPEC-007 §0 与 AGENTS.md §2：

> 一项新能力先作为构建插件提供。引擎只在下列三条同时成立时接受它：
> 1. 它需要引擎独有的状态或时机（身份、调度、构建目录、锁、缓存），插件的接口不能给出；
> 2. 每个工程不经声明即受益，且长期稳定；
> 3. 它是通用机制，不含某一工具、某一风格的知识。
>
> 插件缺少接口时，引擎增加的是接口，不是该能力。

按此规则核对本版本：

| 内容 | 归属 | 理由 |
|---|---|---|
| 布局风格 | 插件 | 不满足第 2、3 条 |
| 产物路径与放置机制 | 引擎 | 三条均满足：只有引擎知道构建何时完整结束；每个工程受益；不含布局风格 |
| #1155 缓存 | 引擎 | 缓存是引擎的状态 |
| #1151、#1164 | 引擎 | 扫描与头文件次序的缺陷 |
| #1144 PDB | 引擎 | 内建平台的链接约定 |
| #1137 选择测试程序 | 引擎 | 决定编译哪些程序 |

## 4. 同期内容

- **#1164**：层的头文件由上至下搜索。已实现。
- **盘根的名字**：升级到 mcpplibs.os 0.4.26 与 openkal-platform 0.34.3。mcpp 的 Windows 版使用同样的库；以“工程在另一个盘”与
  “工程在盘根”两个用例核对。
- **#1151**：先拆分模块源文件，再向编译器询问每个单元的导入。`emit build-database` 保留原文件，取两个单元的回答之和。
- **#1144**：有调试信息的 profile 以 `/DEBUG` 链接，程序旁有 `<名>.pdb`；程序中只记录文件名（`/PDBALTPATH`）；release 明确写出
  `/OPT:REF,ICF`；`mcpp pack` 缺省不带 PDB。先测量链接的用时与大小。
- **#1137**：不采用所提议的两个选项。(a) 模式与某个程序的全名相同时只选它；含 `*`、`?` 的模式按全名匹配，与 `--case` 相同。
  (b) `--shard` 在编译之前按程序分配；拆分程序或含有夹具的运行仍在编译之后分配，并说明原因。
- **#1155 / #1153 缓存**：保留内容去重、统计与预算；单个条目的说明并入已有的 `cache info`，不另设 `cache explain`；`[cache] max_size` 缺省 **50 GiB**，可以配置，`0` 为不限。
  收窄之处：按最近使用淘汰，最近三小时使用过的条目不淘汰（以一天为准时，一天的写入超过上限的机器上没有上限：实测 132 GiB，其中 104 GiB 三小时内没有使用）；已有缓存的去重分批进行，不在一次构建中占用数分钟；哈希与大小的解析使用
  已有的实现（`20GB` 与 `20GiB` 各有确定的含义）；不增加压缩；规范增加相应条款。#1155 保持打开，发布后评论说明再关闭。
- **未知的 profile 名**：见 2.8 节。
- **全新安装的持续集成**：“为 openkal 目标打包”一步自 2026.12.26.1 加入后没有通过过，它直接运行打包结果，而机器上没有 `okrun`。
  该步先安装 `xim:okrun`。

## 5. 文档与 skill

### 5.1 现状

| 内容 | `--agent-skill-doc` | docs |
|---|---|---|
| `mcpplibs`、`mcpplibs.mwrap` 与选库次序 | 有 | 有 |
| 模块的写法（接口、`module :private;`） | 有 | 13 |
| 头文件只在一处包含、宏的替代写法 | 没有 | 13 |
| 工程目录（`apps/`、`modules/`、`src/`、`tests/`） | 没有 | 07 只有示例，没有约定 |
| mtest 的标准目录 | 没有 | 在 mtest 仓库 |
| `build.mcpp` 与插件 | 有（build 一页） | 30、31 |
| 交叉构建与通用二进制 | 没有 | 24，位于长章节之后 |

### 5.2 一个入口（D6）

现在每个命令有自己的页，`mcpp --agent-skill-doc pack` 已经可以取得；根页末尾自动附有命令的索引。缺少的是命令以外的内容：
`mcpp --agent-skill-doc openkal` 回答“unknown command”，包的页只能以 `mcpp info <包> --agent-skill-doc` 取得。

**D6。** `mcpp --agent-skill-doc <词>` 依次按命令、主题、包解释这个词：

| 词 | 回答 | 状态 |
|---|---|---|
| `pack`、`build`、`test` … | 该命令的页 | 已有 |
| `project`、`plugins`、`openkal` | 主题页 | 新增 |
| `mcpplibs.mwrap`、`mcpplibs.mtest`、任何包 | 该包作者所写的页，与 `mcpp info` 相同 | 接入；mtest 目前没有页，在 mtest 仓库补上 |

根页保留核心规范，并把索引分为三段：主题、命令、常用的包。根页已有 100 行，达到上限；`build.mcpp` 与插件的段落移到 `plugins`
页。每页不超过一百行，末尾附相关命令与文档链接。

由 `mcpplibs.cmdline` 适配：标志之后的词不是命令时，向页的表与 `subjects` 查询，而不是报告未知命令。这是通用能力，其他使用该库的
程序同样受益；mcpp 只提供主题的内容。

**agent 如何发现与使用**

| 步骤 | 入口 | 状态 |
|---|---|---|
| 1. 知道有说明 | `mcpp --help` 末尾一行；每个命令的帮助中 `Agents:` 一行；仓库的 `mcpp-usage` skill | 已有 |
| | `mcpp new` 生成的 `mcpp.toml` 首行注释：`# For agents: mcpp --agent-skill-doc` | 新增；目前新工程中没有任何线索 |
| | 未知命令的提示：是主题或包时直接给出对应的命令，否则给出最接近的词 | 新增 |
| 2. 按任务选择 | 根页的索引，每行为词与 “Use when …” | 命令已有，加入主题与包 |
| 3. 阅读一页 | `mcpp --agent-skill-doc <词>` | 接入 |
| 4. 继续 | 每页末尾的 `Related` 与文档链接 | 已有，加入主题 |

语义的关联来自每页前置信息中的 `description`（“Use when …”），即通用的 Agent Skill 格式：agent 以任务匹配这句话，而不是猜测
命令名。索引由这些字段生成，不另外维护。页随二进制发布，因此与所用的 mcpp 版本一致，离线也可以读取。

持续集成核对：索引中的每个词都有回答；从根页出发两步之内到达每一页；`Related` 中的每个词都存在；每页不超过一百行；示例实际运行。
发布之前，让一个只有二进制、没有文档的 agent 完成五个任务（新建工程、加入一个库、写测试、交叉构建、打包），记录用错的命令与
多读的页，据此修改索引的措辞。

**主题页的内容**

- **`project`** —— 没有明确要求时的缺省约定：

  ```text
  mcpp.toml          src/        单一程序或库
  apps/<名>/         可执行程序（工作空间成员）
  modules/<名>/      可复用的模块库（工作空间成员）
  tests/unit|e2e|cts|bench/   mtest 的标准目录；目录即种类
  build.mcpp         构建程序，确有需要时才有
  ```

  模块优先，`import std;`；头文件只在一个模块的全局模块片段中包含，其余单元导入该模块；宏改为 `constexpr` 与 `if constexpr`；
  测试使用 `mcpplibs.mtest`。
- **`plugins`** —— `build.mcpp`、官方插件各族、何时写插件、插件优先的原则。
- **`openkal`** —— `--target`、`mcpp toolchain list`；`x86_64-openkal` 的一份镜像在 Linux、macOS、Windows 上运行；`okrun`；
  `mcpp pack` 的目标集合。

**生态的简介**写入根页，说明各类包是什么、何时用哪一类：

| 命名空间 | 内容 | 使用 |
|---|---|---|
| `mcpplibs.*` | 以 C++23 模块编写的原生库：命令行、操作系统、测试等 | `import` |
| `mcpplibs.mwrap` | 约三百个常用 C 与 C++ 库的模块封装，一个包，一个库一个特性：zlib、SQLite、OpenSSL、Boost、Dear ImGui …；大型库（OpenCV、FFmpeg）另有独立的包 | 开启特性后 `import`，名称与上游相同 |
| `compat.*` | 四百多个由上游源码构建的 C 与 C++ 库 | `#include`；没有模块封装时使用 |
| `xim:*` | 工具、运行时与工具链，不是库 | `mcpp add xim:<名>` |

工程目录与 mtest 目录同时写入 docs/13。`mcpp new` 的第一个测试仍为 `tests/test_smoke.cpp`：按 mtest 的约定，直接位于 `tests/`
中的文件就是单元测试。

产物路径写入 docs/01、04、07、09、40 与 `mcpp-build` 页，取代其中的 `target/<triple>/<fingerprint>/bin/`；仍需说明内部目录之处
（SPEC-012 等）改用新的位置。

### 5.3 README 与 openkal（D7）

核心模块表在“engineering quality”与“Human x Agent”之间增加一行，并在下方列表中增加一项：

```text
     + engineering quality              | analogous: CTest, cargo test
     + cross-building, one binary       | analogous: zig cc, Cosmopolitan; built on openkal
     + Human x Agent first-class users  | TUI x agent semantics; built-in --agent-skill-doc
```

> **Cross-building and portable binaries** — `--target` builds for another system from this machine;
> `--target x86_64-openkal` builds one image that runs on Linux, macOS and Windows.

docs 增加一章“一份二进制用于各系统”：构建、运行（`okrun`）、打包、限制，以及与 openkal 规范、openkal-image 文档的链接；它取自
docs/24 的 “One Image For Every System” 一节，24 只保留交叉构建。中英文对应。

## 6. 贡献规范

### 6.1 PR（D8）

1. **先在 fork 中验证。** 在 fork 的 Actions 页启用工作流，把分支以 PR 提交到 fork 自己的 `main`。`ci.yml` 在 fork 中运行同一组
   检查，不需要批准，也不占用主仓库的机器。
2. **通过之后提交到主仓库**，简介的 `Verified` 一节附上 fork 的 PR 与运行的链接。没有分到 macOS 机器的任务写明即可。
3. **主仓库的 CI 仍是合入的依据。** fork 中的结果由贡献者控制，只用于减少往返。
4. 只改文档的 PR 可以不经过第 1 步。维护者在主仓库的分支以标签 `ci:full` 取得同样的检查。

PR 简介以 `.github/pull_request_template.md` 为唯一格式：`Summary`、`Verified`（新增）、`Criteria`、`Intersections`、
`Compatibility`、`Checks before merging`。贡献 skill 现有的另一份格式、“默认使用 Merge commit”与平台代码的旧路径同模板和
AGENTS.md 不一致，改为引用模板并更正。

### 6.2 issue（D9）

主仓库目前没有模板。采用 Markdown 模板而不是表单：`gh issue create --template` 可以直接使用，agent 不必打开网页。

| 模板 | 各节 |
|---|---|
| Bug | Summary · Reproduce（最小工程与命令）· Expected / Actual（完整输出）· Environment（`mcpp --version`、`mcpp self env`）· **What was tried** · **Research** · Direction（可选）· Authorship |
| Feature | Problem · Use cases · **What was tried**（包括以 `build.mcpp` 或插件实现时缺少什么）· **Research**（其他工具的做法与链接）· Proposal（键或命令的完整示例；插件还是引擎，理由）· Compatibility · Authorship |
| Question | 文档的入口；仓库没有启用 Discussions，仍未解答的以空白 issue 提出 |

- **What was tried**：列出做过的操作与结果；Bug 模板预填 `mcpp explain`、`mcpp why`、`mcpp clean`、`--cache off`、另一个工具链。
- **Research**：相关的源码位置、规范条款、上游缺陷、相似的 issue；没有查到也写明查过何处。
- `config.yml` 把包的问题指向 mcpp-index 与 xim-pkgindex，把插件的问题指向 mcpp-plugins。
- 根页 skill 的“When mcpp itself seems wrong”一节改为使用模板。

## 7. 实施与验证

mcpp、mcpp-plugins、mcpplibs.cmdline 与 mtest 各一个 PR。次序：cmdline（D6）→ 引擎（D4、D1、D2，然后 D11、D10、D12）→ 插件（D3，以
mcpp 的分支验证）→ 同期内容 → 文档与规范 → 完整 CI → 发布 mcpp → 发布插件。

| 编号 | 核对 |
|---|---|
| V1 | 三个系统上：失败的构建不改变产物路径；两个编译器交替构建后路径中的文件是后者的；两个构建同时进行时没有写了一半的文件；不支持硬链接的文件系统上复制 |
| V2 | 工作空间中 `standard` 不同的两个成员在同一次构建中各有产物；改名与删除目标后旧文件消失 |
| V3 | 从 2026.12.27.3 升级后的第一次构建接续已有目录，输入未变的单元不重新编译；没有变化的构建的用时不增加 |
| V4 | 两种布局只开启特性、不写 `build.mcpp` 时即生效，在单包与工作空间、本机与交叉中给出预期路径；两条声明冲突、覆盖他人文件、`clean` 各有用例 |
| V5 | 三级的产物路径相同。严格：宿主来源、未锁定的依赖与降级各被拒绝，两台机器的 release 产物相同。宽松：只删除同一目标与 profile 的其他配置，正在使用的保留并说明 |
| V6 | `--profile debug` 与 `dev` 得到同一路径；声明了 `[profile.debug]` 时分开；未知名称被拒绝 |
| V7 | 盘根与跨盘的工程在 Windows 上构建、测试与运行 |
| V8 | 缓存：49 GiB 的现有缓存在预算内不淘汰；第一次整理不延长构建超过约定的上限 |
| V9 | #1151、#1144、#1137 各自的用例在没有改动时失败 |
| V10 | 主题页不超过一百行，示例由持续集成实际运行 |
| V11 | 在一个 fork 中按 D8 走一遍，记录用时与缺少的条件 |

## 8. 已决定与待决定

已决定：三级的键名 `[build] reproducibility = "strict" | "default" | "relaxed"`，缺省不变；布局族名 `layout-*`；fork 验证为必须，只改
文档的 PR 除外；预算缺省 50 GiB；#1155 发布后再关闭。

第二稿所列三项均已确认：产物位于 `target/<目标>/<profile>/`、内部目录位于 `target/.build/`；规范名称保留 `dev`，`debug` 为另一种
写法；`--keep-latest` 只放在 `mcpp clean`。

## 9. 实现中的发现

| 发现 | 处理 |
|---|---|
| 目录链接 `target/latest` 不成立：一次构建可以有两个配置（成员的 `standard` 不同） | 逐个文件放置 |
| “开启特性即生效”与现有规则矛盾：引擎只为含有所处理源文件的工程运行规则模块，并拒绝不写 `device_extensions` 的 `rule_module` | 规则放宽，以 `apply()` 调用（SPEC-007 R9.11） |
| 构建程序的图中，不处理源文件的模块会作用到自身的构建 | 只经 `[build-dependencies]` 的边生效 |
| 严格一级构建的图会被随后的缺省构建直接重放 | 严格一级不写入 `.build_cache` |
| 各步骤的命令含有引擎所在目录的绝对路径 | 升级后的第一次构建把每一步执行一次；单元取自缓存 |
| `mcpp test <程序>` 编译了未选中的多文件程序除首个以外的全部文件 | “包自身的构建”不再含测试程序的源文件；端到端测试的构建由约八分钟降到一分钟 |
| 一个包的镜像取得的 C++ 头文件来自平台的基座，不是图中的运行时 | 盘符的修正须经基座的发布到达（libokrt） |

引擎的一项机制承担了三件事：固定路径、布局插件、构建程序自己的目录；没有为任何一件单独增加机制。
