---
name: mcpp-index
description: Use when listing, adding, refreshing or pinning the package indexes mcpp resolves dependencies from.
---

# mcpp index

Manages the package registries: `list`, `add`, `remove`, `update`,
`status`, `pin`, `unpin`.

## Examples

```
mcpp index list
mcpp index add team https://example.com/team/index.git
mcpp index update
mcpp index status
mcpp index pin team 1a2b3c4
mcpp index unpin team
mcpp index list --format json
```

A project states its own indexes in `[indices]` of `mcpp.toml`, as a git URL
or `{ path = "..." }`.

## Reads, writes, network

`update` and `add` clone or fetch (network); `pin` and `unpin` write
`mcpp.toml`; `status` reads only.

## Refusals

- `[index-location-named-twice]`: two entries name one directory.
- `E0006`: the index needs a newer mcpp; upgrade mcpp.

## Waits

A refresh waits for another run's; `--lock-wait` bounds it.

## Related

- `mcpp search` and `mcpp info` read the indices; `mcpp update` re-resolves against them.
- `mcpp xpkg parse` checks an entry; `mcpp publish` adds one to mcpp-index.
