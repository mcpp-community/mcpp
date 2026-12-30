# 09 —— 按场景选命令

**读者：** 已经认识那些名词、现在想找动词的人。

**本章回答的那一个问题：** 手上这件事该用哪条命令 —— 回收磁盘、解释一次
解析、校验一个描述符、诊断环境。

**不在这里：** 每条命令含义上的细节。一个场景点名命令，并链接到拥有它的
那一章。在此之前：[08 —— 测试](08-testing.md)。

命令清单是 `mcpp --help`，每个子命令还带自己的 `--help`（`mcpp help <command>` 与之
同义）；`mcpp --agent-skill-doc` 与 `mcpp <command> --agent-skill-doc` 给出二进制携带的用法
说明（[52](52-driving-mcpp-from-a-program.md)）。本章回答的是另一个
问题：某个情形已经发生时该用哪条命令 —— 构建目录一直在变大、一次解析结果
出乎意料、一个描述符即将发布、一份索引可能已经陈旧。这里收的都是名字本身
没有说出它所属场景的命令。

相关文档：[01 —— 快速开始](01-getting-started.md)（日常构建与测试循环）、
[20 —— 工具链管理](20-toolchains.md)、
[11 —— 发布一个库](11-publishing-a-library.md)、
[50 —— 机器可读输出](50-machine-output.md)。

下面每一段输出，都由本章所对应版本的 mcpp 实际产生。

## 构建产物与中间文件的位置（2026.12.29.1+）

| 路径 | 内容 | 变化的依据 |
|---|---|---|
| `target/<目标>/<profile>/bin/` | 产物：程序与库，以及构建放在它们旁边的文件；工作空间成员的产物在 `bin/<成员>/` | 只随所请求的目标与 profile |
| `target/.build/<键>/` | 引擎自己的：目标文件、模块接口、构建图、记录；每个配置一个目录 | 工具链、选项、feature、版本 |
| `target/dist/` | `mcpp pack` 的结果 | 包 |

```
$ mcpp build --release
    Finished release [optimized] in 1.42s → target/x86_64-linux-gnu/release/bin/hello
```

脚本、调试器配置与 CI 步骤中应写第一个路径：更换编译器、修改选项或升级 mcpp 都不移动它，它总是该目标与该 profile 最近一次
构建的结果。本机构建同样写出目标。文件在构建成功之后放置，失败的构建保留之前的一份；不再由任何目标产生的产物被移除。
`mcpp run` 启动的是同一个程序，机器可读的记录写出这个路径（`productPath`，见 [50](50-machine-output.md)）。为先前版本写的
`target/*/*/bin/hello` 照旧找到它，并且现在每个 profile 只有一个文件，而不是每个曾经构建过的配置各有一个。

`target/.build/` 不是接口：其中的名字与布局可以随任何一次发布改变。编辑器或工具所需要的内容，包括编译数据库，在最近一次构建的
记录中（`target/.last-result.json`）。

需要把产物放到别处的工程，在构建程序中写一行（[30](30-build-mcpp.md)，`place_products`）；Cargo 与 xmake 的目录是插件，即
`mcpp.plugins` 的特性 `layout-cargo` 或 `layout-xmake`。

从先前版本升级后的第一次构建，把目标名字旁边的目录移到 `target/.build/`，并把构建图的每一步执行一次；输入没有变化的单元取自
构建缓存。

## 回收磁盘而不触发重编

有两个存储会增长，增长的原因不同，各由一条命令清空。把两者弄混，代价是一次
全量重编。

| 存储 | 作用域 | 增长时机 | 清空方式 |
|---|---|---|---|
| `target/.build/<key>/`、`target/.build-mcpp/{out,host}/` | 单个工程 | 一个配置指纹变化，开出一个新目录；构建程序的输出与构建程序按配置保存 | `mcpp clean`、`mcpp clean --stale` |
| 构建缓存（`mcpp cache dir`） | 整台机器 | 任何工程编译一个依赖、一个 `std` 模块，或构建一个 host 工具，或编译其构建程序 import 的 `mcpp` 模块 | 构建后回收 `[cache] unused_days` 内未使用的条目；`mcpp cache gc`、`mcpp cache prune`、`mcpp cache clean` |
| 规划的工作目录（`<home>/cache/{build-database,pack-formats,publish-plan}/`） | 整台机器，每个工程一个 | `mcpp emit build-database`、`mcpp pack --list-formats` 或 `mcpp publish` 规划一个工程 | 与构建缓存的条目一同按最后使用时间回收；`mcpp cache clean --all` |

`mcpp clean` 整个删掉 `target/`，以及放到工程别处的产物，下次构建重编一切。`mcpp clean --keep-latest` 对每个目标与
profile 只留最近一次构建使用的配置，删除其余的（2026.12.29.1+）；`[build] reproducibility = "relaxed"` 在每次构建后都这样做
（[04](04-mcpp-toml.md)）。`mcpp clean --stale`
只删已无构建记录使用的指纹目录，在用的配置保留。每个配置目录在 `uses.list` 中
写明它使用的生成源码目录（`.build-mcpp/out/<hash>`）与构建程序组
（`.build-mcpp/host/<group>`）；`--stale` 同时删除保留的配置都未写明的这两类目录
（2026.10.31.3+）。一个配置的新指纹接管其谱系的目录，不另开目录（docs/04 §2.9）；构建或测试成功后，每天至多
一次，`--stale` 以 `[build] keep_days`（config.toml；默认 3 天）为窗口自动执行。在保留的配置中，`--stale` 删除没有构建记录写明、
且该窗口内没有构建使用过的选择计划（`plans/<key>/`，docs/07 §5.5），以及没有计划使用、且该窗口内没有构建使用过的包实例
（`obj/<包>/<摘要>/` 及其 BMI）。计划的 `uses.list` 写明它使用的东西：它的包实例、上述生成源码与构建程序，以及构建缓存的条目；
计划删除后，这些条目不再算作被使用。该文件的时间就是计划最近一次被使用的时间，不经规划而运行构建图的构建会更新它
（2026.12.29.1+；此前计划与其配置同存，实例中只有最后写出构建图的那次规划所用的无论窗口都保留）。被另一个构建持有的配置保持原样。
`mcpp clean --report` 给出每个配置的对象、BMI 与产物、每个包实例与每个计划的大小及距上次使用的天数，
以及 `.build-mcpp` 各区的大小，不删除任何东西：

```
$ mcpp clean --stale --dry-run
   would remove target/.build/0123456789abcdef   0.0 B
✓  Would remove 1 stale directory   0.0 B
```

