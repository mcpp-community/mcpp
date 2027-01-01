# 05 —— 依赖与解析

**读者：** 构建里已经不只有自己代码的作者。

**本章回答的那一个问题：** 一个依赖从哪里来，一条版本约束是什么意思，以及两条
约束不一致时会发生什么。

**不在这里：** 什么使两个包成为同一个包 —— 那是
[SPEC-001](../specs/package-identity.md)，本章施用它而不复述它；以及怎样发布
一个包，那是 [11 —— 发布一个库](11-publishing-a-library.md)。

在此之前：[04 —— mcpp.toml 工程文件指南](04-mcpp-toml.md) 是这些表与其余表同处
的地方。在此之后：[06 —— Feature 与能力](06-features-and-capabilities.md) 讲
一个依赖怎样变成可选的。

## `[dependencies]` —— 运行时依赖

**推荐写法是带精确版本的点式选择器。** 点式形式点名的是**一个身份** —— 最后
一段是包名，之前所有段都是 namespace —— 因此解析到什么，不取决于当前配置了
哪些 namespace。

```toml
[dependencies]
compat.gtest               = "1.15.2"
imgui.core                 = "0.0.1"
imgui.backend.glfw_opengl3 = "0.0.1"
mcpplibs.capi.lua          = "0.0.3"
```

裸名也被接受，它经由默认 namespace（`mcpplibs`）解析 —— 在只用那一个
namespace 的工程里方便，在不是的工程里有歧义：

```toml
[dependencies]
cmdline = "0.0.2"        # resolves to mcpplibs.cmdline
```

<details>
<summary>等价拼法：namespace 子表</summary>

把同一 namespace 下的条目归组。它解析到的身份与点式形式完全相同，在许多依赖
共享一个 namespace 时值得使用。

```toml
[dependencies.mcpplibs]
cmdline   = "0.0.2"
tinyhttps = "0.2.2"
llmapi    = "0.2.5"

[dependencies.compat]
glfw = "3.4"                    # Explicit namespace; no fallback search
```

</details>

带点的加引号键 `"mcpplibs.cmdline" = "0.0.2"` 是一个名字中含点的 TOML 键。
mcpp 把它读作这些点所拼写的选择器，警告该拼法已弃用（自 2026.11.8.1 起，
2028.1 起移除；docs/51），并给出替代它的不加引号的键：
`mcpplibs.cmdline = "0.0.2"`。
同一张表中的一个包与其命名空间下的包（`mcpplibs.mwrap` 与 `mcpplibs.mwrap.opencv`）不能都不加引号——一个名字
会既是值又是表——因此较短的键加引号就是这些包的写法，不属于弃用。一个前缀可以与任意多个较长的键并存
*（2026.12.6.1+）*：

```toml
[dependencies]
"mcpplibs.mwrap"      = { version = "0.1.0", features = ["zlib"] }
mcpplibs.mwrap.opencv = "4.12.0"
mcpplibs.mwrap.zlib   = "1.3.2"
```

不加引号时，清单在较短的键处被拒绝一次，并给出修正的写法：

```
error: mcpp.toml:7: `mcpplibs.mwrap` is a value here, and a table for `mcpplibs.mwrap.opencv` (line 8) and 1 more key
  help: quote the shorter key: "mcpplibs.mwrap" = { version = "0.1.0", features = ["zlib"] }
```

同一个键写两次、点号键或表头伸入内联表（`a = { version = "1.0" }` 之后写 `a.features = [...]`）同样被拒绝：TOML 中
每个键只定义一次 *（2026.12.6.1+；此前后一次定义取代前一次，或并入该表）*。给较长的键加引号的写法（mcpp 此前写出的
形式）照常读取。

```toml
# Path dependency (local development)
[dependencies]
mylib = { path = "../mylib" }
```

```toml
# Git dependency — tag / branch / rev 至多一个；都不写即远端的缺省分支
[dependencies]
mylib = { git = "https://github.com/user/mylib.git", tag = "v1.0.0" }
applib = { git = "https://github.com/user/applib.git", branch = "develop" }
```

```toml
# Long-form dep spec: features and backend knobs
[dependencies]
imgui = { version = "0.0.3", features = ["docking"] }   # Request a feature of this dependency
widget = { version = "1.0", backend = "glfw_opengl3" }  # Sugar for: features=["backend-glfw_opengl3"]
```

`backend = "<impl>"` 是**通用的约定糖衣**：它 1:1 脱糖为请求该依赖的
`backend-<impl>` feature（库若支持这个旋钮，应在自己的 `[features]` 中声明
一族 `backend-*`）。若目标包声明了 `[features]` 但不含所请求的 feature
（包括 backend 脱糖的结果），默认给出 warning，`mcpp build --strict` 下报错。

构建记录相同的解析结果时，`mcpp.lock` 保留原内容与修改时间（2026.10.21.1+）。
仅 LF 与 CRLF 行结束形式不同不会触发改写。这不跳过依赖解析，也不改变锁定范围。

不写 `tag`、`branch`、`rev` 的 git 依赖跟随远端的缺省分支，分支名取远端的通告（`main`、`master`、`trunk` 等；
2026.11.9.1+），此后按 `branch` 处理并以 commit 锁定。命令行上的平台与工具使用相同的字符串形式：
`--platform git+https://example.org/acme/acme-platform.git#tag=v1`。

**Git 依赖与 `mcpp.lock`**:`tag` 和 `rev` 已经指向历史中的一个固定点，而
`branch` 是会移动的。首次构建把分支解析成一个 commit 并写进 `mcpp.lock`,
此后每次构建都重新构建**那个** commit —— lock 是权威来源而不是缓存提示，
所以删掉 `~/.mcpp/git` 或换一台机器，都不会静默切换到更新的分支头。工程经由
其他包间接依赖的分支同样如此（2026.10.26.2+），以包的限定名记录。一次构建中，
一个分支对它所在仓库的每个包只是一个 commit *（2026.12.20.1 起）*：取 lock 中其中任一个包的
commit，否则取第一个包从远端读到的 commit；因此以选择（`-p`）写出、只含该仓库一个包的
lock 也让其余的包停在它的 commit 上。要用新的分支头，必须显式请求：

```bash
mcpp update mylib     # drop the recorded commit of mylib's branch; the next build re-resolves it
mcpp update           # same, for every dependency
```

既然记录下来的 commit 已经足以决定构建什么内容，那么在 `~/.mcpp/git` 里已有
克隆的情况下，重新构建完全不发出网络请求，在 `--offline` 下照常工作。只有两件
事需要网络：解析一个在 lock 里没有 commit 的分支，以及克隆一个尚未缓存的
commit。`git =` 指向本地目录（或 `file://` URL）时，这两件事都不需要，因此
离线状态下从不会被拒绝。

**SemVer 约束**:

```toml
[dependencies]
foo = "^1.2.3"      # >= 1.2.3, < 2.0.0 (caret, default)
bar = "~1.2.3"      # >= 1.2.3, < 1.3.0 (tilde)
cat = "^0"          # >= 0.0.0, < 1.0.0 (a segment not written is a wildcard)
dog = "~1"          # >= 1.0.0, < 2.0.0
baz = "=1.2.3"      # Exact match
qux = ">=1.0, <2.0" # Range combination
```

