---
subject: ecosystem
status: landed
---

# 生态架构升级：镜像发布、libxlings 与来源身份

**日期：** 2026-12-18 · **状态：** 实施中（修订 15，含七次自审） ·
**相关规范：** SPEC-001（包身份与 Form A）、SPEC-004（§8.2 可赋值宏、§9.10 索引与工作空间层、§12 依赖）、SPEC-010（home 初始化）、SPEC-013（平台、运行器与载体）、SPEC-014（打包、启动器、`--systems`）、SPEC-016（目标的行与层级）、SPEC-017（测试的选择）、SPEC-020（路径与对象）；xlings 的 `docs/specs/libxlings.md`、`xlings-toml.md`、`upgrade-and-compatibility.md`、`interface-ndjson-v1.md`、`store-roots.md` ·
**相关用法：** docs/01、05、06、07、08、10、12、20、21、23、25、30、35、41、50、51、90、92 及其中文对照 ·
**相关 issue：** xlings#780、#782；mcpp#1080、#1081、#1083、#1085、#1087、#1088、#1089、#1090、#1091、#1094、#1095、#1096、#1098、#1099、#1100、#1101、#1102、#1008、#1041；xlings#741（UP-C2 至 UP-C6）、#775、#776 ·
**对照：** xlings 2026.12.18.1 的发布形态；xlings 设计 2026-12-14 §5.16（mcpp 作为 libxlings 的使用者）与 2026-12-15（`xlings.toml` 第二版）；2026-10-16 provider 端口；2026-12-08 实例身份；HuxerUI 在 macOS 上以 Xcode 外壳集成 mcpp 的 iOS 构建

## 修订记录

| 修订 | 日期 | 内容 |
|---|---|---|
| 1 | 2026-12-18 | 初稿 |
| 2 | 2026-12-18 | 第一次自审：库不改进程环境；兼容目录的约束收窄为内部兼容并带基线；旧 home 的双向验证；`[defines]` 的未定义态由新键改为值域里的一个值 |
| 3 | 2026-12-18 | 评审后的改动与第二次自审（§15）：libxlings 以 git 依赖取得，mcpp-index 与 base 不再有改动；bundle 只带 okrun，door 不由 mcpp 构建与分发，`[pack] runner` 删去；新增 `mcpp.toml` 的 `[xlings]` 对 `xlings.toml` 第二版的适配（§5.7）、头目录的系统属性（§5.9）、iOS 真机（§5.11）与 xlings#776；补入两次本地测量（§2 第 17、18 条） |
| 4 | 2026-12-18 | 评审后的改动与第三次自审（§15）：door 的角色逐项归属（§5.2）；okrun 增加按名字启动的通用能力，registry 的入口是 okrun，「入口作为索引里的包」删去；openkal-image 与 openkal-platform 进入本轮；iOS 真机的功能在引擎与插件里做全，真机上的验证不在本轮 |
| 5 | 2026-12-18 | 评审后的改动与第四次自审（§15）：检测到用户自己的 xlings home 时默认作为上游，载荷按链接复用（§5.13）；声明了 `[policy]` 的环境由拒绝改为不强制并报告；自审发现并改正「工程的状态与 xlings 命令共用」 |
| 6 | 2026-12-18 | 评审后的改动与第五次自审（§15）：provider home 成为一个在初始化时决定的值，机器上有 xlings 时复用它的 home，没有时用内置的 registry；复用的 home 由它自己的 xlings 经接口 A 写，链入的 libxlings 只写 mcpp 自己的 registry；适配器保留为一个，传输两种；mcpp 的环境统一为作用域，状态的位置随 provider；修订 5 的缺省上游与 `MCPP_UPSTREAM` 撤销（§5.4、§5.7、§5.13） |
| 7 | 2026-12-18 | 评审后的改动与第六次自审（§15）：复用的 home 出问题时的规则（缺失自动补，损坏点名并给出命令，兜底是切到独立的 home；D25、§5.13）；实施计划与任务依赖（§16） |
| 8 | 2026-12-18 | 实施开始后的改动与第七次自审（§15）：模块包装改用集合 `mcpplibs.mwrap` 的 feature，base 因此进入本轮（D26、§5.3）；xlings#780 的七项并入 xlings 的 PR（§5.14、X11）；启动记录的位置与查找由原型定下（O1、§5.2）；启动名由平台运行器的 `argv0` 陈述，引擎不写 okrun 的选项（D27、§5.6）；`[xlings] home` 是既有的键（O8）；自举钉版与默认平台随 `mcpplibs.os` 0.4.14 前移（§5.3）；V3 的前半已在 Linux 上运行 |
| 9 | 2026-12-18 | 实施中的测量写回：§10 的已有结果（V3 前半、V6、V7 本地部分、V8）；§5.8 编译用的副本改为先到达者，理由写明；§5.14 增加第 8 项（托管的安装脚本与发布校验）；§16 的状态 |
| 10 | 2026-12-19 | M7 的实施与测量写回（§10）：文件给出的环境需要 libxlings 的 `install::declared`（声明与锁只读）与由 bundle 建立 home 的选项，两者并入 xlings 的 PR（协议 1.24）；文件给出的环境的运行时取默认环境；bundle 导入的运行时与离线泄漏的修复；M7 完成 |
| 11 | 2026-12-19 | M9 的实施与测量写回：registry 的入口是钉版的 okrun，较早的 registry 的名字随入口改指（xlings 一侧）；陈述只在变化时把已建立的 registry 带到陈述，上游先读后写；冷 home 的只读查询不建立 registry；内置 registry 经实测不放进机器级的作用域（§5.13），§5.7 的表、§7 的兼容项与 V19 随之改写 |
| 13 | 2026-12-19 | M13 的实施与测量写回（§5.6）：发布的渠道多出两个本仓库之外的读者（Homebrew 的 tap、Nix 的 flake），各一个 PR，在新旧两种形态下都成立；`mcpp-release.json` 的模式 2 与它的六个读者；候选增加 Intel macOS 一行，bundle 的宿主由它自己的运行器给出；发布之前的读者对模式 1 的发布写明不做什么。D9 的链接在 Windows 上带上引擎旁的库（§10）；xlings#782 并入 xlings 的 PR（§5.14 第 9 项）；版本定为 2026.12.19.1 |
| 12 | 2026-12-19 | D28 的实施与测量：整文件锁只取 `flock` 会破坏 openkal 的契约，改为 Linux 上先取 OFD、再取 `flock`，修订 11 否定它的 NFS 理由不成立；macOS 经 CI 实测是一族锁，不改；mcpp 的锁与命令行上限经 `mcpplibs.os`，`src/native` 删除。§11 的次序改回先 xlings 后 mcpp：扫描的修正已随 mcpp 2026.12.18.1 发布 |
| 14 | 2026-12-19 | K1 的本地实测写回：经索引装上的 mcpp okb 在 2026.12.18.1 上启动不了，原因在 xlings 的入口与镜像（§5.14 第 10 项），修正并入 xlings 的 PR；索引的客户端下限随 okb 条目提到 2026.12.19.1（§5.6）；okb 以 `-o <文件>` 打出时的两处缺陷（§10） |
| 15 | 2026-12-20 | 本轮的版本统一为 2026.12.20.1（mcpp 与 xlings），并纳入 Windows ARM64（§11.1）：引擎给出三条路线的通用能力，缺的载荷进 xim-pkgindex，mcpp 自己的分发物走 openkal 的排布；复用车道第一次以达到下限的 xlings 运行，查出镜像形态读不到属主（V24），修正在 `mcpplibs.os` 0.4.16；Windows ARM64 上的实测（W-F10、W-F11）带来 openkal-image 0.8.3 与 openkal-platform 0.33.5（W6、W7）；CI 的单元测试归档由 bootstrap 写出，读者改为按文件系统比较成员名（V25） |
| 16 | 2026-12-23 | D5 修订：mcpp 自己使用的两个包与 `xlings.libxlings` 并列写出，即 `xlings.dots`（状态行的画面）与 `luban.git`（读取仓库）；提交与所钉的 xlings 一致。理由与边界见 [2026.12.23.1 的记录](2026-12-22-round-closing-and-ci-architecture-design.md) 第 13.1 节 |

## 1. 范围

一轮，每个仓库一个 PR，PR 内以提交作检查点。

| 组 | 内容 | 所在 |
|---|---|---|
| A | mcpp 不再取得并分发 xlings 二进制：机器上有 xlings 时复用它的 home，没有时经链入的 libxlings 管理自己的 registry；door 的角色各归其处，okrun 增加按名字启动 | §5.1 至 §5.4 |
| B | mcpp 以 ok 镜像发布：其他渠道一个带 okrun 的 openkal bundle，xlings 渠道一个 okb | §5.5、§5.6 |
| C | `mcpp.toml` 的 `[xlings]` 对 xlings 新的环境声明的适配 | §5.7 |
| D | 经路径到达的包的来源身份；头目录的系统属性；本轮分诊中成立的其余缺陷与需求 | §5.8 至 §5.10 |
| E | iOS 真机：引擎与插件里的功能 | §5.11 |
| 兼容 | 每一处旧读法与旧布局的去处 | §5.12 |
| F | provider home 的选择、mcpp 的作用域、版本差的规则 | §5.13 |
| G | xlings#780：2026.12.18.1 发布中发现的七项，随 xlings 的 PR | §5.14 |

不在本文内：LLVM 工具链自身作为 ok 镜像（mcpp#880）；镜像文件区的共享可执行映射，只在 V1 不达标时进入本轮；IDE 轨道；包自带索引（mcpp#1080 的 B，§14）。

## 2. 现状

下列各条读自两侧主干的代码、发布页与设计记录，第 17、18 条是本地测量。标「未测」的没有数字。

**xlings 一侧。**

1. xlings 2026.12.18.1 的发布物只有 `xlings-<版本>-openkal-bundle.tar.gz` 与 `xlings-<版本>.okb`。按宿主命名的归档已经取消。
2. 一个已安装的 home 里，`bin/xlings` 是 door：一个原生程序，三种角色（宿主的应答方、okrun、入口与 shim 的分发）。客户端是 store 里的 ok 镜像。door 是包 `xlings.door`。
3. 宿主之门的设计规定：没有提供者的地方，客户端对每个动词回答「不可用」并写明理由，调用方走可移植的路径或给出出路。door 对镜像不是必需的；它不在时少的是身份与提权的回答、带围栏的 hook，以及 shim 的分发。
4. libxlings 是包 `xlings.libxlings`，公开面 `libxlings.*` 共 12 个模块，`api_level = 1`。它在原生目标与 `<arch>-openkal` 上都构建。它不是 xlings 工作空间的成员，以路径被根包依赖。
5. libxlings 的依赖：11 个 `luban.*` 包以 git 提交取自 base，6 个同仓库的包以路径取得（其中 `home`、`ui` 以裸名写出），其余来自 mcpp-index，含渲染用的 `compat.ftxui`。
6. `api_level` 1 不含：创建 home、项目作用域、store 的回收与离线包、环境的描述、网络检查。规范把它们列为保留名。
7. `Home::open` 把 `XLINGS_HOME` 写进进程环境；一个进程一个 home；操作由库串行。
8. 需要 worker 的 hook：镜像里由 `XLINGS_DOOR` 指名的原生程序执行；原生构建里由本程序以 `__xpkg-worker` 重入，这个参数只在 xlings 的 `main` 里分发。
9. `xlings.toml` 第二版自 2026.12.15.1 生效：一个文件描述一个 SubOS，表的词表封闭（`[subos]`、`[dependencies]`、`[envs]`、`[policy]`、`[runners]`、`[bindings]`、`[[index]]`、`[extensions.<所有者>]`）；`[dependencies]` 取代 `[workspace]`，值是 xpkg 的约束语法；项目的变体是 `xlings.<名>.toml`；锁是 `xlings.lock`；只有 `.xlings.json` 的项目按兼容读法工作。
10. xlings#776：`install <包>@<版本>` 对一个已安装的版本写了声明而没有移动选择，shim 仍运行旧版本，`self doctor` 报告一致。
11. 记录的启动时间（Linux）：经 okrun 进入一个 okb 镜像约 7 ms，原生入口约 2 ms。macOS 与 Windows 未测。
12. 镜像的已知边界：没有伪终端、exec 替换、Unix socket；Windows 上按向量传参，`cmd /s /c` 的引号不保留；无终端时启动的子进程各有自己的控制台。

**mcpp 一侧。**

13. mcpp 对包管理的全部使用在端口 `mcpp.provider`（`Provider`、`Layout`）之后，适配器在 `src/provider/xlings/`，边界由 `check_provider_boundary.py` 检查。
14. 发布取 xlings 的方式：`release-build.yml` 与五个引导用的 workflow、action 按 `xlings-<版本>-<宿主>.tar.gz` 取包，把单个文件注入 `registry/bin/xlings`；`fallback/xlings_binary` 以 `copy_file` 复制单个文件。对 2026.12.17.1 起的 xlings，复制到的是一个没有镜像的 door（mcpp#1102 第 1 项）。
15. `mcpp pack --target openkal --mode self-contained --systems <系统> --pkg-format tar,okb` 已经产出带各系统 okrun 的树与 okb：每个系统的运行器是平台的载体，在该系统的行上从源码构建，不需要那个系统的 SDK，所以在一台机器上完成。
16. okrun 的命令行是运行器的一个函数，平台的载体与任何建在运行器之上的程序共用它；它写在 openkal 之上，不含系统的头。它运行一个镜像或 okb，`--argv0` 给出镜像被告知的启动名；镜像启动一个不是镜像的文件时，运行器按原样启动它。它今天不按自己被启动的名字做任何事。
16a. mcpp 的原生代码是 `src/native` 下 165 行；其余经 `mcpplibs.os`，它的 `env::self_command()` 在镜像里是 loader 与镜像两个词。构建规则里每个编译步骤启动 mcpp 一至三次。编译命令用 `-MMD`，系统头不进依赖文件。
17. **测量：git 依赖。** 以 `xlings.libxlings = { git = "…/xlings", tag = "v2026.12.18.1" }` 规划（mcpp 2026.12.13.2）：`dependency 'xlings.libxlings' resolved to package 'xlings'`。git 依赖按身份在仓库的根包与工作空间成员里找，libxlings 两者都不是。
18. **测量：依赖集合。** 一个工程同时声明 mcpp 自己的第三方依赖与 libxlings（以路径取 2026.12.18.1 的检出）：mcpp 今天的钉版下 `mcpplibs.mwrap.libc` 的 17.0.0 与 17.0.0.1 不可调和；把 `mcpplibs.cmdline` 升到 0.6.0、`mwrap.libc` 到 17.0.0.1、`mcpplibs.os` 到 0.4.14 之后规划通过，共 1,161 条编译命令。链接与运行未测。
19. `mcpp.toml` 的 `[xlings]`：`subos`、`archives`、已被取代的 `deps`、`[xlings.workspace]`、`[xlings.overrides]`，以及它们在 `[target.<选择器>]`、`[workspace]` 与 feature 下的形状。docs/23 的规则是：子表的名字与含义就是 xlings 项目文件的，mcpp 不做翻译。mcpp 把它物化为 `<工程>/.mcpp/.xlings.json`，即 xlings 现在只按兼容读法读的那种文件。
20. iOS：`aarch64-ios-sim` 与 `x86_64-ios-sim` 是 verified，运行器 `simctl-run` 来自 `xim:apple-simulator-tools`；`aarch64-ios` 是 preview，引擎能构建与链接。插件 `dist-apple` 自 0.11.0 起在真机的行上嵌入描述文件、以身份签名，并提供运行器 `devicectl-run`（`xim:apple-device-tools`）；插件的文档写明这条链路没有在真机上测过。
21. HuxerUI 的 iOS 真机支持走另一条路：Xcode 的外壳工程负责签名、归档与安装，构建阶段的脚本调用 `mcpp build --target aarch64-ios` 构建核心。它的脚本记下两处对 mcpp 的绕行：环境变量超过 512 项时 mcpp 启动不了程序，并报告为内存不足，所以脚本先清掉 Xcode 导出的五百多个设置；Xcode 导出的 iOS SDK 与部署目标会到达 mcpp 在这台 Mac 上编译构建程序的编译器。两处都读自该脚本的注释，未在 mcpp 一侧复现。
22. 复用另一个 home 已有机制：配置里的 `[xlings] upstream = ["~/.xlings"]` 把那个 home 作为上游，身份、版本与配方修订相同且完整的载荷以链接发布到 registry 的 store，不下载，也从不写上游。它要显式写出，缺省是不复用。上游必须属于当前用户或系统。归属已经按索引划分：mcpp 的索引与它们的载荷在 `~/.mcpp/indices` 与 `~/.mcpp/xpkgs`，`registry/` 下只有 provider 自己的索引、环境与 store。
23. 兼容的登记已有一处：`modules/manifest/src/compat/registry.cppm`、读取处的 `COMPAT(<id>)` 与 docs/51。引擎内部的兼容以 `COMPAT(internal:<主题>)` 标注，散在六个文件。

**复用与版本（两侧）。**

24. xlings 的项目作用域：状态在 home 之外（`<项目>/.xlings/`）；可以声明自己的 `[[index]]`，自己索引的数据与载荷在项目自己的目录里；home 的索引的包用 home 的 store。home SubOS 不能有自己的索引。home 的配置记着已知的项目（`knownProjects`），`remove` 判断一个版本是否在用时算上它们。
25. store 的回收读 home 的 SubOS、视图、依赖闭包与 `data/roots/<拥有者>/`，不读项目；`remove` 不读 root。root 是给「把 store 路径写进自己产出的程序」用的，规范以 mcpp 为例；mcpp 今天在自己的 registry 里登记，按最后使用时间过期（`mcpp cache gc --older-than`）。
26. xlings 的跨版本规则：新的客户端在一个 home 上第一次成功的改动之后运行升级步骤；home 的布局比客户端新时，客户端只读不写，并指向 home 自己的客户端；机器接口在 1.x 内只增，使用者探测能力而不比较版本。握手给出 `protocol_version`、`capabilities`、`features` 与 `home_layouts`。
27. libxlings 的规范：使用它的程序写与二进制相同的文件，格式向前走；操作报告的事件就是机器接口的词表，`DataEvent` 是接口记录的 JSON 文本，`xlings interface` 的 NDJSON 是其中一个观察者。
28. 接口 A 在 opensubos 里的定义是「环境的拥有者调内容的拥有者」；luban 对 xlings 的包操作走它，不链接。Luban 系统里用户的 xlings 是系统 store 的视图（`user_views`），需要管理员的操作以 `E_NEEDS_ROOT` 结束并带上命令（`needs_root`）。
29. mcpp 的适配器今天对 xlings 的每次调用给出 `XLINGS_HOME`、`XLINGS_PROJECT_DIR` 与 `XLINGS_ACTIVE_SUBOS`，home 是 registry；工程声明的环境已经是 registry 的一个项目作用域。适配器里按布局算路径的有 17 处，并直接读写项目的 `.xlings.json`。
30. 2026-10-16 在 Luban 系统里验证 mcpp 时，嵌在系统里的另一个 home（mcpp 的 registry）先后需要三处修正：没有嵌套命名空间时 worker 的围栏、声明了上游的 home 不再有系统层、借用的只读工具链的规格文件。

## 3. 目标形态

```
发布物                           安装后                                  运行时
──────────────────────────────  ─────────────────────────────────────  ─────────────────────────────
mcpp-<v>-openkal-bundle.tar.gz    <prefix>/bin/mcpp        启动器         okrun ──启动──▶ mcpp.oke
  bin/mcpp, bin/mcpp.exe          <prefix>/lib/<arch>/mcpp.oke                           ├─ mcpp 引擎
  lib/{x86_64,aarch64}/mcpp.oke   <prefix>/libexec/okrun/<os>-<arch>/                    └─ libxlings（链入）
  libexec/okrun/<os>-<arch>/                                                                    │
  mcpp-package.json               <MCPP_HOME>/registry/   xlings 的 home  ◀───────── 读写 ───────┘
mcpp-<v>.okb（两个架构的镜像）      bin/<入口>             同一个 okrun
                                  subos/<n>/bin/<程序>   okrun 的链接，各带一条启动记录
                                  data/, state/
```

一个镜像在每个系统上是同一份字节。bundle 里每个宿主只有 okrun。经 xlings 安装时用机器上已有的运行器，okb 不带原生程序。

上图是内置 provider 的情形：registry 是一个 xlings 的 home，由 libxlings 读写。它的入口是 okrun：环境里以名字提供的程序是指向 okrun 的链接，旁边各有一条启动记录，由库写出。每个宿主因此只有一个原生程序，mcpp 的任何地方都没有 door。door 独有的两项能力（宿主的应答、带围栏的 hook）在 mcpp 的 registry 里不可用，用到时报告。

机器上有 xlings 时，mcpp 不建 registry，复用那个 home：

```
mcpp（ok 镜像）
├─ 引擎
├─ 端口 mcpp.provider ── 一个适配器：映射与需求表
│     ├─ 进程外的传输，接口 A ──▶ 机器上的 xlings ──▶ 它的 home          provider = "xlings"
│     └─ 进程内的传输，libxlings ─────────────────▶ <MCPP_HOME>/registry  provider = "builtin"
└─ mcpp 的作用域（环境的声明与状态、mcpp 自己的索引与载荷）
      <MCPP_HOME>/scope/    <工程>/.mcpp/    <工程>/（环境由 xlings.toml 给出且复用时）
```

用哪一个在初始化时决定并写进配置（§5.13）。两种情形下 mcpp 的环境都是 provider home 之外的作用域；mcpp 从不改变那个 home 里任何一个 SubOS 的选择。

## 4. 决定

| 编号 | 决定 | 未采用的做法 | 状态 |
|---|---|---|---|
| D1 | **mcpp 的发布物是 ok 镜像的两种容器**：openkal bundle（GitHub 发布页、安装脚本、PyPI、AUR、镜像站）与 okb（xim-pkgindex）。原生目标保留为构建目标、开发构建与 CI 车道，不再发布 | 两种形态并存一个周期：四个宿主的构建、注入与校验全部保留 | 待评审 |
| D2 | **bundle 里每个宿主的原生程序是 okrun**，即平台的载体，由 `mcpp pack --mode self-contained --systems` 已有的机制构建。整个发布在一台 Linux 机器上完成 | bundle 带 xlings 的 door（修订 2）：door 要在三个系统上各自原生构建，mcpp 的发布因此依赖 xlings 的原生程序，并需要一个新键陈述它 | 已定 |
| D3 | **okrun 按名字启动，registry 的入口是 okrun**。okrun 以别的名字被启动时，读那个名字的启动记录并启动它指的镜像或原生程序（openkal-image 的通用能力，§5.2）。libxlings 创建 home 时接受一个运行器作入口，为环境里的程序写启动记录。入口的版本是 mcpp 钉的那一个：bundle 里带的，或经 xlings 安装时从索引取的同一版本 | 入口是索引里按宿主发布的 door（修订 3）：registry 因此带着 mcpp 用不到的角色，并多一次按宿主的下载；入口是「启动器加一个做分发的镜像」：每次经名字启动多一次镜像启动，且分发的逻辑仍要有人写 | 待评审 |
| D4 | **一个适配器，两种传输**。`src/provider/xlings/` 保留为端口的唯一实现：它按机器接口的记录工作，并持有一张需求表。进程外的传输是接口 A，对象是机器上的 xlings；进程内的传输是链入的 libxlings，对象是 mcpp 自己的 registry。`src/fallback/xlings_binary` 与取得、钉住一个 xlings 二进制的全部代码删除（§5.4） | 新写一个只用 libxlings 的适配器并删除接口 A 的一侧（修订 5）：复用的 home 就只能由链入的库去写，见 D24；两个适配器各写一遍映射：端口的每个问题有两份实现 | 已定 |
| D5 | **libxlings 以 git 依赖取得，`mcpp.toml` 只写它一个**：`xlings.libxlings = { git = "…/xlings", tag = "v<版本>" }`。`luban.*` 与 xlings 自己的库包是它的传递依赖，mcpp 不指名（修订 16：mcpp 自己使用的 `xlings.dots` 与 `luban.git` 除外）。xlings 把 libxlings 列为工作空间成员，使它可以按身份到达 | 进 mcpp-index（修订 2）：要给 base 定版本并新增约二十个条目；为 git 依赖加子目录的键：docs/05 已说明旧客户端会忽略它而构建根包 | 已定 |
| D6 | **libxlings 补全 mcpp 的端口用到的操作**，形状按 libxlings 的规则设计，不按 mcpp 的端口设计；每组以 `features` 的一个词发布，`api_level` 不升；mcpp 的流程用到的每个操作在机器接口里有同一份记录的能力 | 给 mcpp 开一个通用的 `call(操作名, JSON)`：把机器接口搬进库面 | 待评审 |
| D7 | **libxlings 不改使用者的进程环境**：home 是值，库启动的程序各自陈述环境 | 由 mcpp 在每次启动子进程时清除 `XLINGS_HOME`：使用者替库守它的不变量 | 待评审 |
| D8 | **worker 与 door 都由值给出**：worker 的入口是公开模块 `libxlings.worker`，使用者在 `main` 的开头交给它；有没有 door、它在哪里，是打开 home 时的一个值，不读 `XLINGS_DOOR`。mcpp 打开 registry 时给出「没有」，两个渠道一样。复用的 home 有它自己的 door，那是 xlings 的，mcpp 不经手 | 运行本镜像的程序恰好是 door 时就用它：经 xlings 安装的 mcpp 与经 bundle 安装的 mcpp 能力不同，同一个工程在两台机器上一个能建一个被拒 | 待评审 |
| D9 | **引擎启动自己用 `self_command()`**；构建规则经构建目录的引擎链接启动引擎，镜像形态下链接是运行器加启动记录（§5.5 第 2 条）。每步的开销有预算（V1）；超出时把每步的动词分到同一个包的第二个程序 `mcpp-step` | 不设预算：镜像的启动成本乘以步骤数，回归只能事后发现；规则里写运行器与镜像两个词：运行器每次升级都改动全部命令，整体重新编译 | 已定（V1 实测在预算内，不需要 `mcpp-step`） |
| D10 | **`mcpp.toml` 的 `[xlings]` 沿用 `xlings.toml` 的词**：表名 `[xlings.dependencies]`，值是 xpkg 的约束语法；`[xlings.workspace]` 是同一张表的早先名字，继续读，不设移除期；一个清单里只用其中一个名字 | 只留 `workspace`：mcpp 的词停在 xlings 已经放弃的名字上；弃用 `workspace`：索引里依赖的清单消费方改不了 | 已定 |
| D11 | **环境可以由一个 `xlings.toml` 给出**：`[xlings] subos = { path = "xlings.toml" }`，工程的环境就是那个文件声明的 SubOS。mcpp 读它与它的锁，从不写它们 | 发现根目录有 `xlings.toml` 就自动采用：没写进 `mcpp.toml` 的东西改变了构建；把 `[envs]`、`[policy]`、`[runners]` 逐张搬进 `mcpp.toml`：两份词表 | 已定 |
| D12 | **经路径到达的包，来源身份是容器加容器内的相对路径**。容器有三种：工作空间、git 仓库的一个提交、索引归档的一个 sha256 | 让 provider 把同一归档只解包一份：store 的布局是 xlings 的，且不解决 git 与工作空间的同类问题 | 待评审 |
| D13 | **包的继承对它自己的工作空间解析**，无论它从哪里被到达 | 只对构建程序的图补一条特例 | 待评审 |
| D14 | **依赖的键就是它的身份**：键与该处清单声明的身份不同时，两个同名包并存则拒绝，否则走弃用登记 | 一律立即拒绝：现有工程当场不能构建 | 待评审 |
| D15 | **构建程序的输出目录进入该包的实例摘要**，摘要里的图文档只取该包自己的闭包 | 只收窄图文档：覆盖仍可能发生 | 待评审 |
| D16 | **`[defines.<宏>]` 的值域可以含「未定义」**，写作 `false` | 新键 `optional = true`；无值的存在性宏 | 待评审 |
| D17 | **头目录的系统属性由来源决定，不由键决定**：层的供给者的头目录、索引与 git 依赖的接口头目录以系统头的方式进入消费方；路径依赖与工作空间成员的保持 `-I`（§5.9） | `system_include_dirs` 或条目级标记：让被依赖方替消费方决定诊断，且可以写在路径包上，那里它会让头文件的改动不再触发重编 | 待评审 |
| D18 | **项目索引可以声明为覆盖**：`[indices] <名> = { path = "…", overlay = true }` | 两边都有则拒绝；包自带索引 | 待评审 |
| D19 | **iOS 真机：引擎提供通用能力，实现在插件，本轮把功能做全，真机上的验证不在本轮**。引擎一侧是行、SDK 的定位、部署目标、运行器与包格式的接缝，以及本轮修正的两处；bundle、签名、描述文件、`.ipa`、安装与启动在插件 `dist-apple` 与它的工具包（§5.11） | 把签名与 `devicectl` 做进引擎：工具的知识进入核心；等有真机再做功能：两种用法今天都被引擎一侧的问题挡着 | 已定 |
| D20 | **兼容集中在 `compat`**：登记过的读法不变；内部兼容进新的 `src/compat/`，现有八处记入只减不增的基线 | 把登记过的读法也搬进目录 | 待评审 |
| D21 | **一个仓库一个 PR，发布的先后由钉版闭合**（§11） | 让一个 PR 用另一个仓库未发布的版本产出发布物 | 待评审 |
| D22 | **provider home 是一个值，在初始化时决定并写进配置**：机器上有满足需求的 xlings 时是它的 home（`provider = "xlings"`），否则是 mcpp 自己的 registry（`provider = "builtin"`）。之后只有改配置才变；每次运行只核对记录的 provider 仍可用，不可用是错误，不是退路（§5.13） | 每次运行检测（修订 5）：后来装上的 xlings 会无声地改变载荷的位置；缺省把用户的 home 作上游（修订 5）：复用的只有文件，且在 Luban 系统里 mcpp 仍是嵌在系统里的另一个 home；运行时退回内置：同一个工程的工具链换了路径而没有人决定 | 已定 |
| D23 | **mcpp 的环境是 provider home 之外的作用域**，形状是 xlings 的项目作用域：机器级的一个在 mcpp 的 home 里，工程级的在工程里。mcpp 不使用 provider home 的 home SubOS，不改变其中任何一个的选择。状态属于写它的 home：`xlings.toml` 给出的环境在复用时与 xlings 的命令共用 `<工程>/.xlings/`，内置时在 `<工程>/.mcpp/` 下（§5.7、§5.13） | 在用户的 home 里建一个名为 mcpp 的 home SubOS：home SubOS 不能有自己的索引，`remove --all-subos` 会把它的登记一并摘掉，多个 mcpp home 落进同一个；状态一律放在 `.mcpp` 下（修订 5）：复用时同一个环境有两份状态 | 已定 |
| D24 | **一个 home 只由它的拥有者的那个版本写**。用户的 xlings home 由它自己的 xlings 写，registry 由链入的 libxlings 写，两者不交叉。mcpp 对复用的 xlings 的要求是一张能力表（接口的能力、`features`、认识的布局），按握手核对，不比较版本；mcpp 不读也不写 xlings 的状态文件（§5.13） | 链入的 libxlings 直接写用户的 home：按 xlings 自己的规则，较新的库会升级那个 home，较旧的库只能读；权限、域与围栏在客户端与 door 里，链入的库没有 | 已定 |
| D25 | **复用的 home 出问题时：缺失的自动补，损坏的点名并给出命令，任何时候都能切到独立的 home**。mcpp 自动修复的只有两类：一次普通的安装请求能补上的，与 mcpp 自己拥有的派生状态。它不替用户修那个 home，只把 xlings 给的修复命令原样写出。兜底的 `provider = "builtin"` 不读机器上的 xlings 的任何东西（§5.13） | 由 mcpp 运行 `xlings self doctor --fix`：改写一个它不拥有的 home 的环境状态；出问题时自动切到内置：见 D22 | 已定 |
| D26 | **模块包装只取集合 `mcpplibs.mwrap`**，每个库一个 feature：mcpp 的 `libc`、`zlib`、`zstd`、`xz`，libxlings 的 `libc`、`libarchive`，base 的 `luban.archive` 的 `libarchive`。同一个图不能同时含集合的模块与同名的旧包，所以链入 libxlings 的图里三处一起迁；base 因此有一个 PR | 只迁 mcpp 自己：链入 libxlings 时 `mcpplibs.mwrap.libc` 有两个包，加载被拒（集合的文档 §The simple official repositories moved in）；保留旧包：它们已归档，新的修正只进集合 | 已定 |
| D27 | **启动名由平台的运行器陈述**：运行器表的键 `argv0`（`["--argv0={}"]`，`{}` 是名字）随 `cmd` 一起替换；包的启动器把它放在运行器的程序之后，POSIX 的以 `"$0"`，Windows 的以自己的 `argv[0]`；`mcpp-package.json` 的 `launch.argv0` 记下它，合并时重建启动器 | 引擎写出 `--argv0`（修订 7）：引擎指名了 okrun 的选项；`cmd` 里的占位符 `{argv0}`：旧引擎读到新平台时把它原样交给运行器，镜像被告知的名字是 `{argv0}`，而未知键只是一行警告 | 已定 |
| D28 | **整文件锁也取宿主的另一族锁**：openkal-linux 的 `kal_fs_lock` 在起点与长度为零（整个文件）时先取 OFD 记录锁，再取 `flock`，两者都由打开的文件描述持有、互不拒绝，`kal_fs_unlock` 对整个文件同时释放两者；区间仍只取记录锁。另一个程序持有 `flock` 时，已取的记录锁交还，回答 `kal_err_again`；取不到 `flock` 的卷或约束之下保留记录锁，即此前的回答（openkal-linux 0.28.2）。macOS 不改：openkal-macos 的 OFD 锁与 `flock` 是一族，整文件锁两个次序都排斥 `flock`，区间也与 `flock` 冲突（macOS 15 的 CI 实测，测试留在 openkal-macos）。Windows 上整文件锁的区间含较早的 mcpp 锁的第一个字节。mcpp 的锁在每个目标上都是 `mcpplibs.os` 的 `fs::lock`，`src/native` 整体删除（命令行长度的上限同样改为运行期问宿主）。原因（实施 M10 时实测）：Linux 上 `flock` 与 OFD 锁双向互不排斥，openkal-linux 只取 OFD，镜像形态的程序与宿主上用 `flock` 的程序（mcpp 已发布的原生、xlings 的 base `FileLock`）同时持有一个锁文件。镜像的锁由运行它的 okrun 里的实现提供，原生程序经 `mcpplibs.os` 的版本范围取到同一实现，所以修正落在实现里，经 okrun 与平台的一次补丁到达所有镜像，镜像不必重建。性能：整文件锁多一次系统调用，区间锁不变 | 整文件只取 `flock`（修订 11 的写法）：整文件锁与另一个 `kal_file` 的区间锁不再互斥，破坏 openkal 的契约；C 库之上 `fcntl` 的整文件锁也落到这里，不再排斥宿主上用 `fcntl` 的程序。给 `kal_fs_lock` 加一个「宿主整文件锁」的标志：已有镜像要重建才得到修正，且把只有 Linux 才有的区分写进可移植的接口。只改 mcpp：镜像里取不到 `flock`，xlings 的缺口不变。修订 11 以「NFS 上同一进程自锁」否定两者都取：那只对持有者是进程的经典 POSIX 锁成立，OFD 与 `flock` 的持有者都是打开的文件描述（内核源码：NFS 上模拟 `flock` 的记录锁也以它为持有者，未在 NFS 上实测） | 已定 |

