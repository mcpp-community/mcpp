---
name: mcpp-write
description: Use when a build action must write a generated text file from lines and other files, writing only when the content differs.
---

# mcpp write

Writes the lines after `--`, then each `--append` file, to `-o PATH`; the
file is written only when its content differs. A tool for actions declared
with `${mcpp.self}`, which runs it on every platform without a shell.

## Examples

```
mcpp write -o target/gen/version.txt -- 2026.12.4.1
mcpp write -o target/gen/all.list --append a.list --append b.list -- header
```

Declare each `--append` file as an input of the action.

## Reads, writes, network

Reads the appended files and writes the destination; no network.

## Refusals

A file to append that cannot be read: the message names it; exit 1.

## Waits

None.

## Related

- `mcpp stage` copies a file from an action.
- `mcpp build` runs the actions that call it.