不带运算符的要求即 caret：`foo = "1.2.3"` 等于 `^1.2.3`；唯一的例外是不带运算符的版本恰为已发布的键时，它精确地指向该键。
不带运算符的部分写法同样按 caret 的通配规则：`"0"` 为 `>= 0.0.0, < 1.0.0`，`"0.0"` 为 `>= 0.0.0, < 0.1.0`（2026.10.31.1 之前
两者都只匹配 0.0.0）。依赖冲突检查与 `--locked` 的地址核对以同样的方式读取要求。

范围只在写出同一版本的预发布时才匹配预发布键（`1.0.0-rc.1`），因此对只发布预发布键的包
（`compat.glad` 只发布 `0.0.0-651a425`），`*` 或 `^0.0` 一个键也够不着。这时的错误针对范围所容许的
版本中最高的那个预发布键说明原因，并在 `help:` 行给出应写的精确版本。

### `visibility` —— 一个依赖的用法是否跨越本包自己的边界

```toml
[dependencies]
sdk = { version = "1.0", visibility = "private" }
```

每条依赖边都带一个 `visibility`，默认 `public`。它决定该依赖对消费方提出的
要求 ——`provides`/`requires` 之外，头文件目录、宏定义与 flag —— 只到达本包
自己的翻译单元，还是同时到达本包的**消费方**。

| 取值 | 本包自己的翻译单元 | 本包的消费方 |
|---|---|---|
| `public`（默认） | 是 | 是 |
| `private` | 是 | **否** |
| `interface` | 否 | 是 |

`private` 是实现细节的常规情形：一个被 vendor 进来的库，或者一个包为实现
某项功能而需要、但自己的接口并不暴露的平台 SDK。`interface` 是更少见的反向
情形 —— 本包自己的头文件会 `#include` 这个依赖，但本包从不编译链接它的目标
文件。`public` 是大多数依赖想要的：依赖的某个类型出现在本包自己的公开头文件
里，消费方就需要同一条头文件搜索路径才能用到它们。