## 5. 设计

### 5.1 libxlings 的公开面（xlings 的 PR）

mcpp 的端口用到而 `api_level` 1 没有的，按用途分为七组。操作名与形状由 xlings 的 PR 按 libxlings 规范 §2 确定；本文只规定充分性：mcpp 进程内的传输只 import `libxlings.*`，且下表每一组在机器接口里有同一份记录的能力（第 7 条）。内置的 registry 用到全部七组；复用的 home 只用到作用域、载荷状态、环境与网络四组，其余属于那个 home 的拥有者（§5.13）。

| 组 | mcpp 的端口 | 需要的能力 | `features` 的词 |
|---|---|---|---|
| home | `ensure_initialized`、`seed`、`own_indices`、`initialized` | 创建一个 home，入口可以是一个运行器（D3）；把旧格式带到当前格式 | `home.create`、`home.upgrade`、`home.runner_entry` |
| 作用域 | `Location::projectDir`、`project_home`、`environment` | 由一个声明文件得到项目的作用域，状态目录可以另行给出（第 8 条）；创建环境；安装而不激活（第 9 条） | `scope.project` |
| 载荷状态 | `status`、`not_current` | 一组引用各自的状态与打包修订 | `resolve.status` |
| store | `collect_store`、`duplicates`、`link_to_upstream`、`set_upstreams`、`download_to`、`install_from` | 回收、去重、上游、离线包的写与读 | `store.collect`、`store.upstreams`、`store.bundle` |
| 索引 | `adopt_index_snapshot`、`set_mirror`、`mirror`、各 `*_index_status` | 采用一个快照、镜像的读写、新鲜度 | `index.adopt`、`index.mirror` |
| 环境 | `runtime_info`、`sysroot`、`bin_dir`、`description`、`pin_runtime` | 一个作用域的运行时描述、声明的变量与它的锁是否满足声明 | `environment.info` |
| 网络 | `check_network`、`probe_url`、`network_endpoints` | 连通性检查 | `network.check` |

另有十条不属于新操作的要求：

1. **成为工作空间成员（D5）。** `libxlings` 进 `[workspace] members`；清单里两处裸名的路径依赖（`home`、`ui`）改为完整身份。
2. **进程环境不变（D7）。** `Home::open` 与每个操作不写使用者进程的环境变量。mcpp 的子进程继承 mcpp 的环境；一个被写进去的 `XLINGS_HOME` 会让被测程序里的 xlings 指向 registry。
3. **worker 与 door（D8）。** 新增公开模块 `libxlings.worker`：`claims(argv)` 与 `run(argv)`；xlings 的 `main` 改用它。库里读 `XLINGS_DOOR` 的一处改为读打开 home 时给出的值。没有 door 时，需要围栏的 hook 与宿主的应答各自回答「不可用」，这是宿主之门的设计已经规定的路径。
4. **不打印，不带渲染。** 从公开操作可达的直接写终端的调用改为事件（V5）。库的清单不再依赖渲染的包（`ui`、`compat.ftxui`）：它们随二进制。
5. **约束只有一个解析器。** xpkg 的约束语法在公开面可用（`libxlings.package`），mcpp 读 `[xlings.dependencies]` 的值时调用它，不再自己解释前缀。
6. **xlings#776。** `install` 判断「已经是这个版本」时比较存下的选择，不比较叠加了待写声明的有效视图；`self doctor` 报告声明与选择不一致；e2e 覆盖在两个已安装的版本间来回安装。mcpp 的工程在两个已装版本之间切换工具时走的正是这条路径，所以使用者测试含这一段。
7. **库与接口同词表。** libxlings 的规范已经规定操作的事件就是机器接口的记录。本轮把它变成可检查的：使用者测试的流程以进程内与 `xlings interface` 两种方式各跑一遍，比较记录的种类与字段；mcpp 的流程用到而接口没有的能力补上，各以 `features` 的一个词发布。
8. **项目作用域的位置是值。** 声明文件与状态目录分别给出；不给状态目录时是规范的 `<项目>/.xlings/`。只有进程内需要另给（§5.7 的位置规则）。
9. **安装而不激活，按路径查询。** 把一个版本装进一个作用域而不成为它的激活版本，并得到载荷的路径；两种传输都要有。mcpp 同时使用一个包的多个版本，从不经激活寻址。
10. **作用域自己的索引可以陈述数据目录与 store。** `.xlings.json` 的 `index_repos` 今天能（`index_dir`、`index_store`）；`xlings.toml` 的 `[[index]]` 要能陈述同样的两项，mcpp 生成的声明才不必回到兼容读法的文件。

入口是运行器的 home（只用于内置的 registry）：库为一个作用域的每个登记的程序写一条启动记录（目标、前置的参数、环境），并把名字做成指向运行器的链接；记录由 shim 记录导出，两者同时更新。这样的 home 里以 `xlings` 的名字没有程序，home 记下它由哪个程序管理。xlings 自己的 home 仍以 door 为入口，按工作目录选择项目的那部分分发留在 door 里；door 是否也改用启动记录由 xlings 决定，不是本文的要求。

使用者测试 `tests/libxlings` 扩为 mcpp 的流程，并在镜像形态下由 okrun 运行一遍（V3）。

### 5.2 door 的角色与 okrun

door 是「运行器加三样东西」。逐项看哪一样是通用的，通用的归 okrun，其余留在原处。

| door 做的事 | 通用吗 | 归属 | mcpp 的 registry 需要吗 |
|---|---|---|---|
| 运行一个镜像 | 是 | okrun，本来就是 | 需要 |
| 以别的名字被启动时，启动那个名字对应的程序，带上参数、环境与启动名 | 是：这是一个启动器。今天它在 okrun 之外被写了三遍：mcpp 打包生成的 POSIX 脚本、打包时另行构建的 Windows 启动器、door 的分发 | okrun：按名字启动 | 需要：环境的 `bin` 里以名字提供程序 |
| 按工作目录与进入的 SubOS 选择用哪个项目的记录 | 否：xlings 的语义 | door | 不需要：mcpp 为每个子进程显式组成 `PATH`，目录已经指定了作用域 |
| 宿主的应答：身份、所有者、提权、外部程序的表 | 否：openkal 的规范不定义它们（SPEC 12.2），协议是 base 的 | door | 不需要：registry 属于用户，mcpp 不提权 |
| 带围栏的 hook worker | 否：沙箱是 SubOS 的，且按系统各不相同 | door | 通常不需要：registry 不声明策略；声明了策略的环境见下 |

**okrun 的新能力（openkal-image 的 PR）。** okrun 以不是自己的名字被启动时，在它所在的目录找那个名字的启动记录：

- 记录陈述一个目标（一个镜像，路径里可以有 `${arch}`；或一个原生程序）、前置的参数、对环境的设置与前置。相对路径从记录所在的目录起算。
- 目标是镜像时按 `--argv0=<启动名>` 运行它；是原生程序时按原样启动它，启动名作为它的第一个参数。两条路径都是运行器已有的（§2 第 16 条）。
- 目标的退出状态是 okrun 的退出状态，请求结束的信号传给目标；系统允许一个程序把自己换成另一个时，okrun 对原生目标这样做，不留在中间。
- 名字是链接，或在做不了链接的地方是副本（Windows 上不提权时）：两种都认。
- 没有记录、记录读不了或目标不在：拒绝，写出记录的路径与缺什么。以自己的名字被启动时，行为与今天完全相同。
- 记录的格式属于 openkal-image，写进它的文档；它不含 xlings 或 mcpp 的词。
- **原型定下的（openkal-image 0.8.1，docs/names.md）。** 记录是名字所在目录里的 `<名字>.okrun`，每个名字一个文件，写入者替换一个名字的记录不读写别的；名字去掉系统给程序的后缀（Windows 的 `.exe`）。名字所在的目录：参数零带目录时是那个目录；Windows 上是被启动的文件（`kal_env_image` 就是副本本身）；其余系统上实现给出的是链接解析到的文件，即运行器自己，所以按 `PATH` 的先后找第一个含该名字的目录，与启动者的查找相同。记录是逐行的词与值：`image`、`program`、`arg`、`set`、`prepend`；不认识的词拒绝整条记录。带 `set` 或 `prepend` 的镜像由重新启动的运行器带着这些值进入（openkal 的环境是程序启动时的那一份），其余镜像在本进程里运行。**只有存在记录时才按名字启动**：没有记录的名字就是 okrun 自己的命令行，xlings 的 door 只在名字是 `okrun` 或带 okrun 的选项时调用 `okrun_main`，不受影响。理由：一处规则对链接与副本都成立，而以「名字与运行器自己的文件名不同」判定在 Windows 的副本上不成立。

这项能力放在「运行器的函数」里，所以平台的载体与建在运行器之上的程序都得到它。

**不交给 okrun 的，以及为什么。** 身份、所有者与提权不进运行器：openkal 有意不定义它们，把它们放进运行器等于让镜像格式的运行器依赖一个产品的协议。若它们将来成为通用能力，位置是 openkal 的一个可选接口（镜像弱引用、运行器可以不提供，与密钥库和通道今天的做法相同），那是规范的事，不在本轮。沙箱同理。

**内置的 registry 因此少了什么。** 两种情形，各有报告；复用的 home 有它自己的 door，不在此列：

- 工程以 `subos = { path }` 指向的 `xlings.toml` 声明了 `[policy]`：复用时，那个环境里的程序经 xlings 的入口启动，策略由它处理，与在 shell 里经 xlings 启动相同（V16 核对）。内置时 mcpp 暂不支持策略：构建照常进行，那个环境的程序不受约束地启动，每次构建以 `diag::degraded()` 报告一次，写明文件、未强制的是什么、以及受约束地进入这个环境要用 xlings 自己。`--strict` 下它与其他降级一样成为错误。`mcpp.toml` 自己没有策略的表。
- 一个 hook 需要 worker（只读的载荷、要提权的步骤）：该次安装失败或该步骤不执行，写出原因。

**不采用：用按名字启动替换打包的两个启动器。** 一棵树要服务多个宿主，POSIX 的 `bin/<名>` 必须先选系统与架构，那一步仍是脚本；不带运行器的包里没有 okrun 可以放在 `bin/`，Windows 的启动器程序仍然需要。只在一部分形态下替换会留下两条路径。启动器保持今天的形状，只补上启动名（mcpp#1090）。

### 5.3 mcpp 的依赖

```toml
[dependencies]
xlings.libxlings = { git = "https://github.com/openxlings/xlings", tag = "v<版本>" }
```

随之对齐依赖（§2 第 18 条，D26）：

```toml
mcpplibs.cmdline = { version = "0.6.0", features = ["agent-skills"] }
mcpplibs.mwrap   = { version = "<集合的版本>", features = ["libc", "zlib", "zstd", "xz"] }
mcpplibs.os      = "0.4.15"
```

`modules/` 下的清单与启动器的 `kLauncherOs` 同步；`modules/log` 只取 `libc`。集合的 `libc` 迁自 `libc-m` 的 17.0.0.1，所以 §2 第 18 条测到的 17.0.0 与 17.0.0.1 之争随旧包一起消失。libxlings 的 `mwrap.libc` 与 `mwrap.libarchive`、base 的 `luban.archive` 的 `mwrap.libarchive` 同时改为集合的 feature（X1、B1），否则链入 libxlings 的图里同名模块来自两个包。`mcpplibs.xpkg` 0.0.77 依赖旧的 `mwrap.lua`：集合的 `lua` 不在这个图里打开，两者不冲突；它随 libxpkg 下一次发布迁移，不挡本轮。

`mcpplibs.os` 0.4.14 建在 openkal 0.27 上，启动器建在 mcpp 默认的 openkal 平台上，所以默认平台同时升到 openkal 0.27 的一组（0.33.x，I3 发布后是带按名字启动的那一版）；openkal 0.27.1 要求 mcpp ≥ 2026.12.13.1，`.xlings.json` 的自举钉版因此从 2026.12.12.1 升到 2026.12.13.2（已发布、已入索引）。实测：GCC `--strict` 全量构建通过。0.4.15 只改 `exec` 在不替换映像处的行为（V4），openkal 与平台不变。

代价有两条，都写进 docs/90。从源码构建 mcpp 需要能访问 xlings 与 base 两个仓库，国内的自举车道要确认可达（V11）。mcpp 的编译单元增加约一千一百个，CI 时间的变化在探测 PR 里测。

### 5.4 mcpp 的适配器

端口 `mcpp.provider` 不变。它的实现仍是一个，分三层：

| 层 | 内容 | 两种传输共用吗 |
|---|---|---|
| 映射 | 端口的问题与 xlings 的操作、记录之间的对应；事件转成端口的事件类型 | 共用，只写一份 |
| 需求表 | mcpp 用到的能力、`features` 与它认识的布局，一张数据表 | 共用；进程外按握手核对，进程内在编译期核对 |
| 传输 | 进程外：启动机器上的 xlings 的 `interface`，读 NDJSON。进程内：调用 libxlings 的操作，观察者收到的 `DataEvent` 是同一份记录 | 各一份 |

- **用哪种传输** 由 provider 的值决定（D22），一个进程只用一种。
- **home 级的操作** 在两种 provider 下的归属见 §5.13。不属于 mcpp 的，适配器给出拒绝并带上 xlings 一侧的命令。
- **布局与状态文件。** 适配器里按布局算路径的 17 处分为两类：store 里一个载荷在哪里，由 `Layout` 的纯函数按握手给出的布局回答；一个作用域的 `bin`、运行时与 sysroot 改为问 provider（`environment.info`）。适配器不再读写 `.xlings.json`：声明由 mcpp 生成为 `xlings.toml`，状态只由 provider 读写（D24）。
- **mcpp#1081** 的答案在这里：运行时的搜索目录取自「载荷装进的那个作用域」的 `environment.info`，链接的 `RUNPATH` 与构建后的校验用同一个值。
- **握手** `ProviderInfo` 保留：进程外来自 `interface --version`，进程内来自编译期的 `libxlings::release()`、`api_level` 与 `features`。不满足需求表只在进程外可能发生。
- **钉版** `kXlingsVersion` 删除：mcpp 不再取得任何 xlings 程序，对它的要求是需求表，不是一个版本。
- **状态锁** `kStateTurn` 删除：进程内由库取 home 的状态锁，进程外由 xlings 自己取。前提是 V16 里并发的两次构建各装一个包的用例通过；不通过则这把锁保留，只守 mcpp 自己的作用域。
- **取消与超时。** 进程内接 `Call::cancel`；进程外保持今天的做法。
- **`main`** 的开头：`libxlings::worker::claims(argv)` 为真则交给它。边界检查的允许清单：`libxlings.*` 只出现在进程内的传输与这一行。
- **不成立时**（V17）。映射分不出共用的一层，则端口后面是两个适配器，共用同一套一致性测试；端口与本文其余部分不变。

### 5.5 mcpp 作为镜像

1. **目标。** `mcpp.toml` 增加 openkal 两个三元组的工具链行；mcpp 没有按系统选择的源文件：锁是 `mcpplibs.os` 的 `fs::lock`（D28），命令行长度的上限在运行期问宿主，原生与镜像同一份代码。内置默认平台升到当前的 openkal 家族。
2. **启动自己（D9）。** `self_exe_path()` 的调用分为两类：要一个文件的保持（引擎的身份、所在的 store、发行版的判断）；要一个命令的改用 `mcpp::invocation::self_command()`（嵌套的 `mcpp pack`）。构建规则不直接写这个命令：规则里的 `$mcpp` 是构建目录里的引擎链接，镜像形态下这个链接是运行器，镜像以 `mcpp.oke` 放在旁边，运行器的启动记录 `mcpp.okrun` 写明它（D3 的同一机制），所以两种形态的规则逐字相同，运行器的路径变化也不改动命令；`${mcpp.self}` 同样是这个链接。
3. **预算（V1）。** 不达标时采用 `mcpp-step`：五个每步的动词移到同一个包的第二个程序，它不链接规划、解析与包管理。
4. **Windows 的命令行（V2）。** 不成立处是 openkal-windows 的缺陷，按家族的发布顺序修正，不在引擎里绕。
5. **终端与中断（V4）。** 进度界面只用 `mcpplibs.os` 的终端接口；子进程的结束由引擎自己传达。
6. **宿主的工具。** `xcrun`、`codesign`、`vswhere`、`git` 等经进程层启动，各有一个镜像车道的用例。
7. **入口。** 复用的 home 的入口是 xlings 的，mcpp 不经手。内置的 registry 的入口是 mcpp 钉的 `openkal-tools` 的 okrun 在 registry 里的副本。bundle 的安装直接有它；经 xlings 安装时，它与 ninja、patchelf 一样是 mcpp 经 provider 备齐的钉版工具。
8. **开发构建。** `mcpp build` 在宿主上仍是原生程序，链接同一个 libxlings；它的 registry 的入口同样是那个钉版的 okrun。

### 5.6 发布与渠道

**发布物。** `mcpp-<版本>-openkal-bundle.tar.gz`、`mcpp-<版本>.okb`、各自的 `.sha256`、`install.sh`、源码归档、`SHA256SUMS`、`mcpp-release.json`。

**流水线。** 四段：版本；`mcpp pack --target openkal --mode self-contained --systems linux,macos,windows --pkg-format tar,okb`（一台 Linux 机器）；四个宿主上的候选验证（bundle 的安装脚本、okb 经 xlings 的安装、从上一个发布升级，各跑冒烟与自构建）；上传、镜像站与索引的 PR。今天四个宿主各自的完整构建与注入不再存在。

启动器的启动名（mcpp#1090，D27）：平台的运行器陈述 `argv0 = ["--argv0={}"]`，包的启动器把它放在运行器的程序之后，POSIX 的以 `"$0"`（经链接启动时是链接的名字），Windows 的以自己的 `argv[0]`；`mcpp run` 与 `mcpp test` 按路径启动产物，不用它。openkal-platform 在 I3 的版本里陈述它；旧版 mcpp 读到这个键时写一行「不是运行器的键（忽略）」，启动器照旧，不会把占位符交给运行器。

**渠道。**

| 渠道 | 今天 | 本轮之后 |
|---|---|---|
| xim-pkgindex 的 `mcpp` | 每个平台一个归档 | okb；每个平台表一个条目，GLOBAL 与 CN 两个地址，bundle 在该系统上运行的每个架构同一份摘要（xlings 的发布为 `xim:xlings` 写的形状），由发布的 `index_pr.py` 从封存的清单写出；recipe 把它存为 `mcpp.okb`，以 `format = "ok"` 登记，读不了这种条目的客户端得到一句「先更新 xlings」；同一个 PR 把索引的客户端下限提到 xlings 2026.12.19.1：2026.12.18.1 读得了条目，却启动不了 xlings 以外的 ok 程序（§5.14 第 10 项），它也不满足 mcpp 的需求表 |
| 安装脚本 | 按宿主取归档，内含 xlings | 取 bundle（版本名或无版本的别名），校验 sidecar，展开到 `~/.mcpp`；Linux 与 macOS 的两种架构；此前的版本仍取它的归档 |
| Windows | 经 xlings | 经 xlings；bundle 可手工展开（`bin/mcpp.exe` 是启动器） |
| PyPI | 每个平台一个 wheel | 每个 bundle 宿主一个 wheel，由 bundle 裁出：该宿主的 okrun、该架构的镜像与启动 okrun 的 Python 启动器；macOS 的标记取运行器自己写的最低版本 |
| AUR `mcpp-bin` | 取 Linux 归档 | 取 bundle，装入启动器、该架构的镜像与 Linux 的 okrun；`mcpp-git` 不再随包带 xlings；`mcpp-m` 按发布的源码包构建，它的版本与摘要随 Z2 前移 |
| Homebrew（`mcpp-community/homebrew-mcpp`） | 三个平台归档 | 取 bundle，只装本机运行的三样；更新脚本按发布的形态写出 formula 的发布块，`install` 两种树都接受 |
| Nix（`mcpp-community/nix-mcpp`） | 读清单模式 1 的三个归档 | 读模式 1 与 2；模式 2 装 bundle 中本系统的三样，flake 的系统由 bundle 的宿主给出（增加 x86_64-darwin） |
| 镜像站 | 四个归档 | bundle 与 okb，各带 sidecar |
| 自举与 CI | 按宿主取归档与 xlings | 取发布物的各处先取 bundle、没有时取归档（`install_pinned_mcpp.sh`、升级车道、Termux 车道）；全新安装车道用 xlings 2026.12.19.1（索引的客户端下限之上）并增加 `install.sh` 一条；`check_version_pins.sh` 的 xlings 模式已删除 |

经 xlings 安装的 mcpp 在初始化时复用安装它的那个 home（§5.13）；索引的下限同时不低于满足 mcpp 需求表的第一个 xlings，所以这条渠道上不会出现「xlings 太旧」。经 bundle 安装的 mcpp 在机器上有满足需求的 xlings 时同样复用，否则用内置的 registry。

**`mcpp-release.json` 的模式 2。** 每个资产一行，`form` 为 `bundle` 或 `okb`，两者都必需；bundle 一行另有 `hosts`（它带运行器的 `<os>-<arch>`）与 `arches`（它带镜像的架构），由生成器从归档本身读出。读者以此为准而不各自写死宿主：PyPI 的 wheel、Nix 的系统、AUR 的架构检查、索引的条目都由 `hosts` 推出。模式 1 的读者有六个，不是三个：本仓库的生成器、`notify_packages.py`、`index_pr.py`、PyPI 的构建器、AUR 的渲染器，与 Nix 的 flake；Homebrew 读 sidecar，不读清单。本仓库的五个随本 PR 改为只读模式 2；两个下游仓库各一个 PR，两种模式都读，在本次发布之前合入，发布后的自动更新把它们推到新形态。

**发布之前的读者。** 本 PR 合入后、下一个发布之前，最新的发布仍是模式 1。PyPI 的拉取请求检查此时只跑构建器的契约测试，并以一条说明写明不构建 wheel；AUR 的定时对账把它报告为「最新的发布早于 bundle，已发布的包不变」的无操作。两者在发布事件上对模式 1 都是错误，不是退路。

**宿主。** bundle 带五个宿主的运行器：Linux 与 macOS 的两种架构、Windows 的 x86_64；Intel macOS 的运行器是平台服务的 planned 行所构建的（docs/10）。候选因此在五个宿主上运行，Intel macOS 用 `macos-15-intel`；它与 Windows 没有此前发布可升级。Intel macOS 不是构建宿主（docs/21；索引里没有它的工具链、ninja 与 okrun，候选实测「ninja missing」），那里的候选启动 bundle、运行 okb 并核对渠道，不构建工程（实施时改定）。目标矩阵不扫描 Intel macOS，它的检查以 `UNSCANNED` 写明这一例外，其余宿主仍要求「发布的与扫描的是同一组」。

### 5.7 `mcpp.toml` 的 `[xlings]`

docs/23 的规则保持：`[xlings]` 是 mcpp 对 xlings 项目机制的表面，子表的名字与含义就是 xlings 的文件的。xlings 的文件换了一版，这张表面随它。

| 写法 | 含义 | 状态 |
|---|---|---|
| `[xlings.dependencies]` | 这个工程的环境里有什么，即 `xlings.toml` 的 `[dependencies]`。值是约束（`"16.1.0"`、`"16"`、`"^4"`、`">=16 <17"`）、按平台的表，或带 `when`、`provision` 的表 | 新增，规范名 |
| `[xlings.workspace]` | 同一张表的早先名字，条目与含义不变 | 保留，不设移除期 |
| `[target.<选择器>.xlings.dependencies]`、`[workspace.xlings.dependencies]`、feature 下的同名表 | 各自位置上的同一张表 | 新增，与上同 |
| `[xlings] subos = "default"` | 机器共享的环境 | 不变 |
| `[xlings] subos = "<名>"` | 这个工程自己的、封闭的命名环境 | 不变 |
| `[xlings] subos = { path = "xlings.toml" }` | 工程的环境是这个文件声明的 SubOS；也可以指向一个变体 `xlings.<名>.toml` | 新增 |
| `[xlings.overrides]`、`[xlings] archives` | 载荷的来源与归档目录，mcpp 自己的键 | 不变 |

