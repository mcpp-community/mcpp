---
name: mcpp-toolchain
description: Use when installing, listing, selecting or removing the C++ toolchains mcpp builds with.
---

# mcpp toolchain

Manages the toolchains in mcpp's home: `list`, `install`, `default`,
`remove`.

## Examples

```
mcpp toolchain list
mcpp toolchain install gcc 16
mcpp toolchain install llvm 22
mcpp toolchain install llvm 22 --target x86_64-windows-gnu
mcpp toolchain default gcc@16.1.0
mcpp toolchain remove llvm@20.1.8
mcpp toolchain list --format json
```

A project pins its toolchain in `[toolchain]`; `--toolchain SPEC` on a build
uses one for that build.

## Reads, writes, network

Installs into the home (network); `list` reads it. `--system` maintains the
machine's system home.

## Refusals

- A version the index does not have: `mcpp toolchain list` and the message
  name those that exist.
- `[host-cannot-serve]`: no payload for this host and target.

## Waits

An install waits for another run's install into the home; `--lock-wait`
bounds it.

## Related

- `mcpp build --target <triple>` builds for a row it lists.
- `mcpp why toolchain` states which one a build took; `mcpp self doctor` checks them.
