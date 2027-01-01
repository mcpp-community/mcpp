# SPEC-010: home 选择与初始化

| 项 | 值 |
|---|---|
| 规范编号 | SPEC-010 |
| 标题 | home 的入口、实际目录、初始化阶段与网络边界 |
| 状态 | 草案 v0.12 |
| 最后修改 | 2027-01-02 |
| 对应实现 | mcpp >= 2026.10.19.1；网络预算依赖提供者能力，逐条标注；§6 mcpp >= 2026.10.26.1、xlings >= 2026.10.26.1；§5 镜像的初值、网络问题的提示与 `self config` 的内容 mcpp >= 2026.12.4.1；§5 查询的联网 mcpp >= 2026.12.6.1；§7 mcpp >= 2026.12.20.1；§5 复用的 xlings 的镜像 mcpp >= 2026.12.22.2；§5 依赖图的刷新 mcpp >= 2026.12.24.1；§5 第 5 条 mcpp >= 2026.12.29.1；§5 第 6 条 mcpp >= 2026.12.29.2；§4 选择的形式 mcpp >= 2026.12.31.1；§5 来自目录的 home 所带的工具 mcpp >= 2027.1.2.1 |
| 相关设计文档 | `.agents/docs/2026-10-19-first-run-home-and-network-design.md`、`.agents/docs/2026-10-26-control-contract-runtime-and-ide-ecosystem-design.md` §9.1、§10.3（D18）、`.agents/docs/2026-11-27-ecosystem-boundary-design.md` §3.13（D28 至 D31） |
| 相关 issue | mcpp#822、mcpp#1127；openxlings/xlings#683、openxlings/xlings#707 |
| 使用文档 | [25 — home、索引与存储](../zh/25-home-indices-and-store.md) |

本规范定义普通用户 home 的选择、保存与初始化边界。系统 home 的管理员权限和共享策略继续按使用文档执行。
用语按 RFC 2119：**必须 / 禁止**为强制，**应当**为建议，**可以**为可选。

## 1. 两阶段解析

1. 原始 home **必须**按非空 `MCPP_HOME`、可识别自包含安装根、用户 `.mcpp` 的顺序选择。
2. 实际 home **必须**按 `self init --home` 显式目标、原始 home 的 `home.toml` 目标、原始 home 本身选择。
3. 默认原始 home 与实际 home 相同。选择过程**禁止**改写 `MCPP_HOME`，**禁止**读取目标中的第二个 locator。
4. `MCPP_HOME` 与自包含安装**必须**只读取自己的原始目录，**禁止**读取另一份用户默认 locator。
5. 系统 home **禁止**采用用户 locator；`--system self init --home` **必须**拒绝。

## 2. 入口文件

`<原始 home>/home.toml` 保存绝对路径，字符串采用 TOML 转义：

```toml
home = "D:/mcpp"
previous_home = "C:/Users/user/.mcpp"
```

`home` **必须**为可访问的目录。`previous_home` 为可选报告字段，最多保存前一实际目录，
**禁止**作为回退位置或第二跳。解析或目录访问失败**必须**显式报错，提示使用
`mcpp self init --force --home <path>` 修复，**禁止**静默改用其他 home。

实际路径采用绝对、规范化形式；原始目录与目标互为祖先或后代时**必须**拒绝，相同目录可以使用。
写入口**必须**在原始目录的写锁内，以关闭后的同目录临时文件原子替换；
普通读取**禁止**要求目录可写。切回原始目录**必须**删除其 locator，保留两边其他内容。

## 3. 切换与 force

| 命令 | 必须执行的语义 |
|---|---|
| `self init --home P` | 初始化 P 并设为默认；已有不同的初始化后 home 时拒绝并提示 force |
| `self init --force --home P` | 授权覆盖默认指向；禁止删除旧 home 或清空目标已有数据 |
| `self init --force` | 保留当前 registry/cache 重置语义；重定向时先标明实际目标与保留入口 |
| `self config`、`self doctor` | 相关场景报告原始、实际和前一 home；禁止每条普通命令重复提示 |

