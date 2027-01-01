# 05 — Dependencies and Resolution

**Reader:** an author whose build now contains more than their own code.

**The question this chapter answers:** where does a dependency come from, what
does a version constraint mean, and what happens when two of them disagree.

**Not here:** what makes two packages the same package — that is
[SPEC-001](specs/package-identity.md), which this chapter applies rather than
restates — and how to publish one, which is
[11 — Publishing a Library](11-publishing-a-library.md).

Before: [04 — The mcpp.toml Manifest](04-mcpp-toml.md) is where these tables
live among the others. After: [06 — Features and Capabilities](06-features-and-capabilities.md)
is how a dependency becomes optional.

## `[dependencies]` — Runtime Dependencies

**The recommended form is a dotted selector with an exact version.** The dotted
form names one identity — everything before the final dot is the namespace, the
final segment is the package name — so what resolves does not depend on which
namespaces happen to be configured.

```toml
[dependencies]
compat.gtest               = "1.15.2"
imgui.core                 = "0.0.1"
imgui.backend.glfw_opengl3 = "0.0.1"
mcpplibs.capi.lua          = "0.0.3"
```

A bare name is accepted and resolves through the default namespace
(`mcpplibs`), which is convenient in a project that uses only that namespace and
ambiguous in one that does not:

```toml
[dependencies]
cmdline = "0.0.2"        # resolves to mcpplibs.cmdline
```

<details>
<summary>Equivalent spelling: the namespace sub-table</summary>

Groups entries under one namespace. It resolves to exactly the same identities
as the dotted form and is worth using when many dependencies share a namespace.

```toml
[dependencies.mcpplibs]
cmdline   = "0.0.2"
tinyhttps = "0.2.2"
llmapi    = "0.2.5"

[dependencies.compat]
glfw = "3.4"                    # Explicit namespace; no fallback search
```

</details>

A quoted key with dots, `"mcpplibs.cmdline" = "0.0.2"`, is one TOML key whose
name contains dots. mcpp reads it as the selector those dots spell, warns that
the spelling is deprecated (since 2026.11.8.1, removed from 2028.1; docs/51)
and names the unquoted key that replaces it: `mcpplibs.cmdline = "0.0.2"`.
A package and a package of its namespace in one table, `mcpplibs.mwrap` and
`mcpplibs.mwrap.opencv`, cannot both be written unquoted -- one name would be a
value and a table -- so the quoted shorter key is their spelling and is not
deprecated. One prefix serves any number of longer keys *(2026.12.6.1+)*:

```toml
[dependencies]
"mcpplibs.mwrap"      = { version = "0.1.0", features = ["zlib"] }
mcpplibs.mwrap.opencv = "4.12.0"
mcpplibs.mwrap.zlib   = "1.3.2"
```

Written unquoted, the manifest is refused once, at the shorter key, with the
line that fixes it:

```
error: mcpp.toml:7: `mcpplibs.mwrap` is a value here, and a table for `mcpplibs.mwrap.opencv` (line 8) and 1 more key
  help: quote the shorter key: "mcpplibs.mwrap" = { version = "0.1.0", features = ["zlib"] }
```

A key written twice, and a dotted key or a header into an inline table
(`a = { version = "1.0" }`, then `a.features = [...]`), are refused alike: TOML
defines each once *(2026.12.6.1+; before, the later definition replaced the
earlier one or was merged into the table)*. The longer key quoted, the form
mcpp wrote before, is still read.

```toml
# Path dependency (local development)
[dependencies]
mylib = { path = "../mylib" }
```

```toml
# Git dependency — at most one of tag / branch / rev; none follows the default branch
[dependencies]
mylib = { git = "https://github.com/user/mylib.git", tag = "v1.0.0" }
applib = { git = "https://github.com/user/applib.git", branch = "develop" }
tiplib = { git = "https://github.com/user/tiplib.git" }   # the remote's default branch
```

```toml
# Long-form dep spec: features and backend knobs
[dependencies]
imgui = { version = "0.0.3", features = ["docking"] }   # Request a feature of this dependency
widget = { version = "1.0", backend = "glfw_opengl3" }  # Sugar for: features=["backend-glfw_opengl3"]
```

`backend = "<impl>"` is **general-purpose convention sugar**: it desugars 1:1 into
requesting the dependency's `backend-<impl>` feature (a library that supports this
knob should declare a `backend-*` family in its own `[features]`). If the target
package declares `[features]` but does not include the requested feature (including
the result of backend desugaring), a warning is issued by default, and an error
under `mcpp build --strict`.

An unchanged `mcpp.lock` retains its contents and modification time when a build
records the same resolution (2026.10.21.1+). LF and CRLF line endings are accepted
without rewriting an otherwise identical file. This does not skip dependency
resolution or change which dependencies the lock pins.

A git dependency that names none of `tag`, `branch` and `rev` follows the remote's
default branch, whose name the remote announces (`main`, `master`, `trunk`, ...;
2026.11.9.1+); it is a `branch` from then on, locked by commit. The same string
forms reach a platform or a tool on the command line:
`--platform git+https://example.org/acme/acme-platform.git#tag=v1`.

**Git dependencies and `mcpp.lock`**: a `tag` or `rev` already names a fixed point
in history, but a `branch` moves. The first build resolves the branch to a commit
and records it in `mcpp.lock`, and every later build rebuilds **that** commit — the
lock is authoritative, not a cache hint, so deleting `~/.mcpp/git` or moving to
another machine cannot silently move the build to a newer tip. This holds for a
branch the project reaches through another package as for its own (2026.10.26.2+):
such a branch is recorded under the package's qualified name. A branch is one
commit for every package of its repository in a build *(2026.12.20.1+)*: the lock's
commit of any of them, else the commit the first one read from the remote, so a
lock written by a selection (`-p`) that held one package of a repository keeps the
others on its commit. A newer tip must be requested explicitly:

```bash
mcpp update mylib     # drop the recorded commit of mylib's branch; the next build re-resolves it
mcpp update           # same, for every dependency
```

Because the recorded commit is enough to decide what to build, a rebuild with the
clone already in `~/.mcpp/git` makes no network request at all and works under
`--offline`. Only two things need the network: resolving a branch that has no
commit in the lock, and cloning a commit that is not cached yet. A `git =` value
that names a local directory (or a `file://` URL) needs neither, so it is never
refused offline.

**SemVer constraints**:

```toml
[dependencies]
foo = "^1.2.3"      # >= 1.2.3, < 2.0.0 (caret, default)
bar = "~1.2.3"      # >= 1.2.3, < 1.3.0 (tilde)
cat = "^0"          # >= 0.0.0, < 1.0.0 (a segment not written is a wildcard)
dog = "~1"          # >= 1.0.0, < 2.0.0
baz = "=1.2.3"      # Exact match
qux = ">=1.0, <2.0" # Range combination
```

A bare requirement is a caret: `foo = "1.2.3"` is `^1.2.3`, except that a bare
version equal to a published key addresses that key exactly. A bare partial
spelling follows the caret's wildcard rule as well: `"0"` is `>= 0.0.0, < 1.0.0`
and `"0.0"` is `>= 0.0.0, < 0.1.0` (before 2026.10.31.1 both matched 0.0.0
alone). The dependency conflict check and the address check of `--locked` read
requirements the same way.

A range matches a pre-release key (`1.0.0-rc.1`) only when it names a
pre-release of the same version, so `*` or `^0.0` reaches none of the keys of a
package that publishes only pre-releases (`compat.glad` publishes
`0.0.0-651a425`). The error states that cause for the highest pre-release whose
release the range admits, and its `help:` line is the exact pin to write.

### `visibility` — whether a dependency's usage crosses this package's own boundary

```toml
[dependencies]
sdk = { version = "1.0", visibility = "private" }
```

Every dependency edge carries a `visibility`, defaulting to `public`. It
decides whether the dependency's include directories, defines and flags —
what the dependency asks of a consumer, `provides`/`requires` aside — reach
only this package's own translation units, or reach this package's
*consumers* as well.

| Value | This package's own units | This package's consumers |
|---|---|---|
| `public` (default) | yes | yes |
| `private` | yes | **no** |
| `interface` | no | yes |

`private` is the ordinary case for an implementation detail: a vendored
library, a platform SDK a package needs to implement a facility but does not
expose in its own interface. `interface` is the rarer, opposite case — a
header-only dependency this package's own headers `#include` but whose
objects it never compiles against. `public` is what most dependencies want:
a type from the dependency appears in this package's own public headers, so
a consumer needs the same include path to use them.