"在用"指被 `target/.build_cache` 记录 —— 它由 `mcpp build` 写入，由快
路径读取。这个定义带来三个推论：

- 一个没有记录的目录，不会仅因此就被删除。`mcpp test` 走的构建路径不写
  记录，`--no-cache` 构建同样不写。未被记录、但写在 `--older-than` 之内的
  目录会被保留；更旧的会被删，判断出错的代价是重编一个此后无人碰过的配置。
  默认窗口是 `config.toml` 的 `[build] keep_days`（3 天），即构建后清理所用
  的同一个窗口，两者对"新"的定义一致（2026.11）。保留了目录时，摘要给出
  保留的个数与窗口。
- 完全没有记录时，命令拒绝执行，而不是去猜。跑一次 `mcpp build` 就能确立
  什么是当前的。
- `target/` 下不是指纹目录的东西 —— 例如 `mcpp pack` 的 `dist/` —— 从不
  被访问。

`--dry-run` 只列出，不删除。`--stale`、`--dry-run`、`--older-than` 三者
任一都选中这一档：`mcpp clean --older-than 3d` 是一次有范围的请求，不会被
读成一次整删。`--older-than 0` 不保留任何未记录的目录；负的时长被拒绝。

构建缓存是全机共享的，因此工程级命令不得清空它 —— `--stale` 与
`--bmi-cache` 不能同时给出。`mcpp cache list` 列出占用。行没有排序，而像
`0.0 B  (incomplete)` 那样的行，是被中断的构建留下的条目：

```
$ mcpp cache list
key               kind      size  last used  package
8a150ad49d666f94  std   29.6 MiB     6d ago  std gcc@16.1.0 c++23 libstdc++
9234eed9ef786c13  std      0.0 B     2d ago  std  incomplete
```

`mcpp cache gc` 立即进行构建每天进行一次的回收，按 config.toml 的限度（`[cache] unused_days` 与 `max_size`，见
[25](25-home-indices-and-store.md)），或按 `--max-size`、`--older-than` 或两者（2026.12.29.1+；此前必须给出其一）。按大小
回收时，最久未使用的条目先移除。一份 `std` BMI 被机器上每个工程共享，重建它是用大量时间换少量磁盘，因此不按大小回收；
`mcpp cache clean --std` 是显式移除它的做法。`mcpp cache stats` 按种类给出缓存的内容与实际占用，`mcpp cache info <名字或键>`
给出任一种类的一个条目：键的来源、与其他条目共享的部分、何时被回收。`gc` 随后请它构建过的 host 工具中最新的 `okrun` 回收运行器自己的
缓存（`okrun cache gc`）：ok 映像为其他开机准备的副本与快照（openkal-image 0.4，
2026.11.3.1+）。

构建成功后，每三小时至多一次，移除 `[cache] unused_days` 天（config.toml；默认 30，
`0` 关闭）内没有构建使用过的条目，包、host 工具与 `std` 均在其列；随后，缓存占用超过 `[cache] max_size`（默认 50 GiB，
`0` 关闭；2026.12.29.1+）时，移除最久未使用的条目。命中即记为使用。
`path` host 工具或 `path` 依赖的条目记录使用它的每一棵源树，每棵树是条目 `users/` 下的一个文件（2026.11.27.1+）。
源树变化时，写入或命中其新内容条目的构建从同一个包在先前摘要下的条目中撤下该树，并删除记录为空的条目；另一棵树仍在使用的
条目保留（host 工具 2026.10.31.3+，依赖与内容摘要 2026.11.19.1+，使用者记录 2026.11.27.1+）。更早的 mcpp 写下的
`source` 记录读作第一个使用者，不被改写，因此与之共用 home 的旧版本不会删除新条目。检出被删除的源树不会被撤下，它的
条目按最后使用时间回收。构建前，若所写入的文件系统可用空间少于 2 GiB 与"该配置上一次构建写入量的 1.25 倍"中的较大者
（记录在 `<输出目录>/.mcpp-written`），mcpp 给出警告并说明两者（2026.11.8.1+）。`mcpp cache prune`
与 `mcpp cache gc --older-than` 也按年龄收集 `std` 模块条目；`gc --max-size` 只对包与宿主工具做
预算（2026.11.8.1+）。

**存储中的载荷（2026.11.23.1+）。** 构建把其图所指名的 mcpp 包存储中的每个载荷（工具链、其基座与伴随包、它接线的包与工具）
作为一个**根**持有：一个指向该载荷的链接 `registry/data/roots/mcpp/<存储名>@<版本>`，该图的每次构建都更新它，因此它的
时间就是该载荷的最后使用时间。`mcpp toolchain install` 持有它安装的工具链。此前的 home 为它所持有的每个载荷建立一次根。
`mcpp cache gc` 在缓存之后请包提供者回收存储（`xlings self clean`）：没有任何引用的载荷（没有环境、没有环境中的链接、不是
被保留载荷的依赖、没有根）被删除。给出 `--older-than` 时，先释放在这段时间内没有构建使用过的根。被中断的构建在根旁留下的链接
在一小时后释放（2026.12.26.1+）。`--dry-run` 只说明会回收什么，不删除任何东西。

```bash
mcpp cache gc --older-than 60d --dry-run   # 会回收什么：缓存与存储
mcpp cache gc --older-than 60d
```

`mcpp emit build-database`、`mcpp pack --list-formats` 与 `mcpp publish` 对库的版本钉的检查规划工程而不写入工程，
各自在 home 的一个工作目录中进行，每个工程一个：`<home>/cache/build-database/`、`cache/pack-formats/`
与 `cache/publish-plan/`。规划把一次使用记在目录的 `.mcpp-plan` 上，该文件只有一行，即工程根。
`mcpp cache list` 把每个目录列为 `work` 类条目，以命令与该工程命名；构建后的回收、`mcpp cache prune`、
`mcpp cache gc --older-than` 与 `gc --max-size` 按最后使用时间回收它，与回收包条目相同。
`mcpp cache clean --all` 移除缓存的全部条目，包括这些目录以及构建程序的输出、编译单元与打过补丁的变体；
`--deps`、`--std`、`--tools` 各移除一类条目，不触及它们。
早于该记录写出的目录以目录自身的时间计。
移除一个目录，该工程的下一次规划只需重新写出它（mcpp#969）。

## 找到一个包，读一个包