在其中一个方向上写错是静默的（不必要的 `public` 把没人要的头文件广播
出去），在另一个方向上则是构建失败 —— 发生在第一个需要 `private` 所隐藏之物
的消费方那里 —— 这是更安全的失败方式，也是为什么 `[feature-deps.<feature>]`
（见 [06 ——「平台 SDK 依赖保持私有」](06-features-and-capabilities.md#平台-sdk-依赖保持私有)）
要显式写出 `private`，而不是依赖一个恰好能用、直到有消费方加入才会露馅的
默认值。

### 依赖边上的可赋值宏 *(mcpp 2026.12.9.1+)*

依赖边以 `defines = { NAME = value }` 给依赖所声明的宏赋值。一次构建里这个库
只有一个值。写在根上、选中的成员上或 `[workspace.dependencies]` 里的值是决定；
其余的边是请求。两处决定，或没有决定时的两处请求，都会被拒绝。声明、渲染后的
词与 `mcpp why defines` 见
[第 4 章](04-mcpp-toml.md#可赋值宏-mcpp-20261291)。
`[workspace.dependencies]` 把 `defines` 带到成员上，成员边上不同的值是
`define-decision`。写在 `[build-dependencies]` 边上的 `defines` 不参加归并：
构建程序导入的库按声明的缺省编译，mcpp 会警告这张表不生效。

### 同一依赖两条声明冲突的处理

依赖图里的两条边可能指向同一个身份 —— 同一个 `(namespace, name)` 二元组 ——
却来自图中两个不同的位置：根 manifest 与某个依赖自己的 `[dependencies]`，
或者两个互不相干的依赖。一条声明有一个**种类**（`version`、`git` 或
`path`）和该种类下的一个**引用**（一条 SemVer 约束、一个 `git` URL 加
`rev`/`tag`/`branch`，或一个文件系统路径）。mcpp 只解析这个身份一次；每个
请求方的边都会被记录，其中一个请求方的声明决定了同一身份下所有其他请求方
拿到的是什么。

| 第一条声明 | 第二条声明 | 结果 |
|---|---|---|
| 任意 | 同种类、同引用 | 不变：第二条声明成为指向已解析身份的一条边，不报告任何信息。 |
| `version` | `version`，不同的约束 | 按上文所述，用 SemVer 对两个约束做 AND 合并；无法满足的一对被拒绝，并点名两个约束与两个请求方。与已发布版本相同的裸版本在任意多个请求中都是确切版本；三个或更多请求中的确切版本互相排斥时，取最新者，并以警告写出每个请求（2026.12.31.1+）。 |
| `git` | `git`，不同的 `rev`/`tag`/`branch` | 根是两个请求方之一时，根的声明胜出；否则先解析出来的声明胜出。`dependency/source-override` 警告点名两个请求方与两个引用，说明哪一个被采用、原因是什么，以及如何取用另一个。这个警告绝不会被吞掉。 |
| `path` | `path`，不同的目录 | 规则与警告同上一行，只是比较的是跟随链接后的绝对目录（[SPEC-020](../specs/paths.md) §4），而不是 git 引用。 |
| 根的 `path` 或 `git` 声明 | 某个依赖的 `git` 或 `version` 声明（种类冲突） | 根的声明胜出，警告同上。若败下阵的声明是一条 `version` 需求，它会被拿去与根已解析出的那份 checkout 的 `[package] version` 核对；需求被违反就拒绝，并点名那个 pin、请求方与需求本身。根已回答的请求不再交给索引选择与固定，因此根的 checkout 也能满足索引尚未收录的版本（2026.10.26.2+）。 |
| 某个依赖的 `path`/`git` 声明 | 另一个依赖的不同种类的声明（种类冲突，且双方都不是根） | 拒绝："requested as both a … dep … and a … dep …. Pick one."。消息多出一句：在根里声明该身份即可解决。 |

这里根所拥有的特权，与 `linkage` 只在根 manifest 自己的边上生效（见上文
`[dependencies]`）是同一条边界：一个身份最终解析到*哪一份 checkout*，是一个
只有构件自己的 manifest 才能替某个依赖悄悄做出的整图级决定。两个依赖互相
冲突、且都不是根的情形，绝不会靠猜哪个先被声明来解决 —— 那正是本节要替换掉
的"队列顺序的意外"。

**工作区中（mcpp 2026.9.30.2+）。** 根是命令所构建的包：带根包工作区自己的包，
以及命令选中的每个成员（`--workspace` 下是全部成员，`-p X` 下是 `X`）。每个都
以根的位置对待自己的声明，与每个成员各自作为根规划时一致；因此成员用 `path`
覆盖另一个包以 `version` 请求的依赖时，成员的声明胜出，并给出上文的警告。两个
被选中的成员以不同种类、或以同一种类的不同引用声明同一身份时被拒绝，并点名双方：
一个配置只构建一个包的一份 checkout。`linkage` 属于工程而不属于选择：构建包含的每个成员——被选中的，
或经另一个成员带入的——依赖边上的 `linkage` 都被采纳，两个成员为同一个包要求两种形态时被拒绝并点名双方
（2026.12.22.1+；此前只读被选中成员的边）。

**后到的边要求更多特性（mcpp 2026.11.7.1+）。** 一个包以其各条边所要求特性的并集构建。一条边到达已解析的包、并激活
此前各边没有激活的特性时，该特性的 `[feature-deps]` 与转发也一并遍历，使它需要的依赖及其对这些依赖要求的特性进入
依赖图。此前该特性的源码会被编译，依赖却不会进入依赖图（mcpp#897；例如 `v` 与要求 `v` 的 `x` 特性的 `s` 一同被选中）。

**平台版本组之下（mcpp 2026.11.7.1+）。** 目标的平台声明了 `[platform.versions]` 时，对版本组所列包的版本请求，若其约束
容许组中版本则解析为组中版本，否则以点名请求与版本组的错误拒绝（docs/35“版本组”）。包之间以兼容范围互相依赖的家族
因此由其版本组解析，每次构建每个包一个版本。

### 根为整个图覆盖一个依赖：`override`（mcpp 2026.11.10.1+）

根的声明写 `override = true` 时，它回答其所在表所管辖的图中对该包的每一个请求，无论请求写的是哪个版本、路径或仓库：

```toml
[dependencies]
mcpplibs.os = { version = "0.4.4", override = true }
```

- **生效位置。** 根的依赖表、`[workspace.dependencies]`（管辖工作空间所有成员的计划，在那里声明一个包不会让成员依赖它），以及一次构建选中的每个成员的依赖表：成员是其构建的根 *（2026.12.6.2+；此前成员的覆盖只回答它自己的请求）*。两处声明以不同的版本或来源覆盖同一个包时被拒绝，消息写出两者。`[dependencies]` 管辖构建的图与测试的图；`[dev-dependencies]` 只管辖测试的图；`[build-dependencies]` 只管辖构建程序的图。库写出它时被告知已忽略：这是工程的决定。
- **陈述。** 被替换且本不接受覆盖值的每条请求打印一次：`Overrode <包> <请求> (requested by <请求方>) -> <覆盖> (<表>)`。`mcpp.lock` 为该包记 `override = true`，`--locked` 把该标记视为记录的解析结果的一部分。
- **平台的版本组。** 覆盖版本组所列的包时照样生效，并给出警告，写出版本组的版本：平台给出默认值，工程可以选择另一个。该包的每一个请求（依赖的请求亦然）与解析之后的检查都采用它 *（2026.12.6.2+；此前依赖的请求或该检查拒绝警告已宣布采用的版本）*。
- **何时需要。** 任何 SemVer 合并都无法调和的两个版本请求被拒绝时，会写出两者，并在末尾给出覆盖该包的那一行。同一个构建程序的解析中的两个请求同样被拒绝，消息写出该程序，且不以重命名分开：构建依赖是构建程序的模块，一个程序只加载它的一个版本（2026.11.16.1；自 2026.11.19.1 按程序，见下文）。库精确固定一个所有使用者共享的包（提供目标侧层或内核 ABI 的包）时，使用它的工程会得到提示，`mcpp publish` 拒绝库中的这种固定：范围把选择留给工程。

### 以预构建形式取用依赖：`try-prebuilt` *（2026.12.26.1 起）*

```toml
[dependencies]
grpc.grpc = { version = "1.83.0", try-prebuilt = true }
foolib    = { version = "2.1.0", try-prebuilt = true }
```

mcpp 按不写该键时的方式解析工程，锁文件、feature 与版本因此相同。随后，对该键覆盖且索引版本条目指明了库包
（`mcpp_prebuilt`）的每个包，取得该库包，与解析结果核对，链接它而不编译源码。写在一个依赖上的键覆盖它所需要的各包；
对其中某个包直接写出的值（`try-prebuilt = false`）以该值为准。`path` 与 `git` 依赖没有可指明库包的索引版本条目：它的
一行如此说明，它所需的索引包照常尝试。清单陈述了 `[distribution]` 的依赖本身就是库包，不写行。

构建对每个尝试过的包写一行：

```
    Prebuilt grpc 1.83.0  native, libstdc++; with 6 it needs
      Source foolib 2.1.0  the prebuilt has no feature 'xds'
```

库包不适用于本次构建时从源码构建：它由另一份归档制作、缺少某个 feature、以另一个版本的 C++ 依赖制作，或本次构建对该包
打补丁、写了不同的宏；本次构建取用它的程序（`tools = ["protoc"]`），程序只由源码给出；它的库要求高于本次工具链（更新的 libstdc++、glibc 或 CRT），或没有目标的腿；以及离线且存储中
没有它。同样的事实见 `mcpp why` 与 `mcpp why features --format json`。2026.12.26.1 之前的 mcpp 对该键给出警告并从源码构建。

### `path` 或 `git` 依赖的身份（mcpp 2026.9.14.2+）

`path` 或 `git` 依赖就是它的 manifest 所声明的那个包，与指向它的键无关。来源
已经固定了包，所以裸键只表示短名：它不表示 `mcpplibs`，采用 manifest 声明的
命名空间。manifest 声明另一个命名空间时，裸键是按名字取包，这一读法已弃用
*（2026.12.20.1 起）*：在可编辑的 manifest 处告警，并写出应写的键（docs/51，`path-dependency-by-name`）。

```toml
# comp/mcpp.toml; fw/mcpp.toml declares namespace = "huxdemo"
[dependencies]
fw         = { path = "../fw" }    # huxdemo.fw is used; deprecated
huxdemo.fw = { path = "../fw" }    # the key is the identity
```

图中另有一个同名的包时，这一读法有歧义，被拒绝 *（2026.12.20.1 起）*：`i18n = { path = "modules/i18n" }`
指向声明 `xlings.i18n` 的 manifest，而图中还有 `luban.i18n`，构建以 `[dependency-key-identity]`
结束，写出两个身份与应写的键。写出的命名空间与 manifest 声明的不同的键同样如此。

写出命名空间的键（`[dependencies.<ns>]` 表或带点的键）声明了一个身份，而声明了另一个
身份的 manifest 与之矛盾。此时仍采用 manifest 声明的身份，并在解析完成之后按声明它的
manifest 与被声明的命名空间分组，每组告警一次；告警以相对项目根的路径点名 manifest，
并列出各个键：

```toml
# mcpp.toml; libs/fw and libs/comp declare namespace = "huxdemo"
[dependencies]
acme.comp = { path = "libs/comp" }
acme.fw   = { path = "libs/fw" }
```

```
warning: mcpp.toml names 2 dependencies in namespace acme, and the manifests they reach declare huxdemo; the declared identity is used: acme.comp, acme.fw
  help: write them in namespace huxdemo, for example `huxdemo.comp = { path = "libs/comp" }`
```

因此，同一目录上分别写作 `fw` 与 `huxdemo.fw` 的两条边是同一个包，只编译
一次，`mcpp why deps` 在它下面列出两个键。未声明命名空间的 manifest 取键的
命名空间，于是在这样一个目录上使用两个不同命名空间的键，就是同一来源上的两个
身份：构建在扫描之前被拒绝，点名二者；修正方式是在该 manifest 中声明
`namespace`，或两处写同一个键。`version` 依赖不受影响，它的身份就是键。

### 每份副本中是同一个来源 *（2026.12.20.1 起）*

经路径到达的包，无论从哪里读取都是一个来源：工程的树中的一个目录；git 仓库的一个提交，
路径在它的检出之内；索引归档（按条目所述的 sha256），路径在它的载荷之内。同一仓库的多个
索引条目指向同一个归档，各自解包；归档中两个成员之间的路径边在每份副本中都指向同一个包，
不给出来源覆盖的告警。按版本的请求与归档内的路径边，在该版本的条目就是这个归档时指向同一个包。

### git 仓库中的一个包（mcpp 2026.9.16.1+）

`git` 依赖指向一个仓库，键说明指的是仓库里的哪一个包。根 manifest 的包是
其一；根 manifest `[workspace] members` 的每一项是另一个。当键的身份不是
根包时，选中 manifest 声明该身份的那个 member，取同一个提交：

```toml
# repo/mcpp.toml declares spike.fw and [workspace] members = ["tool"];
# repo/tool/mcpp.toml declares spike.fw-installer
[dependencies]
spike.fw           = { git = "https://example.org/fw.git", rev = "cc3c74c5" }
spike.fw-installer = { git = "https://example.org/fw.git", rev = "cc3c74c5", tools = ["fw-installer"] }
```

- member 继承仓库的 `[workspace.package]`，与从仓库自己的检出构建时相同。
- member 中留在克隆目录之内的 `path` 边（例如 `spike.fw = { path = ".." }`）
  指向同一 git 源的同一提交，因此它就是根的键解析到的那个包，而不是第二条
  以 path 为源的声明。
- 既不指根包、也不指任何 member 的键，沿用上一节的规则：使用根 manifest 的
  身份，并给出警告。

键按身份选择，不存在 `subdir` 键：较旧的客户端会忽略这样的键，并不声不响地
构建根包。

### git 仓库的读取 *（2026.12.24.1 起）*

mcpp 自己读取 git 仓库：远端通告的引用，以及 `git` 依赖与工程索引的克隆，使用与其他下载相同的代理与受信根。
机器上不需要 `git`。用户的 git 配置中，`url.<base>.insteadOf`、`http.proxy` 与 `http.sslCAInfo` 有效；mcpp 不写入该文件。
以下情形交给 git 程序：

| 仓库 | 程序 |
|---|---|
| ssh 地址（`git@host:path`、`ssh://…`） | 机器上的；没有时为提供者的（`xim:git`），第一次需要时安装 |
| 要求登录，或其证书由 `git` 的设置接受 | 机器上的，其凭据助手与设置有效 |
| 以 Git LFS 保存文件 | 机器上带有 git-lfs 的；没有时检出中是这些文件的指针，并以警告说明 |

`MCPP_GIT=<程序>` 指名一个 git 程序，由它读取全部仓库。克隆在目标旁建立，完成后移入，因此中断的克隆不会被当作完整的克隆。

### 命名空间解析规则

每个包的身份是**命名空间 + 名字**二元组。每个选择器都只规范化成一个身份：

- `cmdline` → `(mcpplibs, cmdline)`；省略 namespace 只表示默认 `mcpplibs`,
  不表示别的。
- `compat.gtest` → `(compat, gtest)`。
- `mcpplibs.capi.lua` → `(mcpplibs.capi, lua)`。

不存在有序回退，也不存在按短名的全索引模糊搜索：

```toml
# Correct — dotted selector
[dependencies]
chriskohlhoff.asio = "1.38.1"

# Correct — namespace sub-table (an equivalent spelling)
[dependencies.chriskohlhoff]
asio = "1.38.1"

# Wrong — a bare name never reaches the `chriskohlhoff` namespace
[dependencies]
asio = "1.38.1"
```

第三种写法会明确报错，指出实际尝试过的 `(mcpplibs, asio)` 身份；该短名若存在
于别处，错误信息会给出一个可直接复制的显式选择器。

**`mcpp add` 写出的形式（2026.12.4.1+）。** 包的完整身份写为 `[dependencies]` 中的点号键 `<ns>.<名>`，按名字的次序
放在已有的键之间；缺省命名空间的包同样如此（`mcpplibs.cmdline = "0.2.0"`），同一个包的裸键被它取代。清单以
`[dependencies.<ns>]` 表头书写的表保持该形式：条目为该节中的短键，按名字的次序。一个包与其命名空间下的包并存时，较短的键
写为带引号的键，已有的较短的键在较长的键加入时被加上引号 *（2026.12.6.1+；2026.12.4.1 给新加入的键加引号）*。不带
`@<版本>` 时写入索引为本系统发布的最新版本的确切版本号 *（2026.12.6.1+；此前须给出版本）*；`<名>@`（`@` 之后没有
版本）是用法错误。`mcpp add xim:<名>` 把工具或
运行时写入 `[xlings.workspace]`（[docs/23](23-the-project-environment.md)）。2026.12.4.1 之前，缺省命名空间的包写裸键，
条目写在表的最前。`--dev` 写入
`[dev-dependencies]`，`--build` 写入 `[build-dependencies]`；`mcpp remove` 接受同样的旗标，不带时从
`[dependencies]` 移除。点号键已经定义了一个表之后又用表头重新打开它——`[dependencies]` 下有 `compat.libpng`，
其后又写 `[dependencies.compat]`——是同一个表定义了两次，TOML 1.0 与每个严格的读者（toml++、Python 的
`tomllib`）都拒绝。mcpp 把两者合并读取，并报告弃用项 `reopened-dotted-table`（[docs/51](51-supported-versions.md)）；
下一次对该表执行 `mcpp add` 时，表头下的条目被改写为点号键。

#### 裸名过渡期（`2026.8.10.1` 起，`2026.9` 移除）

索引里每一个已发布的 `compat.*` 包，以及精确身份出现之前写下的每一份
manifest，都把它的依赖写成裸名 —— `gtest = "1.15.2"`。升级时让它们直接失败，
等于让一次程序发布，把已经发布、且无法追溯修改的数据作废，所以有一个版本的
过渡期：一个在 `mcpplibs` 未命中的裸名，仍可到达 `compat.<name>`，一个完全不
声明 namespace 的描述符，也仍可响应它的裸名。

但它不再是静默的：

```
warning: dependency 'gtest' resolved to 'compat.gtest' through the deprecated
bare-name search; namespace omission means `mcpplibs` only. Write the exact
package:
    [dependencies.compat]
    gtest = "1.15.2"
  (or run `mcpp add compat.gtest@1.15.2`). This fallback is removed in 2026.9.
```

写进 `mcpp.lock`、install 层与 cache 的是**规范身份**，因此歧义的拼法只存在
于一个地方 —— manifest 本身 —— 直到它被改写为止。`mcpp add gtest@1.15.2`
执行的正是这次改写。

这个过渡期**不适用于**写明了 namespace 的选择器（`mcpplibs.gtest` 未命中就
保持未命中），裸名也**仍然**永远到不了第三方 namespace。

**为什么只允许一个身份?** 依赖解析必须可复现。候选搜索会让两个短名相同的
namespace，由索引当时的状态来裁决，而新增一个索引就可能悄悄改变一个既有依赖
指向的目标。

**给 xpkg 作者：** 在一个索引描述符里，身份是 `(package.namespace,
package.name)` 这一对。namespace 是点分路径,**`name` 是单一的原子段**:

```lua
package = {
    namespace = "chriskohlhoff",
    name      = "asio",                 -- one segment; NOT "chriskohlhoff.asio"
}

package = {
    namespace = "mcpplibs.capi",        -- depth belongs here
    name      = "lua",
}
```

文件名只是一个提示 —— 描述符按它声明的身份被发现，所以
`pkgs/c/chriskohlhoff.asio.lua` 与 `pkgs/z/anything.lua` 解析结果完全相同。
`<name>.lua` 或 `<namespace>.<name>.lua` 是推荐写法（它们命中 mcpp 的快
路径），但不是强制要求。

较旧的完全限定拼法（`name = "chriskohlhoff.asio"`）仍被接受，因此已发布的
描述符不需要改动。`mcpp xpkg parse` 会校验这条规则，索引 CI 里应当运行它。
描述符身份要求 mcpp >= 0.0.106，精确选择器要求 mcpp >= 2026.8.10.1，两者都
使用 xlings >= 0.4.69。规范全文在 `docs/specs/package-identity.md`。

`mcpp new --template` 刻意复用同一套身份模型，而不是另造一套包文法：
`[ns.]name[@version][:tname]`。这里的裸名同样只表示 `mcpplibs`;version 与
模板名可以分别省略。省略 `tname` 会选中唯一的显式 default；若没有一个
`default = true` 而只有一个模板，该模板自动成为默认。多个未标默认的模板
是一个错误，绝不会按目录顺序选择。规范化的模板行见
`docs/specs/package-identity.md` §4.4。

### mcpp 何时刷新包索引

`mcpp build` / `run` / `test` **只在依赖无法用本地副本解析时**刷新包索引，
绝不会仅仅因为时间流逝就刷新。具体地说：本地根本没有索引、依赖的描述符不在
其中、一条 SemVer 约束在本地已知版本里无解，或某个确切版本因索引尚未收录
（上次同步之后发布）而安装被拒，这四种情况会触发刷新。刷新之后再问一次，仍无答案时构建才停止。
依赖图中的每一项依赖都是如此，包括路径依赖与构建程序的依赖，也不论包属于哪个命名空间
*（2026.12.24.1+，mcpp#1127；此前缺少的包不属于 `mcpplibs` 与 `compat` 时，构建不刷新即停止）*。
只要所有依赖都能在本地解析出来，不论本地索引多旧，构建都不会发出任何网络请求。

由此带来一个值得知道的推论：`^1.2` 这类约束，是对**本地索引已知的那些版本**
求解的。上游在上一次刷新之后发布的 `1.3.0`，在被主动取回之前不可见：

```bash
mcpp index update     # sync the index
mcpp update           # sync, then re-resolve dependencies
mcpp index status     # local state: state, age and revision
```

几个开关，按优先级从高到低：

| 开关 | 效果 |
|---|---|
| `--offline`（任意命令） | 完全不碰网络 —— 不刷索引、不下载、不自动安装工具链，也不发出 `git ls-remote`/`clone`。已安装的东西照常构建，包括 commit 已在 `mcpp.lock`、克隆已在缓存里的 git 依赖；home 缺少的载荷在写明了归档目录时取自归档目录（见下文） |
| `MCPP_OFFLINE=1` | 同上，作用于整个 shell 会话或一次 CI job |
| `[build] offline = true`（2026.11.21.1 起） | 同上，由工程（`mcpp.toml`）或机器（`config.toml`）陈述；命令行与变量优先，其次工程，再次机器。`MCPP_OFFLINE=0` 在一次运行中关闭已陈述的 `offline` |
| `~/.mcpp/config.toml` 中的 `[index] auto_refresh = false` | 永不隐式刷新索引：依赖未命中时不刷新，索引的平台列未列出目标行时不刷新（2026.11.19.1 起），安装本地索引没有的包之前不刷新，工程自定义索引的首次同步也不做（该次构建停止，并指出 `mcpp index update`）。下载仍然可用。默认文件在 `[index]` 下已有 `auto_refresh = true`：改这一行；再写一个 `[index]` 表即把这个键定义两次，读取时给出 warning（2026.12.6.1 起） |

`MCPP_NO_AUTO_INSTALL=1` 作为 `--offline` 更早、更窄的拼法，仍然被接受
（它只约束工具链的自动安装）。

一次刷新有时限。`[index] refresh_timeout`（单位秒，默认 120）是一次刷新
可用的最长时间；超过它就被终止，一条警告指出这个设置，构建像在任何一次刷新
失败之后一样，继续使用本地索引。经由 xlings 的安装，在 xlings 连续 300 秒
没有任何输出（包括心跳）时被终止。终止 mcpp 会一并终止它启动的 xlings 进程。

共用一个 home 的进程只刷新一次索引。发现另一个进程正在刷新的进程立即读取本地
索引，除非 home 读取的某个索引（provider 自己的 `xim`，或 home 声明的）还没有
任何包；这时它等待那次刷新结束，读取其取回的内容，而不是报告没有本地索引
（2026.11.13.1 起；provider 自己的索引与尚未写入的目录，2026.11.22.1 起，mcpp#927）。

对任意命令加 `-v`，可以看到每个依赖的判定结果与原因。

### 离线构建与 mcpp fetch（2026.11.21.1 起）

`mcpp fetch` 是构建中「取得所需之物」这一步的命令形式。它像 `mcpp build` 一样、
并在工程有测试时也像 `mcpp test` 一样，解析并规划每个配置 —— 依赖，工具链及其声明的
载荷，目标的基础层，构建程序的依赖，测试的依赖 —— 使所需之物都在 home 中，且不编译
工程的任何东西。dev-dependency 只约束两个依赖图之一，因此两者对共有的包可以取不同的
版本；两者都会取得（2027.1.2.1 起）。它接受 `mcpp build` 的选择选项（`--target`，可重复；`--toolchain`、
`--sysroot`、`--platform`、`-p`、`--workspace`、`--profile`、`--features`）。

```bash
mcpp fetch                       # 联网：把构建所需之物装入 home
mcpp fetch --to ./bundle         # 然后写入一个目录
mcpp fetch --from ./bundle       # 先把这样的目录装入本机的 home
mcpp build --offline             # 之后：不使用网络
```

- `--to <dir>` 写入本次运行用到的每个载荷及其闭包（xlings 的 `download --to
  --with-index`）、home 中已有的宿主工具由何构建、初始化 home 所用的工具
  （2027.1.2.1 起）、解析它们的每个索引的快照、构建用到的每个 git 克隆的
  `git bundle`，以及描述该目录的 `bundle.toml`。目录的布局不是接口：一个版本
  写出的目录，该版本与之后的版本都能读取。
- `--from <dir>` 把 bundle 的索引快照放到 home 没有自己的索引之处（home 以 git
  工作树保存的索引保持不变），以这些快照解析并安装包，把克隆导入
  `~/.mcpp/git`，然后像 `mcpp fetch` 一样规划。尚不存在的 home 被创建，并由
  bundle 完成引导。之后该目录可以移走。
- `--from` 拒绝缺少 `mcpp.lock` 所记版本的 bundle（`bundle-older-than-lock`），
  bundle 写于另一种宿主、或不是为所选目标写出时给出警告（`bundle-lacks-target`）。

离线运行需要 home 缺少的载荷时，按原因拒绝：

| 运行 | 拒绝 |
|---|---|
| 没有写明归档目录 | `offline-download-required`：不询问任何来源；补救说明本次如何成为离线，并给出 `mcpp fetch --to`、`--from` |
| 写明了归档目录（`[xlings] archives`、`MCPP_ARCHIVES`；25 —— Home、索引与存储） | 询问下载缓存与这些目录，不询问网络；都没有该归档时为 `artifact-unavailable-offline`，并附提供者列出的缺少项 |

`mcpp pack` 在程序之外为其他系统构建的部分（`okb` 包的 Windows 启动器）不由 `mcpp fetch`
取得；这样的包在有网络时制作。

离线时 git 依赖的提交取自 `mcpp.lock`，因此以 `mcpp fetch --to` 携带的工程应提交
它的锁。无论写明了哪些归档目录，`mcpp self doctor` 都不安装任何东西。

## `[dev-dependencies]` —— 测试依赖

```toml
[dev-dependencies]
compat.gtest = "1.15.2"
```

`mcpp build` 忽略这些依赖；`mcpp test` 解析并使用它们，且只用于测试单元：包自己的源文件
在 `mcpp test` 下与 `mcpp build` 下编译方式相同（2026.11.8.1+，见 [08](08-testing.md)）。`mcpp test` 自动
发现 `tests/**/*.cpp` 并把它们编译为测试二进制。运行器与框架无关：每个文件
是一个独立的二进制，由退出码判定 —— 裸 `main`、gtest（经 `[dev-dependencies]`
加 `gtest_main`）或任何其他框架，行为完全一致，`-- args` 会转发给每一个测试
二进制（例如 `-- --gtest_filter=...`）。注意：合成出来的测试目标名可能包含
`/`(`tests/00-a/0.cpp` → `00-a/0`)，这与 `[targets.*]` 的名字不同 ——
两个命名空间是刻意分开的（测试目标从不进入 manifest，也不参与发布）。测试
以它相对 `tests/` 的路径命名（`tests/00-a/0.cpp` → `00-a/0`），每个测试
独立编译（一个测试写坏，只让它自己失败；包或依赖本身损坏则报告为构建
错误），`mcpp test <pattern>` 与 `--message-format json` 分别提供过滤与
机器可读输出。

**正在构建的包在其自身的依赖图中代表它自己**（2026.11.9.1+）。经包的 `[dev-dependencies]` 到达的依赖可以指名正在构建的包：用一个本身使用
该库的测试框架测试该库（mtest 下的 `mcpplibs.os`）。这条边即该包自身，无论它要求哪个版本，未要求的版本会被说明；
第二份副本会在一个程序中把包的每个模块提供两次，而受测的是此处的这个包。根的 `[dev-dependencies]` 只服务它的测试，
因此框架到达该库而不形成包的环。

## `[build-dependencies]` —— 构建期依赖（mcpp 2026.8.29.1+）

```toml
[build-dependencies]
tomlplusplus = "3.4.0"                                    # build.mcpp 导入的库
protobuf     = { version = "35.1", tools = ["protoc"] }   # 构建期间运行的程序
```

`mcpp add --build <包>@<版本>` 在这里写入一条依赖（2026.11.27.1+）。一个包是不是构建插件由它的源文件回答——它的库
导入 `mcpp.core`——而 `mcpp add` 手里只有包的描述符，因此它不猜：不带 `--build` 时写入 `[dependencies]`，写在那里的
插件在第一次构建时被指出（下文的 `host-module-in-dependencies`），并给出移动它的两条命令 `mcpp remove <包>` 与
`mcpp add --build <包>@<版本>`。

一条依赖由两条轴描述（mcpp 2026.10.11.1+，SPEC-004 §12），每条轴在清单中有自己的位置。

- **段**决定依赖服务的配置。`[dependencies]` 与 `[dev-dependencies]` 服务目标：
  包为目标编译，链接进工程。`[build-dependencies]` 服务工程的构建程序
  （`build.mcpp`）：包为执行构建的机器编译，链接进该程序。配置沿 `[dependencies]`
  继承，因此构建依赖自己的依赖同样服务构建程序。
- **边上的请求**决定需要哪些产物。`[build-dependencies]` 的条目在没有列出 `tools`
  或 `artifacts` 时请求包的库；`host-module = true` 在它们之外再请求库，
  `host-module = false` 不要库。两者都未列出的条目省略该键：
  `mcpp.plugins = { version = "0.27.0", features = ["rules-spirv"] }`。`tools = [...]` 请求为执行构建的机器构建的程序，
  两个段都可以写。

| 条目 | 效果 |
|---|---|
| `[build-dependencies] x = "1.0"` | `build.mcpp` 导入 `x` 的公开模块、包含其公开头文件并链接其对象 |
| `[build-dependencies] x = { tools = ["gen"] }` | 程序 `gen`；不要库 |
| `[build-dependencies] x = { tools = ["gen"], host-module = true }` | 程序与库 |
| `[build-dependencies] x = { host-module = false }` | 都不要；只有 `x` 的目录（`mcpp::dep_dir`）与其载荷 |
| `[dependencies] x = { tools = ["gen"] }` | 目标中的库，以及该程序 |

`host-module` 这个名字早于它现在的含义：引入它时，构建程序只得到依赖的接口根模块；
已经进入已发布描述符的键不改名（SPEC-004 §5.2）。构建程序使用的库按完整的包编译：
它的包含目录、宏定义、特性、依赖与实现单元都参与，构建程序本身也由同一个计划编译
（30 —— `build.mcpp`）。

**同一个包写在两张表中。** 一份清单在 `[dependencies]` 与 `[build-dependencies]`
中写同一个包时，这个包有两个实例，一个为目标编译，一个为构建程序编译。两个请求有共同
容许的版本时，两者是同一个版本（见下文）。它们的特性分别激活：只由 `[build-dependencies]`
边请求的特性不进入目标实例。

**每个构建程序解析自己的构建依赖 *（mcpp 2026.11.19.1+）*。** 一个 C++ 程序只加载一个包的
一个版本；两个程序之间没有这个约束。目标（选择的成员、它们经 `[dependencies]` 到达的包与平台
加入的包）是一次解析，每个构建程序是另一次：一个包的 `build.mcpp`（或其规则合成的程序）连同它的
`[build-dependencies]` 及其闭包，平台的插件连同平台的构建依赖。

- 一次解析内的请求照旧合并；不能合并的两个请求被拒绝，消息写出该程序（`in the build program of
  app@0.1.0`）与每个请求者。
- 构建程序在其请求接受时保持已取得的版本，否则取目标或另一个程序已取得、且它的全部请求都接受的
  最新版本，都没有时才取索引中的最新版本。目标先解析，平台加入的层与能力缺省包括在内；一个程序
  先于它所持有的包的构建程序解析。没有冲突的构建因此保持此前的版本与构建程序的身份。
- 同一个包的两个版本只在程序之间并存：工程的 `build.mcpp` 可以用 `mcpp.plugins` 0.22.1，而平台的
  插件用 0.26.1。`mcpp.lock` 把第二个版本记为单独的条目 `<名字>+b<摘要>`，其 `programs` 列出取得
  它的程序。
- 根的 `override = true` 对每一次解析生效。

此前一次构建的所有解析共用一张表，工程的构建程序只能使用平台插件所用的版本（mcpp#972）。

**包的条件表由哪一行读取 *（mcpp 2026.11.19.1+）*。** 一个包的 `[target.<selector>.dependencies]`
由构建它的那一行读取（SPEC-004 §4.8）。目标的包由构建的目标读取。只经 `[build-dependencies]`
到达的包是构建程序的模块，由执行构建的机器的行读取：在 Linux 上以 `--target x86_64-macos-musl`
构建时，`build.mcpp` 的库取它的 `[target.linux.dependencies]`。两侧都请求的包为每一侧各读取一次。
`mcpp.lock` 记录两侧的包。

**为兼容保留的读法。** `[dependencies]` 中请求 `host-module = true`、或请求声明了
`rule_module` 的特性的条目，按 `[build-dependencies]` 的条目读取：这个包服务构建程序
而不进入目标，与 mcpp 2026.10.11.1 之前相同。该读法自 mcpp 2026.10.11.1 弃用，
自 mcpp 2028.1 移除（`host-module-in-dependencies`，51 —— 支持的版本）；
`mcpp why compat` 列出它的使用。

**只含程序的包，只贡献它的程序（mcpp 2026.9.16.1+）。** 一个声明的
`[targets]` 全部是程序（`bin`、`app`、`test`）的依赖，没有可链接的东西。
它的工具由工具子构建构建出来，子构建把这个包当作自己的根来解析；在消费方的
图里，它只提供它的工具与它的目录，别无其他：它自己的依赖不在那里解析，它的
源码不在那里编译，它的 `ldflags` 不进入消费方的链接。因此，一个程序可以
依赖请求它的那个包，SDK 正是这样提供一个针对自身构建出来的程序。没有
`[targets]` 表的包不受影响，即使某个 `src/main.cpp` 为它推断出一个程序。

包之间的环，在解析依赖图的地方就被拒绝，并列出环上的边，与缓存模式无关；
一个工具子构建再次请求正在构建的同一个工具时，在第一次重复处被拒绝，并给出
请求链。

与 `[dev-dependencies]` 不同，构建期依赖**会**被传递遍历，每个构建程序内
一个包一个版本：构建期依赖自己的依赖正是让它能工作的东西，它们与它一起服务构建程序。

一个 feature 可以为构建期请求划定范围，而无需另开一个声明处。
`[feature-deps.<name>]` 的条目可以用相同的源，重述一条已经无条件声明的
依赖，并为它追加 `tools`，所以"只在需要时才要"不需要另开一张表：

```toml
[dependencies]
spike.installer = { path = "../installer" }

[feature-deps.installer]
spike.installer = { path = "../installer", tools = ["installer"] }
```

这次重述要写出它的源，因为每一张依赖表都是如此：一个没有 `path`、`git`、
`version` 或 `workspace` 的条目会被当作命名空间表读取并被拒绝，拒绝消息会
说明要重述源。重述中的 `tools`、`features`、`host-module` 与 `reexport`
会加到这一行当前生效的声明上。重述若写了另一个源，会被拒绝，并列出两个源
(mcpp 2026.9.16.1+)；该版本之前它会被忽略。

**哪个编译器构建工具（mcpp 2026.9.27.1+）。** 请求工具的构建只决定一次它的工具链：
给出 `--toolchain` 时用它；否则取工具包自己的声明，按它自己的构建读取的方式读取（工作空间
成员先应用工作空间根的 `[toolchain]`、`[target.<triple>]` 与 `[indices]`），宿主行的
`toolchain` 先于 `[toolchain]`；都没有时取请求方编译构建程序所用的宿主工具链。目标平台自己的
工具（其版本组的成员）在平台所陈述的编译器属于另一种命令方言时，以平台的那一个构建
*（2026.12.27.2+）*：平台的工具按 GCC 与 Clang 编写，而 ARM64 上的 Windows 的缺省编译器 `cl.exe`
不能编译它们。这个决定传给工具的子构建，并写入工具库的键，因此在工作空间中 `mcpp build -p <tool>` 与为消费方
构建同一个工具使用同一个编译器。工具包的源树摘要跳过带有自己 `mcpp.toml` 的目录，修改
工作空间的成员不会使工作空间根提供的工具重建。工具包的清单写明的源文件与头文件目录属于这个工具，位于它的目录之外时
（`../../shared/*.cpp`），修改同样使它重建 *（2026.12.29.1+）*。

### 特性提供本包的工具（mcpp 2026.9.27.1+）

一个包的某个特性需要本包的程序在构建机器上运行时，在特性上陈述，消费方只写特性：

```toml
# 工具包
[features.codegen]
tools = ["codegen"]

[targets.codegen]
kind = "bin"
main = "src/codegen.cpp"
```

```toml
# 消费方
[dependencies]
toolpkg = { path = "../toolpkg", features = ["codegen"] }
```

启用该特性等同于在边上写 `tools = ["codegen"]`：程序为宿主构建，
`mcpp::dep_bin("toolpkg", "codegen")` 给出它的路径。不启用该特性的消费方什么都不构建。
条目指名的不是本包的 `bin` 目标时，清单在加载时被拒绝，消息列出本包的 `bin` 目标。

### 随消费方发布的依赖程序：`artifacts`（mcpp 2026.9.27.1+）

`tools` 为运行构建的机器构建程序。随消费方发布、在消费方的目标上运行的程序（更新器、
辅助进程）用 `artifacts` 请求：

```toml
[dependencies]
updater = { path = "../updater", artifacts = ["updater"] }
```

- 依赖的 `bin` 目标以消费方的目标与 profile 构建，作为消费方计划中的一个链接单元，输出到
  消费方的 `bin/`。在 `--target x86_64-linux-musl` 下它是 musl 程序。
- 这条边不把依赖的任何代码链接进消费方。同一个包另经普通边到达时照常链接。
- 这个程序按它自己的包所陈述的链接：与它依赖的包、满足它 `requires` 的包（供给者由谁选定不论）以及
  它们的链接参数一起。消费方自己的 `ldflags` 不进入它。需要不经系统加载器启动的程序在自己的目标上写
  `linkage = "static"`（[04](04-mcpp-toml.md)）。
- 消费方构建程序的 action 以 `${mcpp.artifact:updater/updater}` 在参数与输入中引用该程序；
  名称不对应任何 `artifacts` 条目时，规划失败并点名该占位符。
- `mcpp run` 不选择它，`mcpp pack` 把它放在消费方程序旁。

> 这个段很早就能被解析，而直到 2026.8.29.1，没有任何做决定的代码读过它：
> 写下它得到的是一份能加载的 manifest、零诊断、零效果。

### 每个程序里一个名字只对应一个模块（mcpp 2026.9.30.2+）

模块名在一个程序之内标识一个模块。编译器以模块名命名模块的实体与初始化函数，因此一个程序
不能链接两个同名模块。一次构建可以包含多个程序（一个包，以及它经 `artifacts` 发布的程序；
工作区的各个成员），其中每个程序都可以有自己的同名模块。

- import 在导入方所在包的闭包内解析：该包，以及它经依赖到达的每个包。闭包不沿
  `artifacts`、`tools` 与 `[build-dependencies]` 边延伸，这些边对应的程序另行构建。
- 被同一个程序链接的两个包不得提供同一个名字。此时构建被拒绝，消息点名其闭包同时包含两者的包。
- 除根包之外，每个包的 BMI 都位于构建目录中该包的子目录下，即 `gcm.cache/<package>/`
  （Clang 为 `pcm.cache`）；根包的 BMI 位于其名字处，与目标文件的规则相同（2026.10.1.2+）。
  导入其他包模块的编译，经一份模块映射得知该 BMI 以及它所导入模块的 BMI 位于何处：GCC 用映射
  文件（`-fmodule-mapper=`），Clang 用由 `-fmodule-file=` 行组成的参数文件，MSVC 用由
  `/reference` 行组成的参数文件（`@<构建目录>/modmap/<package>-<hash>.modmap`）。映射只列出该
  单元经其导入所能到达的模块，不含其他内容，因此命令不随图的其余部分变化。模块全部属于自身的
  项目，其构建目录布局与每条命令都与以前相同。
- 2026.10.1.2 之前，只有当图中两个包提供同一个名字时 BMI 才移到所属包的子目录下，且这样的包
  不从全局依赖缓存取用。两者都取决于命令选中了哪些包，因此在 `-p` 与 `--workspace` 之间每切换
  一次，工作区成员就被重新编译一次（mcpp#751）。
- clangd 在编译数据库中按名字查找模块，因此对两个包提供的同一个名字，编辑器可能显示另一个
  程序的模块。构建不受影响。

几个程序共用的模块，最好由一个包提供、其余的包依赖它；这样它只编译一次。

### 依赖的补丁，以及嵌入使用者的依赖（mcpp 2026.11+）

依赖边上的两个字段让一个包使用另一个包的源码而不拷贝它。

```toml
[dependencies]
"compat.zlib" = { version = "1.3.2", patches = ["patches/0001-fix.patch"] }
"compat.mimalloc" = { version = "3.6.1", embed = true, exclude = ["*/src/prim/prim.c"] }
```

**`patches`** 是 unified diff（`diff -u`、`git format-patch` 的输出），路径相对于声明它们的清单，
按顺序应用到该包已校验的源码上。

- 打过补丁的库是另一个库，即**变体**：它的身份是包、版本与补丁集；补丁集以各补丁 SHA-256 依序
  再取的 SHA-256 命名，与文件名无关。变体有自己的源码树（mcpp home 下
  `cache/src/<包>/<版本>+p<摘要>`），构建、BMI 与缓存条目都是自己的。两个包携带同一组补丁，得到
  同一个变体。
- 应用器是 mcpp 自己的，而且是精确的：一个 hunk 只在其头部所写的位置应用，每一行上下文与每一行
  删除都必须逐字节相符，否则构建被拒绝，并指出补丁、文件、hunk 与行号。不在别处查找，不转换换行。
  补丁中的路径带一级前导目录（`a/`、`b/`），应用时去掉。改名、复制与二进制改动被拒绝。
- 补丁中的文件以**包根**为起点：包解析得到的清单在归档中所在的目录（描述符写
  `mcpp = "*/run/mcpp.toml"` 时为归档中的 `run/`），因而布局相同的各版本可共用一个补丁。边上的
  `patch_root = "<dir>"` 另指一个目录，相对包根，且在包的源码之内。2026.11.9 之前以归档顶层为起点写的
  补丁按原写法应用，构建给出说明。
- `mcpp why deps` 报告每个依赖在构建中所读的包根（已应用其补丁）。补丁即 git 对该目录树的一份副本写出的差异：

  ```sh
  cp -R <包根> /tmp/zlib && cd /tmp/zlib
  git init -q && git add -A && git commit -qm base
  # 修改之后
  git diff > <项目>/patches/0001-fix.patch
  ```

  并由边的 `patches` 列出。再一个补丁以同样方式从打补丁后的构建所报告的包根写出，列在前者之后。
- 版本依赖与 git 依赖可以带补丁；`path` 依赖是使用者自己拥有的源码树，带补丁时被拒绝。
- `mcpp.lock` 记录变体，以及每个补丁的路径与 SHA-256；`mcpp emit sbom` 把它们写作组件的 pedigree。锁是文档，
  会被提交并在别的机器上读，因此不含绝对路径（SPEC-020 §10）：工程的清单以相对路径写的补丁，按从锁所在目录到它的
  路径命名（`../../patches/p.patch`，可以像清单自己的路径那样离开工程）；索引或 git 依赖的清单声明的补丁，按文件名；
  工程的清单以绝对路径写的补丁，位于锁的目录之内时按其相对路径，否则按文件名。最后一种是清单里写了一台机器的路径，
  提示一次（`machine-path-in-manifest`；25 —— home、索引与 store）。路径不是变体身份的一部分，`--locked` 不比较它；
  旧版本写了绝对路径的锁在下一次解析时重写一次。
- 一个程序只持有一个包的一个变体。同一配置中的两个程序（工作区的成员）可以各用自己的变体；一个
  程序同时到达同一个包的两个变体，或一个变体与不带补丁的该包时被拒绝，消息点名两者。
- 变体的源码树与缓存条目一样回收：`mcpp cache gc`、`prune`，以及构建之后超过
  `[cache] unused_days` 未用的。

**`embed = true`** 把依赖编进使用者。

- 依赖的源文件（按其描述选出，再减去 `exclude`，glob 相对于依赖的根目录）作为使用者的源文件编译：
  使用使用者的编译参数，并且对这些文件另加依赖的 include 目录与编译参数。
- 在这一配置中，该依赖自己不编译任何东西：指向它的其他边只取它的接口，定义由嵌入者提供。一个程序
  到达它而不含其嵌入者时被拒绝，消息点名两者。
- 依赖的链接参数与库不进入程序：定义由嵌入者提供，建立在嵌入者选定的操作系统层之上，链接什么由
  嵌入者陈述。
- `exclude` 只能与 `embed` 一起使用：一个单独构建的库若少编译一些文件，它对所有使用者都变了，
  这应当由补丁陈述。

C 库用 `embed` 携带分配器之类本身需要 C 库才能构建的依赖。使用其中任一字段的包在 `[package]` 中写
`mcpp = ">=2026.11"`，使旧版 mcpp 拒绝它，而不是不带补丁地构建它。

## 当前边界

- **只有两件事需要网络，而且只有这两件：** 解析一个在 lock 里没有 commit 的
  分支，以及克隆一个尚未缓存的 commit（`mcpp fetch --from` 导入的克隆即已缓存）。指向本地目录或 `file://` URL 的
  `git =`，两者都不需要，因此离线时从不会被拒绝。
- `mcpp.lock` 记录并核验一次解析，但不约束一次解析。见
  [51 —— 受支持的版本与兼容性](51-supported-versions.md)。
