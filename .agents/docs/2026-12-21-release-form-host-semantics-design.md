---
subject: ecosystem
status: active
---

# 发布形态的宿主语义：2026.12.21.1 的跨仓库修正

**日期：** 2026-12-21 · **状态：** 评审中（修订 1） ·
**相关规范：** SPEC-004（§9 第 19 条、特性）、SPEC-014（打包）、SPEC-011（并发与等待的报告）、SPEC-016（目标、提供者与工具链载荷的数据）；
mcpplibs.os 的 `docs/design.md`；openkal SPEC 第 11 条第 6 项（属主）与 `fs.h` 的 `KAL_INFO_EXECUTABLE` ·
**相关用法：** docs/04、06、10、20、21、30 及其中文对照 ·
**相关 issue：** mcpp#1113、#1111、#1106（#522 的既有决定） ·
**相关 PR：** mcpp#1112（复用为 2026.12.21.1 的发布 PR）、mcpplibs/os#40（0.4.18） ·
**对照：** 设计 2026-12-18（镜像发布、libxlings 与来源身份）；mcpp 2026.12.18.1 的原生形态

## 修订记录

| 修订 | 日期 | 内容 |
|---|---|---|
| 1 | 2026-12-21 | 初稿：2026.12.20.x 发布后暴露的四个问题（构建并发、复制的可执行属性、emscripten 的依赖扫描、特性的头文件目录）与 CI 的四项修正，按共同的根组织为一轮 |

## 1. 范围

mcpp 自 2026.12.20.1 起以 openkal 映像发布（openkal bundle 与 okb），在 Linux、macOS、Windows 上经 okrun
运行。映像经 openkal 回答宿主的问题，有几项答案与原生程序不同：没有权限位，只有「能否启动」这一节点属性；
`fchmod` 不可用；内存经 `kal_memory_info` 回答，而 mcpplibs.os 0.4.17 之前的映像一侧没有问它。2026.12.20.x 的
两个回退都出在这里，用户先于 CI 遇到。本轮修正这两个回退与它们的机制缺口，并把同期的两个 issue（#1111、#1106）
与 CI 的四项修正放进同一个发布：mcpp 2026.12.21.1，发布 PR 为 mcpp#1112。

本轮不改 openkal 的 ABI 与 openkal-musl（§9）。

## 2. 现状（测量与核实）

1. **构建并发。** 同一台机器、16 个处理器、同一个 gcc@16.1.0、不经构建缓存（`--no-cache`），33 个翻译单元：
   原生的 2026.12.13.2 为 6.7 s，映像形态的 2026.12.20.2 为 48 s，后者加 `MCPP_JOBS=16` 为 6.7 s。
   CI 上以 2026.12.20.2 构建本仓库的任务在 36 分钟时只完成 1652/2231 条边，超过 45 分钟的上限；同一 PR
   上以 2026.12.13.2 构建同一棵树用时 1704 s（mcpp#1112 的 CI）。
2. 原因有两层。mcpplibs.os 的映像实现 `src/openkal/machine.cpp` 让 `memory()` 与 `memory_available()` 直接
   返回「未知」，只问 openkal 并行度；而 openkal 自 0.23 起提供 `kal_memory_info`，openkal-linux、-macos、
   -windows、-freebsd 都填写总量与可用量。mcpp 的 `capacity::recommended_jobs` 把可用内存 0 读作「低于预留」，
   预算为 1；未写明并发数时，编译执行器的上限就是这个预算（2026.11.7.1 起对每种调度策略都如此）。
3. **复制的可执行属性（#1113）。** openkal-musl 的 `do_openat` 不使用创建模式（`port/src/okm_syscall.c:313`，
   `(void)mode`），`fchmod` 一律为 ENOSYS（同文件第 2387 行：描述符不记名字，`kal_fs_set_executable_at` 需要
   名字）。libc++ 的 `copy_file` 在目标不存在时以 `open(O_CREAT, 源的模式)` 带过模式（`operations.cpp:432`），
   目标存在时调用 `fchmod`（第 444 行）。于是映像里新复制的文件不可启动（Linux 上的 0664），覆盖已有文件时
   失败为「Function not implemented」（Windows 上 vendored 模式的第一个 DLL）。
