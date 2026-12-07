---
name: mcpp-release
description: Use when releasing a new version of mcpp — bumps version, creates tag, triggers release CI, and monitors until all platforms succeed. Covers the full release checklist to avoid common pitfalls like version string mismatches.
---

# mcpp 版本发布流程

## 版本号规范

**格式：`YYYY.M.D.N`**（日期版本，月/日不补零），例如 `2026.7.27.1`。
自 `2026.7.27.1` 起启用，此前为 `0.0.x`。与 xlings 生态一致（xlings 于同日从 `0.4.70` 迁入）。

第 4 段的语义：

> **`.0` 保留给正式版本 / 稳定版本。日常迭代默认从 `.1` 开始。**

即一天内可发 `.1`、`.2`、`.3` …… 若干次常规版本；`.0` 只在该版本被认定为正式 release 或稳定版时使用。

跨方案的序是单调的：`0.0.109` < `2026.7.27.1`，第一段从 `0` 变 `2026`，不存在回退。

> 比较逻辑见 `modules/versioning/src/version_req.cppm`。它支持 4 段；**改动那里时务必保证 `str()` 精确回写**，
> `src/pm/resolver.cppm` 用它重建依赖版本串，会流向 lock 文件与 xlings wire 地址。
> 尤其 `.0` 结尾的版本不能塌成三段。

## Overview

mcpp 有 **三个持久化版本位置**，以及 `ci-fresh-install` 的一个运行时推导值。它们分属
两组，在不同时间更新；把"正在构建的版本"与 bootstrap pin 一起前移会让 CI 尝试安装
尚未发布的 mcpp。

**第一组：正在构建的版本**（发布时改，走 bump PR）

1. `mcpp.toml` → `[package].version` — 构建系统读取的项目版本，release.yml 由它推导 tag
2. `modules/versioning/src/version.cppm` → `MCPP_VERSION` — 编译期硬编码常量（`--version` 输出、BMI 指纹、E0006 索引底线比较）

这两处必须**在同一个 commit 里**一起改：`tests/e2e/01_help_and_version.sh` 交叉比对
`mcpp.toml` 与 `mcpp --version`，只改一处 CI 立刻红。

**第二组：bootstrap pin —— CI 用哪个 mcpp 来自举**（发布并进索引之后才可改）

3. `.xlings.json` → `workspace.mcpp` — CI bootstrap 装哪个 mcpp

`.xlings.json` 必须指向一个**已经发布、镜像并进入索引**的版本。因此它在 bump PR 中
保持已有的可安装版本，直到发布收尾时才可前移。

`ci-fresh-install.yml` 的 `MCPP_PIN` 不是持久化 pin：`gate` 从最新 GitHub
Release 推导一次，所有安装 job 消费同一个输出。绝不能手工编辑或恢复字面量
`MCPP_PIN`，否则 gate 和实际安装版本会再次漂移。

`.github/tools/check_version_pins.sh` 校验版本关系和 xlings pin：

```bash
bash .github/tools/check_version_pins.sh
```

**必须用 `bash` 跑，不能用 `sh`。** 脚本用了进程替换（`done < <(...)`），POSIX
`sh`/dash 解析不了，用 `sh` 调用会在第 95 行附近报 `Syntax error: redirection
unexpected`。那是调用它的 shell 的问题，不是脚本的缺陷 —— 它的 shebang 是
`#!/usr/bin/env bash`，CI 也是用 `bash` 调的。别据此把这条 guard 当成坏的而跳过：
它是唯一能机器化捕捉 pin 漂移的东西。

也不要通过修改文档或 workflow 绕开动态 `MCPP_PIN` 设计。`src/provider/xlings/xlings.cppm` 的
`pinned::kXlingsVersion` 仍是 xlings 版本的唯一真源。

## 发布步骤

### 1. 确认 main 分支状态

```bash
git checkout main && git pull origin main
# 确认 CI 全部通过
gh run list --branch main --limit 3
```

缺省版本与索引比对（docs/51「缺省版本」）：每个 `[[default]]` 应为上游最新的正式发布。
`behind` 的一项在发版前移动（载荷先进入 xim-pkgindex），或在 CHANGELOG 中陈述保留的原因；
上游的发布页另行核对，索引可能落后于上游。