切换**禁止**迁移数据。存在旧数据时，原始 `.mcpp` 可以同时保留数据和 locator。
入口**必须**在本地校验、配置初始化成功后保存，在网络获取前发布。
网络失败或离线缺资源**必须**返回 init incomplete（退出码 1），保留已保存选择，供下次继续。

## 4. Windows 首次交互

菜单仅适用于 Windows 首次显式 init：未设置 `MCPP_HOME`、非自包含、无 locator、
无初始化后的 home、stdin/stderr 均连接终端，且 D 为可写的本地固定磁盘。
已有 `D:\mcpp` 必须为非重解析点目录；缺失可作为候选，属性读取失败则不推荐。
不得为判断推荐资格而跟随重解析点；显式 `--home` 仍按路径选择规则验证目标。
Linux/macOS 和非交互运行**禁止**显示菜单。

```console
    There is no mcpp home yet. Where is it to be?

 >  D:\mcpp              a writable local drive beside the system's
    C:\Users\user\.mcpp   in the user's directory

    up/down move   enter select   esc leave
```

选择的形式由 [SPEC-012](human-output.md) §3.1 规定:光标起初在 D 盘的 home 上,Enter 选择,Esc 与 Ctrl+C 取消;
在光标不能移动之处为带编号的列表,空行选择 1,不认识的回答**必须**再次提问,EOF 取消。取消时退出 1,提示 `--home`,
不保存选择。

## 5. 配置与网络边界

只读查询（env/config/doctor/toolchain list）**禁止**隐式安装或 bootstrap；
mirror 更改只写本地配置。配置读取、本地初始化、能力获取为独立阶段。

**镜像的初值（mcpp >= 2026.12.4.1）。** 新 home 的 mirror **必须**写为明确的 `CN` 或 `GLOBAL`，**禁止**写 `auto`（提供者把它
读作 GitHub 优先）：时区属于中国大陆时为 `CN`，时区不表明位置（UTC 或未知）时由语言环境的地区决定，其余为 `GLOBAL`。首次网络
检查在该区域不可达而另一区域可达时改用另一区域。选择的依据**必须**可由 `self config` 与 `self doctor` 读到。
`self config --mirror CN|GLOBAL` 写明的值**禁止**被改动；`--mirror auto` 重新选择；写着 `auto` 的 home 被改写一次。项目的提供者
配置**禁止**写 mirror，home 的值因此生效。

**复用的 xlings 的镜像（mcpp >= 2026.12.22.2）。** home 复用本机 xlings 时，`self config --mirror` 改动的是使用那份 xlings 的
全部程序的设置，**必须**经确认：终端中写出那份 home、当前的值与新的值并询问，缺省为否；`-y`（`--yes`）预先确认；没有终端且没有
`-y` 时**必须**以 `provider-not-owned` 拒绝。请求的值已是当前的值时不改动，退出码为 0。使用 mcpp 自己的 registry 时不询问。

**网络问题的提示（mcpp >= 2026.12.4.1）。** 网络检查**必须**为一行（可达的来源数与检查的来源数），每个来源只在 `--verbose`
下列出。检查未到达的来源、中止的下载、以提供者的时间计 30 秒内低于 100 KB/s 的下载各为一条警告（`MCPP_NETWORK_UNREACHABLE`、
`MCPP_NETWORK_SLOW`），附同一条建议：检查网络或代理，或 `mcpp self config --mirror <CN|GLOBAL>`，并写出当前的值；建议**禁止**
替使用者选定镜像。出现过网络问题的运行以一行 `tip:` 结束。慢**禁止**中断下载；没有网络问题的运行**禁止**提及镜像。

**`self config` 的内容（mcpp >= 2026.12.4.1）。** 不带改变配置的选项时，`self config` 的结果**必须**写到标准输出：mcpp 的键
（`config.toml`、镜像及其依据、索引、保留期）与它们选定的提供者（版本、协议、`[xlings] binary` 的取值、不能服务这个 mcpp
时的原因、home、上游与归档目录、它自己记录的路径）。提供者的事实**必须**经端口取得；提供者自己的记录**禁止**被输出。
`--format json` 写出同样的事实，类型 `mcpp.config`（docs/50 §8）。

