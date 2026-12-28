# 20 —— 工具链管理

**读者：** 在意「哪个编译器在跑」的人——一条版本下界、第二套工具链，或者一台
不许用自带编译器的机器。

**本章回答的那一个问题：** 这个工程会被哪个编译器构建、它怎样被安装、以及怎样
换成另一个。

**不在这里：** 这套解析是怎么实现的，那是
[91 —— 工具链机制内幕](91-toolchain-internals.md)；以及 target 怎样命名，那是
[21 —— 目标三元组](21-the-target-triple.md)。

> mcpp 维护一个独立的工具链沙盒，与系统 PATH 完全隔离。

## 设计动机

C++23 模块对编译器版本相当敏感，不同版本的 GCC / Clang 在模块语义的处理上
存在明显差异。系统包管理器提供的版本通常滞后，而多版本共存又带来维护负担。
mcpp 把所有工具链装进同一个沙盒目录（`~/.mcpp/registry/data/xpkgs/`），让每个
工程按需选择自己需要的版本，而不触碰系统环境。

## 自动安装

首次运行 `mcpp build` 且尚未配置工具链时，mcpp 会为当前宿主安装并持久化一对
默认值。这个选择是按宿主区分的：

- Linux x86_64 使用面向原生 glibc ABI 的 `gcc@16.2.0`，X11、OpenGL 与系统库
  因此可以直接使用。
- Linux aarch64 使用面向原生 glibc ABI 的 `llvm@23.1.3`（2026.10.8.1+）。
- 其他 Linux 架构使用 `gcc@16.2.0-musl`，这是一套自包含的全静态工具链。
- macOS 使用 `llvm@23.1.3`。
- Windows 上存在可用 MSVC 时使用面向 MSVC ABI 的 `llvm@23.1.3`；没有可用
  MSVC 时使用 `gcc@16.2.0`，target 为 `x86_64-windows-gnu`（MinGW-w64，默认
  静态链接），说明 MSVC ABI 缺的是哪一半（Visual Studio 的 C++ 工具或 Windows SDK）
  以及查找过的位置，并把这一对记为本机默认值。两半都齐备之后，
  `mcpp toolchain default llvm@23.1.3` 把本机切换到 MSVC ABI。
- ARM64 上的 Windows *（2026.12.20.1+）* 有可用 MSVC 时使用 `msvc@system`，即 Visual Studio
  自己的编译器（`Hostarm64/arm64`），面向 MSVC ABI（`aarch64-windows-msvc`）。`llvm@23.1.3`
  以同一 ABI 构建，包括 `import std`*（2026.12.27.1+；此前停在 Visual Studio 2026 的 `std` 模块）*，
  并能汇编 GNU 语法的 `.S` 源文件，`cl.exe` 不能。没有可用 MSVC 时使用原生的 `llvm@23.1.3`，
  target 为 `aarch64-windows-gnu`（MinGW-w64 base 包：UCRT、libc++，默认静态链接）；除非声明
  （`gcc@17.0.0-<日期>`，见下文），那里不使用 GCC 载荷。
- Android（Termux）使用 GNU/Linux 在同一架构上的默认值：aarch64 上为
  `llvm@23.1.3` 加受管 glibc。需要 Android 10 或更高版本（shell 以 `/bin/sh` 取得），
  以及 xlings 2026.10.10.2 或更高版本，它在不能创建硬链接的应用沙箱中解包载荷。

被指定过的工具链——写在 `mcpp.toml` 中、由 `--toolchain` 给出，或是本机默认值——
永不被换成 MinGW-w64。它需要 MSVC ABI 而 Visual Studio 的 C++ 工具或 Windows SDK
缺失时，构建在规划阶段被拒绝，错误写出缺的那一半、查找过的位置与可选做法：安装缺失的
部分或设置 `WindowsSdkDir`；`mcpp toolchain install msvc`（受管 MSVC，自带 SDK）；或用
`--toolchain`、在 `mcpp.toml` 中自行选择 MinGW-w64。

在 Linux 宿主上，全静态的 musl 产物始终只差一个参数：
`mcpp build --target x86_64-linux-musl`。

后续构建不会再次触发这个流程。

> [!TIP]
> 在 CI 中，设置 `MCPP_NO_AUTO_INSTALL=1` 可以只关闭工具链自动安装。需要
> 完全离线的命令时，使用 `mcpp --offline` 或 `MCPP_OFFLINE=1`；它们同时也会
> 阻止索引刷新与下载。

## 身份模型：Toolchain × Target

一切命名由两条正交轴构成：

- **toolchain** = `family@version`，`family` ∈ `gcc | llvm | msvc | emsdk |
  android-ndk`——即*由谁编译*
- **target** = 一个三段三元组 `arch-os[-env]`（例如 `x86_64-linux-musl`、
  `x86_64-windows-gnu`、`aarch64-macos`）——即*产出给谁用*

变体（`gnu | musl | msvc`）存在于 target 的 `env` 段里，永远不进工具链名字。
「cross」同样不是一个名字——它只是 `host ≠ target` 这一层关系，原生构建与
交叉构建用的是同一条命令。旧拼写（`musl-gcc`、`gcc@15.1.0-musl`、`mingw`、
`mingw-cross`、`clang`、`x86_64-w64-mingw32`）作为别名被**永久接受**，归一到
这套模型并打印一行 `note:` 提示。

## 手动安装

```bash
mcpp toolchain install gcc 16.2.0           # host target (GNU libc on Linux)
mcpp toolchain install llvm 23.1.3          # LLVM/Clang, default on macOS and Windows with usable MSVC
mcpp toolchain install gcc 16 --target x86_64-linux-musl    # musl target payload
mcpp toolchain install --target x86_64-windows-gnu          # family omitted → the
                                            # target's convention pin (gcc@16.2.0)
```

显式安装主要用于 CI 缓存预热与离线准备——`mcpp build --target <triple>` 会
自动安装该 target 所需的一切。

