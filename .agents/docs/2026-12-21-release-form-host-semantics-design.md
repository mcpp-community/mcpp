---
subject: ecosystem
status: landed
---

# 发布形态的宿主语义：2026.12.22.1 的跨仓库修正

**日期：** 2026-12-21 · **状态：** 已实施：2026.12.22.1 与 2026.12.22.2 已发布，发布后的核对见[收尾与 CI 架构](2026-12-22-round-closing-and-ci-architecture-design.md)第 12 节（修订 18） ·
**相关规范：** SPEC-004（§3.1.1 链接形态、§9 第 19 条、特性）、SPEC-014（打包）、SPEC-011（并发与等待的报告）、SPEC-016（目标、提供者与工具链载荷的数据）；
mcpplibs.os 的 `docs/design.md`；openkal SPEC 第 11 条第 6 项（属主）与 `fs.h` 的 `KAL_INFO_EXECUTABLE` ·
**相关用法：** docs/04、06、10、20、21、30、32 及其中文对照 ·
**作为证据的 issue：** mcpp#1113、#1111、#1106（#522 的既有决定）、#1114（mcpp 一侧）、#1115、#1119、#1120、#1122、xlings#790 ·
**相关 PR：** mcpp#1112（复用为 2026.12.22.1 的发布 PR）、mcpplibs/os#40（0.4.19）、mcpplibs/mcpp-index#1114（以任一发布清扫索引）、mcpp-community/setup-mcpp#4、mcpplibs/mwrap#57、openkal-org/openkal-linux#6、#7、#9、mcpplibs/mcpp-index#1121、openkal-org/openkal-platform（0.33.6） ·
**对照：** 设计 2026-12-18（镜像发布、libxlings 与来源身份）；设计 2026-07-08（扫描后端：一个后端、按工具链选驱动）

## 修订记录

| 修订 | 日期 | 内容 |
|---|---|---|
| 1 | 2026-12-21 | 初稿：2026.12.20.x 发布后暴露的四个问题与 CI 的四项修正 |
| 2 | 2026-12-21 | 多角度评审：扫描改用 SDK 自带的程序；特性的目录与 `defines` 同一种传播；复制原语去掉 `keep_time` |
| 3 | 2026-12-21 | issue 只作证据；资源事实一个定义，Linux 的核算在 os 中只有一份；扫描程序成为 `tools` 的角色；复制不同步磁盘 |
| 4 | 2026-12-21 | 按模型重组：四个根问题归为三个不完整的模型与一道缺失的门（§3）。扫描收敛为设计 2026-07-08 规定的一个后端，三种驱动由一个组装器给出，规划与构建共用，MSVC 在规划时的拒绝随之消失（D5）；mwrap 的改动不再由本文的根问题推出（D6）；宿主契约的门落在 os 的 CI（两种形态对同一期望）与各仓库数据化的调用检查上；V10 改在 os 的 CI 上决定。新增实施方案（§6） |
| 5 | 2026-12-21 | 评审结论写入 §10：六项全部采纳。程序驱动的记录去向按性能、合理性、稳定性、架构与演进比较后定为「取自标准输出，由执行器发布」，理由与测量写入 §5.3 与 §2 第 5 条 |
| 7 | 2026-12-21 | #1115 并入（§2 第 17 条、§5.7、D12 至 D16）：持有 home 的程序里，库调用按进程的工作目录推断项目、传输层从进程环境读下载界限，两者都违背「作用域与设置由调用写明」；映像中名字的根与父目录按 POSIX 规则解析，Windows 上丢失盘符；std 预编译只读标准输出，已知原因的说明永远读不到诊断；setup-mcpp 在声明了 mcpp 的检出中只装到 home。mwrap 的库根保留在树中（D6 的调整，§5.3） |
| 8 | 2026-12-21 | mcpplibs.os 的版本为 0.4.19：#40 与 #41（任意 IPv4、IPv6 地址的 TCP）一起合入，一次发布，不发布中间的 0.4.18；各处钉版与文中的版本随之改为 0.4.19 |
| 9 | 2026-12-21 | 验证中的两个发现（§2 第 18 条，D17，§5.8）：base 的「树下复制」在非 Linux 与映像中失去了标准库复制碰巧给出的两条读法（放进目录；树内指向树外的链接被拒绝），按 `isolation.cppm` 写明的规则补上（base#12）；okrun 按启动记录启动系统的程序时把链接的名字作为第一个参数，CMake 由此找不到自己的根，改为程序自己的路径（openkal-image 0.8.4），注册表的入口随之 |
| 10 | 2026-12-21 | 并入 xlings#790：单文件入口把 home 作为映像读取的覆盖值交给映像（`__entry-home`），命令行的 `--home` 只设环境变量而被覆盖值压过，隔离的运行写进了用户的 home；`--home` 撤去入口交来的覆盖值，作为原始 home 经定位文件解析，与 `XLINGS_HOME` 相同（§2 第 18 条，§5.8，E5）。运行器换版本时名字随之改指也在 E5（xlings 2026.12.21.2） |
| 11 | 2026-12-21 | 本机 e2e 的发现（§5.8「布置名字的库」）：注册表只在声明改变时重新布置，布置规则由所链接的库给出；库改变而入口不变时，已有的偏差无人修正。记录增加 `layout`，较新的库重新布置一次；e2e 用例随之 |
| 12 | 2026-12-21 | 完整 CI 的两个发现（§5.9）：复制经 openkal 的可执行属性后，openkal-linux 对表外的格式（NFS 等）不声明该属性，NFS 上复制出的程序不能启动，原生与映像相同；openkal-linux 0.28.4 为记录模式的网络与集群格式声明它，0.28.5 再声明链接与第二个名字，openkal-platform 0.33.6 把它纳入版本组，xlings 的 door 写明下限，mcpp 的缺省平台随之，候选 bundle 在 NFSv3 上构建（G6、G7、B9、V20）。bootstrap（2026.12.13.2）的 home 缓存不随 xlings 的版本区分，恢复出的注册表副本只能启动它自己那一版的映像；键写明 xlings 的版本与钉版（B9） |
| 13 | 2026-12-21 | 完整 CI 与 #1119 的两个发现（§5.10）：映像形态下拆分 BMI 的编译把监督进程当作一个程序启动，图中的 `--self $mcpp` 在映像里是运行器与映像两个词，监督进程只得到运行器，立即结束（`ActualGccMixedCapacityUsesOwnedUnits`，本机可复现）；改为以引擎自己的启动词启动。#1119 并入：从包缓存放置的 BMI 保留了此前在同一位置编译的 BMI 的生产者键，导入者把它当作编译的那一个，单元缓存给出按另一个编译的单元（`CRC mismatch`）；放置新的字节时先删去该键（B10、V21） |
| 14 | 2026-12-22 | #1120 并入（§5.11，D18、D19）：映像在 Windows 上对存储之外以路径命名的工具链停在规划。映像中的标准库把 `D:/` 读作卷与根目录、它自己的父目录，`root_path` 却合成 `/`；从编译器向上找存储的遍历以「名字等于 `root_path`」结束，在 `D:/` 处不结束。向上的遍历以「名字是它自己的父目录」结束，根取自路径模块，门禁止路径模块之外的 `root_path`；#1115 所述原因随之更正。以路径命名的工具链在 `--target` 为它本来的目标时编译构建程序（B11、G9、V22） |
| 15 | 2026-12-22 | 完整 CI 的一个发现：bench 的 mcpp 臂在 home 的构建缓存上测 `cold`。自 2026.11.21.1 起该缓存跨删除的 `target/` 放置工程的单元，种子构建之后的 `cold` 格不编译任何单元（0.36 s，`noop` 为 0.22 s），harness 的不变量（`cold` ≥ 2 倍 `noop`）随机器的快慢时过时不过，此前的发布引擎同样复现。适配器以 `MCPP_BUILD_CACHE=local` 运行每一次 mcpp 构建（B12）。windows-aarch64 的候选用例由转译运行的 PowerShell 取架构，得到 X64，okb 由 x86_64 的运行器运行；改取注册表中系统环境的 `PROCESSOR_ARCHITECTURE`（B12） |
| 16 | 2026-12-22 | #1122 并入（§5.12，D20）：工作空间中链接形态的陈述者是选中的成员，被另一成员带进构建的成员与第三方包同等，它依赖边上的 `linkage` 被忽略；同一工作空间按 `-p` 与 `--workspace` 构建出两种形态（本机：`-p halo-host` 产出 `libquill.so`，`--workspace` 把它静态链入 `libhalo.so`）。陈述者改为工程：根包与这次构建包含的工作空间成员（B13、V23）。发布版本随之为 2026.12.22.1 |
| 17 | 2026-12-22 | 2026.12.22.1 发布之后的发现（§5.13，WP-I）：同一进程中两个作用域共用一个目录表，包被装进工作目录（索引清扫中的多数失败）；`statfs` 以根的卷作答，Android 应用沙箱里读到 48 MB；按名字启动的参数上限 516 个字。三处都在 mcpp 之外修正，2026.12.22.2 取用它们，并增加用例 1202；清扫以候选 bundle 在打标签之前进行 |
| 6 | 2026-12-21 | 实施中的测量写回：V10 在原生与 openkal-musl 的宿主安排下都不成立，os 增加 `fs::remove_tree`（§2 第 9、16 条）；复制的代价按测量写为界（§2 第 13 条）；`config.toml` 的私有模式一处列为例外。#1114 的 mcpp 一侧并入：A1 即 #1113；A4 的机制已测得，构建目录的引擎改为「以角色命名的运行器加映像」（D10、§5.6）；A2、A3 本机不复现，由新发布在索引清扫中的结果决定（WP-H）。配置一侧（B1、C）不在本文。新增 WP-H：mcpp-index 升级到 2026.12.22.1 并清扫验证 |

## 1. 范围

mcpp 自 2026.12.20.1 起以 openkal 映像发布（openkal bundle 与 okb），在 Linux、macOS、Windows 上经 okrun
运行。发布形态的变化使引擎的三个模型露出缺口：它们此前成立，靠的是原生形态下的巧合，而不是写下来的定义。
本轮补齐这三个模型并加上缺失的门，发布为 mcpp 2026.12.22.1，发布 PR 为 mcpp#1112。

libxlings 链接进 mcpp 的进程，它对宿主的调用与 mcpp 自己的在同一个映像里运行；xlings 一侧的修正因此是 mcpp
发布形态正确性的一部分。

边界：不改 openkal 的 ABI 与 openkal-musl；发布的依赖链不经过 openkal 的宿主实现与 okrun。okb 形态由用户
已装的 okrun 运行，mcpp 的正确性因此不能依赖某个 okrun 版本里的修正。

同一轮还处理 mcpp-index 以 2026.12.20.2 清扫约 130 个成员时找到的 mcpp 一侧问题（#1114 的 A 组）；该 issue 中属于配置
一侧的（描述符向未声明依赖的查询 B1、索引自己的修正 C）不在本文。发布之后，mcpp-index 升级到 2026.12.22.1 并以
同一清扫验证（WP-H）。

每个仓库一个 PR，提交作为检查点；没有另行成文的后续。

## 2. 现状（测量与核实）

1. **构建并发。** 同一台机器、16 个处理器、同一个 gcc@16.1.0、不经构建缓存（`--no-cache`），33 个翻译单元：
   原生的 2026.12.13.2 为 6.7 s，映像形态的 2026.12.20.2 为 48 s，后者加 `MCPP_JOBS=16` 为 6.7 s。
   CI 上以 2026.12.20.2 构建本仓库的任务在 36 分钟时只完成 1652/2231 条边，超过 45 分钟的上限；同一 PR
   上以 2026.12.13.2 构建同一棵树用时 1704 s（mcpp#1112 的 CI）。
2. 原因有两层。mcpplibs.os 的映像实现让 `memory()` 与 `memory_available()` 直接返回「未知」；mcpp 的
   `capacity::recommended_jobs` 把可用内存 0 读作「低于预留」，预算为 1；未写明并发数时，编译执行器的上限就是
   这个预算。执行器在每个编译器启动前等待可用内存达到 `memory_threshold`（缺省 1 GiB），最多一分钟；可用量
   未知时直接放行（`detach_codegen.cppm` 的 `await_memory`）。
3. **复制的可执行属性（#1113）。** openkal-musl 的 `do_openat` 不使用创建模式（`port/src/okm_syscall.c:313`），
   `fchmod` 一律为 ENOSYS（第 2387 行）。libc++ 的 `copy_file` 在目标不存在时以 `open(O_CREAT, 源的模式)` 带过
   模式，目标存在时调用 `fchmod`。于是映像里新复制的文件不可启动，覆盖已有文件时失败为「Function not
   implemented」。
4. 直接调用标准库复制（`copy_file`、`copy`、`copy_symlink`）的位置：mcpp 55 处、19 个文件；xlings 38 处、25 个
   文件，其中 37 处在 libxlings（安装器在跨卷时由改名退到复制，下载的暂存、脚本包与解包的硬链接退路都是
   复制）；luban-os/base 19 处、9 个文件。`--pkg-format dir` 打包后运行 `run.sh`、重新打包覆盖已有目录，都没有
   用例。