4. 直接调用 `std::filesystem::copy_file` 的位置：mcpp 39 处、15 个文件；xlings 40 处；luban-os/base 21 处。
   mcpp 的 `src/build/graph_engine.cppm:146-154` 已就地补过一次（复制后 `os::fs::set_executable`，注释写明
   「A copy made by an ok image carries no mode」），其余位置没有。打包的 e2e 用例 30 覆盖 tar 格式；`--pkg-format
   dir` 打包后运行 `run.sh`、重新打包覆盖已有目录，都没有用例。
5. **emscripten 的依赖扫描（#1111）。** `clang::find_scan_deps`（`src/toolchain/clang.cppm:440`）只在前端旁边找
   `clang-scan-deps`；emsdk 的前端是 `<emsdk>/emscripten/em++`（`builtin.toml` 的 `frontend-dir = "emscripten"`），
   扫描器在 `<emsdk>/bin/`。扫描命令以前端为驱动，而 `em++` 是 emscripten 的 Python 前端，clang 不认它的 `-s…`。
   实测 emsdk 6.0.9 的 `em++ --cflags` 打印它交给 clang 的参数（`-target wasm32-unknown-emscripten`、
   `--sysroot=<emsdk>/emscripten/cache/sysroot`、`-iwithsysroot` 等），`<emsdk>/bin/clang++` 存在。
6. 同一类单元在 MSVC 行上于规划时被拒绝（`src/build/prepare/scan.cpp:182`：MSVC 不在规划时被要求扫描）。
   触发 #1111 的 `mcpplibs.mwrap` 总模块以 65 个 `#ifdef MCPP_FEATURE_<LIB>` 包住 `export import`，由
   `tools/gen_umbrella.py` 生成后提交在仓库里。构建程序经 `mcpp::has_feature` 与 `MCPP_FEATURES` 知道包的特性。
7. **特性的头文件目录（#1106）。** docs/06 规定表形式的特性只接受 `implies`、`forward`、`defines`、`sources`、
   `flags`、`requires`、`provides`、`tools`、`description`；#522 以「按规则不带链接参数与头文件目录」关闭，答案是
   `[feature-deps]` 拉进一个携带用法要求的依赖。一个包在一张图里只构建一份，特性取请求的并集；依赖的公开用法
   经每条边传给使用者（`src/build/prepare/graph_edges.cpp:321-350`）。
8. **CI。** 发布 2026.12.20.2 后的 main CI 与 mcpp#1112 的 CI 暴露四项，均已在 #1112 实现：Git Bash 的 GNU tar 把
   `D:\a\...` 读作主机 `D`（Windows upgrade 通道）；xlings 安装的 mcpp 复用 xlings 的 home，`mcpp self config
   --mirror` 按设计拒绝（`provider-not-owned`，bootstrap 与 fresh-install 的六处）；e2e 864 在共享 home 里遇到
   另一用例持锁时 `-q` 写出等待报告（SPEC-011 §2.1 要求写出）；upgrade 通道只在 `full` 集合运行，发布 PR 未带
   `ci:full` 时它首次运行在 main 上。`full` 集合的 Linux 单元分片以发布形态为被测程序，但没有一个用例断言并发数
   或以 `dir` 格式运行打包结果。

## 3. 共同的根与原则

两个回退的共同点：引擎代码直接用标准库向宿主提问（`std::filesystem::copy_file`、经 capacity 读内存的默认值），
在原生形态下答案正确，在映像形态下答案不同而调用者不知道。对应两条原则：

- **宿主语义只经 mcpplibs.os。** 复制、权限、内存这类答案随形态不同的问题，由 mcpplibs.os 以一个可移植的原语
  回答，mcpp、xlings、base 调用它；各仓库以检查脚本禁止直接调用（与 `check_path_identity.sh` 同型）。
- **发布形态的不变量由用例断言。** 以发布形态为被测程序的分片断言它们：冷构建的编译器上限等于预算、`dir`
  格式的打包结果能启动、覆盖打包成功。

## 4. 决定

