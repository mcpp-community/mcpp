---
name: mcpp-search
description: Use when looking for a package in the configured indexes, its versions and features.
---

# mcpp search

Searches the configured package indexes by keyword.

## Examples

```
mcpp search cmdline
mcpp search opencv --all-versions
mcpp search json --format json
```

`--format json` prints the `mcpp.search` envelope: every version, licenses,
repository and features.

## Reads, writes, network

Refreshes an index older than its time to live (network); `--offline` reads
what the home holds. Needs no project.

## Refusals

None of its own; an index that cannot be refreshed is reported and the local
copy is read.

## Waits

An index refresh waits for another run's; `--lock-wait` bounds it.

## Related

- `mcpp info` shows one package in depth; `mcpp add` writes it.
- `mcpp index list` names the indices searched.
