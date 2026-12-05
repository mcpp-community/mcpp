---
name: mcpp-xpkg
description: Use when validating an xpkg descriptor (a package index entry) the way mcpp's resolver reads it.
---

# mcpp xpkg

`mcpp xpkg parse <file.lua>` reads a descriptor's `mcpp` segment exactly as
the resolver does; unknown keys are errors.

## Examples

```
mcpp xpkg parse pkgs/c/cmdline.lua
mcpp xpkg parse pkgs/c/cmdline.lua --all-os
mcpp xpkg parse pkgs/c/cmdline.lua --format json
```

`--all-os` validates every platform's section, not only this host's.

## Reads, writes, network

Reads the file; writes nothing; no network; needs no project.

## Refusals

A key the resolver does not know, a version table it cannot read, or a
platform that refers to one `xpm` has no table for: the message names the key
and the line. Exit 1 with the document when `--format json` is asked for.

## Waits

None.

## Related

- `mcpp emit xpkg` writes an entry; `mcpp publish` sends one to mcpp-index.
- `mcpp index` manages the indices an entry lives in.
