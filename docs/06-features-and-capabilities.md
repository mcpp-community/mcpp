# 06 — Features and Capabilities

**Reader:** an author with something optional — an extra source, an extra
dependency, or a choice between backends.

**The question this chapter answers:** how does a package offer something
optional, and how does a consumer ask for it.

**Not here:** which device backends a build targets, which looks like a feature
and is not — that is [42 — Heterogeneous Builds](42-heterogeneous-builds.md).
Before: [05 — Dependencies and Resolution](05-dependencies.md). After:
[07 — Workspaces](07-workspace.md).

Features are how a package offers something optional: a compile macro, an extra
source, an extra dependency, or a choice between backends. This chapter is the
reference for declaring them and for consuming them.

Related documents: [04 — mcpp.toml](04-mcpp-toml.md) is the field reference for
the rest of the manifest; [`examples/11-features`](../examples/11-features/) is
a package that declares all three shapes and a test that uses a
dev-dependency; [42 — Heterogeneous Builds](42-heterogeneous-builds.md) is the
largest consumer of the mechanism, because every accelerator lane is a feature.

## `[features]` — Features (Cargo-style, additive)

```toml
[features]
default = ["base"]        # Default activation set
base    = []
docking = ["extra"]       # Activating docking implies activating extra (transitive closure)
extra   = []
```

- Activation sources: the package's own `default` set ∪ explicit requests (the root
  package via `mcpp build --features a,b`; dependencies via the long-form dep spec's
  `features = [...]` / `backend = "..."` sugar).
- Each activated feature gets the macro `-DMCPP_FEATURE_<NAME>` during that package's
  compilation (the name is uppercased and non-alphanumerics become `_`, e.g.
  `backend-a` → `MCPP_FEATURE_BACKEND_A`).
- **strict validation**: when the target package declares a `[features]` table,
  requesting an undeclared feature produces a warning; an error under `--strict`. A
  package that does not declare `[features]` accepts any request (pure macro usage).

### A feature of a dependency — `forward`

A feature opens a feature of one of its package's dependencies with a token
`<dependency>/<feature>`. `<dependency>` is the key the manifest writes in one
of its dependency tables (`spike.fw`, `compat.opencv`,
`mcpplibs.mwrap.opencv`), not the package's canonical name; `<feature>` is a
feature that dependency declares. The table form states such tokens under
`forward`; in either form, a token with a `/` among the implied features is the
same forward.

```toml
[dependencies]
spike.fw = { path = "../fw" }

[features]
windows-installer = { forward = ["spike.fw/installer"] }
# The same forward in the array form:
# windows-installer = ["spike.fw/installer"]
```

`implies` and `forward` differ in what they name:

| Key | Names | When the feature is active |
|---|---|---|
| `implies = ["opencv"]` | a feature of the same package | that feature is active as well, with its sources, defines and `[feature-deps]` |
| `forward = ["mcpplibs.mwrap.opencv/calib"]` | a feature of a dependency | the edge to that dependency requests the feature, as if it wrote `features = ["calib"]` |

A forward opens more of a dependency and never brings the dependency into the
graph. A dependency declared only under `[feature-deps.<name>]` is resolved when
`<name>` is active, and a forward to it has an effect only then. A feature that
brings an optional dependency and opens one of its features therefore states
both:

```toml
[features]
opencv       = []
opencv-calib = { implies = ["opencv"], forward = ["mcpplibs.mwrap.opencv/calib"] }

[feature-deps.opencv]
mcpplibs.mwrap.opencv = "5.0.0.1"
```

With `opencv-calib` active, `opencv` is active, `mcpplibs.mwrap.opencv` is
resolved, and its feature `calib` is active.

- **The request precedes the resolution of the dependency.** The forwarded
  feature is added to the edge before the dependency is resolved, so the
  dependency's own `[feature-deps]` and forwards for that feature are followed
  as well, and forwards chain along the graph (root, then an intermediate
  package, then a leaf). `default-features = false` on the edge does not
  suppress a forwarded feature.
- **The dependency checks the feature** as it checks any request: a dependency
  that declares `[features]` and not the forwarded one reports it, and the
  report is an error under `--strict`.
