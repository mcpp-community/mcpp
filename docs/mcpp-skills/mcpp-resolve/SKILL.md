---
name: mcpp-resolve
description: Use when re-resolving the build plan and printing what it resolved to.
---

# mcpp resolve

Re-resolves the build plan and, with `--explain`, prints the resolved
toolchain, runtime, dependencies and runners: the same answer as `mcpp why`.

## Examples

```
mcpp resolve --explain
```

## Reads, writes, network

As `mcpp why`: reads the project, may install into the home and use the
network; builds nothing.

## Refusals

As `mcpp why`.

## Waits

As `mcpp why`; `--lock-wait` bounds it.

## Related

- `mcpp update` rewrites the lock; `mcpp fetch` downloads what it names.
- `mcpp why deps` states who requires what.
