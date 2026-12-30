# 07 —— 工作空间

**读者：** 仓库里不止一个包的作者。

**本章回答的那一个问题：** 多个包怎样成为一次构建，以及一个成员与其余成员共享什么。

**不在这里：** 把这些包发布出去，那是 [11 —— 发布一个库](11-publishing-a-library.md)。
在此之前：[06 —— Feature 与能力](06-features-and-capabilities.md)。在此之后：
[08 —— 测试](08-testing.md)。

工作空间在同一个仓库中组织多个相关的 mcpp 包（库或应用程序）。各成员包共享统一
的依赖版本与工具链配置，同时各自保留独立的 `mcpp.toml` 工程文件。

## 1. 概述

工作空间解决以下问题：

- **依赖版本统一管理**——多个子包使用相同版本的第三方依赖，避免重复声明与版本漂移。
- **工具链配置共享**——在工作空间根声明一次工具链，成员继承或按需覆盖。
- **多包协同开发**——库与应用在同一仓库中开发，通过 `path` 依赖相互引用。

工作空间不改变依赖的声明方式。成员之间通过既有的 `path = "..."` 机制相互引用，
与非工作空间工程的用法完全一致。

## 2. 工程文件结构

### 2.1 工作空间根

在仓库根目录的 `mcpp.toml` 中声明 `[workspace]`：

```toml
[workspace]
members = [
    "libs/core",
    "libs/http",
    "apps/server",
]
```

`members` 列出各成员包的相对路径，每个路径下必须包含各自的 `mcpp.toml`。路径逐个写出，`libs/*`
这样的模式不展开。

### 2.2 虚拟工作空间与带根包的工作空间

**虚拟工作空间**：根 `mcpp.toml` 只含 `[workspace]`，不含 `[package]`。根目录不
产出构建产物，只作为管理节点。

```toml
# 虚拟工作空间 —— 只有 [workspace]
[workspace]
members = ["libs/core", "apps/server"]
```

**带根包的工作空间**：根 `mcpp.toml` 同时含 `[package]` 与 `[workspace]`。根目录
本身也是一个可构建的包。

```toml
[workspace]
members = ["libs/core"]

[package]
name    = "myapp"
version = "0.1.0"

[dependencies]
myproject.core = { path = "libs/core" }
```

### 2.3 成员工程文件

各成员维护自己的 `mcpp.toml`，结构与普通工程相同：

```toml
# libs/core/mcpp.toml
[package]
namespace = "myproject"
name      = "core"
version   = "0.1.0"

[targets.core]
kind = "lib"
```

成员之间通过 `path` 依赖相互引用：

```toml
# libs/http/mcpp.toml
[package]
namespace = "myproject"
name      = "http"
version   = "0.1.0"

[dependencies]
compat.mbedtls.workspace = true
myproject.core = { path = "../core" }
```

## 3. 依赖版本的继承

在 `[workspace.dependencies]` 中集中声明依赖版本，成员通过 `.workspace = true`
继承：

```toml
# 根 mcpp.toml
[workspace.dependencies]
cmdline           = "0.0.2"
compat.gtest      = "1.15.2"
compat.mbedtls    = "3.6.1"
mcpplibs.capi.lua = "0.0.3"  # 精确 selector:(mcpplibs.capi, lua)
```

```toml
# 成员 mcpp.toml
[dependencies]
compat.mbedtls.workspace = true  # 继承版本 → "3.6.1"

[dev-dependencies]
compat.gtest.workspace = true    # 继承版本 → "1.15.2"
```

`[workspace.dependencies]` 条目请求的特性随其来源一起继承，排在成员自己的特性之前；
成员写出 `default-features` 时以成员为准（mcpp 2026.10.11.1+）。边上的其余请求——
`host-module`、`tools`、`artifacts`、`reexport`、`visibility`、`linkage`——属于成员自己的
条目，因为同一个工作空间条目可以被继承进 `[dependencies]` 与 `[build-dependencies]`，
两处含义不同；写在 `[workspace.dependencies]` 中时逐个给出警告，`--strict` 下拒绝。

```toml
[workspace.dependencies]
hl = { path = "libs/hl", features = ["x"] }

# 成员 mcpp.toml
[dependencies]
hl = { workspace = true, features = ["y"] }    # 请求 x 与 y
```

条目在成员写下它的任何表里继承：`[dependencies]`、`[dev-dependencies]`、`[build-dependencies]`、
`[feature-deps.<feature>]`，以及目标选择器下的同名表（`[target.'cfg(os = "linux")'.dependencies]`）。
2026.10.26.2 之前，写在目标选择器下或特性之后的条目不带来源，并从索引解析。

成员可以覆盖继承来的版本：

```toml
[dependencies]
compat.mbedtls = "4.0.0"  # override; does not use the workspace version
```

写了 `.workspace = true` 而没有工作空间解析它的条目，在该包进入构建的每个位置（根包、
`-p` 选中的成员、`path`、`git` 与索引依赖）都被拒绝，消息点名所在的表与条目
（mcpp 2026.9.27.1+）。它按 `members` 列出该包的工作空间的 `[workspace.dependencies]`
解析；带自己 `[package]` 的工作空间根以同样方式解析自己的条目。

## 4. 工具链与构建配置的继承

