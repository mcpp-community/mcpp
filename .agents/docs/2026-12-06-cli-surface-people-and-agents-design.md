---
subject: ecosystem
status: active
---

# 命令行表面的两种读者：帮助与固定输出的版式和样式、包的种类与信息、包自带的 agent 说明

**日期：** 2026-12-06 · **版本：** v4（已实现于 mcpp 2026.12.6.1、mcpplibs.cmdline 0.4.0；实现中的修订与发现见 §11；v2：包的说明经 cmdline 的主题应答、`mcpp add` 接受提供者的包、`search` 的
信息量、mwrap 只写一句规范、收尾的一行统一为 `tip:`；v3：`info` 的回答分级与取回的规则、`add --when`、无版本的 `add`、
联网与离线一节；自我评审见 §10） ·
**基线：** mcpp main `332fea76`（2026.12.4.1）、mcpplibs.cmdline 0.3.0（mcpp 所钉为 0.2.0）、xlings 2026.12.5.3（mcpp 所钉为
2026.12.5.2）、mcpp-index `c439c78b`、mwrap 的 `design/mwrap-design` 分支 ·
**相关规范：** SPEC-004（清单语义）、SPEC-010 §5（只读查询不安装）、docs/50（机器输出）、docs/51（受支持的写法） ·
**相关 issue：** mcpp#1043 ·
**前序：** [2026-11-27 生态与外部的交界](2026-11-27-ecosystem-boundary-design.md) §3.9（帮助、`--agent-skill-doc`、`mcpp info`，
决定 D25 至 D27）与 §3.13（`self config`）；[2026-11-21 包的特性](2026-11-21-package-features-query-design.md)（一个目录项、
两种来源、三种状态）。

## 1. 范围

本文回答九个问题，它们属于同一件事：mcpp 的命令行表面同时被人与 agent 阅读，二者需要的不是同一种文本。

| 编号 | 问题 | 所在 |
|---|---|---|
| 1 | 内置的 xlings 钉到最新版本；因 xlings 旧缺陷而留在 mcpp 的绕过逐项清点 | §4.9 |
| 2 | `mcpp -h` 的分组（包相关的命令自成一段），每个命令的一句话 | §4.2 |
| 3 | `mcpp info` 对带清单的包显示更多 | §4.5 |
| 4 | 包自带的 agent 说明：`[package] agent_skill_doc`，经 cmdline 的主题应答读出 | §4.6 |
| 5 | `mcpp search` 的结果区分包的种类，末尾一行提示；提供者的包经 `mcpp add` 加入工程环境；说明里陈述各类包的用途与工程环境 | §4.5、§4.7 |
| 6 | `mcpp new`、`mcpp clean` 的输出；新工程的缺省分支为 `main` | §4.4 |
| 7 | mcpp#1043：`a.b` 与 `a.b.c`、`a.b.x` 共存时只提示给前缀加引号 | §4.8 |
| 8 | 根说明里，知名的 C 与 C++ 库优先经 `mcpplibs.mwrap` 以模块使用 | §4.7 |
| 9 | 帮助与固定输出的配色和版式，不支持时自动回退；`--agent-skill-doc` 保持文本 | §4.1 至 §4.3 |

不在范围内：构建过程的叙述行与进度区（2026-10-26 的设计已定）、JSON 信封的既有字段、`mcpp-ide`。

## 2. 现状（实测，2026.12.4.1）

| 做什么 | 得到什么 | 问题 |
|---|---|---|
| `mcpp -h` | 四段：PROJECT COMMANDS 十七个命令、RESOURCE MANAGEMENT、ABOUT MCPP ITSELF、TOOLS FOR ACTIONS；十二个全局选项；共 53 行 | 一段十七项无从扫读；`search`、`info`、`add`、`remove`、`update` 与 `index` 分在两段；`stage`、`write` 是构建内部的工具，与用户的命令并列 |
| 同上 | 最长的一句话 145 个字符（`clean`），`--deny` 的说明 150 个字符 | 一句话里是选项、枚举与环境变量，在 80 列的终端折成三行 |
| `mcpp search -h` | 以空行开头；`USAGE:` 两行（`[OPTIONS]` 与 `<keyword>` 各一行）；没有例子 | 用法不是一条可照抄的命令 |
| 帮助的渲染 | 由 mcpplibs.cmdline 以 `std::println` 逐行输出；标签列固定 12 与 20 列 | 没有样式的入口，没有按终端宽度的折行 |
| `mcpp search json` | `mcpplibs:cmdline`、`compat:cjson`、`xim:fx` 混排，名字为 `命名空间:名字` | `mcpp info` 与 `mcpp add` 只接受 `命名空间.名字`，搜到的名字不能照抄；库与工具不分 |
| `mcpp info xim:gcc` | `invalid package selector 'xim:gcc'` | 搜得到的包查不了 |
| `mcpp info mcpplibs.cmdline` | 七行：版本、系统、许可、仓库、索引、加入的命令 | 载荷不在 home 时不说明特性未读出；载荷在时也不显示模块、依赖与用法 |
| `mcpp new hello` | `Created bin package 'hello' at <绝对路径>`、` Initialized a git repository in <绝对路径>`（缩进一格）、`Next: … (or …)` | 三行三种版式；绝对路径重复两次 |
| 同上 | 新仓库的分支为 `master`（取机器上 git 的缺省） | 与托管平台的缺省不一致 |
| `mcpp clean` | `Cleaned: <绝对路径>/target`；`target/` 不存在时输出相同 | 没有做任何事时仍称已清理 |
| `mcpp self env` | `键 = 值` 的行、`Index repos:` 的列表、一行动词列的 `Home`、再是 `键 = 值` | 一份输出三种版式 |
| 清单里未知的 `[package]` 键 | 根工程：一条 warning；作为依赖：不报告 | 旧版本 mcpp 读到带新键的依赖不受影响（§6 依赖这一点） |
| `mcpp new --template lib` | 不生成 `README.md` | 新库没有可读的说明 |
| `mcpp add mcpplibs.cmdline` | `package version required … (M2 supports exact-version only)` | 措辞为内部里程碑；不带版本不能加入（§4.5.1 第 4 条） |
| `mcpp add xim:fx@39.2.0` | warning「could not be verified … adding it unchecked」，写入 `[dependencies]` 的 `xim.fx = "39.2.0"` | 提供者的工具被写成了库的依赖；它属于 `[xlings.workspace]` |
| 说明（`docs/mcpp-skills`）中的工程环境 | 全部说明里没有 `[xlings]`、`[xlings.workspace]`、SubOS | agent 只凭二进制不知道工程可以陈述自己的工具与运行时 |
| cmdline 的 `answer_flag` | 应答函数得到命令路径与 `ParsedArgs`，返回 `nullopt` 时把选项交给下一个应答者 | 底层的入口已有；`agent_skills` 安装的应答者只按命令路径查静态的说明，不看参数 |
| 根说明与 `build` 的说明 | 100 行与 93 行，上限为 100 行 | 增补须以压缩既有内容为代价 |

mcpp 的颜色判定已经完整（`mcpp.ui`）：`--no-color`、`MCPP_NO_COLOR`、`NO_COLOR`、非终端、`TERM=dumb`、Windows 上未接受转义的
控制台为无色；`CLICOLOR_FORCE` 与 `FORCE_COLOR` 在管道中开启颜色；标准输出与标准错误各自判定。帮助与查询的输出没有使用它。

## 3. 原则

1. **同一个事实，按通道给出形式。** mcpp 不探测调用者是谁（2026-11-27 §3.9.2「不做的区分」）。形式只取决于调用者已经陈述的
   通道：

   | 通道 | 读者 | 形式 |
   |---|---|---|
   | 标准输出为终端 | 人 | 版式加样式 |
   | 标准输出为管道或文件 | 人、脚本、agent | 同一份文本，没有转义 |
   | `--format json`、`--message-format json` | 程序 | 信封（docs/50） |
   | `--agent-skill-doc` | agent | Markdown 文本，永不着色，永不按宽度折行或截断 |

2. **样式不承载信息。** 有样式的输出去掉转义序列后，与同一宽度下无样式的输出逐字节相同。状态同时以文字给出（`(default)`、
   `installed`），不只以颜色给出。这一条可测（§7），并使回退不需要第二套版式。
3. **样式是角色，不是颜色。** 输出的代码陈述一段文字的角色（段名、可照抄的字面、占位、旁注、好、警告、坏），角色到转义的
   对照只在 `mcpp.ui` 一处。只用 16 色、粗体与暗色，不用背景色、256 色与真彩色：前景的对比度由用户的终端主题决定，深色与浅色
   背景都可读。必须读到的信息不使用暗色。
4. **固定输出只含 ASCII。** 帮助与报告不使用方框字符与符号字形，层次由缩进、对齐与样式给出。它在任何代码页下原样显示，与说明
   （§3.9.2 第 2 条）一致。
5. **帮助是索引，说明是内容。** 帮助里一个命令一句话，不含选项、枚举与环境变量；细节在该命令自己的帮助与它的说明里。帮助给人
   扫读，说明给 agent 一次读完；二者由同一棵命令树核对。