```bash
bash .github/tools/check_defaults.sh <xim-pkgindex checkout>
```

以分支保护和 `gh pr checks <pr-number>` 显示的 actual required checks 为准。
在 main 上监控当前运行时，检查 `ci` 这一个工作流的运行（它包含各平台、e2e 分片、
交叉构建与 `e2e-coverage`）；known-red 的腿（名字里带 issue 号）允许失败。跳过或
非 required 的 workflow 不是合入 gate。不要在 `ci` 红的时候发版。

### 2. bump 版本号（第一组两处，单个 commit，走 PR）

**只改第一组的两个文件**，并且在同一个 commit 里。`.xlings.json` bootstrap pin
**不要动**；`MCPP_PIN` 是 workflow 运行时推导值，绝不能手工编辑，见 Overview。

```bash
# 日期版本：当天序号从 .1 起；.0 仅用于正式/稳定版
NEW_VERSION="2026.7.27.1"

git checkout -b "chore/bump-$NEW_VERSION"

sed -i "s/^version.*=.*/version     = \"$NEW_VERSION\"/" mcpp.toml
sed -i "s/MCPP_VERSION = \".*\"/MCPP_VERSION = \"$NEW_VERSION\"/" modules/versioning/src/version.cppm

# 校验：mcpp.toml 与 MCPP_VERSION 相等，.xlings.json 不领先于正在构建的版本。
bash .github/tools/check_version_pins.sh

# 自查：构建产物真的报新版本。注意 target/ 目录名带指纹哈希，
# 版本一变就是新目录 —— 用 `ls -dt` 取最新的那个，`head -1` 会拿到旧二进制。
mcpp build && "$(ls -dt target/*/*/bin/mcpp | head -1)" --version

git commit -am "chore: bump version to $NEW_VERSION"
git push -u origin "chore/bump-$NEW_VERSION"
gh pr create --title "chore: bump version to $NEW_VERSION" --body "..."
# CI 绿后合入；版本 bump 同样禁止直推 main（见 mcpp-contributing）
```

要随这一版发布的 PR，合入前必须有一次全集的 CI。做法是给 PR 打上 `ci:full` 标签（需要测量时加 `ci:bench`），
然后推送（标签在 push 启动运行时读取）。这样 PR 自己的运行就是全集，结果在 PR 的检查中可见。不要以
`gh workflow run ci.yml --ref <分支>` 另开一次运行，也不要取消 PR 的运行（见 mcpp-contributing 第 5 节）。

全集运行通过时留下 `verified-<tree>`（设计 2026-11-20 §5.22），它的 `release-form` 作业留下四个发布归档。
版本号的两处、CHANGELOG 与文档中 `@NEXT@` 的替换都在这次运行之前提交：之后的任何改动都改变树，标记随之失效。
合入（squash）之后 main 的树与被验证的树相同，main 的运行只登记、保存缓存，不再运行测试，**不取消它**。
合入与打 tag 之间 main 移动过时，发布照常构建，摘要写明原因。

### 3. 创建并推送 tag

```bash
git tag "v$NEW_VERSION"
git push origin "v$NEW_VERSION"
```

Tag push 会自动触发 `release.yml` workflow。它的 `find` 作业由 tag 得到树：有运行验证过这棵树、且仍保留
四个 `release-*` 归档（七天）时，`promote` 提升它们（核对 `.sha256` 与 Linux 程序报告的版本），不再构建；
否则运行 `release-build.yml` 的四个构建。运行摘要写明 "Promoted" 或 "Built" 及原因。

### 4. 监控 Release CI

Release workflow 先由 `find` 决定提升还是构建。构建时四个平台构建（`release-build.yml`）**同时开始**，
各自把归档留作 artifact；`create-release` 在四个构建或 `promote` 通过后一次创建带全部归档的 GitHub
release（设计 2026-11-14、2026-11-20 §5.22）：

