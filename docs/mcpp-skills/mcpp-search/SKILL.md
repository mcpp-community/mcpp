---
name: mcpp-search
description: Use when looking for a package in the indices - a library to depend on, or a tool or runtime for the project environment.
---

# mcpp search

Lists the packages of the indices whose name or description holds a word, one
line each: the name to copy, the newest version, the description.

## Examples

```
mcpp search cmdline
mcpp search json --format json
mcpp search opencv --all-versions
```

```
Libraries (2):
  nlohmann.json   3.12.0   JSON for Modern C++, exposed as C++23 module nlohmann.json
  compat.cjson    1.7.19   Ultralightweight JSON parser in ANSI C

Tools and runtimes (1):
  xim:fx          39.2.0   Terminal JSON viewer & processor
```

Libraries come first, then tools and runtimes; within each, the name that is
the word, then names that begin with it, hold it, and description matches.
The last line (`tip:`) says where to go next. `--format json` prints the
`mcpp.search` envelope: every version, `identity` and `kind` of each.

## Kinds of package

| spelling | what it is | how it is used |
|---|---|---|
| `mcpplibs.<name>` | a C++23 module library of the community | `mcpp add`, `import` |
| `mcpplibs.mwrap`, `mcpplibs.mwrap.<lib>` | an established C or C++ library as modules | `mcpp add`, `import`; read its own sheet |
| `compat.<name>` | a C or C++ library built from upstream, used by header | `mcpp add`, `#include` |
| another namespace | a package its owner publishes | `mcpp add` |
| `<index>:<name>` (`xim:`) | a tool, a runtime, a sysroot, a toolchain; not a library | `mcpp add` writes `[xlings.workspace]`; a toolchain: `mcpp toolchain install` |

## Reads, writes, network

Refreshes an index older than its time to live (network); offline, or when it
cannot be reached, reads the local index and says when it was refreshed.
Fetches no package. Needs no project.

## Refusals

No match: `help: mcpp index update refreshes the indices`. A home with no
index: exit 5 offline (run once without `--offline`), 1 when the network fails.

## Waits

An index refresh waits for another run's; `--lock-wait` bounds it.

## Related

- `mcpp info` shows one package; `mcpp add` writes it.
- `mcpp index list` names the indices searched.