5. **扫描程序（#1111）。** `clang::find_scan_deps`（`src/toolchain/clang.cppm:440`）只在前端旁边找
   `clang-scan-deps`。emsdk 的前端是 `<emsdk>/emscripten/em++`，LLVM 的工具在 `<emsdk>/bin/`；找不到扫描
   程序，emscripten 就是 clang 系中唯一不走扫描边（dyndep，缺省开启）的行。emscripten 自 4.0.3 起自带
   `emscan-deps`，上游称它为 clang-scan-deps 的替身：去掉 emcc 自己的词（`-s…`），补上 emcc 会交给 clang 的
   参数（目标、sysroot、端口的头文件目录），再启动 clang-scan-deps。在 emsdk 6.0.9 上实测：
   - `emscan-deps -format=p1689 -- em++ -std=c++23 [-DWITH_A] -sUSE_SDL=0 -c m.cppm -o m.o` 正确读出条件
     导入。
   - 它把 `-o x` 并成 `-ox` 后交给 clang-scan-deps，后者拒绝：记录只能从标准输出取。clang-scan-deps 本身在
     每个版本上都把记录写到标准输出，`-o` 自 LLVM 17 才有。
   - 它不展开响应文件：响应文件里的 `-s…` 原样到达 clang，被拒绝。
   - 直接以 `bin/clang-scan-deps -- bin/clang++` 扫描拒绝 `-s…`；`em++ --cflags` 的回答随同一命令行上的设置
     变化。
   - 每个单元 48 至 55 ms，直接启动 clang-scan-deps 为 5 ms，`em++ --precompile` 为 60 ms。
   - 记录的两种去向在 clang-scan-deps 上等价：同一个单元（三个标准头文件、一个导入）各扫描 40 次，`-o 文件`
     每次 14.2 至 14.5 ms，标准输出写到文件每次 13.9 至 14.5 ms，两份记录逐字节相同。CMake 对 clang 的
     扫描规则同样取标准输出，先写临时名再改名，并注明原因：扫描失败时不能动原有的记录，ninja 假定失败的
     命令不改它的输出（CMake 3.28 `Compiler/Clang-CXX.cmake`，其 issue 25419）。
6. 同一类单元在 MSVC 行上于规划时被拒绝（`src/build/prepare/scan.cpp:182`）。`mcpplibs.mwrap` 的总模块以 65 个
   `#ifdef MCPP_FEATURE_<LIB>` 包住 `export import`，由 `tools/gen_umbrella.py` 生成后提交在仓库里。
7. **特性的贡献（#1106）。** 表形式的特性接受 `implies`、`forward`、`defines`、`sources`、`flags`、`requires`、
   `provides`、`tools`、`description`。两类贡献各有规定：`defines` 是接口开关，进入包的 `publicUsage`，按特性的
   并集到达每个使用者（`features.cpp:646`、`graph_edges.cpp:340`）；`flags` 是按通配的私有编译参数，不传播。
   包级的 `include_dirs` 进入 `publicUsage`，`private_include_dirs` 从中扣除。#522 的规则是「特性不带自由的
   链接与编译参数，因为启用不同特性的两个使用者必须能共享同一份构建」。
8. **CI。** 发布 2026.12.20.2 后暴露四项，均已在 #1112 实现：Git Bash 的 GNU tar 把 `D:\a\...` 读作主机 `D`；
   xlings 安装的 mcpp 复用 xlings 的 home，`mcpp self config --mirror` 按设计拒绝（六处）；e2e 864 在共享 home
   里遇到另一用例持锁时写出等待报告；upgrade 通道只在 `full` 集合运行，而集合只由 `ci:full` 标签决定
   （`ci.yml` 第 103 行）。`full` 集合的 Linux 单元分片以发布形态为被测程序，但没有用例断言并发数或以 `dir`
   格式运行打包结果。
9. **移植层对文件与权限的回答，对照引擎的调用。**

   | 调用 | 映像中的回答 | mcpp 的调用处 | 结论 |
   |---|---|---|---|
   | `open` 的创建模式 | 不使用 | 经标准库复制，55 处 | D3、D4 |
   | `fchmod` | ENOSYS | libc++ 的复制覆盖已有目标 | D3、D4 |
   | `chmod` 以 0755 等模式字替换 | ENOSYS（只接受「全部可启动」与「全部不可启动」） | 置执行位 4 处 | D4：`mark_executable` |
   | `chmod` 加属主写位 | 节点只读时 ENOSYS | 改写已暂存的程序之前 2 处；删除只读树之前 1 处 | 前 2 处在 D3 之后不再需要（副本可写）；后 1 处见 V10 |
   | `chmod` 把目录收为 0700 | ENOSYS | 2 处（单文件缓存、临时目录） | 属主检查在两种形态下都成立；列入允许清单并写明 |
   | `stat` 的链接数 | 恒为 1 | `stage.cppm` 的「目标是硬链接则不原地写」 | D3 的改名替换不原地写，这一判断不再被依赖 |
   | 删除只读文件（Windows） | openkal-windows 以 POSIX 语义删除，未带「忽略只读属性」 | git 的包文件在 Windows 上只读 | 按代码推断会失败，未实测：V10 |
   | `statfs`、文件映射 | 回答；无调用 | — | 无差异 |

   `OPENKAL_MUSL_TRACE=enosys` 只报告没有分支的调用号；本表的拒绝都是有意的分支或无声的不用，不在它的
   报告里。
10. **os#40 的 CI。** 23 个任务 20 个通过；macOS 的三个任务在 `keep_time` 的断言处失败（原生与映像）。
    `keep_time` 在三个仓库中没有调用者。
11. **工具按角色定位。** `[toolchain] tools = { ar = … }`（mcpp#755）与载荷自述（`.mcpp-toolchain.json` 第 2 版
    的 `tools`）已经是同一张「角色到程序」的表，角色是封闭的：`cc`、`cxx`、`ld`、`ar`、`ranlib`、`nm`、
    `objcopy`、`strip`、`as`；未知角色被拒绝并列出全部角色（`toml.cppm:445`）。写明的角色优先于按布局的推断
    （`registry.cppm` 的 `binutils_tool`）。扫描程序不是角色，只有「前端旁边的 `clang-scan-deps`」一条推断。
    同一根在 emsdk 上还有一处：归档器按「前端旁边的 `llvm-ar`」推断，`<emsdk>/emscripten/` 下没有，于是构建
    用 PATH 上的 `ar`（`ninja_backend.cppm:2300`），而载荷自带 `bin/llvm-ar`。
12. **资源事实在两种形态下的定义。**

    | 事实 | 原生（os） | 映像（openkal 的宿主实现） |
    |---|---|---|
    | 处理器，Linux | `/sys/devices/system/cpu/online`：机器在线的全部 | 亲和掩码内的 |
    | 内存总量，Linux | `MemTotal` | `MemTotal` 与本控制组 `memory.max` 的较小者（仅 v2、不看祖先与 `memory.high`） |
    | 可用内存，Linux | `MemAvailable` | `MemAvailable` 与 `memory.max − memory.current` 的较小者 |
    | 可用内存，macOS | 空闲页加不活跃页 | `kern.memorystatus_level` 的百分比乘总量 |
    | 可用内存，Windows | `GlobalMemoryStatusEx` | 同左 |
    | CPU 配额（`cpu.max`） | 不看 | 不看 |

    `memory.current` 含该组的文件缓存。本机的会话所在的组（`memory.max` 59.4 GiB）实测：匿名内存 3.7 GiB，
    文件缓存 37.4 GiB，`MemAvailable` 51.5 GiB，`memory.max − memory.current` 为 14.6 GiB；只读 5 GiB 文件
    （不分配内存）后，后者降到 9.6 GiB，`MemAvailable` 不变。组的缓存只在触到上限时才回收，所以这个差值随
    读写降到零。os 0.4.19 让映像取用 openkal 的这个回答之后，设了内存上限的控制组（容器、Kubernetes、部分
    桌面会话）里预算会回到 1，并且每个编译器启动前都等满一分钟（第 2 条）；0.4.17 之前因为「未知」反而不等。
    同一组的 `cpu.max` 为 30.4 个处理器，两种形态都不看。
13. **同步磁盘的代价。** os#40 现有的 `copy_file` 在改名前调用 `kal_stream_flush`，它在文件上是 `fsync`。
    2000 个 16 KiB 的文件，临时名加改名：不同步 61 至 65 ms，每个文件同步一次 1369 至 1396 ms（NVMe、
    ext4）。标准库的复制不同步。字节的复制方式没有差别：1 GiB、页缓存已热，内核复制 296 至 306 ms，1 MiB
    读写循环 299 至 304 ms。实现之后测得：2000 个 1 KiB 的文件，临时名加改名的 `copy_tree` 为 76 至 96 ms，标准库的复制
    为 25 至 27 ms；系统调用的记录表明差别是每个文件多一次目录操作（建临时名与改名，标准库只建一次），不是额外的
    读写。
14. **扫描的三种驱动、两处组装。** 设计 2026-07-08 规定「P1689 一个后端，按工具链选驱动」。现状：
    `p1689::scan_words` 组装 GCC 的内建扫描与 clang-scan-deps 两种；MSVC 的 `/scanDependencies` 在
    `ninja_backend.cppm` 的扫描规则里就地拼出；规划时的扫描（`scan_file`，读条件导入，mcpp#1026）只走
    `scan_words`，因此 MSVC 在扫描边上可用而在规划时被拒绝（第 6 条）。规划时的扫描以
    `run::capture_exec` 启动，不带工具链的环境。
15. **os 已有的部件。** os 的 CI 以 `OS_EXPECT_*` 环境变量把宿主的期望传给测试，同一份测试在原生与映像下各
    运行一次（映像的任务在 linux-x86_64、linux-aarch64、macos-arm64、windows-x86_64 上）。`fs` 已有
    `rename(from, to, replace)` 与 `place(from, to)`（在目标旁建好的项发布到目标名，从不覆盖），os#40 的复制
    另写了一份「不替换的改名」。
16. **实施中的测量（修订 6）。**
    - 只读树的删除：标准库删除一棵含只读目录的树，原生（glibc）失败为 permission denied，映像中失败为 directory not
      empty；os 的宿主安排（openkal-musl 作为原生目标的 C 库）里 `chmod` 同样被拒绝。V10 因此不经 CI 即有结论。
    - 资源：本机会话的组里原生与映像的回答相同（16 个处理器、63 790 297 088 字节、可用 34.0 与 33.7 GB）；读 6.8 GB
      文件后可用量变化 0.14 GB，而 `memory.max − memory.current` 变化 2.8 GB；`cpu.max` 30.4 使处理器为 31；`taskset`
      之下两种形态都为 2。
    - #1114 的 A4：xlings 安装的 2026.12.20.2（okb）构建的目录里，`engine/epoch-4/mcpp` 是 `~/.xlings/bin/xlings`
      （xlings 的入口程序，7.4 MB）的副本，旁边是映像与启动记录 `mcpp.okrun`。入口程序按被启动的名字分派：名为
      `mcpp` 时作为 shim，找不到记录就交给 `$HOME/.xlings` 中的 xlings 映像；`$HOME` 没有 xlings 时以「no xlings
      image found」失败（与报告相同），有时启动的是安装的 mcpp 而不是构建目录的引擎。同一副本名为 `okrun` 并以映像为
      第一个参数时正常启动；openkal-tools 的 okrun 0.8.3 名为 `mcpp` 时同样不读启动记录（「__compiler-cap cannot be
      opened」），以映像为参数时正常。
    - #1114 的 A2：本机 glibc 2.39，以 2026.12.20.2 在新的 home 中取得 `compat.expat`（含安装钩子）成功；解包在进程内
      经 libarchive 完成，libarchive 带 liblzma。报告的失败在 ubuntu-26.04（glibc 2.43）上、经 xlings 提供者，本机
      未复现；A3 在同一条腿上。
17. **#1115（mwrap 以 2026.12.20.2 运行 CI，修订 7）。** 排除 UP-18 本身（#1027 已登记）与 W4 中描述符的来源（mwrap 的事）。
    - W1：映像中的 libc++ 按 POSIX 规则读名字，`D:/a/b` 没有根，`parent_path` 逐级退到 `D:`；`path_identity::beneath`
      以此上溯，读到 `D:` 时 `read_link` 的回答使后续名字成为 `/a/...`，系统回答 not found，`--strict` 失败。原生的
      2026.12.13.1 以 Windows 规则读名字，不出现。mcpplibs.os 已有按宿主规则的 `generic`、`is_absolute`、`within`，
      没有根与父目录。
    - W2b：持有 home 的程序（mcpp）里，libxlings 的 home 作用域调用在配置重读时从进程的工作目录向上找项目
      （`config_scope.cpp` 的走查），找到检出中的 `xlings.toml` 即进入该项目：单元测试中，从一个声明了 `[[index]]` 的
      项目下方调用 home 作用域的 `index::repos`，列出了该项目的索引（修正前红、修正后绿）。报告中检出被改写的具体写入者
      在本机以原生与 2026.12.20.2 映像各复现一次均未出现；推断本身违背 libapi 已写明的「作用域从不取自进程的工作目录」。
    - W2a：setup-mcpp 以 `xlings install mcpp -g` 装到 home，再在检出中以 shim 检查版本；检出的项目文件声明了 mcpp，
      shim 按项目的环境回答「未安装」。这是两个作用域按设计分开，缺的是 action 对「检出声明了 mcpp」的处理。
    - W3：`run_capture_command` 以 `stdout_err_shown` 运行预编译：诊断在标准错误，只到终端；UP-18 与 gcc 非 ASCII
      路径的说明按捕获的输出判断，因而在每条路径上都不出现，不止构建程序的一条。
    - W4：mcpp 为安装写明每个来源的连接与空闲界限（8 s、30 s，`XLINGS_DOWNLOAD_*`）。库形态下这些变量只给子进程
      （`set_child_environment`），luban.http 以 `std::getenv` 读它们，读不到，回到连接 30 s 与读取 30 s 的缺省；
      一个不发字节的来源因此超过 mcpp 自己的 45 s 看门狗，安装停在第一个来源，CN 镜像未被尝试（日志中的
      「attempt 1」）。来源列表中镜像本在其后。