| Job | 平台 | 产物 | 依赖 |
|-----|------|------|------|
| `canaries` | — | 生态项目（xlings、mcppls）用候选版本构建 | 仅手动发布且勾选 `canaries` 时运行 |
| `find` | — | tag、提交、树与验证它的运行 | 无 |
| `promote` | — | 被验证运行的四个归档，作为 `release-promoted` | `find` 找到运行时 |
| `build-release` | Linux x86_64 | `mcpp-X.Y.Z-linux-x86_64.tar.gz`、源码包、`mcpp.lua`、`install.sh` | `find` 未找到运行时（`build`） |
| `build-linux-aarch64` | Linux aarch64（交叉） | `mcpp-X.Y.Z-linux-aarch64.tar.gz` | `find` 未找到运行时（`build`） |
| `build-macos` | macOS ARM64 | `mcpp-X.Y.Z-macosx-arm64.tar.gz` | `find` 未找到运行时（`build`） |
| `build-windows` | Windows x86_64 | `mcpp-X.Y.Z-windows-x86_64.zip` | `find` 未找到运行时（`build`） |
| `create-release` | — | GitHub release、覆盖全部归档的 `SHA256SUMS` | 四个构建或 `promote`（及运行时的 canaries） |
| `release-manifest` | — | `mcpp-release.json` | `create-release` |
| `publish-ecosystem` | — | 镜像到 xlings-res 双端 + 开索引 bump PR | `release-manifest` |

canaries 默认不运行（tag push 与未勾选的手动发布）：xlings 与 mcppls 的构建约 40 分钟，
由各项目在发布后以自己的 CI 固定新版本验证。需要在创建 release 前验证时，手动发布：

```bash
gh workflow run release.yml --repo mcpp-community/mcpp -f canaries=true
```

`build-linux-aarch64` 是两段式的（bootstrap 先构出本 release 的 x86_64 mcpp，再用它交叉构建
aarch64），因为 bootstrap 装的是**上一个已发布版本**，可能不认新特性。

```bash
# 监控 release workflow
gh run list --workflow release.yml --limit 1

# 查看详细步骤状态
gh run view <run-id>

# 如果失败，下载日志分析
gh api repos/mcpp-community/mcpp/actions/runs/<run-id>/logs \
  -H "Accept: application/vnd.github+json" > /tmp/release-logs.zip
unzip -p /tmp/release-logs.zip "build (linux _ x86_64)/8_Smoke-test the bundled tarball.txt"
```

### 5. 验证 Release 产物

```bash
gh release view "v$NEW_VERSION"
```

确认以下产物全部存在：
- `mcpp-X.Y.Z-linux-x86_64.tar.gz` + `.sha256`
- `mcpp-X.Y.Z-linux-aarch64.tar.gz` + `.sha256`
- `mcpp-X.Y.Z-macosx-arm64.tar.gz` + `.sha256`
- `mcpp-X.Y.Z-windows-x86_64.zip` + `.sha256`
- 上述四个的**无版本号别名**（`mcpp-linux-x86_64.tar.gz` 等）+ `.sha256`
- `mcpp-X.Y.Z.tar.gz`（源码包）
- `mcpp.lua`（xpkg 描述）
- `install.sh`
- `SHA256SUMS`

同时比较 Linux 资产与最近一次成功 release 的体积。若出现明显回升，先确认
strip 和打包步骤的断言仍然执行，再继续发布。

## Release CI 详解

### Smoke Test 检查项

每个平台的 smoke test 验证：

1. 二进制可执行 (`test -x`)
2. Linux: 静态链接 (`file ... | grep 'statically linked'`)
3. `mcpp --version` 输出包含版本号
4. `mcpp --help` 正常输出
5. Linux: `mcpp self env` 中 MCPP_HOME 正确解析
6. xlings 二进制已捆绑

### 载荷瘦身

每个 linux 平台在**打包后、打 tar 前**调用 `.github/tools/slim_linux_payload.sh`，
strip `bin/mcpp` 与 `registry/bin/xlings` 并**断言结果**（`file` 不得再含
`not stripped`）。

为什么必须断言：单独执行一次 `strip` 不足以证明最终 tarball 已变小，后续的
`mcpp pack` 可能重建并覆盖二进制。检查最终 payload 的 `file` 输出和资产体积，而非
依赖固定的 MB 数或历史发布大小。

