# 04 —— mcpp.toml 工程文件指南

**读者：**编写或阅读一份 manifest 的作者。

**本章回答的那一个问题：**一份 `mcpp.toml` 可以逐字段写下什么。

**不在这里：**本文件里的这些表分属四个主题，但都不归本章拥有——依赖属于
[05](05-dependencies.md)，feature 属于
[06](06-features-and-capabilities.md)，对目标的条件化属于
[22](22-target-side.md)，工程的环境属于
[23](23-the-project-environment.md)。每个主题都在它对应的表所在处点名。

`mcpp.toml` 是 mcpp 构建工具的工程配置文件，类似于 Cargo 的 `Cargo.toml` 或
Node 的 `package.json`。把它放在工程根目录；`mcpp build` 会自动发现并读取它。

该文件是 TOML。内联表可以跨多行书写、包含注释，并在最后一对之后带一个逗号，
这与 TOML 1.1 的规定一致(mcpp 2026.11.17.1+)；每一对 `key = value` 仍写在一行之内(#928)。mcpp
读取的每个 TOML 文件(`mcpp.lock`、`config.toml`、模板元数据)都遵循同一规则。

```toml
[dependencies]
widget = {
    version  = "2.0.0",
    features = ["gui"],   # 表内的注释
}
```

## 1. 最小化示例

mcpp 按**约定优于配置**设计——大多数字段都有合理的默认值，因此最简单的
`mcpp.toml` 只需要几行：

### 1.1 可执行程序（最简）

```toml
[package]
name    = "hello"
version = "0.1.0"
```

mcpp 自动推断：
- 源文件：`src/**/*.{cppm,cpp,cc,c,S,s,asm}`
- 入口点：`src/main.cpp` → 产出 `hello` 二进制
- 标准：C++23
- 模块：扫描 `export module ...` 声明并自动构建依赖图

### 1.2 库项目（最简）

```toml
[package]
name    = "mylib"
version = "0.1.0"

[targets.mylib]
kind = "lib"
```

库根约定：主模块接口默认是 `src/mylib.cppm`（包名的最后一段）。

## 2. 完整字段参考

### 2.1 `[package]` —— 包元数据

```toml
[package]
name        = "myapp"              # Package name (required)
version     = "0.1.0"              # Semantic version (required)
standard    = "c++23"              # 包的 C++ 标准（默认 c++23）
description = "My awesome app"     # Description (optional)
license     = "MIT"                # License (optional)
license_files = ["LICENSE", "ThirdPartyNotices.txt"]   # 许可证与声明文件（可选）
agent_skill_doc = "docs/skill.md"  # 写给 agent 的用法（可选；缺省为 README.md 的前 100 行）
authors     = ["Alice", "Bob"]     # Author list (optional)
repo        = "https://github.com/user/myapp"  # Repository URL (optional)
```

`standard` 陈述包的 C++ 语言标准。推荐取值：

- `c++23`：默认值，与当前以模块为基础的默认模板相配。
- `c++20`：能够构建模块的最低档位。当外部约束（较旧的内部规定、只支持到
  C++20 的第三方 API）迫使档位下降时使用它。`import std;` 在这一档同样
  可用：它本是 C++23 的**库**特性，但 GCC（≥ 15）、Clang + libc++（≥ 17）
  与 MSVC STL（VS 2022 17.8 起）在 C++20 模式下都同样提供 `std` 模块。
  注意 C++23 的库设施（`std::print`、`std::expected` 等）在这一档不可用，
  `mcpp new` 生成的代码也不例外。
- `c++26`：用于 C++26 的语言特性。
- `c++11` / `c++14` / `c++17` *（2026.12.22.3+）*：用于早于模块的源码。包中不使用模块的单元按该档位
  编译，使用模块的单元按图的档位编译。
- `c++2a` / `c++2c`：兼容别名，解析后归一化为 `c++20` / `c++26`。
- `gnu++NN`：各档位的 GNU 方言；这个选择会进入指纹与 std BMI 的缓存键。
- `c++latest`：解析为所用工具链支持的最新标准档位。适合本地实验，但不
  推荐用在要求可复现的发布包上。
- `c++fly`：`c++latest` **加上所用工具链能启用的每一项实验性标准特性**
  （语言特性加标准库）。在 GCC ≥ 16 上会打开 C++26 反射（`-freflection`）
  与 contracts；在 Clang/libc++ 上会加上 `-fexperimental-library`；工具链
  不支持的开关会被跳过并打印一份摘要。它刻意依赖具体工具链——这是最
  前沿的试验场模式，绝不用于已发布的包。

三条值得了解的性质：

- **一张模块图只有一个标准。** 每个提供或导入模块（包括 `import std`）的单元都按根包的 `standard`
  编译，依赖的单元也不例外：BMI 在不同档位之间不兼容（GCC 会报 `language dialect differs` 拒绝它），
  所以一张图无法同时容纳两个档位。根包陈述的档位低于 `c++20` 时，这些单元按默认的 `c++23` 编译。
- **包自己的单元按它陈述的标准编译** *（2026.12.22.3+）*。既不提供也不导入模块的单元不读 BMI，按它所属
  的包的 `standard` 编译，与根包的档位无关。没有陈述的包跟随根包。这个陈述既不到达包的使用者，也不到达
  它的依赖。
- **档位之间从不共享缓存。** 标准是指纹、`import std` BMI 身份与依赖
  构建缓存键的一部分，所以在 `c++20` 与 `c++23` 之间切换，会让每个档位
  拿到自己独立的 target 目录与自己独立的 std BMI，而不是一次损坏的命中。

```toml
[package]
name     = "legacy"
version  = "1.4.0"
standard = "c++17"       # 它的 .cpp 文件所面向的档位
```

这样的陈述属于源码在更高档位下无法编译、或含义不同的包：自 C++20 起，编译器可以把 `a == b` 读作
`b == a`，在此之前写成的 `operator==` 可能因此调用自身。若一个库的**头文件**在不同档位下声明不同的内容
（以 `#if __cplusplus >= ...` 包围成员或签名），它不应陈述标准，否则它的目标文件会与使用者的目标文件在
没有诊断的情况下互不一致。

`mcpp why flags <单元>` 输出一个单元编译时的标准、它属于谁以及原因。`cl.exe` 没有 C++11 模式：该档位的
单元按 C++14 编译，并给出一条警告。

若源码在所用工具链未提供 `std` 模块的档位上写了 `import std;`，mcpp 会
在编译之前失败，并同时点出工具链与工程档位两者。

字段值的两种写法都被接受：`standard = "c++26"` 与 `standard = 26`。描述符在 `mcpp` 段写同名的键；其
`language` 键陈述的是模块包的档位，不施加于包自己的单元。

当**某个带模块的依赖陈述的档位高于全图的档位**时，mcpp 会在编译之前说明这一点，
而不是任由构建在那个依赖的源码内部某处失败。见
[workspace §4.2](07-workspace.md)。

`license_files` *（2026.11.17.1+）* 列出包的许可证与声明文件，是相对包根的通配符（方言同 `sources`）。每次 `mcpp pack`
在每种方式下，都把程序依赖图中每个包——工程自身、它的静态库与共享库、它携带其运行时文件的包——的许可证文件放到
`share/licenses/<包>/`，角色为 `metadata`。未写这个键的包取引擎的缺省值：包根下的 `{LICENSE,LICENCE,COPYING,NOTICE}*`，
所以多数包不必写；许可证文件在别处的包写明它们。库目标的打包（自 2026.12.18.1 起）同样把库包自身的文件放到 `share/licenses/<包>/`。两者都找不到文件的包在打包报告中列出，声明的通配符
没有匹配时给出警告。描述符在 `mcpp` 段写同名的键。

`agent_skill_doc` *（2026.12.6.1+）* 陈述 `mcpp info <包> --agent-skill-doc` 输出的文件：包的作者写给 agent 的用法——
导入哪个模块、最小的程序、有哪些特性。路径的形式输出全文；`{ path = "README.md", lines = 150 }` 输出前 `lines` 行；
不写时输出包根的 `README.md` 的前 100 行。读者以 `--lines <n|all>` 覆盖行数。路径相对包根且留在包内；前言（`---`
之间的 `name`、`description`）不输出。`mcpp publish` 拒绝包中没有或 HEAD 未跟踪的陈述文件
（`agent-skill-doc-unpublished`），超过 300 行时给出警告。描述符在 `mcpp` 段写同名的键，路径相对载荷的根。

`[package.metadata.<名字>]`（mcpp 2026.9.16.1+）是一张引擎保留、但不解读
的表。它是这个包对自身的陈述，供它的读取者使用——例如某个框架收集
每个库贡献了什么——并通过 `mcpp::graph_file()` 到达根包的构建程序
（[30 —— build.mcpp](30-build-mcpp.md)）。表中的路径由那个读取者相对包的
manifest 目录解析。`[package]` 中 mcpp 不读取的任何其它键都会被报告，与
`[build]` 中的处理一致：一条警告，在 `--strict` 下则是错误
（2026.9.16.1+）。

任何目标都可能用到的内容写在这里。只有某个目标使用的内容写给那个目标（2026.12.26.1+），选择器与其他
条件段相同；它取代同名的通用表：

```toml
[package.metadata.demo]                                       # every target
resources = "res"

[target.'cfg(os = "openkal")'.package.metadata.interface]     # ok images alone
headers = ["sqlite3.h"]
```

索引的描述符把二者写作 `metadata`，分别在 `mcpp` 表中与某个平台的块中（[11 —— 发布一个库](11-publishing-a-library.md)）。

`mcpp = ">=<release>"`（mcpp 2026.9.28.3+）写明包支持的最旧 mcpp 版本。它是下限而不是固定：
项目安装哪个版本仍由它的 `xlings.toml` 决定。只接受 `>=` 写法，因为裸版本号在 mcpp 其他地方都
表示"恰好这一版"；裸版本号和不是版本号的值都会被拒绝，并给出应写的形式。低于下限的引擎在
做任何其他工作之前停止，写出包名、下限、自身版本以及安装新版本的命令。`[workspace.package]
mcpp` 为所有成员统一声明一次。早于 2026.9.28.3 的引擎以警告忽略这个键。

```toml
[package]
name = "myplugin"
mcpp = ">=2026.9.28.3"
```

#### 方言标志与 `import std` BMI

有些标志会改变标准库头文件的声明内容，所以预编译的 `import std` BMI 也
必须用它们一起构建。这正是 `[build] dialect_cxxflags` 的用途：它会应用
于 std BMI 的预构建、模块扫描，**以及**图中的每一个翻译单元，包括依赖。

```toml
[build]
dialect_cxxflags = ["-fno-exceptions"]
```

当 mcpp 在 `cxxflags` 中发现某些标志时（`-freflection`、`-fchar8_t`、
`-D_GLIBCXX_USE_CXX11_ABI=…`），会自动把它们提升进那个通道——一张混用
了这些标志的图本来就是病态的，所以没有哪个依赖能对它们持不同意见。

`-fno-exceptions` 与 `-fno-rtti` **不会**被提升，因为依赖可以合理地持
不同意见：它们移除了依赖可能要用到的语言设施，而消费者无权替依赖做这个
选择。若留在 `cxxflags` 里，它们会到达每一个 TU 却到不了预构建，导致
构建无法成功——mcpp 会在编译之前拒绝，并点名这个键：

```
error: `-fno-exceptions` changes the language dialect, but the `import std` BMI is
       precompiled without it, so every importing translation unit will fail with
       "language dialect differs".
       Declare it as a dialect flag instead:

         [build]
         dialect_cxxflags = ["-fno-exceptions"]
```

这项检查读取的是**生效**标志，所以同一个标志写在
`[profile.<name>] cxxflags` 或某个 `[target.…]` 块里也会触发。当图里
没有任何单元 import `std` 时不会触发，此时该标志只是一个正常生效的按
单元选项。

`dialect_cxxflags` 也接受条件形式 `[target.<selector>.build] dialect_cxxflags`
*(mcpp 2026.9.28.1+)*，用来表达一个只在部分目标上存在的方言开关：

```toml
[build]
dialect_cxxflags = ["-fno-exceptions"]

[target.windows.build]
dialect_cxxflags = ["-D_HAS_EXCEPTIONS=0"]
```

与普通的构建输入不同，`dialect_cxxflags` 是图级联的（SPEC-004 §9 第 10 条），
所以只有这次构建的根贡献它：命令直接构建的那个包，或 `-p` 选中的成员。条目
按这个顺序追加——`[workspace.build]`、根自己的 `[build]`、每个命中的
`[workspace.target.<selector>.build]` 行、再到每个命中的
`[target.<selector>.build]`（按选择器的具体程度：三元组在操作系统之后，操作系统在族之后；
SPEC-004 §3.1.1）——解出的列表到达 std BMI 的预构建、
模块扫描与每一个翻译单元，对根和对每个依赖一视同仁。依赖包自己声明的
`dialect_cxxflags`，无论是否带条件，都不到达任何命令：一个包为自己将来作为
根的构建合法地声明它，这也是它不被诊断的原因。

### 2.2 `[targets.<name>]` —— 构建目标

```toml
# Executable (default; inferred automatically when src/main.cpp exists)
[targets.myapp]
kind = "bin"
main = "src/main.cpp"       # Optional, defaults to src/main.cpp

# Static library
[targets.mylib]
kind = "lib"

# Shared library
[targets.mylib]
kind = "shared"
soname = "libmylib.so.1"  # Optional: Linux/ELF ABI name; an alias of the same name is generated at runtime
```

`soname` 是共享库的 ABI 名，相当于 Autotools/CMake 里的
`SOVERSION`/`SONAME`。在 Linux 上，mcpp 会向链接器传入
`-Wl,-soname,<name>`，并在输出目录生成一个 `<name> -> lib<target>.so`
的别名，使下游程序能通过 `DT_NEEDED` 或 `dlopen()`，按其标准 ABI 名加载
这个库。这个字段只对 `kind = "shared"` 生效，取值必须是一个文件名
（不含路径）。一个未声明 `soname` 的 ELF 共享库，会把自己的输出文件名
记为自己的 SONAME（2026.9.14.2+）——这正是它的消费者已经记录在
`DT_NEEDED` 里的那个名字；bionic 从 API level 23 起要求必须有这个名字。

共享库目标在全部三种二进制格式上都能工作。ELF 得到一个带 `soname` 和
`$ORIGIN` 搜索路径的 `.so`；Mach-O 得到一个 install name 为
`@rpath/<file>` 的 `.dylib`，因此即使被移动位置也仍然有效；PE 同时得到
loader 打开的 `.dll` 与链接器消费的导入库，导出列表从对象文件按 MSVC
ABI 生成（不带 `__declspec(dllexport)` 或 `.def` 时什么都不导出）。见
`tests/e2e/08`、`257` 与 `259`。

同时有 `shared` target 与 `bin` target 的包，每个可执行文件都以本包自己的对象链接，
作为独立的程序：可执行文件不加载本包自己的共享库。加载某个包的共享库的程序属于另一个包，
例如同一工作空间中的另一个成员（[07 —— 工作空间](07-workspace.md)）。

#### `kind = "app"` —— 用户启动的那个东西（mcpp 2026.9.12.3+）

```toml
[targets.myapp]
kind = "app"
main = "src/main.cpp"
```

`app` 在每一行上命名的是同一个事实——用户启动的那个程序——而每一行
为它提供自己的文件形式：

| 行 | `app` 的形式 | 文件 |
|---|---|---|
| ELF、PE、Mach-O 各行，`wasm32-emscripten` | 与 `bin` 相同 | `myapp`、`myapp.exe`、`myapp.js` |
| `*-linux-android` | 与 `shared` 相同 | `libmyapp.so` |

在 `*-linux-android` 上，平台把一个应用当作共享库加载进一个 Java 进程
（`System.loadLibrary("myapp")`，manifest 里的 `android:name`）；这一行上
没有可执行文件形式的应用。在其余每一行上，`app` 的链接方式与 `bin`
完全相同，产出的文件与 `bin` 目标的产物逐字节相同。

`main` 在每一行上都保持同一个含义：它命名定义入口点的翻译单元。当
`app` 是一个可执行文件时，那个入口就是 `main` 本身。在 `*-linux-android`
上，这个文件被编译为共享库的一个翻译单元，平台自己的入口
（`ANativeActivity_onCreate`，或它声明的 JNI 导出）是平台自己的契约，
不是 mcpp 分配的名字。映像在某一行上没有程序起点时，该行陈述 `main = false`（见下）。`exports`（见上）对 `app` 目标的适用方式与对
`shared` 目标完全相同，`windows_subsystem` / `windows_entry`（见下）
接受 `app` 的方式也与接受 `bin` 完全相同。

在其形式为共享库的那一行上，`mcpp run` 一个 `app` 目标，若不带
`--pkg-format` 会拒绝执行，并点名这个旗标与所解析出的图提供的那些格式。
`mcpp pack --pkg-format apk` 会把这个库放到闭包已经放置共享对象的位置。见
[10 —— 打包与发布](10-pack-and-release.md)中的 `mcpp run --pkg-format`。

早于 2026.9.12.3 的引擎不认识这个取值，会拒绝并点名它认识的三种：

```
targets.myapp.kind must be 'bin', 'lib' or 'shared'; got 'app'
```

#### `kind = "entry"` 与 `main = { from }` —— 由其他包提供的程序起点（mcpp 2026.10.26.2+）

提供程序 `main` 的框架把该翻译单元声明为**入口目标**，程序以它代替自己的文件：

```toml
# 框架（提供方）
[targets.player]
kind = "entry"
main = "src/entry/player.cpp"

[target.'cfg(env = "android")'.targets.player]
main = "src/entry/player_android.cpp"   # Android 上的起点是另一个文件

# 应用（使用方）
[dependencies]
openmui = "0.1"

[targets.notes]
kind = "app"
main = { from = "openmui/player" }     # "<依赖>/<入口>"
```

- `<依赖>` 是本清单依赖表中的键（测试另读 `[dev-dependencies]`），或本包自身的名字；
  `<入口>` 是该包的 `kind = "entry"` 目标。
- 入口翻译单元在提供方的上下文中编译：提供方的头文件目录、模块接口、标志，以及入口目标
  自身的 `cflags`、`cxxflags`、`defines`；链入选择它的每个程序，不进入其他映像（包括
  它自己的包）。目标在任一行上命名为 `main` 的文件都不作为普通源文件链入映像。
- 两者之间的契约只经符号与运行时数据。由程序定义的回调，提供方以 `extern "C++"` 或
  `extern "C"` 声明：附着于命名模块的声明不能在模块之外定义。
- 入口目标陈述 `main`（文件），可以陈述 `start`、`windows_entry`、`cflags`、`cxxflags`、
  `defines`、`required_features` 与 `test-protocol`。`windows_entry` 由选择它的程序继承，程序陈述不同的值
  被拒绝；`required_features` 必须已开启，否则拒绝并给出开启它们的依赖写法。描述产物的键
  （`soname`、`exports`、`linkage`、程序的 `windows_*` 键）属于程序，在入口目标上被拒绝。
- 使用 `main = { from }` 的程序目标不陈述 `cflags`、`cxxflags`、`defines`：这些标志作用于
  目标自身的入口，而该入口已属于提供方。
- 入口目标不是所在包的产物：只声明入口目标的包仍按源文件推断库或程序目标。

测试程序在 `[test]` 中使用同一写法（§2.17）。

#### `main = false` —— 没有程序起点的映像（mcpp 2026.11.20.1+）

启动者只经映像导出的名字进入它的程序没有程序起点，以 `main = false` 陈述：

```toml
[targets.app]
kind = "app"
main = "platform/linux/main.cpp"      # 桌面各行从这里开始

[target.'cfg(env = "android")'.targets.app]
main = false                          # Java 进程加载 libapp.so

[target.'cfg(os = "emscripten")'.targets.app]
main = false                          # 页面调用模块导出的函数
```

| 行 | `main = false` | 链接 |
|---|---|---|
| `*-linux-android`，`kind = "app"` | 接受 | `libapp.so`，与写文件时相同 |
| `wasm32-emscripten`，`bin` 与 `app` | 接受 | 加 `--no-entry`，即该行的 `link-without-main` |
| 其余各行，以及 Android 上的 `kind = "bin"` | 拒绝，并说明该行由谁进入映像 | — |

- 行表的 `main = false` 替换目标在该行的起点。目标所写的文件仍是其他各行的起点，不作为该行映像的源文件；
  目标的 `cflags`、`cxxflags`、`defines`、`start` 与 `windows_entry` 在该行不适用。
- 同一张表中 `main = false` 与 `start`、`windows_entry`、`cflags`、`cxxflags` 或 `defines` 并存被拒绝，
  `main = true` 也被拒绝。入口目标与 `[test]` 不接受 `main = false`。
- 不写 `main` 仍被拒绝：只有这一陈述表示映像没有起点。
- 宿主调用的名字由程序定义并导出：Android 库的 `JNI_OnLoad`、`Java_*` 函数或 `ANativeActivity_onCreate`，
  Web 模块导出的函数（`EMSCRIPTEN_KEEPALIVE`；`ldflags` 中的 `-sEXPORTED_FUNCTIONS` 与 `-sMODULARIZE`）。
  在一个翻译单元中定义它们的框架，也可以把该单元作为入口目标提供，由 `main = { from }` 选择（见上）。
- `mcpp run` 拒绝这样的程序，并写出 `mcpp build` 产出的文件。构建记录中该产物的条目为
  `"entry": {"main": false}`，且没有 `launch`（[50 —— 机器输出](50-machine-output.md)）。

#### `start` —— 镜像的入口符号（mcpp 2026.10.26.2+）

没有 C 运行时的镜像（独立目标）从启动者跳转的位置开始执行：启动 ROM、加载器或模拟器读取的
ELF 入口。

```toml
[targets.kernel]
kind  = "bin"
main  = "src/start.S"
start = "_start"
```

- `start` 可写在程序目标、入口目标、它们的行表与 `[test]` 中；在由 C 运行时进入的镜像
  （所有 hosted 行）、ok 镜像（`ok_main`）与 Android 上被拒绝，并说明该行由谁进入镜像。
- 程序、它选择的入口与板级包的构建程序（`mcpp:link-start`，见
  [30 —— build.mcpp](30-build-mcpp.md)）可分别陈述它；陈述必须一致，不一致时拒绝并列出
  全部来源。
- 陈述后它优先于链接脚本的 `ENTRY()` 成为镜像入口，且入口符号未定义使链接失败，而不是产生
  一个从地址 0 开始执行的镜像。未陈述时沿用链接脚本的 `ENTRY()` 或链接器默认值。
- 构建在 `Size` 之后报告它：`Entry  kernel  _start  ([targets.kernel] start = "_start")`。

#### `exports` —— 产物发布的符号集合（mcpp 2026.9.6.5+）

```toml
[targets.mydriver]
kind    = "shared"
soname  = "libmydriver.so.1"
exports = "abi/mydriver.exports"     # or inline: exports = ["vk_icd*"]
```

省略 `exports` 会保留 ELF 和 Mach-O 的原生可见性规则。在 MSVC ABI 上，
mcpp 会发现可导出的外部定义；任一输入已经声明导出，或设置了
`windows_auto_export = false` 时不进行这种发现。`exports` 收窄链接器发布的集合。

两类工程需要这种收窄。**带稳定 ABI 的运行时**只发布一份经过审查的
集合，其余一概不发布，让不在集合里的东西保留自由变化的空间。**与同类
插件并存加载的插件**不能相撞：一个 Vulkan ICD 是按名字被找到
`vk_icdGetInstanceProcAddr` 的，若它同时导出自己的内部符号，就会与
loader 以及进程中的其它 ICD 相撞。

这个文件每行列一个符号模式，`#` 起一行注释，`*` 是唯一的通配符。内联
数组说的是同一件事，用于只有两三个入口点、单独开一个文件显得多余的场合。

**不含通配符的条目是精确名（2026.11.27.1+）。** 它表示宿主按这个名字进入镜像（`JNI_OnLoad`、`PyInit_<名>`、
插件宿主的入口），因此镜像必须定义它；模式只收窄集合，可以不匹配任何符号。名字是链接器层面的符号名：
C++ 函数写修饰后的形式，或以 `extern "C"` 定义。ELF 上，链接之后读取共享镜像的动态符号表，镜像未定义的
精确名以弃用项 `unmatched-exact-export` 报告（[docs/51](51-supported-versions.md)），到移除月份后是构建错误；
Mach-O 上 ld64 本身拒绝这种名字。只在部分目标上有定义的名字写在定义它的 `[target.<selector>]` 下。

**要求静态 TLS 块的共享镜像被报告（2026.11.27.1+）。** 以 initial-exec TLS 模型编译的对象使库带上
`DF_STATIC_TLS`。随程序在启动时加载可以运行；以 `dlopen` 加载时，加载器从静态块的剩余部分为它分配线程局部存储，
剩余的大小由目标行陈述（`dlopen-static-tls`，[35](35-platforms.md)；glibc 行为 512 字节，即 glibc 的
`glibc.rtld.optional_static_tls`）。超过它的库连同其大小被报告；精确 `exports` 表明宿主按名字加载它的库被拒绝
（`static-tls-image`）。未陈述界限的行不检查。共享库的代码以 `-ftls-model=global-dynamic` 编译，
这是编译器在 `-fPIC` 下的缺省。

一句陈述，三种渲染：

| 平台 | 渲染为 |
|---|---|
| ELF | 一份 version script，`-Wl,--version-script=` |
| Mach-O | `-Wl,-exported_symbols_list`（前导下划线由引擎补上） |
| PE（MSVC ABI） | 那份 `.def`：被发现的符号中与某个模式匹配的那些 |

**它不改变编译期可见性，这是刻意的。** 这种收窄在全部三种格式上都是
链接期属性，所以一个键只有一种效果。`-fvisibility=hidden` 仍可通过
`[build] cxxflags` 使用，以获取它带来的代码生成收益，它是一个独立的
决定，因为它同时改变这个库自己的翻译单元之间彼此可见的方式。

**符号版本化不是这个键管的事。** `foo@@LIB_1.0` 与 `foo@LIB_0.9` 并存，
是一种只有 ELF 才有、无法中立表达的能力；需要它的包自己写 version
script 并通过 `[build] ldflags` 传入，或者自行计算并发出
`mcpp:link-flag=`（docs/07）。

`soname` 在 `kind = "lib"` 上同样有意义——见下文的
[`dependency_linkage`](#dependency_linkage--静态还是动态由消费者决定)，
在那里，一个库采取的形式变成消费者的决定。

在 MSVC ABI 上，一个 DLL 的导出集合的三种来源按以下次序生效：

1. **源码中的声明。** 任一对象声明了导出（`__declspec(dllexport)`、
   `#pragma comment(linker, "/EXPORT:...")`，或 LLVM bitcode 中的同类声明）时，
   DLL 恰好发布这些符号。与这种声明并存的 `exports` 不起作用，构建以警告说明这一点，
   并指出该对象。
2. **`exports`。** 否则，发布被发现的符号中名字与某个模式匹配的那些。模式匹配的是
   符号在链接器中的名字：32 位 x86 上不带修饰，C++ 符号为 MSVC 修饰名。因此为 C 名字
   写的模式可在三种格式间通用，为 C++ 修饰名写的模式不能。
3. **发现。** 否则，发布全部可导出的定义。

不发布任何符号的 DLL 没有导入库。同一构建中的程序链接这样的 DLL 时，它的 `.def` 步骤
失败并指出该 DLL；没有程序链接的 DLL（例如只含资源的 DLL）照常构建。

#### `windows_auto_export` —— MSVC ABI 上的导出发现（mcpp 2026.10.5.1+）

```toml
[targets.plugin]
kind = "shared"
windows_auto_export = false
```

这个布尔值默认为 `true`。`false` 去掉发现步骤，DLL 发布其源码与 `[build] ldflags`
所声明的符号。它作用于 MSVC ABI 上的 PE 共享库，包括 clang 与 clang-cl，target
作为依赖构建时同样生效；在静态库、可执行文件、ELF、Mach-O 与 MinGW 上不产生任何内容。

规划 MSVC ABI 的 target 时，`windows_auto_export = false` 与 `exports` 同时出现会被
拒绝，因为 `exports` 收窄的是被发现的符号；同一份 manifest 在 ELF 与 Mach-O 上照常构建。

发现直接读取 COFF 对象（包括 `/bigobj` 对象，2026.10.5.2+），并用所选 LLVM 编译器
及其旁边的 `llvm-nm` 读取 LLVM bitcode（FullLTO 与 ThinLTO，单独或与 COFF 对象混用）。
cl.exe 以 `/GL` 编译的对象没有符号表，会被点名报告。

**cl.exe 上的 LTO（2026.10.5.2+）。** `lto = true` 以 `/GL` 编译，发现因此无从读取。
这个键的三种写法在此表现不同，因为只有省略的键由 mcpp 决定：

| 写法 | cl.exe 上 `lto = true` 时的结果 |
|---|---|
| 省略 | 对象被该 DLL 链接的包（它自己的，以及放入它的静态库）以 `/GL-` 编译；DLL 仍以 `/LTCG` 链接；构建报告一次，摘要显示 `+ lto (partial)` |
| `true` | 规划该 target 时被拒绝（`lto-export-discovery`） |
| `false` | 完整的 `/GL` 与 `/LTCG`；源码以 `__declspec(dllexport)` 声明导出 |

写进这类 DLL 所链接的包的 flag 中的 `/GL` 同样被拒绝，与 `lto` 是否开启无关。
MSVC ABI 上的 LLVM LTO 产出 bitcode，发现可以读取，不受影响。

#### `windows_subsystem` 与 `windows_entry` —— Windows GUI 可执行文件（mcpp 2026.9.12.2+）

```toml
[targets.myapp]
kind              = "bin"
main              = "src/main.cpp"
windows_subsystem = "windows"   # "console" (default) | "windows"
windows_entry     = "main"      # "main" (default) | "wmain" | "WinMain" | "wWinMain"
```

一个 PE 可执行文件记录一个 subsystem。`"console"` 附带一个控制台，
`"windows"` 产出一个启动时没有控制台的 GUI 程序。`windows_entry` 命名
的是程序自己定义的函数，不是调用它的启动符号，它独立于 subsystem 之外：
一个控制台程序可以定义 `wmain`，一个 GUI 程序也可以保留可移植的
`int main()`。

这两个键之所以是字段而不是链接旗标，是因为正确的旗标取决于 ABI，而一个
旗标说不出它面向哪个 ABI：

| `windows_subsystem` / `windows_entry` | MSVC ABI（cl、clang-cl、目标为 `*-windows-msvc` 的 clang） | GNU ABI（MinGW gcc、目标为 `*-windows-gnu` 的 clang） |
|---|---|---|
| `"console"` / `"main"` | 无 | 无 |
| `"windows"` / `"main"` | `/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup` | `-mwindows` |
| `"windows"` / `"WinMain"` | `/SUBSYSTEM:WINDOWS /ENTRY:WinMainCRTStartup` | `-mwindows` |
| `"windows"` / `"wWinMain"` | `/SUBSYSTEM:WINDOWS /ENTRY:wWinMainCRTStartup` | `-mwindows -municode` |
| `"console"` / `"wmain"` | `/SUBSYSTEM:CONSOLE /ENTRY:wmainCRTStartup` | `-municode` |

在 MSVC ABI 上，只要两个键中任意一个偏离其默认值，两个旗标就都会被
写出，因为链接器在其中一个缺席时会从另一个推断：单独的 GUI subsystem
会选中 `WinMainCRTStartup`，而一个可移植的 `int main()` 满足不了它；
`/ENTRY:main` 会跳过 CRT 初始化，包括静态构造函数。GNU 风格的驱动程序
以 `-Wl,/SUBSYSTEM:...` 的形式接收 MSVC-ABI 旗标。

这两个键只到达声明它们的目标的链接，不会传播出去。第二个可执行文件、
`mcpp test` 的二进制，以及这个包的消费者，都保持控制台 subsystem——这
正是为什么这些旗标不应放进 `[build] ldflags`：那条通道会到达图中的每
一次链接。在 ELF、Mach-O 与 WebAssembly 上，这两个键不渲染出任何东西，
产物与未写它们时逐字节相同，所以一份跨平台 manifest 不需要 `cfg` 块。
一个库目标若声明这两个键中的任意一个都会被拒绝，拒绝信息点名该目标与
该键。

一个构建程序可以为自己包里的某个可执行文件设置同样的字段，用
`mcpp::windows_subsystem("<target>", "windows")` 与
`mcpp::windows_entry("<target>", "wmain")`（[build.mcpp](30-build-mcpp.md)）。

应用程序包（bundle）、应用程序 manifest 与 DPI 感知不属于这两个键管的
范围；它们属于打包格式与 `[resources]`。

#### 按目标的键（per-target keys）

```toml
[targets.server]
kind     = "bin"
main     = "src/server.cpp"
defines  = ["BUILD_SERVER=1", "PORT=8080"]   # -D macros, applied to this target's entry only
cxxflags = ["-Wno-deprecated-declarations"]  # extra C++ flags for this target's entry (no -std=...)
cflags   = ["-DPURE_C"]                       # extra C flags for this target's entry

[targets.gui]
kind = "bin"
main = "src/gui.cpp"
required_features = ["gui"]                   # only built when feature `gui` is active
```

| 键 | 含义 |
|---|---|
| `defines` | 预处理宏（`name` 或 `name=value`）；在 C 与 C++ 两种入口编译上都脱糖为 `-D<x>`。 |
| `cxxflags` / `cflags` | 这个目标专用的额外编译旗标。**不要**把 `-std=...` 写在这里——用 `[package].standard`。 |
| `build` *(2026.11.9.1+)* | 一个表 `[targets.<name>.build]`，含 `defines`、`cxxflags`、`cflags`：本包中该目标链接的每个翻译单元的参数，即其入口与共享的实现源文件。与包的参数不同处，这些单元编译为该目标自己的变体（`obj/_variant/<name>/`）；其他目标照旧链接包的目标文件。模块接口每包一个，不做变体。 |
| `required_features` | 只有当构建中**每一个**列出的 feature 都被激活时，这个目标才会被产出；否则被静默跳过。它只是一道闸——不会激活 feature（用 `--features` / `[features].default`）。**一个例外，但它不是第二条规则：** 当这个目标作为 host 工具被请求时（`tools = [...]`，§2.14），这个目标就是被**请求**的那一个，于是它的 `required_features` 变成子构建的**输入**。同一个字段、同一个含义——只是解析的方向反过来了。 |
| `windows_subsystem` *（2026.9.12.2+）* | 可执行文件的 PE subsystem：`"console"`（默认）或 `"windows"`，一个启动时没有控制台的 GUI 程序。只到达这个目标的链接，别处不受影响，在非 PE 的目标上不渲染任何东西。见上一节。 |
| `windows_entry` *（2026.9.12.2+）* | 程序定义的入口函数：`"main"`（默认）、`"wmain"`、`"WinMain"` 或 `"wWinMain"`。见上一节。入口目标陈述其翻译单元定义的函数，由选择它的程序继承。 |
| `start` *（2026.10.26.2+）* | 独立目标上镜像的入口符号。见上文 `start`。 |
| `test-guide` *（2026.11.8.1+）* | 入口目标的键：包中的一个文件，即编写以它为起点的测试的指南，由 `mcpp test --guide` 列出（[08](08-testing.md#编写测试)）。在其他目标上被拒绝。 |
| `test-capabilities` *（2026.11.10.1+）* | 入口目标的键：其框架实现的 mcpp 测试规范可选能力，按名称列出（`["check-details", "metrics", "fixtures"]`；[SPEC-017](../specs/test.md) B6）。`mcpp test --guide` 报告它们；客户端只依赖已陈述的能力。在其他目标上被拒绝。 |
| `test-session` *（2026.11.10.1+）* | 入口目标的键：启动其框架测试会话的命令（`["mtest", "serve", "--stdio"]`；SPEC-017 O9）。客户端启动该会话，在持有会话期间运行、加入和取消用例。`mcpp test --guide` 报告它。在其他目标上被拒绝。 |
| `test-main` *（2026.11.8.1+）* | 入口目标的键：`true` 表示它可作为依赖本包（或本包自身）且未陈述 `[test] main` 的包中、不定义 `main` 的测试文件的起点（[08](08-testing.md#测试程序的起点)）。在其他目标上被拒绝。 |
| `test-protocol` *（2026.11.8.1+）* | 入口目标的键：以此为起点的测试程序实现的测试协议版本，`1`；`mcpp test` 随之列出、选择并报告程序的用例（[08](08-testing.md#用例测试协议)）。在其他目标上被拒绝。 |
| `windows_code_page` *（2026.9.26.1+）* | 可执行文件在 Windows 上的 ANSI 代码页：`"utf-8"`，以 Windows 10 1903 及以后版本会遵从的应用程序清单嵌入；或 `"legacy"`，即系统代码页。两者都不写的程序目标运行在系统代码页里，作为 host 工具构建的程序（§2.14）除外，它默认为 `"utf-8"`。写在库目标上会被拒绝；在非 PE 目标上不产生任何东西。见 §2.3 的*路径与文本编码*。 |
| `windows_long_paths` *（2026.10.16.1+）* | `true` 在可执行文件的应用程序清单中嵌入 `longPathAware`：在 Windows 启用长路径（`LongPathsEnabled`）时，进程可以使用超过 260 个字符的路径。`false` 不嵌入。两者都不写的程序目标不嵌入，作为 host 工具构建的程序（§2.14）除外，它默认为 `true`。写在库目标上会被拒绝；在非 PE 目标上不产生任何东西。 |
| `linkage` *（2026.9.15.2+）* | 一个库目标的**默认**链接形态，`"static"` 或 `"shared"`：不写 `linkage` 的消费者得到的形态。与 `kind = "shared"` 不同，它不是约束，因此消费者的显式陈述会被遵从。与 `kind = "shared"` 同写会被拒绝。见[`dependency_linkage`](#dependency_linkage--静态还是动态由消费者决定)。 程序目标上*（2026.12.26.1+）*它只有一个取值 `"static"`：这个程序自己的链接把 C 库放在程序之内，启动不需要系统的加载器与任何共享库，构建的其余部分怎样链接都不影响它。C 库归系统所有的目标（macOS、Windows）上被拒绝，所以包把它写在一行上：`[target.'cfg(os = "linux")'.targets.<name>]`。 |

> **范围（重要）：** 目标上的 `defines` / `cxxflags` / `cflags` **只**
> 应用于该目标的入口源文件（它的 `main`）——绝不应用于共享的
> 模块/实现对象，后者只编译一次，并链接进每一个目标（mcpp 的一次编译
> 模型）；一个目标的共享源文件经 `[targets.<name>.build]` 取得它自己的参数。
> 多个程序共用的入口，按参数不同的每个程序各编译一次
> （`obj/_entry/<name>/`，2026.11.10.1+），每个程序链接自己的入口对象。当一个旗标只需要影响单个二进制（或测试）自己的入口时，这两个
> 键是正确的工具——例如某个测试的 `main` 专门触发违规，需要按测试设置
> contract 求值语义（`-fcontract-evaluation-semantic=observe`）；或者
> 只有入口会读到的一个 feature 宏；或者一次局部的警告抑制。如果一个
> 旗标必须到达**共享**代码，就不属于这里——要么拆成一个
> [workspace](07-workspace.md) 成员，要么用 `[features]`；若是整个构建
> 范围的模式，用 `[profile.*]`（`mcpp test --profile <name>` 会在那个
> profile 下构建整份测试镜像，包括被测代码）。
>
> `[targets.<name>]` 下不受支持的键会被报告为警告（`--strict` 下为
> 错误）。

**构建配置该放在哪里**——当不止一个二进制必须有所不同时：

| 目的 | 做法 |
|---|---|
| 二进制**自己入口**上不同的宏/旗标 | 按目标的 `defines` / `cxxflags`（见上） |
| 两个产物在**共享**代码上有差异 | 拆成 [workspace](07-workspace.md) 成员，各自在共享的 `lib` 之上有自己的 `[build]` 旗标 |
| **选择一个变体**的共享库（例如某个后端） | 用该库上的 `[features]`（§2.8）——是增量的，到达库自己的编译 |
| **整个构建范围**的模式（sanitizer、contract 语义、优化档位） | `[profile.<name>]`（§2.9） + `--profile`；`mcpp test --profile <name>` 同样尊重它 |

一个源文件按每组参数对应一个对象：包的对象，以及参数（`[targets.<name>.build]`
或入口参数）与包不同的每个目标各一个变体。模块接口每包对应一个 BMI，不做变体，
所以凡是必须到达模块接口的分歧，都属于包/feature 的边界，不属于单个目标。

### 2.3 `[build]` —— 构建配置

> **每一条 `sources` 匹配到的文件都必须产出一个会被链接的对象。** 一个
> mcpp 无法归类的文件——扩展名既不在内置集合里，也不在
> `module_extensions` 里——会被拒绝，拒绝信息点名文件、扩展名与这个键。
> 它不会被忽略，因为催生这条规则的失败不是「多出一个文件」，而是**被
> 编译了却没有人链接它**：扫描器读到 `export module` 并给这条边一个
> BMI，而分类器却说这个文件没有角色，作者看到的是对一个模块修饰符号的
> `undefined reference`。头文件属于 `include_dirs`；Windows 资源脚本
> 属于 `[resources]`。

> **`sources = []` 与省略 `sources` 不是一回事。** 缺失这个键会选中
> 默认 glob；显式的空列表意味着**什么都不编译**，这正是一个纯头文件
> 分发包需要表达的意思。在 mcpp 2026.8.18.1 之前两者逐字节相同，所以
> 没有拼法能表达「什么都没有」，`src/` 下留下的任何文件都会被卷进来。

> **不含模式的路径指名一个文件**（2026.11.16.1+）。不含 `*`、`?`、`[`、`{` 的 `sources` 条目指名一个
> 文件，文件不存在时报错，并指出陈述它的表（`[build]`、`[target.'<sel>'.build]`、`[features.<f>]`）：
> 此前它被跳过，构建在导入该文件所提供模块的地方失败。取入存储的包由其使用者无法修改，其中的这类条目是警告。构建中 action 或构建程序写出的文件属于构建。
> 匹配为空的模式不选中任何文件，一个目标上的选择可以为空。

> **`**/` 代表整段目录。** 在 `sources` 以及沿用其文法的每一处 glob 中，
> `**/` 匹配零个或多个目录，其后的部分从一个路径段的开头算起：
> `**/main.cpp` 选中每个 `main.cpp`，而不选中 `src/domain.cpp`。`*` 只在
> 一个路径段内匹配。

> **一条 `sources` 条目可以携带它所面向的加速器**（2026.9.5.2+）：
> `{ glob = "src/kernels/**/*.cu", accel = "cuda12.9+{sm_89}" }`。glob
> 像其它条目一样加入这份列表；约束决定它是否适用于某次给定的构建。它
> 必须至少匹配一个文件（空匹配会被拒绝：那会让这个设备没有东西可编译，
> 却要等到链接阶段才说出来）。在 `--no-accel` 下这条 glob 会被排除，
> 这正是一个工程产出自己 CPU-only 变体的方式。在一个不覆盖该约束的
> `--accel` 下，构建会被拒绝并点名两者（`accel-mismatch`）。生效集合
> 匹配到的设备类文件——CUDA 与 HIP、GLSL 各阶段、HLSL、OpenCL C 与
> Metal，完整列表见[42 —— 异构构建](42-heterogeneous-builds.md)——从不
> 由引擎编译；它们以 `MCPP_DEVICE_SOURCES` 的形式到达构建程序，工程
> import 的规则包把每一个都变成一个 `mcpp::action`。

```toml
[build]
sources      = ["src/**/*.cppm", "src/**/*.cpp"]  # Source globs (default: src/**/*.{cppm,cpp,cc,c,S,s,asm})
module_extensions = [".ixx"]      # Extra extensions used by module INTERFACES (§ below)
build_program_timeout = 1800      # Seconds a build.mcpp may run; 0 = no limit (§ below)
include_dirs = ["include", "third_party/include"]  # 本包的头文件搜索路径（见下文）
include_dirs_after = ["*"]         # Header dirs searched AFTER system dirs (-idirafter)
private_include_dirs = ["vendor/src/include"]  # Of `include_dirs`, the ones a consumer must NOT get
c_standard   = "c11"              # Standard for this package's C sources (default c11; § below)
cflags       = ["-DFOO=1"]        # Extra C compile flags
cxxflags     = ["-DBAR=2"]        # Extra C++ compile flags (do not put -std=... here)
ldflags      = ["-lfoo"]          # Extra link flags
compiler_runtime_dir = "compiler-rt" # 供给 compiler-runtime 的包：其运行时所在的目录（2026.11.10.1+；docs/22）
defines      = ["BIZ=1", "QUX"]   # 本包每个编译单元的预处理宏；按宏名构成集合（见下文）
cxx_runtime  = "self-contained"   # C++ runtime contract (§ below); static_stdlib is the old spelling
target       = "x86_64-linux-musl" # Default build target when no --target is passed
                                   # (≙ cargo build.target; e.g. "ship fully-static")
macos_deployment_target = "14.0"   # Minimum supported OS version for macOS artifacts (macOS only)
dependency_linkage = "static"     # How dependencies arrive: static (default) | shared (§ below)
cache        = "global"           # Global dependency cache: global (default) | local | off (§2.10)
reproducibility = "default"       # 构建输入的固定程度:strict | default | relaxed(见下)
jobs         = "auto"             # Concurrent compiles: a positive number, or "auto" (§ below)
bmi_schedule = "auto"             # Module-edge scheduling: auto (= off) | on | off (§ below)
private_fragment = "unit"         # A private module fragment: unit (default) | conservative (a unit; any purview directive refuses) | as-written (chapter 26)
```

`[build] ldflags` 的词以绝对路径点名的文件是带有它的每次链接的输入：整个词（预构建的归档、目标文件）、选项的值
（`--js-library=<文件>`、`-Wl,--version-script=<文件>`）、以 `,` 分隔的段（`-Wl,-force_load,<文件>`），以及响应文件
和它列出的文件；目标为 ELF 且链接器报告它读取的文件时，经 `-L`、`-l` 找到的库也是输入。输入改变即重新链接（整词
mcpp 2026.10.31.1+，其余 2026.11.19.1+），见[链接读取的文件](30-build-mcpp.md#链接读取的文件)。相对路径的词由链接器
相对构建目录读取，不跟踪。


#### 编译 flag 的写法 *(mcpp 2026.9.17.1+)*

`cflags`、`cxxflags` 或 `asmflags` 里的一个元素代表一个或多个编译器
参数（「词」），`ldflags` 里的一个元素代表一个或多个链接器参数
（mcpp 2026.9.26.2+）。这套语法在每个宿主上都相同，无论写在哪张表里：
`[build]`、`[targets.<name>]`、`flags` glob 条目、feature、
`[target.<selector>.build]` 小节、xpkg 描述符，以及构建程序的
`mcpp:cflag=` / `mcpp:cxxflag=` / `mcpp:link-flag=` 指令。

| 写法 | 编译器收到的词 |
|---|---|
| `"-O2 -g"` | `-O2`、`-g` |
| `"-include config.h"` | `-include`、`config.h` |
| `"'-DNAME=a b'"` 或 `"-I\"my dir\""` | `-DNAME=a b`、`-Imy dir` |
| `"-DNAME=long long"` | `-DNAME=long long`（见下） |
| `"-DNAME=\\\"text\\\""` | `-DNAME="text"`（一个字符串字面量） |
| `"-I/opt/my\\ dir/include"` | `-I/opt/my dir/include` |
| `"-IC:\\sdk\\include"` | `-IC:\sdk\include` |
| `"-DNAME=a$b"` | `-DNAME=a$b` |
| `"-Wl,-rpath,$ORIGIN/../lib"`（在 `ldflags` 中） | `-Wl,-rpath,$ORIGIN/../lib` |

以下规则施加于元素的文本上（TOML 或 Lua 已经去掉了它自己的转义之后）：

- 不带引号的空格与制表符分隔词；
- `'...'` 是字面量，直到下一个 `'`；
- `"..."` 是字面量，只有 `\"` 与 `\\` 分别代表 `"` 与 `\`；
- 在引号之外，反斜杠之后紧跟空格、制表符、`"`、`'` 或 `\`，代表那个
  字符本身；其它反斜杠都是字面量；
- 相邻接触的带引号与不带引号的片段合并成一个词；
- `$`、`*`、`;`、`|` 以及其它 shell 操作符没有特殊含义；
- 一个以 `-D` 或 `/D` 开头并含有空格的元素，视为一个词，按字面接受，
  与以往每一个版本相同。

一条 `defines` 条目是一个值，不受这套语法解析：`defines =
["NAME=\"text\""]` 传出单独一个词 `-DNAME="text"`。`dialect_cxxflags` 与
`std-module-flags` 不受本节约束。

`ldflags` 自 mcpp 2026.9.26.2 起遵循这套语法（#703）。此前链接 flag 的元素只为
ninja 转义、没有为 shell 加引号，所以在 Linux 与 macOS 上 `$ORIGIN` 以 `/../lib`
进入程序的运行路径。带包内相对路径的 `-L` 或 `-Wl,-rpath,` 词相对包根解析，依赖的
`ldflags` 按词传给消费者。为 ninja 或 shell 手工转义的元素（`\$ORIGIN`、
`'$$ORIGIN'`）现在按写法读取；首次 plan 会在 `build/flag-words` 下点名这样的元素。

**一个包的 `ldflags` 到达哪些链接（2026.10.5.2+）。** 根包自己的程序与共享库以它的
`ldflags` 以及它所到达的每个包的 `ldflags` 链接。由其它包拥有的共享库，以图级 flag
（profile 的 `ldflags`，以及 `[target.<selector>.abi]` 为链接渲染的词）和其拥有者
所到达的包的 `ldflags`（含 `build.mcpp` 的输出）链接。2026.10.5.2 之前，这样的库以
根的链接行链接，于是根包的私有 flag 与无关工作空间成员的 flag 会到达它，而在工作空间
中成员自己 `build.mcpp` 声明的库却不会（#771）。依赖需要的搜索路径或库，由依赖在自己
的 `ldflags` 或 `build.mcpp` 中声明；根声明了这样的词且计划中有依赖的共享库时，构建会
在 `link/root-flags` 下给出提示。

`compile_commands.json` 与 `mcpp emit build-database` 在 `arguments`
里列出同样的词，可以不经 shell 直接执行。

在一个工程的首次 plan 时，若某个元素的词与 2026.9.17.1 之前的版本在
同一宿主上传出的参数不同，mcpp 会在 `build/flag-words` 下发出警告，并
点名两者。重复同一份 plan 的构建不会重复这条警告。

#### `defines` 与头文件目录的作用范围 *(mcpp 2026.9.25.1+)*

`defines` 是按宏名构成的集合。条目按包接收它们的顺序读取：`[workspace.build]`
（对工作空间成员而言）、包自己的 `[build]`，然后是每个命中的
`[target.<selector>.build]`。同一宏名的后一个条目替换前一个，条目 `!NAME` 移除该
宏名。每个宏名以一个 `-DNAME` 词到达编译器，C 与 C++ 编译单元相同：

```toml
[build]
defines = ["LEVEL=1", "TRACE"]

[target.'cfg(os = "windows")'.build]
defines = ["LEVEL=2", "!TRACE"]       # Windows 上：-DLEVEL=2，且不定义 TRACE
```

`defines` 条目同样替换本包在 `cflags` 或 `cxxflags` 中写下的同名 `-DNAME` 词。
更早的 mcpp 会把 `!NAME` 作为 `-D!NAME` 交给编译器，那是一个错误，因此使用它的包
需要 mcpp 2026.9.25.1 或更新版本。

`include_dirs` 与 `include_dirs_after` 由本包自己的编译单元搜索。本包的消费者也会
收到它们，`private_include_dirs` 中列出的条目除外。本包的依赖永远收不到它们：无论
由哪个工程构建，依赖都只对照自己的头文件目录以及它自己的依赖所公开的目录编译。
依赖若包含某个头文件，必须通过自己的 `include_dirs` 或它的某个依赖找到它。当依赖的
编译报告缺少某个头文件、而该文件存在于消费者的头文件目录中时，mcpp 会在编译器的
报错之后指出那个目录。

依赖的来源不可变（索引的版本或 git 的提交）时，消费者以系统头收到它的目录；目标侧的层的供给者的目录
同样如此 *（2026.12.20.1 起）*：GCC 与 clang 为 `-isystem`，`cl.exe` 为 `/external:I` 加 `/external:W0`，排在全部
`-I` 之后。层的目录在最后，由 C++ 库向下直到内核接口，与哪个依赖写出它们无关。以 `-Wall -Werror` 编译的消费者不会因这些头文件失败；要看它们的诊断，在 `[build] cxxflags` 中写
`-Wsystem-headers`。路径依赖与工作空间成员是工程自己的代码，目录保持 `-I`。层的供给者经路径读入时，
它的头文件仍记入单元的依赖文件，改动它们会使单元重新编译。

#### 可赋值宏 *(mcpp 2026.12.9.1+)*

库以宏名为键的表声明一个依赖可以赋值的宏。`type` 是 `integer`、`string` 或
`enum`。表写出 `default`：该类型的一个值，或 `false`，即在有边赋值之前宏不被定义（自 2026.12.20.1 起），
对应以 `#ifdef USER_CONFIG` 判断、定义时才读取其值的库。整数可以写出 `suffix`、`min` 与 `max`。`scope` 是
`interface`（缺省）或 `private`。枚举写出 `values`。

```toml
[defines.BUF]
type    = "integer"
default = 16
suffix  = "U"
min     = 1
max     = 256
```

依赖边用同名的表赋值。没有写出的名字保持声明的缺省。渲染后的词是一个编译参数，
上例的缺省是 `-DBUF=16U`。库以此编译。`interface` 且词不是缺省时，每个消费者的
编译也带这个词。`private` 只留在库上。上面一节的 `[build] defines` 仍是固定宏的
列表；一个名字不能兼作两者。

一次构建把这个库编译一次，因此这次构建里该宏只有一个值。写在根的依赖边上、选中
的工作空间成员的边上，或 `[workspace.dependencies]` 里的值是决定。其余的边是
请求。相等的值就是该值。两处决定不同则拒绝（`define-decision`），消息点名两处
与两个值；成员不覆盖工作空间。没有决定时，相等的请求就是该值，两处请求不同则
拒绝（`define-conflict`），直到根写下唯一的值。缺省不是请求。与决定不同的请求
是一条 note。包没有声明的名字是 `define-unknown`。类型不符、超出 `min` 与
`max`，或渲染后的词含空白，是 `define-value`。边写 `false` 表示不定义该宏；它与其它值一样
参加合并，只对缺省为 `false` 的宏成立（缺省是一个值的宏总被定义，对它写 `false` 是 `define-value`）。
未定义的宏不在任何编译上写 `-D`，同名已有的 `-D` 被移除。
`[target.<selector>.defines.<MACRO>]` 可以改写 `default`、`min` 与 `max`。

`mcpp why defines` 打印每个解析后的词，以及它来自缺省、决定还是请求。声明了
`[defines]` 的包写出 `[package] mcpp = ">=2026.12.9.1"`。

#### `c_standard` 作用于声明它的包 *(mcpp 2026.9.26.1+)*

`c_standard` 设定声明它的那个包自己的 C 编译单元所用的 C 标准。没有声明的包
以 `c11` 编译其 C 单元，消费者的值永远不会到达依赖：声明了 `gnu11` 的依赖在
一个声明 `c99` 的工程里仍以 `gnu11` 编译，什么都没声明的依赖在那里以 `c11`
编译。C++ 单元不接收 C 标准。这个值是包构建键的一部分，所以依赖的缓存对象
服务于每一个消费者。

`cl.exe` 有 C11 与 C17 两个级别*（mcpp 2026.12.26.1+）*：声明 `c11` 或 `gnu11` 的包以
`/std:c11` 编译其 C 单元，声明 `c17` 或 `gnu17` 的包以 `/std:c17` 编译，Windows C 库在
默认模式下声明的 POSIX 名字（`strdup`、`fileno`）仍被声明。没有声明级别的包以 cl.exe 的
默认模式编译；声明其他级别（`c99`）的包由构建用一行指出，因为 cl.exe 没有这个级别。
C11 原子操作是 cl.exe 自己的开关（`/experimental:c11atomics`），由包陈述。

在 mcpp 2026.9.26.1 之前，根包的值会到达图中每一个 C 单元，而依赖自己的声明
被读取、被哈希进它的缓存键，却没有被施加（mcpp#695）。

#### `dependency_linkage` —— 静态还是动态由消费者决定

```toml
[build]
dependency_linkage = "shared"        # whole-graph default; "static" is the default default

[profile.dev]
dependency_linkage = "shared"        # per profile

[dependencies]
"compat.zlib" = { version = "1.3.2", linkage = "shared" }   # one package
```

在 mcpp 2026.8.28.2 之前，一个依赖恰好只有一种形态，并且由**包作者**
选择：`kind = "lib"` 把它的对象合并进每个消费者的链接，`kind = "shared"`
产出一个真正的共享库。这个决定的归属者选错了。一个库在运行时是否应该
是一个独立文件，是**正在被构建的那个程序**的属性——它怎样被发布、多久
被重新链接一次、进程里是否已经有别的东西提供了这个库。

- **`static`**（默认）——依赖的对象被合并进使用它的镜像。逐字节等同于
  mcpp 一直以来的做法；不写这个键的工程，构建方式与以前完全一样。
- **`shared`**——mcpp 把这个依赖构建成产物旁边的一个共享库并链接到它，
  通过 `$ORIGIN`（ELF）/ `@loader_path`（Mach-O）/ 可执行文件自己所在
  的目录（PE）在构建目录被移动之后仍能重新找到它。

**依赖包的共享库以包命名** *(2026.11.27.1+)*。它的文件名与 SONAME 取包的限定名，由命名包的对象目录的同一个函数
变成文件名：`compat.sdl3` 的目标 `sdl3` 构建出 `libcompat_sdl3.so`（`libcompat_sdl3.dylib`、`compat_sdl3.dll`），
与包不同名的目标接在包名之后（`libcompat_sdl3_extra.so`）；前缀与后缀是目标行的数据。缺省命名空间的包以包名拼写，即它
作为裸键的写法：与包同名的目标保持其库原来的名字（`libdepShared.so`），与包不同名的目标接在包名之后
（`libdep_depshared.so`）。根包与被选中的成员保持目标名，
陈述了 `soname` 的目标按陈述加载。`mcpp pack` 由 `kind = "lib"` 目标写出的共享库，以及由索引中的包制作的共享库，取依赖方
所用的名字（[12](12-binary-distribution.md)）。两个包的库会以同一个名字加载时，规划以 `[soname-collision]` 拒绝并指出两个包。
此前依赖包的共享库只取目标名，`compat.sdl3` 与 `mcpplibs.mwrap.sdl3` 都产出 `libsdl3.so`（mcpp#975）。mcpp 按新名字
链接与查找该库；mcpp 之外按文件名引用依赖共享库的脚本随之改变。

**链接取其编译用到的库** *（2026.12.4.1+）*。一个包的接口到达某个单元的编译时 —— 单元直接或经另一个
模块导入的模块，或使用要求交给它的包含目录 —— 该包的共享库位于这个单元所属镜像的链接行上，排在镜像的
直接依赖之后。依赖的头文件中调用另一个包的内联函数或模板，是消费者目标文件的直接引用，只含直接依赖的
库的链接会留下未定义的符号（mcpp#1031）。私有依赖的包含目录不到达它的消费者，所以新增的只是公开闭包与
导入闭包；这样的库即使没有符号被引用，也成为镜像的装载依赖。

**这不是 `[target.<triple>].linkage`**（§2.7.1）。那个键回答的是一个
听起来相似、但关于 **C 库**的问题（musl 的 `-static` 链接、MSVC
的 `/MT`）。这两者不是独立的，而且方向很重要：一个完全静态的镜像没有
解释器，因此根本无法加载共享对象。在一个 C 库以静态方式链接的目标
上——这是**musl 的默认行为**——`dependency_linkage = "shared"` 会被
拒绝，并说明原因。

**一个包可以声明它必须是某一种形态**，但只能出于真实的理由：

| 包写的内容 | mcpp 的解读 |
|---|---|
| `[targets.<n>] kind = "shared"` | **必须**是共享的——进程里另有别的东西会 `dlopen` 它，所以只能有一份拷贝（X11、Vulkan loader） |
| `[target.<sel>.targets.<n>] kind = "shared"` *（2026.9.14.2+）* | 在选择器匹配的那些行上**必须**是共享的，在别处两种形态都可以（[22 —— 目标侧](22-target-side.md)） |
| `ldflags` 中含 `-L` | **必须**是静态的——包发布了 mcpp 没有编译、也无法放进自己构建的共享对象里的预构建归档文件 |
| 一个已打包的库（`mcpp pack`） | 它实际发布的那几条腿，来自 `[[runtime.artifacts]] role` |
| 其它任何情况 | 两种形态都可以 |

`kind = "lib"` **不是**一种约束：它是默认值，大多数包写它时并没有在做
选择。没有陈述不等于一种陈述。

**一个包也可以声明一个默认值**（2026.9.15.2+），这不是约束：

```toml
[targets.fw]
kind    = "lib"
linkage = "shared"                   # the form a silent consumer receives

[target.'cfg(env = "android")'.targets.fw]
linkage = "shared"                   # the same, on the rows the selector matches
```

- 形态的决定按以下顺序、以最具体的陈述优先：工程在这条依赖边上写的
  `linkage`，根包写出的 `dependency_linkage`（在 `[build]` 或当前生效
  的 profile 里），包自己的 `linkage`，以及 `static`。
- 一处与包默认值不同的显式陈述会被遵从。这不算一种降级，所以
  `--strict` 接受它，并有一行信息（`Linkage`）点名两处陈述。
- 在同一张表里同时写 `kind = "shared"` 与 `linkage` 会被拒绝，因为一个
  约束不会留下默认值可陈述；一行只陈述 `kind` 与 `linkage` 二者之一，
  后一条匹配的陈述会替换前一条，所以一行上的 `linkage = "static"`，
  能把某张无条件的表约束为 `shared` 的包，交还给它的消费者去选择形态。
- 一个目标无法满足的默认值（一个完全静态的镜像、一个 freestanding
  目标）会无声地回落，因为根本没有人要求过它。
- 早于 2026.9.15.2 的引擎会把 `[targets.<n>] linkage` 报告为不受支持
  的键（对依赖是静默的），并把包按静态链接；从 2026.9.14.2 起的引擎会
  拒绝一张没有 `kind` 的行表。依赖这个键的包应声明这个引擎下限。

根工程的构建程序可以通过 `mcpp::dep_linkage("name")`
（[30 —— build.mcpp](30-build-mcpp.md)）读到每个依赖在这次构建中采取的
形态，使生成的 loader 条目或 import 声明遵循同一个决定。

被约束拒绝的一个请求，会按包允许的形态链接，并给出一条点名包的陈述的
警告（`its manifest states [targets.fw] kind = "shared", ...`）；
`--strict` 把这条警告变成错误。`mcpp why deps` 报告每个依赖的形态及其
原因：`default`、`package-default`（2026.9.15.2+）、`requested`、
`package-kind`、`row-kind`、`packaged`、`no-sources`、
`prebuilt-inputs`、`no-loader` 或 `static-libc`（2026.9.14.2+）。

按依赖设置的 `linkage`，**只**在工程的 `[dependencies]` 里被遵从：根的，
以及工作空间中这次构建包含的每个成员的，无论成员是被命令选中，还是被另一个
成员带入（2026.12.22.1+；此前被另一个成员带入的成员被当作依赖读，同一个工作
空间在 `-p` 与 `--workspace` 下把一个包构建成两种形态）。对同一个包的两条不同
陈述被拒绝，并点名双方。工程之外的包无权决定最终程序如何布局，它的请求被报告
并忽略；真正必须是单一共享拷贝的包，应该在自己的目标上这样声明。

#### 共享库之下的静态包 *(mcpp 2026.9.16.1+)*

一个共享库与它所触达的静态包一起被链接。一次构建里，每一份共享镜像都
有一个**静态闭包**：从它的包出发、不跨越另一个共享包所能到达的所有
静态包。一个只处在**一个**闭包里、根工程自己又碰不到的静态包，会被
链接进那份镜像，而不是进程序本身。

在 2026.9.16.1 之前，这样的包会被链接进程序，库在运行时绑定的是程序里
的那份拷贝。这只在 ELF 上有效，而且只对那一个程序有效：这个库会拒绝
`-Wl,-z,defs`，一个没有链接该包的宿主无法加载它（`undefined symbol`），
Mach-O 与 PE 在链接期就解析每一处引用，而 Android 会在任何能提供该包
的东西之前先加载应用的共享库。

一个被**多份**镜像触达的静态包（两个共享库，或一个共享库加程序）没有
单一的镜像可以栖身：

- 在 Mach-O、PE 与 Android 应用这一行上，构建会在编译之前被拒绝，理由
  是 `static-package-in-two-images`（[50](50-machine-output.md)）；
- 在其它 ELF 行上，包仍像以前一样留在程序里，构建会报告这一点
  （`build/static-placement`），`--strict` 把它变成错误。

这条消息点名这个包、触达它的那些镜像，以及补救办法：给这个包共享的
形态，让每份镜像各加载一份拷贝。

```toml
[dependencies]
x = { path = "../x", linkage = "shared" }   # on the root's edge

# or as the package's own default, in its manifest
[targets.x]
linkage = "shared"
```

一个提供目标层（`provides = ["mcpp:..."]`、一个 C 库或一个 C++ 运行时）
的包不受这条规则约束：它的对象去往何处，由运行时契约决定
（[20](20-toolchains.md)）。

#### library 目标上的 `soname`

`soname`（§2.2）也可以声明在 `kind = "lib"` 上，不只是
`kind = "shared"`。它是一个库被**查找**时使用的名字，也是 mcpp 构建出
的某个包与第三方的同一份库能解析到**同一个文件**而不是两个文件的
唯一途径——如果声明它就意味着这个包不能再作为静态库被消费，包就没法
陈述这一点。

一份在非共享目标上写了 `soname` 的描述符，无法被 2026.8.28.2 之前的
mcpp 发布版读取——整份 manifest 都会加载失败，而不只是这个键。因此把
这样一份描述符发布到索引，要等到那个引擎下限被移动之后。

#### 符号提供者检查

链接之后，mcpp 会检查镜像里的每一个符号是否恰好只有**一个**提供者。
在 ELF 上，可执行文件先被搜索，所以一个静态合并进程序的库，会在它与
旁边加载的共享库共有的每一个符号上获胜——那份共享拷贝从未被真正
调用，那个库内部的代码运行时面对的是一份它没有链接过的构建。对此，
链接器与加载器都没有任何诊断。

这项检查是一次测量，不是一条声明：它读取产出镜像的动态符号表，去掉
属于拷贝重定位的条目，只报告产物自身闭包里**另有**某个库同样定义的
那些符号。一份进程中只有一处拷贝的安排是无声的。下列共享定义同样如此，
只计数而不报告：

| `not_reported` | 定义 | 理由 |
|---|---|---|
| `vague_linkage` | 模板实例化、内联函数、虚表（`STB_WEAK`，以及 GCC 用于内联实体静态数据的 `STB_GNU_UNIQUE`） | C++ ABI 在每个镜像中各发出一份，加载器只保留一份 |
| `one_object`（2026.9.16.1+） | 构建从**一个对象**同时链接进两份镜像的定义，例如每一个 import `std` 的 C++ 镜像里 `std` 模块的初始化器；以及该初始化器相对工具链自身 C++ 运行时的情形，GCC 16 起会导出它 | 两者是同一段代码，按对象判断，从不按名字的形状判断 |
| `replaced_allocation`（2026.12.29.1+） | 程序定义的全局 `operator new` 与 `operator delete`，相对它所加载的 C++ 运行时 | C++ 标准规定程序的替换就是整个进程的定义 |

对分配函数的替换必须是完整的：程序的 `new` 分配的内存由程序的 `delete` 释放。只定义
`operator new` 而没有 `operator delete`，或相反，会把一个分配器的内存交给另一个，因此会被
报告；程序未定义的形式（`new[]`、带大小、不抛出）转调它所定义的。另一个库也定义它们时同样
报告，因为那个库自带分配器。

判定结果被记录在 `target/.build/<key>/resolution.json` 的
`runtime.symbol_provision` 下，带计数、分母，以及不为零的 `not_reported` 各项
（2026.12.29.1+），CI 无需 `readelf` 即可读取。

它默认是警告，在 `--strict` 下是错误。解决办法按顺序排列，顺序很重要：

1. **让其中一方停止提供它**——通常是某个包自带了图里已经在构建的某个
   库的拷贝。总是正确的做法。
2. **让两者解析到同一个文件**，做法是在那个库的目标上声明它真实的
   `soname`。
3. **`dependency_linkage`** 改变 mcpp 构建的是哪种形态。它会移除
   **这一条**发现，但单独使用它可能留下**两份**已加载的拷贝而不是
   一份：在一张同时摆放 glib（其 `libgio` 需要 `libz.so.1`）与一个
   静态构建的 `compat.zlib` 的图上实测，切换形态后可执行文件的 88 个
   导出符号消失，随后同时加载了 `libzlib.so` 与 `libz.so.1`。只有当
   第（2）条也成立时，它才会把两个提供者统一成一个。

`private_include_dirs` 命名的是 `include_dirs` 里那些止步于本包自身
边界的条目：本包用它们编译，但消费者永远不会得到它们。

几乎每个包发布的都恰好是它自己构建所用的那一整套，这正是为什么很长
一段时间里单靠 `include_dirs` 就够用。二者出现分歧的情形，是一个包
内嵌了带**内部头文件覆盖层**的库。musl 通过 `src/include` 到达自己的
声明，那里的头文件定义了 `hidden`、`weak` 与 `weak_alias`——这些名字
只对 musl 自己的源码有意义。发布那个目录会把这些宏交给每一个消费者，
而一个把 `hidden` 当作普通标识符使用的消费者，会因为一个它无从看见的
原因而无法编译。

```toml
[build]
# The relative ORDER of the two kinds is load-bearing: the internal overlay
# must precede the public headers for this package's own build. That is why
# this is a SUBSET of `include_dirs` rather than a second list — two arrays
# cannot express one order.
include_dirs         = ["port/include", "musl/src/include", "musl/include"]
private_include_dirs = ["musl/src/include"]
```

条目遵循与 `include_dirs` 相同的 `*` glob 约定，并且是在展开**之后**
匹配的——所以一条 glob 可以正好命中它展开出的那些目录。一个不在这个
包的 `include_dirs` 里的条目不会隐藏任何东西，并且会被如实报告，而
不是悄悄放过。

**在较旧的引擎上，这个键会被忽略，而不会致命。** 在 2026.8.26.2 上
实测：在一个依赖的 manifest 里，它被静默接受；在一份根 manifest 里，
它会警告——
`[build] has unsupported key 'private_include_dirs' (ignored)`——
而构建继续进行。所以一个包可以先采用这个键，不必等待
它的消费者升级；那些还在旧引擎上的消费者，只会继续像以前一样拿到那个
目录。唯一的例外，是一份已发布的 `xim` 描述符的 `target_cfg` 块——
那里，一个无法识别的子键是硬错误，会让整份 manifest 加载失败——在
索引下限点名一个认识这个键的引擎之前，不要把这个键放进那里。

`include_dirs_after`（#249）列出在工具链的系统目录**之后**才被搜索的
头文件目录（在 GCC/Clang 上渲染为 `-idirafter`，在 MSVC 方言下渲染为
追加在末尾的 `/I`，在 NASM 汇编单元上渲染为普通的 `-I`——后两者都没有
对应机制，也都没有需要保护的系统头文件链）。当某个目录是一个解出来的
源码压缩包根目录、其中的文件名与标准头文件相撞时，用它代替
`include_dirs`——例如，在大小写不敏感的 macOS 文件系统上，如果把
ffmpeg 的压缩包根目录放上 `-I`，它顶层的 `VERSION` 文件会遮蔽 libc++
的 `<version>`。用 `include_dirs_after`，系统头文件总是获胜，同时这个
包真正的头文件（`<libavutil/frame.h>`）仍然可以被找到。条目支持与
`include_dirs` 相同的 `*` glob 约定，并沿着相同的边向依赖它的包
传播——消费者收到的是「之后」目录，永远不会被升级为 `-I`。

`macos_deployment_target` 设定产物的 Mach-O 头（`LC_BUILD_VERSION
minos`）里记录的最低系统版本，也就是这个二进制能运行的最旧 macOS
版本。优先级遵循生态惯例：`MACOSX_DEPLOYMENT_TARGET` 环境变量（一次
调用的显式覆盖，cargo/rustc、cc 等同样这样处理）> 这个字段（工程默认
值，类似 SwiftPM 的 `platforms:`）> **内置默认值 `14.0`**（rustc
风格——每个目标都有一个基线，而 14.0 正是 LLVM 官方静态库自身的下限）。
这个值进入 BMI 指纹，所以切换目标会自动重建模块缓存。解析与应用都
按 TARGET 判定，不按运行 mcpp 的那台机器判定：`mcpp build --target
aarch64-macos` 在 Linux 或 Windows 上和在 Mac 上一样遵从这个字段
（以及环境变量），非 macOS 目标则永远不会看到它。

### `compile_commands` —— 工程编译数据库的发布位置（mcpp 2026.10.26.1+）

```toml
[build]
compile_commands = "compile_commands.json"   # 相对工程根目录的路径
```

每次构建都写下所在配置的数据库 `target/.build/<key>/compile_commands.json`；
它的位置记录在结果记录中（`compileDatabase`，[50](50-machine-output.md) §9），也由
`mcpp emit build-database` 给出。工程根目录的副本只在本键指定时写出。2026.10.26.1 之前，
每次构建都在根目录写 `compile_commands.json`，IDE 发现它后会把工程作为编译数据库工程接管，
而对 mcpp 工程这是 mcppls 的职责。

| 来源 | 取值 |
|---|---|
| `MCPP_COMPILE_COMMANDS` | 一个路径，或 `off` / `none`：只对本次运行 |
| `[build] compile_commands` | 一个路径；`""` 表示不要副本 |
| `config.toml` 的 `[build] compile_commands` | 未作陈述的工程在这台机器上的默认值 |
| （无） | 不写副本 |

第一个被设置的来源决定取值。更早的 mcpp 留在根目录的副本不再更新；第一次发现它的构建
提示一次，并点名本键。

### 在其他章节说明的 `[build]` 键

| 键 | 章节 |
|---|---|
| `allow_host_libs` | [20 —— 工具链](20-toolchains.md)、[22 —— 目标侧](22-target-side.md) |
| `allow_host_tools` | [25 —— home、索引与 store](25-home-indices-and-store.md) |
| `batch_fetch` | [26 —— 构建优化](26-build-optimizations.md) |
| `ios_deployment_target` | [20 —— 工具链](20-toolchains.md) |
| `lock_wait` | [25 —— home、索引与 store](25-home-indices-and-store.md)，「等待锁」 |
| `offline` | [05 —— 依赖](05-dependencies.md)，「离线构建与 mcpp fetch」 |
| `plan_locks` | [07 —— 工作空间](07-workspace.md)、[26 —— 构建优化](26-build-optimizations.md) |
| `platform-dependencies` | [22 —— 目标侧](22-target-side.md) |
| `std-module`、`std-compat-module` | [22 —— 目标侧](22-target-side.md) |

### 构建并发（`jobs`）与模块调度（`bmi_schedule`）

```toml
[build]
jobs         = "auto"    # or a positive number; --jobs / MCPP_JOBS override it
bmi_schedule = "off"     # auto (default, = off) | on | off
```

`jobs` 是同时运行多少个编译，适用于每一条会编译的命令：`build`、`run`、`test` 与 `pack`
（2026.10.1.2+；此前 `test` 与 `pack` 无论这个键怎么写都按 ninja 的默认并行数运行）。
`"auto"` 是**相对正在执行构建的这台机器**
解析的，绝不会被冻结进 manifest：它取一颗异构 CPU 的物理核心数（一颗
13900K 是 8 个 P-core + 16 个 E-core，所以它的 32 个线程不是 32 个
等价的工作者），并按空闲内存夹紧这个数字，因为单次模块接口编译峰值
占用 0.5–1.0 GB。系统不告知内存时，这个数字只由处理器给出，构建会说明这一点
（`build/memory`，2026.12.22.1+；此前未知的内存被读作没有内存，一次只运行一个编译器，
2026.12.20.1 与 2026.12.20.2 的 ok 映像即遇到这种情形：0.4.19 之前的 mcpplibs.os 不告知映像内存）。
处理器与内存取的是这个程序被允许使用的量，原生的 mcpp 与它的 ok 映像相同（2026.12.22.1+）：在 Linux 上，
处理器是它可以运行的那些（亲和掩码），再以控制组的 CPU 配额为界；内存以控制组的上限为界，组内可回收的
文件缓存不算作已用。`mcpp build --verbose` 写出这些数、预算与起约束的一项（`machine: 16 processors, 34.0 GiB
available of 59.4 GiB; budget 16 (bound by the processors); compilers at once 16`）。
一个畸形的取值会**被报告，绝不会被静默当作默认值
处理**——一个悄悄恢复默认值的拼写错误，会让构建比要求的更慢，却没有
任何迹象说明原因。

优先级如下，每一层描述的是不同的东西：

| 层级 | 作用域 |
|---|---|
| `--jobs` / `MCPP_JOBS` | 本次调用 |
| `[build] jobs`（这个键） | 本工程 |
| `~/.mcpp/config.toml` 里的 `[build] default_jobs` | **本机** |
| 缺失，或 `0` | 同时运行的命令比 mcpp 可用的处理器多两条，其中编译器数与 `auto` 给出的相同（2026.11.7.1+） |

三者之中，只有按机器设置的那个键能承载一个机器事实。`--jobs` 必须在
每次调用时重复传入；这个键是按包的，`[workspace.build]` 不会继承它，
所以一个七个成员的 workspace 会把这个数字重复七遍，并把某个开发者
自己的内存上限提交进仓库。`default_jobs = 0` 是 mcpp 写进一份全新
配置文件时的取值，含义是「未设置」。

`default_jobs` **也约束 `mcpp test` 的并发度**，它缺失时的回落值是
mcpp 可用的处理器数，以容器的配额为界（2026.12.24.1+；此前为机器的全部处理器）。一次十个并发进程的测试运行，与一次
十个并发的编译，内存形状相同，所以一个按机器设置的数字对两者都适用。
之所以写出这一点，是因为一个键有两种行为，就必须写清楚。

`bmi_schedule` 决定 importer 何时被解除阻塞。

使用 GCC 且 `bmi_schedule = "on"` 时，普通编译与分离的代码生成共用同一个 `jobs` 总上限
（2026.11.7.1+）。只等待分离编译结束的步骤不是进程，不占该上限的名额（2026.12.31.2+），因此构建的进程数也以它为界。
链接共用同一上限（2026.11.16.1+）：同时就绪的链接按编译的并发数运行，而不是全部同时运行。
取消构建会结束本轮普通编译器和分离的编译器。紧接着的构建等待它们完成清理后
才启动新的编译器；未完成的输出会重新构建。已完成模块的 object 缺失时，
该次构建会重新生成它。输入和输出均不变的构建仍不进行编译。

工具链的输出可重定向时（GCC 11 起，以及接受 `-dumpdir` 的 clang 驱动，由 mcpp 向驱动询问一次：LLVM 17 起，
Apple clang 16 与 emcc 6.0.9 以各自的编号接受它；CodeView 目标 `*-windows-msvc` 除外，其目标文件记录自己的路径），一次编译把输出写在该次尝试自己的目录
`<构建目录>/.mcpp-attempts/<尝试>/` 下，由执行器在编译器结束后以改名发布，模块的 BMI 在完整时发布
（2026.11.19.1+）。与已发布者相同的目标文件或 BMI 保留已发布的文件。比其构建活得更久的编译器（构建被结束，
其容器或沙箱已不存在）只写自己的尝试，下一次构建立即继续：被中断的构建未发布的尝试不经观察即被丢弃。
编译器以目标文件命名的附属文件（`.dwo`、`.gcno`）保持其名字并就地写出；clang 将其命名为
`<目标文件主名>.<源文件主名>.<扩展名>`。

工具链就地写出时（cl.exe、面向 `*-windows-msvc` 的 clang、NASM 与资源编译器），若被强制结束的构建留下了
无法确认已经完成的编译单元，下一次构建在一个界限内等待它（2026.11.19.1+）：

- 单元为空：照常恢复；
- 单元被占用或暂时无法判定：构建拒绝，写出这类单元的个数、状态目录与出路（`[compiler-run-occupied]`）：
  该配置没有编译器在运行时，执行 `mcpp clean` 后重新构建；
- 单元从当前进程空间不可观察（构建在另一个容器或沙箱会话中被中断，或系统没有保留单元的标识）：在旧构建的
  所有者锁与辅助进程锁都空闲时按被放弃处理，这些锁在共享该目录的各进程空间中同样成立；未发布的输出被丢弃，
  构建报告一次 `degraded`（`compiler-run/unobservable`）。

`mcpp clean`、`--stale` 与 `--older-than` 在删除一个配置的目录前先退役它的编译运行；某个构建持有其运行的配置
不被删除，消息写出它。构建的所有者拒绝准入时写出条件（`outside-generation`、`record-unreadable`、
`actor-outside`、`actor-not-held`、`controller-ended`、`unit-unobservable`、`owner-stopping`）；辅助进程因编译器
状态与取消以外的任何原因结束一次编译时，写出结束它的步骤。系统不给程序任何可据以声明编译单元的东西时，构建不声明
单元而编译，并报告一次 `degraded`（`compiler-run/no-unit`）。

| 取值 | |
|---|---|
| `"auto"` | **默认值，目前意味着关闭** |
| `"on"` | 拆分这条模块边：importer 在 BMI 发布时就开始，而不是等编译器退出 |
| `"off"` | 一个模块对应一条边 |

只接受这三种拼法。`"ON"`、`"true"` 与 `"yes"` 会**带诊断信息被
拒绝**，而不是被悄悄当作关闭——它们也不是无害的笔误：这个值会进入
构建指纹，所以一个被拒绝的拼法，过去会选中一个不同的构建目录（一次
完整重建），而调度本身却什么都没变。

**为什么 `auto` 是关闭的。** 一次模块接口编译里，86% 的时间花在没有
任何 importer 会读取的代码生成上，所以提前发布 BMI 很值——在 mcpp
自身上实测，`cold` 从 86.7s 降到 35.7s，`edit-body` 从 80.9s 降到
29.8s。但一次调度上的错误是**无声地**错的：一条被漏掉的依赖不会让
构建失败，只会让某样东西不再被重建。它保持默认关闭，直到在每个平台的
CI 上都跑通过。

**它帮不上忙的地方。** 在 mcpp 已经跳过级联的地方——`touch-hub`、
`edit-comment`——没有欠下的工作需要移出关键路径，这个键什么都买不到。
见[基准测试](../../bench/README.zh-CN.md)。

**机制**因编译器而异，并自动选择：gcc 用 `rename()` 发布它的 BMI，
所以代码生成与之分离，这条边在发布时就返回；clang 得到的是两条普通的
边，因为它以 `O_TRUNC` 把 BMI 写到最终路径，读者可能会看到一个写了
一半的文件。MSVC 被留在一边不动——`/ifcOnly` 的开销与 `.ifc` 的
原子性都未经测量，两者任何一个猜错都是无声的。

### 可用内存（`memory_threshold`）*（2026.11.21.1+）*

```toml
[build]
memory_threshold = "2GiB"   # 大小（"512MiB"、"1.5GB"）或字节数；"0" 不等待
```

编译执行器取得槽位之后、启动编译器之前读取系统的可用内存：低于该值时等待同一构建中已运行的编译器结束，不结束它们。
没有其他编译器运行时立即启动；多个编译器等待时每次启动一个（2026.12.31.2+）：可用内存始终达不到该值的机器逐个编译单元。
引擎的取值为 1 GiB，因为一次模块接口的编译峰值为 0.5–1.0 GB（见上）。取值依次来自 `MCPP_MEMORY_THRESHOLD`、本键、
`~/.mcpp/config.toml` 的 `[build] memory_threshold` 与引擎；不是大小的值被报告，由下一层取值。可用内存是此刻能给
这个程序的量：在 Linux 上是内核的估计，或控制组的上限减去其工作集（取较小者），组的文件缓存因此不使编译器等待
（2026.12.22.1+）。系统不告知可用内存时，
执行器不等待，构建会说明这一点（`build/memory`）。一个编译器至多等待一分钟；有步骤等待满一秒的构建在结束时说明
（[SPEC-004 §9](../specs/manifest-semantics.md) 第 19 项）。

### 模块接口扩展名（`module_extensions`）

mcpp 把 `.cppm` 当作一个模块接口单元。C++ 生态还没有在这件事上收敛到
一种拼法——Clang 还认得 `.ccm` 与 `.cxxm`，MSVC 用 `.ixx`——所以一个
接口用了别的扩展名的工程需要声明它：

```toml
[build]
module_extensions = [".ixx", ".ccm"]
```

这份列表是**只增**的：`.cppm` 永远是模块接口，无法被移除。要阻止某个
具体文件被构建，在 `sources` 里用 `!` 排除它；这正是 `sources` 的用途。

声明一个扩展名会同时做三件事，这也是设一个键而不是设几个键的意义
所在：

1. `sources` 的约定默认值随之扩大，使这些文件能被**找到**
   （`src/**/*.ixx` 加入默认 glob）；
2. 这些单元按**模块**规则编译——它们发出 BMI，它们的对象无条件被
   链接；
3. 新鲜度快路径会盯住它们，所以给某个文件加一条 `import` 会让构建图
   失效，而不是静默复用一份陈旧的图。

除了那些已经命名了某种非模块角色的扩展名（`.cpp` `.cc` `.cxx` `.c`
`.m` `.mm` `.h` `.hpp` `.hh` `.hxx` `.S` `.s` `.asm`）之外，任何扩展名
都会被接受；声明其中之一是 manifest 错误而不是警告，因为那会把（比如
说）C 文件路由进 C++ 模块规则，并在一个既不点名文件也不点名这个键的
地方失败。

扩展名是**按字面匹配、不做大小写折叠**的——`.S` 与 `.s` 在这个领域
是两种不同的语言，大小写永远不会被忽略。

mcpp 总是明确告诉编译器某个模块接口单元就是模块接口单元（Clang 上是
`-x c++-module`，GCC 上是 `-x c++`，MSVC 上是 `/interface /TP`），所以
编译器驱动程序从未听说过的扩展名照样能工作。这正是任何扩展名都被
允许的原因：mcpp 不需要编译器认识它。

> **发布注意事项。** 较旧的 mcpp 不认识这个键：它会警告、忽略它，
> 然后把那些文件当作普通翻译单元编译——这是一次错误的构建，而不是
> 一次干净的失败。一个使用了 `module_extensions` 的已发布包，应在其
> 索引描述符里声明一个 mcpp 版本下限。

### 构建程序超时（`build_program_timeout`）

一个 `build.mcpp` 默认获得 **600 秒**，超时后 mcpp 会杀掉它并使构建
失败，同时点名这个包。一个构建程序确实需要更长时间运行的工程（比如
一个大型的代码生成步骤），可以抬高自己的上限：

```toml
[build]
build_program_timeout = 1800   # seconds; 0 = no limit
```

这个值取自**拥有这个 `build.mcpp` 的那个包自己的 manifest**——一个
依赖的生成器，由依赖自己的声明约束，因为知道它要跑多久的是它的作者。
优先级与 `macos_deployment_target` 遵循相同的形状：

```
MCPP_BUILD_PROGRAM_TIMEOUT=<seconds>   (this invocation; highest)
  > [build] build_program_timeout      (that package's manifest)
  > 600                                (built-in default)
```

省略这个键与把它设为 `0` 不是一回事：不设置意味着「用默认上限」，`0`
意味着「完全没有上限」。

这个值刻意**不是**构建指纹的一部分——它不改变图里的任何一条边，把它
折进指纹会意味着抬高超时会重建整个工程，这与抬高超时的人想要的正好
相反。

**编译**阶段不受这个上限约束，只有构建**程序**受约束。这种不对称是
刻意为之，原因见 [30-build-mcpp.md](30-build-mcpp.md)。

### C++ 运行时契约（`cxx_runtime`）

已移至 [20 —— 工具链管理](20-toolchains.md)。

### 路径与文本编码 *(mcpp 2026.9.26.1+)*

mcpp 在所有平台上都以 UTF-8 文本持有每一个路径、参数与文件内容。它为其他
工具写出的每个文件都是 UTF-8：`build.ninja`、`compile_commands.json`，以及
编译边与链接边的响应文件。一个路径只能以它的 UTF-8 拼法进入这些文本。

**Windows。** `mcpp.exe` 在应用程序清单里声明 UTF-8 代码页。因此在
Windows 10 1903 及以后的版本上，无论系统的 ANSI 代码页是什么，它的窄字符串
以及它与 Windows 交换的每个路径都是 UTF-8。mcpp 在构建中运行的程序共用这个
代码页：`build.mcpp` 链接时带同一份清单；作为 host 工具构建的程序（§2.14）
也会得到它，除非其目标写了 `windows_code_page = "legacy"`，或者该包自己嵌入
了清单。工程为自己构建的程序保持系统代码页，除非其目标写了
`windows_code_page = "utf-8"`。

mcpp 以 UTF-8 写出 `build.ninja`，并在同样的声明下以 UTF-8 读取它。在早于 1903
的宿主上，或使用了没有这一声明的机器的 ninja 时（`ninja -t wincodepage`；
`[build] allow_host_tools`），含有非 ASCII 字节的文件会被读成别的文本，mcpp 拒绝这次构建。`cl.exe`、`link.exe` 与
`lib.exe` 只有在响应文件以字节顺序标记开头时才按 UTF-8 读取它，所以 msvc
方言的响应文件以字节顺序标记开头。

**没有 UTF-8 拼法的路径。** 在 Linux 上，文件名是一串字节，不必是 UTF-8
（macOS 的文件系统以 UTF-8 存储名字）。在早于 1903 的 Windows 宿主上，清单会被忽略，进程运行在系统的 ANSI
代码页里，而它只能拼出 Unicode 的一部分。在这两种情况下，有些路径没有 UTF-8
拼法：

- 路径没有 UTF-8 拼法的工程目录或 mcpp 主目录（`MCPP_HOME`）在构建任何东西
  之前就被拒绝。消息用转义拼出该路径（不是 UTF-8 的字节写作 `\xE9`），并给出
  这台宿主上的原因。
- 工程内部名字没有 UTF-8 拼法的文件或目录会被跳过，跳过信息按目录汇报一次：

  ```text
  warning: '/home/user/pkg/test/data' contains names that have no UTF-8 spelling
    impact: those files take no part in the build
    help: The name's bytes are not UTF-8, and build.ninja and compile_commands.json hold UTF-8 text. ...
  ```

  报出的路径是最近的、有 UTF-8 拼法的祖先目录。测试数据或文档的名字是无害的；
  源文件需要改名。
- 文本不是 UTF-8 的 `build.mcpp` 指令按其键名被拒绝
  （[30-build-mcpp.md](30-build-mcpp.md)）。

在 mcpp 2026.9.26.1 之前，这样的路径会让构建以 `internal: unhandled
exception: [json.exception.type_error.316]` 失败；在 Windows 上，每个非 ASCII
的工程路径或主目录都会这样失败，包括系统代码页能拼出的名字（mcpp#693）。
跳过 Windows ANSI 代码页之外的名字始于 mcpp#516。

### `reproducibility` —— 构建输入的固定程度（mcpp 2026.12.29.1+）

```toml
[build]
reproducibility = "strict"
```

| 级别 | 构建的输入 | 引擎的目录 |
|---|---|---|
| `"strict"` | 只取生态中的包与工具，各为 `mcpp.lock` 所记录的版本；警告即错误，`trim_paths` 开启，除非 profile 自行陈述 | 每一组完全相同的输入一个 |
| `"default"` | 生态优先；其他来源逐项报告 | 每个配置一个，随时间接续（[§2.9](#29-profilename--构建档案)） |
| `"relaxed"` | 同 `"default"` | 每个目标与 profile 只留最近一次构建使用的一个 |

`"strict"` 用于发布，以及重复一次发布的 CI：它以一个词表达 `--locked`、`--managed-only` 与 `--strict`；需要而没有
`mcpp.lock` 的构建被拒绝。`"relaxed"` 用于磁盘紧张的机器：把一个选项改回去时，另一取值编译过的内容需要重新编译。三级都不
改变编译什么，也不改变产物的位置：产物总在 `target/<目标>/<profile>/bin/`。

取值为下列中的第一个：`--reproducibility` 或 `MCPP_REPRODUCIBILITY`、本键、`~/.mcpp/config.toml` 的同名键、`"default"`。
其他词被拒绝，并指明写在哪里。`mcpp clean --keep-latest` 一次性地做 `"relaxed"` 在每次构建后所做的事。

### 2.3.1 `[build] accel` —— 本次构建面向的加速器

```toml
[build]
accel = "cuda12.8+{sm_80,sm_90f} ptx>=90"
```

这次构建面向哪些设备后端与体系结构。可被 `--accel` 为单次构建覆盖，
它与 `[toolchain]` 的关系和 `--target` 相同；`--no-accel` 显式请求不
要任何加速器，这正是从一个同时发布设备构建的包中选出纯 CPU 变体的
方式。

这个值会与所消费的任何预构建产物的 `accel` 字段比较，一次不要求任何
加速器的构建，会被任何产物满足。见
[42 —— 异构构建](42-heterogeneous-builds.md)。

### 2.4 `[lib]` —— 库根模块约定

```toml
[lib]
path = "src/capi/lua.cppm"    # Override the default lib-root location
```

默认约定：`src/<包名的最后一段>.cppm`（例如包名 `mcpplibs.cmdline` →
`src/cmdline.cppm`）。没有该文件、而构建程序生成了同名文件（`mcpp::generated`）的包，以生成的
文件为 lib root（mcpp 2026.12.26.1+）。
`path` 是这张表唯一的键；其他键像 `[build]` 中一样被报告（mcpp 2026.9.28.3+）。lib root 即
SPEC-008 的接口根，它对每一种消费方给出同一个陈述（mcpp 2026.10.11.1+）：它的模块及其以
`export import` 转出的模块，连同已启用特性加入的接口单元，是**公开模块**。导入该库的目标、
在 `[build-dependencies]` 中使用它的构建程序与 `mcpp pack` 读同一个集合；导出而不公开的模块
引起警告（SPEC-008 W3）。没有 lib root 的包不陈述接口，它导出的每个模块都是公开模块。

`[lib] path` 写出而不存在的路径，在本包的构建中是错误，在本包作为依赖时是警告。Form B
描述符以 `lib = "<path>"` 写出同一件事，与 `sources` 并列，相对于版本目录，`*/` 代表归档的
外层目录。

`[modules] exports`（Form B 描述符的 `modules = { ... }`）把公开模块列为断言：在本包的构建
中，未列出的公开模块是错误；`[modules] strict = true` 时，列出而不公开的名字也是错误。它不
选择接口根。

### 2.5 `[dependencies]`、`[dev-dependencies]`、`[build-dependencies]`

已移至 [05 —— 依赖与解析](05-dependencies.md)。

### 2.7 `[toolchain]` —— 工具链配置

```toml
[toolchain]
default = "gcc@16.1.0"

# Cross-compilation target override
[target.x86_64-linux-musl]
toolchain = "gcc@16.1.0"
linkage   = "static"
```

### 2.7.1 `[target.*]` —— 平台条件依赖与 flag

已移至 [22 —— 目标侧](22-target-side.md)。

### 2.7.3 `min_api_level` —— 产物必须能跑在多老的 OS 上

```toml
[target.aarch64-linux-android]
min_api_level = 24
```

Android 自己的术语是 **API level**，这里指的是其中的最小值——NDK 的
CMake 工具链文档里把 `ANDROID_PLATFORM` 记录为承载的那个量（「应用或
库支持的最低 API level」），对应 Gradle 的 `minSdk`。

**这是一个工程决定，不是工具链的属性。** 一个 NDK 服务于一段范围内的
level，所以命名 `android-ndk@<version>` 并不能钉住其中一个。

**它到达的是编译器，而不是身份。** 规范三元组始终是
`aarch64-linux-android`，它命名输出目录、`cfg(env = "android")` 与
打包后的 ABI 标签；level 被融合进传给编译器的那个三元组：

| | |
|---|---|
| 规范三元组 | `aarch64-linux-android` |
| clang 收到的 | `aarch64-unknown-linux-android24` |
| 构建指纹 | 携带这个 level |

指纹里带上它不是可选的：level 决定哪些 bionic 符号可见，所以两个
level 是两种 ABI，绝不能共享一个构建目录。

不设置是合法的，意味着使用 NDK 自己的默认值，也就是 `clang -target
aarch64-linux-android` 归一化后得到的那个值。

这与 `macos_deployment_target`（见上文）用的是同一套机制，两者各自用
自己平台的说法命名，而不是共用一个抽象。两者回答的是同一个问题：产物
必须能运行的最旧 OS 版本是哪个。

### 2.7.2 裸机（`os = none`）—— freestanding 目标

`riscv64-none-elf` 与 `riscv32-none-elf` 是底下没有操作系统的目标。
它们不需要按宿主区分的交叉工具链：clang 与 lld 本就是交叉编译器，所以
任何能安装 llvm 载荷的宿主都能产出它们。

本节是 manifest 参考。实战示例——脚手架搭建、运行、在目标上测试、
freestanding 标准库子集，以及编写一个板级支持包——都在
[40 —— 裸机与 freestanding 目标](40-baremetal.md)里。

```bash
mcpp build --target riscv64-none-elf
mcpp run   --target riscv64-none-elf     # via [target.<triple>].runner
```

**从一个板子包开始**

下面这些内容几乎不需要手写。一个板级支持包携带了 C 库、启动代码、
内存布局与模拟器，所以到达一个能启动的镜像的最短路径是：

```bash
mcpp new blinky --template riscv-virt-rt
cd blinky && mcpp run
```

生成的 manifest 不命名任何链接脚本、加载地址、libc 或模拟器——它完全
没有 `[target.*]` 小节。本节剩下的部分描述这样一个包供给了什么，这
正是在为一块没有这些的板子编写包时应当参照的内容。

**freestanding 目标上有哪些不同**

| | |
|---|---|
| 链接行 | `-nostdlib -nostartfiles -static`，不含任何 hosted 的东西——没有 crt 文件、没有动态链接器、没有 C++ 运行时。链接器以**绝对路径**寻址（`-fuse-ld=<payload>/bin/ld.lld`），因为 `-fuse-ld=lld` 经 `PATH` 解析，在任何前面装了 binutils 的机器上都会找到 GNU ld。 |
| ISA 旗标 | `-march` / `-mabi` / `-mcmodel` 取自目标表，所以仅凭 `--target <triple>` 就足以产出正确的对象文件。 |
| C 库 | **目标自己的那一份**，由 mcpp 从目标自己的行解析，方式与解析编译器完全相同——一个裸机工程不声明任何 libc，正如一个 hosted 工程不声明 glibc。它的头文件到达每一个翻译单元，它的目录在链接搜索路径上，所以一个板子包用裸名字（`-lc`、`-lcrt0-semihost`）从中选取。**哪些**对象、**哪份**链接脚本，仍是板子自己的决定。 |
| 异常与 RTTI | **关闭**，在包括依赖在内的每一个翻译单元上。这里没有展开器，也没有 `libc++abi`，所以没有任何东西能抛出；否则单是 `std::optional::value()` 就会拉进 `__cxa_throw` 以及另外三个未定义符号。它属于目标而不是工程的 `cxxflags`，因为 BMI 会记录它——一个带异常编译的依赖，无法被一个不带异常的单元 import。 |
| `import std` | **不可用。** `std` 是覆盖整个标准库的一个模块——包括线程、文件系统与 iostreams——所以没有一个子集能在没有操作系统的情况下构建出来。两个普通依赖取代了它：**板子包**包装目标的 C 库，**`std-freestanding`** 携带标准库里不需要操作系统的那些部分（实测为 libc++ 110 个头文件中的 103 个）。 |
| 入口点 | 只要有东西提供了 `crt0`，`int main()` 就能工作——一个板子包通常提供，这样固件的入口点就是一个普通的 `main`，它的返回值经由 semihosting 到达宿主。只有零 libc 的板子才需要一个显式目标，其 `main` 指向携带 `_start` 的文件。 |

**一份最小固件**

```toml
[package]
name    = "fw"
version = "0.1.0"

[build]
ldflags = ["-T", "/abs/path/to/link.ld"]

[targets.firmware]
kind = "bin"
main = "src/start.S"          # the entry lives in assembly, not in main()

[target.riscv64-none-elf]
runner = ["qemu-system-riscv64", "-machine", "virt", "-nographic",
          "-no-reboot", "-bios", "default", "-kernel"]
```

**`runner`——`mcpp run` 如何执行一个这台机器本身跑不了的东西**

一个裸机镜像的 ISA 不对，没有加载器，并期望独占整个地址空间；直接
执行它会得到「Exec format error」。`runner` 是站在它前面的那份 argv
模板。产物路径会被**追加**在后面，或者在模板包含 `{}` 时替换掉它。

mcpp 刻意**不附带任何默认 runner**。用哪个模拟器、哪个机器型号、哪种
固件模式，都是板子自己的事实——同一 ISA 上的两块板子可能需要不同的
argv（OpenSBI 启动用 `-bios default`，picolibc 镜像用 `-bios none
-semihosting`）——一个替某一块板子猜一个值的引擎，就是另一块板子必须
与之对抗的引擎。一个板级支持包通常会提供它。

由平台配置的目标在工程未声明 runner 时使用平台的 runner：`<arch>-openkal` 在每个系统上都由 `okrun` 运行
（2026.10.27.1+，[35](35-platforms.md)）。它的查找方式与声明的 runner 程序相同，并优先查找依赖图为本机构建的程序。

### 2.7.3 hosted 目标上的 `runner`（2026.9.2.1+）

`[target.<triple>].runner` 适用于每一个精确三元组，不只是裸机。一个
hosted 的交叉产物——在 x86_64 机器上构建的 `aarch64-linux-musl`——在
一些宿主上可执行（注册了 qemu-user 的 binfmt_misc），在另一些宿主上会
被拒绝并报 `Exec format error`，这两者哪个成立是机器的属性，不是
三元组的属性。mcpp 不预测它。它要么通过工程声明的 runner 执行产物，
要么尝试直接执行，并报告内核给出的答案。

```toml
[target.aarch64-linux-musl]
runner = ["qemu-aarch64-static"]
```

对 `mcpp run` 与 `mcpp test` 都适用的规则：

- **一个已声明的 runner 会被使用。** 它的第一个元素由 mcpp 定位：先在
  `[xlings.workspace]`（§2.13）下每个已声明载荷的 `bin/` 目录里找，再
  到 `PATH` 上找。`PATH` 上的一个裸名字会解析到一个 xvm shim，它回答
  的是当前 SubOS，而不是这个包；正是载荷查找，让一个 runner 能够命名
  工程自己声明的程序。
- **一个已声明但找不到或启动不了的 runner 是一个错误**，报告程序、
  搜索过的目录与 errno。这里没有回落到直接执行：用不同的解释器、不同
  的参数去运行这个产物，正是这个键存在要防止的那种失败。
- **没有 runner，内核拒绝这个产物：** `mcpp run` 报告这次拒绝与需要
  写的那个键，退出码 2。`mcpp test` 把每个测试都报告为未运行，理由
  只报一次，退出码 2（§2.7.3.1）。
- **`--no-runner`** 直接执行产物，忽略已声明的 runner。它陈述的是
  关于这台宿主的一个事实——这个三元组在这里是原生的——而 manifest
  没有轴可以承载这一点；一个 runner 为 x86_64 开发者写的工程，在
  aarch64 机器上依然可读。

通过 `[xlings.workspace]` 配置模拟器，是给 CI 作业、或构建在单一宿主
类别上的工程用的形式。索引里的 `qemu-user-aarch64` 只为 x86_64
Linux 构建，而这张表会在每个构建这个工程的宿主上配置，所以这个条目
要按平台分别写（§2.13）：

```toml
[xlings.workspace]
"xim:qemu-user-aarch64" = { linux = "" }   # present on Linux, any version

[target.aarch64-linux-musl]
runner = ["qemu-aarch64-static"]
```

一个宿主装不上的包是一个硬构建错误，所以一个没有按平台区分的条目，
会让这个工程在 macOS 与 Windows 上完全无法构建。而在这个包同样不
存在的 Linux/aarch64 宿主上，要传 `--no-runner`。

#### 2.7.3.1 `mcpp test` 与未运行的测试

一个这台宿主无法执行其产物的测试，既没有通过，也没有失败。`mcpp
test` 把它报告为**未运行**，在原因确定时打印一次，在摘要里重复原因
的第一行，退出码 2：

```
warning: this host cannot execute aarch64-linux-musl artifacts: Exec format error (error 8); declare [target.aarch64-linux-musl].runner, or pass --no-runner on a host that can
smoke ... not run
error: test result: NOT RUN. 0 passed; 0 failed; 1 not run (this host cannot execute aarch64-linux-musl artifacts: Exec format error (error 8); ...); finished in 0.41s (plan 0.02s · build 0.39s · run 0.00s)
```

退出码 1 保留原有含义——一个测试运行过并失败；0 意味着每个测试都
运行过并通过。`--message-format json` 在每条记录上携带
`"status":"not_run"` 与一个 `reason`，摘要记录上则是 `not_run` /
`not_run_reason`（见[50 —— 机器可读输出](50-machine-output.md)）。

#### 2.7.3.2 `sysroot` 与 `run_under`(2026.10.24.1+)

`[target.<三元组>]` 另有两个键,分别描述目标针对什么构建、产物在哪里执行:

```toml
[target.x86_64-linux-gnu]
sysroot = { path = "third_party/sysroot" }   # 或 "xim:glibc@2.39"、"glibc@system"、""

[target.aarch64-ios-sim]
runner    = ["simctl-run"]
run_under = ["remote-run", "team-mac", "--"]  # 到达产物执行所在的机器
```

`sysroot` 点名**目标基座**——预制的 C 库及其相邻的层——写作生态包、定位器、`{ path, provides }`
或 `""`;语义见 [20 —— 工具链](20-toolchains.md)。`run_under` 是到达**执行宿主**的 argv,组合在
runner 之前:`<run_under…> <runner…> <产物> <参数>`(Bazel 的 `--run_under`)。两个键也可以写在
`~/.mcpp/config.toml` 中作为本机的默认值,并可按调用以 `MCPP_TARGET_<三元组>_SYSROOT` /
`MCPP_TARGET_<三元组>_RUN_UNDER` 覆盖(`none` 表示清除,空值视为未设置)。全员以同一方式执行的团队
把 `run_under` 写在这里;混合环境的团队写在各自机器的 `config.toml` 中。`--no-runner` 同时去掉
runner 与 `run_under`。

经此到达的运行器收到 `MCPP_RUN_TRIPLE`、`MCPP_RUN_KIND`(`exe` / `bundle`)、`MCPP_RUN_MODE`
(`run` / `test`)、`MCPP_RUN_ID`、`MCPP_RUN_CLOSURE`(一份带版本的 JSON,列出产物、它随带的文件、本次运行的文件
(`run_files`,schema 2,2026.11.17.1+)与基座),
以及陈述了基座时的 `MCPP_SYSROOT`;其退出码即程序的退出码。

产物是否由本机运行,对每一行是同一个问题(SPEC-016 §6):它的执行系统是本机的系统,或者为它陈述了运行器或执行主机。
两者都没有的另一系统的产物在启动任何进程之前被拒绝,拒绝信息点名 `runner` 与 `run_under`。非 macOS 宿主上的 macOS 或
iOS 产物就是这样的产物,没有别的规则:运行器的 `hosts` 含本机时,它经该运行器运行*(mcpp 2026.11.19.1+;此前这样的行不论
声明了什么运行器都被拒绝)*。

#### 2.7.3.3 平台键（2026.10.27.1+）

`[target.<selector>]` 还以平台自己的键名选择并覆盖目标的**平台**（[35 —— 平台](35-platforms.md)）：

```toml
[target.'cfg(os = "openkal")']
platform = "openkal-platform@^0.24"           # a series, a version, { path = "…" }, or "none"

[target.'cfg(platform = "openkal")'.layers]
c-abi = { path = "../openkal-musl" }

[target.'cfg(platform = "openkal")']
runner = { cmd = ["okrun", "{}"], host = "same-arch", exclusive = false }
```

| 键 | 取值 |
|---|---|
| `platform` | 所选目标的平台包、`none`，或带 `path` / `git` 的表 |
| `layers.<layer>` | 提供 `c-abi`、`c++-abi`、`compiler-runtime` 或 `kernel-abi` 的包，或 `false` |
| `tools.<name>` | 为本机构建一个工具的包，或 `{ program = "<name>" }` |
| `link` | `driver`、`flags`、`start`、`script`、`inputs`、`exe`、`shared`、`seal` |
| `carrier` | `{ package, section, main }`：`--mode self-contained` 构建的程序 |
| `runner` | 一个 argv，或 `{ cmd, host, hosts, exclusive, requires, enabled, longlived }`：`host = "same-arch"` 只在产物架构的机器上运行它；不含 `cmd` 的表调整其下一层的 runner，如 `{ enabled = true }` 启用数据陈述 `enabled = false` 的 runner（2026.11.16.1）；`true` / `false` 即 `{ enabled = true / false }`（2026.11.17.1） |
| `runners.<name>` | 具名 runner 的同一种 argv 或表（表形式 2026.11.16.1） |

`cfg(platform = "<name>")` 按平台选择；`platform` 本身不能写在这样的选择器下。同样的键也从
`~/.mcpp/config.toml` 读取。平台包在 `[platform]` 下陈述它们，`[host] platform` 选择构建程序的平台。

### 2.8 `[features]` —— Feature

已移至 [06 —— Feature 与能力](06-features-and-capabilities.md)，连同
`provides` / `requires` 与 `[feature-deps.<name>]`。

### 2.8.3 `[scan_overrides."<glob>"]` —— 作者断言的扫描结果

默认的模块扫描器读取文本。一个单元的 `import` 或模块声明处于预处理条件之内时——例如 fmt 官方的
`src/fmt.cc` 把 `import std;` 保护在 `#ifdef FMT_IMPORT_STD` 之内——它的导入取自编译器的依赖扫描，在规划依赖图
时以该单元的编译词运行（2026.11.27.1+，见 §2.8.4）。当一个文件的 import 集合已知且稳定时，仍可以声明它，
而不是去扫描它：

```toml
[modules]
sources = ["src/**/*.cppm", "vendor/fmt.cc"]

[scan_overrides."vendor/fmt.cc"]
provides = ["fmt"]      # at most one provided module per unit
imports  = ["std"]
```

被这条 glob 匹配到的文件会跳过文本扫描；声明的单元直接进入模块图。
这条声明会在**每次构建时被审计**：编译器自己对这个文件做的 P1689
扫描（`.ddi` dyndep 输入）会与它比对，任何分歧都会让那条编译边失败，
并同时打印双方的结果——一条陈旧的声明无法悄悄污染这张图。一条不匹配
包内任何文件的 override glob 是一个错误。文件存在但本次构建不编译它们的
glob——feature 未启用，或被 `[target.<selector>.build]` 的 `!` 规则排除——
不是错误：这条声明为编译这些文件的构建描述它们（2026.11.10.1+，mcpp#902）。

xpkg 描述符（索引包）里也有同一个键：

```lua
mcpp = {
    sources  = { "*/src/fmt.cc" },
    cxxflags = { "-DFMT_IMPORT_STD" },
    scan_overrides = {
        ["*/src/fmt.cc"] = { provides = { "fmt" }, imports = { "std" } },
    },
}
```

要把这套「plan 与 ddi 对照」的审计扩展到**每一个**模块单元（不只是
override），在生成构建时设置 `MCPP_VERIFY_MODGRAPH=1`。

### 2.8.4 默认扫描器读到的东西

默认扫描器逐个读取源文件，不展开 `#include`。需要由它发现的 import 写在被扫描的
源文件本身；头文件中的 `import` 不为默认模块图增加导入边。

**什么是代码只读一次。** 注释与字符串、字符字面量（含原始字符串）的内容不是代码，数字分隔符（`1'000`）属于
数字；扫描器、构建的源文件接缝与从包的源文件读取模块名的函数由同一个读者判定（2026.11.27.1+）。原始字符串中的
`export module x;` 不声明任何模块。

**条件之内的 import 由编译器回答（2026.11.27.1+）。** 一个单元走 `#if`、`#ifdef` 或 `#ifndef` 的哪一个分支，
取决于工具链的预定义宏、目标、宏定义与它包含的头文件。`import` 或模块声明处于这样的条件之内时，该单元在规划
依赖图时由编译器扫描（GCC 的 `-fdeps-format=p1689r5`，Clang 的 `clang-scan-deps`），传入标准、整图的
`dialect_cxxflags`、目标的编译侧以及包的包含目录与编译词，命令与构建期扫描边所运行的相同。规划时不向 MSVC 请求
这种扫描，这样的单元在 MSVC 上以此原因被拒绝；头单元（`import <vector>;`）在任何位置都被拒绝。

扫描器为每个文件回答两个问题——这个单元提供什么、这个单元需要
什么——没有别的东西决定这两个答案。

**三种模块声明，它们是不同的产生式。**

```cpp
module M;          // implementation unit:      requires M, provides nothing
module M:part;     // implementation partition: provides M:part
module : private;  // private module fragment:  declares neither
```

第三种不是一个名字以冒号开头的分区。它在任何方向上都不贡献边，它之后
的内容仍然属于同一个单元。编译器是否实现了它，答案由编译器给出：
GCC 16.1 报告 `sorry, unimplemented: private module fragment`，mcpp
对此不做任何额外处理。

**一个模块扩展名文件不必提供一个模块。** 一个实现单元是 `.cppm` 里
合法的居民，`module_extensions` 说的是要**扫描**哪些文件，而不是每个
文件**是**什么。编译模式跟随扫描结果：一个提供模块的单元被当作接口
编译，并给它一个写出 BMI 的地方；一个不提供模块的单元被当作普通翻译
单元编译。因此两个编译器对同一个文件收到的是同一条指令——这在 mcpp
2026.9.9.1 之前并非如此：Clang 会从扩展名推断出 `c++-module` 并拒绝
这个文件，而 GCC 则会构建它。

**源码按 UTF-8 读取。** 一个 UTF-8 字节顺序标记会被消费掉，不算作
正文的一部分，这与每个编译器的处理方式相同，也是 MSVC 默认写出的
形式。一个 UTF-16 或 UTF-32 标记会被点名拒绝，而不是被误读。同一条
规则也适用于 `mcpp.toml`。

**一个源码不可能声明出来的名字会被拒绝。** 一个模块身份是一串由点
分隔的标识符，后面可以再跟一个 `:` 与另一串这样的序列。任何其它形式
都会在扫描阶段失败，而不会进入构建图——否则它会变成一个没有任何
东西会报告的 BMI 路径。

### 2.9 `[profile.<name>]` —— 构建档案

```toml
[profile.dist]
opt      = 3              # -O level (a number, or the string "s"/"z")
debug    = false          # -g;cl.exe 上为 /Z7;"lines":只含行表
lto      = true           # -flto; /GL + /LTCG on cl.exe (note: some packaged gcc builds ship without the LTO plugin)
strip    = true           # -s at link time
ndebug     = true         # 整个图的每个单元 -DNDEBUG(release/dist 默认开)
trim_paths = true         # 按单元的 -ffile-prefix-map(release/dist 默认开)
bmi_cutoff = "exact"      # "ignore-locations"(默认):只有行映射变化的 GCC BMI 被保留
split_debuginfo = "off"   # "unpacked":调试信息留在对象旁(dev/debug 默认)
dependency_debug = "lines" # 来自存储与 git 的依赖:true | false | "lines"(dev/debug 的默认)
# passthrough escape hatch (fixed keys, open values):
cflags   = ["-fno-plt"]
cxxflags = ["-fno-plt"]
ldflags  = []
dialect_cxxflags = ["-fsanitize=address"]   # every C++ unit of the graph and the std module (2026.11.27.1+)
```

**这些列表到达哪些单元（2026.11.27.1+）。** `cflags` 与 `cxxflags` 是根位置的词，与 `[build] cflags`、`cxxflags`
相同：它们到达构建的根——根包与被选中的成员——的单元。作为所选内容的依赖被编译的成员或 `path` 依赖不收到它们，
因此 `mcpp build -p app --profile small` 编译 `app` 所依赖的库时不带它们，`--workspace` 时带上。`opt`、`debug`、
`ndebug` 与 `ldflags` 到达整张图。必须对每个单元一致的词——检测器、体积 profile 的
`-fno-asynchronous-unwind-tables`——写进 `dialect_cxxflags`：它与 `[build] dialect_cxxflags` 含义相同（标准库模块、
扫描与每个 C++ 单元），追加在其后；工作空间的 profile 同样接受。写它的清单陈述 `mcpp = ">=2026.11.27.1"`：更早的
mcpp 报告这个键并忽略它。C 单元没有这样的键：C++ 图因 BMI 与标准库模块而必须方言一致，C 单元之间没有这种约束。
profile 中不存在的键被报告并忽略。

**标志列表的顺序。** `cflags`、`cxxflags` 与 `ldflags` 各自按 `[build]` 的、profile 的、`[target.<selector>.build]` 的
顺序进入命令：编译器或链接器取两个词中后者时，目标块的生效（2026.11.16.1 实测）。

**cl.exe 上的调试信息（2026.11.7.1+）。**`debug = true` 以 `/Z7` 编译：每个对象携带自己的调试信息。
`/Zi` 与 `/ZI` 把全部编译的调试信息经由 mspdbsrv.exe 写入同一个 PDB；该服务在启动它的编译结束后继续存在，
并随那个编译的进程单元一同结束。包的标志中的 `/Zi`、`/ZI`、`/FS` 在编译开始前被拒绝。

在 MSVC ABI 上，cl.exe 与 clang 相同：profile 有调试信息时，链接器把程序或共享库的调试信息写入它旁边的程序数据库
`<名>.pdb`（2026.12.29.1+；此前链接不保留，调试器给不出函数名）。程序中只记录文件名，不含目录。优化的 profile 写出
`/OPT:REF,ICF`（`/DEBUG` 会关闭它），任何 profile 都不作增量链接。工程自己的 `ldflags` 含 `/DEBUG` 或 `/PDB:` 时由工程决定。
`mcpp pack` 不携带数据库；`--debug-symbols <dir>` 把它保留在该目录。

- 选择与默认值：一条裸的 `mcpp build` 使用 **`dev`** profile
  （`-O0 -g`）——这是主流约定（参见 Cargo/Meson/CMake/Zig/Bazel）。
  **Release 需要显式选择：**`mcpp build --release`（简写）或
  `--profile release`。`--dev` 是 dev 的显式简写。`mcpp test
  --profile <name>` 同样适用（在该 profile 下构建被测代码及测试
  二进制）。
- **按工程的默认值**——`[build].default-profile = "<name>"`（别名：
  `profile`）在没有传入旗标时设置这个工程自己的默认值。典型用法是一个
  默认就该优化构建的工具或库：`[build] default-profile = "release"`。
  优先级：`--profile`/`--release`/`--dev` 旗标 **>**
  `[build].default-profile` **>** 全局默认 `dev`。（一个默认走 dev
  的工程，在产出可分发物时应传 `--release`。）
- 内置 profile：`release`（-O2）/ `dev`、`debug`（-O0 -g）/ `dist`
  （-O3 + strip；**默认不启用 LTO**）。`[profile.<内置名>]` 可以整体
  覆盖一个内置定义。`debug` 是 `dev` 的另一种写法，两者是同一个目录，工程自己写有 `[profile.debug]` 时除外。既不是内置
  也不由工程写出的名字被拒绝，并给出最接近的名字（2026.12.29.1+；此前 `--profile relase` 以 `release` 的旋钮构建）。
- **`dependency_debug`（2026.11.21.1+）** 陈述来自包存储与 git 的依赖的调试信息：`true`（与 profile 的 `debug` 相同）、
  `false`（不带）、`"lines"`（只带行表：GCC 的 `-g1`、Clang 的 `-gline-tables-only`，由工具链行给出）。省略时，`dev`
  与 `debug` 在其 `debug` 打开时取 `"lines"`，其余 profile 取其 `debug`。工作空间的成员与路径依赖保持 profile 的
  `debug`。经由依赖的回溯仍给出文件与行号；在只依赖 mtest 的工程上实测，测试程序由 43.7 MB 降为 8.3 MB，构建由
  15.9 s 降为 7.2 s。标志进入依赖的配置，因此每种取值在缓存中各有条目（[SPEC-004 §9](../specs/manifest-semantics.md)
  第 20 项）。
- **`bmi_cutoff`(2026.11.17.2+)** 规定导入者何时跟随模块的接口
  ([SPEC-018](../specs/module-rebuilds.md))。所导入的 BMI 变化时,导入者重新编译。GCC 下,在
  其后没有已记录实体的位置插入一行,只改变 BMI 的行映射;默认值 `"ignore-locations"` 保留
  原 BMI,导入者不编译。此后它们的诊断、调试信息与覆盖率给出该模块此前的行号,直到因别的
  原因重新编译,构建以一行说明。`"exact"` 使其编译;`MCPP_BMI_CUTOFF=exact` 只对一次运行
  生效,并移除此前保留的 BMI。profile 带调试信息时 `mcpp pack` 使用 `exact`。把行号读入程序
  的 BMI(模板体内的 `__builtin_LINE()`、`std::source_location::current()`)与以
  `-fcontracts` 编译的图,在两种取值下都按确切内容比较。Clang 的 BMI 没有这样的部分,该键对它
  无效。
- **`ndebug` 与 `trim_paths`(2026.10.24.1+)** 跟随业界惯例:`release` 与 `dist` 默认开启,
  `dev`、`debug` 以及未陈述它们的自定义 profile 默认关闭。`ndebug` 为每个单元定义 `NDEBUG`,
  `assert` 因此不再展开,与 CMake 的 Release、Meson 的 `b_ndebug=if-release` 相同。`trim_paths`
  把产物会携带的每个绝对前缀——`__FILE__`、`std::source_location`、断言消息与调试信息中的——
  映射为它所代表的东西:每个包的源码映射为 `<name>@<version>/…`(根包同样如此,报告读作
  `app@1.2.0/src/main.cpp`),存储、home、构建目录、工具链与 sysroot 分别映射为 `/mcpp/store`、
  `/mcpp/home`、`/mcpp/build`、`/mcpp/toolchain` 与 `/mcpp/sysroot`。同一棵树的两个检出因此嵌入
  相同的路径。一个单元的映射只含固定根与它所属包的依赖闭包中各包的根,所以无论构建选择哪些工作空间成员,
  依赖的命令行都相同(2026.10.26.2+)。它作用于 `build`、`run`、`pack` 与 `mcpp test` 编译的代码,测试程序自己的文件除外:测试二进制
  在构建处运行,且常借 `__FILE__` 找到它的夹具;被测试的代码就是发布的代码,因此 `mcpp build` 与 `mcpp test`
  是同一配置(2026.11.8.1+;此前发布类 profile 的测试是单独的配置,会把整个图再编译一遍)。带调试信息的构建还在输出旁写出 `source-map.gdbinit` 与 `source-map.lldbinit`,
  供调试器把路径映射回来。cl.exe 没有文档化的等价开关,构建会报告一次。在 profile 下写
  `ndebug = false` 或 `trim_paths = false` 可保留以前的产物;升级后第一次发布档构建会提示一次。
- **调试信息(2026.10.31.3+)。** 带调试信息、目标为 ELF 时(Linux、交叉 Linux 目标、ok 映像),
  在工具链构建时支持的前提下,编译与链接都压缩调试信息(`-gz=zlib`;ok 映像的 `ld.lld` 链接为
  `--compress-debug-sections=zlib`)。是否支持询问一次并缓存(LLVM 工具链经其驱动实际运行的 `ld.lld` 做一次压缩链接,GCC 问其驱动):链接器不含 zlib 的 Windows 主机
  保持不压缩。
  `split_debuginfo = "unpacked"` 是 `dev` 与 `debug` 的默认值:在构建目录中编译的单元——本工程、其工作空间成员
  以及 `path`、`git` 依赖的单元——的调试信息留在对象旁(`-gsplit-dwarf`),每个程序只携带指向它们的骨架,
  测试程序因此不再复制其闭包的调试信息。索引包的单元保留在对象内:它们的对象进入构建缓存,由其他工程取用。
  它只在 `trim_paths` 关闭时生效,因为调试器经骨架所记的构建目录查找单元的 `.dwo`。`"off"` 把全部调试信息
  留在产物中。Mach-O(debug map)、PDB、MinGW、WebAssembly 与裸机目标不变。在包的 flags 中写 `-gz=none`
  可关闭压缩。
- **`debug = "lines"`(2026.11.13.1+)** 只保留行表:GCC 为 `-g1`,clang 即 `-gline-tables-only`。回溯、sanitizer 报告与
  性能分析器仍给出文件与行号;调试器看不到变量与类型。闭包大的测试程序只有 `debug = true` 时的一部分大小,这正是 CI 与全量测试的
  profile 所需(见 [08 —— 测试构建的体积](08-testing.md#测试构建的体积))。cl.exe 没有低于 `/Z7` 的级别,`"lines"` 在其上以 `/Z7`
  编译。其他字符串被拒绝。
- **每个 profile 拥有自己的目录。** 产物位于 `target/<目标>/<profile>/bin/`，由 profile 与目标的名字决定，与旋钮无关
  （2026.12.29.1+）。引擎自己的目录 `target/.build/<键>/` 对每一组旋钮各有一个，因此在 profile 之间切换是增量的，不是一次
  完整重建；磁盘开销随实际用到的 profile 数量而增长。
- **一个配置在时间上只占一个目录(2026.10.31.3+)。** 指纹中开发者在其间切换的部分——编译器族、目标、
  标准库族、语言标准、配置级选项与所陈述的基座——是目录的谱系;编译器版本、mcpp 版本、std 模块与基座的内容
  随时间演进。
  同一谱系的新指纹接管该谱系最近使用的目录,由 ninja 重建命令变化的边:编译选项不变的 mcpp 升级之后,
  没有单元被重新编译。编译器构建不同、或基于基座的其他内容构建的前驱则被删除(其中的对象不可复用)。只向运行的程序提供内容的包
  (图形驱动、环境变量)在安装后不改变基座(2026.12.26.1+)。同一版本重新打包的载荷(索引条目的 `revision`)在同一路径下是另一组
  文件:目录被清空,`Replaced` 一行写出该载荷(2026.12.26.1+)。构建或测试成功后,每天至多一次,
  删除 `[build] keep_days` 天(config.toml;默认 3,`0` 全部保留)内没有配置使用过的目录。在保留的目录中，
  同一窗口删除没有构建记录写明的选择计划，以及没有计划使用的包实例（2026.12.29.1+）。
- **`[build] target_budget` 限定 `target/` 的大小(2026.11.8.1+)。** 在 `mcpp.toml`(或 config.toml)
  中写 `target_budget = "20GiB"` 这样的大小:每次构建或测试后,若 `target/` 超过该大小,没有任何配置
  记录为当前的目录不论年龄一律删除;仍在使用的目录依然超过预算时,构建给出警告并列出最大的三个。
  仍在使用的目录不会被删除(mcpp#874)。

### 2.10 `[build] cache` —— 依赖的全局构建缓存

从索引取得的依赖，其编译产物会跨工程缓存在
`$MCPP_HOME/build-cache/v1/` 下。一个依赖的产物不依赖于谁在消费它，
所以两个工具链、profile 与依赖版本都相同的工程会复用同一个条目。

```toml
[build]
cache = "global"   # "global" (default) | "local" | "off"
```

| 模式 | 读缓存 | 写缓存 | 先清空构建目录 |
|---|---|---|---|
| `global`（默认） | 是 | 是 | 否 |
| `local` | 否 | 否 | 否 |
| `off` | 否 | 否 | 是 |

`local` 让每个依赖都在这个工程自己的 `target/` 里构建——用于在排查
某个问题时排除缓存因素，也用于给 CI 一条不共享的基线。宿主工具在每种模式下都留在共享存储中：工具按它的源码与宿主
寻址，一个条目服务构建它的每个工程；`local` 作用于工具的构建所编译的依赖。`off` 还会额外
清空这次构建的 `target/.build/<key>/` 以获得一次冷构建；
`--no-cache` 是它的一个已废弃别名。

优先级：`--cache <mode>` **>** `MCPP_BUILD_CACHE` **>**
`[build] cache` **>** `global`。一个无法识别的取值会被报告（`--strict`
下是错误），而不是静默回落到 `global`。

条目以构建它的源码命名 *(2026.11.19.1+)*：索引包以 `name@version`，`git` 依赖以解析得到的提交，
`path` 依赖以其源码树内容的摘要，在 `mcpp cache list` 中写作 `<version>+path.<摘要>`。摘要覆盖依赖根目录下
每个文件的相对路径与内容，不含 `target/`、`.git/`、`.mcpp/`、`compile_commands.json` 与含自己 `mcpp.toml`
的子目录。依赖的清单写明的源文件与头文件目录不论位于何处都在其中，例如 `../shared/*.cpp` *(2026.12.29.1+)*；这些头文件目录
之下指向目录的链接也随之进入 *(2026.12.29.2+)*，包中其他位置的链接不进入：编译读取了没有名字覆盖的文件时，条目不写入，`-v`
指出该文件。两个经 `path` 使用同一个库的工程、一次 clean 之后的构建、以及恢复 `$MCPP_HOME/build-cache` 的
CI 运行，只要库的源码相同就复用同一个条目，与源码树检出在哪里无关；一次修改是一个新键。条目记录使用它的每一棵树
*(2026.11.27.1+)*：写入或命中条目的树被加入记录。一棵被编辑的树写入或命中新摘要的条目时，从同一个包在先前摘要下的条目中
撤下自己，记录为空的条目被删除；另一棵树仍在使用的条目保留。2026.11.27.1 之前条目只记录写入它的那一棵树，一个检出中的
编辑会删除另一个检出的计划仍然指向的条目（mcpp#1025）。`path` 依赖的条目在写入前重新读取源码树，编译期间改变了的树不写入。条目只含它的包
自己的单元 *(2026.11.20.1+)*：位于依赖树中嵌套的另一个包之下的单元属于那个包——位于仓库之下、成员的构建程序
导入仓库自身包的 workspace，其成员的单元仍属于成员，在原处构建。2026.11.19.1 下依赖的条目收入了这些单元，
自干净的 target 目录构建时把一个成员的目标文件链接进了另一个成员（mcpp#979）。

**不会**被缓存的：工程自己的树，即正在编辑的那些——根包、workspace 成员，以及位于工程目录之下（或构建程序、
宿主工具所服务的那次构建的目录之下）的任何包。2026.11.19.1 之前，`path` 与 `git` 依赖不论层级多深都不缓存
（mcpp#974）。

构建程序 import 的库遵循同一条规则（2026.10.11.1+）：引擎接口（`mcpp.core`）、索引包与以名字识别的 `git`、
`path` 依赖保存在全局缓存中，工程自己的包在 `target/.build-mcpp/host/` 下的构建程序图中编译。
`--cache local` 与 `--cache off` 把它们全部保存在工程内。见[30 — 构建程序图](30-build-mcpp.md)。

查看与回收：

```
mcpp cache dir                      # where the cache lives
mcpp cache list [--json]            # entries, sizes, last use
mcpp cache stats                    # what the cache holds, by kind, and what it occupies
mcpp cache info <pkg>@<ver>         # one entry, including the key inputs it was built with
mcpp cache verify                   # every entry's file list against the disk
mcpp cache gc                       # collect now, by config.toml's [cache] limits
mcpp cache gc --max-size 5GiB       # ...or to this size, the least recently used first
mcpp cache gc --older-than 30d      # ...or by how long since they were last used
mcpp cache clean [--deps|--std|--tools|--all|--legacy]
```

磁盘上的条目布局是版本化的。一个改变了它的 mcpp 发布版，会一次性
淘汰每一个旧条目，所以这样一次升级之后的第一次构建，会重建它的依赖
并重新填充缓存——不需要手动清理任何东西。2026.8.3.4 做的正是这件事：
一个条目的对象路径现在相对**包**寻址，而不再相对最先填充这个条目的
那个工程的构建目录。`mcpp cache verify` 还会额外报告任何记录的地址
逃出了自身范围的条目，使这类复发情况可以离线审计。

### 2.11 `[runtime]` —— provider-neutral 运行时契约

```toml
[runtime]
requirements = [
  { kind = "capability", value = "display.present", phase = "run", required = true,
    discovery = "rpath-of-dispatch" },
  { kind = "soname", value = "libwidget.so.1", phase = "link", required = false },
]
provides = ["display.present"]
artifacts = [
  { role = "library", path = "runtime/libwidget.so.1", provenance = "payload", abi = "elf-x86_64", digest = "sha256:...", host_fingerprint = "host-1" },
]

# Platform-neutral LinkIntent. Paths are relative to this package root.
libraries                = ["widget"]
link_library_dirs        = ["lib"]
transitive_needed_dirs   = ["runtime/closure"]
runtime_search_dirs      = ["runtime"]
frameworks               = ["WindowKit"]
deploy = [
    "bin/widget.dll",                                          # 放在程序旁
    { from = "share/vulkan/icd.d/**", to = "vulkan/icd.d" },   # 一棵目录，保持结构
    { from = "tools/widget.conf", name = "app.conf" },         # 改名
]

# Use an exact canonical identity when multiple providers exist.
[runtime."display.present"]
provider = "acme.widget-runtime@2.0.0"
```

这张表里一个不受支持的键会**被报告并被忽略**，消息会列出它核对过的
那些键。一个 `[runtime.<capability>]` 子表是一处提供者覆盖，不是一个
键，所以不会被扫入。同样的规则适用于 `[target.<predicate>.runtime]`，
它的词汇是 `libraries`、`link_library_dirs`、`frameworks`（mcpp 2026.9.12.3+）与
`runtime_search_dirs`（mcpp 2026.12.26.1+）（[22 —— 目标侧](22-target-side.md)）。那张表上的
`runtime_search_dirs` 排在顶层列表之前搜索，是该目标自己的运行时目录，含两种 C++ 标准库的库包就这样写出
（[12](12-binary-distribution.md)）。那张表上的
`frameworks` 会追加在顶层列表之后，只在 Mach-O 各行上渲染
`-framework <name>`，在其它行上什么都不渲染——这是一份 manifest 在
某个 framework 只存在于 iOS 而不存在于 macOS（或反过来）时要用的键：

```toml
[runtime]
frameworks = ["Foundation", "CoreGraphics"]

[target.macos.runtime]
frameworks = ["AppKit"]

[target.'cfg(os = "ios")'.runtime]
frameworks = ["UIKit"]
```

`requirements` 记录一个非空的 `kind`/`value`，一个 `link` 或 `run`
阶段，以及这条要求是否强制（`required` 默认 `true`）。

`discovery` 是可选的，说明**加载器如何找到**满足这条要求的东西——
例如 `rpath-of-dispatch`、`json-dir`、`glvnd-dispatch`。它是**被
声明的，从不被推断**：一个能力用哪种机制是提供者的属性，会在 mcpp
不知情的情况下改变，所以 mcpp 只是携带这个值，把一个未声明的情形
报告为 `unknown`，而不是去猜。之所以专门设一个字段，是因为这些机制
彼此不可互换——一种可能是烘焙进某个 dispatch 库里的搜索路径，另一种
可能是一个持有*绝对*路径的 JSON 文件，「把这个目录整体拷过去」能
满足一种，满足不了另一种。`mcpp pack` 把它写进 bundle 的
`HOST-REQUIREMENTS`，`mcpp publish` 把它投影进描述符，两者出自同一份
推导。可选要求仍然保留可见的来历信息，但不会成为硬性的 ABI 或 doctor
输入。一条显式写成相对文件路径的 `libraries` 条目，相对声明它的包根
目录解析；一个裸的逻辑名字仍然是一个按平台拼写的库名。`artifacts`
要求 `role`、`path` 与 `provenance`；`abi`、`digest` 与
`host_fingerprint` 是可选的佐证。是解析器而不是描述符，给每一条要求
打上确切的请求方 PackageId，给每一个产物打上确切的声明提供方
PackageId，包括命名空间、版本与来源/索引出处。因此一份描述符无法
冒充另一个包，`alpha.backend` 永远不会被折叠进 `beta.backend`。

只有 `provides` 会创建一个由描述符拥有的提供者事实。仅仅要求一项
能力，永远不会让请求方成为它自己的提供者。一个显式的
`[runtime.<capability>] provider=` 覆盖接受一个规范的
`namespace.name@version`（或一个无歧义的兼容拼法）；缺失、或短名字
有歧义的提供者是硬错误。已被 xlings SubOS 选定的提供者/产物事实，
优先于描述符的回落值。xlings/xim 拥有图形栈、驱动、ICD、WSL 与宿主
出处的选择权；mcpp 只记录并消费那个通用结果，从不探测 GPU 硬件。

Link intent 把各个发现阶段分开处理：

| 字段 | ELF | Mach-O | PE/Windows |
|---|---|---|---|
| `link_library_dirs` | `-L` | `-L` | `-L` 或 `/LIBPATH:` |
| `transitive_needed_dirs` | `-Wl,-rpath-link` | 无旗标 | 无旗标 |
| `runtime_search_dirs` | 仅 RUNPATH/rpath，从不是 `-L` | 仅 rpath | 无旗标；链接之后，程序从这些目录导入的 DLL 被放到程序旁 *(2026.9.26.2+)* |
| `frameworks` | 无旗标 | `-framework` | 无旗标 |
| `deploy_files` | 拷贝边 | 拷贝边 | 拷贝到输出旁边；从不是链接器旗标 |
| `deploy` *（2026.9.12.2+）* | 拷贝边，进 `bin/<to>/` | 拷贝边，进 `bin/<to>/` | 拷贝边，进 `bin/<to>/`；从不是链接器旗标 |

**链接读取的文件就是加载器加载的文件** *（2026.11.27.1+）*。ELF 镜像链接之后，mcpp 按加载器的方式在镜像的搜索路径上
解析它指名的每个 `DT_NEEDED`，并与链接为该名字读取的共享对象比较；后者由链接记录（`--dependency-file`，由 ninja
保存）。两者先按对象比较（任何拼写下的同一个文件），再按内容比较。加载器以另一个文件回答的名字以 `[runtime-closure]`
拒绝：

```
error: libz.so.1 is linked from one file and loaded from another
         linked  /usr/lib/x86_64-linux-gnu/libz.so.1
         loaded  ~/.mcpp/registry/data/xpkgs/xim-x-zlib/1.3.1/lib/libz.so.1
       help: state the package that provides it rather than a directory that holds a copy, or remove the directory from the link
```

ELF 上运行时搜索的顺序 *（2026.12.12.1+）*：先是产物自己的目录（`$ORIGIN`，作为共享库构建的依赖部署在程序旁），
再是各包在 `runtime_search_dirs` 中发布的目录，最后是 SubOS 库视图。因此，一个 farm 即使带有与程序旁部署的库同名的
SONAME（例如 GL farm 为自己的成员保存的 `libX11.so.6`，而 GLFW 程序链接的是另一份 `libX11`），也不会替它回答加载器，
链接读取的文件就是加载器加载的文件。

没有任何文件回答的名字以同一个标记拒绝。这项核对适用于构建所校验的每个镜像——程序、共享库、测试与宿主工具——构建
所绑定的 C 库自己的库除外；判定随镜像的判定一起保存，没有变化的镜像不再比较。在 `MCPP_ALLOW_HOST_LIBS` 下，链接
经同意读取宿主目录，差异报告为无法判定而不是拒绝。此前一个以宿主的库副本链接的镜像，在运行时加载的是 store 中的
副本，没有任何诊断（mcpp#537）。

`deploy` 列出包的运行时文件：程序运行时从自己所在目录读取的文件。读取固定子目录的加载器需要它们在那里：
macOS 上的 Vulkan loader 从 `<可执行文件目录>/vulkan/icd.d` 读取驱动 manifest。条目是一个字符串或一张表
*（字符串形式、通配符与 `name`：2026.11.17.1+）*：

| 字段 | 含义 |
|---|---|
| `from` | 相对声明它的包的根；可以是引擎唯一的通配符方言（`*`、`**`、`?`、`{a,b}`），与 `sources`、`[pack] include` 相同 |
| `to` | 目的地目录，相对程序所在目录；缺省的 `"."` 即该目录 |
| `name` | 目的地的文件名；此时 `from` 必须恰好匹配一个文件 |

字符串即 `{ from = <字符串> }`。`from` 匹配到的文件放在 `to` 下，路径取它相对于通配符固定目录（第一个通配符之前的
目录）的部分：`share/vulkan/icd.d/**` 保持 `share/vulkan/icd.d` 之下的结构；字面路径的固定目录是它的上级目录，所以落在
`to` 本身。通配符没有匹配到文件，或 `name` 的 `from` 匹配到多个文件，是错误，并指出包与条目。字面路径在规划时可以不存在，
因为构建程序可能生成它。通配符在每次规划构建时对包内的文件展开；不再匹配的文件从程序旁移除。`from`、`to` 与 `name`
在每个宿主上都以 `/` 分隔，都不能是绝对路径、不能命名驱动器、不能含有空、`.` 或 `..` 组成部分；不满足的条目被拒绝，
拒绝信息指出它的序号。`deploy_files = [x]` 即 `deploy = [x]`，是字符串形式较早的拼写；新清单写 `deploy`。两个或更多
来源指向同一个目的地会合并为一次拷贝，字节相同则放置（mcpp#723）；
不同则在施工时失败，点名每一个来源与该目的地。一个文件名出现在两个
不同目录下不算冲突。发布到索引的包只有声明 `mcpp = ">=2026.11.17.1"` 时才能使用字符串形式、通配符或 `name`：
更早的 mcpp 对 `deploy` 中的字符串报 `must be a table`，对条目中的未知键报错。`mcpp pack` 把
这两个键指向的文件，以打包出的可执行文件为参照，拷贝到同样的相对
路径。

对于一批兼容性字段，`library_dirs` 只映射到运行时搜索，`dlopen_libs`
映射到必需的运行期 soname 要求，`capabilities` 映射到必需的运行期
能力要求。这些遗留字段都不创建提供者。

`runtime_search_dirs` 有一个构建程序形态，用于一个只有 build.mcpp 才能定位的
目录（一个 vcpkg 前缀的 `bin/`、一个 Qt SDK 的 `bin/`、一个 `prepare` action
填充的目录）：`mcpp::runtime_search_dir(dir)`（protocol 12；
[30 —— 构建程序](30-build-mcpp.md)），直接并入的就是这一个字段——不是上面
那个不再获得新指令的遗留字段 `library_dirs`。这个目录在该程序运行时不必
存在；一个 `prepare` action 可能在构建期之后才把它填充起来。

PE 映像没有运行路径，所以在 Windows 上运行时搜索目录服务于 `mcpp run`（把它放进
`PATH`）与 `mcpp pack`（暂存闭包）。自 2026.9.26.2 起，计划中带运行时搜索目录的
PE 程序在链接之后多一条边 `mcpp place-dlls`：它按 `mcpp pack` 的方式读取程序的
导入闭包，把程序直接或经另一个 DLL 间接导入、且在这些目录之一中解析到的每个 DLL
放到程序旁。系统 DLL 与 API set 从不复制，副本只在字节不同时写入，某个 DLL 在
其目录中被替换后，下一次构建会再次放置它。于是从构建目录直接启动的程序能找到
它们，与 vcpkg 的 applocal 步骤或 CMake 的 `$<TARGET_RUNTIME_DLLS>` 之后相同。两个
目录提供同一个名字时，放置按搜索顺序的第一个，并以一条说明指出两者。

`target/.build/<key>/resolution.json` schema 2 存储 RuntimeBinding、
规范化后的要求/提供者/产物、LinkIntent、平台发现机制与链接后判定。
`mcpp why runtime` 是对最新存储文件的一个纯粹解读器：它既不会重新
解析 manifest，也不会启动一次图形/硬件探测。当被选中的宿主提供者
自身需要重新诊断时，用 `xlings doctor`。

每个产物还携带一个仅从路径计算出的 `identity` 判定：

| `identity` | 含义 |
|---|---|
| `ok` | 声明的路径（经符号链接）解析到声明的版本 |
| `mismatch` | 它解析到了别处——**绑定已过期**，某次更晚的安装重新指向了它 |
| `missing` | 已声明，但那个路径上什么都没有 |
| `unverified` | 声明时没有给出可供核对的版本 |

这正是 mcpp 已经在对私有 libc 应用的那条规则（`glibc@2.44` 解析到
那一份载荷；过期或缺失是错误，绝不是「随便一个装着的、看起来能用的
版本」）的推广。它不需要知道这个产物是做什么的。`unverified` 刻意
不等于 `ok`：一个已解析、背后却没有产物的提供者尚未被核对过，
`mcpp why runtime` 会说
`(not declared by the environment — nothing to verify)`，
而不是 `(none)`。

能力名使用分层的小写 `domain.sub.role`（例如 `display.present`）与
前缀式的 `abi:<name>`（例如参与工具链 ABI 强制检查的 `abi:glibc`）。

### 2.12 `[package] platforms` —— 平台声明

```toml
[package]
platforms = ["linux", "macos", "windows", "ios", "android", "emscripten"]
```

声明这个包支持的平台（一条 CI 矩阵提示，经 `mcpp why` 展示）。词汇由
mcpp（拥有 target/triple 体系的一方）固定：
`linux | macos | windows | ios | android | emscripten | openkal | freebsd`
（mcpp 2026.9.12.3+；`ios`、`android` 与 `emscripten` 是这套此前只有
`linux | macos | windows` 的词汇新增的成员，`freebsd` 自 2026.11.10.1 起是其成员）；未知取值会产生警告，
`--strict` 下是错误。

一个平台名就是目标三元组的 `os`，除非一个自己命名了平台的 `env`
优先。Android 各行的 `os = "linux"`、`env = "android"`，所以这份
列表里的 `linux` 不覆盖它们——一个服务 Android 的包要额外写出
`android`。Web 这一行保留自己的 `os` 单词 `emscripten`，与
`cfg(...)` 选择器语法用的是同一个词；没有 `web` 这种拼法。

`mcpp pack` 在一个库目标上，会拿这条声明与它实际产出的那些腿核对，
因为这是第一个有证据可供核对的时刻：

| 情形 | 结果 |
|---|---|
| 某条腿为一个这里没列出的平台打了包 | 警告——manifest 否认了一个这个包明显在服务的平台 |
| 一个列出的平台没有对应的腿，**并且这台宿主本可以构建出一份** | 警告——那里的消费者会解析到这个包，却找不到产物 |
| 一个列出的平台没有对应的腿，但这台宿主构建不出那个平台的产物 | **无声** |

第三行正是这项检查之所以可用的原因。正常的发布流程是在 CI 里为每个
平台各跑一次 `mcpp pack`，所以一台 Linux runner 从不会产出一条
macOS 的腿——如果对此发出警告，会在每个跨平台包的每一次运行上触发，
而一条总是触发的警告会掩盖真正要紧的那一条。「这台宿主本可以构建」
指的是与 `--target` 回答的同一个问题（docs/08 §7.4）。

两者都只是警告，从不是错误：覆盖度是发布纪律的一部分，能判断它的人
是在看发布本身，而不是在看这一次构建。

### 2.12b `[package] accelerators` —— 加速器声明

```toml
[package]
accelerators = ["cuda", "rocm"]
```

声明这个包支持的加速器后端。与 `platforms` 对称：一条意图陈述与一条
CI 矩阵提示，经 `mcpp why` 展示，从不是一道闸。

它与产物的 `accel` 字段刻意区分开。声明是手写的，可以是愿景；`accel`
是从产出某个二进制的那次构建里实测得到的，也是消费者被拒绝时所对照
的那个值。见[42 —— 异构构建](42-heterogeneous-builds.md)。

### 2.13 `[xlings]` —— 工程的环境

已移至 [23 —— 工程的环境](23-the-project-environment.md)。

### 2.14 依赖产出的 host 工具

已移至 [30 —— build.mcpp](30-build-mcpp.md)。

### 2.15 `[resources]` —— 编译进产物的元数据与资产（2026.8.7.1+）

一个 exe 图标，以及 Windows 在文件属性对话框里展示的版本元数据，在
`mcpp.toml` 里不过是一条路径，别无其它：

```toml
[resources]
icon = "assets/app.ico"
```

这就是常见情形的全部。`FILEVERSION`、`ProductName`、
`FileDescription`、`CompanyName` 与 `LegalCopyright` 全都从
`[package]` 取默认值，资源脚本由 mcpp 自动生成。

| 键 | 类型 | 含义 |
|---|---|---|
| `icon` | 路径 | 作为应用图标嵌入（资源序号 1） |
| `files` | 路径列表 | 自行编写的 `.rc` 脚本，会被编译并**追踪**为构建输入 |
| `extra-inputs` | 路径列表 | `.rc` 扫描器看不见的输入（见下） |
| `version-info` | 布尔值 | `false` 退出自动生成版本资源 |
| `[resources.version-info]` | 表 | `company`、`product`、`description`、`copyright`、`original-filename`、`internal-name` |

**只有程序由 Windows 运行的目标会*编译*它**：执行系统为 Windows 的 PE 行。在其他目标上这一节*不适用*——
Linux、macOS，以及由其他系统加载的 PE 行，如 `x86_64-uefi`（2026.11.16.1）：没有资源单元、没有诊断、构建逐字节相同。**不需要**（也不能用）一个
`cfg(windows)` 谓词——写一次，无条件生效即可。

资源属于拥有可执行程序或共享库的包。依赖的 executable artifact 与共享库在通过
消费者构建时也嵌入自己的资源（2026.10.21.1+）。静态依赖的资源不传播给消费者。

**MSVC ABI 的资源编译器选择。** mcpp 先在编译器所在目录查找 `rc.exe` 或 `llvm-rc`，
再在所选 Windows SDK 的 `bin/<版本>/<宿主架构>` 目录查找 `rc.exe`。查找范围不含继承的
`PATH`。构建程序的应用清单使用相同的选择规则。

**资源对象属于目标。** rc.exe 与 llvm-rc 产出 `.res`，它不带机器类型，
按原样参与链接。windres 产出 COFF 对象，它带机器类型：mcpp 交给 LLVM 的
windres 目标三元组，交给 GNU windres BFD 格式名（`pe-i386`、`pe-x86-64`），
因此在 x86_64 机器上构建的 `i686` 镜像得到的是 i386 对象（2026.10.5.3+；
LLVM 的 windres 由文件名或其软链接最终指向的文件名识别）。给构建程序提供
UTF-8 代码页的那份资源以同样方式为主机编译，命令变化时重新编译。

**一个声明了却不存在的文件会让构建失败——在每一个目标上都一样。**
一份资源和一个源文件一样是构建输入；mcpp 不会悄悄发布一个缺了它的
二进制。校验刻意**不**只针对 PE：一个路径是否存在，是工作树的一个
事实，与目标无关，所以 `icon = "assets/app.ico"` 里的一个笔误，会被
Linux 或 macOS 的构建（以及它们的 CI 作业）捕获，而不必等到 Windows
那一份。要省略图标，删掉这一行即可。

**版本字段。** `FILEVERSION` 取 `[package].version` 的四个数字段，
每一段都必须落在 16 位以内；字符串字段按原样保留版本号，所以一个
数字字段容纳不了的形式（`1.0.0-rc1`），仍然会原样出现在属性对话框里。

#### 自写 `.rc`

```toml
[resources]
files = ["res/app.rc"]
```

设置了 `files` 之后，mcpp 停止生成版本资源，资源 ID 空间归工程所有。
若两者都要，连同它一起设 `version-info = true`（注意会相撞：序号 1
上只能有一个 `RT_VERSION`）。

要从生成的脚本出发，而不是从一个空文件开始，把它从构建目录里拷出来
（`target/.build/<key>/res/<target>.mcpp.rc`）并列进 `files`。结果
逐字节相同，所以从生成切换到手写，不会改变实际发布的内容。

脚本可以嵌入应用程序清单（`1 24 "app.manifest"`，类型 24 即
`RT_MANIFEST`）。`windows_code_page = "utf-8"` 会在同一个序号上嵌入另一份，
所以同时声明两者的包会被拒绝，并给出保留其一的两种做法：把 `activeCodePage`
元素加进脚本的清单并设 `windows_code_page = "legacy"`，或者从脚本里去掉清单。
作为 host 工具构建、默认得到 `utf-8` 的程序则保留它自己的清单。

> **`VS_VERSION_INFO` 需要 `<windows.h>`。** 在一份手写脚本里，
> `VS_VERSION_INFO VERSIONINFO` 若没有 `#include <windows.h>`，会把
> 版本资源归档到一个*字符串*名字下，而不是序号 1。每个工具仍会报告
> `Type: VERSIONINFO`，但 `GetFileVersionInfo` 查的是序号，所以
> PowerShell 的 `FileVersionInfo` 会显示每个字段都是空的。要么包含
> `<windows.h>`，要么写 `1 VERSIONINFO`。mcpp 看到这种写法时会警告；
> 它自己生成的脚本用的是字面量 `1`。

#### 被跟踪的输入

mcpp 读取 `.rc` 里带引号的 `#include`，以及资源语句（`ICON`、
`RCDATA`、`MANIFEST`、数字类型 `24` 等）命名的文件，并把它们变成构建输入，
所以修改图标会触发重新链接。相对文件名按脚本自己所在的目录解析，rc.exe、
llvm-rc 与 windres 也在那里查找它。尖括号 include（`<windows.h>`）属于工具链，由
工具链指纹覆盖，而不是这项扫描；工具链的 Windows 头文件中已有的带引号 include
（`"winres.h"`）同样如此。各处都找不到的带引号 include，只有在某个构建动作写出它时
才是输入；否则由脚本自身的预处理决定（`#if __has_include("x.h")`），缺失时由资源
编译器报告，并给出脚本名与行号（2026.11.10.1+）。

一个经由宏到达的文件名（`1 ICON APP_ICON`）对这项扫描是不可见的。
mcpp 会点名它无法解析的部分，并要求显式声明：

```toml
extra-inputs = ["assets/app.ico"]
```

#### 其余一切：`role = "object"`

对于不是资源脚本的输入——一段用 `objcopy` 嵌入的二进制数据、一份
生成的 `.def`、一个预构建的对象文件——构建程序可以声明一个构建图
节点，把它的输出并入链接：

```cpp
mcpp::action o;
o.id = "blob"; o.role = "object";
o.arg("./mkblob.sh").arg("blob.bin").arg("${mcpp.out_dir}/blob.o")
 .input("blob.bin")
 .output("${mcpp.out_dir}/blob.o")
 .target("myapp")        // omit: every image, test binaries included
 .submit();
```

见 [30 —— build.mcpp](30-build-mcpp.md)。把这样一个文件名写进
`[build].ldflags` 也「能用」，但 ldflags 在链接命令里是一段扁平
字符串：没有任何东西追踪它，修改这个文件会得到
`ninja: no work to do`。

### 2.16 `[hooks]` —— 项目构建生命周期命令

已移至 [09 —— 按场景选命令](09-commands-by-scenario.md)。

### 2.17 `[test]` —— 测试程序的位置

```toml
[test]
discover = ["tests/**/*.cpp"]    # the default
```

| 键 | 类型 | 含义 |
|---|---|---|
| `discover` | glob 数组 | 每个被某条 glob 匹配到的文件都是一个测试程序；以 `!` 开头的 glob 会移除它匹配到的文件；`[]` 不发现任何测试 |
| `windows_code_page` | `"utf-8"` 或 `"legacy"` | Windows 上每个测试程序的 ANSI 代码页，含义与同名的 target 键相同；默认 `"legacy"`，即系统代码页 *(2026.10.5.2+)* |
| `windows_long_paths` | `true` 或 `false` | Windows 上每个测试程序是否支持长路径，含义与同名的 target 键相同；默认 `false` *(2026.10.16.1+)* |
| `main` | `{ from = "<依赖>/<入口>" }` | 每个测试程序的起点所在的入口目标；测试文件随之成为程序的普通翻译单元，不定义 `main`（§2.2，`kind = "entry"`） *(2026.10.26.2+)* |
| `start` | 符号 | 独立目标上每个测试镜像的入口符号（§2.2，`start`） *(2026.10.26.2+)* |
| `programs` | `"file"` 或 `"directory"` | `"file"`（默认）：每个被发现的文件是一个程序；`"directory"`：glob 固定目录之下同一目录的文件是一个程序，以目录命名，有文件定义 `main` 时以它为起点 *(2026.11.8.1+)* |
| `split` | `"file"`、`"case"`、`"auto"` 或 `"none"` | 使用测试协议的程序的运行方式：按用例所在文件各一个进程（默认）、每个用例一个进程、按文件且把运行存储测得长于其份额的文件划分为用例组（`"auto"`，2026.11.13.1+），或只运行一次 *(2026.11.9.1+)* |
| `link` | `"used"` 或 `"objects"` | `"used"`（默认）：测试只链接它用到的部分（`--gc-sections`、`-dead_strip`）；`"objects"`：保留每个目标文件的全部内容 *(2026.11.9.1+)* |
| `store` | 目录或 `"none"` | 运行以 mtest 存储的形式保存的位置，相对项目；默认 `target/mtest`；`"none"` 不保存 *(2026.11.9.1+)* |
| `features` | feature 名数组 | 包自身的测试构建在默认 feature 与 `--features` 之外打开的 feature；每个都须是 `[features]` 声明的 feature *(2026.11.16.1+)* |

`[target.'<sel>'.test] discover` 为谓词选中的目标向 `discover` 追加 glob，如同条件 `[build] sources`
追加源文件；以 `!` 开头的 glob 从整个集合中移除它匹配的文件 *(2026.11.16.1+)*。这是该表唯一的键：其它键
决定测试构建的形态，而不是增加它的输入。测试在依赖解析之前发现，所以基于目标侧层（`kernel-abi`、`c-abi`
等）的谓词被拒绝。

这些 glob 使用与 `[build] sources` 相同的词汇。一个测试的名字，是它
相对第一条匹配到它的 glob 所在的固定目录的路径，去掉扩展名。两个
同名文件会被拒绝，并点名两者。一个不是「非空字符串数组」的取值是
一个错误；`[test]` 里的其它任何键都是警告，`--strict` 下是错误。
测试模型见[08 —— 测试](08-testing.md)。

测试程序检验它所链接的代码，而这些代码可能运行在声明的代码页中。`windows_code_page
= "utf-8"` 使测试在同一个代码页中运行，于是测试结果不取决于运行它的机器的区域设置。
测试程序只接收应用程序清单，不接收 `[resources]` 的其它内容。

### 2.18 `[workspace.*]` —— 工作空间共享的表（2026.10.10.1+）

在工作空间根上，`workspace.` 之下的表交给每个成员，其键、子表与选择器与它所镜像的表
相同：`[workspace.package]`、`[workspace.build]`、`[workspace.dependencies]`、
`[workspace.toolchain]`、`[workspace.indices]`、`[workspace.profile.<name>]`、
`[workspace.target.<selector>]`（及其 `.build`、`.abi`、`.runtime`、`.xlings.workspace`）
与 `[workspace.xlings]`。不带前缀的表描述根自己的包。合并规则、被拒绝的键以及根自己的表
按位置读取的方式见 [07 —— 工作空间](07-workspace.md) §4。

```toml
[workspace]
members = ["core", "app"]

[workspace.package]
mcpp = ">=2026.10.10.1"

[workspace.target.'cfg(os = "windows")'.build]
dialect_cxxflags = ["-DARCH_COMPAT=1"]
```

## 3. 实战示例

其中四个是可运行的工程，而不是片段，工程是更好的答案：它能构建，并且
由 CI 检查。

| 形态 | 运行 |
|---|---|
| 一个 hello world | [`examples/01-hello`](../../examples/01-hello/) |
| 一个带测试的模块库 | [`examples/11-features`](../../examples/11-features/) |
| 一个带依赖的应用 | [`examples/02-with-deps`](../../examples/02-with-deps/) |
| 一次交叉编译的静态发布 | [`examples/03-pack-static`](../../examples/03-pack-static/) |

有两种形态目前还没有示例，以 manifest 的形式留在这里。

### 3.4 纯 C 库

```toml
[package]
name    = "myc"
version = "0.1.0"

[build]
c_standard   = "c99"
include_dirs = ["include"]
sources      = ["src/**/*.c"]

[targets.myc]
kind = "lib"
```

### 3.5 混合 C / C++23 模块工程

```toml
[package]
name    = "hybrid"
version = "0.1.0"

[build]
include_dirs = ["include"]
c_standard   = "c11"

[dependencies]
lua = "5.4.7"     # Pure C library; mcpp compiles .c files with the C compiler automatically

[targets.hybrid]
kind = "bin"
```

## 4. 约定与默认值速查

| 项 | 默认值 | 说明 |
|---|---|---|
| 源文件 | `src/**/*.{cppm,cpp,cc,c,S,s,asm}` | 自动递归扫描 |
| 入口点 | `src/main.cpp` | 这个文件存在时，会推断出一个 `bin` 目标 |
| 库目标 | `src/` 下的模块接口 | 没有 `[targets]` 表且没有 `src/main.cpp` 时推断；`[build] sources = []` 陈述默认构建不编译任何源，因此不推断库目标（2026.9.27.1+） |
| 库根 | `src/<包名的最后一段>.cppm` | 用 `[lib].path` 覆盖 |
| C++ 标准 | `c++23` | 用 `[package].standard` 配置；支持 `c++11` 至 `c++26` / `c++2a` / `c++2c` / `gnu++NN` / `c++latest` / `c++fly`（实验性试验场） |
| C 标准 | `c11` | `.c` 文件自动经由 C 编译器处理 |
| 静态 stdlib | `true` | 可移植二进制 |
| 头文件 | `include/`（若存在） | 自动加入 `-I` |
| 测试 | `tests/**/*.cpp` | 由 `mcpp test` 自动发现；`[test] discover` 替换这个集合 |
| 依赖命名空间 | `mcpplibs`（默认） | 一个裸选择器只匹配这一个精确命名空间 |

### 4.1 旧 `[language]` 兼容层

旧的配置仍然可以被读取：

```toml
[language]
standard = "c++26"
```

新工程应使用 `[package].standard`。若两处都写了，以
`[package].standard` 为准。