18. **验证中的发现（修订 9）。**
    - xlings#789 的 CI：base 的 `copy_into_beneath`（`isolation_none.cpp`：macOS、Windows、ok 映像；xlings 的
      Linux 发布是 okb）改走 os 的复制后，`subos cp a box:/tmp/` 报 `is a directory`：标准库的 `copy` 把一个是目录的
      目的地读作「放进去」，os 的复制替换所给的名字。同一处，经树内指向树外的链接复制本应被拒绝，旧实现的拒绝
      只因该链接恰好指回源文件（标准库拒绝把文件复制到它自己），os 的复制写临时名再改名，复制得以完成
      （`DomainProducer` 验收）。`isolation_linux.cpp` 以 `openat2` 持有 `isolation.cppm` 写明的规则，`isolation_none`
      没有。
    - 本机 e2e「库包向其他构建系统描述自己」：经 mcpp 注册表的名字启动的 CMake 4.5.1 报 `Could not find CMAKE_ROOT`，
      所找的模块目录在 okrun 的目录下。注册表的每个名字是指向 okrun 的链接，旁边是启动记录；okrun 0.8.1 至 0.8.3
      启动记录所指的系统程序时以名字（链接）为第一个参数（openkal-image `docs/names.md`），CMake 由第一个参数求自己
      的根。经同一记录启动 Python，`sys.orig_argv[0]` 为链接；经 xlings 原生的 shim 启动，为程序自己的路径。两种 shim
      对同一个问题有两个回答。
    - xlings#790：单文件入口启动映像时以 `__entry-home <dir>` 把 home 交给映像，映像据此设置 `Config::override_home`；
      命令行的 `--home <DIR>` 只设置 `XLINGS_HOME`，而覆盖值优先于环境变量，`--home` 被静默忽略。测量：
      `xlings __entry-home <A> --home <B> self init` 修正前布置的是 A。同一个问题（本次运行的 home）有两个写入者，
      优先的一方不知道另一方。

## 3. 根问题：三个不完整的模型与一道缺失的门

**方法。** issue 与回退是证据，不是规格。每一项先问模型是否有缺口、缺口是否通用；设计落在缺口上，不落在
报告者建议的写法上。

三个模型的缺口同型：一个集合靠历史上的枚举成立，而不是靠一条写下来的准则；准则没有写，所以集合之外的
情形（另一种形态、另一个 SDK、另一个键）无处落脚。

| 模型 | 它本应是什么 | 缺口 | 证据 | 决定 |
|---|---|---|---|---|
| **宿主契约** | 引擎向宿主提的问题是一个封闭的集合，每个问题一个定义、一个回答者（mcpplibs.os），两种形态回答相同 | 契约没有写下来：引擎直接问标准库；os 对同一事实在两种形态下定义不同；有的回答被读成另一种状态（未知读作零） | 并发回退；#1113；§2 第 9、12、13 条 | D1 至 D4 |
| **工具链的工具与扫描** | 工具按角色定位，写明的优先于推断；扫描是一个后端，按工具链选驱动（设计 2026-07-08） | 扫描程序不是角色，只有一种布局的推断；三种驱动分在两处组装，规划时只认其中两种 | #1111；emsdk 的归档器取自 PATH；MSVC 在规划时的拒绝；§2 第 11、14 条 | D5 |
| **特性的贡献** | 特性是包配置中可叠加的一部分，能贡献 `[build]` 中「值可叠加、只说包自己的树」的键 | 集合是枚举出来的，满足准则的 `include_dirs` 缺席 | #1106；§2 第 7 条 | D7 |
| **库的作用域与设置** | 持有 home 的程序以调用写明作用域与变量；库内的每个读者只读调用给的 | 核心在库调用中仍按进程的工作目录推断项目；传输层从进程环境读界限，而库只把变量给它启动的程序 | #1115 W2b、W4 | D12、D13 |
| **门** | 被发布的形态就是被测的形态，它的不变量有用例，是否运行由数据决定 | 发布形态只在一个由标签选择的集合里运行，且没有断言不变量的用例；映像形态的引擎靠启动它的运行器按名字分派而成立 | 用户先于 CI 遇到两个回退；#1114 的 A4；§2 第 8、16 条 | D8、D10，以及每个模型自己的门 |

每个模型的补法也同型：准则写在一处，一个机制实现它，一道门阻止绕过。

| 模型 | 准则写在 | 一个机制 | 门 |
|---|---|---|---|
| 库的作用域与设置 | libxlings 的 libapi（作用域）；luban.http 的 `DownloadOptions`（设置是值） | 嵌入时不走查；下载器以核心的环境视图填写选项 | libxlings 的消费者测试；下载器的单元测试 |
| 宿主契约 | os 的 `docs/design.md`（契约表） | os 的原语；能共用实现的共用实现，不能的共用定义 | os 的 CI：同一份测试在两种形态下对同一个期望；各仓库的调用检查 |
| 工具与扫描 | SPEC-016 | 一个角色解析函数；一个扫描组装器，规划与构建共用 | 单元测试；目标矩阵的各行 |
| 特性的贡献 | SPEC-004 的特性条款 | 启用时并入包级的同名键 | surface 台账；未知键的报告 |
| 发布形态 | docs/92 与 `ci.yml` | 不变量用例；构建目录的引擎在每个运行器下以同一命令启动 | 版本文件的改动选择完整集合；索引以候选发布清扫 |

原则：

- **系统自己的回答优先于重建它。** 可用内存取系统的估计，不自己把页数加起来；SDK 提供了完成某件事的入口时，
  数据指向它，引擎不重建该 SDK 的命令行。
- **未知不是零，做得少不是无声。** 一个没有得到的回答不被读成一个数；因此而少做的事以 `diag::degraded` 说出。
- **容量与压力分开。** 规划时的预算回答「这台机器给这个程序多少」，启动编译器前的等待回答「现在够不够」；
  两者读同一组事实，用户的写明值覆盖前者，阈值控制后者。
- **一种贡献一种传播，一个概念一张表。** 不为一个键另立传播规则，不为一个工具另立定位方式。

## 4. 决定

| 编号 | 决定 | 推荐理由 |
|---|---|---|
| D1 | 资源事实在 os 中各有一个定义：处理器是程序可以运行的（亲和掩码，再以 CPU 配额为界）；内存总量是环境给的上限；可用内存是系统的估计与「上限减工作集」的较小者。Linux 的核算在 os 中只有一份，原生与映像共用 | 修在事实的来源；`上限 − 已用` 把可回收的缓存算作已用；一份实现使两种形态相同，也不依赖用户已装的 okrun |
| D2 | 未知的内存不读作没有内存：预算只按处理器，执行器不等待，以 `build/memory` 说明；调度行写出处理器数、可用量与总量，以及起约束作用的一项 | 「未知」与「零」是两种状态；用户看得到并发数从何而来，才谈得上覆盖它 |
| D3 | os 增加 `fs::copy_file(from, to, replace = true)` 与 `fs::copy_tree`：复制内容并保留「能否启动」，经同目录的临时名与改名放到目标名上；不同步磁盘；不替换的情形经已有的 `place` | 与 `rename` 同形，复用 os 已有的部件；改名替换在每个宿主上可用，不写穿链接；逐文件同步慢 22 倍而标准库本来不同步 |
| D4 | mcpp、xlings、base 对宿主的这一类调用全部改走 os；各仓库一个数据化的调用检查：一张表列出禁止直接调用的标准库函数与替代它的原语，一张清单列出获准的例外与理由 | 契约要有门；表是数据，下一类调用加一行而不是再写一个脚本 |
| D5 | 扫描是一个后端：三种驱动（GCC 的内建扫描、MSVC 的 `/scanDependencies`、角色 `scan-deps` 的程序）由一个组装器给出，规划时与构建时共用。扫描程序成为 `tools` 表的角色；内置的载荷条目可以带同一张表；程序驱动的记录一律取自标准输出 | 完成设计 2026-07-08 已规定而未收敛的后端；不增加键；每个行在规划时都能回答条件导入；emsdk 写明它的工具，归档器不再取自 PATH |
| D6 | mwrap 总模块的库表改由 `build.mcpp` 按启用的特性生成（`mcpplibs.mwrap.enabled`），是 mwrap 仓库独立的整理 | D5 之后它在每个工具链上都能构建，不再是本文根问题的一部分；依据是「生成器在 mcpp 之内、不提交生成文件」的既有规则 |
| D7 | 特性表接受 `include_dirs`；特性启用时它们并入包的 `include_dirs`，此后与包级目录没有区别 | 按准则补齐集合；与 `defines` 同一种传播；实现是一次合并 |
| D8 | 改动版本的 PR 自动选 `full` 集合；发布形态的分片增加不变量用例 | 标签是人的步骤，版本文件的改动是数据 |
| D9 | 本轮的 mcpp 改动全部进 mcpp#1112，版本 2026.12.22.1；每个其他仓库一个 PR，提交作为检查点 | 依赖链只走一遍 |
| D10 | 映像形态的引擎在构建目录中是「以角色命名的运行器 `okrun` 加映像」，图里的 `$mcpp` 是这两个词，构建程序的 `${mcpp.self}` 展开为这两个元素；启动记录 `mcpp.okrun` 删去 | 运行器按名字分派是运行器的事（xlings 的入口名为 `mcpp` 时是 shim，okrun 0.8.3 不读记录）；以映像为参数在每个运行器上同义，不依赖 `$HOME` 里的 xlings |
| D12 | 持有 home 的程序里，没有写明项目的调用就是 home 的作用域：配置不从工作目录走查、不读 `XLINGS_PROJECT_DIR` | 作用域是调用的参数；工作目录是命令行的推断。修在核心读配置的一处，不在 mcpp 一侧改变工作目录（进程级，且对其他线程不成立） |
| D13 | 下载的每项界限是调用方写明的值：luban.http 的 `DownloadOptions` 增加 `idleTimeoutSec`、`spaceCheck`，不再读进程环境；xlings 的下载器以核心的环境视图（库形态下是调用写明的变量）填写 | 库不读进程环境，界限在两种形态下同义；镜像回退因此在 mcpp 的看门狗之前发生 |
| D14 | 名字的根与父目录按宿主的规则：os 增加 `fs::root`、`fs::parent`；`path_identity` 在映像形态中以它们分解名字，原生形态保持标准库（其规则即宿主的） | 规则只有一份（os 已有 `generic`、`within`）；原生形态的拼写不变，不扩大改动面 |
| D15 | std 预编译读两个流；已知原因的说明由一个函数（`precompile_failure_note`）按诊断给出；成功时的标准错误照旧显示 | 说明附在失败产生的一处，每条调用路径都得到它 |
| D16 | setup-mcpp 遇到声明了 mcpp 的检出：所声明的版本装到 home 与项目（检出中 `xlings install`），两处检查；`version` 只能是该版本或 `latest` | 两个作用域按设计分开，action 负责两者一致；`projectScope: false` 的文件不构成项目 |
| D17 | 两处「同一个问题两个回答」按已写明的一方统一：base 的树下复制在每个宿主上持有 `isolation.cppm` 的规则（逐级检查路径，放进目录如 cp）；okrun 启动记录所指的系统程序时以程序自己的路径为第一个参数，映像仍得名字；mcpp 注册表的入口取 okrun 0.8.4，注册表的记录写明布置名字的库版本，较新的库重新布置一次（§5.8） | 规则早已写明，缺的是一方的实现；程序观察到的第一个参数与直接以路径启动它时相同，shim 才是透明的 |
| D11 | 发布之后 mcpp-index 升级到 2026.12.22.1，以它的全量清扫（含 ubuntu-26.04 的 llvm 分片）验证；#1114 的 A2、A3 由清扫的结果决定：仍失败则在本轮定位并修正 | 本机不复现，清扫是报告者的环境；结论以测量为准，不以推测修改 |
| D18 | 名字的根取自路径模块（`path_identity::root`，映像中为 os 的 `fs::root`）；向上的遍历在名字等于它的父目录处结束；`check_path_identity.sh` 拒绝路径模块之外的 `root_path` | 根是它自己的父目录，在任何规则下成立；映像中标准库的 `root_path` 丢卷名，以它为条件的遍历与推导都错 |
| D19 | 以路径命名的工具链在 `--target` 为本机的架构与系统、且它为该目标构建时编译构建程序；为另一台机器构建时以 `host-tool-toolchain` 拒绝并点名 `bootstrap` | 命名构建本来就用的目标不改变任何事（e2e 295）；目录不是安装解析的写法 |
| D20 | 链接形态由工程陈述：根包与这次构建包含的工作空间成员（选中或被依赖带入）依赖边上的 `linkage`；工程之外的包的陈述被忽略并警告；两条不同的陈述被拒绝；不增加键 | 成员是工程自己的代码，它的映像在本次构建中；陈述与选择无关；冲突的两方都是正确性所需，没有可取的先后 |

## 5. 设计

### 5.1 宿主契约：资源（D1、D2）

**契约表**（写入 os 的 `docs/design.md`；`machine` 与 `fs` 的注释随之改写）。本轮写下的行：

| 问题 | 定义 | Linux | macOS | Windows |
|---|---|---|---|---|
| `machine::processors()` | 这个程序可以运行的处理器 | 亲和掩码内的在线处理器，再以 `cpu.max` 的配额（上取整）为界；物理核数与异构的判定限于同一集合 | 现状 | 现状 |
| `machine::memory()` | 环境让这个程序使用的上限 | `MemTotal` 与控制组上限的较小者 | `hw.memsize` | 现状 |
| `machine::memory_available()` | 现在不挤占其他程序、也不换出自己的工作集就能得到的量 | `MemAvailable` 与「上限 − 工作集」的较小者 | 内存压力的级别乘总量（两种形态相同） | 现状 |
| `fs::copy_file`、`fs::copy_tree` | §5.2 | 一份实现 | 同左 | 同左 |
| `fs::set_executable` | 节点能否启动 | 已有 | 已有 | 已有 |

控制组上限是该组及其可见祖先的 `memory.max` 与 `memory.high` 中最小的一个；工作集是 `memory.current` 减
`memory.stat` 的 `inactive_file`（与 Kubernetes 判定驱逐时用的量相同）。v1 的层级读对应的文件。没有上限时
回答就是系统的估计。

**实现。** Linux 的核算是 os 里的一个纯函数：输入 `/proc/meminfo`、`/proc/self/cgroup`、`cpu.max` 与各级控制组
文件的文本，输出处理器的界、总量与可用量。原生与映像都调用它：映像在 Linux 宿主上经 os 自己的读文件得到
这些文本（os 在映像中已这样读 `/proc/self/status`），其余宿主上仍问 `kal_memory_info`。处理器的亲和掩码在
原生取 `sched_getaffinity`，在映像取 openkal 的并行度。上限与配额每进程读一次；用量每次调用读两个小文件，
且只在存在上限时。

