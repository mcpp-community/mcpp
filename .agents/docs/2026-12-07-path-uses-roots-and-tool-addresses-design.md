---
subject: design
status: active
---

# 路径的四种用途、根目录表与工具的地址：受限视图下的一致性

**日期：** 2026-12-07 · **版本：** v2（v1 的五项决定按建议确定，见 §9；实施任务见 §11） ·
**基线：** mcpp main `7c0b9f06`（2026.12.6.2 之后；附录 A 的行号以 `a2f99fba` 为准，二者在所列文件上相同）、
mcpplibs.os 0.4.10、openkal-windows 0.23.3、LLVM 22.1.8 的驱动源码 ·
**相关规范：** SPEC-006（工具链管理）、SPEC-007（构建插件）、SPEC-010（home）、
docs/05、docs/07、docs/20、docs/25 ·
**相关 issue：** mcpp#1024、#1032、#1048 至 #1053 ·
**前序：** [2026-11-27 陈述的闭包、单一读者与六项功能](2026-11-27-stated-closure-single-reader-and-feature-designs.md) §4.6（路径的拼写：home 保留给定的拼写）。

## 1. 范围

本文回答七个问题。它们属于同一件事：一个路径在 mcpp 中承担的用途不止一种，而一个值同时承担几种用途时，
在只授予部分目录的环境中必有一种用途失败。

| 编号 | 问题 | 所在 |
|---|---|---|
| 1 | 路径的用途有几种，每种由什么机制回答 | §3、§4.1 |
| 2 | 其余 65 处解析物理路径的调用如何归类与迁移 | §4.2、附录 A |
| 3 | 编译器运行状态与编译器注册使用哪个拼写 | §4.3 |
| 4 | 链接器如何交给驱动，驱动如何看待自身的位置 | §4.4 |
| 5 | 根目录在四处各自枚举，如何收敛为一张表 | §4.5 |
| 6 | `--verbose` 如何到达每一次构建 | §4.6 |
| 7 | 规则与文档如何各只写在一处 | §8 |

不在本文内：MSVC ABI 上不带 CRT 的程序（§4.7，不在目标侧模型内）；openkal-windows 在很长的授权路径下建立
IPC 端点（§4.8，属于 openkal）。本设计不改动 openkal，也不改动 mcpplibs.os。

## 2. 现状（实测与源码）

### 2.1 规则已有，机制未收敛

自 2026.11.27.1 起，docs/25 陈述：home 以给定的拼写打开并交给程序，物理路径只判断两个路径是否为一个对象，
不能判定时退回拼写并报告降级；由路径构成的键也用拼写。`modules/libs/src/path_identity.cppm` 提供
`given`、`identity`、`same` 三个函数，`.github/tools/check_path_identity.sh` 以只降不升的基线约束其余调用。

实测：基线仍为 30 个文件、65 处 `canonical`/`weakly_canonical`；使用该模块的文件为 5 个。`identity()` 的返回类型
为 `std::optional<std::filesystem::path>`，即身份本身是一个可以打开的路径，类型不阻止它流向文件操作。#1024、
#1032 之后同类缺陷在编译器运行子系统再次出现（§2.2），原因在此。

### 2.2 编译器运行子系统的两处

- `src/build/schedule/detach_codegen.cppm:841`：`at.work = weakly_canonical(...)`，`owner.lock` 与运行状态在其下创建；
  同文件 `:835` 以物理输出目录的哈希命名运行目录，与 docs/25 的“键用拼写”不一致。
- `src/build/schedule/compiler_transaction.cppm:203`：注册监听目录取 `weakly_canonical(os::dirs::runtime())`，并写入
  传输记录，编译器进程据此连接。

在以 `Z:` 授予工作目录、未授予其物理祖先的 AppContainer 中，Windows 把别名解析为物理卷路径，mcpplibs.os 的定位
拒绝它（`beneath no directory this program was given`）。

### 2.3 mcpplibs.os 已经提供所需的原语

mcpplibs.os 0.4.10 的 `mcpplibs.os.fs` 导出：

- 词法的 `generic`、`native`、`is_absolute`、`same`（按主机规则比较拼写，Windows 上不分大小写）、`within`
  （按路径组成部分判断包含）；
- `struct identity { volume, index }` 与 `identity_of(node)`：“两个名字是同一节点，当且仅当其标识相等”。它经 openkal 的
  `field::identity` 取得；openkal-windows 以卷序列号与文件索引实现（其 `src/fs.cpp:420-458`），POSIX 为设备号与 inode；
- `canonical(name)`：询问文件系统，跟随链接并展开 8.3 短名。

