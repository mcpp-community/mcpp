---
name: mcpp-add
description: Use when adding a dependency, a test-only dependency or a build dependency (a plugin, a tool) to mcpp.toml.
---

# mcpp add

Writes a dependency into `mcpp.toml` at an exact version: its full identity
as a dotted key, in name order, under the table the flags name.

## Examples

```
mcpp add mcpplibs.cmdline@0.2.0
mcpp add compat.gtest@1.15.2 --dev
mcpp add mcpp.plugins@0.27.0 --build
```

```toml
[dependencies]
mcpplibs.cmdline = "0.2.0"

[dev-dependencies]
compat.gtest = "1.15.2"

[build-dependencies]
mcpp.plugins = "0.27.0"
```

- The version is required and exact; `mcpp info <name>` lists the versions
  published and the line to run.
- `--dev`: `[dev-dependencies]`, compiled for tests only. `--build`:
  `[build-dependencies]`, for the build program (a plugin, a host tool). A
  plugin's members are chosen by editing the entry into a table with
  `features`; its library reaches `build.mcpp` without more (see
  `mcpp build --agent-skill-doc`).
- A table written as `[dependencies.<namespace>]` keeps its form: the entry
  goes there under its short name. A bare key of the same package is
  replaced by the dotted one; `mcpp.lock` changes at the next build.

## Choosing what to add

1. A module library of mcpp-index (`mcpplibs.*`): `import` it, no header.
2. A `compat.*` package: a C or C++ library built by mcpp, used by header.
3. A CMake or vcpkg package through the `deps-cmake` or `deps-vcpkg` plugin.

A dependency is a package of mcpp's graph: resolved before planning, locked,
built with the project's toolchain for its target. A library another build
system already installed is declared in `build.mcpp` instead
(`mcpp::cps_package`), and is not locked.

## Reads, writes, network

Reads the package index (refreshed when stale; network); writes `mcpp.toml`.
The next build resolves it and updates `mcpp.lock`.

## Refusals

- No version: `mcpp add <name>@<version>`.
- A name no index has: the message lists the names tried.
- A version the index does not have for this platform: the message lists
  those it has.

## Waits

An index refresh waits for another run's; `--lock-wait` bounds it.

## Related

- `mcpp search` finds a package by keyword; `mcpp info` shows one.
- `mcpp remove` takes a dependency out; `mcpp update` moves the lock.
- `mcpp build` resolves and builds it; `mcpp why deps` states who needs what.