| 编号 | 决定 | 推荐理由 |
|---|---|---|
| D1 | 映像的内存由 mcpplibs.os 0.4.18 经 `kal_memory_info` 回答 | 事实在 openkal 已有，缺的是可移植层的一次调用；修在答案的来源，所有映像程序受益 |
| D2 | 未知的内存不读作没有内存：并发预算只按处理器，执行器不等待，以 `build/memory` 说明 | 「未知」与「零」是两种状态；做得少必须说出来（AGENTS §2），写明并发数且阈值为 0 时不说 |
| D3 | mcpplibs.os 0.4.18 增加 `fs::copy_file`，复制内容并保留「能否启动」，覆盖经临时文件与改名完成，不经 `fchmod` | openkal 把可执行建模为节点属性，改名替换在每个宿主上可用；可移植的语义归可移植层，一次实现三个仓库共用 |
| D4 | mcpp、xlings、base 的复制全部改走 D3，删去 graph_engine 的就地补丁，各加检查脚本 | 一个机制；就地补丁已证明会漏（§2 第 4 条） |
| D5 | 工具链载荷的数据增加扫描器与扫描驱动的位置；扫描参数向驱动询问（emscripten 为 `em++ --cflags`），每进程一次 | 位置是载荷的事实，进数据；参数由驱动给出，与 `runtime_archive_path` 向驱动询问同理，不在引擎里写死 target 与 sysroot |
| D6 | mwrap 的总模块改由 `build.mcpp` 按启用的特性生成，删去 `gen_umbrella.py` 与提交的生成文件 | 普通导入不需要编译器扫描，在 MSVC 与 emscripten 上同样成立；生成器在 mcpp 之内、不提交生成文件 |
| D7 | 特性可以带 `include_dirs`；它们进入包自身的编译，并只经请求了该特性的边传给使用者 | 包的构建仍按并集共享；头文件根不泄漏给未请求的使用者，避免 `<openssl/ssl.h>` 被遮蔽；复用既有拼写 |
| D8 | 发布 PR 带 `ci:full`；发布形态的分片增加 D10 的不变量用例 | upgrade、reuse 通道与发布形态只在 `full` 运行 |
| D9 | 本轮的 mcpp 改动全部进 mcpp#1112，版本 2026.12.21.1；每个其他仓库一个 PR | 发布 PR 已含 CI 修正与 D2；依赖链只走一遍 |

## 5. 设计

### 5.1 内存与并发（D1、D2）

- **mcpplibs.os 0.4.18**（os#40，已提交）：`src/openkal/machine.cpp` 的 `memory()` 取 `kal_memory_status()` 中
  `present` 写明的 `total_bytes`，`memory_available()` 取 `available_bytes`；`platform_test` 在映像中也要求
  内存已知。本地 `mcpp test --target x86_64-openkal`：19 个程序、36 个用例通过。
- **mcpp**（#1112 的 ba70ea3b，已提交）：`capacity::memory_known()` 判定系统是否告知了内存；未知时内存预算不
  约束并发。规划在内存未知、且并发数未写明或阈值大于 0 时报告 `build/memory`，说明后果与写明并发数和
  `[build] memory_threshold = "0"` 的做法。单元测试 `RecommendedJobs/UnknownMemoryBoundsNothing`。
- **实测**：本树打成 x86_64 映像（仍为 os 0.4.17）构建 §2 第 1 条的工程，7.0 s，并出现 `build/memory`；os 0.4.18
  进入依赖链后，四个宿主上内存已知，不再出现该说明，执行器的内存阈值在映像中生效。
- 规范：SPEC-004 §9 第 19 条 v1.38（「未知的内存禁止被读作没有内存」）；docs/04 的 `jobs` 与 `memory_threshold`
  两节（中英文），并改正「未写明并发数交给后端默认」一行：编译器数等于 `auto` 的预算（2026.11.7.1 起）。

### 5.2 复制的可执行属性（D3、D4）

**原语。** `mcpplibs::os::fs::copy_file(from, to, copy_options)`，返回 `result<void>`：

