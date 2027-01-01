# SPEC-004:mcpp.toml 的语义与风格

| 项 | 值 |
|---|---|
| **规范编号** | SPEC-004 |
| **标题** | `mcpp.toml` 的平面划分、条件化形状、解析轴与命名规约 |
| **状态** | **草案(Draft)** |
| **版本** | 1.51 |
| **最后修改** | 2027-01-01 |
| **最低实现版本** | 条件化形状:mcpp **2026.8.29.1**(`[target.<selector>.build-dependencies]` 起齐备);目标轴:mcpp **2026.9.6.4** |
| **对应实现** | 索引中的累积版本;§8.2 与 §9 第 15、17、18 条 mcpp >= 2026.12.9.1;§8.3 与 §12 第 3 条 mcpp >= 2026.12.18.1;v1.36 条款 mcpp >= 2026.12.20.1;v1.38 至 v1.40 条款 mcpp >= 2026.12.22.1;v1.41 条款 mcpp >= 2026.12.22.3;v1.42 条款 mcpp >= 2026.12.24.1;v1.43 条款 mcpp >= 2026.12.26.1;v1.45 条款 mcpp >= 2026.12.29.1;v1.46 至 v1.48 条款 mcpp >= 2026.12.29.1;v1.49 条款 mcpp >= 2026.12.29.2;v1.50 条款 mcpp >= 2026.12.31.1 |
| **作者/维护** | mcpp-community |
| **相关设计文档** | `.agents/docs/2026-09-07-mcpp-toml-unified-semantics-design.md`<br>`.agents/docs/2026-06-04-manifest-schema-ownership.md`<br>`.agents/docs/2026-09-03-xlings-workspace-as-the-one-table.md`<br>`.agents/docs/2026-09-25-issue-690-workspace-build-inheritance-consistency.md`<br>`.agents/docs/2026-09-27-eight-reports-by-home-and-one-optimisation-plan.md`<br>`.agents/docs/2026-10-05-std-module-pair-msvc-lto-and-export-discovery-design.md`<br>`.agents/docs/2026-10-06-windows-x86-arch-vocabulary-and-rc-follow-ups-design.md`<br>`.agents/docs/2026-10-10-one-source-one-meaning-design.md`<br>`.agents/docs/2026-10-11-build-dependencies-one-pipeline-design.md`<br>`.agents/docs/2026-10-23-target-base-and-execution-host-design.md`<br>`.agents/docs/2026-10-26-control-contract-runtime-and-ide-ecosystem-design.md`(§24)<br>`.agents/docs/2026-12-06-cli-surface-people-and-agents-design.md`(§4.6、§4.8)<br>`.agents/docs/2026-12-08-package-identity-defines-and-program-env-design.md`(§8.2、§9 第 18 条) |
| **相关使用文档** | [docs/04 —— mcpp.toml 字段参考](../04-mcpp-toml.md) |

## 规范用语

按 RFC 2119:**必须(MUST)/ 禁止(MUST NOT)** 强制;**应当(SHOULD)** 强烈建议,
偏离需理由;**可以(MAY)** 可选。

## 实现状态标记

| 标记 | 含义 |
|---|---|
| **已实现** | 当前实现与本条一致 |
| **部分实现** | 已有实现,语义或覆盖面有差异(差异已注明) |
| **未实现** | 本规范要求但尚未支持;当前行为已注明 |

---

## 1. 范围

本规范陈述 `mcpp.toml` 的**结构语义**:一个 section 属于哪个平面、条件写在哪里、
一个条目按什么解析、键怎么命名。它不列举字段——字段在 docs/04。

它回答的是一个新字段或新 section 该长什么样,以及一份 manifest 为什么这样组织。
§8 另陈述编译 flag 列表中一个元素代表哪些参数，§8.2 陈述可赋值宏，§9 陈述工作空间继承与构建需求的作用域。

**边界。** 本规范不覆盖字段的准入条件,那由 docs/90「新增一个 manifest 字段:准入标准」
规定,本规范不重复它,只在 §6 引用并补充一条。

## 2. 平面

一份 manifest 的 section **必须**落在下列平面之一。平面是"这段话在谈什么",
不是"它长什么样"。

| 平面 | section | 谈的是 |
|---|---|---|
| 身份 | `[package]` | 这个包是谁 |
| 产物 | `[targets.<n>]`、`[lib]` | 要产出什么 |
| 编译 | `[build]`、`[profile.<n>]`、`[toolchain]` | 怎么编 |
| 库依赖 | `[dependencies]`、`[dev-dependencies]`、`[build-dependencies]` | 需要哪些 mcpp 包 |
| 工具与环境 | `[xlings]` | 需要哪些载荷与工具 |
| 门 | `[features]`、`[feature-deps.<f>]`、`[feature-xlings.<f>]` | 什么条件下要 |
| 条件 | `[target.<selector>.<section>]` | 在哪个目标上要 |
| 产物元数据 | `[runtime]`、`[resources]` | 产出的东西是什么 |
| 生命周期 | `[hooks]` | 构建前后跑什么 |
| 平台 | `[platform]`、`[host]` | 一类目标的配置;宿主图的平台(SPEC-013) |

**状态:已实现。**

**每个键有两个互相独立的属性。** 作用域是键自身的属性:包私有(P,作用于本包的单元)、
使用需求(U,从依赖流向消费者)、配置(C,一次构建中全图共有的值,只从构建的根读取)、
元数据(M,不进入命令)。来源是表的属性:命令行、本包的表、工作空间的共享表
(`[workspace.X]`,§9 第 12 条)、引擎默认值。条件(`[target.<selector>]`)是作用在值上的
谓词,既不改变作用域,也不改变来源。键的类别只陈述一次(`mcpp.manifest.key_registry`),
解析器的已知键检查从中取得。

**值的层次。** 同一个键的值按四档取第一个:覆盖(命令行与环境变量)、工程(`mcpp.toml`,
含工作空间层)、机器默认(`~/.mcpp/config.toml`,其次系统级 `config.toml`)、引擎默认。
`[target.<三元组>].sysroot`、`[target.<三元组>].run_under`、`[target.<selector>]` 的平台键(`platform`、
`layers`、`tools`、`link`、`carrier`、`runner`、`runners`)与 `[host] platform` **可以**同时出现在工程与机器默认中;
其余键只属于工程。平台键的层次另见 SPEC-013 §2。环境变量中空值视为未设置,`none` 表示显式清除。
机器默认**禁止**放宽工程的约束:`requires` 与版本下限照样核对。

**库依赖与工具是两个平面,不是一个。** 库有模块与 ABI,参与解析与链接;载荷是可执行
的工具或被编译对着的输入,不参与模块图。二者的解析规则不同(§4),因此**禁止**把工具
写进 `[dependencies]`,也**禁止**把 mcpp 包写进 `[xlings]`。

## 3. 条件化的唯一形状

### 3.1 条件在外,section 在内

条件化**必须**写成:

```
[target.<selector>.<section>]
```

`<selector>` 是目标三元组或 `cfg(...)` 谓词。**禁止**把条件写成尾部键
(`[xlings.workspace.linux]`)或值的兄弟键。

**条件针对的目标。** 一次构建的全部条件针对同一个目标判断,依次取第一个:`--target`、`[build] target`、
配置的默认目标、所选工具链自己的目标、本机。工具链自己的目标由它的名称或载荷陈述:`musl-gcc` 与交叉 GCC
以名称陈述,Windows 上的 GCC 是 MinGW-w64,目标为 `windows-gnu`(载荷的 `builds-for`)。以路径给出的工具链与
本机已有的编译器在探测之前不陈述目标,条件依赖它时**必须**写出 `--target`。`[target.<三元组>]` 的行、
构建程序的 `mcpp::target_*()`、安装钩子的 `MCPP_TARGET*` 与包的腿名取同一个目标;工具链自己的目标不算请求,
`MCPP_TARGET_REQUESTED` 为空,该行的 `toolchain` 不生效。没有请求目标时本机的行所写的 `toolchain` 最先取用,与请求该
目标时一样代替 `[toolchain]` 与配置的默认,`--toolchain` 除外;目标由这样选定的工具链决定。它指名一个有自己目标的工具链时
(`[target.x86_64-linux-gnu] toolchain = "gcc@16.1.0-musl"`),工程以这一行陈述本机的构建属于那个目标:该行的其他键与
写在它之下的条件表(`[target.x86_64-linux-gnu.build]`)仍属于本次构建,那个目标自己的行在其后生效。

**状态:已实现(mcpp 2026.12.26.1+)。** 此前未写 `--target` 时条件一律按本机判断。

今天接受 `<section>` 为:`build`、`dependencies`、`dev-dependencies`、
`build-dependencies`、`feature-deps.<f>`、`runtime`、`xlings`、`feature-xlings.<f>`、
`targets.<name>`(mcpp 2026.9.14.2+),以及 `abi`、`requires_abi`、`feature-requires-abi`、
`runners` 与 `package.metadata.<名>`(mcpp 2026.12.26.1+,§22)。实现不读取的 `<section>` **必须**报出,不得静默忽略(mcpp 2026.9.14.2+)。

**状态:已实现**(上列 section)。

`[build]` 之下的 `dialect_cxxflags` 是图级联的方言开关,不是逐包可叠加的构建输入
(`BuildConfig::dialectCxxflags`;§9 第 10 条)。写在 `[target.<selector>.build]`
之下时,它接受与本节其它键相同的条件形状,但按图级联规则解析而不是按包解析:
只有一次构建的根(命令的包,或 `-p` 选中的成员)对这个列表贡献,依赖包自己声明
的这个键不到达任何命令。向量按 `[workspace.build]`、根的 `[build]`、再到每个
命中的 `[target.<selector>.build]`(按 §3.1.1 的次序)追加,如同一个可叠加的构建输入。

**状态:已实现(mcpp 2026.9.28.1)。**

### 3.1.1 条件声明替换同一身份的无条件声明

在 `<selector>` 命中的行上,`[target.<selector>.dependencies]` 中某个身份的声明
**替换**该身份在 `[dependencies]` 中的声明;身份按键规范化后的 `(namespace, name)`
比较,而非按键的字面。多个命中的 section 按选择器的具体程度生效:更具体的后生效,
因此替换较宽泛的;具体程度相同时,按选择器文本的字典序。同一规则适用于
`dev-dependencies`、`build-dependencies` 与 `feature-deps.<f>`。这与条件化标量
「最后一个命中者为准」是同一条规则;可叠加的构建输入(`build`)按同一次序追加。

选择器的具体程度是它固定的目标三元组成分的个数:三元组固定全部成分,高于任何
`cfg(...)`;`os = "…"` 与 `linux`、`macos`、`windows` 固定操作系统及其族;
`family = "…"` 与 `unix` 固定族;`arch = "…"`、`env = "…"` 各固定该成分;`all(…)`
固定其各项的并集;`any(…)`、`not(…)`、层键与 `accelerator` 不固定任何成分。于是三元组
高于操作系统,操作系统高于族,`cfg(all(os = "linux", arch = "aarch64"))` 高于
`cfg(os = "linux")`。

清单顺序无法作为规则:TOML 的表不带键的顺序,解析器以有序映射保存键,实现因此只能
观察到选择器文本的字典序。按具体程度排序使结果只取决于选择器说了什么,而不取决于它
怎样拼写;字典序只用于打破平局。工作空间的条件表先于成员的条件表生效,各自按本条
排序(§9 第 2 条)。

只写选项而不写来源(`path`/`version`/`git`/`workspace`)的条件表不是对既有依赖的
修饰,按文法它声明的是另一个包;实现**必须**把这种写法报出,并给出补全来源后的声明。

`[target.<selector>.targets.<name>] kind` 是 `[targets.<name>] kind` 的按行形式:
只接受库目标,只在 `lib` 与 `shared` 之间选择,在命中的行上约束该包的链接形态,
与无条件的 `kind = "shared"` 相同。

`linkage = "static" | "shared"` 与 `kind` 并列,可写在 `[targets.<name>]` 与其按行形式中,
陈述库目标的**默认**链接形态:它不收窄可选形态的集合,只在消费者没有陈述时给出答案。
形态按以下顺序决定,前者优先:工程依赖边上的 `linkage`,根工程写下的
`dependency_linkage`,包的 `linkage`,`static`。工程是根包与这次构建包含的工作空间成员,成员被选中或被另一成员
带入构建均属之;同一配置中工程对一个包的两条不同陈述**必须**被拒绝并点名双方;工程之外的包(索引、git、
工作空间之外的路径依赖)依赖边上的 `linkage` **必须**被报告并忽略。与包默认值不同的显式陈述**必须**被遵从,
且不得记为降级;实现**必须**输出一条同时点名两条陈述的信息。同一张表中 `kind = "shared"`
与 `linkage` 并存、一行同时陈述 `kind` 与 `linkage`,均**必须**
被拒绝;按行合并时后命中的陈述替换先前的陈述,无论两者各是 `kind` 还是 `linkage`。

程序目标(`bin`、`app`)上的 `linkage = "static"` 陈述该程序**自己的链接**:C 库在程序之内,程序启动不需要系统的加载器与
任何共享库。它不改变同一构建中的其他映像,也不受消费者的形态陈述影响;没有这个键的程序按构建的形态链接。程序目标上的
其他取值、在 C 库归系统所有的目标(macOS、Windows)上的陈述、需要本次构建的共享库的程序,均**必须**被拒绝并点名该陈述。

**状态:已实现**(mcpp 2026.9.14.2;`linkage` 为 2026.9.15.2,程序目标上的 `linkage` 为 2026.12.26.1;多个命中的条件表按具体程度生效为 2026.9.28.2,mcpp#728;
被带入构建的工作空间成员的陈述为 2026.12.22.1,mcpp#1122,v1.40;此前只有根与被选中的成员陈述,同一工作空间的形态随
选择而变)。

按行形式也可以陈述程序目标或入口目标的起点(§14):`main`(文件或 `{ from }`)与
`start`。库的形态(`kind` 或库目标的 `linkage`)与起点并存**必须**被拒绝;
起点写在库目标上**必须**被拒绝。命中的行替换无条件的 `main` 或 `start`;目标在任一行上
命名为 `main` 的文件都是起点,**禁止**作为普通源文件链入任何映像。

### 3.2 门可以嵌进条件

`[target.<selector>.feature-deps.<f>]` 合法:条件决定这个门**拉进什么**,不决定
这个门**存不存在**。feature 本身**必须**无条件注册,否则在不匹配的平台上请求它会
触发"未知 feature"诊断。