`mcpp search <词>` 列出名字或描述含有该词的包，一行一个——可复制的名字、最新版本、描述——分为两段
*（2026.12.6.1+）*：库，`mcpp add` 写入依赖表、代码导入它；工具与运行时，`mcpp add` 写入 `[xlings.workspace]`
（[23](23-the-project-environment.md)）：

```
$ mcpp search imgui
   Libraries (4)
   mcpplibs.imgui        1.93.0  C++23 module package for Dear ImGui core and GLFW/OpenGL3 backends
   compat.imgui          1.93.0  Dear ImGui immediate-mode GUI library core sources
   mcpplibs.mwrap.imgui  1.93.0  imgui-m upstream-preserving C++23 module wrapper
   ocornut.imgui         1.93.0  Dear ImGui 1.92.8 core and GLFW/OpenGL3 backend modules for mcpp (import imgui.core;)
tip: `mcpp info <name>` shows a package; `mcpp add <name>` adds it
```

每一段中，名字恰为该词的在前，其后是以它开头的、含有它的与描述匹配的。`--all-versions` 加上包发布的全部版本，
跨描述符的 per-OS 表合并；`latest` 这样的别名不是版本。索引过期而不能刷新时，search 读本地的索引并写明它的时间。

`mcpp info <名字>[@<版本>]` 以一张卡片展示一个包：版本与系统、许可证与仓库、索引与 `mcpp add` 的一行；库另有
种类、特性、依赖，载荷在 home 中时还有其源文件声明的模块与说明（2026.12.4.1+；按 home 所持有的分级 2026.12.6.1+）。
缺省不取回任何内容；末行写明 `--fetch` 会补上什么，`--fetch` 只下载这一个包，不含依赖，不构建。工程之内显示的版本
是 `mcpp.lock` 所锁的版本。`mcpp info <名字> --agent-skill-doc` 输出包的作者写给 agent 的用法（[04](04-mcpp-toml.md)
`agent_skill_doc`），home 没有载荷时取回它。

`mcpp add` 在一个名字解析不到时，携带同样的信息。建议里给出该写的命名
空间，以及它背后的版本：

```
  a package with this name exists under another namespace:
    compat.eui-neo (0.5.6, 0.5.5, 0.5.3)
```

这次扫描只在查找已经失败之后进行，结果只进入错误文本与 search 输出。裸名
不会因此跨命名空间解析。

## 为一次调用换一个工具链

`mcpp build`、`mcpp run`、`mcpp test` 与 `mcpp pack` 接受
`--toolchain <spec>`，它为这一次调用选择编译器，不写入任何东西：

```bash
mcpp test --toolchain llvm@23.1.3
mcpp run --toolchain gcc@16.1.0
mcpp pack --toolchain llvm@23.1.3 --pkg-format dir
```

对这一次调用，这个选项取代 `mcpp.toml` 中的 `[toolchain] default`，优先级
与 [20 —— 工具链管理](20-toolchains.md) 给 `MCPP_TOOLCHAIN` 的那一级相同。
每个工具链构建到它自己的输出目录，一次记录下来的构建只为记录它的那个工具链
请求重放。

`--platform <spec>` 与 `--host-platform <spec>` 以同样方式为一次调用选择目标的平台与构建程序的平台
（2026.10.27.1+，[35](35-platforms.md)）；`--platform none` 只以目标的约定构建，
`mcpp self env --target <triple>` 报告一次构建将使用的配置。

## 解释一次解析

`mcpp why` 报告一次构建会解析出什么，并且不构建任何东西：

```
$ mcpp why toolchain
toolchain: gcc 16.1.0 (x86_64-linux-gnu)
  abi(libc)=glibc  cxxstdlib=libstdc++  arch=x86_64  os=linux  triple=x86_64-linux-gnu
  source: pinned · [toolchain]
  reason: [toolchain] in mcpp.toml
```

`mcpp why sources` 报告一次构建用到的每个工具从哪里来（2026.10.1.3+）：工具链、每个载荷，
以及每个插件运行的工具，连同为它查过什么。`mcpp why tool <name>` 与
`mcpp why payload <ns:name>` 收窄到其中一个：

```
$ mcpp why payload cmake
sources:
  payload:xim:cmake  /usr/bin/cmake
      custom · mcpp.toml:22  for mcpp:plugins
      considered: payload xim:cmake@>=3.31 (not installed: overridden)
```

`mcpp why sysroot` 报告目标基座(2026.10.24.1+):陈述了什么、在哪里陈述、在那里测量到什么、产物加载
什么,以及存在时执行宿主的包装前缀:

```
$ mcpp why sysroot
sysroot: path:/work/app/third_party/sysroot
  address=gnu-sysroot  runtime=binding  root=/work/app/third_party/sysroot
  c-abi=glibc 2.31
  loader=/work/app/third_party/sysroot/lib64/ld-linux-x86-64.so.2
  runtime dir /work/app/third_party/sysroot/lib64
  identity=3d9bbfa57f6acda6
  source: custom · mcpp.toml:12
```

`mcpp why deps` 在 `mcpp.lock` 各行之前列出解析出的依赖图（2026.9.14.2+）:
每个包、每条请求书写时用的键与所在的表，以及库的链接形态与其原因。锁文件
不记录的 `path` 依赖同样列出：

```
$ mcpp why deps
dependency graph:
  mcpplibs.app@0.1.0  (root)  path+/work/app
  huxdemo.fw@0.1.0  path+/work/fw
      requested by mcpplibs.app@0.1.0 as 'huxdemo.fw' in [dependencies]
      requested by huxdemo.comp@0.1.0 as 'fw' in [dependencies]
      linked static (default)
      instances: target
      root: /work/fw
```

`root` 是构建所读的包根，打了补丁的依赖为其变体的包根（2026.11.9.1+；docs/05）。`instances` 说明这个包是为目标编译、为构建程序编译，还是两者都有（2026.10.11.1+）。
`mcpp why build-programs` 列出构建程序图：每个程序、它使用的库、编译所依据的身份与其二进制。
`mcpp why compat` 列出每次使用弃用读法的位置与移除它的版本（51 —— 支持的版本）。
`mcpp why features` 列出每个包声明的 feature 与本次构建激活的 feature（2026.11.21.1+；docs/06）。

同一张图记录在 `target/.build/<key>/resolution.json` 的 `graph` 下，
每个包一条，根在最前：`package`（规范身份、命名空间、名字、版本、来源）、
`root`、`requested_by`(`requester`、`key`、`table`)、`manifest_dir`（包根）、`features`
（本次构建激活的 feature）与 `feature_list`（包声明的 feature，2026.11.21.1+），对库还有 `link`
(`form`、`reason`)。