6. **说明是一张网，逐级披露。** 每一份输出的最后给出下一步读什么或做什么：帮助指向命令的帮助与说明，`search` 指向 `info`，
   `info` 指向 `add` 与包的说明，`add` 指向包的说明。关于一个包的文本分三级，每一级约为上一级的十倍：`search` 的一行
   （名字、版本、一句话）、`info` 的一张卡片（十余行）、包的说明（缺省不超过一百行）。agent 在每一级决定是否读下一级，
   而不需要预先读完全部。
7. **回答可以分级时不为其余部分联网；没有任何回答可给时取回。** 一个命令在 home 已有的内容之上能给出有意义的回答时，给出
   这个回答，写明缺什么，并在最后一行给出取得其余部分的写法（`mcpp info` 的卡片）。整个回答都在尚未取得的内容里时，命令
   取回它（`mcpp info <包> --agent-skill-doc`，与既有的 `mcpp new --list-templates <包>` 相同）。列表从不取回载荷。每一种
   情形在 `--offline` 下的行为见 §4.10。
8. **第三方的文本标明出处。** 包自带的说明由包的作者写成，mcpp 输出它时陈述它来自哪个包的哪个文件。来自索引与载荷的每一段
   文本（描述符的一句话、说明）在输出前去掉能驱动终端的控制字符。

## 4. 设计

### 4.1 样式层

`mcpp.ui` 增加角色与两种版式的写出函数；帮助、报告与叙述行都经它输出。

| 角色 | 用在 | 样式 |
|---|---|---|
| `heading` | 帮助与报告的段名 | 粗体 |
| `literal` | 命令、选项、可照抄的命令行 | 粗体青色 |
| `field` | 占位（`<name>`）、报告的键 | 青色 |
| `aside` | 旁注：出处、缺省值的来由、括号里的补充 | 暗色 |
| `good`、`warn`、`bad` | 状态 | 绿、黄、红 |
| 包的名字 | 既有的色相（官方索引青色、其他索引品红、git 蓝色） | 不变 |
| 动词列 | 叙述行右对齐于 12 列的动词 | 不变（绿色粗体、青色） |

**能力判定**沿用既有的一处（`detect_color`），不新增开关；帮助与查询写到标准输出，按标准输出判定。

**宽度。** 终端的列数夹在 60 与 100 之间，句子在词的边界折行，续行悬挂缩进到说明列。非终端不折行、不截断：一个事实一行，
`grep` 与 agent 读到完整的行。原则 2 的相等在同一宽度下成立。

**不做全屏界面。** 本文所说的终端界面是版式、对齐与配色，加上既有的进度区。这些命令的输出是滚动区里的文本，可以复制、
可以经管道。交互式的选择界面是第二套语义，管道与 agent 用不上，不做（D16）。

### 4.2 帮助

#### 4.2.1 根帮助：五段，一句话，两级

分组的判据是命令所作用的对象：工程的构建、工程的依赖与它们的来源、对结果的解释、工程的交付、这台机器。每段不超过七项。

```
mcpp 2026.12.x - build tool and package manager for C++23 modules

Usage: mcpp <command> [options]

Project:
  new         Create a package from a template
  build       Build the package
  run         Build and run a program
  test        Build and run the tests
  clean       Remove build outputs

Packages:
  search      Find packages by keyword
  info        Show one package
  add         Add a dependency or a tool
  remove      Remove a dependency or a tool
  update      Update the locked versions
  fetch       Download what a build needs
  index       Manage the package indices

Inspect:
  why         Show how a build input was resolved
  resolve     Show the resolved build plan
  explain     Explain an error code or a reason token

Distribute:
  pack        Package a program or a library
  publish     Publish the package to an index
  emit        Write a description of the project
  xpkg        Check an xpkg descriptor

Machine:
  toolchain   Install and select toolchains
  cache       Inspect and collect the build cache
  self        Configure and diagnose mcpp

Options:
  -q, --quiet      Print results and errors only
  -v, --verbose    Print each step
      --offline    Use no network
      --locked     Refuse a resolution that differs from mcpp.lock
      --no-color   Print without colours
  -h, --help       Print help; --all lists every command and option

mcpp <command> -h        a command's options and examples
mcpp --agent-skill-doc   how to use mcpp, for agents; every command takes it
https://github.com/mcpp-community/mcpp/tree/main/docs

3 more commands, 7 more options: mcpp --help --all
```

- **五段。** `index` 归入 Packages：它管理包的来源，使用者在寻找包时遇到它。`fetch` 归入 Packages：它取回构建所需的包与
  工具链。`explain` 由「关于 mcpp」移到 Inspect，与 `why` 并列：二者回答「为什么是这个结果」。
- **两级。** `version`（与 `--version` 重复）、`stage`、`write`（由构建图与 `${mcpp.self}` 动作调用）为 `more` 级；全局选项
  `--deny`、`--system`、`--frozen`、`--managed-only`、`--lock-wait`、`--protocol-version`、`--agent-skill-doc` 为 `more` 级。
  `--help --all` 列出全部；补全、解析与用法错误里的相近名字不受级别影响。`--agent-skill-doc` 由末尾固定的一行给出，这是 agent
  发现它的地方。
- **一句话的规则。** 祈使的动词开头，不超过 40 个字符，不含选项名、括号与枚举，用 docs/ 的词。选项的说明不超过 60 个字符；
  取值的集合写在占位里（`--vcs <git|none>`），环境变量、退出码与缺省值的来由写在说明里。规则由单元测试对命令树的每个可见命令
  与选项核对。
- **段名与说明一致。** 根说明的「任务到命令」对照表按这五段重排，测试核对表中每一段的命令与命令树的分组相同。

各命令原有的一句话与新的一句话的对照见附录 A；二级命令（`self`、`toolchain`、`cache`、`index`、`emit`）按同一规则改写。

#### 4.2.2 命令的帮助

```
Find packages by keyword

Usage: mcpp search [options] <keyword>

Options:
      --all-versions    List every version
      --format <json>   Print the mcpp.search envelope

Examples:
  mcpp search cmdline
  mcpp search json --format json

See also: mcpp info, mcpp add, mcpp index
Agents:   mcpp search --agent-skill-doc
```

一条用法行；例子不超过三条，取自命令树；`See also` 是命令树里陈述的相关命令。测试核对：每条例子能被命令树解析，并出现在该
命令说明的 `## Examples` 中；`See also` 的每个命令出现在说明的 `## Related` 中。帮助与说明因此不会各说各的。

#### 4.2.3 mcpplibs.cmdline 0.4.0

帮助的渲染属于命令行库，改动在库里做，使用它的每个程序都得到；库不判断终端，判断留给程序。

| 改动 | 内容 |
|---|---|
| 版式 | `HelpOptions::layout`：`classic`（0.3.0 的输出，缺省，既有程序不变）与 `compact`（§4.2.1、§4.2.2 的版式：一条用法行、标签列按最长的标签、段名首字母大写） |
| 样式 | `HelpOptions::style`：一个函数，输入角色（段名、字面、占位、正文）与文字，返回带样式的文字；缺省原样返回 |
| 宽度 | `HelpOptions::width`：0 为不折行；否则在词的边界折行并悬挂缩进 |
| 例子与相关命令 | `App::example(行)`、`App::related(命令…)`：写入帮助与快照，供补全之外的读者使用 |
| 核对 | `agent_skills::check` 增加两项：例子在说明中，相关命令在 `## Related` 中；`lint(app, {max_description, max_option_help})` 核对一句话的长度 |
| 取值的占位 | 声明了 `values({...})` 而未给 `value_name` 的选项，占位为 `<a|b>` |
| 主题的说明 | `agent_skills::options::subjects`：一个命令陈述「我的参数所指的对象有它自己的说明」及其应答函数（§4.6.2） |

mcpp 由 0.2.0 升到 0.4.0，同时采用 0.3.0 已有的级别（`Level::more`）与 `help` 命令（取代 `run()` 里对 `mcpp help` 的改写）。
cmdline 0.4.0 自己陈述 `agent_skill_doc`，是 §4.6 的真实验证。

### 4.3 固定输出：一种报告版式

`self config`、`self env`、`info`、`index list`、`toolchain list`、`cache dir`、`version` 是报告：它们陈述状态，不叙述过程。报告
用同一种版式：可选的标题行，若干段，段内是对齐的「键、值、旁注」行或一张表。

- **`键 = 值` 的文本不变。** `self config` 的行（2026.12.4.1）保持原样；样式只增加：段名粗体，键为 `field`，括号里的来由为
  `aside`，`unmet` 一行为 `warn`。按行匹配文本的脚本不受影响；机器读 `--format json`。
- **`self env` 归为同一版式。** 路径一段（home、配置、缓存、提供者的可执行文件与 home），工具链一段（缺省工具链及其来由、
  std 模块的源），索引一段。中间那行动词列的 `Home` 移到报告之前，与 `self config` 相同。
- **`toolchain list`** 的两张表保留：表头为 `heading`，缺省的一行以 `*` 与 `(default)` 标出并为粗体，`installed` 为 `good`，
  有新包装修订的旁注为 `aside`；空的格子写 `-`。
- **`info` 与 `search`** 见 §4.5。

### 4.4 叙述行：`new` 与 `clean`

规则：一条命令的每一行叙述都是动词列的行（与 `Compiling`、`Finished` 相同）；结果是一行；路径在当前目录之下时写相对路径
（沿用 `shorten_path`）；成功之后的下一步是收尾的 `tip:` 一行，只给一条命令。

