---
subject: design
status: active
---

# 索引就绪的判定、发布后验证的触发、随文档传播的路径，与 GitCode 镜像的工具

**日期：** 2026-12-07 · **版本：** v3（v2 之上增加 §10：GitCode 镜像由 gtc 改用 gitany；实施任务见 §7） ·
**基线：** mcpp main `db1231e0`（2026.12.7.1 之后，含 #1062） ·
**相关规范：** SPEC-020（路径）、docs/92（发布流程） ·
**相关 issue 与 PR：** mcpp#1063、#1062；gitany#32（已修复） ·
**前序：** [2026-12-07 路径的四种用途、根目录表与工具的地址](2026-12-07-path-uses-roots-and-tool-addresses-design.md)；
[2026-08-04 ci-fresh-install 的两个缺陷](2026-08-04-ci-fresh-install-two-defects.md)。

## 1. 范围

本文回答五个问题。前三个属于同一件事：发布后的验证以“索引已服务该版本”为前提，而这个前提在三处各自检查、
各自选择通道、各自设定等待时间。第四个是 #1063，它给 SPEC-020 补上第五种用途。第五个是发布镜像的工具：
GitCode 一侧的上传与核验，由随仓库分发的 `gtc` 改为 gitany。

| 编号 | 问题 | 所在 |
|---|---|---|
| 1 | “索引已服务某版本”如何判定，判定写在几处 | §3.1、§3.2 |
| 2 | 发布后的验证何时开始，索引迟迟不更新时如何表现 | §3.3、§3.4 |
| 3 | 同一判定还有哪些读者 | §3.5 |
| 4 | 随工程传播的文件（锁文件、SBOM）如何写路径，路径在“根外”时如何处理 | §4 |
| 5 | GitCode 镜像的工具、它在 CI 与本地的用法，以及由此简化的机制 | §10 |

## 2. 事实

### 2.1 发布后验证的守卫

1. `ci-fresh-install` 由 `release` 工作流完成触发（`workflow_run`）。它的 `wait-index` 任务最多轮询 20 分钟，
   通过后才运行安装矩阵；超时则任务取消，矩阵整体跳过。
2. 该任务读取的是 release 资产 `xim-index-latest.json`。索引的发布者记载这份资产已冻结：0.4.54 及以后的客户端读仓库中的
   `xim-index-pointers.json`，旧资产只保留最后一份（2026.12.5.3）。冻结之后，不论索引多快发布，这个等待都不会成功。
3. 2026-12-06 起有三次 release 触发的运行在该任务取消；手动触发的运行不经过该任务，21 个安装任务全部成功。
4. #1062 把轮询改为读指针文件及其指向的 artifact（release 标签 `v<index_version>`）。它修正了通道，等待仍是固定上界。

### 2.2 等待的事件没有上界

1. docs/92 规定的次序是：release → 镜像补齐 → 维护者合入索引 PR → 索引主分支 CI → release-train 发布 artifact 与指针。
   守卫在第一步结束时启动，被等待的事件是第三步，由人合入。
2. 2026.12.7.1 的实测：守卫启动 20:58:32，指针生成 21:10:02（11.5 分钟）；合入是即时的。镜像未补齐、PR 未评审、
   index CI 排队，任何一项都会使这个时间超过 20 分钟。
3. 把上界放大为数小时不可取：并发组 `ci-fresh-install` 串行，长轮询占住组内后续的运行；轮询还隐藏事件实际用了多久
   （测试中的等待按事件而非时间，见 2026-11-20 设计 §5.20）。

### 2.3 同一个判定有三个读者

| 读者 | 现状 |
|---|---|
| `ci-fresh-install` 的 `wait-index` | 20 分钟固定轮询（见 §2.1） |
| `ci-bootstrap` 的 `latest` 任务（main CI） | 不检查；索引未更新时 `xlings install` 报 `not found` 而变红。2026.12.7.1 的 main CI 首次运行如此，指针更新后重跑失败项才通过 |
| docs/92 的清单与 release skill | 手工 `curl` 一个文件，并用 `grep` 读其中的字段 |

此外 `install_released_mcpp.sh` 在消费者一侧重试 20 次，覆盖逐边缘的 CDN 延迟；它回答另一个问题（单个任务内的最后几分钟），
不属于本文范围。判定所读的通道已换过三次：索引的 git 源、旧 release 资产、指针文件。每次换通道，各读者各坏一次。

### 2.4 锁文件的补丁路径（#1063）

