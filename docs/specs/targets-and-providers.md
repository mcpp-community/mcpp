# SPEC-016：目标与提供者

| 项 | 值 |
|---|---|
| 规范编号 | SPEC-016 |
| 标题 | 目标与提供者：行、提供者、选择、平台定义的行、报告与锁 |
| 状态 | 评审中 v1.15 |
| 版本 | 1.15 |
| 最后修改 | 2027-01-01 |
| 对应实现 | mcpp >= 2026.11.9.1；v1.1 条款 mcpp >= 2026.11.10.1；v1.2 条款 mcpp >= 2026.11.12.1；v1.3 条款 mcpp >= 2026.11.16.1；v1.4 条款 mcpp >= 2026.11.17.1；v1.5 条款 mcpp >= 2026.11.18.1；v1.7 条款 mcpp >= 2026.11.20.1；v1.8 条款 mcpp >= 2026.11.22.1；v1.9 条款 mcpp >= 2026.11.23.1；v1.10 条款 mcpp >= 2026.11.27.1；v1.12 条款 mcpp >= 2026.12.20.1；v1.13 条款 mcpp >= 2026.12.22.1；v1.15 条款 mcpp >= 2026.12.31.2 |
| 相关设计文档 | `.agents/docs/2026-11-15-ecosystem-gap-supplement-design.md`、`.agents/docs/2026-11-09-target-model-design.md`、`.agents/docs/2026-11-10-cross-platform-ecosystem-design.md`、`.agents/docs/2026-11-12-ecosystem-architecture-optimization-design.md`、`.agents/docs/2026-11-22-kernel-interface-and-derived-state-ecosystem-design.md` |
| 相关 issue | mcpp#911、mcpp#913 |
| 相关规范 | [SPEC-001](package-identity.md)（引用文法）、[SPEC-002](target-side.md)（层与能力）、[SPEC-013](platforms.md)（平台的语句）、[SPEC-014](packaging.md)（打包）、[SPEC-015](target-sets.md)（目标集合） |
| 使用文档 | [21 —— 目标三元组](../zh/21-the-target-triple.md)、[35 —— 平台](../zh/35-platforms.md) |

用语按 RFC 2119：**必须 / 禁止**为强制，**应当**为建议，**可以**为可选。

## 0. 范围

本规范规定一次构建的目标如何确定：用户写出的**请求**、构建所用的**身份**、为身份提供工具链与目标侧各层的**提供者**，以及由
请求得到身份与提供者的唯一规则。它同时规定平台包如何定义新的身份与提供者，以及选择的结果如何报告、记录与锁定。

## 1. 术语

| 术语 | 定义 |
|---|---|
| 请求 | `--target`、`[build] target`、config 的缺省目标中写出的字符串 |
| 身份 | 一个行的三元组；决定输出目录、缓存键、`cfg` 求值与锁中的记录 |
| 行 | 身份的数据：段、档位、机器描述、对象格式、执行系统等（§2） |
| 系统 | 一个 os 段所指的操作系统；不属于任何单独一行的事实记在系统表（§2.3） |
| 提供者 | 一个身份的一份完整供给：工具链、各层、链接、C 环境（§3） |
| 选择 | 由请求得到身份与提供者的规则（§4） |

## 2. 行

### 2.1 字段

行的字段：`triple`（`<arch>-<os>[-<env>]`）、`tier`（verified、preview、planned）、`standard`、`exact`、`march`、`mabi`、
`code-model`、`multilib`、`flags`、`link-emulation`、`clang-triple`、`object-format`、`family`、`data-model`、`exe-suffix`、
`shared-suffix`、`loader`、`execution`、`descriptor-keys`、`companions`、`exceptions`、`exe-suffix-fixed`、`link-without-main`、
`dlopen-static-tls`。

- 一个系统可能用到两种以上 C 库时，身份**必须**含 env；env 即 C 库。业界原生标识无 env 段的系统，其原生身份为两段
  （`aarch64-macos`），其余 C 库以 env 区分（`aarch64-macos-musl`）。
- 身份与宿主无关：同一身份在任何宿主上是同一输出目录、缓存键与 `cfg`。
- `exact = true` 的行只由写出其全部段的请求得到（Android 的行）。
- `march`、`mabi`、`code-model`、`flags`、`link-emulation` 是行的机器描述，引擎原样使用，**不可**被替换；机器不同的目标以
  另一行表达（§5）。写出其中任何一个即为描述，不以 `march` 为前提；`flags` 的每一项是命令的一个词，含空格时亦然。描述进入目标的
  每个编译，包括标准库模块与 C 环境验证探测，并属于包在构建缓存中的键（v1.15）。
- `clang-triple` 是交给 clang 的目标拼写，未写时由段推出；它只改变编译器所见的三元组，不改变身份（v1.1）。裸机行同样以它为每个编译单元与 C 环境验证探测的 `--target`；平台定义的裸机行未写 `march` 与 `link-emulation` 时，处理器取编译器的缺省，目标照样给出（v1.9）。
- `loader` 是该行的动态程序所写的程序解释器：运行它的机器上的路径（`/lib/ld-linux-aarch64.so.1`）。内置行与平台定义的行
  同一读法；引擎不另持有按架构的加载器表（v1.2）。
