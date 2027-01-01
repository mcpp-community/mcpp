# 41 — Reaching a Device

**Reader:** anyone whose artifact does not run on the machine that built it —
a board, an emulator, a remote host.

**The question this chapter answers:** how is such an artifact run and tested,
and what does a package supply so that one command reaches it.

**Not here:** how the target itself is built, which is
[40 — Bare-Metal](40-baremetal.md), and what mcpp considers a test, which is
[08 — Testing](08-testing.md).

This document specifies how mcpp executes an artifact that runs somewhere other
than the machine that built it, how a package supplies additional ways of
reaching it, and how a project selects between an emulator and physical
hardware.

Related documents: [40 — Bare-Metal and Freestanding Targets](40-baremetal.md)
covers the targets this most often applies to; [30 — build.mcpp](30-build-mcpp.md)
is the reference for the directive protocol a package speaks; [50 — Machine
Output](50-machine-output.md) is the interface a debugger client or IDE uses.

## One command, and named exceptions

An artifact that cannot run on the build machine needs something to stand in
front of it. That thing is a **runner**: an argv the package supplies and a tool
performs, with the artifact appended or substituted for `{}`.

```bash
mcpp run                        # the default runner
mcpp run --runner flash         # a named one
mcpp run --list-runners         # what this project supplies
mcpp why runners                # the same list, beside everything else resolved
mcpp run --features hardware    # the same board, reached the other way
```

`mcpp run` takes `--features` and `--profile`, the same axes `mcpp build` and
`mcpp test` take. That is what makes the line above a command rather than a
manifest edit: a board package expresses its two environments as features, so
selecting one is the same act as selecting any other feature.

`mcpp run` is the whole of the common case, including on real hardware. On a
device, running a program means writing it, resetting, attaching to its output
and reading its exit status — which is one command (`probe-rs run`, `qemu-system-*
-kernel`), not several. A board therefore supplies that as its **default**
runner, and the command a developer types does not change when they move from an
emulator to a board.

Named runners exist for what remains: writing an image without running it,
observing a console, starting a debug server, erasing a part, deploying without
starting.

**The engine knows no runner names.** `flash`, `serve`, `deploy`, `submit`
and `logcat` are equally unknown to it: it knows only that a package may supply
named runners, and performs the argv it finds. A fixed set of names in the
engine would decide, in the engine, which domains are expressible.

## The package’s contribution

```cpp
mcpp::runner("qemu-system-arm");        // the default: argv token by token
mcpp::runner("-machine"); mcpp::runner("mps2-an385"); …

mcpp::runner("flash", "probe-rs");      // a named runner
mcpp::runner("flash", "download"); …

mcpp::runner_longlived("monitor");      // no natural end
mcpp::run_exclusive();                  // this target's runs cannot overlap
```

`mcpp::runner_spec` states a runner as the table of data, `requires` and
`enabled` included (2026.11.16.1+, [30](30-build-mcpp.md)).

**Name the program, not its path.** mcpp locates it: the `bin/` of a payload
declared under `[xlings.workspace]` by **any package in the graph** — the consuming
project first, then its dependencies — and then `PATH`. A board-support package
is precisely the thing that knows which emulator or probe reaches its machine,
so it declares that payload itself and the consumer declares nothing. Writing an
absolute path computed from `mcpp::xpkg_dir` is unnecessary, and it introduces a
failure mode — a declaration is not an install, so the lookup can return empty
and leave no runner configured with nothing said about why. Naming the program
lets mcpp report exactly which directories it searched. A program outside a
payload's `bin/` is written `{pkg:<name>}/<path>`, its package among the
runner's `requires`, which are searched first.

## The project’s overrides

```toml
[target.thumbv7em-none-eabihf]
runner = ["qemu-system-arm", "-machine", "mps2-an385", "-kernel"]

[target.thumbv7em-none-eabihf.runners]
flash   = ["probe-rs", "download", "--verify", "--chip", "STM32L475VG", "{}"]
monitor = ["probe-rs", "attach", "--chip", "STM32L475VG"]
```

Precedence is the ordinary one: what the author of the project wrote beats what
a dependency supplied, and the override is reported rather than applied in
silence. Exactly one dependency may supply a given name; a second is an error
naming both packages.

A runner may also be a table (2026.10.27.1+), which states where the artifact
runs and whether runs overlap:

```toml
[target.'cfg(platform = "openkal")']
runner = { cmd = ["okrun", "{}"], host = "same-arch", exclusive = false }
```