`mcpp why target` 按序列出请求的候选（docs/21），`mcpp why flags [<unit>]` 列出单元命令行的每个参数及给出它的层，
`mcpp why platform` 列出平台定义的行与所服务的身份（docs/35）；后两者与 `features` 不属于不给话题时的报告（2026.11.9.1+）。

话题是 `toolchain`、`runtime`、`deps` 或 `runners`，不给话题时四者全报。
`--target` 与 `--toolchain` 把报告变成对当前目录并不使用的那一对的查询，
一个目标矩阵正是这样逐格提问的。

一个代码可以用 `mcpp explain`（亦即 `mcpp self explain`）展开：`E` 开头的错误码、JSON
诊断的 `MCPP_*` 代码，或拒绝末尾括号中的原因码。应答说明代码的含义与补救；查不到的代码
给出最相近的已有代码（2026.12.4.1+）：

```
$ mcpp explain layer-cycle
layer-cycle: the packages that supply the layers require one another in a circle (...)

Remove one of the requires edges the message names.
```

## 索引新鲜度与离线构建

`mcpp index status` 在不碰网络的前提下，回答本地索引副本是否当前：

```
$ mcpp index status
index     state  refreshed  revision  path
xim       fresh  28s ago    1f4b39d0  /home/user/.mcpp/registry/data/xim-pkgindex
mcpplibs  fresh  28s ago    d4b36d71  /home/user/.mcpp/registry/data/mcpplibs
tip: `mcpp index update` refreshes them
```

`mcpp index update` 刷新它们。一个刚发布几分钟、刷新后仍然找不到的包，
是传播问题而不是命名问题 —— 索引以 artifact 而非 git clone 的形式到达
客户端。

索引可以要求比正在运行的 mcpp 更新的版本（`index.toml` 的 `min_mcpp`）。
这不是本次运行的错误（2026.9.28.1+）。一次刷新若取回这样的索引，会保留先前
的副本，运行以一行结尾：

```
tip: the refreshed package index `mcpplibs` requires a newer mcpp; this run used the previous index. It requires mcpp >= 2026.10.1.1; this is mcpp 2026.9.28.1. Upgrade: mcpp self update
```

没有刷新索引的运行不提及它。因某个包只由这样的索引提供而失败的运行，在使它
停止的消息中给出 E0006。`mcpp self doctor` 列出正在运行的 mcpp 不满足其下限
的每一个索引。更早的版本在读到这样的索引时，把 E0006 的文字作为 `error:`
打印在运行开头，其后成功的运行也是如此。

`--offline`（或 `MCPP_OFFLINE=1`，或 `mcpp.toml`、`config.toml` 中的
`[build] offline = true`）禁止网络，宁可失败也不拉取；home 缺少的载荷在写明了归档目录时
取自归档目录。`mcpp fetch` 预先把构建所需之物装入 home，`mcpp fetch --to <dir>` 把它写入
一个目录，`mcpp fetch --from <dir>` 把该目录装入另一台机器的 home（2026.11.21.1 起；
05 —— 依赖，「离线构建与 mcpp fetch」）。
`--locked` 在解析结果与 `mcpp.lock` 不一致时失败，而不是改写它，这正是 CI
作业需要的形状。`mcpp index pin <name> [<rev>]` 把一个自定义索引的某个
commit 记进 `mcpp.toml`，不写时为正在使用的提交 *（2026.12.22.3 起）*；`mcpp index unpin` 移除它。二者编辑写在一行之内的
`[indices]` 条目；内联表跨多行的条目会被拒绝。

## 下载进度

每一次获取都由同一个渲染器报告（2026.9.28.1+）：

- 工具链或载荷的安装；
- 来自索引的库包；
- `[xlings]` 载荷；
- 索引刷新；
- `git` 依赖的克隆；
- 沙箱首次运行时的工具。

在终端上，每一项是一个原地重绘的进度条。标准错误不是终端时（例如 CI 日志或
重定向），每一项在开始时打印一行（已知时带上大小），结束时打印一行（带上耗时）。
这样的输出不含回车符，也不含擦除序列。`--quiet` 两者都不打印。进度条属于叙述，
叙述写到标准错误（见下文「输出流」）。

当 mcpp 驱动的 xlings 为索引刷新发出进度事件时（xlings 2026.9.28.1+），索引刷新
逐步报告。较旧的 xlings 下，它显示其状态行，然后安静地结束，与以前相同。

## 命令的作答

构建类命令（`build`、`run`、`test`、`pack`、`publish`、`emit`、`fetch`）叙述它的工作，见下一节。其余命令作答（2026.12.31.1+）：
以标记开头的结果、表格、标签与值，以及问题和随之可执行的命令。在终端上：

```
 ⠢⠊ Added mcpplibs.cmdline@0.8.0 to [dependencies]
 ⠕  mcpp info mcpplibs.cmdline --agent-skill-doc   prints its usage
```

- 两块之间恰好一个空行，多于一行的回答前后各一个空行。正在等待的事是输出下方的一行，由下一块取代。
- 一行只在窗口的宽度处折行。放不下的一列在每一行中同样移到下一行；命令与版本不会被折断。
- 标记由点阵画出。区域设置不是 UTF-8 的终端、Linux 控制台与 Windows 的控制台窗口得到 ASCII 形式。
- 管道、文件、CI 日志与 agent 得到同样的数据，形式是纯文本，没有空行，也不折行：`✓` 标记完成，`✗` 标记失败，`▸` 标记当前的一项或下一步的命令；问题与构建中一样写作
  `error:`、`warning:`、`note:` 及其 `help:` 行。程序读取 `--format json`（[50](50-machine-output.md)）。

## 构建输出

一次构建在每个包开始做事时写出它的一行，并用一行状态行陈述构建的进展（2026.9.30.1 起）：

```console
$ mcpp build
   Workspace building member 'xlings'
  build.mcpp mcpplibs.xpkg v0.0.59        ran 0.64s
      Cached compat.ftxui v6.1.9 (73 units)
      Cached mcpplibs.cmdline v0.0.2 (3 units)
   Compiling cancellation v0.1.0 (modules/cancellation)
   Compiling platform v0.1.0 (modules/platform)
   Compiling mcpplibs.xpkg v0.0.59
   Compiling xlings v2026.9.29.1 (.)

    Finished dev [unoptimized + debuginfo] in 1m08s · plan 16.90s · programs 0.98s · build 50.99s
```

