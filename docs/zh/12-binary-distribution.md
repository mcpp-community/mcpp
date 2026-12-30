# 12 —— 分发预编译库

[English](../12-binary-distribution.md) | **简体中文**

**读者：** 交付编译产物而不是源码的发布方。

**本章回答的那一个问题：** 怎样交付二进制，以及消费方的构建如何判断其中哪一个合用。

**不在这里：** 发布源码，那是 [11 —— 发布一个库](11-publishing-a-library.md)；以及
兼容性 tag 的加速器字段，那是 [42 —— 异构硬件构建](42-heterogeneous-builds.md)。

> 把一个库以**接口 + 预编译二进制**的形式分发，而不是发源码。
> 适用于闭源分发、离线环境，以及构建产物已经由构建农场产出的场景。
>
> 相关文档：[10 - 打包与发布](10-pack-and-release.md) 说明**应用程序**的打包；
> [11 - 发布一个库](11-publishing-a-library.md) 是源码分发的路径。

`mcpp pack <library> --verbose` 显示所执行库构建的编译器命令（自 2026.12.7.1 起）。未给出
`--verbose` 时，这些构建保持常规输出。缓存命中且没有编译的构建不显示编译器命令。

## 概述

`mcpp pack <target>` 构建一个库目标，产出一个**普通的 mcpp 包**——一份正常的
`mcpp.toml`、消费方要编译的接口、以及它随后链接的二进制。消费方使用它的方式与
使用任何其他依赖完全相同。没有新的 manifest 段，没有新的归档格式，也没有新的
解析路径。

```bash
mcpp pack mathkit                              # a static library package
mcpp pack mathkit-shared                       # a dynamic one (ELF, Mach-O, PE/MinGW)
mcpp pack mathkit --target x86_64-linux-gnu \
                  --target aarch64-linux-gnu   # one package, two legs
```

## 打包内容的决定依据

只由 `[targets.<name>].kind` 决定，没有别的：

| `kind` | `mcpp pack <name>` 产出 | `--mode` |
|---|---|---|
| `bin` | 一个应用 bundle（见 [10](10-pack-and-release.md)） | 四档深度 |
| `lib` | 一个**静态库包** | — |
| `shared` | 一个**动态库包** | — |

没有 `--lib` 旗标，也没有 `--artifact static|shared`。`kind` 本来就是 mcpp
记录「一个产物是什么」的地方；再加一个旗标就是同一件事的第二种说法，而两种
说法可能互相矛盾。要同时发布两种形态，就声明两个目标——这本来也是
`mcpp build` 要同时产出两者所必需的：

```toml
[targets.mathkit]
kind = "lib"

[targets.mathkit-shared]
kind   = "shared"
soname = "libmathkit.so.1"
```

`mcpp pack` 不带名字运行时，会选择唯一可打包的目标；找到多个候选时则列出它们。

## 两种接口模式

一个包可以同时携带两种，消费方可以只用其中一种，也可以两种都用。

```
mathkit-0.1.0-x86_64-linux-gnu-gcc16-libstdcxx16-c++23/
├── mcpp.toml
├── include/          ← TEXT interface: #include, never compiled
├── interface/        ← MODULE interface: the consumer compiles it
└── lib/<triple>/     ← the artifacts
```

| | `include/` | `interface/` |
|---|---|---|
| 是谁的输入 | 预处理器的 | **编译器**的 |
| 消费方要编译它吗 | 否 | **是**，编出 BMI |
| 约束的是什么 | libc ABI | 编译器、C++ 标准库、C++ 档位 |
| 能裁剪吗 | **不能**——见下 | **不能**，它是算出来的 |

`lib/` 按**三元组**分目录，不按 OS 分。MinGW 与 MSVC 同为 Windows，却分别产出
`libfoo.a` 与 `foo.lib`。

**共享**库包以库的两个名字*同时*携带它：消费方链接 `lib<target>.so`，加载器随后
按 `SONAME` 查找。声明了 `soname` 时，这是两个不同的文件名，只发布构建出的
那个文件，链接能成功而启动会失败。未声明 `soname` 的库把自己的文件名记为它的
`SONAME`(mcpp 2026.9.14.2+)，于是它的两个名字就是同一个文件。

### 两个集合都不可裁剪的原因

同一个包的**源码**分发会把它 `include_dirs` 里的每一个头文件都放到消费方的
include 路径上。若二进制包只发布其中一部分，同一个库的公开面就会因为分发形式
不同而不同。而且「哪些头文件是公开的」这件事，布局本身已经回答了：`include/`
公开，`src/` 不公开。一个私有头文件放在 `include/` 下，是工程布局的错误，不是
一个打包选项。

### 分发包给使用方的内容（mcpp 2026.12.26.1+）

使用分发包的工程得到的与使用源码时相同：

- 全部公开头文件目录：各目录中的文件名互不重复时合并为 `include/`，否则依次为 `include/`、`include-2/`……；排在系统目录
  之后的目录为 `include-after/`。放有源码的目录（如工程根）只给出头文件与它们包含的文件，不给出编译单元。头文件以引号包含其目录以外的文件时（如转发头 `#include "../../lib/x.h"`），各文件按彼此的相对位置置于 `include/` 之下，清单写出各目录的所在；
- 已发布的模块单元以引号从其所在目录及其下层包含的文件（`#include "detail/names.inc"`），按同一路径放在 `interface/`。
  引号包含的路径超出单元所在目录时，须由包的某个头文件目录提供，否则打包被拒绝；
- 库链接的系统库（`-l…`、`-pthread`）与 frameworks；
- 接口宏（`[defines]`），取制作时的值。整数宏的其他取值被拒绝；
- 库放在程序旁的文件（`[runtime] deploy`），例如它的许可证，位于 `deploy/`，连同放置它们的陈述；
- 包对自己在依赖图中位置的陈述：`[package]` 的 `provides`、`exclusive` 与 `requires`，各腿都有的写入。

