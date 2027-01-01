# 50 — Machine-Readable Output

**Reader:** the author of a tool, an editor extension or a CI job that parses
mcpp's output.

**The question this chapter answers:** what may a program rely on, how is it
versioned, and how is the protocol detected.

**Not here:** the human-facing output, which carries no compatibility promise,
and the exit-code contract, which is [SPEC-003](specs/exit-codes.md).

mcpp writes for two audiences. This chapter is the contract for the second one:
programs. Editor extensions, CI scripts, and anything else that parses mcpp's
output may rely on what is stated here.

## 1. Primary rule

> **Detect the protocol by parsing stdout. Never by exit code, and never by
> "the command did not fail".**

Read stdout, try to parse it as JSON, and require `schemaVersion` and `kind`
to be present. If either is missing, this mcpp does not speak the protocol the caller
asked for.

This is not a stylistic preference. `mcpp --protocol-version` looks like it
should be the entry point, and on a version that has it, it is a useful
shortcut. But on **every mcpp released before it existed**, that command is
itself an unknown option — and an unknown option used to print human text to
*stdout* with exit code 1 and an empty stderr. Success and failure arrived on
the same channel. Spelling it `--json` instead changes nothing; both hit the
same path.

So positive detection is the only rule that works across versions. Everything
below is designed around it.

## 2. The envelope

Every enveloped response has this shape:

```jsonc
{
  "schemaVersion": 1,          // the ENVELOPE's version
  "kind": "mcpp.env",          // which document this is
  "kindVersion": 1,            // this kind's own data version
  "effects": [],               // what running the command did — see §4
  "mcpp": {
    "version": "2026.8.8.3",
    "protocol": { "min": 1, "max": 1 },
    "features": ["target-sets", "pkg-format-list"]   // since 2026.10.31.1 — see §4
  },
  "data": { /* specific to `kind` */ },
  "diagnostics": []
}
```

`schemaVersion` and `kindVersion` are separate on purpose. One global number
would mean that adding a field to `mcpp.env` moves the version a client reads
for `mcpp.xpkg`, with no way to tell which actually changed.

`effects` is always present. An empty array means "nothing"; an absent array
would mean "unknown", which is a different claim.

`data` is present whenever the command produced its document. A command that
failed before it had one omits `data` rather than sending an empty object, and
its `diagnostics` state why; `mcpp.build-database` is such a kind (§8).

### Diagnostics

```jsonc
{
  "code": "MCPP_MANIFEST_UNKNOWN_KEY",
  "severity": "error" | "warning" | "note",
  "source": "mcpp",
  "message": "unknown key 'standrad'",
  "path": "mcpp.toml",                       // omitted when there is none
  "range": { "start": {"line": 3, "column": 1},
             "end":   {"line": 3, "column": 9} },  // omitted when there is none
  "shown": false,                            // omitted when the terminal showed it
  "suggestions": ["--jobs"]                  // omitted when there are none
}
```

`suggestions` lists the declared names closest to an unknown one, closest first
(a usage error, `mcpp.usage`; 2026.12.4.1+).

`shown` is `false` for a diagnostic the terminal did not show: a notice said
once per project that this project was already told of, and a note under
`--quiet` (2026.11.21.1+). The envelope carries every diagnostic whether or not
the terminal showed it; a reader is not subject to the terminal's policy. A
command that plans in a directory of its own (`mcpp emit build-database`) reads
what the project was told and records nothing: the project's tree is unchanged.

Positions are 1-based. `column` counts UTF-8 **bytes**, so it indexes the same
file mcpp read.

A diagnostic without a location omits `path` and `range` rather than sending
zeros — `line: 0` would point at a position that does not exist.

A diagnostic whose message begins with a source location — `<path>:<line>:<col>: `,
`<path>:<line>: ` or `<path>: error: `, the form of every located message mcpp
writes — carries that location as `path` and `range` (2026.10.26.1+). A
manifest's rejection is located at the key or the table it names: `[build].sources
must be …` points at the line `sources` is written on. A command that already
names the file in `path` keeps its spelling and gains the `range`.

`code` is always present. Parse `code`; never parse `message`.

## 3. Asking for machine output

```
mcpp <command> --format json
```

`json` is the only supported value today. `ndjson` is reserved for a future
streaming case and is **not** accepted — asking for it is an error, not a
silent fallback.

A command that builds asks for machine output with `--message-format json`
instead, as `mcpp test` does: `build`, `test`, `run` and `pack`. The package
format of `mcpp pack` and `mcpp run` is `--pkg-format` (`tar`, `zip`, `dir`, `single-file`, `msi`;
2026.10.27.1+; `--format` there is the earlier spelling and warns), so the
report of a pack is `mcpp pack --message-format json` (2026.9.16.1+). The shape follows the kind:
`mcpp test` streams a record per test because tests finish over time, and
`mcpp pack` prints one envelope because a pack has one result. `mcpp build
--message-format json` (2026.10.26.1+) streams events while it builds and ends
with one envelope (§9).

### Unsupported values and unknown options

Both go to **stderr** with **exit code 2**, and write nothing to stdout:

```
$ mcpp self env --format yaml
error: unsupported --format 'yaml'; expected: json      # stderr
$ echo $?
2
```

A request that does not yet know what it will be given must not write into the
channel the protocol owns. Combined with §1, a client's rule is complete: no
envelope of the kind it asked for on stdout means "not supported", whatever the
reason.

A command line the parser refuses -- an unknown command or option, an option
without its value, a value or an argument the command does not take -- is a
usage error (2026.12.4.1+). On stderr it is one line and at most two `help:`
lines: the declared names closest to the word that was not understood, and the
`--help` that lists what is. When the words ask for JSON (`--format json` or
`--message-format json`), stdout carries one `mcpp.usage` envelope as well
(§8): its kind is never the kind that was asked for, so the rule above holds.
An unknown top-level command exits 127, every other usage error 2.

```
$ mcpp build --jbos 3 --message-format json
{ "kind": "mcpp.usage", "data": {"command": "mcpp build"},
  "diagnostics": [{"code": "MCPP_USAGE_UNKNOWN_OPTION", "message": "unknown option: --jbos",
                   "suggestions": ["--jobs"], ...}], ... }