macOS / Windows **故意不做**：strip Mach-O 会让 ad-hoc 签名失效；按各平台的
release 规则验证最终资产，不要套用 Linux 的 strip 判断。

### publish-ecosystem：镜像 + 索引（发布的后半程）

`release-manifest` 封存之后自动执行，做两件事：

1. **镜像到 `xlings-res/mcpp` 双端**（GitHub + GitCode），由
   `.github/tools/mirror_res.sh` 完成 —— 单 leg 内资产**并发上传**
   （`MIRROR_MAX_PARALLEL`，默认 8），预算是**整条 leg 的 deadline**
   （`MIRROR_LEG_DEADLINE_GH` 600s / `_GITCODE` 2400s），不是 per-asset cap。GitCode 一支是一份 gitany 计划
   （确保 release、上传、读回比对 sha256），不是逐个探测。
2. **向 `openxlings/xim-pkgindex` 开 bump PR**（带每平台 sha256）。

**为什么不是 per-asset cap**：实测（探针 PR #301）GitHub US runner 上传到
`file.gitcode.com`（单 IP 华为云北京）只有 **0.012 MB/s** —— 而同一台 runner
从同一个 IP **下载**有 3.87 MB/s、传 GitHub 有 16 MB/s、大陆本机传它有
1.84 MB/s。被限的是**国际入境方向**，且速率有 ~4.6× 抖动，所以任何固定
per-asset 值都不可能既安全又有用。限速是 **per-connection** 的（1/4/8 并发
= 76/80/93s 墙钟），所以并发能叠加；但预签名是 OBS **单次 PUT** 签名，无
multipart/无断点续传，**单文件拆不开** —— 这正是必须先把载荷 strip 小的原因。

**GitCode 一支用 gitany，不再用 `gtc`**（2026.12.7.2 起）。`gtc` 的退出码两个方向都会撒谎：PUT 头里的
`x-obs-callback` 让 OBS 存完对象再回调 GitCode API，回调失败就返回 `code:400 ... EOF`，而对象其实已落盘；
也有失败而报成功。旧脚本因此只能靠回探下载 URL 判定。gitany 的 `mirror --plan` 在一个命令里确保 release、
上传并读回比对摘要，结果用词（`uploaded`、`unchanged`、`replaced`、`verified`、`failed`）与退出码
（2 用法，3 认证，4 额度，5 远端或超时，6 摘要不符，7 不存在，8 冲突）由它声明。脚本据此：

- 开始前以 `gitany auth test <账户>` 检查账户（令牌过期在这里就停，不在上传之后）；
- 最多运行计划三次，轮间隔 `MIRROR_RETRY_PAUSE`（60 s）：gitany 记载 GitCode 在同一次运行的五到九次上传后可能以 401 拒绝，
  稍后再运行即恢复，完成的步骤是 `unchanged`；退出 2（计划不合法）与 8（同名而字节不同）不重试，也不覆盖；
- 以匿名 `--verify` 读回同一份计划作为 GitCode 一侧的完整性闸门，比对的是公开下载的字节摘要，不是 HTTP 状态。

CI 的 `publish-ecosystem` 在带 `gitcode` 启动时先用钉住的 xlings 安装 `GITANY_VERSION` 指定的 gitany
（`xlings install xim:gitany@<版本> -y -g -u`），账户经 `GITANY_TOKEN_GITCODE`（仓库秘密 `GITCODE_TOKEN`）传入，
只对这一步可见。

### 本地 GitCode 补齐（2026-11-05 用户指定流程）

每个发布资源在 GitHub 产出后立即以本地已配置的 gitany 账户补齐 `xlings-res/mcpp` 的同版本 GitCode release，
不等待 CI mirror。资源集合取自 GitHub release 的实际资产清单；资源镜像 tag 不带 `v`。同一个脚本：

```bash
MIRROR_GITCODE_ACCOUNT=xlings-res MIRROR_HOSTS=gitcode bash .github/tools/mirror_res.sh mcpp <YYYY.M.D.N>
```