首次缺少 bootstrap 能力时，在第一个可能联网的提供者初始化前**必须**报告网络检查。
所有端点发现和资源探测共用 5 秒 wall-clock 预算，由父进程终止超时子进程。
探测**必须**使用提供者实际配置的资源、代理与 TLS 策略，**禁止**仅以域名 TCP 成功认定资源可用。
失败只影响诊断，**禁止**阻止已安装能力复用。doctor 网络失败只计警告，本地错误保留退出语义。
`--offline` **禁止**启动探测或下载。离线的 home 写明了归档目录时（SPEC-004 §9 第 23 条），引导工具**可以**从下载缓存与这些
目录安装，**禁止**询问网络；没有写明时引导被跳过，需要引导工具的命令在用到时报告缺少（mcpp >= 2026.11.21.1）。

引导工具在用到时检查：ninja 程序供构建程序使用（构建图由 mcpp 链接的 ninja 执行，mcpp >= 2026.12.24.1），patchelf 只在 mcpp 打包时由 mcpp 运行，构建**禁止**因缺少两者之一被拒绝；
`[build] allow_host_tools` 开启的工具取自 `PATH`（mcpp >= 2026.11.21.1）。

**来自目录的 home（mcpp >= 2026.11.21.1）。** `mcpp fetch --from <dir>` 依次：读取并判断目录的 `bundle.toml`；以不引导的方式
加载配置；把目录的索引快照放到 home 没有该索引之处（git 工作树保持不变）；以该目录为归档目录完成引导；安装目录记录的包；把 git
克隆导入 `~/.mcpp/git`。新的 home 由此不经网络完成初始化；之后该目录可以移走。目录因此**必须**携带初始化一个 home 所用的
工具（okrun、ninja，Linux 上另有 patchelf），包的安装**禁止**在提供者中选定任何程序的版本：载荷按路径使用，同一目录中的两个工具链
可以登记同名程序（mcpp >= 2027.1.2.1）。

提供者元数据握手**必须**在隔离临时目录中读取，避免旧提供者在握手前改写原 home。
状态查询要求 `read_only_queries` 能力；缺失时**必须**跳过查询，继续本地诊断，
**禁止**为了诊断安装替代提供者。

下载的每个来源连接上限 8 秒、无字节进展上限 30 秒，由提供者执行，超出即换下一个来源；已有更短限制保留。
父进程在一个文件既无新字节也无新来源 45 秒时终止安装：这一上限**必须**长于来源的上限，否则连上而不发送
字节的来源会在提供者换源的同一时刻终止安装。heartbeat 或重复字节值**禁止**更新下载进展时间。小型索引请求保留 120 秒总保护，
大型安装保留 3 小时最终进程保护。实际下载源和候选重试次数来自提供者事件，
**禁止**将探测成功的候选伪报为实际下载来源。

提供者缺失或不支持诊断时**必须**报告 unavailable/unsupported，继续本地检查，
**禁止**为了 doctor 下载提供者。旧提供者不能满足新下载预算时，应按能力握手选择兼容的随附版本。

**查询的联网（mcpp >= 2026.12.6.1）。** 每个命令对网络的使用由以下规则决定：

1. 命令的整个回答所需而 home 没有的内容，缺省从网络取得，标准错误写明在取什么。
2. 回答可以分级时，命令给出 home 已有的内容所能回答的部分，**禁止**为其余部分联网，并写明取得它们的写法。
3. `--offline`（`--deny network`、`MCPP_OFFLINE`、`[build] offline`）下**禁止**联网：能回答的部分照常回答，回答不了的部分写明
   缺什么与取得它的写法；整个回答都缺时以退出码 5 结束（SPEC-003）。