`workspace.` 之下的表对全体成员说话；`workspace.` 之外的表只说它所在清单的那个包
（mcpp 2026.10.10.1+）。要与全体成员共享一张表，就加上 `workspace.` 前缀：

| 包自己的表 | 与全体成员共享 |
|---|---|
| `[package]`（元数据、`standard`） | `[workspace.package]` |
| `[build]` | `[workspace.build]` |
| `[dependencies]` 的条目 | `[workspace.dependencies]` + `x.workspace = true`（§3） |
| `[toolchain]` | `[workspace.toolchain]` |
| `[indices]` | `[workspace.indices]` |
| `[profile.<name>]` | `[workspace.profile.<name>]` |
| `[target.<selector>]` 的标量行、`.build`、`.abi`、`.runtime`、`.xlings.workspace` | `[workspace.target.<selector>]` 及同名子表 |
| `[xlings.workspace]` | `[workspace.xlings.workspace]` |

`[workspace.X]` 的键、子表与选择器与 `X` 相同。描述某一个包的键不共享，写在那里会被
拒绝：`[targets]`、`[features]`、`[resources]`、`[test]`、选择器的 `.targets` 与
`.dependencies`、`requires_abi`、`allow_host_libs`，以及 `.build` 表的 `sources` 与按
glob 的 `flags`。`[workspace]` 下的未知表会被拒绝。

```toml
# workspace root
[workspace]
members = ["libs/core", "apps/server"]

[workspace.package]
mcpp = ">=2026.10.10.1"

[workspace.toolchain]
default = "gcc@16.1.0"

[workspace.target.x86_64-linux-musl]
toolchain = "gcc@16.1.0"
linkage   = "static"

[workspace.target.'cfg(os = "windows")'.build]
dialect_cxxflags = ["-DARCH_COMPAT=1"]
```

```toml
# a member overrides the toolchain for itself
[toolchain]
default = "llvm@23.1.3"
```

配置优先级（从高到低）：

1. 命令行参数（`--target`、`--toolchain`、`--profile`、`--static`）
2. 成员 `mcpp.toml` 中的声明
3. 工作空间的 `[workspace.X]` 表
4. 全局配置（`~/.mcpp/config.toml`）
5. 内置默认值

`--toolchain` 与清单声明的工具链不同时，打印一条警告，写出两者以及声明被替换者的文件与键；
`--strict` 不因此失败。

`[workspace.toolchain]`、`[workspace.indices]`、`[workspace.profile.<name>]` 与
`[workspace.target.<triple>]` 的标量行为整个依赖图选择编译器、索引、配置档与目标行，因此
成员在作为一次构建的根时接收它们：从工作空间构建、以 `-p` 选中，或作为另一个包的宿主工具
构建。作为依赖到达的成员从该次构建的根取得它们。`[workspace.target.<selector>]` 的各行
（`.build`、`.abi`、`.runtime`、`.xlings.workspace`）与 `[workspace.xlings]` 在每种位置
都到达成员（§4.1）。`[workspace.xlings.overrides]`（载荷在这台机器上从哪里来）与
`[workspace.toolchain]` 一样属于构建的根：成员作为一次构建的根时接收它，作为依赖到达时
不接收（mcpp 2026.10.11.1+；此前作为依赖到达的成员会收到它，随后因声明了 override 被拒绝）。

`[workspace.indices]` 按名字与成员的 `[indices]` 合并，成员的同名项在前。合并后两项指向同一位置
（同一目录，或同一仓库的同一 pin）时构建与 `mcpp index update` 拒绝，原因为
`index-location-named-twice`：该位置会被登记两次，它的每个包会成为同一名字的两个候选。修正是保留一个名字：去掉其中一项，或者在其中一项是工作区项时，改由
用到它的成员各自声明该索引（*2026.11.22.1 起*；此前到安装时才以 ambiguous 失败，不指明两项）。

条件行按所构建的目标求值后计入：其他目标上的 `dialect_cxxflags` 或 `.abi` 行不会把成员与
其他成员分开（§5.4）；对当前目标成立的行，在成员于工作空间的根下构建时生效。

根只有 `[workspace]` 的工作空间在 `[workspace.target.<selector>.abi]` 陈述构建的 abi。每个成员继承该行，
该行是根的陈述，不为任何成员报告。成员自己的清单含 `[target.<selector>.abi]` 时，它作为依赖到达时
被报告，与任何依赖的该表相同（mcpp 2026.11.19.1+；此前每个继承工作空间该行的成员都被报告，mcpp#954）。

不带 `--target` 的构建以宿主为目标，`[target.<宿主三元组>]` 对它生效，与
`--target <宿主三元组>` 相同。

`[feature-xlings.<f>]` 不共享，因为特性属于声明它的包。

**使用 `[workspace.X]` 的工作空间应声明引擎下限。** 早于 2026.10.10.1 的 mcpp 忽略这些表，
不带它们构建成员。`[workspace.package] mcpp = ">=2026.10.10.1"` 让旧版 mcpp 拒绝构建；
不写时构建打印一条 note。

