---
name: mcpp-remove
description: Use when removing a dependency from mcpp.toml.
---

# mcpp remove

Removes a dependency from `mcpp.toml`.

## Examples

```
mcpp remove mcpplibs.cmdline
mcpp remove gtest --dev
mcpp remove mcpplibs.mplugin.cmdline --build
```

## Reads, writes, network

Writes `mcpp.toml`; no network. The next build rewrites `mcpp.lock`.

## Refusals

A name the manifest does not list in that table: the message says which
tables were read.

## Waits

None.

## Related

- `mcpp add` writes a dependency; `mcpp update` moves the lock.
- `mcpp why deps` shows whether another package still requires it.