- `execution` 是产物运行的系统，未写时为 os 段。内核相同而系统不同的行**必须**写出它（Android 的行为 `android`）（v1.2）。
- `exceptions` 是工程未陈述 `[target.<sel>.abi] exceptions` 时该行构建的异常模型；其为 `wasm` 且 `longjmp` 未陈述时，
  `longjmp` 亦为 `wasm`。
  `wasm32-emscripten` 为 `wasm`：C++ 异常可被捕获，`setjmp`/`longjmp` 取同一机制；工程以 `exceptions = "js"`、`true`
  或 `false` 陈述其他模型或不启用（v1.3）。
- `companions` 是链接可能在程序旁写出、以程序命名的文件，后缀替换程序的后缀（`app.js` 旁的 `app.wasm`）。每次链接前
  删除；链接写出的被暂存；缺席不是错误（`-sSINGLE_FILE=1` 不写）（v1.3）。
- `exe-suffix-fixed` 陈述行的可执行文件后缀是加载其程序的一部分（缺省为假）。为真时，名字模板（构建程序的
  `artifact_name`、`link.exe`）只决定后缀之前的部分，后缀总在名字末尾出现一次：模板的结果已以该后缀结尾时不重复。
  内置的 `wasm32-emscripten` 行为真（`.js` 使启动文件与模块成对）。引擎不按系统名判断（v1.4）。
- `link-without-main` 是该行链接没有程序起点的可执行映像（`main = false`，SPEC-004 §14 第 6 条）时加入的链接词。
  未写时该行的可执行映像有程序起点，`main = false` 被拒绝。内置的 `wasm32-emscripten` 行为 `["--no-entry"]`：
  页面调用模块导出的函数，运行时不调用 `main`。程序形态为共享对象的行（Android 行上的 `app`）不读它（v1.7）。
- `dlopen-static-tls` 是该行的加载器从静态 TLS 块中为一个以 `dlopen` 加载、其对象使用 initial-exec 模型（`DF_STATIC_TLS`）
  的映像提供的字节数，正整数。链接之后，TLS 段超过它的共享映像**必须**被报告；其精确 `exports`（SPEC-004 §11 第 7 条）
  表明宿主按名字进入它时**必须**被拒绝（`static-tls-image`）。未写时不检查。内置的 glibc 行（`x86_64-linux-gnu`、
  `aarch64-linux-gnu`、`i686-linux-gnu`）为 512，即 glibc 2.32 起 `glibc.rtld.optional_static_tls` 的缺省值。引擎不按
  C 库或系统的名字判断（v1.10）。
- `object-format`、`exe-suffix`、`shared-suffix` 按三级读取，先陈述者生效：行，行的系统（§2.3），对象格式的约定（v1.5）。
  内置行与平台定义的行同一读法；引擎不按系统名判断，宿主的命名不为任何行作答。

  | 格式 | 程序 | 静态库 | 共享库 |
  |---|---|---|---|
  | `elf`（行与系统都未陈述格式时） | 无后缀 | `lib<name>.a` | `.so` |
  | `mach-o` | 无后缀 | `lib<name>.a` | `.dylib` |
  | `pe` | `.exe` | `lib<name>.a`；env 为 `msvc` 时 `<name>.lib` | `.dll`，带导入库 |
  | `coff` | 无后缀 | `lib<name>.a` | `.so` |
  | `wasm` | 无后缀 | `lib<name>.a` | 不支持 |

  行与系统都未陈述格式而 arch 段为 `wasm32`、`wasm64` 时，格式为 `wasm`。既不是表中的行、os 段也不是表中系统的三元组，
  其命名取宿主的；空请求（为本机构建）同样取宿主的。

### 2.2 内置行

内置行是 mcpp 源码树中的数据（`modules/toolchain-model/data/builtin.toml`），由该包的构建程序编入引擎；运行时不读取文件，
不联网。行的顺序是数据：同一系统中标准身份在前。

- 内置行的 os 与 env 是解析器接受的词，与平台定义的行相同（v1.1）。
- 主流系统的两种身份都是内置数据（v1.1）：系统自身 ABI 的行（`x86_64-freebsd`、`aarch64-freebsd`）没有内置提供者，由平台
  提供；未选平台时，请求被拒绝并指名 `[target.<身份>] platform`。openkal 的 hosted 行（`x86_64-freebsd-musl`、
  `aarch64-freebsd-musl`）由 openkal 提供者经 openkal-platform 服务（0.26.0 起，openkal-freebsd 0.1.0 发布后，mcpp >= 2026.11.10.2；mcpp 2026.11.12.1 钉 0.27.1）。
- 32 位 hosted 行（`i686-linux-musl`、`i686-linux-gnu`、`i686-openkal`）为 planned（v1.1）：请求按 planned 拒绝，而非按
  未知目标；显式的 `[target.<身份>] toolchain` 可提前启用。
