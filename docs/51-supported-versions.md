# 51 — Supported Versions and Compatibility

**Reader:** anyone with a policy question — a review process, an air-gapped
build, a pinned release.

**The question this chapter answers:** which releases are supported, what may
change between them, and what may not.

**Not here:** the exit-code table, which is [SPEC-003](specs/exit-codes.md), and
the machine-output schema, which is
[50 — Machine-Readable Output](50-machine-output.md).

This document states which releases are supported, for how long, and what may
change between them. It exists because a project adopting mcpp is asked these
questions by its own review process, and an answer that lives only in
maintainers' heads cannot be cited.

## Versioning

Releases are named `YYYY.M.D.N` — the date of the release and the ordinal of
that day's release. The scheme carries no compatibility promise in its digits:
`2026.9.4.1` is not "a minor release" of `2026.9.3.2`. What may and may not
change is stated below rather than encoded in the number.

## Support scope

| | |
|---|---|
| **Supported** | the most recent release |
| **Security-fixed** | the most recent release, and the last release of the preceding calendar month |
| **Unsupported** | everything older |

A release is superseded rather than withdrawn. Published assets and index
entries for older versions remain in place, because a project may have pinned
one and removing it would break a build that was working.

## Changes permitted between releases

The engine's own interfaces are not all equally stable, and the difference is
worth stating precisely.

| Surface | Stability |
|---|---|
| `mcpp.toml` keys | Additive. An existing key keeps its meaning; an unrecognised key is reported, never silently ignored. The exceptions are the deprecations below |
| CLI commands and flags | Additive. A removed spelling is kept as an alias |
| Machine output (`--message-format json`) | Versioned by `schemaVersion`; see [50](50-machine-output.md) |
| `build.mcpp` directive protocol | Versioned; see `kProtocolVersion`. An engine refuses a program declaring a **higher** version rather than guessing |
| `mcpp.lock` format | Versioned by `schemaVersion`; older files are migrated on read |
| Target table rows | Additive. A row's tier may rise; a row is not removed while a published package targets it |
| Build fingerprints, cache layout, `target/` contents | **Not an interface.** These change without notice, and nothing should parse them |

A `build.mcpp` calling a function its engine's bundled `mcpp` module does not
have fails at the **compile** of the build program, not through a protocol
error. The protocol number governs directives on the wire; the typed API is
governed by which engine is installed. Both are stated here because the failure
a package author sees depends on which one they crossed.

## Deprecations

A spelling or a reading of a manifest that is to be removed is deprecated
first, and the exceptions to "an existing key keeps its meaning" are exactly
the rows of this table (mcpp 2026.10.11.1+).

- A deprecated spelling keeps working. Each use in a manifest the build can
  edit (the root, a workspace member, a path package of the workspace) is
  warned about, naming the spelling that replaces it, the release that
  deprecated it and the release from which it is removed. `--strict` refuses
  it. `mcpp why compat` lists every use, in dependencies too.
- The removal is a CalVer month, the same for every row: readings are removed at
  most once a year (mcpp 2026.12.31.2+). At least two whole calendar months separate
  the release that deprecates a reading and that month, and the reading is
  removed in the first release of that month or later.
- The table is generated from one registry in the engine
  (`modules/manifest/src/compat/registry.cppm`); the engine's own tests fail
  once a release reaches a row's month while the reading is still present.