库包没有位置容纳的内容由打包指明（`pack/statement-not-carried`）：`[runtime]` 中对机器的要求，运行时的
工具（`[xlings.dependencies]` 的 `when = "run"`），以及某个 feature 所要求的能力。经 `try-prebuilt` 取用该包的工程从源码的
索引条目得到它们。包的链接词中系统库与 framework 以外的词同样被指明；链接该包的程序不带这些词。

清单的 `[distribution]` 另陈述包由什么制作、每条腿要求什么：从目标文件读出的 C 库版本（`glibc >=2.34`）、C++ 标准库与
语言级别、MSVC 工具集与 CRT、macOS 部署目标。只打静态库的腿另链接一次不发布的共享库，以读取 C 库的版本。

### 打包索引中的包（mcpp 2026.12.26.1+）

```bash
mcpp pack --from compat.zlib@1.3.2
```

`--from <包>@<版本>` 打包索引中的一个库，而不是当前工程自己的库。该包按当前工程的
`[indices]` 解析，以它自己的目录构建，清单用它自带的，或索引描述为每条腿的目标给出的那一份；不向该
目录写任何文件。`--features`、`[pack]` 与目标名按该包读取。产物写在当前工程的
`target/dist/`，`[distribution]` 写明索引中的身份，索引条目给出摘要时一并写明源码摘要。
预编译包的发布者因此不需要持有源码副本，也不需要自己写清单。

## 发布的接口单元

**lib root 的模块闭包**——按约定是 `src/<包名尾段>.cppm`，或 `[lib].path` 所
指的文件；两者都没有时，是包的构建程序生成的、名为约定文件名的那个文件（mcpp 2026.12.26.1+）。
该单元 purview 内传递地 import 到的一切，都会被发布；其余都不发布。

```
src/mathkit.cppm    export module mathkit;  export import :api;   → published
src/api.cppm        export module mathkit:api;                    → published
src/secret.cppm     module mathkit:secret;         ← implementation partition
src/impl.cpp        module mathkit;                                → withheld
```

`mcpp pack` 会打印两张清单：

```
   Interface mathkit.cppm, api.cppm
    Withheld capi.c, impl.cpp, secret.cppm
```

**对闭源分发来说，要紧的是第二张清单。**

> **`.m.o` 不是判据。** 实现分区产出的 BMI 与对象，与接口单元完全一样。按
> 「会不会产出 BMI」来挑选发布集，就会把 `secret.cppm` 一并发布出去。

如果被发布的接口**确实** import 了一个实现分区，消费方没有那份源码就编译不出
来——于是 `mcpp pack` 会停下：

```
error: the published interface imports mathkit:secret , which no unit in this
       build provides.
```

要么重构，让接口够不到它；要么把它改成 `export module` 分区，并接受它的源码
被发布。

### 公开模块，以及 `mcpp pack` 与 `mcpp build` 的报告（mcpp 2026.9.28.3+）

包的公开模块是 lib root 的模块，以及它用 `export import` 传递地转出的模块（SPEC-008）。消费方
可以 import 的就是这些；发布的闭包还包含它们 import 但未转出的单元，因为消费方构建这些接口
需要它们。"Withheld" 一行列出每个未发布的单元，包括包没有 lib root 的情形。下面三种情况都是
警告：库可以用模块实现自己而只发布头文件，是否有意如此只有作者能说明。

| 情况 | 报告者 | 写明的后果 |
|---|---|---|
| `lib` 目标导出了模块但没有 lib root | `mcpp build`，只对当前构建的包 | `mcpp pack` 发布的库不带模块接口 |
| 打包形态不包含的导出模块 | `mcpp pack`，逐个写出模块名 | 使用打包形态的消费方无法 import 它们 |
| 当前构建的包 import 了某个有 lib root 的依赖的非公开模块;该依赖不是本包所在工作区的成员(工作区成员总与本包一起从源码构建) | `mcpp build`，写出该模块与公开模块 | 从源码构建成功，但对打包形态会失败 |

## 兼容性 tag

每一个产物都记录它是为哪一套工具链构建的：

```
x86_64-linux-gnu-gcc16-libstdcxx16-c++23      # a C++ module interface
x86_64-linux-gnu                              # an extern "C" interface only
```

即 `<arch>-<os>-<env>`，当接口是 C++ 时再加上 `<compiler><major>`、
`<stdlib><major>`、`c++<level>`。

**更短的 tag 是一句真实的声明，不是漏写。** 一个接口全是 `extern "C"` 的库，
只约束 libc ABI、不约束 C++ ABI，所以它只发布三段就停止——并因此能链进任何
编译器。未命名的维度就是不关心，于是这类库的 tag 是每个三元组一个，而不是每个
三元组配每个编译器各一个。没有任何东西需要配置：形状本身就是声明。

`c++` 档位按**下限**比对，不按相等比对：消费方用更高的档位构建没问题，更低则
不行。

## 消费端的构建检查

两件事，而且两者都是不检查就会静默出错的：

**接口仍然与它的二进制配对。**

```
error: acme.mathkit@0.1.0: 'interface' does not match what was packaged.
  recorded fnv1a:25b2cf2a79d71c40
  found    fnv1a:fe404d5be85118ff
```

这道闸门的存在，是因为另一种结果被实测过。把随包发布的接口里一个结构体的两个
`int` 成员互换——Itanium ABI 不 mangle 字段顺序——消费方编译通过、链接通过、
运行通过，并打印出被互换的错误数据，而任何工具都不会报出一句诊断。一个摘要
挡不住发布者一开始就发出一对不匹配的接口与二进制（只有原子式地一次产出两者
才能防住这一点），但它能挡住这一对配对在事后被拆开。

**二进制是为这一套工具链构建的。**

```
error: acme.mathkit@0.1.0: no prebuilt artifact matches this toolchain.
  your toolchain : x86_64-linux-gnu-gcc16-libstdcxx16-c++23
  published tags :
                   x86_64-linux-gnu-gcc15-libstdcxx15-c++23
  closest is x86_64-linux-gnu-gcc15-libstdcxx15-c++23, and it differs on:
    compiler  needs gcc15, this build has gcc16
    stdlib    needs libstdcxx15, this build has libstdcxx16
```