它下载 GitHub release 的资产、计算 sha256、生成计划、上传、再匿名读回；已存在且摘要相同的资产为 `unchanged`，
同名而字节不同时退出 8、不删除不覆盖，先查明原因。需要单个文件或其他仓库时直接用 gitany：
`gitany --account <账户> asset upload <file> --tag <版本> -R gitcode.com/<org>/<repo>`，
再以 `gitany --anonymous mirror --plan <计划> --verify` 读回。

本地补齐与 CI 构建、mirror 并行进行。索引发布仍要求四个平台构建成功、完整发布清单通过以及所有被索引资源实际可下载；
这些条件满足后可继续索引收尾。

### 发布后的收尾（必须做完，否则用户装不到）

```bash
# 1) 索引 PR：CI 绿后合入，合入即自动发布索引 artifact
gh pr merge <n> --repo openxlings/xim-pkgindex --squash --admin

# 2) 真实验证（注意：不带 @版本 不会升级已装的旧版）
xlings update && xlings install mcpp@$NEW_VERSION -y

# 3) bootstrap pin 收尾 —— 仅 .xlings.json；新版此时已发布、已镜像、已进索引
sed -i "s/\"mcpp\": \"[^\"]*\"/\"mcpp\": \"$NEW_VERSION\"/" .xlings.json
# 不编辑 ci-fresh-install.yml 的 MCPP_PIN：它由 gate 运行时推导。
bash .github/tools/check_version_pins.sh   # 复核 pin 关系
git commit -am "ci: workspace mcpp bootstrap pin -> $NEW_VERSION (released, mirrored, indexed)"
```

**顺序不能反**：pin 一旦领先于"索引里真实存在的版本"，每个 CI job 的 bootstrap 都会
`package 'mcpp@X.Y.Z' not found`。这就是 bump PR 里不许碰这两处的原因。

**索引 PR 不要手写**：`publish-ecosystem` 已经开好了 bot PR —— 分支
`bump/mcpp-<ver>`，提交者 `xlings-ci <ci@xlings.dev>`，diff 恒为 **+22/-3**。
承重的是那三行删除：生成器对每个平台表**替换** `["latest"]` 那一行，而不是新增一行。
收尾时只要合入它。

