---
name: mcpp-self
description: Use when inspecting or maintaining mcpp itself - its home, health, configuration, shell completion and version.
---

# mcpp self

About mcpp itself: `init`, `doctor`, `env`, `config`, `version`,
`completion`, `explain`, `store`.

## Examples

```
mcpp self doctor
mcpp self env
mcpp self env --format json
mcpp self env --target x86_64-linux-musl
mcpp self init --home /data/mcpp
mcpp self config --mirror CN
mcpp self config --keep-days 7
mcpp self completion bash
mcpp self store dedupe
```

`self env` prints the home, the toolchains and the configuration; with
`--target`, one configuration as a build would prepare it.
`self completion` writes the shell's completion script into the home and
prints the line that loads it.

## Reads, writes, network

`init` and `config` write the home; `doctor` and `env` read it; `--system`
maintains the machine's system home. Needs no project.

## Refusals

`self init --home` on a path that cannot be written: the message names the
path. `self doctor` reports problems and their remedies; it refuses nothing.

## Waits

`init` waits for another run's install into the home; `--lock-wait` bounds
it.
