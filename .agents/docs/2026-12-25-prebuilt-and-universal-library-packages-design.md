---
subject: distribution
status: active
---

# 预构建库包与通用库包

**日期：** 2026-12-25 · **状态：** 待审阅，尚未实施 ·
**前文：** [库分发](2026-08-17-library-distribution-design.md)、
[分发架构分析](2026-08-17-distribution-architecture-analysis-and-design.md)、
[平台 part 2：打包与分发](2026-10-28-platforms-part2-packaging-and-distribution-design.md)、
[okrun 与镜像的兼容](2026-12-23-okrun-image-compatibility-design.md) ·
**相关规范与文档：** SPEC-004、SPEC-008、SPEC-013、SPEC-014、docs/12、docs/14、docs/24；openkal SPEC 第 12 章；
openkal-image `docs/bind.md`；xpkg 规范；xlings `terminal-output.md`

## 1. 范围

本文给出四项设计，每个仓库以一个拉取请求交付：

- **预构建库包**：mcpp-index 的源码包引用 xim-pkgindex 中的二进制包，使用方以一个键选择它（第 4、5 节）。
- **多 ABI 的库包**：一个包携带同一平台的多种 C++ 标准库（第 5 节）。
- **通用库包**：以 openkal 为目标的库，每种架构一份，供各系统的程序使用，C++ 接口由生成的代码还原（第 6、7 节）。
- **同期修复**：mcpp#1129、#1131 至 #1135，全新安装验证的触发条件，xlings#801、#802 与 xlings 的终端输出（第 8、9 节）。

不在范围内：预编译的 BMI；需要由使用方继承的 C++ 接口（gRPC 的服务类）跨镜像边界；多个镜像共享一份运行时（第 13 节）。

## 2. 测量

环境为 Linux x86_64，mcpp 2026.12.24.1、xlings 2026.12.23.1，另有说明的除外。Windows 与 macOS 上的结论由 CI 取得（第 11 节）。

### 2.1 编译器之间的互用

样例库含虚函数、异常、标准库类型、约束模板、内联静态变量与全局初始化。实现由一个编译器构建，接口与程序由另一个构建。

| 编号 | 组合 | 结果 |
|---|---|---|
| M1 | GCC 15.1、GCC 16.1、clang 23.1.3，均用 libstdc++，模块接口 | 9/9 正常 |
| M2 | clang 20.1.7、22.1.8、23.1.3，各用自带的 libc++，模块接口 | 9/9 正常 |
| M3 | GCC 16.1 与 clang 23.1.3，均用 libc++，头文件接口 | 2/2 正常 |
| M4 | 非 `-fPIC` 的静态库供默认生成 PIE 的编译器使用 | 链接失败 |

### 2.2 现有机制

| 编号 | 事实 |
|---|---|
| M5 | 两种标准库手工合入一个包，以 `cfg(all(…, c++-abi = "libc++"))` 的 `[…runtime]` 选择：GCC 与 clang 各取其一，程序正常 |
| M6 | 同一条件的 `[…build] ldflags` 不进入链接命令，也没有诊断 |
| M7 | 包内任一产物与工具链匹配即通过检查；实际链接的是另一份时不拒绝 |
| M8 | 兼容标签对编译器与标准库作相等比较，不含 CRT、feature 与宏 |
| M9 | `[[runtime.artifacts]]` 的键封闭：出现新键时，早先的 mcpp 拒绝整份清单 |
| M10 | 索引版本条目中的未知键 `mcpp_prebuilt`：2026.9.18.3（索引的 `min_mcpp`）与 2026.12.24.1 照常安装并构建 |
| M11 | 依赖表中的未知键 `try-prebuilt`：2026.12.24.1 给出警告并照常构建 |
| M12 | 引擎仅在构建图含共享库时为目标文件加 `-fPIC` |
| M26 | 包内清单含 `[distribution]` 表（标量与字符串数组）：2026.9.18.3、2026.11.17.2 与 2026.12.24.1 均照常构建并运行，没有诊断 |

### 2.3 openkal 的库包