**状态:已实现**(mcpp-index#359)。

### 3.3 门的拼法

门**必须**拼成顶层的 `<限定词>-<section>`,与 `dev-dependencies` 同构:

```
dev-dependencies      build-dependencies     ← 限定词是用途
feature-deps          feature-xlings         ← 限定词是门
```

**禁止**为第二种门发明第二种语法。一个门拉进包和一个门拉进工具,是关于同一个门的
同一句话。

**不采用 `[features.<f>.deps]`,理由是 TOML 而非风格。** `[features]` 的值允许写成
内联表(`rules-sycl = { sources = [...] }`),而 TOML 禁止用子表扩展内联表——
`[features.rules-sycl.deps]` 在真实 manifest 里是**语法错误**。要让它合法必须禁掉
内联写法,而 `[features]` 是 Cargo 兼容面,其值还可以是数组(`default = ["base"]`),
数组开不了 section。

**状态:已实现。**

## 4. 解析轴

### 4.1 两条轴

一个条目按**宿主**还是按**目标**解析,由它谈的是什么决定,**不由**它写在哪里决定。

| 轴 | 谈的是 | 例 |
|---|---|---|
| 宿主 | 在构建机上执行的东西 | `xim:dpcpp`、`xim:shaderc`、`xim:ninja` |
| 目标 | 被编译对着的东西 | `xim:glibc`、`xim:linux-headers`、目标 sysroot |

交叉构建(宿主与目标不同)时二者分叉。非交叉时二者恰好一致,**因此这条差异在非交叉
构建上不可观测**。

### 4.2 写法与轴的对应

| 写法 | 轴 | 状态 |
|---|---|---|
| 顶层 `[xlings]`,值写成平台键对象 `{ linux=…, macosx=…, windows=…, default=… }` | 宿主 | **已实现** |
| `[target.<selector>.xlings…]` | 目标 | **已实现**(2026.9.6.4) |
| `[target.<triple>].sysroot` | 目标 | **已实现** |
| `[target.<triple>].run_under` | 目标(执行宿主) | **已实现**(2026.10.24.1) |
| `[target.<selector>]` 的 `platform`、`layers`、`tools`、`link`、`carrier` | 目标 | **已实现**(2026.10.27.1,SPEC-013);没有平台的行上同样生效(2026.11.23.1,SPEC-013 §6) |
| `[target.<selector>.layers] kernel-abi` 的预制形式 `"<索引>:<名>@<版本>"`、`{ path = "<目录>" }` | 目标 | **已实现**(2026.11.23.1,SPEC-002 §3.9) |
| `[host] platform` | 宿主 | **已实现**(2026.10.27.1,SPEC-013 §4) |

`layers.<层>` 的值有四种形式:依赖图中的包(包引用)、`false`、生态载荷 `"<索引>:<名>@<版本>"` 与不带 `mcpp.toml` 的
目录 `{ path = "<目录>" }`;后两种是预制供给者,拼写与 `companions` 的载荷、`sysroot = { path = … }` 相同,只在
系统行为该层给出测量方式时被接受(SPEC-002 §3.9)。载荷引用**必须**带版本。

顶层平台键对象**不是**遗留拼法,它是宿主轴**正确**的写法:工具必须能在这台机器上
执行。`[target.<triple>].sysroot` 是目标轴 xpkg 引用的既有先例。

`sysroot` 的值**可以**是字符串(生态包、定位器、`source` 或 `""`),也**可以**是表
`{ path = "<目录>", provides = ["mcpp:c-abi=<实现>"] }`;表只有这两个键,`path` 相对于写它的
文件,`~` 展开为用户目录。各写法的语义与每行接受的写法见 SPEC-006 §3.9 与附录 A。
`sysroot` 与该表的其他键一样**可以**写在条件选择器下(`[target.'cfg(os = "openkal")']`):以三元组写出的表优先,其次取目标
满足的最具体的一个(§3.1.1);工程与机器默认同此(mcpp >= 2026.12.26.1,此前条件选择器下的 `sysroot` 不生效且没有提示)。
`run_under` 是字符串数组,在 `runner` 之前组合(SPEC-002 §6)。两个键都是配置类键,从构建的根读取;
宿主轴的子构建**禁止**读取它们。

### 4.3 两条轴的写法

`[target.<selector>.xlings.dependencies]` 与
`[target.<selector>.feature-xlings.<f>]` 被接受,并按**目标**解析:

```toml
[xlings.dependencies]
"xim:dpcpp" = "7.1.0"              # 宿主轴:它在这台机器上执行

[target.'cfg(os = "linux")'.xlings.dependencies]
"xim:glibc"         = ""           # 目标轴:产物编译时对着它
"xim:linux-headers" = ""
```

产物编译或链接时对着的东西**应当**写在目标轴上;在构建机上执行的工具**应当**写在
顶层 `[xlings]`。把目标事实写在顶层在非交叉构建上恰好正确(§4.1),在交叉构建上不
正确;既有写法保持原义,**不**被废弃。

两条轴同时命名一个包时,`[target.<selector>]` 一侧是更具体的陈述,**必须**是被采用
的那一条;实现**应当**报告这次覆盖。去重按**包**而非按地址进行:`xim:glibc` 与
`xim:glibc@2.40` 是同一次安装的两个地址,两条都保留会让环境取决于供给顺序。

`[target.<selector>.xlings]` **禁止**接受 `subos`:一个工程只有一个环境,而不是每个
目标一个。实现**必须**报错而不是忽略。

工具的**消费者**看到的是两条轴的并集:`xpkg_dir` 与供给都读折叠后的一张表,所以一个
规则包不需要知道某个载荷是由哪条轴声明的。

由此产生一个必须说清的后果:**物化出来的 `.mcpp/.xlings.json` 描述的是最后一次构建的
目标。** 该文件是 mcpp 对"这次构建的环境"的物化,不是对"这个工程"的物化;同一个工程
先按 A 构建再按 B 构建,文件里是 B。读它的东西**必须**按这个含义读。

**一个已发布的包,其诊断里给出的写法必须是它声明的引擎下界能接受的那一种。** 诊断
文本是作者会逐字抄走的东西,推荐一种旧引擎会拒绝的写法就是把升级悬崖搬进了别人的
工程。目标轴要求 mcpp 2026.9.6.4,因此在下界低于该版本的包里,诊断**应当**继续给出
顶层写法。

**状态:已实现**(2026.9.6.4)。

### 4.3.1 工具的 selector 禁止命名**被解析的**层

`[target.<selector>.xlings…]` 的 `<selector>` **禁止**命名由依赖解析回答的五个层
(`c-abi`、`c++-abi`、`compiler`、`compiler-runtime`、`kernel-abi`)。

理由是**时序**而非风格:这五个层由依赖解析回答,因此命名它们的谓词被推迟到第二遍合并,
而那一遍在工具供给之后、每个包的 build.mcpp 之后。在那里被接受的条目会被**声明却永远
装不上**,产生的失败形态是最坏的一种:构建成功,工具不在。

`accelerator` **被接受**,且划分依据正是上面那条时序而不是这个键的主题。它不由任何东西
解析:它是 `--accel` 或 `[build] accel`,在第一个包被查找之前就已读入,因此以它为谓词的
条目在**第一**遍合并里就已折叠,与任何其他条目一样被安装。曾经把它一并拒绝的代价落在
每一个带设备孤岛的工程的每一次构建上——厂商工具包只能无条件声明或完全不声明,于是
一次 CPU-only 构建为它并不编译的设备下载数 GB。

实现**必须**在第一个载荷被取回之前拒绝被禁止的谓词,消息**必须**同时点出工具与谓词,
并指出两条出路:按目标条件化,或用 `[feature-xlings.<f>]` 做门——feature 在任何东西被
供给之前就已知。

**状态:已实现**(2026.9.6.4;`accelerator` 的接纳为 2026.9.6.5)。

### 4.3.2 目标轴不进描述符

已发布的 xim 描述符按平台分块(`xpm.linux`、`xpm.macosx`、`xpm.windows`),而 selector
不是平台。因此目标轴条目**不产生**描述符边;实现**必须**在发布时报告,而不是把它映射到
某一块上——映射需要为每个平台假定一个代表三元组,而谓词不满足该三元组的条目会消失在
同一种沉默里。

**使用者**装到的东西来自顶层 `[xlings.workspace]`(即 §4.2 的宿主轴);目标轴对"本包
自己的构建对着什么"仍然正确。

**状态:已实现**(2026.9.6.4)。

### 4.4 条件不得写两遍

`[target.<selector>.xlings…]` 之下的值**禁止**再写平台键对象:条件已经在外层,
里面再写一层就是同一个事实的两处陈述,而两处可以不一致。实现**必须**报错而不是
择一,并在消息里点出外层 selector——那是作者要删掉的一半,也是他没有在看的一半。

**状态:已实现**(2026.9.6.4)。

### 4.5 一个包一个版本

`[xlings.workspace]` / `[xlings] deps` / `[feature-xlings.<f>]` 里一条地址的身份是
`(namespace, name)`。**版本永远是这个包上的约束,不是它名字的一部分。** 命名空间缺省
为 `xim`,与 `[<ns>:]<name>[@<version>]` 的解析一致。

一次构建里同一身份**只安装一个版本**,由两步决定:

1. **裁决**——离产物更近的声明赢:工程 > 它依赖的包。同一份 manifest 内的两条轴仍按
   §4.3 的「更具体的赢」。**不带版本的声明弃权**:它陈述了「要这个包」而没有陈述「要
   哪一版」,因此不参与这个问题。全都不带版本时,结果就是那个裸地址。
2. **校验**——赢家**必须**满足每一条落败的**要求**。`>=` / `^` / `~` / 逗号组合是
   要求;不带运算符的裸版本是**选择**,由裁决处理而不是校验。两条精确钉写得不同,是
   两个选择,较近的那条赢并**必须**被报告;精确钉不满足某条要求时,实现**必须**拒绝
   并同时点出两侧各自的声明与出路。

校验是**一次比较**,不是在索引里搜索。选哪一版由裁决决定,因此实现不需要「有哪些版本
可选」这个输入,也就不需要约束求解器。代价是明确的:一些求解器本可满足的组合会被拒绝
(工程写 `>=8.0`、规则写 `8.5.0`、索引最新 8.3),而拒绝消息里写着出路。

版本位接受范围表达式,并且**必须**在两个方向上都被求解:`>=2026.1` 装到满足它的最高
版本,`>=2099.1` 被拒绝。实现**必须**让 `mcpp::xpkg_dir` 回答范围——安装了却答「不
存在」,是让规则包无法声明下界的那个缺口。

`xpkg_dir` 对一条地址的回答**必须**是 xlings 为它安装的那个载荷:先取 xlings 报告的
解析结果,没有时按 xlings 的版本文法在已安装的版本目录中选择(SPEC-001 §10.1)。
`libglvnd@1.7` 因此回答 `1.7.0.1`。

**状态:已实现**(2026.9.6.6;按 xlings 文法回答自 2026.9.27.1,mcpp#712)。

### 4.6 宿主构建读取宿主三元组的行

不带 `--target` 的构建以宿主为目标。`[target.<宿主三元组>]` 对它的描述与对任何其他目标
的描述相同,**必须**被应用:`toolchain`、`linkage`、`cxx_runtime` 等键的效果与
`--target <宿主三元组>` 相同。行的查找与 `--target` 使用同一个与拼写无关的比较,
`x86_64-unknown-linux-gnu` 找到 `[target.x86_64-linux-gnu]`。命令行的 `--toolchain`
(`MCPP_TOOLCHAIN`)仍优先于行的 `toolchain`。

该比较中,架构段的 `amd64`、`arm64` 与 `x86` 依次与 `x86_64`、`aarch64` 与 `i686` 相同:
`[target.x86-windows-msvc]` 即 `i686-windows-msvc` 的行,交给工具的也是后者的拼写。
`i386`、`i486` 与 `i586` 是不同的目标,**禁止**与 `i686` 相互替代。

**状态:已实现**(mcpp 2026.9.27.1,mcpp#704;`x86` 自 mcpp 2026.10.5.3)。

### 4.7 载荷的来源与供给时机

一条载荷声明陈述**要哪个包**;它从哪里来,以及什么时候装,是另外两个问题。

**`[xlings.overrides]` 陈述来源。** 键是 §4.5 的身份 `[<ns>:]<name>`,**禁止**带版本;
值是一个路径,或一个表,表中**必须**恰好写 `program`(一个文件,或一个在 `PATH` 上查找
的程序名)或 `root`(与载荷同布局的目录)之一,并可写 `version`。

- 被覆盖的包**禁止**被供给:它不进入安装列表,不参与离线判定。
- 它仍参与 §4.5 的校验:写了 `version` 时,实现**必须**按该版本校验每一条落败的要求,
  不满足则拒绝并点出两侧;没写时**必须**记一条 note,点出未被校验的要求。
- `mcpp::xpkg_dir` **必须**回答覆盖所指的 root,`mcpp::xpkg_program` 回答它所指的程序,
  `mcpp::xpkg_source` 回答 `override`。
- 覆盖**只**由一次构建的**根**陈述:根清单、环境变量 `MCPP_XLINGS_OVERRIDE_<NS>_<NAME>`
  或 `config.toml`,优先级依此顺序由高到低。依赖写它**必须**被拒绝,拒绝消息点出该包与
  正确的位置。

**`provision = "on-request"` 陈述供给时机。** 条目表接受它与 `version`、`when` 并列;
缺省为 `eager`,即构建程序运行前供给。标为 `on-request` 的包:

- 在所有声明它的 manifest 都这样写时,构建程序运行前**禁止**被供给;
- 构建程序以 `mcpp::xpkg_request` 请求它;实现**必须**把一次运行中的全部请求合为一次
  安装,并只重跑请求过的那些程序,丢弃它们该次运行的其余陈述;
- 规划(`mcpp emit build-database`)**禁止**因此安装任何东西,**必须**记一条
  `MCPP_BUILD_DATABASE_PAYLOAD_DEFERRED` note;
- 请求一个没有任何 manifest 如此声明的包**必须**被拒绝。

**状态:已实现**(mcpp 2026.10.1.3,mcpp#755)。

### 4.8 包的依赖表由构建它的那一行读取

一个包为哪一行构建,它的 `[target.<selector>.dependencies]` 与 `[target.<selector>.build-dependencies]` 就**必须**由
哪一行选择。目标图中的包由构建的目标读取;只经 `[build-dependencies]` 到达的包是构建程序的模块,为本机构建
(SPEC-013 §4 的宿主图),由本机的行读取,宿主图选用平台时由该平台在本机上服务的目标读取。

- 两侧都请求的包为每一侧各构建一次,每一侧按自己的行读取它的表,并各自发出请求。先到达的一侧发出它的请求;
  另一侧第一次请求该包时再发出另一侧的请求,因此结果与请求到达的先后无关。
- 只出现在本机一行的读取中的条目,是该包在构建程序中的实例的请求,它的边按 `[build-dependencies]` 的边记录,
  目标图不经它到达该依赖。只出现在目标一行的读取中的条目,构建程序不经它到达该依赖。
- `mcpp.lock` 记录两侧解析出的包:交叉构建时,构建程序链接的包在锁中,目标的行为一个只属于构建程序的包点名的
  包不在锁中。
- 点名层的 selector(`cfg(c-abi = ...)` 等)在主解析中仍按目标的层读取:本机一行的层在宿主图自身准备时选定,
  由宿主图读取。

**状态:已实现**(mcpp 2026.11.19.1,mcpp#956)。此前只属于构建程序的包的表也由目标读取:交叉到 macOS 时,构建程序的库
请求了 macOS 的内核层实现,而它实际链接的 Linux 实现在主解析之外解析,不在锁中。e2e
`openkal::platforms/956 a build program's library reads its tables by this machine's row`。

### 4.9 `[xlings]` 的表名与 xlings 的工程文件

`[xlings]` 的子表沿用 xlings 工程文件 `xlings.toml` 的词(设计 2026-12-18 D10、D11):

1. 环境中的包写在 `[xlings.dependencies]`。`[xlings.workspace]` 是同一张表的早先名字,**必须**照旧
   读取,不设移除期(§5.2)。一份清单**禁止**同时写两个名字:顶层的两张表并存,或同一选择器下
   `[target.<selector>.xlings.dependencies]` 与 `[target.<selector>.xlings.workspace]` 并存,**必须**在
   加载时被拒绝,消息给出应当保留的写法。同一张图里不同的清单可以各用各的名字,合并时是同一张表。
   `mcpp add <索引>:<名>` 写进清单已有的那张表;两张都没有时写 `[xlings.dependencies]`。
2. `subos` 的值是环境的名字,或表 `{ path = "<文件>" }`;表只有 `path` 一个键,其文件名**必须**是
   `xlings.toml` 或变体 `xlings.<名>.toml`,路径相对于清单所在目录,**禁止**离开该目录。此时工程的
   环境是该文件声明的 SubOS:文件的每张表都生效;清单自己的 `[xlings.dependencies]` 是图陈述的工具,
   按载荷路径排在环境的 `bin` 之前,**禁止**写进那个环境的状态或该文件。
3. 实现**禁止**写该文件与它的锁。文件不存在、读不了,或锁不满足它时,构建**必须**在安装任何东西之前
   拒绝,理由 `environment-declaration`,并给出 `xlings install`;没有锁时按约束解析,**禁止**写锁。
4. 该 SubOS 的状态属于写它的 home:provider 是机器上的 xlings 时在文件旁的 `.xlings/`,与在该目录中
   运行的 xlings 命令同一份;provider 是 mcpp 的 registry 时在 `<工程>/.mcpp/.xlings/`。规划
   (`mcpp emit build-database`)**禁止**写进工程。
5. 工程根目录有 `xlings.toml` 而清单没有 `[xlings]` 表时,它**禁止**被当作构建的环境;实现**必须**
   说明一次(`xlings-toml-unused`)并给出采用它的写法。

**状态:已实现**(mcpp >= 2026.12.20.1,设计 2026-12-18 §5.7)。

## 5. 命名规约

### 5.1 两种 case,按面划分

| 面 | case | 例 |
|---|---|---|
| Cargo 继承面(依赖、feature、profile) | kebab | `dev-dependencies`、`default-features`、`host-module` |
| mcpp 自有构建面 | snake | `include_dirs`、`cxx_runtime`、`module_extensions` |

新键**应当**按它所在的面选 case。

**状态:已实现**(事实上一致,此前未成文)。

### 5.2 已发布的键不改名

已进入已发布描述符的键**禁止**改名。不一致处**应当**写成规则并注明历史来源,
而不是通过改名消除。

由此保留的已知不一致:`dev-dependencies` 用全词 `dependencies`,而 `feature-deps`
用简写 `deps`。`deps` 是 `dependencies` 的既有简写;两种拼法都在已发布的描述符里。

**状态:已实现。**

### 5.3 只在一个平台生效的键带平台前缀

一个键的效果只存在于一个平台或 ABI 时,它的名字**必须**带该平台的前缀:`windows_`
(PE),今天的实例是 `[targets.<n>]` 下的 `windows_subsystem`、`windows_entry`、
`windows_code_page` 与 `windows_auto_export`。不带前缀的中立名字留给在每一行都有含义的
键:这样的键**必须**在每一行都产生效果,或在不能产生效果的行上被拒绝。

带前缀的键在其它平台上不产生任何内容,也不被拒绝,因此同一份 manifest 在各个平台上都可用;
它的条件化仍按 §3.1 写成 `[target.<selector>.targets.<n>]`。

**状态:已实现(mcpp 2026.10.5.1,#766)。**

## 6. 新增条件化的准入

除 docs/90「新增一个 manifest 字段:准入标准」的准入条件外,新的条件化需求**必须**先尝试用
`[target.<selector>.<section>]` 表达。表达不了才讨论新语法,并**必须**在设计文档里
说明为什么表达不了。

**状态:本规范新增。**

## 7. 判据

本规范的可检验推论:

1. `[target.<selector>.<section>]` 之外**不存在**第二种条件写法(值的平台键对象
   除外,它按 §4.2 是轴而非条件)。
2. 目标轴与宿主轴的差异**只能**在解析后的目标与宿主不同时观测。因此验证 §4.3 的
   测试**必须**跨目标,非交叉的绿色对它零信息量。判据:同一份 manifest 按两个不同
   的目标各解析一次,目标轴条目随之出现与消失,而宿主轴条目两次都在
   (`tests/unit/test_target_xlings_axis.cpp`)。
3. §4.4 的"两处条件"**必须**报错,判据是一份同时写了外层 selector 与内层平台键的
   manifest 被拒绝。
4. §4.3 的"按包去重"判据:两条轴各写一次同一个包,`xlings.deps` 里该包**只出现
   一次**,且是 `[target.<selector>]` 那条。
5. §4.3.1 的判据:一份用**被解析的**层谓词声明工具的 manifest 被拒绝,且拒绝发生
   在任何下载之前;而同一份 manifest 把谓词换成 `accelerator` 时构建通过并装上工具。
   两个方向都要跑:只跑拒绝那半,一个把所有层谓词都拒掉的实现同样通过。
6. §4.5 的判据**必须**同时观察「装了什么」和「答了什么」。只断言 store 里有一个版本
   目录,会在一个装 A 而 `xpkg_dir` 答 B 的实现上通过;只断言答案,会在一个装两份的
   实现上通过(`tests/e2e/627_one_package_one_version.sh`)。
7. §4.5 的拒绝判据**必须**带反向腿:把钉抬到满足要求后同一份工程构建通过。否则一个
   「凡工程与依赖同时声明同一个包就拒绝」的实现也会通过
   (`tests/e2e/628_a_pin_below_a_stated_floor_is_refused.sh`)。
8. §3.1.1 的判据:同一身份在无条件表与命中的条件表中各声明一次、只有条件表写
   `linkage = "shared"` 时,命中的行链接共享库,不命中的行静态链接,解析记录给出
   声明所在的表(`tests/e2e/677_a_conditional_dependency_replaces_the_unconditional_one.sh`);
   按行 `kind` 在命中行上给出共享库与原因 `row-kind`,不命中行为 `default`
   (`tests/e2e/678_a_row_states_a_library_form.sh`)。
9. §3.1.1 `linkage` 的判据:包的默认值为 `shared` 时,不陈述的消费者得到共享库与原因
   `package-default`;边上的 `linkage = "static"` 与写下的 `dependency_linkage = "static"`
   都得到静态形态与原因 `requested`,且 `--strict` 下构建通过;按行 `linkage` 替换无条件的
   `kind = "shared"`(`tests/e2e/692_a_package_states_its_default_link_form.sh`)。
10. §8 的判据取自三处并要求一致:程序打印每个宏收到的值,`compile_commands.json` 与
    `mcpp emit build-database` 列出的词,三者都等于按 §8 读出的词;同一份断言在 Linux、
    macOS 与 Windows 上不变(`tests/e2e/736_compile_flag_words_reach_the_compiler_and_the_databases.sh`)。
    规则本身由读回性质陈述:任意词经实现的拼写读回为它自身,经宿主引号读回也为它自身,
    且 POSIX 宿主上由 `/bin/sh` 实测(`modules/manifest/tests/test_flag_words.cpp`、
    `tests/unit/test_compile_commands.cpp`)。
11. §8 `defines` 集合语义与 §9 第 1 至 3 条的判据:同一成员分别作为命令构建的包与作为兄弟
    成员的 `path` 依赖时,每个工作空间词在 C 与 C++ 编译单元中各恰好出现一次且先于成员
    自己的词;成员重写的宏名只出现成员的值,`!NAME` 移除的宏名不出现;作为依赖的成员
    解析自己的 `x.workspace = true` 条目;通过 `git` 引用的仓库成员收到其仓库的
    `[workspace.build]`(`tests/e2e/770_workspace_member_as_dependency.sh`)。第 3 条的
    内部错误与第 4 条的键表由单元测试陈述(`tests/unit/test_workspace_inheritance.cpp`)。
12. §9 第 6 条的判据:根包私有目录中的 `limits.h` 不到达依赖的 C 与 C++ 编译单元;依赖
    的编译命令在两个仅 include 设置不同的根包下相同;根包自己的编译单元中每个根包目录
    恰好出现一次;依赖因此找不到头文件时,报错之后指出消费者目录
    (`tests/e2e/765_a_consumer_include_directory_stays_in_the_consumer.sh`)。
13. §9 第 1 条索引归档一种情况的判据:描述符指向归档内一个省略 `version` 的成员时,该成员
    取得归档工作空间的版本与 `defines`(`tests/e2e/774_an_index_member_inherits_its_archive_workspace.sh`)。
    第 5 条的判据:成员目录内的 `emit xpkg`、`publish --dry-run`、`toolchain list` 读取继承后的
    清单(`tests/e2e/773_commands_outside_the_build_read_the_effective_manifest.sh`)。
14. §9 第 7 条的判据:发布归档中的清单写出继承来的 `version`、`license` 与 `cxxflags`,兄弟边
    以版本边出现且描述符的 `deps` 列出它,原清单以 `mcpp.toml.orig` 保留;归档的使用方在新旧两个
    客户端上都能构建;两次发布的归档逐字节相同;缺少 `version` 的兄弟 `path` 边被拒绝且报错给出
    应写的一行;无需修改的包的归档与此前逐字节相同
    (`tests/e2e/772_a_published_member_is_self_contained.sh`)。
15. §8 对链接 flag 的判据:`[build] ldflags` 与构建程序的 `mcpp::link_flag` 中写出的
    `-Wl,-rpath,$ORIGIN/../lib` 原样到达程序的运行路径,不出现 `/../lib`;依赖传播的同一
    元素同样原样到达;含空格的 `link_search` 目录是一个参数
    (`tests/e2e/795_a_link_flag_reaches_the_linker_as_written.sh`)。
16. §4.5 按 xlings 文法回答的判据:xlings 发布的版本选择向量在 mcpp 的实现上逐条得到相同
    结果(`modules/versioning/tests/data/semver-vectors.tsv`,
    `modules/versioning/tests/test_xpkg_version.cpp`);`libglvnd@1.7` 在只装有 `1.7.0.1`
    时回答该目录(`tests/unit/test_freestanding.cpp`)。
17. §4.6 的判据**必须**带对照腿:没有行时默认构建自包含,写了宿主行
    `cxx_runtime = "toolchain-coupled"` 后普通构建需要 `libstdc++.so.6`,行以另一种拼写
    书写时同样生效(`tests/e2e/802_a_host_build_applies_its_host_row.sh`)。
18. §9 第 8 至 10 条的判据:成员得到根的条目与条件行,自己声明的同一个包保留自己的地址;
    未解析的 `workspace = true` 在三张依赖表中都被点名拒绝;成员工具的工具链取工作空间的
    `[toolchain]`,自己声明时取自己的(`tests/unit/test_workspace_inheritance.cpp`)。
19. §10.2 的判据**必须**两个方向都跑:只写 `features = ["codegen"]` 的消费方得到工具并编译
    它生成的源,不启用该特性的消费方什么都不构建;`tools` 指名非 `bin` 目标时加载被拒绝
    (`tests/e2e/800_a_feature_provides_its_host_tools.sh`)。
20. §10.3 的判据:程序构建到 `bin/` 并可运行,依赖的代码不在消费方中,占位符到达 action,
    `mcpp pack` 的归档含该程序;有 musl 工具链时,`--target x86_64-linux-musl` 下它为目标构建
    (`tests/e2e/801_a_dependency_program_is_shipped_with_the_consumer.sh`)。

21. §9 第 1 条的根包与第 10 条的 profile:虚拟根的 `[profile.release]` 到达成员;成员自己的
    同名表替换它;带 `[package]` 的工作空间在根构建与 `--workspace` 下都只有一张图,根包的
    编译命令恰好含一次 `[workspace.build]` 的词(`tests/e2e/885_workspace_profiles_and_the_root_package.sh`,
    `tests/unit/test_workspace_plan.cpp`)。
22. §9 第 11 条的判据**必须**在产物上读取:成员共享库的 RUNPATH 含它自己构建程序的标记而不含
    另一成员的,`-p` 下相同;非工作空间中依赖的共享库含自己与 profile 的标记而不含根包与兄弟
    依赖的;只由根声明的搜索路径不再到达依赖的共享库,构建给出 `link/root-flags` 提示,依赖
    自己声明后链接通过(`tests/e2e/884_a_shared_library_links_with_its_own_closure.sh`)。
23. §11 的判据(`tests/e2e/windows/msvc.cpp` 的用例 `887 msvc lto and export discovery`,需要 cl.exe):cl.exe 上
    `lto = true` 以 `/GL` 编译、以 `/LTCG` 链接;省略 `windows_auto_export` 的 DLL 所链接的包以
    `/GL-` 编译并报告一次;陈述 `true` 与写入 `/GL` 被拒绝;陈述 `false` 时完整使用 `/GL`。
24. §8.2 的判据(`tests/e2e/defines/assignable.cpp`):无人赋值时库的编译含缺省词、消费者不含;一条边赋值后库与消费者含同一词且程序返回该值;`private` 不到达消费者;两处不同的请求以 `define-conflict` 拒绝并点名两处与两个值;根的决定生效并记一条 note;工作空间与成员的不同决定以 `define-decision` 拒绝;`mcpp why defines` 写出来源;未知宏、越界值与不能拥有的类型分别是 `define-unknown`、`define-value`、`define-owner`;只有固定宏的包仍编译该宏,`why` 报告没有可赋值宏。
25. §9 第 18 条的判据(`tests/e2e/build-program/path_identity.cpp`):未点名的 `PATH` 在两个前缀下共用一个 home 输出目录,第二次构建命中构建程序的记录;点名 `PATH` 之后,同一值再占一个目录并在其后命中,另一个值再占一个目录;点名契约变量 `MCPP_TARGET` 的程序在调用者环境中该变量取两个值的两个工程下共用一个目录,`rerun-env` 不记录它,第二个工程命中构建程序的记录。键中绝对路径的判据(`tests/unit/test_cache_key.cpp`):构建程序以 `generated` 追加到 `sources` 的输出目录下的绝对路径,在键中以 `<out>` 写出,两个 home 的键相同。
26. §8.3 的判据(`tests/e2e/features/mutex_groups.cpp`):缺省成员开箱即用,单一请求无冲突替换缺省且不拉取未选中成员的 `[feature-deps]`;`default-features = false` 不抑制已激活组的 `default`;菱形冲突以 `feature-mutex-group-conflict` 拒绝并按组输出请求表与组合 `override` 修复行;根 `override = true`、`[workspace.dependencies]` 与 `[decisions]` 裁决生效并输出 `feature-mutex-group/decision` note,相互矛盾的决定以 `feature-mutex-group-decision` 拒绝;对未声明互斥组的包,`[workspace.dependencies]` 中 `override = true` 的 `features` 不主动注入;`[decisions]` 指向目标图中不存在的包或未声明互斥组的包时警告并在 `--strict` 下拒绝;依赖库中的 `override = true` 与 `[decisions]` 被忽略并警告;`required = true` 无选择以 `feature-mutex-group-unset` 拒绝,optional 组零成员激活合法且 `mcpp why features` 报告 `none active (optional; no request, no default)`;门控组在 gate 未激活时休眠,无 gate 请求组成员以 `feature-mutex-group-gate` 拒绝;目标条件行只改写 `default`,违反所有权规则以 `feature-mutex-group-owner` 拒绝;平台与默认能力补全加入的包同样解析互斥组;目标实例与构建程序实例相互隔离。

## 8. flag 列表的元素

`cflags`、`cxxflags`、`asmflags` 与 `ldflags` 的一个元素是一段文本,代表零个或多个词;
编译器或链接器收到的参数就是这些词,按列表顺序排列。本节在元素的文本上陈述(TOML 或 Lua
先去掉自己的转义)。该读法对这四个键的每一个出现位置相同:`[build]`、`[targets.<n>]`、
`flags` 的 glob 条目、feature、`[profile.<n>]`、`[target.<selector>.build]`、xpkg 描述符,
以及构建程序的 `mcpp:cflag=`、`mcpp:cxxflag=` 与 `mcpp:link-flag=` 指令。

1. 未加引号的空格与制表符分隔词,连续的分隔符等同于一个。
2. `'` 开启一段单引号区域,区域内的字符按字面取到下一个 `'` 为止。
3. `"` 开启一段双引号区域,区域内 `\"` 代表 `"`、`\\` 代表 `\`,其余字符按字面取到下一个
   未转义的 `"` 为止。
4. 引号区域之外,`\` 后跟空格、制表符、`"`、`'` 或 `\` 时代表该字符;其余 `\` 按字面。
5. 相邻的区域与字面片段组成一个词;一个只含 `''` 或 `""` 的词是空词。
6. 未闭合的引号区域延伸到元素末尾。
7. 除上述字符外,任何字符没有特殊含义;实现**禁止**对 `$`、`*`、`?`、`;`、`|`、`&`、`<`、
   `>`、`` ` ``、`~` 做展开或解释。
8. 例外:以 `-D` 或 `/D` 开头且含空格(U+0020)的元素代表一个词,即元素文本本身,规则 1 至 7
   不适用。自 mcpp#234 起,每个版本在宿主读取之前都把这样的元素整体加引号,该例外保持其含义不变。

`defines` 的一个条目 `X` 是一个值:它代表一个词 `-D` 与 `X` 的拼接,**禁止**按上述规则
读取。

`defines` 是按宏名构成的集合(mcpp 2026.9.25.1 起)。条目的宏名是 `=` 之前的文本,
无 `=` 时为整个条目。条目按包接收它们的顺序读取:`[workspace.build]`、包自己的
`[build]`、各个命中的 `[target.<selector>.build]`。实现**必须**满足:同一宏名的后一个
条目在原位替换前一个;条目 `!NAME` 移除宏名 `NAME`;一个包的每个编译单元对每个宏名
至多收到一个 `-D` 词;`defines` 条目取代同一个包的 `cflags`、`cxxflags` 中读作单个词
且宏名相同的 `-D` 词。实现向这四个列表插入一个词 `w` 时,**必须**使用一个按上述规则读回恰为 `w` 的拼写;
构建程序的 `mcpp:link-lib=`、`mcpp:link-search=` 与 `mcpp:link-script=` 指令由名字或路径构成的
值属于这种插入。

实现**必须**把每个词原样交给编译器或链接器,与宿主的命令行读取规则(POSIX `sh`、MSVCRT)
无关;`compile_commands.json` 与构建数据库(SPEC-005 R3.7)列出的参数**必须**是这些词。
依赖的 `ldflags` 传播给消费者时按词传播,包内相对的搜索路径按词解析为绝对路径。
规则 7 对链接 flag 的一个推论:`$ORIGIN` 等加载器记号原样到达链接器。为 shell 或 ninja
手工转义的写法(`\$ORIGIN`、`'$$ORIGIN'`)按上述规则读取,不再是转义。

`dialect_cxxflags` 与 `std-module-flags` 不在本节范围内。

**状态:已实现(mcpp 2026.9.17.1;`defines` 的集合语义 mcpp 2026.9.25.1;`ldflags` 与链接指令
mcpp 2026.9.26.2,#703)。**

### 8.1 链接的输入

链接边的输入由两部分组成:规划时由链接词点名的文件,与链接器报告它读取的文件。

1. **点名的文件。** 对链接的每个词取候选:整个词;第一个 `=` 之后的部分;以 `,` 分隔的每一段,
   以及段内第一个 `=` 之后的部分;MSVC 链接方言下以 `/` 开头的词中第一个 `:` 之后的部分。
   候选以 `@` 开头时取其后的部分,并且该响应文件列出的绝对路径也是候选;响应文件按读取它的工具的
   规则分词,MSVC 链接方言下为 `CommandLineToArgvW` 的规则(反斜杠只在引号之前转义),其余为 GNU
   驱动的规则(反斜杠转义下一个字符)。一个候选是绝对路径,
   并且指向一个现有的普通文件或本次规划中某个动作声明的输出时,它是携带该词的每个链接的隐式
   输入,静态库的归档除外。目录不是输入;相对路径不是输入。
2. **链接器的报告。** 目标的对象格式为 ELF,且链接所运行的链接器接受 `--dependency-file=<文件>`
   (GNU ld 2.35 起、gold、ld.lld)时,链接边**必须**以该选项取得链接器读取的文件,作为边的依赖
   文件(ninja `depfile`、`deps = gcc`)。链接器是否接受由一次实测回答:经编译器驱动时链接一个
   空的共享对象,直接运行链接器时询问 `--version`;所用的词是链接行中决定链接器的词(`--target`、
   `-fuse-ld`、`--ld-path`、`-B`、驱动配置、`-flavor`),答案按这些词与它们点名的文件保存。
   报告覆盖按 `-l` 搜索找到的库与链接脚本中 `INPUT` 引入的文件。工程的 `[build] ldflags` 自己写出
   `--dependency-file` 时,链接器只写一个文件(GNU ld 与 ld.lld 取最后写出的那个),链接保留工程的
   文件,引擎**禁止**再加入自己的选项;这些链接只有第 1 条,构建**必须**以 `build/link-report`
   报告降级。其余链接器(ld64、wasm-ld、lld-link、link.exe)只有第 1 条。

改写一个输入使携带它的链接重新运行;没有输入变化的构建不运行链接。

**状态:已实现(整词 mcpp 2026.10.31.1,#869;响应文件 mcpp 2026.11.2.2,#883;其余 mcpp 2026.11.19.1,#931)。**

### 8.2 可赋值宏

`[defines.<MACRO>]` 声明一个可赋值宏。`MACRO` **必须**是 C 标识符。表的键是 `type`、`default`、`suffix`、`min`、`max`、`scope`、`values`。`type` **必须**是 `integer`、`string` 或 `enum`。`default` **必须**写出;它是该类型的值,或 `false`:宏的值域含「未定义」,无人赋值时不定义(mcpp >= 2026.12.20.1,mcpp#1096)。`suffix` 只用于 `integer`,**必须**匹配 `[A-Za-z][A-Za-z0-9]*`。`min` 与 `max` 是闭区间,只用于 `integer`,`min` **禁止**大于 `max`。`scope` 是 `interface`(缺省)或 `private`。`enum` **必须**写出 `values`,`default` **必须**是其中之一。

`[build] defines`、feature 的 `defines` 与 `[target.<selector>.build] defines` 仍是 §8 的固定宏数组。可赋值宏的名字与这些条目的宏名相同是 `define-owner`。

依赖边上的 `defines` 是宏名到值的表。值是 TOML 整数、字符串或 `false`(不定义该宏)。`false` 只对缺省为 `false` 的宏成立;缺省是一个值的宏总被定义,对它写 `false` 是 `define-value`(mcpp >= 2026.12.20.1)。「未定义」与其它值一样参加相等的合并。未写出的宏不参加合并。包未声明该宏是 `define-unknown`。类型不符、超出 `min` 或 `max`、渲染后的词含空格、制表符或换行,是 `define-value`。字符串内的 `=` 保留。

`[target.<selector>.defines.<MACRO>]` **可以**改写 `default`、`min`、`max`,**禁止**改写其余键;改写其余键是 `define-owner`。未命中的条件不参加合并。多个命中的补丁以后一个为准。声明本身不成立(类型、缺省、`suffix`、`scope`、`min` 与 `max`)是 `define-owner`,即使该宏没有进入声明表。

一次构建对每个宏合并一次,相等是唯一的合并。缺省不是请求。

1. 两处决定的值不同:`define-decision`。消息点名宏、两个值与两处。工作空间与成员是同一种错误,成员不覆盖工作空间,保留工作空间的值。
2. 决定相等:采用该值。与之不同的请求是一条 note,域 `define/decision`,构建继续。相同的请求不报告。
3. 没有决定也没有请求:采用声明的缺省,不诊断。
4. 没有决定且请求相等:采用该值。
5. 没有决定且请求有两个或更多值:`define-conflict`。消息点名宏、每个值与写下它的包。

决定来自构建之根的依赖表、本次构建选中的成员的依赖表,以及 `[workspace.dependencies]`。一条边是决定,当且仅当它的消费者是根或选中的成员。其余边是请求。`[dependencies]` 与 `[dev-dependencies]` 参加;`[build-dependencies]` 的边不参加:构建程序导入的库是构建期的实例,按声明的缺省编译。写在这条边上的 `defines` 与其它边一样按声明检查,实现**必须**给出警告,说明这条边不参加归并。只在构建期出现的包不参加。一次构建把一个库编译一次。两次互不链接的程序是两次构建,各自合并。

`[workspace.dependencies]` 的 `defines` 在没有成员边抄写它时也是决定。`workspace = true` 的成员边抄写工作空间的值,工作空间在前;成员同时写出的 `defines` 仍被读取。两处相等则合并为一处。

整数渲染为十进制数字与 `suffix` 的拼接。字符串与枚举渲染为声明的文本。诊断里的整数不带 `suffix`,字符串加引号;`mcpp why` 打印渲染后的词。

解析在目标侧阶段结束时完成,在模块扫描与实例摘要之前。每个宏以一个词 `-DNAME=text` 进入该包自己的 C 与 C++ 编译,包括缺省。同一宏名上已有的单词 `-D` 或 `/D` 被替换。解析为未定义的宏不写 `-D`,同名已有的 `-D` 或 `/D` 被移除(mcpp >= 2026.12.20.1)。`scope` 为 `interface` 且解析结果不同于缺省时,同一词进入使用需求;缺省、未定义或 `private` 不进入。然后使用需求按既有规则重算一次。

锁文件不增加字段。`--locked` 仍核对解析,不核对这张表。

`mcpp why defines` 是文本:每个已解析的宏一行,写包的限定名、宏、渲染后的词(未定义写作 `false`)与来源(`default`、`decision`、`request`);没有可赋值宏时写 `(no assignable macro)`。它不进入 `all`。JSON 仍没有这张表的形状。

发布时,不相等的决定拒绝发布(`define-decision`);边上的值不合法拒绝发布(`define-value`)。已经相等的决定,只在成员自己的边的文本与工作空间不同时写到成员的边上。

声明了 `[defines]` 的包**应当**写出 `[package] mcpp = ">=2026.12.9.1"`。引擎不插入这一下限。

**状态:已实现(mcpp 2026.12.9.1,mcpp#1066)。**

### 8.3 互斥特性组

`[feature-mutex-groups.<group>]` 声明一个包局部作用域的互斥特性组。门控组以路径形式写在同一张表中:`[feature-mutex-groups.<gate>.<group>]`。表的键是 `members`、`default` 与 `required`:

1. `members` **必须**为非空字符串数组,每个元素**必须**是本包已声明的 feature,且同一组内**禁止**重复。
2. 一个 feature **禁止**属于多个互斥组。
3. 组成员**禁止**出现在本包的 `[features] default` 或任何 `[features.<f>]` 的 `implies` 中。
4. `default`(可选)为字符串,**必须**在 `members` 中;`required`(可选)为布尔值。`default` 与 `required = true` **禁止**同时出现(包括经由目标条件行改写后)。
5. 门控组的 `<gate>` **必须**是本包已声明的 feature,且**禁止**出现在该组的 `members` 中。
6. `[target.<selector>.feature-mutex-groups.<group>]`(及门控形式 `[target.<selector>.feature-mutex-groups.<gate>.<group>]`)**只允许**改写已声明组的 `default`,**禁止**改写 `members`、`required` 或其它键,且**禁止**为 `required = true` 的组设置 `default`。违反上述任一声明规则是 `feature-mutex-group-owner`。

门控组先判定 `<gate>`:当 `<gate>` 在当前包实例中未激活时,该组处于休眠(`dormant`),不应用 `default` 也不触发 `required = true`;若任何请求或决定在 `<gate>` 未激活时点名组成员,拒绝为 `feature-mutex-group-gate`。当组无门控或 `<gate>` 已激活时,按下列唯一规则求值(`default` 只作回落,不参与冲突裁决):

1. 两处决定选择不同成员:`feature-mutex-group-decision`。
2. 存在决定且全部相等:采用该成员;与胜出成员不同的请求输出 `feature-mutex-group/decision` 域 note,列出全部被覆盖的请求。
3. 无决定且所有请求恰有一个不同成员:采用该请求成员(单一请求直接替换 `default`)。
4. 无决定、无请求且声明了 `default`:采用当前目标行生效的 `default`。依赖边上的 `default-features = false` 仅抑制包的 `[features] default`,不抑制已激活互斥组的 `default` 成员(若门控组的 `<gate>` 仅来自 `[features] default`,关闭默认特性使 `<gate>` 不激活,组保持休眠)。
5. 无决定、无请求、无 `default` 且 `required = true`:拒绝为 `feature-mutex-group-unset`,列出 `members` 与修复行。
6. 无决定、无请求、无 `default` 且非 `required`(optional 组):零成员激活,合法。
7. 无决定且存在两个及以上不同请求成员:拒绝为 `feature-mutex-group-conflict`,按组列出该节点的全部请求(`member`、`requester`、`table`、`role`)、组状态及一条可同时修复多个组的 `override` 行。

决定来自根包、本次构建选中工作空间成员与 `[workspace.dependencies]` 中带有 `override = true` 的依赖声明的 `features`,以及单包根或选中成员的 `[decisions."<pkg>"]` 表(仅含 `features`,不建立直接编译或链接边)。一条决定只决定它点名的组,未点名的组仍按请求或 `default` 求值;决定中的普通 feature 仍保持可加性。该特性裁决与普通 feature 注入仅作用于声明了 `[feature-mutex-groups.*]` 的包;对未声明互斥组的包,`[workspace.dependencies]` 中 `override = true` 的 `features` 保持 §9 第 15 条既有语义,不向未以 `workspace = true` 继承的边注入特性。`[decisions."<pkg>"]` 指向目标依赖图中不存在的包或未声明 `[feature-mutex-groups.*]` 的包时实现**必须**给出警告,`--strict` 下**必须**拒绝。依赖库中的 `override = true` 与 `[decisions]` 均被忽略并给出警告。目标实例与构建程序实例分别求值,目标侧决定不影响构建程序实例。

组成员的 `[feature-deps.<member>]` 与转发延迟到组收敛后展开:显式决定与请求先于纯缺省回落展开,只有胜出成员的源码、宏、flag 与 `[feature-deps]` 生效并进入依赖图、锁文件与实例摘要。平台与默认能力补全加入目标图的包同样参与目标侧互斥特性组解析与延迟展开;不动点轮次耗尽而未收敛时实现**必须**拒绝。`mcpp why features` 与 `mcpp why features --format json` 报告组状态、来源及请求详情;optional 组零成员激活时文本报告 `group <name>: none active (optional; no request, no default)`。`--locked` 仍只校验包版本解析,不校验特性选择。

**状态:已实现(mcpp 2026.12.18.1,mcpp#1071)。**

## 9. 工作空间继承与构建需求的作用域

1. 工作空间成员**必须**恰好接收一次 `[workspace.package]`、`[workspace.build]` 与
   `x.workspace = true` 条目的继承,无论它是命令构建的包、带 `[package]` 的工作空间根
   自己的 `path` 依赖所到达的成员、另一个成员的 `path` 依赖、通过 `git` 引用的托管在
   git 上的工作空间的成员,索引包归档内的成员(描述符的 `mcpp` 字段指向该成员的
   清单),还是工作空间之外的工程或构建程序经 `path` 到达的成员。后三种情况按成员自己的
   工作空间继承:自成员的目录向上、在它的容器(git 检出,索引归档的安装根,否则文件系统)
   之内最近的、`members` 列出它的工作空间根,相对路径以该根为锚点;在归档内查找工作空间根时
   **禁止**越出该版本的安装根(经 `path` 到达的成员 mcpp >= 2026.12.20.1,mcpp#1099)。工作空间的上下文(它是哪个
   工作空间、工作空间根在哪里)取决于清单**在哪里**,与命令走的是哪条分支无关——带
   `[package]` 的工作空间根按自身构建时,同样要在解析任何依赖之前建立这一上下文。
   `-p`/`--package` 首先按成员的包身份(限定名 `<namespace>.<name>`,其次是裸包名)
   为其命名,目录路径与目录名是回落拼法。不在工作空间中的包只由它自己的名字、限定名、`.`
   与它的目录命名,其他值**必须**拒绝(mcpp >= 2026.12.31.1)。带 `[package]` 的工作空间根自己的包是成员
   `"."`,同样恰好一次地接收 `[workspace.package]` 与 `[workspace.build]`,无论命令选中
   的是它、它与其它成员,还是只有其它成员。
2. 向量按工作空间、成员、命中的 `[target.<selector>.build]` 的顺序追加,命中的条件表
   之间按 §3.1.1 的具体程度排序;`defines` 按 §8 的集合语义合并。标量仅在成员未
   **声明**该键时取工作空间的值。
3. 继承**必须**在 `defines` 展开之前、在清单被固定进构建图之前完成。实现**必须**拒绝
   把含有未展开 `defines` 的清单固定进构建图,并报告内部错误。
4. 可继承的 `[build]` 键集合只陈述一次。解析、已知键检查与报错文本**必须**取自同一
   陈述。`[workspace.build]` 与 `[build]` 的这些键**必须**由同一个读取函数读取:一种写法在两张表里
   同样成立(`cxx_runtime` 的表形式及其按角色的值随继承到达成员),值的类型不对是加载错误,**禁止**
   当作未写出(mcpp >= 2026.12.20.1,mcpp#1091)。
5. 读取成员清单的每一条命令**必须**读取继承后的有效清单。
6. 一个包的私有构建需求,包括它的 `include_dirs` 与 `include_dirs_after`,**禁止**到达
   另一个包的编译单元。使用需求只从依赖流向它的消费者,**禁止**从消费者流入依赖。
   一个依赖的编译命令**必须**与构建它的工程无关;依赖缓存键**必须**包含到达该命令的
   全部输入。
7. 工作空间成员的发布形态**必须**自包含:发布的清单写出继承来的值,包括工作空间层
   (第 12 条)按第 12 条的合并规则写进成员自己的表(`[workspace.toolchain]` 写成
   `[toolchain]`,`[workspace.target.<selector>.build]` 写成 `[target.<selector>.build]`),
   工作空间写下的相对路径改写为相对于成员目录,离开成员目录的**必须**被拒绝发布;兄弟成员
   之间的 `path` 边以版本边发布,无法以版本表达的 `path` 边**必须**被拒绝发布。
8. 成员**必须**接收工作空间的 `[workspace.xlings.workspace]` 条目与
   `[workspace.target.<selector>.xlings.workspace]` 的条件行(按行继承,合并时由选择器决定),
   在第 1 条所列的每个位置。接收是隐式的,因为载荷描述的是构建运行的环境,不是依赖图的边。
   成员自己声明的同一个包(身份为 `(namespace, name)`)优先。`[feature-xlings.<f>]` 不共享:
   特性属于声明它的包。
9. 一条 `x.workspace = true` 条目在继承之后仍未解析时,实现**必须**在它进入构建的每个位置
   (根包、`-p` 选中的成员、`path` 与 `git` 依赖、索引依赖)拒绝它,并点名条目所在的表与
   名称。带 `[package]` 的工作空间根按它自己的 `[workspace.dependencies]` 解析自己的
   `workspace = true` 条目。
10. 构建的配置(作用域 C 的键:`[toolchain]`、`[target.<triple>]` 的标量行、`[indices]`、
    `[profile.<name>]`、`[build] dialect_cxxflags` 与 `[target.<selector>.abi]` 等)按以下顺序
    决定,先出现者优先:命令行;被选中成员按第 12 条合并后的配置键,条件行按该构建的目标
    (`--target`,否则 `[build] target`,否则宿主)求值。因此成员只在作为一次构建的根时
    接收工作空间层中的这些键;作为宿主工具构建的成员是其子构建的根,同样接收(§10.1)。
    同一张构建图中的成员,求值后的配置**必须**相等;不相等的**必须**分到不同的图;只在其他
    目标上不同的成员**必须**在同一张图中。`mcpp test` 不能一起规划这些成员时(mcpp >= 2026.12.31.1):拒绝指明的
    成员单独处理,没有指明成员时对半划分;分开的原因与组数**必须**在运行的末尾写出。规划成员的根**必须**携带成员的条件配置行,以与成员
    相同的上下文求值。`[build] dialect_cxxflags`(及其条件形式
    `[target.<selector>.build] dialect_cxxflags`)同样是根位置的键:它是 §3.1
    所述的图级联方言开关,只在包作为一次构建的根时被渲染并到达命令。与前三项相同,
    一个包声明它不被诊断——一个依赖包为自己将来作为根的构建合法地声明这些键,这一条
    只是把已有行为写成明文规则。

11. 一个包的 `ldflags`(含其构建程序的链接指令)是它的使用需求,按第 6 条只流向消费者。
    根包自己的程序与共享库以根的链接行链接:根包的 `ldflags` 与它所到达的每个包的
    `ldflags`。其它包拥有的共享库**必须**以图级链接 flag 加上其拥有者所到达的包的
    `ldflags` 链接,**禁止**接收根包或无关包的私有 `ldflags`。图级链接 flag 是 profile 的
    `ldflags` 与 `[target.<selector>.abi]` 为链接渲染的词;它们到达每一个镜像。

12. **前缀即语义(W1–W7)。** 一份清单中,`workspace.` 之外的每张表只说本包:P、U、M 键作用于
    本包,C 键是本包作为构建的根时的配置;`workspace.` 之内的每张表只说成员。可共享的表 `X`
    有镜像 `[workspace.X]`:`[workspace.package]`、`[workspace.build]`、
    `[workspace.dependencies]`、`[workspace.toolchain]`、`[workspace.indices]`、
    `[workspace.profile.<name>]`、`[workspace.target.<selector>]`(及其 `.build`、`.abi`、
    `.runtime`、`.xlings.workspace`)、`[workspace.xlings]`。镜像的键、子表与选择器与 `X`
    相同,由读取 `X` 的同一读取器读取;描述一个包的键(`targets`、`dependencies`、
    `requires_abi`、`allow_host_libs`、`.build` 的 `sources` 与 `flags`、`[workspace.xlings]`
    的 `subos`)**必须**被拒绝;`[workspace]` 下的未知表**必须**被拒绝。合并规则只由键决定:
    标量在成员**声明**了该键时取成员的值;向量追加,工作空间在前;`defines` 按 §8 的集合语义;
    命名表(`profile.<name>`、`target.<triple>`)逐键合并;条件行逐行继承,工作空间的行在
    成员的行之前;成员自己的 `[toolchain] default` 覆盖工作空间的全部平台条目;相对路径以
    写下它的清单所在目录为锚点。不带 `[package]` 的工作空间根上的包表(`[build]`、
    `[targets]`、`[dependencies]`、`[features]`、`[resources]`、`[test]`、`[hooks]`、
    `[runtime]`,选择器的 `.build`、`.abi`、`.runtime`、`.targets`、`.dependencies`)不作用于
    任何包,实现**必须**给出警告,`--strict` 下**必须**拒绝;同一张表在这样的根上同时写在根位置
    与 `[workspace.X]` **必须**被拒绝。
    合并之后,生效的 `[indices]` 中两项指向同一位置(规范化后的同一目录,或同一仓库的同一 pin)时,
    该位置被向提供者登记两次,它的每个包成为同一名字的两个候选;登记索引的命令(构建与
    `mcpp index update`)**必须**拒绝,只读索引文件的 `mcpp add` 不登记,不受此限。消息写出两项、该位置与修正,原因
    token 为 `index-location-named-twice`(docs/50)。**已实现**(mcpp >= 2026.11.22.1;此前到提供者安装时
    才以 ambiguous 失败,不指明两项)。
    `[indices]` 的一项以 `path` 指向一个目录时,它提供整个命名空间;写 `overlay = true` 时它只提供
    目录所含的包,命名空间的其余部分按没有这一项时的来源回答,两处都提供的包**必须**被拒绝,点名该项
    (mcpp >= 2026.12.20.1,mcpp#1080)。`overlay` 只属于 `path` 项;索引项之外的键**必须**被报告。
    `[indices]` 的一项以 `url` 指向一个仓库时,实现**必须**按该项陈述的引用读取它:`rev`、`tag`、`branch` 中最强的一个,
    都没有时为远端的缺省分支。工程持有的副本**必须**陈述它来自哪个地址与哪个引用;与该项不同的副本**禁止**被当作它读取,
    联网时重新获取,离线时以 `offline-download-required` 拒绝。构建不更新已有的副本,更新由 `mcpp index update` 进行,且只
    作用于没有 `rev` 与 `tag` 的项。**已实现**(mcpp >= 2026.12.22.3;此前引用被忽略,更换地址或移除副本后仍读取旧内容或
    不再获取,mcpp#1116、mcpp#1117、mcpp#1118)。
13. **按位置读取(兼容,自 mcpp 2026.10.10.1 弃用,自 mcpp 2028.1 移除;docs/51 的弃用登记表,
    `workspace-position`)。** 工作空间根上没有 `[workspace.X]` 写法的 `[toolchain]`、
    `[indices]`、`[profile.<name>]`、`[target.<triple>]` 标量行与 `[xlings]`、
    `[target.<selector>.xlings]` 条目,仍按 mcpp 2026.10.8.1 的规则到达成员(成员的
    `[toolchain]` 整体替换根的,同名的行与 profile 整体替换,`[indices]` 只到达未声明任何索引
    的成员)。每次使用**必须**给出警告 `manifest/workspace-position` 并写出 `[workspace.X]`
    写法;在带 `[package]` 的根上,只在成员确实经由这一读法得到值时给出;对作为依赖到达的成员,
    只在构建的根位于该工作空间之外时给出。
14. **`[xlings.overrides]` 属于构建的根。** `[workspace.xlings.overrides]`(与按位置读取的根自己的
    `[xlings.overrides]`)只给作为构建之根的成员,不给作为依赖到达的成员,与 `[workspace.toolchain]`
    相同。
15. **`[workspace.dependencies]` 的继承。** 成员以 `x.workspace = true` 继承条目的来源与它请求的
    `features`(工作空间的在前,成员的追加);`default-features` 在成员写出时以成员为准。边上的其余
    请求(`host-module`、`tools`、`artifacts`、`reexport`、`visibility`、`linkage`)属于成员自己的边,
    写在 `[workspace.dependencies]` 中时实现**必须**给出警告,`--strict` 下**必须**拒绝。
    `defines` 不在该列表中:它被继承,工作空间的值是决定,成员边上不同的值是 `define-decision`,
    保留工作空间的值(§8.2)。
16. **虚拟根旁的 `build.mcpp`。** 不带 `[package]` 的工作空间根旁的 `build.mcpp` 不属于任何包,
    不运行;实现**必须**给出警告,`--strict` 下**必须**拒绝。
17. **包实例的目录。** 一个配置的构建目录中,根以外的每个包按实例存放:对象在
    `obj/<包>/<摘要>/`,BMI 在 BMI 目录的 `<包>/<摘要>/`。摘要**必须**是包的配置的函数:声明的
    标志与宏、展开后的包含目录、按 glob 的规则(以规则本身,而不以它匹配到的单元)、生效的特性、
    语言标准,以及它所导入模块的各包的摘要;单元的集合与单元的输出路径**禁止**进入,版本与编译器
    的构建号**禁止**进入。包的构建程序写出的单元,其所在的程序输出目录以第 18 条的角色写法进入摘要
    (mcpp >= 2026.12.20.1,mcpp#1101):两个选择给程序两个目录时,包是两个实例,一个 BMI 路径不会由两处的
    分区写出。实例目录的摘要与缓存键的配置部分由同一个函数产生(2026.11.21.1,mcpp#986)。
    可赋值宏解析后的词是这些标志之一,在采样之前折入(§8.2)。
    因此不同命令或选择对同一个包请求的不同 feature 各自占有一个实例,交替执行时不重新编译;特性
    相同时 `mcpp build` 与 `mcpp test` 共用一个实例。计划使用的实例写在它的 `uses.list` 中,
    该文件的时间是计划最近被使用的时间;`instances.tsv` 记录每个实例最近被构建使用的时间。
    `mcpp clean --stale` 删除没有构建记录写明且窗口内未被使用的计划,以及没有计划写明且窗口内未被
    使用的实例;保留的计划写明的实例**必须**保留(2026.12.29.1,mcpp#1159;此前计划与其配置同存)。
    二者都在排他持有构建目录锁时进行(SPEC-011 §2 第 9 条)。
18. **键中的路径按角色出现。** 缓存键中的路径**必须**以其角色写出:`<store>`(每一个存储根)、
    `<pkg>`(包的根)、`<out>`(构建程序的输出目录);绝对路径**禁止**进入键。来源被命名的包
    (索引的版本、git 的提交、路径依赖的内容摘要)的构建程序,其输出目录**必须**位于
    `<home>/build-cache/v1/out/<包>@<版本>/<键>/out`,键为该包不含输出目录一项的配置键;同一
    身份的输出由所有工程共用,运行时持有该目录的文件锁。进程继承的 `PATH` 后缀,包括 MSVC ABI 上
    `MCPP_TOOL_ENV` 里 `PATH` 行末尾的同一后缀,不进入该键;程序以 `mcpp:rerun-if-env-changed` 点名的
    变量进入该键,契约变量除外:`PATH` 与 `MCPP_TOOL_ENV` 之外,契约的每个变量(如 `MCPP_TARGET`、
    `MCPP_KERNEL_ABI*`)已以引擎给出的值逐字进入该键,子进程收到的也是该值,点名它们不改变键,
    也不进入名单。第一次点名的运行留在不含这些名字的目录,其后每次构建按名单中的当前值选择目录,
    每个值一个目录,名单只增不减。构建程序收到 `MCPP_OUT_DIR` 并可以把它
    写进生成的文件,因此位置是内容的一部分,由身份决定。打包的一遍(`mcpp pack` 的 `--pkg-format`)中运行的
    构建程序**不**在其中:它写出的是打包请求与成员的暂存树的函数,二者不在键中,其输出目录在工程中。
19. **`[build] memory_threshold`。** 编译执行器启动编译器之前读取系统的可用内存:低于该值时等待
    同一构建中已运行的编译器结束,不结束它们。没有其他编译器运行时**必须**立即启动;多个编译器等待时
    每次启动一个;等待满一分钟时启动。有步骤等待满一秒的构建在结束时说明(mcpp >= 2026.12.31.2)。值为大小(`"2GiB"`、`"512MiB"`、`"1.5GB"`)或字节数,`0`
    不等待。取值按 §2 的四层:`MCPP_MEMORY_THRESHOLD`、清单的 `[build] memory_threshold`、机器的
    `config.toml` 的 `[build] memory_threshold`、引擎的 1 GiB。它是配置键(作用域 C),不进入包的
    配置。无法读出的值被报告,并取下一层。系统不告知内存时,执行器**不**等待,`jobs = "auto"` 与
    未写明的并发数只由处理器给出,未知的内存**禁止**被读作没有内存;构建以 `build/memory` 说明这一点,
    除非并发数已写明且阈值为 `0`(v1.38)。处理器与内存**必须**是这个程序被允许使用的量,原生与 ok 映像形态
    的 mcpp 取同一定义(mcpplibs.os 的宿主契约):处理器是程序可以运行的那些,以控制组的 CPU 配额为界;
    内存总量以控制组的上限为界;可用内存是系统的估计与受限控制组"上限减工作集"的较小者,工作集不含可回收的
    文件缓存。`mcpp build --verbose` **必须**写出这些数、预算、起约束的一项与同时运行的编译器数(v1.38)。
20. **依赖的调试信息。** `[profile.<名>] dependency_debug` 陈述来自存储与 git 的依赖的调试信息:
    `true`(与 profile 的 `debug` 相同)、`false`(不带调试信息)、`"lines"`(只带行表:GCC 与
    Clang 的 `-g1`/`-gline-tables-only` 一类,由工具链行给出)。省略时,`dev` 与 `debug` 在
    `debug` 打开时取 `"lines"`,其余 profile 取 `debug` 的值。它只作用于这两类依赖,工作空间的
    成员与路径依赖保持 profile 的 `debug`。选出的标志进入依赖的配置,因此依赖在缓存中另有条目。
    其他取值被拒绝。
21. **`[build] allow_host_tools`。** 构建取自机器 `PATH` 而不取自 home 的 store 的引导工具,`"ninja"` 与
    `"patchelf"`;其他名字被拒绝。取值按 §2 的四层:`MCPP_ALLOW_HOST_TOOLS`(逗号分隔,`none` 为不取)、清单的
    `[build] allow_host_tools`、机器的 `config.toml` 的同名键、引擎的空列表。它是配置键(作用域 C)。
    被开启的工具在 `PATH` 中找到时使用,并作为宿主输入在一个工程中提示一次(键含路径与版本);找不到时取 store 的。
    patchelf 只在 mcpp 打包时由 mcpp 运行,构建不要求它存在。被开启的 ninja 代替 mcpp 链接的 ninja 执行构建图,两者**必须**
    能在同一个构建目录上交替使用(mcpp >= 2026.12.24.1,SPEC-011 §5 第 4 条)。
22. **`[build] offline`。** 为真时构建不使用网络:载荷取自 home、下载缓存与第 23 条的归档目录。取值按 §2 的
    四层:`--offline` 与 `MCPP_OFFLINE`(`0` 为关闭)、清单的 `[build] offline`、机器的 `config.toml` 的同名键、
    引擎的假。它是配置键(作用域 C),在 `mcpp.toml` 与 `config.toml` 中同名同义;一次规划的值在开始时陈述为
    `MCPP_OFFLINE`,该规划及其启动的程序读同一个值。与第 21 条相同,值不同的成员按第 10 条分到不同的图;工作空间
    的各图依次规划,每张图陈述其根的值,根未写时取机器的值,不沿用前一张图的。离线而所需载荷不在 home 时:没有归档目录则不询问任何来源
    (`offline-download-required`),有则询问下载缓存与这些目录(`artifact-unavailable-offline`)。
23. **`[xlings] archives`。** 归档目录的列表,按 sha256 在网络之前询问,离线时代替网络。取值按 §2 的四层:
    `MCPP_ARCHIVES`(分隔方式与 `PATH` 相同)、清单的 `[xlings] archives`(相对于清单所在目录)、机器的
    `config.toml` 的同名键(相对于该文件)、引擎的空列表;只读构建的根。清单写明的工程之外的目录是机器的事实,
    在一个工程中提示一次(`machine-path-in-manifest`)。
24. **profile 的编译词的作用域。** `[profile.<名>] cflags`、`cxxflags` 是根位置的键:到达构建的根(根包、被选中的
    成员)的单元,与 `[build] cflags`、`cxxflags` 相同;作为依赖被编译的成员与路径依赖不收到它们。`opt`、`debug`、
    `ndebug` 与 `ldflags` 到达整张图。`[profile.<名>] dialect_cxxflags` 的含义与到达范围与 `[build] dialect_cxxflags`
    相同(标准库模块的预编译、扫描与每个 C++ 单元),在其后追加;工作空间层的 profile 同样接受,按第 12 条合并。
    需要整图一致的词(检测器、体积选项)写进它。C 单元没有对应的键:整图一致是 BMI 与标准库模块对 C++ 单元的
    要求,C 单元之间没有这种耦合,包的 C 编译词是包自己的。profile 中这些键与 `opt`、`debug`、`lto`、`strip`、
    `ndebug`、`trim_paths`、`bmi_cutoff`、`split_debuginfo`、`dependency_linkage`、`dependency_debug` 之外的键
    **必须**被报告并忽略。使用 `dialect_cxxflags` 的清单应当陈述 mcpp 下限:更早的版本不读这个键。
25. **依赖头目录的属性由来源决定(mcpp >= 2026.12.20.1,mcpp#1095)。** 来源不可变的依赖(索引的版本、git 的提交)的
    包含目录,与它经使用需求带来的目录,以系统头进入消费方的编译:GCC 与 clang 为 `-isystem`,`cl.exe` 为
    `/external:I` 加 `/external:W0`,排在全部 `-I` 之后;层的供给者的目录同为系统头,排在依赖的之后、工具链
    自带的之前,标准库模块的预编译用同一组目录。层的目录按层由上至下排列(C++ 库、编译器运行时、C 库、内核
    接口),依赖边也带来的层目录仍在该层的位置(mcpp >= 2026.12.29.1)。路径依赖与工作空间成员是工程自己的
    代码,保持 `-I`,它带来的目录保持到达时的属性。没有新键;要看依赖头文件中的诊断,在 `[build]` 中写
    `-Wsystem-headers`。系统目录中有工程自己的树(经路径读入的层的供给者)时,该单元的依赖文件记录系统头
    (`-MD`),这些头文件的改动仍使单元重新编译。
26. **产物的路径由请求决定(mcpp >= 2026.12.29.1,mcpp#1156、mcpp#1163)。** 构建成功后,程序与库,以及构建放在它们
    旁边的文件,**必须**位于 `target/<目标>/<profile>/bin/`。`<目标>` 是构建所针对的目标的规范名字,本机构建同样写出;
    `<profile>` 是 profile 的名字。路径**禁止**写出工具链、指纹、级别(第 27 条)或历史;三级、各平台、本机与交叉
    使用同一条规则。工作空间的全部成员使用工作空间根的 `target/`,成员的产物位于 `bin/<成员>/`:`<成员>` 是它的包名;
    另一成员有同一个包名,或根包有同名的程序或测试时(mcpp >= 2026.12.31.1,mcpp#1176),是带命名空间的包名。这个
    名字由整个工作空间决定,**禁止**随命令选择的成员而变;没有命名空间可用的成员与该程序一起规划时**必须**以原因码
    `product-directory-collision` 拒绝。放置在构建成功之后
    进行,以改名替换,可行时为硬链接;失败的构建**禁止**改变任何一份;不再由任何目标产生的产物**必须**移除。
    `Finished` 写出这个路径,结果记录以 `productPath` 写出它。引擎自己的目录位于 `target/.build/<键>/`,每个配置一个,
    其名字与内容不属于契约;使用者从结果记录的 `path` 与 `compileDatabase` 取得其中的文件。先前版本的目录
    `target/<三元组>/<键>/` 在首次构建时改名接续。`debug` 是 `dev` 的别名,工程自己陈述 `[profile.debug]` 时除外;
    既不是内建也不由工程陈述的 profile 名**必须**拒绝。
27. **`[build] reproducibility`(mcpp >= 2026.12.29.1)。** 一次构建对其输入的固定程度,取三个词之一:
    | 级别 | 接受的输入 | 引擎的目录 |
    |---|---|---|
    | `"strict"` | 来自生态且与 `mcpp.lock` 一致的(`--locked` 与 `--managed-only`);警告即错误;`trim_paths` 缺省打开 | 每一组完全相同的输入一个 |
    | `"default"` | 生态优先,其他来源逐项报告 | 每个配置一个,随时间接续(第 17 条) |
    | `"relaxed"` | 同 `"default"` | 每个目标与 profile 只留最近一次构建使用的一个 |

    级别**禁止**改变编译什么,也**禁止**改变产物的路径。取值按 §2 的四层:`--reproducibility` 与
    `MCPP_REPRODUCIBILITY`、清单的 `[build] reproducibility`、机器的 `config.toml` 的同名键、引擎的 `"default"`。它是
    配置键(作用域 C)。其他词**必须**拒绝,并指明写在哪里。
28. **构建缓存的占用(mcpp >= 2026.12.29.1,mcpp#1153)。** 条目的文件写入后不再改变;包、单元与标准库模块的条目中字节
    相同的文件**应当**只存一份,条目以硬链接指向它。共用之前**必须**比较字节,哈希相同不是依据;不能建立链接时条目
    保留自己的副本。条目的记录文件(其时间为最后使用时间)**禁止**共用。机器的 `config.toml` 的 `[cache] max_size`
    (缺省 `"50GiB"`,`0` 为没有上限)是缓存占用的上限,相同的内容计一次。占用超过上限时,构建之后的回收(每三小时至多一次)
    按最后使用时间由远及近移除条目,直到不超过上限;最近三小时使用过的条目与标准库模块**禁止**因此移除,上限因而不能满足
    时**必须**说明。保护的时间以一次构建可能的长度为准:以一天为准时,一天的写入超过上限的机器上没有上限(实测上限 50 GiB
    的缓存占用 132 GiB,其中 104 GiB 三小时内没有使用)。无法读出的大小被报告,并取缺省值。

**状态:已实现(第 1 至 7 条 mcpp 2026.9.25.1;第 8 至 10 条 mcpp 2026.9.27.1,mcpp#713、
#714、#710;第 10 条的 `dialect_cxxflags` 为 mcpp 2026.9.28.1,#717;第 1 条的根包、第 10 条的
`[profile.<name>]` 与第 11 条为 mcpp 2026.10.5.2,#771;第 7、8、10 条的工作空间层与第 12、13 条为
mcpp 2026.10.10.1,#785、#786;第 14 至 16 条与第 13 条的依赖位置为 mcpp 2026.10.11.1,#797;
第 17 条为 mcpp 2026.11.19.1,#953,其摘要为配置的函数与第 18 至 23 条为 2026.11.21.1,mcpp#986、
#802、#927、#988、#990;第 24 条为 mcpp 2026.11.27.1,mcpp#1025;第 26 至 28 条为 mcpp 2026.12.29.1)。**

## 10. 依赖的程序

一条依赖边可以取得依赖包的 `bin` 目标,而不链接它的代码。取得的方式由边决定,因为程序
在哪台机器上运行决定了它为哪个目标构建。

### 10.1 `tools`:在构建机器上运行的程序

`x = { ..., tools = ["<bin>"] }` 取得依赖为构建机器构建的程序:它在一次嵌套的子构建中构建,
发布到全局工具库,构建程序以 `mcpp::dep_bin("<x>", "<bin>")` 取得路径。

- 子构建的工具链由请求它的构建决定一次:`--toolchain`(`MCPP_TOOLCHAIN`)优先;否则取
  工具包自己的声明——应用它所在工作空间的根位置键(§9 第 10 条)之后,先宿主行的
  `toolchain`,再 `[toolchain]`;都没有时取请求方为构建程序使用的宿主工具链。目标平台自己的工具
  (其版本组的成员)例外:宿主工具链与平台所陈述的工具链属于不同的命令方言(GNU 与 MSVC)时,取平台
  所陈述的工具链(mcpp >= 2026.12.27.2,mcpp#1152)。决定的结果
  传给子构建,并写入工具库的键,因此键与产物不会不一致。
- 工具库键中的源树摘要不包含带有自己 `mcpp.toml` 的子目录:工作空间根作为工具包时,其成员
  的改动不使工具重建。工具包的清单写明的源文件与头文件目录属于它,位于其目录之外时同样使工具重建
  (SPEC-001 §10.4 第 1 条)。条目陈述构建所读的文件,工具在所读内容改变时重建,在其他源文件与头文件改变时
  不重建(SPEC-001 §10.4 第 11 条,mcpp >= 2026.12.29.2)。

**状态:已实现**(mcpp#355;工具链的决定与源树摘要自 mcpp 2026.9.27.1,mcpp#710、#705)。

### 10.2 特性的 `tools`

`[features.<f>] tools = ["<bin>"]` 陈述启用特性 `f` 需要本包的程序 `<bin>` 在构建机器上
运行。启用该特性的依赖边,等同于在边上写了 `tools = ["<bin>"]`;不启用时不构建。条目
**必须**指名本包的一个 `bin` 目标,否则清单在加载时被拒绝,消息列出本包的 `bin` 目标。
图中链接了本包宿主模块、且本包构建程序实例上该特性激活的每个构建程序都可见该程序,包括经另一个包
到达本包的消费方(SPEC-007 R6.3)。

**状态:已实现**(mcpp 2026.9.27.1,mcpp#709;到达链接本包库的每个构建程序:mcpp 2026.11.19.1,mcpp#955)。

### 10.3 `artifacts`:随消费方发布的程序

`x = { ..., artifacts = ["<bin>"] }` 取得依赖的 `bin` 目标,以**消费方**的目标与 profile
构建,作为消费方计划中的一个链接单元,输出到消费方的 `bin/`。

- 只经 `artifacts` 边到达的包的代码不链接进消费方;同一个包另经普通边到达时照常链接。
- 该程序以它自己的闭包链接:它的包、经依赖边与 `requires` 到达的包(供给者由谁选定不论),以及这些包的链接参数;
  消费方的链接参数不进入它(§9.6)。
- 构建程序的 action 以 `${mcpp.artifact:<x>/<bin>}` 引用该程序的路径,可用于命令与输入;
  名称不对应一个 `artifacts` 条目时,规划失败并点名该占位符。
- `mcpp run` 不选择该程序;`mcpp pack` 把它放在消费方程序旁。
- 交叉构建(`--target`)中该程序为目标构建,与 `tools` 为构建机器构建相对。

**状态:已实现**(mcpp 2026.9.27.1,mcpp#711)。

## 11. 链接期优化与导出发现

1. `lto = true` 在每一个能兑现它的编译器上兑现:gcc 与 clang 以 `-flto` 编译与链接,cl.exe
   以 `/GL` 编译、以 `/LTCG` 链接与归档。一个行无法兑现时**禁止**声称兑现。
2. `[targets.<n>] windows_auto_export` 区分「省略」与「陈述 `true`」。在 cl.exe 上 LTO 生效
   时,导出需要被发现的 PE 共享库:
   - 省略该键:其对象所来自的包以 `/GL-` 编译,DLL 仍以 `/LTCG` 链接,构建报告一次降级;
   - 陈述 `true`:规划期拒绝(`lto-export-discovery`);
   - 陈述 `false`:不受影响。
3. 写进这类 DLL 所链接的包的 flag 中的 `/GL`,无论 LTO 是否生效,都在规划期被拒绝。
4. `mcpp pack` 产出的静态库**禁止**携带 LTO 中间表示;其对象不以 LTO 编译,构建报告一次。
5. `[test] windows_code_page` 为所发现的每个测试程序陈述 Windows 代码页,取值与 target 键相同。
6. `windows_long_paths`(target 键与 `[test]` 键)陈述 PE 可执行文件是否声明 `longPathAware`;作为 host 工具构建的程序默认 `true`,其余默认不声明;写在库目标上被拒绝。

7. **精确的导出名。** `exports` 中不含通配符(`*`、`?`、`[`)的条目是精确名,表示宿主按这个名字进入镜像(Java
   进程的 `JNI_OnLoad`、Python 的 `PyInit_<名>`、插件宿主的入口),它**必须**有定义;含通配符的条目是模式,只收窄
   发布的集合,可以不匹配任何符号。精确名是链接器层面的符号名:C++ 的名字写修饰后的形式,或以 `extern "C"` 定义。
   ELF 的共享镜像在链接后读取其动态符号表核对;Mach-O 的链接器本身拒绝未定义的导出名;PE 的 `.def` 由对象定义的
   符号写出。自 mcpp 2026.11.27.1 起,未定义的精确名以弃用项 `unmatched-exact-export` 报告(docs/51),到期之后是
   构建错误。
8. **依赖包的共享库的名字。** 依赖包的共享库以包的限定名命名,规整方式与对象目录相同(`.` 与 `/` 换为 `_`):
   `compat.sdl3` 的目标 `sdl3` 是 `libcompat_sdl3.so`,名字与包不同的目标在包名之后加 `_<目标>`。缺省命名空间的包
   以包名拼写,即它作为裸键的写法:与包同名的目标是 `libdepShared.so`,不同名的目标是 `libdep_depshared.so`。根包与被选中成员的共享库保持目标名;`mcpp pack` 由 `lib` 目标写出的共享库与由索引
   制作的包取依赖它的构建所取的名字(SPEC-014 §4.8,mcpp >= 2026.12.26.1)。陈述的 `soname` 是它被加载的名字。一次构建中两个共享库以同一个名字加载时,规划**必须**拒绝
   (`soname-collision`)。

**状态:已实现(第 1 至 6 条 mcpp 2026.10.5.2,#770;第 7、8 条 mcpp 2026.11.27.1,mcpp#982、#975)。**

## 12. 依赖的库与配置

一条依赖由两条轴描述:**段**决定它服务的配置,**边上的请求**决定需要的产物。

1. **配置。** `[dependencies]` 与 `[dev-dependencies]` 的条目服务目标配置;`[build-dependencies]`
   的条目服务声明它的包的构建程序配置。配置沿 `[dependencies]` 继承:一个服务构建程序的包,其
   `[dependencies]` 同样服务构建程序。边的配置取自该条声明所在的表,不随依赖链传递;一个包在
   某配置中是否有实例,由从根出发、经过该配置的边的可达性决定。
2. **实例。** 一个包在一次构建中可以有目标实例与构建程序实例。一份清单在两张表中写同一个包,
   得到两条边、两个实例,实现**禁止**把它们合并为一条边。
3. **一个程序一个版本。** 解析的范围是程序:目标配置(命令选择的成员、它们经 `[dependencies]`
   到达的包与平台加入的包)是一个范围;每个构建程序(一个包的 `build.mcpp` 或其规则合成的程序、
   平台的插件)以该包的 `[build-dependencies]` 及其闭包为一个范围,名为 `build:<包>@<版本或来源>`。
   一个范围内的请求按 §4、§7 合并,一个包一个版本;不同范围的同一个包各有记录,互不约束。根的
   `override = true`(根的依赖表、`[workspace.dependencies]` 与本次构建选中的成员的依赖表:成员是其构建的根)
   对所有范围生效;其中相对 `path` 以声明它的清单所在目录为锚点解析,指向同一路径对象的两处声明视为同一来源。两处这样的声明以不同的版本或来源覆盖同一个包时**必须**拒绝,消息写出两处声明
   (2026.12.6.2 起,mcpp#1045;此前成员的覆盖只回答它自己的请求);两处来源相同但 `features` 不同的根级 `override = true` 声明均被保留,以供 §8.3 互斥特性组裁决读取与检测冲突决定(mcpp#1071)。构建程序范围已取得一个包时,新的请求接受该版本则**必须**保持它;
   否则,以及首次取得时,**必须**取目标或另一个程序已取得、且该范围对这个包的全部请求都接受的最新
   版本,没有时取索引中满足它们的最新版本。目标的请求(包括平台补全依赖图时加入的层与能力缺省,
   SPEC-013 §4.3,SPEC-002 §3.6)**必须**先于任何构建程序的请求解析;一个构建程序的请求先于它所
   持有的包的构建程序的请求解析。合并以另一个版本取代一个版本时,被取代的版本在该范围中做出的
   请求**必须**撤回;版本所在的槽位改为新版本时,旧版本的构建程序一并撤回,新版本的依赖表与构建
   依赖按首次遍历的读法遍历。此后的合并又回到被取代的版本时,该版本的请求恢复有效,**必须**同样遍历。
   不带运算符、与一个已发布版本相同的写法是确切版本,同一个包的其他请求有多少个都不改变它的含义;三个或更多
   请求中的确切版本互相排斥时,取其中最新者,并以 warning 写出每一个请求及其请求者(以上两条自 mcpp 2026.12.31.1;
   此前这样的写法与其他请求合并时读作兼容范围)。没有冲突的构建因此在目标实例与构建程序实例上取同一版本;两个版本只在
   两个程序之间并存,锁以 `+b` 条目记录(SPEC-013 §15.1)。一个范围内不能合并的两个请求被拒绝,
   消息**必须**写出该构建程序(`the build program of <包>`)与每个请求者。**状态:已实现**(mcpp
   2026.11.19.1,mcpp#972;此前一次构建的所有范围共用一张解析表,两个构建程序的不同版本被拒绝)。
4. **按配置激活特性。** 目标实例的特性只由服务目标的边请求;构建程序实例的特性只由服务构建程序
   的边请求。特性声明的载荷(`feature-xlings`)服务这次构建,取两者的并集。构建程序实例的
   公开 include 目录、接口宏定义与链接 flag **禁止**进入目标的编译与链接。
5. **产物。** `[build-dependencies]` 的条目在没有列出 `tools` 或 `artifacts` 时请求包的库;
   `host-module = true` 在它们之外再请求库,`host-module = false` 不要库;请求声明了 `rule_module`
   的特性即请求库。两者都未列出的条目**应当**省略 `host-module`,写出 `true` 只是重述默认值。`host-module` 的名字来自它只表示接口根模块的时期,按 §5.2 不改名;它的含义
   是"构建程序使用这个依赖的库":公开模块可导入、公开头文件可见、对象参与链接。在
   `[dependencies]` 中,库就是这条边的含义。
6. **构建程序图。** 一次构建中宿主工具链与 C++ 标准相同、且在共有的包上版本相同的构建程序,是同一张
   图的成员;两个程序取得同一个包的不同版本时,各自所在的图以这些版本命名(第 3 条)。构建的程序
   之间相互比较:只有开发依赖到达的程序**禁止**改变构建的程序所在的图,一个程序在 `mcpp build` 与
   `mcpp test` 下位于同一张图(mcpp 2026.11.19.1)。图中每个库
   按完整的包编译(包含目录、宏定义、特性、依赖、实现单元),构建程序本身由同一个计划编译。程序
   在其身份变化时编译;身份**必须**覆盖引擎版本、工具链、标准、程序文本,以及图中每个包的名字、
   版本、来源、构建程序实例的特性与可原地变化的源码树的内容。
7. **构建插件。** 导入引擎接口(`mcpp.core` 或 `mcpp`)的单元是构建插件单元。插件单元只能出现在
   构建程序实例中;目标实例中出现插件单元时实现**必须**在规划期拒绝并写出依赖链。库中含有插件
   单元的包作为构建的根时,以构建程序配置、为构建机器规划。
8. **兼容读法(docs/51 的弃用登记表)。** `[dependencies]` 中请求 `host-module = true` 或
   `rule_module` 特性的条目按 `[build-dependencies]` 读取(`host-module-in-dependencies`);
   构建插件的库导入其自身 `[build-dependencies]` 中以 `host-module = true` 写出的包时,该条目同时
   读作插件的 `[dependencies]`(`plugin-imports-from-build-dependencies`)。两者自 mcpp
   2026.10.11.1 弃用,自 mcpp 2028.1 移除;每次使用在可编辑的清单处**必须**给出警告。

**状态:已实现(mcpp 2026.10.11.1,#797)。**

## 13. Windows 资源的归属

1. `[resources]` **必须**只作用于声明包自己拥有的可执行程序与共享库，包括未被直接选择、
   通过 `artifacts` 构建的程序以及普通依赖共享库。image 的归属按限定包身份决定，
   **禁止**按 target 名称推断或将根包视为所有 image 的拥有者。
2. 依赖资源**禁止**传播到消费者 image。静态库没有自己的 PE image，其资源不自动合并进
   消费者。测试 image 只接收现有测试 manifest 规则所允许的内容。
3. 声明文件的存在性校验与资源编译分开：校验对所有目标生效；编译只对 PE 目标生效。
   本次计划未生成的 target 不参与 image 的 manifest 冲突检查。

**已实现**(mcpp >= 2026.10.21.1,#826)。

## 14. 程序起点与镜像入口

入口分为两层(mcpp 设计 2026-10-26 §24):**程序起点**是程序代码开始执行的翻译单元,
属于程序;**镜像入口**是启动者进入镜像的符号(ELF `e_entry`),属于面向启动者的一层。

1. `[targets.<n>] kind = "entry"` 声明一个入口目标:一个只作为其他程序起点的翻译单元。
   它**必须**陈述 `main`(文件);可以陈述 `start`、`windows_entry`、`cflags`、`cxxflags`、
   `defines`、`required_features`;陈述产物的键(`soname`、`exports`、`linkage`、
   `windows_auto_export`、`windows_subsystem`、`windows_code_page`、`windows_long_paths`)
   **必须**被拒绝。入口目标不产生链接单元;它的文件**禁止**链入未选择它的映像。只声明
   入口目标的包仍按源文件推断库或程序目标。
2. 程序目标的 `main` 可以写为 `{ from = "<依赖>/<入口>" }`。`<依赖>` 是本清单依赖表中的键
   (测试另含开发依赖),或本包自身的名字;`<入口>` 是该包的入口目标。入口翻译单元
   **必须**在提供方的上下文中编译(其头文件目录、模块接口、标志与入口目标自身的标志),
   并链入选择它的程序。未知依赖、非入口目标、`required_features` 未开启的入口**必须**
   被拒绝并列出候选或所需写法。`from` 与目标自身的 `cflags`、`cxxflags`、`defines`
   并存**必须**被拒绝。
3. 入口目标陈述的 `windows_entry` 由选择它的程序继承;程序陈述不同的值**必须**被拒绝。
4. `[test] main = { from }` 为所发现的每个测试程序提供起点,测试文件作为其普通翻译单元;
   `[test] start` 为每个测试镜像陈述入口符号。
5. `start` 只在没有 C 运行时的镜像(独立目标)上成立;在其他目标上**必须**被拒绝并说明该行
   入口的归属。目标(或 `[test]`)、所选入口目标与依赖闭包中构建程序的 `mcpp:link-start`
   (协议 16)可分别陈述 `start`;陈述不一致**必须**被拒绝并列出全部来源。`start` 使入口符号
   未定义成为链接错误,优先于链接脚本的 `ENTRY()`。
6. 程序目标的 `main = false` 陈述映像没有程序起点:启动者只经映像导出的名字进入它。它在程序目标的表与行表中成立,
   在 `kind = "entry"` 目标与 `[test]` 中**必须**被拒绝;`main = true` **必须**被拒绝。在一个行上它的成立由该行回答:
   程序在该行的形态是共享对象(Android 行上的 `app`)时成立;形态是可执行映像时,只在该行的数据陈述
   `link-without-main`(SPEC-016 §2.1)时成立,链接加入其中的词(`wasm32-emscripten` 为 `--no-entry`);其他行上
   **必须**被拒绝,并说明该行的可执行映像由谁进入(C 运行时、加载器、入口符号)与补救的写法。不写 `main` 仍**必须**
   被拒绝:只有陈述才表示没有程序起点。
7. 同一张表中 `main = false` 与 `start`、`windows_entry`、目标的 `cflags`、`cxxflags`、`defines` 并存**必须**被拒绝:
   这些键描述程序起点,而映像没有。行表的 `main = false` 替换目标在该行的起点,目标表所陈述的起点(文件及其标志)
   在该行不适用;基表的文件仍是其他行的起点,**禁止**作为该行映像的普通源文件。
8. 没有程序起点的映像不是 `mcpp run` 启动的程序:`mcpp run` **必须**拒绝它并说明由其宿主载入;结果记录的产物
   条目写 `entry.main = false`,且没有 `launch`。

**状态:已实现**(第 1 至 5 条 mcpp 2026.10.26.2,mcpp#845;第 6 至 8 条 mcpp 2026.11.20.1,mcpp#981)。

## 15. 运行时文件与发布文件

文件按锚点分为三种(mcpp 设计 2026-11-16 §3):**运行时文件**是程序运行时从自身所在目录读取的文件,锚点是程序所在目录;
**发布文件**随包发布而运行时不读取,锚点是包的根;**运行文件**是一次运行开始时工作目录中应有的文件,锚点是该次运行的
工作目录(SPEC-002 §6、SPEC-017 B1)。

1. `[runtime] deploy` 的条目是字符串或表。字符串即 `{ from = <字符串> }`。表的键为 `from`(必需)、`to`(缺省 `"."`)
   与 `name`;其他键**必须**被拒绝。`deploy_files = [x]` 即 `deploy = [x]`。
2. `from` 相对声明它的包的根,可为引擎唯一的通配符方言(`*`、`**`、`?`、`{a,b}`),与 `sources` 相同。一个匹配放在
   `to` 下,路径取它相对于通配符**固定目录**(第一个通配符之前的目录)的部分;字面路径的固定目录是它的上级目录。
3. `name` 是目的地的文件名,只在 `from` 恰好匹配一个文件时成立。通配符没有匹配,或 `name` 的 `from` 匹配到多个文件,
   **必须**被拒绝并指出包与条目的序号。字面路径在规划时可以不存在(构建程序可能生成它)。
4. 通配符在每次规划时对包内的文件展开,展开的结果进入构建图;此前放置而现在不再放置的文件**必须**从程序旁移除。
5. 路径规则与同一目的地多个来源的规则不变:绝对路径、盘符、空段、`.`、`..` **必须**被拒绝;内容相同的来源合并为一份,
   不同则在构建时拒绝(SPEC-007 R4.2)。构建程序的 `mcpp::deploy(from, to)` 以字面路径声明,协议不变。

6. `[package] license_files` 列出包的许可证与声明文件,相对包的根,通配符方言同第 2 条;未写时取引擎的缺省值
   `{LICENSE,LICENCE,COPYING,NOTICE}*`,空列表陈述没有。打包时的放置与报告见 SPEC-014 §4.5.1。描述符在 `mcpp` 段写
   同名的键。
7. `[pack] include` 只表达本工程其余的发布文件,锚点是工程的根。
8. `[package] agent_skill_doc` 陈述包的作者写给 agent 的说明,`mcpp info <包> --agent-skill-doc` 输出它(SPEC-010 §5)。
   值是相对包的根的路径,或表 `{ path = <路径>, lines = <正整数> }`;表的其他键、绝对路径与含 `..` 段的路径**必须**被
   拒绝。陈述的文件全文输出,表的形式输出前 `lines` 行;未写时取包根的 `README.md`(文件名不分大小写),输出前 100 行。
   读者以 `--lines <n|all>` 覆盖行数。解析符号链接之后不在包内的文件、不是普通文件的路径不被读取;前言(`---` 之间的
   `name`、`description`)不输出。描述符在 `mcpp` 段写同名的键,路径相对载荷的根。`mcpp publish` **必须**拒绝陈述的
   文件不在包中或未被 HEAD 跟踪的发布(`agent-skill-doc-unpublished`),超过 300 行而未给出 `lines` 时给出警告。

9. store 在版本目录中保存的记录——该版本的配方与安装的记录,名字以 `.xpkg` 或 `.xlings-` 开头、直接位于该目录中的项——不是
   包的文件:任何通配符与 `mcpp pack` 都不取它们,写出其名字的模式除外。包自己的以点开头的名字与其他名字相同。目录的通配符
   仍列出配方的目录 `.xpkg` 本身:`include_dirs = ["*"]` 的搜索目录中有它(其中没有头文件),该包与它的每个使用者的编译参数
   因此与较早的 mcpp 相同,升级不使它们重新编译。

**状态:已实现**(mcpp 2026.11.17.1;第 8 条 mcpp 2026.12.6.1;第 2 条的 `?` 与第 9 条 mcpp 2026.12.26.1)。

## 16. 特性的描述与读取

1. 表形式的特性可以写 `description = "<一行>"`,与 `[package] description` 同名同义;描述符内联表的 `features.<f>`
   同样接受。值**必须**是字符串,否则清单在加载时被拒绝。数组简写没有描述。
2. 描述**禁止**改变构建:它不进入任何单元的标志、缓存的身份或构建程序读取的图文档。
3. 一个包的特性只由一个目录项给出(`mcpp::manifest::feature_catalog`):每个特性一项,带名字、是否在缺省集合中
   (含其 `implies` 的闭包)、`implies`、`enables`(`<依赖>/<特性>`)与描述,按名字排序;`default` 本身不是一项。
   机器输出(docs/50 §13)的 `mcpp search` 与 `mcpp why features` 都由它写出。
4. 对索引包某个版本的回答有三种状态:`declared`(取自内联表,或已安装载荷中的清单)、`not-installed`(清单在
   home 未持有的载荷中)、`unreadable`(载荷在而清单读不出)。后两者**禁止**以空列表回答:空列表只表示声明了零个
   特性。查询**禁止**安装(SPEC-010 §5)。

**状态:已实现**(mcpp 2026.11.21.1,mcpp#992)。

## 17. 依赖表与它们的写法

1. 一份清单在四种表中陈述依赖:`[dependencies]`、`[build-dependencies]`、`[dev-dependencies]`、
   `[feature-deps.<特性>]`,以及每种在 `[target.<选择器>]` 下的条件形式。加载、`mcpp add` 与 `mcpp remove` 的编辑、
   `mcpp publish` 的归一化读同一份枚举(`mcpp.manifest.dependency_tables`),三者**禁止**各自列出表。
2. `mcpp add` 写入 `[dependencies]`;`--dev` 写入 `[dev-dependencies]`,`--build` 写入 `[build-dependencies]`。
   `mcpp remove` 以同样的旗标选择表,缺省为 `[dependencies]`。条目:表中已有 `[<表>.<命名空间>]` 表头时写为该节中的
   短键;否则写为 `[<表>]` 中的点号键 `<命名空间>.<名>`,缺省命名空间亦然,同一个包的裸键被它取代(2026.12.4.1 起;
   此前缺省命名空间写裸键)。条目**必须**按键的名字次序放在该节已有的键之间。
   **规范形式**(mcpp#1043,2026.12.6.1 起):同一张表中一个键在点号边界上是另一个键的真前缀时,较短的键写为带引号的键,
   其余的键不加引号;`a.b` 与 `a.b.c`、`a.b.x` 共存时只有 `"a.b"` 加引号。`mcpp add` 写出这一形式,必要时改写表中已有的
   前缀键;此前写出的、给较长的键加引号的形式照常读取。`mcpp add <索引>:<名>`(提供者的包,如 `xim:fx`)写入
   清单已有的 `[xlings.dependencies]` 或 `[xlings.workspace]`,两张都没有时写入 `[xlings.dependencies]`(§4.9),`--when <build|run|dev>` 写出该条目的 `when`;`--dev`、`--build` 用于提供者的包,`--when` 用于
   mcpp 包,都是用法错误。不带版本时写入索引为本系统发布的最新版本的确切版本号;`<名>@` 陈述了版本却没有给出,是用法
   错误(退出码 2)。
3. 清单是 TOML 1.0:同一个键定义两次、点号键或表头伸入内联表、一个键既是值又是另一个键的表,都**必须**作为错误
   拒绝,消息给出两个键与两处行号(2026.12.6.1 起;此前后一次定义生效,或字段并入表)。依赖表中值与表的冲突只在较短的
   键处报告一次,并给出给它加引号的写法(`help: quote the shorter key: "<键>" = <值>`)与其后的同类键的数目。mcpp 自己
   写出的 `mcpp.lock` 按后一次定义读取。机器的 `config.toml` 与系统配置同样按后一次定义读取,并以一条 warning 给出两处
   行号:此前的版本如此读取,而默认文件已有 `[index]`,在其后追加 `[index] auto_refresh = false` 即写出这样的文件;拒绝它
   会使每一条命令(连同 `self doctor`)都不能运行。一个由点号键定义的表又被表头重新打开(或反之)是 TOML 1.0 的错误。mcpp 合并两者读取,并以弃用项
   `reopened-dotted-table` 报告(docs/51);编辑该表时,表头下的条目改写为点号键,表头移除。编辑**禁止**写出这种
   重复定义。
4. 发布的清单中,每一种表里离开包目录的 `path` 依赖由其版本代替;工作空间的成员无论目录在何处,都以它的版本发布,
   位于包目录内的成员同样如此。
5. 一个包是不是构建插件由它的源文件回答(其库导入 `mcpp.core`,§12),不另设清单键。写在 `[dependencies]` 中的构建
   插件按 §12 的兼容读法(`host-module-in-dependencies`)读作构建依赖,报告给出 `mcpp remove` 与 `mcpp add --build`
   两条命令。

**状态:已实现**(mcpp 2026.11.27.1,mcpp#962、#964、#993;第 2 条的完整身份与名字次序 mcpp 2026.12.4.1;第 2 条的
规范形式与提供者的包、第 3 条的重复定义 mcpp 2026.12.6.1,mcpp#1043)。

## 18. 特性向依赖的转发

1. 特性以 `<依赖>/<特性>` 记号打开本包某个依赖的特性,按第一个 `/` 切分。`<依赖>` 是本清单某张依赖表所写的键
   (`[dependencies]`、`[build-dependencies]`、`[dev-dependencies]`、`[feature-deps.<f>]`,任一行),不是包的规范名。
   表形式的 `forward` 只容纳此类记号;两种形式的隐含特性中带 `/` 的记号是同一个转发,不是本包的特性。
2. `forward` 中不含 `/`、或任一半为空的记号**必须**在加载时被拒绝,并指名该特性。
3. 转发只在其特性激活时生效:被转发的特性在依赖解析之前加入通往该依赖的边的请求,因此该依赖为这个特性声明的
   `[feature-deps]` 与转发同样展开;边上的 `default-features = false` 不抑制它。转发**禁止**把依赖引入依赖图:只在
   `[feature-deps.<f>]` 下声明的依赖,在 `<f>` 未激活时不受指向它的转发影响。
4. 键不被任何依赖表声明时报告,`--strict` 下拒绝;依赖声明了 `[features]` 而未声明被转发的特性时,按请求未声明特性的
   规则报告。

**状态:已实现**(转发 mcpp#243;依赖表的全集 mcpp#647;第 2 条 mcpp 2026.12.20.1)。

## 19. 特性的贡献

1. **准则。** 表形式的特性接受 `[build]` 中满足两个条件的键:值可以叠加,且只说包自己的树。它们是 `sources`、
   `defines`、`flags` 与 `include_dirs`;链接参数与自由的编译参数不满足,特性表**禁止**接受它们(启用不同特性的
   两个使用者必须能共享同一份包的构建)。描述符内联表的 `features.<f>` 接受同一组键。
2. **`include_dirs`。** 特性启用时,它的 `include_dirs` 并入包的 `include_dirs`:排在包级条目之后,特性之间按特性名的
   次序,同一目录只出现一次。此后它们与包级条目没有区别:同一展开规则,`private_include_dirs` 可以扣除它们,
   公开的目录沿包级目录所走的边到达使用者,并进入包自身与使用者的编译参数与指纹。
3. 启用的集合就是决定 `defines` 的那个集合:图中向该包请求的特性并集,§8.3 的互斥组解析之后。包只有一份构建、
   一个配置,使用者看到的头文件与宏**必须**属于同一个配置。
4. 一个目录若顶替另一个包的头文件(兼容层),它对整个程序是排他的,由 `provides` 与能力的排他检查表达,不由目录的
   传播范围表达。
5. **`sources`。** 特性的源文件在特性激活时编译,`mcpp build` 与 `mcpp test` 相同,因此同一组特性在两个命令中是同一份
   构建。例外只有一种:包自己也列出、定义了 `main`、而其特性未激活的源文件(GoogleTest 的 `gtest_main.cc`)是包提供给测试的
   起点,`mcpp test` **必须**编译它,并只把它链接到没有自己的 `main` 的测试,与到达该包的依赖表无关。
6. 特性的集合按名字排序,与图中各条边的访问次序无关;同一集合**必须**得到同一组命令、同一个构建程序输出与同一个包实例。

**状态:已实现**(第 1 条的 `sources`、`defines`、`flags` 见 mcpp 0.0.95、0.0.101;`include_dirs` mcpp 2026.12.22.1,v1.39;第 5、6 条
mcpp 2026.12.29.1,mcpp#1157;此前 `mcpp test` 编译包列出的全部受特性控制的源文件)。

## 20. 包的 C++ 标准

1. **一张模块图只有一个标准。** 提供或导入模块的单元(`import std` 与 `module M;` 的实现单元在内)**必须**按图的标准
   编译,图的标准是根包的 `[package] standard`。BMI 只在写出它的标准下可读,因此这是关于模块的规则。
2. **包自己的单元按包陈述的标准编译。** 既不提供也不导入模块的 C++ 单元不读写 BMI,**必须**按它所属的包以
   `[package] standard` 陈述的标准编译,与图的标准的高低无关;包没有陈述时按图的标准。合适的标准是源码作者的知识:
   为 C++17 写的源码在 C++20 起可能以别的含义通过编译(`a == b` 可被读作 `b == a`)。
3. **不传播。** 这个陈述**禁止**到达包的使用者或依赖。头文件的声明随 `__cplusplus` 变化的包**应当**不陈述,使它与
   使用者按同一标准编译。
4. **取值。** 第 2 条接受 `c++11` 起的标准及其 GNU 方言。能构建模块的最低标准是 `c++20`:陈述低于它的包作为根时,
   图的标准为缺省的 `c++23`。`c++98` 与 `c++03` 被拒绝。编译器没有的模式(cl.exe 的 C++11)以最近的一档编译,并**必须**
   报告(`build/standard`)。
5. **写法。** 清单写 `[package] standard`,描述符写 `standard`;未陈述的工作空间成员取 `[workspace.package] standard`,
   如同自己写了这一行。先于这个键的写法(`[language] standard` 与描述符的 `language`)只陈述作为根时的图的标准,不施加于
   包自己的单元,因为描述符生成器为几乎每个包写了它;供给 C++ 层的包例外,自 mcpp 2026.9.15.2 起按任一写法读取。
6. **单个文件。** `flags` 条目的 `cxxflags` 中的 `-std=` 是弃用的读法(`std-in-file-flags`,docs/51):它仍作用于该条目
   选中的单元并先于第 2 条。`[build]` 与目标的 `cxxflags` 拒绝这个词。
7. **可观测。** `mcpp why flags` **必须**对单元的标准说明属于谁以及原因;编译命令、依赖扫描、`compile_commands.json` 与
   构建数据库出自同一个值。带模块的依赖陈述了高于图的标准时,编译前报告一次(`build/standard`)。
8. **构建键。** 与图不同的标准进入该包的构建键;相同或未陈述时键不变。

**状态:已实现**(mcpp 2026.12.22.3,v1.41,mcpp#1125;供给 C++ 层的包 mcpp 2026.9.15.2)。判据:
`tests/e2e/toolchain/standard.cpp` 的 `1125 a package's own units have the standard it states`、
`tests/e2e/696_a_cxx_layer_provider_keeps_its_own_standard.sh`、`tests/unit/test_cxx_layer_standard.cpp`。

## 21. 依赖的预构建形式:`try-prebuilt`

1. 依赖条目**可以**写 `try-prebuilt = true` 或 `false`。它只在根清单与被选中成员的清单中生效,其他清单中的值**必须**忽略;
   `[workspace.dependencies]` 中的值由未写该键的成员条目继承。
2. 写出 `true` 时,该依赖及它依赖的各包按预构建形式取用;对其中某个包直接写出的值对该包优先。
3. 是否取用**禁止**改变依赖解析、版本、feature 与锁文件:它们由源码描述决定。
4. 对覆盖到的每个包,索引版本条目以 `mcpp_prebuilt` 指明库包时,实现取得并核对它(SPEC-014 §4.11);核对不通过、取不到
   或离线且存储中没有时从源码构建。一次规划内只作一次判断。
5. 构建输出对每个尝试过的包写一行:采用的形式,或从源码构建的原因;随它一起取用的依赖计入该行。构建记录
   (`resolution.json`)、`mcpp why` 与 `mcpp why features --format json` 给出同样的事实。`path` 与 `git` 依赖没有索引版本条目:
   写了该键时,它的一行说明它是哪一种依赖,它所需的索引包仍按第 4 条处理;清单陈述了 `[distribution]` 的依赖本身是库包,
   **禁止**为它写行。
6. 没有该键的工程**禁止**为此取得或读取任何文件。早先的 mcpp 以一条警告忽略该键并从源码构建。

**状态:已实现**(mcpp >= 2026.12.26.1)。

## 22. 包的元数据:`[package.metadata]`

1. `[package.metadata.<名>]` 是包对自身的陈述,名字指明它的读取者。实现保留它而**禁止**解读,原样交给读取者:根包的构建
   程序(`mcpp::graph_file()`),与平台所指明的生成接口的程序(表 `interface`,SPEC-014 §6.1)。
2. 任何目标的构建都可能读取的内容写在那里。只有一个目标读取的内容写在 `[target.<selector>.package.metadata.<名>]`,按
   §3.1.1 的次序生效,整张表取代同名的通用表。`[target.<selector>.package]` 只有 `metadata`,其他键**必须**报出。
3. 索引的描述符在 `mcpp` 表中写同名的键 `metadata`,只有一个平台读取的内容写在该平台的块中(SPEC-013 §14),关系同第 2 条。
4. `[workspace.target.<selector>]` **禁止**含 `package`:它描述一个包。

**状态:已实现**(mcpp 2026.9.16.1;第 2 条的条件形式与第 3 条 mcpp 2026.12.26.1)。

## 变更记录

| 版本 | 日期 | 变更 |
|---|---|---|
| 1.0 | 2026-09-07 | 首版。平面(§2)、条件化唯一形状(§3)、两条解析轴(§4)、命名规约(§5)、条件化准入(§6)。目标轴列为未实现。 |
| 1.1 | 2026-09-07 | 目标轴落地(mcpp 2026.9.6.4):§4.3.1 工具 selector 禁止命名目标侧层;`[target.<selector>.xlings…]` 与 `[target.<selector>.feature-xlings.<f>]` 转为已实现;§4.3 补两条轴同时命名一个包时的取舍与按包去重;§4.4 转为已实现;§7 补第 4 条判据。 |
| 1.2 | 2026-09-07 | 一个包一个版本(mcpp 2026.9.6.6):新增 §4.5(身份=`(namespace, name)`,版本是约束;裁决与校验两步;范围必须双向可解且可被 `xpkg_dir` 回答);§4.3.1 改为「禁止命名**被解析的**层」,`accelerator` 明确被接受(2026.9.6.5);§7 补第 5 条的反向腿与第 6、7 条判据。 |
| 1.3 | 2026-09-14 | 条件依赖声明替换同一身份的无条件声明,`targets.<name>` 成为可条件化的 section,不读取的 section 必须报出(mcpp 2026.9.14.2):新增 §3.1.1 与 §7 第 8 条判据。 |
| 1.4 | 2026-09-15 | 库目标的默认链接形态 `linkage`(mcpp 2026.9.15.2):§3.1.1 补默认值的语义、优先顺序与拒绝条件;§7 补第 9 条判据。 |
| 1.5 | 2026-09-17 | 编译 flag 列表元素的读法(mcpp 2026.9.17.1,#655):新增 §8 与 §7 第 10 条判据。 |
| 1.6 | 2026-09-25 | 工作空间继承与构建需求的作用域(mcpp 2026.9.25.1,#690):§8 补 `defines` 的集合语义;新增 §9 与 §7 第 11 至 14 条判据。 |
| 1.7 | 2026-09-26 | §8 的读法扩展到 `ldflags` 与构建程序的链接指令(mcpp 2026.9.26.2,#703):`$ORIGIN` 原样到达链接器;§7 补第 15 条判据。 |
| 1.8 | 2026-09-27 | mcpp 2026.9.27.1:§4.5 的版本位按 xlings 文法回答(#712);新增 §4.6 宿主构建读取宿主三元组的行(#704);§9 补第 8 至 10 条(#713、#714、#710);新增 §10 依赖的程序:`tools`、特性的 `tools`、`artifacts`(#709、#711);§7 补第 16 至 20 条判据。 |
| 1.9 | 2026-09-28 | mcpp 2026.9.28.1:§9 第 1 条补上带 `[package]` 的工作空间根自己的 `path` 依赖所到达的成员,`-p` 先按包的身份解析(#725);§3.1 接受 `[target.<selector>.build] dialect_cxxflags`,§9 第 10 条把它列为根位置的键(#717);§3.1.1 的状态改为部分实现,多个命中的条件表的先后见 mcpp#728。 |
| 1.10 | 2026-09-28 | 多个命中的条件表按选择器的具体程度生效,三元组高于操作系统高于族,字典序只打破平局(mcpp 2026.9.28.2,mcpp#728,2026-09-28 设计 D7):§3.1.1 陈述规则与具体程度,§3.1 与 §9 第 2 条的「按清单顺序」随之更正;§3.1.1 转为已实现。 |
| 1.11 | 2026-10-05 | 新增 §5.3:只在一个平台生效的键带平台前缀(mcpp 2026.10.5.1,#766;`auto_export` 在发布前更名为 `windows_auto_export`)。§1 与 §6 引用的字段准入条件改指 docs/90,字段参考改指 docs/04。 |
| 1.12 | 2026-10-05 | mcpp 2026.10.5.2:§9 第 1 条补上带 `[package]` 的工作空间根自己的包;第 10 条把 `[profile.<name>]` 列为根位置的键;新增第 11 条链接 flag 的作用域(#771);新增 §11 链接期优化与导出发现(#770)与 `[test] windows_code_page`;§7 补第 21 至 23 条判据。 |
| 1.13 | 2026-10-06 | mcpp 2026.10.5.3:§4.6 陈述架构段的等同拼写,`x86` 即 `i686`;`i386` 至 `i586` 不与 `i686` 相互替代。 |
| 1.14 | 2026-10-10 | mcpp 2026.10.10.1(#785、#786):§2 陈述键的作用域与来源;§9 新增第 12 条前缀即语义(工作空间层 `[workspace.X]`、按键合并、W7)与第 13 条按位置读取的兼容期;第 7 条发布写出工作空间层;第 8 条改为 `[workspace.xlings]`;第 10 条按求值后的配置分组。 |
| 1.15 | 2026-10-11 | mcpp 2026.10.11.1(#797):新增 §12 依赖的库与配置(两条轴、实例、一个包一个版本、按配置激活特性、`host-module` 的含义与默认值、构建程序图、构建插件、兼容读法);§9 第 13 条的移除版本改为 mcpp 2027.1,并补依赖位置;新增 §9 第 14 至 16 条(`[xlings.overrides]` 属于构建的根、`[workspace.dependencies]` 的继承、虚拟根旁的 `build.mcpp`)。 |
| 1.16 | 2026-10-21 | 新增 §13，明确依赖 EXE、DLL 的资源只进入其所属包的 image，且按计划内目标校验 manifest 冲突(#826)。 |
| 1.17 | 2026-10-23 | mcpp 2026.10.24.1:§2 陈述值的四档层次,`sysroot` 与 `run_under` 可出现在工程与机器默认中;§4.2 增加 `run_under`,陈述 `sysroot` 的表写法。 |
| 1.18 | 2026-10-27 | mcpp 2026.10.26.2(mcpp#845):新增 §14 程序起点与镜像入口(`kind = "entry"`、`main = { from }`、`start`、`[test] main` 与 `start`、`mcpp:link-start`);§3.1.1 的按行形式可陈述起点。 |
| 1.19 | 2026-10-28 | mcpp 2026.10.27.1(mcpp#847):§2 增加平台平面(`[platform]`、`[host]`),平台键可出现在工程与机器默认中;§4.2 增加 `[target.<selector>]` 的平台键与 `[host] platform`(SPEC-013)。 |
| 1.20 | 2026-11-17 | mcpp 2026.11.17.1(设计 2026-11-16 §4):新增 §15 运行时文件与发布文件:`deploy` 的条目语法(字符串、通配符、`name`)、固定目录规则与过期副本的移除;`license_files` 与其缺省值。 |
| 1.21 | 2026-11-19 | mcpp 2026.11.19.1(mcpp#956):新增 §4.8 包的依赖表由构建它的那一行读取;两侧各自发出请求,锁记录两侧。 |
| 1.22 | 2026-11-19 | mcpp 2026.11.19.1(mcpp#931):新增 §8.1 链接的输入:链接词点名的文件(选项的值、`,` 分隔的段、MSVC `/` 选项的值、动作声明的输出)与链接器自己的报告;§10.2 特性的 `tools` 到达链接本包库的每个构建程序(mcpp#955);§9 新增第 17 条包实例的目录(mcpp#953)。 |
| 1.24 | 2026-11-20 | mcpp 2026.11.20.1(mcpp#981):§14 新增第 6 至 8 条:`main = false` 陈述映像没有程序起点,由行回答其成立(共享对象形态,或行数据的 `link-without-main`);与描述起点的键并存的拒绝;行表的替换;`mcpp run` 的拒绝与结果记录。 |
| 1.23 | 2026-11-20 | mcpp 2026.11.19.1(mcpp#972,设计 2026-11-19 §21 A1、A2、A4):§12 第 3 条改为一个程序一个版本,解析的范围是程序,构建程序保持或先取已取得的版本,目标(含平台的补全)先于构建程序、构建程序按其持有关系依次解析,被取代的版本撤回其请求与构建程序,冲突的消息写出程序;第 6 条构建程序图按版本划分,开发依赖的程序不改变构建的程序所在的图。 |
| 1.25 | 2026-11-21 | mcpp 2026.11.21.1(mcpp#990):§9 第 21 条 `[build] allow_host_tools`。 |
| 1.26 | 2026-11-21 | mcpp 2026.11.21.1(mcpp#990,设计 2026-11-21 离线与缺省 §3.2):§9 第 22 条 `[build] offline` 与第 23 条 `[xlings] archives`,两者按 §2 的四层取值,一次运行陈述为一个变量。 |
| 1.27 | 2026-11-21 | mcpp 2026.11.21.1(mcpp#992):新增 §16,特性的 `description`、一个目录项与查询回答的三种状态。 |
| 1.28 | 2026-11-22 | mcpp 2026.11.22.1(设计 2026-11-22 §6.2):§9 第 12 条,生效的 `[indices]` 中一个位置只有一个名字,两项指向同一位置时拒绝(`index-location-named-twice`)。 |
| 1.30 | 2026-11-27 | mcpp 2026.11.27.1(设计 2026-11-27):§9 第 24 条 profile 的 `cflags`、`cxxflags` 的作用域与 `[profile.<name>] dialect_cxxflags`,未知的 profile 键被报告(mcpp#1025);§11 第 7 条精确的导出名(mcpp#982)与第 8 条依赖包的共享库以限定名命名(mcpp#975);新增 §17 依赖表的单一枚举、`mcpp add --build` 与写法、重新打开的点号键表、发布对成员的改写(mcpp#962、#964、#993)。 |
| 1.29 | 2026-11-23 | mcpp 2026.11.23.1(设计 2026-11-22 内核接口与派生状态 §3.1、§3.2):`layers.<层>` 的四种值,载荷与目录两种预制形式;平台键在没有平台的行上生效。 |
| 1.32 | 2026-12-06 | mcpp 2026.12.6.1(设计 2026-12-06):§15 第 8 条 `[package] agent_skill_doc`;§17 第 2 条前缀键的规范形式、提供者的包与不带版本的 `mcpp add`,第 3 条重复定义的键、伸入内联表的键与值和表的冲突为错误,`config.toml` 按后一次定义读取并报告(mcpp#1043)。 |
| 1.33 | 2026-12-06 | mcpp 2026.12.6.2(mcpp#1045):§12 第 3 条根的 `override = true` 包括本次构建选中的成员的依赖表,两处不同的覆盖拒绝。 |
| 1.34 | 2026-12-09 | mcpp 2026.12.9.1(mcpp#1066、#1065):新增 §8.2 可赋值宏;§9 第 15 条 `defines` 被继承;第 17 条解析后的词进入实例摘要;第 18 条继承的 `PATH` 后缀不进入 home 输出目录的键,点名的变量进入。§7 补第 24、25 条判据。 |
| 1.35 | 2026-12-16 | mcpp 2026.12.18.1(mcpp#1071):新增 §8.3 互斥特性组(`[feature-mutex-groups.*]`、`[target.<selector>.feature-mutex-groups.*]`、`override = true` 裁决与 `[decisions]`,延迟 `[feature-deps]` 展开与五类拒绝记号);§12 第 3 条补充根级 `override = true` 的相对 `path` 锚点与同源不同 `features` 条目保留规则;§7 补第 26 条判据。 |
| 1.36 | 2026-12-18 | mcpp 2026.12.20.1:§8.2 的值域可以含「未定义」,写作 `false`;未定义的宏不写 `-D`,对缺省为值的宏写 `false` 是 `define-value`(mcpp#1096);§9 第 4 条:`[workspace.build]` 与 `[build]` 由同一个读取函数读取,类型不对是加载错误(mcpp#1091);§9 第 1 条:经 `path` 到达而不属于构建所在工作空间的成员,按它自己的工作空间继承(mcpp#1099);§9 第 17 条:构建程序的输出目录进入实例摘要(mcpp#1101);§9 第 25 条:依赖头目录的属性由来源决定(mcpp#1095);§9 第 12 条:`[indices]` 的覆盖项(mcpp#1080);§18:特性向依赖的转发成文,`forward` 中不是 `<依赖>/<特性>` 的记号在加载时被拒绝。 |
| 1.37 | 2026-12-19 | mcpp 2026.12.20.1(设计 2026-12-18 §5.7):新增 §4.9,`[xlings.dependencies]` 为规范表名,`[xlings.workspace]` 是同一张表的早先名字;`subos = { path }` 以 xlings 的工程文件为环境,实现不写该文件与锁,状态随 provider;根目录的 `xlings.toml` 不被猜测采用。§17 第 2 条随之更正。 |
| 1.38 | 2026-12-21 | mcpp 2026.12.22.1:§9 第 19 条:系统不告知内存时执行器不等待,`auto` 与未写明的并发数只由处理器给出,未知的内存不读作没有内存,并以 `build/memory` 说明;此前 ok 映像(mcpplibs.os 0.4.19 之前不告知映像内存)一次只运行一个编译器。 |
| 1.39 | 2026-12-21 | mcpp 2026.12.22.1(设计 2026-12-21 D7):新增 §19 特性的贡献:特性表接受 `[build]` 中可叠加且只说包自己的树的键,`include_dirs` 在其中;特性启用时并入包的 `include_dirs`,与 `defines` 由同一个启用集合决定。§9 第 19 条:处理器与内存是程序被允许使用的量,`--verbose` 写出预算的来源。 |
| 1.40 | 2026-12-22 | mcpp 2026.12.22.1(设计 2026-12-21 D20,mcpp#1122):§3.1.1 链接形态由工程陈述,工程是根包与这次构建包含的工作空间成员(被选中或被带入);此前被另一成员带入的成员与第三方包同等,它的陈述被忽略,形态随 `-p` 与 `--workspace` 而变。 |
| 1.41 | 2026-12-23 | mcpp 2026.12.22.3:§9 第 12 条:以 `url` 指向仓库的索引按陈述的引用读取,副本陈述其来源(mcpp#1116、mcpp#1117、mcpp#1118)。新增 §20 包的 C++ 标准:既不提供也不导入模块的单元按包陈述的标准编译,此前只有供给 C++ 层的包如此(mcpp#1125)。 |
| 1.31 | 2026-12-05 | mcpp 2026.12.4.1(设计 2026-11-27):§17 第 2 条 `mcpp add` 写完整身份的点号键(缺省命名空间亦然),按名字次序放置,路径冲突时写带引号的键;§12 第 5 条:既未列出 `tools` 也未列出 `artifacts` 的构建依赖条目省略 `host-module`。 |
| 1.42 | 2026-12-24 | mcpp 2026.12.24.1(设计 2026-12-22 §13.5):§9 第 21 条:开启的 ninja 代替 mcpp 链接的 ninja 执行构建图,两者可以在同一个构建目录上交替使用。 |
| 1.43 | 2026-12-25 | mcpp 2026.12.26.1(设计 2026-12-25):§3.1 未写 `--target` 时条件针对所选工具链自己的目标;§4.2 `sysroot` 接受 `source`,并在条件选择器下生效;新增 §21 依赖条目的 `try-prebuilt`;§3.1.1 程序目标上的 `linkage = "static"`;§10.3 被携带的程序以它自己的闭包链接,`requires` 到达的包在其中;§15 第 2 条的 `?` 与第 9 条:store 的记录不是包的文件;新增 §22 包的元数据:条件的形式与描述符的键 `metadata`。 |
| 1.44 | 2026-12-27 | mcpp 2026.12.27.2:§10.1 目标平台自己的工具在宿主工具链属于另一种命令方言时以平台所陈述的工具链构建(mcpp#1152;候选检查 `candidate_smoke.sh` 在 ARM64 的 Windows 上)。 |
| 1.45 | 2026-12-28 | mcpp 2026.12.29.1:§9 第 17 条:选择的计划有自己的终点,没有构建记录写明且窗口内未被使用的计划被删除;计划写明它使用的包实例,保留的计划写明的实例不论窗口都保留;清理时排他持有构建目录锁(mcpp#1159)。 |
| 1.46 | 2026-12-28 | mcpp 2026.12.29.1:§19 第 5、6 条:特性的源文件在 `mcpp build` 与 `mcpp test` 中同样只在特性激活时编译,包提供的 `main` 只链接到没有自己的 `main` 的测试;特性的集合按名字排序(mcpp#1157)。 |
| 1.47 | 2026-12-28 | mcpp 2026.12.29.1:§9 第 25 条:层的头文件目录按层由上至下排列,与依赖边的次序无关。 |
| 1.49 | 2026-12-29 | mcpp 2026.12.29.2:§10.1 宿主工具在构建所读的内容改变时重建,在其他源文件与头文件改变时不重建(mcpp#1174)。 |
| 1.48 | 2026-12-28 | mcpp 2026.12.29.1(设计 2026-12-28 §2、§4):§9 第 26 条产物的路径由目标与 profile 的名字决定,引擎的目录移到 `target/.build/`;第 27 条 `[build] reproducibility` 的三级;第 28 条构建缓存中相同的内容只存一份,`[cache] max_size` 缺省 50 GiB(mcpp#1156、#1163、#1153)。 |
| 1.50 | 2026-12-30 | mcpp 2026.12.31.1:§12 第 3 条 合并回到先前的版本时该版本的请求恢复有效;确切版本在多个请求中仍是确切版本,互相排斥时取最新者并给出警告。§9 第 10 条 不能一起规划的成员对半划分,原因与组数写在末尾;第 26 条 成员的产物目录与根包的程序同名时带命名空间(mcpp#1176)。 |
| 1.51 | 2027-01-01 | mcpp 2026.12.31.2:§9 第 19 条 只在同一构建有其他编译器运行时为内存等待,多个等待者每次启动一个,等待在构建结束时说明(mcpp#1185)。 |
