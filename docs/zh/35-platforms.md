# 35 —— 平台

**读者:** 为一个由平台包配置的目标构建的人(ok 映像,`<arch>-openkal`)、要改动该配置一部分的人,
以及为一类目标编写平台包的人。

**本章回答的那一个问题:** 一类目标怎样作为一个包来配置,构建怎样选择它,工程怎样覆盖或替换它。

**不在这里:** 平台所命名的目标侧各层,见 [22 —— 目标侧](22-target-side.md);openkal 的模型与宿主上的
交叉构建,见 [24 —— 基于 openkal 的交叉构建](24-openkal-cross.md);打包一个程序,见
[10 —— 发布打包](10-pack-and-release.md);精确规则,见 [SPEC-013](../specs/platforms.md)。

在此之前:[34 —— 编写板级支持包](34-authoring-a-bsp.md)。
在此之后:[40 —— 裸机与 freestanding 目标](40-baremetal.md)。

**平台**是一个带版本的包,陈述一类目标所需的全部内容:工具链、目标侧各层的提供包、构建在本机运行的
工具、编译与链接约定、产物的命名与封装,以及运行器。工程一项都不必写。目标表为 `x86_64-openkal` 与
`aarch64-openkal` 选择 `mcpplibs.openkal-platform`(2026.10.27.1+),这两个目标的内置支持即是如此。
映像是一种发布形态,原生行是保证相同的构建目标,二者不分高低([24](24-openkal-cross.md),"两种角色,不分等级")。

## 最短可跑

一个只写出源码的工程:

```toml
[package]
name    = "app"
version = "0.1.0"
```

```sh
mcpp run --target x86_64-openkal
```

```
    Resolved llvm@23.1.3 → x86_64-openkal → …/xim-x-llvm/23.1.3/bin/clang++
             the platform's (openkal-platform 0.34.8), replacing your gcc@16.1.0 — override with `[target.x86_64-openkal] toolchain`
      Target x86_64-openkal → x86_64-unknown-none-elf
             compiler-runtime  compiler-rt    (libokrt-dev@1.0.1, platform)
             c-abi             musl           (libokrt-dev@1.0.1, platform)
             c++-abi           libc++         (libokrt-dev@1.0.1, platform)
    Platform openkal-platform 0.34.8 (built-in)
             tools             okld, okprof, okrun (openkal-tools@0.10.2, platform)
             runner            okrun (platform)
             runner debuggee   okrun --debugger {} (platform)
             link              lld, start ok_main (platform)
   Compiling app v0.1.0 (.)
     Running `okrun … target/x86_64-openkal/dev/bin/app.oke`
```

每个值都带来源报告。`mcpp test`、`mcpp pack` 与 `--target aarch64-openkal` 无需更多声明；与本机架构不同的
映像经执行宿主运行（[24](24-openkal-cross.md)）。`mcpp.lock` 以
`origin = "platform"` 记录平台加入的包,并以 `targets` 写出每个条目的配置(只属于本机原生配置的条目不写),
因此为本机的构建与为 ok 映像的构建不互相改写对方的条目。

## 平台陈述的内容

| 组 | 键 | 作用 |
|---|---|---|
| 目标 | `targets`、`toolchain`、`sysroot` | 服务哪些三元组、它们使用的工具链、预构建的目标基 |
| 层 | `[platform.layers]` | `c-abi`、`c++-abi`、`compiler-runtime`、`kernel-abi` 的提供包,或 `false` |
| 工具 | `[platform.tools]` | 为本机构建的程序,或查找到的程序(`{ program = "<name>" }`) |
| 编译 | `[platform.build]`、`[platform.build.'cfg(…)']` | 目标每个翻译单元的标志，含 std 模块（2026.11.3.1） |
| 链接 | `[platform.link]` | `driver`、`flags`、`start`、`script`、`inputs`、名字 `exe` 与 `shared`、封装步骤 `seal` |
| 运行 | `runner`、`runners` | `mcpp run` 与 `mcpp test` 怎样启动产物,以及具名的设备动作 |
| 载体 | `carrier` | `mcpp pack` 为依赖加载器的产物按系统构建的程序:self-contained 树的运行器、单文件;一个表或表的列表,每项服务其 `hosts` 中的 `<os>-<arch>` |
| 运行器存在之处 | `runner.hosts` | 运行器程序存在的 `<os>-<arch>`:需要它的包在哪里运行(`runs_on.with`,[10](10-pack-and-release.md)) |
| 代码 | `plugin` | 在平台阶段运行的构建程序,陈述随依赖图而变的部分 |
| 版本组 | `[platform.versions]` | 一个家族中每个包的一个版本 |
| 宿主部分 | `[platform.hosted]` | 宿主三元组选用该平台时适用的部分 |

## 覆盖平台的一部分

工程在 `[target.<selector>]` 下以平台自己的键名覆盖一个字段。`cfg(platform = "openkal")` 不论架构都匹配该平台:

```toml
[target.'cfg(platform = "openkal")'.layers]
c-abi = { path = "../openkal-musl" }         # a working tree in place of the release

[target.'cfg(platform = "openkal")'.tools]
okld = { path = "../openkal-image/tools" }

[target.'cfg(platform = "openkal")']
runner = ["my-okrun", "{}"]
```

