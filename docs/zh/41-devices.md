# 41 —— 在设备上运行

**读者：** 产物不在构建它的那台机器上运行的所有人——一块板子、一个模拟器，
或者一台远程主机。

**本章回答的那一个问题：** 这样的产物怎样被运行与测试，以及一个包供给
什么，才能让一条命令抵达它。

**不在这里：** 这个目标本身怎么构建，那是 [40 —— 裸机](40-baremetal.md)；
以及 mcpp 认为什么是一个测试，那是 [08 —— 测试](08-testing.md)。

本文规定 mcpp 如何执行一个运行在构建机器之外的产物、包如何提供抵达它的
其它方式，以及工程如何在模拟器与真实硬件之间选择。

相关文档：[40 —— 裸机与 freestanding 目标](40-baremetal.md) 覆盖这一机制
最常应用的那些目标；[30 —— build.mcpp](30-build-mcpp.md) 是包所讲的指令
协议的参考；[50 —— 机器输出](50-machine-output.md) 是调试器客户端或 IDE
使用的接口。

## 一条命令，加具名的例外

无法在构建机器上运行的产物需要有东西站在它前面。那个东西叫 **runner**：
包提供、工具执行的一段 argv，产物被追加或替换 `{}`。

```bash
mcpp run                        # the default runner
mcpp run --runner flash         # a named one
mcpp run --list-runners         # what this project supplies
mcpp why runners                # the same list, beside everything else resolved
mcpp run --features hardware    # the same board, reached the other way
```

`mcpp run` 接受 `--features` 与 `--profile`，与 `mcpp build`、
`mcpp test` 同轴。这正是上面那一行是一条**命令**而不是一次清单改动的
原因：板级包把两种环境表达成 feature，选其中之一与选任何别的 feature
是同一个动作。

`mcpp run` 覆盖了常见情形的全部，真实硬件也不例外。在设备上，「运行一个
程序」意味着写进去、复位、接上它的输出、读回退出状态——这是**一条**
命令（`probe-rs run`、`qemu-system-* -kernel`），不是几条。因此板级包把
它作为**默认** runner，于是开发者从模拟器换到真实板子时，敲的命令不变。

具名 runner 服务剩下的部分：只写不跑、观察一路串口输出、起一个调试
服务端、擦除一个分区、部署但不启动。

**引擎不认识任何 runner 名字。** `flash`、`serve`、`deploy`、`submit`、
`logcat` 对它一样陌生：它只知道包可以提供具名 runner 这件事，然后执行
它找到的 argv。引擎里若有一份固定的名字表，就等于由引擎决定哪些领域可
被表达。

## 包的供给内容

```cpp
mcpp::runner("qemu-system-arm");        // the default: argv token by token
mcpp::runner("-machine"); mcpp::runner("mps2-an385"); …

mcpp::runner("flash", "probe-rs");      // a named runner
mcpp::runner("flash", "download"); …

mcpp::runner_longlived("monitor");      // no natural end
mcpp::run_exclusive();                  // this target's runs cannot overlap
```

`mcpp::runner_spec` 以数据中的表陈述一个 runner，含 `requires` 与 `enabled`（2026.11.16.1+，[30](30-build-mcpp.md)）。

**写程序名，不要写路径。** mcpp 会定位它：先找**图中任何一个包**在
`[xlings.workspace]` 下声明的载荷的 `bin/`（消费工程优先，然后是它的
依赖），再找 `PATH`。板级包正是那个知道哪个模拟器或探针能抵达这台机器
的东西，所以由它自己声明该载荷，**消费者什么都不用声明**。用
`mcpp::xpkg_dir` 拼出绝对路径是多余的，而且会引入一个失败模式——声明
不是安装，查询可能返回空，于是没有配置任何 runner，也没有任何话说明
原因。写程序名则让 mcpp 能报出它究竟搜过哪些目录。不在载荷 `bin/` 下的程序写作 `{pkg:<name>}/<路径>`，
其包列入 runner 的 `requires`，并最先被查找。

## 工程的覆盖项

