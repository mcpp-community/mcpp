---
name: mcpp-new
description: Use when creating a new mcpp project, a library, or a project from a package's template.
---

# mcpp new

Creates a project directory: `mcpp.toml`, `src/main.cpp` (or a module for a
library), `tests/test_smoke.cpp`, `.gitignore` and a git repository.

## Examples

```
mcpp new hello
mcpp new mathlib --template lib
mcpp new vision --template mcpplibs.mwrap.opencv@5.0.0.1
mcpp new --list-templates mcpplibs.mwrap.opencv@5.0.0.1
mcpp new tool --vcs none
```

A template is `bin` (default), `lib`, `platform`, or a package's own:
`[namespace.]name[@version][:template]`; the template name may be left out
when the package has one.

## Reads, writes, network

- Writes only the new directory. A package template is fetched from the
  package index (network; `--offline` uses what the home holds).
- The repository: `--vcs git` (default) or `--vcs none`; `config.toml`
  `[new] vcs` states the machine's default. Inside another repository or
  project, no repository is made unless one is stated.

## Refusals

- The directory exists and is not empty: choose another name.
- `[vcs-unavailable]`: git was asked for and cannot run; install git or pass
  `--vcs none`.
- A template a package does not have: `--list-templates <pkg>` lists them.

## Waits

None of its own; a package template waits as a fetch does (`--lock-wait`).

## Related

- `mcpp build`, `mcpp run`, `mcpp test`: the daily loop in the new project.
- `mcpp add` adds a library; `mcpp info` shows one before adding it.
- `mcpp new --list-templates` lists the templates the indices offer.