```

Exit codes **of the enveloped commands** — the kinds `--protocol-version`
advertises. This table is scoped to them on purpose; a code another command
returns is not in it, and adding one would document something these commands
cannot produce. The full mapping across all of mcpp is
[the exit-code contract](specs/exit-codes.md).

| code | meaning |
|---|---|
| 0 | success |
| 1 | the command ran and failed — see stderr, and `diagnostics` when stdout carries an envelope |
| 2 | usage error — unknown option, unsupported value |
| 5 | the run stopped before an effect its caller denied (§10; 2026.10.26.1+) |
| 70 | internal error (uncaught exception) |
| 127 | unknown command |

**`1` can arrive with an envelope on stdout.** `mcpp xpkg parse` reports a
descriptor that violates the name form as JSON *and* exits 1: the document is
the answer, and the exit code says the answer is a rejection. §1 still holds —
parse stdout, do not branch on the code — but a client that treats any non-zero
exit as "no output" will discard a document it was given.

### Standard output carries the result, standard error the narration

Every command writes to two streams, and the division is the same for all of
them. Releases up to 2026.9.30.2 wrote the narration to standard output, so a
consumer that read it there reads standard error now.

| stream | carries |
|---|---|
| standard output | the command's **result**: what a program prints under `mcpp run`; a document (an envelope, `mcpp emit`, `mcpp run --list-runners`, `--version`, `--help`); a listing (`mcpp toolchain list`, `mcpp cache list`, `mcpp search`, `mcpp test --list`); and the report of `mcpp test`: each test's verdict, the output of a test that failed, the `test result` line, and the `workspace result` line of a workspace run |
| standard error | the **narration**: the status lines (`Resolving`, `Compiling`, `Finished`, `Running`, `Packing`, `Packed`, `Downloading`, `Updating` and the others that begin a line with a verb), the progress bars and the status row of a terminal, the blank line that follows `Running`, `warning:`, `error:`, `note:` and `tip:` lines, the compilers' diagnostics, and what `--verbose` adds |

The test for a line is what it is for. A line that says what the command is
doing or has done is narration. A line that is what the command was asked to
produce is a result; Cargo prints libtest's report on standard output for the
same reason, and so does `mcpp test`.

- **A pipe receives the result alone.** `mcpp run -q 2>/dev/null` writes
  exactly the program's standard output, and `mcpp build >/dev/null` still
  shows the steps. On a terminal both streams reach the screen, and the status
  row is drawn on standard error, so `mcpp build 2>/dev/null` shows no row.
- **`--quiet` suppresses the narration**, including the blank line after
  `Running`, and leaves warnings, errors and diagnostics.
- **The machine-readable modes** (`--format json`, `--message-format json`)
  keep standard output for their document, as before. What they narrate on
  standard error is unchanged: `mcpp test --message-format json` narrates
  nothing, and `mcpp pack --message-format json` and `mcpp emit
  build-database` narrate there while they plan and build.
- **Both streams on one pipe keep the order of the writes.** `mcpp build 2>&1
  | tee log` records the steps, and is the spelling for a script that used to
  write `mcpp build | tee log` (a CI log, which captures both streams, is
  unaffected).

## 4. Effects — what a command does before it prints

An IDE with an untrusted-workspace gate has to decide **before** running.
By the time an envelope arrives, whatever it describes has already happened.
So the same information is available statically:

```
mcpp --protocol-version
```

```jsonc
{
  "schemaVersion": 1,
  "kind": "mcpp.protocol",
  "envelope": { "min": 1, "max": 1 },
  "kinds":    { "mcpp.env": 1, "mcpp.xpkg": 1, "mcpp.cache": 1 },
  "commands": {
    "self env":   { "effects": [] },
    "xpkg parse": { "effects": [] },
    "cache list": { "effects": [] }
  },
  "features": ["target-sets", "pkg-format-list"]
}
```

Effects are named rather than a `destructive: true|false`, because a boolean
cannot separate the harmless from the thing a gate exists for:

| effect | meaning |
|---|---|
| `init-mcpp-home` | may create `$MCPP_HOME` on first use. **Outside the project directory.** |
| `read-project` | reads the manifest and sources |
| `write-project` | writes into the project tree (`target/`, the compile DB) |
| `write-global-cache` | writes the shared build cache |
| `network` | may fetch |
| `exec-build-script` | **runs code from the workspace** (`build.mcpp`) |

Most gates care about `exec-build-script` and `write-project`, and can ignore
`init-mcpp-home` — mcpp setting itself up is not the workspace acting.

The table above is what a command **may** do. The `effects` of an envelope are
what the run **did**, and `network` is observed rather than declared: it is
listed whenever the run started an index refresh, an install or a git remote
operation, including one that failed or was stopped by its bound, and never
for a run under `--offline`.

### Features

`kinds` say which schemas the output follows and `commands` which commands exist
and what they do. `features` name meanings inside commands that already exist,
which a client turns something on or off by. A client gates on a feature rather
than on a version number. A name is added when a client gates on it, and it is
never renamed or removed. A mcpp older than the list has no `features`; a client
holds a table of the released versions before it, and nothing after it.

The same list is in every envelope's `mcpp` field (§2). A client that runs one
`self env` for a project learns its version and its features at once, and a job's
envelope says when either has changed since.

| feature | since | meaning | read by |
|---|---|---|---|
| `target-sets` | 2026.10.31.1 (meaning from 2026.10.30.1) | `--target openkal` and the other sets expand to their legs (SPEC-015 §1) | an IDE's target picker |
| `pkg-format-list` | 2026.10.31.1 (meaning from 2026.10.30.1) | `--pkg-format tar,okb` writes each container of one tree (SPEC-014 §5.4) | an IDE's pack form |
| `test-launch` | 2026.10.31.2 | `mcpp test <name> --print-launch` prints the `mcpp.launch` of one test (below) | an IDE debugging a test |
| `launch-stream` | 2026.11.7.2 | `mcpp run --print-launch --message-format json` streams the build's events, then the `mcpp.launch` envelope (below) | an IDE's Run, showing the build as it goes |
| `test-protocol` | 2026.11.8.1 | a test program that implements the test protocol has its cases listed (`--cases`), selected (`--case`) and reported in the records of `mcpp test --message-format json` (§8) | an IDE's test tree, a case run from the editor |
| `test-parts` | 2026.11.10.1 | with `test-protocol`: a program run as several processes (`[test] split`) names its parts under `--cases` (`parts`) and in each part's record (`part_of`) (§8) | an IDE's test tree |
| `test-case-stream` | 2026.11.10.1 | with `test-protocol`: a `case` record as each case begins and ends, before its program's record (§8) | an IDE's live results |
| `test-metrics` | 2026.11.10.1 | with `test-protocol`: the cases' `kind`, `tags`, `metrics` and `bounds`, the program's `usage`, in the records and in the run `mcpp test` keeps (mtest spec P6, P10.2, P12; §8) | an IDE's metrics, bounds and trends |
| `test-launch-records` | 2026.11.10.1 | with `test-protocol`: a record of a program built and not run (`--no-run`) carries its `launch`: `argv`, `env`, `cwd`, `via` (SPEC-017 B5) | a test session that starts the programs itself |
| `test-frameworks` | 2026.11.10.1 | `mcpp test --guide` names each framework's `capabilities` and `session` (SPEC-017 B6) | an IDE choosing between a session and processes |
| `test-checks` | 2026.11.10.1 | with `test-protocol`: a failure's `source` and `fatal`, and a case's `checks` (`held`, `failed`), as the program reported them (SPEC-017 O3) | an IDE's list of checks |
| `test-output` | 2026.11.10.1 | with `test-case-stream`: a case's own output, `output`: the program's `output` events, or all the output of a program that ran that case alone, in its program's `cases` and, from events, in its `end` record (SPEC-017 O8) | an IDE's output of one case |
| `test-steps` | 2026.11.21.1 | with `test-protocol`: a case's `steps` and the surface items it used (`exercised`), its `cpu_ms` and `limit_ms`, and the run's `builds.ndjson` (SPEC-017 P5.6, B4) | a run's report |
| `test-budget` | 2026.11.21.1 | `mcpp test` states one budget of slots (`MTEST_BUDGET`) its programs' compilers take, and uses a budget its environment states (SPEC-017 O11) | `mtest run`, a runner that runs `mcpp test` |
| `test-jitter` | 2026.11.21.1 | the jitter a run states (`MTEST_JITTER`, `MTEST_JITTER_SEED`) reaches its programs and its record (SPEC-017 O12) | the jitter workflow |
| `test-fixtures` | 2026.11.21.1 | run fixtures are served for the programs whose cases use them (`MTEST_SERVE`, `MTEST_FIXTURE_<NAME>`), and a run's `fixtures.ndjson` states them (SPEC-017 O6) | a framework's shared fixtures |
| `package-features` | 2026.11.21.1 | a package's features in `mcpp search --format json` (`features`) and `mcpp why features --format json` (§13, `mcpp.why.features`) | an IDE's completion and diagnostics of `features = [...]` |

### How a tool runs mcpp for a project

A tool that runs mcpp for a project (an IDE backend, a language server, a CI
script) runs it in the project's root directory, by the name `mcpp` found on
`PATH` (a version manager's shim) or by a path the user set, with
`XLINGS_PROJECT_DIR` removed from its environment. The mcpp that answers is then
the one the project uses: a project that pins a version selects it by its
directory, and no tool reads the pin itself. `mcpp self env --format json`
reports that mcpp's `mcppVersion` and its `program`, the file that is running.

## 5. `--json` is not `--format json`

Two commands shipped a `--json` flag before this protocol existed:

```
mcpp xpkg parse <file> --json     ->  {"namespace": …, "name": …, …}
mcpp cache list --json            ->  {"root": …, "entries": [ … ]}
```

Those payloads are **bare** — no envelope — and consumers already read them.
So:

> **`--json` keeps its payload for ever. `--format json` is the enveloped one.**

`--json` is not deprecated, and using it prints no warning: clients parse this
output, and a warning would land in the middle of it.

Both spellings are produced from the same source, so they always describe the
same thing — one answer, two shapes.

## 6. Exit status

`mcpp run` REPORTS THE PROGRAM'S OWN EXIT STATUS. Four bands divide the space,
and only the first belongs to the program:

| range | meaning |
|---|---|
| `0`–`124` | the program ran; this is its own status, passed through unchanged. The exception is `101`, below |
| `101` | `mcpp run` could not build the program: its planning or its build failed, and nothing was started. This is the status Cargo gives a failed `cargo run` build |
| `125`–`127` | the spawn was attempted and refused — `127` not found, `126` found but not executable, `125` anything else; `126` also answers `mcpp run --pkg-format <f>` for a distributable that is a directory and meets no runner, refused before the spawn with the same meaning (2026.9.14.2+) |
| `2` | mcpp refused the request before building anything, or after building it and before starting anything: a usage error, `--pkg-format` with `--no-runner`, a program or a runner that the project does not declare, a runner that is not enabled (the message carries `[runner-not-enabled]`; 2026.11.16.1+) |

Until 2026.9.30.2 a failed build exited `1` and a failed planning `2`, so that
a compile error and a program that returns `1` could not be told apart by a
script. A failed build is now `101`; `mcpp build`, `mcpp test` and `mcpp pack`
keep their statuses.

Until 2026.9.4.3 every non-zero status was folded to `1`, so that `2` could mean
"could not start" as distinct from "ran and failed". The distinction was worth
keeping; the price was not. A program whose `main` returned `3` made `mcpp run`
exit `1`, and a bare-metal image that qemu reported as `3` arrived as `1` as
well — so the command this project tells people to type could not be branched on.

The middle band is the one `env`, `timeout` and `nice` already use and that
shells document, so `126` and `127` arrive with their usual meanings rather than
as numbers this project allocated. `101` is Cargo's, for the same reason.

A PROGRAM MAY ITSELF EXIT `101` OR `125`–`127`, AND mcpp DOES NOT TRY TO
DISAMBIGUATE BY NUMBER. What separates the two is that a launcher or build
failure always writes a reason to stderr and a program's own status never does.
A client that must be certain should read stderr, or use `--format json` where
the status is a field rather than a channel.

With a runner (`--runner`, `[target.<triple>].runner`) the status that passes
through is the runner's, and a runner that itself returns `101` reads as a
failed build. This is accepted, as it is in Cargo.

`mcpp test` is unchanged and remains `0` or `1`: it aggregates many programs, so
there is no single status to pass through. Per-test codes are in the JSON
stream's `exit_code` field (§8).

## 7. Stability guarantees

For each `kind`, within a `kindVersion`:

- fields are **added**, never removed
- the meaning of a field never changes
- a breaking change bumps the version and, where a window is needed,
  `protocol.min`/`max` overlap so both are readable

That promise is only worth something if it is enforced, so each kind has a
test that fails when a field name changes. A schema nobody can break is not a
schema — `xlings interface --list` declares 20 capabilities whose
`outputSchema` is, for all 20, only `{"exitCode": integer}`, and a client that
sees a version number assumes there is a contract behind it.

## 8. Kinds

### `mcpp.env` — the locations mcpp uses

```
mcpp self env --format json
```

```jsonc
{
  "initialized": false,          // is there a config.toml yet?
  "mcppHome":    "/home/u/.mcpp",
  "originalHome":"/home/u/.mcpp",
  "homeSource":  "user",
  "homeLocator": "",
  "registry":    "/home/u/.mcpp/registry",
  "xlingsHome":  "/home/u/.mcpp/registry",   // or the home of the machine's xlings, where it is reused (25 §5)
  "xlingsBinary":"",                         // that xlings' program; empty for mcpp's own registry
  "config":      "/home/u/.mcpp/config.toml",
  "buildCache":  "/home/u/.mcpp/build-cache/v1",
  "mcppVersion": "2026.8.8.3",
  "program":     "/home/u/.mcpp/registry/data/xpkgs/xim-x-mcpp/2026.10.31.1/bin/mcpp",   // 2026.10.31.1+
  "defaultToolchain": "gcc@16.1.0",  // 2026.9.28.2+
  "configuredToolchain": "gcc@16.1.0",  // 2026.12.4.1+
  "engineModules": "/home/u/.mcpp/engine/2026.10.11.1/modules"   // 2026.10.11.1+
}
```

Both human and machine `self env` queries are read-only (2026.10.19.1+).
On a cold home they report the paths that would be used and `initialized: false`.
`originalHome` is the locator directory; `mcppHome` is the effective data home.
`homeSource` names the effective selection (`locator` when redirected, otherwise
`environment`, `portable`, `user` or `system`); `homeLocator` is empty without a
redirection. These additive fields do not create any files.
The provider is decided when a home is initialized: before that `xlingsHome` is
mcpp's own registry. A configuration that cannot be read, or whose provider
cannot serve (`provider-unavailable`), leaves `xlingsHome`, `xlingsBinary` and
`configuredToolchain` empty, and the diagnostic `MCPP_CONFIGURATION_FAILED`
says why (2026.12.26.1+).

That is why this exists at all: without it a client has to reimplement mcpp's
home resolution, including the part where the `mcpp` on `PATH` may be an
xlings shim rather than the real binary.

**One configuration** *(2026.10.27.1+)*. With `--target <triple>` (or `--host`
for the host graph) `self env` prepares that configuration, without building,
and reports it; in a project it is the project's configuration, elsewhere an
empty program's under the home's cache. `--platform` and `--host-platform`
select as they do for a build ([35](35-platforms.md)).

```jsonc
{
  "triple":    "x86_64-openkal",
  "graph":     "target",                      // or "host"
  "toolchain": {"compiler": "/…/xim-x-llvm/23.1.3/bin/clang++", "origin": "platform"},
  "platform":  {"name": "mcpplibs.openkal-platform", "version": "0.18.0", "source": "built-in",
                "hosted": false, "fields": {"runner": {"value": ["okrun", "{}"], "source": "platform"}}},
  "tools":     {"okld": "/…/okld", "okrun": "/…/okrun"},
  "runner":    {"argv": ["okrun", "{}"], "host": "same-arch", "exclusive": false,
                "program": "/…/okrun", "arch": "x86_64", "built": true, "refusal": null,
                "source": "platform"},
  "runUnder":  [],
  "runUnderProgram": null
}
```

`platform` is `null` when no platform is selected; its shape is the `plan`
event's (§9). `runner.program` is the platform's own tool when the runner names
one, else the program found on this machine. For the target graph
(2026.10.29.1+) the program is the one `mcpp run` and `mcpp test` would start:
`runner.arch` is its architecture; with an execution host named for an artifact
of another architecture and a `same-arch` runner, it is the platform's runner
for that architecture, located where the first run builds it (`built: false`
until then; `self env` builds nothing). `runUnderProgram` is the execution
host's program, and `runner.refusal` the reason runs are refused on this
machine (`null` when they are not; a runner that is not enabled is one, with
`[runner-not-enabled]`). For `--host` the host platform's
`runner` and `tools` are reported once the project's build programs have been
built under it. A reason the project's sources would be refused for (an `import
std` with no C++ run-time in the graph) is a `warning` diagnostic with the code
`MCPP_CONFIGURATION_SOURCES_REFUSED`, and the configuration is still reported.
A configuration that cannot be prepared carries `MCPP_CONFIGURATION_FAILED` and
no `data`.

`defaultToolchain` is the toolchain a build with nothing configured resolves on
this host: the one answer the first run installs, and the value the tables of
docs/01 and docs/20 are checked against on each CI host. On Windows it depends
on whether a usable MSVC is present, from Visual Studio or a managed toolset.
`configuredToolchain` is the toolchain the configuration names (`[toolchain]
default` of config.toml, else the system home's), which a build without one of
its own uses; it is empty when none is named *(2026.12.4.1+)*.

### `mcpp.config` — the configuration a run of the home is given *(2026.12.4.1+)*

```
mcpp self config --format json
```

```jsonc
{
  "home":   "/home/u/.mcpp",
  "config": "/home/u/.mcpp/config.toml",
  "mirror": {"value": "CN", "reason": "time zone Asia/Shanghai"},
  "indices": [{"name": "mcpplibs", "url": "https://github.com/mcpplibs/mcpp-index.git",
               "artifact": true, "default": true}],
  "retention": {"cacheUnusedDays": 30, "cacheMaxSize": 53687091200, "buildKeepDays": 3},
  "notices": {"update": true},
  "provider": {
    "name": "xlings", "pinned": "2026.12.5.3", "installed": true,
    "version": "2026.12.5.3", "protocol": "1.20",
    "binary": "/home/u/.mcpp/registry/bin/xlings", "binaryMode": "bundled",
    "home": "/home/u/.mcpp/registry", "borrowed": false,
    "upstreams": [], "archives": [], "archivesFrom": "",
    "state": "/home/u/.mcpp/registry/.xlings.json"
  }
}
```

`mirror.reason` is what mcpp inferred the value from, or `stated with mcpp self
config --mirror`; an empty `value` has the reason `none stated; a new home is
given one`. `provider.binaryMode` is `[xlings] binary` (`bundled`, `system` or a
path); `unmet`, present when the provider cannot serve this mcpp, says why: the
one mcpp ships is then replaced by the next build, and one the configuration
names gives way to the one mcpp ships.
`version` and `protocol` are present when `installed` is true. `archivesFrom`
names the tier the archive directories come from. `state` is the path of the
provider's own record, whose contents are not part of the document. The command
writes nothing; `--format` does not combine with `--mirror`,
`--cache-unused-days`, `--cache-max-size`, `--keep-days` or `--update-notice`.
`notices.update` is `[notices] update` *(2026.12.20.1+)*; `cacheMaxSize` is
`[cache] max_size` in bytes, `0` for none *(2026.12.29.1+)*.

### `mcpp.self.update` — an update of mcpp through xlings *(2026.12.20.1+)*

```
mcpp self update --format json
```

```jsonc
{
  "channel": "xlings",
  "program": "/home/u/.xlings/data/xpkgs/xim-x-mcpp/2026.12.20.1/bin/mcpp",
  "home": "/home/u/.xlings",
  "xlings": "/home/u/.xlings/subos/current/bin/xlings",
  "command": ["/home/u/.xlings/subos/current/bin/xlings", "update", "mcpp", "-y"],
  "exitCode": 0,
  "reason": "none"
}
```

`channel` is the way the running mcpp was installed, as a sentence names it
(`xlings`, `Homebrew`, `a development build`, …). `exitCode` is the status of
xlings, which is also the command's; what xlings wrote goes to standard error. A
refused update has no `xlings`, `command` or `exitCode`: `reason` is
`self-update-no-xlings` or `self-update-other-channel` and `message` is the
refusal's text, the command's status 2.

### `mcpp.xpkg` — a parsed descriptor

```
mcpp xpkg parse <file.lua> --format json
```

`data` is the same document `--json` prints bare.

A descriptor whose `mcpp` field is an inline table yields the full document:
`namespace`, `name`, `versions`, `standard`, `import_std`, `sources`,
`include_dirs`, `generated_files`, `generated_contents`, `targets`,
`unknown_keys`. A descriptor without an inline table reports `"form": "A"`
in place of the build information. Both forms carry `versions` — the per-OS
version keys of the descriptor's `xpm` tables.

### `mcpp.cache` — the global build cache

```
mcpp cache list --format json
```

`data` is `{root, entries[]}`, the same document `--json` prints bare.

### `mcpp.cache.stats` — what the build cache holds and occupies *(2026.12.29.1+)*

```
mcpp cache stats --format json
```

```json
{
  "root": "/home/u/.mcpp/build-cache/v1", "entries": 812,
  "bytes": 5562564608, "occupied": 4117954560,
  "limits": {"max_size": 53687091200, "unused_days": 30},
  "kinds": [{"kind": "pkg", "entries": 164, "bytes": 1503238553}]
}
```

`bytes` is the sum of the entries' sizes and `occupied` counts each content once.
A limit of `0` is none.

### `mcpp.why.sources` — the source of each tool *(mcpp 2026.10.1.3+)*

```
mcpp why sources|tool <name>|payload <ns:name> --format json
```

It resolves and reports; it does not build. `data` is:

| field | |
|---|---|
| `topic` | `sources`, `tool` or `payload` |
| `subject` | the name the question narrowed to, empty for `sources` |
| `status` | `ok` or `refused` |
| `reason` | a refusal token, or `none` |
| `sources[]` | one entry per subject |

Each entry is `{subject, value, class, origin, decidedFor, considered[]}`:

- `subject` is `toolchain.build`, `toolchain.bootstrap`, `payload:<ns>:<name>`
  or `tool:<module>:<name>`;
- `class` is `managed`, `pinned`, `custom`, `program` or `host` — the first two
  are the ecosystem's, the rest are a person's or a machine's;
- `origin` is `{kind, file, line, key}`, where `kind` is `default`, `manifest`,
  `env`, `config`, `build-program` or `graph`;
- `decidedFor` names the package whose declaration it answers;
- `considered` lists what was consulted and what each answered.

```jsonc
"sources": [ { "subject": "payload:xim:cmake", "value": "/usr/bin/cmake",
               "class": "custom",
               "origin": { "kind": "manifest", "file": "mcpp.toml", "line": 22,
                           "key": "[xlings.overrides]" },
               "decidedFor": "mcpp:plugins",
               "considered": ["payload xim:cmake@>=3.31 (not installed: overridden)"] } ]