规则：

1. **一个清单一个名字。** 同一个清单里 `dependencies` 与 `workspace` 两张表都出现是加载错误，写明留哪一张。不同清单各用各的，图里合并时是同一张表。`mcpp add xim:<名>` 写进清单已有的那一张，新清单写 `dependencies`。
2. **文件给出的环境（D11）。** 文件的 `[dependencies]`、`[envs]`、`[policy]`、`[runners]`、`[bindings]`、`[[index]]` 都生效，因为生效的是那个 SubOS。`mcpp.toml` 自己的 `[xlings.dependencies]` 是图陈述的工具：它们按载荷的路径排在环境的 `bin` 之前（docs/23 的 `PATH` 组成不变），不写进那个环境的状态，也不写进文件。工程自己的条目因此仍然优先，而开发者在 shell 里看到的环境只含文件声明的东西。
3. **mcpp 不写它不拥有的文件。** `xlings.toml` 与 `xlings.lock` 由人与 xlings 的命令写。锁在而不满足声明时，构建拒绝并给出 `xlings install`；mcpp 不改写锁。
4. **状态在哪里（D23）。** 状态属于写它的 home，所以位置随 provider：

| 环境由谁声明 | provider 是机器上的 xlings | provider 是内置的 registry |
|---|---|---|
| `subos = { path = "xlings.toml" }` | `<工程>/.xlings/`：xlings 自己的位置，与在这个目录里运行的 xlings 命令是同一份状态 | `<工程>/.mcpp/.xlings/`：这台机器上没有别的写入者，位置留在 mcpp 的目录里，以后装上的 xlings 不会与 registry 写同一份状态 |
| `mcpp.toml`（`subos = "<名>"` 与 `[xlings.dependencies]`） | mcpp 生成 `<工程>/.mcpp/xlings.toml`；状态按 xlings 的规则在声明旁边，即 `<工程>/.mcpp/.xlings/` | 同左 |
| 没有声明，或 `subos = "default"` | registry 的默认环境（修订 11，§5.13） | 机器级的作用域 `<MCPP_HOME>/scope/` |

   复用时，开发者的 shell 与 mcpp 的构建看到的是同一个环境，不是两份相同的环境；工程里不出现 `.xlings` 与 `.mcpp/.xlings` 两份。只有第一行的右格用到「状态目录另行给出」（§5.1 第 8 条）。

5. **不猜。** 工程根有 `xlings.toml` 而 `mcpp.toml` 没有 `[xlings]` 时，构建不采用它，写一次提示，给出 `subos = { path = "xlings.toml" }` 的写法。

反方向不需要新东西：一个 xlings 的项目在 `[dependencies]` 里写 `mcpp = "<约束>"`，得到的是 okb。

### 5.8 来源身份

**规则（D12）。** 一个包的来源是一对：容器，与包根在容器里的相对路径。

| 到达方式 | 容器 | 相对路径 |
|---|---|---|
| 工作空间成员，或工程里的路径依赖 | 最近的、`members` 列出它的工作空间的根；没有则是包根自己 | 包根相对该根 |
| git 依赖，及其检出里的路径依赖 | 仓库地址与提交 | 包根相对检出的根 |
| 索引的 Form A 条目，及其归档里的路径依赖 | 归档的 sha256 | 包根相对归档的根 |

`sourceRefOf` 返回这一对的规范文本，取代解析后的绝对路径。物理目录仍按 SPEC-020 打开与传递；身份只用于比较与进入键。

由此得到的结论：

- **mcpp#1098。** 同一归档的两份解包里的同一个成员是一个来源，不再报覆盖。对它的版本请求与归档里的路径依赖指向同一身份时也是一个来源，前提是该版本的条目就是这个归档。编译用哪一份物理目录：一次解析里先到达的声明所读的那一份。依赖缓存按内容摘要命名路径依赖（键不含物理路径），所以副本的选择不改变键与产物；以「身份排序最前的引用者」选副本要在解析之后再走一遍，没有可测的收益（修订 9）。
- **mcpp#1089。** 一次解析里，一个仓库的一种引用（一个分支名）只对应一个提交：锁里有则取锁里的，对图里来自该仓库的每个包都如此；锁里没有、或以更新为目的的解析，全部取分支的当前提交。检出里的路径依赖与对同一包的 git 依赖因此是同一身份。不一致的缓存检出按提交寻址，不按分支名。
- **mcpp#1099（D13）。** 读一个包的清单时，继承先对它的容器里的工作空间解析。git 的包今天已经如此；路径的包与归档的成员改为同一个函数。没有工作空间列出它时，保持今天的拒绝与文字。
- **mcpp#1088（D14）。** 依赖的键按 SPEC-001 展开成身份后，与该处清单声明的身份比较。不同且图里另有一个同名的包：拒绝，理由 `dependency-key-identity`，写出两个身份与应写的键。不同而没有歧义：登记为弃用 `path-dependency-by-name`，警告并按清单声明的身份解析。
- **mcpp#1101 与 #1008（D15）。** 构建程序的 home 输出目录的摘要成为该包实例摘要的一项，BMI 目录与对象目录随实例摘要。摘要里的图文档由整次选择的图改为该包闭包的子图，所以 `build` 与 `test` 对同一个包给出同一个目录。#1008 的成因没有测定；它的复现列为 V8，在 D15 落地后重跑，仍然失败则在本 PR 内另行定因。用例 `protocol/1101` 在全新的 home 里测得三个实例而非两个：构建程序以 `rerun_if_env_changed` 点名变量后，名单存在时才按其取值命名目录（design 2026-12-08），首次运行的目录不含取值，所以 a、b、a 三次运行得到三个目录，其中两个属于 a。本地的共享 home 已存有名单，于是只有两个。D15 要求的是每个实例只由一个取值写出、两个取值是两个实例；用例改用自己的 home，并按 BMI 记下的源文件读出每个实例的取值来断言这两点。

### 5.9 头目录的系统属性（mcpp#1095）

**需求成立，且是两件事。**

第一件是缺陷。供给 `mcpp:c++-abi` 或 `mcpp:c-abi` 层的包，它的头就是这次构建的标准库头与 C 库头。标准库模块的预编译已经以 `-isystem` 给出这组目录，普通编译单元却是 `-I`：同一组目录在一次构建里有两种属性。

第二件是普遍的做法。消费方开着 `-Wall -Wextra -Werror` 时，不应因为依赖的头而失败。CMake 对导入的目标、Meson 对 `dependency()`、Bazel 对外部仓库都默认按系统头处理，Cargo 对非本地的依赖封顶诊断。以 `import` 使用的依赖没有这个问题（诊断在依赖自己编译时给出）；有问题的是以头文件使用的依赖，索引里的 `compat.*` 与纯头库大多如此。

**设计：属性由来源决定。**

| 头目录属于 | 进入消费方的方式 | 理由 |
|---|---|---|
| 层的供给者 | 系统头，排在依赖之后、工具链自带的之前；预编译与普通单元经同一个函数发出 | 它们是系统的头 |
| 索引与 git 的依赖（不可变的来源） | 系统头，彼此的先后不变 | 不是这个工程在写的代码 |
| 路径依赖与工作空间成员 | `-I` | 是这个工程在写的代码：它的诊断要看得见，它的改动要触发重编 |
| 包自己的 `private_include_dirs` | `-I` | 同上 |

- **没有新键。** 判别用 D12 的来源种类，这个值引擎已经有。
- **覆盖用已有的开关。** 想看依赖头里的诊断，在自己的 `[build]` 里加 `-Wsystem-headers`。
- **为什么不能是一个可以随处写的键。** 编译命令用 `-MMD`，系统头不进依赖文件。对不可变的来源这是对的：版本或提交变了，目录与键都变。对路径包不对：把它标成系统头，改它的头就不再触发重编。来源种类恰好划在这条线上。
- **路径来源的层供给者**（把标准库放在仓库里的工程）是两条规则的交点：属性是系统头，依赖仍要记录。这一种用已有的 `depfile-filter` 从完整的依赖列表里留下它的头。
- **各前端的拼法。** GCC 与 clang 是 `-isystem`；`cl.exe` 是 `/external:I` 加 `/external:W0`；`-idirafter` 的目录不变。
- **顺序。** `-I` 先于所有 `-isystem`，所以依赖的头今天排在层的头之前；改变之后靠发出的先后保持这一点。

对索引的全矩阵构建一遍（V7）。有包因为属性改变而失败时，先修发出的顺序；修不了则第二行退回 `-I`，第一行不受影响。

### 5.10 其余各条

| issue | 结论 | 做法 |
|---|---|---|
| #1100 | 缺陷 | `graph_runtime_compile_flags` 的两面旗标只对非 MSVC 的 PE 行；单元测试断言两种行 |
| #1085 | 回归 | `runner_reach` 在执行关系成立之外还要求平台在该宿主对上陈述了运行器；`unbuilt_carrier` 先看陈述的宿主。不满足时是「已构建，未运行」，退出 0 |
| #1090 | 缺陷 | 见 §5.6 |
| #1091 | 两处缺陷，一处用法，一处待定 | `[workspace.build]` 的每个键与 `[build]` 用同一个读取函数；键存在而类型不对是加载错误。虚拟工作空间根上只对包有意义的表：报告。文档写明这个键按成员生效。macOS 上 `host-coupled` 的建议见 V10 |
| #1094 | 未定因 | 在提出者的公开仓库上复现并定因（V6）。与成因无关的一条现在就做：进入停止阶段超过五秒后，逐个写出仍在运行的步骤与进程号 |
| #1081 | 缺陷 | 见 §5.4 |
| #1087 | 采纳 | `mcpp test` 的模式以 `!` 开头表示排除；被排除的程序不构建；选择为空时按不匹配处理 |
| #1083 | 采纳文档 | docs/30 的每个 `build.mcpp` 例子改为 `import mcpp;` 与 `import std;`；agent 的说明页写同一条。对写法的提示不采纳 |
| #1095 | 采纳，不加键 | §5.9 |
| #1096 | 部分采纳 | D16。解析结果为未定义时不写 `-D`，`scope = "interface"` 的宏对消费方也不写。对声明了取值默认的宏请求未定义是 `define-value` |
| #1080 | A 采纳 | D18；`[workspace.indices]` 同一个键 |
| #1102 | 第 1、2 项由 D4 取代，第 3 项随链入的版本成立 | registry 的 loader cache 由链入的 libxlings 写出 |
| #1041 | 生态一侧 | 回复并关闭：bundle 是一个与宿主无关的归档，第三方包管理器可以直接收录 |

### 5.11 iOS 真机

**分工是：引擎提供通用的能力，实现在插件。** 这个形状已经在，本轮把两侧的功能做全。没有真机，真机上的验证不在本轮；凡是没有在设备上运行过的，文档与用例都照实写。

| 层 | 提供什么 | 状态 |
|---|---|---|
| 引擎 | 行 `aarch64-ios`；经 `xcrun` 定位 SDK；`ios_deployment_target`；按行与名字解析的运行器；`--pkg-format` 的提供者；`when = "run"` 的工具 | 已有 |
| 插件 `dist-apple` | 扁平的应用 bundle、Info.plist、描述文件、以身份签名、运行器 `app` | 已有，自 0.11.0 |
| 工具包 `xim:apple-device-tools` | `devicectl-run`：安装到已连接的设备并带控制台启动 | 已有，真机上未测 |

判断一件事放在哪一侧的标准：换一个平台仍然成立的放引擎（一行的环境怎样陈述、运行器怎样被选中、一个包格式怎样被提供、一个用例怎样声明它需要的能力）；只对 Apple 的工具成立的放插件（`codesign` 的参数、描述文件的结构、`devicectl` 的命令行、`.ipa` 的布局）。

真机开发有两种用法，两种都要成立：

- **只用 mcpp。** `mcpp run --target aarch64-ios --pkg-format app`：打包、签名、安装、启动。
- **Xcode 作外壳。** 签名、归档与安装归 Xcode，构建阶段的脚本调用 `mcpp build --target aarch64-ios` 得到核心。HuxerUI 是这种用法。

**引擎一侧（mcpp 的 PR）。**

1. **环境变量的条目数。** 超过 512 项时启动不了程序并报告为内存不足（§2 第 21 条）。先在 mcpp 一侧复现（V13）。限制若在进程层，则去掉它或给出准确的拒绝；这是 `mcpplibs.os` 与 openkal 一侧的修正，按家族的顺序发布。
2. **宿主图的编译不继承别的平台的 SDK 设置。** `SDKROOT`、各 `*_DEPLOYMENT_TARGET` 等由引擎为每次编译按它的行陈述；继承来的值不到达构建程序与宿主工具的编译器。同样先复现（V13）。这是「环境是陈述的」在 Apple 行上的补全，不是 iOS 专有的机制。
3. **真机的用例有诚实的位置。** 一个 e2e 脚本声明能力 `ios-device`（`tests/e2e/1180_an_app_runs_on_an_attached_ios_device.sh`）：run_all.sh 的探测在 `devicectl` 列出已连接的 iOS 设备、钥匙串里有开发者身份、找得到描述文件时授予它；没有时脚本不被启动，被直接运行则打印 `SKIP` 并以 77 退出。它与 Android 真机的 658 一样列入 `coverage-exceptions.tsv`（托管的运行器没有设备），不列入 `coverage-debt.tsv`：后者只减不增，记的是某台宿主缺而可以补上的东西。CI 里做得到的照做：mcpp 的 `ci-macos-ios` 构建并链接真机行；插件的 CI 规划 bundle，核对描述文件、标识与签名步骤的命令行。
4. **层级与文档。** `aarch64-ios` 保持 preview，升为 verified 的条件写进 docs/21：第 3 条的脚本在一台真机上通过。docs/41 增加一节，写两种用法各自的命令与前提（Xcode、开发者身份、描述文件），并写明哪些步骤没有在设备上运行过；docs/20 的宿主表面增加 `codesign` 与 `devicectl` 两行。

**插件一侧（mcpp-plugins 的 PR）。**

5. **签名的事实不写进清单。** 身份、团队与描述文件由环境变量与机器的配置给出，清单里的值只作缺省；CI 以密钥注入的做法因此不需要改工程的文件。先核对插件今天怎样接收它们（O6），缺的补上。
6. **`.ipa`。** `--pkg-format ipa`：把签名后的 bundle 放进 `Payload/` 并压成一个文件，供分发与上传。导出的种类（开发、临时分发、商店）由所用的身份与描述文件决定，插件不另设选项。
7. **选择设备。** `devicectl-run` 接受一个设备的标识，来源是运行器的参数与它已有的环境变量；没有指定且连接了多台时拒绝并列出它们，不取第一台。
8. **退出码与输出。** 运行器把程序的退出状态作为自己的；`devicectl` 给不出时照实说明，不报告为成功。

第 5 至 8 条的实现以 `devicectl` 与 `codesign` 的文档为依据，用例覆盖到命令行的生成与规划期的核对为止。

不做的：真机上的 `mcpp test`。测试程序在真机上要先成为一个签名的 bundle 才能启动，这需要一条「测试以包的形式运行」的契约，Android 的设备行同样缺它。没有设备能验证的契约不写进规范；真机行的测试是「已构建，未运行」，原因写明。


### 5.12 兼容

用户可写的进登记表（弃用起于本轮的版本，移除不早于 2027.3）；引擎内部的进 `src/compat/`。

| 旧的东西 | 类别 | 去处 |
|---|---|---|
| 配置里的 `[xlings] binary` | 用户可写 | 登记 `config-xlings-binary`：读到时写一次警告并忽略，提示 `provider` 与 `home` |
| `MCPP_VENDORED_XLINGS` | 用户可写 | 登记 `vendored-xlings-env`：设置时写一次提示并忽略 |
| 以裸名写的非默认命名空间的路径依赖 | 用户可写 | 登记 `path-dependency-by-name`（D14） |
| `[xlings.workspace]` | 用户可写 | 不登记：它是同一张表的另一个名字，不移除（D10） |
| `[xlings] deps` | 用户可写 | 不变：已被取代，仍读，提示里的替代写法改为 `[xlings.dependencies]` |
| `<工程>/.mcpp/.xlings.json` 与它旁边的状态 | 内部 | `src/compat/project_environment`：是 mcpp 自己物化的派生物，删除后按第二版重新生成；载荷在 store 里，不重新下载 |
| registry 里的 xlings 二进制（`registry/bin/xlings`） | 内部 | `src/compat/registry_entry`：打开 home 时换成 okrun，并为各环境重写启动记录；旧文件不保留 |
| 旧格式的 registry | 内部 | 由 `home.upgrade` 的规划与应用带到当前格式 |
| 上一个发布的安装布局 | 内部 | 安装脚本与 xim 的 hook 替换整棵树；引擎不读旧布局 |
| `src/provider/xlings/legacy_dirs.cppm`、`src/fallback/config_migration.cppm` | 内部 | 移入 `src/compat/`，各自标注起止版本 |
| 其余八处内部标注 | 内部 | 留在原处，记入基线 |
| provider 协议 1.10 之前的读法 | 内部 | 删除：不满足需求表的 xlings 不被复用，这些读法没有到达的路径 |
| 已初始化而配置里没有 `provider` 的 home | 内部 | 第一次运行时记为 `builtin`，不检测；行为与升级前相同 |
| registry 的 `subos/default`（机器共享的环境） | 内部 | 不变：内置 registry 的机器环境仍是它（修订 11，§5.13），没有迁移 |
| 配置里的 `[xlings] upstream`，而 provider 是机器上的 xlings | 用户可写 | 不登记为弃用：键仍然有效，只是对这种 provider 不适用；读到时写一次说明 |
| 按宿主命名的发布归档 | 发布 | 不再产生；已发布的版本不变 |
| xlings 低于索引下限的客户端 | 渠道 | 停在下限之前的快照，得到旧版 mcpp 与 xlings 自己的更新提示 |

新版 mcpp 打开旧的 home 必须成立。旧版 mcpp 打开被新版升级过的 home：成立，或以点名的拒绝结束（V9）。

### 5.13 provider home、mcpp 的作用域与版本差

**模型。** 三样东西，各有拥有者。

| | 是什么 | 谁写 | 在哪里 |
|---|---|---|---|
| provider home | 全局的 store、provider 的索引（xim）、下载缓存、入口 | 复用：机器上的 xlings。内置：mcpp，经链入的 libxlings | 复用：xlings 为当前用户使用的 home。内置：`<MCPP_HOME>/registry` |
| mcpp 的作用域 | 环境的声明与状态；mcpp 自己的索引（`indices/`）与它们的载荷（`xpkgs/`） | 声明：mcpp，或人写的 `xlings.toml`。状态：provider home 的写入者 | `<MCPP_HOME>/scope/` 与工程里（§5.7） |
| 引用 | 构建按路径引用的每个载荷一个 root，按最后使用时间过期 | mcpp，以文件系统的操作，按 store roots 的规范 | provider home 的 `data/roots/mcpp/` |

作用域管环境的隔离，root 管「不要回收」，两者配合。mcpp 往复用的 home 里写的只有三样：store 里的载荷与它们的版本记录（由 xlings 写）、root（由 mcpp 写）。那个 home 里每个 SubOS 的选择不变：mcpp 装了一个工具链，用户 shell 里的同名命令仍是原来的版本。

形状与 xlings 的项目作用域相同（§2 第 24 条）。区别在用法，都落在通用的操作上，xlings 的代码因此不需要认识 mcpp：

| | xlings 的项目 | mcpp 的作用域 | 用到的操作 |
|---|---|---|---|
| 怎样找到 | 从工作目录向上找声明 | 由 mcpp 显式给出 | 作用域是参数（libxlings 规范 §2 第 3 条；接口的 `XLINGS_PROJECT_DIR`） |
| 版本怎样被使用 | 每个目标一个激活的版本，经名字 | 同时使用多个版本，按载荷的路径 | 安装而不激活，按路径查询（§5.1 第 9 条） |
| 引用的寿命 | 到 `remove` 为止 | 构建最后一次使用之后的一段时间 | root |
| 自己的索引 | `[[index]]` | mcpp 的索引，数据与载荷在 mcpp 的 home | `[[index]]` 的目录与 store（§5.1 第 10 条） |

机器级的作用域登记 mcpp 自己安装的东西（工具链、图里陈述的工具、ninja 等钉版工具），都不激活。它在 `<MCPP_HOME>/scope/` 而不在 home 的根上：一个目录有声明就是一个项目，放在根上会让 home 下的每个工作目录都被 xlings 认作这个项目。

**内置 registry 不用机器级的作用域（实施时实测后改定，修订 11）。** 按路径、不激活的安装是为复用而设的：那个 home 的选择属于用户，mcpp 不能改。内置 registry 归 mcpp 自己，它的默认环境里的选择就是 mcpp 的。实测把内置也放进作用域之后，全新 home 的第一次构建安装默认工具链失败：gcc 的 config hook 编译并运行一个探测程序，`gcc` 按 `PATH` 找 `as`；binutils 只在作用域里登记、没有选中，hook 的子进程又带着 `XLINGS_HOME` 与 `XLINGS_PROJECT_DIR`，于是用户 `PATH` 上的 xlings shim 把 `as` 分发进 mcpp 的作用域，得到「已安装、没有激活的版本」；没有这种 shim 的机器上则退回宿主的 `as`，没有宿主 binutils 的最小容器里失败。不放进作用域时，同一场景通过（同一台机器、同一组载荷的对照）。安装 hook 依赖环境里已选中的程序，这是 xim 的包的普遍做法，所以内置 registry 维持在默认环境里选中，作用域只用于复用。复用时同一机制的影响（用户 `PATH` 上的 shim 带着 mcpp 的作用域分发）作为复用验证（V16）的一项实测。

**初始化时的决定（D22）。**

```toml
# config.toml
[xlings]
provider = "xlings"          # 或 "builtin"
home     = "~/.xlings"       # provider = "xlings" 时：复用的 home
```

值按四档取得：命令行（`mcpp self init --provider <值> [--xlings-home <路径>]`）与环境（`MCPP_XLINGS_PROVIDER`、`MCPP_XLINGS_HOME`）；工程不涉及；配置（用户的，然后系统的）；引擎的缺省。引擎的缺省只在初始化时求值一次，结果写进用户的配置：

1. 找一个 xlings：安装了运行中的 mcpp 的那个 home 的（mcpp 的镜像在一个 xlings 的 store 里时）；否则 `PATH` 上的；否则用户目录下缺省位置的 home 的。
2. 问它握手，并问它为当前用户使用哪个 home。mcpp 不自己推断分层：Luban 系统里哪个是系统层、哪个是用户的视图，由 xlings 回答。
3. 握手满足需求表，那个 home 通过既有的信任规则（属于当前用户或系统，且不是别人可写的），并且当前用户能在其中安装：`provider = "xlings"`。否则 `provider = "builtin"`，并写一次说明：找到了什么、缺什么、怎样改。没有找到 xlings 时不说明。

之后的每次运行不检测，只核对记录的 provider 仍可用；握手按程序文件的身份缓存。不可用是错误 `provider-unavailable`：写明是程序不在了、不满足需求表的哪一项，还是 home 不在了，并给出两条出路（更新或装回 xlings；`mcpp self init --provider builtin`）。不退回内置：那会让载荷换一个位置而没有人决定。

已经初始化过的 mcpp home 在升级后记为 `builtin`，行为不变。端到端的运行器以环境变量把测试的 home 定为 `builtin`，一个用例的结果不随机器上有没有 xlings 而变；验证复用的用例自己给出 home。

**home 级的操作归谁。**

| 操作 | 内置 | 复用 |
|---|---|---|
| 创建与升级 home、入口 | mcpp，经库 | xlings；mcpp 不做 |
| 安装、查询载荷、作用域的环境 | mcpp，经库 | mcpp 请求，xlings 执行 |
| provider 的索引的同步 | mcpp，经库 | mcpp 请求，xlings 执行：索引的快照是可重建的派生数据 |
| 离线包的写与读（`mcpp fetch`、`--offline`） | mcpp，经库 | mcpp 请求，xlings 执行；归档目录逐次调用给出，不写进那个 home 的配置 |
| 镜像、资源服务器 | mcpp 的配置 | 读 xlings 的；`mcpp self config` 对这些键拒绝，写出 `xlings config` 的命令 |
| store 的回收 | `mcpp cache gc` 让过期的 root 失效，然后回收 | `mcpp cache gc` 只让自己的 root 失效；回收是 `xlings self clean`，mcpp 写出这条命令，不代为运行 |
| 上游（`[xlings] upstream`） | 不变 | 不适用：那个 home 的分层是它自己的，且 xlings 规定声明了上游的 home 没有系统层。读到时写一次说明并忽略 |
| 需要管理员的步骤 | 不可用（§5.2） | xlings 以 `E_NEEDS_ROOT` 回答，mcpp 把它给的命令原样写出 |

**复用的 home 出问题时（D25）。** 三条规则：缺失是常态，自动补；损坏不猜，点名并给出命令；任何时候都有一条不依赖那个 home 的出路。

| 情形 | mcpp 怎样发现 | 自动做什么 | 做不到时 |
|---|---|---|---|
| 载荷不在了（用户删除了那个版本，或回收了它；`remove` 不读 root，§2 第 25 条） | 载荷状态的查询 | 重新请求安装，与第一次安装是同一条路径，没有专门的逻辑 | 离线：既有的离线失败，写明是哪个载荷 |
| 载荷不完整或不可用（xlings 的状态里的完整性与可用性） | 同上 | 再请求一次安装，由 xlings 判定是否重装；一次运行里只试一次 | `provider-payload-unusable`：载荷、路径、xlings 的修复命令 |
| 载荷里的程序启动不了（文件缺失、加载失败），而状态说它完整 | 启动失败 | 不自动做：状态与事实不符，原因不明 | 该步骤的失败之外加一段：这个程序来自哪个载荷、哪个 home，与下面的三行 |
| xlings 回答了一个关于它自己 home 的问题（配置读不了、一个 SubOS 的状态读不了、索引坏了、锁超时） | 接口返回的 `Problem` | 不自动做：那是 xlings 的环境状态 | `provider-home-problem`：xlings 的 `code`、一行说明与它给的修复命令，原样；然后是下面的三行 |
| xlings 的程序不在了、不满足需求表，或 home 不在了 | 每次运行的核对 | 不自动做 | `provider-unavailable`（上文） |
| mcpp 自己的作用域的状态读不了 | provider 的回答 | 重建：它是派生的，载荷在 store 里，不下载。状态归 xlings 写，重建也在 xlings：读不了的项目状态留在原处旁边（`.unreadable`），随安装重新登记，写出 `scope.state_rebuilt`；mcpp 把它原样写一次（实施时改定，V21） | 读不了而不是坏了（权限、不是文件）：不移开，失败写明文件，按上面的情形归类 |
| root 的目录不可写 | 登记失败 | 构建继续 | 既有的降级 `store/roots` |

每一条由复用的 provider 引起的失败，结尾是同样的三行：

1. xlings 的回答与它给的命令（有的话），原样。
2. 检查：`mcpp self doctor`。复用时它逐项核对 xlings 的程序、握手与需求表的每一项、home 是否可达与可信、xlings 自己的只读体检结果、mcpp 的作用域与 root；对属于 xlings 的问题只写出 xlings 的命令，`--fix` 只修 mcpp 拥有的（作用域的状态、root 的目录、配置里的记录）。
3. 改用独立的环境：`mcpp self init --provider builtin`，或只对一次运行设置 `MCPP_XLINGS_PROVIDER=builtin`。

**独立的环境是兜底。** `provider = "builtin"` 时 mcpp 不启动机器上的 xlings，不读它的 home、配置、索引与 store；切换的命令本身也不调用它，所以那个 home 坏到什么程度都能切过去。代价是工具链重新下载一次。想省掉下载，可以事后把原来的 home 写成上游（docs/25），那是用户的决定，切换不自动做：兜底的目的就是不再依赖它。

一种情形在 mcpp 够不到的地方：经 xlings 安装的 mcpp，它自己的启动依赖那个 home 的运行器与 mcpp 的载荷。home 坏到 mcpp 启动不了时，出路是用安装脚本装 bundle，它不依赖 xlings。这一条写进 docs/25 的排障一节与 xlings 一侧入口的失败提示。

**版本差（D24）。** 一台机器上有三个各自发布的版本：mcpp、它链入的 libxlings、机器上的 xlings。下表列出它们之间全部的面；每个面只有一条规则。

| 面 | 谁与谁 | 规则 | 不满足时 |
|---|---|---|---|
| 机器接口 | mcpp 与机器上的 xlings | 1.x 内只增；mcpp 按需求表探测能力与 `features`，不比较版本 | 初始化时：不复用并说明。运行时：`provider-unavailable` |
| store 的布局 | mcpp 与 provider home | 握手的 `home_layouts`；`Layout` 只回答它认识的布局 | 同上 |
| 作用域的声明 | mcpp 写，xlings 读 | mcpp 只生成 `xlings.toml` 第二版里自 2026.12.15.1 就有的表；人写的文件原样交给 provider | provider 按它自己的规则拒绝并点名 |
| 作用域的状态 | 只有 provider home 的写入者 | mcpp 不读也不写；要知道的经记录询问 | 没有这个面 |
| root | mcpp 写，xlings 的回收读 | store roots 的规范，自 2026.11.23.1；`store_roots` 在需求表里 | 握手没有它的 xlings 不被复用 |
| registry 的文件 | 只有链入的 libxlings | 新版 mcpp 带来的库升级自己的 registry；旧版 mcpp 遇到新格式按 V9 | — |
| 链入的 libxlings 与机器上的 xlings | 无 | 两者从不打开同一个 home | 没有这个面 |

