---
name: mcpp-publish
description: Use when publishing the package, or every workspace member, to its index.
---

# mcpp publish

Archives the package, writes its descriptor and publishes it to the default
registry; `--dry-run` prints the descriptor only.

## Examples

```
mcpp publish --dry-run
mcpp publish
mcpp publish --tag "{name}-v{version}"
mcpp publish --workspace --exclude bench
```

## Reads, writes, network

Reads the project and its git state; writes the archive and the descriptor;
uploads (network). A tree with uncommitted changes is refused unless
`--allow-dirty`.

## Refusals

- `[build-program-unpublished-input]`: the build program reads a file the
  archive does not carry; include it in the package or stop reading it.
- `[agent-skill-doc-unpublished]`: the file `[package] agent_skill_doc`
  names is missing or not committed; write and commit it.
- Uncommitted changes: commit them, or `--allow-dirty`.

## Waits

None of its own.

## Related

- `mcpp pack` and `mcpp emit xpkg --package` publish binaries instead.
- `mcpp xpkg parse` checks the entry; `mcpp index` names the indices.
