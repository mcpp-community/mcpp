# 26 — Build Optimizations

**Reader:** someone whose build compiles more than the edit seems to ask for, or
who wants to know what mcpp does to a build beyond running the compiler.

**The question this chapter answers:** which optimizations mcpp applies, which are
on, what each one changes, and how one is stated otherwise.

**Not here:** how to lay code out so that edits stay local, which is
[13 — Code and Project Style](13-code-and-project-style.md); the keys of a profile,
which are [04 — mcpp.toml](04-mcpp-toml.md); the exact rules, which are
[SPEC-019](specs/build-optimizations.md) and [SPEC-018](specs/module-rebuilds.md).

A build with none of what this chapter lists is the **standard build**: one compile
per unit, every file the compiler writes stands, and every step after it runs. mcpp
adds to that in three places — the sources, the graph, and each compile — and every
addition is an entry of one table. An entry of low risk and measured benefit is on
by default; the others are stated by a parameter.

## The entries

| Entry | Default | Parameter | Effect |
|---|---|---|---|
| `keep-bmi` | on | — | A module interface compiled to the BMI it had: its importers are not compiled |
| `keep-object` | on | — | An object compiled to the bytes it had: nothing is archived or linked for it |
| `gcm-stamps` | on | — | GCC writes two clocks into a BMI; they are not a difference |
| `gcm-locations` | on | `[profile.<name>] bmi_cutoff`, `MCPP_BMI_CUTOFF` | GCC: a BMI whose line maps alone moved is kept; importers name the earlier lines |
| `scan-pass` | on | — | The scans of a graph run before its compiles, as a pass of their own |
| `split-schedule` | off | `[build] bmi_schedule`, `MCPP_BMI_SCHEDULE` | Importers start when a BMI exists, not when its compiler exits |
| `private-fragment` | on | `[build] private_fragment` (`unit`, `conservative`, `as-written`), `MCPP_PRIVATE_FRAGMENT` | A private module fragment is built as a unit of its own |
| `batch-fetch` | on | `[build] batch_fetch` (`waves`, `each`), `MCPP_BATCH_FETCH` | The dependencies one step of the resolution knows are fetched by one call of the provider per environment: the home's, and the project's for the dependencies of its own index |
| `plan-locks` | on | `[build] plan_locks` (`selection`, `configuration`), `MCPP_PLAN_LOCKS` | Commands that select different members of a workspace build one configuration at once ([07 §5.5](07-workspace.md)) |

`MCPP_BUILDOPT=off mcpp build` is the standard build for one invocation: every entry
off. An entry with no parameter produces the bytes the standard build produces, so
there is nothing to choose, and that statement alone turns it off.

## An edit and the units it compiles

Measured with clang 23.1.3 and gcc 16.1.0 on a module `c` imported by `b`, which
`main` imports; the edit is to a function of `c` that is not inline.

| `c` is written as | Edit | clang compiles | gcc compiles |
|---|---|---|---|
| one file, bodies in the interface | a function body | `c`, `b`, `main` | `c` |
| one file, bodies in the interface | a comment line above a body | `c`, `b`, `main` | `c`, `b`, `main` |
| one file, bodies after `module :private;` | anything in the fragment | the fragment | the fragment |
| an interface file and an implementation file | anything in the implementation | the implementation | the implementation |

A touched file with no change compiles its own unit and nothing else, on every
compiler and host: the BMI and the object are the bytes they were.

## A private module fragment

```cpp
export module shapes;
export int area(int w, int h);
export inline int twice(int v) { return 2 * v; }

module :private;                    // from here on, nothing reaches an importer
int area(int w, int h) { return w * h; }
```

The language says the fragment is not reachable from an importer. mcpp builds it that
way: the text before `module :private;` is the interface unit, and the fragment is an
implementation unit of the same module. An edit below the line compiles that unit and
links; an edit above it reaches the importers, as it must.