```toml
[target.thumbv7em-none-eabihf]
runner = ["qemu-system-arm", "-machine", "mps2-an385", "-kernel"]

[target.thumbv7em-none-eabihf.runners]
flash   = ["probe-rs", "download", "--verify", "--chip", "STM32L475VG", "{}"]
monitor = ["probe-rs", "attach", "--chip", "STM32L475VG"]
```

优先级是通常那一个：工程作者写的胜过依赖提供的，而覆盖会被报告，不会
被默默应用。同一个名字只允许一个依赖提供，出现第二个是一个点名两个包的
错误。

runner 也可以是一张表（2026.10.27.1+），陈述产物在哪里运行、运行能否重叠：

```toml
[target.'cfg(platform = "openkal")']
runner = { cmd = ["okrun", "{}"], host = "same-arch", exclusive = false }
```

`host = "same-arch"` 只在产物架构的机器上运行它，其他架构的产物被拒绝并点名 `run_under`；`"any"` 表示
runner 能从任何机器抵达产物。给出执行宿主（`run_under`）时，`same-arch` 的 runner 在执行宿主上运行；runner
是平台的工具时，交给执行宿主的是平台为产物架构准备的 runner，由 mcpp 从平台的载体构建（2026.10.29.1+；
[24](24-openkal-cross.md) 中的 `run_under = ["qemu-aarch64"]`）。目标的平台提供它的缺省 runner（[35](35-platforms.md)）；依赖的构建程序、本机的
`config.toml`、工程与 `MCPP_TARGET_<TRIPLE>_RUNNER` 依次替换它，只写 argv 时保留平台的 `host` 与 `exclusive`。

**按需启用的 runner（2026.11.16.1+）。** 首次使用需取得整机镜像或模拟器、或在构建树与包仓库之外留下状态的 runner，
由其数据陈述 `enabled = false`：虚拟机、Android 模拟器，以及 x86_64 Linux 上 Windows 行的 Wine。`mcpp run` 以状态 2
拒绝它，`mcpp test` 使测试已构建而未运行。消息带有 token `[runner-not-enabled]`、首次使用安装的包与两种启用写法；
启用之前不安装任何包。

```toml
[target.x86_64-windows-gnu]
runner = true                    # mcpp.toml，或本机的 config.toml

[target.'cfg(platform = "platforms")']
runner = true                    # 平台的每一行（2026.11.17.1 起）
```

runner 是什么（`cmd`、`requires`、`host`）由其数据陈述：提供者、平台、构建程序，或替换它的工程与本机；是否使用是运行者的
许可：工程、本机、环境变量或 `--runner`。因此许可不写在平台的引用（`platform = {...}`）中：平台可以来自包索引，内置行可以
没有平台，本机可以只给许可。`runner = true` 与 `runner = false` 即 `{ enabled = true }` 与 `{ enabled = false }`
（2026.11.17.1 起）。

不含 `cmd` 的表调整其下一层的 runner。`cmd`、`requires` 与 `enabled` 是一条陈述：替换 `cmd` 的层陈述另一个 runner，
除非写出否则为启用，因此已写 `runner = ["wine", "{}"]` 的工程行为不变。`MCPP_TARGET_<TRIPLE>_RUNNER_ENABLED=true`
为一次调用启用缺省 runner，`mcpp run --runner <name>` 启用它指名的 runner。具名 runner 取同一种表
（`[target.<sel>.runners] web = { cmd = [...], longlived = true }`），按同一规则合并。

**Android 程序在模拟器中运行（2026.11.16.1+）。** 在 x86_64 Linux 机器上启用后，`x86_64-linux-android` 经 dirun
（>= 0.4.0）与 API 34 系统镜像包的配置运行：模拟器启动一台新设备，程序与其运行时文件经 adb 推送，输出与状态返回。
设备只有一个控制台端口，因此该目标的运行不重叠（`exclusive`）。aarch64 行没有 runner：模拟器包不服务 aarch64 机器。

```bash
MCPP_TARGET_X86_64_LINUX_ANDROID_RUNNER_ENABLED=true mcpp run --target x86_64-linux-android
```