**根自己的表按位置读取。** 工作空间根上没有对应 `[workspace.X]` 写法的 `[toolchain]`、
`[indices]`、`[profile.<name>]`、`[target.<triple>]` 标量行，以及 `[xlings]` /
`[target.<selector>.xlings]` 条目，仍按 2026.10.10.1 之前的方式到达成员：成员自己的
`[toolchain]` 整体替换根的，成员同名的行或配置档整体替换根的，`[indices]` 只到达未声明
任何索引的成员。每次使用打印一条 `manifest/workspace-position` 警告，并给出
`[workspace.X]` 写法；在带 `[package]` 的根上，这些表首先属于根包，警告只对确实经由它们
得到值的成员给出；对作为依赖到达的成员，只在构建的根位于该工作空间之外时给出（根自己的构建
已经包含这些条目）。该读法自 mcpp 2026.10.10.1 弃用，自 mcpp 2027.1 移除
（`workspace-position`，51 —— 支持的版本）。在不带 `[package]` 的根上，同一张表两种写法
并存会被拒绝。

**不带 `[package]` 的根上没有包。** 写在那里的 `[build]`、`[targets]`、`[dependencies]`、
`[features]`、`[resources]`、`[test]`、`[hooks]`、`[runtime]`，以及选择器的 `.build`、
`.abi`、`.runtime`、`.targets`、`.dependencies` 不作用于任何包；每张表打印一条警告，有共享
写法时一并给出，`--strict` 下拒绝。这样的根旁边的 `build.mcpp` 不属于任何包，不会运行，
以同样的方式报告（mcpp 2026.10.11.1+）。

### 4.1 `[workspace.package]` 与 `[workspace.build]`

全体成员共享的包元信息与构建标志，在工作空间根声明一次：

```toml
[workspace]
members = ["libs/core", "libs/http", "apps/server"]

[workspace.package]
standard = 26                  # or "c++26"; both spellings are accepted
version  = "0.4.2"
license  = "Apache-2.0"
authors  = ["example"]

[workspace.build]
cxxflags         = ["-Wall", "-Wextra"]
dialect_cxxflags = ["-fno-exceptions"]
```

成员只声明属于自己的部分：

```toml
[package]
name = "core"
# standard, version, license and authors are inherited;
# [workspace.build] cxxflags are inherited
```

**合并规则。**

| 种类 | 规则 |
|---|---|
| 标量（`standard`、`version`、`license`、`c_standard`、`linkage` 等） | 成员**声明了该键**时成员胜出；否则取工作空间的值 |
| 向量（`cxxflags`、`cflags`、`ldflags`、`dialect_cxxflags`、`include_dirs` 等） | 追加，**工作空间在前** |
| `defines` | 按宏名构成的集合：成员对某个继承来的宏名写出的条目替换它，`!NAME` 移除它（2026.9.25.1+） |
| `[workspace.dependencies]` | 逐依赖显式选择加入，`x.workspace = true`（§3） |

"声明了"指的是这个键被写过，而不是它的值与默认值不同。成员在
`[workspace.package] standard = 26` 之下刻意写 `standard = "c++23"`，得到的就是
c++23；什么都不写的成员得到 c++26。这两种情况值相同而意图相反，所以这一点被
记录下来，而不是靠推断。

标量与向量都是**隐式继承**，不需要逐键选择加入。工作空间要消除的正是"某个成员
忘了选择加入"这种漂移，所以继承是默认行为，覆盖才是需要主动写出的动作。依赖保留
显式选择加入，因为依赖是解析图上的一条边：隐式继承一条边，会在成员自己的
manifest 只字未提的情况下改变它解析到什么。

**追加的向量能覆盖什么。** 成员的词在命令行上排在工作空间的词之后。编译器按
"后者胜出"处理的标志因此可以通过重写来覆盖：`-fno-exceptions` 之后的
`-fexceptions`、`-Wx` 之后的 `-Wno-x`、`-O0` 之后的 `-O2`。头文件目录按顺序搜索，
所以工作空间 `include_dirs` 目录中的头文件，先于成员目录中的同名头文件被找到。
宏通过 `defines` 覆盖，每个宏名只产生一个 `-DNAME` 词：

```toml
# 工作空间根
[workspace.build]
defines = ["LOG_LEVEL=1", "TRACE"]

# 成员
[build]
defines = ["LOG_LEVEL=3", "!TRACE"]   # 以 -DLOG_LEVEL=3 编译，且不定义 TRACE
```

`defines` 条目同样替换同一个包的 `cflags` 或 `cxxflags` 中同名的 `-DNAME` 词。
`!NAME` 要求 mcpp 2026.9.25.1 或更新版本；更早的 mcpp 会把它作为 `-D!NAME` 交给
编译器，那是一个错误。

**每个成员在每种位置上都恰好接收一次继承值**（2026.9.25.1+）：作为命令所构建的包
（`-p <member>`，或在成员目录内执行的命令）、作为另一个成员的 `path` 依赖，以及作为
通过 `git` 引用的、托管在 git 上的工作空间的成员（§6）。作为依赖出现的成员同样会解析
它自己的 `x.workspace = true` 条目。

**成员可以省略 `version`**，只要 `[workspace.package]` 提供了它。这个字段整体上
仍是必需的——两边都没有时会被拒绝，同时指出成员文件和本该提供它的那个
workspace 键。