| 选项 | 含义 |
|---|---|
| `replace`（缺省开） | 目标存在时替换：写到同目录的临时名，再以 `publish`（改名）替换；没有原子改名的卷上先删后写 |
| `keep_executable`（缺省开） | 源可启动时目标也可启动：原生为源的模式位，映像为 `fs::info` 的 `executable` 经 `set_executable` 写到目标；卷不记录该属性时（`caps().executable` 为假）不写，也不算失败 |
| `keep_time`（缺省关） | 目标的修改时间取源的（graph_engine 的链接或复制需要） |

原生实现可以委托 `std::filesystem::copy_file`，再补上 `replace` 的改名语义；映像实现复制字节，不依赖创建模式，
也不调用 `fchmod`。失败带 `errc` 与路径，与 os 的其余原语一致。os 的测试在原生与 `x86_64-openkal` 下各断言：
可启动的源复制后仍可启动；覆盖一个已存在的目标成功；只读的源复制后目标可写。

**调用方。** mcpp 的 39 处、xlings 的 40 处、base 的 21 处逐一改走该原语；mcpp 删去 graph_engine 的就地补丁。
每个仓库增加 `check_copy_primitive.sh`（mcpp 放在 `.github/tools/`，其余按各自约定），禁止在源码里直接调用
`std::filesystem::copy_file`、`copy` 与 `permissions`，以 CI 的门执行。mcpplibs.os 本身不受此限。

**用例**（D8）：发布形态的 Linux 分片与 Windows e2e 各一个用例：`--mode self-contained --pkg-format dir` 打包、
移动目录后运行 `run.sh`；在同一目录再打包一次（覆盖）成功。
**规范**：SPEC-014 写明「复制进包的文件保留能否启动；覆盖已有的输出成功」；docs/10 一句陈述（中英文）。

### 5.3 emscripten 的依赖扫描（D5、D6）

**数据。** `[[toolchain.payload]]` 增加两个可选键，与 `frontend-dir`、`frontends` 同一处：

```toml
[[toolchain.payload]]
name          = "emsdk"
# ...
scanner          = "bin/clang-scan-deps{exe}"   # 相对载荷根；缺省为前端旁边的 clang-scan-deps
scan-frontend    = "bin/clang++{exe}"           # 扫描命令的驱动；缺省为前端本身
scan-flags-query = ["--cflags"]                 # 前端打印其交给 clang 的参数所用的词；缺省不问
```

**引擎。** `find_scan_deps` 按载荷数据定位扫描器；`p1689::scan_command` 的驱动取 `scan-frontend`，参数为
「前端以 `scan-flags-query` 回答的 clang 参数 + 单元自己的参数」，回答每进程缓存一次（以前端路径与查询词为键）。
查询词是数据而不是引擎里的 emscripten 分支：另一个包住 clang 的前端写它自己的词。没有这些键的载荷，行为与
现在相同。报错文字从「has no clang-scan-deps」改为写出查找过的位置与载荷键。
**用例**：单元测试（数据解析与命令组装）；e2e 在 emscripten 上构建一个条件导入的模块单元（`requires: emsdk`）。
**规范**：SPEC-016 的载荷键表；docs/20 的 emscripten 一节（中英文）。

**mwrap（D6，mcpplibs/mwrap 的 PR）。** `build.mcpp` 读取启用的特性，按 `catalog.toml` 的次序写出总模块
`mcpplibs.mwrap` 的源码（只含启用特性的 `export import`），以 `mcpp::source` 加入；删去 `src/mwrap.cppm`
与 `tools/gen_umbrella.py`。导入集合进入构建程序的重跑键，特性变化时重写。它只用已有的构建程序接口，不依赖
本轮的引擎改动，因此与 #1111 的修正互不阻塞；两者合起来，总模块在 MSVC、emscripten 与其余工具链上都不需要
编译器扫描。

### 5.4 特性的头文件目录（D7）

**语法。** mcpp.toml 的表形式与 Form B 的 `features.<f>`：

```toml
[features.asio]
defines      = ["WOLFSSL_ASIO"]
sources      = ["src/wolfio_asio.c"]
include_dirs = ["wolfssl"]          # 与包级 include_dirs 相同的相对路径与通配
```

**语义。**