```
$ mcpp new hello
     Created bin package hello at ./hello (git repository, branch main)
tip: cd hello && mcpp run

$ mcpp new kit --template lib          # 在另一个仓库之内
     Created lib package kit at ./kit
tip: cd kit && mcpp test

$ mcpp clean
     Removed target/ (2 configurations, 412 MB)

$ mcpp clean                           # 没有 target/
     Removed nothing: target/ does not exist

$ mcpp clean --stale
     Removed 3 stale configurations (1.1 GB); 1 kept
```

- **一个标签。** 成功之后指向下一步的那一行，在 `new`、`add`、`search` 中都是 `tip:`，经同一个收尾机制（`diag::closing`）输出：
  它是命令的最后一行，`--quiet` 与 JSON 输出下没有。不另设 `Next:` 与 `Tips:`：小写与 `error:`、`warning:`、`note:`、`help:`
  同属一类标注，首字母大写的是报告的段名。结果是一块（报告、列表、卡片）时，第一个 `tip:` 与它隔一个空行，两个流到达同一个
  终端时才如此；结果是一行时紧随其后。一条 `tip:` 只给下一步的一句，细节在命令的帮助与说明里。
- 字节数在删除的同一次遍历中累计，不为它多走一遍。
- `--bmi-cache` 的结果是第二行 `Removed build cache …`；关于旧缓存的括注移到说明。
- `clean` 的错误经 `mcpp::ui::error` 输出并带 `help:`（不在工程里时：`help: run it in a directory with mcpp.toml`）。
- `add`、`remove`、`update` 的结果行按同一规则（`Added mcpplibs.cmdline 0.3.0 to [dependencies]`）。

**缺省分支。** `mcpp new` 建立的仓库的初始分支为 `main`；用户的 git 配置陈述了 `init.defaultBranch` 时取所陈述的值。实现为
`git init --initial-branch=<名字>`，早于 2.28 的 git 不认识该选项时改为初始化后 `git symbolic-ref HEAD refs/heads/<名字>`。
不新增 mcpp 的配置键：分支的名字是 git 的事实，覆盖它的位置是 git 的配置。

**`lib` 模板生成 `README.md`**：包名、`import` 的一行、一个最小的例子。它是 §4.6 缺省的说明，新库从第一次提交起就有可读的
文本。

### 4.5 包：种类、拼写、`search`、`info`、`add`

#### 4.5.1 两类包，各一种拼写，一个 `add`

| 种类 | 来源 | 拼写 | `mcpp add` 写入 |
|---|---|---|---|
| mcpp 包（库、插件、平台包） | mcpp 的包索引（mcpp-index 与工程陈述的索引） | `命名空间.名字`，与清单的键相同 | `[dependencies]`；`--dev`、`--build` 写入对应的依赖表 |
| 提供者的包（工具、运行时、sysroot、工具链） | 提供者的索引；官方索引的命名空间为 `xim` | `索引:名字`（`xim:fx`），与 `[xlings.workspace]` 的键相同 | `[xlings.workspace]` |

判定取自既有的数据（描述符是否陈述 `mcpp` 字段、是否在提供者的官方索引之外，mcpp#992），不取自名字的形状。

- **拼写统一。** `search` 输出的名字可以照抄到 `info`、`add` 与清单。`info` 仍接受 mcpp 包的 `命名空间:名字`（旧输出与
  `mcpp.search` 信封的 `id`），规范化为点号形式。信封的 `id` 不变，增加 `identity`（上表的拼写）与 `kind`（`package`、
  `tool`），`kindVersion` 内只增加字段。
- **`mcpp add xim:<名字>@<版本>`** 写入 `[xlings.workspace]` 的 `"xim:<名字>" = "<版本>"`：工程环境里的一个工具或运行时，
  工程的构建程序、测试与 `mcpp run` 在 `PATH` 上找到它（docs/23）。哪些动词需要它由 **`--when <build|run|dev>`** 陈述，
  选项与清单的键同词，取值即 docs/23 的取值；`when` 增加取值时选项不变。

  | 写法 | 写出 | 含义（docs/23） |
  |---|---|---|
  | `mcpp add xim:fx@39.2.0` | `"xim:fx" = "39.2.0"` | 每个构建的动词安装它 |
  | `… --when build` | `{ version = "39.2.0", when = "build" }` | 同上，明确写出 |
  | `… --when run` | `{ version = "39.2.0", when = "run" }` | `mcpp run` 与 `mcpp test` 才安装（模拟器、调试探针） |
  | `… --when dev` | `{ version = "39.2.0", when = "dev" }` | 只在本包为根时安装，不到达使用者 |

  两类包的选项各与自己的清单写法一一对应，互不通用：库的 `--dev`、`--build` 对应表名，工具的 `--when` 对应键名。给错时为
  用法错误并给出另一种写法（`--dev` 用于工具：`help: a tool states it with --when dev`；`--when` 用于库：
  `help: a library states it with --dev or --build`）。按目标的条目（`[target.<选择符>.xlings.workspace]`）与按宿主平台的
  取值由作者手写，`add` 不写它们。`mcpp remove xim:<名字>` 删去该条目。
- **不带版本的 `add`**（两类包相同）：取索引中最新的版本，写出确切的版本号，结果行写明所取的版本
  （`Added mcpplibs.cmdline 0.3.0 to [dependencies]`）。写入清单的仍是确切的版本，可重现性不变；`search`、`info`、`add`
  三步不再需要抄写版本。索引未刷新而读的是本地的索引时，结果行之后写明索引的刷新时间（§4.10）。
- **改正的缺陷。** 现状把 `xim:fx` 写成 `[dependencies]` 的 `xim.fx` 并提示「未核实」（§2）。已有清单里的这种条目的读取
  不变；改变的是 `add` 写到哪里。

#### 4.5.2 `mcpp search`

```
$ mcpp search json

Libraries (4):
  nlohmann.json              3.12.0   JSON for Modern C++, exposed as C++23 module nlohmann.json
  mcpplibs.mwrap.protobuf    35.1     protobuf-m: Protocol Buffers 35.1 as C++23 modules
  compat.cjson               1.7.19   Ultralightweight JSON parser in ANSI C
  compat.yyjson              0.13.0   Fastest C JSON library with SIMD

Tools and runtimes (2):
  xim:fx                     39.2.0   Terminal JSON viewer & processor
  xim:gron                   0.7.1    Make JSON greppable

tip: mcpp info <name> shows a package; mcpp add <name> adds it
```

- **两段，段名带数量。** mcpp 包在前。第二段名为 Tools and runtimes：提供者的包既有在构建机上运行的工具（宿主轴），
  也有被编译与链接的载荷（目标轴：C 库、驱动、sysroot）。
- **段内按相关性**：名字等于关键字、以它开头、包含它、只在说明中出现，同级内官方命名空间在前，再按名字。
- 名字列按最长的名字，版本列是最新的版本（`--all-versions` 列出全部）；提供者的包同样给出版本。
- 终端上说明在行尾截断并以 `...` 结束；非终端输出完整的行。
- 末尾的提示是收尾的 `tip:`（§4.4）。结果只含一类时只说这一类；`--quiet` 与 `--format json` 下没有提示。
- 没有结果时：`No package matches json`，随后 `help: mcpp index update refreshes the indices`。

**信息量（从 agent 的读法出发）。** agent 读 `search` 是为了决定对哪一个包读 `info`。做这个决定需要三样：可以照抄的名字、
最新的版本、一句话。许可、仓库、特性属于 `info`，放进列表只增加每一行的开销而不改变决定。因此：

- 一个包一行，三列；非终端下不截断，一行约二十至四十个 token，二十个结果不足一千。
- 段名与数量在读到任何一行之前回答「有多少、分几类」；只找库的读者读到第二个段名即可停止，库在前使这一点成立。
- 相关性的次序使读者在长的结果里读前几行即得到最可能的答案。
- **不增加按种类的过滤，不增加条数的上限**（D17）。过滤是同一份数据的第二个入口，更窄的关键字已经做同一件事；上限会无声
  地丢掉结果。程序需要过滤时读信封的 `kind`。

#### 4.5.3 `mcpp info`

```
$ mcpp info mcpplibs.cmdline

mcpplibs.cmdline 0.3.0   Apache-2.0
A simple command-line parsing library/framework for modern C++

  versions       0.3.0, 0.2.0, 0.1.0, ... (9)
  systems        linux, macosx, windows
  repository     https://github.com/mcpplibs/cmdline
  index          mcpplibs

  kind           library
  modules        mcpplibs.cmdline
                 mcpplibs.cmdline.agent_skills   (feature agent-skills)
  features       agent-skills   the --agent-skill-doc convention
  dependencies   none
  build deps     mcpplibs.mplugin.cmdline (re-exported)
  templates      none
  skill doc      docs/skill.md, 92 lines: use when declaring a command line in C++23

  this project   [dependencies] 0.2.0, locked 0.2.0

  add            mcpp add mcpplibs.cmdline@0.3.0
  usage          mcpp info mcpplibs.cmdline --agent-skill-doc
```

上面是完整的卡片。卡片的每一行来自三处之一，取回与否由「这一行在哪里」决定，不由包的形式的名字决定：

