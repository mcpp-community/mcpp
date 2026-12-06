---
name: mcpp-info
description: Use when deciding whether and how to depend on one package - its versions, systems, license, kind, modules, features and dependencies, what the project states of it - and to read the usage its author wrote.
---

# mcpp info

Shows one package of the indices as a card, and prints the sheet its author
wrote for agents. The name is the one `mcpp search` prints.

## Examples

```
mcpp info mcpplibs.cmdline
mcpp info xim:fx
mcpp info mcpplibs.cmdline --agent-skill-doc
mcpp info mcpplibs.cmdline --fetch
mcpp info compat.gtest@1.15.2 --format json
```

- The card's rows come from three places. The descriptor (always): versions,
  systems, license, repository, index, the `add` line. The manifest: kind,
  features, dependencies. The payload's files: modules, templates, the sheet.
- Nothing is fetched by default. When the payload is in the home (a project's
  built dependency, a package fetched before) the card is whole; otherwise the
  last line, `tip:`, says what `--fetch` adds. `--fetch` downloads that one
  package (no dependency of it, no build) and shows the whole card.
- The version: `@<version>`, else the one the project's `mcpp.lock` holds,
  else the newest. When the home holds only another version, its rows are
  shown and marked `from <version>, the version this home holds`.
- A provider's package (`xim:fx`) has the descriptor's rows only; `--fetch`
  fetches nothing for it.

## The package's own sheet

`mcpp info <package> --agent-skill-doc` prints what the package states in
`[package] agent_skill_doc` (whole), else the first 100 lines of its
`README.md`; `--lines <n|all>` changes the count. A header names the package,
the file and the lines; the text is the author's, not mcpp's. The payload is
fetched when the home does not hold it; offline, a version the home holds is
printed and named, and none is exit 5. Without a package, this prints the
sheet of `info`.

## Reads, writes, network

Refreshes a stale index (network), or reads the local one and says how old it
is. The card fetches nothing unless `--fetch`; the package's sheet fetches the
one package it needs (`network`, `write-global-cache`; `--offline` refuses).
Reads the project's `mcpp.toml` and `mcpp.lock` when run in one.

## Refusals

- No index holds the name: `mcpp search <word>` lists those that hold it.
- The version is not published: the message lists those that are.
- `--fetch` or the sheet offline with nothing in the home, or a home with no
  index offline: exit 5.
- A provider's package, or a package with no sheet: exit 1, with its
  repository.

## Waits

An index refresh or a fetch waits for another run's; `--lock-wait` bounds it.

## Related

- `mcpp search` finds packages by keyword; this sheet shows one of them.
- `mcpp add` writes the dependency; `mcpp why deps` shows who requires it.
- `mcpp update` moves a locked version; `mcpp index list` names the indices.
