# SPEC-014:打包与分发

| 项 | 值 |
|---|---|
| 规范编号 | SPEC-014 |
| 标题 | 打包与分发:链接、闭包、容器三个维度与构建腿,腿的合并,暂存树与包元数据,运行覆盖、单文件、容器列表、签名、压缩、合并与分发描述 |
| 状态 | 评审中 v2.25 |
| 版本 | 2.25 |
| 最后修改 | 2027-01-01 |
| 对应实现 | mcpp >= 2026.10.31.1;v2.2 条款 mcpp >= 2026.11.10.1;v2.3 条款 mcpp >= 2026.11.12.1;v2.4 条款 mcpp >= 2026.11.13.1;v2.5 条款 mcpp >= 2026.11.16.1;v2.6 条款 mcpp >= 2026.11.17.1;v2.7 条款 mcpp >= 2026.11.23.1;v2.8 条款 mcpp >= 2026.11.24.1;v2.9 条款(§2.2 `descriptions`、§8.1)mcpp >= 2026.12.4.1;v2.10 条款(§2.1 详细构建输出)mcpp >= 2026.12.7.1;v2.11 条款(§4.5.1 库包许可证、§6 库目标提供者、§8.1 暂存与描述形状、§9 库包机器输出)mcpp >= 2026.12.18.1;v2.12 条款(§4.3 启动名、§4.5 `launch.argv0`)mcpp >= 2026.12.20.1;v2.13 条款(§3 暂存的复制)mcpp >= 2026.12.22.1;v2.14 条款(§1.4 `dir` 的 `-o`)mcpp >= 2026.12.22.2;v2.16 条款(§4.8 库包的清单与检查)mcpp >= 2026.12.26.1;v2.18 条款(§1.1 库的形式、§1.4 库的腿、§4.8 腿的目录)mcpp >= 2026.12.26.1;v2.19 条款(§2.1 `--from`、§4.8 对使用方的要求、§4.9)mcpp >= 2026.12.26.1;v2.20 条款(§1.1 两种形式的缺省、§4.10、§6.1)mcpp >= 2026.12.26.1;v2.21 条款(§4.6 库包、§8.1 `--name`)mcpp >= 2026.12.26.1;v2.22 条款(§4.6、§4.8、§4.9 按腿陈述)mcpp >= 2026.12.26.1;v2.23 条款(§4.9 位置相关代码)mcpp >= 2026.12.27.1;v2.24 条款(§8.1 归档的内容与模块清单)mcpp >= 2026.12.31.1;v2.25 条款(§8 树条目的 `openkal` 表)mcpp 2026.12.31.2 之后的发布 |
| 相关设计文档 | `.agents/docs/2026-11-15-ecosystem-gap-supplement-design.md`(§5)、`.agents/docs/2026-10-30-ecosystem-part2-ide-and-language-service-design.md`(§19.6)、`.agents/docs/2026-10-29-ecosystem-target-sets-packaging-and-editors-design.md`(§4、§13)、`.agents/docs/2026-10-28-platforms-part2-packaging-and-distribution-design.md`(§2–§7、§14)、`.agents/docs/2026-10-28-platforms-design.md`(§4.7)、`.agents/docs/2026-10-29-openkal-run-test-pack-design.md`(§2.2、§2.6)、`.agents/docs/2026-12-30-modules-through-cps-design.md` |
| 相关 issue | mcpp#847、mcpp#849、mcpp#860 |
| 相关规范 | [SPEC-007](build-plugins.md)(包格式提供者、artifact action)、[SPEC-011](concurrency.md)(原子发布)、[SPEC-013](platforms.md)(平台、运行器、载体)、[SPEC-015](target-sets.md)(目标集合与腿) |
| 使用文档 | [10 —— 发布打包](../zh/10-pack-and-release.md) |

用语按 RFC 2119:**必须 / 禁止**为强制,**应当**为建议,**可以**为可选。

## 0. 范围

本规范规定 `mcpp pack` 为一个**程序**目标产出可分发物的模型、管线、暂存树、包元数据、容器与接口,以及
`mcpp run --pkg-format` 与 `mcpp emit xpkg` 读取的部分。它也规定库目标(`lib`、`shared`)的打包:暂存树(§4.5.1、§6)、
交给包格式提供者的规则(§6)、分发描述(§8.1)与机器输出(§9)。消费与安装库的具体布局(docs/12、`dist-*` 插件)不在
本规范内,但库暂存树及提供者重装它的义务(§6、§8.1)是其输入契约。

ok 映像是 x86_64 与 aarch64 上位置无关的 ELF,只导入 `kal_*`,运行时需要加载器发布的可执行内存(SPEC-013 §14);
平台的树(§4.2)、okb 与映像的单文件只装 ok 映像。Web 经 `wasm32-emscripten` 目标到达,其包为 WebAssembly 的同名文件族
(§4.1),发布为页面经 `dist-web` 提供者(§6);以 openkal API 写的代码经 openkal-emscripten 到达 Web。

## 1. 模型:三个维度与构建腿

一次打包的选择由三个正交维度与一组构建腿组成,每个维度回答一个问题:

| 维度 | 选项 | 回答的问题 | 归属 |
|---|---|---|---|
| 链接 `--linkage` | `static`、`shared` | 库在程序里,还是在程序旁边 | 程序属性 |
| 闭包 `--mode` | `system`、`vendored`、`self-contained` | 运行的机器要提供什么 | 打包属性 |
| 容器 `--pkg-format` | `dir`、`tar`、`zip`、`single-file`、`polyglot`,提供者的格式,或一棵树的容器列表(§5.4) | 交付成什么 | 打包属性 |
| 腿 `--target`(可重复) | 目标或目标集合(SPEC-015) | 一次打包覆盖哪些目标 | 打包属性 |
| 系统 `--systems` | `<os>`、`<os>-<arch>`、`all` | 自带的运行器与单文件为哪些系统而做 | 打包属性 |

### 1.1 链接

`--linkage`(未给出时取 `[pack] linkage`)是这次打包的构建的依赖链接,优先于 `[build] dependency_linkage`
与构建配置中的值;都未给出时每个库按它自己的声明链接,包元数据记为 `declared`。原生 Linux 目标上 `static`
选择 `<arch>-linux-musl` 行:未给出目标且工程没有 `[build] target` 时为本机架构的 musl 行,`--target` 的 `-linux-gnu`
目标换成对应的 musl 行,工程自己的 `[build] target` 照原样打包;全静态程序不论 `--mode` 为何都整体打包;
openkal 目标上 `static` 为一个 `.oke`、无 `.okso`,`shared` 为 `.oke` 加其所需的 `.okso`。

**库目标(mcpp >= 2026.12.26.1)。** `--linkage` 与 `[pack] linkage`(字符串或列表)陈述库包的形式:`static`、`shared` 或
两者(`static,shared`);未陈述时为目标的 `kind`。`lib` 目标可以写成共享库;`shared` 目标没有静态形式,**必须**拒绝。
平台指明接口程序(§6.1)、且运行时有一个进程只持有一份的形式的目标,未陈述形式的 `lib` 目标**必须**写出两种:该目标的程序链接其中
任一种,本机程序经由接口使用共享的一种。提供者的格式只接受一次构建的树,此时为 `kind` 的一种。
musl 行的替换只属于程序。一个程序只有一种链接:命令行命名两种时**必须**拒绝,`[pack] linkage` 命名两种时程序按工程的
陈述链接并写出说明。

### 1.2 闭包

| 模式 | 原生目标:包携带 | openkal 目标:包携带 | 运行的机器提供 |
|---|---|---|---|
| `system` | 程序 | 映像 | 全部共享库;openkal 上为加载器与映像所需的 `.okso` |
| `vendored`(缺省) | 程序与非系统共享库 | 映像与其 `.okso` | C 库、C++ 运行时与加载器;openkal 上为加载器 |
| `self-contained` | 程序、全部共享库、C 与 C++ 运行时、加载器 | 映像、`.okso` 与 `--systems` 的每个系统 × 腿的每个架构的运行器(载体的运行器形式,SPEC-013 §11;§4.4),腿数不论 | 无 |

`bundle-project` 与 `bundle-all` 是 `vendored` 与 `self-contained` 的永久别名。

**基座包提供已构建运行时的 openkal 程序**(SPEC-002 §2.5;mcpp >= 2026.12.26.1)。使用其动态形式的包按模式携带该运行时:

- `system` 不携带,由运行的机器提供;
- `vendored` 与 `self-contained` 携带一份。携带的一份由静态形式重新链接:整份归档参与链接,只导出这些映像所导入的名称,
  以及它们定义、运行时也提供的名称(程序替换的 `malloc`、`operator new` 等),版本节点与动态形式相同,导出名称不可达的
  部分丢弃;它只供该包中的映像使用。归档中的定义是隐藏的,链接前由该工具链的 `objcopy`
  (`--set-symbols-visibility`)按动态形式给出的可见性恢复这些名称。
- 下列情形携带完整的动态形式:有映像打开其他映像(导入 `oki_open`、`oki_open_bytes`),或重新链接的结果仍导入它们
  (程序经运行时打开映像,如 `dlopen`);工具链没有能恢复可见性的 `objcopy`、静态形式链接失败,或结果缺少映像所需的某个
  名称或版本。后三种情形 `mcpp pack` 写出一行原因。
- 携带时 `mcpp-package.json` 的 `runtime` 记该运行时的包与版本。

`--mode static` 是 `--linkage static --mode self-contained` 的简写:原生目标上为全静态程序;openkal 目标上为每个架构
一个静态 `.oke` 加运行器的树。把映像嵌入一个程序(载体携带映像,SPEC-013 §11 的 M3)只属于单文件(§5.2):
`--linkage static --pkg-format single-file`。

**另一系统的产物(v2.2)。** 行的执行系统不是本机系统时(SPEC-016 §6),闭包**必须**从产物文件读取(ELF 的
`DT_NEEDED`),**禁止**运行本机加载器:本构建产出、位于程序旁(`bin`、`../lib`)的库随包携带,其余名字属于目标系统,
记为平台需求。C 库由平台或基座包描述的行支持全静态链接。

**部署的对象(v2.7)。** 构建放在程序旁的文件(`[runtime] deploy`、`deploy_files`、构建程序的 `mcpp::deploy`)中,
程序自身格式与机器的对象(由文件内容判定,不由文件名)**必须**与程序一样作为闭包的根,其需求按程序的规则解析、按同一
模式携带:本机的 ELF 上,共享对象**必须**预装入程序的装载器追踪,使其名字在程序的进程中解析,部署的程序与程序一样追踪,
携带的库位于 `lib/`,对象的搜索路径改为相对其暂存位置的 `lib/`;另一系统的 ELF 读取其 `DT_NEEDED`;PE 读取其导入表,
库放在程序旁;Mach-O 读取其装载命令,`@rpath` 先经自身的 rpath、再经程序的;Android 在该腿的目录中解析。没有装载器的
程序不是其部署对象的装载者,这些对象不作为根。无法交给装载器追踪的对象(其路径含 `LD_PRELOAD` 的分隔符,或装载器拒绝
装载)**必须**写出其名字与原因,闭包记为不完整。

**静态的核对(v2.2)。** `--mode static` 的原生程序**必须**以全静态方式链接;打包前读取产物文件,带解释器或共享库需求的
程序**必须**被拒绝并写出其需求,不以 `-static` 的名字打包。

`[pack] default_mode` 接受规范名 `system`、`vendored`、`self-contained`、`static` 与别名 `bundle-project`、`bundle-all`。

### 1.3 容器

| 值 | 产物 |
|---|---|
| `dir` | 暂存树本身 |
| `tar` | 一个归档,单一顶层目录与归档同名;缺省压缩为 gzip(§5.1) |
| `zip` | 一个 ZIP 归档,单一顶层目录;条目以 DEFLATE 压缩,`--compress none` 时存储(§5.1) |
| `single-file` | 一个可执行文件(§5.2) |
| `polyglot` | 映像的各系统单文件组装成的一个文件(§5.3) |
| 其他名字 | 依赖图中的提供者以 `pack-format` 声明的格式(§6) |
| 逗号分隔的列表 | 同一棵暂存树的各个容器,依次写出(§5.4) |

未给出 `--pkg-format` 与 `[pack] format` 时,容器取 `-o` 所命名文件的归档扩展名(`.zip`、`.tar`、`.tar.gz`、`.tgz`、`.tar.zst`、
`.tar.xz`;mcpp >= 2026.12.26.1),`--compress` 与 `[pack] compress` 也未给出时压缩同样取自它;名字没有这样的扩展名时,
Windows(PE)程序的容器为 `zip`,其余为 `tar`。显式给出的 `tar` 在任何目标上都写 tar。`[pack] format` 为字符串或列表。

### 1.4 构建腿与腿的合并

一次打包的腿为每个 `--target`,未给出时为 `[pack] targets`,都未给出时为构建的目标(`[build] target`,否则本机);
目标集合(`openkal`、`linux-musl`)按 SPEC-015 展开为目标表中所选平台的行。平台不放大腿:打包的腿只是命令所命名的。
其余的腿逐条规划、一起构建(SPEC-015 §3),在暂存之前完成。

**库的腿(mcpp >= 2026.12.26.1)。** 库包的一次构建是目标、工具链与形式的一个组合。工具链为每个 `--toolchain`,未给出时
为 `[pack] toolchains`(环境变量 `MCPP_TOOLCHAIN` 在其上),都没有时为构建的工具链。同一三元组上两个工具链用同一种 C++
标准库时,使用方无法在两者之间选择,**必须**在构建之前拒绝,并指出其中版本较低的一个。程序由一个工具链构建:命令行给出
多个 `--toolchain` 时拒绝,`[pack] toolchains` 列出多个时忽略并写出说明。

**共享腿所用的库(mcpp >= 2026.12.26.1)。** 平台指明接口程序的目标上,`lib` 目标写成的共享库与 `--from` 制作的包的共享库以
包能够指名的依赖(§4.8)及其下的各库为单独的共享库:使用方的依赖图中有它们,一个进程因此每个库只有一份。包不能指名的依赖
使用方无从找到,**必须**链接在该库之内;它同时也在前者之下时仍为单独的共享库。工程自己陈述的 `kind = "shared"` 目标与它的
构建相同:依赖在库之内,它在没有依赖图的地方使用,例如插件。工程以 `[build] dependency_linkage` 或边上的 `linkage` 陈述的除外。

