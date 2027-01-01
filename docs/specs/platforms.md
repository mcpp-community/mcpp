# SPEC-013:平台

| 项 | 值 |
|---|---|
| 规范编号 | SPEC-013 |
| 标题 | 平台:一类目标的可复用配置,其声明、选择、合并、对依赖图的补全、链接与封装、运行器与载体 |
| 状态 | 评审中 v1.24 |
| 版本 | 1.24 |
| 最后修改 | 2027-01-01 |
| 对应实现 | mcpp >= 2026.10.27.1;§10 的执行宿主与 §11 的载体架构 mcpp >= 2026.10.29.1;`runner.hosts`、载体列表、`descriptor_keys` 与 `universal` 的弃用 mcpp >= 2026.10.30.1;§7.5 版本组参与解析、§14 平台系列与 §15.1 系列的锁 mcpp >= 2026.11.7.1;§14 内置平台为确切版本与提示 mcpp >= 2026.11.7.2;v1.7 条款 mcpp >= 2026.11.10.1;v1.10 条款 mcpp >= 2026.11.16.1;v1.11 条款(§14 索引的平台列) mcpp >= 2026.11.17.1;v1.15 条款(§14 系列取本次构建可用的最新版本,§15.1 构建程序的版本条目) mcpp >= 2026.11.19.1;v1.16 条款(§14 平台列未命中的刷新条件) mcpp >= 2026.11.22.1;v1.17 条款(§6 没有平台的行、§7.2 预制形式) mcpp >= 2026.11.23.1;逐条标注;§7.5 根的覆盖与版本组 mcpp >= 2026.12.6.2;§7.5 版本组成员的工具 mcpp 2026.12.12.1 之后的发布;v1.20 条款(§10 `argv0`、执行关系与 `hosts`)mcpp >= 2026.12.20.1;v1.22 条款(§7.2 库包不写平台的层、§9.2 直接链接的依赖陈述、产物名与导出表、§9.3 携带的镜像与剥离、§10 `floor` 回答中的 `provides`)mcpp >= 2026.12.26.1;v1.24 条款(§1.1 `plugin_phases`、§9.3 `{tool:<role>}`、§4.2 宿主图的各层)mcpp >= 2027.1.2.1 |
| 相关设计文档 | `.agents/docs/2026-11-16-ecosystem-gap-supplement-part2-design.md`、`.agents/docs/2026-11-15-ecosystem-gap-supplement-design.md`、`.agents/docs/2026-10-28-platforms-design.md`、`.agents/docs/2026-10-28-platforms-part2-packaging-and-distribution-design.md`、`.agents/docs/2026-10-29-openkal-run-test-pack-design.md` |
| 相关 issue | mcpp#846、mcpp#847、mcpp#848 |
| 相关规范 | [SPEC-002](target-side.md)(目标侧的层)、[SPEC-004](manifest-semantics.md)(条件化形状)、[SPEC-006](toolchain-management.md)(工具链选择)、[SPEC-007](build-plugins.md)(构建程序与协议)、[SPEC-011](concurrency.md)(原子发布)、[SPEC-014](packaging.md)(打包) |
| 使用文档 | [35 —— 平台](../zh/35-platforms.md) |

用语按 RFC 2119:**必须 / 禁止**为强制,**应当**为建议,**可以**为可选。

## 0. 范围与词汇

本规范规定**平台**:一类目标的一份可复用、带版本、可发布的配置。平台由一个包在自己的清单中以
`[platform]` 声明,由引擎选择并合并,其内容进入工具链的决定、依赖图、编译与链接的命令、产物的
命名与封装、运行器与打包。引擎不持有任何一个平台的知识;它提供本规范规定的机制。

| 词 | 含义 |
|---|---|
| 平台包 | 清单含 `[platform]` 段的包 |
| 目标图 | 为 `--target` 构建的包 |
| 宿主图 | 为构建机器构建的程序:构建程序(`build.mcpp`、平台插件)与本机工具 |
| 层 | `kernel-abi`、`c-abi`、`c++-abi`、`compiler-runtime`(SPEC-002) |
| 工具 | 在构建机器上运行的程序(例:`okld`) |
| 封装(seal) | 链接之后、发布之前对产物本身执行的步骤 |
| 运行器 | `mcpp run`、`mcpp test` 执行产物的方式;`runners.<name>` 为命名的设备动作 |
| 载体 | 把依赖加载器的产物与加载器合成为一个本机程序的宿主程序包(M3) |
| 平台陈述 | 一份平台数据(`Statement`):本规范 §1 的全部字段,每个值带来源 |

## 1. `[platform]` 段

一个包的清单含 `[platform]` 段时,该包是平台包。`[platform]` **必须**含 `targets` 或至少一个
`[[platform.provider]]`;否则清单被拒绝。**已实现**

**行与提供者的一般形式(mcpp >= 2026.11.9.1)。** `[[platform.define]]` 定义平台的行,`[[platform.provider]]` 声明
服务行的提供者(SPEC-016 §2、§3、§5);`[platform]` 是服务 `targets` 的提供者,`[platform.hosted]` 是服务宿主三元组的
hosted 提供者,二者为一般形式的简写,照旧可读。服务某身份的 `[[platform.provider]]` 的字段代替平台语句的同名字段。

```toml
[platform]
targets   = ["<triple>", ...]
toolchain = "<spec>"
sysroot   = "<spec>" | { path = "<dir>", provides = [...] }
runner    = ["<prog>", "{}"] | { cmd = [...], host = "same-arch" | "any", hosts = ["<os>-<arch>", ...], exclusive = <bool> }
runners   = { <name> = ["<prog>", ...] }
carrier   = { package = "<spec>", section = "<name>", main = "<file>", hosts = [...], build = "row" } | [ {...}, ... ]
interface = ["<prog>", "{request}"]
descriptor_keys = ["<key>", ...]
plugin    = "build.mcpp"

[platform.layers]   <layer> = <package> | false
[platform.tools]    <name>  = <package> [, published = "xim:<name>@<version>"] | { program = "<name>" }
[platform.build]    cflags / cxxflags / asmflags / ldflags = [...]
[platform.build.'cfg(<predicate>)']   同上
[platform.link]     driver, flags, start, script, inputs, exe, shared, seal
[platform.versions] <package> = "<version>"
[platform.hosted]   targets, toolchain, layers

[[platform.define]]   triple, clang-triple, object-format, family, execution, ...   (SPEC-016 §2.1)
[[platform.provider]] serves, priority, hosts, pairs, toolchain, sysroot, layers, link, hosted, base, execution
[[platform.payload]]  name, aliases, family, serves, hosts, frontend-dir, frontends, builds-for, family-version   (SPEC-016 §5)
```

### 1.1 键

| 键 | 类型 | 语义 |
|---|---|---|
| `targets` | 非空字符串数组 | 平台服务的目标三元组 |
| `toolchain` | 字符串 | 约定的工具链规格(SPEC-006),例 `llvm@23.1.3` |
| `sysroot` | 字符串或 `{ path, provides }` | 预构建的目标基,写法同 `[target.<triple>].sysroot`;`path` 相对于平台包 |
| `runner` | 字符串数组或表 | §10 |
| `runners` | `<name> = [argv]` | 命名的设备动作,每个 argv 非空 |
| `carrier` | 表或表的数组 | §11;每项的 `package`、`section`、`main` 三键都**必须**给出;`hosts` 为该项服务的 `<os>-<arch>`(省略:服务每一对);`build` 为载体程序的构建模型,缺省 `"row"`(每个 `<os>-<arch>` 一个程序,经平台的 hosted 安排构建),本 mcpp 不认识的模型的项被跳过并警告。**mcpp >= 2026.10.30.1**;更早的 mcpp 读到数组即拒绝,写数组的平台**必须**声明相应的 `mcpp` 下限 |
| `interface` | 字符串数组 | 为本机程序生成映像库的接口的程序(SPEC-014 §6.1)及其词,其中一个为 `{request}`,即请求文件的路径。该程序在 `tools` 中指明时只为库的打包构建(mcpp >= 2026.12.26.1) |
| `descriptor_keys` | 非空字符串数组 | 平台目标读取描述符的哪些按平台块及其顺序(第一个存在的块被读取),取值为 `linux`、`macosx`、`windows`、`android`、`ios`、`emscripten`、`openkal`、`none`;未声明时为目标行自己的键(§14)。**mcpp >= 2026.10.30.1** |
| `plugin` | 字符串 | 只能为 `"build.mcpp"`:平台包自身的构建程序(SPEC-007)在平台阶段运行(§12);其他值拒绝 |
| `plugin_phases` | 非空字符串数组 | `plugin` 运行的阶段,取值为 `build`、`pack`(§12.1);未声明时每次构建都运行。没有 `plugin` 时拒绝,未知的阶段拒绝并写出全部阶段。**mcpp >= 2027.1.2.1** |
| `universal` | 布尔 | 已弃用,不起作用(docs/51 的 `platform-universal`):打包的腿只是命令命名的目标(SPEC-014 §1.4);读到时写出提示。**mcpp >= 2026.10.30.1** |
| `layers` | 表 | §7.2;键只能是 §0 的四个层名 |
| `tools` | 表 | §7.3 |
| `build` | 表 | 四个标志列表,以及键形如 `cfg(...)` 的子表(同四个键) |
| `link` | 表 | §9 |
| `versions` | `<package> = "<version>"` | 版本组(§7.5) |
| `hosted` | 表 | 宿主三元组选用本平台时适用的部分(§3.4);键只能是 `targets`、`toolchain`、`layers` |

**包引用。** `layers`、`tools`、`carrier.package` 与选择平台的值都是包引用:字符串
`"[<namespace>.]<name>@<version>"`,或表。表的键为 `name`、`version`、`path`、`git` 与
`rev` / `tag` / `branch` 之一、`features`、`default-features`;**必须**恰好给出 `version`、`path`、
`git` 之一;`version` 与 `name` 同时出现;`path` 相对于写它的文件;`git` 的引用同时给出 `name`;`path` 的引用**可以**
省略 `name`,此时由该目录中包自己的清单命名。`false` 只在 `layers` 中有效;`{ program = "<name>" }` 只在
`tools` 中有效,且不带其他键。`tools` 中的表另可带 `published = "xim:<name>@<version>"`:该工具发布的成品(§4.3);
它的值**必须**是生态载荷的写法,`tools` 以外的 `published` **必须**拒绝(mcpp >= 2027.1.2.1)。**已实现**

**argv 约定。** argv 中的 `{}` 为产物;程序以名字书写,按"图中为本机构建的程序 → 声明的载荷 →
`PATH`"查找。**已实现**

