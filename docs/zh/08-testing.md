# 08 —— 测试

**读者：** 任何拥有「必须持续可用」的代码的人。

**本章回答的那一个问题：** 测试怎么写、怎么跑，mcpp 把什么算作一个测试，以及
在本机跑不了的东西如何测试。

**不在这里：** runner 如何抵达一台设备 —— 那是
[41 —— 抵达一台设备](41-devices.md)；机器可读流的 schema 是
[50 —— 机器可读输出](50-machine-output.md)。本章只说明哪个旗标产生它，到此为止。

在此之前：[05 —— 依赖与解析](05-dependencies.md) 覆盖 `[dev-dependencies]`，
那是测试用来取到产物取不到的包的手段。在此之后：
[09 —— 按场景选命令](09-commands-by-scenario.md) 是其余一切的查阅入口。

## 测试的定义

每一个 `tests/**/*.cpp` 都是一个测试：mcpp 把每个文件编译成它自己的程序并运行。
测试通过的判据是该程序以 0 退出。

```
myproject/
  mcpp.toml
  src/…
  tests/
    test_parse.cpp        one program
    unit/test_span.cpp    another
```

没有框架，也不需要注册。测试可以使用一个框架 —— `[dev-dependencies]` 是取到框架的
途径 —— 但 mcpp 持有的契约只是退出码，这也是为什么为其他框架写的测试不需要适配层。