- **A token in `forward` without `/`, or with an empty half, is refused at
  load** (mcpp 2026.12.20.1+), naming the feature; a feature of the same package
  is named in `implies`. Before that release such a token was dropped without a
  diagnostic.
- `mcpp why features` lists a feature's forwards after `enables`, and
  `mcpp search --format json` states them as `enables`.
- **On the command line** (mcpp 2026.9.16.1+), `mcpp build --features spike.fw/installer`
  opens the same feature for one command, as a forward of the root does;
  `run`, `test`, `pack`, `emit build-database` and `why deps` accept the token
  alike. It is never a feature of the root and never becomes a macro.
- **Validation** reads every dependency table of the manifest that writes the
  forward: `[dependencies]`, `[build-dependencies]`, `[dev-dependencies]` and
  `[feature-deps.<name>]`, on every row. A key declared only for another row or
  under an inactive feature is declared; on this row the forward reaches no edge
  and does nothing. A key no table declares is reported, and the report is an
  error under `--strict`. On the command line the same check runs whether or not
  the root declares `[features]`.

### Table form — a feature that contributes more than implied features

A `[features]` entry may be written as a **table** instead of an array, letting the
feature carry package-owned preprocessor `defines`, feature-gated source globs
(`sources`, mcpp 0.0.95+ — the globs leave the default build and compile only when
the feature is active, exactly like an index descriptor's `features.<f>.sources`;
the highest-frequency shape for vendored libraries: *feature = a source set + a
define*), feature-gated per-glob compile flags (`flags`, mcpp 0.0.101+), and/or
capability `requires` / `provides` (see *`provides` / `requires`* below) alongside its implied features:

```toml
[features]
default    = []
# Array shorthand: just implied features.
docking    = ["extra"]
extra      = []
# Table form: contribute a package-owned define when active.
mpl2only   = { defines = ["EIGEN_MPL2_ONLY"] }
# Table form: a define + an implied feature.
fast_math  = { defines = ["APP_FAST=1"], implies = ["extra"] }
# Table form: feature-gated sources + per-glob flags that co-locate with them.
simd       = { sources = ["src/simd/**"], flags = [
                 { glob = "src/simd/**/*.avx2.cpp", cxxflags = ["-mavx2"] } ] }
```

- **The table form accepts exactly** `implies`, `forward`, `defines`, `sources`,
  `include_dirs`, `flags`, `requires`, `provides`, `tools`, `description`. Anything else is
  reported as a schema warning and ignored (mcpp 2026.9.1.1+); `deps` is reported separately
  as reserved and points at `[feature-deps.<name>]`.
- **A feature table takes the `[build]` keys whose values add up and that speak of the
  package's own tree:** `sources`, `defines`, `flags` and `include_dirs`. Link flags and
  free-form compile flags are not among them, since two consumers that enable different
  features share one build of the package; link flags come from a provider dependency (see
  *`provides` / `requires`* below), not from a feature.
- `sources` are compiled while the feature is active, under `mcpp build` and `mcpp test`
  alike (mcpp 2026.12.29.1+; before, `mcpp test` also compiled the sources of an inactive
  feature that the package lists in `[build] sources` as well). A test that needs a feature
  asks for it: `[test] features`, or the entry in `[dev-dependencies]`. One source is
  compiled for tests with its feature inactive: one the package lists itself and that
  defines `main`, as `gtest_main.cc` of GoogleTest. It is the beginning of the tests that
  define no `main`, and no other program links it.