**错误。** 类型错误是拒绝,消息写出键;`[platform]` 与 `[platform.hosted]`、`[platform.link]` 等子表中
引擎不认识的键记为警告(`--strict` 下拒绝),使为更新的引擎写的平台包仍能被读取;平台包以
`[package] mcpp = ">=<release>"` 声明下限(SPEC-007 R9.8)。**已实现**

### 1.2 只能声明的键与可由代码陈述的键

`targets`、`toolchain`、`sysroot`、`layers`、`tools`、`carrier`、`versions`、`hosted` 在解析工具链与依赖图
时需要,那时没有构建程序可以运行,因此**只能**在清单中声明。`build`、`link`、`runner`、`runners` **可以**
由平台插件或构建程序陈述(§12)。**已实现**

## 2. 三种写法与层次

同一组字段有三种同义的写法,解析为同一结构,每个值带来源:

| 写法 | 位置 | 层次 |
|---|---|---|
| 约定 | 平台包的 `[platform]` | Platform |
| 陈述 | 平台插件与构建程序的协议 17 指令(§12) | Program |
| 覆盖 | `config.toml` 的 `[target.<selector>]`、`[host]` | Config |
| 覆盖 | 工程 `mcpp.toml` 的 `[target.<selector>]`、`[host]` | Manifest |
| 覆盖 | 环境变量 `MCPP_TARGET_<T>_PLATFORM`、`MCPP_TARGET_<T>_RUNNER`、`MCPP_HOST_PLATFORM` | Env |
| 覆盖 | `--platform`、`--host-platform` | Flag |

层次按 Platform < Program < Config < Manifest < Env < Flag 排列,后者按字段替换前者(§6)。另有两个
来源:`built-in`(目标表或宿主约定)与 `graph`(依赖图中的包已经提供,§7.2)。**已实现**

`[target.<selector>]` 中与平台对应的键为 `platform`、`layers`、`tools`、`carrier`、`link`,以及表原有的
`runner`、`runners`、`toolchain`、`sysroot`;`[host]` 只接受 `platform`。覆盖的键名与 `[platform]` 相同。
`<T>` 为三元组大写、非字母数字字符改为 `_` 的形式(例:`MCPP_TARGET_X86_64_OPENKAL_PLATFORM`)。**已实现**

## 3. 目标图的选择

### 3.1 顺序

目标图的平台由第一个给出答案的来源决定:

1. `--platform <值>`,即本次调用的 `MCPP_PLATFORM`;
2. `MCPP_TARGET_<T>_PLATFORM`;
3. 工程的 `[target.<selector>] platform`(工作空间层先于根包,§13);
4. `config.toml` 的 `[target.<selector>] platform`;
5. 目标表的平台列(§14):引擎的内置表,内置表没有答案时为索引(v1.11);
6. 无:宿主目标的内置约定,或无平台。

第 3、4 步在命中的表中取具体程度最高者(SPEC-004 §3.1.1)。**已实现**

所求的三元组尚无任何行定义时(由平台定义的行),第 3、4 步的选择器按三元组的字面成分求值:
`<arch>-<os>[-<env>]` 的 `arch`、`os`、`env`;族、目标格式等由行给出的成分在行被定义之前不匹配。
于是 `[target.'cfg(any(os = "netbsd", os = "openbsd"))'] platform` 为它所定义的各行指名平台,与逐行写出
三元组等价。**已实现**(mcpp >= 2026.11.17.1)

平台被选定之前,选择器可用的是三元组所写的成分(`arch`、`os`、`env`)与族。层(`c-abi`、`c++-abi`、
`kernel-abi`、`compiler-runtime`)由被选定的平台陈述,因此以层为条件的 `platform` 只对行自身的数据已
陈述该层的行成立:实测 `cfg(c-abi = "musl")` 为 `x86_64-linux-musl` 选定了平台,而没有为
`x86_64-macos-musl` 选定,后者取了引擎的默认值。工程的 `[target.'cfg(...)'] platform` 的选择器指名层时,
mcpp **必须**给出警告(`manifest/platform-selector`),并指出按三元组的成分书写(`cfg(env = "musl")`)。
**已实现**(mcpp >= 2026.11.17.2)

### 3.2 值

| 值 | 含义 |
|---|---|
| `none` | 不使用平台 |
| `"<name>@<约束>"`、包引用表 | 一个平台包,按普通依赖解析、获取与锁定;约束为版本或 SemVer 范围(`^0.24`),范围即一个平台系列(§14) |
| `path:<dir>`,或写成路径的值(以 `/`、`./`、`../`、`~` 开头,Windows 盘符,或含路径分隔符且不含 `@`) | 一个目录中的平台包;命令行与环境变量中的相对路径相对于 mcpp 的启动目录 |

一个目录的清单不可读时,选择**必须**以该清单的错误失败。**已实现**

### 3.3 `platform` 的位置限制

`platform` **禁止**写在询问平台的选择器下(`[target.'cfg(platform = "...")'] platform`),因为该选择器的
答案由 `platform` 决定;清单被拒绝,消息给出可用的选择器(三元组,或 `os`、`arch`、`env` 的 `cfg`)。
**已实现**

### 3.4 宿主三元组选用平台

被选中的平台不服务所求目标时:

- 目标在 `targets` 中:适用整个平台。
- 目标是宿主三元组,平台有 `[platform.hosted]`,且 `hosted.targets` 未写或含该三元组:只适用
  `hosted` 的 `toolchain` 与 `layers`,以及 `versions`;报告与 JSON 标为 `hosted`。
- `hosted.targets` 不含该三元组:拒绝(`platform-target-unserved`),消息列出 `hosted.targets`,并在其中
  有同系统同架构的三元组时给出改用它的命令。
- 平台无 `[platform.hosted]`:拒绝(`platform-target-unserved`),消息列出 `targets`。

**已实现**

## 4. 宿主图的平台

### 4.1 选择

宿主图的平台由第一个给出答案的来源决定:`--host-platform` / `MCPP_HOST_PLATFORM`;工程的 `[host] platform`;
`config.toml` 的 `[host] platform`;否则宿主约定。选择只在最外层的准备中进行。**已实现**

在自己启动映像的系统上(§4.3),宿主约定是本机那一行(`<arch>-openkal`)的平台:构建以该行为目标时是它所用的平台,否则由
同样的陈述为该行选出。这样的系统没有本机程序可以构建。**mcpp >= 2027.1.2.1**

### 4.2 模型

宿主图选用平台 P 时,构建程序与其库编译为 `<本机架构>-<P 的目标>` 的产物(P 的 `targets` 中与本机架构
相同的那个三元组),由 P 的运行器运行;构建程序的身份含 P 的身份。报告多一行
`Host platform <name> <version> (<来源>): build programs are <triple> images run by <runner>`。**已实现**

**宿主图的每一层用同一个平台。** P 以 `sysroot` 陈述其 C 库与 C++ 运行时的预制形式时,构建程序的图中依赖包的构建
程序同样编译为 P 的产物,直到最后一层。构建程序的图中:

1. P 只以数据出现:编译、链接、封装与层取自它的清单,它的 `plugin` **禁止**在该图中运行(§12.1);
2. C 库与 C++ 运行时取 P 的 `sysroot`,**禁止**从源码编译它们。

因此平台不向构建程序的图中加入构建程序,层次只来自包的依赖,因而有限。P 没有预制形式时,嵌套层按宿主约定构建:
从源码构建的层在每一层都需要自身的构建程序。平台应当以清单陈述构建它的映像所需的全部,封装步骤包括在内
(§9.3 的 `{tool:<role>}`)。工具的子构建不在构建程序的图中(§4.3)。**mcpp >= 2027.1.2.1**(e2e 1228)

### 4.3 自举边界

一个平台的 `tools` 与运行器所需的程序,在任何图中都**必须**按宿主约定得到:运行器不能由它自己运行。有本机约定的
宿主按其约定构建它,或取预构建的包。嵌套的准备(工具的子构建、宿主目标的子构建、构建程序图)不选择平台,除非调用者
为它指定。因此不形成循环:P 的工具属于原生宿主图,构建程序属于 P 的宿主图。**已实现**

**自己启动映像的系统**(mcpp >= 2027.1.2.1)。mcpp 本身是系统启动的映像(不经装载器)时,本机是
`<arch>-openkal`;这一判断只在一处(`host_triple()`),其余按它读。在这样的系统上:缺省工具链是数据(`openkal-*`
宿主的 `[[default]]`);平台的 `tools` 取发布的成品,**禁止**在本机构建(生成映像的工具是映像时,构建它需要先有
它):工具的条目带 `published` 时,该 xim 包是本次构建声明的载荷,与 `[xlings]` 声明的载荷同一身份、同一锁与离线
行为,程序在其中按声明载荷的程序查找;没有成品也未在本机找到时以 `platform-tool-absent` 拒绝,指名 `published`
与 `{ program = "<名字>" }`。其他宿主按其约定构建工具,不读 `published`(单元测试
`PlatformSelect/AToolsPublishedProgramIsChosenByTheHost`,e2e 1231)。本机架构的 openkal 产物、测试程序与构建
程序由系统直接启动,平台与行陈述的运行器不使用,工程、本机与环境陈述的运行器仍然使用;`mcpp pack` 的包在其他系统上启动,
仍以平台的运行器写出启动方式。

在这样的系统上还有(mcpp >= 2027.1.2.1):

- 未陈述目标的构建以 `<arch>-openkal` 为目标,与写出 `--target` 相同;编译器的缺省目标是它被移植自的系统,因此**必须**告诉它。
- 源码包取条目中 mcpp 所读的那张表(`linux`)的发布:源码包的条目列出可以构建它的系统,不列出 openkal。工具与工具链只取
  `xpm.openkal` 的发布。
- 依赖的工具(`tools = [...]`)与构建程序相同,以宿主图的平台构建为映像,C 库与 C++ 运行时取平台的预制形式。
- 声明载荷的程序取它登记的映像,不取 `bin/` 中为其他系统准备的启动脚本。
- 环境不绑定 C 运行时(`glibc@…`),家目录不安装 `okrun`、`patchelf` 与 `ninja`。

在这样的系统上,mcpp 自己写出的命令行(构建图的规则、脱离执行的代码生成、标准库模块与链接探测)**禁止**经 shell
启动:规则按不经 shell 的形式写出(与 Windows 相同),命令按引号规则(单引号、双引号、反斜杠;不展开)分成单词后直接
启动,程序按 `PATH` 查找;引号外出现 shell 运算符(`| & ; < > ( )` 或换行)或引号未闭合时,该命令按失败报告并指出
命令与原因。清单与脚本中作者写的命令(钩子、环境脚本)仍由 shell 解释。**已实现**:判断与命令形式以单元测试和
e2e 1232(一次不经 shell 的完整构建)验证;整体以网页中的系统(openkal-web)验证:新的家目录中构建、运行与测试一个使用
`import std`、构建程序与依赖工具的工程,没有取得任何其他系统的程序。