**iOS 模拟器的程序在模拟器中运行（2026.11.23.1+）。** 在 Mac 上启用后，`aarch64-ios-sim` 与 `x86_64-ios-sim` 经
`simctl-run`（`xim:apple-simulator-tools`）运行：它选择一个可用的设备，没有已启动的设备时启动它，在其中启动程序并返回其
状态。模拟器运行本机的架构（`same-arch`）。`aarch64-ios` 没有 runner：程序只有经开发者签名才能在设备上运行。

```toml
[target.aarch64-ios-sim]
runner = true
```

## runner 所指名的程序（2026.11.16.1+）

| | 规则 |
|---|---|
| 查找 | 先 `requires` 的包，再图中各载荷的 `bin/`，最后 `PATH`；不查当前目录 |
| 不在 `bin/` 下的程序 | `{pkg:<name>}/<路径>`，其包列入 `requires` |
| Windows 上无后缀的名字 | 取系统的后缀 `.exe`、`.cmd`、`.bat`，裸名字与带目录的名字相同（`../tools/x` 即 `../tools/x.cmd`）；无后缀的文件在那里不是程序 |
| 执行 | argv，不经 shell |
| 系统经命令解释器启动的脚本 | Windows 上的 `.bat` 与 `.cmd`（系统表的 `command-scripts`）：参数含 `%`、`^`、`&`、`\|`、`<`、`>`、`"` 或换行时在启动前拒绝，因为解释器不论怎样引用都把它们读作语法（CVE-2024-24576 一类） |
| 占位符 | `{}`、`{sysroot}` 与 `{pkg:<name>}`，可位于词中（`{}/index.html`）；其余花括号原样保留；没有 `{}` 时产物附在末尾 |
| 状态 | runner 的状态即运行的状态；长驻 runner 的状态不是结论，`mcpp test` 不使用它 |

## runner 收到的内容

runner 收到一段 argv——它自己的 token，产物路径被追加或替换 `{}`——
以及一个环境变量 `MCPP_RUNTIME_FILES`。`mcpp run` 与 `mcpp test` 启动
的每一个 runner 都会收到这个变量，默认 runner 与具名 runner 一样。
`mcpp run --no-runner` 不启动任何 runner，也不设置它。

`MCPP_RUNTIME_FILES` 指向一个文件，列出产物从自己所在目录读取或加载的
东西：`[runtime] deploy` 与 `deploy_files` 的条目，以及构建链接的共享库。
每个文件一行：

```
data/data.txt<TAB>/abs/project/target/.build/<key>/bin/data/data.txt
libfw.so<TAB>/abs/project/target/.build/<key>/bin/libfw.so
```

第一个字段是相对于产物所在目录的目的路径，分隔符为 `/`；对于在子目录中
发现的测试程序，它以 `../` 开头。第二个字段是该文件在输出树中的绝对
路径。两者以 TAB 分隔。每次启动 runner 时这个文件都存在，没有需要携带
的东西时为空；以 `--pkg-format` 运行的可分发物收到的是空文件，因为可分发物
自带其文件。

就地执行产物的 runner 会忽略这个变量。把产物移走的 runner——移到设备、
容器或远程主机——会把列出的每个文件复制到被移走产物旁边对应的目的
路径。

### runner 包与平台定义的系统（2026.11.9.1+）

runner 是一个程序；构建它的包是 **runner 包**（虚拟机、经 ssh 的远程主机、设备）。工程把该包写为目标的工具之一，
以工具名指定 runner：

```toml
[target.x86_64-freebsd]
runner = ["freebsd-vm", "{}"]

[target.x86_64-freebsd.tools]
freebsd-vm = { git = "https://example.org/freebsd-vm.git", tag = "v1" }
```

