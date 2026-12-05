---
name: mcpp-fetch
description: Use when putting everything a build needs into the home before going offline, or moving it to a machine without network.
---

# mcpp fetch

Puts what the project's build needs in the home: the toolchain, the standard
library module's inputs, every dependency and the index snapshot. Builds
nothing.

## Examples

```
mcpp fetch
mcpp fetch --target x86_64-linux-musl --target aarch64-linux-musl
mcpp fetch --to bundle/
mcpp fetch --from bundle/
mcpp build --offline
```

`--to DIR` then writes what the build uses into DIR; `--from DIR` first takes
such a directory into the home, on a machine without network.

## Reads, writes, network

- Reads the project and `mcpp.lock`; writes the home (and DIR with `--to`).
- Downloads what the home lacks; with `--from` and `--offline` it does not.

## Refusals

- `[bundle-older-than-lock]`: the bundle lacks a version `mcpp.lock` records;
  write it again with `mcpp fetch --to` from the current lock.
- `[offline-download-required]`, `[artifact-unavailable-offline]`: offline,
  and neither the home nor the named directories hold an archive.

## Waits

Installs into the home wait for one another; `--lock-wait` bounds the wait.

## Related

- `mcpp build --offline` builds from what it fetched.
- `mcpp cache` and `mcpp clean` manage what it keeps; `mcpp update` moves the lock.