由此得到每种情形的行为：

- **xlings 被用户升级。** 接口只增，mcpp 不受影响。
- **xlings 被降级到不满足需求表，或被卸载。** `provider-unavailable`。
- **mcpp 升级后需求表多了一项。** 复用的用户得到 `provider-unavailable`，直到更新 xlings。经 xlings 安装的 mcpp 不会遇到（§5.6）。需求表只在确有需要时增加，每次增加写进 CHANGELOG。
- **换 provider。** 改配置或重新 `self init --provider`。作用域按新的 home 重新得到；载荷的路径变了，受影响的构建重建一次。从复用换到内置时，原来的 home 可以写成上游，载荷不重新下载。
- **Luban 系统。** xlings 必然在，mcpp 是它的一个使用者，与 luban 自己对 xlings 的关系相同。mcpp 里没有 Luban 的代码，也不再是嵌在系统里的另一个 home（§2 第 30 条）。内置的那条路径在这样的系统上不被使用。

**可观察。** `mcpp self env` 写出 provider 的种类、home、xlings 的版本与握手、机器级作用域的位置、root 的数目；`mcpp self doctor` 逐项核对需求表与 root 目录是否可写。初始化时的决定与原因写一次，并留在配置里。

### 5.14 xlings#780：2026.12.18.1 发布中的各项（xlings 的 PR）

xlings 的 PR 一并处理 xlings#780 列出的七项、验证中发现的第 8 项、xlings#782（第 9 项）与 K1 中发现的第 10 项。每项给出做法与它的验证；第 4 项就是 §5.1 第 6 条的 #776。

| 项 | 现象 | 做法 | 验证 |
|---|---|---|---|
| 1 | `xlings remove xim:xlings@<运行中客户端的版本>` 删掉了客户端的镜像，之后每个命令都是 `no xlings image found` | 拒绝删除支撑运行中镜像的那个版本：本进程的发布版本，或 home 的入口解析到的版本，与已安装版本的个数无关（今天只在「只装了一个版本」时拒绝，而 bundle 装出的 home 没有这条版本记录）。退出码 2，写出 `xlings self uninstall`，以及先 `xlings use xlings <另一个版本>` 再删除 | e2e：bundle 装出的 home 里删除自身版本被拒，`xlings --version` 仍可用；装有两个版本时删除非当前版本照旧成功 |
| 2 | `self doctor` 对一个链接到载荷外文件的载荷文件报 `xvm-sysroot-drift`，而放置的链接正是 xlings 做的 | 归属按第一跳判断：放置的链接自身的目标（只读一层），其目录部分规范化后在载荷根之下即属于 xlings；链之后的部分是载荷自己的事。规范化目录部分保留了改用规范路径的理由（经另一条路径到达的 home） | 单元：载荷文件链接到载荷外时不报；放置处被换成别的链接时仍报；home 经符号链接到达时不报 |
| 3 | 2026.12.17.1 的 `self update` 与 `use xlings` 退出 0 而入口仍是旧版本，`self doctor` 的提示是刚刚无效的那条命令 | 后置条件：`self update` 结束时入口报告的版本必须是目标版本，否则以非零退出并写出恢复命令（安装脚本覆盖 home）；`self doctor` 在入口与选择不一致、且选择的载荷里有 door 时给出放置 door 的命令，不再只写 `use`。已发布的 2026.12.17.1 改不了，写进 `upgrade-and-compatibility.md` 的升级路径 | e2e：把入口换成旧版本的 door 后 `self update` 以非零结束并写出恢复命令 |
| 4 | #776 | §5.1 第 6 条（X6）。附带的一处：声明 `clice = "1.2.0"` 时 `xlings use clice 1.2` 被拒，而反方向接受前缀；改为同一条规则：前缀唯一地解析到声明的版本时接受 | 同 X6 的 e2e，加前缀的两个方向 |
| 5 | 没有 `etc/ssl/certs` 的裸根里每次下载都失败，有的失败约 18 分钟才结束 | 找不到系统的信任根时退回 home 里 `ca-certificates` 载荷的证书（与沙箱的代码同一个查找），仍没有则立即失败并写出 `xlings install ca-certificates` 与 `SSL_CERT_FILE`。证书校验失败不重试：重试不改变结果，18 分钟来自对每个镜像源与每次重试都等到超时 | e2e：裸根里有 `ca-certificates` 载荷时下载成功；没有时一次失败，在数秒内结束并写出命令 |
| 6 | 验收中 `SubosPerf.RootEntryWithACheckedPayloadClosure…` 一次以 139 结束，未留下现场 | 验收的运行在进程因信号结束时保留核心转储并以调试器取出各线程的栈，随运行的报告一起上传；该用例在每个阶段写一行进度 | 下一次复现时报告里有栈；在此之前该项保持打开，写明缺什么 |
| 7 | 2026.12.18.1 的 `payload_door` 给 door 设可执行位，没有回归测试 | 单元：放置后的 door 的权限位是 `owner_all`、组与其他人的读和执行 | 该单元测试 |
| 8 | 2026.12.18.1 只发布 bundle 与 okb，而网站托管的一行安装脚本是更早的副本，只认按平台的归档：Windows 与 Unix 的一行安装都以「找不到资产」失败（一个依赖仓库的 Windows CI 实测） | 托管的副本换成仓库 `tools/other/` 的两个脚本（已在网站仓库合入）；发布的校验增加一步：取托管的两个脚本，核对它们与发布提交里的脚本逐字节相同，不同则发布失败并写出要同步的文件 | 发布校验的那一步；对上一个发布手动运行一次 |
| 9 | xlings#782：`quick_install.ps1` 在 Windows PowerShell 5.1 上装不了任何版本。探测以 `Invoke-WebRequest -Headers @{ Range = ... }` 设置区间，而 5.1 的 `HttpWebRequest` 把 `Range` 列为受限头，请求发出之前就抛出；外层把一切异常写成「release not found」 | 探测改用 `HttpWebRequest.AddRange(0, 0)`，两种运行时都接受；只有 404 写作找不到，其余失败写出所访问的地址与请求自己的错误；`XLINGS_BASE_URL` 给出的来源同样探测，于是已在 `powershell.exe` 下运行的安装测试覆盖探测 | 安装测试在 5.1 与 7 下各装一次；版本不存在时报告 404，来源不应答时写出地址且不说找不到；本地以 pwsh 对本地服务器实测三种情形 |
| 10 | 经索引装上的 mcpp okb 在 2026.12.18.1 的客户端上启动不了（K1 本地实测）：装后的第一次运行还没有 shim 记录，镜像按内置行要求 `xim:okrun` 包而拒绝，而入口自带的 libokrun 满足条件；此后经记录启动，入口的装载器把只属于 xlings 镜像的启动词（`__entry-home <home> __door-program <door>`）放在 mcpp 的参数前，mcpp 的每个命令都答 `unknown command '__entry-home'`。PR 的头同样如此 | 入口的装载器只把启动词交给 xlings 的镜像，别的程序的镜像以它自己的名字与参数启动，与 okrun 相同；入口为此带第二个标记 `XLINGS_DOOR_LOADER_V2`，镜像只在入口带它时为 xlings 以外的 ok 程序写 `@loader` 记录。没有记录或入口较旧时，镜像经入口的 okrun 角色启动该程序（`<入口> --argv0=<名字> -- <文件>`，每个装载器入口都有），条件是入口的 libokrun 满足作用域与程序的运行器条件，与写记录、`self doctor` 同一个判断（原先的两份判断合为 `runner::entry_runs_ok`）。兼容表记下这一项；提供 xlings 以外 ok 程序的索引把客户端下限设为 2026.12.19.1 | 单元：只有 xlings 的镜像接受启动词；记录在入口没有 V2 时回落、有时写 `@loader`，条件不满足时总是回落；入口的判断与 okrun 角色的命令行。干净的 home 里经索引安装 mcpp okb 后首次与再次运行都回答版本（K1） |

### 5.15 新版本的提示（mcpp 自己）

现状：mcpp 没有任何「有更新的 mcpp」的提示；而三处诊断（`build.mcpp` 的指令版本两处、bundle 的格式一处）与 docs/30 的示例让用户执行 `mcpp self update`，这个命令不存在。xlings 的做法（xlings 设计 2026-11-27 §9.2、2026-12-17 D151 与 D152）是：索引同步读到较新的客户端时记下，命令结束时在终端里说一行，每周至多一次，可在配置里关掉，从不为此单独联网。mcpp 采用同一套规则，差别只在来源、固定的判断与补救命令。

| 项 | 规则 | 理由 |
|---|---|---|
| 来源 | provider 的 xim 索引里 `xim:mcpp` 对本机可用的最新版本，经端口的索引查询（进程内是 libxlings 的 `index::find`，复用的 home 经接口 A），与 provider 是 xlings 还是内置无关 | 发布经索引的 PR 到达用户，索引就是「可以升级到」的定义；不另访 GitHub，离线与国内镜像都成立 |
| 时机 | 只在本次命令已经同步过 xim 索引时查询（`index update`、`self init`、解析时的补同步）；结果在命令结束时说 | 不为提示单独联网，不拖慢不联网的命令 |
| 位置 | 标准错误流的末尾，一句 `tip: mcpp <新> is available (this is mcpp <旧>); \`mcpp self update\` installs it`（`tip` 按终端宽度断行，一句不被断坏）；只在标准错误是终端时说，`--format json`、`--message-format json`、`--quiet`、环境变量 `CI` 非空时都不说 | 不混进程序要读的输出与日志 |
| 不重复 | 记在 `MCPP_HOME/state/notices.json`：同一个版本七天内至多一次；比上次说过的更新的版本立即说 | 与 xlings 相同的周期；新版本本身是新信息 |
| 提示的范围 | 只有 xlings 安装的 mcpp 提示：可执行文件在某个 xlings home 的 `xim-x-mcpp` 包目录里（由可执行文件的路径判断，mcpp.upgrade 的 `install_of`）；其余渠道（bundle 的安装脚本、Homebrew、Nix、AUR、PyPI、发行版）与开发构建（不在发布树里）不提示，行为不变。xlings 安装之中，版本由工程决定时也不提示：在 xlings 的工程作用域里运行，且该工程的声明点名 mcpp | 经评审选定（2026-12-19）：提示只做在 xlings 渠道，其他渠道各有自己的升级方式；钉版是有意的 |
| 补救命令 | 一条：`mcpp self update`。上述三处诊断与 docs/30 示例原本就写这个命令，命令本身不存在；本轮新增它，诊断与提示经同一个函数给出 | 经评审选定（2026-12-19）：升级一律经 xlings，用户只记一个 mcpp 自己的命令 |
| `mcpp self update` | 运行 `xlings update mcpp -y`。xlings 按次序找：这个 mcpp 所在的 xlings home 的 xlings（可执行文件在 `<home>/data/xpkgs/xim-x-mcpp/<v>/` 下时，取该 home 的 `subos/current/bin` 或 `bin`，并以 `XLINGS_HOME=<home>` 运行），否则 `PATH` 上的 `xlings`。找不到时不安装任何东西，以原因 `self-update-no-xlings` 退出，给出本平台的 xlings 安装命令（Linux 与 macOS：`curl -fsSL https://raw.githubusercontent.com/openxlings/xlings/main/tools/other/quick_install.sh \| bash`；Windows：`irm https://raw.githubusercontent.com/openxlings/xlings/main/tools/other/quick_install.ps1 \| iex`），以及之后的 `xlings install mcpp`。这个 mcpp 来自其他渠道（Homebrew、Nix、AUR、PyPI、发行版、bundle 的安装脚本）时也不替它升级，以原因 `self-update-other-channel` 退出，说出渠道，并给出改用 xlings 的两步（安装 xlings、`xlings install mcpp`）。退出码与 xlings 的相同；`--format json` 输出一个包含所用 xlings、命令与退出码的结果 | 升级是 xlings 的职责（mcpp 不分发自己）；包在哪个 home 就由哪个 home 的 xlings 升级，免得装进另一个 home；其他渠道的副本不被另一套管理器覆盖，也不会在 PATH 上留下两个 mcpp |
| 开关 | 键 `notices.update`：环境（`MCPP_UPDATE_NOTICE=0` 关、`=1` 开，盖过机器一层）、机器（`config.toml` 的 `[notices] update`，`mcpp self config --update-notice true\|false`）、引擎缺省开启；工程一层不设，提示不属于工程 | SPEC-004 §2 的四层 |

实现：不依赖提供者与终端的部分是模块包 `modules/upgrade`（`mcpp.upgrade`：渠道的判断、补救命令、xlings 的安装命令、声明是否点名 mcpp、提示的记录与到期规则、本进程是否同步过索引）；三处诊断、E0006 与它的收尾提示、`self doctor` 经 `mcpp::upgrade::command()` 给出补救命令，原先按安装布局在安装脚本、AUR 与 xlings 之间选择的文字随之去掉；`self update` 与提示在 `src/cli/cmd_self_update.cppm`；`--format json` 的信封种类为 `mcpp.self.update`。新版本的来源是提供者对 `xim:mcpp` 的 `payload_status`：不带版本的名字解析为索引对本机给出的最新版本（客户端能用的最新），与已安装的版本无关。

验证：单元（`modules/upgrade/tests`）覆盖到期判断（七天、更新的版本、读不出与将来的日期）、渠道的判断（各渠道的路径，含 Windows 的写法）、补救命令、固定的判断、home 里 xlings 的次序与记录的读写；e2e（`tests/e2e/self/update.cpp`）以替身 xlings 为复用的提供者（索引刷新成功、`xim:mcpp` 解析为 9999.1.1.1），在伪终端里运行 `mcpp index update`，断言说一次、第二次不说、`CI`、`MCPP_UPDATE_NOTICE=0`、`[notices] update = false`、管道与点名 mcpp 的工程都不说、`MCPP_UPDATE_NOTICE=1` 盖过配置；`self update` 以记录参数的替身断言参数为 `update mcpp -y`、`XLINGS_HOME` 与工作目录为该 home、不带 `XLINGS_PROJECT_DIR`、退出码为 xlings 的与 JSON 信封，无 xlings 时断言原因与本平台的安装命令，Homebrew 时断言原因与渠道。

### 5.16 CI 里的 xlings

CI 里自己写的 xlings 下载（按平台拼归档名、`d2learn` 的旧地址、各自的版本钉）换成官方的 `openxlings/setup-xlings@v1`：它装 bundle 或旧版本的归档、在已有同版本时跳过、管 PATH、镜像、要装的包与缓存。版本取 `latest`：索引只服务不低于它的客户端下限的 xlings，下限只会上移且从不超过最新的发布；钉住的 2026.12.5.3 已经低于下限，`newest release` 一项因此拿不到 mcpp 2026.12.18.1（实测）。自举的可复现性由 `.xlings.json` 里的 mcpp 钉版承担。缓存仍只有一个写入者（`build.yml` 在推到 main 时以 `cache-save` 写）。测用户安装路径的车道（`quick_install` 的全新安装、Termux、安装脚本）保持原样：它们测的就是用户执行的那条命令。

## 6. 诊断

| 情形 | 级别 | 理由标记 |
|---|---|---|
| 路径或 git 依赖的键与清单的身份不同，且有同名包 | 规划期拒绝 | `dependency-key-identity` |
| 同上，无歧义 | 弃用警告 | `path-dependency-by-name` |
| 一个 hook 需要围栏或提权，而内置的 registry 没有 door | 该次安装失败或该步骤不执行，写出原因 | `provider-no-door` |
| 工程指向的 `xlings.toml` 声明了 `[policy]`，而 provider 是内置的 | 降级，每次构建一次：策略未强制；`--strict` 下是错误 | `environment-policy-unenforced` |
| 初始化时找到了 xlings 而不能复用（不满足需求表的某一项、home 不可信或不可写） | 说明，一次；用内置的 registry | `provider-not-adopted` |
| 记录的 provider 不可用（程序不在、不满足需求表、home 不在） | 错误，给出两条出路 | `provider-unavailable` |
| 复用时 xlings 回答了一个关于它自己 home 的问题 | 错误：xlings 的 `code`、说明与修复命令原样，然后是检查与兜底两行 | `provider-home-problem` |
| 复用时一个载荷不完整或不可用，再请求一次安装之后仍然如此 | 错误：载荷、路径、xlings 的修复命令，然后是检查与兜底两行 | `provider-payload-unusable` |
| mcpp 自己的作用域的状态读不了，已重建 | 说明，一次 | `scope-state-rebuilt` |
| 复用时请求一个属于 xlings 的 home 级操作（镜像、回收、创建与升级） | 拒绝，写出 xlings 一侧的命令 | `provider-not-owned` |
| 复用时配置里有 `[xlings] upstream` | 说明，一次；忽略 | `upstream-not-applicable` |
| 复用时一个步骤需要管理员 | 该次安装失败，原样写出 xlings 给的命令 | 既有的安装失败理由 |
| 以名字启动时没有记录、记录读不了或目标不在 | okrun 拒绝，写出记录的路径与缺什么 | 运行器自己的消息 |
| registry 的入口是旧的 xlings 二进制且不能替换（只读的 home） | 降级，`diag::degraded()` 写明以名字提供的程序不可用 | `registry-entry-stale` |
| 一个清单里 `[xlings.dependencies]` 与 `[xlings.workspace]` 并存 | 加载错误 | 既有的清单错误 |
| `subos = { path }` 指向的文件读不了，或它的锁不满足声明 | 规划期拒绝，给出 `xlings install` | `environment-declaration` |
| 工程根有 `xlings.toml` 而清单没有 `[xlings]` | 提示，一次 | `xlings-toml-unused` |
| 项目索引遮蔽了已发布索引里的身份，而请求落空 | 拒绝，提示 `overlay = true` | 既有的解析失败理由，加一行帮助 |
| 覆盖索引取代了一个已发布的身份 | 说明，`mcpp why` 可查 | `index-overlay` |
| 对声明了取值默认的宏请求未定义 | 拒绝 | `define-value` |
| `[workspace.build]` 的键类型不对 | 加载错误 | 既有的清单错误 |
| 虚拟根上只对包有意义的表 | 警告 | `manifest/unused-table` |
| 停止阶段仍有步骤在运行 | 说明，逐条 | 无 |
| 读到 `[xlings] binary` 或 `MCPP_VENDORED_XLINGS` | 弃用警告，一次 | 各自的登记 id |
| 真机行的测试 | 已构建，未运行，写明原因 | 既有 |

新增的每个理由标记、命令与开关在 `surface.txt` 里各有一行，并各有一个通过的 C++ e2e 用例；`surface.txt` 的键是清单的键，提示是 `mcpp.notice` 登记的种类，`config.toml` 的 `[notices] update` 与新版本的提示（它的规则与记录在 `mcpp.upgrade`）不在其中，由 `tests/e2e/self/update.cpp` 覆盖。

## 7. 规范与文档

| 文档 | 改动 |
|---|---|
| SPEC-001 | Form A 的成员与归档内路径依赖的身份；键与身份的一致 |
| SPEC-004 | §8.2 的未定义态；§9.10 的覆盖索引；§12 的来源身份与「一个仓库一个提交」；`[workspace.build]` 的读取；`[xlings]` 的两张表名与 `subos` 的三种值；头目录的属性 |
| SPEC-010 | provider home 的两种值与初始化时的决定；mcpp 的作用域（机器级与工程级）、状态的位置规则；需求表与版本差的规则；内置 registry 的创建、升级与入口由库完成 |
| SPEC-014 | 启动器传入启动名；发布清单的新模式 |
| SPEC-016 | 真机行升级的条件 |
| SPEC-017 | 排除模式 |
| SPEC-020 | 来源身份单列一节 |
| docs/01、README | 安装：xlings、安装脚本、手工展开 bundle |
| docs/05、07 | 键与身份；继承对自己的工作空间解析；覆盖索引；依赖的头是系统头 |
| docs/06 | 可赋值宏的未定义 |
| docs/08 | 排除模式 |
| docs/10、12 | bundle 与 okb 作为 mcpp 自己的发布形态的例子 |
| docs/20 | 宿主表面：「xlings 自身随 mcpp 分发」一行改为「机器上的 xlings，仅当 provider 是它时」；新增 `codesign`、`devicectl`；okrun 一行写明它也是内置 registry 的入口 |
| docs/21、41 | 真机行的层级与两种用法 |
| docs/23 | `[xlings.dependencies]`、`subos = { path }`；状态的位置随 provider，复用时与 xlings 命令是同一个环境；策略只在复用时被强制 |
| docs/25 | 第一节改写：provider home 与 mcpp 的作用域、谁拥有什么；`provider` 与 `home` 两个键、初始化时的决定、怎样改；home 级的操作归谁；上游只对内置的 provider；Luban 一节；排障一节：每种情形 mcpp 自动做什么、给出什么、怎样切到独立的环境 |
| docs/30、agent 说明页 | 例子的写法（#1083） |
| docs/50、52 | provider 的种类、握手与需求表的字段；新的理由标记；发布清单 |
| docs/51 | 三条新的弃用 |
| docs/90、92 | 从源码构建需要的两个仓库；四段流水线 |
| CHANGELOG | 一个版本一节 |

每份的中文对照同步。openkal-image 一侧：设计说明里按名字启动一节与记录的格式；openkal-platform 的变更记录。xlings 一侧：`docs/specs/libxlings.md` 的模块表、保留名与使用者一节（含「库与接口同词表」这一条与它的检查），`interface-ndjson-v1.md` 的新能力，`xlings-toml.md` 里 `[[index]]` 的两项与项目位置作为值，`store-roots.md` 里 `remove` 与 root 的关系照实写明，生成的接口清单，`upgrade-and-compatibility.md` 里由库升级 home 的一条与 2026.12.17.1 的入口不随 `self update` 移动时的恢复，#776 与 #780 各项的条款。base 一侧：清单的依赖说明。mcpp-plugins：`dist-apple` 文档里「未测」一段随 V14 的结果改写。

## 8. CI

- **原生车道保留**：`ci-linux`、`ci-macos`、`ci-windows`、`ci-unit`。
- **新增镜像车道**：四个宿主上各用 okrun 运行镜像形态的 mcpp，跑 e2e 的快集与自构建；V1、V2、V4 的断言在这里。
- **`ci-upgrade`** 的「上一个发布」是原生布局带 xlings 二进制的最后一个版本；再加反向的一格（V9）。
- **`ci-fresh-install`、`ci-aarch64-fresh-install`、`ci-arm64-published-cn`** 改为 bundle 与 okb 两条入口。
- **`ci-macos-ios`** 增加真机行的构建、打包规划与签名命令行的断言；真机的脚本在这里是 SKIP。
- **`check_provider_boundary.py`**：`libxlings.*` 只出现在进程内的传输与 `main` 的一行；xlings 的记录与命令行只出现在适配器里。
- **provider 的一致性测试**：同一套用例对两种传输各跑一遍（V17）。
- **复用车道**：先安装一个已发布的 xlings，再初始化 mcpp；断言 provider 的决定、store 只有一份、用户 SubOS 的选择不变（V16）。版本差的两格：满足需求表的最早的 xlings 与最新的（V18）。经 xlings 安装 okb 的那条入口同时断言复用的是安装它的 home。
- **端到端的运行器** 把测试的 home 定为内置；复用的用例自己给出 home。
- **复用车道的故障注入**（V21）：删除载荷、把载荷标为不完整、损坏 home 的配置、损坏 mcpp 作用域的状态、移走 xlings 的程序，各断言 §5.13 表里的一行；最后切到独立的环境并构建通过。
- **`check_compat_registry.py`** 增加内部标注的目录约束与基线文件。
- **发布** 的四段取代 `release-build.yml` 的四个宿主构建。
- 删除：`check_version_pins.sh` 里 xlings 的模式、`fetch_release.sh` 里按宿主取 xlings 的分支、`ci-windows-msvc-xlings.yml` 中以二进制为前提的步骤。

## 9. 仓库、PR 与检查点

| 仓库 | PR | 检查点（提交） |
|---|---|---|
| xlings | 一个 | §16 的 X1 至 X10 |
| mcpp | 一个 | §16 的 M1 至 M14 |
| openkal-image | 一个 | §16 的 I1：按名字启动与启动记录；文档里的记录格式；用例（镜像与原生目标、参数与环境、三种拒绝，在三个系统上） |
| openkal-platform | 一个 | 工具与载体升到带这项能力的版本 |
| xim-pkgindex | 由发布开出 | `okrun` 的新版本（openkal-image 的发布）；`mcpp` 条目改为 okb（mcpp 的发布） |
| mcpp-plugins | 一个 | §16 的 G1：§5.11 第 5 至 8 条；`dist-apple` 的文档 |
| luban-os/base | 一个 | §16 的 B1：`luban.archive`、`testkit` 与根清单的模块包装改用集合的 feature（D26） |
| openkal 的各实现 | 视 V2、V13 | 只在测量指出缺陷时 |

mcpp-index 没有改动；base 只有 D26 的一处。检查点就是 §16 的任务，先后与依赖在那里。每个检查点在本地通过构建与受影响的测试后提交；完整的 CI 在 §16 标出的边界上跑。mcpp 的 PR 在 xlings 发布之前以分支依赖 libxlings，之后换成标签。

## 10. 验证项

在实现之前用一个临时的、只有 CI 的草稿 PR 测量，结果连同运行编号写回本文。

| 编号 | 问题 | 方法 | 判据 | 不成立时 |
|---|---|---|---|---|
| V1 | 镜像形态的每步开销 | 四个宿主上：空启动 1000 次；mcpp 自构建，镜像与原生各三次；`-j16` 下的常驻内存 | 空启动 p95 ≤ 15 ms；自构建总时间 ≤ 原生的 1.05 倍；常驻内存 ≤ 原生的 1.2 倍 | `mcpp-step`；仍不成立则把共享映射纳入本轮 |
| V2 | Windows 上经向量传递的命令行 | 带空格、引号、响应文件与 `cmd /c` 的四个用例，MSVC 与 clang 各一遍 | 全部通过 | openkal-windows 修正 |
| V3 | 按名字启动，与以运行器为入口的 home（前半已运行：§5.2） | 先做一个原型：okrun 读记录启动镜像与原生程序；然后是使用者测试的全流程，镜像形态下由 okrun 运行：创建 home、安装一个工具链、经名字运行一个程序、一个需要 worker 的 hook 被报告为不可用 | 全部通过 | 回到修订 3 的做法：入口是索引里的 door |
| V4 | 镜像里的终端与中断 | 进度界面在三种终端下的对比；Ctrl-C 后无残留子进程 | 与原生一致 | `mcpplibs.os` 补接口 |
| V5 | 公开操作不写终端 | 使用者测试在关闭标准输出与标准错误的条件下跑完整流程 | 无写入失败，无输出 | 逐处改为事件 |
| V6 | #1094 的成因 | 在提出者的仓库上以相同的工具链复现，取进程树与栈 | 得到一个可重复的最小例 | 只交付停止阶段的可观察性，issue 保持打开并写明缺什么 |
| V7 | 依赖的接口头目录作为系统头 | mcpp-index 的全矩阵在该规则下构建，GCC、clang 与 MSVC 前端 | 全部通过 | §5.9 末段 |
| V8 | #1008 | D15 之后按 issue 的步骤重跑 | 构建通过 | 在本 PR 内定因 |
| V9 | 新旧 mcpp 交替打开同一个 home | `ci-upgrade` 的正向与反向各一格 | 正向成立；反向成立或点名拒绝 | home 的格式标记加一 |
| V10 | macOS 上 `host-coupled` 与工具链自带的 libc++ 头 | 以 SDK 的头构建标准库模块 | 能则选 SDK 的头；不能则该行拒绝这个契约，提示不再建议它 | 无 |
| V11 | 以 git 依赖取 libxlings | libxlings 成为成员后按 §2 第 17 条重跑；钉版的旧 mcpp 构建新 mcpp；国内车道取两个仓库 | 规划、构建、链接通过 | 自举分两级；国内车道走 git 的镜像 |
| V12 | Termux 上 okrun 可用 | 既有的 Termux 车道 | 通过 | 写入 docs/51 的支持范围 |
| V13 | 环境超过 512 项；继承的 SDK 设置到达宿主图 | 各一个最小例，在 macOS 上 | 复现并定位到层 | 复现不了则向 HuxerUI 一侧要它的现场 |
| V14 | 真机上的 bundle、签名、`.ipa`、安装、启动与退出码 | §5.11 第 3 条的脚本，在一台真机上 | 通过 | 不在本轮：没有设备。脚本保持 SKIP，文档写明未测 |
| V15 | 链入 libxlings 后的构建时间与镜像大小 | CI 的自构建时间、bundle 的大小，与今天比较 | 记录；自构建时间的增加不超过三成 | 单元缓存覆盖 libxlings；库去掉渲染之后重测 |
| V16 | 复用：经接口 A 在用户的 home 上走完 mcpp 的流程 | 先做原型。机器级与工程级的作用域在 home 之外；安装一个工具链而不激活；mcpp 自己的索引的数据与载荷在 mcpp 的 home；登记 root；并发的两次构建各装一个包；一个声明了策略的环境；`xlings remove` 掉 mcpp 在用的版本后再构建，联网与离线各一次 | 全部通过；用户每个 SubOS 的选择与配置逐字节不变；store 里每个载荷只有一份；策略被强制；离线的那次以点名的失败结束 | 逐项缩小：缺的操作补进 xlings 的 PR；仍不成立的操作在复用时拒绝并说明 |
| V17 | 一个适配器，两种传输 | provider 的一致性测试对两种传输各跑一遍，比较端口上的答案 | 答案相同；映射的代码只有一份 | 端口后面两个适配器，共用这套测试（§5.4 末） |
| V18 | 版本差 | 满足需求表的最早的 xlings 与最新的各一格；初始化之后升级 xlings、降级到不满足、卸载，各一次 | 前两格通过；升级后无变化；降级与卸载得到 `provider-unavailable`，文字点名缺的那一项 | 需求表与握手的核对逐项修正 |
| V19 | 已有的 home 升级 | 上一个发布建立的 home 与工程，升级后构建 | 记为内置；入口换成 okrun，除 okrun 外不下载；记录构建的键是否变化 | 键变化则在 CHANGELOG 写明升级后的一次重建；其他下载发生则是缺陷 |
| V20 | Luban 系统里的复用 | 在一个 Luban 系统里初始化 mcpp 并构建：用户的 home 是系统 store 的视图 | provider 是 xlings；系统层已有的工具链不下载；需要管理员的步骤给出 xlings 的命令 | 定位到层：xlings 的回答不全则补进它的 PR |
| V21 | 复用的 home 出问题时 | 在复用车道上逐项注入：删除一个在用的载荷（联网与离线各一次）；把一个载荷标为不完整；损坏 home 的配置；损坏 mcpp 作用域的状态；移走 xlings 的程序。然后 `mcpp self init --provider builtin` 并构建 | 每项的行为与 §5.13 的表一致，消息含 xlings 的原话、检查与兜底三部分；切换的命令在 xlings 不可用时成功；切换之后的构建不启动 xlings | 逐项修正；xlings 的回答缺 `code` 或命令的补进它的 PR |