1. 特性的 `include_dirs` 与包级的同一解析规则，按特性名的次序排在包级目录之后，同一目录只出现一次。
2. **包自身的编译**取并集中每个启用特性的目录：包只构建一份，它的翻译单元看到的是它真正的配置。
3. **使用者**只经请求了该特性的边收到这些目录：一条边的 `features`，以及它保留的默认特性（`default-features`
   不为假时，`default` 中的特性算作该边请求）；互斥组解析后，一条边收到它请求过且最终启用的那些特性的目录。
   之后沿该使用者的边按 `visibility` 继续传播，与依赖的其他公开用法相同。
4. 只因别的使用者请求而启用的特性，不把目录给未请求的使用者。
5. 目录进入接收者的编译参数，因此进入其指纹；包自身的配置键随并集变化，与 `defines`、`sources` 相同。
6. 一个特性仍不带链接参数（#522 的规则不变）；docs/06 的规则改写为「特性不带链接参数；它带的头文件目录
   只到达请求它的边」。

**兼容。** 写了新键的描述符在 2026.12.21.1 之前的 mcpp 上被 `xpkg parse` 报为未知键；mcpp-index 在其最低
mcpp 版本越过 2026.12.21.1 之前不接受该键（与 #522 当时写明的发布顺序同型）。
**用例**：TOML 与 Form B 两种写法；特性关与开的使用者；两个使用者一个请求一个不请求（后者看不到目录）；
默认特性；互斥组；经 `visibility = "public"` 的传递。新的清单键进 surface 台账，由 C++ e2e 覆盖。
**规范**：SPEC-004 的特性条款 v1.39；docs/06（中英文）的表形式键列表与规则句。

### 5.5 CI（D8）

已在 #1112：Windows 上交给 tar 的归档名用 POSIX 写法（`fetch_release.sh`、`upgrade_lane.sh`、
`install_pinned_mcpp.sh`）；`install_released_mcpp.sh` 经 xlings 写镜像，六处调用者去掉被拒的一行；864 声明
`s::own_home()`。待加：§5.2 的打包用例；并发不变量用例：发布形态下 `mcpp build --verbose` 的调度行写出的编译器
上限等于预算，且在多处理器的 runner 上大于 1（不测时间，不随负载抖动）。

## 6. 仓库、PR 与次序

| 仓库 | PR | 内容 | 依赖 |
|---|---|---|---|
| mcpplibs/os | #40（扩充） | 0.4.18：§5.1 的内存（已提交）+ §5.2 的 `fs::copy_file` 与测试 | — |
| mcpplibs/mcpp-index | 新 | os 0.4.18 条目 | os 的标签、GitHub release 与 GitCode `mcpp-res/os` |
| luban-os/base | 新（本地已有 os 钉版的提交） | os 0.4.18（9 个清单）+ 21 处复制改走原语 + 检查脚本 | mcpp-index 的指针提供 0.4.18 |
| openxlings/xlings | 新 | base 修订（10 个清单）、os 0.4.18（3 处）、40 处复制改走原语、检查脚本；发布 2026.12.21.1（4 处版本） | base 合入 |
| openxlings/xim-pkgindex | 新 | xlings 2026.12.21.1，之后 mcpp 2026.12.21.1 | 各自的 release 与 GitCode |
| mcpp-community/mcpp | #1112 | CI 四项、864、§5.1、§5.2 的调用方与用例、§5.3 的引擎与数据、§5.4、os 0.4.18 钉版（6 处）、libxlings `v2026.12.21.1`、版本 2026.12.21.1 | xlings 的标签 |
| mcpplibs/mwrap | 新 | §5.3 的总模块生成 | 无（已有接口） |

发布 PR 的 CI 中，「以最新发布构建本树」的任务构建的是 2026.12.20.2，仍会超时；它在 2026.12.21.1 发布、索引
提供之后的 main CI 上通过。这是本轮已知的唯一红项，合入时写明。

## 7. 验证项

