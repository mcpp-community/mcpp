# 30 — Build Programs: `build.mcpp`

**English** | [简体中文](zh/30-build-mcpp.md)

**Reader:** an author whose build needs a step mcpp has no rule for — code
generation, an embedded asset, a check, a second compiler.

**The question this chapter answers:** how do I add work to the build graph, so
that it is ordered, fingerprinted and incremental like everything else.

**Not here:** packaging that step so other projects can use it, which is
[31 — Authoring a Rule Package](31-authoring-a-rule-package.md), and the tools
the step runs, which are [23 — The Project Environment](23-the-project-environment.md).

Most projects need nothing more than `mcpp.toml`. When build-time logic is required —
probe the host, generate a source, decide a flag from the environment — put a
`build.mcpp` in the project root. It is the mcpp analog of Zig's `build.zig` and
Cargo's `build.rs`, but written in **C++**: no second language, and it dogfoods
mcpp itself.

mcpp compiles `build.mcpp` with the project's toolchain and runs it **before** the main
build. The program talks to mcpp by printing `mcpp:` directives to stdout; those
directives augment the build.

## Quick example

```cpp
// build.mcpp
import mcpp;
import std;

int main() {
    // Generate a source the main build will compile + link.
    std::ofstream("src/generated.cpp") << "const char* banner() { return \"hi\"; }\n";

    mcpp::generated("src/generated.cpp");      // add it to the build
    mcpp::cxxflag("-DHAVE_BANNER=1");          // define a macro for all C++ TUs

    if (std::getenv("USE_FAST")) mcpp::cxxflag("-DFAST_PATH=1");
    mcpp::rerun_if_env_changed("USE_FAST");     // re-run me when USE_FAST changes
}
```

`import mcpp;` is the engine's interface, bundled with the mcpp that runs the
program, and `import std;` the standard library as the module the main build
already built: every example in this chapter is written so. The `mcpp:` lines
those functions print are the protocol below them, described where a directive
is listed.

```bash
mcpp build      # compiles + runs build.mcpp, then builds the project
```

## Three kinds of work

Everything a `build.mcpp` or a rule package it imports does is exactly one of
three kinds (SPEC-007 §1, `docs/specs/build-plugins.md`), and each has one
mechanism:

| Kind | Decides | Happens | Mechanism |
|---|---|---|---|
| Configuration | the shape of the build: which sources, which flags, what to link, where to find a library at launch | while `build.mcpp` runs — **planning** | a directive (this chapter's tables) |
| Construction | files the build reads: generating a source, compiling device code, installing a dependency prefix, packaging | **build** time | `mcpp::action` |
| Verification | whether the environment or the product satisfies a requirement, producing no file the build reads | **build** time | an action with `role = check` |

**Configuration depends only on declared inputs.** A `build.mcpp` reads its
package's manifest, its declared payloads (`xpkg_dir`), and whatever it named
with `rerun_if_changed`/`rerun_if_changed_glob`/`rerun_if_env_changed` — never
a file an action produces, because planning (`mcpp emit build-database`) and
the first build both happen *before* any action runs, and a program that read
one would configure differently the first time and the second. See
[the `prepare` role](#construction-whose-file-names-are-not-known-yet-the-prepare-role-protocol-12)
below for the warning this earns.

**Construction is never done while `build.mcpp` runs.** Writing a file
directly in `main()` happens once per plan, serially, for the whole set, and a
failure is reported as "build.mcpp exited 1" three edges away from its cause.
Declare it instead (`mcpp::action`, below) and it becomes an edge: incremental,
parallel, and attributable.

**An incomplete environment is a warning, never a failed configure.** A
program that cannot find an SDK module or a library says so with
`mcpp::warning` (below) and emits whatever it could still configure;
compilation or linking fails, if it must, at the place that is actually
missing the thing. Exiting non-zero here would fail builds that do not need
what is missing.

**One behaviour under planning and building.** `mcpp emit build-database`
computes the same plan `mcpp build --configure-only` does, so a build program
that follows the rule above needs no signal telling it which one is asking.

## Directives

Print these to stdout (one per line). Any line that does not start with `mcpp:`
is ignored, so diagnostics may be logged freely.

| Directive | Effect |
|---|---|
| `mcpp:cxxflag=<flag>`              | add `<flag>` to the C++ compile flags; `<flag>` is read as [compile-flag syntax](04-mcpp-toml.md#compile-flag-syntax-mcpp-20269171) (2026.9.17.1+) |
| `mcpp:cflag=<flag>`                | add `<flag>` to the C compile flags, read the same way |
| `mcpp:link-lib=<name>`             | link `-l<name>` |
| `mcpp:link-search=<dir>`           | add a library search dir (`-L`; relative dirs resolve against the project root) |
| `mcpp:cfg=<name>`                  | define `-D<name>` for both C and C++; `<name>` is one value, as a `defines` entry |
| `mcpp:generated=<path>`            | add a generated source to the build. **A relative path resolves against the project root for the root package, but against `MCPP_OUT_DIR` for a dependency's build.mcpp** — emit an absolute path if the package is both (see below) |
| `mcpp:source=<path>` *(0.0.100+)*  | select a **pre-existing** source file into the build (absolute, or relative to the package root). Same downstream effect as `generated=`; use it for files the program *chose* (payload/vendored tree) rather than wrote — e.g. a per-target source selection over a large tarball |
| `mcpp:include-dir=<dir>` *(0.0.100+)* | add a **private** include directory (`-I`) for this package's own TUs (absolute, or relative to the package root; normalized). Replaces the `cxxflag=-I` + `cflag=-I` double emission |
| `mcpp:include-dir-after=<dir>` *(0.0.100+)* | like `include-dir`, but searched **after** the system directories (`-idirafter`) — for payload trees that shadow system headers |
| `mcpp:runner=<token>` *(2026.8.19.2+)* | one argv token of the command that EXECUTES this build's artifact, when the host cannot. Emitted once per token, in order; the artifact path is appended (or substituted for `{}`). Reaches the **consumer**. Name the program (located as [41](41-devices.md) states), and only **one** dependency may supply it |
| `mcpp:link-flag=<flag>` *(2026.9.6.5+)* | add a **linker flag** this program computed, verbatim. The outlet `link-lib` / `link-search` / `link-script` leave open: a generated version script (`-Wl,--version-script=`), `-Wl,--wrap=malloc` for a runtime that takes over a C-library symbol, `-Wl,--exclude-libs,ALL` so a statically absorbed third party does not become part of this package's ABI. Appended after `[build] ldflags`, in emission order. **Reaches the consumer**, exactly as `[build] ldflags` does — see below |
| `mcpp:windows-subsystem=<target>:<value>` *(2026.9.12.2+)* | set the PE subsystem (`console` or `windows`) of the executable `<target>` of **this** package, the same field as `[targets.<target>] windows_subsystem` (docs/04). Reaches that target's link and no other, never a consumer, and renders nothing on a target that is not PE. A target the package does not declare with `kind = "bin"`, a value outside the set, and a value that contradicts mcpp.toml are each refused before any directive is applied |
| `mcpp:windows-entry=<target>:<value>` *(2026.9.12.2+)* | set the entry function (`main`, `wmain`, `WinMain` or `wWinMain`) of the executable `<target>`, the same field as `windows_entry`; the scope and the refusals are those of `windows-subsystem` |
| `mcpp:deploy=<from>\t<to>` *(2026.9.12.3+, protocol 11)* | place a file this program produced or selected beside the artifact, at `<to>`, relative to the executable's directory — the build-program form of `[runtime] deploy` (docs/04 §2.11). `<from>` may be absolute (an action's own declared output) or resolved against the package root; TAB-separated, because an absolute Windows `<from>` contains a colon. **Reaches the consumer**, joining the same `LinkIntent` `link-lib`/`link-search`/`link-flag` feed — see below |
| `mcpp:runtime-search-dir=<dir>` *(protocol 12)* | add `<dir>` to the launch-time search path — the build-program form of `runtime_search_dirs` (docs/04 §2.11). Relative resolves against the package root; the directory need not exist yet (a `prepare` action may populate it later). **Reaches the consumer**, joining `LinkIntent::runtimeSearchDirs` directly: RUNPATH/rpath on ELF and Mach-O, never `-L`, and `mcpp pack`'s closure search — see below |
| `mcpp:link-script=<path>` *(2026.8.19+)* | link with this **linker script** (`-T`; relative resolves against the package root, and the emitted path is absolute because the link runs in the build directory). Reaches the **consumer**, unlike `include-dir` — a board's memory layout is the one thing a consumer cannot write for itself |
| `mcpp:link-start=<symbol>` *(protocol 16)* | the symbol every image linked over this package is **entered at** — what a board's startup code defines. Reaches the **consumer**, as `link-script` does, and is checked there against the `start` the program or its entry states: an image is entered at one symbol, and two statements that disagree are refused naming both. Accepted on a freestanding target only (docs/04, `start`) |
| `mcpp:warning=<text>` *(2026.8.21.2+)* | say something to the user and **keep going**. The one directive that changes no compile line, no link line and no source set. Survives the build cache — see below |
| `mcpp:fact=<name>=<version>` *(2026.9.5.2+)* | state something the program **established about the machine** (`cuda.driver=12.4`). Compared against floors before anything is compiled; see below |
| `mcpp:floor=<name> >= <version>` *(2026.9.5.2+)* | state what this package **needs** of that quantity. Unmet ⇒ the build is refused with both values (`version-floor-unmet`); a floor nobody stated a fact for is silent |
| `mcpp:decision=<subject>\t<from>\t<value>\t<file>\t<line>\t<payload>` *(protocol 15)* | state which tool this plugin runs and where it came from; it joins the build's record of sources and changes nothing the build does |
| `mcpp:xpkg-request=<ns>:<name>` *(protocol 15)* | ask for a payload declared `provision = "on-request"`. Every request of one invocation is installed together and the program runs again; the run that asked is discarded, so it must configure nothing else |
| `mcpp:toolchain=<key>=<value>` *(protocol 15)* | state the build toolchain, in the toolchain phase of a root program whose manifest says `configure = "build.mcpp"`. The keys are a `[toolchain]` table's (`spec`, `path`, `prefix`, `sysroot`, `family`, `launcher`, `tool.<role>`, `origin`) |
| `mcpp:rerun-if-changed=<path>`     | re-run `build.mcpp` when this file changes |
| `mcpp:rerun-if-env-changed=<VAR>`  | re-run `build.mcpp` when this env var changes |

The program **requests** build edges (flags, libraries, sources). It cannot add a
registry dependency — the dependency graph stays declarative in `mcpp.toml`
(including platform-conditional `[target.windows.dependencies]`). `build.mcpp`
is for *leaf* decisions: flags, codegen, link requirements.

`link-flag` is deliberately **not** private, and the reason is worth stating
because the opposite looks safer. A compile interface has a declarative public
counterpart (`[build] include_dirs`), so a build-time program widening it would
go behind the manifest's back — hence `include-dir`'s privateness. Link flags
have no such split: `[build] ldflags` already propagates to consumers, so a
private computed form would behave differently from its own declarative twin.

The consequence is stated rather than hidden. A dependency emitting
`-Wl,--version-script=` puts it on the consumer's link line too, which is
usually not what that dependency meant. That hazard is not new — a dependency
writing the same flag in `[build] ldflags` has always done this — so this
directive widens *who can compute the value*, not *what the value can reach*.

`include-dir`/`include-dir-after` are deliberately **private** (Cargo
discipline): they color only this package's own TUs and are never propagated
to consumers. An include directory consumers must see is part of the public
interface and belongs in the declarative manifest/descriptor
(`[build] include_dirs`), not in a build-time program.

## Typed API: `import mcpp;` (recommended)

Instead of printing raw strings, `build.mcpp` can be written **modules-first** —
`import mcpp;`, no `#include` needed. The `mcpp` module is bundled in the
mcpp binary (so it always matches that mcpp's protocol), written once per mcpp
version as a package and compiled like any library of the build program (see
*The build programs' graph* below); its functions just emit the directives above:

```cpp
// build.mcpp
import mcpp;

int main() {
    mcpp::cxxflag("-DHAVE_BANNER=1");
    mcpp::link_lib("m");                 // -lm
    mcpp::link_search("vendor/lib");     // -L…
    mcpp::define("HAVE_FEATURE");         // == mcpp:cfg= → -DHAVE_FEATURE
    mcpp::generated("src/gen.cpp");
    mcpp::rerun_if_changed("config.h");
    mcpp::rerun_if_env_changed("USE_FAST");
}
```

| Function | Emits |
|---|---|
| `mcpp::cxxflag(s)` / `mcpp::cflag(s)` | `mcpp:cxxflag=` / `mcpp:cflag=` |
| `mcpp::link_lib(s)` / `mcpp::link_search(s)` | `mcpp:link-lib=` / `mcpp:link-search=` |
| `mcpp::define(s)` | `mcpp:cfg=` (i.e. `-D<s>`, or `/D<s>` for `cl.exe`: the spelling of the toolchain the target is built with, as for `link_lib` and `link_search`) |
| `mcpp::generated(p)` | `mcpp:generated=` |
| `mcpp::source(p)` | `mcpp:source=` |
| `mcpp::prebuilt_interface(p)` *(protocol 24)* | `mcpp:prebuilt-interface=` — a module unit of a prebuilt library the program links; see below |
| `mcpp::source_cxxflag(p, s)` *(protocol 24)* | `mcpp:source-cxxflag=<p>\t<s>` — one word of the C++ command of the source `p` alone: an entry of `[build] flags` for a path the program finds |
| `mcpp::include_dir(d)` / `mcpp::include_dir_after(d)` | `mcpp:include-dir=` / `mcpp:include-dir-after=` |
| `mcpp::rerun_if_changed(p)` / `mcpp::rerun_if_env_changed(v)` | the matching `rerun-*` directives |
| `mcpp::rerun_if_changed_glob(pat)` *(2026.8.6.2+)* | `mcpp:rerun-if-changed-glob=` — re-run when the **set** of files matching `pat` changes (see below) |
| `mcpp::dep_bin(pkg, tool)` *(2026.8.5.1+)* | reads `MCPP_DEP_<PKG>_BIN_<TOOL>` — the absolute path of a **host tool** built by a dependency (see below) |
| `mcpp::tool_command(pkg, tool)` *(protocol 25)* | the words that start that tool: its path, or the runner's words and its path; see [A build program that runs as an image](#a-build-program-that-runs-as-an-image-releases-after-202612312) |
| `mcpp::link_flag(s)` *(2026.9.6.5+)* | `mcpp:link-flag=` |
| `mcpp::windows_subsystem(target, value)` / `mcpp::windows_entry(target, value)` *(2026.9.12.2+)* | `mcpp:windows-subsystem=` / `mcpp:windows-entry=` |
| `mcpp::deploy(from, to)` *(2026.9.12.3+, protocol 11)* | `mcpp:deploy=<from>\t<to>` — see below |
| `mcpp::runtime_search_dir(dir)` *(protocol 12)* | `mcpp:runtime-search-dir=<dir>` — see below |
| `mcpp::link_script(p)` *(2026.8.19+)* | `mcpp:link-script=` |
| `mcpp::link_start(symbol)` *(protocol 16)* | `mcpp:link-start=` |
| `mcpp::link_driver(d)` *(protocol 17)* | `mcpp:link-driver=` — `"lld"` (`ld.lld` itself links) or `"compiler"`; a platform's `link.driver` ([35](35-platforms.md)) |
| `mcpp::link_input(path)` / `mcpp::link_input_from(as, token)` *(protocol 17)* | `mcpp:link-input=` — a file the link takes, or the output of a program saved as `as` (one token per call); `link.inputs` |
| `mcpp::artifact_name(kind, pattern)` *(protocol 17)* | `mcpp:artifact-name=` — `"exe"` or `"shared"` and a pattern with `{name}`; `link.exe`, `link.shared` |
| `mcpp::seal(step, token)` *(protocol 17)* | `mcpp:seal=` — one token of seal step `step`, run on the linked file (`{}`) before it is published; `link.seal` |
| `mcpp::run_host(h)` *(protocol 17)* | `mcpp:run-host=` — `"same-arch"` or `"any"`; `runner.host` |
| `mcpp::runner(tok)` *(2026.8.19.2+)* | `mcpp:runner=` — see below |
| `mcpp::runner_spec` *(protocol 19)* | `mcpp:runner-spec=` — a runner as one statement, the table of data field for field; see below |
| `mcpp::cps_package` *(protocol 22)* | `mcpp:cps-package=` — a package another build system installed, by its CPS description, applied as `include-dir`, `cflag`, `cxxflag`, `link-flag`, `runtime-search-dir`, `rerun-if-changed` and, for its modules, `prebuilt-interface`, `source` and `source-cxxflag`; see below |
| `mcpp::place_products(dir)` *(protocol 23)* | `mcpp:place-products=` — one more directory of the project where this package's products are placed after each build that succeeded; see below |
| `mcpp::xpkg_dir(ns, name)` / `mcpp::xpkg_dir(name)` *(2026.8.19+)* | the payload directory of a package declared in `[xlings.workspace]` — by this manifest, or by a dependency compiled into this build program *(2026.9.6.6+)*; `""` when it was not declared or is not installed (see below) |
| `mcpp::xpkg_command(name, program)` / `mcpp::xpkg_command(ns, name, program)` *(protocol 25)* | the words that start a program of a package declared in `[xlings.dependencies]`, as xlings starts it: its path, or for an image the runner's words and the image; none where the package registered no such program, or its payload is overridden or not installed |
| `mcpp::xpkg_source(ns, name)` / `mcpp::xpkg_program(ns, name)` *(protocol 15)* | where that payload comes from — `payload`, `override`, `pending`, or `""` — and the program an override named |
| `mcpp::xpkg_request(ns, name)` / `mcpp::xpkg_pending()` *(protocol 15)* | the directory of a payload declared `provision = "on-request"`, asking for it when it is not installed yet; `xpkg_pending()` is then true and the program should return (see below) |
| `mcpp::phase()` *(protocol 15)* | `"toolchain"` while a root program states the build toolchain, `"platform"` while a platform's `plugin` runs (protocol 17), `"build"` otherwise |
| `mcpp::decision(subject, from, value, file, line, payload)` *(protocol 15)* | `mcpp:decision=` — record where a tool came from. `mcpp.plugins.tool` states it for every member |
| `mcpp::toolchain(key, value)` *(protocol 15)* | `mcpp:toolchain=` — state the build toolchain in the toolchain phase. `mcpp.plugins.toolchain` builds the statement |
| `mcpp::warning(text)` *(2026.8.21.2+)* | `mcpp:warning=` — see below |
| `mcpp::action{…}.submit()` *(2026.8.5.1+)* | `mcpp:action=` — declares a **build-graph node** instead of doing the work here (see below) |

### `warning` — succeeding and still being heard (2026.8.21.2+)

A build program's output reaches the user **only when the program exits
non-zero**: mcpp captures it and prints what it captured on failure. So a
`std::printf` or `std::fprintf(stderr, ...)` note is invisible on exactly the
successful builds that needed it.

```cpp
if (const char* dir = mcpp::xpkg_dir("xim", "qemu-riscv"); dir && *dir) {
    mcpp::runner(std::format("{}/bin/qemu-system-riscv64", dir).c_str());
    // … the rest of the argv …
} else {
    mcpp::warning("qemu-riscv is not installed, so `mcpp run` has no runner. "
                  "Install it once:  xlings install qemu-riscv -y");
}
```

**This exists because the alternatives are worse, and both were tried.** A
note on stderr printed nothing on a successful build. Exiting non-zero would be
wrong too: `mcpp build` has no need of an emulator, and failing a build that is
correct trades a missing sentence for a broken command.

Use it for a condition the program **handled correctly** but the user would want
to know about — most often *"I could not find X, so I configured nothing that
depends on it."* For an error, exit non-zero; that output is printed already.

**It does not fail the build.** `mcpp build` still exits 0.

**It is attributed.** The line appears as `<package>: <text>`, because in a
workspace several programs may speak and the reader needs to know which manifest
to open.

**It survives the build cache.** A build program's result is cached, and a
cache hit does not re-run it — so an advisory that lived only on the run path
would appear on a project's first build and never again, which reads as *"the
condition was resolved"*. mcpp replays it on every hit.

**A whole-project no-op build prints nothing at all, including this.** When
there is nothing to do the build never reaches the `build.mcpp` stage — it also
does not report which target it built or which sources it inferred. Touch a
source and the advisory returns.

### The probe channel: `fact` / `floor` (2026.9.5.2+)

A rule package is the thing that knows how to ask a machine what it has —
which library to open, which function to call — and the engine is the thing
that must not. So the package **measures** and the engine **compares**:

```cpp
mcpp::fact("cuda.driver", "12.4");      // what this machine has
mcpp::floor("cuda.driver >= 12.0");     // what this package needs of it
```

Before anything is compiled, an unmet floor refuses the build and names the
quantity, both versions and who stated the fact; `mcpp why toolchain --format
json` classifies it as `reason: version-floor-unmet`. A floor for which nobody stated a fact is
**silent**: not knowing is not failing, and a refusal manufactured from
ignorance is the worse error.

The failure this prevents is not visible at build time on its own. A program
built against a device runtime newer than the driver it will meet compiles
cleanly, links cleanly and fails at first use with a message naming neither
side. The rule package that resolved the runtime knows both numbers before
the first compile.

**Neither string means anything to the engine.** `cuda.driver` is data
flowing through; the engine reads a name, a relation and a version, and a
second backend needs no engine change. The spelling of a fact matches what a
package could also have declared statically in `[runtime] provides`, and a
floor matches `[[runtime.requirements]]` with `kind = "version-floor"`: the
two channels land in one list.

**A fact is cached with the program's other output** and replayed on a
cache hit. Declare what would change it — `rerun_if_changed` on the library
the version was read from — or the fact outlives the machine it described.

### `runner` — how the artifact is executed (2026.8.19.2+)

A board-support package knows the emulator, its machine model and its firmware
mode. It also knows where the emulator IS, which a static manifest cannot: the
payload path carries a home and a version.

```cpp
const char* qemu = mcpp::xpkg_dir("xim", "qemu-riscv");
mcpp::runner(std::format("{}/bin/qemu-system-riscv64", qemu).c_str());
for (auto a : {"-machine","virt","-nographic","-no-reboot","-kernel"})
    mcpp::runner(a);
```

The consumer then needs no `[target.<triple>]` section at all. If it writes one
anyway, **it wins** — swapping `-bios default` for `-bios none -semihosting`
while debugging is a legitimate thing to want — and mcpp says which dependency
it overrode.

**Name the program, not its path.** The first word is looked up in the
packages of the runner's `requires`, then in the `bin/` of every payload the
graph declares, then on `PATH`, never in the current directory
([41 — Reaching a Device](41-devices.md)). A program outside a package's
`bin/` is written `{pkg:<name>}/<path>` with the package in `requires`
(`runner_spec` below), resolved when the run starts; an absolute path computed
at build time fixes the home and the version into the statement.

**Exactly one dependency may supply a runner.** Two board-support packages
both claiming to know how to run the artifact is a configuration error, and
mcpp reports it naming both rather than merging them into an argv that is
neither one's.

**Within one build program, the tokens are one argv per name.** Every
`mcpp::runner(tok)` call appends to the default runner, and every
`mcpp::runner(name, tok)` call appends to the runner `name`, in emission order,
whichever library of the program makes the call. A program that
chooses between two runners chooses before it emits either. A runner named
after a pack format reaches that format's distributable under `mcpp run
--pkg-format <name>` ([41 — Reaching a Device](41-devices.md)).

### `runner_spec` — a runner as one statement (2026.11.16.1+, protocol 19)

A runner in data is a table (`runner = { cmd = [...], requires = [...], ... }`,
[41](41-devices.md)); `mcpp::runner_spec` is that table in a build program,
field for field, submitted as one directive:

```cpp
mcpp::runner_spec web;
web.name      = "web";                          // empty: the default runner
web.longlived = true;                           // no natural end
web.arg("{pkg:emsdk}/emscripten/emrun").arg("{}")
   .require("xim:emsdk");
web.submit();
```

| Table key | `runner_spec` |
|---|---|
| `cmd` | `.arg(tok)`, as `action.arg()` |
| `longlived`, `exclusive`, `enabled` | fields of the same name (`enabled` defaults to `true`) |
| `host` | the field of the same name (`"same-arch"`, `"any"`) |
| `hosts` | `.hosts(pair)`, one `<os>-<arch>` per call |
| `requires` | `.require(pkg)`: `requires` is a C++ keyword |

`{}` is the artifact and `{pkg:<name>}` the root of a package of `require()`,
installed by the first `mcpp run` or `mcpp test` that uses the runner, never by
a build. A runner is stated one way: a name stated by `runner_spec` and by the
token calls, a `runner_spec` submitted twice for a name, one without a command,
or a `host` other than the two words is refused before anything is applied.
The token calls keep their meaning; overriding, `enabled` and the one supplier
per name follow the rules of data.

### `place_products` — the products in a directory of the project's own (2026.12.29.1+, protocol 23)

```cpp
mcpp::place_products("out/bin");
```

A build leaves its programs and libraries, with the files it puts beside them,
under `target/<target>/<profile>/bin/` ([09](09-commands-by-scenario.md)). This
call names one more directory, relative to the project's root with `/`
separators, for a script or a habit that expects them elsewhere. The engine
places them there once a build has succeeded, as hard links where the file system
has them, each by a rename; a build that fails changes none. A product no target
makes any more is removed, and so are the files of a directory the program no
longer names; `mcpp clean` removes them all. A file the engine did not place is
never replaced, tests are not placed, and two packages whose products would be
one file are refused, naming both; a library or a DLL that stands beside both with
the same content is placed once. The program of the package being built states it:
a dependency's has no effect.

The layouts of Cargo and xmake are plugins: `mcpp.plugins` with the feature
`layout-cargo` or `layout-xmake`.

### `cps_package` — a package by its CPS description (2026.12.4.1+, protocol 22)

```cpp
mcpp::cps_package imaging;
imaging.name = "Imaging";                       // the package's CPS name
imaging.prefix("third_party/prefix");           // relative to the package root, or absolute; repeatable
imaging.component("image");                     // none: the package's default components
imaging.submit();
```

`version` requests a version and `configuration` overrides the profile's
preference. The engine finds `<name>.cps` in the prefixes, checks its platform
against the build's, closes the components over their requirements and
applies what they state as the directives in the table above, before anything
is applied or recorded: the program's record holds those directives, and a
changed description runs the program again. The prefix exists when the program
runs. The search, the match, the configuration and the refusals
(`cps-no-matching-package`, `cps-components-unstated`,
`cps-component-not-found`, `cps-description-invalid`) are stated in
[14 — The Common Package Specification](14-cps.md), with the modules of a
package (2026.12.31.1+).

### `prebuilt_interface` — the modules of a prebuilt library (2026.12.31.1+, protocol 24)

```cpp
mcpp::link_flag("/opt/geo/lib/libgeo.a");
mcpp::prebuilt_interface("/opt/geo/modules/geo.cppm");
mcpp::prebuilt_interface("/opt/geo/modules/shape.ixx");      // export module geo:shape;
mcpp::source_cxxflag("/opt/geo/modules/geo.cppm", "-DGEO_DEPTH=3");
```

A library built elsewhere holds the objects of its interface units, and its
consumers need the units compiled for the BMI alone. A unit named so is compiled
with the package's flags, imported by its module name, and its object joins no
image. The file declares a module, whatever its extension, and is there when the
program ends. A unit whose object no library holds is a `source`. The interface
such a library states by a CPS description is declared with `cps_package`, which
emits these directives.
: `toolchain_dir` / `sysroot_dir` (2026.8.19.4+)

```cpp
const char* tc = mcpp::toolchain_dir();   // the resolved toolchain's payload root
const char* sr = mcpp::sysroot_dir();     // the TARGET's C library root, or ""
```

A package that needs headers shipped by the toolchain — libc++'s, for a
freestanding standard-library subset — or a file inside the target's C library
— a linker script, for a board-support package — asks for the directory rather
than declaring a dependency on the thing that provides it.

The difference is not cosmetic. Declaring `xim:llvm` pins a package to one
standard-library implementation; declaring `xim:picolibc-riscv@1.8.12` pins it
to one C library, one architecture and one version. Neither is a property of a
package whose content is implementation-neutral. Asking follows whatever
`[toolchain]` and `--target` actually resolved.

`sysroot_dir()` is empty on a hosted target: there the C library arrives with
the compiler payload or through the runtime binding, and nothing has to look
for it.

### Driving a second compiler: `toolchain_sysroot` / `toolchain_binutils_dir` (2026.9.5.2+)

```cpp
const char* sr = mcpp::toolchain_sysroot();        // the `--sysroot` mcpp passes, or ""
const char* bu = mcpp::toolchain_binutils_dir();   // the dir mcpp names with `-B`, or ""
```

A rule package sometimes has to run a compiler mcpp did not resolve. `nvcc`
rejects a libc++ host compiler and fails inside GCC 16's `<type_traits>`, so a
CUDA rule package resolves a second host compiler from a declared payload;
`hipcc` and `-fsycl-host-compiler` pose the same question.

That compiler starts knowing nothing about the environment it was placed in.
Under a sub-OS the C library is not at `/usr/include` and the assembler is not
at `/usr/bin`, so the first `#include` it reaches fails:

```
crt/host_config.h:218: fatal error: features.h: No such file or directory
```

These two answers are the flags mcpp passes to its own compiler for the same
target. Forwarding them — `--sysroot=<value>` and `-B<value>`, through whatever
the outer tool spells host options with — makes the second compiler see what
the first one sees.

**Not `sysroot_dir()`.** That answers a question about the target's *tier*
and is empty on a hosted target, which is exactly the case this pair exists
for. Either of these two is empty when mcpp passes no such flag.

### The payloads' pkg-config view: `pkg_config_libdir` (2026.9.14.2+)

```cpp
const char* dirs = mcpp::pkg_config_libdir();
// <registry>/subos/default/usr/lib/pkgconfig:<registry>/subos/default/usr/share/pkgconfig
```

The pkg-config search path of the payloads mcpp installed, joined with the
platform's path-list separator. A payload recipe declares its `.pc` files into
this view, so a library a payload provides resolves with its whole pkg-config
closure:

```cpp
std::string cmd = std::string("PKG_CONFIG_LIBDIR=") + mcpp::pkg_config_libdir()
                + " pkg-config --cflags --libs gtk4";
```

**An accessor, not an environment default.** A build program's environment
does not carry `PKG_CONFIG_LIBDIR`, so a package that means the host's own
pkg-config database keeps it, and a package that means the payloads states so.
The value does not depend on the link mode or on which toolchain resolved.

### The resolved C++ standard library: `cxx_stdlib` (2026.9.6.3+)

```cpp
const char* impl = mcpp::cxx_stdlib();   // "libstdc++" | "libc++" | "msvc-stl" | ""
```

`compiler()` does not answer this. clang links libc++ on one machine and
libstdc++ on another and reports `clang` in both cases, and the two
implementations differ in what they accept — a `unique_ptr` to an incomplete
type destroyed in a header compiles under libstdc++ and does not under libc++.
A build program that must refuse such a configuration by name cannot ask
`compiler()`, because that answer would also refuse the configuration that
works:

```cpp
if (std::string_view(mcpp::cxx_stdlib()) == "libc++") {
    std::println(std::cerr,
        "this feature does not compile under libc++; select a libstdc++ "
        "toolchain, or turn the feature off");
    return 1;
}
```

`cxx` is in the name because `MCPP_TARGET_LIBC` is the *C* library. The two are
different questions and, in an ecosystem that names glibc and musl constantly,
must not share a word.

### Finding an `[xlings.workspace]` payload: `xpkg_dir` (2026.8.19+)

`dep_dir` answers for **mcpp** dependencies. An xlings package is a different
namespace with a different store layout, and `xpkg_dir` is the interface for it:

```cpp
// mcpp.toml
//   [xlings]
//   deps = ["xim:picolibc-riscv@1.8.12"]

const char* sysroot = mcpp::xpkg_dir("xim", "picolibc-riscv");   // exact
const char* same    = mcpp::xpkg_dir("picolibc-riscv");          // bare name
```

The namespaced form answers only for a package declared under that namespace
and is the one to prefer; the bare form is a convenience for the common single
declaration. When two namespaces claim one name, the bare form is judged as a
name two dependencies answer to (see "A name two dependencies answer to is no
package's"): until 2028.1 it answers for the first **declared** and the build
warns of the deprecated reading `ambiguous-contract-name`; from 2028.1 it ends
the program naming the namespaced forms. Both return `""` when the package was not declared or is not
installed — a program that needs it should say so itself, because only it knows
whether the absence is fatal.

It is an interface rather than a documented path because the alternative is a
build program encoding `<home>/data/xpkgs/<ns>-x-<name>/<version>`, which is
store internals mcpp is free to change — the same reason `dep_dir` exists.

A **pinned** reference resolves to exactly that version or to nothing. A
build that asked for `1.8.12` and silently got `1.9.0` is an answer only
discovered later, in the artifact.

A **constrained** one (`>=8.5.0`, `^1.2`) resolves to the highest installed
version satisfying it *(2026.9.6.6+)*. Before that release the whole version
position was compared against a directory name, so a range installed a payload
and then answered that nothing was installed — which is why a rule package
could not state a floor and every project repeated its rule's package list.

**The answer is the payload xlings installed** *(2026.9.27.1+)*. xlings reports
what each address resolved to, and `xpkg_dir` answers from that record first.
Without one, it selects among the installed version directories by the xlings
version grammar: a bare version of one or two segments is a prefix range, three
or more segments must match as written, so `libglvnd@1.7` answers `1.7.0.1`.
Before this release the Cargo reading of `1.7` could not see a four-segment
directory, and the answer was `""` for a payload on disk. A declared payload
that was removed after it was installed is installed again, or refused
offline, instead of answering `""` (SPEC-001 §10.1).

**A package a DEPENDENCY declared is answered too** *(2026.9.6.6+)*, at the
version this build actually installed rather than the one the local manifest
wrote. One package means one version: where a project and a rule both name it,
the declaration nearer the artifact wins and both sides are told the same
answer. See *One package, one version* in [23 — The Project Environment](23-the-project-environment.md).

**`[feature-xlings.<f>]` is answered too, while `<f>` is active**
*(2026.9.6.2+)*. That table has provisioned its packages since it existed --
naming one downloads and installs it -- but the build program's environment was
filled from `[xlings.workspace]` alone, so `xpkg_dir` returned `""` for a
payload that was on disk. The only sensible thing a program can print then is
"declare this package", naming a declaration its author had already written.

### A payload installed when the program asks: `xpkg_request` (protocol 15)

A payload a plugin needs for only some builds is declared
`provision = "on-request"` (docs/23) and asked for here:

```cpp
const char* dir = mcpp::xpkg_request("xim", "cmake");
if (mcpp::xpkg_pending()) return 0;    // the engine installs it and runs this again
```

`xpkg_request` answers like `xpkg_dir` when the payload is installed or
overridden. When it is not, it asks the engine for it and answers `""`: every
request of that invocation is installed in one batch, and the programs that
asked run again with the directories. The run that asked is **discarded** — so a
program must return without configuring what needs the tool, and anything it
printed is not applied.

A program that names its own tool never calls this, which is what makes a build
that states its own cmake download none.

Under `mcpp emit build-database` nothing is installed: the plan records a
`MCPP_BUILD_DATABASE_PAYLOAD_DEFERRED` note and describes the rest.

### Stating the build toolchain: the toolchain phase (protocol 15)

A root program whose manifest says `[toolchain] default = { configure =
"build.mcpp" }` runs twice. In the first run `mcpp::phase()` is `"toolchain"`,
and the program states the toolchain the project is built with:

```cpp
if (std::string_view(mcpp::phase()) == "toolchain") {
    mcpp::toolchain("path", "/opt/acme-llvm");
    mcpp::toolchain("origin", "build.mcpp:7");   // the line a build reports
    return 0;
}
```

That phase runs before the dependency graph is resolved, so the toolchain is
the only thing it may state: a flag, a source or an action there is refused by
name. `mcpp.plugins.toolchain` (mcpp:plugins, feature `plugins-toolchain`)
builds the statement, including from a vendor SDK's environment script. See
[20 — Toolchain Management](20-toolchains.md).

### Host tools from a dependency (2026.8.5.1+)

Declare the need in `mcpp.toml`, then call it:

```toml
[dependencies]
protobuf = { version = "35.1", tools = ["protoc"] }
```

```cpp
// build.mcpp
import mcpp;
int main() {
    const char* protoc = mcpp::dep_bin("protobuf", "protoc");
    // … invoke it, then declare what it produced …
}
```

mcpp builds that `kind = "bin"` target **for the build machine** (even under
`--target`), caches it globally, and returns the path. The request lives in
`mcpp.toml` rather than here for the same reason a dependency does: asking the
graph for an extra artifact is a graph-level request, and the graph stays
statically analysable. See *Host tools from a dependency* in this chapter for the full contract,
including `[tools.overrides]` and `reexport = true` (which is how a library
provides the whole toolchain, so a project declares **one** dependency instead of
four).

**Under `mcpp emit build-database`, a host tool that fails to build is a
warning, not a lost plan.** Planning continues for every member, and
`dep_bin` answers with the path the tool *would* be published at — the same
path a successful build would occupy, fixed before the build ever runs.
Naming the tool this way configures exactly as it would after a successful
build. **Calling it** — running it while configuring, the pattern above stops
short of — fails, because the path names nothing that exists; that failure
costs this package's own directives (its build program's part of the
description), never the whole command. The tool is still built during an
actual `mcpp build`: a program may run it there, and its blocking checks still
run, because building it unverified into the store would be worse than not
building it. Prefer running a host tool from inside an `action`'s command
(construction), not from `main()` (configuration), so that whether the tool
happens to build does not decide whether planning sees this package at all.

### Globbing inputs: `rerun_if_changed_glob` (2026.8.6.2+)

The re-run key is built from *declared* inputs. Declare files and it works;
glob a directory and it does not — adding a `.proto` changes no declared file's
hash, so the program never re-runs and the new file is silently never
generated. `rerun_if_changed_glob` is how a program says "my output depends on
which files are here":

```cpp
import mcpp;
int main() {
    mcpp::rerun_if_changed_glob("proto/**/*.proto");
    // … scan the directory, declare one action per file …
}
```

The pattern is relative to the manifest directory and uses the same `*` / `**`
grammar as `sources = [...]`, over the same walk: directory symlinks are
followed, a symlink cycle is entered once, and directories named `.git`,
`.mcpp` or `target`, the build's output directory and registered submodules
are not entered (2026.10.5.1+). Its fingerprint is the **sorted set of matching
paths** and nothing else:

- **not contents** — a file whose bytes matter is an ordinary
  `rerun_if_changed` input, which already hashes them;
- **not mtime or size** — mtime is unstable across `git checkout`, container
  builds and `rsync`, and size is a weaker signal than the hash above.

The build output tree and `.git` are never part of the set, so a wide pattern
cannot make the program re-run forever against its own outputs. A pattern
whose literal prefix passes through an excluded directory (`target/**/*.in`,
`.git/HEAD`) can never match, and the build states this as a warning naming
the pattern; one file's contents are watched with `rerun_if_changed`.

**Inputs outside the package** (2026.10.5.1+). A pattern may leave the package
when the package is the project, a path dependency or a workspace member:

| Pattern | Watches |
|---|---|
| `../inputs/**/*.in` | a sibling directory, including its creation after the first build |
| `/srv/data/**/*.csv` | an absolute directory, matched against absolute paths |

In a registry or git dependency, a pattern that leaves the package, by `..` or
as an absolute path, is an error naming the package and the pattern. A wide
literal prefix (`../../**`) walks its whole tree on every fast-path check, so a
specific prefix keeps the check short.

**Every declared input is compared on the fast path too** (2026.9.5.4+). A
project whose sources are all older than `build.ninja` takes a fast path that
skips the phase where the program's cache is normally consulted, and until
2026.9.5.4 that path asked only about glob path sets. A data file a program
reads is neither under `src/` nor named with a C++ extension, so the mtime
sweep cannot see it either: editing it left the previous run's output in place
and the build reported `Finished dev in 0.00s`. The fast path now compares what
the cache records — a glob's path set, a declared file's content hash, and a
declared environment variable's value — so `rerun_if_changed` means the same
thing under both paths.

### Declaring work instead of doing it: `mcpp::action` (2026.8.5.1+)

Generating a source by writing it *here* is the easy path and the wrong one
past a certain size: it happens once per prepare, for the whole set, serially,
and a failure is reported as "build.mcpp exited 1". **Declare** the work and it
becomes an edge in the build graph — incremental, parallel, and attributable to
the edge that failed.

```cpp
import mcpp;
int main() {
    const std::string out = std::string(mcpp::out_dir()) + "/foo.pb.cc";
    mcpp::action a;
    a.id = "protoc:foo";
    a.role = mcpp::roles::source;   // source | check | object | artifact | prepare
    a.cwd(".")   // the relative path below is the package's
     .arg(mcpp::dep_bin("protobuf", "protoc"))
     .arg("--cpp_out=...").arg("proto/foo.proto")
     .input("proto/foo.proto")
     .output(out.c_str())
     .submit();
}
```

Five roles, one primitive — `role` only decides where the edge's outputs
attach:

| `role` | Outputs | Ordering | Typical |
|---|---|---|---|
| `source` | compilable ones join the compile set; the rest are produced but not compiled | **every compile edge of the declaring package waits for them** | protoc, a transpiler, a protocol/IDL generator |
| `check` | a stamp file, written by mcpp | runs **alongside** compilation; `blocking = true` makes the package's compile edges wait for it | clang-tidy, a format or ABI check |
| `object` | join the **link** set | the link edge consumes them | a resource compiler, `objcopy` embedding a blob, a generated `.def`, a pre-built `.o` |
| `artifact` | a new file | its *inputs* are link outputs, so it runs after the link | codesign, packaging, size budgets |
| `prepare` *(protocol 12)* | a stamp file, written by mcpp, plus one declared directory (`output_dir`) the command populates | **every compile edge and every link edge in the plan wait for it** — see below | installing a vcpkg manifest or a CMake subproject into a prefix, unpacking an SDK |

`artifact` is also the only role that may name `${mcpp.stage_dir}` — see
[Producing a distributable](#producing-a-distributable-pack_format--stage_dir-20269111)
below. The other roles run before or alongside the link, so there is nothing
staged for them to read, and mcpp refuses the placeholder rather than expanding
it to a path that happens to exist.

**Spell the role with the `mcpp::roles` constants** (protocol 12), not a bare
string. A build.mcpp that writes `a.role = mcpp::roles::prepare;` fails to
*compile* on an older engine, naming the missing constant — the same
compile-time signal `mcpp::deploy` and `mcpp::runtime_search_dir` give. An
engine from protocol 12 on refuses a role string that names none of the five,
listing them; before this, an unrecognised string was silently read as
`source`, which changed an action's meaning without a word. The frozen
surface (a hand-written `printf("mcpp:action=...")` program) may still spell
the string directly.

No phase machinery is involved. `object` and `artifact` are sequenced by
ninja's own file dependencies — which is also why an `artifact` action cannot
double-apply itself the way a naive "post-build hook" would. `source` and a
blocking `check` are sequenced by an order-only edge from the declaring
package's compile edges to that package's action outputs.

> **Why `source` needs the edge (mcpp 2026.8.30.2+).** A generated `.cpp`
> becomes an input of the edge that compiles it, so it was ordered for free. A
> generated **header** never does: it is reached through `-I`, and the depfile
> that would record it does not exist until a compile has already succeeded.
> Before this, an action whose outputs were all headers had a node in
> `build.ninja` that nothing could reach — not `default`, not the goal set, no
> consuming edge — so it never ran. The ordering is **per package**, because
> `include_dir` colours only the declaring package's own translation units.

mcpp writes nothing at an action's outputs: the action is their only writer
(mcpp 2026.10.10.1+). A generated translation unit enters the plan as declared
— its path and extension, and the modules its action says it provides and
imports — and is read only by the compile that consumes it. After
`--configure-only` a generated file does not exist yet, and
`compile_commands.json` names it ahead of its first build.

**An action whose command discovers its own dependencies declares a depfile**
(mcpp 2026.9.7.1+). `input()` fixes the edge's inputs when `build.mcpp` runs,
before the command has executed, so a compiler that learns its `#include` graph
by parsing the source has no channel to report it — and editing a file the
command merely *read* reruns nothing, leaving `mcpp build` green over a stale
artifact.

```cpp
a.depfile = dep.c_str();        // a path the command writes
a.arg("--depfile").arg(dep.c_str());
```

mcpp emits `depfile =` and `deps = gcc` for that edge, so ninja reads the file
and folds what it names into the edge's dependencies. Every device compiler this
matters for already emits one: `glslangValidator --depfile`, `glslc -MD -MF`,
`slangc -depfile`, `nvcc`/`clang` `-MD -MF`.

> **Do not also declare the depfile as an `output()`.** `deps = gcc` makes ninja
> consume and delete it after reading, so an edge that promised it as an output
> would be permanently dirty.

**A check's command does not have to write its stamp** (mcpp 2026.8.29.1+).
The verdict is the exit code; the stamp is bookkeeping the graph needs.
Before this, every check needed a wrapper script to touch the file — and a
command is an argv with no shell assumed, so that wrapper could not be
written portably at all.

**After a `check` or `prepare` command succeeds, every declared stamp is
newer than every input, whether or not the command wrote it** (protocol 12).
mcpp creates each stamp that is missing and sets the modification time of
each *existing* one to the present — unconditionally, not only when an input
changed — so a check whose command writes nothing (clang-tidy, an installer
run through a rule package) never re-runs merely because its own stamp
stayed older than an input it had already reacted to. A command that writes
its own stamp is unaffected: a file the command itself created or rewrote
during this run is exactly as new as the command left it, and touching it
again changes nothing a build reads — a stamp feeds no compile or link edge,
only the order-only edge described below. On failure nothing is written.

> A missing stamp does **not** fail the build. ninja leaves the declared output
> absent and re-runs that edge on every build afterwards, which looks like a
> passing check that is quietly never satisfied.

`object` (2026.8.7.1+) takes an optional `.target("name")`, repeatable. It needs
a name at all because, unlike `artifact`, it runs *before* the link and so has
no `${mcpp.target_file:…}` to infer one from; every name that matches no link
unit is an error, including one written next to a name that does match.

**Prefer omitting it.** With no target, the outputs attach to every image the
declaring package produces in this build — binary, shared library **and test
binary**. Test binaries are in that set because they link the same library code:
leave them out and `mcpp build` succeeds while `mcpp test` dies with `undefined
symbol` on the very symbol the action exists to provide. Naming them instead is
not an option — test link units are discovered from `tests/*.cpp`, so their
names are not in `mcpp.toml`, and a `build.mcpp` that spells one stops building
under plain `mcpp build`, where that unit does not exist.

If nothing in the build can receive the outputs (an archive-only package), mcpp
reports a degradation: the edge is reachable only through a link, so with no
link the command would never run and the build would say nothing.

> A pre-built object named in `[build].ldflags` also reaches the linker, and a
> file named there is an input of the link (see *Files a link reads* below), but
> the action's outputs are the files the build produces. For Windows resources
> specifically, use [`[resources]`](04-mcpp-toml.md) — `object` is the escape
> hatch for everything else.

#### Files a link reads

A link is run again when a file it reads changes. Its inputs come from two
sources (SPEC-004 §8.1):

1. **Files a link word names.** For each word of the link line — `[build]
   ldflags`, `mcpp:link-flag=` and what dependencies propagate — the candidates
   are the whole word, the part after `=`, each `,`-separated segment and the
   part after `=` within it, and, under the MSVC link dialect, the part after
   the first `:` of a word beginning with `/`. A candidate is an input when it
   is an absolute path naming an existing regular file or a file an action of
   the build declares. `@<file>` adds the response file and the absolute paths
   it lists, split into words by the rules of the tool that reads it: those of
   `CommandLineToArgvW` under the MSVC link dialect, where a backslash escapes
   only a quote, and a GNU driver's otherwise *(2026.11.19.1+)*.
   `--js-library=<file>`, `-Wl,--version-script=<file>`,
   `-Wl,-force_load,<file>` and `/DEF:<file>` are covered.
2. **The linker's report.** On an ELF target whose linker accepts
   `--dependency-file=<file>` (GNU ld from 2.35, gold, ld.lld), the link edge
   records the files the linker read, as a compile edge records the headers the
   compiler read: libraries found through `-L`/`-l` and files a linker script
   pulls in with `INPUT` are covered. Whether the linker accepts the option is
   measured once per linker and kept in the probe cache. When a project's
   `[build] ldflags` name `--dependency-file`, the linker writes that file, as
   it writes only one, and mcpp adds no option of its own: those links have
   rule 1 only, and the build reports it (`build/link-report`).

A relative path and a file that neither exists when the build is planned nor is
declared by an action are not inputs, unless the linker reports them.

**You must name the output files.** mcpp fixes the source set, the fingerprint
and the module graph during prepare, so an output whose *name* is unknown
cannot be built. Content may arrive later; names may not. A malformed action is
a hard error, never a silent skip.

**The lists have no declared size limit** (2026.9.13.1+). `inputs`, `outputs`
and `command` grow with what is declared; a generated tree of two hundred files
is two hundred `output` calls. Until 2026.9.13.1 the bundled module held each
list in a fixed array (8192 bytes of serialised JSON for `inputs` and
`outputs`) and refused a declaration that did not fit, so a consumer's
checkout depth decided whether a list of forty files was accepted. What
remains bounded is the **command at run time**, by the operating system's
limit on a process's arguments (128 KiB per argument on Linux, 32767
characters for a Windows `CreateProcess`); that is a limit on the tool's own
command line, and a tool that takes hundreds of files takes them through a
response file or a directory argument of its own. The engine's own guard
against it measures the command, not the edge: an action's inputs and
outputs are graph edges, never argv.

For a generated **module interface**, declare its interface too:

```cpp
a.output(gen.c_str()).provides("my.generated").imports("std").submit();
```

The plan takes the declaration as the unit's module interface, and the
compiler's own P1689 output checks it at build time — the trade
`[modules].scan_overrides` makes. A generated module interface without
`.provides(...)` has no BMI in the build, so an import of it fails; the build
reports such an action as degraded (`build-program/provides`).

#### Environment and working directory: `env` / `cwd` (protocol 13)

An action's command is an argv, not a shell line, so `NAME=value cmd` and
`cd dir && cmd` are not available to it. A generator configured through
environment variables, or one that must run in a particular directory, states
both on the action:

```cpp
mcpp::action a;
a.id   = "gen";
a.role = mcpp::roles::source;
a.env("GEN_MODE", "release")
 .cwd("tools")                       // relative to the package root
 .arg("./gen").arg(out.c_str())
 .output(out.c_str())
 .submit();
```

The engine's action wrapper sets them before it runs the command. Declared
inputs, outputs and the stamp are resolved when the plan is made and do not
move with `cwd`; the command's own arguments are passed unchanged, so a
relative path among them is relative to `cwd`. A variable's value is part of
the edge's command line, and changing it re-runs the action. An action that
declares neither keeps the protocol 12 command line byte for byte.

#### The authored file of a generated unit: `.origin()` (2026.11.23.1+)

An action that writes a transformed copy of a file a person edits (a source
with its imports rewritten, a module unit with a prologue added) names that
file with `.origin(...)`. The file is one of the action's inputs, and the
action's role is `source`:

```cpp
const std::string in = std::string(mcpp::manifest_dir()) + "/templates/core.cppm";
a.role = mcpp::roles::source;
a.arg("rewrite").arg(in.c_str()).arg(out.c_str())
 .input(in.c_str())
 .origin(in.c_str())
 .output(out.c_str())
 .provides("app.core")
 .submit();
```

The build database states the relation as `ide.generated[].origin`
([50](50-machine-output.md)), so an editor shows the authored file as the
unit's source. The engine does not infer the relation from the inputs. An
`origin` that is not among the inputs, or one stated on an action of another
role, is refused when the build program runs. A unit that declares the primary
name of a module in `.provides(...)` is that module's interface unit. When the
authored file is also listed in `sources`, both provide the module, and the
error that refuses the second provider names this relation.

#### A dependency's program in an action: `${mcpp.artifact:}` (2026.9.27.1+)

A dependency edge with `artifacts = ["<bin>"]` builds that program for the
consumer's target ([05](05-dependencies.md)). An action names it with
`${mcpp.artifact:<dependency>/<bin>}`, in its arguments and its inputs:

```cpp
a.arg("cp").arg("${mcpp.artifact:updater/updater}").arg(out.c_str())
 .input("${mcpp.artifact:updater/updater}")
 .output(out.c_str())
 .submit();
```

A placeholder that names no `artifacts` entry fails planning and is named in the
error.

#### Optional action progress (2026.11.5.1+, protocol 18)

Set `a.progress = true` in build.mcpp to enable telemetry for that action. The default is `false`; all five roles support it. The command receives `MCPP_ACTION_PROGRESS_FILE` when reporting is available and treats an absent or empty value as disabled. The path is encoded as UTF-8 on every host, including Windows.

The worker atomically replaces the file with its latest JSON snapshot, for example `{"v":1,"seq":2,"phase":"compile","done":3,"total":9}`. `phase` can be reported without a total. The build status displays the latest valid snapshot while the action runs. Counts describe work inside that action and do not contribute to the outer Ninja step count. The command's exit status and output checks determine success.

The runtime channel is allocated for this execution and is not a declared input or output. Editing the build program to enable telemetry can replan the build. Existing NDJSON build events retain their meanings. Snapshot fields, limits and ordering are specified in [SPEC-007 §3.1](specs/build-plugins.md#31-可选-action-进度协议-18).

### Deploying what the program generated: `deploy` (2026.9.12.3+, protocol 11)

`[runtime] deploy` (docs/04 §2.11) places a file that already exists in the
package at a path relative to the executable. It cannot name a file an
`action` produces one step later, because its `from` is resolved against the
package root and refuses an absolute path — and an action's declared output is
usually an absolute path under `MCPP_OUT_DIR`. `mcpp::deploy` is that same
placement, reached from a build program:

```cpp
import mcpp;

int main() {
    const std::string out = std::string(mcpp::out_dir()) + "/final/resources.bin";
    mcpp::action a;
    a.id   = "gen-resources";
    a.role = "source";                 // produced, not compiled — see `action` above
    a.arg("resource-compiler").arg("assets/").arg(out.c_str())
     .output(out.c_str())
     .submit();

    mcpp::deploy(out.c_str(), "myapp.resources");
}
```

- **`from` is a file, not a directory.** A generated directory whose members
  are unknown at prepare time cannot be a graph node, so a generated tree of
  N files is N outputs and N `deploy` calls.
- **`from` may be absolute or package-relative.** Passing an action's own
  declared output makes the copy edge depend on that action by construction —
  the edge's input is the action's output, and ninja orders them; nothing
  further has to be written to sequence the two.
- **`to` obeys the same rule as the manifest key**: `/`-separated, no `..`
  component, and `"."` names the executable's own directory. A path that
  breaks the rule is refused, naming the directive and the declaring package.
- **Replayed on a cache hit.** A `deploy` directive is persisted in the build
  cache like `runner` and `warning`; a cached run restores the file exactly as
  a fresh run would, even after `bin/` has been deleted by hand.
- **Staged by `mcpp pack`** at the same relative path beside the packed
  executable, in every format:

  | format | where `to = "myapp.resources"` lands |
  |---|---|
  | tar, dir, AppImage, MSI | `bin/myapp.resources/` beside the executable |
  | `.app` (macOS, iOS) | the bundle's executable directory |
  | `.apk` | `assets/myapp.resources/` |
  | web | the same relative path in the static directory, served beside `<name>.js`. A project that wants the files inside the `.data` preload instead links with `--preload-file <dir>@/<to>`, an ordinary link flag |

### A launch-time search directory: `runtime_search_dir` (protocol 12)

`runtime_search_dirs` (docs/04 §2.11) names a directory to search when the
artifact runs. It is a fixed TOML array, so it cannot name a directory a
build.mcpp only discovers — a vcpkg prefix's `bin/` (Windows) or `lib/`
(everywhere else), a Qt SDK's `bin/`, or a directory a `prepare` action
populates (below). `mcpp::runtime_search_dir` is that same declaration,
reached from a build program:

```cpp
import mcpp;
import std;

int main() {
    const std::string qtPrefix = locate_qt_prefix();   // however this
                                                        // package finds it
    // Import libraries live in `lib/`; the DLLs `mcpp run` and `mcpp pack`
    // need to find at launch time live in `bin/` on Windows.
    mcpp::link_search((qtPrefix + "/lib").c_str());
    mcpp::runtime_search_dir((qtPrefix + "/bin").c_str());
}
```

- **Joins `LinkIntent::runtimeSearchDirs` directly**, the same field
  `runtime_search_dirs` populates from TOML — not the retiring `[runtime]
  library_dirs`, which gains no directive of its own (docs/04 §2.11). A
  directive-declared directory reaches every reader of that field exactly as
  one written in `mcpp.toml` would: `mcpp run`'s loader path, `mcpp pack`'s
  closure search, and RUNPATH/rpath on ELF and Mach-O (never `-L` — a
  launch-time search directory is not a link-library search path).
- **`dir` may be absolute or package-relative.** A relative value resolves
  against the package root, like every other `AbsPath` directive
  (`include-dir`, `deploy`'s `from`).
- **The directory need not exist when this program runs.** A `prepare`
  action may populate it later, at build time — see below.
- **Reaches a consumer.** A dependency's declared directory joins its
  consumer's executable through the same merge the manifest key uses
  (`resolve_runtime_contract`, `plan.cppm`).
- **Replayed on a cache hit.** A `runtime-search-dir` directive is persisted
  in the build cache like `deploy` and `warning`; a cached run restores it
  exactly as a fresh run would.

### Construction whose file names are not known yet: the `prepare` role (protocol 12)

`source`, `check`, `object` and `artifact` all name their outputs at
submission, because mcpp fixes the source set, the fingerprint and the
module graph during prepare (`action`, above). Installing a vcpkg manifest
or a CMake subproject into a prefix, or unpacking an SDK, does not fit that
shape: the files construction writes are not known until the command runs —
often not even by name, only by *directory*. `prepare` is the role for
exactly this:

```cpp
import mcpp;
import std;

int main() {
    const std::string prefix = std::string(mcpp::out_dir()) + "/vcpkg-install";
    mcpp::action a;
    a.id   = "vcpkg:install";
    a.role = mcpp::roles::prepare;
    a.arg("vcpkg").arg("install").arg("--x-install-root").arg(prefix.c_str())
     .input("vcpkg.json")
     .output((prefix + ".stamp").c_str())
     .output_dir(prefix.c_str())
     .submit();

    mcpp::link_search((prefix + "/lib").c_str());
    mcpp::runtime_search_dir((prefix + "/lib").c_str());
}
```

- **Outputs.** One or more stamps, written by the engine exactly as for
  `check` (see the stamp rule above), and one declared directory,
  `output_dir(dir)`, which the *command* populates. **If the command
  succeeds and that directory does not exist or holds no file other than the
  action's stamps, the engine writes no stamp and fails the edge, naming the
  directory** — whether or not the command created it: a Qt `lupdate`
  action's directory, for instance, is an existing source tree it rewrites,
  not a fresh one. A stamp may lie inside the directory or beside it.
- **Ordering.** Every compile edge of the declaring package waits for it,
  through the same order-only edge a blocking `check` uses; so does every
  *link* edge in the plan, because a `runtime_search_dir` (or any other
  link-global directive) any package declares is merged into the one
  `LinkIntent` the whole plan's link lines share — a directory `prepare`
  populates has to exist before any link that might read it, not only the
  declaring package's own.
- **References to its products are names fixed at configuration time.** Once
  the directory exists, the build reads it *by directory*:
  `include_dir`/`link_search`/`runtime_search_dir` for the directory itself,
  `link_flag` for one file's full path inside it. Nothing about `prepare`
  changes what those directives already do.
- **Why a role, and not `check` with `blocking = true`.** A role is read by
  engine decisions the way `blocking` alone is not: labelling construction as
  verification would make it indistinguishable from a check the moment a
  future policy treats checks specially (SPEC-007 §3).
- **Progress lines** for a `prepare` action are labelled `PREPARE`, next to
  `CHECK`, `OBJECT`, `ARTIFACT` and `GENERATE`.

> **Do not read a `prepare` directory's contents while configuring.** A
> `rerun_if_changed`/`rerun_if_changed_glob` naming a path inside another
> package's (or this package's own) `prepare` directory reads a construction
> result while this program *configures*: correct on the second build, once a
> previous build has populated the directory, and wrong on the first. mcpp
> warns, naming both paths, rather than refusing — the program still
> configures correctly today. This is the pattern of watching an install
> prefix to place a first installation's libraries on the *next* plan;
> declare `runtime_search_dir` for the prefix instead, and let a `prepare`
> action do the installing.

### Producing a distributable: `pack_format` / `stage_dir` (2026.9.11.1+)

An `.msi`, a `.deb`, an AppImage and a signed `.app` are none of the four roles'
usual work and all of them are `artifact`: each consumes **link outputs** and
produces something a user installs. What the engine adds for them is a
mechanism and no format at all.

`mcpp pack --pkg-format <name>` resolves `<name>` through the resolved graph, the
same way `--target` reaches a triple the engine did not have to know
individually. `tar` and `dir` remain the archive shapes `mcpp pack` owns;
everything past them comes from a package.

A provider has two halves, and they must not be merged:

```cpp
import mcpp;
import std;

int main() {
    // Half one, unconditional.
    mcpp::provides_pack_format("appimage");

    // Half two, conditional.
    if (std::string_view(mcpp::pack_format()) != "appimage") return 0;

    const std::string out = std::string(mcpp::out_dir()) + "/app.AppImage";
    mcpp::action a;
    a.id   = "appimage";
    a.role = "artifact";
    a.arg(tool).arg("${mcpp.stage_dir}").arg(out.c_str())
     .input("${mcpp.target_file:app}")
     .output(out.c_str())
     .submit();
    return 0;
}
```

**Declare unconditionally, submit conditionally.** The declaration is what lets
the engine answer a question the requesting build cannot: `--pkg-format bogus`
names what *is* available, and `--help` says "any format the resolved graph
provides". Both read the set collected from a pass that asked for nothing. A
member that declared only when asked still works for its author — they always
pass their own format — and makes the set unknowable for everyone else. mcpp
refuses a format nothing submitted for, rather than reporting a pack that
produced no package.

**The program a provider assembles from.** A provider that wraps one program of
the package being packed states which, unconditionally, beside the declaration:

```cpp
mcpp::provides_pack_format("web");
mcpp::pack_program("app");          // protocol 19, mcpp 2026.11.16.1
```

`mcpp pack --pkg-format web` with no program named then packs `app`; a program
named on the command line outranks it, and a stated program the build does not
have is refused by the provider's name. When a provider submits nothing in the
second pass, the refusal lists the warnings it stated there (`mcpp::warning`,
`mcpp::report`) as its reasons, so a provider explains a decline with either and
not with its standard error, which mcpp shows only for a program that fails.

**`-o <directory>/` writes what the distributable reads beside it.** The
distributable is the output no other action consumes. With `-o <directory>/`, it
is written into that directory under its own name. The outputs it consumed that
lie below its own directory are written with it, at their places relative to it
(2026.11.24.1). For `web`, the page arrives with its `.js`, its `.wasm` and the
deployed files. Each destination is replaced, and nothing else in the directory
is touched.

**`mcpp pack --pkg-format <name>` prepares twice.** An `artifact` action is a ninja
edge and the staged tree is produced by mcpp *after* the link, so the tree
cannot be an input of the pass that built it. The first pass collects the
declarations and refuses an unknown format before anything is compiled; the
build and the staging then happen; the second pass sets `pack_format` and
`pack_stage_dir` and builds the edge the provider submits. Nothing in the
second pass is re-derived — the triple and the staged path are what the first
pass and the staging already answered.

**The staged tree is a bundle, not a root filesystem.** It is what
`--mode vendored` means: `bin/`, `lib/`, relocatable, rooted anywhere, after the
strip policy, the debug-symbol split and `include`/`exclude`. An AppImage, a
`.app` and an `.msi` want it as it stands. A format that wants an FHS tree
(`.deb`, `.rpm`) owns the re-layout, because which directory a file belongs in
is that format's knowledge and not the engine's.

**A library is staged as its package tree (since 2026.12.18.1).** `mcpp pack <lib>
--pkg-format <name>` hands the provider one leg's `mcpp.toml`,
`mcpp-package.json`, `interface/`, `include/`, `lib/<triple>/` (with its
`pkgconfig/` and `cps/` descriptions), `share/licenses/<package>/` and the root
release files; the sibling `.stage-manifest` says `closure = not-walked` with
the library reason and carries no `needs` lines. `mcpp-package.json` lists each
staged file with its `role` and `leg`; the provider decides the distribution
layout, and the staged shape contract is
[12 — Distribution packages](12-binary-distribution.md) and SPEC-014 §6, §8.1.
A library with more than one leg is refused a provided format before
compilation, so a provider always receives a single-architecture tree.
`${mcpp.stage_dir}` and `mcpp::pack_stage_dir()` name that tree in the second
pass, as they do for a program.

`mcpp pack --pkg-format dir` writes the same tree to a path and stops, which is how
a person inspects what a member will be handed.

**`mcpp pack` reports the artifact actions the request introduced.** An action
present whether or not a format was asked for — a codesign stamp, a size budget
— is not the distributable, and naming one would be a wrong answer that looks
like a right one. Nothing about the criterion is a property of the member: a
format that packages one named program and never reads the staged tree is
recognised exactly as one that consumes the whole closure. A format nothing
submitted for is refused by name.

**An action that names `${mcpp.stage_dir}` gains a dependency on the tree's
manifest.** mcpp writes `<staged tree>.stage-manifest` — a sibling, never a
member, so it does not travel inside anyone's installer — listing each staged
file's size and relative path. The dependency is added by the engine because
the use implies it: without it the edge is dirty only when a link output
changes, and a closure that grew a dependency's shared library while the
program's own bytes did not would leave the previous distributable in place,
reported as up to date.

**The manifest's first line is `closure = walked` or `closure = not-walked`.**
`mcpp pack` stages the program and its declared runtime
files before it resolves the artifact's dependency closure, so the tree can
exist without a complete one: a closure with a name that resolves to no file
the tree can carry (2026.9.14.2+), or a non-PE, non-Mach-O artifact packed from
a Windows host. `--pkg-format tar` and `--pkg-format dir` fail the command in that
case, since the archive IS the closure; a dispatched format receives the tree
regardless, with a second manifest line, `reason = <why>`. The `needs` lines
that follow the header state each needed name and what satisfies it
([50 — Machine Output](50-machine-output.md)), so a provider that places
libraries itself reads them rather than inferring the closure from `lib/`.

**A member that stages libraries of its own follows the strip decision
(2026.9.16.1+).** `mcpp pack` strips the program, every shared library the graph
built and the staged copy of the toolchain's runtime, and `--no-strip` and
`--debug-symbols` govern all of them. A provider that places further libraries
(an Android archive's native libraries) reads `mcpp::pack_strip()` (`"1"` or
`"0"`) and `mcpp::pack_debug_symbols_dir()` in the pass that submits, so one
switch governs every file in the package.

Commands are an **argv, not a shell string** (no shell is assumed — Windows has
none to rely on), and the only interpolations are a closed set:

| Variable | Value |
|---|---|
| `${mcpp.out_dir}` | the build output directory |
| `${mcpp.bin_dir}` | where produced binaries land: `bin/`, or, for an action a workspace member's build program declares, that member's product directory (2026.9.29.4+) |
| `${mcpp.compile_db}` | path to `compile_commands.json` (what clang-tidy's `-p` wants) |
| `${mcpp.contract}` *(2026.10.30.1+)* | path to the configuration's contract, `mcpp-contract.json`, beside its compile database: the compiler of each language with the words every unit is compiled with (target, sysroot, target-side headers, platform and profile flags), and the link driver, its words and the archiver. A foreign build system reads it to compile for the target as the engine does; a package's own include directories are not in it, nor the engine's C++ dialect and module words (`-std=`, `-fmodules`), which are its choice for its own units. Since 2026.11.7.1, link arguments describe the target configuration; the consuming package's link flags and libraries are excluded, since they can name outputs the foreign build has yet to produce |
| `${mcpp.target_file:<name>}` | the built file of target `<name>` |
| `${mcpp.objects:<name>}` *(2026.11.19.1+)* | the absolute path of a file listing the files the link of target `<name>` takes as explicit inputs — its objects, the objects of statically linked dependencies and of the standard module, not the libraries named by `-l` — one absolute path per line, in link order. `artifact` and `check` roles only; the list and every file in it are inputs of the action, so a recompiled object runs it again. `mcpp::objects_of("<name>")` returns the token (protocol 20) |
| `${mcpp.objects_rsp:<name>}` *(2026.11.19.1+)* | the same list in response-file quoting, for a tool that reads `@file` (`ar`, `llvm-ar`, `lib.exe`); a path with a space is quoted. `mcpp::objects_rsp_of("<name>")` returns the token |
| `${mcpp.stage_dir}` *(2026.9.11.1+)* | the tree `mcpp pack` staged, absolute. `artifact` role only, and only under `mcpp pack --pkg-format <name>` |
| `${mcpp.self}` *(2026.9.13.1+)* | the words that start the engine, absolute: a native engine is one word, the build directory's link to it *(2026.12.20.1; before, the engine's own executable)*; an engine that is an ok image is two, the build directory's runner named `okrun` and the image *(2026.12.22.1)*. Written as a whole element of a command, it expands to those elements; inside an element it is the first word, so a build program writes it as a whole element. An action's command is an argv with no shell, so a build program has no portable way to copy a file; the engine is present wherever a build runs, and `${mcpp.self} stage --verify content --output <dst> <src>` copies one file, creates the destination's parent, and writes only when the bytes differ. That argument shape is a contract from 2026.9.13.1 on; a build program that names it declares that release as its floor. `${mcpp.self} write --output <file> [--append <file>]... -- <line>...` *(2026.11.19.1+)* writes the lines after `--`, each followed by a newline, then the bytes of each `--append` file (declare them as the action's inputs), and writes only when the bytes differ |

The engine's own commands are bounded by one criterion (SPEC-007 R3.17): one
output, whose content the declared inputs and the argv decide, the same on every
run. `stage` and `write` meet it. Deleting, creating directories, globbing or
running several programs in order do not: a multi-step action is a program a
plugin carries, declared as a tool of one of its features (see *Host tools from a dependency*
below), not a vocabulary the engine interprets.

Every path a `${mcpp.*}` token expands to is spelled with **forward slashes**.
A token is spliced into the text the build program wrote, and that text spells
its own separators as `/`; a native spelling on Windows would put a `C:\…`
prefix beside that `/` inside one argv token. This is the spelling `mcpp` gives
the compiler, the archiver and every ninja node name, so
`${mcpp.out_dir}/gen/x.cppm` reads as one separator on Windows as well as on
POSIX.

The raw stdout protocol above remains the low-level substrate; `import mcpp;`
is the typed layer over it.

### Reading the resolved graph: `graph_file` (2026.9.16.1+)

`mcpp::dep_dir` answers by name for a dependency the package declares itself.
A framework that merges what every library contributes (resources, platform
sources, an Info.plist fragment) needs the libraries its application does not
name as well, in an order in which a later contribution overrides an earlier
one. `mcpp::graph_file()` names a JSON document that states the resolved graph:

```jsonc
{
  "kind": "mcpp.graph",
  "version": 1,
  "packages": [                        // dependencies before their requesters
    {
      "package": { "canonical": "spike.b@0.2.0", "namespace": "spike",
                   "name": "b", "version": "0.2.0", "source": "path" },
      "root": false,
      "requested_by": [ { "requester": "spike.a@0.1.0", "key": "spike.b",
                          "table": "dependencies" } ],
      "link": { "form": "static", "reason": "..." },     // a library only
      "manifest_dir": "/abs/path/to/b",
      "features": [],
      "targets": [ { "name": "b", "kind": "lib" } ],
      "metadata": { "demo": { "resources": "res" } }      // [package.metadata], verbatim
    }
  ]
}
```

- **The root package's program receives it; a dependency's program reads
  `""`.** The root decides the graph, and when its program runs every input of
  that decision is final, which is the reason `dep_linkage` is offered to it
  alone.
- **In a workspace plan each selected member's program receives the document
  of its own closure**, in which it is `root`, and `requested_by` lists the
  requests made inside that closure (2026.9.29.5+). The document, and so the
  program's re-run key, is therefore the same whichever members a command
  selects. The members' programs run dependencies first.
- **`[package.metadata.<tool>]` is the package's statement about itself.** The
  engine does not interpret the table. A path in it is resolved by the reader
  against the entry's `manifest_dir`, because only the reader knows which values
  are paths. Older engines ignore the table, so a published package may state
  it before its consumers upgrade. The document holds the tables as they are for
  the target of the build: one written for that target
  (`[target.<selector>.package.metadata.<name>]`, 2026.12.26.1+) stands in place
  of the general one.
- **The document's content is part of the re-run key.** Editing a dependency's
  `[package.metadata]` re-runs the root program; editing that dependency's
  sources does not.
- The entries are the `graph` section of `resolution.json` with four additions
  (`manifest_dir`, `features`, `targets`, `metadata`), from one derivation.

### The interface's name: `mcpp.core` (protocol 14)

The engine's build-program interface is named `mcpp.core`, which is the name the
specification (SPEC-007) gives to the layer. `mcpp` is its permanent equivalent:
the engine embeds both units, and the second consists of `export import mcpp;`.
A program may use either spelling, or both.

```cpp
import mcpp.core;   // the same symbols as `import mcpp;`
```

### Build information: the resolved toolchain (protocol 14)

A build program reads the resolved toolchain as a set of facts. mcpp does not
translate them for any foreign build system; a plugin that drives CMake, vcpkg,
Meson or make does. Every value is empty when it does not apply, and a role is
one of `cc`, `cxx`, `ld`, `ar`, `rc`, `as`, `mt`.

| Accessor | Value |
|---|---|
| `mcpp::tool(role)` | the row's tool for the role: the driver on a GNU-style row, the toolset's tools on the cl.exe row |
| `mcpp::abi_tool(role)` | the target ABI's native tool: on the MSVC ABI `cl`, `link`, `lib`, `ml64` and the SDK's `rc` and `mt`, whichever driver the row uses; elsewhere the same as `tool(role)` |
| `mcpp::tool_env()` | the environment the engine runs the ABI's tools with, one `KEY=value` per line (`INCLUDE`, `LIB`, `PATH` on the MSVC ABI) |
| `mcpp::toolset_identity()` | a path-free identity such as `msvc 14.44.35207; sdk 10.0.26100.0` or `clang 22.1.8` |
| `mcpp::msvc_instance_dir()` | the Visual Studio instance the MSVC toolset belongs to; empty for a managed toolset |
| `mcpp::ninja_program()` | a ninja program for a foreign build system: the one of mcpp's home, or the machine's where `[build] allow_host_tools` admits it |
| `mcpp::cxx_runtime()` | the program's C++ runtime contract: `self-contained`, `toolchain-coupled` or `host-coupled` |
| `mcpp::msvc_crt_linkage()` | on the MSVC ABI `static` (`/MT`) or `dynamic` (`/MD`), the value `place-dlls` reads |

The values enter the build program's context, so every build program runs once
more after an upgrade to the release that introduced them.

### Structured diagnostics: `mcpp::report` (protocol 14)

A diagnostic stated with `mcpp::report` is rendered in the engine's form: the
message, then an `impact:` line and a `help:` line. It reaches
`--message-format json` with the same fields, a `degraded` one fails the build
under `--strict`, and a cached run reports it again. `mcpp::warning(text)` stays,
and equals a diagnostic with a message only.

```cpp
mcpp::report({.severity = "warning",
              .message  = "the generator found no schema",
              .impact   = "no bindings are generated",
              .hint     = "add schema/*.proto"});
```

### Placing many files at once: `mcpp stage --list`

`mcpp stage --list <file>` places every `<source>\t<destination>` pair of the
file in one process. Each destination keeps the single-file semantics: an equal
destination is not written, a write goes out of place, and several sources for
one destination must agree. The engine places the deploy entries of a program
with one such edge when there are two or more; an action may call
`${mcpp.self} stage --list` as well.

```text
data/a.txt	bin/data/a.txt
data/b.txt	bin/data/b.txt
```

### The names of a plugin's modules

A module a build program imports may use the `mcpp.` prefix to state that it is
an mcpp plugin, under its package's own namespace. The engine warns when a
module outside namespace `mcpp` uses a reserved second segment or another
namespace; mcpp-index applies the same rule when it admits a package.

| Module name | Provided by |
|---|---|
| `mcpp`, `mcpp.core` | the engine |
| `mcpp.plugins.*`, `mcpp.deps.*`, `mcpp.rules.*`, `mcpp.dist.*`, `mcpp.tools.*` | packages in namespace `mcpp` |
| `mcpp.<namespace>.*` | packages in that namespace |

### A module behind a feature that is not enabled

When a build program imports a module that a dependency offers only behind a
feature, the error names the package and the feature:

```text
error: build.mcpp imports 'mcpp.rules.qt'
  provided by: mcpp.plugins, feature "rules-qt" (not enabled)
  help: enable it on the dependency edge: mcpp.plugins = { ..., features = ["rules-qt"] }
```

### `import mcpp;` is the surface that evolves (mcpp 2026.8.5.1+)

Two ways to talk to mcpp, and they carry **different compatibility promises**:

| | `import mcpp;` | hand-written `printf("mcpp:…")` |
|---|---|---|
| Compatibility | The module is **bundled in the mcpp binary** and recompiled by the mcpp that runs it, so program and engine can never disagree | Your string is frozen text; nothing checks it against the engine |
| New directives | Arrive as new functions | **Will not be added** |
| Unknown directive | **Hard error** | Warning, then ignored |

Programs using `import mcpp;` automatically announce the protocol version they
were built against (`mcpp:protocol=<N>`, emitted before `main` runs — it never
write it yourself). mcpp uses that two ways:

- A program announcing a **newer** protocol than mcpp understands is **refused**,
  with an upgrade hint. Continuing would silently drop directives the build
  depends on — and "the build succeeded but the flag never arrived" is the
  worst class of build bug.
- An **unrecognized directive is an error** rather than a warning, and the error
  names *both* possible causes. It cannot name one: the protocol number is
  stamped by whichever mcpp **compiled** the program, not carried by the
  package, so a package written for a newer mcpp arrives at an older one
  wearing the older engine's number. Two matching numbers therefore say nothing
  about whether the key came from the future.

A `printf`-style program announces nothing, so it keeps the historical
warn-and-ignore behaviour. That surface is **frozen at the eleven directives in
the table above** — it still works and will keep working, but new capabilities
land only in the typed API. Prefer `import mcpp;` for anything intended to
maintain.

#### A package that needs a newer mcpp

When a published package calls a typed function this mcpp does not have, the
compile error naming it is followed by:

```
       The `mcpp` build module this engine bundles does not have that name.
       Either the package was written for a newer mcpp (try `mcpp self update`;
       this is mcpp 2026.8.19.2), or the name is misspelled …
```

The package cannot handle this itself, and it is worth knowing why — the
obvious guard does not compile:

```cpp
if constexpr (requires { mcpp::runner("qemu"); })   // hard error when absent
    mcpp::runner("qemu");
```

A `requires`-expression over a **qualified name that does not exist** is
ill-formed, not `false`. So there is no in-language feature probe. A package
that adopts a new directive states its floor in its manifest,
`[package] mcpp = ">=<release>"` (mcpp 2026.9.28.3+, docs/04): an engine below
the floor stops before compiling anything and names the release to install. An
older engine ignores the key with a warning, and the diagnostic above remains
what it reports.

### `import std;` (mcpp 2026.8.2.1+)

A `build.mcpp` may `import std;` (and `import std.compat;`), alone or together
with `import mcpp;`:

```cpp
// build.mcpp
import std;
import mcpp;

int main() {
    for (auto const& f : std::vector<std::string>{"FOO", "BAR"})
        mcpp::define(f.c_str());
}
```

mcpp stages the **same** std module its own build uses, keyed on
(toolchain × standard × dialect) — so for an ordinary build this costs
nothing, the artifact is already there. A cross build (`--target …`) pays for
one extra std module, because `build.mcpp` compiles and runs on the *host*
while the project targets something else.

`#include` works; "Headers or modules" below states what it costs and the form
that replaces it.

### Headers or modules (2026.11.21.1+)

The recommended `build.mcpp` imports what it uses: the standard library as
`import std;`, the engine interface as `import mcpp;`, and its own shared code as
a module of a path package listed in `[build-dependencies]`. Two forms work and
are not recommended:

| Form | Instead | Reason |
|---|---|---|
| a standard or system header, `#include <cstdio>` | `import std;` | the header is parsed again by every compile of the program; the `std` module is built once per toolchain and standard and is shared with the main build |
| a header of the package or of a dependency, `#include "support/emit.hpp"` | a module of a path package in `[build-dependencies]`, imported | the package has an identity, can be shared by several programs and packages, and its BMI is built once |

The first build of a project says each form once, as a `note` of two lines
(`MCPP_BUILD_PROGRAM_INCLUDES_HEADER`), naming every package whose program uses
it; later builds do not repeat it until `mcpp clean` removes `target/`. A program
of an index package or a git dependency is not the project's to change and is
not reported. The form is read from the program's text; the note changes nothing
the build does.

A file the program's compile reads outside its package -- an absolute path,
`../shared/x.hpp` -- makes the build depend on this machine, and the package's
archive does not carry it. A build warns once per package and file
(`MCPP_BUILD_PROGRAM_READS_OUTSIDE`), and `mcpp publish` refuses such a file, and
a file of the package that HEAD does not track, with the reason
`build-program-unpublished-input`. A program's reads are limited to its package,
its `[build-dependencies]` and the store.

Every toolchain mcpp can build a host program with can build a `build.mcpp`,
including native MSVC — the module handling reads the same tables the main
build does, so `cl.exe`'s `.ifc` + `/reference` needs no separate support.

## A build program that runs as an image (releases after 2026.12.31.2)

Under a host platform whose programs are images (`--host-platform openkal-platform`,
[35](35-platforms.md)), a build program is an image that the
platform's runner starts. It runs on the same machine, but it is not a program of
that machine's system. Four rules keep a build program right in both forms; they
hold for a native program too.

1. **Ask `mcpp::host()` what the machine is.** `__linux__`, `_WIN32` and
   `__APPLE__` say what form the program was compiled in. mcpp warns
   (`build-program/system-macro`) when a program that runs as an image branches
   on one of them in its own source.
2. **A program is a list of words.** `mcpp::tool_command(pkg, tool)` answers the
   words that start a dependency's tool; `dep_bin` answers its path, which is
   enough for a program the machine starts itself.

   ```cpp
   import mcpp;
   int main() {
       mcpp::action a;
       a.id   = "protoc:foo";
       a.role = mcpp::roles::source;
       a.cwd(".");
       for (const char* word : mcpp::tool_command("protobuf", "protoc")) a.arg(word);
       a.arg("--cpp_out=gen").arg("proto/foo.proto").input("proto/foo.proto")
        .output("gen/proto/foo.pb.cc").submit();
   }
   ```

   `mcpp::xpkg_command(name, program)` does the same for a program of a package
   declared in `[xlings.dependencies]`: the runner of an image comes with the
   package, so the project declares nothing more, and a package published for
   openkal alone is started this way on every machine. Where the store holds a
   machine's own release of a version and another platform's (`1.0.0` and
   `1.0.0+openkal`), `xpkg_dir` and `xpkg_command` answer the machine's own.

3. **Declare tools and libraries** as payloads or dependencies; do not load them
   with `dlopen` or from a fixed path of a system.
4. **A command is an argument list.** A step that needs a shell declares the
   shell as a tool.

## Environment contract (mcpp 0.0.95+)

The running program receives the build context as `MCPP_*` variables
(Cargo's env-family equivalent), also exposed through typed readers:

| Variable | Typed reader | Value |
|---|---|---|
| `MCPP_TARGET` | `mcpp::target()` | resolved canonical triple (the `--target` triple under cross; otherwise the target the toolchain builds for, `x86_64-windows-gnu` for GCC on Windows, or the host triple; [21](21-the-target-triple.md)) |
| `MCPP_TARGET_OS` *(0.0.100+)* | `mcpp::target_os()` | the target's OS segment (`linux`/`macos`/`windows`) — no need to hand-split `MCPP_TARGET` |
| `MCPP_TARGET_ARCH` *(0.0.100+)* | `mcpp::target_arch()` | the target's arch segment (GNU spelling: `x86_64`, `aarch64`, …) |
| `MCPP_TARGET_ENV` *(0.0.100+)* | `mcpp::target_env()` | the target's env segment (`gnu`/`musl`/`msvc`); empty string when the triple has none (macOS) |
| `MCPP_TARGET_PROVIDER` *(2026.11.9.1+)* | `mcpp::target_provider()` | the provider the selection gave the target's identity (`openkal`, `musl-gcc`, `msvc`, ...; SPEC-016 §4); empty string for the host's own build |
| `MCPP_KERNEL_ABI_INTERFACES` *(2026.11.10.1+)* | `mcpp::kernel_abi_interfaces()` | for a package that states `requires = ["mcpp:kernel-abi=..."]` or `observes = ["mcpp:kernel-abi"]` (2026.12.13.1): the `provides-interfaces` of the resolved kernel-abi provider, joined by `;` (`openkal.fs;openkal.process;...`). Always set; empty when the provider states no list or the package neither requires nor observes the layer, which a program reads as "unknown" and answers by binding every interface |
| `MCPP_KERNEL_ABI` *(2026.12.13.1+)* | `mcpp::kernel_abi()` | for the same packages: the implementation the layer resolved to, as the package supplying it names it (`openkal` for an implementation of openkal); empty otherwise, and it may be empty where the system supplies the layer |
| `MCPP_KERNEL_ABI_PROVIDER` *(2026.12.13.1+)* | `mcpp::kernel_abi_provider()` | for the same packages: the package that supplies the layer, `<name>@<version>` (`openkal-linux@0.28.0`); empty when the system or an image's loader supplies it. The three are part of the build program's re-run key, so a change of the implementation re-runs the programs of exactly the packages that require or observe the layer |
| `MCPP_HOST` | `mcpp::host()` | the host triple |
| `MCPP_PROFILE` | `mcpp::profile()` | effective profile name (`dev`/`release`/…) |
| `MCPP_TARGET_SDK` *(2026.11.14.1+)* | `mcpp::target_sdk()` | the SDK the link names with `-isysroot` (a Mach-O link on a macOS host); empty when it names none. A package that supplies a stub of a system library supplies it only where this is empty: elsewhere the SDK's complete library is on the link |
| `MCPP_TOOLCHAIN_SYSROOT` *(2026.9.5.2+)* | `mcpp::toolchain_sysroot()` | the `--sysroot` mcpp passes to its own compiler, a paired system's base included (the MinGW-w64 base under llvm, 2026.12.20.1+); empty when it passes none. For a rule package that runs a **second** compiler — see "Driving a second compiler" above |
| `MCPP_TOOLCHAIN_BINUTILS_DIR` *(2026.9.5.2+)* | `mcpp::toolchain_binutils_dir()` | the directory mcpp names with `-B`; empty when it names none (a musl or MinGW payload brings its own assembler and linker) |
| `MCPP_CXX_STDLIB` *(2026.9.6.3+)* | `mcpp::cxx_stdlib()` | the C++ standard library the resolved toolchain uses — `libstdc++`, `libc++`, `msvc-stl`; empty when no toolchain resolved. A different question from `MCPP_TARGET_LIBC`, which is the C library |
| `MCPP_ACCEL` *(2026.9.5.2+)* | `mcpp::accel()` | the device axis of this build, resolved — `--accel` / `--no-accel` over `[build] accel` — in the wire form `cuda12.9+{sm_89} ptx>=89`; empty when the build asks for no accelerator. A rule package derives its own flags (`-gencode`, `--offload-arch`) from it, so the architecture set is written once, in the manifest. The same value feeds the `cfg(accelerator = "…")` layer key |
| `MCPP_LANGUAGE_MODULES` *(2026.9.7.1+)* | -- | `1` when the declaring package sets `[language] modules`, `0` otherwise. A rule that GENERATES a consumer-facing declaration reads it to choose between a module interface and a header, so a project states that once and never again. An older engine leaves it absent, which a rule reads as `0` -- the behaviour every consumer had before the variable existed |
| `MCPP_PKG_NAME` *(2026.9.7.1+)* | -- | The `[package] name` of the package this program builds. Every name a rule generates is derived from it: the module a consumer imports, the namespace the accessors sit in, the symbols in a generated header. Before it existed the closest available answer was the leaf of `MCPP_MANIFEST_DIR`, which is a directory name -- so a package named `vulkan-saxpy` in a directory named `app` generated `app.shaders`, and every `<something>/app/` in a workspace claimed the same module. Absent under an older engine, which a rule reads as a signal to keep its previous derivation |
| `MCPP_PKG_NAMESPACE` *(2026.9.7.1+)* | -- | The `[package] namespace`. Empty when the package declares none. A rule that must produce a name unique across an index uses the pair rather than the name alone, because package identity is `(namespace, name)` |
| `MCPP_PKG_VERSION` *(2026.9.11.1+)* | `mcpp::package_version()` | The `[package] version`. Every installer format states a version; without this the project had to restate it in the member's own options, where the copy drifts from `[package]` with nothing able to detect it |
| `MCPP_PKG_DESCRIPTION` *(2026.9.11.1+)* | `mcpp::package_description()` | The `[package] description`. Empty when the package declares none |
| `MCPP_PKG_LICENSE` *(2026.9.11.1+)* | `mcpp::package_license()` | The `[package] license` |
| `MCPP_PKG_AUTHORS` *(2026.9.11.1+)* | `mcpp::package_authors()` | The `[package] authors`, joined with `;`. Not `,`: an author entry is conventionally `Name <mail@host>` and a name may carry a comma, so a comma-joined list cannot be split back into the entries it was made from |
| `MCPP_PKG_REPO` *(2026.9.11.1+)* | `mcpp::package_repo()` | The `[package] repo` |
| `MCPP_TARGET_MIN_PLATFORM_VERSION` *(2026.9.12.3+)* | `mcpp::min_platform_version()` | The project's floor for this triple, in the platform's own words: on macOS, `[build] macos_deployment_target` or the engine's own default `14.0`; on iOS, `[build] ios_deployment_target` verbatim, empty when the project states none; on `*-linux-android`, `[target.<triple>] min_api_level`, or a fallback the resolved NDK payload states; empty on every other row. The value the effective triple carries, and part of the re-run key |
| `MCPP_PACK_FORMAT` *(2026.9.11.1+)* | `mcpp::pack_format()` | The `--pkg-format` value of the `mcpp pack` pass this program is part of; empty for every ordinary build. The empty value is the one that carries the meaning — a member gates its submission on this, so `mcpp build` has the graph it always had |
| `MCPP_PACK_STAGE_DIR` *(2026.9.11.1+)* | `mcpp::pack_stage_dir()` | Where `mcpp pack` has already staged the closure, absolute; empty when this build is not packaging. Read it to decide the shape of the work; write `${mcpp.stage_dir}` into the action, so the path in the graph and the path the program read cannot disagree |
| `MCPP_PACK_STRIP` *(2026.9.16.1+)* | `mcpp::pack_strip()` | `1` when the `mcpp pack` pass this program is part of strips, `0` under `--no-strip`; empty for every ordinary build. A member that stages libraries of its own follows it, so one switch governs every file in the package |
| `MCPP_PACK_DEBUG_SYMBOLS_DIR` *(2026.9.16.1+)* | `mcpp::pack_debug_symbols_dir()` | Where `--debug-symbols` sends the separated `*.debug` files, absolute; empty when they are discarded or the build is not packing |
| `MCPP_PACK_COMPRESS` *(2026.11.3.1+)* | `mcpp::pack_compress()` | The compression the command (`--compress`) or `[pack] compress` stated, as the flag spells it (`gzip`, `zstd:19`, `none`); empty when neither states one or the build is not packing. A package format a package provides decides what its container does with it: openkal-platform's `okb` stores its images compressed under `gzip` |
| `MCPP_DEVICE_SOURCES` *(2026.9.5.2+)* | `mcpp::device_sources()` | the device-kind sources (`.cu`, `.hip`, …) the package's effective `sources` match, package-root-relative, one per line; empty when there are none. The engine compiles none of them — the rule package this program imports turns each into an `mcpp::action`. Already narrowed: a `{ glob, accel }` entry the build does not cover contributes nothing, so `--no-accel` yields an empty list |
| `MCPP_OUT_DIR` | `mcpp::out_dir()` | a writable output directory owned by mcpp, one per configuration (target, profile, toolchain, accelerators, the package's features) and package, below the build's root: `target/.build-mcpp/out/<configuration>/<package>` (2026.10.10.1+). A script outside the build reads it from `resolution.json`, `graph.packages[].outDir` |
| `MCPP_MANIFEST_DIR` | `mcpp::manifest_dir()` | the package root (= CWD) |
| `MCPP_FEATURE_<NAME>` | `mcpp::has_feature("name")` | set to `1` per active feature (same `<NAME>` sanitization as the `MCPP_FEATURE_` compile macro) |
| `MCPP_FEATURES` | — | comma-separated active feature list |
| `MCPP_DEP_<NAME>_DIR` | `mcpp::dep_dir("name")` | the resolved install dir of each declared dependency (the qualified `namespace.name`, the canonical name, **and** the namespace-stripped spelling when it is unambiguous; same `<NAME>` sanitization as `MCPP_FEATURE_`). Received by dependencies' build.mcpp **and** the root project's (the root runs after dependency resolution, 0.0.100+) |
| `MCPP_DEP_<NAME>_LINKAGE` *(2026.9.15.2+)* | `mcpp::dep_linkage("name")` | the link form each dependency takes in this build, `static` or `shared`, under the names `MCPP_DEP_<NAME>_DIR` uses; empty for a dependency with no library form. The value is the resolution that decides what is linked, so a generated loader entry or `dllimport` declaration follows it. Received by the **root project's** build.mcpp only: the root decides every dependency's form, and a dependency's program runs before packages discovered after it, whose programs supply facts the answer depends on, so `dep_linkage` is always empty there |
| `MCPP_GRAPH_FILE` *(2026.9.16.1+)* | `mcpp::graph_file()` | the resolved dependency graph as a JSON document, packages in dependency order, each with its manifest directory, features, targets and `[package.metadata]` (see [Reading the resolved graph](#reading-the-resolved-graph-graph_file-20269161)). Received by the **root project's** build.mcpp only; the document's content joins the re-run key |

These values are folded into the re-run key **unconditionally** — changing the
target, profile, or feature set re-runs the program without any
`rerun-if-env-changed` declaration.

### Testing a program's logic: `mcpp::context` (mcpp 2026.11.8.1+)

Every typed reader reads through one function: within a `mcpp::context`, the
values the context states, the innermost first; a name it does not state from
the context around it, then from the environment. A test of a build program's
or a plugin's logic states the engine's values in its own process instead of
changing its environment:

```cpp
mcpp::context engine({{"MCPP_TARGET_OS", "windows"}, {"MCPP_FEATURE_FAST", "1"}});
expect(choose_flags() == "/O2");
```

A context belongs to the thread that made it and ends with its scope. It holds
up to 64 values and does not copy the strings it names, which outlive it
(literals do).

### Text is UTF-8 in both directions (mcpp 2026.9.26.1+)

Every path and value mcpp passes to the program is UTF-8, and mcpp reads every
directive the program prints as UTF-8. On Windows the program is linked with the
application manifest that `mcpp.exe` itself carries, which sets its ANSI code page
to UTF-8 on Windows 10 version 1903 and later: its environment, its arguments and
the narrow strings it prints are UTF-8 there without any conversion in the
program. On Linux a file name is bytes, and a program that lists a directory
prints whatever bytes it finds.

A directive line whose text is not UTF-8 is refused, whatever protocol the
program announces, and the refusal names the directive's key. Its value would
reach `build.ninja` as bytes that name a different file, so nothing of it is
applied. Lines that are not directives are not examined.

### `PATH` — the environment the project declared (mcpp 2026.8.25.1+)

A project that declares `[xlings].subos` runs its build programs with that
environment's `bin` at the front of `PATH`:

```
PATH=<the declared environment's bin>:<the PATH mcpp itself was started with>
```

so a bare command name in a build program resolves inside the environment the
project named, on every machine that builds it.

**Only for projects that declare one.** A project with no `[xlings].subos`
gets the `PATH` mcpp was started with, byte for byte. A shared directory in
front of every project would make what a build sees depend on what else had
been installed on that machine — two projects on one machine would agree with
each other, and the same project on two machines would not.

Why it is a prefix and not a replacement: a build program legitimately calls
`git`, `python3` or a shell, none of which live in a sub-OS. Front position
makes the declared environment the default answer; the host stays reachable
behind it.

**`command -v` answers about the machine, not about this build.** Before
this, a program asking `PATH` for a declared tool could get an unrelated one —
measured on `qemu-system-riscv64`, where the answer was a shim that reports
"is not installed in this subos" when executed, while a working copy sat in the
project's own environment and was not on `PATH` at all.

The selection is the one [chapter 8](91-toolchain-internals.md) already
describes — the same declaration that decides which C library the project links
against, delivered to one more consumer. See
[chapter 17](23-the-project-environment.md) for what a declared environment is
and when to want one; `examples/07-project-subos/` is a working project.

### The inherited `PATH` *(mcpp 2026.12.9.1+)*

The `PATH` suffix a build program inherits — the `PATH` mcpp itself was started
with, including that suffix on the `PATH` line inside `MCPP_TOOL_ENV` — is
visible to the program and is not part of the home output directory's identity.
Two values of that suffix share one directory when the program's outputs are
otherwise the same. A program that names the variable makes the value part of
the identity, and each value has its own directory:

```
mcpp:rerun-if-env-changed=PATH
```

The first run that names it stays in the directory of the unnamed contract.
The next run of the same value uses the directory that includes the name.

A variable of the contract itself is the exception. Apart from `PATH` and
`MCPP_TOOL_ENV`, every contract variable (`MCPP_TARGET`,
`MCPP_KERNEL_ABI*`, ...) reaches the program under the value mcpp gives it, and
that value is already part of the re-run key and of the directory's identity.
Naming one with `rerun-if-env-changed` changes neither, and the name is not
recorded: the caller's own value of that variable never reaches the identity.

## Writing a rule package

A rule — "run protoc over these `.proto` files", "run clang-tidy over these
sources" — belongs in a package, not copy-pasted into every consumer's
`build.mcpp`. The mechanism is a library in the consumer's
`[build-dependencies]` (*Libraries of a build program*); this section is about
the shape of what goes inside.

The guidance below generalises from `mcpplibs.grpcgen`, the first such package,
with each of its traits judged individually. It is guidance and not a rule
because none of it admits a criterion the engine could check.

**Every device source must reach an action** *(2026.9.5.2+ contract, enforced
from 2026.9.6.5)*. A device-kind file is the one source the engine has no
compile rule for: it is handed to the package's build program through
`MCPP_DEVICE_SOURCES` and comes back as an action, or it is not compiled at
all. mcpp refuses a build in which one did not, naming the files:

    error: `opkit`: device sources that no action compiles:
             src/backends/cuda/saxpy.cu
             src/backends/vulkan/saxpy.comp

The criterion is the action **inputs**, not that a build program ran: a program
that ran and claimed nothing is the common case, because a rule takes the
extensions it knows and leaves the rest. It is also the condition an action
needs anyway — one that compiles a file it does not declare as an input does
not rerun when that file changes — so a rule that satisfies it is a rule that
rebuilds correctly. What it replaces is an undefined reference at the link
naming a symbol and never the file, and for a `kind = "lib"` target not even
that, because an archive is not resolved.

**A rule takes the extensions it claims.** `mcpp::device_sources()` is the
package's whole device set, and every rule in one build program reads the same
value. A project with two backends puts a `.cu` and a `.comp` in that one list,
so a rule that consumes all of it hands its compiler a file the compiler does
not accept. A rule selects by extension, and returns without complaint when
this build names no backend it serves — a build program with several rules
calls them all.

**An import nothing provides is refused by name.** A build program may import
`std`, `std.compat`, the engine interface `mcpp`, and the public modules of the
libraries its package uses. Anything else is refused before the compiler is
reached, with the entry that would make it importable:

    error: build.mcpp imports 'mcpp.rules.spirv', and no build dependency provides it.
           ...
             [build-dependencies]
             <namespace>.<name> = { version = "..." }      # or `host-module = true` beside `tools`
           declared without its library: mcpp.plugins (in [build-dependencies])

**The module name is declared by the rule's source, and `mcpp.*` is reserved.**
A module is imported under the name its interface unit declares, not
under the package name, so `export module mcpp.rules.spirv;` is what a consumer
then imports. Official plugins live in one package, `mcpp:plugins` (repository
`mcpp-community/mcpp-plugins`): rule packages are named `mcpp.rules.<x>`,
build-time utilities `mcpp.tools.<x>`, and each member is selected by a feature
of that package (*Several modules behind features*). `mcpp.build.*`
is the engine's own module family and is not used for plugins. The engine
cannot tell who is official, so it keys the check on the package *namespace*
and warns when the two disagree —

    warning: build rule 'mcpplibs.plugins' declares the module
    'mcpp.rules.spirv'; the 'mcpp.' prefix is reserved for rules maintained by
    the mcpp project.

Nothing breaks; the name claims an origin the package does not have. A rule
outside the project picks its own prefix.

**A tool is not a rule, and a distributable is neither.** Three kinds of work,
and the member's prefix says which of the three questions it answers:

| Prefix | Question | Compiles a TU | Runs in the build program |
|---|---|---|---|
| `rules-*` | how is this translation unit compiled | yes | no |
| `tools-*` | what does the build program need to do itself | no | yes |
| `dist-*` *(2026.9.11.1+)* | what comes out of the link, and in what form a user installs it | no | no |

A rule states how a translation unit is compiled by a compiler mcpp does not
drive: it submits an action and the engine schedules it. A tool states
something the build program needs that no compiler performs, and does it while
the program runs. `mcpp.tools.embed` (feature `tools-embed`,
mcpp 2026.9.5.4+) is the first: it writes a data file into a header the program
compiles in, as a byte array or a 32-bit word array, and rewrites nothing when
the content is unchanged, so calling it unconditionally costs no rebuild.

A `dist-*` member fits neither definition. It does not compile a translation
unit and it does not run while the build program runs: it consumes link outputs
and produces something a user installs, through an `artifact` action and
`mcpp pack --pkg-format <name>`. The prefix matters because the taxonomy is
load-bearing — a consumer reading `rules-wix` would expect a compiler and a
translation unit, and there is neither.

`examples/09-heterogeneous/cuda` and
`examples/09-heterogeneous/vulkan` consume `mcpp.rules.cuda` and `mcpp.rules.spirv`
from `mcpp:plugins`, the way any project does.

**Layers must not have a cliff, and each layer must be the composition of the
one below it.** `generate_all(opt)` *is* `submit(plan_all(opt))`, and
`.grpc = true` *is* `.plugins = {cpp()}`. Past two knobs a consumer who cannot
descend writes sixty lines by hand to work around the rule, and those sixty
lines then drift away from it silently.

**Expose a plan/submit pair.** The bottom layer has to hand back the planned
edges so a consumer can modify them and submit them again. This is the
mechanism that makes the previous paragraph true; it is not a naming
preference.

**Do not reproduce truth the engine already holds.** mcpp writes every action's
full argv into `build.ninja`, recoverable with `ninja -t commands`. A second
source of that would only drift. What a rule owns is the other half — which
knobs produced the command — and that belongs in each edge's `description`.

**Failure and advice use different channels.** mcpp prints what it captured
from a build program only when the program exits non-zero, so a failure writes
to stderr and returns non-zero. A message that must be seen on a *successful*
build has to go through [`mcpp::warning`](#warning--succeeding-and-still-being-heard-20268212);
stderr on success is discarded, which means the wrong channel is silent on
exactly the builds that needed the message.

**One `(name, version)` names one payload.** mcpp identifies an installed
package by that pair, so a repackaged rule that keeps its version string does
not trigger a reinstall and the consumer keeps running the old rule with no
diagnostic. Which numbering scheme to use is the author's call — versioning in
lock-step with the wrapped tool is legitimate when the two ship from one tag,
and tells a consumer something true — but a payload change is a version change.

**Test it through a consumer.** A rule is consumed only by a `build.mcpp`, so
compiling it proves nothing. Its test is an example project that depends on it,
builds, and asserts on the produced artefact.

## Dependencies' build.mcpp (mcpp 0.0.95+)

A dependency that ships a `build.mcpp` gets it compiled and run too (the
Cargo `build.rs` model — building a package means trusting its build program),
after its features are resolved and before the source scan. Scope follows
Cargo: `cxxflag`/`cflag`/`cfg` directives color **only that package's own
TUs**; `link-lib`/`link-search` reach the final link. Its artifacts (binary,
cache) live in the **consuming project's**
`target/.build-mcpp/deps/<pkg>@<ver>/` and its `MCPP_OUT_DIR` in that project's
`target/.build-mcpp/out/<configuration>/<pkg>` — a registry package root is
shared across projects (and may be read-only), so it is never written to;
relative `generated=` paths resolve against `MCPP_OUT_DIR`, not the package
root.

### A library that is also built standalone: emit an absolute path

Those two rules — project root for the root package, `MCPP_OUT_DIR` for a
dependency — mean a *relative* `generated=` cannot be right in both roles. A
library is built standalone by its own CI and consumed from the registry by
everyone else, so it plays both.

Writing into `MCPP_OUT_DIR` and emitting the bare filename works as a
dependency and fails at the root with:

```
error: build.mcpp declared generated source 'foo.cppm' but it does not exist after the run
```

Write to `MCPP_OUT_DIR` (the package root may be read-only) and emit the
**absolute** path:

```cpp
const auto out = std::filesystem::path(mcpp::out_dir()) / "foo.cppm";
// ... write it ...
mcpp::generated(out.string().c_str());
```

`mcpp::out_dir()` is always absolute, so this is correct in both roles and
needs no branch on which of the two applies.

A generated **module interface** is fine here: `.cppm` goes through the same
scan as any other source, so a generated file declaring `export module …` can
be imported by the package's own TUs.

## Incremental: observed and declared inputs (no needless re-runs)

mcpp does **not** re-run `build.mcpp` on every build. It caches the program's
directives and re-runs only when something it depends on changed. Its inputs are
of two kinds.

**What the program's compile reads is observed** (2026.11.21.1+). The files the
compile of `build.mcpp` read -- a header it includes, a file it embeds -- are
taken from the compile's dependency record (a GNU depfile; cl.exe's
`/sourceDependencies`), as the main build takes them. A file of the store (the
toolchain, an index package) or of a `[build-dependencies]` package is named by
that package's identity already and is not recorded. An edit of a recorded file
compiles the program again and runs it again, on the fast path too and after
`target/.build-mcpp` is deleted. A file is compared by its size and modification
time, and by its content when either moved. The record follows the compiler:
a header found at a new place on the include path, and a change below a system
include directory (`gcc@system` reading `/usr/include`), are not observed, as for
the main build.

**What the program reads when it runs is declared**:

- the `build.mcpp` source itself and the toolchain are inputs without a
  declaration,
- any file declared with `rerun-if-changed`,
- any env var declared with `rerun-if-env-changed`,
- (or a `generated` output / `source=` selection went missing),
- (or the cache was written by an mcpp that interpreted a directive differently
  — the entry carries a format **epoch**, and a foreign one re-runs the program
  once instead of replaying values under the wrong meaning).

So **declare what the program reads at run time**: if the program opens
`config.h` or reads the `USE_FAST` variable, emit
`mcpp:rerun-if-changed=config.h` / `mcpp:rerun-if-env-changed=USE_FAST`. No
host offers a portable way to observe what a process opens, so this stays a
contract: the program's input/output is explicit, and incremental builds stay
correct. A declared file is compared as an observed one is.

A program that runs or fails has one line, written when it finishes
(2026.9.30.1+): `build.mcpp <package>  ran <time>` when it was compiled or run
(with `--verbose`, `compiled <time> · ran <time>`), and `failed` when it failed.
A program whose result is reused did no work and has a line, `build.mcpp
<package>  cached`, under `--verbose` only. While programs run, the status row
reads `Running` with the programs finished and scheduled, and names the running
program with its state (`compiling` or `running`) and a clock.

**A workspace's programs are compiled at the same time and run one after
another** (2026.10.1.1+). A member's program runs after the programs of the
members it depends on, because it reads their directives, and that order is
kept: the directives are applied in it, so the plan, and with it `build.ninja`,
is the one a build that compiled the programs one by one would write. The
compiles have no such order, so every program whose result is stale is compiled
at once, up to the job count (`--jobs`, `MCPP_JOBS`, `[build] jobs`). The
`compiled` time of a program includes preparing what it imports, which is no
longer left to `plan`. A compile's output is printed whole; when several
programs fail to compile, the failure reported is the first in the order the
programs run in, whichever compile finished first.

## Host tools from a dependency (mcpp 2026.8.5.1+)

A package can build a binary its consumers need *at build time* — `protoc`, a
`grpc_cpp_plugin`, `flatc`, `moc`, a transpiler. Ask for it on the dependency:

```toml
[dependencies]
protobuf = { version = "35.1",   tools = ["protoc"] }
grpc     = { version = "1.83.0", tools = ["grpc_cpp_plugin"] }
```

Each name must be a `kind = "bin"` target of that package. mcpp builds it **for
the build machine** and hands `build.mcpp` its absolute path as
`MCPP_DEP_<PKG>_BIN_<TOOL>` — read it with `mcpp::dep_bin("protobuf", "protoc")`
(see [30 — build.mcpp](30-build-mcpp.md)).

Four properties worth knowing:

- **Always a host binary.** Under `mcpp build --target <triple>` the tool is
  still built for *this* machine, because a code generator has to run here. It
  is a separate, host-targeted sub-build — the tool package's own `[toolchain]`
  and its own dependency resolution apply, and none of it has to agree with
  the consuming build. That is safe precisely because an executable has no ABI
  contact with the consuming code.
- **One version axis.** The tool's version *is* the dependency's version, so
  a `protoc` that does not match its runtime is not expressible. (This is the
  problem with packaging the tool separately, and it is the failure mode that
  bites at run time rather than compile time.)
- **Default off.** Nothing is built unless someone asks; the cost is the
  consumer's to pay. A package gates the expensive part with
  `[features]` + `required_features` (protobuf's `protoc` needs libprotoc's
  ~157 extra TUs, which the runtime's users must not compile).
- **Cached globally**, keyed on the package's source × host toolchain ×
  features × its own dependency closure — built once per machine, not once
  per project.

**The key holds the source, in the form each source kind can offer.** A
published version is immutable, so for a tool that arrives from an index the
version alone identifies its sources. A `git` tool is keyed by the commit it
resolved to. A `path` tool has no version that moves when its sources do, so
it is keyed by the digest of its tree's content, the identity the dependency
cache uses ([04 §2.10](04-mcpp-toml.md)): every regular file's relative path
and content, with `target/`, `.git/`, `.mcpp/`, the compile database and a
subdirectory with its own `mcpp.toml` excluded *(2026.11.19.1+; before, each
file's path, size and modification time)*. An edit to the tool's emitter
therefore reaches the consumer on the next build, and so does its reversal,
while a tree whose content did not change is a store hit and is not rebuilt,
also after a checkout or a copy that changed every modification time. Measured
on [`examples/12-a-new-device-language`](../examples/12-a-new-device-language/);
before this rule the key held the version alone and a change to the emitter
left `mcpp run` printing the previous answer until the version was bumped.
An entry records the trees that use it, as a `path` dependency's entry does
([09](09-commands-by-scenario.md)): when an edited tree writes or hits the entry
of its new digest, it is withdrawn from the entries under the previous digests, and an
entry left with no user is removed *(2026.11.27.1+; before, the entry built from
the same tree under the previous digest was removed whoever used it)*. `mcpp
cache clean` empties the store, which lives at
`<mcpp cache dir>/tool/<index>/<name>@<version>[+<source>]/`. The store is shared
under every `--cache` mode: `local` and `off` apply to the dependencies a tool's
build compiles, not to where the tool is kept.

**An entry also states what the tool's build read (2026.12.29.2+).** The digest
of a `path` tool is taken before the build and is not what the build reads: it
holds the headers no unit of the tool includes, and does not hold one behind a
link outside the directories of headers. The entry lists the files the compiles
read, with their contents, and is served while they hold them.

- A file among them that changed builds the tool again, wherever it lies and
  however it was reached. The units that did not read it are placed from the
  unit cache.
- An edit of any other C or C++ source or header leaves the entry in use. The
  tool keeps its path, so an action that runs it does not run again.
- A file added, removed or renamed in the package's tree, and an edit of a file
  of any other kind, build the tool again.

Where the tool's build runs a build program, an action or a resource script,
no record names what that step read, and the entry serves the digest it was
built under alone. The entries of an earlier mcpp are built again once
(mcpp#1174).

**An entry holds the tool and the shared objects it loads (2026.11.27.1+).** A
tool whose link reads a shared library its own build produced -- a package of
its graph linked `shared` -- loads that library from its own directory, which
its RPATH names as `$ORIGIN`. The entry holds the executable and each such
library with its aliases, published by one step, and lists them in the entry's
`shared-objects`; an entry that lacks one of them is not valid and is built
again. Before, the store published the executable alone, and such a tool failed
to start from the store (mcpp#535).

**The paths a tool build writes are bounded (2026.9.15.2+).** The sub-build
runs in `<mcpp cache dir>/tool/.build/<hash>/`, a directory named by the tool
and the consuming project rather than nested inside the entry, and it is
removed once the binary is published. The name does not hold the content of a
`path` tool's sources (2026.12.29.2+), so the unit cache, which keys a unit by
the directory it is compiled in, serves the next build of an edited tool. A source that a build program selects
from outside its own package, such as a file under a dependency's root named
with `mcpp::source`, is compiled to
`obj/<package>/__pkg/<owning package>/<path inside that package>`, or to
`obj/<package>/__ext/<hash of its directory>/` when no package contains it, so
its address does not grow with the distance between the two packages. On
Windows, the engine's own build steps (`dyndep`, `stage`, the BMI edges,
`coff-def` and check stamps) open their files through extended-length paths.
Before these changes a tool's scan output reached 271 characters on a Windows
runner and could not be read (#641).

The action's own tracking is separate from the store's key. An action that
declares the tool among its inputs re-runs when that file's bytes change,
measured by overwriting the binary in the store: the artifact followed.

### `[tools.overrides]` — use an existing binary

```toml
[tools.overrides]
"compat.protobuf:protoc" = "/usr/bin/protoc"
```

or, without editing the manifest (CI, distro packaging):

```bash
MCPP_TOOL_PROTOBUF_PROTOC=/usr/bin/protoc mcpp build
```

An override **skips the build entirely**. Every comparable system provides this
escape hatch (vcpkg's `VCPKG_HOST_TRIPLET`, CMake's `LLVM_NATIVE_TOOL_DIR`,
Qt's `QT_HOST_PATH`), and for the same reason: a tool that cannot be built from
source on this machine must not be a dead end. It is deliberately **not** part
of the cache key — an override is an escape hatch, not a reproducible input.

### Libraries of a build program: `[build-dependencies]` (mcpp 2026.10.11.1+)

Build-only libraries supply layers and requirements to the build-program sub-build. They do not select the final artifact’s ABI, including when reached transitively (2026.11.5.1+). A package also reached through an ordinary dependency retains its target instance.

A rule (say "run protoc over these `.proto` files") is written once, as an
ordinary mcpp library package, and so is any library a build program needs —
a TOML parser, a formatter. A build program uses a library its package names
in `[build-dependencies]`:

```toml
[build-dependencies]
tomlplusplus = "3.4.0"
protobufgen  = { version = "0.1.0" }
```

```cpp
// build.mcpp
import std;
import mcpp;
import tomlplusplus;
import protobufgen;
int main() {
    auto cfg = toml::parse_file("codegen.toml");
    return protobufgen::generate({cfg["schema"].value_or("schema")}) ? 0 : 1;
}
```

The entry asks for the library unless it lists `tools` or `artifacts`, so it
does not write `host-module = true`; that key asks for the library beside
them, and `host-module = false` declines it (05 — Dependencies and Resolution). A library a dependency hands on
with `reexport = true` is used the same way.

#### The build programs' graph

A build program is a program of the build-program configuration. Its main file
is `build.mcpp`, and its dependencies are the libraries above. The build
programs of one build that share a host toolchain and a C++ standard are the
members of one workspace, written to

    <workspace>/target/.build-mcpp/host/<group>/

and planned and built by mcpp like any workspace: each library is compiled as
the package it is — its include directories, defines, features, its own
dependencies and its implementation units — and `build.mcpp` is compiled by
the same plan, so a BMI and the program importing it agree on standard,
dialect and compiler by construction. A library several programs use is
compiled once for them, and a program of another standard is in another graph.
Each build program resolves its own `[build-dependencies]` (05 — Dependencies,
*Each build program resolves its own build dependencies*); programs that hold
one package at different versions are in different graphs,
`<group>-<digest>`, named by those versions (mcpp 2026.11.19.1+), and a
program that holds none of them stays in `<group>`. The programs of the build
are compared among themselves: under `mcpp test`, a development dependency's
program does not move them to another graph.
`mcpp build` in that directory reproduces the compile of the build programs.
The compiled program is also placed beside its package's run record, as
`target/.build-mcpp/build.mcpp.bin` (`build.mcpp.exe` on Windows), to be run by
hand with an environment of one's choosing.

A program is compiled when its **identity** changes: the engine version, the
host toolchain, the standard, the program's text, and every package of its
graph — name, version, source, the features of its build-program instance, and
the content of a source tree that can change in place (a `path` package or a
workspace member). An edit to a header a library includes therefore compiles
the program again and runs it again. When the identity of every program stands,
the graph is not planned. A program's run is cached on the identity and on its
declared inputs (*Incremental: declared inputs*).

Where the compiled packages are kept follows the dependency cache's rule
([04 §2.10](04-mcpp-toml.md)):

| Package | Kept in | Reason |
|---|---|---|
| the engine interface, `mcpp` and its `mcpp.core` alias | the global cache: `$MCPP_HOME/build-cache/v1/pkg/_engine/mcpp-build-module@<mcpp version>/<key>/` | its text is the engine's, written once per version to `$MCPP_HOME/engine/<version>/modules/` |
| an index package whose sources are in the immutable store | the global cache: `…/pkg/<index>/<package>@<version>/<key>/` | a name and version identify the bytes |
| a `path` or `git` package, or a workspace member | the build programs' graph under `<workspace>/target/` | its sources can change without its name and version changing |

`mcpp why build-programs` lists each graph, its programs, the libraries each
uses, the identity it was compiled from and its binary; `--verbose` states,
for each program, whether its identity stood. `mcpp emit build-database`
describes the graph to an editor (SPEC-005: the sets `<package>:build`,
`<package>:host` and `mcpp:core`).

#### Module names

**The module name is what the library's source declares** (mcpp 2026.8.29.1+).
`export module acme.rules.protobuf;` is imported as `acme.rules.protobuf`,
whatever the package is called. A build program imports the public modules of
the libraries it uses (SPEC-008): the interface root and what it re-exports,
and the units an active feature adds; another exported module draws the
warning a target build gives (W3).

**Two libraries of one program may not declare one module name.** `import`
addresses the module, so the two are indistinguishable to the compiler. mcpp
refuses this before compiling, naming both packages and both interface paths.

**`mcpp.` is reserved for modules maintained by the mcpp project**
(SPEC-007 R9.6). A module name under that prefix from a package outside the
`mcpp` namespace produces a warning naming both, and the build proceeds.

A build program that imports a module no library provides, a module of a
library that reaches it only as another library's dependency, or a module
behind a feature that is not enabled, is refused by name before anything is
compiled.

#### Build plugins

A unit that imports the engine interface (`mcpp.core`, or `mcpp`) is a
**build-plugin unit**; nothing else declares it. The engine interface exists
only in the build-program configuration, so:

- a plugin may depend on other plugins and on ordinary libraries in its
  **`[dependencies]`**: when a build program uses the plugin, those
  dependencies are build-program instances too;
- a package whose library has plugin units, built as the root of a build
  (`mcpp build`, `mcpp test`, a selected member), is planned in the
  build-program configuration, for this machine. Its unit tests are ordinary
  tests under `tests/` that may import `mcpp`; `--target` naming another machine
  is refused;
- a plugin unit in the target — a plugin reached through `[dependencies]` of a
  project — is refused when the build is planned, naming the chain of
  dependencies and the section to move it to;
- `mcpp pack` refuses a plugin: it is distributed as source, and a build
  program compiles it with its own toolchain.

#### Several modules behind features

A package may offer several rules, each behind a feature (mcpp 2026.9.5.3+).
The units a feature adds are that feature's public modules (SPEC-008 I2), and
`rule_module` names the one the feature's synthesised program imports; it must
be declared by one of the feature's units. A feature that states
`device_extensions` too compiles those sources, and the program calls the
module's `compile()` when the project has some; one that does not has no source to
wait for, and the program calls its `apply()` in every build of a project that
requests the feature (2026.12.29.1+; refused before). The features of a collection:

```toml
# the collection's manifest
[build]
sources = ["src/plugins.cppm"]                   # export module mcpp.plugins;

[features]
rules-cuda  = { sources = ["rules/cuda.cppm"], rule_module = "mcpp.rules.cuda" }
rules-spirv = { sources = ["rules/spirv.cppm"], rule_module = "mcpp.rules.spirv" }
```

```toml
# a consumer
[build-dependencies]
mcpp.plugins = { version = "0.3.0", features = ["rules-spirv"] }
```

The module set is the feature set: a unit whose feature is not active is not
compiled, and importing it is refused naming the feature. `mcpp:plugins` is the
collection the mcpp project maintains (repository `mcpp-community/mcpp-plugins`).

#### Readings kept for compatibility

Two spellings from before mcpp 2026.10.11.1 keep their meaning and are
deprecated (51 — Supported Versions):

| Spelling | Read as | Removed from |
|---|---|---|
| `[dependencies] x = { host-module = true }`, or a `[dependencies]` entry requesting a `rule_module` feature | the same entry in `[build-dependencies]` (`host-module-in-dependencies`) | mcpp 2028.1 |
| a plugin whose library imports a package listed in its own `[build-dependencies]` with `host-module = true` | that entry in the plugin's `[dependencies]` as well (`plugin-imports-from-build-dependencies`) | mcpp 2028.1 |

Each use is warned about where the manifest can be edited, and every use is
listed by `mcpp why compat`.

### `reexport = true` — a library standing up a toolchain for its user (2026.8.6.2+)

Everything above is declared by whoever *uses* the tool. That is the wrong
place when the knowledge belongs to a library: gRPC's code generation needs
protobuf's `protoc`, and no user of a gRPC package should have to know that.

`reexport = true` hands an edge's build-time provisions — its `tools`, its
`host-module`, and the dependency's directory — to **this package's own
consumers**:

```toml
# inside the grpc package's manifest
[feature-deps.codegen]
"compat.protobuf" = { version = "35.1",   tools = ["protoc"],            reexport = true }
grpc-plugin       = { version = "1.83.0", tools = ["grpc_cpp_plugin"],   reexport = true }
grpcgen           = { version = "1.83.0", host-module = true,            reexport = true }
```

Its user then writes one line, and imports the rule:

```toml
[dependencies]
grpc = { version = "1.83.0", features = ["codegen"] }
```

```cpp
// build.mcpp
import mcpp;
import grpcgen;
int main() { return grpcgen::generate_all() ? 0 : 1; }
```

- **Off by default, and deliberately not the edge's `visibility`.** `visibility`
  already defaults to `"public"`, so riding it would let any dependency at any
  depth put entries into the build program's tool namespace without saying so.
  Handing something to consumers is a supply-chain statement; it has to be
  written down.
- **One hop per declaration.** A re-exported provision reaches the consumers of
  the package that declared it. For it to travel further, the next package must
  re-export in turn — each package decides only what *it* hands on.
- **A feature may add a request to an already-declared dependency.** gRPC
  depends on protobuf unconditionally and its `codegen` feature adds
  `tools = ["protoc"], reexport = true` to that same edge. `tools` and
  `features` union, `host-module` and `reexport` OR together; `version` /
  `path` / `git` do not merge, so a feature still cannot silently override the
  unconditional entry's identity.
- **Visibility, not execution.** `dep_bin()` returns a path; whether anything
  runs is still the consumer's `build.mcpp`'s decision. Nothing changes about
  who builds the tool or how the tool store is keyed.
- **A feature's tool reaches every build program that links the package's
  library** (2026.11.19.1+). A plugin's library runs inside the build program
  of whichever package links it, a framework's user included; with
  `[features.<f>] tools = ["<bin>"]` active, each of those programs sees the
  tool, so a plugin carries its own program. Before that release the path
  reached only the package whose edge named the plugin, and `dep_bin` answered
  `""` one package away.
- **A tool nobody declared is reported** (2026.11.19.1+, protocol 20).
  `dep_bin` answers `""` for a tool no edge and no active feature declares, and
  the engine warns (`build-program/undeclared-tool`) naming the package, the
  tool and the line that declares it.
- **Unqualified names are resolved by a ladder, not by luck.** Once two
  libraries can re-export, both may offer the tail `protobuf`. The
  fully-qualified `MCPP_DEP_<NS>_<NAME>_BIN_<TOOL>` is always published; the
  bare spelling is bound to `mcpplibs.<x>`, else `compat.<x>`, else an
  unnamespaced `<x>`, else the single remaining candidate — and when it is
  contested mcpp says so instead of picking silently.
- **A tool is addressed by exactly the names its directory is.** One derivation
  names a provider for `dep_dir`, `dep_linkage` and `dep_bin`: the manifest's
  `name`, the qualified `namespace.name`, and the bound tail. A package that
  writes `namespace = "spike"` and `name = "installer"` apart is therefore
  `dep_bin("spike.installer", ...)` as well as `dep_bin("installer", ...)`
  (mcpp 2026.9.16.1+; before that release its tool was published under
  `installer` alone).
- **A name two dependencies answer to is no package's** (2026.10.30.1+; judged
  by variable 2026.11.21.1+). A name is published as a variable: letters are
  upper-cased and every other character becomes `_`, so `foo-bar`, `foo_bar` and
  `foo.bar` are one variable. A variable two dependencies answer belongs to
  neither: `MCPP_DEP_AMBIGUOUS_<NAME>` lists the spellings that name one of them
  (for `openmui.rules` and `gongfu.rules`, both `rules` by their manifests,
  the two qualified names), and `dep_dir`, `dep_linkage`, `dep_bin` and
  `xpkg_dir` asked by that name end the program naming them. Where no spelling
  differs in a character a variable keeps (`foo-bar` and `foo_bar`), the list is
  empty and the message says that one of the packages has to be renamed. A
  variable that answered before 2026.11.21.1 (for the first of the two) still
  does until 2028.1, under the deprecated reading `ambiguous-contract-name`:
  every build whose program asks it warns, `mcpp why compat` lists it and
  `--strict` refuses it (docs/51). The build does not warn of a name no program
  asks for. A program that reads the variables directly, without the typed
  interface, receives the same values and no warning; from 2028.1 the first
  answer is not published.

#### Older mcpp reading a manifest that uses this

An unrecognized dependency key is reported as a **degradation** and ignored
(mcpp 2026.8.6.2+), so a package written for a newer mcpp still loads and the
parts this reader understands still apply. Before that release it was a hard
load failure with a misleading message, which is why a published package could
not adopt a new key at all — the same property the index floor establishes:
data must not decide whether the program works.

Consequently a package that *relies* on `reexport` for its ergonomics still
needs a client new enough to implement it; what changed is that everything else
about that package keeps working on an older one.

#### Scoping a provision per platform

A package may declare a `bin` target on some platforms only. Because the
*library* now decides what is requested, an unconditional request turns an
unsupported platform into an error its user cannot edit away. Scope it:

```toml
[target.'cfg(not(windows))'.feature-deps.codegen]
"compat.protobuf" = { version = "35.1", tools = ["protoc"], reexport = true }
```

`[target.<sel>.feature-deps.<feature>]` (2026.8.6.2+) follows the same rules as
the other conditional dependency tables ([22 — The Target Side](22-target-side.md)). The **feature itself is
registered on every platform** — only what it pulls in is conditional — so
requesting it where no predicate matches is not an unknown-feature error.



## Current limitations

- **Runs on the host — including under cross** (mcpp 0.0.95+). Under
  `mcpp build --target <triple>` the program is compiled with a host-resolved
  toolchain, runs on the host, and sees `MCPP_TARGET` = the cross triple.
  For purely declarative target gating, `[target.'cfg(...)']` tables remain
  the first choice — see [04 - mcpp.toml Manifest Guide](04-mcpp-toml.md).
- **CWD is the project root**, so relative paths (`src/generated.cpp`) land where
  expected.
- A non-zero exit from `build.mcpp` aborts the build and prints its output.
- **The run is bounded** (mcpp 2026.8.5.1+): a build program gets **600 s** by
  default, after which mcpp kills it and fails the build naming the package.
  Configure it per package:

  ```toml
  [build]
  build_program_timeout = 1800   # seconds; 0 = no limit
  ```

  Precedence, highest first — the same shape `macos_deployment_target` uses:

  ```
  MCPP_BUILD_PROGRAM_TIMEOUT=<seconds>   this invocation only
    > [build] build_program_timeout      the manifest of the package that OWNS the build.mcpp
    > 600                                built-in default
  ```

  The value comes from the **owning package's** manifest, because its author is
  the one who knows how long the generator takes. When a dependency's build
  program times out, the error names the exact `mcpp.toml` to edit — editing
  a hand-written one would change nothing.

  Omitting the key is not the same as `0`: unset means "use the default bound",
  `0` means "no bound at all".

  **The bound is enforced on every platform** as of mcpp 2026.8.11.1. It used
  to be POSIX-only: the Windows launcher fell through to an unbounded path, so
  this knob — and `mcpp test --timeout`, and `--build-timeout` — silently did
  nothing there. Windows now runs the child in a Job object and closes it on
  expiry, which takes the whole process tree rather than just the direct child
  (a grandchild left holding the capture pipe would otherwise hang the drain
  after the kill).

  The **compile** is deliberately *not* bounded — the same asymmetry `mcpp test`
  uses: a long compile is usually legitimate (a first-run `std` module build is
  minutes) and killing it produces a baffling failure, while a long-running
  build *program* is usually stuck, and an unbounded one hangs the whole build
  with no diagnostic at all.

  > **Why not "ask the user instead of aborting"** ([#410](https://github.com/mcpp-community/mcpp/issues/410)):
  > the program's stdout is already dup2'd into a pipe that carries the `mcpp:`
  > directive protocol, so there is no interaction channel; most builds run
  > where nobody is watching (CI, a pipeline, ninja's child), and a build
  > blocked on a prompt is harder to diagnose than one that failed; and a build
  > whose outcome depends on a keystroke is not reproducible. The configurable
  > bound plus an error that names the file to edit answers the same need.
