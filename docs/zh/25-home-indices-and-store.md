# 25 —— home、索引与 store

**读者：** 决定 mcpp 把安装内容放在哪里的人：已有 `~/.xlings` 的开发者、多人共用机器的管理员、Luban 系统。

**本章回答的那一个问题：** mcpp home 中有什么，各部分归哪个程序所有，一个 home 如何复用另一个 home 已有的包。

**不在这里：** 选择工具链见 [20 —— 工具链管理](20-toolchains.md)；项目自己的构建环境见
[23 —— 项目环境](23-the-project-environment.md)。

mcpp 经由其包提供者 xlings 安装工具链与包。payload（一个包的一个已安装版本）只由提供者写入，此后不再被修改：mcpp
不修补、不标记、不复制它。构建需要而 payload 中没有的东西（加载器、运行路径、sysroot）由构建自己的命令行给出。

## 1. 布局

```
~/.mcpp/                    (MCPP_HOME)
  config.toml
  indices/<name>/           mcpp 所服务的每个索引的数据（mcpplibs、[index.repos.<name>]）
  xpkgs/                    这些索引所服务的 payload
  registry/                 内置提供者的 home：其索引（xim）、运行环境、store 与入口（okrun）
    data/xpkgs/             工具链与工具；条目可以是指向上游 payload 的链接
  scope/                    mcpp 在复用的 xlings home 中的作用域（§5）：xlings.toml 与其状态
  build-cache/  cache/  provisioned/ …

<project>/.mcpp/
  .gitignore                `*`：目录忽略自身（2026.11.8.1+）
  compiler-runs/<hash>/     构建所生成源文件的锁
  indices/<name>/           项目自己的 [indices] 的数据
  xpkgs/                    它们所服务的 payload
```

多个进程共用一个 home。写入 provider 状态一次只由一个进程进行（2026.11.10.1+）：进程在安装包、增删索引
仓库或改变运行时之前取得状态次序，为该包自己的依赖继续持有；等待过次序的进程先重新查找该包，所以两个
构建同时需要的包只安装一次。没有内容需要安装的构建不取次序，也不等待其他命令的安装（2026.12.24.1+）。次序是状态真实目录（`registry/subos`，解析全部链接；2026.11.13.1+）中的锁
`.mcpp-state.lock`，因此经链接到达同一状态的各个 home 取同一个次序。2026.11.13.1 之前的版本取
`registry/.install.lock`，且只用于安装。

`<project>/.mcpp/` 是本机关于该项目的状态，不是项目的源文件。mcpp 在创建或使用它时写入只含一行 `*` 的
`.gitignore`，所以即使项目自己的忽略文件没有列出它，版本控制也会忽略它。

归属按索引划分。mcpp 所服务的索引，其数据与 payload 在 mcpp 的 home 中；提供者自己的索引（`xim` 及其附带的索引）留在
`registry/` 下。本地路径索引（`path = "…"`）在原处读取。
相对的 `path` 相对于写下它的清单（`[workspace.indices]` 中的相对于工作空间根目录）。宿主工具读取其
自身包的清单所声明的索引；改动后的 `path` 在下一次构建即生效 *（2026.12.26.1+；此前，宿主工具找不到
只有这类索引持有的依赖，改动后的 `path` 仍沿用首次构建的目录）*。

工程的 `[indices] <命名空间> = { url = "…" }` 指向一个仓库，位置由 `rev`、`tag` 或 `branch` 给出，都没有时为远端的
缺省分支：

```toml
[indices]
acme = { url = "https://git.example.org/acme/index.git", rev = "1a2b3c4" }
```

