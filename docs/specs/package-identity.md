# SPEC-001:包身份、依赖选择器与匹配机制

| 项 | 值 |
|---|---|
| **规范编号** | SPEC-001 |
| **标题** | 包身份(`package.namespace` / `package.name`)、`[dependencies]` 选择器与匹配机制 |
| **状态** | **评审中(Review)** —— 已实现 |
| **版本** | 1.19 |
| **最后修改** | 2026-12-25 |
| **最低实现版本** | 描述符身份:mcpp **0.0.106**;精确 selector:mcpp **2026.8.10.1**(xlings >= 0.4.69) |
| **作者/维护** | mcpp-community |
| **相关设计文档** | `.agents/docs/2026-06-20-package-resolution-architecture.md` §4<br>`.agents/docs/2026-06-26-identity-first-resolution-no-filename.md`<br>`.agents/docs/2026-07-25-issue278-descriptor-name-form-canonicalization-design.md`<br>`.agents/docs/2026-07-25-name-namespace-bidirectional-verification-report.md`<br>`.agents/docs/2026-07-25-name-namespace-canonical-implementation-spec.md` |
| **相关 issue** | [mcpp#278](https://github.com/mcpp-community/mcpp/issues/278)<br>[mcpp#960](https://github.com/mcpp-community/mcpp/issues/960) —— 发布写出的描述符形式(§3.5)<br>[mcpp#979](https://github.com/mcpp-community/mcpp/issues/979) —— 条目只含包自己的单元(§10.4 第 6 条)<br>[mcpp#992](https://github.com/mcpp-community/mcpp/issues/992) —— 已安装版本的清单一个读取函数(§3.5)<br>[xlings#381](https://github.com/openxlings/xlings/issues/381) —— 索引键缺命名空间维度(§3.3) |

## 规范用语

本文中的 **必须 / 禁止 / 应当 / 可以** 按 RFC 2119 的含义使用:

- **必须(MUST)/ 禁止(MUST NOT)**:强制要求,违反即为错误,由 lint 或运行期拦截。
- **应当(SHOULD)**:强烈建议;偏离需有充分理由。
- **可以(MAY)**:可选。

## 实现状态标记

本文同时描述**目标规范**与**当前实现**。每条规则标注状态:

| 标记 | 含义 |
|---|---|
| **已实现** | 自对应“最低实现版本”起的行为与本规范一致 |
| **部分实现** | 已有实现,但语义或覆盖面与本规范有差异(差异已注明) |
| **未实现** | 本规范要求但尚未支持;当前行为已注明 |

> 描述符身份规则自 mcpp 0.0.106 起实现;唯一精确 selector 自 2026.8.10.1
> 起实现。0.0.105 及更早版本要求的过渡形态(`name` 必须写成
> `<namespace>.<name>`)仍被接受为**兼容写法**,见 §8。

---

## 1. 范围与边界

### 1.1 本规范覆盖

- 索引描述符(`.lua`)中 `package.namespace` / `package.name` 的语义与形态
- `mcpp.toml` 中 `[dependencies]`(及 `[dev-dependencies]` / `[build-dependencies]` / `[feature-deps.*]`)的书写文法
- 从用户书写 → 唯一身份 → 描述符发现 → 身份校验 → 安装目标的完整匹配机制

### 1.2 边界:mcpp 不改动 xlings 规范

**mcpp 基于 xlings 已定的机制实现,不重新定义它们。** 下列属于 xlings 侧既定事实:

| xlings 既定机制 | 内容 |
|---|---|
| **寻址模型** | `<namespace>:<name>` —— 冒号前比对包声明的 `package.namespace`(**不是**索引名) |
| 索引作用域 | **每个索引一张表**;不同索引之间不共享键空间 |
| xpkg 安装目录 | `{package.namespace}-x-{package.name}` |

> ≤0.4.68 的索引**存储**实现只按裸 `name` 建键、`namespace` 退化为命中后过滤,与上面的寻址模型有落差。该缺口已由 [xlings#381](https://github.com/openxlings/xlings/issues/381) 在 **0.4.69** 修复,索引改按 `(effectiveNamespace, name)` 建键。**mcpp 0.0.106 起要求 xlings >= 0.4.69。**

mcpp 的正确做法是**把描述符里读到的字面值原样使用**,而不是在自己这边重新推导一遍。本规范的多数条款是这句话的展开。

---

## 2. 数据模型:身份是二元组

> **一个包的身份是 `(namespace, name)` 二元组。文件名、安装目录名、用户的书写方式都不是身份,而是身份的派生或输入。**

| 字段 | 角色 | 形态 |
|---|---|---|
| `package.namespace` | 命名空间,**点分层级路径** | 可为空;`compat` / `mcpplibs` / `mcpplibs.capi` / `a.b.c` |
| `package.name` | 包名,**单一原子段** | `zlib` / `asio` / `lua` |

**层级一律属于 `namespace`。** `(mcpplibs.capi, lua)` 是规范形态。

**已实现**:身份二元组模型贯穿 mcpp 全链路(`XpkgIdentity`、`canonical_xpkg_identity`、`xpkg_lua_identity_matches`)。

---

## 3. 描述符侧规范

### 3.1 `package.namespace`

- **可以**为空。空表示该包属于**默认命名空间的公共包**(如 `imgui` / `ffmpeg` / `opencv`),其裸 `name` 即为完整身份。
- 非空时,**必须**是点分路径,每段由字母、数字、`-`、`_` 组成。
- **可以**多级(`mcpplibs.capi`),多级用于表达真实的层级归属。

**已实现**。

### 3.2 `package.name`

> **规范:`name` 必须是单一原子段,禁止包含 `.`。任何层级都必须放进 `namespace`。**

```lua
-- 规范形态
package = { namespace = "chriskohlhoff", name = "asio" }
package = { namespace = "mcpplibs.capi", name = "lua"  }
package = { namespace = "",              name = "imgui" }

-- 层级留在 name 里
package = { namespace = "mcpplibs", name = "capi.lua" }
```

**已实现**(0.0.106)。`mcpp xpkg parse` 与安装路径共用同一谓词校验。

**兼容写法**:0.0.105 及更早版本要求的完全限定拼写仍被接受 ——

```lua
package = { namespace = "compat", name = "compat.zlib" }   -- legacy,短名 = "zlib"
```

命名空间前缀会被剥离后再判定,只有**剩余部分**必须是原子段。现网全部已发布描述符都是这个形态,因此**不会**因本规范而失效。

### 3.3 `(namespace, name)` 唯一性

> **同一个索引内,`(namespace, name)` 必须唯一。**

身份是二元组(§2),唯一性因此也按二元组要求 —— `(alpha, asio)` 与 `(beta, asio)` 是两个不同的包,**可以共存于同一个索引**。

这与 xlings 的寻址模型一致:目标写作 `<namespace>:<name>`,冒号前比对包声明的 `package.namespace`,显式写出命名空间即可消歧。

**规范如此**。

**已实现**。xlings **0.4.69** 起索引按 `(effectiveNamespace, name)` 建键([#381](https://github.com/openxlings/xlings/issues/381)),同一索引内两个同短名不同命名空间的包各自可寻址;mcpp 始终传入唯一精确身份。

e2e `163_identity_first_resolution.sh` 端到端锁住:同一 path 索引内 `(alpha, widget)` 与 `(beta, widget)` 各自安装到 `alpha-x-widget` / `beta-x-widget`。

> ≤0.4.68 的环境下该场景不可用(其中一个包不可达)。mcpp 0.0.106 因此要求 xlings >= 0.4.69。

### 3.4 描述符文件名

> **文件名不参与任何解析,可以任意。应当使用 `<name>.lua` 或 `<namespace>.<name>.lua`。**

身份来自文件**内容**声明的 `package.{namespace,name}`,与文件叫什么无关。

**已实现**(0.0.106)。两个半边都已兑现:
- **命中后的校验**:任何候选都必须通过 `xpkg_lua_identity_matches` 复核声明身份(防止 `compat.zlib` 请求被外来的裸 `zlib.lua` 满足)。
- **发现**:推荐文件名作为**快路径**先探测;全部落空时回落到按声明身份扫描 `pkgs/**/*.lua`。因此叫任何名字、放在任何字母目录下的描述符都能被找到,而符合推荐命名的索引**不付出任何扫描开销**。

e2e `163_identity_first_resolution.sh` 锁住:身份为 `(acme, widget)` 的描述符命名为 `pkgs/z/totally-unrelated-name.lua` 仍可解析安装。

推荐文件名(快路径探测顺序,非规范):

| 请求身份 | 探测的文件名(按序) |
|---|---|
| `(mcpplibs, cmdline)` | `cmdline.lua`, `mcpplibs.cmdline.lua`, `compat.cmdline.lua` |
| `(compat, zlib)` | `compat.zlib.lua`, `zlib.lua` |
| `(∅, imgui)` | `imgui.lua`, `compat.imgui.lua` |

### 3.5 描述符的 `mcpp` 字段

> **`mcpp` 字段陈述清单在何处,有且只有两种形式。**

| 形式 | 写法 | 含义 |
|---|---|---|
| 指针形式(Form A) | `mcpp = "<glob>"` | 载荷带有清单。glob 相对版本目录,**必须**恰好匹配一个 `mcpp.toml`;该文件所在的目录是包根 |
| 内联形式(Form B) | `mcpp = { ... }` | 载荷不带清单,该表即清单。键的集合是封闭的(`kKnownXpkgKeys`),`sources` **必须**给出;包根是版本目录 |

- 字段缺省时按指针形式处理,依次尝试 `mcpp.toml` 与 `*/mcpp.toml`。
- 表中指向载荷内清单的写法**不是**第三种形式:`manifest` 键不存在。带 `manifest` 而没有 `sources` 的表被拒绝,
  消息写出指针形式的写法。
- 读取方**必须**经同一个函数(`mcpp::pm::descriptor_manifest`)取得清单与包根。构建的布局核对、安装前的子依赖、
  读清单、补丁根,`mcpp new --template` 与 `mcpp xpkg parse` 都经由它;包根之下的 `templates/` 是模板的位置,
  一个包因缺少该目录被拒绝,不因其描述符的形式被拒绝。
- 已安装版本的清单**必须**经同一个函数(`mcpp::pm::installed_manifest`)读取:指针形式的清单若是归档中某个
  workspace 的成员,接受该 workspace 的继承,与同一提交的 git 克隆相同(#690);清单未写命名空间时取描述符的命名空间。
  构建的依赖图与包特性的查询(SPEC-004 §16)都经由它,二者对同一个版本不会读出不同的清单(mcpp 2026.11.21.1,mcpp#992)。
- `mcpp publish` 与 `mcpp emit xpkg` **必须**写出读取方读取的形式。发布的归档是包的源码树,顶层目录内有清单,
  因此写出 `mcpp = "*/mcpp.toml"`;模块、依赖与运行期要求只由清单陈述,不写入描述符。

**已实现**(mcpp 2026.11.19.1)。此前 `mcpp publish` 写出带 `modules`、`deps`、`runtime` 与 `manifest = "mcpp.toml"` 的表,
六处读取方各自按字段的种类分支,没有一处读取它(mcpp#960)。单元测试 `XpkgEmit/WhatIsWrittenIsRead`
把写出方的输出交回读取函数;e2e `index::listing/06 emit xpkg` 与 `index::published/…` 断言发布的描述符可解析、
可作为依赖、可作为模板包。

---

## 4. 消费侧规范:`[dependencies]` 书写文法

用户写的是 selector;它必须在 O(输入长度)、无 I/O 的解析阶段规范化成**唯一一个** `(namespace, name)`。索引状态、候选顺序或已安装内容不得参与身份决定。

### 4.1 四种书写形式

| # | 写法 | 规范化身份 | 语义 |
|---|---|---|---|
| 1 | `[dependencies]`<br>`cmdline = "0.0.2"` | `(mcpplibs, cmdline)` | **裸名**。省略 namespace 只表示默认 `mcpplibs` |
| 2 | `[dependencies]`<br>`acme.widget = "1.0"` | `(acme, widget)` | **点式选择器**。最后一段是 name,之前所有段是 namespace |
| 3 | `[dependencies.acme]`<br>`widget = "1.0"` | `(acme, widget)` | **命名空间子表**。与 #2 完全等价 |
| 4 | `[dependencies]`<br>`"acme.widget" = "1.0"` | `(acme, widget)` | **引号点式键**(legacy source shape)。身份仍与 #2/#3 相同 |

**已实现**(`parse_package_selector` / `normalize_package_selector` / `make_direct_dependency_selector`)。

**#2 与 #3 只有 TOML 版式差异,没有解析差异。** 新增索引或同短名 sibling 不能改变其身份。

推荐的写法是 #2,按名字的次序排列;`mcpp add` 即如此写出,清单已有 #3 的表头时写入该表(SPEC-004 §17,
mcpp 2026.12.4.1)。

多级命名空间同理,`ns` 逐层累积:`[dependencies.mcpplibs.capi]` + `lua = "0.0.3"` → 单候选 `(mcpplibs.capi, lua)`。

### 4.2 裸名就是默认 mcpplibs

> **裸名(#1)只能表示 `(mcpplibs, name)`。`compat`、第三方 namespace 与无 namespace 包都不会成为隐式候选。**

例如 gtest 必须写成 `compat.gtest` 或 `[dependencies.compat] gtest = ...`;裸 `gtest` 请求的是不同身份 `(mcpplibs, gtest)`。

**适用范围**:本条约束由索引解析的选择器(`version` 依赖)。对 `path` 或 `git` 来源,包由声明行固定,
其清单声明自己的命名空间(§5.4);此时裸键**只表示短名**,不表示 `mcpplibs`,采用清单声明的命名空间不是对键的
纠正,也不产生告警。写出命名空间的键(`[dependencies.ns]` 表或带点的键)则声明了一个身份,清单与之矛盾时仍告警(§5.4)。

**已实现**(2026.8.10.1)。默认 namespace 的依赖身份门禁不再接纳 `compat` 或无 namespace descriptor。

**设计理由**:全域按短名搜索会让解析结果取决于「本机装了哪些索引」——
1. 两个命名空间拥有同名包时,胜负由索引顺序决定,而用户 `[indices]` 添加的索引之间**没有全序**;
2. **新增一个索引可能悄悄改变某个既有依赖解析到的包**(供应链隐患);
3. 同一份 `mcpp.toml` 在不同机器上可能解析到不同的包。

依赖解析的**可复现性**优先于书写便捷性。

#### 4.2.1 过渡期（`2026.8.10.1` 起，`2026.9` 移除）

索引里已发布的 `compat.*` 包与既有用户 `mcpp.toml` **全部**使用裸名写法。
让它们在一次 mcpp 升级后直接失败，等于「发布一个程序，让已经发布、且无法追溯修改的
数据失效」——这与「索引抬高 floor 不得让旧客户端变砖」是同一条判据的两个方向，
两边都必须**降级**而不是变砖。

所以省略 namespace 的 selector 在一个版本内保留一条**出口坡道**：

1. 先精确解析 `(mcpplibs, name)`；
2. **仅在未命中时**，再依次尝试 `(compat, name)` 与「descriptor 自己不声明 namespace」
   这一级；
3. 命中即打印弃用警告，内容包含实际选中的完整身份与可直接粘贴的 manifest 片段；
4. 写入 lock、install 与 cache 的是**规范身份**（`compat.gtest`），歧义拼写只留在
   用户 manifest 里，直到用户改它；
5. `mcpp add <裸名>` 直接把规范点分形式写回 `mcpp.toml`——碰一次就迁移一次。

不适用的情形（**不是**过渡期的一部分）：

- 写明了 namespace 的 selector（`mcpplibs.gtest`、`[dependencies.mcpplibs]`）——
  那是一个身份声明，未命中就是未命中；
- 第三方 namespace——裸名从来、且仍然不可触达（§4.2 的供应链理由不变）。

> #278 修掉的缺陷是**静默**：mcpp 带着一个用户从未写过的 namespace 继续往下走，
> 并且不说。一条带完整身份的警告已经消灭了「静默」，同时保住了已发布的数据。
> 同一个版本对 `ns:name → ns.name` 用的也是同一套过渡期处理。

### 4.3 解析失败时的诊断

唯一身份落空时,mcpp **必须**明确失败并列出该身份;若同短名存在于其他 namespace,**应当**只在诊断中给出可复制的显式 selector,禁止把提示结果回灌解析。

**已实现**(2026.8.10.1):

```
error: dependency 'asio': no package found
  tried: (mcpplibs, asio)
  a package with this name exists under another namespace:
    chriskohlhoff.asio
  namespace omission means `mcpplibs`. write the exact package:
    [dependencies]
    chriskohlhoff.asio = "1.38.1"
```

该 `did-you-mean` 扫描**仅**在已失败路径触发,结果**只进错误文案**,禁止回灌解析、lockfile 或安装层。

迁移 release 对旧的 compact dotted 搜索做两件事:已有 lock 继续固定已记录身份;无 lock 时若旧的 `mcpplibs.<ns>` primary 确实存在,warning 同时显示旧/新完整 selector,但仍不回退。

### 4.4 `mcpp new --template` 的同源 selector

模板不拥有第二套包身份。`--template` 与 `--list-templates` 复用 §4 的精确
`PackageSelector`，只在包身份/版本之后增加模板名轴:

| 输入 | 规范结果 |
|---|---|
| `pkg` | `(mcpplibs, pkg)` + latest stable + default/单模板 |
| `pkg@1.2.0` | `(mcpplibs, pkg)` + 以 `1.2.0` 为前缀的最高键 + default/单模板 |
| `pkg@=1.2.0.1` | `(mcpplibs, pkg)` + 键 `1.2.0.1` + default/单模板 |
| `pkg@^1.2` | `(mcpplibs, pkg)` + 满足要求 `^1.2` 的最高键 + default/单模板 |
| `acme.widget` | `(acme, widget)` + latest stable + default/单模板 |
| `acme.widget@1.2.0:docking` | `(acme, widget)` + `1.2.0` + `docking` |

完整文法为 **`[namespace.]name[@version][:tname]`**,`@version` 按 §4.5 读取。namespace、version、tname
分别可省略；namespace 的省略语义与依赖完全一致，只表示默认 `mcpplibs`。模板默认
规则按以下顺序且必须唯一:

1. 正好一个 template 声明 `default = true`，选择它；
2. 没有显式 default，但当前已解析包版本只有一个 template，选择该单模板；
3. 多个 template 且没有 default，hard error 并提示 `--list-templates`。

模板目录顺序、索引顺序和本机缓存都不得参与选择。`--variant` 不属于词汇表。
scaffold 必须先解析完整 PackageId/version/template，再以 sibling 临时目录事务生成；
失败不得留下目标目录。旧 `pkg:` 的“列举模板”含义仅保留一个 release train 的迁移
warning，规范列举命令是 `mcpp new --list-templates pkg`。

### 4.5 命令行中 `@` 的读法

命令行中的 `<包>@<版本>`(`--template`、`--list-templates`、工具链的指定与 xlings 的引用)是寻址文法,
清单中的版本字符串是要求文法(§4),二者各有一种读法:

| 写法 | 读法 | 例 |
|---|---|---|
| `<包>@<版本>` | 按书写的精度的前缀:写出的各段相等,更细的段任意,取其中最高的键 | `@1.19.0` 选 `1.19.0.2`;`@16` 选 16.x 中最高者 |
| `<包>@=<版本>` | 一个键的精确匹配 | `@=1.19.0.1` |
| `<包>@<运算符><版本>`(`^`、`~`、`>=`、`*` 等) | 要求文法,与清单相同 | `@^1.19` |
| 不是版本的名字(`latest`) | 指名该键 | `@latest` |

精确匹配落空而存在更细的键时,错误**必须**写出这些键与两种写法(`1.19.0 is published as 1.19.0.2,
1.19.0.1: @1.19.0 selects 1.19.0.2, @=1.19.0.1 pins one`)。第四段在索引中有两种含义:上游本身的四段版本,
与包装层的修订;前缀的读法对二者都成立。(**已实现**,mcpp 2026.11.21.1)

---

## 5. 匹配机制

### 5.1 完整流程

```
用户书写(selector)
   │  §4.1 展开
   ▼
唯一身份 (ns,name)
   │  精确查询
   ▼
① 发现:先探测推荐文件名，落空后按声明身份扫描描述符（§3.4）
② 校验:xpkg_lua_identity_matches 复核声明身份  ← §5.2
③ 验证:descriptor 身份必须精确相等              ← §5.2
   │  落空 → §4.3 报错
   ▼
选定身份 (ns, name) → 派生 wire key / store dir(§6)
```

### 5.2 身份校验规则

给定请求 `(ns, shortName)` 与一个描述符,`xpkg_lua_identity_matches` 的判定:

| 请求 `ns` | 判定 |
|---|---|
| 描述符无 `name` | **接受**(无从校验,宽松) |
| `ns` 为空(仅内部 legacy discovery) | 短名相等即可;不得进入依赖 selector 主路径 |
| `ns == "mcpplibs"`(默认命名空间) | 依赖 selector 主路径要求描述符身份必须为 `mcpplibs`;底层 legacy API 的 `allowLegacyBareDefault` 只供非 selector 兼容调用 |
| 其他具体 ns | **精确相等** |

**已实现**。`compat.gtest` 与 `mcpplibs.gtest` 是两个不同身份。

### 5.3 空命名空间的兼容边界(P3)

旧 discovery 调用 `(∅, name)` 命中后,**必须**用描述符**声明的** `namespace` 作为最终身份,而不是候选的空值。新的依赖 selector 已先填充默认 namespace,不使用 discovery；模板 selector 在切换到同一共享解析链后也必须遵守该规则。

若描述符本身未声明 `namespace`(上游裸包如 `opencv`),则**空命名空间就是它的合法身份**,不得强行填充。

**已实现**(0.0.105)。此前空命名空间会流入 lockfile 与安装层。

### 5.4 `path` 与 `git` 依赖的身份取自其清单

`path` 与 `git` 依赖没有描述符查找,来源由声明行直接给定。它的身份**必须**是其清单
`[package]` 声明的 `(namespace, name)`,与指向它的键无关;键规范化后的身份与之不同时,
实现**必须**采用清单声明的身份。同一来源(§5.6)经不同的键到达时**必须**解析为同一个包。

键规范化后的身份与清单声明的身份不同,而解析完成的图中另有一个短名相同、命名空间不同的包时,
采用就是按名字取包:实现**必须**拒绝,理由 `dependency-key-identity`,写出键、两个身份、图中的另一个包
与应写的键(mcpp >= 2026.12.20.1,mcpp#1088)。

裸键(不在 `[dependencies.<ns>]` 表内、不带点)对这类来源只表示短名(§4.2),按清单声明的身份采用,
不按下文分组告警。清单声明的命名空间不是缺省命名空间时,这一读法登记为弃用 `path-dependency-by-name`
(docs/51),在可编辑的清单处警告,替代写法为完整身份的键(mcpp >= 2026.12.20.1)。写出命名空间而与清单矛盾的键,实现**必须**告警,
且**按声明它的清单与清单声明的命名空间分组**,每组一条:以相对项目根的路径点名声明清单,列出各个键,
提示以 TOML 写法给出,键为完整身份(例如 `write them in namespace xlings, for example
xlings.cancellation = { path = "modules/cancellation" }`;2026.12.4.1 起,此前为 `[dependencies.xlings]` 表的
短键)。告警在解析完成之后发出。

采用而非拒绝:来源已由声明行固定,§4.2 反对候选搜索的理由(索引状态改变依赖的指向)
在这里不成立。

### 5.5 git 引用 已实现(mcpp >= 2026.11.9.1)

- git 来源**至多**写出 `rev`、`tag`、`branch` 之一;写出两个以上**必须**被拒绝。
- 一个都不写时,引用为远端的**缺省分支**:名字取自远端的通告(`git ls-remote --symref <url> HEAD`),
  远端不通告时依次尝试 `main`、`master`,报告写出所用分支;引擎**禁止**写死分支名。缺省分支按 `branch`
  处理:锁记录解析得到的提交,离线时由锁回答。
- 命令行与环境变量中引用的字符串形式为 `[<ns>.]<name>@<版本>`(按 §4.5 读取)、`path:<dir>`(或路径)、
  `git+<url>[#tag=<t>|rev=<r>|branch=<b>]`、`builtin:<name>`(只用于提供者,SPEC-016 §3)。只以 URL 指名的
  仓库,其包名取 URL 的最后一段(去掉 `.git`),取得后的清单名按 §5.4 核对。
- 清单中写出的引用记入锁;只在命令行或环境变量中出现的引用不改写锁。
- 引擎在自身进程中读取仓库(远端通告的引用、所写引用处的检出),使用其余下载的代理与受信根,**禁止**以机器上有
  `git` 为前提。用户 git 配置中的 `url.<base>.insteadOf`、`http.proxy` 与 `http.sslCAInfo` **必须**生效,**禁止**写入该
  配置。它不服务的情形交给 git 程序:ssh 地址(机器上没有时安装提供者的 `xim:git`)、要求登录或证书不受信的
  远端(只用机器上的)、Git LFS 的文件(只用机器上带有 git-lfs 的;没有时检出中为指针,并经 `diag::degraded()` 报告)。`MCPP_GIT`
  指名的程序读取全部仓库。只有网络造成的失败重试;仓库或分支不存在时立即报告。克隆在目标旁建立后移入,中断的克隆
  **禁止**被当作完整的克隆。**已实现**(mcpp >= 2026.12.24.1)

清单未声明 `namespace` 时,身份的命名空间取键的命名空间(§5.3 的兼容边界)。此时同一
来源经两个命名空间不同的键到达,就是同一来源上的两个身份;实现**必须**在扫描源码之前
拒绝,点名二者。

`version` 依赖不受本条影响:它的身份就是键,由 §5.2 校验。

**已实现**(mcpp 2026.9.14.2)。判据:`tests/e2e/679_a_path_dependency_takes_its_manifests_identity.sh`。

### 5.6 来源身份(mcpp >= 2026.12.20.1)

经路径到达的包,来源是一对:**容器**,与包根在容器内的相对路径。

| 到达方式 | 容器 | 相对路径 |
|---|---|---|
| 工程的树:根、工作空间成员、工程里的路径依赖 | 物理目录(SPEC-020) | — |
| git 依赖,及其检出内的路径依赖 | 仓库地址与提交 | 包根相对检出的根 |
| 索引条目,及其载荷内的路径依赖 | 条目所述归档的 sha256 | 包根相对载荷的根 |

- 两个声明指向同一来源,当且仅当这一对相同。多个条目指向同一归档、各自解包时,同一成员在每份副本中
  是**一个**来源(mcpp#1098)。
- 按版本的请求与归档内的路径依赖指向同一来源,当请求的约束容许该成员的版本,且该版本的条目就是这个
  归档(同一 sha256);否则二者是不同的来源,按 §5.4 与覆盖的规则裁决。
- 一个来源在一次解析中只占一个位置:先到达的声明所读的那一份副本。依赖缓存按源码的名字寻址
  (§10.4,路径依赖为内容摘要),副本的选择不改变键与产物。
- 一次解析中,一个仓库的一个分支**只**对应一个提交:锁记录了该分支任一个包的提交时取之,否则取第一个
  解析它的包从远端读到的提交;图中来自该分支的每个包都用这一提交。`mcpp update <包>` 丢弃同一分支的
  全部记录,分支对它的每个包一起前进(mcpp#1089)。
- 经路径到达的成员按它自己的工作空间继承,在它的容器内查找(SPEC-004 §9 第 1 条,mcpp#1099)。

---

## 6. 派生量

三个派生量**全部**由描述符的字面 `name` 与 `namespace` 决定:

| 派生量 | 规范公式 | 状态 |
|---|---|---|
| xlings 索引键 | `<字面 name>` | yes |
| xpkg 安装目录 | `{namespace}-x-{字面 name}` | yes |
| 安装 target | `<namespace>:<字面 name>@<版本>` | yes |

**注意 target 的冒号前缀是包的命名空间**(xlings 的 *effective namespace*),不是索引名 —— 这正是同一索引内两个同短名包得以各自寻址的原因。无命名空间的上游包用裸字面名寻址,无前缀。

**关键性质**:三者只依赖字面值,**与 `name` 写成短名还是 legacy FQN 无关**。因此实现无需按形态分支,新旧描述符可长期混存。

实测佐证:`{namespace}-x-{字面 name}` 对现网全部 48 个描述符成立 —— `compat` + `compat.zlib` → `compat-x-compat.zlib`;`acme` + `asio` → `acme-x-asio`。两者都是正确的 xlings 行为。

---

## 7. 实现记录(0.0.106)

| # | 项 | 规范条款 | 落地方式 |
|---|---|---|---|
| 7.1 | 身份归一化去掉 split-on-last-dot | §2 | `canonical_xpkg_identity` 直接取声明的两个字段,仅为 legacy FQN 剥前缀。不再从 `name` 反推描述符未声明的命名空间 |
| 7.2 | 安装 target 用字面 `name` | §3.2 §6 | `prepare.cppm` 用 `extract_xpkg_name(luaContent)`(描述符已在作用域,零额外 I/O);读不到时回落旧渲染 |
| 7.3 | store 目录 | §6 | `{ns}-x-{短名}` 与 `{ns}-x-{legacy FQN}` 并列为一等候选,其余降为过渡兼容 |
| 7.4 | 文件名自由 | §3.4 | 推荐文件名为快路径;落空后按声明身份扫描 `pkgs/**/*.lua`。符合推荐命名者零扫描开销 |
| 7.5 | `name` 形态校验语义反转 | §3.2 | `xpkg_name_form_violation` 改判「短名必须原子」;legacy FQN 前缀先剥离后再判 |

**核心变化是三处「减法」**:不再从 `name` 反推命名空间、不再重新渲染 wire key、不再把规范 store 目录埋在猜测候选里。三处都是「值已在手却重新推导一遍」—— 与 #278 的根因同型。

---

## 8. 迁移

### 8.1 兼容矩阵

| | FQN 形态描述符(现网) | 短名形态描述符 |
|---|---|---|
| mcpp ≤ 0.0.105 | yes | `E_NOT_FOUND` |
| 实现 §7.2 之后 | yes | |

**只有一个破损格。** 因此:

1. mcpp 0.0.106 已发布,对两种形态都工作,**描述符可逐包迁移** —— 不是一次性切换。
2. 某个索引开始使用短名形态时,其 `index.toml` 的 `min_mcpp` **必须**同步抬到 **0.0.106**。这是硬性的:更低版本的客户端会静默 `E_NOT_FOUND`,无技术手段绕过。
3. 同一索引内**可以**长期混存两种形态。

### 8.2 索引作者的写法

```lua
package = {
    namespace = "chriskohlhoff",
    name      = "asio",                 -- 规范形态
}
```

已发布的 legacy 形态(`name = "chriskohlhoff.asio"`)**无需改动即可继续工作**;迁移到短名形态时,把该索引的 `min_mcpp` 抬到 0.0.106。

---

## 9. 端到端示例

### 9.1 第三方命名空间包

**描述符**(`pkgs/c/chriskohlhoff.asio.lua`,文件名仅为推荐):

```lua
package = {
    spec      = "1",
    namespace = "chriskohlhoff",
    name      = "chriskohlhoff.asio",   -- 过渡形态;规范形态为 "asio"
    xpm = { linux = { ["1.38.1"] = { url = "…", sha256 = "…" } } },
}
```

**消费**:

```toml
[dependencies.chriskohlhoff]
asio = "1.38.1"
```

**匹配过程**:

```
选择器 [dependencies.chriskohlhoff] + asio
  → 显式命名空间表 → 单候选 (chriskohlhoff, asio)
  → 发现:探测 pkgs/c/chriskohlhoff.asio.lua           
  → 校验:声明 (chriskohlhoff, chriskohlhoff.asio)
          归一化 → (chriskohlhoff, asio) == 候选        
  → 身份 (chriskohlhoff, asio)
  → wire key   chriskohlhoff.asio
  → target     chriskohlhoff:chriskohlhoff.asio@1.38.1
  → store dir  chriskohlhoff-x-chriskohlhoff.asio  (§7.2 后:chriskohlhoff-x-asio)
```

**等价写法**:`[dependencies]` + `"chriskohlhoff.asio" = "1.38.1"`。

**错误写法**:`[dependencies]` + `asio = "1.38.1"` —— 裸名不解析第三方命名空间(§4.2),报错并给出上述两种正确写法。

### 9.2 compat 必须显式选择

```toml
[dependencies.compat]
gtest = "1.15.2"
```

```
选择器 compat.gtest → 唯一身份 (compat, gtest)
探测 compat.gtest.lua,声明 (compat, compat.gtest) → 归一 (compat, gtest) → 
身份 (compat, gtest) → store dir compat-x-compat.gtest
```

### 9.3 多级命名空间

```lua
package = { namespace = "mcpplibs.capi", name = "mcpplibs.capi.lua" }  -- 规范形态:name = "lua"
```

```toml
[dependencies.mcpplibs.capi]
lua = "0.0.3"
```

身份 `(mcpplibs.capi, lua)` —— 层级在 `namespace`,`name` 是原子段 `lua`。

---

## 10. 工具地址:同一条身份规则(2026.9.6.6+)

`[xlings.workspace]` / `[xlings] deps` / `[feature-xlings.<f>]` 的条目寻址的是 xim 侧的
包,写法是 `[<ns>:]<name>[@<version>]`。**它们适用同一条身份规则:身份是
`(namespace, name)`,版本不是身份的一部分。** 命名空间缺省为 `xim`。

没有自己清单的包在索引描述符的 `mcpp` 表中以 `xlings` 与 `feature-xlings` 陈述这两张表,含义与 `mcpp.toml` 中相同;
`overrides` 与 `subos` 属于工程,描述符中**必须**拒绝(mcpp >= 2026.12.26.1,mcpp#1135)。

这一条此前只在 mcpp 的 `[dependencies]` 侧成立。工具侧有过两套定义:条件合并按包去重,
而跨包的划分比对整个地址串。于是工程钉 `xim:cuda-nvcc@13.3.33`、规则包钉
`@>=12.9.86` 时,系统认为那是两个包,把两份都装下来——每份数 GB——而 `xpkg_dir` 只
回答其中一个。**装了两份、用了一份,没有任何一句话提到它。**

统一之后:

- 版本是这个包上的**约束**,「钉具体版本」与「钉范围」是同一机制的两种取值;
- 同一身份在一次构建里**只安装一个版本**,由裁决与校验两步决定(SPEC-004 §4.5);
- `mcpp::xpkg_dir` 必须能回答范围——安装了却答「不存在」,是让规则包无法声明下界的
  那个缺口。

**边界不变(§1.2)。** 范围的**求解**仍由 xlings 执行:mcpp 把地址原样交出去,并按
已安装的版本目录回答查询。mcpp 这边新增的只有「哪一条声明胜出」与「胜出的那条是否
满足其余要求」,两者都不需要知道索引里有哪些版本。

### 10.1 版本位的回答与 xlings 一致(2026.9.27.1+)

一条地址的版本位在 mcpp 侧的含义**必须**与 xlings 选择载荷时的含义相同,否则 xlings 装下的
载荷在 mcpp 查询时不存在(mcpp#712:`libglvnd@1.7` 装下 `1.7.0.1`,`xpkg_dir` 回答空)。

1. xlings 每次安装在 `install_targets` 事件中报告每个请求解析到的载荷(接口协议 1.1)。mcpp
   按地址记录这一结果,之后的查询(根包、成员、依赖的构建程序)先读该记录,记录指向的目录
   存在且位于该包的载荷目录之下时,以它为答案。
2. 没有记录时,mcpp 在已安装的版本目录中按 xlings 的版本文法选择:先按字面匹配目录名;三段
   及以上的版本要求书写部分逐段相等,一至两段的版本表示前缀范围;预发布版本只精确匹配;
   `>=`、`^`、`~`、`*` 与以空格连接的多个运算符按 xlings 的语义求值;`latest` 与名称不参与
   比较。不带版本的地址取最高版本。
3. 一个声明过的地址在其安装记录仍在、载荷目录已不存在时,不算已安装:联网时重新安装,离线
   或关闭自动安装时拒绝,并点名缺失的地址(mcpp#716)。构建缓存记录一次构建读取的载荷目录,
   其中任一目录不存在时,快路径不复用该缓存。

两者的一致性由共享的测试向量判定:xlings 仓库的 `tests/data/semver-vectors.tsv` 列出
「请求、可用版本、当前版本、期望结果」,mcpp 的 `mcpp.xpkg_version` 以同一组向量测试。

### 10.2 打包修订 `revision`(2026.9.27.1+)

索引条目的 `revision` 是同一上游版本的打包修订号(非负整数,缺省为 0),见 xim-pkgindex
V2 规范。版本回答「装的是哪一个上游版本」,修订号回答「装的是该版本的哪一次打包」;修订号
不进入地址,也不参与 §10.1 的选择。

索引条目还可以声明 `floor`(`0 ≤ floor ≤ revision`,缺省 0):该版本仍可使用的最旧打包修订号
(xim-pkgindex V2 规范,2026.10.17.1+)。一个已安装载荷相对它的索引条目有两个相互独立的事实,由提供者
回答(xlings 的 `payload_status`,协议 1.11):

- **可用(usable)**:载荷完整,且记录的修订号不低于 `floor`(未记录修订号的载荷可用);
- **当前(current)**:载荷完整,且记录的修订号等于 `revision`。

mcpp 侧的使用:

- 工具链、运行时与宿主工具的载荷按意图解析(2026.10.17.1+)。构建、运行、测试、打包与诊断等**使用**命令
  使用一个可用的载荷,**禁止**因它不是当前修订而替换它;不可用的载荷(缺失、不完整、低于 `floor`)在使用前
  安装或替换。显式的**供给**命令 `mcpp toolchain install` 把可用而非当前的载荷替换为当前修订。这些载荷的
  构建输入是载荷本身及其安装时解析出的闭包,不读描述符。
- 库依赖以依赖的索引条目的修订号判断一个已安装的依赖是否完整;修订号不同的载荷按未安装处理。库依赖的
  描述符在构建时被读取(链接面、flags),载荷必须与之同修订。
- 构建身份记录实际使用的修订号:修订号大于 0 的运行时载荷进入运行时契约(`revision=<n>`),修订号大于 0 的
  工具链载荷进入工具链的驱动身份(`payload-revision: <n>`)。修订号变化使依赖该载荷的产物重新构建;修订号为
  0 时两者的文本不变。
- 更新的修订在同一路径下替换载荷的文件,因此以路径识别 store 中文件的每一处**必须**同时以其载荷的修订号识别,修订号为 0
  时写法不变(mcpp >= 2026.12.26.1,mcpp#1140):全局依赖缓存、宿主工具与构建程序的身份(§10.4),std 模块的条目,单元缓存
  (编译所读的文件、按系统目录查找的目录与工具链的载荷),以及构建目录——它记录所读的每个载荷的修订号(`payloads`),其一与
  本次构建不同时清空,并说明是哪一个。
- 替换失败时提供者保留原载荷。只有供给命令会替换一个仍可用的载荷,它失败时报错,并说明仍在使用的修订号;
  使用命令只替换不可用的载荷,失败时没有可退回的载荷,报错。

### 10.3 载荷的身份与位置(2026.10.16.1+)

1. 载荷的身份是 `(namespace, name, version, revision)`。两个 home 中身份相同且完整的载荷可以互换:一个
   home **可以**以链接条目使用上游 home 中身份相同的载荷(见 [docs/25](../25-home-indices-and-store.md) §3);
   身份不同(含修订号不同)的载荷**禁止**互相代替。
2. 载荷所在的 store 由服务它的索引决定:mcpp 所服务的索引的载荷在 `<MCPP_HOME>/xpkgs`(项目索引在
   `<project>/.mcpp/xpkgs`),提供者自己的索引的载荷在提供者 home 的 store 中。
3. 载荷的完整性由提供者回答(安装记录存在、无失败标记、有内容);可用与当前的判定见 §10.2,同样由提供者回答。
   修订号与索引条目不一致不使载荷不完整(1.6 把它算入完整性,1.7 起移出)。mcpp **禁止**写入载荷,
   包括标记文件;一个载荷的路径按提供者的回答使用,**禁止**被规范化(链接条目的路径即其身份)。
4. **内联描述符的载荷(mcpp >= 2026.12.22.2)。** 一个版本目录**只**在含有包自己的源文件或包含目录时是载荷。描述符的
   `generated_files` 由 mcpp 写入该目录,**禁止**作为依据:提供者先创建目录,后放入内容。全部由生成文件构成的包不在此限。
   不是载荷的目录在交给提供者安装之前,其中由 mcpp 生成的文件**必须**移除,因为提供者把含有文件的目录当作已安装。
   没有安装记录的载荷**可以**是正在放入的载荷,在取得安装的次序之后**必须**重新查看。

### 10.4 源码的名字(mcpp 2026.11.19.1+,mcpp#974)

1. 一个依赖的源码由以下之一命名:索引包——`name@version`,载荷的修订号大于 0 时为 `<version>+r<修订>`(载荷在 store 中,
   只有更新的修订替换它,§10.2);`git` 依赖——
   解析得到的提交;`path` 依赖——其源码树内容的摘要,写作 `<version>+path.<摘要>`。摘要覆盖根目录下每个普通
   文件的相对路径与内容,不含 `target`、`.git`、`.mcpp`、引擎写在清单旁的 `compile_commands.json`,以及含有
   自己 `mcpp.toml` 的子目录(另一个包)。
2. 全局依赖缓存、宿主工具的缓存与构建程序的身份**必须**以同一个名字识别源码;以修改时间代替内容的名字
   **禁止**作为身份:同一份源码在另一处检出(如另一次 CI 运行)时名字相同,一次修改与它的撤销回到同一个名字。
3. 工程自己的树——根包、工作区的每个成员(不论命令选择了哪些)、位于本次构建的根或其上层构建(构建程序、
   宿主工具所服务的构建)的根之下的包——不以名字识别,在原处构建,**禁止**进入全局缓存。一个成员的编译参数
   因此与命令的选择无关。
4. `path` 依赖的条目在写入之前重新计算摘要,与键中的不同时**禁止**写入,并**必须**作为降级报告(`build/cache`,
   写出该包与它的树);同一棵树在另一个摘要下的条目在写入新条目时移除。
5. 一个不以名字识别的包使依赖它的包也不进入全局缓存。
6. 一个包的条目只含该包自己的编译单元:源文件位于该包根目录之下、且不在本次构建中嵌套于其下的另一个包的根目录
   之下的单元,与键所列的源文件是同一个归属。依赖的树可以包含构建它的工程(成员的构建程序导入仓库自身包的
   workspace):成员的单元属于成员,在原处构建,**禁止**进入依赖的条目。被另一个包并入的包(`embed = true`)的单元由并入它的
   包以自己的参数编译,**必须**归属后者(mcpp >= 2026.12.26.1)。
7. 一个条目记录它编译时所读的模块接口:它导入其接口的每个上游条目的键,与该条目接口内容的摘要(`bmi_digest`)。
   条目**只**在它导入的每个接口都由缓存提供、且摘要与记录相同时提供;一个上游在本次构建中编译(条目缺失,如被
   `mcpp cache gc` 移除)时,依赖它的包随之编译,构建之后按新的接口重新写入条目;上游不进入缓存时它也不进入。
   编译器按内容记录所导入的接口(GCC 的 CRC),同一份源码在另一路径编译出的接口是另一份内容。
8. 一个条目自足:取用它的构建**禁止**依赖编译它时所读文件的位置,因为那些文件可以属于一个已被删除的工程
   (工程自己的 store、一棵 `path` 树)。编译器的接口以路径记录头文件、并在使用时再次打开它们时(Clang:
   使用方以调试信息生成头文件中的内联函数),写入条目的接口**必须**以携带这些头文件内容的方式编译
   (`-fmodules-embed-all-files`);键区分携带与未携带的接口。

**已实现**(第 1 至 5 条 mcpp 2026.11.19.1,第 1 条的修订号 mcpp 2026.12.26.1,第 6 条 mcpp 2026.11.20.1,第 7 条 mcpp 2026.11.21.1,第 8 条 mcpp 2026.12.26.1,mcpp#1131)。此前全局依赖缓存只收索引包,宿主工具的
缓存以修改时间命名 `path` 包的树。2026.11.19.1 的条目收入根目录之下的每个单元,两个成员的 `src/main.cpp` 落在同一个
地址 `obj/src/main.o`,自干净的 target 目录构建时一个成员链接了另一个成员的目标文件(mcpp#979)。2026.12.24.1 及以前,被并入的
单元按路径归属被并入的包,其键不含并入一方以 `flags` 给出的参数,参数改变之后仍取用先前的目标文件。

### 10.5 版本表的读法(mcpp 2026.12.4.1+)

mcpp 不运行描述符,读的是 `xpm` 表的一个声明式子集;安装器(xlings 经 libxpkg)运行描述符。同一个条目的两种
读法**必须**一致,否则 mcpp 判定的修订与安装器记录的修订不同,每次构建都重装该包。

1. **版本的值。** 一个版本的值是就地写出的表;或是对描述符顶层 `local` 表的引用——整张表
   (`["2.0.0"] = snapshot`),或其中以字面键取出的一项(`["1.2.1"] = versions["1.2.1"]`)——按所引用的表读取。
   其他写法(函数调用、运算)是**未读**的:该版本的修订是未知,**禁止**当作 0;依赖的判定只依据载荷的文件,
   `mcpp xpkg parse` 拒绝该描述符,写出就地写表的改法。
2. **平台引用。** 平台表中的 `inherits = "<平台>"` 或 `ref = "<平台>"`(xpackage V1,libxpkg 0.0.64)是对另一
   平台表的引用,`inherits` 优先。一个平台持有自身未陈述的版本(自身的在前,被引用表的在后),并在自身未陈述
   `deps` 时持有被引用表的 `deps`;`deps = {}` 陈述为无。引用链被依次跟随;指向已经过的平台或 `xpm` 中没有表的
   平台时,链在此结束——与安装器相同——且 `mcpp xpkg parse` 拒绝该描述符并写出原因。
3. **读法不一致的报告。** 一次安装之后,mcpp 读到的修订与安装器为该载荷记录的修订不同时,mcpp 记录这一对数值
   (`<元数据缓存>/revision-reads/`),**必须**作为降级报告(`fetch/revision-misread`,写出两个数值、影响与改法),
   之后的构建对同一对数值不再重装;两者重新一致时记录被移除。

**已实现**(mcpp 2026.12.4.1)。此前第 1 条的引用读作修订 0:修订为 1 的条目每次构建都重装一次,并对已安装的包
显示 `Downloading`(2026-12-04 测得);第 2 条的引用平台按 2026.11.9.1 起的规则读作所有陈述版本的块共有的版本,
只有一个块陈述版本时与安装器一致,另一平台陈述不同版本时该平台没有版本;第 3 条不存在。

---

## 11. 变更记录

| 版本 | 日期 | 变更 |
|---|---|---|
| 1.19 | 2026-12-25 | mcpp 2026.12.26.1:§10:索引描述符以 `xlings` 与 `feature-xlings` 陈述工具(mcpp#1135);§10.4 第 6 条:被并入的包的单元归属并入它的包;第 8 条:条目自足,接口携带它所读头文件的内容(mcpp#1131);§10.2 与 §10.4 第 1 条:以路径识别载荷之处同时以其修订号识别(mcpp#1140) |
| 1.18 | 2026-12-23 | §5.5:仓库由引擎在自身进程中读取,git 程序只用于它不服务的情形;`MCPP_GIT`;克隆建立后移入(mcpp 2026.12.24.1) |
| 1.17 | 2026-12-22 | mcpp 2026.12.22.2:§10.3 第 4 条:生成的文件不证明载荷存在;正在放入的目录在取得安装的次序之后重新查看。 |
| 1.16 | 2026-12-18 | mcpp 2026.12.20.1:新增 §5.6 来源身份——容器与相对路径,同一归档的成员在每份副本中是一个来源,按版本的请求与归档内的路径依赖在条目即该归档时是一个来源,一个分支一次解析一个提交(mcpp#1098、#1089);§5.4 键与声明身份不同而图中另有同名包时拒绝(`dependency-key-identity`,mcpp#1088),裸键跨命名空间的读法登记为弃用 `path-dependency-by-name` |
| 1.15 | 2026-12-05 | §4.1 推荐写法为 #2,按名字的次序;§4.3 的诊断与 §5.4 采用声明身份的告警:提示的示例键为完整身份(`<namespace>.<name> = ...`),与 `mcpp add` 写出的形式相同(mcpp 2026.12.4.1) |
| 1.14 | 2026-12-04 | 新增 §10.5:版本表的读法——经局部表引用的版本按所引用的表读取,未读的写法修订未知并被 `mcpp xpkg parse` 拒绝;平台引用 `ref`/`inherits` 与安装器同样解析;读到的修订与安装器记录不一致时报告一次(mcpp 2026.12.4.1) |
| 1.13 | 2026-11-21 | §3.5 新增已安装版本的清单经 `installed_manifest` 读取,构建与包特性的查询共用(mcpp#992);§10.4 新增第 7 条:条目只按它编译时所读的接口提供(mcpp 2026.11.21.1) |
| 1.12 | 2026-11-21 | 新增 §4.5:命令行中 `@` 的读法——写出的前缀、`@=` 的精确键、带运算符的要求;§4.4 的模板表与 §5.5 的命令行引用按它陈述(mcpp 2026.11.21.1) |
| 1.11 | 2026-11-20 | §10.4 新增第 6 条:条目只含包自己的单元,嵌套于依赖树中的包(如成员的构建程序导入仓库自身包的 workspace)的单元属于该包,在原处构建(mcpp 2026.11.20.1,mcpp#979) |
| 1.10 | 2026-11-19 | 新增 §10.4:源码的名字——索引包的版本、git 依赖的提交、path 依赖的内容摘要;全局依赖缓存、宿主工具的缓存与构建程序的身份共用;工程自己的树在原处构建(mcpp 2026.11.19.1,mcpp#974) |
| 1.9 | 2026-11-19 | 新增 §3.5:描述符 `mcpp` 字段的两种形式、一个读取函数、发布写出指针形式(mcpp 2026.11.19.1,mcpp#960) |
| 1.8 | 2026-11-09 | 新增 §5.5:git 引用至多一个 ref、缺省分支、命令行的字符串形式(mcpp 2026.11.9.1) |
| 1.5 | 2026-09-27 | 新增 §10.1:版本位的回答与 xlings 一致(安装记录优先,其次按 xlings 版本文法选择;已记录而缺失的载荷不算已安装),mcpp#712、#716;新增 §10.2:打包修订 `revision` 的含义与 mcpp 侧的三处使用(mcpp 2026.9.27.1,xlings 2026.9.27.1) |
| 1.7 | 2026-10-17 | §10.2:新增 `floor`,区分可用与当前;工具链、运行时与宿主工具按使用/供给两种意图解析,使用命令不因修订号替换可用载荷;工具链载荷的修订号进入驱动身份;替换失败的语义。§10.3 第 3 条把修订号一致移出完整性(mcpp 2026.10.17.1,xlings 2026.10.17.1,libxpkg 0.0.65) |
| 1.6 | 2026-10-16 | 新增 §10.3:载荷的身份含修订号,身份相同的载荷可以经链接条目在 home 之间共用;载荷所在的 store 由服务它的索引决定;完整性由提供者回答,mcpp 不写入载荷(mcpp 2026.10.16.1,xlings 2026.10.16.1) |
| 1.4 | 2026-09-14 | 新增 §5.4:`path` 与 `git` 依赖的身份取自其清单,键规范化到另一身份时采用清单声明并告警,同一来源上的两个身份在扫描前拒绝(mcpp 2026.9.14.2) |
| 1.3 | 2026-09-07 | 新增 §10:同一条身份规则扩展到 xlings 工具地址(mcpp 2026.9.6.6)。此前工具侧有两套定义,同一个包被两处以不同版本声明时两份都装、只用一份 |
| 1.2 | 2026-08-09 | selector 收敛为唯一精确 PackageId:裸名只表示默认 mcpplibs,dotted 以最后一段为 name;移除 compat/空 namespace 隐式候选,加入 lock 保持与一个 release train 的双 selector 迁移 warning |
| 1.1 | 2026-08-03 | 按当前实现复核：澄清文件名发现是快路径加身份回退扫描，修正 legacy `package.name` 的 wire key 示例，并将 0.0.106 明确为最低实现版本 |
| 0.1 | 2026-07-25 | 首版草案。整合 #278 的双向验证结论:确立「身份 = `(namespace, name)`、层级归 `namespace`、`name` 为原子段」为规范形态,并如实标注 0.0.105 的过渡形态(强制 FQN)与全部待实现项 |
| 1.0 | 2026-07-25 | **mcpp 0.0.106 全部实现**:身份归一化去 split-on-last-dot、target 用字面 `name`、store 目录、文件名自由(快路径+身份扫描)、`name` 形态校验反转。xlings 0.4.69 修好 #381 后 §3.3 的 `(namespace, name)` 唯一自然成立。状态 草案 → 评审中 |
| 0.6 | 2026-07-25 | §3.3 改按 **`(namespace, name)` 唯一**表述(与身份数据模型、xlings 寻址模型一致);单仓同名冲突重新定位为 xlings ≤0.4.68 的**实现缺口**(xlings#381 修复中),不再作为规范约束或索引侧 lint 要求 |
| 0.5 | 2026-07-25 | §3.3 补「跨索引仓同名正常工作」的对照:约束**仅**存在于单个索引仓内(每仓一张独立表),跨仓由聚合产生多候选、显式 ns 即可消歧。同步补进 xlings#381 |
| 0.4 | 2026-07-25 | §3.3 关联上游 issue [xlings#381](https://github.com/openxlings/xlings/issues/381)(已提,含纯 xlings 最小复现) |
| 0.3 | 2026-07-25 | **修正 §1.2 与 §3.3 的定性**:此前把「索引以裸 `name` 为键」表述成 xlings 的既定设计,不准确。xlings 的**寻址模型本就是 `ns:name`**(`catalog.cppm build_match_` 用 `pkg->namespace_` 比对冒号前缀);问题在**存储实现**只按 `name` 建键、命名空间退化为命中后的过滤器。据此把该约束重新定性为 **xlings 的实现缺口(应提上游 issue)**,而非设计约束;修好后约束自动消失 |
| 0.2 | 2026-07-25 | §3.3 补充实证与成因说明:澄清 `(namespace, name)` 唯一才是数据模型的要求,`name` 唯一是 xlings 索引键空间缺少命名空间维度所致的**外部约束**;补同索引同名包的实测(一个装上、另一个 `E_NOT_FOUND`)、与 `name` 形态的关系(FQN 形态顺带规避、短名形态暴露)、以及短期 lint / 长期上游需求的承接方式 |

---

> 描述符身份规则自 mcpp 0.0.106 起实现;精确 selector 自 2026.8.10.1 起实现。当前实现符合本规范,状态为「评审中」。
> 英文版待补(`docs/specs/` 顶层按仓库惯例为英文,本文档先以中文成稿)。