| 编号 | 事实 |
|---|---|
| M13 | `mcpp pack` 能为 `x86_64-openkal` 写出 `.a` 与 `.okso` |
| M14 | 平台以 `ld.lld` 直接链接时，依赖包声明的 `link_library_dirs` 与 `libraries` 不进入链接命令 |
| M15 | 包把平台的运行时（openkal-musl、openkal-llvm-runtime）写入 `[dependencies]`，使用方因两个包供给 `compiler-runtime` 被拒绝 |
| M16 | 打包在封装之后剥离 `.okso`，加载器以放置说明与可写段不符为由拒绝；`--no-strip` 时正常 |
| M17 | 平台以 `-fvisibility=hidden` 编译，普通库的 `.okso` 不导出任何自己的函数，也没有诊断 |
| M18 | 封装检查只认识本次构建产出的 `.okso`；依赖包携带的被当作未知导入 |
| M19 | ELF 形式的 `soname`（`libx.so.1`）原样写入 `.okso` |
| M20 | 同一个 `.okso` 经 openkal-bind 0.9.1 由 GCC 与 clang 构建的本机程序调用，结果正确 |

### 2.4 镜像的大小

样例为一个整数加法函数，已剥离。

| 编号 | 链接方式 | 大小 | 运行 |
|---|---|---|---|
| M21 | 现状：运行时的 1633 个目标文件逐一给出 | 730 KB | 正常 |
| M22 | 只导出库自己的函数 | 717 KB | 未测 |
| M23 | 运行时作为归档按需取用 | 6.5 KB | 正常 |
| M24 | 函数使用 `std::map`、字符串与异常，按需取用 | 430 KB（现状 715 KB） | **第一次调用即失败** |

M24 失败的原因尚未确认。openkal-musl 的初始化由一个带优先级的构造函数完成，没有符号引用它所在的目标文件，按需取用时可能未被带入。

### 2.5 经镜像的 C++ 接口

样例类以 `std::string`、`std::string_view`、`std::vector<std::string>` 为参数与返回值，并抛出异常。镜像侧的 C 函数与使用方的
`.cppm` 按生成器的产物形式手写。

| 编号 | 事实 |
|---|---|
| M25 | 同一个 `.okso`，GCC 16.1（libstdc++）与 clang 23.1.3（libc++）的程序均以 `import` 使用该类，异常可以捕获 |

| 调用 | 经镜像 | 编译进程序 |
|---|---|---|
| 传入字符串、返回整数 | 6.3 ns | 7.1 ns |
| 返回字符串 | 38.8 ns | 6.4 ns |
| 返回三个字符串的 `vector` | 137 ns | 31 ns |
| 抛出并捕获异常 | 3.95 µs | 0.80 µs |
| 首次调用（装入镜像） | 479 µs | — |

## 3. 决定

| 编号 | 决定 | 依据 |
|---|---|---|
| D1 | 预构建是同一个包的另一种交付形式：依赖、feature、公开接口与锁文件以源码描述为准，二进制只代替编译 | 可以随时退回源码；锁文件不因机器而异 |
| D2 | mcpp-index 的版本条目以 `mcpp_prebuilt = "xim:<包>@<版本>"` 引用二进制包，不写 ABI | ABI 是包的事实，只陈述一次；前缀避免与 xpkg 的字段冲突；M10 |
| D3 | xim-pkgindex 不感知 mcpp-index：其中的库包是普通包，也可作为运行环境 | 依赖方向单一 |
| D4 | 使用方以 `try-prebuilt = true` 选择；不匹配时从源码构建并以一行说明原因 | 跨平台工程不因某个平台缺包而失败 |
| D5 | 只有根工程的 `try-prebuilt` 生效 | 一次构建中一个包只有一种形式，由构建者决定 |
| D6 | 兼容性以范围陈述：标准库的实现相等、版本为下限，编译器不作约束 | M1 至 M3 |
| D7 | 精确事实与范围分开记录，均由 `mcpp pack` 写出；范围经 CI 以两端的工具链验证后才发布 | 事实用于诊断，范围用于选择 |
| D8 | 新的事实写入包内 `mcpp.toml` 的 `[distribution]` 表 | M9、M26 |
| D9 | `mcpp-package.json` 保持为文件清单，不重复 ABI | 合并、描述生成与发行版格式提供者读取它；它记录 `mcpp.toml` 的摘要 |
| D10 | 一个包可以携带同一平台的多种 ABI，由使用方的构建以 `c++-abi` 选择 | M5：选择机制已经存在 |
| D11 | openkal 目标是预构建包的又一条腿，不引入新概念；本机程序不自动改用镜像 | 改用镜像会改变调用方式与运行环境 |
| D12 | 二进制边界只有 C；C++ 接口由生成的代码在两侧转换，由 openkal-bind 生成 | M25；openkal-bind 已经以 clang 读取头文件 |
| D13 | openkal 的规范不加入 C++；C 库与 C++ 运行时仍不作规定（openkal SPEC 12.6） | 核心保持小而稳定 |
| D14 | 生成器对范围之外的声明拒绝并指名，不产出部分可用的结果 | 与 openkal-bind 现有规则一致 |