| 行 | 在哪里 | 指针形式（清单在载荷里，如 cmdline） | 内联形式（清单在描述符里，多数 `compat.*`） | 提供者的包 |
|---|---|---|---|---|
| 名字、说明、版本、系统、许可、仓库、索引、`add` | 描述符 | 总是有 | 总是有 | 总是有 |
| 种类、特性、依赖、构建依赖 | 清单 | 载荷在 home 时 | 总是有 | 没有这些行 |
| 模块、模板、说明文件 | 载荷里的文件 | 载荷在 home 时 | 载荷在 home 时 | 没有这些行 |

**分级。**

1. **缺省不联网取包。** 卡片给出 home 已有的内容所能回答的每一行。载荷不在 home 时，指针形式的包只有第一组，内联形式的
   包有第一组与清单的四行。
2. **载荷在 home 时自动给出完整的卡片**，不需要任何选项：工程里已构建过的依赖、此前取回过的包都是这种情形。
3. **有读不到的行时，最后一行是 `tip:`，写明 `--fetch` 会增加哪些行**；没有读不到的行时没有这一行：

   ```
   tip: mcpp info mcpplibs.cmdline --fetch adds its kind, features, dependencies, modules and sheet
   ```

   内联形式的包只列 `modules and sheet`。提供者的包没有可取回的行，因而从不出现这一行。
4. **`--fetch`** 把所选版本的载荷取入 home 后给出完整的卡片：只取这一个包，不安装它的依赖，不运行构建；经与构建相同的安装
   路径与锁（`--lock-wait`）。副作用为 `network` 与 `write-global-cache`，受 `--offline` 与 `--deny` 约束。对提供者的包，
   `--fetch` 不取回任何东西，并以一条 note 说明（它的载荷里没有 mcpp 读的文件，而载荷可达数百兆）。
5. **所选的版本**：命令行写明的 `@<版本>`，否则工程的 `mcpp.lock` 所锁的版本，否则索引中最新的版本。卡片与包的说明用同一条
   规则。工程里读到的因此是工程实际使用的那个版本，它的载荷通常已在 home。
6. **home 里只有另一个版本时的回退。** 所选版本的载荷不在而 home 有同一个包的其他版本时，来自清单与载荷的各行取 home 里
   最新的那个版本，并在这一组之前写明：

   ```
     from 0.2.0, the version this home holds (0.3.0: --fetch)
   ```

   回退是写明的，不是无声的；`--fetch` 之后这一组即为所选版本的。

取回的载荷不是任何工程的根，`mcpp cache gc` 的收集可以移除它：为阅读而取回的包不长期占用磁盘。

`mcpp.info` 信封增加 `kind`、`manifest`（`state`、`from`、`version`）、`modules`、`dependencies`、`buildDependencies`、
`templates`、`agentSkillDoc`（`state`、`path`、`lines`、`stated`、`description`）；`effects` 如实列出这一次运行是否取回。
需要纯读取的调用方（编辑器）不传 `--fetch` 即可。

### 4.6 包自带的 agent 说明

#### 4.6.1 `[package] agent_skill_doc`

**问题。** agent 使用一个库之前需要知道导入哪个模块、最小的程序是什么、有哪些特性。这些在库的仓库里，agent 手上只有 mcpp
与 home 里的载荷。库的作者写一次，使用这个库的每个 agent 都读到，是这个键的全部目的。

**键。** 属于 mcpp 的键，`snake_case`（SPEC-004，与 `license_files` 同）。

| 写法 | 含义 |
|---|---|
| 不写 | 包根目录的 `README.md`（文件名不分大小写；有多个时取 `README.md`），输出前 100 行 |
| `agent_skill_doc = "docs/skill.md"` | 所陈述的文件，全文输出 |
| `agent_skill_doc = { path = "README.md", lines = 150 }` | 所陈述的文件的前 `lines` 行 |

- **上限的归属。** 100 行是对推断出的文件的上限：`README.md` 不是为 agent 写的，开头的若干行通常是用法，其后是徽章、表格与
  历史。作者陈述一个文件，就是陈述它为此而写，因而全文输出；想继续用 `README.md` 又要多于或少于 100 行时，用表的形式给出
  行数。100 行与 mcpp 自己每份说明的上限相同（2026-11-27 §3.9.2 第 2 条：一次应答是 agent 的一次读取，长度是它的开销）。
- **读者一侧的覆盖。** `--lines <n|all>` 覆盖清单给出的行数；每个缺省都有覆盖。
- **Agent Skills 的格式。** 所陈述的文件以前言（`name`、`description`）开头时，输出去掉前言的正文（与 cmdline 对命令的
  说明所做的相同），`mcpp info` 的 `skill doc` 行给出它的 `description`。前言不是必需的：任何 Markdown 文本都是合法的说明。
- **路径的约束。** 相对包根；解析符号链接之后仍位于包内的普通文件（载荷里一个指向包外的链接不能把别处的文件送进 agent 的
  上下文）；UTF-8 文本；大于 256 KiB 的文件只读到这个大小并说明。`mcpp publish` 与 `mcpp pack` 核对所陈述的文件存在并在
  归档中；超过 300 行时给出一条 warning（读者为每一行付出）。
- **内联形式的描述符**（索引里的 `mcpp = { … }` 表）可以写同一个键，路径相对载荷的根；不写时同样取载荷根的 `README.md`。
  `compat.*` 的包因此不需要改动就有缺省的说明。

#### 4.6.2 入口：cmdline 的主题应答

**规则。** `--agent-skill-doc` 回答命令行所指的对象的说明：`mcpp --agent-skill-doc` 是 mcpp 的，`mcpp <命令> --agent-skill-doc`
是该命令的，`mcpp info <包> --agent-skill-doc` 是该包的。不带包时 `mcpp info --agent-skill-doc` 仍是 `info` 命令的说明。

**机制在 cmdline 里，不在 mcpp 里。** cmdline 已有底层的入口：`answer_flag` 的应答函数得到命令路径与 `ParsedArgs`，返回
`nullopt` 时把选项交给下一个应答者（§2）。缺的是约定这一层：`agent_skills` 安装的应答者只按命令路径查构建时渲染进二进制
的说明。0.4.0 在约定里增加「主题」：

```cpp
cl::agent_skills::install_default(app, mcpp::skills::sheets, {
    .subjects = {{
        .command = "info",                           // 这个命令的参数所指的对象有它自己的说明
        .form    = "mcpp info <package> --agent-skill-doc",
        .what    = "the package's own sheet, written by its author",
        .answer  = package_sheet,                    // (const ParsedArgs&) -> std::optional<int>
    }},
});
```

- 到达 `command` 且设置了该选项时，先调用 `answer`；它返回 `nullopt`（没有给出对象）时，由该命令的静态说明应答。
- 根说明末尾的索引表为每个主题增加一行（`form`、`what`），agent 在入口处就知道这种用法存在。
- `agent_skills::check` 增加一项：陈述了主题的命令，其静态说明里须出现 `form`。
- 两种说明的保证分开陈述：**静态的说明**在二进制里，不需要工程、home 与网络，这对不带主题的每一种写法照旧成立；
  **主题的说明**是一次运行，读什么、是否联网由程序陈述（mcpp：读 home，`--fetch` 时联网）。

这样每个使用 cmdline 的程序都以同一种写法提供运行时决定的说明（一个包、一个插件、一个模板），mcpp 在 `answer_flags` 之前
不需要自己的特例。

#### 4.6.3 输出

```
$ mcpp info mcpplibs.cmdline --agent-skill-doc
---
package: mcpplibs.cmdline 0.3.0
file: docs/skill.md (written by the package's author, not by mcpp)
lines: 1-92 of 92
root: <the package's directory in the home>
---
# cmdline
...
```

- 开头的一段陈述出处、所输出的行的范围与包的根目录（说明里的相对链接由此可读）。被截断时这一段写明
  `lines: 1-100 of 128 (all: --lines all)`，末尾再有一行同样的提示：截断从不无声。
- 输出是文本：不着色、不折行；除换行与制表符之外的控制字符被去掉，CRLF 归为 LF，无效的 UTF-8 序列被替换。
- **载荷不在 home 时取回它**，不需要 `--fetch`：说明的全部内容都在载荷里，没有可以先给出的部分（原则 7）。取回的规则与
  `info --fetch` 相同（一个包，不含依赖，同一把锁），进度行写到标准错误，标准输出只有说明。
- **离线时的回退。** `--offline` 下不取回：home 有所选的版本时照常输出；只有另一个版本时输出那个版本的说明，开头的一段写明
  `package: mcpplibs.cmdline 0.2.0 (the version this home holds; 0.3.0 was not fetched: offline)`；一个版本都没有时以退出码
  5 结束，消息给出不带 `--offline` 的写法。
- **提供者的包没有说明**，也不为它取回载荷：消息陈述这一点并给出它的仓库，退出码 1。mcpp 包没有 `README.md` 也没有陈述
  文件时相同。
- 版本的选择与卡片相同（§4.5.3 第 5 条）：工程之内读到的是工程实际使用的那个版本的说明。

**指向它的地方**（原则 6）：`mcpp info` 的 `usage` 行；`mcpp add` 的结果之后的
`tip: mcpp info mcpplibs.cmdline --agent-skill-doc prints its usage`；根说明的约定一节。

