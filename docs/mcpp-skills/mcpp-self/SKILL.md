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
mcpp self config
mcpp self config --format json
mcpp self config --mirror CN
mcpp self config --keep-days 7
mcpp self completion bash
mcpp self store dedupe
mcpp self update
```

`self env` prints the home, the toolchains and the configuration; with
`--target`, one configuration as a build would prepare it. `self config`
prints mcpp's keys and the provider they choose (`mcpp.config` as JSON).
`self completion` writes the shell's completion script into the home and
prints the line that loads it.
`self update` updates an mcpp xlings installed, with that xlings
(`xlings update mcpp -y`, after `xlings self update` where that xlings is one
before 2026.12.23.1); another channel's mcpp is refused, naming the
channel, and without an xlings the message gives the host's installer.

## Reads, writes, network

`init` and `config` write the home; `doctor` and `env` read it; `update`
downloads through xlings; `--system`
maintains the machine's system home. Needs no project. `doctor` checks the
network in one line; a network problem in any command is one warning that names
`mcpp self config --mirror <CN|GLOBAL>` and the mirror in effect. In a home that
reuses the machine's xlings, a change of the mirror asks first; `-y` confirms it.

## Refusals

`self init --home` on a path that cannot be written: the message names the
path. `self config --mirror` on a reused xlings, without a terminal and without
`-y`: `provider-not-owned`. `self doctor` reports problems and their remedies; it refuses nothing.

## Waits

`init` waits for another run's install into the home; `--lock-wait` bounds
it.

## Related

- `mcpp toolchain` manages toolchains; `mcpp cache` the build cache.
- `mcpp version` prints the version; `mcpp explain` describes a code.
- `mcpp --agent-skill-doc`: what to do when mcpp itself seems wrong.