**门。** 核算函数以固定文本测试（v1、v2、嵌套、`max`、文件缓存占满上限、极小配额）。os 的 CI 把宿主自己的
回答作为期望传入（`OS_EXPECT_PROCESSORS` 取自 `nproc`，`OS_EXPECT_MEMORY` 取自系统的工具），同一份测试在原生
与映像下各断言一次；另在 `taskset` 之下各运行一次。

**预算**（mcpp）。策略不变：预算是处理器与「可用内存减预留，除以单任务用量」的较小者；执行器在启动前等待
可用内存达到阈值。改动三处：`memory_known()`（ba70ea3b，已提交）；是否报告 `build/memory` 的判定抽成纯函数
并加单元测试；`--verbose` 的调度行写出所用的数与起约束的一项。用户的控制仍是既有的四层：`--jobs` 与
`MCPP_JOBS`、`[build] jobs`、`config.toml`、引擎的预算；`memory_threshold` 同理，`"0"` 不等待。

**规范。** SPEC-004 §9 第 19 条 v1.38；docs/04 的 `jobs` 与 `memory_threshold` 两节（中英文），写明处理器与
内存取的是程序被允许使用的量。

### 5.2 宿主契约：复制与模式（D3、D4）

**原语**（mcpplibs.os `fs`，返回 `result<void>`，失败带 `errc` 与两个路径）：

```cpp
result<void> copy_file(const path& from, const path& to, bool replace = true);   // 与 rename 同形
struct tree_options { bool replace = true; bool follow_links = false; };
result<void> copy_tree(const path& from, const path& to, tree_options = {});
```

语义：

1. 复制字节。源可启动时副本可启动（节点属性；卷不记录它时不写，也不算失败）；副本可写，不论源是否只读；
   修改时间是复制的时间，与标准库相同。
2. 副本先写到目标所在目录的临时名 `<目标名>.tmp-<16 位十六进制>`（独占创建），属性写在临时名上，再改名到
   目标名。失败时临时名被删去；进程被终止时它留下，名字不匹配任何源码通配，下一次复制不复用它。
3. 改名替换的是名字，不写进原有的文件：目标是硬链接时它的其余名字不变，目标是符号链接时被替换的是链接
   本身。读者遇到的是旧文件或完整的新文件。
4. 不同步磁盘。需要持久的调用者在复制之后调用 `fs::sync`；`write_atomic` 与 `publish` 的持久性不变。
5. `replace = false` 时目标已存在即失败，经 `place` 完成；os#40 里另写的那份「不替换的改名」删去。
6. `copy_tree` 建目录、按 `copy_file` 复制文件；链接按原样重建，或在 `follow_links` 下跟随。
7. 实现只有一份，经 openkal 的调用完成，原生与映像相同。

与 os 的规则对照：R0（不重复标准库所做的）成立，因为标准库的复制带 POSIX 模式，在映像中既不保留可启动
也不能覆盖；R1 成立，原语只在 `os::fs`，并由已有的 `place` 与 `rename` 组成；名字以 UTF-8 进出（R7）。支持
块共享的卷上标准库的复制可能共享块，本原语不共享，写在 os 的设计里。

**删除只读的树（V10，在 os#40 的 CI 上决定）。** os 的 `fs` 测试增加一例：建一棵含只读文件的树，以标准库
删除，原生与映像在三个宿主上各一次。全部通过，则契约不增加一行，mcpp 里「先加写位再删」的一处列入例外
清单。映像在某个宿主上不通过，则 os 增加 `fs::remove_tree`（契约表多一行），mcpp 与 libxlings 的那一处改走
它；Windows 上的原因若是删除不忽略只读属性（§2 第 9 条），同时向 openkal-windows 提交 PR。

**调用方。**

- mcpp 增加 `mcpp.libs.copy`（`file`、`tree`、`mark_executable`），把 os 的条件转为调用者在诊断里使用的
  `std::error_code`；55 处调用改走它。`graph_engine` 在复制之后的标记保留并改经 `mark_executable`：它表达
  「这份副本是被启动的程序」。打包里改写已暂存程序之前的两处加写位删去（副本本来可写）。
- xlings 的 38 处、base 的 19 处同样改造。
- **调用检查。** 每个仓库一个 `check_host_calls.sh` 与两份数据：`host-calls.tsv` 逐行写「禁止直接调用的
  式样、替代它的原语、理由」（本轮两行：标准库的三个复制函数；`permissions(` 的写入）；
  `host-calls-allowed.tsv` 逐行写「文件、式样、理由」。mcpp 的例外是两处把目录收为属主可见的调用（属主
  检查在两种形态下都成立，目录的模式在映像中取宿主的缺省），以及 V10 通过时的那一处。检查作为 CI 的门。

**用例**：发布形态的 Linux 分片与 Windows e2e 各一个：`--mode self-contained --pkg-format dir` 打包、移动目录
后运行 `run.sh`；在同一目录再打包一次成功。os 的测试在原生与映像下断言语义 1 至 6，包括「覆盖一个硬链接后
它的另一个名字内容不变」与「2000 个小文件的 `copy_tree` 不慢于标准库的两倍」。
**规范**：SPEC-014 写明「复制进包的文件保留能否启动；覆盖已有的输出成功」；docs/10 一句陈述（中英文）。

### 5.3 工具与扫描：一个后端（D5）

**角色。** 不增加键。`tools` 表的角色增加 `scan-deps`：一个接受 clang-scan-deps 命令行、把 P1689 记录写到
标准输出的程序。这张表出现的三处都接受它，含义相同，写明的优先于推断，由同一个解析函数回答：

| 位置 | 已有 | 本轮 |
|---|---|---|
| 项目的 `[toolchain] tools`（按路径给出的工具链） | 九个角色 | 增加 `scan-deps` |
| 载荷自述 `.mcpp-toolchain.json` 的 `tools` | 同上 | 增加 `scan-deps` |
| 内置数据的 `[[toolchain.payload]]` | 没有 `tools` | 接受同一张表，作为没有自述或自述未写明时的回答，与 `frontend-dir` 的地位相同 |

emsdk 的条目：

```toml
[[toolchain.payload]]
name  = "emsdk"
# ...
tools = { scan-deps = "emscripten/emscan-deps", ar = "bin/llvm-ar", ranlib = "bin/llvm-ranlib" }
```

没有写明时的推断不变：前端旁边的 `clang-scan-deps`。项目的 mcpp.toml 没有新的键；`tools` 多一个可写的角色。
2026.12.22.1 之前的 mcpp 遇到这个角色按既有规则拒绝并列出它认识的角色。已安装的 emsdk 载荷不需要重装。

**驱动。** 扫描的驱动是三种之一，由工具链的族与角色的解析决定，引擎内部的事实，不是数据：

| 驱动 | 用于 | 命令 | 记录 |
|---|---|---|---|
| 编译器内建（GNU） | gcc 族 | 前端加 `-fdeps-format=p1689r5 …` | 编译器写到文件 |
| 编译器内建（MSVC） | msvc 族 | `cl /scanDependencies …` | 编译器写到文件 |
| 程序 | llvm 族，以及任何写明 `scan-deps` 的工具链 | `<scan-deps> -format=p1689 -- <前端> <单元的参数>` | 程序的标准输出 |

三种由 `p1689` 的一个组装器给出；`ninja_backend` 里就地拼出的 MSVC 命令并入它。规划时的扫描（读条件导入）
与构建时的扫描边调用同一个组装器，规划时带上工具链的环境。于是每个行在规划时都能回答条件导入，
`scan.cpp` 对 MSVC 的拒绝删去。

**记录的去向。** 程序驱动的记录取自标准输出，对每个 llvm 行相同，由引擎发布：规划时引擎启动扫描程序并读取
（标准输出与标准错误分开）；构建时编译执行器（`__compiler-cap`）启动它，把标准输出写到记录的临时名，扫描
成功后改名到记录文件，失败时原有的记录不动。执行器对扫描边总是存在（上限恒大于 0）。命令里不再有 `-o`，
也不经 shell 重定向。

可选的三种做法与取舍：

| 角度 | 一律取标准输出，引擎发布（采用） | llvm 行保留 `-o`，另以数据写明哪个程序只写标准输出 | 引擎先试 `-o`，被拒再取标准输出 |
|---|---|---|---|
| 性能 | 与 `-o` 无差别（§2 第 5 条的测量）；不多一个进程，执行器本来就包着扫描边 | 相同 | 被拒的程序每个单元多启动一次，或要缓存一次探测 |
| 合理性 | 标准输出是这类程序每个版本都有的接口，`-o` 自 LLVM 17 才有，替身不保证转交它 | 把一个程序的缺陷写成载荷的数据键 | 以失败作为判断，错误的 `-o` 与真正的扫描错误要靠文字区分 |
| 稳定性 | 只有一条路径，emscripten 走的就是每个 llvm 行在每次 CI 中都走的那一条；记录只在扫描成功后发布 | 标准输出的路径只有 emscripten 一行在走，CI 中只有一个宿主覆盖它 | 两条路径加一次探测，三处可错 |
| 架构 | 记录的去向是驱动的性质，不是数据；产物由执行器发布，与 BMI 相同，不由命令里的片段完成 | 新增一个键，且它描述的不是载荷的事实 | 引擎里出现「认得某类程序」的分支 |
| 演进 | 任何接受该命令行的程序都能担任角色（包装器、缓存、远程执行）；记录经过执行器之后，「记录未变则保留旧文件」可以沿用 BMI 的同一机制，使扫描边成为重建的终点 | 每出现一个新的程序就要判断它属于哪一类 | 同左 |

代价是这一处改动触及每个 llvm 行的扫描边。它的门是目标矩阵的各行与完整集合；`MCPP_NINJA_DYNDEP=0` 是用户
一侧的开关（§6.4）。

**后果。** emscripten 行有了扫描程序，进入其余 clang 行都在走的缺省路径：每个单元一条扫描边，代价见 §2
第 5 条；`MCPP_NINJA_DYNDEP=0` 仍是回到静态路径的开关。emscripten 的静态库改由载荷的 `llvm-ar` 归档。MSVC
行上条件导入的单元不再需要 `scan_overrides`。三者在 CHANGELOG 中写作行为变更。

**界限。** `emscan-deps` 不展开响应文件；mcpp 只在 Windows 宿主上给 gnu 方言的命令使用响应文件，而
emscripten 行在 CI 中只在 Linux 上运行。该项与它对 `-o` 的并写一起记入上游缺陷登记（mcpp#1027），Windows
宿主上的结论由 V5 的一次实测写明。emsdk 4.0.3 之前的载荷没有该程序，报错写出它的路径与 `[build]
scan_overrides` 的做法。

**用例**：单元测试（角色的解析与三处的优先次序；三种驱动的命令组装）；e2e：条件导入的模块单元在 gcc、
llvm、MSVC、emscripten 上构建并增量重建一次；目标矩阵中已有的 emscripten e2e 在扫描边之下通过；llvm 行的
全部既有用例在「取自标准输出」之下通过。
**规范**：SPEC-016 的载荷数据（`tools` 表）与扫描的三种驱动；docs/20 的角色列表、载荷描述符的 `tools`
与 emscripten 一节（中英文）。

**mwrap（D6）。** `build.mcpp` 按启用的特性写出模块 `mcpplibs.mwrap.enabled`（每个特性的模块按名字在
`modules/` 的单元中找到），`src/mwrap.cppm` 保留为库根并无条件地重导出它；删去 `tools/gen_umbrella.py` 与按
生成块选择测试的逻辑。库根留在树中，是因为没有库根的模块库在每个消费者的构建里都被警告（SPEC-008 W1，实测）。
它只用已有的构建程序接口，不在发布的依赖链上（mcpplibs/mwrap#57）。

### 5.4 特性的贡献：补齐集合（D7）

**准则。** 特性表接受 `[build]` 中满足两个条件的键：值可以叠加，且只说包自己的树。`sources`、`defines`、
`flags` 已在其中，`include_dirs` 满足同样的条件；链接参数与自由的编译参数不满足（#522 的规则不变）。

**语法。** mcpp.toml 的表形式与 Form B 的 `features.<f>`：

```toml
[features.asio]
defines      = ["WOLFSSL_ASIO"]
sources      = ["src/wolfio_asio.c"]
include_dirs = ["wolfssl"]          # 与包级 include_dirs 相同的相对路径与通配
```

**语义。**

1. 特性启用时，它的 `include_dirs` 并入包的 `include_dirs`：排在包级条目之后，特性之间按特性名的次序，同一
   目录只出现一次；合并发生在目录解析之前，因此解析规则、`private_include_dirs` 的扣除与沿边的传播都与
   包级条目相同。
2. 启用的集合就是决定 `defines` 的那个集合：包在图中解析出的特性并集，互斥组解析之后。包只有一份构建、
   一个配置，使用者看到的头文件与宏属于同一个配置。
3. 目录进入包自身与使用者的编译参数，因此进入指纹。
4. 条目必须落在包自己的树内（与包级条目同一检查）。
5. 一个目录若顶替另一个包的头文件（兼容层），它对整个程序是排他的；这由已有的 `provides` 与能力的排他
   检查表达，不由目录的传播范围表达。docs/06 给出这一写法。

**实现。** `features.cpp` 在应用启用特性的 `defines` 的同一处合并目录；`toml.cppm` 与 `xpkg.cppm` 解析新键，
键表各加一项。不改 `graph_edges.cpp`。
**兼容。** 写了新键的描述符在 2026.12.22.1 之前的 mcpp 上被 `xpkg parse` 报为未知键；mcpp-index 在其最低
mcpp 版本越过 2026.12.22.1 之前不接受该键。
**用例**：TOML 与 Form B 两种写法；特性关与开；两个使用者一个请求一个不请求，两者得到同一组目录与同一组
`defines`；默认特性；互斥组；`private_include_dirs` 扣除特性的条目；经 `visibility = "public"` 的传递。新的
清单键进 surface 台账。
**规范**：SPEC-004 的特性条款 v1.39 写下准则；docs/06（中英文）的键列表，规则句改为「特性表接受 `[build]`
中可叠加且只说包自己的树的键；链接参数与自由的编译参数不在其中」。

