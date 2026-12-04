---
name: mcpp-why
description: Use when asking how mcpp resolved the target, toolchain, dependencies, features, flags or the source of a tool.
---

# mcpp why

Prepares the build without building and states how each decision was reached.

## Examples

```
mcpp why
mcpp why toolchain
mcpp why deps
mcpp why features
mcpp why flags main.cpp
mcpp why tool ninja
mcpp why toolchain --target x86_64-windows-gnu --format json
```

Topics: `target`, `toolchain`, `sysroot`, `runtime`, `deps`, `runners`,
`sources`, `tool`, `payload`, `build-programs`, `compat`, `flags`,
`platform`, `features`. Without a topic, all but `flags`, `platform` and
`features`.

## Reads, writes, network

Reads the project; resolving may install a toolchain or a dependency (the
home, the network) and run build programs. Writes nothing into the project.

## Refusals

The refusals a build would meet are reported as the answer, with their
reason tokens; `mcpp explain <token>` describes each.

## Waits

As a fetch: installs into the home; `--lock-wait` bounds it.

## Related

- `mcpp explain <token>` describes a refusal; `mcpp build -v` shows each step.
- `mcpp toolchain` changes the toolchain; `mcpp self env` shows the home.
- `mcpp --agent-skill-doc`: what to do when a decision contradicts the documentation.
