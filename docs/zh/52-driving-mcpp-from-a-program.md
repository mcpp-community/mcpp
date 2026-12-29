# 52 —— 从程序或 agent 驱动 mcpp

**读者：** 编写 agent 指令、编辑器后端或 CI 任务的作者，这些程序在 shell 中运行 mcpp，
并按得到的结果行动。

**本章回答的那一个问题：** 哪些命令、输出与退出状态，使一个程序不经终端、不经 IDE
就能构建、运行并检查一个 mcpp 工程。

**不在这里：** 各份文档的形状，见 [50 —— 机器可读输出](50-machine-output.md)；退出码
契约，见 [SPEC-003](../specs/exit-codes.md)；以及建立在本章内容之上的编辑器集成本身。

构建一个工程的每条调用链都终止于一次 mcpp 运行：终端里的人、只有 shell 的 agent、
编辑器的保存时构建、CI 任务。因此 mcpp 把一条链需要了解的另一条链的构建写到磁盘上，
并以 shell 可以分支的退出状态陈述结果。程序使用其中任何一项，都只需要一个 shell。

## 1. 构建并读取结果

```sh
mcpp build --message-format json > build.ndjson
```

标准输出的每一行是一条 JSON 记录。最后一行是 `mcpp.build` 信封，它的 `data` 是结果
记录：`status`（`ok`、`failed`）、`artifacts`（每个可运行产物附带启动方式）与
`diagnostics`（每条带 `path` 与 `range`）。之前的各行是事件（`plan`、`waiting`、
`progress`、`diagnostic`、`artifact`），供报告进度的读者使用。叙述 —— 人读的内容 ——
在标准错误上。

没有发起构建的程序从磁盘读取同一份记录：

```sh
cat target/.last-result.json                 # 指向记录及其状态
cat "$(jq -r .data.result target/.last-result.json)"
```

终端里的构建与编辑器里的构建写下同一种记录，因此双方都能看到对方的结果。

## 2. 运行，或自行启动程序

`mcpp run` 先构建，然后以程序替换自身，标准输出属于程序；退出状态是程序的状态（构建
失败时为 `101`）。自行启动程序的调试器或测试框架请求启动描述：

```sh
mcpp run app --print-launch
```

`mcpp.launch` 信封含 `argv`、`cwd` 与 `env` —— 只有 mcpp 为程序设置的变量 —— 与
`mcpp run` 使用的完全一致。

## 3. 退出状态

| 状态 | 含义 | 程序的处理 |
|---|---|---|
| `0` | 完成 | 读取记录 |
| `1` | 工程或环境失败 | 读取 `diagnostics`，修复后重跑 |
| `2` | 用法错误 | 修正命令行 |
| `5` | 运行在调用方拒绝的副作用之前停下 | 请调用方审批，然后去掉拒绝重跑 |
| `101` | `mcpp run` 无法构建程序 | 同 `1` |
| `130`、`143` | 被 SIGINT、SIGTERM 结束（POSIX） | 记录为 `cancelled`；下一次构建从中断处继续 |

## 4. 限制一次运行可以做的事

agent 的宿主，或处于不受信任工作区的编辑器，陈述一次运行不得产生的副作用：

```sh
mcpp --deny network,exec-build-script build
MCPP_DENY_EFFECTS=network mcpp build          # 同上，作用于一个会话的每条命令
```

副作用为 `init-mcpp-home`、`write-project`、`write-global-cache`、`network` 与
`exec-build-script`。需要被拒绝副作用的运行在它之前停下，在标准错误上点名，退出 `5`；
没有任何事做了一半。不需要它的运行不受影响：计划已记录的工程在
`--deny exec-build-script` 下照常构建。`mcpp --protocol-version` 在任何运行之前列出每条
命令可能产生的副作用。

## 5. 同时进行的多次运行

同一配置的两次构建不会互相破坏：第二次等待第一次，并说明等待的是谁
（`Waiting for the build directory, held by pid 1234 (mcpp build, from my-agent, 8s)`）。
设置 `MCPP_CLIENT` 会在这一行与结果记录中写明调用方：

```sh
MCPP_CLIENT=my-agent mcpp build
```