### 5.5 门（D8）

已在 #1112：Windows 上交给 tar 的归档名用 POSIX 写法；`install_released_mcpp.sh` 经 xlings 写镜像，六处调用者
去掉被拒的一行；864 声明 `s::own_home()`。

待加：

- 集合的选择：PR 改动 `modules/versioning/src/version.cppm` 时集合为 `full`，与带 `ci:full` 标签相同。
- 发布形态的不变量用例：§5.2 的打包两例；`mcpp build --verbose` 的调度行写出的编译器上限等于预算，在
  处理器多于一个、可用内存不少于预留加两份单任务用量的 runner 上大于 1（不测时间）。
- 各模型自己的门见 §3 的第二张表。

### 5.6 构建目录的引擎（D10）

**模型。** 构建目录的图以 `$mcpp` 启动引擎（编译执行器、BMI 比较、动作包装、暂存）；它指向该目录自己的引擎，
使引擎升级不改变命令（设计 2026-11-12 §17）。原生形态下引擎是一个程序；映像形态下引擎是运行器加映像。

**改动。** 映像形态时，`engine/epoch-<N>/` 中放运行器的副本，以它的角色命名（`okrun`，Windows 上 `okrun.exe`），
映像在旁边（`mcpp.<ext>`）；图写 `mcpp = <okrun> <image>`；动作包装与 `${mcpp.self}` 同样给出这两个词，`${mcpp.self}`
作为 argv 的一个元素时展开为两个元素。「这是否是本引擎」比较运行器与映像二者。启动记录不再写；原生形态不变。

**兼容。** 图在升级后由新引擎重写（引擎的版本在指纹中），旧目录里的 `mcpp` 与 `mcpp.okrun` 随新纪元目录删去。

**门。** e2e：完整集合（被测程序为发布形态）中，`$HOME` 没有 xlings 时构建、测试与打包成功；图里的 `$mcpp`
指向构建目录之下。单元测试：图的引擎绑定读回运行器与映像。

### 5.7 库的作用域与设置、名字的规则、失败的说明（D12 至 D16，#1115）

**作用域（D12）。** libapi 已写明「作用域是所问的那个，从不取自进程的环境变量或工作目录」，但配置在重读时仍从
工作目录走查项目。核心在 `load_project_config_` 中区分两种程序：命令行照旧走查；持有 home 的程序（`embed_environment`
之后）只认 `use_project` 写明的项目，否则没有项目。hook 的工作进程不经库打开 home，不受影响。
**用例**：libxlings 消费者测试——从一个声明了 `[[index]]` 的项目下方，home 作用域的 `index::repos` 不列出该索引，
该作用域的安装落在 home、项目旁不多出文件。

**设置（D13）。** luban.http 的下载选项是值：`connectTimeoutSec`、`idleTimeoutSec`、`lowSpeedLimitBytes`、
`lowSpeedTimeSec`、`spaceCheck`；库不再以 `std::getenv` 读 `XLINGS_DOWNLOAD_*`。xlings 的下载器以
`state_download_bounds` 从核心的环境视图（`utils::env_value`：命令行中是进程环境，库形态中是调用写明的变量叠在进程环境
之上）填写；写明的连接界限只降低调用方的值。**用例**：下载器的单元测试，四个变量写明后选项为所写，未写时空闲界限为零。

**名字（D14）。** os 0.4.19 增加 `fs::root`（通用拼写开头的根：`/`、`C:/`、`C:`、`//server/share/`）与 `fs::parent`
（去掉最后一个组成；根的父目录是根本身）。`path_identity` 的 `given`、`resolved`、`existing_part`、`beneath` 在映像
形态中以它们与 `ofs::generic`、`ofs::absolute` 分解名字，在原生形态中保持标准库（拼写、分隔符不变）。规范：
SPEC-020 v1.2 §2.5。**用例**：os 的
`fs_test` 在各宿主上断言两者；e2e 1199「依赖它的项目在其路径依赖之下以 `--strict` 构建」：成功、没有未决的身份问题、
检出在 `target/` 之外不变；完整集合中被测程序为发布形态，Windows 腿复现 W1。

**说明（D15）。** `run_capture_command` 以 `output_error_kept` 运行预编译；失败时两个流并入消息，说明由
`precompile_failure_note(diagnostics, command)` 给出；成功时标准错误经 `mcpp::ui::block` 显示。**用例**：单元测试以
UP-18 的诊断原文与 gcc 的 `INCLUDE-TRANSLATE` 诊断各得到说明，其他诊断不得到。

**setup-mcpp（D16）。** `declared_mcpp` 读检出的 `xlings.toml`（`[dependencies]` 的 `mcpp` 或 `"xim:mcpp"`，字符串或
`{ version = … }`）或 `.xlings.json`（`projectScope: false` 除外）。有声明时，所声明的版本先装到 home，再在检出中
`xlings install`，两处检查；缓存键取所声明的版本。**用例**：setup-mcpp 的 CI 任务 `declared`（Linux、Windows）。

**不在本文。** W4 中 `compat.xorgproto` 的来源是 mwrap 描述符的事；UP-18 本身已在 #1027。

### 5.8 树下复制的规则与启动记录的第一个参数（D17）

**树下复制。** `isolation.cppm` 写明：树内的路径不经任何一级链接解析，目的地上的链接被替换，路上的链接目录被拒绝，
复制出来的链接仍是链接；一个以分隔符结尾、或名为树中目录的目的地把文件收进去。`isolation_none.cpp` 以逐级检查
路径的各部分持有同一组规则：路上一部分是链接或 `..` 即拒绝；文件复制到以分隔符结尾或为目录的目的地时放进去；
宿主的源照旧跟随链接，复制出来的源保留链接。**用例**：base `tests/unit/test_platform_copy_beneath.cpp`（四例，
Linux 上为 `isolation_linux`，macOS 与 Windows 上为 `isolation_none`；不能建链接的用户报告跳过）；xlings 的
`SubosExec.Cp…` 与 `DomainProducer` 验收（okb、Windows）。

**启动记录的第一个参数。** okrun 0.8.4 启动记录所指的系统程序时，第一个参数是程序自己的路径，与直接以该路径启动
时相同，也与 xlings 原生的 shim 相同；映像仍得到启动它的名字，xlings 的映像据此作为 shim 回答。规范：openkal-image
`docs/names.md`。mcpp 注册表的入口是数据（`builtin.toml` 的 `[[default]] of = "okrun"`），改为 `okrun@0.8.4`；已有的
注册表在下一次启动时按新的路径重新写明入口（`ensure_runner`），home 的布局随之重建名字表。运行器不是 xlings 的构建，
旧版本的链接原先被读作他人的程序而保留，名字继续启动旧版本（测量：2026.12.20.2 做的注册表交给新的 mcpp 后，
`runner_entry` 已是 0.8.4，名字仍链接 0.8.3）；xlings 2026.12.21.2 把 home 持有的运行器其他版本列为先前的入口，指向它们
的链接（或无链接系统上的副本）随入口改指。**用例**：xlings `ShimIdentity.NamesOfAPreviousRunnerVersionFollowTheRunner`；
本机以 2026.12.20.2 做注册表、再以新的 mcpp 启动一次，`ninja`、`patchelf`、`okrun` 改指 0.8.4。openkal-image `tools/tests/names.py`（每个
宿主：程序的第一个参数是它自己的路径）；mcpp e2e「库包向其他构建系统描述自己」在注册表提供 CMake 的机器上通过。

**布置名字的库。** 注册表只在声明改变时重新布置，布置本身由 mcpp 链接的 libxlings 完成；布置的规则改变而入口不变时，
已有的偏差无人修正。测量：链接 xlings 2026.12.21.1 的 mcpp 把本机共享注册表的入口改为 okrun 0.8.4，该版本把指向
0.8.1 的名字读作他人的程序而保留；此后入口不变，链接 2026.12.21.2 的 mcpp 也不再布置，CMake 仍经 0.8.1 启动。
mcpp 的注册表记录（`.mcpp-registry.json`）增加 `layout`，即最后一次布置名字的库版本；`ensure_runner` 在入口相同且
记录的版本不低于所链接的库时不布置，否则与入口改变时一样重新布置一次。只比较高低而不比较相等，两个版本的 mcpp
共用一个注册表时不会轮流重布。**用例**：mcpp e2e `subos/a registry an earlier release of xlings' library laid out has
its names laid out again`（记录写明版本；记录为当前版本时名字不动；记录为更早的版本时，指向同一包另一版本的名字
改指入口并经入口启动 ninja）；本机共享注册表由新的 mcpp 第一次运行修正，e2e/pack 51 例通过。

**本次运行的 home（xlings#790）。** 本次运行的 home 只有一个回答：命令行的 `--home` 撤去单文件入口交来的覆盖值，
并设置 `XLINGS_HOME`，因而与该变量一样是原始 home，其定位文件照常生效，由本次运行启动的程序也看到同一个 home。
首次修正把 `--home` 直接写为覆盖值，跳过了定位文件，xlings 的 `HomeContext` 单元测试在 Linux 上因此失败；
e2e 直接以 `__entry-home` 调用，在被测程序就是入口的 Windows 上失败。**用例**：xlings e2e
`CliGrammar.TheStatedHomeWinsOverTheEntrysHome`（`--home <DIR>` 与 `--home=<DIR>` 各布置所述的 home，入口的
home 不变；条款 `CLI-HOME-STATED`）。

### 5.9 网络卷上的可执行属性；bootstrap 的 home 与 xlings 的版本

**网络卷。** 复制经 mcpplibs.os 的 `copy_file`，可执行属性经 openkal 的 `kal_fs_set_executable_at`（D3、D4）。openkal-linux
按内核报告的格式回答卷的属性，表外的格式取保守集合，其中没有 `KAL_FS_PROP_EXECUTABLE`：NFS 上设置该属性答
`kal_err_not_supported`，查询不报告它，`mark_executable` 按约定把「卷不记录」当作无事可做。测量：#1112 的完整 CI 中，
NFSv3 上的项目构建在第一步失败，构建目录的引擎（从本地盘复制到 NFS）`Permission denied`；原生形态此前经标准库复制，
模式随之复制，这是本轮引入的回归。映像形态经 bundle 的运行器取得 openkal，运行器由平台的版本组构建（0.33.5 为
openkal-linux 0.28.2），2026.12.20.x 的映像在任何卷上都不保留该属性（#1113），NFS 上至此仍然如此。

修在事实的来源：openkal-linux 0.28.4 为在存储处保留节点模式的格式声明该属性——NFS、Ceph、Lustre、GPFS、GFS2、
OCFS2、eCryptfs；0.28.5 为同一组格式声明链接与第二个名字（`KAL_FS_PROP_LINKS`、`MAKE_LINKS`、`HARD_LINKS`），内核在
那里做得到，未声明时 `kal_fs_hard_link` 在 NFS 上答 `kal_err_not_supported`，映像里经 C 库 `link` 以第二个名字发布的
程序被拒绝，而为 Linux 构建的同一程序不会；其余回答仍取保守集合（NFS 对打开着的名字改名而非删除；由服务器决定的
大小写与不替换的改名不能从类型得知）。FUSE、CIFS、9p 的模式由挂载选项或用户态程序决定，类型不能说明，不声明。原生构建在 os 的范围
（`>=0.28.1, <0.29.0`）内取得 0.28.5；openkal-platform 0.33.6 把它纳入版本组，mcpp 三个 openkal 提供者行的缺省平台
改为 0.33.6，bundle 的运行器（平台的 carrier）由此构建。xlings 的 bundle 在 Linux 上以 door 为运行器，door 按
`x86_64-linux-musl` 构建，openkal-linux 经 openkal-run 的缺省实现按范围解析；door 的清单写明 `>=0.28.5` 的下限，
发布 2026.12.21.3（G8）。**用例**：openkal-linux `a_network_volume_records_whether_a_node_may_be_started` 与
`a_network_volume_makes_links_and_second_names`（CI 挂载本机的 NFSv3 导出，以内核的记录为证；跳过即失败）；mcpp 的 `e2e nfs`（原生）；`candidate_smoke.sh` 在
`CANDIDATE_NETWORK_DIR` 下以候选 bundle 构建 NFS 上的项目，再把 bundle 装在 NFS 上构建一次（linux-x86_64）。

**bootstrap 的 home 与 xlings 的版本。** 钉版的 bootstrap（2026.12.13.2）在注册表中保存它在 `PATH` 上找到的 xlings 程序的
副本；2026.12.20 起该程序是 xlings 的入口，只启动 `$HOME` 中同一版本的映像。测量：2026.12.20.3 的入口在 `$HOME` 为
2026.12.21.2 时答「no xlings image found」（退出码 127）。release-form 与 hermetic 两个任务的 home 缓存以不含 xlings 版本
的前缀恢复，setup-xlings 取到 2026.12.21.2 后，bootstrap 的索引刷新失败，树要求的 mcpplibs.os 0.4.19 无从安装。两处的键
与 bootstrap-mcpp 一样写明 xlings 的版本与钉版（`.xlings.json`）；空的 home 中 bootstrap 以当前的入口重新保存副本，
本机测得通过。

### 5.10 拆分 BMI 的监督进程；包缓存放置的 BMI 的名字（#1119）

**监督进程。** gcc 的拆分调度（detach codegen）中，`bmi-compile` 在 BMI 发布后返回，编译由一个分离的监督进程
（`bmi-supervise`）跑完。监督进程是引擎再次启动，原先取图中 `--self $mcpp` 的一个路径；D10 之后映像形态的
`$mcpp` 是运行器与映像两个词，`--self` 只取到运行器，运行器把 `bmi-supervise` 当作映像，立即结束，等待方报告
「supervisor ended, status absent, log absent」。测量：#1112 的完整 CI 中 release 形态的
`DetachLifetime/ActualGccMixedCapacityUsesOwnedUnits` 失败，本机以本树的 bundle 复现，换回旧的运行器仍失败，
说明原因在映像一侧而非 openkal-linux。改为：监督进程以引擎自己的启动词启动（`mcpp::invocation::self_command()`：
原生为程序本身，映像为运行器与映像），规则不再写 `--self`。图由新引擎重写，旧图不会交给新引擎执行。
**用例**：上述单元用例以本树的 bundle 通过（本机）；e2e `modules/bmi` 直接调用 `bmi-compile` 不再传 `--self`。