**缺省目标跟随环境**(mcpp >= 2027.1.2.1)。环境声明取包的平台顺序(xpkg §4.10):工程的 `xlings.toml`、
`XLINGS_HOME`(缺省 `~/.xlings`)中 `XLINGS_ACTIVE_SUBOS` 所指环境、Luban 系统,就近者决定,这里无法启动的平台略去。
顺序的第一个是某个缺省目标数据行的 `when` 时(引擎的 `[[default]] of = "target"`,现有一行:`openkal` 对应
`<arch>-openkal`),未陈述目标的构建**必须**以它为目标:没有 `--target`、清单的 `[build] target`、配置的
`default_target`,也没有决定目标的工具链。本机行、`[toolchain]` 或 `--toolchain` 陈述的工具链自带目标、或与该目标行的
工具链不同族时决定目标,构建留在本机。`Target` 行**必须**说明来源(`the environment's order: openkal, linux`)。
构建记录包含该顺序:声明改变即重新解析,`mcpp run` 与 `mcpp test` 不以记录重放这样的构建;该目标不写入机器配置。
宿主工具与构建程序仍按宿主构建。**已实现**(单元测试 `HostSystem/TheDefaultTargetOfAnEnvironment`,e2e 1234)。

**映像旁的启动器**(mcpp >= 2027.1.2.1)。环境顺序的第一个平台按上一段的数据行对应本次构建的目标、宿主向
`uname` 自报系统且不自行启动映像、平台的运行器程序以名称陈述时,构建**必须**在产物目录中每个程序的映像旁写出
去掉后缀的启动器(`hello.oke` 旁的 `hello`)。其内容是 `mcpp pack` 的 POSIX 启动器(SPEC-014 §4.3):经平台的
运行器启动同一目录的映像,运行器按名称在 `PATH` 上查找,不含本次构建的任何路径。产物仍是映像:打包的是映像;
启动器是产物记录中独立的一项,随 `mcpp clean` 删除,不再生成时移除;`mcpp run` 与 `mcpp test` 不使用它。Windows
宿主上**不写**启动器:SPEC-014 §4.2 不生成 `.cmd`,而 Windows 启动器是一个以启动事实为常量构建的程序,为它在每次
首次构建中多构建一个程序并不值得;映像由 `mcpp run` 启动。运行器程序以路径陈述时不写启动器,并报告。
**已实现**(单元测试 `PackDistribution/ALauncherBesideItsImageRunsIt`,e2e 1235)。

## 5. `cfg(platform = ...)`

`cfg()` 谓词增加键 `platform`。它匹配所选平台的名字(平台包短名去掉结尾的 `-platform`,`openkal-platform`
的名字是 `openkal`)或平台包的完整短名。它在具体程度中计一个分量,与 `arch`、`env` 相同,低于 `os`(计
`os` 与族两个分量)与三元组;`all(...)` 中的分量相加(SPEC-004 §3.1.1)。无平台时,`cfg(platform = ...)`
不匹配。**已实现**

## 6. 合并

一个图的平台陈述按"平台 → 平台插件与构建程序 → `config.toml` → 工程 → 环境变量"的顺序合并;每一层只改
它写出的字段:

| 字段 | 规则 |
|---|---|
| `build` 的四个列表、`link.flags` | 拼接,平台的在前;使用者只能追加,不能删除平台的约定 |
| `build` 的 `cfg(...)` 子表 | 追加 |
| `link.inputs`、`link.seal` | 整体替换 |
| `layers`、`tools`、`versions` | 按键替换 |
| `runner`、`runners` 的每个名字 | `cmd`、`requires` 与 `enabled` 是一条陈述,随 `cmd` 一起替换,未写的 `enabled` 为真;`host`、`hosts`、`exclusive`、`longlived`、`built-as` 各自独立替换。只写 argv 的覆盖保留平台的 `host` 与 `exclusive`;覆盖层(本机配置、工程)不含 `cmd` 的表只改它写出的键(v1.10) |
| 其余 | 按字段替换 |

**没有平台的行同样合并(v1.17,mcpp >= 2026.11.23.1)。** 未选平台包的行有一份空的平台陈述,`config.toml` 与工程的
`[target.<selector>]` 按上表并入其中,§7.2、§7.3 的补全照常进行;读取字段的步骤(链接规划、标志、后端)读字段本身,
只有含义来自平台包的步骤(平台包的身份、版本组、平台插件)以选定了平台包为前提。此前这些键在没有平台的行上被接受而
不起作用。`carrier` 是平台映像的形式(§11),在没有平台的行上以警告报告(`platform/carrier`)而不使构建失败。

`MCPP_TARGET_<T>_RUNNER` 以空白分隔的 argv 替换 `runner.cmd`;值为 `none` 时清除运行器。**已实现**
`MCPP_TARGET_<T>_RUNNER_ENABLED` 为 `true`(`1`)或 `false`(`0`)时设定缺省运行器的 `enabled`,位于全部层之上(v1.10)。

## 7. 依赖图的补全

### 7.1 平台包是根的依赖

被选中的平台包作为根的第一个依赖进入依赖图,按普通包解析、获取、缓存与锁定;其库目标可被 `import`。
无 `plugin` 且无源文件的平台包不编译。被选中的包没有 `[platform]` 段时拒绝(`platform-not-a-platform`)。
**已实现**

### 7.2 层

第一轮遍历之后,对 `layers` 中的每一层:

1. 值为 `false`:平台不为该层提供包;报告为 `none`。值为预制形式(`"<索引>:<名>@<版本>"`,或不带 `mcpp.toml` 的
   `{ path }`)时不加入依赖图,由目标侧决定与接线(SPEC-002 §3.9;v1.17)。
2. 图中已有包以 `provides` 提供该层:平台让位;该包由平台加入时报告为 `platform`,否则为 `graph`。
   判断读 `provides`,不比较包名。
3. 否则:该包作为根的依赖加入(来源 `the platform's <layer>`),一个包提供的多层只加入一次。

平台为本次构建加入的层的包**禁止**写入 `mcpp pack` 为库包写出的依赖(SPEC-014 §4.8):使用方的平台加入它自己的,
一层只有一个供给者(mcpp >= 2026.12.26.1)。

加入的包再次遍历;补全最多进行三轮。一个包提供多个层时,关闭其中一层不移除该包:例如 `c++-abi = false`
而 `compiler-runtime` 仍由同一包提供时,该包的 `provides` 使 `c++-abi` 由图提供。**已实现**

### 7.3 工具

`tools` 中的每个包引用作为根的构建依赖加入,带 `tools = [<names>]`,为本机构建;同一包的多个工具只构建一次。
根已经以构建依赖请求同名工具时让位;`{ program = "<name>" }` 不构建,在声明的载荷与 `PATH` 中查找。
**已实现**

一行所带的工具(mcpp >= 2026.11.13.1):`base = "none"` 的提供者所服务的身份只带其自身 `link` 的 `inputs`、`seal` 与 `runner`
以第一个词指名的工具;其余身份带全部工具,只由 `base = "none"` 的提供者指名、且该身份自身约定不指名的工具除外。
一行的工具因此不为另一行构建。**已实现**

### 7.4 工作空间成员

工作空间的计划中,平台加入的层的包同时成为每个被选中成员的依赖边,使成员的链接闭包含有这些层。**已实现**

### 7.5 版本组

版本组是解析的约束(mcpp >= 2026.11.7.1)。平台包是目标图解析的第一个包;读到它之后,图中对 `versions` 所列的包、
以版本发出的每个请求,在请求的约束容许组中版本时解析为组中版本,不容许时拒绝(`platform-version-group`),消息写出
该包、请求的约束与请求者、版本组及其版本,以及两条出路:选择携带所需版本的平台版本,或在请求处容许组中版本
(`<包> = "^<版本>"`)。索引中有更新的补丁时,结果仍是组中版本。只为本机构建的包(工具)与以 `path`、`git` 取得的包
不受版本组约束;版本组成员的工具的构建例外(见本节末)。

解析之后的检查保留为断言:在每一轮补全之前与最后一轮之后,图中 `versions` 所列的包都是组中版本。早于 2026.11.7.1
的引擎只做这一检查;对一个以兼容范围互相依赖、且整组一次发布到索引的家族,两者的结果相同。**已实现**