- **何时写出**：包的第一个步骤完成时（依赖扫描不计），或它的第一个 `check`、`prepare` 动作开始时，写出该包的行；此后这一行不再改变。
- **Cached**：`Cached` 表示该依赖的单元由全局构建缓存提供，并给出单元数。
- **不写出的包**：本次无事可做的包没有行。
- **项目内的包**：根包、工作区成员、位于项目根之下的 path 依赖，以短名、版本和目录命名。
- **其余的包**：以完整身份命名。
  - 索引包写出命名空间和名字；若由项目声明的其他索引提供，再附 `(index <名字>)`。
  - git 依赖附其引用。
  - 项目外的 path 依赖附其相对目录。
- **来源配色**：在终端上，名字的颜色表示来源。官方索引为青色，其他索引为品红，git 仓库为蓝色，项目自身的包为默认色。
- **构建程序**：构建程序在运行或失败时有一行，并给出耗时。结果被复用的构建程序只在 `--verbose` 下有行。
- **失败**：失败的步骤在失败时即报告：先写 `error: build failed in <包>`，再写它的诊断信息；与此同时 ninja 等待仍在运行的步骤。
- **Finished**：`Finished` 给出配置档和整个命令的耗时，构建有无事可做都一样，并在 ` → ` 之后给出产物的位置：一个产物时为该文件，多个时为其目录与个数（2026.12.29.1+）。命令耗时达到一分钟时，还说明时间的构成；若某一步骤占构建时间的四分之一以上，则给出该步骤：编译步骤给出其源文件（相对于所在包），动作给出其标签。

在终端上，输出下方画一行状态行，并原地更新：

```
   Compiling platform v0.1.0 (modules/platform)
    Building ⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⢾⡷⠀⠰⣿⠆⠄⠄⠄⠄⠄⠄⠄⠄ 612/707 · 0:35 · gpp.gui: CMAKE ElaWidgetTools 6:10
```

- **阶段**：阶段（`Planning`，构建程序阶段为 `Running`，依赖扫描阶段为 `Scanning`，`Building`，失败后为 `Stopping`，`Checking`）与上方的动词对齐。进入 `Stopping` 五秒后，每个仍在运行的步骤连同它的进程写出一次，等待不结束时据此知道该看什么 *(2026.12.20.1 起)*。
- **点阵屏**：阶段之后是由 24 个盲文点字格组成的点阵屏，每次命令随机播放四种动画之一。
  - 吃豆人：位置即进度。
  - 贪吃蛇：每有一个包开始，就吃下一颗该包来源颜色的食物。
  - 横版俄罗斯方块：堆的面积即进度。
  - 离子发射器：离子堆积成进度条。

  动画在 mcpp 工作时缓慢移动，有步骤完成时加快，构建等待时静止。
- **计数与时间**：随后是已完成与计划的步骤数，以及自命令开始的时间。当没有待启动的步骤时，追加 `last N running`。`Building` 的步骤是构建的工作：编译、链接、归档与 action（2026.9.30.2+）。放置全局缓存提供的内容由 `Cached` 行报告，不计入；依赖扫描先行，以 `Scanning` 显示，并有自己的计数；需要等待某个包的 `prepare` 或 `check` action 的扫描随构建一起运行，并计入构建。
- **正在运行的动作**：最后是运行最久的 `check` 或 `prepare` 动作。其余步骤只在完成时由 ninja 报告。
- **绘制方式**：状态行画在标准错误上，在命令开始半秒后才首次绘制；每次更新都以一次写入原地覆盖，不会闪烁。

`MCPP_PROGRESS` 选择点阵屏的内容：

- `random`：默认值；
- 动画名：`chomp`、`snake`、`stack` 或 `ions`；
- `plain`：保留状态行，不显示点阵屏；
- `off`：不绘制实时行，与日志输出相同。

点阵屏需要能绘制盲文点字的终端，即 UTF-8 locale 或 Windows Terminal；否则状态行不含点阵屏。标准错误不是终端（CI 日志、重定向）时，只写出最终的行，并在输出静默一分钟时写出状态行。在终端上设置 `TERM=dumb` 同样选择这种形式。

`--play-game` 在构建期间于点阵屏上玩一个游戏。`build`、`run`、`test` 都接受该选项；`--play-game=NAME` 指定游戏，否则随机选择：

- `snake`：方向键控制方向；
- `stack`：上下键移动方块，左键直接落下，右键或空格旋转，填满的一列会消除；
- `runner`：空格或上键跳跃。

```console
$ mcpp build --play-game=snake
    Building ⠀⠀⠀⢲⠈⠀⠀⠀⠀⠀⠠⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀ 3/7 · 0:12 · snake 4
...
    Finished dev [unoptimized + debuginfo] in 41.20s
      Played snake · best 9
```

- **速度与计数**：游戏以自身的速度运行，旁边的计数陈述构建的进展。
- **按键读取**：按键不回显；Ctrl-C 仍然中断构建。
- **终端模式**：构建结束或被中断时，终端模式会恢复；被强制杀死的进程无法恢复，此时可执行 `stty sane`。
- **使用条件**：游戏要求标准输入和标准错误（点阵屏画在其上）都是终端，且 mcpp 位于该终端的前台（不是后台作业）；否则写出一行说明原因，构建照常进行。

`--verbose` 列出每个包：无事可做的包记为 `Fresh`，做了事的包记为 `Compiled`，并给出其步骤数和耗时跨度。它还给出每个构建程序的编译与运行时间，并按 ninja 的报告打印每个步骤（`[f/t] <命令>` 及其输出）。它作用于命令运行的每一次构建：`build`、`run`、`test` 与 `pack` 相同；构建程序内部的构建只在设置 `MCPP_TOOL_BUILD_VERBOSE` 时打印其步骤。`--quiet` 不输出以上内容。机器输出（`--message-format json`）不变。

## 输出流

每条命令都把**叙述**写到标准错误，把**结果**写到标准输出（mcpp 2026.9.30.2 及更早的版本把叙述写到标准输出）。叙述说明命令正在做什么：以动词开头的状态行、进度条、状态行、`Finished`，以及 `Running` 之后的空行。结果是命令被要求产生的东西：

- `mcpp run` 之下，是程序打印的内容，不含其他任何东西；
- 文档或列表：`mcpp run --list-runners`、`mcpp toolchain list`、`mcpp cache list`、`mcpp search`、`mcpp test --list`、`mcpp emit`；
- 对 `mcpp test` 而言，是报告：每个测试的结论、失败测试的输出、`test result` 行，以及 `--workspace` 时的 `workspace result` 行。