**并非所有键都可继承。** `[workspace.build] allow_host_libs` 会被拒绝：它关闭的
是某个具体产物的 hermetic 链接检查，而工作空间根若能设置一次，就等于替所有后来
加入、可能从未读过根 manifest 的成员一并关闭了这项检查。**描述"如何构建"的键可
继承；描述"不跑哪项安全检查"的键留在产物所属的那个包里。** `[workspace.package]`
与 `[workspace.build]` 里其他不认识的键同样会被拒绝而不是被忽略：一张以"传播"
为唯一目的的表，如果能静默丢弃某个键，产出的就是一个看起来配置好了、实际上没有
的工作空间。`[workspace.build]` 的键由 `[build]` 的同一个读取函数读取（自 2026.12.20.1 起）：
`[build]` 接受的每种写法在这里同样接受——`cxx_runtime = { shared = "self-contained" }`
给每个成员同一个按角色的值——值的类型不对的键在两张表里都被拒绝。`[build]` 的键作用
于构建它的成员：`cxx_runtime` 写在每个链接共享库的成员上，或在 `[workspace.build]`
写一次给全部成员；没有 `[package]` 的根上的 `[build]` 不作用于任何包，并被报告
（`acts on no package`）。

**命名表逐键合并。** 成员的 `[profile.release]` 与 `[workspace.profile.release]` 合在
一起：成员写下的键属于成员，列表以工作空间的条目在前。`[target.<triple>]` 行按同样的方式
合并。配置档是每张构建图一个的值，因此共享它的成员一起规划、一起编译。

**根包是一个成员。** 根上带 `[package]` 的工作空间中，根包与其它成员一样恰好一次地
接收 `[workspace.package]`、`[workspace.build]` 与每一张 `[workspace.X]` 表，因此它的命令
在每种选择下相同。根清单包含两类表：

| 表 | 归属 | 对根包的作用 | 对其它成员的作用 |
|---|---|---|---|
| `[workspace]` 与每一张 `[workspace.X]` | 工作空间 | 接收，根包自己的声明优先 | 接收；`[workspace.dependencies]` 通过 `x.workspace = true` |
| 其余每一张表（`[package]`、`[build]`、`[toolchain]`、`[target.<selector>]`、`[profile.<name>]`……） | 根包 | 本身的值 | 无（上文的按位置读取除外，直到 mcpp 2027.1） |

根包的 `[build] ldflags` 同样属于它自己：它们到达根包自己的镜像，不到达成员的镜像，
也不到达依赖的共享库。

### 4.2 模块图只有一个标准，每个包自己的单元各有其标准

C++ 模块图有且只有一个标准：BMI 跨档位不兼容，因此图中任何包里提供或导入模块的单元，
都按根包的 `standard` 编译。

两者都不做的单元不读 BMI，按它所属的包陈述的 `standard` 编译（mcpp 2026.12.22.3+）；包没有陈述时，
它跟随图（[04 —— mcpp.toml](04-mcpp-toml.md) §2.1）。没有陈述的成员取 `[workspace.package]` 的档位，
如同自己写了这一行。

当带模块的依赖**陈述**了高于当前图的档位时，mcpp 在编译前就报出来：

```
warning: dependency `render` declares standard = "c++26", and this graph is
         built at c++23
  impact: a C++ module graph has one standard, so its units that provide or
          import a module are compiled at the graph's level; its other units
          are compiled at the one it declares
  help:   raise the consumer's standard to "c++26", or declare it once for
          every member:

            [workspace.package]
            standard = "c++26"
```

这是 warning 而不是 error——这类构建通常仍会成功，`--strict` 会把它提升为
错误。没有模块的包不会被这样报出：它的陈述施加于它的每一个单元。它只对**工程作者自己拥有
的 manifest** 生效（根包、workspace 成员、`path` 依赖）：从索引解析来的包不由工程作者修改。

## 5. 构建命令

### 5.1 从工作空间根构建与测试

```bash
mcpp build                  # virtual workspace → builds ALL members; rooted → the root package
mcpp build -p server        # build a specific member and its dependencies
mcpp build -p server -p cli # build several members, in one plan
mcpp build --workspace      # build every member explicitly
mcpp build --workspace --exclude legacy   # every member but legacy
mcpp test                   # virtual workspace → tests ALL members; rooted → the root package
mcpp test  -p core          # test a single member
mcpp test  -p core -p http  # test several members: one plan, one build, one report per member
mcpp test  --workspace      # test every member (one report per member; continues past failures)
```

在**虚拟**工作空间根（只有 `[workspace]`、没有 `[package]`）下，裸 `mcpp build` /
`mcpp test` 作用于**全体**成员；在**带根包**的工作空间（`[package]` +
`[workspace]`）下，两者作用于根包；`--workspace` 作用于根包与全体成员。
对多个成员的 `mcpp test` 把它们放在一起规划、只构建一次（§5.4），然后运行每个成员的
`tests/**/*.cpp`——发现按成员隔离，因此两个成员各有一个 `tests/main.cpp` 也不冲突。

### 5.2 从成员子目录构建

```bash
cd libs/http
mcpp build                  # auto-detects the workspace and builds the current member
```

mcpp 从当前目录向上搜索；若发现某个 `mcpp.toml` 含 `[workspace]` 且当前目录在其
`members` 列表中，则自动进入工作空间模式并继承工作空间配置。此时命令等同于在工作空间根
执行 `mcpp build -p <当前成员>`，在工作空间的构建目录中构建（§6）。

### 5.3 `-p, --package` 选项

`-p` 可用于 `build`、`test`、`run`、`mcpp emit build-database` 等命令，指定目标成员。
选项名说的是**包**，参数值按下述顺序解析：