`host = "same-arch"` runs an artifact only on a machine of its architecture, and
an artifact of another architecture is refused naming `run_under`; `"any"` is a
runner that reaches the artifact from any machine. With an execution host named
(`run_under`), a `same-arch` runner runs on it, and a runner that is the
platform's tool is given as the platform's runner for the artifact's
architecture, which mcpp builds from the platform's carrier (2026.10.29.1+;
`run_under = ["qemu-aarch64"]` in [24](24-openkal-cross.md)). A target's platform supplies
its default runner ([35](35-platforms.md)); a dependency's build program, this
machine's `config.toml`, the project and `MCPP_TARGET_<TRIPLE>_RUNNER` each
replace it in that order, and an argv alone keeps the platform's `host` and
`exclusive`.

**A runner enabled on request (2026.11.16.1+).** A runner whose first use
fetches a whole machine image or an emulator, or leaves state outside the build
tree and the package store, is stated `enabled = false` by its data: a virtual
machine, an Android emulator, and Wine for the Windows rows on an x86_64 Linux
machine. `mcpp run` refuses it with status 2, and `mcpp test` leaves the tests
built and not run. The message carries the token `[runner-not-enabled]`, the
packages the first use installs, and the two ways of enabling it; nothing is
installed before it is enabled.

```toml
[target.x86_64-windows-gnu]
runner = true                    # mcpp.toml, or config.toml for this machine

[target.'cfg(platform = "platforms")']
runner = true                    # every row of a platform (2026.11.17.1+)
```

What a runner is (`cmd`, `requires`, `host`) is stated by its data: the
provider, the platform, a build program, or a project or machine that replaces
it. Whether it is used is the consent of whoever runs it: the project, the
machine, the environment or `--runner`. The consent is therefore not written in
the platform's reference (`platform = {...}`): the platform may come from the
package index, a built-in row may have none, and a machine may consent alone.
`runner = true` and `runner = false` are `{ enabled = true }` and
`{ enabled = false }` (2026.11.17.1+).

A table without `cmd` adjusts the runner below it. `cmd`, `requires` and
`enabled` are one statement: a tier that replaces `cmd` states another runner,
enabled unless it says otherwise, so a project that writes `runner = ["wine",
"{}"]` behaves as before. `MCPP_TARGET_<TRIPLE>_RUNNER_ENABLED=true` enables
the default runner for one invocation, and `mcpp run --runner <name>` enables
the runner it names. A named runner takes the same table
(`[target.<sel>.runners] web = { cmd = [...], longlived = true }`), merged by
the same rule.

**An Android program runs in the emulator (2026.11.16.1+).** On an x86_64
Linux machine, once enabled, `x86_64-linux-android` runs through dirun
(>= 0.4.0) and the profile of the API 34 system image package: the emulator
boots a fresh device, the program and its runtime files are pushed through adb,
and its output and status return. The runs of the target do not overlap
(`exclusive`), since the device has one console port. The aarch64 row has no
runner: the emulator package serves no aarch64 machine.

```bash
MCPP_TARGET_X86_64_LINUX_ANDROID_RUNNER_ENABLED=true mcpp run --target x86_64-linux-android
```

**An iOS simulator program runs in the simulator (2026.11.23.1+).** On a Mac, once
enabled, `aarch64-ios-sim` and `x86_64-ios-sim` run through `simctl-run`
(`xim:apple-simulator-tools`): it chooses an available device, boots it when
none is booted, spawns the program and returns its status. A simulator runs the
machine's architecture (`same-arch`). `aarch64-ios` has no runner: a program
runs on a device only signed by its developer.

```toml
[target.aarch64-ios-sim]
runner = true
```

## The program a runner names (2026.11.16.1+)