- ARM64 的 Windows（v1.12）：`aarch64-windows-msvc` 为 preview 行，由 msvc 提供者服务，与 `x86_64-windows-msvc`、
  `i686-windows-msvc` 同一探测；`aarch64-windows-gnu` 由 `mingw-llvm` 服务，声明的编译器族为 gcc 时由 `mingw-gcc-aarch64` 服务（优先级在 `mingw-llvm` 之下，只与 gcc 配对，宿主为 Windows on ARM64（Arm 的交叉工具链依赖宿主的库，不作为载荷）；工具链 `arm-mingw-gcc` 载荷，即 Arm 的 Windows on Arm64 GNU 工具链的周快照，自带 MinGW-w64 CRT 与 libstdc++，异常为 SJLJ；也可以 `path:` 指名其他自有排布的 GCC）。x86_64 的 MinGW GCC 载荷（`mingw-gcc`、`mingw-cross-gcc`）只为 `x86_64-windows-gnu` 构建。没有 `aarch64-windows-musl` 行：openkal-musl
  的 C 环境（`presents = "posix"`、LP64）在 PE 上靠 clang 的 `x86_64-pc-cygwin`，clang 23 在 aarch64 COFF 上没有 LP64 的
  环境，该身份不能实现。宿主 `windows-aarch64` 的缺省工具链：有可用 MSVC 时是 `msvc@system`（MSVC ABI，Visual Studio
  自己的编译器；clang 23.1.3 自 mcpp 2026.12.27.1 起也能预编译 Visual Studio 2026 的 STL 的 `std` 模块），否则是 `llvm@23.1.3`，
  以 `aarch64-windows-gnu` 为目标。

### 2.3 系统表（v1.2）

`[[platform.system]]` 陈述一个系统不属于任何单独一行的事实，内置数据与平台包同一 schema。

| 键 | 语义 |
|---|---|
| `name` | 该系统各行的 os 段 |
| `uname` | `uname -s` 在该系统上的回答；每个系统一个程序的单文件按它选择程序 |
| `resources` | 该系统的加载器读取程序的资源节；工程的 `[resources]` 编入其行的程序，未写为 false（v1.3） |
| `command-scripts` | 该系统经命令解释器启动的文件的后缀；在该系统上启动这类文件时，含解释器语法的参数被拒绝（SPEC-013 §10）（v1.3） |
| `object-format` | 该系统各行的对象格式（`elf`、`mach-o`、`pe`、`wasm`、`coff`）；行自己的陈述在先（§2.1）（v1.5） |
| `exe-suffix` | 该系统的程序的后缀；行自己的陈述在先（v1.5） |
| `shared-suffix` | 该系统的共享库的后缀；行自己的陈述在先（v1.5） |
| `kernel-abi` | 该系统的内核头文件是与 C 库分开发布的包：`header`（探针包含的头文件）、`version`（各段的宏）、`packed`（`{ macro, bits }`，打包的宏与各段的位宽）、`include` 与 `arch-include`（载荷的公共目录与每架构目录，`{arch}` 为目标架构）、`package`（工具链载荷所声明的生态包名）；其各行接受预制的 `kernel-abi` 陈述（SPEC-002 §3.9）（v1.9） |
| `interfaces` | 该系统提供的接口，用 openkal 的接口名；`kernel-abi` 层是系统自身的行上为 `cfg(interface = …)` 的回答（SPEC-002 §3.10）；未写为提供每一个接口（v1.9） |

- 陈述了 `uname` 的系统可以进入多系统单文件；表中未陈述 `uname` 的系统，其程序是文件开头的 PE；表中没有的系统被拒绝，
  并指名 `[[platform.system]]`。
- `mcpp pack --systems all` 取表中的全部系统，加上平台定义了行的系统；其中没有程序可构建的对逐个写为未覆盖（SPEC-014 §4.5）。
- 同一系统陈述两次时取先陈述者；内置数据先于平台。
- 资源随行的 `execution` 所指系统而定，不随 PE 容器：UEFI 应用是固件加载的 PE，不编入资源。内置数据中 `windows` 陈述
  `resources = true`（v1.3）。
- 内置数据中 `windows` 陈述 `command-scripts = [".bat", ".cmd"]`（v1.3）。
- 内置数据中 `windows` 陈述 `object-format = "pe"`，`macos` 陈述 `object-format = "mach-o"`；iOS 的行各自陈述
  `mach-o`，ok 镜像的行陈述 `.oke` 与 `.okso`，`wasm32-emscripten` 陈述 `.js`（v1.5）。此前这些由引擎中按系统名的分支
  表达，没有分支的内置行（FreeBSD、裸机、iOS）取宿主的命名。
- 平台定义的行可以不陈述 `object-format`：未陈述时取其系统的，再取 ELF（v1.5）。
- 内置数据中只有 `linux` 陈述 `kernel-abi`：版本取 `LINUX_VERSION_MAJOR`、`LINUX_VERSION_PATCHLEVEL`、`LINUX_VERSION_SUBLEVEL`，
  缺席时按 16、8、8 位解码 `LINUX_VERSION_CODE`；载荷布局为 `include` 与 `arch/{arch}/include`；包为 `linux-headers`。
  `macos`、`windows`、`freebsd` 的内核接口与其 C 库同属一个 SDK 或基座，不陈述 `kernel-abi`（v1.9）。