1. 这里的“根”是写 `mcpp.lock` 的目录（`state.workRoot`，默认等于工程根；工作区中是工作区根），不是文件系统的根，
   也不是包的根。变体条目的补丁在 `src/build/prepare/records.cpp` 中写作 `<path>#sha256:<hex>`：补丁在这个目录之内时，
   路径相对于它；在其外（`lexically_relative` 的结果以 `..` 开头）时写绝对路径。
2. 清单解析时（`modules/manifest/src/toml.cppm`），相对的补丁路径与**声明它的清单**所在目录相接，成为绝对路径；
   绝对的补丁路径原样保留。声明的文本与“声明方式是相对还是绝对”此后不再保留。任何清单都可以在依赖边上声明补丁，
   包括存储中的依赖包自带的清单：文法不拒绝。
3. 文档与规范没有限制补丁必须在工程根之内。docs/05 写补丁“相对于声明它们的清单命名”；工作区成员写
   `../patches/p1.patch` 是现有用法（`tests/e2e/build/basics.cpp`）。docs/05 写锁“按路径和 SHA-256 命名每个补丁”，
   没有说路径相对于谁，也没有说在根外怎么办：退回绝对路径是实现的选择，规范没有规定。
4. 复现：根目录的包 `parent-lib` 带 `patches/p.patch`，子目录的包 `sub-consumer` 以 `path = "../.."` 依赖它。
   在根目录解析，锁写 `patches/p.patch#sha256:…`；在子目录解析，锁写该补丁的绝对路径。`emit sbom` 把同一字符串
   写入 `pedigree.patches[].diff.url` 与属性 `mcpp:patch`。`records.cpp` 在 2026.12.6.2 与 2026.12.7.1 之间未变，
   复现所用的版本与报告的版本走同一段代码。
5. `--locked` 不读补丁的文本。变体条目名 `+p<摘要>` 由补丁**内容**的摘要给出，路径不参与（`patch.cppm`：一组补丁由两个包
   携带仍是一个变体）。实测：把绝对路径改为 `../../patches/p.patch`，`fetch --locked` 通过；改动补丁内容，它报
   `compat.zlib+p… (not in the lock)`。补丁文本是标签，不是校验输入。
6. 锁中唯一以路径为值的字段是 `patches`；其余字段是索引地址、版本、摘要、目标与工具链的名称。
7. 后果有三。提交的锁在另一台机器上不可移植；SBOM 含用户目录的结构，同一棵树在两台机器上得到两份不同的 SBOM；
   SPEC-020 §2.3 “mcpp 写入的记录必须只含地址”把这个文件与机器本地的记录同等对待，规范与意图不符。

## 3. 决定：索引就绪

### 3.1 就绪是谓词，不是等待

“索引已服务版本 V”是一个可以随时求值的条件。发布后的验证应当在条件为真时开始，而不是在 release 结束后等一段时间。
固定的等待只能对一部分发布成立；谓词加多次触发对所有发布成立，延迟上界是触发的间隔。

### 3.2 一个脚本

新增 `.github/tools/index_serves.py`（Python 标准库），是该判定的唯一实现，三个读者都调用它。

| 项 | 内容 |
|---|---|
| 调用 | `index_serves.py <版本> [--latest] [--grace-hours N]`；版本由调用者给出：`gate` 与 `ci-bootstrap` 都已解析最新 release，不重复解析 |
| 通道 | 客户端读的通道：指针文件 `xim-index-pointers.json` → `indexes.xim` 的 `index_version`、`artifact.name`、`artifact.sha256` → release `v<index_version>` 的 artifact |
| 判定 | artifact 的 sha256 等于指针所记；其中 `pkgs/m/mcpp.lua` 在每个平台表里有 V 的条目；`--latest` 时每个表的 `latest` 引用都是 V |
| 输出 | 标准输出一个 JSON：`version`、`served`、`reason`、`index_version`、`age_hours`、`verdict` |
| 退出码 | `0` served；`1` lagging；`3` overdue；`2` 无法判定 |
| 年龄 | release `v<版本>` 的 `published_at`（`releases/tags/v<版本>`）；有 `GITHUB_TOKEN` 或 `GH_TOKEN` 时带给 api.github.com，其余主机不带 |
| 测试开关 | `--pointers`、`--artifacts`、`--releases` 接受 URL 或路径，夹具离线求值 |

两点取舍。其一，指针的 `format_version` 或字段缺失、配方文本不含 `latest` 引用，一律退出 `2` 并说明原因：格式变化是故障，
不是“还没好”，不能让调用者无限等待（这是 §2.3 中通道三次更换的教训）。其二，sha256 不符归入 lagging：逐边缘的 CDN
可能还在提供旧对象，指针记载的摘要正是用来识别这种情况。

### 3.3 宽限窗口

