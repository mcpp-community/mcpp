---
name: mcpp-plugins
description: Use when a build needs more than mcpp.toml states - generated code, another compiler, a CMake or vcpkg library, a package format, the products in another place - and when writing a build program or a build plugin.
---

# Build programs and plugins

A `build.mcpp` beside `mcpp.toml` is a C++ program the build runs first. It states what the
build does; mcpp does it. A plugin is a module a build program imports.

## First, the plugins there are

`mcpp.plugins`, one feature for each member (https://github.com/mcpp-community/mcpp-plugins):

| family | for |
|---|---|
| `rules-*` | sources mcpp's compiler does not compile: CUDA, SYCL, SPIR-V, Slang, Qt, Swift, Python bindings |
| `deps-*` | a library from CMake, vcpkg or an archive |
| `dist-*` | `mcpp pack --pkg-format` appimage, deb, rpm, msi, apk, app bundle, web |
| `tools-*` | a file embedded in the program, a code island, a step of several commands |
| `layout-*` | the products where Cargo or xmake put them |

```toml
[build-dependencies]
mcpp.plugins = { version = "0.33.0", features = ["rules-spirv"] }
```

Many need nothing else: the feature is enough where the project has the sources it compiles,
and a `layout-*` always is. With a `build.mcpp`, the project calls the member itself:

```cpp
import std;
import mcpp;
import mcpp.rules.spirv;

int main() {
    mcpp::rules::spirv::options opt;
    opt.includes = { "shaders" };
    return mcpp::rules::spirv::compile(opt) ? 0 : 1;
}
```

## What a build program says

```cpp
import std;
import mcpp;

int main() {
    const auto out = std::string(mcpp::out_dir()) + "/api.cpp";
    mcpp::action gen;                    // a step of the graph, run when its input changed
    gen.id = "api";
    gen.cwd(".").arg(mcpp::dep_bin("acme.idl", "idlc")).arg("schema/api.json").arg(out.c_str())
       .input("schema/api.json").output(out.c_str()).submit();
    mcpp::define("HAS_API");
}
```

- It plans and does not build: work is an `mcpp::action` with its inputs and outputs, so it is
  incremental and parallel.
- `import std; import mcpp;`, no header, no printed `mcpp:` line; paths are relative to the
  package, those among a command's arguments to its `cwd`, and generated files go under
  `mcpp::out_dir()`.
- A tool comes from a dependency (`mcpp::dep_bin`) or from the project environment
  (`mcpp add xim:<name>`), never from what this machine happens to have.
- `mcpp::place_products("out/bin")` puts the products in one more directory.

## When to write a plugin

When two projects would write the same `build.mcpp`. A plugin is a package: a module that
takes `options`, a feature with `rule_module`, and a project under `tests/`. Its module is
named `mcpp.<your namespace>.<name>`. A mechanism, not a policy: no version, path or library a
project could want to choose.

A new capability of mcpp starts as a plugin too. Where a plugin cannot do it, what is missing is
an interface of the engine, and that is what an issue asks for.

## When something is wrong

`mcpp why build-programs` shows the programs and what they import; `mcpp build -v` their
lines; `mcpp why sources` where each tool came from.

## Related

- `mcpp add --build mcpp.plugins` adds the entry; `mcpp info <package> --agent-skill-doc`
  prints a plugin's own sheet; `mcpp pack` uses the `dist-*` members.
- https://github.com/mcpp-community/mcpp/tree/main/docs chapters 30 (every directive) and 31
  (writing a plugin).
