# 14 — The Common Package Specification

**English** | [简体中文](zh/14-cps.md)

**Reader:** a publisher whose library is used by CMake, and an author whose
build uses a library CMake installed.

**The question this chapter answers:** what mcpp writes and reads in the Common
Package Specification (CPS, version 0.15.0), and what each direction means for
a build.

**Not here:** the library package itself, which is
[12 — Distributing a Prebuilt Library](12-binary-distribution.md), and build
programs in general, which are [30 — build.mcpp](30-build-mcpp.md).

## Position

mcpp's own description of a package is its manifest and `mcpp-package.json`;
its dependency graph holds mcpp packages. CPS is a compatibility at two
boundaries and changes neither:

| Direction | Behaviour | Chapter |
|---|---|---|
| out | `mcpp pack` writes a `.cps` for each leg of a library package, from the facts it writes the `.pc` from | [12](12-binary-distribution.md) |
| in | a build program declares a package another build system installed, and the build receives what the package's `.cps` states as the directives a program would write | [30](30-build-mcpp.md) |

A package read through CPS is not a node of the dependency graph: it is not
locked, not resolved by an index and not visible to the declaring package's
consumers' compiles, as a package a `deps-cmake` or `deps-vcpkg` plugin maps is
not.

## Out: a library package's `.cps`

Each leg of a library package with a header interface carries
`lib/<triple>/cps/<identity>/<identity>.cps` beside its
`lib/<triple>/pkgconfig/<identity>.pc`:

```json
{
  "cps_version": "0.15.0",
  "name": "mathkit",
  "version": "0.1.0",
  "version_schema": "simple",
  "compat_version": "0.1.0",
  "cps_path": "@prefix@/lib/x86_64-linux-gnu/cps/mathkit",
  "platform": { "isa": "x86_64", "kernel": "linux",
                "c_runtime_vendor": "gnu", "cpp_runtime_vendor": "gnu" },
  "x_mcpp_abi": "x86_64-linux-gnu-gcc16-libstdcxx16-c++23",
  "default_components": ["mathkit"],
  "components": {
    "mathkit": {
      "type": "archive",
      "location": "@prefix@/lib/x86_64-linux-gnu/libmathkit.a",
      "includes": ["@prefix@/include"],
      "link_libraries": ["m"],
      "link_languages": ["cpp"]
    }
  }
}
```

| Field | Source |
|---|---|
| `name` | the package's identity, `<namespace>.<name>` with a namespace |
| `compat_version` | the oldest version the package is compatible with: `<major>.0.0`, or `0.<minor>.0` below 1 |
| `platform` | the leg's triple and C++ standard library, in CPS's words |
| the component | named after the package; `archive` for a static library, `dylib` for a shared one, with the import library as `link_location` on PE |
| `link_libraries` | the `-l` words of the package's `ldflags` |
| `link_languages` | `cpp` for an archive that holds C++ objects |
| `requires` | each dependency, by its identity, with the lowest version its requirement admits; a component requires `<dependency>:<name>`, and a `private` dependency of a static library is a `link_requires` |

A package has no public macros, so the file states no `definitions`. Each leg
has its own directory: CMake does not compare `platform`, so a leg is selected
by where the file is. CMake 4.3 and later finds it with the leg's directory as
a prefix:

```cmake
find_package(mathkit REQUIRED)            # CMAKE_PREFIX_PATH=<package>/lib/x86_64-linux-gnu
target_link_libraries(app mathkit::mathkit)
```

On a multiarch host whose library architecture is the triple, the package's
root is the prefix. `[pack] descriptions` selects the descriptions written:

```toml
[pack]
descriptions = ["pkg-config", "cps"]    # the default; ["pkg-config"], ["cps"] or [] for fewer
```