lagging 与 overdue 的分界是 release 的年龄，不是某个任务愿意等多久。`--grace-hours` 默认 6：

- release 发布不足 6 小时，条件不成立：lagging，调用者不报错，等下次触发；
- 超过 6 小时仍不成立：overdue，调用者失败，并说明原因与处置（索引 PR 未合入，或 release-train 未发布）。

这样，延迟被容忍，但不会无限期不可见。6 小时与触发间隔是仅有的两个常数，各写在一处。

### 3.4 `ci-fresh-install`

1. 触发：`workflow_run`（release 完成）、每小时一次的 `schedule`、`workflow_dispatch`，以及现有的每日 06:00 健康检查。
2. `wait-index` 与 `resolve-version` 合并为 `gate`，几秒内结束，输出 `version`、`run`。矩阵任务 `needs: gate`，
   `if: needs.gate.outputs.run == 'true'`。
3. 决定表：

| 触发 | 裁决 | 动作 |
|---|---|---|
| `workflow_run`、每小时 | served，且该版本无记录 | `run=true`，运行矩阵 |
| | served，已有记录 | 结束；该版本已验证 |
| | lagging | 结束，结论中性；摘要写明下次检查的时间 |
| | overdue、无法判定 | 失败，写明原因与处置 |
| 手动、每日 | 任意 | `run=true`，行为与现在相同；手动触发可给 `mode=auto`，按上表判定，用于验证门本身 |

4. 记录：矩阵之后的 `record` 任务在该版本 tag 指向的提交上写一个提交状态 `ci-fresh-install`（成功或失败，链接到本次运行）。
   它同时是去重的键与发布结果的可见标记。失败的记录同样终止自动触发：失败是需要人看的结果，不由每小时的运行循环重试；
   需要重试时手动触发。
5. 成本：每小时一个约 20 秒的任务；版本已记录后每次只有两次 API 调用。
6. overdue 与无法判定使门失败而不写记录：问题修复之后（索引 PR 合入、release-train 发布），下一次每小时运行自动完成验证，
   不需要人再触发；代价是问题存续期间每小时一个红色的门，这与问题的紧迫程度相称。

### 3.5 `ci-bootstrap` 与发布文档

1. `ci-bootstrap` 的 `latest` 任务已有一步 `cmp` 决定 `run`。在 `run=true` 的分支，对步骤已得到的版本调用 `index_serves.py <版本>`：
   served 照常运行；lagging 令 `run=false` 并写一条通知；overdue 与无法判定失败。main CI 因此不再因索引滞后变红，
   也不再需要手动重跑失败项。滞后期内该版本的同类覆盖由 §3.4 的每小时运行补上（它同样从源码构建 mcpp）。
2. docs/92 的清单项改为运行 `index_serves.py`；“指针更新后手动触发 ci-fresh-install”一步删除，改为核对 `ci-fresh-install`
   提交状态。release skill 的对应条目同步。

### 3.6 否掉的替代

| 替代 | 否掉的原因 |
|---|---|
| 把等待放大到数小时 | 占住串行的并发组；轮询隐藏事件用时；上界仍是任意的 |
| 由索引仓库在发布后向本仓库发 `repository_dispatch` | 索引的令牌属于索引所在的组织，不覆盖本仓库；需要新的跨组织凭据 |
| 取消发布后的触发，只留每日运行 | 反馈延迟最长 24 小时 |
| 继续读旧 release 资产 | 已冻结，永不成功 |
| 读索引的 git 源 | 客户端不读它：2026.8.3.5 实测守卫报告就绪，11 个任务随后全部 `not found` |
| 把记录存为 release 资产或 artifact | release 的清单是不可变的；artifact 有保留期，且不在 release 页可见 |

## 4. 决定：随文档传播的路径

### 4.1 第五种用途

SPEC-020 §1 列出四种用途：地址、保存的键、对象、跟随链接。锁文件与 SBOM 是第五种：**文档路径**，路径写入一个会被提交、
复制或分发的文件，读它的人在另一个目录、往往在另一台机器上。

地址解决“本机上打开它”，文档路径解决“别处的读者能找到它”。两者不可互换：地址写进文档不可移植，相对路径用来打开文件
需要基准目录。SPEC-020 §2.3 改为：mcpp 写入的**机器本地记录**只含地址；写入随工程传播的文档的路径，按新增的 §10。

§10 的原则：**文档路径的可移植性等于其来源的可移植性，不高于它，也不低于它。** 来源是声明这个路径的清单。清单本身可移植
（路径相对于它自己，而它的位置由工程内的相对路径写定），文档路径就可移植；清单本身不可移植（路径是绝对的），文档路径不能
假装可移植。