### 已有的结果

| 编号 | 结果 | 处置 |
|---|---|---|
| V3 前半 | okrun 按名字启动的十一个用例在 Linux x86_64、aarch64、i686，macOS arm64 与 Windows 上通过；请求结束的传递实测（目标以信号结束，状态为 128+n） | I1 合入（openkal-image 0.8.1） |
| V6 | 在提出者的公开仓库上以同一工具链复现：扫描阶段因缺少宿主的 LLVM 头而失败，进程以 1 结束，没有挂起；挂起没有复现 | 交付停止阶段的可观察性（#1094 的那条）；issue 保持打开，写明缺少的现场：挂起时的进程树与各线程的栈 |
| V8 | 以 `mcpplibs.os` 0.4.14 的检出作路径依赖构建 mcpp：本分支与已发布的 2026.12.13.2 都通过，无 `CRC mismatch` | 不再复现；#1008 关闭并写明测量。D15 独立成立：两个程序目录给出两个实例（e2e 1101，已发布版本给出一个） |
| xlings#780 第 8 项 | `tools/ci/hosted_installers.sh v2026.12.18.1`：网站托管的两个一行安装脚本都与发布提交的脚本不同；网站仓库已合入新脚本，服务器仍提供六月的副本（`last-modified` 为 2026-06-24） | 发布校验按设计挡住发布；网站的部署由站点的维护方完成，xlings 发布前核对一次 |
| xlings#780 第 3 项 | 新 e2e：入口是不随切换移动的旧 door 时，修复前 `self update` 以 0 结束（实测），修复后以非零结束并写出安装脚本 | X11 合入 xlings 的 PR |
| xlings#776 | 新 e2e：已安装的版本来回安装五次，每次运行的都是声明的版本；修复前第四次停在旧版本（按 issue 的分析，与实测一致） | X6 合入 xlings 的 PR |
| D7 | 使用者测试在 `Home::open` 与每个写操作之后核对进程环境：修复前 `XLINGS_HOME`、`PATH`、`XLINGS_ACTIVE_SUBOS` 被写入；改为库模式下经 base 的子进程环境层陈述之后不变，xlings 的单元测试 1799 项通过 | X2 合入 xlings 的 PR，base 的子进程环境层合入 base |
| V3 后半 | 以运行器为入口的 home：使用者的测试程序以 `Home::create` 给出运行器并安装一个包，环境的 `bin` 里该名字是指向运行器的链接，旁边的 `<名字>.okrun` 由 shim 记录导出（`program`、按目录的 `prepend PATH=`、`set`），home 里没有 `xlings`；以 okrun 0.8.1 的发布物实测：这种形状的记录启动它的程序，参数、取值与 `PATH` 的先后都对 | X7 合入 xlings 的 PR；镜像形态下的全流程随 M9 在 mcpp 的车道上跑 |
| V5 | 使用者测试从打开 home 到最后一个操作捕获本进程的标准输出与标准错误：两者为空。修复前回收把每个载荷的删除写到标准输出（`profile::gc` 直接打印），改为经核心的日志，库的观察者听到 | X5 合入 xlings 的 PR |
| X9 | 使用者测试对库提供的每个读操作两种方式各跑一遍（进程内；`xlings interface <能力>`），同一个 home 上记录的种类与字段相同（七项）；新增的操作各有同名能力，接口协议 1.22 | X9 合入 xlings 的 PR |
| V7 | 本地的 e2e：构建、模块、目标行（含 openkal 的图供给的 libc++ 与 musl）与依赖各组通过；层的供给者编译自己时保持自己的目录为 `-I`、在前，否则 libc++ 的 `<cstring>` 找不到它自己的 `<string.h>`（实测）；嵌入到消费方编译的包的目录仍为 `-I`，否则 musl 的私有 `features.h` 先于公开的被找到（实测） | 全矩阵在 mcpp-index 的 CI 上跑 |
| P1 | 以已发布的 xlings 2026.12.18.1 的接口在一个 home 上做项目作用域的安装（`XLINGS_PROJECT_DIR` 指向只含 `xlings.toml` 的目录）：home 的配置与 `subos/default` 的目录树、状态文件安装前后逐字节相同；作用域的状态在声明旁的 `.xlings/`，环境是 `.xlings/subos/_`，头文件包的视图放在那个环境里；载荷路径由 `install_targets` 记录给出。命令行的 `install --no-declare` 在同一情形下另走一条路径，不是端口用到的 | 机器级的作用域（§5.13）按项目作用域实现，xlings 一侧不缺操作 |
| V11（本地） | 钉版的 2026.12.13.2 构建链入 libxlings 的 mcpp：规划、构建、链接通过，xlings 与 base 两个仓库以提交取得；全新的 mcpp home 经进程内的传输完成 `self init`、安装工具链、构建并运行一个工程，registry 里没有 xlings 程序 | 国内车道与构建成本随 P4 在 CI 上测 |
| 进程内传输的并发 | 网络检查对每个端点并发地探测；库的操作在一个进程里逐个执行，探测因此变成依次执行，不可达的端点各等满超时（推算）。探测不读 home，xlings 一侧改为不经逐个执行的锁（`run_apart`），使用者测试在另一个操作的观察者里发起探测并结束 | 合入 xlings 的 PR |
| 进程内的 hook 环境 | 进程内时 mcpp 交给 xlings 程序的变量（安装 hook 的 `MCPP_*`、本次运行的 `XLINGS_*` 来源与时限、`PATH`）到不了 hook：hook 的 `os.getenv` 读的是 mcpp 进程自己的环境，hook 启动的命令经 libxpkg 自己的进程层取 `environ`。改为调用陈述变量（libxlings `Call::variables`），库在调用期间经子进程环境层陈述、调用后逐个复原；嵌入时 hook 的 `os.getenv` 经 libxpkg 0.0.78 的 `HostPorts.getenv`，命令经进程层的 spawn。使用者测试：hook 读到的与它启动的命令收到的都是调用陈述的值，本进程的环境不变 | 合入 xlings 的 PR；libxpkg 0.0.78 发布并进 mcpp-index；mcpp 以 `run::started_environment` 给出，与进程外是同一份 |
| gcc 的 specs 改写 | 全新的 mcpp home 经进程内的传输安装 `gcc@16.2.0`：config hook 以 `<bindir>/xlings script` 运行 gcc-specs-config，以 127 失败（registry 里没有 xlings 程序，实测）。改为在 hook 里读入脚本的文件、调用它的 `xpkg_main`（xim-pkgindex#2163）；同一个 home 换上改后的 gcc.lua 后安装、改写 specs、构建并运行通过 | xim-pkgindex 合入；配置写出的内容不变，不升 revision |
| V16（本地的一部分） | 以分支构建的 xlings 建一个隔离的 home，`self init --provider xlings --xlings-home` 之后：配置记录两个键，`<MCPP_HOME>/scope/xlings.toml` 声明 mcpp 的索引，ninja 与 patchelf 的载荷在那个 home 的 store。修复前那个 home 的 `subos/default/bin` 出现 ninja 与 patchelf 的 shim（作用域登记为已知项目后，它选中的版本进入全局的路由表），用户 shell 里的 `ninja` 变成「此 SubOS 未安装」而不再落到系统的 ninja（实测）。xlings 增加不选择任何版本的安装（`keepSelection`，协议 1.23），并在调用的边界保证作用域的选择不变（从 store 放置的脚本包曾被选中，实测）；之后那个 home 的各环境的 `bin` 不变 | 合入 xlings 的 PR；mcpp 在机器级作用域的安装都带它，需求表加 `install_keep_selection` |
| xim-pkgindex 的 luban 车道 | xlings 2026.12.17.1 起归档里没有 `bin/luban`（生态拆分），luban-os/luban 尚无发布：凡改到 gcc、binutils、git 等包的 PR，`luban_agent_workspace` 都失败 | xim-pkgindex#2164 合入：该车道安装仍带 luban 的最后一个发布 2026.12.5.3 |
| GitCode 镜像的工具 | okrun 0.8.0 运行 gitany 2026.12.6.3 时拒绝（镜像 import 的 `kal_process_channel` 不再提供），与 okrun 索引条目的注释「更早一组的镜像也能运行」不符；okrun 0.7.3 能运行 | 2026.12.18.1 的镜像以 0.7.3 完成并逐个核对 sha256；gitany 以新平台重建或 okrun 补回旧导入，记入报告 |
| 索引缺版本的拒绝（V17 的一项） | 全量 e2e 的 refresh/949：进程内安装一个本地索引没有的版本，问题的代码是核心的 `xvm.constraint_unsatisfied`，适配器把它原样当作接口的错误码，刷新策略未被触及。xlings 2026.12.17.1 起，接口对同一情形只写 `diagnostic` 记录并以兜底的 `E_INTERNAL` 结束，进程外同样触不到策略；库的观察者听不到这条记录（只收进 `Problem`） | 库的观察者听到每条诊断，与接口的记录相同（合入 xlings 的 PR）；进程内的问题按库的种类映射为接口的错误码，其余为 `E_INTERNAL`；两种传输共用的 `call` 把错误级的 `xvm.constraint_unsatisfied` 记录读作 `E_NOT_FOUND`（数据表 `kNotFoundDiagnostics`）；需求表加 `diagnostics` |
| 复用时的镜像建议 | 全量 e2e：复用的 home 里网络问题的建议仍写 `mcpp self config --mirror`，而那条命令在复用时被拒绝（`provider-not-owned`） | 镜像的归属在读配置时陈述一次，建议写出 `xlings config --mirror`；docs/25 与 explain 写明 |
| 进程内建立 registry 的时机 | 全量 e2e 的 919、46：读配置时 `Home::create` 建立 registry，而建立时为默认环境查运行时会同步索引：冷 home 上 `self config --mirror GLOBAL` 用时 15.8 s、12 次连接（strace），`--offline self init` 仍经代理下载索引，因为 `Home::create` 不带 `Call`，mcpp 陈述的不可达网络到不了它（实测） | registry 在某个操作第一次需要它时建立，读配置只写 mcpp 的记录（索引、镜像、上游，`.mcpp-registry.json`），建立时按记录陈述；离线不建立；`Home::create` 改为最后接受 `Call`（合入 xlings 的 PR） |
| 进程内的索引快照 | 全量 e2e 的 990：`fetch --from` 把 bundle 的快照交给 `index::adopt` 之后，离线安装仍报「索引无法获取」：目录对象在进程内只建一次，adopt 放下的副本在同一进程里读不到；进程外每条命令是新进程，所以以前不出现 | 放下副本后重建目录对象（合入 xlings 的 PR） |
| 以 `[xlings] binary` 立替身的用例 | 全量 e2e：十个用例以 `[xlings] binary` 指向假的 xlings 程序，D4 之后该键被忽略，用例落到进程内的传输（网络失败或断言不符）；687 验证的内置 xlings 已不存在 | 测试支持提供满足需求表的替身（`stand_in_xlings`）与复用配置（`reuse_xlings`），这些用例改为复用替身所在的 home；687 退役，由「registry 不内置 xlings，指名它的两个键被忽略」的用例代替；990、1004 与 163 第 4 步去掉对 xlings 程序的依赖，920 改由 doctor 经进程内的探测核对 HTTP 与 TLS 的拒绝 |
| bundle 导入时 registry 的运行时 | 全量 e2e 的 990（本地，`unshare -rn`）：`fetch --from` 的第一次 adopt 建立 registry，建立时默认环境的运行时在 bundle 的快照放下之前就绑定；没有网络时取内建的 `glibc@2.44`（`runtime_source: fallback`），bundle 只带 2.44.3，安装停在缺 2.44 的归档。有网络时通过，是因为建立过程在 `XLINGS_NET_UNREACHABLE` 下仍取了索引的 artifact（离线泄漏）；已发布的 mcpp 经 xlings 程序时 adopt 不建立默认环境，因此不出现 | xlings：`CreateOptions::bundle` 与 `init_home` 的 `bundle`（feature `home_create_bundle`，协议 1.24），离线的索引同步不取 pointer 与 artifact；mcpp：导入前以 bundle 建立 registry（`make_from_bundle`）。990 在命名空间内外都通过 |
| 文件给出的环境（M7）的库操作 | 落实 §5.7 时核对 libxlings：按声明与锁安装一个项目作用域（锁的保持、锁与声明的核对、`[envs]` 与 `[policy]` 的采纳）只在命令行一侧（`xlings install` 不带包），库没有对应的操作；`environment::info` 也不回答锁是否满足声明 | xlings：`install::declared` 与能力 `install_declared`（feature `install_declared`，xlings-lock XL-9），两者都不写声明与锁，锁不满足时为 `scope.lock_stale`；声明按平台读取改由视图的 `declared_on` 一处给出，命令行同读。mcpp 的需求表加入该 feature 与能力 |
| 文件给出的环境的运行时 | 本地：以 `subos = { path }` 构建，项目的 SubOS（`subos/_`）没有 `subos_info`，按命名 SubOS 的读法绑定运行时会落到宿主的 glibc，链接的密闭检查失败 | 项目 SubOS 是其下层环境之上的视图（XT-34）：运行时取 mcpp 的默认环境，`bin` 取文件的 SubOS；选择（声明与状态目录）进入运行时契约与它的记录 |
| 文件给出的环境与快速路径 | 本地：锁改为不满足声明之后，`mcpp build` 以快速路径结束（0.01 s），拒绝没有发生：声明与锁不是 build.ninja 的输入 | 声明、它的锁与所在目录新于图时，快速路径落回 prepare |
| 一个 GCC 模块缺陷 | xlings 的新翻译单元同时导入 `xlings.core.xim.commands` 与视图的三个模块并实例化 `std::map` 时，GCC 16 读 `xlings.core.xvm.commands` 的 BMI 报 `failed to read compiled module cluster: Bad file data` 与 `failed to load pendings for std::map`；删除该 BMI 重建后依旧 | 按层拆开：读声明的部分在视图（`xlings.core.view.declared`），安装在命令模块的一个实现单元；缺陷登记到上游缺陷的登记 issue |
| 冷 home 上的诊断 | e2e 的 listing/22 与 subos/604：`mcpp self doctor` 的「package home」一项以 `system_status` 询问内置 registry，进程内的传输为这次询问建立 registry；离线时连 home 目录也被建立 | 对一个尚未建立的 registry，只读状态的查询（`system_status`、`payload_status`、`store_upstreams`、`store_duplicates`）回答它持有的东西，即没有，不建立它；冷 home 上的诊断不改变 home |
| 每次运行的陈述与锁 | e2e 的 xlings/331：没有声明 xlings 的工程在输出里出现 `[xlings] waiting for another xlings to finish with this home`。每次读配置都以 `set_store_upstreams` 写上游，并以 `Home::create` 把已建立的 registry 带到陈述；两者都持 home 的状态锁，后者还重排布局，所以并发的安装让构建等待（`MCPP_VERBOSE` 下的调用记录） | 上游先读后写，相同时不写；已建立的 registry 只在陈述变化时带到陈述。陈述的记录跟随 registry：带到陈述失败时记录回退，下一次运行重试；`--mirror` 设到已建立的 registry 时记录随之更新，之后的变化不会把镜像改回去 |
| 命名 SubOS 的用例 | e2e 的 subos/221、machine/205 与 runtime/binding 的三处在 `.mcpp/.xlings/subos/<名>` 手写环境；§5.7 之后命名的 SubOS 是 mcpp 生成的声明的环境 `.mcpp/.xlings/subos/_`，名字写在 `.mcpp/xlings.toml` 的 `[subos] name` | 用例改为 `_`；205 核对生成的声明，而不是旧的 `.mcpp/.xlings.json` |
| registry 的入口与环境的名字 | e2e 的 subos/686：`self init` 之后 `subos/default/bin` 里没有 ninja 与 patchelf：内置 registry 没有入口程序，库不为环境写 shim（`registry/bin/xlings` 已不存在） | M9：入口是钉版的 okrun |
| registry 的入口（M9） | 本地：全新 home 的 `self init` 安装 okrun 0.8.1 并以它为入口：`subos/default/bin` 里 ninja、patchelf 是指向 okrun 的链接，旁边的 `<名字>.okrun` 写明程序，经名字运行两者通过，registry 里没有 xlings 程序。较早的 mcpp 建立的 registry（名字是指向 `bin/xlings` 的链接）：入口改为 okrun 之后链接仍指向 `bin/xlings`，删除旧程序后悬空（实测）。原因：shim 的分类把指向入口以外的链接当作别人的文件，不动 | xlings：入口变为运行器的 home 把指向原来的 `bin/xlings` 的链接视为自己写的、过期的 shim，改指运行器，程序自己的名字不再保留（`tests/libxlings_entry_change`）；mcpp：入口装好并陈述之后才删除旧程序（`src/compat/registry_entry`） |
| V19（本地） | 以已发布的 2026.12.13.2 建立 home（以用户的 registry 为上游）并构建一个工程，再以本轮的 mcpp 构建：记为内置；入口换成 okrun（自上游链接，没有下载），`registry/bin/xlings` 删除；构建目录沿用，没有重新编译。第一次测量时出现「the base changed」的整体重建：运行时契约的文本为文件给出的环境加了两个字段，对其他选择也写成空字段 | 两个字段只在文件给出的环境的契约里出现，其他选择的契约与此前逐字相同；复测沿用构建目录 |
| V9（本地） | 同一个 home 上新旧交替：新版之后以 2026.12.13.2 构建，它重新取得 `registry/bin/xlings` 并构建通过，名字仍是指向 okrun 的链接（它把这些链接当作别人的文件，不动），okrun 以记录启动；再以新版构建，陈述未变，不再改动 home | 反向成立，home 的格式标记不必加一；旧版重新放回的 `bin/xlings` 留在原处，只在入口切换的那一次删除 |
| V9（本地与 CI，复用 provider 的 home） | 机器上有满足需求表的 xlings（2026.12.20.1）时，本轮的 mcpp 在全新的 home 里以 provider `xlings` 初始化，`config.toml` 记下 `[xlings] home = <那个 home>`；2026.12.13.2 随后在同一个 home 里拒绝：`[xlings] home = "…" is a home mcpp did not make; to reuse its packages, name it as an upstream instead`（退出 4）。CI 的 release-form / pack 把一个缓存的 home 先后给钉版的自举与本轮的引擎用：下一次运行里自举的索引刷新以 127 失败，沿用缓存当天的索引，找不到之后发布的 `mcpplibs.os` 0.4.16 | 反向以点名拒绝成立（V9 的判据）；pack 的自举与引擎各用一个 home（`PACK_HOME`），各自缓存 |
| 借用的 registry 的入口 | e2e 的 xlings/1067：`registry` 是另一个 home 的 registry 的链接时，入口的陈述经链接写进了那个 registry，`runner_entry` 换成了借用者的路径拼写 | 入口与陈述一样，只由 registry 的拥有者写：借用的 registry 不取得、不陈述入口 |
| 镜像形态的宿主判断（P3 的一项） | 以本轮的 mcpp 构建 `x86_64-openkal` 的 mcpp：清单缺 openkal 行时被拒（gcc 不能产出该目标）；补上行与 `src/native/openkal` 之后，第一处错误是 `mcpplibs.os` 的 `exe_suffix`、`path_list_separator` 只在原生目标上是常量（24 处）。更大的一类是编译期的宿主判断：`mcpplibs::os::is_windows/is_macos/is_linux` 的分支 189 处、分布在 51 个文件，`mcpp::toolchain::platform` 的宿主常量（`name`、`host_arch`、库的前后缀等）67 处；在镜像里它们都取 openkal 的值，镜像在 Windows 上会按非 Windows 行事。§2 第 16a 条「其余经 `mcpplibs.os`」只对系统调用成立 | 宿主的事实改为运行期回答：`mcpp.toolchain.platform` 的宿主常量改为函数（原生目标上仍是常量表达式，镜像里问 `mcpplibs::os::host()`），约定取 `mcpplibs::os::conventions()`；按宿主分支的代码改为运行期的分支，需要某个系统的模块时用 `mcpplibs.os` 的各系统模块（镜像里同样提供）。这是 M10 的主体 |
| 锁的互斥（D28） | 本机实测：一个进程持有 `flock` 时另一个进程对同一文件取 OFD 写锁成功，反过来也成功；同一个打开的文件描述可以同时持有两者。openkal-linux 0.28.1 的 `kal_fs_lock` 只取 OFD。macOS 15（openkal-macos 的 CI）：OFD 的整文件锁排斥 `flock`，两个次序都是，区间锁也排斥 | openkal-linux 0.28.2：整文件锁先取 OFD、再取 `flock`（`tests/a_whole_file_lock_excludes_the_kernels_flock`，在 0.28.1 上失败、在 0.28.2 上通过）；openkal-macos 只加测试；mcpp 的锁改为 `mcpplibs.os` 的 `fs::lock`，`src/native` 删除 |
| 镜像形态的自构建（M10） | 以本轮的 mcpp 构建 `x86_64-openkal`：宿主事实改为运行期之后通过编译；封装（okld check）拒绝 `mcpplibs.os` 在镜像里不定义的名字：`posix::set_creation_mask` 与 `windows::` 的代码页、长路径、注册表、可写的盘符（os 的设计：镜像不调用 Win32，这些是 okrun 或原生构建的事）。镜像经 okrun 运行，`self env` 与原生逐字相同；构建一个工程时，规则启动的 `engine/epoch-4/mcpp` 是镜像文件本身，不能执行；改为运行器加启动记录之后，运行器的副本没有可执行位（镜像里的 `copy_file` 不带权限） | 这五个 Win32 事实保留为原生 Windows 构建的编译期分支，镜像取旁边已有的退路，`self doctor` 说明长路径在镜像里不可知；`--system` 在镜像里报告不能设置创建掩码；引擎链接按 D9；复制之后以 `mcpplibs::os::fs::set_executable` 标记。镜像构建并运行一个工程通过 |
| V1（本地） | 引擎经构建目录的链接启动 30 次（`--version`）：镜像形态（运行器加启动记录）中位 1.4 ms、p90 1.6 ms；原生 1.1 ms、1.2 ms | 每步多 0.3 ms，每个编译步骤启动引擎一至三次，相对编译本身可以忽略：在预算内，不需要 `mcpp-step` |
| D9 的链接在 Windows 上（CI） | 测量 Windows 工具运行时的工作流（`measure-windows-tool-crt`）隐藏系统目录里的 VC++ 运行库后，经图运行 moc 与 lrelease 的两步以 0xC0000135（找不到 DLL）结束：候选是旁边放着自己的 C++ 运行库的原生 mcpp.exe，图启动的是 `engine/epoch-N/mcpp.exe`，那里只有程序。此前经图启动的是引擎自己的路径，所以未暴露；`$mcpp` 规则一直经链接，同样受影响，只是这一测量不运行它们 | 原生引擎所在的宿主没有记录的库路径（没有 rpath）时，链接旁边放入引擎目录里的每个 `.dll`（硬链接，做不到时复制），条件取自工具链模型的宿主事实而不点名系统；镜像形态不需要，运行器是静态的 |
| okb 的输出名（M13，本地） | 以 `-o mcpp-<版本>.okb` 打 okb：被分派格式的树按 `-o` 的名字暂存，而 `.okb` 不是归档后缀，树于是暂存在输出文件自己的路径上，okld 写不了它（`cannot be written`）；不带 `-o` 时两者名字不同，所以此前未暴露 | 被分派格式的树在名字不以任何归档后缀结尾时去掉扩展名暂存，树与文件是两个路径；修正之后又测得 `-o` 指名的文件根本没有写出（产物留在 `target/dist/`），于是 `-o <文件>` 把唯一的产物写到那个名字，产物不止一个时拒绝并给出 `-o <目录>/`；单元用例 `PackDispatch` |
| 发布的形态（M13，本地） | 以本轮的 bundle（五个宿主的运行器、两个架构的镜像）生成模式 2 的清单：`hosts` 与 `arches` 从归档读出；由它裁出五个 wheel，Linux x86_64 的装进一个 venv 后 `mcpp --version` 回答版本，`self env` 的 home 是用户的 `~/.mcpp`；macOS 两个运行器的 `LC_BUILD_VERSION` 都是 14.0 | wheel 的 macOS 标记取运行器写的最低版本；候选与各渠道的实机安装由发布的候选与发布后的全新安装车道验证 |
| K1（本地） | 干净的 home 以 xlings 2026.12.18.1 的 bundle `self install`，以本地 okb 与改写后的 recipe 安装 `mcpp@2026.12.19.1`：安装成功，运行失败，原因见 §5.14 第 10 项。换上本轮 xlings 分支构建的 door 之后，经记录启动的 `mcpp --version` 回答 2026.12.19.1；以本轮分支的分派（无记录的路径）经 2026.12.18.1 与本轮的 door 启动，`--version` 与 `self env` 都回答。`self env` 的 provider 是 `builtin`：2026.12.18.1 的握手不满足需求表 | 修正并入 xlings 的 PR；索引的客户端下限提到 2026.12.19.1；以发布后的 xlings 与索引条目再做一次完整的 K1（Z1） |
| V16、V18（本地，复用车道） | `.github/tools/reuse_lane.sh` 以本轮的 mcpp 与分支构建的 xlings 2026.12.19.1：不陈述 provider 的 `self init` 复用该 xlings 并记下它的 home；新工程构建并运行，gcc 16.2.0 及其闭包在那个 home 的 store，mcpp 的 registry 没有载荷，root 在 `data/roots/mcpp/`；用户先选中的 ninja 1.12.1 仍是 shell 运行的那个，mcpp 的钉版 1.13.2-mcpp.1 装在同一个 store 里而不激活。xlings 2026.12.18.1（握手缺六项特性、四项能力）：home 记为内置并说明缺什么，那个 home 的 store 不变。发现一处措辞：复用时引导行写「Updating ninja 1.12.1 -> 1.13.2」，像是改了用户的 ninja | 引导行改为「装在 home 的 ninja 旁边，它的选择不变」；车道进入 CI（§8）：低于需求表的版本、第一个满足的版本、最新版本，Linux 带故障注入，macOS 与 Windows 核对决定、store 与选择 |
| V21（本地，复用车道） | 删去在用的工具链载荷：下一次构建重新安装，与第一次是同一条路径。mcpp 作用域的状态不是 JSON：修复前 xlings 对这个作用域的每次安装都以「cannot observe metadata」失败且不写文件名。损坏 xlings home 的配置：作用域里的安装不读它，构建通过。移走 xlings 的程序：每次运行 `provider-unavailable` 并给出两条出路；`mcpp self init --provider builtin` 却以「is a home mcpp did not make」拒绝，`MCPP_XLINGS_PROVIDER=builtin` 的单次出路同样：配置里复用的 home 被当成 registry 的位置读了 | 作用域的状态：xlings 把读不了的项目状态留在原处旁边（`.unreadable`）并随安装重建，写出 `scope.state_rebuilt`（xlings 规范 derived-state §8），mcpp 原样转述；切换：文件里 provider 为 xlings 时它的 `home` 不作 registry 的位置读，e2e 的 provider 用例以一个真实形状的 home 覆盖两条出路。「载荷里的程序启动不了」与「root 的目录不可写」两行不在车道里注入，由既有的 e2e 覆盖（`store/roots` 的降级） |
| V13（本地） | Linux 上原生与镜像形态各以 765 个环境变量构建并运行带构建程序的工程：通过，没有复现「超过 512 项」 | 两个用例进入 e2e：`run/environment`（700 个变量到达 mcpp 启动的程序）与 `macos/rows`（`SDKROOT` 指向 iPhoneOS SDK、`IPHONEOS_DEPLOYMENT_TARGET` 已设时宿主图照常构建并运行），macOS 的结果由 CI 给出 |
| V10（CI 探测，mcpp#1107） | macos-15、Xcode 16.4、LLVM 23.1.3：工具链的 `std.cppm` 以 SDK 的 libc++ 头文件预编译失败（`'flat_map' file not found`）；以工具链的头文件与 `std.cppm` 编译、链接系统的 libc++，一个只用 `println` 与 `ranges::sort` 的程序链接成功。#1091 的报告是另一种程序：用到系统 libc++ 没有的新 ABI 符号时链接失败 | SDK 的头不能用，按判据「不再建议它」：Mach-O 上 `build/cxx-runtime-identity` 的提示改为让对象留在一个映像之内，并写出 host-coupled 的限制。显式的 host-coupled 不拒绝（实施时改定）：它在 macos-15 上实测让异常与 error category 跨映像成立（#646 F2），失败只在用到新符号时出现，拒绝会让今天能构建的工程失败；docs/20 写明限制 |
| V15（本地） | 编译命令：main 1283，本分支 2169（+886，libxlings、xlings 的模块与 base）。干净构建（空的单元缓存，16 个作业）：main 以钉版 2026.12.13.2 121 s、用户态 1369 s；本分支以本轮的引擎 233 s、2895 s。单元缓存已有条目时：main 115 s，本分支 134 s（+17%）。2026.12.13.2 构建本分支时缓存帮不上：`mcpplibs.openkal` 的一个单元没有与机器无关的地址，它与导入它的 `mcpplibs.os`、`luban.platform`、libxlings 每次都编译（221 s）；本轮的引擎给它地址，它们进入缓存 | 冷构建超过三成，带缓存的构建在判据内。CI 的自构建用钉版引擎，Z2 把自举钉版前移到本发布之后缓存覆盖 libxlings；在那之前 build-linux 从约 17 分钟升到约 29 分钟 |
| V22（CI，measure-windows-tool-crt） | 本轮的 mcpp 在 `~/.mcpp` 装好 msvc 14.44.35207 之后，2026.9.28.1 在同一个 home 构建：`xpkg payload missing`，msvc 的载荷目录随后不存在，候选者记录的边因此找不到运行时（M-b 失败）。原因：2026.10.16.1 之前的 mcpp 只信 `.mcpp_ok`，没有它的载荷先移开再安装；registry 里已没有 xlings 程序，它经自带的 xlings 安装，那个 xlings 按记录回答已安装，什么也不装；移开的目录只有顶层有 `bin`、`lib`、`include` 时放回，msvc 的顶层是 `VC/`。main 上同样的测量通过，因为那时 registry 的 `bin/xlings` 会重新安装 | 不为 2026.10.16.1 之前的版本补写 `.mcpp_ok`：2026.10.16.1 至 2026.12.13.2 装的载荷同样没有它，补写只覆盖一部分。可共用 home 的旧版本是上一个版本（V9）；docs/25 写明更早的版本不能共用以及它的后果。测量的 M-c 只读旧版的边，改为让旧版用自己的 home |
| V23（CI 的 e2e 914，本地复现） | 914 的 B 以 `find -newer <标记>` 判断上游被写，在 CI 上报 gcc-runtime 16.1.0 的五个文件被写。原因不在被测的 home：这个归档里每一项的时间是 -32400（1970-01-01 00:00 +09:00，打包时的时区错位）；mcpp 原生的进程内 libxlings 解开后时间是 -32400，xlings 2026.12.19.1 的 ok 镜像解开后同一个 ext4 上读作 15032385535（2446 年）。CI 上 `~/.xlings` 由镜像形态的 xlings 装了它，上游链接它，B 把 2446 年的文件当成刚写的。本地以一个装有它的 xlings home 作 `HOME` 复现了同样的五个文件，没有任何并发的写入者 | 914 的 B 改为比较每个可达文件的路径、大小与时间（之前与之后），不再与标记比较；它仍能看出任何写入。两处缺陷记下：gcc-runtime 16.1.0 的归档带 1970 年之前的时间；ok 镜像把 1970 年之前的时间设成 2446 年（原生路径正确），这样的文件作为构建的输入会让依赖时间的工具一直认为它更新。两者都不挡本轮，实测：gcc 16.1.0、16.2.0 与 llvm 23.1.3 的载荷没有 1970 年之前的文件，glibc 2.44.3 有 2398 个，时间都是 0（不是负数）；构建的依赖文件只列包的源码，不列工具链与 C 库的头文件（抽查 mcpp 自身的构建），所以这些载荷里的时间不决定重建 |
| V4（CI，候选的 macos-arm64） | 镜像形态的 mcpp 以 `mcpp run` 启动一个长时间运行的程序，向进程组发 INT、向 mcpp 发 TERM：10 秒后程序仍在。原因：`mcpplibs.os` 0.4.14 的 `exec` 在不替换映像处（镜像、Windows）把程序放进自己的单元并要求生命期绑定，macOS 拒绝 `KAL_SPAWN_BOUND_LIFETIME`，绑定不成立，中断也到不了另一个单元。Linux 与 Windows 的候选通过 | `mcpplibs.os` 0.4.15（mcpplibs/os#37）：那个单元在本程序持有终端前台时取得前台，对本程序的结束请求（发给进程组的 Ctrl-C、单独的终止）转给程序；kill 这类本程序观察不到的结束只在系统绑定生命期处传达。mcpp 的清单与 `kLauncherOs` 钉 0.4.15；候选的 V4 断言不变。只升 os 之后 macOS 的候选仍失败：mcpp 自己的中断观察线程在请求到来时先结束 mcpp（`finish`、`end_as_requested`），`exec` 每 50 ms 一次的检查来不及转达；Linux 上绑定的生命期把程序一并结束，所以只在 macOS 上看得见。mcpp 交给它启动的程序之后，观察线程让开（替换映像时它随映像消失，效果相同） |
| V24（CI 的复用车道，本地复现） | 复用车道第一次遇到达到下限的 xlings（2026.12.19.1，Linux 与 Windows）：mcpp 记下 builtin。原生构建的 mcpp 在同一个 xlings 上记下 xlings；镜像形态（`okrun mcpp.oke`）说「its owner cannot be read」。原因：openkal 不定义属主（它的 SPEC 第 11 条第 6 项把属主留给环境），`mcpplibs.os` 的镜像后端对每个节点答「不知道」，信任检查拒绝每一个 home，所以发布形态的 mcpp 从不复用机器上的 xlings，`[xlings] upstream` 也一样 | `mcpplibs.os` 0.4.16（mcpplibs/os#38）：镜像向系统自己的程序问属主，与它问有效用户的做法相同（Linux 与 macOS 的 `stat -L`，Windows 的 `Get-Acl` 与 `whoami`）；`writable` 在 Linux 与 macOS 上问 `test -w`。本地 19 个套件作为 x86_64 镜像通过；os 的 CI 在三个系统上跑镜像。这条进入发布的级联：os、mcpp-index、base、xlings、mcpp |
| V25（CI 的单元测试，本地复现） | 单元测试的归档由钉住的 bootstrap（2026.12.13.2）写出，由本轮的 mcpp 读：mcpp 的依赖改为 mwrap 合集之后，e2e 程序带上合集的上游声明，2026.12.13.2 的写者把 imgui 的 `LICENSE.txt` 与 freetype 的 `LICENSE.TXT` 放在同一个测试的目录里，读者把只差大小写的两个名字当成同一个成员两次而拒绝整个归档（8 个分片里 5 个失败）。本轮的写者已按读者的比较放置（e2e 1103），但 CI 的写者在 bootstrap 越过本版之前不变 | 测试归档的读者按解开所在的文件系统比较成员名：只差大小写的两个名字，只在那个文件系统把它们当成同一个文件时拒绝（大写命名的探针以小写向 `path_identity` 问）；包的解开在所有系统上照旧拒绝。SPEC-015 v1.2 §4；unit `PackUnpack/NamesThatDifferInCaseAlone`；本地以 2026.12.13.2 写、本轮读，通过 |
| V17（代码与车道） | 两种传输在 `execute_` 之下汇合：有程序时是 `xlings interface <能力> --args <json>` 的进程，没有时是 libxlings 的 `call_lines`，两者都把接口的 NDJSON 行交给同一个 `on_line`；之上的能力、映射与错误码只有一份。进程内的传输由全量 e2e 覆盖；进程的传输由复用车道（真实的 xlings 2026.12.19.1：决定、安装、store 与 root 的查询、故障注入）与 e2e 的 provider 用例（替身程序）覆盖。同一套用例对两种传输各跑一遍没有做 | 判据中「映射的代码只有一份」成立，端口后面是一个适配器；不另加一个把全量 e2e 换成进程传输的车道：两条路径在 `execute_` 之上没有分支，差别只在传输本身，复用车道已经以真实程序走过它 |

