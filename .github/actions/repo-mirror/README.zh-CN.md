# repo-mirror

[English](README.md) · **简体中文**

一个仓库与它的镜像，用于 GitHub Actions。镜像始终持有主仓库的提交，并且可以承担一部分 CI：一组任务分到两个仓库，同时运行，
由主仓库给出结论。

GitHub 按组织计算并发任务数（免费组织为 20，其中 macOS 5 个），因此另一个组织中的镜像使同时运行的任务加倍。

```
拉取请求 ─► 主仓库 ── plan ──► 把提交推送到镜像
               │                    │
               │ 自己的线           │ 自己的线（同一个工作流文件）
               ▼                    ▼
            verdict ◄── follow ◄── 公开的结果与产物
推送 main ─► sync ─► 镜像的 main
```

| Action | 作用 |
|---|---|
| [`sync`](sync/action.yml) | 把检出的提交推送到镜像的分支 |
| [`plan`](plan/action.yml) | 决定一次运行的线，并把镜像的部分交给它 |
| [`follow`](follow/action.yml) | 把镜像的每条线写为提交状态，取回它的产物；镜像失败时失败 |
| [`times`](times/action.yml) | 把一次运行的耗时写入 summary：两个仓库各自的与合计的 |
| [`check`](check/action.yml) | 核对配置与工作流一致 |

只用 `sync` 就是一个普通的镜像；其余的增加分工。

## 配置步骤

1. 建立镜像，一个公开仓库。它所在的组织须允许部署密钥（*Settings → Member privileges → Deploy keys*，新组织默认不允许）。
2. 生成密钥对：`ssh-keygen -t ed25519 -N '' -f mirror`。公钥是镜像的部署密钥，**可写**；私钥是主仓库的 secret。
3. 写配置 `.github/ci.toml`：

```toml
[repositories]
main   = "acme/engine"
mirror = "acme-ci/engine-ci"
```

4. 镜像 main：

```yaml
on:
  push:
    branches: [main]

jobs:
  mirror:
    if: github.repository == 'acme/engine'
    runs-on: ubuntu-24.04
    steps:
      - uses: actions/checkout@v4
        with: { fetch-depth: 0, persist-credentials: false }
      - uses: mcpp-community/mcpp/.github/actions/repo-mirror/sync@<提交>
        with: { key: '${{ secrets.MIRROR_KEY }}' }
```

这个 action 会得到密钥，所以以提交引用它：标签可以被移动。

## 划分 CI

**线**是工作流中的一个任务。**集合**是一次运行要做的事，名字由使用者决定。配置写明每条线属于哪些集合、归哪个仓库：

```toml
[split]
shared   = "full"      # 两个仓库各运行一部分的集合
separate = ["main"]    # 每个仓库各自运行自己的线的集合，由自己的推送启动
workflow = "ci.yml"
branches = "full/"     # 共同集合在镜像中的分支
verdict  = "verdict"   # 需要全部线的任务
pull_request = false   # 在镜像中为每个这样的分支打开一个拉取请求

[lanes.build-linux]
in   = "both"          # 哪边的线需要它，就在哪边运行
sets = ["main"]

[lanes.linux]
in    = "main"
sets  = ["pr", "full"]
needs = ["build-linux"]

[lanes.macos]
in    = "mirror"
sets  = ["pr", "full"]
macos = 3              # 它的 macOS 任务数，由 check 累计
```

不是共同集合时，以及镜像不能使用时，主仓库运行全部线。镜像节省时间，但不是必需的。

工作流的写法见[英文版](README.md#splitting-the-ci)的完整示例：`lanes` 任务使用 `plan`，每条线以
`contains(fromJSON(needs.lanes.outputs.lanes || '[]'), '<线>')` 启动，`mirror-result` 任务使用 `follow`，`verdict` 需要全部任务，并以 `times` 写出耗时。

镜像的每条线在拉取请求上是一个随运行变化的状态：

```
engine-ci / macos      2 passed, 1 to end
engine-ci / windows    failure: tests (x64)        → 镜像中的那个任务
```

失败之后，先在镜像中重跑失败的任务，再重跑 `mirror-result`。

主仓库的拉取请求关闭之后，下一次 `sync` 删除它在镜像中的分支；运行、日志与产物保留。

### 没有得到机器的任务

任务在 15 分钟内没有得到托管机器时，GitHub 取消它；这多发生在 macOS 任务上，与代码无关。`follow` 等待八分钟之后才认为这样的运行已经结束，
因此镜像重新启动这些任务时，它跟随到结果为止。mcpp 中由 [`ci-again.yml`](../../workflows/ci-again.yml) 在两个仓库里重新启动它们；
GitHub 从缺省分支读取这个文件。

### 镜像中的拉取请求

`pull_request = true` 时，镜像为得到的每个分支打开一个草稿拉取请求：主仓库的一个拉取请求在镜像中的全部运行集中在一页，两边互相链接，
每个任务都在它的检查中。它不会被合入，分支删除时随之关闭。

- 由镜像自己的运行以自己的 token 打开：密钥只能推送。使用 `plan` 的任务需要 `pull-requests: write`，镜像的组织与仓库须允许
  （*Settings → Actions → General → Allow GitHub Actions to create and approve pull requests*）。
- 镜像的 main 须与项目有共同的历史，因此第一个拉取请求出现在第一次 `sync` 之后。
- 之后对该分支的推送同时是这个拉取请求的事件。工作流最先启动的任务须写明条件，以免启动两次：

```yaml
    if: github.event_name != 'pull_request' || github.repository == 'acme/engine'
```

  `check` 指出缺少它的任务。不能打开拉取请求时，运行继续，并以警告说明原因。

工作流可以把自己的值放在同一个配置文件中；`plan` 以输出 `config` 给出整个文件，供 `fromJSON` 读取。

## `check` 核对的内容

- 每条线都是工作流中以自己的名字启动的任务，每个这样的任务都是一条线，verdict 需要全部线。
- 每条线有归属，它需要的线都存在。
- CI 调用的工作流不读取 `github.event_name`。镜像中的运行总是推送，以事件为条件在那里含义不同；任务做什么由输入传入。
- 其他自行启动的工作流都写明它所属的仓库。镜像含有全部工作流文件，发布的也在内。

## 依赖与边界

- **密钥**只能写镜像，只有 `sync` 与 `plan` 得到它。来自 fork 的拉取请求没有 secret，它的线全部在主仓库运行。镜像不需要 secret，
  也不持有主仓库的凭据，因此结果由主仓库读取。
- **主仓库的 token** 能读取镜像的运行、任务与产物，因为它们是公开的。
- **两个仓库。** 一个主仓库，一个镜像；分工写在配置中，不按负载决定。
- 需要 Python 3.11、PyYAML、`git` 与 `gh`，`ubuntu-24.04` 都具备。
- GitHub 的条款要求 Actions 用于它所在的仓库。镜像持有项目自己的代码与测试；这对你的项目是否足够，请与 GitHub 确认。

`python3 tests/test_repo_mirror.py` 运行它的测试。