| 字段 | 规则 |
|---|---|
| 编译标志、`link.flags` | 追加在平台的之后;约定不能删除 |
| `link.inputs`、`link.seal` | 整体替换 |
| `layers`、`tools` | 按键替换;`<layer> = false` 不提供该层 |
| `runner`、`runners` 的每个名字 | `cmd`、`requires` 与 `enabled` 一起替换,`cmd` 被替换的 runner 未写出时为启用;`host`、`hosts`、`exclusive`、`longlived` 未写出时保留;`config.toml` 或工程中不含 `cmd` 的表只改它写出的键(2026.11.16.1) |
| 其余字段 | 替换 |

同样的表也可以写在 `~/.mcpp/config.toml` 中,对一台机器生效。图中已有包提供的层交给该包,报告为 `graph`。
C++ 运行时的包同时提供编译器运行时,因此 `"c++-abi" = false` 只有与 `compiler-runtime = false` 同时写出才生效。

这些表在没有平台的行上同样生效(mcpp 2026.11.23.1):这样的行有一份空的平台陈述,为它写的 `layers`、`tools` 与 `link`
像在平台之上一样补全依赖图、到达链接。此前它们被接受而不起作用。`carrier` 是平台映像的形式,在这样的行上以警告报告
(`platform/carrier`)而不使用。

## 选择平台,或不用平台

第一个给出答案的来源决定目标的平台:

| 来源 | 写法 |
|---|---|
| 命令行 | `--platform openkal-platform@0.24.1`、系列 `--platform openkal-platform@^0.24`、`--platform path:../openkal-platform`、`--platform none` |
| 环境变量 | `MCPP_TARGET_X86_64_OPENKAL_PLATFORM=…` |
| 工程 | `[target.<selector>] platform = "openkal-platform@0.24.0"`,或 `{ path = "…" }` |
| 本机 | `~/.mcpp/config.toml` 中的同一个键 |
| 目标表 | 平台列(`mcpp toolchain list`),其次索引(见下文) |

`platform` 不能写在 `cfg(platform = …)` 选择器下。`none` 只以引擎对该目标的约定构建。

## 宿主图的平台

构建程序与构建运行的工具按本机的约定为本机编译。`[host] platform` 为它们选择一个平台:

```toml
[host]
platform = "openkal-platform@0.24.0"
```

```
        Host platform openkal-platform 0.24.0 (mcpp.toml:2): build programs are x86_64-openkal images run by okrun
```

此后每个构建程序都编译为本机架构的 ok 映像,在 Linux、macOS 与 Windows 上使用同一个工具链,经平台的运行器
运行。平台自己的工具仍以原生方式构建。`--host-platform` 与 `MCPP_HOST_PLATFORM` 对一次运行选择它,
`~/.mcpp/config.toml` 中的 `[host]` 对一台机器选择它。

构建程序的依赖也可以有自己的构建程序。平台以 `sysroot` 陈述其 C 库与 C++ 运行时的预制形式时,它们在每一层都同样
是映像:在构建程序的图中平台只是它的数据(它的 `plugin` 不在那里运行),C 库与运行时取预制形式。没有预制形式的平台,
嵌套的程序按本机约定构建。因此用作宿主图的平台应当在清单中陈述构建它的映像所需的全部,封装步骤包括在内。

**在自己启动映像的系统上**(2026.12.31.2 之后的发布)——此时 mcpp 是系统启动的映像,不经装载器——本机是
`<arch>-openkal`:缺省工具链是 ok 映像平台的工具链,平台的工具取发布的成品而不构建(工具在源码旁写明它的成品,
`okld = { name = "openkal-tools", version = "0.10.5", published = "xim:okld@0.10.9" }`;这样的系统按取得
`[xlings]` 载荷的方式取得它,其他机器构建源码、不读这个键),本机架构的映像直接启动,
不经平台的运行器。mcpp 为构建写出的命令按引号规则分成单词,不经 shell 启动;含 shell 运算符的命令按失败报告并指出
该命令。工程的钩子与环境脚本仍由 shell 解释。这样的系统尚未发布。

## 目标跟随环境

环境声明取包的平台顺序：工程的 `xlings.toml`、`XLINGS_HOME` 中 `XLINGS_ACTIVE_SUBOS` 所指的环境，或 Luban 系统
（xpkg 4.10）：

```toml
[subos]
platforms = ["openkal", "host"]
```

openkal 排在首位时，未陈述目标的构建以 `<arch>-openkal` 为目标（2026.12.31.2 之后的发布），`Target` 行说明来源
（`the environment's order: openkal, linux`）。`--target`、`[build] target`、配置的缺省目标，以及决定目标的工具链
（自带目标的，或像 GCC 那样不能构建 ok 映像的）仍按它们所指的目标构建。宿主工具与构建程序按宿主构建。

### 映像旁的启动器

