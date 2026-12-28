---
name: mcpp-build
description: Use when compiling the project in the current directory, for the host or another target, with a profile, features or a toolchain.
---

# mcpp build

Builds the project whose `mcpp.toml` is in the current directory or the
nearest parent: its programs, libraries and the modules they import. They stand
in `target/<target>/<profile>/bin/`, for this machine too: the path to write in a
script, which a change of flags or of compiler does not move. `Finished` names it,
and a build that fails leaves the last good files there. `target/.build/` is
mcpp's own.

## Examples

```
mcpp build
mcpp build --release
mcpp build --target x86_64-linux-musl --static
mcpp build --toolchain llvm@22.1.8
mcpp build --features simd,cli/color
mcpp build -p core --jobs 8
mcpp build --workspace --exclude bench
mcpp build --configure-only
mcpp build --reproducibility strict --release
mcpp build --message-format json
```

The build program (`build.mcpp`) finds the project environment's tools
(`[xlings.workspace]`, `mcpp add xim:<name>`) on `PATH`.
`--reproducibility strict` accepts only the ecosystem's packages at the versions of
`mcpp.lock`, for a release; `relaxed` keeps the last configuration alone, for a
small disk; `[build] reproducibility` states either for the project.
`--configure-only` writes `compile_commands.json` and builds nothing.
`--message-format json` streams NDJSON events and ends with the `mcpp.build`
envelope.

## Reads, writes, network

- Reads the project and `mcpp.lock`; writes `target/` and the lock.
- Writes the home: toolchains, dependencies, the build cache.
- Downloads what the plan lacks; `--offline` refuses instead, and
  `mcpp fetch` puts it in the home beforehand.
- Runs the build programs (`build.mcpp`) of the project and its dependencies.

## Refusals

- `[offline-download-required]`: offline and the plan needs a download.
- `[unknown-target]`, `[os-mismatch]`: the `--target` spelling; see
  `mcpp toolchain list` for the targets this host serves.
- `[layer-requirement]`, `[layer-cycle]`, `[package-cycle]`: the graph;
  `mcpp why deps` shows who requires what.
- `[compiler-requirement-conflict]`: packages need another compiler;
  `mcpp why toolchain`.
- Compiler errors are printed as the compiler wrote them, exit 1.

`mcpp explain <token>` describes any of them.

## Waits

Runs that select the same members of a workspace, or build one package,
take turns on its build directory; a second run waits, as it waits for an
install in the home. Runs that select different members of a workspace build
at once. `--lock-wait` bounds the wait.

## Related

- `mcpp run` and `mcpp test` build first; `mcpp fetch` downloads without building.
- `mcpp why toolchain|deps|flags` states a decision; `mcpp explain <token>` a refusal.
- `mcpp toolchain list` lists the targets this host serves; `mcpp clean` and `mcpp cache` manage the outputs.
- `mcpp --agent-skill-doc plugins`, when the build needs more than `mcpp.toml` states;
  `mcpp --agent-skill-doc`, when mcpp itself seems wrong.