多条腿按目标的种类与平台合并:

| 目标的种类与平台 | 多条腿的结果 |
|---|---|
| `lib`、`shared` | 一个库包(docs/12) |
| 程序,平台声明 `runner`(openkal) | 一棵树(§4.2),包名 `<name>-<version>-<平台名>` |
| 程序,Android 的行 | 一个 APK 树(`lib/<abi>/`) |
| 其他程序 | 每条腿一个包,各以三元组命名;多于一个文件时 `-o` 只能是目录 |

单腿的包名为三元组,模式后缀的规则不变。工作空间多成员的打包接受目标集合,每个成员按上表。一个单腿的 openkal 打包在
`Packed` 之后写出提示:只含该架构,`--target openkal` 或 `[pack] targets = ["openkal"]` 打平台的全部架构。

`-o` 以 `/` 结尾或为已存在的目录时命名一个目录:这次打包写出的每个文件以其缺省名写在其下(`--pkg-format dir`
时 `-o` 仍命名树本身)。

`--pkg-format dir` 的 `-o`(mcpp >= 2026.12.22.2):带目录的路径**必须**为树的位置,不带目录的名字为 `target/dist` 下的树;名字的
归档后缀不计入。再次打包替换该处由 `mcpp pack` 写出的树;该处有其他内容时**必须**在构建之前拒绝,**禁止**清除它。

### 1.5 组合的合法性

组合在任何构建开始之前检查;不可能的组合**必须**被拒绝,消息写出冲突的两个选择与出路。

| 组合 | 结果 |
|---|---|
| `--pkg-format single-file` 与 `--mode system` | 拒绝:单文件携带它所运行的东西;出路 `--mode vendored` 或 `self-contained` |
| `--compress` 与 `--pkg-format dir` 或提供者的格式 | 拒绝:只有容器被压缩;出路 `--pkg-format tar`、`zip` 或 `single-file` |
| `--compress zstd` 或 `xz` 与 `--pkg-format zip` | 拒绝:zip 的条目为 DEFLATE 或存储;出路 `--compress gzip`、`none`,或 `--pkg-format tar` |
| `--compress gzip` 或 `xz` 与 `--pkg-format single-file` | 拒绝:启动器解压 zstd;出路 `--compress zstd[:<level>]` 或 `none` |
| `--pkg-format single-file` 与 WebAssembly 目标(`wasm32-*`,不论目标来自 `--target`、`[build] target` 或其他来源) | 拒绝:单文件是一个系统的可执行文件,WebAssembly 模块由 JavaScript 引擎运行;出路 `--pkg-format tar`、`zip`、`dir` 或提供者的格式(页面为 `dist-web`)(2026.10.29.1) |
| 需要宿主提供能力的程序(docs/04 §2.11)与 `--mode self-contained` 或 `static` | 拒绝:携带自己 C 库的包不能使用宿主提供的库;出路 `--mode vendored` |
| `cxx_runtime = "toolchain-coupled"` 与 `--mode system` | 拒绝 |
| `--systems` 而非 `self-contained` 的树或映像的单文件 | 拒绝:只有自带运行器的树与映像的单文件按系统区分;`[pack] systems` 不相容时写出提示后搁置 |
| `--systems` 的 `<os>-<arch>` 不是任何腿的架构 | 拒绝 |
| 映像的单文件,`--systems` 中写出的系统在腿的架构上的行为本 mcpp 不构建的行(目标表标为 planned,如 `x86_64-macos`;或未列出,如 `aarch64-windows-gnu`) | 拒绝,写出该系统与行;出路为能构建的 `<os>-<arch>` 组成的 `--systems`。`all` 只取能构建的行,其余写为未覆盖 |
| 结果多于一个文件(多条腿的原生程序、多个单文件)而 `-o` 命名一个文件 | 拒绝;出路 `-o <目录>/` |
| 平台未声明 `runner` 的映像,多条腿,且不是单文件 | 拒绝:多条映像腿合并为一个包只经平台的运行器;出路每腿一次打包,或 `--pkg-format single-file` |
| 腿不是所选平台的目标 | 拒绝 |
| 目标集合展开为空,或候选选到不同平台 | 拒绝(SPEC-015 §1) |
| `--pkg-format` 列表含 `dir`、`single-file` 或 `polyglot`;列表与命名一个文件的 `-o`;`mcpp run --pkg-format` 的列表 | 拒绝(§5.4) |
| `--pkg-format polyglot` 而目标不是 ok 映像(一个系统的程序) | 拒绝:其单文件只属于一个系统;出路 `--pkg-format single-file` 或 `--target openkal` |
| `mcpp run --pkg-format` 为 `tar`、`zip` 或 `dir` | 拒绝:它们不是程序;出路 `single-file`、`polyglot` 或提供者的格式 |
| `self-contained` 的树而格式只有 `okb` | 拒绝:okb v1 只含映像,运行器会被丢弃;出路 `--pkg-format tar,okb` |
| 树的 `runs_on` 为空(`self` 与 `with` 都空,§4.7) | 拒绝 |
| `--merge` 的输入缺少 `mcpp-package.json`,或名字、版本、平台、链接、模式不同 | 拒绝,写出不一致的字段 |
| `--merge` 的两个输入在同一路径上有摘要不同的文件 | 拒绝,写出该路径、两个摘要与两个输入 |
| `--merge` 的库包陈述不能合并的内容(§4.6) | 拒绝,写出所指的内容(接口、腿、版本或事实)与两个输入 |
| 库目标(`lib`、`shared`)与逗号分隔的 `--pkg-format` 列表 | 拒绝:库包一次写一个格式;出路 `--pkg-format tar`、`zip`、`dir` 或一个提供者的格式 |
| 库目标与 `--pkg-format single-file` 或 `polyglot` | 拒绝:该格式打包程序,库没有可执行文件;出路 `--pkg-format tar`、`zip`、`dir` 或一个提供者的格式 |
| 多于一条腿的库目标与提供者的格式 | 拒绝:提供者消费一棵单架构的暂存树;出路 `--target <三元组> --pkg-format <格式>` 或 `--pkg-format tar`、`zip`、`dir` |

`[pack] compress` 是项目的缺省值:与所选容器不相容时在这次打包中被搁置,只有 `--compress` 选项被拒绝。

## 2. 选项与配置

### 2.1 选项的全局用法

| 选项 | 命令 | 含义 |
|---|---|---|
| `--message-format json` | 构建类命令:`build`、`test`、`run`、`pack` | 机器输出 |
| `--format <编码>` | 报告类命令:`self env`、`toolchain list`、`emit build-database` 等 | 输出编码 |
| `--pkg-format <格式>` | `pack`、`run` | 包格式 |

`pack` 与 `run` 继续接受 `--format <格式>`,行为与 `--pkg-format` 相同,并以一条警告写出它是旧写法。

`pack` 的其余选项:`--linkage static|shared`、`--compress <算法>[:<级别>]`、`--systems <词>[,<词>...]`(§4.4)、
`--merge <包>`(可重复,也可逗号分隔)。`mcpp pack --help` 分两组:常用(`--target`、`--mode`、`--pkg-format`、
`--systems`、`--linkage`、`-o`)在前,其余在后。

`--no-universal` 是已弃用的写法(docs/51 的 `no-universal-flag`):与一个目标同用时接受,写出布局的变化(映像的包为
§4.2 的树;一个携带映像的本机程序为 `--pkg-format single-file`);与目标集合同用时拒绝。

**`--from <包>@<版本>`(已实现,mcpp >= 2026.12.26.1)。** `mcpp pack --from` **必须**打包索引中该版本的一个库,而不是
当前工程的包:该包按当前工程的 `[indices]` 解析,构建时以它自己的目录与清单(它自带的,或索引描述给出的)为根,
**禁止**向该目录写任何文件。每条腿的构建读取索引为该腿的目标给出的描述(描述符中该系统的块),不读取打包机器的。
它是一次构建:home 尚未建立时由它建立。目标名、`--features`、`[pack]` 与 §1 的其余规则按该包的清单;不给目标名时取该包的库,
包内另有程序目标(它能构建的工具)时亦然。产物写在当前工程的
`target/dist/`。`[distribution] source` 是索引中的身份;索引条目给出摘要时 `source_sha256` 是该摘要。缺少版本、
解析出的目标是程序、或与 `-p`、`--workspace`、`--exclude`、`--merge` 同用时**必须**拒绝。

**详细构建输出(v2.10,已实现,mcpp >= 2026.12.7.1)。** `pack --verbose` **必须**向每次由打包管线
发起的构建传递详细输出，包括其余构建腿、库包与分发格式的构建。未给出该选项时**必须**保留
常规构建输出。该选项**禁止**改变多个分发目标构建的继续策略。没有执行编译的缓存命中
不要求显示编译器命令。

### 2.2 `[pack]`

| 键 | 语义 |
|---|---|
| `default_mode` | 未给 `--mode` 时的闭包模式 |
| `linkage` | 未给 `--linkage` 时的链接(`static`、`shared`);库目标可以是两者,字符串或列表(§1.1) |
| `toolchains` | 未给 `--toolchain` 时库的腿所用的工具链:字符串或列表(§1.4) |
| `features` | 未给 `--features` 时启用的 feature:字符串或列表 |
| `format` | 未给 `--pkg-format` 时的容器:字符串或列表 |
| `compress` | 未给 `--compress` 时的压缩(§5.1) |
| `systems` | 未给 `--systems` 时的系统:字符串或列表;与这次打包不相容时写出提示后搁置 |
| `targets` | 未给 `--target` 时的腿:目标或目标集合,字符串或列表(SPEC-015) |
| `sign` | 签名步骤的 argv,`{}` 为文件(§7) |
| `universal` | 已弃用(docs/51 的 `pack-universal`):`true` 被拒绝,出路 `[pack] targets = ["openkal"]`;`false` 写出提示后忽略 |
| `include`、`exclude` | 工程中按 glob 选出的文件（相对工程根），放在暂存树中同样的相对路径下，一个包只放一份（树亦然）；`exclude` 去掉其中匹配的文件；`mcpp-package.json` 中角色为 `resource` |
| `strip`、`debug_symbols`、`[pack.bundle-project]` | 既有键 |
| `descriptions` | 库包写给其他构建系统的描述(§8.1):`"pkg-config"`、`"cps"` 的列表;未写为两者,空表为都不写;其他词被拒绝 |

## 3. 管线

一次打包依次经过:

1. **构建各腿**:按维度与腿构建,`release` 为缺省构建配置;树与单文件的其余腿在暂存之前构建。
2. **收集闭包**:按 `--mode` 决定每条腿携带的库;闭包记录在暂存清单(docs/50)中,未解析的名字使 `dir` 与 `tar`
   拒绝。
3. **生成暂存树**:§4 的布局;树生成启动器;`self-contained` 加入加载器或运行器。
4. **变换**:strip、重定位、平台的封装(SPEC-013 §9.3)、签名(§7),然后写出 `mcpp-package.json`(§4.5)。
5. **写容器**:§5;提供者格式在第二遍准备中读取暂存树(§6);列表的其余容器读同一棵树(§5.4)。
6. **报告**:产物、每个文件产物的 sha256、`Runs on` 与未覆盖的组合(§4.7)、`mcpp.pack` 信封(§9)。

暂存的复制(v2.13)。复制进暂存树的文件**必须**保留"能否启动":可启动的源(程序、加载器、启动器)的副本可启动,
其余不可启动;副本**必须**可写,不论源是否只读。暂存树或输出目录中已有的文件**必须**被替换而不是被拒绝:
在同一输出上再打包一次成功,替换以改名完成,不写穿已有文件的硬链接或符号链接。这些对原生与 ok 映像形态的
mcpp 相同(设计 2026-12-21 §5.2)。

`--merge` 是"读入若干包 → 合并 → 描述 → 写容器",不经第 1、2、3 步(§4.6)。

## 4. 暂存树与包元数据

### 4.1 系统程序的布局

系统程序的包的布局由目标的二进制格式决定(ELF 的 `bin/` 与 `lib/`,PE 的扁平目录,Mach-O 的 `bin/`,Android 的
`lib/`,WebAssembly 的同名文件族),规定见 docs/10。平台未声明 `runner` 的映像按 ELF 的单腿布局放在 `bin/`。

### 4.2 平台的树

声明 `runner` 的平台的映像只有一种布局,与腿数和 `--systems` 无关:

```
<name>-<version>-<openkal | x86_64-openkal>/
  bin/<name>                         POSIX 启动器
  bin/<name>.exe                     Windows 启动器(引擎的启动程序)
  lib/<arch>/<name>.oke, *.okso      每条腿一组映像
  libexec/<runner>/<os>-<arch>/...   仅 --mode self-contained
  mcpp-package.json
```

多条腿的树以平台名(平台包名去掉 `-platform`)命名,不带系统与架构;一条腿的树以三元组命名;模式不是 `vendored`
时带模式的后缀(`-system`、`-static`、`self-contained` 为 `-bundle-all`),与原生包的命名相同。`[runtime] deploy`
放置的文件位于每条腿的映像旁边。不生成 `.cmd`。

### 4.3 启动器

启动器由引擎生成,内容只来自平台的 `runner` 与腿,是派生文件:`--merge` 为合并后的腿重新生成(§4.6)。

- 包的根为启动器所在目录的上一级。
- 架构目录按 `uname -m`(POSIX)或 `%PROCESSOR_ARCHITEW6432%`、`%PROCESSOR_ARCHITECTURE%`(Windows)选择;映射为
  `x86_64`、`amd64`、`AMD64` → `x86_64`,`aarch64`、`arm64`、`ARM64` → `aarch64`;没有对应目录时以状态 126 退出,
  写出本机架构与包含的架构。