- `defines` are **bare** macro names (no `-D`); each desugars to `-D<x>` on the
  package's own compile when the feature is active — exactly like `[targets.*]
  defines` — and reaches its consumers, restricted by convention to the package's
  **own** namespaced macros.
- `include_dirs` (mcpp 2026.12.22.1+) are the package's include directories while the
  feature is active, written as `[build] include_dirs` writes them. They join the
  package's own entries after them, features in name order, each directory once, and from
  then on are the package's entries: the same expansion, `private_include_dirs` withholds
  them, and they reach consumers along the edges the package's other directories travel.
  The active set is the one that decides `defines` — the union of the features requested of
  the package across the graph, after mutex groups are resolved — so the headers and the
  macros a consumer sees belong to one configuration. A directory that stands in for another
  package's headers (a compatibility layer) is exclusive for the whole program, which
  `provides` and an exclusive capability state, not the reach of a directory:

  ```toml
  [features.asio]
  defines      = ["WOLFSSL_ASIO"]
  sources      = ["src/wolfio_asio.c"]
  include_dirs = ["wolfssl"]
  ```
- The automatic `-DMCPP_FEATURE_<NAME>` is still defined for every active feature,
  so `defines` are additive to it.
- `flags` (mcpp 0.0.101+) is the same ordered array-of-inline-tables grammar as
  `[build].flags` ([04 §2.3](04-mcpp-toml.md): `glob` required, plus `cflags`/`cxxflags`/`asmflags`/
  `defines`; the `[[features.<name>.flags]]` array-of-tables spelling is accepted
  too, like `[[build.flags]]`). When the feature is active the entries
  are appended **after** the base `[build].flags`, features in name order, so a
  feature rule wins over a broader base rule via "last flag wins"; when it is
  inactive the entries do not exist (no dead-glob warning). This is how a
  feature's group-specific flags co-locate with its `sources` instead of living
  as base rules whose globs go dead on feature-off builds. Unlike `defines`,
  feature `flags` are **private per-TU build flags** — they never propagate to
  consumers (same contract as `[build].flags`), so they stay inside the additive
  model: scoped by glob, deterministic order, no cross-package effect.
- `tools` (mcpp 2026.9.27.1+) names `bin` targets of this package that the
  feature needs on the build machine. A consumer that enables the feature
  receives them as if its dependency edge had written `tools = [...]`
  ([05, build-time dependencies](05-dependencies.md)); a name that is not a
  `bin` target of the package is refused at load.
- `description` (mcpp 2026.11.21.1+) is one line for a reader of the package's
  features, as `[package] description` is for the package. It changes nothing
  in a build; an index descriptor's `features.<f>` accepts it too. The array
  shorthand has none. Every feature of
  [`examples/11-features`](../examples/11-features/) states one.

### Reading a package's features (mcpp 2026.11.21.1+)

A package's features are machine-readable in two places
([50 — Machine Output](50-machine-output.md)):

- `mcpp search --format json` states, for each package, the features of its
  newest version (the first of `versions`): their names, which are in the default set, what
  each implies and enables, and the description. A descriptor that carries its
  manifest inline answers from the index. A descriptor whose manifest is inside
  the payload answers from the installed payload; when the payload is not
  installed, the answer says so and has no list. The query installs nothing.
- `mcpp why features` lists every package of the project's resolved graph with
  the features it declares and those the build activates:

```
$ mcpp why features
features:
  mcpplibs.app@0.1.0  (root)
    (declares none)
  mcpplibs.widget@0.1.0
    extra                active           implies simd
      Extra helpers
    fast                 default, active  implies simd
    simd                 default, active