**真实验证。** cmdline 0.4.0 增加 `docs/skill.md`（带前言，不超过 100 行：导入、最小的程序、选项与参数、子命令、
`agent-skills` 特性与构建助手）并陈述这个键；e2e 在干净的 home 里读出它（载荷由这次运行取回）并核对开头的一段与正文的
第一行。

### 4.7 说明的增补

每份说明仍不超过 100 行。根说明现为 100 行，`build` 的说明 93 行：下列增补以压缩既有内容为代价（根说明的「贡献」与
「延伸阅读」两节各缩为两行），不提高上限。

1. **工程环境写进说明**（现状：全部说明里没有）。
   - 根说明的架构一节增加一条：工程可以陈述自己的环境，`[xlings.workspace]` 列出工具与运行时（提供者的包），它们在工程的
     构建程序、测试与 `mcpp run` 的 `PATH` 上；`[xlings] subos = "<名字>"` 使这个环境只属于工程。
   - `mcpp add` 的说明增加「工具与运行时」一节：`mcpp add xim:<名字>@<版本>` 与 `--when` 写出的形式（§4.5.1 的表）、
     `subos` 的两种取值、按目标的条目由作者手写、细节在 docs/23。它是陈述环境的地方，因而是这段文本的归属。
   - `mcpp build`、`mcpp run`、`mcpp test` 的说明各一句：构建程序（`build.mcpp`）与被启动的程序在 `PATH` 上得到工程环境
     所列的工具，`## Related` 指向 `mcpp add`。
2. **`mcpp search` 的说明增加「包的种类」一节**：

   | 拼写 | 是什么 | 怎样用 |
   |---|---|---|
   | `mcpplibs.<name>` | 社区维护的 C++23 模块库 | `mcpp add`，`import` |
   | `mcpplibs.mwrap`、`mcpplibs.mwrap.<lib>` | 知名 C 与 C++ 库的模块封装 | `mcpp add`，`import`；见它自己的说明 |
   | `compat.<name>` | 由上游源码构建的 C 或 C++ 库，经头文件使用 | `mcpp add`，`#include` |
   | 其他命名空间 | 该命名空间的所有者发布的包 | `mcpp add` |
   | `<索引>:<name>`（`xim:`） | 工具、运行时、sysroot、工具链；不是库 | `mcpp add` 写入 `[xlings.workspace]`；工具链用 `mcpp toolchain install` |

3. **根说明的库的选择次序**改为四级，其中 mwrap 只有一句规范与一个入口，不写细节：

   > An established C or C++ library (zlib, sqlite3, lua, opencv) is used through its module wrapper in
   > `mcpplibs.mwrap` rather than through headers: `mcpp search mwrap`, https://github.com/mcpplibs/mwrap.

   次序：mcpp-index 的模块库；既有库的 mwrap 封装；没有封装时用 `compat.*`；最后是经 `deps-cmake` 或 `deps-vcpkg` 插件
   的包。这句话不依赖 mwrap 的发布状态：怎样依赖它、有哪些库，由 mwrap 自己的说明回答（它的清单陈述 `agent_skill_doc`，
   经 `mcpp info mcpplibs.mwrap --agent-skill-doc` 读到），这正是逐级披露：mcpp 的说明只负责把读者引到那里。
4. **根说明的「任务到命令」表**按 §4.2.1 的五段重排；约定一节增加一条：使用一个依赖的接口之前读
   `mcpp info <包> --agent-skill-doc`；它是包的作者对该库的陈述，按库的文档对待。
5. **`mcpp info` 的说明**陈述卡片的分级、`--fetch`、版本的选择与包的说明的入口（§4.6.2 的 `form`）；每份受影响的说明的
   「Reads, writes, network」一节按 §4.10 的表改写；`mcpp new`、`mcpp clean`
   的说明更新例子的输出。

### 4.8 mcpp#1043：给前缀加引号

沿用 issue 中已定的计划（不扩展 TOML；内联表是闭合的；重复定义的键是错误并给出两个位置；引号键的弃用不变），增加一条
规范形式：

> 同一张依赖表中，一个键是另一个键在点号边界上的真前缀时，写作带引号的键；其余的键不加引号。

- 前缀只有一个，子键可以有任意多个：`a.b` 与 `a.b.c`、`a.b.x` 共存时只有 `"a.b"` 加引号。`a.b`、`a.b.c`、`a.b.c.d` 的链上，
  `a.b` 与 `a.b.c` 都是前缀，都加引号。
- 错误只报告一次，指向前缀，不逐个子键报告：

  ```
  error: mcpp.toml:7: `mcpplibs.mwrap` is a value here, and a table for `mcpplibs.mwrap.opencv` (line 8) and 1 more key
  help: quote the shorter key: "mcpplibs.mwrap" = { version = "0.1.0", features = ["zlib"] }
  note: a quoted key that names a package beside its children is its spelling, and is not the deprecated one
  ```

- `mcpp add` 写出规范形式：加入子键而前缀已在时，把前缀所在的那一行的键改为带引号，子键不加引号；加入前缀而子键已在时，
  前缀带引号。现状是给新加入的那个键加引号，可能是子键。
- 给子键加引号的既有写法仍被接受且不警告（`quotingRequired` 的判定不变）；改变的只是 mcpp 自己写出与提示的形式。

这正是 mwrap 的集合包与它的独立包同时出现在一张表里的情形，mwrap 的文档按此写法。

### 4.9 内置的 xlings

1. **钉到 2026.12.5.3。** `kXlingsVersion` 是 `.github/` 中全部 xlings 版本的唯一来源，`check_version_pins.sh` 核对。该版本对
   mcpp 的意义：链接到达不了的位置以带记录的复制放置（工程与 home 不在同一卷时，如 Windows 的 runner；不支持链接的文件
   系统）；同一版本的修订被重装时，成员的增删在同一个事务里生效。注释里的清单增加第二十条。
2. **清点绕过。** 判据：一处代码或文字只为早于所钉版本的 xlings 而存在，并且该版本之下的 xlings 不可能被选中时，它被删去；
   描述的是既有 home 里的状态（旧客户端留下的载荷、旧目录）而不是客户端版本时，它保留。逐项的结论在实现时由测试给出，
   候选如下：

   | 位置 | 内容 | 预期 |
   |---|---|---|
   | `pm/package_fetcher`：安装失败的消息 | 「两个以上的工程级索引是已知的解析缺口」（xlings#374，2026-07 已修） | 删去；失败的原因取结构化的 `step_outcomes` |
   | `provider/xlings`：对 `read_only_queries` 等特性的逐项检查 | 所钉版本必有这些特性 | 借用的或系统的 xlings 仍可能更旧：由 `unmet` 一处判定，逐项检查并入它 |
   | `provider/xlings`：`kept_recipe` 对 `.xpkg.lua` 的回退 | 旧客户端安装的载荷保留旧文件 | 保留（home 的状态） |
   | `legacy_dirs`、索引名字的规范化 | 旧 home 的布局 | 保留，按 docs/51 的期限 |
   | CI 工作流与复合动作里引用早期版本号的注释 | 0.4.68 时期的下限说明 | 改写为现行下限或删去 |
   | CI 中为 Windows 的工程卷与 home 卷不同所做的安排（若有） | 2026.12.5.3 已支持跨卷放置 | 去掉后由 Windows 的 e2e 验证 |
   | 工具链修订的重装路径（若有先删后装的两步） | 2026.12.5.3 的重装在一个事务里完成 | 改为一次重装 |
   | `tests/e2e/coverage-debt.tsv` 与脚本内因 xlings 缺陷的跳过 | 逐条重跑 | 通过的条目从表中删去（该表只减不增） |

   清点的结果记入本文的修订：每一项写明删去、保留及其依据。

### 4.10 联网与离线

每个命令对网络的使用由四条规则决定；前两条是构建已有的行为，这里陈述为对每个命令都成立。

1. 命令的整个回答所需而 home 没有的内容，缺省从网络取得，并在标准错误写明在取什么。
2. 回答可以分级时，命令给出 home 已有的内容所能回答的部分，不为其余部分联网，并写明取得它们的写法（原则 7）。
3. `--offline`（即 `--deny network`、`MCPP_OFFLINE`、`[build] offline`）下不联网：能回答的照常回答；回答不了的部分逐项写明
   缺什么与取得它的写法；整个回答都缺时以退出码 5 结束（SPEC-003：被调用者拒绝的副作用）。
4. 没有写 `--offline` 而网络不可达时，回答与离线相同，另有既有的网络警告与收尾的 `tip:`（SPEC-010 §5）；查询的退出码为 0，
   整个回答都缺时为 1。

