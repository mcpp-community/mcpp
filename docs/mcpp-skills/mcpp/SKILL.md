---
name: mcpp
description: Use mcpp, the build tool and package manager for C++23 modules - its architecture and concepts, which command a task needs, the ecosystem's libraries and conventions, and what to do when mcpp itself is wrong - analyse it, work around it, report it, fix it.
---

# mcpp

mcpp builds C++23 module projects that `mcpp.toml` describes. `mcpp --agent-skill-doc
<word>` prints one sheet: a command, a topic, or a package (`mcpplibs.mwrap`).

## Architecture

- The engine plans a build from data: the manifest, the target's rows and
  providers, the indices' packages. Every default is data and has an override.
- The home (`~/.mcpp`, or `MCPP_HOME`) holds the toolchains, the std module,
  the packages and the cache. A compiler of the host is used only when the
  project states it (`mcpp why toolchain` says which one was used).
- An mcpp package (`namespace.name`, of mcpp-index) is a dependency, locked in
  `mcpp.lock`. A provider's package (`xim:name`, of xim-pkgindex) is a tool, a
  runtime or a toolchain of the project's environment: `mcpp add xim:<name>`
  puts it under `[xlings.workspace]`, on `PATH` for the build, tests and runs.
- The products are in `target/<target>/<profile>/bin/`, whatever the compiler
  and the flags; `target/.build/` is mcpp's own.

## Commands

| section | commands | for |
|---|---|---|
| Project | `new`, `build`, `run`, `test`, `clean` | make, build, run and test a package |
| Packages | `search`, `info`, `add`, `remove`, `update`, `fetch`, `index` | find, read and use packages |
| Inspect | `why`, `resolve`, `explain` | understand a result or a refusal |
| Distribute | `pack`, `publish`, `emit`, `xpkg` | ship a program or a library |
| Machine | `toolchain`, `cache`, `self` | toolchains, the cache, the home |

A command that builds takes `--reproducibility strict|default|relaxed`: how fixed
the inputs of the build are.

## The libraries

Look for one before writing one: `mcpp search <word>`, in this order.

| packages | are | used by |
|---|---|---|
| `mcpplibs.*` | libraries written as C++23 modules: `cmdline`, `os` (files, processes, terminals on every system), `mtest` | `import` |
| `mcpplibs.mwrap` | about 300 C and C++ libraries as modules, one feature each: zlib, sqlite3, openssl, boost, imgui ... | the feature, then `import`, with the names of the library |
| `compat.*` | about 400 C and C++ libraries built from their sources | `#include`, where no module wraps it |
| `mcpp.plugins` | build plugins: CMake and vcpkg packages, CUDA, Qt, installers | `[build-dependencies]` |

- `mcpp add` writes a dependency as a dotted key: `mcpplibs.cmdline = "0.8.0"`.
- Read `mcpp info <package> --agent-skill-doc` before using its interface: its
  author's account of it, read as its documentation.
- A key mcpp does not know is reported, never ignored; fix it, do not mute it.

## Reading a message

- `error:` stopped the command; `warning:` and `note:` did not; `help:` is the
  next step; `impact:` is what a reduced run lost.
- A refusal ends with its reason token (`[layer-cycle]`); `mcpp explain
  layer-cycle` gives the cause and the remedy, as for `E0001` and `MCPP_*`.
- `--message-format json` (build, test, pack) and `--format json` (queries)
  print JSON on standard output. Exit 0 success, 1 failed, 2 a usage error,
  5 stopped by `--deny`, 70 an internal error.

## When mcpp itself seems wrong

An exit 70 or a crash, a remedy that does not remedy, a result the documentation
states otherwise, two runs of the same inputs that differ: not an error of the
compiler in the project's own code.

1. Analyse: `mcpp explain <token>`; `mcpp why toolchain|deps|flags`;
   `mcpp build -v`; `target/.last-result.json`; `mcpp self doctor`.
2. Reduce it to the smallest project that shows it (`mcpp new repro`).
3. Unblock the work: `mcpp clean`, `--cache off`, `-j 1`, another
   `--toolchain`, or the switch the `help:` line names. A workaround kept in
   the project carries a comment naming the defect.
4. Propose a report, and with the cause located a fix. Ask the user before
   opening either, unless they have already said to, and print its address.
   `gh issue create -R mcpp-community/mcpp --template bug.md` (`feature.md` for
   a capability) states the sections; what was tried and what was looked up
   are two of them.

## Where to read on

https://github.com/mcpp-community/mcpp/tree/main/docs; in a checkout of mcpp,
`AGENTS.md` states the rules of a change and `.agents/skills/` the procedures.
