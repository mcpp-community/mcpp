---
name: mcpp-update
description: Use when re-resolving dependencies to newer allowed versions and rewriting mcpp.lock.
---

# mcpp update

Re-resolves the dependencies within what `mcpp.toml` allows and rewrites
`mcpp.lock`; with a name, that package alone.

## Examples

```
mcpp update
mcpp update mcpplibs.cmdline
```

## Reads, writes, network

Refreshes the package indexes (network) and writes `mcpp.lock`.
`--locked` (or `MCPP_LOCKED=1`) on other commands refuses instead of
changing the lock.

## Refusals

- `E0003`: no published version satisfies a constraint; loosen it in
  `mcpp.toml`.
- `[package-cycle]`: the graph has a cycle; the message names its edges.

## Waits

An index refresh waits for another run's; `--lock-wait` bounds it.

## Related

- `mcpp add` changes a stated version; `mcpp resolve` resolves without building.
- `mcpp index update` refreshes the indices; `mcpp info` shows what is published.