`mcpp run` 启动的程序不持有锁，因此在它运行期间重新构建是安全的；链接产物整体替换。
查询从不等待。契约见 [SPEC-011](../specs/concurrency.md)。

## 6. 不需要构建的查询

| 问题 | 命令 |
|---|---|
| 索引提供的包 | `mcpp search [keyword] --format json` |
| 已配置的注册表 | `mcpp index list --format json` |
| `mcpp pack` 接受的包格式 | `mcpp pack --list-formats` |
| 每个编译单元的编译命令 | `mcpp emit build-database` |
| 已安装的工具链 | `mcpp toolchain list --format json` |
| mcpp 使用的各个路径 | `mcpp self env --format json` |
| 以另一个 home 运行一次 | `mcpp --home <dir> <command>` |

## 7. 读取面向人的输出

程序只有叙述可读时 —— CI 日志、终端记录 —— 形态是固定的
（[SPEC-012](../specs/human-output.md)）：状态行以一个右对齐的词开头（`Compiling`、
`Finished`）；mcpp 的消息以 `error:`、`warning:` 或 `note:` 开头；关于某个文件的消息以
`<path>:<line>:<col>:` 开头；下一步单独成行，以 `help:` 开头。管道中没有颜色，除非
`CLICOLOR_FORCE` 或 `FORCE_COLOR` 要求。这些词本身没有兼容承诺；上文的记录有。

## 8. 二进制携带的用法

`mcpp --agent-skill-doc` 给出 mcpp 的用法：日常的一组命令、消息怎样读、面向程序的输出、
退出状态，以及各命令说明的索引。`mcpp <command> --agent-skill-doc` 给出一个命令的说明：
何时用它、可照抄的例子、它读什么、写什么、下载什么、常见的拒绝与补救、它可能等待什么。
没有自己说明的子命令给出最近的上级的说明。说明是二进制的一部分（2026.12.4.1+）：应答不需要
工程、home 与网络，描述的就是打印它的那个发布。面向某个具体 agent 的指令可以只有一句
「运行 `mcpp --agent-skill-doc`」。

`mcpp --agent-skill-doc <词>` 给出一份说明 *（2026.12.29.1+）*：一个命令的（`pack`）、一个不属于任何命令的主题的，或一个包的
（`mcpplibs.mwrap`）。主题有 `project`（工程的布局与写法）、`plugins`（构建程序与插件）、`openkal`（为其他系统构建，以及供各系统
使用的一份二进制）。根说明的索引先列主题，每个附有说明何时适用的一句话。三者都不是的词被拒绝，并给出最接近的词，退出码 2。
新工程的 `mcpp.toml` 在第一行写出这条命令。

有一种写法在运行时应答 *（2026.12.6.1+）*：`mcpp info <包> --agent-skill-doc` 输出包的作者写的说明，即
`[package] agent_skill_doc` 或其 `README.md` 的开头（[04](04-mcpp-toml.md)），前面一段写明包、文件与行的范围。它读
home，并取回所需的那一个载荷；离线时输出 home 持有的某个版本并写明，一个都没有时以退出码 5 结束。根说明的索引列出
这种写法。

`mcpp --help` 是一份索引 *（2026.12.6.1+）*：命令按所作用的对象分为五段（Project、Packages、Inspect、Distribute、
Machine），一行一个；`mcpp <command> --help` 另有该命令的例子、相关的命令与其说明的一行。少用的命令与选项在
`--help --all` 中。终端上帮助带样式并按终端的宽度折行；管道中是同一段文本，不带样式。`mcpp help <command>` 与
`mcpp <command> --help` 同义。

用法错误是一行原因加至多两行 `help:`：与未被理解的词最相近的已声明名字，以及列出可用名字的
那一级 `--help`。要求 JSON 时（`--message-format json`、`--format json`），同一条错误同时是
标准输出上的一个 `mcpp.usage` 信封，其诊断带 `MCPP_USAGE_*` 代码，相近的名字在
`suggestions` 中（[50](50-machine-output.md)）。需要工程的命令在工程之外运行时说明这一点，
并给出两个下一步。`mcpp explain <code>` 解释 `E` 开头的错误码、诊断的 `MCPP_*` 代码与拒绝
末尾括号中的原因码，给出补救，并对查不到的代码给出最相近的代码。