mcpp 在该引用处把它检出到 `<project>/.mcpp/indices/<命名空间>` *（2026.12.22.3 起；此前读取仓库的最新提交）*，
副本中写明它来自哪个地址与引用。第一次需要它的构建获取它，修改该项或移除副本之后的构建也重新获取。构建不更新已有的
副本：更新由 `mcpp index update` 进行，只作用于没有 `rev` 与 `tag` 的项；`mcpp index pin <name>` 把正在使用的提交写入
该项。离线或 `auto_refresh = false` 时，与声明的地址和引用一致的副本继续使用，不一致的被拒绝。机器上不需要 `git`
（[05](05-dependencies.md#git-仓库的读取-202612241-起)）。

工程的 `[indices] <命名空间> = { path = "…" }` 以该目录提供整个命名空间，不再为它读取已发布的索引。
写 `overlay = true` 时 *（2026.12.20.1 起）*，该目录只提供它所含的包，命名空间的其余部分仍从没有这一项时的来源取得，
因此一个仓库可以在索引发布某个描述符之前先在本地放置它。两处都提供的包被拒绝，并点名该覆盖索引：覆盖索引
增加包，不替换包。`[workspace.indices]` 接受同一个键。`overlay` 属于 `path` 索引，与 `url` 同写时被拒绝。
索引条目没有的键会被报告。更早的 mcpp 不读 `overlay`，只以该目录提供整个命名空间；依赖它的清单在
`[package] mcpp` 中写明下限。

工程自己的索引中的包经工程的环境安装，它运行时需要的包（描述符的 `deps.runtime`）也装在那里。该环境的库视图
排在机器的之后，进入链接写出与链接后校验读取的运行期搜索路径 *（2026.12.20.1 起）*；此前装在那里的库被报告为
不可达，程序运行时也找不到它。

早期 mcpp 建立的 home 继续可用。其索引数据在第一次运行时移动到 `indices/<name>`，只移动一次；已安装在
`registry/data/xpkgs` 下的 payload 留在原处且仍能找到，基于它们构建的产物继续可以运行。早期 mcpp 写进 payload
的标记（`.mcpp_ok`、`.mcpp-fixup.json`）不再被读取。

### 选择 home（2026.10.19.1+）

在首次初始化前指定目录：

```powershell
mcpp self init --home D:\mcpp
```

选择会跨进程保留，不需要设置环境变量。原始 home 按 `MCPP_HOME`、自包含安装根目录、
用户目录下 `.mcpp` 的顺序选择。其 `home.toml` 指向实际使用的 home，mcpp 只读取一次。
默认情况下原始目录与实际目录相同，目标目录中的 locator 不参与解析。`MCPP_HOME` 不会被改写。

已有初始化后的 home 时，需要显式切换：

```powershell
mcpp self init --force --home E:\mcpp
```

该操作保存新默认位置并初始化，旧目录和目标目录已有数据均保留。
`mcpp self config` 和 `mcpp self doctor` 在相关场景报告原始目录、实际目录与前一目录。
前一目录是报告信息，不代表迁移或自动清理。原始目录与目标目录互相嵌套时拒绝操作。
重新选择原始目录会删除其 locator。

Windows 首次显式 `self init` 时，若 D 是可写的本地固定磁盘，且 stdin/stderr 均为终端，
可以提供 `D:\mcpp` 与用户 `.mcpp` 两项选择。已有 `D:\mcpp` 为文件或重解析点时不推荐；
仍可用显式 `--home` 指定路径。Enter 选择 D；仅接受 `1`、`2` 与空行，
其他输入退出并提示使用 `--home`。Linux、macOS、非交互运行，以及已有环境变量、
自包含安装或已保存选择的场景均无菜单。

不带 `--home` 的 `self init --force` 保留原有 registry/cache 重置语义；
重定向场景会先标明实际目标。`--system self init --home` 被拒绝。
完整选择与持久化规则见 [SPEC-010](../specs/home-initialization.md)。

**路径保持给定的拼写（home 自 2026.11.27.1，全部路径自 2026.12.7.1）。** 经符号链接、目录联接、`subst` 盘或
AppContainer 的盘符给出的 home、工程、`path` 依赖、工具链目录，以及系统报告的目录（临时目录、运行时目录），都按这个
名字使用：mcpp 把路径绝对化并做词法归一，在它之下打开文件、启动程序，因此 `mcpp self env` 与交给工具的每个路径显示的
都是用户给出的目录。两个路径是不是同一个对象——从上游借用的 home、位于 home 之内的工程、同一 `path` 依赖的两处声明——
先跟随链接比较，再比较对象标识；系统读出标识时不经其他拼写打开任何上级目录。标识读不出时，问题按拼写判定，构建以
降级报告并指名这个问题。以路径为输入的键（缓存条目的使用者、计划的工作目录）用拼写：同一棵树的两种拼写得到两个键，
多一个条目，不产生错误结果。经盘符别名授予目录、而不能打开其上级目录的进程，与其他进程一样构建。规则见
[SPEC-020](../specs/paths.md)；CI 中的一项检查把解析物理拼写的调用限制在只为诊断打印它的那一个模块之内。

### 初始化与网络诊断（2026.10.19.1+）

`self env`、`self config`、`self doctor` 和 `toolchain list` 读取本地状态，不安装工具。
`self config --mirror CN|GLOBAL|auto` 仅更新本地配置，因此网络故障时仍可使用。

内置 registry 在某个操作第一次需要它时建立，读取配置从不建立它：建立时会获取索引。在此之前，mcpp 陈述的索引、
镜像与上游记在它的记录 `registry/.mcpp-registry.json` 里，registry 按这些建立，因此它的第一次下载走选定的镜像。
离线运行不建立 registry。保存它们的文件失去其中某一项时（机器停止时留下的空文件，或其中的笔误），下一个操作按记录重新陈述，
离线时也是；软件包保留，原来的文件留在旁边 *（2026.12.24.1+）*。

镜像是下载首先取自的区域：`CN`（GitCode）或 `GLOBAL`（GitHub），两者互为回退。它在建立 home 时选定一次
*（2026.12.4.1+）*：时区（时区为 UTC 或未知时取语言环境的地区）属于中国大陆时为 `CN`，否则为 `GLOBAL`；首次网络检查
保留这一选择，除非它的区域不可达而另一区域可达。`self config --mirror CN|GLOBAL` 写明它；`--mirror auto` 重新选择。
写着 `auto` 的 home 被改写为选定的值一次。`self config` 与 `self doctor` 显示镜像及其依据；没有网络问题的运行不提及它。

新 home 的网络检查为一行：`Network  4/4 reachable`；所检查的每个来源在 `--verbose` 下列出。网络问题只说一次，
附 `help: check the network or proxy, or choose a mirror: mcpp self config --mirror <CN|GLOBAL> (now GLOBAL)`
（复用本机 xlings 的 home 中为 `xlings config --mirror`，§5），
运行以一行 `tip:` 结束；它从不中断下载。网络问题包括：检查未能到达的来源与中止的下载（`MCPP_NETWORK_UNREACHABLE`），
30 秒内低于 100 KB/s 的下载（`MCPP_NETWORK_SLOW`），以及因网络而失败的安装。

`mcpp self config` 显示 home 给一次运行的配置 *（2026.12.4.1+）*：`config.toml`、镜像及其依据、每个索引、保留期的键，
以及这些键选定的提供者——它的版本与协议、是否为 mcpp 自带的那一个、它的 home、上游与归档目录，以及它自己的记录的路径。
记录的内容（提供者的安装状态）不显示。这些行是命令的结果，写到标准输出；`--format json` 把它们写成 `mcpp.config`
（[50](50-machine-output.md) §8）。

安装过程分别跟踪每个活动下载的字节进度与来源切换，等待下载槽位的时间不消耗该预算。
其他文件取得进度不会延长停滞文件的预算。
从 2026.11.7.1 起，下载停滞诊断会标明文件、停滞时长与来源尝试次数；provider 准备阶段与进程超时单独报告。
镜像选择使用 `mcpp self config --mirror auto`、`CN` 或 `GLOBAL`。

### 宿主输入（2026.11.21.1+）

构建的工具链、基础层与引导工具取自 store，只在有陈述时取自机器：

| 输入 | 开启 |
|---|---|
| 机器的工具链 | `[toolchain] default = { path = … }`、`msvc@system` |
| 机器的 C 库 | `sysroot = "glibc@system"` |
| 机器的库 | `[build] allow_host_libs = true`、`MCPP_ALLOW_HOST_LIBS` |
| 依赖的工具 | `[xlings.overrides]`、`MCPP_XLINGS_OVERRIDE_<NS>_<NAME>` |
| 引导工具 | `[build] allow_host_tools = ["ninja", "patchelf"]` |

`allow_host_tools` 取 `MCPP_ALLOW_HOST_TOOLS`（逗号分隔，`none` 为不取），否则取工程的 `[build]`，否则取 `config.toml` 的 `[build]`。
它指名的工具在 `PATH` 中找到时取自 `PATH`，否则取自 store。patchelf 只在 mcpp 打包时由 mcpp 运行，构建不要求它存在。

mcpp 把 ninja 作为库链接，在自身进程内执行构建图 *（2026.12.24.1 起）*。写出 `"ninja"` 时改由机器的程序执行。两者写同样的日志，
同一个构建目录可以交替使用。store 中的 ninja 是构建程序得知的那一个（`mcpp::ninja_program()`，30）。

每个输入在一个工程中提示一次，其路径或版本改变时再提示一次：

```
note: ninja (bootstrap) is this machine's (1.11.1 /usr/bin/ninja), not the store's
  help: another machine may build differently; docs/25, "Host inputs"
```

输入由 `mcpp.toml` 陈述时，提示另说明这一陈述只在这类机器上成立，机器的输入应写在 `config.toml` 中。

### 归档目录（2026.11.21.1+）

归档目录保存安装载荷所用的归档，按 sha256 查找，与文件名无关：`mcpp fetch --to`
写出的目录，共享卷上的镜像。

```toml
# ~/.mcpp/config.toml
[xlings]
archives = ["/srv/mcpp-archives"]
```

该列表取自 `MCPP_ARCHIVES`（分隔方式与 `PATH` 相同），否则取工程的
`[xlings] archives`（相对于 `mcpp.toml`），否则取 `config.toml` 的（相对于它），
并传给 xlings；xlings 依次询问下载缓存、这些目录、网络。离线时（`--offline`、
`[build] offline`）不询问网络：home 缺少的载荷从缓存或目录安装，所有来源都没有的
被拒绝（`artifact-unavailable-offline`，05 —— 依赖，「离线构建与 mcpp fetch」）。
`mcpp.toml` 写明的工程之外的目录提示一次：别的机器没有它，机器的目录应写在
`config.toml` 中。同一条提示（`machine-path-in-manifest`）也用于工程的清单以绝对路径指名的补丁
（05 —— 依赖，「依赖的补丁」）：清单不能搬到别的机器，补丁应相对声明它的清单来写。

upstream（§3）与归档目录是不同事物的来源，两者并存：upstream 中已安装的载荷按链接
发布；归档经校验后安装。

### 构建产物的保留期（2026.10.31.3+）

`build-cache/v1/` 下的构建缓存由 home 中所有工程共享；工程的 `target/` 属于工程自身。两者各有保留期，
写在 config.toml 中：

| 键 | 默认 | 移除的内容 |
|---|---|---|
| `[cache] unused_days` | 30 | 构建后每天至多一次：该天数内没有构建使用过的缓存条目（包、`std` 模块、host 工具、单元、构建程序的输出） |
| `[cache] max_size` | `"20GiB"` | 字符串：`"Infinity"` 表示无大小预算，`"None"` 表示对本 home 关闭构建缓存，或像 `"20GiB"` 这样的正大小（B 字节、b 比特，大小写敏感）。给出大小时，构建后每天至多一次，在 `std` 以外条目的总数超过 `high_watermark * max_size` 时回收到 `low_watermark * max_size`（2026.12.27.1+）。其余值被拒绝 |
| `[cache] high_watermark` | 0.90 | 预算开始回收时 `max_size` 的比例（2026.12.27.1+） |
| `[cache] low_watermark` | 0.80 | 回收停止时 `max_size` 的比例（2026.12.27.1+） |
| `[cache] compress` | false | 用 zstd 压缩冷的包与单元载荷（2026.12.27.1+）；`mcpp cache compress` 可手动执行 |
| `[cache] compress_after_days` | 14 | `compress` 开启时，构建后压缩该天数内未使用的条目（2026.12.27.1+） |
| `[build] keep_days` | 3 | `mcpp build` 或 `mcpp test` 后，每个工程每天至多一次：该天数内没有构建使用过的构建目录，以及保留的目录中的选择计划与包实例 |
| `[build] target_budget` | 无 | 每次 `mcpp build` 或 `mcpp test` 后，`target/` 超过该大小（`"20GiB"`、`"512MiB"`）时：没有任何配置记录为当前的构建目录，不论其年龄（2026.11.8.1+） |

`unused_days = 0` 与 `keep_days = 0` 表示全部保留；大小预算用 `max_size = "Infinity"`（2026.12.27.1+）。
大小的数量级字母与可选的 `i` 不区分大小写，但末尾的 `B`/`b` 大小写敏感：`"20MiB"` 是 20 兆字节（mebibyte），
`"20Mib"` 是 20 兆比特（mebibit，字节数为前者的八分之一）；大小必须是大于零的整数字节数。除 `"Infinity"`、
`"None"` 和这样的尺寸外，其余值都被拒绝。`max_size = "None"` 对本 home 关闭构建缓存：构建使用 `local`
缓存模式（不读写全局依赖缓存与 unit cache，不清空 `target/`），构建后的自动回收与自动压缩不运行，已有缓存
文件保留，显式的 `mcpp cache` 命令仍可执行。显式的 `--cache`、`MCPP_BUILD_CACHE` 或工程 `[build] cache`
仍保持其更高的优先级。

`target_budget` 从工程（或工作区根）的 `mcpp.toml` 读取，否则从 config.toml
读取。仍在使用的目录超过预算时，构建给出警告并列出最大的三个；仍在使用的目录不会被删除。`mcpp self config --cache-unused-days <N>` 与 `--keep-days <N>` 写入它们，
`mcpp self config` 显示它们。

载荷文件（BMI、object）按 SHA-256 只保存一份，放在 `build-cache/v1/blobs/` 下，持有相同字节的条目以硬链接
指向该 blob，不再各存一份（2026.12.27.1+）。拒绝硬链接的文件系统不改变条目。回收先移除不完整条目，
保留最近使用的工具链代际，预算不移除它就无法满足时给出警告；`mcpp cache stats` 报告逻辑与物理字节、
去重节省、工具链代际与可回收条目，`mcpp cache dedup` 把 blob 出现之前写入的相同字节也链接起来（2026.12.27.1+）。
每日回收还会链接旧条目的载荷，只检查没有第二个链接的文件；首次之后每日只是一次 stat。unit 条目记录
来源工程根目录；工程树已不存在且超过一天未用的条目提前回收。大小预算按物理字节统计（共享 blob 在所有
条目间只计一次），删除条目只计入真正释放的字节；预算压力下先压缩将被淘汰的条目，压缩不足时才淘汰条目
（2026.12.27.1+）。`mcpp cache list --sort size|used|package|key --kind <kind>` 支持排序与筛选，
`mcpp cache stats --top <n>` 控制最大条目列表长度。

`[cache] compress = true`（默认关闭）时，`compress_after_days` 天（默认 14）内未使用的包与单元载荷，
在没有任何其他条目共享其 blob 时，被存为原名旁边的 zstd 帧（`<文件>.mcpp.zst`）。仍被其他条目读取的共享
blob 保持未压缩。条目保留 `.mcpp-compressed` 标记；探测、单元缓存命中或 `stage_file` 在读取前展开边车并把恢复的文件
重新链接回 blob store，因此之后持有相同字节的新条目无需 `cache dedup` 即可共享；`cache stats` 报告已压缩条目。`mcpp cache compress [--older-than N] [--dry-run]` 执行同样的压缩，但不开启
后续构建的自动行为（2026.12.27.1+）。

缓存条目的文件写入后不再改变，以 `noatime` 或 `relatime` 挂载的文件系统也不记录读取，因此由 mcpp
记录使用：构建使用一个条目时，把条目记录文件（`entry.json`、`std-module.json`）的时间设为当前时间，
每个条目十分钟内至多一次，一次使用的代价是一次 `stat`。条目的载荷不会被原地改写：重建时先删掉旧文件再让
编译器写新文件，因为旧 inode 可能是其他条目读取的 blob。不经规划、直接重放构建图的构建不访问缓存；
每个配置目录在 `uses.list` 中记录它用过的条目，构建后的回收把它们记为已使用。

初始化因缺少基础工具而需要联网前，会显示提供者已配置资源的有界检查结果。
`self doctor` 将同类检查结果作为警告报告，本地错误的语义保持不变。
`--offline` 跳过检查与获取；已有工具和缓存包仍可使用。
探测失败不会禁用来源或阻止本地复用。

locator 在本地校验成功后、获取资源之前保存。离线缺资源或联网失败导致初始化未完成时，
退出码为 1，所选目录仍保留。再次运行 `self init` 会在该目录继续。

### 等待锁（2026.12.4.1+）

共享一个 home 或一个工程的多次运行，轮流写入其中一次正在写的东西：构建目录、向 home 的安装、
标准库模块、索引刷新。等待的运行在 300 ms 后说明这一点：它等的是什么、锁文件、最后记录的
持有者，以及该进程在本机是否可见；之后在 10 s、30 s、60 s 与此后每分钟各重复一行。不可见的
持有者并不意味着已经结束：它可能运行在另一个进程命名空间、容器，或共享该 home 的另一台机器上，
报告给出在本系统上列出该文件持有者的命令。

没有写明上限时，运行一直等到持有者放手。上限是一个时长（`30s`、`2m`、`1h`；`0` 不等待），
取以下第一个写明的：

| 层 | 位置 |
|---|---|
| 覆盖 | `--lock-wait <duration>`、`MCPP_LOCK_WAIT` |
| 工程 | `mcpp.toml` 的 `[build] lock_wait` |
| 机器 | `config.toml` 的 `[build] lock_wait` |

工程层的上限取自构建的根，与每个配置键相同：工作区中为被选中的成员。不带 `[package]` 的
工作区根不写明它，它的 `[build]` 不作用于任何包，并被报告。

超过上限时运行以 `[lock-wait-exceeded]` 被拒绝，消息写出持有者与上限的出处。提供者自己的锁受同一
上限约束（`XLINGS_LOCK_TIMEOUT`）。系统无法加锁的锁文件 —— 没有写权限的目录、只读或不支持锁的
文件系统、描述符耗尽 —— 立即以 `[lock-unavailable]` 被拒绝，并给出系统的原因与补救：等待不会
结束。已完整的标准库模块不加锁即可读取。契约见 [SPEC-011](../specs/concurrency.md)。

### 机器在构建期间停止之后（2026.12.26.1+）

断电或系统崩溃使最后几秒写出的文件以其名字存在而内容为空。构建在其配置的目录中陈述它所在的那次启动，
下一次构建据此区分两种结束：被结束的进程写出的文件是完整的，它的目录继续使用；机器停止时则不是，该目录
被清空并重新构建，由一行说明：

```
Replaced target/x86_64-linux-gnu/d1c5a2f07b3e4c68 (41.2 MiB): the machine stopped during its last build, and nothing compiled there is reused
```

依赖与未改变的单元由 home 的缓存提供。缓存的条目陈述其文件的大小，文件缺失或被截短的条目重新生成。
不需要 `mcpp clean`。

## 2. 刷新索引

mcpp 所有的索引被拉取到它旁边的暂存目录，在那里按其声明的下限（`index.toml` 的 `min_mcpp`）检查，只有当前 mcpp
能读取时才与正在使用的副本交换。需要更新的 mcpp 的索引保留之前的副本，并在命令自身输出之后报告一次。

## 3. 复用另一个 home：上游

```toml
# ~/.mcpp/config.toml
[xlings]
upstream = ["~/.xlings"]
```

上游是本 home **以链接方式**从中安装的 home：上游中身份一致（命名空间、名字、版本与配方修订号）且完整的 payload，
以符号链接（Windows 上为 junction）的形式发布到本 home 的 store。不下载任何内容，上游永不被写入。在本 home
删除该包只删除链接。上游的 payload 消失后，下一次安装在同一路径上安装本 home 自己的 payload，基于该路径构建的产物继续可用；
`--offline` 下无法安装，命令失败。

| 上游 | 提供 |
|---|---|
| xlings home（`~/.xlings`、`/xlings`） | 提供者自己的包（`xim`） |
| mcpp home（另一个 `~/.mcpp`、系统 home） | 其 registry 中的 `xim` 包，以及其 `xpkgs` 中 mcpp 索引的包 |

mcpp 自己的包只从 mcpp home 借用，从不从 xlings home 借用。

**信任。** 上游属于当前用户或系统（root；Windows 上还包括 Administrators 与 SYSTEM），不属于当前用户时，当前用户不能写入它。
不满足的 home 在读取配置时被拒绝：使用另一个人的 home，等于运行那个人随时可以替换的程序。不存在的上游，或两种 home
都不是的目录，报告为降级（本次不复用）。

**读取位置。** 用户 `config.toml` 中的 `upstream`；没有时，系统级配置（`/etc/mcpp/config.toml`；Windows 上为
`%ProgramData%\mcpp\config.toml`）；仍没有时为空，即默认的自包含 home。

**已有副本的 home。** `mcpp self store dedupe` 列出本 home 自己安装、且上游有相同副本的 payload；
`mcpp self store dedupe --apply` 将其逐个原子地替换为链接。

## 4. 机器的系统 home

在多个用户共用的机器上，管理员为所有用户维护一个 home：

```bash
sudo mcpp --system self init
sudo mcpp --system toolchain install gcc 16.1.0
```

| | |
|---|---|
| 位置 | 系统级配置的 `[system] home`；否则为 `/var/lib/mcpp`（macOS 为 `/Library/Application Support/mcpp`，Windows 为 `%ProgramData%\mcpp`） |
| 写入方式 | `mcpp --system` 加 `self init`、`self doctor`、`self store`、`toolchain install`、`toolchain remove`、`toolchain default`、`index update` 之一 |
| 拒绝 | `--system` 与其他任何命令（以 root 构建会把 root 所有的文件写进用户的项目）；对系统 home 没有写权限的 `--system`（消息会提示 `sudo`） |
| 写入约定 | 所有用户可读（umask 022），锁文件除外、只属于写入者，同一时间只有一个写入者，忽略调用者的 `HOME` 与 `MCPP_HOME` |
| 标记 | `.mcpp-home`，其中 `mode = "system"` |

用户无需 root 即可读取。系统级配置把它写为用户的上游，并可以给出默认工具链：

```toml
# /etc/mcpp/config.toml
[xlings]
upstream = ["/var/lib/mcpp"]

[toolchain]
default = "gcc@16.1.0"
default_target = "x86_64-linux-gnu"
```

每个用户保留自己的 home：自己的索引数据、自己的构建缓存（不在用户之间共享）以及指向系统 home 中 payload
的链接。用户的索引解析出更新的版本时，安装到用户自己的 home。

在 Luban OS 上，系统级配置同时写出 `/xlings`，因此机器上已有的 payload 只存在一份。

`config.toml`(用户级,其次系统级)还可以陈述本机对某个目标的默认值(2026.10.24.1+):它的基座,
以及它的产物如何到达执行它的机器。工程的 `mcpp.toml` 优先于二者,`MCPP_TARGET_<三元组>_SYSROOT` /
`_RUN_UNDER` 覆盖三者;相对的 `path` 相对于写它的那个 `config.toml`。

```toml
# ~/.mcpp/config.toml
[target.x86_64-ios-sim]
run_under = ["remote-run", "macvm", "--"]   # 只有这台机器经此到达一台 Mac

[target.x86_64-linux-gnu]
sysroot = { path = "/opt/acme/sysroot" }    # 团队约定的路径,用于仓库中没有它的机器
```

该表接受 `sysroot`、`run_under` 与机器可以陈述的[平台](35-platforms.md)键:`platform`、`layers`、`tools`、
`carrier`、`link`、`runner` 与 `runners`。目标的其余属性都属于工程。见 [20 —— 工具链管理](20-toolchains.md)
与 [04 —— mcpp.toml](04-mcpp-toml.md)。

## 5. 提供者

一个 home 的提供者是两者之一，在 home 初始化时决定一次 *(2026.12.20.1 起)*：

| `[xlings] provider` | 提供者的 home | 写入者 |
|---|---|---|
| `"builtin"` | mcpp home 的 `registry/`，或 `[xlings] home` 指向的目录 | mcpp 链入的 xlings 库，在 mcpp 自己的进程中 |
| `"xlings"` | 本机 xlings 的 home，即 `[xlings] home` | 那个 xlings，经 `xlings interface` 询问 |

初始化时 mcpp 寻找一个 xlings：store 中装有正在运行的 mcpp 的那个 home 的；否则 `PATH` 上的 `xlings`；否则
`~/.xlings` 的。它的握手（`xlings interface --version`）满足 mcpp 的需求表、它说出为当前用户使用的 home（`xlings
interface env`）、那个 home 属于当前用户或系统且他人不可写、当前用户能在其中安装时，它被复用。否则这个 home 使用内置的
registry，并以一条说明写一次找到了什么、缺什么（`provider-not-adopted`）。决定写入 `config.toml`。在这个键存在之前初始化的
home 记为 `provider = "builtin"`，行为不变。

`MCPP_XLINGS_PROVIDER` 与 `MCPP_XLINGS_HOME` 为一次运行陈述这两个键；`mcpp self init --provider builtin|xlings
[--xlings-home <路径>]` 改变它们。`--provider builtin` 不询问本机的 xlings，所以那个 home 处于什么状态都能切换；工具链随之
再下载一次，把原来的 home 写成上游可以避免（§3）。

**registry 的入口** *(2026.12.20.1 起)*。内置 registry 的入口是 okrun，版本由内置表钉定（`[[default]] of = "okrun"`），
随 registry 安装：registry 的环境以名字提供的每个程序都是指向 okrun 的链接，旁边有一条启动记录（`<名字>.okrun`），okrun
以那个名字被启动时读它。registry 里没有 xlings 程序。较早的 mcpp 建立的 registry 在第一次运行时取得入口：安装 okrun，名字随之
指向它，`registry/bin/xlings` 被删除。入口换了版本，或者 mcpp 链接的 xlings 库比最后一次布置名字的
那个版本新（*2026.12.22.1 起*；registry 旁的记录写明那个版本），第一次运行就重新布置名字：指向 registry
所持有的 okrun 其他版本的名字随之指向入口。两者都未变的运行不重新布置。okrun 没有为之发布的宿主上，
registry 没有入口，说明一次（`provider/runner`）：它的环境
不以名字提供程序；构建按路径使用载荷，不受影响。上一个版本（2026.12.13.2）与之共用一个 home：它放回自己的
xlings 程序并经它安装。2026.10.16.1 之前的 mcpp 不能共用：它把没有 `.mcpp_ok` 的载荷当作中断的安装，经自带的 xlings
安装，那个 xlings 按 home 的记录作答，不装任何东西，构建以 `xpkg payload missing` 失败；顶层没有 `bin`、`lib`、`include`
的载荷在这个过程中被删除，本版下一次运行重新安装它。

**复用。** 每次运行核对记录的 xlings：它的入口 `<home>/bin/xlings`、它的握手对需求表的满足（按程序文件的身份保存）以及它的
home。不在时是错误 `provider-unavailable`，写明是哪一项，并给出两条出路：更新或重装 xlings，或 `mcpp self init --provider
builtin`（一次运行用 `MCPP_XLINGS_PROVIDER=builtin`）。mcpp 不自行退回：那会让每个载荷换一个位置而没有人决定。

mcpp 为这台机器安装的东西进入它的作用域 `<MCPP_HOME>/scope/`：生成的 `xlings.toml` 声明 mcpp 的索引，其数据与载荷在 mcpp
的 home 中，作用域的状态在它旁边。那里的安装不选择任何版本，因为 mcpp 按路径使用载荷，所以复用的 home 中各环境的命令都不变。
mcpp 写入那个 home 的只有载荷及其版本记录（经 xlings）与它的 root（`data/roots/mcpp/`）。内置 registry 归 mcpp 自己：mcpp
在那里安装的东西在它的默认环境中被选中，之后的包的安装 hook 运行的就是这些程序。

home 本身的操作属于它的 xlings：

| | builtin | xlings |
|---|---|---|
| 创建与升级 home | mcpp，经库 | xlings |
| 镜像 | `mcpp self config --mirror` | 同一命令，须经确认：终端中询问，其他情形以 `-y` 确认 *（mcpp 2026.12.22.2+）* |
| 回收 store | `mcpp cache gc` | `mcpp cache gc` 写出 `xlings self clean` |
| `[xlings] upstream`、`[index.repos.<提供者的索引>]` | 使用 | 不使用，每次运行说明（`upstream-not-applicable`） |

本机 xlings 的镜像属于使用它的全部程序。`mcpp self config --mirror` 因此写出那份 home、当前的值与新的值，并询问 `[y/N]`；
`-y` 预先确认；没有终端时，不带 `-y` 的命令被拒绝（`provider-not-owned`）。已经生效的值不引起改动。使用 mcpp 自己的 registry
时不询问，`-y` 不起作用。

复用的 xlings 的失败以 xlings 的回答、`mcpp self doctor` 与 `mcpp self init --provider builtin` 结尾：它在自己 home 中失败的
安装是 `provider-home-problem`，安装之后仍不完整的载荷是 `provider-payload-unusable`。`mcpp self env` 显示提供者与作用域；
`mcpp self doctor` 核对程序、握手、home 的信任与作用域。从那个 home 删去的载荷由下一次需要它的构建重新安装。作用域的状态是派生的：
xlings 读不了的状态（xlings 2026.12.19.1 起）保留在原处旁边的 `.xlings.json.unreadable`，随安装重新登记载荷而重建，不下载，运行时说明一次。

`[xlings] binary` 与 `MCPP_VENDORED_XLINGS` 已弃用并被忽略 *(2026.12.20.1 起)*：registry 由 mcpp 链入的库写入
（[51](51-supported-versions.md)）。

提供者在本机拒绝的包（没有本机的产物、配方新于提供者）以提供者给出的原因安装失败，不重试。包的安装钩子对用户说的话在安装之后
陈述为 `note: <包>: <文本> (its <钩子> hook)`，每个包至多八行；其余在钩子的日志中，最后一行写出日志的位置。

内置的提供者下，`[xlings] home` 移动 registry，它指向的必须是 mcpp 建立的 home。不是 mcpp 建立的 home（例如 `~/.xlings`）在这里被拒绝：
复用它的包应使用 `provider = "xlings"` 与 `upstream`（§3）。
已经存在的 registry 保留建立它的 home 所记录的索引位置：指向它的另一个 home 读取这些索引和存储，不在其中记录自己的位置（2026.11.10.1）。`registry` 是指向另一个 home 的 registry 的链接时，该 home 同样是借用者（2026.11.13.1）：索引的位置、上游以及其 `[index.repos]` 表的位置都不写入其中。

## 6. 文件系统与长路径

home 可以在任何文件系统上。mcpp 测量其所在文件系统能做什么（拒绝覆盖已有名字的原子改名、原子交换、硬链接、符号链接），
并按测量结果发布。`mcpp self doctor` 显示结果，以及那里能否从上游复用（需要符号链接）。

Windows 上路径长度限制为 260 个字符，除非系统启用长路径（`LongPathsEnabled` = 1）。`mcpp.exe` 声明自己支持长路径。
长路径关闭且 `MCPP_HOME` 长到工具链最深的文件会超过限制时，mcpp 报告降级并给出两种办法：启用长路径，或使用更短的
`MCPP_HOME`。mcpp 不修改该设置；`mcpp self doctor` 报告它。

程序自己的清单陈述它是否支持长路径：`windows_long_paths`（[04](04-mcpp-toml.md)）。

## 7. 更新 mcpp（2026.12.20.1+）

较新的 mcpp 经 xlings 安装。`mcpp self update` 以运行中的 mcpp 所在 home（其存储里的
`<home>/data/xpkgs/xim-x-mcpp/<版本>/`）的 xlings 运行 `xlings update mcpp -y`：依次取该 home 的
`subos/current/bin/xlings`、`bin/xlings`，否则取 `PATH` 上的 `xlings`。命令在该 home 中运行，以 `XLINGS_HOME`
指名它，不在任何 xlings 工程之内，退出码与 xlings 的相同。早于 2026.12.23.1 的 xlings 使包停留在 home 所声明的
版本；此时 `mcpp self update` 先运行 `xlings self update`*（2026.12.24.1+）*。`--format json` 输出
`mcpp.self.update` 信封（[50](50-machine-output.md)）。

| 运行中的 mcpp | `mcpp self update` |
|---|---|
| 由 xlings 安装 | 运行 `xlings update mcpp -y` |
| 由 xlings 安装，找不到 xlings | 拒绝（`self-update-no-xlings`）：消息给出本平台的 xlings 安装命令与 `xlings install mcpp` |
| 由其他渠道安装：Homebrew、Nix、PyPI、系统的包（发行版或 AUR 的）、发布 bundle 的安装脚本、开发构建 | 拒绝（`self-update-other-channel`）：消息写明渠道（由它更新这一份）与改用 xlings 安装的步骤 |

| 平台 | xlings 的安装命令 |
|---|---|
| Linux、macOS | `curl -fsSL https://raw.githubusercontent.com/openxlings/xlings/main/tools/other/quick_install.sh \| bash` |
| Windows | `irm https://raw.githubusercontent.com/openxlings/xlings/main/tools/other/quick_install.ps1 \| iex` |

要求较新 mcpp 的诊断给出 `mcpp self update`：要求较新 mcpp 的索引（`E0006`）、这个 mcpp 不认识的
`build.mcpp` 指令或协议、较新格式的 bundle。

**新版本的提示。** 刷新了包索引的命令（`mcpp index update`、home 的首次初始化、解析时的刷新）结束时，mcpp 读取提供者的
索引为本机给出的最新 `mcpp`。它比运行中的 mcpp 新时，标准错误写一行：

```
tip: mcpp 2026.12.22.1 is available (this is mcpp 2026.12.20.1); `mcpp self update` installs it
```

只在以下条件都成立时写：标准错误是终端，未请求机器可读的输出（`--format json`、`--message-format json`），无
`--quiet`，`CI` 为空；运行中的 mcpp 由 xlings 安装，且不是声明里点名 mcpp 的 xlings 工程所选的版本
（`XLINGS_PROJECT_DIR`）；该版本最近七天内没有说过（比上次说过的更新的版本立即说）。所说的版本与时间记在
`$MCPP_HOME/state/notices.json`。提示本身不联网。`config.toml` 的 `[notices] update = false`
（`mcpp self config --update-notice false`）关闭它；`MCPP_UPDATE_NOTICE=0` 或 `1` 决定一次运行。

## 当前边界

home locator 仅解析一跳，不迁移或删除旧数据，原始目录与目标目录互相嵌套时拒绝。Windows 磁盘选择仅用于首次显式终端初始化；自定义路径使用 `--home`。网络探测只反映当时的资源状态，不能保证后续下载成功。

故障分类取决于提供者能获得的传输细节。部分 TLS 握手失败显示为 `connect`；该状态不代表 TCP 连接本身一定被拒绝。

状态查询要求提供者声明 `read_only_queries` 能力。自定义旧提供者缺少该能力时跳过查询并给出诊断警告，本地检查继续，也不会为此安装替代程序。二进制握手在隔离的临时 home 中执行。