## 4. 预构建库包：选择

### 4.1 陈述

索引一侧，每个版本一行，由 CI 写入：

```lua
["1.76.0"] = {
    url = ..., sha256 = ...,
    mcpp_prebuilt = "xim:grpc@1.76.0",
},
```

使用一侧：

```toml
[dependencies]
grpc = { version = "1.76.0", try-prebuilt = true }
```

`try-prebuilt` 与 `default-features`、`host-module` 同为依赖表的键，依 SPEC-004 用 kebab-case。值为布尔；缺省为 `false`，行为与现状相同。

### 4.2 过程

1. 依赖解析以源码描述进行，与 `try-prebuilt` 无关；锁文件的内容相同。
2. 目标侧解析完成后，工具链、标准库与各包的 feature 集合均已确定。对带 `try-prebuilt` 且条目有 `mcpp_prebuilt` 的包，安装所引用的
   xim 包，读取其中的 `mcpp.toml`。
3. 按 4.3 核对。通过时以包的接口与产物代替该包的编译单元；否则从源码构建。

结论在一次规划内只作一次，进入构建指纹。xim 包留在存储中，不匹配时也不重复下载。离线且包未安装时按不匹配处理。

### 4.3 核对

| 顺序 | 条件 | 不满足时的说明（示例） |
|---|---|---|
| 1 | 包内有 `[distribution]`，来源的包名、版本、修订与校验值等于所解析的源码条目 | `the prebuilt was made from another source` |
| 2 | 存在目标平台的腿 | `the prebuilt has no aarch64-linux-gnu` |
| 3 | 该腿的 ABI 范围接受本次工具链（第 5.3 节） | `needs libstdc++ 16, this build has 15` |
| 4 | 请求的 feature 是包所启用的子集 | `the prebuilt has no feature 'xds'` |
| 5 | 本次构建没有对该包另加影响 ABI 的宏或标志 | `this build defines GRPC_X for it` |

说明只有一行，不是警告：

```
grpc 1.76.0: built from source, the prebuilt has no feature 'xds'
```

包多启用的 feature 随之生效，它们带来的依赖加入图中。第 4 条因此在规划的 feature 阶段核对，此后不再改变图。

核对针对**实际选中的产物**。M7 所述的检查同时改为如此，对以 `path`、`git` 或索引直接取得的库包一样适用。

### 4.4 与其他机制的关系

- `patches`、`linkage = "shared"`、`defines` 与 `path`、`git` 来源的依赖：按 4.3 第 5 条或缺少条目处理，从源码构建。
- 构建缓存：命中源码构建的缓存时，仍按 `try-prebuilt` 的结论执行，结果不依赖缓存的内容。
- `mcpp why`、`mcpp metadata` 与构建记录写出每个包采用的形式及原因。

## 5. 预构建库包：制作

### 5.1 命令

```bash
mcpp pack --from grpc@1.76.0 --toolchain gcc@15 --toolchain llvm@22 --pkg-format tar
mcpp emit xpkg --package <包>… --url <地址>
```

- `--from <包>@<版本>` 打包索引中的一个包。引擎在临时工程中解析它，以该包的库目标为打包对象；`--features` 选择 feature。
- `--toolchain` 可以重复。腿为目标与工具链的组合。两个工具链得出相同的 ABI（同一标准库）时拒绝，并建议保留标准库版本较低的一个。
- 目标文件一律以 `-fPIC` 编译（PE 除外），不含 LTO 中间代码（现有规则）。
- 库目标可以同时写出静态与共享两种形式，由 `--linkage static,shared` 选择；缺省为静态。

### 5.2 布局

只有一种 ABI 时布局不变。同一平台有多种时，在平台目录下增加一层：

```
mcpp.toml  mcpp-package.json
include/  interface/                      各腿共用；内容不一致时拒绝打包
lib/<三元组>/libstdcxx/   libx.a  cps/  pkgconfig/
lib/<三元组>/libstdcxx/shared/   libx.so
lib/<三元组>/libcxx/      libx.a  cps/  pkgconfig/
share/licenses/<包>/
```