- A diagnostic, debug information and `__FILE__` name the file as written, and what it includes or
  embeds (`#embed`) by a relative name is found beside it.
- Both output formats of `mcpp emit build-database` describe the source as written,
  including its private imports. The build's own `compile_commands.json` records the
  compiled units and an entry for the original source.
- If the source begins with a UTF-8 byte order mark, both generated units retain it
  before their first `#line` directive.
- If the source has a global module fragment, both units place the first
  `#line` after `module;`. MSVC requires the introducer at the start of the unit.
- GCC does not implement `module :private;`. Built as a unit of its own, the file builds
  with GCC as well.
- A fragment that reads what is local to the interface's translation unit — a macro
  defined in the module's purview (`#define`, `#undef`, `#include`, `#pragma`, `#line`), an
  unnamed namespace, a `static` at namespace scope (`extern "C" { … }` is namespace scope), a
  using-directive at namespace scope, a line continuation between the module declaration and
  the fragment — is built as written, and `--verbose` says which line decided it. With a
  compiler that builds no fragment as written, that is a warning.
- A condition (`#if`, `#ifdef`, `#ifndef`, `#elif`, `#else`, `#endif`), `#embed`, and `#error` or
  `#warning` before the fragment do not keep it from being a unit: a condition only decides
  which declarations exist, and the implementation unit receives them from the interface. A
  condition still open at the module declaration or at the fragment does.
- The text is read as C++ tokens: comments and the contents of string, character and raw
  string literals are not code, and a digit separator (`1'000`) is part of a number.
- `[build] private_fragment = "as-written"` hands the file to the compiler unchanged.
  `"conservative"` builds the fragment as a unit of its own and refuses any directive in the
  purview, as before conditions were let through; it is the check available on GCC.

## The notes of a build

```
note  hub.cppm is the whole of module hub, which 46 units import: its function bodies are
      compiled with its interface, so an edit of one can compile all 46 again. After
      `module :private;` they are a unit of their own, and an edit of them compiles that
      unit alone
```

The note is given when the rebuild started at a module of one file with at least five
importing units, once a build directory. Beside it, a build that replaced or kept BMIs
states which ([04](04-mcpp-toml.md), `bmi_cutoff`).

## Checking whether an optimization is the cause

Every entry is on because most projects build the same with it and sooner. When a build
fails at a step an entry acted on, it ends with a `tip:` that names the entry and the one
invocation that checks it:

```
tip: src/c.cppm was built as two units (private-fragment), and one of them failed.
     To check whether that is the cause: MCPP_PRIVATE_FRAGMENT=as-written mcpp build   ([build] private_fragment = "as-written" keeps it)
     If it builds, report the file; MCPP_BUILDOPT=off turns every optimization off for one run.
```

The tip is given for the step that failed, so a failure of another file says nothing. The
ladder is the same for every entry:

1. Turn off the one entry for one invocation: `MCPP_PRIVATE_FRAGMENT=as-written mcpp build`
   (`conservative` on GCC), `MCPP_BMI_CUTOFF=exact mcpp build` (it removes the BMIs kept with
   earlier lines first, so the products are those of a build from nothing).
2. Turn off every entry: `MCPP_BUILDOPT=off mcpp build`.
3. A failure that remains after both is not an entry's. A failure that goes with one is worth
   a report naming the file, and the manifest keys above keep the statement.

Four tips exist: a source built as two units that failed, a unit that imports a BMI kept
with earlier lines that failed, a failed link where either is in the graph (which cannot
say which unit), and a failed step while another command built a plan of the same
configuration (`MCPP_PLAN_LOCKS=configuration mcpp build`). A test program that fails when
it runs gives none. `batch-fetch` gives none either: a wave the provider does not complete is
followed by each dependency's own fetch, which is what `each` does, so a failure that remains
is not the wave's.

## What the home's cache places (2026.11.21.1+)

Beside the entries, the home's build cache (`build-cache/v1/`, [25](25-home-indices-and-store.md))
keeps what one build made for the next, in any project of the home, whenever `[build] cache`
is the home's (the default):