1. 成员的限定名 `<namespace>.<name>`（只有声明了 namespace 的成员才有这个拼法）；
2. 否则，成员裸的 `package.name`——如果两个以上成员共享它，拒绝并点名每一个匹配；
3. 否则，成员在 `[workspace] members` 里写的路径，或其目录名的最后一段（历史拼法，
   作为回落保留）。

绝对路径的参数值指定它所到达目录的那个成员（2026.12.26.1+），与命令在工作空间内的
哪个目录运行无关。

不在工作空间中时，这个选项命名包自己：它的名字、限定名、`.` 或它的目录。其他值被拒绝
（2026.12.31.1+）。

```bash
mcpp build -p server        # matches apps/server（按目录或包名）
mcpp test -p core           # matches libs/core
mcpp run -p server -- --port 8080
```

参数值若既是某个成员的包名，又是另一个成员的目录，选中包名所命名的那个成员，并给
出警告点名另一个成员——选项名的是包，包名的精确匹配压过恰好同名的目录。

#### 多个成员（mcpp 2026.10.1.1+）

`-p` 可以在 `build`、`test` 与 `mcpp emit build-database` 上重复。每个值指定一个成员，
按上述顺序解析，命令作用于所有这些成员。选择是一个**集合**，无论 `-p` 怎么排列，都按
`[workspace] members` 的顺序保存；同一个成员被两种拼法各指定一次，只选中一次。

```bash
mcpp build -p server -p cli         # the same members as -p cli -p server
mcpp test  -p core -p http
```

指定不到任何成员的值会在规划任何内容之前被拒绝，拒绝信息列出各成员。`-p` 与 `--workspace` 同时出现也会被拒绝：两者陈述了两种选择，任何一方都不会被默认取代另一方。`mcpp run` 执行
一个程序，所以只作用于一个成员：第二个 `-p` 被拒绝，并点名所有被指定的成员，绝不会被
理解为"取最后一个"。

#### 排除成员：`--exclude`

```bash
mcpp build --workspace --exclude legacy      # every member but legacy
mcpp test  --exclude legacy --exclude bench  # at a virtual root: every member but two
```

`--exclude <name>` 可以在 `build`、`test` 与 `mcpp emit build-database` 上重复。它的值按
与 `-p` 相同的方式解析，从"选中每个成员"的选择中去掉成员：`--workspace`，或不带 `-p` 的
虚拟根。下列情形在规划任何内容之前被拒绝：与 `-p` 同时出现；两种形式都不适用时（在成员
目录中，或在带根包的根下且没有 `--workspace`）；名字不匹配任何成员；以及它去掉了所有成员。

`--workspace`（用于 `build`、`test` 与 `mcpp emit build-database`）是扇出形式：作用于
**每个**成员。`mcpp test --workspace` 逐成员分别汇报，遇失败继续，只要有任一成员失败就
非零退出——很适合作为"一个测试众多库的工作空间"单条、无需 shell 的 CI 步骤。成员无论因
什么失败都只让自己失败：一个测试、它的包的构建，或者它的规划（无法规划的成员被排除在外，
其余成员重新放在一起规划）。

#### 扇出的汇报

```
   Workspace building 97 members: libs/core, libs/http, ...
   Workspace built members libs/core, libs/http, ... in 120.40s; slowest: obj/libs/jsc/tests/jsc.o 88.0s
   Workspace testing member 'libs/core' (3/97)
test_paths ... ok (0.31s)
 test result ok. 7 passed; 0 failed; finished in 121.10s (plan 0.10s · build 120.40s · run 0.60s)
   Workspace member 'libs/core' (3/97) ok — 7 passed, run 0.60s
...
 workspace result ok. 97 member(s); 412 passed; 0 failed; finished in 355.20s
    slowest: libs/install 32.2s, libs/http 24.1s
```

`M/N` 进度与逐测试耗时。同一配置的成员只构建一次，因此构建只在组的那一行里报告一次：
它的成员、它的墙钟时间，以及占用时间最多的那些边。这就是原先逐成员拆分所给出的信号：
链接要 90 秒、而不是测试慢的成员，会被组的 `slowest:` 边点名。每个成员自己的那一行写
出它的**运行**耗时，最后的 `slowest:` 一行按这个耗时给成员排名。

不能一起规划的成员需要更多次规划，各次规划共用的内容每次都要编译。无法规划的成员以它自己的
原因失败，其余成员在没有它的情况下规划。拒绝没有指明成员时，该组逐次对半划分，直到每一部分都能
规划（2026.12.31.1+）。超出每个配置一次的规划，其次数与原因写在运行的末尾：

```
    planned in 2 groups instead of 1:
      dependency cycle: 'a' [dev-dependencies] -> 'b' -> 'a'
```