## 11. 发布顺序

1. openkal 家族（家族既有的顺序：先实现，进索引，再镜像工具与平台）：openkal-linux 0.28.2（D28）进索引；openkal-image 的三个包（okrun、okld、openkal-tools）以一个版本发布、进索引；openkal-platform 发布、进索引；okrun 的发布二进制、国内镜像与 xim-pkgindex 的 okrun 条目。base 的 B1 已合入（base 以提交被钉，不发布）。`mcpplibs.os` 以版本范围取实现，不发布。
2. xlings 的 PR 钉 mcpp 2026.12.18.1，CI 全绿，自审，合入并发布（含 libxlings）；发布开出 xim-pkgindex 的 PR。
   **索引的客户端下限随之有一个先后**（xim-pkgindex#2166）：下限之下的客户端只读下限提高之前的快照，它的 `xlings self update` 只能取到那个快照里有的 xlings。所以 xlings 2026.12.19.1 的条目先合入并由 main 发布成快照，再以 2026.12.18.1 与起点集里最早的版本经那个快照（GLOBAL 与 CN）更新到 2026.12.19.1，之后才合入把下限提到 2026.12.19.1 的 #2166，最后是 mcpp 自己的索引 PR。反过来做，每个旧客户端都被告知去更新到一个它取不到的版本，也只看得到旧快照里的 mcpp。这个次序由 #2166 里的检查机械地守住：提高的下限必须已由基线的 `pkgs/x/xlings.lua` 在三个平台上提供（`.github/scripts/check-floor-servable.py`，下限变化时启动 tools 工作流）。
3. mcpp 的 PR 以第 2 步的发布提交钉 libxlings，默认平台与 okrun 换成第 1 步的版本，锁文件取 openkal-linux 0.28.2，CI 全绿，自审，合入并发布；发布开出 xim-pkgindex 的 PR。mcpp-plugins 的 PR 以这个 mcpp 验证后合入。

**次序是先 xlings 后 mcpp（修订 12）。** 修订 11 曾改为先 mcpp：xlings 的图经 `mcpplibs.os` 0.4.14 含有 mwrap 集合，它当时钉的 mcpp 2026.12.13.2 把 aarch64-openkal 一腿的条件导入按宿主目标扫描，带着那一腿的 `-ffixed-x18` 失败（xlings 的 CI 的 image 车道，本地复现）。这个修正已随 mcpp 2026.12.18.1 发布（mcpp#1104），xlings 钉它即可构建镜像，约束不复存在。先 xlings 的理由：mcpp 以 xlings 主线上的发布提交钉 libxlings；先 mcpp 时钉的是 PR 的提交，squash 合入后它不在任何分支上，发布的源码要经 PR 的引用才取得到，还要在发布后再做一次钉版提交。
4. 生态核对：mcpp-plugins、mcpp-index 的矩阵、从上一个发布升级、国内镜像的全新安装。
5. 两次钉版提交：mcpp 的自举钉版指向新版本；xlings 的钉版指向新版本，同一提交里删除它改写启动器的一段脚本（#1090 之后不再需要）。

第 5 步是每次发布后都有的收尾，不引入新的行为。能被复用的第一个 xlings 是第 3 步发布的那个；更早的 xlings 所在的机器上，mcpp 用内置的 registry 并说明原因。

### 11.1 Windows ARM64（修订 15）

**版本。** mcpp 与 xlings 的这一版都是 2026.12.20.1。xlings 2026.12.19.1 已经发布，仍是索引的客户端下限与复用的下限；`mcpp.toml`、`version.cppm` 与 CHANGELOG 里 mcpp 自己的版本改为 2026.12.20.1，说 xlings 版本的地方不变。

**原则。** 引擎给出通用的能力：Windows ARM64 作为宿主和作为目标，三条路线都是数据行，引擎不偏向哪一条。缺的工具链与载荷作为包进 xim-pkgindex。外部开发者与构建插件在 `mcpp.toml`、`config.toml` 与插件里选路线。mcpp 自己的分发物（okrun、启动器、xlings 的 door）在编译器能实现处走 openkal 的排布，在 openkal 与 mcpp 的生态里闭环（windows-aarch64 上不能，见 W2）（AGENTS.md §2：机制在引擎，事实在数据）。

**事实。**「实测」指本轮测过，「代码」指读的是 2026-12-20 的主线。

| 编号 | 事实 | 来源 |
|---|---|---|
| W-F1 | `aarch64-windows-gnu` 是 builtin.toml 的 preview 行，由 `mingw-llvm` 提供（llvm@23.1.3 与 mingw-w64-sysroot@20261104-2，任何宿主）。没有 `aarch64-windows-msvc` 与 `aarch64-windows-musl` 两行；`x86_64-windows-musl` 由 `openkal` 提供，平台 openkal-platform 0.33.4 | 代码 |
| W-F2 | okrun（openkal-image 的 tools）可以从 Linux 以 `--target aarch64-windows-gnu` 交叉链接，得到 PE32+ Aarch64 的 `okrun.exe`，前提是两处修正。(a) mcpp 给编译器的 `--sysroot` 是 paired sysroot，但 build program 收到的 `MCPP_TOOLCHAIN_SYSROOT` 是空的，与 docs/30 的约定不符；(b) openkal-windows 生成的导入库标成 x64（链接报 `machine type x64 conflicts with arm64`），并且总是生成：它的 `libkernel32.a` 只有 45 个名字，排在 sysroot 的完整库前面，libc++ 与 libunwind 的 37 个名字找不到 | 实测 |
| W-F3 | msvc：安装探测在 aarch64 宿主上把 `Hostarm64` 排在第一（`msvc.cppm`）；`find_cl()` 写死 `Hostx64/x64`，没有调用者；clang 读 cl 版本的路径只认 `Hostx64` 与 `Hostx86`（clang 23 只认这两个宿主目录）。COFF 导出与 PE 识别已经认得 ARM64（0xAA64）。xim 的 msvc 载荷只有 HostX64.TargetX64 的 vsix，windows-sdk 载荷只有 x64 | 代码 |
| W-F4 | 宿主载荷：xim 的 llvm 在 Windows 上只有 x86_64 的包（上游有 `aarch64-pc-windows-msvc` 的发布包）；ninja 1.13.2-mcpp.1 与 okrun 0.8.2 在 Windows 上只有 x86_64；xlings 的发布只有 windows-x86_64，`quick_install.ps1` 拒绝 ARM64 | 代码与索引 |
| W-F5 | 缺省值：`windows-*` 没有 MSVC 时取 gcc@16.2.0 并以 `x86_64-windows-gnu` 为目标（winlibs，x86_64 的宿主程序）。执行表只写了 x86_64 机器执行 i686 | 代码 |
| W-F6 | Windows 上一个包只有一个 `bin/<name>.exe`：mcpp 的启动器按 `PROCESSOR_ARCHITEW6432`、`PROCESSOR_ARCHITECTURE` 取机器架构，再启动 `libexec/<loader>/windows-<arch>/` 下的 runner；xlings 的 `bin/xlings.exe` 就是 door，door 链入 libokrun，镜像在 door 的进程里运行 | 代码 |
| W-F7 | Windows ARM64 的调用约定里，被调者保存的寄存器与 AAPCS64 相同，x18 留给 TEB；ok 镜像的 aarch64 一腿以 `-ffixed-x18` 编译。openkal-musl 的 aarch64 `setjmp` 与 COFF 的声明语法都能直接用在 aarch64 PE 上；PE 独有的是 `musl-generated/x86_64-pe`（setjmp 记录与 `syscall.h`）与 compiler-rt 的 `x86_64/chkstk.S`。openkal 的运行时在 PE 上读 DWARF 的展开表（mcpp 为整个图给出 `-fdwarf-exceptions`），不用 SEH；clang 23.1.3 对 `aarch64-w64-windows-gnu` 加 `-fdwarf-exceptions` 产出 `.eh_frame` 与 `.cfi_personality` | 代码；末一句实测 |
| W-F8 | GitHub 有托管的 `windows-11-arm` runner；Windows 11 ARM 以仿真运行 x64 程序，Windows 10 ARM 不能 | 文档 |
| W-F9 | clang 23.1.3 没有 aarch64 COFF 上 LP64 的环境：`aarch64-pc-cygwin`、`aarch64-unknown-cygwin`、`aarch64-*-windows-cygnus` 都定义 `_WIN32`，`long` 为 4 字节，没有 `__unix__`；`x86_64-pc-cygwin` 是 LP64 并定义 `__unix__`。openkal-musl 的 `[c-abi]`（`presents = "posix"`、LP64）在 PE 上靠后者实现（`cenv.cppm`，只在 x86_64 上测过），所以在 aarch64 上不能实现：以 openkal-platform 的 hosted 排布构建 `aarch64-windows-musl` 被引擎拒绝（「the Cygwin-flavoured realisation is measured on x86_64 only」） | 实测 |
| W-F10 | Windows ARM64 在用户态对指令缓存的维护指令（`dc cvau`）报 EXCEPTION_ILLEGAL_INSTRUCTION：交叉构建的 okrun 0.8.2 在 `windows-11-arm` 上于镜像的第一个段处终止（`map_or_copy` 里的 `sync_instructions`）。那里的维护是系统调用 `FlushInstructionCache`，openkal-windows 的 `kal_exec_publish_part` 对所发布的部分已经调用它 | 实测 |
| W-F11 | `windows-11-arm` 上的 Git Bash 是 x64 程序：`PROCESSOR_ARCHITECTURE` 为 `AMD64`，`uname -m` 给出仿真的架构；机器的架构由系统回答（`RuntimeInformation.OSArchitecture`、`IsWow64Process2`） | 实测 |
| W-F12 | GCC 的 aarch64 MinGW 目标：`aarch64-*-mingw*` 自 15.1 在 `config.gcc` 里；16.2 与 master 的 `config/aarch64/cygming.h` 定义 `TARGET_SEH 0` 与 `DWARF2_UNWIND_INFO 0`，异常走 SJLJ：Arm 的周构建（arm/gnu-toolchain-for-windows-on-arm64，预发布，GCC 17.0.0，上游 binutils、GCC、MinGW 的当周提交；Windows ARM64 原生的 zip，Linux aarch64 与 macOS arm64 宿主的交叉包）的 `libgcc.a` 有 `_Unwind_SjLj_*`，`libstdc++.a` 有 `__gxx_personality_sj0`，并带 `bits/std.cc`。异常可用，没有 SEH 的互操作（跨非 GCC 的帧展开）。winlibs（下载页 974 个包）与 mingw-builds（16.2.0）只有 i686 与 x86_64。x86_64 的 GCC 16.2.0（winlibs r3）已是 xim 的 `mingw-gcc` 与无 MSVC 时的缺省 | 代码、上游发布与 Arm 包的符号（实测） |
| W-F13 | Arm 的快照 2026.12.15 与 2026.12.19 在 `windows-11-arm` 上：`bits/std.cc`、带异常的命名模块与主程序都能编译，`-static` 链接出 ARM64 的 PE 并运行，跨模块抛出的异常被捕获。`std::print` 的 Windows 控制台函数在 `libstdc++exp.a` 里（libstdc++ 的文档如此；mcpp 在每条 MinGW GCC 的链接行给出 `-lstdc++exp`）。它以 `--enable-version-specific-runtime-libs` 配置：头文件与 `std.cc` 在 `lib/gcc/aarch64-w64-mingw32/17.0.0/include/c++/`，`-print-file-name=libstdc++.modules.json` 给出同一目录下 libstdc++ 的模块清单。mcpp 以 `path:` 指名它时，`aarch64-windows-gnu` 的 pin 被当作能力而拒绝：判定只看行的第一个提供者（`mingw-llvm`，只与 llvm 配对） | 实测（draft PR 上的临时车道） |
| W-F15 | `windows-11-arm` 上 x86_64 的 mcpp 经仿真运行时，宿主答为 `windows-x86_64`（进程的架构）：声明 gcc 时 `mingw-llvm` 因族不配对、`mingw-gcc-aarch64` 因宿主不在其 `hosts` 而都不可得，选择取了第一个候选 `mingw-llvm`，`path:` 的 Arm GCC 因缺 llvm 载荷的 C 库被拒绝（`ConventionUnreplaced`）。改正后同一仿真的 mcpp 以 `path:` 构建、运行并测试模块工程，两个快照都通过（W14） | 实测（draft PR mcpp#1109） |
| W-F16 | xim-pkgindex 的更新器把 `-` 后 7 到 40 个十六进制字符读作提交快照，没有发布次序：`17.0.0-20261219` 被判为无序，`latest` 不成立（`ci_candidates / scan`）；`17.0.0-2026.12.19` 是有序的预发布，在更新器、xlings 的 semver 与 libxpkg 中次序一致 | 实测（更新器的 `ordered()`） |
| W-F17 | xlings 的两套匹配对版本后缀的读法不同：catalog 的 semver 把 `16.1.0-musl` 读作预发布（前缀范围不含它），xvm 的 `use` 按 `.` 切分比较前缀，`use gcc 16.1` 同时匹配 `16.1.0` 与 `16.1.0-musl`，两者数值相等，次序取决于它们原来的位置。索引中 10 个配方（6 个 JDK、musl、3 个 gcc flavor）各自手写 `<version>-<flavor>`；11 个配方在加载时按 `os.arch()` 删掉另一架构没有的版本 | 代码 |
| W-F14 | Arm 同一发布的交叉工具链依赖宿主：Linux aarch64 宿主的 `cc1`、`cc1plus`、`lto1` 需要 glibc 2.38、`libz.so.1` 与 `libzstd.so.1`（解释器 `/lib/ld-linux-aarch64.so.1`），其 tar 包含硬链接（`g++` 与 `c++`）；macOS arm64 宿主的 `cc1plus` 链接 `/opt/homebrew/opt/zstd/lib/libzstd.1.dylib`，没有 Homebrew 的 zstd 不能启动。Windows on ARM64 的原生工具链在 `windows-11-arm` 的干净 runner 上直接运行（W-F13） | 实测（readelf、llvm-objdump） |

**决定。** 每条给出采用的方案与理由。

- **W1 能实现的路线都是数据行。** `aarch64-windows-gnu`（MinGW-w64 与 UCRT）已有；新增 `aarch64-windows-msvc`（MSVC 的 ABI）。`aarch64-windows-musl` 不加：编译器给不出它的 C 环境（W-F9），一行被引擎拒绝的数据不是能力；clang 有了 aarch64 上 LP64 的 COFF 环境时，它是一行数据加平台的一个 hosted 目标。理由：一个目标是什么由数据说；引擎的改动只是去掉写死的 x64（W-F3），不新增分支。
- **W2 mcpp 自己的 runner 与 door 在 windows-aarch64 上用 `aarch64-windows-gnu`。** 起初的方案是 `aarch64-windows-musl`，与 x86_64 的 okrun 同一种 openkal 排布；W-F9 的测量否定了它：clang 23.1.3 编译不出 openkal-musl 在 aarch64 PE 上要的 LP64 与 POSIX 的环境。采用 gnu 的理由：它是用户的同一条路线，W-F2 已实测链接；它依赖的 UCRT 是 Windows 10 起的系统组件，libc++ 静态链接，程序只依赖系统。x86_64 的 runner 保持 openkal 的排布。启动器（`bin/<name>.exe`）按 W4 仍是 x86_64 的，不需要 aarch64 的一份。
- **W3 宿主载荷是原生的。** llvm 23.1.3 的 windows-aarch64 包由上游的发布包转成 xlings-res 的包；ninja 1.13.2-mcpp.1 增加 windows-aarch64 的构建；msvc 与 windows-sdk 的载荷加入 ARM64 的 vsix 与库。理由：Windows 10 ARM 不能仿真 x64，仿真的编译器明显更慢，其他宿主的载荷都是原生的。 windows-aarch64 的 GNU 路线缺省是 llvm 与 MinGW-w64 base（原生、发布版的编译器）；GCC 是同一个 `aarch64-windows-gnu` 目标的另一个编译器（W-F12：Arm 的周构建，GCC 17 预发布，SJLJ 异常），由 `mingw` 一行与 GCC 载荷的数据接入，引擎不变。
- **W4 Windows 包仍是一个 `bin/<name>.exe`。** 包同时带两个架构的原生 runner 与 door（`libexec/<loader>/windows-<arch>/`）。`bin/<name>.exe` 是 x86_64 的；在 ARM64 机器上，它按原生机器的架构把执行交给原生的那一个，镜像不在仿真里运行。理由：无论包怎样解开，结果都一样（安装脚本、索引的 okb、解开的 bundle、自更新），不需要安装时再选一次。代价是 Windows 11 ARM 上多一次经仿真的启动，由 VW2 测量。不采用的两种：安装时放置原生的 `bin/<name>.exe`，因为每一条安装路径都要会选；ARM64X 的二进制，因为 MinGW 的链接还不能产出。
- **W5 okrun 交叉构建。** openkal-image 的发布矩阵在 x86_64 机器上为 `aarch64-windows-gnu` 交叉构建 okrun，在 `windows-11-arm` 上运行两个架构的镜像。理由：交叉构建是 mcpp 的通用能力，runner 不依赖一台 ARM 构建机。
- **W6 装载器在 Windows 上不自行维护指令缓存（openkal-image 0.8.3）。** 装载器的每一次维护都跟在同一段字节的发布之后，Windows 上发布已经调用 `FlushInstructionCache`（W-F10），所以 Windows 构建不再执行维护指令；其他系统不变。理由：维护在 Windows 上是系统的调用，openkal 的实现对 Windows 已经做了；装载器另找一条系统调用会重复它。
- **W7 windows-aarch64 由发布的候选车道验证，不进目标矩阵的扫描。** 发布在 `windows-11-arm` 上安装候选并构建、运行一个工程（候选脚本以系统回答的机器架构选 runner，W-F11）；目标矩阵的覆盖检查把 windows-aarch64 与 macOS x86_64 一样列为由候选车道验证的宿主。理由：矩阵的一个宿主是它整张目标表的一次实测，windows-aarch64 的那张表本轮没有测量；发布的形态在那台机器上被完整地跑过。
- **W8 GCC 的 std 模块源码也取自 libstdc++ 的模块清单。** 先看两种确切的排布（`include/c++/<version>/`、`<triple>/include/c++/`），都没有时向驱动询问 `-print-file-name=libstdc++.modules.json`，由清单的 `source-path` 给出文件；clang 的 `-print-library-module-manifest-path` 与它经同一个读者（`mcpp.toolchain.probe` 的 `manifest_module_source`，以 `nlohmann.json` 读取）。理由：清单是标准库自己的回答，与安装排布无关（W-F13）；已有载荷的两种排布在前，它们的路径拼写不变，构建缓存不失效。
- **W9 平台包可以陈述工具链载荷（`[[platform.payload]]`）。** 键与内置数据的 `[[toolchain.payload]]` 相同；读取了该平台的进程先询问平台的条目，再询问内置条目。理由：一个编译器发行版接入一个目标的最小原子接口，不需要新的 mcpp；平台是被选择的包，处在包这一档，高于引擎的数据（SPEC-004 §2），而内置表以服务任一身份的条目结尾，排在其后的条目永远不被问到；没有读取平台的进程只问内置表，既有回答不变。`arm-mingw-gcc` 仍是内置条目：它是 `aarch64-windows-gnu` 上 gcc 的缺省回答，与 x86_64 的 MinGW GCC 同列。
- **W10 行的 pin 是否为能力，看服务该行的全部提供者。** 服务该行的提供者合起来只与一个族配对时，pin 是能力，声明别的族被拒绝；`aarch64-windows-gnu` 的 `mingw-llvm` 与 `mingw-gcc-aarch64` 分别与 llvm、gcc 配对，声明 gcc 是选择提供者，不是与 pin 冲突（W-F13）。理由：能力是行的事实，不是它第一个提供者的事实；平台定义的提供者同样计入。
- **W11 JSON 一处读、一处转义。** mcpp 读其他程序写的 JSON（xlings 的事件、测试协议、构建记录、模块清单）与以文本写出的 JSON 的转义，都经 `mcpp.libs.json_fields`（`nlohmann.json` 之上）；xlings 的事件每行解析一次，由带类型的事件供所有使用者读取。xlings 侧，包内为某系统携带的 door 的位置只由 `xlings.entry.resolve` 的 `door_of` 与其逆 `package_of` 给出。理由：手写的读者把多行消息的 `\n` 读成 `n`，同一功能的多份实现彼此漂移。
- **W12 polyglot 文件以 x86_64 的 Windows 程序在前。** openkal-platform 0.33.5 有了 windows-aarch64 的 runner，`--systems all` 的 polyglot 有两条腿的 Windows 程序，而一个文件只能以一个 PE 开头；`all` 时取 x86_64 腿的程序，其余腿的 Windows 程序写为未覆盖并指名 `--pkg-format single-file`；明确写出的请求仍被拒绝。理由：Windows 11 on ARM64 以转译运行 x86_64 的程序（W-F8），反之不成立；未覆盖沿用单文件行的同一报告（SPEC-014 §5.3 第 2 条）。
- **W14 声明的族在无候选可得时仍然选择，以路径指名的工具链是工程自带的。** 选择在无候选可得时取第一个与声明的族配对的候选，而不是全部候选的第一个；`path:` 指名的工具链与 `[target.<T>] toolchain` 一样不因无提供者可得被拒绝（SPEC-016 §4 第 4 条）。理由：显式选择在回落时同样成立；`host-cannot-serve` 的诊断建议以路径指名交叉工具链，随后又拒绝了它（W-F15）。
- **W15 Arm 的快照以其发布命名：`17.0.0-2026.12.19`。** 版本是 GCC 的预发布，预发布部分是 Arm 的发布名；资源以新版本重新发布（同一字节、新的顶层目录），旧的 `17.0.0-20261219` 在 GitHub 删除，GitCode 无删除接口而保留，索引从未引用它。理由：更新器、xlings 与 libxpkg 对它的次序一致（W-F16），出处可读。
- **W16 请求在宿主架构的版本中回答（libxpkg 0.0.79 §4.4、§4.7，xlings 的 catalog）。** 不写版本、范围与前缀在条目服务宿主架构的版本中选择，没有时在全部版本中选择以便安装指名架构；`latest` 所指版本没有该架构的构建时取该架构最新的版本并说明；写明的版本就是它。理由：一个平台的表包含各架构的版本，11 个配方用加载时删除版本得到这个回答（W-F17）；规则只改变原先被拒绝的请求。
- **W17 flavor 是声明的维度（libxpkg 0.0.79 §7.2，xlings 的 xvm）。** `xvm.add(name, { flavor })` 在一处组成 `<version>-<flavor>` 并随注册记录 flavor；不带 flavor 的请求在不带 flavor 的版本中选择，只有它们都不匹配时才在带 flavor 的版本中选择，只有一个 flavor 匹配时取它，多个时指名而不选择；以 flavor 结尾的请求在该 flavor 内选择；`latest` 同理。理由：flavor 与预发布同形而两套匹配读法不同（W-F17）；存储的键不变，已有的 home 不迁移；把提供者放进标识（方案 C）的语义与此相同，但要迁移 xvm 的数据库与工作区记录。
- **W18 汇总入口与具体包（xim-pkgindex）。** `gcc` 在 Windows 上只以 deps 选择具体包：x86_64 的 15.1.0（mingw-w64）与 16.2.0（mingw-gcc，`latest`），aarch64 的 17.0.0-2026.12.19（arm-mingw-gcc）；汇总入口不注册程序，被它选中的包以不带 flavor 的版本注册 GCC 一组，其他注册该组的包以 flavor 注册，带目标前缀的名字以包的版本注册；CI 检查同一平台与架构上 `(程序, 版本)` 只有一个配方注册。11 个配方删去加载时的删除并在条目里写明架构，10 个配方改用 `flavor =`，索引的客户端下限升到 2026.12.20.1（旧客户端的 `xvm.add` 不认识 `flavor`）。理由：一个程序名、多个发行的唯一规则；`mingw-w64` 的带前缀名字以其包版本 13.0.0 注册，是已知的例外，保留不改（改它要让已安装的用户重新注册）。
- **W13 `arm-mingw-gcc` 只发布 Windows on ARM64 的原生工具链。** xim 的包与 mcpp 的载荷行、`mingw-gcc-aarch64` 提供者的宿主都只有 `windows-aarch64`；Linux 与 macOS arm64 上 `aarch64-windows-gnu` 仍走 llvm 与 MinGW-w64 base，声明 gcc 时以 `host-cannot-serve` 拒绝。理由：交叉工具链依赖宿主的库（W-F14），作为载荷会违背封闭性（宿主依赖必须包进 xpkg），而它们的封装（Linux 以 `selfcontain` 重写加载器与 rpath、macOS 以 `install_name_tool` 改写并重新签名）需要在那两种宿主上实测；mcpp#1108 的需求是 Windows on ARM64 上原生的 GCC。xim 的资源工厂以 `tools/res/build.sh arm-mingw-gcc` 从 Arm 的发布包得到它（`revision.py` 给根部平铺的 zip 加顶层目录，压缩字节不变）。

