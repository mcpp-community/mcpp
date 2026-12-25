# 92 —— 发布 mcpp

**读者：** 正在切一次 mcpp 自身发布的维护者。

**本章回答的那一个问题：** 从一个提交到用户可安装的发布版本要走哪些步骤，
以及每一步怎样被核验。

**不在这里：** 把一个包发布到索引，那是
[11 —— 发布一个库](11-publishing-a-library.md)；以及版本之间什么可以变，
那是 [51](51-supported-versions.md)。

**mcpp 自身**的发布如何到达用户手上。本章面向维护者；打包**普通工程**见
[10 —— 发布打包](10-pack-and-release.md)。

在此之前，这套流程只活在 commit message 与 workflow 注释里，其中一条
commit message 里的诊断是错的，已在 §5 更正。

## 1. 三处持久化版本号，加一个运行时推导的 CI 值

| 位置 | 组 | 何时变 |
|---|---|---|
| `mcpp.toml` `[package].version` | **正在构建的** | 开始做新版本时 |
| `modules/versioning/src/version.cppm` `MCPP_VERSION` | **正在构建的** | 与上一行同一个 commit（编译进二进制的副本） |
| `.xlings.json` `[workspace].mcpp` | **自举起点** | 单独地，在某个版本**已可安装之后** |
| `ci-fresh-install.yml` `MCPP_PIN` | **被测版本** | **不变——运行时推导**（§5） |

`.github/tools/check_version_pins.sh` 机器校验剩下的关系：两处"正在构建的"
必须相等，自举 pin 永远不得**新于**正在构建的版本。

```bash
bash .github/tools/check_version_pins.sh
```

必须用 **bash** 跑，不能用 `sh`。脚本用了进程替换（`done < <(...)`），
POSIX `sh`/dash 解析不了——`sh check_version_pins.sh` 会在第 95 行附近报
`Syntax error: redirection unexpected`。那是**调用它的 shell** 的问题，
不是脚本的缺陷：它的 shebang 是 `#!/usr/bin/env bash`，CI 也是用 `bash` 调的。

两组刻意允许不同。把它们一起 bump 正是 pin 校验器早期版本要求过的做法，
结果是所有 CI 都去装一个还不存在的版本。

## 2. 发布管线

`release.yml`（推 tag，或 `workflow_dispatch` 不带输入时从 `mcpp.toml`
推导 tag）会做完这些：

```
find：tag 的提交与树，以及验证了这棵树的 ci.yml 运行
  → 提升那次运行的 release-openkal artifact（核对校验和与版本）
    或者，带 `unverified` 或其资产已不保留时，运行 release-build：一台 Linux 机器上打包，六个宿主上验证候选
    或者，没有这样的运行时，拒绝
  [手动发布且带 `canaries` 时，canaries 与之并行]
  → create-release：GitHub Release v<version>，含 bundle、它的别名、okb 与 .sha256 边车文件
  → 重新计算每个载荷的哈希并发布不可变 mcpp-release.json
  → 镜像到 xlings-res/mcpp 的 GitHub 端
  → 以封存的 manifest 向 openxlings/xim-pkgindex 开索引 PR
  → [手动发布且带 `gitcode` 时，镜像到 xlings-res/mcpp 的 GitCode 端]
  → workflow_run 钩子触发 ci-fresh-install（其 gate 在索引服务该版本后才运行矩阵）
```

发布只在带 `gitcode` 启动时镜像 GitCode（`gh workflow run release.yml -f gitcode=true`；2026.11.14.1+）。
GitHub runner 向 GitCode 的上传约 0.012 MB/s：v2026.11.13.1 在其上用了 713 s，每个归档 604 s，而 GitHub
端八个资源共 64 s（那次发布的平台归档）。不带 `gitcode` 时由负责人在线路可用的主机上以同一脚本镜像 GitCode，之后再合入索引
PR（§3）：