版本组对一个成员的约束是该请求的约束,**必须**进入解析表的记录与此后的每一次合并(mcpp >= 2026.11.19.1,mcpp#956)。
同一个包的全部请求由一个它们都容许的版本满足:构建程序的请求 `>=1.0, <2.0` 与版本组的 `=1.1.0` 给出 1.1.0,
与两者到达的先后无关;先到达的请求已取得更新的版本时,它被替换并输出一行 `Merged`。没有这样的版本时拒绝,
消息列出每一个请求及其请求者,版本组的约束以平台包的名字列出。始终没有进入目标图的包仍不受约束。
此前改写后的约束不进入合并:构建程序的请求先取得区间内最新的版本,平台的层随后到达,合并认为已有版本满足
双方书写的范围而保留它,解析之后的检查再拒绝一个解析器自己选出的版本。**已实现**

构建程序的依赖图在宿主平台之下构建时(§6),以宿主平台的版本组约束自己的请求(mcpp >= 2027.1.2.1)。它沿用发出构建的图所取的
版本(SPEC-004 §12),版本组点名的包除外:发出构建的图不以版本组约束构建程序的请求,可能已取得索引中更新的版本,该版本
不是任何包的请求,**禁止**据此拒绝构建。

根的 `override = true`(SPEC-004 §12:根的依赖表、`[workspace.dependencies]` 与本次构建选中的成员的依赖表)是
工程对一个包的选择,版本组给出的是默认:组对该包的每一个请求(根自己的与它所回答的依赖的请求)让位于覆盖,
解析之后的检查接受覆盖所选的版本;组中的版本以一条 warning(`dependency/override-group`)写出一次,覆盖所选
即组中版本时没有这一行(mcpp >= 2026.12.6.2,mcpp#1045)。工具自己的构建以工具所在的包为根:其中的覆盖是该包
作者的选择,不向使用平台的工程写出(mcpp >= 2026.12.26.1)。此前根自己的请求得到这条 warning,依赖的请求或
解析之后的检查却拒绝同一个声明。**已实现**

版本组成员的工具以版本组构建(mcpp 2026.12.12.1 之后的发布)。`versions` 所列的包与组中其他成员一起发布、一起测试,
它的工具(`[platform.tools]` 与构建依赖的 `tools`)也是;工具的子构建因此以发出它的构建的版本组约束自己的请求,
与目标图相同,版本组进入工具在存储中的键。此前子构建独立解析:组发布之后才进入索引的成员补丁(它的范围容许)
进入了一个更早的组的工具,而这个组从未与它一起构建。实测:openkal 0.26.3 发布后,openkal-platform 0.32.4 的
`okld`(openkal-tools 0.7.4)以它构建,其 openkal-run 为接口表计算的完美哈希对 0.26.3 的名字无解,这个组与
mcpp 默认平台的每个 ok 镜像在存储中没有该工具的机器上都失败。不是组成员的包的工具不与目标链接,仍不受约束。
**已实现**

### 7.6 多版本改名的边界

两个版本的同一个包以改名并存只改 C++ 模块名。导出头文件目录的包与以 `provides` 提供 `mcpp:` 层的包
**禁止**以改名并存:两个版本同时被请求时拒绝,消息列出两个请求者,有平台时另给出换平台版本的出路。
**已实现**

## 8. 工具链

平台的 `toolchain` 位于目标表钉住的工具链的位置:它替换默认值,**禁止**替换工程或本机为该目标写出的工具链
(`[target.<selector>] toolchain`、`[toolchain]`、`--toolchain`)。图中提供 `kernel-abi` 的包不取消平台的
工具链。工具链报告行说明它是平台的,以及它替换了哪个默认值与覆盖它的键。**已实现**

平台写 `sysroot` 时,目标基在依赖图存在之前决定;平台包不在本地时,第一遍准备获取它,第二遍以它的
`sysroot` 重新决定目标基。**已实现**

## 9. 编译、链接、命名与封装

### 9.1 编译

平台陈述的 `build` 标志进入目标图每个翻译单元的命令行(`cflags` 给 C,`cxxflags` 给 C++,`asmflags` 给汇编,
`ldflags` 给链接,`driver = "lld"` 时位于 `link.flags` 之后、直接给 `ld.lld`),`cfg(...)` 子表按目标求值后追加在无条件的标志之后。**已实现**

### 9.2 链接

| 键 | 语义 |
|---|---|
| `driver` | `"compiler"`(编译器驱动链接,缺省)或 `"lld"`(`ld.lld` 直接链接) |
| `flags` | `driver = "lld"` 时给 `ld.lld` 的参数,位于其他链接参数之前;`driver = "compiler"` 时不交给任何程序,构建**必须**给出警告并指名 `[platform.build] ldflags`(v1.7) |
| `start` | 入口符号(SPEC-004 §14);入口未定义是链接错误 |
| `script` | 平台包中的链接脚本,以 `-T` 给出 |
| `inputs` | `{ file = "<包内路径>" }`,或 `{ from = [argv], as = "<文件名>" }`:运行程序,把其标准输出保存为 `as`;以 `.S`、`.s` 结尾时先汇编,否则原样参与链接 |
| `exe` | 可执行产物的名字模式,**必须**以 `{name}` 开头 |
| `shared` | 共享产物的名字模式,`{name}` 恰好一次,不含目录 |
| `seal` | 封装步骤,每步一个 argv(§9.3) |

`driver = "compiler"` 在每一行生效,包括行本身以 `link-emulation` 直接调用 `ld.lld` 的裸机行(mcpp >= 2026.11.9.1)。
平台的 `exe`、`shared` 中 `{name}` 之后的部分是平台的格式:构建程序的 `artifact-name` 改变它时被报告,平台的模式保留;
项目与本机的陈述照常生效(mcpp >= 2026.11.9.1)。

`driver = "lld"` 时依赖的链接陈述与驱动链接时一样进入 `ld.lld` 的命令行(mcpp >= 2026.12.26.1):`[build] ldflags`
(其中 `-Wl,a,b` 写作它携带的词,`-Xlinker` 省去)、`link_library_dirs` 与 `libraries`;链接器不写运行时搜索路径。
`libraries` 中不含路径的名称与依赖图、平台、根包陈述的 `-l<名>`,在依赖图或 `ldflags` 陈述的目录(`-L` 与 `--library-path`
的各种写法)中有对应的库、或由本次构建的动作产生时写入。其余的指系统的库,这样链接的产物没有系统库(mcpp >= 2027.1.2.1):

- 目标的 C 库**包含**的名称已被回应,命令行不写任何词。C 库包含哪些名称是数据:引擎表中 C 库接口的 `link-names`
  (musl:`c`、`m`、`rt`、`pthread`、`crypt`、`util`、`xnet`、`resolv`、`dl`),加上 `c-abi` 供给者以顶层表
  `[c-abi-link] names` 陈述的名称。只有声明 `provides = ["mcpp:c-abi=<名>"]` 的包**可以**写 `[c-abi-link]`;该表是顶层表,
  旧版本忽略它。
- 依赖图中某个包的库目标以该名命名时,由图回应。
- 其余名称使构建在链接**之前**被拒绝,诊断**必须**指名陈述该名称的包(或平台)与目标,并给出两条出路:依赖提供它的包,或
  只在有它的系统上陈述它(`[target.'cfg(not(os = "<os>"))'.build]`),理由码 `library-not-at-hand`。原生目标与
  `driver = "compiler"` 的链接不受本条约束。
依赖、根包与平台的链接陈述中编译器驱动的词按下列规则处理(mcpp >= 2027.1.2.1;单元测试
`DirectLink/ADriversWordsAreLeftOutOrRefused`,e2e 1233);`-Wl,` 与 `-Xlinker` 携带的词是链接器的词,原样写入。

- 链接器有对应写法的按对应写法写入:`-Wl,` 展开;`-pthread` 写作 `-lpthread`,按上述名称回应;`-rdynamic` 写作
  `--export-dynamic`。
- 只指挥驱动或其编译器、对这个链接没有要求的词**不写入**链接命令:`-fuse-ld=`、`-flto*`、位置无关(`-fPIC`、`-fpic`、
  `-fPIE`、`-fpie`)、`-fno-*`、`-fstack-*`、`-fvisibility*`、`-ffunction-sections`、`-fdata-sections`、`-fexceptions`、
  `-march=`、`-mcpu=`、`-mtune=`、`-mabi=`、`-mfpu=`、`-mfloat-abi=`、`-msse*`、`-mavx*`、`-std=`、`-stdlib=`、
  `-pipe`、`-nostdinc`,以及 `-Wl,`、`-Wa,`、`-Wp,` 之外的 `-W<警告>`。
- 要求一个库、一个运行时或一种链接形式、而链接器单独启动时无法给出的词(`-fopenmp`、`-fopenacc`、`-fsanitize*`、
  `-fprofile*`、`-fcoverage*`、`-static-pie`、`-nostdlib++`、`-nodefaultlibs`、`-nostartfiles`、`-static-lib*`、
  `-shared-lib*`、`-rtlib=`、`-unwindlib=`、`-framework`、`-mwindows`、`-mconsole`、`-municode`、`-mthreads`、`-m32`、
  `-m64`、`-mx32`、`-target`、`--target=`,以及交给链接不启动的程序的 `-Wa,`、`-Wp,`)使构建在链接**之前**被拒绝,
  诊断指名陈述它的包与目标,理由码 `driver-word-in-link`。

同一构建中的共享库以文件写入命令行,不写作 `-l<名>`:`-l` 查找的是 ELF 系统的文件名。

`shared` 决定共享产物的名字,也是它被需要时的名字。目标写的是 ELF 形式的 `soname`(`lib<名>.so`、`lib<名>.so.<版本>`)
而 `shared` 以其他后缀命名时,该键不使用,产物以自己的名字被需要,构建给出警告(`build/soname`),指名该键与所用的
名字(mcpp >= 2026.12.26.1)。

平台的编译约定为 `-fvisibility=hidden` 时,ELF 共享产物的导出表由本包的目标文件生成(版本脚本),与 MSVC ABI 上由
目标文件生成 `.def` 相同(mcpp >= 2026.12.26.1)。产物的链接参数指名版本脚本(`--version-script`)时,导出表由该脚本
陈述,引擎**禁止**另行生成(匿名的版本脚本与版本节点并用时链接器拒绝):

- 本包的目标文件中有缺省可见性的定义(库自己的标注)时,只有这些定义是候选;否则本包每个全局与弱定义都是候选;
- `[targets.<名>] exports` 的模式收窄候选;没有模式时,C++ 运行时的名字(`std`、ABI 命名空间、可替换的分配函数)与
  编译器的辅助名字不导出;
- 模块的初始化函数总是导出;
- 被导出的隐藏定义在链接读取的目标文件副本中改为 protected;其他包的目标文件原样链接,其名字不导出。

LTO 下这些包以 `-fno-lto` 编译,并以 `build/lto` 降级说明写出。

`driver = "lld"` 时引擎在编译器旁依次查找 `ld.lld`、`lld`、`lld-link`(Windows 载荷只带 `lld-link`);都没有时拒绝
(`lld-required-absent`),消息写出平台的工具链。程序名不是 `ld.lld` 时引擎加 `-flavor gnu`。链接或封装命名的程序既非图中为本机构建、也不在本机可找到时拒绝
(`platform-tool-absent`),消息写出负责构建它的包,或写出 `[target.'cfg(platform = "<name>")'.tools]` 的写法。
**已实现**

### 9.3 封装

步骤中的 `{tool:<role>}` 是目标工具链的一个程序,以其角色指名:`cc`、`cxx`、`ld`、`ar`、`rc`、`as`、`mt`
(`mcpp::tool()` 的角色,SPEC-007 R9.3),以及二进制工具 `ranlib`、`nm`、`objcopy`、`strip`(`[toolchain] tools` 的
角色);`llvm-ar`、`llvm-ranlib`、`llvm-nm`、`llvm-objcopy`、`llvm-strip` 是 LLVM 工具链的那个二进制工具,其他工具链
没有。清单中其他名字**必须**被拒绝并写出全部角色;工具链没有所指名的程序而本次构建有链接时,**必须**在链接之前以
`platform-tool-absent` 拒绝。它在构建开始前解析为程序的路径,因此与链接边的其他词一样参与重新链接。需要工具链自身
程序的步骤因此可以只以数据陈述,与由平台插件陈述时产出相同的字节(e2e 1226)。**mcpp >= 2027.1.2.1**

`seal` 的步骤在链接器写出的临时产物上依次执行,`{}` 为该临时产物;参数 `{needed}` 展开为该产物所需的共享产物,
每个一个参数,当它前面的参数是取值的选项(以 `-` 开头、不含 `=` 与 `{}`)时,该选项在每个产物前重复,
不需要任何共享产物时二者都省略。全部步骤成功后产物原子发布(SPEC-011 §3);任一步失败则不发布,保留上一次
发布的产物,错误给出该步的 argv 与输出。步骤属于链接边的命令行,改变步骤即重新链接。**已实现**

`{needed}` 除本次构建的共享产物外,还包括依赖包携带的共享镜像:包的链接陈述所指名、文件名以 `shared` 的后缀结尾的
现有文件(mcpp >= 2026.12.26.1)。`driver = "lld"` 时链接器不写运行时搜索路径,这些镜像以其被需要时的名字放置在各产物旁。

已封装的产物不能剥离。`mcpp pack` 剥离时取链接器写出的产物,剥离后以同样的步骤与同样的 `{needed}` 封装,库与程序
走同一路径;`--no-strip` 取构建发布的产物(mcpp >= 2026.12.26.1)。链接器写出的产物中的重定位记录由封装步骤丢弃,故
剥离移除整个符号表,共享库与程序相同(`--strip-unneeded` 保留重定位记录指名的每个符号)。**已实现**

剥离之前,链接器写出的产物取得构建所发布的产物的 build-id:包中的产物、分离出的调试文件与构建目录中的产物是同一个标识
(mcpp >= 2026.12.27.2)。链接器的 build-id 计入符号表,而同一编译器在不同架构的宿主上写出的符号表次序不同;封装步骤可以
按装入的内容给出标识(ok 映像如此),并保留已剥离的产物原有的标识。**已实现**

## 10. 运行器

`runner` 的数组形式为 argv;表形式:

| 键 | 语义 |
|---|---|
| `cmd` | argv,非空;`{}` 为产物 |
| `host` | `"same-arch"`:产物只在其架构的机器上运行;`"any"`:运行器可以从任何机器到达产物(模拟器、探针) |
| `exclusive` | 为真时该目标的运行不重叠,`mcpp test` 串行运行 |
| `hosts` | 运行器程序存在的 `<os>-<arch>`(`os` 为系统表中的系统,SPEC-016 §2.3):需要该运行器的包能在哪里运行(SPEC-014 §4.4 的 `runs_on.with`)。`host = "any"` 时与产物的架构无关。**mcpp >= 2026.10.30.1** | 当前宿主不在其中时,平台陈述的运行器**禁止**被采用:该行按没有运行器的行处理——行的执行系统是本机的系统时直接运行,否则以不可达拒绝,消息列出 `hosts`;它不被要求启用。工程、本机与环境陈述的运行器是为本机陈述的,不受此限。**mcpp >= 2026.11.17.2**(此前只按架构判定,Windows 宿主上 `x86_64-windows-musl` 被要求启用 Linux 上的 Wine 运行器)
| `argv0` | 告诉产物它被启动时的名字的词,`{}` 为该名字(`["--argv0={}"]`);至少一个词含 `{}`,否则拒绝。它属于命令:替换 `cmd` 的陈述同时替换它。包的启动器把它放在运行器的程序之后(SPEC-014 §4.3);`mcpp run` 与 `mcpp test` 按路径启动产物,不使用它。**mcpp >= 2026.12.20.1**(mcpp#1090) |
| `package`、`floor` | 机器从哪个包取得运行器(`"xim:okrun"`,不带版本),以及询问一个产物需要它的哪个版本的命令:首项为 `[platform.tools]` 的工具,至少一个词为 `{}`(产物),回答中以运行器程序名开头的一行的第二个词为 `>=<版本>`,其他的词表示任何版本都能运行该产物。二者属于命令:替换 `cmd` 的陈述同时替换它们。`mcpp pack` 据此写出映像树对运行器的依赖(SPEC-014 §4.5)。**mcpp >= 2026.12.24.1**。同一回答中以 `provides` 开头的行,其第二个词为该产物向打开它的程序提供的一个接口;`mcpp pack` 对库包的每个映像询问并记录它(SPEC-014 §4.5 的 `files[].provides`)。**mcpp >= 2026.12.26.1** |
| `test_env` | 表,`<变量> = "<值>"`:`mcpp test` 经该运行器启动测试时设置的变量,`mcpp run` 不设置。本次调用的环境已有的变量保持原值。它属于命令:替换 `cmd` 的陈述同时替换它;不含 `cmd` 的表写了它时,替换其下一层的整张表。**mcpp >= 2027.1.2.1** |
| `not_run_exit` | 1 至 255 的整数:运行器以这个状态说明它什么都没有运行(没有接上板子,端口被别的程序占用)。`mcpp test` 把经它结束的测试计为未运行:不是通过,也不是失败;原因写出运行器的程序、状态与它输出的最后一行,命令按 SPEC-003 以 `2` 结束(另有测试失败时为 `1`)。说过测试协议的程序已经运行,不受此限。`mcpp run` 原样传回状态。其他非 0 状态仍是测试的失败。未写时运行器没有这样的状态。它属于命令:替换 `cmd` 的陈述同时替换它。取值须是产物自己不返回的状态。**mcpp >= 2027.1.2.1**(mcpp#1190) |
| `requires` | 运行器从哪些包安装(`xim:<名>@<版本>`)。第一次 `mcpp run` 或 `mcpp test` 时按工具链的同一方式安装;构建不安装。模板的程序先在这些包中查找,再查 PATH。替换 `cmd` 的陈述同时替换它。**mcpp >= 2026.11.12.1** |
| `built-as` | `{ "<os>-<arch>" = "<身份>" }`:为该宿主对构建的运行器程序是哪个身份。自带运行器的包(SPEC-014 §4.4)对引擎不持有约定的系统按它构建。**mcpp >= 2026.11.12.1** |
| `enabled` | 是否使用该运行器,缺省为真。为假时 `mcpp run` 以状态 2 拒绝,`mcpp test` 使测试已构建而未运行(`unreachableIsBuilt` 的调用为"已构建、本机不运行"),消息带 `[runner-not-enabled]`、`requires` 与两种启用写法;拒绝在安装 `requires` 之前。`mcpp run --runner <name>` 指名的运行器视为启用;`--pkg-format` 找到的同名运行器不算指名。以 `host = "same-arch"` 到达不了产物的运行器不以此拒绝,而按到达拒绝。**mcpp >= 2026.11.16.1** |
| `longlived` | 运行器没有自然结束,状态不是结论;`mcpp test` 不使用它。与构建程序的 `runner_longlived` 同义。**mcpp >= 2026.11.16.1** |

运行器的程序(**mcpp >= 2026.11.16.1**):

1. **查找。** `cmd` 首项先在 `requires` 的包中查找,再在图中各载荷的 `bin/` 与载荷根中查找,最后查 PATH;**禁止**查找
   当前目录。不在 `bin/` 下的程序写作 `{pkg:<name>}/<路径>`。Windows 上无后缀的名字取系统的后缀(`.exe`、`.cmd`、
   `.bat`),裸名字与带目录的名字相同;无后缀的同名文件不是程序。
2. **执行。** argv 不经 shell。系统表为本机系统陈述 `command-scripts`(SPEC-016 §2.3)时,后缀属于它的程序由命令解释器
   启动;参数含 `%`、`^`、`&`、`|`、`<`、`>`、`"`、回车或换行时**必须**在启动前拒绝并指出该参数,**禁止**把它交给
   解释器改写或执行。
3. **占位符。** 只替换 `{}`、`{sysroot}`、`{pkg:<name>}`,可位于词中;其余花括号原样保留;没有 `{}` 时产物附在末尾。
4. **状态。** 运行器的退出状态是 `mcpp run` 的状态;`longlived` 的运行器的状态不是结论,`mcpp test` 不使用它。

具名运行器 `runners.<name>` 取与 `runner` 相同的数组或表形式(**mcpp >= 2026.11.16.1**;此前只有数组)。平台与提供者
陈述的运行器**必须**有 `cmd`;本机配置与工程的表可以只写 `enabled` 等键,调整其下一层的运行器。

**陈述与许可分属两层。** 运行器是什么(`cmd`、`requires`、`host`、`hosts`)由其数据陈述:提供者、平台、构建程序,
或替换它的工程与本机;是否使用(`enabled`)是运行者的许可:工程、本机配置、环境变量或 `--runner`。平台包的引用
(`platform = {...}`)**不**带运行器的键:平台可以来自索引的平台列,内置行可以没有平台,本机可以只给许可。覆盖层的
`runner = true`、`runner = false` 即 `{ enabled = true }`、`{ enabled = false }`;陈述运行器的层写布尔值时被拒绝,
消息给出 `cmd` 的写法。为平台服务的每一行许可时写 `[target.'cfg(platform = "<名>")'] runner = true`(§5)。
**mcpp >= 2026.11.17.1**

模板中 `{}` 为产物,`{sysroot}` 为该目标的基座(SPEC-006),`{pkg:<name>}` 为 `requires` 中该名字的包的根
(**mcpp >= 2026.11.12.1**)。运行器陈述的最低一级是所选提供者条目的 `runner`(SPEC-016 §6),其上依次为平台、构建程序、
本机配置、项目与环境变量。

本机按执行表(SPEC-016)执行产物的架构时(Windows x86_64 上的 i686),`same-arch` 的运行器以该架构的程序在本机运行,
**仅当** `hosts` 未陈述、为空或含 `<本机系统>-<产物架构>`;否则按下一段处理,`mcpp test` 中该腿为已构建、未运行
(**mcpp >= 2026.12.20.1**,mcpp#1085;2026.11.22.1 至此前不查 `hosts`,该腿以找不到运行器程序失败)。

`host = "same-arch"` 而产物的架构不是本机架构时,`mcpp run` 与 `mcpp test` 拒绝运行,消息给出
`[target.<triple>] run_under` 的写法;`run_under` 存在或给出 `--no-runner` 时不拒绝。运行器的合并顺序与 §6
相同;`mcpp run` 与 `mcpp test` 读合并后的值。**已实现**

运行器的程序是 `cmd` 首项所命名的程序;首项是平台的工具(§7.3)时,为构建为本机定位的该工具。`host = "same-arch"`
的运行器在产物架构的机器上运行,因此产物的架构不是本机架构、且给出了执行宿主(`run_under`,含
`MCPP_TARGET_<三元组>_RUN_UNDER`;SPEC-002 §6)而未给 `--no-runner` 时,首项为平台工具的运行器的程序**必须**是产物架构的:
平台的载体以运行器形式(§11,不携带任何内容)为本机系统与产物架构构建的程序,构建于
`target/carrier-pack/<首项>-<os>-<arch>/`,与 `self-contained` 的树放在 `libexec/<首项>/<os>-<arch>/` 中的程序相同。
平台未声明 `carrier`,或本 mcpp 不为该系统与架构构建程序(SPEC-014 §4.4)时,运行**必须**被拒绝并写出原因,**禁止**改用
本机的工具。`host = "any"` 的运行器从本机到达产物,其程序是本机的。`mcpp test` 为一次构建构建一次该程序,不运行测试时
(`--no-run`、已确定的拒绝)不构建。**已实现**(2026.10.29.1)

例:x86_64 Linux 上以用户态模拟器作为执行宿主运行 `aarch64-openkal` 的映像:

```toml
[target.aarch64-openkal]
run_under = ["qemu-aarch64"]
```

`mcpp run --target aarch64-openkal` 执行 `qemu-aarch64 <aarch64 的运行器> <映像> <参数>`。

`mcpp test` 的人类输出在第一个因拒绝而未运行的测试之前以警告写出一次完整的原因(每次构建一次),摘要行写出其第一行。
**已实现**(2026.10.29.1)

## 11. 载体(M3)

对一个依赖加载器的产物,`mcpp pack` 在两处生成一个系统程序的工程(`target/carrier-pack/<name>-<os>-<arch>/`):
`self-contained` 的树的运行器(不携带任何内容,SPEC-014 §4.4)与映像的单文件(该程序携带产物,SPEC-014 §5.2);
`mcpp run` 与 `mcpp test` 为执行宿主构建另一架构的运行器(§10)时亦然。携带映像的程序(M3)只属于单文件
(2026.10.30.1)。单文件的程序的架构为该腿的架构,系统按 `--systems`(缺省为本机系统)。工程依赖 `carrier.package`;
入口是平台包中的 `carrier.main`;一个汇编文件以 `.incbin` 把携带的字节放进节 `carrier.section`(ELF 写作该名并带
`"a"` 标志,COFF 写作该名并带 `"dr"` 标志,Mach-O 写作 `__<大写名>,__carried`),给出符号 `mcpp_carried_begin`、`mcpp_carried_end`、`mcpp_carried_name`
(入口的名字)与 `mcpp_carried_digest`(字符串)。

携带的字节**必须**是以下之一,载体的入口按内容区分:

| 携带 | 判别 | 载体的行为 |
|---|---|---|
| 无(`mcpp_carried_begin == mcpp_carried_end`) | 长度为 0 | 运行器形式:运行第一个参数所指的映像,其余参数传给它,如同平台的运行器程序 |
| 一个映像 | 产物本身 | 从内存运行该映像,映像以程序自己的名字为名 |
| 一组映像 | 以 `PK\x03\x04` 开头的 stored zip,各条目数据按 64 KiB 对齐 | 从内存运行名为 `mcpp_carried_name` 的映像,映像之间按名字相互解析 |

程序按其系统的约定构建(自举边界),不使用平台:Linux 上为 `<arch>-linux-musl` 行的静态程序,该行的工具链被
显式写出;macOS 上为 `<arch>-macos`、Windows 上为 `<arch>-windows-gnu` 行,系统与架构同本机时取本机的行,只依赖
系统库(映像的单文件在 Windows 上以 `system` 模式打包)。引擎不含任何加载器的调用。平台未声明 `carrier` 时,
需要载体的打包被拒绝并写出该键;本 mcpp 不构建程序的行(SPEC-014 §4.4)上的载体在生成工程之前被拒绝,写出系统、架构与行
(2026.10.29.1)。

**平台定义的系统(mcpp >= 2026.11.9.1)。** `--systems` 与载体项的 `hosts` 接受任何系统词:`<os>-<arch>` 的
`<os>` 为内置系统或已解析平台定义的系统,`all` 包含后者。平台定义的系统上的程序建于定义它的平台之上,为该行的静态程序。

**载体项的选择(mcpp >= 2026.10.30.1)。** 为 `<os>-<arch>` 构建载体程序时(上述三处与 §10 的执行宿主),所用的是
`hosts` 列出该对的第一项,否则为第一个未写 `hosts` 的项;两者都没有时,如同平台未声明 `carrier`,打包或运行被拒绝,写出
该对。`build` 不是 `"row"` 的项留给将来的构建模型(一个文件服务多个系统与架构的载体,mcpp#849),本 mcpp 读到时跳过并警告。

## 12. 平台阶段与协议 17

### 12.1 平台阶段

平台包的 `plugin` 在**平台阶段**运行:`MCPP_PHASE` 为 `platform`,`mcpp::phase()` 返回 `"platform"`。该阶段只能
陈述编译与链接标志、`link_script`、`link_start` 与协议 17 的指令、`runner` 与命名运行器、`run_exclusive`、平台
提供的包格式(`pack-format` 与 `role = "artifact"` 的 action,SPEC-014 §6),以及重跑条件、警告与诊断;其他指令
(含其他角色的 action)被拒绝(`platform-phase-directive`),消息点名第一条不属于该阶段的指令。陈述工具链在平台
阶段被拒绝。**已实现**

`plugin_phases` 写明平台阶段所在的构建:`pack` 是 `mcpp pack` 的准备(打包程序、打包库的各个腿、规划平台提供的包
格式),`build` 是其余的每一次准备。所在阶段未列出时,平台包的构建程序**禁止**被编译与运行,只有它请求的工具**禁止**被构建。在构建程序的图中它同样不运行(§4.2)。声明了
`plugin_phases` 的平台包应当以 `[package] mcpp` 写明认识该键的最低版本:更早的 mcpp 忽略该键,每次构建都运行它。
**mcpp >= 2027.1.2.1**

### 12.2 协议 17 的指令

| `mcpp.core` 函数 | 指令 | 字段 |
|---|---|---|
| `link_driver(d)` | `mcpp:link-driver=<lld\|compiler>` | `link.driver` |
| `link_input(path)` | `mcpp:link-input=file:<path>` | `link.inputs` 的 `file` |
| `link_input_from(as, token)` | `mcpp:link-input=from:<as>:<token>` | `link.inputs` 的 `from` 与 `as`,同一 `as` 的 token 依次组成 argv |
| `artifact_name(kind, pattern)` | `mcpp:artifact-name=<exe\|shared>:<pattern>` | `link.exe`、`link.shared` |
| `seal(step, token)` | `mcpp:seal=<step>:<token>` | `link.seal`,按步号分组 |
| `run_host(h)` | `mcpp:run-host=<same-arch\|any>` | `runner.host` |

协议 17 的指令也可以由任何构建程序在构建阶段发出(板级支持包的写法),在 Program 层次合并。格式错误的
指令被拒绝,消息写出合法形式。**已实现**

## 13. 工作空间

`[target.<selector>]` 的平台键与 `[host]` 是根位置的键,从计划的根读取。工作空间层的
`[workspace.target.<selector>]` 先于成员自己的表合并:同一选择器的两张表,成员的字段胜出;不同选择器之间
按具体度,与 `[target.<selector>]` 其他键的合并相同。`[host]` 不是工作空间层的表。虚拟根携带第一个被选中
成员的平台键与 `[host]`;根位置的比较键包含适用的平台表与 `[host]`,使二者不同的成员不共用一个计划。
**已实现**

## 14. 内置平台与目标表

宿主目标(Linux、macOS、Windows、Android、iOS、Emscripten)的约定留在引擎中,无平台包。目标表有平台列:
`x86_64-openkal`、`aarch64-openkal` 的值为一个确切的平台版本,即当前引擎验证过的版本(mcpp 2026.11.12.1 为 `mcpplibs.openkal-platform@0.27.1`),
也是这两个目标的内置支持;选择来源报告为 `built-in`。项目可以以 `[target.<selector>] platform` 选择另一个版本或系列。
锁中记录的版本不满足内置版本时不被采用,报告写出采用的版本与锁中记录的版本。使用内置版本的构建失败、且已同步的索引中
有更新版本时,构建以一条 `tip` 写出两个版本与选择它的写法(mcpp >= 2026.11.7.2;2026.11.7.1 的值为系列 `^0.24`)。**已实现**

**平台系列(mcpp >= 2026.11.7.1)。** 以范围选择的平台是一个系列:

1. 锁中记录了这一平台包(`origin = "platform"`)且记录的版本满足范围时,取记录的版本(§15.1);
2. 否则取范围内最新、且其 `[package] mcpp` 下限不高于当前引擎的版本;跳过的版本连同所需的引擎版本写入报告;
3. 按第 2 条取得的版本,其版本组(§7.5)不容许本次构建的某个请求而被拒绝时,该版本被跳过:准备以范围内更早、
   引擎下界满足的版本重新开始,跳过的版本连同拒绝它的请求写入报告,与第 2 条同一形式。范围内没有可用的版本时
   拒绝(`platform-version-group`),消息列出每个跳过的版本与拒绝它的请求。**已实现**(mcpp >= 2026.11.19.1,
   设计 2026-11-19 §21 A5;此前范围内最新的版本被版本组拒绝时,整个构建被拒绝);
4. 结果写入 `mcpp.lock`;`mcpp update`(或 `mcpp update <平台包>`)删除记录,下一次构建按第 2、3 条重新选择。

平台发布补丁版本因此不需要发布 mcpp,平台的新版本改变版本组也不使以系列选择它的工程停止构建。精确版本
(`@0.24.1`、`@=0.24.1`)与第 1 条取得的版本按写出的取:其版本组的拒绝即构建的拒绝。**已实现**

**索引的平台列(mcpp >= 2026.11.17.1)。** 平台包的索引条目可以列出它提供的行:

```lua
package = {
    namespace     = "mcpplibs",
    name          = "openkal-platform",
    platform_rows = { "x86_64-uefi", "i686-dos-musl", "i686-linux-musl", "i686-openkal" },
    -- ...
}
```

1. 第 5 步先查内置表。内置表没有答案的行查索引:引擎不认识的行、平台定义的行(SPEC-016 §2)、`planned` 行,以及
   内置表持有、平台列为空而本机没有内置提供者服务该行本身的行(如 `x86_64-freebsd`;选择把请求补全为另一行,
   如 `x86_64-freebsd-musl`,不算内置表回答了它)。内置表有答案的行不查索引,其选择不变,宿主的行也是如此。
2. 认领一行的平台包以系列 `<命名空间>.<名字>@*` 选择,按本节的平台系列取版本并写入锁;选择来源报告为 `index`。
3. 工程自己的索引(`[indices]`)先于共享的索引;同一层有多个平台包认领一行时取名字最小者,并给出警告列出它们。
   索引的检查应保证一行只有一个平台包认领。
4. `planned` 行由认领它的平台服务时可以构建,与工程选择平台相同(§3.1 第 3 步)。
5. 条目是平台包清单的派生数据:列表由索引的工具从平台包最新版本的清单生成,索引的 CI 检查二者一致,且一行只有
   一个平台包认领。列入的行:`[platform] targets`、`[[platform.define]] triple`、`[[platform.provider]] serves`,
   其中的模式(`*-linux-musl`)代表它在平台自己的行与引擎内置表的行中匹配到的行;`[platform.hosted] targets`
   中只列入引擎不认识或登记为 `planned` 的行,所以索引从不为宿主自己的行指定平台。早于本版本的引擎不读这个字段。
6. 本地的索引副本没有认领一行、而没有答案时该行被拒绝(引擎不认识的行、`planned` 行),这是一次索引未命中:
   引擎**必须**按依赖未命中的同一策略决定是否刷新(`--offline`、`[index] auto_refresh`、去抖、每次运行至多一次),
   刷新后**必须**重新扫描,扫描的缓存随之作废;仍未命中时拒绝,消息写出索引是否已刷新及未刷新的原因。内置表持有、
   没有平台也能构建的行(如以自己的 sysroot 构建的 `x86_64-freebsd`)未命中时不刷新。**已实现**(mcpp >= 2026.11.19.1,
   mcpp#967;此前在本地副本取得之后才列入索引的行被拒绝为未知目标,直到 `mcpp index update`)。
   没有平台也能构建的请求不被拒绝,其未命中**禁止**刷新索引:`[target.<triple>]` 段定义的引擎不认识的行、命名了工具链
   (`[target.<row>] toolchain`、`--toolchain`、消费者的子构建)的 `planned` 行;平台列对它们照常读取。表中的
   `platform = "none"` 是一个选择,与 `--platform none` 一样结束平台列的查询。"被拒绝"由拒绝门所读的同一事实判定(段的
   查找与工具链的命名)。**已实现**(mcpp >= 2026.11.22.1,mcpp#996;此前这两类请求与表中的 `none` 按拒绝处理,相隔超过去抖
   时长的每次构建刷新一次索引)。

每条命令至多扫描一次索引的条目,且只在内置表没有答案时扫描(约 400 个条目时整个拒绝过程 0.05 s)。**已实现**

**描述符键(mcpp >= 2026.10.30.1)。** 每个目标行声明它读取依赖描述符的哪些按平台块及其顺序,第一个存在的块被读取;
`xpm` 下的版本与 `mcpp` 段的按平台表都按此读取,构建机不参与:

| 目标 | 依次读取的块 |
|---|---|
| Linux(含 Android 与 musl)、macOS、Windows | `linux`、`macosx`、`windows` 分别 |
| `wasm32-emscripten` | `emscripten`,其次 `linux` |
| `<arch>-openkal` | `openkal`,其次 `linux`;平台的 `descriptor_keys`(§1.1)取代之 |
| iOS | `ios`,其次 `macosx` |
| 裸机(`os = none`) | `none` |

平台由目标决定,与它的各层由谁供给无关:以 openkal 为底座的 `aarch64-macos-musl` 读 `macosx`,ok 映像的 `x86_64-openkal`
读 `openkal`。块中可以写 `mcpp` 段的任何键,只在目标是该平台时成立。有自己的块的平台不再读它借用的块(表中的"其次"),所需的
内容由自己的块写出,不需要时写空值;`mcpp xpkg parse` 指明漏写的键(`xpkg/platform-block`),加 `--all-os` 时读取段中的每个块
(mcpp >= 2026.12.26.1)。

平台在首次准备时尚未读到(须先取得平台包)而又声明了 `descriptor_keys` 时,准备以读到的平台重新开始,与 `sysroot`
相同。宿主工具(宿主图)按宿主的键安装。此前,不是三者之一的目标读构建机的块(mcpp#851)。

ok 映像是 x86_64 与 aarch64 上位置无关的 ELF,只导入 `kal_*`,运行时需要加载器发布的可执行内存;okb 只装 ok 映像。
openkal-platform 的 `targets` 因此不含 WebAssembly。Web 经 `wasm32-emscripten` 目标(宿主目标,无平台包)到达,打包为
页面经 `dist-web` 提供者;以 openkal API 写的代码经 openkal 的 Emscripten 实现(openkal-emscripten)到达 Web。

## 15. 锁、身份与报告

### 15.1 锁

平台加入的包,以及只经由它们到达的包(层的实现、工具与插件的库),在 `mcpp.lock` 中带 `origin = "platform"`(当解析
它的每个配置都这样看时);无 `origin` 的条目属于工程。每个条目以 `targets` 写出解析它的配置(目标三元组,排序);原生
配置——不带 `--target` 的构建解析到的目标,即 `[build] target`、本机的缺省目标或本机三元组——独有的条目不写
`targets`,读取时无 `targets` 的条目属于写锁的机器的原生配置。一次配置把自己的目标加入它解析到的条目、从没有解析到的
条目中去掉,不再被任何配置解析的条目被删除;一个条目的版本改变时其 `targets` 只剩这次的配置;条目按身份排序。为本机的
构建与为 `x86_64-openkal` 的构建、打包因此不互相改写锁。**已实现**

以系列选择的平台包(§14)从锁中读回:记录的版本满足系列时被采用,这是锁对版本依赖的唯一一处约束;其他版本依赖
每次按约束重新解析,锁只作断言(`--locked`)。**已实现**(mcpp >= 2026.11.7.1)

一个包在构建程序的解析中取得另一个版本时(SPEC-004 §12.3,如平台的插件与工程的 `build.mcpp` 各用一个版本),该版本
另成一个条目,名字为 `<名字>+b<摘要>`,`programs` 写出取得它的构建程序的解析范围(`build:<包>@<版本或来源>`,排序),
摘要取自这些范围;目标与第一个程序取得的版本仍为 `<名字>` 的条目。`--locked` 按条目的名字比较。**已实现**
(mcpp >= 2026.11.19.1,设计 2026-11-19 §21 A3)

### 15.2 身份

平台包与它加入的包是依赖图的成员,进入配置指纹的依赖部分;换平台或平台版本即换构建目录。平台的身份为
`<package>@<version>`,`path`、`git` 来源另带来源;宿主图平台的身份进入构建程序的身份。**已实现**

### 15.3 报告

目标报告中,平台加入的层的来源写作 `platform`,图已提供的写作 `graph`。层之后为平台块:

```
    Platform openkal-platform 0.18.0 (built-in)
             tools             okld, okrun (openkal-tools@0.1.3, platform)
             runner            okrun (platform)
             link              lld, start ok_main (platform)
```

来源取值:`built-in`、`platform`、`build-program`、`config.toml:<行>`、`mcpp.toml:<行>`、环境变量名、
`--platform`、`graph`。宿主三元组选用平台时来源后加 `, hosted`。**已实现**

### 15.4 机器输出

`--message-format json` 的 `plan` 事件与 `result.json` 的 `configuration` 含 `platform` 与 `hostPlatform`,无平台时为
`null`;对象形式:

```json
{"name": "mcpplibs.openkal-platform", "version": "0.18.0", "source": "built-in", "hosted": false,
 "fields": {"toolchain": {"value": "llvm@23.1.3", "source": "platform"},
            "layers.c-abi": {"value": "openkal-musl@0.22.6", "source": "platform"}}}
```

`fields` 的键为 `toolchain`、`runner`、`runners.<name>`、`layers.<layer>`、`tools.<name>`(值为所用程序的路径)、
`link.driver`、`link.start`、`link.exe`、`link.shared`、`carrier`。**已实现**

## 16. 命令

| 命令 | 规定 |
|---|---|
| `--platform <值>` | `build`、`run`、`test`、`why`、`pack`、`emit build-database`、`self env`、`toolchain install`;即 `MCPP_PLATFORM` |
| `--host-platform <值>` | `build`、`run`、`test`、`why`、`pack`、`emit build-database`、`self env`;即 `MCPP_HOST_PLATFORM` |
| `mcpp self env --target <t> [--format json]` | 准备并报告一个配置:三元组、编译器与其来源、平台、工具、运行器与其程序、`run_under`;在工程中为该工程的配置,工程外为家目录缓存中的空程序;工程源码会被拒绝的原因(例:无 C++ 运行时而 `import std`)作为警告报告,配置照常报告。运行器的程序按 §10 的规则报告:其架构(JSON `runner.arch`),另一架构的运行器是否已构建(`runner.built`,不为报告而构建),执行宿主的程序(`runUnderProgram`),以及本机拒绝运行时的原因(人类输出的 `run` 行,JSON `runner.refusal`)(2026.10.29.1) |
| `mcpp self env --host` | 宿主图的配置;其构建程序已构建过时,报告宿主平台的运行器与其程序、工具 |
| `mcpp toolchain install --target <t>`(不指定编译器) | 安装该目标的工具链后准备该配置:获取平台包,构建其工具 |
| `mcpp toolchain list` | 目标行有 PLATFORM 列,JSON 有 `platform` 字段 |
| `mcpp test`(在平台包中,未给 `--target`) | 对 `targets` 中的每个目标以本包为平台构建测试;`host = "same-arch"` 时运行本机架构的目标与给出执行宿主的目标(§10),其余报告为已构建未运行 |

**已实现**

## 17. 拒绝码

机器可读的拒绝码出现在结果记录的 `reason` 中(docs/50)。

| 码 | 条件 |
|---|---|
| `platform-not-a-platform` | 被选中的包没有 `[platform]` |
| `platform-target-unserved` | 平台不服务该目标(§3.4) |
| `platform-tool-absent` | 链接或封装命名的程序既非图中构建、也未找到(§9.2) |
| `platform-version-group` | 图中的包与版本组冲突(§7.5) |
| `platform-phase-directive` | 平台阶段陈述了不属于该阶段的指令(§12.1) |
| `lld-required-absent` | `driver = "lld"` 而工具链无 `ld.lld` |

`platform-tool-absent` 取代 2026.10.26.2 的 `image-tool-absent`。**已实现**

## 18. 判据

1. `[platform]` 及其子表、`[host]` 与包引用中每个键的类型错误在读清单时拒绝,消息写出键与文件;未知键为警告并被忽略。
2. 选择按 §3.1、§4.1 的顺序;`none` 不使用平台;目录形式读取目录中的清单。
3. `cfg(platform = ...)` 下写 `platform` 被拒绝。
4. 图已提供某层时平台不加入该层的包,报告为 `graph`;`false` 不加入。
5. 版本组冲突在任何编译之前拒绝,消息写出请求与版本组并给出两条出路;容许组中版本的范围解析为组中版本,
   即使索引中有更新的版本;开发树不受约束(e2e 951、1020)。
6. 封装失败不发布产物,保留上一次的产物。
7. `same-arch` 的运行器不运行其他架构的产物,并给出 `run_under` 的写法;`mcpp test` 的人类输出给出完整的原因恰好一次(e2e 960)。
8. 平台的工具在任何图中按宿主约定构建。
9. 锁中平台加入的包带 `origin = "platform"`;报告与 JSON 给出每个字段的来源。
10. 一个与 openkal 无关的平台包的编译标志、命名、封装与运行器到达程序,`cfg(platform)` 下的覆盖取代对应字段,
    `--platform none` 不使用平台,没有 `[platform]` 的包被拒绝为平台(e2e 952)。
11. 宿主图选用平台时构建程序与其库作为映像构建并经平台的运行器运行,平台的工具按宿主约定构建,
    `--host-platform none` 时构建程序为本机程序(e2e 953)。
12. 给出执行宿主时,`mcpp run` 与 `mcpp test` 交给它的运行器程序是产物架构的 ELF;本机有该架构的 qemu 时映像经它运行、
    测试通过;`mcpp self env` 报告拒绝的原因,给出执行宿主时报告另一架构的运行器(e2e 960)。
13. 映像的单文件的载体是映像架构的程序;`--mode self-contained` 的单目标包是树,携带该架构的运行器(e2e 961)。
14. 以系列选择的平台取引擎可读的最新版本,跳过下限更高的版本并写出;锁记录的版本在系列内时被采用,`mcpp update` 之后
    取更新的版本(e2e 1021)。
15. 内置平台为确切版本:不写平台的工程构建该版本并锁定;锁中记录的其他版本不被采用并写出;工程写出的平台照常采用
    (e2e 1025;提示的条件与内容见单元测试 PlatformDefault)。
16. 工程的索引在 `platform_rows` 中列出的行不需要工程的声明即选择该平台,报告来源 `index`;`planned` 行由认领的平台服务;
    内置表持有而本机没有提供者的行同样由索引回答;宿主的行不经索引;工程的声明优先;两个认领被写出并取第一个;
    没有这一列时行未知、`planned` 行被拒绝(e2e 1106)。

## 变更记录

| 版本 | 日期 | 变更 |
|---|---|---|
| 1.0 | 2026-10-28 | 首版(mcpp 2026.10.27.1,mcpp#847):`[platform]` 的七组键与 `versions`、`hosted`;三种写法与层次;目标图与宿主图的选择;`cfg(platform)`;合并;依赖图的补全、版本组与改名边界;工具链;链接、命名与封装;运行器的表形式;载体;平台阶段与协议 17;工作空间;目标表的平台列;锁、报告、机器输出、命令与拒绝码。 |
| 1.1 | 2026-10-28 | `[platform] universal`;载体的三种携带形式(运行器形式、映像、映像组的 zip)、`mcpp_carried_digest`、Mach-O 节名 `__carried`、按系统的行;平台阶段可声明包格式与 artifact action;`self env --host` 报告运行器与工具;判据 10、11(e2e 952、953)。 |
| 1.2 | 2026-10-29 | mcpp 2026.10.29.1:§10 给出执行宿主时 `same-arch` 运行器的程序为产物架构的载体运行器形式,`mcpp test` 写出完整的拒绝原因一次;§11 单目标包与单文件的程序为产物架构的,不构建的行在生成工程之前被拒绝;§14 ok 映像与 Web;§16 `self env` 报告运行器程序的架构、执行宿主与拒绝,平台包的 `mcpp test` 运行给出执行宿主的目标;判据 7、12、13(e2e 960、961)。 |
| 1.3 | 2026-10-30 | mcpp 2026.10.30.1(设计 2026-10-29 §4.3–§4.5、§13.3):§1.1 `universal` 弃用、不起作用;`runner.hosts`;`carrier` 接受列表,每项的 `hosts` 与 `build`;`descriptor_keys`;§10 执行宿主的运行器程序按 `hosts` 选择载体项;§11 携带映像的载体只属于单文件,树携带运行器形式;判据 13 改写(e2e 961)。 |
| 1.5 | 2026-11-07 | mcpp 2026.11.7.2(设计 2026-11-07 §4.10,D20):§14 目标表的平台列为确切版本 0.24.3,锁中不满足的记录不被采用并写出;使用内置版本的构建失败且索引有更新版本时给出提示;判据 15 新增(e2e 1025)。 |
| 1.4 | 2026-11-07 | mcpp 2026.11.7.1(设计 2026-11-07 §4.1.4、§4.2.2 A2/A3):§7.5 版本组参与解析,解析后的检查保留为断言;§3.2 平台引用接受 SemVer 约束;§14 目标表的平台列为系列 `^0.24`,系列取引擎可读的最新版本;§15.1 系列从锁中读回,`mcpp update` 移动它;判据 5 改写、14 新增(e2e 1020、1021)。 |
| 1.6 | 2026-11-09 | mcpp 2026.11.9.1(SPEC-016,mcpp#911):§1 `[[platform.define]]` 与 `[[platform.provider]]` 为一般形式,`[platform]`、`[platform.hosted]` 为其简写;§9.2 `driver = "compiler"` 在每一行生效,平台的产物名模式不被构建程序改变;§11 平台定义的系统上的载体与 `--systems`;主机对为任意系统词。 |
| 1.7 | 2026-11-10 | mcpp 2026.11.10.1(设计 2026-11-10 E8,mcpp#911 N6):§4 `link.flags` 在 `driver = "compiler"` 时给出警告。 |
| 1.8 | 2026-11-12 | mcpp 2026.11.12.1(设计 2026-11-12 §5.2、§5.5):§10 运行器的 `requires` 与 `built-as`,模板占位 `{sysroot}`、`{pkg:<name>}`,提供者的 `runner` 为陈述的最低一级;`hosts` 的系统取自系统表。 |
| 1.9 | 2026-11-14 | mcpp 2026.11.13.1:§7.3 一行所带的工具,`base = "none"` 的提供者只带其自身约定指名的工具,其余身份不带只由这类提供者指名的工具。 |
| 1.10 | 2026-11-16 | mcpp 2026.11.16.1(设计 2026-11-15 R1、R2):§10 运行器的 `enabled` 与 `longlived`;具名运行器与 `runner` 同一种表;§6 覆盖层不含 `cmd` 的表、`enabled` 随 `cmd` 的陈述、`MCPP_TARGET_<T>_RUNNER_ENABLED`。;运行器的程序:查找、Windows 的后缀、命令解释器启动的脚本的参数、占位符与状态(R2)。 |
| 1.11 | 2026-11-16 | mcpp 2026.11.17.1(设计 2026-11-16 §6.2):§3.1 第 5 步与 §14 索引的平台列 `platform_rows`;判据 16(e2e 1106)。 |
| 1.12 | 2026-11-17 | mcpp 2026.11.17.1:§3.1 尚无行定义的三元组按字面成分求值选择器(e2e 1040);§10 运行器的陈述与许可分属两层,覆盖层的 `runner = true`/`false`(e2e 1092)。 |
| 1.12 | 2026-11-17 | mcpp 2026.11.17.2(设计 2026-11-17 §5):§3.1 平台选定之前可用的谓词,以层选择平台时的警告;§10 `hosts` 参与运行器的采用;§14 目标表的平台列为 0.29.1 |
| 1.13 | 2026-11-19 | mcpp 2026.11.19.1(mcpp#956):§7.5 版本组的约束进入合并,结果与请求到达的先后无关;拒绝列出每一个请求者。 |
| 1.14 | 2026-11-19 | mcpp 2026.11.19.1(mcpp#967):§14 索引的平台列第 6 条,一行的未命中按依赖未命中的策略刷新索引并重新扫描,拒绝写出是否已刷新。 |
| 1.15 | 2026-11-20 | mcpp 2026.11.19.1(mcpp#972,设计 2026-11-19 §21 A3、A5):§14 平台系列第 3 条,版本组不容许本次构建的请求时取范围内更早的版本并写出跳过的版本与请求,全部不可用时拒绝;§15.1 构建程序取得的另一版本为 `+b` 条目并写出 `programs`。 |
| 1.16 | 2026-11-22 | mcpp 2026.11.22.1(mcpp#996):§14 索引的平台列第 6 条,没有平台也能构建的请求(段定义的自定义三元组、命名了工具链的 `planned` 行)的未命中不刷新索引;表中的 `platform = "none"` 结束平台列的查询。 |
| 1.17 | 2026-11-23 | mcpp 2026.11.23.1(设计 2026-11-22 §3.2):§6 没有平台的行有一份空的平台陈述,本机与工程的 `[target.<selector>]` 并入其中,`carrier` 在这样的行上为警告;§7.2 层的预制形式不加入依赖图(SPEC-002 §3.9)。 |
| 1.18 | 2026-12-06 | mcpp 2026.12.6.2(mcpp#1045):§7.5 根的 `override = true` 对版本组成员的每一个请求与解析之后的检查成立,组中的版本以 warning 写出一次。 |
| 1.20 | 2026-12-20 | §10 运行器的 `argv0`(mcpp#1090);本机执行产物架构时只在 `hosts` 陈述该宿主对时以该架构的程序运行(mcpp#1085);§1 `[[platform.payload]]`,平台陈述的工具链载荷(SPEC-016 §5 v1.12)。 |
| 1.21 | 2026-12-23 | mcpp 2026.12.24.1:§10 运行器的 `package` 与 `floor`:产物需要的运行器版本由平台的工具回答。 |
| 1.22 | 2026-12-25 | mcpp 2026.12.26.1:§7.2 库包不写平台加入的层;§9.2 `driver = "lld"` 时依赖的链接陈述进入命令行,ELF 形式的 `soname` 在其他后缀的平台上给出警告,隐藏可见性的平台由目标文件生成导出表;§9.3 `{needed}` 含携带的共享镜像,打包时先剥离后封装;§10 `floor` 的回答以 `provides` 行陈述映像提供的接口;§14 有自己的块的平台不再读借用的块,漏写的键由 `mcpp xpkg parse` 指明。 |
| 1.23 | 2026-12-27 | mcpp 2026.12.27.2:§9.3 剥离后封装的产物与分离出的调试文件保留构建所发布产物的 build-id(e2e `openkal/1203`、`openkal/1206`)。 |
| 1.24 | 2027-01-01 | §10 `not_run_exit`:运行器说明它什么都没有运行的状态(mcpp#1190,e2e 1240);§1.1 `plugin_phases` 与 §12.1:平台插件运行的阶段;§9.3 封装步骤中的 `{tool:<role>}`(e2e 1226、1227);§4.2 宿主图的每一层用同一个平台,平台在构建程序的图中只是数据,C 库与运行时取预制形式(e2e 1228);§9.2 直接链接按名陈述的库必须有来源,C 库包含的名称由数据回应,否则链接前拒绝(e2e 1229、1200);§4.3 改为"按宿主约定得到",并写明自己启动映像的系统(`toolchain-model/tests/test_host_system.cpp`);§1.1、§4.3 工具发布的成品 `published`(e2e 1231);§4.3 自己启动映像的系统上构建命令不经 shell(e2e 1232);§9.2 直接链接中编译器驱动的词(e2e 1233);§4.3 缺省目标跟随环境(e2e 1234);§4.3 映像旁的启动器(e2e 1235);§7.5 宿主平台的版本组先于发出构建的图所取的版本(mcpp 2027.1.2.1,e2e `platforms/956`);§4.1、§4.3 自己启动映像的系统:宿主图的平台、缺省目标、源码包的发布、依赖的工具与登记的映像。 |
| 1.19 | 2026-12-12 | mcpp 2026.12.12.1 之后的发布:§7.5 版本组成员的工具以版本组构建,版本组进入工具的存储键(e2e `a tool of a version group's member is built with the group`)。 |