```


### A feature that is a build rule (mcpp 2026.9.7.1+)

Two keys turn a feature into a build rule other packages can use. They are what
lets a consumer write one dependency edge and no build program.

```toml
[features.rules-spirv]
sources           = ["rules/spirv.cppm"]
rule_module       = "mcpp.rules.spirv"
device_extensions = [".comp", ".vert", ".frag", ".glsl"]
```

`device_extensions` states which **device source** extensions this rule
compiles. A consumer that activates the feature gets them classified as device
sources -- never scanned for imports, never a BMI, compiled by something mcpp
does not drive. This is the same shape as `[build] module_extensions`: mcpp
knows what a device source *is* and does not know that `.cu` is CUDA, so a NEW
device language costs no engine change. It is what makes
[42 — Heterogeneous Builds](42-heterogeneous-builds.md)' claim that "a sixth
backend is a package rather than an engine change" true rather than
aspirational; `.slang` was removed from mcpp's built-in table and now arrives
this way.

`rule_module` names the module a consumer's build program imports to reach the
rule, and whose `compile()` it calls -- or, of a feature that states no
`device_extensions`, whose `apply()` it calls in every build (2026.12.29.1+). Declared rather than scanned out of the
source, because the program has to be **written** before anything is compiled
and a build that scanned a dependency to decide what to write would order the
two the wrong way round.

Two things follow, and neither puts a package name inside mcpp:

- **`host-module = true` is implied.** A feature naming a rule module has
  already said that is the only way to use it, so the edge does not repeat it.
- **A package with no `build.mcpp` gets one.** mcpp writes the program those
  rules describe into the build directory and compiles that. A package with its
  own program keeps it: the synthesis fills an absence and never overrides, and
  the generated file is the program a project would have written, so taking it
  over is a copy and an edit.

The feature is still requested **by name**:

```toml
[build-dependencies]
mcpp.plugins = { version = "0.3.0", features = ["rules-spirv"] }
```

An earlier design derived the set from the extensions a project's sources
carried. It was withdrawn because two packages may claim one extension -- a
third-party CUDA rule is a thing someone will write -- and because a manifest's
job is to describe the build, which a derived feature set no longer does.

Both keys must appear together. One without the other is a declaration nothing
can act on, and it is refused at parse time rather than in a consumer's build.


## `provides` / `requires` — Capabilities (backend selection)

A **capability** is a shared abstract name (e.g. `blas`). A package can *provide*
one; a feature can *require* one instead of naming a concrete package, and the
resolver binds exactly one provider from the dependency graph. This is how a build selects
one of several interchangeable backends (OpenBLAS / MKL / …) without baking a choice
into the library.


From 2026.11.5.1, requirements bind within each selected consumer's ordinary dependency closure. A library can require a capability supplied by a sibling dependency of its application. Independent workspace products can use different providers; a provider belonging only to another product cannot satisfy a missing requirement. Build-time tool edges are excluded from the target context. Workspace root pins, member pins and `--cap` apply in that order. A short provider name is accepted only when it identifies one candidate; `namespace:name` distinguishes equal short names. Exclusive providers are checked within that same consumer closure, including linked shared libraries. A pin does not remove another provider from the link.

A selected member containing only static-library or entry targets does not add a duplicate binding context when another selected consumer reaches it. Its own executable, shared-library or test targets retain an independent context. Selecting the library alone validates its own dependency closure.


```toml
# A provider package satisfies a capability for any dependent that requires it.
[package]
name     = "compat.openblas"
version  = "0.3.0"
provides = ["blas", "lapack"]
```

```toml
# A consumer requires the abstract capability via one of its features.
[features]
use_blas = { defines = ["EIGEN_USE_BLAS"], requires = ["blas"] }

# When >1 provider is in the graph, pick one (else the build errors and lists them).
[capabilities]
blas = "compat.openblas"     # equivalently: mcpp build --cap blas=compat.openblas

[dependencies]
compat.openblas = "0.3.0"    # the provider must be a real dependency in the graph
```

The reserved prefix `mcpp:` names the target-side layers this engine resolves,
and those names are validated against a closed set. A package-level `requires`
array carries the symmetric statement — what a target-side layer must resolve to
for this package to be usable.

```toml
[package]
name     = "acme.llvm-runtime"
version  = "0.1.0"
provides = ["mcpp:compiler-runtime=compiler-rt", "mcpp:c++-abi=libc++"]
requires = ["mcpp:compiler=llvm"]
```

A requirement on the artefact's ABI switch is stated with `requires_abi`, on the
package or on one feature, rather than as a layer:

```toml
[package]
requires_abi = { threads = true }

[features]
mt = { requires_abi = { threads = true } }
```

Only the root manifest sets the switch (`[target.<selector>.abi]`, [22 — The
Target Side](22-target-side.md)); a requirement it does not satisfy is refused
before compilation, naming the package and the feature. A package whose install
hook compiles a static library against one C++ standard library states that
implementation as a layer requirement, `requires = ["mcpp:c++-abi=libstdc++"]`,
for the reason given in the same chapter.

A package that is a standard library states its `std` module source under
`[build]`, where the flags it needs become conditional like any other build
input.

```toml
[build]
std-module        = "llvm-generated/std.cppm"
std-compat-module = "llvm-generated/std.compat.cppm"
std-module-flags  = ["--no-default-config", "-nostdinc++"]