mcpp 未使用 `identity_of`、`same`、`within` 中的任何一个。对象标识经句柄取得，不读祖先目录，因此在受限视图中可用；
它是两个整数，不是路径，不可能被用于打开文件。

### 2.4 驱动的事实（LLVM 22.1.8）

- MSVC 链接（`clang/lib/Driver/ToolChains/MSVC.cpp:282-288、421`）只从 `-fuse-ld` 取链接器（`lld` 映射为 `lld-link`），
  以 `GetProgramPath` 查找；`--ld-path` 只由通用的 `ToolChain::GetLinkerPath` 读取（`ToolChain.cpp:1103-1150`），MSVC 路线
  不调用它，驱动报告该参数未使用。
- `Driver::GetProgramPath`（`Driver.cpp:6604-6644`）依次查找 `-B` 前缀、工具链的程序目录（驱动的安装目录）、`PATH`；
  每一处先试 `<三元组>-<名字>`，再试 `<名字>`（`generatePrefixedToolNames`，`:6588`）。`findProgramByName` 对含路径分隔符
  的名字原样返回且不检查存在（`llvm/lib/Support/Windows/Program.inc:41`）。因此单独的 `-fuse-ld=<绝对路径>` 在 MSVC
  路线上得到 `<三元组>-<绝对路径>`，链接失败。
- 驱动的安装目录由 `getMainExecutable` 经 `real_path` 求得（`llvm/lib/Support/Windows/Path.inc:207-235`），别名、`subst`
  盘与符号链接都被解析为物理路径；`-no-canonical-prefixes` 使驱动以启动它的路径为准（`clang/tools/driver/driver.cpp:63-76`）。
- 先例：Bazel 的 `tools/cpp/unix_cc_configure.bzl:293-305` 为其符号链接沙箱传 `-fno-canonical-system-headers`，对 clang
  传 `-no-canonical-prefixes`。

### 2.5 链接器的选择分在三处

- `tools.ld`：`src/build/flags.cppm:2866-2869` 与 `src/toolchain/hostflags.cppm:669` 各写一次 `--ld-path=`；
- 树自带的 lld：`Toolchain::treeLinkWords`（`modules/toolchain-model/src/model.cppm:304`、
  `src/build/prepare/local_toolchain.cpp:432-473`）给出 `-fuse-ld=lld`，由驱动搜索；
- freestanding：`src/freestanding/linkline.cppm:254` 的 `resolve_lld` 以绝对路径指名 lld。

### 2.6 根目录在四处各自枚举

| 所在 | 枚举的根 | 用途 |
|---|---|---|
| `src/ui.cppm:408-420、1650-1680` | 项目、home、用户目录 | 输出中缩短路径（`x/y`、`@mcpp/…`、`~/…`） |
| `src/build/plan.cppm:1044、2244` `trim_map` | 包、工具链、输出目录、store | `-ffile-prefix-map`（`src/build/flags.cppm:1392-1414`） |
| `src/build/prepare/plan.cpp:1277-1290` | 输出目录、bin、编译数据库、契约、引擎 | 构建程序的 `${mcpp.*}` 占位符（SPEC-007） |
| `src/build/hermetic.cppm:154-170` | store、上游 store、基座、配对 sysroot、图的根 | 链接的自足性检查 |

### 2.7 构建的详细输出

`BuildOptions::verbose` 缺省为假（`src/build/backend.cppm:14`），由驱动构建的各调用点各自决定。13 处中，`build`
（`src/build/execute.cppm:2354`）、`configure` 与 `pack` 的 5 处（`src/pack/pipeline.cppm`、`src/pack/library_pipeline.cppm`）
取命令的详细程度，两处构建程序的构建由 `MCPP_TOOL_BUILD_VERBOSE` 决定，`test` 的 4 处不设置。实测（`7c0b9f06` 之前）：
同一工程冷构建，`mcpp build --verbose` 打印 6 行 ninja 命令，`mcpp pack --verbose` 打印 0 行；`pack` 已补上，`test` 仍缺。
`tests/e2e/pack/verbosity.cpp` 以“冷构建、源文件名与编译开关同在一行”为判据断言 `pack` 的这一行为。

## 3. 原则

**P1 路径有四种用途，每种只有一个机制。**

