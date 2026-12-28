---
name: mcpp-project
description: Use when laying out a C++23 module project, starting a workspace, or deciding where a program, a library, a test, a header or a macro goes.
---

# The layout and the style of a project

What to do where the user states nothing else. A project that has a layout keeps it.

## Directories

```text
mcpp.toml   src/              one program or one library
apps/<name>/                  a program, a member of the workspace
modules/<name>/               a library of modules, a member of the workspace
tests/unit/ e2e/ cts/ bench/  the tests; the directory is their kind (mtest)
build.mcpp                    a build program, only when mcpp.toml cannot say it
target/                       mcpp's; never committed
```

`mcpp new app` makes the first form, `mcpp new acme.net --template lib` a library. Two
programs, or a library two of them share, make a workspace:

```toml
[workspace]
members = ["apps/hello", "modules/net"]

[workspace.dependencies]
mcpplibs.mtest = "0.11.3"
```

A member takes a shared version with `mcpplibs.mtest.workspace = true` and a sibling with
`acme.net = { path = "../../modules/net" }`. The products of all members are in
`target/<target>/<profile>/bin/<member>/`.

## Modules

- `import std;` in place of the standard headers. A unit is `.cppm`; one file is one module:
  the exported interface first, then `module :private;` and the definitions.
- A module is named after its package and its place: `src/net/io.cppm` is `acme.net.io`.
- Export the least. Templates and `constexpr` functions carry their bodies in the interface;
  every other definition goes below `module :private;`, where an edit recompiles no importer.
- A header is included in one place only: the global module fragment (`module;` before
  `export module`) of the module that wraps it. Every other unit imports that module.
- An established library is imported from `mcpplibs.mwrap` (`mcpp info mcpplibs.mwrap
  --agent-skill-doc`) rather than wrapped again.

## Macros

| a macro for | is written as |
|---|---|
| a constant | `export inline constexpr` |
| a small expression | a `constexpr` function or a function template |
| choosing code by system or feature | `if constexpr`, or a source file under `[target.'cfg(...)'.build]` |
| a library's options | `defines` in its `mcpp.toml` |

A macro that must exist stays in a header of the unit that uses it.

## Tests

`mcpplibs.mtest`: no `main`; an object is a case and its type is its kind.

```cpp
import std;
import mcpplibs.mtest;
import acme.net.io;
using namespace mcpplibs::mtest;

UTest parse{"an address has a host and a port", [] {
    expect(eq(acme::net::parse("a:1").port, 1));
}};
```

A test imports the module it tests as a consumer does. `mcpp test unit` runs one program,
`mcpp test --case 'parse*'` the cases of a name, `mcpp test --guide` prints how the
framework's tests are written.

## Which key, which place

- What holds for the package is `[build]`; what holds for one system is
  `[target.'cfg(os = "windows")'.build]`; what a consumer may switch is `[features]`.
- A tool the project runs is `[xlings.workspace]` (`mcpp add xim:<name>`), not something the
  reader installs.

## Related

- `mcpp new` makes the project; `mcpp add` and `mcpp search` find libraries.
- `mcpp --agent-skill-doc plugins` when the build needs more than `mcpp.toml` says.
- `mcpp test`, and https://github.com/mcpp-community/mcpp/tree/main/docs chapters 07, 08, 13.