**包缓存放置的 BMI（#1119）。** 导入者以「写出 BMI 的那次编译的键」（BMI 旁的 `.mcpp-unit`）称呼一个 BMI，
没有键时以字节称呼（GCC 的 BMI 每次编译字节不同）。从包缓存放置（stage）的 BMI 不是本次构建中任何一次编译写的，
放在此前编译出的 BMI 的位置上时，旧的键留在旁边，导入者把放置的 BMI 当作编译的那一个，单元缓存给出按另一个
BMI 编译的单元，此后每次构建都以 `CRC mismatch` 失败（报告：2026.12.13.2）。修正在放置一侧：写入新字节之前
删去目的地旁的生产者键（`unit_cache::Cache::placed`），写入失败时旧字节以内容称呼，只会未命中而不会错命中；
字节相同则跳过写入，键仍然称呼这些字节，保留。报告中的另一项建议（实例目录再以传播的定义区分）不采用：本树的
实例目录摘要取每个包编译命令携带的标志，即广播之后的 `privateBuild`（`-D__OPENKAL__` 与目标侧的头文件目录在其中），
报告中两种配置共用一个实例目录的情形未在本树复现（本机：工作区中 a 依赖 mcpplibs.cmdline，b 依赖 a 与
mcpplibs.os，`build -p a` 与 `build -p b` 得到两个构建目录、两个 cmdline 实例目录）；键的修正对任何「放置的字节替换编译的字节」都成立。**用例**：单元 `BuildStage/AStagedBmiDropsTheProducerKeyOfTheBytesItReplaces`。

### 5.11 存储之外以路径命名的工具链：向上的遍历与名字的根（#1120）

**现象。** 2026.12.20.2 的 bundle 在 Windows x64（MSYS2 UCRT64 的 GCC，`MCPP_TOOLCHAIN=path:D:/a/_temp/msys64/ucrt64`）
与 Windows on Arm64（Arm 的 GCC，`D:/a/_temp/arm-gcc-*`）上停在 `Planning`，okrun 报告主任务「不在任何等待的调用中」；
Linux 上同一工程构建成功。

**测量（mcpp#1121，临时的探测 PR）。** 本机 wine 不能复现：openkal-windows 以对目录句柄的 `NtLockFile` 判断锁，wine 9 与
wine 11 都答「未实现」，home 无法加锁。windows-2025 与 windows-11-arm 上，以 xlings 安装的 GCC（`mingw-gcc` 16.1.0，
`arm-mingw-gcc` 17.0.0）：留在 store 中时 20.2 与本 PR 的候选都完成规划；复制到 store 之外并以 `D:/…` 命名时，两版、
两种架构都停住。okrun 进程中一个线程持续运行（240 s 内约 4 分钟处理器时间），没有子进程；debug 日志止于
`probe: explicit compiler`。以 cdb 对该线程的指令指针取样 12 次，按 20.2 映像的符号表还原，全部落在
`mcpp::provider::xlings::paths::xpkgs_from_compiler` 与它调用的 `path::__parent_path`、`PathParser::increment`。