| 命令 | 缺省的联网 | 离线或不可达时 |
|---|---|---|
| `-h`、命令的 `--agent-skill-doc`、`explain`、`version` | 无；不需要 home | 相同 |
| `search` | 索引超过有效期时刷新；不取回载荷 | 读本地的索引，结果之前一行写明它的刷新时间 |
| `info`（卡片） | 索引超过有效期时刷新；不取回载荷 | 同左，读本地的索引 |
| `info --fetch` | 取回所选版本的一个包 | 离线时为被拒绝的副作用（退出码 5） |
| `info <包> --agent-skill-doc` | 载荷不在 home 时取回一个包 | home 有所选版本或其他版本时输出它（写明版本）；都没有时退出码 5 或 1 |
| `add`、`remove` | 刷新索引以核对名字与取最新的版本；不取回载荷 | 读本地的索引并写明刷新时间；本地索引里没有该名字时，沿用既有的行为：警告后写入 |
| `new` | 内置模板不联网；包的模板取回该包 | 用 home 已有的；没有时退出码 5 或 1 |
| `clean`、`self config`、`self env`、`toolchain list`、`index list` | 无 | 相同 |
| `build`、`run`、`test`、`fetch`、`update`、`toolchain install`、`index update` | 不变 | 不变 |

说明的「Reads, writes, network」一节与本表逐命令一致，由评审核对。

### 4.11 小结：一份文本到达读者的路径

```
人，在终端     mcpp -h -> mcpp <命令> -h（例子、See also） -> 运行；输出的末行（tip:）给出下一步
agent          mcpp --agent-skill-doc（地图：架构、任务到命令、约定；索引表列出主题的写法）
               -> mcpp <命令> --agent-skill-doc（## Related 指向相邻的说明）
               -> mcpp search（一行一个包；tip: 指向 info 与 add）
               -> mcpp info <包>（一张卡片，不联网；tip: 指向 --fetch；usage 行）
               -> mcpp info <包> --agent-skill-doc（包的作者的说明，至多一百行；载荷不在时取回）
程序           --format json / --message-format json（docs/50）
```

## 5. 各仓库的改动与次序

| 次序 | 仓库 | 改动 | 版本 |
|---|---|---|---|
| 1 | mcpplibs/cmdline | §4.2.3（版式、样式、宽度、例子与相关命令、核对、主题应答）；`docs/skill.md` 与 `agent_skill_doc` | 0.4.0 |
| 2 | mcpplibs/mcpp-index | cmdline 0.4.0 的条目 | 无版本 |
| 3 | mcpp-community/mcpp | 其余全部：样式层、帮助、报告、`new`、`clean`、`search`、`info`、`add` 对提供者的包、`agent_skill_doc`、说明、#1043、xlings 的版本与清点、规范与文档 | 下一个发布 |
| 4 | openxlings/xim-pkgindex | `xim:mcpp` 的版本 | 发布后的自动 PR |

每个仓库一个 PR。mwrap 不在这次改动之内：mcpp 的说明只写一句规范与入口（§4.7 第 3 条），mwrap 在自己的发布中陈述
`agent_skill_doc`。

mcpp 的自举版本（`.xlings.json` 所钉）读 cmdline 0.4.0 的清单时遇到未知的 `[package]` 键；作为依赖时不报告（§2 的实测，
2026.12.4.1），在探针中对自举版本再核实一次。

## 6. 兼容性与无感升级

| 面 | 变化 | 对既有使用者 |
|---|---|---|
| 帮助的文本 | 版式、段名与一句话全部改变 | 帮助不是契约；`emit surface` 的条目（命令、选项、键、原因码）只增加，补全不变 |
| `self config` 的文本 | 不变，只增加样式 | 按行匹配的脚本不受影响 |
| `self env` 的文本 | 行的次序与分段改变 | 机器读 `mcpp.env` 信封，其字段不变 |
| `search` 的文本 | 分段，名字改为点号形式，版本只列最新 | 机器读 `mcpp.search`；`id` 不变，增加 `identity`、`kind` |
| `info` | 增加行；接受提供者的包与 `命名空间:名字`；工程之内所选的版本为所锁的版本 | 原先被拒绝的输入现在有回答；缺省仍不取回载荷；信封只增加字段 |
| `add` 不带版本 | 取最新的版本并写出确切的版本号，此前为拒绝 | 原先的错误成为一次成功的写入；带版本的写法不变 |
| `add` 对提供者的包 | 写入 `[xlings.workspace]`，此前写入 `[dependencies]` 并提示未核实 | 已有清单的读取不变；此前写出的条目本来就不能构建 |
| `new`、`clean` 的文本 | 改变 | 退出码不变；`clean` 在没有 `target/` 时仍为 0 |
| 新仓库的分支 | `master` 变为 `main`（未陈述 `init.defaultBranch` 时） | 只影响此后新建的工程；CHANGELOG 的 Changed 一节陈述 |
| `agent_skill_doc` | 新键 | 旧版本 mcpp 把带此键的包作为依赖读取时不报告；库自己的工程用旧版本构建时有一条 warning |
| `--agent-skill-doc` | `info <包>` 之后的含义是包的说明，载荷不在时取回 | 原先此处回答 `info` 的说明；不带包时不变；静态说明的保证（无工程、无 home、无网络）不变 |
| #1043 | 重复定义的键与伸入内联表的点号键成为错误 | 此前被读成错误的结果（最后一个生效、字段并入表）；发布前扫描索引里全部清单，若有使用则先警告一个版本（issue 中已定） |
| cmdline | `classic` 为缺省；没有陈述主题的程序行为不变 | 0.3.0 的使用者输出不变 |
| 颜色 | 帮助与查询在终端上有样式 | `NO_COLOR`、`--no-color`、管道、`TERM=dumb` 下与此前同为纯文本 |

## 7. 测试

| 断言 | 层 |
|---|---|
| 每个报告与帮助：`FORCE_COLOR=1` 的输出去掉转义后与无色输出逐字节相同（原则 2） | 单元（`mcpp.ui` 的写出函数）与一例 e2e |
| `NO_COLOR`、`--no-color`、管道下输出不含 `ESC` | e2e |
| 固定输出与帮助只含 ASCII | 单元：遍历命令树的帮助 |
| 每个可见命令的一句话不超过 40 个字符，选项不超过 60 个 | 单元（cmdline 的 `lint`） |
| 帮助的例子可解析且在说明中；`See also` 在 `## Related` 中；根说明的对照表与分组相同；每份说明不超过 100 行 | 单元（既有的一致性测试扩充） |
| 折行：60、80、100 列与无宽度下，行不超过宽度，词不被拆开 | cmdline 的单元测试 |
| 主题应答：给出对象时调用应答函数；返回 `nullopt` 时由静态说明应答；根的索引表含 `form`；没有主题时与 0.3.0 相同 | cmdline 的单元测试 |
| `search`：两段与数量、点号形式、相关性的次序、提示在最后一行；只有一类时的提示；`--format json` 的新字段 | e2e |
| `info`：指针形式、内联形式、提供者的包各自的卡片与 `tip:`（有、只列两项、没有）；载荷在时无选项即完整；`--fetch` 只取一个包且受 `--offline` 拒绝；版本的选择；只有另一个版本时的回退与它的标注 | e2e |
| `add`：`xim:` 包写入 `[xlings.workspace]`，`--when` 三个取值各自的形式；`--dev` 用于工具、`--when` 用于库的用法错误与 `help:`；不带版本取最新的版本；`remove` | 清单编辑的单元测试与 e2e |
| `agent_skill_doc`：不写（100 行与截断的两处提示）、字符串、表、带前言的文件；越出包的路径与链接被拒绝；控制字符被去掉；`--lines` | 清单的单元测试与 e2e |
| 包的说明：载荷不在时取回；离线时所选版本、另一个版本、没有版本三例；提供者的包没有说明且不取回 | e2e |
| cmdline 0.4.0 的说明在干净的 home 里读出 | e2e（真实的索引） |
| §4.10 的表：每个命令在 `--offline` 下不发起任何请求（以拒绝网络的环境运行），输出写明缺什么 | e2e |
| `new`：两行的文本；分支为 `main`；陈述了 `init.defaultBranch` 时取其值；旧 git 的回退 | e2e |
| `clean`：有与没有 `target/`、`--stale` 的文本 | e2e |
| #1043：两种次序、两种值、链、一次报告、`mcpp add` 写出的形式 | 读取器的单元测试与 e2e |
| xlings 2026.12.5.3：版本钉的一致性；清点表中每一项去掉后的既有 e2e | 既有的 CI 全部平台 |
| 新的选项（`info --fetch`、`info --lines`、`add --when`）与键在表面台账里各有一例通过的 e2e | `mtest gate` |

三个平台都跑；Windows 上另验证未接受转义的控制台回退为纯文本。

## 8. 规范与文档

- **SPEC-004**：`[package] agent_skill_doc` 的三种写法、路径的约束、内联描述符中的同一个键；依赖表中前缀键的规范形式与两类
  错误（#1043）。
- **SPEC-010 §5**：§4.10 的四条规则与逐命令的表（该节现只列举 `env`、`config`、`doctor`、`toolchain list`）；`mcpp new` 的分支。
- **docs/50**：`mcpp.search`、`mcpp.info` 增加的字段。
- **docs/04、docs/05、docs/11**：新键；前缀键的写法；发布一个库时写说明。
- **docs/09、docs/23、docs/25**：命令按五段；`search`、`info` 的输出；包的种类；`mcpp add xim:<名字>`。
- **docs/52**：`--agent-skill-doc` 对主题的写法。
- **docs/mcpp-skills**：§4.7 的五处，以及受影响命令的例子。
- **CHANGELOG**：Added（`agent_skill_doc`、`info --fetch`、`info` 的清单一组、`add --when`、不带版本的 `add`、帮助的例子）、Changed（帮助的版式、
  `search` 的拼写与分段、`new` 的分支与输出、`clean` 的输出、xlings 2026.12.5.3）、Fixed（#1043、`info` 不接受搜到的名字、
  `add` 把提供者的包写入依赖表）。