`--message-format json` 以 NDJSON 承载同样的数据。每条 test 记录都带成员限定字段
（`"member"`），`group_build` 记录在每个组的第一条测试记录之前说明该组的构建，每个成员的
汇总指明它的组（`build_group`），流的末尾是一条 `workspace_summary` 记录，列出失败成员与
未运行成员——一旦两个成员都有一个叫 `smoke` 的测试，裸测试名就不再能归因。各字段见
[50 —— 机器可读输出](50-machine-output.md#mcpp-test---message-format-json--测试流)。

#### 给扇出设期限

```bash
mcpp test --workspace --timeout 60        # per-test RUN deadline (default 300)
mcpp test --workspace --build-timeout 300 # per-ninja-drive deadline (default 0 = no limit)
mcpp test --workspace --workspace-timeout 1800   # whole fan-out (default 0 = no limit)
```

各成员的运行是串行的，所以一个没有上界的成员会拖住排在它后面的每一个成员。三个期限都是
**汇报而非中止**：测试超时只判该测试失败，扇出继续；构建超时判等待这次构建的成员失败；
`--workspace-timeout` 停止扇出并列出未运行的成员，而不是把进程留给 CI 去 kill——
那样会把进程本该说出的话一并丢掉。

`--workspace-timeout` 限制的是运行，从命令开始时计时：它在每个成员的测试开始前检查，到那
时还没有开始的成员被列为未运行（2026.10.1.1+）。一个组的成员在同一步中构建，期限无法打断
这一步，因此仅构建就超过期限的工作空间会把这次构建做完（由 `--build-timeout` 限制），然后
不再启动任何成员。2026.10.1.1 之前每个成员依次构建、依次运行，期限可以在两次构建之间停止
扇出。

### 5.4 每个配置一张构建图（mcpp 2026.9.29.1+）

对工作空间的命令把成员放在一起规划：被选中的成员及其全部依赖构成一张构建图，只有一个
`build.ninja`，被多个成员使用的成员只编译一次。

- **配置。** 工具链请求、目标、C++ 标准、`dialect_cxxflags`、C++ 运行时、`linkage`、配置档、
  索引，以及其他作用于整张图的 `[build]` 值都相同的成员在同一张图中构建。其中任一项不同的成员
  在各自的图中构建，这些图同时进行，共享命令的并行任务数。条件行（`[target.<selector>.build]
  dialect_cxxflags`、`[target.<selector>.abi]`、`[target.<selector>]` 标量）按所构建的目标求值后
  计入：`--target`，否则成员的 `[build] target`，否则宿主（2026.10.10.1+）。成员写下的相对路径
  （例如它自己的 `[indices]` 路径）按该成员的目录解析。
- **选择。** `--workspace`，以及虚拟工作空间根下不带 `-p` 的命令，选中全体成员；`-p X` 与在
  X 的目录中执行的命令规划 X 及其所依赖的一切；`-p X -p Y` 把两者放在一起规划，作为一个
  选择（§5.3）。这些选择共用构建目录，同一个编译单元在包含它的每个选择中都由同一条命令编译：
  命令取决于单元所属的包、该包所到达的包、选择为它启用的 feature，以及被选成员作为根所持有的
  声明，而不取决于图中的其他任何内容（2026.10.1.2+）。因此先执行 `mcpp build --workspace`
  再执行 `mcpp build -p X` 不编译任何内容；只有当某个包启用的 feature，或被选成员的根声明在
  两条命令中不同时，它才会被重新编译。2026.10.1.2 之前，另有三个关于整张图的事实也会进入
  其他成员的命令：两个成员提供同一个模块名、两个成员从各自目录之外列出同一个文件、某个成员
  构建共享库。
- **编译参数。** 成员的 `cflags`、`cxxflags`、`ldflags` 与 defines 作用于该成员自己的命令。
  修改它们会重新编译该成员以及导入它的单元，构建目录保持不变。
- **Feature。** `--features f` 在每个声明了 `f` 的被选成员中启用它；没有被选成员声明它时，
  命令被拒绝。同一配置中被多个成员使用的包只编译一次，feature 取它们请求的并集；被两个
  配置的成员使用的包在每个配置中各编译一次。每个包实例有自己的目录 `obj/<包>/<摘要>/`，摘要覆盖
  它的 include 目录与编译参数（含 feature 的宏）以及它所导入模块的各包的摘要：`mcpp test` 或另一
  种选择为某个包请求其他 feature 时，该实例在原实例旁编译，交替执行这些命令时两者都不再重新编译
  （2026.11.19.1+；此前一个目录只容纳一个实例，每次切换都重新编译，mcpp#953）。
- **根的声明。** 每个被选成员都像单独规划时的根那样声明依赖：它对某个依赖的 `path` 或
  `git` 覆盖胜过其他包的声明，它的注册表依赖参与索引刷新的判断（2026.9.30.2+）。两个被选
  成员对同一依赖的 checkout（种类或引用）意见不一时被拒绝，并点名双方。
- **链接形态属于工作空间。** 成员依赖边上的 `linkage` 无论成员是被命令选中、还是被另一个
  成员带入都被采纳，因此 `-p X`、在 X 的目录中构建与 `--workspace` 给一个包同一种形态
  （2026.12.22.1+；此前被带入的成员的请求被报告为忽略）。两个成员为同一个包要求两种形态
  时被拒绝并点名双方，被选中的与被带入的同样对待。工作空间之外的包不陈述形态。见 [05 —— 同一依赖两条声明冲突的处理](05-dependencies.md#同一依赖两条声明冲突的处理)。
- **Hooks。** 每个被选成员的 `[hooks]` 按成员顺序在构建前后运行。
- **资源。** 成员的 `[resources]` 与 `windows_code_page` 按该成员的目录与 include 目录编译，
  只嵌入该成员自己的程序与共享库（2026.9.29.2+）。
- **构建程序。** 成员的构建程序按依赖在前的顺序运行；只要程序的输入不变，无论命令选中哪些
  成员，程序的结果都被复用（2026.9.29.5+）。它们的编译同时进行，数量以作业数为上限，只有运行
  遵循这个顺序，因此计划与串行构建写出的相同；多个程序 import 的同一个 host 模块只为它们
  编译一次（2026.10.1.1+；见 [30 — 构建程序](30-build-mcpp.md)）。
- **测试。** 对多个成员的 `mcpp test` 按 `build` 的方式规划：每个配置一次，包含各成员的
  测试，因此成员共用的包只编译一次，它的构建程序只运行一次，它的 feature 是选择所请求的
  并集（2026.10.1.1+）。该配置的包与测试二进制只构建一次；然后每个成员的测试按成员顺序
  运行，使用该成员自己的运行时目录，而不是其他成员的。在 `mcpp build --workspace` 之后运行
  的测试不会编译构建已经编译过的任何内容，除非某个 dev-dependency 改变了包的 feature。
  对一个成员的 `mcpp test` 是该成员的一次规划，一如既往。
- **编译数据库。** `mcpp build --configure-only` 与 `mcpp emit build-database` 按构建的方式
  规划，每个配置一次规划并包含各成员的测试，因此成员共用的包在每个配置中只描述一次。规划了
  多个配置的命令只写一次根目录的副本(在 `[build] compile_commands` 指定时)，内容为各配置数据库的并集
  （2026.9.29.5+）。
- **无事可做的构建。** 在没有任何改动时重复执行的命令，每个配置只做一次检查，不重新规划，命令写明 profile
  （`--release`、`--profile <name>`）时同样如此（2026.12.29.2+）。
- **模块名。** 模块名在一个程序之内唯一，而不是在一张图之内唯一（2026.9.30.2+）。不共享任何
  程序的两个成员可以各自提供同名模块，一条 `--workspace` 命令会把两者都构建出来；同时链接两者的
  成员会被拒绝。见 [05 —— 每个程序里一个名字只对应一个模块](05-dependencies.md#每个程序里一个名字只对应一个模块mcpp-20269302)。

### 5.5 同时的两个命令，与一个配置的目录随时间的变化

一个配置的构建目录在两种锁之下写入，只在写目录时持有。读取清单、解析、下载、确定工具链与扫描都不持锁；`mcpp test` 在第一个
测试运行之前释放它的锁，`mcpp run` 在程序启动之前释放。

- **每个选择有自己的计划（2026.12.4.1+）。** 一个命令选择的成员确定一个计划：它的构建图、ninja 状态、记录与运行位于配置目录的
  `plans/<16 位十六进制>/`，在计划的锁之下。目录本身由每个计划以共享方式持有，由整体改变它的操作以排他方式持有：创建、接替、
  为另一个编译器构建而更新，以及 `mcpp clean`。
- **选择不同成员的命令同时构建。** 二者都到达的单元由先到者编译；另一方的编译执行器在单元缓存中找到它并放置，不启动编译器。
  二者都链接的产物以产物的名字写入各自的临时目录，再改名到产物上。
- **同一选择的命令排队。** 等待的一方说明持有计划的命令（`Waiting … for the plan of member 'a', held by …`），继续时
  几乎无事可做。源码改动时正在运行的测试运行的是改动前链接的程序；下一次构建编译该改动。
- **这种持有方式是条件，不是承诺。** 编译器的输出可重定向且单元缓存开启时，计划才有自己的目录；否则——工作区之外、
  `--cache off`、`bmi_schedule = "on"`、图中有动作（动作原地写出输出）、以及 `plan-locks` 条目关闭时（[26](26-build-optimizations.md)）——配置的目录以排他
  方式持有，与 2026.12.4.1 之前相同。`mcpp why toolchain` 说明一次构建采用哪一种及其原因（`plan locks: selection (…)`）。
- **不同配置的命令互不等待。** 规划出不同配置的 profile 或目标是不同的目录。
- 一个选择的第一次构建把它的每条边各运行一次：别的选择已构建的单元是一次查找，不是一次编译。此后它的构建与任何计划相同。
- 等待目录一秒以上时，`Finished` 说明等待的时长（2026.11.13.1+）。

一个配置的目录以其**谱系**命名（2026.11.13.1+）：编译器家族、目标、标准库家族、C++ 标准、配置的选项与所陈述的基座（默认基座
与陈述的 sysroot 是两个配置）。随时间演进的部分——mcpp 的版本、编译器的版本与构建、标准库的版本、基座的内容、构建所读的每个载荷的修订号——记在目录内（`toolchain`、`toolchain.base`、`payloads`、`fingerprint`），不在名字中。`toolchain` 按各版本一致的
写法写出，因此与 2026.12.26.1 之前的版本交替构建不清空任何内容；`toolchain.base` 记基座中编译产物所依据的部分（2026.12.26.1 起）。构建图经
目录自己的 mcpp 链接 `engine/epoch-<N>/mcpp` 运行 mcpp，每次构建使之为正在运行的 mcpp，因此没有命令含带 mcpp 版本的路径。
mcpp 升级后，编译器、选项与文件未变的命令保持不变，ninja 只编译新版本改变的部分；编译器的构建不同、基座的内容改变或一个载荷重新打包时，
目录在原处清空（`Replaced`）。链接路径中的 epoch 只在某个版本自身的构建步骤写出不同内容时改变，此时各步重新运行。2026.11.13.1 之前
目录名是完整的指纹：升级把目录移到新的名字，而每个成员的命令都含这个名字，于是每个成员都重新编译。2026.11.13.1 的第一次构建
接管这样的目录一次。

## 6. 目录布局

工作空间推荐的目录布局：

```
myproject/
├── mcpp.toml               # [workspace] declaration
├── libs/
│   ├── core/
│   │   ├── mcpp.toml       # [package] namespace="myproject" name="core"
│   │   └── src/
│   │       └── core.cppm   # export module myproject.core;
│   └── http/
│       ├── mcpp.toml
│       └── src/
│           └── http.cppm   # export module myproject.http;
└── apps/
    └── server/
        ├── mcpp.toml
        └── src/
            └── main.cpp    # import myproject.http;
```

工作空间在其根目录构建（2026.9.29.1+）：

```
myproject/
├── mcpp.lock                               # 整个工作空间一份锁文件
└── target/
    ├── <target>/<profile>/bin/             # 产物（docs/09）
    │   ├── server/                         # 成员的产物：bin/<包名>/
    │   │   ├── server
    │   │   └── libfoo.so                   # 其程序加载的共享库与运行时文件
    │   └── ...
    └── .build/<configuration>/             # 引擎自己的，每个配置一个（§5.5）
        ├── build.ninja, compile_commands.json  # 一张图、一份数据库
        ├── obj/<package>/<digest>/         # 各包实例的中间产物
        ├── gcm.cache/<package>/<digest>/   # 各实例的 BMI（clang 为 pcm.cache）
        ├── instances.tsv                   # 构建最近一次使用各实例的时间
        └── modmap/                         # 导入它们的编译单元所读的模块映射
```

- 在两个配置中构建的成员（`standard` 不同）的产物，并列在同一个目标与 profile 的目录中。
- 成员的程序与共享库位于它的**产物目录** `bin/<包名>/`，其程序加载的共享库、DLL 与部署文件
  放在旁边。两个成员包名相同时使用 `bin/<namespace>.<name>/`。带根包的工作空间中，根包仍使用
  `bin/`；与根包的某个程序或测试同名的成员同样使用 `bin/<namespace>.<name>/`，因为那些程序是
  `bin/` 中的文件（2026.12.31.1+）。没有命名空间的成员无法与该程序一起规划，以原因码
  `product-directory-collision` 被拒绝。
- 放入多个产物目录的共享库，在支持硬链接的文件系统上是同一个文件的多个名字，其他情况下被复制。
- 工作空间根的编译数据库(在 `[build] compile_commands` 指定时)覆盖所有已构建或已配置的成员。
- 工作空间根的 `mcpp.lock` 记录全体成员的解析结果。`mcpp build --workspace` 写入完整记录；
  `mcpp build -p X` 更新 X 所在图中的条目。条目的键取工作空间声明该依赖时的写法：先看自身的 `[dependencies]`，再看
  `[workspace.dependencies]`，再按 `members` 列出的顺序看各成员，无论命令是否选中它。键与其散列因此不随命令规划哪些成员而变。
- 成员的构建程序写入 `<member>/target/.build-mcpp/`。各成员的构建程序在 workspace 的构建程序图
  `target/.build-mcpp/host/` 中编译，多个程序 import 的库只编一次。
- 早期版本的 mcpp 在成员自己的 `target/` 下留下的构建目录不再被读取；`mcpp clean --stale`
  会删除它们。

工作空间之外的工程，以成员身份引用托管在 git 上的工作空间中的一个成员：
`myproject.http = { git = "...", rev = "..." }` 会在根 manifest 的 `members`
中选中 `libs/http`，取同一个提交，而该成员会像在工作空间内部一样继承
`[workspace.package]`（mcpp 2026.9.16.1+；见 [05 —— 依赖](05-dependencies.md)）。
它还继承所在仓库的 `[workspace.build]`，并按该仓库的 `[workspace.dependencies]`
解析自己的 `x.workspace = true` 条目（2026.9.25.1+），因此同一个提交在它自己的
检出中与在使用方的依赖图中以相同方式编译。索引描述符指向 tag tarball 内的成员时，
该成员以同样方式取得 tarball 中的工作空间。工作空间之外的工程或成员的构建程序以 `path`
到达的成员，同样从它自己的工作空间继承：它上方最近的、`members` 列出它的工作空间，它在检出
或归档之内时只在其中查找 *（2026.12.20.1 起）*；此前它的 `x.workspace = true` 条目在那里被拒绝。
用 `mcpp publish` 发布成员时，继承来的值
被写入发布的清单（[11 —— 发布库](11-publishing-a-library.md)）。

## 7. 与 C++ 模块的关系

工作空间与 C++23 模块机制协同工作：

- **接口可见性由语言控制**——`export module` 与 `import` 语句决定一个模块的
  公开接口，工作空间不施加额外的可见性限制。
- **模块名由库作者决定**——工作空间不要求模块名与包名或命名空间一致。
- **partition 用于内部组织**——通过 `import :internal;`（不带 `export`）导入
  的 partition 对消费者不可见，不需要构建工具介入。

## 8. 完整示例

见 [`examples/04-workspace/`](../../examples/04-workspace/)，一个三成员工作空间
的完整可运行示例。