构建目标为 `<arch>-openkal` 且环境把 openkal 排在首位时，产物目录中每个程序的映像（`hello.oke`）旁有一个以程序名
命名的启动器（`hello`）：即 `mcpp pack` 写出的 POSIX 启动器，经 `PATH` 上找到的平台运行器启动映像，不含本次构建的
任何路径（2026.12.31.2 之后的发布）。产物仍是映像。启动器列入产物记录，`mcpp clean` 删除它，构建不再生成它时它被
移除；`mcpp run` 与 `mcpp test` 不使用它。自行启动映像的宿主不写启动器，Windows 上也不写：不生成 `.cmd`
（SPEC-014 §4.2），而 Windows 启动器是需要另行构建的程序，那里由 `mcpp run` 启动映像。运行器以路径陈述时不写
启动器，构建会说明。

## 宿主上的安排

宿主三元组选用一个平台时,只适用平台的 `[platform.hosted]` 部分:它的工具链与它的层。对 openkal-platform 而言,
即家族的 C 库与 C++ 运行时,位于系统自己的 openkal 实现之上:

```toml
[target.'cfg(any(linux, macos, windows))']
platform = "openkal-platform@0.24.0"
```

Windows 上这一安排对应 GNU ABI 的行(`--target x86_64-windows-gnu`);`[platform.hosted] targets` 之外的
三元组被拒绝,消息给出它所服务的同系统同架构的行。

图中的 C 库(`mcpp:c-abi`)位于 Mach-O 映像链接的最前(2026.11.9.1+)。该格式的加载器在入口之前按链接顺序运行
映像的初始化函数,而 C 库由它自己的一个初始化函数启动;其目标文件在前,C 库便在程序的任何全局构造函数运行之前
就绪,如同 ELF 上 C 运行时的启动目标文件位于程序之前。

## 版本组

`[platform.versions]` 为一个家族列出每个包的一个版本。从 mcpp 2026.11.7.1 起由版本组选择版本:平台是依赖图解析的
第一个包,此后对版本组所列包的每个版本请求,只要其约束容许组中版本,就解析为组中版本,即使索引中有更新的补丁。
openkal 的包之间以兼容范围互相依赖(`openkal-musl = "^0.28.0"`),所以构建链接的就是版本组选定的版本。组中版本
不满足的请求在任何编译之前被拒绝:

```
error: openkal-musl is requested as '^0.27.0' by app, and the platform openkal-platform 0.24.1 is a version group
       that names openkal-musl 0.28.1.
       The group chooses one version of each package of the family for a
       build. Either select the platform release of the version you need
       ([target.<selector>] platform = "openkal-platform@<version>"), or admit 0.28.1 where
       it is requested (openkal-musl = "^0.28.1").
```

只为本机构建的包(工具的)以及从目录或仓库取得的包不受版本组约束。早于 2026.11.7.1 的 mcpp 改为在解析之后检查
版本组;一个家族以一次索引改动整组发布时,两者结果相同。

版本组的版本是它所约束的请求的约束,参与目标的每一次合并*(mcpp 2026.11.19.1+)*。没有版本满足全部请求时,拒绝列出
每一个请求及其请求者,版本组的约束以平台的名字列出。构建程序的请求在目标的请求之后解析,目标已取得的版本满足它时取该
版本:构建程序的 `>=1.0, <2.0` 与版本组的 `=1.1.0` 并存时两者都取 1.1.0,与两者声明的先后无关。构建程序解析自己的
构建依赖(05 —— 依赖),所以只有构建程序使用的包、或目标的版本不满足的请求,不受版本组约束。

**插件与工程的 `build.mcpp` 是两个程序 *(mcpp 2026.11.19.1+)*。** 两者各自解析构建依赖:平台的插件可以用
`mcpp.plugins` 0.26.1,而工程的 `build.mcpp` 用 0.22.1,工程不再抄写平台内部构建工具的版本。`mcpp.lock` 把第二个
版本记为条目 `<名字>+b<摘要>`,并写出 `programs = ["build:<包>@<版本>"]`。

## 内置平台是一个版本

目标表为两个 ok 映像目标选择一个 openkal-platform 版本,即当前 mcpp 验证过的版本:mcpp 2026.11.10.1 为 0.25.0,2026.11.8.1 与 2026.11.9.1 为 0.24.4,2026.11.7.2 为 0.24.3
(2026.11.7.1 选择系列 `^0.24`)。不写平台的工程在任何时候、有无 `mcpp.lock` 都构建同一组版本;锁中记录了另一个版本时,
构建采用默认版本并写出锁中记录的版本。更新的平台不需要新的 mcpp:工程在自己的清单中选择,

```toml
[target.'cfg(os = "openkal")']
platform = "openkal-platform@0.28.0"     # 一个版本,或一个系列:"openkal-platform@^0.28"
```

使用默认平台的构建失败、且已同步的索引中有更新版本时,最后输出一行 `tip:`,写出两个版本与上面这一行。

系列取其中 `[package] mcpp` 下限当前 mcpp 满足的最新版本,并写出因需要更新的引擎而跳过的版本;`mcpp.lock` 记录结果,
之后的构建在系列容许时采用记录的版本。`mcpp update`(或 `mcpp update openkal-platform`)删除这条记录,下一次构建重新
取最新版本。

系列也跳过版本组不容许本次构建某个请求的版本*(mcpp 2026.11.19.1+)*:构建以低于它的系列重新规划,报告写出该版本与
拒绝它的请求,

