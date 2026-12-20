# PyPI packaging (`mcpp-bin`)

`pip install mcpp-bin` installs mcpp, cut from the release's openkal bundle,
and puts the `mcpp` command on the environment's `PATH`. The PyPI name is
`mcpp-bin` because `mcpp` on PyPI is an unrelated project, which is the same
situation as on the AUR and Homebrew.

## Wheels

One wheel per host the bundle carries a runner for, as the release's
`mcpp-release.json` (schema 2) names them:

| Host | Wheel platform tag |
| --- | --- |
| `linux-x86_64` | `manylinux_2_17_x86_64.manylinux2014_x86_64.musllinux_1_1_x86_64` |
| `linux-aarch64` | `manylinux_2_17_aarch64.manylinux2014_aarch64.musllinux_1_1_aarch64` |
| `macos-aarch64` | `macosx_<floor>_arm64` |
| `macos-x86_64` | `macosx_<floor>_x86_64` |
| `windows-x86_64` | `win_amd64` |

The Linux runners are fully static, so one wheel carries both the glibc and the
musl tag. A macOS tag's floor is the one the runner states (its
`LC_BUILD_VERSION`; 14.0 for the runners of openkal-image 0.8). There is no
sdist; on any other platform, pip reports that no distribution matches.

Each wheel holds this host's runner and the image of its architecture, the
files the bundle's own launcher starts, plus a launcher:

| Path in site-packages | Contents |
| --- | --- |
| `mcpp_bin/libexec/okrun/<host>/okrun[.exe]` | the platform's runner for this host |
| `mcpp_bin/lib/<arch>/mcpp.oke` | mcpp, the ok image of this architecture |
| `mcpp_bin/__init__.py` | the launcher behind the `mcpp` console script |

## The launcher

The launcher starts the runner with the image and `--argv0=<the command's
path>`, as the bundle's `bin/mcpp` does. mcpp writes its registry, caches and
toolchains into `MCPP_HOME`, and takes that home from the directory it was
unpacked into. Taken from site-packages, the home would sit inside the Python
environment, which may be shared or read-only and is removed by
`pip uninstall`. The launcher therefore sets `MCPP_HOME=~/.mcpp`
(`%USERPROFILE%\.mcpp` on Windows), as `tools/aur/mcpp-bin/mcpp.sh` does. A
value the user already exported is kept. On POSIX the launcher `exec`s the
runner; on Windows it runs the runner as a child process and exits with its
status.

## Publishing

[`.github/workflows/pypi-publish.yml`](../../.github/workflows/pypi-publish.yml):

1. runs [`tests/scripts/test_pypi_wheels.py`](../../tests/scripts/test_pypi_wheels.py);
2. builds the wheels with [`build_wheels.py`](build_wheels.py) from the
   release manifest, checking the bundle's sha256 against it;
3. runs `twine check --strict`;
4. installs from the directory of all the wheels on Linux x86_64, Linux
   aarch64, macOS arm64 and Windows x86_64, so pip picks the wheel. It then
   checks the version, that `MCPP_HOME` is outside the Python environment, and
   that the environment query leaves the registry uninitialized. It explicitly
   runs `mcpp self init` and checks that the registry was written into the
   per-user home;
5. uploads to PyPI through Trusted Publishing, when publishing is enabled.

| Trigger | Publishes |
| --- | --- |
| `release` completed | only if the repository variable `PYPI_AUTOPUBLISH` is `true` |
| `workflow_dispatch` | only if its `publish` input is checked |
| `pull_request` touching the packaging | never; builds and installs the latest release, or, when that release predates the bundle (manifest schema 1), runs the contract tests only and says so |

A version already on PyPI is never uploaded again. PyPI refuses to replace a
file, so such a run reports "already on PyPI" and succeeds.

To build locally without uploading:

```bash
python3 tools/pypi/build_wheels.py --tag v2026.12.20.1 --out dist/
python3 -m venv /tmp/v && /tmp/v/bin/pip install --no-index --find-links dist mcpp-bin
```

## One-time setup

No token or secret is stored in the repository.

1. **PyPI.** Signed in to PyPI, open
   <https://pypi.org/manage/account/publishing/> and add a *pending publisher*:

   | Field | Value |
   | --- | --- |
   | PyPI Project Name | `mcpp-bin` |
   | Owner | `mcpp-community` |
   | Repository name | `mcpp` |
   | Workflow name | `pypi-publish.yml` |
   | Environment name | `pypi` |

   The first successful upload creates the project, and the pending publisher
   becomes its trusted publisher.
2. **GitHub.** In the repository's *Settings → Environments*, create an
   environment named `pypi`. Required reviewers are optional; with them, each
   upload waits for an approval.
3. **First publish.** Run the workflow by hand with `publish` checked (*Actions →
   pypi-publish → Run workflow*), and confirm that
   <https://pypi.org/project/mcpp-bin/> shows the version.
4. **Arming.** Set the repository variable `PYPI_AUTOPUBLISH` to `true`
   (*Settings → Secrets and variables → Actions → Variables*). From then on,
   every completed release publishes its wheels.