`mcpp new` 生成 `tests/test_smoke.cpp`（一个不定义 `main` 的 [mtest](https://github.com/mcpp-community/mtest)
用例文件）与 dev-dependency `mcpplibs.mtest`（2026.11.8.1+）；`mcpp new <name> --template lib`
以同样方式生成一个库及其测试（[01](01-getting-started.md)）。

### 测试的位置

`tests/**/*.cpp` 是一个键的默认值：

```toml
[test]
discover = ["checks/**/*.cpp", "!checks/fixtures/**"]
```

`discover` 接受与 `[build] sources` 同一套词汇的 glob：某个 glob 匹配到的每个文件
都是一个测试程序，以 `!` 开头的 glob 把它匹配到的文件从集合中剔除，无论这些文件是
被哪个 glob 找到的。一个测试的名字，是它相对于第一个匹配它的 glob 所在固定目录的
路径，去掉扩展名 —— 因此默认配置下 `tests/unit/test_span.cpp` 的名字是
`unit/test_span`。`discover = []` 不发现任何测试。两个名字相同的文件会被拒绝，并
点出这两者。包根之下含有 `mcpp.toml` 的目录是另一个包，任何 glob 都不会发现其中的
文件（2026.11.14.1+）：需要构建之外输入的套件（`tests/cts/mcpp.toml`）以及测试数据
目录下的夹具工程，按包构建和测试。

`[test] programs = "directory"`（2026.11.8.1+）使 glob 固定目录之下同一目录的文件成为
一个程序，以目录命名（`tests/unit/*.cpp` 为程序 `unit`）：每个文件是它的一个翻译单元，
它的用例是这些文件的全部用例；有文件定义 `main` 时以该文件为起点，否则按不定义 `main`
的文件的规则开始。同一目录中两个定义 `main` 的文件会被拒绝并点出两者；直接位于固定
目录中的文件仍各自是一个程序。测试的名字是其程序的路径，因此一个名字是另一个名字的目录
（`unit` 与 `unit/own`）时被拒绝并点出两者（2026.11.9.1+）。多文件的程序只链接一次，而每文件一个程序时每个文件链接
一次，后者正是由许多小文件组成的套件在构建上花费的时间。该设置留下直接位于固定目录中的文件时，`mcpp test` 给出一条
note，说明有多少文件仍各自是一个程序；它不形成任何组时，该说明是一次降级，`--strict` 拒绝（2026.11.13.1+）。

测试程序的可执行文件与本包的可执行目标是同一个文件时，测试计划以 `[test-output-collision]` 拒绝
（2026.12.4.1+）：否则后运行的命令决定这个文件是什么。消息写出两个程序、共同的路径、测试的文件或目录与
一个改名的例子（`tests/app.cpp` 改为 `tests/app_test.cpp`），以及目标的表。名字按输出目录所在文件系统的
方式比较，在不区分大小写的文件系统上 `App` 与 `app` 相撞；测试名字之间按同一方式比较。`mcpp build`
不受影响，它写出的程序保持原样。

`[test] programs = "package"`（2026.11.13.1+）使包所发现的全部文件成为一个程序，以第一个 glob 的固定目录命名（`tests`）。
其中定义 `main` 的文件至多一个，两个则被拒绝并点出两者。该程序仍按文件各起一个进程运行，以文件在固定目录之下的路径命名（`tests/unit/b.cpp` 为 `tests/unit/b`），隔离与并行
与每文件一个程序相同，整个套件只链接一次。三个值是测试程序的粒度：`"file"`（默认）、`"directory"` 与 `"package"`。

使用测试协议的程序**按其用例所在文件各起一个进程**运行（2026.11.9.1+）：mcpp 先列出多文件程序的用例，
每个文件的那次运行只选取自己的用例（P4），像一个程序一样在各工作线程间调度，名为
`<程序>/<文件>`——兼得每文件一个程序的隔离与并行，而只链接一次。`[test] split = "case"`
使每个用例一个进程，`"none"` 只运行一次，`"auto"`（2026.11.13.1+）先按文件划分，再把运行存储测得
长于其份额（本次运行测得的工作量除以工作线程数与分片数）的文件按其列出的用例划分为测得用时大致相等的
若干组，名为 `<程序>/<文件> (i/k)`。程序的选择支持排除与按声明选择（SPEC-017 P4.3，mtest 0.9.0）时，
长于份额的列出用例按存储测得的其声明的用例划分（列表不给出这些用例；2026.11.15.1+），名为
`<程序>/<文件> [<用例>] (i/k)`：前几组只在用例仍被声明时选中所分得的用例，最后一组选中该用例并排除前几组
的用例，没有测量的用例因而只在其中运行一次。同一用例声明的用例可能共享第一个用例填充的状态（缓存、工具链），
每一组都要重新付出：一个用例先被划分一次以取得测量，此后仅当其最长一组的用时不超过整体运行的五分之四时
继续划分（每一组记录其划分的用例，`divides`）。测得用时超过其所陈述时限（`timeout`）四分之三的用例总是划分，因为整体运行可能不在时限内结束（2026.12.24.1+）。`--split <mode>` 为一次调用给出该值。模式按运行所用的名字指名程序或其一部分：`mcpp test unit/test_home`（或 `home`）
运行该文件的那一部分。

占用整台机器的用例（P7.1，资源 `machine`）运行时旁边没有其他测试（2026.11.13.1+）。mcpp
在运行的工作线程上列出每个使用测试协议、且被划分或不经运行器运行的程序；经运行器运行的单文件
程序不被列出，仍整体运行。在被划分的程序中，一个文件所列出的占用 `machine` 的用例（声明该资源的
套件，`E2E bmi_machine{"bmi-machine", resource{"machine"}, [] { ... }}`，或基准）单独成为一部分，
该文件另有其他用例时名为 `<程序>/<文件> (machine)`；不被划分的程序（`split = "none"`、单文件
程序）整体运行，其用例之一占用 `machine` 时单独运行。占用 `machine` 的部分排在其他全部测试之后
单独运行，运行记录在该部分的资源中写明 `machine`。写在套件内部某个用例上的资源不在列出之列，
因此不跨进程占用任何东西。

**一次运行的顺序**（2026.11.13.1+）。运行之前，mcpp 读取运行存储（`[test] store`，见下文）：每个测试
最近一次测得的用时，按其所选用例或整个程序计算。没有测量的测试取其最近目录中已测测试的平均值
（`e2e/run/x`：先 `e2e/run/`，再 `e2e/`），其各级目录都没有已测测试时取已测测试中最长者；没有测量的用例
取同一程序中已测用例的平均值，都没有时取其程序估计的等分。因此由另一种选择的运行留下的存储，把它
从未见过的测试按数量分散到各分片。各测试按用时从长到短开始，
最长的工作不会最后才开始。`--shard I/N` 运行 N 个分片中的第 I 个：每个测试按用时从长到短分配给测得
工作量最少的分片，本命令运行属于自己的那些；分配只读取存储与本次运行的列表，因此 N 台机器上的 N 个
命令在存储相同时恰好把每个测试运行一次。分片不读取属于本组（`GITHUB_RUN_ID`，或无）分片的运行，
因此在同一存储上先后启动的同一次运行的各分片，读到的与其中第一个读到的相同。每个程序整体运行时，分片只构建自己的
程序（2026.12.29.1+）：分配在构建之前，由程序的名字与存储作出。运行须由程序得知其测试时，分配在全部所选程序构建之后作出：
被划分的多文件程序（`[test] split`）、对用例的选择、工作区，或一次运行多个目标。`-v` 说明是哪一种。测试使用的运行夹具由
另一分片的程序提供时，给出说明，该分片也构建其余程序。`--failed` 运行存储中
最近一次运行失败的部分：失败的程序，以及在每个失败都指明其用例时仅这些用例；在用例之外失败的程序
整体运行。它不与模式、`--case`、`--cases` 或 `--no-run` 同用；最近一次运行没有失败时什么也不运行，
退出码为 0。

测试程序只保留它用到的部分（2026.11.9.1+）：各单元以每函数、每数据对象一个节编译，
测试以 `--gc-sections` 链接（Mach-O 为 `-dead_strip`），测某一模块的测试不再带上整个包
的全部函数（mcpp 自身的单元测试：每个由 32 MB 降至 14 MB）。静态构造是回收的根。
`[test] link = "objects"` 保留每个目标文件的全部内容。

一次运行以 mtest 存储的形式保存（2026.11.9.1+）：`target/mtest/` 中有 `runs/<id>/run.json`，
`programs.ndjson` 每个进程一行（状态、用时、开始时刻、工作线程与所选用例，程序报告时还有 `usage`，以及程序在用例之外（如套件的主体中）写出的步骤、用到的项与度量，2026.11.21.1+），`cases.ndjson`
每个用例一行（其 kind、tags、相对运行开始的开始时刻、带期望值与实际值的失败、指标与界限，2026.11.10.1+），
`index.ndjson` 列出各次运行。`Bench` 用例的测量因此留在存储中，`mtest analyze trend` 把它们与其界限一起按
`mcpp test` 保存的各次运行展示。`mtest store import --from target/mtest` 把它们取入 mtest 的存储，
`[project] store` 为 `target/mtest` 的 `mtest.toml` 则就地读取；`mtest report`、`analyze` 与 `graph` 随之像读取
mtest 自身的运行一样读取它们（Markdown 报告、最慢的用例、关键路径与调度）。在 CI 中 `commit` 与 `group` 取
`GITHUB_SHA` 与 `GITHUB_RUN_ID`。`[test] store = "<dir>"` 另指一个目录，相对项目；`"none"` 不保存。

**运行记录的内容**（2026.11.21.1+，[SPEC-017](../specs/test.md) B4、P5.6、P12.4）。运行的 `run.json` 及其在 `index.ndjson`
中的一行写出机器的类别（`machine`：处理器的型号）、`processors` 与 `memory`、运行陈述的监测程度（`MTEST_MONITOR`，
环境未陈述时为 `basic`：每个用例的处理器时间）与陈述了的抖动。用例的一行另有其处理器时间（`cpu_ms`）、步骤（端到端
用例运行的每条命令及其用时与状态）、它用到的产品面的项（`exercised`）与它所受的时限（`limit_ms`）。`builds.ndjson`
保存运行中的构建：每条运行的边一行，带包、用时、编译器的处理器时间与最大驻留集，以及是否由单元缓存放置
（`served`）或为缓存提供的包复制（`staged`）；缓存提供的每个包一行。调度的估计优先取同类机器的运行。

**机器的一份预算**（2026.11.21.1+，SPEC-017 O11）。`mcpp test` 建立每个作业一个槽位文件的目录，并告知其程序
（`MTEST_BUDGET`，以及工作者持有的槽位 `MTEST_BUDGET_HELD`）；测试经由 mcpp 启动的编译器在启动前持有其中一个槽位，
因此构建工程的测试占用本次运行的作业数，而不另加自己的。运行在另一个运行器的预算之内时使用那一份。

**用例的时限是其作用域陈述的时限**（2026.11.21.1+）。以 `--case` 选出的用例在其列出用例陈述的 `timeout` 之内运行，
而不是运行的缺省时限。

由自身多个源文件编译而成的测试套件也可以是一个包：一个工作区成员，它的
`[build] sources` 承载整套套件，其唯一的测试程序驱动套件，用
`mcpp test -p <member>` 选中。

### 目标的测试，以及测试构建打开的 feature（2026.11.16.1+）

包的测试程序是测试构建的输入，所以目标像选择源文件一样选择它们：

```toml
[target.'cfg(os = "emscripten")'.test]
discover = ["!tests/native/**"]      # 不为 Web 构建

[target.'cfg(os = "emscripten")'.dev-dependencies]
# ……它们导入的包写在 `[target.'cfg(not(os = "emscripten"))'.dev-dependencies]`
```

谓词与目标相符的 `[target.'<sel>'.test]` 表，其 glob 追加到 `[test] discover`；`!` 开头的 glob 从整个集合中
移除它匹配的文件，正向的 glob 只在它选中的目标上增加测试（`discover = ["tests/*.cpp"]` 配合
`[target.'cfg(not(os = "emscripten"))'.test] discover = ["tests/native/*.cpp"]`）。目标是 `--target`，否则是包的
`[build] target`，否则是本机。在某个目标上被排除的测试不是该目标的测试：`mcpp test --list --target <triple>`
给出这个集合。处处都能构建、只在部分机器上成立的用例属于测试协议（带原因的跳过），不属于这张表。

### 测试的运行文件（2026.11.17.1+）

`[test] files` 列出测试程序在其工作目录中找到的文件，条目语法与 `[runtime] deploy` 相同：一个路径，或
`{ from, to, name }`，`to` 与 `name` 相对于该目录。`[target.'<sel>'.test] files` 为它选中的目标追加文件。它不是测试的源文件，
源文件由 `discover` 给出：

```toml
[test]
files = ["tests/data/**", { from = "tests/t.bat", name = "TEST.BAT" }]

[target.'cfg(os = "uefi")'.test]
files = ["tests/uefi/**"]
```

此时每个测试程序在构建树中的 `run/test-<名字>/` 中运行，启动前文件被复制进去；`split` 分出的进程共用它。通过的程序的目录
被删除，失败的程序的目录被保留并在报告中写出（`Kept the working directory of ...`）。程序有自己文件系统的 runner（虚拟机、
固件）把文件放到程序旁，与运行时文件相同。没有 `[test] files` 的包，测试仍在 `mcpp test` 启动处运行。

测试是其包的消费者，`[test] features` 就是这个消费者的请求：

```toml
[features]
ktx2 = { sources = ["src/ktx2/*.cppm"] }

[test]
features = ["ktx2"]
```

测试规划在默认 feature 与 `--features` 之外打开它们，见于 `mcpp test`、`mcpp test -p <member>` 与
`mcpp test --workspace`。在工作空间中，它们在该成员自己的边上请求，声明了同名 feature 的另一个成员不被请求。
`mcpp build`、测试运行的程序（`MCPP_BIN_<NAME>`）以及包的其它消费者保持默认 feature。以这种方式，或经 dev 依赖条目
（向本清单同时依赖的包要求 feature，或不要其默认 feature）向包要求 feature 的测试规划，以不同于 `mcpp build` 的配置构建该包。
它在自己的构建目录中构建，因此每种配置只编译一次，互不覆盖对方的模块接口；不要求任何 feature 的测试规划与构建共用目录
（2026.11.17.1 起；此前二者共用一个目录、互相重新编译，mcpp#945）。

### 测试程序的起点

提供 `main` 的测试框架把它声明为入口目标（`kind = "entry"`，docs/04 §2.2），包为
全部测试指名一次：

```toml
[dev-dependencies]
fw = "0.1"

[test]
main = { from = "fw/main" }
```

每个测试文件随之成为其程序的普通翻译单元，不定义 `main`。本包自身的名字选择本包的入口，
框架借此以测试文件定义的回调测试它自己的入口。在独立目标上，`[test] start` 陈述每个测试
镜像的入口符号。

入口可以以 `test-main = true` 提供自己（2026.11.8.1+）：未陈述 `[test] main` 的包中，不定义 `main`
的测试文件以它为起点，定义了 `main` 的文件保留自己的。mtest 的入口与其 GoogleTest 适配的入口都提供
自己，测试只需写 dev-dependency。选择以文件为单位：包提供模块的入口，在文件导入其中某个模块时属于该测试，
一个也未导入时被搁置；因此同一个包中，mtest 用例的文件以 mtest 的入口为起点，GoogleTest 用例的文件以
GoogleTest 的为起点。依赖中定义 `main` 的源文件（`gtest_main.cc`）照旧作为测试的起点，
与该依赖写在哪张表中无关（2026.12.29.1+；此前，框架经 `[dependencies]` 到达时，自带 `main` 的测试无法链接）。同一测试仍有两个
起点时，构建被拒绝并指出它们，由 `[test] main` 选择。

## 运行测试

```bash
mcpp test                 # build and run every test
mcpp test parse           # only those whose name matches
mcpp test parse lex       # those whose name matches either
mcpp test '!slow/'        # every test but those whose name contains `slow/`
mcpp test --list          # what would run, without building or running it
mcpp test -- --verbose    # everything after `--` goes to each test binary
```

模式按名字选中测试，读法有三种（2026.12.29.1+）：

| 模式 | 选中 |
|---|---|
| 是一个测试程序的名字（`io`） | 该程序及其各部分，不含其他 |
| 含 `*` 或 `?`（`'io/*'`） | 整个名字与之匹配的程序与部分，与 `--case` 的读法相同 |
| 两者都不是（`slow/`） | 名字包含它的程序与部分 |

因此一个程序与名字包含它的另一个程序可以分别指名：`mcpp test io` 运行 `io` 而不运行 `asio`，`'*io*'`
选中两者。2026.12.29.1 之前每个模式都按第三种读法。以 `!` 开头的模式排除其余部分所选中的，与
`[test] discover` 里以 `!` 开头的 glob 排除文件相同（自 2026.12.20.1 起）：与其他模式同用时缩小
它们选中的范围（`mcpp test unit/ '!slow/'`），单独使用时选中其余的全部。只构建选中的程序，其余程序的
文件不编译（`mcpp test --no-run '!luban/'`）。什么也不剩的选择与不匹配任何测试的模式一样被拒绝：
`no tests match '<patterns>'`，退出码 2。

测试的构建轴与 `mcpp build` 相同，因此测试跑在它要检查的那个配置上，而不是默认
配置上：

| 旗标 | 选中的集合 |
|---|---|
| `--profile <name>` | `dev`（默认）、`release`、`dist`，或 manifest 声明的某个 `[profile.*]` |
| `--features <list>` | 本次测试构建的 feature 集合 |
| `--target <triple>` | 宿主以外的目标 |
| `--accel <spec>` / `--no-accel` | 本次构建面向的设备后端 |
| `--cap <list>` | 钉住某个能力的 provider |
| `--toolchain <spec>` | 本次调用使用的工具链，例如 `llvm@23.1.3` |

`--timeout <secs>` 杀掉仍在运行的测试（默认 300；`0` 关闭），`--build-timeout <secs>`
限制编译耗时。挂起的测试以它自己的名字被报为失败，而不是报成一个停止的任务。声明了自身时长的用例或套件
（mtest `timeout{...}`，随用例列出）把其进程的时限提高到其各用例声明之和（若更长；2026.11.13.1+）：长测试
声明自己的时长，其余测试的时限不变。

报告是命令的结果，写到标准输出：每个测试的结论、失败测试的输出、`test result` 行，
以及 `--workspace` 时的 `workspace result` 行。构建的各步骤（`Compiling`、`Running`）
属于叙述，写到标准错误，因此 `mcpp test > report.txt` 收集报告，
`mcpp test 2>&1 | tee test.log` 两者都收集
（见 [09 —— 按场景选命令](09-commands-by-scenario.md#输出流)）。

`test result` 一行以运行的时间结束，按 `Finished` 分解构建的方式分解（2026.11.13.1+）：

```
test result ok. 7 passed; 0 failed; finished in 7.77s (plan 2.10s · programs 1.73s · build 1.60s · run 2.34s)
```

`programs` 是测试按名字找到的包程序的构建，不少于 5 ms 时列出；`build` 是测试自己的图；`run` 是测试的运行。`plan` 是其余
部分：清单、解析、工具链与扫描。各段之和为总时长。

### 未改动的工程（2026.11.10.1+）

测试的图是 `test.ninja`，与构建的 `build.ninja` 位于同一构建目录；两者共享目标文件和 ninja 的记录，
因此 `mcpp test` 之后的 `mcpp build` 重放它自己的图，两张图都编译的目标文件只编译一次。完整的一次运行记录它为
包的每个测试所做的计划（`test-plan.json`）。此后，若工程未改动（清单、锁、`src/` 与 `tests/` 下的源文件、路径依赖、
工具链）且测试仍是记录中的那些，运行直接按记录执行所选测试，不再规划；任何改动都走完整路径。构建目录只在构建测试期间
被占用，在第一个测试运行前释放，因此构建或同一配置的另一次测试可以与正在运行的测试并行进行。

### 变更影响的测试

`mcpp test --since <commit>` 与 `--changed <path>`（2026.11.8.1+）只构建并运行一次变更
影响的测试，在构建之前由计划读出：

- 测试受其构建所用文件的变更影响：它自己的文件、它导入的模块单元及这些单元再导入的
  单元，以及链接中不属于任何模块的单元；
- 清单、锁文件、构建程序或计划中没有的源文件的变更影响所有测试；
- 头文件（2026.11.21.1+）影响由构建目录上次构建时读取它的单元构建的测试（ninja 的依赖日志与扫描的依赖文件所记录），
  这样的单元不属于测试自身时还影响运行本包程序的测试；工程的某个单元尚无此记录时（构建目录从未构建过它），
  头文件影响所有测试；
- 运行本包程序的测试（其构建所用的某个文件写出 `MCPP_BIN_`）受本包中任何不属于测试自身的源文件的
  变更影响（2026.11.13.1+）：端到端测试运行它所测的程序，却不由该程序的任何源文件构建；
- 其他文件只影响自己的文件中写出该文件的测试（测试数据），不影响其他测试。

`--since` 从 git 读取变更：自该提交以来提交的、工作区中修改的、新增且未被忽略的路径。
`Affected N of M tests` 给出选择结果及每个变更路径的判定；`--message-format json` 下
`affected` 记录列出每个测试及其原因。这一选择只缩小模式或 `-p` 指定的范围，不增加测试。

**测试按名字找到包的程序**（2026.10.27.1+）。`mcpp test` 先按 `mcpp build` 的方式构建包的程序，并给每个测试
`MCPP_BIN_<NAME>`：程序 `<name>` 的路径，名字转为大写，字母与数字之外的字符写作 `_`（`my-tool` 为
`MCPP_BIN_MY_TOOL`）。运行被测程序的测试从这里读取它。选中多个成员时，一个配置组的程序一起规划，与
`mcpp build --workspace` 相同，因此它们共用的包以一种配置构建（2026.11.16.1+）。

`--no-programs`（2026.11.13.1+）不构建它们：程序只为得到名字而规划，每个测试从环境的 `MCPP_BIN_<NAME>`
取得各程序，用于在别处构建的程序（一个 CI 作业测试另一个作业构建的二进制）。环境未指定的程序在任何测试运行前
被拒绝，测试因而不会从 `PATH` 取到同名的另一个程序。环境中每个名字只指定一个程序，因此该选项只测试一个目标。

**平台包在它的目标上测试**（2026.10.27.1+）。在带 `[platform]` 段的包中执行 `mcpp test` 而不给 `--target` 时，
以该包本身为平台，为平台的每个 `targets` 构建测试。其 runner 能在本机运行的目标被运行；其余已构建、报告为未运行
（[35](35-platforms.md)）。

### 在工作空间中

```bash
mcpp test -p core -p http              # the tests of two members
mcpp test --workspace --exclude legacy # every member's but legacy's
```

`-p` 可以重复，`--exclude` 把成员从 `--workspace` 或虚拟根的全体选择中去掉；两者都按
[07 —— 工作空间](07-workspace.md#53--p---package-选项)所述解析。对多个成员的测试把它们放在
一起规划、只构建一次：同一配置的成员是一张构建图，因此它们共用的包只编译一次，它的构建
程序只运行一次。然后每个成员的测试按 `[workspace] members` 的顺序运行，各自使用该成员
自己的运行时目录。命令在某个成员失败后继续，无论失败的是测试、它的包的构建还是它的规划，
逐成员汇报，只要有一个失败就以非零退出。发现按成员隔离，因此两个成员可以各有一个
`tests/main.cpp`。

测试一个成员的同时可以修改并构建另一个成员：两个命令只在一方编译或链接时互相等待，运行中的测试不持有任何东西
（[07 —— 同时的两个命令](07-workspace.md#55-同时的两个命令与一个配置的目录随时间的变化)）。

### 测试构建的体积

每个测试程序携带它所链接的闭包及其调试信息。`mcpp clean --report` 按配置给出目标文件、拆分出的调试信息、BMI 与产物的字节数。
程序多的测试集按效果从大到小由以下几项保持小：

1. **全量运行用一个 profile。** 调试信息是测试程序的大部分字节。CI 与全量运行的 profile 少写调试信息并剥离符号，日常开发保留
   `dev`：

   ```toml
   [profile.ci]
   opt   = 0
   debug = "lines"   # 回溯与 sanitizer 报告中的文件与行号（2026.11.13.1+）
   strip = true
   ```

   `mcpp test --profile ci` 在它自己的目录中构建。
2. **更少的程序。** `[test] programs = "directory"` 把一个目录的文件链接一次，`"package"` 把整个包的文件链接一次（见
   [测试的位置](#测试的位置)）。链接次数由文件数降为目录数或一次。
3. **成员以共享库链接。** 工作区 profile 中的 `dependency_linkage = "shared"` 使测试所到达的每个成员以共享库链接，闭包在磁盘上
   只有一份，而不是每个程序一份。它是可选的 profile，不是默认：Windows 上成员的符号只经导出到达 DLL 的导入方。
4. **模块实现单元。** 函数体写在 `module X;` 而不是 `export module X;` 中时不改变 X 的 BMI，它改动时导入 X 的单元不重新编译。
5. **成员分层。** 逻辑放在不依赖 UI 与渲染的成员中，多数测试只链接逻辑层。
6. **没有配置使用的目录**由 `mcpp clean --stale` 删除，构建之后由 `[build] keep_days` 所限的清扫删除。配置的改变新开一个
   目录时，警告给出旁边那个目录的大小（2026.11.13.1+）。

## 取到产物取不到的包的测试

```toml
[dev-dependencies]
counters = { path = "../counters" }
```

`[dev-dependencies]` 的条目只为测试构建解析，别处一律不用：它不在产物里，包的消费者
也永远看不到它。这就是「测试的依赖」与「包自己的依赖」之间的区别，也是测试框架不会
成为一个库所发布内容之一部分的原因。

dev 依赖只到达测试单元，不到达包的其他部分（2026.11.8.1+）。它的包含目录与接口定义只给
`tests/` 下的文件；包自己的源文件在 `mcpp test` 下以 `mcpp build` 给出的命令编译，因此被
测试的代码就是发布的代码，在测试不向包要求 feature 时，`mcpp build` 与 `mcpp test` 共用一个构建目录和一份编译数据库。
只有 dev 依赖到达的内核接口（`mcpplibs.mtest` 经 `mcpplibs.os` 到达 openkal 的接口）只给
dev 依赖与测试单元：它们看到 `__OPENKAL__` 与 openkal 的头文件，包自己的源文件看不到。
dev 依赖提供的 C 库或 C++ 运行时是测试所链接的每个目标文件的属性，仍属于整个配置。

[`examples/11-features`](../../examples/11-features/) 声明了一个这样的依赖并使用它。

## 在本机跑不了的目标上测试

面向交叉目标或裸机板子的测试被编译到那个目标，并经由一个 **runner** 执行 ——
runner 是板级支持包提供的一串 argv，mcpp 把测试二进制附加在其后交给它执行。

```bash
mcpp test --target thumbv7em-none-eabihf     # built for the board, run through its runner
mcpp test --no-runner                        # ignore the runner and execute directly
mcpp test --target aarch64-macos --no-run    # build the tests for the target and stop
```

测试本身没有任何改变。同样的 `tests/**/*.cpp` 为设备编译，判据仍然是退出码 ——
这正是裸机 runner 被选来产生 semihosting 退出码或 QEMU 退出码的原因。

`--no-runner` 是为「本机能原生执行这些二进制、不该为模拟器付代价」的宿主准备的。

`--runner <name>`（2026.11.7.1+）选择具名运行器代替默认运行器，声明与参数替换
规则与 `mcpp run --runner` 相同。该选项同样适用于 `--print-launch` 与从归档读取的
测试。不存在的运行器名称会被拒绝；`--runner` 与 `--no-runner` 不能同时使用。

对于声明了 `debuggee` 的平台，以下命令构建一个测试，打印调试器要启动的命令，
但不启动测试：

```bash
mcpp test unit/math --runner debuggee --print-launch
```

`--no-run` 做出的是更窄的断言，且必须显式要求。不给它时，一个本机既无法执行、也没有
runner 可达的目标，会让每个测试都停在「未运行」，命令退出 2：mcpp 没有查明这些测试
是否通过，把这种情况报成成功，是本仓记录得最多的一种假读数。但 2 同样是 runner
坏掉时的退出码，于是一个只想要「构建」结果的调用方无法区分这两种情况。在 `--no-run`
下，每个被选中的测试都为目标编译并链接，没有一个被执行，结果也如实写出：

```
test result ok. 0 passed; 0 failed; 2 built, not run
```

编译不过的测试仍然是失败。`--no-run` 与 `--no-runner` 同时给出会被拒绝，而不是在
两者间择一执行：一个说的是「不经声明的 runner 直接执行二进制」，另一个说的是
「不要执行」。

测试程序把它读取的文件带在身边：runner 收到 `MCPP_RUNTIME_FILES`，即它已部署的文件
与它加载的共享库的清单，把程序移动到设备上的 runner 会把这些文件一并复制过去。测试
按相对于自身所在目录的路径定位这类文件。在 Android 的各行上，除非 `cxx_runtime`
另有声明，测试程序静态链接 C++ 运行时，因此设备上不需要 `libc++_shared.so`。

runner 本身、具名 runner，以及一块板子声明了什么，见
[41 —— 抵达一台设备](41-devices.md)。

### 构建一次，各处运行（mcpp 2026.10.30.1+）

ok 映像在每个系统上是同样的字节；在 Linux 上为 `x86_64-windows-gnu` 构建的测试
在 Windows 上运行。`--archive` 把两半分开：

```bash
mcpp test --target openkal --no-run --archive tests.tar.gz   # 构建各腿的测试并写出
mcpp test --archive tests.tar.gz                             # 在检出中运行本机能到达的部分
```

归档含各腿的测试程序与 `mcpp-tests.json`（每个测试的腿、参数、工作目录与所实现的测试协议）。读取
时不构建；测试在检出中经本机的运行器或系统，由 `mcpp test` 自身的运行器运行：用例、按用例所在文件分进程、
工作线程与存储（2026.11.9.1+）。有测试
失败时退出码为 1，一个测试都没运行的归档也是 1。本机到达不了的腿报告为未运行
（[SPEC-015 §4](../specs/target-sets.md)）。归档是 tar，压缩方式由文件名决定：`.tar.gz`（或
`.tgz`）、`.tar.zst`、`.tar.xz` 或 `.tar`；其他名称在构建前即被拒绝。

归档在测试旁携带包的程序，其运行像构建那样给每个测试 `MCPP_BIN_<NAME>`。以 `--no-programs` 写出的归档
不携带它们，清单列出其变量（`named_programs`，schema 2，只读 schema 1 的 mcpp 拒绝它）；在本机运行的腿
从自身的环境取得各程序，环境未指定者被拒绝（2026.11.13.1+）。归档的运行不构建任何东西，不接受 `--no-programs`。

```bash
mcpp test --no-run --no-programs --archive tests.tar.gz      # 只有测试
MCPP_BIN_MCPP=/path/to/mcpp mcpp test --archive tests.tar.gz # 其程序由运行方指定
```

## 不能彼此并排运行的测试

`mcpp test` 在一个工作池上运行测试程序。一块接了一个探针的板子、一块 GPU、一个串口，
或者一份单座许可证，同一时刻只容一个使用者；两个 worker 同时去争抢它的结果是交错，
而不是干净地失败。

拥有该资源的包对此做出声明，`mcpp test` 随后把这些测试串行化。工程方永远不需要
记得加上 `-j1`。

## 用例：测试协议

一个测试程序可以由若干用例组成。mcpp 不为用例提供框架，而是实现一份由框架实现的协议的运行器一侧：
[mtest 测试协议](https://github.com/mcpp-community/mtest/blob/main/spec/protocol.md) 第 1 版
（mcpp 2026.11.8.1+），与程序所用的框架或语言无关（[SPEC-017](../specs/test.md)）。程序的入口陈述它时，程序实现该协议：

```toml
[targets.main]
kind          = "entry"
main          = "src/main.cpp"
test-protocol = 1
```

程序文件中带有标记 `mtest-protocol=1` 时同样如此，以 mtest 的库构建的程序即带有该标记；只保留可达部分的测试，
其链接所用的目标文件带有该标记也算在内，因此无人引用的标记（0.5.1 之前的 mtest）不会在链接时丢失。
带有标记却没有写出 `program` 事件的程序没有使用协议：与框架的库链接在一起的普通 `main`
文件是一个用例，按退出状态判定，运行与列出时都是如此。
mcpp 随之把协议的变量（`MTEST_PROTOCOL`、`MTEST_MODE`、`MTEST_REPORT`、`MTEST_TMPDIR`，
以及适用时的 `MTEST_SELECT`、`MTEST_SEED`）交给程序，读取程序写出的报告，并给出每个用例的结果：

```bash
mcpp test                       # 报告与记录中给出每个用例的结果
mcpp test --case 'fs/*'         # 每个这类程序中与模式匹配的用例
mcpp test --cases               # 列出每个程序的用例，不运行
mcpp test --seed 42             # 用例中随机性的种子
```

- 程序的退出码仍决定它的结论。报告中有失败用例时，程序即使以零退出也判为失败；开始而未结束的用例判为失败，
  原因是程序的退出码。
- 失败程序的报告列出每个失败的用例及其第一处失败的位置：`case fs/read failed at tests/fs.cpp:12: ...`。
- `--case` 的模式以 `*` 与 `?` 匹配；不含二者的名字匹配它自身及其下的用例（`fs` 匹配 `fs/read`）。
  已列举的用例所声明的用例在运行时报告，可以不被列举（协议 P3.4；mtest 的 `UTest fs{"fs", [] { "read"_test = ...; }}`
  只列举 `fs`）：已列举用例之下的名字选中该用例；之下的模式从项目存储有记录的用例中排除不匹配的，
  上次运行之后新增的用例会运行。
  使用 `--case` 时，没有匹配用例的程序与所有未实现协议的程序不运行。
- 未实现协议的程序是一个用例，以退出码判定，并且收不到任何协议变量，即使 mcpp 自身的环境中有它们。

`--message-format json` 的记录带有协议、用例及其失败（[50](50-machine-output.md)）；`--print-launch`
为启动程序的调试器给出协议。

**运行夹具**（2026.11.21.1+，SPEC-017 O6）。程序可以声明运行夹具——整次运行共享的一个对象：沙箱化的 home、服务器、
索引——其用例在 `uses` 中写出它（mtest 的 `run_fixture` 与 `uses{}`）。`mcpp test` 从程序的列出中读取二者。在所选
用例使用某个夹具的第一个程序启动之前，它以 `MTEST_SERVE` 指明该夹具、以管道为输入启动一个声明它的程序，并至多等待
`--timeout` 读到 `mtest-ready <端点>` 一行；每个使用者以 `MTEST_FIXTURE_<NAME>` 收到端点。最后一个使用者结束后关闭
其输入，同样的时间之后仍未结束则结束它。运行存储的 `fixtures.ndjson` 写出每个夹具的启动、就绪与结束，夹具的准备
因此不计入第一个使用它的用例；`programs.ndjson` 写出每个程序用到的夹具。未就绪的夹具是机器的失败：使用它的程序
不运行，其记录为 `infra`，运行如同有测试未运行一样以 2 结束。运行器之后运行的程序不被列出，不取得夹具。

## 编写测试

```bash
mcpp test --guide            # 框架、它们的指南，以及用例相关的命令
```

框架在其入口上陈述编写测试的指南，`test-guide = "<文件>"`（2026.11.8.1+；协议的 P2.5）：包中的一个
文件，从已安装的包读取，与其版本一致。`mcpp test --guide` 列出本包的每个测试框架及其指南与仓库，以及列出、
选择、解释用例的命令；没有框架时，给出上文的契约与接入 mtest 的写法。框架是声明的数据：guide 从解析后的
图（含 dev-dependencies）读取它们，在任何位置都不规划、不扫描、不构建（2026.11.16.1+）。选中多个成员时（workspace
根或 `--workspace`），列出所有成员的框架。失败的运行以
`how these tests are written: mcpp test --guide (...)` 结尾，`--message-format json` 的记录带有 `guide`。
将要编写测试、或要读懂测试为何失败的人或 agent，从这里开始。

## 报告给程序

```bash
mcpp test --message-format json
```

每个测试一条 NDJSON 记录，供 CI 任务或编辑器使用。schema 及其版本见
[50 —— 机器可读输出](50-machine-output.md)；本章只交代这个旗标存在，以及人类可读
格式是默认值。

```bash
mcpp test unit/math --print-launch -- --gtest_filter=Math.Adds
```

构建该模式指定的一个测试，并打印 `mcpp test` 启动它的方式（`mcpp.launch` 信封，mcpp 2026.10.31.2+），
供调试器启动：其中包括运行器、运行所加的环境与 `--` 之后的参数。

### 在 GitHub Actions 的作业中（2026.11.21.1+）

```yaml
- uses: actions/checkout@v4
- uses: mcpp-community/mcpp/.github/actions/project-test@main
  with:
    args: --workspace        # `mcpp test` 的参数
```

该动作安装输入 `mcpp`，否则为工程的 `xlings.toml` 所写的 mcpp（或 xlings 2026.12.15.1 之前的 `.xlings.json`），再否则为最新的发布，按系统、该版本与工程的清单和锁文件
（`home-key` 取代后两者）恢复 home，运行 `mcpp test`，把运行的存储（`target/mtest`）保留为 artifact，并把运行的结果、最慢的
十个用例与其构建中最慢的十条边写入作业的摘要。拉取请求只读取 home；向缺省分支的推送保存它。

## 当前边界

- 一个测试是一个 `.cpp` 产出一个程序。其中的用例属于程序：mcpp 只对实现测试协议的程序列出并选择用例；
  对其他程序，框架的选择发生在程序内部，经由 `--` 之后的参数传递。
- manifest 加载不了时，`mcpp test --list` 列出的是 `tests/**/*.cpp`，而不是它读不到的
  `[test] discover` 集合。
- `--build-timeout` 只在 POSIX 上有效。
- `--workspace-timeout` 限制 `--workspace` 扇出的运行，并报告哪些成员跑完了；它不把
  超时归因到某一个成员。它在每个成员的测试开始前检查，因此不能打断成员共用的那次构建，
  那次构建由 `--build-timeout` 限制。
</content>
