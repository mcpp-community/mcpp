# repo-mirror

**English** · [简体中文](README.zh-CN.md)

A repository and its mirror, for GitHub Actions. The mirror always holds the main repository's
commits. It can also run a part of the CI: a large set of jobs is split over both repositories, runs
in both at once, and is judged in the main one.

GitHub counts concurrent jobs per organisation (a free one: 20, of which 5 on macOS), so a mirror in
another organisation doubles what runs at once.

```
pull request ─► main repository ── plan ──► pushes the commit to the mirror
                     │                              │
                     │ its lanes                    │ its lanes (the same workflow file)
                     ▼                              ▼
                  verdict ◄── follow ◄── public results and artifacts
push to main ─► sync ─► the mirror's main
```

| Action | It |
|---|---|
| [`sync`](sync/action.yml) | pushes the checked-out commit to the mirror's branch |
| [`plan`](plan/action.yml) | decides the lanes of a run, and hands the mirror its part |
| [`follow`](follow/action.yml) | shows the mirror's lanes as commit statuses, collects its artifacts, and fails when it failed |
| [`times`](times/action.yml) | writes what the run took, in each repository and in both, into the summary |
| [`check`](check/action.yml) | holds the configuration and the workflows together |

`sync` alone gives a plain mirror. The others add the split.

## Setting it up

1. Create the mirror, a public repository. Its organisation has to allow deploy keys
   (*Settings → Member privileges → Deploy keys*; new organisations do not).
2. Make a key pair, `ssh-keygen -t ed25519 -N '' -f mirror`. The public half is a deploy key of the
   mirror **with write access**; the private half is a secret of the main repository.
3. Write the configuration, `.github/ci.toml`:

```toml
[repositories]
main   = "acme/engine"
mirror = "acme-ci/engine-ci"
```

4. Mirror main:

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
      - uses: mcpp-community/mcpp/.github/actions/repo-mirror/sync@<commit>
        with: { key: '${{ secrets.MIRROR_KEY }}' }
```

The action is given a key, so name it by a commit: a tag can be moved.

## Splitting the CI

A **lane** is a job of the workflow. A **set** is what a run is to do; its name is yours. The
configuration states, for each lane, the sets it belongs to and the repository that owns it:

```toml
[split]
shared   = "full"      # the set both repositories run a part of
separate = ["main"]    # sets each repository runs its own lanes of, started by its own push
workflow = "ci.yml"
branches = "full/"     # the mirror's branches for the shared set
verdict  = "verdict"   # the job that needs every lane
pull_request = false   # a pull request in the mirror for each of those branches

[lanes.build-linux]
in   = "both"          # runs wherever a lane needs it
sets = ["main"]

[lanes.linux]
in    = "main"
sets  = ["pr", "full"]
needs = ["build-linux"]

[lanes.macos]
in    = "mirror"
sets  = ["pr", "full"]
macos = 3              # its macOS jobs, for `check` to add up
```

In a set that is not shared, and whenever the mirror cannot be used, the main repository runs every
lane. The mirror saves time and is never required.

```yaml
on:
  pull_request:
  push:
    branches: [main, 'full/**']      # full/**: the mirror's part arrives as a push

