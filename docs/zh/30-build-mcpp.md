# 30 —— 构建程序：`build.mcpp`

[English](../30-build-mcpp.md) | **简体中文**

**读者：**构建里需要一步 mcpp 没有规则的工作的作者 —— 代码生成、嵌入资源、
一项检查，或者第二个编译器。

**本章回答的那一个问题：**怎样把这份工作加进构建图，使它像其余部分一样被定序、
进指纹、可增量。

**不在这里：**把这一步打包给别的工程用，那是
[31 —— 编写规则包](31-authoring-a-rule-package.md)；以及这一步要跑的工具，那是
[23 —— 项目环境](23-the-project-environment.md)。

绝大多数工程只需要 `mcpp.toml`。需要构建期逻辑时 —— 探测主机、生成源码、依据环境
决定某个编译开关——就在工程根目录放一个 `build.mcpp`。它是 mcpp 版的 Zig `build.zig`
/ Cargo `build.rs`，但用 **C++** 编写：不引入第二种语言，而且 mcpp 自己吃自己的狗粮。

mcpp 用当前工具链编译 `build.mcpp`，并在主构建**之前**运行它。程序通过向 stdout 打印
`mcpp:` 指令与 mcpp 通信，这些指令会增补本次构建。

## 快速示例

```cpp
// build.mcpp
import mcpp;
import std;

int main() {
    // Generate a source the main build will compile + link.
    std::ofstream("src/generated.cpp") << "const char* banner() { return \"hi\"; }\n";

    mcpp::generated("src/generated.cpp");      // add it to the build
    mcpp::cxxflag("-DHAVE_BANNER=1");          // define a macro for all C++ TUs

    if (std::getenv("USE_FAST")) mcpp::cxxflag("-DFAST_PATH=1");
    mcpp::rerun_if_env_changed("USE_FAST");     // re-run me when USE_FAST changes
}
```

`import mcpp;` 是引擎的接口，随运行该程序的 mcpp 提供；`import std;` 是主构建已经构建好的标准库模块：
本章的每个例子都这样写。这些函数打印的 `mcpp:` 行是它们之下的协议，在列出各指令的地方说明。

```bash
mcpp build      # compiles + runs build.mcpp, then builds the project
```

## 三类工作

一个 `build.mcpp`，或者它导入的规则包，所做的每一件事都且只属于下面三类之一
（SPEC-007 第 1 节，`docs/specs/build-plugins.md`），每一类都只有一种机制：

| 类 | 决定的内容 | 发生在 | 机制 |
|---|---|---|---|
| 配置 | 构建的形状：编译哪些源、用哪些选项、链接什么、运行时在哪里找库 | `build.mcpp` 运行期间——**规划** | 一条指令（本章下面的表） |
| 施工 | 构建要读取的文件：生成源码、编译设备代码、安装一个依赖前缀、打包 | **构建**期 | `mcpp::action` |
| 校验 | 环境或产物是否满足某个要求，不产生构建要读取的文件 | **构建**期 | `role = check` 的一个 action |