共享形式另置一层：PE 的导入库与静态库同名，ELF 的链接器在同一目录中优先取用共享库。

选择条件写入包内清单，沿用现有语法：

```toml
[target.'cfg(all(arch = "x86_64", os = "linux", env = "gnu", c++-abi = "libc++"))'.runtime]
link_library_dirs = ["lib/x86_64-linux-gnu/libcxx"]
libraries         = ["x"]
```

向环境登记的 `.cps` 与 `.pc` 取该平台缺省标准库的一份（Linux 为 libstdc++）；其他 ABI 由构建系统按目录指明。现状是同一平台有两条腿时不登记。

### 5.3 ABI 的陈述

`[[runtime.artifacts]]` 的 `abi` 保持现有的精确标签，供早先的 mcpp 使用。`[distribution]` 记录其余事实：

```toml
[distribution]
source        = "grpc@1.76.0"
source_sha256 = "…"
features      = ["ssl"]
built_with    = ["gcc 15.1.0, libstdc++ 15", "clang 22.1.8, libc++ 22"]
accepts       = ["libstdc++ >=15, c++ >=17", "libc++ >=22, c++ >=17"]
```

各数组按腿的次序对应。范围由规则推导：

| 维度 | 规则 |
|---|---|
| 平台（架构、系统、C 库） | 相等 |
| C 接口 | 只约束平台 |
| C++ 标准库 | 实现相等，版本不低于构建所用 |
| C++ 标准级别 | 不低于接口所需 |
| Windows CRT | `/MD` 与 `/MT` 相等；调试 CRT 不提供，从源码构建 |
| MSVC 工具集 | 不低于构建所用 |
| 编译器 | 不约束，记录于 `built_with` |

下限取构建所用的版本。M1 中新版构建、旧版使用也正常，但较大的库可能引用新版才有的符号，因此不据此放宽；CI 以受支持的最低版本构建。

### 5.4 验证与发布

1. mcpp-index 的 CI 从源码描述构建各腿。
2. 每条腿由范围的下限与最新的工具链各消费一次：构建并运行该包的测试工程。
3. 通过后由 `mcpp emit xpkg` 生成 xim 描述，提交到 xim-pkgindex。
4. xim 描述可用后，由 CI 在 mcpp-index 加入 `mcpp_prebuilt`。

首批为 grpc 与 opencv，即编译耗时最长的包。只有头文件的包与编译耗时很短的包不提供。上游发布的二进制（ONNX Runtime、CUDA）保持现有写法，
`mcpp_prebuilt` 只指向 `mcpp pack` 写出的包。

### 5.5 xim-pkgindex

- 新增公共模块 `xim.pkgindex.library`，承担库包共同的过程：放置归档、检查文件、改写并登记 `.cps` 与 `.pc`。它以现有的 `payload` 与
  `sysroot` 实现。`emit xpkg` 写出的描述只含数据与两次调用，代替现在约 60 行重复的脚本。
- 静态库的描述以 `deps` 写出依赖所对应的二进制包，使其他构建系统得到完整的闭包。
- 名称取库的名字。已被占用时（`sqlite`、`zlib` 已有上游构建的条目）加后缀 `-dev`，与现有的 `llvm-dev` 一致；已发布的条目不变。

## 6. openkal 的库包

### 6.1 模型

镜像只调用 openkal 接口，加载器在每个系统上实现它，因此每种架构一份产物即可用于各系统。

| 形式 | 份数 | 使用者 | 接口 |
|---|---|---|---|
| 本机库 | 平台 × 标准库 | 该平台的程序 | C 与 C++ |
| openkal `.a` | 每种架构一份 | openkal 目标的程序 | C 与 C++ |
| openkal `.okso` | 每种架构一份 | openkal 目标的程序，以及各系统的本机程序 | C；C++ 按第 7 节还原 |

限制：镜像不能使用系统专有的库（图形、GPU、系统框架）；加载需要把代码映射为可执行，受系统的代码签名策略约束。库是否提供这一形式由作者决定。

### 6.2 引擎的修复