**任务与依赖。**

| 任务 | 内容 | 依赖 |
|---|---|---|
| WT0 | `mcpplibs.os` 0.4.16（V24）：发布，进 mcpp-index；base 与 xlings 重新钉它 | — |
| WT1 | openkal-windows 0.24.2：导入库按目标机器生成；C 库的 sysroot 带有导入库时不生成；CI 构建 aarch64 一行并在 `windows-11-arm` 上运行；发布，进 mcpp-index | — |
| WT2、WT3 | （不做）openkal-musl、openkal-llvm-runtime 与 openkal-platform 的 aarch64 PE：编译器给不出所需的环境（W-F9） | — |
| WT4 | openkal-image 0.8.3：okrun 的 windows-aarch64 发布包（`aarch64-windows-gnu`，W2、W5），装载器在 Windows 上不自行维护指令缓存（W6）、GitCode 镜像、xim-pkgindex 的 okrun 条目；openkal-platform 的 runner 宿主加入 `windows-aarch64` | WT1 |
| WT5 | 载荷（W3）：llvm 23.1.3 与 ninja 1.13.2-mcpp.1 的 windows-aarch64 包，msvc 与 windows-sdk 的 ARM64 部分；xlings-res 的两个镜像，xim-pkgindex 的条目 | — |
| WT6 | mcpp 引擎：`MCPP_TOOLCHAIN_SYSROOT` 取 paired sysroot（W-F2 a）；`aarch64-windows-msvc` 一行；`windows-aarch64` 的缺省值与执行表（以 VW 的实测为据）；去掉 `find_cl()`，clang 读 cl 版本时取原生宿主目录；启动器按原生机器的架构选 runner（W4）；bundle 带 windows-aarch64 的 runner（openkal-platform 0.33.5、okrun 0.8.3）；`windows-11-arm` 上的发布候选车道（W7）；测试归档的读者按文件系统比较成员名（V25）；SPEC-016 的行、docs/21 的中英文、CHANGELOG | WT1、WT4、WT5 |
| WT7 | xlings 2026.12.20.1：`mcpplibs.os` 0.4.16；windows-aarch64 的 door 以交叉构建产出，x86_64 的 door 在 ARM64 上把执行交给它（W4）；`quick_install.ps1` 接受 ARM64；`windows-11-arm` 的 CI；发布、索引条目（配方的 autoupdate 表加入 windows aarch64） | WT0、WT4 |
| WT8 | mcpp 2026.12.20.1：libxlings 钉 v2026.12.20.1，`mcpplibs.os` 0.4.16；CI 全绿，合入，发布，索引条目 | WT6、WT7 |

**验证项。** 本地做不到的（`windows-11-arm`、MSVC ARM64）在临时的 draft PR 上做：只留需要的 CI 车道，结论写回这里。

| 编号 | 内容 | 判据 |
|---|---|---|
| VW1 | `windows-11-arm` 上 aarch64 的 okrun 运行 mcpp 与 xlings 的 aarch64 镜像 | `--version`、`self env`、一次构建都成功 |
| VW2 | x86_64 的 `bin/<name>.exe` 在 ARM64 上经仿真启动，交给原生的 runner 或 door | 被选中的是 aarch64；记下多出的启动时间 |
| VW4 | `aarch64-windows-gnu`：从 Linux 交叉构建与在 `windows-11-arm` 上原生构建，各自运行 | 同上 |
| VW5 | `aarch64-windows-msvc`：`msvc@system` 与 xim 的 msvc 载荷各构建一次并运行 | 同上，`Hostarm64` 被选中 |
| VW6 | mcpp 在 `windows-11-arm` 上：`self init`，以缺省的工具链构建、运行、测试并打包一个工程 | 全部成功，载荷是原生的 |
| VW7 | xlings 在 `windows-11-arm` 上：`quick_install.ps1` 安装，安装一个包，`self update` | 全部成功 |
| VW8 | Arm 的 GCC 在 `windows-11-arm` 上：编译器单独构建 `import std`、跨模块异常并运行；mcpp 以 `path:` 为 `aarch64-windows-gnu` 构建、运行、测试一个模块工程 | 程序输出期望的行；mcpp 找到 libstdc++ 的模块清单所指的 `std.cc` |

**发布顺序。** 在 §11 的次序里插入：WT0、WT1 与 WT4 的家族发布在第 1 步；WT5 的载荷在第 3 步之前进索引；libxpkg 0.0.79 与它在 mcpp-index 的条目在 xlings 之前；xlings 2026.12.20.1 是第 2 步，mcpp 2026.12.20.1 是第 3 步。xim-pkgindex 的整理（W18）与下限升到 2026.12.20.1 在 xlings 的索引条目被 main 发布之后（check-floor-servable）。

**VW8 的结果。** `windows-11-arm`，快照 2026.12.19 与 2026.12.15：编译器单独构建 `import std`、跨模块异常并运行；mcpp（x86_64 构建经仿真）以 `path:` 为 `aarch64-windows-gnu` 构建、运行（`caught: from woa.risk`）并测试（1 passed）。仿真时宿主答为 x86_64，W14 之前被拒绝（W-F15）。

**VW5、VW6 的结果与 W19。** 2026.12.20.1 的候选 bundle 在 `windows-11-arm`（MSVC 14.52.37025，Visual Studio 2026，Windows SDK 10.0.26100.0）上构建一个 `import std` 并跨模块抛出异常的工程（探测 PR mcpp#1109，运行 50567703116）：缺省的 `llvm@23.1.3` 面向 `aarch64-pc-windows-msvc` 时预编译 MSVC STL 的 `std.ixx` 失败，`declaration of '_alloca' in the global module follows declaration in module std`（UCRT 的 `malloc.h:55`）；`msvc@system`（`Hostarm64/arm64` 的 cl.exe）与 `--target aarch64-windows-gnu`（llvm 与 MinGW-w64 base）都构建并运行（`hello across`）；`gcc@17.0.0-2026.12.19` 的载荷在 config 钩子失败（spec 3 的配方用了全局 `path`，见 xim-pkgindex 的修正）。同一命令单独测量（运行 50567399968）：`malloc.h` 只进入一次，在模块 purview 里（STL 的 `<exception>` 包含它，`TRANSITION, VSO-2048380`），预处理后的单元只声明一次 `_alloca`；`-fno-builtin-_alloca`、`-fno-builtin` 与较低的 `-fms-compatibility-version` 都不改变结果；`-include` 放不进全局模块片段（clang 要求 `module;` 在单元开头）。按机器与目标分开测量（运行 50568277478）：windows-11-arm、windows-2025 与 windows-2025-vs2026 都装有 MSVC 14.52.37025，三台上面向 `aarch64-pc-windows-msvc` 都失败、面向 `x86_64-pc-windows-msvc` 都成功；windows-2022（Visual Studio 2022 的 MSVC）上目标矩阵以 llvm 建出 `aarch64-windows-msvc`。缺陷在 clang 与 Visual Studio 2026 的 STL 面向 aarch64 的组合，不在宿主。W19：有可用 MSVC 的 `windows-aarch64` 缺省为 `msvc@system`，同一 ABI 换用 Visual Studio 的编译器；首次运行记下它而不安装；失败的 std 预编译在 clang 报出这个错误时说明原因与两种做法（`--toolchain msvc@system`、`aarch64-windows-gnu`）。理由：x86_64 的缺省以 MSVC ABI 链接 vcpkg 与第三方 `.lib`，ARM64 保持这个 ABI；mcpp 不改写 STL；clang 的缺陷登记在 mcpp#1027，修正后缺省回到 llvm。

**复用车道在 Windows 上的结果（V16 的 Windows 格）。** 本轮完整 CI 第一次跑到 ci-reuse 的 Windows 格（windows-2025，xlings 2026.12.20.1），失败于「构建没有在 `<home>/data/roots/mcpp` 留下 root」。探测（mcpp#1109）重放该格：决定、store 与选择都对，`roots.list` 为空。mcpp 在 Windows 上以 ok 镜像运行，路径按 POSIX 拆分。复用的 home 按机器上的 xlings 给出的写法记下（`C:\Users\runneradmin\.xlings`），拼上 `/data/xpkgs`；图里的工具链路径则全用 `/`（`C:/Users/runneradmin/.xlings/data/xpkgs/xim-x-llvm/23.1.3/...`）。`roots::named_in` 按写法在图的文本里找 store，所以找不到。修正：在 Windows 宿主上按系统比较名字的方式找 store（`\` 与 `/` 等同，字母不分大小写），载荷的两段仍按图的原文读出。打开与传递仍用给定的写法（SPEC-020）。单元测试 `ProviderRoots/*` 覆盖两种宿主。同一轮的 ci-offline 失败是测试的不确定性：`sudo … env` 只传了列出的变量，丢掉了作业的 `MCPP_XLINGS_PROVIDER=builtin`，「全新的 home」于是复用了 runner 的 `~/.xlings`；那份 home 由 setup-xlings 按前缀从 release-build 作业的缓存恢复，在它里面离线安装 gcc-specs-config 失败，而全新安装的 home 里成功。该步骤现在显式传递这个变量。

**发布形态的单元测试（unit-linux 以 `form: release` 跑全量）。** 本轮第一次跑全 Linux 单元分片时，`DetachLifetime/ActualGccMixedCapacityUsesOwnedUnits` 失败（`bin/cap_probe` 不存在）。本地以本树打包的 x86_64 发布形态复现，宿主形态通过。strace 显示 ninja 报告链接成功、`link-output` 已把程序改名到位，随后根进程的 `recover_generation` 删除了这次运行的全部输出。原因：单元的退役证书以 `[大小, file_time_type 的刻度]` 记下输出的身份，刻度的纪元与表示属于标准库（libstdc++ 的 file_clock 不是系统时钟，libc++ 是 128 位刻度）。发布形态（libc++，ok 镜像）写的证书，被以 libstdc++ 构建的根读作另一个文件，于是判为未提交。同一引擎内两边一致，所以普通构建不受影响。修正：身份的时间仍由 `std::filesystem` 读出，换算到系统时钟的纪元，记为 1970 年以来的纳秒（libstdc++ 与 libc++ 用 `file_clock::to_sys`，MSVC 用 `to_utc` 与 `utc_clock::to_sys`），与标准库无关。第一版改用 mcpplibs.os `stamp_of`，它在 Windows 上按名字询问（`NtQueryInformationByName`）。刚改名到位的链接输出，单元与根读到的值不同，Windows x86_64 的候选因此丢了 `hello.exe`，所以改回 `std::filesystem` 的读法。单元测试 `CompilerTransaction/IdentityIsNanosecondsSince1970` 陈述这一点。时间的含义变了，完成证书的模式随之升为 `mcpp-completed-unit-v2`。v1 证书里的刻度属于写它的引擎的标准库，本引擎不读：接纳时，证书若指向本配置的对象与 BMI，就把这两个文件连同槽位记录一并删除，ninja 重跑两条边。只删证书而留下对象不行，对象的边一旦运行，会因「没有已验证的完成状态」被拒绝（本地以旧开发引擎的构建目录复现）。运行中才遇到的 v1 证书，按 BMI 已变更的路径失效。构建目录由配置的 lineage 命名，不含 mcpp 的版本（design 2026-10-31 §8.2），发布之间的升级沿用同一个目录：一次被中断的构建留下的 v1 证书，由升级后的第一次构建按这条规则退役。本地复现了只删证书的后果：BMI 边在 `.ninja_log` 里是干净的，对象边没有记录，`bmi-await` 找不到已验证的状态，构建失败，再构建也一样。单元测试 `CompilerTransaction/AnEarlierEnginesCertificateIsRetired` 陈述它。

**升级路径的复核与 unit cache。** 以发布间的升级方式复核上述规则：固定的 bootstrap（2026.12.13.2）先构建本树，新引擎随后在同一目录运行单元测试。第一次复核失败于 `luban.okelf` 的 `CRC mismatch`，原因不在事务。全局 unit cache 里 `luban.okelf:layout` 的条目建于 11:09，其 BMI 的 README 却写着 02:51 的构建时间和另一个 git 检出。它导入的 CRC 属于那次构建，条目的 manifest 却指向 11:09 的 `file.gcm`。机制如下：重定位的编译把 BMI 写在尝试自己的路径上，由 split schedule 的第一阶段发布，两者等价时保留之前的 BMI；supervisor 在编译结束后调用 `keep`，它优先取发布路径上的文件。第一阶段若尚未发布，发布路径上还是上一代的 BMI，于是旧字节以本次编译的 manifest 入缓存，此后每个被它命中的构建都失败。修正：发布未定（尝试的 BMI 仍在，发布路径上有之前的 BMI）时不缓存，也不写产出者标记；命中把 BMI 放到尝试路径、而发布路径上已有 BMI 时，同样不写标记。导入者于是按字节记录它。单元测试 `UnitCache/ABmiWhosePublicationIsUndecidedIsNotKept` 陈述两种情形，去掉修正时它有 4 项检查失败。清除本机由这些条目污染的缓存后，复核通过：宿主形态 47 项通过、5 项跳过，以新引擎打包的发布形态 46 项通过、4 项跳过，`DetachLifetime/ActualGccMixedCapacityUsesOwnedUnits` 在内。

## 12. 未决

| 编号 | 问题 | 倾向 |
|---|---|---|
| O1 | 启动记录放在名字旁边，还是放在一个目录的一张表里 | 已定：名字旁边的 `<名字>.okrun`，每个名字一个文件（§5.2） |
| O2 | PyPI 的 wheel 是否带两个架构的镜像 | 否：wheel 本来就按平台标记 |
| O3 | bundle 是否提供 `.zip` | 否：一个归档名；Windows 自带 `tar` |
| O4 | mcpp-index 根清单里依赖位置读法的 `[indices]`（2027.1 移除）与覆盖索引的关系 | 本轮不动；覆盖索引不解决成员退出工作空间索引的问题 |
| O5 | 路径依赖里放的是第三方代码（仓库里的 `vendor/`）时，它的头是否也该是系统头 | 否：理由见 §5.9 的 `-MMD`；这类代码进索引或以 git 取得即得到系统头的属性 |
| O6 | 签名身份与描述文件由谁陈述 | 环境与机器配置优先于清单；先核对插件的现状 |
| O7 | `devicectl-run` 的源码在哪个仓库 | 实现前核对；§5.11 第 7、8 条落在那里，不一定在 mcpp-plugins |
| O8 | 配置键与环境变量的名字（`provider`、`home`、`MCPP_XLINGS_PROVIDER`、`MCPP_XLINGS_HOME`） | 已核：`[xlings] home` 是既有的键（空即 `<MCPP_HOME>/registry`，可覆盖），语义扩为 provider home 的位置，不新造；`binary` 按 §5.12 登记弃用 |
| O9 | 机器级作用域的目录名 | `scope/` |
| O10 | 「为当前用户使用哪个 home」由接口的哪个能力回答 | 由 xlings 的 PR 定；既有的能力若已含它则不新增 |

## 13. 自审之外仍需评审者判断的

1. **D3 牵动三个仓库。** 它要 openkal-image 增加一项能力、xlings 支持以运行器为入口的 home、mcpp 的 registry 放弃 door 的两项能力。三件已实现并测量（V3 前半与后半、V19）；修订 3 的退路（入口是索引里的 door）没有用上。
2. **`[xlings.workspace]` 与 `[xlings.dependencies]` 并存**，与「一个概念一个拼法」有张力。本文的处理是把它写成一条规则（同一张表的两个名字，一个清单用一个），不设移除期。
3. **mcpp 的 PR 有十四个检查点（§16）。** 「一个仓库一个 PR」是既定的；代价是评审只能按检查点读。
4. **iOS 真机的功能没有在设备上运行过。** 这是既定的；代价是 §5.11 第 5 至 8 条只能验证到命令行，第一位有设备的使用者会遇到本轮看不到的问题。文档照实写。

5. **策略是否被强制随 provider 而不同。** 复用时由 xlings 处理；内置时降级并报告，`--strict` 下是错误。同一个工程在两台机器上因此可能一台通过、一台被拒。差别被写出来，没有被抹平。
6. **有 xlings 的机器上，全新安装把工具链装进用户的 xlings home（已定）。** mcpp 的可用性从此与那个 home 的健康相关；与之配套的是 D25：缺失自动补，损坏点名，随时可以切到独立的环境。经 xlings 安装的 mcpp 自己的启动也依赖那个 home，那一种的出路是 bundle（§5.13 末）。
7. **mcpp 的升级可能要求先更新 xlings。** 只在复用且需求表增加时发生；经 xlings 安装的不受影响。
8. **本次新增的两处验证面。** 经接口 A 在用户的 home 上走完 mcpp 的流程（V16）由复用车道以真实的 xlings 运行；一个适配器两种传输（V17）由代码的结构成立，同一套用例对两种传输各跑一遍没有做，理由见 V17 一行。
9. **复用时系统的 mcpp home 不能作上游。** mcpp 自己的索引的载荷在每个用户处各有一份。它们多是源码，量小；这是照实记下的一处退让。
10. **用户在 xlings 一侧删掉 mcpp 在用的版本，mcpp 重新安装它。** 这是按评审意见定的；离线时是一次点名的失败。
11. **内置的路径在 Luban 系统与多数经 xlings 安装的机器上不被使用。** 它的覆盖靠原生与镜像车道，以及没有 xlings 的全新安装车道。

## 14. 不采用的方案

- **包自带索引（#1080 的 B）。** 依赖的 `[indices]` 不被读取，是 SPEC-004 §9.10 的规则。
- **保留二进制的 xlings 并修正复制的方式（#1102 的建议）。** D4 之后这段代码整体不存在。
- **bundle 带 door，或由工程陈述随包的运行器（修订 2 的 D2、D3）。** 见 D2。
- **libxlings 及其闭包进 mcpp-index（修订 2 的 D8）。** 见 D5。
- **mcpp 自带一个最小的包管理实现。** 第二份实现。
- **无值的存在性宏、`system_include_dirs`、对构建程序写法的提示、真机上的 `mcpp test`。** 各自的理由见 D16、D17、§5.10 与 §5.11。
- **链入的 libxlings 直接写用户的 xlings home。** 见 D24。
- **在用户的 home 里建一个 mcpp 的 home SubOS。** 见 D23。
- **缺省把用户的 home 作上游，以及 `MCPP_UPSTREAM`（修订 5 的 D22）。** 复用的只有文件；上游是只读的借用，载荷的引用无处登记；在 Luban 系统里仍是嵌套的 home。上游的机制保留给内置的 provider。
- **每次运行检测 xlings，或 provider 不可用时退回内置。** 见 D22。
- **复用时把载荷复制一份。** 磁盘翻倍，只解决「离线且恰好被删」一种情形，离线已有 `mcpp fetch` 与离线包。
- **在 `xlings.toml` 的 `[extensions.mcpp]` 里放 mcpp 的键。** mcpp 的声明在 `mcpp.toml`；`xlings.toml` 只被读。
- **先发一个只含小修的版本。** 小修进同一个 PR 的检查点 ③。

## 15. 自审

### 第七次（修订 8）

**实施中定下的，以及为什么。**

- 启动记录在名字旁边、每个名字一个文件：写入者只替换一个名字的记录；查找的规则在三个系统上都由启动本身给出，Linux 与 macOS 上裸名按 `PATH` 找是唯一不猜测运行器自身路径的办法（实现给出的是链接解析到的运行器）。「有记录才按名字启动」使没有记录的地方行为逐字不变，door 不受影响。
- 启动名由平台陈述（D27）：引擎写出 `--argv0` 是引擎指名了一个实现的选项；`cmd` 里的占位符对旧引擎不安全。运行器表的新键对旧引擎只是一行警告。
- 集合 `mcpplibs.mwrap`（D26）按评审意见采用；核对集合的规则后发现迁移必须覆盖整个链入 libxlings 的图，base 因此进入本轮。这是修订 7 写下「base 没有改动」之后唯一扩大范围的一处。
- `mcpplibs.os` 0.4.14 带来两处连锁：默认平台到 openkal 0.27 的一组，自举钉版到 2026.12.13.2。两者都是已发布的版本，没有新的依赖方向。

**xlings#780。** 七项都有做法与验证（§5.14）；第 6 项没有现场，做法是让下一次复现留下栈，issue 在那之前保持打开并写明缺什么，不写成已解决。第 1 项的拒绝条件改为「支撑运行中镜像的版本」，覆盖了 bundle 装出的、没有版本记录的 home。

**没有做到的。** 第 5 项的 18 分钟由「每个镜像源、每次重试都等到超时」推出，没有在本机复现；X11 的 e2e 以计时断言它在数秒内结束。

### 第六次（修订 7）

**自审里发现并改正的。**

- 兜底的命令原先没有写它自己能否在 xlings 坏掉时运行。核对：切换要建 registry、取入口的 okrun，这两步都由链入的库完成，不经机器上的 xlings。补写为一条规则，并进 V21 的判据。
- 同一次核对发现一处 mcpp 够不到的情形：经 xlings 安装的 mcpp 自己靠那个 home 启动。照实写出，出路是 bundle。
- 「不完整的载荷自动重装」可能每次运行都重装一遍而不结束。限定为一次运行试一次，之后是错误。
- 初稿让切换自动把原来的 home 写成上游以省下载。那与兜底的目的相反（它可能正是坏掉的那个），改为用户事后的决定。
- 实施计划的初稿把 mcpp 的适配器列为一个任务，它同时依赖探测的结果与 xlings 的分支，会被后者挡住。拆为进程外与进程内两个任务：复用的一侧只依赖已发布的 xlings 与探测，可以在 xlings 的 PR 进行时完成。
- §9 的检查点与 §16 的任务原是两张表，改为 §9 只引用 §16。

**mcpp 的规范。**

- 少做不静默，拒绝写明原因与出路并带理由标记：出问题的七种情形各有一行；自动做的两种各有可见的痕迹（安装的进度、一次说明）。
- 一个机制：载荷不在了走的就是安装，没有「修复」这条第二路径。
- 默认与覆盖：兜底是 D22 的同一个键的另一个值，没有为故障新增开关。

**xlings 的规范。** mcpp 不运行 `self doctor --fix`，不改那个 home 的环境状态。它转述的是 xlings 的 `Problem`，规范已规定它带稳定的 `code` 与修复的动作。mcpp 需要而今天未必有的是只读体检的接口能力，列在 X8。

**可用性。** 每条失败回答三件事：是哪一侧的问题、怎样查、怎样绕过。绕过的那条不依赖出问题的那一侧。

**实施计划。**

- 不分期：§16 是一轮之内的先后与并行，没有哪一项被留到以后；探测是测量，不是第一期。
- 依赖无环：xlings 由已发布的 mcpp 构建，mcpp 以分支然后以标签依赖 xlings，两者不成环；闭合它的是收尾的两次钉版。
- 关键路径经过 openkal 家族的一次发布，这是全图里最不受这两个仓库控制的一段，所以 P2 与 I1 排在最前。
- 四个门的退路都在 §10，且都不改变其余任务的形状。

**没有做到的。** 任务没有估时：没有可依据的测量，写数字就是猜。V16 与 V17 仍未运行；本次新增的 V21 依赖它们。

### 第五次（修订 6）

**自审里发现并改正的。**

- 初稿让 `mcpp.toml` 的 `[xlings.dependencies]` 在文件给出的环境上「叠加」。复用时那个环境的状态与 xlings 的命令共用，叠加就是把 mcpp 的条目写进开发者的环境。改为只是 `PATH` 上的先后，不写状态（§5.7 第 2 条）。
- 初稿把机器级的作用域放在 mcpp home 的根上。按 xlings 的规则，有声明的目录是一个项目，home 下的每个工作目录（依赖的检出、构建缓存）都会被认作它。改到子目录（§5.13）。
- `[xlings] upstream` 在复用时不能照旧生效：它要写进那个 home 的配置，而 xlings 规定声明了上游的 home 没有系统层，这会改掉用户的分层。改为不适用并说明。系统的 mcpp home 因此在复用时不能共享，记入 §13 第 9 条。
- 初稿在 provider 不可用时退回内置。那会让工具链换一个路径、构建重建，而没有任何人做过这个决定；改为错误并给出两条出路。
- 「复用时策略被强制」是由结构推出来的，没有运行过；写进 V16 的判据，不作为事实陈述。

**mcpp 的规范。**

- 引擎不指名实现：provider 的两个值在 `[xlings]` 这张已经指名 provider 的表里，引擎的其余部分只见端口。Luban 没有出现在 mcpp 的任何地方：分层由 xlings 回答。
- 每个默认有覆盖：缺省的决定有命令行、环境与配置三档在它之上；它只求值一次并把结果写成显式的值，之后没有隐含的默认。
- 封闭性：复用把机器上的一个 home 作为缺省，这是对「不依赖宿主」的一处让步。核对了它没有改变载荷的身份：同一个索引、同一个版本与配方修订；让步的是位置与那个 home 的可信，后者由既有的信任规则把关，前者有一行配置可以关闭。
- 少做不静默：五种新情形各有理由标记（§6）；初始化时没有找到 xlings 不输出，否则没有 xlings 的机器每次初始化多一行。
- 一个机制：环境在两种 provider 下都是作用域，不再有「内置时用 home 的默认 SubOS，复用时用作用域」两种形状；适配器的映射只有一份。

**xlings 的规范。**

- 一个 home 一个写入者：这是它自己的规则（布局较新时旧客户端只读并指向 home 的客户端）在 mcpp 上的应用，不是新规则。
- 不指名使用者：新增的四项操作（位置作为值、安装而不激活、`[[index]]` 的两项、回答 home）对任何环境的拥有者成立。
- 库与接口同词表：规范里已有这句话，本轮补的是检查。它同时约束 xlings 自己：以后给库加操作而不给接口，会被这项检查拦下。
- mcpp 对用户 home 的直接写入只有 root，那是规范为别的程序留的位置。