| 用途 | 例 | 机制 |
|---|---|---|
| 地址：打开、交给程序、写入记录 | 锁文件、监听目录、链接器、build.ninja | 给定的拼写：绝对化与词法规范化（`given`） |
| 保存的键：缓存条目、记录中的键 | 计划的工作目录、缓存条目的使用者 | 给定拼写的文本（`key`，docs/25 已定） |
| 对象：是否同一、是否在某目录下、内存中的路径集合与映射 | home 借用上游、成员匹配、遍历去环、编译器运行的槽 | 一对路径的问题：`same`、`within`、`beneath`；已存在节点的集合：对象标识（`object`）；内存中以路径为键：跟随链接的拼写（`resolved`） |
| 有意跟随链接：要的是链接指向的文件 | soname 链、加载器、被链接的锁文件 | 路径上每个符号链接与目录联接都替换为其目标，卷的拼写保留（`resolved`） |

物理路径字符串不属于任何一种用途；它只出现在诊断文本中（`describe`）。

`resolved` 只读链接本身（`read_link` 经给定的路线），从不经物理路径打开祖先，因此在受限视图中可用；它与物理路径的差别
只在卷一级的别名（`subst` 盘、映射盘、AppContainer 的盘符），后者由对象标识回答。名字是否在某目录下（不问对象）是
纯词法的问题，由 mcpplibs.os 的 `fs::within` 回答；`path_identity::within` 回答的是对象：目录内一个指向外部的链接不在
目录内。

**P2 身份不是路径。** 同一性由 mcpplibs.os 的对象标识回答。持久键不用对象标识：inode 会被复用，部分文件系统的
设备号在重启后改变。

**P3 正确性不依赖同一性。** 互斥由对象内部的锁文件保证，经地址打开，同一对象的任何拼写打开的是同一文件。同一性
只用于识别共享（缓存命中、借用、去重）；不能判定时按拼写决定，并经 `diag::degraded()` 报告，代价至多是多一个条目。

**P4 派生只做词法。** 根只有三个来源：给定的（参数、环境变量、清单）、操作系统报告的（当前目录、临时目录、运行时
目录，按报告原样）、mcpp 自己写的记录（只含地址）。一切派生路径为“根 / 相对部分”的词法结果。

**P5 工具由地址指名，驱动以给定的拼写看待自身。** 这是“hermetic 缺省”的延伸：mcpp 已以 `--no-default-config`、
`-nostdlibinc`、显式 sysroot 封闭搜索，链接器是剩下的一处。

**P6 每层负责自己的部分。**

| 层 | 负责 | 不负责 |
|---|---|---|
| 外层环境（AppContainer、容器、Nix、CI） | 授予哪些根、以何拼写、权限、临时目录与 profile | — |
| openkal、mcpplibs.os | 地址的到达（按授权定位）、对象标识、按授权启动进程、以“目录 + 名字”寻址的 IPC | 路径的用途 |
| mcpp | 四种用途的规则、根目录表、记录只含地址、以地址指名工具、降级可见 | 创建沙箱、识别 AppContainer、扩大授权、特判盘符 |
| 驱动与工具 | 自身的内部行为 | mcpp 只以有文档的参数约束它，不修补、不包装 |
| 工程 | 以模型内的声明表达需求 | 以原始参数绕过模型（§4.7） |

## 4. 设计

### 4.1 路径模块

`mcpp.libs.path_identity` 保留为一个薄层，只导入 `std` 与 `mcpplibs.os`，导出：

```cpp
std::filesystem::path given(const std::filesystem::path& p);      // 地址
std::string key(const std::filesystem::path& p);                   // 保存的键：given 的 UTF-8 文本
std::filesystem::path resolved(const std::filesystem::path& p);   // 链接跟随，卷的拼写保留
bool same(const std::filesystem::path& a, const std::filesystem::path& b);
std::optional<std::filesystem::path> beneath(const std::filesystem::path& p, const std::filesystem::path& dir);
bool within(const std::filesystem::path& p, const std::filesystem::path& dir);
struct Object { std::uint64_t volume, index; };                    // 已存在节点的标识，可作集合的键
std::optional<Object> object(const std::filesystem::path& p);
std::string describe(const std::filesystem::path& p);             // 物理拼写，只用于诊断
void on_undecided(void (*report)(std::string_view question));
```

- `resolved`：自根逐个组成部分读链接（mcpplibs.os `read_link`，含 Windows 的目录联接），绝对目标从其根重来，相对目标
  接在链接所在目录之后；不存在的部分原样附加；链接环在 40 跳截断，回答地址本身。