[target.'cfg(c-abi = "musl")'.build]
std-module-flags = ["-D_GNU_SOURCE"]
```

See [22 - The Target Side](22-target-side.md) for the five layers, the rules
that govern them, and the diagnostics.

Binding is **deterministic**:

| Providers of a required capability in the graph | Result |
|---|---|
| exactly one | bound automatically (no config needed) |
| a `[capabilities]` pin / `--cap` names one | the pin wins |
| zero | **error**: no package provides `<cap>` |
| two or more, unpinned | **error**, listing the candidates — never a silent guess |

The bound provider's link/include flags reach the consumer through normal
dependency mechanics; the capability layer is the *selection-and-validation* step
that turns a silently-wrong or missing backend into a loud configure-time error.

**Binding selects a provider; it does not prune the link line.** A dependency
package contributes its object files to the consumer's link regardless of whether
its capability was the one bound. Measured with two packages that both provide
one capability and both define `cap_probe`: unpinned, resolution fails as the
table says; after pinning one with `[capabilities]`, the build reaches the linker
and fails there instead —

```
ld: obj/mcpplibs_pa/src/impl.o: in function `cap_probe':
    multiple definition of `cap_probe'; obj/mcpplibs_pb/src/impl.o: first defined here
```

This matters for a capability whose providers define the **same symbols** — a
whole-program singleton such as `operator new`, or a C API with one fixed name
set. For those, two providers in the graph is a defect to fix rather than an
ambiguity to pin: pinning replaces an error that names both candidates with one
that names a mangled symbol. Interchangeable *libraries* (BLAS implementations,
which export distinct symbol sets and are selected per link) are unaffected.

### `exclusive` — a package declaring it is the only provider

The paragraph above describes a defect the engine cannot detect. Seeing that two
providers define the same symbols requires their object files, which do not
exist when capabilities are bound; and refusing every duplicate provider as a
rule would break the BLAS case in the same paragraph, which is legitimate.

So the package says it:

```toml
[package]
name      = "compat.cublas"
provides  = ["gpu-blas"]
exclusive = ["gpu-blas"]
```

Two packages in one consumer closure that both provide `gpu-blas`, where at least one declares it
exclusive, are refused when capabilities are bound — before anything is
compiled, naming the capability and both providers:

```
error: capability 'gpu-blas' is EXCLUSIVE in consumer 'app'; providers: [compat.cublas, compat.rocblas]; exclusive: [compat.cublas, compat.rocblas]. A [capabilities] pin selects a provider for a requirement and cannot make two definitions of one symbol safe.
```

The refusal reports `exclusive-capability` in `--format json` (chapter 11).

### `version-floor` — needing more of the machine than it has

Some facts about a machine bound what may be built for it, and the failure when
they are ignored arrives late: a program built against a runtime newer than the
driver it will meet links cleanly and fails at first use, naming neither side.

A package states what it needs:

```toml
[[runtime.requirements]]
kind  = "version-floor"
value = "cuda.driver >= 12.0"
```

and a package that established a fact about this machine — at install time,
which is where probing belongs — states it:

```toml
[runtime]
provides = ["cuda.driver=12.4"]
```

mcpp compares them when capabilities are bound and refuses before anything is
compiled, reporting `version-floor-unmet`:

```
error: `toolkitnew` requires cuda.driver >= 13.0, and cuda.driver is stated as 12.4.
         stated by: driverfact