| Reading | Since | Removed from | Write instead |
|---|---|---|---|
| `workspace-position`: a workspace root's own `[toolchain]`, `[indices]`, `[profile.<name>]`, `[target.<triple>]` scalars or `[xlings]` reaching members by position | 2026.10.10.1 | 2028.1 | `[workspace.toolchain]`, `[workspace.indices]`, `[workspace.profile.<name>]`, `[workspace.target.<selector>]`, `[workspace.xlings]` |
| `host-module-in-dependencies`: a `[dependencies]` entry asking for `host-module = true` or for a `rule_module` feature, read as a build dependency | 2026.10.11.1 | 2028.1 | the same entry in `[build-dependencies]` |
| `abi-capability`: an `abi:` runtime capability (`abi:glibc`, `abi:libc=<c>`, `abi:cxxstdlib=<c++>`), read as a requirement on a target-side layer | 2026.10.26.1 | 2028.1 | `requires = ["mcpp:c-abi=<impl>"]` or `["mcpp:c++-abi=<impl>"]` |
| `undeclared-cxx-runtime`: a C++ runtime other than the build's own, named on its link line or needed by a library the line names, that no package declares | 2026.10.26.1 | 2028.1 | `requires = [{ layer = "mcpp:c++-abi=<impl>", visibility = "private" }]` in the package that needs it |
| `plugin-imports-from-build-dependencies`: a build plugin's library importing a package it lists in its own `[build-dependencies]` with `host-module = true` | 2026.10.11.1 | 2028.1 | the package in the plugin's `[dependencies]` |
| `pack-universal`: `[pack] universal` -- `true` refused, `false` ignored; a pack's targets are its legs | 2026.10.30.1 | 2028.1 | `[pack] targets = ["openkal"]` (every architecture), or one `--target` |
| `platform-universal`: a platform's `[platform] universal`, ignored; a pack's targets are its legs | 2026.10.30.1 | 2028.1 | nothing in the platform; the pack names its targets (`--target openkal`) |
| `no-universal-flag`: `mcpp pack --no-universal`, which a pack of one target no longer needs (refused with a target set) | 2026.10.30.1 | 2028.1 | `--target <arch>-<os>` (one leg) |
| `quoted-dotted-dependency-key`: a quoted dependency key with dots (`"mcpplibs.cmdline" = "0.0.2"`), one TOML key read as the selector its dots spell; not where it is the only spelling of a package beside its parent or child (docs/05) | 2026.11.8.1 | 2028.1 | the selector unquoted, `mcpplibs.cmdline = "0.0.2"` |
| `ambiguous-contract-name`: a build program's question (`dep_dir`, `dep_linkage`, `dep_bin`, `xpkg_dir`) by a name whose contract variable several dependencies or payloads answer, answered by the first | 2026.11.21.1 | 2028.1 | the exact spelling: a qualified name, or `xpkg_dir("<ns>", "<name>")`; where no spelling tells them apart, one of the packages renamed |
| `reopened-dotted-table`: a table that a `[header]` reopens after dotted keys defined it (`[dependencies.compat]` after `compat.libpng = ...` under `[dependencies]`), which TOML 1.0 refuses | 2026.11.27.1 | 2028.1 | the header's entries as dotted keys of the table they extend, `compat.zlib = ...`; the next `mcpp add` to that table writes them so |
| `std-in-file-flags`: a `-std=` among the `cxxflags` of a `flags = [{ glob = ... }]` entry, which sets the level of single files beside the one the build states for them | 2026.12.22.3 | 2028.1 | `[package] standard = "<level>"` (`standard` in a descriptor), the level of every unit of the package that neither provides nor imports a module |
| `implicit-default-environment`: for a project that states no environment, the union of what the machine's default environment has installed: its libraries on the run-time search path and the link's `--sysroot`, its `bin` on a test's PATH outside Windows | 2026.11.27.1 | 2028.1 | a dependency on the package that provides the library or tool, or `[xlings] subos = "default"` to state the shared environment |
| `unmatched-exact-export`: an `exports` entry without a wildcard that names a symbol the shared image does not define, dropped from the published set without a word | 2026.11.27.1 | 2028.1 | the name the image defines (its mangled form for a C++ name, or the function declared `extern "C"`), or the entry under the `[target.<selector>]` that defines it |
| `path-dependency-by-name`: a bare dependency key (`i18n = { path = ... }`) whose `path` or `git` manifest declares a namespace other than the default one, taken by the name it shares with the declared identity | 2026.12.20.1 | 2028.1 | the key as the identity the manifest declares, `<namespace>.<name> = { path = ... }` |
| `config-xlings-binary`: `[xlings] binary` in config.toml, an xlings program run against mcpp's registry (the registry is written by the libxlings mcpp links); ignored, with a warning | 2026.12.20.1 | 2028.1 | `[xlings] provider = "xlings"` with `[xlings] home = "<its home>"`, or `mcpp self init --provider xlings` |
| `vendored-xlings-env`: the environment variable `MCPP_VENDORED_XLINGS`, an xlings program run instead of mcpp's own; ignored, with a warning | 2026.12.20.1 | 2028.1 | `MCPP_XLINGS_PROVIDER=xlings` with `MCPP_XLINGS_HOME=<its home>` |

