---
name: mcpp-version
description: Use when reading which mcpp release is running.
---

# mcpp version

Prints `mcpp <version>`, as `mcpp --version` does.

## Examples

```
mcpp version
mcpp --version
```

The version is the release's date and a sequence number, `2026.12.4.1`.
`mcpp self env --format json` carries it with the protocol and features a
client gates on.

## Reads, writes, network

Nothing.

## Refusals

None.

## Waits

None.