**原因。** openkal-llvm-runtime（0.19.1 起）的 libc++ 把「盘符、冒号、分隔符」开头的名字读作卷与根目录：`D:/a` 的
父目录是 `D:/`，`D:/` 是它自己的父目录；`root_path` 却在非 Win32 的分支里写成 `root_name().append("/")`，按 POSIX 的
拼接 `"/"` 替换前者，`D:/` 的根成为 `/`。遍历的条件是 `p.has_parent_path() && p != p.root_path()`，在 `D:/` 处恒真。
本机以同一个 libc++ 的映像（x86_64-openkal，Linux）复现：`D:/a/_temp/gcc-tree/bin` 走到 `D:/` 后不再前进，
`root_path` 为 `/`；`D:\a\…` 的拼写在 `D:\` 处结束，这是 home 的同形遍历（拼写取自启动器给出的 argv0）未停住的原因。
#1115 中「`D:/a` 的父目录退到 `D:`、所问的名字失去盘符」的原因是同一个 `root_path`：`resolved` 以它为起点拼接各级名字，
得到 `/a/…`；SPEC-020 §2.5 的叙述按此更正（v1.3）。

**决定。** D18：名字的根取自路径模块，向上的遍历在名字等于它的父目录处结束（根的定义，在原生与映像中都成立，且保持给定的
拼写）。引擎中以 `root_path` 判断或推导根的六处随之改正：`xpkgs_from_compiler`（停住的一处）、home 判定便携模式的遍历、
构建的根目录表（「不是根本身」）、打包时向上找许可文件、path 依赖查找自己的工作区时的上界（以 `/` 为界，`D:` 上的名字
都不在其下，查找未开始）、升级通道由 okb 的路径推出 xlings 的 home（失去盘符；改为取 `/data/xpkgs/xim-x-mcpp/` 之前的拼写）。
`check_path_identity.sh` 拒绝路径模块之外的 `.root_path()`。libc++ 的 `root_path` 在 openkal-llvm-runtime 中改正（G9），
作为它自己的补丁版本发布；openkal-platform 的下一个版本（另一条工作线已发布 0.33.7）取用它，本次发布钉 0.33.6，不级联：
引擎不再以 `root_path` 判断任何事，这一改正不改变本版的行为。

D19：探测中另一个结果——不写 `--target` 时以路径命名的 GCC 在两种架构上构建并运行带构建程序的工程，写上它本来的三元组
（`--target aarch64-windows-gnu`、`x86_64-windows-gnu`）时被拒绝：「toolchain spec 'path:…' is invalid for the build.mcpp
host resolve」。构建程序的宿主解析只认生态的写法，目录交给它只能失败。命名构建本来就用的目标不改变任何事（e2e 295），
因此 `--target` 为本机的架构与系统、且该工具链为它构建时，构建程序由它编译，与原生构建相同；为另一台机器构建时以
`host-tool-toolchain` 拒绝并点名 `bootstrap`（SPEC-006 §2.2.1 v0.16）。

**用例。** 候选 bundle 在 Windows 的两种架构上以 `D:/…` 拼写、store 之外的目录命名一个驱动（一个不是编译器的程序），
规划须在 180 s 内结束并拒绝它；单元 `PathIdentity/ARootIsTheHostsAndItsOwnParent`、
`XlingsStore/TheStoreAboveACompilerEndsAtTheRoot`、`Upgrade/AWindowsStorePathNamesItsHome`（不再拼接根）；
e2e 1200「以路径命名的工具链在它本来的目标下编译构建程序」。

### 5.12 工作空间中链接形态的陈述者（#1122）

**现象。** 一个工作空间以 `[workspace.build] dependency_linkage = "shared"` 让状态型的库跨映像共享，另以成员
`core`（共享库）的依赖边 `quill = { …, linkage = "static" }` 要求 Quill 只进入它自己的映像。按 `-p capi` 或在成员目录中构建
时，`core` 是被 `capi` 带入的依赖，它的陈述被报告为忽略（「only the root project decides link forms」），Quill 成为共享库；
`--workspace` 下同一陈述生效。写在 `[workspace.dependencies]` 中的 `linkage` 按既有规则不继承，提示写到成员的边上，写过去
又回到前一种忽略。

**测量（本机，本 PR 的引擎）。** 成员 `halo`（共享库）的边陈述 `quill` 为静态，`halo-capi` 依赖 `halo`，`halo-host` 依赖
`halo-capi`，`[workspace.build] dependency_linkage = "shared"`：`mcpp build -p halo-host` 产出 `libquill.so`，`libhalo.so` 以
`DT_NEEDED` 引用它；`mcpp build --workspace` 不产出 `libquill.so`，`quill_flush` 定义在 `libhalo.so` 中。同一工作空间、同一配置，链接形态随选择而变，与 docs/07 §5.4「同一单元在持有它的每个选择中由同一
命令编译」相悖。

**原因。** SPEC-004 §3.1.1 以「根工程依赖边上的 `linkage`」为首要陈述，工作空间计划（设计 2026-09-29 §15）把「根」推广为
被选中的成员（`declaredByRoot`），未覆盖被另一成员带入构建的成员。拒绝依赖陈述链接形态的理由是供应链：图深处的包不得
决定消费者的映像布局。成员不是这种包：它是工程自己的代码（与 SPEC-004 §9 第 25 条按来源区分头目录的界线相同），
它的映像在本次构建中，它所需的形态是它的代码正确运行的条件。

**决定。** D20：链接形态由工程陈述。工程是根包与这次构建包含的工作空间成员，成员无论是被选中还是被依赖带入；它们依赖边上的
`linkage` 都是请求，优先级不变（边上的 `linkage`、`dependency_linkage`、包的 `linkage`、`static`）。工程之外的包（索引、git、
工作空间之外的路径依赖）的陈述照旧被忽略，警告改述为「链接形态属于工程（根与它的工作空间成员）」。两条不同的陈述照旧
被拒绝并点名双方：被选中的成员与被带入的成员之间也不定先后，因为两方的形态各是陈述方的代码正确运行的条件，任一方优先
都破坏另一方；这与 path、git 覆盖不同，覆盖替换代码的来源，根优先。只扩展这一项，`declaredByRoot` 的其余权限不变。
不在本次构建中的成员不陈述：它的代码不在所产出的映像中，且不同配置的成员（如 wasm 与原生）各自的要求不构成冲突。
不增加键：`[workspace.dependencies]` 中的 `linkage` 仍不继承（同一条目会进入 `[build-dependencies]`，含义不同），
不引入按依赖的 `dependency_linkage` 表（同一概念的第二种写法，且一个键兼作字符串与表）。

**用例。** e2e 1201「被带入构建的成员陈述它的依赖的链接形态」：`-p` 选择一个成员与 `--workspace` 得到同一形态（状态型库为
共享库，Quill 的代码在宿主映像中、没有它的共享库）；被选中的成员与被带入的成员陈述不同形态时被拒绝并点名双方；工作空间
之外的包的陈述被忽略并警告；e2e 850 的警告文字随之更新。

### 5.13 发布之后的三处修正（修订 17）

**作用域与目录表。** libxlings 在一个进程中只建一次包的目录表。命令行全程只有一个作用域；mcpp 作为库的使用者，
先后以项目的作用域与 home 的作用域提问。项目的调用之后，home 的调用由项目的索引作答；此时没有项目的存储，存储的
位置成为相对路径，包被写进工作目录的 `xpkgs/`，mcpp 报告「install path missing after fetch」。条件是注册表已存在、
项目声明 `[indices]`，且项目的索引也列出向全局索引请求的包。2026.12.22.1 以两个本地索引即可复现。目录表现在随作用域
重建（xlings#793，2026.12.22.1）；命令行仍只建一次。mcpp 的用例 1202 持有这一条件。

**卷的容量。** openkal-musl 的 `statfs` 打开解析名字的根（通常是 `/`）而舍去名字，独立卷上的目录得到根卷的容量。
Android 14 的应用沙箱中 `/data` 可用约 13 GB，mcpp 读到 48.0 MB，拒绝下载工具链。现在按名字所在的卷作答
（openkal-musl 0.31.1），openkal-platform 0.33.8 取用它。

**启动的参数。** okrun 按启动记录启动程序时，参数表是定长的 516 个字；GSL 的 libtool 把全部目标文件交给 `ar`，以状态 127
结束。参数表按实际个数分配（openkal-image 0.8.5）。

**门。** 三处都由发布之后的索引清扫或真实设备发现。清扫因此移到打标签之前：mcpp-index 的 `validate` 接受 `run:<编号>`，
安装那次 CI 构建的候选 bundle，它就是发布时原样公布的文件。

## 6. 实施方案

### 6.1 工作包与任务

状态：● 已完成，◐ 已有实现待按本修订调整，○ 未开始。每个任务是所在 PR 的一个提交（检查点）。

**WP-A　mcpplibs/os #40（与 #41 一起），版本 0.4.19**（依赖链的起点）

| 任务 | 内容 | 依赖 | 完成的判据 | 状态 |
|---|---|---|---|---|
| A1 | 契约表写入 `docs/design.md`；`machine` 的注释按定义改写 | — | 文档与注释一致 | ● |
| A2 | Linux 核算的纯函数（v1、v2、祖先、`memory.high`、工作集、`cpu.max`）与固定文本的测试 | A1 | 六组文本给出预期值 | ● |
| A3 | 原生 Linux：亲和掩码、核算函数；映像在 Linux 宿主上调用同一函数；macOS 原生取内存压力的级别 | A2 | `OS_EXPECT_PROCESSORS`、`OS_EXPECT_MEMORY` 在两种形态下通过，`taskset` 之下通过 | ● |
| A4 | `copy_file`、`copy_tree` 改形：去掉 `keep_time` 与同步，签名与 `rename` 同形，不替换经 `place`；补硬链接、符号链接、耗时三例 | — | §5.2 语义 1 至 6 在原生与 `x86_64-openkal` 下通过；macOS 三个任务通过 | ●（`copy_tree` 接受任一种节点，与标准库的 `copy` 同义） |
| A5 | 只读树的删除测试（V10）；不通过时增加 `fs::remove_tree` | — | 三个宿主、两种形态各有结论 | ●（原生亦失败：增加 `fs::remove_tree`） |
| A7 | `fs::root`、`fs::parent`（D14），`fs_test` 的断言，CHANGELOG 与契约表 | — | 两种形态、四个宿主通过 | ● |
| A6 | CHANGELOG、版本；CI 23 项全过后自审、合入、标签、GitHub release、GitCode `mcpp-res/os` | A1–A5、A7 | release 的资源在两处可取 | ●（#41、#40 合入，0.4.19 指向 045cdbb，两处 sha256 相同） |

**WP-B　mcpp-community/mcpp #1112，版本 2026.12.22.1**（B1 至 B5 与 WP-A、C、D、E 并行，本地以路径依赖验证）

| 任务 | 内容 | 依赖 | 完成的判据 | 状态 |
|---|---|---|---|---|
| B0 | CI 的四项修正；864 的独立 home；`memory_known()` 与 `build/memory`；本文 | — | 已推送或已本地提交 | ● |
| B1 | 复制与模式：`mcpp.libs.copy`、55 处改造、`graph_engine` 经 `mark_executable`、删两处加写位；`check_host_calls.sh` 与两份数据、CI 接线；打包用例两例；SPEC-014、docs/10 | A4 的接口 | 检查为零且在基线上失败；用例在本地的原生与 x86_64 映像下通过 | ● |
| B2 | 预算：报告判定的纯函数与单元测试；调度行；发布形态的并发不变量用例；docs/04 | A3 的定义 | 单元测试通过；本机会话的组里映像与原生的调度行相同（V11） | ● |
| B3 | 扫描后端：角色 `scan-deps`（清单的角色表、载荷自述、内置条目的 `tools`）与一个解析函数；三种驱动的一个组装器，MSVC 的命令并入；规划时的扫描带环境并删去对 MSVC 的拒绝；程序驱动的记录取自标准输出（执行器与规划时）；emsdk 的数据；单元测试与四个工具链的条件导入用例；SPEC-016、docs/20；mcpp#1027 的两行 | — | 单元测试；本地 gcc、llvm、emscripten 的用例通过；MSVC 与 Windows 宿主的 emscripten 由 CI 给出 | ● |
| B4 | 特性的 `include_dirs`：两处解析、键表、`features.cpp` 的合并；七个用例；surface 台账；SPEC-004 v1.39、docs/06 | — | 用例通过；台账的门通过 | ● |
| B5 | 门：版本文件的改动选择 `full`；V10 通过时的例外清单一行，或改走 `fs::remove_tree` | A5 的结论 | 不带标签而改版本的 PR 运行 `full` | ● |
| B7 | 构建目录的引擎（D10）：运行器以角色命名、映像为参数；图、动作包装、`${mcpp.self}` 与绑定的读取；e2e 与单元测试 | — | `$HOME` 无 xlings 时映像形态的构建成功 | ● |
| B8 | #1115：`path_identity` 按宿主规则分解名字（D14，SPEC-020 v1.2 §2.5）；std 预编译读两个流、`precompile_failure_note`（D15）；e2e 1199 与单元测试；CHANGELOG | A7 | 单元测试通过；完整集合中 Windows 腿的 1199 通过 | ●（mcpp#1112 合入 96a26c21） |
| B6 | 收尾：os 0.4.19（6 处）、libxlings `v2026.12.21.2`、版本（2 处）、CHANGELOG；去掉本地的路径依赖；以 gcc 与 llvm 各构建一次；推送、`full` 集合、自审、压缩合入 | B1–B5、B7、B8，E3 | 除「以最新发布构建本树」外全绿 | ●（mcpp#1112 合入 96a26c21） |

**WP-C　mcpplibs/mcpp-index**

| 任务 | 内容 | 依赖 | 完成的判据 | 状态 |
|---|---|---|---|---|
| C1 | os 0.4.19 的条目；合入后 `xlings-res/mcpp-index` 的指针更新 | A6 | 索引提供 0.4.19 | ●（mcpp-index#1116，与 openkal-linux 0.28.3） |

**WP-D　luban-os/base**

| 任务 | 内容 | 依赖 | 完成的判据 | 状态 |
|---|---|---|---|---|
| D1 | os 0.4.19 的钉版（9 个清单） | C1 | — | ●（本地提交） |
| D2 | 19 处复制改走原语；12 处模式写入逐一归类（改走 `set_executable`、删去或列入例外）；`check_host_calls.sh` 与数据 | A4 | 检查为零；CI 通过；合入 | ●（base#11） |
| D3 | luban.http 的下载界限是值（D13） | — | base 的测试与 xlings 的下载器测试通过 | ● |
| D4 | 树下复制持有 `isolation.cppm` 的规则（D17，base#12） | D2 | 四例在三个宿主上通过；xlings#789 的两项通过 | ●（base#11 → 673ff09a，base#12 → 8f1be8ed） |

**WP-E　openxlings/xlings，版本 2026.12.21.1**

| 任务 | 内容 | 依赖 | 完成的判据 | 状态 |
|---|---|---|---|---|
| E1 | base 的修订（10 个清单）、os 0.4.19（3 处） | D2 | — | ●（base 8f1be8ed，os 0.4.19） |
| E2 | 38 处复制改走原语；9 处模式写入归类（5 处改走 `set_executable` 与 `remove_tree`，4 处列入例外）；`tools/lint_host_calls.sh` 与数据；V9 改造前后各测一次 | E1 | 检查为零；V9 通过；`tools/lint_*.sh` 通过 | ●（xlings#789） |
| E4 | #1115：库调用不推断项目（D12）；下载器写明界限（D13）；消费者测试与下载器测试 | D3 | 修正前红、修正后绿；`unit`、`libxlings` 全过 | ● |
| E5 | 运行器的新版本：home 的名字随入口改指（D17）；命令行的 `--home` 是本次运行的 home（xlings#790）；2026.12.21.2 | G5 | 单元测试；本机升级注册表；e2e `CliGrammar.TheStatedHomeWinsOverTheEntrysHome` 修正前红、修正后绿 | ●（xlings#791 合入 33bf33a0；`v2026.12.21.2` 已发布，GitCode 已补，xim-pkgindex#2188 合入 f93cdfa9） |
| E3 | 版本（4 处）；CI、自审、合入；标签 `v2026.12.21.1`、release、GitCode；xim-pkgindex 的 xlings 条目 | E2、E4 | 标签存在，索引提供 | ●（xlings#789 合入 1068234c；`v2026.12.21.1` 已发布，GitCode 已补，xim-pkgindex#2188） |

**WP-F　发布与验证**

| 任务 | 内容 | 依赖 | 完成的判据 | 状态 |
|---|---|---|---|---|
| F1 | 合入 #1112 后取消 main 的 CI，运行 release.yml；资源出来后以 gitany 补 GitCode | B6 | 两处资源齐全 | ●（`v2026.12.22.1` 已发布，GitCode 已补） |
| F2 | xim-pkgindex 的 mcpp 条目合入；重跑 main 的 CI | F1 | main 全绿，含「以最新发布构建本树」（V2） | ●（xim-pkgindex 提供 2026.12.22.1；main 的 CI 50893607948 全绿） |
| F3 | 干净环境的验证 V1、V3、V8、V9、V12；mcpp-index 的 installed-template 检查 | F2 | 逐项记录结果 | ●（[收尾与 CI 架构](2026-12-22-round-closing-and-ci-architecture-design.md)第 12.1 节） |
| F4 | 以 speak-agent 评论并关闭 #1113、#1111、#1106；汇总报告 | F3 | — | ◐（随 2026.12.22.3） |

**WP-H　mcpplibs/mcpp-index：升级到 2026.12.22.1 并清扫**

| 任务 | 内容 | 依赖 | 完成的判据 | 状态 |
|---|---|---|---|---|
| H1 | 一个 PR：`MCPP_VERSION` 与各处钉版移到 2026.12.22.1，并入 #1114 的「以任一发布清扫」；最低 mcpp 版本只在描述符需要时移动 | F2 | PR 的 CI 通过 | ●（mcpp-index#1114） |
| H2 | 全量清扫（各平台、gcc 与 llvm 两条 Linux 腿、ubuntu-26.04 分片）；逐项记录 #1114 的 A1 至 A4：打包分片、钩子、`mcpp.plugins`、无 xlings 的 `$HOME` | H1 | 全绿；或失败项定位为 mcpp 的缺陷并在本轮修正后重跑 | ●（[收尾与 CI 架构](2026-12-22-round-closing-and-ci-architecture-design.md)第 12.3 节） |
| H3 | 结果写回 §2 与 #1114；合入；以 speak-agent 评论并关闭 #1114 的 mcpp 一侧 | H2 | — | ◐（随 2026.12.22.3） |

**WP-I　2026.12.22.2**（§5.13）

| 任务 | 内容 | 依赖 | 完成的判据 | 状态 |
|---|---|---|---|---|
| I1 | openxlings/xlings#793：目录表随作用域重建；2026.12.22.1 | — | 消费者测试修正前红、修正后绿；标签与索引提供 | ●（合入 2d660c92） |
| I2 | openkal-org/openkal-musl 0.31.1；mcpp-index#1134 | — | routing-scratch 修正前红、修正后绿；索引提供 | ●（合入 9b6bbfc） |
| I3 | openkal-org/openkal-image 0.8.5；GitCode；xim-pkgindex#2192；mcpp-index#1133 | — | 名字启动的参数用例；索引提供 | ● |
| I4 | openkal-org/openkal-platform 0.33.8：openkal-musl 0.31.1 与 openkal-image 0.8.5 | I2、I3 | CI 通过；索引提供 | ●（openkal-platform#10） |
| I5 | mcpp：libxlings `v2026.12.22.1`，缺省平台 0.33.8，`okrun@0.8.5`，用例 1202，ci-fresh-install 的 xlings 钉版，docs/50 | I1、I4 | `full` 集合全绿 | ●（mcpp#1123） |
| I6 | mcpp-index 以 I5 的候选 bundle 全量清扫，然后打标签 | I5 | 除上游已不存在的包外全绿 | ●（[收尾与 CI 架构](2026-12-22-round-closing-and-ci-architecture-design.md)第 12.3 节） |

**WP-G　独立的 PR**（不在发布的依赖链上，可在任何时候合入）

| 任务 | 内容 | 依赖 | 状态 |
|---|---|---|---|
| G1 | mcpplibs/mwrap：总模块的库表由 `build.mcpp` 生成（D6） | — | ●（mwrap#57，v2026.12.21.1，GitCode `mcpp-res/mwrap`；索引条目随 H1） |
| G4 | mcpp-community/setup-mcpp：声明了 mcpp 的检出（D16） | — | ●（setup-mcpp#4，v1.0.3，`v1` 随之） |
| G5 | openkal-org/openkal-image 0.8.4：启动记录所指的程序以自己的路径为第一个参数（D17）；发布的二进制、GitCode `xlings-res/okrun`、xim-pkgindex 的 `okrun` 条目；mcpp `builtin.toml` 的入口 `okrun@0.8.4` 随 B6 | — | ●（openkal-image#8 合入 6e3c182；0.8.4 已发布，GitCode 已补，xim-pkgindex#2187） |
| G2 | openkal-org/openkal-linux：`kal_memory_info` 取 §5.1 的定义（0.28.3） | A2 的定义 | ●（openkal-linux#6 合入 faa87be；0.28.3 已发布，mcpp-index#1116） |
| B10 | mcpp：拆分 BMI 的监督进程以引擎自己的启动词启动；从包缓存放置的 BMI 删去被替换字节的生产者键（#1119）（§5.10） | B9 | ●（mcpp#1112） |
| B11 | mcpp：名字的根取自路径模块、向上的遍历以「名字是它自己的父目录」结束（六处）、门；以路径命名的工具链在它本来的目标下编译构建程序；SPEC-020 v1.3、SPEC-006 v0.16、docs/20 中英文、CHANGELOG；候选 bundle 的 Windows 用例（§5.11） | B10 | ●（mcpp#1112） |
| B12 | bench：mcpp 臂以 `MCPP_BUILD_CACHE=local` 构建，`cold` 编译每一个单元与依赖源码；bench/SPEC.md 的 `cold` 行、bench/README 中英文；候选用例在 Windows 上取系统环境的架构（修订 15） | — | ●（mcpp#1112） |
| B13 | mcpp：链接形态由工程陈述（`PrepareState::statesLinkForms`：根、选中的成员、被带入的工作空间成员）；SPEC-004 §3.1.1 v1.40；docs/07 §5.4 与 docs/05 中英文；CHANGELOG；e2e 1201、850（§5.12） | — | ●（mcpp#1112） |
| G9 | openkal-org/openkal-llvm-runtime：OPENKAL 下 `root_path` 取原样的根（卷与根目录），补丁版本；openkal-platform 的下一版取用（§5.11） | — | ◐（openkal-llvm-runtime#5 合入 e4d0e7c；0.22.3 已发布，GitCode 已补；mcpp-index#1130；openkal-platform 的下一版未取用） |
| G6 | openkal-org/openkal-linux 0.28.4 与 0.28.5：记录模式的网络与集群格式声明可执行属性、链接与第二个名字（§5.9）；GitCode `mcpp-res/openkal-linux`；mcpp-index 条目 | — | ●（#7 合入 d7353c3、#9 合入 353f2c3，标签与 GitCode 已补；mcpp-index#1121） |
| G7 | openkal-org/openkal-platform 0.33.6：版本组取 openkal-linux 0.28.5；GitCode、mcpp-index 条目 | G6 发布 | ●（openkal-platform#7 合入 a7c43c8，CI 的修正 #8；mcpp-index#1123） |
| G8 | openxlings/xlings：door（Linux 上 bundle 的运行器）的清单写明 openkal-linux `>=0.28.5`，发布 2026.12.21.3；GitCode；xim-pkgindex | G6 发布 | ●（xlings#792 合入 0312f3a；xim-pkgindex#2189） |
| B9 | mcpp：三个 openkal 提供者行的缺省平台 0.33.6（docs/50 中英文、目标行快照、CHANGELOG）；候选 bundle 在 NFSv3 上构建；release-form 与 hermetic 的缓存键写明 xlings 的版本与钉版；「以最新发布构建本树」的时限 80 分钟 | G7 发布 | ●（mcpp#1112） |
| G3 | mcpplibs/openkal-windows：以 POSIX 语义的删除忽略只读属性 | 仅当 A5 的结论要求 | —（A5 的结论是 `fs::remove_tree`，不需要） |

### 6.2 依赖与关键路径

```
A1 ─► A2 ─► A3 ─┐
A4 ─────────────┼─► A6 ─► C1 ─► D2 ─► E1 ─► E2 ─► E3 ─┐
A5 ─────────────┘        (D1 ●)                       │
                                                      ▼