## Reproducing a build

`mcpp.lock` records what a build resolved. `--locked` asserts that a resolution
matches it and fails naming the package that moved:

```
error: --locked was given and this resolution differs from mcpp.lock:
         mcpplibs.cmdline 0.0.1 -> 0.0.2
```

A release build, an audit or a CI job should pass `--locked`. It disables the
build fast path, so the assertion always runs. With no `mcpp.lock` there is no
record to assert against: `--locked` then fails saying so, rather than naming
every package as one that moved, and writes none.

The lock does not yet constrain resolution — it records and verifies it.
Pinning a resolution to the lock as an input is a separate change to the
resolver.

## Bill of materials

`mcpp emit sbom` writes a CycloneDX 1.5 document describing the **recorded**
resolution:

```bash
mcpp emit sbom -o sbom.json
```

A component's `name`, `group` and `purl` state the package, whichever way the
manifest that declared it spelled it: `cmdline` and `mcpplibs.cmdline` are both
`pkg:mcpp/mcpplibs/cmdline@<version>`. A variant keeps its digest in the name,
and a version only build programs hold is the package at that version, with one
`mcpp:build-program` property for each program. A purl percent-encodes its
segments, so `+` is written `%2B`.

It reads `mcpp.lock` rather than resolving again, because a document describing
a different graph from the one that was built is worse than no document. A
component whose licence mcpp does not know is emitted as `NOASSERTION` rather
than omitted: an absent field reads as "not examined". With no `mcpp.lock` the
document names the root package alone, and a note on standard error says that
nothing is recorded: that is the whole truth for a project with no dependencies,
and not for one that has never been built.

## Default versions (2026.11.21.1+)

A default — the toolchain a first run installs, the bootstrap tools (ninja,
patchelf, and okrun, the entry of mcpp's registry *(2026.12.20.1+)*) — is the newest release of its upstream when mcpp is released,
verified by mcpp's CI and canaries. A newer or an experimental version is
stated by the user (`[toolchain]`, an xlings package); mcpp does not default to
one. The defaults are the `[[default]]` entries of the built-in table
(`modules/toolchain-model/data/builtin.toml`), and a release lists each against
the index (`.github/tools/check_defaults.sh`). A package's defaults name
the newest release published for every host they serve: llvm-project's 23.1.6
release publishes no macOS binary, and the llvm defaults include macOS, so they
stay 23.1.3. A row of the built-in table names the newest release every host it
serves can install: the musl rows, whose cross payloads (from x86_64, and the
Canadian cross on Windows) are published for 16.1.0 only, stay 16.1.0. A toolchain's companions
(binutils, Linux headers) are the versions its payload declares (20 —
Toolchains, "Companions").

A package's version in xim-pkgindex is its upstream's; a repackaging of one
upstream version is a `revision` of the same key, and an mcpp correction of an
upstream release is `<upstream>-mcpp.<n>` (`ninja@1.13.2-mcpp.1`). A published
key is not renamed: `binutils@2.42.1` names binutils 2.42.

A default that moves is said once per project that built with the earlier one
(20 — Toolchains, "Resolution and the lock"); a project that states its
toolchain keeps it.

## Offline and air-gapped use

`--offline` (or `MCPP_OFFLINE=1`, or `[build] offline = true`) prevents every
network access: index refresh, package download and toolchain installation. A
payload the home lacks is taken from a named archive directory; a build that
would need the network otherwise fails naming what it needed, rather than
reaching out. `mcpp fetch --to` and `--from` carry a project's inputs to a
machine without a network (05 — Dependencies, "Offline builds and mcpp fetch").

## Reporting a problem

Defects and security reports go to the issue tracker of the repository that
owns the component — the engine, the package index, or the package itself. A
report that names the version, the host, the target and the command is
actionable; one that does not usually results in a request for those four.

## Current limitations

- **`mcpp.lock` does not yet constrain resolution.** It records what a build
  resolved and `--locked` verifies that a new resolution matches it; pinning a
  resolution to the lock as an input is a separate change to the resolver.
- The SBOM describes the **recorded** resolution rather than a fresh one, so a
  document written after a manifest edit and before an `mcpp update` describes
  the older graph.
- A component whose licence mcpp does not know is emitted as `NOASSERTION`
  rather than omitted, because an absent field reads as "not examined".