A package that publishes only module interfaces writes neither description
(`pack/no-header-interface`): CMake does not import C++ modules through CPS.
An index entry `mcpp emit xpkg --package` writes gives the `.cps` the
package's absolute `prefix` and places it into the environment's
`usr/lib/cps/<identity>/` (`relocate_cps`, `declare_cps` of
`xim.pkgindex.sysroot`), so CMake in that environment finds it with the
environment's `usr/` as a prefix.

## In: `mcpp::cps_package`

A build program declares a package by its CPS description (protocol 22):

```cpp
import mcpp;
int main() {
    mcpp::cps_package imaging;
    imaging.name = "Imaging";
    imaging.prefix("third_party/prefix");    // relative to the package root, or absolute
    imaging.component("image");               // none: the package's default components
    imaging.submit();
}
```

| Field | Meaning |
|---|---|
| `name` | the package's CPS name |
| `prefix(dir)` | an installation prefix, searched in the order given |
| `component(c)` | a component the build uses; with none, the package's `default_components` |
| `version` | the version requested: a candidate satisfies it from its `compat_version` to its `version` |
| `configuration` | the configuration read, over the profile's preference |

The engine reads the description after the program runs and applies it as
these directives, which the program's record then holds:

| The description states | The build receives |
|---|---|
| `includes` for every language | `include-dir` |
| `includes` for C or C++, `definitions`, `compile_flags` | `cflag`, `cxxflag` |
| an `archive`'s or a `dylib`'s library, `link_libraries`, `link_flags` | `link-flag`, a library by its path |
| the directory of a `dylib` | `runtime-search-dir` |
| every file read | `rerun-if-changed` |

The compile side reaches the declaring package, the link side its consumers'
links, and `mcpp pack` finds a shared library through the run-time directory,
as for the same directives written by hand. A changed description runs the
program again.

**Search.** In each prefix, in order: `cps/<name>/`, `cps/<name>/*/`, `cps/`,
`<name>/cps/`, `<name>/*/cps/`, `lib*/cps/<name>/`, `lib*/cps/<name>/*/`,
`lib/*/cps/<name>/`, `lib*/cps/`, `share/cps/<name>/`, `share/cps/<name>/*/`,
`share/cps/`, for `<name>.cps` as written and in lower case. A file's
`<name>-*.cps` beside it adds components, and `<name>@<configuration>.cps` the
attributes of a configuration.

**Match.** The fields a candidate's `platform` states are compared with the
build's, without case (`isa`, `kernel`, and the C and C++ run-time vendors); a
field it does not state constrains nothing. A candidate that differs, or whose
version does not satisfy the request, is passed over.

**Components.** A component's `requires` are read in the same prefixes, its
compile and link attributes both reaching the build; a `link_requires`
component's link attributes alone, a `compile_requires` component's compile
attributes alone. A library is named before the libraries it requires.

**Configuration.** The declaration's `configuration`; else the profile's
preference (`dev`: `Debug`; `release`: `Release`, `RelWithDebInfo`,
`MinSizeRel`); else the package's `configurations`; else the first by name.
A configuration's lists follow the component's, and its locations replace them.

**Refusals and notes.**

| Case | Token |
|---|---|
| no description of the package in the prefixes, or none for this build's platform or the requested version; the message lists the locations or each candidate and the field it differs in | `cps-no-matching-package` |
| no component named, and the package states no default components | `cps-components-unstated` |
| a component named or required is not in its package | `cps-component-not-found` |
| a file is not CPS, or its prefix cannot be found from `cps_path` or `prefix` | `cps-description-invalid` |
| a component describes C++ modules: its library and headers are used | note `cps/modules-not-imported` |
| a component is an `executable`, `module`, `jar` or `symbolic`: it reaches neither compile nor link | note `cps/component-not-linked` |

**What is not read.** A prefix exists when the build program runs. One that a
`prepare` action fills at build time (a CMake subproject, a vcpkg manifest)
is named by library, as `deps-cmake` and `deps-vcpkg` take it, because the
names of a build are fixed when the program runs.