- `same`：给定拼写相同即真；跟随链接后拼写相同即真；否则比较两侧最深的存在部分的对象标识，且其后的部分拼写相同。
- `given`：目录的地址不带结尾分隔符（`lexically_normal` 保留 `a/b/..` 的结尾分隔符，`llvm-windres` 把 `-IC:\a\b\`
  读作未终止的转义，windows-2022 实测）。
- `beneath`/`within`：跟随链接后按组成部分包含即真；否则取 `dir` 的对象标识，沿 `resolved(p)` 的祖先逐级比较，相等即真。
  卷的根不读标识：Windows 上按名字读盘符根的标识回答 `invalid argument`，读它使每个不在目录下的回答都报告为不能判定
  （windows-2022 实测）。与 `dir` 同一卷拼写的根只在 `dir` 就是该根时与之同一，拼写已回答；拼写不同的根（盘符别名）
  经其下一层的项回答：该项与 `dir` 下同名的项为同一对象时，根指名 `dir`。
- 取不到标识时按拼写决定，并经 `on_undecided` 报告；该处理由 mcpp 在命令入口安装一次，报告为
  `diag::degraded("path", …)`（本包不导入 mcpp）。调用点不各自处理降级。
- 原 `identity()` 删去：调用者需要的是对象的问题，不是一个物理路径。

`std::filesystem::canonical`、`weakly_canonical` 与 `os::fs::canonical` 只出现在本模块的 `describe`；
`check_path_identity.sh` 由“只降不升”改为“为零”，基线文件删去。

### 4.2 迁移

65 处按 P1 归类迁移（附录 A 为最终归类），另有三处经原 `identity()` 的调用者（cps 的使用说明、配置的借用判断、包
说明的读取）一并迁移。`src/project.cppm:433` 同时去掉 `.string()` 的收窄（AGENTS.md §4）。

### 4.3 编译器运行状态与注册

- 工作目录是地址：`given(...)`，锁文件与运行状态在其下创建。
- 输出目录是对象：编译器按其工作目录给出输出，POSIX 报告的工作目录跟随了链接，而 mcpp 按构建目录给出；二者须相等，
  因此运行目录的键与输出标识（`compiler_transaction.cppm:416`）都用 `resolved`。POSIX 上它与原物理路径相同，现有运行
  目录的键不变；Windows 上它保留卷的拼写，在 AppContainer 中可达。卷别名不同的两种拼写得到两组运行状态，其构建仍由
  输出目录内的构建目录锁互斥（P3），这与 docs/25 的“两种拼写两个条目”同属一类代价。
- 注册目录是地址：`Witnesses::start(generation, runtime)` 由调用者传入 `os::dirs::runtime()`，监听、传输记录、连接与
  停止的唤醒都用 `given(runtime)`。

### 4.4 链接器与驱动

**一项工具链事实。** `Toolchain::linker` 是一个路径，在解析 clang 树时确定一次：

1. 声明的 `tools.ld`；
2. 树中与链接格式对应的 lld（MSVC ABI `lld-link`，Mach-O `ld64.lld`，wasm `wasm-ld`，其余含 MinGW `ld.lld`；在
   `<path>/bin` 与驱动所在目录中查找）；
3. 否则为空，由驱动决定。托管载荷的 lld 位于其驱动旁，驱动以给定的拼写看待自身之后（下文）在该处找到它，不另行
   指名。

`path` 是给定的拼写（P4）。`mcpp why toolchain` 列出它与来源。

**一个生成函数。** `linker_words` 按路线给出词。实测（LLVM 23.1.3，`-###`）：

| 路线 | 读取 | 词 |
|---|---|---|
| ELF、Mach-O、MinGW | `--ld-path` | `--ld-path=<path>`；文件名是 lld 的名字时前加 `-fuse-ld=lld` |
| wasm | 绝对路径的 `-fuse-ld`；`--ld-path` 报告为未使用 | `-fuse-ld=<path>` |
| MSVC ABI | `-fuse-ld`，以 `GetProgramPath` 查找；`--ld-path` 报告为未使用 | `-B<path 的目录> -fuse-ld=<文件名去掉末尾的 .exe>` |

此前的 `--ld-path` 在 wasm 与 MSVC 路线上不起作用：声明的链接器进入指纹而不参与链接。MSVC 路线上 `-B` 目录中的
查找先试 `<名字>` 再试 `<名字>.exe`（`can_execute`），因此任何文件名都可选中，无须限定 `.exe`；只有 `link` 与 `lld`
两个名字由驱动按自己的规则另找程序（`link` 取 Visual Studio 的 `link.exe`，`lld` 映射为 `lld-link`），声明为这两个
名字的链接器在规划时拒绝，并提示改名。