**配置只取决于声明过的输入。** 一个 `build.mcpp` 读它自己包的清单、它声明过的
载荷（`xpkg_dir`），以及它用 `rerun_if_changed`/`rerun_if_changed_glob`/
`rerun_if_env_changed` 点过名的东西——绝不读一个 action 产生的文件，因为规划
（`mcpp emit build-database`）与第一次构建都发生在任何 action 运行**之前**，
读了施工结果的程序会在第一次构建与第二次构建给出不同的配置。这一点在下文
[`prepare` role](#施工时文件名未知的构造prepare-roleprotocol-12) 那节会得到
一条警告。

**施工绝不在 `build.mcpp` 运行期间完成。** 直接在 `main()` 里写文件，是每次
规划都跑一遍、全量、串行的，失败还只报「build.mcpp exited 1」，离真正的原因
隔着三条边。**声明**它（见下文 `mcpp::action`），它就成为一条边：增量、并行、
可归因。

**一个不完整的环境是警告，绝不是配置失败。** 一个找不到某个 SDK 模块或某个库
的程序，用 `mcpp::warning`（见下）说出来，并把它还能配出来的部分照常发出；
编译或链接会在真正缺东西的地方失败，如果非失败不可的话。在这里以非零状态
退出，会让不需要那个缺失物的构建也失败。

**规划与构建下行为相同。** `mcpp emit build-database` 算出的计划，与
`mcpp build --configure-only` 算出的是同一个，所以一个遵守上面这条规则的
构建程序不需要任何信号告诉它这次是被谁问的。

## 指令

把这些打印到 stdout（每行一条）。任何不以 `mcpp:` 开头的行都会被忽略，因此可以
自由打印诊断日志。

| 指令 | 作用 |
|---|---|
| `mcpp:cxxflag=<flag>`              | 给 C++ 编译追加 `<flag>`；`<flag>` 按[编译 flag 的写法](04-mcpp-toml.md#编译-flag-的写法-mcpp-20269171)读取（2026.9.17.1+） |
| `mcpp:cflag=<flag>`                | 给 C 编译追加 `<flag>`，读法相同 |
| `mcpp:link-lib=<name>`             | 链接 `-l<name>` |
| `mcpp:link-search=<dir>`           | 增加库搜索目录（`-L`；相对路径按工程根目录解析） |
| `mcpp:cfg=<name>`                  | 为 C 与 C++ 同时定义 `-D<name>`；`<name>` 是一个值，与 `defines` 条目相同 |
| `mcpp:generated=<path>`            | 把生成的源码加入构建。**相对路径在根工程按工程根解析，在依赖的 build.mcpp 里按 `MCPP_OUT_DIR` 解析** —— 两种角色都可能出现的包应发绝对路径（见下文） |
| `mcpp:source=<path>` *(0.0.100+)*  | 把一份**既有**源文件选入构建（绝对路径，或相对包根）。下游效果与 `generated=` 相同；语义区别在于文件是程序*选中*的（tarball payload / vendored 源树）而非程序写出的——例如对大型源码包做 per-target 源选择 |
| `mcpp:include-dir=<dir>` *(0.0.100+)* | 为本包自身 TU 增加一个**私有** include 目录（`-I`；绝对路径或相对包根，自动规范化）。取代过去 `cxxflag=-I` + `cflag=-I` 的双重裸发 |
| `mcpp:include-dir-after=<dir>` *(0.0.100+)* | 同 `include-dir`，但排在系统目录**之后**搜索（`-idirafter`）——用于会遮蔽系统头的 payload 源树 |
| `mcpp:runner=<token>` *(2026.8.19.2+)* | 执行本次构建产物的命令的**一个 argv token**（宿主跑不了它时）。一个 token 一次调用、按顺序；产物路径会被追加（或替换 `{}`）。**到达消费者**。写程序名（按 [41](41-devices.md) 所述查找），且**只能有一个**依赖提供它 |
| `mcpp:link-flag=<flag>` *(2026.9.6.5+)* | 加一条本程序**算出来的**链接标志，原样传递。这是 `link-lib` / `link-search` / `link-script` 各自命名一类东西之后留下的出口：生成的版本脚本（`-Wl,--version-script=`）、运行时接管 C 库符号用的 `-Wl,--wrap=malloc`、以及 `-Wl,--exclude-libs,ALL`（静态吞入的第三方不得成为本包 ABI 的一部分）。按发出顺序追加在 `[build] ldflags` 之后。**到达消费者**，与 `[build] ldflags` 一致 —— 理由见下 |
| `mcpp:windows-subsystem=<target>:<value>` *(2026.9.12.2+)* | 设置**本包**可执行目标 `<target>` 的 PE 子系统（`console` 或 `windows`），与 `[targets.<target>] windows_subsystem`（docs/04）是同一字段。只到达该目标的链接，不到达其他目标或消费者，在非 PE 目标上不产生任何标志。本包未以 `kind = "bin"` 声明该目标、取值不在集合内、取值与 mcpp.toml 的声明矛盾，这三种情形都在应用任何指令之前被拒绝 |
| `mcpp:windows-entry=<target>:<value>` *(2026.9.12.2+)* | 设置可执行目标 `<target>` 的入口函数（`main`、`wmain`、`WinMain` 或 `wWinMain`），与 `windows_entry` 是同一字段；作用域与拒绝条件同 `windows-subsystem` |
| `mcpp:deploy=<from>\t<to>` *(2026.9.12.3+,protocol 11)* | 把本程序生成或选中的一个文件放到产物旁边的 `<to>`（相对可执行文件所在目录）——`[runtime] deploy`（docs/04 §2.11）的构建程序形态。`<from>` 可以是绝对路径（某个 action 自己声明的输出），也可以按包根解析；用 TAB 分隔，因为一个绝对的 Windows `<from>` 本身含冒号。**到达消费者**，并入同一个被 `link-lib`/`link-search`/`link-flag` 喂入的 `LinkIntent`——见下 |
| `mcpp:runtime-search-dir=<dir>` *(protocol 12)* | 把 `<dir>` 加入启动期搜索路径——`runtime_search_dirs`（docs/04 §2.11）的构建程序形态。相对路径按包根解析；该目录在此程序运行时不必存在(一个 `prepare` action 可能之后才把它填充起来)。**到达消费者**，直接并入 `LinkIntent::runtimeSearchDirs`：在 ELF 与 Mach-O 上是 RUNPATH/rpath，绝不是 `-L`，并进入 `mcpp pack` 的闭包搜索——见下 |
| `mcpp:link-script=<path>` *(2026.8.19+)* | 用这个**链接脚本**链接（`-T`；相对路径按包根解析，发出的是绝对路径，因为链接是在构建目录里跑的）。与 `include-dir` 不同，它**到达消费者** —— 板子的内存布局恰恰是消费者写不出来的那一项 |
| `mcpp:link-start=<符号>` *(协议 16)* | 链接到本包之上的每个镜像的**入口符号**——板子的启动代码所定义的符号。与 `link-script` 一样**到达消费者**，并在那里与程序或其入口陈述的 `start` 比对：镜像只有一个入口符号，两条不一致的陈述被拒绝并同时点名。只在独立目标上接受（docs/04，`start`） |
| `mcpp:warning=<text>` *(2026.8.21.2+)* | 对用户说一句话并**继续**。唯一一条不改变编译行、链接行与源码集的指令。它**穿过构建缓存** —— 见下 |
| `mcpp:fact=<name>=<version>` *(2026.9.5.2+)* | 陈述程序**测得的机器事实**(`cuda.driver=12.4`)。在编译任何东西之前与 floor 比较；见下 |
| `mcpp:floor=<name> >= <version>` *(2026.9.5.2+)* | 陈述本包对该量的**下界**。不满足 ⇒ 构建被拒并给出两侧取值（`version-floor-unmet`）；没有人陈述事实的下界保持沉默 |
| `mcpp:decision=<主体>\t<来源>\t<值>\t<文件>\t<行>\t<载荷>` *(协议 15)* | 陈述这个插件运行哪个工具、它从哪里来；它进入构建的来源记录，不改变构建做的任何事 |
| `mcpp:xpkg-request=<ns>:<name>` *(协议 15)* | 请求一个声明了 `provision = "on-request"` 的载荷。一次调用中的全部请求合为一次安装，该程序随后再运行一次；发出请求的那次运行被丢弃，因此它不得配置别的东西 |
| `mcpp:toolchain=<键>=<值>` *(协议 15)* | 陈述构建工具链，只在清单写了 `configure = "build.mcpp"` 的根程序的工具链阶段中。键就是 `[toolchain]` 表的那些（`spec`、`path`、`prefix`、`sysroot`、`family`、`launcher`、`tool.<role>`、`origin`） |
| `mcpp:rerun-if-changed=<path>`     | 该文件变化时重跑 `build.mcpp` |
| `mcpp:rerun-if-env-changed=<VAR>`  | 该环境变量变化时重跑 `build.mcpp` |

程序**请求**构建边（开关、库、源码），它**不能**新增注册表依赖——请把依赖图保持在
`mcpp.toml` 里声明式管理（包括平台条件依赖 `[target.windows.dependencies]`）。
`build.mcpp` 用于*叶子*决策：开关、代码生成、链接需求。

`link-flag` 刻意**不**私有，而这一点值得说明，因为相反的选择看上去更安全。编译接口有
一个声明式的公开对应物（`[build] include_dirs`），所以构建期程序若能加宽它就是绕过了
manifest —— 这正是 `include-dir` 私有的理由。链接标志没有这个分裂：`[build] ldflags`
本来就传播给消费者，因此一个私有的"算出来"形态会与它自己的声明式孪生行为不一致。

后果写明而不藏起来：一个依赖发出 `-Wl,--version-script=`，该标志也会落到消费者的链接
行上，而那通常不是它的本意。这个隐患不是新的 —— 依赖在 `[build] ldflags` 里写同一条
标志一直如此 —— 所以这条指令加宽的是**谁能算出这个值**，不是**这个值能到达哪里**。

`include-dir`/`include-dir-after` 刻意保持**私有**（Cargo 纪律）：只染色本包自身的
TU，绝不向消费者传播。需要消费者可见的 include 目录属于公共接口，应写在声明式
manifest/描述符里（`[build] include_dirs`），而不是构建期程序里。

## 类型化 API：`import mcpp;`（推荐）

除打印裸字符串外，`build.mcpp` 也可以写成**模块优先**形式——`import mcpp;`，不需要
`#include`。`mcpp` 模块**内置在 mcpp 二进制里**（因此始终与当前这版 mcpp
的协议匹配），每个 mcpp 版本写成一个包，像构建程序的任何库一样编译（见下文*构建程序图*）；
它的函数只是 emit 上面那些指令：

```cpp
// build.mcpp
import mcpp;

int main() {
    mcpp::cxxflag("-DHAVE_BANNER=1");
    mcpp::link_lib("m");                 // -lm
    mcpp::link_search("vendor/lib");     // -L…
    mcpp::define("HAVE_FEATURE");         // == mcpp:cfg= → -DHAVE_FEATURE
    mcpp::generated("src/gen.cpp");
    mcpp::rerun_if_changed("config.h");
    mcpp::rerun_if_env_changed("USE_FAST");
}
```

| 函数 | emit |
|---|---|
| `mcpp::cxxflag(s)` / `mcpp::cflag(s)` | `mcpp:cxxflag=` / `mcpp:cflag=` |
| `mcpp::link_lib(s)` / `mcpp::link_search(s)` | `mcpp:link-lib=` / `mcpp:link-search=` |
| `mcpp::define(s)` | `mcpp:cfg=`（即 `-D<s>`，对 `cl.exe` 为 `/D<s>`：按构建目标所用的工具链拼写，`link_lib` 与 `link_search` 同此） |
| `mcpp::generated(p)` | `mcpp:generated=` |
| `mcpp::source(p)` | `mcpp:source=` |
| `mcpp::prebuilt_interface(p)` *(协议 24)* | `mcpp:prebuilt-interface=` —— 程序所链接的预编译库的一个模块单元；见下 |
| `mcpp::source_cxxflag(p, s)` *(协议 24)* | `mcpp:source-cxxflag=<p>\t<s>` —— 只属于源文件 `p` 的 C++ 命令的一个词：为程序找到的路径写出的一条 `[build] flags` |
| `mcpp::include_dir(d)` / `mcpp::include_dir_after(d)` | `mcpp:include-dir=` / `mcpp:include-dir-after=` |
| `mcpp::rerun_if_changed(p)` / `mcpp::rerun_if_env_changed(v)` | 对应的 `rerun-*` 指令 |
| `mcpp::rerun_if_changed_glob(pat)` *(2026.8.6.2+)* | `mcpp:rerun-if-changed-glob=` —— 匹配 `pat` 的文件**集合**发生变化时重跑（见下） |
| `mcpp::dep_bin(pkg, tool)` *(2026.8.5.1+)* | 读 `MCPP_DEP_<PKG>_BIN_<TOOL>` —— 依赖构建出的 **host 工具**的绝对路径（见下） |
| `mcpp::tool_command(pkg, tool)` *(协议 25)* | 启动该工具的若干个词：它的路径，或运行器的词与它的路径；见[以映像运行的构建程序](#以映像运行的构建程序202612312-之后的发布) |
| `mcpp::link_flag(s)` *(2026.9.6.5+)* | `mcpp:link-flag=` |
| `mcpp::windows_subsystem(target, value)` / `mcpp::windows_entry(target, value)` *(2026.9.12.2+)* | `mcpp:windows-subsystem=` / `mcpp:windows-entry=` |
| `mcpp::deploy(from, to)` *(2026.9.12.3+,protocol 11)* | `mcpp:deploy=<from>\t<to>` —— 见下 |
| `mcpp::runtime_search_dir(dir)` *(protocol 12)* | `mcpp:runtime-search-dir=<dir>` —— 见下 |
| `mcpp::link_script(p)` *(2026.8.19+)* | `mcpp:link-script=` |
| `mcpp::link_start(symbol)` *(协议 16)* | `mcpp:link-start=` |
| `mcpp::link_driver(d)` *(协议 17)* | `mcpp:link-driver=` —— `"lld"`（由 `ld.lld` 本身链接）或 `"compiler"`；即平台的 `link.driver`（[35](35-platforms.md)） |
| `mcpp::link_input(path)` / `mcpp::link_input_from(as, token)` *(协议 17)* | `mcpp:link-input=` —— 链接所取的文件，或一个程序的输出、保存为 `as`（每次调用一个 token）；即 `link.inputs` |
| `mcpp::artifact_name(kind, pattern)` *(协议 17)* | `mcpp:artifact-name=` —— `"exe"` 或 `"shared"` 与带 `{name}` 的模式；即 `link.exe`、`link.shared` |
| `mcpp::seal(step, token)` *(协议 17)* | `mcpp:seal=` —— 封装步骤 `step` 的一个 token，在链接出的文件（`{}`）发布之前运行；即 `link.seal` |
| `mcpp::run_host(h)` *(协议 17)* | `mcpp:run-host=` —— `"same-arch"` 或 `"any"`；即 `runner.host` |
| `mcpp::runner(tok)` *(2026.8.19.2+)* | `mcpp:runner=` —— 见下 |
| `mcpp::runner_spec` *(协议 19)* | `mcpp:runner-spec=` —— 一条陈述的 runner，与数据中的表逐字段对应；见下 |
| `mcpp::cps_package` *(协议 22)* | `mcpp:cps-package=` —— 以 CPS 描述声明的、由其他构建系统安装的包，以 `include-dir`、`cflag`、`cxxflag`、`link-flag`、`runtime-search-dir`、`rerun-if-changed` 应用，其模块以 `prebuilt-interface`、`source`、`source-cxxflag` 应用；见下 |
| `mcpp::place_products(dir)` *(协议 23)* | `mcpp:place-products=` —— 工程中的又一个目录，每次构建成功后把本包的产物放到那里；见下 |
| `mcpp::xpkg_dir(ns, name)` / `mcpp::xpkg_dir(name)` *(2026.8.19+)* | `[xlings.workspace]` 里声明的包的载荷目录 —— 本 manifest 声明的，或编进本构建程序的某个依赖声明的（2026.9.6.6+）；没声明或没安装时返回 `""`（见下） |
| `mcpp::xpkg_command(name, program)` / `mcpp::xpkg_command(ns, name, program)` *(协议 25)* | 启动 `[xlings.dependencies]` 所声明的包的一个程序的若干个词，即 xlings 启动它的方式：它的路径，映像则为运行器的词与映像；包没有登记该程序、载荷被覆盖或尚未安装时为空 |
| `mcpp::xpkg_source(ns, name)` / `mcpp::xpkg_program(ns, name)` *(协议 15)* | 该载荷从哪里来 —— `payload`、`override`、`pending` 或 `""` —— 以及一条覆盖点名的程序 |
| `mcpp::xpkg_request(ns, name)` / `mcpp::xpkg_pending()` *(协议 15)* | 一个声明了 `provision = "on-request"` 的载荷的目录；尚未安装时请求它，此时 `xpkg_pending()` 为真，程序应当返回（见下） |
| `mcpp::phase()` *(协议 15)* | 根程序陈述构建工具链时为 `"toolchain"`，平台的 `plugin` 运行时为 `"platform"`（协议 17），其余为 `"build"` |
| `mcpp::decision(subject, from, value, file, line, payload)` *(协议 15)* | `mcpp:decision=` —— 记录一个工具从哪里来。`mcpp.plugins.tool` 为每个成员陈述它 |
| `mcpp::toolchain(key, value)` *(协议 15)* | `mcpp:toolchain=` —— 在工具链阶段陈述构建工具链。`mcpp.plugins.toolchain` 构造该陈述 |
| `mcpp::warning(text)` *(2026.8.21.2+)* | `mcpp:warning=` —— 见下 |
| `mcpp::action{…}.submit()` *(2026.8.5.1+)* | `mcpp:action=` —— **声明一个构建图节点**，而不是在这里把活干了（见下） |

### `warning` —— 成功了，而且仍然被听见（2026.8.21.2+）

构建程序的输出**只在程序非零退出时**到达用户：mcpp 抓取它，并在失败时打印抓到的东西。
于是 `std::printf` 或 `std::fprintf(stderr, ...)` 写的提示，在**恰恰需要它的那些成功
构建**上一个字都不显示。

```cpp
if (const char* dir = mcpp::xpkg_dir("xim", "qemu-riscv"); dir && *dir) {
    mcpp::runner(std::format("{}/bin/qemu-system-riscv64", dir).c_str());
    // … the rest of the argv …
} else {
    mcpp::warning("qemu-riscv is not installed, so `mcpp run` has no runner. "
                  "Install it once:  xlings install qemu-riscv -y");
}
```

**它之所以存在，是因为两个替代方案都更差，而且都试过。** 写到 stderr 的提示在成功
构建上什么都不打印。非零退出也不对：`mcpp build` 并不需要模拟器，让一个正确的构建失败，
是用一句缺失的话换一条坏掉的命令。

用它来说一个程序**已经正确处理**、但用户会想知道的情况 —— 最常见的是「我没找到 X，所以
我没有配置任何依赖它的东西」。要报错就非零退出，那条路径的输出已经会被打印。

**它不会让构建失败。** `mcpp build` 仍然退出 0。

**它带归属。** 该行显示为 `<包名>: <文字>`，因为一个 workspace 里可能有好几个程序在说话，
而读者需要知道该打开哪一份清单。

**它穿过构建缓存。** 构建程序的结果是被缓存的，命中时不再运行 —— 所以一条只活在运行
路径上的提示，会在工程的第一次构建出现、之后再也不出现，而那读起来像「问题已解决」。
mcpp 在每次命中时重放它。

**全工程 no-op 构建什么都不打印，包括这一条。** 无事可做时，构建根本到不了
`build.mcpp` 阶段 —— 它同样不会报告构建了哪个目标、推断了哪些源码。touch 一下源码，提示
就回来了。

### 探针通道：`fact` / `floor`（2026.9.5.2+）

规则包是知道「怎么问机器它有什么」的那一方 —— 打开哪个库、调用哪个函数；
引擎则是不该知道的那一方。于是由包来**测量**，由引擎来**比较**：

```cpp
mcpp::fact("cuda.driver", "12.4");      // what this machine has
mcpp::floor("cuda.driver >= 12.0");     // what this package needs of it
```

在编译任何东西之前，未满足的下界会拒绝构建，并点名该量、两侧版本与陈述事实的
包；`mcpp why toolchain --format json` 把它归类为 `reason: version-floor-unmet`。没有人陈述事实的下界
**保持沉默**：不知道不等于不满足，由无知制造的拒绝是更坏的错误。

它防住的失败在构建期本身看不见：针对比驱动更新的设备运行时构建的程序，编译
干净、链接干净，到第一次使用才失败，而消息两边都不点名。解析了该运行时的规则包
在第一次编译之前就知道两个数字。

**两个字符串对引擎都没有意义。** `cuda.driver` 是流过引擎的数据；引擎读到的
是一个名字、一个关系、一个版本，第二个后端不需要改引擎。事实的拼法与包在
`[runtime] provides` 里静态声明的一致，下界与 `[[runtime.requirements]]` 的
`kind = "version-floor"` 一致：两条通道落进同一张表。

**事实随程序的其它输出一起进缓存**，命中时被回放。要声明什么会改变它 ——
对读出版本的那个库 `rerun_if_changed` —— 否则事实会比它描述的机器活得更久。

### `runner` —— 产物的执行方式（2026.8.19.2+）

板级支持包知道模拟器、机器型号和固件模式，也知道模拟器**在哪** —— 而静态 manifest
写不出来：载荷路径里带着 home 和版本号。

```cpp
const char* qemu = mcpp::xpkg_dir("xim", "qemu-riscv");
mcpp::runner(std::format("{}/bin/qemu-system-riscv64", qemu).c_str());
for (auto a : {"-machine","virt","-nographic","-no-reboot","-kernel"})
    mcpp::runner(a);
```

这样消费者**完全不需要 `[target.<triple>]` 段**。它若还是写了，**以它为准** ——
调试时把 `-bios default` 换成 `-bios none -semihosting` 是正当需求 —— 且 mcpp 会说明
它覆盖了哪个依赖。

**写程序名，不写路径。** 首个词先在 runner 的 `requires` 的包中查找，再在图中各载荷的 `bin/` 中查找，最后查 `PATH`，
不查当前目录（[41 —— 抵达一台设备](41-devices.md)）。不在包的 `bin/` 下的程序写作 `{pkg:<name>}/<路径>`，包写入
`requires`（见下文 `runner_spec`），在运行开始时解析；构建时拼出的绝对路径把 home 与版本固化在陈述中。

**只能有一个依赖提供 runner。** 两个板级支持包都声称知道怎么跑这个产物是配置
错误；mcpp 会**同时点名两个**并报错，而不是把它们并成一个谁也不是的 argv。

**在一个构建程序之内，每个名字的 token 组成一个 argv。** 每次 `mcpp::runner(tok)`
调用追加到默认 runner，每次 `mcpp::runner(name, tok)` 调用追加到名为 `name` 的
runner，按发出顺序，无论调用来自这个程序的哪个库。要在两个 runner
之间选择的程序，在发出任何一个之前完成选择。以打包格式命名的 runner 在
`mcpp run --pkg-format <name>` 下抵达该格式的可分发物（[41 —— 抵达一台设备](41-devices.md)）。

### `runner_spec` —— 一条陈述的 runner（2026.11.16.1+，协议 19）

数据中的 runner 是一张表（`runner = { cmd = [...], requires = [...], ... }`，[41](41-devices.md)）；`mcpp::runner_spec`
是构建程序中的同一张表，逐字段对应，作为一条指令提交：

```cpp
mcpp::runner_spec web;
web.name      = "web";                          // 空：缺省 runner
web.longlived = true;                           // 没有自然结束
web.arg("{pkg:emsdk}/emscripten/emrun").arg("{}")
   .require("xim:emsdk");
web.submit();
```

| 表的键 | `runner_spec` |
|---|---|
| `cmd` | `.arg(tok)`，与 `action.arg()` 相同 |
| `longlived`、`exclusive`、`enabled` | 同名字段（`enabled` 缺省为 `true`） |
| `host` | 同名字段（`"same-arch"`、`"any"`） |
| `hosts` | `.hosts(pair)`，每次一个 `<os>-<arch>` |
| `requires` | `.require(pkg)`：`requires` 是 C++ 关键字 |

`{}` 是产物，`{pkg:<name>}` 是 `require()` 中该包的根，由第一次使用该 runner 的 `mcpp run` 或 `mcpp test` 安装，构建
不安装。一个 runner 只用一种方式陈述：同一名字既由 `runner_spec` 又由逐词调用陈述、同一名字提交两次、没有命令、或
`host` 不是两个词之一时，在应用任何指令之前拒绝。逐词调用保持原义；覆盖、`enabled` 与每个名字一个提供者遵循数据的规则。

### `place_products` —— 把产物放到工程自己的目录（2026.12.29.1+，协议 23）

```cpp
mcpp::place_products("out/bin");
```

构建把程序与库，以及放在它们旁边的文件，留在 `target/<目标>/<profile>/bin/` 之下（[09](09-commands-by-scenario.md)）。
这一调用另外写明一个目录，相对工程的根，以 `/` 分隔，供期望它们在别处的脚本或习惯使用。引擎在构建成功之后放置：文件系统
支持时为硬链接，每一份以改名替换；失败的构建不改变任何一份。不再由任何目标产生的产物被移除，程序不再写明的目录中的文件
也是如此；`mcpp clean` 移除全部。不是由引擎放置的文件不会被替换；测试不放置；两个包的产物会成为同一个文件时拒绝，并点出
两者；在两者旁边都有、内容相同的库或 DLL 只放置一份。由被构建的包的构建程序陈述：依赖的构建程序陈述它没有作用。

Cargo 与 xmake 的布局是插件：`mcpp.plugins` 的特性 `layout-cargo` 或 `layout-xmake`。

### `cps_package` —— 以 CPS 描述声明一个包（2026.12.4.1+，协议 22）

```cpp
mcpp::cps_package imaging;
imaging.name = "Imaging";                       // 包的 CPS 名
imaging.prefix("third_party/prefix");           // 相对包的根目录，或绝对路径；可多次
imaging.component("image");                     // 不写：包的默认组件
imaging.submit();
```

`version` 要求一个版本，`configuration` 覆盖 profile 的偏好。引擎在各前缀中找到 `<name>.cps`，以构建的平台核对它的
平台，按组件的要求闭合组件，并在应用与记录任何指令之前，把它们所陈述的作为上表中的指令应用：程序的记录持有这些
指令，描述改变时程序重新运行。程序运行时前缀已经存在。查找、匹配、配置与拒绝（`cps-no-matching-package`、
`cps-components-unstated`、`cps-component-not-found`、`cps-description-invalid`）以及包的模块（2026.12.31.1+）见
[14 —— Common Package Specification](14-cps.md)。

### `prebuilt_interface` —— 预编译库的模块（2026.12.31.1+，协议 24）

```cpp
mcpp::link_flag("/opt/geo/lib/libgeo.a");
mcpp::prebuilt_interface("/opt/geo/modules/geo.cppm");
mcpp::prebuilt_interface("/opt/geo/modules/shape.ixx");      // export module geo:shape;
mcpp::source_cxxflag("/opt/geo/modules/geo.cppm", "-DGEO_DEPTH=3");
```

在别处构建的库持有其接口单元的目标文件，消费者只需为取得 BMI 编译这些单元。如此指名的单元以包的选项编译，按模块名导入，
目标文件不进入任何映像。文件须声明一个模块，扩展名不限，并在程序结束时存在。没有库持有其目标文件的单元是 `source`。
以 CPS 描述陈述接口的库用 `cps_package` 声明，由它写出这些指令。
：`toolchain_dir` / `sysroot_dir`（2026.8.19.4+）

```cpp
const char* tc = mcpp::toolchain_dir();   // the resolved toolchain's payload root
const char* sr = mcpp::sysroot_dir();     // the TARGET's C library root, or ""
```

一个包需要工具链自带的头（比如 freestanding 标准库子集要的 libc++ 头），或者需要
目标 C 库里的某个**文件**（比如板级支持包要的链接脚本）时，应当**问这个目录在哪**，
而不是去声明一个依赖来把它拽进来。

这不是写法差异。声明 `xim:llvm` 会把包**钉死在一个标准库实现**上；声明
`xim:picolibc-riscv@1.8.12` 会把它钉死在**一个 C 库、一种架构、一个版本**上。而这些
都不是一个内容全是标准规定的名字的包的属性。**问**则会跟随 `[toolchain]` 与
`--target` 真正解析到的结果。

宿主目标上 `sysroot_dir()` 为空：那里 C 库随编译器载荷或运行时绑定而来，没人需要找它。

### 驱动第二个编译器：`toolchain_sysroot` / `toolchain_binutils_dir`（2026.9.5.2+）

```cpp
const char* sr = mcpp::toolchain_sysroot();        // the `--sysroot` mcpp passes, or ""
const char* bu = mcpp::toolchain_binutils_dir();   // the dir mcpp names with `-B`, or ""
```

规则包有时必须运行一个 **mcpp 并未解析**的编译器。`nvcc` 拒绝 libc++ 宿主编译器，
在 GCC 16 的 `<type_traits>` 上失败，因此 CUDA 规则包要从声明的载荷里另选一个宿主
编译器；`hipcc` 与 `-fsycl-host-compiler` 面对同一个问题。

那个编译器对自己被放进的环境一无所知。在 sub-OS 里 C 库不在 `/usr/include`，汇编器
不在 `/usr/bin`，于是它遇到的第一个 `#include` 就失败：

```
crt/host_config.h:218: fatal error: features.h: No such file or directory
```

这两个答案就是 mcpp 为同一目标传给自己那个编译器的开关。把它们转发过去
——`--sysroot=<值>` 与 `-B<值>`，经外层工具的宿主选项拼法——第二个编译器就看到
第一个看到的东西。

**不是 `sysroot_dir()`。** 那个回答的是目标**档位**的问题，在宿主目标上为空，
而宿主目标恰恰是这一对存在的场合。mcpp 不传某个开关时，对应的那个为空串。

### 载荷的 pkg-config 视图：`pkg_config_libdir`（2026.9.14.2+）

```cpp
const char* dirs = mcpp::pkg_config_libdir();
// <registry>/subos/default/usr/lib/pkgconfig:<registry>/subos/default/usr/share/pkgconfig
```

mcpp 安装的载荷的 pkg-config 搜索路径，以平台的路径列表分隔符连接。载荷配方把自己的
`.pc` 文件声明进这个视图，因此由载荷提供的库连同它的整个 pkg-config 闭包都能解析：

```cpp
std::string cmd = std::string("PKG_CONFIG_LIBDIR=") + mcpp::pkg_config_libdir()
                + " pkg-config --cflags --libs gtk4";
```

**这是访问器，不是环境默认值。** 构建程序的环境不携带 `PKG_CONFIG_LIBDIR`，因此
指宿主自己 pkg-config 数据库的包照旧，指载荷的包自己写明。该值与链接模式以及解析出
哪个工具链无关。

### 解析出的 C++ 标准库：`cxx_stdlib`（2026.9.6.3+）

```cpp
const char* impl = mcpp::cxx_stdlib();   // "libstdc++" | "libc++" | "msvc-stl" | ""
```

`compiler()` 回答不了这个问题。clang 在一台机器上链 libc++、在另一台上链
libstdc++，两种情况都答 `clang`，而两个实现接受的东西不同——在头文件里析构一个
指向不完整类型的 `unique_ptr`，libstdc++ 通过而 libc++ 不通过。需要按名字拒绝
这种配置的构建程序不能去问 `compiler()`，因为那个答案会连同能工作的配置一起拒掉：

```cpp
if (std::string_view(mcpp::cxx_stdlib()) == "libc++") {
    std::println(std::cerr,
        "this feature does not compile under libc++; select a libstdc++ "
        "toolchain, or turn the feature off");
    return 1;
}
```

名字里带 `cxx` 是有意的：`MCPP_TARGET_LIBC` 是 **C** 库。两者是不同的问题，而在
一个不断提到 glibc 与 musl 的生态里，它们不能共用一个词。

### 找到 `[xlings.workspace]` 的载荷：`xpkg_dir`（2026.8.19+）

`dep_dir` 回答的是 **mcpp** 依赖。xlings 包是另一个命名空间、另一套 store 布局，
`xpkg_dir` 是它的接口：

```cpp
// mcpp.toml
//   [xlings]
//   deps = ["xim:picolibc-riscv@1.8.12"]

const char* sysroot = mcpp::xpkg_dir("xim", "picolibc-riscv");   // exact
const char* same    = mcpp::xpkg_dir("picolibc-riscv");          // bare name
```

带命名空间的形式只对该命名空间下声明的包作答，应当优先使用；裸名形式是常见的单条
声明的便利写法。两个命名空间都声明同一个名字时，裸名按「两个依赖共有的名字不属于任何一个包」
判定：2028.1 之前它回答**先声明**的那个，构建以弃用的读法 `ambiguous-contract-name` 警告；
自 2028.1 起它结束程序，并写出带命名空间的形式。两者在包
未声明或未安装时都返回 `""` —— 缺失是否致命只有调用方知道，所以由它自己说。

做成接口而不是给一条路径约定，是因为另一种做法是让构建程序把
`<home>/data/xpkgs/<ns>-x-<name>/<version>` 写进代码，而那是 mcpp 可以随时改的
store 内部结构 —— 与 `dep_dir` 存在的理由相同。

**带版本固定**的引用只解析到那个版本，否则什么都不返回。请求 `1.8.12` 却静默拿
到 `1.9.0`，是那种要到产物里才被发现的答案。

**带约束**的引用（`>=8.5.0`、`^1.2`）解析到满足它的**最高已安装版本**
(2026.9.6.6+)。在那之前整个版本位是拿去与目录名比对的，于是一条范围装上了载荷，然后
回答「没装」—— 这正是规则包无法声明下界、而每个工程都要把规则的包列表重写一遍的原因。

**答案是 xlings 装下的那个载荷**(2026.9.27.1+)。xlings 报告每条地址解析到的载荷，
`xpkg_dir` 先读这份记录。没有记录时，按 xlings 的版本文法在已安装的版本目录中选择：一至两段
的裸版本是前缀范围，三段及以上须按书写部分逐段相等，因此 `libglvnd@1.7` 回答 `1.7.0.1`。
此前 `1.7` 按 Cargo 文法读取，看不到四段的目录，对磁盘上的载荷回答 `""`。一个声明过、安装
之后又被删除的载荷会被重新安装，离线时被拒绝，而不是回答 `""`（SPEC-001 §10.1）。

**依赖声明的包同样被作答**(2026.9.6.6+)，而且答的是这次构建**真正装上**的版本，不是
本地 manifest 写下的那个。一个包只有一个版本：工程与规则都命名它时，离产物更近的声明赢，
而两侧被告知同一个答案。见 [23 — The Project Environment](23-the-project-environment.md) 的「一个包一个版本」。

**`[feature-xlings.<f>]` 在 `<f>` 生效时同样被作答**(2026.9.6.2+)。这张表从诞生
起就参与供给 —— 在那里写下一个包，它就会被下载并安装 —— 但构建程序的环境只由
`[xlings.workspace]` 填充，于是载荷明明在盘上，`xpkg_dir` 却返回 `""`。这时构建程序
唯一说得出口的话是「请声明这个包」，而它指的那条声明作者早已写下。

### 构建程序请求时才安装的载荷：`xpkg_request`（协议 15）

一个插件只在部分构建中需要的载荷，声明为 `provision = "on-request"`（docs/23），并在这里
请求：

```cpp
const char* dir = mcpp::xpkg_request("xim", "cmake");
if (mcpp::xpkg_pending()) return 0;    // 引擎安装它，然后再次运行本程序
```

载荷已安装或已被覆盖时，`xpkg_request` 的回答与 `xpkg_dir` 相同。否则它向引擎请求该载荷
并回答 `""`：该次调用中的全部请求合为一次安装，发出过请求的程序带着目录再运行一次。发出
请求的那次运行会被**丢弃** —— 因此程序必须在不配置任何依赖该工具的东西的情况下返回，它
打印的其余内容不会被应用。

自带工具的程序从不调用它，这正是「工程自己点名 cmake 就不下载」的实现方式。

在 `mcpp emit build-database` 下不安装任何东西：计划记一条
`MCPP_BUILD_DATABASE_PAYLOAD_DEFERRED` note，并描述其余部分。

### 陈述构建工具链：工具链阶段（协议 15）

清单写了 `[toolchain] default = { configure = "build.mcpp" }` 的根程序运行两次。第一次
`mcpp::phase()` 为 `"toolchain"`，程序在那里陈述构建这个工程所用的工具链：

```cpp
if (std::string_view(mcpp::phase()) == "toolchain") {
    mcpp::toolchain("path", "/opt/acme-llvm");
    mcpp::toolchain("origin", "build.mcpp:7");   // 构建报告的那一行
    return 0;
}
```

该阶段在目标依赖图解析之前运行，因此工具链是它唯一可以陈述的东西：那里的一条 flag、一个
源文件或一个 action 会被按名拒绝。`mcpp.plugins.toolchain`（mcpp:plugins，feature
`plugins-toolchain`）构造该陈述，包括从厂商 SDK 的环境脚本构造。见
[20 —— 工具链管理](20-toolchains.md)。

### 依赖产出的 host 工具（2026.8.5.1+）

在 `mcpp.toml` 里声明需求，然后调用它：

```toml
[dependencies]
protobuf = { version = "35.1", tools = ["protoc"] }
```

```cpp
// build.mcpp
import mcpp;
int main() {
    const char* protoc = mcpp::dep_bin("protobuf", "protoc");
    // … invoke it, then declare what it produced …
}
```

mcpp 会**为构建机器**构建那个 `kind = "bin"` target（即使在 `--target` 下），
全局缓存，并把路径交回。这个请求写在 `mcpp.toml` 而不是这里，理由和依赖本身
一样：向依赖图索取一个额外产物是**图级别**的请求，而图必须保持可静态分析。
完整契约（含 `[tools.overrides]` 与 `reexport = true` —— 库据此把整条工具链交给
调用方，因此只需写**一条**依赖而不是四条）见本章*依赖产出的 host 工具*。

**在 `mcpp emit build-database` 下，一个构建失败的 host 工具是一条警告，不是
丢掉的计划。** 规划对每个成员继续进行，`dep_bin` 答的是那个工具**将会**被发布
到的路径——与一次成功构建会占据的同一个路径，在构建真正跑之前就已经定死。
仅仅**指名**这个工具，配置结果与成功构建之后完全一样。而**调用**它——在配置期
就把它跑起来，上一段的写法止步的地方——会失败，因为那个路径什么都不指向；
这次失败只算在这个包自己的指令头上（它构建程序那部分的描述），绝不会连累
整条命令。这个工具在一次真正的 `mcpp build` 里仍然会被构建：程序在那里可能
会运行它，它的 blocking check 也仍然会跑，因为把一个未经校验的工具放进
store、用的还是校验通过才用的那把键，比不构建它更糟。优先从一个 `action` 的
命令里（施工）运行 host 工具，而不是在 `main()` 里（配置），这样这个工具当下
能不能构建，就不会决定规划是否还能看见这个包。

### 用通配符声明输入：`rerun_if_changed_glob`（2026.8.6.2+）

重跑键由**声明过的**输入构成。声明具体文件是可行的；而 glob 一个目录不可行 ——
新增一个 `.proto` 不改变任何已声明文件的哈希，于是程序不重跑，新文件静默地永远
不被生成。`rerun_if_changed_glob` 就是程序用来说「我的输出取决于这里有哪些文件」
的方式：

```cpp
import mcpp;
int main() {
    mcpp::rerun_if_changed_glob("proto/**/*.proto");
    // … scan the directory, declare one action per file …
}
```

模式相对 manifest 目录，`*` / `**` 的文法与 `sources = [...]` 完全一致，遍历方式也相同：
跟随目录符号链接，符号链接环只进入一次，不进入名为 `.git`、`.mcpp` 或 `target` 的目录、
构建输出目录以及已登记的子模块（2026.10.5.1+）。它的指纹
是**排序后的匹配路径集合**，不含其他任何东西：

- **不含内容** —— 字节内容重要的文件本来就该用 `rerun_if_changed` 声明，那条
  条目已经在哈希它；
- **不含 mtime 与 size** —— mtime 在 `git checkout`、容器构建、`rsync` 下都不
  稳定，而 size 是比上面那个哈希更弱的信号。

构建输出目录与 `.git` 永远不进入集合，因此再宽的模式也不会让程序对着自己的产物
无限重跑。固定前缀经过被排除目录的模式（`target/**/*.in`、`.git/HEAD`）永远不会匹配，
构建以警告指出该模式；监视单个文件的内容用 `rerun_if_changed`。

**包外的输入**（2026.10.5.1+）。当包是工程本身、path 依赖或工作空间成员时，模式可以
离开包：

| 模式 | 监视对象 |
|---|---|
| `../inputs/**/*.in` | 同级目录，包括首次构建后才创建该目录的情况 |
| `/srv/data/**/*.csv` | 一个绝对路径目录，按绝对路径匹配 |

在 registry 或 git 依赖中，经由 `..` 或以绝对路径离开包的模式是错误，错误信息指出包与
模式。宽泛的固定前缀（`../../**`）在每次快路径检查时都会遍历整棵树，具体的前缀让检查
保持简短。

**声明过的输入在快路径上同样被比较**(2026.9.5.4+)。当所有源文件都不比
`build.ninja` 新时，工程走快路径，跳过读取构建程序缓存的那个阶段；在 2026.9.5.4
之前，快路径只问 glob 的路径集合。数据文件既不在 `src/` 下也没有 C++ 扩展名，mtime
扫描同样看不见它：改了它，上一次的产出原样留着，构建打印 `Finished dev in 0.00s`。
现在快路径按缓存记录的方式比较三类输入 —— glob 的路径集合、声明文件的内容哈希、
声明环境变量的值 —— 因此 `rerun_if_changed` 在两条路径上含义相同。

### 声明产出而非执行动作：`mcpp::action`（2026.8.5.1+）

在**这里**直接把源码写出来是省事的路，超过一定规模就是错的：它每次 prepare 跑
一遍、全量、串行，失败还只报「build.mcpp exited 1」。**声明**这份工作，它就成为
构建图里的一条边 —— 增量、并行，失败能归因到具体那条边。

```cpp
import mcpp;
int main() {
    const std::string out = std::string(mcpp::out_dir()) + "/foo.pb.cc";
    mcpp::action a;
    a.id = "protoc:foo";
    a.role = mcpp::roles::source;   // source | check | object | artifact | prepare
    a.cwd(".")   // 下面的相对路径以包的目录为准
     .arg(mcpp::dep_bin("protobuf", "protoc"))
     .arg("--cpp_out=...").arg("proto/foo.proto")
     .input("proto/foo.proto")
     .output(out.c_str())
     .submit();
}
```

五种 role，一个原语 —— `role` 只决定这条边的输出接到哪：

| `role` | 输出 | 顺序 | 典型 |
|---|---|---|---|
| `source` | 可编译的进编译集，其余只产出、不编译 | **声明它的那个包的每条编译边都等它** | protoc、转译器、协议/IDL 生成器 |
| `check` | 一个 stamp 文件，由 mcpp 写入 | 与编译并行；`blocking = true` 让该包的编译边等它 | clang-tidy、格式/ABI 检查 |
| `object` | 进**链接**集 | 链接边消费它们 | 资源编译器、`objcopy` 嵌 blob、生成的 `.def`、预编译 `.o` |
| `artifact` | 一个新文件 | 它的**输入**是链接产物，所以在链接之后跑 | 签名、打包、size budget |
| `prepare` *(protocol 12)* | 一个由 mcpp 写入的 stamp，加上一个声明的目录(`output_dir`)，由命令去填充 | **该包每一条编译边、以及整个构建计划里每一条链接边都等它** —— 见下 | 把一份 vcpkg manifest 或一个 CMake 子工程安装进某个前缀、解开一个 SDK |

`artifact` 也是唯一允许写 `${mcpp.stage_dir}` 的 role —— 见下文
[产出可分发物](#产出可分发物pack_format-与-stage_dir20269111)。其余几个 role 跑在链接
之前或与链接并行，没有任何已暂存的东西可读，所以 mcpp 会拒绝这个占位符，而不是把它展开成
一个恰好存在的路径。

**用 `mcpp::roles` 常量拼写 role**(protocol 12)，而不是裸字符串。一个写下
`a.role = mcpp::roles::prepare;` 的 build.mcpp 在旧引擎上会直接**编译失败**，并指出
缺失的那个常量——与 `mcpp::deploy`、`mcpp::runtime_search_dir` 给出的是同一种编译期
信号。自 protocol 12 起，一个哪个都不是的 role 字符串会被引擎拒绝并列出这五个；在此之前，
一个未识别的字符串会被静默读成 `source`，这就在无声之间改变了一个 action 的含义。
手写的冻结表面(一个手写 `printf("mcpp:action=...")` 的程序)仍然可以直接写字符串。

全程不涉及任何 phase 机制。`object` 与 `artifact` 由 ninja 自己的文件依赖定序 ——
这也是为什么 `artifact` 不会像朴素的「post 构建钩子」那样把自己重复施加一遍。
`source` 与 blocking 的 `check` 则由一条 order-only 边定序：从声明它的那个包的
编译边，指向该包的 action 产物。

> **`source` 为什么需要这条边（mcpp 2026.8.30.2+）。** 生成的 `.cpp` 会成为编译它
> 那条边的输入，所以顺序是白得的。生成的**头文件**永远不会：它是通过 `-I` 找到的，
> 而能记录它的 depfile 要等到某次编译成功之后才存在。在此之前，一个产物全是头文件的
> action 在 `build.ninja` 里有节点却无人可达 —— 不在 `default`、不在 goal 集、没有
> 任何边消费它 —— 于是它从不执行。这条边**按包**划分，因为 `include_dir` 只染色声明它
> 的那个包自己的 TU。

mcpp 不在 action 的产物位置写任何东西：action 是其产物唯一的写入者（mcpp 2026.10.10.1+）。
生成的翻译单元以声明的形式进入规划——它的路径与扩展名，以及 action 声明它提供与导入的
模块——只由消费它的那次编译读取。`--configure-only` 之后，生成的文件尚不存在，
`compile_commands.json` 在它首次构建之前就已写出它的条目。

**命令自己发现依赖的 action 要声明 depfile**(mcpp 2026.9.7.1+)。`input()` 在
`build.mcpp` 运行时就把边的输入定死了，而那时命令还没执行，所以一个靠解析源码才知道自己
`#include` 图的编译器没有任何通道把结果报回来 —— 改动一个命令只是**读**过的文件不会触发
任何重建，`mcpp build` 会在一个陈旧产物上保持绿色。

```cpp
a.depfile = dep.c_str();        // a path the command writes
a.arg("--depfile").arg(dep.c_str());
```

mcpp 为那条边写出 `depfile =` 与 `deps = gcc`，ninja 读取该文件并把它列出的文件并入这条边
的依赖。与此相关的每个设备编译器都已经能输出它：`glslangValidator --depfile`、
`glslc -MD -MF`、`slangc -depfile`、`nvcc`/`clang` 的 `-MD -MF`。

> **不要同时把 depfile 声明为 `output()`。** `deps = gcc` 会让 ninja 读完即删，所以一条
> 承诺了该输出的边会永远是脏的。

**check 的命令不必自己写 stamp**(mcpp 2026.8.29.1+)。判定是退出码，stamp 是**构建图**
需要的记账。在此之前每个 check 都需要一个包装脚本去 touch 那个文件 —— 而 command 是
argv、不假设有 shell，所以那个包装器**根本没法可移植地写出来**。

**一个 `check` 或 `prepare` 命令成功之后，每个声明的 stamp 都比每个输入新，无论命令自己
有没有写它**(protocol 12)。mcpp 会创建每一个缺失的 stamp，并把每一个**已存在**的 stamp
的修改时间设为当前时刻——无条件地，不只是在某个输入变化之后——这样一个什么都不写的
check(clang-tidy、经由某个规则包运行的一次安装)就不会仅仅因为自己的 stamp 比它已经
反应过的某个输入更旧而重新运行。自己写 stamp 的命令不受影响：这次运行中命令自己创建或
改写过的文件本来就和命令留下的一样新，再 touch 一遍不改变任何构建会读到的东西——一个
stamp 不会喂给任何编译或链接边，只喂给下文说的那条 order-only 边。命令失败时什么都不写。

> stamp 缺失**不会**让构建失败。ninja 只是留着那个声明的输出不存在，并在之后**每次构建
> 都重跑**那条边 —— 看起来像一个通过了的检查，实际上它从未被满足。

`object`（2026.8.7.1+）可选 `.target("name")`，可重复。它之所以需要名字：与
`artifact` 不同，它跑在链接**之前**，没有 `${mcpp.target_file:…}` 可以反推。
**每一个**匹配不到链接单元的名字都是错误 —— 包括写在一个匹配得上的名字旁边的那个，
那正是拼错真实的样子。

**优先省略它。** 不写 target 时，产物接到本次构建里该包产出的每个镜像 —— 可执行、
动态库，**以及测试二进制**。测试二进制在这个集合里，是因为它链接的是同一份库代码：
把它排除掉，`mcpp build` 会通过而 `mcpp test` 在这个 action 本来要提供的那个符号上
报 `undefined symbol`。改成显式点名也不行 —— 测试链接单元是从 `tests/*.cpp`
**发现**出来的，名字不在 `mcpp.toml` 里，而写了它的 `build.mcpp` 在普通
`mcpp build` 下会直接构建失败，因为那条链接单元根本不存在。

如果本次构建里没有任何东西能接收这些产物（纯静态库包），mcpp 会报一条 degradation:
这条边只能经由链接被达成，没有链接就意味着命令一次都不会跑，而构建什么都不说。

> 写进 `[build].ldflags` 的预编译对象同样到达链接器，其中点名的文件是链接的输入（见下文
> “链接读取的文件”），但构建产生的文件由动作的输出承载。Windows 资源请用
> [`[resources]`](04-mcpp-toml.md)；`object` 是其余一切的出口。

#### 链接读取的文件

链接读取的文件改变时，链接重新运行。链接的输入有两个来源（SPEC-004 §8.1）：

1. **链接词点名的文件。** 对链接行的每个词（`[build] ldflags`、`mcpp:link-flag=` 以及依赖传播的词）
   取候选：整个词；`=` 之后的部分；以 `,` 分隔的每一段及段内 `=` 之后的部分；MSVC 链接方言下以 `/`
   开头的词中第一个 `:` 之后的部分。候选是绝对路径，且指向一个现有的普通文件或构建中某个动作声明的
   文件时，它是输入。`@<文件>` 加入该响应文件及其列出的绝对路径；响应文件按读取它的工具的规则分词：
   MSVC 链接方言下为 `CommandLineToArgvW` 的规则，反斜杠只转义引号；其余为 GNU 驱动的规则
   *(2026.11.19.1+)*。`--js-library=<文件>`、
   `-Wl,--version-script=<文件>`、`-Wl,-force_load,<文件>` 与 `/DEF:<文件>` 都在其中。
2. **链接器的报告。** 目标为 ELF、且链接器接受 `--dependency-file=<文件>`（GNU ld 2.35 起、gold、
   ld.lld）时，链接边记录链接器读取的文件，与编译边记录编译器读取的头文件相同：经 `-L`、`-l`
   找到的库与链接脚本以 `INPUT` 引入的文件都在其中。链接器是否接受该选项按链接器实测一次，
   答案保存在探测缓存中。工程的 `[build] ldflags` 写出 `--dependency-file` 时，链接器只写一个
   文件，写出的是工程的文件，mcpp 不再加入自己的选项；这些链接只有第 1 条，构建报告这一点
   （`build/link-report`）。

相对路径，以及规划时既不存在、也不由动作声明的文件，不是输入，除非链接器报告了它。

**必须写出输出文件名。** mcpp 在 prepare 期就定死源码集、fingerprint 与模块图，
所以名字未知的产物无法构建。内容可以晚到，名字不行。畸形 action 是**硬错误**，
绝不静默跳过。

**列表没有声明上的长度上限**(2026.9.13.1+)。`inputs`、`outputs` 与 `command`
随声明增长；一棵两百个文件的生成树就是两百次 `output` 调用。2026.9.13.1 之前，
内置模块把每个列表放在定长数组里（`inputs` 与 `outputs` 各 8192 字节的序列化
JSON），放不下的声明会被拒绝，于是一个消费者的 checkout 深度决定了四十个文件的
列表能否被接受。仍然有上限的是**运行期的命令**，由操作系统对进程参数的限制决定
（Linux 上每个参数 128 KiB,Windows 的 `CreateProcess` 是 32767 个字符）；那是
工具自己命令行的上限，一个要接收几百个文件的工具用它自己的 response file 或目录
参数来接收。引擎自己针对它的守卫量的是命令而不是边：action 的输入与输出是图上的
边，从不进入 argv。

生成**模块接口**时，把它的接口也声明出来：

```cpp
a.output(gen.c_str()).provides("my.generated").imports("std").submit();
```

规划以该声明作为这个单元的模块接口，build 期由编译器自己的 P1689 输出复核——与
`[modules].scan_overrides` 同一条「声明 + 验证」的取舍。生成的模块接口不写
`.provides(...)` 时，构建中没有它的 BMI，导入它会失败；构建把这样的 action 报为
degraded（`build-program/provides`）。

#### 环境变量与工作目录：`env` / `cwd`（protocol 13）

action 的命令是 argv，不是 shell 命令行，因此 `NAME=value cmd` 与 `cd dir && cmd` 对它
不可用。一个由环境变量配置、或必须在某个目录中运行的生成器，在 action 上陈述两者：

```cpp
mcpp::action a;
a.id   = "gen";
a.role = mcpp::roles::source;
a.env("GEN_MODE", "release")
 .cwd("tools")                       // 相对于包根
 .arg("./gen").arg(out.c_str())
 .output(out.c_str())
 .submit();
```

引擎的 action 包装器在运行命令之前设置它们。声明的输入、输出与 stamp 在生成计划时解析，
不随 `cwd` 移动；命令自己的参数原样传递，其中的相对路径相对于 `cwd`。变量的值属于这条边的
命令行，值改变时该 action 重新运行。两者都未声明的 action，其命令行与 protocol 12 逐字节
相同。

#### 生成单元的编写文件：`.origin()`(2026.11.23.1+)

写出某个人工编辑文件之变换副本的 action（改写了 import 的源文件、加了前置内容的模块单元），以
`.origin(...)` 指名该文件。该文件是 action 的输入之一，action 的角色为 `source`：

```cpp
const std::string in = std::string(mcpp::manifest_dir()) + "/templates/core.cppm";
a.role = mcpp::roles::source;
a.arg("rewrite").arg(in.c_str()).arg(out.c_str())
 .input(in.c_str())
 .origin(in.c_str())
 .output(out.c_str())
 .provides("app.core")
 .submit();
```

构建数据库以 `ide.generated[].origin` 陈述这一关系（[50](50-machine-output.md)），编辑器据此把
编写的文件显示为该单元的源。引擎不由输入推断这一关系。不在输入中的 `origin`，或陈述在其他角色
action 上的 `origin`，在构建程序运行时被拒绝。在 `.provides(...)` 中声明某模块主名的单元是该模块
的接口单元。编写的文件同时列在 `sources` 中时，二者都提供该模块，拒绝第二个提供者的错误写明这一
关系。

#### action 中的依赖程序：`${mcpp.artifact:}`(2026.9.27.1+)

带 `artifacts = ["<bin>"]` 的依赖边为消费方的目标构建该程序（[05](05-dependencies.md)）。
action 以 `${mcpp.artifact:<依赖>/<bin>}` 在参数与输入中引用它：

```cpp
a.arg("cp").arg("${mcpp.artifact:updater/updater}").arg(out.c_str())
 .input("${mcpp.artifact:updater/updater}")
 .output(out.c_str())
 .submit();
```

占位符不对应任何 `artifacts` 条目时，规划失败，错误中点名该占位符。

#### 可选 action 进度（2026.11.5.1+，协议 18）

在 build.mcpp 中设置 `a.progress = true`，即可为该 action 启用进度报告。默认值为 `false`，五种角色均支持。可以报告时，命令收到 `MCPP_ACTION_PROGRESS_FILE`；变量缺失或为空时按关闭处理。该路径在包括 Windows 在内的所有宿主上均以 UTF-8 编码。

工作程序以原子替换方式写入最新 JSON 快照，例如 `{"v":1,"seq":2,"phase":"compile","done":3,"total":9}`。不知道总量时可以只报告 `phase`。构建状态在 action 执行期间显示最新有效快照。计数描述 action 内部的工作，不计入外层 Ninja 完成项；成功仍由命令退出状态与产物检查决定。

运行通道为本次执行分配，不是声明的输入或输出。修改构建程序启用报告仍可能重新规划构建。现有 NDJSON 构建事件的含义保持不变。快照字段、限额和次序见 [SPEC-007 §3.1](../specs/build-plugins.md#31-可选-action-进度协议-18)。

### 部署程序生成的东西：`deploy`（2026.9.12.3+,protocol 11）

`[runtime] deploy`（docs/04 §2.11）把包里已经存在的一个文件，放到相对可执行
文件的某个路径。它点不了一个 action 后一步才产出的文件，因为它的 `from` 按包根
解析，并拒绝绝对路径——而一个 action 声明的输出通常是 `MCPP_OUT_DIR` 下的
绝对路径。`mcpp::deploy` 就是同一次放置，从构建程序里发出：

```cpp
import mcpp;

int main() {
    const std::string out = std::string(mcpp::out_dir()) + "/final/resources.bin";
    mcpp::action a;
    a.id   = "gen-resources";
    a.role = "source";                 // produced, not compiled — see `action` above
    a.arg("resource-compiler").arg("assets/").arg(out.c_str())
     .output(out.c_str())
     .submit();

    mcpp::deploy(out.c_str(), "myapp.resources");
}
```

- **`from` 是一个文件，不是一个目录。** prepare 期无法得知一棵生成目录里都有
  哪些成员，因此不能成为图节点；一棵 N 个文件的生成树对应 N 个输出与 N 次
  `deploy` 调用。
- **`from` 可以是绝对路径或按包根解析的相对路径。** 传入一个 action 自己声明
  的输出，天然让拷贝边依赖上那个 action——边的输入就是 action 的输出，
  ninja 据此排序，不必再写别的东西去串联两者。
- **`to` 遵守与 manifest 键相同的规则**：`/` 分隔、不得含 `..` 分量，
  `"."` 表示可执行文件自己所在的目录。违反规则的路径会被拒绝，拒绝信息指出
  该指令与声明它的包。
- **在缓存命中时被重放。** `deploy` 指令与 `runner`、`warning` 一样进入构建
  缓存；即使手工删掉 `bin/` 之后，一次缓存命中的重跑也会像真正跑过一样把
  文件恢复回来。
- **由 `mcpp pack` 在每种格式里，按相同的相对路径暂存到打包后的可执行文件旁边**：

  | 格式 | `to = "myapp.resources"` 落在哪里 |
  |---|---|
  | tar、dir、AppImage、MSI | 可执行文件旁边的 `bin/myapp.resources/` |
  | `.app`（macOS、iOS） | bundle 的可执行文件目录 |
  | `.apk` | `assets/myapp.resources/` |
  | web | 静态目录里同一个相对路径，与 `<name>.js` 放在一起。想把文件放进 `.data` 预加载的项目改用链接标志 `--preload-file <dir>@/<to>`，那是一条普通的链接标志 |

### 一个启动期搜索目录：`runtime_search_dir`（protocol 12）

`runtime_search_dirs`（docs/04 §2.11）声明产物运行时要搜索的一个目录。
它是一个固定的 TOML 数组，因此点不了一个只有 build.mcpp 才能发现的目录——
一个 vcpkg 前缀的 `bin/`(Windows)或 `lib/`(其它平台)、一个 Qt SDK 的
`bin/`，或一个由 `prepare` action(见下)填充的目录。`mcpp::runtime_search_dir`
就是同一次声明，从构建程序里发出：

```cpp
import mcpp;
import std;

int main() {
    const std::string qtPrefix = locate_qt_prefix();   // 本包自己怎么找到它
    // 导入库在 lib/ 下；mcpp run 与 mcpp pack 在启动时要找的那些 DLL
    // 在 Windows 上是在 bin/ 下。
    mcpp::link_search((qtPrefix + "/lib").c_str());
    mcpp::runtime_search_dir((qtPrefix + "/bin").c_str());
}
```

- **直接并入 `LinkIntent::runtimeSearchDirs`**，与 `runtime_search_dirs` 从
  TOML 填的是同一个字段——不是那个不再获得新指令的遗留字段
  `[runtime] library_dirs`（docs/04 §2.11）。一个由指令声明的目录，到达该字段
  的每一个读者，与写在 `mcpp.toml` 里的完全一样：`mcpp run` 的加载器路径、
  `mcpp pack` 的闭包搜索，以及 ELF 与 Mach-O 上的 RUNPATH/rpath（绝不是
  `-L`——一个启动期搜索目录不是一个链接库搜索路径）。
- **`dir` 可以是绝对路径或按包根解析的相对路径。** 相对路径按包根解析，
  与其它每一个 `AbsPath` 指令（`include-dir`、`deploy` 的 `from`）一样。
- **该目录在此程序运行时不必存在。** 一个 `prepare` action 可能在构建期之后
  才把它填充起来——见下。
- **到达消费者。** 一个依赖声明的目录，经由清单键所走的同一个合并
  （`resolve_runtime_contract`，`plan.cppm`），并入它的消费者的可执行文件。
- **在缓存命中时被重放。** `runtime-search-dir` 指令与 `deploy`、`warning`
  一样进入构建缓存；一次缓存命中的重跑会像真正跑过一样把它恢复回来。

### 施工时文件名未知的构造：`prepare` role（protocol 12）

`source`、`check`、`object`、`artifact` 都在提交时就命名了自己的输出，
因为 mcpp 在 prepare 阶段就定死了源集合、指纹与模块图。把一份 vcpkg
manifest 或一个 CMake 子工程安装进某个前缀、或者解开一个 SDK，都不是这个
形状：施工写出的文件在命令运行之前是不知道的——往往连名字都不知道，只知道
**目录**。`prepare` 就是为此而设的 role：

```cpp
import mcpp;
import std;

int main() {
    const std::string prefix = std::string(mcpp::out_dir()) + "/vcpkg-install";
    mcpp::action a;
    a.id   = "vcpkg:install";
    a.role = mcpp::roles::prepare;
    a.arg("vcpkg").arg("install").arg("--x-install-root").arg(prefix.c_str())
     .input("vcpkg.json")
     .output((prefix + ".stamp").c_str())
     .output_dir(prefix.c_str())
     .submit();

    mcpp::link_search((prefix + "/lib").c_str());
    mcpp::runtime_search_dir((prefix + "/lib").c_str());
}
```

- **输出。** 一个或多个 stamp，由引擎按 `check` 的方式写入（见上文的 stamp
  规则），以及一个声明的目录，`output_dir(dir)`，由**命令**去填充。**如果
  命令成功而那个目录不存在，或者除该 action 的 stamp 之外不含任何文件，引擎
  不写 stamp，并以指出该目录的消息使这条边失败**——无论命令有没有创建过它：
  例如一个 Qt `lupdate` action 的目录，是它要改写的一棵既有源码树，从来不是
  一个全新的目录。stamp 可以位于该目录之内，也可以在它旁边。
- **顺序。** 声明它的那个包的每条编译边都等它，走的是 blocking `check` 用的
  同一条 order-only 边；整个构建计划里的每一条**链接**边也都等它，因为任意
  一个包声明的 `runtime_search_dir`（或任何其它 link-global 指令）都被并入
  整个计划共用的**同一个** `LinkIntent`——一个 `prepare` 填充的目录，必须在
  任何可能读它的链接之前就存在，不只是声明它的那个包自己的链接。
- **对它产物的引用是配置时就定死的名字。** 一旦目录存在，构建就按**目录**
  去读它：目录本身用 `include_dir`/`link_search`/`runtime_search_dir`，
  目录里某个文件的完整路径用 `link_flag`。`prepare` 不改变这些指令原有的
  行为。
- **为什么是一个 role，而不是 `check` 加 `blocking = true`。** role 会被
  引擎的决策读取，这是单靠 `blocking` 做不到的：把施工标成校验，会让它在
  未来某条只针对 check 的策略出现的那一刻，与真正的校验混同。
- **进度行**里，一个 `prepare` action 标为 `PREPARE`，与 `CHECK`、`OBJECT`、
  `ARTIFACT`、`GENERATE` 并列。

> **不要在配置期读一个 `prepare` 目录的内容。** 一个 `rerun_if_changed` /
> `rerun_if_changed_glob` 如果命中另一个包（或本包自己）声明的 `prepare`
> 目录内部的某个路径，就是在这个程序**配置**的同时读取一个**施工结果**：
> 第二次构建是对的（上一次构建已经把目录填好了），第一次是错的。mcpp 会
> 警告，点名两条路径，而不是拒绝——这个程序今天仍然能正确地完成配置。这正是
> 「监视一个安装前缀，把第一次安装的库放到下一次规划里」这种做法的形状；
> 应改为给这个前缀声明 `runtime_search_dir`，让一个 `prepare` action 去做
> 安装本身。

### 产出可分发物：`pack_format` 与 `stage_dir`（2026.9.11.1+）

一个 `.msi`、一个 `.deb`、一个 AppImage、一个签过名的 `.app`，都不是那四个 role 的
惯常活计，而它们全都是 `artifact`：每一个都消费**链接产物**，产出用户去安装的东西。
引擎为它们加的是一套机制，而不是任何一种格式。

`mcpp pack --pkg-format <name>` 把 `<name>` 交给解析后的图去解决，方式与 `--target`
够到一个引擎不必逐个认识的三元组相同。`tar` 与 `dir` 仍然是 `mcpp pack` 自己拥有的
归档形状；此外的一切都来自某个包。

一个提供方有两半，而这两半不许被并成一半：

```cpp
import mcpp;
import std;

int main() {
    // Half one, unconditional.
    mcpp::provides_pack_format("appimage");

    // Half two, conditional.
    if (std::string_view(mcpp::pack_format()) != "appimage") return 0;

    const std::string out = std::string(mcpp::out_dir()) + "/app.AppImage";
    mcpp::action a;
    a.id   = "appimage";
    a.role = "artifact";
    a.arg(tool).arg("${mcpp.stage_dir}").arg(out.c_str())
     .input("${mcpp.target_file:app}")
     .output(out.c_str())
     .submit();
    return 0;
}
```

**无条件声明，有条件提交。** 声明是让引擎能回答一个发起请求的那次构建自己回答不了的
问题：`--pkg-format bogus` 要点名**当下确实可用**的那些格式，`--help` 要说「解析后的图
提供的任何格式」。两者读的都是一次「什么格式都没要」的 pass 收集到的集合。一个只在被
问到时才声明的成员，对它的作者仍然照常工作 —— 作者永远传的是自己那个格式 —— 而对其他
所有人，这个集合变成不可知的。对一个谁都没为之提交的格式，mcpp 会拒绝，而不是报告一次
「什么包都没产出」的成功打包。

**提供者从哪个程序组装产物。** 只包装被打包的包中一个程序的提供者，在声明旁无条件地陈述是哪一个：

```cpp
mcpp::provides_pack_format("web");
mcpp::pack_program("app");          // 协议 19，mcpp 2026.11.16.1
```

此后未指名程序的 `mcpp pack --pkg-format web` 打包 `app`；命令行指名的程序优先；陈述的程序不在本次构建中时，
拒绝消息指名提供者。提供者在第二遍中什么也没有提交时，拒绝消息列出它在这一遍中陈述的警告（`mcpp::warning`、
`mcpp::report`）作为原因。因此提供者以这两者说明为何不提交，而不写标准错误：mcpp 只在程序失败时显示标准错误。

**`-o <目录>/` 写入产物在其旁读取的文件。** 产物是没有被其他 action 消费的输出。`-o <目录>/` 时产物以其名字写入该
目录；它消费的输出中位于产物所在目录之下的，按相对产物的位置一并写入（2026.11.24.1）。`web` 的页面因此与其 `.js`、
`.wasm` 和部署的文件一同到达。每个目标位置被替换，目录中的其他内容不变。

**`mcpp pack --pkg-format <name>` 会 prepare 两次。** 一条 `artifact` action 是一条
ninja 边，而那棵暂存树是 mcpp 在链接**之后**产出的，所以这棵树不可能成为构建出它自己
那一次 pass 的输入。第一次 pass 收集声明，并在任何东西被编译之前拒绝未知的格式；随后
才是构建与暂存；第二次 pass 设上 `pack_format` 与 `pack_stage_dir`，并构建提供方提交
的那条边。第二次 pass 里没有任何值是重新推导出来的 —— 三元组与暂存路径都是第一次
pass 和那次暂存已经回答过的。

**暂存树是一个 bundle，不是一个根文件系统。** 它就是 `--mode vendored` 的含义：
`bin/`、`lib/`，可重定位、根在哪儿都行，并且已经过了 strip 策略、调试信息拆分与
`include`/`exclude`。一个 AppImage、一个 `.app`、一个 `.msi` 要的就是它现在这个样子。
而要一棵 FHS 树的格式（`.deb`、`.rpm`）自己负责重排布局，因为一个文件该落在哪个目录是
那个格式的知识，不是引擎的。

**库包按其包树暂存（自 2026.12.18.1 起）。** `mcpp pack <库> --pkg-format <name>` 交给提供方
单腿的 `mcpp.toml`、`mcpp-package.json`、`interface/`、`include/`、`lib/<三元组>/`
（含 `pkgconfig/` 与 `cps/` 描述）、`share/licenses/<包>/` 与树根发布文件；兄弟
`.stage-manifest` 记为 `closure = not-walked` 并给库树理由，不带 `needs` 行。
`mcpp-package.json` 列出暂存的每个文件及其 `role` 与 `leg`；提供方决定分发布局，形状
契约见 [12 —— 分发格式](12-binary-distribution.md) 与 SPEC-014 §6、§8.1。多于一条腿的
库包使用提供者的格式时在编译前被拒绝，因此提供方总是拿到单架构的树。第二遍中
`${mcpp.stage_dir}` 与 `mcpp::pack_stage_dir()` 指向这棵树，与程序包相同。

`mcpp pack --pkg-format dir` 把同一棵树写到一个路径上就停下，这是人去查看一个成员将会拿到
什么的方式。

**`mcpp pack` 报告的是这次请求**引入**的那些 artifact action。** 一条无论有没有人
要格式都在场的 action —— 一个签名 stamp、一次 size budget —— 不是可分发物，点名它会
是一个看起来像对的错答案。这个判据里没有任何一项是成员的性质：一个只打包一个具名程序、
从不读暂存树的格式，与一个消费整个闭包的格式被同等识别。对一个谁都没为之提交的格式，
会被点名拒绝。

**写了 `${mcpp.stage_dir}` 的 action 会自动获得一条对这棵树的 manifest 的依赖。**
mcpp 会写出 `<暂存树>.stage-manifest` —— 一个兄弟文件，永不是成员，所以它不会跑进任何
人的安装包里 —— 逐条列出每个已暂存文件的大小与相对路径。这条依赖由引擎添加，因为「用
了」本身就意味着「依赖」：没有它，这条边只在链接产物变化时才变脏，而一个闭包多出了某个
依赖的共享库、同时程序自己的字节并没有变的情况，会把上一次的可分发物原地留下，并报告为
已是最新。

**这份 manifest 的第一行是 `closure = walked` 或 `closure = not-walked`。**
`mcpp pack` 会先暂存程序本身与它声明过的运行期文件，再解析该产物的依赖闭包 —— 所以这棵
树可以在闭包不完整的情况下存在：闭包里有一个名字解析不到树能携带的文件（2026.9.14.2+）,
或者在 Windows 宿主上打包一个既非 PE 也非 Mach-O 的产物。`--pkg-format tar` 与
`--pkg-format dir` 在这种情况下让命令失败，因为归档本身就是闭包；一个被分发出去的格式无论如何
都会拿到这棵树，manifest 上多出第二行 `reason = <原因>`。头部之后的 `needs` 行给出每个
被需要的名字以及满足它的东西（[50 —— 机器输出](50-machine-output.md)），自行放置库的
提供方读这些行，而不是从 `lib/` 里推断闭包。

**自己暂存库的成员跟随剥离决定（2026.9.16.1+）。** `mcpp pack` 剥离程序、图构建出的每个
共享库以及工具链运行时的暂存副本，`--no-strip` 与 `--debug-symbols` 管辖其中每一个。
另行放置库的提供方（Android 归档里的原生库）在提交的那次 pass 中读 `mcpp::pack_strip()`
（`"1"` 或 `"0"`）与 `mcpp::pack_debug_symbols_dir()`，于是一个开关管住包里的每个文件。

命令是 **argv 而不是 shell 字符串**（不假设存在 shell —— Windows 没有能依赖的那个），
插值只有封闭的一组：

| 变量 | 含义 |
|---|---|
| `${mcpp.out_dir}` | 构建输出目录 |
| `${mcpp.bin_dir}` | 产出的二进制所在目录:`bin/`;工作区成员的构建程序声明的 action 中为该成员的产物目录(2026.9.29.4+) |
| `${mcpp.compile_db}` | `compile_commands.json` 的路径（clang-tidy 的 `-p` 要的就是它） |
| `${mcpp.contract}` *(2026.10.30.1+)* | 配置的契约 `mcpp-contract.json` 的路径，与该配置的编译数据库同目录：每种语言的编译器与每个单元都带的词（目标、sysroot、目标侧的头文件、平台与 profile 的标志），以及链接驱动、它的词与归档工具。外部构建系统读它，以引擎的方式为目标编译；包自己的包含目录不在其中，引擎为自己的单元选择的 C++ 方言与模块词（`-std=`、`-fmodules`）也不在其中。自 2026.11.7.1 起，链接参数描述目标配置，不含消费包自己的链接标志和库；这些库可能正是外部构建尚待生成的产物 |
| `${mcpp.target_file:<name>}` | target `<name>` 构建出的文件 |
| `${mcpp.objects:<name>}` *(2026.11.19.1+)* | 一个清单文件的绝对路径，清单按链接顺序、每行一个绝对路径列出 target `<name>` 的链接作为显式输入的文件：它的对象、静态并入的依赖与标准库模块的对象，不含以 `-l` 指名的库。只用于 `artifact` 与 `check` 角色；清单与其中每个文件都是该 action 的输入，对象重新编译后 action 重新运行。`mcpp::objects_of("<name>")` 返回该记号（协议 20） |
| `${mcpp.objects_rsp:<name>}` *(2026.11.19.1+)* | 同一清单按响应文件的引号规则写出，供以 `@file` 读取的工具（`ar`、`llvm-ar`、`lib.exe`）使用；含空格的路径加引号。`mcpp::objects_rsp_of("<name>")` 返回该记号 |
| `${mcpp.stage_dir}` *(2026.9.11.1+)* | `mcpp pack` 暂存出的那棵树，绝对路径。仅 `artifact` role 可用，且仅在 `mcpp pack --pkg-format <name>` 下可用 |
| `${mcpp.self}` *(2026.9.13.1+)* | 启动引擎的词，绝对路径：原生的引擎是一个词，即构建目录里指向它的链接 *（2026.12.20.1；此前是引擎自己的可执行文件）*；ok 镜像形态的引擎是两个词，即构建目录里名为 `okrun` 的运行器与镜像 *（2026.12.22.1）*。写成命令中一个完整的元素时展开为这些元素；在元素的一部分中是第一个词，所以构建程序把它写成一个完整的元素。action 的命令是没有 shell 的 argv，构建程序因此没有可移植的拷贝手段；引擎在构建运行的每台机器上都在，`${mcpp.self} stage --verify content --output <dst> <src>` 拷贝一个文件、创建目标的父目录、只在字节不同时写入。这个参数形状自 2026.9.13.1 起是契约；写下它的构建程序即以该版本为下限。`${mcpp.self} write --output <文件> [--append <文件>]... -- <行>...` *(2026.11.19.1+)* 写出 `--` 之后的各行（每行以换行结尾），再写出每个 `--append` 文件的字节（这些文件须声明为 action 的输入），只在字节不同时写入 |

引擎自身的命令以一条判据为界（SPEC-007 R3.17）：一个输出，内容完全由声明的输入与 argv 决定，
重复执行结果相同。`stage` 与 `write` 满足；删除、建目录、通配、按顺序运行多个程序不满足：多步动作
是插件携带的程序，作为其某个特性的工具声明（见下文“依赖产出的 host 工具”），不是引擎解释的一组词汇。

`${mcpp.*}` 展开出的每个路径都用**正斜杠**拼写。token 会被拼进构建程序写下的
文本，而那段文本用自己的分隔符 `/`；在 Windows 上按原生拼写就会把 `C:\…` 前缀
和那个 `/` 放进同一个 argv token 里。这与 mcpp 给编译器、归档器和每个 ninja
节点名的一贯拼写相同，因此 `${mcpp.out_dir}/gen/x.cppm` 在 Windows 上和在 POSIX
上读起来是同一种分隔符。

上面的裸 stdout 协议仍是底层基底；`import mcpp;` 是其上的类型化层。

### 读取解析后的依赖图：`graph_file`（2026.9.16.1+）

`mcpp::dep_dir` 按名字回答本包自己声明的依赖。一个要合并每个库贡献的东西（资源、平台源码、
一段 Info.plist）的框架，还需要应用没有点名的那些库，而且要按「后来的贡献覆盖先前的」的
顺序。`mcpp::graph_file()` 给出一份描述解析后依赖图的 JSON 文档：

```jsonc
{
  "kind": "mcpp.graph",
  "version": 1,
  "packages": [                        // dependencies before their requesters
    {
      "package": { "canonical": "spike.b@0.2.0", "namespace": "spike",
                   "name": "b", "version": "0.2.0", "source": "path" },
      "root": false,
      "requested_by": [ { "requester": "spike.a@0.1.0", "key": "spike.b",
                          "table": "dependencies" } ],
      "link": { "form": "static", "reason": "..." },     // a library only
      "manifest_dir": "/abs/path/to/b",
      "features": [],
      "targets": [ { "name": "b", "kind": "lib" } ],
      "metadata": { "demo": { "resources": "res" } }      // [package.metadata], verbatim
    }
  ]
}
```

- **根包的程序拿到它；依赖包的程序读到 `""`。** 根包决定这张图，而它的程序运行时这个决定的
  每个输入都已确定 —— 这正是 `dep_linkage` 只提供给根包的原因。
- **在工作区计划中，每个被选成员的程序拿到它自己闭包的文档**，其中它是 `root`，
  `requested_by` 只列出闭包内部发出的请求（2026.9.29.5+）。因此无论命令选中哪些成员，
  这份文档以及程序的重跑键都相同。成员的程序按依赖在前的顺序运行。
- **`[package.metadata.<tool>]` 是包对自身的陈述。** 引擎不解释这张表。其中的路径由读取方
  相对于该条目的 `manifest_dir` 解析，因为只有读取方知道哪些值是路径。旧引擎忽略这张表，
  所以已发布的包可以在其使用方升级之前就写上它。文档中是对本次构建的目标而言的表：写给该目标的表
  （`[target.<selector>.package.metadata.<名字>]`，2026.12.26.1+）取代同名的通用表。
- **文档内容属于重跑键。** 修改某个依赖的 `[package.metadata]` 会让根包的程序重跑；修改该
  依赖的源码不会。
- 这些条目就是 `resolution.json` 的 `graph` 一节再加四项（`manifest_dir`、`features`、
  `targets`、`metadata`），出自同一次推导。

### 接口的名字：`mcpp.core`（协议 14）

引擎提供给构建程序的接口名为 `mcpp.core`，与规范（SPEC-007）对这一层的称呼一致。`mcpp`
是它永久等价的写法：引擎内嵌这两个单元，后者只含 `export import mcpp;`。构建程序可以使用
任一写法，也可以同时使用。

```cpp
import mcpp.core;   // 与 `import mcpp;` 导出相同的符号
```

### 构建信息：解析出的工具链（协议 14）

构建程序以事实的形式读取解析出的工具链。mcpp 不把这些事实翻译成任何外部构建系统的写法；
驱动 CMake、vcpkg、Meson 或 make 的插件负责翻译。不适用时值为空；角色取 `cc`、`cxx`、`ld`、
`ar`、`rc`、`as`、`mt` 之一。

| 访问函数 | 取值 |
|---|---|
| `mcpp::tool(role)` | 这一行在该角色上的工具：GNU 风格的行上是驱动程序，cl.exe 行上是工具集自己的工具 |
| `mcpp::abi_tool(role)` | 目标 ABI 的原生工具：MSVC ABI 上是 `cl`、`link`、`lib`、`ml64` 以及 SDK 的 `rc`、`mt`，与这一行用哪个驱动无关；其他 ABI 上与 `tool(role)` 相同 |
| `mcpp::tool_env()` | 引擎运行这些工具时使用的环境变量，每行一个 `KEY=value`（MSVC ABI 上为 `INCLUDE`、`LIB`、`PATH`） |
| `mcpp::toolset_identity()` | 不含路径的工具链标识，例如 `msvc 14.44.35207; sdk 10.0.26100.0` 或 `clang 22.1.8` |
| `mcpp::msvc_instance_dir()` | MSVC 工具集所属的 Visual Studio 实例；受管工具集为空 |
| `mcpp::ninja_program()` | 供外部构建系统使用的 ninja 程序：mcpp home 中的那一个；`[build] allow_host_tools` 准许时为机器的 |
| `mcpp::cxx_runtime()` | 程序的 C++ 运行时契约：`self-contained`、`toolchain-coupled` 或 `host-coupled` |
| `mcpp::msvc_crt_linkage()` | MSVC ABI 上为 `static`（`/MT`）或 `dynamic`（`/MD`），即 `place-dlls` 读取的值 |

这些值进入构建程序的上下文，因此升级到引入它们的版本之后，每个构建程序会多运行一次。

### 结构化诊断：`mcpp::report`（协议 14）

用 `mcpp::report` 发出的诊断按引擎自己的形式呈现：先是消息，然后是 `impact:` 行与 `help:`
行。它以相同的字段进入 `--message-format json`；`degraded` 级别在 `--strict` 下使构建失败；
缓存命中的运行会再次报告它。`mcpp::warning(text)` 保留，等价于只有消息的诊断。

```cpp
mcpp::report({.severity = "warning",
              .message  = "the generator found no schema",
              .impact   = "no bindings are generated",
              .hint     = "add schema/*.proto"});
```

### 一次放置多个文件：`mcpp stage --list`

`mcpp stage --list <file>` 在一个进程内放置文件中的每一对 `<源>\t<目的>`。每个目的地保持
单文件时的语义：内容相同的目的地不重写，写入在临时位置完成后再改名，同一目的地的多个来源必须
一致。程序的 deploy 条目在两条及以上时，引擎用一条这样的边完成放置；action 也可以调用
`${mcpp.self} stage --list`。

```text
data/a.txt	bin/data/a.txt
data/b.txt	bin/data/b.txt
```

### 插件模块的名字

构建程序导入的模块可以用 `mcpp.` 前缀表明自己是 mcpp 插件，前提是位于所属包自己的命名空间
之下。命名空间不是 `mcpp` 的包若使用保留的第二段或其他命名空间，引擎发出警告；mcpp-index 在
收录包时施行同一条规则。

| 模块名 | 提供者 |
|---|---|
| `mcpp`、`mcpp.core` | 引擎 |
| `mcpp.plugins.*`、`mcpp.deps.*`、`mcpp.rules.*`、`mcpp.dist.*`、`mcpp.tools.*` | 命名空间为 `mcpp` 的包 |
| `mcpp.<namespace>.*` | 该命名空间的包 |

### 未启用的 feature 之后的模块

构建程序导入的模块若只在某个依赖的某个 feature 之后提供，报错写出包名与 feature 名：

```text
error: build.mcpp imports 'mcpp.rules.qt'
  provided by: mcpp.plugins, feature "rules-qt" (not enabled)
  help: enable it on the dependency edge: mcpp.plugins = { ..., features = ["rules-qt"] }
```

### `import mcpp;` 才是会演进的那一面（mcpp 2026.8.5.1+）

和 mcpp 对话有两条路，它们的**兼容性承诺不同**：

| | `import mcpp;` | 手写 `printf("mcpp:…")` |
|---|---|---|
| 兼容性 | 该模块**内置在 mcpp 二进制里**，由运行它的那个 mcpp 现场编译，程序与引擎不可能不一致 | 字符串是冻结的文本，没有任何机制校验它 |
| 新指令 | 以新函数的形式到来 | **不会再新增** |
| 未知指令 | **硬错误** | 警告后忽略 |

用 `import mcpp;` 的程序会自动声明它编译时对应的协议版本（`mcpp:protocol=<N>`，
在 `main` 之前发出，无需自行编写）。mcpp 用它做两件事：

- 程序声明的协议**高于** mcpp 所理解的 → **拒绝执行**，并给出升级提示。继续跑会
  静默丢掉构建依赖的指令，而「构建成功了但那个 flag 根本没到」是最难查的一类问题。
- **未知指令是错误**而不是警告，而且这条错误会把**两种可能的原因都说出来**。
  它没法只说一种：协议号是由**编译**该程序的那个 mcpp 现场打上的，并不由包本身携带
  —— 于是一个写给新 mcpp 的包到了老 mcpp 手里，身上戴的是老引擎的号。
  **两个号一致因此完全不能说明这个键是不是来自未来。**

`printf` 风格的程序什么都不声明，因此保留历史上的「警告并忽略」行为。这一面
**冻结在上表的 11 条指令**上——它仍然能用、也会继续能用，但新能力只在类型化 API 里
落地。**要长期维护的程序请用 `import mcpp;`。**

#### 一个需要更新 mcpp 的包

当已发布的包调用了当前 mcpp 没有的类型化函数时，点名的编译错误之后会跟着：

```
       The `mcpp` build module this engine bundles does not have that name.
       Either the package was written for a newer mcpp (try `mcpp self update`;
       this is mcpp 2026.8.19.2), or the name is misspelled …
```

**包自己处理不了这件事**，而原因值得知道 —— 最直觉的那道防护编译不过：

```cpp
if constexpr (requires { mcpp::runner("qemu"); })   // hard error when absent
    mcpp::runner("qemu");
```

`requires` 表达式作用在一个**不存在的限定名**上时是 ill-formed，而**不是求值为
`false`**。所以语言内没有特性探测这条路。采用了新指令的包在清单中写明版本下限
`[package] mcpp = ">=<release>"`（mcpp 2026.9.28.3+，docs/04）：低于下限的引擎在编译任何
内容之前停止，并写出应安装的版本。更旧的引擎以警告忽略这个键，报告的仍是上面那条诊断。

### `import std;`（mcpp 2026.8.2.1+）

`build.mcpp` 可以 `import std;`（以及 `import std.compat;`），单用或与
`import mcpp;` 并用皆可：

```cpp
// build.mcpp
import std;
import mcpp;

int main() {
    for (auto const& f : std::vector<std::string>{"FOO", "BAR"})
        mcpp::define(f.c_str());
}
```

mcpp 会把它自己构建时用的**同一份** std 模块暂存过来，缓存键是
（工具链 × 标准 × 方言）——所以普通构建下这是零成本，产物本来就在。只有交叉构建
(`--target …`)才会多编一份：`build.mcpp` 在**宿主**上编译并运行，而工程的目标
是别的平台。

`#include` 可以使用；下面的「头文件或模块」一节说明它的代价与取代它的写法。

### 头文件或模块（2026.11.21.1+）

推荐的 `build.mcpp` 导入它所用的东西：标准库用 `import std;`，引擎接口用 `import mcpp;`，
自己的共用代码做成 path 包的模块，列入 `[build-dependencies]` 并导入。以下两种写法可以使用，
不推荐：

| 写法 | 取代为 | 理由 |
|---|---|---|
| 标准库或系统的头文件，`#include <cstdio>` | `import std;` | 程序的每次编译都重新解析头文件；`std` 模块按工具链与标准只构建一次，并与主构建共用 |
| 本包或依赖的头文件，`#include "support/emit.hpp"` | `[build-dependencies]` 中 path 包的模块，导入它 | 包有身份，可在多个程序与包之间共用，其 BMI 只构建一次 |

一个工程第一次构建时，每种写法给出一条两行的 `note`（`MCPP_BUILD_PROGRAM_INCLUDES_HEADER`），
列出使用它的各个包；之后的构建不再重复，直到 `mcpp clean` 删除 `target/`。索引包与 git 依赖的
程序不由工程修改，不报告。写法从程序的文本读出；这条提示不改变构建所做的任何事。

程序的编译读到包外的文件（绝对路径、`../shared/x.hpp`）时，构建依赖于这台机器，包的归档也不含
这个文件。构建按包与文件各警告一次（`MCPP_BUILD_PROGRAM_READS_OUTSIDE`）；`mcpp publish` 拒绝
这样的文件，以及包中未被 HEAD 跟踪的文件，原因标记为 `build-program-unpublished-input`。
程序的读取限于它的包、它的 `[build-dependencies]` 与 store。

凡是 mcpp 能用来构建宿主程序的工具链，都能构建 `build.mcpp`，原生 MSVC 也不例外
——模块处理读的是主构建同一批表，所以 `cl.exe` 的 `.ifc` + `/reference` 不需要
单独支持。

## 以映像运行的构建程序（2026.12.31.2 之后的发布）

在程序是映像的宿主平台下（`--host-platform openkal-platform`，见[平台](35-platforms.md)），构建程序是由平台运行器
启动的映像。它在同一台机器上运行，但不是该机器系统的程序。下面四条规则让构建程序在两种形式下都正确，本机程序同样
适用。

1. **本机是什么，问 `mcpp::host()`。** `__linux__`、`_WIN32`、`__APPLE__` 说明程序以什么形式编译。以映像运行的程序在
   自己的源文件中按这些宏分支时，mcpp 给出警告（`build-program/system-macro`）。
2. **一个程序是若干个词。** `mcpp::tool_command(pkg, tool)` 答复启动依赖工具的词；`dep_bin` 答复它的路径，机器可以直接
   启动的程序用路径即可。

   ```cpp
   import mcpp;
   int main() {
       mcpp::action a;
       a.id   = "protoc:foo";
       a.role = mcpp::roles::source;
       a.cwd(".");
       for (const char* word : mcpp::tool_command("protobuf", "protoc")) a.arg(word);
       a.arg("--cpp_out=gen").arg("proto/foo.proto").input("proto/foo.proto")
        .output("gen/proto/foo.pb.cc").submit();
   }
   ```

   对 `[xlings.dependencies]` 声明的包的程序，`mcpp::xpkg_command(name, program)` 作同样的答复：映像的运行器随包
   带来，工程不另行声明；只为 openkal 发布的包在任何机器上都以此启动。存储中同一版本同时有本机的发行与另一平台的
   发行（`1.0.0` 与 `1.0.0+openkal`）时，`xpkg_dir` 与 `xpkg_command` 答复本机的发行。

3. **工具与库以载荷或依赖声明**，不以 `dlopen` 或某个系统的固定路径取得。
4. **命令是 argv。** 需要 shell 的步骤把 shell 声明为工具。

## 环境契约（mcpp 0.0.95+）

运行中的程序以 `MCPP_*` 环境变量得到构建上下文（对应 Cargo 的环境变量族），
也有类型化读取端：

| 变量 | 类型化读取 | 值 |
|---|---|---|
| `MCPP_TARGET` | `mcpp::target()` | 解析后的 canonical 三元组（交叉构建下是 `--target` 三元组；否则是工具链自己的目标，如 Windows 上 GCC 的 `x86_64-windows-gnu`，或宿主三元组；[21](21-the-target-triple.md)） |
| `MCPP_TARGET_OS` *(0.0.100+)* | `mcpp::target_os()` | 目标的 OS 段（`linux`/`macos`/`windows`）——不必再手撕 `MCPP_TARGET` |
| `MCPP_TARGET_ARCH` *(0.0.100+)* | `mcpp::target_arch()` | 目标的 arch 段（GNU 拼写：`x86_64`、`aarch64`…） |
| `MCPP_TARGET_ENV` *(0.0.100+)* | `mcpp::target_env()` | 目标的 env 段（`gnu`/`musl`/`msvc`）；三元组无 env 段（macOS）时为空串 |
| `MCPP_TARGET_PROVIDER` *(2026.11.9.1+)* | `mcpp::target_provider()` | 选择为目标身份给出的提供者（`openkal`、`musl-gcc`、`msvc` 等；SPEC-016 §4）；宿主自身的构建为空串 |
| `MCPP_KERNEL_ABI_INTERFACES` *(2026.11.10.1+)* | `mcpp::kernel_abi_interfaces()` | 声明 `requires = ["mcpp:kernel-abi=..."]` 或 `observes = ["mcpp:kernel-abi"]`（2026.12.13.1）的包：所解析的 kernel-abi 提供者的 `provides-interfaces`，以 `;` 连接（`openkal.fs;openkal.process;...`）。总是设置；提供者未声明清单，或包既不需求也不观察该层时为空，程序把空读作「未知」，按全部接口绑定 |
| `MCPP_KERNEL_ABI` *(2026.12.13.1+)* | `mcpp::kernel_abi()` | 同上的包：该层所解析到的实现，按提供它的包所写的名字（openkal 的实现为 `openkal`）；其他情况为空，由系统提供该层时也可能为空 |
| `MCPP_KERNEL_ABI_PROVIDER` *(2026.12.13.1+)* | `mcpp::kernel_abi_provider()` | 同上的包：提供该层的包，`<name>@<version>`（`openkal-linux@0.28.0`）；由系统或镜像的加载器提供时为空。这三项属于构建程序的重跑依据：实现变了，恰好需求或观察该层的包的构建程序重新运行 |
| `MCPP_HOST` | `mcpp::host()` | 宿主三元组 |
| `MCPP_PROFILE` | `mcpp::profile()` | 生效 profile 名（`dev`/`release`/…） |
| `MCPP_TARGET_SDK` *(2026.11.14.1+)* | `mcpp::target_sdk()` | 链接以 `-isysroot` 指名的 SDK（macOS 主机上的 Mach-O 链接）；不指名时为空串。提供某个系统库存根的包只在它为空时提供：不为空时链接中已有 SDK 的完整库 |
| `MCPP_TOOLCHAIN_SYSROOT` *(2026.9.5.2+)* | `mcpp::toolchain_sysroot()` | mcpp 传给自己那个编译器的 `--sysroot`，配对系统的 base 也在内（llvm 之下的 MinGW-w64 base，2026.12.20.1 起）；不传时为空串。供运行**第二个**编译器的规则包使用 —— 见上文「驱动第二个编译器」 |
| `MCPP_TOOLCHAIN_BINUTILS_DIR` *(2026.9.5.2+)* | `mcpp::toolchain_binutils_dir()` | mcpp 用 `-B` 指的目录；不指时为空串（musl 与 MinGW 载荷自带汇编器与链接器） |
| `MCPP_CXX_STDLIB` *(2026.9.6.3+)* | `mcpp::cxx_stdlib()` | 解析出的工具链使用的 C++ 标准库 —— `libstdc++`、`libc++`、`msvc-stl`；没有工具链解析时为空串。与 `MCPP_TARGET_LIBC` 不是同一个问题，后者是 C 库 |
| `MCPP_ACCEL` *(2026.9.5.2+)* | `mcpp::accel()` | 本次构建的设备轴，已解析 —— `--accel` / `--no-accel` 优先于 `[build] accel` —— 线上形态 `cuda12.9+{sm_89} ptx>=89`；不要加速器时为空串。规则包从它推导自己的开关（`-gencode`、`--offload-arch`），架构集合因此只在 manifest 写一次。同一个值也喂给 `cfg(accelerator = "…")` 这个 layer 键 |
| `MCPP_LANGUAGE_MODULES` *(2026.9.7.1+)* | -- | 声明它的那个包设了 `[language] modules` 时为 `1`，否则 `0`。**生成**面向消费者声明的规则读它来在模块接口与头文件之间选择，项目因此只需说一次。旧引擎不设这个变量，规则把缺席读作 `0` —— 也就是这个变量存在之前每个消费者的行为 |
| `MCPP_PKG_NAME` *(2026.9.7.1+)* | -- | 这个程序所构建的包的 `[package] name`。规则生成的每个名字都由它推导：消费者导入的模块、访问器所在的命名空间、生成头里的符号。在它存在之前，可用的最接近的答案是 `MCPP_MANIFEST_DIR` 的末段，那是目录名 —— 于是一个叫 `vulkan-saxpy` 的包放在名为 `app` 的目录下会生成 `app.shaders`，而工作区里每一个 `<something>/app/` 都声称拥有同一个模块。旧引擎下缺席，规则把缺席读作「沿用先前的推导」 |
| `MCPP_PKG_NAMESPACE` *(2026.9.7.1+)* | -- | `[package] namespace`。包未声明命名空间时为空。需要产出在索引范围内唯一的名字的规则用这一对而不是单用名字，因为包身份是 `(namespace, name)` |
| `MCPP_PKG_VERSION` *(2026.9.11.1+)* | `mcpp::package_version()` | `[package] version`。每一种安装包格式都要写版本号；在这个变量之前，项目只能把版本号在成员自己的 options 里再写一遍，而那份副本会与 `[package]` 漂移，且没有任何东西能发现 |
| `MCPP_PKG_DESCRIPTION` *(2026.9.11.1+)* | `mcpp::package_description()` | `[package] description`。包未声明时为空 |
| `MCPP_PKG_LICENSE` *(2026.9.11.1+)* | `mcpp::package_license()` | `[package] license` |
| `MCPP_PKG_AUTHORS` *(2026.9.11.1+)* | `mcpp::package_authors()` | `[package] authors`，以 `;` 连接。不用 `,`：一条 author 的惯例写法是 `Name <mail@host>`，名字里可能带逗号，以逗号连接的列表无法再切回原来的条目 |
| `MCPP_PKG_REPO` *(2026.9.11.1+)* | `mcpp::package_repo()` | `[package] repo` |
| `MCPP_TARGET_MIN_PLATFORM_VERSION` *(2026.9.12.3+)* | `mcpp::min_platform_version()` | 项目对这个三元组的下限，用平台自己的措辞：macOS 上是 `[build] macos_deployment_target` 或引擎自带的默认值 `14.0`；iOS 上是 `[build] ios_deployment_target` 原样给出，项目没写就是空；`*-linux-android` 上是 `[target.<triple>] min_api_level`，或已解析 NDK 载荷给出的回落值；其余每一行都是空。取的是有效三元组携带的那个值，并进入重跑键 |
| `MCPP_PACK_FORMAT` *(2026.9.11.1+)* | `mcpp::pack_format()` | 本程序所处的这次 `mcpp pack` 的 `--pkg-format` 取值；任何普通构建下都为空。承载含义的正是这个空值 —— 成员据此为自己的提交加闸，于是 `mcpp build` 拿到的还是它一直以来的那张图 |
| `MCPP_PACK_STAGE_DIR` *(2026.9.11.1+)* | `mcpp::pack_stage_dir()` | `mcpp pack` 已经把闭包暂存到的位置，绝对路径；本次构建不在打包时为空。读它来判断这次要干的活是什么形状，而把 `${mcpp.stage_dir}` 写进 action —— 这样图里的路径与程序读到的路径不可能不一致 |
| `MCPP_PACK_STRIP` *(2026.9.16.1+)* | `mcpp::pack_strip()` | 本程序所处的这次 `mcpp pack` 剥离时为 `1`，`--no-strip` 下为 `0`；任何普通构建下都为空。自己暂存库的成员跟随它，于是一个开关管住包里的每个文件 |
| `MCPP_PACK_DEBUG_SYMBOLS_DIR` *(2026.9.16.1+)* | `mcpp::pack_debug_symbols_dir()` | `--debug-symbols` 放置分离出的 `*.debug` 文件的位置，绝对路径；丢弃调试信息或本次构建不在打包时为空 |
| `MCPP_PACK_COMPRESS` *(2026.11.3.1+)* | `mcpp::pack_compress()` | 命令（`--compress`）或 `[pack] compress` 陈述的压缩，拼写同该选项（`gzip`、`zstd:19`、`none`）；两者都未陈述或本次构建不在打包时为空。包提供的格式自行决定其容器如何处理它：openkal-platform 的 `okb` 在 `gzip` 下压缩存放其映像 |
| `MCPP_DEVICE_SOURCES` *(2026.9.5.2+)* | `mcpp::device_sources()` | 本包有效 `sources` 匹配到的设备类源文件（`.cu`、`.hip`…），相对包根，一行一个；没有时为空串。引擎一个都不编译 —— 由本程序引入的规则包把每一个变成一条 `mcpp::action`。已经过收窄：构建未覆盖的 `{ glob, accel }` 条目贡献为空，因此 `--no-accel` 得到空列表 |
| `MCPP_OUT_DIR` | `mcpp::out_dir()` | mcpp 提供的可写输出目录，按配置（目标、profile、工具链、加速器、该包的 features）与包各一个，位于构建的根之下：`target/.build-mcpp/out/<配置>/<包>`（2026.10.10.1+）。构建之外的脚本从 `resolution.json` 的 `graph.packages[].outDir` 读取它 |
| `MCPP_MANIFEST_DIR` | `mcpp::manifest_dir()` | 包根（= CWD） |
| `MCPP_FEATURE_<NAME>` | `mcpp::has_feature("name")` | 每个活跃 feature 置 `1`（`<NAME>` 消毒规则与 `MCPP_FEATURE_` 编译宏一致） |
| `MCPP_FEATURES` | — | 活跃 feature 逗号列表 |
| `MCPP_DEP_<NAME>_DIR` | `mcpp::dep_dir("name")` | 每个已声明依赖解析后的安装目录（限定名 `namespace.name`、canonical 名，以及无歧义时的去命名空间短名，都可用；`<NAME>` 消毒规则同 `MCPP_FEATURE_`）。依赖包的 build.mcpp **和**根工程的 build.mcpp 都能拿到（根工程的 build.mcpp 在依赖解析之后运行，0.0.100+） |
| `MCPP_DEP_<NAME>_LINKAGE` *(2026.9.15.2+)* | `mcpp::dep_linkage("name")` | 每个依赖在本次构建中的链接形态，`static` 或 `shared`，名字与 `MCPP_DEP_<NAME>_DIR` 相同；没有库形态的依赖为空。该值就是决定链接内容的那次解析，生成的加载入口或 `dllimport` 声明因此与之一致。只有**根工程**的 build.mcpp 能拿到：根工程决定每个依赖的形态，而依赖包的程序运行在发现顺序更靠后的包之前，那些包的程序提供了答案所依赖的事实，所以在那里 `dep_linkage` 总是为空 |
| `MCPP_GRAPH_FILE` *(2026.9.16.1+)* | `mcpp::graph_file()` | 以 JSON 文档表示的解析后依赖图，包按依赖顺序排列，每个包带其清单目录、feature、target 与 `[package.metadata]`（见[读取解析后的依赖图](#读取解析后的依赖图graph_file20269161)）。只有**根工程**的 build.mcpp 能拿到；文档内容进入重跑键 |

这些契约值**无条件**折入重跑键——换 target、换 profile、开关 feature 都会触发重跑，
不需要任何 `rerun-if-env-changed` 声明。

### 测试程序的逻辑：`mcpp::context`（mcpp 2026.11.8.1+）

每个类型化读取函数都经由同一个函数读取：在 `mcpp::context` 之内，取上下文陈述的值，最内层优先；上下文
未陈述的名字取外层上下文的值，再取环境。构建程序或插件逻辑的测试因此在自己的进程中陈述引擎的值，而不改变
进程的环境：

```cpp
mcpp::context engine({{"MCPP_TARGET_OS", "windows"}, {"MCPP_FEATURE_FAST", "1"}});
expect(choose_flags() == "/O2");
```

上下文属于创建它的线程，随其作用域结束。一个上下文最多容纳 64 个值，不复制它所命名的字符串，这些字符串的
生存期长于上下文（字面量即是如此）。

### 两个方向上的文本都是 UTF-8（mcpp 2026.9.26.1+）

mcpp 传给程序的每个路径与值都是 UTF-8，程序打印的每条指令也按 UTF-8 读取。
在 Windows 上，程序链接时带有 `mcpp.exe` 自身携带的应用程序清单，它在
Windows 10 1903 及以后的版本上把程序的 ANSI 代码页设为 UTF-8：程序的环境、参数
以及它打印的窄字符串在那里都是 UTF-8，程序内无需任何转换。在 Linux 上，文件名是
字节，列出目录的程序打印的就是它找到的那些字节。

文本不是 UTF-8 的指令行会被拒绝，无论程序声明了哪个协议，拒绝信息会点名该指令的
键。它的值会以指向另一个文件的字节进入 `build.ninja`，所以它的任何部分都不会被
施加。不是指令的行不会被检查。

### `PATH` —— 项目声明的那个环境（mcpp 2026.8.25.1+）

声明了 `[xlings].subos` 的项目，其构建程序运行时，该环境的 `bin` 在 `PATH` 的
最前面：

```
PATH=<the declared environment's bin>:<the PATH mcpp itself was started with>
```

于是构建程序里的裸名命令，在每一台构建它的机器上都解析到项目点名的那个环境
里面。

**只对声明了的项目生效。** 没有 `[xlings].subos` 的项目拿到的是 mcpp 启动时
的 `PATH`，逐字节不变。把一个共享目录放到每个项目前面，会让「构建看见什么」取
决于这台机器上还装过什么——同一台机器上的两个项目彼此一致，而同一个项目在两台
机器上不一致。

前置而非替换的理由：构建程序理应会调 `git`、`python3` 或 shell，这些都不在
SubOS 里。前置让被声明的环境成为默认答案；宿主仍在其后可达。

**`command -v` 回答的是这台机器，不是这次构建。** 在此之前，构建程序拿
`PATH` 去问一个被声明过的工具，可能问到无关的那个——实测于
`qemu-system-riscv64`：答案是一个执行时报「is not installed in this subos」的
shim，而可用的那份就在项目自己的环境里，根本不在 `PATH` 上。

这个选择就是[第 8 章](91-toolchain-internals.md)已经描述的那一个——决定项目链接
哪个 C 库的同一条声明，多交付给了一个消费者。被声明的环境是什么、什么时候需要
它，见[第 17 章](23-the-project-environment.md)；`examples/07-project-subos/` 是
一个可运行的工程。

### 继承的 `PATH` *(mcpp 2026.12.9.1+)*

构建程序继承的 `PATH` 后缀——mcpp 自身启动时的 `PATH`，包括 `MCPP_TOOL_ENV`
里 `PATH` 行上的同一后缀——程序可以读到，它不是 home 输出目录身份的一部分。
这段后缀的两个值，在程序的输出除此之外相同的时候，共用一个目录。程序点名这个
变量之后，该值成为身份的一部分，每个值有自己的目录：

```
mcpp:rerun-if-env-changed=PATH
```

第一次点名的运行留在未点名契约的目录里。同一值的下一次运行使用计入该名字的
目录。

契约自身的变量是例外。除 `PATH` 与 `MCPP_TOOL_ENV` 外，契约的每个变量
（`MCPP_TARGET`、`MCPP_KERNEL_ABI*` 等）以 mcpp 给出的值到达程序，该值已经是重跑键
与目录身份的一部分。用 `rerun-if-env-changed` 点名它们既不改变二者，名字也不被
记录：调用者自己环境里该变量的值不会进入身份。

## 写一个规则包

一条规则 ——「对这些 `.proto` 跑 protoc」「对这些源码跑 clang-tidy」—— 属于一个包，
而不该被复制到每个消费者的 `build.mcpp` 里。机制是
消费方 `[build-dependencies]` 中的库（*构建程序的库*）；本节讲的是它里面应该长什么样。

下面这些从第一个规则包 `mcpplibs.grpcgen` 归纳而来，每一条特征都单独判过是必然还是偶然。
它们是指引而非规则，因为其中没有一条能给出引擎可以检查的判据。

**每一个设备源都必须到达某个 action**（2026.9.5.2+ 的契约，自 2026.9.6.5 起强制）。
设备类源是引擎唯一没有编译规则的源：它经 `MCPP_DEVICE_SOURCES` 交给本包的构建程序，
要么作为 action 回来，要么根本不会被编译。若有源没有回来，mcpp 拒绝这次构建并点名文件：

    error: `opkit`: device sources that no action compiles:
             src/backends/cuda/saxpy.cu
             src/backends/vulkan/saxpy.comp

判据是 action 的**输入**，而不是「构建程序跑过了」：跑了却什么都没认领恰恰是常见情形，
因为一条规则只取它认识的扩展名、把其余留给别人。这同时也是 action 本就需要满足的条件
—— 编译某个文件却不把它声明为输入的 action，在那个文件变化时不会重跑 —— 所以满足这条
判据的规则也就是能正确增量的规则。它取代的读数是链接期的 undefined reference：那条消息
点的是符号而从不是那个文件；而 `kind = "lib"` 的目标连这条都没有，因为静态库不做解析。

**一条规则只取它认领的扩展名。** `mcpp::device_sources()` 是本包设备源的**全集**，
同一个构建程序里的每条规则读到的是同一个值。带两个后端的工程会把一个 `.cu` 和一个
`.comp` 放进这一份清单，于是把全集拿走的规则会把编译器不接受的文件递给它。规则按扩展名
挑选，并在本次构建没有命名它所服务的后端时安静返回 —— 带多条规则的构建程序会把它们
全部调用一遍。

**没有任何东西提供的 import 会被点名拒绝。** 一个构建程序可以 import 的是：`std`、
`std.compat`、引擎接口 `mcpp`，以及其包所用库的公开模块。此外的名字在编译器被调用之前
就被拒绝，并给出能让它可导入的条目：

    error: build.mcpp imports 'mcpp.rules.spirv', and no build dependency provides it.
           ...
             [build-dependencies]
             <namespace>.<name> = { version = "..." }      # or `host-module = true` beside `tools`
           declared without its library: mcpp.plugins (in [build-dependencies])

**模块名由规则的源码声明，`mcpp.*` 是保留前缀。** 模块以其接口单元声明的名字导入，
而不是以包名导入，所以 `export module mcpp.rules.spirv;` 就是消费者 import 的那个名字。
官方插件集中在一个包里，`mcpp:plugins`（仓库 `mcpp-community/mcpp-plugins`）：规则包命名为
`mcpp.rules.<x>`，构建期工具命名为 `mcpp.tools.<x>`，每个成员由该包的一个 feature 选择
（*特性之后的多个模块*）。`mcpp.build.*` 是引擎自己的模块族，
不用于插件。引擎判定不了谁是官方，所以检查以包的**命名空间**为键，两者不一致时告警 ——

    warning: build rule 'mcpplibs.plugins' declares the module
    'mcpp.rules.spirv'; the 'mcpp.' prefix is reserved for rules maintained by
    the mcpp project.

什么都不会坏；只是这个名字声称了一个该包并不具有的来源。项目之外的规则自选前缀。

**工具不是规则，而可分发物两者都不是。** 三类活计，成员的前缀说明它回答三个问题中的
哪一个：

| 前缀 | 回答的问题 | 编译编译单元 | 在构建程序里执行 |
|---|---|---|---|
| `rules-*` | 这个编译单元如何被编译 | 是 | 否 |
| `tools-*` | 构建程序自己需要做什么 | 否 | 是 |
| `dist-*` *(2026.9.11.1+)* | 链接之后出来的是什么，以及用户以什么形态安装它 | 否 | 否 |

规则说明一个编译单元如何被 mcpp 并不驱动的编译器编译：它提交一条
action，由引擎调度。工具说明的是构建程序需要、而没有任何编译器执行的事，并在构建程序
运行时当场做掉。`mcpp.tools.embed`（feature `tools-embed`，mcpp 2026.9.5.4+）是第一个：
它把数据文件写成程序编译进去的头文件（字节数组或 32 位字数组），内容未变时不重写文件，
因此无条件调用它不会带来任何重编。

`examples/09-heterogeneous/cuda` 与 `examples/09-heterogeneous/vulkan` 像任何工程一样从 `mcpp:plugins`
消费 `mcpp.rules.cuda` 与 `mcpp.rules.spirv`。

**分层不得有断崖，且上层必须是下层的组合。** `generate_all(opt)` **就是**
`submit(plan_all(opt))`，`.grpc = true` **就是** `.plugins = {cpp()}`。超过两个旋钮之后，
无法继续下降的消费者会手写六十行绕开规则，而那六十行随后就与规则悄悄漂移。

**提供一对 plan/submit。** 最底层必须把计划好的边交回去，让消费者改完再提交。这是让上一段
成立的机制，不是命名偏好。

**不要复制引擎已经拥有的真相。** mcpp 把每条 action 的完整 argv 写进 `build.ninja`，
用 `ninja -t commands` 就能取回。第二个真相源只会漂移。规则拥有的是另一半 ——
哪些旋钮产生了这条命令 —— 它属于每条边的 `description`。

**失败与提示走不同的通道。** mcpp 只在构建程序非零退出时打印抓到的输出，所以失败写 stderr
并返回非零。而必须在**成功**构建上被看见的消息要走
[`mcpp::warning`](#warning--成功了而且仍然被听见20268212)；成功时的 stderr 被丢弃，
也就是说选错通道恰好在需要它的那些构建上一言不发。

**一个 `(名字, 版本)` 只对应一份载荷。** mcpp 用这个二元组标识已安装的包，所以一个重新
打包却保持版本字符串不变的规则不会触发重装，消费者会继续跑旧规则且没有任何诊断。用哪套
编号由作者决定 —— 与被包装的工具同版本发布是正当的（两者从同一个 tag 出去时，这个号
告诉消费者的是真话），但载荷变了版本号就必须变。

**通过消费者来测它。** 规则只被 `build.mcpp` 消费，所以编译它什么都证明不了。它的测试是一个
依赖它的示例工程：构建，并对产物做断言。

## 依赖包的 build.mcpp(mcpp 0.0.95+)

带 `build.mcpp` 的依赖包也会被编译并运行（Cargo `build.rs` 模型——构建一个包
即信任其构建程序），时机在其 feature 解析之后、源扫描之前。作用域照 Cargo:
`cxxflag`/`cflag`/`cfg` 指令只染色**该包自身的 TU**；`link-lib`/`link-search`
到达终链。其产物（二进制、缓存）放在**消费方工程**的
`target/.build-mcpp/deps/<pkg>@<ver>/` 下，`MCPP_OUT_DIR` 在该工程的
`target/.build-mcpp/out/<配置>/<pkg>`——registry 包根跨工程共享（且可能只读），
绝不写入；相对 `generated=` 路径按 `MCPP_OUT_DIR` 解析，而非包根。

### 既独立构建又被当依赖的库：发绝对路径

上面这两条规则——根工程按工程根、依赖按 `MCPP_OUT_DIR`——意味着**相对**
`generated=` 不可能两种角色都对。而一个库正好两种角色都有：自己的 CI 独立构建它，
别人从 registry 当依赖用它。

写进 `MCPP_OUT_DIR` 再发裸文件名，在依赖角色下能用，在根工程下则失败：

```
error: build.mcpp declared generated source 'foo.cppm' but it does not exist after the run
```

正确做法是写进 `MCPP_OUT_DIR`（包根可能只读），并发**绝对**路径：

```cpp
const auto out = std::filesystem::path(mcpp::out_dir()) / "foo.cppm";
// ... write it ...
mcpp::generated(out.string().c_str());
```

`mcpp::out_dir()` 恒为绝对路径，因此两种角色下都正确，不需要判断自己处在哪一种。

生成**模块接口**是可以的：`.cppm` 走与其他源文件相同的扫描，所以一个生成出来的、
声明 `export module …` 的文件可以被该包自己的 TU import。

## 增量：观测的输入与声明的输入（避免无谓重跑）

mcpp **不会**每次构建都重跑 `build.mcpp`。它会缓存程序产出的指令，只有当它依赖的东西
变化时才重跑。它的输入分两类。

**程序编译时读到的文件由观测得出**（2026.11.21.1+）。编译 `build.mcpp` 时读到的文件——它包含的
头文件、它嵌入的文件——取自这次编译的依赖记录（GNU depfile；cl.exe 的 `/sourceDependencies`），
与主构建的取法相同。store 中的文件（工具链、索引包）与 `[build-dependencies]` 包中的文件已由该包的
身份覆盖，不记录。记录的文件改变后，程序重新编译并重新运行，快速路径上与删除 `target/.build-mcpp`
之后同样如此。文件先按大小与修改时间比较，二者之一改变时再按内容比较。记录以编译器为准：包含路径中
新出现的同名头文件，以及系统包含目录之下的改变（`gcc@system` 读 `/usr/include`）不被观测，与主构建相同。

**程序运行时读到的东西由声明给出**：

- `build.mcpp` 源码本身与工具链无须声明即为输入，
- 任何用 `rerun-if-changed` 声明的文件，
- 任何用 `rerun-if-env-changed` 声明的环境变量，
- （或某个 `generated` 产物 / `source=` 选中的文件丢失了），
- （或该缓存是由一个对某条指令解释不同的 mcpp 写下的——条目带一个格式 **epoch**,
  遇到不认识的 epoch 就重跑一次，而不是把值按错误的含义重放）。

因此必须**声明程序运行时读到的东西**：如果程序打开 `config.h` 或读取 `USE_FAST` 变量，就分别 emit
`mcpp:rerun-if-changed=config.h` / `mcpp:rerun-if-env-changed=USE_FAST`。没有一种宿主能可移植地观测
进程打开的文件，所以这仍是一份契约：程序的输入/输出是明确的，增量构建保持正确。声明的文件与观测的
文件按同一规则比较。

运行过或失败的程序各有一行，在程序结束时写出（2026.9.30.1+）：编译或运行过时是
`build.mcpp <包名>  ran <耗时>`（`--verbose` 下为 `compiled <耗时> · ran <耗时>`），失败时是
`failed`。结果被复用的程序没有做事，只在 `--verbose` 下有一行 `build.mcpp <包名>  cached`。
程序运行期间，状态行显示 `Running`、已完成与已安排的程序数，并给出正在运行的程序、它的状态
（`compiling` 或 `running`）及计时。

**工作空间的构建程序同时编译，依次运行**（2026.10.1.1+）。成员的程序在它所依赖的成员的程序
之后运行，因为它要读那些程序的指令；这个顺序保持不变：指令按该顺序应用，因此计划，也就是
`build.ninja`，与逐个编译程序的构建所写出的完全相同。编译之间没有这样的顺序，所以每个结果已
过期的程序同时编译，数量以作业数为上限（`--jobs`、`MCPP_JOBS`、`[build] jobs`）。程序报告的
`compiled` 耗时包含准备它所 import 的模块的时间，不再留给 `plan` 计入。一次编译的输出整体
打印；若多个程序编译失败，报告的是按运行顺序排在最前的那个，而不论哪次编译先结束。

## 依赖产出的 host 工具（mcpp 2026.8.5.1+）

一个包能构建出消费者在**构建期**需要的二进制 —— `protoc`、`grpc_cpp_plugin`、
`flatc`、`moc`、转译器。在依赖上声明：

```toml
[dependencies]
protobuf = { version = "35.1",   tools = ["protoc"] }
grpc     = { version = "1.83.0", tools = ["grpc_cpp_plugin"] }
```

每个名字必须是该包的一个 `kind = "bin"` target。mcpp 会**为构建机器**构建它，
并把绝对路径以 `MCPP_DEP_<PKG>_BIN_<TOOL>` 交给 `build.mcpp` —— 用
`mcpp::dep_bin("protobuf", "protoc")` 读取（见 [30 — build.mcpp](30-build-mcpp.md)）。

四条值得知道的性质：

- **永远是 host 二进制。** 即使 `mcpp build --target <triple>`，工具依然为**本机**
  构建 —— 代码生成器必须在这里跑。它是一次独立的、面向 host 的子构建：工具包
  自己的 `[toolchain]`、自己的依赖解析生效，不需要与当前构建一致。安全的原因是
  可执行文件与工程代码**零 ABI 接触**。
- **单一版本轴。** 工具的版本**就是**依赖的版本，所以「protoc 与其运行时不匹配」
  这种情况**不可表达**。（把工具单独打包正是会出这个问题，而且它在**运行期**才咬人，
  不是编译期。）
- **默认关闭。** 没人要就什么都不构建，成本由消费者付。包用 `[features]` +
  `required_features` 给昂贵的部分加门（protobuf 的 `protoc` 需要 libprotoc 的
  ~157 个额外 TU，只用运行时的人绝不该编译它）。
- **全局缓存**，按 包的源码 × host 工具链 × feature × 自身依赖闭包 键控 —— 每台机器
  构建一次，而不是每个工程一次。

**这个键里有源码，以每种来源能给出的形式。** 已发布的版本不可变，所以对来自索引的
工具，版本本身就标识了源码。`git` 工具按解析出的 commit 键控。`path` 工具没有随源码
移动的版本，所以按树内容的摘要键控，与依赖缓存是同一个身份（[04 §2.10](04-mcpp-toml.md)）：
每个普通文件的相对路径与内容，不计 `target/`、`.git/`、`.mcpp/`、compile database 与带
自己 `mcpp.toml` 的子目录 *（2026.11.19.1 起；此前是每个文件的路径、大小与修改时间）*。
于是改动工具的 emitter 在下一次构建到达消费者，改回去也到达，而内容没有变化的树仍是
store 命中、不重建，检出或复制改变了全部修改时间之后也是。在
[`examples/12-a-new-device-language`](../../examples/12-a-new-device-language/)
上实测；此前这个键只有版本，改动 emitter 之后 `mcpp run` 打印的是上一次的答案，直到
版本被抬高。条目记录使用它的每一棵树，与 `path` 依赖的条目相同（[09](09-commands-by-scenario.md)）：一棵被编辑的
树写入或命中新摘要的条目时，从先前摘要下的条目中撤下自己，记录为空的条目被删除 *（2026.11.27.1 起；此前同一棵树在先前
摘要下的条目不论谁在使用都被删除）*。`mcpp cache clean` 清空 store，路径是
`<mcpp cache dir>/tool/<index>/<name>@<version>[+<source>]/`。store 在每种 `--cache` 模式下都是共享的：`local` 与
`off` 作用于工具的构建所编译的依赖，不改变工具存放的位置。

**条目还陈述工具的构建读了什么（2026.12.29.2+）。** `path` 工具的摘要在构建之前取得，它不等于构建所读的
内容：它包含工具的任何单元都没有包含的头文件，而不包含头文件目录之外的链接之后的头文件。条目列出各次编译读取的
文件及其内容，这些内容不变时条目有效。

- 其中一个文件改变时工具重建，不论它位于何处、经何种方式到达。没有读取它的单元由单元缓存放置。
- 修改其他任何 C 或 C++ 源文件、头文件，条目继续使用。工具的路径不变，因此运行它的 action 不会重跑。
- 包的源码树中增加、删除或重命名文件，以及修改其他种类的文件，工具重建。

工具的构建运行构建程序、action 或资源脚本时，没有记录说明该步骤读了什么，条目只为构建它时的摘要有效。
先前版本的 mcpp 写入的条目重建一次（mcpp#1174）。

**条目包含工具与它加载的共享对象（2026.11.27.1+）。** 工具的链接读取了它自己的构建产出的共享库——它的图中以
`shared` 链接的包——时，它从自己所在的目录加载该库，RPATH 以 `$ORIGIN` 指名这个目录。条目包含可执行文件与每个这样的
库及其别名，由同一个发布步骤写入，并在条目的 `shared-objects` 中列出；缺少其中之一的条目无效，重新构建。此前 store
只发布可执行文件，这样的工具从 store 启动时失败（mcpp#535）。

**工具构建写出的路径长度有界（2026.9.15.2+）。** 子构建在
`<mcpp cache dir>/tool/.build/<hash>/` 中进行，这个目录由工具与消费工程命名，不嵌套在
条目之内，二进制发布后即被删除。名字不含 `path` 工具源码的内容（2026.12.29.2+），所以以编译所在目录为键的
单元缓存能服务于被编辑的工具的下一次构建。构建程序从自身包之外选入的源文件（例如用
`mcpp::source` 选入依赖根下的文件）编译到
`obj/<包>/__pkg/<所属包>/<在该包内的路径>`；没有任何包包含它时，编译到
`obj/<包>/__ext/<其目录的哈希>/`。因此地址不随两个包之间的距离增长。在 Windows 上，
引擎自己的构建步骤（`dyndep`、`stage`、BMI 相关的边、`coff-def` 与检查戳）以
extended-length 路径打开文件。在这些改动之前，一个工具的扫描产物在 Windows runner
上达到 271 个字符而无法读取（#641）。

action 自己的跟踪与 store 的键是两回事。把工具列进 action 输入的规则，会在那个文件的
字节变化时重跑 —— 实测直接覆盖 store 里的二进制，产物随之改变。

### `[tools.overrides]` —— 使用已有的二进制

```toml
[tools.overrides]
"compat.protobuf:protoc" = "/usr/bin/protoc"
```

或者不改 manifest（CI、发行版打包）：

```bash
MCPP_TOOL_PROTOBUF_PROTOC=/usr/bin/protoc mcpp build
```

命中 override 会**完全跳过构建**。每个同类系统都提供这条逃生舱（vcpkg 的
`VCPKG_HOST_TRIPLET`、CMake 的 `LLVM_NATIVE_TOOL_DIR`、Qt 的 `QT_HOST_PATH`），
理由一样：一个在本机构建不出来的工具**不能是死路**。它**刻意不进** cache key ——
逃生舱不是可复现输入。

### 构建程序的库：`[build-dependencies]`（mcpp 2026.10.11.1+）

仅供构建使用的库向构建程序的子构建供给层和需求，不选择最终产物的 ABI；经传递依赖到达时同样如此（2026.11.5.1+）。同一包也被普通依赖引用时，仍保留其目标实例。

一条规则（例如"对这些 `.proto` 文件运行 protoc"）只写一次，作为普通的 mcpp 库包发布；
构建程序需要的任何库（TOML 解析器、格式化库）也是如此。构建程序使用其包在
`[build-dependencies]` 中写出的库：

```toml
[build-dependencies]
tomlplusplus = "3.4.0"
protobufgen  = { version = "0.1.0" }
```

```cpp
// build.mcpp
import std;
import mcpp;
import tomlplusplus;
import protobufgen;
int main() {
    auto cfg = toml::parse_file("codegen.toml");
    return protobufgen::generate({cfg["schema"].value_or("schema")}) ? 0 : 1;
}
```

条目在没有列出 `tools` 或 `artifacts` 时请求库，因此不写 `host-module = true`；该键在它们之外再请求库，
`host-module = false` 不要库（05 —— 依赖与解析）。依赖以 `reexport = true` 转交的库，
以同样的方式使用。

#### 构建程序图

构建程序是构建程序配置中的一个程序。它的主文件是 `build.mcpp`，它的依赖是上面的库。
一次构建中宿主工具链与 C++ 标准相同的构建程序，是同一个工作空间的成员，写到

    <workspace>/target/.build-mcpp/host/<group>/

并像任何工作空间一样由 mcpp 规划与构建：每个库按完整的包编译——它的包含目录、宏定义、
特性、自己的依赖与实现单元都参与——`build.mcpp` 由同一个计划编译，因此 BMI 与导入它的
程序在标准、方言与编译器上的一致由构造保证。多个程序使用的库只为它们编译一次，标准不同的
程序在另一张图中。每个构建程序解析自己的 `[build-dependencies]`（05 —— 依赖，*每个构建程序解析
自己的构建依赖*）；取得同一个包的不同版本的程序在不同的图中，即以这些版本命名的
`<group>-<摘要>`（mcpp 2026.11.19.1+），不涉及这些包的程序留在 `<group>`。构建的程序之间相互比较：
`mcpp test` 下开发依赖的程序不使它们移到另一张图。
在该目录中执行 `mcpp build` 即可复现构建程序的编译。编译出的程序另放一份在其包的
运行记录旁，即 `target/.build-mcpp/build.mcpp.bin`（Windows 上为 `build.mcpp.exe`），供以自选的环境手动运行。

程序在其**身份**变化时编译：引擎版本、宿主工具链、标准、程序文本，以及其图中的每个包——
名字、版本、来源、构建程序实例的特性，以及可以原地变化的源码树（`path` 包或工作空间成员）
的内容。因此，库所包含的头文件被修改时，程序会重新编译并重新运行。所有程序的身份都未变时，
不规划这张图。程序的运行按身份与它声明的输入缓存（*增量：声明的输入*）。

编译产物的存放位置遵循依赖缓存的规则（[04 §2.10](04-mcpp-toml.md)）：

| 包 | 存放位置 | 依据 |
|---|---|---|
| 引擎接口 `mcpp` 及其别名 `mcpp.core` | 全局缓存：`$MCPP_HOME/build-cache/v1/pkg/_engine/mcpp-build-module@<mcpp 版本>/<key>/` | 文本属于引擎，每个版本写一次到 `$MCPP_HOME/engine/<版本>/modules/` |
| 源码位于不可变存储中的索引包 | 全局缓存：`…/pkg/<index>/<package>@<version>/<key>/` | 名字与版本确定其内容 |
| `path` 或 `git` 包、工作空间成员 | `<workspace>/target/` 下的构建程序图 | 源码可以在名字与版本不变的情况下变化 |

`mcpp why build-programs` 列出每张图、其中的程序、每个程序使用的库、编译所依据的身份与其
二进制；`--verbose` 写出每个程序的身份是否未变。`mcpp emit build-database` 向编辑器描述
这张图（SPEC-005：集合 `<package>:build`、`<package>:host` 与 `mcpp:core`）。

#### 模块名

**模块名是库的源码所声明的名字**（mcpp 2026.8.29.1+）。`export module acme.rules.protobuf;`
以 `acme.rules.protobuf` 导入，与包名无关。构建程序导入其所用库的公开模块（SPEC-008）：
接口根及其转出的模块，以及已启用特性加入的单元；导入其他导出模块时给出与目标构建相同的警告（W3）。

**一个程序的两个库不得声明同一个模块名。** `import` 按模块寻址，两者对编译器不可区分。
mcpp 在编译之前拒绝，写出两个包与两个接口文件的路径。

**`mcpp.` 前缀保留给 mcpp 项目维护的模块**（SPEC-007 R9.6）。命名空间不是 `mcpp`
的包使用该前缀时给出警告，写出两者，构建继续。

构建程序导入没有库提供的模块、仅作为另一个库的依赖到达的库的模块，或未启用特性之后的模块时，
在任何编译之前按名字拒绝。

#### 构建插件

导入引擎接口（`mcpp.core` 或 `mcpp`）的单元是**构建插件单元**，不需要另行声明。
引擎接口只存在于构建程序配置中，因此：

- 插件可以在 **`[dependencies]`** 中依赖其他插件与普通库：构建程序使用该插件时，
  这些依赖同样是构建程序实例；
- 库中含有插件单元的包作为构建的根（`mcpp build`、`mcpp test`、被选中的成员）时，
  以构建程序配置、为本机规划。它的单元测试是 `tests/` 下可以导入 `mcpp` 的普通测试；
  指向他处的 `--target` 被拒绝；
- 目标中出现插件单元（工程经 `[dependencies]` 到达插件）时，在规划期拒绝，写出依赖链
  与应当移入的段；
- `mcpp pack` 拒绝插件：插件以源码分发，由构建程序用自己的工具链编译。

#### 特性之后的多个模块

一个包可以提供多条规则，每条位于一个特性之后（mcpp 2026.9.5.3+）。特性加入的单元是该
特性的公开模块（SPEC-008 I2），`rule_module` 写出该特性合成程序所导入的模块，它必须由
该特性的某个单元声明。同时写出 `device_extensions` 的特性编译这些源文件，工程含有它们时，程序调用模块的
`compile()`；不写的特性没有要等待的源文件，工程请求该特性时，程序在每次构建中调用模块的 `apply()`
（2026.12.29.1+；此前被拒绝）。一个集合的特性：

```toml
# 集合的清单
[build]
sources = ["src/plugins.cppm"]                   # export module mcpp.plugins;

[features]
rules-cuda  = { sources = ["rules/cuda.cppm"], rule_module = "mcpp.rules.cuda" }
rules-spirv = { sources = ["rules/spirv.cppm"], rule_module = "mcpp.rules.spirv" }
```

```toml
# 消费方
[build-dependencies]
mcpp.plugins = { version = "0.3.0", features = ["rules-spirv"] }
```

模块集合即特性集合：特性未启用的单元不编译，导入它时按特性名拒绝。`mcpp:plugins` 是
mcpp 项目维护的集合（仓库 `mcpp-community/mcpp-plugins`）。

#### 为兼容保留的读法

mcpp 2026.10.11.1 之前的两种写法保留其含义并被弃用（51 —— 支持的版本）：

| 写法 | 读作 | 移除版本 |
|---|---|---|
| `[dependencies] x = { host-module = true }`，或请求 `rule_module` 特性的 `[dependencies]` 条目 | `[build-dependencies]` 中的同一条目（`host-module-in-dependencies`） | mcpp 2028.1 |
| 插件的库导入其自身 `[build-dependencies]` 中以 `host-module = true` 写出的包 | 该条目同时作为插件的 `[dependencies]`（`plugin-imports-from-build-dependencies`） | mcpp 2028.1 |

每次使用在清单可编辑处给出警告，`mcpp why compat` 列出所有使用。

### `reexport = true` —— 由库替用户拉起整条工具链（2026.8.6.2+）

上面这些都由**使用工具的人**声明。当知识本来属于库时，这个位置就错了：gRPC
的代码生成需要 protobuf 的 `protoc`，而 gRPC 包的任何使用者都不应该知道这件事。

`reexport = true` 把一条边上的构建期提供物 —— 它的 `tools`、它的
`host-module`、以及该依赖的目录 —— 交给**本包自己的消费者**：

```toml
# inside the grpc package's manifest
[feature-deps.codegen]
"compat.protobuf" = { version = "35.1",   tools = ["protoc"],            reexport = true }
grpc-plugin       = { version = "1.83.0", tools = ["grpc_cpp_plugin"],   reexport = true }
grpcgen           = { version = "1.83.0", host-module = true,            reexport = true }
```

于是使用者只写一行，再 import 那个规则：

```toml
[dependencies]
grpc = { version = "1.83.0", features = ["codegen"] }
```

```cpp
// build.mcpp
import mcpp;
import grpcgen;
int main() { return grpcgen::generate_all() ? 0 : 1; }
```

- **默认关闭，并且刻意不复用边上的 `visibility`。** `visibility` 本身默认就是
  `"public"`，复用该可见性意味着任意深度的依赖都能静默地向构建程序的工具
  命名空间里塞东西。「把某样东西交给消费者」是一条供应链主张，必须写下来。
- **一次声明只走一跳。** 被再导出的提供物到达声明它的那个包的消费者；要继续
  往上走，下一个包必须自己也写 `reexport`。每个包只决定**它**交出什么。
- **feature 可以往一条已经声明过的依赖上追加请求。** gRPC 无条件依赖 protobuf,
  而它的 `codegen` feature 往同一条边加 `tools = ["protoc"], reexport = true`。
  `tools` 与 `features` 取并集，`host-module` 与 `reexport` 取或；`version` /
  `path` / `git` 不合并 —— feature 仍然无法静默覆盖无条件条目的身份。
- **传播的是可见性，不是执行。** `dep_bin()` 只返回路径，跑不跑仍由消费者的
  `build.mcpp` 决定；谁构建了这个工具、tool store 怎么做键，都不改变。
- **特性的工具到达链接该包库的每个构建程序**（2026.11.19.1+）。插件的库在链接它的那个包的构建
  程序中运行，经框架到达的使用者也在内；`[features.<f>] tools = ["<bin>"]` 激活时，这些构建程序都
  能取得该工具，插件因此携带自己的程序。此前路径只到达写出插件那条边的包，隔一个包 `dep_bin`
  回答 `""`。
- **无人声明的工具被报告**（2026.11.19.1+，协议 20）。没有任何边、也没有任何激活的特性声明的工具，
  `dep_bin` 回答 `""`，引擎给出警告（`build-program/undeclared-tool`），写出包、工具与声明它的那一行。
- **裸名由阶梯决定，而不是靠运气。** 一旦两个库都能再导出，它们可能同时提供
  尾名 `protobuf`。全限定的 `MCPP_DEP_<NS>_<NAME>_BIN_<TOOL>` 总是发布；裸名
  依次绑定到 `mcpplibs.<x>`、`compat.<x>`、无命名空间的 `<x>`，最后才是「剩下
  的唯一候选」——存在争用时 mcpp 会说出来，而不是默默选一个。
- **工具的名字与它的目录的名字完全相同。** `dep_dir`、`dep_linkage` 与 `dep_bin`
  使用同一个推导为提供者命名：清单的 `name`、限定名 `namespace.name`，以及已绑定的尾名。
  因此把 `namespace = "spike"` 与 `name = "installer"` 分开写的包，既是
  `dep_bin("installer", ...)`，也是 `dep_bin("spike.installer", ...)`（mcpp 2026.9.16.1+;
  此前它的工具只以 `installer` 发布）。
- **两个依赖共有的名字不属于任何一个包**（2026.10.30.1+；2026.11.21.1+ 按变量判定）。名字以变量发布：
  字母转为大写，其余字符转为 `_`，因此 `foo-bar`、`foo_bar` 与 `foo.bar` 是同一个变量。两个依赖共同回答的
  变量不属于其中任何一个：`MCPP_DEP_AMBIGUOUS_<NAME>` 列出各自只指向其中一个的拼写（对于清单都写 `rules`
  的 `openmui.rules` 与 `gongfu.rules`，即两个限定名），`dep_dir`、`dep_linkage`、`dep_bin` 与 `xpkg_dir`
  以这个名字询问时结束程序，并写出这些拼写。没有任何拼写在变量保留的字符上不同时（`foo-bar` 与 `foo_bar`），
  列表为空，消息说明需要改名其中一个包。2026.11.21.1 之前回答了的变量（回答两者中的第一个）在 2028.1 之前
  照旧回答，属于弃用的读法 `ambiguous-contract-name`：程序询问它的每次构建都警告，`mcpp why compat` 列出它，
  `--strict` 拒绝它（docs/51）。没有程序询问的名字，构建不警告。不经类型化接口、直接读取变量的程序得到相同
  的值，没有警告；自 2028.1 起第一个回答不再发布。

#### 旧版 mcpp 读到用了这些键的 manifest

不认识的依赖键会被**记为降级**并忽略（mcpp 2026.8.6.2+），因此一份为更新的
mcpp 写的包仍然能加载，这个读取器认识的部分照常生效。在那之前它是**整份加载
失败**且报错误导，这正是「已发布的包永远无法采用新键」的原因——与索引下限确立
的是同一条性质：**数据不得决定程序是否可用**。

因此，一个**依赖** `reexport` 才有那套人机工程的包，仍然需要足够新的客户端；
变化在于该包的其余部分在旧客户端上不再一起失效。

#### 按平台裁剪提供物

一个包可能只在部分平台声明 `bin` 目标。既然现在是**库**决定请求什么，无条件的
请求就会把「不支持的平台」变成用户改不掉的硬错。用条件段裁剪：

```toml
[target.'cfg(not(windows))'.feature-deps.codegen]
"compat.protobuf" = { version = "35.1", tools = ["protoc"], reexport = true }
```

`[target.<sel>.feature-deps.<feature>]`（2026.8.6.2+）与 `[target.<sel>]` 下的
其余依赖表（`dependencies` / `dev-dependencies` / `build-dependencies`）遵循同
一套谓词规则，针对**解析后的 target** 求值。**feature 本身在所有平台都注册**
—— 只有它拉进来的东西是条件性的 —— 因此在没有任何谓词匹配的平台上请求它，不是
「未知 feature」错误。



## 当前边界

- **在主机上运行——交叉构建下也是**(mcpp 0.0.95+)。`mcpp build --target <triple>`
  下，程序用宿主解析的工具链编译、在宿主运行，并看到 `MCPP_TARGET` = 交叉三元组。
  纯声明式的目标门控仍首选 `[target.'cfg(...)']` 表——参见
  [04 - mcpp.toml 工程文件指南](04-mcpp-toml.md)。
- **当前工作目录是工程根目录**，因此相对路径（`src/generated.cpp`）会落在预期位置。
- `build.mcpp` 非零退出会中止构建并打印其输出。
- **运行有时间上限**(mcpp 2026.8.5.1+)：构建程序默认有 **600 秒**，超时后 mcpp
  杀掉它并让构建失败，错误里会点名是哪个包。可按包配置：

  ```toml
  [build]
  build_program_timeout = 1800   # seconds; 0 = no limit
  ```

  优先级（与 `macos_deployment_target` 同构）：

  ```
  MCPP_BUILD_PROGRAM_TIMEOUT=<seconds>   this invocation only
    > [build] build_program_timeout      the manifest of the package that OWNS the build.mcpp
    > 600                                built-in default
  ```

  值取自**拥有该构建程序的包**的 manifest，因为只有它的作者知道生成器要跑多久。
  当一个**依赖**的构建程序超时时，错误会点名要改的那份 `mcpp.toml` —— 改自己的
  那份不会有任何效果。

  不写这个键与写 `0` 不是一回事：不写=用默认上限，`0`=完全不设上限。

  **这个上限从 mcpp 2026.8.11.1 起在所有平台生效**。此前它只在 POSIX 上生效：
  Windows 的启动器会退回到无界路径，所以这个键——以及 `mcpp test --timeout`、
  `--build-timeout`——在那里都是静默的空操作。现在 Windows 把子进程放进 Job 对象，
  到期时关闭它，于是被杀掉的是**整棵进程树**而不只是直接子进程（否则一个还攥着
  捕获管道的孙进程会让杀掉之后的读取一直挂住）。

  **编译**这一步刻意**不设**上限——与 `mcpp test` 同一条不对称纪律：
  编译跑得久通常是正当的（首次构建 `std` 模块就是分钟级），杀掉它只会产生莫名其妙的
  失败；而构建**程序**跑得久通常是卡住了，不设上限就会让整个构建挂死且毫无诊断。

  > **为什么不做「超时时询问用户」**([#410](https://github.com/mcpp-community/mcpp/issues/410)):
  > 构建程序的 stdout 已经被 dup2 进一根承载 `mcpp:` 指令协议的管道，没有交互通道；
  > 多数构建发生在没有人看的地方（CI、流水线、ninja 的子进程），而一个卡在提示上的
  > 构建比一个失败的构建更难诊断；并且构建结果不应该取决于一次击键。
  > 可配置的上限 + 一条点名要改哪个文件的报错，回答的是同一个需求。