版本号支持部分匹配，解析方式见[解析与锁](#解析与锁202611211)：

```bash
mcpp toolchain install gcc 15               # the newest 15.x.y release of the index
mcpp toolchain install gcc@16               # the @ form works too
```

### 已安装工具链的新打包（2026.10.17.1+）

上游版本不变、安装的内容变化时（为新的 glibc 布局重新生成 cfg、为 Android 去掉硬链接），索引提高该版本的打包
`revision`。已安装的载荷只要*可用*，构建就继续使用它；构建不会为一个已有的工具链下载新打包。`mcpp index update`
列出刷新后的索引重新打包了的已装载荷，`mcpp toolchain list` 标出它们，按名字安装该工具链即取得新打包：

```text
$ mcpp toolchain list
Toolchains:
  *  llvm 23.1.3             (default)  (packaging revision 1 available: `mcpp toolchain install llvm 23.1.3`)
$ mcpp toolchain install llvm 23.1.3
    Updating llvm@23.1.3  packaging revision 0 → 1
```

修订修复的是每个已装载荷都有的缺陷时，索引同时提高该版本的 `floor`，低于它的已装载荷在下一次构建时被替换，
并说明原因。替换失败时已装载荷保留；`mcpp toolchain install` 此时报错，并说明仍在使用的修订号。

## 族名所对应的包，与作为工具链的任意包（2026.11.13.1+）

族名（`gcc@16.1.0`、`llvm@23.1.3`）是简写。它在某台主机上为某个目标安装索引里的哪个包，是数据：
`modules/toolchain-model/data/builtin.toml` 的 `[[toolchain.payload]]` 条目，按序尝试，取第一条在本机服务该目标的。
Linux x86_64 上为 `x86_64-linux-musl` 的 `gcc` 是 `musl-gcc`，其他主机上是 `x86_64-linux-musl-gcc`；为
`x86_64-windows-gnu` 的 `gcc` 在 Windows 上是 `mingw-gcc`，其他主机上是 `mingw-cross-gcc`；为 `aarch64-windows-gnu` 的
`gcc` 是 `arm-mingw-gcc`，即 Arm 的 Windows on Arm64 GNU 工具链（周快照，以版本 `gcc@17.0.0-<日期>` 固定；异常为 SJLJ），
在 Windows on ARM64 上运行；Arm 为 Linux 与 macOS arm64 构建的交叉工具链依赖宿主的库（glibc 2.38、libz 与 libzstd；
Homebrew 的 libzstd），不作为载荷 *（2026.12.20.1+）*。条目陈述的载荷名
（`musl-gcc@16.1.0`、`emsdk@6.0.9`）可直接使用，`mcpp toolchain list` 也经同一组条目识别已安装的载荷。

平台包以同样的键陈述自己的条目（`[[platform.payload]]`，[35 —— 平台](35-platforms.md)）；选择了该平台的构建先询问它的条目，
再询问内置条目，因此一个编译器的发行版不需要新的 mcpp 即可服务一个目标 *（2026.12.20.1+）*。

族的版本属于索引而不属于引擎：索引发布之后，清单或 `--toolchain` 直接写它，不需要新的 mcpp。部分版本取该系列最新的正式版
（`gcc@16.2` 即 16.2.0）。主干快照按 GCC 自报的形式写作 `<major>.0.0-<YYYYMMDD>`；日期是预发布段，因此 `gcc@17` 不选中它，
只有写全版本才使用：

```toml
[toolchain]
default = "gcc@16.2"                    # 16.2.x 中最新的正式版
# default = "xim:gcc@17.0.0-20261108"   # GCC 2026-11-08 的主干（实验性）
```

索引里的其他包只要描述自身，就是工具链。`xim:<name>@<version>` 安装它，并按 `path:<根>` 加它的
`.mcpp-toolchain.json`（schema 2）所陈述的表解析；键即清单 `{ path = ... }` 表的键，各自相对载荷根，越出载荷即被拒绝：

```json
{ "schema": 2, "family": "gcc", "prefix": "riscv64-elf-",
  "sysroot": "riscv64-elf", "tools": { "cxx": "bin/riscv64-elf-g++" } }
```

`family` 是其驱动程序的选项写法（`gcc` 或 `llvm`）；未写时由 C++ 驱动程序的名字判定。没有该文件的包被拒绝，并指出文件名。
不带 `xim:` 的未知名字被拒绝，消息列出族、表中的载荷与这种写法。

### 没有 C++ 模块的编译器（2026.11.13.1+）

GCC 14 之前的版本既没有 `-fmodules`，也没有 P1689 扫描（实测 DJGPP 的 GCC 12.2.0）。使用它时，mcpp 依据自己对源码的扫描，
把不声明、不导入任何模块的 C++ 单元作为不带模块选项的翻译单元构建，C 单元与其他编译器相同。声明模块、属于模块单元或导入
模块（含 `import std;`）的单元在规划时被拒绝，并指出文件及其所需。

## 解析与锁（2026.11.21.1+）

一个由包提供的工具链请求只有一个回答，`mcpp toolchain install`、`mcpp toolchain default` 与构建取同一个：

| 请求 | 回答 |
|---|---|
| 完整版本（`gcc@16.1.0`） | 该版本 |
| 部分版本（`gcc@16`、`gcc@16.2`） | 本地索引中以它为前缀的最新正式发布；未安装时由构建安装 |
| 预发布（`xim:gcc@17.0.0-20261108`） | 只由完整的键选中，部分版本从不选中它 |
| 任一请求，而索引中没有该包 | 已安装的最新匹配，并报告为 degraded：更新的发布未被考虑 |

写在 `mcpp.toml` 中的部分版本（`[toolchain]`、`[workspace.toolchain]`、`[target.<triple>] toolchain`）记入 `mcpp.lock`，
之后的构建取记录的版本：

```toml
[toolchain."xim:gcc@16"]
version = "16.2.0"
```

- 完整版本即其自身的记录，不写入；由 `--toolchain`、机器的缺省或 mcpp 选择的工具链也不写入。
- `mcpp update` 删除全部记录；`mcpp update gcc`（或 `mcpp update xim:gcc@16`）删除该工具链的记录。下一次构建重新解析。
- `--locked` 与 `--frozen` 之下锁保持原样。升级前写出的锁没有该请求的记录：构建解析它，以 note 说明，不拒绝。

没有写明工具链的工程取机器的缺省（`mcpp toolchain default`）或 mcpp 自身的缺省。该缺省给出的工具链与工程上一次构建所用的不同时，
构建说明一次：

```
note: the default toolchain (`mcpp toolchain default`) is now gcc@16.2.0; this project last built with gcc@16.1.0
  help: to keep a version, state it in mcpp.toml: [toolchain] default = "gcc@16.1.0"
```

工程上一次所用的工具链按目标记在 `target/.mcpp-notices` 中；工程的第一次构建与 `mcpp clean` 之后的第一次构建没有可比的值。
以 `--toolchain` 进行的构建既不参与比较，也不被记住。

## 配套载荷（2026.11.21.1+）

一个由包提供的工具链的配套载荷——GCC 用以汇编与链接的 binutils、glibc 基础层的 Linux 内核头文件、GCC 的运行库——取工具链载荷为本宿主声明的
运行依赖的版本。两个描述文件给出声明，依次读取：载荷安装时的描述文件（安装器把它保存在载荷旁），然后是索引当前的描述文件；store 持有的
第一个声明决定（*2026.11.22.1 起*）。索引更新改变了声明时，已安装的工具链不因此失去配套载荷；此前 xim 的配方改到 store 中没有的版本后，已安装的
GCC 失去 binutils。从 `[xlings] upstream` 链接载荷的 home 持有索引所声明的配套载荷，载荷旁是上游的描述文件，取前者。store 中有多个版本时
取声明的版本；没有声明时取最新版本。store 一个声明也不满足时报告为 degraded；`mcpp toolchain install` 安装声明的版本。

工程可以在 GCC 旁写明 binutils：

```toml
[toolchain]
default = { package = "gcc@16.2.0", companions = { binutils = "xim:binutils@2.47" } }
```

构建安装该包，输出 `Companion binutils 2.47 (<dir>)`，并把它的目录交给编译器驱动。低于 GCC 载荷所声明版本的 binutils 被拒绝
（`companion-too-old`）：GCC 在构建时按所用的 binutils 选定汇编器的能力。`companions` 只有 binutils 一项；内核头文件是目标的 `kernel-abi` 层，以
`[target.<selector>.layers] kernel-abi` 陈述（[22 —— 目标侧](22-target-side.md)）；没有陈述、基座又不带内核头文件时，
它们随工具链载荷的声明（mcpp 2026.11.23.1+）。

## 切换默认工具链

默认值是一*对*——toolchain 轴 + target 轴（省略 target 即宿主）：

```bash
mcpp toolchain default gcc@16.1.0
mcpp toolchain default gcc 15               # partial version → the newest 15.x.y release, which must be installed
mcpp toolchain default gcc@16 --target x86_64-linux-musl   # "default to fully-static musl"
```

部分版本按构建的方式解析，写入的是完整版本。这一对默认值持久化为 `~/.mcpp/config.toml` 中的
`[toolchain] default = "gcc@16.1.0"` 加上
`default_target = "x86_64-linux-musl"`。（存量配置里 `default =
"gcc@15.1.0-musl"` 这类合并拼写原样可用，不受影响。）

在原生 Linux aarch64 上（2026.10.8.1+），原生载荷发布后，显式迁移同时
选择 LLVM 23.1.3 与 GNU 目标：

```bash
mcpp toolchain install llvm 23.1.3
mcpp toolchain default llvm@23.1.3 --target aarch64-linux-gnu
```

该命令将 `llvm@23.1.3` 与 `aarch64-linux-gnu` 记录为默认值对。存量配置在
显式修改前保持有效；工程清单中的声明保留原有优先级。

### 一次构建的编译器选定

有五种来源可以给它命名。它们分级排列，而正是这套分级，让工程能够写下的那两条
压过 mcpp 自己保管的一切：

| | 来源 | mcpp 可否改写 |
|---|---|---|
| 1 | `mcpp.toml` 里的 `[target.<triple>] toolchain` | 否 |
| 2 | `mcpp.toml` 里的 `[toolchain] default`（或 `MCPP_TOOLCHAIN`） | 否 |
| 3 | 依赖给出的 `requires = ["mcpp:compiler=<族>"]` | — |
| 4 | target 行自身的 pin（当该行的载荷供给 target 侧时） | 是 |
| 5 | `mcpp toolchain default`，以及 mcpp 首次运行时的默认值 | 是 |

**一个依赖可以要求一个编译器族。** 一份 C++ 运行时是为某一个族 configure
过的，并把这份配置记在自己发布的头文件里，因此提供它的包会说明自己是为哪个
编译器构建的。当这条要求与第 4、5 级——mcpp 自己推导出来的答案——不同时，
mcpp 就为这次构建取用被要求的那个族：

```
$ mcpp build
   Resolving toolchain
    Resolved llvm@23.1.3 → …/xim-x-llvm/23.1.3/bin/clang++
             required by openkal-llvm-runtime@0.1.3 (`requires = ["mcpp:compiler=llvm"]`),
             not your gcc@16.1.0 — this project only
```

**什么都不写。** 不写 `~/.mcpp/config.toml`，也不写工程自己的 `mcpp.toml`。
这条要求是**这次构建**的性质，所以只作用于这次构建；这台机器的默认值对其他
每一个工程都保持原样。版本取自已经装好的那些——走的是与
`mcpp toolchain default <族>` 相同的解析——只有该族一个版本都没装时，才取
生态自己的 pin。这个 pin 取自载荷正是要求所指的那一行：`llvm` 取
`llvm@…` 的 pin，不取 Android NDK 或 emsdk 的——它们是其他载荷里的 llvm 族
编译器；`mcpp:compiler=emsdk` 或 `mcpp:compiler=android-ndk` 取它自己载荷的
pin(mcpp 2026.9.15.2+)。

**工程自己写下的编译器不会被改写。** 在第 1、2 级上，工程已经说明了自己用
什么构建，依赖与之不一致就是一次真实的矛盾：

```
error: `openkal-llvm-runtime@0.1.3` requires the compiler to be `llvm`.
         compiler          gcc            (16.1.0, payload)
         required          llvm           (required by openkal-llvm-runtime@0.1.3)
       This build's compiler is stated in [toolchain] in mcpp.toml, and a compiler
       the project states outranks one its dependencies ask for.
       Change it to `llvm`, or remove it — with nothing stated, mcpp takes the
       compiler the graph requires and changes no configuration to do it.
```

**两个依赖要求不同的族是一个错误，不是一次挑选。** 一次构建只有一个编译器；
按图的遍历顺序来决定，等于让一个作者既写不出来也预测不了的顺序做主，而且会
满足其中一个包，让另一个包在自己的头文件里失败。

## 查看工具链状态

```bash
mcpp toolchain list
```

输出分两块——每条轴各一块：

```
Toolchains:
  *  gcc 16.1.0              (default)
     gcc 15.1.0
     llvm 23.1.3

Targets:
     TARGET                  NOTE                  TOOLCHAIN         STATUS
     x86_64-linux-gnu        host                  gcc 16.1.0        installed
  *  x86_64-linux-musl       static                gcc 16.1.0        installed
     x86_64-windows-gnu      PE, static, cross     gcc 16.1.0        installed
     aarch64-linux-musl      static, cross         gcc 16.1.0        available
     riscv64-linux-musl      static, cross         gcc 16.1.0        available

Available toolchains (run `mcpp toolchain install <family> <version>`):
     gcc 15.1.0 / 13.3.0 / 11.5.0 / 9.4.0
     llvm 20.1.7 / 22.1.8
```

`*` 标记当前的默认对。Targets 块是 target 词汇表的实时视图，共有四种状态：

| 状态 | 含义 | 后续步骤 |
|---|---|---|
| `installed` | 本机已有的载荷就能产出它 | 无 |
| `available` | 本宿主上存在可安装的载荷 | `mcpp toolchain install` |
| `via dependency graph` | 编译器在本机，而该 target 的系统不在，由包供给 | 依赖一个实现该 target 内核接口与 C 库的包 |
| `planned` | 已登记在词汇表中，尚未发布 | 为构建指定工具链，或选择服务该行的平台 |

`planned` 行在两种情形下构建：构建指定了工具链（`[target.<row>] toolchain`、`--toolchain`），或为该请求选择的
平台（`--platform`、`[target.<row>] platform`、配置）以工具链列出该行——列在 `[platform] targets` 中且有
`toolchain`，或列在指定了工具链的 `[[platform.provider]]` 中（2026.11.14.1+）。由平台的陈述决定；不列出该行的
平台会在拒绝信息中被指名。目标集合（`--target openkal`）的各个分支按同一规则逐一判断。

**不出现在这个块里的 target，在本机根本构建不了**——而这句话现在比以前更窄。
在 mcpp 2026.8.25.2 之前，这个块只列出载荷能服务的那些，于是「系统来自依赖图」
的 target 会缺席，即便同一台机器能为它产出真实的产物。`x86_64-windows-msvc`
与 `aarch64-macos` 在 Linux 宿主上仍然缺席，这是**对的**：MSVC 与 macOS SDK
是宿主专有的，没有依赖能替代它们。

## Windows PE 之 MinGW-w64(`x86_64-windows-gnu`，无需 Visual Studio)

**没有装 Visual Studio 时，这就是 Windows 上的默认值。** Windows 自带 UCRT
运行时 DLL，但不带 MSVC STL 或 Windows SDK——两者都只随 Visual Studio 的
「Desktop development with C++」负载一起安装。由于 Windows 上的 llvm 打的是
MSVC ABI，两者都需要，所以 mcpp 首次运行时会探测机器上是否有可用的 MSVC
（STL **与** SDK 两者齐备——只具备其一才是真正的陷阱），探测不到就落回这里，
并把这个选择持久化，之后的构建不再重复提示。不需要安装或配置任何东西。

同一道检查也会修复既有配置：如果 mcpp 早先自己选定的 `[toolchain] default`
在这台机器上已经不可用了，它会被就地改写，并打印一行说明。但用户在
`mcpp.toml` 里显式写下的 `[toolchain]`（或 `[target.X].toolchain`）永远不会
被推翻——一个需要 MSVC ABI 去链接 vcpkg 预编译 `.lib` 文件的工程，得到的是
一条指明替代方案的错误，而不是被静默换掉 ABI。

mcpp 里的「MinGW」是一个 **target**，不是工具链名：`x86_64-windows-gnu`——
GCC 产出带 GNU CRT 的 Windows PE。两种宿主用同一个身份、同一条命令；由哪个
自包含载荷来承接，是自动分流的（Windows 宿主 → winlibs UCRT 构建；Linux
宿主 → 从源码构建的 MSVCRT 交叉工具链，在 CI 中经 wine 实测）：

```bash
mcpp build --target x86_64-windows-gnu       # from Windows OR Linux
mcpp toolchain default gcc@16 --target x86_64-windows-gnu
# legacy spellings still accepted: mingw@16.1.0, mingw-cross@16.1.0,
# --target x86_64-w64-mingw32
```

它走常规的 GCC 模块管线（`gcm.cache`、经由 libstdc++ 的 `bits/std.cc` 实现
`import std`）。该 target 的默认 linkage 是**静态**——产出的 `.exe` 完全
自包含（不需要随包分发 `libstdc++-6.dll`，可以直接在 wine 下运行）。要退出这
个默认值，写在 target 段上——`linkage` 只认精确三元组（见
[mcpp.toml](04-mcpp-toml.md) §2.7），`[build] linkage` 这个键并不存在，写了
会被静默忽略：

```toml
[target.x86_64-windows-gnu]
linkage = "dynamic"
```

manifest 中：

```toml
[toolchain]
windows = "gcc@16"            # gcc family on Windows = MinGW-w64
# legacy value "mingw@16.1.0" keeps working
```

产物名跟随 **target**，而静态库的命名约定分岔点是三元组的 *env* 段，不是
OS：

| Target | `kind = "lib"` 产出 |
|---|---|
| `x86_64-windows-gnu` | `libfoo.a`（GNU 约定） |
| `x86_64-windows-msvc` | `foo.lib`（MSVC 约定） |

2026.8.3.3 之前，Windows 宿主上的 mingw 构建产出的是 `foo.lib`——一个 GNU
归档顶着 MSVC 的名字，MSVC 拿不去用。若有脚本按 `*.lib` 收集
`windows-gnu` 构建的产物，现在要改成 `*.a`。


### clang 配 MinGW-w64 载荷（2026.11.9.1+）

MinGW-w64 提供者与 gcc、llvm 配对。声明 llvm 时（`--toolchain llvm@<v>` 或 `[target.x86_64-windows-gnu] toolchain`），
该载荷按 gcc 的方式安装，并成为 clang 的 sysroot：其 C 库、libstdc++（`bits/std.cc` 即 std 模块，`import std` 可用）与 GCC
运行库，由 lld 链接。构建报告 `Pairs clang ... with the gcc@<v> payload`。

## Windows 上产出 Linux ELF(`x86_64-linux-musl`，无需 WSL)

上一节的镜像：一台 Windows 机器直接产出**完全静态的 Linux 二进制**，不需要
WSL、不需要容器，也不往系统里装任何东西。

```bash
mcpp build --target x86_64-linux-musl        # from Windows OR Linux
```

两种宿主上这条命令**逐字相同**，因为「cross」在 mcpp 里不是一个名字，它只是
`host ≠ target` 这一层关系。由哪个载荷承接 target 是自动分流的：Linux x86_64
宿主安装原生的 `musl-gcc`；Windows 宿主安装一条 **canadian-cross** GCC（以
`x86_64-linux-gnu` 构建 → 运行于 `x86_64-w64-mingw32` → 产出
`x86_64-linux-musl`）。两者都是 GCC 16.1.0，也都带 `bits/std.cc`，所以
`import std` 在两边行为一致。

产物是没有 `PT_INTERP` 的全静态 ELF——不挑发行版、不挑 libc，这正是 musl
成为第一个被打通的 Linux target 的原因：

```console
$ file mcpp
mcpp: ELF 64-bit LSB executable, x86-64, statically linked, stripped
```

Windows 上**不支持** `x86_64-linux-gnu`：glibc target 还需要 `xim:glibc` 与
`xim:linux-headers` 两个 sysroot 载荷，而它们只为 Linux 宿主发布。musl
target 自包含，两者都不需要。

Windows 上也**不支持跨架构**（例如 `aarch64-linux-musl`）——canadian-cross
载荷是按宿主架构构建的。**一台 macOS 宿主完全没有面向 Linux 的载荷**，任何
Linux target 从那里都够不到。

这一切不必靠记忆：`mcpp toolchain list` 只列出当前宿主真正能安装的
target，Targets 一栏里没有的，就是这台机器确实服务不了（实现见
`toolchain::host_can_serve`）。

## MSVC(Windows)

一个 MSVC toolset 有两条路径进入构建，由 **spec 的版本轴**决定走哪一条：

| Spec | 来源 | 解析出的编译器 |
|---|---|---|
| `msvc@system`（或裸 `msvc`） | 这台机器自己的 Visual Studio | 这台机器的默认 toolset（顺序见下文） |
| `msvc@<toolset>`（如 `msvc@14.44.35207`） | 已安装的同版本 toolset，没有时为 mcpp 安装的 xlings 载荷（2026.9.24.1+） | 指名的那一个 |
| `xim:msvc@<toolset>` | mcpp 安装的 xlings 载荷（2026.9.24.1+） | 指名的那一个，连同随它安装的 SDK |

它们不是二选一，而是回答不同的问题。`msvc@system` 问的是「用这位开发者已经
有的东西」；`msvc@14.44.35207` 问的是「用恰好这个编译器构建本工程」。pinned
toolset 之间、以及与系统 Visual Studio 之间都可以共存。

> **`@system` 是 MSVC 独有的拼写。** 没有 `gcc@system`，也没有
> `llvm@system`，这是有意为之，不是遗漏：mcpp 建立在用户态 OS xlings 之上，
> 整套设计都在把宿主依赖压到最低——工具链来自 manifest 点名的载荷，于是每台
> 机器都用同一个编译器。Windows 是唯一一处「拒绝使用已经装好的东西」代价大于
> 收益的地方：Visual Studio 常常已经装了，又不总能重新分发。写
> `<family>@system` 给其他任何一个族都会直接报错，并同时给出两种可能的意图。

### `[toolchain] … = "system"` —— 拒绝

**mcpp 只用它自己管理的工具链构建。** 取自 `PATH` 的编译器不受支持，这项配置
会被拒绝，而不是被提示：

```
error: [toolchain] linux = "system" is not supported: mcpp builds only with
       toolchains it manages.
       A compiler taken from PATH cannot be identified or reproduced, so
       `import std` availability, the runtime closure and "the same build on
       another machine" all stop being things mcpp can promise.
       Name one instead — mcpp installs it on first use:

         [toolchain]
         linux = "gcc@16.1.0"

       or set a machine default with `mcpp toolchain default gcc@16.1.0`, and
       see `mcpp toolchain list` for what is available.
```

`msvc@system` 是**唯一的例外**，而且是另一种拼法：它点名的是一个**族**，
mcpp 负责定位并识别其安装——那是唯一一个编译器无法被重新分发的平台。见上一节。

#### 工具链与库答案不同的原因

mcpp 对宿主依赖的规则，并不是各条轴统一的，这个分叉是刻意的：

- **mcpp 自身、以及 mcpp 生态发布的一切，都不依赖任何宿主。** 工具链与载荷
  都经由 xlings 获得——xim 索引或 mcpp-index。这正是构建能跨机器、跨 Linux
  发行版复现的原因。
- **工具链属于这份契约，所以它不是工程可以从宿主拿的东西。** mcpp 承诺的
  每一件事——`import std` 可用、运行期闭包可计算、同一份构建在同事机器上和
  CI 里一致——都是关于一个 mcpp 解析出来、叫得出名字的编译器的陈述。取自
  `PATH` 的编译器让这一切都无法核验，这正是这一项会被拒绝的原因。
- **程序链接哪些库，是程序自己的事。** 一个工程可以链接宿主的库，也可以链接
  自己的 `.so`。mcpp 会说明这样做的代价，并指出受支持的路径——声明该
  provider，让它从 mcpp-index 解析；索引尚未收录时，把包贡献进
  mcpp-index 就是那条路——但只要结果能构建、能运行，mcpp 就不强行拒绝。
  产物属于开发者，由他保证。

而「已证明跑不起来」的构建，在两条轴上都仍然是错误：一个满足不了的运行期
闭包会被拒绝，因为产物根本起不来。见
[二进制分发](12-binary-distribution.md)。

### `{ path = … }` —— 本机已有的工具链（2026.10.1.3+）

一个不是 mcpp 安装的工具链 —— 自己构建的 LLVM、厂商的交叉工具链、手工解包的发行包 ——
由路径命名：

```toml
[toolchain]
default = { path = "/opt/llvm-trunk" }

# 驱动与工具带前缀的交叉工具链，自带 sysroot，并点名一个不在布局位置上的工具：
[toolchain.linux]
path     = "/opt/acme-gcc"
prefix   = "aarch64-none-linux-gnu-"
sysroot  = "/opt/acme-sysroot"
family   = "gcc"                                 # 与驱动核对
launcher = "ccache"                              # 前置于每次编译
tools    = { ar = "/opt/acme-gcc/bin/gcc-ar" }   # cc、cxx、ar、ranlib、nm、objcopy、strip、as、scan-deps
```

或者只对一次构建生效，不改清单：

```bash
MCPP_TOOLCHAIN=path:/opt/llvm-trunk mcpp build
```

**布局。** 驱动在 `<path>/bin`：`clang++`（llvm）或 `g++`（gcc），有 `prefix` 时带上它。
族由其中哪一个存在决定，版本、目标三元组、标准库以及是否支持 `import std` 都由探测该驱动
得到。旁边的工具按 `<prefix><tool>`、`llvm-<tool>`、`<tool>` 查找；`tools` 点名树里没有的
那些。`scan-deps`（2026.12.22.1+）是接受 clang-scan-deps 的命令行、把单元的 P1689 记录写到
标准输出的程序；未写明时是 clang 驱动旁边的 `clang-scan-deps`。载荷可以在自述
（`.mcpp-toolchain.json` 的 `tools`）或内置条目中写出同一张表，项目写明的角色优先于二者。

`tools = { ld = … }` 只对 clang 的树成立：被陈述的链接器以地址交给驱动，写法取目标的链接所
读的形式（[SPEC-006 §3.12](../specs/toolchain-management.md)）。MSVC ABI 上文件名为 `link` 或
`lld` 的链接器会被拒绝：驱动按自己的规则为这两个名字另找程序。gcc 的树陈述 `ld` 会被拒绝：
gcc 按 `-B` 给出的目录里的名字 `ld` 选链接器，叫别的名字的程序无法那样被选中，而一个进了
声明却不参与构建的工具，正是这套机制要防的事。

**树能做什么，取自陈述或探测（2026.12.4.1+）。** 托管载荷的形状是索引的数据；树的形状从树中读取：

| 事实 | 取自 |
|---|---|
| 归档器 | `tools.ar`；否则树中的（`<prefix>ar`、`llvm-ar`、`ar`）；否则 `PATH` 上的同名程序，报告为 `build/archiver-from-host`（降级，`--strict` 下拒绝）；处处都没有时以 `[toolchain-has-no-archiver]` 拒绝 |
| 响应文件 | 向归档器询问一次；把 `@file` 当作成员名的归档器得到展开后的词，超出宿主命令行上限时分批 |
| 链接器（clang） | `tools.ld`；否则树中与链接格式对应的 lld（`ld.lld`、`ld64.lld`、`wasm-ld`、`lld-link`），以地址指名；否则用驱动的默认链接器 |
| 编译器运行库、展开库（clang） | 只在驱动给出该库时写 `--rtlib=compiler-rt` 与 `--unwindlib=libunwind` |
| C++ 模块（clang） | 编译一次两行的模块单元；拒绝它的驱动构建不用模块的单元，声明或导入模块的单元以 `[compiler-without-modules]` 拒绝，并指出文件 |

工程的链接与构建程序的链接用同样的词。mcpp 启动的每条命令都给 clang 驱动
`-no-canonical-prefixes`：由符号链接组成的树，其驱动在启动它的那棵树中找资源目录与程序，
而不在链接所指向的树中（[SPEC-020 §9](../specs/paths.md)）。每个答案按程序的身份保存，`mcpp why toolchain` 列出每一项及其来源；
层报告对树供给的层写 `custom`。一棵树同时有 `clang++` 与 `g++` 而未陈述 `family` 时，说明一次
（`toolchain/tree-holds-two-families`），写出用的是哪一个。

**mcpp 如何驱动它。** 与它自己安装的载荷相同：自己的链接行、自己的 hermetic 检查、自己
对 `import std` 的判定。它不向该目录树写入任何东西 —— 托管载荷里生成的 `clang++.cfg` 是
mcpp 自己的文件，而一棵不属于 mcpp 的树不会得到一份。

**身份。** 驱动、`tools` 点名的每个程序与启动器以路径、大小与修改时间，连同表的其余每个字段
进入构建指纹，因此原地重建工具链会重建它产出的东西；构建还把它们记在产物旁边，于是其中之一
改变后快速路径会让行。没有这棵树的机器会被点名告知——声明在被读取的地方就被拒绝——而不是改用
另一个工具链。

**构建程序。** 没有 `bootstrap` 时，本机构建以同一张表编译它的构建程序：mcpp 为构建程序写出的
工作空间以 `[workspace.toolchain]` 陈述这张表，各路径为绝对路径，构建程序的构建像任何工程读自己
的表一样读它（2026.12.4.1+）。启动器、基底与写明的工具因此对 `build.mcpp` 与对工程的单元同样
生效，其中任何一项改变时构建程序重新编译。需要固定一个词的驱动，由 `tools.cxx` 指向添加该词的
脚本，这个脚本对两类编译同样生效。

这不是上一节的 `system` 编译器。`system` 是「`PATH` 上碰巧有什么」，而这里是工程点名的
一棵树，由 mcpp 识别并记录，与 `msvc@system` 一直以来的形状相同。

### `bootstrap` —— 构建构建程序的工具链（2026.10.1.3+）

```toml
[toolchain]
default   = { path = "/opt/llvm-trunk" }
bootstrap = "llvm@23.1.3"
```

构建程序（`build.mcpp`）、它们的库与宿主工具在执行构建的那台机器上编译并运行。
`bootstrap` 命名做这件事的工具链 —— 当它不应当是构建工程的那一个时，例如一个正在开发的
工具链，它必须能在不妨碍选择它的那个程序运行的前提下失败。不写 `bootstrap` 时行为不变：
原生构建用自己的工具链，交叉构建解析一个宿主的。

`--target` 是本机的架构与系统时，对构建程序而言不是交叉构建：以路径命名、为该目标构建的
工具链编译它们，与不写 `--target` 时相同（2026.12.22.1+）。在 Windows on Arm64 上用 Arm 的
GCC 时写 `--target aarch64-windows-gnu`，命名的正是该 GCC 本来就为之构建的目标。以路径命名、
为另一台机器构建的工具链编译不出在本机运行的程序，拒绝信息会指出 `bootstrap`。

### `{ configure = "build.mcpp" }` —— 由构建程序陈述工具链（2026.10.1.3+）

清单表达不了的工具链 —— 来自多处的部件、厂商 SDK 的环境脚本、看过机器之后才定下的版本
—— 由根构建程序陈述：

```toml
[toolchain]
default = { configure = "build.mcpp" }
```

```cpp
import mcpp;
import mcpp.plugins.toolchain;             // mcpp:plugins，feature plugins-toolchain
namespace tc = mcpp::plugins::toolchain;

int main() {
    if (tc::configure([] {
            auto d = tc::layout(tc::env("ACME_LLVM", "/opt/acme-llvm"));
            tc::use(tc::with_launcher(d, "ccache"));
        }))
        return 0;
    // 普通的构建阶段
}
```

该程序运行两次。它的**工具链阶段**先运行，由 bootstrap 工具链编译，在目标依赖图解析之前；
那里 `mcpp::phase()` 为 `"toolchain"`，而它唯一可以陈述的就是工具链 —— 该阶段中的一条
flag、一个源文件或一个 action 会被拒绝并点名该指令。随后它的**构建阶段**像任何构建程序
一样运行，用它刚陈述的工具链。

键就是 `[toolchain]` 表接受的那些（托管工具链用 `spec`，或 `path`、`prefix`、`sysroot`、
`family`、`launcher`、`tool.<role>`），因此清单能说的与程序能说的是同一套词汇。

### `msvc@system` —— 机器自己的 Visual Studio

mcpp 只负责定位并识别已安装的 Visual Studio / Build Tools，**从不**安装、
升级或卸载它。

```bash
mcpp toolchain default msvc
```

mcpp 按下面的顺序取第一个完整的 toolset（2026.9.24.1+）：

1. **`VCToolsInstallDir`** 指向的 toolset——由开发者命令提示符设置，包括用
   `vcvarsall … -vcvars_ver=<toolset>` 打开的那种；
2. **`VSINSTALLDIR`**（或 `VCINSTALLDIR`）指向的实例的默认 toolset；
3. `PATH` 上第一个 `cl.exe` 所在的 toolset；
4. `vswhere.exe` 报告的、装有 C++ 工具的最新 Visual Studio 实例的默认
   toolset（含 prerelease / Insiders 实例）；
5. 没有 `vswhere.exe` 时，标准的
   `Program Files\Microsoft Visual Studio\<year>\<edition>` 路径。

`vswhere.exe` 在 `%ProgramFiles(x86)%` 下查找，标准路径依次在 `%ProgramFiles%`、
`%ProgramFiles(x86)%` 与 `C:` 下查找（2026.10.10.1+）。

Windows SDK 依次取自：`WindowsSdkDir`（及 `WindowsSdkVersion`）、受管 toolset 旁的 SDK、
SDK 安装器记录的根（`HKLM\SOFTWARE\Microsoft\Windows Kits\Installed Roots` 的
`KitsRoot10`，两种注册表视图），以及 `%ProgramFiles(x86)%`、`%ProgramFiles%`、`C:` 下的
`Windows Kits\10`。因此装在其他盘的 SDK 不需要开发者命令行也能找到（2026.10.10.1+）。

实例的默认 toolset 是它的
`VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt` 所指的那一个。
一个 toolset 具备 `include\`、`lib\x64\`，对 cl.exe 构建还要具备 `cl.exe`，
才算完整。

随后识别涉及的各个版本，并持久化为稳定的 spec `msvc@system`：

```
Detected   msvc 19.44.35211 (VS 2022 BuildTools) (VC tools 14.44.35207)
           cl: C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64\cl.exe
           import std: available (std.ixx)
Default    set to msvc@system (was: llvm@20.1.7)
```

如果机器上没有 Visual Studio，mcpp 会报告这一情况，并给出两条路径：一个
mcpp 可以安装的 pinned toolset，或者 Visual Studio Installer /
`winget install Microsoft.VisualStudio.2022.BuildTools`。

`mcpp toolchain list` 会把检测到的 MSVC 列在单独的 `System:` 分区，
`mcpp self doctor` 在 Windows 上会报告它的状态。manifest 里：

```toml
[toolchain]
windows = "msvc@system"
```

### `msvc@<toolset>` —— mcpp 安装并 pin 的 toolset

```bash
mcpp toolchain list --available msvc     # what can be pinned
mcpp toolchain install msvc 14.44.35207
```

pin 的 toolset 如果这台机器已经装有，就直接使用已安装的那一份（2026.9.24.1+）：
mcpp 在所有 Visual Studio 实例中查找该版本的完整 toolset，只有都没有时才安装
载荷。部分版本（`msvc@14.44`）取匹配的最高版本。环境变量（`VCToolsInstallDir`、
`VSINSTALLDIR`）不参与 pin 的选择；如果某个变量本来会选出别的 toolset，会打印
一行 `note:`。`mcpp toolchain list` 在 `installed toolsets` 下列出这台机器的
toolset。

`xim:msvc@<toolset>` 只要载荷，不看机器上有什么。载荷下载进 mcpp 自己的
store，多个 toolset 可以共存，`mcpp toolchain remove msvc@<toolset>` 卸载其中
一个，manifest 里点名的那个会在首次构建时自动安装。

```toml
[toolchain]
windows = "msvc@14.44.35207"       # an installed 14.44.35207 first, else the payload
# windows = "xim:msvc@14.44.35207" # the payload only
```

所有工具链族都接受 `xim:`；gcc 与 llvm 的工具链总是来自载荷，所以
`xim:gcc@16.1.0` 与 `gcc@16.1.0` 是同一个工具链。它是工具链写法唯一接受的
命名空间：早先的版本会静默剥掉任何 `<ns>:` 前缀，现在其他命名空间被拒绝。

**这里的版本是 toolset 目录名**（`14.44.35207`——即 `VC\Tools\MSVC\` 下的
目录名，也是 `-vcvars_ver` 接受的值），**不是** cl banner 的版本
(`19.44.35211`)，也不是产品年份。机器上不需要预装任何东西：载荷带来编译器、
STL，以及通过它的 `xim:windows-sdk` 依赖带来的 ucrt/um 头文件与导入库。

> **已变更：** `msvc@19.44` 过去的含义是「用系统 MSVC，并校验它的 banner 以
> 19.44 开头」——这一条只有 `mcpp toolchain default` 会检查，构建则静默
> 忽略。现在版本轴在所有地方都指向一个 toolset。写成 `19.x` 会得到一条同时
> 给出两种替代写法的错误——`msvc@system`，或者那台机器实际拥有的 toolset
> 版本。

### 原生 cl.exe 构建

自 0.0.90 起，两种来源在这方面都可用：mcpp 从 VC tools + Windows SDK 合成
INCLUDE/LIB 环境（不经过 `vcvarsall`），把 `std.ixx`/`std.compat.ixx`
staging 成 `.ifc` BMI，用 `/interface /TP /ifcOutput` 编译 `.cppm` 模块
单元，用 `/scanDependencies` 扫描依赖，并通过 response file 调用
`link.exe`/`lib.exe` 完成链接。

**一次编译读取的头文件与编译器的文本，与语言无关** *（2026.11.19.1+）*。每次编译写出 cl.exe 的
`/sourceDependencies` 记录，mcpp 把其中的路径作为该编译的依赖交给 ninja，所以无论安装的 Visual Studio 是哪种语言、
控制台用哪个代码页，修改头文件都会重新编译包含它的单元。cl.exe、link.exe、lib.exe 与 rc.exe 按它们运行
所在控制台的代码页写出文本（没有控制台时为系统的 ANSI 代码页），mcpp 按此读取，所以它们的诊断原样到达终端
与 `result.json`。mcpp 不设置 `VSLANG`：编译器使用用户环境的语言（`VSLANG`，否则为 Visual Studio 的界面语言），
装有英文资源时 `VSLANG=1033` 得到英文诊断。控制台代码页不能表示的字符由 cl.exe 自己写成 `?`；UTF-8 控制台
（`chcp 65001`）保留全部字符。

**GNU 驱动的词** *（2026.12.26.1+）*。包的编译参数按书写原样到达编译器；cl.exe 与 link.exe 忽略它们不认识的词，
并在缺少该词所指的头文件或库的情况下继续。mcpp 对这样的词给出警告（`build/msvc-foreign-word`），指出陈述它的包
与同义的写法：`-l<name>` 是 `[runtime] libraries`，`-L<dir>` 是 `[runtime] link_library_dirs`，二者对每个
链接器成立；`-include <file>` 是 cl.exe 的 `/FI<file>`，只对该编译器陈述：

```toml
[target.'cfg(compiler = "msvc")'.build]
cxxflags = ["/FIcstdlib"]

[target.'cfg(not(compiler = "msvc"))'.build]
cxxflags = ["-include", "cstdlib"]
```

**Windows SDK 跟随来源走**，因为两种来源回答的是不同的问题，SDK 的选定
也必须如此：

| 来源 | SDK 的选定方式 |
|---|---|
| 载荷 toolset | **随该 toolset 一起装进 mcpp store 的** `xim:windows-sdk` 载荷。环境里的 `WindowsSdkDir` / `WindowsSdkVersion` 会被**忽略**，mcpp 会打印一行 `note:` 说明这一点。 |
| 已安装的 toolset（`msvc@system`，或在机器上找到的 `msvc@<toolset>`） | 先看 **`WindowsSdkDir`**（与 `WindowsSdkVersion`），没有声明时再看 `C:\Program Files (x86)\Windows Kits\10`。 |

这种不对称正是要点所在。pin 一个 toolset，是在承诺「两台机器用同一套头文件
编译同一份源码」；一个能被环境悄悄改写的变量，会把这条承诺降格成一种偏好。
反过来，机器自己的 SDK 只能靠查找才能确定，而在那里，一个明确的声明应当压过
一次扫描——与 `VSINSTALLDIR` 压过 `vswhere` 是同一条优先级。

如果一个 pinned toolset 旁边没有 SDK 载荷（比如一次较老的安装），mcpp 会
退回使用机器上的 SDK，而不是直接失败——并且会说出来，因为那次构建已经不可
复现，而除此之外没有任何东西会记录这件事。

一个根目录只有**两半都在**才算一个 SDK——`Include\<v>\ucrt\corecrt.h`
**且** `Lib\<v>\um\<arch>\kernel32.lib`。只有头文件、没有导入库的根目录会被
跳过而不是被选中，于是一个只解包了一半的载荷不会压过机器上完整的 SDK，也就
不会在构建的最后一刻变成 `LNK1104: cannot open file 'kernel32.lib'`。

解析出的 SDK 版本是这次构建**运行时身份**的一部分（`ucrt@10.0.26100.0`），
因而也进入了给构建缓存做 key 的那个指纹：换 SDK 就换缓存键，和换编译器一样。
它是一条**兼容性下限声明**，而不是 Linux 上 `glibc@2.39` 那种载荷绑定——
`ucrtbase.dll` 是 Windows 组件，mcpp 既不分发也不替换它。

**CRT 模型。** 默认是 `/MD`，工具集自己的可再发行组件放在产物旁边（`toolchain-coupled`——完整的模型见下文
[在 MSVC 运行时上](#在-msvc-运行时上)，对 `cl` 与此 ABI 上的 clang++ 同样适用）；下面两者中任意一个都会选中
`/MT`：

```toml
[target.x86_64-windows-msvc]
linkage     = "static"           # the libc axis — TARGET section, or `--static`

[build]
cxx_runtime = "self-contained"   # the C++ runtime axis
```

注意这两个键分别属于哪个段：`linkage` 只认精确三元组，而且**没有
`[build] linkage` 这个键**——写了会得到一条「unsupported key (ignored)」
警告，并且不会切到静态 CRT。（本页在前几节已经明确说过这一点，而这里却给出
了一个错误的写法。）在 MSVC ABI 上，这两者是同一个物理开关——`/MT`
从同一个库里链接 C 与 C++ 运行时——所以两种拼写选中的是同一件事，含义相同。
这是一个**整个工程**级的属性：一个工程只构建一份 `std` 模块，cl 会把
`_MSVC_MT`/`_MSVC_MD` 烘进这份模块，所以一个按角色给出的覆盖
（`cxx_runtime = { tests = … }`）会被拒绝，并给出一条说明，而不是在 ucrt
头文件内部产生一次模块不匹配。

### MSVC ABI 上的 clang：toolset 就是 sysroot

编译器是 clang 时（`windows = "llvm@<version>"`，装有 Visual Studio 的机器上的
默认值），MSVC toolset 是 clang 编译时所针对的东西：它的 STL、CRT，以及随它
而来的 Windows SDK。目标行用 `sysroot` 指定它，写法相同（2026.9.24.1+）：

```toml
[toolchain]
windows = "llvm@23.1.3"

[target.x86_64-windows-msvc]
sysroot = "msvc@14.44.35207"     # or "msvc@system" (the default), or "xim:msvc@14.44.35207"
```

mcpp 按上面的规则解析一次 toolset 与它的 SDK，并在每一次编译、链接和 `std`
模块预编译中以 `-Xmicrosoft-visualc-tools-root`、`-Xmicrosoft-windows-sdk-root`
与 `-Xmicrosoft-windows-sdk-version` 传给 clang；`std.ixx` 也取自同一个 toolset。
构建会打印这次选择：

```
    Resolved sysroot msvc@system → MSVC 14.44.35207 (system: Visual Studio Community 2022) · Windows SDK 10.0.26100.0
```

并记录在 `resolution.json` 里（`msvc_toolset`、`windows_sdk`）。toolset 目录与
SDK 版本都进入构建缓存键，SDK 版本也是这一行的运行时身份（`ucrt@<version>`），
与 cl.exe 行相同。在 cl.exe 行上，指向与编译器不同 toolset 的 `sysroot` 会被
拒绝。

**更早的引擎**（在 Windows runner 上用 2026.9.21.3 实测）对 `msvc@system` 与
`msvc@<toolset>` 拒绝整份清单，报「is not an xpkg reference」。它们接受
`xim:msvc@<toolset>`，但不按它行事：什么都不安装，clang 针对机器上的 toolset
编译，构建输出却把这个值列为 c-abi 层。依赖所写 toolset 的项目应把 mcpp 固定在
2026.9.24.1 或更高，例如写在 `xlings.toml` 的 `[dependencies]` 里。

## SDK 工具链（`emsdk`、`android-ndk`）

五种工具链拼法里，有两种命名的是一个 **SDK** 而不是一个裸编译器：`emsdk`
与 `android-ndk`。它们的编译器*就是* clang——所以它们不是一个独立的编译器
族，mcpp 也不假装它们是——但那份归档自带 sysroot、自带 C 库，并且这两者都
自带一份生成好的 `std` 模块面。本节讲的就是这个差别。

### 默认无需声明

一个 target 行命名了它自己的载荷，而那个 pin 就是默认值。下面两者都不需要
在 `mcpp.toml` 里写一行：

```bash
mcpp build --target wasm32-emscripten     # resolves emsdk@6.0.9
mcpp build --target aarch64-linux-android # resolves android-ndk@30.0.16248370
```

载荷在某个 target 第一次需要它时**按需安装**，和一个 gcc 或 llvm 载荷完全
一样。`mcpp toolchain list` 会在那一行旁边显示这个 pin，而构建会报出是哪份
归档回答的：

```
Resolved emsdk@6.0.9 → wasm32-emscripten → …/xim-x-emsdk/6.0.9/emscripten/em++
Resolved android-ndk@30.0.16248370 → aarch64-linux-android → …/prebuilt/linux-x86_64/bin/clang++
```

### 也可以显式声明

普通的按 target 键照常可用，而点名该行自己的载荷总是被接受：

```toml
[target.aarch64-linux-android]
toolchain = "android-ndk@30.0.16248370"

[target.wasm32-emscripten]
toolchain = "emsdk@6.0.9"
```

用它可以把版本跨机器钉住，或者选用比该行约定更新的载荷。**版本是自由的**——
索引里发布过的都能解析——所以一个工程正是靠这一点走在默认值之前，或者留在
默认值之后。

### 不可覆盖的部分，以及原因

对这两行，那个 pin 是一个**能力**而不是一个约定：它不是 mcpp 在几个都能服务
该 target 的载荷之间的偏好，而是唯一能服务它的东西。所以载荷的**名字**是
固定的，版本是开放的：

```toml
[target.aarch64-linux-android]
toolchain = "llvm@23.1.3"        # refused
```

```
error: target 'aarch64-linux-android' cannot be emitted by 'llvm@23.1.3'.
       An Android target needs bionic, not just an aarch64 or x86_64 back end:
       its headers, its per-API-level stubs and its loader path are inside the
       NDK, and no package adds them to another compiler.
```

这次拒绝与代码生成无关。一个普通 clang 发 aarch64 ELF 完全没问题；它拿不出
来的是**体系**。在声明处就说出来，比解析出 llvm 再在构建深处失败要好——而
后者正是这道闸存在之前会发生的事：先是 `'__config' file not found`，然后是
bionic 自己头文件里的 `Unversioned target triples are not supported!`，两句
都没有点名那个服务不了这一行的工具链。

`wasm32-emscripten` 按同一条规则、用它自己的句子拒绝：除了 Emscripten，没有
东西能发 WebAssembly。

### 属于工程的那一半

工具链属于 SDK；**部署下限**属于工程，它按平台各自拥有自己的键——见
[04 —— mcpp.toml](04-mcpp-toml.md) §2.7.3：

```toml
[target.aarch64-linux-android]
min_api_level = 24               # Android
```

```toml
[package]
macos_deployment_target = "14.0" # Apple
```

一个 NDK 服务一段 API level 的区间，所以这个级别是工程自己的决定，点名
`android-ndk@<version>` 并不会钉住其中任何一个。不写这个键时，mcpp 读 NDK
自己在 `meta/platforms.json` 里声明的下限。

### emsdk 的依赖扫描与归档器

emsdk 把 `em++` 放在 `emscripten/`，LLVM 的程序放在 `bin/`，扫描程序与归档器都不在前端旁边。
它的内置条目按角色写明二者（2026.12.22.1+）：`scan-deps` 是 `emscripten/emscan-deps`（emsdk 4.0.3
起），即接受 em++ 命令行的 clang-scan-deps；`ar` 与 `ranlib` 是载荷的 `bin/llvm-ar` 与
`bin/llvm-ranlib`。于是 `wasm32-emscripten` 行与其余 clang 行一样逐单元扫描，导入写在预处理条件
里的单元由扫描读出；静态库由载荷的归档器归档。没有该程序的载荷照旧构建，不走扫描边，这类单元被
拒绝，消息写出角色指向的路径与 `[build] scan_overrides`。`MCPP_NINJA_DYNDEP=0` 使每一行都不走扫描边。

### 产物的运行方式

模拟器和真机都不属于工具链这根轴。wasm 模块需要的是解释器而不是模拟器，由
载荷说出它是谁：`xim:emsdk` 在自身旁边写出 `.mcpp-toolchain.json`，其中的
`runner` 键就是它所依赖的 `xim:node` 载荷里的 `node`。项目与依赖都没有声明
runner 时，`mcpp run` 与 `mcpp test` 使用这个程序，因此不涉及 PATH 上的
`node`。载荷的 runner 是一个程序，产物路径追加在其后；它或者是载荷内的相对
路径，或者是持有该载荷的包存储之内的绝对路径，存储之外的路径一律忽略。在
配方写出这个键之前安装的载荷没有描述文件，其产物仍按自身的
`#!/usr/bin/env node` 这一行运行，和之前一样。要让这样的载荷获得描述文件，
先刷新索引再重装：`mcpp index update`，然后 `mcpp toolchain remove <spec>`
与 `mcpp toolchain install <spec>`。仅仅重装会再次按同一份配方安装，因为
索引只在解析未命中时刷新，而不因配方变化而刷新；这一点在 2026.9.12.2 的
沙箱验证中实测过。在此之前，失败信息来自解释器自身
(`/usr/bin/env: 'node': No such file or directory`)。`mcpp run` 与
`mcpp test` 在直接执行产物之前会读取它的 `#!` 行；这一行指名的程序不存在时
(产物所得 PATH 的任何目录中都没有 `node`)，一条 note 会指出这个程序，并以一行
`help:` 给出上述三步，其中写出本次构建所用工具链的 spec。

对于产物在别处运行的 target，`runner` 键是一个 argv 前缀，而那个会话属于
一个**包**，不属于引擎：

```toml
[target.x86_64-linux-android]
runner = ["adb-run"]             # a program from xim:android-platform-tools

[target.aarch64-ios-sim]
runner = ["simctl-run"]          # a program from xim:apple-simulator-tools
```

runner 是一个 argv 前缀，而一次**会话**不是。在一台 iOS 模拟器上运行一个
程序意味着：挑一台设备、若未启动则启动它、等待启动完成、spawn，并把程序自己
的退出状态返回回来。清单里的一行没有开始也没有结束，这正是那部分工作住在
一个包里的原因。

## Apple 的 SDK 是被定位的，不是被安装的

三条 iOS 行——`aarch64-ios`、`aarch64-ios-sim` 与 `x86_64-ios-sim`——是一个
平台可以取的另一种形状，值得与上面两个 SDK 工具链放在一起读，因为它们回答的
是同一个问题，只是答法不同。

**编译器是我们的；只有 SDK 是 Apple 的。** 任何足够新的 clang 都能为一个
iOS 部署目标产出 arm64 Mach-O，所以这三行钉的是 `llvm@23.1.3`——那个普通
载荷，和 `aarch64-macos` 用的是同一个。无法打包的是 iPhoneOS 与
iPhoneSimulator 的 SDK：它在 Xcode 里，而且不可再分发。所以 mcpp **定位**
它，通过 `xcrun --sdk <name> --show-sdk-path`，与它一直以来定位 macOS SDK
的方式完全相同。

这也是这三行在目标表中不带 `sysroot` 列条目的原因:那一列命名的是一个包,而一个被定位的
目录不是包。工程改以该行的 `sysroot` 键点名 SDK:`iphonesimulator@system`(缺省)、
`iphonesimulator@<版本>` 或 `{ path = "…" }`;`SDKROOT` 在所有宿主上读取,因此开发者在 Linux
上用自己的 Xcode.xip(例如借助 xtool)生成的 SDK,与 Xcode 中的 SDK 以同样方式被定位。mcpp 只定位,
从不分发。SDK 自己的 `libSystem.tbd` 说明它带哪些架构,缺少某行切片时,构建被拒绝并点名该切片。

```bash
mcpp build --target aarch64-ios        # resolves llvm@23.1.3 + the iPhoneOS SDK
mcpp build --target aarch64-ios-sim    # resolves llvm@23.1.3 + the Simulator SDK
```

## 目标基座:`sysroot`(2026.10.24.1+)

sysroot 不是层。它是目标侧下层([docs/22](22-target-side.md))的**预制供给者**:
一个按目标驱动约定组织的目录,供给 `c-abi`,通常还有 `kernel-abi`,可能还有 `c++-abi`、
`compiler-runtime` 与平台库。mcpp 称之为**目标基座**,清单键名仍为 `sysroot`。一个陈述只解析
一次,所有读者使用同一个结果:编译行与链接行、依赖扫描、`std` 模块、产物的 loader 与运行路径、
闭包校验、指纹、报告、`mcpp pack` 与运行器。

### 写法

```toml
[target.x86_64-linux-gnu]
sysroot = "xim:glibc@2.39"                    # 生态包(团队私有索引的包亦可)
sysroot = "glibc@system"                      # 本机自己的根
sysroot = { path = "third_party/sysroot" }    # 一个目录,相对于写它的文件
sysroot = { path = "/opt/exotic", provides = ["mcpp:c-abi=glibc"] }
sysroot = ""                                  # 不用预制 C 库

[target.aarch64-ios-sim]
sysroot = "iphonesimulator@18.5"              # 一个被定位的、指定版本的 SDK
```

定位器的族名取业界词汇:`glibc`、`musl`、`msvc`,以及 xcrun 的 SDK 名 `macosx`、
`iphoneos`、`iphonesimulator`。族名必须与目标行一致(`-gnu` 行上写 `musl@system` 会被拒绝,
拒绝信息列出该行接受的写法)。不带命名空间的 `glibc@<版本>` 即生态包 `xim:glibc@<版本>`。
`{ path = "/" }` 与 `<C 库>@system` 是同一个陈述。表只有 `path` 与 `provides` 两个键。各目标行
接受的写法见 [SPEC-006 附录 A](../specs/toolchain-management.md)。

### 陈述的优先级

按四档取第一个:

| 档 | 位置 |
|---|---|
| 覆盖 | `--sysroot`;`MCPP_TARGET_<三元组>_SYSROOT`;`MCPP_SYSROOT`(`none` 即 `""`,空值视为未设置) |
| 工程 | `mcpp.toml` 的 `[target.<三元组>].sysroot`;其次 `[toolchain] { path, sysroot }`,或陈述了 `sysroot` 的工具链阶段 |
| 机器默认 | `~/.mcpp/config.toml` 的 `[target.<三元组>].sysroot`,其次系统级 `config.toml` |
| 引擎默认 | 目标行自己的那一列,或生态的缺省基座 |

团队把基座写在 `mcpp.toml` 里。工程点名的 sysroot 由工程负责提供;它缺失时,错误信息说明这一点,
并列出让它存在的三种办法:作为包发布到团队索引、以该相对路径放在仓库中、约定一个团队共用的路径。
个别机器需要另一份时,设置 `MCPP_TARGET_<三元组>_SYSROOT`,或写在本机的 `config.toml` 中。
构建程序与宿主工具在宿主自己的基座上构建,从不读取目标的基座。

### 测量

C 运行时的位置问驱动(`-print-file-name=crt1.o`),C 库的实现与版本问预处理器(`__GLIBC__`、
`__BIONIC__`、`__PICOLIBC__`、`_NEWLIB_VERSION`、`__EMSCRIPTEN__`;musl 由其 loader 识别)。
mcpp 持有的唯一布局规则是 Debian multiarch:不支持 multiarch 的 gcc 在 `/usr/lib/<元组>` 中找不到
`crt1.o`,此时 mcpp 只为该驱动补上该元组的目录。`provides` 用于核对测量,或在无法测量时代替测量;
两者都没有的目录是库前缀,会被拒绝。

构建所用 C++ 标准库的运行库有下限。llvm 20 至 23 的 libc++ 需要 `GLIBC_2.34`,gcc 16 的 `libstdc++.so.6` 需要 `GLIBC_2.38`,因此 glibc 2.31 的基座
在编译开始之前即被拒绝:

```
error: [target.x86_64-linux-gnu].sysroot (mcpp.toml:7): gcc 16.1.0's runtime requires glibc >= 2.38
       (libstdc++.so.6: GLIBC_2.38), and this sysroot provides glibc 2.31.
```

### 产物的运行时

本机目标的动态产物**绑定**其基座:PT_INTERP 是基座的 loader,RUNPATH 指向基座的 C 库目录,
程序运行在它编译时所用的 C 库上。`glibc@system` 经宿主的标准 loader 绑定,不写 RUNPATH。
交叉目标以及 Apple 与 MSVC 行把基座视为**下限**。基座的身份(陈述、根目录、测量所依据文件的
大小与修改时间)进入指纹,因此原地改写的 sysroot 会触发重建。对这样的构建,`mcpp pack` 报告程序及随包库所需的
最高 glibc 版本,并写入 `HOST-REQUIREMENTS`。

```
       Using sysroot glibc 2.31 ← third_party/sysroot  [custom · mcpp.toml:12]
```

`mcpp why sysroot` 打印完整的解析结果;`resolution.json` 以 `base` 记录。mcpp 从不写入一个
不是它创建的 sysroot。

### `*-openkal` 行的基座（2026.12.26.1+）

ok 镜像由 `ld.lld` 直接链接，没有认得 sysroot 的驱动。这些行的基座是一个包，mcpp 把它作为依赖图的
一个包读取：它的头文件、`[c-abi]` 表与 `std` 模块的含义与层的任何其他供给者相同
（[22](22-target-side.md)）。它由平台指名，没有其他陈述时，构建的各层取自它：

| 陈述 | C 库、C++ 运行时与编译器运行时的来源 |
|---|---|
| 不写 | 平台所指名的基座包，已经构建好 |
| `sysroot = "source"` | 平台自己为三个层指名的包，由本次构建编译 |
| 某个依赖或 `[target.'cfg(os = "openkal")'.layers]` 供给其中一层 | 该供给者；其余各层取自平台的包 |

```toml
[target.'cfg(os = "openkal")']
sysroot = "source"
```

基座是一个库，因此整体取用或不取用：平台的基座让位于其中一层的另一个供给者；工程自己指名基座、又有另一个
供给者时，构建被拒绝（reason `target-base`）。两种来源的头文件与约定相同，以其中一种制作的归档可以在另一种之上链接。
`sysroot` 在每一行上都可以写在 `cfg(...)` 选择器下 *（2026.12.26.1+）*；以三元组写出的表优先于它。

## 每个工具的来源（2026.10.1.3+）

一次构建用到一个工具链、它的插件声明的载荷，以及那些插件运行的工具。每一项都有一个来源，
而全部来源都是生态缺省的构建，输出与没有本机制时逐字相同。

| 类 | 含义 |
|---|---|
| `managed` | 生态缺省：什么都没写 |
| `pinned` | 清单或机器默认选定了版本的托管载荷或工具链 |
| `custom` | 写在 `mcpp.toml`、环境变量或 `config.toml` 里的路径 |
| `program` | 由构建程序决定 |
| `host` | 在 `PATH` 上找到，版本无人陈述 |

除前两类之外，每一项各占一行，写出它是什么、从哪里来、以及陈述它的那一处：

```
   Resolving toolchain
   Bootstrap llvm@23.1.3 → @mcpp/registry/data/xpkgs/xim-x-llvm/23.1.3/bin/clang++
       Using toolchain clang 23.0.0git ← /opt/acme-llvm   [program · build.mcpp:9]
      Target x86_64-unknown-linux-gnu
       Using xim:cmake ← /usr/bin/cmake                   [custom · mcpp.toml:22]
   Compiling app v0.1.0 (.)
    Finished dev [unoptimized + debuginfo] in 2.51s · custom: xim:cmake; program: toolchain
```

标签承载全部陈述，因此没有颜色时这一行读起来一样。插件从一个被覆盖的载荷取得的工具，与
那条覆盖是同一次陈述，只报告一次。

`mcpp why sources` 列出每一个来源以及为它查过什么；`mcpp why tool <name>` 与
`mcpp why payload <ns:name>` 收窄到其中一个。`--format json` 以 `mcpp.why.sources` 回答
同一件事，每次构建也把该记录写入
`target/.build/<key>/resolution.json`。

### `--managed-only` —— 拒绝生态之外的来源

```bash
mcpp build --managed-only          # 或 MCPP_MANAGED_ONLY=1
```

工具链、载荷或插件工具来自别处的构建会被拒绝，并逐条点名它是在哪里被陈述的。这是一次
发布构建或一次可复现性审计所要的；在它之下快速路径会让行，因为来源由它跳过的那次解析
决定。

## mcpp 保留的宿主面，以及每一项的理由

这个引擎围绕的那条规矩是：**一次构建可复现，当且仅当造出它的工具来自下一台
机器也能取得的地方。** 因此每一个参与构建的工具都来自依赖图或 xlings，而
下表是**不**来自那里的全部——每一条都带着它不属于生态的理由。

| 项 | 到达方式 | 不在生态里的理由 |
|---|---|---|
| **机器上的 xlings** | 仅当一个 home 的提供者是它时（`[xlings] provider = "xlings"`，在 home 初始化时决定一次；[25](25-home-indices-and-store.md) §5）。否则 registry 由 mcpp 链入的 libxlings 写，没有 xlings 程序参与 *（2026.12.20.1 起）*。 | 用户自己的 xlings home 被复用，而不是再建一份。这个决定被记录，程序在每次运行时按 mcpp 的需求表核对。 |
| **一个 Apple SDK** | 经 `xcrun` 定位，从不安装 | 不可再分发。没有东西可以打包，而拒绝会在解析任何载荷之前就点名它。 |
| **iOS 模拟器运行时** | `simctl`，经由 `xim:apple-simulator-tools` | 同上。 |
| **一个汇编器（`nasm`）** | 先取被钉住的 `xim:nasm`；只有那条路服务不了时才取宿主的，且**在构建报告里点名**用到的是哪一个 | 一台离线、但本来就装了可用汇编器的机器仍然能构建。它此前是反过来的——见下文。 |
| **PATH 上的 C++ 编译器（`$CXX`，否则 `g++`）** | 只有 `mcpp self env` | 那个命令的职责就是报告宿主的状况。`mcpp self doctor` 报告的是当前目录下构建解析出的工具链（2026.10.17.1）。构建这条路上，在每一个到得了这个探针的分支上都从解析出的载荷设定编译器，载荷解析不了时**拒绝**，而不是落到 PATH。 |
| **一个命令解释器（`/bin/sh`，Windows 上是 `cmd.exe`）** | `[hooks]` 走 `run_shell_deadline`，xlings CLI 走 `run_streaming_bounded`，还有 POSIX 上分离式的代码生成命令（Windows 上它与 ninja 的规则一样直接交给 CreateProcess，2026.12.20.1 起） | 一条 hook 是**用户自己**用 shell 语法写下的那一行。自带一个 shell 会改变那一行被解读所用的语言，所以这里依赖的不是一个能打包的工具，而是宿主对那一行含义的约定。 |
| **MSVC 工具集与 Windows SDK** | 用户点名的 `msvc@system`；在机器上找到的 pin 版本 `msvc@<toolset>`；或者一个受管工具集旁边没有 SDK 载荷时 | 不可再分发，与 Apple SDK 同一类。受管工具集**绑定**自己的 SDK，即使 `WindowsSdkDir` 被设置也不理会——一个环境能覆盖的 pin 就不是 pin；回落到机器自己那份能用，但不可复现，因此会带一句说明（`SdkChoice::note`，调用方必须把它呈现出来）。 |

这张表意在穷举，而它是**推导出来的**，不是靠记忆写出来的。四次扫描 `src/`
与 `modules/` 就能重新得到它。每一处按 PATH 的查找（`invocation::which`）——
或对应上面的一行，或是 `[build] allow_host_tools` 准许的工具（ninja、patchelf），
或是用户以名字写出的程序（本地工具链、程序来源、运行器）：`toolchain/probe` 取
`$CXX`，`provider/decision` 取 xlings，`xlings/xlings` 取汇编器。每一个
以 `/usr`、`/bin`、`/opt`、`/etc` 为根的字符串字面量。每一处 `cmd.exe` 与
`COMSPEC` 的使用。以及每一个读取宿主工具链所设变量的
`getenv`——`CXX`、`SDKROOT`、`WindowsSdkDir`、`WindowsSdkVersion`、
`VSINSTALLDIR`、`MACOSX_DEPLOYMENT_TARGET`（其余 `getenv` 读的是 mcpp 自己
的 `MCPP_*` 旋钮与 `HOME`，不指向任何宿主工具）。这张表的第一版只做了第一次
扫描，因此缺了最后两行；把扫描方式写在这里，是为了让下一个读者去核这张表，
而不是去信它。

其中两条扫描结果值得点名，因为它们指向相反的方向。`mcpp.toolchain.registry`
会**拒绝**一个 `frontend` 写着 `/usr/bin/g++` 或者用 `../` 爬出去的载荷
描述符——而且是按**字符串**校验，不经 `std::filesystem::path`，因为
`path("/usr/bin/g++").is_absolute()` 在 Windows 上为假，那道闸恰恰在那台
宿主上没有看到问题（2026-09-11 实测）。而 `src/runtime/elf` 里写下
`/usr/lib` 与 `/usr/lib64`，只是为了**建模**运行期加载器将要搜索的地方，
mcpp 不从那里读任何东西。

其余的一切都来自依赖图或 xlings，包括最常被误认为是宿主的那几个：编译器与
链接器（一个载荷）、C 库与 C++ 运行时（几个包）、ninja（mcpp 链接的库；构建程序得知的
`ninja` 程序是一个载荷）、`patchelf`（xlings），以及 `ar` / `strip` / `objcopy`（从解析出的工具链自己的
目录派生，**从来不是一个裸名**——`mcpp.toolchain.registry::binutils_tool`
要么返回一个存在的绝对路径，要么什么都不返回）。

**汇编器是唯一指错了方向的一个，值得记录下来，而不是悄悄掉个头
(2026.9.20.1)。** `find_usable_nasm` 此前先问 PATH，再看沙箱。装了汇编器的
机器用它自己的那一份，没装的机器则下载被钉住的那一份。三台机器可能从同一棵
源码树产出三份不同的目标文件，而两次构建都没有一行说出它用的是哪一个
汇编器。现在这个顺序反过来了；当服务这次构建的是宿主那一份时，构建会说出来：

```
warning: the assembler for this build is the host's ('/usr/bin/nasm'), not the one this engine pins
  impact: two machines can assemble the same source with different assemblers, and the build records only this line
  help: run `xlings install nasm` so the pinned copy is used
```

**一个宿主工具到达构建，本身不是缺陷；一个宿主工具静默地到达构建才是。** 这
正是上面是一张表而不是一条禁令的原因：每一条都到得了，每一条都有自己的理由，
而且每一条都会在被用到的地方说出来。

### 系统头文件：不取自宿主（2026.10.8.1+）

使用受管 C 库的构建不搜索宿主的任何系统头文件目录。受管 glibc 与
`linux-headers` 提供完整的系统头文件，两类编译器各自对宿主副本关闭：

- **clang** 在原生 Linux 行上携带 `-nostdlibinc`。驱动保留自身的资源头文件，
  不再回退到 `/usr/include`，绕过驱动配置文件时同样如此。直接调用的
  `clang++` 从 mcpp 安装后重新生成的配置文件中读到同一参数。
- **GCC** 以 `--sysroot=<xlings subos>` 编译，搜索止于该 subos 的
  `usr/include`。没有可用 subos 时，GCC 退回载荷布局，并获得
  `-isysroot <C 库载荷>`，以替换编译器构建时记录的 sysroot：该路径属于构建
  编译器的机器，否则在恰好存在它的机器上会被搜索。

因此只存在于宿主的头文件不会被找到。需要它的项目在自己的清单中写出该目录，
对宿主的依赖由此可见：

```toml
[build]
cflags   = ["-idirafter", "/usr/include"]
cxxflags = ["-idirafter", "/usr/include"]
```

`-idirafter` 把该目录排在受管头文件之后，构建所链接的 C 库仍由自身提供声明。
`allow_host_libs` 不改变头文件搜索，它只涉及链接可以从宿主解析的库。

### 这条路新增的宿主面，具名且有界

四项，都只在 macOS 上，都落在「一个只存在于它自己那个操作系统上的专有运行时」
这一类里；后两项只服务真机行：

| 项 | 经由 | 被允许的依据 |
|---|---|---|
| iPhoneOS / iPhoneSimulator SDK | `xcrun` | 不可再分发；没有东西可以打包 |
| 模拟器运行时 | `simctl`，经由 `xim:apple-simulator-tools` | 同上 |
| 签名（真机行） | `codesign`，经由插件 `dist-apple` | 同上：Apple 的工具，开发者身份在钥匙串里 |
| 设备 | `devicectl`，经由 `xim:apple-device-tools`（`devicectl-run`） | 同上；属于 Xcode |

其余一切都来自生态：编译器、C++ 运行时、链接器与打包。这几项都不是通过一次
兜底到达的——每一项都是被有意请求的，而它的缺失会是一次点名它的拒绝：

```
error: target aarch64-ios needs the iphoneos SDK, which this machine does not provide.
       It is not redistributable, so mcpp LOCATES it rather than installing it:
       `xcrun --sdk iphoneos --show-sdk-path` must answer, which needs Xcode on
       macOS (not the Command Line Tools alone -- those ship the macOS SDK only).
       Check `xcode-select -p`, and note that the compiler is not what is
       missing: these rows pin `xim:llvm`, which every other Apple row also uses.
```

这次拒绝发生在**任何载荷被解析之前**。一个 Apple SDK 不是依赖能供给的东西，
所以没有任何后续步骤能学到会改变这个答案的信息——而一台没有 Xcode 的机器，
不应该先下载一个编译器，然后才被告知缺的不是编译器。

### 这些行上的 C++ 运行时与编译器运行时是包

这份载荷的静态 libc++ 是一个 macOS 目标文件，ld64 拒绝把它链进一次 iOS
链接；载荷的资源目录里只有 `libclang_rt.osx.a`，没有 `ios` 或 `iossim` 的
归档。因此这两层都来自依赖图，与裸机行上的 C 库和 builtins 是同一做法：

```toml
[target.'cfg(os = "ios")'.dependencies]
llvm.libcxx               = "22.1.8.2"   # libc++ and libc++abi as source, with the std module
llvm.compiler-rt-builtins = "22.1.8.5"   # __isPlatformVersionAtLeast and the generic routines
```

一个 framework 声明这两行一次，每个应用都继承它们。报告把两层都记为图里的，
链接行带 `-nostdlib++`，产物的加载命令里不含 `libc++.1.dylib`：一个翻译单元
编译所依据的头文件、它导入的模块，与最终链接的目标文件，按构造是同一个发布
版本。

不声明第一行时，运行时就是 SDK 的 libc++。不导入 `std` 的程序因此也会取
SDK 的头文件（`-nostdinc++ -isystem <sdk>/usr/include/c++/v1`）并链接
`-lc++`。导入 `std` 的程序仍然用载荷的模块与头文件，配 SDK 的 dylib，和此
版本之前每一次 iOS 构建的做法相同；这是 libc++ 的两个不同发布版本，prepare
会报告一次这个搭配并点名上面两行，因为它只能在较新头文件里的内联路径没有
引用旧 dylib 缺失的导出时才能链接成功。不声明第二行时，prepare 会报告一次
「载荷没有这个平台的编译器运行时」；从未触及可用性检查的程序仍照常链接。

### 部署目标

`[build] ios_deployment_target` 与 `macos_deployment_target` 并列，而两者
分成两个键只有一个理由：`"14.0"` 是一个 macOS 版本号，对一个 iOS SDK 毫无
意义。任何一个给定的 target 上，两者只有一个能成立，所以它们共用构建指纹里
的同一个槽位。

```toml
[build]
ios_deployment_target = "18.0"
```

它由**有效三元组**承载，别处都不承载：

```
Target aarch64-ios     → arm64-apple-ios18.0
Target aarch64-ios-sim → arm64-apple-ios18.0-simulator
```

这是 Apple 自己的拼法。不会发出 `-miphoneos-version-min` 标志：三元组已经
完全决定了平台与最低版本，一个标志只会成为第二个回答三元组已经回答过的问题
的地方。不写这个键是合法的，含义是取定位到的 SDK 自身的版本：mcpp 用
`xcrun --sdk <name> --show-sdk-version` 读出它，并写进同一个槽位。clang 对
一个不带版本的 iOS 三元组给出的默认值，比机器上任何 SDK 都旧（它拒绝了
libc++abi 用到的线程局部存储；在 Xcode 16.4 上实测过），所以三元组在驱动
看到它之前就已经带上了版本。Android 的差别在另一个方向：bionic 会直接拒绝
一个不带版本的三元组。

### 模拟器的形状与它的边界

模拟器是两行，而不是设备行上的一个标志。一次模拟器构建有它自己的 SDK，产出
的对象命名它自己的平台（`LC_BUILD_VERSION` 报告 `IOSSIMULATOR` 而不是
`IOS`），并取一个不同的部署目标段。两个架构都存在，是因为模拟器跑的是
**宿主**的架构：一台 Apple 芯片的机器需要 `aarch64-ios-sim`，一台 Intel 的
需要 `x86_64-ios-sim`。

设备行的 `runner` 保持未设置。没有开发者自己拥有的签名，一个产物无法在一台
iOS 设备上运行，而那不是一个构建工具能供给的东西。

## 标准库模块：`std` 与 `std.compat`

工具链的标准库附带模块源码时，它提供 `import std`；附带第二份源码时，它还提供
`import std.compat`。两者从同一个目录读取，并成对提供（2026.10.5.2+）：

| 标准库 | `std` | `std.compat` |
|---|---|---|
| libstdc++（GCC 15 及之后） | `bits/std.cc` | `bits/std.compat.cc`（2026.10.5.2+） |
| libc++ | `std.cppm` | `std.compat.cppm` |
| MSVC STL（cl.exe，以及 MSVC ABI 上的 llvm 行） | `modules/std.ixx` | `modules/std.compat.ixx`（llvm 行 2026.10.5.1+） |
| 包（`[package] std-module`） | 它的 `std-module` | 它的 `std-compat-module`，或没有 |

每个模块按配置在全局缓存中编译一次；`std.compat` 只在构建中有单元 import 它时编译
（2026.10.5.2+）。从不提供 `std.compat` 的标准库 import 它的构建，会在任何编译之前
被拒绝，并点名该标准库。

mcpp 向 clang 驱动询问 `std` 模块源码的位置：先问模块清单
（`-print-library-module-manifest-path`），再问 `libc++.a` 所在的目录，最后看驱动旁的
`share/libc++/v1/`。构建以模块预编译所带的词提问（它的 `--target`、基底、`-stdlib=libc++`），
只采用落在工具链的树（以路径点名的工具链所指的目录，或驱动所在 `bin/` 的上一级及驱动解析到的
目录）或目标基底之内的答案；`[build] allow_host_libs = true` 时任何答案都被采用，宿主的编译器
（既非托管、也非以路径点名）不受此限。落在其外的答案不被采用，转问下一个问题；没有答案被采用时，
`import std` 被拒绝，并列出每个未被采用的答案（2026.12.4.1+）。

GCC 的 `std` 模块源码先在驱动上一级的 `include/c++/<version>/` 下查找，驱动名为
`<triple>-g++` 时再在 `<triple>/include/c++/` 下查找；两处都没有时，向驱动询问 libstdc++
的模块清单（`-print-file-name=libstdc++.modules.json`，GCC 15 及之后），由其 `source-path`
给出该文件（2026.12.20.1+）。头文件位于 `lib/gcc/<triple>/<version>/include/c++/` 的工具链
由清单回答，Arm 为 `aarch64-windows-gnu` 提供的 GCC 即是如此。

## 项目级版本锁定

若工程需要锁定某个特定版本，而不依赖全局默认值，可在工程自己的 `mcpp.toml`
中声明：

```toml
[toolchain]
default = "gcc@16.1.0"
linux   = "gcc@16.1.0"
macos   = "llvm@23.1.3"
```

工程级声明优先于全局默认配置。

## Target 与交叉构建

```bash
mcpp build --target x86_64-linux-musl        # fully static ELF
mcpp build --target aarch64-linux-musl       # cross-arch (aarch64 on x86_64)
mcpp build --target x86_64-windows-gnu       # Windows PE from Linux
```

`--target` 会对照已知的 target 词汇表做校验（README 的平台表与之同源）：
拼错是**硬错误并附带建议**(`did you mean 'x86_64-linux-musl'?`)——绝不会
静默退回到宿主构建。词汇表之外的自定义三元组，在 `mcpp.toml` 中显式声明
`[target.<triple>]` 段即可放行。

每个已知 target 自带一个约定：被钉住的工具链（按需自动安装）与默认
linkage（`*-linux-musl` 与 `x86_64-windows-gnu` 默认静态）。一个显式的
`[target.<triple>]` 段可以同时覆盖两者：

```toml
[target.x86_64-linux-musl]
toolchain = "gcc@16.1.0"
linkage   = "static"
```

### 约定可以被推翻，能力不行

**有宿主**的那一行，它的 pin 回答的是「哪个载荷供给这个 target 的 C
库」，所以一个自己供给 C 库的工程可以写任何编译器——整个 openkal 生态就建立
在这道口子上。它不能做的是写一个不同的编译器、却什么都不供给：

```
$ mcpp build --target x86_64-linux-musl        # [toolchain] default = "llvm@…"
error: target 'x86_64-linux-musl' takes its C library from the 'gcc@16.1.0'
       payload, and 'llvm@23.1.3' has none here.
```

有两类行回答的是另一个问题，它们的 pin 根本不可能被推翻：

| 行 | 原因 |
|---|---|
| 所有 `*-none-elf` | 不存在按宿主分的交叉载荷；clang 与 lld 按构造就是交叉编译器，gcc 不是 |
| `x86_64-windows-musl` | 没有任何 gcc 载荷能发出 PE + musl C 库的组合——mingw 载荷发出的是 PE + MinGW CRT，那是隔壁 `-gnu` 那一行 |

```
$ mcpp build --target riscv64-none-elf         # [toolchain] default = "gcc@…"
error: target 'riscv64-none-elf' cannot be emitted by 'gcc@16.1.0'.
```

**两处拒绝都发生在做出决定的地方**，而不是留给编译器。在 2026.8.26.1
之前，前者会跑完整个构建，然后死在链接上，报 `crtbeginT.o (bare name)`；
后者则给出 `g++: error: unrecognized argument in option '-mabi=lp64d'`——
一条关于选项的消息，而决定在一百行之前就已经做出。

给这些结果分类的程序，读的是 `mcpp why toolchain --format json` 里的
`data.reason`(`convention-unreplaced` / `capability-pin`)，而不是那句话
本身——见[第 50 章](50-machine-output.md)。

一个工程还可以声明自己的*默认* build target——「本工程发布全静态产物」这
类语义就该放在这里（全静态是产物的属性，不是编译器族的属性）：

```toml
[build]
target = "x86_64-linux-musl"                 # ≙ cargo's build.target
```

配合 `mcpp pack --mode static`，即可产出一个全静态的发布包；完整示例参见
[`examples/03-pack-static`](../../examples/03-pack-static/)。

## 卸载

```bash
mcpp toolchain remove gcc@16.1.0
```

## 重置沙盒

```bash
rm -rf ~/.mcpp                              # remove the entire sandbox
mcpp build                                  # the next build triggers first-run installation again
```

## 环境变量

mcpp 的运行行为可以通过下列环境变量调整：

| 变量 | 用途 |
|---|---|
| `MCPP_HOME` | 覆盖沙盒位置（默认 `~/.mcpp/`）；绝对路径优先级最高 |
| `MCPP_NO_AUTO_INSTALL=1` | 禁用工具链自动安装，适用于 CI 与离线环境 |
| `MCPP_OFFLINE=1` | 完全不访问网络，等价于全局 `--offline` |
| `MCPP_NO_COLOR=1` / `NO_COLOR=1` | 禁用彩色输出 |
| `MCPP_LOG_LEVEL=debug\|info\|warn\|error\|off` | 日志级别 |
| `MCPP_TOOLCHAIN=path:<目录>` | 本次构建使用该目录中的工具链 |
| `MCPP_XLINGS_OVERRIDE_<NS>_<NAME>` | 该载荷从哪里来（`path:<名字>` 在 PATH 上查找） |
| `MCPP_MANAGED_ONLY=1` | 拒绝来源不是生态缺省的构建 |

未显式设置 `MCPP_HOME` 时，mcpp 会基于二进制所在目录的上一级路径自动定位
沙盒（一份 release tarball 解压到 `~/.mcpp/` 之后，`~/.mcpp/` 就是 home），
所以 release 版本不需要任何环境变量配置即可运行。

## ABI 能力强制

一个依赖可以声明 `abi:<name>` 能力（例如 `compat.glfw` 声明
`abi:glibc`）。当解析出的工具链的 ABI 不满足某个依赖的 abi 要求时，构建会
**尽早失败**并给出修复建议（例如一个 musl-static 工具链遇到一个
abi：glibc 依赖），取代更深层的链接或头文件报错。查看方式：
`mcpp why toolchain`。

## 已知工具链风险：模块接口中的运算符模板（Clang 20+）

一个导出**替换性运算符模板**的模块，在 Clang 20 或 22 下会毒化所有导入者
中该运算符的名字查找：任何 `import` 了这个模块、并用到该运算符的翻译
单元——**无论作用在什么类型上**——都会让前端崩溃（SIGSEGV）。GCC 16 与
Clang 18 不受影响，所以这是 Clang 18 到 20 之间的一处回归。

它正好打在 module-package 这个模式上。包装一个运算符是 `static inline`
模板的上游头文件，再用一个恒真约束镜像它们的签名（这是跨翻译单元包含关系的
标准配方），恰恰就是踩中它的写法。

**经验判据：** 每个模板形参都应由**第一个**函数实参定死。破坏这一点的形状
就是有毒的：

```cpp
// Poisonous — `n` and `l` are not determined by argument 1
template<typename T, int m, int n, int l>
Matx<T, m, n> operator*(const Matx<T, m, l>& a, const Matx<T, l, n>& b);

// Poisonous — second typename appears only in argument 2
template<typename T1, typename T2, int n>
Vec<T1, n>& operator+=(Vec<T1, n>& a, const Vec<T2, n>& b);

// Fine — every parameter is pinned by argument 1
template<typename T, int m, int n>
Matx<T, m, n> operator+(const Matx<T, m, n>& a, const Matx<T, m, n>& b);
```

崩溃是**按名字**触发的：一处被毒化的 `operator*` 声明，会让每个导入者里
每一个 `x * y` 都崩溃，即使类型完全无关。函数体本身无关紧要。

**绕过方法**是整体推导操作数类型再加约束，而不是在形参列表里把它们拆开。
这样保持调用兼容，跨翻译单元的语义也仍然成立——上游那个精确匹配的
`static inline` 更特化，在那边照样胜出：

```cpp
template<typename MA, typename MB>
    requires pick<typename MA::value_type>
          && __is_same(MA, typename MA::mat_type)
          && __is_same(MB, Matx<typename MB::value_type,
                               (int)MA::rows, (int)MA::cols>)
inline MA& operator+=(MA& a, const MB& b);
```

跟踪于 [mcpp#256](https://github.com/mcpp-community/mcpp/issues/256)。
`tests/e2e/150_clang_module_operator_template.sh` 是一只跑在内置 LLVM
工具链上的金丝雀——未来某次 Clang 升级修好（或者再次弄坏）这一点时，它会
显式暴露出来，而不是悄悄改变包能表达的东西。

## 已知工具链风险：宽的可平凡比较类型上的 `std::find`(clang + MSVC STL 14.51)

编译器是 clang、标准库是 MSVC STL 14.51（Visual Studio 18）时，对宽度超过
八字节的可平凡复制类型调用 `std::find` 的翻译单元，会在标准库内部编译失败：

```text
xutility:320:23: error: static assertion failed: unexpected size
xutility:6542:49: note: in instantiation of function template specialization
  'std::_Find_vectorized<const T, T>' requested here
```

这正是 mcpp 在 Windows 上默认工具链的形态（clang 面向
`x86_64-pc-windows-msvc`），所以即使 mcpp 和程序本身都没有错误，这个失败也
会经由 `mcpp build` 出现。MSVC STL 通过一个只在 clang 下生效、且没有尺寸
上限的 trait，把这个类型纳入了向量化路径，而它分派到的函数只实现了 1、2、
4、8 字节的元素；MSVC 自己的前端从不走这条路径。同一份源码在 `windows-2022`
所带的 MSVC STL 14.3x 上可以编译。

缺陷在上游，跟踪于
[microsoft/STL#6294](https://github.com/microsoft/STL/issues/6294)。
下游实测过两种绕过方式：

- 为元素类型写一个用户定义的 `operator==`，而不是让编译器默认生成。该类型
  因此不再是可平凡相等比较的，STL 就会走标量路径。
- 在 MSVC STL 早于 14.51 的镜像上构建，例如 `windows-2022`。

跟踪于 [mcpp#609](https://github.com/mcpp-community/mcpp/issues/609)。

## 已知工具链限制：32 位 x86 Microsoft ABI 上的协程（clang 23）

clang 23 不支持 `i686-pc-windows-msvc` 上的 C++20 协程。它不为该目标预定义
`__cpp_impl_coroutine`，并以 `-Wcoroutines-unsupported-target` 报告在该目标上
使用协程的代码。clang 22.1.8 以及 mcpp 支持的其他所有目标（包括
`x86_64-pc-windows-msvc` 与 `i686-pc-windows-gnu`）仍预定义该宏。

MSVC STL 依据该宏决定 `<coroutine>` 的内容，因此该头文件在此目标上为空，
由此产生两种失败：

- **C++23 std 模块。** `std.ixx` 在 C++23 下包含 `<generator>`，而
  `<generator>` 不加检查地使用 `coroutine_handle` 与 `suspend_always`，
  预编译在 `generator` 内停止。
- **使用协程的代码。** 编译停在 `use of undeclared identifier 'std'` 与
  `std::coroutine_traits type was not found`，尚未到达 clang 自身的协程诊断。

mcpp 遵循编译器的决定：不定义该宏，也不改动 std 模块，而是在上述两种失败之后
追加说明，指出原因与可选做法。说明在失败之后才判定，依据是失败的命令以及对同一
编译器、同一目标的 `-dM -E` 探测；成功的构建不受影响，编译器或 STL 变化后说明
随之消失。

说明按以下顺序给出选项：

- 以 C++20 构建该包。此时 `import std` 与 `import std.compat` 不包含
  `<generator>`，可在该目标上构建；协程仍不可用。
- 为该目标指定仍启用协程的 LLVM：

  ```toml
  [target.i686-windows-msvc]
  toolchain = "llvm@22.1.8"
  ```

  新版编译器视该 ABI 上的协程为不支持；在此目标上使用协程的代码风险自负。

在项目中定义 `__cpp_impl_coroutine` 不是解决办法，也不推荐：它打开了编译器已声明在
该 ABI 上不支持的功能，mcpp 不对结果做保证。坚持定义时，写在 `dialect_cxxflags` 中，
它到达 std 模块的预编译、扫描与每个 C++ 单元（[04 —— mcpp.toml](04-mcpp-toml.md)）：

```toml
[target.i686-windows-msvc.build]
dialect_cxxflags = ["-D__cpp_impl_coroutine=201902L"]
```

写在 `cxxflags` 中时，std 模块的预编译看不到它。

`i686-windows-msvc` 是目标表中的一个 `preview` 行（*2026.11.22.1 起，mcpp#996*），与
`x86_64-windows-msvc` 一样由 msvc 提供者供给；x86_64 Windows 运行它的程序（WOW64）。为它
构建不需要 `[target.i686-windows-msvc]` 段。此前它是自定义三元组，需要声明该段。

## 已知工具链限制：非 ASCII 路径下的 GCC 模块（gcc 16）

GCC 的 module mapper 协议(libcody)无法解析它自己对 ASCII 以外字节的编码。gcc 工具链位于这样的
路径下时——mcpp home 在 `/home/张三/` 或 `…/家/` 之下——预编译 `std` 模块时,标准库的每个
`#include` 都失败:

```
error: cannot determine '#include' translation of …/家/…/bits/stdc++.h:
       malformed string 'ERROR 'unrecognized \'INCLUDE-TRANSLATE…
```

含空格的路径可以构建。mcpp 在该错误之后点名原因(2026.10.24.1+);出路是把 home 放在 ASCII 路径上
(`mcpp self init --home <dir>`),或使用 llvm 工具链,它的模块不经过这一协议。

## C++ 运行时契约（`cxx_runtime`）

`cxx_runtime` 声明的是产物对运行它的那台机器做出的承诺。它是**分发**属性，
不是构建属性——它描述的是运行期依赖集，而兑现它的旗标逐平台不同。

> **不含 C++ 的 target 没有 C++ 运行时契约需要兑现。** mcpp 用 C 驱动链接
> 这样的 target，并完全不发出 C++ 运行时相关的旗标，因此一个纯 C 的共享库
> 不会平白拿到它用不上的 `libstdc++`/`libc++` 依赖。这个 target 里只要有
> 一个 C++ 翻译单元，整个 target 就回到 C++ 驱动。这一判定由源码推导得出，
> 没有对应的配置键。

```toml
[build]
cxx_runtime = "self-contained"          # applies to every target (the default)

# or, per role:
[build.cxx_runtime]
default = "self-contained"              # executables
tests   = "host-coupled"                # test binaries never leave this machine
shared  = "self-contained"              # shared libraries (see below — the
                                        # default differs by target format)

# or, per target triple — beside `linkage`, which is the same axis:
[target.x86_64-linux-gnu]
cxx_runtime = "host-coupled"            # e.g. this build is for a distro package
```

| 取值 | 产物在运行期的需求 | 典型用途 |
|---|---|---|
| `self-contained`（默认） | 自身之外不需要任何 C++ 运行时 | 分发一个二进制 |
| `toolchain-coupled` | mcpp 安装的那套工具链自带的 C++ 运行时 | 本地迭代 |
| `host-coupled` | 驱动默认解析到的那一份（即系统运行时） | 发行版打包；必须与宿主共用同一份运行时的 `dlopen` 插件 |

**默认即自包含（portable by default）**：在 macOS 上，这会静态链接 LLVM
自带的 libc++/libc++abi——否则系统的 libc++ 会把可运行版本钉死在构建机的
操作系统上（老系统缺少更新的符号，例如 `std::print` 背后的支撑符号），而
只有静态链接才能真正兑现 `macos_deployment_target` 的下限。在
Linux/MinGW 上，它是 `-static-libstdc++`（GCC）或者整条链接的
`-static`(MinGW)；在 Linux 的 clang/libc++ 工具链上，它显式链接
libc++.a/libc++abi.a/libunwind.a。更低的 macOS 下限（11–13）需要一份自建
的 libc++ 归档（已验证可行，是一次数据级的切换，可按需提供）。

**共享库是唯一一个默认值取决于 target 格式的角色**，因为它面对的危害本身就
随格式变化。一个 `.so`/`.dylib`/`.dll` 不是一个小号可执行文件——它被加载
**进**一个已经拥有 C++ 运行时的进程。

| target | `kind = "shared"` 的默认值 | 原因 |
|---|---|---|
| ELF（Linux 等） | `toolchain-coupled` | ELF 只有一个全局符号命名空间，先加载的定义胜出。一个静态内嵌了 libstdc++ 的 `.so` 会把它**导出**，链接该库的可执行文件于是把自己的 `std::` 引用绑定到那里——它自己的 `self-contained` 契约会静默变成空操作，它的 C++ 运行时变成碰巧加载到的那一份该库。 |
| Mach-O | `self-contained` | 那里的机制本来就是 `-load_hidden`，即隐藏可见性，dyld 因此从不归一这些符号；而且 macOS 上根本没有 toolchain-coupled 这一档（见下文注记）。 |
| PE，GNU ABI(MinGW) | `self-contained` | PE 没有全局符号命名空间——导入按 DLL 逐个按名解析，一个 DLL 的私有运行时不可能被别的东西捡走。MSVC ABI 自己的默认值是另一条规则——见下文[在 MSVC 运行时上](#在-msvc-运行时上)。 |

在 ELF 上显式写 `shared = "self-contained"` 是支持的，而且就是字面意思：
库会内嵌运行时。此时 mcpp 会额外为标准库归档传递
`-Wl,--exclude-libs`，让内嵌的那份留在库的动态符号表之外，链接它的任何
东西都捡不走。本工程代码产生的模板实例化（`std::string` 之类的
weak/COMDAT 符号）仍然会导出——那是 C++ ABI 的预期行为，不是这里要防的
泄漏。

一个工程级的 `cxx_runtime = "…"`（或 `static_stdlib = false`）同样作用于
共享库：有人已经说明了整个工程的承诺。只有在没人说明的情况下，随格式变化的
默认值才会生效。

**契约属于被构建的那个包。** `cxx_runtime` 是整次构建共有的键，只从构建的根
读取（[SPEC-004 §2](../specs/manifest-semantics.md)）。因此程序的声明就是与它
一同构建的每个共享库的契约；依赖自己的声明，在以那个包为根的构建中生效。库不
需要一个“由使用者决定”的取值。在 macOS 上与自己的 C++ 库共用系统运行时的程序，
声明一次即对它们全部生效：

```toml
[target.'cfg(os = "macos")']
cxx_runtime = "host-coupled"
```

**加载 C++ 共享库的程序**(mcpp 2026.9.16.1+)。在 ELF 上，上面两个默认值
会在同一个进程里发生冲突：一个 self-contained 的程序加载
toolchain-coupled 的 C++ 共享库，进程里因此同时存在一份静态 C++ 运行时和
一份共享的。可执行文件导出该库引用的运行时符号，库把其中一部分绑定到程序的
那份、其余留给自己，两半对共享状态的认识因而不一致；实测中，用
`llvm@22.1.8` 构建的这类程序，会在库第一次格式化字符串时以
`std::bad_cast` 中止，用 `gcc@16.1.0` 构建则能跑，但有 900 个
libstdc++ 符号被抢占。因此在 ELF 上，一个没有人为它声明契约的程序或测试，
如果直接或经由另一个共享库加载了本次构建产出的 C++ 共享库，就会取用该
共享库的契约。进程本来就通过库自己的 `NEEDED` 条目需要那份运行时，所以
没有任何部署会因此多出一项要求；`resolution.json` 会在
`runtime.cxx_runtime_by_role` 下记录最终生效的契约。

已声明的契约从不会被改动。一个**声明了** `self-contained` 的程序或测试，
若加载了耦合到共享运行时的 C++ 共享库，会在编译前被拒绝（reason
`program-cxx-runtime-split`，见[50](50-machine-output.md)）；出路是删掉
这条声明，或者用 `cxx_runtime = { shared = "self-contained" }` 给共享库
一份私有副本，让每份运行时都留在各自的映像里。

**在 Mach-O 上，每个映像各自携带自己的运行时**(mcpp
2026.9.16.1+)。那里每个角色的默认值都是 self-contained，每个映像以隐藏
可见性内嵌载荷的 `libc++.a`，于是标准库类的类型信息在每个映像里各有一份，
而 libc++ 按地址比较它。在 macos-15 上实测：按默认值，dylib 里抛出的
`std::runtime_error` 不会被程序里的 `catch (const std::runtime_error&)`
捕获，两个 `std::error_code` 的 category 比较也不相等；当所有角色都写
`cxx_runtime = "host-coupled"` 时，两者都成立。默认值不变——它是今天每个
macOS 构建的形态——但当一次构建的程序加载了本次构建产出的 C++ dylib 时，
会被告知一次（`build/cxx-runtime-identity`）：让这类对象留在一个映像之内。
`host-coupled` 让整个进程只有一份运行时，但它以工具链的 libc++ 头文件编译、
链接系统的 `libc++.1.dylib`，于是用到系统 libc++ 没有的东西的程序链接失败
（mcpp#1091，LLVM 23）。SDK 自己的头文件构建不了工具链的 `std` 模块（Xcode 16.4
与 LLVM 23：缺 `<flat_map>`），所以在 macOS 上没有一个契约让同一份运行时配上它
自己的头文件；提示写出 host-coupled 及其限制，而不把它当作出路 *(2026.12.20.1 起)*。

**依赖的共享库之上，C++ 运行时是一个包时**(mcpp
2026.9.15.2+）。当依赖图中有一个包提供 C++ 层（`llvm.libcxx`，见
[22](22-target-side.md)）时，它的对象会被链进程序，并且以隐藏可见性编译，
于是一个构建为 C++ 共享库的依赖无法解析到程序里的那一份。mcpp 会在编译前
拒绝这样的构建（reason `shared-library-cxx-runtime`，见
[50](50-machine-output.md)），并给出两条出路：在依赖的边上写
`linkage = "static"` 把它静态链接——只有当依赖自己的 manifest 没有把它
约束成共享形态时，才会给出这一条；或者为共享库声明一份私有副本：

```toml
[build]
cxx_runtime = { shared = "self-contained" }
```

在这条声明下，每个这样的共享库都会自己链接运行时包的对象。于是每个映像各自
持有运行时类的类型信息：一个标准库类的异常在共享库里抛出时，程序里的该类不
会捕获它，而共享库自己定义的类则会。默认值从不会选中这份私有副本，只有这条
声明会。在 Mach-O 上，当图中一份构建的 C++ 运行时是一个包时，每个单元都以
隐藏可见性编译，使得运行时的实例化永远不会与系统的 libc++ 合并；那里的共享
库因此只导出源码中标注了 `[[gnu::visibility("default")]]` 的声明，别无
其他。

**在 `*-openkal` 行上，契约同时覆盖 C 库**（mcpp 2026.12.26.1+）。那里的 C 库与
C++ 运行时是一个库，有两种形式；不含 C++ 的目标同样适用。

| 产物 | 默认值 | 链接的内容 |
|---|---|---|
| 不加载共享库的程序 | `self-contained` | 归档：镜像自己持有运行时 |
| 共享库（`.okso`） | `toolchain-coupled` | 共享形式，进程中只有一份 |
| 加载共享库（本次构建的，或包携带的）的程序与测试 | 该共享库的契约 | 共享形式 |

构建把共享形式放在使用它的产物旁边。一个进程中的两个 C 库不共用内存与流，因此这里任何共享库都计入，
不只是含 C++ 的。自己打开镜像（`dlopen`、插件）并向其传递 C++ 对象的程序，写明
`cxx_runtime = "toolchain-coupled"`。

由索引安装的程序可以使用机器上的运行时。`cxx_runtime = "host-coupled"` 使它链接共享形式，`mcpp pack --mode system`
不携带该形式，`mcpp emit xpkg` 写出机器需要具备的包：运行时与它所需的运行器（`xim:libokrt@>=1.0`、
`xim:okrun@>=0.10.0`）。一份运行时供全部这样的程序使用，它的更新对它们全部生效（[10](10-pack-and-release.md)）。

共享形式只由基座包提供，架构为 `x86_64` 与 `aarch64`。目标没有它时——`i686-openkal`，或写有
`sysroot = "source"` 的构建——写明的 `toolchain-coupled` 在编译前被拒绝（reason
`runtime-form-absent`，见 [50](50-machine-output.md)）；依赖的共享库在那里需要写明私有副本，与以对象
链接的任何运行时相同。

`static_stdlib` 是较旧的拼写，仍然有效：`true` 等价于
`self-contained`，`false` 等价于 `host-coupled`。显式写了 `cxx_runtime`
时，以它为准。

**兑现不了的契约会被报出来，绝不会被静默降级。** 如果工具链不带
`libc++.a`，或者某个契约在该平台上没有对应的机制，构建会打印它实际退到了
哪一档，而不是悄悄交付一个与 manifest 所述不同的产物。

### 在 MSVC 运行时上

CRT 模型是**目标 ABI** 的属性，不是编译器的属性：`cl` 与以
`*-windows-msvc` 为目标的 clang++（`llvm` 行）接收**同一个**模型，各自以
自己驱动的拼写发出。它同时是一个**整个工程**级的开关：`cl` 会把
`_MSVC_MT`/`_MSVC_MD` 烘进一个工程唯一构建的那份 `std` 模块，所以一个与
工程不一致的按角色契约无法被兑现，会被报出来，而不是被忽略。

| 取值 | 在 MSVC ABI 上的含义 | `cl` 的拼写 | clang++ 的拼写 |
|---|---|---|---|
| `self-contained`(或 `linkage = "static"`) | 静态 CRT | `/MT` | `-fms-runtime-lib=static` |
| `toolchain-coupled`(**默认值**) | 动态 CRT，toolset 自带的 `vcruntime140.dll`/`msvcp140.dll` 会被放到产物旁边 | `/MD` | `-fms-runtime-lib=dll` |
| `host-coupled` | 动态 CRT，不放置任何文件——由目标机器自己提供这些 DLL(Visual Studio,或 redistributable 安装程序) | `/MD` | `-fms-runtime-lib=dll` |

**`toolchain-coupled` 是默认值**，不论 `cxx_runtime` 写了什么，对每个角色
皆然。这一点值得说清楚，因为「默认即可移植」这个直觉在这里是错的：
`ucrtbase.dll` **是**一个 Windows 组件(Windows 10 起)，mcpp 从不分发它；
而 `vcruntime140.dll` 与 `msvcp140.dll` **不是**：每个 MSVC toolset 都在
`VC\Redist\MSVC\<version>\<arch>\` 下带着它们，和一个 gcc 载荷带着
`libstdc++.so` 是同一件事。在这份契约下，mcpp 会把它们放到产物旁边(在
`mcpp build` 的产出目录里)，并把同一个目录放上 `mcpp run`/`mcpp test`
的搜索路径——这正是让默认构建，能在一台只装了被钉住的 toolset、完全没有
Visual Studio 的机器上运行起来的原因。

**放置哪一份由一条规则决定，而不是由搜索次序决定**(SPEC-006 §3.7.1)。
MSVC C++ 运行时是一个有版本的集合：程序旁的文件是工具集的集合，除非某个
运行时搜索目录提供了版本严格更新的完整集合，此时放置那个集合，并以一条
说明指出。一个依赖包自带而未被放置的运行时副本，作为打包缺陷说明一次：
库包不携带编译器的运行时。工程自己声明的运行时文件(`[runtime] deploy`)
按声明放置，它比程序编译所依据的工具集运行时更旧时给出警告；读不出的版本
不参与决定。`host-coupled` 下不放置任何副本，声明的副本被拒绝。
`mcpp pack` 携带构建放置的文件。

**每个 action 运行时，工具集的运行时目录位于 `PATH` 最前面。** 面向 MSVC
ABI 的构建把工具集的 redistributable 目录放在它运行的每个 action 的
`PATH` 最前面，与 `mcpp run`、`mcpp test` 相同，使依赖包不带运行时发布的
宿主工具(Qt 的 `moc.exe`)能够启动。Windows 的加载器在 `PATH` 之前搜索系统
目录，所以装有 VC++ redistributable 的机器仍使用系统的副本；系统没有时由
`PATH` 提供。

一个不带 `VC\Redist\MSVC` 目录的 toolset(在某些 `msvc@system` 安装上实测
存在)无法兑现 `toolchain-coupled`。此时未声明的默认值会静默解析为
`host-coupled`——这是这一行的一个属性，在此说明一次，不是每次构建都打印
的警告。在这样的行上**显式**写 `cxx_runtime = "toolchain-coupled"` 会被
拒绝，并指出缺失的目录：一个 toolset 兑现不了的显式声明是一个错误，绝不
是一次静默降级。

调试版 CRT(`debug_nonredist\` 下的 `vcruntime140d.dll` 等)永远不会被
放进去：它不可再分发，而且 mcpp 的 `dev` profile 不会选中它——那个
profile 表达的是调试信息，不是另一个 CRT。这根轴留待有消费者需要时再设计。

把 `toolchain-coupled` 或 `host-coupled` 和 `/MT`(`linkage = "static"`,
或 `self-contained`)一起写是一处**矛盾**，而不是缺功能——一份静态 CRT
根本没有 DLL 可以耦合——所以它会被报出来，并落回 `self-contained`。
`mcpp pack` 兜底另一半:一个什么都不打包的模式(`--mode static` 或
`--mode system`)配上一个**显式**的 `toolchain-coupled` 兑现不了，会直接
拒绝；而 `--mode system` 用在一个从未声明契约的工程上，会把默认值解析为
`host-coupled`——一个显式的 mode 胜过一个默认值。

**自由拼写的 CRT 词永远是第二次声明。** 每个 MSVC ABI 构建现在都会声明
自己的 CRT,所以 `[build] cxxflags` 或 `dialect_cxxflags` 里出现的字面
`/MT`、`/MD`、`/MTd`、`/MDd` 或 `-fms-runtime-lib=*`(两种短横线拼写皆
可)永远不能是唯一的声音。与已解析的模型**一致**的会被警告为冗余，并指
出应当改写的键(`cxx_runtime` 或 `linkage`)；**不一致**的会被拒绝，消息
指出该词、它所在的键，以及它对应的取值。依赖包的 `[build] cxxflags`
同样检查，因为它们作用于该包自己的单元：不一致的会被拒绝并指出该包，
一致的不警告，因为 `cxx_runtime` 是根的键。调试 CRT 词(`/MTd`、`/MDd`、
`-fms-runtime-lib=*_dbg`)总被拒绝：模型没有调试这一轴，标准库模块与链接
使用的是发布版 CRT。引擎绝不让命令行上最后一个词静默胜出。

**MSVC ABI 上 `-nostdlib` 不去掉 CRT。** `[build] ldflags` 中的 `-nostdlib` 去掉驱动加到链接上的
`-defaultlib:`，而每个目标文件仍写着 CRT 模型的默认库，链接器照样读取。mcpp 对此说明一次
（`build/msvc-nostdlib`），构建的其余部分不变。不带 CRT 的程序还需在编译参数中写
`-fms-omit-default-lib`（clang）或 `/Zl`（cl）。

> **升级到 2026.9.28.2?** 运行时搜索目录中带有较旧 MSVC C++ 运行时副本的
> 程序，现在得到工具集的副本，此前得到的是该目录的副本；这一差异以一条
> 说明陈述一次，不再在每次链接时警告。在 `host-coupled` 下声明运行时文件
> 的 manifest 被拒绝。
>
> **升级到 2026.9.28.1?** `cl` 行的工程不受影响，只是程序旁多了被放置
> 的 DLL。**LLVM 行的程序会从静态 CRT 换到动态 CRT**：这次发布之前，
> MSVC ABI 上的 clang++ 收不到任何模型，总是链接 `libcmt`，与
> `cxx_runtime` 无关；现在它收到与 `cl` 相同的模型，默认解析为
> `toolchain-coupled`。一个在这一行链接 `/MT` 预构建库的工程，现在会链接
> 失败(`LNK2038`,一处 CRT 不一致)，应当写
> `cxx_runtime = "self-contained"` 以恢复它此前的静态 CRT。有两类
> manifest 在这次发布前能构建、之后会被拒绝:一个与已解析模型矛盾的自由
> 拼写 CRT 词，以及在一个 toolset 不带 redistributable 的行上显式写
> `toolchain-coupled`——两者见上文。
>
> **从 2026.8.15 或更早版本升级时的变化。** 这个键在 MSVC ABI 上曾经是
> **空操作**——它会报 `not implemented for the MSVC runtime yet`，写任何
> 值都会退回 `/MD`。自 2026.8.16 起它真的会生效，于是一份从那个年代带着
> `cxx_runtime = "self-contained"` 的 manifest，**会在升级时换掉 CRT
> 模型**：从 `/MD` 变成 `/MT`。它不是同一个模型的更严格版本，而且因为
> 这个值一直是合法的，这次切换是**静默**的。如果一个工程是在这个键尚未
> 生效时写下它的，应当重新确认所需的取值。

**边界。** 该契约只管辖 C++ 运行时。静态 **libc** 是另一根轴
(`linkage = "static"` / `--static`，例如一个 musl target)，部署下限是
第三根轴——Apple target 用 `[package]` 里的
`macos_deployment_target`，Android 用 `[target.<triple>]` 下的
`min_api_level`。两者都喂给 `llvm_triple()` 的同一个参数、占据构建指纹
里的同一个槽位，因为一个 target 要么是 Apple 的要么是 Android 的，而两者
回答的是同一个问题。另外，`host-coupled` 只意味着 mcpp 不做任何「把 C++
运行时打进产物」的动作；它不会去掉链接因其他原因已经携带的工具链
rpath——所以在 ELF 上，这类产物仍可能优先找到工具链自己的库。

> **macOS + `self-contained` 与静态初始化次序。** Mach-O 没有按优先级
> 排序的初始化段，而 libc++ 的 `<iostream>` 也不像 libstdc++ 与 MSVC
> STL 那样自带 `ios_base::Init` 守卫——于是从 `libc++.a` 里拉出来的流
> 初始化器，本来会排在程序自己的全局构造函数**之后**运行：一个在构造函数
> 里碰了 `std::cout` 的全局对象，会读到一个尚未构造的流，并在进程启动时
> 崩溃。mcpp 会把一个极小的生成对象排在链接最前面，把流的初始化顶上去；
> 调用方代码不需要做任何事。详见 mcpp-community/mcpp#336。

`defines` 接受**裸**的宏名（不带 `-D`），把每个条目脱糖为
`-D<x>`，同时作用于 C 与 C++ 两条编译通道。它覆盖包内每一个翻译
单元——包括模块接口单元——因此也会进入编译器自己的 P1689 模块扫描。

> **被宏保护的 `import` 随其条件生效（2026.11.27.1+）。** mcpp 的词法预扫描把 `import` 位于 `#if` / `#ifdef`
> 块内的单元标记出来，这个单元的导入取自编译器的依赖扫描，扫描使用该单元自己的编译词，包括 `defines`。因此
> `#ifdef FOO` / `import bar;` 这一对恰在 `FOO` 被定义时导入 `bar`（GCC 上如此，Clang 上经 `clang-scan-deps`；
> MSVC 没有规划期的扫描，这样的单元被拒绝）。头单元仍被拒绝。2026.11.27.1 之前，预扫描拒绝每一个这样的单元
> （mcpp#421、mcpp#1026）。

汇编单元同样会拿到 `defines`。它是一个普通的构建输入，所以 `[target.'cfg(...)'.build]` 也能承载它：

```toml
[build]
defines = ["APP_NAME=\"demo\""]

[target.'cfg(windows)'.build]
defines = ["USE_WIN32", "WINVER=0x0A00"]
```

选择合适的轴：

| 想让宏作用于…… | 用 |
|---|---|
| 本包每一个翻译单元 | `[build].defines`（本节） |
| 只作用于某个二进制自己的入口源文件 | `[targets.<name>].defines` |
| 一批指定的文件 | `[build].flags` 配 `glob` + `defines` |
| 本包每一个翻译单元**以及**消费方每一个翻译单元 | `[features.<name>].defines`（接口层的贡献） |

`[build].defines` 是包私有的：不会传播给消费方。

`[build]` 下不受支持的键会作为警告报出（`--strict` 下为错误），而不是被
静默忽略。

不要通过 `build.cxxflags = ["-std=..."]` 配置 C++ 标准。请改用：

```toml
[package]
standard = "c++26"
```

这个陈述到达包中每个单元的编译命令、模块扫描与 `compile_commands.json`；使用模块的单元，以及
`import std` 所需的标准库 BMI 构建，按根包的标准（[04 —— mcpp.toml](04-mcpp-toml.md) §2.1）。
`flags = [{ glob = ... }]` 条目的 `cxxflags` 中的 `-std=` 已弃用：它为单个文件陈述了这个键为整个包
陈述的内容。

**glob 排除**(`!` 前缀，mcpp 0.0.4+)：

```toml
[build]
sources = [
    "src/**/*.cpp",
    "!src/**/*_test.cpp",       # Exclude test files
    "!src/**/*_fuzzer.cpp",     # Exclude fuzzers
]
```

**per-glob 旗标**(mcpp 0.0.95+)：`[build] flags` 是一个**有序**的内联
表数组，把额外的编译旗标只附加到一个 glob 命中的那些源文件上——这是
SIMD dispatch 翻译单元与三方代码告警隔离的正解：

```toml
[build]
flags = [
  { glob = "third_party/**",            cflags = ["-w"], cxxflags = ["-w"] },
  { glob = "src/simd/**/*.avx2.cpp",    cxxflags = ["-mavx2"], defines = ["HAVE_AVX2"] },
  { glob = "src/x86/**/*.asm",          asmflags = ["-DPREFIX"] },
]
```

每条目的键：`glob`（相对包根，必填），加上 `cflags` / `cxxflags` /
`asmflags` / `defines`（没有 `ldflags`——链接没有按翻译单元的作用域）。
声明顺序即应用顺序：靠后的条目，它的旗标排在命令行更后面，配合 GNU「后
旗标胜」的规则，一个窄 glob 放在一个宽 glob 之后就能覆盖它。所有命中的
条目都会生效。这些是私有构建旗标——它们不会传播给消费方。一个零命中的
glob 会打印警告（一个拼错的 glob 不允许静默地什么都不做）。

**生成文件**(mcpp 0.0.95+)：`[generated_files]` 把一个相对路径映射到
文件内容（支持 TOML 多行字符串）。这些条目会在源码 glob 展开之前写入
工程树——与索引描述符合成模块包装文件用的是同一套机制——内容会进入
指纹，所以编辑它会触发重建：

```toml
[generated_files]
"src/gen/wrap.cppm" = """
module;
#include <vendored.h>
export module wrap;
"""
```

路径必须留在工程根之内（`..` 或绝对路径是解析错误）。

**汇编源文件**(mcpp 0.0.95+)：`.S`/`.s`（GAS——由 C 驱动预处理，覆盖
ARM 与 AT&T 语法的 x86）和 `.asm`（NASM——Intel 语法的 x86）是一等公民的
源文件：默认被 glob 收录、进入指纹、增量并行构建，并像任何其他对象一样
被链接。NASM 的输出格式由 target 三元组推导得出
（`elf64`/`win64`/`macho64`/...——交叉构建天然可用），而 `nasm` 本身只有
在存在 `.asm` 单元时才会被惰性解析：先看 `PATH`，再看 mcpp 沙盒，再
`xlings install nasm`；如果哪一处都得不到 ≥2.16 的 nasm，构建会**硬
失败**（汇编绝不会被静默跳过）。限制：`.asm` 只支持 x86 target（其他
target 上是硬错误——需要用条件 sources 把这些文件挡在外面），
`.S` 在 MSVC 工具链上不可用，而 `.asm` 就是指 NASM 语法（MASM 源码应当
用 `!` 排除）。

## 当前边界

- **一台 macOS 宿主完全没有面向 Linux 的载荷**，任何 Linux target 从那里
  都够不到。这是一条发布边界，不是引擎边界。
- manifest 里显式写的 `[toolchain]`，或者 `[target.X].toolchain`，
  **永远不会被推翻**。一个工程钉住了一个编译器，随后遇到这个钉子服务不了
  的 target 时，会被拒绝，而不是被悄悄换成另一个编译器。