Getting this wrong in one direction is silent (an unused `public` broadcasts
headers nobody asked for) and in the other is a build failure at the first
consumer that needed what `private` withheld — which is the safer failure
mode, and why `[feature-deps.<feature>]` (§06, "A platform SDK dependency
stays private") states `private` explicitly rather than relying on a default
that happens to work until a consumer is added.

### Assignable macros on a dependency edge *(mcpp 2026.12.9.1+)*

An edge sets a macro the dependency declares with `defines = { NAME = value }`.
One build gives the library one value. A decision is a value on the root, on a
selected member, or in `[workspace.dependencies]`; any other edge is a request.
Two decisions, or two requests and no decision, are refused. The declaration,
the rendered word, and `mcpp why defines` are in
[chapter 4](04-mcpp-toml.md#assignable-macros-mcpp-20261291).
`[workspace.dependencies]` carries `defines` onto the member, and a different
value on the member's edge is `define-decision`. A `defines` table on a
`[build-dependencies]` edge takes no part: the library a build program imports
is compiled with its declared defaults, and mcpp warns that the table has no
effect.

### When two declarations of one dependency disagree

Two edges in the dependency graph can name the same identity — the same
`(namespace, name)` pair — from two different places: the root manifest and a
dependency's own `[dependencies]`, or two unrelated dependencies. A declaration
has a **kind** (`version`, `git`, or `path`) and a **reference** within that
kind (a SemVer constraint, a `git` URL plus `rev`/`tag`/`branch`, or a
filesystem path). mcpp resolves the identity once; every requester's edge is
recorded, and what one requester's declaration decides is what every other
requester of the same identity gets.

| first declaration | second declaration | outcome |
|---|---|---|
| any | same kind, same reference | Unchanged: the second declaration becomes an edge to the identity already resolved. Nothing is reported. |
| `version` | `version`, a different constraint | The two constraints are AND-combined by SemVer, as above; an unsatisfiable pair is refused, naming both constraints and both requesters. A bare version that is a published key stays exact however many requests it meets; where exact versions among three or more requests exclude each other, the newest is used, and a warning names every request (2026.12.31.1+). |
| `git` | `git`, a different `rev`/`tag`/`branch` | The root's declaration wins when the root is one of the two requesters; otherwise the declaration resolved first wins. A `dependency/source-override` warning names both requesters and both references, states which one is used and why, and how to take the other. This is never silent. |
| `path` | `path`, a different directory | The same rule and the same warning as the row above, compared by the absolute directory with its links followed rather than by git reference ([SPEC-020](specs/paths.md) §4). |
| a root `path` or `git` declaration | a dependency's `git` or `version` declaration (a kind clash) | The root's declaration wins, with the same warning. When the losing declaration is a `version` requirement, it is checked against the `[package] version` of the root's resolved checkout; a violated requirement is refused, naming the pin, the requester and the requirement. The index is not asked to select or pin a request the root has answered, so the root's checkout serves a version no index carries yet (2026.10.26.2+). |
| a dependency's `path`/`git` declaration | another dependency's declaration of a different kind (a kind clash, and neither party is the root) | Refused: "requested as both a … dep … and a … dep …. Pick one." The message adds one sentence: declare the identity in the root to settle it. |

The root's privilege here is bounded the same way `linkage` is bounded to the
root manifest's own edges (see `[dependencies]` above): a whole-graph choice of
*which checkout* an identity resolves to is a decision only the artifact's own
manifest may make silently on a dependency's behalf. A dependency that
disagrees with another dependency, with neither being the root, is never
settled by guessing which one was declared first — that is exactly the
"accident of queue order" this section replaces.

**In a workspace (mcpp 2026.9.30.2+).** The root is the package a command
builds: a rooted workspace's own package, and each member the command selects
(every member under `--workspace`, `X` under `-p X`). Each holds the root's
position for its own declarations, as it did when every member was planned as
its own root, so a member's `path` override of a dependency that another
package requests by `version` wins, with the warning above. Two selected
members that declare one identity by two kinds, or by two references of one
kind, are refused, naming both: one configuration builds one checkout of a
package. `linkage` is the project's rather than the selection's: it is honoured
on the edges of every member the build holds, selected or reached through
another member, and two members that ask for two forms of one package are
refused, naming both (2026.12.22.1+; before, only the selected members' edges
were read).

**A later edge that asks more features (mcpp 2026.11.7.1+).** A package is
built with the union of the features its edges ask. When an edge reaches a
package already resolved and activates a feature the earlier edges did not,
that feature's `[feature-deps]` and forwards are walked as well, so the
dependencies it needs, and the features it asks of them, reach the graph.
Before, the feature's sources were compiled and its dependencies were not
(mcpp#897; for example `v` selected beside `s`, which asks `v` for `x`).

**Under a platform's version group (mcpp 2026.11.7.1+).** When the target's
platform states `[platform.versions]`, a request of a package the group lists,
by version, resolves to the group's version if its constraint admits it, and is
refused naming the request and the group if it does not (docs/35, "The version
group"). A family whose packages name one another by compatible ranges is
therefore resolved by its group, one version of each package per build.

### The root overrides a dependency for the whole graph: `override` (mcpp 2026.11.10.1+)

A declaration of the root written `override = true` answers every request for
its package in the graph its table governs, whatever version, path or
repository the request names:

```toml
[dependencies]
mcpplibs.os = { version = "0.4.4", override = true }
```

- **Where it holds.** On the root's tables, on `[workspace.dependencies]`,
  which governs every plan of the workspace's members (declaring a package
  there does not make a member depend on it), and on the tables of each member
  a build selects, the root of its build *(2026.12.6.2+; before, a member's
  override answered its own request only)*. Two declarations that override one
  package with different versions or sources are refused, naming both. `[dependencies]` governs the
  build's graph and the tests'; `[dev-dependencies]` the tests' only;
  `[build-dependencies]` the build programs' only. A library that writes it is
  told that it is ignored: the decision is the project's.
- **What it states.** Each request the override replaces and does not already
  admit is named once, `Overrode <package> <request> (requested by <who>) ->
  <override> (<table>)`. `mcpp.lock` marks the package `override = true`, and
  `--locked` reads the marker as part of the recorded resolution.
- **The platform's version group.** An override of a package the group lists
  is taken, with a warning that names the group's version: the platform states
  the defaults, and the project may choose another. Every request of the
  package, a dependency's too, takes it, and so does the check after the walk
  *(2026.12.6.2+; before, a dependency's request or that check refused the
  version the warning had announced)*.
- **When it is needed.** Two version requests that no SemVer merge reconciles
  are refused naming both, and the refusal ends with the line that overrides
  the package. Two requests of one build program's resolution are refused the
  same way, naming the program, and are never renamed apart: a build dependency
  is a module of a build program, and a program loads one version of it
  (2026.11.16.1; per program since 2026.11.19.1, below). A library that pins one release of a package every consumer
  shares (one that provides a target-side layer or a kernel ABI) is noted to
  the projects that use it, and `mcpp publish` refuses the pin in a library:
  a range leaves the choice to the project.

### A dependency taken prebuilt: `try-prebuilt` *(2026.12.26.1+)*

```toml
[dependencies]
grpc.grpc = { version = "1.83.0", try-prebuilt = true }
foolib    = { version = "2.1.0", try-prebuilt = true }
```

mcpp resolves the project as it does without the key, so the lock file, the features and the versions are
the same. Then, for each package the key covers whose index entry names a library package
(`mcpp_prebuilt`), it fetches that package, checks it against what was resolved, and links it instead of
compiling the sources. The key on a dependency covers the packages it needs; a value written on one of them
(`try-prebuilt = false`) is that package's own. A `path` or `git` dependency has no index entry to name a
library package: its line says so, and the index packages it needs are still tried. One whose manifest states
`[distribution]` is a library package already and has no line.

The build says what it did, one line per package it tried:

```
    Prebuilt grpc 1.83.0  native, libstdc++; with 6 it needs
      Source foolib 2.1.0  the prebuilt has no feature 'xds'
```

A package is built from source when its library package does not serve this build: it was made from
another archive, lacks a feature, was made with another version of a C++ dependency, or this build patches
it or writes another macro on it; when this build takes a program of it (`tools = ["protoc"]`), which only
its source gives; when its libraries need more than this toolchain has (a newer libstdc++,
glibc or CRT) or have no leg for the target; and offline when it is not in the store. The same facts are in
`mcpp why` and `mcpp why features --format json`. An mcpp before 2026.12.26.1 warns about the key and builds from source.

### The identity of a `path` or `git` dependency (mcpp 2026.9.14.2+)

A `path` or `git` dependency is the package its manifest declares, whatever key
reaches it. The source fixes the package, so a bare key states only the short
name: it does not mean `mcpplibs`, and the declared namespace is adopted. A bare
key over a manifest that declares another namespace takes the package by its
name, a reading deprecated *(2026.12.20.1+)*: it is warned where the manifest can be
edited, with the key to write instead (docs/51, `path-dependency-by-name`).

```toml
# comp/mcpp.toml; fw/mcpp.toml declares namespace = "huxdemo"
[dependencies]
fw         = { path = "../fw" }    # huxdemo.fw is used; deprecated
huxdemo.fw = { path = "../fw" }    # the key is the identity
```

Where the graph holds a second package of the same name, the reading is
ambiguous and refused *(2026.12.20.1+)*: `i18n = { path = "modules/i18n" }` over a
manifest declaring `xlings.i18n`, beside `luban.i18n`, ends with
`[dependency-key-identity]`, both identities and the key to write. The same holds
for a key that writes another namespace than its manifest declares.

A key that writes a namespace (a `[dependencies.<ns>]` table or a dotted key)
states an identity, and a manifest that declares another one contradicts it.
The declared identity is still used, and mcpp warns once for each consumer
manifest and declared namespace, after resolution. The warning names the
manifest by its path relative to the project root and lists the keys:

```toml
# mcpp.toml; libs/fw and libs/comp declare namespace = "huxdemo"
[dependencies]
acme.comp = { path = "libs/comp" }
acme.fw   = { path = "libs/fw" }
```

```
warning: mcpp.toml names 2 dependencies in namespace acme, and the manifests they reach declare huxdemo; the declared identity is used: acme.comp, acme.fw
  help: write them in namespace huxdemo, for example `huxdemo.comp = { path = "libs/comp" }`
```

Two edges written `fw` and `huxdemo.fw` over one directory are therefore one
package, compiled once, and `mcpp why deps` lists both keys under it. A
manifest that declares no namespace takes the key's, so two keys with
different namespaces over one such directory are two identities over one
source: the build is refused before scanning, naming both, and the fix is a
`namespace` in that manifest or one key in both places. A `version` dependency
is unaffected; its identity is the key.

### One source in every copy *(2026.12.20.1+)*

A package reached by path is one source wherever it is read from: a directory
of the project's tree, a commit of a git repository with the path inside its
checkout, or an index archive (by the sha256 its entry states) with the path
inside its payload. Several index entries of one repository name one archive,
and each is unpacked apart; a path edge between two members of that archive names
one package in every copy, without a source-override warning. A request by
version and a path edge inside the archive name one package when the entry of
that version is the same archive.

### A package of a git repository (mcpp 2026.9.16.1+)

A `git` dependency names a repository, and its key names which package of the
repository is meant. The root manifest's package is one; each entry of that
manifest's `[workspace] members` is another. A key whose identity is not the
root package's selects the member whose manifest declares it, at the same
commit:

```toml
# repo/mcpp.toml declares spike.fw and [workspace] members = ["tool"];
# repo/tool/mcpp.toml declares spike.fw-installer
[dependencies]
spike.fw           = { git = "https://example.org/fw.git", rev = "cc3c74c5" }
spike.fw-installer = { git = "https://example.org/fw.git", rev = "cc3c74c5", tools = ["fw-installer"] }
```

- The member inherits the repository's `[workspace.package]`, as it does when
  the repository is built from its own checkout.
- A member's `path` edge that stays inside the clone, such as
  `spike.fw = { path = ".." }`, names the same git source at the same commit,
  so it is the package the root's key resolved rather than a second,
  path-sourced declaration of it.
- A key that names neither the root package nor a member keeps the rule of the
  section above: the root manifest's identity is used, with the warning.

A key selects by identity, and no `subdir` key exists: an older client would
ignore such a key and build the root package without a word.

### How a git repository is read *(2026.12.24.1+)*

mcpp reads git repositories itself: the references a remote announces, and the
clone of a `git` dependency or of a project's index, through the proxy and
against the trusted roots of its other downloads. The machine needs no `git`.
Of the user's git configuration, `url.<base>.insteadOf`, `http.proxy` and
`http.sslCAInfo` apply; mcpp never writes that file. A git program is asked for
what this does not serve:

| Repository | Program |
|---|---|
| an address of ssh (`git@host:path`, `ssh://…`) | the machine's, else the provider's (`xim:git`), installed when first needed |
| one that asks for a login, or whose certificate `git` was told to accept | the machine's, whose credential helpers and settings apply |
| one that keeps files in Git LFS | the machine's, where it has git-lfs; without it the checkout holds the pointers to them, and a warning says so |

`MCPP_GIT=<program>` names a git program that reads every repository in its
place. A clone is made beside its place and moved into it, so one that was
interrupted is never taken for a whole one.

### Namespace resolution rules

Every package has a two-part identity: a **namespace** and a **name**. Every
selector normalizes to exactly one identity:

- `cmdline` → `(mcpplibs, cmdline)`; omitting the namespace means the
  `mcpplibs` default, and nothing else.
- `compat.gtest` → `(compat, gtest)`.
- `mcpplibs.capi.lua` → `(mcpplibs.capi, lua)`.

There is no ordered fallback or fuzzy, index-wide search by short name:

```toml
# Correct — dotted selector
[dependencies]
chriskohlhoff.asio = "1.38.1"

# Correct — namespace sub-table (an equivalent spelling)
[dependencies.chriskohlhoff]
asio = "1.38.1"

# Wrong — a bare name never reaches the `chriskohlhoff` namespace
[dependencies]
asio = "1.38.1"
```

The third form fails with an error that names the exact `(mcpplibs, asio)`
identity that was tried and, when the short name exists elsewhere, gives a
copyable explicit selector.

**What `mcpp add` writes (2026.12.4.1+).** The package's full identity as a
dotted key, `<ns>.<name>`, in `[dependencies]`, placed in name order among the
keys there; a package of the default namespace is written so as well
(`mcpplibs.cmdline = "0.2.0"`), and a bare key of the same package is replaced
by it. A table the manifest writes as a `[dependencies.<ns>]` header keeps that
form: the entry is the short key there, in name order. Of a package and a package
of its namespace, the shorter key is written quoted and an existing one is
quoted when a longer key joins it *(2026.12.6.1+; 2026.12.4.1 quoted the key it
added)*. Without `@<version>`, the newest version the index publishes for this
system is written, exactly *(2026.12.6.1+; before, a version was required)*;
`<name>@`, an `@` with no version after it, is a usage error.
`mcpp add xim:<name>` writes a tool or a runtime into `[xlings.workspace]`
([docs/23](23-the-project-environment.md)). Before 2026.12.4.1 a package of the default namespace was a bare
key and an entry went first in its table. `--dev`
writes `[dev-dependencies]` and `--build` writes `[build-dependencies]`;
`mcpp remove` takes the same flags and removes from `[dependencies]` without
them. A header that reopens a table dotted keys already defined — `compat.libpng`
under `[dependencies]`, then `[dependencies.compat]` — is a table defined twice,
which TOML 1.0 and every strict reader (toml++, Python's `tomllib`) refuse.
mcpp reads it as the union of the two and reports the deprecation
`reopened-dotted-table` ([docs/51](51-supported-versions.md)); the next `mcpp add`
to that table writes the header's entries as dotted keys.

#### Migration window for bare names (`2026.8.10.1` → removed in `2026.9`)

Every published `compat.*` package and every manifest written before exact
identity spells its dependency bare — `gtest = "1.15.2"`. Failing those
outright on upgrade would break builds against data that is already published
and cannot be edited retroactively, so for one release a bare name that misses
`mcpplibs` still reaches `compat.<name>`, and a descriptor that declares no
namespace at all still answers to its bare name.

It is not quiet about it:

```
warning: dependency 'gtest' resolved to 'compat.gtest' through the deprecated
bare-name search; namespace omission means `mcpplibs` only. Write the exact
package:
    [dependencies.compat]
    gtest = "1.15.2"
  (or run `mcpp add compat.gtest@1.15.2`). This fallback is removed in 2026.9.
```

What reaches `mcpp.lock`, the install layer and the cache is the canonical
identity, so the ambiguous spelling lives in exactly one place — the manifest —
until it is rewritten. `mcpp add gtest@1.15.2` performs that rewrite.

The window does **not** apply to a selector that states a namespace
(`mcpplibs.gtest` misses and stays missed), and a bare name still never reaches
a third-party namespace.

**Why one identity?** Dependency resolution has to be reproducible. Candidate
search would let two namespaces with the same short name be settled by index
state, and adding an index could silently retarget an existing dependency.

**For xpkg authors:** in an index descriptor, identity is the pair
`(package.namespace, package.name)`. The namespace is the dotted path; **`name` is
a single atomic segment**:

```lua
package = {
    namespace = "chriskohlhoff",
    name      = "asio",                 -- one segment; NOT "chriskohlhoff.asio"
}

package = {
    namespace = "mcpplibs.capi",        -- depth belongs here
    name      = "lua",
}
```

The filename is only a hint — a descriptor is found by its declared identity, so
`pkgs/c/chriskohlhoff.asio.lua` and `pkgs/z/anything.lua` resolve identically.
`<name>.lua` or `<namespace>.<name>.lua` are recommended (they hit mcpp's fast
path) but not required.

The older fully-qualified spelling (`name = "chriskohlhoff.asio"`) is still
accepted, so already-published descriptors keep working. `mcpp xpkg parse`
enforces the descriptor rule; run it in index CI. Descriptor identity
requires mcpp >= 0.0.106; exact selectors require mcpp >= 2026.8.10.1; both use
xlings >= 0.4.69. Full normative text is in `docs/specs/package-identity.md`.

`mcpp new --template` deliberately reuses this identity model instead of
creating another package grammar: `[ns.]name[@version][:tname]`. A bare name
there also means only `mcpplibs`; version and template may be omitted
independently. Omitted `tname` selects the sole explicit default, or the only
template when no `default = true` is present. Multiple unmarked templates are
an error, never a directory-order choice. See the normative template rows in
`docs/specs/package-identity.md` §4.4.

### When mcpp refreshes the package index

`mcpp build` / `run` / `test` refresh the package index **only when a dependency
cannot be resolved from the local copy** — never merely because time has passed.
Concretely, a refresh happens when there is no local index at all, when a
dependency's descriptor is missing from it, when a SemVer constraint matches
none of the versions it knows, or when the install of an exact version is
refused because the index does not carry it (a version published after the
last sync). The question is then asked once more, and the build stops only if
the refreshed index does not answer it either. This holds for every dependency
of the graph, the ones of path dependencies and build programs included, and
for a package of any namespace *(2026.12.24.1+, mcpp#1127; before, a missing
package of a namespace other than `mcpplibs` and `compat` stopped the build
without a refresh)*. A build whose dependencies all resolve locally makes no
network request, however old the local index is.

The consequence worth knowing: a constraint like `^1.2` resolves against the
**the versions the local index knows**. A `1.3.0` published upstream after the last refresh
is invisible until it is fetched:

```bash
mcpp index update     # sync the index
mcpp update           # sync, then re-resolve dependencies
mcpp index status     # local state: state, age and revision
```

Controls, in order of precedence:

| Control | Effect |
|---|---|
| `--offline` (any command) | Never touch the network — no index refresh, no downloads, no toolchain auto-install, no `git ls-remote`/`clone`. Anything already installed still builds, including git deps whose commit is in `mcpp.lock` and whose clone is cached; a payload the home lacks comes from an archive directory, if one is named (see below) |
| `MCPP_OFFLINE=1` | Same, for a whole shell session or CI job |
| `[build] offline = true` (2026.11.21.1+) | Same, stated by the project (`mcpp.toml`) or by the machine (`config.toml`); the command line and the variable take precedence, then the project, then the machine. `MCPP_OFFLINE=0` turns a stated `offline` off for one run |
| `[index] auto_refresh = false` in `~/.mcpp/config.toml` | Never refresh an index implicitly: not on a dependency miss, not on a target row the index's platform column does not list (2026.11.19.1+), not before installing a package the local index lacks, and not for the first sync of a project's custom index (that build stops and names `mcpp index update`). Downloads still work. The default file states `auto_refresh = true` under `[index]`: change that line; a second `[index]` table defines the key twice and is read with a warning (2026.12.6.1+) |

`MCPP_NO_AUTO_INSTALL=1` remains accepted as the older, narrower spelling of
`--offline` (it gates only toolchain auto-install).

A refresh is bounded. `[index] refresh_timeout` (seconds, default 120) is the
longest one refresh may take; a refresh that exceeds it is stopped, a warning
names the setting, and the build continues with the local index, as it does
after any failed refresh. An install through xlings is stopped when xlings
writes nothing, not even its heartbeat, for 300 seconds. Terminating mcpp
terminates the xlings process it started.

Processes that share a home refresh the index once. A process that finds another
refreshing it reads the local index at once, unless an index the home reads (the
provider's own, `xim`, or one the home declares) has no packages yet; it then
waits for that refresh and reads what it fetched, instead of reporting no local
package index *(2026.11.13.1+; the provider's own index and a directory not yet
filled, 2026.11.22.1+, mcpp#927)*.

Run any command with `-v` to see the decision for each dependency and why.

### Offline builds and mcpp fetch (2026.11.21.1+)

`mcpp fetch` is the step of a build that obtains what the build needs, as a
command of its own. It resolves and plans each configuration as `mcpp build`
does and, where the project has tests, as `mcpp test` does — the dependencies,
the toolchain and the payloads it declares, the target's base, the build
programs' dependencies, the tests' dependencies — so that everything is in the
home, and it compiles nothing of the project. The two graphs may take different
versions of a package they share, since a dev-dependency constrains one of them;
both are obtained (2027.1.2.1+). It takes the selection options of `mcpp build` (`--target`, repeatable;
`--toolchain`, `--sysroot`, `--platform`, `-p`, `--workspace`, `--profile`,
`--features`).

```bash
mcpp fetch                       # online: put what the build needs in the home
mcpp fetch --to ./bundle         # then write it into a directory
mcpp fetch --from ./bundle       # take such a directory into this home first
mcpp build --offline             # afterwards: no network
```

- `--to <dir>` writes every payload the run used, with the closure of each
  (xlings `download --to --with-index`), what a host tool this home already
  holds is built from, the tools a home is set up with (2027.1.2.1+), a snapshot of each index that resolved
  them, a `git bundle` of each git clone the build used, and `bundle.toml`,
  which describes the directory. The directory's layout is not an interface:
  a directory one release writes, that release and every later one read.
- `--from <dir>` places the bundle's index snapshots where the home has no index
  of its own (an index the home keeps as a git work tree is kept), installs the
  packages resolving with those snapshots, imports the clones into
  `~/.mcpp/git`, and then plans as `mcpp fetch` does. A home that did not exist
  is created and bootstrapped from the bundle. Afterwards the directory may be
  removed.
- `--from` refuses a bundle that lacks a version `mcpp.lock` records
  (`bundle-older-than-lock`), and warns when the bundle was written on another
  host or for none of the selected targets (`bundle-lacks-target`).

An offline run that needs a payload the home lacks is refused by its cause:

| The run | Refusal |
|---|---|
| names no archive directory | `offline-download-required`: nothing is asked; the remedy names how the run became offline and `mcpp fetch --to`, `--from` |
| names archive directories (`[xlings] archives`, `MCPP_ARCHIVES`; 25 — Home, Indices and Store) | the download cache and the directories are asked, the network is not; `artifact-unavailable-offline` when none holds the archive, with the provider's list of what it lacked |

What `mcpp pack` builds for other systems beside the program (the Windows
launcher of an `okb` package) is not obtained by `mcpp fetch`; such a package is
made with a network.

The commit of a git dependency comes from `mcpp.lock` offline, so a project
carried with `mcpp fetch --to` commits its lock. `mcpp self doctor` installs
nothing, whatever archive directories are named.

## `[dev-dependencies]` — Test Dependencies

```toml
[dev-dependencies]
compat.gtest = "1.15.2"
```

`mcpp build` ignores these; `mcpp test` resolves and uses them, for the test units only: the package's own sources compile under `mcpp test` as under `mcpp build` (2026.11.8.1+, [08](08-testing.md#tests-that-reach-packages-the-artifact-does-not)). `mcpp test` automatically discovers `tests/**/*.cpp` and compiles them into test binaries. The runner is framework-agnostic: each file is an independent binary judged by exit code — a bare `main`, gtest (via `[dev-dependencies]` + `gtest_main`), or any other framework all work identically, and `-- args` are forwarded to every test binary (e.g. `-- --gtest_filter=...`). Note: synthesized test target names may contain `/` (`tests/00-a/0.cpp` → `00-a/0`), unlike `[targets.*]` names — the two namespaces are intentionally separate (test targets never enter the manifest or publishing). Tests are named by their `tests/`-relative path (`tests/00-a/0.cpp` → `00-a/0`), each test compiles in isolation (a broken test fails alone; package/dep breakage is reported as a build error instead), and `mcpp test <pattern>` / `--message-format json` filter and machine-format the run.

**The package being built stands for itself in its own graph** (2026.11.9.1+).
A dependency reached through the package's `[dev-dependencies]` may name the
package being built: a library tested with a framework that itself uses the
library (`mcpplibs.os` under mtest). The
edge is the package itself, whatever version it asked for, and a version it did
not ask for is said; a second copy would provide every module of the package
twice in one program, and what is under test is the package as it is here. The
root's `[dev-dependencies]` serve its tests only, so the framework reaches the
library without a cycle of packages.

## `[build-dependencies]` — Build-Time Dependencies (mcpp 2026.8.29.1+)

```toml
[build-dependencies]
tomlplusplus = "3.4.0"                                    # a library build.mcpp imports
protobuf     = { version = "35.1", tools = ["protoc"] }   # a program the build runs
```

`mcpp add --build <package>@<version>` writes an entry here (2026.11.27.1+).
Whether a package is a build plugin is answered by its sources — its library
imports `mcpp.core` — so `mcpp add`, which has only the package's descriptor,
does not guess: without `--build` it writes `[dependencies]`, and the first
build of a plugin written there says so (`host-module-in-dependencies`, below)
with the two commands that move it, `mcpp remove <package>` and
`mcpp add --build <package>@<version>`.

A dependency is described on two axes (mcpp 2026.10.11.1+, SPEC-004 §12), and
each axis has its own place in the manifest.

- The **section** decides the configuration the dependency serves.
  `[dependencies]` and `[dev-dependencies]` serve the target: the package is
  compiled for it and linked into the project. `[build-dependencies]` serves the
  project's build program (`build.mcpp`): the package is compiled for the machine
  that runs the build and linked into that program. A configuration is inherited
  along `[dependencies]`, so the dependencies of a build dependency serve the
  build program as well.
- The **request on the edge** decides which products are wanted. A
  `[build-dependencies]` entry asks for the package's library unless it lists
  `tools` or `artifacts`; `host-module = true` asks for the library beside them,
  and `host-module = false` declines it. An entry that lists neither omits the
  key: `mcpp.plugins = { version = "0.27.0", features = ["rules-spirv"] }`. `tools = [...]` asks for programs built
  for the machine that runs the build, from either section.

| Entry | Effect |
|---|---|
| `[build-dependencies] x = "1.0"` | `build.mcpp` imports the public modules of `x`, includes its public headers and links its objects |
| `[build-dependencies] x = { tools = ["gen"] }` | the program `gen`; no library |
| `[build-dependencies] x = { tools = ["gen"], host-module = true }` | the program and the library |
| `[build-dependencies] x = { host-module = false }` | neither; the directory of `x` (`mcpp::dep_dir`) and its payloads |
| `[dependencies] x = { tools = ["gen"] }` | the library in the target, and the program |

The name `host-module` is older than its meaning: it was introduced when a build
program received the lib-root module of a dependency and nothing else, and a key
that has reached published descriptors is not renamed (SPEC-004 §5.2). A library
used by a build program is compiled as the package it is: its include
directories, defines, features, dependencies and implementation units take part,
and the build program is compiled by the same plan (30 — `build.mcpp`).

**One package in both tables.** A package written in `[dependencies]` and in
`[build-dependencies]` of one manifest has two instances, one compiled for the
target and one for the build program. Both have one version unless the two
requests admit none in common (below). Their features are activated
separately: a feature requested only by a `[build-dependencies]` edge does not
reach the target instance.

**Each build program resolves its own build dependencies *(mcpp
2026.11.19.1+)*.** A C++ program loads one version of a package; two programs do
not constrain each other. The target (the selected members, what they reach
through `[dependencies]` and what the platform adds) is one resolution, and
each build program is another: a package's `build.mcpp` (or the program its
rules synthesise) with its `[build-dependencies]` and their closure, and a
platform's plugin with the platform's.

- Within one resolution, requests merge as before, and two requests no merge
  reconciles are refused, naming the program (`in the build program of
  app@0.1.0`) and every requester.
- A build program keeps the version it holds while its requests admit it, and
  otherwise takes the newest version the target or another program holds that
  all its requests admit, and the newest the index holds only when none does.
  The target is resolved first, the layers and capability defaults its platform
  adds included, and a program before the programs of the packages it holds. A
  build without a conflict keeps the versions, and the build programs'
  identities, it had before.
- Two versions of one package coexist only between programs: the project's
  `build.mcpp` may use `mcpp.plugins` 0.22.1 while its platform's plugin uses
  0.26.1. `mcpp.lock` records the second version as an entry of its own,
  `<name>+b<digest>`, whose `programs` lists the programs that hold it.
- The root's `override = true` holds for every resolution.

Before, one table held every resolution of a build, and a project's build
program could only use the version the platform's plugin used (mcpp#972).

**Which row reads a package's conditional tables *(mcpp 2026.11.19.1+)*.** A
package's `[target.<selector>.dependencies]` are read by the row the package is
built for (SPEC-004 §4.8). A package of the target is read by the build's
target. A package reached only through `[build-dependencies]` is a module of a
build program and is read by the row of the machine that runs the build: under
`--target x86_64-macos-musl` on Linux, a library of `build.mcpp` takes its
`[target.linux.dependencies]`. A package both sides ask for is read once for
each. `mcpp.lock` records the packages of both sides.

**A reading kept for compatibility.** A `[dependencies]` entry that asks for
`host-module = true`, or for a feature that declares `rule_module`, is read as a
`[build-dependencies]` entry: the package serves the build program and not the
target, as it did before mcpp 2026.10.11.1. The reading is deprecated since
mcpp 2026.10.11.1 and removed from mcpp 2028.1 (`host-module-in-dependencies`,
51 — Supported Versions); `mcpp why compat` lists its uses.

**A package of programs contributes only its programs (mcpp 2026.9.16.1+).** A
dependency whose declared `[targets]` are all programs (`bin`, `app`, `test`)
has nothing to link. Its tools are built by the tool sub-build, which resolves
the package as its own root, and in the consumer's graph it provides its tools
and its directory and nothing else: its own dependencies are not resolved
there, its sources are not compiled there, and its `ldflags` do not reach the
consumer's link. A program may therefore depend on the package that requests
it, which is how an SDK provides a program built against itself. A package
that declares no `[targets]` table is unaffected, even when a `src/main.cpp`
infers a program for it.

A cycle among packages is refused where the graph is resolved, naming its
edges, under every cache mode; a tool whose own sub-build requests it again is
refused at that first repetition, naming the chain.

Unlike `[dev-dependencies]`, build dependencies **are** walked transitively,
one version per package in each build program: a build dependency's own
dependencies are what make it work, and they serve the build program with it.

A feature scopes build-time requests without a second declaration site. A
`[feature-deps.<name>]` entry may restate a dependency already declared
unconditionally, with the same source, and add `tools` to it, so "only when
needed" needs no separate table:

```toml
[dependencies]
spike.installer = { path = "../installer" }

[feature-deps.installer]
spike.installer = { path = "../installer", tools = ["installer"] }
```

The restatement names its source because every dependency table does: an entry
without `path`, `git`, `version` or `workspace` is read as a namespace table
and refused, and the refusal says to restate the source. `tools`, `features`,
`host-module` and `reexport` of the restatement are added to the declaration in
effect on the row. A restatement that names another source is refused, naming
both sources (mcpp 2026.9.16.1+); before that release it was ignored.

**Which compiler builds a tool (mcpp 2026.9.27.1+).** The build that requests
a tool decides its toolchain once: `--toolchain` when given; otherwise the tool
package's own declaration, read as its own build reads it (for a workspace
member, after the workspace root's `[toolchain]`, `[target.<triple>]` and
`[indices]`), its host row's `toolchain` before `[toolchain]`; otherwise the
host toolchain the requesting build compiles its build programs with. A tool
of the target's platform (a member of its version group) whose platform states
a compiler of the other command dialect is built with that one *(2026.12.27.2+)*:
the platform's tools are written for GCC and Clang, and `cl.exe`, the default
of Windows on ARM64, does not compile them. The choice is passed to the tool's sub-build and recorded in the tool store key, so
`mcpp build -p <tool>` in the workspace and the same tool built for a consumer
use the same compiler. The source digest of a tool package skips directories
that hold their own `mcpp.toml`, so editing a workspace member does not rebuild
a tool the workspace root provides. The sources and the header
directories the tool's manifest names are the tool's wherever they lie, so an
edit of one outside its directory (`../../shared/*.cpp`) rebuilds it
*(2026.12.29.1+)*.

### A feature that provides the package's tools (mcpp 2026.9.27.1+)

A package whose feature needs one of its own programs on the build machine
states it on the feature, and a consumer names only the feature:

```toml
# the tool package
[features.codegen]
tools = ["codegen"]

[targets.codegen]
kind = "bin"
main = "src/codegen.cpp"
```

```toml
# the consumer
[dependencies]
toolpkg = { path = "../toolpkg", features = ["codegen"] }
```

Enabling the feature has the effect of `tools = ["codegen"]` on the edge: the
program is built for the host and `mcpp::dep_bin("toolpkg", "codegen")` names
it. A consumer that does not enable the feature builds nothing. An entry that
names no `bin` target of the package is refused when the manifest loads, and the
message lists the package's `bin` targets.

### A dependency's program shipped with the consumer: `artifacts` (mcpp 2026.9.27.1+)

`tools` builds a program for the machine that runs the build. A program that
ships with the consumer and runs on its target (an updater, a helper process)
is requested with `artifacts`:

```toml
[dependencies]
updater = { path = "../updater", artifacts = ["updater"] }
```

- The dependency's `bin` target is built for the consumer's target and profile,
  as a link unit of the consumer's plan, into the consumer's `bin/`. Under
  `--target x86_64-linux-musl` it is a musl program.
- None of the dependency's code is linked into the consumer through this edge.
  A package also reached through an ordinary edge is linked as usual.
- The program links as its own package states: with the packages it depends on
  and those that meet its `requires`, whoever chose them, and with their link
  flags. The consumer's own `ldflags` do not reach it. A program that has to
  start without the system's loader states `linkage = "static"` on its target
  ([04](04-mcpp-toml.md)).
- An action of the consumer's build program names the program with
  `${mcpp.artifact:updater/updater}`, in its arguments and its inputs; a name
  that matches no `artifacts` entry fails planning and names the placeholder.
- `mcpp run` does not choose it, and `mcpp pack` stages it beside the
  consumer's program.

> The section has been parsed since early versions and, until 2026.8.29.1, read
> by nothing that made a decision: writing it produced a manifest that loaded,
> no diagnostic, and no effect.

### One module per name in each program (mcpp 2026.9.30.2+)

A module name identifies one module within one program. The compilers name a
module's entities and its initializer after the module, so a program cannot
link two modules of one name. A build can hold several programs (a package and
the programs it ships through `artifacts`, the members of a workspace), and
each of them may have its own module of one name.

- An import is resolved within the importing package's closure: the package
  and every package it reaches through its dependencies. The closure does not
  follow `artifacts`, `tools` or `[build-dependencies]` edges, whose programs
  are built separately.
- Two packages that one program links may not provide the same name. The build
  is refused, and the message names the package whose closure holds both.
- Every package's BMIs lie below the package's directory in the build
  directory, `gcm.cache/<package>/` (`pcm.cache` with Clang), except the root
  package's, which lie at their names, as object files do (2026.10.1.2+). A
  compile that imports a module of another package is told where its BMI is,
  and where the BMIs of the modules that one imports are, through one module
  map: a mapper file with GCC (`-fmodule-mapper=`), and an argument file of
  `-fmodule-file=` lines with Clang or `/reference` lines with MSVC
  (`@<build directory>/modmap/<package>-<hash>.modmap`). The map lists what the
  unit reaches through its imports and nothing else, so the command does not
  change with the rest of the graph. A project whose modules are all its own
  is laid out, and every command spelled, as before.
- Until 2026.10.1.2 a BMI moved below its package's directory only when two
  packages of the graph provided its name, and such a package was not served
  from the global dependency cache. Both depended on which packages a command
  selected, so a workspace member was compiled again at each switch between
  `-p` and `--workspace` (mcpp#751).
- clangd finds a module by its name in the compilation database, so for a name
  two packages provide it may show the other program's module. The build is
  not affected.

A module that several programs share is best provided by one package that the
others depend on; it is then compiled once.

### A dependency's patches, and a dependency embedded in its consumer (mcpp 2026.11+)

Two fields of a dependency edge use a package's source without copying it.

```toml
[dependencies]
"compat.zlib" = { version = "1.3.2", patches = ["patches/0001-fix.patch"] }
"compat.mimalloc" = { version = "3.6.1", embed = true, exclude = ["*/src/prim/prim.c"] }
```

**`patches`** are unified diffs (`diff -u`, `git format-patch`), named relative
to the manifest that declares them and applied in order to the package's
verified source.

- A patched library is another library, a **variant**: its identity is the
  package, its version and the patch set, named by the SHA-256 over each
  patch's SHA-256 in order (not by the files' names). Its source is a tree of
  its own, `cache/src/<package>/<version>+p<digest>` under the mcpp home, and
  its build, its BMIs and its cache entries are its own. One patch set carried
  by two packages is one variant.
- The applier is mcpp's and is exact: a hunk applies where its header says,
  every line of context and every line it removes byte for byte, or the build
  is refused naming the patch, the file, the hunk and the line. Nothing is
  searched for elsewhere and no line ending is converted. Paths in a patch
  carry one leading directory (`a/`, `b/`), which is removed. Renames, copies
  and binary changes are refused.
- A patch names files from the **package's root**: the directory of the
  package's resolved manifest inside its archive (`run/` of an archive whose
  descriptor reads `mcpp = "*/run/mcpp.toml"`), so that one patch applies to
  every version whose layout is the same. `patch_root = "<dir>"` on the edge
  names another directory, relative to the package's root and inside its
  source. A patch written from the archive's top, as before 2026.11.9, applies
  as written, and the build says so.
- `mcpp why deps` reports each dependency's root as the build reads it (its
  patches applied). A patch is the difference git writes from a copy of that
  tree:

  ```sh
  cp -R <root> /tmp/zlib && cd /tmp/zlib
  git init -q && git add -A && git commit -qm base
  # edit, then
  git diff > <project>/patches/0001-fix.patch
  ```

  and the edge lists it in `patches`. A further patch is written the same way
  from the root the patched build reports, and is listed after the first.
- Version and git dependencies may carry patches; a `path` dependency is a tree
  its consumer owns and is refused with them.
- `mcpp.lock` names the variant and each patch by its path and SHA-256;
  `mcpp emit sbom` states them as the component's pedigree. The lock is a
  document, committed and read on other machines, so it holds no absolute
  path (SPEC-020 §10): a patch a project's manifest wrote relative is named by
  its way from the directory of the lock (`../../patches/p.patch`, which may
  leave the project as the manifest's own path does), a patch a manifest of an
  index or git dependency declares by its file name, and a patch a project's
  manifest wrote as an absolute path by its way when it lies inside the lock's
  directory and by its file name otherwise. The last is a path of one machine
  in a manifest, and is told once (`machine-path-in-manifest`; 25 — Home,
  indices and store). The path is not part of the variant's identity, so
  `--locked` does not compare it, and a lock that an older mcpp wrote with an
  absolute path is rewritten once.
- One program holds one variant of a package. Two programs of one
  configuration (members of a workspace) may each use their own; a program
  that reaches two variants of one package, or a variant and the package
  without patches, is refused, naming them.
- The variant's tree is collected as the cache's entries are: by `mcpp cache
  gc` and `prune`, and after a build once unused for `[cache] unused_days`.

**`embed = true`** compiles the dependency into its consumer.

- The dependency's sources, as its description selects them and less
  `exclude` (globs relative to the dependency's root), are compiled as the
  consumer's, with the consumer's flags and, for those files, the
  dependency's include directories and compile flags.
- The dependency builds nothing of its own in that configuration: every other
  edge to it takes its interface, and the embedder supplies its definitions.
  A program that reaches it without its embedder is refused, naming both.
- Its link flags and libraries are not the program's: the embedder supplies
  the definitions, over the operating-system layer it chose, and states what
  they link against.
- `exclude` is allowed only with `embed`: a library built on its own that
  compiled fewer files would change for every consumer, which is a patch's to
  state.

A C library uses `embed` to carry an allocator or another dependency that would
otherwise need the C library itself to be built. A package that uses either
field states `mcpp = ">=2026.11"` in `[package]`, so that an older mcpp refuses
it rather than building it without its patches.

## Current limitations

- **Two things need the network, and only two:** resolving a branch that has no
  commit in the lock, and cloning a commit that is not cached yet (a clone
  `mcpp fetch --from` imported is cached). A `git =` value naming a local
  directory or a `file://` URL needs neither and is never refused offline.
- `mcpp.lock` records and verifies a resolution; it does not constrain one. See
  [51 — Supported Versions and Compatibility](51-supported-versions.md).
