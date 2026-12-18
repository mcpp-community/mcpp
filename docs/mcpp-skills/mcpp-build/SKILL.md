---
name: mcpp-build
description: Use when compiling the project in the current directory, for the host or another target, with a profile, features or a toolchain.
---

# mcpp build

Builds the project whose `mcpp.toml` is in the current directory or the
nearest parent: its programs, libraries and the modules they import. Outputs
go under `target/<triple>/<fingerprint>/`.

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
mcpp build --message-format json
```

The build program (`build.mcpp`) finds the project environment's tools
(`[xlings.workspace]`, `mcpp add xim:<name>`) on `PATH`.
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

## Build programs and plugins

A `build.mcpp` beside `mcpp.toml` is a C++ program the build runs first. It is
written with `import mcpp;` (the engine's interface, which matches the mcpp that
runs it) and `import std;` (the standard library module the build already has):
no `#include` of a standard header and no hand-printed `mcpp:` line. A plugin is a library it
imports: the official ones are `mcpp.plugins`, one member per feature
(https://github.com/mcpp-community/mcpp-plugins).

```toml
[build-dependencies]
mcpp.plugins = { version = "0.27.0", features = ["rules-spirv"] }
```

```cpp
import mcpp;
import std;
import mcpp.rules.spirv;
int main() {
    mcpp::cxxflag("-DUSE_SIMD");
    mcpp::rerun_if_changed("config/simd.txt");
    mcpp::rules::spirv::options opt;
    opt.includes = { "shaders" };
    return mcpp::rules::spirv::compile(opt) ? 0 : 1;
}
```

Families: `rules-*` compile what the compiler does not (CUDA, SPIR-V, Qt),
`deps-*` bring CMake, vcpkg and archive packages, `dist-*` package the
outputs, `tools-*` embed files and run steps. A library another build system
installed is declared with `mcpp::cps_package`. docs/30-build-mcpp.md states
every directive.

## Related

- `mcpp run` and `mcpp test` build first; `mcpp fetch` downloads without building.
- `mcpp why toolchain|deps|flags` states a decision; `mcpp explain <token>` a refusal.
- `mcpp toolchain list` lists the targets this host serves; `mcpp clean` and `mcpp cache` manage the outputs.
- `mcpp add --build` adds a plugin; `mcpp --agent-skill-doc`, when mcpp itself seems wrong.
