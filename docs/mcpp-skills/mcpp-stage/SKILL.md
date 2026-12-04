---
name: mcpp-stage
description: Use when a build action must copy a file into place, writing only when its content differs.
---

# mcpp stage

Copies one file to `-o PATH`, creating the parent directory and writing only
when the content differs, so that what depends on the destination is not
rebuilt for an identical copy. A tool for actions: `build.ninja` and actions
declared with `${mcpp.self}` run it.

## Examples

```
mcpp stage assets/logo.png -o target/assets/logo.png
mcpp stage --list placements.tsv
mcpp stage big.bin -o out/big.bin --verify size
```

`--list FILE` places every `<source><TAB><destination>` line of FILE in one
process.

## Reads, writes, network

Reads the source and writes the destination; no network.

## Refusals

A missing source: the message names it; exit 1.

## Waits

None.

## Related

- `mcpp write` writes lines into a file from an action.
- `mcpp build` runs the actions that call it.