诊断里列出它**确实拥有**哪些 tag 是刻意的：一句「没找到」会让读者去找一个
已经在自己磁盘上的包。

受检查的是本次构建实际链接的产物（mcpp 2026.12.26.1+）：包的链接陈述所指名的
文件与其产物逐一比对，被链接的产物的 tag 不接受本次工具链时拒绝并指名该文件，
即使包内另有产物适合。

陈述了 `[distribution]` 的包按本次链接的那条腿的范围判断（C++ 标准库及其不低于制作时的主版本、glibc、CRT、部署目标），
不按制作时的编译器判断：GCC 以 libstdc++ 构建的库链接进使用 libstdc++ 的 Clang 构建。
要求 C++ 标准库的腿有两种：接口为 C++ 的，即发布模块单元，或库含 C++ 目标文件且有公开头文件包含标准库的头文件；以及含
C++ 目标文件的静态库，不论其接口，因为它所用的标准库由程序的链接供给。只含 C 的库与接口为 C 的共享库不作此要求。
未写明 `cxx_runtime` 的程序或测试，链接了带 C++ 接口且自身需要共享 C++ 运行时（`libstdc++.so.6`、`libc++.so.1`）的
共享库包时，与链接本次构建自己的共享库时相同，以共享库形式取 C++ 运行时：一个进程只有一份 C++ 运行时。此时运行
该程序的地方需要有该运行时；`[build] cxx_runtime = "self-contained"` 使程序自带一份。自带一份运行时的库，或接口为
C 的库，不改变任何东西。

## 消费方式

三种写法，同一条代码路径：

```toml
# a directory (copied directly to a colleague)
mathkit = { path = "vendor/mathkit-0.1.0-x86_64-linux-gnu-gcc16-libstdcxx16-c++23" }

# a private git repo
mathkit = { git = "ssh://git@internal/mathkit-dist.git", tag = "v0.1.0" }

# an index entry — identical in shape to a source package's
mathkit = "0.1.0"
```

消费方的 manifest 里没有任何一处写着「这个是预编译的」。

## 分发格式

库包可以与程序的暂存树一样交给包格式提供者：

```bash
mcpp pack mathkit --pkg-format deb -o target/packages/
```

单腿暂存在 `target/dist/<name>-<version>-<tag>/`，含 `mcpp.toml`、`mcpp-package.json`、
`interface/`、`include/`、`lib/<三元组>/`、`share/licenses/<包>/` 下的许可证文件、树根的
`README`/`README.md` 与 `[pack] include` 文件，以及兄弟文件 `.stage-manifest`（记为
`closure = not-walked` 并给库树理由）。第二遍准备把这棵树作为被打包的暂存树，声明该格式的包提交它的
`role = "artifact"` action，action 的终端输出即产物。安装进发行版目录的提供者从 `${mcpp.stage_dir}`
读取这些路径，由它决定安装布局（`/usr/lib/<multiarch>`、`/usr/include` 等）与包的架构。多腿由内置容器
写成一棵 `target/dist/<name>-<version>/` 的树；多腿库包不接受提供者的格式。

库目标的 `--pkg-format` 一次只取一个格式：容器列表、`--pkg-format single-file` 与
`--pkg-format polyglot` 被拒绝，因为后两者打包程序。多于一条腿的库目标也不接受提供者的格式，因为提供者
消费的是一棵单架构暂存树；拒绝在编译前发生，消息给出出路：`--target <三元组> --pkg-format <格式>`，或
内置容器 `tar`、`zip`、`dir`。可提供的格式集合取每条腿的依赖图声明格式的并集，因此只在第二腿声明的格式
也能被找到。`--output <目录>/` 把每个终端输出以自身名字写在该目录下，`--message-format json` 报告每个
产物与解析后的格式（命令行 `--pkg-format`，否则 `[pack] format`，否则内置缺省值）。

### 索引条目由命令写出（2026.12.4.1+）

库包与程序包一样带 `mcpp-package.json`：每条腿的三元组，每个文件的角色（`library`、`interface`、`metadata`）
与摘要，以及共享库腿的运行时下界（它所引用的最高 `GLIBC_` 版本；引用 libstdc++ 时为构建所用 GCC 的主版本）。
条目由归档写出：

```bash
mcpp pack mathkit --pkg-format tar
mcpp emit xpkg --package target/dist/mathkit-0.1.0-<tag>.tar.gz --url https://example.org/v0.1.0
```

条目的地址与 sha256 取自归档，只列出各条腿覆盖的系统与架构，共享库腿的下界写作 `deps`，并以
`mcpp = "mcpp.toml"` 指向清单：消费者的构建从包内读取其余一切。多条腿各是一个 `--package`，合成一个条目。
编译器不写进 `deps`，由消费者自己声明。

`emit xpkg` 在以下情形拒绝，并点名使用者给出的文件：

| 情形 | 原因码 |
|---|---|
| 归档不是 `mcpp pack` 写出的 | `not-a-package-of-mcpp-pack` |
| 早先的 mcpp 写出的库包，不带 `mcpp-package.json` | `package-without-description` |
| 在库包目录中运行不带 `--package` 的 `emit xpkg` | `emit-inside-a-package` |
| `--name` 给出的词不是包名 | `package-name-form` |
| 包由以路径点名的工具链构建 | `package-built-outside-the-ecosystem` |

由以路径点名的工具链构建的包只对使用同一套工具链的消费者成立；`mcpp pack` 说明这一点，它以 `path` 或 `git` 交付。

### 面向 mcpp 以外的构建系统（2026.12.4.1+）

带头文件接口的包每条腿有一份 pkg-config 描述 `lib/<triple>/pkgconfig/<identity>.pc`（有命名空间时为
`<namespace>.<name>.pc`），内容全部取自包自己的链接意图：

```
prefix=${pcfiledir}/../../..
includedir=${prefix}/include
libdir=${prefix}/lib/x86_64-linux-gnu
mcpp_abi=x86_64-linux-gnu-gcc16-libstdcxx16-c++23

Name: mathkit
Cflags: -I${includedir}
Libs: -L${libdir} -lmathkit
Libs.private: -lm
Requires.private: <包的依赖，以其身份为名>
```

