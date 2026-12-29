---
name: mcpp-cache
description: Use when inspecting or reclaiming the global build cache of mcpp's home.
---

# mcpp cache

The global build cache holds built dependencies, compiled units, standard
library modules and host tools, shared by every project of the home. It needs no
care: a build removes, at most every three hours, what 30 days did not use and, over
50 GiB, what was used least recently (`mcpp self config --cache-max-size 20GiB`, or
`--cache-unused-days`; 0 is no limit).

## Examples

```
mcpp cache dir
mcpp cache stats
mcpp cache list
mcpp cache info mcpplibs.cmdline
mcpp cache gc
mcpp cache gc --max-size 5GiB
mcpp cache prune --older-than 30d
mcpp cache clean --all
mcpp cache verify
```

## Reads, writes, network

Reads and deletes in the home; no network; needs no project. An entry that
is removed is rebuilt by the next build that needs it.

## Refusals

None of their own (`gc` alone applies the limits above at once); `verify` lists entries whose files are missing (`E0005`).

## Waits

An entry a running build uses is waited for; `--lock-wait` bounds it.

## Related

- `mcpp clean` removes a project's outputs; `mcpp fetch` fills the home.
- `mcpp self doctor` checks the home.