```console
$ mcpp run -q 2>/dev/null > out.txt        # out.txt 逐字节等于程序的输出
$ mcpp build >/dev/null                    # 各步骤与 Finished 仍然显示
$ mcpp build 2>&1 | tee build.log          # 记录各步骤：两个流合到一条管道
```

- **迁移**：`mcpp build | tee build.log` 不再记录各步骤，它们在标准错误上；应写作 `mcpp build 2>&1 | tee build.log`。同时捕获两个流的 CI 日志不受影响。
- **`--quiet`**：抑制叙述。警告、错误和编译器诊断仍照常写到标准错误，`--quiet` 不影响它们。
- **顺序**：在同一条管道上和在终端上，两个流都保持写入的先后顺序。
- **状态行**：在终端上，状态行画在标准错误上。`mcpp build | less`（标准输出是管道）会画出状态行；`mcpp build 2>log`（标准错误是文件）不会。
- **机器输出**：`--message-format json` 与 `--format json` 不变，标准输出只携带文档（见 [50 —— 机器可读输出](50-machine-output.md)）。

### `mcpp run` 的退出状态

`mcpp run` 以程序自身的状态退出，原样透传。规划或构建失败的 `run` 没有启动程序，退出状态为 **101**，这与 `cargo run` 构建失败时的状态相同：

```console
$ mcpp run            # 编译错误
error: build failed in app v0.1.0 (.)
$ echo $?
101
$ mcpp run -- 1       # 返回 1 的程序
$ echo $?
1
```

无法启动的程序保留拒绝时的状态（`127` 找不到，`126` 不可执行，`125` 其他），`mcpp build`、`mcpp test`、`mcpp pack` 的状态不变。程序本身，或者 runner（`--runner`、`[target.<triple>].runner`），自己返回 101 时，读起来与构建失败相同；各区间见 [50 —— 机器可读输出](50-machine-output.md) §6。

### 一次运行的文件（`--file`，2026.11.17.1+）

`--file FROM[=TO]`（可重复）把 FROM（相对 `mcpp run` 启动处的文件或目录）复制到本次运行的工作目录中，名为 TO，省略时取
FROM 的名字；写法与 dirun 的 `--file HOST=GUEST` 相同。给出它时，程序在构建树中的目录 `run/<标识>/` 中运行，程序结束后
该目录被删除，所以 `--` 之后的相对路径指向那里，而不是 `mcpp run` 启动处；`-v` 写出该目录的路径。runner 与程序的运行时
文件一起收到这些文件（`MCPP_RUN_CLOSURE` 的 `run_files`、`MCPP_RUNTIME_FILES`），程序有自己文件系统的 runner 把它们放到
程序旁：

```sh
mcpp run --target x86_64-uefi --file tests/t.bat=TEST.BAT -- /c TEST.BAT
```

给出 `--file` 时，`mcpp` 等待程序结束以删除该目录，而不是被程序替换。

### 程序与终端 *(2026.10.5.1+)*

`mcpp run` 启动的程序拥有终端，与由 shell 直接启动时相同：它读取终端的输入，Ctrl-C、Ctrl-\ 与 Ctrl-Z 送达程序，由程序决定其含义。runner 与具名 runner（`--runner`）同样如此。

- 在 Linux 与 macOS 上，构建完成后 `mcpp` 被程序替换。程序以 shell 启动的进程号运行，`mcpp` 不再留存：`timeout` 或关闭终端直接作用于程序。
- 因信号结束的程序，调用方看到的同样是该信号，与直接运行一致：shell 报告 `128+n`，Python 的 `subprocess` 报告 `-n`。
- 发布的 ok 镜像（openkal bundle）不能被另一个程序替换。此时 `mcpp` 以与自身绑定的方式运行程序，持有终端的前台，并把对 `mcpp` 的结束请求（`timeout` 的 TERM）转交给程序。`mcpp` 按程序的结束方式结束：转交了请求时按该请求结束，否则对因信号结束的程序给出 `128+n`（2026.12.20.2 起；此前为裸的 `n`）。
- 在 Windows 上，程序在同一控制台与同一进程组中运行，`mcpp` 返回其退出码。
- 关于整条命令的提示（`tip:` 行，例如要求更新 mcpp 的索引）在 `Running` 行之前输出，因为程序之后不再有 `mcpp` 的输出。

```console
$ mcpp run -q
> hello
read: hello
> ^C                  # 程序的 SIGINT 处理函数运行
$ echo $?
3                     # 处理函数返回的状态
```

## 发布前校验描述符

`mcpp xpkg parse` 用解析器自己的文法读一个描述符，所以它报告的就是解析时
会看到的：

```
$ mcpp xpkg parse mcpp.plugins.lua
   package           mcpp.plugins   namespace 'mcpp'
   versions linux    0.1.1, 0.1.0, latest
   versions macosx   0.1.1, 0.1.0, latest
   versions windows  0.1.1, 0.1.0, latest
   form              A   no mcpp segment: the build is the source's mcpp.toml
✓  parse OK
```

per-OS 列表分开打印是有意的：一个版本只加进了某一个平台表、在其余表里被
遗漏，在缺它的平台上读起来就是"找不到"，而文件里明明含有这个版本字符串。
`--json` 以同样的事实供脚本使用：

```
$ mcpp xpkg parse mcpp.plugins.lua --json
{"namespace":"mcpp","name":"plugins","versions":{"linux":["0.1.1","0.1.0","latest"],"macosx":["0.1.1","0.1.0","latest"],"windows":["0.1.1","0.1.0","latest"]},"form":"A"}
```

不带选项时按本机读取条目；`--all-os` 读取 `mcpp` 表中每个平台的块，`openkal`、`emscripten`、`ios` 与裸机的块在内
（2026.12.26.1+）。一个块漏写了其平台原先所读的块中的键时予以指明（`xpkg/platform-block`）。

`mcpp emit xpkg` 生成要提交的条目。完整路径见
[11 —— 发布一个库](11-publishing-a-library.md)。

## 环境诊断

`mcpp self doctor` 检查工具链、`std` 模块、registry、缓存健康、最近一次
运行期闭包判定，以及已安装的 GCC 载荷里是否留有构建它的那台机器自己的
fixincludes 冻结头文件，并报告它查到了什么，而不只报告失败的部分。它不改变任何东西：报告的工具链是当前目录下
构建解析出的工具链（包外为配置的默认工具链），附其载荷的打包修订号；构建需要先安装或替换某个包时，doctor 报告
这一点而不去执行。它还报告 mcpp 的包 home 中是否有指向不存在注册的记录（2026.10.17.1+）：