词在项目链接行的最终处加入，每种形态一次；构建程序由同一 `compute_flags` 生成链接行，`host_link_tokens` 给出同样
的词。平台直接运行链接器的链接（`link.driver = "lld"`）由该事实运行。freestanding 链接以 `resolve_lld` 按地址指名
载荷的 lld，事实的词在其后且指向同一树。

**驱动看待自身的位置。** `driver_self_words` 对 clang 给出 `-no-canonical-prefixes`，自带 sysroot 的工具链（其驱动
是包装程序）除外。实测：由符号链接组成的树，`-print-resource-dir` 与 `-print-prog-name=ld.lld` 不带该词时回答链接
所指向的载荷目录，带该词时回答树中的目录。它进入 `host_compile_tokens`（项目、标准库模块、扫描与构建程序的编译词）、
`host_link_tokens`、项目每条编译与链接行的最终处，以及每个探测：树的能力、标准库模块源、运行时归档、基座测量、
打包的库目录、压缩调试段、MSVC 协程探测、平台汇编规则（决定 D2）。

`hermetic.cppm` 为上游 store 所加的允许保留：gcc 不带该词，按解析后的路径报告其运行时（`crtbegin.o`），借用上游
gcc 的 home 中该路径位于上游 store（实测：e2e `layers/201`）。允许集合的比较改为按路径组成部分（`os::fs::within`），
不再按字符串前缀。

以包装程序作为 `tools.cxx` 时，被包装的驱动以包装程序给出的路径看待自身：读取该路径旁的配置文件，而不是链接所
指向的目录中的配置文件。

### 4.5 根目录表

一个模块 `mcpp.build.roots`：一张在规划时建立的表，每项为 `{ kind, path, name }`，`path` 为给定的拼写。

| kind | 来源 | 名字 |
|---|---|---|
| `home` | `MCPP_HOME` | `/mcpp/home` |
| `store` | 每个 xpkgs store | `/mcpp/store` |
| `toolchain` | 树的根或驱动的上两级 | `/mcpp/toolchain` |
| `base` | 陈述的基座 | `/mcpp/sysroot` |
| `output` | 构建目录 | `/mcpp/build` |
| `package` | 图中每个包的根 | `<包名>@<版本>` |

`trim_map`（`-ffile-prefix-map`）与链接自足性检查的允许集合读这张表，此前二者各有一份枚举且不一致：检查只知道
编译器所在的 store，映射知道 home 的每个 store。输出中的路径缩短（项目、home、用户目录）与构建程序占位符
（SPEC-007，输出目录下的名字）不是这一组根的枚举，各自保留。

记录的格式与缓存键不变：键用拼写（docs/25），本设计不引入可迁移的键。

### 4.6 构建的详细输出

`BuildOptions::verbose` 的缺省成员初始化为 `mcpp::log::is_verbose()`：每次驱动构建在构造选项时取命令的详细程度。
`build`、`configure`、`pack`、`test` 与其余驱动构建的调用点不写它，`pack` 的 5 处现有设置删去；只有构建程序的
内层构建显式设置（`MCPP_TOOL_BUILD_VERBOSE`），在这两处写明理由。最初的形式 `std::optional<bool>` 使 GCC 16 读
`mcpp.build.backend` 的 BMI 时报告 `Bad file data`，缺省成员初始化表达同一语义且不改变成员类型。一条文档：
`--verbose` 作用于命令运行的每一次构建。

### 4.7 不在本设计内：MSVC ABI 上不带 CRT 的程序

每个 MSVC ABI 构建声明其 CRT 模型（#718，`modules/toolchain-model/src/dialect.cppm:185-206`），自由书写的 CRT 词作为
第二次声明检查。“没有 C 库”在目标侧由 `sysroot = ""` 陈述（零 libc 档位），而 MSVC 行上 `sysroot` 键指 MSVC 工具集
（`src/build/prepare/target_side.cpp:295-305`），该档位不存在。`[build] ldflags` 中原样的 `-nostdlib` 不改变模型，
据此加 `-fms-omit-default-lib` 是对原始参数的推断，不采用；mcpp 给出一条提示，说明 CRT 模型的默认库指令仍写入
目标文件（决定 D4）。

### 4.8 下层的部分

AppContainer 中长授权路径下 IPC 端点建立失败（`invalid argument`）属于 openkal-windows 的端点实现；mcpplibs.os 已以
“目录 + 名字”调用它。本设计不改动 openkal；§4.3 之后，该错误报告的是给定的拼写。

## 5. 各仓库的改动与次序

只改 mcpp，一个带版本号的 PR。mcpplibs.os 0.4.10 已含 `identity_of`、`same`、`within`，openkal 已实现标识字段，二者不改。