### 4.2 “根外”的补丁

设 `L` 为写锁的目录。对每个补丁，取声明它的文本 `t` 与声明它的清单所在目录 `D`。`D` 属于用户的工程，当它在存储与
home 的缓存之外：根、工作区成员、经路径依赖可达的清单。`D` 在存储或缓存之内，当它是索引或 git 依赖自带的清单。

| `t` | `D` | 锁中的文本 | 通知 |
|---|---|---|---|
| 相对 | 用户的工程 | `D/t` 相对于 `L` 的词法相对路径，`/` 分隔，可含 `..` | 无 |
| 相对 | 存储或缓存 | 文件名与摘要 | 无 |
| 绝对，补丁在 `L` 之内 | 用户的工程 | 相对于 `L`（现有行为） | `machine-path-in-manifest`，一次 |
| 绝对，补丁在 `L` 之外 | 用户的工程 | 文件名与摘要 | `machine-path-in-manifest`，一次 |
| 绝对 | 存储或缓存 | 文件名与摘要 | 无 |

绝对路径不再出现在锁文件里。相对路径与 `L` 之间没有相对形式（不同卷）时，写文件名与摘要，不另报：根因是清单中的路径依赖
指向另一个卷。

理由：

1. 相对路径可以越过工程根，因为越过的方式由清单自己写定。#1063 中补丁在父包之内、消费者在其子目录；monorepo 中包声明
   `../../patches/x.patch` 指向仓库顶层的共享目录，是同一类。这两种清单换一台机器同样可用，锁没有理由写得比清单更保守。
2. 绝对路径声明在清单里就不可移植：换机器构建会失败，与锁无关。因此通知指向清单（现有的 `machine-path-in-manifest`，
   `Policy::Once`，不改变退出码），不指向锁；用户可以改的是清单。
3. 存储或缓存中的清单随包版本走。补丁的位置由包的版本推出，内容由变体摘要识别；用户无法修改，报告只是噪声。
4. 不用 `diag::degraded`：它每次运行都报，且在 `--strict` 下成为错误，对相对声明的补丁、对用户改不了的情形都过重。

实现：路径模块新增一个纯函数 `document(target, base) → optional<string>`：两个地址的词法相对路径，`/` 分隔，无相对形式时
无值。取舍写在 `records.cpp`：`DepSpec` 增加 `patchesDeclared`（声明的文本，按序）与 `patchesOrigin`（清单所在目录），
由 `toml.cppm` 填入；“在存储或缓存之内”用 `state.storeRoots` 与 home 的缓存目录判定，同一处已有的判定写作
`path_is_under_any`。基准目录取 `state.workRoot`，不取 `state.root`：二者默认相等，工具供应的子构建把前者指向别处。

### 4.3 兼容

1. 无感升级：含绝对补丁路径的旧锁，在下一次解析时因文本变化被重写一次，之后稳定。`--locked` 不比较补丁文本，所以不产生漂移。
2. 新锁由旧版本读取：字段语法仍是 `<路径>#sha256:<十六进制>`，只是路径含 `..` 或只有文件名；`schemaVersion` 仍为 2。
3. 跨平台：分隔符一律 `/`；比较按主机的大小写规则（SPEC-020 §4.3）。
4. 工程内的补丁（现有行为）结果不变。
5. 通知：`machine-path-in-manifest` 是现有标识，只增加一个发出点；docs/25 该节增写一句，说明补丁路径同样适用；表面账本的条目不变，
   需要补一个覆盖补丁的 e2e 用例。

### 4.4 否掉的替代

| 替代 | 否掉的原因 |
|---|---|
| 只在补丁位于根包或路径依赖的根之内时写相对路径（本文 v1） | 按几何位置判定，把独立的包声明的 `../../patches/x.patch` 误判为不可移植；清单可移植，锁却丢了位置并报降级 |
| 相对路径一律写（补丁在同一卷即可） | 锁会为绝对声明的补丁写出 `../../../opt/p.patch` 这样的路径：位置依赖本机，且掩盖清单的问题 |
| 相对于声明补丁的包的根 | 同一补丁在不同消费者的锁里文本相同，但读者无法从文本得知基准是哪个包；工作区成员声明 `../patches/…` 时仍含 `..` |
| 只写摘要 | 丢失补丁来自何处的信息；SBOM 的 `diff.url` 需要一个位置 |
| 保留绝对路径作为后备 | 正是 #1063 的缺陷；后备把不可移植的文本重新放回提交的文件 |
| 令 `--locked` 校验每个补丁的 SHA-256 | 变体摘要已覆盖补丁集合的内容，漂移已能检出；逐个校验是另一个功能，不属于本文 |