- 中英文同步；cmdline 的 README 与 `docs/api.md` 陈述 0.4.0 的各项。

## 9. 决定与待评审的问题

| 编号 | 事项 | 决定 | 否决的替代及理由 |
|---|---|---|---|
| D1 | 人与 agent 的区分 | 按通道给出形式，不探测调用者 | agent 模式：第二份语义，探测出错时无从发现（沿用 2026-11-27） |
| D2 | 回退 | 样式只是转义，去掉后即纯文本；ASCII，16 色 | 方框与字形：代码页与宽度各需一套回退；真彩色：浅色背景下不可控 |
| D3 | 帮助的分组 | 按作用的对象分五段，`index` 与 `fetch` 归入 Packages | 只把五个包命令另列一段：余下的十二项仍是一段 |
| D4 | 内部工具与少用的选项 | `more` 级，`--help --all` 列出 | 隐藏：`emit surface` 与补全之外无处可见 |
| D5 | 帮助的渲染 | 在 cmdline 里，以版式、样式函数与宽度三个入口 | 在 mcpp 里重写帮助：命令树之外的第二份 |
| D6 | 收尾的一行 | 既有的 `tip:` 与收尾机制，`new`、`add`、`search` 相同 | `Tips:`、`Next:`：同一种行的第二、第三个标签 |
| D7 | 包的拼写 | mcpp 包为点号形式，提供者的包为 `索引:名字` | 维持 `命名空间:名字`：搜到的名字不能用于 `add` |
| D8 | `info` 的卡片（评审确定） | 分级：缺省不取回，载荷在 home 时自动完整，读不到的行由 `tip:` 指向 `--fetch`（§4.5.3） | 缺省即取回：离线不可用，查看一次可能下载数十兆，查询有了写入的副作用；从不取回：指针形式的包永远读不到清单 |
| D9 | 说明的入口（评审确认） | `mcpp info <包> --agent-skill-doc`，经 cmdline 的主题应答 | 新命令 `mcpp doc`：多一个命令；新选项 `--skill-doc`：同一概念的第二个名字；mcpp 在 `answer_flags` 之前自行判断：约定之外的特例，别的程序得不到 |
| D10 | 行数的上限（评审确认） | 推断的 `README.md` 为 100 行；陈述的文件为全文；表的形式以 `lines` 给行数；读者以 `--lines` 覆盖 | `{ path, limit = false }`：一个键兼有数与布尔两种类型，且陈述路径已经表达了「为此而写」 |
| D11 | 键名 | `agent_skill_doc`，与 `--agent-skill-doc` 同词 | `skill`、`readme`：与既有的选项不是同一个词 |
| D12 | 缺省分支 | `main`，git 配置所陈述的优先 | mcpp 的配置键 `[new] branch`：git 的事实有 git 的覆盖位置 |
| D13 | #1043 的提示 | 只给前缀加引号，`mcpp add` 写出同一形式 | 提示给每个子键加引号：n 处改动对一处 |
| D14 | xlings 的绕过 | 按「客户端版本」与「home 的状态」区分，前者删去 | 一律保留：下限之下的分支永不执行，也永不被测试 |
| D15 | 提供者的包怎样加入工程 | `mcpp add xim:<名字>` 写入 `[xlings.workspace]`，`--when <build\|run\|dev>` 对应清单的键 | 另设命令（`mcpp env add`）：同一个动作的第二个入口；只在提示里教人手写：搜到的包不能用一条命令加入 |
| D16 | 终端界面的范围（评审确认） | 版式、对齐、配色与既有的进度区 | 全屏或交互式的选择：第二套语义，管道与 agent 用不上 |
| D17 | `search` 的信息量 | 一个包一行三列，两段带数量，段内按相关性；不加过滤与上限 | 按种类的过滤：同一份数据的第二个入口；条数上限：无声地丢掉结果；列表里加许可与特性：不改变「读哪一个」的决定 |
| D18 | mwrap 在说明里（评审确认） | 一句规范加入口（`mcpp search mwrap` 与仓库地址），细节由 mwrap 自己的说明回答 | 在 mcpp 的说明里写依赖的写法与库的清单：随 mwrap 的发布而过时，且是第二份 |
| D19 | 第二段的名字 | Tools and runtimes | Tools：漏掉被链接的载荷；Environment：与段内的包不是同一个词 |
| D20 | 不提供「没有说明」的写法 | 清单只有三种写法（不写、路径、路径与行数） | `agent_skill_doc = false`：没有读者需要它，多一种类型 |

| D21 | `when` 的选项（评审确定） | `--when <取值>`，与清单的键同词；库的 `--dev`、`--build` 不用于工具 | `--run`：每个取值一个选项；`--workspace-xpkg-when`：前缀重复了参数已经说明的事；两种拼写都接受：一个概念两个拼写 |
| D22 | 不带版本的 `add`（评审确定） | 取最新的版本，写出确切的版本号 | 维持拒绝：三步里多一次抄写；写出范围：清单不再可重现 |
| D23 | 包的说明何时取回（评审确定） | 载荷不在 home 时取回；离线时回退到 home 里的版本并写明 | 也要求 `--fetch`：没有可以先给出的部分，多一步而无所得 |
| D24 | 取回与否的判据 | 按卡片的每一行在哪里（描述符、清单、载荷里的文件），提供者的包从不取回 | 按形式的名字分支：内联形式仍有两行在载荷里，名字不能回答「取回是否有所得」 |
| D25 | 所选的版本 | 写明的 `@<版本>`、所锁的版本、最新的版本，卡片与说明相同；home 只有另一个版本时写明地回退 | 总是最新：工程里读到的不是它使用的版本；无声回退：读者不知道这些行属于哪个版本 |
| D26 | 联网的规则 | 四条规则与逐命令的表（§4.10），进入 SPEC-010 §5 | 逐命令各自规定：同一种情形在两个命令里行为不同 |

待评审的问题：无。实现前须核实的两点见 §10 末尾。

## 10. 自我评审

按九个视角逐项核对，下表是 v1 中的发现与 v2 的处理；其后是 v3 的发现。

| 视角 | 发现 | 处理 |
|---|---|---|
| 架构（机制在引擎，事实在数据） | v1 以 `xim:` 的字样区分两类包；提供者有多个索引（`xim`、`scode`、`local` 等） | 判定取自既有的 `mcppPackage` 数据，拼写写作 `索引:名字`（§4.5.1） |
| 架构（一个机制） | v1 让 mcpp 在 `answer_flags` 之前自行判断 `info <包>` | 改为 cmdline 的主题应答，约定内的一个入口（§4.6.2） |
| 一致性 | v1 有三个收尾标签：`tip:`、`Next`、既有的 `help:` | 成功之后的指向一律 `tip:`，诊断之后仍是 `help:`（§4.4，D6） |
| 一致性 | `search` 的提示教人手写 `[xlings.workspace]`，而库用 `mcpp add` | `add` 对两类包都可用（D15）；并由此发现现状把工具写进依赖表的缺陷 |
| 简洁 | `agent_skill_doc = false` 是 v1 自己引入的第四种写法 | 删去（D20） |
| 用户体验（agent） | v1 没有回答「一个列表该给多少信息」 | 三级披露与每一级的大小（原则 6）；`search` 的三列与理由（§4.5.2） |
| 用户体验（agent） | 说明里没有工程环境，agent 不知道工具可以由工程陈述 | §4.7 第 1 条，并核对了行数的预算 |
| 安全 | v1 只约束路径的文本；载荷里的符号链接可以指向包外 | 解析链接之后须在包内、须为普通文件、有大小的上限（§4.6.1） |
| 安全 | 只有包的说明去掉控制字符；描述符的一句话同样来自第三方 | 原则 8 扩展到索引与载荷的每一段文本 |
| 兼容性 | `add xim:` 的行为改变 | 已有清单的读取不变；此前写出的条目不能构建，不存在依赖它的使用者（§6） |
| 兼容性 | 静态说明「不需要 home 与网络」的保证是否被主题应答打破 | 两种说明的保证分开陈述；不带主题的写法不变（§4.6.2） |
| 跨平台 | `README.md` 在区分大小写的文件系统上可以有多个 | 取 `README.md`，否则按名字的次序（§4.6.1） |
| 跨平台 | 相对路径的分隔符 | 沿用 `shorten_path`，不另写一份（§4.4） |
| 稳定性 | `--fetch` 与构建同时安装同一个载荷 | 经同一条安装路径与锁，`--lock-wait` 生效（§4.5.3） |
| 稳定性 | 说明的 100 行上限下，根说明已满 | 增补以压缩为代价，测试核对上限（§4.7、§7） |
| 测试覆盖 | 主题应答、`add` 对提供者的包、`--run`、链接越界没有断言 | §7 增加四行；三个新选项进入表面台账 |
| 无感升级 | mwrap 的写法曾依赖它的发布日期 | 说明里只留一句规范与入口，不随 mwrap 变化（D18） |

v3 的发现：