- 内置数据中 `linux`、`macos`、`freebsd`、`windows` 陈述 openkal 规范所定义的全部接口；`ios` 不含 `openkal.process` 与
  `openkal.exec`（应用的沙箱不启动程序、不映射所写的代码）；`emscripten` 陈述 `abort`、`stream`、`memory`、`env`、
  `time`、`random` 与 `fs`（v1.9）。
- 引擎源码中系统名的出现次数由检查持有（`.github/tools/check_system_names.py` 与其基线），只许减少。

### 2.4 执行关系（v1.3）

`[[platform.executes]]` 陈述一台机器除自身架构外还执行哪些架构的程序。只陈述 CI 实测过的关系。

| 键 | 语义 |
|---|---|
| `host` | 机器，`<os>-<arch>` |
| `arches` | 它执行的其他架构 |

- `host = "same-arch"` 的 runner 在执行该架构的机器上即可运行：引擎为产物的架构构建平台的 runner（载体不携带映像的
  形式），在本机启动（`mcpp run`、`mcpp test`）。
- 启动器在包中没有本机架构时，按表取本机执行的架构（POSIX 与 Windows 启动器同一数据）。
- 内置数据：`linux-x86_64` 执行 `i686`；`windows-x86_64` 执行 `i686`（WOW64，v1.8，e2e 892 与 1144 实测）。
- 载体所在的行若为 planned，而构建它的平台以工具链列出该行，则该行可构建（与工程自身的构建同一规则）。

## 3. 提供者

| 键 | 语义 |
|---|---|
| `name` | 提供者名；内置提供者以 `builtin:<name>` 指名 |
| `serves` | 所服务的身份；逐段匹配的模式，`*` 代表任一段（`*-linux-musl`） |
| `priority` | 整数，越大越先；内置数据给出缺省值 |
| `hosts` | 提供者在其上可得的宿主（`<os>-<arch>`，`*` 与 `{arch}` 为模式） |
| `pairs` | 可与之配对的编译器族；声明了编译器族的构建只取与之配对的提供者 |
| `toolchain`、`sysroot`、`linkage`、`layers`、`link` | 同 SPEC-013 §1 |
| `hosted` | C 环境是否 hosted |
| `execution` | 产物运行的系统 |
| `tier` | 这一安排的档位；未写时为行的档位（v1.2） |
| `system-headers` | 陈述系统自身接口的头文件所在的包；只由对它们编译的步骤读取（资源编译）（v1.2） |
| `runner` | 该安排的产物怎样启动：`{ cmd = [argv], hosts = [...], requires = [...] }`（§6）（v1.2） |

- 引擎不含提供者的类别，也不含实现名；所有提供者同一结构，只有数据不同。
- 内置提供者：glibc 载荷、musl-gcc、MinGW-w64（与 gcc、llvm 配对）、`mingw-llvm`（v1.1）、`mingw-gcc-aarch64`（v1.12）、MSVC、Apple SDK、Android NDK、
  Emscripten SDK、裸机、openkal-platform（ok 映像，及 `*-linux-musl`、`*-windows-musl`、`*-macos-musl` 的 hosted 部分）。
- 与声明的编译器族配对的提供者提供系统：例如 llvm 与 MinGW-w64 配对时，该提供者的载荷是 clang 的 sysroot、C 库与 C++ 运行时
  （libstdc++）。
- **所选提供者的 sysroot 是该身份的基座陈述（v1.1）。** 行的基座由 sysroot 陈述决定的（gnu-sysroot、
  driver-internal），在项目与本机都未陈述时，先取所选提供者的 `sysroot`（包，或相对平台清单的 `{ path = "<目录>" }`），
  再取平台的 `sysroot`（SPEC-006 §3.9.2 的引擎默认档），按项目陈述的同一规则解析；是基座包时按 SPEC-002 §2.5 读取。
  平台由此为每个身份指名自己的基座。
- **一条条目陈述一种载荷安排（v1.2）。** 原生安排与交叉安排是两条条目，各有自己的 `hosts`、`sysroot`、`linkage` 与
  优先级；其事实随所在宿主而变的条目**必须**拆开。推论：一个身份在其原生宿主上，写与不写 `--target` 得到同一条链接行。
- **`glibc-sysroot`（v1.2）。** 以基座包 `xim:aarch64-linux-gnu-sysroot` 与 llvm 服务 `aarch64-linux-gnu` 的交叉安排，在
  `linux-x86_64` 可得，优先级 40，动态链接，档位 preview；缺省运行器为 `qemu-aarch64-static -L {sysroot} {}`。原生安排仍是
  `glibc`（优先级 100，`linux-{arch}`）。
- **`system-headers`（v1.2）。** 资源脚本由 llvm-rc 编译、而工具链未陈述任何头文件来源的行，取所选提供者的 `system-headers`
  所指的包的 `include`；已陈述来源的行（MSVC 的 SDK、配对载荷）不解析它，也不安装该包。该包无法安装时构建被拒绝并指名它。