B1（需 A4 的接口）─┐                                   B6 ─► F1 ─► F2 ─► F3 ─► H1 ─► H2 ─► H3 ─► F4
B2（需 A3 的定义）─┤
B3 ────────────────┼──────────────────────────────────►┘
B4 ────────────────┤
B5（需 A5 的结论）─┤
B7 ────────────────┘

G1、G2、G3：独立
```

关键路径是 A → C → D → E → B6 → F → H：六个仓库依次合入，每一步等上一步的资源或索引；索引的清扫是最后一道验证。B1 至 B5 不在关键路径上，
在 A、C、D、E 等 CI 的时间里完成并在本地验证。A5 的结论最早出来（os#40 的第一次 CI），它决定 A 的内容与
B5 的写法，所以排在 os 的第一个检查点。

### 6.3 检查点与 CI 的使用

| 检查点 | 仓库 | 推送的内容 | 运行的集合 | 它回答什么 |
|---|---|---|---|---|
| P1 | os#40 | A1、A2、A4、A5 | os 的全部任务 | V10；复制在 macOS 的三项；核算的固定文本 |
| P2 | os#40 | A3，以及 V10 不通过时的 `remove_tree` | 同上 | 两种形态对同一期望；之后合入 |
| P3 | mcpp#1112 | B2 中不依赖新 os 的部分、B3、B4、B5 的集合选择 | `pr` 集合，加 `ci:canaries` | MSVC 与各目标行上的扫描后端；特性的用例；台账的门 |
| P4 | base、xlings | 各自的全部提交 | 各自的 CI | 复制的改造与检查 |
| P5 | mcpp#1112 | B1、B6（全部） | `full`（由版本的改动自动选择，V13） | 发布形态的不变量；upgrade 与 reuse 通道；Windows 的覆盖打包 |

mcpp 只有 P5 运行一次完整集合。P5 之前，B1 以本地的原生构建与 x86_64 映像验证，复制在 Windows 映像下的语义
由 os 的 CI（P1、P2）覆盖。每次推送之前在本地以 gcc 与 llvm 各构建一次并运行受影响的单元测试与 e2e。

### 6.4 回退的开关

| 改动 | 出问题时用户的做法 | 出问题时本轮的做法 |
|---|---|---|
| 预算的事实（D1） | `--jobs`、`MCPP_JOBS`、`[build] jobs`；`memory_threshold = "0"` | 核算函数的固定文本加一组 |
| 扫描边进入 emscripten 行（D5） | `MCPP_NINJA_DYNDEP=0` | — |
| 程序驱动的记录取自标准输出（D5） | `MCPP_NINJA_DYNDEP=0` | 只改组装器的一处 |
| MSVC 在规划时扫描（D5） | `[build] scan_overrides` 仍然有效 | — |
| 特性的目录（D7） | 不写该键 | — |

## 7. 验证项

| 编号 | 内容 | 判据 | 在哪里验证 |
|---|---|---|---|
| V1 | 映像的冷构建并发 | §2 第 1 条的工程在 2026.12.22.1 的 bundle 下与原生相差在 10% 以内，不出现 `build/memory` | F3，本机 |
| V2 | 以 2026.12.22.1 构建本树 | bootstrap 任务在 45 分钟内完成 | F2 |
| V3 | 打包的可执行属性 | Linux：`dir` 格式的装载器与程序可启动，`run.sh` 运行；Windows：vendored 覆盖打包成功 | B1 本地，P5 |
| V4 | 复制原语 | §5.2 的语义 1 至 6 在两种形态下通过；三个仓库的检查为零；2000 个小文件的 `copy_tree` 不慢于标准库的两倍 | P1 |
| V5 | 扫描后端 | 条件导入的单元在 gcc、llvm、MSVC、emscripten 上构建并增量重建；已有的 emscripten e2e 与 llvm 行的全部用例通过；emscripten 的静态库由载荷的 `llvm-ar` 归档；Windows 宿主上的 emscripten 实测一次并写明结论 | B3 本地，P3 |
| V6 | mwrap 总模块 | `mcpplibs.mwrap` 依赖在 MSVC、emscripten、gcc、llvm 上构建，改动前后各一次 | G1 |
| V7 | 特性的头文件目录 | §5.4 的用例 | B4 本地，P3 |
| V8 | 干净环境 | xlings 与 mcpp 的 clean room（安装、构建、运行、测试、索引依赖、doctor、信号的退出码），installed-template 检查以 2026.12.22.1 通过 | F3 |
| V9 | libxlings 在映像中的复制 | 下载目录与存储区在不同的卷上时安装一个工具链，其程序可启动；同一位置再装一次成功。改造前后各一次 | E2，F3 |
| V10 | 只读树的删除 | 三个宿主、两种形态各有结论；结论决定 §5.2 的分支 | P1 |
| V11 | 资源事实 | 核算函数的六组固定文本；本机会话的组里映像与原生的调度行相同，读 5 GiB 文件前后可用量的变化不超过 1 GiB；`taskset` 之下两种形态的处理器数相同 | A2、P2、B2 本机 |
| V12 | 被中断的复制 | 复制途中终止进程后，目标名仍是旧内容或不存在；再运行一次成功 | A4，F3 |
| V13 | 集合的选择 | 改动版本文件而不带标签的 PR 运行 `full` | P5 |
| V14 | 构建目录的引擎（D10） | 映像形态在 `$HOME` 没有 xlings 时构建、测试、打包成功；图中的 `$mcpp` 是构建目录下的 `okrun` 与映像 | B7 本机，P5 |
| V15 | 索引清扫（D11） | mcpp-index 以 2026.12.22.1 全量清扫通过；#1114 的 A1 至 A4 逐项有结论 | H2 |
| V16 | 作用域与界限（D12、D13） | 发布的 mcpp 在声明了项目的检出下方构建，检出不变；安装期间一个停滞的来源在 45 s 内让位于下一个 | E4，F3 |
| V17 | Windows 的名字（D14） | 发布形态在 Windows 上以 `--strict` 构建一个位于路径依赖之下的项目 | B8，P5 |
| V19 | 启动记录的第一个参数（D17） | 经注册表的名字启动的 CMake 配置一个工程；本机 e2e「库包向其他构建系统描述自己」通过 | G5，F3 |
| V20 | 网络卷（§5.9） | openkal-linux 的 NFS 用例在 CI 中运行并通过；mcpp 的 `e2e nfs` 通过；候选 bundle 在 NFS 上构建并运行，装在 NFS 上的 bundle 同样 | G6，B9 |
| V21 | 监督进程与放置的 BMI（§5.10） | release 形态的 `ActualGccMixedCapacityUsesOwnedUnits` 通过；放置新字节删去旧键、相同字节保留 | B10 |
| V22 | 存储之外以路径命名的工具链（§5.11） | 候选 bundle 在 windows-x86_64 与 windows-aarch64 上对 `D:/…` 命名的驱动在 180 s 内结束规划；e2e 1200 通过；探测 PR 中报告者的工程以 store 之外的 GCC 完成规划 | B11 |
| V23 | 工作空间中链接形态的陈述者（§5.12） | e2e 1201 通过：`-p` 与 `--workspace` 的形态一致，冲突被拒绝且点名双方，工程之外的陈述被忽略 | B13 |
| V18 | 失败的说明（D15） | std 预编译失败时，消息含编译器的诊断；UP-18 的诊断带说明 | B8 |

## 8. 不采用的方案

- **在 openkal ABI 中增加按描述符设置可执行属性的接口**，或**由 openkal-musl 把创建模式映射为可执行属性。**
  前者要改规范、四个宿主实现与移植层；后者把 0700 取整为对所有类别可启动。D3 的改名替换两者都不需要。
- **只在 pack 里再补一处。** 就地补丁会漏；三个仓库共一百余处复制。
- **以 `OPENKAL_MUSL_TRACE=enosys` 作为 CI 的门。** 它不报告有意的拒绝与无声的不用。
- **只修 openkal-linux 的公式，os 照旧转述。** okb 形态由用户已装的 okrun 运行，修正到不了这些用户；原生
  与映像仍是两份实现。
- **原生照搬映像现有的公式（修订 2）。** 该公式把文件缓存算作已用（§2 第 12 条）。
- **规划时的预算改按内存总量、只由启动前的等待管压力。** 这是策略的变更，根问题是事实不对。
- **复制时同步磁盘，或提供 `keep_time`、`keep_executable` 选项。** 逐文件同步慢 22 倍；后两者没有调用者。
- **每一类宿主调用各写一个检查脚本。** 下一类调用出现时会忘记写；表是数据。
- **为扫描程序增加 `scanner`、`scanner-output` 两个载荷键（修订 2）。** 「工具在哪」已有 `tools` 这张表；
  「记录写到哪」是驱动的性质，不需要数据回答。
- **只让 emscripten 的扫描取标准输出，llvm 行保留 `-o`。** 同一种驱动两种记录去向，区分它们就要一个数据键。
- **引擎先试 `-o`，被拒再取标准输出。** 以失败作判断，多一次启动或一次探测的缓存，三处可错（§5.3 的表）。
- **MSVC 在规划时继续拒绝，由库避开条件导入（修订 3 的根问题 C）。** 这把后端的缺口交给每个库的作者；
  扫描边上 MSVC 的驱动已经存在，缺的只是规划时调用同一个组装器。
- **扫描时由引擎向 `em++ --cflags` 询问参数（修订 1）。** 回答随单元的参数变化；clang 拒绝 emcc 自己的词。
- **mcpp 自己求值 `#ifdef MCPP_FEATURE_*` 以避开扫描。** 部分预处理是模拟。
- **特性的目录只经请求了该特性的边传播（修订 1）。** 未请求的使用者拿到宏而拿不到宏所开启的头文件。
- **以 `[target.'cfg(feature = "…")'.build]` 表达特性的目录。** `cfg` 的谓词读目标的事实；特性是图解析的结果。
- **维持 `[feature-deps]` 加只导出路径的包。** 同一份源码下载、解压两次，两个包须锁同一版本。
- **让 xlings 的入口与 okrun 读启动记录（`<name>.okrun`）。** 引擎的正确性会依赖用户已装的运行器版本；以映像为参数
  在每个运行器上已经成立。
- **引擎链接改为脚本（`mcpp` 为 shell 脚本或 `.cmd`）。** 多一个解释器；Windows 的 `cmd` 有命令行长度上限（#261）。
- **为 #1114 的 A2 先行修改钩子的运行时。** 本机不复现，原因未测得；以清扫的结果为准（D11）。

## 9. 自审（修订 4）

| 角度 | 结论 | 余下的风险与它的门 |
|---|---|---|
| 根本性 | 每个决定补的是一条准则而不是一个症状；四个证据归到三个模型与一道门，没有只为某个 issue 存在的机制 | — |
| 规范与架构 | 宿主的事实归 os，工具的位置归 `tools`，扫描归一个后端，特性的键归一条准则；引擎不新增对任何系统或 SDK 的认识 | — |
| 语义一致 | 两种形态一个定义；三种驱动一个组装器；特性的接口贡献一种传播 | macOS 原生改用内存压力的级别，本地无法测量：P2 |
| 简洁 | 新增的公开面：os 两个复制函数与三个函数的定义；mcpp 一个角色、一个特性键、内置数据里一张既有形状的表。没有新的配置键；删去的有一份就地拼出的 MSVC 命令、一处拒绝、两处加写位、一份重复的不替换改名 | — |
| 兼容与无感升级 | 已装的 emsdk 不必重装；旧 mcpp 对新角色与新特性键都明确拒绝；无上限的机器上预算不变；`scan_overrides` 仍然有效 | 有上限的容器里原生的预算会比现在低（更接近实际）；写入 CHANGELOG |
| 性能 | 复制不同步；字节复制与内核复制无差别；内存核算每次多读两个小文件且仅在有上限时 | emscripten 每单元约 50 ms 的扫描；块共享的损失未测量，已写明 |
| 稳定性 | 改名替换不写穿链接；被中断的复制留下可识别的临时名 | 扫描后端的收敛改动每个 llvm 行与 MSVC 行的扫描命令：P3 的各行与 P5 的完整集合是它的门，§6.4 有开关 |
| 跨平台 | 每项事实按宿主写明定义；只读树的删除在三个宿主上有结论之后才定 os 的内容 | MSVC 在规划时的扫描与 Windows 宿主的 emscripten 只能由 CI 验证；cgroup v1 以固定文本测试 |
| 资源管理与控制粒度 | 事实的粒度是「这个程序被允许使用的」，处理器与内存一致；容量与压力分开；用户的四层覆盖不变，调度行可见 | 配额上取整后的处理器数在极小配额下仍可能偏高：内存预算与等待兜底 |
| 生态 | libxlings 的调用与 mcpp 的在同一进程；三个仓库同一张检查表的形状；openkal 的两个宿主实现各有独立的 PR | 关键路径上五个仓库依次合入，发布时间由最慢的 CI 决定 |
| 测试覆盖 | 每个模型有自己的门（§3）；发布形态的不变量有用例 | D2 的报告分支在 D1 之后没有 CI 宿主能走到：判定为纯函数 |
| 实施 | 关键路径之外的工作与它并行；mcpp 只运行一次完整集合；最早的检查点回答影响面最大的未知（V10） | P5 若在 Windows 的覆盖打包上失败，要再运行一次完整集合 |

## 10. 评审结论

| 项 | 结论 |
|---|---|
| 扫描后端的收敛包含 MSVC 在规划时的扫描（§5.3） | 采纳 |
| 程序驱动的记录取自标准输出，对每个 llvm 行生效 | 采纳；按性能、合理性、稳定性、架构与演进的比较见 §5.3 |
| §5.1 的三个定义：处理器以 CPU 配额为界；映像在 Linux 上由 os 自己核算 | 采纳 |
| 调用检查数据化（`check_host_calls.sh` 与两张表） | 采纳 |
| mwrap 的改动降为独立的整理（D6） | 采纳 |
| 检查点的安排（§6.3） | 采纳 |

实施按 §6 进行；实施中与本文不符的测量结果写回 §2，并在修订记录中增加一行。