参照：Cargo 的路径依赖相对于声明它的清单解析，与本文把补丁路径的基准放在声明它的清单上一致。

## 5. 多角度核对

| 角度 | 结论 |
|---|---|
| 架构 | 判定一处实现，读者三处；文档路径是路径模块的第五个函数，来源判据由 `records.cpp` 持有，规范随之补一节 |
| 稳定性 | 格式变化退出 `2` 并说明，不再静默等待；失败的验证有记录，不循环重试 |
| 简洁 | 删除一个固定轮询与一份手工 `curl`；新增一个脚本、一个函数、`DepSpec` 的两个字段；复用现有的通知与 `path_is_under_any` |
| 用户体验 | main CI 不再因索引滞后变红；发布结果显示在 tag 的提交上；锁文件可提交、可移动；绝对路径声明的补丁得到指向清单的提示 |
| 兼容 | 锁的 schema 与字段语法不变；旧锁一次重写；旧版本读新锁无差别 |
| 跨平台 | 路径文本 `/` 分隔，不同卷走文件名；工作流只用 `gh`、`python3`，三种 runner 一致 |
| 一致 | 与“记录只含地址”的区分写入 SPEC-020；与“测试按事件等待”的原则一致；与现有通知同一机制 |
| 无感升级 | 旧锁、旧版本、旧触发方式均不需要用户操作 |
| 测试覆盖 | §6 |
| 发布镜像 | 一个工具覆盖 GitCode 的上传、读回与核验；退出码与结果用词由工具声明，脚本不再以探测推断；令牌不经命令行；见 §10 |

## 6. 测试

1. `tests/scripts/test_index_serves.py`，夹具离线：served；V 缺失（lagging）；`latest` 仍是旧版本；sha256 不符；
   年龄超过宽限（overdue）；`format_version` 未知、字段缺失、配方无 `latest`（均退出 `2`）；网络不可达（退出 `2`）。
2. 路径模块单元测试：`document` 的矩阵——同级、下级、上级（`..`）、多级 `..`；不同卷无值；带结尾分隔符；`.` 与 `..` 的化简；
   大小写规则。
3. 补丁判据的单元测试（`records.cpp` 的纯函数部分）：§4.2 表的五行各一例，加上不同卷。
4. e2e（C++，`tests/e2e/deps/lock.cpp`）：
   - 报告的布局：锁含 `../../patches/…#sha256:`，`emit sbom` 的输出不含工程的绝对前缀；
   - 把整棵树移到另一个目录后 `fetch --locked` 通过且锁逐字节不变（可移植性的直接证明）；
   - 独立的包声明 `../../patches/x.patch` 指向顶层共享目录，锁含相对路径，无通知；
   - 绝对声明的补丁：锁只含文件名，`machine-path-in-manifest` 出现一次；
   - git 或索引依赖自带的清单声明补丁：锁含文件名，无通知；
   - 含绝对路径的旧锁被重写一次，第二次不变。
   现有的 1001（补丁在工程内）保持通过。
5. 工作流：在 PR 分支上 `gh workflow run ci-fresh-install.yml --ref <分支> -f mode=auto`，对真实索引检验门的决定
   （已服务且无记录 → 运行；已有记录 → 结束）；`ci-bootstrap` 的判定用同一脚本，不另设测试。
6. 表面账本：不新增标志、键、原因标记或通知标识。
7. `tests/scripts/test_mirror_res.py`：以桩 `gh` 与桩 `gitany` 置于 PATH，离线运行 `mirror_res.sh`：计划的形状（裸版本 tag、
   每个资产的文件名与摘要、`after`）、传给 gitany 的参数、轮次（以 3 失败两次后成功为三次调用；2 与 8 不重试）、
   最后的 `--anonymous --verify`、值 `gtc` 的拒绝与提示、无账户时的退出与处置；`test_index_pr.py` 对发布工作流 GitCode 一步的断言随之改写。
8. 真实环境：对已发布的 2026.12.7.1 运行新脚本的 GitCode 一支（所有步骤应为 `unchanged`，不写入任何字节）；
   2026.12.7.2 自身的 GitCode 补齐用同一脚本，是上传路径的首次真实运行。

## 7. 任务与依赖

一个 PR，带版本号 2026.12.7.2（#1063 是已发布版本的缺陷，行为变更需要发布）。