4. 未写 `--offline` 而网络不可达时，回答与离线相同，另有网络警告与收尾的 `tip:`。
5. 索引由另一进程在本命令开始之后刷新时，未命中**必须**再查一次而不另行刷新：刷新以新的目录替换旧的目录，读取可能终止于
   正在移除的部分，此时的未命中不说明该项不存在。平台列的未命中（SPEC-013 §14 第 6 条）按同一规则处理。
6. 刷新的结果是每个被要求的索引的结果（mcpp >= 2026.12.29.2，mcpp#1172）：有一个没有刷新时刷新**必须**失败，并写出没有
   刷新的索引与各自的原因，已有的副本保留；`mcpp index update` 以非零退出，构建之前的刷新写明后继续使用已有的副本。提供者在
   mcpp 的进程内或以其接口运行时，结果相同。

| 命令 | 缺省的联网 | 离线或不可达时 |
|---|---|---|
| `-h`、命令的 `--agent-skill-doc`、`explain`、`version` | 无；不读 home | 相同 |
| `build`、`run`、`test` 等解析依赖图的命令 | 依赖图中的一项依赖在本地的索引里没有描述符、没有满足其约束的版本，或 home 没有索引时，刷新一次再查，命名空间与该项所在的清单不影响（mcpp >= 2026.12.24.1）；全部查得到时无 | 以查不到的那一项结束，并写明索引的状态；home 没有索引时离线为退出码 5 |
| `search`、`info`（卡片）、不带版本的 `add` | 索引超过有效期时刷新；不取回载荷 | 读本地的索引，结果之前一行写明它的刷新时间；home 没有索引时离线为退出码 5，不可达为 1 |
| `info --fetch` | 取回所选版本的一个包，不含依赖，不构建 | 退出码 5 |
| `info <包> --agent-skill-doc` | 载荷不在 home 时取回一个包 | home 有所选版本或另一个版本时输出它并写明版本；都没有时退出码 5 |
| `new` | 内置模板无；包的模板取回该包，本地的索引没有该包（或 home 没有索引）时先刷新索引（mcpp >= 2026.12.22.3） | 用 home 已有的 |
| `remove`、`clean`、`self config`、`self env`、`toolchain list`、`index list` | 无 | 相同 |

## 6. 单次运行的 `--home` 与生态一致性 已实现

1. `mcpp --home <dir> <command>` **必须**与 `MCPP_HOME=<dir> mcpp <command>` 等价：`<dir>`
   是这一次运行的原始 home，其 `home.toml` 按 §1 第 2 条读取一跳。选择只对这一次运行生效，
   **禁止**写入任何 locator。
2. `--home` **可以**写在任何子命令之前或之后。与 `self init --home` 同时出现时，两个值
   指向同一目录则照常执行；指向不同目录**必须**以用法错误（退出 2）拒绝，**禁止**取其一。
3. xlings 采用相同的模型：全局 `--home <dir>` 是单次运行的 `XLINGS_HOME`；`self init
   --home <dir>` 初始化 `<dir>` 并在原始 xlings home 中写入入口文件 `home.json`
   （`{"home": "<dir>"}`），之后的运行跟随它一跳；`self init --force --home <dir>` 授权改写
   已有入口；以原始目录为目标时删除入口。入口无法读取或目标不可访问时**必须**显式报错并给出修复命令，**禁止**静默
   改用原始 home。
4. 两个 home 互相独立：mcpp 的 home 选择**禁止**改变 xlings 的 home，反之亦然。mcpp 通过
   提供者调用 xlings 时，按 mcpp home 中记录的提供者位置调用，与用户自己的 xlings home
   选择无关。

## 7. mcpp 自身的更新 已实现（mcpp >= 2026.12.20.1）