**跨平台。**

- Windows 上 mcpp 今天主要经 xlings 安装，复用之后走的是进程外的传输，即今天已经在用的那条路径；进程内的传输在 Windows 上的使用反而少，靠车道覆盖（§13 第 11 条）。
- root 在 Windows 上是符号链接或目录联接，规范已写明，mcpp 既有的模块已经如此。
- 复用时环境里以名字提供的程序由 xlings 的入口分发，三个系统上都是 xlings 自己的行为，mcpp 没有分支。

**无感升级与兼容。**

- 已有的 home 记为内置，不检测，行为不变；想复用的用户改一行配置或重新初始化。
- 机器共享的环境从 registry 的默认 SubOS 换成机器级的作用域，曾是本次对已有 home 唯一的结构变化。实施时实测它让安装 hook 找不到已选中的程序（§5.13，修订 11），内置 registry 因此不换；对已有 home 的结构变化只剩入口（`bin/xlings` 换成 okrun），构建的键是否变化仍列为 V19。
- 修订 5 的 `MCPP_UPSTREAM` 与缺省上游从未发布，撤销不留兼容。

**简洁。** 相对修订 5：少了一个环境变量、一个缺省与「上游的缺省检测」；适配器由「新写一个、删除旧的」变为「保留映射、加一种传输」，新代码更少；多了两个配置键、两个环境变量、五个理由标记，以及 xlings 一侧的四项操作与一项检查。

**可观察。** 决定在哪里、为什么、怎样改，三处可见：初始化时的一行、配置里的两个键、`mcpp self env`。

**没有做到的。**

- V16 至 V20 都没有运行；其中 V16 与 V17 决定本节的设计能否照写的样子落地。
- `xlings.toml` 的 `[[index]]` 能否陈述数据目录与 store、接口能否回答「为当前用户使用哪个 home」，是对 xlings 的要求，读代码时没有找到现成的答案。
- 需求表的内容没有列出：它由今天适配器实际调用的能力与本轮新增的几项组成，在实现的第一个检查点整理成表。

### 第四次（修订 5）

（其中关于缺省上游与 `MCPP_UPSTREAM` 的各条已被修订 6 取代。）

**一处错误。** 修订 3 与 4 写「文件给出的环境，状态与 xlings 的命令共用」。核对两侧之后它不成立：状态里的记录指向载荷在某一个 home 的 store 里的路径，并按那个 home 的入口种类写出；mcpp 的 registry 与用户的 xlings 是两个 home，写同一份状态会互相改写。改为声明与锁共用、状态各自（§5.7 第 4 条），并给库加了一条要求：项目作用域的声明文件与状态目录是两个参数（§5.1）。

**mcpp 的规范。**

- 每个默认有覆盖：缺省复用是一个新的默认。核对发现这个键今天只有配置一档，没有命令行或环境的覆盖；缺省不依赖机器时这不是缺口，依赖之后是。补了环境变量 `MCPP_UPSTREAM`，测试的运行器用它关闭复用。
- 少做不静默：检测到的 home 不能用时写一次说明；策略未强制是降级，受 `--strict` 管。核对了「找不到 xlings」不产生输出，否则没装 xlings 的机器每次构建都多一行。
- 同一个工程同一个构建：复用不改变键（载荷的身份相同），所以有没有 xlings 的两台机器得到同一个结果，差别只在下载与磁盘。SubOS 的做法过不了这一条。

**xlings 的规范。** 上游只读。初稿让 mcpp 在上游的 store 里登记 root 以挡住用户一侧的回收；核对 store roots 的规范后撤回：root 由拥有者自己撤销，而被删除的 mcpp home 不会回来撤销，这正是 §5.13 用来否定 SubOS 做法的第 3 条。代价写在 §13 第 7 条。

**无感升级。** 已有的 mcpp home 在升级后第一次运行时开始复用；已经自己下载的载荷不动，`mcpp self store dedupe --apply` 可以把它们换成链接，不自动做。

**策略。** 按评审意见由拒绝改为降级。核对了它确实经 `diag::degraded()`，因而 `--strict` 与机器输出都看得见；没有做成只打印一行的提示。保留意见写在 §13 第 5 条。

**简洁。** 本次没有新增机制与键：上游、信任规则、去重命令、降级报告都是已有的；新增的只有一个缺省值、一个环境变量与两个理由标记。

### 第三次（修订 4）

**mcpp 的规范。**

- 引擎不指名实现：registry 的入口是「平台的运行器」，版本取自平台数据里已有的工具钉版；引擎里没有 door 这个词，也没有 okrun 的特例。
- 少做不静默：放弃 door 的两项能力之后，受影响的两种情形各有一个理由标记（§6）；核对了没有第三种会静默通过的路径（宿主的应答在 registry 里没有调用方需要它成功）。
- 一个机制：环境里以名字提供程序，在 bundle 安装、xlings 安装与开发构建三种情形下都是同一个钉版的 okrun 加启动记录。修订 3 里「运行本镜像的若是 door 就用它」会让两个渠道行为不同，删去（D8）。

**xlings 的规范。**

- 「入口是运行器的 home」是 home 的第二种入口。它不是 mcpp 专用的（任何链接 libxlings 的程序都可以这样用），但它确实让 xlings 多维护一种形态；启动记录由 shim 记录导出，没有第二份事实。这一点留给评审（§13 第 1 条）。
- xlings 的代码不指名使用者，openkal-image 的记录格式不含 xlings 的词：两侧都核对了。

**通用性。** 按名字启动放进运行器的理由是它已经在三处被各写一遍。核对了它不夹带 door 的其余角色：身份、提权与沙箱明确留在外面，且写了它们若要通用化应当去哪里。打包的两个启动器不随之替换，理由是替换只在一部分形态下成立（§5.2 末）。

**跨平台。**

- Windows 上名字是 okrun 的副本，每个登记的程序一份；这与 door 今天的 shim 相同，不是新的代价。
- 原生目标在 POSIX 上由 okrun 替换自身，中间不多一个进程；Windows 上 okrun 等待并转交退出状态。
- 第一次安装时入口尚不存在：okrun 的包先装为载荷，再被设为入口，然后才写记录。这个顺序写进 V3。

**无感升级与兼容。** 旧 registry 的 `bin/xlings` 是完整的二进制，各环境的名字链接到它；升级时换成 okrun 并重写每个环境的记录，是一次可重做的派生状态重建（§5.12 已改）。

**规模。** 本轮从三个仓库变成五个，并多出家族的一次发布级联（镜像、平台）。换来的是 mcpp 与 door 完全无关、每个宿主一个原生程序。V3 的原型不成立时退回修订 3，那两个仓库不动。

**iOS。** 功能做全而不验证，是把风险从「没有功能」换成「功能没被运行过」。核对了每一处未运行的都有文字（§5.11 第 4 条、V14、§13 第 4 条），用例只断言到命令行，不假装覆盖了设备。`devicectl-run` 由「取第一台」改为「多台时拒绝」是行为变化，记在插件的变更里。

**没有做到的。** 修订 3 列的三条仍然成立；另加一条：按名字启动没有原型，§5.2 的四条规则是设计，不是测量。

### 第二次（修订 3）

**mcpp 的规范。**

- 引擎不指名实现：修订 2 的 `[pack] runner` 让 `mcpp.toml` 指名 xlings 的 door。D2、D3 之后清单里与 xlings 有关的只有一行依赖。
- 每个默认有覆盖：头目录的属性是一个新的默认，它的覆盖是编译器自己的 `-Wsystem-headers`，写在 `[build]` 里。核对过它不需要新键。
- 少做不静默：补了三处，入口取不到、文件的锁不满足声明、根目录有 `xlings.toml` 而未采用。头目录改为系统头会让依赖文件少记一类头；核对了这只发生在不可变的来源上，路径来源的层供给者单独处理。
- 清单词汇：新增的写法三个（`[xlings.dependencies]`、`subos = { path }`、`overlay`），键两个。`subos` 取字符串或表，与 `cxx_runtime`、依赖的值是同一种先例。
- 封闭性：mcpp 自己的构建多了一个 git 依赖，从源码构建要访问两个仓库。这与「工具来自索引」不冲突（发布物与用户的构建不受影响），但它是一处退让，写进了 §5.3 与 V11。

**xlings 的规范。**

- 公开面不按使用者设计：`home.entry`（修订 4 起是 `home.runner_entry`）是任何链接 libxlings 的程序都需要的，不是 mcpp 的。
- 命令写声明，库不写：D11 让 mcpp 只读 `xlings.toml` 与锁，与 xlings 的 D118 同向。
- 库不带前端：读清单时发现 libxlings 仍依赖渲染的包，mcpp 会因此链接一个它不用的终端界面库；补为 §5.1 第 4 条。
- xlings 的代码不指名使用者：door 读 home 的记录。

**跨平台。**

- 四个宿主的 okrun 在一台 Linux 机器上构建，Windows 的启动器是引擎已有的程序；发布不再需要 macOS 与 Windows 的构建机，只需要它们做候选验证。
- Windows 的启动链是启动器、okrun、镜像；构建规则里的 `$mcpp` 不经启动器。
- 入口在 Windows 上是 `.exe`，在 registry 里的位置由库决定。

**无感升级与兼容。**

- `.mcpp/.xlings.json` 是 mcpp 自己写的派生物，可以直接重建；核对了载荷在 store 里，重建不触发下载。
- `[xlings.workspace]` 不移除，所以索引里现有的清单不需要任何改动。
- 用户今天手工运行 registry 里的 `xlings` 的做法不再成立；入口对这个调用给出说明。写进 CHANGELOG。

**简洁。** 相对修订 2 去掉了：mcpp-index 的 PR、base 的版本、`[pack] runner`、发布里三台机器的 door 构建、渠道表里的 door。新增的机制只有一个（`home.entry`），它在 xlings 一侧。

**文档与渠道。** docs/20 的宿主表面今天写着「xlings 自身随 mcpp 分发」，原先漏了；补进 §7。真机的文档落在 docs/41，不新开一章。

**没有做到的。**

- D3 的可行性没有测量（§13 第 1 条）。
- §2 第 21 条的两处来自第三方脚本的注释，没有在 mcpp 一侧复现。
- §2 第 18 条只测到规划，没有链接。

### 第一次（修订 2）

- 修订 1 沿用 `XLINGS_DOOR` 与 `Home::open` 写环境的现状，与「环境是启动的参数」相反，且后者会泄漏到 mcpp 的子进程；新增对应的两条决定。
- 兼容目录的约束：核对后发现登记过的读法有二十余处标在读取处，这是登记表的设计；约束收窄为只管内部兼容，现有八处进基线。
- 只验证了新版读旧 home，补了反向。
- 漏了 Termux 的车道与国内镜像的全新安装。

## 16. 实施计划与任务依赖

一轮之内的先后。每个任务是所在 PR 的一个检查点（一个或几个提交）；探测的任务在只有 CI 的草稿 PR 里，结果写回 §10，不合入。状态一栏在实施中更新。

### 任务

| 编号 | 任务 | 仓库 | 依赖 | 完成的判据 | 状态 |
|---|---|---|---|---|---|
| P1 | 复用的原型：现有适配器对一个已发布的 xlings 的 home 走完 mcpp 的流程，作用域在 home 之外；列出接口缺的操作 | mcpp（草稿） | — | V16 中今天能测的各项有结果；缺的操作成表，交给 X8 | 完成：复用车道（`reuse_lane.sh`）以分支构建的 xlings 走完 mcpp 的流程（V16、V18、V21 的本地结果）；接口缺的操作已由 X8 补齐 |
| P2 | 按名字启动的原型：okrun 读记录启动镜像与原生程序 | openkal-image（草稿） | — | V3 的前半 | 完成：原型即 I1 的实现，Linux x86_64 上 11 个用例通过，请求结束的传递实测 |
| P3 | 镜像形态的 mcpp 的测量 | mcpp（草稿） | — | V1、V2、V4、V12 | 完成：V1（本地）；V2、V4 进入候选（五个宿主）；V12 由 `ci-fresh-install` 的两条 Termux 车道在发布之后以 bundle 运行（Z1） |
| P4 | git 依赖与构建成本 | mcpp（草稿） | X1 的分支 | V11、V15 | 完成：V11（本地）；V15（本地，见 §10） |
| P5 | 待定因的各项 | mcpp（草稿） | — | V6、V8、V10、V13 | 完成：V6、V8 有结果；V10 由 CI 探测定因（mcpp#1107）；V13 在 Linux 上不复现，两个用例在 macOS 上由 CI 运行 |
| I1 | okrun 按名字启动、记录的格式、三个系统上的用例 | openkal-image | P2 | 该仓库的 CI | 完成：openkal-org/openkal-image#5 合入，0.8.1 发布，索引收录（mcpp-index#1071） |
| I2 | openkal-image 发布；索引收录 okrun 的新版本 | openkal-image、xim-pkgindex | I1 | 从索引安装到的 okrun 带这项能力 | 完成：okrun 0.8.1 以平台 0.33.3 构建（资产修订 `platform-0.33.3`），GitCode 镜像逐个核对 sha256，xim-pkgindex#2160 合入 |
| I3 | 平台升到该版本并发布 | openkal-platform | I2 | 平台的 CI；mcpp 能以它为默认平台 | 完成：openkal-org/openkal-platform#4 合入，0.33.3 打标签并镜像，mcpp-index#1074；mcpp 的默认平台随之改为 0.33.3 |
| B1 | base 的模块包装改用集合的 feature（D26） | luban-os/base | — | base 的 CI | 完成：luban-os/base#5 合入（附带：CI 的 Windows 安装改用仓库里的脚本） |
| X1 | libxlings 成为工作空间成员；清单里的完整身份；模块包装改用集合的 feature，base 钉到 B1 | xlings | B1 | §2 第 17 条的规划通过 | 完成：提交在 xlings 的分支上，base 钉到 B1 的合入提交 |
| X2 | 不改使用者的进程环境 | xlings | X1 | 使用者测试断言环境不变 | 完成：base 的子进程环境层（luban-os/base#6 合入），libxlings 的库模式；使用者测试在每个操作之后核对二十六个名字 |
| X3 | `libxlings.worker`；door 是打开 home 时的值 | xlings | X1 | xlings 的 `main` 改用它，行为不变 | 完成：`claims`、`run`；`OpenOptions::door`；没有设置者的 `XLINGS_DOOR` 读取删除，worker 是本程序的再次启动 |
| X4 | 七组操作（§5.1 的表），每组一个提交 | xlings | X1 | 各组使用者测试的一段 | 完成：network、index（adopt、mirror、status）、store（collect、upstreams、duplicates、link、download 与 bundle 安装）、environment（info、pin_runtime）、home（`Home::create`）；载荷状态沿用 `resolve::payloads`；作用域见 X8 |
| X5 | 公开操作不打印；库不依赖渲染 | xlings | X1 | V5 | 完成：V5 成立；终端的叶子拆为 `modules/terminal`，库的清单不再有 `ui` 与 ftxui |
| X6 | xlings#776 | xlings | — | 两个已装版本间来回安装的 e2e | 完成：选择按存下的选择比较，声明点名的版本被选中；`self doctor` 报告声明与选择不一致；前缀的两个方向 |
| X7 | 入口是运行器的 home：启动记录的写出 | xlings | X4、I1 | V3 的后半 | 完成：`CreateOptions::runner`，`runner_entry`，启动记录由 shim 记录导出；V3 后半的本地部分成立 |
| X8 | 作用域的原子操作（位置作为值、安装而不激活、`[[index]]` 的目录与 store、回答 home）与只读体检的接口能力 | xlings | X4、P1 | P1 列出的缺项全部有能力与用例 | 完成（M7 补入按声明与锁安装的 `install::declared`、由 bundle 建立 home，协议 1.24）：`Home::project`（声明与状态目录分别给出，home 的已知项目记录状态目录）；安装而不激活与按路径查询沿用既有的选项；`[[index]]` 按 `index_repos` 的形状读，`dir` 与 `store` 已在其中；只读体检沿用 `self_doctor` 能力 |
| X9 | 库与接口同词表：缺的接口能力、两种方式的一致性测试 | xlings | X4、X8 | 一致性测试通过并进 CI | 完成：七个读操作两种方式的记录一致；新增能力十三个，协议 1.22 |
| X11 | xlings#780 的第 1、2、3、5、6、7、8 项（§5.14） | xlings | — | §5.14 每项的验证 | 完成：各项的测试本地通过；第 6 项在下一次复现之前保持打开（报告里会有栈）；第 8 项的校验对上一个发布不成立，见 §10 |
| X10 | 规范、接口清单；合入并发布 | xlings | X2 至 X9、X11、I2 | CI 全绿、自审、发布 | 完成：2026.12.19.1（xlings#781，#782 并入，§5.14 第 9 项）；2026.12.20.1（xlings#783：Windows on ARM64、按架构的版本、flavor、`mcpplibs.os` 0.4.16） |
| M0 | 依赖对齐：集合 `mcpplibs.mwrap`、`cmdline` 0.6.0、`os` 0.4.14、默认平台 0.33.x、自举 2026.12.13.2 | mcpp | — | 全量构建 | 完成：GCC `--strict` 构建通过 |
| M1 | 来源身份（D12 至 D15）与六个 issue 的用例 | mcpp | — | 各 issue 的复现成为通过的用例 | 完成：#1089、#1098、#1099、#1088、#1101 各有用例；#1008 不再复现（V8） |
| M2 | 头目录的系统属性 | mcpp | M1 | V7 | 完成：系统属性按来源；层的供给者编译自己时保持 `-I`；本地 e2e 通过（V7 的本地部分） |
| M3 | §5.10 的小项，一条一个提交 | mcpp | — | 各自的用例 | 完成：#1100、#1087、#1085、#1090、#1091、#1094、#1096、#1083 |
| M4 | `src/compat/` 与登记、基线 | mcpp | — | `check_compat_registry.py` | 完成：两个模块移入 `src/compat/`，七处内部标注进基线；`config-xlings-binary` 与 `vendored-xlings-env` 两行随 M6 的行为一起登记 |
| M5 | 适配器分层：映射、需求表、进程外的传输；不读写 xlings 的状态文件；布局按握手 | mcpp | P1 | 现有的全部用例在今天的布局上（registry 里的 xlings 二进制）不变地通过；适配器里没有对 `.xlings.json` 的读写 | 完成（随 M8）：需求表代替钉版；registry 的索引记在 `.mcpp-registry.json`，工程的环境声明在 `.mcpp/xlings.toml`；早先的 `.mcpp/.xlings.json` 由 src/compat 移除 |
| M6 | provider 的决定：两个配置键、初始化时的检测、每次运行的核对、机器级的作用域、home 级操作的归属、出问题时的规则、`self env` 与 `self doctor` | mcpp | M4、M5、X8 的分支 | V16、V18、V21 | 完成：两个键与两个环境变量、初始化时的检测与说明、`self init --provider`、每次运行的核对（`provider-unavailable`）、机器级的作用域与不选择的安装、镜像与回收的归属、失败的三行结尾、`self env` 与 `self doctor`；复用车道（V16、V18、V21）本地通过，切换到内置时不再把复用的 home 当作 registry 的位置读 |
| M7 | `[xlings]` 的两张表名、`subos = { path }`、第二版的声明、状态的位置 | mcpp | M6 | §5.7 的每条规则一个用例，两种 provider 各一遍 | 完成：两张表名与一份清单一个名字（加载错误，目标选择器同）、`mcpp add` 写进已有的表；`subos = { path }` 由 provider 以 `install_declared` 做成，状态按 provider（registry 在 `.mcpp/.xlings/`，复用在文件旁的 `.xlings/` 并给子进程 `XLINGS_PROJECT_DIR`、`XLINGS_PROJECT_SUBOS`）；拒绝 `environment-declaration`、提示 `xlings-toml-unused`；e2e 各规则的用例，内置一遍、复用（替身）一遍；SPEC-004 §4.9、docs/23 |
| M8 | 进程内的传输（libxlings）；三处钉版；`main` 的 worker；取得 xlings 二进制的链路删除 | mcpp | M5、X2 至 X5、X9 的分支、P4 | V17；边界检查 | 完成（V17 见结果）：内置 registry 经进程内的传输；端口的 home 级操作改为能力；钉版与取得二进制的代码删除；`main` 的 worker；边界检查管住 `libxlings` 的导入 |
| M9 | 内置 registry 的入口是 okrun；旧入口的替换（默认环境不迁到机器级的作用域，修订 11） | mcpp | M8、X7 的分支、I3 | V9、V19 | 已完成（本地）：入口、旧入口的替换（含 xlings 一侧旧入口链接的改指）、陈述只在变化时带到 registry、借用的 registry 不陈述入口；V9、V19 本地通过，CI 的升级车道在 M12 |
| M10 | openkal 目标、`self_command()`、默认平台、启动器的启动名、宿主事实改为运行期（§10「镜像形态的宿主判断」）、锁的互斥（D28） | mcpp、openkal-linux、openkal-macos | I3、P3 | 镜像形态的 mcpp 自构建；V1 的预算 | 进行中：默认平台与启动名已在前面的提交完成；D28 完成（openkal-linux 0.28.2，mcpp 的锁与命令行上限经 `mcpplibs.os`，`src/native` 删除）；宿主事实改为运行期、D9 与 V1 完成，镜像在 Linux 上构建并运行一个工程（本地）；V2、V4 与其他宿主上的镜像由 M12 的车道验证 |
| M11 | iOS：宿主图的环境、真机的脚本与层级 | mcpp | P5 | `ci-macos-ios` 的新断言；真机的脚本是 SKIP | 完成：两个 V13 用例（`run/environment`、`macos/rows`）；真机脚本 1180 与能力 `ios-device`（run_all.sh 的探测，列入 coverage-exceptions.tsv）；docs/21 的升级条件，docs/41 的一节，docs/20 的宿主表面；macOS 上的结果待 CI |
| M12 | CI 的车道：一致性测试、复用与版本差、故障注入、镜像车道、升级的两个方向、Luban 系统里的复用 | mcpp | M6 至 M10 | 各车道通过；V20 | 进行中：复用车道（`ci-reuse.yml`，含版本差与故障注入）本地通过；镜像车道由 release-form 之后的 Linux 单元分片（release 形态）与五个宿主的候选承担，候选增加 V2（带空格的路径上带构建程序的工程）与 V4（Ctrl-C 与只终止 mcpp 之后没有残留的程序，POSIX 宿主）；升级车道增加反向的一格（plain：上一个发布回到这个 home，构建或以具名的原因拒绝）。V20 要求系统里的 xlings 满足需求表，在 xlings 2026.12.19.1 发布之后以本机的 Luban 系统运行（Z1） |
| M13 | 发布的四段、全部取包的 workflow、渠道的工具 | mcpp | M9、M10 | 候选在五个宿主上通过 bundle 与 okb 两条入口 | 实现完成（§5.6）：打包与候选、清单模式 2 与本仓库的五个读者、install.sh、镜像、取发布物的各处、全新安装车道；候选的实机结果待 CI |
| H1 | Homebrew 的 formula 取 bundle，更新脚本按形态写发布块 | homebrew-mcpp | M13 | tap 的 CI；发布后的更新写出 bundle 形态，`macos-brew-fresh` 车道通过 | 合入：mcpp-community/homebrew-mcpp#1（formula 取 bundle，更新脚本按形态写发布块）；发布后的更新与 `macos-brew-fresh` 在 Z1 |
| N1 | Nix 的 flake 读清单模式 1 与 2 | nix-mcpp | M13 | flake 的 CI；发布后的 bump 构建并运行 | 合入：mcpp-community/nix-mcpp#1（模式 2 的发布取 bundle，模式 1 保留归档）；发布后的核对在 Z1 |
| M14 | 规范、两种语言的文档、CHANGELOG、版本；libxlings 换成标签；合入并发布 | mcpp | 以上全部、X10、H1、N1 | CI 全绿、自审、发布；发布开出索引的 PR | 完成：版本 2026.12.20.1（修订 15 统一；先定为 2026.12.19.1，那个版本号由 xlings 先发布），文档与规范中的 Unreleased 换成版本，libxlings 钉 `v2026.12.20.1` |
| G1 | §5.11 第 5 至 8 条；`dist-apple` 的文档 | mcpp-plugins | 开发无依赖；合入在 M14 之后 | 以发布的 mcpp 验证 | 进行中：mcpp-plugins#83（0.32.0：签名的事实来自环境、`--format ipa`、设备运行器 0.2.0）；第 7、8 条在 xim-pkgindex#2161（apple-device-tools 0.2.0） |
| K1 | `mcpp` 条目改为 okb | xim-pkgindex | M13（recipe）、M14（条目） | 从索引安装到新版本，初始化时复用安装它的 home | 进行中：recipe 的 install 与 config 接受 okb，autoupdate 指向 okb，索引的客户端下限提到 2026.12.19.1；版本条目由发布写出。本地实测发现 xlings 入口与镜像的两处缺陷（§5.14 第 10 项），修正在 xlings 的 PR |
| U1 | 新版本的提示与 `mcpp self update`（§5.15）：端口的查询、状态文件、只对 xlings 安装的判断与固定的判断、补救命令收为一个函数、`self update` 经 xlings、`notices.update` 键、规范与两种语言的文档 | mcpp | 无 | 单元与 e2e（§5.15 的验证） | 已实现（SPEC-010 §7、docs/25 §7） |
| C1 | CI 的 xlings 改用 `openxlings/setup-xlings@v1`（§5.16） | mcpp | 无 | 全量 CI | 完成：CI 里取 xlings 的各处是 `openxlings/setup-xlings@v1`（15 处）；全新安装车道照用户的做法运行 quick_install；按平台拼归档名与旧地址的下载已删除 |
| Z1 | 生态核对：mcpp-plugins、mcpp-index 的矩阵、从上一个发布升级、国内镜像的全新安装 | 各仓库 | K1、G1 | 全部通过 | 未开始 |
| Z2 | 两次钉版：mcpp 的自举钉版（CI 自举用的 xlings 一同前移到索引下限之上）；xlings 对 mcpp 的钉版，并删除它改写启动器的脚本；AUR `mcpp-m` 前移到本次发布的源码包与摘要 | mcpp、xlings | Z1 | 两个仓库的 CI | 未开始 |

### 依赖

```mermaid
flowchart LR
  P1[P1 复用的原型] --> X8
  P1 --> M5
  P2[P2 按名字启动的原型] --> I1 --> I2 --> I3
  I1 --> X7
  B1 --> X1
  X1 --> X2 & X3 & X4 & X5
  X1 --> P4[P4 git 依赖]
  X4 --> X7 & X8
  X8 --> X9 --> X10[X10 xlings 发布]
  X11 --> X10
  I2 --> X10
  M1 --> M2
  M5 --> M6 --> M7
  X8 --> M6
  M5 --> M8
  X9 --> M8
  P4 --> M8
  M8 --> M9
  X7 --> M9
  I3 --> M9 & M10
  P3[P3 镜像的测量] --> M10
  P5[P5 定因] --> M11
  M7 & M9 & M10 --> M12
  M9 & M10 --> M13
  M13 --> H1[H1 Homebrew] & N1[N1 Nix]
  M12 & M13 & X10 & H1 & N1 --> M14[M14 mcpp 发布]
  M14 --> K1 --> Z1 --> Z2
  G1 --> Z1
```

- **立即可以开始、互不相干的**：P1、P2、P3、P5、B1、X6、X11、M0、M1、M3、M4、G1。
- **关键路径**：P2 → I1 → I2 → I3 → M10 → M13 → M14 → K1 → Z1 → Z2。它经过 openkal 家族的一次发布，所以 P2 与 I1 最先做。第二长的一条是 P1 → X8 → X9 → X10 → M14。
- **在等待中并行的**：xlings 的 PR 进行时，mcpp 一侧的 M1 至 M7 不依赖它的发布，M5 至 M7（复用的一侧）只需要一个已发布的 xlings 加 X8 的分支构建；openkal 家族发布时，X1 至 X6、X8、X9 与 mcpp 的 M1 至 M8 都不被挡住。
- **mcpp 对未发布的 xlings 的依赖** 在 M8、M9 里是分支，M14 里换成标签（§9）。

### 门

四处测量决定后面的形状；不成立时的做法在 §10，这里只写它们挡住什么。

| 门 | 测量 | 挡住 | 不成立时 |
|---|---|---|---|
| 复用成立 | P1（V16） | X8、M5 至 M7 | 缺的操作进 X8；某项操作在复用时确实做不到，则它在复用时拒绝并说明。整体不成立则回到评审 |
| 按名字启动成立 | P2（V3） | I1 至 I3、X7、M9 | 入口是索引里的 door（修订 3）；I1 至 I3 与 X7 不做，M9 改为取 door |
| 镜像的每步开销 | P3（V1） | M10 | `mcpp-step` 进入 M10 |
| 一个适配器两种传输 | M8（V17） | — | 端口后面两个适配器，共用一致性测试；其余任务不变 |

### 检查点与合入

- 每个任务在本地通过构建与受影响的测试后提交。完整的 CI 在这些边界上跑：mcpp 是 M4、M7、M9、M10、M12 与 M14 之后；xlings 是 X6、X9 与 X10 之后。
- 推送之前以 clang 构建一遍，并核对表面清单的差异：新增的键、环境变量与理由标记各有一个通过的 C++ e2e 用例。
- 合入的条件对每个仓库相同：必需的检查全绿；然后是一次完整的评审（差异、文件清单、作者、文档与规范是否同步）。
- 发布的先后是 §11：openkal-image、openkal-platform、xlings、mcpp，然后是索引与两次钉版。