- **`mingw-llvm`（v1.1）。** 以基座包 `xim:mingw-w64-sysroot`（llvm-mingw 的目标侧：UCRT 上的 MinGW-w64、libc++、libunwind、
  compiler-rt）与 llvm 服务 `x86_64-windows-gnu` 与 `aarch64-windows-gnu`，在任一宿主可得，优先级 5，低于有 gcc 载荷之处的
  MinGW-w64 提供者。基座是 clang 的 sysroot；其 libc++ 的模块源码是 std 模块；编译器运行时取自基座所指的目录；静态链接取基座的
  归档而非其导入库。

## 4. 选择

1. **显式者优先。** `--platform`、`MCPP_TARGET_<T>_PLATFORM`、项目与 config 的 `platform`（含 `builtin:<name>`）只保留所指的
   提供者；`--platform none` 不用平台包实现的提供者；声明的编译器族只保留与之配对的提供者。
2. **请求是模式。** 写出 env 的请求只匹配该行；只写 `<arch>-<os>` 的请求匹配该系统的全部行（`exact` 的行除外）。
3. **顺序是数据。** 候选（行与服务它的提供者）按 `priority` 从大到小，相同者按行的顺序，再按提供者名排序。
   `[target.<selector>.priority] <provider> = <n>` 改写所匹配行上的优先级；项目先于 config。
4. **取第一个可得者。** 提供者服务该行、在本宿主可得（`hosts`）、探测成立（MSVC）、与声明的编译器族配对，即为可得。皆不可得
   时取第一个与声明的族配对的候选（未声明族时为第一个候选；v1.12），由缺少之处拒绝，拒绝写出各候选及其不可得的原因
   （`host-cannot-serve`）。以路径指名的工具链与 `[target.<T>] toolchain` 同为项目自带的工具链，**禁止**因皆不可得被拒绝
   （v1.12）。
5. **身份随 C 库。** 依赖图提供 C 库（`mcpp:c-abi`）而请求未写 env 时，身份取实际 C 库的行，重新准备一次。写出的 env 是项目的
   拼写，不被替换；与图不一致时报告（目标报告的 `asks for the … C ABI`），不拒绝。

6. **请求的回答是契约（v1.2）。** 新增的提供者条目**禁止**改变任一宿主上既有请求的回答：它以低于现有回答的优先级进入，
   只由写全身份的请求或显式选择取得。改变一个请求的缺省回答是一次单独的决定，记入 CHANGELOG 与 §8。行表快照
   （`tests/fixtures/target-rows.snapshot`）记录每个请求在每种宿主上的回答。

## 5. 平台定义的行与提供者

平台包以 `[[platform.define]]` 定义行（§2.1 的字段），以 `[[platform.provider]]` 声明提供者（§3 的键）；`[platform]` 与
`[platform.hosted]` 是两种简写。

- 已解析平台定义的 os 与 env 为解析器接受的词；`cfg(os = …)` 按定义的行求值。
- 读取平台清单时按行检查其语句：与内置行同名的定义、同一行的两次定义**必须**被拒绝；不服务任何行的提供者、以同一优先级
  服务同一身份的两个提供者为警告，按清单警告的规则只在平台自身的构建中给出。
- 平台定义的行不取宿主载荷的 C 库：除非平台或项目声明 sysroot，该行没有 C 库。
- **C 库由平台描述的行与内置行由同一谓词读取（v1.1）。** 平台定义的行，以及没有内置提供者的内置行，其 `march`、
  `link-emulation` 等机器描述进入编译与 ld.lld 链接（`mcpp why flags` 标为 `row`）；工具链载荷为其自身宿主构建的目标侧——
  libc++ 头文件、运行时目录、编译器运行时目录、宿主的 `-L` 与 RPATH——不进入该行的编译与链接；本机加载器的闭包与符号检查
  只在该行的执行系统为本机系统时进行。
- 首次遇到只在索引中的平台时，请求以临时行进入第一次准备，平台取得后重新准备。
- **平台陈述的工具链载荷（v1.12）。** 平台包以 `[[platform.payload]]` 陈述一个族的工具链在其服务的身份与宿主上是哪个包，
  键与引擎内置数据的 `[[toolchain.payload]]` 相同：`name`、`aliases`、`family`（`gcc`、`llvm`、`msvc`）、`serves`、`hosts`、
  `frontend-dir`、`frontends`、`builds-for`、`family-version`、`tools`；`name`、`family`、`serves` 与 `frontends` **必须**写出，否则清单被拒绝，
  并指名该键；其他键为警告。读取了该平台的进程中，平台陈述的条目先于内置条目被询问：平台是被选择的包，它的陈述是包这一档，
  高于引擎的数据（SPEC-004 §2），而内置表以服务任一身份的条目结尾。没有读取平台的进程只询问内置表，既有请求的回答不变。
  请求写出该条目的名字或别名时，与内置条目的名字一样解作该族与其目标，再由同一张表按宿主决定包。