```

**No vendor vocabulary reaches the engine.** It reads a name, a relation and a
version; `cuda.driver` is data passing through, and a backend mcpp has never
heard of compares the same way.

**A floor nobody answered is silent.** A machine that never declared what it
has is not a machine that fails the floor — it is one nobody asked. Turning
"we do not know" into "no" is the failure mode this exists to avoid, and it is
asserted directly: `tests/e2e/603_version_floor.sh` builds a project whose floor
names something no package provides.

**The engine states the target's platform floor** (mcpp 2026.9.14.2+). On a
row whose compiler takes a minimum platform version, the engine states that
version as a fact in the platform's own words, and a package writes a floor
against it as against any other fact:

| fact | rows | set by |
|---|---|---|
| `android.api-level` | `*-linux-android` | `[target.<triple>] min_api_level`, else the toolchain's lowest supported level |
| `ios.deployment-target` | the iOS device and simulator rows | `[build] ios_deployment_target`, else the located SDK's version |
| `macos.deployment-target` | the macOS rows | `[build] macos_deployment_target`, else mcpp's default for macOS |

```toml
[[runtime.requirements]]
kind  = "version-floor"
value = "android.api-level >= 23"
```

```
error: `fw` requires android.api-level >= 23, and this build targets 21.
         set by: [target.x86_64-linux-android] min_api_level
```

A row that states no such fact leaves the requirement silent, so the
requirement needs no selector. The floor is not raised on the dependency's
behalf: the value the key sets is the one the compiler targets, and which
devices an application installs on is the application's decision. A package
that states a fact of the same name does not replace the engine's.

**It is a claim about this package's own symbols**, so an entry that names a
capability the package does not provide is reported as a schema warning: there
is nothing to be exclusive about. And a capability nobody declares exclusive
behaves exactly as before — two BLAS implementations still coexist, and the
existing "two or more, unpinned" error still applies only when something
*requires* the capability.

## `[feature-deps.<name>]` — dependencies a feature pulls in

A dependency declared under `[feature-deps.<name>]` is **optional**: it is
resolved only when that feature is active (root `--features`, or a dependency
spec's `features = [...]`). A dependency in `[dependencies]` is always resolved;
optionality is expressed by *where* the entry is declared, not by a flag.

```toml
[features]
use_blas         = { defines = ["EIGEN_USE_BLAS"], requires = ["blas"] }
backend-openblas = { implies = ["use_blas"] }

# Pulled ONLY when `backend-openblas` is active. Each entry is a full dependency
# spec (version/path/git + its own features).
[feature-deps.backend-openblas]
compat.openblas = "0.3"
```

**`"^0.3.0"` and not `"0.3.x"` or `"0.3"`.** Measured against a package the
index certainly carries, with a **build** as the criterion:

| Written | Result |
|---|---|
| `cmdline = "0.0.1"` | builds |
| `cmdline = "^0.0.1"` | builds |
| `cmdline = "0.0"` | resolves, then `install path missing after fetch` |
| `cmdline = "0.0.x"` | `E_NOT_FOUND`, naming the package — which exists |

The three outcomes are worth distinguishing, because two weaker criteria each
admit a form that does not work: "no `E_NOT_FOUND`" admits the two-segment
prefix, and "resolves" admits it as well. Only building against the real index
settles it.

This matters more here than in `[dependencies]`. A feature whose
implementation cannot be fetched is a feature that does not exist, and a project
using a **path** dependency during development never consults the index — so the
failure appears only after publication, to somebody else.

This composes with capabilities (*`provides` / `requires`* above): a single `backend-openblas` feature
both **pulls** the provider (`compat.openblas`, which `provides = ["blas"]`) and
**turns on** the consumer switch (`implies = ["use_blas"]`, which
`requires = ["blas"]`). With one provider in the graph the capability binds
automatically — `features = ["backend-openblas"]` is all the consumer writes.

In an index package's Lua descriptor the same is written inline:

```lua
features = {
    use_blas         = { defines = { "EIGEN_USE_BLAS" }, requires = { "blas" } },
    ["backend-openblas"] = {
        implies = { "use_blas" },
        deps    = { ["compat.openblas"] = "0.3.x" },
    },
}
```

### A default implementation that stays replaceable

The same three pieces cover the case where a library wants to *offer* an
implementation without *imposing* one — a whole-program singleton such as
`operator new`, a logging sink, or a panic handler:

```toml
[features]
default   = []
# The consumer-side switch: "I use the part of this library that needs an allocator".
alloc     = { requires = ["freestanding-allocator"] }
# The built-in default: activating this one is enough.
alloc-kal = { implies = ["alloc"] }