```

Every build writes the same record into
`target/.build/<key>/resolution.json` under `sources`. The subject
`sysroot` records the target base's statement; `run_under` records the
execution host's wrapper. `mcpp why sysroot --format json` is
`mcpp why sources sysroot` (2026.10.24.1+).

`resolution.json` also carries two objects that describe the target base and
the execution host (2026.10.24.1+), on every build:

```jsonc
"base": { "form": "path", "statement": "path:/work/app/third_party/sysroot",
          "address": "gnu-sysroot", "runtime": "binding",
          "root": "/work/app/third_party/sysroot",
          "c_abi": { "impl": "glibc", "version": "2.31" }, "multiarch": "",
          "loader": "/work/app/third_party/sysroot/lib64/ld-linux-x86-64.so.2",
          "runtime_dirs": ["/work/app/third_party/sysroot/lib64"],
          "identity": "3d9bbfa57f6acda6" },
"execution": { "run_under": ["remote-run", "team-mac", "--"], "origin": "mcpp.toml:15" }
```

`form` is `default` for the ecosystem's own base, and then the other fields
describe what the engine resolved by default.

### `mcpp.why.build-programs`, `mcpp.why.compat` and `mcpp.why.features` *(mcpp 2026.10.11.1+)*

```
mcpp why build-programs --format json
mcpp why compat --format json
mcpp why features --format json      # 2026.11.21.1+
```

Every topic of `mcpp why`, in text and in JSON, answers for the build the question states: `--target`,
`--profile` *(2026.12.26.1+)*, `--features`, `--toolchain`, `--sysroot` and `--platform`.
Each prepares the build as `mcpp why` does and reports what it recorded; `data`
carries `status` (`ok` or `refused`) and:

| kind | field | content |
|---|---|---|
| `mcpp.why.build-programs` | `graphs[]` | one entry per build programs' graph: `workspace` (its directory) and `programs[]`, each `{member, package, source, libraries[], identity, binary}` |
| `mcpp.why.compat` | `uses[]` | one entry per use of a deprecated reading: `{id, where, detail, warned, since, floor, canonical, docs}`; `warned` is false in a manifest the build does not edit |
| `mcpp.why.features` | `packages[]` | one entry per package of the resolved graph, the root first: `package` (as in `resolution.json`), `root`, `manifest_dir` and `features`: `list` (the features the package declares, each as in `mcpp.search`) and `active` (those the build activates) |

### `mcpp.why.target`, `mcpp.why.flags` and `mcpp.why.platform` *(mcpp 2026.11.9.1+)*

```
mcpp why target   [--target <t>] --format json
mcpp why flags    [<unit>] [--target <t>] --format json
mcpp why platform [--target <t>] --format json
```

`data` carries `status` and:

| kind | field | content |
|---|---|---|
| `mcpp.why.target` | `target` | `{request, identity, provider, priority, fallback, why, candidates[]}`, each candidate `{identity, provider, priority, available, why}` (SPEC-016 §7) |
| `mcpp.why.flags` | `flags` | `{identity, units[], link[]}`: each unit `{file, package, words[]}`, each word `{word, layer, detail}`, the layer one of compiler, row, platform, toolchain, package, engine. Of a `-std=` word (`/std:`), `detail` states whose standard it is and why the unit has it (2026.12.22.3+); where a command carries two, the later one is taken |
| `mcpp.why.platform` | `platform` | `{package, version, defines[], serves[], warnings[]}`, each served `{identity, provider, priority}`; `null` when the build uses no platform package |

`engineModules` in `mcpp.env` is the directory of the engine interface package
of this mcpp version, which a build program's graph depends on (30 —
`build.mcpp`); it exists once a build program has been compiled.

### `mcpp.toolchain.list` — the installed toolchains and the targets this host serves

```
mcpp toolchain list --format json
```

`data` is `{host, toolchains[], targets[]}`. A toolchain is
`{family, version, default}` — plus `source: "system"` for a Visual Studio
installation, which is located on the machine rather than installed by mcpp. A
target row is `{target, note, toolchain, pin, status, default}`, and `status` is
one of `installed` / `available` / `via dependency graph` / `planned`.
A target row also carries `platform` (2026.10.27.1+): the platform package the
target table selects for it (`mcpplibs.openkal-platform@0.34.8`), or `null`.

**`toolchain` and `pin` are not the same field twice.** `toolchain` is what
the row is associated with — the installed payload on an installed row, the
convention on a vocabulary row. `pin` is only ever the target table's
convention, and is empty for a row that has none. `x86_64-linux-gnu` has an
installed gcc and no convention at all, so selecting "rows whose convention is a
gcc" must read `pin`.

### `mcpp.why.toolchain` — the resolution for one (target, toolchain) pair

```
mcpp why toolchain [--target <triple>] [--toolchain <spec>] --format json
```

It resolves and reports; it does not build. `data` is:

| field | |
|---|---|
| `requested` | `{target, toolchain}` — what was asked for |
| `status` | `ok` or `refused` |
| `reason` | a refusal token, or `none` |
| `compiler` | `{family, version, driver, chosenBy}` — the driver that would run, and why |
| `triple` | `{requested, toolchain, llvm}` |
| `cLibrary` | `{mode, path, origin, suppliesTarget}` — `mode` is `sysroot` / `payload-first` / `none`; `origin` is `payload` / `subos` / `host` / `none` |
| `layers[]` | the five target-side layers: `{layer, interface, impl, origin, subset, version, interfaces}`; `version` is the kernel-abi layer's measured version where the system publishes its kernel headers as a package (empty otherwise), `interfaces` the layer's interfaces (`null`: unstated, every one) *(2026.11.23.1+)* |

**`compiler.chosenBy` answers "why this one".** `{origin, requiredBy,
replaced}` — `origin` is the same phrase the build's status line uses
(`[toolchain] in mcpp.toml`, `your default`, `target default`,
`required by the dependency graph`, `first-run default`). `requiredBy` names the
package when a `requires = ["mcpp:compiler=…"]` decided it, and `replaced` names
the spec that was displaced; both are empty when nothing was.

```jsonc
"compiler": { "family": "clang", "version": "22.1.8", "driver": "…/clang++",
              "chosenBy": { "origin":     "required by the dependency graph",
                            "requiredBy": "openkal-llvm-runtime@0.1.3",
                            "replaced":   "gcc@16.1.0" } }