2026-09-05 手写了一个平行的索引 PR（`xim-pkgindex#764`，分支 `feat/mcpp-<ver>`，
+22/**-0**），两个缺陷一起产生：

- 追加而非替换，于是每个平台表里有两个 `["latest"]` 键。Lua 表构造器以最后一次赋值
  为准，`latest` 静默解析回上一个发布。精确版本条目仍在且正确，**所以 mcpp 自己的
  CI（精确 pin）完全看不见**；只有不带版本的 `xlings install mcpp` 会拿到旧二进制。
- 它先落地，bot 那份正确的 PR 变成冲突。解冲突时取 **bot 分支**那一侧的
  `pkgs/m/mcpp.lua` —— 它与手写后的 main 只差那几行陈旧的 `["latest"]`。

**索引传播有滞后**：索引 artifact 发布后，`xim-index-pointers.json` 在 raw 主机上可能还要几分钟才更新。
紧接着跑的 CI 可能仍拿到旧索引并报 `package 'mcpp@X.Y.Z' not found` —— 这不是 release 坏了，
是还没追上。`ci-fresh-install` 与 `ci-bootstrap` 的 `latest` 因此不等待：它们问
`.github/tools/index_serves.py`，未服务时本次运行以通知结束（落后），下一次每小时运行再问；
超过 6 小时仍未服务才失败（超期）。

两个判据（都不是"文件里有这个版本字符串"）：

```bash
# 1) 客户端读的通道已服务该版本：指针指名的 artifact 的 sha256 相符，
#    且三个平台表都有该版本、`latest` 都指向它；退出 0 即已服务
python3 .github/tools/index_serves.py <版本> --latest

# 2) 推 pin 之前，指针已经跟上索引 main 的短 SHA
curl -fsSL https://raw.githubusercontent.com/xlings-res/xim-index/main/xim-index-pointers.json \
  | python3 -c 'import json,sys; n=json.load(sys.stdin)["indexes"]["xim"]; print(n["index_version"], n["source_commit"])'
```

发布后的验证结果记在 release tag 所指提交的提交状态 `ci-fresh-install` 上（成功或失败）；有记录之后每小时运行不再重复。
需要重跑：`gh workflow run ci-fresh-install.yml`（无条件运行矩阵）。

滞后的量级实测过：2026-09-05 那次，指针资产 17:20:32 就替换完了，CI 17:21:23 才去解析
（晚 51 秒），拿到的仍是上一份 artifact。所以"索引 PR 合入了"不足以放行 pin，要看指针。

### 下游分发渠道（都是自动的，只需核验）

两条渠道都挂在 `release` workflow 的 `workflow_run: completed` 上，不需要人工推：

| 渠道 | workflow | 核验 |
|------|----------|------|
| AUR (`mcpp-bin` / `mcpp-m`) | `.github/workflows/aur-publish.yml` | `gh run list --workflow aur-publish.yml --limit 1` |
| Homebrew tap (`mcpp-m`) | `.github/workflows/homebrew-publish.yml` → ping [`mcpp-community/homebrew-mcpp`](https://github.com/mcpp-community/homebrew-mcpp) | `gh api repos/mcpp-community/homebrew-mcpp/contents/Formula/mcpp-m.rb --jq .content \| base64 -d \| grep '^  version'` |

Homebrew 那条**不写公式**，只发一个 `repository_dispatch`；公式重写由 tap 仓库自己的
`bump-formula.yml` 完成（它读 release 的 `.sha256` 边车）。这条 ping 依赖仓库 secret
`HOMEBREW_TAP_TOKEN`；**没配也不会让发布失败** —— tap 有每日 schedule 兜底，24h 内自己跟上。
想立刻跟上就手动触发一次：

```bash
gh workflow run bump-formula.yml -R mcpp-community/homebrew-mcpp
```

### 常见失败原因

| 症状 | 原因 | 修复 |
|------|------|------|
| `mcpp X.Y.Z-1` 但 tag 是 `vX.Y.Z` | `modules/versioning/src/version.cppm` 版本未更新 | 在 PR 中同步版本号；已发布版本使用新 tag |
| bump PR 里**所有** CI job 都红在 bootstrap，报 `package 'mcpp@X.Y.Z' not found` | 把 `.xlings.json` bootstrap pin 一起 bump 了，CI 去装一个还没发布的版本 | 把 `.xlings.json` 回退到上一个已发布版本；不要修改运行时推导的 `MCPP_PIN` |
| main 上**所有** workflow 都红在 bootstrap，报 `package 'mcpp@X.Y.Z' not found`，而该版本确实已发布并已合入索引 | pin 推得比索引指针稳定早；客户端读 CDN artifact 不读 git 树 | 等 `xim-index-pointers.json` 中 `xim` 的 `index_version` 等于索引 main 短 SHA 后重跑；不要改 pin |
| `xlings install mcpp`（不带 `@版本`）装到**上一个**版本，而索引文件里明明有新版本 | 同一平台表里两个 `["latest"]` 键（手写索引 PR 追加而非替换），Lua 后写的赢 | 删掉陈旧的那行，使每个平台表只剩一个 `["latest"]`。**精确 pin 仍可用，所以 mcpp 自己的 CI 不会报这个** |
| 自查 `--version` 显示旧版本，但源码已改 | `target/<triple>/<指纹>/` 的指纹随版本变，`ls \| head -1` 取到了上一次构建的目录 | 用 `ls -dt … \| head -1` 取最新构建 |
| Smoke test 输出旧版本 | CI 缓存了旧的 sandbox/target | 删除 GitHub Actions cache 后重跑 |
| e2e `01_help_and_version.sh` 挂 | 只改了 `mcpp.toml` 没改 `modules/versioning/src/version.cppm`（它把两者交叉比对） | 同步两处正在构建的版本；注意这个 e2e 只在部分分片里跑，可能表现为"只有某个平台红" |
| xlings bootstrap 失败 | xlings 版本不兼容 | 改 `src/provider/xlings/xlings.cppm::kXlingsVersion`（唯一真源），再核对引用它的 workflow 与脚本；当前 pin-check 脚本修复前不能依赖它完成扫描 |
| macOS/Windows 构建失败 | 需要等 Linux job 先完成 | 检查 Linux job 是否成功 |
| `slim: FAIL: ... still not stripped` | strip 工具没生效／被 pack 覆盖 | 别绕过断言——它就是为了拦住 34.8MB 的 tarball 再次发出去 |
| mirror leg 报 `missing/unverified`（GitHub 一支） | 资产没传上去或还没传播 | 先 GET 核验（**必须 GET，`curl -I` 会骗你**）；确认缺件后再 `gh run rerun --failed`（脚本幂等，已验证的资产会跳过） |
| GitCode 一支报 `does not serve every asset with the uploaded digest` | 资产没传完，或同名资产字节不同（退出 8） | 读上面 gitany 的逐资产结果行；缺件则本地再运行脚本（完成的资产是 `unchanged`）；退出 8 先查明为什么，不删除不覆盖 |

### 缓存管理

Release CI 使用多层缓存加速。如果怀疑缓存问题：

```bash
# 列出缓存
gh cache list | grep release

# 删除特定缓存
gh cache delete <cache-id>

# 重跑 release（不改 tag）
gh workflow run release.yml --ref "v$NEW_VERSION"
```

## 紧急修复发版

已发布版本的修复仍走 PR 和新补丁版本，不直接推 main，不移动已有 tag，不删除
已发布资源后用不同字节替换。紧急程度不改变源码与公开安装包的对应关系。

1. 从最新 main 建修复分支，将修正、第一组的两处版本号与新 CHANGELOG 条目提交
   到 PR。bootstrap 继续使用已发布版本。
2. 完成实际 required checks 和独立生态审查后合入。只为已验证的新版本创建新 tag，
   并确认它指向审查后的提交。
3. 完成原有四平台 release 检查、双端资源校验、索引发布和普通客户端安装验证。
   GitCode 资源按本地及时补齐流程处理。
4. 新版发布、镜像与索引均可实际下载后，再通过 PR 前移 bootstrap pin。

若原版本只是构建或上传尚未完成，可以在原 tag 源码不变的前提下恢复失败步骤。
同名资源仅在字节相同并完成下载校验时视为已存在；不同内容须先查明原因，不能
以删除重传或重指 tag 绕过冲突。

## 文件清单

| 文件 | 版本相关内容 |
|------|-------------|
| `mcpp.toml` | `version = "X.Y.Z"` — 项目版本，release.yml 由它推导 tag |
| `modules/versioning/src/version.cppm` | `MCPP_VERSION = "X.Y.Z"` — 编译期版本常量 |
| `.xlings.json` | `workspace.mcpp` — CI bootstrap 装哪个 mcpp（发布**后**才 bump） |
| `.github/workflows/ci-fresh-install.yml` | `MCPP_PIN` — 由 `gate` 从最新 release 推导，**从不手工 bump** |
| `.github/tools/index_serves.py` | 索引是否服务某版本的唯一判定（指针、artifact 摘要、三个平台表） |
| `src/provider/xlings/xlings.cppm` | `kXlingsVersion` — xlings pin 的**唯一真源** |
| `.github/tools/check_version_pins.sh` | 版本/pin 校验 guard（**用 `bash` 跑，不能用 `sh`**） |
| `.github/tools/slim_linux_payload.sh` | linux 载荷 strip + 断言 |
| `.github/tools/mirror_res.sh` | 双端镜像（GitHub 一支并发上传 + leg deadline；GitCode 一支是 gitany 计划 + 匿名读回的完整性 gate） |
| `.github/workflows/release.yml` | Release workflow 定义（四平台 + publish-ecosystem） |
| `install.sh` | 安装脚本（随 release 发布） |
| `CHANGELOG.md` | Release notes 来源（按 `## [X.Y.Z]` 提取）；条目、commit 与 release notes 一律用英文（2026.9.28.3 起） |

> **注意版本 bump 的两个阶段**：`mcpp.toml` + `modules/versioning/src/version.cppm` 在发版**前**改
> （它们定义要发什么）；`.xlings.json` 只在发版成功、镜像并进索引后才可更新
> （它指定 bootstrap 使用的已发布版本）。`MCPP_PIN` 是被测版本的运行时推导值，
> 不属于任何手工 bump 阶段。这些关系由 `bash .github/tools/check_version_pins.sh` 校验。