```bash
MIRROR_GITCODE_ACCOUNT=<账户> MIRROR_HOSTS=gitcode bash .github/tools/mirror_res.sh mcpp <version>   # PATH 上需有 gitany
```

GitCode 一支是一份 [gitany](https://github.com/Sunrisepeak/gitany) 计划（2026.12.7.2+；此前用 `gtc`）：确保 release 存在、
上传每个资产、读回并比对其 sha256。发布工作流以本仓库钉住的 xlings 安装 `GITANY_VERSION` 所指的 gitany
（2026.12.6.3），并以 `GITANY_TOKEN_GITCODE`（秘密 `GITCODE_TOKEN`）给它账户；本地运行则以 `MIRROR_GITCODE_ACCOUNT`
指名 gitany 中已配置的账户（`gitany auth list`）。脚本在上传之前以 `gitany auth test` 检查账户，最多运行计划三次
（已完成的资产第二次为 `unchanged`；同名而字节不同是冲突，退出 8，不覆盖任何东西），最后以匿名 `--verify` 读回计划：
每个资产从其公开 URL 下载，sha256 与上传字节的摘要比对。该闸门是这次读回，不是 HTTP 状态。运行可重复，
`MIRROR_HOSTS=gtc` 被拒绝并提示新值。

**两种形态（2026.12.20.1+）。** 一次发布是 mcpp 的 ok 镜像的两种容器（设计 2026-12-18 §5.6）：

| 资产 | 内容 | 安装者 |
| --- | --- | --- |
| `mcpp-<version>-openkal-bundle.tar.gz` | x86_64 与 aarch64 的镜像（`lib/<arch>/mcpp.oke`）、每个宿主的运行器（`libexec/okrun/<os>-<arch>/okrun`：两种架构上的 Linux 与 macOS，x86_64 上的 Windows）与启动器 `bin/mcpp`（POSIX）、`bin/mcpp.exe` | `install.sh`、Homebrew、AUR `mcpp-bin`、Nix、PyPI（按宿主裁出） |
| `mcpp-openkal-bundle.tar.gz` | 同一字节，`install.sh` 向最新发布索取时用的无版本名字 | `install.sh` |
| `mcpp-<version>.okb` | 镜像作为一个 ok 包 | xlings（`xim:mcpp`） |

每个都有 `.sha256` 边车文件。此前的发布每个平台一个归档（`mcpp-<version>-<platform>-<arch>.tar.gz|.zip`）。

**提升或构建（2026.11.21.1+）。** 两种形态由 `release-build.yml` 做出，`ci.yml` 的完整集合也运行它。它的
`pack` 作业取用 `build.yml` 构建的这棵树的引擎，在一台 Linux 机器上以它打出 bundle
（`--target x86_64-openkal --target aarch64-openkal --mode self-contained --systems linux,macos,windows`）与 okb，
核对 bundle 的文件、镜像不含构建机器的路径，并把全部资产留作 artifact `release-openkal`。它的 `candidate`
作业在 Linux x86_64 与 aarch64、macOS arm64 与 x86_64、Windows x86_64 上安装 bundle
（`.github/tools/candidate_smoke.sh`）：在有上一个发布服务该宿主时先装上一个发布，启动器回答版本，展开的树就是
home，一个新工程构建并运行，该宿主的运行器运行 okb。通过的完整集合留下 artifact `verified-<tree>`。`find`
读取 tag 的树：有运行验证过它、且那次运行仍保留 `release-openkal`（七天）时，`promote` 取用它，核对每个
`.sha256` 边车文件，release 发出的就是那次运行测试过的东西。运行的摘要写明是哪一种。

**没有完整集合验证过的树被拒绝（2026.12.22.2+）。** 普通拉取请求只运行受影响的测试，main 的推送不运行测试，因此没有其他运行检验过
发布的形态与各渠道。消息写出两种做法：在那个提交上运行完整集合（`gh workflow run ci.yml --ref <ref>`），或以
`-f unverified=true` 启动发布，此时在这里构建，并且只由候选检验。

**完整集合在两个仓库中同时运行（2026.12.22.2+）。** 改动版本的拉取请求运行它，带标签 `ci:full` 的拉取请求与手动启动的运行也是。
`ci.yml` 把提交推送到 `speak-agent/mcpp-mirror`，同一文件在那里的运行承担 [`.github/ci.toml`](../../.github/ci.toml) 分给它的线；
`mirror-result` 把那里的每条线写为拉取请求上的状态 `mcpp-mirror / <线>`，两部分都通过才标记这棵树。在镜像中失败的任务在那里重跑，然后在这里重跑 `mirror-result`。镜像不能使用时，
全部线在主仓库运行，并以警告写明原因。从那次运行到合入之间 main 不移动。

`create-release` 在打包与每个候选都通过后一次创建带全部资产的 release，因此不存在缺少某种形态或某个宿主的
release（2026.11.13.1+）。生态 canaries（xlings、mcppls；
`.github/release-canaries.toml`）只在手动发布且带 `canaries` 时用候选版本构建
（`gh workflow run release.yml -f canaries=true`），此时它们是创建 release 的前提；v2026.11.12.1 的
109 分钟中它们占 48 分钟，各项目在发布后以自己的 CI 验证该版本。

### 2.1 不可变 release manifest

`release-manifest` 等待 `create-release` 结束，然后下载最终的非 draft、非 prerelease GitHub Release，
重新计算每种形态的 SHA256，校验对应的 `.sha256` 边车文件，并发布 schema 2 的 `mcpp-release.json`
（2026.12.20.1+）：

```json
{
  "schema": 2,
  "version": "<version>",
  "tag": "v<version>",
  "commit": "<full-tag-commit>",
  "assets": [
    {
      "form": "bundle",
      "name": "mcpp-<version>-openkal-bundle.tar.gz",
      "sha256": "<recomputed-sha256>",
      "hosts": ["linux-aarch64", "linux-x86_64", "macos-aarch64", "macos-x86_64", "windows-x86_64"],
      "arches": ["aarch64", "x86_64"]
    },
    {
      "form": "okb",
      "name": "mcpp-<version>.okb",
      "sha256": "<recomputed-sha256>"
    }
  ]
}
```

数组先是 bundle、后是 okb，两者都是硬性要求。`hosts` 与 `arches` 从 bundle 本身读出：它带运行器的宿主与带镜像的
架构。无版本别名与源码包刻意不进入 desired-state 行。2026.12.18.1 及以前的发布带 schema 1，每个平台归档一行
（`platform`、`arch`、`name`、`sha256`）。

workflow 随后会再次下载公开 release、重新生成 manifest，并要求逐字节
一致。重跑 workflow 时，已有 manifest 只在字节完全相同时才会被接受；同一
tag 下绝不以不同内容覆盖。下游发布消费者（尤其 `tools/pypi/` 中的 `mcpp-bin` PyPI wheel 构建脚本、索引条目（`index_pr.py`）、包的通知
（`tools/release/notify_packages.py`）与 Nix flake）必须消费该 manifest，不能从会变化的工作区或部分 release
资产猜测发布是否完整。

两步**没有**自动化：

- **合并 xim-pkgindex 的索引 PR**——由维护者完成。在它落地之前，发布出来
  的版本可以下载，但无法通过 `xlings install` 安装。
- **bump `.xlings.json`**——见 §4。

索引 PR 由发布自身写出（`.github/tools/index_pr.py`，2026.11.14.1+；此前请求索引的更新器提出，
而更新器要等两端镜像都完成）：分支 `auto/bump-xim-mcpp`，提交者 `mcpp-release`，摘要取自封存的
`mcpp-release.json`，diff 恒为 +32/-3：每个平台表增加该版本的 okb 条目——`mcpp-<version>.okb` 的 GLOBAL 与 CN
两个地址，以及 bundle 在该系统上运行的每个架构一份摘要（Linux 与 macOS 两份，Windows 一份），即 xlings 的发布为
`xim:xlings` 写的形状；recipe 的 `install` 把 okb 存为 `mcpp.okb`，以 `format = "ok"` 登记，索引的客户端下限
（xlings 2026.12.18.1）读得了这种条目。正文以更新器的标记
（`<!-- xpkgindex-update: {"id":"xim:mcpp","candidate":"<version>"} -->`）开头，更新器据此不再自行提出，
并写明本次运行是否镜像了 GitCode。重复运行见到该标记即不再开 PR。承重的是那三行删除——脚本对每个
平台表是**替换** `["latest"]` 那一行，而不是新增一行。手写一个索引 PR
并不是等价的捷径；在发布生成的 PR 之外另开一个，代价有两份，2026-09-05 的
`xim-pkgindex#764` 两份都付了：

- 手写的 diff 把 `["latest"] = { ref = "<新版>" }` **追加**在原有那行上面
  而不是替换它，于是每个平台表里留下两个 `["latest"]` 键。Lua 的表构造器
  以最后一次赋值为准，`latest` 因此解析回上一个发布。精确版本条目存在且
  正确，所以每个按精确版本 pin 的消费者都是绿的——mcpp 自己的 CI 正是
  精确 pin，完全看不见这件事。只有不带版本的 `xlings install mcpp` 会
  拿到过期的二进制。
- 它先于生成的 PR 落地，使那个 PR 变成冲突。解法是取生成分支那一侧的
  `pkgs/m/mcpp.lua`；它与手写后的 `main` 只差那几行陈旧的 `["latest"]`。

因此，索引 PR 合入的判据是 `latest` **解析成什么**，而不是文件里别处出现
了版本字符串：

```bash
curl -fsSL https://raw.githubusercontent.com/openxlings/xim-pkgindex/main/pkgs/m/mcpp.lua \
  | grep -n '\["latest"\]'
```

恰好回来三行，每个平台表一行，且都指向刚发布的版本。出现第四行，或某一行
指向上一个发布，就是上述的重复键缺陷。

### 2.2 Arch Linux 的软件包

`aur-publish.yml` 以 [`mcpp-community/aur-publish`](https://github.com/mcpp-community/aur-publish) 使 AUR 上的
两个软件包跟到最新的发布：`mcpp-bin` 安装 bundle 中本机架构的文件；`mcpp-m` 以发布在 `.xlings.json` 中指明的
mcpp，按发布的步骤由源码归档 `mcpp-<version>.tar.gz` 构建这些文件。它在 `release` 之后、每六小时与手动时运行。
推送之前，软件包在两种架构上构建、安装并检查（`tools/aur/check.sh`）；`mcpp-m` 只有在镜像与运行器与发布的逐字节
相同时才推送。模板、开关与私钥见 [`tools/aur/README.md`](../../tools/aur/README.md)。

## 3. 验证一次发布

镜像脚本会自校验上传，但真正值得手工做的是那些**不信任边车文件**的检查：

```bash
V=<version>
# both hosts serve both forms, byte-exact
for a in openkal-bundle.tar.gz okb; do
  n="mcpp-$V-$a"; [ "$a" = okb ] && n="mcpp-$V.okb"
  for h in github.com gitcode.com; do
    curl -fsSL -o /dev/null -w "$h $n %{http_code} %{size_download}\n" \
      "https://$h/xlings-res/mcpp/releases/download/$V/$n"
  done
done
# the index's sha256 values match the okb (recompute; do not read the sidecar)
curl -fsSL -o /tmp/p.okb "https://github.com/xlings-res/mcpp/releases/download/$V/mcpp-$V.okb"
sha256sum /tmp/p.okb   # compare against pkgs/m/mcpp.lua in xim-pkgindex
```

要在本地针对 GitHub 公开资产重放 release gate：

```bash
V=<version>
TAG="v$V"
AUDIT=$(mktemp -d)
mkdir -p "$AUDIT/assets"
gh api "repos/mcpp-community/mcpp/releases/tags/$TAG" > "$AUDIT/release.json"
gh release download "$TAG" -R mcpp-community/mcpp --dir "$AUDIT/assets"
python3 tools/release/generate_manifest.py \
  --release-json "$AUDIT/release.json" \
  --assets-dir "$AUDIT/assets" \
  --version "$V" \
  --tag "$TAG" \
  --commit "$(git rev-list -n 1 "$TAG")" \
  --output "$AUDIT/expected.json"
cmp "$AUDIT/assets/mcpp-release.json" "$AUDIT/expected.json"
```

这个命令会重新计算载荷哈希，不会从已发布 manifest 里抄哈希，也不会盲信
边车文件。

然后在 **clean-room `XLINGS_HOME`** 里真装一次——绝不要用本机的
`~/.xlings`，它的缓存状态会把一个坏掉的索引掩盖过去：

```bash
export XLINGS_HOME=$(mktemp -d)
xlings update
xlings install mcpp@$V -y
"$XLINGS_HOME/subos/default/bin/mcpp" --version   # the shim starts the okb with the runner
```

**索引传播不是即时的。** `xim-pkgindex` 是以 CDN artifact 而非 git clone
的形式到达客户端的，所以刚合并的 bump 会有一段时间不可见（2026-07-30 实测
约 5 分钟，记录在案的上限约 40 分钟）。clean-room 里仍然报旧的 `latest`
不是失败，是**还没追上**。

索引是否服务某个版本由一个脚本回答，`.github/tools/index_serves.py <version> [--latest]`，读的是客户端读的通道：
`xlings-res/xim-index` 的指针文件 `xim-index-pointers.json` 指名索引 artifact（release `v<index_version>`）；脚本核对
artifact 的 sha256 与指针所记相同，并要求 `pkgs/m/mcpp.lua` 在每个平台表里都有该版本（带 `--latest` 时，每个表的
`latest` 也是它）。它输出一个 JSON 对象，退出 0（已服务）、1（落后：release 不足 6 小时）、3（超期）或 2（通道读不到，或
形状是脚本不认识的；格式变化是故障，不是延迟）。`ci-fresh-install` 与 `ci-bootstrap` 的 `latest` 作业都问它，都不等待。

`ci-fresh-install` 以几秒的 `gate` 作业开始。在发布工作流完成时，以及此后每小时的第 17 分钟，它解析最新 release；
若 release tag 所指的提交已有提交状态 `ci-fresh-install`（该版本已验证），则结束；否则询问脚本。已服务：运行安装矩阵，
其 `record` 作业写下提交状态，成功或失败。落后：本次运行以通知结束并保持绿色，下一次每小时运行再问。超期或无法判定：
运行失败并写明处置（合入 xim-pkgindex 的 PR；检查索引仓库的 release-train 是否已发布）。失败同样被记录，并使该 release 的自动运行
终止；手动运行（`gh workflow run ci-fresh-install.yml`）不问索引、直接运行矩阵，`-f mode=auto` 则与每小时运行同样判定。
每日 06:00 的运行是健康检查：对已验证的 release 再次运行矩阵；它同样先询问脚本，索引尚未服务的 release 既不测试也不
记录。

## 4. 自举 pin 的定义与更新条件

`.xlings.json` 的 `[workspace].mcpp` 是**自举的起点**——那个由
`xlings install` 装进 workspace、供 CI 从源码构建 mcpp 的已发布 mcpp。
它也是开发者构建所用的版本：在克隆的仓库里，`mcpp` shim 只运行这个版本，
未经 `xlings install` 安装时拒绝运行。它唯一的要求是：能构建**当前**这棵
源码树。

**它不必每次发布都跟着动。** 索引保留每一个已发布版本（撰写时 105 个
条目，一直回溯到 0.0.x 系列），旧 pin 可以无限期继续解析——这一点用
「在当前索引下安装一个隔了两个版本的旧版」实测验证过。

**树需要时它才动**：`mcpp.toml` 或源码用到了固定版本没有的东西——一个键、
一张表、一条工具链线。何时到了这一刻由 CI 判定：固定版本以 `--strict` 构建
这棵树，它不认识的键是错误。不加 `--strict` 时，固定版本对不认识的键只给
警告、丢弃该键、构建出与清单不同的结果，并以 0 退出（2026.9.24.1 遇到
2026.10.5.2 的 `[test] windows_code_page`）。每个改动代码的 PR 上有三组构建：

| 作业 | mcpp | 方式 |
| --- | --- | --- |
| `build.yml`（四个主机） | 固定版本 | `install_pinned_mcpp.sh` 全局安装，`mcpp build --strict` |
| `ci-bootstrap.yml` `developer`（Linux、macOS、Windows） | 固定版本 | 冷克隆：在仓库内 `xlings install`，经 shim 执行 `mcpp build --strict` |
| `ci-bootstrap.yml` `latest`（Linux） | 最新发布版 | 仅在固定版本落后于最新发布版时运行 |

需要更新固定版本的 PR 在这里失败，并在同一个 PR 中更新它。

**唯一的硬约束是方向**：pin 绝不能指向一个尚不可安装的版本。只在发布
已完成、已镜像、**且已合入 xim-pkgindex 之后**再 bump——否则所有 CI 会
以 `package 'mcpp@<unreleased>' not found` 失败。待其语法问题修复后，
`check_version_pins.sh` 能卡住较弱的「不得新于正在构建的版本」；索引那个
条件需要人工把关。

「已合入 xim-pkgindex」是必要条件而非充分条件：客户端读的是 CDN 上的
artifact，不是 git 树。2026-09-05 那次，pin 的 commit 比索引 PR 的合入
早到 `main` 19 秒，而它触发的 CI 作业在新指针资产被替换**之后** 51 秒才
去解析索引——拿到的仍然是上一份 artifact。九条 workflow 全部死在
bootstrap，没有一条编译过一行。可观测的条件是指针本身：

```bash
curl -fsSL https://raw.githubusercontent.com/xlings-res/xim-index/main/xim-index-pointers.json \
  | python3 -c 'import json,sys; n=json.load(sys.stdin)["indexes"]["xim"]; print(n["index_version"], n["source_commit"])'
```

推 pin 之前，`index_version` 必须等于 xim-pkgindex `main` 的短 SHA。没有
任何东西强制这一点，而在作业日志里，由此产生的失败与「版本名真的写错了」
无法区分。对发布本身，条件是 `python3 .github/tools/index_serves.py <version> --latest`（§3）。

## 5. `MCPP_PIN` 改为推导，以及由此产生的结果

`ci-fresh-install.yml` 过去带着 pin 的第二份手工副本。它们从来就不是
一回事：`MCPP_PIN` 是**被测版本**——永远是最新的已发布版本；而
`.xlings.json` 是**自举来源**。

现在它由 `gate` job 从 releases API 推导一次，所有安装 job 消费
同一个输出。有两条性质必须成立，而写死的字面量只买到了第一条：

1. **版本必须是显式的。** 裸 `xlings install mcpp` 解析的是「runner 自己
   那份索引副本里的最新」，于是副本落后的 runner 会**悄悄测一个旧二进制
   然后报绿**。写明版本能让落后的索引以 `version not found` 响亮失败。
   推导出来的字符串与字面量一样显式。
2. **门与作业必须名指同一个版本。** 2026-07-21 它们不是：索引守卫报
   「index tracks 0.0.102」，10 秒后 job 装的是 0.0.100，撞上 floor 为
   0.0.101 的索引（#265）。守卫本来就推导出了正确答案，然后把它扔掉了。
   让两者吃同一个值，使这种不一致在结构上不可能发生。

`check_version_pins.sh` 会在字面量 `MCPP_PIN:` 重新出现时报错。不要重新
引入字面量，否则索引守卫与实际安装版本又会发生漂移。

> **更正。** commit `3b1cb6b`（"bootstrap pin -> 2026.7.29.2"）写着
> *"the index no longer serves .1"* 并引用了
> `version '2026.7.29.1' not found`。**这个诊断是错的**：`2026.7.29.1`
> 在当前索引下能正常安装。真正的原因是**本地索引副本陈旧**——就是 §3
> 描述的那个传播滞后，只是从另一侧看到的。发布不会移除任何旧版本，任何
> 推理都不该建立在「会移除」这个前提上。

> **同一种误诊，再度发生（2026-08-06）。** `ci-aarch64-fresh-install`
> 失败并报出 `xlings: version '2026.8.5.3' not found for 'mcpp' —
> available: 2026.8.6.1`，修复该问题的 commit 再次声称索引丢掉了那个
> 版本。事实并非如此：`openxlings/xim-pkgindex` 与 `d2learn/xim-pkgindex`
> 都列出了 63 个 mcpp 版本，包含 `2026.8.5.3`。注意 `available:` 实际
> 枚举出的东西——只有一个版本，正是那次作业刚装上的那个——这是**已安装
> 版本**视图的形状，不是索引列表的形状。那一步解析的是 `.xlings.json`
> 的 **workspace** pin，而 workspace 作用域的解析正是已有记录在案的
> 作用域陷阱。
>
> 这次 bump 本身没有问题（§4 认可它，它也确实解除了该作业的阻塞）。
> 教训更窄，而且一再被重新学到一遍：**在下结论「索引丢了它」之前，先读
> 索引。** 对 `pkgs/m/mcpp.lua` 执行一次 `curl` 就能定案。

## 6. 检查清单

```
[ ] version bumped in mcpp.toml + fingerprint.cppm (one commit)
[ ] CHANGELOG 条目,用英文书写(它就是 release notes;commit 与 PR 同样用英文)
[ ] `bash .github/tools/check_version_pins.sh` passes (verifies `mcpp.toml` = `MCPP_VERSION`, and `.xlings.json` is not newer)
[ ] 发布的拉取请求通过一次完整集合，含其最后一个提交（留下 `verified-<tree>`）
[ ] 合入 main，其后没有改动；main 的运行构建、保存缓存，并把 main 推送到镜像
[ ] gh workflow run release.yml --ref main
[ ] release.yml green；摘要写 "Promoted"（否则是构建，并写明原因）
[ ] release.yml green (the bundle, its alias and the okb + immutable manifest + publish-ecosystem)
[ ] downloaded mcpp-release.json regenerates byte-identically from public assets
[ ] GitCode mirrored (release started with `gitcode`, or `MIRROR_HOSTS=gitcode mirror_res.sh` locally: it ends with the anonymous digest verification)
[ ] mirrors serve the bundle and the okb on BOTH hosts, sha256 recomputed
[ ] merge the xim-pkgindex index PR
[ ] index `latest` resolves to the new version in all three platform tables
[ ] the `xim` `index_version` of xim-index-pointers.json equals xim-pkgindex `main`
[ ] `python3 .github/tools/index_serves.py <version> --latest` exits 0
[ ] the commit of the release's tag carries the status `ci-fresh-install` (success), written by the hourly run
[ ] clean-room XLINGS_HOME: xlings install mcpp@<version> succeeds
[ ] (optional) bump .xlings.json — only now, never earlier
```