```
    Platform plat v0.2.0 is not usable by this build: its version group names fam 1.2.0, and proj requests '~1.1.0'
    Platform plat ^0 → v0.1.0 (the newest this build can use)
```

所以平台的新版本改变版本组,不使以系列选择它的工程停止构建。没有可用的版本时构建被拒绝(`platform-version-group`),
消息列出每个版本与拒绝它的请求。精确写出的版本与 `mcpp.lock` 记录的版本按写出的取,其版本组的拒绝即构建的拒绝。

## 索引列出的行(2026.11.17.1+)

内置表中没有平台的行,即引擎不认识的行(如 `x86_64-uefi`)、`planned` 行(如 `i686-linux-musl`),以及内置表持有、
平台列为空而本机没有内置提供者为之服务的行(如 `x86_64-freebsd`,其系统由平台的 sysroot 提供),采用索引条目中
列出它的平台:

```lua
package = {
    namespace     = "mcpplibs",
    name          = "openkal-platform",
    platform_rows = { "x86_64-uefi", "i686-dos-musl", "i686-linux-musl", "i686-openkal" },
    -- ...
}
```

`mcpp build --target x86_64-uefi` 因此不需要 `mcpp.toml` 中的任何一行。行以系列(`openkal-platform@*`)选择平台包,
版本的选择、锁定与更新同上,报告的来源为 `index`。工程自己的 `[target.<selector>] platform` 仍然在前,工程自己的
`[indices]` 先于共享的索引。这份列表由索引的工具从平台的清单生成;2026.11.17.1 之前的引擎忽略它。

本地索引副本没有列出、否则会被拒绝的行(引擎不认识的行,或 `planned` 行),与依赖一样是一次索引未命中
*(2026.11.19.1 起,mcpp#967)*:按同样的控制(`--offline`、`[index] auto_refresh`、去抖、每条命令至多一次同步,
见 [05](05-dependencies.md))刷新一次索引,再读平台列。随后的拒绝写出索引是否已刷新及未刷新的原因。此前,在本地
副本取得之后才列入的行被拒绝为未知目标,直到 `mcpp index update`。