该工具为本机构建，以上述 argv 与环境启动：它传送产物及 `MCPP_RUNTIME_FILES` 所列文件，执行 argv，转发程序的输出，
并以程序的退出码退出。行的 `execution` 为本机以外系统的产物，若无 runner 也无执行主机（`run_under`），
即**已构建、未运行**：`mcpp run` 在启动任何进程之前拒绝，并给出声明 runner 的键，`mcpp test` 把其测试报告为未运行。
这条规则对每一行相同，无论内置还是平台定义（2026.11.12.1+；此前内置行的产物会被启动，并报告内核的回答）。本机内核不读取
程序所属的系统，另一系统的系统调用号在本机另有含义，所以启动它什么也观察不到。`--no-runner` 陈述该身份在本机可直接执行，
供经已登记的解释器运行此类程序的宿主使用。同一系统、另一架构的产物照旧启动。

提供者可以陈述其安排的运行器，于是目标无需任何声明即可运行（docs/35）：在 linux-x86_64 上，
`mcpp run --target aarch64-linux-gnu` 在第一次运行时安装用户态模拟器，并以该安排的基座为模拟器的根启动产物。

## 运行一个可分发物

`mcpp run --pkg-format <f>` 打包可分发物 `<f>` 并运行它。不带 `--runner`
时，若图或清单提供了名为 `<f>` 的 runner，就由它抵达，否则由默认
runner 抵达：

```cpp
mcpp::runner("app", "<tool>");          // a package names a runner after its format
```

```bash
mcpp run --pkg-format app                   # through the runner named `app`
mcpp run --pkg-format app --runner other    # a typed --runner still wins
```

目录形式的可分发物（例如应用包）不会被直接执行。没有 runner 能抵达它
时，`mcpp run --pkg-format <f>` 会在启动任何东西之前拒绝，退出状态为
`126`，并点名能抵达它的 runner `<f>` 以及本该声明它的清单表。

## 终止由声明决定，不由推断

| | 含义 |
|---|---|
| default | runs to completion; the exit code is the verdict |
| `runner_longlived(name)` | has no natural end; the operator ends it |
| runner 表中的 `longlived = true` | 同上，以数据陈述（2026.11.16.1+） |
| runner 表中的 `test_env = { NAME = "1" }` | `mcpp test` 为运行器设置、`mcpp run` 不设置的变量；环境已有的变量保持原值（2027.1.2.1+） |
| runner 表中的 `not_run_exit = 77` | runner 说明它什么都没有运行的状态（2027.1.2.1+） |

`openocd -c "program image.elf verify reset exit"` 会终止，
`openocd -c "init"` 不会，两者的拼写直到包所选的那个参数为止都一样。
没有任何 argv 能表达这个区别，引擎也没有一份名字表可供推断——所以由包
陈述。

`mcpp run --runner debug` 启动一个**服务端**，到此为止。连上去的客户端
是用户的调试器或 IDE，它通过机器输出协议获得所需信息。

### 没有东西可供运行的 runner（2027.1.2.1+）

面向硬件的 runner 可能找不到接上的板子，或端口被别的程序占用。它的状态此时与
"测试运行了并且失败"同类，没有接板子的机器会报告与程序无关的失败。
`not_run_exit` 指出表示这种情形的状态：

```toml
[target.thumbv7em-none-eabihf]
runner = { cmd = ["probe-rs", "run", "--chip", "STM32L475VG", "{}"], not_run_exit = 77 }
```

`mcpp test` 把这样的测试计为未运行，以 runner 输出的最后一行为原因，命令以 2
退出，与任何未运行的测试相同（[08 — 测试](08-testing.md)）；同时有测试失败时为 1。
`mcpp run` 原样返回该状态。自己没有这种状态的工具，由一个先查找板子的脚本启动。
该状态应是程序自己不返回的。

## 不能重叠的运行

`mcpp test` 在一个工作者池上运行测试二进制。一块板配一个探针、一张
GPU、一个串口，或一个单席位授权的工具，都一次只容一个使用者；两个工作
者同时去够它不会干净地失败——它们会互相穿插，产生的判决不描述其中任何
一个测试。

包用 `mcpp::run_exclusive()` 说出这件事，`mcpp test` 随之串行化。工程
永远不必记得 `-j1`。

按性质命名而不按硬件命名：这里没有一处是关于「设备」的。

## 模拟器与硬件是同一个包

