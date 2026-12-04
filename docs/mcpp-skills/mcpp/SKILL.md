---
name: mcpp
description: Use mcpp, the build tool and package manager for C++23 modules - its architecture and concepts, which command a task needs, the project conventions, and what to do when mcpp itself is wrong - analyse it, work around it, report it, fix it.
---

# mcpp

mcpp builds C++23 module projects that `mcpp.toml` describes, and is built by
itself. Every command answers `--agent-skill-doc` with its own sheet, which
ends with the related commands: start here, then follow the links.

## Architecture

- The engine plans a build from data: the manifest, the target's rows and
  providers, the packages of the indices. A default is data, and every
  default has an override (command line, `mcpp.toml`, `config.toml`).
- The home (`~/.mcpp`, or `MCPP_HOME`) holds the toolchains, the std module,
  the packages and the cache. A compiler of the host is used only when the
  project states it (`mcpp why toolchain` says which one was used).
- Two indices feed it: mcpp-index (C++ libraries: `mcpplibs.*` module
  libraries, `compat.*` C libraries) and xim-pkgindex (toolchains, tools).
- A dependency is a package of mcpp's graph, resolved before planning and
  locked in `mcpp.lock`. A build program (`build.mcpp`) runs before the build
  and states flags, generated sources and actions; plugins are libraries it
  imports (`mcpp.plugins`: `rules-*`, `deps-*`, `dist-*`, `tools-*`).

## Tasks

| task | commands |
|---|---|
| start a program, a library or a workspace | `new`, `build`, `run`, `test` |
| find and use a library | `search`, `info`, `add`, `remove`, `update` |
| understand a result or a refusal | `why`, `explain`, `self env` |
| another machine, another compiler | `toolchain`, `build --target` |
| ship a program or a library | `pack`, `emit`, `publish`, `xpkg` |
| offline, CI, disk | `fetch`, `cache`, `clean`, `self doctor` |

Explore by asking mcpp: `mcpp --help`, `mcpp <command> --agent-skill-doc`,
`mcpp why <topic>`, `mcpp self env --format json`.

## Conventions

- A module is one `.cppm`: the exported interface, then `module :private;`
  with what is not exported and the implementation. mcpp builds the private
  fragment as a unit of its own, so an edit there recompiles no importer.
- Dependencies are full identities as dotted keys in name order, as
  `mcpp add` writes them: `mcpplibs.cmdline = "0.2.0"` under `[dependencies]`.
- A library is chosen in this order: a module library of mcpp-index (the
  `mcpplibs` namespace is maintained by its community), a `compat.*` C
  library, a CMake or vcpkg package through the `deps-cmake` or `deps-vcpkg`
  plugin. A module that exists is depended on, not written again.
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

A defect of mcpp is an exit 70 or a crash, a remedy that does not remedy, a
result the documentation states otherwise, or two runs of the same inputs
that differ. An error of the compiler in the project's own code is not one.

1. Analyse: `mcpp explain <token>`; `mcpp why toolchain|deps|flags`;
   `mcpp build -v` for each step; `target/.last-result.json`, the record of
   the last build; `mcpp self doctor` for the home.
2. Reduce it to the smallest project that shows it (`mcpp new repro`).
3. Unblock the work: `mcpp clean`, `--cache off`, `-j 1`, another
   `--toolchain`, or the switch the `help:` line names. A workaround kept in
   the project carries a comment naming the defect.
4. Propose a report: mcpp welcomes them. Ask the user before opening it,
   unless they have already said to; when the cause is located, ask in the
   same question whether to open a pull request with the fix as well.
5. Print the address of what was opened, for the user to review.

An issue (`gh issue create -R mcpp-community/mcpp --label bug`) carries one
label - `bug`, `upstream-bug` (the cause is a compiler or a tool),
`documentation`, `enhancement` - and the command, its full output,
`mcpp --version`, `mcpp self env` and the smallest project.

## Contributing to mcpp

mcpp is built by itself: `mcpp build` in a checkout, `mcpp test` for its
tests (docs/90-build-from-source.md). A fix is one pull request from a branch
that closes its issue and carries a test of the behaviour, the spec clause,
the documentation in English and Chinese and a CHANGELOG entry; `AGENTS.md`
at the root states the rules, `.agents/skills/` the procedures.

## Where to read on

- https://github.com/mcpp-community/mcpp/tree/main/docs (the documentation)
- https://github.com/mcpp-community/mcpp-index (the C++ library index)
- https://github.com/mcpp-community/mcpp-plugins (the official plugins)
- https://github.com/openxlings/xim-pkgindex (toolchains and tools)