```text
路径模块（§4.1）── 65 处迁移（§4.2，附录 A）── CI 规则为零
        └── 编译器运行状态与注册（§4.3）
        └── 根目录表（§4.5）── trim_map / 自足性检查
Toolchain::linker + 生成函数（§4.4）── 项目与构建程序的链接 ── -no-canonical-prefixes
详细输出（§4.6）
规范与文档（§8）、CHANGELOG
```

## 6. 兼容性与无感升级

- 无别名的路径上，地址与键与此前相同；有别名时，编译器运行目录换键一次（§4.3），`path` 依赖与成员的比较结果不变，
  取不到标识时按拼写并报告降级。
- 链接器词只在按路径命名的 clang 树上改变，这样的工程重新链接一次；托管载荷的链接器词不变。
- `-no-canonical-prefixes` 改变 clang 的编译与链接命令：使用 clang 的工程重新编译一次，标准库模块重建一次（决定 D2
  的代价）。
- 由符号链接组成的树，其驱动在树中读取配置文件与资源目录，而不再在链接所指向的目录中读取。
- 记录格式、缓存键、构建程序占位符的名字与值、输出中的路径缩短形式不变。
- `--verbose` 下 `pack`、`test` 多出 ninja 命令行；缺省输出不变。

## 7. 测试

- 单元（`modules/libs/tests/`）：`given`、`key`、`resolved`、`same`、`beneath`/`within`、`describe` 在符号链接、相对
  链接、链接环、不存在的尾部、目录内指向外部的链接下的回答；`tests/unit/` 中注册经链接给出的运行时目录、输出经链接的同一。
- 测试工具集新增：`alias_of`（目录的第二种拼写，一个符号链接）、`physical`（物理拼写）与 `shows_compile`（输出中
  某行是某源文件的编译命令）。POSIX 的 `getcwd` 回答物理路径，工程目录因此由系统报告；别名经 `MCPP_HOME` 与
  清单中的 `path` 给出。
- e2e：经别名给出的 home 下 `build`、`test`、`pack` 的图与编译数据库以别名指名 home，不含其物理拼写；以两种拼写
  指名的 `path` 依赖为同一个包。
- 链接器：Linux 上由符号链接组成的树，其 `ld.lld` 为记录调用的程序，断言它被调用且以地址指名；`tools.ld` 为追踪
  程序时在 Linux 被调用；Windows 的 MSVC 行上，`tools.ld` 为 `lld-link` 的另一名字，驱动的 `-v` 输出显示它被启动，
  名为 `link.exe` 时被拒绝；单元覆盖四条路线。
- 详细输出：冷构建的 `pack --verbose` 与 `test --verbose` 显示编译命令；缺省不显示。
- MSVC 行 `-nostdlib` 的提示由 Windows 的一个 C++ 用例触发（面的账本）。
- CI：`check_path_identity.sh` 为零。

## 8. 规范与文档的收敛

每条规则只写在一处，其余处引用它。

| 规则 | 唯一所在 | 其余处 |
|---|---|---|
| 路径的四种用途、根目录表、降级 | 新 SPEC-020《路径》（规范性条款，RFC 2119） | docs/25 的“home 保留拼写”一段改为用户视角的一段并引用；docs/05 中 `path` 依赖“按规范化后的绝对目录比较”改为“按跟随链接后的绝对目录”并引用；AGENTS.md 的规范编号范围更正为 SPEC-001 至 SPEC-020 |
| 代码中的判断 | AGENTS.md §4 一行并链接 SPEC-020 | mcpp-contributing skill 写判断步骤与 CI 规则，不重述规则 |
| 链接器如何到达驱动 | SPEC-006 §3.12（各路线的词） | docs/20 的表与 `tools.ld` 一段改为用户视角并引用；删去“经 `--ld-path`”这一在 MSVC 与 wasm 路线上不成立的陈述 |
| 驱动以给定的拼写看待自身 | SPEC-020 §9 | docs/20 一句 |
| MSVC ABI 上的 `-nostdlib` | docs/20“On the MSVC runtime”一段 | — |
| `--verbose` 的范围 | docs/09 一句 | — |

各条在 docs/ 中英文同步，CHANGELOG 每项行为一条。

## 9. 决定