`Libs.private` 为包的 `ldflags` 中的 `-l` 词。`prefix` 相对该文件给出，以路径使用库包的消费者原样读取它。

`mcpp emit xpkg --package` 写出的条目经索引的 `xim.pkgindex.library` 安装：条目指明每个系统的环境取用哪一条腿，该模块
把包放到安装目录，把那条腿的 `.pc` 与 `.cps` 写为绝对路径并声明进环境。条目的 `deps` 列出 C 库的下限，以及索引条目带
`mcpp_prebuilt` 的各依赖所指的包：依赖编译 C++ 时写确切版本，只编译 C 时写该版本及以上。没有预构建包的依赖由
`emit/no-prebuilt-dependency` 列出。同一系统与架构有两条腿（两个 C 库，或两个 C++ 标准库）的包不向环境给出 `.pc` 与
`.cps`，`emit xpkg` 说明这一点（`emit/two-legs-for-one-system`）。

镜像在各系统上是同一个文件，因此一个含镜像的归档适用于其运行器存在的每个系统，条目为各系统写出它（2026.12.26.1 起）。
包中有某个系统自己的库时，该系统取用含有它的归档；把该系统的腿与镜像打在同一个包中（`mcpp pack --target
x86_64-linux-gnu --target x86_64-openkal`）。向打开它的程序提供接口的镜像，即插件，登记在环境的
`lib/openkal/plugins/<接口>/<包>/` 之下，每个接口一处。

暂存树的形状是重装该树的发行版格式提供者读取的契约（SPEC-014 §6、§8.1）：树的目录为 `interface/`、`include/`、
`lib/<三元组>/`（含 `pkgconfig/` 与 `cps/`）、`share/licenses/<包>/`、树根的发布文件、`mcpp.toml` 与
`mcpp-package.json`；`.pc` 带有 `prefix=${pcfiledir}/../../..` 与 `libdir=${prefix}/lib/<三元组>` 两行，
`.cps` 的路径以 `@prefix@/lib/<三元组>/` 开头，其中模块清单的路径以 `@prefix@/interface/` 开头；重写这些路径的提供方据此验证形状，拒绝缺少该形状的描述，
而不是把暂存路径安装出去；它把元数据中 `role = "interface"` 的 `interface/<单元>` 文件安装到分发的模块目录
（`dist-deb` 与 `dist-rpm` 为 `/usr/include/<name>/`），且不安装包自身的 `mcpp.toml` 与 `mcpp-package.json`。
该契约的规范性表述是 SPEC-014 §6 与 §8.1。

每条腿在其旁另有一份 CPS 描述 `lib/<triple>/cps/<identity>/<identity>.cps`，取自同一组事实：一个以包名为名的组件
（`archive` 或 `dylib`，PE 上导入库为 `link_location`）、`@prefix@/include`、`-l` 词作 `link_libraries`、依赖作对其
自身组件的要求、该腿的平台（`isa`、`kernel`、C 与 C++ 运行时的厂商）与以 `x_mcpp_abi` 写出的标签。自 mcpp 2026.12.31.1
起，它在单独的组件 `modules` 之下以 `interface/<identity>.modules.json` 指出包的模块单元，只有模块的包也有 `.cps`。
CMake 4.3 及以后以 `CMAKE_PREFIX_PATH=<包>/lib/<triple>` 找到它，程序为头文件链接 `<identity>::<name>`，为模块链接
`<identity>::modules`；两个方向见
[14 —— Common Package Specification](14-cps.md)。条目以 `relocate_cps`、`declare_cps` 给 `.cps` 写入绝对前缀并放进
环境的 `usr/lib/cps/`，与 `.pc` 相同。`[pack] descriptions` 选择写出哪几种（默认两种）。

边界有三条。`.pc` 描述头文件接口：只有模块接口的包没有它，说明为 `pack/no-header-interface`。
pkg-config 与 CMake 不核对 ABI：`mcpp_abi` 与 `x_mcpp_abi` 可读，核对只在 mcpp 一侧。静态库包不携带依赖的二进制：mcpp 以外的消费者须在环境中另有
这些依赖及其描述，说明为 `pack/closure-not-in-package`；把依赖链接进自身的共享库包携带闭包。

### 在包目录内直接构建被拒绝

```
error: … is a distribution package produced by `mcpp pack`, not a source tree.
```

它的 `interface/` 里是声明，定义在旁边的归档里。在那里构建会把声明编译出来，
产出一个近乎空的库，并报告成功。

## 单包多个 target

`--target` 可重复传递。生成的 manifest 里每个 target 各有一个条件块，消费方的
构建各自选择自己需要的那一个：

```toml
[target.'cfg(all(arch = "x86_64", os = "linux", env = "gnu"))'.build]
ldflags = ["-Llib/x86_64-linux-gnu", "-lmathkit"]

[target.'cfg(all(arch = "x86_64", os = "linux", env = "musl"))'.build]
ldflags = ["-Llib/x86_64-linux-musl", "-lmathkit"]
```

因为这次选择发生在**消费方的构建期**——那时解析出的 target 已知——一个
多 target 包的交叉编译天然正确，不需要索引侧或安装侧提供任何支持。

### 多种 C++ 标准库（2026.12.26.1+）

`--toolchain` 可重复，`[pack] toolchains` 陈述发布者的一组；每个 target 由每个工具链
构建一次。同一三元组的各次构建使用不同的 C++ 标准库时，各在 `lib/<三元组>/<库>/`，
以层上的条件选择：

```toml
[pack]
toolchains = ["gcc@16.1.0", "llvm@23.1.3"]
```

```
lib/x86_64-linux-gnu/libstdcxx/libmathkit.a
lib/x86_64-linux-gnu/libcxx/libmathkit.a
```

```toml
[target.'cfg(all(arch = "x86_64", os = "linux", env = "gnu", c++-abi = "libc++"))'.build]
ldflags = ["-Llib/x86_64-linux-gnu/libcxx", "-lmathkit"]
```