# Resolved only when `alloc-kal` is active, so the library itself carries no
# dependency on the implementation.
[feature-deps.alloc-kal]
std-freestanding-alloc-kal = "0.1.x"
```

Three usages, one line each:

| Consumer needs | The manifest form |
|---|---|
| none of the allocating parts | `std-freestanding = "0.2.0"` — no allocator enters the graph |
| the default | `features = ["alloc-kal"]` — the implementation arrives with it, and its package name never has to be known |
| its own or a third party's | `features = ["alloc"]` plus a package that `provides = ["freestanding-allocator"]` |

Two properties make this preferable to shipping the implementation
unconditionally. A library that ships one takes a decision belonging to the
program, and it cannot be undone: features are **additive**, so there is no way
for a consumer to switch a default *off*. And because a dependency package's
objects link unconditionally (*`provides` / `requires`* above), a shipped default plus a program-supplied
one is a duplicate definition rather than a replacement — the archive semantics
that let a C++ standard library offer a replaceable `operator new` do not apply
to a package dependency. Keeping the implementation behind a switch means the
two never coexist.

### A platform SDK dependency stays private

A package bound to one platform — it needs that platform's headers to
implement a facility, not to state its own interface — depends on the SDK
under `[feature-deps.<feature>]` with `visibility = "private"`:

```toml
[features]
windows-crt = {}

# Resolved only on the row that activates it, and its headers reach ONLY
# this package's own translation units.
[feature-deps.windows-crt]
some.windows-headers = { version = "1.0", visibility = "private" }
```

`visibility` is a field of any dependency spec (`public` by default,
`private`, or `interface` — see [05 — Dependencies](05-dependencies.md)).
`private` is what keeps the SDK from crossing the package boundary: the
dependency's include directories, defines and flags fold into this package's
own build and stop there, exactly as `privateIncludeDirs` keeps a package's
*own* internal headers from reaching its consumers. A consumer that depends on
the platform-bound package and activates `windows-crt` gets the facility; it
does not get `some.windows-headers`'s directory on its own `-I` list, and
cannot `#include` its headers even by name.

This is the pattern [24 — openkal and the Graph-Supplied Target](24-openkal-cross.md)
points to for a package that needs platform headers beyond what its declared
layers (`kernel-abi`, `c-abi`, `c++-abi`) supply: the dependency is legal, and
it must not become every consumer's problem. Declaring it `public` (or leaving
`visibility` unstated, which is the same thing) is the mistake this section
exists to name — it works for the declaring package and then hands the SDK's
headers, unasked, to a consumer that may be built for a target where that SDK
does not belong at all.

#### Making it visible to the closure, not only private (mcpp 2026.9.18+)