jobs:
  lanes:
    runs-on: ubuntu-24.04
    outputs:
      lanes: ${{ steps.plan.outputs.lanes }}
      run: ${{ steps.plan.outputs.run }}
      part: ${{ steps.plan.outputs.part }}
    steps:
      - uses: actions/checkout@v4
        with: { fetch-depth: 0, persist-credentials: false }
      - id: plan
        uses: mcpp-community/mcpp/.github/actions/repo-mirror/plan@<commit>
        with:
          set: full                  # decided by the workflow: a label, a release, a branch
          key: ${{ secrets.MIRROR_KEY }}

  macos:
    needs: lanes
    if: ${{ contains(fromJSON(needs.lanes.outputs.lanes || '[]'), 'macos') }}
    uses: ./.github/workflows/macos.yml

  mirror-result:
    needs: lanes
    if: ${{ needs.lanes.outputs.run != '' }}
    runs-on: ubuntu-24.04
    permissions: { contents: read, statuses: write }
    steps:
      - uses: actions/checkout@v4
      - uses: mcpp-community/mcpp/.github/actions/repo-mirror/follow@<commit>
        with:
          run: ${{ needs.lanes.outputs.run }}
          artifacts: test-report-*   # optional

  verdict:
    needs: [lanes, macos, mirror-result]    # and every other lane
    if: ${{ always() }}
    runs-on: ubuntu-24.04
    permissions: { contents: read, actions: read }
    steps:
      # fail when a needed job failed, then:
      - uses: actions/checkout@v4
      - uses: mcpp-community/mcpp/.github/actions/repo-mirror/times@<commit>
        if: ${{ always() }}
        with: { run: '${{ needs.lanes.outputs.run }}' }
```

On the pull request each lane of the mirror is a status that changes as it runs:

```
engine-ci / macos      2 passed, 1 to end
engine-ci / windows    failure: tests (x64)        → that job in the mirror
```

After a failure run the failed jobs again in the mirror, then `mirror-result`.

The mirror's branch of a pull request is removed by the next `sync` after that pull request is
closed; the runs, their logs and their artifacts stay.

### A job no machine took

GitHub cancels a job that gets no hosted machine within 15 minutes; it happens to macOS jobs, and
says nothing about the code. `follow` waits eight minutes before it takes such a run for over, so a
mirror that starts these jobs again is followed to its end.
[`ci-again.yml`](../../workflows/ci-again.yml) is the workflow that does so in mcpp, for either
repository; GitHub reads it from the default branch.

### A pull request in the mirror

With `pull_request = true` the mirror opens a draft pull request for each branch it is given: one page
there for all runs of one pull request here, linked both ways, with every job among its checks. It is
never merged, and closes when its branch is removed.

- The mirror's own run opens it, with its own token: the key can push and nothing else. The job that
  uses `plan` needs `pull-requests: write`, and the mirror's organisation and repository have to allow
  it (*Settings → Actions → General → Allow GitHub Actions to create and approve pull requests*).
- The mirror's main has to share the project's history, so the first one follows the first `sync`.
- A later push to the branch is also an event of that pull request. Keep the workflow's first jobs from
  starting twice:

```yaml
    if: github.event_name != 'pull_request' || github.repository == 'acme/engine'
```

  `check` names a job that lacks it. Where a pull request cannot be opened, the run goes on and a
  warning says why.

A workflow may keep values of its own in the configuration; `plan` gives the whole file as the output
`config`, for `fromJSON`.

## What `check` holds

- Every lane is a job of the workflow that starts by its own name, every such job is a lane, and the
  verdict needs them all.
- Each lane has an owner, and needs lanes that exist.
- No workflow the CI calls reads `github.event_name`. A run in the mirror is always a push, so a
  condition on the event means something else there; the workflow passes what a job does as an input.
- Every other workflow that starts by itself names the repository it runs in. The mirror holds every
  workflow file, a release's among them.

## What it relies on

- **The key** writes to the mirror and to nothing else, and only `sync` and `plan` receive it. A pull
  request from a fork has no secret, so its lanes all run in the main repository. The mirror needs no
  secret and holds no credential of the main repository; that is why its results are read from here.
- **The token** of the main repository reads the mirror's runs, jobs and artifacts because they are
  public.
- **Two repositories.** One main and one mirror; the split is written down, not decided by load.
- Python 3.11, PyYAML, `git` and `gh`, which `ubuntu-24.04` holds.
- GitHub's terms ask that Actions be used for the repository they run in. The mirror holds the
  project's own code and tests; whether that is enough for yours is for you to settle with GitHub.

`python3 tests/test_repo_mirror.py` runs its tests.