```
$ mcpp self doctor
    Checking toolchain
          ok llvm 23.1.3 (x86_64-unknown-linux-gnu) at ~/.mcpp/registry/data/xpkgs/xim-x-llvm/23.1.3/bin/clang++ (what a build here uses)
          ok payload llvm@23.1.3, packaging revision 1 (current)
    Checking package home
          ok consistent
    Checking cache health
          ok the build cache occupies 2.5 GiB of 50.0 GiB
warning: pre-v1 cache at '/home/user/.mcpp/bmi' occupies 167.5 MiB and is no longer used — `mcpp cache clean --legacy` reclaims it
```

`mcpp self env` 打印路径与已解析的工具链，包括 `--format json`。
`mcpp self config --mirror CN|GLOBAL` 选择下载镜像；新 home 按时区与语言环境的地区得到一个，
`--mirror auto` 重新选择（[25](25-home-indices-and-store.md)）。mcpp 与 xlings 各自
持有这个设置，为其中一个选定，不会为另一个选定。

## 复用另一个 home，以及机器的系统 home

设置 `[xlings] upstream`（[25](25-home-indices-and-store.md) §3）后，安装以链接方式使用上游的 payload，而不是下载。
此前已安装副本的 home 可以把它们换成链接：

```bash
mcpp self store dedupe            # list what an upstream has the same of
mcpp self store dedupe --apply    # replace each by a link, atomically
```

管理员用 `--system` 维护机器的系统 home，只有维护类命令接受它（[25](25-home-indices-and-store.md) §4）：

```bash
sudo mcpp --system self init
sudo mcpp --system toolchain install gcc 16.1.0
sudo mcpp --system index update
```

## `[hooks]` —— 项目构建生命周期命令（实验性）

> **实验性。** Hook 目前**不能**决定一次构建是否成功。每一次 Hook 失败
> 都以 **warning** 报出，`mcpp build` 保留它自己挣来的结果；
> `side_effect = true` 会被报错拒绝，而不是被采纳。这个键留在 schema 里，
> 这样今天写下的 manifest，在该功能转正时不必改动。另有两条限制是永久的，
> 不是临时的：**只有根项目的 Hook 会执行**，而且**只有 `mcpp build`
> 会执行它们**。

Hook 是 `mcpp build` **在一段区间内持有**的命令，事件名就是那段区间：

```toml
[hooks]
build_start = "echo build started"
build_failed = "notify-send 'build failed'"
build_finished = "notify-send 'build finished'"

# Optional; these are the defaults.
timeout_seconds = 10
enabled = true
side_effect = false           # `true` is refused while this is experimental
```

| 键 | 类型 | 默认值 | 它命名的区间 |
|---|---|---:|---|
| `build_start` | 命令 | — | 项目准备完成后开启，命令退出时闭合 |
| `build_finished` | 命令 | — | 构建成功后开启，命令退出时闭合 |
| `build_failed` | 命令 | — | 构建失败后开启，命令退出时闭合 |
| `during_build` | 命令 | — | 构建开始前开启，构建结束后闭合 |
| `timeout_seconds` | 整数，1–86400 | `10` | 单次运行的时限 |
| `enabled` | 布尔 | `true` | 是否启用这张表里的全部命令 |
| `side_effect` | 布尔 | `false` | Hook 失败是否让本次构建失败。**保留键** —— 实验期内只接受 `false` |

前三个区间是**自闭合**的 —— 命令一退出，区间就结束。"同步"在这里不是一种
单独的模式，它就是自闭合区间的样子。`during_build` 是唯一由别的东西闭合的
区间，而那两个只对其中一种形状有意义的键，是从这一点推出来的，不是额外
规定的例外。

一条命令写成字符串，需要选项时写成一张表：

| 表内键 | 适用于 | 含义 |
|---|---|---|
| `cmd` | 所有事件 | 命令本身，必填 |
| `timeout_seconds` | 自闭合事件 | 覆盖这张表的默认值 |
| `loop` | `during_build` | 命令在区间闭合之前退出时重新启动 |

`loop` 写在一个自闭合事件上、`timeout_seconds` 写在 `during_build` 上，
都是**错误**，而不是被忽略的键：自闭合区间随它的命令退出而结束，没有东西
可重启；而 `during_build` 已经由构建本身定界。一个被接受、却什么都不做的
键，读起来就是"这功能坏了"。

命令通过宿主 Shell（`/bin/sh` 或 `cmd.exe`）执行，工作目录是**项目根
目录** —— 不是敲下 `mcpp build` 的那个目录，所以 Hook 里的相对路径，不论
在哪里发起构建都指同一处。一个自闭合命令沿用普通终端的输入、输出。没有
配置的事件直接跳过。

生命周期为：

```text
during_build opens
build_start
    ├─ build succeeds → during_build closes → build_finished
    └─ build fails    → during_build closes → build_failed
```

`during_build` 在终止 Hook **之前**闭合，因此这两条命令从不重叠执行。

`build_failed` 与 `build_finished` 互斥，而且两者都只在 `build_start` 已经
执行之后才可达。项目**准备**阶段就失败的情形 —— manifest 非法、依赖无法
解析、没有可用工具链 —— 一个 Hook 都不触发：构建此时尚未开始，而 Hook
程序本身可能正是准备阶段要装的那个东西。

一个 Hook 命令无法启动、返回非零，或超过时限，都算作一次 Hook 失败。
`during_build` 还多一种：一个开了 `loop` 的命令**起不来** —— 连续五次
在一秒之内以非零状态结束 —— 就不再被重启，并被报出来。（一个很快就成功
结束的命令，正是 `loop` 被要求重复的那件事，不算失败。）以上每一种都以
**warning** 报出，构建保留它自己挣来的结果 ——`[hooks]` 还在实验期，它
没有投票权。一个 Hook 自身的失败不会触发另一个 Hook。

改变这一点的正是 `side_effect = true`，而今天写下它是一个错误：

```text
error: mcpp.toml: error: [hooks].side_effect = true is not available yet:
[hooks] is experimental and cannot decide whether a build succeeded. …
```