| 编号 | 问题 | 修复 |
|---|---|---|
| K1 | M14 | `[platform.link] driver = "lld"` 的链接命令加入依赖的链接意图（`src/build/flags.cppm`） |
| K2 | M15 | 由平台供给的包不写入库包的 `[dependencies]`，改由 `[distribution]` 记录所用平台的版本范围 |
| K3 | M16 | 先剥离，后封装；库与程序共用一条路径 |
| K4 | M17 | 链接 `.okso` 时由目标文件生成导出表，与 MSVC 上生成 `.def` 相同；只导出库自己的符号，运行时的符号不导出 |
| K5 | M18 | 封装的 `{needed}` 包含依赖包携带的 `.okso` |
| K6 | M19 | openkal 目标忽略 ELF 形式的 `soname` 并给出诊断，产物名由平台的 `shared` 决定 |

### 6.3 大小

运行时改为按需取用（M23）。初始化必须随之可靠：openkal-musl 与 openkal-llvm-runtime 使其初始化单元被运行时的入口符号引用，凡使用运行时者必带入
初始化。此项先在 openkal-musl 中确认 M24 的原因，再改变平台的链接方式；M24 的样例作为测试保留。

### 6.4 类型宽度

镜像为 LP64，Windows 为 LLP64，openkal-bind 现在拒绝 `long`、`wchar_t` 等类型。改为为本机程序生成一份按镜像宽度书写的头文件：
`long` 写作 `int64_t`，`unsigned long` 写作 `uint64_t`，`wchar_t` 写作 32 位整数，结构体字段同样处理。宽度不符的指针在编译时报错。
`long double` 与宽度依赖实现的位域仍然拒绝。

### 6.5 其他构建系统

包附带生成的绑定源码与 `okrun` 的库接口。CMake 等构建系统编译绑定源码即可调用镜像；`.cps` 描述该组件及其源码。xim 描述的 `deps` 含 `xim:okrun`。

## 7. C++ 接口的还原

### 7.1 三层

| 层 | 内容 | 编译者 |
|---|---|---|
| 镜像侧 | 每个函数一个 `extern "C"` 函数：转换参数与返回值，捕获异常 | 库作者，进入 `.okso` |
| 边界 | C 头文件，定宽类型，句柄与「指针加长度」 | — |
| 使用侧 | `.cppm`：同名的模块、命名空间、类与函数，调用边界并重新抛出异常 | 使用方，以自己的编译器与标准库 |

三层均由 openkal-bind 从库的公开接口生成；公开接口即 `mcpp pack` 已计算的接口闭包（SPEC-008）。模块名与源码版本一致，使用方更换形式时不改代码。

### 7.2 支持的声明

| 支持 | 处理 |
|---|---|
| 自由函数，类的构造、析构、成员函数、静态成员函数，重载 | 对象为句柄，独占所有权，可移动 |
| 整数、浮点、枚举、只含此类字段的结构体 | 按值，定宽 |
| `std::string`、`std::string_view`、`std::span`、`std::vector<T>`、`std::optional<T>` | 复制；镜像分配的内存由镜像释放 |
| 异常 | 标准异常类型与消息；其他派生自 `std::exception` 的还原为一个统一类型并保留消息 |
| `std::function` 参数 | 回调，受 openkal-bind 现有的回调规则约束 |

| 拒绝 | 原因 |
|---|---|
| 未实例化的模板 | 没有可以导出的实体 |
| 由使用方继承的类 | 虚表属于实现的编译器 |
| 公开的数据成员（除 7.2 所列的结构体） | 布局属于实现的标准库 |
| 返回内部引用或指针 | 生存期无法表达 |

拒绝在构建时逐条给出声明的位置与原因。作者可以用列表选择要导出的声明。

### 7.3 与 AMC 的关系

mcpp-plugins#82 的 AMC 从接口生成契约，并投影到 Rust、Zig、Lua 与 TypeScript。它以 C 头文件为输入时，与本节以同一条边界衔接，两者互不依赖。
AMC 尚无本节所需的三项：类型为字符串或容器的返回值、异常的捕获、使用侧的类；意见已在该拉取请求中给出。

## 8. xlings

### 8.1 终端输出

- 普通输出以 SubOS 或项目的名称指明位置，不写配置文件。文件只出现在警告、错误与给程序读取的输出中。

  ```
      active      2026.12.22.3   in subos default
      installed   2026.12.24.1  2026.12.22.3  2026.12.22.1  … 59 more
      subos       default  dev-hello  eco-0927  … 9 more

      3 packages installed in subos default in 17 s
  ```