经模拟器抵达的板子，与经调试探针抵达的同一块板子，差别只在 runner 的
argv，别无其它。链接脚本、启动代码、内存映射与导出的模块都是同一块板
子。为了变化几个字符串而发布两个包，会把这一切复制一遍，并让两份副本
漂移开来。

因此，这个选择是一个包的一项 feature：

```toml
[features]
default  = ["emulator"]
emulator = {}
hardware = {}
```

```cpp
int main() {
    if (mcpp::has_feature("hardware")) {
        for (auto a : {"probe-rs", "run", "--chip", "STM32L475VG"})
            mcpp::runner(a);                       // the DEFAULT moves
        for (auto a : {"probe-rs", "gdb", "--chip", "STM32L475VG"})
            mcpp::runner("debug", a);
        mcpp::runner_longlived("debug");
        mcpp::run_exclusive();
    } else {
        for (auto a : {"qemu-system-arm", "-machine", "mps2-an385", "-nographic",
                       "-semihosting", "-no-reboot", "-kernel"})
            mcpp::runner(a);
    }
    return 0;
}
```

```toml
[dependencies]
cortex-m-rt = { version = "0.1.0", features = ["hardware"] }
```

消费者的命令不变。所选环境不提供的 runner 保持缺席：模拟器没有调试
探针，于是在 emulator feature 下 `mcpp run --runner debug` 会报告没有
这个 runner，并列出确实存在的那些。

这不需要任何引擎机制。引擎只读 runner，对模拟器或探针一无所知；
`mcpp::has_feature` 本来就已经存在。一个问题不必新增任何东西就能回答，
正是分层按其规定在起作用。

## iOS 真机（aarch64-ios）

真机行由 mcpp 构建；签名、应用 bundle 与在设备上运行属于插件 `dist-apple` 与
`xim:apple-device-tools`。支持两种用法：

| 用法 | 命令 | 前提 |
|---|---|---|
| 只用 mcpp | `mcpp run --target aarch64-ios --pkg-format app`：构建、打成 bundle、签名、安装，并经运行器 `app` 启动 | Xcode（iPhoneOS SDK、`codesign`、`devicectl`）、钥匙串里的开发者身份、描述文件、插件 `dist-apple` |
| Xcode 作外壳 | Xcode 工程的构建阶段运行 `mcpp build --target aarch64-ios`；签名、归档与安装归 Xcode | Xcode 与工程自己的签名设置 |

第二种用法里，构建阶段的环境带着 Xcode 的设置（几百个变量，其中有 `SDKROOT` 与
`IPHONEOS_DEPLOYMENT_TARGET`）。mcpp 在这样的环境里启动它的程序；宿主图（构建程序及其工具）按 mcpp
陈述的三元组、下限与 SDK 为 macOS 编译，与这些变量写的是什么无关（e2e：`run/environment`、`macos/rows`）。

这一行是 `preview`。真机脚本（`tests/e2e/1180_an_app_runs_on_an_attached_ios_device.sh`，能力
`ios-device`：`devicectl` 列出的一台已连接的设备、一个开发者身份与一个描述文件）在连着设备的 Mac 上通过时升为 `verified`。
托管的运行器没有设备：脚本列在 `coverage-exceptions.tsv`；mcpp 的 CI 构建并链接真机行，插件的 CI
规划它的 bundle、核对签名的命令行，但不运行。不提供在设备上运行的 `mcpp test`：测试程序要先成为签名的 bundle，而「测试以包的形式运行」的
契约不存在（Android 的设备行同样缺它）；`mcpp test --target aarch64-ios --no-run` 构建真机行的测试，
并说明没有运行任何一个。

## 当前边界

- **同一个 runner 名字只允许一个依赖提供。** 出现第二个是一个点名两个
  包的错误；没有任何「按顺序取胜」的规则。
- 所选环境没有提供的 runner **就是不存在**。在 emulator feature 下没有
  调试探针，于是 `mcpp run --runner debug` 会报告没有这个 runner，并
  列出确实存在的那些。
- 终止方式是被声明的，不是被推断的。一个不声明自己长驻的 runner，会被
  一直等到操作者结束它。