1. 较新的 mcpp **必须**经 xlings 安装。`mcpp self update` 运行 `xlings update mcpp -y`：xlings 依次取
   这个 mcpp 所在 home（可执行文件位于 `<home>/data/xpkgs/xim-x-mcpp/<版本>/` 之下）的
   `subos/current/bin/xlings`、该 home 的 `bin/xlings`、`PATH` 上的 `xlings`；以该 home 为工作目录、
   以 `XLINGS_HOME` 指名该 home 运行，**禁止**在某个 xlings 工程的作用域内运行；退出码**必须**与 xlings 的相同。
   早于 2026.12.23.1 的 xlings 使包停留在 home 所声明的版本并以成功结束，此时**必须**先运行 `xlings self update`
   （mcpp >= 2026.12.24.1）。
2. 这个 mcpp 由其他渠道安装（Homebrew、Nix、PyPI、系统的包、发布 bundle 的安装脚本、开发构建）时，`self update`
   **必须**以理由 `self-update-other-channel` 拒绝，写明渠道与改用 xlings 的步骤，**禁止**另装一份 mcpp。
   由 xlings 安装而找不到 xlings 时，**必须**以理由 `self-update-no-xlings` 拒绝，写明本平台的 xlings
   安装命令与之后的 `xlings install mcpp`。
3. 要求较新 mcpp 的诊断（索引的下限 E0006、`build.mcpp` 的指令协议、bundle 的格式）给出的升级命令**必须**是
   `mcpp self update`。
4. 一次运行刷新了提供者的包索引，且索引为本机给出的最新 `mcpp` 高于运行中的版本时，命令结束后**应当**在标准错误写一行
   说明与 `mcpp self update`。这一行**禁止**为此单独联网，**禁止**出现在以下情形：标准错误不是终端；请求了机器
   可读的输出；`--quiet`；环境变量 `CI` 非空；这个 mcpp 不是 xlings 安装的；运行处于声明里点名 mcpp 的 xlings
   工程（`XLINGS_PROJECT_DIR`）；`[notices] update = false` 而 `MCPP_UPDATE_NOTICE` 不为 `1`；
   `MCPP_UPDATE_NOTICE=0`。同一版本七天内**禁止**再说一次；比上次说过的更新的版本立即说。所说的版本与时间记在
   `$MCPP_HOME/state/notices.json`。

## 变更记录

| 版本 | 日期 | 变更 |
|---|---|---|
| v0.12 | 2027-01-02 | §5：目录携带初始化 home 所用的工具；安装不选定版本（`mcpp fetch`） |
| v0.11 | 2026-12-30 | §4：选择的形式改由 SPEC-012 §3.1 规定；不认识的回答再次提问，不再退出 2 |
| v0.10 | 2026-12-29 | §5 第 6 条：没有刷新的索引使刷新失败，并写出其名字与原因（mcpp#1172） |
| v0.9 | 2026-12-28 | §5 第 5 条：索引被另一进程替换时的未命中再查一次 |
| v0.8 | 2026-12-24 | §5：缺少 ninja 程序不拒绝构建；解析依赖图的命令何时刷新索引；一次未命中即刷新，不区分命名空间；§7：较早的 xlings 先更新自身 |
| v0.7 | 2026-12-22 | §5：`new` 的包模板在本地索引没有该包时先刷新索引 |
| v0.6 | 2026-12-22 | §5：复用本机 xlings 的 home 中，镜像的改动须经确认（`-y` 预先确认） |
| v0.5 | 2026-12-19 | 新增 §7：`mcpp self update` 经 xlings 更新、其他渠道与无 xlings 的拒绝、诊断的升级命令、新版本的提示 |
| v0.4 | 2026-12-06 | §5：查询的联网，四条规则与逐命令的表（`search`、`info`、`info --fetch`、包的说明、`add`、`new`） |
| v0.3 | 2026-11-21 | §5：离线时引导工具取自归档目录；引导工具在用到时检查，构建不要求 patchelf；来自目录的 home（`mcpp fetch --from`，mcpp#990） |
| v0.2 | 2026-10-26 | 新增 §6：mcpp 与 xlings 的单次运行 `--home`、与 `self init --home` 的组合规则、xlings 的入口文件 |
| v0.1 | 2026-10-19 | 定义两阶段单跳 home、非删除切换、Windows 选择与初始化网络边界 |