| 编号 | 问题 | 决定 | 未采用 |
|---|---|---|---|
| D1 | MSVC 路线的链接器词 | `-B<目录> -fuse-ld=<文件名去掉 .exe>`；名为 `link` 或 `lld` 时拒绝（§4.4） | `-B "" -fuse-ld=<绝对路径>`；限定 `.exe` |
| D2 | `-no-canonical-prefixes` 的范围 | mcpp 启动的全部 clang 驱动，自带 sysroot 的包装驱动除外；使用 clang 的工程升级后重编译一次；`hermetic.cppm` 的上游 store 允许为 gcc 保留 | 只用于按路径指定的树 |
| D3 | 路径规则的所在 | 新 SPEC-020《路径》 | 并入 SPEC-010 |
| D4 | §4.7 | MSVC ABI 行的 `ldflags` 含 `-nostdlib` 时给出一条提示：CRT 模型的默认库指令仍写入目标文件；不改变行为 | 不提示 |
| D5 | 路径模块的位置 | 保留 `modules/libs/src/path_identity.cppm` 的薄层 | 调用点直接用 mcpplibs.os |

## 10. 自我评审

- 对象标识在 openkal 的托管目标上可能不提供（`present` 不含标识）：`same`/`within` 为 `nullopt`，按拼写决定并报告；
  正确性由 P3 保证。
- 代价：`same` 至多两次 stat；`within` 每级祖先一次，深度有界；遍历去环由路径集合改为标识集合，次数不变。
- Windows 的大小写与 8.3 短名：拼写比较由 `os::fs::same` 折叠大小写，短名由对象标识识别。
- 43 处同一与包含的迁移改变的是判断方式，不改变回答：两种拼写原先经物理路径相等的，现经标识相等。
- MSVC 路线的链接器词依赖 `GetProgramPath` 先查 `-B` 的行为，该行为在 LLVM 中长期稳定，以 Windows CI 的用例（驱动
  `-v` 输出中的被启动程序）守住。
- 实测否定了原设想的两处：wasm 路线同样不读 `--ld-path`；gcc 解析自身路径，上游 store 的允许不能删去。
- 本设计不新造机制：对象标识、词法比较来自 mcpplibs.os；降级报告、CI 守卫、工具链事实、占位符均为现有机制的收敛。

## 11. 实施任务

一个带版本号的 PR（2026.12.7.1）。提交按任务组织，英文陈述句；在三个检查点推送，不逐提交运行全量 CI。

```text
T0  e2e graph/834 在自己的 home 中运行（已提交）
T1  路径模块 ─┬─ T2  65 处迁移，CI 为零 ───────────┐
              ├─ T3  编译器运行状态与注册 ─────────┤
              └─ T4  根目录表 ─┐                    ├─ T9  别名下的测试 ─ T10 规范与文档 ─ T11 版本
T5  链接器事实与生成函数 ──────┴─ T6  -no-canonical-prefixes ─┤
T7  详细输出单一来源 ──────────────────────────────────────────┤
T8  MSVC 行 -nostdlib 的提示 ──────────────────────────────────┘
```

| 任务 | 内容 | 依赖 | 完成判据 |
|---|---|---|---|
| T0 | e2e `graph/834` 以 `s::own_home()` 运行：重放的断言只在无人写其 home 时成立 | — | 已提交；workspace/graph 9 例通过 |
| T1 | §4.1：路径模块的 `given`、`key`、`resolved`、`same`、`beneath`、`within`、`object`、`describe`、`on_undecided`，基于 mcpplibs.os 的 `same`、`within`、`read_link`、`identity_of`、`canonical`；删去 `identity()`；入口安装 `on_undecided` | — | 单元：符号链接、相对链接、链接环、不存在的尾部、指向外部的链接；Linux、macOS、Windows 通过 |
| T2 | §4.2：附录 A 中除 T3 所属 4 处外的 61 处，与原 `identity()` 的 4 个调用者；`check_path_identity.sh` 改为零，删去基线文件；`project.cppm:433` 去掉 `.string()` | T1 | 脚本为零；现有单元与 e2e 通过 |
| T3 | §4.3：工作目录与注册目录为 `given`，运行目录的键与输出标识为 `resolved`；`Witnesses::start` 由调用者传入运行时目录 | T1 | 单元：注册经链接给出的运行时目录时传输记录为给定拼写，往返、拒绝与停止不变；经链接的输出与经实路径的输出同一 |
| T4 | §4.5：`mcpp.build.roots`；`trim_map` 与自足性检查的允许集合读表 | T1 | `-ffile-prefix-map` 的输出与改前相同；自足性检查结果不变 |
| T5 | §4.4：`Toolchain::linker` 与 `linker_words`，项目与构建程序的链接共用；`mcpp why toolchain` 列出；MSVC 路线上名为 `link`、`lld` 的链接器在规划时拒绝 | T1 | 单元（toolchain-model）：四条路线 × 声明、树、无；e2e：符号链接树的 `ld.lld` 被调用；`tools.ld` 的追踪程序在 Linux 与 Windows MSVC 行被调用；`link.exe` 被拒绝 |
| T6 | §4.4：mcpp 启动的全部 clang 驱动加 `-no-canonical-prefixes` | T4、T5 | 载荷工具链（含借用上游的链接项）编译、链接与自足性检查通过；e2e 875（符号链接树）通过 |
| T7 | §4.6：`verbose` 的缺省成员初始化取命令的详细程度；删去 `pack` 5 处的设置；判据移入测试工具集；`test --verbose` 的用例 | — | e2e：`pack` 与 `test` 的冷构建在 `--verbose` 下显示编译命令，缺省不显示 |
| T8 | D4：MSVC ABI 行 `ldflags` 含 `-nostdlib` 时的提示，登记为一个 notice | — | 一个 C++ e2e 用例使该 notice 出现（面的账本）；其他行不出现 |
| T9 | §7：测试工具集的 `alias_of`、`physical`；别名下的 `build`、`test`、`pack` 的图与编译数据库，`path` 依赖在两种拼写下的同一 | T2、T3、T4 | Linux 与 macOS 上通过 |
| T10 | §8：SPEC-020；SPEC-006 §3.12；docs/05、09、20、25（中英文）；AGENTS.md §4；mcpp-contributing；规范索引 | T1–T8 | 每条规则只在 §8 所列一处陈述；索引生成与文档检查通过 |
| T11 | `mcpp.toml` 与 `modules/versioning/src/version.cppm` 一个提交；CHANGELOG 2026.12.7.1 一节，并入 main 上已有的 `[Unreleased]` 条目；GCC 与 LLVM 23.1.3 本地构建；面的账本增量核对；PR 描述 | T0–T10 | 全部检查通过；生态级自我评审 |