- `used by` 改为 `subos`，当前的一个居首并突出；`--all` 时附各自所用的版本。单独的 `declared in` 一行取消。
- 总进度占一行：图形与数字同在一行。现有的图形高两行，填满后呈现为两条进度条。
- 百分比只计需要下载的字节。现状在字节总数未知时按包计数，一个包已缓存即显示 20%。

机器接口（NDJSON）的字段不变。

### 8.2 锁与清理

- **#801**：取得状态锁之前，按计划把归档下载到缓存，每个归档受下载器现有的锁保护；取锁后重新解析并使用已下载的归档。
  `Home::create` 等待锁时遵守本次调用的 `XLINGS_LOCK_TIMEOUT`。
- **#802**：更新时换下的 `xlings.exe.xlings.old` 在 home 的每个 bin 目录中清理，不只在入口所在的目录。

## 9. mcpp 的同期修复

| issue | 处理 |
|---|---|
| #1129 | 成员的联合规划失败而改为逐个规划时，给出一条警告与原因；成环时写出环的路径并标明 dev 依赖。环之外的成员仍共享一份计划 |
| #1131 | 按该 issue 中的分析：项目存储中的模块包不进入共享缓存，模块包的缓存键改变一次；`module` 之后须为标识符、`;` 或单个 `:` 才是声明；Windows 的扫描命令改用响应文件；`-include`、`-l` 用于 cl.exe 与 link.exe 时指明受支持的写法；声明的 `c11`、`c17` 映射为 `/std:`，先以索引的 MSVC 任务测量 |
| #1132 | 配置目录记录正在进行的构建与所在的启动标识；发现另一次启动的记录时，不把该目录的产物当作最新；构建缓存取用前核对文件大小 |
| #1133 | `self_command()` 写作 `<加载器> --argv0=mcpp -- <镜像>`；安装检查以 xlings 安装的 mcpp 为 openkal 目标打包 |
| #1134 | 由 feature 带来的依赖边记录该 feature，只在它启用的一侧（目标或构建程序）计入请求（`aggregatedRequest`） |
| #1135 | 索引描述的 `mcpp` 表接受 `xlings` 与 `feature-xlings`，含义与 `mcpp.toml` 相同，含各平台的写法 |
| 全新安装验证 | 每日的检查同样先询问索引是否已提供最新版本；尚未提供时不运行，也不记录结果。现状会在发布与索引更新之间运行并记录失败，从而停止之后的自动验证 |
| M6 | 层条件下的 `[build] ldflags` 进入链接命令 |

## 10. 实施

### 10.1 工作包

| 编号 | 仓库 | 内容 | 依赖 |
|---|---|---|---|
| WP-1 | mcpp | 第 9 节 | — |
| WP-2 | mcpp | 第 5 节：`--from`、重复的 `--toolchain`、布局、`[distribution]`、范围比较、`-fPIC`、`emit xpkg` | — |
| WP-3 | mcpp | 第 4 节：`mcpp_prebuilt`、`try-prebuilt`、核对与报告 | WP-2 |
| WP-4 | mcpp | 第 6.2 节：K1 至 K6 | — |
| WP-5 | openkal-musl、openkal-llvm-runtime、openkal-platform | 第 6.3 节 | — |
| WP-6 | openkal-image | 第 6.4、6.5、7 节：openkal-bind | WP-4 |
| WP-7 | xlings | 第 8 节 | — |
| WP-8 | xim-pkgindex | `library` 模块；首批库包 | WP-2 |
| WP-9 | mcpp-index | 制作与验证的流程、`mcpp_prebuilt` 的检查、首批引用 | mcpp 发布，WP-8 |

### 10.2 顺序

1. WP-1、WP-2、WP-4、WP-5、WP-7 相互独立，先行。
2. WP-3 与 WP-6 随后。WP-6 以候选构建验证。
3. openkal 各包先于 mcpp 发布；xlings 与 mcpp 依现有的发布流程。
4. mcpp 进入索引后，WP-8 与 WP-9 制作首批包。

### 10.3 规范与文档

SPEC-004（`try-prebuilt`、索引描述的 `xlings`）、SPEC-014（多 ABI 的布局、`[distribution]`、`--from`）、docs/05、docs/11、docs/12、docs/14、docs/24，
中英文一致；openkal-image `docs/bind.md`；xlings `terminal-output.md` 与 `upgrade-and-compatibility.md`；xim-pkgindex 与 mcpp-index 的编写说明；
各仓库的 CHANGELOG。