- **载荷的工具按角色（v1.13）。** 工具链的工具是一张「角色到程序」的表，角色是封闭的：`cc`、`cxx`、`ld`、`ar`、
  `ranlib`、`nm`、`objcopy`、`strip`、`as` 与 `scan-deps`。这张表出现在三处，含义相同：项目的 `[toolchain] tools`
  （以路径指名的工具链）、载荷自述 `.mcpp-toolchain.json` 第 2 版的 `tools`、内置数据与平台陈述的载荷条目的 `tools`
  （程序在载荷根之下，可用 `{exe}`）。写明的角色**必须**优先于按布局的推断；项目写明的优先于载荷的，载荷自述写明
  `tools` 时不再读条目的 `tools`，与 `frontend-dir` 的地位相同。emsdk 的条目写明 `scan-deps`、`ar` 与 `ranlib`。
- **扫描后端（v1.13，设计 2026-07-08 §3a、2026-12-21 D5）。** P1689 的扫描是一个后端，驱动是三种之一，由引擎按
  工具链的族与角色的解析决定，不是数据：`scan-deps` 有程序回答时为程序驱动（任何族；未写明时为 clang 前端旁边的
  `clang-scan-deps`），否则 MSVC 族为 `cl /scanDependencies`，GCC 族为编译器在预处理时的扫描（`-fdeps-format`）。
  三种的命令由一个组装器给出，构建时的扫描边与规划时读条件导入的扫描使用同一组装器，规划时带上工具链的环境；
  因此每一行在规划时都能回答条件导入。程序驱动的记录**必须**取自程序的标准输出：构建时由编译执行器写到记录的
  临时名，扫描成功后改名到记录，失败时原有的记录不变；命令中不写 `-o`，也不经 shell 重定向。角色写明而程序
  不在时，构建不走扫描边，需要扫描的单元被拒绝并写出该路径与 `[build] scan_overrides`。

## 6. C 环境、链接与执行

- **hosted。** 声明 `hosted-standard-library` 的 sysroot，或 `hosted = true` 的提供者，使裸机行不加 `-ffreestanding`。
- **链接驱动。** 平台的 `link.driver = "compiler"` 在每一行生效，包括行本身以 `link-emulation` 直接调用 ld.lld 的行。
- **执行。** 行的 `execution` 不是本机系统时：构建不以本机加载器检查产物的运行时闭包；`mcpp run` 与 `mcpp test` 在无运行器、
  无执行主机时报告「已构建，未运行」。运行器包是目标的工具（`[target.<sel>.tools]`），以 docs/41 的运行协议启动。打包从产物
  文件读取其闭包，不运行本机加载器（SPEC-014，v1.1）。
- **一个谓词（v1.2）。** 「产物是否由本机运行」只有两个问法，各在一处回答，内置行与平台定义的行相同：执行系统是否为本机
  系统（启动之前问）；执行系统与架构是否都是本机的（检查加载器与运行时闭包之前问）。
- **谓词之前没有按系统的分支（v1.6）。** 实现**禁止**在该谓词之前以某个系统的名字拒绝一行。此前 Apple 的行在非 macOS
  宿主上先于谓词被拒绝，不看是否声明了运行器，平台为这样的行陈述的运行器因此从未被读取（mcpp#957）；该分支已删除，
  这些行与其余的行由同一个谓词判定。`check_system_names.py` 的词表含三元组的系统谓词（`is_apple`、`is_ios` 等），
  新的这类分支使计数高于基线而被拒绝。
- **不启动另一系统的程序（v1.2）。** 执行系统不是本机系统、又没有运行器与执行主机时，`mcpp run` 与 `mcpp test` 在启动任何
  进程之前回答「已构建，未运行」，写出两个系统与可写的声明；退出码为 2。本机内核不读取程序所属的系统，另一系统的系统调用
  号在本机另有含义，所以启动不是观察。`--no-runner` 陈述该身份在本机可直接执行，照此执行。同一系统、另一架构的产物照旧
  启动：内核拒绝它，或由已登记的模拟器运行它。
- **程序解释器（v1.2）。** 由本机运行的动态产物写基座自己的加载器所在的路径；不由本机运行的动态产物写行的 `loader`，且
  不带任何本机目录的 RUNPATH。构建机的安装路径**禁止**进入后一类产物。
- **基座包只有一种读法（v1.2）。** 根目录带清单的基座是包根即 sysroot（SPEC-002 §2.5），不论其目录怎样命名；目录布局只对
  不带清单的目录探测。另一台机器的基座不取工具链载荷为其自身宿主构建的运行时目录。
- **提供者的运行器（v1.2）。** 提供者条目的 `runner` 是运行器陈述的最低一级：其上依次是平台、构建程序、本机配置、项目与
  环境变量（SPEC-013 §4.5）。`hosts` 列出该运行器所在的宿主，空为任一宿主。模板中 `{}` 是产物，`{sysroot}` 是该安排的
  基座，`{pkg:<name>}` 是 `requires` 中该名字的包的根；模板的程序先在 `requires` 的包中查找，再查 PATH。`requires` 的包
  在第一次 `mcpp run` 或 `mcpp test` 时按工具链的同一方式安装；构建不安装它们。