```

Without it a consumer asking *why* would have to parse the status line — the
substring matching this document exists to remove.

**`cLibrary` and `layers[].c-abi` answer two questions, and `suppliesTarget`
says which one governs.** `cLibrary` describes the *payload's* link model — the
search paths a payload-supplied C library would use. `layers[].c-abi` describes
the *build*. When a dependency supplies the C library the two diverge, and
before `suppliesTarget` existed the document reported both with no way to tell
them apart:

```jsonc
"cLibrary": { "origin": "payload", "path": "…/xim-x-glibc/2.44/lib64",
              "suppliesTarget": false },   // ← added; the payload is not in the artifact
"layers":   [ { "layer": "c-abi", "interface": "musl",
                "impl": "openkal-musl@0.3.5", "origin": "graph" } ]
```

A field was added rather than `cLibrary` renamed or `mode` widened, because §7
promises that fields are added and never removed and that a field's meaning
never changes.

**`layers[].interface` changed VALUE for a payload-supplied glibc in
2026.9.1.1** — from `gnu` to `glibc`, and on Windows from `gnu` to `ucrt`. The
field's meaning is unchanged (it still names the implementation), so §7 holds;
what changed is that it stopped reporting the triple's env segment, which is a
request rather than an implementation and is not the name of any C library. The
values are now the ones [22 — The Target Side](22-target-side.md) has always
listed, and a package may compare against them in a `cfg(c-abi = …)` predicate.
A client keying on the literal `gnu` needs updating; `musl`, `picolibc` and
`libSystem` are unaffected.

**`reason` is a token, not a sentence.** The refusal's message is still
written for a person and still names the target, the rule and the way out — but
a program classifying the outcome reads `reason`:

| `reason` | |
|---|---|
| `unknown-target` | the spelling names no row, and no `(arch, os)` group either |
| `ambiguous-request` | several rows serve this `(arch, os)` and none is the default |
| `compiler-requirement-conflict` | the graph's required compiler cannot be used here |
| `tier-planned` | the row exists in the vocabulary; nothing is wired yet |
| `host-cannot-serve` | no payload here, and no dependency supplied the system |
| `capability-pin` | the row's toolchain is a capability, not a preference; also cl.exe, named for a target of another ABI than Windows' MSVC *(2026.12.26.1+)* |
| `managed-only` | `--managed-only` met a source that is not the ecosystem's: the message names each one and where it was stated *(2026.10.1.3+)* |
| `payload-override` | an `[xlings.overrides]` entry names a path that does not exist, a version a requirement refuses, or is stated by a dependency *(2026.10.1.3+)* |
| `payload-request` | a build program asked for a payload no manifest of this build declares `provision = "on-request"`, or asked again in three consecutive runs *(2026.10.1.3+)* |
| `lto-export-discovery` | a PE shared library whose exports are discovered would be compiled by cl.exe into `/GL` objects, which hold no symbol table: `windows_auto_export = true` stated under `lto = true`, or `/GL` written into the flags of a package it links *(2026.10.5.2+)* |
| `local-toolchain` | a toolchain named by path, or stated by a build program's toolchain phase, cannot be used: no driver, a contradicting family, a missing tool, or `spec` stated with a key only a toolchain named by path has *(2026.10.1.3+)* |
| `target-base` | the target base (`sysroot`) cannot serve this build: a spelling the row does not take, a path that does not exist, a directory that supplies no C library, a C library older than the compiler's runtime requires, a native base without its loader, or a second C library supplier in the graph *(2026.10.24.1+)*; the kernel headers: a prebuilt `layers` form on a row or layer that takes none, a payload without the target architecture's headers, no headers to answer the default, or a measurement that contradicts the statement *(2026.11.23.1+)* |
| `convention-unreplaced` | the convention was overridden and nothing replaced it |
| `os-mismatch` | the requested and resolved triples name different systems |
| `layer-requirement` | a package requires a layer the resolution did not give it |
| `layer-ordering` | the five layers do not stack |
| `layer-cycle` | the packages that supply the layers require one another in a circle (a kernel-abi written above a C library under a C library written above a kernel-abi); the message names each package, the layer it supplies and the layer it requires, and carries the token in brackets *(2026.11.10.1+)* |
| `exclusive-capability` | two packages provide one capability and at least one declared it exclusive |
| `version-floor-unmet` | a package requires more of the machine than the machine was declared to have |
| `accel-mismatch` | a `[build] sources` entry is constrained to a device set this build does not cover |
| `accel-backend-undeclared` | a `[build] sources` entry names a backend its own package does not list in `[package] accelerators` |
| `device-source-unconsumed` | a device-kind source reached no action, so nothing compiles it |
| `host-module-missing` | `build.mcpp` imports a module no dependency supplies as a host module |
| `runtime-closure` | an image's `DT_NEEDED` is not answered at load time by the file its link read for it: no file on the image's search path answers it, or another file of that name does (2026.11.27.1+) |
| `static-tls-image` | a shared image whose exact `exports` say a host loads it by `dlopen` asks for the static TLS block (`DF_STATIC_TLS`) with more than the C library serves to such an image (2026.11.27.1+) |
| `soname-collision` | two shared libraries of one build are loaded by one name, their file name or a stated `soname` (2026.11.27.1+) |
| `build-program-unpublished-input` | `mcpp publish`: the package's build program reads a file its archive does not carry -- one outside the package's directory, or one HEAD does not track (2026.11.21.1+) |
| `agent-skill-doc-unpublished` | `mcpp publish`: the file `[package] agent_skill_doc` names is not in the package, or HEAD does not track it (2026.12.6.1+) |
| `companion-too-old` | a companion stated beside the toolchain (`companions = { binutils = ... }`) is older than the one the toolchain's payload declares (SPEC-006 section 2.9) |
| `tool-version-conflict` | two declarations name one xlings package at versions that cannot both hold |
| `shared-library-cxx-runtime` | a dependency's C++ shared library in a graph whose C++ runtime is a package, with no private copy stated |
| `offline-download-required` | the run is offline and the plan needs a download: a toolchain, a package, a git revision or the package index; from 2026.11.21.1, with no archive directory named *(2026.9.16.1+)* |
| `artifact-unavailable-offline` | the run is offline, archive directories are named, and neither they nor the download cache hold an archive the plan needs; the message carries the provider's list *(2026.11.21.1+)* |
| `bundle-older-than-lock` | `mcpp fetch --from`: the bundle lacks a version `mcpp.lock` records *(2026.11.21.1+)* |
| `index-location-named-twice` | two entries of the effective `[indices]` (a manifest's, or a member's beside its workspace's) name one directory, or one repository at one pin; the message names both and the location *(2026.11.22.1+)* |
| `environment-declaration` | `[xlings] subos = { path }` names a project file of xlings that is not there, cannot be read, or whose lock does not satisfy it; mcpp reads the file and its lock and writes neither *(2026.12.20.1+)* |
| `package-cycle` | the dependency graph contains a cycle of packages; the message names its edges *(2026.9.16.1+)* |
| `program-cxx-runtime-split` | a program or test that states a self-contained C++ runtime loads a C++ shared library of the build that couples to a shared one *(2026.9.16.1+)* |
| `runtime-form-absent` | `cxx_runtime` states the run-time a process holds once, and the target's run-time has the static form only *(2026.12.26.1+)* |
| `static-package-in-two-images` | a static package several images of the build reach, on a target where an image cannot use another image's copy *(2026.9.16.1+)* |
| `c-env-unrealisable` | the resolved C library's `[c-abi]` declaration has no known realisation for this target, or the resolved compiler cannot carry one out *(2026.9.18.1+)* |
| `c-env-verification-mismatch` | the probe compiled with the realised `[c-abi]` configuration disagrees with what was declared *(2026.9.18.1+)* |
| `platform-dependency` | `[build] platform-dependencies = "refuse"` and a package in the graph brings a platform SDK *(2026.9.18.1+)* |
| `interface-not-provided` | a package's `[kernel-abi] requires-interfaces` names an interface the resolved implementation does not provide *(2026.9.20.1+)* |
| `apple-sdk-absent` | the target needs an Apple SDK this machine does not provide; it is located rather than installed, because it is not redistributable |
| `lld-required-absent` | the target links through lld directly and the resolved toolchain payload ships none |
| `host-tool-toolchain` | `build.mcpp` under a cross `--target` needs a resolvable HOST toolchain and none is set |
| `std-module-precompile` | the standard library's module could not be precompiled for this configuration |
| `msvc-redist-unavailable` | an explicit `cxx_runtime = "toolchain-coupled"` on an MSVC-ABI row whose toolset has no redistributable directory to stage *(2026.9.28.1+)* |
| `crt-declared-under-host-coupled` | a file of the MSVC C++ runtime is declared beside the program while its contract is host-coupled, under which the system's runtime serves it and no copy is placed *(2026.9.28.2+)* |
| `platform-not-a-platform` | the package selected as the target's platform has no `[platform]` section *(2026.10.27.1+)* |
| `platform-target-unserved` | the selected platform does not serve the target: the triple is not among its `targets`, and a host triple is not among its `[platform.hosted] targets` *(2026.10.27.1+)* |
| `platform-tool-absent` | a program the platform's link or seal runs (`okld` for an ok image) is neither built by the graph nor found on this machine *(2026.10.27.1+; `image-tool-absent` in 2026.10.26.2)* |
| `platform-version-group` | a package of the platform's version group is in the graph at another version *(2026.10.27.1+)*, or no release of a platform series admits the build's requests *(2026.11.19.1+)* |
| `platform-phase-directive` | a platform's plugin stated a directive its phase does not take *(2026.10.27.1+)* |
| `library-not-at-hand` | a library stated by name has no source in a link that a platform drives with `ld.lld` *(releases after 2026.12.31.2)* |
| `driver-word-in-link` | a link statement holds a word that asks a compiler driver for a library, a run-time or a form of link, and a platform starts `ld.lld` for the link itself *(releases after 2026.12.31.2)* |
| `lock-wait-exceeded` | another run held a lock past the wait limit (`--lock-wait`, `MCPP_LOCK_WAIT`, `[build] lock_wait`); the message names the holder *(2026.12.4.1+)* |
| `lock-unavailable` | the system cannot lock a file mcpp needs: permissions, a read-only or lockless file system, no descriptor left; waiting would not end *(2026.12.4.1+)* |
| `vcs-unavailable` | `mcpp new` was asked for a repository and git cannot run *(2026.12.4.1+)* |
| `test-output-collision` | a test program and an executable target of one package write one file; the message names the test's file or directory to rename *(2026.12.4.1+)* |
| `product-directory-collision` | a program or a test of the workspace's own package is the file `bin/<name>`, and a selected member without a namespace has its products in the directory of that name *(2026.12.31.1+)* |
| `toolchain-has-no-archiver` | a toolchain named by path has no archiver, in its tree or on PATH *(2026.12.4.1+)* |
| `compiler-without-modules` | a unit declares or imports a module, and the compiler has no C++ modules (GCC before 14, or a tree's driver that refused a module unit) *(2026.12.4.1+)* |
| `not-a-package-of-mcpp-pack` | `mcpp emit xpkg --package` was given an archive that `mcpp pack` did not write *(2026.12.4.1+)* |
| `package-without-description` | a library package an earlier mcpp wrote carries no mcpp-package.json, which an index entry is written from *(2026.12.4.1+)* |
| `emit-inside-a-package` | `mcpp emit xpkg` ran in the directory of a library package, which is not a source tree *(2026.12.4.1+)* |
| `package-name-form` | `mcpp emit xpkg --name` was given a word that names no package in an index *(2026.12.26.1+)* |
| `package-built-outside-the-ecosystem` | the package was built with a toolchain named by path, whose environment no index entry can supply *(2026.12.4.1+)* |
| `cps-no-matching-package` | a build program's `mcpp::cps_package` names a package no description in its prefixes matches: none is there, or none is for this build's platform or the requested version *(2026.12.4.1+)* |
| `cps-components-unstated` | a build program's `mcpp::cps_package` names no component, and the package states no default components *(2026.12.4.1+)* |
| `cps-component-not-found` | a component a `mcpp::cps_package` names, or one of them requires, is not in its package *(2026.12.4.1+)* |
| `cps-description-invalid` | a file a `mcpp::cps_package` reads is not a CPS description, its prefix cannot be found from it, or the list of modules it names cannot be used *(2026.12.4.1+)* |
| `define-conflict` | two dependency edges request different values of one assignable macro, and the root did not decide *(2026.12.9.1+)* |
| `define-decision` | two decisions of one assignable macro differ *(2026.12.9.1+)* |
| `define-unknown` | a dependency edge names an assignable macro the package does not declare *(2026.12.9.1+)* |
| `define-value` | an assignable macro's value is not of its declared type or outside its range *(2026.12.9.1+)* |
| `define-owner` | an assignable macro's declaration is not a finite assignment the package can own *(2026.12.9.1+)* |
| `feature-mutex-group-conflict` | two consumers request different members of one feature mutex group and no root override decides *(2026.12.18.1+)* |
| `feature-mutex-group-decision` | two root-level decisions select different members of one feature mutex group *(2026.12.18.1+)* |
| `feature-mutex-group-unset` | a `required = true` feature mutex group has no request and no decision *(2026.12.18.1+)* |
| `feature-mutex-group-gate` | a member of a gated feature mutex group was requested while its gate feature is inactive *(2026.12.18.1+)* |
| `feature-mutex-group-owner` | a `[feature-mutex-groups.*]` declaration violates its ownership or schema rules *(2026.12.18.1+)* |
| `dependency-key-identity` | a dependency key names another identity than the manifest it reaches declares, and the graph holds a second package of that name *(2026.12.20.1+)* |
| `provider-unavailable` | the provider of this home is the machine's xlings, and its program, its handshake against the requirement table, or its home is not there; the message names which and the two ways out *(2026.12.20.1+)* |
| `provider-home-problem` | the machine's xlings failed an install in its own home; what it said, `mcpp self doctor` and `mcpp self init --provider builtin` follow *(2026.12.20.1+)* |
| `provider-payload-unusable` | a payload of the machine's xlings is still incomplete after its install *(2026.12.20.1+)* |
| `provider-not-owned` | a change of the provider's home (its mirror) was asked without a terminal and without `-y`, and that home is the machine's xlings'; the message names both ways to make it *(2026.12.20.1+; `-y` since 2026.12.22.2)* |
| `self-update-no-xlings` | `mcpp self update` found no xlings, neither in the home whose store holds this mcpp nor on `PATH`; the message gives the host's xlings installer *(2026.12.20.1+)* |
| `self-update-other-channel` | `mcpp self update` was asked of an mcpp another channel installed; the message names the channel and the steps to an mcpp xlings installs *(2026.12.20.1+)* |
| `other` | a refusal whose branch has not been given a token yet |

**One token is also printed by `mcpp build` itself.**
`interface-not-provided` appears in the refusal's own message, in brackets, the
way `E0006` does. A refusal that only a person can recognise forces every
machine consumer to match prose, and prose a package's own compile error could
coincidentally contain; the mcpp-index compatibility measurement tells "this
graph does not supply what the member asked for" from "the member did not
build" on exactly this token, and that distinction decides whether a member
counts against a compatibility figure.

**Two tokens are printed by a build that fails while it runs** (2026.11.19.1+),
in brackets, in the failure's own message; they are not refusals of the target
and do not appear as `reason`:

| token | |
|---|---|
| `compiler-run-occupied` | an interrupted build of the configuration left compiler units that are occupied or not yet decidable; the message names their number, the state directory and the way out |
| `spawn-too-large` | the system refused to start a program for the size of its arguments and environment; the message names both counts and byte sizes |

**Exit 0 whenever the question was answered, including "refused".** "Would
this build, and if not why" is answered successfully by "no, because the row's
pin is a capability". A non-zero exit means the query itself could not run.

**Its effects are broad on purpose.** `--protocol-version` lists `network`,
`write-global-cache` and `exec-build-script` for this command: the answer comes
from the same resolution a build performs, which may fetch packages, install a
payload and run a dependency's build program. A client gates on that table
*before* running anything, so an omission would be a safety claim that is not
true.

### `mcpp.build-database` — the build plan as a build database *(mcpp 2026.9.15.1+)*

```
mcpp emit build-database [--spec s1|compile-commands] --format json
```

It plans as `mcpp build --configure-only` plans, with the same selectors, and
writes nothing into the project. `data` is:

| field | |
|---|---|
| `spec` | `{"name": "s1", "version": "0.4.0"}` (0.3.0 before 2026.11.23.1, 0.2.0 before 2026.9.28.1), or `{"name": "compile-commands"}` with `--spec compile-commands` |
| `database` | the document of that specification: an S1 build database, or the entries `mcpp build --configure-only` writes to `compile_commands.json` |
| `watch` | the inputs whose change can change the document: paths and glob patterns relative to the workspace root, or absolute paths |
| `inputs-fingerprint` | `fnv1a:<16 hex digits>`, a digest of those inputs, the mcpp version and the selectors |

Without `--format`, the command prints the document alone; `-o <file>` writes
whatever it would print to `<file>` instead. The content of the document, the
no-write guarantee and the `watch` rules are
[SPEC-005](specs/build-database.md).

Since 2026.9.28.1 an S1 set also names the files that its package's build
program generates, in `ide.generated` (S1 0.3.0 section 7.2). The command runs no
action, so such a file does not exist yet in the directory the document names.
Each entry gives the path a `mcpp build` of the same selection writes
(`build-path`) and the step that writes it, so that an editor can say "generated,
build once" instead of reporting a missing header.
Since 2026.11.23.1 an entry of `kind` `source` also carries `origin` when its
action states one with `.origin(...)` ([30](30-build-mcpp.md)): the authored
file the generated unit is a transformed copy of (S1 0.4.0 section 7.2).

`emit` plans every selected member on its own (#699 item 1): one member's
planning failure does not cost its siblings'. Outside a project, or when
every selected member fails to plan, the envelope omits `data` and exits 1,
with one diagnostic per failed member: `MCPP_BUILD_DATABASE_NO_PROJECT`
outside a project; `MCPP_OFFLINE_DOWNLOAD_REQUIRED` when an offline plan
(`--offline`, `MCPP_OFFLINE`, `[build] offline`, `MCPP_NO_AUTO_INSTALL`) needs
something that has to be downloaded (a toolchain, a package, a git revision or
the package index; the message names the first one), whether no archive
directory was named or none held it; or `MCPP_BUILD_DATABASE_PLAN_FAILED`
when planning fails for any other reason. The offline code is not a defect
of the project: one run without `--offline` removes it. Each member's
diagnostic carries `path`, that member's `mcpp.toml` relative to the
workspace root.

When at least one selected member planned, `data` is present and describes
every member that did: a member that failed contributes no set, one `error`
diagnostic as above, and its `mcpp.toml` and `build.mcpp` (when present) join
`watch`. The exit status is still 1 whenever any diagnostic is an error, so a
consumer reads three outcomes structurally — no `data`; `data` with `error`
diagnostics, describing everything except what they name; `data` with none —
without parsing a message.

A package whose build program fails (#699 item 2) is described without that
program's directives: the manifest's own configuration, the toolchain, the
module graph and the standard-library units are described as usual, and one
`error` diagnostic, `MCPP_BUILD_DATABASE_PROGRAM_FAILED`, names it, with
`path` naming its `build.mcpp`. A later failure that follows from the missing
directives fails the whole member instead, under the rule above. The command
builds no host tool (mcpp 2026.9.27.1+): a requested tool already in the
global tool store is used, and one that is not is deferred, reported as the
note `MCPP_BUILD_DATABASE_HOST_TOOL_DEFERRED` naming the tool and its package.
The build program that requested it receives the path the tool will be
published at, and configures as it would after the tool was built. `mcpp build`
is unaffected: it builds the tool, and a build program or a host tool that
fails there still fails the build.

| code | severity | |
|---|---|---|
| `MCPP_LOCK_WOULD_CHANGE` | warning | the resolution differs from the project's `mcpp.lock`, which the command does not write |
| `MCPP_GENERATED_FILE_NOT_MATERIALIZED` | warning | a root `[build] generated_files` entry is missing or stale on disk, and the command does not write it |
| `MCPP_BUILD_DATABASE_STD_UNIT_UNDESCRIBED` | warning | no standard-library build command names its module source, so that unit is not listed |
| `MCPP_BUILD_DATABASE_HOST_TOOL_DEFERRED` | note | a requested host tool is not in the tool store and is not built by the command; the plan names the path it will be published at (2026.9.27.1+; replaces the 2026.9.26.2 warning `MCPP_BUILD_DATABASE_HOST_TOOL_UNBUILT`) |
| `MCPP_BUILD_DATABASE_PAYLOAD_DEFERRED` | note | a build program asked for a payload declared `provision = "on-request"`; planning installs nothing, names the program and the packages, and describes the plan without them (2026.10.1.3+) |
| `MCPP_BUILD_DATABASE_PROGRAM_FAILED` | error | a build program failed; its package is described without its directives |
| `MCPP_INDEX_REQUIRES_NEWER_MCPP` | note | an index refreshed by this run requires a newer mcpp; the previous copy was kept or restored, or none is usable (2026.9.28.1+; the same notice a terminal run prints as its closing `tip:` line) |
| `MCPP_BUILD_PROGRAM_INCLUDES_HEADER` | note | a build program of the project includes a standard, system or package header; the recommended form imports it (docs/30, "Headers or modules"); said once per project (2026.11.21.1+) |
| `MCPP_BUILD_PROGRAM_READS_OUTSIDE` | warning | a build program's compile read a file outside its package, the store and its `[build-dependencies]`; said once per package and file (2026.11.21.1+) |
| `MCPP_BUILD_PROGRAM_DEPRECATED` | warning | a build program received an answer under a deprecated reading (`ambiguous-contract-name`, docs/51) (2026.11.21.1+) |

`--protocol-version` declares `init-mcpp-home`, `read-project`, `network`,
`write-global-cache` and `exec-build-script` for the command, and never
`write-project`.

### `mcpp.pack` — the products of a pack *(mcpp 2026.9.16.1+)*

```
mcpp pack [target] [--pkg-format <f>] [--target <triple>...] --message-format json
```

The envelope is printed once, after the command finishes; every human line goes
to stderr, including what the build programs and tools the pack starts print.
`data` is:

| field | |
|---|---|
| `artifacts` | one record per produced artifact: `path` (absolute), `type` (`file` or `directory`), `format` (the container resolved for this pack: the command line's `--pkg-format`, else `[pack] format`, else `zip` for a Windows program and `tar` otherwise), `targets` (the canonical triple of each leg that went into it) and `sha256` (a file's digest; `null` for a directory; 2026.10.27.1+). A dispatched format reports the terminal outputs of the actions the request introduced; a several-`--target` Android pack reports one artifact whose `targets` lists every leg; a pack of a package per leg (2026.10.30.1+) reports each package with its own leg. A library pack (2026.12.18.1+) reports its artifacts with the same fields: a multi-leg built-in container lists every leg, and a provided format (single-leg only) lists that leg |
| `stage` | the tree the artifact was made from: `dir`, `manifest` (the stage manifest below) and `closure` (`walked` or `not-walked`); `null` for a library package, when no tree was staged, and for a pack of several members |
| `linkage`, `mode`, `pkgFormat` *(2026.10.27.1+)* | the three choices of the pack ([10](10-pack-and-release.md)): `linkage` is `static`, `shared` or `declared`; `pkgFormat` is the `format` of the artifacts (`tar`, `zip`, `dir`, `single-file`, or a provided format) |
| `legs`, `systems` *(2026.10.27.1+)* | the canonical triple of each leg the command named (a target set expanded; 2026.10.30.1+), and the `<os>-<arch>` of each runner a self-contained tree of images carries |
| `pkgFormats` *(2026.10.30.1+)* | every container written, in the order `--pkg-format` named them; `pkgFormat` is the first |
| `runsOn` *(2026.10.30.1+)* | where the package runs, as its `mcpp-package.json` `runs_on` says: `{"self": ["linux-x86_64", …], "with": {"okrun": […]}}`; a single file's pairs are its files' |
| `stages` *(2026.10.1.1+)* | present only for a pack of several members (`--workspace`, or `-p` repeated): one record per member in `[workspace] members` order, with `member` (the qualified package name) and the `dir`, `manifest` and `closure` of `stage` |

For a pack of several members `artifacts` lists every member's artifacts, in the
same member order, and each record gains `member`, the qualified package name of
the member it belongs to. A pack of one member has neither `stages` nor
`member`: the envelope is the one it always was.

A library pack's `data` (since 2026.12.18.1) carries no `linkage`, `mode`, `pkgFormat`, `pkgFormats`,
`legs`, `systems` or `runsOn`; `stage` and `stages` are `null`. Its `artifacts`
records still carry `path`, `type`, `format`, `targets` and `sha256`.

A failure omits `data`, exits with the command's exit status and carries the
diagnostic code `MCPP_PACK_FAILED`; the reason is on stderr. A pack of several
members that failed for some of them carries one `MCPP_PACK_FAILED` diagnostic
more for each such member, naming it, and omits `data` as well: the members that
were packed are on disk and named on stderr. The per-run
`effects` are `read-project`, `write-project` and `write-global-cache`, with
`exec-build-script` when a build program ran. `--protocol-version` declares
`init-mcpp-home`, `read-project`, `write-project`, `network`,
`write-global-cache` and `exec-build-script` for `pack`.

### `mcpp test --message-format json` — the test stream

```
mcpp test [pattern] [--workspace] --message-format json
```

This stream predates the envelope of §2 and is not wrapped in it: it is NDJSON,
one record per test as each finishes (under `--no-run` and `--cases`, as each is
built; from 2026.11.8.1), then one summary record per member. A
`--workspace` run ends with one `workspace_summary` record. A test over several
members adds one `group_build` record per group, before the group's first test
record. The §7 guarantees apply to it — fields are added and never removed, and
a field's meaning never changes — and the fields below are the contract as of
2026.9.2.1, with the additions each row dates.

Per test:

| field | |
|---|---|
| `member` | the workspace member, or `""` outside a workspace |
| `test` | the path-based test name (`tests/00-a/0.cpp` → `00-a/0`) |
| `status` | `pass`, `compile_fail`, `run_fail`, `not_run`, or `built` |
| `exit_code` | the test's exit status; `0` for `not_run` and `built` |
| `signal` | the signal number when the status encodes one, else `null` |
| `duration_ms` | the wall time of the step that decided the status: the run for a test that ran, the build for a `compile_fail` |
| `build_ms` | the build time of this test's own binary in this invocation, the sum of its link edge and its main unit's compile edge in `.ninja_log`; `0` when neither was rebuilt *(2026.10.1.1+)* |
| `timed_out` | `true` when `--timeout` killed it (`run_fail`) |
| `compile_output`, `run_output` | captured diagnostics |
| `reason` | `not_run` only: why, in one sentence; `""` otherwise |
| `protocol` | the version of the test protocol the program implements, or `null` *(2026.11.8.1+, [08](08-testing.md#cases-the-test-protocol))* |
| `cases` | a program that implements it and ran: each case's `id`, `status` (`pass`, `fail`, `skip`, `xfail`, `xpass`, `invalid`), `duration_ms`, `reason` when there is one, and `failures` (`file`, `line`, `message`, `expected` and `actual` when stated) *(2026.11.8.1+)* |
| `missing` | the identifiers a selection named that the program has no case for *(2026.11.8.1+)* |
| `listed` | under `--cases`: each case's `id`, `name`, `file`, `line`, and `kind`, `tags`, `expect` when stated *(2026.11.8.1+)* |
| `guide` | the guide of the framework the test is written with, a file, when its framework states one *(2026.11.8.1+)* |
| `program`, `sources` | a test built and not run (`--no-run`, `--cases`): the program, and the files it is compiled from -- its own and those of the libraries it links -- for a runner that selects tests by change *(2026.11.8.1+)* |
| `parts` | under `--cases`, a program a run divides into processes (`[test] split = "file"`, cases in several of its files): each part's `name` (`<test>/<file stem>`, as the run's records name it) and `file` *(2026.11.10.1+, `test-parts`)* |
| `part_of` | the record of a part: the program it is a part of *(2026.11.10.1+, `test-parts`)* |
| `usage` | the program's use of the machine, as it reported it (P10.2): `user_ms`, `sys_ms`, and `peak_bytes`, `read_bytes`, `written_bytes` when stated *(2026.11.10.1+, `test-metrics`)* |

A case in `cases` also has, when the program stated them, `kind`, `tags`, `metrics` (`name`,
`value`, `unit`, and `samples`, `better`, `precision` when stated) and `bounds` (`metric`, `max`,
`min`); an entry of `listed` has `bounds` *(2026.11.10.1+, `test-metrics`)*.

**Cases as they happen** *(2026.11.10.1+, `test-case-stream`)*. A program's report is read while
it runs, and each case's beginning and end is a record of its own, before the program's record,
which still carries every case:

```json
{"case":{"member":"","test":"unit/a","id":"alpha","event":"begin","t_ms":12}}
{"case":{"member":"","test":"unit/a","id":"alpha","event":"end","status":"pass","duration_ms":3.1}}
```

`t_ms` counts from the start of the run, as the store's `started_ms` does. The `end` record has
the fields of a case in `cases`. A program that ends without a case's `end` leaves that case
begun; its program's record states it failed (protocol P5.4).

Summary record, `{"summary": {...}}`:

| field | |
|---|---|
| `member`, `passed`, `failed` | counts |
| `not_run` | tests that were built and not executed |
| `not_run_reason` | the reason shared by all of them, or `""` |
| `built` | tests built under `--no-run`, which were not to be executed |
| `elapsed_ms`, `build_ms`, `run_ms` | wall time, split |
| `build_group` | *(2026.10.1.1+)* present when the member was planned with others: the `group` of the `group_build` record whose build its tests waited for |

`build_ms` is the wall time this member's tests waited for their build. For a
member planned alone that is its own build. For a member planned with others it
is the build of its whole group, the same number for every member of the
group, and a consumer that sums `build_ms` over members deduplicates by
`build_group`; a consumer that does not sum it is unaffected. `elapsed_ms` is
the wall clock for the whole member, planning and the group's build included.

### The group record *(2026.10.1.1+)*

`mcpp test` over several members plans the members of one configuration
together and builds them once, so the build's time belongs to the group and is
stated once. One record per group precedes the group's first test record:

```json
{"group_build":{"group":0,"members":["libs/a","libs/b"],"build_ms":8210}}
```

| field | |
|---|---|
| `group` | the group's number, from 0, in the order the groups were built |
| `members` | the members planned in it, as `[workspace] members` spells them |
| `build_ms` | the wall time of the group's build: its packages and every test binary |

A member whose package does not build in a group reports
`{"error":"package","member":"…","compile_output":"…"}`, and the members of the
group whose packages build still run. A test of one member, named with `-p` or
by the command's directory, has neither the record nor `build_group`; a
whole-workspace selection (`--workspace`, or a virtual root without `-p`)
reports in the per-group form even when it holds one member.

**`built` and `not_run` are different answers and are counted apart.** Both
describe a test that was compiled and not executed, and that is where the
resemblance ends: `not_run` means mcpp tried and could not, so the question
is open and the exit code is 2; `built` means `--no-run` said not to, so the
build was the whole question and the exit code is 0. A consumer that added
the two together would report a run it never asked for as one that could not
be performed.

**`not_run` is neither `pass` nor `run_fail`, and the exit code says so
(2026.9.2.1).** A test is `not_run` when this host cannot load its artifact
(`Exec format error` on a cross target with no runner declared), or when the
declared `[target.<triple>].runner` could not be found or started. The
condition is a fact about the invocation: it is established once, the
remaining tests are reported `not_run` without being started, and the process
exits **2**. Exit 1 keeps meaning "a test ran and failed"; exit 0 means every
test ran and passed. A client that read the exit code alone as pass/fail must
handle 2, and a client that inferred "everything passed" from `failed == 0`
must also read `not_run`.

`workspace_summary` adds `tests_not_run` (the sum over members),
`tests_built` (the sum of tests built under `--no-run`) and
`unrunnable_members` (members all of whose tests were `not_run`), alongside the
existing `not_run` list, which continues to name members the
`--workspace-timeout` stopped before they started. `tests_built` is separate
from `tests_not_run` for the reason the per-member fields are: one is a
question left open, the other is a question that was not asked.

### The stage manifest

`mcpp pack` writes `<staged tree>.stage-manifest` beside the tree it stages,
and an `artifact` action that names `${mcpp.stage_dir}` depends on it (see
[30](30-build-mcpp.md#producing-a-distributable-pack_format--stage_dir-20269111)).
It is a line-oriented text file rather than a JSON envelope, and its lines form
three blocks in this order:

| Line | Content |
|---|---|
| `closure = walked` or `closure = not-walked` | the first line: whether every library the tree needs was resolved |
| `reason = <text>` | only with `closure = not-walked`; one line |
| `needs<TAB><name><TAB><where>` *(mcpp 2026.9.14.2+)* | one line per library name the closure read, sorted; `<where>` is the path of the staged library relative to the tree, `platform` for a library the target provides, or `unresolved` |
| `<size> <path>` or `link <path>` | one line per staged file or symbolic link, sorted |

`<name>` is spelled as the needing object spells it: a `DT_NEEDED` entry, a PE
import name, or a Mach-O install name. The fields of a `needs` line are
separated by TAB characters, because a name and a path may each contain a space.
A tree staged by a mode that bundles nothing (`system`, `static`) carries no
`needs` lines, and neither does a tree staged by an earlier mcpp; a reader that
places libraries itself reads these lines rather than inferring the closure from
the files under `lib/`. A library package's tree also carries `closure =
not-walked` and a single-line `reason` stating that a library tree is assembled
rather than resolved, with no `needs` lines.

`mcpp test --guide --message-format json` *(2026.11.8.1+)* prints one object,
`{"guide": {...}}`: `frameworks` (each `package`, `version`, `entry`, `protocol`
or `null`, `guide` or `null`, `repo`), `commands` (`list`, `one`, `records`,
`debug`), `docs`, and `suggest` (the dev-dependency line and repository of mtest)
when the package has no framework.

### `mcpp emit surface` and the records an invocation appends *(mcpp 2026.11.21.1+)*

`mcpp emit surface [-o FILE]` writes mcpp's surface, one item per line, `<kind> <name>`, in
the order `command`, `flag`, `key`, `reason`, each sorted by name:

```
command emit surface
flag build --target
flag --quiet
key build.cflags
key toolchain
reason unknown-target
```

The commands and flags are those of the definition the command line is parsed with (a global
flag is named without a command); the keys are the manifest's key registry (a whole table by
its name); the reasons are the tokens of the refusals' table (`mcpp.why.toolchain`, above). `--help` and `--version`, which the parser
adds, are not items, nor are the commands the help hides, which the build graph runs
(`link-output`, `dyndep`; 2026.12.4.1+).

Two variables name a file an invocation appends to; each process of the invocation appends,
so a build's own sub-builds and the compilers it starts through mcpp add to the same file:

| variable | each line |
|---|---|
| `MCPP_SURFACE_RECORD` | an item of the surface the process used, once per process: the command and flags it was given, the registry keys its manifests state, the reasons it recorded |
| `MCPP_BUILD_RECORD` | an edge a build ran (`build`, `output`, `package`, `program`, `started_ms`, `ms`, and for a compile `cpu_ms`, `peak_bytes` and `served`; `staged` for a copy of a unit of a package the cache served), or a package the cache served (`build`, `package`, `cached`, `units`): SPEC-017 B4's `builds.ndjson` |

A test kit turns the first into a case's `exercise` events (SPEC-017 P5.6), and the surface's
ledger compares the two.

## 9. The build stream and the result record *(mcpp 2026.10.26.1+)*

Every chain that builds a project — a person at a terminal, an agent with a
shell, an IDE, a CI job — ends in a run of mcpp, so what one chain needs to
learn about another's build is written by mcpp, to disk, in one form.

### `mcpp build --message-format json` — events, then `mcpp.build`

```
mcpp build [target] [-p <member>] [--release] --message-format json
```

Standard output is NDJSON. Each line but the last is an event:

```jsonc
{"schemaVersion":1,"kind":"mcpp.event","event":"plan","configuration":{"triple":"x86_64-linux-gnu","profile":"dev","fingerprint":"c0641c458b2bde43","outputDir":"/…/target/.build/c0641c458b2bde43"}}
{"schemaVersion":1,"kind":"mcpp.event","event":"progress","finished":12,"total":34}
{"schemaVersion":1,"kind":"mcpp.event","event":"artifact","artifact":{"name":"app","kind":"bin","path":"/…/bin/app","launch":{…}}}
```

| event | carries |
|---|---|
| `plan` | `configuration`: the configuration whose build directory the build has entered; `platform` and `hostPlatform` (2026.10.27.1+) are the platforms of the target and host graphs, or `null` |
| `waiting` | `holder` (`pid`, `command`, `client`, `startedAt`) and `waitedMs`: another run holds a lock this one needs, and this one waits for it (§11). From 2026.12.4.1 every wait is reported, with `resource` (what is waited for: the build directory, the install state of the home, a standard library module), `path` (the lock file) and `holderVisible` (whether the holder is a process visible here) |
| `progress` | `finished`, `total`: ninja's count of steps; a build may run more than one ninja pass, and each restarts the count |
| `diagnostic` | `diagnostic`: one diagnostic of a compiler, from the output of a failed step, in the shape of `diagnostics[]` of the record below |
| `artifact` | `artifact`: one product, as in `artifacts[]` of the record below |

The last line is the `mcpp.build` envelope, on one line. Its `data` is the
result record this run wrote (below); a run that failed before it entered a
build directory omits `data`. A build that replays the recorded build of an
unchanged tree (the fast path, of a package or of a workspace's members)
restates that build's artifacts, as events and in `data` (a workspace's,
2026.11.13.1+). Its `diagnostics` are mcpp's own errors, each
located where its message says (§2), with the code `MCPP_BUILD_FAILED`, or
`MCPP_EFFECT_DENIED` for a run that stopped before a denied effect. The
narration goes to standard error, as for every machine-readable mode.

### The result record: `result.json` and `target/.last-result.json`

A build writes `<outputDir>/result.json` (kind `mcpp.result`) when it starts
writing its build directory, with `"status": "running"`, and again when it
ends. `target/.last-result.json` (kind `mcpp.last-result`) names the record the
project's most recent build wrote. Both are replaced atomically. A build in a
terminal is therefore visible to an IDE that reads the record, and the reverse.

| field of `data` | |
|---|---|
| `command` | the command line of the run |
| `client` | the value of `MCPP_CLIENT` the caller set (§12), or `""` |
| `pid` | the process that wrote the record |
| `startedAt`, `finishedAt` | milliseconds since the epoch; `finishedAt` is `null` while `running` and after `cancelled` |
| `status` | `running`, `ok`, `failed`, or `cancelled` |
| `configuration` | `triple`, `profile`, `fingerprint`, `outputDir`, `platform`, `hostPlatform` (2026.10.27.1+) |
| `compileDatabase` | the configuration's `compile_commands.json`, or `null` |
| `artifacts` | `name`, `kind` (`bin`, `test`, `shared`, `static`), `path` (in the engine's directory of the configuration), `productPath` (where the product stands under its target and profile, `target/<target>/<profile>/bin/…`; absent for a test, 2026.12.29.1+), for a runnable product `launch`, and `entry` when the program's beginning or its entry symbol was stated |
| `diagnostics` | the compilers' diagnostics of a failed build: `severity`, `message`, `path`, `range` |

**Text** *(2026.11.19.1+)*. The record, the event stream and every envelope are
UTF-8. A compiler's text is decoded where mcpp reads it, in the encoding its
toolchain states ([SPEC-012](specs/human-output.md) §5: cl.exe, link.exe,
lib.exe and rc.exe write in the code page of the console they run in), so a
`message` holds the compiler's words in the language it speaks. A byte a
program wrote that is not UTF-8 is written as U+FFFD; the terminal and the logs
keep the program's output as it was written. A cl.exe `note` carries the
location of its file, as its `error` and `warning` lines do.

`launch` is how `mcpp run` starts the product: `argv`, `cwd`, `env` and
`via`. `env` holds only the variables mcpp sets or rewrites for the program
(its loader's search path, the variables a runtime payload needs), never the
caller's other variables, so the record holds no secret of the caller's.
`via` is `null`, `"runner"` (a `[target.<triple>].runner` wraps the program) or
`"run_under"` (an execution host wraps it). A debugger, an IDE or a CI job that
starts the program from `launch` starts it as `mcpp run` would.

`entry` says where the program begins and where its image is entered (docs/04,
`kind = "entry"` and `start`): `from` is the `"<dependency>/<entry>"` a
`main = { from }` named, `start` the stated entry symbol and `start_from` the
statement that named it. `"main": false` *(2026.11.20.1+)* says that the image
has no program start: its host enters it through the names it exports, and
`launch` is absent. Each key is present only when stated.

A run ended by SIGINT, SIGTERM or SIGHUP leaves `cancelled` in both files
([exit codes](specs/exit-codes.md) §3.7). A record still `running` whose
`pid` no longer exists belongs to a run that was killed.

**Two commands of one configuration** *(2026.12.4.1+)*. Commands that select
different members of a workspace build one configuration at once
([07 §5.5](07-workspace.md)). Each writes `<outputDir>/result.json`, which
therefore holds the record of the command that wrote it last; its `pid` and
`command` say which, and an `ok` one command writes may replace the `running`
of another that has not ended. Each command's own record is also in its plan's
directory, `<outputDir>/plans/<16 hex digits>/result.json`, which no other
command writes; `.last-result.json` names that copy, and the `mcpp.build`
envelope is the command's own record. The fields are the same.

`.last-result.json`:

```json
{"schemaVersion":1,"kind":"mcpp.last-result","kindVersion":1,
 "data":{"result":"/…/target/.build/c0641c458b2bde43/result.json","status":"ok","finishedAt":1792964065954}}