| 编号 | 任务 | 依赖 |
|---|---|---|
| T1 | `index_serves.py` 与 `tests/scripts/test_index_serves.py` | — |
| T2 | `ci-fresh-install.yml`：`gate`、`record`、每小时触发、`mode` 输入；删除 `wait-index` | T1 |
| T3 | `ci-bootstrap.yml` 的 `latest` 任务读裁决 | T1 |
| T4 | 路径模块的 `document` 与单元测试 | — |
| T5 | `DepSpec` 的 `patchesDeclared`、`patchesOrigin`（`dep_spec.cppm`、`toml.cppm`）；`records.cpp` 按 §4.2 取舍；通知的发出点。前置检查：git 依赖的检出目录属于哪个根，是否被 `storeRoots` 或 home 的缓存目录覆盖 | T4 |
| T6 | e2e：`deps/lock.cpp` 的新增用例；补丁路径的单元测试 | T5 |
| T7 | SPEC-020（§1、§2.3、新增 §10、变更记录）；docs/25（含 `machine-path-in-manifest` 一节）、docs/05 中英文；docs/92 中英文与 release skill；CHANGELOG（并入 #1062 的 `[Unreleased]` 条目） | T2–T5 |
| T8 | 版本 2026.12.7.2（`mcpp.toml` 与 `modules/versioning/src/version.cppm`） | T7、T10 |
| T9 | `mirror_res.sh` 的 GitCode 一支改为 gitany；删除 `.github/tools/gtc`；`release.yml` 的 GitCode 一步安装钉住版本的 gitany；`index_pr.py` 的提示；`tests/scripts/test_mirror_res.py` 与 `test_index_pr.py` | — |
| T10 | 文档：docs/92 与 docs/11 中英文、release skill 的 GitCode 各节改写为 gitany；CHANGELOG | T9 |
| T11 | 验证：单元与 e2e；PR 分支上 dispatch `ci-fresh-install` 的 `mode=auto`；对 2026.12.7.1 运行 GitCode 一支；合入并发布后观察首个每小时运行，并以新脚本补齐 2026.12.7.2 的 GitCode | T2–T10 |

## 8. 已确定的决定

| 编号 | 决定 | 理由 |
|---|---|---|
| Q1 | 宽限 6 小时，检查间隔 1 小时 | 本次实测 11.5 分钟，人工流程可达数小时；6 小时覆盖一个工作时段的间隔，间隔 1 小时使索引就绪后最多晚 1 小时验证；成本是每天 24 个约 20 秒的任务；二者各是一个常数 |
| Q2 | 验证结果记为 tag 提交上的提交状态，失败也终止自动触发 | 记录持久、在 tag 的提交上可见、不需要额外存储；读运行历史要把版本放进运行名，而运行名无法引用算出的版本；失败是要人看的结果，循环重试会掩盖它 |
| Q3 | `ci-bootstrap` 的 `latest` 在 lagging 时中性，overdue 才失败 | 未服务的版本无法测试，红灯既掩盖真故障又要人重跑；overdue 仍可见；滞后期的覆盖由每小时运行补上 |
| Q4 | 补丁路径按来源判定（§4.2），取代 v1 按几何位置的规则 | v1 把可移植的清单声明误判为不可移植；来源判据使锁的可移植性等于清单的可移植性，并把警告放在用户能修改的清单上 |
| Q5 | 基准目录取写锁的目录（`workRoot`） | 锁在哪里，相对路径就相对于哪里；`state.root` 在工具供应的子构建中不是写锁的地方 |
| Q6 | 本方案取代 #1062 的轮询逻辑，#1062 保留至本方案落地 | #1062 之前的守卫读已冻结的通道，不可能成功，#1062 的守卫至少读对了通道；回退是 main 上又一次合入，要再走一轮 CI，且把已知必败的守卫放回去；#1062 只改 CI 守卫、发布文档与 CHANGELOG，不影响任何已发布的产物；本方案在下一个发布中替换其轮询，保留的时间很短 |
| Q7 | 仓库内 `gtc` 的使用点全部换为 gitany，不留后备 | 两个工具使失败的组合翻倍；gtc 的假成功正是脚本里探测、批量验证与重传三套代码的来源；gitany 的结果用词与退出码由它声明，读回比对内建 |
| Q8 | GitHub 一支保持现状，只换 GitCode 一支 | GitHub 一支的规则（不删除；`--clobber` 只在探测判定未服务之后）来自实测的 GitHub 故障（幻影资产）；gitany 在这些故障上的行为尚未测量，没有测量就不改一支正常工作的路径 |
| Q9 | release 工作流的 GitCode 一步仍只在手动带 `gitcode` 时运行 | 0.012 MB/s 是 GitHub runner 到 file.gitcode.com 的路径属性，不是工具的属性；gitany 的并行步骤沿用脚本已利用的“限速按连接”，但未在 runner 上测量，默认不改 |

## 9. 未验证与风险