`visibility = "private"` answers "does this dependency leak to a consumer's
`-I` list" and says nothing about "is this dependency in the graph at all" —
a question [22 — The Target Side](22-target-side.md#closure-visibility)
answers for the WHOLE build. The SDK package itself states the fact a report
or a refusal needs:

```toml
[package]
name     = "some.windows-headers"
version  = "1.0.0"
provides = ["platform-sdk"]
```

`platform-sdk` is an ordinary, UNPREFIXED capability — like `blas` above, not
like `mcpp:c-abi=<impl>` — because it names no layer this engine resolves,
only a fact a package states about itself. A build's `Target` report lists
every package in the graph that declares it (empty when none), and `[build]
platform-dependencies = "refuse"` fails the build outright when one is
present — the machine-checkable form of "this build is a closure entirely on
its kernel-abi implementation and nothing else." Declaring `provides =
["platform-sdk"]` and `visibility = "private"` together is the complete
statement: private keeps the headers off a consumer's search path, and
`platform-sdk` keeps the fact off nobody's report.

## Feature mutex groups

Ordinary `[features]` entries are additive across the dependency graph. A library
with mutually exclusive backend features declares them under
`[feature-mutex-groups.<group>]` (SPEC-004 §8.3):

```toml
[features]
default     = []
tls-openssl = { sources = ["src/tls_openssl.cpp"], defines = ["HTTP_TLS_OPENSSL"] }
tls-mbedtls = { sources = ["src/tls_mbedtls.cpp"], defines = ["HTTP_TLS_MBEDTLS"] }
tls-none    = { sources = ["src/tls_none.cpp"],    defines = ["HTTP_TLS_NONE"] }

[feature-deps.tls-openssl]
compat.openssl = { version = "^3.1.0", visibility = "private" }

[feature-deps.tls-mbedtls]
compat.mbedtls = { version = "^3.6.0", visibility = "private" }

[feature-mutex-groups.tls]
members = ["tls-openssl", "tls-mbedtls", "tls-none"]
default = "tls-openssl"

[target.windows.feature-mutex-groups.tls]
default = "tls-mbedtls"
```

A member remains an ordinary feature with `sources`, `defines`, `flags`, and
`[feature-deps]`. Members belong to at most one group and are excluded from
`[features] default` and `implies`. A `[target.<selector>.feature-mutex-groups.*]`
table overrides `default` only.

### Group policies and gated groups

A group uses one of three policies:

| Group declaration | Behaviour with no request or decision |
|---|---|
| `default = "<member>"` | activates the default member |
| `required = true` | fails with `feature-mutex-group-unset` |
| neither `default` nor `required` | optional; activates no member |

`default-features = false` on a dependency edge suppresses `[features] default`
only and does not suppress an active mutex group's `default` member (a gated
group whose gate comes only from `[features] default` remains dormant). By
convention, a group member representing no backend uses a `none` suffix (for
example, `tls-none`).

A group gated by a parent feature is written as a subtable path
`[feature-mutex-groups.<gate>.<group>]`:

```toml
[feature-mutex-groups.locale.locale_backend]
members = ["locale-icu", "locale-std"]
default = "locale-icu"
```

While `locale` is inactive, the group stays dormant and pulls no `[feature-deps]`.
Requesting a member while the gate is inactive fails with `feature-mutex-group-gate`.

### Root arbitration and diagnostics

A single distinct consumer request replaces `default` without pulling the unused
default member's `[feature-deps]`. When consumers request two or more different
members, the build fails with `feature-mutex-group-conflict`, listing every request
by group (`member`, `requester`, `table`, `role`) and a combined `override = true`
line.

The root manifest, a selected workspace member, or `[workspace.dependencies]`
arbitrates with `override = true` and `features = [...]`:

```toml
[dependencies]
acme.http = { version = "^1", override = true, features = ["tls-mbedtls", "zstd"] }
```

An `override = true` entry decides only the mutex groups whose members it names;
ordinary features in `features` remain additive on packages that declare
`[feature-mutex-groups.*]`. For packages without mutex groups, `override = true`
in `[workspace.dependencies]` overrides only the package version or source. For
a deep transitive dependency in a single-package root, `[decisions."<pkg>"]` sets
`features = [...]` without adding a direct dependency edge:

```toml
[decisions."acme.http"]
features = ["tls-mbedtls"]
```

`[decisions."<pkg>"]` naming a package absent from the target dependency graph or
declaring no `[feature-mutex-groups.*]` emits a warning (an error under
`--strict`). `override = true` and `[decisions]` in a non-root library are
ignored with a warning. Target and build-program instances resolve separately;
target decisions do not affect build-program instances. `mcpp why features` and
`mcpp why features --format json` report each group's active member, source,
requests, and refusal details.

## Current limitations

**The root's default features are changed in its manifest.** There is no
`--no-default-features` command-line option. `mcpp build --features metrics`
activates the root's `default ∪ {metrics}`.

A consumer can suppress a dependency's own default set:

```toml
[dependencies]
widget = { version = "1.2.3", default-features = false, features = ["metrics"] }
```

Explicit features still activate. Requests unify across dependency edges: an
edge opting out does not cancel defaults or features another edge requests.

**`--locked` does not verify feature or mutex-group selection.** `mcpp.lock` pins
resolved package versions and sources; mutex-group defaults reside in the owning
package manifest and root decisions reside in the root manifest.

**A dependency cannot be conditioned on the accelerator.** `accelerator` is
resolved from the dependency graph, so a dependency chosen by it would decide
the answer it is asking for. mcpp reports the predicate and ignores it. Packages
are unconditional or conditioned on the platform; `[build] sources` is what the
accelerator selects.

