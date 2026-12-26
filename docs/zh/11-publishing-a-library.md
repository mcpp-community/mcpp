# 11 —— 发布一个库到 mcpp-index

[English](../11-publishing-a-library.md) | **简体中文**

**读者：** 希望自己的包能被别人写进 `[dependencies]` 的库作者。

**本章回答的那一个问题：** 从打好一个 tag 到成为一个可解析的包，要走过哪些步骤，
以及它们必须按什么顺序发生。

**不在这里：** 什么使两个包成为同一个包 —— [SPEC-001](../specs/package-identity.md)；
以及交付编译好的产物，那是 [12](12-binary-distribution.md)。在此之前：
[10 —— 打包一个应用](10-pack-and-release.md)。

一个库如何变成 `[dependencies]` 能够写出来的东西。这是**库作者**的链路；
[92 —— 发布 mcpp](92-release.md) 讲的是发布 mcpp 自身，
[10 —— 打包与发布](10-pack-and-release.md) 讲的是 `mcpp pack` 打包一个应用。

## 发布顺序

```
the library repo          merge → git tag → GitHub auto-generates the tag tarball
      ↓
gitcode mirror     a byte-identical copy, for the CN region
      ↓
mcpplibs/mcpp-index   pkgs/<x>/<name>.lua — GLOBAL + CN URLs + sha256
      ↓            publish-artifact.yml pushes a content-hash artifact
      ↓
consumers          bump the version in their mcpp.toml
```

每一支箭头都是一道关。漏掉任何一道都不会当场报错，而是在几小时后，以别人构建里
一句 `dependency not found` 或一个 404 的形式出现。

## 1. 打 tag

`mcpp.toml` 里的版本必须与 tag 一致。GitHub 自动生成
`archive/refs/tags/<tag>.tar.gz`，**那个 tarball 就是产物**，不需要另行上传。

```bash
git tag 0.0.48 && git push origin 0.0.48
curl -fsSL -o pkg-0.0.48.tar.gz \
  https://github.com/<owner>/<repo>/archive/refs/tags/0.0.48.tar.gz
sha256sum pkg-0.0.48.tar.gz          # ← the digest the index will carry
```

tarball 解开后是 `<repo>-<tag>/`，mcpp 在这层包装目录里查找 `mcpp.toml`。仓库自带
`mcpp.toml` 时，索引条目不需要 `mcpp` 字段。

## 2. 镜像到 gitcode

CN 条目必须是 GitHub tarball 的**逐字节拷贝**，只改文件名。否则两个区域对同一个
`sha256` 的理解就不一致。

```bash
gitany --account <账户> release create 0.0.48 -R gitcode.com/mcpp-res/<name>
gitany --account <账户> asset upload pkg-0.0.48.tar.gz --tag 0.0.48 -R gitcode.com/mcpp-res/<name>
```