| 视角 | 发现 | 处理 |
|---|---|---|
| 规范的引用 | v1、v2 以 SPEC-010 §5 为「`info` 不取回」的依据；该节列举的只读查询是 `env`、`config`、`doctor`、`toolchain list`，不含 `info`；而 `new --list-templates` 是一次会取回包的查询 | 依据改为原则 7（回答是否可分级），并把规则写进该节（§8） |
| 一致性 | v2 的卡片与说明对版本的选择不同（最新的版本对所锁的版本） | 一条规则（D25） |
| 一致性 | v2 的 `add` 以 `--build`、`--run`、`--dev` 兼作工具的 `when`，同一件事两种拼写 | `--when` 一个选项，两类包的选项互不通用并互相指向（D21） |
| 用户体验 | `tip:` 若总是出现，对内联形式与提供者的包是一句没有所得的建议 | 只在有读不到的行时出现，并列出会增加的行（§4.5.3 第 3 条） |
| 用户体验（离线） | v2 的说明在载荷不在时一律拒绝 | 取回；离线时回退到 home 里的版本并写明（§4.6.3） |
| 稳定性 | 为阅读而取回的载荷是否长期占用磁盘 | 不是工程的根，可被 `cache gc` 收集（§4.5.3） |
| 稳定性 | `--fetch` 对提供者的包 | 不取回并以 note 说明，不下载数百兆的载荷 |
| 兼容性 | 工程之内 `info` 所选的版本由最新改为所锁的 | `versions` 一行仍列出最新的版本；§6 陈述 |
| 测试覆盖 | 「离线时不发起任何请求」此前只对构建有断言 | §7 增加逐命令的一行，在拒绝网络的环境里运行 |

未改变的结论：通道决定形式（D1）、样式只是转义（D2）、帮助的五段（D3）、前缀加引号（D13）。

实现前须核实的两点（探针中做，结论记入本文的修订）：

1. 经提供者取回一个 mcpp 包时不安装它的依赖闭包、不运行构建；`new --list-templates` 现用的路径是否如此。不是时，取回改用
   只下载并解包的路径。
2. mcpp 的自举版本读带 `agent_skill_doc` 的依赖时不报告（2026.12.4.1 已实测，自举版本待测）。

## 附录 A：顶层命令的一句话

| 命令 | 现状 | 新 |
|---|---|---|
| `new` | Create a new mcpp package skeleton | Create a package from a template |
| `build` | Build the current package | Build the package |
| `run` | Build + run a binary target (after `--`, args are passed to it) | Build and run a program |
| `test` | Build + run all tests/**/*.cpp (after `--`, args go to each test binary) | Build and run the tests |
| `clean` | Remove target/, or with --stale only what no configuration still uses: fingerprint directories, generated sources, build-program groups | Remove build outputs |
| `search` | Search packages in configured registries | Find packages by keyword |
| `info` | Show one package of the indices: versions, systems, license, features, the add line | Show one package |
| `add` | Add a dependency to mcpp.toml | Add a dependency or a tool |
| `remove` | Remove a dependency from mcpp.toml | Remove a dependency or a tool |
| `update` | Re-resolve dependencies and rewrite mcpp.lock | Update the locked versions |
| `fetch` | Put what the package's build needs in the home; write it to a directory, or take it from one | Download what a build needs |
| `index` | Manage configured package registries | Manage the package indices |
| `why` | Explain how the target / toolchain / runtime / deps / runners / sources / flags were resolved | Show how a build input was resolved |
| `resolve` | Re-resolve the build plan and explain it | Show the resolved build plan |
| `explain` | Explain a code and its remedy: an E code, an MCPP_* diagnostic code or a reason token | Explain an error code or a reason token |
| `pack` | Build + package: a program becomes a self-contained bundle, a library an interface + prebuilt binaries | Package a program or a library |
| `publish` | Publish package to default registry | Publish the package to an index |
| `emit` | Generate a document describing this project (xpkg, sbom, build-database) or mcpp (surface) | Write a description of the project |
| `xpkg` | Inspect / validate xpkg descriptors | Check an xpkg descriptor |
| `toolchain` | Install / list / select / remove C++ toolchains | Install and select toolchains |
| `cache` | Inspect and manage the global build cache | Inspect and collect the build cache |
| `self` | Inspect and manage mcpp itself | Configure and diagnose mcpp |

二级命令按同一规则，例：`self init` — Create or repair the home；`self doctor` — Check the home and report problems；
`self env` — Print the paths and the toolchain in use；`self config` — Show or change the configuration；
`toolchain default` — Set the default toolchain；`index update` — Refresh the indices；`cache gc` — Collect entries to a budget。

## 11. 实现的修订（v4）

### 11.1 与设计不同之处

| 条目 | 设计 | 实现 | 依据 |
|---|---|---|---|
| cmdline 的接口 | `help_text` 与 `example`、`related` | 另有 `help_text_at(path, level)`、`answer_flag` 的 `level` 参数、快照（`snapshot`）的 `group` | 单元测试按路径与级别遍历每一份帮助，核对去掉转义后与无色输出相同；根说明的任务表与帮助的分段按快照比较 |
| 帮助的 `Arguments` 一段 | 命令的帮助列出参数 | 不单列：参数在 `Usage` 一行，取值在选项的值名里 | 40 字符的一句话与例子已说明参数；单列的一段对每个命令只重复一个词 |
| #1043 与 `mcpp.lock`、`config.toml` | 重复定义一律为错误 | 清单的读取拒绝；`mcpp.lock` 以后一次定义为准；`config.toml` 与系统配置以后一次定义为准，并以 warning 给出两处行号 | 锁由 mcpp 写出，较旧的版本可能写出重复的表，下一次解析重写它；默认的 `config.toml` 已有 `[index]`，按文档追加 `[index] auto_refresh = false` 即定义两次，拒绝它会使每一条命令都不能运行（e2e 173 的写法即如此） |
| `add <名>@` | 未陈述 | 用法错误（退出码 2），提示去掉 `@` 取最新版本 | `@` 陈述了版本；读作不带版本会把一个笔误写成最新版本 |
| 规范形式的比较 | 按键的文本 | 冲突的检查按带引号的路径比较：`"a.b"`（一个键）与 `a.b.c`（两层之下的键）不同 | TOML 中两者不冲突；按文本比较会把规范形式本身报为冲突 |
| SPEC-010 §5 的分支 | `mcpp new` 的缺省分支写进 SPEC-010 | 只写进使用文档与说明 | SPEC-010 陈述 home 与网络，分支不属于它 |
| `remove` 的联网 | 刷新过期的索引 | 不联网 | `remove` 只编辑清单，不读索引 |
| 版本列表 | 描述符的版本表 | 不含别名（`latest = { ref = … }`） | 别名指向一个已列出的版本，列出它会被读作第二个版本 |

### 11.2 xlings 的清点（§4.9 第 2 条）

| 位置 | 结论 |
|---|---|
| 安装失败消息中的「两个以上的工程级索引」 | 删去，单元测试改为断言不再出现 |
| `provider/xlings` 的逐项特性检查 | 保留：`unmet()` 已是一处判定；逐项检查保护未被选中的、更旧的提供者（`self doctor` 读到的） |
| CI 注释中的早期版本下限 | 改写为现行下限 |
| Windows 的跨卷安排、两步的修订重装、`coverage-debt.tsv` 中因 xlings 的条目 | 不存在，无改动 |

### 11.3 实现中的发现

1. **GCC 16.1 读取模块的递归在 8 MiB 的栈上溢出。** 帮助与说明的改动加深了 `mcpp.cli` 的接口所导入的图，
   `import mcpp.cli` 的翻译单元以段错误终止（mcpp#1027 UP-11）；栈不设上限时同一编译成功。导入图的深度由接口的导入决定，于是本次
   采用一条代码约定：`.cppm` 在 `module :private;` 之前只写导出的接口与它所需的导入，非导出的声明、实现与只有实现
   用到的导入写在片段之后，实现单元并入片段（AGENTS.md §4，贡献规范）。233 个接口按此改写，18 个实现单元并入；
   `mcpp.cli` 的接口只导入 `std` 与 `mcpplibs.cmdline`。
2. **私有片段的两个单元沿用原文件的边。** 拆分之后接口单元保留片段的导入、实现单元没有边，片段导入一个导入本模块的
   模块时被报为循环依赖。拆分之后重新连接各单元的边（SPEC-019 §5 第 9 条，e2e 1181）。自举版本仍有此缺陷，因而本仓库
   按文件计的导入图须无环：`runtime/launch_env.cpp` 保持为独立的实现单元。
3. **GCC 16.1 读取 BMI 的缺陷。** 改写 `modules/manifest` 的接口之后，导入它的分区与实现单元读 BMI 时报
   `failed to read compiled module cluster: Bad file data`（同一份特化由多个 BMI 携带时的合并）；`build/execute` 的
   私有片段读到隐式析构函数未求值的异常规格，视其为已删除（mcpp#1027 UP-12）。这两处按原样书写，其余接口不受影响。
4. **路径依赖与全局依赖缓存。** cmdline 以路径依赖接入期间，全局依赖缓存给出了一个与本次编译标志不一致的 BMI
   （`CRC mismatch`），`--cache off` 下构建成立；改为版本依赖之后不再出现。

