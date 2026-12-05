---
name: mcpp-info
description: Use when deciding whether and how to depend on one package - its versions, the systems they serve, its license, repository and features, and what the project already states or locks of it.
---

# mcpp info

Shows one package of the indices in depth, and the line that adds it.

## Examples

```
mcpp info mcpplibs.cmdline
mcpp info compat.gtest@1.15.2
mcpp info mcpplibs.cmdline --format json
```

```
  mcpplibs.cmdline  A simple command-line parsing library for modern C++
    versions    0.2.0, 0.1.0, 0.0.7, ...
    version     0.2.0 (linux, macosx, windows)
    license     Apache-2.0
    repository  https://github.com/mcpplibs/cmdline
    index       mcpplibs (an mcpp package: its mcpp.toml states its modules and features)
    add         mcpp add mcpplibs.cmdline@0.2.0
```

- The name is the full identity, as `mcpp add` takes it; `@<version>` asks
  about that version instead of the newest.
- An mcpp package states its modules and features in its own manifest; a
  package the index installs for other tools (a compiler, a C library's
  payload) has none, and is used through a plugin or a toolchain.
- In a project, the line `this project` gives the table, the version the
  manifest states and the one `mcpp.lock` holds.
- `--format json` prints the `mcpp.info` envelope.

## Reads, writes, network

Refreshes an index older than its time to live (network); `--offline` reads
what the home holds. Reads the project's `mcpp.toml` and `mcpp.lock` when run
in one; installs nothing.

## Refusals

- No index holds the identity: `mcpp search <word>` lists the names that hold
  the word.
- The version is not published: the message lists those that are.

## Waits

An index refresh waits for another run's; `--lock-wait` bounds it.

## Related

- `mcpp search` finds packages by keyword; this sheet shows one of them.
- `mcpp add` writes the dependency; `mcpp why deps` shows who requires it.
- `mcpp update` moves a locked version; `mcpp index list` names the indices.