```

**Several legs** *(2026.10.30.1+)*. A command over a target set, or over more
than one `--target`, builds a leg per target ([SPEC-015](specs/target-sets.md)).
Every leg writes its own `result.json`. The `mcpp.build` envelope's `data` is the
first leg's record, its `status` is the legs' together, and `legs` holds every
leg's record; each `artifact` and `diagnostic` event carries the `triple` of its
leg. `.last-result.json` names the first leg's record and adds `legs`, one
`{triple, result, status}` per leg. With one leg the envelope, the events and
both files are as before. `self env --target <set>` adds `legs` to `mcpp.env`,
one report per leg, the top-level fields being the first leg's.

### `mcpp.launch` — the way `mcpp run` starts the program

```
mcpp run [target] --print-launch
```

Builds the program as `mcpp run` does and prints the envelope instead of
starting it. `data` is `program`, `argv`, `cwd`, `env` and `via`, as
`launch` above. `--print-launch` takes no `--format`: on `mcpp run`, `--pkg-format`
names a distributable.

With `--message-format json` (2026.11.7.2+, feature `launch-stream`) standard
output is NDJSON: the build's events, as `mcpp build --message-format json`
streams them (`plan`, `waiting`, `progress`, `artifact`), and the `mcpp.launch`
envelope as the last line. Without `--print-launch`, `mcpp run --message-format
json` is refused (exit 2).

With nothing changed the description takes the fast path, as `mcpp run` does
(2026.11.7.2+): the full path records the launch it composes in the
configuration's directory, and the fast path prints that record, with this
request's arguments, when the launch it composes itself is the recorded one.
Any other launch -- a runner, an execution host, the files a runner carries --
is described by the full path.

`data.configuration` (2026.11.7.1+) contains the selected program's `triple`,
`profile` and resolved `platform`, using the same fields as the build record's
configuration. For a target set it describes the leg selected for this launch.
`configuration.runners` lists the available named runners, including project
declarations when `platform` is null. Older engines omit `configuration`;
consumers check for its presence.

```
mcpp test <name> --print-launch [-- <arguments>]
```

The same for one test (feature `test-launch`, 2026.10.31.2): the test `<name>` names is
built as `mcpp test` builds it and described as `mcpp test` would start it --
its runner, the environment the run adds, and the arguments after `--` -- with
`test` in `data` naming it and `protocol` stating the test protocol the program
implements, or `null` (2026.11.8.1+). A name that several tests contain is resolved to
the one named exactly; a pattern that names several is refused, as are
`--list`, `--no-run`, `--archive`, `--message-format json`, several legs and
several members. A debugger starts what the envelope describes.

## 10. Denying effects — `--deny` *(mcpp 2026.10.26.1+)*

```
mcpp --deny network,exec-build-script build
MCPP_DENY_EFFECTS=write-project mcpp build
```

`--deny` takes effects of §4 separated by commas; `MCPP_DENY_EFFECTS` takes
the same list, and a run denies the union of the two. `read-project` cannot be
denied; an unknown name is a usage error (exit 2). `--offline` denies `network`
and is kept as its spelling.

A run stops before the first effect it would perform and its caller denied,
names the effect and what it was for on standard error (`effect denied:
write-project -- the build writes …`; a download a denied `network` would make
is reported as the offline refusal it always was), ends with `note: stopped
before a denied effect (…); exit status 5`, and exits **5**. A denied
`write-global-cache` does not stop a build: it uses the project's own cache
instead. A denied effect the run does not need is no obstacle — a build whose
recorded plan is valid runs no build program, so it succeeds under `--deny
exec-build-script`. The `effects` of an envelope keep reporting what the run
did.

## 11. Concurrent runs

One configuration's build directory is written by one run at a time. A second
build of the same configuration waits for the first, reports what it waits for
and the last recorded holder on standard error (`Waiting for the build directory
<fingerprint>`, then `last recorded holder: pid 1234 (mcpp build, from vscode,
8s)`) and as a `waiting` event, and then finds little left to do. Every other
lock a run waits for is reported the same way, and a stated limit
(`--lock-wait`) ends a wait with `[lock-wait-exceeded]` (2026.12.4.1+;
[25](25-home-indices-and-store.md)). Builds of different configurations, queries (`emit build-database`,
`cache list`, reading the records) and the programs `mcpp run` and `mcpp test`
start never wait. A linked product is replaced whole, so a program started
while a build links never runs a partial file. `mcpp.lock` is written
optimistically: a lock another run wrote while this one resolved is not
overwritten, and the run stops with `[lockfile-concurrent]`. The contract is
[docs/specs/concurrency.md](specs/concurrency.md).

## 12. The caller's name, colour, and the home of one run *(mcpp 2026.10.26.1+)*

- `MCPP_CLIENT=<name>` names the caller (an IDE's backend, an agent's host) in
  the build directory's lock holder and in the result record. It changes
  nothing else.
- Colour: `MCPP_NO_COLOR=1` or a non-empty `NO_COLOR` turns colour off; else a
  non-empty `CLICOLOR_FORCE` other than `0`, or a non-empty `FORCE_COLOR` other
  than `0` and `false`, turns it on for a pipe; else a terminal has colour and a pipe has none.
- `mcpp --home <dir> <command>` runs one command with `<dir>` as its mcpp home,
  as `MCPP_HOME=<dir>` does ([SPEC-010](specs/home-initialization.md)).

## 13. Queries *(mcpp 2026.10.26.1+)*

### `mcpp.search` — the packages the indexes offer

```
mcpp search [keyword] --format json
```

`data` is `keyword` (`""` when none was given, which lists every package) and
`packages`: one record per package, with `id` (`namespace:name`), `identity`
(the name `mcpp add` takes: `namespace.name` for an mcpp package, `index:name`
for a provider's package, 2026.12.6.1+), `kind` (`package` or `tool`,
2026.12.6.1+), `namespace`, `name`, `index`, `description`, `licenses`, `repo`
and `versions` (newest first; an alias such as `latest` is not one). Each index
is read once; the command needs no project.

A package of an mcpp index carries `features` (2026.11.21.1+): the answer for
the newest version (the first of `versions`), read from what the home holds; the query installs
nothing. An entry the provider serves as its own payload, not an mcpp package,
carries none.

```json
"features": {
  "version": "0.0.5",
  "state": "declared",
  "from": "payload",
  "list": [ { "name": "gui", "default": true, "implies": ["render"],
              "enables": ["imgui/docking"], "description": "..." } ]
}
```

| `state` | meaning | `list` |
|---|---|---|
| `declared` | read from the index (a descriptor that carries its manifest inline, `from: index`) or from the manifest of the installed payload (`from: payload`) | the features, sorted by name; `[]` when the package declares none |
| `not-installed` | the manifest is inside a payload the home does not hold | `null` |
| `unreadable` | the payload is installed and its manifest cannot be read; `error` says why | `null` |

`[]` states that the package declares no feature; `null` states that the answer
is not known here. Each feature has `name`, `default` (in the default set, its
`implies` closure included), `implies` (features of the package), `enables`
(`<dependency>/<feature>`) and, when written, `description`.

### `mcpp.info` — one package of the indexes (2026.12.4.1+)

```
mcpp info <namespace>.<name>[@<version>] --format json
```

`data` is `id` (`namespace.name`), `namespace`, `name`, `description`,
`index`, `versions` (newest first), `version` (the one asked for, else the
newest), `systems` (the descriptor platforms that publish `version`),
`licenses`, `repo`, `mcppPackage` (whether mcpp reads a manifest of it),
`features` (as in `mcpp.search`, for `version`; `null` for a package that is
not an mcpp package), `stated` (`table` and `version` when the project's
manifest names the package, else `null`), `locked` (the version `mcpp.lock`
holds, else `null`) and `add` (the `mcpp add` line for `version`). Nothing is
installed.

2026.12.6.1 adds `identity` and `kind` (as in `mcpp.search`), accepts a
provider's package (`xim:fx`: `kind: "tool"`, `features`, `manifest` and
`agentSkillDoc` are `null`), and adds what the home holds of `version`:
`manifest` (`state`: `read`, `not-fetched` or `unreadable`; `from`: `index` or
`payload`; `version`, the version read when the home holds only another),
`modules` (`name`, and `feature` for a module a feature adds), `dependencies`
(`name`, `requirement`: the version, `path` or `git`), `buildDependencies` (`name`,
`reexport`), `templates`, and `agentSkillDoc` (`state`, `path`, `lines`,
`stated`, `description`). Inside a project, `version` is the one `mcpp.lock`
holds. `--fetch` downloads the one payload first.

### `mcpp.index` — the registries and the project's indexes

```
mcpp index list --format json
```

`data` is `registries` (`name`, `url`, `default`) and `indices` (the
project's `[indices]` entries, when run in a project). The packages are
`mcpp search`'s answer.

### `mcpp.pack.formats` — the formats `mcpp pack --pkg-format` accepts

```
mcpp pack --list-formats
```

`data.formats` lists the engine's own formats (`tar`, `zip`, `dir`, `single-file`; `builtin: true`)
and each format a package of the resolved graph provides (`builtin: false`,
with `providers`). The graph is planned in a directory of the mcpp home, so
nothing is written into the project. With `--target <triple>` (2026.10.29.1+;
the last one when repeated) the graph is that target's, and the formats of its
platform are listed: `mcpp pack --target x86_64-openkal --list-formats` names
`okb`, provided by `mcpplibs.openkal-platform`.

### `mcpp.usage` — a usage error *(mcpp 2026.12.4.1+)*

```
mcpp <command line the parser refuses> --format json | --message-format json
```

`data.command` is the command the words reached (`mcpp build`, `mcpp cache`),
whose `--help` lists what it takes. `diagnostics` holds one `error`: its `code`
is `MCPP_USAGE_UNKNOWN_COMMAND`, `MCPP_USAGE_UNKNOWN_OPTION`,
`MCPP_USAGE_MISSING_VALUE`, `MCPP_USAGE_INVALID_VALUE`,
`MCPP_USAGE_MISSING_ARGUMENT` or `MCPP_USAGE_INVALID_ARGUMENT`, and its
`suggestions` the declared names closest to an unknown one. `effects` is empty:
nothing ran. `mcpp explain <code>` describes each code.

## Current limitations

- **The exit-code table is scoped to the commands it names.** A code another
  command returns is not in it, and adding one would document something those
  commands cannot promise.
- A diagnostic without a location omits `path` and `range` rather than sending
  zeros: `line: 0` would point at a position that does not exist.
- Absence of JSON on stdout means "not supported", whatever the reason — an
  older engine, an unknown option, or a command that has no machine format. A
  client cannot distinguish the three from the stream alone.