是拒绝而不是悄悄降级，因为两种沉默的做法都更糟：采纳它，等于让一个实验性
功能对每一次构建都有否决权；忽略它，则让项目误以为自己的构建被一个通知
程序把着关，而实际上没有。功能转正之后，`true` 的含义将是"一次 Hook 失败
让构建失败" —— 而构建自身失败时，仍会保留它自己的退出码，所以 `mcpp build`
从不会把一次编译错误报成通知程序的问题。

关于 `during_build` 命令，有两件事值得单独知道：

- **它的输出被丢弃**，因为它与构建并发写出，否则会插进某条编译诊断的
  中间。要看它的输出，跑 `mcpp build --verbose`。
- **停止的单位是进程树，不是单个进程。** `player & wait` 让播放器成为
  mcpp 所启动那条命令的孙子进程，只停掉后者，会让音频设备在构建结束后
  仍被占用。mcpp 把命令放进它自己的进程组（Windows 上是 job object）
  并停止整组，构建被 Ctrl-C 打断时也一样。

作用范围，精确地说：

- 只有 `mcpp build` 执行 Hook。`mcpp run`、`mcpp test` 与
  `mcpp build --configure-only` 同样会构建，但有意不执行 Hook。
- Hook 属于**被构建的那个包**。workspace 展开时，就是逐个成员各自的
  `[hooks]`、各自的构建、各自的根目录。**虚拟** workspace 根（只有
  `[workspace]` 没有 `[package]`）不构建任何东西，写在那里的 `[hooks]`
  永不触发。
- 一个依赖的 `[hooks]` **一律跳过**，只有根项目的会执行。mcpp 解析的每
  一份 manifest 都带着这一节，依赖的也带，而没有任何东西去读它 —— 这正是
  "装一个包"不会变成"在我下次构建时跑包作者的 Shell 命令"的原因。这是
  设计本身的性质，不是一个等着被打开的默认值。
- 声明了一个生效的 Hook，就等于让项目放弃空转快路径，因为 `build_start`
  规定要在准备阶段之后执行。对一个已经是最新状态、又带 Hook 的项目，
  `mcpp build` 的代价是一次准备，而不是毫秒级。

`[hooks]` 里、以及某个事件表里不认识的**键**都是 warning（`--strict` 下
为错误），因此为更新版 mcpp 写的 manifest，在这一版仍能加载；不认识的
**值** —— `cmd` 缺失或不是字符串、`timeout_seconds` 不在 1–86400 之间、
一个键写给了错误的区间 —— 是 manifest 错误。

> **Hook 是代码，而 `mcpp.toml` 是仓库的一部分。** 构建一个刚克隆下来的
> 项目，会以执行 `mcpp build` 的那个账户的权限，运行它 `[hooks]` 里写的
> 任何东西。这与 `build.mcpp`([30 —— build.mcpp](30-build-mcpp.md))
> 已经要求的信任是同一份；`[hooks]` 扩大的是它的范围，而不是引入了一份
> 新的信任。

Hook 程序可以作为普通的 xlings 依赖安装。例如，一个音频通知程序可以把
音频文件内置进自己的可执行文件，不必让 mcpp 处理媒体资源：

```toml
[hooks]
build_finished = "mcpp-hooks-audioplayer niulai-mm"
build_failed = "mcpp-hooks-audioplayer niulai-niulai"
side_effect = false

[xlings.workspace]
"xim:mcpp-hooks-audioplayer" = "0.0.1"
```

构建成功或失败播放不同的提示音。`side_effect = false` 被明确写出来，而
不是留给默认值：它是这份 manifest 自己就想要的值 —— 缺一个音频设备不该
让构建失败 —— 所以等这个键有了不止一个可接受的值之后，它仍然会这么写。

## 失败所属的阶段

一次构建要跨过若干阶段，而一条消息会点名失败的那一段。先读出这一点，能省
下打开错误章节的功夫。

| 消息里出现 | 阶段 | 参考章节 |
|---|---|---|
| 一个包名、一个版本，或"没有候选" | 解析 | [05](05-dependencies.md)、[11](11-publishing-a-library.md) |
| 一次下载、一份载荷，或一条版本下界 | 供给 | [20](20-toolchains.md)、[23](23-the-project-environment.md) |
| 一个三元组，或"不支持的目标" | 目标 | [21](21-the-target-triple.md) |
| 一个模块读不到，或没有人提供它 | 模块图 | [30](30-build-mcpp.md) |
| 工程自己某个文件内部的编译或链接错误 | 一段都不是 | 编译器自己的消息 |

最后一行是最有用的一行：当错误是关于代码本身时，mcpp 的任何一段都没有
参与，它的文档不会有帮助。

## 当前边界

- `mcpp why --format json` 对 `toolchain`、`sources`、`tool`、`payload`、`build-programs`、`compat`、`features`、`target`、`flags` 与 `platform` 话题有定义。其余话题报告 `'<topic>' has no machine-readable shape yet` 并以非零退出。
- `mcpp search` 按子串匹配；没有字段选择器，也没有把搜索限定到单个命名
  空间的办法。
- `mcpp clean --stale` 读 `target/.build_cache`，它保存的近期条目数量
  有上限。一个工程如果构建过的（目标， profile）组合数超出这个上限，最旧的
  条目会被挤掉；条目被挤掉的目录随后按未记录处理 —— 在 `--older-than`
  之内保留，超出之后删除。
- `mcpp cache gc --older-than 0` 以 `bad --older-than value '0'
  (expected <N>{s,m,h,d})` 被拒绝,而 `mcpp clean --stale --older-than 0`
  接受同样的值。两个选项共用一个 parser，但这一种取值上不一致。

`mcpp emit xpkg` 写出一个 `mcpp xpkg parse` 不认识的键。对一个自带
`mcpp.toml` 的包，产出的 `mcpp` 段以 `manifest = "mcpp.toml"` 结尾，而
描述符解析器把它报为未知键：

```
error: unknown mcpp-segment key 'manifest' — silently ignored at build time
       by this mcpp version
error: synthesised manifest missing sources (mcpp segment must declare
       `sources = { ... }`)
```

第二个错误由第一个导出：键被忽略，于是没有从它点名的那份 manifest 推导出
任何源。手工补上 `sources = { … }` 只能消掉第二个，消不掉第一个，
`mcpp xpkg parse` 仍然以 1 退出。

`mcpp-index` 里没有任何描述符使用那个键 —— 218 个里 0 个。自带
`mcpp.toml` 的包**整个省略 `mcpp` 字段**，由 mcpp 在版本目录下查找那份
manifest。实测于 2026.9.8.1。