两者的共享形式文件名相同，因此每条腿在 `[target.<selector>.runtime] runtime_search_dirs` 写出自己的目录，
它排在最前搜索：链接共享库的程序载入它自己那种 C++ 标准库的一份。2026.12.26.1 之前的 mcpp 只读顶层列表，找到的是第一份。

同一 C++ 标准库的两个工具链被拒绝：消费方的构建无法在两者之间选择。标准库较旧的
那个工具链的构建能被更多消费方接受。

### 每条腿的制作工具链（2026.12.26.1+）

`mcpp pack` 把每条腿对构建的要求写进包的 `mcpp.toml`，数值从该腿读出：

```toml
[distribution.legs."x86_64-linux-gnu/libstdcxx"]
built    = "gcc 15.1.0"
requires = ["libstdc++ >=15", "c++ >=23", "glibc >=2.38"]
```

一条腿供制作它的版本及以后的版本使用，不供更早的版本使用。能够编译该库的最低版本的工具链因此服务最多的构建；一个目标的
每种 C++ 标准库有一条腿即可。

| 范围 | 决定因素 | 降低下限的方法 |
|---|---|---|
| `libstdc++`、`libc++` | C++ 标准库的主版本 | 较早的 GCC 或 LLVM |
| `msvc-stl` | Clang 所用的 MSVC 工具集 | 较早的 Visual Studio |
| `msvc` | `cl.exe` 的版本 | 较早的 Visual Studio |
| `glibc` | 归档为最早含有它所引用的全部名称的发行版本；共享库为它链接时所绑定的最高符号版本 | 较早的 `sysroot`（[20](20-toolchains.md)） |
| `macos` | 部署目标 | `[build] macos_deployment_target` |
| `c++` | `standard`，接口为 C++ 时 | 较早的 `standard` |

`msvc-crt` 是相等关系：`/MD` 与 `/MT` 不能混用。

- **模块接口先由发布者的工具链编译。** GCC 15 拒绝暴露头文件中内部链接名称的模块接口（`exposes TU-local entity`），GCC 16
  接受；这样的库最低以 GCC 16 制作。
- **glibc。** 程序所链接的 C++ 运行时有自己的下限，低于它的 `sysroot` 不增加可用的构建：索引中 GCC 15、16 的 libstdc++ 为
  2.38，LLVM 20 至 23 的 libc++ 为 2.34。使用 glibc 2.38 及以后的头文件时，以 `_GNU_SOURCE` 编译的源码（GCC 与 Clang 在
  Linux 上为 C++ 定义它）把 `strtol` 一族取作 glibc 2.38 的名称。索引中最早的 glibc 为 2.34
  （`sysroot = "xim:glibc@2.34"`），供 Clang 制作的 C 库与使用 libc++ 的 C++ 库；其余情形使用缺省的 glibc。
- **试用**时，从一个工程以腿所陈述的最低与最高版本的工具链各使用一次该包：接口由使用方的编译器编译。

### 两种形式（2026.12.26.1+）

`--linkage static,shared`，或 `[pack] linkage = ["static", "shared"]`，一次打包写出库的
两种形式。静态库在腿的目录，共享库（PE 上连同导入库）在腿的 `shared/`。消费方链接静态
库；对该依赖写 `linkage = "shared"`，或整图写 `[build] dependency_linkage = "shared"`，
链接共享库。只写 `--linkage shared` 时只写出共享库，`kind = "lib"` 的目标亦然。

`kind = "lib"` 的目标写出的共享库，以及 `--from` 由索引中的包制作的共享库，与依赖该包的构建为它取的名字
相同（[04](04-mcpp-toml.md)）：`mathkit` 写出 `shared/libmathkit.so`，命名空间 `acme` 的 `mathkit` 写出
`shared/libacme_mathkit.so`。以 `acme.mathkit` 打包的另一个库链接的就是这个名字的文件，同时使用两个包的程序中有它。
工程自己陈述的 `kind = "shared"` 目标保持自己的名字 `lib<目标>.so`；无论哪一种，`soname` 都是它被加载的名字。静态库保持
目标名。

> 这些条件块一律是 `cfg(...)`，从不是裸的 `[target.'<三元组>']` 键。在 mcpp
> 2026.8.18.1 之前，裸三元组形式在没有显式 `--target` 时是失效的，于是用它的
> 包会在 CI 里正常工作，却在开发者的机器上静默丢掉这些 flag。mcpp 生成的是
> 在每一个客户端上含义都一致的那种写法。

## 依赖

一个静态归档**不携带**它所依赖的代码，所以包会把这些依赖记录下来，由消费方
解析：

```toml
[dependencies]
"compat.zlib" = "1.3.2"
```

每条腿都有的依赖写在这里。只有部分腿有的依赖（例如源码写了 `[target.'cfg(env = "musl")'.dependencies]`
时的 musl 腿）写在这些腿的目标的 `[target.<selector>.dependencies]`，只有某条腿制作时用到的版本写在它的
`[distribution.legs]` 表。两条腿中要求或 feature 不同的同一依赖分别写出。要求了 feature 或
`default-features = false` 的依赖以带这些键的表写出（mcpp 2026.12.26.1+）。

`path` 与 `git` 的来源不被记录：它们指向发布者自己的磁盘或一个提交，原样重新发布出去，
等于把一个在消费方机器上含义完全不同的地址交给了对方。这样的依赖在旁边写出版本时，以该版本
记录，与 `mcpp publish` 相同（mcpp 2026.12.26.1+）：

```toml
acme.net = { path = "../net", version = "0.3.0" }    # 记录为 "acme.net" = "0.3.0"
```

没有写出版本的依赖不进入包；消费方因此缺少它的模块或代码时，`mcpp pack` 会指明
（`pack/dependency-not-named`）。库所展示的它的头文件在包内。

共享库与其构建相同，含有它所链接的依赖的代码；只有依赖是单独的库时才另需要它：工程陈述了
`linkage = "shared"`，或该平台的库也供其他系统的程序使用（见下）。

为某些平台构建的库（例如映像平台），其平台为 C 库与 C++ 运行时加入的包不写入
依赖：消费方的平台加入它自己的（mcpp 2026.12.26.1+）。

