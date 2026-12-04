---
name: mcpp-emit
description: Use when generating a document about the project (xpkg descriptor, SBOM, build database) or about mcpp (its surface).
---

# mcpp emit

Writes a document: `xpkg` (the package's index descriptor), `sbom` (a
CycloneDX bill of materials of the recorded resolution), `build-database`
(the build plan for an IDE) or `surface` (mcpp's commands, flags, keys and
reason tokens).

## Examples

```
mcpp emit xpkg -V 0.2.0 -o cmdline.lua
mcpp emit sbom -o sbom.json
mcpp emit build-database --format json
mcpp emit build-database --spec compile-commands -o compile_commands.json
mcpp emit surface
```

## Reads, writes, network

Writes standard output or `-o FILE`. `build-database` plans as a build does
(home, network, build programs) and writes nothing into the project.

## Refusals

`build-database` reports a plan that cannot be made as diagnostics
(`MCPP_BUILD_DATABASE_*`); `mcpp explain <code>` describes each.

## Waits

`build-database` as a fetch; `--lock-wait` bounds it.

## Related

- `mcpp pack` writes the packages an entry describes; `mcpp xpkg parse` checks it.
- `mcpp publish` sends a source package's entry to mcpp-index.
