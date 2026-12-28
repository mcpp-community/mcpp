---
name: mcpp-cache
description: Use when inspecting or reclaiming the global build cache of mcpp's home.
---

# mcpp cache

The global build cache holds built dependencies, standard library modules
and host tools, shared by every project of the home.

## Examples

```
mcpp cache dir
mcpp cache list
mcpp cache list --sort size --kind pkg
mcpp cache info mcpplibs.cmdline
mcpp cache stats --top 20
mcpp cache explain mcpplibs.cmdline
mcpp cache dedup --dry-run
mcpp cache compress --older-than 14d --dry-run
mcpp cache gc --max-size 5GiB
mcpp cache gc --older-than 30d --dry-run
mcpp cache prune --older-than 30d
mcpp cache clean --all
mcpp cache verify
```

Identical payload bytes are stored once under `build-cache/v1/blobs/` and linked
into the entries that hold them. After a build, entries unused for
`[cache] unused_days` or above the `[cache] max_size` watermarks are collected
(defaults `"20GiB"`, `0.90`, `0.80`). `max_size = "Infinity"` sets no size budget;
`max_size = "None"` disables the build cache for the home; other values are refused. Cold package and unit payloads can be
zstd-compressed by `mcpp cache compress` or with `[cache] compress = true`
(off by default); a hit expands them before use.

## Reads, writes, network

Reads and deletes in the home; no network; needs no project. An entry that
is removed is rebuilt by the next build that needs it.

## Refusals

None of their own; `verify` lists entries whose files are missing (`E0005`).

## Waits

An entry a running build uses is waited for; `--lock-wait` bounds it.

## Related

- `mcpp clean` removes a project's outputs; `mcpp fetch` fills the home.
- `mcpp self doctor` checks the home.
