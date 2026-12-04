---
name: mcpp
description: Use mcpp, the build tool and package manager for C++23 modules - create, build, run and test a project, add dependencies, and read what mcpp reports.
---

# mcpp

mcpp builds C++23 module projects that `mcpp.toml` describes. It installs the
toolchain, the standard library module and the dependencies a project needs
into its home (`~/.mcpp`, or `MCPP_HOME`); a compiler of the host is used only
when the project states it. Every command answers `--agent-skill-doc` with its
own sheet; `mcpp <command> --help` lists its options.

## The daily loop

```
mcpp new hello
cd hello
mcpp build
mcpp run -- --name world
mcpp test
mcpp add mcpplibs.cmdline@0.2.0
```

`mcpp new` writes `mcpp.toml`, `src/main.cpp`, `tests/test_smoke.cpp` and a
git repository. A command that reads a project runs in the one whose
`mcpp.toml` is in the current directory or the nearest parent; `new`,
`search`, `self`, `toolchain`, `cache`, `index` and `explain` need none.

## The manifest

```toml
[package]
name = "hello"
version = "0.1.0"

[dependencies]
mcpplibs.cmdline = "0.2.0"

[dev-dependencies]
gtest = "1.15.2"
```

`src/main.cpp` is a program, `src/**/*.cppm` are modules, `tests/**/*.cpp`
are tests; `[targets.<name>]` states a target the layout does not imply.
A key mcpp does not know is reported, never ignored. Chapter 04 of the
documentation lists every key.

## Reading a message

- `error:` stopped the command; `warning:` and `note:` did not.
- A `help:` line is the next step; an `impact:` line what a reduced run lost.
- A refusal ends with its reason token in brackets: `[layer-cycle]`.
  `mcpp explain layer-cycle` describes it and the remedy, as it does for the
  `E0001` codes and the `MCPP_*` codes of JSON diagnostics.
- `mcpp why <topic>` states how a decision was reached: `mcpp why toolchain`,
  `mcpp why deps`, `mcpp why flags`.
- A usage error names the closest declared names and the `--help` to read.

## Output for programs

- `--message-format json` on `build`, `test`, `run --print-launch` and `pack`,
  and `--format json` on the queries (`self env`, `why`, `search`, `cache list`,
  `toolchain list`, `index list`), print JSON on standard output; standard
  error carries the narration. A document has `schemaVersion` and `kind`.
- A usage error asked for JSON is a `mcpp.usage` envelope: its diagnostic has
  a `MCPP_USAGE_*` code and the closest names in `suggestions`.
- `MCPP_CLIENT=<name>` names the caller in what mcpp records.
- `--offline` never touches the network; `--deny network,write-project` stops
  before the named effects and exits 5.

## Exit status

| status | meaning |
|---|---|
| 0 | success |
| 1 | the command ran and failed: a compile, a test, a refusal |
| 2 | a usage error, or a request refused before anything ran |
| 5 | stopped before an effect the caller denied |
| 70 | an internal error |
| 127 | an unknown command |

## Waiting

Two runs that need one lock take turns. The one that waits says what it
waits for and which run holds it; it waits as long as the holder holds unless
`--lock-wait 2m` (or `MCPP_LOCK_WAIT`, `[build] lock_wait`) bounds it, and
then refuses with `[lock-wait-exceeded]`. A file system that cannot lock is
refused at once with `[lock-unavailable]`.

## Where to read on

- `mcpp <command> --agent-skill-doc`: the sheet of one command (index below).
- `mcpp self doctor`: the health of the home and the toolchains.
- https://github.com/mcpp-community/mcpp/tree/main/docs: the documentation.
- https://github.com/mcpp-community/mcpp/issues: report a defect with the
  command, its output and `mcpp --version`.