1. 每小时的 `schedule` 在 GitHub 上可能延迟；仓库长期无活动时会被停用。上界因此是“间隔加延迟”，不是精确值。
2. 提交状态需要 `statuses: write`，以 `GITHUB_TOKEN` 写入；尚未在本仓库的工作流中实测。T11 的 `mode=auto` 运行是它的首次实测。
3. `latest` 引用的判定读配方文本中每个平台表的 `["latest"] = { ref = "…" }`；配方格式变化时退出 `2`，不会静默通过。
4. “在存储或缓存之内”的判定依赖 `storeRoots` 与 home 缓存目录覆盖了依赖包的清单所在位置。git 依赖的检出目录是否在其中尚未核对，是 T5 的前置检查；若不在，需要把它加入判定，否则 git 依赖自带的清单会被当作用户的工程。
5. `DepSpec` 增加两个字段，所有构造它的地方（清单解析、覆盖、工作区继承）都要传递；遗漏时 `patchesOrigin` 为空，按“存储或缓存”处理（只写文件名），是保守的方向。
6. 并发组 `ci-fresh-install` 串行，且只保留一个等待中的运行：矩阵运行占用该组时，后到的每小时运行替换更早的等待者，
   包括一次手动触发。后果是手动触发被取消，需要重新触发；每小时的运行本身不丢，因为下一小时再问。
7. overdue 的 6 小时与每小时的间隔是两个常数，写在 `index_serves.py` 与工作流各一处；改动其一不影响另一处的正确性，只改变延迟与噪声。

## 10. 决定：GitCode 镜像改用 gitany

### 10.1 事实

1. 仓库中 `gtc` 的使用点：随仓库分发的 `.github/tools/gtc`（Python 脚本）；`mirror_res.sh` 的 GitCode 一支；`release.yml` 的 GitCode 一步；
   `index_pr.py` 的待办提示；docs/92 与 docs/11 中英文、release skill；`tests/scripts/test_index_pr.py` 对该步骤的断言。
   历史设计记录里的出现是当时的事实，不改。
2. `gtc` 的缺陷见历史记录：退出码两个方向都不可信（预签名 PUT 带 `x-obs-callback`，对象已存而回调失败时报 400；也有失败而报成功）；
   失败输出含明文 `access_token`；无删除；同名资产不可覆盖；令牌在配置文件而非环境变量。`mirror_res.sh` 因此以探测下载 URL 为唯一真源，
   并维护逐个探测、批量等待、三轮重传三套代码，后者只服务于“不信工具的答案”。
3. gitany（2026.12.6.3，2026-12-06 发布）以同一命令面覆盖 GitHub、GitLab、Gitee、GitCode。`mirror --plan` 在一个命令内完成：确保 release 存在、
   上传、读回并比对摘要。上传是“确保”语义：同名同摘要为 `unchanged`，同名不同摘要为冲突（退出 8，不覆盖，除非 `--replace`）。
   读回遇到 CDN 的旧对象时重读至多五次。`--verify` 只读，`--anonymous` 不需要凭据。结果用词（`uploaded`、`unchanged`、`replaced`、`verified`、
   `failed` 等）与退出码（2 用法，3 认证，4 额度，5 远端或超时，6 摘要不符，7 不存在，8 冲突）由工具声明。令牌只经环境变量
   `GITANY_TOKEN_<PLATFORM>`、文件或标准输入，不经命令行与 URL；`--ci` 拒绝会把令牌写入日志的选项。上传改写已签名的 `Content-Type`
   使所有 `.zip` 与 `.txt` 被拒（gitany#32），2026.12.6.1 起修复；2026.12.6.3 起 `create` 之后紧接的上传会重读尚未可见的 release（gitany#39）。
4. 实测：以 2026.12.6.3 对 GitCode 上 2026.12.7.1 的 8 个资产运行 `--anonymous mirror --verify`，8 个摘要全部相符，用时 11 秒，未用任何凭据。
5. 安装：`xlings install xim:gitany@<版本> -y -g -u` 在全新 HOME 中实测可用（xlings 取 `kXlingsVersion`），`gitany` 位于
   `~/.xlings/subos/current/bin`；gitany 以 OpenKal 映像分发，其运行器 `okrun` 是同一次安装的依赖。

### 10.2 决定