检查点：T1、T2、T3 之后推送一次；T4 至 T8 之后一次；T9 至 T11 之后一次。

## 附录 A：65 处调用的归类（最终）

| 用途 | 位置 |
|---|---|
| 地址，`given`（7） | `detach_codegen.cppm:841`（工作目录）；`compiler_transaction.cppm:203`（注册目录）；`prepare/graph.cpp:1410`（path 依赖的根）；`project.cppm:433`（工作区的 path 依赖，`key`）；`prepare/features.cpp:1555`；`provider/xlings/xlings.cpp:1171`（锁在目录内）；`toolchain/clang.cppm:171` |
| 对象，一对路径的问题（`same`、`within`、`beneath`；27） | `prepare/features.cpp:2038–2039`；`prepare/platform.cpp:908`；`prepare/plan.cpp:197、203`；`prepare/windows_resources.cpp:684–685`；`project.cppm:479、482`；`prepare/graph.cpp:438`；`engine_package.cppm:127–128`；`build/plan.cppm:1961–1962`；`pack/pack.cppm:1302、1305、1315、1318`；`pack/distribution.cppm:908、911`；`runtime_validation.cppm:1225`；`toolchain/registry.cppm:1089`；`toolchain/post_install.cppm:234、242`；`runtime/binding.cppm:345、347`；`toolchain/base_probe.cppm:241、244` |
| 对象，集合或映射的键（`object`、`resolved`；17） | `manifest/src/glob.cppm` ×5（遍历去环、子模块）；`modgraph/scanner.cppm:545`；`prepare/features.cpp:1541`；`prepare/state.cppm:563`；`prepare/manifest.cpp:239`；`prepare/graph.cpp:320`；`config.cppm:453`；`runtime/elf.cppm:506、1685`；`detach_codegen.cppm:835`；`compiler_transaction.cppm:416`；`toolchain/base_probe.cppm:162`（指纹） |
| 有意跟随链接，`resolved`（14） | `pm/lock_io.cppm:396`；`home/files.cppm:605`；`runtime/binding.cppm:514、535`；`toolchain/post_install.cppm:325`；`pack/pack.cppm:3785`；`build/hermetic.cppm:165`；`pm/patch.cppm:338`；`toolchain/base_probe.cppm:272`；`toolchain/clang.cppm:207`；`build/resources.cppm:213`；`runtime_validation.cppm:1024、1218`；`toolchain/registry.cppm:1087` |

另：原 `identity()` 的调用者——`modules/cps/src/cps.cppm`、`modules/cps/src/usage.cppm`、`src/toolchain/probe.cppm`
改用 `resolved`、`within`；`src/config.cppm` 的借用判断与 `src/pm/package_info.cppm` 的说明读取改用 `within`。