- **提供者运行器的 `host` 与 `enabled`（v1.3）。** 提供者的 `runner` 取平台运行器的 `host`（`same-arch`、`any`）与
  `enabled`（SPEC-013 §10）。首次使用需取得整机镜像或模拟器、或在构建树与包仓库之外留下状态的运行器，数据**应当**陈述
  `enabled = false`：虚拟机、Android 模拟器与 Wine（在家目录建立 prefix）关闭；用户态模拟器（qemu-user）、okrun、node
  不关闭。内置数据：`x86_64-windows-gnu` 与 `aarch64-windows-gnu` 的 MinGW 提供者在 `linux-x86_64` 上陈述
  `{ cmd = ["wine", "{}"], host = "same-arch", requires = ["xim:wine@11.0"], enabled = false }`；`same-arch` 使 aarch64 的
  Windows 程序不经它运行。提供者的 `runner` 也可陈述 `exclusive`（该目标的运行不重叠）。`x86_64-linux-android` 的提供者在
  `linux-x86_64` 上陈述经 dirun 与 API 34 系统镜像包的配置运行的 runner，`same-arch`、`exclusive = true`、
  `enabled = false`；`aarch64-linux-android` 不陈述 runner（模拟器包不服务 aarch64 机器）。
- **运行器的身份（v1.2）。** 平台的 `runner` 可陈述 `built-as = { "<os>-<arch>" = "<身份>" }`：为该宿主对构建的运行器程序
  是哪个身份。自带运行器的包按它为各系统构建运行器；引擎只对它一向认识的三个系统保留约定，其余系统无此陈述即无程序。
- **`link.flags` 与链接驱动（v1.1）。** `[platform.link] flags` 只交给 ld.lld；`driver = "compiler"` 的平台陈述它时，构建
  给出警告并指名 `[platform.build] ldflags`。

## 7. 报告、机器输出与锁

- 状态行：`Target <请求> → <身份>`；回落时附原因。
- `mcpp why target [--format json]` 写出请求、身份、提供者、优先级、回落原因与按序的候选；`mcpp why flags [<unit>]` 写出每个
  参数及其来源层（行、平台、工具链、包、引擎）；`mcpp why platform` 写出平台定义的行与所服务的身份，各附提供者与优先级
  （根包是平台包时为其自身，否则为目标所选的平台）。
- 构建记录与 `plan` 事件的 `configuration.target` 为 `{request, identity, provider, priority, fallback}`；本机构建为 `null`。
- 构建程序读 `MCPP_TARGET_PROVIDER`（`mcpp::target_provider()`）。
- 声明 `requires = ["mcpp:kernel-abi=…"]` 或 `observes = ["mcpp:kernel-abi"]`（v1.11，观察不构成需求）的包，其构建程序读
  `MCPP_KERNEL_ABI`（所解析到的实现名）、`MCPP_KERNEL_ABI_PROVIDER`（提供该层的包 `<name>@<version>`，系统或加载器提供时为空）与
  `MCPP_KERNEL_ABI_INTERFACES`（`mcpp::kernel_abi_interfaces()`）：
  所解析的 kernel-abi 提供者的 `provides-interfaces`，该层是系统自身时为系统表的 `interfaces`，以 `;` 连接；总是设置，
  空为未知（v1.1；系统表 v1.9）。
- `mcpp.lock` 以 `[target."<request>"] identity, provider` 记录每个请求得到的身份；`--locked` 下选择另一身份的构建被拒绝，
  并写出锁中的与本次的身份。

## 8. 兼容性

- 已有身份字符串、输出目录与 `cfg` 结果不变；`[target.X]`、`descriptor_keys`、`[platform.hosted]` 照旧可读。
- 行为变化（v1.2）：执行系统不是本机系统的产物，在没有运行器时不再被启动（此前 `mcpp run` 启动它并报告内核的回答）；
  经 binfmt 登记了另一系统解释器的宿主以 `--no-runner` 或一条 `runner` 声明照旧运行。
- 行为变化：只写 `<arch>-<os>` 的请求在本宿主不可得其标准身份时取下一个可得的身份（无 MSVC 的宿主上 `x86_64-windows` 为
  `x86_64-windows-musl`；非 macOS 宿主上 `aarch64-macos` 为 `aarch64-macos-musl`；x86_64 宿主上 `aarch64-linux` 为
  `aarch64-linux-musl`）；依赖图提供 musl 而请求未写 env 时身份为 `-musl`。

## 变更记录