| 项 | 内容 |
|---|---|
| 删除 | `.github/tools/gtc`；脚本中 gtc 的上传分支、GitCode 的逐个探测与批量等待、对 gtc 配置文件的检查 |
| GitCode 一支 | 脚本生成计划：一个确保 release 的条目（裸版本 tag），一个带全部资产的条目（`file` 与 `path` 同名，摘要取自下载到本地的字节，`after` 指向前一条）；最多三轮 `gitany mirror --plan`，轮间隔 60 秒；随后 `gitany --anonymous mirror --plan --verify` 作为该主机的完整性闸门 |
| 重试 | 退出 2（计划不合法）与 8（同名不同摘要）不重试：前者是脚本的错，后者要人查明原因，不覆盖既有字节。其余退出重试：gitany 记载 GitCode 在同一次运行的五到九次上传后可能以 401 拒绝，稍后再运行即恢复，完成的步骤为 `unchanged` |
| 凭据 | CI：环境变量 `GITANY_TOKEN_GITCODE`（取自仓库的 `GITCODE_TOKEN` 秘密，秘密名不变）；本地：`MIRROR_GITCODE_ACCOUNT` 指名 gitany 中已配置的账户。两者都没有时脚本在开始前退出 2，写明两种处置 |
| 词汇 | `MIRROR_HOSTS=both\|gh\|gitcode`；`GTC_DST` 改为 `GITCODE_DST`；`MIRROR_LEG_DEADLINE_GTC` 改为 `MIRROR_LEG_DEADLINE_GITCODE`。旧值 `gtc` 报错并指明 `gitcode`，不作别名：别名使两个词在文档里并存 |
| 工作流 | `publish-ecosystem` 的 GitCode 一步先用钉住的 xlings 安装钉住的 gitany（`GITANY_VERSION` 写在该作业的 `env`，一处），再运行脚本；不再 `chmod` 或改 PATH |
| 本地补齐 | 同一个脚本：`MIRROR_GITCODE_ACCOUNT=<账户> MIRROR_HOSTS=gitcode bash .github/tools/mirror_res.sh mcpp <版本>`；逐发布临时编写的辅助脚本不再需要 |

### 10.3 由此简化的机制

1. 脚本中的 GitCode 部分由三套“不信工具”的代码缩为：生成计划、调用、读回。
2. GitCode 一侧的完整性由字节摘要决定，不再由 HTTP 200 决定（200 只说明对象存在）。
3. 令牌不经命令行，失败输出不含令牌；`--ci` 在 CI 中拒绝会泄露令牌的选项。
4. 发布流程里有一个而不是两个 GitCode 工具；发布文档的检查项由“手工取回并比对”变为一个命令的退出码。
5. gitany 的版本是工作流中的一个字符串，由发布流程检查，不再是“与 xlings 保持同步”的分发脚本。

### 10.4 兼容

1. `MIRROR_HOSTS=gtc`、`GTC_DST`、`MIRROR_LEG_DEADLINE_GTC` 移除。调用者是 `release.yml`（同一变更中改写）与维护者的本地命令；旧值得到明确的错误与新值。
2. 仓库秘密名 `GITCODE_TOKEN` 不变，不需要轮换。
3. 已发布版本的镜像不受影响：对它们运行新脚本，已存在且摘要相同的资产为 `unchanged`。

### 10.5 否掉的替代

| 替代 | 否掉的原因 |
|---|---|
| 保留 gtc 作后备 | 失败的组合翻倍；gtc 的假成功是探测代码的来源，保留它就要保留探测 |
| GitHub 一支也交给 gitany | 见 Q8：该支的规则来自 GitHub 的实测故障，gitany 在其上的行为未测 |
| 直接下载 gitany 的 release 资产运行 | 仍需要运行器 `okrun`；xlings 同时装二者，且版本已被钉住并受检查 |
| 工作流默认开启 GitCode 一步 | 见 Q9：路径速率未在 runner 上以 gitany 测量 |
| 增加只读的 `MIRROR_VERIFY` 模式 | 每次运行都以只读核验结束，单独的模式没有第二个调用者；需要只读核验时直接运行 `gitany --anonymous mirror --verify` |

### 10.6 未验证

1. 上传路径（含 `.zip`）在真实 GitCode 上的首次写入是 2026.12.7.2 自身的补齐。此前已验证：读回（对 2026.12.7.1 的 8 个资产，匿名，11 秒，8 个摘要相符）；以及新脚本对 2026.12.7.1 的整支重放（确保 release、8 个资产全部 `unchanged`、匿名读回 8 个摘要相符，57 秒，未写入任何字节）。
2. GitHub runner 经 gitany 上传到 GitCode 的速率未测量；`release.yml` 的 GitCode 一步因此保持手动。
3. `okrun` 在 `ubuntu-latest` 上运行 gitany 已在全新 HOME 中以 xlings 安装路径复现，但没有在 runner 上跑过；该步骤首次在 runner 上运行时，失败只影响手动选择的 GitCode 一步。