- **Units.** Before it starts a compiler, the compiler executor looks up the compile by its
  command, its compiler and the content of its source. An entry names the files an earlier
  compile of that key read (its depfile, or the scan's depfile and the BMIs it imported) with
  their contents; when they all still hold those contents, its object and BMI are placed and
  the compiler does not start. After a compile it keeps the outputs and the files read. A BMI
  is named by the key of the compile that made it, since GCC writes a different BMI on each
  compile of the same source; a file of a package store is named by its path, since the store
  does not change. A fresh checkout of mcpp on a filled cache built in 4.1 s instead of 164 s,
  its 288 compiles all placed. cl.exe's compiles are not cached.
- **The outputs of build programs.** A package whose source is named -- an index's version, a
  git commit, a path dependency's content digest -- runs its build program into
  `build-cache/v1/out/<package>@<version>/<key>/out` (`MCPP_OUT_DIR`), the key being its
  configuration without that directory: a second project takes the outputs, and runs nothing
  ([SPEC-004 §9](specs/manifest-semantics.md) item 18). A program run by `mcpp pack
  --pkg-format` runs in the project: what it writes depends on the pack's request and the
  member's staged tree.

Payload files of every kind are stored once under `build-cache/v1/blobs/` by
their SHA-256, and entries holding the same bytes link to those blobs
(2026.12.27.1+). Entries no build used within `[cache] unused_days` are removed
as other entries are; non-`std` entries are also collected to the low watermark
when they pass the `[cache] max_size` high watermark. Cold package and unit
payloads can also be compressed with zstd when `[cache] compress = true`
(off by default) or with `mcpp cache compress`; a hit expands them first.
`mcpp cache stats` reports what the cache holds and saves, and `mcpp cache
explain` shows one entry. The budget counts physical bytes, links old payloads
into blobs during daily collection, reclaims unit entries of removed project
trees, and compresses eviction candidates before evicting them.

## The record of a build (2026.11.21.1+)

A build records each edge it ran: its package, its time, and, for a compile, the compiler's
processor time and largest resident set and whether the unit cache placed it; and the units
the cache served each package. `MCPP_BUILD_RECORD=<file>` appends the record of every build of
the invocation to the file, a line per edge ([SPEC-017](specs/test.md) B4, `builds.ndjson`);
`mcpp test` keeps the builds of a run in its store. Under `--verbose` a build names its five
slowest edges, each on a `Slowest` line with its processor time and memory. An edge that has
run for a minute is named once on a `Running` line, with the package and source it compiles.

## Stating an entry otherwise

```toml
[build]
private_fragment = "as-written"   # "unit" (default) | "conservative" | "as-written"
bmi_schedule     = "on"           # "auto" (default, = off) | "on" | "off"
batch_fetch      = "each"         # "waves" (default) | "each"
plan_locks       = "configuration" # "selection" (default) | "configuration"

[profile.dev]
bmi_cutoff = "exact"              # "ignore-locations" (default) | "exact"
```

Each has an environment name for one invocation (`MCPP_PRIVATE_FRAGMENT`,
`MCPP_BMI_SCHEDULE`, `MCPP_BMI_CUTOFF`, `MCPP_BATCH_FETCH`, `MCPP_PLAN_LOCKS`), and
`MCPP_BUILDOPT=off` covers all of them.

## Recorded, not implemented

| Optimization | Benefit expected | Needs |
|---|---|---|
| Splitting a one-file module with no `module :private;` | The effect of the fragment without the line | Semantic analysis of the source, from a language server |
| clang: keeping a BMI whose observable interface is unchanged | Body and comment edits stop at the module | A semantic difference of two versions of an interface |
| The tests a change affects, by symbol | `mcpp test --since` runs fewer tests | References across imports |
| Two versions of one library in one program | A dependency chain naming two versions builds | Renaming modules apart; headers and macros cannot be |