| 版本 | 日期 | 变更 |
|---|---|---|
| 1.0 | 2026-11-09 | 初版：行、提供者、选择、平台定义的行、C 环境、执行、报告与锁 |
| 1.1 | 2026-11-10 | `clang-triple`；内置行的系统词；FreeBSD 两种身份与 32 位 planned 行；提供者 sysroot 为基座陈述的最后一级；`mingw-llvm` 与 `aarch64-windows-gnu`；C 库由平台描述的行与内置行同一读法；打包读文件闭包；`link.flags` 的警告；构建程序的 `MCPP_KERNEL_ABI_INTERFACES` |
| 1.2 | 2026-11-12 | 行的 `loader` 与 `execution` 为内置行所读；系统表（`uname`）；提供者的 `tier`、`system-headers`、`runner`；一条条目一种安排；请求的回答是契约；`glibc-sysroot`；一个执行谓词，另一系统的程序不被启动；程序解释器与基座包的单一读法；运行器的占位、`requires` 与 `built-as` |
| 1.5 | 2026-11-18 | mcpp 2026.11.18.1（设计 2026-11-17 §12）：`object-format`、`exe-suffix`、`shared-suffix` 的三级读取（行、系统、格式的约定）；系统表的这三个键；内置行的命名不取宿主的 |
| 1.4 | 2026-11-17 | mcpp 2026.11.17.1（设计 2026-11-16 N48）：行的 `exe-suffix-fixed` |
| 1.3 | 2026-11-16 | mcpp 2026.11.16.1（设计 2026-11-15 G7、N16、N23、N26、N33、R1、R2、X1）：执行关系表（§2.4）；系统表的 `resources` 与 `command-scripts`（§2.3）；提供者运行器的 `host`、`enabled` 与 `exclusive`（§6）；Android 行的运行器（G7）；行的 `exceptions`（工程未陈述时的异常模型）；行的 `companions`；平台以工具链列出的 planned 行可作载体的行 |
| 1.6 | 2026-11-19 | mcpp 2026.11.19.1（mcpp#957）：§6 执行可达性的谓词之前没有按系统的分支；Apple 的行由同一个谓词判定；系统名检查的词表含三元组的系统谓词 |
| 1.7 | 2026-11-20 | mcpp 2026.11.20.1（mcpp#981）：行的 `link-without-main`，没有程序起点的可执行映像的链接词；内置 `wasm32-emscripten` 行为 `--no-entry` |
| 1.8 | 2026-11-22 | mcpp 2026.11.22.1（设计 2026-11-22 §4）：`i686-windows-msvc` 为 preview 行；执行关系表中 `windows-x86_64` 执行 `i686`（§2.4）。 |
| 1.10 | 2026-11-27 | mcpp 2026.11.27.1（mcpp#907）：行的 `dlopen-static-tls`；内置 glibc 行为 512 |
| 1.9 | 2026-11-23 | mcpp 2026.11.23.1（设计 2026-11-22 §3.4、§3.17）：系统表的 `kernel-abi`（测量、载荷布局、包）与 `interfaces`；`MCPP_KERNEL_ABI_INTERFACES` 在系统供给该层时取系统表的 `interfaces`；裸机行的 `--target` 取 `clang-triple`，平台定义的裸机行不写机器描述时也给出目标（mcpp#1006）；平台定义的行取其提供者的 `linkage` |
| 1.11 | 2026-12-13 | `[package] observes = ["mcpp:kernel-abi"]`：构建程序被告知该层而不需求它；`MCPP_KERNEL_ABI` 与 `MCPP_KERNEL_ABI_PROVIDER` |
| 1.12 | 2026-12-20 | mcpp 2026.12.20.1（设计 2026-12-18 §11.1）：`aarch64-windows-msvc` 为 preview 行；宿主 `windows-aarch64` 的缺省工具链；`aarch64-windows-musl` 不能实现的理由；`aarch64-windows-gnu` 上与 gcc 配对的 `mingw-gcc-aarch64` 提供者（§2.2；unit `TargetSelect/AGccServesWindowsOnArm64BesideTheMingwBase`）；平台陈述的工具链载荷 `[[platform.payload]]`，先于内置条目被询问（§5；unit `PlatformManifest/APayloadIsRead`、`PlatformMerge/APlatformsPayloadIsReadBeforeTheTable`，e2e `targets/1108 a platform states the package its toolchain is`）；皆不可得时取与声明的族配对的候选，以路径指名的工具链不因此被拒绝（§4 第 4 条；unit `TargetSelect/AGccServesWindowsOnArm64BesideTheMingwBase`） |
| 1.13 | 2026-12-21 | mcpp 2026.12.22.1（设计 2026-12-21 D5）：§5 载荷的工具按角色，角色 `scan-deps`，载荷条目的 `tools`（emsdk 写明 `scan-deps`、`ar`、`ranlib`）；扫描后端的三种驱动由一个组装器给出，规划与构建共用，MSVC 在规划时扫描，程序驱动的记录取自标准输出（unit `P1689Scan/*`；e2e `modules/1197`） |
| 1.14 | 2026-12-27 | mcpp 2026.12.27.1（mcpp#1027 UP-18）：`aarch64-windows-msvc` 上 llvm 也预编译 Visual Studio 2026 的 `std` 模块；缺省工具链不变 |
| 1.15 | 2027-01-01 | mcpp 2026.12.31.2：§2.1 平台定义的行，机器描述的任何一项单独写出即生效，一项是一个词，进入标准库模块、C 环境探测与构建缓存的键 |