| | Rule |
|---|---|
| lookup | the packages of `requires`, then the `bin/` of each payload the graph declares, then `PATH`; never the current directory |
| a program outside `bin/` | `{pkg:<name>}/<path>`, its package among `requires` |
| a name with a suffix-less file on Windows | the system's suffixes, `.exe`, `.cmd`, `.bat`, for a bare name and for a name with a directory alike (`../tools/x` is `../tools/x.cmd`); the file without a suffix is not a program there |
| execution | an argv, never through a shell |
| a script the system starts through its command interpreter | `.bat` and `.cmd` on Windows (the system table's `command-scripts`): an argument holding `%`, `^`, `&`, `\|`, `<`, `>`, `"` or a line end is refused before the start, since the interpreter reads it as syntax whatever the quoting (the class of CVE-2024-24576) |
| placeholders | `{}`, `{sysroot}` and `{pkg:<name>}`, inside a word as well (`{}/index.html`); any other brace is kept as written; with no `{}` the artifact is appended |
| status | the runner's status is the run's; a long-lived runner's status is not a verdict, and `mcpp test` does not use it |

## What a runner receives

A runner receives an argv — its own tokens, with the artifact's path appended
or substituted for `{}` — and one environment variable, `MCPP_RUNTIME_FILES`.
The variable is set for every runner that `mcpp run` and `mcpp test` start,
the default and the named ones alike. `mcpp run --no-runner` starts no runner
and sets nothing.

`MCPP_RUNTIME_FILES` names a file that lists what the artifact reads or loads
from its own directory: the `[runtime] deploy` and `deploy_files` entries, and
the shared libraries the build links. One line per file:

```
data/data.txt<TAB>/abs/project/target/.build/<key>/bin/data/data.txt
libfw.so<TAB>/abs/project/target/.build/<key>/bin/libfw.so
```

The first field is the destination relative to the artifact's directory, with
`/` separators; it begins with `../` for a test program discovered in a
subdirectory. The second is the absolute path of the file in the output tree. A
TAB separates them. The file exists for every runner invocation and is empty
when there is nothing to carry; a distributable run with `--pkg-format` receives
an empty file, because the distributable holds its own files.

A runner that executes the artifact where it lies ignores the variable. A
runner that moves the artifact — to a device, a container, a remote host —
copies each listed file to the destination beside the moved artifact.

### Runner packages and the systems a platform defines (2026.11.9.1+)

A runner is a program; a package that builds it is a **runner package** (a virtual
machine, a remote host over ssh, a device). The project names the package as one
of the target's tools and the runner by the tool's name:

```toml
[target.x86_64-freebsd]
runner = ["freebsd-vm", "{}"]

[target.x86_64-freebsd.tools]
freebsd-vm = { git = "https://example.org/freebsd-vm.git", tag = "v1" }
```

The tool is built for this machine and started with the argv and the
environment above: it transfers the artifact and the files `MCPP_RUNTIME_FILES`
lists, runs the argv, streams the program's output, and exits with the
program's status. An artifact whose row's `execution` is another system than
this machine's, with no runner and no execution host (`run_under`), is
**built, not run**: `mcpp run` refuses it before anything is started, naming
the keys that state a runner, and `mcpp test` reports its tests as not run.
The rule is one for every row, built-in or defined by a platform
(2026.11.12.1+; before, a built-in row's artifact was started and the kernel's
answer reported). This machine's kernel does not read the system a program
names, and gives that system's call numbers its own meaning, so starting it
observes nothing. `--no-runner` states that the triple is native here, for a
host that runs such programs through a registered interpreter. An artifact of
this system and another architecture is launched as before.

A provider may state the runner of its arrangement, so a target runs with
nothing declared (docs/35): `mcpp run --target aarch64-linux-gnu` on
linux-x86_64 installs the user-mode emulator on its first run and starts the
artifact under it, with the arrangement's base as the emulator's root.

## Running a distributable

`mcpp run --pkg-format <f>` packs the distributable `<f>` and runs it. Without
`--runner`, it is reached by the runner named `<f>` when the graph or the
manifest supplies one, and by the default runner otherwise:

```cpp
mcpp::runner("app", "<tool>");          // a package names a runner after its format
```

```bash
mcpp run --pkg-format app                   # through the runner named `app`
mcpp run --pkg-format app --runner other    # a typed --runner still wins
```

A distributable that is a directory, such as an application bundle, is not
executed directly. When no runner reaches it, `mcpp run --pkg-format <f>` refuses
before starting anything, with exit status `126`, and names the runner `<f>`
and the manifest table that would declare it.

## Termination is declared, not inferred

| | Meaning |
|---|---|
| default | runs to completion; the exit code is the verdict |
| `runner_longlived(name)` | has no natural end; the operator ends it |
| `longlived = true` in a runner table | the same, stated in data (2026.11.16.1+) |
| `test_env = { NAME = "1" }` in a runner table | variables `mcpp test` sets for the runner and `mcpp run` does not; one the environment has keeps its value (2027.1.2.1+) |
| `not_run_exit = 77` in a runner table | the status by which the runner says that it ran nothing (2027.1.2.1+) |

`openocd -c "program image.elf verify reset exit"` terminates and `openocd -c
"init"` does not, and the two are spelled alike up to the argument the package
chose. No argv can express which is which, and the engine has no list of names
to infer it from — so the package states it.

`mcpp run --runner debug` starts a **server** and stops there. The client that
attaches is the user's debugger or IDE, which learns what it needs through the
machine-output protocol.

### A runner with nothing to run on (2027.1.2.1+)

A runner for hardware can find no board connected, or its port in use by another
program. Its status is then the same kind as that of a test that ran and failed,
so a machine without the board would report failures that say nothing of the
program. `not_run_exit` names the status that means this:

```toml
[target.thumbv7em-none-eabihf]
runner = { cmd = ["probe-rs", "run", "--chip", "STM32L475VG", "{}"], not_run_exit = 77 }
```

`mcpp test` counts such a test as not run, with the last line the runner wrote as
the reason, and the command exits 2, as for any test that was not run
([08 — Testing](08-testing.md)); a test that failed beside it makes that 1.
`mcpp run` returns the status as it is. A tool with no status of its own for this
is started by a script that looks for the board first. The status is one the
programs themselves do not return.

## Runs that cannot overlap

`mcpp test` runs test binaries on a worker pool. One board on one probe, one
GPU, one serial port, or a tool with a single-seat licence admits one user at a
time, and two workers reaching for it do not fail cleanly — they interleave, and
the verdict describes neither test.

The package states this about itself with `mcpp::run_exclusive()`, and `mcpp
test` then serialises. A project never has to remember `-j1`.

Named for the property rather than for the hardware: nothing here is about
devices.

## Emulator and hardware are one package

A board reached through an emulator and the same board reached through a debug
probe differ in the argv of their runners and in nothing else. The linker
script, the startup code, the memory map and the exported module are the same
board. Publishing two packages to vary a few strings duplicates all of it and
lets the copies drift.

The choice is therefore a feature of one package:

```toml
[features]
default  = ["emulator"]
emulator = {}
hardware = {}
```

```cpp
int main() {
    if (mcpp::has_feature("hardware")) {
        for (auto a : {"probe-rs", "run", "--chip", "STM32L475VG"})
            mcpp::runner(a);                       // the DEFAULT moves
        for (auto a : {"probe-rs", "gdb", "--chip", "STM32L475VG"})
            mcpp::runner("debug", a);
        mcpp::runner_longlived("debug");
        mcpp::run_exclusive();
    } else {
        for (auto a : {"qemu-system-arm", "-machine", "mps2-an385", "-nographic",
                       "-semihosting", "-no-reboot", "-kernel"})
            mcpp::runner(a);
    }
    return 0;
}
```

```toml
[dependencies]
cortex-m-rt = { version = "0.1.0", features = ["hardware"] }
```

The consumer's command does not change. A runner the chosen environment does not
supply stays absent: an emulator has no debug probe, so under the emulator
feature `mcpp run --runner debug` reports that no such runner exists and lists
the ones that do.

This required no engine mechanism. The engine reads runners and knows nothing
about emulators or probes; `mcpp::has_feature` already existed. That the
question is answerable without adding anything is the layering working as
specified.

## An iOS device (aarch64-ios)

The device row is built by mcpp; signing, the application bundle and the
device run are the `dist-apple` plugin's and `xim:apple-device-tools`'. Two
ways of working are supported:

| way | command | prerequisites |
|---|---|---|
| mcpp alone | `mcpp run --target aarch64-ios --pkg-format app`: build, pack the bundle, sign, install and start through the runner `app` | Xcode (the iPhoneOS SDK, `codesign`, `devicectl`), a development identity in the keychain, a provisioning profile, the `dist-apple` plugin |
| Xcode as the shell | a build phase of the Xcode project runs `mcpp build --target aarch64-ios`; Xcode signs, archives and installs | Xcode and the project's own signing settings |

In the second way the build phase's environment carries Xcode's settings
(several hundred variables, among them `SDKROOT` and
`IPHONEOS_DEPLOYMENT_TARGET`). mcpp starts its programs with such an
environment, and the host graph -- the build programs and their tools -- is
compiled for macOS by the triple, the floor and the SDK mcpp states, whatever
those variables name (e2e: `run/environment`, `macos/rows`).

The row is `preview`. It becomes `verified` when the device script
(`tests/e2e/1180_an_app_runs_on_an_attached_ios_device.sh`, capability
`ios-device`: a connected device that `devicectl` lists, a development identity
and a provisioning profile) passes on a Mac with a device attached. No hosted
runner has one: the script is listed in `coverage-exceptions.tsv`; mcpp's CI
builds and links the device row, and the plugin's CI plans its bundle and checks
the signing command line without running it. `mcpp test` on a device is not
provided: a test program would first have to become a signed bundle, and no
contract for running tests as a package exists (the Android device rows lack it
as well); `mcpp test --target aarch64-ios --no-run` builds a device row's tests
and states that none ran.

## Current limitations

- **Exactly one dependency may supply a given runner name.** A second is an
  error naming both packages; there is no ordering rule that picks a winner.
- A runner the selected environment does not supply **stays absent**. Under an
  emulator feature there is no debug probe, so `mcpp run --runner debug` reports
  that no such runner exists and lists the ones that do.
- Termination is declared, not inferred. A long-lived runner that does not say
  so is waited on until the operator ends it.
