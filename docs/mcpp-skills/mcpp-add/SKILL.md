---
name: mcpp-add
description: Use when adding a dependency, a test-only dependency or a build dependency to mcpp.toml.
---

# mcpp add

Writes a dependency into `mcpp.toml`, at an exact version.

## Examples

```
mcpp add mcpplibs.cmdline@0.2.0
mcpp add gtest@1.15.2 --dev
mcpp add mcpplibs.mplugin.cmdline@0.2.0 --build
```

The version is required and exact; `mcpp search <name>` lists the versions
published. `--dev` writes `[dev-dependencies]`
(tests only), `--build` writes `[build-dependencies]` (a build program or a
tool the build runs).

## Reads, writes, network

Reads the package index (refreshed when stale; network); writes `mcpp.toml`.
The next build resolves it and updates `mcpp.lock`.

## Refusals

- No version: `mcpp add <name>@<version>`.
- A version the index does not have for this platform: the message lists
  those it has.

## Waits

An index refresh waits for another run's; `--lock-wait` bounds it.