## 映像平台的库（2026.12.26.1+）

对 `x86_64-openkal` 一类目标，`mcpp pack` 写出的静态库包与共享库包，消费方不作
任何修改即可链接并运行：

- 共享库采用平台的名字（`lib<名>.okso`）；以 ELF 形式写的 `soname` 被报告且不使用；
- 映像导出库自己的函数，尽管平台以 `-fvisibility=hidden` 编译（[35](35-platforms.md)）；
- 共享映像先剥离后封装；
- 清单以文件指名该映像，消费方的封装检查得到它，它被放置在消费方的程序旁。

### Linux、macOS 与 Windows 的程序使用映像

平台指明了相应的程序时（[35](35-platforms.md)，openkal-platform 即是），包另携带一个**接口**：
与库同名的头文件或模块，以及把每次调用转给映像的源码。为这样的目标打包的库，在 `--linkage` 与
`[pack] linkage` 都未陈述时写出两种形式，接口由共享的一种得出：

```bash
mcpp pack mathkit --target x86_64-openkal --target aarch64-openkal
```

```text
  Generating the interface of mathkit's images for native programs
      Native complete on linux, macos, windows
```

此时 `kind = "lib"` 目标的共享库以包所指名的每个依赖及其所用的库为单独的映像，一个进程因此每个库只有一份；
包不能指名的依赖链接在库内。工程陈述为 `kind = "shared"` 的目标含有全部依赖，因为它用在没有依赖解析的地方：
一个插件是只需要运行时的一个文件。

一对映像服务于各系统的程序。消费方只写依赖：

```toml
[dependencies]
mathkit = { path = "third_party/mathkit-0.1.0" }
```

```text
    Prebuilt mathkit 0.1.0  openkal image, carried in the program
```

- **何时使用。** 包没有该目标的腿；接口在目标的系统上完整；本次的编译器能够编译它；包之下的每个库也能以同样
  的方式使用，一个进程因此每个库只有一份。否则拒绝该包，并写出原因。
- **编译的内容**是接口，使用工程自己的编译器与 C++ 标准库。工程不需要映像目标的工具链。
- **映像的位置。** 与所需的运行时一起在程序之中，程序仍是一个文件。依赖写有 `linkage = "shared"` 时，它们是程序
  旁的文件，`mcpp pack` 随程序携带。
- **接口缺少的内容**由 `mcpp pack` 按系统报告，并连同位置与原因列在 `mcpp-package.json` 的 `interface.missing`。
  有缺少的系统上不使用该包。
- **头文件没有写出的内容**，例如可变参数的调用之后有几个参数，在库的元数据表 `interface` 中陈述：清单中为
  `[package.metadata.interface]`，索引描述符中为映像平台的块中的 `metadata = { interface = { … } }`
  （[11 —— 发布一个库](11-publishing-a-library.md)）。多数库不需要它：缺少什么由 `mcpp pack` 说明。其中的键由生成接口的
  程序规定，除它以外没有读取者，从源码构建也不读。

规则见 SPEC-014 §4.10 与 §6.1。

## 旧版本 mcpp 的行为

**能构建。** 生成的 manifest 里每一个键都是既有的键，所以旧客户端能读懂这个
包并把它链接起来。它做不到的是执行上面那两道检查——它无从知道
`provenance = "mcpp-pack …"` 意味着什么。

这是一种降级而不是损坏，而且方向是对的。但这意味着**这道闸门只保护新客户端**，
面向混合版本用户群发布的任何包，都应当把这一点写进发布说明。

## 随包内容与刻意排除的部分

一个已发布的包必须能在不是发布者本人的机器上工作。两个步骤保证这一点，两者
都作用于打包器暂存的每一个产物。

### 构建机的加载器搜索路径会被移除

一次开发构建，会把工具链自己的目录烙进每一个共享对象：

```text
DT_RUNPATH = <home>/registry/data/xpkgs/xim-x-glibc/2.44/lib64
           : <home>/registry/data/xpkgs/xim-x-gcc/16.1.0/lib64
           : <home>/registry/subos/default/lib
```

这对开发构建来说是对的，对一个包来说却是致命的（issue #460），原因在于 ELF
加载器的一条规则：**一个携带任何 `DT_RUNPATH` 的对象，会让加载器在解析它自己
的依赖时，跳过整条继承而来的 `DT_RPATH` 链。** 于是消费方自己那条
`DT_RPATH`——载荷、包目录、SubOS farm，全都是在真正要运行它的那台机器上算出
来的——根本不会被查询，程序死于

```text
error while loading shared libraries: libstdc++.so.6: cannot open shared object file
```

**`$ORIGIN` 不是解法。** 在一个真实的包上、把构建机的 store 变得不可达之后
实测：

| 已发布 `.so` 上的状态 | 是否继承消费方的 `DT_RPATH` | 结果 |
|---|---|---|
| 失效的绝对路径 `DT_RUNPATH` | 否 | 失败 |
| **完全没有这条 tag** | **是** | **能跑** |
| `DT_RUNPATH = $ORIGIN` | 否 | 失败 |
| `DT_RUNPATH = ""` | 否 | 失败 |

关掉继承的是这条 tag 的**存在本身**，不是它的内容。所以 `mcpp pack` 删掉这个
条目，而不是改写它——而删掉并不是一种妥协，它就是正确答案：消费方自己的
`DT_RPATH` 是同一个闭包，只是在它真正有意义的那台机器上被解析出来的。

那条路径**字符串**仍留在 `.dynstr` 里，只是没有人再指向它。`.dynstr` 会被
链接器做尾部合并，一个更短的、仍在使用的字符串可能从这条已死字符串的中间
开始，删掉那些字节因此无法被证明是安全的；`patchelf --remove-rpath` 留下的
残留，在文件大小上与原来逐字节相同。**所以为这件事写的守卫必须读动态段的
条目，绝不能对文件字节做 `grep`**——见 `tests/e2e/_elf_tag.sh`。

