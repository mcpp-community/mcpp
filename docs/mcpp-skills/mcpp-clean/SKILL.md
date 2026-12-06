---
name: mcpp-clean
description: Use when removing a project's build outputs, or only those no configuration still uses.
---

# mcpp clean

Removes `target/`. With `--stale`, only what no recorded build still uses.

## Examples

```
mcpp clean
mcpp clean --stale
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
