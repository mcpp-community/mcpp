---
name: mcpp-clean
description: Use when removing a project's build outputs, or only those no configuration still uses.
---

# mcpp clean

Removes `target/`, and the products a build program or a layout placed elsewhere.
With `--stale`, only what no recorded build still uses; with `--keep-latest`, every
configuration but the last one of each target and profile. Neither touches a
product in `target/<target>/<profile>/bin/`.

## Examples

```
mcpp clean
mcpp clean --stale
mcpp clean --keep-latest
mcpp clean --dry-run
mcpp clean --report
mcpp clean --older-than 12h
mcpp clean --bmi-cache
```

```
     Removed target/ (2 configurations, 412.3 MiB)
     Removed nothing: target/ does not exist
```

`--report` shows where `target/` holds its bytes and removes nothing.
`--bmi-cache` also empties the global build cache; `mcpp cache clean
--legacy` removes the unused cache of releases before it.

## Reads, writes, network

Reads the project's build records; writes nothing but deletions; no network.

## Refusals

Outside a project: `help: run it in a directory with mcpp.toml` (exit 2).

## Waits

A configuration another run is building is waited for, bounded by
`--lock-wait`.

## Related

- `mcpp cache` manages the cache every project shares.
- `mcpp build` writes the outputs again.