`<账户>` 是 [gitany](https://github.com/Sunrisepeak/gitany) 中 GitCode 的账户（`gitany auth list`；
`xlings install gitany` 安装该工具）。`release create` 复用已存在的 release，`asset upload` 对同名且摘要相同的资产不做改动。

随后验证它，因为上传报告成功，与资源真的能取到，不是同一回事：

```bash
# GET, never HEAD — gitcode answers HEAD with 401 and GET with 302 → CDN 200
curl -fsSL -o cn.tar.gz \
  https://gitcode.com/mcpp-res/<name>/releases/download/0.0.48/pkg-0.0.48.tar.gz
cmp cn.tar.gz pkg-0.0.48.tar.gz      # must be identical, not merely present
```

## 3. 添加索引条目

在 `mcpplibs/mcpp-index` 的 `pkgs/<首字母>/<name>.lua` 中：

```lua
["0.0.48"] = {
    url = {
        GLOBAL = "https://github.com/<owner>/<repo>/archive/refs/tags/0.0.48.tar.gz",
        CN     = "https://gitcode.com/mcpp-res/<name>/releases/download/0.0.48/pkg-0.0.48.tar.gz",
    },
    sha256 = "<the digest from step 1>",
},
```

**为所有平台写一次。** 源码 tarball 在每个平台上是同样的字节，因此版本写在一个平台的块里，其余平台引用该块：

```lua
xpm = {
    linux = {
        ["0.0.48"] = { url = { GLOBAL = "…", CN = "…" }, sha256 = "…" },
    },
    macosx  = { ref = "linux" },
    windows = { ref = "linux" },
},
```

引用另一平台的平台——`ref = "<platform>"` 或 `inherits = "<platform>"`，即 xpackage V1 的平台引用——持有自身
未陈述的版本，并在自身未陈述 `deps` 时持有被引用平台的 `deps`。引用旁只陈述本平台独有的内容：`deps = { … }`，
没有时写 `deps = {}`。某平台缺少的版本会在该平台上以 `no such version` 失败，读起来像是消费方 manifest 里打错了字。

mcpp 自 2026.12.4.1 起读取平台引用（SPEC-001 §10.5）。更早的版本把引用平台读作所有陈述版本的块共有的版本，
只有一个块陈述版本时二者是同一组。版本的值是就地写出的表 `["0.0.48"] = { … }`；2026.12.4.1 之前的版本把经局部表
陈述的版本 `versions["0.0.48"]` 读作修订 0。`mcpp xpkg parse` 拒绝指向表中没有块的平台的引用、回到已经过的平台
的引用链，以及 mcpp 不读的版本写法。

不属于这三者的目标，按其目标行列出的块依次读取，与构建机无关（2026.10.30.1+）：

| 目标 | 依次读取的块 |
|---|---|
| Linux（含 Android 与 musl）、macOS、Windows | 分别为 `linux`、`macosx`、`windows` |
| `wasm32-emscripten` | `emscripten`，其次 `linux` |
| `<arch>-openkal` | `openkal`，其次 `linux`（平台可声明自己的：`[platform] descriptor_keys`） |
| iOS | `ios`，其次 `macosx` |
| 裸机（`<arch>-none-<abi>`） | `none` |

`xpm` 下的版本读取第一个存在的块及其引用的块；`mcpp` 段的按平台表读取第一个存在的块。一个为 Web 构建时有所不同的库——例如不要
Linux 块添加的 `-pthread`——写一个 `emscripten` 块；为裸机构建的库写一个 `none` 块，没有它就在裸机上没有版本。
2026.10.30.1 之前，这类目标读构建机的块，同一个项目在 Linux 与 Windows 机器上会得到不同的标志。

`mcpp` 表中的键对每个目标成立；写在某个平台的块中的同一个键只在目标是该平台时成立。平台由目标决定，与构建所用的底座无关：
经 openkal 为 macOS 交叉构建的程序（`aarch64-macos-musl`）读 `macosx`，ok 映像（`x86_64-openkal`）读 `openkal`。
`metadata`（2026.12.26.1+，在清单中写作 `[package.metadata]`）就是这样的键：任何目标都可能用到的内容写在顶层，只有一个平台
使用的内容写在它的块中，在那里取代同名的通用表。

```lua
mcpp = {
    sources = { "*/sqlite3.c" },
    linux   = { cflags = { "-D_GNU_SOURCE" } },
    openkal = {
        cflags   = { "-D_GNU_SOURCE" },
        metadata = { interface = { headers = { "sqlite3.h" }, words = { sqlite3_config = 3 } } },
    },
}
```

有自己的块的平台不再读它原先借用的块，因此该块写出所需的内容，不需要时写空值（`ldflags = {}`）。`mcpp xpkg parse` 指明一个块
漏写的键（`xpkg/platform-block`），加 `--all-os` 时读取段中的每个块。

## 4. 等待 artifact

**索引是一个 artifact，不是一次 git clone。** 合进 `main` 还不够：必须等
`publish-artifact.yml` 跑完并推出一个内容哈希 artifact，客户端之上还叠着一层刷新
TTL。手改缓存里的 `pkgs/**` 不起任何作用。

```bash
gh run list --repo mcpplibs/mcpp-index --workflow publish-artifact.yml --limit 1
rm -rf ~/.mcpp/registry/data/<namespace>    # force a client refresh
```

## 5. 从一次冷解析验证，再升消费方

这一步的意义在于：本地那份库的 checkout 会掩盖上面每一步的错误。要像一个陌生人
那样解析它：

```bash
rm -rf ~/.mcpp/registry/data/xpkgs/<ns>-x-<name>/0.0.48
mcpp build                            # must download and compile 0.0.48
```

只有到这时，才去升消费方的 `[dependencies]`。

> **不要**只用
> `find ~/.mcpp/registry -mindepth 1 -maxdepth 1 ! -name data -exec rm -rf {} +`
> 来强制刷新。`data/xpkgs` 位于第 2 层且名字不是 `data`，再来一次粗心的清理就会把
> 整个 payload 仓（约 800 MB 的工具链）一并删掉。恢复办法是先用 `mcpp self doctor`
> 重新 provision，再 `mcpp update`。

## 针对尚未发布版本的测试

在上面这条链还没走完时，可以手工向 registry 播种，让消费方在库发布之前就能编译：

```bash
REG=~/.mcpp/xpkgs/<ns>-x-<name>/0.0.48     # the store of mcpp's indices (25 §1)
mkdir -p "$REG"
git -C /path/to/library archive --format=tar --prefix=<repo>-0.0.48/ HEAD \
  | tar -x -C "$REG"
cp ../0.0.47/.xpkg.lua "$REG/.xpkg.lua"   # add a 0.0.48 entry to it
```

mcpp 的构建沙箱与网络隔离，`file://` 和 `http://127.0.0.1` 形式的索引 URL 都取不到，
因此播种缓存是唯一可行的办法。

**在相信「真的能用」之前，先删掉播种的那一份。** 播种出来的 0.0.48 与已发布的
0.0.48 对构建而言毫无区别，而当发布实际上已悄悄失败时，留在那里的正是播种的那一份。

## 发布工作空间成员 *(mcpp 2026.9.25.1+)*

成员的清单可以把 `version`、`[build]` 标志与 `x.workspace = true` 条目交给工作空间
提供（[07](07-workspace.md) §4.1）。两种发布方式都保留这一点。

- **描述符指向仓库 tag tarball 中的成员**（`mcpp = "*/libs/http/mcpp.toml"`）。使用方
  从 tarball 中读取成员的清单，并应用 tarball 所含的工作空间根，与通过 `git` 引用时
  相同。清单按原样发布。
- **在成员目录中执行 `mcpp publish` 或 `mcpp emit xpkg`。** 归档只包含成员自己的目录，
  因此其中的 `mcpp.toml` 被归一化：成员继承的值被写出，`x.workspace = true` 条目取得
  解析后的来源，对兄弟成员的依赖以版本依赖发布。原样的清单以 `mcpp.toml.orig` 保留在
  旁边，归一化后的文件同时写到 `target/dist/<identity>-<version>.mcpp.toml` 供审阅。归档由
  git 对象按提交的日期构建，两次运行产生相同的字节。不是工作空间成员的包与此前一样
  原样归档。

兄弟依赖按兄弟成员的版本发布。不写版本的 `path` 边取兄弟成员自己清单中的 `version`
*（2026.11.17.2+；此前该边被拒绝，拒绝消息给出应写的一行）*；写了版本的按所写发布：

```toml
[dependencies]
acme.util = { path = "../util" }                      # 发布为 acme.util = "<../util 的版本>"
acme.net  = { path = "../net", version = "0.3.0" }    # 按所写发布
```

兄弟成员的清单没有版本时拒绝。`mcpp publish` 同样拒绝包外、且不是工作空间成员的 `path`
依赖，以及位于成员目录之外的继承头文件目录，因为归档中二者都不存在。

### `mcpp publish` 写出的描述符 *（mcpp 2026.11.19.1+）*

描述符的 `mcpp` 字段有两种形式（SPEC-001 §3.5）。指针形式 `mcpp = "<glob>"` 指向载荷内的清单；
内联形式 `mcpp = { sources = ..., ... }` 是不带清单的载荷的清单。`mcpp publish` 与 `mcpp emit xpkg`
写出指针形式：

```lua
mcpp = "*/mcpp.toml",
```

归档是包的源码树，位于一个顶层目录之下，清单在其中，所以描述符只陈述清单的位置，不重复清单陈述的内容：
模块、依赖与运行期要求从 `mcpp.toml` 读取。`mcpp xpkg parse`、消费方的构建与 `mcpp new --template`
经同一个函数读取该字段，因此写出的描述符就是被读取的描述符。此前两条命令写出带 `manifest = "mcpp.toml"`
的表，它不属于任何一种形式；这样的描述符被拒绝，消息写出应当替换成的那一行。

### 名字、tag 与多个成员 *（mcpp 2026.11.17.2+）*

| 项 | 规则 |
|---|---|
| 归档与其顶层目录 | 包的身份：`<namespace>.<name>-<version>.tar.gz`；没有命名空间的包保持 `<name>-<version>.tar.gz`。跨命名空间共用短名的两个成员（`omui.core`、`hanim.core`）是同一 tag 下的两个归档 |
| 描述符 | `namespace` 与单段的 `name`（SPEC-001 §3.2），文件名与索引相同：`mcpplibs` 中为 `<name>.lua`，其他命名空间为 `<namespace>.<name>.lua` |
| tag | `--tag <模板>`，可含 `{version}`、`{name}`、`{namespace}`；不写时为 `v{version}`。描述符的 URL 为 `<repo>/releases/download/<tag>/<归档>` |
| 多个成员 | `mcpp publish --workspace`（可带 `--exclude`），或重复 `-p <成员>`：每个成员一个归档与一个描述符，位于工作空间的 `target/dist`，旁边是 `sha256sum -c` 可读的 `SHA256SUMS` |

```bash
mcpp publish --workspace --tag 'v{version}'      # 全部成员；版本相同时为一个 tag
mcpp publish -p mlibs.math -p mlibs.unicode      # 两个成员
```

tag 的模板对每个成员求值。tag 相同的成员属于同一 release；tag 不同时各有自己的校验文件
`SHA256SUMS-<tag>`。`mcpp publish` 写出归档、校验和与描述符，不创建 tag，也不创建 release。

## 写给 agent 的说明 *（mcpp 2026.12.6.1+）*

使用一个库的 agent 读 `mcpp info <包> --agent-skill-doc`。没有陈述时，它读到的是包的 `README.md` 的前 100 行，那通常
是写给浏览仓库的人看的。为此而写的说明用至多一百行陈述导入的模块、最小的程序、特性与第一次使用所需的接口；清单
点名它：

```toml
[package]
agent_skill_doc = "docs/skill.md"
```

文件全文输出，前言（Agent Skills 的 `name`、`description`）不输出。`mcpp publish` 拒绝包中没有或 HEAD 未跟踪的陈述
文件（`agent-skill-doc-unpublished`），超过 300 行时给出警告。较旧的 mcpp 把这个包作为依赖读取时不报告这个键；
用较旧的 mcpp 构建库自己的工程时，警告该键未知。

## 需要版本下限的 manifest 键

多数 `[build]` 键在较旧的 mcpp 上会干净地降级：警告该键不受支持、忽略它，构建要么
照常成功，要么以一条清楚的信息失败。`build_program_timeout` 就属于这一类 ——
较旧的 mcpp 会回落到 600 秒的默认值，如果这个值太短，也会明确报出。

**`module_extensions` 不属于这一类。** 较旧的 mcpp 会警告并忽略它，随后把那些文件
当作普通翻译单元编译 —— 得到的是一个**错误的构建**，而不是一次干净的失败：模块
接口不产生 BMI，故障在更晚的地方浮现，报错既不点名这条键，也不点名那个文件。

使用 `module_extensions` 的已发布包，必须在其索引描述符中声明一个 mcpp 版本下限。
下限机制必须能够**降级**：因客户端过旧而不可用的包，必须被报告为**不可用**，绝不能
报告为**不存在** —— 被告知「无此包」的客户端会不断刷新索引去找它。

## 检查清单

- [ ] `mcpp.toml` 版本 == git tag
- [ ] tag 已推送；tarball 可下载，sha256 已记录
- [ ] gitcode 资源已用 **GET** 验证，且与 GitHub 那份逐字节一致
- [ ] 索引条目写进了**三个**平台块
- [ ] `publish-artifact.yml` 已成功
- [ ] 冷解析（已删掉播种拷贝）能下载并编译
- [ ] 消费方已升版本
- [ ] 工作空间成员：已审阅归一化后的 `target/dist/<name>-<version>.mcpp.toml`
- [ ] `mcpp info <包> --agent-skill-doc` 输出 agent 应读的说明
</content>