没有平台也能构建的请求不被拒绝,它的平台列未命中不刷新索引 *(2026.11.22.1 起,mcpp#996)*:`[target.<triple>]` 段定义的
自定义三元组,命名了工具链(`[target.<row>] toolchain`、`--toolchain`)的 `planned` 行,以及表以 `platform = "none"`
回答的请求;后者与 `--platform none` 一样结束查询。前两者仍读平台列。此前,这样的构建每隔超过去抖时长就刷新一次索引。

## 编写平台包

平台包是带 `[platform]` 段的包。openkal-platform 的节选:

```toml
[package]
namespace = "mcpplibs"
name      = "openkal-platform"
version   = "0.24.0"
mcpp      = ">=2026.11.3.1"

[platform]
targets   = ["x86_64-openkal", "aarch64-openkal"]
toolchain = "llvm@23.1.3"
runner    = {
    cmd   = ["okrun", "{}"],
    argv0 = ["--argv0={}"],
    host  = "same-arch",
    hosts = ["linux-x86_64", "linux-aarch64", "macos-aarch64", "windows-x86_64"],
}
carrier   = { package = "openkal-run@0.5.0", section = ".oke", main = "carrier/main.cpp" }
plugin    = "build.mcpp"

[platform.layers]
compiler-runtime = "openkal-llvm-runtime@0.19.0"
"c++-abi"        = "openkal-llvm-runtime@0.19.0"
c-abi            = {
    name             = "openkal-musl",
    version          = "0.28.0",
    default-features = false,
    features         = ["posix", "malloc-mimalloc"],
}

[platform.tools]
okld  = "openkal-tools@0.5.0"
okprof = "openkal-tools@0.5.0"
okrun = "openkal-tools@0.5.0"

[platform.build]
cxxflags = ["-fPIC", "-femulated-tls", "-fvisibility=hidden", "-fasynchronous-unwind-tables", "-Xclang", "-fstack-clash-protection", "-ffunction-sections", "-fdata-sections", "-fno-omit-frame-pointer", "-mno-omit-leaf-frame-pointer", "-fstack-protector-strong", "-mstack-protector-guard=global", "-ftrivial-auto-var-init=zero", "-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST"]

[platform.build.'cfg(arch = "aarch64")']
cxxflags = ["-ffixed-x18", "-mno-outline-atomics", "-mbranch-protection=pac-ret+bti"]

[platform.link]
driver = "lld"
start  = "ok_main"
flags  = ["-shared", "-z", "max-page-size=65536", "-z", "pack-relative-relocs", "-z", "now", "-z", "noexecstack", "--hash-style=both", "--gc-sections", "--icf=safe", "--eh-frame-hdr", "--build-id=sha1", "--emit-relocs", "-mllvm", "-emulated-tls"]
inputs = [{ from = ["okld", "note-source"], as = "ok-notes.S" }]
exe    = "{name}.oke"
shared = "lib{name}.okso"
seal   = [["okld", "note", "{}"], ["okld", "place", "{}"], ["okld", "check", "{}", "--with", "{needed}"]]
```

- **程序写名字,不写位置。** `inputs` 与 `seal` 中的 `okld` 依次在图为本机构建的程序、声明的载荷、`PATH` 中查找。
- **工具链的程序以角色指名。** 封装步骤中的 `{tool:<role>}` 是目标工具链的程序:`cc`、`cxx`、`ld`、`ar`、`rc`、
  `as`、`mt`(`mcpp::tool()` 的角色)、`ranlib`、`nm`、`objcopy`、`strip`,或 LLVM 工具链的二进制工具
  `llvm-<工具>`,例如 `["{tool:llvm-objcopy}", "--strip-debug", "{}"]`。不是角色的名字被拒绝;工具链没有该程序时,
  构建在链接之前被拒绝。
- **`{}` 是产物。** 封装步骤中的 `{needed}` 展开为产物所需的共享映像;它前面的 `--with` 在每个映像前重复。
- **封装步骤失败时不发布。** 上一次成功构建发布的产物保留原位。
- **直接链接接受依赖的陈述**（2026.12.26.1+）。`driver = "lld"` 时，依赖的 `[build] ldflags`（`-Wl,` 写作它携带的
  词）、`link_library_dirs` 与 `libraries` 进入 `ld.lld` 的命令行。不写运行时搜索路径。
- **按名陈述的库要有来源**（2026.12.31.2 之后的发布）。这样链接的产物没有系统库。依赖图的 C 库包含的名称（musl 的
  `m`、`pthread`、`dl`、`rt` 等，以及 C 库的包以 `[c-abi-link]` 陈述的名称）已被回应，链接命令行不写任何词。其余名称应是
  构建持有的某个目录中的文件、本次构建的动作产生的文件，或依赖图中某个包的库目标。否则构建在链接之前被拒绝
  （`library-not-at-hand`），并指名陈述它的包：依赖提供它的包，或只在有它的系统上陈述它
  （`[target.'cfg(not(os = "openkal"))'.build]`）。
- **`ldflags` 中编译器驱动的词**（2026.12.31.2 之后的发布）。`ld.lld` 由平台直接调用，因此 `-Wl,` 展开，`-pthread` 写作
  `-lpthread`（按 C 库包含的名称回应），`-rdynamic` 写作 `--export-dynamic`。只指挥驱动或其编译器的词（`-fuse-ld=`、
  `-flto*`、`-fPIC`、`-fno-*`、`-fstack-*`、`-fvisibility*`、`-march=`、`-std=`、`-stdlib=`、警告等）不写入链接。要求
  一个库、一个运行时或一种需要驱动才能给出的链接形式的词（`-fopenmp`、`-fsanitize*`、`-fprofile*`、`-static-libgcc`、
  `-rtlib=`、`-m32`、`--target=` 等）使构建在链接之前被拒绝（`driver-word-in-link`），并指名陈述它的包。`-Wl,` 与
  `-Xlinker` 携带的词是链接器的词（SPEC-013 §9.2）。
- **依赖包携带的映像**（2026.12.26.1+）。依赖的链接陈述所指名、后缀为 `shared` 的共享映像属于 `{needed}`；
  `driver = "lld"` 时它同时放置在程序旁。
- **`-fvisibility=hidden` 下的导出**（2026.12.26.1+）。ELF 共享库的导出表由其包的目标文件生成：库以缺省可见性标注的
  定义；没有标注时，它自己的全部定义（不含 C++ 运行时的名字）。`exports` 模式收窄它。LTO 下这些包不以 LTO 编译。链接
  命令指名版本脚本（`--version-script`）的库自己陈述导出表，引擎不再生成。
- **供本机程序使用的接口**（2026.12.26.1+）。`interface = ["openkal-interface", "{request}"]` 指明一个程序：
  为该平台打包库时，由它生成 Linux、macOS 与 Windows 的程序为使用其映像而编译的内容
  （[12](12-binary-distribution.md)；SPEC-014 §6.1）。`{request}` 为请求文件的路径。该程序与其他程序一样在
  `[platform.tools]` 中指明，只在打包库时构建。
- **已封装的映像不剥离**（2026.12.26.1+）。`mcpp pack` 剥离链接器写出的产物再封装；`--no-strip` 打包构建出的映像。
- **`soname` 与 `shared`。** `shared` 使用其他后缀时，ELF `.so` 形式的 `soname` 不使用，构建写出提示（`build/soname`）。
- **随依赖图而变的部分写成代码。** `plugin = "build.mcpp"` 在平台阶段运行(`mcpp::phase()` 为 `"platform"`),
  可以陈述标志、链接字段与运行器(`mcpp::link_driver`、`mcpp::link_input_from`、`mcpp::artifact_name`、
  `mcpp::seal`、`mcpp::run_host`);其他指令被拒绝,平台提供的包格式除外(`pack-format` 与 `artifact`
  action,例如由暂存树生成 `okb`)。板级支持包的构建程序在构建阶段陈述同样的字段
  ([34](34-authoring-a-bsp.md))。
- **只有打包需要的程序加以声明。** `plugin_phases = ["pack"]` 使平台的构建程序只在 `mcpp pack` 的准备中运行,其他构建
  既不编译也不运行它;`"build"` 是其余的每一次准备,不写该键时每次构建都运行。声明该键的平台同时声明
  `[package] mcpp`:不认识该键的 mcpp 每次构建都运行它。
- **载体的入口读取它携带的内容。** mcpp 把携带的字节放在 `mcpp_carried_begin` 与 `mcpp_carried_end` 之间
  (入口的名字在 `mcpp_carried_name`):程序为 self-contained 树的运行器时不携带任何内容,运行其第一个参数所指的映像;
  或映像本身;或映像引用其他映像时的单文件所携带的全部映像的一个 stored zip(`PK\x03\x04`,每个映像对齐到
  64 KiB)([SPEC-013](../specs/platforms.md) §11)。

开发期间,工程以 `--platform path:<dir>` 或 `platform = { path = "<dir>" }` 选择工作树。在平台包中执行
`mcpp test` 而不给 `--target` 时,以该包为平台为其每个 `targets` 构建测试,运行本机架构的那些与给出了执行宿主的
那些(2026.10.29.1+),其余报告为已构建、未运行。

## 定义目标与提供者（2026.11.9.1+）

平台可以服务内置行未命名的系统。`[[platform.define]]` 陈述行，`[[platform.provider]]` 陈述服务它的提供者：

```toml
[[platform.define]]
triple        = "x86_64-haiku"
clang-triple  = "x86_64-unknown-haiku"
object-format = "elf"
family        = "unix"
execution     = "haiku"            # 其程序运行的系统

[[platform.provider]]
serves   = ["x86_64-haiku"]        # 模式：`*` 代表任一段
priority = 100
hosted   = true                    # C 环境有 `main`
```

选中该平台（`[target.x86_64-haiku] platform = {...}` 或 `--platform`）后，`--target x86_64-haiku` 构建到
`target/x86_64-haiku/`，`cfg(os = "haiku")` 成立（2026.11.10.2 起 `cfg(haiku)` 亦成立，`cfg(unix)` 由行的 `family` 决定）；程序的系统不是本机时，在运行器陈述运行方式之前为「已构建、
未运行」（docs/41）。行的机器描述属于平台：机器与内置行不同的目标是另一行。`[platform]` 与 `[platform.hosted]` 仍是
提供者的两种简写。

按行的字面成分写出的选择器为它命中的每一行选择平台，即使该行只由平台定义：行被定义之前，`cfg(...)` 按三元组的写法
（`<arch>-<os>[-<env>]`）求值，于是一张表可服务多行（2026.11.17.1 起）：

```toml
[target.'cfg(any(os = "netbsd", os = "openbsd"))']
platform = { path = "../platforms" }
```

**行的附带文件与异常模型（2026.11.16.1+）。** `companions = [".wasm"]` 指链接可能在程序旁写出、以程序命名的文件：每次链接前
删除，链接写出时被暂存，未写出不是错误。`exceptions` 是工程未陈述 `[target.<sel>.abi] exceptions` 时该行构建的异常模型，
为 `"wasm"` 时 long-jump 模型亦为 `"wasm"`（内置的 `wasm32-emscripten` 行为 `"wasm"`）。`exe-suffix-fixed = true`
（2026.11.17.1+）陈述行的可执行文件后缀是加载其程序的一部分：名字模板（`artifact_name("exe", "{name}")`、`link.exe`）
只决定后缀之前的部分，名字以该后缀结尾且只出现一次。内置的 `wasm32-emscripten` 行陈述它，所以命名为 `{name}` 的程序
仍是 `app.wasm` 旁的 `app.js`。`link-without-main`（2026.11.20.1+）给出没有程序起点的可执行映像（`main = false`，见 04 的
`main = false`）的链接词；未陈述它的行拒绝其可执行映像的 `main = false`。内置的 `wasm32-emscripten` 行为 `["--no-entry"]`。
`dlopen-static-tls`（2026.11.27.1+）是该行的加载器从静态 TLS 块中为以 `dlopen` 加载、其对象使用 initial-exec 模型
（`DF_STATIC_TLS`）的映像提供的字节数：超过它的共享映像在链接之后被报告，精确 `exports` 表明宿主按名字加载它时被拒绝。
未陈述的行不检查；内置的 glibc 行为 512。机器只在执行关系表陈述时运行另一架构的程序（`[[platform.executes]]`，
SPEC-016 §2.4）；此时 `same-arch` 的 runner 为产物的架构构建，在本机启动，前提是它的 `hosts` 陈述了这个宿主对或什么也没陈述
（2026.12.20.1；否则产物已构建、未运行）。

**运行器的 `argv0`（自 2026.12.20.1 起）。** 告诉产物它被启动时的名字的词，`{}` 为该名字：`argv0 = ["--argv0={}"]`。包的启动器把它们放在
运行器的程序之后，填入启动器自己被启动时的名字，因而按名字分派的程序（多入口程序、包管理器的 shim）可以经启动器的链接
运行（[10](10-pack-and-release.md)）。它们属于命令：替换 `cmd` 的陈述同时替换它们。

**运行器的 `package` 与 `floor`（自 2026.12.24.1 起）。** 机器从哪个包取得运行器，以及回答一个产物需要它的哪个版本的命令：
`package = "xim:okrun", floor = ["okld", "inspect", "{}"]`。`floor` 的程序是 `[platform.tools]` 的一项，`{}` 为产物；回答中以
运行器程序名开头的一行写有 `>=<版本>`，任何版本都能运行该产物时为其他的词。`mcpp pack` 对每个映像询问，把最高者写入包的描述
与索引条目（[10](10-pack-and-release.md)）。它们与 `argv0` 一样属于命令。

**定义的行与内置行同一读法（2026.11.10.1+）。** 它的 `march`、`mabi`、`code-model` 与 `flags` 进入该目标的
每个编译，包括 `std` 模块，`link-emulation` 进入 `ld.lld` 链接（`mcpp why flags` 标为 `row`）；每一项单独写出即生效，`flags` 的一项
是命令的一个词，含空格时亦然（2026.12.31.2+）；工具链载荷为其自身宿主构建的东西——libc++ 头文件、运行时目录、宿主的 `-L` 与 RPATH——不进入该行；本机加载器的
闭包与符号检查只在该行的执行系统为本机时进行。没有内置提供者服务的内置行同样如此。

**内置行已命名的系统由平台服务，而非定义（2026.11.10.1+）。** FreeBSD 的行是内置的（`x86_64-freebsd`、`aarch64-freebsd`）；
服务它们的平台为每个身份陈述提供者与基座，再次定义它们是错误。提供者的 `sysroot`（包，或相对平台清单的
`{ path = "<目录>" }`）是该身份的基座，先于平台自己的 `sysroot`：

```toml
[platform]
toolchain = "llvm@23.1.3"

[[platform.provider]]
serves  = ["x86_64-freebsd"]
sysroot = "xim:x86_64-freebsd-sysroot@14.5"     # 基座包（[22](22-target-side.md)）
hosted  = true

[[platform.provider]]
serves  = ["aarch64-freebsd"]
sysroot = "xim:aarch64-freebsd-sysroot@14.5"
hosted  = true

[platform.build]
ldflags = ["-pthread"]

[platform.link]
driver = "compiler"
```

**`[platform.link] flags` 是给 ld.lld 的词（2026.11.10.1+）。** `driver` 为 `"compiler"` 的平台不把它们交给任何程序，构建
会说明这一点，并指名 `[platform.build] ldflags`——后者的词进入编译器的链接。

**提供者陈述其产物怎样启动，以及一个系统叫什么（2026.11.12.1+）。** 提供者条目的三个键与一张表：

```toml
[[platform.provider]]
serves         = ["x86_64-haiku"]
tier           = "preview"                       # 这一安排的档位；未写时为行的档位
system-headers = "xim:haiku-headers@1.0"         # 系统自身接口的头文件，供对它们编译的步骤读取
runner         = { cmd = ["dirun", "--profile", "{pkg:haiku-disk-image}/dirun.toml", "--", "{}"],
                   hosts = ["linux-x86_64", "macos-aarch64"],
                   requires = ["xim:dirun@0.2.0", "xim:haiku-disk-image@1.0"] }

[[platform.system]]
name  = "haiku"
uname = "Haiku"                                  # `uname -s` 在该系统上的回答
```

**对象格式与文件名（2026.11.18.1+）。** 行的 `object-format`、`exe-suffix`、`shared-suffix` 按三级读取，先陈述者生效：行，
行的系统（`[[platform.system]]` 接受同样三个键，陈述其各行共有的值），对象格式的约定。内置行经同一读法，其陈述是内置表
中的数据；构建机器的命名不为任何行作答，因此一个目标在每种宿主上是同一组文件名。

| 格式 | 程序 | 静态库 | 共享库 |
|---|---|---|---|
| `elf`（两者都未陈述格式时） | 无后缀 | `lib<name>.a` | `.so` |
| `mach-o` | 无后缀 | `lib<name>.a` | `.dylib` |
| `pe` | `.exe` | `lib<name>.a`；env 为 `msvc` 时 `<name>.lib` | `.dll`，带导入库 |
| `coff` | 无后缀 | `lib<name>.a` | `.so` |
| `wasm` | 无后缀 | `lib<name>.a` | 不支持 |

程序取其他后缀的行陈述它（`exe-suffix = ".efi"`）。未陈述 `object-format` 的行取其系统的，再取 ELF。

提供者的 `runner` 是运行器陈述的最低一级：构建程序的、本机 `config.toml` 的、项目的
`[target.<selector>] runner` 与 `MCPP_TARGET_<TRIPLE>_RUNNER` 依次替换它。平台自己的 `runner` 属于 `[platform] targets`，
不替换它（2026.11.13.1）：提供者陈述它所服务的身份的运行器、链接（`link`）与基座（`sysroot`），`base = "platform"` 与
`base = "none"` 相同，因此一个平台可以陈述约定不同的行（openkal 平台的 ok 镜像与 `x86_64-uefi`）。`hosts` 是该运行器所在的宿主（未写为任一宿主）。
模板中 `{}` 是产物，`{sysroot}` 是产物链接时所用的基座，`{pkg:<name>}` 是 `requires` 中该名字的包的根；模板的程序先在
`requires` 的包中查找，再查 `PATH`。`requires` 的包由第一次需要它们的 `mcpp run` 或 `mcpp test` 安装，构建不安装。

`[platform.tools]` 为构建机器构建，构建只准备它的行所带的工具（2026.11.13.1）。`base = "none"` 的提供者带它自己的链接、
封装（seal）与运行器所指名的工具；其余的行带全部工具，只由这类提供者指名的工具除外。因此 openkal 平台的 DOS 行
（`i686-dos-musl`，其封装为 `okdos`）只构建 `okdos`，其 ok 镜像不构建它。

一条提供者条目陈述一种载荷安排：原生安排与交叉安排是两条条目，各有自己的 `hosts`、基座与优先级。新增的条目不改变
此前已有回答的请求，所以它以低于现有 `<arch>-<os>` 回答的优先级进入
（[SPEC-016 §4](../specs/targets-and-providers.md)）。

陈述了 `uname` 的系统可进入每个系统一个程序的单文件（`mcpp pack --pkg-format single-file`）；未陈述的系统，其程序是
文件开头的 PE。加载器读取程序资源节的系统陈述 `resources = true`（内置的 `windows` 条目）：工程的 `[resources]` 编入其行的
程序，不编入另一系统加载的 PE 映像，如 UEFI 应用（2026.11.16.1）。运行器为多个系统构建的平台，陈述各自的身份：

```toml
[platform]
runner = { cmd = ["okrun", "{}"], hosts = ["linux-x86_64", "freebsd-x86_64"],
           built-as = { "freebsd-x86_64" = "x86_64-freebsd-musl" } }
```

`mcpp pack --systems all` 取表中的全部系统，没有程序可构建的对写为未覆盖。

`mcpp new <名> --template platform` 生成一个定义 `<arch>-<名>` 的平台包。读取平台清单时按行检查其语句：定义内置行、
同一行定义两次是错误，无论平台在何处被读取；不服务任何行的提供者、以同一优先级服务同一身份的两个提供者是平台自身构建的
警告。`mcpp why platform` 列出平台定义的行与所服务的身份，各附提供者与优先级：在平台目录中是其自身，在项目中是其目标所选
的平台（`--target`；`--format json`）。

### 工具链对应的包（2026.12.20.1+）

提供者以族与版本写出工具链（`toolchain = "gcc@17.0.0-2026.12.19"`）；它在某宿主上为某行是索引中的哪个包，由工具链载荷条目
决定。平台以引擎数据表的键陈述自己的条目（[20 —— 工具链](20-toolchains.md)）：

```toml
[[platform.payload]]
name       = "toy-mingw-gcc"            # 索引中的包
family     = "gcc"                      # gcc、llvm 或 msvc
serves     = ["aarch64-windows-gnu"]    # 它作为该族工具链服务的行
hosts      = ["linux-aarch64"]          # 它运行的机器；未写为任一机器
frontends  = ["aarch64-w64-mingw32-g++"]
builds-for = "aarch64-windows-gnu"      # 写出其名字的请求所构建的目标
```

`name`、`family`、`serves` 与 `frontends` 必须写出；`aliases`、`frontend-dir` 与 `family-version` 与引擎的数据表相同。
选择了该平台的构建先询问它的条目，再询问内置条目：平台是包这一档，高于引擎的数据，而内置表以服务任一行的条目结尾。
没有选择该平台时，内置表的回答不变。选择了该平台而包未安装时，`--offline` 拒绝该构建，并指名该包
（`toy-mingw-gcc@17.0.0-2026.12.19`）。

## 查看一个配置

```sh
mcpp self env --target x86_64-openkal                 # toolchain, platform, tools, runner, and why runs are refused here
mcpp self env --target x86_64-openkal --format json
mcpp self env --host                                  # the host graph, its runner and tools once its build programs were built
mcpp toolchain list                                   # the PLATFORM column
mcpp toolchain install --target x86_64-openkal        # fetch and build what the target needs
```

`--message-format json` 在 `plan` 事件与 `result.json` 中给出 `platform` 与 `hostPlatform`
([50](50-machine-output.md))。

## 拒绝

| 原因 | 条件 | 出路 |
|---|---|---|
| `platform-not-a-platform` | 所选的包没有 `[platform]` | 选择一个平台包,或 `none` |
| `platform-target-unserved` | 平台不服务该三元组 | 为它的某个 `targets` 构建,或为消息给出的宿主行构建 |
| `platform-tool-absent` | 链接或封装要运行的程序既未构建、也未找到 | 在 `[target.'cfg(platform = "…")'.tools]` 下写出构建它的包 |
| `platform-version-group` | 家族中某个包的另一个版本在图中,或系列中没有版本容许本次构建的请求 | 选择携带该版本的平台版本,或钉住版本组中的版本 |
| `platform-phase-directive` | 插件陈述了平台阶段不接受的指令 | 改由包自己的构建程序陈述 |
| `lld-required-absent` | 平台以 `ld.lld` 链接,而工具链没有它 | 使用平台的工具链 |

## 当前边界

- 一个平台的每个字段只有一个值;随架构不同的字段只有标志可以写在 `[platform.build.'cfg(arch = "…")']` 下。
- 宿主图的平台按一次运行或一个工程选择;缺省为宿主约定。
- `[host]` 只接受 `platform`。