## 11. 验证项

| 编号 | 判据 | 位置 |
|---|---|---|
| V1 | 工程含 `try-prebuilt = true`：匹配时不编译该包的实现；锁文件与不含时逐字节相同 | mcpp e2e，三个系统 |
| V2 | 4.3 的每一条不满足时从源码构建，并给出对应的一行说明 | mcpp e2e |
| V3 | 一个包含两种标准库：GCC 与 clang 各自链接对应的一份；条件被改错时拒绝 | mcpp e2e |
| V4 | 早先的 mcpp（索引的 `min_mcpp` 与上一发布）使用含新事实的包与索引，行为不变 | mcpp CI |
| V5 | M1、M2 的样例在 macOS（libc++）与 Windows（MSVC、clang-cl）上测量，据此确定 5.3 的规则 | mcpp CI |
| V6 | grpc、opencv 的包由范围两端的工具链消费 | mcpp-index CI |
| V7 | openkal 目标的程序链接 `.a` 与 `.okso` 库包，构建并运行 | mcpp e2e，三个系统 |
| V8 | 同一个 `sqlite` 与 `zlib` 的 `.okso`，由 Linux、Windows、macOS 的本机程序调用 | openkal-image CI |
| V9 | 一个真实的 C++ 库不手写绑定，构建一次 `.okso`，三个系统的本机程序以 `import` 使用，异常可以捕获 | openkal-image CI |
| V10 | 7.2 所拒绝的每一种声明都给出位置与原因 | openkal-image 测试 |
| V11 | M24 的样例按需取用运行时后正常；M21 样例的大小不超过 64 KB | openkal-platform CI |
| V12 | Windows 主机安装 Linux 目标的库包时，xlings 的载荷检查不拒绝 | xim-pkgindex CI |
| V13 | 两个不相关的安装中，一个的来源不响应时另一个先完成 | xlings e2e |
| V14 | CMake 工程以 `.cps` 使用预构建包，含依赖的闭包 | mcpp e2e |
| V15 | 第 9 节每个 issue 的复现工程作为测试 | mcpp |

## 12. 兼容

| 对象 | 影响 |
|---|---|
| 早先的 mcpp 读取索引 | 忽略 `mcpp_prebuilt`（M10） |
| 早先的 mcpp 读取含 `try-prebuilt` 的工程 | 警告并从源码构建（M11） |
| 早先的 mcpp 使用新的库包 | 以 `abi` 的精确标签检查；`[distribution]` 被忽略（M26）。多 ABI 的包按 M5 选择，但受 M7 影响，故索引只经 `mcpp_prebuilt` 引用它们 |
| 使用 `xlings` 键的索引描述 | 早先的 mcpp 忽略该键，此类包的 `build.mcpp` 在缺少工具时指明所需的版本 |
| 模块包的构建缓存 | 键改变一次，旧条目不再读取 |
| xlings 的机器接口 | 不变 |

## 13. 不采用的方案

| 方案 | 原因 |
|---|---|
| 在 mcpp-index 中写出 ABI 与变体的列表 | 与包内的事实重复，需人工维护 |
| 扩展 xpkg，使一个版本有多个变体 | 选择可在包内完成；单包携带多种 ABI 即可 |
| 以带后缀的版本号表示变体，由 `extensions.mcpp` 选择 | `extensions` 限 4 KiB；版本列表变得难以阅读 |
| 不匹配时报错 | 跨平台工程会因一个平台缺包而失败 |
| 忽略预构建包没有的 feature 并警告 | 使用方会得到缺少功能的库 |
| C++ 对象直接跨镜像边界 | 标准库的布局、分配器与异常属于各自一侧 |
| 本次实现多个镜像共享的运行时 | openkal SPEC 12.2 已允许镜像导入其他镜像的名称，格式无需改变；但运行时的版本兼容需要实际的多镜像程序检验。留待单独设计 |

## 14. 待定事项

| 编号 | 事项 | 建议 |
|---|---|---|
| O1 | 首批真实 C++ 库的选择（V9） | 公开接口落在 7.2 之内的中小型库，实施前从索引中筛选 |
| O2 | 预构建包默认是否携带共享形式 | 否；作为运行环境使用的库另行加入 |
| O3 | 调试符号 | `--debug-symbols` 分离，不发布；有需求时单独成包 |