- 运行 `runner.cmd`,与 `mcpp run` 的展开相同:含 `{}` 的词中 `{}` 替换为所选架构目录中的入口映像,没有词含 `{}`
  时映像追加在末尾;其余词原样传递,随后是启动器自己的参数。运行器陈述 `argv0`(SPEC-013 §10)时,它的词紧跟在运行器的
  程序之后,其中的 `{}` 为启动器被启动时的名字:POSIX 启动器的 `"$0"`(经链接启动时是链接的名字),Windows 启动器自己的
  `argv[0]`;没有陈述时不传名字(mcpp >= 2026.12.20.1,mcpp#1090)。携带运行器的包(`libexec/<runner>/` 存在)只运行
  `libexec/<runner>/<os>-<arch>/` 中的运行器,本机没有时以状态 126 退出,写出本机的 `<os>-<arch>` 与包所含的各项;
  不携带运行器的包在 `PATH` 上找(2026.11.16.1:此前携带运行器的包也回落到 `PATH`,运行的是另一版本的运行器)。
- `<os>` 取系统表(SPEC-016 §2.3)中 `uname` 一列与 `uname -s` 相等的系统名;表中没有的系统取 `uname -s` 的小写
  (2026.11.16.1:此前只认 Linux 与 Darwin,FreeBSD 上找的是 `FreeBSD-<arch>`)。
- `--all-programs` 的树中,每个程序都有自己的两个启动器(`bin/<name>`、`bin/<name>.exe`),入口为它在各
  `lib/<arch>/` 中的映像(2026.11.16.1)。
- POSIX 启动器把每个词写成单引号字符串,沿符号链接找到自身的位置(不依赖 `readlink -f`);`uname -s` 为 `MINGW*`、
  `MSYS*`、`CYGWIN*` 时交给 `bin/<name>.exe`。macOS 上运行器带有 `com.apple.quarantine`(浏览器下载的包)时,启动器在启动它之前写出
  这一点与去除标记的命令(`xattr -dr com.apple.quarantine <包>`)(2026.10.31.1)。
- Windows 启动器是一个程序:源码随引擎提供,写明运行器的词与入口映像的名字,在打包时为 `x86_64-windows-gnu`
  构建(平台的托管安排服务该行时以它构建);它从自身路径(`GetModuleFileNameW`)找到包,按本机架构选
  `lib/<arch>/`,包内没有该架构时写出包含的架构。它不含腿的列表,因而对任一组腿相同。本 mcpp 不构建该行时包中
  没有它,写出原因,`runs_on` 不含 Windows。

### 4.4 `--systems`

`--systems` 的每个词为 `<os>`(系统表中的系统,取腿的全部架构)、`<os>-<arch>`(只取该架构的腿)或
`all`;可重复,也可逗号分隔;缺省为本机系统;未给出时取 `[pack] systems`。`all` 为系统表陈述的全部系统
(SPEC-016 §2.3,内置的与平台的)加上平台为该架构定义了行的系统;其中没有程序可构建的对逐个写为未覆盖(§4.7),
不被略去也不使打包失败(**mcpp >= 2026.11.12.1**;此前为 `linux`、`macos`、`windows` 三个系统)。对 `self-contained` 的树,为
每个系统 × 腿的每个架构构建平台的载体(不携带任何内容,即运行器形式,SPEC-013 §11)并放入
`libexec/<runner>/<os>-<arch>/`;对映像的单文件,为每条腿与每个系统写一个文件(§5.2)。每个系统的程序在其行
(`<arch>-linux-musl`、`<arch>-macos`、`<arch>-windows-gnu`)上构建;平台的托管安排(SPEC-013 §5.4)服务该行时以它
构建,于是同一程序在任何打包的机器上相同,不需要该系统的 SDK 与 C 运行时;Linux 的程序为静态。托管安排不服务该行时
按惯常行构建,与本机系统和架构相同时取本机的行。本 mcpp 不构建程序的行(目标表标为 planned 或未列出)不放入包,并
写出该系统与行。引擎只对 `linux`、`macos`、`windows` 持有"该系统的程序是哪一行"的约定;其余系统的程序是平台运行器
为该宿主对陈述的身份(`runner.built-as`,SPEC-013 §10),无此陈述、平台也未为它定义行的系统没有程序
(**mcpp >= 2026.11.12.1**)。平台为某系统定义的行即该系统的程序之行,行名可带环境段(i686 上的 `dos` 即
`i686-dos-musl`):程序以该行的后缀命名;`built-as` 指向平台定义而非托管的行时,在该平台之上构建。封装把链接
产物包进自己的容器时(DOS 行的 MZ 存根后接 ELF32 可执行文件),strip 不读的文件按封装的结果打包
(**mcpp >= 2026.11.13.1**)。

### 4.5 `mcpp-package.json`

暂存树根的 `mcpp-package.json` 是包格式提供者、`--merge` 与 `mcpp emit xpkg` 的输入,每次打包都写出(提供者的
格式也不例外):

```json
{
  "schema": 1,
  "name": "hello",
  "version": "0.1.0",
  "platform": "openkal-platform@0.24.0",
  "linkage": "declared",
  "mode": "vendored",
  "legs": ["x86_64-openkal", "aarch64-openkal"],
  "systems": [],
  "launch": {"runner": ["okrun", "{}"], "entry": {"x86_64": "lib/x86_64/hello.oke", "aarch64": "lib/aarch64/hello.oke"}},
  "files": [{"path": "lib/x86_64/hello.oke", "role": "image", "leg": "x86_64-openkal", "sha256": "..."}]
}
```

| 字段 | 语义 |
|---|---|
| `schema` | 本 schema 的版本,当前为 1;读取者拒绝其他版本 |
| `name`、`version` | 包的名字与版本 |
| `description`、`license`、`repo` | 包对自己的陈述,取自 `[package]` 的同名键;`--from` 的包没有自己的清单时取自索引条目(条目列出多个许可证时不写 `license`)。未陈述时不写(mcpp >= 2026.12.26.1) |
| `platform` | 平台包与版本(`<包>@<版本>`);无平台时为 `null` |
| `linkage` | `static`、`shared`,或 `declared`(每个库按自己的声明) |
| `mode` | §1.2 的模式:`system`、`vendored`、`self-contained`;`--mode static` 的原生包为 `static`,映像为 `self-contained` |
| `legs` | 腿的规范三元组 |
| `systems` | 包携带的运行器的 `<os>-<arch>`,即 `libexec/<runner>/` 中的;无运行器时为空。它是输入的记录,`runs_on` 是答案 |
| `launch` | 树为 `runner`(平台的 argv)、运行器陈述时的 `argv0`(mcpp >= 2026.12.20.1)、映像需要运行器的某个版本时的 `needs`(`xim:okrun@>=<版本>`,对每个映像询问平台的 `floor`,取最高者,SPEC-013 §10;mcpp >= 2026.12.24.1;`--mode system` 时**必须**同样询问由机器提供的运行时,即构建所用的那一份,同一主版本的后续版本不提高这一要求,mcpp >= 2026.12.26.1)与每个架构的 `entry`;系统程序的包为 `program`(程序的相对路径) |
| `runs_on` | 包在哪里运行(§4.7):`self` 与 `with.<runner>`,各为 `<os>-<arch>` 的列表 |
| `runtime` | 包携带的已构建运行时的包与版本(§1.2);未携带时不写 |
| `deps` | 按腿列出安装该包的机器另需的包(`xim:<包>@>=<版本>`)。库包见 §8.1;程序包只在运行时由机器提供(§1.2 的 `system`)时写出它的包,版本为各映像所需的最高者(mcpp >= 2026.12.26.1) |
| `files` | 树中每个文件(符号链接除外):`path`(相对于树根,`/` 分隔)、`role`、`leg`(所属的腿,共用文件为 `null`)、`sha256`;映像向打开它的程序提供接口(插件)时另有 `provides`,为接口名的列表,由平台的 `floor` 命令陈述(SPEC-013 §10;mcpp >= 2026.12.26.1) |

`role` 取 `program`、`image`、`library`、`loader`、`launcher`、`resource`、`metadata` 之一:树中 `lib/<arch>/`
下与程序同格式的文件为该腿的 `image`(部署在程序旁的数据不是映像,也不交给 `[pack] sign`;mcpp >= 2026.12.24.1),
生成的启动器为 `launcher`;其余按位置与名字判定 —— `libexec/` 下为 `loader`;
`README*`、`LICENSE*`、`HOST-REQUIREMENTS`、`share/licenses/` 为 `metadata`;`.so` 与 `.so.<版本>`、`.dylib`、`.dll`、`.okso` 为
`library`;`.oke` 为 `image`;`bin/` 下的可执行文件为 `program`;`.cmd`、`.sh` 与树根的可执行文件为 `launcher`;
其他为 `resource`。

### 4.5.1 许可证文件

每次打包(全部方式,**mcpp >= 2026.11.17.1**)把程序依赖图中每个包(工程自身、静态库、共享库、带运行时文件的包)
的许可证文件放到 `share/licenses/<包>/`,角色为 `metadata`。文件由包的 `license_files`(SPEC-004 §15)给出,未写时取
引擎的缺省值 `{LICENSE,LICENCE,COPYING,NOTICE}*`;包根没有缺省值的文件、而包根下只有一个目录时(索引包的归档解开所得;隐藏的
条目、`mcpp.toml` 与 `mcpp_generated` 不计),在该目录中取(mcpp >= 2026.12.26.1)。文件名相同的两个文件保留各自相对包根的路径。没有找到文件的包**必须**
在打包报告中列出;声明的通配符没有匹配**必须**给出警告;二者都不使打包失败。`self-contained` 方式另为不属于图中任何
包的捆绑共享对象,在其所在目录及向上三层查找缺省值的文件,放到 `share/licenses/<soname>/`,找不到的**必须**列出。
许可证文件不进入运行器的文件通道(SPEC-002 §6.2)。库目标的打包同样把该库包自身的许可证文件按同样的
`[package] license_files`(或缺省值)放到 `share/licenses/<包>/`,并同样报告缺失与空选择;`README`、`README.md`
与 `[pack] include` 的文件留在暂存树根,不属于许可证集合。

### 4.6 合并

`mcpp pack --merge <a> --merge <b> ...`(也可 `--merge <a>,<b>`)读入至少两个本命令写出的包(目录,或 `.zip`、
`.tar`、`.tar.gz`、`.tgz`、`.tar.zst`、`.tar.xz` 归档),按 `mcpp-package.json` 合并为一棵树:名字、版本、平台、
链接与模式**必须**相同;腿、系统与 `runs_on` 取并集(同一映像在 Linux 与 macOS 上构建出相同字节;Windows 主机上
clang 在 `__FILE__` 中保留它拼接包含路径时用的 `\`,其映像不同,合并时被拒绝,mcpp#850);没有 `runs_on` 的输入由其
`systems` 与映像的架构算出;每个文件在复制前计算摘要并与记录的摘要比较,不符时拒绝并写出文件、输入与两个摘要;同一
路径的文件摘要**必须**相同,每个文件只取一份。启动器是派生文件,不参与同一路径的比较:POSIX 启动器为合并后的腿
重新生成,Windows 启动器取一份(§4.3);合并后的树重新描述。`mcpp-package.json` 中的每个
路径**必须**是包内的规范相对路径。输出**必须**是新的路径,或一个已有的、不是输入之一的本命令写出的归档;目录输出
只写新目录。
容器取 `--pkg-format`,否则取 `[pack] format`,否则取 `-o` 的扩展名,否则取第一个输入的容器;`-o` 缺省为当前目录下与树同名的文件。
合并后的包的目录以输出命名,与 `mcpp pack -o` 相同:归档名去掉其扩展名(`-o app-1.0-openkal.zip` 含
`app-1.0-openkal/`);不带 `-o` 时取第一个输入的目录名,树的目录名中第一条腿的三元组换成平台名
(`app-1.0-x86_64-openkal` → `app-1.0-openkal`)。
不进行任何构建。

**库包**(`kind = "library"`,mcpp >= 2026.12.26.1)。各输入的 `mcpp.toml` 陈述各自的腿,因此不按同一路径比较,
而是合为一个清单:腿的表(`[target.'…']`、该腿的工件与 `[distribution.legs."…"]`)取自持有该腿的输入;各腿的依赖与
依赖版本取并集后按 §4.8、§4.9 的同一写法写出,同一目标或同一条腿在两个输入中陈述的不相同**必须**拒绝;描述包本身的表
(`[package]`、`[build]`、`[modules]`、`[targets.*]`、`[defines.*]`、`[distribution]` 中依赖版本以外的键)各输入**必须**
相同,其中 `[targets.*]` 的 `kind` 任一输入为 `lib` 即为 `lib`(与一次打包的规则相同);`[distribution.interface]` 与接口
工件在陈述它们的输入中**必须**相同。`mcpp-package.json` 的 `deps`、`without_prebuilt`、`split_legs` 取并集,
`interface` 与 `runtime` 在陈述它们的输入中**必须**相同。不能合并的内容**必须**按名字拒绝:两种接口、一条腿的两份不同
字节、不同版本、同一条腿陈述不同的事实、由不同版本的 mcpp 写出。输入的顺序**禁止**改变 `mcpp.toml` 与
`mcpp-package.json`。合并后的包由 `mcpp emit xpkg --package` 写出条目(§8.1),使一个系统与架构的归档同时含系统库与
映像。

### 4.7 运行覆盖(`runs_on`)

打包时计算一次,写入 `mcpp-package.json`(schema 1 的字段,不升级 schema):

| 包 | `self` | `with.<runner>` |
|---|---|---|
| 树,`self-contained` | 腿的架构 × 构建出的运行器的 `<os>-<arch>` | 腿的架构 × 平台的 `runner.hosts`,减去 `self` |
| 树,`vendored`、`system` | 空 | 腿的架构 × 平台的 `runner.hosts` |
| 系统程序的单腿包 | 三元组的 `<os>-<arch>` | 空 |
| 单文件 | 每个文件各自的 `<os>-<arch>` | 空 |
| 库包(mcpp >= 2026.12.26.1) | 系统库各腿的 `<os>-<arch>` | 映像各腿的架构 × 其平台的 `runner.hosts` |
| WebAssembly、Android、iOS、裸机 | 空 | 空 |

`runner.host = "any"` 时 `hosts` 列出运行器程序存在的组合,覆盖与腿的架构无关;平台未声明 `hosts` 时按每个系统 ×
腿的每个架构读取(未知不等于无处)。树中没有 Windows 启动器时 `runs_on`
不含 Windows 的组合。`self` 与 `with` 都为空的树被拒绝(§1.5)。`Packed` 之后写出 `Runs on <组合>; with <runner>:
<组合>`;所请求而未覆盖的组合各写一行 `Not covered <组合> (<原因>)`(本 mcpp 不构建该行、没有 Windows 启动器、
不在平台的 `runner.hosts` 中)。`mcpp emit xpkg`、`--merge`、`mcpp.pack` 的 `runsOn` 读这里,不再计算。

### 4.8 库包的清单与检查

- 库包的 `[dependencies]` **禁止**包含平台为本次构建加入的层的包(SPEC-013 §7.2)。
- 共享腿的文件是 `-l<名>` 找不到的形式(例如 `lib<名>.okso`)时,清单以文件指名它(`ldflags` 的 `-l:<文件>` 与
  `libraries = ["lib/<三元组>/<文件>"]`),该腿 `.pc` 的 `Libs` 相同。
- **共享库的名字(mcpp >= 2026.12.26.1)。** `lib` 目标写成的共享库,以及 `--from` 制作的包的共享库,与依赖该包的构建为它所取的
  名字相同(SPEC-004 §14 第 8 条):`compat.sdl3` 是 `libcompat_sdl3.so`,缺省命名空间的包是 `lib<包名>.so`。以一个包的源码
  链接而成的映像由此在使用它的库包的程序中找到该库。工程自己陈述的 `kind = "shared"` 目标保持 `lib<目标名>.so`:它在 mcpp 之外
  按这个名字链接;陈述 `soname` 时两处的加载名相同。静态库不以名字加载,其文件保持目标名;使用方要求共享形式时,其链接陈述改指
  共享库的名字。
- 封装的平台上库与程序按 SPEC-013 §9.3 先剥离后封装。
- 对预构建包的标签检查**必须**针对本次构建链接的产物:清单的链接陈述所找到的文件与 `[[runtime.artifacts]]` 按目录与
  库名比对,被链接的产物的标签必须接受本次工具链(陈述了 `[distribution]` 的包以所在腿的 `requires` 判断,§4.11),否则拒绝并写出被链接的文件;链接陈述没有指名任何产物时,任一
  产物接受即可。
- `role = "interface"` 工件的 `digest` **必须**只取决于其各文件的文件名与内容:按(文件名,内容摘要)排序后逐项计入,与
  目录的遍历次序无关。

**腿的目录(mcpp >= 2026.12.26.1)。** 腿在 `lib/<三元组>/` 下;一个包对同一三元组有多种 C++ 标准库时,各在
`lib/<三元组>/<库>/`(`libstdcxx`、`libcxx`),清单以 `cfg(…, c++-abi = "<库>")` 选择。一种三元组只有一条腿时布局不变。
两种形式都写出时,静态库在腿的目录,共享库(与 PE 的导入库)在其 `shared/`:ELF 链接器在同一目录中优先取用共享库,PE 的
导入库与静态库同名。清单的链接陈述指向静态库;`[[runtime.artifacts]]` 列出两者,`[runtime] runtime_search_dirs` 列出含
共享库的目录。一个三元组有多种 C++ 标准库时,各库的共享库文件名相同,其目录**必须**写入该腿的
`[target.<sel>.runtime] runtime_search_dirs`,该列表排在顶层 `[runtime]` 之前搜索;顶层仍列出全部目录(2026.12.26.1 之前的 mcpp 只读它)。使用方对该依赖写 `linkage = "shared"` 时(或整图的 `dependency_linkage = "shared"`),其链接陈述改指
`shared/`。`.pc` 与 `.cps` 每条腿一份,描述使用方缺省链接的形式。


**对使用方的要求(mcpp >= 2026.12.26.1)。** 清单给出以源码使用时使用方得到的全部内容:

- **头文件目录。** 全部公开目录复制到 `include/`,后置目录复制到 `include-after/`,各自按原次序写入 `include_dirs` 与
  `include_dirs_after`。各目录的相对路径互不重复时合并为一个,否则依次为 `include/`、`include-2/`……。是源码的目录(包根,
  或本包有编译单元位于其中的目录)只收录头文件(`.h`、`.hh`、`.hpp`、`.hxx`、`.h++`、`.inl`、`.ipp`、`.tpp`、`.tcc`、
  `.inc`、`.def`)与它们以引号包含的文件,不收录构建目录与隐藏目录。`[dependencies]` 所写的依赖与目标侧各层供给者的目录不在其中,使用方有自己的。
  各腿公开的头文件不一致时拒绝打包。
  头文件以引号包含的路径超出其公开目录时(例如转发头 `#include "../../lib/x.h"`),各文件按彼此的相对位置置于
  `include/`(后置目录为 `include-after/`)之下,`include_dirs` 写出各公开目录在其中的位置;超出包目录的包含拒绝打包。
- **接口单元包含的文件。** 已发布单元以引号包含、且在单元所在目录及其下层的文件,连同这些文件以同样方式包含的文件,按相对
  单元目录的同一路径复制到 `interface/`,并计入 `interface/` 的摘要;公开目录中同名且内容相同的文件能回应该名字时不复制。
  两个单元带来的两个文件路径相同而内容不同时拒绝打包。引号包含的路径超出单元所在目录、而包中该路径没有这一文件时拒绝打包。
  以宏写出的包含与经 `private_include_dirs` 找到的文件不在其中。
- **依赖。** `[dependencies]` 写出各腿都有的依赖,只有部分腿有的写入这些腿的目标的 `[target.<sel>.dependencies]`;同一依赖在
  两条腿中要求或 feature 不同时各自写出。目标的选择器不含 C++ 标准库的条件:层的条件不选择依赖(SPEC-002)。每项写出版本,
  要求了 feature 或 `default-features = false` 时写成带这些键的表。以 `path` 或 `git` 取得的依赖,旁边写有版本时以该版本写出,与 `mcpp publish`
  相同;没有写出版本的不写入,使用方因此缺少它的模块(发布的接口导入它们)或代码(静态库,或把它链接为单独一个库的共享库)时,打包以
  `pack/dependency-not-named` 指明。目标侧各层的供给者不写入。
- **链接。** 链接词中的 `-l<名>`、`-pthread` 与 `[runtime] libraries` 中的名称写入各腿的 `ldflags`;`[runtime] frameworks` 中的名称与
  链接词中的 `-framework <名>`、`-Wl,-framework,<名>` 写入各腿 `[target.<sel>.runtime]` 的 `frameworks`,以及 `.pc` 的 `Libs.private` 与
  `.cps` 的 `link_flags`。其余的链接词没有位置,由打包以 `pack/statement-not-carried` 逐一指明。
- **在依赖图中的陈述。** `[package]` 的 `provides`、`exclusive` 与 `requires` 写入清单,已启用 feature 的 `provides` 一并计入;
  各腿不同的只写各腿都有的,`provides` 中的层(`mcpp:`)不写入:层由平台或以源码使用的包供给。feature 的 `requires`、`[runtime]`
  中对运行时的要求、`[xlings.dependencies]` 中运行时的工具(`when = "run"`)不写入。没有写入的由打包以 `pack/statement-not-carried` 逐一指明;经 `try-prebuilt` 取用时它们由源码条目给出(§4.11)。
- **放在程序旁的文件。** 各腿都放置的文件(`[runtime] deploy`、`deploy_files`、构建程序的 `mcpp::deploy`)按它们在程序旁的位置复制到
  `deploy/<to>/<名>`,并以 `[runtime] deploy` 写入清单;使用该库的程序旁因此有与使用源码时相同的文件。通配符写出它所匹配的
  文件。某条腿没有或内容不同的文件不写入,由打包以 `pack/statement-not-carried` 指明。
- **宏。** 接口宏(SPEC-004 的 `[defines]`,`scope = "interface"`)以制作时的值写为该声明的缺省值,整数另以
  `min`、`max` 固定;某条腿取值不同时以 `[target.<sel>.defines]` 写出该腿的值。使用分发包的构建对这些宏总是给出
  `-D`:包中头文件的缺省值仍是源码的。

**状态:已实现**(mcpp >= 2026.12.26.1)。

### 4.9 分发陈述 `[distribution]`

`mcpp pack` 在库包的 `mcpp.toml` 中写入 `[distribution]`:包由什么制作,以及每条腿能用于哪里。早先的 mcpp 不认识这个表并忽略它。

```toml
[distribution]
format        = 1
source        = "compat.zlib@1.3.2"
source_sha256 = "…"
features      = []
dependencies  = []

[distribution.legs."x86_64-linux-gnu/libstdcxx"]
built    = "gcc 15.1.0"
requires = ["glibc >=2.38", "libstdc++ >=15", "c++ >=17"]

[distribution.legs."x86_64-openkal"]
built    = "clang 23.1.3"
requires = ["libokrt >=1.2"]

[distribution.interface]
leg          = "openkal"
include_dirs = ["interface-c"]
sources      = ["interface-c/src/z.c"]
images       = ["shared/libz.okso"]
carrier      = { name = "openkal-run", version = "^0.10.0", features = ["carried"] }
complete_on  = ["linux", "macos", "windows"]
compilers    = ["gcc", "clang"]
```

| 键 | 含义 |
|---|---|
| `format` | 本节的版本。读者遇到更高的数时不使用该包的任何一条腿,并说明所需的 mcpp |
| `source`、`source_sha256`、`features`、`dependencies` | 制作所用的源码包与它的摘要、启用的 feature、各腿制作时都用到的依赖版本 |
| `legs.<腿>` | 腿的名称即它在 `lib/` 下的目录。`built` 是事实,用于诊断;`requires` 是范围,用于选择,写作 `<名> <比较><版本>[ <比较><版本>]`;`dependencies` 是只有该腿制作时用到的依赖版本,取用该腿的构建与顶层的列表一起核对(§4.11) |
| `interface` | 本机程序使用镜像的接口(§6.1);没有该表的包,本机程序只使用本机的腿 |
| `interface.leg` | 镜像所在的腿:目标三元组去掉架构,即 `lib/<架构>-<leg>/` |
| `interface.include_dirs`、`sources`、`modules` | 使用方编译的内容,相对包根。有该表时使用方**禁止**同时取用包的 `include_dirs`:同名的头文件在两处,宽度不同 |
| `interface.images` | 需要随程序提供的镜像,相对腿的目录,依次为打开的次序;它们需要的运行时由平台供给,不写在这里 |
| `interface.carrier` | 载入镜像的本机库:`name`、`version`、`features`,含义同依赖 |
| `interface.complete_on` | 接口完整的系统(SPEC-008)。不在其中的系统**禁止**取用该接口 |
| `interface.compilers` | 能够编译 `sources` 与 `modules` 的编译器(`gcc`、`clang`、`msvc`);省略时不限 |

**`requires` 的取值。** 每一项是一条范围,一条腿的全部范围都满足时该腿可用。

| 写法 | 来源 |
|---|---|
| `glibc >=2.38`、`libokrt >=1.2`、`foo >=1.2 <2` | 目标文件引用的名称在 C 库(提供 `c-abi` 的各库)中的版本节点:节点 `<前缀>_<版本>` 记为 `<小写前缀> >=<版本>`,每个前缀取最高节点;节点版本的主版本与其库 soname 的主版本(`lib<名>.so.<主版本>`)相同时另含上界 `<主版本+1`;`libc.so.6` 的节点是 `GLIBC_2.x`,`libokrt.okso` 的名字不含版本,这两个库的一个文件供早先的全部映像使用,因此没有上界。`*_PRIVATE` 节点不计;图中某个包供给的库(目标侧层的供给者除外)的节点不计:那是该依赖的发行版本,已记在 `dependencies` 中;C++ 标准库与编译器运行时的库(引擎为读取它们的 C 库下限所列的同一组名字)的节点不计:C++ 库的范围是它自己的一项,那些节点记的是它的 ABI,不是它的发行版本 |
| `libstdc++ >=15`、`libc++ >=22`、`msvc-stl >=14.44` | 制作所用的 C++ 标准库的主版本,Microsoft 的取工具集的 `14.<N>`。接口为 C++ 的腿有这一项;含 C++ 目标文件的静态库也有,它所用的标准库由使用方的链接供给。只含 C 的库与接口为 C 的共享库没有这一项,cl.exe 制作的腿以 `msvc` 的范围代替它 |
| `c++ >=17` | 该腿接口的语言级别,接口为 C++ 时有这一项 |
| `msvc >=19.44` | cl.exe 的版本 |
| `msvc-crt ==md` 或 `==mt` | 目标文件所用的 C 运行时形式(`/MD`、`/MT`);目标为 MSVC ABI 时恒有,与编译器无关 |
| `macos >=13.0` | 部署目标 |

腿的**接口为 C++**:包发布模块单元,或库含 C++ 目标文件且有公开头文件包含 C++ 标准库的头文件(尖括号中的名称不带扩展名)。
其余的声明在同一目标的两种标准库之间 ABI 相同,不另作要求。

除 `msvc-crt` 外各项都是下限。一条腿供制作它的版本及以后的版本使用,因此发布者**应当**以能够编译该库的最低版本的工具链制作每条腿。

静态腿的版本节点从同一构建链接出的一个不发布的共享库读取。该链接把库自己的名字绑定在库内,并接受代码段中的重定位:归档可以含
与位置相关的代码(多为汇编),它不影响所引用的版本。该库链接不成时,`requires` 不含 C 库的范围,打包以降级说明这一点。

归档中的引用不带版本,版本由使用方的链接给出。因此静态腿的每个名称取该 C 库定义它的最早节点(mcpp >= 2026.12.27.1),
即最早含有该名称的发行版本;含有共享库的腿取其链接所绑定的节点,两种形式同在一条腿时亦然。例:glibc 2.44 将 `pow` 定义为 `GLIBC_2.29`
与 `GLIBC_2.2.5`,归档记 `glibc >=2.2.5`,共享库记 `glibc >=2.29`。

**状态:已实现**(mcpp >= 2026.12.26.1)。

### 4.10 以接口使用镜像

本机程序(目标为 Linux、macOS 或 Windows 的行)使用一个库包时,目标自己的腿在先(§4.8)。包没有该目标的腿时使用它的接口
(`[distribution.interface]`),以下条件**必须**全部成立:

1. `complete_on` 含目标的系统;
2. 每个 `images` 都有本机架构的一份;
3. 本次的编译器在 `compilers` 之中;
4. 镜像腿的 `c++` 范围接受本次构建的语言级别;
5. 图中该包之下的每个库也满足以上各条。这些库随之同样以接口使用,包括有本机腿的:同一个库在一个进程中只有一份。

有一条不成立时,直接取用的库包(以 `path`、`git` 或索引)被拒绝,诊断在标签的比较之后写出这一条。

**图中的包。** 以接口使用的包在图中换为它的 `sources` 与 `modules`,头文件目录为 `interface.include_dirs`;包的 `include_dirs`、
库文件、链接陈述与 `[target.<sel>]` 表**禁止**取用,接口宏取镜像腿的值。镜像的代码对层(`requires` 中的 `mcpp:` 项)、ABI、
openkal 的接口与机器的要求在镜像自己的目标上满足,**不得**向使用方提出。`carrier` 作为该包的一个依赖解析,与只由它引入的包一起
写入 `mcpp.lock`,`origin = "platform"`。各接口的摘要(§4.8 `role = "interface"`)在使用之前核对。

**运行时。** 镜像所需、而以接口使用的各包都没有的共享库,取自镜像目标的基座包(SPEC-002 §2.5.1),即其 `[[runtime.artifacts]]`
中该目标的 `shared-library`。基座包依次为工程、本机配置为该目标陈述的 `sysroot`,以及该目标的平台(SPEC-013 §2;工程与本机配置的
选择照常适用)所陈述的;平台包只被读取,不是图中的包,它的工具与构建程序不参与本机程序的构建。镜像腿的 `requires` 中该库的范围以基座包的版本核对,不满足时拒绝。基座包没有所需的库时拒绝,并指名镜像与它
所需的文件。

**放置。** 镜像与它们所需的共享库缺省写入使用它们的每个程序、测试与共享库;对该依赖写 `linkage = "shared"` 时(或整图的
`dependency_linkage = "shared"`)作为文件置于其旁,打包时随程序携带。构建输出对每个这样的包写出一行,含镜像的目标与放置;
`resolution.json` 的 `graph.packages[].images` 记录同样的内容、镜像的文件名与运行时所属的基座包。

**携带的文件。** 引擎把写入程序的文件合为一个目标文件(ELF、COFF 或 Mach-O;`x86_64` 与 `aarch64`),加入含有载体目标文件的
每个链接,不经过目标的编译器。它定义一个符号 `mcpp_carried_files`,只在所在的映像内可见;没有要携带的文件时照样定义。载体由它读取,
引擎不认识载体的名称。其内容不含重定位,数均为小端:

| 位置 | 内容 |
|---|---|
| 0 | `u32` 格式,为 1;`u32` 文件的个数 |
| 8 起,每个文件 24 字节 | `u64` 名称的偏移,`u64` 内容的偏移,`u64` 内容的字节数;偏移从符号起算 |
| 其后 | 各名称(文件名,以零结尾);各文件的内容,每个从 16 的倍数开始 |

载体遇到更高的格式时**必须**拒绝。

**状态:已实现**(mcpp >= 2026.12.26.1)。

### 4.11 以库包代替源码

`try-prebuilt`(SPEC-004 §21)覆盖的包,索引版本条目以一个键指明它的库包:`mcpp_prebuilt = "xim:<包>@<版本>"`。早先的
mcpp 忽略该键。实现为构建目标所在的系统取得该包的文件,不向任何环境登记,已在存储中的不再取得。没有自己系统的目标
(openkal、裸机、Web)取本机系统的包。另一系统的包是否已在**必须**由提供者判定,存储中有其目录不足为凭:实现在每次规划时
请提供者取得它,提供者保留完整且为当前打包修订的载荷(不下载),放置不完整的,并等待正在放置中的;不能询问时(离线且未指明
归档目录)取已在且未标记为未完成的载荷。

**核对。** 按次序,第一条不满足时从源码构建,构建输出写出右列的说明。

| 次序 | 条件 | 说明 |
|---|---|---|
| 0 | 包内清单陈述 `[distribution]`,且 `format` 为本实现所认识 | `it states no [distribution]`、`it needs a newer mcpp` |
| 1 | `source` 是所解析条目的包与版本;条目给出摘要时 `source_sha256` 与之相同 | `the prebuilt was made from another source` |
| 2 | 请求的 feature 都在 `features` 中;`features` 多出的 feature 不定义接口宏,其 `[feature-deps]` 已在图中 | `the prebuilt has no feature 'xds'` |
| 3 | `dependencies` 中的每个依赖:编译 C++ 单元的与制作时版本相同;只编译 C 或没有源文件的不低于制作时版本 | `the prebuilt was made with abseil 20250512.1, this build has 20260107.0` |
| 4 | 条目的元数据(SPEC-004 §22)除表 `interface` 外,包内清单都以相同内容陈述;`mcpp pack` 不写它们,因此使用方的构建程序可以读取的包从源码构建 | `the prebuilt does not hold its metadata 'demo'` |
| 5 | 本次构建不取用只有源码给出的内容:它的程序(依赖边的 `tools`、`artifacts`,或已启用 feature 的 `tools`)、它供给的层;它放置在程序旁的每个文件,预构建也放置(§4.8),通配符以它填充的目录比较 | `this build takes its program 'protoc'` |
| 6 | 本次构建不对该包打补丁,不写与制作时不同的接口宏值,整图没有方言标志(`dialect_cxxflags`) | `this build defines GRPC_X for it` |

**腿。** 取目标三元组的腿;同一三元组按 C++ 标准库分列时取本次构建的一条。它的 `requires` 中每一条范围都由本次构建
满足时可用:`c++` 是语言级别,`libstdc++`、`libc++` 是标准库主版本,`msvc-stl` 是 Microsoft 标准库的工具集,`glibc` 是目标的 C 库版本,`msvc` 是 cl.exe 的版本,`msvc-crt`
是 C 运行时的形式,`macos` 是部署目标,运行时的范围(如 `libokrt`)以本次构建基座包的共享形式文件名(去扩展名)命名,值是该基座包的版本(以源码层构建时静态库只引用 C 与 C++ 的名字,
不受此项限制);本实现不认识的名称视为不满足。没有可用的腿时按 §6.1 使用镜像接口,仍不可用则从源码构建,说明取最
接近的原因。

**取用。** 该包以库包的接口与链接陈述代替其编译单元;名字、版本、来源与锁文件仍是源码条目的,它对自己在依赖图中位置的陈述
亦然:feature 及其宏,`provides`、`exclusive`、`requires`,`[runtime]` 中对运行时的要求,以及 `[xlings.dependencies]` 中
不限于构建(`when = "build"`)的工具。它的依赖按同一规则各自决定;库包的 `[dependencies]` 未列出、又没有其他使用者的依赖不编译。

**链接产物的检查。** 有 `[distribution]` 的库包,无论经 `try-prebuilt` 还是以 `path`、`git`、索引直接取得,链接的产物
按其所在腿的 `requires` 判断,不再比较 `abi` 标签中的编译器、C++ 标准与标准库的版本;标准库本身仍须相同(§4.8)。

以共享库给出 C++ 接口、该共享库自身需要共享 C++ 运行时、且同一目标没有静态库的腿,链接它且未写明 `cxx_runtime` 的
程序与测试取该库的契约,即进程的运行时,与本次构建自己的共享库同一规则(SPEC-002 §2.5.1);写明的契约照旧,不因此
拒绝。自带运行时的库与 C 接口的库不改变使用方的契约。

目标为另一系统或架构时取该系统的库包:只放置文件,位于提供者的 home 中该系统的一处(`systems/<系统>-<架构>/`),不登记,也不
运行其中的程序。提供者是另行安装的 xlings 时(`[xlings] provider`),它须支持 `--system`(xlings >= 2026.12.25.1),不支持时从源码构建。

**状态:已实现**(mcpp >= 2026.12.26.1)。

## 5. 容器

### 5.1 压缩

`--compress <zstd|gzip|xz|none>[:<level>]` 与 `[pack] compress` 选择 `tar` 的压缩:mcpp 自己写出 ustar 归档(按
路径排序;长名与链接目标用 pax 头;属主为 0,时间为 0,模式 0755、0644、0777),以自带的编解码器(zlib、zstd、
liblzma)压缩,不调用 `tar` 等外部程序;产物扩展名为 `.tar.gz`(缺省)、`.tar.zst`、`.tar.xz` 或 `.tar`。级别
范围:gzip 1–9,zstd 1–22,xz 0–9;写出的级别照用(含 `xz:0`、`zstd:1`),未写时为 gzip 的缺省(6)、zstd 19、xz 6。`zip` 的条目在变小时以 DEFLATE 压缩(`gzip[:<level>]` 设定级别),否则存储;
`none` 时全部存储。单文件的载荷总是一个 zstd 帧(启动器只解 zstd),`none` 取级别 1。okb 中的映像不压缩(SPEC-013 平台插件的格式规定)。同一棵树的
归档在每个宿主上字节相同:gzip 成员不带名字与时间、系统字节为 255,zip 条目使用固定日期。

**读取归档**(`--merge`、`mcpp emit xpkg --package`)在进程内完成,读取 ustar、pax 与 GNU 长名及首项为 `./` 的
归档,zip 的每个条目校验 CRC-32。写出任何文件之前拒绝:绝对路径或含 `..` 的条目、位于链接条目之下的条目、重复的
条目、指向树外的链接(链接目标逐段解析);链接在全部文件之后创建;目标目录必须不存在或为空。

### 5.2 单文件

| 组合 | 产物 | 运行 |
|---|---|---|
| 原生目标,`vendored` 或 `self-contained` | 引擎的启动器,携带暂存树的一个 zstd 帧 | 首次运行把树解到用户缓存,之后直接执行 |
| 原生 Linux 目标,`--linkage static` | 静态启动器加静态程序 | 同上,不依赖任何系统库 |
| openkal 目标 | 平台的载体,携带映像,或全部映像的一个 zip | 载体经加载器库从内存加载,不写盘 |
| WebAssembly 目标 | 不产出(§1.5) | — |

原生目标的启动器:

1. 源码随引擎提供,每次打包写入 `target/single-file/<name>/`(依赖 mcpplibs.os 与 zstd)并为目标构建:Linux 上为
   静态(musl),macOS 上为 `vendored`,Windows 上为 `system`;它只做校验、解压与执行。树暂存在
   `target/single-file/stage/` 下;产物为 `target/dist/<name>-<version>-<triple>`(Windows 上带 `.exe`)。
2. 载荷是暂存树的记录流(`MCPPTREE1\n`,每项为类型字节 `d`/`f`/`x`/`l`、32 位路径长度、路径、64 位数据长度、数据;
   小端,按路径排序)的一个 zstd 帧,帧写明内容大小与内容校验和。
3. 缓存根:`$XDG_CACHE_HOME`,未设置时 `~/.cache`(Linux);`~/Library/Caches`(macOS);`%LOCALAPPDATA%`
   (Windows);其下为 `mcpp/single-file/<载荷的 sha256>/`,该摘要由 mcpp 打包时写入启动器。
4. 解压时**必须**校验帧的内容校验和,不符时不解开;解到同一目录下的临时名(`.<摘要>-<进程号>`),全部文件写完后
   写入 `.mcpp-complete` 并以不替换的方式改名到位;**禁止**使用没有 `.mcpp-complete` 的目录;另一次运行先改名到位时
   使用它的结果;缓存目录在 POSIX 上只对当前用户可写,`mcpp/`、`single-file/` 或摘要目录为符号链接或属于其他
   用户时启动器拒绝运行。
5. 以原有的参数执行树中的程序(`bin/<name>`;self-contained 的 Linux 树为根部的包装脚本;Windows 树为根部的
   `<name>.exe`),退出状态即程序的退出状态;启动器自身失败(载荷不可读、校验不符、无法执行)时写出原因并以 127 退出。

openkal 目标的单文件:载体携带一条腿的映像本身(映像不引用其他映像时),否则携带该腿全部映像的一个 stored zip,
各映像数据按 64 KiB 对齐,`mcpp_carried_name` 为入口映像(SPEC-013 §11);每条腿 × `--systems` 在该腿架构上的每个
系统(缺省为本机系统)各写一个文件 `<name>-<version>-<os>-<arch>`(Windows 上带 `.exe`),即覆盖"腿 × 系统"的最少
载体文件;多于一个文件时 `-o` 只能是目录。`--systems all` 略去本 mcpp 不构建的行,各写为未覆盖。运行时不写盘。

### 5.3 一个文件在多个系统上运行(`polyglot`)

单文件的载体模型(SPEC-013 §11)有两种:`row`(§5.2,每个 `<os>-<arch>` 一个原生程序,运行时不写盘,能被直接 execve)
为缺省;`polyglot` 以 `--pkg-format polyglot`(或 `[pack] format`)选择(mcpp#849)。

1. **范围**:只用于 ok 映像的目标;它把 §5.2 的映像单文件(每条腿 × `--systems` 的每个系统;未给出 `--systems` 与
   `[pack] systems` 时为 `all`)组装为一个文件 `<name>-<version>.exe`;不含 Windows 程序时为 `<name>-<version>`。
   `runs_on.self` 为各单文件的 `<os>-<arch>` 之并;本 mcpp 不构建的行写为未覆盖(§4.7)。
2. **布局**:至多一个 Windows 程序(PE32+,未签名)在前;`--systems all` 而腿有两种架构时为 x86_64 腿的程序,其余腿的
   Windows 程序写为未覆盖,原因写明它由 `--pkg-format single-file` 单独写出(Windows 11 on ARM64 以转译运行 x86_64 的程序;
   v2.12):其 DOS 头写为 `MZqFpD='` 开头的 shell 赋值,PE 头按文件对齐
   后移,节表、`SizeOfHeaders`、符号表与调试目录中的文件偏移随之修正,PE 本身的字节不变;其余系统的单文件原样依次附在
   PE 之后;最后是 POSIX 脚本。头部的脚本只读取文件末尾的脚本并求值。不含 Windows 程序时文件以 `#!/bin/sh` 开头,其余相同。
3. **启动**:Windows 把文件作为 PE 启动。POSIX 上文件**不能**被直接 execve(ENOEXEC),经 `sh <文件>` 启动,或由把被拒绝的
   文件作为脚本运行的 shell 启动。脚本按 `uname -s`、`uname -m` 选出本系统的程序;文件不含它时以状态 126 退出并写出所含的
   系统。
4. **缓存**:脚本把本系统的程序写入 §5.2 第 3、4 条的缓存目录 `<缓存根>/mcpp/single-file/<程序的 sha256>/`,规则相同:
   临时名 `.<摘要>-<进程号>`、写完后写入 `.mcpp-complete`、不替换地改名到位、另一次运行先到位时使用它的结果、
   `mcpp/` 与 `single-file/` 与摘要目录为符号链接或不属于当前用户时拒绝、`single-file/` 只对当前用户可写。写入后**必须**
   以 `sha256sum`、`shasum -a 256` 或 `openssl dgst -sha256` 校验,不符或无校验工具时不放置。之后的运行直接执行缓存中的
   程序。脚本自身失败时写出原因并以 127 退出。`row` 的"运行时不写盘"不变。
5. **签名**(§7):各系统的程序在组装前各自签名(Windows 程序除外),组装后的文件最后签名;Authenticode 把证书附在文件末尾,
   之前的字节与偏移不变,POSIX 上照常运行。
6. **与其他选项**:`polyglot` 不进 `--pkg-format` 列表(§5.4);`--compress` 与 `--mode` 的规则同 `single-file`;
   `mcpp run --pkg-format polyglot` 在 POSIX 上经 `sh` 启动它;`mcpp emit xpkg` 拒绝它(§8)。

### 5.4 容器列表

`--pkg-format`(与 `[pack] format`)可以是逗号分隔的列表,如 `tar,okb`:一次构建、一棵暂存树,依次写出各容器。

- 列表只能含读同一棵暂存树的容器:`tar`、`zip` 与提供者的格式;`dir`、`single-file`、`polyglot` 不进列表。
- 列表时 `-o` 只能是目录(§1.4)。`--compress` 只作用于列表中的引擎容器;列表中没有引擎容器时拒绝。
- `self-contained` 的树而列表只有 `okb` 时拒绝(okb v1 只含映像)。okb 含哪些架构由腿决定。
- `mcpp run --pkg-format` 不接受列表;`single-file` 与 `polyglot` 直接运行(`polyglot` 在 POSIX 上经 `sh`),`tar`、`zip`、`dir` 被拒绝。

## 6. 包格式提供者

一个包以构建程序的 `mcpp::provides_pack_format("<name>")` 声明一个格式,以 `role = "artifact"` 的 action 生成产物
(SPEC-007)。`--pkg-format <name>` 找到图中声明该名字的包,在第二遍准备中把暂存树交给它:暂存树目录
(`mcpp::pack_stage_dir()`、`${mcpp.stage_dir}`)、其中的 `mcpp-package.json`、`MCPP_PACK_*` 环境;它报告的终端
输出即产物。未知的名字被拒绝,消息列出图中可用的格式。

`-o <目录>/` 时,产物以其名字写入该目录,它消费的同一提供者的输出中位于产物所在目录之下的,按相对产物的位置一并写入
(v2.8):产物在运行时从其旁读取的文件(网页的脚本与模块)随它交付。每个目标位置被替换,该目录中的其他内容不变。

提供者**可以**以 `mcpp::pack_program("<program>")` 陈述它从被打包的包的哪个程序组装产物(构建程序协议 19,
2026.11.16.1)。陈述与 `provides_pack_format` 一样无条件给出:程序在打包的第二遍之前选定。未指名程序的
`--pkg-format <name>` 打包该程序;命令行指名的程序优先;所请求格式的提供者陈述了不同的程序时拒绝并列出各项;
陈述的程序不在本次构建中时拒绝,消息指名提供者。提供者在第二遍中没有提交 `role = "artifact"` 的 action 时,
拒绝消息列出它在这一遍中陈述的警告与降级(`mcpp::warning`、`mcpp::report`),作为它不提交的原因。

库目标(`lib`、`shared`)的打包复用库包暂存树(SPEC-014 v2.11,mcpp >= 2026.12.18.1):`mcpp pack <lib> --pkg-format <name>`
把库包暂存到 `target/dist/<name>-<version>-<tag>`(单腿)或 `<name>-<version>`(多腿);一棵树携带该次打包的全部腿,
每条腿的库在它的目录下(§4.8)。树含 `mcpp.toml`、`mcpp-package.json`、`interface/`、`include/`(有头文件接口时)、
`lib/<腿>/`(库及其 `.pc`/`.cps` 描述)、`share/licenses/<包>/`(许可证文件 §4.5.1)与树根的 README 及
`[pack] include` 文件;同名的兄弟文件 `<目录>.stage-manifest` 写出它的暂存清单,其中 `closure = not-walked` 并给出
理由为库树不解析依赖闭包。提供者的格式只消费单腿库树:第二遍准备把该树作为 `pack_stages` 中该包的树交给声明
`<name>` 的提供者,提供者以 `${mcpp.stage_dir}` 或 `mcpp::pack_stage_dir()` 读取它;多腿库包的树只由内置容器写出,
不交给提供者(见下文)。库包暂存的 `mcpp-package.json` 的 `files` 以 `role` 与 `leg`
陈述每个文件;提供者**必须**按 `mcpp-package.json` 的 `files` 放置文件,把 `role = "interface"` 的
`interface/<单元>` 文件安装到分发目录(例如 `/usr/include/<name>/`),并**禁止**安装 `mcpp.toml` 与
`mcpp-package.json`,由自身决定其余文件的安装布局(例如 Debian 与 RPM 库包的文件位置)。

可提供的格式集合取规划所得各腿依赖图声明格式的并集:在任一腿的图中声明的提供者格式都是已知格式,未知格式
在编译前被拒绝并列出并集。库目标的多腿打包**必须**拒绝提供者的格式,因为提供者消费的是一棵单架构的暂存树;拒绝消息
**必须**给出出路 `--target <三元组>` 或内置容器 `tar`、`zip`、`dir`,且拒绝发生在编译之前。库目标与容器列表、
`single-file`、`polyglot` 的拒绝规则与程序相同:库包一次写一个格式,且 `single-file` 与 `polyglot` 打包程序;列表的
拒绝消息写出格式列表及其来源(`--pkg-format` 或 `[pack] format`)。提供者的格式用 `-o <目录>/` 时,产物放在终端
输出存在性校验之后、以其名字写入该目录;目录在写入产物时才创建,因此写入之前失败的打包不创建该目录。产物 action 的识别、
存在性与中间/终端分类、`-o` 复制与报告与程序打包共用一份实现。

平台插件(SPEC-013 §12)**可以**在平台阶段声明包格式与 artifact action;平台阶段的指令表因此包含 `pack-format`
与 `role = "artifact"` 的 action(其他角色的 action 仍被拒绝)。该平台的目标打包时,这些格式与引擎的格式并列。

`mcpp pack --list-formats` 规划这次打包会构建的目标(`--target`,多次给出时取最后一个;未给出时为工程的目标)而不构建,
列出引擎的格式与该目标的依赖图(含其平台)声明的格式(2026.10.29.1)。

### 6.1 接口提供者

库包的一条腿由平台的加载器运行时(ok 映像),本机程序不能链接它,需要另一个接口:定宽类型的声明与转发的代码。接口由
**平台所指明的程序**生成,引擎不认识它的内容(SPEC-013 §1.1 `interface`):

```toml
[platform]
interface = ["openkal-interface", "{request}"]

[platform.tools]
openkal-interface = "openkal-interface@0.10.0"
```

`mcpp pack` 在全部腿构建并暂存之后启动该程序一次,请求含该平台的每一条共享腿;没有共享腿时不启动。程序只为库的打包构建,不属于其他
构建的工具。`{request}` 是下列 JSON 文件的绝对路径;程序把文件写入 `out`,把回答写入 `result`,然后以 0 退出。以其他状态退出时
没有接口:包的元数据(对这个目标而言,SPEC-004 §22)有表 `interface` 时打包失败;没有陈述时包照常写出而不带接口,以降级说明原因。二者都写出它的标准错误。

```jsonc
{
  "kind": "mcpp.interface-request", "version": 1,
  "package":      { "name": "compat.zlib", "version": "1.3.2" },
  "source_root":  "/…/zlib-1.3.2",            // 源码包的根;settings 中的路径相对它
  "root":         "/…/stage",                 // 暂存树的根;以下的相对路径都相对它
  "include_dirs": ["include"],                // 使用方读取公开头文件的目录,按次序
  "headers":      ["zlib.h", "zconf.h"],      // 使用方以 #include 写出的名字
  "modules":      [ { "name": "text", "source": "interface/text.cppm" } ],
  "defines":      ["ZLIB_CONST=1"],           // 使用方得到的宏
  "standard":     "c++23",
  "settings":     { },                        // 源码包的元数据表 interface,原样
  "legs": [ {
    "name": "x86_64-openkal", "arch": "x86_64",
    "image": "lib/x86_64-openkal/shared/libz.okso",
    "compiler": "/…/clang++",                 // 编译该腿的编译器,与使用该库的单元在这次构建中所用的词
    "words": ["--target=x86_64-unknown-none-elf", "-isystem/…"]
  } ],
  "native": ["lib/x86_64-linux-gnu/libz.a"],  // 同一次打包中本机各腿的库文件;没有时为空
  "out":    "/…/stage/interface-c",
  "result": "/…/interface-result.json"
}
```

```jsonc
{
  "kind": "mcpp.interface-result", "version": 1,
  "include_dirs": ["."],                      // 以下的相对路径都相对 out
  "sources":      ["src/z.c"],                // 使用方编译的单元
  "modules":      [],                         // 使用方编译的模块单元
  "carrier":      { "name": "openkal-run", "version": "^0.10.0", "features": ["carried"] },
  "library":      { "name": "text-c", "sources": ["library/text.cpp"], "cxxflags": ["-fno-access-control"] },
  "compilers":    ["gcc", "clang"],           // 能够编译这些单元的编译器;省略时不限
  "systems":      ["linux", "macos", "windows"],
  "missing":      [ { "name": "gzdopen", "at": "zlib.h:1345", "why": "a file descriptor", "systems": ["windows"] } ],
  "left_out":     [ { "header": "zlib_windows.h", "why": "'windows.h' file not found" } ]
}
```

- **`words`** 是引擎陈述的语言级别以外的词:目标、平台与配置的词(同 `mcpp-contract.json` 的 `compile.cxx`),各依赖公开的头文件目录,
  以及找到 `std` 与各依赖模块的词。库自己的目录与私有的词不在其中,库的公开目录为 `include_dirs`。
- **`library`** 是边界在库一侧的部分,没有时省略,连同各源文件所在的目录都不随包发布:引擎把 `sources` 作为依赖该库包的一个共享库,对每条腿各构建一次(`cxxflags` 加在
  这些单元的词之后,可省略),沿用该工程对工具链、平台与目标的陈述。所得的映像按平台的 `shared` 命名,置于库的映像旁,列在
  `interface.images` 的最前,在清单中的角色为 `interface-image`。库自己的映像因此与 openkal 程序所用的是同一份
  字节。
- **`missing`** 是接口中不能提供的声明,各附位置与原因;`systems` 省略时指全部系统。引擎由 `systems` 去掉有缺少的系统,得到
  `complete_on`,并在打包报告中按系统写出缺少的个数与前几项,全部列在 `mcpp-package.json` 的 `interface.missing`(`left_out` 列在 `interface.left_out`)。
- **`left_out`** 是没有收入接口的头文件,各附原因:包没有陈述接口由哪些头文件组成时,不能单独编译的头文件属于其他系统,或是
  包含它的头文件的一部分。打包报告写出个数与前几项。没有时省略。
- **`native`** 供程序区分"镜像没有导出"与"这个库在该配置下本来就没有":头文件声明而镜像与本机各腿都没有的函数不是缺少。
- 接口不完整不是错误:包照常写出,所缺的系统不列入 `complete_on`。
- 请求与回答各有自己的 `version`。程序遇到更高的请求版本时**必须**拒绝;引擎忽略回答中不认识的键。回答中的路径指向 `out` 之外时拒绝。

**状态:已实现**(mcpp >= 2026.12.26.1)。

## 7. 签名

`[pack] sign = ["<prog>", ..., "{}"]` 在写容器之前对暂存树中角色为 `program`、`image`、`library`、`loader` 的每个
文件与 Windows 启动器(`bin/<name>.exe`)运行一次,也对每个单文件运行一次,`{}` 为文件路径;`polyglot` 的顺序见 §5.3 第 5 条;一个包格式提供者或构建插件**可以**代替它签名。任一次失败
使打包失败,写出 argv 与输出。签名后 `mcpp-package.json` 重新计算摘要。

## 8. 分发描述

`mcpp emit xpkg --package <归档> [--package ...] --url <前缀> [-o <文件>] [--name <名>]` 由本命令写出的包的 `mcpp-package.json`
生成 xim-pkgindex 条目(spec 2),资产地址为 `<前缀>/<文件名>`。每个归档各以一个 `--package` 给出;其后不带选项的
词(例如 shell 通配展开的第二个文件)被拒绝,而不是不加描述。

- 树是一个资产,`runs_on`(§4.7)为空时拒绝。`mode` 不是 `self-contained` 的树由机器提供运行器,写一张 `openkal` 表
  (xpkg §4.10):版本项列出全部架构与同一个 URL、sha256;启动其程序的运行器写为 `deps.runner`(`launch.needs`,xpkg
  §4.8),机器另需提供的运行时写为 `deps.runtime`。`runs_on` 覆盖到的每个系统(`linux`、`macosx`、`windows`)另写一项
  `inherits = "openkal"` 与以平铺列表写出同一批包的 `deps`,供不认识 `openkal` 表的宿主(xlings 2027.1.2.1 之前)读取
  (mcpp 2026.12.31.2 之后的发布)。`self-contained` 的树携带运行器,每个系统一项只写 `runs_on` 覆盖到的架构,URL 与
  sha256 相同,不写 `openkal` 表。
- 树以文件与格式注册映像(`file`、`format = "ok"`),由宿主的格式表启动。包陈述 `launch.needs` 时,上述 `deps` 与注册的
  `runner` 写出它:宿主自带的运行器较旧时,映像由条目安装的运行器启动(mcpp >= 2026.12.24.1);没有陈述时条目不写运行器。
  运行时由机器提供的包(`deps`,§4.5)另依赖它的包,`install()` 以索引的 `library.run_time` 把它置于映像旁(§8.1;
  mcpp >= 2026.12.26.1)。
  依赖带命名空间:不带命名空间的名字在家目录列出的第二个索引也有同名包时有歧义,xim-pkgindex 拒绝它。
- 各系统各架构一个的包:每个系统一项,一个以 `${arch}` 代替架构的 URL 与每个架构的 sha256;文件名除架构外不同时
  拒绝。单腿包按其**程序**运行的系统与架构描述:腿为 Linux(Android 除外)、macOS 或 Windows 的三元组时,为该三元组的
  系统(`linux`、`macosx`、`windows`)与架构。程序不是任何系统的程序时(WebAssembly 包、Android 与 iOS 应用、裸机
  映像、平台未声明运行器的 ok 映像包),条目**必须**被拒绝,消息写出包、三元组与出路:WebAssembly 包以 `dist-web`
  发布为页面,ok 映像以平台的树(`--target openkal`)或单文件描述。原因:条目的
  `xpm.<系统>` 安装该系统的程序,`archs` 为机器架构;WebAssembly 包没有启动器,其程序由 JavaScript 引擎运行,
  `wasm32` 不是任何系统的机器架构;一个 `.oke` 需要运行器(2026.10.29.1)。
- 安装把归档的唯一顶层目录移到安装目录。该目录以归档命名(`mcpp pack` 的写法),安装取下载文件的名字去掉扩展名,
  对每个系统、架构与索引日后追加的版本都成立;打包后改名的归档与 xim 不解开的文件(非 `.tar.gz`、`.tar.zst`、
  `.tar.xz`、`.tar`、`.zip`)在写出条目时被拒绝;配置以 xvm 注册程序(树为 `bin/<name>`,Windows 上为
  `bin/<name>.exe`;单腿原生包为程序所在的目录)。各系统的包把程序放在不同目录时(Windows 的程序在包根,POSIX
  的程序在 `bin/`,包根为便利脚本),条目按系统写出各自的目录(`bindir[os.host()]`)。

- `polyglot` 文件(§5.3)被拒绝,消息写出它是 polyglot 文件与出路(树或单文件):条目安装一个系统的包,xlings 直接启动
  所安装的程序,POSIX 系统不直接执行该文件。

不带 `--package` 时 `mcpp emit xpkg` 照旧生成源码包的描述。

### 8.1 库包的描述

- 条目的 `package.name` 缺省为包自己的名字;`--name <名>` 写明索引称呼它的另一个名字(如 `compat.zlib` 在 xim 中为
  `zlib-dev`),该名**必须**由字母、数字、`.`、`_`、`+`、`-` 组成并以字母或数字开头,否则拒绝(`package-name-form`);
  不带 `--package` 时该名另须为一段(SPEC-001 §3.2)(mcpp >= 2026.12.26.1)。
- `mcpp pack` 为库目标写出的包**必须**带 `mcpp-package.json`(`kind = "library"`,§4.5),它是 mcpp 对该包的权威
  描述。`.pc` 与 `.cps` 是由同一组事实生成的、写给其他构建系统的写法,mcpp 不读回它们。
- 库目标的归档**必须**含包中每个编译单元的目标文件,已发布的接口单元也在内:以源码编译这些单元的使用方只取其 BMI,只用头文件的
  程序与其他构建系统从归档得到它们的定义(mcpp >= 2026.12.31.1;此前归档不含已发布单元的目标文件)。
- 暂存树的形状是发行版包格式提供者重装该树时的契约:目录分为 `interface/`、`include*/`(§4.8)、`lib/<腿>/`(腿的目录,§4.8;含
  `pkgconfig/` 与 `cps/`)、`share/licenses/<包>/`、树根的 README 与 `[pack] include`、`mcpp.toml` 与
  `mcpp-package.json`。重写路径的提供者**必须**验证描述的形状并拒绝缺少该形状的描述。带头文件接口的包每条腿的
  `.pc` **必须**带 `prefix=${pcfiledir}/../../..` 与 `libdir=${prefix}/lib/<三元组>` 两行,`.cps` **必须**带
  `@prefix@/lib/<三元组>` 开头的前缀路径,模块清单的路径以 `@prefix@/interface/` 开头;腿的目录为 `<三元组>/<库>` 时 `prefix` 多一级 `..`,`libdir` 与前缀路径写
  该目录(提供者只消费一次构建的树,即前一种形状);不符合这些行的描述**必须**被拒绝,而不是携带暂存路径安装。
- 每条腿写出 `lib/<腿>/cps/<身份>/<身份>.cps`,带头文件接口的包另写出 `lib/<腿>/pkgconfig/<身份>.pc`
  (`[pack] descriptions` 所选的那些),在 `mcpp-package.json` 中角色为 `metadata`。`.cps` 合乎 CPS 0.15.0:`cps_path`
  为 `@prefix@/lib/<腿>/cps/<身份>`,`compat_version` 按语义化版本,`platform` 取自该腿的三元组与 C++ 标准库,一个
  以包名为名的组件(静态库为 `archive`,共享库为 `dylib`,PE 上导入库为 `link_location`),`includes` 为包的各头文件目录(§4.8),
  `ldflags` 的 `-l` 词为 `link_libraries`,依赖以其包自己的身份 `<命名空间>.<名>` 写为包一级的 `requires`(`.pc` 的
  `Requires.private` 相同;2026.12.31.1 之前缺省命名空间的包不带命名空间)与组件一级的
  `<依赖>:<名>`(静态库的 `private` 依赖为 `link_requires`,共享库不写),兼容标签为 `x_mcpp_abi`;接口宏
  写为 `definitions`,`.pc` 写为 `Cflags` 中的 `-D`。每条腿一个目录,因为读者(CMake 4.5)不比较 `platform`。
- 发布模块接口的包写出一份模块清单 `interface/<身份>.modules.json`(`descriptions` 含 `"cps"` 时),格式为 P3286 的 1.1:每个已发布的
  模块单元一项(`logical-name`、`source-path`、`is-interface`、`is-std-library`),`source-path` 相对清单所在的目录,接口所需要的
  实现分区以 `is-interface = false` 列出。清单与单元在同一目录,因此移动该目录的提供者只重写 `.cps` 中指向它的路径;它的角色为
  `interface`,计入 `interface/` 的摘要(mcpp >= 2026.12.31.1)。
- 包的模块在 `.cps` 中是单独的组件 `modules`(`type = "interface"`),`requires` 为包的库组件与接口所导入的各依赖的
  `<依赖>:modules`,`compile_features` 为包编译所用的 C++ 标准,`configurations`(`Release`,`dev` 配置为 `Debug`)之下的
  `cpp_module_metadata` 指向清单(CMake 4.3 至 4.5 只在配置之下读取该字段)。以包名为名的组件**禁止**指向清单:读者为链接它的每个
  程序编译清单中的单元,而只用头文件的程序的编译器与生成器可以不支持模块。没有头文件接口的包以 `modules` 为默认组件;名为
  `modules` 的包只有一个组件(mcpp >= 2026.12.31.1)。
- `.pc` 没有描述模块的字段:只有模块接口的包不写 `.pc`,说明为 `pack/no-header-interface`。既无头文件也无模块接口的库两者都不写,
  插件(以其陈述的接口打开)不说明。
- 条目的 `description`、`licenses`、`repo`,包内清单 `[package]` 的同名键,以及 `.pc` 的 `Description` 与 `URL`,都是包对自己的
  陈述(§4.5);没有描述的包写出它的名字与版本(mcpp >= 2026.12.26.1)。
- `mcpp emit xpkg --package` 为库包写出的条目含归档的地址与摘要、`mcpp = "mcpp.toml"`、各系统的 `deps`,以及对索引的
  `xim.pkgindex.library` 的两次调用;条目**禁止**以 `pcall` 调用它,没有该模块的索引不能安装这个条目:

  ```lua
  import("xim.pkgindex.library")
  local legs = { ["linux-x86_64"] = "lib/x86_64-linux-gnu", ["windows-x86_64"] = "lib/x86_64-windows-msvc" }
  function install() return library.install(legs) end
  function config()  return library.config(legs) end
  ```

  `legs` 以 `<系统>-<架构>` 为键(系统为 `linux`、`macosx`、`windows`;架构为规范名,在各系统上相同,如 `aarch64`),值为该系统的
  环境取用其描述的腿的目录。同一系统与架构有两条腿(两个 C 库,或两个 C++ 标准库)时不列入,说明为 `emit/two-legs-for-one-system`。映像的腿不列入:其他构建系统
  不链接它。
- **每个系统与架构写一个归档**:有该系统与架构的库的归档,`deps` 取其中该系统的腿与同架构的映像腿之并;没有这样的库时,为
  含同架构映像的归档,该系统的归档在先,其次为给出的第一个,系统限于包的 `runs_on.with`(§4.7;没有 `runs_on` 的包为全部三个
  系统)。一个系统与架构的库与映像分在两个归档时被拒绝,消息给出合为一包的命令。各架构的归档名只差架构时写一个地址与各架构的
  摘要,否则每个架构写自己的地址与摘要。

- **各次调用的契约**(由索引实现,条目依赖它):
  - `library.install(legs)`:把归档唯一的顶层目录移为安装目录,并核对其中有 `mcpp.toml` 与 `mcpp-package.json`;对
    `legs` 中本环境(家目录的系统与架构)的腿,把它的 `.pc` 与 `.cps` 的路径改写为安装目录下的路径;`deps` 中本架构的映像腿
    列有运行时的包时,对该腿各映像所在的目录执行 `library.run_time`。成功返回 true,否则以原因失败且不留下安装目录。
  - `library.config(legs)`:把该腿的 `.pc` 与 `.cps` 声明进环境(`usr/lib/pkgconfig/`、`usr/lib/cps/<身份>/`);`legs`
    中没有本环境的腿时不声明。本架构的映像陈述 `provides`(§4.5)时,把映像所在的目录登记为环境的
    `lib/openkal/plugins/<接口>/<包>`,接口名中的 `::` 写作 `.`。返回 true。
  - `library.run_time(<目录>)`:在安装目录的 `<目录>/lib/<架构>` 处置放指向本环境运行时目录的链接(xlings 的运行时族,没有时为
    该依赖自身的目录);不能建立链接时复制该目录。`<目录>` 中的 `${arch}` 与该处的 `<架构>` 是本环境架构的规范名。`deps` 没有
    运行时的包时失败。

- **`deps`** 是没有 mcpp 时随该包安装的内容,记于 `mcpp-package.json` 的 `deps`(按腿):
  - 各腿 `requires` 中 C 库的范围(§4.9),静态腿亦然:`xim:<库>@>=<下限>`,只写下限;链接 `libstdc++` 的共享腿另含
    `xim:gcc-runtime@>=<主版本>`;
  - 所发布的各版本依赖,其索引版本条目以 `mcpp_prebuilt` 指明预构建包时:该依赖编译 C++ 单元(含模块接口)的写确切版本
    `xim:<包>@<版本>`,只编译 C 的写 `xim:<包>@>=<版本>`;提供目标侧层的包不列。共享腿的库已含其代码的依赖,只在包发布的
    头文件或模块向使用方展示它时列出:包不发布接口,或该依赖为 `visibility = "private"` 时不列;
  - 没有 `mcpp_prebuilt` 的依赖记于 `without_prebuilt`,`emit xpkg` 以一条说明 `emit/no-prebuilt-dependency` 列出,条目照常
    写出。

## 9. 机器输出

`mcpp pack --message-format json` 打印一个 `mcpp.pack` 信封(docs/50)。`data` 增加:

| 字段 | 语义 |
|---|---|
| `linkage`、`mode`、`pkgFormat` | 三个维度的取值;`pkgFormat` 为第一个容器 |
| `pkgFormats` | 写出的全部容器,按命名的顺序(2026.10.30.1) |
| `legs` | 腿的规范三元组;每腿一个包时为全部包的腿,`artifacts[].targets` 为各自的腿 |
| `systems` | 运行器所属的 `<os>-<arch>` |
| `runsOn` | `{ "self": [...], "with": { "<runner>": [...] } }`,同 §4.7(2026.10.30.1) |
| `artifacts[].sha256` | 每个文件产物的 sha256;目录产物为 `null` |

`artifacts[].format` 保留,与 `pkgFormat` 相同。新字段只增加,不改变已有字段的含义。

库目标的打包的 `data` **不**带程序维度字段 `linkage`、`mode`、`pkgFormat`、`pkgFormats`、`legs`、`systems` 与
`runsOn`,`stage` 与 `stages` 为 `null`;`artifacts[]` 仍然写出每个产物,每项带 `path`、`type`、`format`、`targets` 与
`sha256`。`artifacts[].format` 是本次打包解析后的格式:命令行 `--pkg-format` 的取值,否则 `[pack] format` 的取值,
否则内置缺省值;它不是命令行的缺省猜测。`artifacts[].targets` 为包所携带腿的规范三元组:多腿的内置容器为全部腿,
单腿提供者格式为该腿。

## 10. 判据

1. 每个不合法的组合在任何编译之前被拒绝,消息写出冲突的选择与出路(e2e 954)。
2. `--format` 在 `pack` 与 `run` 上与 `--pkg-format` 等价,并写出警告(e2e 954)。
3. `--target openkal` 是一棵树,在本机架构上经启动器运行;`self-contained` 的树在 `PATH` 上没有运行器时运行;一个
   目标只打一条腿,布局相同(e2e 955、983)。
4. `--merge` 的结果含两个输入的全部腿、系统与文件,摘要一致;冲突与不同版本被拒绝;两个单腿的树合并后启动器
   覆盖两条腿(e2e 957、983)。
5. 单文件首次运行解压一次,再次运行不解压;静态单文件不带解释器;映像的单文件运行时缓存目录中无新文件(e2e 956)。
6. `mcpp-package.json` 的 `files` 覆盖树中每个文件,摘要与文件一致(e2e 954、957)。
7. 树的 `mcpp emit xpkg` 条目为一个资产,只写 `runs_on` 覆盖的系统与架构,并以运行器为依赖;`runs_on` 为空时
   拒绝(e2e 957、961)。
8. `mcpp emit xpkg` 拒绝 `wasm32-emscripten` 的包,写出包、三元组与 `dist-web`;`--pkg-format single-file` 在 WebAssembly
   目标上于任何编译之前被拒绝(e2e 962)。
9. 映像的单文件是映像架构的程序;单腿 `self-contained` 的树的 `systems` 与 `runs_on.self` 为其运行器的
   `<os>-<arch>`,`mcpp emit xpkg` 以该系统与架构描述它;`mcpp pack --target <t> --list-formats` 列出该目标的平台
   提供的格式(`okb`),本机目标的列表不含它(e2e 961)。
10. 原生程序的目标集合每腿一个包,`-o` 命名一个文件时被拒绝(e2e 984)。
11. `--pkg-format` 列表一次构建写出各容器;`dir`、`single-file` 在列表中、列表与一个文件的 `-o`、`mcpp run` 的列表、
    `self-contained` 只配 `okb` 被拒绝(e2e 985)。
12. 映像的单文件覆盖腿 × 系统;`--systems all` 写出未覆盖的组合;多个文件与一个文件的 `-o` 被拒绝(e2e 986)。
13. `--no-universal`、`[pack] universal`、`[platform] universal` 按 §2 迁移;`mcpp pack --help` 分组(e2e 987)。
14. `--target openkal --pkg-format polyglot` 写出一个 PE,经 `sh` 运行本机的程序;首次运行放置一个程序与
    `.mcpp-complete`,之后不再放置;损坏的文件与作为链接的缓存目录以 127 拒绝;不含 Windows 时为可直接执行的脚本;
    `mcpp run --pkg-format polyglot` 经 `sh` 运行;列表中的 `polyglot`、原生目标、`mcpp run --pkg-format tar`、
    `mcpp emit xpkg` 被拒绝;有 wine 时同一文件作为 Windows 程序运行(e2e 992)。
15. 库目标交给提供者的格式:未知名字在任何编译之前被拒绝并列出各腿图声明格式的并集(只在第二腿声明的提供者也
    算 declared),`--pkg-format` 列表、`single-file` 与 `polyglot` 被拒绝且消息写出程序格式与出路,列表的拒绝
    消息写出完整列表与来源,多腿库包与提供者的格式在编译前被拒绝并写出 `--target <三元组>` 或内置容器的出路;
    单腿库树的第二遍准备把库包暂存树(含 `mcpp-package.json`、`interface/`、`include/`、`lib/<三元组>/`、
    `share/licenses/<包>/`、树根 README 与兄弟暂存清单,清单为 `closure = not-walked` 并带理由)交给提供者,
    提供者提交的 `role = "artifact"` action 的报告终端输出即产物,`-o <目录>/` 写出产物且写入之前失败的打包
    不创建该目录,机器输出列出产物与解析后的格式(命令行或 `[pack] format` 的取值)(e2e 242 套件)。
16. 库包 `[package] license_files` 生效:声明的文件放在 `share/licenses/<包>/`,未声明取缺省值,缺失在打包报告中
    列出;树根的 README 与 `[pack] include` 留在树根;暂存树与其兄弟 `.stage-manifest` 在每次打包开始时一并清理
    (e2e 242 套件)。

## 变更记录

| 版本 | 日期 | 变更 |
|---|---|---|
| 2.23 | 2026-12-27 | mcpp 2026.12.27.1:含位置相关代码的归档也写出 C 库的范围;发布者以最低版本的工具链制作每条腿(§4.9)。 |
| 2.24 | 2026-12-30 | mcpp 2026.12.31.1(设计 2026-12-30):§8.1 归档含每个编译单元的目标文件;只有模块接口的包写出 `.cps`;模块清单 `interface/<身份>.modules.json` 与组件 `modules`;依赖以其包的身份写出。 |
| 2.25 | 2027-01-01 | mcpp 2026.12.31.2 之后的发布:§8 机器提供运行器的树写一张 `openkal` 表(`deps.runner`),各系统的表继承它(单元测试 `PackDistribution`,e2e 957、961)。 |
| 2.20 | 2026-12-25 | mcpp 2026.12.26.1:本机程序以接口使用库包的镜像(§4.10):条件、图中的包、运行时、放置与携带的文件;`mcpp pack` 启动平台指明的接口程序,并构建库一侧的映像(§6.1);指明接口程序的平台上库包缺省写出两种形式(§1.1),包能够指名的依赖在共享腿旁是单独的共享库(§1.4);以 `path`、`git` 取得而写有版本的依赖以该版本写出(§4.8);使用基座包已构建运行时的 openkal 程序按闭包模式携带它(§1.2),不携带时写出它的包(§4.5 `deps`);`files[].provides` 与库包的 `runs_on`(§4.5、§4.7);库包的条目涵盖映像的腿(§8.1)。 |
| 2.21 | 2026-12-26 | mcpp 2026.12.26.1:`--merge` 合并库包的清单与 `mcpp-package.json`,不能合并的内容按名字拒绝,与输入顺序无关(§4.6);`mcpp emit xpkg --name` 写明条目的包名(§8.1)。 |
| 2.22 | 2026-12-26 | mcpp 2026.12.26.1:库包按腿陈述各腿之间不同的内容:依赖与依赖版本(§4.8、§4.9),一个三元组有多种 C++ 标准库时的运行时搜索目录(§4.8,`[target.<sel>.runtime] runtime_search_dirs`);`--merge` 同样处理(§4.6)。 |
| 2.19 | 2026-12-25 | mcpp 2026.12.26.1:`mcpp pack --from <包>@<版本>` 打包索引中的库(§2.1);库包给使用方源码给出的全部内容(§4.8);`[distribution]` 写出来源、版本与从目标文件读出的范围(§4.9)。 |
| 2.18 | 2026-12-25 | mcpp 2026.12.26.1:库的形式(`--linkage static,shared`,§1.1)与腿(`--toolchain` 可重复,`[pack] toolchains`、`features`、`linkage` 列表,§1.4、§2.2);腿的目录与两种形式的布局(§4.8);描述的目录改为腿的目录(§8.1)。 |
| 1.0 | 2026-10-28 | 首版(mcpp#847):三个维度与构建腿、组合的合法性、选项的全局用法与 `--pkg-format`、`[pack]` 的新键、管线、单腿与通用包的布局、启动器、`--systems`、`mcpp-package.json`、`--merge`、压缩、单文件、包格式提供者与平台插件、签名、分发描述、`mcpp.pack` 的新字段。 |
| 1.1 | 2026-10-28 | 与实现对齐:zip 的条目以 DEFLATE 压缩;`[pack] universal`;压缩的拒绝与项目缺省值的搁置;`--systems` 也用于映像的单文件;启动器的根与退出状态;单文件的载荷格式、校验与执行;映像单文件的载体内容;`mcpp-package.json` 的 `linkage` 取值与角色判定;`--merge` 的输入、选项写法与容器;签名的范围;`mcpp emit xpkg --package`;判据对应 e2e 954–957。 |
| 1.2 | 2026-10-28 | 包名的模式后缀;单文件启动器自身失败的退出状态 127;`--merge` 取 `[pack] format`,合并后的目录以输出命名;`--linkage static` 改为 musl 的行;`mcpp emit xpkg --package` 的每系统程序目录、带命名空间的运行器依赖、以归档名定位的顶层目录与多余词的拒绝。 |
| 1.3 | 2026-10-29 | mcpp 2026.10.29.1:§0 ok 映像与 Web;§1.2 单腿 `self-contained` 包的载体为映像架构的程序;§1.5、§5.2 WebAssembly 目标上的单文件被拒绝;§4.5 单腿 `self-contained` ok 映像包的 `systems` 记录其载体;§6 `--list-formats` 规划所选目标;§8 单腿包按其程序运行的系统与架构描述(系统的三元组,或 ok 映像的载体),程序不是任何系统的程序的被拒绝;判据 8、9(e2e 961、962)。 |
| 2.0 | 2026-10-30 | mcpp 2026.10.30.1(设计 2026-10-29 §4、§13):§1.4 腿只是命令命名的目标(目标集合按 SPEC-015 展开),腿按目标的种类与平台合并,原生程序每腿一个包,`-o <目录>/`;删除通用包与 `[platform] universal`、`[pack] universal`、`--no-universal` 的作用(迁移见 §2、docs/51);§1.2、§4.2 声明运行器的平台的映像只有一种布局(树),M3 只属于单文件,`--mode static` 为静态树;§4.3 Windows 启动器为引擎的程序,不再生成 `.cmd`,启动器为派生文件;§4.4 `--systems` 接受 `<os>`、`<os>-<arch>`、`all` 与 `[pack] systems`;§4.6 合并重新生成启动器、合并 `runs_on`、树以平台名命名;§4.7 运行覆盖 `runs_on` 与 `Runs on`、未覆盖的摘要,空覆盖被拒绝;§5.2 单文件覆盖腿 × 系统;§5.4 容器列表;§7 签名含 Windows 启动器;§8 条目按 `runs_on` 描述;§9 `pkgFormats`、`runsOn`;判据 3、4、7、9 改写,判据 10–13(e2e 983–987)。 |
| 2.1 | 2026-10-31 | mcpp 2026.10.31.1(设计 2026-10-30 part 2 §19.6):§5.3 载体模型 `row` 与 `polyglot`,`--pkg-format polyglot` 的范围、布局、启动、缓存、签名与其他选项;§1.3、§1.5、§5.4、§7、§8 相应条目;`mcpp run --pkg-format` 直接运行 `single-file` 与 `polyglot`、拒绝 `tar`、`zip`、`dir`;§4.3 macOS 上带 quarantine 标记的运行器;判据 14(e2e 992)。 |
| 2.2 | 2026-11-10 | mcpp 2026.11.10.1(设计 2026-11-10 E7,mcpp#911 N8):§1.2 另一系统的产物从文件读取闭包,不运行本机加载器;`--mode static` 链接全静态程序并在打包前核对。 |
| 2.3 | 2026-11-12 | mcpp 2026.11.12.1(设计 2026-11-12 C6、C7):§4.4 `--systems all` 取系统表,无程序可构建的对写为未覆盖;三个系统之外的程序按 `runner.built-as` 构建;单文件按系统表的 `uname` 选择程序(SPEC-016 §2.3)。 |
| 2.4 | 2026-11-14 | mcpp 2026.11.13.1:§4.4 平台定义的行即该系统的程序之行(行名可带环境段),`built-as` 指向定义的行时在平台之上构建;strip 不读的封装容器按封装结果打包。 |
| 2.6 | 2026-11-17 | mcpp 2026.11.17.1(设计 2026-11-16 §4.3):新增 §4.5.1 许可证文件,全部打包方式按包放置并报告缺失,取代只在 `self-contained` 中按固定文件名查找且不报告的做法。 |
| 2.5 | 2026-11-16 | mcpp 2026.11.16.1(设计 2026-11-15 N11、N20):§4.3 携带运行器的包不回落到 `PATH`,本机没有时以 126 退出并写出所含各项;`<os>` 取系统表的 `uname`;`--all-programs` 的树中每个程序有自己的启动器;§6 `mcpp::pack_program` 与提供者不提交的原因(N30)。 |
| 2.7 | 2026-11-23 | mcpp 2026.11.23.1(mcpp#1011):§1.2 部署的对象是闭包的根,其需求按程序的规则解析与携带。 |
| 2.8 | 2026-11-24 | mcpp 2026.11.24.1:§6 `-o <目录>/` 写入提供者的产物及其在产物目录下消费的输出。 |
| 2.9 | 2026-12-05 | mcpp 2026.12.4.1(设计 2026-11-27 §3.3、§3.12):§2.2 增加 `descriptions`;新增 §8.1 库包的描述:`mcpp-package.json`、每条腿的 `.pc` 与 `.cps`、条目对环境的一面。 |
| 2.10 | 2026-12-06 | mcpp 2026.12.7.1(mcpp#1052):§2.1 打包管线向其构建传递 `--verbose`,不改变分发构建的继续策略。 |
| 2.11 | 2026-12-16 | mcpp 2026.12.18.1(mcpp#1097):库目标交给包格式提供者:库包暂存树、`mcpp-package.json` 与兄弟暂存清单在第二遍准备中交给提供者;§1.5 拒绝库目标与 `single-file`/`polyglot` 及多腿库包的提供者格式;§4.5.1 库包许可证放在 `share/licenses/<包>/`;§6 库目标规则、各腿格式并集与提供者安装契约;§8.1 暂存树与描述形状为规范契约;§9 库包机器输出字段与解析后的格式;判据 15、16。 |
| 2.12 | 2026-12-20 | §4.3 启动器按运行器的 `argv0` 传递自己被启动时的名字;§4.5 `launch.argv0`(mcpp#1090);§5.3 第 2 条 `all` 的 polyglot 以 x86_64 腿的 Windows 程序在前,其余腿的写为未覆盖(e2e 992)。 |
| 2.13 | 2026-12-21 | mcpp 2026.12.22.1(设计 2026-12-21 §5.2):暂存的复制保留"能否启动"、副本可写;暂存树与输出目录中已有的文件以改名替换。 |
| 2.15 | 2026-12-23 | mcpp 2026.12.24.1:§4.5 `launch.needs`,部署在映像旁的数据不为 `image`;§8 条目写出映像需要的运行器版本;树的条目按格式注册(自 2026.12.12.1 起的行为)。 |
| 2.16 | 2026-12-25 | mcpp 2026.12.26.1:§4.8 库包不写平台的层,镜像名的共享腿以文件指名,标签检查针对链接的产物。 |
| 2.17 | 2026-12-25 | mcpp 2026.12.26.1:§4.9 分发陈述、§6.1 接口提供者的契约(设计 2026-12-25 §7.3、§9)。 |
| 2.14 | 2026-12-22 | mcpp 2026.12.22.2(设计 2026-12-22 §5.1):§1.4 `--pkg-format dir` 的 `-o` 为树的位置;该处有不是 `mcpp pack` 写出的内容时拒绝。 |