| 编号 | 内容 | 判据 |
|---|---|---|
| V1 | 映像的冷构建并发 | §2 第 1 条的工程在 2026.12.21.1 的 bundle 下与原生相差在 10% 以内，不出现 `build/memory` |
| V2 | 以 2026.12.21.1 构建本树 | bootstrap 任务在 45 分钟内完成 |
| V3 | 打包的可执行属性 | Linux：`dir` 格式的 `lib/ld-linux-*.so.*` 与程序可启动，`run.sh` 运行；Windows：vendored 覆盖打包成功 |
| V4 | 复制原语 | os 在原生与 `x86_64-openkal` 下的三项断言；三个仓库的检查脚本为零 |
| V5 | emscripten 扫描 | #1111 的复现工程构建成功；未写新键的载荷行为不变 |
| V6 | mwrap 总模块 | `mcpplibs.mwrap` 依赖在 MSVC、emscripten、gcc、llvm 上构建；特性切换时总模块重写 |
| V7 | 特性的头文件目录 | §5.4 的六个用例 |
| V8 | 干净环境 | xlings 与 mcpp 的 clean room（安装、构建、运行、测试、索引依赖、doctor、信号的退出码），mcpp-index 的 installed-template 检查以 2026.12.21.1 通过 |

## 8. 任务与依赖

```
T1 os#40 扩充 fs::copy_file ──► T2 os 合入·标签·release·GitCode ──► T3 mcpp-index ──► T4 base（钉版+复制）
                                                                                      │
T5 mcpp#1112：§5.2 调用方、§5.3、§5.4、用例（可与 T1–T4 并行，本地验证）             ▼
                                                                         T6 xlings（base 修订、os、复制、发布）
T7 mwrap 总模块生成（独立）                                                          │
                                                                                      ▼
                                          T8 #1112 钉版 os 0.4.18 + libxlings v2026.12.21.1 + 版本 → full CI → 自审 → 合入
                                                                                      │
                                          T9 发布 → GitCode → xim-pkgindex → 重跑 main CI → V1–V8 → 关闭 #1113、#1111、#1106
```

## 9. 不采用的方案

- **在 openkal ABI 中增加按描述符设置可执行属性的接口。** 规范、四个宿主实现、运行器的绑定与移植层都要改；
  D3 的改名替换不需要它。
- **openkal-musl 把创建模式的执行位映射为可执行属性。** 移植层对权限的既有判断是「不能如实给出的请求拒绝而不
  取整」；`open` 的模式若部分映射，会把 0700 取整为对所有类别可启动。消费者经 D3 显式写出属性，不依赖该映射。
- **只在 pack 里再补一处。** §2 第 4 条表明就地补丁会漏；三个仓库共一百处复制。
- **mcpp 自己求值 `#ifdef MCPP_FEATURE_*` 以避开扫描。** 部分预处理是模拟，结论可能在其他宏参与时出错。
- **#1106 按并集公开传播（issue 的原写法）。** 图中任一使用者打开特性，所有使用者的搜索路径都多出该根，重现
  请求者要避免的遮蔽；D7 以同一拼写给出隔离的语义。
- **#1106 维持 `[feature-deps]` 加只导出路径的包。** 同一份源码下载、解压两次，两个包须锁同一版本。

## 10. 需要评审者判断的

1. **D7 的语义。** 特性的头文件目录经请求的边传播，取代 issue 写的并集传播；接受则 #522 的规则句改写为
   「特性不带链接参数；它带的头文件目录只到达请求它的边」，SPEC-004 的特性条款随之升为 v1.39。
2. **D5 的键名。** `scanner`、`scan-frontend`、`scan-flags-query` 三个新键，与既有的 `frontend-dir`、
   `frontends` 并列；是否与 SPEC-016 载荷键的既有拼法一致，请对照。
3. **D3 的原语形状。** `fs::copy_file(from, to, copy_options)` 的三个选项与缺省（替换开、保留可启动开、
   保留时间关）；它进入 mcpplibs.os 的公开面，之后按 os 的兼容承诺演进。
4. **范围。** 本文把 §2 的全部问题放进 2026.12.21.1 与一轮依赖链：os 0.4.18 同时带内存与复制原语，xlings 与
   base 的复制改造随各自的钉版 PR 完成，mwrap 的总模块生成同期提交。xlings 映像下的复制路径尚未实测
   （其安装多经归档解包），改造前以 V9 先测。

另增验证项：

| 编号 | 内容 | 判据 |
|---|---|---|
| V9 | xlings 映像下的复制路径 | 改造前后各一次：一个以复制（而非解包）放置程序的安装，程序可启动；覆盖安装成功 |