在 Mach-O 上，打包器会读出 `LC_RPATH` 并在包将要携带它时发出警告；自动改写
（`install_name_tool -delete_rpath`）尚未实现，因为这个套件里目前还没有任何
测试会产出一个 `.dylib` 来为这次字节级编辑提供判据。

### 调试信息会被移除

旗标、按产物形态分的表格与 `--debug-symbols`，见
[docs/10](10-pack-and-release.md)。对**库**包来说最要紧的一条规则是：一个
静态归档只会被 `--strip-debug`，因为 `--strip-all` 会删掉归档自身的符号索引，
使消费方的链接失败并报
`archive has no index; run ranlib to add one`。

### 不分发 LTO 中间码（2026.10.5.2+）

`lto = true` 的 profile 下，被打包的静态库的对象不以 LTO 编译：没有 `-flto` 中间码，
在 cl.exe 上也没有 `/GL` 对象。这种代码只能由写出它的编译器版本读取，而预制的归档
会被其它版本消费。构建报告一次，摘要显示 `+ lto (partial)`。同一次构建中的程序与
共享库仍然使用 LTO。

## 当前边界

| | 状态 |
|---|---|
| `kind = "lib"`（静态） | 每个 target，三个平台都测过 |
| `kind = "shared"` on Linux/ELF | —— 包同时携带链接名与 SONAME，不含构建机的加载器路径 |
| `kind = "shared"` on PE / MinGW(`*-windows-gnu`) | —— 包同时携带 `.dll` **及其**导入库 |
| `kind = "shared"` on Mach-O(`*-macos`) | —— install name 为 `@rpath/<file>`，`.dylib` 可重定位。`LC_RPATH` 只被报告，尚未被改写 |
| `kind = "shared"` on PE / MSVC(`*-windows-msvc`) | —— mcpp 生成 `.def`；见下文 |
| `kind = "shared"` on `*-musl` | musl target 是静态链接的 |
| 同一个包为同一个三元组携带两套 ABI(gcc **与** clang) | leg 的选择是 `cfg(arch/os/env)`；每套 ABI 各发布一个包 |
| 发布预编译 BMI | 未尝试；BMI 与编译器构建逐位绑定 |
| 把依赖打包进去 | 改为声明依赖（见上文） |
| 用**原生 `cl.exe`** 消费这种包 | —— 经由方言中立的链接意图；见下文 |

### MSVC ABI 上的符号导出

除非源码写了 `__declspec(dllexport)`，或一份 `.def` 文件列出了符号，MSVC 不会
从一个 DLL 导出任何东西。两者都没有时，导入库会是空的，每个消费方都会因为一批
明明就在对象文件里的符号拿到 unresolved externals。MinGW 的链接器会自动导出，
把这个问题整个遮住；lld-link 的 MSVC 形态刻意不这样做，因为 PE 的导出上限是
65535。

mcpp 从对象文件生成 `.def`——这正是 CMake 的 `WINDOWS_EXPORT_ALL_SYMBOLS`
自 3.4 起在做的事。它是构建图里的一个节点，输入就是链接所消费的那批对象，
因此导出面不会与「实际编译了什么」发生漂移。普通 COFF 对象直接读取；LLVM
bitcode 检查（尚未发布的源码构建）使用所选 LLVM 编译器和它旁边的 `llvm-nm`，
支持 FullLTO 和 ThinLTO。

**有两条限制是任何工具都消不掉的**，与 CMake 为同一机制记录的正是同样两条：

| | |
|---|---|
| 导出的**数据** | 消费方的声明上仍需要 `__declspec(dllimport)`；没有它，链接器读到的是一个调用桩，而不是值本身 |
| **vtable** 被引用的类 | 整个类都要被标注，例如一个带虚函数的类的委托构造函数 |

