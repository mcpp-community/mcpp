---
name: mcpp-add
description: Use when adding a dependency (a library, a test-only one, a build plugin) or a tool or runtime of the project environment to mcpp.toml.
---

# mcpp add

Writes a package into `mcpp.toml` at an exact version. An mcpp package
(`namespace.name`) goes to a dependency table as a dotted key, in name order;
a provider's package (`xim:name`) goes to `[xlings.workspace]`.

## Examples

```
mcpp add mcpplibs.cmdline
mcpp add compat.gtest@1.15.2 --dev
mcpp add xim:fx@39.2.0 --when run
mcpp add mcpp.plugins@0.27.0 --build
```

```toml
[dependencies]
mcpplibs.cmdline = "0.3.0"

[dev-dependencies]
compat.gtest = "1.15.2"

[xlings.workspace]
"xim:fx" = { version = "39.2.0", when = "run" }
```

- Without `@<version>`, the newest the index publishes for this system is
  written, exactly. The result line names it:
  `Added mcpplibs.cmdline 0.3.0 to [dependencies]`.
- `--dev`: `[dev-dependencies]`, compiled for tests only. `--build`:
  `[build-dependencies]`, for the build program (a plugin, a host tool).
- `{ version = "1.83.0", try-prebuilt = true }`, written by hand, takes the
  library and what it needs built where the index names a package that serves
  the build, else from source; the build says which (docs/05). The line
  `Source <name>  it needs libstdc++ >=16, this build has 15` names what a
  prebuilt package lacks here: a toolchain of that version or later takes it,
  and with this one the library is compiled, with the same result.
- A table written as `[dependencies.<namespace>]` keeps its form. A package
  beside another of its namespace (`a.b` and `a.b.c`) is written with the
  shorter key quoted: `"a.b" = "1.0"` (docs/05).

## Tools and runtimes

`mcpp add xim:<name>[@<version>]` puts a tool or a runtime in the project
environment: the project's build programs, tests and `mcpp run` find it on
`PATH`. `--when` states the verbs that need it, as the key `when` does:

| written | means |
|---|---|
| `"xim:fx" = "39.2.0"` | every build installs it |
| `{ version = "39.2.0", when = "run" }` | `mcpp run` and `mcpp test` install it |
| `{ version = "39.2.0", when = "dev" }` | only when this package is the root |

`[xlings] subos = "<name>"` makes the environment the project's own. An entry
for one target (`[target.<triple>.xlings.workspace]`) is written by hand;
docs/23 states the rest. A library takes `--dev` and `--build`, a tool
`--when`; each refuses the other's.

## Reads, writes, network

Reads the index to check the name. Without a version, refreshes a stale
index to take the newest version (network); offline it reads the local index
and says how old it is. Writes `mcpp.toml`; the next build resolves it and
updates `mcpp.lock`.

## Refusals

- A name no index has: the message lists the names tried.
- A version the index does not publish: the message lists those it does.
- `--when` for a library, `--dev` or `--build` for a tool: a usage error.

## Waits

An index refresh waits for another run's; `--lock-wait` bounds it.

## Related

- `mcpp search` finds a package by keyword; `mcpp info` shows one.
- `mcpp info <package> --agent-skill-doc` prints its usage, by its author.
- `mcpp remove` takes it out; `mcpp update` moves the lock.
- `mcpp build` resolves and builds it; `mcpp why deps` states who needs what.