两者都靠标注来回答，而且**标注优先**：一个已经带 `/EXPORT:` 指令的对象——那
正是 `__declspec(dllexport)` 产生的——会让 mcpp 写入空的 `EXPORTS` 节。在其上再
叠加一份列表，会把同一批符号导出两次（`LNK4197`），还会把其余所有符号也一并
导出，用「全部」取代作者选定的那个公开面。bitcode 的 `dllexport` 存储类别和
linker-option 元数据表达同样的意图。导出意图在枚举候选符号前检查。每个 target
可以通过 [`windows_auto_export`](04-mcpp-toml.md#windows_auto_export--msvc-abi-上的导出发现mcpp-20261051)
关闭导出发现，[`exports`](04-mcpp-toml.md#exports--产物发布的符号集合mcpp-2026965) 收窄发现的结果。

超过 65535 个可导出符号时，mcpp 拒绝而不是截断。一个被截断的导出表能干净地
链接完成，随后在恰好需要那个掉出去的符号的消费方那里失败。

### 包里的链接旗标是 GNU 拼写

生成的 manifest 按下面这种形式为每个 leg 选择产物：

```toml
[target.'cfg(all(arch = "x86_64", os = "windows", env = "msvc"))'.build]
ldflags = ["-Llib/x86_64-windows-msvc", "-lmathkit"]
```

mcpp 用到的每一个 driver 都吃这一套——包括 Windows 上默认的、面向 MSVC ABI
的 clang。**原生 `cl.exe` 不吃这一套**：它不认 `-L`。所以包里会把同一句话再
写一遍，这一遍不带方言：

```toml
[target.'cfg(all(arch = "x86_64", os = "windows", env = "msvc"))'.runtime]
link_library_dirs = ["lib/x86_64-windows-msvc"]
libraries         = ["mathkit"]
```

mcpp 会按 target 把它们渲染成 `/LIBPATH:` + `<name>.lib`，或者 `-L` +
`-l<name>`，于是 `cl.exe` 的消费方也能链接这个包。这两个键不是新词表——
`[runtime]` 顶层一直就带着这两个键，这里只是让它们能够按 target 分开给出。

**两种拼写都会被写出来，而更新版本的 mcpp 会丢掉那一条 leg 的库引用，而不是
把两者叠加。** 旧版 mcpp 只读 `ldflags`，并静默忽略 `runtime` 块，所以去掉
`ldflags` 会让所有旧客户端拿不到任何链接 flag；而两者都生效，又会把 `-L` 重新
送回 `cl` 的命令行——那正是要避免的事。

有一条 leg 被刻意排除在这条规则之外：一条 **PE/MinGW 共享库**的 leg，链接行是
`-L… -Wl,-Bdynamic -lmathkit`，而 `-Wl,-Bdynamic` 只有紧邻它所启用的那个 `-l`
时才生效——mcpp 给 PE 可执行文件加了 `-static`，否则链接器会停在纯静态模式，
拒绝一个导入库。中立形式无法表达「先切换链接模式」，所以这条 leg 保留了能用
的那种拼写。这不付出任何代价：PE/MinGW 的 leg 不是 MSVC ABI 的 leg，`cl.exe`
永远读不到它。

改成直接写文件路径（`lib/<triple>/mathkit.lib`）是每个 driver 都能吃的拼写，
但同样行不通：ninja 执行链接命令时，cwd 是**输出目录**，而只有 include 家族的
前缀（`-I`、`-L` 等）会相对包根被绝对化，一个不带前缀的 token 就会被到错误的
地方去找——`ld: cannot find lib/x86_64-windows-gnu/libmathkit.a`。而 manifest
里写绝对路径，就不再可重定位了。

方言中立的通道确实存在——`[runtime] link_library_dirs` 与 `libraries`，
mcpp 会依目标把它们渲染成 `/LIBPATH:` + `name.lib` 或 `-L` + `-lname`——但只在
顶层读取，而一个包需要它**按每条 leg** 分别给出。实测：一个更早版本的 mcpp
读到 `[target.'cfg(…)'.runtime]` 时不会报错，而是静默忽略它。这对这个用途来说
是错的那一种容忍——把一条 leg 的链接 flag 移到那里，会让所有旧客户端一个链接
flag 都拿不到，所以要正确地补上这一块，要么两种拼写都携带（代价是在新客户端上
把库链接两遍），要么给这类包一个版本下界。

### 实现分区

`mcpp pack` 把实现分区（`module M:part;`，不带 `export`）当作私有的：它的源码
留下，它的对象文件随归档一起发出去。

如果被发布的接口 *import* 了一个实现分区，消费方没有那份源码就编不出 BMI，
所以它**会**被发布——而 `mcpp pack` 会说出这件事：

```
warning: secret.cppm is an implementation partition, and the published interface
         reaches it — so its SOURCE is being published.
```

> 在 mcpp 2026.8.18.1 之前，扫描器把 `module M:part;` 记成**「requires
> `M:part`，provides 空」**——一个文件 requires 自己的名字，于是图里**没有**
> 一条从「import 该分区的单元」到「定义该分区的单元」的边，构建顺序因此不受
> 约束：GCC 与 macOS clang 靠各自的依赖扫描兜住了这一点，**Windows clang 则以
> `failed to read compiled module` 失败**。此前实现分区在 Windows 上无法使用，
> 原因即在于此。

### 类别无法判定的分区

`[scan_overrides."<glob>"]` 只说明一个文件提供哪些模块，却没有地方能说明那条
声明是否带 `export`；P1689 扫描器也可能省略 `is-interface`。无论哪种情况，
源码都会被发布——消费方没有它就编不出 BMI——而 `mcpp pack` 会指出当前属于
这两种情况中的哪一种：

```
warning: secret.cppm provides a module PARTITION and mcpp cannot tell which kind:
         the unit is declared in `[scan_overrides]`, which has nowhere to say
         whether the declaration carries `export`, …
```

> 在 2026.8.18.1 之前，这种情况会得到「它是接口」这个答案——恰恰是**不产生
> 任何警告**的那个答案——于是这样声明的实现分区被一声不响地发布了出去。
> 发布得太少，会让消费方编译失败并点名那个模块；发布得太多，会把私有源码
> 发布出去，而什么都不会失败。未知的情况必须发出声音。

## 验证范围

e2e 套件按宿主能力为每条测试开门，所以「套件是绿的」与「这一条确实跑了」是两句
不同的话。实际跑在哪里：

| 断言 | linux | macOS | windows |
|---|---|---|---|
| 布局、两种接口模式、闭包、两道检查、workspace 根、指名 target、`sources = []`、裸三元组谓词 | yes | | yes |
| 多 target 包，两条 leg 共用**同一个**产物名（`gnu` + `musl`） | yes | *不可能* | — |
| 多 target 包，两条 leg 各自**不同**的产物名（`msvc` + `mingw`） | — | *不可能* | yes |
| 跨越操作系统边界的多 target 包（含一条 PE leg） | yes | — | — |
| CMake 以 `.cps` 导入包的模块 | yes | — | — |
| PE 共享库：构建、打包、链接、运行 | (wine) | — | — |
| Mach-O 共享库离开构建树后仍可重定位 | — | yes | — |
| MSVC 因导出原因拒绝 `kind = "shared"` | — | — | yes |
| 一个已发布的 mcpp 消费本版本产出的包 | 仅本机 | 仅本机 | 仅本机 |
| 打包出的 `.so` 不携带构建机的加载器路径，**且把这个缺陷放回去时守卫能看见** | yes | — | — |
| 被 strip 过的静态归档仍可链接；被 strip 过的共享库仍可加载；`--no-strip` / `[pack] strip` / `--debug-symbols` 两侧都测过 | yes | — | — |
| ELF 编辑器在 ELF32 与大端序上的行为 | 单测 | 单测 | 单测 |

*不可能*不是一个缺口：一台 macOS 宿主只能服务一个 target(`host_can_serve`，
`registry.cppm`)，所以两条 leg 的包在那里根本产不出来。

最后一行如实记录了一个真实的空白：每个 CI job 都从一份已发布的 mcpp 自举，但
那个入口是 xvm 的一个 **shim**，在 e2e 套件的环境下它会回答「未安装」。因此
旧客户端检查的**静态那一半**（生成的 manifest 不含任何旧版 mcpp 读不懂的段）
在每个平台上都跑过，而**真实的那一半**——用上一个已发布版本的 mcpp 去构建
这个包——是手工跑的，不是由 CI 跑的。
