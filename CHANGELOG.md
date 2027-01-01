# Changelog

> The release history of `mcpp-community/mcpp`, in the form of [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).
> Each `## [<version>]` section is that release's notes. Entries are written in English
> from 2026.9.28.3 on; earlier entries remain as written.

## [2027.1.2.1] - 2027-01-02

### Added

- A seal step of a platform may name a program of the toolchain by its role, `{tool:<role>}` (`{tool:llvm-objcopy}` for
  the utility of an LLVM toolchain), so a platform states such a step as data. A name that is no role is refused, and a
  toolchain without the program refuses the build before it links (SPEC-013 §9.3).
- An mcpp that is an image the system started answers `<arch>-openkal` as its host: the default toolchain of
  `openkal-*` hosts is data, a platform's tools are taken as published programs, and images of the machine's
  architecture are started without the platform's runner. Build programs and the tools of dependencies are built as
  images under the platform of that row, a package of sources is taken by the table mcpp reads, and no runner, C run-time
  or ELF tool of another system is installed (SPEC-013 §4.1, §4.3). Checked in the system of a page (openkal-web), which
  is not released yet.
- Where the environment takes packages from openkal first (a project's `xlings.toml`, the environment in
  `XLINGS_HOME`, or a Luban system), a build that states no target is for `<arch>-openkal`, and the `Target` line says
  why. `--target`, `[build] target`, the configured default target and a stated toolchain that decides one keep the
  target they name (SPEC-013 §4.3).
- Where a build is for `<arch>-openkal`, the environment takes openkal first and the host does not start images itself,
  each program's image has a starter beside it in the products' directory (`hello` beside `hello.oke`): the POSIX
  launcher of `mcpp pack` over the platform's runner found on `PATH`, with no path of the build. Windows gets none, and
  `mcpp run` starts the image there; a runner stated as a path gets none, and the build says so (SPEC-013 §4.3).
- A tool of a platform states its finished program, `published = "xim:<name>@<version>"`, beside the package it is
  built from. A host that starts images itself acquires that payload as it acquires one declared by `[xlings]` and
  takes the program from it; every other host builds the tool and does not read the key (SPEC-013 §4.3).
- On a host that starts images itself, the command lines mcpp composes for a build (the graph's rules, the std module,
  the link probe) are split into words and started without a shell; a line that holds a shell operator fails naming it
  (SPEC-013 §4.3).
- Under a platform that links with `ld.lld`, `-pthread` in a package's `ldflags` asks for the C library's threads
  (`-lpthread`) and `-rdynamic` is `--export-dynamic`; a word that only steers a driver or its compiler
  (`-fuse-ld=`, `-fPIC`, `-march=`, `-std=`, warnings and the like) is left out of the link; one that asks for a
  library, a run-time or a form of link (`-fopenmp`, `-fsanitize*`, `-static-libgcc`, `--target=`) refuses the build
  before it links, naming the package (`driver-word-in-link`). Before, `ld.lld` reported an unknown argument and did
  not say who stated it (SPEC-013 §9.2).
- `mcpp::tool_command(pkg, tool)` in the build-program interface answers the words that start a dependency's tool
  (protocol 25), and a build program that runs as an image and branches on a system macro in its own source is warned
  (`build-program/system-macro`) (SPEC-007 R6.8 to R6.11).
- `mcpp::xpkg_command(name, program)` answers the words that start a program of a package declared in
  `[xlings.dependencies]`, as xlings starts it: its path, or for an image the runner's words and the image. A
  package published for openkal alone is started with no runner declared by the project (protocol 25,
  SPEC-007 R6.9).
- A runner table states the variables `mcpp test` sets for its command, `test_env = { NAME = "1" }`; `mcpp run` does not
  set them, and a variable the environment has keeps its value. The key belongs to the command: a statement that replaces
  `cmd` replaces it too (SPEC-013 §10).
- A runner table names the status by which the runner says that it ran nothing, `not_run_exit = 77`: no board is
  connected, or its port is in use. `mcpp test` counts such a test as not run, with the runner's last line as the reason,
  and exits 2; `mcpp run` returns the status. A build program states it in `mcpp::runner_spec` (SPEC-013 §10, #1190).
- `[platform] plugin_phases` names the preparations the platform's program runs in, `build` or `pack`; with `["pack"]` an
  ordinary build neither compiles nor runs it, nor builds the tools it asks for. Without the key it runs in every build,
  as before (SPEC-013 §12.1).

### Changed

- Every level of a host graph under a platform uses that platform where it states its C library and C++ run-time in a
  prebuilt form (`sysroot`): the build programs of a build program's dependencies are images too, the platform package's
  program does not run in that graph, and neither the C library nor the run-time is built from sources (SPEC-013 §4.2).
- Under a platform that links with `ld.lld`, a library stated by name has a source or the build is refused before the
  link, naming the package that stated it (`library-not-at-hand`); the notice `build/library-not-at-hand` is removed.
  The names the C library contains (`m`, `pthread`, `dl`, `rt`, ...) are answered, as data of the engine's C library
  table and of the C library package's `[c-abi-link] names` (SPEC-013 §9.2, SPEC-002 §3.13).
- The `<arch>-openkal` targets take `mcpplibs.openkal-platform@0.34.10` by default (the openkal 0.27.10 family, libokrt
  1.0.5, openkal-image 0.10.11). Its seal is data, so an ordinary build neither compiles nor runs the platform's program,
  and its tools state their published images. An image's signal handlers run (`trap`, `alarm`, the end of a child,
  Ctrl-C), a request to end reaches a copy of a program (`kill` of a background job in a shell), the file
  mode mask starts as 022, and its `chmod` states whether a file is a program where it answered `ENOSYS`. The registry's
  `okrun` is 0.10.12.
- `mcpp emit xpkg --package` of a tree of images whose runner the machine provides writes one `xpm.openkal` table with
  the runner as `deps.runner`; `linux`, `macosx` and `windows` inherit it and keep the dependency for hosts before
  xlings 2027.1.2.1. A self-contained tree and every other package are described as before (SPEC-014 §8).

### Fixed

- A platform named by its place (`platform = { path = "..." }`, `{ git = ... }`) whose manifest states a namespace other
  than `mcpplibs` was reported as a deprecated bare dependency key, which nobody had written.
- A row a platform defines with an environment of its own (`x86_64-linux-ohos`) was taken for a row on glibc, and a base
  package that states another C library (`provides = ["mcpp:c-abi=musl"]`) was refused. The environment names the C library
  where it is none, `gnu` and its variants, or `musl`; for another word the base answers.
- A row a platform defines with Linux's ABI for another system (`execution`), on a machine of the same architecture, was
  refused where its base carries no dynamic loader, as if this machine's loader started its programs (SPEC-016 §6).
- Where a store held a version's release for the machine and another platform's (`1.0.0` and
  `1.0.0+openkal`) and mcpp had no record of what xlings resolved the request to, `mcpp::xpkg_dir` answered
  whichever the directory listed first; it answers the machine's own.
- Build programs built under a host platform (`[host] platform`) were refused once the index held a newer release of a
  package the platform's version group names (`openkal is requested as '=0.27.10'`): the version the project's graph had
  taken for them was read as a package's request. The group's version is taken (SPEC-013 §7.5).
- `mcpp fetch` resolved a project as `mcpp test` does and not as `mcpp build` does. Where a dev-dependency constrains a
  package both use, the build took another version than the one fetched, and was refused offline.
- `mcpp fetch --to` left out what a host tool is built from when this home already held the tool, and the tools a home is
  set up with (`okrun`, `patchelf`).
- `mcpp fetch --from` of a bundle with two toolchains ended in an error on the run that installed them
  (`ar is 2.47 in effect, not 23.1.3`): what a bundle holds is installed for use by its path, and no version of a
  program is selected.

## [2026.12.31.2] - 2027-01-01

### Fixed

- A new source file of the package in a workspace's own directory is compiled when only a member that depends on it is
  built (`mcpp build -p <member>`, or in the member's directory). The check that lets a build with nothing to do replay
  its graph looked at every source tree but that one: a file added alone was never compiled and nothing said so, and a
  file added with a change of the interface was missing from the link line of the first build (mcpp#1186).
- With `bmi_schedule = "on"` the processes of a build are bounded by `jobs`, as its compilers were. The edge that waits for
  a detached compiler was a process of its own and held one of the graph's places, for which the graph had six places a
  job; mcpp asks for the compiler in its own process, and the edge holds none. Systems that limit the processes of an
  application (Android: 32) ended such a build (mcpp#1184, SPEC-011 §5.1).
- A compile or a link is held back for memory (`[build] memory_threshold`) only while another compiler of the build runs,
  since only that one gives memory back. On a machine that never has the threshold available, each of them waited a minute
  for nobody. Steps that waited for a second or more are told once, when the build ends; the line the executor wrote
  reached no terminal (mcpp#1185, SPEC-004 §9 item 19).
- `flags` of a target row a platform defines (`[[platform.define]]`) are in the key of a package in the build cache. A
  dependency compiled for a row's earlier words was taken for its new ones, and nothing said so. They reach every compile
  without `march` beside them, the `std` module included, and one that holds a blank is one word
  (`-D__WINT_TYPE__=unsigned int`) (SPEC-016 §2.1).
- A package that registers a command of another package, as `meson` does with a script of `python`, no longer takes that
  package's own commands out of an environment (xlings 2027.1.1.2, openxlings/xlings#831).

### Changed

- The deprecated readings of a manifest are removed from mcpp 2028.1, all seventeen of them at once. They had named three
  months of 2027, the first of them January (`[indices]` and `[toolchain]` of a workspace root read by position, among
  others); each still works and warns as before, with the new month (docs/51).
- The `<arch>-openkal` targets take `mcpplibs.openkal-platform@0.34.8` by default (the openkal 0.27.8 family, libokrt
  1.0.3, openkal-image 0.10.8): an image knows every directory it is given, where its C library knew 64, and the time zone
  on Windows; a program is held to its files, its programs and its network on macOS and Windows, and on Linux 6.2 and
  later where it gets no namespace; an `.okb` may hold several programs, each started by its name. A package that needs
  openkal 0.27.7, which the group before did not have, builds for an image without naming a platform.

## [2026.12.31.1] - 2026-12-31

### Added

- C++ modules pass through the Common Package Specification in both directions (docs/14; SPEC-014 §8.1, SPEC-007 R2.5).
  A library package that publishes a module interface lists its module units in `interface/<identity>.modules.json`, in
  the format of P3286, and its `.cps` has a component `modules` that names the list: with CMake 4.3 and later a program
  that links `<identity>::modules` imports them, and one that links `<identity>::<name>` for the headers compiles none.
  A package of modules alone has a `.cps`. `mcpp::cps_package` reads the same list from a package CMake or mcpp wrote, and
  the declaring package imports the modules by name; the note `cps/modules-not-imported` is gone, and a component that
  asks for a later C++ standard than the package is compiled at is named by the warning `cps/standard`.
- `mcpp::prebuilt_interface(path)` names a module unit of a prebuilt library: it is compiled for its importers, and its
  object, which the library holds, joins no image. `mcpp::source_cxxflag(path, word)` states one word of one source's own
  command. `cps_package` is read into both (protocol 24, SPEC-007 R2.7).

### Changed

- Every command that does not build answers in one form: a result behind a mark, tables whose columns line up, labels with
  their values, and a problem with the commands that follow from it. The verbs of a build in a 12-column gutter were also
  what `mcpp new`, `mcpp add` and `mcpp toolchain install` printed, beside three other layouts for lists, reports and help.
  One blank line stands between two blocks, a row takes the whole width of the window, a command or a version is never
  broken, a list in a window too narrow for it leaves out the columns that identify nothing, and a download is a row with
  its share, rate and time left. The blocks are
  [mcpplibs.cliui](https://github.com/mcpplibs/cliui)'s, which xlings draws with too. `mcpp build`, `run`, `test`, `pack`,
  `publish`, `emit` and `fetch` narrate as before (SPEC-012 §1.1, §3.1).
- A line of `mcpp build`, `run` and `test` that is wider than the window goes on under its text, broken between two words.
  The terminal broke `Finished … → target/x86_64-linux-gnu/dev/bin/hello` within the path and began the rest at the left
  edge. A pipe and the compiler's text have whole lines (SPEC-012 §3).
- In a pipe the same commands print the same data as plain text: `✓  Added mcpplibs.cmdline@0.8.0 to [dependencies]` for
  `Adding mcpplibs.cmdline@0.8.0 to [dependencies]`, and a heading at column 0 without its colon. `error:`, `warning:`,
  `note:` and `help:` lines, the topics of `mcpp why`, the `MCPP_HOME = <path>` rows of `mcpp self env` and
  `mcpp self config`, and every `--format json` are as they were.
- `mcpp self doctor` says what is wrong in fewer rows. It looks for the search paths of installed compilers in the files
  themselves; the `readelf` it ran could be a command of another tool that printed a warning for each compiler. The links
  a removed package leaves are one row for the package, not one each. The build cache is measured against
  `[cache] max_size`, by what it occupies; it was called too large from 4 GiB on.
- A command that only holds others, named alone (`mcpp cache`), lists them with what each does. It printed their names in
  one line.
- `mcpp toolchain list` groups the targets by whether they are installed, available, served by the dependency graph, or
  planned.
- `mcpp update <name>` says when `mcpp.lock` holds no such dependency, and `mcpp update` when there is no `mcpp.lock`.
  Both reported a success.
- `mcpp clean --stale` in a project without `target/` has nothing to remove and exits 0; it was a usage error.
- Packages are installed by libxlings 2026.12.30.1 (openxlings/xlings#824, #826). Archives are extracted several at a time before
  the registry is locked; the registry's state is a record for each release, where it was two files that grew with the
  home and were written whole for each package; and a dependency whose packaging alone changed is kept while its recipe
  allows it.
- `mcpp self init` on a Windows machine with another drive asks for the home by a list the arrow keys move in. Where a
  cursor cannot move the list is numbered, and a reply that names no entry is asked for again instead of ending the
  command (SPEC-010 §4).

### Fixed

- The archive of a static library package holds the object of every unit of the package. The objects of the published
  interface units were left out, because a project of mcpp compiles those units itself, and a C++ program that includes a
  header of the package and calls what an interface unit defines did not link (SPEC-014 §8.1).
- The `.cps` and the `.pc` of a library package call a dependency by the name its own package has. One of the default
  namespace was called `cmdline`, and its package's files are `mcpplibs.cmdline.cps` and `mcpplibs.cmdline.pc`, which
  neither CMake nor pkg-config found (SPEC-014 §8.1).
- A version that a resolution left and came back to brings its dependencies again. A dependency asked for by two ranges and
  one exact version could be raised, and lowered to where it was; its own dependencies had been set aside with the first
  step, and the build ended with `module '…' imported but not provided` (SPEC-004 §12).
- A bare version (`"0.4.26"`) is exact also where another package asks for the same dependency by a range. It was read as
  `^0.4.26` there, so a build could take a newer version than the one a manifest pinned. Where exact versions among three
  or more requests exclude each other, the newest is used as before, with a warning that names them (SPEC-004 §12).
- A workspace member named like a program or a test of the workspace's own package has its products in
  `bin/<namespace>.<name>/`. They were in `bin/<name>/`, which is that program's file, so `mcpp test --workspace` planned
  every member alone and did not run the root's test. A member without a namespace is refused by itself, with the reason
  token `product-directory-collision`, and the others are planned together (#1176).
- `-p` with a value that is not the package's own name is refused where the package is in no workspace. The value was dropped,
  and `mcpp build -p typo` built the package and reported success (SPEC-004 §9).
- `mcpp test --workspace` divides members that do not plan together in halves until each part plans, where it planned
  each alone, 51 plans in the place of 2. The summary states how many groups there were and why (#1176).
- A program that takes the name of a directory an earlier build left in the build tree is linked. The linker cannot write
  a file over a directory.
- A line of a build exactly as wide as the window keeps its last character, which the clearing of the row's tail erased.
- A file that the plan of another selection wrote is made again. The plans of a configuration keep a log each and write the
  same files, and ninja took a file for current by the log of the plan it ran: a workspace whose git dependency was at
  another revision for one build of a member went on with that revision. A shared library, which is placed by a link and
  has the time of its source, is placed again too (SPEC-011 §2).
- `mcpp test --build-timeout` says that the time was up also where the compiler was ended in the middle of its work. The
  account of that compiler's end was given as the reason, and the test was called one that does not compile.

## [2026.12.29.2] - 2026-12-29

### Fixed

- A version newer than the local index is found again where mcpp reuses the machine's xlings of 2026.12.29.1. That
  release ends a refused install with another error code, which mcpp took for the end: `dep = "1.0.1"` against an index of
  before 1.0.1 failed until `mcpp index update`, and the index is refreshed for it now, as before (SPEC-010 §5).
- `mcpp index update` fails where an index was not refreshed, and names each such index with the reason. With libxlings
  in mcpp's process, a refresh in which no source answered for the xim index ended as `refresh complete`; every other
  failure said `index update failed` and no more, below a row that said `done` (SPEC-010 §5; mcpp#1172).
- `mcpp cache list | head` ends quietly. The released program answered a command that prints on its own, when the reader
  of its output had ended, with `internal: unhandled exception` and 70 (SPEC-003 §3.8).
- `mcpp info mcpplibs.mtest --agent-skill-doc` prints the sheet where the program `xim:mtest` of the same version is
  installed. A package of the default namespace was looked for by its short name, so the program's directory was taken
  for the library's, and the command said that the payload was incomplete. Builds were not affected.
- A `path` host tool is built again when a file its build read changes, wherever the file lies: one behind a link below a
  directory of headers left the tool as it was, and removing `target/` did not help. An entry of the tool store states
  what its build read, and serves while that holds; the entries of an earlier mcpp are built again once. A `path`
  library whose compile read a file its key does not name is not kept for other projects (SPEC-001 §10.4; mcpp#1174).
- The unit cache serves a home whose `registry` is a link. The compiler's path had the link followed and the store's had
  not, so no compile was kept, and nothing said so (mcpp#1174).

### Performance

- A plan costs less in a home that has been used for a while. It parsed the home's `.xlings.json`, which grows with every
  version installed, up to five times, and does so up to three times now. In a home of 2,778 versions a project of one
  file builds in 190 ms after an edit, where it took 220 ms (mcpp#1174).
- `mcpp build --release` with nothing to do ends as fast as `mcpp build`: a command that names a profile planned from the
  start, whatever was recorded. `mcpp run --release` and `mcpp test --profile <name>` do the same (mcpp#1174).
- An edit of a header a `path` host tool does not read no longer builds the tool, nor runs the actions that run it. An
  edit of one it reads compiles the units that read it; every unit was compiled again (mcpp#1174).

## [2026.12.29.1] - 2026-12-29

### Added

- The products of a build stand in `target/<target>/<profile>/bin/`, which the target and the profile asked for decide
  and nothing else does. The directory that held them was named after a digest of the configuration: a change of a flag
  or of the compiler left the old program beside the new one, and a script or a debugger that named either was wrong
  sooner or later. They are placed once a build has succeeded, so a build that fails changes none, and one no target
  makes any more is removed. The engine's own directories moved to `target/.build/<key>/`; those of an earlier mcpp are
  taken over by the first build. `Finished` ends with the path, and the records state it as `productPath`
  (SPEC-004 §9 item 26; mcpp#1156, mcpp#1163).
- `mcpp::place_products(dir)` (protocol 23) places the products of a package in one more directory of the project.
  The layouts of Cargo and xmake are plugins over it, `mcpp.plugins` with the feature `layout-cargo` or `layout-xmake`
  (SPEC-007 R2.6).
- A feature that states a `rule_module` and no `device_extensions` needs no `build.mcpp` in the project: the engine calls
  the module's `apply()` in every build. It was refused (SPEC-007 R9.11).
- `[build] reproducibility`, `--reproducibility` and `MCPP_REPRODUCIBILITY` state how fixed the inputs of a build are:
  `strict` accepts the packages and tools of the ecosystem at the versions of `mcpp.lock` alone, `default` is what mcpp
  did, and `relaxed` keeps of each target and profile the last configuration alone. No level changes what is compiled
  or where the products are (SPEC-004 §9 item 27).
- `mcpp clean --keep-latest` removes every configuration but the last one of each target and profile.
- The build cache holds to a size, `[cache] max_size` in config.toml (`50GiB`; 0 for none; `mcpp self config
  --cache-max-size`): over it, the entries used least recently go, after a build and at most every three hours; those of
  the last three hours and the std modules stay. `mcpp cache gc` without an option applies the limits at once; it asked
  for one before. `mcpp cache stats` states what the cache holds and occupies, and `mcpp cache info` answers for an
  entry of any kind (SPEC-004 §9 item 28; mcpp#1153, after the proposal and the measurements of mcpp#1155).
- `mcpp --agent-skill-doc <word>` prints the sheet of a command, of a package, or of a topic no command is about:
  `project`, `plugins`, `openkal`. A new project's `mcpp.toml` names the command in its first line.
- docs/27, one binary on every system; docs/09, where a build leaves its files; docs/13, the directories of a project.

### Changed

- Entries of the build cache whose files hold the same bytes share one copy. In a cache of 5 GiB a quarter was such
  copies. The entries of an earlier mcpp are shared a little each day, or by `mcpp cache gc` (mcpp#1153).
- A pattern of `mcpp test` that is a program's name selects that program and no other, and one with `*` or `?` matches
  whole names; any other is a part of a name, as before. `mcpp test io` ran every program with the two letters in its
  name (SPEC-017 P4.4; mcpp#1137).
- `mcpp test --shard` builds the programs of its shard alone where each program runs whole. Each shard built them all
  (SPEC-017 O10; mcpp#1137).
- A profile that is neither built in nor stated by the project is refused with the closest name; `--profile relase` was
  built with the knobs of `release`. `debug` is another spelling of `dev`, with one directory.
- A script that searches `target/` for a program finds it twice, in the engine's directory and where it is placed: name
  `target/<target>/<profile>/bin/`, or leave `target/.build/` out. `target/*/*/bin/<name>` finds the product as before;
  the graph, the compile commands and the objects are below `target/.build/<key>/`.
- The first build after the upgrade runs each step of a project's graph once, since the steps name the engine in its new
  place; units whose inputs did not change come from the build cache.
- The `<arch>-openkal` targets take `mcpplibs.openkal-platform@0.34.6` by default (the openkal 0.27.6 family, libokrt
  1.0.2, openkal-llvm-runtime 0.23.1, openkal-image 0.10.5): a program built as an ok image keeps the drive of a name it
  puts together on Windows.
- `mcpp test` compiles the sources of a package's active features, as `mcpp build` does. It also compiled those of an
  inactive feature that the package lists in `sources` as well: a library of a hundred gated modules was compiled whole
  for the tests of a program that uses twenty. A test that needs a feature asks for it, in `[test] features` or in its
  `[dev-dependencies]` entry (mcpp#1157).
- The specification and the guide state whose `cxx_runtime` a build reads, its root's: a program's statement is that of
  every shared library it is built with, and a dependency's own statement acts in the builds it is the root of
  (SPEC-002 §7.6; mcpp#1168).

### Fixed

- A program or a shared library of the MSVC ABI keeps its debug information: a profile that has some links with `/DEBUG`
  and leaves `<name>.pdb` beside the file, with cl.exe and with clang. The link kept none in any profile, and a debugger
  or a crash dump named no function. The program names the database without a directory, an optimising profile states
  `/OPT:REF,ICF`, and `mcpp pack` leaves the database out unless `--debug-symbols` asks for it (mcpp#1144).
- With GCC, a module with a private fragment and an import inside `#if` is scanned as it is compiled, as two units; the
  source as written was given to the compiler's scan, which refused it (SPEC-019 §5; mcpp#1151).
- `mcpp test <name>` does not compile the files of the programs it leaves out. Of a program of several files all but the
  first were taken for the package's own, and were built whatever was selected.
- A project on another drive than the home, or in the root of a drive, builds with the mcpp of an ok image on Windows
  (openkal-platform 0.34.6, mcpplibs.os 0.4.26).
- An `.okb` starts where its runner can keep no snapshot of it: without a home of its user, over a cache that is only
  read, in a confined run. Where an image's data crossed a multiple of 64 KiB, the bytes of the archive behind the image
  were the first of its zero-initialised data, and the program ended with an access violation or computed with them.
  `mcpp pack` writes zeros there, so a new `.okb` starts under an okrun that is already installed (openkal-image 0.10.5).
- Two builds of one source give one object. With GCC the debug information of a unit that writes a module interface
  named a file of the compile's own attempt, and with clang on the MSVC ABI an object held the time of its compile. With
  GCC a `strict` build gives the same program in every directory.
- A test begins at the `main` its framework offers whichever way the framework is reached. Where GoogleTest came through
  an ordinary dependency, as beneath a library of test support, a test with a `main` of its own did not link: `main` was
  defined twice (mcpp#1157).
- One set of features is one configuration. A package's features were kept in the order in which the edges of the graph
  were visited, so that two selections of a workspace that ask for the same ones ran its build program twice and
  compiled two instances of it (mcpp#1157).
- The plan of a selection has an end. `target/<triple>/<configuration>/plans/<key>/` was removed only with its
  configuration, and its `uses.list` counted the build-cache entries, generated sources and build programs it named as
  used for as long. `mcpp clean --stale` and the sweep after a build remove a plan no recorded build names and no build
  used within `[build] keep_days`; `mcpp clean --report` lists the plans (mcpp#1159).
- `mcpp clean --stale` keeps the package instances of every plan that stays. It kept those of the plan that wrote the
  configuration's graph last, and another selection's were compiled again once the window had passed (mcpp#1159).
- A command that finds no entry while another mcpp replaces the package index asks the new index once more. Its reading
  ended where the old one was being removed, and the refresh that answers a miss was held back as just done: a target an
  index platform serves was refused as `planned`, in about one of 300 commands beside a refresh.
- `mcpp clean` removes a tree in `target/` whose names together are longer than the system takes for one path, as the
  tests of a file system leave it. It ended with "File name too long".
- A sweep changes a configuration holding its directory, and leaves one another build holds as it is (SPEC-011 §2).
- The headers of the target side's layers are searched from the highest layer down, whichever dependency names them.
  Where a C++ library was read by path over a C library of an index, or the C library was the first of two
  dependencies, the C library's `<stdlib.h>` stood before libc++'s and no unit compiled.
- A program that replaces the global `operator new` and `operator delete`, to use an allocator of its own, was reported
  as displacing the C++ runtime's and failed under `--strict`. The C++ standard makes a program's definitions those of
  the whole process, so the check counts them and reports none. An `operator new` without its `operator delete` is
  reported as before, and so is another library that defines them (SPEC-002 §7.7; mcpp#1167).
- A tool a project uses keeps its command when the shell, which had installed it first, removes its own, and a home no
  longer registers a payload its last project removed (libxlings 2026.12.29.1).
- A tool is built again when a source or a header its manifest names outside the package's directory changes, such as
  `../../shared/*.cpp`, and a library compiled from such files is not taken from the build cache. The digest that names a
  `path` package held its directory alone, so the tool store and the cache went on serving what was built before the
  edit, `mcpp clean` and `--cache off` or not (SPEC-001 §10.4; mcpp#1169).
- A new source in a directory other than `src/` that the manifest selects is compiled by the next build. The check of
  the last build's record walked `src/` whatever `sources` said, and the build ended as finished without the file
  (SPEC-001 §10.4 item 10).
- A compiler slot whose record names an attempt cut short is free, as one that names nothing is (mcpp#1169).
- `runtime.symbol_provision` of `resolution.json` holds under `not_reported` what the check counted and did not report.
  The counts appeared in the text of a finding alone, and a build that linked nothing lost them.

## [2026.12.27.3] - 2026-12-27

### Fixed

- A build program's `define`, `link_lib` and `link_search` are spelled for the toolchain the target is built with. They
  were spelled for the one the program itself is compiled with: on a machine whose default is `cl.exe`, a define of a
  cross build reached clang as `/DNAME=1` and was taken for a file (SPEC-007 R2.1).
- Two builds that find a cache entry missing at one moment both go on. Of two programs that create a lock file together
  macOS may answer one that it does not exist, and that build ended with `[lock-unavailable]`; so did one whose entry a
  collection removed at that moment. The directory is made again and the lock asked for once more, for up to two
  seconds (SPEC-011 §2.2).

### Changed

- The refusal of a prebuilt library that serves no leg of the build lists each published tag once. A leg of an archive
  and a shared library was listed twice.

## [2026.12.27.2] - 2026-12-27

### Fixed

- `mcpp pack` gives a stripped image the build-id the build gave it. A package strips the link's own output and seals
  what is left, and kept the linker's build-id, which is over the symbol table as well; clang writes that table in
  another order on another host. One program had another package for each architecture it was built on, and the AUR's
  source package `mcpp-m`, whose image is compared with the published one, could not follow a release. The debug file
  set apart has the same build-id (SPEC-013 §9.3).
- `--target openkal` builds on Windows on ARM64 with Visual Studio. The tools of the platform were compiled with the
  machine's default, `cl.exe`, and use the builtins of GCC and Clang. A platform's own tool is now built with the
  toolchain the platform states where the machine's compiler speaks the other command dialect; elsewhere nothing is
  built again. The runner a package carries for Windows is of the MinGW row there, as on every other machine
  (mcpp#1152, SPEC-004 §10.1).
- A build that refreshes the index because it lacks a version reads the new entry whole. It installed the version and
  went on with the entry it had read before: the prebuilt package the new one names was not taken, and its manifest,
  digest and revision were of the index before.

## [2026.12.27.1] - 2026-12-27

### Added

- docs/12 states which toolchain a leg of a library package is built with: a leg serves the versions it was built
  with and the later ones, so the oldest that compiles the library serves the most builds. The sheets of `mcpp pack`
  and `mcpp add` say the same.

### Changed

- The `<arch>-openkal` targets take `mcpplibs.openkal-platform@0.34.2` by default (openkal-image 0.10.3): an image is
  named by the bytes that are loaded of it, so a program built on an x86-64 host and on an AArch64 host is one image.

### Fixed

- A stated `sysroot` is held to the C++ library the build uses. A Clang build over libc++ was refused a glibc older
  than the machine's own `libstdc++.so.6` needs (2.38 on Ubuntu 24.04), which no artifact of it links.
- `mcpp pack` states the glibc a static library needs also where it holds code that is not position independent, as
  the assembly of FFmpeg in OpenCV is.
- An archive asks for the glibc that first has the names it takes, and no longer for the newest symbol version of the
  glibc it was made with: the link of its consumer chooses the version. FFmpeg made over glibc 2.44 asked for 2.44
  because `cosh` has a version of that release, and asks for 2.33 (SPEC-014 §4.9).
- A `sysroot` of Debian's or Ubuntu's layout serves a program that runs. Its loader is the one beside its C library;
  `lib64` of such a root holds a link by an absolute path, which named the machine's own, and the program was refused
  ("rule B: … one process cannot have two libcs").
- A description that changes the files it writes into its package (`generated_files`), at the same version, has what
  reads them compiled again. The unit cache knew a file of a package by its path alone, and an index that corrected a
  `config.h` had its users keep the objects compiled over the previous one, without a word (SPEC-001 §10.2).
- On Windows on ARM64, Clang builds `import std` with Visual Studio 2026 (`--toolchain llvm`). Its `std` module did not
  precompile: "declaration of '_alloca' in the global module follows declaration in module std". The UCRT's `malloc.h`
  is now read in the module's global fragment, as it is for x86_64 through `intrin.h`; no file of Visual Studio is
  changed. The default there stays `msvc@system`.
- NASM sources build beside cl.exe. Their include directories were written `/I<dir>`, cl.exe's spelling, which NASM
  reads as an input file: "more than one input file specified".

## [2026.12.26.1] - 2026-12-26

### Added

- `mcpp emit xpkg --name <name>` states the entry's `package.name` where an index knows the package by another
  name than its own (`zlib-dev` for `compat.zlib`); a word that is not a package name is refused
  (`package-name-form`).
- A package says of itself what its source says: `mcpp-package.json`, the manifest of a library package, its `.pc` and
  the entry `mcpp emit xpkg --package` writes carry `[package] description`, `license` and `repo`. A package of an
  index without a manifest of its own takes them from its entry.
- `mcpp pack --merge` joins library packages of one source: the manifests are united leg by leg, as one pack of
  all the legs writes them, and `mcpp emit xpkg --package` describes the result; what cannot be united is
  refused by name, and the order of the inputs changes nothing (SPEC-014 §4.6).
- A library package states per leg what differs between its legs: dependencies of one target in
  `[target.<selector>.dependencies]`, with their features, the versions a leg alone was made with in its
  `[distribution.legs]` table, and, where a triple has two C++ libraries, each leg's own run-time search
  directory. `[target.<selector>.runtime]` takes `runtime_search_dirs` (SPEC-014 §4.8, §4.9).
- `mcpp why --profile <name>` asks about that build profile.
- `try-prebuilt = true` on a dependency takes it, and the packages it needs, from the library package its
  index entry names (`mcpp_prebuilt`), where that package serves the build; otherwise it is built from
  source and the build says why. The lock file is that of a build from source. A build for another system or
  architecture takes that system's package (SPEC-004 §21, SPEC-014 §4.11). A `path` or `git` dependency asked
  so states that no index names a prebuilt of it. Whether another system's package is there is the provider's
  answer: one left by an install that did not finish is fetched again.
- A library package that states `[distribution]` is checked by the ranges of the leg a build links, not by
  the compiler it was built with. A library of C++ whose interface is headers states its C++ standard library
  there; such a package was taken by a build with the other one, whose link then lacked every name of it.
- The `*-openkal` rows take a base package: `sysroot` names a package that supplies the C library, the C++
  run-time and the compiler's built already, and the build reads it as a package of the graph
  (SPEC-002 §2.5.1). It states the library in a static and a shared form, and `cxx_runtime` chooses: a program
  holds its run-time, while shared libraries and the programs that load them use the one of the process, which
  is placed beside them. `sysroot = "source"` builds the platform's own packages of these layers instead, as
  does a project that states another supplier for one of them.
- `runtime-form-absent`: a stated `toolchain-coupled` that the target's run-time has no form for is refused
  before compiling.
- `mcpp pack` of a library writes a leg for each toolchain: `--toolchain` is repeatable, and `[pack]
  toolchains` states the publisher's set. A package of two C++ libraries for one triple keeps each leg under
  `lib/<triple>/<library>/` and selects it with a condition on `c++-abi`; two toolchains of one C++ library
  are refused (SPEC-014 §1.4, §4.8).
- `--linkage static,shared`, and `[pack] linkage` as a list, write a library in both forms in one pack. The
  shared library lies in the leg's `shared/`, and a consumer that states `linkage = "shared"` on the
  dependency links it. It has the name a build that depends on the package gives it (`libacme_mathkit.so`), so
  a library packed over it finds it (SPEC-014 §1.1, §4.8).
- `[pack] features` states the features a package is packed with; `--features` states over it.
- `mcpp pack --from <package>@<version>` packs a library of an index, resolved with the project's `[indices]`
  and built from its own directory and manifest, into the project's `target/dist` (SPEC-014 §2.1).
- A library package gives its consumer what its source gives: every public header directory and those searched
  after the system's, the system libraries and frameworks it links (`-framework <name>` in its flags too; another
  word of its link is named by the pack), its interface macros with the values it
  was built with, the files it places beside a program (`[runtime] deploy`), and what it `provides`, claims as
  `exclusive` and `requires`. What it has no place for, such as
  the requirements of `[runtime]`, the pack names (`pack/statement-not-carried`). Its manifest states, in
  `[distribution]`, its source and what each leg requires (SPEC-014 §4.8, §4.9).
- A program of Linux, macOS or Windows uses a library packed as openkal images: where a package has no leg of
  the target, mcpp compiles the interface it carries and puts the images and their run-time into the program,
  or beside it for `linkage = "shared"`. The project needs no toolchain of the images' target. A package is
  used this way only on a system its interface is complete on (SPEC-014 §4.10).
- `mcpp pack` makes that interface with the program the platform names (`[platform] interface`), and reports
  for each system what it lacks. A library packed for such a target has both forms where none is stated
  (SPEC-014 §1.1, §6.1; SPEC-013 §1.1). The dependencies its package names are images of their own beside the
  shared one, and those it cannot name are linked into it. A target the project states as `kind = "shared"` holds
  what it links, so a plugin is one file (SPEC-014 §1.4).
- `metadata` is a key of an index descriptor's `mcpp` table, as `[package.metadata]` is one of a manifest. What one
  target alone uses is written for it, in the block of its platform or as
  `[target.<selector>.package.metadata.<name>]`, and stands in place of the general table of its name (SPEC-004 §22).
- `mcpp xpkg parse --all-os` reads every platform's block of the `mcpp` table, those of `openkal`, `emscripten`, `ios`
  and bare metal included, and `mcpp xpkg parse` names the keys a platform's own block leaves out of the one that was
  read for it before (`xpkg/platform-block`, SPEC-013 §14).
- A library whose interface its build program generates needs no file of its own that re-exports it: the generated
  file of the conventional name is its lib root (SPEC-008 §2).
- An index descriptor states the tools of a package it describes: `xlings` and `feature-xlings` in its `mcpp`
  table are the tables of those names in a manifest (mcpp#1135).
- `[targets.<name>] linkage = "static"` on a program: its own link holds the C library, and it starts without
  the system's loader, whatever the rest of the build links. It is refused where the C library is the system's
  and for a program that takes a shared library of the build (SPEC-004 §3.1.1).

### Changed

- The `<arch>-openkal` targets take `mcpplibs.openkal-platform@0.34.1` by default (openkal 0.27.5, openkal-image
  0.10.2, openkal-musl 0.32.1, openkal-llvm-runtime 0.23.0). Their C library, C++ run-time and compiler's
  run-time are libokrt 1.0.1, a package already built (`xim:libokrt-dev`), so a project compiles its own sources
  alone; `sysroot = "source"` builds them with it, as before. A static object of an image that reads a file, asks for
  the current directory or writes to a stream is answered from its own start. From the second start on, which begins
  from a snapshot, it found no file, the directory `/` and lost what it wrote.
- The file named with `mcpp pack -o` states its container where neither `--pkg-format` nor `[pack] format` does, and
  its compression where neither `--compress` nor `[pack] compress` does: `-o app.zip` is a zip, `-o lib.tar.zst` a
  tar compressed with zstd. A package of a Windows target was a zip under any name, `lib.tar.gz` too, which nothing
  unpacks (SPEC-014 §1.3).
- A library package names a dependency reached by a `path` or a `git` source by the version stated beside it, as
  `mcpp publish` does; it left every such dependency out without a word. One that states no version is still left
  out, and `mcpp pack` says so where a consumer lacks its modules or its code (`pack/dependency-not-named`).
- A program or test that states no `cxx_runtime` and links a packaged shared library with a C++ interface,
  where that library itself needs the shared C++ run-time, now takes the shared C++ run-time, as with a
  shared library of its own build: where it runs it needs `libstdc++.so.6` (or `libc++.so.1`).
  `[build] cxx_runtime = "self-contained"` keeps the former form. A stated contract is not changed.
- `mcpp pack` of an openkal program that uses a run-time a base package supplies built carries none under
  `--mode system`, and under `vendored` and `self-contained` one linked again from its static form with only
  the names the program's images import or replace. It carries the built one whole where the program can open
  another image, and, saying why, where the static form cannot be linked again with those names (SPEC-014
  §1.2).
- The index entry `mcpp emit xpkg` writes for a library package calls `xim.pkgindex.library` of the index with
  the leg each system is shown, and names in `deps` the C library's lower bound and the prebuilt package
  (`mcpp_prebuilt`) of each dependency (SPEC-014 §8.1). It describes packages of images as well: each system
  the images' runner exists on takes the archive that holds them, with the run-time as a dependency. The entry
  of an openkal program packed with `--mode system` depends on its run-time and places it beside the images.
- `mcpp-package.json` states `runs_on` for a library package, `deps` for a program whose run-time is the
  machine's, and `files[].provides`, the interfaces an image offers to a program that opens it (SPEC-014 §4.5).
- `mcpp pack --linkage shared` of a `kind = "lib"` target writes its shared library; it changed only the
  dependencies' linkage. `--linkage static` of a library packs it for the build's target: the musl row that it
  stands for on Linux is a program's (SPEC-014 §1.1).
- `mcpp why sysroot` and the build's report no longer name the platform's base package as used where another
  supplier of a layer takes its place.
- This repository names the mcpp it is built from in `xlings.toml`, which `xlings install` reads (xlings 2026.12.15.1 or
  newer); `.xlings.json` is gone. The action `project-test` reads the `xlings.toml` of a project, and its `.xlings.json`
  where it has none.
- The AUR packages are published by [`mcpp-community/aur-publish`](https://github.com/mcpp-community/aur-publish),
  after a release, every six hours and on request; `tools/aur/` keeps the packages and their check, not a
  publisher of its own. `mcpp-bin` is unchanged. `mcpp-m` is published again: it builds a release from its
  source archive by the release's steps, with the mcpp the release pins, and is pushed only when its image and
  runner are the release's byte for byte.

### Fixed

- A build that clang makes for a target of another ABI than the machine's names the target's C++ library. On Windows a
  build for openkal was held to have the MSVC STL: `mcpp emit build-database` said so, and no library package that asks
  for libc++ was taken.
- A build cut while it copied a dependency from the build cache no longer leaves a directory that a later
  build of that dependency from source refuses (`no verified completed compiler state for this cached object`)
  until it is cleaned: the object is copied after its module interface.
- Several builds at once, and the legs of one, renew the roots of one store. On Windows one of them could report that
  the roots were not registered, and the links it had moved aside stayed beside the roots, each holding its payload
  from the store's collection. A root is replaced by a rename, and on Windows, which refuses one over a directory's
  link, moved aside and taken away. `mcpp cache gc` releases what builds that were interrupted left there.
- `mcpp pack --mode self-contained` over a platform the project names by a git revision builds the package's runner over
  that revision. It asked the index for the version the revision states and ended where the index has none.
- The first build for an openkal target no longer warns that the project chose another version of a member of the
  platform's group: the choice was that of the platform's own tool, in its own build (SPEC-013 §7.5).
- A build without `--target` reads its conditions for the target its toolchain builds for: `cfg(env = "gnu")`
  under `[toolchain] windows = "gcc@16"`, `cfg(env = "musl")` under `musl-gcc`. They were read for this machine,
  so a dependency lost the words of its target, and a library package made by MinGW did not link with the MinGW
  that made it. The `[target.<triple>]` row, `mcpp::target_*()` of a build program, the `MCPP_TARGET` of an install
  hook and the leg of a test archive follow the same target (SPEC-004 §3.1). The `toolchain` in the row of this
  machine still stands over `[toolchain]` and the configured default; a row of this machine that names such a
  toolchain, and the tables beneath it, stay these builds'.
- A build program that holds another version of a package than the target does is built. A library that both use
  brought the target's version into what was read as the program's, and the build ended with `two libraries of the
  build program of 'app' declare the module 'openkal.abort'`: every project for an openkal target whose build
  program uses `mcpplibs.os`, from the day openkal 0.27.5 was published beside a platform that names 0.27.4
  (SPEC-007 R10.7).
- A runner that a package carries, and a program that carries its image, ask for the features their platform states for
  the carrier's package (`carrier = { package = { ..., features = [...] } }`, SPEC-013 §1.1): they were read and not
  written. Through openkal-platform 0.34.1 such a program gives the image 8 MiB of stack on Windows, as `okrun` does.
  It had 1 MiB, and mcpp in its own package ended without a word (status 253) where `mcpp pack` had a host tool to build.
- The libraries packages name (`[runtime] libraries`) are given to the linker with those of a package before those of
  the packages it depends on, and what follows a word of the linker's in one list (`-Wl,--start-group`,
  `-Wl,--whole-archive`) stays behind that word. They stood in the order the project's dependencies were found, so two
  static library packages, one over the other, linked or did not by the order in which the project listed them.
- A host tool finds a dependency that the index of its own `[indices]` holds: the index is registered, and its
  packages are installed, where the tool's build writes, and a relative `path` is read from the manifest that
  states it. The dependency was looked for in the published index. The tool package's directory is not written.
- A project follows an `[indices]` entry whose `path` changed. Its link stayed on the directory of the first
  build, and packages were answered from there.
- `mcpp build -p <absolute directory of a workspace member>` selects that member, and a failed host tool build
  states a command that works from any directory.
- The line of an index whose `[index.repos.<name>]` table changed (`Index xim -> ...`) says when the home still holds
  data of the source stated before, which the next `mcpp index update` replaces.
- A `[xlings.workspace]` entry that names its index (`"xim:llvm" = "23.1.3"`) leaves the generated
  `.mcpp/xlings.toml` readable. The index was written on the version, the provider refused the file, and every
  package of the project's own indexes was then reported as missing from the index.
- A library package keeps a file that a public header includes outside its directory, as a forwarding header
  does, where the quoted path finds it; `compat.lz4` and `compat.cjson` packaged a header that named nothing.
- A library package carries the files its published module units include with quotes from beside them, under
  the same path in `interface/`; without them the packaged interface did not compile (`compat.opencv`). An
  include that leads out of the unit's directory to a file the package does not hold is refused.
- `mcpp pack --from` of a package that also builds a program (`compat.protobuf`'s `protoc`) packs its library,
  where no target is named; it was refused as a program.
- `mcpp pack` of a library with `-o <file>.tar.gz` names the archive's one directory after the file, as it does
  for a program; an entry can be written from it.
- `mcpp why features|build-programs|compat|sources --format json` answers for the `--target` it is given; it
  answered for the project's default target.
- A library package whose interface holds two files of one name is taken: the digest of the interface is over
  the names and contents in their own order, not in the order a directory is walked, which refused the extracted
  package with "does not match what was packaged".
- A program shipped through `artifacts`, and a dependency's shared library, link the package that meets a
  `requires` of theirs where the consumer or the platform chose it: only a `[defaults]` taken by the requirer
  made the edge, so a program over openkal was left with every `kal_*` undefined.
- A program shipped through `artifacts` links with the flags of its own closure in every build; outside a
  workspace the consumer's own `ldflags` reached it.
- An mcpp installed by xlings packs for an openkal target. It started itself again by the image's path alone,
  which the entry of an xlings home takes for a command (mcpp#1133).
- Members whose `[dev-dependencies]` close a circle only together are tested in as few plans as it takes, and
  the circle is stated with the edges that are of tests. Each member was planned and built alone, with no word
  of why (mcpp#1129).
- The features that a package's feature asks of a dependency (`[feature-deps.<f>]`, `f = ["dep/feature"]`) are
  on in the graph where that feature is. A feature that only a build program's graph turned on compiled the
  dependency's gated sources in the target's as well, without what they need (mcpp#1134).
- A build after the machine stopped during one starts its configuration again, saying so in one line. A power
  cut leaves the files written last empty under their names, which the next build took for up to date and
  which only `mcpp clean` removed. An entry of the shared cache, of the unit cache, of the std modules or of
  the host tools states the size of its files, and one that is cut short is made again (mcpp#1132).
- A payload packaged again under its version (`revision` of its index entry) is built again. The shared cache, the
  unit cache, the std modules and a build program's identity named a store's files by their path alone, so a
  package reinstalled for a new revision was linked from the former payload's objects, and its consumers kept the
  former headers. The build directory records the revision of each payload it reads, and is emptied with a line that
  names the one that changed. An entry of the shared cache states the payloads it was made against beside its key,
  so the entries an earlier mcpp made are served after an upgrade (mcpp#1140, SPEC-001 §10.2, §10.4).
- Installing a package that only gives running programs something, a graphics driver or a variable, no longer
  empties the build directories (`the base changed`): what a directory records of its base is what a compiled file
  is made against. Where the base did change, a build program found standing before its directory was emptied is
  compiled again; it was started, and the build ended with `cannot start ... No such file or directory` (mcpp#1136).
  The record of the toolchain keeps the form an earlier mcpp compares, and the base is recorded beside it
  (`toolchain.base`), so building with an earlier release and with this one in turn empties nothing.
- The package of an openkal program that takes its run-time from the machine (`mcpp pack --mode system`) requires the
  release of okrun which that run-time needs. The program itself names nothing of the loader, so its package required
  none, and an xlings whose own loader was older installed the program and could not start it (SPEC-014 §4.5).
- A library that exports no module of its own, a plugin for one, is no longer warned that it has no conventional
  lib root because a dependency exports modules.
- A command that only describes a build (`mcpp emit build-database`), asked in a home that nothing has set up, says
  that and names `mcpp self init`. It said that a SubOS does not exist.
- `mcpp self env --format json` names the home and the program of the machine's xlings where the home reuses it. It
  named mcpp's own registry, which such a home does not use. A configuration that cannot be read is a diagnostic of the
  document.
- `?` in a glob stands for one character of a name, as SPEC-004 §15.2 states. It stood for itself.
- What a store keeps in a version's directory about the version (`.xpkg`, `.xpkg.lua`, the installation's records)
  is no file of the package for any glob (SPEC-004 §15): `mcpp pack` put the recipe into the library package as
  headers where `include_dirs = ["*"]`. A compile line keeps the recipe's directory among its search directories, so
  that an upgrade compiles nothing again.
- A program linked statically over glibc by clang starts: lld wrote the loader it was given into a program that has
  no dynamic section, and the program ended by a fault before `main`.
- `mcpp pack -o <directory>/` of a library package writes the archive below that directory, as it does for a program.
  It failed with `cannot write`.
- A source with a private module fragment embeds the files beside it by a relative name (`#embed`, `__has_embed`),
  and an `#embed` before the fragment no longer keeps the source as written (SPEC-019 §5).
- `module = x;`, `module* p;` and `module::f();` are statements of a file that uses the word as a name: `module`
  begins a declaration where a name, `;` or `:` follows it. `module:private;` is read (mcpp#1131).
- A package's entry in the shared cache serves where the project that filled it is gone: a Clang module
  interface kept in an entry holds the headers its module read, and named their paths before, so an importer
  ended with "cannot open file" once the first project's store was removed (mcpp#1131). Entries of module
  packages compiled by Clang are written again once.
- On Windows the compiler's scan that a plan makes of a unit with conditional imports takes its words from a
  file where they exceed a command line (mcpp#1131).
- cl.exe compiles the C units of a package that declares `c_standard = "c11"` or `"c17"` at that level
  (`/std:c11`, `/std:c17`), where it compiled every C unit in its default mode, which refuses `_Generic` and
  `_Static_assert` (mcpp#1131). A package that declares none is unchanged.
- `-include <file>`, `-l<name>` and `-L<dir>` in a package's flags are named on cl.exe with what states the
  same there (`build/msvc-foreign-word`). cl.exe and link.exe ignore the words, and the build went on without
  the header or the library (mcpp#1131).
- A library package wrote a dependency of another namespace as a quoted dotted key, the spelling that
  is deprecated.
- A library package carried only the first of its public header directories, and every file of it
  (SPEC-014 §4.8).
- The licence of an index package whose archive unpacks into one directory is found there; every pack reported
  such a package as having none (SPEC-014 §4.5.1).
- A unit of an embedded dependency (`embed = true`) is cached as its embedder's (SPEC-001 §10). Its entry was
  that of the embedded package and did not state the flags the embedder's `flags` globs and features give the
  unit, so a build that changed them was served objects compiled with the earlier ones.
- `[target.'cfg(...)'] sysroot` takes effect, in a project and in `config.toml` (SPEC-004 §4.2). It was
  accepted and had no effect, with no diagnostic.
- A program that a consumer ships with `artifacts`, and a dependency's shared library, are linked with the
  packages that supply the target's layers, whether or not an edge of theirs names them (SPEC-002 §2.5.1).
  On an openkal row their links failed for the C library's names.
- Where a platform links with `ld.lld` itself (`[platform.link] driver = "lld"`), a dependency's
  `link_library_dirs`, `libraries` and `ldflags` reach the link command (SPEC-013 §9.2). They were
  dropped, and a symbol of the dependency was reported as undefined. A name that no directory of the build
  holds is left out, with a notice unless the C library answers it as musl does `m` and `pthread`.
- A shared library that needs another shared library of the same build is linked on such a platform, by
  the file of the other (SPEC-013 §9.2). The link was given `-l<name>` and a run path in the words of a
  compiler driver, and failed.
- `mcpp pack` no longer writes the packages a platform added for the C library and the C++
  run-time into a library package's `[dependencies]` (SPEC-014 §4.8). A consumer was refused
  because two packages supplied one layer.
- A shared library of a platform that names shared libraries another way (`lib<name>.okso`) is
  not given an ELF-form `soname`: the build says which key it did not use (SPEC-013 §9.2).
- A dependency's `ldflags` under a condition on a layer (`cfg(c++-abi = "libc++")`) enter the
  link command (SPEC-002 §3.12).
- The compatibility check of a prebuilt package looks at the artifact the build links, not at
  whether any artifact of the package fits the toolchain (SPEC-014 §4.8).
- A sealed image is no longer stripped by `mcpp pack` after its seal: the package strips what the
  linker wrote and seals that, for a library as for a program (SPEC-013 §9.3). A stripped image
  of a shared library package was refused by the loader, and programs were not stripped.
- A shared image that a dependency package carries is part of the seal's `{needed}`, and is placed
  beside the programs where no run-time search path is written (SPEC-013 §9.3).
- A shared library of a platform that compiles with `-fvisibility=hidden` exports its own
  functions; it exported nothing of its own, with no diagnostic (SPEC-013 §9.2). Its package names
  the image by file, so a consumer links it as written. A library whose link names a version
  script keeps the export list it states.
- On native Windows, compiler transactions publish a record, and keep, restore and remove
  the files beside an output, when their names cross the path limit, including under the
  build database cache (#1149).
- Splitting a private module fragment places the first line directive after the
  global fragment introducer in both units. MSVC accepts the result without C7577 (#1145).
- Splitting a private module fragment preserves the UTF-8 byte order mark at the start
  of both generated files. MSVC previously diagnosed U+FEFF after `#line` as C3873 (#1139).
- MSVC builds find `rc.exe` in the selected Windows SDK when the compiler has no
  adjacent resource compiler. A build program can embed its manifest without a
  developer shell, and an unrelated tool on `PATH` cannot take precedence (#1138).
- With the machine's own cl.exe, the build programs of a build that names its own target (`--target
  x86_64-windows-msvc --toolchain msvc`) are compiled by that cl.exe, and those of a build with a pinned version by the
  installed toolset of that version. The first was refused for want of a host toolchain, the second looked for the
  version in the index (#1138).
- cl.exe named for a target of another ABI than Windows' MSVC is refused where the toolchain is decided
  (`capability-pin`), on every row; on a row that names no toolchain as its only one the refusal came from a later
  step and named a package of the graph.
- Both formats of `mcpp emit build-database` describe a private module fragment in
  its original source. The generated units no longer shadow it in editors (#1146).

## [2026.12.24.1] - 2026-12-24

### Added

- A package of ok images says which release of okrun they need (`launch.needs` in `mcpp-package.json`,
  `xim:okrun@>=<version>`), read from the images when they are packed, and `mcpp emit xpkg --package`
  writes it into the index entry as the dependency and the program's runner. A platform states the two
  facts it takes: the runner's `package` and its `floor` (SPEC-013 §10, SPEC-014 §4.5, §8).

### Changed

- The `<arch>-openkal` targets take `mcpplibs.openkal-platform@0.33.14` by default (openkal 0.27.4,
  openkal-image 0.9.1, openkal-musl 0.31.5). Its okrun runs the images built against openkal 0.18 and later,
  those of before 0.27 among them, which okrun 0.8 refused; an image states the openkal version it needs, and
  an okrun without it refuses the image before any of it runs and names the update. A file an image creates
  has the execute permission it was created with, and an image starts a program by the program's own name,
  which the coreutils of Ubuntu 26.04 require (xlings#788). An image that had started as many threads as its
  process identifier says, as one in a container soon has, no longer crashes now and then as it ends.
- mcpp runs a build's graph itself: ninja is a library it links (the ninja of mcpp-community/ninja,
  `import ninja;`), where it was a program mcpp started. Each command is a unit of mcpp's own, ended with it,
  and what an interrupted step had begun to write is removed before mcpp ends. What a command leaves
  running, as a linker does `mspdbsrv.exe`, serves the commands after it until the build ends, also where
  it holds the command's output open, which delays that command by half a second. What a build prints, the
  graph and its logs are as before: a build directory is continued by either, and `[build] allow_host_tools =
  ["ninja"]` still builds with the machine's. Build programs are told of the ninja program of the home as
  before, and a home without it builds (SPEC-011 §5, SPEC-010 §5).
- A large project is planned in a quarter of the time: mcpp's own tree, 1 800 sources in 60 packages, in
  1.4 s where it took 5.4. Three questions were asked again and again: where a source lies was asked of
  every package with the links of both paths followed each time (4.4 million links read, now 60
  thousand); a package filed by its namespace in an index had the whole index read at each lookup; and a
  pattern such as `*/include` walked every directory of an archive. Each is answered once, and what
  follows a link reads a program's headers instead of the whole program. A build of that tree with nothing
  to do takes 0.2 s: its graph, 18 MB, is read once, where three readings took longer than that.
- On Windows a read-only file that mcpp writes again is replaced, as on the other systems (openkal-windows
  0.24.6). An `mcpp.lock` its owner made read-only is still refused.
- An upgrade of mcpp installs no okrun for a registry whose entry is 0.8.5 or later. The built-in data
  state the release a registry is given (0.9.0) and the oldest one it goes on with; the pin alone made
  every upgrade fetch another okrun.
- A git repository is read without a `git` on the machine: the references of a `git` dependency's remote,
  its clone and that of a project's index, through the proxy and against the trusted roots of every
  other download. The user's git configuration (`insteadOf`, `http.proxy`, `http.sslCAInfo`) applies, and is
  never written. A git program is asked for an address of ssh, a repository that asks for a login or
  shows a certificate `git` was told to accept, and the files of Git LFS; `MCPP_GIT=<program>` names one
  that reads every repository (SPEC-001 §5.5). A repository or a branch that does not exist is reported at
  once, where it was asked for three times.

### Fixed

- A download source that does not answer no longer holds a package in the released image. Its C library
  waited for the system's own limit on a connection, over two minutes for each address, so the bound stated
  for mcpp#1115 did not hold there, and the sources were not asked in the order they answer. A package whose
  first source was silent took 273 s and takes 2 s (tinyhttps 0.3.10, libxlings 2026.12.23.1).
- A data file that `[runtime] deploy` places beside the program of a package of ok images is described as a
  resource. Every file directly under `lib/<arch>/` was taken for an image and handed to `[pack] sign`
  (SPEC-014 §4.5).
- `mcpp test --case '<case>/*'` runs a case written since the last run. The pattern was resolved against the
  cases that run had recorded, so a new one was left out, and the command ended with `ok` whether it would
  have passed or not. The recorded cases the pattern does not match are left out instead (SPEC-017 P4).
- `mcpp test --split auto` divides a case that may not end within the time it states. A case the recorded
  runs had always divided was run whole now and then, to be measured again, and one of 50 minutes that
  states 50 was ended (SPEC-017 O10).
- `mcpp test` runs as many tests at once as mcpp may use processors, where no count is stated. In a container
  with a quota of two processors it started one for every processor of the machine (docs/04).
- A registry whose configuration was damaged is mended by the next operation. A file left empty when the
  machine stopped, or with a slip in it, was replaced by the first operation that wrote it with that
  operation's change alone: the indexes were gone, and every later install ended with "not found". What mcpp
  stated is stated again from its record, the packages stay, and the file as it was is kept beside it
  (xlings#797, libxlings 2026.12.23.1).
- A program that links libxlings is no longer taken for an xlings by the machine's: an `mcpp` a person built
  and placed in a directory of an xlings home could be replaced by a link to the home's entry (xlings#800).
- A failed install names its errors, each once, and a warning only where no error was given. Warnings with
  dozens of names stood before the cause, which followed in the same words up to three times.
- `mcpp cache gc --max-size` leaves what a running build uses. A use was recorded at most once in 12 hours,
  so the entries of a build that had just started were no newer than any others of the day; some were
  collected, and the build ended with ninja's "missing and no known rule to make it". A use is now recorded
  at most once in ten minutes, and the oldest entries go first.
- `mcpp self update` updates. xlings before 2026.12.23.1 keeps a package at the version its home declares,
  which `xlings install mcpp` had written there, and ended with success; such an xlings is updated first.
  An mcpp before this release cannot do that: run `xlings self update`, then `xlings update mcpp`.
- A command that answers with a document has the document alone on its standard output while another command
  uses the home. A line of the wait stood before the JSON of `mcpp self env --format json`, which an editor
  reads; the wait is now said on standard error as any other (`Waiting for ...`), and not in quiet output.
- A build with nothing to install waits for no other command of the home (mcpp#1130). Every build stated the
  registry's C runtime under the turn of the installs, which another project's install holds for as long as
  it downloads, and the registry's whole configuration was written again. What is in force is read, and
  states nothing (SPEC-011 §6). Two versions of mcpp in one home no longer change the registry's entry back
  and forth, each time under the registry's lock: an entry that serves stands as a release at least as new
  laid it out, and bringing one forward is left to a run that finds the registry free.
- A step waits for an input that is made again. Where the record of what that input's command read was
  missing or older than the input, and a module scan was read in the same run, ninja took the input for
  current and could start the step before it was made (mcpp-community/ninja#4). A directory that two
  selections build in turn, `mcpp test -p <member>` and the whole workspace, has such records.
- After the machine stopped during a build, the configuration builds again. The records and outputs of the
  last seconds are empty then, and every build ended with "cannot retire the compiler reservation" or, after
  `mcpp clean`, with "missing or invalid prepared compiler transaction", until `.mcpp/` was removed by hand. A
  compiler slot whose record names nothing is free now, and a state that cannot be settled names `mcpp clean`.
- A clone that was interrupted is not used. One of a `tag` or a `rev` cut short in the place it is kept in
  was taken for a whole one by every later build; a clone is now made beside its place and moved into it.
- A build fetches the package index for a package of any namespace (mcpp#1127). In a home that reuses the
  machine's xlings (`xlings install mcpp`, setup-mcpp) the index was not there on the first build, and a
  dependency such as `mcpp.plugins` or `marzer.tomlplusplus` was refused as "no package found" with
  `mcpp index update` named as the remedy: only a missing package of `mcpplibs` and `compat` asked for a
  refresh. A miss now refreshes the index once and is asked again, whatever the namespace and wherever the
  dependency is in the graph; so does a version constraint of a dependency's own dependency, which was
  refused when the version had been published after the last refresh. `--offline`, `auto_refresh = false`
  and the debounce decide as before, and `mcpp add` follows the same rule (SPEC-010 §5).

## [2026.12.22.3] - 2026-12-23

### Added

- A package states the C++ standard of its own units: those that neither provide nor import a module are
  compiled at its `[package] standard`, whatever the consumer's is (mcpp#1125, SPEC-004 §20). A
  dependency's statement was discarded, and sources written for C++17 were compiled at C++23, where they
  may compile and mean something else. `c++11`, `c++14`, `c++17` and their `gnu++` spellings are taken as
  well, a descriptor writes the same key, and the statement reaches neither consumers nor dependencies.
  Units that use modules stay at the one standard of the graph; a package that states none is compiled as
  before, and so is one that says it by `language` or `[language] standard`.
- `mcpp why flags` says of a unit's `-std=` whose standard it is and why the unit has it.

### Deprecated

- A `-std=` among the `cxxflags` of a `flags = [{ glob = ... }]` entry (`std-in-file-flags`, removed in
  2027.3): `[package] standard` states it. The word was taken there in silence, while `[build] cxxflags`
  and a target's refuse it.

### Fixed

- `mcpp new <name> --template <package>` works as the first command on a machine. A home without the
  package index answered "template package not found" and named `mcpp index update`; it now fetches
  the index, as `mcpp build` and `mcpp add` do, and so does an index older than the package. Offline
  and with `auto_refresh = false` nothing is fetched (SPEC-010 §5).
- Downloads work on openSUSE and SUSE Linux Enterprise. Their file of trusted roots,
  `/etc/ssl/ca-bundle.pem`, was not among those tried, and every connection was refused for want of a
  root (tinyhttps 0.3.8, libxlings 2026.12.22.2).
- On Windows an archive that holds symbolic links unpacks below a long directory. A link whose path
  reached 260 characters was refused ("No such file or directory"), and packages such as
  `compat.openmp` could not be installed in a project (openkal-windows 0.24.4, through
  `mcpplibs.openkal-platform@0.33.10`, which a `<arch>-openkal` target without a stated platform takes).
- A build started while the compilers of a killed build are still ending is not refused. Their
  temporary files go while the output directory is examined, and the build stopped with "cannot
  inspect cached compiler state".
- A project's git index is read at the reference its entry states. `rev`, `tag` and `branch` were
  ignored and the repository was read at its head (mcpp#1116); after a change of `url` the old copy
  kept answering (mcpp#1117); a copy that had been removed was not fetched again, and its packages were
  not found (mcpp#1118). mcpp checks the repository out itself, as it does a git dependency, and the
  copy says what it is of. The copy an earlier mcpp left is used where it is. `mcpp index pin <name>`
  without a commit pins the one in use, and an update that fails ends with status 1 (SPEC-004 §9).
- A package whose install hook failed is not taken for installed (mcpp#1115). The first build stopped
  at the hook, and the next one found the files, built without what the hook was to make, and passed.
- In a console of Windows, a text longer than 4096 bytes is shown. It was dropped whole: the help of
  the released `xlings` came out empty (openkal-windows 0.24.5, with `mcpplibs.openkal-platform@0.33.10`).
- Ctrl-C in the released mcpp, and in a program run as an ok image, leaves nothing of the runner's on
  the screen. One line per task of the program was written there, beneath a progress display that
  could no longer be erased. The lines are kept for a program that still runs a second after it was
  asked to end, where its error stream is a file or a pipe (okrun 0.8.6).
- A build directory that was archived, copied or restored is built on. GNU tar and the layers of a
  container image keep the times of files in whole seconds; the records of the split compile name them in
  nanoseconds, and once such a directory missed an object every build of it stopped with "cached BMI
  identity changed outside its completed attempt". Whole seconds are read as the time they were cut from,
  and an output its compiler did not leave is compiled again. Our own CI met this with the test build it
  keeps between runs.
- `Finished` names what was waited for as "another command": the time of a wait for a home's install state
  was stated as one for the build directory.
- After an upgrade, a home whose package index is older than the new mcpp keeps the runner it has. Every
  command reported that the pinned okrun could not be installed and that programs of the registry would
  not start, while they did. The new version is installed once an update of the index lists it.

### Changed

- On a machine without `git`, a build that needs one for a git dependency or a project's index is given
  the provider's `xim:git`. A git dependency failed there.
- A git remote whose default branch cannot be read is reported with git's own words. A wrong address, a
  missing permission and an absent git were all "announces no default branch".

### Repository

- The checks of a published release read the form it has: the macOS floor is that of the runner on
  `PATH`, and the CN check on ARM64 takes the bundle and the ok package. The stores of test times are
  kept 90 days, as the record of a full set is; without them a full set divides its programs by count.

## [2026.12.22.2] - 2026-12-22

### Fixed

- A package that both a project's index and the home's list is installed in the home when the home's is
  asked for (mcpp#1114). The library mcpp installs through kept the catalog of the first scope it was
  asked in: after a package of the project's own index, a package of the default index was looked up in
  the project's, had no store to go to, and was written to `xpkgs` of the working directory; the build
  stopped with "install path missing after fetch". The catalog follows the scope of each call
  (libxlings 2026.12.22.1).
- The free space mcpp reads before a download is that of the volume the home lies on, in the released
  image too. It was that of `/`: in Termux and other Android apps, and wherever the home is a volume of
  its own, a toolchain was refused for lack of space that was there (openkal-musl 0.31.1, through
  `mcpplibs.openkal-platform@0.33.8`, which a `<arch>-openkal` target without a stated platform takes).
- A tool of the registry started by its name takes as many arguments as it is given. More than about
  500 ended with status 127, as an archiver given every object of a large library (okrun 0.8.5).
- A package whose recipe generates files is installed when its directory is there and empty, as an
  interrupted install leaves it, or as another mcpp is about to fill it. The generated files counted
  as the package: mcpp wrote them into that directory, the package was never installed, and every
  later build of the home failed for a missing header (`zlib.h`). Such a home repairs itself at the
  next build (SPEC-001 §10.3).
- `mcpp pack --pkg-format dir -o <directory>/<name>` writes the tree to that place. It took the name
  only and wrote the tree below `target/dist`, without saying so. A directory at that place which
  `mcpp pack` did not write is refused before the build and kept (SPEC-014 §1.4).
- On Windows a project cross-built for Linux with GCC (`--target x86_64-linux-musl`) is linked by the
  toolchain's own linker. mcpp asked for `lld`, which that toolchain does not hold: the link took
  whatever `ld.lld` was on `PATH`, one without zlib refused every build with debug information (the
  default profile), and a machine without one could not link.

### Changed

- `mcpp self config --mirror` works in a home that reuses the machine's xlings, after a confirmation:
  it states that xlings' home, the present value and the new one, and asks `[y/N]`; `-y` (`--yes`)
  confirms in advance. Without a terminal and without `-y` it is refused as before
  (`provider-not-owned`), and a value that is in effect already succeeds without a change
  (docs/25).

### Repository

- `release.yml` refuses a tree that no full set of `ci.yml` verified, naming the two ways on; the input
  `unverified` releases it on the word of its candidates (docs/92). The full set runs in two
  repositories at once, a push to main tests nothing, and what CI runs where is stated in
  `.github/ci.toml`.

## [2026.12.22.1] - 2026-12-22

### Fixed

- The released ok image builds with as many compilers at once as the machine allows again.
  2026.12.20.1 and 2026.12.20.2 ran one compiler at a time: the image was told no memory
  (mcpplibs.os before 0.4.19), and the job budget read the unknown memory as less than its reserve. A
  build of 33 translation units took 48 s where the native engine took 6.7 s on the same 16
  processors, and building this tree with 2026.12.20.2 exceeded CI's 45 minutes. The processors and
  the memory are now what this program is allowed, one definition in the native engine and the image
  (mcpplibs.os 0.4.19): on Linux the processors it may run on, bounded by its control groups' CPU
  quota, and the memory bounded by their limits, with a group's reclaimable file cache not counted as
  used. Where a system does not tell the memory, the processors alone give the count, the compiler
  executor does not wait for memory, and the build says so (`build/memory`) unless the job count is
  stated and the threshold is `0`. `mcpp build --verbose` states the figures, the budget and the one
  that bounds it (SPEC-004 §9 item 19; docs/04).
- A package keeps whether its files may be started, and packing again over an earlier package
  succeeds (mcpp#1113). The released image's standard-library copies kept no POSIX mode: the loader of
  `--mode self-contained --pkg-format dir` lost its execute bit (`run.sh: exec: Permission denied`),
  and a copy over an existing file failed with "Function not implemented" on Windows. Every copy of
  the engine goes through mcpplibs.os's `copy_file` and `copy_tree`, which keep whether a file may
  be started and replace a name by a rename; a payload tree with read-only directories is removed
  through `remove_tree`. `.github/tools/check_host_calls.sh` holds the engine to it from a table of
  calls (`host-calls.tsv`) and their admitted exceptions (SPEC-014 §3; docs/10).
- The build directory's engine starts without the machine's xlings (mcpp#1114). The released image's
  build directory held its runner under the name `mcpp`, which xlings' entry program reads as a shim
  and handed to the xlings of `$HOME`: with none there the first compile failed with "no xlings image
  found", and with one it ran the installed mcpp rather than the directory's. The runner is now held
  under its role's name, `okrun`, and started with the image beside it; `${mcpp.self}` as an argument
  of a build program's command is the two words (SPEC-007 R3.18; docs/30).
- Every target row scans its units with one P1689 backend. emsdk's built-in entry states its tools by
  role: `scan-deps` is `emscripten/emscan-deps` (emsdk 4.0.3 and later) and `ar` and `ranlib` are its
  `bin/llvm-ar` and `bin/llvm-ranlib`, so `wasm32-emscripten` builds through scan edges as the other
  clang rows do, reads a unit whose imports stand inside a preprocessor condition (mcpp#1111), and
  archives with the payload's archiver rather than `ar` from PATH. On the MSVC row the plan reads such
  a unit with `cl /scanDependencies` and the toolchain's environment, where it refused it before.
- On Windows the released image takes a path apart by Windows' rules again (mcpp#1115). Its standard
  library reads `D:/a/b` by POSIX rules, where the name has no root, so a question of whether one
  directory lies within another lost the drive and was asked of `/a/b`: `mcpp build --strict` of a
  project below its path dependency failed with "could not be read". `mcpp.libs.path_identity` takes
  the root and the parent of a name from mcpplibs.os (`fs::root`, `fs::parent`, 0.4.19), which follow
  the host in both forms (SPEC-020).
- A failing `std` module precompile reports the compiler's diagnostics and names a known cause
  (mcpp#1115). The precompile's standard error reached only the terminal, so the message carried an
  empty output and the notes for the Windows on ARM64 `_alloca` defect and for a non-ASCII path were
  never printed, from a build program or otherwise. Both streams are kept; the message holds them and
  the note.
- A program the registry provides by name finds what it ships beside itself. The registry's names
  are links to okrun with a launch record beside each, and okrun 0.8.1 to 0.8.3 told the program
  the link's path as its first argument: CMake, which finds its modules from that argument, stopped
  with `Could not find CMAKE_ROOT`. The registry's entry is okrun 0.8.4, which tells a program its
  own path, as xlings' native names do. An existing registry takes it at its next start: its names,
  links to the okrun it was made with, are pointed at the new one (xlings 2026.12.21.2), where they
  went on starting the old one before. The registry's record states the release of xlings' library
  that laid the names out, and a newer one lays them out again on its first run, so a registry an
  earlier mcpp left with names on an older okrun is mended without a change of entry (docs/25).
- mcpp's calls into xlings no longer take a project from the working directory, and the download
  bounds mcpp states reach the transfer (mcpp#1115; xlings 2026.12.21.1). A build below a checkout
  whose `xlings.toml` declared indices or packages had its installs read in that project; a source
  that sent no byte held an install for 45 s and failed it before the next source was tried, because
  the bounds were given to child processes only.
- A program copied or unpacked onto NFS may be started. Copies keep whether a file may be started
  through openkal's property, which openkal-linux before 0.28.4 claimed for none of the network and
  cluster formats: on an NFSv3 project the build directory's engine was refused at its first step
  (`Permission denied`), natively and in the image; the image's second names (`link`) were refused
  there as well until 0.28.5. A native build resolves openkal-linux 0.28.5 within mcpplibs.os's
  range, and the openkal rows' default platform is `mcpplibs.openkal-platform@0.33.6`, whose group
  holds it, so the bundle's runners mark what the image copies and unpacks on NFS, Ceph, Lustre,
  GPFS, GFS2, OCFS2 and eCryptfs and make the names it asks for (docs/50). CI builds a project on an
  NFSv3 export with the candidate bundle, installed beside it and installed there.
- A package's BMI staged from the package cache no longer keeps the producer key of the BMI it
  replaces (mcpp#1119). An importer names a BMI by the key of the compile that wrote it, kept beside
  it; a BMI staged over one compiled in the same directory kept that key, importers took the staged
  BMI for the compiled one, the unit cache served units compiled against the other, and every later
  build failed with `CRC mismatch`. Staging new bytes removes the key, and importers name the staged
  BMI by its bytes.
- On Windows the released image no longer spins in `Planning` for a toolchain named by a path
  outside every store (mcpp#1120). The image's standard library reads `D:/` as a volume and its root
  directory and is its own parent there, while its `root_path` joins the two as POSIX joins names and
  answers `/`. The walk from a compiler to the store above it ended where a name equalled its
  `root_path`, so beneath `D:/` it never ended (`MCPP_TOOLCHAIN=path:D:/a/_temp/msys64/ucrt64`, and
  Arm's GCC on Windows on Arm64). Every walk upward ends where a name is its own parent, a name's root
  is taken from the path module by the host's rules, and `check_path_identity.sh` refuses
  `root_path` outside it (SPEC-020 §2.5). The same join had made a path dependency beneath a drive
  search no workspace above it and an okb in an xlings store name its home without the drive. On
  Windows the candidate bundle probes a toolchain named by such a path to its end.
- A toolchain named by path compiles the build programs under a `--target` it builds for (mcpp#1120).
  Every `--target` refused it as "invalid for the build.mcpp host resolve", also the triple the
  toolchain builds for anyway (`--target aarch64-windows-gnu` beside Arm's GCC for Windows on Arm64).
  A target of this machine's architecture and system compiles them with that toolchain, as without
  `--target`; a toolchain named by path that builds for another machine is refused for them, naming
  `[toolchain] bootstrap` (SPEC-006 §2.2.1; docs/20).
- In a workspace a dependency takes one link form whichever members a command selects (mcpp#1122).
  `linkage` on a member's dependency edge was honoured only when the command selected that member;
  a member another member reached was read as a dependency and its request reported as ignored, so
  `-p X` and `--workspace` built one package in two forms (a library a shared member keeps to itself
  became a shared library of its own under `-p`). Link forms are the project's: the root and every
  member the build holds state them, and two different statements about one package are refused,
  naming both. A package outside the workspace states none (SPEC-004 §3.1.1 v1.40; docs/04, 05, 07).

### Changed

- The dependency scan's program is a role of `tools` (`scan-deps`): a project's `[toolchain] tools`,
  a payload's descriptor and a built-in or platform payload entry state it, and a stated role wins
  over the frontend directory's layout. The program's P1689 record is taken from its standard output
  on every clang row and published by the compiler executor once the scan succeeds; the scan command
  names no `-o`. `MCPP_NINJA_DYNDEP=0` builds without scan edges (SPEC-016 v1.13; docs/20).
- A pull request that changes the version runs CI's whole set, as one labelled `ci:full` does.

### Added

- A feature table takes `include_dirs` (mcpp#1106): while the feature is active its directories join
  the package's `include_dirs`, after the package's own, and are from then on the package's entries,
  withheld by `private_include_dirs` and reaching consumers along the same edges. The active set is
  the one that decides the feature's `defines`. A feature table takes the `[build]` keys whose values
  add up and that speak of the package's own tree; link flags and free-form compile flags stay out
  (SPEC-004 §19; docs/06).

## [2026.12.20.2] - 2026-12-20

### Fixed

- In the released ok image, which runs a program bound to itself instead of being replaced by it
  (`mcpp run`, a package's launcher), mcpp ends as the program ended. When it passed a request to
  end on to the program, it ends as that request ends a program; otherwise a program a signal ended
  reads `128+n` to a shell. 2026.12.20.1 ended with the bare number, so an interrupted program read
  as 2 and a terminated one as 15, both ordinary failures (mcpplibs.os 0.4.17, through libxlings
  2026.12.20.3, whose luban-os/base takes it as well; docs/09).
- A release proposes its index entry with one table per architecture, its url written out
  (`.github/tools/index_pr.py`): the form the index's updater verifies against the recipe's
  declared matrix. 2026.12.20.1's entry named the okb by a template (`${name}-${version}`), which
  that verification read as another url (xim-pkgindex#2181).

## [2026.12.20.1] - 2026-12-20

### Added

- Windows on ARM64 (design 2026-12-18 §11.1): `aarch64-windows-msvc` is a preview row the msvc probe
  serves (`Hostarm64/arm64` on an ARM64 machine, `Hostx64/arm64` from an x86_64 one), and a
  `windows-aarch64` host defaults to `msvc@system`, Visual Studio's own compiler, for the MSVC ABI, or,
  without a usable MSVC, to `llvm@23.1.3`, natively, for `aarch64-windows-gnu` over the MinGW-w64 base
  (SPEC-016 §2.2 v1.12). clang 23.1.3 does not precompile the `std` module of Visual Studio 2026's STL
  (MSVC 14.52) for `aarch64-pc-windows-msvc` (`declaration of '_alloca' in the global module follows
  declaration in module std`, an LLVM defect registered in mcpp#1027), and the failure says so with
  the two remedies; a default the machine has is recorded on the first run, not installed. A
  package's Windows launcher picks the image and runner of the machine's architecture as the system names it (`IsWow64Process2`),
  not the one the environment gives a translated program. `gcc` for `aarch64-windows-gnu` is
  `arm-mingw-gcc`, Arm's GNU toolchain for Windows on Arm64 (`gcc@17.0.0-2026.12.19`, a weekly snapshot named by Arm's release,
  its own MinGW-w64 CRT and libstdc++, exceptions by SJLJ), on Windows on ARM64; another such GCC
  is named by `path:`. The `mingw-gcc-aarch64`
  provider serves them, below `mingw-llvm`, so a build that names no GCC keeps llvm over the
  MinGW-w64 base (mcpp#1108). The x86_64 MinGW GCC payloads build for `x86_64-windows-gnu` alone. A
  GCC whose headers lie outside the layouts mcpp looks under, as Arm's lie under
  `lib/gcc/<triple>/<version>/include/c++/`, has its `std` module source read from libstdc++'s module
  manifest (`-print-file-name=libstdc++.modules.json`), the one reader clang's manifest goes through.
  The released bundle carries the runner for `windows-aarch64` (openkal-platform 0.33.5, okrun 0.8.3),
  and the release candidate is installed and run on Windows 11 Arm.
- A build that stops after a failure names what it waits for: five seconds into `Stopping`, each step
  still running is written once, with its process (mcpp#1094).
- `mcpp test '!<text>'` leaves out the tests and parts whose name contains `<text>`: beside other
  patterns it narrows them, alone it selects every other test. A program whose own name is left out is
  not built, and a selection that leaves nothing is refused as a pattern that matches nothing is
  (SPEC-017 P4.4; mcpp#1087).
- A platform's runner states `argv0 = ["--argv0={}"]`, the words that tell the artifact the name it
  was started under. A package's launcher places them after the runner's program with the name it was
  itself started under -- the POSIX launcher's `$0`, a link's name when a link was started, and the
  Windows launcher's own `argv[0]` -- and `mcpp-package.json` records them as `launch.argv0`, so a
  program that dispatches by its name runs through a link to its launcher (SPEC-013 §10, SPEC-014
  §4.3; mcpp#1090). An older mcpp reading the key warns that it is not a runner's key and starts the
  runner as before.
- `[defines.<MACRO>] default = false` puts "undefined" in a macro's domain: nobody writes it, and
  no `-D` reaches any compile; an edge writes a value, or `false` to keep it undefined, and `false` is
  a value like any other in the merge (`define-conflict`, `define-decision`, the root's decision). A
  macro whose default is a value is always defined, and `false` for it is `define-value` (SPEC-004
  §8.2; mcpp#1096).
- `[indices] <namespace> = { path = "...", overlay = true }` (and `[workspace.indices]`) serves the
  packages the directory holds and leaves the rest of the namespace to the published index, so a
  repository stages a descriptor before the index publishes it; a package both serve is refused. A
  path index without the key still serves the whole namespace. A key an index entry does not have is
  reported (docs/25; mcpp#1080).
- A home's provider is decided once, at its initialization: the builtin registry, written by the
  xlings library mcpp links, or this machine's xlings and its home, reused (`[xlings] provider` and
  `[xlings] home`; `MCPP_XLINGS_PROVIDER`, `MCPP_XLINGS_HOME`; `mcpp self init --provider
  builtin|xlings [--xlings-home <path>]`). An xlings is reused when its handshake meets mcpp's
  requirement table, it names the home it uses, that home is trusted and the person can install into
  it; otherwise a note says once what it lacks (`provider-not-adopted`). A home initialized before
  records `builtin`. A reused xlings is checked on every run (`provider-unavailable`, with the two
  ways out); mcpp installs into its scope `<MCPP_HOME>/scope/` without selecting a version, so no
  command of that home changes; the home's mirror and collection are that xlings' (`provider-not-owned`,
  `xlings self clean`); a failure of it ends with `mcpp self doctor` and `mcpp self init --provider
  builtin` (`provider-home-problem`, `provider-payload-unusable`). A payload removed from that home
  is installed again by the next build that needs it, and a state of the scope that xlings could not
  read and rebuilt (xlings 2026.12.19.1, `scope.state_rebuilt`) is said once in its words. The
  bootstrap line names the pinned ninja installed beside the home's own ninja, whose selection stays.
  A reused xlings needs `install_keep_selection` (xlings protocol 1.23), `install_declared`
  (protocol 1.24) and `diagnostics` (protocol 1.20); a network problem's advice names `xlings
  config --mirror` in such a home (docs/25 §5).
- `[xlings.dependencies]` is the table of a project's environment, the name of xlings.toml's table;
  `[xlings.workspace]` is the earlier name of the same table and is read as before. One manifest
  writes one of the two names, a target selector's included; both are refused when the manifest is
  loaded. `mcpp add xim:<name>` writes into the table the manifest has, `[xlings.dependencies]` when
  it has neither (SPEC-004 §4.9).
- `[xlings] subos = { path = "xlings.toml" }` (or a variant, `xlings.<name>.toml`) makes the SubOS a
  project file of xlings declares the build's environment: the provider makes it what the file and
  the files it is built on declare, with the versions their locks keep, and mcpp writes neither the
  file nor its lock. A file that is not there, or whose lock does not satisfy it, is refused before
  anything is installed (`environment-declaration`, with `xlings install`). Its state is the
  machine's xlings' beside the file, which the xlings commands in that directory share, or
  `<project>/.mcpp/.xlings/` for mcpp's registry. An `xlings.toml` beside a manifest without
  `[xlings]` is not taken, and is said once (`xlings-toml-unused`) (docs/23, SPEC-004 §4.9).
- `mcpp self update` updates an mcpp xlings installed: it runs `xlings update mcpp -y` with the
  xlings of the home whose store holds the running mcpp (else the one on `PATH`), in that home and
  with `XLINGS_HOME` naming it, and exits with the status of xlings; `--format json` writes the
  `mcpp.self.update` envelope. An mcpp another channel installed (Homebrew, Nix, PyPI, a system
  package, the release bundle's install script, a development build) is refused with
  `self-update-other-channel`, naming the channel and the steps to xlings; an mcpp with no xlings to
  update it is refused with `self-update-no-xlings` and the host's xlings installer (docs/25 §7,
  SPEC-010 §7).
- A command that refreshed the package index says once, on a terminal, that the provider's index
  offers a newer mcpp and that `mcpp self update` installs it: for an mcpp xlings installed and no
  project of xlings chose, at most once in seven days for one release, never under `CI`, `--quiet`
  or a machine-readable output, with no network access of its own. `[notices] update`
  (`mcpp self config --update-notice true|false`) and `MCPP_UPDATE_NOTICE=0|1` decide it
  (docs/25 §7).
- A platform package states which package a family's toolchain is for the rows it serves:
  `[[platform.payload]]` takes the keys of the engine's `[[toolchain.payload]]` table (`name`,
  `aliases`, `family`, `serves`, `hosts`, `frontend-dir`, `frontends`, `builds-for`, `family-version`),
  and a build that selects the platform asks its entries before the built-in ones. A distribution of a
  compiler reaches a target through a platform, without a new mcpp (SPEC-016 §5 v1.12, SPEC-013 §1;
  docs/35).

### Changed

- The linked libxlings is xlings 2026.12.20.1's: a package the registry installs with no version
  named, a range or `latest` is answered among the versions of the machine's architecture, and a
  program registered under a flavor (`gcc 16.1.0-musl`, `java 25.0.4-zulu`) is told from the
  unflavored line of its name (libxpkg 0.0.79, xpkg §4.4 and §7.2).

- The JSON mcpp reads from other programs and writes as text has one reader and one escaping,
  `mcpp.libs.json_fields` over `nlohmann.json`: xlings' events (one parse per line, the typed event every
  consumer reads), a test program's protocol, the test schedule, build records, a library's module
  manifest, and the escaping of the machine output, the SBOM, the xpkg payload and the plan's platform
  objects, where six field readers and five escapers had been written by hand. A generated manifest's
  strings are written by the TOML escaping `mcpp.libs.toml` already had.

- On Mach-O, the note of a program that loads a C++ dylib of its own (`build/cxx-runtime-identity`)
  no longer recommends `cxx_runtime = "host-coupled"`: that contract compiles against the
  toolchain's libc++ headers and links the system's libc++, so a program that uses what the system's
  libc++ lacks fails to link, and the SDK's headers do not build the toolchain's `std` module
  (measured with Xcode 16.4 and LLVM 23). The note says to keep such objects within one image and
  names host-coupled with that limit (docs/20; mcpp#1091).
- Every diagnostic that asks for a newer mcpp names `mcpp self update`: the index floor (`E0006`,
  its closing tip and `self doctor`), a `build.mcpp` directive or protocol this mcpp does not know,
  and a bundle of a newer format. The install layout no longer chooses between the install script's
  one-liner, an AUR helper and xlings.
- The supervisor of a split module compile runs its command as ninja runs a rule's: on Windows
  through CreateProcess, not `cmd.exe`, whose line ends at 8191 characters (a cross compile to
  `x86_64-linux-musl` from Windows reached 8965).
- mcpp builds as an ok image (`x86_64-openkal`, `aarch64-openkal`) from the same sources as the
  native program: every fact of the host (its system, the executable suffix, the list separator,
  the library names) is asked of `mcpplibs.os` when the program runs, and `src/native/` is gone.
  The facts a native Windows program reads from Win32 (code pages, long paths, the registry, the
  drives a user writes to) are the native build's; an image takes the fallback beside each, and
  `mcpp self doctor` says that long paths are not known to it. `--system` in an image says that it
  cannot set the creation mask (`home/creation-mask`).
- An engine that is an ok image starts its own steps through the build directory's link: the link
  is the runner, the image is beside it, and the runner's launch record (`mcpp.okrun`) names it,
  so a graph's commands are the same in both forms. Measured: the engine starts in 1.4 ms as an
  image and 1.1 ms natively (median of 30). `${mcpp.self}` is that link.
- mcpp's file locks are `mcpplibs.os`'s lock over the whole file on every target, so a native mcpp
  and an image exclude each other and both exclude earlier releases (`flock` on Linux and macOS,
  the first byte on Windows). On Linux this needs openkal-linux 0.28.2, whose lock over the whole
  file also takes `flock`.
- mcpp's module wrappers are the `mcpplibs.mwrap` collection's features (`libc`, `zlib`, `zstd`,
  `xz`) instead of the four archived per-library packages; `mcpplibs.cmdline` is 0.6.0 and
  `mcpplibs.os` 0.4.16. The openkal rows' default platform is `mcpplibs.openkal-platform@0.33.5`, the
  openkal 0.27 group that `mcpplibs.os` 0.4.16 is built over, with openkal-image 0.8.3 (okrun starts
  what a name's launch record states; the runner states `argv0`; the runner exists on Windows on
  ARM64), openkal-linux 0.28.2 (a lock over a whole file also takes `flock`) and openkal-windows
  0.24.2, and a package's launchers are built over that release of
  `mcpplibs.os`. mcpp is built from source by 2026.12.13.2 or later.
- docs/30 and the agent sheet write every `build.mcpp` with `import mcpp;` and `import std;`: no
  standard header and no hand-printed `mcpp:` line, as the chapter recommends (mcpp#1083).
- A dependency key that names another identity than the `path` or `git` manifest it reaches declares
  is refused with `[dependency-key-identity]` where the graph holds a second package of that name:
  `i18n = { path = "modules/i18n" }` over `xlings.i18n`, beside `luban.i18n`, took the package by the
  name the two bear and lost one of them at the link. The refusal names both identities and the key
  to write (SPEC-001 §5.4; mcpp#1088).
- A dependency whose source is immutable (an index version, a git commit) reaches its consumers'
  compiles as system headers, and so do the target side's layer suppliers: `-isystem` (`/external:I`
  with `/external:W0` for `cl.exe`) after every `-I`, so a consumer's `-Wall -Werror` no longer fails
  on a third-party header. Path dependencies and workspace members stay `-I`. A unit whose system
  headers include the project's own tree (a layer supplier read by path) records them in its depfile
  (`-MD`) and is compiled again when they change (SPEC-004 §9 item 25; mcpp#1095).
- The builtin registry is written by the libxlings mcpp links, in mcpp's own process: mcpp no
  longer acquires an xlings program, and its pinned version is replaced by a requirement table the
  linked library meets by construction. A call states the variables of the programs it starts
  (libxlings' `Call::variables`): an install hook reads `MCPP_*` (#613) and the run's `XLINGS_*`
  sources and limits as the out-of-process provider's program did. mcpp writes none of the
  provider's state files: the registry's indexes are recorded in `registry/.mcpp-registry.json`, a
  project's environment is declared in a generated `.mcpp/xlings.toml` with its state in
  `.mcpp/.xlings/`, and an earlier `.mcpp/.xlings.json` is removed once.
- The builtin registry's entry is the pinned okrun (`okrun@0.8.3`, a `[[default]]` of the built-in
  table): every name an environment of the registry provides is a link to okrun with a launch record
  beside it, and the registry holds no xlings program. A registry an earlier mcpp made takes the
  entry on its first run: okrun is installed, the names follow it, and `registry/bin/xlings` is
  removed. A made registry is brought to config.toml's statement when the statement changes, not on
  every run, so a build no longer waits for an install in the same home to state an unchanged list.
  2026.12.13.2 shares such a home; an mcpp before 2026.10.16.1 does not: the xlings it ships answers
  from the home's record and installs nothing, its build fails with `xpkg payload missing`, and a
  payload without a top-level `bin`, `lib` or `include` is removed (docs/25).
- A release is mcpp's ok images in two forms, packed on one Linux machine: the openkal bundle
  `mcpp-<version>-openkal-bundle.tar.gz` (the images of x86_64 and aarch64, the runner of Linux and
  macOS on both architectures and of Windows on x86_64, and the launchers), also under the
  versionless name `mcpp-openkal-bundle.tar.gz`, and the okb `mcpp-<version>.okb`. The per-platform
  archives are no longer published. The candidate is installed and run on those five hosts before
  the release is created. `install.sh` installs the bundle (and an earlier version's archive), also
  on Intel Macs; Homebrew, the AUR `mcpp-bin`, Nix and PyPI install it, the wheels cut one per host;
  the xim index's entry is the okb, which the client starts with its runner. `mcpp-release.json` is
  schema 2: each asset has a `form`, and the bundle lists the hosts it has a runner for and the
  architectures it has an image of (docs/92).

### Deprecated

- `path-dependency-by-name`: a bare dependency key whose `path` or `git` manifest declares a namespace
  other than the default one (`fw = { path = "../fw" }` over `huxdemo.fw`) is warned where the manifest
  can be edited, with the key to write, `huxdemo.fw = { path = "../fw" }`; it is removed from 2027.3
  (docs/51).
- `config-xlings-binary` and `vendored-xlings-env`: `[xlings] binary` in config.toml and
  `MCPP_VENDORED_XLINGS` are ignored with a warning, naming `[xlings] provider = "xlings"` with its
  home; they are removed from 2027.3 (docs/51).

### Fixed

- On Windows, a build in a reused xlings home registers the roots of the payloads it names. The
  home was kept as xlings names it (`C:\Users\...\.xlings`) and the graph named the toolchain with
  `/`, so the store was not found in the graph and no root was registered; the store is now found
  as Windows compares names (`\` and `/` alike, letters without regard to case).
- A compiler unit's records name its output by its size and its modification time in nanoseconds
  since 1970, in place of the standard library's file clock, whose epoch and ticks differ between
  libstdc++, libc++ and MSVC. Records the release form (libc++) wrote were read by an engine built
  with libstdc++ as other files, and the recovery of the run withdrew every output of a successful
  build. A unit an interrupted build of an earlier release left certified is compiled again.
- The unit cache keeps a module's BMI only once the bytes its importers read are decided. A
  relocated compile writes its BMI at a place of its own and the split schedule publishes it
  later, keeping the previous BMI when the two are equivalent; a compile that ended first kept the
  previous BMI under its own manifest, and every later build served that entry failed with
  `CRC mismatch`. Such a BMI is now not kept, and a hit placed beside a published BMI does not name
  its producer: an importer names that BMI by its bytes.
- `mcpp pack --pkg-format polyglot` over legs of two architectures with `--systems all` leads the file with
  x86_64's Windows program, which Windows 11 on ARM64 runs translated, and reports `windows-aarch64` as not
  covered, naming `--pkg-format single-file` for it; with openkal-platform 0.33.5's Windows ARM64 runner
  the pack had been refused as holding two Windows programs (SPEC-014 §5.3 v2.12).
- A GCC named by `path:` for `aarch64-windows-gnu` is built with: a row's pin is a capability only when the
  providers that serve the row pair with one family between them, and this row's pair with llvm and gcc.
  Where no provider of the target is available, the selection takes the first that pairs with the declared
  family: it took `mingw-llvm`, and the GCC was refused for lacking that provider's C library.
- A `[features]` `forward` token that is not `<dependency>/<feature>` is refused at load, naming the feature:
  it was dropped without a diagnostic, and the dependency's feature stayed off. Chapter 06 states `forward`,
  its difference from `implies`, and its use with `[feature-deps]`.
- A message of several lines from xlings is written as its lines: its line breaks were read as the
  letter `n` (`synced 0 seconds agon  xim's snapshot was published …`).
- A build program over a paired system is told its sysroot: `MCPP_TOOLCHAIN_SYSROOT`
  (`mcpp::toolchain_sysroot()`) is the `--sysroot` mcpp gives its own compiler, the MinGW-w64 base of
  `aarch64-windows-gnu` and `x86_64-windows-gnu` under llvm included, where it was empty. A program that
  asks whether that base carries what it would otherwise supply (openkal-windows' import libraries)
  reads the answer there; okrun cross-built for `aarch64-windows-gnu` lacked 37 names before.
- A test archive whose tests carry two files of one name in different case (`LICENSE.txt` beside
  `LICENSE.TXT`, as the mwrap collection's notices do) keeps both, under the rule the archive's reader
  compares names by: the reader refused the archive as holding one file twice. The reader of a test
  archive refuses two names that differ in case alone only where the file system it unpacks into
  holds them as one, so an archive an earlier release wrote runs on Linux; a package is refused
  for them on every system, as before.
- The released form, an ok image, reuses a machine's xlings: who owns its home is asked of the system
  (`mcpplibs.os` 0.4.16), where the image answered "not known" for every directory and the home was
  refused as one whose owner cannot be read; a `[xlings] upstream` was refused the same way.
- A toolchain release installed beside another release of its package that serves the binding group
  is installed, its programs left to `xlings use`: a program only the new release ships (MinGW GCC
  16.2.0's `pccritic.exe` beside 16.1.0) was asked to be in effect, and the install failed with
  `<program> has no version in effect` (libxlings of xlings 2026.12.19.1, openxlings/xlings#781).
- `[xlings] subos = { path = "/etc/xlings.toml" }` is refused on Windows as on the other hosts: a path
  with a root directory and no drive left the project there.
- `mcpp pack --pkg-format okb -o <file>` (any provider's format) writes its one product to `<file>`:
  the product stayed in `target/dist/` and nothing was written where `-o` pointed, and with
  `-o <name>.okb` the tree was staged at the output's own path, which okld then could not write; the
  tree is now staged as `<name>`. A format that writes several products refuses `-o <file>` and names
  `-o <directory>/`.
- The build directory's link to a native engine on Windows carries the libraries beside the engine:
  a graph whose steps start the link failed with 0xC0000135 where the engine's own C++ runtime sat
  beside it and the system held none.
- `mcpp fetch --from <bundle>` on a new home makes mcpp's registry from the bundle's index snapshots:
  the default environment binds to the runtime the snapshots name. Made at the first adoption
  instead, its runtime was the built-in one where there was no network, which the bundle does not
  carry, and online the index artifacts were fetched although the run was offline (xlings
  `home_create_bundle`; an offline index sync fetches no artifact).
- The builtin registry is made when an operation first needs it, not when the configuration is
  read: making it fetches the index, so `mcpp self config --mirror` on a new home went to the
  network for as long as it answered, and an offline `mcpp self init` fetched it through a proxy.
  Until it is made, the indexes, the mirror and the upstreams mcpp states are its record
  (`registry/.mcpp-registry.json`), and the registry is made with them; an offline run makes none,
  and a run that makes one offline states the unreachable network to it.
- `mcpp fetch --from <dir> --offline` into a new home installs again: the index snapshots the
  bundle carries are read by the install that follows in the same run.
- A version the index does not have reaches the refresh policy again: xlings 2026.12.17.1 states it
  only as a `diagnostic` record (`xvm.constraint_unsatisfied`), whose call ends with `E_INTERNAL`, so
  the miss was taken for a failure of the provider and the index was neither refreshed nor said to
  predate the version. Such a record is the interface's `E_NOT_FOUND` on either transport, and the
  linked library's observer hears it as the interface writes it.
- A test archive carries two files a test reads above its own directory under one name: the first
  beside the test, as a shared library must be, the second under its path below the test's
  directory; `mcpp test --archive` refused the archive (`LICENSE.txt is in the archive twice`).
- `[workspace.build]` is read by `[build]`'s own reader: `cxx_runtime = { default, tests, shared }`
  reaches every member (it was read as absent, and a member linking a shared library over a
  provider C++ runtime was refused as if nothing were written), and the published member states
  it. A key of `[build]` or `[workspace.build]` written with a value of the wrong type is a load
  error, not a key read as absent (mcpp#1091).
- A branch of a git repository is one commit in a resolution: the lock's commit of any package of
  that branch, else the commit the first package read from the remote, for every package of it. A
  lock written by a selection (`-p`) held one package of a repository; after the branch moved, a
  second package of it was resolved at the new tip, and a path edge inside its checkout was refused
  as a second source of the first. `mcpp update <package>` drops the entries of the package's branch
  together, so the branch advances for all of them (SPEC-001 §5.6; mcpp#1089).
- A package read from an index archive is that archive's member at a relative path, whichever copy
  it was read from: two entries of one repository name one archive and each is unpacked apart, and
  a path edge between two members reached two directories, reported as a source override per
  member. A request by version and a path edge inside the archive name one package when the entry
  of that version is the same archive (SPEC-001 §5.6; mcpp#1098).
- A member of a workspace reached by `path` from a project outside the workspace, or from a member's
  build program, inherits from its own workspace: the nearest one above it whose `members` list it,
  within its checkout or archive when it lies in one. Its `x.workspace = true` entries were refused
  there, because only the workspace planning the build was asked (SPEC-004 §9 item 1; mcpp#1099).
- A package whose build program writes sources is one instance per directory its program ran in:
  two selections, or two values of a variable the program names, that gave it two directories wrote
  one BMI path from two places, and an importer compiled under the other selection then failed with
  `CRC mismatch`. The program's directory is part of the instance digest (SPEC-004 §9 item 17;
  mcpp#1101).
- A package of a project's own index is installed through the project's environment, and so are its
  run-time dependencies; that environment's library view now follows the machine's on the run-time
  search the link writes and the validation reads. A library such as `libGL.so.1` was reported
  unreachable 72 times (an error under `--strict`) and was not found when the program ran
  (docs/25; mcpp#1081).
- A descriptor added, edited or removed in a project's own path index is seen by the next build: the
  fast path compares the index's files with the graph as it compares the sources, and the plan made
  before the edit is no longer replayed.
- A graph-supplied C++ runtime on a PE row of the MSVC ABI no longer compiles with
  `-fdwarf-exceptions` and `-femulated-tls`: clang refused the first for `x86_64-pc-windows-msvc`, and
  the MSVC runtime defines no `__emutls_get_address`. The two flags are the MinGW-style PE rows' only
  (mcpp#1100).
- A host that executes the artifact's architecture (`windows-x86_64` executes `i686`) runs it through
  the platform's runner for that architecture only where the runner's `hosts` state
  `<system>-<arch>`; an i686 image leg on x86_64 Windows over a platform whose runner exists for
  `linux-i686` alone is built, not run, as before 2026.11.22.1, instead of failing the leg. A carrier
  that cannot be built names the runner's stated hosts before the unbuilt row (mcpp#1085).
- A program mcpp's image starts for `mcpp run` holds the terminal's foreground and ends with mcpp on
  Ctrl-C or a termination of mcpp, on macOS as on Linux and Windows: `mcpplibs.os` 0.4.15 gives the
  program's unit the foreground and passes the request on where the kernel binds no lifetime
  (launchers build on it as well), and mcpp's own watcher no longer ends mcpp before the request
  reaches the program.

## [2026.12.18.1] - 2026-12-18

### Added

- `mcpp pack <library> --pkg-format <name>` hands a library package's staged tree (including
  `mcpp-package.json`, its interface, headers, per-triple libraries, `share/licenses/<package>/`
  license files, root release files and sibling stage manifest) to a package format provider in a
  second pass, as a program's pack does. The package declaring the format submits a
  `role = "artifact"` action consuming `${mcpp.stage_dir}`; its terminal outputs are reported as
  the package, `-o <directory>/` copies them after verifying they exist, and `--message-format json`
  lists every artifact with the resolved format (the command line's `--pkg-format` or `[pack]
  format`, never a CLI-only default). A `--pkg-format` list, `single-file` and `polyglot` remain
  refused for a library target; a provided format is refused for a multi-leg library before
  compilation, naming `--target <triple> --pkg-format <name>` or a built-in container, while the
  known format set is the union over every leg's graph.
- A library package stages its own `[package] license_files` (or the default set) under
  `share/licenses/<package>/`, as SPEC-014 §4.5.1 states, instead of leaving the default license
  names at the tree root; `README`/`README.md` and `[pack] include` files stay at the root. The
  library stage manifest records `closure = not-walked` with the reason that a library tree is
  assembled rather than resolved, and a pack clears both the stale staging tree and its sibling
  manifest first.
- A library declares mutually exclusive feature groups with `[feature-mutex-groups.<group>]`
  (and gated groups with `[feature-mutex-groups.<gate>.<group>]`), specifying `members` and
  optionally `default` or `required = true` (mutually exclusive). Target rows override `default`
  only via `[target.<selector>.feature-mutex-groups.*]`. A single consumer request cleanly replaces
  `default` without pulling unused `[feature-deps]`; `default-features = false` suppresses only
  `[features] default` and not active group defaults. Conflicting requests are refused with
  `feature-mutex-group-conflict` and a grouped table plus override fix line. The root, a selected
  workspace member, or `[workspace.dependencies]` arbitrates via `override = true` with
  `features = [...]` (or root-only `[decisions."<pkg>"]` for deep transitive packages, warning or
  failing under `--strict` when `<pkg>` is absent from the target graph or declares no mutex
  groups), with separate resolution for target and build-program instances and coverage for
  platform and capability-default packages. Relative `path` values in root `override = true`
  declarations are anchored to their declaring manifest directory, and same-source root overrides
  with distinct `features` are retained for decision conflict detection (SPEC-004 §8.3, §12 item 3;
  mcpp#1071). `mcpp why features` and `mcpp why features --format json` report group states,
  sources, and structured refusal details.

### Changed

- Library dispatch shares one implementation with program dispatch: artifact identity, output
  validation and terminal/intermediate classification, `-o <directory>/` copying and path-shortened
  reporting have one rule for both. A multi-leg library pack still refuses a provided format,
  because a provider consumes one single-architecture staged tree.

### Fixed

- The compiler's scan of a unit whose import stands in a preprocessor condition is the compile's,
  target included: for a cross target (`aarch64-openkal`) its words were read for the host's target
  and refused (`unsupported option '-ffixed-x18'`), which stopped a cross build of any package that
  imports the `mcpplibs.mwrap` collection's umbrella module.
- A pack refused before it writes its products no longer creates the `-o <directory>/`
  directory; the directory is created when the first product is written (SPEC-014 §6).
- A build program that names a variable of the environment contract (`MCPP_TARGET`,
  `MCPP_KERNEL_ABI*`) with `rerun-if-env-changed` no longer splits its package's home output
  directory by the caller's own value of that variable. The contract's value is already part of the
  re-run key, so the name is not recorded, and a second project is served from the first one's
  directory and package cache. `mcpplibs.openkal` from 0.27.1 names these variables; the cache
  invariants and a build-program graph count in the test suite failed against the live index.
- The path of an output a build program adds to `sources` with `generated` is written as `<out>/...`
  in the package's cache key, as the include directories already are, so the key does not carry the
  home's location (SPEC-004 §9 item 18).

## [2026.12.13.2] - 2026-12-13

### Fixed

- A project described (`mcpp emit build-database`, what an editor asks offline) plans its build programs
  in a directory under the cache that has no lock; a git branch a build program's library reaches was then
  resolved again --- refused offline for want of `git ls-remote`, or taken at the branch's new tip. The
  build programs' plan now reads the project's lock beneath its own, so the description uses the commit
  the build used. Measured in mcpp-plugins' editor lane, whose rules reach `mcpplibs.os` by branch.

## [2026.12.13.1] - 2026-12-13

### Added

- `[package] observes = ["mcpp:kernel-abi"]`: the package's build program is told what provides the
  kernel-abi layer, with nothing required of it. A specification that describes the build it is part
  of (openkal's `openkal.buildinfo`) is also built alone, where `requires` would refuse the build. An
  entry other than `mcpp:kernel-abi` (an implementation name, another layer) is refused where the
  manifest is read.
- `MCPP_KERNEL_ABI` (`mcpp::kernel_abi()`) and `MCPP_KERNEL_ABI_PROVIDER`
  (`mcpp::kernel_abi_provider()`): for a package that requires or observes the layer, the
  implementation it resolved to (`openkal`) and the package that supplies it (`openkal-linux@0.28.0`),
  beside `MCPP_KERNEL_ABI_INTERFACES`. The three are part of the build program's re-run key: a change of
  the implementation re-runs the programs of exactly the packages that require or observe the layer.

### Changed

- What a build program is told of the kernel-abi layer is computed in its own unit
  (`src/build/prepare/kernel_abi.cpp`).

## [2026.12.12.1] - 2026-12-12

### Changed

- `mcpp emit xpkg` registers a tree of images by its file and format, `xvm.add("<name>", { file =
  "lib/${arch}/<name>.oke", format = "ok" })` (xpkg 0.0.70): the host's format table starts it, so
  the entry names no runner in `deps` and registers no launcher under `bin/`. An index that publishes
  such entries raises its `requires.xlings.min` to the first xlings that reads `format`.
- `-j4`, `-vj4`, `-j N` and `--jobs=N` are read by the command-line parser (mcpplibs.cmdline 0.5.0),
  as POSIX does for short options written together; `MCPP_JOBS` comes from the parsed `jobs` option of
  whichever command took it, and the pre-scan no longer splits the word itself.
- On an ELF link, the run-time search directories packages publish (`runtime_search_dirs`, and
  the `library_dirs` that maps to it) follow the artifact's own directory (`$ORIGIN`) in `DT_RPATH`
  instead of preceding it, and still precede the SubOS library view. A farm that carries a SONAME
  a dependency was built beside the program with (compat.glx-runtime's `libX11.so.6`, filled from
  `xim:libX11`, against the `libX11` a GLFW or imgui program links from compat.x11) no longer
  answers the loader with another file than the one the link read, which `[runtime-closure]`
  refused (SPEC-004; mcpp#537).

### Fixed

- A host tool of a package the platform's version group names (`[platform.tools]`, a build
  dependency's `tools`) is built under that group, as the target's graph is, and the group is part
  of the tool's store key. The tool's sub-build resolved its requests alone, so a member's patch
  released after the group entered a tool of an earlier group: once openkal 0.26.3 was published,
  `okld` of openkal-platform 0.32.4 (and of the default platform of 2026.12.9.1, 0.32.3) built over it and failed,
  and every ok image of those groups failed on a machine without the tool in its store
  (SPEC-013 §7.5).

## [2026.12.9.1] - 2026-12-09

### Added

- A library declares an assignable macro with `[defines.<MACRO>]` (`type` is `integer`, `string`,
  or `enum`; `default` is required; an integer may state `suffix`, `min`, and `max`; `scope` is
  `interface` or `private`). A dependency edge sets it with `defines = { MACRO = value }`. One build
  compiles the library once. Equality is the only merge: the root, a selected member, and
  `[workspace.dependencies]` decide, other edges request, and two decisions or two unresolved
  requests are refused (`define-decision`, `define-conflict`). `mcpp why defines` prints the resolved
  word. A `defines` table on a `[build-dependencies]` edge takes no part and is reported
  (SPEC-004 §8.2; mcpp#1066).

### Changed

- The PATH suffix a build program inherits, including that suffix on the PATH line inside
  `MCPP_TOOL_ENV`, is not part of the home output directory. A variable the program names with
  `rerun-if-env-changed` is. The first such run stays in the unnamed directory; the next run of the
  same value uses the directory that includes the name, and no later build marks the unnamed one
  used, so the cache collects it (SPEC-004 §9 item 18; mcpp#1065).

## [2026.12.7.2] - 2026-12-07

### Fixed

- `mcpp.lock` holds no absolute path for a patch. A patch that a project's manifest names relative
  to itself is written as the way from the directory of the lock (`../../patches/p.patch`), a patch
  that an index or git dependency's own manifest declares by its file name, and a patch that a
  project's manifest names by an absolute path by its way when it lies inside the lock's directory
  and by its file name otherwise, with the note `machine-path-in-manifest` once for the manifest
  that names a path of one machine. Before, a patch outside the lock's directory was written by an
  absolute path, so a lock committed from one machine named directories of that machine, the bill
  of materials carried them, and the same tree gave two locks on two machines. The path is not part
  of a variant's identity, so `--locked` is unchanged, and a lock written before is rewritten once
  (SPEC-020 §10; mcpp#1063).

### Changed

- The path module gives a fifth use of a path, the document path: the way from the directory a
  file is written in to the path it names, by names alone, with `/` on every host (`document`).
  SPEC-020 §2.3 now separates the records of a machine, which hold addresses, from the documents a
  project carries (SPEC-020 §10).
- `ci-fresh-install` starts its install matrix when the package index serves the newest release,
  not after a wait of 20 minutes that began when the release workflow ended. The `gate` job asks
  `.github/tools/index_serves.py`, which reads what clients read (the pointer
  `xim-index-pointers.json` of `xlings-res/xim-index`, the artifact it names and its sha256) and
  requires the version in each platform table of the recipe; the run that finds the index behind
  ends green with a notice, the hourly run asks again, and a release not served for six hours, or a
  channel the script cannot read, fails. The result of the matrix is recorded as the commit status
  `ci-fresh-install` on the commit of the release's tag, which is also what ends the hourly runs. A
  manual run runs the matrix as before; `-f mode=auto` decides as the hourly run does. The wait it
  replaces ended in its timeout after every release, since it read a release asset that no longer
  tracks the index.
- The `latest` job of `ci-bootstrap` builds the newest release only when the index serves it, so
  that a main branch built before the index is published is not red.
- The GitCode leg of the release mirror is one gitany plan (`gitany mirror`): the release is
  ensured, each asset is uploaded and read back against its sha256, and the leg ends with an
  anonymous `--verify` of the same plan. The vendored `.github/tools/gtc` is removed;
  `MIRROR_HOSTS=gitcode` replaces `gtc`, `GITCODE_DST` and `MIRROR_LEG_DEADLINE_GITCODE` replace
  `GTC_DST` and `MIRROR_LEG_DEADLINE_GTC`, and the account is `GITANY_TOKEN_GITCODE` in CI and
  `MIRROR_GITCODE_ACCOUNT` locally. The release workflow installs the gitany it names
  (`GITANY_VERSION`) with the xlings this repository pins.

## [2026.12.7.1] - 2026-12-07

### Changed

- A path the user, the environment or the system gives is kept in the spelling it was given: an
  address is made absolute and lexically normal, and no link or drive alias along it is resolved.
  Whether two paths are one object is answered by their spellings, then by their spellings with
  every link followed, then by the identity the system reads for the deepest part that exists
  (mcpplibs.os); a question whose identity cannot be read is decided by the spellings and reported
  once as a degradation (`path`). A path's physical spelling appears in diagnostics only, and a CI
  check holds every other resolution of a path to its canonical form at zero (SPEC-020).
- The working directory of a compiler run and its lock are opened by the given spelling, and a
  compiler registration publishes its endpoint and transport record under the runtime directory as
  the system reports it; before, both were resolved to physical paths, which a process granted
  only the given spelling cannot open (mcpp#1048, mcpp#1049).
- The linker of a clang toolchain named by path is one fact, decided once: `tools.ld`, else the
  tree's lld of the link's flavour, named by its address. It reaches the driver in the form each
  link route reads: `--ld-path` for ELF, Mach-O and MinGW, an absolute `-fuse-ld` for wasm, and
  `-B<directory> -fuse-ld=<name>` on the MSVC ABI, where `--ld-path` was reported unused and a
  stated linker took no part in the link. On the MSVC ABI a stated linker named `link` or `lld` is
  refused, since the driver finds those names by its own rules (SPEC-006 §3.12; mcpp#1050,
  mcpp#1053).
- Every clang driver mcpp starts, for a compile, a link or a probe, is given
  `-no-canonical-prefixes`: it derives its installation, resource and program directories from
  the path it was started by. A tree of links finds its resource directory and programs in itself,
  not in the tree its links lead to. A project built with clang compiles once more after the
  upgrade, its std module included (SPEC-020 §9).
- The roots of a build are one table: the `trim_paths` prefix map and the link's hermetic check
  read it, and the check allows every store of the home, as the map names them (SPEC-020 §8).
- `--verbose` applies to every build a command runs: `mcpp test --verbose` prints its compile
  commands, as `mcpp build --verbose` and `mcpp pack --verbose` do. A build program's inner build
  prints them only under `MCPP_TOOL_BUILD_VERBOSE` (docs/09).

### Added

- On the MSVC ABI, `-nostdlib` in `[build] ldflags` is noted once (`build/msvc-nostdlib`): it drops
  the driver's `-defaultlib:` words, and each object still names the default libraries of the CRT
  model. A program without the CRT also states `-fms-omit-default-lib` (clang) or `/Zl` (cl) in its
  compile flags; the build is otherwise unchanged (mcpp#1051).

### Fixed

- `mcpp pack --verbose` forwards verbosity to every pack-owned build, including
  library packages, additional legs and distribution-format builds (mcpp#1052).
  Builds without `--verbose` retain their normal output.
- The link's hermetic check compares its allowed directories by path components; before, a
  directory whose name extended an allowed one (`store2` beside `store`) was taken as inside it.

## [2026.12.6.2] - 2026-12-06

### Changed

- On a terminal, a closing `tip:` stands one blank line below a block of results (a report, a
  list, a card), and a tip is one short sentence: `mcpp info <name> shows a package; mcpp add
  <name> adds it` after `search`; the table a package goes to is the line `add` prints, the rows
  `--fetch` adds are the card's (SPEC-012 §3.1).
- `mcpp remove` names the package's full identity, as `add` does (`Removed mcpplibs.cmdline from
  [dependencies]`). `toolchain list` sizes its columns by their widest cell, so a long target or
  toolchain no longer runs into the next column, and writes `-` for a row with no toolchain; the
  `info` card cuts a row at a terminal's edge with `...`, as `search` does.
- openkal-platform 0.32.3 is the default platform of the openkal rows: the openkal 0.26.2 family
  (`openkal.secret`), openkal-image 0.7.4 and openkal-musl 0.30.6. mcpplibs.os 0.4.10 asks for that
  family (openkal-linux 0.27.4, openkal-macos 0.24.3, openkal-windows 0.23.3), which 0.32.1's version
  group refused (`openkal-windows is requested as '>=0.23.3, <0.24.0' by mcpplibs.os@0.4.10`).

### Fixed

- On Linux, a text over 256 bytes whose reader is gone (`mcpp --help | head -1`, a sheet, a JSON
  envelope, `--protocol-version`, a generated file's text) ends mcpp by SIGPIPE, 141 to a shell, as a
  closed reader ends a shorter one; before, mcpp ended in `std::terminate` with
  `terminate called after throwing an instance of 'std::system_error'`. libstdc++ 16's `std::print`
  on musl writes its buffer again after a refused write; mcpp writes a whole result in one write,
  and mcpplibs.cmdline 0.4.1 writes the help, the sheets and a completion so. `--help` reached it in
  2026.12.6.1, the others before (mcpp#1027).
- A root's `override = true` of a package the platform's version group lists is the project's
  choice throughout: every request of the package, a dependency's too, takes it, and the check
  after the walk accepts the version it chose; the group's version is named once in the warning.
  A member a build selects is the root of its build, so its overrides answer the graph's requests;
  two declarations that override one package differently are refused naming both. Before, the
  warning announced the override and a dependency's request, or the check after the walk, refused
  it (mcpp#1045; SPEC-013 §7.5, SPEC-004 §12).

## [2026.12.6.1] - 2026-12-06

### Added

- `[package] agent_skill_doc` states the usage of a package its author writes for agents: a path,
  printed whole, or `{ path = "...", lines = N }`; without it, the first 100 lines of the
  package's `README.md`. `mcpp info <package> --agent-skill-doc` prints it under a header that
  names the package, the file and the lines, fetching the one payload when the home does not hold
  it; `--lines <n|all>` changes the count; offline it prints a version the home holds, named, and
  exits 5 when there is none. A descriptor states the same key in its `mcpp` segment. `mcpp
  publish` refuses a stated file the package does not carry or HEAD does not track
  (`agent-skill-doc-unpublished`) and warns of one over 300 lines (SPEC-004 §15, docs/04).
- `mcpp info` is a card graded by what the home holds: the descriptor's rows always (versions,
  systems, license, repository, index, the `add` line); the manifest's kind, features,
  dependencies and build dependencies; once the payload is in the home, the modules its sources
  declare, its templates and its sheet. `--fetch` downloads the one package, no dependency and no
  build; the last line says what it adds. Inside a project the version shown is the locked one.
  The `mcpp.info` envelope gains `identity`, `kind`, `manifest`, `modules`, `dependencies`,
  `buildDependencies`, `templates` and `agentSkillDoc` (docs/50).
- `mcpp add xim:<name>[@<version>]` writes a tool or a runtime into `[xlings.workspace]`, with
  `--when <build|run|dev>`; `mcpp remove xim:<name>` takes it out. `mcpp add` without a version
  writes the newest version the index publishes for this system, exactly; `<name>@` without one
  is a usage error. `mcpp info` and `mcpp search` accept a provider's package.
- `mcpp search` lists libraries and tools in two sections, each by relevance, one line a package
  with the name `mcpp add` takes; the `mcpp.search` envelope gains `identity` and `kind`.
- Each command's help shows examples, related commands and the line of its sheet; the root sheet's
  index lists the forms answered at run time (mcpplibs.cmdline 0.4.0).
- A source whose private module fragment imports a module that imports its own builds: the two
  units of a split source have the edges of their own imports (SPEC-019 §5 item 9).

### Changed

- `mcpp --help` is an index in five sections by what a command acts on (Project, Packages,
  Inspect, Distribute, Machine), one short line each; rarely used commands and options are under
  `--help --all`. On a terminal the help and the reports are styled and wrapped to its width; in
  a pipe the text is the same without escapes (SPEC-012 §3.1).
- `self config`, `self env`, `self doctor`, `toolchain list` and the `info` card are reports of
  one layout: section headings and aligned rows, asides in parentheses.
- `mcpp new` reports one line, `Created ... at ./<dir> (git repository, branch main)`, then a
  `tip:` with the next command. The repository's initial branch is `init.defaultBranch` of the
  git configuration, else `main` (before: git's default, `master`).
- `mcpp clean` says what it removed and its size, or `Removed nothing: target/ does not exist`.
- `mcpp add`, `remove` and `update` report their result in one line
  (`Added mcpplibs.cmdline 0.4.0 to [dependencies]`, `Removed foo from [dependencies]`,
  `Updated foo in mcpp.lock`); where a package's template came from is the verbose output of
  `mcpp new`.
- `mcpp add` writes the canonical form of a package beside a package of its namespace: the shorter
  key quoted, the longer ones dotted, an existing shorter key quoted when a longer one joins it.
- The bundled xlings is 2026.12.5.3 (protocol 1.20).
- `search`, `info`, and `add` taking the newest version refresh a stale index, or read the local
  one and say how old it is (SPEC-010 §5).
- The sheets of `add`, `search`, `info`, `build`, `run`, `test`, `new`, `clean` and `remove`
  state the two kinds of package and the project environment; the root sheet states the order in
  which a library is chosen, with `mcpplibs.mwrap` for an established C or C++ library.

### Fixed

- A manifest that defines a key twice, writes a dotted key or a header into an inline table, or
  makes one key both a value and a table is refused with both keys and both lines; before, the
  later definition replaced the earlier one or was merged into the table. A dependency key that is
  a value and the prefix of another is reported once, with the line that quotes it
  (mcpp#1043). `mcpp.lock` is read with the later definition taking effect; so are `config.toml`
  and the system configuration, with a warning that names both lines, since a table appended to
  the default file (`[index] auto_refresh = false`) is such a file.
- `mcpp info` accepts the name `mcpp search` prints, and `mcpp add` no longer writes a provider's
  package into `[dependencies]`.
- The install failure no longer attributes a failure to the resolution gap of two project indices,
  which the bundled xlings closed (xlings#374).

## [2026.12.4.1] - 2026-12-05

### Added

- `--agent-skill-doc` at every level of the command tree prints how to use mcpp: the root sheet
  (the architecture, the command a task needs, the project conventions, reading a message, what to
  do when mcpp itself is wrong -- analyse, reduce, work around, report with the user's consent,
  fix -- and how to contribute) with an index of the commands' sheets, and each command's sheet
  (when to use it, examples, what it reads, writes and downloads, its refusals with their
  remedies, what it may wait for), which ends with the commands related to it. The sheets live in
  `docs/mcpp-skills/` and are rendered into the binary when it is built; the answer needs no
  project, no home and no network. Tests parse every example of a sheet by the command tree and
  check that every related command is a visible one.
- `mcpp info <package>` shows one package of the indices: its identity, description, versions and
  the systems each serves, its features, the version the project states and the one it locked,
  and the `mcpp add` line that adds it; `--format json` prints the `mcpp.info` envelope
  (docs/50).
- `mcpp help <command>` is `mcpp <command> --help`.
- A usage error asked for JSON (`--format json`, `--message-format json`) is also a `mcpp.usage`
  envelope on standard output: one diagnostic with a `MCPP_USAGE_*` code and the closest declared
  names in `suggestions` (docs/50 §3).
- `mcpp explain` answers every reason token a refusal can carry, the `MCPP_*` codes of JSON
  diagnostics and the `E` codes, each with its remedy, from one registry; an unknown code is
  answered with the closest codes. Three reason tokens: `lock-wait-exceeded`,
  `lock-unavailable`, `vcs-unavailable`.

- `--lock-wait <duration>` (also `MCPP_LOCK_WAIT`, `[build] lock_wait` in `mcpp.toml` and in
  `config.toml`; the project's is the build's root's, the selected member's in a workspace, as
  every configuration key's) bounds every wait for a lock another run holds; past it the run is
  refused with `[lock-wait-exceeded]`, naming the holder. A wait is reported after 300 ms and
  then at 10 s, 30 s, 60 s and each minute, with the resource, the lock file and the last
  recorded holder, as a `waiting` event under `--message-format json`. A file the system cannot
  lock is refused at once with `[lock-unavailable]`, the system's reason and a remedy
  (SPEC-011).
- `mcpp new` makes the new project a git repository with nothing committed. `--vcs git|none`
  and `config.toml` `[new] vcs` state it; inside another git work tree or project, no repository
  is made unless one is stated. Without git the project is made and the missing repository
  reported, or refused with `[vcs-unavailable]` when `--vcs git` asked for one.
- A platform of a descriptor's `xpm` table that refers to another — `macosx = { ref = "linux" }`, or
  `inherits = "linux"` (xpackage V1) — holds the versions it does not state itself and that
  platform's `deps` when it states none, as the installer reads it; versions every platform shares
  are written once. `mcpp xpkg parse` refuses a reference to a platform the table has no block for
  and a chain of references that returns to itself (SPEC-001 §10.5).
- CPS (Common Package Specification 0.15.0) at mcpp's boundary; mcpp's model is unchanged and a
  package read through CPS is not a node of the dependency graph (docs/14). `mcpp pack` writes,
  beside each leg's `.pc`, `lib/<triple>/cps/<identity>/<identity>.cps` from the same facts: one
  component named after the package, the header interface, the `-l` words as `link_libraries`, the
  dependencies as requirements, the leg's platform and `x_mcpp_abi`; CMake 4.3 and later finds it
  with the leg's directory as a prefix. `[pack] descriptions` (default `["pkg-config", "cps"]`)
  selects the descriptions written. The index entry of `mcpp emit xpkg --package` gives the `.cps`
  its absolute prefix and declares it into the environment's `usr/lib/cps/` with the index's
  `relocate_cps` and `declare_cps`. A build program's `mcpp::cps_package` (protocol 22) declares a
  package another build system installed: the engine finds its `.cps` in the prefixes, matches its
  platform and version, closes the components over their requirements under the configuration the
  profile prefers, and applies them as `include-dir`, `cflag`, `cxxflag`, `link-flag`,
  `runtime-search-dir` and `rerun-if-changed`. Reason tokens `cps-no-matching-package`,
  `cps-components-unstated`, `cps-component-not-found`, `cps-description-invalid`; notes
  `cps/modules-not-imported`, `cps/component-not-linked` (SPEC-007 R2.5, SPEC-014 §8.1).

### Changed

- xlings 2026.12.5.2 is the pinned provider, and the handshake requires its `step_outcomes` and
  `hook_notices` features (protocol 1.20); the index's snapshots from 3618c31f require it, and an
  earlier provider stays on the snapshot before them. A package the provider refuses on this
  machine fails its install with the provider's reason and is not retried; before, a target with
  no artifact for the machine was answered with the advice for a damaged archive and retried.
  What a package's install hooks say to the user is stated after the install as
  `note: <package>: <text> (its <hook> hook)`, at most eight lines a package; it was lost. The
  recipe a payload keeps is read in the layout this provider writes, `.xpkg/pkgs/<dir>/<name>.lua`,
  as the earlier `.xpkg.lua` is, so a toolchain it installed still declares its kernel headers and
  binutils. The SubOS linker wrapper the index's binutils carries honours the
  `XLINGS_SUBOS_LD_PATHS=0` mcpp states (openxlings/xlings#742, #752, #721, #540).
- A new home's mirror is chosen where the home is made: `CN` (GitCode) where the time zone is
  mainland China's, `GLOBAL` (GitHub) elsewhere; where the zone states no place (`UTC`), the
  locale's region decides. The first network check of the home replaces the choice when its region
  is not reached and the other is. The value is written as `CN` or `GLOBAL`, never `auto`, which
  the provider reads as GitHub first; its basis is kept beside it (`registry/.mcpp-mirror`) and
  shown by `mcpp self config` and `mcpp self doctor`. `mcpp self config --mirror auto` chooses
  again; a value stated with `--mirror` is kept as stated. A home from before that states `auto`
  is given the chosen value once. A project's provider environment states no mirror, so the
  home's applies; before, it stated `auto` and replaced the home's. mcpp depends on mcpplibs.os
  0.4.9 for the time zone and the region (`mcpplibs.os.locale`).
- The network check is one line, `Network  4/4 reachable`; each source is listed under
  `--verbose`. A source the check does not reach, a download that stops and downloads that gain
  less than 100 KB/s over 30 s are each one warning (`MCPP_NETWORK_UNREACHABLE`,
  `MCPP_NETWORK_SLOW`) with one advice,
  `check the network or proxy, or choose a mirror: mcpp self config --mirror <CN|GLOBAL> (now GLOBAL)`,
  and the run ends with one `tip:` line that repeats it; a slow download is not interrupted. A
  run the network does not hinder says nothing of the mirror.
- `mcpp --help` is printed from the command tree, in its groups, and ends with the line that
  points agents at `--agent-skill-doc`; the hand-written usage text is removed. Internal commands
  are hidden from the help and the completion.
- A usage error is one line and at most two `help:` lines -- the closest declared names and the
  `--help` that lists what is -- instead of the whole help. An unknown command at a lower level is
  reported as one (exit 2); an unknown top-level command still exits 127.
- A command that needs a project, run outside one, says
  `no mcpp.toml in the current directory or any parent` and names the two next steps.
- mcpp depends on mcpplibs.cmdline 0.2.0 with its `agent-skills` feature.
- `mcpp add` writes a dependency's full identity as a dotted key, the default namespace's
  packages as well (`mcpplibs.cmdline = "0.2.0"`), in name order among the keys of its table,
  and replaces a bare key of the same package; a table written as `[dependencies.<namespace>]`
  keeps its form. The hints of the bare-name fallback, of an identity a path or git dependency
  declares and of a build program's missing import write the dotted key (SPEC-004 §17,
  SPEC-001 §4.1).
- A library package carries `mcpp-package.json`, as a program's package does, and per leg a
  pkg-config description `lib/<triple>/pkgconfig/<identity>.pc` from its own link intent, with
  `mcpp_abi` stating its compatibility tag. `mcpp emit xpkg --package` writes a library package's
  index entry: address and digest from the archive, the systems and architectures its legs cover,
  a shared leg's run-time lower bounds as `deps`, `mcpp = "mcpp.toml"`, and the `.pc` declared into
  the environment's pkg-config view by the index's own functions. `emit xpkg` refuses an archive
  `mcpp pack` did not write (`[not-a-package-of-mcpp-pack]`), a library package without the
  description (`[package-without-description]`), a library package's directory
  (`[emit-inside-a-package]`) and a package built with a toolchain named by path
  (`[package-built-outside-the-ecosystem]`), naming the user's file. Notes:
  `pack/no-header-interface`, `pack/closure-not-in-package`, `pack/built-with-a-tree`,
  `emit/two-legs-for-one-system`.
- A toolchain named by path takes what it can do from its statement or a probe, as a managed
  payload takes it from the index: the archiver from `tools.ar`, the tree, or the host's `PATH`
  (reported as `build/archiver-from-host`, refused under `--strict`; none anywhere is refused with
  `[toolchain-has-no-archiver]`); an archiver that reads `@file` as a member's name is given the
  expanded words; a clang tree links with `-fuse-ld=lld` only when it has lld, and with a runtime
  word only when its driver names the library, for the project's links and the build programs';
  a driver that refuses a module unit builds the units that use none, and a module unit is
  refused with `[compiler-without-modules]`. `mcpp why toolchain` lists each fact with its source
  and the std module source with its origin; the layer report writes `custom` for the layers a
  tree supplies.
- A build program whose planning failed is named in the message, and a refusal about the
  toolchain points at the main project's `[toolchain]` line.
- `mcpp why flags` names, for each shared image on a link line, why it is there: a direct
  dependency, or the package whose interface reaches a compile.
- Two notes, each said once per project: a tree that holds both clang and gcc with no `family`
  (`toolchain/tree-holds-two-families`), and a package `[toolchain]` and `[xlings.workspace]`
  name at two versions (`xlings/package-at-two-versions`).
- `mcpp test` refuses, while planning, a test program whose executable would be the same file as
  an executable target of its package, with `[test-output-collision]` (mcpp#1028). The message
  names the test's file or directory and an example name, or the target's table; names are
  compared as the output directory's file system compares them, so `App` and `app` collide where
  it does not distinguish case, here and between test names. A project in this state has no
  transition period: rename the test (`tests/app.cpp` to `tests/app_test.cpp`) or the target.
- Fetching the dependencies prints one line per dependency under its manifest name, with no
  announcement before the provider downloads, and `Updating` when its revision changes; the
  dependencies known at one step are fetched in one call to the provider. The provider's lines
  reach standard error through mcpp's one writer, so a terminal keeps no frame of the live
  region (the `Planning` line, a download's bar) beside them (mcpp#1042).
- A standard library module whose record is complete is read without taking its lock; the record
  is written by a rename and lists the files of the entry.
- Commands that select different members of a workspace build one configuration at once. Each
  selection is a plan with its own directory, `plans/<16 hex digits>/` of the configuration's:
  its graph, ninja's state, its records and its runs, under the plan's lock; the configuration's
  directory is held shared, and alone by what changes it as a whole. A unit both reach is
  compiled by the first and placed for the other by the unit cache; an artifact both link is
  written in a directory of its own under the artifact's name and renamed over it, so that a
  Mach-O program, which carries its file name in its signature, is the same file whichever
  command linked it. The holding needs relocatable compiler outputs and the unit cache;
  otherwise, under `--cache off`, under `bmi_schedule = "on"`, in a graph that runs actions and
  with the new build optimization `plan-locks` off (`[build] plan_locks = "configuration"`,
  `MCPP_PLAN_LOCKS`), the configuration is held alone as before. `mcpp why toolchain` states the
  holding and its reason. A selection's first build runs each of its edges once, a lookup for a
  unit another selection built. `batch-fetch` (`[build] batch_fetch`, `MCPP_BATCH_FETCH`) is
  listed as the build optimization it is. `<outputDir>/result.json` holds the record of the
  command that wrote it last; each command's own record is in its plan's directory, which
  `.last-result.json` names (docs/07 §5.5, docs/50, SPEC-011 §2 items 7 to 11).
- On a POSIX host an archive is written whole in a directory of its own and renamed over the
  artifact, as a link is; it is no longer updated in place, so a member an earlier archive held
  and the sources no longer name does not remain.

### Fixed

- `mcpp self config` shows the configuration a run of the home is given, as its result on
  standard output: `config.toml`, the mirror and what it was chosen by, each index, the retention
  keys, and the provider those keys choose (its version and protocol, whether it is the one mcpp
  ships, and why it cannot serve this mcpp when it cannot, its home, upstreams and archive directories, and the
  path of its own record). It printed the provider's record itself, its install state and the
  paths of the user's projects: 2.4 MB on a used home. `--format json` writes the same as
  `mcpp.config` (docs/50 §8). `mcpp self env` names where its `default toolchain` comes from, and
  `mcpp.env` gains `configuredToolchain`, the toolchain the configuration names, beside
  `defaultToolchain`, the one a build with nothing configured resolves.

- A build program of a project whose toolchain is named by a table (`{ path = ..., launcher = ...,
  sysroot = ..., tools = ... }`) is compiled with that table: the build programs' workspace states it
  as `[workspace.toolchain]`, and their identity holds every field and the stamp of each program,
  the launcher's included. Before, only `path:<dir>` reached them, and the launcher, the sysroot
  and the stated tools did not (mcpp#1034).
- A shared library whose interface reaches a unit's compile -- a module of the import closure, or
  include directories of the public closure -- is on the link line of that unit's image, after
  its direct dependencies. A consumer of a shared library whose header calls another shared
  library inline no longer fails to link (mcpp#1031).
- The `[target.<selector>.abi]` members are resolved once and rendered by one function into the C
  units of the root and of every dependency, the C++ units and the link; an unstated `longjmp`
  follows `exceptions = "wasm"` whether the row or the project stated it. A dependency's C unit
  that calls `setjmp` on `wasm32-emscripten` links under the row's default, under
  `exceptions = "wasm"` alone and with both members stated (mcpp#1029).
- The `std` module source a clang driver names is taken only inside the toolchain's tree or the
  target base, and a cross build asks for it with the words its precompile is given. A driver that
  names the host's `libstdc++.modules.json` (an NDK clang asked without `--target`, on a host whose
  GCC ships one) no longer hands the host's `bits/std.cc` to the precompile; the next question finds
  the tree's own `std.cppm`. When no answer is taken, `import std` is refused naming each answer not
  taken (mcpp#1039).
- A version stated through a local table of its descriptor (`["1.2.1"] = versions["1.2.1"]`) is
  read through the table. It was read as revision 0, so a package whose entry states revision 1
  was reinstalled by every build and shown as `Downloading`. A version written in a form mcpp does
  not read has no revision rather than revision 0, and `mcpp xpkg parse` refuses it; a revision
  mcpp reads differently from the installer is reported once as `fetch/revision-misread`
  (SPEC-001 §10.5).
- On Windows a program mcpp starts -- the compiler, a tool -- and its working directory are named
  as mcpp's process was given their directories (a volume or the working directory) rather than by
  the physical path the system reports for a handle. Under a substituted drive the compiler is
  started as `Z:\...`, which a sandbox that admits the drive and not the physical path requires
  (openkal-windows 0.23.2, which mcpplibs.os resolves to; mcpp#1032).

## [2026.11.27.1] - 2026-11-27

### Changed

- A dependency's shared library is named by its package. Its file and its SONAME take the
  package's qualified name, made a file name by the function that names the package's object
  directory: `compat.sdl3`'s target `sdl3` builds `libcompat_sdl3.so`, and a target named
  otherwise than its package follows the package's name (`libcompat_sdl3_extra.so`). A package of
  the default namespace is spelled by its bare name: a target named as its package keeps its
  library's name, and one named otherwise follows the package's name (`libdep_depshared.so`). The
  root package and a selected member keep their target's name, and a target that states `soname`
  is loaded by the name it states. Two packages whose libraries would be loaded by one name are
  refused at planning with `[soname-collision]`, naming both. Before, `compat.sdl3` and
  `mcpplibs.mwrap.sdl3` both made `libsdl3.so`. A script outside mcpp that names a dependency's
  shared library by its file name follows the change (docs/04, mcpp#975).
- The `PATH` of a build program, a test and the program of `mcpp run` is composed by one
  function, the same on every host: the directories of the tools the graph states, then the
  declared environment's `bin` when the project declares one, then the `PATH` mcpp was started
  with. A build program that calls a tool the graph states by its bare name gets the stated one,
  and a test finds a tool stated with `when = "run"` on Windows and macOS as on Linux. Before, a
  build program's `PATH` had no stated tool, and a test's held the toolchain's environment `bin`
  on Linux only (docs/23, mcpp#926).
- `mcpp add` writes the form the table already uses for the namespace: the short key in an
  existing `[dependencies.<ns>]` section, else the dotted key `<ns>.<name>` in `[dependencies]`;
  a package of the default namespace is a bare key. Before, it could write a
  `[dependencies.<ns>]` header after dotted keys had defined that table, which TOML 1.0 and every
  strict reader refuse. `mcpp remove` takes `--dev` and `--build`, as `mcpp add` does
  (docs/05, mcpp#964).
- The code text of a source, its text with comments and literals blanked, has one reader, shared
  by the module scanner, the build optimizations and the check of module names a package
  declares. An `export module` inside a raw string literal or a comment no longer declares a
  module (mcpp#963).
- The cache entry of a `path` dependency or a `path` host tool records every tree that uses it,
  one file per tree under the entry's `users/`. A tree that writes or hits the entry of an edited
  content withdraws itself from the entries of its earlier contents, and an entry is removed when
  no tree uses it. Before, an edit in one checkout removed the entry another checkout's plan named. The
  `source` record of an earlier mcpp is read as the first user and is not written, so an earlier
  mcpp that shares the home removes none of the new entries (docs/09, mcpp#1025).
- The home keeps the spelling it is given: a home named through a symbolic link is used under
  that name in every path mcpp opens, starts or prints, and its physical path is used only to
  decide whether two paths are one object. A comparison that cannot be made is made on the
  spelling and reported as degraded. A check in CI holds the physical-path calls outside the
  identity function to a baseline that only shrinks (docs/25, mcpp#1024).
- `mcpp publish` normalizes every dependency table, the tables under `[target.<selector>]` and
  each `[feature-deps.<feature>]` included, through one enumeration of a manifest's dependency
  tables, which the loader and the manifest editor also walk. A `path` dependency of a feature is
  published by its version, and so is a workspace member that lies inside the package's directory
  (mcpp#962).
- The `host-module-in-dependencies` warning names the two commands that move the entry:
  `mcpp remove <package>`, then `mcpp add --build <package>@<version>` (mcpp#993).
- mcpp's Windows images reserve 8 MiB of stack for the main thread, the size Linux and macOS give
  it. A command nests whole builds in one process: `mcpp pack` prepares the program, a host tool
  its platform names and that tool's build programs. Measured on the openkal canary, this held
  about 1 MiB of frames, the whole of a PE image's default reserve.

### Added

- An `import` inside a conditional block (`#if`, `#ifdef`, ...) is read by the compiler's
  dependency scan with the unit's own compile words, on GCC and on Clang (`clang-scan-deps`), and
  the unit imports what the condition selects. Before, the lexical scan refused the unit. A module
  declaration in a conditional block is read the same way; header units are still refused, and so
  is such a unit under MSVC, which has no scan at planning (docs/04, mcpp#1026).
- `mcpp add --build` writes the dependency into `[build-dependencies]` (docs/05, mcpp#993).
- `[profile.<name>] dialect_cxxflags`, with the meaning of `[build] dialect_cxxflags` and appended
  after it: it reaches every unit of the graph and the `std` module. A workspace's profile takes
  it too. SPEC-004 §9 states that a profile's `cflags` and `cxxflags` reach the root package and
  the selected members, and its `opt`, `debug`, `ndebug`, `dialect_cxxflags` and `ldflags` the
  whole graph. An unknown key in a profile is reported (docs/04, mcpp#1025).
- Shell completion. `mcpp self completion [bash|zsh|fish|powershell]` writes into
  `<home>/config/shell/` a script that passes the words before the cursor to `mcpp __complete`,
  and prints the line that loads it. mcpp answers from its command tree, with the profiles,
  members and dependencies of the manifest in the directory, its target rows, the installed
  toolchains and the packages of the local index copies; a completion reads only what is on disk
  and initializes no home. The engine is mcpplibs.cmdline 0.0.6 (docs/01, mcpp#794).
- A host tool's store entry holds, beside the executable, each shared object its link read from
  its own build, and lists them; an entry without them is built again. Before, a tool that linked
  a library of its graph shared failed to start from the store (docs/30, mcpp#535).
- The file a link reads for a `DT_NEEDED` is the file the loader loads. After an ELF image is
  linked, the name is resolved over the image's search path and compared with the shared object
  the link recorded reading (`--dependency-file`), as an object and then by content; another file
  is refused with `[runtime-closure]`, naming both. A name nothing answers at load time carries
  the same token. Under `MCPP_ALLOW_HOST_LIBS` a difference is inconclusive (docs/04, mcpp#537).
- An ELF shared image that asks for the static TLS block (`DF_STATIC_TLS`) with a TLS segment
  larger than glibc serves an image loaded by `dlopen` (512 bytes) is reported; when its exact
  `exports` say a host enters it by name, it is refused with `[static-tls-image]` (docs/04,
  mcpp#907).
- A graph that supplies the C library and no C++ ABI, whose units import the `std` module, is
  refused at planning with `[layer-requirement]` and two remedies, a dependency that provides
  `mcpp:c++-abi` or `[build] cxx_runtime = "host-coupled"`. Before, the `std` module's precompile
  failed inside the toolchain's headers (docs/22, SPEC-002 §3.11, mcpp#898).
- Before `mcpp run` and `mcpp test` execute an artefact whose `#!` line names a program that is
  not on its `PATH`, a note names the program and gives the commands that install a toolchain
  descriptor, with the toolchain the build used (docs/20, mcpp#621).
- A library a program finds only in the default environment's union view, for a project that
  declares no environment, is reported, naming the program and the library (docs/23).
- The features of `examples/11-features` state their descriptions, and a test holds that a
  package's descriptions are the same from its manifest, an inline descriptor and an installed
  payload (mcpp#1018).

### Deprecated

- `reopened-dotted-table` (until 2027.3): a `[header]` that reopens a table dotted keys defined.
  The two are read together and reported; the next `mcpp add` to that table writes the header's
  entries as dotted keys (docs/51).
- `implicit-default-environment` (until 2027.3): for a project that declares no environment, the
  default environment's union view on the run-time search path and the link's `--sysroot`, and
  its `bin` on a test's `PATH` outside Windows (docs/23, docs/51).
- `unmatched-exact-export` (until 2027.3): an exact `exports` name the shared image does not
  define, which was dropped from the published set without a word; it is reported (docs/04,
  docs/51).

### Fixed

- A build with no edit after an edit of a module compiles nothing under clang. clang names every
  BMI an importer read by the absolute path it finds it through (`-fprebuilt-module-path`), and the
  graph names the BMI below the build directory; ninja held the two spellings as two files, so the
  importer of an importer whose BMI an edit changed was compiled by the next build, which had no
  edit. The edge that writes a BMI now states the absolute spelling as an implicit output too
  (SPEC-018 §1 item 6, mcpp#1015).
- `examples/11-features/greeter` stated `opt_level` in a profile, which is no profile key, and
  the profile built without it; it states `opt`.
- A build after a failed build that stated `MCPP_PRIVATE_FRAGMENT`, `MCPP_BMI_SCHEDULE` or
  `MCPP_BUILDOPT` is the build before it. In 2026.11.26.1 the statement was part of the record of
  a build, which a build writes when it succeeds: a build that stated one and failed left its
  graph under the record of the build before, and a plain build then replayed that graph and
  failed the same way until a source or the manifest was edited. On GCC that is the invocation a
  failure's `tip:` gives (`MCPP_PRIVATE_FRAGMENT=conservative mcpp build`), which fails where the
  purview before the fragment holds a condition. The statement is now part of the request the
  graph itself names (`request=` on the first line of `build.ninja`), which every fast path
  compares before replaying it (SPEC-019 §9 item 5).

## [2026.11.26.1] - 2026-11-26

### Changed

- A private module fragment is still a unit of its own when the purview before it holds
  conditions (`#if`, `#ifdef`, `#ifndef`, `#elif`, `#else`, `#endif`) or `#error` and
  `#warning`: a condition only decides which declarations exist, and the implementation unit
  receives them from the interface. Before, any directive refused. A directive that changes what
  the fragment means (`#define`, `#undef`, `#include`, `#pragma`, `#line`, `_Pragma`), and a
  condition still open at the module declaration or at the fragment, still leave the source as
  written, and `--verbose` names the line (SPEC-019 §5).
- The text before a fragment is read as C++ tokens. A digit separator (`1'000`) no longer hides
  the rest of its line, a raw string literal may run over lines and hold `module :private;`, a
  `static` inside `extern "C" { … }` is a `static` at namespace scope, and a line continuation
  between the module declaration and the fragment leaves the source as written. Each of these
  only makes more sources built as written (SPEC-019 §5 items 4 and 8).
- `MCPP_BUILDOPT`, `MCPP_PRIVATE_FRAGMENT` and `MCPP_BMI_SCHEDULE` are part of the request a
  recorded build is replayed for: the first build after one of them changes writes the graph
  again. Before, a build with no edit replayed the graph the other value had written.

### Added

- `[build] private_fragment = "conservative"` (and `MCPP_PRIVATE_FRAGMENT=conservative`): the
  fragment is a unit of its own, and any directive in the purview before it leaves the source as
  written, as before conditions were let through. It is the way to check the entry on GCC, which
  cannot build a fragment as written.
- A build that fails at a step an optimization acted on ends with a `tip:` that names the entry
  and the one invocation that checks it: a source built as two units that failed, a unit that
  imports a BMI kept with the lines of an earlier source that failed, a link that failed where
  either is in the graph. A failure of another step says nothing; `--quiet` gives none. The
  register states, for each entry that is on and has a key, the value that checks it
  (`check`), and the text is made of it (SPEC-019 §9, docs/26).

### Recorded

- A reader for clang's `.pcm`, which would keep a BMI when only the function hashes, offsets and
  locations differ, is not implemented. Measured with clang 20.1.7 to 23.1.6: the operand that
  holds a function's hash is at an index that varies with the declaration and the version, and a
  third of the edits change the width of that 32-bit value in the stream, which moves the bit
  offsets and three offset tables. Without a model of the declaration records, a reader cannot
  tell the field from an interface change (SPEC-019 §8, SPEC-018 §2.2).

## [2026.11.24.1] - 2026-11-24

### Fixed

- `mcpp pack --pkg-format <provided format> -o <directory>/` writes the distributable together
  with the outputs it consumed that lie below its own directory, at their places relative to it.
  Before, it wrote the distributable alone, so a web page (`--pkg-format web`) arrived without its
  `.js`, its `.wasm` and its deployed files and loaded nothing. Each destination is replaced, and
  nothing else in the directory is touched (SPEC-014 §6, v2.8).

## [2026.11.23.1] - 2026-11-23

### Added

- On a Linux row, `[target.<selector>.layers] kernel-abi` states the kernel headers:
  `"xim:linux-headers@<version>"` (an ecosystem payload, always with its version) or
  `{ path = "<dir>" }` (a header directory without `mcpp.toml`). The statement holds with or
  without a platform. Its directories reach every unit and the std module with `-isystem`, ahead
  of the base. The headers in effect are measured by preprocessing `<linux/version.h>`, and the
  report, `mcpp why toolchain` and `layers[].version` give the version. A stated version the
  measurement contradicts is refused (`target-base`). So is a prebuilt form on any other layer,
  on a row whose system publishes its kernel interface with its C library (macOS, Windows,
  FreeBSD), and a second supplier on an openkal row. Which systems take the form, and how the
  version is read, are the system row's data (`kernel-abi`), not the engine's (docs/22)
  (mcpp#988).
- A system row and a target row state the interfaces of their kernel-abi layer (`interfaces`):
  every openkal interface on Linux, macOS, FreeBSD and Windows, fewer on the iOS rows (no program
  start) and on `wasm32-emscripten`. `cfg(interface = "...")` reads the provider's list, else the
  row's, else the system's, so it holds on a row without openkal as well. The same list is in
  `layers[].interfaces` and `MCPP_KERNEL_ABI_INTERFACES` (mcpp#1005).
- `riscv64-linux-musl` is a `preview` row: the musl cross payload `gcc@16.1.0` builds it on a
  Linux x86_64 machine, and `mcpp run` starts its static programs under qemu-user
  (`xim:qemu-user-riscv64@7.2.0`, installed on the first run). The `linux-musl` target set now
  includes it (mcpp#1005).
- The iOS simulator rows (`aarch64-ios-sim`, `x86_64-ios-sim`) state their runner: `simctl-run`
  (`xim:apple-simulator-tools@0.3.0`) chooses a device, boots it and returns the program's
  status. It boots a simulator device, so it is enabled on request (`[target.aarch64-ios-sim]
  runner = true`, or `MCPP_TARGET_<TRIPLE>_RUNNER_ENABLED=true`); a project's own `runner` stands
  over it as before. `aarch64-ios` has no runner (mcpp#1005).
- `mcpp::action::origin(path)` names the authored file a generated unit is a transformed copy
  of, one of the action's inputs, on a `source` action. The build database gives it as
  `ide.generated[].origin`. A generated unit that declares a module's primary name is a
  `module-interface`. When the authored file is also among the sources, the duplicate-provider
  error names the relation (mcpp#1004). `emit build-database` states S1 profile 0.4.0, the version
  that defines the field (Sunrisepeak/mcpp-language-server#98).

- A build holds each payload of mcpp's package store that its graph names as a root of the
  store (`registry/data/roots/mcpp/<store-name>@<version>`, xlings' store-roots specification),
  renewed by every build of that graph; `mcpp toolchain install` holds the toolchain it installs,
  and a home from before has a root made for every payload it holds, once. `mcpp cache gc
  --dry-run` says what would be collected and removes nothing.

### Changed

- openkal-platform 0.32.1 is the default platform of the openkal rows: a program of the firmware
  and of DOS starts programs (`openkal.process`), an image on i686 starts an image
  (mcpplibs/openkal-image#46), `riscv64-none-musl` runs over openkal-opensbi, and
  `riscv64-linux-musl` is served by the platform's hosted arrangement over openkal-linux 0.27.2's
  riscv64 layer and openkal-musl 0.30.3, run under qemu-user, where the specification's
  conformance suite holds in every observation it makes.
- xlings 2026.11.23.1 is the pinned provider, and the handshake requires its `store_roots`
  feature (protocol 1.19): its collection keeps what a root holds, and its configuration of a
  package that states `host_facts` runs again when those host files change (openxlings/xlings#712,
  #727). An earlier provider is refused at the handshake, as before for one below the floor.
  mcpp builds on mcpplibs.os 0.4.8, which reads a link's own time, and so do the launchers a
  pack builds.
- `mcpp cache gc` collects the package store after the cache: the provider removes the payloads
  nothing references (`xlings self clean`), and with `--older-than` the roots no build used for
  that long are released first. Before, payloads were never collected, and `xlings self clean`
  in mcpp's registry listed the bases, libraries and platform packages projects use (154 payloads,
  16 GB, on one home) as unreferenced.
- Without a statement, the kernel headers are the base's own (a stated sysroot, a toolchain's own
  sysroot such as `musl-gcc`'s, the host's root), else the version the toolchain's payload
  declares. A build under gcc 16.2.0 now compiles against linux-headers 6.18.64, the version it
  was built with, instead of the 5.11.1 the home's shared view linked to. The shared view is no
  longer read for kernel headers, and mcpp no longer writes kernel headers into it; with neither
  answer the build is refused before it compiles and names the statement to write.
  A Linux compile names the headers it was decided to use, so a dependency's module interface
  cached by an earlier version is compiled once more, then served from the cache.

### Fixed

- `layers`, `tools` and `link` in a `[target.<selector>]` table of the project or of
  `config.toml` were accepted and had no effect on a row without a platform, with no report even
  under `--strict`. They now complete the graph and reach the link on every row (docs/35);
  `link.flags` that reaches no program says so, and `carrier`, a form of a platform's image, is a
  warning there (`platform/carrier`).
- A row a platform package defines takes the linkage its provider states. `i586-dos-djgpp`
  (djgpp-platform, `linkage = "static"`) is linked statically, and `mcpp pack` in its default mode
  packs its programs: a static program whose format is neither ELF, PE nor Mach-O has no runtime
  closure, so none is asked for. A dynamic program of such a format is still refused, naming the
  format (mcpp#1007).
- The provider of a platform named by a path (`platform = { path = "<dir>" }`) is selected. Its
  package reference `path:<dir>` was read as a payload without a version, so the selection left
  it out, and what only the provider states, such as its `linkage`, did not apply (mcpp#1007).
- A bare-metal row a platform defines is compiled, and its C library verified, for its
  `clang-triple` (else the row), also when the row states no `march` or `link-emulation`. Before,
  such a row (openkal-musl's `riscv64-none-musl`) had no target selection, and the verification
  probe refused it.
- `[target.<triple>] runner = true` and `runner = false` are read without the warning
  "unsupported key 'runner'": the key check asked the value's type, and a boolean is not an array.
- The runtime-closure check expands `$ORIGIN` at the directory a library was opened in, as the
  loader does, not at the target of the link it was reached through. A program whose libraries are
  links in a farm, each finding its dependencies beside it (compat.curand under LLVM), was refused
  with `libgcc_s.so.1 not found` and ran when started.
- On a macOS host, the link of a target other than the host's names the target, as its compile
  does. `x86_64-macos` on Apple silicon linked its x86_64 objects for arm64 and found no `main`;
  a C program now links and runs under Rosetta. The row stays `planned`: the LLVM payload's
  libc++ is arm64 only.
- `mcpp pack` carries the libraries of what the build deploys beside the program. An object of the
  program's format and machine that `[runtime] deploy` or `mcpp::deploy` places (a plugin loaded
  at run time, a helper program, another program under `--all-programs`) is a root of the runtime
  closure as the program is, on ELF, PE, Mach-O and Android. A Qt platform plugin's
  `libQt6XcbQpa.so.6`, which the program does not link, was left out of the package. On ELF a
  deployed shared object is preloaded into the program's loader trace and its search path in the
  tree becomes the bundle's `lib/` (docs/10, mcpp#1011).
- `mcpp pack --all-programs` on `wasm32-emscripten` packs each program's module beside its
  launcher. Before, only the program named after the package had its `.wasm` (mcpp#1007).
- A build ended by a signal while it removed its compiler-run state no longer leaves the
  configuration unbuildable. The removal could be cut short and leave a compiler unit without its
  prepared transaction, which every later build refused ("compiler unit without prepared
  transaction") until `mcpp clean`. The state is now renamed out of use before it is removed, and
  such a remainder from an earlier version is removed by the next build.
- A compiler's registration with its build no longer fails while the build is busy. The answer
  was awaited for two seconds and the request then sent again, ten seconds in all, so under load
  every retry queued a duplicate and the build failed with "compiler registration channel closed
  or timed out" (measured on Windows and macOS CI). The answer is now awaited on the one
  connection for as long as the build holds it.
- `mcpp test` over several legs names a leg whose build failed, in the leg's section and in the
  summary (`1 leg did not build`; `unbuilt` in the JSON summary). A build error reported as it
  happened left the leg's section empty, and the summary counted no failure, although the run
  ended with status 1.

## [2026.11.22.1] - 2026-11-22

### Added

- `i686-windows-msvc`, the 32-bit x86 Microsoft ABI, is a `preview` row of the target table,
  served by the msvc provider as `x86_64-windows-msvc` is; x86_64 Windows runs its programs
  (WOW64). A project needs no `[target.i686-windows-msvc]` section to build it, and no platform is
  looked up for it. `--target i686-windows` and `x86-windows-msvc` select it; before, they
  selected no row. Under clang 23 its `import std` builds at C++20 only (docs/20) (mcpp#996).

### Changed

- The framework mcpp scaffolds tests with and suggests where a package has none is mtest 0.11.3
  (`mtest gate` judges a ledger only for a set that runs every case; the library is
  source-compatible with 0.11.2).

### Fixed

- A process that finds another refreshing the package index waits for it when an index the
  home reads has no packages yet, and judges that as a reader does (`<index>/pkgs`): the
  provider's own index (`xim`) is one of them, and a directory the other process has made and
  not yet filled is absent. Before, only the declared directories were judged, by existence,
  so a reader beside a first fetch skipped the refresh and reported no local package index
  (mcpp#927, design 2026-11-12 §18 P3).
- A request built without a platform refreshed the package index on every build more than the
  debounce apart: a miss of the index's platform column refreshed for every row the engine does
  not know and every `planned` one, and a custom triple a `[target.<triple>]` section defines, or
  a `planned` row built with a named toolchain, is not refused for want of a platform (12 to 19 s
  a build for `i686-windows-msvc` with a section). Only a request refused without a platform
  refreshes now, judged by the facts the refusal reads; `platform = "none"` in a table ends the
  lookup as `--platform none` does (SPEC-013 §14, mcpp#996).
- Two entries of a project's effective `[indices]` that name one location -- a member's beside
  its workspace's `[workspace.indices]`, or two in one manifest -- registered the location twice,
  and installing any package of it stopped at the provider as ambiguous, naming neither entry.
  The build and `mcpp index update` refuse it now, naming both entries, the location and the
  remedy (`index-location-named-twice`, SPEC-004 §9).
- An installed GCC's companions (binutils, the Linux headers) were read from the index's current
  descriptor of the toolchain, not from the descriptor the payload was installed with. When xim's
  gcc recipe moved binutils from 2.42.1 to 2.47, a gcc@16.1.0 installed beside binutils 2.42.1 was
  given no binutils after `mcpp index update`, and its builds stopped at "cannot execute 'as'". The
  installed descriptor is read first now, then the index's, and the first declaration the store
  holds decides: a home that links the payload from an `[xlings] upstream` holds the companions
  the index names, beside the upstream's descriptor (SPEC toolchain-management §2.9, design
  2026-11-21 §3.5).
- `mcpp test` counts a suite run as a case by its cases on the program's line as the summary
  does: an mtest program of one suite and seven cases read `8 cases` on its line and
  `7 passed` in the summary.

## [2026.11.21.1] - 2026-11-21

### Added

- **The home's unit cache** (mcpp#927, docs/26). Before it starts a compiler, the compiler
  executor looks up the compile by its command, its compiler and its source's content; when the
  files an earlier compile of that key read still hold their contents, its object and BMI are
  placed and no compiler starts. A BMI is named by the key of the compile that made it. A fresh
  checkout of mcpp on a filled cache built in 4.1 s instead of 164 s, its 288 compiles placed.
  The split schedule places its units from the cache too. cl.exe's compiles are not cached. A
  Clang compile is given `-fmodule-file-deps`, so its depfile names the BMIs it imports beside
  its headers, and ninja and the cache read them from it.
- **A cacheable package's build program runs in the home** (mcpp#986, mcpp#927, SPEC-004 §9
  item 18). A package whose source is named -- an index's version, a git commit, a path
  dependency's content digest -- runs its build program into
  `build-cache/v1/out/<package>@<version>/<key>/out`, keyed by its configuration, and a second
  project takes the outputs; a program run by `mcpp pack --pkg-format` runs in the project. A
  path enters a cache key by its role (`<store>`, `<pkg>`, `<out>`), never as written.
- **`[profile.<name>] dependency_debug`** (mcpp#927, SPEC-004 §9 item 20): the debug information
  of the dependencies from the package store and git, `true`, `false` or `"lines"`. Omitted,
  `dev` and `debug` take `"lines"` while their `debug` is on. A test program whose only
  dependency is mtest fell from 43.7 MB to 8.3 MB and its build from 15.9 s to 7.2 s.
- **`[build] memory_threshold`** (mcpp#802, SPEC-004 §9 item 19): the available memory below
  which the compiler executor waits for a running compiler to end before it starts another; the
  engine's value is 1 GiB, `MCPP_MEMORY_THRESHOLD` overrides it, and after a minute below it the
  compiler starts and standard error says so.
- **One budget of slots for the machine** (mcpp#976, SPEC-017 O11). `mcpp test` states a
  directory of one slot file per job (`MTEST_BUDGET`); a compiler a test starts through mcpp
  holds a slot of it, so a test that builds a project takes from the run's jobs. A run inside
  another runner's budget uses that one.
- **The record of a build and of a run** (mcpp#927, SPEC-017 B4, P5.6, P12.4).
  `MCPP_BUILD_RECORD=<file>` appends a line per edge a build ran: its package, its time, the
  compiler's processor time and largest resident set, and whether the unit cache placed it.
  `mcpp test` keeps a run's builds in `builds.ndjson`; a run names its machine's class, its
  processors and memory, and a case its processor time, its steps, the surface items it used and
  the limit it ran within. Estimates prefer the runs of the same class of machine. An edge that
  runs a minute is named on a `Running` line; `--verbose` names the five slowest.
- **Run fixtures** (mcpp#293, SPEC-017 O6, P11). A program declares a fixture the run shares and
  its cases name it in `uses`; `mcpp test` starts it once, with `MTEST_SERVE`, before the first
  program that uses it, gives its endpoint as `MTEST_FIXTURE_<NAME>`, and ends it after the
  last. A fixture that does not become ready is the machine's failure: its users record `infra`.
  `fixtures.ndjson` states each fixture's start, readiness and end.
- **A header selects the tests that read it.** `mcpp test --changed`/`--since` takes the units
  that read a changed header from the build directory's records (ninja's deps log, the scans'
  depfiles) and runs the tests built from them; while a unit of the project has no record, a
  header affects every test.
- **`mcpp emit surface`** writes mcpp's surface, one `<kind> <name>` per line: the commands and
  flags of the command line's definition, the manifest's keys and the refusals' reason tokens.
  `MCPP_SURFACE_RECORD=<file>` makes each process of an invocation append the items it used.
- `wire` features `test-steps`, `test-budget`, `test-jitter` and `test-fixtures` (docs/50).
- `mcpp-community/mcpp/.github/actions/project-test`, a downstream repository's test job: the mcpp
  the project pins, its home restored by the project's identity, `mcpp test`, the run's store as
  an artifact and its slowest cases and edges in the summary (docs/08).

- **A project is told a notice once** (design 2026-11-21, build programs' inputs §3.6). Every
  warning, note and closing tip goes through one sink; a notice whose kind is registered `once`
  (mcpp.notice) is said once per project and subject, recorded in `target/.mcpp-notices`, and said
  again after `mcpp clean`. `--verbose` shows a suppressed one marked `(noted before)`; `--quiet`
  hides notes. The build database's diagnostics carry every notice, with `shown: false` for one the
  terminal did not show (docs/50); a command that plans in a directory of its own (`mcpp emit
  build-database`, doctor, publish's plan) reads the record and does not write it.
  `.github/tools/check_diag_sink.sh` keeps notices in the sink.
- **A build program's headers are told once**: a program of the project that includes a standard,
  system or package header receives one note per form, with the form that imports it
  (`MCPP_BUILD_PROGRAM_INCLUDES_HEADER`, docs/30 "Headers or modules"); a file its compile reads
  outside its package, its build dependencies and the store is warned once per file
  (`MCPP_BUILD_PROGRAM_READS_OUTSIDE`), and `mcpp publish` refuses one its archive does not carry
  (`build-program-unpublished-input`).
- Directive protocol 21: `mcpp:deprecated=`, stated by a typed reader that answers by a deprecated
  reading.
- **`[build] allow_host_tools`** (mcpp#990, SPEC-004 §9 item 21, docs/25): the bootstrap tools a
  build takes from `PATH` instead of the store, `ninja` and `patchelf`, from
  `MCPP_ALLOW_HOST_TOOLS`, the project, then `config.toml`. Every host input -- a bootstrap tool,
  a toolchain named by path, `glibc@system`, a tool found on `PATH` -- is a note once per project
  and identity (`host-input`).
- **`mcpp fetch`** (mcpp#990, docs/05 "Offline builds and mcpp fetch"): the step of a build that
  obtains what it needs, as a command; it plans as `--configure-only` does and compiles nothing.
  `mcpp fetch --to <dir>` writes the payloads the build used with their closures, the index
  snapshots and a `git bundle` of each git clone into a directory described by `bundle.toml`;
  `mcpp fetch --from <dir>` takes such a directory into a home, a fresh one included, after
  which the directory may be removed. A bundle that lacks a version `mcpp.lock` records is
  refused (`bundle-older-than-lock`); one written on another host or for none of the selected
  targets is warned (`bundle-lacks-target`).
- **`[build] offline`** in `mcpp.toml` and `config.toml` (SPEC-004 §9 item 22), below `--offline`
  and `MCPP_OFFLINE` (`0` turns it off for a run). A refusal of an offline run names the tier
  that made it offline. Workspace members that state different values of it, or of
  `[build] allow_host_tools`, are planned apart, each plan with its root's value.
- **`[xlings] archives`** in `config.toml` and `mcpp.toml`, and `MCPP_ARCHIVES` (SPEC-004 §9
  item 23, docs/25 "Archive directories"): directories of archives taken by sha256 before the
  network, and in its place offline, where a payload the home lacks is installed from the
  download cache or a directory; one none holds is refused (`artifact-unavailable-offline`).
  A directory outside the project named in `mcpp.toml` is a note once
  (`machine-path-in-manifest`).
- **A package's features are machine-readable** (mcpp#992, SPEC-004 §16, docs/06 "Reading a
  package's features"). `mcpp search --format json` states, for each package of an mcpp index,
  the features of its newest version (`features`: `version`, `state`, `from`, `list`),
  read from the index or the installed payload; a payload that is not installed is
  `not-installed` with a `null` list, and the query installs nothing. `mcpp why features
  [--format json]` (`mcpp.why.features`) lists each package of the resolved graph with the
  features it declares and those the build activates, which `resolution.json` records
  (`features`, `feature_list`). `--protocol-version` lists `package-features`. A table-form
  feature, and a descriptor's `features.<f>`, accept `description`.

### Changed

- **A package's instance is a function of its configuration, not of its units** (mcpp#986): a
  test build after `mcpp build` no longer compiles the package again, and each refusal of the
  cache names its reason. The cache's key carries the instance, so a dependency an earlier
  release cached is compiled once more after the upgrade and served from then on.
- **A case's time is the one its scopes state**: a case selected with `--case` runs within the
  `timeout` its listed case states, not the run's.
- **The defaults are the newest releases** (mcpp#988; docs/51): a first run installs gcc 16.2.0 on
  Linux x86_64 and on Windows without MSVC (the MinGW row), musl gcc 16.2.0 on the other Linux
  architectures, and the bootstrap tools ninja 1.13.2-mcpp.1 and patchelf 0.19.3; gcc 16.2.0
  revision 1 brings binutils 2.47 and linux-headers 6.18.64. llvm stays 23.1.3, since
  llvm-project's 23.1.6 publishes no macOS binary, and the musl rows stay 16.1.0, the only version
  of their cross payloads. A project that built with the earlier default is told once.
  `check_defaults.sh` compares a default with the newest release on every platform it serves.
- mcpplibs.mtest 0.11.2 and mcpplibs.os 0.4.7 throughout, the new project's skeleton and the CI
  engine included: a case run as a scope names no case in its events.
- xlings 2026.11.21.1 is the pinned provider: archives by content, `xlings download --to` and
  `xlings install --from`.
- **CI verifies a tree once** (design 2026-11-20 §5.22). A pull request's push runs the `pr` tier;
  a `ci:full` run that passes leaves `verified-<tree>`, a push to main of that tree registers
  the run instead of testing again, and `release.yml` promotes the four archives that run built
  and tested (`release-build.yml`) instead of building them. The release pull request passes
  `ci:full` before it is merged, and main's run is not cancelled (docs/92).

### Deprecated

- `ambiguous-contract-name` (until 2027.2): a name whose variable several dependencies answer,
  which a build program's typed reader answered by the first. It still answers so, and every build
  whose program asks warns; `--strict` refuses it (docs/51).

### Fixed

- **A cached dependency is served only against the module interfaces it was compiled with**
  (SPEC-001 §10.4 item 7). An entry records the digest of each upstream interface it imported;
  when an upstream is compiled again (its entry removed by `mcpp cache gc`, then built at
  another path), its dependents are compiled with it and their entries written again, instead of
  being served and failing with `module '<name>' CRC mismatch`. Entries an earlier mcpp wrote
  for packages that import another package's module are filled again once.
- The store's nasm, installed by link from an upstream home, is no longer reported as the host's
  assembler: the store is judged by path, not by where the link leads.
- **`mcpp test --failed` reads the newest run** when two runs started in the same second: the
  later line of the store's index is the newer run.
- **What a scope's body does is the program's** (SPEC-017 P5.6, mtest 0.11.2): a `step`,
  `exercise` or `metric` event that names no case is kept in the program's record (`steps`,
  `exercised`, `metrics`) instead of making a case that never ended, which failed a Windows
  program whose suite probed Visual Studio before its cases.
- **A test that holds the machine has the budget's slots** (SPEC-017 O11 item 5): a worker of
  `mcpp test` that waits for the machine gives its slot back, so the build of a `machine` test
  runs its compilers in parallel instead of on the one slot its worker held.
- **A compiler's version is what its driver states for machines** (mcpp#989): GCC's
  `-dumpfullversion` (else `-dumpversion`) and clang's `-dumpversion`, not the last number of the
  banner, which read Fedora's `g++ (GCC) 16.2.1 20261029 (Red Hat 16.2.1-3)` as `3`. A triple's
  vendor field is any word, as GNU config.sub reads it (`x86_64-redhat-linux` is
  `x86_64-linux-gnu`); a toolchain whose target mcpp cannot read is reported as a degradation
  instead of applying none of the target's settings in silence.
- **A build no longer requires patchelf** (mcpp#990): a payload's install declares it and the
  provider installs it then, and mcpp runs it only when it packs. A build with the machine's
  toolchain and `glibc@system` was refused in a home without it.
- **A toolchain request has one answer** (mcpp#988, SPEC-006 §2.6 to §2.8, docs/20). A partial
  version (`gcc@16`) is the newest release of the local index whose version it is a prefix of, in
  `mcpp toolchain install`, `mcpp toolchain default` and a build alike; `toolchain default` took the
  newest installed version and a build the one the payload manager kept active. A partial version
  `mcpp.toml` states is recorded in `mcpp.lock` (`[toolchain."xim:gcc@16"]`) and read back until
  `mcpp update`; under `--locked` a lock without the record is kept as it is and the build says so.
  A project that states no toolchain is told once when the default it follows answers another
  toolchain than the one it last built with.
- **A required `dlopen` library is judged from the object that loads it** (design 2026-11-21
  §3.10, docs/33, docs/91). The post-link validation and `mcpp self doctor` looked for it on the
  union of the plan's search paths, the executable's `DT_RPATH`; an object with `DT_RUNPATH`, as
  every payload xlings installs carries, searches no `DT_RPATH`, so xim:slint's `libslint_cpp.so`
  could not load X11, Wayland or GL in any program mcpp built while both checks passed. Each
  required soname is now looked up from the requiring package's own shared objects by glibc's
  rule, through one function both checks call, and one that cannot be reached is reported
  (`runtime/dlopen-unreachable`). The `DT_NEEDED` walk applies the same rule to the farm.
- **A toolchain's companions are the versions its payload declares** (mcpp#990, SPEC-006 §2.9).
  binutils, the kernel headers and GCC's runtime were the first version a directory walk of the
  store returned: with binutils 2.42 and 2.42.1 installed, GCC 16.1.0 built with 2.42, which its
  recipe does not declare. The version is now the one the payload's descriptor declares, else the
  newest, and a declared one the store lacks is reported. `default = { package = "gcc@…",
  companions = { binutils = "xim:binutils@…" } }` states another binutils; an older one than the
  declared is refused (`companion-too-old`).
- **The command line's `@` selects by the written prefix** (SPEC-001 §4.5): `--template
  mcpplibs.mwrap.slint@1.19.0` selects the newest key 1.19.0.x (it refused, as no key is
  `1.19.0`); `@=<key>` selects one key, `@^1.19` is a requirement, and an exact miss names the
  finer keys.
- **An edit of a header a build program includes compiles and runs the program again** (mcpp#991).
  The program's identity was predicted at three places -- the fast path, the group record and the
  home run cache -- and a header is no package's, so the old program ran with the old directives,
  also after `target/.build-mcpp` was deleted. The files the program's compile read are observed,
  from the sub-build's dependency records, recorded with the program and compared by size and time,
  then content; a declared input (`rerun_if_changed`) is compared the same way.
- **A name in a build program's contract is judged by its variable** (mcpp#852): `foo-bar`,
  `foo_bar` and `foo.bar` publish one variable, and a variable several dependencies, tools or
  payloads answer belongs to none of them. `MCPP_DEP_AMBIGUOUS_<KEY>` (`MCPP_XPKG_AMBIGUOUS_<KEY>`)
  lists the spellings that name one, and `dep_dir`, `dep_linkage`, `dep_bin` and `xpkg_dir` asked
  by the name end the program naming them. The per-build `collides on` warnings are removed.
- `mcpp why <topic> <subject> --format json` reports a refusal whose branch has no token as
  `other`, as `mcpp why toolchain` does; it reported `none` beside `refused`. Both take the reason
  from one function of the refusal record.
- A message that names a toolchain to write or to install names this host's first run, read from
  the built-in table: the refusal of `[toolchain] = "system"`, the examples of `mcpp toolchain`'s
  argument errors, `mcpp toolchain list` and `mcpp self config` with nothing installed, and
  `mcpp self doctor`'s hints for the optional cross toolchains, which name
  `mcpp toolchain install --target <triple>`. They named gcc 16.1.0 as written in the code.
- A GCC named by path whose project states `tools = { as = ... }` (or `ld`) compiles and links with
  that binutils, as its `std` module's compile already did (mcpp#755). The compile and link lines
  took their `-B` from the archive tool's directory; such a GCC has no archive tool beside its
  driver, so they had none, and the driver ran the host's assembler from PATH, which cannot read
  gcc 16.2.0's `.base64` directive (binutils 2.42). Both take the directory from one function now.
- A compiler whose baked sysroot is the building home's `subos/current` links against this home's
  C library, as one whose baked sysroot is `subos/default` does. gcc 16.2.0 revision 1 names
  `subos/current`; the remap recognised `subos/default` alone, and the link of a program whose
  environment no package describes found no C library.
- `mcpp index list` names the registries `mcpp index add` added. It read the provider's list of
  registries in an older form, found none in the current one, and showed the configuration's
  alone; the text form now marks the default as the JSON form does.
- A program's resource script is compiled with its package's `include_dirs` expanded, as the
  compile steps expand them: a relative entry is a glob, and `*/include` names the directories it
  matches. It reached `llvm-windres` as written, and LLVM's tools on Windows expand wildcards in
  their own command line against files, so the preprocessor saw several inputs and refused
  ("cannot specify -o when generating multiple output files"); on other hosts the literal `*`
  found nothing. Every program of a package whose `include_dirs` name an archive's wrap layer
  failed so on Windows, among them compat.protobuf's `protoc` host tool, which gRPC's code
  generation builds.

## [2026.11.20.1] - 2026-11-20

### Added

- `main = false` states that a program's image has no program start: its host enters it only
  through the names it exports (mcpp#981, SPEC-004 §14 items 6 to 8). An application on
  `*-linux-android`, which the Java process loads as a shared library, and a program on
  `wasm32-emscripten`, whose page calls the module's exported functions, state it on their row;
  the Web row links it with `--no-entry`, its new `link-without-main` (SPEC-016 §2.1). Every
  other row refuses it, naming what enters the image there and the remedy. A row's
  `main = false` replaces the target's file on that row, which stays the beginning of the other
  rows and is no source of that image. Beside it in one table, `start`, `windows_entry` and the
  entry's `cflags`, `cxxflags` and `defines` are refused, as are `main = true` and the value on
  an entry target or in `[test]`; leaving `main` out is still refused. `mcpp run` refuses such a
  program, and the build record's artifact has `"entry": {"main": false}` and no `launch`. A
  framework no longer ships a translation unit that defines nothing for its applications to
  select on these rows.

### Changed

- `mcpplibs.openkal-platform@0.31.2` is the default platform of the rows openkal serves (0.31.0
  in 2026.11.19.1). The runner of an ok image (openkal-image 0.7.2) ends a program with the
  image's tasks alone, so a debugger continued to the end sees the program end as the image
  ended it; it enters an image file an image starts through its own loader, held to its
  signature requirements; and a copy of the program, which a library's `fork` makes, ends as
  the copy ends itself (mcpplibs/openkal-image#42 to #45). On macOS a request to end that a
  context other than the program's first acts on ends the program as the request
  (openkal-macos 0.24.1).

### Fixed

- A package below the tree of a `path` dependency keeps its own objects (mcpp#979). Since
  2026.11.19.1 a `path` dependency is kept in the global cache under the digest of its tree,
  and its entry took every compile unit below its root. A workspace below a repository whose
  package its members' build programs import (mcpp-plugins' `tests/ws`) put both members'
  `src/main.cpp` at the one address `obj/src/main.o` of the dependency's entry, and a build
  from a clean target directory linked one member's object into the other. An entry now holds
  the units its key lists, each filed under the longest package root that holds it (SPEC-001
  §10.4 item 6). The key of a package named by its commit or its tree changes once, so that no
  entry 2026.11.19.1 wrote for a `git` or `path` dependency is read again; the keys of index
  packages are unchanged.

## [2026.11.19.1] - 2026-11-19

### Added

- `${mcpp.objects:<name>}` and `${mcpp.objects_rsp:<name>}`: a link unit's object list, one
  absolute path per line in link order or in response-file quoting, for an `artifact` or
  `check` action; the list and every object in it are inputs of the action (mcpp#959,
  SPEC-007 R3.16). A rule that walked `obj/` and excluded paths guessed what the engine knows.
  `mcpp::objects_of` and `mcpp::objects_rsp_of` return the tokens; build-program protocol 20.
- `${mcpp.self} write --output <file> [--append <file>]... -- <line>...`: writes known text and
  appended files to one output, only when the bytes differ (mcpp#959). The engine's own
  commands are bounded by one criterion, stated in SPEC-007 R3.17: one output, decided by the
  declared inputs and the argv, the same on every run.

### Changed

- A `path` or `git` dependency's build enters the global cache, named by its sources: a `git`
  dependency by its resolved commit, a `path` dependency by the digest of its tree's content
  (`<version>+path.<digest>` in `mcpp cache list`). Two projects that reach one library through
  `path`, a clean build, and a CI run that restores `$MCPP_HOME/build-cache` reuse one entry
  while the library's sources are the same, wherever the tree is checked out; before, every
  dependent compiled it again (mcpp#974). The project's own trees -- the root, its workspace
  members, any package below the project's directory or the directory of the build a build
  program or host tool serves -- are built in place. A tree is read again before its entry is
  written, and one that changed while it compiled is not stored, which the build reports as a
  degradation (`build/cache`); the entry the same tree left under its previous digest is
  removed as the new one is written. A host tool from a `path` package and the build
  programs' identity name the tree by the same digest of content, where the tool store used
  modification times, so a fresh checkout reuses a tool's entry too.
- `mcpplibs.openkal-platform@0.31.0` is the default platform of the rows openkal serves
  (0.29.2 in 2026.11.18.1): the openkal 0.26 family, in which a start is bounded by the
  environment alone and one refused for its size is `E2BIG`, and an observation of a unit
  answers whether this process space can observe it (mcpp#958, mcpp#952). The runner of an ok
  image, asked to end, names the openkal call each task of the image waits in before it acts.
  From 0.30.0 the platform serves `i686-svr4-musl`, programs of UNIX System V Release 4 on i386
  (`preview`); in 0.31.0 they start other programs.
- A package instance has a directory of its own: `obj/<package>/<digest>/` and
  `<bmi dir>/<package>/<digest>/`, the digest covering the package's include directories and
  flags (its features' defines among them) and the digests of the packages whose modules it
  imports (mcpp#953). One directory held one instance, so when `mcpp test` or another
  selection asked a shared package for other features, each switch between the commands
  compiled it again (measured: 43 such edges between two members of a 31-member workspace).
  Both instances are now kept, and alternating compiles neither again. `instances.tsv`
  records when a build last used each instance; `mcpp clean --stale` removes the instances
  no build used within `[build] keep_days`, keeping those of the plan that wrote the graph,
  and `mcpp clean --report` lists them. The root package's objects keep their place. A
  `<package>@<digest>` name was measured and not taken: ninja quotes an output that holds
  `@`, and a rule writing `"$out.d"` then names a file with quotes in it. The objects of the
  previous layout are not read again and go with `mcpp clean`. The build cache keys a
  dependency's BMIs by its instance too, so each is compiled once more after the upgrade and
  served from the cache from then on.
- A compile writes its outputs below an attempt of its own, `<build dir>/.mcpp-attempts/<attempt>/`,
  and the executor publishes them by rename once the compiler has ended, a module's BMI the
  moment it is complete, where the toolchain's outputs are relocatable: GCC 11 and later, and a
  clang driver that takes `-dumpdir`, asked of the driver once (LLVM 17 and later; Apple clang 16
  and emcc 6.0.9 take it under numbers of their own), CodeView targets excepted (design 2026-11-19 §10.6,
  SPEC-011 §5.1). A compiler that outlives its build writes only its own attempt: the next build
  continues at once, and the attempts the interrupted build did not publish are discarded without
  being observed. `compiler-run-occupied` remains for the toolchains that write in place. Measured
  first: a GCC BMI written where its module map names it and then renamed is read by its importers,
  and records its imports, not itself; an object's bytes do not depend on its path on ELF, Mach-O
  and wasm, and do on CodeView, at `-O2` without `-g`. A GCC module unit of the root package is
  given a map too, which names each module at its name. The files named after the object (`.dwo`,
  `.gcno`) keep their names through `-dumpdir` and `-dumpbase`; clang's are named
  `<object stem>.<source stem>.<ext>`.
- mcpp does not set `VSLANG` for cl.exe: the compiler speaks the language of the user's
  environment (`VSLANG`, else Visual Studio's), where it spoke English whenever the English
  resources were installed. `VSLANG=1033` asks for English (mcpp#970).
- Each build program resolves its own `[build-dependencies]` (mcpp#972, SPEC-004 §12.3,
  SPEC-007 R10.7). The target is one resolution, and each build program -- a package's
  `build.mcpp` or the program its rules synthesise, a platform's plugin -- is another: a
  program loads one version of a package, and two programs do not constrain each other. A
  project's `build.mcpp` may use `mcpp.plugins` 0.22.1 beside a platform plugin that uses
  0.26.1, where the two were refused as irreconcilable and the project had to copy the
  version the platform used inside. A build program keeps the version it holds while its
  requests admit it, and otherwise takes the newest version the target or another program
  holds that all its requests admit; the target is resolved first, the layers and
  capability defaults its platform adds included, and a program before the programs of the
  packages it holds. A build without a conflict therefore keeps its versions and its build
  programs' identities. Programs that hold one package at two versions are compiled in two
  build programs' graphs, `<group>-<digest>`, named by those versions; a development
  dependency's program does not move the build's programs to another graph under
  `mcpp test`. `mcpp.lock` records a version only build programs hold as an entry of its
  own, `<name>+b<digest>`, whose `programs` lists them; a conflict inside one program is
  refused naming the program and every requester.
- A platform selected as a series skips a release whose version group a request of the build
  does not admit: the build is planned again with the series below it, and the report names
  the release and the request (SPEC-013 §14). With no release of the series left the build is
  refused (`platform-version-group`), listing each release and the request that refused it. A
  release written exactly, or recorded in `mcpp.lock`, is taken as written. Before, the
  series' newest release decided, and a platform release that moved its group stopped every
  project that selected the series.
- The launchers `mcpp pack` writes (`bin/<name>.exe`, the single-file launcher) build on
  `mcpplibs.os` 0.4.6, mcpp's own release (0.4.4 in 2026.11.18.1);
  `.github/tools/check_version_pins.sh` holds the two equal. A launcher is built over the
  platform of the rows openkal serves, whose plugin now resolves its build dependencies
  apart from the launcher (mcpp#972).

### Fixed

- A dependency a merge moves to another version is walked as its first version was: its
  dependency tables by the row it is built for, with the features its edges forward, and its
  `[build-dependencies]` as its own build program. The merge's walk read `[dependencies]`
  alone, so the new version's build program was never resolved, its requests lost their
  side, and the build program of the version that left stayed in the build and in
  `mcpp.lock`. The requests the version that left made are withdrawn with it.
- A capability a package of the target requires (`requires` with `[defaults."<capability>"]`)
  is answered by the target's graph: a package only a build program holds answered it, and
  the default the package states was not added to the target (SPEC-002 §3.6).
- A target row the package index's platform column listed after the local copy of the index
  was taken was refused as an unknown target until `mcpp index update`: the miss did not reach
  the refresh policy. A row the local copy does not list, and that is refused without it (one
  the engine does not know, or a `planned` one), now refreshes the index as a dependency's miss
  does (`--offline`, `[index] auto_refresh`, the debounce, one sync per command) and is looked
  up again; the refusal says whether the index was refreshed, and why not (mcpp#967).
- On a Windows host the `std` module of a base package that supplies libstdc++ (the Hurd and
  Haiku rows of mcpp-platforms) was precompiled with neither the base's `include_dirs` nor
  `-nostdinc++`, and stopped at `'bits/stdc++.h' file not found`: the words that close the
  clang driver's own search and name the C++ layer's headers were written only when the
  toolchain payload had a driver configuration file to bypass, and the Windows LLVM payload has
  none. They follow the layers on every host: `-nostdinc++` and the base's directories for a
  base's C++ layer, `-stdlib=` naming its library, and `-nostdinc++` and `-nostdlibinc` for
  the layers the graph supplies; only `--no-default-config` follows the file (mcpp#965).
- A header edit rebuilt nothing on a Visual Studio without English resources: the files a
  cl.exe compile read came from its `/showIncludes` lines, whose prefix is a string of the
  installed language (`注意: 包含文件:`), and `VSLANG=1033` cannot make it English (mcpp#970).
  They come from cl.exe's `/sourceDependencies` record, the same in every language and console
  code page, whose paths the executor gives ninja as lines of its output (`deps = msvc` with
  mcpp's prefix `mcpp.inputs:`, SPEC-011 §5.1): ninja's reader of a Make rule ends a name at
  `'`, `&`, `;`, `^` and a backquote, which a Windows path may hold. A header under the build
  directory keeps its spelling, letters beyond ASCII included, so a generated header is the
  node its generator writes. A record that cannot be read fails the compile with the reason.
- A cl.exe failure on a Chinese console ended mcpp with `internal: unhandled exception:
  [json.exception.type_error.316] invalid UTF-8 byte`, and its diagnostics were unreadable:
  cl.exe, link.exe, lib.exe and rc.exe write their text in the code page of the console they run
  in, and mcpp read it as UTF-8 (mcpp#970). The executor reads their text in that page (with no
  console, the system's ANSI code page) and writes it on as UTF-8 (SPEC-012 §5), and every
  document that carries a program's text writes a byte that is not UTF-8 as U+FFFD: the result,
  the events, the protocol envelopes (`mcpp.build-database` included) and a test run's records.
  A cl.exe `note` in `result.json` carries the location of its file, and the advice for a header
  a dependency lost names it in every language (`C1083`, whatever the quote marks and the space
  around its colon).
- A response file on a link line under the MSVC dialect is read by link.exe's rules (those of
  `CommandLineToArgvW`): the files it names by native paths are inputs of the link, where they
  were read as a GNU driver reads one, a backslash taking the next character (mcpp#931).
- A build interrupted in another process space -- a container job that reuses the working
  directory, a rebuilt development container, an agent's sandbox session -- could never be
  continued, `mcpp clean` included: `previous compiler unit is occupied or unknown` (mcpp#952).
  An observation now has four answers: a unit is empty, occupied, not yet decidable, or not
  observable from this process space (openkal 0.26, clause 7.18). An unobservable unit of a
  generation whose owner and helper locks are free -- locks of the file system, shared by every
  process space that shares the directory -- is settled as abandoned, its unpublished outputs
  discarded, and the build reports `degraded` (`compiler-run/unobservable`) once. A refusal for
  occupied or undecidable units names their number, the state directory and the way out
  (`[compiler-run-occupied]`). `mcpp clean`, `--stale` and `--older-than` retire a
  configuration's compiler runs before removing it. The owner's refusal of an admission names its
  condition; every helper return other than the compiler's status or a cancellation names the
  step that ended it. Where the system gives nothing to declare a unit from, the build compiles
  without units and says so once (`compiler-run/no-unit`).
- A start the system refused for the size of its arguments and environment reported `Cannot
  allocate memory`, from a bound of 512 elements in the kernel layer: 520 `[build] defines`
  could not compile (mcpp#958). mcpp builds against mcpplibs.os 0.4.6 and openkal 0.26, which
  keep no bound of their own, and the refusal reads `cannot start '<program>': the request is
  larger than the system admits (N arguments, A bytes; M variables, E bytes)
  [spawn-too-large]`.
- `mcpp publish` and `mcpp emit xpkg` wrote a descriptor that nothing read: a table of
  modules, version dependencies and run-time requirements with `manifest = "mcpp.toml"`.
  `mcpp xpkg parse` refused it for its missing `sources`, a consumer could not depend on
  it, and `mcpp new --template` refused it as an inline recipe (mcpp#960). A descriptor's
  `mcpp` field has two forms (SPEC-001 §3.5): the pointer form names the manifest inside
  the payload, the inline form is the manifest of a payload that carries none. Both
  commands write the pointer form, `mcpp = "*/mcpp.toml"`; the manifest alone states the
  modules and the dependencies. The six places that read the field read it through one
  function (`mcpp::pm::descriptor_manifest`), and a table that names a manifest is refused
  with the line to write in its place.
- A build that takes a library through `[build-dependencies]` was refused for a version
  the resolver itself had chosen: `openkal-macos 0.23.5 is in this build, and the platform
  ... is a version group that names openkal-macos 0.23.4` (mcpp#956). The group's version
  was written into the request and went no further: a second request of the package was
  merged with the ranges as written. The group's constraint is now a constraint of the
  request and enters the resolution record and every merge, so the requests of a package
  are answered by one version in whichever order they arrive (SPEC-013 §7.5). A refusal
  lists every request and its requester.
- A package reached only through build dependencies is a module of a build program, built
  for this machine, and its `[target.<selector>.dependencies]` were read by the build's
  target. They are read by the row the package is built for (SPEC-004 §4.8): crossing to
  another system no longer resolves the target's implementation of a layer for a build
  program's library, and `mcpp.lock` records the package the build program links. A
  package both sides ask for makes each side's requests.
- The build programs' graph looked for a project's local index beside itself:
  `[indices] x = { path = "<relative>" }` was copied as written into a manifest in another
  directory, and a build dependency from that index was `no package found for exact
  selector`. The path is written as the project's manifest resolves it.
- A macOS or iOS row on a host that is not macOS was refused by `mcpp run` and `mcpp test`
  before the predicate that decides whether an artifact runs here, whatever runner was
  declared for it: `cannot run ... artifacts on this host: macOS runs only on macOS`
  (mcpp#957). The branch named a system in the engine and is removed; these rows are
  decided as every row is, by the row's execution system and the runner or execution host
  stated for it (SPEC-016 §6). The system-names check counts a triple's system predicates
  (`is_apple`, `is_ios`, `is_android` and their like), so such a branch does not return.
- `mcpp new --template <package>` refuses a package for the directory it lacks,
  `templates/` beside its manifest, and names the directory it looked for. It refused an
  inline descriptor for its form, and found the package root by a rule of its own that
  ignored the descriptor's pointer.
- A file a link flag names in an option's value was no input of the link:
  `--js-library=<file>`, `-Wl,--version-script=<file>` and `-Wl,-force_load,<file>` could
  change and `mcpp build` reported nothing to do (mcpp#931). A link word's candidates are the
  whole word, the part after `=`, each `,`-separated segment and, under the MSVC dialect, the
  value of a `/` option; an absolute path that names a regular file or a file an action
  declares is an input (SPEC-004 §8.1). Where the linker writes what it read
  (`--dependency-file`: GNU ld from 2.35, gold, ld.lld), the link edge records it as a
  compile edge records the compiler's report, so a library found through `-L`/`-l` relinks
  the program when it changes, and one that is gone links again and is named by the linker. As
  for a compile, a program changed outside the build is linked again. Whether a linker accepts
  the option is measured once and kept in the probe cache. A project whose `[build] ldflags`
  name `--dependency-file` keeps that file, the linker writing only one; mcpp adds no option of
  its own, and the build reports that the link's record holds only the files its words name
  (`build/link-report`).
- Every member of a workspace whose root states `[workspace.target.<selector>.abi]` was
  warned that it declares `[target.<selector>.abi]`, which only the root decides: a build of
  about 60 members for wasm32-emscripten printed the warning 262 times (mcpp#954). A
  conditional row records whether it is the package's own or inherited from a workspace; a
  row inherited from this build's workspace is the root's statement and is not reported. A
  member's own table is reported once when it is reached as a dependency, and the warning
  names the manifest that states it.
- A plugin's library could not reach its own program: `mcpp::dep_bin` answered the path in
  the build program of the package whose edge named the plugin, and `""` one package away,
  through a framework, with nothing said (mcpp#955). A tool a feature declares
  (`[features.<f>] tools`) reaches every build program that links the package's library with
  the feature active (SPEC-007 R6.3), so a multi-step action is a program the plugin carries.
  A tool no edge and no feature declares is reported (`build-program/undeclared-tool`) with
  the line that declares it.
- Under clang's two-phase schedule a dependency's cache entry was filled only when the build
  imported every module of the package: the BMI is compiled on an edge of its own, which the
  object does not wait for, so a module no unit imported had no BMI, and the fill was refused
  (`bmi cache populate failed for openkal@0.26.0: expected build output missing:
  .../openkal.time.pcm` in mcpp's own build). A fill asks for every BMI of its package, under
  the default goal and under the goals a command names (`mcpp test`, the build programs' graph).

## [2026.11.18.1] - 2026-11-18

### Fixed

- A FreeBSD row built on a Windows host named its program `<name>.exe` and its archives
  `.lib`: the engine named artifacts by a branch per system, and a built-in row without a
  branch took the host's naming (21 rows of the snapshot: FreeBSD, bare metal, iOS). A
  row's `object-format`, `exe-suffix` and `shared-suffix` are read from data in three
  steps: the row, its system, the convention of the object format (SPEC-016 v1.5). The
  built-in rows and a platform's rows share the reading, the engine names no system for
  it, and the host's naming answers only for a triple that is neither a row nor of a
  system the table states. Measured in mcpp-platforms' CI, where the build finished and
  no `bin/hello` existed. The names of the other built-in rows are unchanged (the rows
  snapshot).
- e2e 1116 (a row of another ELF system on a host of any format) ran on Linux hosts only:
  its capability, `llvm`, is a Linux one. It runs wherever the LLVM payload is, and holds
  the program to the row's name.

### Added

- `[[platform.system]]` accepts `object-format`, `exe-suffix` and `shared-suffix`: what
  the system's rows share. A row's own statement precedes them. A `[[platform.define]]`
  row may leave `object-format` unstated: it is then its system's, then ELF. The
  built-in table states `pe` for Windows and `mach-o` for macOS this way, and the
  suffixes of the ok images and of `wasm32-emscripten` on their rows.

### Changed

- `mcpplibs.openkal-platform@0.29.2` is the default platform of the rows openkal serves
  (0.29.1 in 2026.11.17.2). It states the hosts of each runner, so a row the machine starts
  itself, `x86_64-windows-musl` on a Windows host, runs with no runner; a project no
  longer states the release to get that.
- The FreeBSD rows link on a Windows host with the FreeBSD sysroot packages' revision 2
  (xim-pkgindex): FreeBSD's crt objects and static archives hold zlib-compressed debug
  sections, which the lld of the Windows LLVM payload, built without zlib, does not read;
  revision 2 holds them decompressed. No change of mcpp.

## [2026.11.17.2] - 2026-11-17

### Added

- `[profile.<name>] bmi_cutoff = "ignore-locations" | "exact"`, and
  `MCPP_BMI_CUTOFF` for one run. With GCC, a line inserted where no recorded
  entity follows it changes a BMI's line maps and nothing else; under
  `ignore-locations`, the default, the previous BMI is kept and its importers are
  not compiled. Their diagnostics and debug information name the earlier lines
  until they are compiled for another reason. A BMI that names
  `__builtin_LINE` or `__builtin_source_location` (a template's body that reads
  its line), and a graph compiled with `-fcontracts`, are compared exactly;
  `mcpp pack` uses `exact` where the profile carries debug information; an
  `exact` run first removes what an earlier run kept (SPEC-018, mcpp#946 O2,
  e2e 1110).
- A build states what its BMIs did, one line each: which changed, so that their
  importers were compiled again, and which were kept with earlier lines. The
  build directory records it in `bmi-changes.tsv` and `bmi-kept.list`
  (mcpp#946 O6).
- `mcpp publish --tag <template>` (`{version}`, `{name}`, `{namespace}`;
  `v{version}` without it), and `mcpp publish --workspace` or `-p <member>`
  repeated: one archive and one descriptor per member in the workspace's
  `target/dist`, with `SHA256SUMS` (mcpp#947).
- A private module fragment is built as a unit of its own (`private-fragment`, on by
  default): the text before `module :private;` is the interface unit and the fragment an
  implementation unit of the same module, both naming the file as written through
  `#line`. An edit of the fragment compiles that unit and no importer -- measured with
  clang 23.1.3, which otherwise compiles every importer, and with gcc 16.1.0, which does
  not build a fragment as written at all. A fragment that reads what is local to the
  interface (a macro of the purview, an unnamed namespace, a namespace-scope `static`,
  a using-directive) is built as written, with the line that decided it.
  `[build] private_fragment = "unit" | "as-written"`, `MCPP_PRIVATE_FRAGMENT`
  (SPEC-019 §5, e2e 1112, 1113).
- An object compiled to the bytes it had is kept, and nothing is archived or linked for
  it (`keep-object`; mcpp#946 O5). Comparing an object costs 0.29 ms against 0.8-1.45 s
  for a link of mcpp's own programs; `--verbose` counts the objects kept.
- The previous BMI is held, compared and put back by the executor of the compile edge,
  not by a shell fragment of the generated command: a Windows host ends a rebuild at an
  unchanged interface as every other host does (mcpp#946 O7, e2e 1111). The internal
  `mcpp bmi-equal` is gone with the fragment that called it.
- A build says once, of a module that is one file and that at least five units import,
  that its bodies are compiled with its interface and what ends that (SPEC-019 §6,
  e2e 1114).
- `MCPP_BUILDOPT=off`: the standard build for one invocation -- nothing kept, no other
  shape of the graph, sources built as written.
- `mcpp.buildopt` (`modules/buildopt`): everything mcpp does to a build beyond what the
  compiler and ninja do, in one package -- the register of its entries with their level,
  default and parameter (`registry`), which previous file of an edge stays (`keep`, and
  `keep.gcm` for GCC's BMI format), the shape of the module edges (`schedule`, from
  `src/build/schedule/policy.cppm`), the units a source is built as (`source`), and what
  a build says of its rebuild (`advice`). Its README lists the entries.
- SPEC-019, build optimizations; chapters 13 (code and project style) and 26 (build
  optimizations), in both languages.
- SPEC-018, the rebuild of modules.

### Changed

- xlings 2026.11.17.2. A symbolic link to a directory extracted on Windows is a
  directory link (openxlings/xlings#719), which the NetBSD and OpenBSD sysroots need on a
  Windows host. A home reached through a symbolic link is the home it was created as
  (openxlings/xlings#720): an install through the link no longer leaves the home's runtime
  links and a toolchain's interpreter naming the link.
- mcpp pins ninja `1.12.1-mcpp.1`: ninja 1.12.1 with the correction of
  ninja-build/ninja#2662, where loading a dyndep file while an edge finished
  invalidated the iterators of the loops finishing it. On a project of 150
  members a workspace test ended with a compiler crash while reading a module,
  or with no failed step named. A home that holds another ninja installs the
  pin beside it on its next run; where the index it reads does not list the pin,
  it takes 1.12.1 and says what that lacks. A build takes the pinned version
  from a store that holds several (mcpp#945).
- A sibling `path` dependency that states no `version` is published under the
  sibling's own version; before, it was refused. An archive, its top directory
  and its descriptor are named by the package's identity
  (`mlibs.math-0.1.0.tar.gz`, `mlibs.math.lua`); a package with no namespace is
  named as before. A generated descriptor states `namespace` and a one-segment
  `name` (SPEC-001 §3.2), where it stated the fully-qualified name (mcpp#947).
- A platform's runner is taken on the hosts it states (`runner.hosts`). On
  another host the row runs as a row without a runner: directly where its
  system is this machine's, refused for the reach elsewhere, naming the hosts.
  A Windows host was asked to enable the Wine runner of `x86_64-windows-musl`
  (SPEC-013 §10, e2e 1109).
- The platform the engine's target table selects is
  `mcpplibs.openkal-platform@0.29.1`.

### Fixed

- A target of an ELF system other than Linux built on a macOS or a Windows host took
  the host's link line and the host's SDK: `x86_64-openbsd` and `x86_64-freebsd` on macOS
  linked as Mach-O (`ld64.lld: error: unknown argument '--disable-new-dtags'`),
  `x86_64-netbsd` compiled against the macOS SDK (`use of undeclared identifier
  '_CTYPE_BL'`), and `x86_64-freebsd` on Windows linked without its sysroot. A target that
  parses is ELF unless it says otherwise, and the macOS SDK is the sysroot of a Mach-O
  target only.
  Measured after the release in the CI of mcpp-platforms: the NetBSD and OpenBSD rows
  build on macOS and Windows hosts and the FreeBSD rows on macOS hosts. On a Windows host
  the FreeBSD rows compile and do not link: FreeBSD's `crtend.o` and `libgcc.a` hold
  zlib-compressed debug sections, and the lld of the Windows LLVM payload is built without
  zlib. e2e 1116 does not run on Windows hosts (its LLVM capability does not hold there),
  so this was not seen before the release.
- Members of a workspace share a build directory, and a package's units had another
  command line under each member: the include directories of its dependencies came in
  the order the root's graph was walked, and its features' `-DMCPP_FEATURE_*` in the
  order they were activated. The set was the same; every member compiled the package
  again. Measured on a workspace of 31 members: 753 of 3544 edges differed between two
  members by order alone, and a run with no source changed compiled them (`command line
  changed`, 2779 times). Usage is carried dependencies first, and the defines are in the
  order of their names; the same two members then differ in no edge (mcpp#945, e2e 1115).
- An install that comes upon a record of the home with no registration says what it
  repaired, whichever install it is: an upgraded home's first is the pinned ninja.
- GCC's module scan wrote its output over the unit's object, emptying it on every scan.
  The scan writes a file of its own.
- With GCC the BMI cutoff had no effect on a host whose time zone is not UTC:
  the stamp `localtime:` carries the zone's abbreviation, and a stamp was masked
  only where it ended in ` UTC`. A touched interface compiled every importer.
  The stamp is masked to its terminator (mcpp#946 O1).
- A build that ninja ended without naming a failed step states how ninja ended:
  its status, the signal, or the NTSTATUS, and whether the ninja it ran is the
  pinned one (mcpp#945).
- `--strict` names the key it refuses, where it printed the registry's example
  (`mcpplibs.cmdline = "0.0.2"`) for every quoted dependency key.
- A `[target.'cfg(...)'] platform` whose selector names a layer (`c-abi`, ...)
  is warned of: a layer is what the selected platform states (SPEC-013 §3.1).

## [2026.11.17.1] - 2026-11-17

### Added

- `runner = true` and `runner = false` in `[target.<selector>]` are
  `{ enabled = true }` and `{ enabled = false }`: the consent to use the runner
  a row's data states. The refusal of a runner that is not enabled names this
  spelling and, for a platform's row, `[target.'cfg(platform = "<name>")']
  runner = true` for every row of the platform (SPEC-013 §10, e2e 1092).
- A `[runtime] deploy` entry is a path or a table, and its `from` is a glob of
  the engine's one dialect (`*`, `**`, `?`, `{a,b}`). `"share/data.bin"` is
  `{ from = "share/data.bin" }`, placed beside the program; a match is placed
  under `to` at its path below the glob's fixed directory, so
  `{ from = "share/vulkan/icd.d/**", to = "vulkan/icd.d" }` keeps the tree; and
  `name` renames the one file `from` matches. A glob that matches nothing, or a
  `name` over several files, is refused naming the package and the entry. The
  globs are expanded each time the build is planned, and a copy that is no
  longer placed is removed from beside the program. `deploy_files = [x]` is
  `deploy = [x]`. Descriptors read the same entries (design 2026-11-16 §4.1).
- `[package] license_files` names a package's license and notice files, and
  every `mcpp pack`, in every mode, stages them for each package of the
  program's graph under `share/licenses/<package>/` with the role `metadata`:
  static libraries included, which carry the obligation as shared ones do. A
  package that states none uses `{LICENSE,LICENCE,COPYING,NOTICE}*` at its
  root; a package for which nothing is found is named in the report. This
  replaces the search that ran only in `self-contained` packs, under seven
  fixed names, and said nothing when it found none; that mode still looks for
  the default files beside the shared objects it bundles that no package
  declares, and names those without (design 2026-11-16 §4.3).
- `mcpp run --file FROM[=TO]` (repeatable; dirun's spelling) and `[test]
  files` (in the `deploy` entry grammar, with `[target.'<sel>'.test] files`)
  name the files a run finds in its working directory. With them, a program
  runs in a directory of the build tree, `run/<id>/`, into which they are
  copied: removed after `mcpp run`, removed after a test program that passed
  and kept, and named, after one that failed. Without them, a program runs
  where mcpp was started, as before. A runner receives them as `run_files` in
  `MCPP_RUN_CLOSURE` (schema 2) and in `MCPP_RUNTIME_FILES` beside the runtime
  files, so a runner whose program has a file system of its own delivers them
  beside the program (design 2026-11-16 §5, §7).
- A platform package's index entry lists the rows it serves,
  `platform_rows = { "x86_64-uefi", ... }`, and a row the built-in table has no
  platform for takes that package as a series (`<ns>.<name>@*`): `mcpp build
  --target x86_64-uefi` needs no `[target.x86_64-uefi] platform`, a `planned`
  row such as `i686-linux-musl` builds once a platform claims it, and so does a
  row the table holds with no platform and no built-in provider here, such as
  `x86_64-freebsd`, rather than being completed to a sibling row. A row the
  table answers, a host row included, is unchanged, a project's own statement still comes
  first, the project's `[indices]` rank before the shared ones, and the report
  names the source `index`. The entries are read once per command, and only
  for such a row (design 2026-11-16 §6.2, SPEC-013 §14).
- An inline table may span several lines, carry comments and end with a comma
  after its last pair, as TOML 1.1 allows, in every TOML file mcpp reads; a
  pair stays on one line. `mcpp add` and `mcpp remove` replace and erase such a
  value whole, and `mcpp index pin` refuses one, saying why (#928, #929).

### Changed

- A row whose executable suffix is part of loading its programs states
  `exe-suffix-fixed = true`, and a name template keeps that suffix: a build
  program's `artifact_name("exe", "{name}")` names the Web row's launcher
  `app.js` beside `app.wasm`, where it was a bare `app` that neither node nor a
  browser loads, and `{name}.js` gives `app.js`, not `app.js.js`. The built-in
  `wasm32-emscripten` row states it; a platform states it for its own rows.
  The engine reads no system name for this (design 2026-11-16 N48).

### Fixed

- A platform package's `[[platform.system]]` is read: the manifest refused the
  array of tables before the platform reader saw it, so a platform could define
  rows for a system but not state the system (`uname`, `resources`,
  `command-scripts`; SPEC-016 §2.3).
- A test plan that configures a package otherwise than `mcpp build` (its
  `[test] features`, or a dev-dependency entry that asks a package the
  manifest also depends on for features) builds in a directory of its own
  (#945). The two configurations shared one directory, whose module
  interfaces and objects are named by module and package, and compiled each
  other's files again: three compiles of one module per `mcpp test
  --workspace`, and on Windows a rewrite of an interface another compile had
  open. Each configuration now compiles once (e2e 1107).
- A file a build program writes again with the same content keeps its time,
  so a program that writes its outputs on every run does not recompile what
  imports them (#945).
- A failed build whose ninja output names no failed step prints ninja's last
  lines rather than a bare `error: build failed` (#945).
- A base package whose C++ layer another package supplies (a provider's
  `layers`, a dependency's `provides`) no longer puts its `ldflags`, its C++
  library's, on the link: a NetBSD program built with libc++ from source also
  named the base's libstdc++, and carried two C++ runtimes (SPEC-002 §2.5,
  e2e 1108).
- A `cfg(...)` table names the platform of a row only that platform defines:
  `[target.'cfg(any(os = "netbsd", os = "openbsd"))'] platform = ...` was
  refused as an unknown target, because the selection read only tables keyed
  by the triple. A selector is answered by the triple's own words
  (`<arch>-<os>[-<env>]`) until a row defines it (SPEC-013 §3.1, e2e 1040).
- A package whose version directory holds a `mcpp.toml` is rooted there,
  whatever directories lie beside it: an OpenBSD sysroot, which holds only
  `usr/`, was taken for an extracted tarball, its manifest was lost, and the
  build judged `usr/` a library prefix ("no crt1.o").

## [2026.11.16.1] - 2026-11-16

### Changed

- The bundled xlings is 2026.11.16.1. On Windows it replaces a SubOS
  description while another process reads it, where a concurrent install
  failed with `Failed to write file: ...\.xlings.json` (xlings#715), and a shim
  passes an argument holding `"`, `&`, `%` or `^` whole.

### Added

- `[target.'<sel>'.test] discover` selects a package's test programs by
  target: its globs join `[test] discover` for the targets the predicate
  selects, and a `!` glob removes tests there. A package on the Web holds a
  test that needs a native-only dev-dependency without a second package (#942).
- `[test] features` names the features a package's own test build turns on.
  The tests are a consumer of the package and this is their request: `mcpp
  build`, the programs the tests run and every other consumer keep the
  package's defaults, and in a workspace each member's request stays on its own
  edge (#941).
- `x86_64-linux-android` runs in the Android Emulator on an x86_64 Linux
  machine, once enabled: dirun (>= 0.4.0) boots the API 34 system image
  through the image package's profile, and the target's runs do not overlap.
  A provider's runner states `exclusive` (G7).
- `mcpp::runner_spec` states a runner in a build program as the table of
  data: `.arg()`, `.require()`, `.hosts()`, and `host`, `longlived`,
  `exclusive`, `enabled` (protocol 19). `{pkg:<name>}` names a program outside
  a package's `bin/`, installed by the first run. A name stated by
  `runner_spec` and by the token calls is refused (R2).
- A runner states `enabled = false` when its first use fetches a whole machine
  image or an emulator, or leaves state outside the build tree and the package
  store. `mcpp run` refuses it with status 2 and `mcpp test` leaves the tests
  built and not run, naming `[runner-not-enabled]`, the packages its first use
  installs and the ways of enabling it; nothing is installed first. A table
  without `cmd` in `config.toml` or the project enables it (`runner = { enabled
  = true }`), `MCPP_TARGET_<TRIPLE>_RUNNER_ENABLED=true` enables it once, and
  `mcpp run --runner <name>` enables the runner it names. A runner whose `cmd`
  a nearer tier replaces is enabled unless stated (R1).
- The Windows rows on an x86_64 Linux machine state Wine as their runner
  (`xim:wine@11.0`, `host = "same-arch"`), not enabled by default (X1).
- A named runner takes the table of the default runner (`runners.<name> = {
  cmd = [...], longlived = true, enabled = false }`) and merges by the same
  rule; `longlived` states in data what `runner_longlived` states in a build
  program. A provider's runner states `host` and `enabled` (R2).
- The execution table (`[[platform.executes]]`, SPEC-016 §2.4): a machine runs
  the programs of another architecture where it is stated, `linux-x86_64`
  executing `i686`. There a `same-arch` runner is built for the artifact's
  architecture and started on this machine, and a launcher whose package lacks
  this machine's architecture takes one the machine executes: an i386 image
  runs on x86_64 Linux through the i686 runner (design 2026-11-15 N23).
- A row's `companions` (`.wasm` on wasm32-emscripten): removed before each
  link, staged when the link wrote one, not an error when absent. A clean pack
  with `-sSINGLE_FILE=1` failed, naming the missing module, and an earlier
  link's module was packed beside a launcher that embeds its own (N33).

- `mcpp::pack_program("<program>")` (build-program protocol 19): a pack-format
  provider states the program of the package being packed that it assembles
  from, and `mcpp pack --pkg-format <format>` with no program named packs that
  program. A program named on the command line outranks it; providers that
  state different programs, or a program the build does not have, are refused
  by name (design 2026-11-15 N30).
- A pack whose format provider submitted nothing lists, in the refusal, the
  warnings the provider stated in that pass (`mcpp::warning`, `mcpp::report`)
  as its reasons (N30).

### Changed

- A wasm32-emscripten build whose project states no `[abi] exceptions` uses
  WebAssembly exception handling, the row's `exceptions = "wasm"`: a C++
  exception is caught, and `setjmp`/`longjmp` follow the same model. The SDK's
  default left catching off. `exceptions = "js"`, `true` or `false` states
  another model or none (N26).
- A package that carries its runner (`--mode self-contained`) starts only the
  runner it carries for this machine, and a machine it holds none for exits
  with status 126, naming the machine and the systems the package holds. The
  POSIX and the Windows launcher fell back to a runner on `PATH`, which ran
  another release's runner (design 2026-11-15 N20).
- The POSIX launcher names the system by the system table's `uname` column, so
  a FreeBSD machine finds `libexec/<runner>/freebsd-<arch>/`; it looked for
  `FreeBSD-<arch>` (N20).

### Fixed

- A single file named for a system where the platform's runner does not exist
  (`--systems macos` for an x86_64 image whose platform names no
  `macos-x86_64` runner host) is refused before the build, by the reading
  `--systems all` applies to leave it out; it was refused after the build.
- `mcpp test --guide` reads the frameworks from the resolved graph and plans,
  scans and builds nothing; at a workspace root it names the frameworks of
  every member. It planned and built the whole workspace first (#932).
- `mcpp test` over several members plans a configuration group's programs
  together, as `mcpp build --workspace` does. Each member's programs were
  planned alone, with that member's features for the packages it shares, and
  rebuilt a shared module into the group's directory: three compiles of one
  unchanged module in a run, and on Windows a failed rewrite of a module
  another process had mapped (#936).
- Under `bmi_schedule = "on"` with GCC a link holds a permit of the build's
  compiler limit. Ninja runs six jobs per compiler there and only compilers
  were bounded, so links that became ready together all ran at once: mcpp's
  26 test programs relinked together at 1 to 1.8 GB each and a 16 GB machine
  ran out of memory. A POSIX link is published through a temporary name by
  `mcpp link-output --temporary`, one command, so the permit is held until the
  artifact is in place.
- A `sources` entry without a pattern that names no existing file is an error
  naming its table, and a warning in a package fetched into a store. It was
  skipped, and the build failed at an importer of its module (#938).
- On Windows a runner named with a directory and no suffix (`../tools/x`)
  takes the system's suffixes as a bare name does; it could not be started.
  A `.bat` or `.cmd` program, which the system starts through its command
  interpreter (the system table's `command-scripts`), is refused an argument
  holding `%`, `^`, `&`, `|`, `<`, `>`, `"` or a line end, which the
  interpreter rewrote or ran as a command (R2).
- A name a build program, this machine or the project states for a program
  (`mcpp::artifact_name("exe", "{name}")`) is followed on a built-in row as on
  a platform's: a program named `cmd.exe` was `cmd.exe.exe` on
  x86_64-windows-gnu and `cmd.exe` on x86_64-windows-musl (design 2026-11-15
  N9).
- A linked program is written under a temporary name that keeps its extension
  (`<dir>/.<file>`, then renamed). DJGPP's driver names a second file after the
  output's extension, so `<out>.tmp` left two programs in `bin/` on
  i586-dos-djgpp (N9).
- The carrier of an image whose row the built-in table keeps planned and the
  project's platform lists with its toolchain is built (an i686 image's
  i686-linux-musl runner); it was refused as a row this mcpp builds no program
  for (N23).
- `[resources]` and the application manifest are compiled only for a PE row
  whose execution system reads them, the system table's `resources = true`
  (the built-in `windows` entry); the UEFI row, a PE image the firmware
  loads, failed the build with them (N16).
- Two `[build-dependencies]` requests of one package that no version
  satisfies are refused as such, naming both requesters, the merge's reason and
  the `override` line. The engine tried to rename the second copy's modules,
  which does not separate a build program's modules, and failed on the
  requester's sources with a message about staging (a project asking for
  `mcpp:plugins` 0.21.0 over a platform asking for 0.20.0: `stage: no source
  files found under '<platform>'`) (design 2026-11-15 N29).
- `mcpp pack --all-programs` of an ok image gives every program its own pair of
  launchers, `bin/<name>` and `bin/<name>.exe`; only the chosen program had them
  (N11).

## [2026.11.15.1] - 2026-11-15

### Added

- `[test] split = "auto"` divides a listed case longer than its share by the
  cases it declared, as the run store measured them (SPEC-017 O10, P4.3), when
  the program's selection excludes and selects where declared (mtest 0.9.0):
  `<program>/<file> [<case>] (i/k)`. Each part but the last selects the cases it
  was given where they are still declared (`?<id>`); the last selects the case
  without them (`!<id>`), so a case no run measured runs once. A division is
  kept while it pays: the cases of one case may share what the first fills, and
  each part pays it again (`e2e/openkal/sets`, 1375 s whole, took 909, 1109 and
  1306 s as three parts). Each part records the case it divides (`divides`); a
  case is divided once to be measured so, then only while its longest part took
  at most four fifths of the case whole, and is estimated by its whole run.
- `[profile.ci]` in this package's manifest: the tests as CI builds them, -O0
  without debug information (the library and its unit tests: 8988 s of compiler
  time at the default release profile, 4183 s with it).

### Changed

- The built-in platform of the ok images and of the musl identities is
  openkal-platform 0.28.0 (was 0.27.1), the group on openkal 0.25.3. A project
  that names openkal 0.25.3 builds for `x86_64-openkal` without stating a
  platform; with 0.27.1 the group's openkal 0.25.0 refused it. The release's
  rows `i686-linux-musl`, `i686-openkal`, `x86_64-uefi` and `i686-dos-musl` (a
  technical experiment) are planned in the built-in table and are served when a
  project states the platform (`[target.'cfg(os = "linux")'] platform =
  "openkal-platform@0.28.0"`).
- `mcpp new` scaffolds tests with mtest 0.9.0, the version this package's own
  tests use, so a new package's long cases are divisible by the cases they
  declare.
- The run store's case durations are kept by program and case id; two programs
  with a case of one name (`layers`, `sets`) read each other's.
- CI: the archive stage reuses main's test build: an artifact of its build
  directory with the blob of each tracked file, whose unchanged files are given
  a time older than every output (`.github/tools/source_mtimes.py`); the tests
  are built with `--profile ci` on Linux, macOS and Windows; the target-matrix
  scan builds its cells side by side (`MATRIX_JOBS`); a cancelled run's
  `coverage` job no longer waits for a runner and holds the concurrency group
  (it held it 9.1 minutes in run 43599371222).

### Fixed

- An install for a project takes the home's state turn: it saves the home's
  environment (`subos/default/.xlings.json`) as well as the project's, and with
  the turn in the project's directory it collided on Windows with an install of
  another project ("Failed to write file"). One turn per home orders both.
- `mcpp pack --pkg-format polyglot --systems all` leaves out the systems a
  polyglot file is not started on: openkal-platform 0.28.0 names `uefi-x86_64`
  and `dos-i686` among its runner hosts, and the pack refused ("a polyglot file
  holds no program of uefi"). They are reported as not covered, with
  `--pkg-format single-file` as the way to make them; naming one of them
  explicitly is still refused.
- A host tool built by two builds of one home at once is published by both:
  each writes through a temporary of its own (`mcpp.build.stage`), and a store
  entry already equal to the tool is published. With one temporary name for
  every writer, one removed the other's before its rename ("publishing host
  tool ... failed: No such file or directory", the target matrix's cells side
  by side).

## [2026.11.14.1] - 2026-11-14

### Added

- A build program reads `MCPP_TARGET_SDK`: the Apple SDK directory the link
  names with `-isysroot`, empty when the link names none (`target_sdk()` in
  `mcpp.hostprogram`). The link line and the variable are read from one
  function, so they name the same SDK. A package that supplies its own
  `libSystem` stub for a link without an SDK (a cross link to macOS from another
  host) now has the fact it needs; it used to infer it from
  `MCPP_TARGET_REQUESTED`, which on a Mac with `--target aarch64-macos` said the
  SDK was absent while the link carried it.

### Changed

- The release publishes in the order GitHub mirror, index pull request, then
  GitCode, and mirrors GitCode only when started with `gitcode`
  (`gh workflow run release.yml -f gitcode=true`). A GitHub runner uploaded each
  archive of v2026.11.13.1 to GitCode in about 604 s; the owner mirrors GitCode
  locally with `MIRROR_HOSTS=gtc .github/tools/mirror_res.sh` (docs/92-release.md).
- The release opens the xim-pkgindex pull request itself
  (`.github/tools/index_pr.py`) from the sealed `mcpp-release.json`, with the
  index updater's marker, instead of asking the updater to propose it; the
  updater waited for both mirrors, and its run for v2026.11.13.1 failed.
  `bump_index.sh` is removed.

- A `planned` row is served by the platform chosen for the request when the
  platform's statement lists it with a toolchain (`[platform] targets` beside
  its `toolchain`, or a `[[platform.provider]]` that names one), as by a
  toolchain named for the build. A platform that lists the row nowhere is named
  in the refusal. `--target openkal` with openkal-platform 0.28.0, whose
  targets include `i686-openkal`, was refused on that leg.
- Test discovery leaves out every directory below the package root that holds
  an `mcpp.toml`: such a directory is a package of its own. The default
  `tests/**/*.cpp` compiled the sources of a member suite (`tests/cts/src/main.cpp`,
  the layout mtest states for a suite with outside inputs) as tests of the root.

### Fixed

- On Windows a runner's bare first word is the program with the system's
  suffix (`.exe`, `.cmd`, `.bat`) and never a file without one. A package for
  every system that carries a POSIX launcher beside its program (dirun's
  `bin/dirun` and `bin/dirun.exe`) had the launcher taken, and the run refused
  with `executable format error`.

## [2026.11.13.1] - 2026-11-13

### Added

- `mcpp test` orders a run by the durations its store measured: the tests
  start longest first. `--shard I/N` runs the I-th of N shards, each test
  assigned longest first to the shard with the least measured work, so that N
  machines with one store run every test once; `--failed` runs what the
  store's last run failed (its failed cases, or the program whole when it
  failed outside its cases). `[test] split = "auto"` (and `--split <mode>` for
  one invocation) divides a file the store measured longer than its share of
  the run into groups of its cases. The store's program records state
  `part_of`, and a shard's run states `shard`.
- `mcpp test --no-programs` builds none of the package's programs: the tests
  take each from the environment's `MCPP_BIN_<NAME>`, for a program built
  elsewhere, and one the environment does not name is refused before a test
  runs. With `--no-run --archive` the archive carries none of them and names
  their variables (`named_programs`); its run takes each from its own
  environment.
- Toolchain payloads are data. Which package serves a family for a target on a
  host is the `[[toolchain.payload]]` table of the built-in data, read in both
  directions; `xim:<name>@<version>` accepts any package of the index and
  resolves it as `path:<root>` with the table its `.mcpp-toolchain.json`
  states (schema 2: `family`, `prefix`, `sysroot`, `tools`). A new
  distribution of a known family needs no engine change.
- `[profile.<name>] debug = "lines"` keeps the line tables alone (`-g1`; `/Z7`
  under cl.exe): backtraces and sanitizer reports keep file and line.
- `cfg(interface = "openkal.fs")` selects by the interfaces the resolved
  kernel-abi provider states it provides; `cfg(object-format = "pe")` selects
  by the row's container (`elf`, `pe`, `mach-o`, `wasm`, `coff`).
- A provider entry states `link`, the base and `runner` of the identities it
  serves, over the platform's, in either base. A row a platform defines states
  its link emulation without its machine.
- `[test] programs = "package"`: the package's discovered files are one
  program, linked once, run as one process per file (`tests/<file>`). At most
  one file defines `main`.
- The end-to-end cases are C++ test programs of mtest (`tests/e2e/**`, support
  in `tests/support`); each host's unit job runs them with `mcpp test`. Shell
  scripts remain where a case needs a shell. A case states where it runs and
  what it needs of the machine as attributes of mtest 0.8.0
  (`"x"_test[s::windows][s::msvc]`): the program skips it elsewhere, naming the
  platform or the capability, whichever runner starts it. A job that runs named
  cases on a host that cannot build them (Visual Studio masked, a cross
  toolchain only, a released mcpp) takes them from the test archive build.yml
  writes (`.github/actions/e2e-cases`), and holds each case to its `ok` line;
  `MCPP_E2E_MCPP` names the mcpp such a run tests when it is not the archive's
  own build.
- Two canary projects (`tests/canary/c`, `tests/canary/cxx`) and a nightly
  matrix (`canaries.yml`): every identity a host offers is built, linked
  statically, run, tested and packed, and each cell is compared with
  `tests/canary/matrix.tsv` in both directions.

### Changed

- A test that runs a program of the package (a file it is built from names
  `MCPP_BIN_`) is affected, for `--since` and `--changed`, by a change of any
  source of the package that is not a test's own. An end-to-end test is
  built from none of the program's sources, and a change of `src/` selected
  none of them.
- `mcpp test --archive` runs archived tests on a machine whose toolchain could
  not compile them: a configuration that targets the MSVC ABI with no Visual
  Studio is no longer refused when nothing is compiled.
- CI: the Linux unit and C++ e2e tests are built once beside the build and run
  in four shards assigned by main's measured history (`ci-unit.yml`), and the
  gate left the Linux build job, which it held for 18.6 minutes; the tests are
  archived without the package's program and run, as every unit job's are,
  against the binary the build job made, which no job builds again; every unit
  job orders its tests by that history and re-runs only what a failed
  attempt failed; the macOS 27 image runs the SDK-dependent subset on a pull
  request; `bench.yml` measures the engine alone for a commit whose CI
  passed. The release builds its four platforms at once and creates the
  release with every archive in one job; the ecosystem canaries run only in a
  release started with `canaries`.
- `mcpp new` scaffolds tests with mtest 0.8.5 (was 0.5.2), and `mcpp test
  --guide` suggests it; mcpp's own tests, its modules' tests, the canaries and
  the engine benchmark use it. Its end-to-end outcomes say when an output was
  cut at its limit (mtest 0.8.5). The benchmark times each call by itself
  (`bench::each`): the median as before, with the 95th percentile, the maximum
  and the two slowest calls.
- A configuration's build directory is named by its lineage, which includes the
  base as stated; the evolving parts (mcpp, the compiler build, the standard
  library version, what the base contains) are recorded inside it, a compiler
  build or base contents that differ empty it in place, and the graph runs mcpp
  through the directory's link `engine/epoch-<N>/mcpp`. An upgrade of mcpp alone compiles nothing again
  (measured: 18 of 153 before, 0 after).
- `Finished` states the time spent waiting for a build directory;
  `mcpp clean --report` gives split debug information its own column.
- The test summary divides its time as `Finished` does:
  `finished in 7.77s (plan 2.10s · programs 1.73s · build 1.60s · run 2.34s)`,
  replacing `(build Xs + run Ys)`.
- `[test] programs = "directory"` notes the files it leaves programs of their
  own; a setting that forms no group is a degradation that `--strict` refuses.
- The warning for a configuration built in full beside another states the
  other's size and the command that reclaims it.
- The C environment a kernel-abi implementation presents is chosen by the
  row's container, not its system name; a carrier takes its section directive
  and program suffix from the row.
- `--toolchain` opts a planned row in, as a `[target.<row>]` toolchain does.
- mcpplibs.cmdline 0.0.4: every command's action returns its status.
- CI follows the event: a pull request runs the `pr` set (the cases its
  change affects), and one labelled `ci:full`, a push to main and a run started
  by hand run `full`. Each host's e2e shard count is `mtest ci plan` over the
  measured history of main's stores (`tests/e2e/mtest.toml` `[ci.plan]`), and
  a host the set gives no work starts no shard. Each build job runs the host's
  gate (`e2e/basics`) before its dependants start, and a failed gate cancels
  the run.

### Fixed

- A toolchain payload whose programs start through its home's loader runs on
  the home's C runtime, whatever its name: taken from a store restored without
  the home's loader links (`<home>/abi`), it has the runtime pinned and the
  links made again, as a gcc or llvm payload had. Which payloads run on the
  runtime is read from their programs (`PT_INTERP` inside their provider
  home), not from a list; the emsdk payload restored from a CI cache did not
  start, and was reported as providing no std module.
- `import std` refused for a toolchain whose compiler did not answer the
  question says why (the probe's last line of output), instead of only that
  no std module source was found.
- `mcpp build --message-format json` of an unchanged workspace reports the
  artifacts of the build it replays, as a package's fast path did; it
  reported none, and its envelope carried no record.
- A home whose `registry` is a link to another home's borrows that registry,
  as a home whose `[xlings] home` names it does; whether a home borrows its
  registry is decided once, and every writer of the registry's configuration
  asks it. A borrowing home writes neither the places of the indices, nor its
  `[index.repos]` tables' places, nor its upstreams there. Before, such a home
  recorded its own store in the shared registry, and every later install of the
  shared home went to that store after the home had been removed (`install path
  missing after fetch`).
- Every write of the provider's state takes one turn (`.mcpp-state.lock` in
  the state's real directory, every link resolved): an install, an index
  repository added or removed, the runtime chosen, the sandbox initialised.
  Homes that reach one state through a link take one turn. Before, only the
  installs of dependencies took a turn, in `registry/`, and on Windows a second
  writer's save of the SubOS description was refused (`Failed to write file`).
- A reader of a home's files on Windows opens them shared for deletion, so a
  writer's replacement is not refused for its sake; a writer retries every
  20 ms at most within its two seconds.
- `mcpp test --archive` compiles nothing: no build program or host tool of the
  project is compiled or run, so the tests of an MSVC-ABI archive run on a
  machine without Visual Studio. It asks for none of the platform's link and
  seal programs, and a runner that is the platform's tool is the platform's
  runner for this machine's architecture, made as another architecture's is
  (`okrun` for an ok image). A test run through a runner receives what a
  build's test run hands one (`MCPP_RUNTIME_FILES`, each file named by its
  place beside the program, and `MCPP_RUN_*`); one run directly receives
  neither. Before, every archived program received the list, named by file
  name alone, and `MCPP_RUN_TRIPLE` and `MCPP_RUN_MODE`.
- A case or suite that states its length (mtest `timeout{...}`) raises the
  limit of its process to the sum its cases state, when that is longer than
  `--timeout`.
- `config.toml` is replaced whole: programs started at once on a fresh home
  no longer read a part of another's write (`invalid config.toml: expected
  '='`). On Windows, which refuses a rename over a file a reader holds open,
  `mcpp toolchain default` and the other writers no longer fail with `cannot
  write config.toml`: the writer closes its own reader first and waits up to
  two seconds for the others, and a reader whose open is refused while the
  file is being replaced waits for the replacement as well. The file is
  written as given: on Windows a text-mode write had ended each line in
  `\r\n`, after which a value set again found no `[toolchain]` and appended a
  second one; a `config.toml` an editor wrote with `\r\n` has its value
  replaced where it stands, and an added line ends as the file's others do.
  A `config.toml` that is a symbolic link is written through, and the file
  keeps its permissions.
- `mcpp test` runs a case that holds the machine (P7.1, resource `machine`)
  with no other test beside it: the listed cases of a file that hold it are a
  part of their own (`<program>/<file> (machine)` beside the file's other
  cases), queued last and run alone.
  Before, the resource was recorded and not kept across processes (docs/08).
- A compiler without C++ modules (GCC before 14) builds the C++ units that
  declare and import no module, without module flags, and refuses at planning
  the first unit that needs modules, naming what it needs. Before, the build
  failed on `-fmodules` at the first compile.
- An interrupt asks each running program to end and allows two seconds before
  ending its unit; waits poll without holding the lock. Before, a program
  started by `mcpp __action-stamp` outlived Ctrl-C.
- A cold build (`--cache off`) makes the graph's engine link again.
- A runner named by the environment replaces the requirements of the one it
  replaces.
- A reader of the package index waits for a refresh in progress when an index
  it declares is absent, instead of reporting no local index.
- A provider with `base = "none"` carries the platform's tools its own link,
  seal and runner name; the platform's other rows no longer provision a tool
  only such a provider names. Before, such a provider carried no tool, and its
  seal's program was reported absent.
- A row whose compile triple names no system (`<arch>-unknown-none-elf`) is
  compiled as a bare machine is: the C environment's identity macros are the C
  library's alone. Before, the realised environment declared `__unix__` that
  the compiler did not define.
- A build of a platform's own row reads the platform's view of it, which
  carries the tools of the platform's conventions and not a provider's. Before,
  the statement was taken whole, and an ok image's build provisioned the DOS
  row's seal.
- A single file for a system a platform defines is the row the platform defines
  for it, whose name may carry an environment (`dos` on i686 is
  `i686-dos-musl`): its program is named with that row's suffix, and a runner's
  `built-as` naming such a row builds over the platform. Before, the pack
  refused the row as one this mcpp builds no program for, or looked for the
  program without its suffix.
- A pack reads the runtime facts (interpreter, needed libraries, run paths) of
  an ELF32 program as of an ELF64 one. Before, an i386 program or image was
  refused as "not ELF64 little-endian".
- A file no strip reads is packed as its row's seal left it: a seal may wrap the
  link's output in a container of its own (the DOS row's MZ stub before an ELF32
  executable). Before, the pack failed in `llvm-strip`.
- `mcpp test` takes several patterns and runs every test one of them names
  (`mcpp test parse lex`); `--print-launch` refuses more than one. Before, a
  pattern after the first was ignored without a word.

## [2026.11.12.1] - 2026-11-12

### Added

- `aarch64-linux-gnu` has a cross arrangement: the provider `glibc-sysroot`
  serves it on linux-x86_64 from the base package
  `xim:aarch64-linux-gnu-sysroot` (glibc, the kernel headers, libc++ with its
  std module, compiler-rt), with llvm. A C program, a C++ program and one that
  imports std build for it, dynamically and statically. The entry stands at
  priority 40, below the musl entries, so the request `aarch64-linux` is
  answered as before on every host and the whole identity reaches the new
  entry; the native arrangement on an aarch64 host is unchanged.
- A provider states how its artifacts are started: `runner = { cmd, hosts,
  requires }` on a provider entry is the lowest tier of the runner statement,
  under the platform's, a build program's, the machine's and the project's.
  `{}` is the artifact, `{sysroot}` the arrangement's base, `{pkg:<name>}` the
  root of the required package of that name; the packages of `requires` are
  installed on the first `mcpp run` or `mcpp test`, never by a build.
  `mcpp run --target aarch64-linux-gnu` on linux-x86_64 runs the artifact
  under `qemu-aarch64-static -L {sysroot}` with nothing declared.
- The system table: `[[platform.system]] name, uname` states the facts of a
  system that no single row carries, in the built-in data and in a platform
  package alike. A file that carries one program per system selects by
  `uname`; FreeBSD joins it through the table.
- Provider keys `tier` (the tier of one arrangement, where it differs from its
  row's) and `system-headers` (the package whose headers state the system's
  own interfaces). Row keys `loader` and `execution` are read on built-in rows
  as on rows a platform defines.
- A platform's runner states `built-as = { "<os>-<arch>" = "<identity>" }`:
  the identity its runner program for that host pair is built as. A package
  that carries its runner builds it so for a system the engine holds no
  convention for; `mcpp pack --systems all` takes every system of the table
  and writes the pairs no program is built for as not covered.
- `longjmp` joins `threads` and `exceptions` as a member of
  `[target.<selector>.abi]`: how `sigsetjmp` and `siglongjmp` cross the
  WebAssembly boundary on an Emscripten row. `"wasm"` renders
  `-sSUPPORT_LONGJMP=wasm` on every C and C++ translation unit and on the
  link; `"js"` states the JavaScript model the same way. Unstated, the model
  follows `exceptions`, as the SDK's default does. A build that states one
  model for `exceptions` and the other for `longjmp` is refused with both
  statements, and the member is refused on a row that is not Emscripten's.
- A Windows row whose system the graph supplies compiles its resources: its
  provider names the package of the system's headers (`system-headers`), read
  where the toolchain states no header source. A row that states its own (the
  MSVC SDK, a paired payload) resolves nothing and installs nothing.
- `.github/tools/check_system_names.py` holds the number of times the engine's
  sources name a system. The count is compared with a baseline that only
  falls.
- `tests/unit/test_link_line_golden.cpp` states the C-library group of the
  link line for each combination of compiler family, C library supplier and
  machine.

### Changed

- An artifact of another system is not started when nothing states how it
  runs. `mcpp run` and `mcpp test` answer "built, not run" before any process
  is spawned, for built-in rows as for rows a platform defines, and name the
  `[target.<triple>]` runner declaration; the exit status is 2. The kernel of
  this machine gives another system's call numbers its own meaning, so a
  launch was not an observation. `--no-runner` states that the triple is
  native here and is believed. An artifact of this system and another
  architecture is launched as before. A host that runs another system's
  programs through a registered interpreter passes `--no-runner` or declares
  the runner.
- A dynamic artifact that this machine does not load names the row's `loader`
  as its program interpreter and carries no RUNPATH of this machine. A native
  dynamic artifact names the base's own loader, as before.
- A base package has one reading: a sysroot whose root carries a manifest is
  rendered as a sysroot whatever its directories are called. The layout is
  probed only for a directory without a manifest.
- Whether this host serves a target from a payload is answered by the
  providers' `hosts`, the data the selection reads; the per-system conditions
  of `host_can_serve` are removed.
- The messages that print a runner declaration print its shape and no
  program.
- Android's rows state `execution = "android"`: the kernel is Linux and the
  system is not.
- The openkal targets' platform is openkal-platform 0.27.1 (from 0.26.0):
  0.27.0 states the runner's `built-as` for FreeBSD, and 0.27.1 is a patch of
  the version group. Its implementations retire a handle before closing it
  (openkal-linux 0.26.1, openkal-macos 0.23.1, openkal-windows 0.21.1): a
  file one thread opened while another closed a socket was left with a stale
  handle, and above the C library its reads and writes reached descriptor 0
  (mcpplibs/openkal-linux#53). openkal-musl 0.29.4 returns what has arrived
  from a `recv` that follows a `poll`, as `read` does, where it returned one
  byte (mcpplibs/openkal-musl#52).

### Fixed

- A base package's compiler run-time directory reaches the C link as well as
  the C++ one.
- The loader name of a row is read from the row; the per-architecture table
  in the link model is removed.
- **A C unit of an MSVC-ABI build with clang receives the C library model
  and its standard** (SPEC toolchain-management §3.7). The model's word and
  the standard's were written as one, `-fms-runtime-lib=dll-std=c11`, on the
  C line only: clang read neither and said nothing, so every C unit named the
  static C library (`/DEFAULTLIB:libcmt.lib`) in a build whose C++ units named
  the DLL's, and was compiled at the compiler's default C standard. The cache
  key of a dependency's objects states the C line's form, so objects built
  with the joined word are not taken again.
- **`mcpp pack --compress xz` no longer faults on Windows.** mcpp names
  mcpplibs.mwrap.xz 5.8.3.1, whose module reads `lzma.h` as the static library
  it links (`LZMA_API_STATIC`). With 5.8.3 the calls went through
  `__imp_lzma_*` slots the linker made, the release link collected the
  functions behind them, and the first call into liblzma was an access
  violation at the image's first byte. Dependency objects kept in the global
  cache since before they were compiled a function to a section kept it from
  view until the toolchain's packaging revision changed.
- `mcpp why platform` in a project that selects a platform lists the rows the
  platform defines and the identities it serves again (the statement kept only
  its merged fields in this version's first form).
- An e2e part whose only script does not apply on the machine is a run that
  reported a case, not an empty run.
- Six e2e scripts run on a runner again. A script that does not apply on a
  machine leaves with 77 and is reported as a skip; it left with 0 and was
  reported as a pass, and the coverage check of the first full run named six
  scripts no runner had run. The probes of 13, 28 and 31 named a payload
  release or a store the runners no longer have, and read the release from
  the home now (`_toolchain_env.sh`), as does Mode A of 30, which was left out
  for the same reason. 650, 653 and 657 need the emsdk payload and run in the
  job that installs it, beside 981 and 1079.

## [2026.11.10.2] - 2026-11-10

### Added

- FreeBSD's musl identity is served: `x86_64-freebsd-musl` and
  `aarch64-freebsd-musl` are preview rows of the openkal provider, through
  openkal-platform 0.26.0's hosted part — openkal-musl 0.29.2 over
  openkal-freebsd 0.1.0 in its standalone arrangement, with
  openkal-llvm-runtime 0.20.1 above it, as one static program with no C library
  of the system beneath. A request of `<arch>-freebsd` with no platform selected
  for it takes this identity, as `aarch64-macos` takes the musl identity on a
  host that is not a Mac; a project that selects a platform for `<arch>-freebsd`
  keeps the system's own ABI, by whichever selector chose it (`[target.<row>]`,
  `[target.freebsd]` or `cfg(os = "freebsd")`): a platform package chosen for a
  request that no built-in provider names serves it, and another package's
  provider does not compete with it.
- A cfg bareword names any system a row names: `unix` is the family word, and
  any other word without a dash is `os = "<word>"`, so `[target.freebsd]`,
  `cfg(freebsd)` and the system of a row a platform defines select as `linux`
  does. A row states its family (`family`, `unix` or `windows`), and FreeBSD's
  rows are of the `unix` family, so `cfg(unix)` holds on them. A word that
  names no row's system is reported as before.

### Changed

- The openkal targets' platform is openkal-platform 0.26.0 (from 0.25.0): its
  version group is openkal-image 0.6.1, whose runner binds only the interfaces
  its implementation provides and is built for FreeBSD as well, openkal-musl
  0.29.2, openkal-llvm-runtime 0.20.1 and openkal-freebsd 0.1.0.

### Fixed

- The MSVC payload's C library is `ucrt`, as the MinGW-w64 payload's is: the
  triple's env segment names the toolset on Windows, `msvc` and `gnu` alike.
  It was answered as `msvc`, so `requires = ["mcpp:c-abi=ucrt"]` (a Win32
  backend's statement of its C runtime) refused the MSVC route while the GNU
  routes satisfied it. SPEC-002 v1.7 states the names.
- A dependency namespace holding a package named `version`, `path`, `git` or
  `workspace` is read as the namespace (#918): `gpp.version = { path = "…" }`
  declares the package `gpp.version`. A table was taken as one dependency
  specification when it held any of those keys, whatever their values, and was
  refused for naming no source; a specification's `path`, `version` and `git`
  are strings and its `workspace` a boolean, and only such a value decides it.
- A platform refused for a row it does not serve names the rows its providers
  serve; the list named only its `targets` and was empty for a platform that
  states `[[platform.provider]]`.
- A test of an unchanged project that this host cannot execute is reported for
  the host's target: `mcpp test` without planning (2026.11.10.1) named an empty
  target in the refusal and in the `[target.…].runner` it proposes.
- A compiler record that Windows refuses to a reader for longer than the
  publication bound is asked for again at the witness's next audit, as an
  unknown controller already was; the refusal ends the build only when it
  outlasts the startup grace. It ended a Windows build with "a compiler
  controller ended before completion" after a large package installation. The
  target-matrix scan reports the supervision's own `mcpp:` lines with a failed
  cell.

## [2026.11.10.1] - 2026-11-10

### Added

- `override = true` on a root's dependency, or in `[workspace.dependencies]`,
  answers every request for the package in the graph its table governs; each
  replaced request is named once (`Overrode`), `mcpp.lock` records the
  override and `--locked` reads it, and an override of a platform version
  group's member is taken with a warning. A library's `override` is ignored
  and said to be (mcpp#914).
- A refusal of two irreconcilable versions ends with the line that overrides
  the package; a library that pins one release of a package every consumer
  shares (a target-side layer, a kernel ABI) is noted to its users, and
  `mcpp publish` refuses the pin in a library (mcpp#914).
- The mcpp test spec (SPEC-017 v2.0, `docs/specs/test.md`) is the one
  contract between clients, mcpp and test frameworks: it merges SPEC-017 v1,
  the normative text of the mtest test protocol (clauses P1–P12 kept) and the
  `[test]` keys, and divides them into base capabilities (B1–B6) that every
  runner and framework implements and optional ones (O1–O9) a framework or its
  tools declare.
- `mcpp test --no-run --message-format json` records how each program starts,
  `launch` (`argv`, `env`, `cwd`, `via`), for a launcher that runs the built
  programs itself (B5; feature `test-launch-records`).
- A framework's entry states `test-capabilities` and `test-session`, and
  `mcpp test --guide` reports them (B6; feature `test-frameworks`).
- A failure's `source` and `fatal` and a case's `checks` (`held`, `failed`)
  reach the records and the kept run as the program reported them (O3;
  feature `test-checks`), and a case has its own `output`: the program's
  `output` events, or all that a program which ran one case wrote (O8; feature
  `test-output`).
- **Base packages (SPEC-002 §2.5).** A sysroot whose root carries a package
  manifest is read as any package is: its `provides` answers its layers and
  its `[build]` keys state them -- `include_dirs` the C++ library's headers,
  `ldflags` its libraries, `std-module`, `std-compat-module` and
  `std-module-flags` its std module, and the new `compiler_runtime_dir` the
  directory of its compiler runtime (`-resource-dir` for clang, `-B` for gcc)
  -- with paths relative to the package root, which is the sysroot. The build
  takes those layers from the base, reports them as `prebuilt` with the base's
  name and version, and keeps the toolchain payload's C++ runtime out. A
  provider's `sysroot` (a package, or `{ path }` in a platform) is its
  identity's base, ahead of the platform's own, so a platform gives each
  identity its own base. The index carries `xim:x86_64-freebsd-sysroot@14.5`,
  `xim:aarch64-freebsd-sysroot@14.5` and `xim:mingw-w64-sysroot@20261104-2`.
- **Windows GNU-ABI rows from every host (mcpp#913).** The `mingw-llvm`
  provider serves `x86_64-windows-gnu` and the new `aarch64-windows-gnu` with
  clang and `xim:mingw-w64-sysroot` (llvm-mingw's target side: MinGW-w64 on
  UCRT, libc++, libunwind, compiler-rt), below the gcc payload where that
  exists; `import std` included, static by default. A provider's sysroot
  package is the base statement of last resort; a MinGW row takes a base
  package by name or path.
- FreeBSD's identities are built-in rows: `x86_64-freebsd` and
  `aarch64-freebsd` (the system's own ABI, served by a platform that names a
  base) and their `-musl` counterparts (planned). A row's `clang-triple` is
  data; built-in rows' systems are words of the language.
- The 32-bit hosted identities `i686-linux-musl`, `i686-linux-gnu` and
  `i686-openkal` are planned rows: refused as planned, not as unknown.
- Build programs of a package that requires `mcpp:kernel-abi` read the
  resolved provider's `provides-interfaces` (`mcpp::kernel_abi_interfaces()`,
  `MCPP_KERNEL_ABI_INTERFACES`, `;`-joined; empty is unknown).
- `mcpp test` states what its programs report as they report it (mcpp#917):
  a `case` record as each case begins and ends, before the program's record
  (feature `test-case-stream`); the parts a program runs as, under `--cases`
  (`parts`) and in each part's record (`part_of`, feature `test-parts`); the
  cases' `kind`, `tags`, `metrics` and `bounds` and the program's `usage`, in
  the records and in the run kept under `target/mtest` with the case's start
  and its failures' expected and actual values (feature `test-metrics`; mtest
  spec P6, P10.2, P12). A `Bench` case's measurements reach `mtest analyze
  trend`.
- The suppliers of the layers may not require one another in a circle; the
  build is refused before compiling, naming each package, the layer it
  supplies and the one it requires (`layer-cycle`, SPEC-002 §3.8).

### Changed

- `mcpp test` writes its graph to `test.ninja` beside `build.ninja`; the two
  share the directory's objects, `.ninja_log` and `.ninja_deps`. A test no
  longer rewrites the build's graph, so `mcpp build` after `mcpp test` takes
  its fast path, and a dependency scan both graphs name has one command in
  both (`$module_map` begins with its own separator), so alternating the two
  commands rescans nothing.
- The tests of an unchanged project run without planning: a full `mcpp test`
  records what it planned for every test (`test-plan.json`, and a build-cache
  entry for `test.ninja`), and a later run that the build fast path's checks,
  the package's discovered tests and a dry run of ninja admit runs the
  selected tests from it. Measured on a workspace of 1,500 sources: one
  program's tests, unchanged, from 5.8 s to 0.13 s.
- The programs `mcpp test` builds for its tests (`MCPP_BIN_<NAME>`) are built
  by `mcpp build`'s fast path when nothing changed; a run of an unchanged
  project neither resolves nor scans to learn that they are current.
- A package's and a test's `Compiling` line states work done: it is written
  when one of its steps runs, and a run with nothing to compile writes none.
- The built-in platform of `x86_64-openkal` and `aarch64-openkal` is
  openkal-platform 0.25.0 (openkal 0.25, openkal-image 0.5.5, openkal-musl
  0.29.0); it was 0.24.4.
- Programs that share an entry source keep their own flags: the entry is
  compiled once per program whose `[targets.<name>]` or
  `[targets.<name>.build]` flags differ (`obj/_entry/<name>/`; mcpp#911 N1).
- A row a platform defines, and a built-in row no built-in provider serves, is
  read as a built-in row: its `march` and `link-emulation` reach the compile
  and an ld.lld link; nothing the toolchain payload built for its own host
  (libc++ headers, runtime directories, the host's `-L` and RPATH) reaches it;
  the host loader's closure and symbol checks apply only to rows that run on
  this machine (mcpp#911 N2, N3, N4, N7).
- An artifact for another system is packed from the closure its file names
  (`DT_NEEDED`): a library this build produced travels, other names are the
  target system's; `--mode static` links a static program on such a row and
  refuses to pack a dynamic one under the `-static` name (mcpp#911 N8).
- The unserved-target diagnosis names a spelling the parser accepts:
  `[toolchain] <host> = { path, prefix }` (mcpp#913).
- `mcpp test` states, under its result line, the cases of the run
  (`cases: N passed, N failed, N skipped (in N programs)`, counting no case
  that only declares others) and a `failures:` index that names each failed
  program with its failed cases and their places. The failure blocks are the
  framework's and are no longer repeated after the summary.
- The C environment of FreeBSD and NetBSD rows is POSIX's: a default
  architecture there adds no flag, as on Linux.

### Fixed

- The toolchain's C++ archives built for another target are not linked: on a
  row of another architecture or system (`aarch64-freebsd-musl` from a Linux
  host) the payload's own `libc++.a` was put on the link and failed as
  incompatible, or, of one architecture, linked another system's C++ runtime
  by chance. The link states that the row's C++ runtime is a package's
  (`mcpp:c++-abi`, openkal-llvm-runtime above openkal-musl).
- `mcpp test` releases the build directory once its tests are built: a
  `mcpp build`, or a second `mcpp test` of the same configuration, no longer
  waits for a running test, and each invocation keeps its protocol files in a
  directory of its own (`test-protocol/<pid>-<start>/`), removed when it ends
  (mcpp#915).
- A version that a merge replaces takes its requests out of the graph: they
  no longer constrain what remains. A graph where a pinned library brought a
  package down to an older release was refused as "irreconcilable versions"
  between that release's family and a request of the newer one (mcpp#914).
- A home that names an existing registry (`[xlings] home`) leaves the places
  of the registry's indices as the home that made it recorded them. Each home
  over a shared registry wrote its own index directory and store there, and a
  later build was sent to the store of a home that no longer existed
  ("install path missing after fetch"). The message of that error now names
  each place it looked in and the configuration that declared the stores.
- A GNU-ABI Windows row finds its resource compiler in the paired payload or
  uses `llvm-rc`, and a quoted `"winres.h"` is the toolchain's header, not a
  generated input: the paired payload's, or a cross gcc's own
  (`<root>/x86_64-w64-mingw32/include`).
- A resource script's quoted include that no directory holds and no build
  action writes is no longer an input of the build graph. Such a build failed
  in ninja without the script's name, even when the script included the file
  only `#if __has_include`; the resource compiler now reports a missing one
  with the script's name and line.
- `patches` on a git dependency that is a workspace member is applied in a
  copy of the whole repository, so the member's edges to its siblings hold
  (mcpp#911 N5).
- `[platform.link] flags` on a platform that links through the compiler are
  named in a warning instead of being dropped (mcpp#911 N6).
- A `[scan_overrides]` glob whose files exist but take no part in this build
  (a feature that is off, a target's `!` rule) is kept for the builds that
  compile them; a glob matching no file is still refused (mcpp#902).
- Two `mcpp` processes of one home install one package once: a dependency is
  installed under the home's install turn (`registry/.install.lock`), and a
  process that waited for the turn looks for the package again before
  installing it. A second process was told the install succeeded while the
  first was still placing the package, and stopped with "install path missing
  after fetch".
- A provider's base yields to a dependency graph that supplies the C library
  wherever the provider is chosen; it was decided once before the graph was
  loaded. A paired provider's sysroot is stated on the compile line of a
  toolchain without a cfg (the Windows llvm payload), as on the link line,
  and its C++ library (`-stdlib=`) is stated on C++ commands only: a C unit
  carrying it drew clang's unused-argument warning, an error under `-Werror`.
- A base package's C library is reported by the name its manifest states
  (`provides`), not by the package's name; the `mingw-llvm` provider names
  `xim:mingw-w64-sysroot@20261104-2`, whose manifest states
  `mcpp:c-abi=ucrt`, the name the MinGW-w64 payload answers.

## [2026.11.9.1] - 2026-11-09

### Added

- **Targets and providers (SPEC-016).** A target request is a pattern: the
  rows it reaches, each with the providers that serve it, are ordered by
  priority, then by row, then by provider name, and the first one available on
  this host is taken; the build reports the request, the identity and, when the
  first candidate is not available, why. The built-in rows and providers are
  data (`modules/toolchain-model/data/builtin.toml`, compiled in by the
  package's build program). `[target.<selector>.priority] <provider> = <n>`
  changes the order; `platform = "builtin:<name>"` chooses a built-in provider.
- A platform package defines rows and providers: `[[platform.define]]` (triple,
  clang-triple, object format, family, execution, ...) and
  `[[platform.provider]]` (serves, priority, hosts, pairs, toolchain, layers,
  link, hosted). `cfg(os = ...)` answers by a defined row; the parser accepts
  the systems and C libraries the resolved platforms define (mcpp#911 G1).
- `mcpp why target` lists a request's candidates with their priorities and
  availability; `mcpp why flags [<unit>]` lists each word of a unit's command
  line and of the link line with the layer that gave it (row, platform,
  toolchain, package, engine; mcpp#911 G2). A row's defaults are not replaced
  in place: a platform whose machine differs defines its own row (G1). Both take `--format json`. The build
  record and the `plan` event carry `{request, identity, provider, priority,
  fallback}`; build programs read `mcpp::target_provider()`
  (`MCPP_TARGET_PROVIDER`).
- `mcpp.lock` records `[target."<request>"]` with the identity and the
  provider; `--locked` refuses a build that selects another identity.
- A sysroot or a provider that states a hosted C environment turns off
  `-ffreestanding` (G3); a platform's `link.driver = "compiler"` links any row
  (G4); an artifact for another system is not judged by this machine's loader
  (G5); a target-independent source artifact serves every target (G6).
- `[defaults."<capability>"] <selector> = <package>`: a package's default
  provider of a capability it requires, taken when neither the graph nor the
  platform provides it (G7).
- A patch names files from the package's root; `patch_root` names another
  directory, and a patch written from the archive's top applies as before.
  `mcpp why deps` reports each dependency's root, from which `git diff` writes
  a patch (G8).
- `[targets.<name>.build]` compiles the shared sources an artifact links with
  its own defines and flags, as the artifact's variant (G9).
- A row a platform defines is packed and carries as a built-in row does;
  `--systems all` adds the systems the platforms define (G10). An artifact for
  another system is built, not run, until a runner -- a runner package's tool
  -- or an execution host states how it runs (G11).
- The row `i686-none-elf` (G12).
- A test program that speaks the test protocol runs as one process per file of
  its cases (`[test] split = "file" | "case" | "none"`), and a test keeps what
  it reaches: units are compiled with one section per function and per object
  and tests link with `--gc-sections` (`[test] link = "objects"` keeps every
  object whole); a protocol marker nothing references is read from the objects
  the test was linked from. A run is kept in the mtest store's form under
  `target/mtest` (`[test] store`), which `mtest store import` takes in for
  `mtest report`, `analyze` and `graph`. The tests of an archive run by the
  same runner (`mcpp test --archive`): their protocol, recorded in
  `mcpp-tests.json`, a process per file of their cases, the workers and the
  store. A pattern names a part as the run names it (`mcpp test unit/test_home`).
  mcpp's own unit tests are one program per directory: 166
  programs of 32 MB became one of 37 MB, run as 166 processes.
- clang pairs with the MinGW-w64 payload for `x86_64-windows-gnu`: the payload
  is clang's sysroot and libstdc++ its C++ library, `import std` included.
- `mcpp new --template platform`. Reading a platform's manifest refuses a
  definition of a built-in row and a row defined twice, and warns of a provider
  that serves no row and of two providers at one priority for one identity;
  `mcpp why platform` lists the rows a platform defines and the identities it
  serves, with their providers and priorities.
- `mcpp pack --all-programs` ships every program of a package.
- The package being built stands for itself in its own graph: a test framework
  that uses the package under test (mtest and mcpplibs.os) is built against it,
  and the root's `[dev-dependencies]` close no cycle of packages.
- A git reference that names no tag, rev or branch follows the remote's
  default branch; `--platform git+<url>[#tag=|rev=|branch=]`.

### Changed

- A request that names only a system takes the first available identity of
  that system: `x86_64-windows` on a host without MSVC is
  `x86_64-windows-musl` (openkal-platform), no longer `x86_64-windows-gnu`;
  `aarch64-macos` and `x86_64-macos` on another host are the `-musl`
  identities; `aarch64-linux` on an x86_64 host is `aarch64-linux-musl`. An
  identity written whole is not replaced.
- The identity follows the C library: a project whose graph supplies musl
  builds `x86_64-linux` as `x86_64-linux-musl`; an explicit identity is the
  project's spelling and is kept, and a disagreement with the graph's C library
  is reported.
- A git dependency names at most one of rev, tag and branch.
- `mcpp pack` with several programs packs the one named after the package,
  else the first by name as before, and names the others with
  `mcpp pack <program>` and `--all-programs`.
- mcpp's own unit tests are mtest cases (mtest 0.5.2, mcpplibs.os 0.4.1); a
  skeleton's tests use mtest 0.5.2.

### Fixed

- A manifest `mcpp pack` generates quotes a target name with a dot (B1).
- A platform's artifact names stand over a build program's `artifact-name`;
  the conflict is reported (B2).
- `mcpp pack` no longer packs one program of several without a word (B3).
- A static ELF is not run to learn its closure.
- A build program under a cross `--target` whose `[target.<t>] toolchain`
  names the target's compiler is compiled by the spec that section replaced,
  as under a row's pin: mcpp's own tree, built on Windows for
  `x86_64-linux-musl`, compiled its build program with the musl cross gcc.
- A test name that is another's directory (`unit` and `unit/own`) is refused,
  naming both; the two programs were a file and a directory of one path.
- The repository's stray empty `.edited` is removed; e2e 859 fails naming the
  missing record rather than writing one in the working directory.
- CI: a pull request's e2e shards report the scripts the `pr` set leaves out as
  `unaffected`, and the check that every script runs somewhere accepts them
  for that run; with main's coverage map in place, it had read them as
  uncovered. A shard the set gives no script is not a failure of mtest.
- A C library of the graph (`mcpp:c-abi`, openkal-musl) leads a Mach-O image's
  link. The loader runs initialisers in link order before the entry, and the
  program's objects came first: a global constructor that allocated (an mtest
  case's registration) stopped in openkal-musl's allocator before the library
  was up, on hosted macOS (e2e 1053).
- `x86_64-windows-gnu` with llvm on a host the MinGW-w64 payload does not
  serve (linux-aarch64, macOS) is refused as `host-cannot-serve`, as with gcc;
  the paired payload's failed install was an unnamed refusal.
- The target matrix's expected table states the cells the target model
  changes, measured on the four hosts; e2e 1044 runs in the job that has wine.
- e2e 298 picks a row whose compiler on this host is its convention's: a macOS
  host serves `aarch64-linux-musl` through openkal-platform, whose compiler is
  llvm, and there llvm alone overrides nothing.

## [2026.11.8.1] - 2026-11-08

### Added

- `mcpp test` runs the runner's side of the mtest test protocol, version 1
  (docs/08 "Cases"). A test program whose entry states `test-protocol = 1`, or
  whose file carries the marker `mtest-protocol=1`, is told the protocol's
  variables and reports its cases: the record names the protocol and each
  case's result and failures, a case a crash left open failed, and a failing
  program's report names its failed cases with their places. `--case PATTERN`
  runs the matching cases -- a name below a listed case selects the case that
  case declares, which is reported when it runs (P3.4), and a pattern below it
  runs the listed case whole --, `--cases` lists them, `--seed N` states the seed. A
  program that implements no protocol is one case and receives none of the
  variables. `--no-run` records each built test with its program and the files
  it is compiled from; `--print-launch` states the protocol; the feature
  `test-protocol` names all of it (e2e 1035).
- `mcpp new` scaffolds tests with mtest 0.4.0: the skeleton's test is a file of
  mtest's cases with no `main` (`UTest smoke{"...", [] { ... }}`: an object is a
  case, its type its kind), with the dev-dependency `mcpplibs.mtest`, and
  `--template lib` scaffolds a library -- a module, a partition it exports and
  the partition's implementation, named after the package -- with its test
  (docs/01; e2e 1037).
- An entry with `test-main = true` begins a test file that defines no `main`.
  The file's imports choose among offers, so in one package a file of mtest's
  cases and a file of GoogleTest's begin each at its own; a dev-dependency's
  source that defines `main` (`gtest_main.cc`) begins a test as before, and two
  beginnings left for one test are refused, naming them; a framework that is
  a dependency as well as a dev-dependency offers its beginning once
  (docs/08; e2e 1037).
- `mcpp test --guide` names the package's test frameworks, each with the guide
  its entry states (`test-guide`) and its repository, and the commands that
  list, select and explain cases; a failed run points to it and a record
  carries `guide` (the protocol's P2.5; docs/08 "Writing a test"; e2e 1037).
- `[test] programs = "directory"`: the files of one directory below a discover
  glob's fixed directory are one test program, named by the directory, so a
  suite of many files is linked once (docs/08; e2e 1038).
- `mcpp test --since <commit>` and `--changed <path>` build and run the tests a
  change affects, read from the plan: a test built from a changed file (its own
  files, the modules it imports transitively, its units of no module), a test
  whose files name a changed file; a manifest, lock, build program or header
  affects every test (docs/08; e2e 1038).
- `mcpp::context` states the engine's values to the build-program interface in
  one process: every accessor reads the innermost context's values, then the
  environment, so a test of a build program's or a plugin's logic needs no
  change of its environment (docs/30; e2e 1036).
- `[build] target_budget` keeps `target/` within a size: after a build or a test
  run, the directories no configuration records as current are removed whatever
  their age, and a build whose directories in use exceed it names the three
  largest (#874; e2e 1031).

### Changed

- The built-in platform of the two ok-image targets is openkal-platform 0.24.4,
  whose okrun enters an image in its convention's floating-point state (openkal
  SPEC 12.2): on Windows a thread began with the x87 at double precision, under
  which an image's C library read a decimal number otherwise.
- Both openkal rows are `verified`: mcpp's CI builds an ok image over every layer
  of the platform and runs it on Linux, macOS and Windows (e2e 1033, required on
  each host by `tests/e2e/host-requirements.tsv`). docs/24 states the two roles,
  an image as a release form and a native row as a build target.
- A dev-dependency reaches the test units and nothing else of its package: its
  include directories and definitions are given to the files under `tests/`,
  and a kernel interface only a dev-dependency reaches is given to the
  dev-dependencies and the test units. The package's own sources compile under
  `mcpp test` with the commands `mcpp build` gives them, so `mcpp build` and
  `mcpp test` share one build directory and one compile database and switching
  between them compiles nothing again (docs/08; e2e 77, 783, 1037 K). Before,
  a dev-dependency over mcpplibs.os (mtest's) gave the package's sources
  `__OPENKAL__` and made the test a configuration of its own.
- A program that carries the protocol's marker and writes no `program` event
  -- a file of plain `main` linked beside mtest's library -- is one case, judged
  by its exit status, when run and when listed (e2e 1038).
- A failed test whose file imports a module no package of the build provides
  names the module and the dev-dependency a framework is.
- A product an earlier build left where this one places a program's directory,
  or a directory where it places a program, is removed before the build.
- `trim_paths` applies to what `mcpp test` compiles as it does to what `mcpp
  build` compiles, but for a test program's own files, which keep their paths:
  under a shipping profile (`release`, mcpp's own default) build and test are
  one configuration, where a test compiled the whole graph again in a
  configuration of its own (637 of mcpp's objects; docs/04; e2e 1038 E).
- `mcpp dyndep` leaves an unchanged output untouched, so a unit whose module
  edges are what they were is not compiled again when the rule's command
  changed (#874).
- The low-space warning's threshold is the larger of 2 GiB and 1.25 times what
  the configuration's last build wrote (#874; e2e 1030).
- mcpp's own dependencies are named by identity in one table, each by one
  spelling of an exact release (#904), and so are those of the launchers `mcpp
  pack` generates; mcpp, its modules and the launchers name mcpplibs.os 0.4.0.

### Deprecated

- A quoted dotted dependency key (`"mcpplibs.cmdline" = "0.0.2"`) is the reading
  `quoted-dotted-dependency-key`, reported with the unquoted key that replaces
  it; removed in 2027.2. A quoted key that is the only spelling of a package
  beside its parent or a child of its namespace in one table (`mcpplibs.mtest`
  and `"mcpplibs.mtest.gtest"`) is not deprecated (#904; e2e 1032).

### Fixed

- Two builds that find a std module missing compile it once. The std module of a
  toolchain and flag set is one entry of the home's build cache, and two
  processes that found it missing compiled into the same files at once: one
  compiler read a BMI the other was rewriting (a bus error) or found its
  output gone, and a build went on with no std object. The entry is built
  under its own lock; a second build waits, naming the first, and finds it
  built (e2e 1039).
- A dependency's source whose `main` is compiled only under a switch no command
  defines -- zlib's `crc32.c` (`#ifdef MAKECRCH`), QuickJS's `libregexp.c`
  (`#ifdef TEST`) -- is linked into a test that has its own `main`. Which
  sources begin a program is read from the branches the preprocessor may
  compile: a name the compiler or platform predefines is unknown, any other is
  undefined; 2026.11.7.2 left such a source out, and the test's link failed
  with undefined references (measured in Sunrisepeak/mui, #874; e2e 1037 L).
- The warning on a quoted dotted dependency key names the key to write,
  `xrender.graph = ...`, not an example (e2e 1032).
- A configuration group's lock keeps the entries of the other groups (#903;
  e2e 1027).
- A project's state directory `.mcpp/` ignores itself in a repository (e2e 1028).
- `mcpp cache prune --older-than` and `cache gc --older-than` collect a std
  module unused for that long (#874; e2e 1029).
- A test that has a beginning -- its own `main`, `[test] main` or an offered
  entry -- links no dependency's source that defines `main`, a direct
  dev-dependency's or one beneath it: `gtest_main.cc` of compat.gtest beneath
  the GoogleTest adapter was linked beside the adapter's `main` (e2e 1037).
- A test links its package's dev-dependency that is a shared library by the
  library, as a dependency is; mtest's C ABI was left unresolved (e2e 1037).
- A dependency's entry that imports `std` builds the std module for the
  program that begins at it, though nothing else of the graph imports it; the
  entry failed with "failed to read compiled module" (e2e 1037).
- Under `--workspace`, a member's test finds the member's programs as
  `MCPP_BIN_<NAME>`, as under `-p` (e2e 1034).

## [2026.11.7.2] - 2026-11-07

### Changed

- `mcpp run --print-launch` takes the fast path when nothing changed, as `mcpp
  run` does: 0.01 s in place of 0.1 to 0.3 s for each launch an editor asks for.
  The full path records the launch it composes in the configuration's directory;
  the fast path prints that record, with the request's program arguments, only
  when the launch it composes itself is the recorded one, so a launch through a
  runner, an execution host or carried files is still described by the full
  path (e2e 1024).

- The built-in platform of the two ok-image targets is one release,
  openkal-platform 0.24.3, the one this mcpp was qualified with (2026.11.7.1
  selected the series `^0.24`): a project that states no platform builds the
  same versions at any time, with or without `mcpp.lock`. A lock that records
  another release does not decide, and the build says which it recorded. A
  newer platform needs no new mcpp: a project selects it in its manifest, and a
  build that fails over the default while the synced index holds a newer
  release ends with a `tip:` naming it and the line to write (e2e 1025;
  SPEC-013 1.5).
- mcpp, its modules and the launchers `mcpp pack` generates name mcpplibs.os
  `=0.3.1`, so a pack is the same at any later time.

### Added

- `mcpp run --print-launch --message-format json` streams the build's events
  (`plan`, `waiting`, `progress`, `artifact`) before the `mcpp.launch` envelope,
  which is the last line; feature `launch-stream`. An editor shows the build of
  a Run as it goes (e2e 1024).

### Fixed

- `mcpp test -p <member> --no-run --archive` carries the files a workspace
  member deploys from the member's product directory, where the build placed
  them; 2026.11.7.1 named them where a plan of one package places them and
  refused the archive: "cannot copy … into the test archive". A member's test
  run through a runner names the same files (e2e 1026).

## [2026.11.7.1] - 2026-11-07

### Fixed

- A record being published is waited out before it is read, and only a
  controller whose process has ended counts as lost: a transient refusal to open
  a record no longer fails a compile on Windows (#885, 20 of 20 Windows-hosted
  cross builds of mcpp, against 10 failures in 40 before).
- Every compiler of a build belongs to its generation, so a build killed with
  `kill -9` leaves no compiler that races the next build (e2e 1016). The
  generation carries the compiler cap and build.ninja names none, so the graph is
  the same at every `-j` (e2e 861); the fast path opens its generation with the
  cap its first drive recorded beside build.ninja.
- On macOS a compiler slot another compiler holds is now and then reported
  missing from inside the executor (mcpplibs/openkal-macos#45); it is treated as
  held while its directory exists, and refused after five seconds of it.
- The note for clang without coroutines on the 32-bit MSVC ABI finds the
  compiler after the capped executor's `--` (e2e 892).
- `msvc@system` is located for a build program of a cross target and never
  looked for in the package index (e2e 1017).
- Two packages of one name, `foo` and `ns.foo`, both link into a program that
  reaches them (#896, e2e 1018).
- An edge that asks a resolved package for a feature its earlier edges did not
  ask walks that feature's `[feature-deps]` and forwards, so `-p s -p v` builds
  what `-p s` builds (#897, e2e 1019).
- A build directory taken over by a new fingerprint of its configuration (an
  mcpp upgrade) keeps no compiler record of its predecessor: the completion
  certificates there named the predecessor's objects and failed the next
  build's admission ("cached compiler certificate does not name its own
  object") until `mcpp clean`. A certificate of another directory found at
  admission (a moved or restored directory) authorizes nothing and is dropped;
  the object is compiled again (e2e 1022).
- `mcpp test` announces a dependency with its resolved version, as the build
  does, not the constraint (`v0.3.1`, not `v^0.3.1`; e2e 196).
- A compiler that registers with its build's generation is answered within the
  startup grace: an owner that accepted the registration and did not answer in
  two seconds (macOS CI, a scan of a two-configuration workspace: "compiler
  registration channel closed or timed out") is asked again, and an owner that
  accepts no connection has ended, so the compiler ends at once (e2e 840, 1016).
- cl.exe writes a debug build's debug information into each object (`/Z7`), not
  into a PDB shared through mspdbsrv.exe (`/Zi /FS`). The server outlived the
  compile that started it, and retiring that compile's process unit ended it
  under the concurrent compiles, one of which failed with C1090, PDB API error
  23 (e2e 258, intermittently on Windows). `/Zi`, `/ZI` and `/FS` in a
  package's flags are refused on cl.exe before anything compiles (e2e 1023).

- A finished detached compiler is recognized when its final status appears
  between status and liveness checks. Recovery still validates its output proof.
- Windows launcher packages use the OS release required by the current default
  platform, so their generated dependency resolves alongside openkal-platform 0.24.
- Compiler attempt journals preserve file timestamps on Clang/libc++ when the
  file clock uses a wider integer representation.
- Compiler journals retry an open that raced with atomic record publication,
  and BMI/object identity checks require a regular output file on every host.
  A witness failure identifies its failed observation boundary, and a detached
  supervisor's failure is available to the waiter even though its stdio is closed.
  Status publication now distinguishes temporary open, write, close and rename
  failures, including the OpenKal condition of a failed rename.
- Launch descriptions include the selected target, profile, resolved platform
  and available named runners, including the reachable leg of a target set.
  Editor debug launches can retain the configuration that actually built the program.
- Tests accept `--runner <name>` with the same runner resolution as `run`,
  including `--print-launch` and archive execution. Missing names and a
  simultaneous `--no-runner` are refused.
- Cached builds load action ownership when an action starts, so internal progress
  appears while Ninja is still buffering stdout. Idle builds retain lazy loading;
  command results and output checks remain authoritative.
- New action snapshots request a normal UI frame, so short phases can appear
  between Ninja status lines without waiting for the clock redraw.
- Foreign-build contracts exclude the consuming package's link flags and
  libraries. A subproject can link its own executable without depending on
  an installation that the same subproject has yet to produce.
- The macOS clean bootstrap keeps its stage-one compiler outside the output tree
  removed by the second stage.
- GCC BMI publication requires a present replacement file; its unlink-before-rename
  interval no longer releases importers. A successful compiler that produces no
  BMI fails with a diagnostic and restores the previous BMI.
- Ordinary compiler invocations share the detached GCC compilers' concurrency
  permits, so the additional Ninja scheduling slots do not exceed `--jobs`.
- Cancelled detached builds stop their compilers and finish state cleanup before
  another generation starts. Stable kernel permits retain live ownership across
  immediate rebuilds; runtime generations leave no-op build identities unchanged.
- Compiler units retain their concurrency reservation after a supervisor is
  forcibly ended. Recovery waits for descendants and final state writers;
  occupied or unknown units retain their outputs and fail within a bound.
- Missing completed module objects are recovered in the same build before Ninja
  reads their BMIs. Corrupt completion evidence and redirected cache state refuse
  recovery without authorizing changes to unrelated outputs.
- Captured idle bounds consume queued progress from both streams before
  classifying silence, including progress buffered during a slow line callback.
- Child stop predicates apply with inherited and discarded streams, including
  executions without an absolute deadline. Captured stream EOF retains stop,
  absolute and observed-output idle bounds until the child exits.
- Queued downloads begin their progress budget when a worker starts them,
  rather than inheriting time spent waiting for a slot.
- Provider progress timeouts identify the stalled download and source attempt,
  independently of progress on other files and provider process deadlines.

### Changed

- A platform's version group takes part in resolution: a request of a member
  resolves to the group's version when its constraint admits it, though the
  index holds a newer patch, and is refused naming the request and the group
  when it does not (SPEC-013 1.4 §7.5, e2e 1020).
- The ok-image targets' built-in platform is the series
  `openkal-platform@^0.24`: its newest release whose `mcpp` floor this engine
  meets, kept in mcpp.lock until `mcpp update` (SPEC-013 §14, §15.1, e2e 1021).
  A platform patch no longer needs an mcpp release.
  It resolves to openkal-platform 0.24.2: openkal-llvm-runtime 0.19.2 keeps the
  volume of a name it normalizes, without which a Windows launcher over 0.24.1
  could not start its runner (e2e 988).
- mcpp and the launchers it generates depend on mcpplibs.os `^0.3.1`, whose
  `os::fs` reads a name in the long spelling (`\\?\C:\...`) as the name it
  spells; the single-file launcher moves from os 0.2.0.
- Headers are included only in the two system lock files
  (`.github/tools/check_include_regions.sh`): zlib, zstd and xz are their mwrap
  modules, JSON is nlohmann.json from the index (the copied json.hpp is gone),
  and the C library's macros come from mcpplibs.mwrap.libc. Package archives
  are the bytes mcpp wrote before.

- CI bootstraps from the published, mirrored and indexed 2026.11.5.1 release.
- Release guidance preserves published tags and uses a new reviewed patch version
  for fixes. GitCode assets are supplemented locally as they become available.

## [2026.11.5.1] - 2026-11-05

### Added

- Build actions can opt into internal stage reporting with `action.progress`
  (protocol 18). Each execution supplies a separate UTF-8 snapshot path;
  bounded, ordered snapshots update the build status. Exit codes and output
  checks still determine success, and completion or cancellation cleans the
  channel. Existing actions leave reporting disabled.

### Changed

- Both built-in openkal targets select platform 0.23.6. Its final ThinLTO link
  retains emulated TLS; the group includes musl 0.27.5, runtime 0.18.6 and
  loader/tools 0.4.4. Explicit platform selections continue to override the
  built-in default.

### Fixed

- Accelerator requests and constrained source declarations are validated in
  full. Unclosed sets, trailing text and repeated implementation members are
  refused; target and implementation ordering share one canonical identity.
  Published legacy artifact matching remains compatible.
- Capability requirements and exclusive providers are checked within each
  consumer's dependency closure. Independent workspace products can use
  different providers, and applications can supply library requirements.
  Selected static libraries do not add duplicate consumer contexts; their own
  programs, shared libraries, tests and standalone selections retain checks.
  Provider pins accept qualified identities and preserve all link inputs.
- Build-only providers and requirements no longer select the final artifact's
  target ABI. Transitive build dependencies remain in the host graph, while
  packages also used as ordinary dependencies retain their target instances.

## [2026.11.3.1] - 2026-11-03

The built-in openkal platform is 0.23.3 (openkal 0.23: an image at a base of
each boot, a snapshot of its initialisers, hardening); a format a package
provides is told the compression stated; `mcpp cache gc` reclaims the runner's
cache; a download source that sends nothing is left for the next one; a
requirement a layer decides is checked; design 2026-11-02 part 3 landed, and
design 2026-11-03 part 4.

### Changed

- **The built-in `<arch>-openkal` platform is `mcpplibs.openkal-platform@0.23.3`**
  (docs/35; design 2026-11-03 part 4), the version group of openkal 0.23:
  openkal-image 0.4.3, openkal-musl 0.27.3, openkal-llvm-runtime 0.18.4,
  openkal-linux 0.24.1 and openkal-macos 0.21.3.
  An image is sealed at a base (`okld place`), and the runner moves it to a
  base chosen once each boot, its data kept as a prepared copy. The runner
  can start a background process to snapshot eligible initialisers; later
  starts can map the completed snapshot. What a start spends follows the
  program's resource preference. An image is built with frame pointers, a global stack
  guard, zeroed locals, libc++'s fast hardening, CET or PAC/BTI marks and a
  build-id; okprof is among the platform's tools. The Windows launcher `mcpp
  pack` writes for an openkal set is built over mcpplibs.os 0.2.9. Against
  2026.11.2.2's 0.21.0, the runner also admits an okb member it has compared
  before by its shape alone (openkal-image 0.3.1): 0.3.0 computed the
  member's CRC-32 at every start, 0.1 s of processor time for a 71 MB image.

### Added

- **A format a package provides is told the compression stated** (docs/10,
  docs/30). `--compress` and `[pack] compress` reach a provided format's
  program as `MCPP_PACK_COMPRESS` (`mcpp::pack_compress()`), spelled as the
  flag takes it, and the provider decides what its container does with it.
  `--compress` was refused with every provided format, so openkal-platform's
  `okb` could not be asked for its compressed form: its images stored
  compressed under `gzip`, an okb kept small on disk that okrun expands into
  its cache when it first runs it (design 2026-11-03 part 4 §16). A directory
  is still refused.
- **`mcpp cache gc` reclaims the ok-image runner's cache too** (docs/09). It
  asks the newest `okrun` among the host tools it built to run `okrun cache
  gc`: the prepared copies and snapshots openkal-image 0.4 keeps for an image
  in the user's runtime or cache directory, of another boot. The layout is the
  runner's, and so is its reclaiming (design 2026-11-03 part 4 §16).

### Fixed

- **The platform group carries the corrected Linux read-only confinement.**
  Linux 0.24.1 requires Landlock ABI 3 before reporting confinement support;
  earlier ABIs do not constrain file truncation within a read-only grant.
  Its ABI probe cache uses atomic accesses. Image 0.4.3 builds the native
  runner with the same corrected backend.
- **An object-only package builds all its objects alongside cache fills.**
  Explicit Ninja defaults for dependency cache fills previously omitted the
  package's own terminal compile edges when it had no link target. The musl
  producer build selected 69 dependency and embedded objects while omitting
  its 1,332 own C objects. All compile objects are now default goals for a
  package without link targets.
- **Runner cache collection selects valid versions and preserves native paths.**
  Malformed or overflowing runner versions are ignored. Cache paths and the
  selected runner's executable path retain their native representation, so
  Windows names outside the active ANSI code page do not abort collection.
- **The std module is compiled with the platform's compile words** (docs/35,
  SPEC-013 §2.5): `[platform.build]` and its `cfg` tables reach the std
  module's two commands and the key its BMI is kept under, as they reach every
  other unit of the target, whichever library supplies the module.
  openkal-platform 0.23.0 compiles every unit on x86_64 with
  `-fcf-protection=full`, which clang records in a BMI, and a std module built
  without it was refused by every importer ("Control-Flow Branch Protection
  enabled was disabled in precompiled file"); its `-D_LIBCPP_HARDENING_MODE`
  is the library's own code inside the module. e2e 1010 states the flag in a
  platform of this machine's triple and imports std.
- **A requirement a layer decides is checked** (docs/22, docs/specs/target-side.md
  §2.2). `[target.'cfg(all(windows, compiler = "llvm"))'] requires =
  ["mcpp:compiler-runtime=compiler-rt"]` names a layer in its selector, and
  such a table's requirement was dropped without a word: the requirements were
  gathered before any layer resolved. It is now checked once the layers are
  resolved and before anything is compiled, with the refusal a `[package]`
  requirement gets. openkal-musl 0.27.0 states this one: on PE under clang its
  link names no runtime, and a graph without compiler-rt (openkal-llvm-runtime)
  reached the link with `___chkstk_ms` undefined.
- **A download source that connects and sends nothing no longer stops the
  install** (docs/specs/home-initialization.md §5). xlings leaves such a source
  after 30 seconds without a byte and tries the next; mcpp stopped the install
  after 30 seconds without a byte or a new source, so the next source was never
  reached (CI, 2026-11-02: a GitHub proxy that accepted the connection,
  attempt 1). mcpp's own bound is now 45 seconds; a source's bounds, 8 seconds
  to connect and 30 without a byte, are unchanged.

### Design

- Design 2026-11-02 part 3 (ok image performance parity) landed: the engine's
  revisions measured on macOS (a worker's ceiling watched, an open directory's
  count of names on APFS, one opening of a cache root), L2 on every system and
  L3 on every system.

## [2026.11.2.2] - 2026-11-02

The built-in openkal platform is 0.21.0; an embedded dependency's link
requirements are its embedder's; a response file a link flag names is an input
of the link (design 2026-11-02, part 3 rev 4).

### Changed

- **The built-in `<arch>-openkal` platform is `mcpplibs.openkal-platform@0.21.0`**
  (docs/35): openkal 0.21, whose loader maps an image's instructions from its
  file (`kal_exec_map_part`); openkal-linux 0.22, openkal-macos 0.19,
  openkal-windows 0.17; openkal-musl 0.26 with mimalloc; openkal-llvm-runtime
  0.17; openkal-image 0.3. The Windows launcher `mcpp pack` builds over it
  depends on mcpplibs.os 0.2.7, the release written against openkal 0.21.
- **An embedded dependency's link flags and libraries are its embedder's**
  (docs/05). The embedder supplies the definitions, over the operating-system
  layer it chose, and states what they link against; the dependency's
  `[build] ldflags` and `[runtime] libraries` described the library it builds
  on its own. openkal-musl embeds `compat.mimalloc` without its `prim.c`, and a
  Windows program built on Linux was linked against `psapi`, `user32` and
  `advapi32`, which no sysroot of that build has. e2e 1002.

### Fixed

- **A response file a link flag names (`@<file>`), and every file it names,
  are inputs of the link.** A build program that lists the archives a
  `prepare` action makes in one (`link_flag("@<file>")`) left the link up to
  date over rebuilt archives. The hermetic link check reads such a file in
  place: with one on its command line the driver handed the linker a response
  file of its own, which `-###` names and does not write, and the check refused
  the link as taking the system's C library. e2e 1006.
- **The cache entry of a package whose units this build does not all need is
  filled** (`bmi cache populate failed ... expected build output missing`). The
  engine package's `mcpp.core` was compiled only where something imported it,
  and a build plugin importing `mcpp` alone left its entry unfilled on every
  build. A unit whose outputs fill an entry is built whether or not a link or
  an importer of this build asks for it. e2e 910.
- **A release's `SHA256SUMS` names every archive**, the four builds and the
  source; it named Linux x86_64 alone.

## [2026.11.2.1] - 2026-11-02

A dependency's source is used without being copied: a dependency edge carries
patches, and a dependency is compiled into its consumer (design 2026-11-02,
part 3 §14). With them, mcpp#875 and mcpp#881.

### Added

- **`patches = [...]` on a dependency edge** (docs/05). Unified diffs, named
  relative to the declaring manifest, applied in order to the verified source by
  mcpp's own exact applier (no fuzz, no search, no conversion of line endings;
  one leading directory of each path removed; renames, copies and binary changes
  refused). A patched library is another library, a variant: its identity is
  (package, version, patch set), its source a tree of its own under the mcpp
  home (`cache/src/<package>/<version>+p<digest>`), and its build, BMIs and
  cache entries its own. Version and git dependencies; a `path` dependency with
  patches is refused. `mcpp.lock` records the variant and each patch's path and
  SHA-256 (`variant`, `patches`); `mcpp emit sbom` states them as the component's
  pedigree. A variant's tree is collected by `cache gc`, `prune` and after a
  build as the cache's entries are. e2e 1001.
- **`embed = true` and `exclude = [...]` on a dependency edge** (docs/05). The
  dependency's sources, less `exclude`, are compiled into the consumer with the
  consumer's flags and, for those files, the dependency's include directories
  and compile flags; the dependency builds nothing of its own in that
  configuration, and a program that reaches it without its embedder is refused
  naming both. `exclude` without `embed` is refused at the manifest. e2e 1002.
- **One program, one variant of a package**: two programs of one configuration
  may each use their own patch set; a program that reaches two variants of a
  package, or a variant and the package without patches, is refused naming
  them. e2e 1003.

### Fixed

- **A build with a toolchain outside every provider found no ninja** (mcpp#875):
  the ninja mcpp installed into its own home is used after the one beside the
  compiler's provider and before PATH, and `MCPP_NINJA` names the same one. With
  none, the build is refused naming where it looked, instead of "cannot start
  'ninja'". e2e 1004.
- **`clean --stale` said every directory was current after keeping one**
  (mcpp#881): directories kept for being newer than the window are counted, and
  the summary says how many and within what window. The default window of
  `--older-than` is `[build] keep_days` (3 days), the window of the sweep after a
  build, instead of one day. The SubOS remedies name the home:
  `XLINGS_HOME=<registry> xlings self doctor --fix`. e2e 1005.

### Design

- Design 2026-11-02 part 3 (ok image performance parity), approved; part 2
  rev 11 and 12 corrections.

## [2026.10.31.3] - 2026-10-31

A large workspace keeps its bytes once and builds each output once (mcpp#874;
design 2026-10-31, workspace space and reuse). Measured on mcppls (6 members,
61 test programs, clang): `bin/` 4 914 MiB -> 1 217 MiB, the tests' links
75 s -> 32 s.

### Added

- **`split_debuginfo` under `[profile.<name>]`** (`"unpacked"` | `"off"`,
  docs/04 §2.9). `"unpacked"`, the default of `dev` and `debug`, leaves the
  debug information of the units compiled in the build directory beside their
  objects (`-gsplit-dwarf`) on an ELF target with a loader, ok images included;
  each program holds a skeleton that names it, and a test no longer carries a
  copy of its closure's debug information. An index package's units keep it in
  the object, since their objects enter the build cache. It applies with
  `trim_paths` off. e2e 999.
- **`mcpp clean --report`**: the bytes of each configuration's objects, BMIs and
  products and of each `.build-mcpp` area.
- **`mcpp cache clean --tools`** and host tool entries in `cache list`, `prune`,
  `gc` and `verify`.
- **Collection by last use after a build**: at most once a day, the build
  cache's package, host tool and `std` entries unused for `[cache] unused_days`
  (config.toml; default 30, `0` keeps all) are removed. A use sets the time of
  the entry's record file, at most once in 12 hours (an entry's files never
  change, and `noatime` mounts keep no reads); a package hit no longer rewrites
  its `entry.json`. A build that replays its graph without planning marks the
  entries its configuration names in `uses.list` through the sweep after it.
- **`mcpp self config --cache-unused-days <N> --keep-days <N>`** writes the two
  retentions into config.toml; `mcpp self config` shows them (docs/25).
- **A warning before a build** when the file system it writes to has less than
  2 GiB free.
- **The sweep after a build**: after `mcpp build` or `mcpp test` succeeds, at
  most once a day, the build directories of the project that no configuration
  used for `[build] keep_days` days (config.toml; default 3, `0` keeps all) are
  removed, with the generated-source and build-program directories none uses.

### Changed

- **Debug information is compressed on ELF** (`-gz=zlib` on the compile and the
  link; `--compress-debug-sections=zlib` on an ok image's `ld.lld` link): a test
  program of mcppls 96.0 -> 35.7 MiB, with no measurable cost in compile time.
  Only with a toolchain whose link reads them: an LLVM toolchain is asked by
  one real link of an empty unit through the `ld.lld` its driver runs
  (`-print-prog-name=ld.lld`) with `--compress-debug-sections=zlib`, a GCC by
  its driver (`-gz=zlib -###`), once, and the answer kept under the probe cache.
  Measured on windows-2022: the xim LLVM 23.1.3 ships no `ld.lld`, its driver
  runs the image's own LLVM from PATH, and that one has no zlib.
  Mach-O, PDB, MinGW, WebAssembly and freestanding targets are unchanged;
  `-gz=none` in a package's flags turns it off.
- **A static library holds its own package's objects** (docs/12): a member's
  `lib<target>.a` held the objects of its whole closure (mui: 11 433 archive
  members for 2 666 objects, 5.3 GB). Programs of the build link objects and are
  unaffected; a consumer outside mcpp links each dependency's archive.
- **A configuration keeps one build directory over time** (design 2026-10-31
  §8). A new fingerprint of a lineage (compiler family, target, standard
  library family, standard, configuration flags) takes over the directory the
  lineage used last, and ninja rebuilds the edges whose commands changed: an
  mcpp upgrade that leaves the flags as they were compiles no unit again, where
  it opened a full new directory and rebuilt everything (mcppls: 2.9 GB per
  configuration per upgrade). A predecessor of another compiler build is
  removed. e2e 1000.
- **`mcpp clean --stale` also removes `.build-mcpp/out/<hash>` and
  `.build-mcpp/host/<group>`** that no kept configuration names in its
  `uses.list`.

### Fixed

- **A host tool has one store key whatever the command and the member.** Its
  dependency closure is read from the tool package's manifests, as its build
  resolves them; it was read from the graph the command had walked -- empty
  under `mcpp test --workspace`, complete under `mcpp build`, and holding the
  dev-dependencies of the member under test -- so the tool's path changed and
  every action that ran it ran again (69 of 99.6 compile-minutes repeated in
  mui's run). e2e 997.
- **An action that leaves its output as it was rebuilds nothing below it**
  (`restat = 1` on action rules). e2e 998 G.
- **A shared library staged as an equal copy is placed again by a link**, and a
  build program beside its record is a link to its group's binary.
- **The build programs' graph builds its own build programs beside its group**
  (`<group>.<depth>`), not in a copy of the host workspace under its `target/`.
- **`mcpp clean --stale` keeps a rooted workspace's own build.** It removed the
  members' build directories from before the workspace was the unit of build,
  and a workspace that lists itself (`members = ["."]`) had its own
  configuration directory removed as one of them. e2e 1000 F.
- **A path host tool's superseded entries are removed** when its tree changes.
- e2e 998 covers these and the archive, the placement and the collection.

- **An ok image whose graph declares a `prepare` action builds** (SPEC-013
  §4.6, mcpp#702). Every link edge waits for the phony of each package with a
  `prepare` action, and the ordering guard checks that it does. Under a platform
  with seal steps the link writes beneath `obj/platform/` and a `platform_seal`
  edge publishes the artifact's name; the guard took that edge for the link and
  refused every such build as an emitter defect (mcppls-clangd's `clangd.okb`,
  whose libraries a `prepare` action builds). The emitter and the guard now name
  the link edge's output by one function. e2e 996 builds and runs such an image
  and finds the link edge waiting for the action.

## [2026.10.31.2] - 2026-10-31

### Added

- **`mcpp test <name> --print-launch`** (feature `test-launch`, docs/50 §9):
  the one test the pattern names, built as `mcpp test` builds it and described
  as `mcpp test` would start it -- its runner, the environment the run adds, the
  arguments after `--` -- in the `mcpp.launch` envelope `mcpp run
  --print-launch` prints, with `test` naming it. A debugger starts what it
  describes (an IDE debugging a test or one of its cases, design 2026-10-30
  part 2 §7.4). A pattern several tests contain resolves to the test named
  exactly; one naming several, `--list`, `--no-run`, `--archive`,
  `--message-format json`, several legs and several members are refused.

### Fixed

- **The build's contract states the target side** (`${mcpp.contract}`,
  docs/30). Its words held the configuration's own flags only: a foreign build
  reading it for an ok image (`<arch>-openkal`) had neither the C library's and
  the C++ runtime's headers nor `__OPENKAL__`, and could not compile
  `<stdio.h>`. They now end with what every unit receives from beneath it: the
  platform's layers' include directories and flags, the engine's predefines
  (`__MCPP_TARGET_<OS>__`, `__OPENKAL__`) and the realised C environment. e2e 994
  compiles a C and a C++ unit for the target with the contract alone.
- **A package's Windows launcher builds whichever openkal-platform release the
  project selects** (SPEC-014 §4.3). The launcher (`bin/<name>.exe`) is mcpp's
  program, and its `mcpplibs.os` pins one openkal release; it was built over the
  project's platform, so a platform whose version group names a newer openkal
  (openkal-platform 0.19.0) gave its graph two openkal releases and `mcpp pack`
  stopped. It is now built over the platform mcpp's openkal rows pin, the one
  its `mcpplibs.os` was released against. e2e 995 packs a project that selects
  openkal-platform 0.19.0 with its Windows launcher.

## [2026.10.31.1] - 2026-10-31

### Added

- **`features` in `mcpp --protocol-version`.** A client gates on a feature
  rather than on a version number: `target-sets` and `pkg-format-list` name the
  meanings 2026.10.30.1 introduced. A name is added when a client gates on it,
  and is never renamed or removed (docs/50 §4). Every envelope's `mcpp` field
  carries the same list beside the version, so one `self env` gives a client
  both, and a job's envelope says when either has changed.
- **`program` in `mcpp self env --format json`**: the file that is running. A
  tool that ran `mcpp` through a version manager's shim in a project's directory
  reads which mcpp the shim chose for that project. docs/50 states how a tool
  runs mcpp for a project: in its root, by the name on `PATH` or a set path,
  with `XLINGS_PROJECT_DIR` removed (design 2026-10-30 part 2 §4.0).

- **One file for several systems: `--pkg-format polyglot`** (SPEC-014 §5.3,
  #849). An ok image's single files of every leg and system are assembled into
  one `<name>-<version>.exe`: the Windows program leads with a POSIX shell
  script in its DOS header, the other systems' programs follow unchanged.
  Windows starts it as itself (Authenticode signs it); Linux and macOS start it
  through `sh`, which copies the system's program to the single-file cache once,
  checks its sha256 and executes it. `mcpp run --pkg-format polyglot` starts it
  through `sh`; `mcpp emit xpkg` refuses it; it is not in a `--pkg-format` list
  (e2e 992).
- **`mcpp run --pkg-format single-file`** runs the single file directly; it was
  refused as an unknown format. `tar`, `zip` and `dir` are refused as containers
  that are not programs.

- **A tree's POSIX launcher names macOS's quarantine mark.** A package a browser
  downloaded carries `com.apple.quarantine` on every file, and macOS refuses to
  start an unsigned runner so marked; the launcher says so before it starts the
  runner, with `xattr -dr com.apple.quarantine <package>` (SPEC-014 §4.3).

### Fixed

- **A workspace's lock entry is keyed the same way whatever members a command
  plans** (#868). Two members spelling one dependency two ways
  (`tinyhttps.workspace = true`, `[dependencies.mcpplibs] tinyhttps.workspace =
  true`) made `-p` of each write its own key and hash. The key is the
  workspace's spelling: its `[dependencies]`, `[workspace.dependencies]`, then
  the members in the order `members` lists them (docs/07, e2e 990).
- **A file `[build] ldflags` names by absolute path is a link input.** A
  replaced prebuilt archive did not relink the program that names it; now every
  link that carries the word depends on the file (docs/04, e2e 991).
- **A partial caret or tilde requirement treats unwritten segments as
  wildcards** (#866, NopeCharon): `^0` is `< 1.0.0`, `^0.0` is `< 0.1.0`, `~1` is
  `< 2.0.0`. A bare requirement is a caret, so the bare partial spellings `"0"`
  and `"0.0"` take the same bounds; before, they matched 0.0.0 alone (docs/05).
- **The TOML reader accepts every escape TOML 1.0 defines** (#867, NopeCharon):
  `\b`, `\f`, `\uXXXX` and `\UXXXXXXXX`. The writer escapes every control
  character in turn (`\uXXXX` where TOML has no short form), so a normalised
  manifest that holds one is still TOML; `\0` is this reader's extension and is
  never written.

## [2026.10.30.1] - 2026-10-30

### Added

- **Target sets (SPEC-015).** A `--target` whose first segment is a system
  word names every row of the target table with that system and environment:
  `openkal` is `x86_64-openkal` and `aarch64-openkal`, `linux-musl` the musl
  rows this mcpp builds. Each member is a leg. `build` builds every leg (planned
  one after another, built at once); `run` runs the first leg this machine
  reaches, its own architecture first; `test` runs the legs it reaches, reports
  the others built and not run, and fails when no test ran. The `mcpp.build`
  envelope adds `legs`, the events their `triple`; `self env` adds `legs`
  (e2e 963). `[build] target` takes one target.
- **Tests built once, run elsewhere.** `mcpp test --no-run --archive <file>`
  writes every leg's tests with `mcpp-tests.json`; `mcpp test --archive <file>`
  in a checkout runs what this machine reaches and builds nothing. The archive
  is a tar compressed as its name states (`.tar.gz`, `.tgz`, `.tar.zst`,
  `.tar.xz`, `.tar`); another name is refused before the build (e2e 964). A
  leg of the host's own system runs from an archive as an openkal leg does
  (e2e 989, on every system); on macOS the first build of this release started
  none of them, giving each an environment entry of an empty name.
- **The build's contract, `${mcpp.contract}`.** Every configuration writes
  `mcpp-contract.json` beside its compile database: the compiler of each
  language with the words every unit is compiled with (target, sysroot,
  target-side headers, platform and profile flags), and the link driver, its
  words and the archiver. A build program's action names it with
  `${mcpp.contract}` and reads it while ninja runs, so a foreign build system
  compiles for the target as the engine does; the engine's own C++ dialect and
  module words are not in it (e2e 982). mcpp-plugins 0.21.0's `deps-cmake`
  compiles a cross build's subproject from it.
- **`[platform] runner.hosts`, carrier entries and `descriptor_keys`.** A
  platform states the `<os>-<arch>` pairs its runner exists for, any number of
  carrier entries each for the pairs in its `hosts` (an entry of a carrier
  model this mcpp does not build is skipped with a warning), and the
  descriptor blocks its targets read (SPEC-013 §1.1, §10, §11, §14).
- **`runs_on` in `mcpp-package.json`.** Where a package runs is computed once
  when it is packed: `self`, the pairs it runs on with what it carries, and
  `with.<runner>`, the pairs it runs on given the machine's runner.

### Changed

- **A pack holds the legs it names (SPEC-014 2.0).** `--target
  x86_64-openkal` packs that architecture; `--target openkal` packs both into
  one tree. The platform no longer widens a pack: `[platform] universal`,
  `[pack] universal` and `--no-universal` lose their effect, with a message
  that names the new spelling (`[pack] targets = ["openkal"]`; docs/51).
  Images of a platform with a runner have one layout whatever the number of
  legs: `bin/<name>`, `bin/<name>.exe`, `lib/<arch>/`, and with
  `--mode self-contained` `libexec/<runner>/<os>-<arch>/`. The image embedded
  in a carrier belongs to `--pkg-format single-file` only. A set of native
  programs is a package per leg (e2e 955, 983, 984).
- **The Windows launcher is a program.** `bin/<name>.exe` replaces
  `bin/<name>.cmd`: no "Terminate batch job" prompt, and the process is named
  after the package. The POSIX launcher hands over to it under Git Bash, MSYS
  and Cygwin.
- **`--systems` takes `<os>`, `<os>-<arch>` and `all`, and `[pack] systems`.**
  `--pkg-format` takes a list of containers of one staged tree (`tar,okb`),
  built once (e2e 985). Single files cover legs × systems (e2e 986).
- **The pack summary names where the package runs.** `Runs on` and one `Not
  covered` line per pair the package does not reach; `mcpp.pack` adds
  `pkgFormats` and `runsOn`. A tree that runs nowhere is refused.
- **A target reads the descriptor blocks its row names, never the build
  machine's (#851).** A target that is not Linux, macOS or Windows read the
  block of the system mcpp ran on, so a Web build took a dependency's `linux`
  block on Linux and its `windows` block on Windows, and an ok image the block
  of whichever system built it. Each row now names its blocks in order:
  `wasm32-emscripten` reads `emscripten`, then `linux`; `<arch>-openkal`
  `openkal`, then `linux` (a platform may state its own); iOS `ios`, then
  `macosx`; bare metal `none`. Version resolution, the synthesised manifest
  and the index refresh read the same block (unit `DescriptorKeys`).
- **The Web link carries the profile's optimisation level (#851).** emcc runs
  wasm-opt and minifies the JavaScript launcher at the link, which had no
  `-O`: a release Web program was linked at `-O0`. The hello world's
  JavaScript is 13 KB rather than 66 KB (e2e 981).
- **`[target.<sel>.abi] exceptions` takes the model (#851).** `"wasm"` selects
  WebAssembly's exception handling (`-fwasm-exceptions`), `"js"` the
  JavaScript model; `true` keeps the JavaScript model it has selected since
  2026.9.12.3. The model is part of every cache key (e2e 981).
- **`mcpp emit xpkg` names where a package runs (#860).** A
  self-contained universal package's entry named every system with every
  image architecture, so an Intel Mac installed a package that carries no
  runner for it. Each system's block names the architectures `runs_on` gives:
  the carried runners for a self-contained package, the pairs the platform's
  runner exists for otherwise.

### Fixed

- **A name two dependencies answer to is no package's (#852).** Two
  dependencies whose manifests both say `rules` warned on every build, and the
  bare name went to one of them. It is now published for neither:
  `MCPP_DEP_AMBIGUOUS_RULES` lists the qualified names, each qualified name
  keeps its own directory, and `dep_dir("rules")` ends the build program naming
  both (e2e 980).
- **Programs start in the Android app sandbox again (#857).** Under `run-as`
  (SELinux `runas_app`) every program mcpp started failed with "not found"
  since 2026.10.26.2. A static strace showed one failing call, before any
  process was created: the root directory opened for reading, which the
  domain may search but not read. openkal-linux 0.18.3 opens every directory
  handle with `O_PATH`; mcpp is built on mcpplibs.os 0.2.3, which pins it, and
  openkal-platform 0.18.0 carries it to every ok image and hosted program.
- **A gzip stream over 4 GiB.** zlib counts in 32 bits, and mcpp handed it the
  whole tree at once: a `.tar.gz` of more than 4 GiB was refused as "an input
  over 4 GiB", by `mcpp pack` and by a test archive alike. Input and output
  now pass in pieces of 1 GiB, so such a tree is one gzip member as any other.
- **A program that cannot be started is reported with the system's account.**
  Every condition beyond not found, permission and not a program was reported
  as "error 5" (EIO), the system's own message dropped. The classification now
  covers invalid, no memory, directory, not supported and too large, and the
  report of `mcpp test` and `mcpp test --archive` carries what was being done
  and the kernel layer's value.

## [2026.10.29.1] - 2026-10-29

### Fixed

- **An image of another architecture runs through its execution host.**
  openkal-platform's runner is `{ cmd = ["okrun", "{}"], host = "same-arch" }`,
  and its first word resolved to the `okrun` built for this machine whatever
  the execution host: `run_under = ["qemu-aarch64"]` for `aarch64-openkal` on
  x86_64 handed qemu the x86_64 okrun ("Invalid ELF image for this
  architecture"). A `same-arch` runner runs on a machine of the artifact's
  architecture, so with an execution host named (`[target.<t>] run_under`, or
  `MCPP_TARGET_<T>_RUN_UNDER`) a runner that is the platform's tool is now the
  platform's runner for that architecture: the carrier with nothing carried,
  built for this system, the program a self-contained universal package
  carries under `libexec/<runner>/<os>-<arch>/` (SPEC-013 §10). `mcpp run` and
  `mcpp test` of `aarch64-openkal` pass under `qemu-aarch64` on x86_64 Linux
  (e2e 960). With nothing named the refusal stays; `--no-runner` keeps its
  meaning; a platform with no carrier, or a system and architecture this mcpp
  builds no program for, is refused rather than handed this machine's tool. In
  a platform package, `mcpp test` with no `--target` runs a target of another
  architecture an execution host is named for, and reports the others built
  and not run, as before (measured on a copy of openkal-platform 0.17.3).
- **`mcpp test` prints the refusal in full, once.** The reason a target is
  not run here was recorded silently and the summary printed its first line,
  so the `run_under` line it carries never reached a person (SPEC-013 §18,
  criterion 7). It is printed as a warning before the first test it leaves
  not run, once per build; the summary keeps the first line (e2e 960).
- **`mcpp self env --target` states how the target runs here.** It reported
  the runner resolving to this machine's `okrun` for `aarch64-openkal` and
  said nothing of the refusal. It now prints the refusal on a `run` line
  (JSON `runner.refusal`), the architecture of the runner's program
  (`runner.arch`), and, with an execution host named, the other architecture's
  runner, whether the first run has built it (`runner.built`; `self env`
  builds nothing) and the execution host's program (`runUnderProgram`)
  (e2e 960).
- **`mcpp test --target` records its program build under the target.** The
  package's programs, built before its tests, were recorded in the build cache
  as this machine's build, so the next bare `mcpp run` printed `fingerprint
  changed (… → …), full rebuild`; `mcpp run --target` was fixed for the same
  defect earlier (e2e 960).
- **A self-contained package of one ok image is a program of the image's
  architecture.** `mcpp pack --target aarch64-openkal --no-universal --mode
  self-contained` built the carrier for this machine's architecture: an x86-64
  program carrying an aarch64 image, which runs on no machine. The carrier is
  now this system's program of the image's architecture, as a single file's
  is; a row this mcpp builds no program for is refused before the generated
  project is packed, naming the row (SPEC-014 §1.2; e2e 961).
- **`mcpp pack --target <t> --list-formats` lists that target's formats.** The
  plan ignored `--target` and listed this machine's; for an ok-image target
  it now lists `okb`, which the platform's plugin provides (SPEC-014 §6;
  e2e 961).
- **`mcpp emit xpkg` describes a package for the system its program runs on.**
  Every triple that was not Windows or macOS was written `linux`: a
  `wasm32-emscripten` package became a Linux entry with `archs = {"wasm32"}`.
  An entry's `xpm.<system>` installs a program of that system for machine
  architectures. A package of one leg is now described for the system and
  architecture of its program: the triple's for a Linux (other than Android),
  macOS or Windows target, and for an ok image packed with its carrier
  (`--no-universal --mode self-contained` or `static`) the carrier's, which
  the package now records in `mcpp-package.json` `systems` (and the `mcpp.pack`
  envelope's), e.g. `["linux-aarch64"]`. A package whose program is no program
  of a system -- a WebAssembly module, an Android or iOS application, a
  bare-metal image, an ok image without its carrier -- is refused, naming the
  route that distributes it: a page through `dist-web`, or the platform's
  universal package (SPEC-014 §4.5, §8; e2e 961, 962).
- **`--pkg-format single-file` is refused on a WebAssembly target.** A single
  file is an executable of one system; the pack tried a `wasm32-linux-musl`
  launcher. The refusal comes before anything compiles and names `tar`,
  `zip`, `dir` and a provider's format (SPEC-014 §1.5; e2e 962).
- **The release requests its index bump with the permissions its token has.**
  `bump_index.sh` started the index's updater with a workflow_dispatch, which
  needs Actions: write; the release's token holds Contents and Pull requests
  (measured: a workflow_dispatch 403, a repository_dispatch 204). It now sends a
  repository_dispatch of type `xpkgindex-update` naming `xim:mcpp`, which the
  index's `xpkgindex-update-request.yml` passes on to the updater
  (openxlings/xim-pkgindex#1087).

### Changed

- **SPEC-013 1.2 and SPEC-014 1.3** state the rules above, and how ok images
  relate to the web: an ok image is position-independent ELF for x86_64 and
  aarch64 that imports only `kal_*` and runs in executable memory its loader
  publishes, an okb holds ok images only, and the web is reached through the
  `wasm32-emscripten` target and the `dist-web` provider, openkal API code
  through openkal-emscripten.

## [2026.10.28.1] - 2026-10-28

### Fixed

- **A package's cache key covers every package whose module it imports.**
  A BMI is bound to the BMIs it read, and the key folded in only the
  dependencies a manifest states. A package can import a module its manifest
  does not name: the libraries of a build program import the engine
  interface (`mcpp`), which the engine adds to the build program's graph.
  Such a package was served an entry compiled against another BMI of that
  module and failed with "CRC mismatch" (measured: `mcpp.plugins` in a build
  of an ok image, over a cache earlier builds had filled). The provider of
  each imported module is now an upstream of the importer's key, a declared
  edge or not; a module this build generates for a dependency below its
  consumer's root is not one (e2e 849). e2e 959 serves a package an
  interface it does not declare at two versions; the upgrade lane gains a
  `programs` variant that builds an ok image over the previous release's
  cache.
- **A build ended by SIGTERM exits 143 however the race falls.** The watcher
  that takes a request to end over ends the programs mcpp runs, writes the
  cancelled record, runs the cleanups and then ends mcpp as asked; the main
  thread, woken by its compiler's end, could return from `main` first with
  the build's own failure (exit 1, seen once on CI in e2e 936 H). The end of
  `main` now ends mcpp as the request asks, after the watcher has finished.
- **`mcpp emit xpkg --package` names each system's program directory.** The
  packages of one program for several systems may place it apart: a Windows
  package holds the program at its root, a POSIX one under `bin/` beside the
  root's convenience script. The entry registered the first package's
  directory for every system, so on Windows xvm pointed at a `bin/` the
  package does not have. It now writes `bindir[os.host()]` from a table of
  each system's directory when they differ (SPEC-014 §8).
- **`mcpp emit xpkg --package` states the runner dependency with its
  namespace** (`deps = { "xim:okrun" }`). A bare name turns ambiguous once a
  second index the home lists has a package of that name, and xim-pkgindex's
  `check-dep-namespace` refuses it for a published package.
- **The install of an `emit xpkg --package` entry finds the package.** It
  looked the archive's directory up with `os.dirs("<name>-0.1.3-*")`, and
  libxpkg's `os.dirs` lists `<base>/*` without matching names: no xlings
  install of such an entry succeeded. The directory is now the downloaded
  archive's name without its extension, which is what `mcpp pack` names it
  after, so it holds for every system, architecture and later version; an
  archive renamed since it was packed, or a file xim does not unpack, is
  refused when the entry is written. `mcpp pack --merge -o <archive>` names
  the merged package's directory after its output as `mcpp pack -o` does,
  where it kept the first input's, so a merged package is described as
  every other is.
- **`mcpp emit xpkg` refuses a word that is not an option.** Each archive is
  its own `--package`; `--package a.zip b.zip` (a shell glob's expansion)
  described `a.zip` alone and left `b.zip` out without a word.
- **The release proposes its index bump again.** `bump_index.sh` waited for
  `auto/bump-xim-mcpp-<version>`, and the index's updater opens
  `auto/bump-xim-mcpp`; the proposal is now found by the marker in its body.
  A dispatch the token is refused for (it needs Actions: write on
  openxlings/xim-pkgindex) names the permission and the command a maintainer
  runs.

### Changed

- **`upgrade-lane-logs/` is no longer in the tree.** A local run's logs were
  committed with 2026.10.17.1; the directory is ignored, as the lane writes
  it beside the workspace for CI to upload.
- **SPEC-014 1.2** states what 2026.10.27.1 already does: a package's name
  carries its mode's suffix, a single file's launcher exits 127 on its own
  failure, `--merge` takes its container from `[pack] format` before `-o`, and
  `--linkage static` moves this machine's row and each `-linux-gnu` `--target`
  to musl while a project's own `[build] target` is packed as it is.

## [2026.10.27.1] - 2026-10-27

### Added

- **Platforms: the configuration of a class of targets as one versioned package**
  (SPEC-013; docs/35). A package's `[platform]` section states the targets it
  serves, their toolchain and target base, the package for each target-side
  layer (`[platform.layers]`, or `false`), the tools built for this machine
  (`[platform.tools]`), the compile flags (`[platform.build]` and its
  `cfg(...)` tables), the link (`[platform.link]`: `driver`, `flags`, `start`,
  `script`, `inputs`, the names `exe` and `shared`, the `seal` steps), the
  runner (`{ cmd, host = "same-arch" | "any", exclusive }`) and named runners,
  the carrier of a self-contained program, a plugin run in the platform phase,
  a version group (`[platform.versions]`) and the part a host triple takes
  (`[platform.hosted]`). The engine selects a platform for the target graph
  (`--platform`, `MCPP_TARGET_<T>_PLATFORM`, `[target.<selector>] platform`,
  `config.toml`, the target table) and for the host graph (`--host-platform`,
  `MCPP_HOST_PLATFORM`, `[host] platform`), merges the overrides a project and
  this machine write under the same key names, adds the layers and tools the
  graph lacks (a layer a package of the graph provides is left to it), links,
  seals and names the artifact, runs it, and reports every value with its
  source. `cfg(platform = "<name>")` selects by platform.
- **`x86_64-openkal` and `aarch64-openkal` need no declaration.** The target
  table selects `mcpplibs.openkal-platform` for both rows, and the platform
  states what a project wrote by hand in 2026.10.26.2: `llvm@23.1.3`,
  openkal-musl, openkal-llvm-runtime, `okld` and `okrun`, the image's flags,
  its link and seal, `{name}.oke` and `lib{name}.okso`, the runner and the M3
  carrier. A project that names only its sources builds, runs, tests and
  packs an ok image. The engine holds no openkal code (`src/okimage` is
  removed).
- **The host graph's platform.** With `[host] platform` build programs and
  their libraries are compiled as ok images of this machine's architecture,
  with one toolchain on Linux, macOS and Windows, and run by the platform's
  runner; a platform's own tools are always built natively. e2e 953; a
  platform package unrelated to openkal is e2e 952.
- **Protocol 17** (SPEC-007 R9.10): `link_driver`, `link_input`,
  `link_input_from`, `artifact_name`, `seal` and `run_host`, stated by a
  platform's plugin in the platform phase (`mcpp::phase()` is `"platform"`)
  or by any build program in its build phase.
- **One configuration, without a build.** `mcpp self env --target <triple>`
  (`--host`, `--format json`) reports the toolchain, the platform with each
  field's source, the tools, the runner and its program; `mcpp toolchain
  install --target <triple>` fetches the target's platform and builds its
  tools; `mcpp toolchain list` has a PLATFORM column.
- **`mcpp test` builds the package's programs first** and gives each test
  `MCPP_BIN_<NAME>`, the path of the program `<name>`. In a platform package
  with no `--target`, it builds the tests for each of the platform's targets
  and runs those of this machine's architecture.
- **Packaging along three axes** (SPEC-014; docs/10): `--linkage
  static|shared` (the program's dependency linkage; on Linux `static` is the
  musl row), `--mode system|vendored|self-contained` (what the machine
  provides; `--mode static` is `--linkage static --mode self-contained`),
  `--pkg-format tar|zip|dir|single-file|<provided>` (what is delivered; a
  format left unstated is a zip for a Windows program and a tar elsewhere) and
  the legs (`--target`, repeatable). Impossible combinations are refused before
  the build. `[pack] linkage`, `format`, `compress`, `sign` and `universal` are
  the project's defaults. e2e 954.
- **Universal packages.** A platform with `universal = true` (openkal-platform)
  packs every one of its targets into one package, `<name>-<version>-<platform>`,
  with `lib/<arch>/` per leg and generated launchers (`bin/<name>`,
  `bin/<name>.cmd`) that pick the machine's architecture and start the
  platform's runner; `--mode self-contained` adds the runner of each system of
  `--systems` and each architecture under `libexec/`, built over the platform's
  hosted arrangement on any machine (a macOS or Windows runner is packed on
  Linux with no SDK and no C run-time of that system); `--no-universal` packs
  the selected target alone. e2e 955.
- **Single files.** `--pkg-format single-file` writes one executable: for a
  native program the engine's launcher carrying the staged tree as a zstd
  frame, extracted once into the user's cache under the payload's sha256 and
  run from there; for an ok image the platform's carrier running the image
  from memory, one file per system of `--systems`. e2e 956.
- **Compression in mcpp's own codecs.** `--compress gzip|zstd|xz|none[:level]`
  (`.tar.gz`, `.tar.zst`, `.tar.xz`, `.tar`) with zlib, zstd and liblzma as
  dependencies of mcpp: no compressor is looked for on `PATH`, and an archive
  is the same bytes on every host. A zip's entries are deflated (`gzip`) or
  stored (`none`).
- **`mcpp-package.json` and what reads it.** Every staged tree describes its
  package: platform, the three choices, legs, systems, how it starts, and each
  file with its role, leg and sha256. `mcpp pack --merge a --merge b` joins
  packages written on several machines (legs and systems united, one digest
  per path); `mcpp emit xpkg --package <archive> --url <prefix>` writes the
  xim-pkgindex entry, one asset for every system for a universal package with
  its runner as a dependency. `[pack] sign = [argv]` signs each program, image,
  library and loader before the container, and each single file. e2e 957.
- The `mcpp.pack` envelope gains `linkage`, `mode`, `pkgFormat`, `legs`,
  `systems` and each file artifact's `sha256`. A platform's plugin may provide
  package formats (`pack-format`, `artifact` actions) in the platform phase.
- `mcpp.lock` records the packages a platform added, and those only they
  reach, with `origin = "platform"`, and names each entry's configurations in
  `targets` (absent for an entry of this machine's native configuration alone,
  so a lock of a natively built project is unchanged): a build for this machine
  and a build or pack for an ok image leave each other's entries as they were.
  The `plan` event and `result.json` carry `configuration.platform` and
  `hostPlatform`.

### Changed

- **`--pkg-format` is the package format of `mcpp pack` and `mcpp run`.**
  `--format` there is the earlier spelling and prints a warning; on every other
  command `--format` is the output encoding.
- The reason `image-tool-absent` is `platform-tool-absent`; new reasons
  `platform-not-a-platform`, `platform-target-unserved`,
  `platform-version-group` and `platform-phase-directive`.
- A layer the target's platform added is reported `platform`, and the
  platform follows on a `Platform` line (`Host platform` for the host graph).
- A version of a dependency the index does not have is stated by mcpp: which
  index, its revision and age, and whether it was refreshed now and why not;
  the provider's own report is printed under `-v`.
- A package shared by several configurations of one command is announced once.
- **With `trim_paths`, clang is given `-ffile-reproducible`** (clang 17 and
  later): `__FILE__` takes the target's separator where clang applies it. An ok
  image built on Linux and one built on macOS are the same bytes; one built on
  a Windows host is not, because clang keeps the `\` it joined an included
  path with for a POSIX target (#850, upstream), and `mcpp pack --merge`
  refuses its images beside the others.
- **`--pkg-format tar` writes `.tar.gz` on every host, Windows included**, with
  mcpp's own zlib, for a program's package and a library's alike; no `tar` or
  `gzip` program is run. `--compress none` writes `.tar`.
- `x86_64-openkal` and `aarch64-openkal` select openkal-platform 0.17.3
  (openkal-musl 0.22.6, openkal-llvm-runtime 0.16.6): the C library takes a
  program's arguments when it is entered, which a hosted program on macOS did
  not receive.
- A platform's link with `ld.lld` itself finds the linker as `ld.lld`, `lld`
  or `lld-link` beside the compiler (a Windows payload ships `lld-link`, run
  with `-flavor gnu`); `mcpp explain <reason>` explains each `platform-*`
  reason. A build program's cached run is replayed only while what it named
  below its output directory is there (e2e 958).

### Fixed

- **A version the local index lacks is refreshed for when its install is
  refused.** The walk refreshes the index when a descriptor is missing, and not
  when a descriptor is present without the version asked for (version tables
  are per system, so that absence is not proof). The provider's "not found" for
  the version is, and it now reaches the refresh policy (offline,
  `[index] auto_refresh`, the debounce, one sync per run); after a refresh the
  install is asked once more. A dependency on a version published after the
  index was last synced (`openkal-llvm-runtime = "0.16.3"`) was refused until
  `mcpp index update`. e2e 949.
- **A kernel-abi package over the system's C library is placed into the shared
  image that reaches it.** Every package providing an `mcpp:` layer was a
  boundary of static placement and went into programs only, which is right for
  a C library or a C++ runtime. On a hosted target openkal-linux (-macos,
  -windows) sits on the system's C library and is an ordinary static library
  under `mcpplibs.os`; a shared image reaching it was left with `kal_*`
  undefined, and CPython could not load an extension built on `mcpplibs.os`
  (`undefined symbol: kal_process_close`). A `kernel-abi` provider is now a
  boundary only when a C library of the graph sits on it. e2e 950.
- **A kernel-abi package over the system's C library leaves a hosted row's
  toolchain in place.** The musl and windows-gnu rows name the payload that
  supplies the target's C library, and a graph that supplies a C library
  replaces it; a kernel-abi package counted as one. On linux-aarch64 a project
  reaching openkal-linux through `mcpplibs.os` then compiled `--linkage
  static` (the musl row) with the machine's llvm against glibc's headers. A
  kernel-abi package now supplies the system only on a target that has none of
  its own (a freestanding or a loader-supplied row). e2e 292.
- **A package whose descriptor was read is the only one asked for.** A refused
  install of a namespace-omitted dependency was tried again as
  `compat:<name>` and `compat.<name>`, shown as downloading, and reported with
  three addresses, although the descriptor had named the package in
  `mcpplibs`. The compat spellings are tried only when no descriptor could be
  read.
- **Two versions of a package that exports a header directory or provides a
  target-side layer are refused**, naming both requests. A renamed copy kept
  its C names and link symbols, and the two met in one link or one include
  path at a place that named neither.
- **A version group is checked before the platform completes the graph.** A
  family package the project pinned outside the group is refused as the
  group's conflict, with both remedies.
- **The std module of a macOS build whose C library is the graph's takes the
  deployment floor** every unit takes; it took the running system's version.

## [2026.10.26.2] - 2026-10-26

### Added

- **`x86_64-openkal` and `aarch64-openkal`: one ok image per architecture**
  (openkal SPEC clause 12). The image is compiled for no operating system
  with the convention's flags, linked by `ld.lld` into an ET_DYN entered at
  `ok_main` (`bin/<name>.oke`, or `lib<name>.okso` for an image another
  loads), and published only after `okld note` has written its requirements
  note and `okld check` has checked it. `okrun` runs it on Linux, macOS and
  Windows and is the target's runner. Both programs come from the dependency
  graph: `[build-dependencies] openkal-tools = { tools = ["okld", "okrun"] }`.
  The C library and the C++ run-time inside an image are packages; the
  payload's libc++ is not offered to an image.
  A build that links an image with no `okld` in the graph is refused with
  the machine-readable reason `image-tool-absent`.
  The tools a workspace's root package declares are its own, as any root's
  are.
  `mcpp pack --mode self-contained` reads the declaration of openkal-tools a
  build resolves: after workspace inheritance and in the target's
  `[target.'cfg(os = "openkal")'.build-dependencies]`.

- **A program's beginning can be a dependency's entry target, and a
  freestanding image states the symbol it is entered at** (#845). A framework
  declares `[targets.<n>] kind = "entry"` with the translation unit that
  supplies `main`, and a program selects it with
  `main = { from = "<dependency>/<entry>" }` in place of a file of its own; a
  test suite does the same with `[test] main`. The entry is compiled in its
  package's context with its own flags, linked only into the programs that
  select it, gated by its `required_features`, and its `windows_entry` is
  inherited. `start = "<symbol>"` on a program, an entry, a row or `[test]`,
  and `mcpp:link-start` from a board package's build program (protocol 16),
  name the ELF entry of a freestanding image; statements that disagree are
  refused naming each, the symbol must be defined (it was a linker warning and
  an image entered at address 0), and the build reports it on an `Entry` line
  and in the result record's `entry`. A file a target names as `main` on any
  row is no longer linked as an ordinary source on the other rows.

### Changed

- **mcpp keeps no operating-system layer of its own.** `modules/platform` is
  removed; mcpp reaches the operating system through mcpplibs.os 0.2.0, and
  what was mcpp's own meaning under that name now lives in the module that
  owns it: the environment of an invocation in the `invocation` package, the
  constraints of a run in `mcpp.effects`, every program mcpp starts in
  `mcpp.run`, the loader environment and the run-time search in
  `src/runtime`, command-line spelling in `mcpp.build.command_line`, the
  platform keys and the Apple SDK in `toolchain-model`, the terminal and key
  input in `src/ui`, the home's lock and trust check in `mcpp.home.files`.
  The one primitive kept per system is the lock every release of mcpp takes
  (`src/native/posix`, `src/native/windows`). A program is found on PATH
  without a shell, with PATHEXT's suffixes on Windows, and the current
  directory is not searched on Windows. A list of directories in an
  environment variable (`PATH`, the run-time library path) is read and written
  with `mcpplibs.os`'s `split_list` and `join_list`: an empty entry is
  skipped, and a quoted entry on Windows is unquoted.
- **A program mcpp starts is named by its argument vector.** Compiler probes,
  git, xlings, tar, strip, patchelf, readelf and vswhere are started without a
  command interpreter, with their additions to the environment given to them
  alone; the interpreter runs only commands that are text by nature (a
  `[hooks]` command, an MSVC environment script, and the command lines mcpp
  composes and records as text, as ninja's rules are). On Windows the
  interpreter receives `cmd.exe /d /s /c "<command>"` as one string. Every
  started program reads an empty standard input unless it is the program
  `mcpp run` becomes, and runs in a unit that ends with mcpp.
- **No signal handlers.** A request to end (SIGINT, SIGTERM, SIGHUP, a
  console's control events) is taken over by mcpplibs.os and read by one
  watcher thread, which ends the units of the running programs, writes the
  interrupt files, restores the terminal and ends mcpp as the request would
  have; the exit codes of §5 are unchanged. A closed standard output ends mcpp
  in the same order (`mcpp … | head`: 141 to a shell on POSIX). Every program
  mcpp starts begins with SIGPIPE at its default, although openkal ignores it
  for its own writes.
- **mcpp does not write its own process environment.** Variables mcpp states
  (its home, `--offline`, a hook's variables, xlings' home and PATH) are this
  invocation's statements, read by every lookup mcpp makes and given to the
  programs it starts; an xlings invocation's environment is the started
  program's, on Windows as elsewhere.

### Fixed

- **A dependency upgraded to a cached version replaces the previous version's
  files.** A package's BMI and objects are staged from the build cache at paths
  named by the module and the source, not by the cache entry, and staging under
  `--verify size` took a destination of the source's size as already staged.
  After an upgrade the previous version's files are at those paths, and a
  change that keeps their sizes (a constant) left them in place: the program
  ran the old code, and a unit compiled against the new graph failed with
  `CRC mismatch` (GCC). A destination that can be read is now compared by
  content under every mode; an equal size is accepted only for one that cannot
  be opened (a language server holding it). e2e 948.
- **A compile whose status could not be written fails at once.** A detached
  module compile reports its status in `<slot>.rc`, which appears by a rename
  after the number is written. On a full disk the file appeared empty and the
  build waited for a number until its two-hour limit; an `.rc` with no number is
  now a failed unit, said as such.
- **A WebAssembly link writes its `.wasm` again.** 2026.10.26.1 published every
  POSIX link through a temporary name, and Emscripten names the file it writes
  beside the output after the output: a link to `app.js.tmp` wrote no
  `app.wasm`, the edge's implicit output was missing, and `mcpp pack` of a
  `wasm32-emscripten` program (mcpp-plugins' `dist-web`) found no stem family.
  A WebAssembly link is in place, as a PE link is.
- **A module's indirect import is found whatever map its importer has (GCC).**
  A unit that reaches another package's module is compiled with a module map,
  and a unit that imports only the root's modules with GCC's own mapper. A BMI
  records the paths of its imports as its compile's mapper spelt them, and the
  map named no repository, so a unit with a map that imported a root module
  compiled without one looked for that module's import beside the build
  directory (`failed to read compiled module`, `Bad import dependency`). The
  map now names the BMI directory as its repository (`$root gcm.cache`) and
  every path below it, as GCC's own mapper does; the dyndep step reads the
  same form. The same cause failed `import std.compat` in a unit with a map, in
  any project with a dependency. A dependency's BMI that an earlier mcpp put in
  the global build cache spells its imports the earlier way, so the cache key
  of a package that provides a module under GCC carries the spelling: such a
  package is compiled once more after the upgrade, and a package of object
  files keeps its entry.
- **`mcpp update` moves a branch dependency forward again.** The record of
  the previous build was replayed although mcpp.lock had been cleared, so the
  next build kept the old commit and wrote it back. A recorded build is now
  replayed only under the lock it was planned with.
- **A git branch reached through another package is locked.** mcpp.lock
  recorded only the branches the project itself declared, so a branch two
  edges away moved to its tip on every build and stopped an `--offline` build
  ("mcpp.lock records no commit for branch"). It is now recorded under the
  package's qualified name and read back as its anchor.
- **A root's checkout answers a dependency's request by version that no index
  carries.** The root's path or git declaration of a package overrides a
  dependency's request for it by version, but the request was first given to
  the index to select, and a package the index did not carry yet (a root
  pinning a checkout ahead of a release) refused the build with "no package
  found for exact selector". The root's checkout now answers it; a
  requirement the checkout does not satisfy is still refused.
- **A build program compiled against an updated interface of the same mcpp
  version reads the new interface.** The compiled `mcpp` module of build
  programs was kept by mcpp's version alone, so a build of mcpp between
  releases that added a directive served the previous interface. It is kept by
  the version and a digest of its text.
- **A request by version the local index cannot answer refreshes the index
  wherever it is in the graph.** The refresh before the dependency walk asked
  only about the root's and the selected members' `[dependencies]`, so a
  version named by a path dependency, by a package's own manifest or in a
  conditional table, and published after the local index was fetched, refused
  the build ("no package found for exact selector") with no refresh at all.
  The miss now asks the refresh policy (offline, `[index] auto_refresh`, the
  debounce, one sync per run) and the selection is made again; a namespace the
  index cannot refute still never refreshes.
- **A dependency written `workspace = true` under a target selector or behind
  a feature receives the workspace's source.** Only `[dependencies]`,
  `[dev-dependencies]` and `[build-dependencies]` were merged, so a git or path
  dependency of `[workspace.dependencies]` inherited in
  `[target.'cfg(...)'.dependencies]` or `[feature-deps.<f>]` kept an empty
  version and resolved from the index. Such an entry no workspace declares is
  now refused by name, as one in `[dependencies]` is.
- **A branch pushed to between `git ls-remote` and the clone is still
  fetched.** The clone of a branch is one commit deep, so a push between the
  two left it at a newer tip without the commit the build had resolved, and
  the build stopped at `unable to read tree`. That commit is now fetched by
  its name, or, from a server that refuses that, with the branch's history.
- **Switching workspace members under `trim_paths` no longer recompiles their
  shared dependencies** (#844). The prefix map of the whole plan was part of
  the flags every unit shares, so a dependency's command line named the roots
  of the members being built, and `--release -p cli` then `-p gui` recompiled
  the common packages each time. A unit's map is now the fixed roots and the
  roots of its own package's dependency closure.

## [2026.10.26.1] - 2026-10-26

### Added

- **The build stream and the result record.** `mcpp build --message-format
  json` writes NDJSON events (`plan`, `waiting`, `progress`, `diagnostic`,
  `artifact`) and ends with the `mcpp.build` envelope. Every build writes
  `target/<triple>/<fp>/result.json` (`running`, then `ok`, `failed` or
  `cancelled`) and `target/.last-result.json`: the command, the caller
  (`MCPP_CLIENT`), the artifacts with how `mcpp run` starts each one, and the
  compilers' diagnostics with path and range. `mcpp run --print-launch` prints
  the `mcpp.launch` envelope instead of starting the program.
- **`--deny <effects>` and `MCPP_DENY_EFFECTS`.** A run stops before the first
  effect its caller denied (`init-mcpp-home`, `write-project`,
  `write-global-cache`, `network`, `exec-build-script`), names it, and exits
  `5`; a denied `write-global-cache` uses the project's own cache instead.
  `--offline` counts as `--deny network`.
- **Queries.** `mcpp search [keyword] --format json` (`mcpp.search`, every
  package when no keyword is given), `mcpp index list --format json`
  (`mcpp.index`) and `mcpp pack --list-formats` (`mcpp.pack.formats`).
- **`mcpp --home <dir>`** runs one command with `<dir>` as its home, as
  `MCPP_HOME=<dir>` does.
- **`[build] compile_commands`** names where the project's compile database is
  published, with `MCPP_COMPILE_COMMANDS` for one run and a `config.toml`
  default.
- **A C++ runtime island is declared and verified.** `requires` takes a table,
  `{ layer = "mcpp:c++-abi=libstdc++", visibility = "private" }` (for the
  `c++-abi` layer only), and may be written under `[target.<sel>]`. A declared
  island is linked with the foreign runtime after the program's own and checked
  after the link (`[cxx-runtime-collision]`); a build with a C++ shared library
  beside one is refused (`[cxx-runtime-island]`).
- **llvm with a libstdc++ from the graph.** A package that provides
  `mcpp:c++-abi=libstdc++` (`gcc.libstdcxx`) gives a clang build its headers,
  its `std` module and `-stdlib=libstdc++`. Build programs receive the resolved
  `MCPP_CXX_STDLIB` and `MCPP_CXX_ABI_ROOT`.
- Colour on a pipe when `CLICOLOR_FORCE` or `FORCE_COLOR` asks for it;
  `NO_COLOR` and `MCPP_NO_COLOR` still win.
- Docs: [52 — Driving mcpp from a Program or an Agent](docs/52-driving-mcpp-from-a-program.md),
  [SPEC-011 concurrency](docs/specs/concurrency.md) and
  [SPEC-012 human output](docs/specs/human-output.md).

### Changed

- **The project root's `compile_commands.json` is written only when
  `[build] compile_commands` names it.** Each configuration's database stays in
  its build directory. A copy an earlier mcpp left is no longer updated, and the
  first build that finds it says so once.
- **A foreign C++ runtime is recognised by type.** A runtime library named on
  the link line, or a shared library on it whose `DT_NEEDED` names one, replaces
  the search for `stdc++` in the flags. One no package declares is verified as
  an island: a build that passes proceeds with a warning (`undeclared-cxx-runtime`),
  one that does not is refused.
- `abi:glibc` and `abi:cxxstdlib` read the resolved target side, as
  `requires = ["mcpp:c-abi=glibc"]` and `["mcpp:c++-abi=…"]` do (the
  compatibility reading `abi-capability`).
- mcpp's next-step lines read `help:` (they read `hint:`).
- A manifest's rejection is located at the key it names
  (`mcpp.toml:6:11: error: [build].sources …`), and envelope diagnostics carry
  that location as `path` and `range`.
- `cache list` reads each entry's size from its record; compiler probes and the
  provider handshake are cached under the home, written by a run that plans
  and read by every command (a query such as `self doctor` leaves the home as it
  found it). Measured with xlings 2026.10.26.1: `emit build-database` 71 ms,
  `toolchain list` 44 ms.
- A provisioning failure passes on xlings' diagnostic and no longer suggests
  `xlings install`.
- xlings 2026.10.26.1 is bundled and is the vendored floor: an interface call
  ends with its capability, `--home` selects one run's home, and a hook in a
  project's store finds `xlings`.

### Fixed

- **Two builds of one configuration no longer break each other** (mcpp#839).
  A build directory has a lock from the moment its configuration is known; the
  second build waits, says whose run it waits for, and finds little left to do.
  `mcpp run` releases it before starting the program.
- **A linked file is replaced whole.** A program started while a build links
  never runs a partial file (POSIX: link to a temporary name and rename;
  Windows: the old file is renamed aside).
- **`catch (const std::exception&)` matches across a second C++ runtime**
  (mcpp#838): the foreign runtime is linked after the program's own, so the ABI
  layer binds to one runtime.
- `target/.build_cache` and `mcpp.lock` are replaced atomically; a lock another
  run wrote meanwhile is not overwritten (`[lockfile-concurrent]`).
- A build ended by SIGINT, SIGTERM or SIGHUP leaves its record `cancelled` and
  exits `128 + N`.
- A libstdc++ `std` module source named `std.cc` is compiled as a module
  (`-x c++-module`).

## [2026.10.24.1] - 2026-10-24

### Added

- **The target base.** `[target.<triple>].sysroot` takes a package, a locator
  (`glibc@system`, `musl@system`, `macosx|iphoneos|iphonesimulator@system|<version>`,
  `msvc@…`), a table `{ path = "<dir>", provides = [...] }` relative to the file
  that writes it, or `""`. One statement is resolved once and every reader uses
  it: compile and link lines, the scan, the `std` module, the artifact's loader
  and run path, closure validation, the fingerprint, the reports, `mcpp pack` and
  the runner. Statements come from `--sysroot` / `MCPP_TARGET_<TRIPLE>_SYSROOT` /
  `MCPP_SYSROOT`, then the project, then `[target.<triple>]` in `config.toml`
  (the user's, then the system's), then the target row.
- The C library a base supplies is measured: the driver says where the C runtime
  is, the preprocessor which library and version. Debian multiarch is supplied to
  a gcc that does not know it, so `glibc@system` builds with gcc and clang alike.
  A base older than the compiler's runtime requires is refused before compiling,
  naming both versions (`libstdc++.so.6: GLIBC_2.38` against glibc 2.31).
- A native artifact binds its base: PT_INTERP and RUNPATH name the base's loader
  and C library, and closure validation checks against it. The base's identity
  enters the fingerprint, so a sysroot rewritten in place rebuilds. For such a
  build `mcpp pack` states the highest glibc the program and its packed
  libraries need and writes it to `HOST-REQUIREMENTS`.
- `Using sysroot glibc 2.31 ← third_party/sysroot [custom · mcpp.toml:12]`,
  `mcpp why sysroot`, and `base` / `execution` in `resolution.json`.
  `--managed-only` names a stated base. A new refusal code, `target-base`.
- `SDKROOT` names an Apple SDK on every host, so an SDK produced from one's own
  Xcode on Linux is located as one in Xcode is. An SDK whose `libSystem.tbd`
  lacks the row's slice is refused naming it. The clang `*-windows-msvc` row
  takes `{ path }` for an unpacked Visual Studio tree or a `/winsysroot` layout.
- **The execution host.** `[target.<triple>].run_under` (also in `config.toml`,
  overridden by `MCPP_TARGET_<TRIPLE>_RUN_UNDER`, `none` clears) is composed in
  front of the runner. Runners receive `MCPP_RUN_TRIPLE`, `MCPP_RUN_KIND`,
  `MCPP_RUN_MODE`, `MCPP_RUN_ID`, `MCPP_RUN_CLOSURE` (a versioned JSON closure)
  and `MCPP_SYSROOT`; their exit status is the program's. An Apple artifact on a
  host that is not macOS is refused before anything runs, naming `run_under`.
- A toolchain phase may state `sysroot` beside `spec`.
- Profile keys `ndebug` and `trim_paths`, on by default for `release` and `dist`.
  `trim_paths` maps each package's sources to `<name>@<version>/…` and the store,
  home, build directory, toolchain and sysroot to `/mcpp/…`, and writes
  `source-map.gdbinit` / `.lldbinit` when there is debug information. It
  applies to what `build`, `run` and `pack` produce; `mcpp test` keeps paths,
  because a test binary finds its fixtures through `__FILE__`.
- `x86_64-ios-sim` is `verified`: CI builds it on Apple silicon and runs it on
  an Intel Mac's simulator.

### Changed

- **`release` and `dist` define `NDEBUG` and trim source paths.** `assert`
  compiles out there, and an artifact no longer carries the directories of the
  machine that built it (mcpp#832). Write `ndebug = false` or `trim_paths =
  false` under the profile to keep the previous artifact; the first shipping
  build after the upgrade says so once. Both profiles rebuild once; `dev` does
  not.
- Bundle xlings 2026.10.24.1 and raise the vendored floor to it: a script
  package's alias quotes its path, so its hook loads under a home whose path
  holds a space (openxlings/xlings#699, mcpp#832).
- The getting-started guide, the features page and the usage skill describe
  package-owned project templates and the `mcpplibs.mwrap` adapter convention
  (mcpp#835, #836).

### Fixed

- A stated sysroot hands the linker `--sysroot` (gcc's clean link specs drop
  the driver's), so a sysroot's linker scripts resolve inside it (`cannot find
  /lib64/libm.so.6`). The ecosystem's default build is unchanged.
- A stated sysroot no longer produces an artifact that loads the host's loader
  and the SubOS farm's C library, and closure validation no longer compares a
  stated base with the ecosystem's glibc.
- mcpp no longer writes into a sysroot it does not own (a toolchain named by
  path reports its vendor's).
- A toolchain phase that states `spec` with `prefix`, `launcher`, `family` or
  `tool.<role>` is refused by name; those keys were dropped without a word.
- A command printed for pasting quotes a path that holds a space
  (`mcpp self init --force --home '/tmp/mc probe/home'`, mcpp#832).
- A fresh home whose path holds a space builds the default project (with
  openxlings/xim-pkgindex#1032, #1035 and #1044). The programs a build graph
  runs (`cxx`, `cc`, `ar`, `mcpp`, …) and the toolchain paths on its command
  lines (`-B`, `-isysroot`, `-ffile-prefix-map`, …) are quoted for the host;
  they were escaped for ninja alone and split at the space. Under a path outside ASCII, gcc's
  module mapper cannot precompile `std`; mcpp now names that cause and the two
  ways out after the error.

## [2026.10.22.1] - 2026-10-22

### Fixed

- In a Luban system, the compiler's sysroot `/` is the system's own declared
  root (`ID=luban` in `/etc/os-release` and `/usr/lib/xlings-abi`): `mcpp self
  doctor` no longer reports it as belonging to neither the mcpp home nor the
  project.
- In a Luban system, `[xlings] upstream = ["/xlings"]` reads the store the
  system's root record names (`/etc/xlings/usr`) when `/xlings` is not there --
  a system made on a host keeps its home at the path of the home that made it.
  Its gcc and glibc are reused rather than reported unreachable.

## [2026.10.21.1] - 2026-10-21

### Fixed

- Dependency-owned executable artifacts and shared libraries embed their own
  Windows resources. Resource ownership follows package identity, including
  targets with the same name in different packages; consumer resources no
  longer enter dependency images.
- Repeated planning preserves the contents and modification time of unchanged
  lockfiles, including read-only files and either LF or CRLF line endings.
  Lockfile read and write failures are reported to the caller.
- Build-database watch lists and input fingerprints exclude synthesized host
  manifests and lockfiles while retaining editable build-dependency inputs.

### Documentation

- Clarify that the default module scanner reads source files without expanding
  includes. Visible imports retain their transitive module mappings; no new
  implicit-import compatibility mode is introduced.

## [2026.10.19.1] - 2026-10-19

### Added

- `mcpp self init --home <path>` initializes a home and remembers it through a
  single-hop locator under the original home. `--force --home` changes that
  default without moving or deleting either home's data. The environment and
  portable installation retain their original home-selection precedence.
- The first interactive Windows initialization offers a writable local D drive
  and the user directory as two choices. Enter selects the displayed default;
  `--home` supplies another location without a prompt.
- `mcpp self doctor` reports resource reachability, HTTP failures and proxy use
  through the configured provider. Discovery and probes share a five-second
  deadline; offline diagnosis starts no network requests.

### Fixed

- Local environment/configuration queries, toolchain listing and diagnosis no
  longer bootstrap the private registry. Mirror recovery writes local settings
  without waiting for downloads. Planning an installed toolchain does not
  require the provider's executable or initialize its home. Status queries are
  skipped when a custom provider lacks the read-only guarantee.
- First-run installations report their actual download source and candidate
  attempt. Connect, byte-idle and pre-download budgets bound network waits;
  heartbeat output cannot keep a stalled transfer alive. Parent cancellation
  stops the provider's process tree, and network failures are not repeated
  through a second install frontend.

### Changed

- Bundle xlings 2026.10.19.1 with read-only network diagnostics and configurable
  download socket budgets. Verified SHA256 cache hits make no background HEAD
  request; the provider retains ownership of mirror selection and failover.
- Homebrew and Nix notifications consume the immutable sealed release manifest
  after all platform assets have been validated.

## [2026.10.17.1] - 2026-10-17

### Fixed

- An upgrade no longer replaces installed payloads inside a build. A payload
  the index has since repackaged under the same version (a raised packaging
  `revision`) is used while the provider calls it usable; 2026.10.16.x
  replaced llvm, gcc (101.7 MB) and glibc (36.7 MB) on a user's next
  `mcpp run`. Only a payload below the version's `floor`, incomplete or
  missing is installed by a build, and the build says why (`Updating
  llvm@23.1.3  packaging revision 0 → 1 (revision 0 is below the index's
  floor 1)`). `mcpp toolchain install <toolchain>` takes the new packaging.
- A home with a record that points at nothing no longer fails every build.
  `c++` active at a gcc version whose registration was gone made every
  replacement of llvm refuse with `sysroot update refused before metadata
  changed: c++@16.1.0: installed asset registration missing`. The bundled
  xlings drops such records in every install and mcpp reports it (`Repaired
  c++@16.1.0 in mcpp's package home had no registration; deactivated`).
- A failed install is described by its cause. A refusal the provider decided
  is said once and is neither retried through the command line nor followed by
  an index refresh; only a package the provider could not find refreshes the
  index, and the line says so (`could not be installed; the index may predate
  it`) instead of `not found locally (one-time)`. A replacement that fails
  keeps the installed payload, and `mcpp toolchain install` names the
  revision still in use.
- `mcpp self doctor` changes nothing. It reports the toolchain a build in the
  current directory resolves (the configured default outside a package) with
  its payload's packaging revision, says when that build would install first
  instead of installing, and reports records in mcpp's package home that point
  at nothing. It used to start the build's installs and report the compiler
  on PATH as the toolchain.

### Added

- `mcpp index update` lists installed payloads the refreshed index packages
  anew; `mcpp toolchain list` marks them (`packaging revision 1 available`),
  in `--format json` as `installedRevision` / `availableRevision`.
- CI: an upgrade lane (`ci-upgrade.yml`) builds a home with the previous
  release, read from GitHub at run time, and runs this commit's mcpp in it on
  Linux x86_64 and aarch64, macOS and Windows, with an old-index and a
  dangling-record variant on Linux.

### Changed

- Bundle xlings 2026.10.17.1 (openxlings/xlings#678): `payload_status`
  reports integrity, `usable` and `current` apart (protocol 1.11).
- A toolchain payload's packaging revision, when above 0, is part of the
  toolchain's identity in the build fingerprint and the caches. A toolchain
  with a revision rebuilds its caches once after the upgrade.

## [2026.10.16.3] - 2026-10-17

### Fixed

- Keep the toolchain the configuration names for this machine's own target.
  `[toolchain] default` with a `default_target` that is the host's triple (a
  Luban system's `/etc/mcpp/config.toml`: its gcc on `aarch64-linux-gnu`) was
  replaced by the target row's convention, and on aarch64 a first build
  downloaded llvm instead of using the system's gcc. A cross target and a
  capability pin are unchanged.
- `gcc` for a target that names glibc (`aarch64-linux-gnu`) is the glibc
  payload, which `xim:gcc` publishes for aarch64 since 16.1.0; it was
  answered with `musl-gcc`. With no target, aarch64 still takes `musl-gcc`.

## [2026.10.16.2] - 2026-10-17

### Changed

- Bundle xlings 2026.10.16.2 (openxlings/xlings#677). Inside a Luban system,
  `mcpp build` uses the system's gcc: the registry builds its catalog there
  (a Landlock write fence stands in for bwrap, which cannot start inside a
  system), and a home that names upstreams borrows through them alone, so the
  borrowed toolchain has an entry in the registry's store. Before, the build
  stopped at `Bootstrap patchelf/ninja ... did not complete`.

## [2026.10.16.1] - 2026-10-16

### Added

- Keep the data and payloads of each index mcpp serves in mcpp's home:
  `<MCPP_HOME>/indices/<name>` and `<MCPP_HOME>/xpkgs` (a project's in
  `<project>/.mcpp`). The provider's own indexes stay under `registry/`. A home
  from an earlier mcpp has its index data moved once; payloads already
  installed stay where they are and are still found (docs/25 §1).
- Reuse another home's packages: `[xlings] upstream = ["~/.xlings"]` in the
  user's `config.toml`, else in the system configuration
  (`/etc/mcpp/config.toml`). A payload of the same identity is linked, never
  copied or written; an upstream must belong to the user or to the system and
  be unwritable by the user unless it is the user's own (docs/25 §3).
- `mcpp self store dedupe [--apply]`: list the payloads an upstream has the
  same of, and replace each by a link.
- `--system` maintains the machine's system home (`/var/lib/mcpp`, `[system]
  home` of the system configuration) with `self init|doctor|store`,
  `toolchain install|remove|default` and `index update`; any other command is
  refused, and so is a caller without write access (docs/25 §4).
- `windows_long_paths` (target and `[test]` keys): `longPathAware` in a PE
  executable's application manifest; the default of a host tool. `mcpp.exe`
  declares it. With Windows long paths off and a long `MCPP_HOME`, the path
  budget is reported as a degradation.
- `mcpp self doctor` states the home: whether it is the system home, its
  upstreams, what its filesystem does, and Windows' long-path setting.
- Ask every xlings source what it is (`xlings interface --version`); one that
  cannot serve this mcpp gives way to the bundled xlings, with a note.

### Changed

- Payloads are written by the provider alone. mcpp no longer patches a
  toolchain's ELF headers, rewrites its `specs` or clang `.cfg`, writes
  `.mcpp_ok` or `.mcpp-fixup.json` into it, or copies payloads from
  `~/.xlings`. A toolchain runs on the runtime the provider bound it to through
  the registry home's runtime pin, which mcpp sets to the runtime it selected.
- Refresh an owned index into a staging directory, check its `min_mcpp` there,
  and exchange it with the copy in use only when this mcpp can read it. The
  backup-and-rollback of earlier versions is removed.
- Every use of xlings goes through one port (`mcpp.provider`); only the
  adapter under `src/provider/xlings/` names xlings' commands, protocol and
  store layout, which `.github/tools/check_provider_boundary.py` checks.
- Publish scaffolds and index swaps by what the filesystem holding them does
  (NFSv3, SMB, FAT and FUSE included), measured once per filesystem (#809).
- Bundle xlings 2026.10.16.1, the first that places an index's data and store
  where its client names them, links from upstreams, and answers the
  handshake (openxlings/xlings#676).

### Fixed

- Resolve the openkal index and runtime revisions once per run (#804).
- Accept space-separated `toolchain remove` specs (#808).

## [2026.10.11.1] - 2026-10-11

### Added

- Compile build programs by their own graph (#797). The build programs of one
  build that share a host toolchain and a C++ standard are the members of one
  workspace under `target/.build-mcpp/host/<group>/`, planned and built like
  any workspace: a library is compiled as its package, with its include
  directories, defines, features, dependencies and implementation units, and
  `build.mcpp` by the same plan. `mcpp build` in that directory reproduces the
  compile.
- Give a `[build-dependencies]` entry the package's library unless it names
  `tools` or `artifacts` only; `host-module = false` declines it. Any library
  is importable from `build.mcpp`.
- Plan a package once per configuration that reaches it: a package in
  `[dependencies]` and `[build-dependencies]` has a target instance and a
  build-program instance, each with the features its own edges request, and a
  build-only package's usage requirements and link flags stay out of the
  target.
- Write the engine interface (`mcpp`, `mcpp.core`) as a package under
  `$MCPP_HOME/engine/<version>/modules/`, compiled into the global dependency
  cache once per version and host toolchain. `mcpp self env` states the
  directory as `engineModules`.
- Read a unit that imports `mcpp.core` as a build-plugin unit (SPEC-007 §10). A
  plugin's `[dependencies]` are compiled with it for the build program, so a
  plugin may build on plugins and libraries, and one it marks `reexport = true`
  is importable by its consumers' build programs; `mcpp build` and `mcpp test` in a
  plugin plan it in the build-program configuration. A plugin reached through
  a target's `[dependencies]`, a program target that imports `mcpp`, `--target`
  for another machine on a plugin, and `mcpp pack` of a plugin are refused,
  naming the cause.
- Define a library's interface once (SPEC-008 v0.2): the interface root (`[lib]
  path`, the new `lib` key of a Form B descriptor, or `src/<name>.cppm`), the
  public modules it re-exports together with the interface units of active
  features, and the exported modules. `[modules] exports` is checked against
  the public modules, and a feature's `rule_module` must be declared by one of
  its units.
- Describe the build programs in `mcpp emit build-database`: the sets
  `<package>:build`, `<package>:host`, `mcpp:core` and `mcpp:std:host`, in the
  configuration `build-program`. `compile_commands.json` is unchanged.
- Add `mcpp why build-programs` and `mcpp why compat` (JSON kinds
  `mcpp.why.build-programs` and `mcpp.why.compat`). `resolution.json` and
  `mcpp why deps` state each package's instances.
- Keep every deprecated reading in one registry with its id, the release that
  deprecated it and the CalVer month from which it is removed. The warning
  states both releases, `mcpp why compat` lists the uses, `--strict` refuses
  them, and docs/51 lists the rows.

### Changed

- Compile a build program again when its identity changes: the engine version,
  the host toolchain, the standard, the program text and every package of its
  graph, including the source tree of a `path` package or workspace member. An
  edited header that a library includes compiles and runs the program again.
- Remove the `workspace-position` reading from mcpp 2027.1 instead of 1.0.0,
  which CalVer does not reach.
- Give `[xlings.overrides]` and `[workspace.xlings.overrides]` to the root of a
  build only; a member reached as a dependency does not receive them. A member
  reached as a dependency is told about a position reading only when the
  build's root lies outside its workspace.
- Pass `features` and `default-features` of a `[workspace.dependencies]` entry
  to the members that inherit it, and report a request key written there
  (`host-module`, `tools`, `artifacts`, `reexport`, `visibility`, `linkage`).

### Fixed

- Import from `build.mcpp` a module library whose interface includes the
  package's own headers (#797).
- Keep the target's library of a package listed in both `[dependencies]` and
  `[build-dependencies]` (#797).
- Keep a feature requested only by a build edge out of the target.
- Build a build plugin as the root of its own build; the engine interface was
  absent.
- Give the members of a workspace root without `[package]` its
  `[workspace.xlings.overrides]`.
- Report a `build.mcpp` beside a workspace root without `[package]`, and the
  schema warnings of a workspace root when its members are built.
- Spell every `${mcpp.*}` path token with forward slashes on every platform, so
  the `${mcpp.out_dir}/gen/x.cppm` a build program writes is one separator on
  Windows too instead of a native prefix beside the author's `/` (#393).

### Deprecated

- `host-module-in-dependencies`: a `[dependencies]` entry that asks for
  `host-module = true` or for a feature declaring `rule_module` is read as a
  build dependency and warned about. Removed from mcpp 2027.1.
- `plugin-imports-from-build-dependencies`: a plugin library that imports a
  package from its own `[build-dependencies]` reads that entry as a dependency
  too. Removed from mcpp 2027.1.

### Removed

- The single-unit host module compile and its store
  `target/.build-mcpp/host-modules/`. Build programs are compiled by their
  graph.

## [2026.10.10.2] - 2026-10-10

### Fixed

- Bundle xlings 2026.10.10.2 in the linux-x86_64 archive. The 2026.10.10.1
  archive carried xlings 2026.10.8.1, which a restored release cache provided:
  its install failures had no class and its extractions no progress. The
  release installs the pinned xlings by version and refuses a different one;
  the other archives were correct.

## [2026.10.10.1] - 2026-10-10

### Changed

- Give a table under `workspace.` to every member and keep every other table
  of a manifest for its own package (#785, #786). `[workspace.toolchain]`,
  `[workspace.indices]`, `[workspace.profile.<name>]`,
  `[workspace.target.<selector>]` with its `.build`, `.abi`, `.runtime` and
  `.xlings.workspace` subtables, and `[workspace.xlings]` mirror the tables of
  the same name and are read by the same reader. The merge rule belongs to the
  key: a scalar the member declared is the member's, a list puts the
  workspace's entries first, `profile.<name>` and `target.<triple>` merge key
  by key, and conditional rows are inherited ahead of the member's. A key that
  describes one package is refused under `workspace.`, and so is an unknown
  table under `[workspace]`.
- Keep reading a workspace root's own `[toolchain]`, `[indices]`,
  `[profile.<name>]`, `[target.<triple>]` scalars and `[xlings]` entries by
  position, with the merge they had, and report each use as
  `manifest/workspace-position` with the `[workspace.X]` spelling. This
  reading is removed in mcpp 1.0.0. On a root without `[package]`, a table
  written both ways is refused, and package tables (`[build]`, `[targets]`,
  `[dependencies]`, a selector's `.build`, ...) are reported as acting on no
  package; `--strict` refuses them. A root that uses `[workspace.X]` without
  `[workspace.package] mcpp = ">=2026.10.10.1"` gets a note, because an older
  engine ignores these tables.
- Group workspace members by their configuration as it evaluates for the
  target being built, and carry a member's conditional `dialect_cxxflags` and
  `.abi` rows to the root it is planned under. A row for another target no
  longer splits two members into two graphs.
- Write the workspace layer into a published member's own tables
  (`[workspace.toolchain]` as `[toolchain]`, `[workspace.target.<sel>.build]`
  as `[target.<sel>.build]`), rewriting relative paths against the package and
  refusing one that leaves it.
- Give each configuration and package its own build-program output directory,
  `target/.build-mcpp/out/<configuration>/<package>` below the build's root,
  and record it as `outDir` in `resolution.json`. `mcpp::out_dir()` and
  `MCPP_OUT_DIR` change; `${mcpp.out_dir}` does not.
- Write nothing at an action's outputs before the action runs. A generated
  translation unit enters the plan from its action's declaration; a generated
  module interface without `.provides(...)` is reported as degraded.
- Keep the managed toolchain's library path out of ninja's environment on
  Linux, so no shell ninja starts loads the toolchain's libc++. The managed
  tools find their libraries through their own RPATH; a compiler without one
  gets the path on the tools alone.
- Pin xlings 2026.10.10.2 and bootstrap from mcpp 2026.10.8.1.

### Added

- Warn when `--toolchain` replaces a toolchain the manifest declares, naming
  both, the key and the file. The warning does not fail `--strict`.
- Report `android` in `mcpp self env --format json`. An Android host takes the
  default toolchain of GNU/Linux on its architecture; Android 10 or later is
  required.
- Show an xlings extraction that runs longer than 10 s and a long install hook
  as `Installing` lines while a toolchain is installed, and give the install
  hint by the failure's class (network, disk full, permission, damaged
  archive).
- Run Termux fresh-install jobs on the released archive: termux-docker on an
  arm64 runner and the Termux app sandbox on an Android 14 emulator.

### Fixed

- Take a module unit's role from its module declaration and its language from
  its extension (#790). An implementation partition in a `.cpp` writes its BMI
  and is not rebuilt by every build; an interface unit in a `.cpp` is found by
  its importers under Clang. cl.exe compiles an implementation partition with
  `/internalPartition`.
- Regenerate an action's output that was removed while the build's log
  recorded the action (#778), and keep a profile's generated output from
  serving another profile.
- Find the Windows SDK where its installer recorded it (`KitsRoot10`) and under
  `%ProgramFiles(x86)%`/`%ProgramFiles%`, and `vswhere.exe` under
  `%ProgramFiles(x86)%`. Say which half of the MSVC ABI is missing, and where it
  was looked for, both on a first run that falls back to MinGW-w64 and when a
  specified MSVC-ABI toolchain is refused; a specified toolchain is never
  replaced.
- Resolve the shell an argv-launched command string runs in (`/bin/sh`, else
  `/system/bin/sh`, else `$PREFIX/bin/sh`).
- Report the first error of an xlings install, which is its cause, and the
  failure of a dependency's own address ahead of the `compat` spellings tried
  after it.
- List in `mcpp index list` the indices resolution searches on a workspace
  root and its members: `[workspace.indices]` and the root's own `[indices]`.
- Run a build program of a workspace member once for a build and
  `mcpp emit build-database`: its output directory is beside its cache.

## [2026.10.8.1] - 2026-10-09

### Changed

- Move the LLVM target line and macOS/Windows-with-MSVC defaults to 23.1.3.
  New Linux aarch64 installations select LLVM 23.1.3 and the native GNU target;
  Linux x86_64 retains GCC 16.1.0. Existing user defaults and explicit musl
  targets remain available. The ARM64 rollout depends on the coordinated
  xlings client and architecture-specific runtime resources.
- Use the native GNU manifest row when building mcpp and installing the
  toolchain for ARM64 consumer jobs. Centralize E2E toolchain version discovery
  and respect a custom MCPP_HOME.
- Search no system header directory of the host on a managed C library. clang
  carries `-nostdlibinc` on the native Linux rows, including through the driver
  configuration file regenerated after installation; GCC without a usable
  subos takes `-isysroot <C library payload>` in place of the sysroot recorded
  when it was built. A project that needs a host header writes the directory,
  for example `cxxflags = ["-idirafter", "/usr/include"]`; `allow_host_libs`
  concerns the link only. The std module and object caches of Linux clang
  builds are rebuilt once.
- Mark `aarch64-linux-gnu` `preview` until the released engine is consumed on
  a clean ARM64 host.

### Fixed

- Install explicitly requested toolchains for graph-supplied targets even when
  the host payload matrix cannot serve the target. Preserve the refusal for
  engine-selected foreign payloads.
- Keep AArch64 host `std` modules and build programs on the same compiler-rt
  code-generation settings. Suppress the driver's automatic unwinder library
  (`--unwindlib=none`, on every architecture) when a self-contained ELF already
  links its static unwinder explicitly.
- Stop E2E package discovery from exporting GCC's reserved `GCC_ROOT` variable,
  which redirected managed Windows GCC helper lookup to the registry wrapper.
- Verify the native ARM64 openkal stack and indexed JSON serialization and
  parsing, hosted TLS, thread destruction and concurrent exception unwinding
  in the four-host cross-target matrix.
- Cover both xcode-27 E2E shards and exercise explicit toolchain installation
  with a cold registry. Restore historical measurements to their original
  environment and adapt the namespace fixture to libc++ 23.
- Give the note for a graph-supplied C library only when the C library is the
  graph's, on the full build and on the fast path; a native build on a managed
  C library carries `-nostdlibinc` as well.

### Known limitations

- clang 23 does not support C++20 coroutines on `i686-pc-windows-msvc`: it no
  longer predefines `__cpp_impl_coroutine` there, so the MSVC STL's
  `<coroutine>` is empty. The C++23 std module (through `<generator>`) and code
  that uses coroutines fail on that target, and mcpp appends a note naming the
  cause: C++20, where `import std` and `import std.compat` build, or optionally
  `llvm@22.1.8` for that target. mcpp does not define the macro (#786).

## [2026.10.5.3] - 2026-10-06

This release carries the fix of mcpp#775 (#776), in which an x86 Windows build
linked against the host's runtime and received an x64 resource object, and the
follow-ups of its review: MSVC's `x86` spelling, one answer to the question
"is this 32-bit x86", how LLVM's windres is recognised, and when the build
program's manifest resource is compiled again. No default toolchain changes.
The design record is
`.agents/docs/2026-10-06-windows-x86-arch-vocabulary-and-rc-follow-ups-design.md`.

### Fixed

- **An x86 Windows build links against x86 libraries and receives an x86
  resource object (#775, #776).** The clang driver link on a Windows host
  carried no `--target`, so the driver searched the x64 MSVC libraries; windres
  received no target and produced an x64 COFF object. Both links of C and C++
  carry the target now; LLVM's windres receives the target triple and GNU
  windres the BFD format (`pe-i386`, `pe-x86-64`). E2E 889.
- **`x86` names the i686 target.** `[target.x86-windows-msvc]` and
  `--target x86-windows-msvc` reached clang as `x86-pc-windows-msvc`, which no
  LLVM tool accepts. `x86` is written `i686` when a triple is read, as `amd64`
  and `arm64` are written `x86_64` and `aarch64`; a section and a `--target`
  match whichever spelling either uses (SPEC-004 §4.6). E2E 889.
- **`i386`, `i486` and `i586` on the MSVC ABI select the x86 toolset.** The
  MSVC directory of the target's compiler and redistributable runtime was
  `x64` for them, and export discovery read the LLVM bitcode of their DLLs
  without removing the leading underscore that 32-bit x86 adds to a C name. Every such question is answered by the triple
  module now (`Triple::is_x86_32`, `Triple::msvc_arch`).

### Changed

- **LLVM's windres is recognised where it is found**, by its name or by the
  file its symlink resolves to, so llvm-mingw's `<triple>-windres` receives a
  target triple rather than a BFD format name.
- **Every reader of a `[target.<triple>]` row finds it by any spelling.**
  `toolchain` and `sysroot` were found whichever spelling the section used;
  `runner`, the named runners and `min_api_level` were found only under the
  canonical one.
- **The build program's UTF-8 manifest resource is compiled again when its
  command changes**, as every edge of the build graph is; before, only the
  manifest and the script were compared.

## [2026.10.5.2] - 2026-10-05

This release closes mcpp#771 and mcpp#770 and the follow-ups of mcpp#768: the
link line of a shared library that is not the root's, native MSVC LTO and its
meeting with export discovery, and `std.compat` on every Default row. It also
fixes the Windows quoting of an argument that ends in a backslash, and makes a
workspace's `[profile.*]` and its own package behave as members do. No default
toolchain changes. The design record is
`.agents/docs/2026-10-05-std-module-pair-msvc-lto-and-export-discovery-design.md`.

### Fixed

- **A shared library links with its own package's flags (#771).** A shared
  library that is not the root's linked with the root's link line. In a
  workspace a member's `build.mcpp` libraries did not reach the member's own
  DLL (`LNK2019` on the symbol), and in every plan the root's private
  `ldflags`, and an unrelated member's, reached a dependency's image. Such a
  library now links with the graph's flags (the profile's `ldflags`, the words
  `[target.<selector>.abi]` renders) and those of the packages its owner
  reaches. E2E 884 reads the result from the produced images.
- **Arguments ending in a backslash on Windows.** The quoting of a Windows
  command line escaped `"` but not the backslashes before it, so an argument
  ending in `\` closed no quote and shifted every argument after it. In a
  Visual Studio developer environment, whose `WindowsSdkDir` ends in `\`, the
  LLVM row's `import std` failed in the std module precompile. The quoting
  follows the argv rules of the Windows runtime, and `WindowsSdkDir` is read
  without its trailing separator, so one SDK has one cache key inside and
  outside a developer environment. E2E 888.
- **`import std.compat` on the GCC row.** libstdc++'s `bits/std.compat.cc` was
  not built, and the first unit importing `std.compat` failed. It is built
  beside `std` now, as SPEC-009 §6.2 requires of a Default row. E2E 886.
- **`/bigobj` objects take part in export discovery.** The reader of a DLL's
  objects reads the `/bigobj` layout. A `/GL` object, which has no symbol table,
  and an import object are reported as what they are; both were reported as
  `/bigobj` before.
- **A workspace's `[profile.*]` reaches its members.** A virtual root's profiles
  reached no member and were ignored without a diagnostic. Profiles are now
  root-position keys, inherited by name, and a member's own table of a name
  replaces the workspace's. In a workspace with its own `[package]`, the root
  file's profile is the same for every selection, so `--workspace` plans one
  graph and compiles a shared library once. E2E 885.
- **The unit tests of mcpp run in mcpp.exe's code page.**
  `Glob.EscapedSpellingIsUtf8WhateverTheName` constructed a Windows path from
  bytes that only a single-byte code page converts, and failed on a machine in
  the Chinese region; it passed on CI, whose code page is 1252. The test is
  corrected, and mcpp's tests run in UTF-8 as mcpp.exe does.

### Changed

- **`lto = true` on cl.exe.** It compiled nothing differently while the build
  summary said `+ lto`. It now compiles with `/GL` and links and archives with
  `/LTCG`. A DLL whose exports are discovered cannot hold `/GL` objects: when
  `windows_auto_export` is omitted, the packages linked into it compile with
  `/GL-` and the build reports this once (`+ lto (partial)`); a stated `true`,
  and `/GL` written into those packages' flags, are refused with
  `lto-export-discovery`.
- **The root package's `[build] ldflags` no longer reach a dependency's shared
  library.** A dependency that needs a search path or a library states it in
  its own `ldflags` or `build.mcpp`. When the root names one and the plan holds
  a dependency's shared library, the build notes it under `link/root-flags`.
- **A workspace's own package receives `[workspace.package]` and
  `[workspace.build]`** once, as every member does.
- **`std.compat` is built only when a unit imports it**, and an import of it
  from a standard library that does not provide it is refused before any
  compile, naming the library.
- **`mcpp pack` ships static libraries without LTO intermediate code**, which
  only the compiler release that wrote it can read.

### Added

- **`[test] windows_code_page`** states the code page of every discovered test
  program on Windows, with the values of the target key of the same name.

## [2026.10.5.1] - 2026-10-05

This release gives the program that `mcpp run` starts the terminal, and closes
the follow-ups of 2026.10.3.1's three fixes (#761, #763, #765) recorded in
mcpp#766: the shared dependencies of statics placed in a program's own image,
`exports` on the MSVC ABI, and the walk and boundary of build-program glob
inputs. The key added by #763 is renamed before its first release
(`windows_auto_export`). No default toolchain changes.

### Fixed

- **`mcpp run` hands the terminal to the program.** The program started by
  `mcpp run`, `mcpp run -q --release` or a named runner ran in a process group
  of its own, which on a terminal is a background group: its first read of the
  terminal stopped it with `SIGTTIN`, and Ctrl-C reached mcpp, which killed the
  program instead of letting its handler run. On Linux and macOS mcpp now
  replaces itself with the program once the build is done (`execve`). The
  program reads the terminal, receives Ctrl-C, Ctrl-\ and Ctrl-Z, and runs with
  the process id the shell started, so a `timeout` or a closed terminal reaches
  it directly and nothing of mcpp remains. On Windows the program runs in mcpp's
  console and process group, and mcpp ignores Ctrl-C while it waits. A program
  that ends by a signal is seen by the caller as ending by that signal, as in a
  direct run; before, mcpp exited with `128+n`. Notices concerning the whole
  command (`tip:` lines) are printed before the `Running` line. E2E 883 drives
  `mcpp run` through a pseudo-terminal.
- **A program links the shared dependencies of the statics placed in its own
  image.** A workspace member's executable, or an artifact, links the objects of
  a static package that is placed in its own package's shared image, and now
  also links that package's shared dependencies; before, the link failed with an
  undefined reference. A program does not link the objects of a static placed in
  another package's image, which that image's library supplies.
- **`exports` takes effect on the MSVC ABI.** The `.def` of a DLL holds the
  discovered symbols that match a pattern; before, the patterns were ignored on
  PE. Source declarations (`__declspec(dllexport)`, `/EXPORT:`, the same in
  LLVM bitcode) still decide the export set when present, and `exports` beside
  them is reported as a warning. A DLL that exports nothing and is linked by a
  program of the same build fails at its `.def` step with a message naming it,
  rather than at the consumer as a missing import library.
- **Build-program glob inputs use the walk of `sources` globs.** Directory
  symlinks are followed with the cycle guard, and the same directories are
  excluded. A pattern whose literal prefix passes through an excluded directory
  is reported as a warning, since it can never re-run the program.

### Changed

- **`[targets.<n>] auto_export` is renamed `windows_auto_export`.** The key
  added by #763 affects only MSVC-ABI DLLs, and SPEC-004 §5.3 now states that a
  key with an effect on one platform carries that platform's prefix. The key was
  not in a release, so no alias is kept. `windows_auto_export = false` together
  with `exports` is refused when an MSVC-ABI target is planned.
- **Glob inputs that leave the package.** An absolute `rerun_if_changed_glob`
  pattern is matched against absolute paths. A pattern that leaves the package,
  by `..` or as an absolute path, is an error in a registry or git dependency,
  whose tree is the package store's; it is honoured for the project, a path
  dependency and a workspace member.
- **The `.def` step runs its LLVM tools concurrently**, one compiler and one
  `llvm-nm` invocation per bitcode object, up to eight at a time.

### Specifications

- SPEC-004 v1.11: §5.3, platform-scoped keys carry the platform's prefix. The
  field admission criteria are referred to docs/90.
- SPEC-009 v0.2: §10.5 gate G7, E2E 881 passes with a candidate LLVM release on
  the MSVC-ABI rows.

### Repository CI

- `tests/e2e/run_all.sh` bounds each test on hosts without GNU `timeout`
  (the macOS runners) with `tests/e2e/_timeout.py`, which ends the test's whole
  process tree. One hung test no longer consumes the shard's step budget.

## [2026.10.3.1] - 2026-10-03

This release is identical to 2026.10.2.1 in code; the bump exists to publish a
fresh GitHub Release and a fresh index entry, because the 2026.10.2.1 release
ran while the canary runners on ubuntu-24.04 were unavailable and the publish
itself could not complete. It carries no behavioural change and is **wire-
and-cache-compatible** with 2026.10.2.1: a record written by 2026.10.2.1 is
still admitted by 2026.10.3.1, and a record written by 2026.10.3.1 is admitted
by 2026.10.2.1 (the engine field exists in both; its value `2026.10.x` matches
its own self).

### CI

- **Bootstrap fast path.** `bootstrap-mcpp` skips the xlings tarball fetch,
  extract and `self install` when the restored cache already holds the pinned
  xlings version. The check is the one case the guard would otherwise miss:
  a stale xlings cache from before the pin was bumped, or a binary that no
  longer runs because its dynamic loader is gone. On Linux it shaved the
  `Run ./.github/actions/bootstrap-mcpp` step from ~5 s to ~2 s on the
  bootstrap-mcpp invocation per job, summed over ~30 jobs per run; on Windows
  from ~68 s to ~30–60 s. The fast path addresses xlings by `$XL_BIN_PATH`
  rather than by the bare name, because Git Bash re-derives `PATH` from the
  Windows environment on every child shell and drops the mixed-separator
  entry the `export PATH` writes; `xlings self install` would write it back
  via `[Environment]::SetEnvironmentVariable`, but the fast path skips that
  step.
- **Windows e2e MinGW prewarm guard.** Each `ci-windows-e2e` shard now
  probes the two locations `run_all.sh` looks at for `g++.exe` before
  invoking `mcpp toolchain install mingw 16.1.0`, so a sandbox restored
  from the build job's prewarm does not pay the install call again.
  Measured 68 s → 45 s on shard 1/3; the other two shards were already
  cheaper. The install is still run when the probe finds no payload, so
  a missing-prewarm shard is unchanged.

### Operator-facing note (transient)

- `release.yml` carries a `skip_canaries` `workflow_dispatch` input,
  documented in the workflow, kept on the main branch during the
  ubuntu-24.04 runner outage of 2026-10-02. The canaries design (WS10) is
  intact: the input is `if: ${{ !inputs.skip_canaries }}` on the
  `canaries` job, and the gate is otherwise unchanged. This release's
  GitHub Release was created via the input. The input is removed by the
  commit that follows the next successful canary run.

## [2026.10.2.1] - 2026-10-02

This release repairs two fast-path defects (mcpp#756, mcpp#757), publishes the
specification by which toolchains are supported and maintained (SPEC-009), and
restructures the repository's CI so that a commit builds mcpp once per host
(`.agents/docs/2026-10-02-pr-ci-acceleration-and-the-toolchain-specification-design.md`).
No default toolchain changes.

### Fixed

- **An upgraded mcpp no longer replays a graph that names the previous one**
  (mcpp#757). The record of a build names the engine that wrote it, its version
  and the path of its executable, and the fast paths of `mcpp build`, of a
  workspace build and of `mcpp run` decline a record that another engine wrote.
  The graph's own `$mcpp` binding is asked as well, since `--configure-only`
  from another install rewrites the graph without the record. Before, the fast
  path compared the recorded fingerprint with the recorded directory, and after
  an upgrade that removed the old install every action that starts mcpp failed
  with `CreateProcess failed` or `not found`. A record written by an earlier
  release declines once.
- **One predicate admits a recorded build for all three fast paths**, so a
  property of the record is checked in one place rather than three.
- **A path dependency's sources are classified by its own package** (mcpp#756).
  A provider that declares `.ixx` in `[build] module_extensions` has its edits
  seen by the fast path whatever the consumer declares; before, the sweep used
  the consumer's table, and the edit of a `.ixx` host module was replayed as
  "no work to do".

### Added

- **SPEC-009, the support and maintenance of toolchains**
  (`docs/specs/toolchain-maintenance.md`). It states the support tiers, the one
  table every default is read from, how a toolchain line moves as a whole, the
  provenance of a payload and when a patched payload may be published, what it
  means that mcpp supports a line, the compiler-defect register, the handling
  of a new host platform release, the mirror rule, and the order in which a
  default moves. A default moves only after the candidate passes a measured
  gate: the module experience is not worse. SPEC-006 §7 now refers to it. Most
  rules are not implemented yet, and each says so.

### Changed (repository CI)

- **One build of mcpp per host.** `ci.yml` runs a commit's CI in stages.
  `changes` classifies the changed paths, and a change of documentation that
  nothing reads runs the documentation checks only. `docs` runs the checks that
  need no binary. `build.yml` builds mcpp once per host, and the per-area
  workflows, now reusable, take that binary through
  `.github/actions/use-built-mcpp`. Measured before this change, 30 to 37 jobs
  of a commit built mcpp from source, which was 44 to 49 percent of its runner
  minutes.
- **One writer per cache.** Every job restores. One job per key saves, on a
  push to `main` only, and `target/` is no longer cached, because a restored
  `target/` made no build incremental.
- **E2E shards by measured duration**, four on Linux, three on Windows and two
  on macOS, from `tests/e2e/timings/`. `run_all.sh` takes `E2E_TIMINGS`,
  `E2E_REPORT` and `E2E_LIST`.
- **Every e2e test runs somewhere.** The `e2e-coverage` job fails when a test
  ran on no host, is named by no workflow, and is not excused in
  `tests/e2e/coverage-exceptions.tsv`. Before it, 24 tests ran on no runner.
  `run_all.sh` grants `llvm` on Linux, and it probes `musl` and `mingw-cross`
  by family rather than by one release.
- The legs that are known red (#669) run on `main`, on dispatch, and on a pull
  request labelled `macos-27` (the label is read on the next push).

## [2026.10.1.3] - 2026-10-01

This release gives every tool a build uses a source that can be declared,
decided by a build program, and read back (mcpp#755;
`.agents/docs/2026-10-01-tool-and-toolchain-sources-design.md`). A project that
writes none of the new keys builds exactly as before, and its output is
unchanged.

### Added

- **`[xlings.overrides]` states where a declared payload comes from**, in the
  root manifest (also under `[target.'cfg(..)']`), as
  `MCPP_XLINGS_OVERRIDE_<NS>_<NAME>`, or in `~/.mcpp/config.toml`. An
  overridden payload is not provisioned and does not reach the offline gate;
  `mcpp::xpkg_dir` answers the root it implies, and the new
  `mcpp::xpkg_program` and `mcpp::xpkg_source` answer the program it named and
  `override`. A stated `version` is checked against every requirement a package
  of the graph made. A dependency that writes the table is refused: which
  payloads a package needs is its own statement, where they come from is the
  project's.
- **`provision = "on-request"` installs a payload when a build program asks for
  it**, with `mcpp::xpkg_request`. Every request of one invocation is installed
  together and only the programs that asked run again, so a build whose program
  names its own tool downloads nothing. `mcpp emit build-database` installs
  nothing and records `MCPP_BUILD_DATABASE_PAYLOAD_DEFERRED`.
- **A toolchain named by path**: `[toolchain] <key> = { path = "<dir>", prefix,
  sysroot, family, launcher, tools }`, or `MCPP_TOOLCHAIN=path:<dir>`. mcpp
  probes the drivers in the tree, identifies them, drives them with its own
  link model, and writes nothing into the tree. The driver and each stated tool
  enter the fingerprint by content, and a build records them beside its output,
  so the fast paths decline once one of them changed.
- **`[toolchain] bootstrap`** names the toolchain that compiles and runs build
  programs when it should not be the one building the project.
- **`[toolchain] <key> = { configure = "build.mcpp" }`** hands the build
  toolchain to the root build program: it runs once in a toolchain phase, where
  `mcpp::phase()` is `"toolchain"`, and states the toolchain with
  `mcpp::toolchain(key, value)`. That phase may state nothing else.
- **A build reports its sources.** A source that is not the ecosystem's gets a
  line of its own (`Using … [custom · mcpp.toml:22]`, `Bootstrap …`), the
  `Finished` line summarises them, and the record is written to
  `resolution.json`. `mcpp why sources`, `mcpp why tool <name>` and
  `mcpp why payload <ns:name>` report it, including as `mcpp.why.sources` under
  `--format json`.
- **`--managed-only` / `MCPP_MANAGED_ONLY=1`** refuses a build whose toolchain,
  payload or plugin tool came from anywhere but the ecosystem, naming each.
- **Protocol 15** for build programs: `xpkg_source`, `xpkg_program`,
  `xpkg_request`, `xpkg_pending`, `phase`, `decision` and `toolchain`.

### Changed

- `mcpp why toolchain` states the source of the toolchain and the origin the
  resolution recorded, in place of a sentence listing every way one can be
  chosen.

### Fixed

- **A build program's compile command goes through a response file when it
  outgrows the channel it travels.** The command carries one
  `-fmodule-file=<name>=<path>` per host module the program imports, with
  absolute paths, and on Windows it reaches a shell that tolerates 8191 bytes: a
  program importing fifteen modules reported only `The command line is too
  long.`, naming neither the length nor the cause. The file is written in the
  grammar its driver reads -- single quotes for clang and GCC, which treat a
  backslash as an escape, Windows quoting for cl and clang-cl -- and stays beside
  the program for a failed compile to show.
- **A manifest key this engine does not know says which engine the package
  needs.** A package written for a newer mcpp was refused with `unknown key
  '<key>'` and nothing about the version, because the engine floor is checked on
  the document that very parse failed to produce. The refusal now names the
  floor, this engine and the upgrade, which is what a reader meets first after a
  plugin collection raises it.
- **`which()` resolves a name that is also a shell builtin.** `command -v true`
  prints `true`, not a path, so a bare-name payload override of such a name was
  refused as not found on a machine carrying `/usr/bin/true`.

## [2026.10.1.2] - 2026-10-01

This release implements the design for a pack's build and a compile that does
not depend on the member selection
(`.agents/docs/2026-10-01-pack-drive-and-selection-independent-compile-design.md`),
and resolves mcpp#751 and mcpp#753. A project that imports a module of a
dependency, and every project on an ELF target, is compiled once more after the
upgrade, because its commands change (both under **Changed**).

### Fixed

- **A unit is compiled by the same command in every selection of a
  workspace.** The selections of one configuration share a build directory,
  and three facts about the whole graph reached the commands of members they
  did not concern, so each switch between `--workspace` and `-p` recompiled
  them (mcpp#751; GalTranslPP 3.1.3 recompiled its core for 3m22s):
  - a module name that two members provide moved every BMI of that name below
    its provider's directory, and told the importers so, only when the graph
    held both providers;
  - a file that a member lists from outside its own directory was owned by the
    workspace's virtual root, whose object census depended on how many members
    listed it;
  - a member that builds a shared library put `-fPIC` on every unit of the
    graph.
  A command now depends on the unit's package, the packages it reaches, the
  features the selection activates for it and the declarations a selected
  member holds as the root, and on nothing else in the graph. `mcpp build
  --workspace` followed by `mcpp build -p <member>` compiles nothing, and so
  does any alternation of selections (e2e 872).
- **`mcpp pack` states the build it performs.** Its build wrote no package
  line, no status row and no `Finished`, so a release job whose pack
  recompiled mcpp showed `Planning` for six minutes (mcpp#753). A pack is now
  stated as `mcpp build` states one, with `Finished` before the first `Packing`
  line and one `Finished` for a pack over several configurations; the second
  pass of a dispatched `--format` is stated in the same way (e2e 871).
- **`[build] jobs` bounds every command that compiles.** `mcpp test` and
  `mcpp pack` ran ninja's default number of jobs whatever `[build] jobs`,
  `--jobs` or `MCPP_JOBS` said, which on a machine with little memory exceeded
  the bound the key exists to enforce. The backend reads the job count from
  the plan, and the reclaim of stale `bmi_schedule = "on"` tokens, which ran
  only under `mcpp build`, runs before the first drive of every build
  directory (e2e 871).
- **A pack fills the global dependency cache** with the dependencies its
  build compiled, as `mcpp build` and `mcpp test` do.

### Changed

- **Every package's BMIs lie below the package's directory, except the root
  package's.** The rule is the one object files have followed since mcpp#233:
  `gcm.cache/<package>/<module>.gcm` (`pcm.cache` with clang). A unit that
  imports a module of another package reads one module map of the modules it
  reaches through its imports: a mapper file with GCC, and an argument file
  `@<build directory>/modmap/<package>-<hash>.modmap` of `-fmodule-file=` or
  `/reference` lines with clang or MSVC. A project whose modules are all its
  own is laid out, and every command spelled, as before. A package whose
  module name another package of the graph provides is served from the global
  dependency cache again; 2026.9.30.2 compiled it in the project.
- **Every unit of an ELF target that is not freestanding is compiled with
  `-fPIC`,** whether or not the graph links a shared library, as rustc's
  default relocation model does on these targets: an object compiled once
  serves a program and a shared object. Mach-O compilers produce
  position-independent code by default, PE has no such flag, and nothing
  changes on those targets or on freestanding ones. The global dependency
  cache keys these entries by the flag, so each is compiled once more and
  then served again.

## [2026.10.1.1] - 2026-10-01

This release implements the plan for member selection, build programs prepared
once, a pack over several members, and the output streams
(`.agents/docs/2026-09-30-member-selection-and-build-program-cost-plan.md`),
and resolves mcpp#748, mcpp#749 and mcpp#750. Two changes are observable by
scripts: narration moves to standard error, and a `mcpp run` whose build failed
exits 101 (both under **Changed**).

### Changed

- **Narration is written to standard error, and a command's result to
  standard output.** The narration is what says what a command is doing: the
  status lines that begin with a verb (`Resolving`, `Compiling`, `Finished`,
  `Running`, `Packed`, `Downloading` and the others), the progress bars, the
  status row of a terminal, and the blank line after `Running`. The result is
  what the command was asked to produce: the program's output under `mcpp run`,
  a document or a listing, and for `mcpp test` each verdict, the `test result`
  line and the `workspace result` line. Releases up to 2026.9.30.2 wrote the
  narration to standard output. A script that read a status line from standard
  output changes: `mcpp build | tee log` becomes `mcpp build 2>&1 | tee log`. A
  CI log, which captures both streams, is unaffected. The live status row is
  drawn on standard error, whether or not standard output is a terminal
  (e2e 864 to 866).
- **A `mcpp run` whose planning or build failed exits 101**, as `cargo run`
  does. It exited 1 or 2, which a program that returns 1 also does. The
  program's own status still passes through, a refused start keeps 125 to 127,
  and `build`, `test` and `pack` keep their statuses. A program or runner that
  itself returns 101 reads as a failed build (e2e 863).
- **`mcpp test` over several members plans once per configuration.** The
  members of one configuration are one plan with each member's tests, so a
  package they share is compiled once with the union of their features and its
  build program runs once; then each member's tests run in `[workspace]
  members` order with that member's runtime directories, continuing past a
  member that fails. The JSON stream adds a `group_build` record before a
  group's first test and a `build_group` field in each member's summary, whose
  `build_ms` is the group's build time; each test record adds `build_ms`, the
  build time of its own binary. `--workspace-timeout` bounds the runs and
  `--build-timeout` the build (e2e 854 to 856).
- **A workspace's build programs share what they import and compile at the
  same time (mcpp#748).** The bundled `mcpp` module and each host module are
  compiled once per key: the host compiler, the standard and every flag of the
  compile, the imported BMIs and the interface's content. The engine's module
  and the host modules of index packages are kept in the global cache, where
  `mcpp cache gc` collects them; a host module of a path or git dependency or
  of a workspace member is kept under the workspace's
  `target/.build-mcpp/host-modules/`. The members' programs are compiled
  together, up to the job count, and run in the order they always ran, so the
  plan is the one a serial build writes. On a fixture of #748's shape the whole
  build takes 0.33 to 0.48 s instead of 0.89 to 1.22 s (e2e 857 to 861).

### Added

- **A repeated `-p` selects every member it names (mcpp#750).** `build`,
  `test`, `pack` and `mcpp emit build-database` read one selection: a set of
  members in `[workspace] members` order, whatever the order of the `-p`
  values. A value that names no member is refused before planning, and the
  refusal lists the members. `mcpp run` executes one program and refuses a
  second `-p`, naming both; `--workspace` together with `-p` is refused
  (e2e 852, 853).
- **`--exclude <member>`** removes members from a whole-workspace selection
  (`--workspace`, or a virtual root without `-p`), on `build`, `test`, `pack`
  and `mcpp emit build-database`. It is refused with `-p`, for a name that
  matches no member, and when it leaves no member (e2e 853).
- **`mcpp pack` over several members (mcpp#749).** `--workspace`, a repeated
  `-p` and `--exclude` pack several members with one plan per configuration and
  one build; each member is staged in a tree of its own, its build program sees
  its own `pack_stage_dir()`, and a dispatched format runs one second pass per
  configuration. A positional target, several `--target` values, an `--output`
  that is a file, a member no provider of the requested format acts for, and
  two members that would write one destination are refused before anything is
  compiled. A member whose distribution step fails is reported by name and the
  others are packed; the members are reported in `[workspace] members` order,
  and `${mcpp.target_file:<name>}` names the target of the member an action is
  for. `mcpp pack -p <member>` keeps its meaning. The JSON envelope adds
  `data.stages` and a `member` field per artifact when several members are
  packed (e2e 867 to 870).

### Fixed

- **A repeated `-p` no longer keeps only its last value (mcpp#750).**
  `mcpp test -p a -p b` tested `b` alone and exited 0.
- **Starting a child process is safe for concurrent callers.** A pipe created
  by one thread could be inherited by a child another thread started, and the
  first thread's reader then waited for end of file until the unrelated child
  exited. Pipes are created close-on-exec on Linux; on macOS and Windows the
  creation of a pipe, the start of the child and the parent's close of the
  write end form one critical section. The registry of children for signal
  forwarding is serialised and holds 256 entries.
- **`mcpp run -q` writes exactly the program's standard output.** It began
  with an empty line (e2e 862).

## [2026.9.30.2] - 2026-09-30

This release answers five reports on 2026.9.30.1 while building xlings
(`.agents/docs/2026-09-30-build-wall-time-progress-count-and-hang-plan.md`): a
build that did not exit after its status row stopped, a status row whose count
was mostly bookkeeping, planning that preceded every edit's compile by three
seconds, mcpp#744, and mcpp#732. On a clean build of xlings the command starts
ninja at 1.3 s instead of 4.5 s; an edit of one source builds in 8.0 s instead
of 10.5 s; a build with nothing to do is unchanged at 0.05 s.

### Fixed

- **A build no longer hangs after ninja.** The stack animation could spawn
  pieces onto cells it already held once its stack reached the right edge
  short of its target, and its loop then never ended while the status row held
  the terminal's line lock; the build joined the row's thread and waited for
  ever (about 1% of interactive builds). Every loop of the animation now grows
  the stack or ends. A property test drives every animation over 2000 seeds and
  every game over 500 under a watchdog; it fails on the previous animation.
- **The status row counts the work of the build.** A clean build of xlings
  counted 1195 steps, of which 503 placed files the global cache serves and 460
  were dependency scans, and read 967/1195 when its first compile began. The
  cache pass is reported by its `Cached` lines and not counted; the scans that
  wait on no action run first, shown as `Scanning f/t`; and `Building f/t`
  counts the compiles, links, archives and actions: 0/232 at the first compile
  of the same build. The fast path runs the same passes (e2e 842, 843).
- **A vendored xlings is replaced from the newest source (mcpp#744).**
  `MCPP_VENDORED_XLINGS` when set, otherwise the newer of the xlings released
  with mcpp and the xlings on `PATH`; the note that no newer source is
  available was false when a newer xlings was on `PATH`. `Updating` and `Note`
  are each stated once per process (e2e 846).
- **A module name is unique within one program, not within one build
  (mcpp#732).** An `artifacts` program, or a workspace member that shares no
  program with another, may provide a module of the same name as another
  program of the build. An import is resolved in the importing package's
  closure; two BMIs of one name lie below their packages' directories, and each
  compile is told which one a name means (a module map for GCC,
  `-fmodule-file=` for Clang, `/reference` for MSVC). Two providers that one
  program links are refused, naming that program's package, and one file
  reached as two packages is recognised whatever its spelling. When every name
  has one provider, `build.ninja` and `compile_commands.json` are byte-identical
  to 2026.9.30.1's (e2e 847, 848).
- **A BMI served from the global cache waits for the modules it imports that
  the build compiles.** A module that a package's build program generates lies
  below the consumer's target directory and is compiled in every build, also
  when the rest of the package is staged from the cache (xpkg's `lua_stdlib`,
  imported by its cached `executor`). Nothing ordered a consumer of the staged
  BMI after that compile, so a fresh build could compile the consumer first and
  fail with `failed to read compiled module`. The stage edge of such a BMI now
  waits for those BMIs (e2e 849).
- **A selected workspace member declares as the root.** Since 2026.9.29.1 a
  workspace is planned from a virtual root that declares only its members, and
  the rules that grant the root's own declarations a privilege read that
  root's edges alone. A rooted workspace's own package, and a member selected
  with `-p`, again hold the position each held when planned as its own root:
  its `path` or `git` override of a dependency that another package requests
  by another kind wins (the release canary on mcpp-language-server, whose root
  package overrides `openkal-linux` by `path`, was refused with "Pick one");
  `linkage` on its dependency edges is honoured; the identity its declarations
  adopt is written back for the lock names; and its registry dependencies are
  considered for the index refresh. Two selected members that disagree about
  one dependency's checkout (its kind or its reference) or its link form are
  refused, naming both (e2e 850).
- **The clang MSVC row states the compiler version (mcpp#746).** The version
  of the toolset's `cl.exe`, read from its file version as clang reads it, is
  passed as `-fms-compatibility-version` on every command and enters every
  key. Without it the driver chose the version itself and wrote it into each
  BMI, and a std module compiled under one runner image's `cl.exe` was served
  to another image whose `cl.exe` differed under the same toolset directory
  name (`std.pcm was compiled for ... msvc19.51.36260 ... msvc19.51.36257`).
  A clang build for `*-windows-msvc` rebuilds once after the upgrade.

### Changed

- **Planning walks each package tree once.** A source pattern with an empty
  literal prefix walked the whole package tree: the 127 patterns of
  `compat.libarchive`, expanded about three times per plan, opened its 35
  directories 13,406 times. A walk is now kept per tree for the command and
  revalidated by its directories' modification times. A planned edit of one
  xlings source opens 1,749 package directories instead of 30,372, and its
  scan phase takes 43 ms instead of 0.91 s.
- **The version of the vendored xlings is asked once.** It is kept per
  process, and under the home keyed by the binary's path, size and
  modification time, so a command that loads its configuration no longer runs
  `xlings --version` (0.35 s) when the binary has not changed.
- **Planning states where its time goes.** Each phase of planning, and each
  step of its last phase, logs its duration under `build/stage` in the log
  file, which `--verbose` or `MCPP_LOG_LEVEL=info` enables. The backend's own
  stage lines are recorded in the file under the same condition.

## [2026.9.30.1] - 2026-09-30

This release revises what a build prints, from a report on `mcpp build` in the
xlings repository with 2026.9.29.5
(`.agents/docs/2026-09-30-build-output-refinement-design.md`): a package is
named when it does work, the live display is one status row drawn in one
write, and a bare key of a path dependency is no longer reported. It also
records one lock entry per identity again.

### Added

- **A screen in the status row.** Beside the phase, 24 braille cells play one
  of four animations, chosen per command: a chomper whose position is the
  progress, a snake that eats a food in the colour of each package that
  starts, Tetris on its side whose stack is the progress, and an emitter whose
  ions build the progress bar. Each takes its tempo from the build: slow
  while mcpp works, faster as steps finish, still while the build waits.
  `MCPP_PROGRESS` names one, or `plain` (the row without the screen) or `off`
  (no live row) (e2e 843; `mcpp.ui.dots_screen`).
- **`--play-game[=NAME]`** on `build`, `run` and `test` plays `snake`, `stack`
  or `runner` on the screen while the build runs, steered from the keyboard at
  a speed of its own. The best round is stated after `Finished`. Keys are
  read without echo; Ctrl-C still stops the build, and the terminal's mode is
  restored when the build ends or is interrupted. Where standard input or
  output is not a terminal, or mcpp runs as a background job, one line says
  why and the build proceeds (e2e 845). An arrow with a modifier is read as
  the arrow, and a sequence for any other key is skipped whole
  (`TerminalKeys` unit tests).
- **`last N running`.** Once ninja has no step left to start (its `%u`
  reaches 0), the status row states how many steps remain, all of them
  running.

### Fixed

- **The live display no longer flickers.** A frame reached the terminal in two
  or three writes (stdout is line-buffered, and a line above the region was
  erase, text, redraw), and every frame erased the region before drawing it:
  in one build of xlings, 184 of 202 frames left in two parts. A frame now
  leaves in one write that overwrites the rows in place, with autowrap off for
  the status row, so a terminal that draws East Asian ambiguous characters
  wide clips the row instead of wrapping it. The row is first drawn half a
  second into the command, so the first lines of output no longer push it
  down (e2e 843).
- **A dependency the global cache serves is named when its units are
  placed.** Its staging steps ran in a pass of their own that nothing read,
  so such a package never completed and the folded dependency line waited
  for ninja to exit (27 s late in a first build of xlings), after the root's
  line (e2e 842).
- **The phase returns to planning after the build programs.** The status
  line read `Running build programs` for as long as planning continued.
- **A planned build leaves a committed `mcpp.lock` unchanged.** Since
  2026.9.29.1 a planned build of a workspace root wrote the dependencies of a
  `[dependencies.<ns>]` table under a second spelling with another hash,
  beside the entries already there; the lock now holds one entry per
  identity, spelled as 2026.9.28.3 spelled it, and a lock that holds two is
  reduced to one by the next planned build (e2e 844).

### Behaviour changes

- **A package is named once, when it does work**: `Compiling <package>` when
  the first of its steps that is not a dependency scan finishes, or when its
  first `check` or `prepare` action starts, and `Cached <package> (N units)`
  when the global cache places its units. The line states no outcome and does
  not change; nothing is folded, and a package with nothing to do has no line
  (`--verbose` names it `Fresh`, and states each package's steps and span as
  `Compiled`) (e2e 842).
- **A package inside the project is named by its short name, version and
  directory** (`platform v0.1.0 (modules/platform)`); any other by its
  identity, with `(index <name>)`, `(git <kind> <ref>)` or its relative
  directory. On a terminal the name's colour states the source: the official
  index cyan, another index magenta, git blue, the project's own packages the
  default colour.
- **A build program has a line when it runs or fails**; a reused program has
  one under `--verbose`. The folded `build.mcpp N dependencies` line is gone.
- **A failure names its package**: `error: build failed in <package>`.
- **`Finished` states how the time was spent from one minute**, where it did
  from ten seconds; below a minute it states the profile and the total alone.
  The longest step, when it took at least a quarter of the build, is named
  by its source file for a compile (`longest slow: src/main.cpp 1m08s`), not
  by its object file. A build with nothing to do states the profile's
  descriptor as a full build does (`Finished dev [unoptimized + debuginfo]
  in 0.02s`): the step record's header carries it for the fast path.
- **The status row is aligned with the verbs** (`    Building 612/707 · 0:35`),
  its phases are `Planning`, `Running`, `Building`, `Stopping` and `Checking`,
  and no blank row separates it from the output.
- **A bare key of a path or git dependency states only the short name.** Its
  adoption of the namespace the manifest declares is no longer reported; a
  key that states a namespace the manifest contradicts is reported once per
  consumer manifest, named by its path, with the TOML that states the
  declared identity (e2e 679, 713; package-identity §4.2).
- **The bundled xlings is 2026.9.30.1.**

## [2026.9.29.5] - 2026-09-29

This release completes the workspace build graph in the commands around the
build, from the validation project's post-release run of 2026.9.29.4: build
programs are reused across selections and run dependencies first, the build
database and `--configure-only` plan by configuration, and the output names
what it reports. A build now reports each step when its outcome is known, and
shows what runs while it runs (`.agents/docs/2026-09-29-build-progress-display-design.md`).

### Added

- **A build reports each step once, with its outcome.** A package's line is
  written when every step the graph assigns to it has run (`done` with the
  span of its steps, read from ninja's log), when the global cache supplied it
  (`cached N units`), when a step of it failed (`failed`), or when the build
  ends. A package with nothing to do has no line. The packages the command was
  asked to build are listed; their dependencies are folded into one line, and
  a dependency that fails is named. `--verbose` lists every package and prints
  each step as ninja reports it (e2e 842).
- **A status line states the build.** On a terminal the steps still running
  and one status line, `Building 612/1203 · 14:32 · gpp.gui: vcpkg install
  6:10`, are drawn below the output and updated in place; the status line
  names the longest-running `check` or `prepare` action, which the engine's
  action wrapper reports when it starts. In a log (CI, a pipe) only final lines
  are written, and the status line is written when the log has been silent for
  a minute (e2e 842, 843).
- **`Finished` states the whole command's time**, and for a command of ten
  seconds or more how it was spent (`plan`, `programs`, `build`) and the step
  that took at least a quarter of the build.

### Fixed

- **A failed step is reported when it fails.** Its diagnostics were printed
  after ninja exited, that is, after every step still running had finished:
  a compile error beside a twenty-minute vcpkg install appeared twenty minutes
  late (e2e 842).
- **macOS and Windows terminals are terminals.** Terminal detection was
  compiled only under `__unix__`, which Apple's compilers do not define, so
  the download bar and colours were drawn on Linux alone. A Windows console
  now receives mcpp's lines as UTF-16, so `·`, `→` and non-ASCII paths appear
  as written whatever its code page.

- **A member's build program is reused whichever members a command selects.**
  Its graph document listed every requester in the plan, the virtual root
  included, so the program's re-run key followed the selection: `-p`, `mcpp
  pack` and `mcpp emit build-database` reran the programs a `--workspace`
  build had run (7 to 15 s each in the validation project). A program's
  document now lists the requests made inside its own closure (e2e 839).
- **A member's build program runs after those of the members it depends on.**
  They ran in discovery order, so a member's program could run before its
  dependency's had applied its directives (e2e 839).
- **`mcpp emit build-database` and `mcpp build --configure-only` plan a
  workspace by configuration, as the build does.** They planned each member
  separately, so a package two members use was described once per member,
  each time with other arguments (the validation project's core library three
  times). A member that is a program is described as one, and its tests as
  tests. A configuration whose plan fails is planned member by member, so a
  member's failure still affects that member only (e2e 840; SPEC-005 v1.6).
- **A command that plans several configurations writes the root
  `compile_commands.json` once**, as the union of their databases. Each
  configuration replaced it, and under `mcpp build --workspace`, whose
  configurations build at the same time, the file was the last one's (e2e 840).

### Behaviour changes

- **A build program has one line, which names its package and states its
  outcome**: `build.mcpp <package>  ran <time>`, `cached` or `failed`, in
  place of `build.mcpp compiling <package>` and `running <package>`, and of
  `up to date <package> (cached)` (e2e 839, 842). The programs of the
  requested packages are listed, and those of their dependencies are folded
  into one line.
- **`Compiling <package>` is written when the package's steps have run**, with
  their outcome, rather than for every direct dependency before ninja starts;
  the per-dependency `Cached <package> (N units)` line is `--verbose` output,
  as `cached N units` (e2e 842).
- **A selected member is announced by its directory** in a `--workspace`
  build, also where another member depends on it (e2e 839).
- **`mcpp pack` summarises many outputs.** A format that reports more than
  eight outputs is reported by the entry each lies in below their common
  directory, with a count; `--verbose` names every output, and
  `--message-format json` lists every one as before (e2e 841).
- **Build database set names (SPEC-005 v1.6).** A set is named by its package;
  a document of several configurations prefixes each name with the
  configuration's build directory name, instead of `<member>/`.

## [2026.9.29.4] - 2026-09-29

This release links a program that a workspace member ships through
`artifacts` with the link line of its own package's closure, and expands
`${mcpp.bin_dir}` to where the declaring member's binaries land. The validation
project's post-release build of 2026.9.29.3 found the first, and its
cross-verification against this release's pull request the second.

### Fixed

- **A program shipped through `artifacts` links with its own closure's line in
  a workspace plan.** It was linked with the plan's line, which pools the
  dependencies' link flags and not a member's; a library that the program's
  package states through its build program (`mcpp::link_lib`) was therefore
  missing, and the link failed with undefined references (e2e 838). The
  program now has a link group of its own that holds its closure's line and
  runtime contract and places nothing, since the members that ship the program
  place it.
- **`${mcpp.bin_dir}` in an action a workspace member's build program declares
  is that member's product directory.** It was the plan's `bin/`, where a
  member's binaries are not, so an action that named a file beside the
  member's program (a `.pdb`, say) read or wrote the wrong place (e2e 838 A4).

## [2026.9.29.3] - 2026-09-29

This release completes the runtime placement of a program that a workspace
member ships through `artifacts`. The validation project's post-release build
of 2026.9.29.2 found it.

### Fixed

- **A program shipped through `artifacts` no longer waits for a runtime file
  that a workspace plan never places.** Its link edge depended on the plan's
  own deploy set, which a workspace plan does not place (`bin/` holds products
  only), so a workspace whose members declare runtime files stopped with
  "missing and no known rule to make it" (e2e 833 G9).
- **The runtime files of such a program are beside it.** A member's runtime
  set includes the closure of every package whose program the member ships
  through `artifacts`, so the program finds its own runtime files in the
  member's product directory, as it did beside a root's program in `bin/`
  (e2e 833 G9).

## [2026.9.29.2] - 2026-09-29

This release corrects what a workspace plan reads from its members. The plan's
root is a virtual root that holds the values shared by the whole graph; five
statements that a member makes about itself were read from that root in
2026.9.29.1 and were therefore empty, and a member's product directory lacked
the shared libraries that its libraries need. The mcpp-index sweep of
2026.9.29.1 found the first two.

### Fixed

- **A member's own relative `[indices].path` is anchored at the member.** It
  was resolved against the workspace root, so a member that declares its own
  index (47 members of mcpp-index do) found no package. Two members that name
  one tree with different relative paths are now one configuration (e2e 120).
- **A member whose tests import `std` is tested with the std module built.**
  The decision read the entry files of the root's targets only, and the virtual
  root has none; a member whose only sources are its tests failed to compile
  them (e2e 836).
- **A member's `[resources]` and `windows_code_page` reach its own images.**
  Each selected member's resources are compiled against the member's directory
  and include directories, under `res/<member>/`, and embedded into the
  member's programs and shared libraries only (e2e 837). A quoted `#include`
  or resource file in a script is now found through the include directories as
  the resource compiler finds it, in every build.
- **A member's product directory holds every graph-built shared library of its
  closure.** Only the libraries a member's own units link were placed, so a
  library that another library needs (libffi under libwayland-client) was
  missing and the program did not start (e2e 835 L3).
- **`[build] linkage` is a value of the plan.** It chooses the C runtime that
  every object is compiled against, so members that differ in it are separate
  configurations, and the plan takes it from its members.
- **A member's manifest is checked as a root's.** An unknown capability under
  the reserved `mcpp:` prefix is refused, and a cfg() predicate mcpp cannot
  evaluate and the other schema warnings are reported, for each selected
  member (e2e 836).

## [2026.9.29.1] - 2026-09-29

This release builds a workspace as one graph per configuration. The selected
members and everything they depend on are planned together under a virtual
root, so a member that several members use is compiled once; each member's
products are placed in its own product directory. It also fixes the planning
regression of 2026.9.28.3. The design, its readings and the task plan are in
`.agents/docs/2026-09-29-workspace-build-graph-design.md`. The xlings pin moves
to 2026.9.29.1.

### Fixed

- **Planning a workspace no longer grows with the length of its dependency
  chains (2026.9.28.3 only).** E1 planned a shared member as the root of a
  nested build, and the nested build met the same condition again, so a chain
  of n members cost 2^n plans: a nine-member workspace with nothing to build
  took 79 s instead of 6.3 s, and a chain of five libraries and a program took
  36.8 s for `--workspace`. E1 is removed. The same chain now plans once
  (0.5 s), and with nothing changed `--workspace`, `-p app` and a build inside
  the member are each answered by the fast path in a few milliseconds (e2e
  834).

### Behaviour changes

- **A workspace is one graph per configuration.** A command on a workspace
  plans its selected members together: `--workspace`, and a virtual root
  without `-p`, select every member (a rooted workspace's own package
  included); `-p X`, and a command in X's directory, select X; a command at a
  rooted workspace's root selects its own package. Members that share their
  toolchain request, target, C++ standard and the other values that apply to a
  whole graph are one plan, with one `build.ninja`; members that differ are
  separate plans, built at the same time under a static share of the jobs. A
  member used by several members is compiled once (e2e 833).
- **Build directories are at the workspace root.** A member builds in
  `<workspace>/target/<triple>/<configuration>/` instead of its own `target/`.
  Its programs and shared libraries are in its product directory,
  `bin/<package name>/` (`bin/<namespace>.<name>/` when two members share a
  name; a rooted workspace's own package keeps `bin/`), with the shared
  libraries and runtime files its programs load beside them. The first build
  after the upgrade is a full build; `mcpp clean --stale` removes the build
  directories members held under their own `target/`. A member's build program
  still writes to `<member>/target/.build-mcpp/`.
- **`-p X` plans X and what X reaches, in the shared build directory.**
  `mcpp build --workspace` followed by `mcpp build -p X` compiles nothing; a
  package is compiled again only when its active features differ between the
  two commands.
- **The directory name is the configuration.** It hashes the toolchain, the
  target, the standard library, the runtime contract, the C++ standard, the
  dialect flags, the profile and the other values every node of one graph
  shares. A package's own `cflags`, `cxxflags`, `ldflags`, defines, sources and
  include directories reach its commands instead: editing them recompiles that
  package and what imports it, in the same directory, rather than moving the
  whole graph to a new one. This holds for single-package projects as well.
- **One lock and one compile database per workspace.** `mcpp.lock` is at the
  workspace root, as it already was for a rooted workspace; `--workspace`
  writes the whole record and `-p X` updates the entries of X's graph. Where
  the workspace has no lock yet, a selected member's own lock supplies the
  git commits. The workspace root's `compile_commands.json` covers every member
  that has been built or configured.
- **A member keeps its duties as the project being developed.** Its targets
  are built, its `[dev-dependencies]` are loaded under `mcpp test`, its
  `[hooks]` run around the build, its `[xlings]` entries with `when = "dev"` are
  installed, and its build program runs after every dependency's program with
  the graph document of what it reaches (in which it is the `root`) and the
  dependencies' link forms. `--features f` activates `f` in each selected
  member that declares it and is refused when none does.
- **Each member links its own closure.** A member's programs link the flags of
  the packages they reach and place the runtime files of those packages, never
  another member's.
- **Shared libraries are placed by a hard link.** A shared library placed
  beside several programs is one file with several names where the file system
  supports links, and a copy elsewhere. Other deployed files are copied, since
  a program may write a file beside itself (e2e 835).
- **Files served from the global cache are staged by a ninja pass of their
  own**, before the build that reads them. ninja 1.12.1 crashed when a cached
  dependency was staged again in a directory whose scans were current
  (ninja-build/ninja#2662); a directory named by its configuration makes that
  the ordinary case of a dependency upgrade.
- **The fast path records the request.** `build.ninja` states the workspace
  members and the features it was planned for, and a fast path replays it only
  for the same request; one record is kept per selection and configuration.
- **`mcpp.graph`.** One module holds the engine's graph algorithms: the
  topological orders the engine uses, dependency levels and the transitive
  closure. Module order, host-module order, unit order by imports, the
  dependency closure, the package-cycle check and the build-key fold use it,
  each with the order it had, so no compile or link order changes; a cycle of
  modules is now reported as `a -> b -> a`.

## [2026.9.28.3] - 2026-09-28

This release implements mcpp's part of the #734 design: the three layers of the
build-plugin architecture (`mcpp.core`, the official general library, plugins),
build information for build programs, workspace members built once, batched
placement, `pack -p`, phase 1 of the library-interface specification, and a
package's engine floor. The design, the measurements, the tasks and the
implementation record are in
`.agents/docs/2026-09-28-build-cost-foreign-toolsets-and-library-surface-design.md`;
the specifications are SPEC-007 §9 and the new SPEC-008. mcpp-plugins 0.17.0
states this release as its floor.

### Behaviour changes

- **A workspace member used as a path dependency is built once (E1).** Before a
  consumer builds, the member is built once in its own directory, as the root of
  its own build, and its ninja decides what is stale (headers outside the
  member's root included); consumers take its objects and BMIs through stage
  edges that compare content. The condition is that the member's build-key
  inputs in the consumer's graph equal its inputs as a root (`package.index`
  excepted, which records only where it came from); otherwise it is compiled in
  the consumer's graph as before, and `-v` names the differing inputs. Two
  consumers built at once take the member's directory in turn under a file
  lock. The core library of a five-member Windows workspace was compiled three
  times before.
- **One process places the files beside a program (E4).** Two or more deploy
  entries of a program become one `stage_list` edge reading the
  `placements.list` the plan writes; `mcpp stage --list` keeps the single-file
  semantics per destination. On a first Windows build 1270 single-file
  placements took 4.5 s; one process copying the same files takes 0.5 s.
- **Phase 1 of the library interface (E6, SPEC-008).** `mcpp pack` names the
  exported modules outside the shipped closure (W2), and its "Withheld" row lists
  every unit not shipped (it read "(nothing)" for a package without an interface
  root while two exported modules were neither shipped nor listed); `mcpp build`
  warns when a package imports a non-public module of a dependency that is not a
  member of its own workspace (W3); the warning for a missing interface root
  states its consequence for `mcpp pack` (W1). All three are warnings.
- **The fast path resumes after a confirmed edit.** The build after an edit
  confirmed the graph through the full path but did not rewrite an unchanged
  build.ninja, whose time the fast path compares every source with; every
  later build was declined until the graph's text changed. Confirming the graph
  now moves build.ninja's time (e2e 832; 2026.9.28.2 shows the same on Linux).
- **The fast path sees a path dependency's whole tree.** Only the dependency's
  `src/` was swept, so an edit to a host module elsewhere (mcpp-plugins'
  `deps/vcpkg.cppm`), which is compiled into the consumer's build program and
  named by no ninja edge, was reported as "no work". The whole tree is swept
  now, skipping hidden directories, `target` and nested packages (e2e 831).
- **One line per download.** Output that is not a terminal printed
  `Downloading <item> (<size>)` at the start and `... done, <size> in <time>` at
  the end; it now prints the completion line only, or the line saying the item
  did not complete. On a terminal the bar is redrawn in place and ends with the
  same completion line, which now states the size and the time.
- **clang on the MSVC ABI says when no toolset is found.** With no Visual
  Studio instance carrying the C++ tools, the default `msvc@system` continued
  silently and the build failed at `'cstdio' file not found` while precompiling
  the `mcpp` module; the resolution now warns and names the commands that
  install and select a managed toolset (measured on a runner whose Visual
  Studio was masked).
- **`mcpp.core` carries no `FILE` into its interface.** `mcpp::report` writes
  through `printf` only; GCC rejected a build program that includes `<cstdio>`
  after `import mcpp;` (e2e 651).

### Features

- **`mcpp.core` (E8, protocol 14).** The engine's interface is named
  `mcpp.core`; `mcpp` is its permanent equivalent.
- **Build information (E2, protocol 14).** `mcpp::tool(role)`, `abi_tool(role)`,
  `tool_env()`, `toolset_identity()`, `msvc_instance_dir()`, `ninja_program()`,
  `cxx_runtime()` and `msvc_crt_linkage()` state the resolved toolchain and the
  program's C++ runtime contract as facts, read from the producers the engine's
  own command lines read.
- **Structured diagnostics (E11, protocol 14).**
  `mcpp::report({severity, message, impact, hint})` is rendered in the engine's
  form, enters the JSON output, and is replayed on a cache hit.
- **A missing build-program module names its feature (E7).** When a module is
  provided only behind a feature the dependency edge does not enable, the error
  names the package, the feature and the line to add.
- **Plugin module names (E10).** `mcpp.<own namespace>.*` draws no warning; the
  reserved second segments (`core`, `plugins`, `deps`, `rules`, `dist`,
  `tools`) belong to packages in namespace `mcpp`.
- **`mcpp pack -p <member>` (E3).** A member is packed from the workspace root,
  with the result a pack in the member's directory gives.
- **A package's engine floor (E9).** `[package] mcpp = ">=<release>"` and
  `[workspace.package] mcpp`; an engine below the floor stops before any other
  work and names the upgrade command; only `>=` is accepted.
- **`[lib]` reports unknown keys (E12).** A misspelt `path` was accepted
  silently.
- **The fast path on macOS, Windows and SDK-sysroot targets (E5).** The runtime
  validation holds ELF/glibc rules only and returned without writing its record
  on these targets, so the fast path found no validated snapshot and every build
  took the full path (read on macOS in e2e 645, 831 and 832: "no validated
  artifact snapshot is recorded"). These targets now record the artifacts'
  stamps with a Pass verdict (no rule applies); a relinked artifact still sends
  the fast path to the full build. Under `-v` each refusal is stated as a
  sentence.

### Release process

- **The release gate holds the ecosystem's own projects only.** A downstream
  project's canary is removed from `.github/release-canaries.toml`; a downstream
  project (a user's application, or a fork of one) validates a release in its
  own pull request after the release. xlings and mcppls remain.
- **Commit messages, pull requests, CHANGELOG entries and release notes are
  written in English** from this release on; release notes are the CHANGELOG
  section of the release. Earlier entries remain as written.

### Compatibility

- Protocol 14: a build program that uses the new interfaces of §9 fails to
  compile on an older engine, naming the missing name; a package that states a
  floor with `[package] mcpp` receives an "unsupported key" warning from an
  older engine.
- The first build after the upgrade pays once: every build program runs again,
  because its context gains variables; a shared workspace member is staged into
  its consumers and compiled once in its own directory; the placement edge
  changes shape and runs once (a file with equal content is not rewritten).

## [2026.9.28.2] - 2026-09-28

本版本实施 2026-09-28 生态设计中 mcpp 的部分(WS1、WS2、WS3、WS7、WS8、WS10 与决定 D7),关闭
#728 与 #729,并完成 #718 中运行时放置的一半。设计、任务划分与实施记录见
`.agents/docs/2026-09-28-ecosystem-design-and-optimisation-plan.md`,其依据见
`.agents/docs/2026-09-28-ecosystem-review-of-two-days-of-mcpp-and-xlings.md`。配套的 xlings
2026.9.28.2 见 openxlings/xlings#628。

### 行为变化

- **Windows 程序旁的文件由一个解析器决定(WS1,SPEC-006 §3.7.1)。** 声明的来源(`[runtime]
  deploy`)优先于工具链的来源,工具链的来源优先于推导的来源(运行时搜索目录中找到的 DLL)。MSVC C++
  运行时作为一个有版本的集合决定:放置工具集的集合,除非某个搜索目录提供版本严格更新的完整集合,
  此时放置该集合并说明一次;依赖包自带而未被放置的副本作为打包缺陷说明一次;声明的运行时文件比
  工具集的旧时给出警告;读不出的版本不参与决定。版本取自 PE 文件的 `VERSIONINFO`。契约决定是否
  携带:`toolchain-coupled` 携带;`host-coupled` 不放置任何副本,并拒绝声明的副本(拒绝理由
  `crt-declared-under-host-coupled`);`self-contained` 只在依赖包带来运行时名字时放置。规划、
  链接后的 `place-dlls`(`--crt`、`--toolset-crt`)与 `mcpp pack` 读同一个答案,`resolution.json`
  的 `runtime.placement`、`runtime.crt_set` 与 `runtime.placement_notes` 记录它。此前链接后的放置
  按搜索次序取第一个提供 `vcruntime140.dll` 的目录,Qt 载荷中比工具集更旧的副本因此被放到程序旁。
- **每个 action 运行时,工具集的运行时目录位于 `PATH` 最前(WS1,决定 D3)。** 面向 MSVC ABI 的
  构建经 action 包装器的 `--path-prepend` 设置它,与 `mcpp run`、`mcpp test` 相同;依赖包不带运行时
  发布的宿主工具(Qt 的 `moc.exe`)因此能够启动。系统目录在加载器的搜索次序中先于 `PATH`,装有
  VC++ redistributable 的机器仍使用系统的副本。
- **每个宿主上都跟踪头文件依赖(WS2)。** GNU 方言的编译器在每个宿主上写 depfile。Windows 上的
  clang++(自 #718 起为 LLVM 行的默认)此前不写,编辑模块 purview 中 `#include` 的文件不会重新编译
  导入者;Windows 上 GCC 的模块 depfile 由 `mcpp depfile-filter` 过滤,它运行编译命令本身,不需要
  shell。`emits no GNU depfile` 的降级提示随之删除。
- **每个事实每次运行陈述一次(WS3)。** `mcpp.diag` 在一个进程中按(域、文本)只打印一次,工作空间
  各成员共有的事实因此只打印一次;说明(`note:`)是独立的严重级别,`--strict` 不提升它。继承自
  `[workspace.build]` 的冗余 CRT 参数指向 `[workspace.build]`,不再指向不含它的成员 `[build]`。
  构建边在成功时要陈述的事(放置比较出的差异,两个目录提供同名 DLL 时的选择)写入
  `.mcpp-advice/<该边的输出>.advice`,构建成功后由完整路径与快速路径共用的一个函数报告一次
  (SPEC-007 R4.5);此前这些内容只在构建失败或 `-v` 时可见,规划期对同一事实的第二次陈述随之删除。
  `emit build-database` 的信封按成员列出各自的诊断,代码由域得出(`build/msvc-crt-word` 为
  `MCPP_BUILD_MSVC_CRT_WORD`)。
- **命中同一目标的条件表按选择器的具体程度应用(决定 D7,#728)。** 更具体的后应用,因而胜出:
  三元组高于任何 cfg 表达式,OS 高于族,`cfg(all(...))` 按其固定的三元组分量计数;具体程度相同时
  按选择器文本排序。此前按选择器文本的字典序应用,`aarch64-unknown-linux-gnu` 先于 `linux`,其标量
  被后者覆盖(SPEC-004 §3.1.1)。

### 特性

- **`mcpp self env --format json` 报告 `defaultToolchain`(WS8)。** 该值由
  `pins::host_default_toolchain` 一个函数回答,即首次运行安装的工具链;docs/01 与 docs/20 的表格在
  每个 CI 宿主上与之核对(`.github/tools/check_default_toolchain_docs.py`)。

### 内部

- **CI 的步骤断言其名称所说的事(WS7,#729)。** `.github/tools/check_workflow_assertions.py` 检查
  工作流:经管道的构建须在 `pipefail` 下运行(W1),被丢弃的退出状态须被读取(W2),已知为红的任务须
  标注其 issue(W3);它在 `origin/main` 的工作流上报告 7 处。LLVM 自构建改用 llvm@22.1.8,并以
  `set -o pipefail` 断言构建本身,函数规模门(`check_function_sizes.sh`)在其后运行。xcode-27 任务
  标注 #669 并允许失败。
- **发布门(WS10)。** `.github/release-canaries.toml` 列出真实工程,`release-canaries.yml` 以候选
  mcpp 构建它们,`release.yml` 的打 tag 任务依赖其结果;`tests/release/verify-published.sh` 在沙箱
  中验证已发布的 mcpp 与 xlings,每个发布项一节,并保留此前各版本的小节;PR 模板要求列出每条新规则
  所跨越的既有不变量与位于交点的测试。
  canary 以路径调用运行该步骤的 bash(`CANARY_BASH`):Windows 上按名字启动的 `bash` 是 System32 中的
  WSL 启动器,本版本第一次发布运行因此在一个 Windows canary 处停止,未创建 tag(#731)。
- **测量任务。** `measure-windows-tool-crt.yml` 在带 Visual Studio 与屏蔽 Visual Studio 的两个
  Windows 行上隐藏系统的 C++ 运行时,测量 Qt 的宿主工具能否只经 action 的 `PATH` 启动(设计 §2.9),
  它是从 `xim:qt-base` 中移除运行时副本的前提。
- **xlings 固定版本为 2026.9.28.2。** interface 协议 1.3:`download_progress` 带 `stream` 且发送
  频率有上限;home 以 `.xlings-home` 声明;`update` 只构建一次索引(openxlings/xlings#628)。

### 兼容性

- 运行时搜索目录中带有较旧 MSVC C++ 运行时副本的 Windows 程序,现在得到工具集的副本;差异以一条
  说明陈述,不再在每次链接时警告。
- 在 `host-coupled` 下声明 MSVC C++ 运行时文件的 manifest 被拒绝。
- 若干条件表命中同一目标、且字典序与具体程度给出不同次序的 manifest,其标量取值与列表参数的次序
  随之改变。
- Windows 上以 GNU 方言编译的工程,编译命令多出 depfile 参数,升级后第一次构建完整重建一次。
- 面向 MSVC ABI 的构建中,每个 action 的命令行多出工具集运行时目录(`__action --path-prepend`),
  升级后第一次构建中每个 action(包括 `check` 与 `prepare`)重新运行一次。

## [2026.9.28.1] - 2026-09-28

本版本合入 #717、#718、#720、#722、#723、#724、#725 与 #726 的修复与特性。设计与实施记录见
`.agents/docs/2026-09-27-eight-reports-by-home-and-one-optimisation-plan.md` 与
`.agents/docs/2026-09-27-eight-reports-implementation-plan.md`。

### 缺陷修复

- **带 `[package]` 的工作空间根的 `path` 依赖(#725)。** 这样到达的成员此前不被识别为成员:
  2026.9.26.1 忽略其 `[workspace.dependencies]` 中钉住的版本,2026.9.27.1 拒绝其
  `workspace = true`。现在工作空间的上下文由清单所在的位置决定,这样的成员按 SPEC-004 §9 第 1 条
  继承 `[workspace.package]`、`[workspace.build]` 与 `workspace = true`;`[toolchain]`、
  `[target.<triple>]`、`[indices]` 仍只属于根。
- **`-p, --package <NAME>` 按包的身份解析(#725)。** 顺序为限定名、包名,然后是成员的路径或
  目录名(此前唯一的写法,保留)。同一个包名在两个命名空间下出现时拒绝并给出两个限定名;一个值
  既是某成员的包名又是另一成员的目录名时选择前者并警告。
- **宿主模块包的 lib root 参与本包单元的导入排序(#720)。** 导入同包其他单元的 lib root 此前
  先于被导入者编译而失败。不导入同包单元的包顺序不变。
- **规则认领的设备源不是编译单元(#724)。** 它此前出现在 S1 文档与 `mcpp build` 自己的
  `compile_commands.json` 中,带一条 C++ 编译命令,`build.ninja` 也带一条无人引用的边。
- **构建程序失败时,其诊断得以保留(#724)。** 以构建程序的指令为前提的检查(设备源的认领)不再
  对构建程序已失败的包运行,规划失败路径也保留已记录的说明;此前报告的是「设备源无人编译」。
- **`emit build-database` 不写入工程目录(#724)。** 声明了 `[xlings]` 载荷的工程此前会得到
  `.mcpp/.xlings.json`(SPEC-005 R2.1)。
- **一个放置目标一份内容、一个写入者(#723)。** 同一目标的多个来源在放置时逐字节核对,相同则
  放置一份,不同则失败并点名全部来源;此前在规划时即被拒绝,即使内容相同。链接后放置 DLL 的步骤
  不覆盖另一写入者放在程序旁的文件;规划时在运行时搜索目录中找到的同名 DLL 让位于声明的放置,
  内容不同时在规划时警告(SPEC-007 R4.2、R4.3)。PE 目标上目的地的比较不区分大小写。
- **只导入构建规则的 `build.mcpp` 在 GCC 下可以编译。** 它此前在工程根目录中编译,找不到位于
  构建目录 `gcm.cache` 中的规则 BMI;现在导入任一模块的构建程序都在构建目录中编译。
- **要求更新 mcpp 的索引不再报告为错误。** 读取处不再打印 `error: ... [E0006]`;失败的运行在
  使其停止的消息中给出 E0006;刷新了索引而遇到下限的运行在最后打印一行 `tip:`,信封中为说明
  `MCPP_INDEX_REQUIRES_NEWER_MCPP`;`mcpp self doctor` 列出当前 mcpp 不满足其下限的索引。
- **Windows 上一次 xlings 调用只作用于 xlings 子进程(#726)。** 此前的 Windows 实现在两处与
  POSIX 不一致:
  - 每次调用把 registry 的 `subos/default/bin` 加到进程 `PATH` 的最前面,并设置进程级的
    `XLINGS_HOME`,调用后不恢复。同一次构建安装过载荷后,ninja 与每个动作都先找到 `xim:llvm`
    注册的 `cl`、`link`、`lib`、`rc` shim,vcpkg 对宿主三元组的编译器检测因此失败。
  - xlings 在 mcpp 的工作目录中运行,从那里向上找到工程的 `.xlings.json` 而进入工程模式,把 mcpp
    工具链与载荷的 shim 写进工程的 SubOS。

  现在 `ScopedInvocationEnv` 在调用期间应用 `XLINGS_HOME`、作用域变量与 `PATH` 前缀并在调用后
  全部恢复;命令以 `cd /d "<home>" &&` 开头,与 POSIX 前缀中的 `cd` 相同。

### 特性

- **条件化的 `dialect_cxxflags`(#717)。** `[target.<selector>.build] dialect_cxxflags` 在命中的
  目标上把参数加入全图的方言参数:标准库 BMI、扫描与每个编译单元。只读取构建的根包;依赖包自己的
  全图键不进入其指纹。
- **MSVC ABI 的 CRT 模型(#718)。** CRT 是目标 ABI 的性质:cl 以 `/MD`、`/MT`,clang++ 以
  `-fms-runtime-lib=dll`、`static` 表达同一模型,并到达编译、std BMI 与链接。MSVC ABI 的默认契约为
  `toolchain-coupled`:动态 CRT,工具集的 `vcruntime140.dll`、`msvcp140.dll` 放到程序旁。
  `cxx_runtime` 与 `linkage` 之外不增加新键;手写的 CRT 参数与模型一致时提示冗余,矛盾时拒绝;
  依赖包 `[build] cxxflags` 中矛盾的 CRT 参数同样拒绝;调试 CRT 参数(`/MDd` 等)总被拒绝。依赖
  的全局缓存键包含 CRT 模型。
- **构建数据库描述规则生成的文件(#724)。** S1 集合的 `ide.generated` 列出生成的文件与目录、
  同一组选择下 `mcpp build` 写入的路径以及生成它的步骤(S1 0.3.0)。命令仍不运行任何 action。
- **统一的下载进度。** 工具链与载荷的安装、索引中的库包、`[xlings]` 载荷、索引刷新、`git` 依赖的
  克隆与沙箱的首次引导由同一个渲染器报告。标准输出不是终端时,每一项只打印开始与结束两行,不含
  回车与擦除序列。索引刷新经 `xlings interface update_packages` 进行,需要 xlings 2026.9.28.1 的
  进度事件才逐步显示。

### 内部

- **`src/build/prepare/` 的阶段函数按其小节拆分(#722)。** 代码逐字移动,不改变语句顺序;七个
  夹具的 `resolution.json`、`build.ninja` 与构建数据库输出与拆分前逐字节相同。该目录下没有超过
  400 行的函数:`.github/tools/check_function_sizes.sh` 以 clang-tidy 的 `readability-function-size`
  在以 LLVM 构建得到的编译数据库上检查,拆分前报告 10 处;CI 中尚无能完整构建 mcpp 的 clang 任务,
  接入见 #729。`mcpp.lock` 与 `resolution.json` 的写入移入 `records.cpp`。
- **xlings 固定版本为 2026.9.28.1。** 该版本的 interface 协议为 1.2:`update_packages` 按阶段发出
  进度事件,interface 能力运行期间写到标准输出的文本不再混入事件流(openxlings/xlings#625)。

### 兼容性

- **成员的编译命令可能改变。** 经 `path` 依赖到达、带 `[package]` 的工作空间根的成员,现在收到
  `[workspace.build]` 与 `[workspace.package]`。
- **Windows 上 LLVM 行的程序改用动态 CRT。** 它们现在导入 `vcruntime140.dll` 等,文件放在程序旁;
  写 `cxx_runtime = "self-contained"` 可恢复静态 CRT。cl 行的编译参数不变,程序旁多出这些 DLL。
- **新增四种拒绝。** 每一种都在消息中给出一行修法:
  - 手写的 CRT 参数与解析出的模型矛盾;
  - 在没有 redistributable 目录的行上显式写 `toolchain-coupled`;
  - 在两个命名空间下都有成员的包名上使用 `-p`;
  - 手写的调试 CRT 参数,以及依赖包中与模型矛盾的 CRT 参数。
- **`-p` 的值同时是一个成员的包名与另一个成员的目录名时,选择前者并警告。** 此前按目录名选择。
- **S1 profile 版本为 0.3.0。** 0.2.0 的消费方忽略新字段。

## [2026.9.27.1] - 2026-09-27

### 缺陷修复(#704、#705、#710、#712 至 #716)

- **宿主构建读取宿主三元组的行(#704)。** 不带 `--target` 的构建此前不读取
  `[target.<宿主三元组>]`,其中的 `cxx_runtime` 没有效果。现在宿主构建应用这一行,与
  `--target <宿主三元组>` 相同,行的查找与拼写无关;`--toolchain` 仍优先于行的 `toolchain`
  (SPEC-004 §4.6)。
- **`xpkg_dir` 回答 xlings 装下的载荷(#712、#716)。** 版本位按 xlings 的版本文法求值,
  `libglvnd@1.7` 回答 `1.7.0.1`。xlings 在 `install_targets` 事件中报告每个请求解析到的载荷,
  mcpp 按地址记录并优先读取。安装记录仍在而载荷已被删除时,联网构建重新安装,离线构建拒绝并
  点名缺失的地址;构建缓存记录读取过的载荷目录,任一目录缺失时快路径不复用缓存。mcpp 以
  xlings 发布的版本选择向量测试同一规则(SPEC-001 §10.1)。
- **宿主工具的工具链由请求方决定一次(#710)。** 顺序为 `--toolchain`、工具包自己的声明(工作
  空间成员先继承根位置的键)、请求方的宿主工具链;结果传给子构建并写入工具库的键。工具包的源树
  摘要跳过带自己 `mcpp.toml` 的子目录,并以 UTF-8 计算路径(#705)。
- **工作空间(#713、#714)。** 成员隐式继承根的 `[xlings.workspace]` 条目与条件行,自己声明的
  同一个包优先。未解析的 `workspace = true` 在根包、`-p` 成员与各类依赖处都被点名拒绝;带
  `[package]` 的工作空间根解析自己的条目。`[build] sources = []` 不再推断库目标。
- **规则只经其声明的扩展名到达(#715)。** 一个规则只在包含它声明的设备源扩展名时进入包的合成
  构建程序;状态行只列出实际生效的规则。

### 规划不构建宿主工具(#707)

`mcpp emit build-database` 不再构建依赖提供的宿主工具。工具库中已有的工具照常使用;没有的工具被
推迟,报告为 note `MCPP_BUILD_DATABASE_HOST_TOOL_DEFERRED`,请求它的构建程序收到该工具将被发布的
路径。它取代 2026.9.26.2 的警告 `MCPP_BUILD_DATABASE_HOST_TOOL_UNBUILT`(SPEC-005 v1.4 R2.5)。
`mcpp build` 不受影响。

### 构建程序与依赖边(#708、#709、#711)

- **action 的 `env` 与 `cwd`(协议 13,#708)。** `mcpp::action::env(name, value)` 与
  `cwd(dir)` 由引擎的 action 包装器应用;`cwd` 按包根解析,声明的输入、输出与 stamp 不随它
  移动;变量值改变时 action 重新运行。两者都未声明的 action 命令行与协议 12 逐字节相同。
- **特性的 `tools`(#709)。** `[features.<f>] tools = ["<bin>"]` 陈述特性需要本包的程序在
  构建机器上运行;启用该特性的消费方得到该工具,与边上写 `tools` 相同。
- **`artifacts` 依赖边(#711)。** `x = { path = "...", artifacts = ["<bin>"] }` 以消费方的
  目标与 profile 构建依赖的程序,输出到消费方的 `bin/`,不链接依赖的代码;action 以
  `${mcpp.artifact:<x>/<bin>}` 引用它;`mcpp pack` 把它放在程序旁(SPEC-004 §10、
  SPEC-007 R6.4)。

### 载荷的打包修订与自包含的 locale(xlings#620、#621)

- 依赖的索引条目的 `revision` 进入依赖完整性判断:修订号不同的已安装依赖按未安装处理。修订号
  大于 0 的运行时载荷进入运行时契约(`revision=<n>`),修订号变化使依赖它的产物重新链接;修订号
  为 0 时契约文本不变(SPEC-001 §10.2)。
- `mcpp pack` 的 bundle-all 形态随 glibc 载荷复制 `lib/locale` 与 `lib/gconv`,启动脚本设置
  `LOCPATH` 与 `GCONV_PATH`(用户已设置时保留用户的值)。

### 兼容性

以下变化对已有工程可见:

- 未解析的 `workspace = true` 此前静默成为空版本依赖,现在在加载时报错并点名条目(#714)。
  修正方法是在工作空间根的 `[workspace.dependencies]` 中声明该包,或在条目上写明版本。
- `[build] sources = []` 不再推断库目标。依赖这一推断的包在 `[targets]` 中声明库目标。
- note 代码 `MCPP_BUILD_DATABASE_HOST_TOOL_UNBUILT` 由 `MCPP_BUILD_DATABASE_HOST_TOOL_DEFERRED`
  取代,不保留旧代码。

### 其他

- 测试:e2e 804 覆盖不属于任何工作空间的路径宿主工具包的工具链选择(#710);e2e 802 固定 gcc
  工具链,使其断言不依赖机器的默认工具链;单元测试 `test_prepare_helpers` 覆盖各阶段共用的纯函数
  (`--features` 请求语法、宏名、git 远端是否本地等)。
- ELF 检查以一次读取载入文件。此前逐字节读入,`mcpp test` 的链接后检查在测试程序较多时耗时
  数十分钟。
- **`src/build/prepare.cppm` 的内部分解。** 原文件 16,105 行,其中函数 `prepare_build` 占 85%。
  它拆为按阶段划分的函数,跨阶段的状态集中在 `PrepareState`(取代原来约 180 个共用一个栈帧的
  局部变量)。主接口 `prepare.cppm` 只保留导出的类型、内联函数与声明;实现位于 `src/build/prepare/` 下的
  实现单元与实现分区 `:state`,各单元只导入自己用到的模块,每个文件不超过 2,500 行,由 CI 检查。
  代码逐段移动,不重排语句;公开接口、导出符号与默认参数不变,七个场景的规划输出与分解前逐字节
  一致。修改一个阶段只重新编译该实现单元:本机修改 P13 中的一处字符串,增量构建 12 s,分解前
  71 s。模块组织受 GCC 16.1 的内部编译器错误约束,见 #721。
- 规范:SPEC-001 v1.5、SPEC-004 v1.8、SPEC-005 v1.4、SPEC-007 v0.3。

## [2026.9.26.2] - 2026-09-26

### 编译数据库:一个配置一个数据库(#699 的报告;#397 C-1、#677 B1)

`compile_commands.json` 此前是一份跨命令、跨工具链合并的文件:删除后的下一次构建不再写回它,
另一个工具写入的条目与上一个工具链的条目都被保留,`directory` 写的是工程根目录而编译器在输出目录
中运行。现在:

- 每个配置一份数据库,位于 `target/<triple>/<fingerprint>/compile_commands.json`,只在本配置之内
  合并,因此 `mcpp test` 之后的 `mcpp build` 保留测试单元的条目。工程根目录的文件是当前配置数据库
  的副本,整体替换、从不合并,内容相同时不写;切换工具链或 profile 就切换整个文件,切回时恢复该
  配置的条目。根目录的符号链接照旧按其指向写入。
- 根文件被删除后,下一次构建从配置数据库恢复它,快路径也是如此,不需要规划。
- 被替换的根文件含有 mcpp 没有写的条目时(条目的 `output` 不在本工程的 `target/` 或 mcpp 主目录
  之下),构建以一条警告说明其数量。
- `directory` 与 S1 的 `work-directory` 是编译器运行的输出目录,与 JSON Compilation Database 格式、
  S1-8-2 以及 CMake、ninja 的写法一致;从 `directory` 重放 GCC 的条目不再在源码树中写出
  `gcm.cache/`。
- 提供模块的单元在 `-c` 之前带上接口语言 flag(clang 为 `-x c++-module`,GCC 为 `-x c++`),
  clangd 因此能处理 `.ixx` 接口;MSVC 的写法待 Windows 实测后再加。
- 导入 `std` 的构建在 `compile_commands.json` 与 `emit --spec compile-commands` 中列出标准库单元
  (S1-12-1),另一个版本的 clangd 因此能自己构建 `std`。S1 文档中标准库单元的 `provides` 指向
  共享 std 缓存中的 BMI,工具链带 `build-id`,版本与构建身份完全一致的读者可以直接复用。
- `mcpp new` 写出的 `.gitignore` 包含 `compile_commands.json`。

### `emit build-database` 按成员规划(#699)

`emit build-database --workspace` 此前在第一个规划失败的成员处停止,已规划成员的集合全部丢失。
现在每个选中的成员独立规划:规划失败的成员不贡献集合,贡献一条 `error` 诊断,`path` 为它的
`mcpp.toml`;至少一个成员规划成功时文档带 `data`,`watch` 也列出失败成员的 `mcpp.toml` 与
`build.mcpp`;有任何错误时退出码为 1。在 `emit` 下,构建失败的宿主工具是警告
`MCPP_BUILD_DATABASE_HOST_TOOL_UNBUILT`,规划继续,构建程序得到该工具将被发布的路径;构建程序失败
的包不带该程序的指令地被描述,并得到一条 `MCPP_BUILD_DATABASE_PROGRAM_FAILED` 错误,`path` 为它的
`build.mcpp`。`mcpp build` 的行为不变。带错误诊断的 `data` 是 S2 0.3.0 的部分回答
(Sunrisepeak/mcpp-language-server#25)。

### 构建程序:`runtime_search_dir`、`prepare` 角色与 stamp 规则(#701、#702)

- `mcpp::runtime_search_dir(dir)`(`mcpp:runtime-search-dir=`,协议 12)是 `[runtime]
  runtime_search_dirs` 的构建程序形态,并入同一个字段:ELF 与 Mach-O 的运行路径、`mcpp run` 的加载
  路径、`mcpp pack` 的闭包搜索与运行时校验都照常读取它,依赖的声明到达消费方的可执行文件。目录在
  构建程序运行时不必存在。保留字段 `[runtime] library_dirs` 不获得指令。
- 新角色 `prepare` 用于文件名在构建程序运行时未知的施工(安装一个前缀、解开一个 SDK):命令填充
  用 `a.output_dir(dir)` 声明的目录,引擎写 stamp。命令成功而目录不存在或除 stamp 外不含文件时,
  这条边失败并点名目录。声明包的每条编译边与计划中的每条链接边等待它,构建输出以 `PREPARE`
  标注。构建程序的重新运行依据落在某个 `prepare` 目录内时,构建给出警告。
- 角色以常量书写:`mcpp::roles::{source, check, object, artifact, prepare}`。引擎拒绝这五个之外的
  角色字符串并列出它们;此前未知的字符串被静默读作 `source`。
- `check` 与 `prepare` 的命令成功后,引擎创建缺失的 stamp,并把已存在的 stamp 更新到当前时间;
  此前已存在的 stamp 不被更新,一个输入改变一次之后,该 action 在此后每次构建中都会重新运行。

### Windows 程序的 DLL 在链接后放到程序旁

PE 映像没有运行路径,运行时搜索目录中的 DLL 此前只服务于 `mcpp run` 与 `mcpp pack`,从构建目录直接
启动的程序找不到它。现在计划中带运行时搜索目录的 PE 程序在链接后多一条边 `mcpp place-dlls`:按
`mcpp pack` 的闭包求解与系统规则,把程序直接或间接导入、且在这些目录中解析到的 DLL 放到程序旁,
字节不同时才写;DLL 在其目录中被替换(包括被 `prepare` action 替换)后,同一次构建会再次放置它。
部署到程序旁的 DLL 从链接边的隐式输入改为 order-only 输入,DLL 变化不再使程序重新链接。

### 链接 flag 按词读取(#703)

`[build] ldflags`、`mcpp::link_flag` 与依赖传播的链接 flag 此前只为 ninja 转义,Linux 与 macOS 的
`sh` 展开其中的 `$ORIGIN`,程序的运行路径因此含有 `/../lib`,即宿主的 `/lib`。SPEC-004 §8 的词读法
现在同样适用于链接 flag:每个词原样到达链接器;依赖的链接 flag 按词传播;`link_search`、`link_lib`、
`link_script` 由路径构成的值是一个词,含空格的目录不再被拆开。为 shell 或 ninja 手工转义的写法
(`\$ORIGIN`、`'$$ORIGIN'`)现在按写法读取,首次规划以 `build/flag-words` 指出这样的元素;
索引中没有这样的写法。

### 构建插件规范 SPEC-007

新增 `docs/specs/build-plugins.md`(草案 0.2):插件的配置、施工与校验各用一种机制,环境不完整时
警告而不失败,配置不依赖施工结果,运行时库以 `runtime_search_dir` 声明,构建期的网络访问在离线
构建中不发生。mcpp 只提供通用机制,某一个工具的知识只属于它的插件。

### 兼容性

- 构建程序缓存的 epoch 升到 3,升级后每个构建程序重新运行一次。
- 构建程序协议升到 12;使用新指令、新角色或角色常量的构建程序在旧引擎上编译失败并指出名字。

## [2026.9.26.1] - 2026-09-26

### 路径与文本统一为 UTF-8(#693)

mcpp 此前在 Windows 上以进程 ANSI 代码页持有路径,而它写出的 `compile_commands.json` 只能容纳
UTF-8。于是工程目录或 mcpp 主目录只要含非 ASCII 字符,每次构建都以
`internal: unhandled exception: [json.exception.type_error.316]` 失败,系统代码页能拼出的名字也
不例外(代码页 936 上的中文目录名、代码页 1252 上的 `café`);代码页拼不出的名字则以窄化异常失败。
Linux 上名字不是 UTF-8 的目录以同样的 JSON 异常失败。现在 mcpp 在所有平台上以 UTF-8 持有文本:

- `mcpp.exe` 以应用程序清单声明 UTF-8 代码页(`res/mcpp.rc`),在 Windows 10 1903 及以后的版本上
  它与 Windows 交换的窄字符串都是 UTF-8。`build.mcpp` 链接同一份清单;作为 host tool 构建的程序
  默认也带它,除非其目标写 `windows_code_page = "legacy"` 或包自己嵌入了清单。
- 新的目标键 `windows_code_page`(`"utf-8"` 或 `"legacy"`)为工程自己的可执行文件声明代码页;
  不写时保持系统代码页。
- 路径没有 UTF-8 拼法的工程目录与 `MCPP_HOME` 在构建之前被拒绝,消息以转义拼出该路径并给出
  本机的原因;工程内部这样的文件名被跳过并按目录汇报一次;文本不是 UTF-8 的 `build.mcpp` 指令
  按键名被拒绝。`compile_commands.json` 的序列化失败报告为该文件的失败,不再成为内部异常。
- `build.ninja` 含非 ASCII 字节时,mcpp 以 `ninja -t wincodepage` 核对 Ninja 读取它的编码,
  不是 UTF-8 就拒绝并点名该 Ninja。`cl.exe`、`link.exe`、`lib.exe` 只在响应文件以字节顺序标记开头时
  按 UTF-8 读取它(在 windows-latest 上实测),msvc 方言的响应文件因此以字节顺序标记开头。
- 在忽略清单的 Windows(早于 1903)上,受影响路径的诊断会写出进程所在的 ANSI 代码页。
- Windows CI 新增回归任务:llvm、MSVC、MinGW 三行分别在 ASCII、`café` 与中文目录中构建并运行,
  并核对 `build.ninja` 与 `compile_commands.json` 中该目录名的 UTF-8 字节。

报告中的静默 `0xC0000409` 来自 xlings 的 shim:它在代码页之外的工作目录中启动时抛出未捕获的异常。
xlings 2026.9.26.2 声明同样的 UTF-8 代码页并在 `main` 中设异常边界,mcpp 内置的 xlings 版本随之更新。

### `c_standard` 作用于声明它的包(#695)

`[build] c_standard` 此前写在文件级 `$cflags` 上,图中每个 C 编译单元都读它:根包的值到达每个依赖,
依赖自己的声明被解析、被哈希进缓存键,却没有被施加。现在每个包的 C 单元以该包自己的标准编译,
未声明的包以 `c11` 编译,C++ 单元不接收 C 标准。`cl.exe` 以其默认模式编译 C,构建会用一行列出
声明未被施加的包。`#690` 设计记录 §3.1 中把 `c_standard` 列为「只读根包」的一行已附更正说明。

### 链接图提供的 C 库时不搜索宿主目录(#696)

C 库来自依赖图的链接此前没有 `--sysroot`,clang 会从宿主推导 `/usr/lib` 等库目录:
`x86_64-linux-musl` 上的 `-lm` 把宿主 glibc 的目标文件静默链接进 musl 镜像,`aarch64-linux-musl`
上则以一条不相干的报错失败。现在由 clang 链接的 ELF 目标带上指向构建目录内空目录的 `--sysroot`;
密封检查拒绝指向工具链存储、构建目录与图中各包之外目录的 `-L`(`[build] allow_host_libs = true`
取消这一拒绝)。图中无人应答的 `-l` 以链接器自己的消息失败,mcpp 另附说明;缺失的名字全属于 musl 以
`libc.a` 应答的八个名字时,说明会点名带有这八个空归档的 openkal-musl 0.19.2。

### musl 目标按声明的优化级别编译(#694)

引擎此前在 `*-linux-musl` 上把每个非零优化级别替换为 `-Og`(一个 musl-gcc 15.1.0 内部编译器错误的
变通,也作用于 clang 与 mcpp 自己的 Linux 发布二进制),而 `Finished` 一行按声明的级别报告
`optimized`。该分支已删除:编译与报告读取同一个值(`realised_opt_level`),空级别即 `0`。
原先的触发条件在任何可得的输入上都不再复现。

## [2026.9.25.1] - 2026-09-25

### 工作空间成员在每种位置上以相同方式编译(#690)

`[workspace.build]` 的继承此前在把清单固定进构建图的那一步执行,晚于 `defines` 的展开。
作为兄弟成员 `path` 依赖被编译的成员因此收不到工作空间的 `defines`(#690 报告的情形),
而被命令选中的根成员收到两份工作空间的 `cflags`、`cxxflags` 与 `ldflags`。现在成员在自己的
加载处继承,顺序与根包相同:先继承,再合并条件节,最后展开 `defines`;固定进构建图的一步只读取
结果,遇到未展开的 `defines` 时报告内部错误。

同一处还补上了两件同形的缺口:

- 作为依赖出现的成员解析自己的 `x.workspace = true` 条目。此前该条目以既无版本也无路径的形式
  进入解析,报出的是「no readable index entry」。
- 通过 `git` 引用的、托管在 git 上的工作空间的成员,除 `[workspace.package]` 外,也继承所在仓库
  的 `[workspace.build]` 与 `[workspace.dependencies]`,相对路径以仓库根为锚点。同一个提交在它
  自己的检出中与在使用方的依赖图中以相同方式编译。
- 索引描述符以 `mcpp = "<子目录>/mcpp.toml"` 指向归档内的成员时,该成员以同样方式取得归档中的
  工作空间;在归档内查找工作空间根不越出该版本的安装根。本机已安装的 22 个带工作空间根的索引包
  都没有声明可继承的表,这一变化不改变任何现有包。

`[workspace.build] ios_deployment_target` 此前被解析、被继承,却被已知键检查拒绝;可继承键现在
只在一张表里陈述,解析、已知键检查与报错文本都取自这张表。

### `defines` 按宏名构成集合

`defines` 的条目按包接收它们的顺序合并:`[workspace.build]`、包自己的 `[build]`、命中的
`[target.<selector>.build]`。同一宏名的后一个条目在原位替换前一个,条目 `!NAME` 移除该宏名,
每个宏名只以一个 `-D` 词到达编译器。成员因此可以覆盖或移除继承来的宏,而不再产生重定义诊断
(`-Werror` 下是错误)。`defines` 条目同样取代同一个包的 `cflags`、`cxxflags` 中同名的 `-D` 词。
更早的 mcpp 会把 `!NAME` 作为 `-D!NAME` 交给编译器,使用它的包需要 mcpp 2026.9.25.1 或更新版本。

### 使用方的头文件目录不再进入依赖

根包的 `include_dirs` 与 `include_dirs_after`(包括 `private_include_dirs`)此前被写进
`build.ninja` 的文件级编译标志,图中每个编译单元都读到它们:根包目录中与系统头或依赖头同名的
文件会在依赖内部遮蔽它们。依赖缓存键不含这些目录,于是按一个工程的根包头文件编译出的依赖对象
会被另一个无关工程取用(实测:`compat.cjson` 的 `cJSON_Compare(1.0, 1.2)` 在未写任何头文件的
工程中答 1)。现在每个编译单元只收到自己的包的目录,以及它的依赖公开的目录;根包自己的编译单元
中每个目录只出现一次。

**行为变化。** 依赖若曾依靠使用方的头文件目录才能编译,现在报告缺少头文件;mcpp 在编译器报错
之后指出该头文件所在的使用方目录。依赖需要通过自己的 `include_dirs` 或它的某个依赖找到头文件。
依赖缓存的 epoch 由 3 升为 4,升级后首次构建重建一次依赖缓存,不需要任何操作。

### 作为 host tool 构建的依赖只合并一次条件节

依赖的 `[target.<selector>.build]` 条件节先按使用方的目标合并,host tool 子构建此前拿到的正是合并后的
清单,又按宿主合并一次,同时命中两者的条目因此到达工具两次。实测:条件节中的 `-include once.h`
(无 include guard)让单独构建正常的包作为工具时报重定义错误,2026.9.24.1 同样如此。清单现在记录
第一次合并之前的状态,子构建从该状态按宿主合并。

### 成员清单只有一种读法

`mcpp publish`、`mcpp pack`、`mcpp emit xpkg`、`mcpp toolchain list`、`mcpp emit sbom`、`mcpp index list`/`update`、
`mcpp update` 的索引刷新、快路径的身份判定与测试发现,此前直接读取成员目录中的原始清单:省略
`version` 的成员被拒绝,未写 `[toolchain]` 的成员在 `toolchain list` 中显示全局默认工具链,而同一
目录下的 `mcpp build` 用的是工作空间的工具链。现在它们与 `prepare_build` 经同一个函数读取继承后的
清单。

### 工作空间成员的发布形态自包含

在成员目录中执行 `mcpp publish` 或 `mcpp emit xpkg` 时,归档只包含成员自己的目录,此前其中的
`mcpp.toml` 原样照搬:继承的 `version`、`[build]` 标志不在其中,兄弟成员之间的 `path` 依赖原样保留
而使用方无法解析,描述符的 `deps` 静默略去这些依赖。现在发布的清单是归一化后的:继承来的值被写出,
`x.workspace = true` 条目取得解析后的来源,兄弟依赖以版本依赖发布,原清单以 `mcpp.toml.orig` 保留,
归一化后的文件同时写到 `target/dist/<name>-<version>.mcpp.toml`。归档由 git 对象按提交日期构建,
两次运行逐字节相同。不带 `version` 的兄弟 `path` 依赖、包外非成员的 `path` 依赖、位于成员目录之外的
继承头文件目录会被拒绝,报错给出应写的内容。不是工作空间成员的包与此前一样原样归档。
归一化后的清单只使用 2026.9.24.1 已接受的键,实测该版本的客户端可以构建它。

### xlings 2026.9.20.1

内置的 xlings 由 2026.9.16.1 升为 2026.9.20.1(openxlings/xlings#610):项目 subos 中执行的命令
不再从项目的 subos 读取全局工作空间并据此删除全局 shim;下载失败的安装不再报告 `installed`。

### 测试基础设施

e2e 辅助脚本 `_inherit_toolchain.sh` 改为按版本链接开发者的载荷。此前它链接整个包目录,测试
新装的版本穿过链接写进开发者的 `~/.mcpp`,链接脚本指向测试结束后即被删除的临时目录(#293 的
第二种形态;实测 `31_transitive_deps.sh` 写出了这样的 `xim-x-glibc/2.44.3`)。

## [2026.9.24.1] - 2026-09-24

### MSVC ABI 上的 toolset:只选一次,可以指定,记录在案

clang 以 `*-windows-msvc` 为目标时,编译所针对的 MSVC 环境(STL、CRT、Windows SDK)由两个互不相关的
选择器决定:clang 驱动自己探测头文件与库(`VCToolsInstallDir`、`PATH`、最新实例的默认 toolset,
`%INCLUDE%` 存在时整体采用它),mcpp 另行按 `VSINSTALLDIR`、`vswhere -latest`、目录名最大者定位
`std.ixx`。机器上装有多个 toolset 时,两者可能指向不同的 toolset;项目无法指定用哪一个;选择结果
既不进缓存键,也不出现在任何记录里。

现在 MSVC toolset 是这一行的 sysroot,由 `[target.<triple>].sysroot` 指定,prepare 解析一次:

```toml
[toolchain]
windows = "llvm@22.1.8"

[target.x86_64-windows-msvc]
sysroot = "msvc@14.44.35207"     # 或 "msvc@system"(默认),或 "xim:msvc@14.44.35207"
```

结果以 `-Xmicrosoft-visualc-tools-root`、`-Xmicrosoft-windows-sdk-root`、
`-Xmicrosoft-windows-sdk-version` 传给编译、链接与 `std` 模块预编译(这几个是 clang-cl
`/vctoolsdir` 等选项的别名;带上它们后,clang 不再读 `VCToolsInstallDir` 与 `%INCLUDE%`),
`std.ixx` 取自同一个 toolset。构建打印一行 `Resolved sysroot msvc@system → MSVC <版本> (...)`,
`resolution.json` 新增 `msvc_toolset` 与 `windows_sdk`,toolset 目录与 SDK 版本进入缓存键,
SDK 版本也成为这一行的运行时身份 `ucrt@<版本>`。

写法在 cl.exe 行与 clang 行上相同:

| 写法 | 含义 |
|---|---|
| `msvc@system` | 本机默认:`VCToolsInstallDir` → `VSINSTALLDIR` 实例的默认 toolset → `PATH` 上的 `cl.exe` → 带 C++ 组件的最新实例的默认 toolset |
| `msvc@<toolset>` | 本机已装的同版本 toolset 优先(所有实例中查找),没有时安装载荷;环境变量不参与,被忽略时打印说明 |
| `xim:msvc@<toolset>` | 只用载荷,SDK 随载荷固定 |

`xim:` 是唯一的工具链命名空间。gcc、llvm 的工具链总来自载荷,`xim:gcc@16.1.0` 与 `gcc@16.1.0` 等价,
这一点与过去相同;过去任何 `<ns>:` 前缀都被静默剥掉,现在其他命名空间在读取处被拒绝。`xim:msvc@system`
不是一种写法,同样在读取处被拒绝(过去它在更晚的阶段失败,Linux 上报的是「只在 Windows 宿主可用」)。

**行为变化。** `msvc@<toolset>` 过去一律使用载荷;现在机器上有同版本时直接用机器的那一份,SDK
随之取机器上的。需要载荷(连同它的 SDK)的项目改写为 `xim:msvc@<toolset>`。cl.exe 行的
`msvc@system` 改为取实例的默认 toolset(`Microsoft.VCToolsVersion.default.txt`)而不是目录名最大者,
并开始读取 `VCToolsInstallDir`;某个 toolset 缺少 `std.ixx` 时,不再借用另一个 toolset 的。
cl.exe 行上指向另一个 toolset 的 `sysroot` 被拒绝。`mcpp toolchain list` 在 Windows 上列出
本机已装的 toolset。

**旧引擎读新写法。** 在 Windows runner 上用 2026.9.21.3 实测:MSVC 行上的 `sysroot = "msvc@system"`
与 `"msvc@<toolset>"` 让整份清单被拒(「is not an xpkg reference」);`"xim:msvc@<toolset>"` 被接受
而不生效:不安装任何东西,clang 针对机器上的 toolset 编译,构建输出却把这个值列为 c-abi 层。
依赖所写 toolset 的项目应把 mcpp 固定在 2026.9.24.1 或更高。

### `macos_deployment_target` 按目标生效,不再按宿主(#685)

在 Linux 或 Windows 宿主上 `mcpp build --target aarch64-macos`,产物的 `LC_BUILD_VERSION minos` 恒为
14.0:`[build] macos_deployment_target` 与 `MACOSX_DEPLOYMENT_TARGET` 都被忽略,改了值也不重建。
解析函数只在 `#if defined(__APPLE__)` 下读这两个输入,其他宿主上返回空,三元组于是回落到内置的
`14.0`;指纹也只在宿主是 macOS 时折入这个值;平台事实 `macos.deployment-target` 同样为空,包里
针对它的版本要求在这种构建里不被检查。反方向同理:macOS 宿主交叉到非 Apple 目标时,编译命令里
仍带 `-mmacosx-version-min`。

现在解析(env > manifest > 14.0)与宿主无关,是否适用由构建的目标决定:三元组、指纹、平台事实、
`-mmacosx-version-min` 与 std 模块预编译都按目标判定;build.mcpp 的宿主编译按它自己的目标(即宿主)
判定。macOS 宿主构建 macOS 目标时输出不变。判据是 `tests/e2e/746_…`:在 Linux 宿主上用
`[target.aarch64-macos] toolchain = "llvm@…"` 走 `--configure-only`,不需要 macOS SDK,断言
`--target=arm64-apple-macos11.0`、改值后指纹变化、env 优先于 manifest;把修复撤回,三条全红。

### `mcpp self doctor` 报告 gcc 载荷里冻结的 fixincludes 头(#687)

gcc 13.3.0、15.1.0(以及 11.5.0)的 x86_64-linux-gnu 载荷在 `include-fixed/` 里带着构建机上 glibc
头的 fixincludes 副本(`pthread.h` 等)。它们在搜索顺序上排在构建所用的 glibc 2.44 之前,于是
`<mutex>`、`<memory>` 编译失败。索引里本有一段安装时删除它们的清理代码,但单引号嵌套让 grep 搜索的是
当前目录而不是载荷,从未生效;配方的修正在 openxlings/xim-pkgindex#870,新安装会被清理。

已安装的载荷不会因为索引更新而重新清理。doctor 新增一项检查:列出每个 gcc 载荷里带
`auto-edited by fixincludes` 横幅的文件、横幅里的源路径,以及重装命令
(`mcpp index update`,然后 `mcpp toolchain remove gcc@<v>` 与 `mcpp toolchain install gcc@<v>`)。
这是警告,不是失败。

### SPEC-006:工具链管理(草案)

`docs/specs/toolchain-management.md`:身份与写法、来源与选择、载荷契约、构建、验收与发布顺序,
每条标注实现状态。载荷契约与验收(载荷 lint、编译器 × C 库兼容矩阵、准入门进 CI)计划与下一批
LLVM 工具链一同实现。

## [2026.9.21.3] - 2026-09-21

### `mcpp test --no-run`:为一个跑不了的目标构建测试,并把这当成答案

一个本机既不能执行、也没有 runner 可达的目标,会让每个测试停在 `not run`,命令退出 2。
这是对「这些测试通过吗」的正确回答——mcpp 没有查明。但 **2 同样是 runner 坏掉时的
退出码**,于是一个只想要「构建」的调用方无法区分这两者,只能退回去用 `mcpp build`。

而 `mcpp build` 构建的是**包**。对一个源码只在 `tests/` 下的包,它一行都不编译。
实测 mcpp-index 的 `archive` 成员(源码是 `tests/` 下两个文件):

```
$ mcpp build --target aarch64-macos      # 退出 0
   Compiling compat.lz4 / compat.xz / compat.zlib / compat.zstd ...
$ find target -name '*compression*' -o -name '*versions*'
   (只有 musl 的 versionsort.o)
```

退出 0,编译了这个成员的**依赖**,而**该成员自己的代码一行都没有编过**。一个读这个
退出码的兼容性测量,会把它记成「这个成员在 macOS 上构建通过」。

`--no-run` 让那个更窄的断言有了自己的答案:被选中的每个测试都为该目标编译并链接,
没有任何一个被执行,结果也这么写:

```
test result ok. 0 passed; 0 failed; 2 built, not run
```

`built` 与 `not_run` 分开计数,机器接口也一样(`docs/50`):`not_run` 是「试过而做不到,
问题悬着,退出 2」,`built` 是「被要求不要执行,构建就是问题的全部,退出 0」。编译不过
的测试仍然是失败。`--no-run` 与 `--no-runner` 同时给出会被拒绝——两个名字只差一个字符
而含义相反,不存在应当优先的那一个读法。

判据是 `tests/e2e/745_no_run_builds_the_tests_and_says_so.sh`,四条腿。其中 runner 用的是
一个**不存在的程序名**:用一个执行不了的目标会让这个测试需要交叉工具链和特定宿主,而
一个找不到的 runner 在每台宿主上、对本机目标、不装任何东西,就能造出同一个局面。

### `builtins = "iso"` 发的那个 token 是静默空操作,已换成 `-fno-builtin`

`[c-abi] builtins = "iso"` 声明 C 库只提供 ISO 函数、没有厂商扩展。Apple 目标上
clang 的循环惯用法识别会把常量模式填充改写成 `memset_pattern16` 调用——那是一个
Apple libc 扩展,这样的库没有它。此前这里发的是 `-fno-builtin-memset_pattern16`。
在一份真实的 `build.ninja` 编译命令上做 A/B,只改这一个 flag:

| flag | `memset_pattern16` 引用数 |
|---|---|
| 照原样(flag 在) | 1 |
| flag **删掉** | 1 |
| `-fno-builtin` | 0 |
| `-mllvm -disable-loop-idiom-memset` | 0 |

**而它报不出自己什么都没做。** clang 静默接受 `-fno-builtin-totally_not_a_function`:
`-fno-builtin-X` 这一族按 clang 的 builtin 表校验,而 `memset_pattern16` 是 LLVM
TargetLibraryInfo 的 libfunc,不在那张表里;发出调用的是 LoopIdiomRecognize,它查
TLI,按函数名的属性到不了它。

不选 `-mllvm` 的理由是它传的是 LLVM 内部选项,不是受支持的接口,改名或删除之后这套
机制会再次静默失效——那正是这次要修的缺陷本身。代价是量出来的:在暴露此事的那个翻译
单元(libarchive 的 7zip reader,`-O2`,aarch64-macos)上,目标文件从 38200 涨到
38888 字节,1.8%,因为 `-fno-builtin` 同时撤走了 C 库确实提供的那些 ISO 函数。这比
`builtins = "iso"` 声明的范围宽,而它宽在安全的方向:代码生成器不合成的调用不会变成
链接错误。

**这个空操作能活下来,是因为它没有判据。** `cenv` 的探针用 `-dM` dump 校验自己发的
token,而代码生成阶段的性质在预处理器 dump 里不可见。判据现在在
`.github/workflows/openkal-cross.yml`,三条腿,跑在三台宿主上:

| 腿 | 内容 | 判据 |
|---|---|---|
| 1 | 不带任何 flag 编译探针 | 符号**必须出现**——否则探针已经触发不了惯用法,腿 2、3 什么都没测 |
| 2 | `-fno-builtin-memset_pattern16` | 符号**仍必须出现**(钉住这个缺陷;若哪天红了,说明 clang 认了窄拼法,`cenv` 可以改回去把这 1.8% 拿回来) |
| 3 | mcpp 为 `aarch64-macos` 走 openkal 栈构建同一份源码 | 目标文件里**零引用** |

腿 3 的对照:换回旧 token,同一个工程链接失败于
`ld64.lld: error: undefined symbol: memset_pattern16`。

### 更正:那个「四个成员」是二,而分组用错了依据

2026.9.21.2 的条目、`cenv.cppm` 与 `predefines.cppm` 的注释、`docs/21` 与 `docs/22`
都写着「借来的 `__CYGWIN__` 代价是四个成员:archive、sqlite3、mimalloc、c-ares」。
**撤销之后的重测把这个数目否掉了。**

| 成员 | 记的真因 | 实测真因 | 撤销后 |
|---|---|---|---|
| `archive`(经 xz) | `__CYGWIN__` | **对** | **清了** |
| `sqlite3` | `__CYGWIN__` | **对** | **清了** |
| `c-ares` | `__CYGWIN__` | **错**:`#ifdef HAVE_WINDOWS_H`,而那个宏由 mcpp-index 自己的配方在 windows 分支 `#define` | 仍红 |
| `mimalloc` | `__CYGWIN__` | **错**:已经不走到任何头文件——`error in backend: Target OS doesn't support __builtin_thread_pointer() yet` | 仍红 |

**四个是按「诊断」分的组,不是按「真因」。** 四个都停在 `windows.h`(mimalloc 当时如此),
于是被记成同一类。**按诊断分组不是按真因分组**,这样数出来的数目会高估一次撤销能修掉多少。

这条更正本身来自判据:重测把总失败从 10 降到 5、**新增失败为零**,而「`windows.h` 组 4→0」
这半条没有达成——是 4→2。**一个达成了一半的判据,比一个没写的判据更有价值:它指出了
分母是错的。**

### `mimalloc` 暴露出替身三元组的一个代价,与宏无关

```
fatal error: error in backend: Target OS doesn't support __builtin_thread_pointer() yet.
```

`presents = "posix"` 在 Windows 上实现成 `--target=x86_64-pc-cygwin`。LLVM 没有为那个
OS 实现 `__builtin_thread_pointer()`,而 mimalloc 用它取线程局部堆指针。**这是替身
三元组的第一个被测量到的、超出宏名之外的代价**;先前关于这次替换的记录只讨论了预处理器
看到什么。


## [2026.9.21.2] - 2026-09-21

### 引擎拥有的宏改为全大写

`__mcpp_target_<os>__` 成为 `__MCPP_TARGET_<OS>__`,`__openkal__` 成为 `__OPENKAL__`。
拼法仍取自三元组自己的 `os` 字段,只是转为大写,引擎依旧不认识任何操作系统名。

**业界的约定是按「名字是什么」分的,不是按谁写的分。** 厂商名与产品名用大写
(`__APPLE__`、`_WIN32`、`__MINGW32__`、`__GNUC__`),系统种类名用小写(`__linux__`、
`__unix__`、`__gnu_linux__`)。mcpp **拥有**的每一行都属于第一类:它命名的是 mcpp,或者
是 openkal。「是哪一种系统」由 `__linux__` 那一族回答,而那一族是 mcpp **供给**而非拥有
的,所以它们保持小写。

小写拼法在 2026.9.21.1 发布过一版,产生它的推理是:这些名字在真实守卫里与 `__linux__`
并排出现,跟它一致看起来就像一致性。**那是把「相邻」当成了「同类」。** `__APPLE__` 出现
在同样那些守卫里却是大写,因为它属于某个人。

**`__MCPP_` 是前缀而不是规则的全部。** `__OPENKAL__` 同样是 mcpp 拥有的,但它命名的是
*openkal* 而不是 mcpp。`test_predefines.cpp` 里那条断言因此改为检查**拼法约定**(大写、
`__` 包裹),而不再检查前缀——按前缀断言会把 `__OPENKAL__` 判成违规,而它不是。

### 撤销一个宏的判据是一次数读者的测量

这张表里的一条是**已发布的接口**,而撤销一条是**静默**的:一个 `#if` 选了另一条分支,
照常编译。构建工具手里没有任何机制能让它变响。所以撤销不由**读**来决定,而由**一次枚举
读者的测量**来决定,数出多少就决定要走几步。

| 撤销的名字 | 数出的读者 | 步数 |
|---|---|---|
| `__CYGWIN__` | 四个第三方成员,外加本生态**安装出去**的两个头里的六处 | 三步 |
| `__mcpp_target_<os>__`、`__openkal__` | 零 | 一步 |

第二行的分母是全生态每一个仓库,逐文件类型扫过:没有一个源文件、没有一份清单读它们,
出现的地方只有引擎自己的发出处、它的测试与散文。两个名字都是在这里发明的,所以不可能有
上游代码握着它们;暴露窗口 `__openkal__` 是三天,目标宏是一个发布。**两次之间规则没变,
变的是数目。**

新增判据 `EveryTargetInTheRegistryYieldsAValidIdentifier`:分母取自目标注册表本身而不是
测试旁边写死的一张名单,逐行解析并断言发出的宏是合法标识符——拼法既然取自 `os` 字段,一个
带点或带版本后缀的 `os` 就会产出编不过的宏,而失败会落在用户的构建里而不是这里。

### `__CYGWIN__` 撤销完成(三仓序列的最后一步)

Windows 上 `presents = "posix"` 的实现现在在编译行加 `-U__CYGWIN__` / `-U__CYGWIN32__`。
`--target=x86_64-pc-cygwin` 本身保留——它供给 `__unix__` 并压掉 `_WIN32`,那正是「呈现
POSIX」的含义;不需要的只是那个**借来的名字**。

30 成员测量判定这个名字的代价是四个成员(`archive`、`sqlite3`、`mimalloc`、`c-ares` 各自
停在 `#include <windows.h>`,经由 `#if defined(_WIN32) || defined(__CYGWIN__)`)。上游用
它表达「Win32 可用」,mimalloc 把这句话写在守卫自己的注释里。

**序列按仓库排序,而这个次序就是安全性论证本身:**

1. 2026.9.21.1 在借来的名字旁边加上 mcpp 自己的名字;2026.9.21.2 趁它还没有消费者时改成
   大写。每一步都是纯增量。
2. `openkal-musl@0.19.0` 与 `openkal-llvm-runtime@0.14.0` 改读新名字,并保留
   `|| defined(__CYGWIN__)`,于是在本次改动两侧的引擎上都能构建。**先于第三步发布。**
3. 本版停止定义借来的名字。

先做第三步——本分支的一个更早修订就这么做过——会让**已发布**的那两个安装头全部落进各自的
`#else`。libunwind 的 `static_assert` 会响亮地红;`setjmp.h` 那一处不会,它自己的注释写着
「a mismatch nothing reports until the record overruns」。

**残余窗口被点名而不是被说没有。** 把 `openkal-musl` **精确**钉在 0.18.0 或更早、同时把
引擎升过本版的工程,会拿到那个静默的 `#else`。在本版之前把索引的 `latest` 移到 0.19.0,
是把窗口压到「精确钉」的办法;这里没有任何机制能把它关掉,因为引擎无从知道一个包安装出去
的头读了哪些宏。

### 一条没人回答的 requirement 会说出来

一共三种情形、其中两种能构建:提供方陈述了 `provides-interfaces` 且包含该需求(构建);
陈述了但不包含(拒绝);**什么都没陈述(构建,而在这行提示之前是静默的)**。第三种是有意的
——`provides-interfaces` 晚于那些实现出现,一个还没采纳它的图必须照常构建——但它让
**「是」与「没问成」同读数**。

```
        note kernel-abi interfaces: fakekernel@0.1.0 states none, 2 requirements unchecked
```

提示**点名解析出的那个实现**:一个只被告知「有东西没检查」的读者无法据此行动。提供方确实
陈述了列表时这行不出现——`tests/e2e/743` 双向断言,新增的第四条腿正是为此:没有它,第三条腿
在一个无条件打印这行的引擎上同样会绿,那样就什么都没测到。

### 自举钉

`.xlings.json` 的 workspace pin 从 2026.9.20.1 走到 2026.9.21.1。


## [2026.9.21.1] - 2026-09-21

### 引擎定义的宏成为一份规范,而规范就是那个模块

`src/toolchain/predefines.cppm` 同时是契约与实现:契约是模块里的数据(`kContract`),
发出是它旁边的函数(`define_tokens`),`tests/unit/test_predefines.cpp` **双向**断言两者
一致——发出去却不在表里、或在表里却没人发,都让构建变红。规范与实现分处两地就会漂移,
这一点本轮已经在理由令牌表上付过一次学费。

**`__mcpp_target_<os>__`,覆盖所有平台而不只是 Windows。** 拼法取自三元组自己的 `os`
字段,**引擎不认识任何操作系统名**——三元组解析器新增一个目标,它的宏随之存在。实测:
`x86_64-linux-gnu` → `__mcpp_target_linux__`;`x86_64-windows-gnu` →
`__mcpp_target_windows__`;`riscv64-none-elf` → `__mcpp_target_none__`。

**总是定义,不只在有东西被压掉时。** 条件式发出会让缺席含义不唯一:「不是 Windows」与
「是 Windows 但没有东西压掉它的宏」会读成同一件事。

**命名:小写,`__mcpp_` 前缀。** 业界并存两套约定——厂商与产品名大写(`__APPLE__`、
`_WIN32`),系统种类名小写(`__linux__`、`__unix__`)——这些命名的是目标种类,在真实守卫里
与第二族并排。`__mcpp_` 前缀承重:**一个 mcpp 拥有的名字,语义由 mcpp 自己定。**
`__openkal__` 收进同一份契约;`__unix__` 列在表里但标注「供给而非拥有」,保持标准拼法。

### mcpp 为「这个目标是 Windows」给出自己的名字

`presents = "posix"` 在 Windows 上实现成 Cygwin 形状的目标,有意压掉 `_WIN32`——那正是
「呈现 POSIX」的含义。但 **ABI 并没有跟着环境一起变**:调用约定仍是 Win64,寄存器保存区
仍按它的大小。生态里有两个**已安装的**头按这个事实定尺寸——openkal-musl 的
`bits/setjmp.h` 定 `jmp_buf`,openkal-llvm-runtime 的 `__libunwind_config.h` 定
`unw_context_t`。已安装的头会被**应用程序自己的编译**读到,所以两者都用不了包私有的 define。

本版发 `-D__mcpp_target_windows__`。它是 mcpp 自己的名字,语义由 mcpp 自己定;只在这次
替换下发出,普通 Windows 构建仍有 `_WIN64`。

**`__CYGWIN__` 仍然定义着,这是次序不是结论。** 30 成员测量已判定这个借来的名字代价是
四个成员(`archive`、`sqlite3`、`mimalloc`、`c-ares` 各自停在 `#include <windows.h>`,
经由 `#if defined(_WIN32) || defined(__CYGWIN__)`);上游用它表达「Win32 可用」,
mimalloc 把这句话写在守卫自己的注释里。**一个借来的名字,语义由借出方的历史决定。**

**撤掉它试过了,被跨仓库交叉验证挡下。** 上面那两个头正是因为没有别的 target-wide 名字
才读它;撤掉后 libunwind 的 `static_assert` 响亮地红了,而 `setjmp.h` 那一处**不会**响——
它自己的注释写着「a mismatch nothing reports until the record overruns」。那次测量数的是
**第三方**读者,没数我们自己的。

于是撤销分三步,每个中间状态都能构建:本版**增加**新名字;两个包改读新名字并保留
`|| defined(__CYGWIN__)`;之后的版本再停止定义借来的那个。先做第三步会让**已发布**的那
两个头全部落进 `#else`——错误的记录尺寸,没有任何东西报告。

## [2026.9.20.1] - 2026-09-20

### 校验探针量的是构建宿主,而不是它要核对的那个目标

2026.9.18.3 的 c-abi 校验探针在**每一次 freestanding 构建上都没有选中目标**。
`Toolchain::crossTargetFlag` 只为 hosted 目标设置(它自己的注释写明了原因:freestanding
目标的 `--target` 必须与随行的 ISA 标志一起给出,放两处就是同一个决定写两遍),而那另一处
是 `mcpp.freestanding.linkline` 的编译前缀,探针从不问它;`cenv::realise` 对 freestanding
也不产 `--target`。于是探针的命令行是 `-D__unix__ -fno-short-wchar -ffreestanding -x c++
-E -dM -`——没有任何目标选择,clang 回答的是它自己所在的那台机器。

在 Linux 宿主上这台机器恰好满足 `__unix__` 已定义、`_WIN32` 未定义、`wchar_t` 32 位,
于是检查**以错误的理由通过**;在 Windows 宿主上它报 `_WIN32` 已定义、`wchar_t` 16 位,
两条不匹配同时出现。2026.9.18.3 把这两条读成"Windows 宿主的 clang 即使带上 `--target=`
仍注入宿主预定义",并据此加了 `hostStripMacros`。该归因不成立:clang 的预定义跟随目标
而不是宿主。本机实测——`clang --target=riscv64-none-elf -dM` 在 Linux 上 `__linux__` 计数
为 0、`__SIZEOF_WCHAR_T__` 为 4,而 `--target=x86_64-w64-windows-gnu` 在同一台 Linux 上
定义 `_WIN32`——如果那个 `--target` 真在命令行上,clang 会答 4 而不是 2。观察到 2,说明
它不在。

这一版从根因修:

1. **探针拿到目标。** freestanding 目标的 `--target` 与 ISA 标志由
   `mcpp.freestanding.linkline` 的编译前缀提供,现在进入探针 argv。
2. **`hostStripMacros` 删除,而删除本身是要点。** `-U_WIN32 -U_WIN64 -U__MINGW32__
   -U__MINGW64__` 抹掉的正是"探针量错了机器"这件事的唯一证据。将来若真有宿主泄漏,它必须
   到达不匹配报告,而不是在能被看见之前就被 undefine 掉。
3. **装配处拒绝这次遗漏,而不是调用点记得不要犯。** 新增
   `cenv_probe::assemble_argv`:各个部件在某些配置下都合法地为空,所以没有任何单独一个
   能承载这条不变量。freestanding 目标的 argv 没有选中目标即拒绝并点名目标;宿主本地
   构建接受没有目标选择的 argv——那里宿主就是目标,缺席是那个决定本身。

单测 `test_cenv_probe.cpp` 的三个 strip 测试被替换:它们测的是"`-U` 有没有到达命令行"
这个机制,而不是"探针量的是不是正确的机器"这条性质。新的五个 `CenvProbeArgv` 测试**不需要
交叉工具链**,直接对装配函数断言;另加两个带 clang 的端到端探针测试,在没有 clang 的宿主
上跳过而不谎报。

### `builtins` 的 Windows 行:结论不变,写在旁边的机制是错的

`cenv.cppm` 称 clang 自带 `intrin.h` / `mm_malloc.h` 的问题"已由既有的 `-nostdlibinc`
隔离关闭"。实测不成立:`-nostdlibinc` 移除的是标准**系统**头目录,clang 自己的 resource
目录仍在(那是 `-nobuiltininc` 移除的),带着该标志仍复现 `intrin.h:12:15`——与 mcpp-index
为 fmtlib.fmt 记录的诊断逐字符相同。真正关掉这两者的是 Cygwin 式实现:`mm_malloc.h:42`
在 `__MINGW32__` 上选 `__mingw_aligned_malloc`,没有它则落到 `posix_memalign`;而去取
`<intrin.h>` 的源码是在 `_WIN32` 之后才这么做的。调查结论不变(Windows 上没有可关的循环
惯用法内建),改的是写在它旁边的那句机制。

### 一个包可以陈述它需要该层的哪些接口,解析期回答

能力的"在不在"过去无处可问,于是全被挤到预处理期,而那比答案存在得更早——mcpp#674 的
全部压力来自这一格空着。openkal SPEC 0.14 §6.2 列出三个时刻并规定每个都是该信息**最早
能存在**的时刻;§3.3 撤回了它给接口集合起过的唯一一个名字(`hosted`),理由是"一个描述
环境类别的名字会被没有人想到过的那个环境证伪",替代做法是由消费者逐条列举。

新增 `[kernel-abi]` 表:

```toml
# 实现方(只有提供该层的包可以写 provides-interfaces)
[kernel-abi]
provides-interfaces = ["openkal.abort", "openkal.stream", "openkal.memory"]

# 消费方(任何包都可以写 requires-interfaces)
[kernel-abi]
requires-interfaces = ["openkal.fs", "openkal.net"]
```

**引擎不认识这两个集合的任何一个成员**:对它们做的唯一操作是集合差
(`targetside::interfaces_not_provided`),因此某个规范新增一个接口不需要 mcpp 发版。
不满足即在**编译任何东西之前**拒绝,并同时点名缺的接口、要它的包、以及没提供它的实现——
只报"缺"会让读者自己去猜该改哪一边。

**一个什么都没陈述的提供者,不是一个什么都不提供的提供者**:实现方没有写
`provides-interfaces` 的图照常构建,链接仍以它一贯的词汇报告缺席。什么都不写的清单,
产出的命令行与这项能力存在之前逐字节相同。

拒绝记录的 reason 为 `interface-not-provided`,并且**这个令牌也印在拒绝消息里**,用方括号
包着,与 `E0006` 同一个约定——mcpp-index 的兼容性测量靠它把「这个图不供给这个成员所要的」
与「这个成员没能构建」分开,而一条只有人能认出的拒绝会逼迫那个消费者去匹配散文。
`docs/50` 的 reason 令牌表同时补上了 2026.9.18.1 起一直在发却从未列出的三个:
`c-env-unrealisable`、`c-env-verification-mismatch`、`platform-dependency`。

### 理由令牌表与引擎不再靠人读对齐

`docs/50` 的 reason 令牌表是**机器接口**:mcpp-index 的兼容性测量就是从拒绝里读一个
令牌,来区分「这个图没有提供该成员要的东西」与「该成员没构建成功」,而这条区分决定一个
会被发布的数字。引擎能发而表里没有的令牌,是一条没有人能依赖的承诺。

2026.9.18.1 那轮往这张表里补过「缺的那四个」;本轮枚举发现**另外四个**一直缺着——
`apple-sdk-absent`、`lld-required-absent`、`host-tool-toolchain`、`std-module-precompile`。
**靠读来比较的集合,比较的是样本。**

四条补齐,并新增 `.github/tools/check_reason_tokens.sh`:它双向比对
`refusal.cppm` 能发出的令牌与表里的行,并要求简体中文镜像携带同一个集合。
两个方向各去掉一条都会红。

这张表的**列头**是 `| \`reason\` | |`——第一格里一个反引号名字,形状与下面每一行
完全相同。按「行首反引号名字」匹配会把 `reason` 当成一个令牌。行与列头的区别在**第二格
非空**,所以判据按性质挑对象,不按语法挑。

### `[c-abi-absent]`:枚举例外,不枚举规则

一个 C 库供给的名字集合在清单里不可枚举(POSIX 约一千二百个),枚举它正是 §3.3 记录下
撤回的那个错误。例外是可枚举的——openkal-musl 的 README 列了六项,而那段散文没有任何
东西在执行它,并且已经被推翻过一次(0.16.0 之前 `SIG_IGN` 对每个信号都被接受却一个都没
安装)。

```toml
[c-abi-absent]
fork      = { form = "link" }
mprotect  = { form = "enosys", note = "openkal 没有作用于映射保护属性的操作" }
tcsetattr = { form = "accepted-no-effect", note = "openkal 不命名的那些字段不被施加" }
```

`form` 必填且封闭。`link` 是 openkal 自己的能力模型对实现所要求的形状(§6.1 把运行期
报告不支持称为缺陷);另外两个是对它的偏离,给它们命名是为了让一次偏离成为可以被数出来
的东西。链接点到 `link` 形状里的某一项时,mcpp 把清单读回来:`undefined reference to
'fork'` 因此带着那句说明它是缺陷还是环境限制的话一起到达。

**同一形状的第二处:拒绝消息里那行标签可以被读成它所否认的那句话。** 缺失的接口列在
上面,紧接着一行 `provided by  fakekernel (2 interfaces)`——读起来正是
「openkal.space 由 fakekernel 提供」,而这条拒绝存在的理由恰恰是它**没有**提供。改成
「the resolved implementation is fakekernel (2 interfaces), and none of those listed
above is among them」。e2e 743 此前的每一条断言都只匹配**标识符**,而标识符在两种措辞下
都在正确的位置;现在它断言整句,并显式拒绝旧措辞。

**这条说明此前少一个右括号,而九个单测都没看见。** 渲染出来是
`the C library in this graph (musl declares that it does not supply ...`——C 库的名字由
**两个各自独立的条件**插进去:一个左括号,然后是名字,右括号从来没有被发出过。单测断言的
是 `find("musl")`,那句话里同样有 "musl"。**判据瞄准一句话的子串,就看不见这句话。**
修法是整个括号部分只做一次替换;新增的 e2e 744 真跑一次链接失败并断言整句,把右括号去掉
它就红。

**它是顶层表,而这是量出来的。** 先写成 `[c-abi].absent`——更顺——之后拿**真正发布的
2026.9.18.3 归档**(当时的索引 floor)跑 openkal-musl 0.17.0 将要发布的那份清单:嵌套
写法让每个旧 mcpp **在每个目标上拒绝整份清单**,报 `[c-abi] has no member 'absent'`。
`[c-abi]` 枚举自己的成员并拒绝其余,而这条严格性是对的——拼错的 `presents` 不该静默
关掉一条声明。同一次测量里,未知的**顶层**表被忽略,构建照常完成。

这张表做的每件事都是诊断性的:给一次**已经失败**的链接加一句话,没有任何 flag、链接行
或产物依赖它。于是忽略它的引擎产出的正是它今天产出的那条链接错误;而拒绝它的引擎会把
索引 floor 逼到本版本——为了一句他们无非是收不到的说明,夺走停在其下的每个客户端手里的
**整个索引**。改成顶层表后,openkal-musl 0.17.0 不要求任何 floor 变动。

把 `absent` 写在 `[c-abi]` 里面会被拒绝,拒绝消息点名顶层的那个拼法。

### 汇编器先问 PATH 再看沙箱,而其余每一个工具都反过来

`find_usable_nasm` 先 `which("nasm")`,沙箱里那份钉住的只作兜底。于是装了汇编器的
机器用它自己的那一份,没装的下载钉住的那一份——**三台机器可以从同一棵源码树产出三份
不同的目标文件,而两次构建里都没有一行说它用的是哪一个**。引擎里其余每一个工具都不是
这个方向:编译器与链接器是载荷,C 库与 C++ 运行时是包,`ninja` 与 `patchelf` 走 xlings,
`ar` / `strip` / `objcopy` 由解析出的工具链自己的目录派生且从不是裸名。

顺序反过来:先沙箱,后宿主。宿主那一份**保留**,因为一台离线而本来就装了可用汇编器的
机器仍然应当能构建——但被用到时构建会点名它:

```
degraded: the assembler for this build is the host's ('/usr/bin/nasm'), not the one this engine pins
```

`docs/20` 新增一节列全 mcpp 在宿主上取的每一项与各自的理由。**一个宿主工具到达构建
本身不是缺陷,静默地到达才是**——所以那是一张表而不是一条禁令。

### `presents` 的取值集冻结

docs/22 写明:`presents` 回答的是源码看到哪些环境身份宏,**不回答任何能力是否存在**。
一个包不得由它推断某个接口、某个头或某个路径是否可用。取值集不增长,理由与 openkal 为
自己的核心集封闭所给的相同——一个描述环境**类别**的名字会被没有人想到过的那个环境证伪,
而 openkal 把自己发过的唯一一个这样的名字在一个发布周期之内撤回了。

(`src/toolchain/cenv.cppm`、`src/toolchain/cenv_probe.cppm`、`src/build/prepare.cppm`、
`src/build/ninja_backend.cppm`、`src/build/refusal.cppm`、
`modules/manifest/src/{targetside_model,toml,types}.cppm`,
单测 `test_cenv_probe.cpp`、`test_manifest.cpp`、`test_targetside.cpp`、
`test_build_flags.cpp`,e2e `tests/e2e/743_kernel_abi_interfaces_are_resolved_not_preprocessed.sh`,
docs/22 及其 zh 镜像,`modules/versioning/src/version.cppm`、`mcpp.toml`)

## [2026.9.18.3] - 2026-09-18

### Windows 主机 × freestanding 目标的 c-abi 校验探针两处真实缺陷被关掉

2026.9.18.1 发布的几小时内,openkal-llvm-runtime#24 的 CI 在 Windows 主机 × `riscv64-none-elf`
(freestanding) 一行红——探针报两条不匹配,都是真实存在的结构性缺陷,根因都在测量一侧而
不在声明一侧:

- `_WIN32` 声明 undefined,实测 defined。Windows 主机的 clang 即使带上 `--target=
  riscv64-none-elf` 仍把 `_WIN32`(及 `__MINGW*__` 一族)注入预处理器的输出——hosted
  三元组的 `--target=` 替换会改写主机宏,freestanding 不会。
- `__SIZEOF_WCHAR_T__` 声明 32,实测 16。`cenv::realise` 之前对 freestanding 的 wchar
  默认值做了一个未经实测的假设:工具链默认就是 32 位,因此 `wchar = 32` 的声明在
  freestanding 上不补 `-fno-short-wchar`。Linux/macOS 主机下这个假设恰好成立,Windows
  主机下不成立——clang 用 MinGW 的 `<winnt.h>` 默认,即使 `--target=riscv64-none-elf`
  也给出 16 位。

两条都是测量侧缺陷:探针应当读到的是「引擎根据声明生成的编译命令实际产生什么」,而不是
「引擎的编译命令加上主机泄漏之后产生什么」。这一版分别从两个角度修:

1. **引擎补 `-fno-short-wchar`(即实现逻辑的修正,不是 workaround)。** 既然「freestanding
   默认 32 位」的假设是错的,那么正确的策略就是不论宿主是什么、freestanding 与否,
   `wchar = 32` 一律加 `-fno-short-wchar`——这样编译产物确实就是 32 位 `wchar_t`,
   探针再去量也是 32 位,声明成立。在 Linux/macOS 主机下加这个令牌是冗余的(它们本来就
   是 32),但对的结果不变;在 Windows 主机下是必要的。原先的「freestanding 跳过 wchar
   令牌」规则由此被取消,在 `mcpp.toolchain.cenv::realise` 中注释清楚。
2. **探针允许调用方剥离主机宏。** `cenv_probe::verify` 增加一个 `hostStripMacros`
   参数——一组 `-U<name>` 令牌,在 `-E -dM` 之前前置。Windows 主机下,调用方把这四个
   名(`_WIN32`、`_WIN64`、`__MINGW32__`、`__MINGW64__`)传给探针;Linux/macOS 主机下
   传空集合。缓存键把这些令牌一起折进去,所以同编译器、同 argv、不同剥离集合不会共享
   缓存槽。

新增 `test_cenv_probe.cpp` 中三个测试,分别钉住:剥离后宏不再出现在 dump 里、不同剥
离集合不共享缓存槽、Windows 主机的剥离集合恰好是那四个实测到的名字。
`test_cenv.cpp` 中新增两个测试,分别钉住:`wchar = 32` 在 freestanding 上也产出
`-fno-short-wchar`,`wchar = 16` 在 freestanding 上产出 `-fshort-wchar`——把「
freestanding 跳 wchar 令牌」这条曾经存在过的规则永久挡在回归测试之外。

包侧四处尝试均失败:CI 跳过(workaround,用户拒)、去掉 freestanding 上的 musl 依赖(破坏
libcxx 的 `<__mbstate_t.h>`)、per-target `[c-abi]` override(被解析但未生效——`[target.'cfg(..)'.build]`
的合法键集合是 BuildInputs 的成员,不接受 `c-abi` 块)。这一版把这两条结构性缺陷收进了
引擎里,而不是把它们推到包层。

(`src/toolchain/cenv.cppm`、`src/toolchain/cenv_probe.cppm`、`src/build/prepare.cppm`,
测试 `test_cenv.cpp`(`FreestandingWchar32AlwaysEmitsNoShortWchar`、
`FreestandingWchar16AlwaysEmitsShortWchar`)与 `test_cenv_probe.cpp`(
`AHostStrippedMacroIsAbsentFromTheDump`、
`AStripListDoesNotShareACacheSlotWithAnEmptyStrip`、
`TheWindowsHostStripListNamesExactlyTheFourMeasuredLeaks`)、`modules/versioning/src/version.cppm`、`mcpp.toml`)

## [2026.9.18.2] - 2026-09-18

### 2026.9.18.1 发布几小时内,三个下游仓库的 CI 揭出的三处同形缺陷:声明满足与做不到被当成了一回事

三处缺陷,同一个形状:引擎把「目标默认已经满足这条声明」和「这条声明做不到」当成了同一种
情况来处理,结果要么拒绝了一个根本不需要拒绝的编译器,要么拒绝了一个其实能实现的目标。

- **GCC 在 Linux 上被拒绝,仅仅因为声明了 `[c-abi]`,即便实现出来的东西是空的。**
  openkal-musl 0.15.0 在 Linux 上的声明——`presents = "posix", data-model =
  "arch-default", wchar = 32`——正是 x86_64 Linux 的默认三元组本来就是的样子,实现出来
  不需要任何令牌。旧的检查顺序是先问「这是不是 Clang」,再算实现——所以只要图里出现
  `[c-abi]` 就先把非 Clang 编译器拒了,不管实现到底需不需要它做什么。每一个用 GCC 在
  Linux 上构建 openkal-musl 的用户,因此白白丢了这个包。现在 `cenv::realise` 先跑(它是
  声明与目标的纯函数,与编译器无关),只有在结果令牌非空时才检查编译器族——Windows 上的
  Cygwin 式替换仍然是非空的,所以那条路径的拒绝没有变。
- **macOS 默认并不满足 `presents = "posix"`,校验探针当场抓到了这一点——这正是它存在的
  意义。** 探针报告:声明 `__unix__` 已定义,实测未定义。Apple 的 clang 默认预定义的是
  `__APPLE__`/`__MACH__`,从来不是 `__unix__`;最初设计文本假设 macOS 的默认三元组像
  Linux 一样已经满足,这个假设是错的。
- **裸机(freestanding)目标对 `presents = "posix"` 一律拒绝,openkal-llvm-runtime 因此
  在 `riscv64-none-elf` 上还没碰到别的目标就先被挡下来了。**

三处修成一条规则,也是比它取代的那条更简单的表述:实现 `presents = "posix"` 在每个目标上
陈述的是同一件可观察的事实——`__unix__` 已定义,`_WIN32` 未定义——目标之间的差别只在于
实现它要花多大代价。Linux:不花代价。macOS 与裸机:定义 `__unix__`,一个令牌。Windows:
Cygwin 式替换。已知的权衡,留给 mcpp-index 30 个成员的实测去称量:写成
`#ifdef __unix__ ... #elif defined(__APPLE__)` 的可移植代码,现在在 macOS 上也会走 Unix
分支。
(`src/toolchain/cenv.cppm`、`src/build/prepare.cppm`,单测 `test_cenv.cpp`(
`MacosPosixArchDefaultDefinesUnix`、`FreestandingPosixDefinesUnix`、
`FreestandingWindowsIsStillRefused`)与 `test_cenv_probe.cpp`(令牌与探针互相印证的一例),
e2e `tests/e2e/742_gcc_accepted_when_the_realisation_is_empty.sh`,docs/22 及其 zh 镜像)

## [2026.9.18.1] - 2026-09-18

### C 库层可以声明它呈现的 C 环境,引擎实现并校验:设计 2026-09-18(2026.9.18.1)

三元组的 OS 段过去总是同时回答两件事:目标机器长什么样,以及源码面对的 C 环境是什么。
一旦某个包接管了 C 库(`mcpp:c-abi=<impl>`),这两个问题就可能有不同答案——openkal-musl
在 `x86_64-windows-gnu` 上生成 PE/Win64 代码,却是一个呈现 POSIX 环境的 musl 移植版,而
`_WIN32` 在这种图里同时冒充了「机器是 Windows」与「C 运行时是 Windows CRT」两件事,后者
是假的。这一版本让 C 库层把它实际呈现的环境说出来,由引擎实现并校验,不再由三元组或某个
库自己猜。

- **`[c-abi]` 块**:只有提供 `mcpp:c-abi=<impl>` 层的包可以声明,其余情况在清单解析阶段
  即被拒绝。`presents`(`posix`/`windows`/`none`)、`data-model`
  (`arch-default`/`lp64`/`llp64`/`ilp32`)、`wchar`(`16`/`32`)三个键没有默认值,
  `builtins`(`iso`/`platform`)默认 `platform`;拼错的键或取值都是解析错误而不是静默
  忽略。不声明该块的包,产出的命令行与这项能力之前逐字节相同。
  (`modules/manifest/src/{targetside_model,toml,types}.cppm`,单测 `test_manifest.cpp`)
- **实现(realisation)**:新模块 `mcpp.toolchain.cenv` 保存「请求 → 三元组与开关」的映射
  ——通用知识,不含包名。Windows 上 `presents = "posix", data-model = "arch-default"`
  采用 Cygwin 式语义,仅在编译行把 `--target=` 换成 `x86_64-pc-cygwin`;链接行保持图解析出
  的三元组不变,因为两个三元组生成的机器码实测完全一致(PE、Win64 调用约定、SEH)。
  无法满足的请求明确拒绝,点名目标、请求与缺什么。`[package] c-environment = "platform"`
  让一个包的自身单元退出这项实现,继续按三元组自身的默认环境编译。
  (`src/toolchain/cenv.cppm`,单测 `test_cenv.cpp`)
- **`c-environment = "platform"` 对 `mcpp:kernel-abi=<impl>` 提供者是推导出来的,不需要
  自己声明,经 PR 进行中 openkal-musl 尖峰实验的修订。** 这样的包定义上就是说平台自身 ABI
  的边界,绝不会是想要图里呈现的 `[c-abi]` 环境的那个包——openkal-windows 在 POSIX 替换下
  编译,`-fno-short-wchar` 给了它 32 位 `wchar_t`,而它调的 Win32 接口回传真正的 16 位
  UTF-16,`wchar_t*` 循环于是把两个 UTF-16 码元读成一个码点,这是实测出来的失败,不是假设。
  推导让 openkal-windows 0.8.0、openkal-macos 0.10.0、openkal-linux 0.13.0 等每一个已发布
  实现都不需要新发版本、不需要跨仓库协调版本号就能把边界做对,这一类失败因此**无法被表达**。
  包自身清单里显式写的 `c-environment` 仍然优先于推导——该键仍是设计 §5.3 另一类情形(不是
  kernel-abi 边界、但自身确有平台绑定单元的普通包)唯一的表达手段。`mcpp.manifest.xpkg` 与
  `mcpp.toml` 两条清单解析路径都实现了同一条推导。(`modules/manifest/src/{toml,xpkg}.cppm`,
  单测 `test_manifest.cpp` 的 `CEnvironmentIsInferredForAKernelAbiProvider`(两条解析路径各一
  个),e2e `tests/e2e/741_...sh`)
- **升级到这个版本后,第一次构建会是一次冷构建——这是故意的,原因如下。** 全局构建缓存
  (`~/.mcpp/build-cache/v1`)的键原先没有覆盖解析出的 [c-abi] 环境(经 openkal-musl 尖峰
  实验发现):`mcpp.build.cache_key::fill_package_config` 只读包自己清单里声明的
  `cflags`/`cxxflags`,而解析出的环境是引擎的广播,只写进 `PackageRoot::privateBuild`,
  从不写回前者——两次解析出不同环境的构建因此拿到同一把键。原地升级 `mcpp` 而不清理缓存
  目录,会把按**旧**环境编译的目标文件喂给按**新**环境构建的镜像,一个镜像混两种 C 环境且
  没有任何诊断,这正是本设计要防止的那个不变量本身。键的推导已经修好(见下),但已经写下的
  条目没法用它来判断自己还能不能信——所以 `kCacheEpoch` 从 2 提到了 3,`~/.mcpp/
  build-cache/v1` 下已有的条目整体作废,不再逐条判断。这不是求稳的富余动作:键改对了以后,
  恰恰是那些*不再*触发替换的包最危险——比如同一个 PR 里被推导进 `c-environment =
  "platform"` 的 kernel-abi 包,它广播前后 `privateBuild.cflags` 都是空的,新键和旧键因此
  照样相同,而旧键当初对应的目标文件,正是带着替换令牌编译出来的那一份。
  `fill_package_config` 现在把 `privateBuild.cflags`/`cxxflags`/新增的 `asmflags`(广播后的
  值)与包自身声明的标志一起折进键里,和它原本处理 include 目录的方式一致。
  (`src/build/cache_key.cppm`,单测 `test_cache_key.cpp` 的
  `TwoDifferentRealisedCEnvironmentsDoNotShareASlot` 与
  `EveryPrivateBuildBroadcastFieldReachesTheKey`——后者是给这一类缺陷立的长期防线:
  `privateBuild`(`UsageRequirements`)每加一个新的广播字段,都要在这个测试和
  `fill_package_config` 里同时补上一行,否则历史会重演,`-D__openkal__` 和
  `targetSideUsage` 自己的广播在这次修订之前就已经有过同样的缺口)
- **`__CYGWIN__`/`__CYGWIN32__` 保持定义,经 openkal-musl 尖峰实验修订。** 最初的实现
  取消定义它们(理由是图里没有真正的 Cygwin 用户态)。第三方可移植代码里需要知道**目标文件
  格式**——不是 C 环境,也不是平台 API——的那部分,没有别的名字能指代「PE 格式 + 呈现
  POSIX 的 C 环境」这一组合,只有 `__CYGWIN__`;这样的代码不像本生态自己的包那样可以打
  补丁。这是一项留给 30 个成员那轮实测去判定的权衡,不是已经定论的事实:一个库伸手去够
  `__CYGWIN__`,也可能伸手去够一个这里并不存在的真正 Cygwin 接口——如果定义它带来的新
  失败比修好的还多,结论就会翻过来。(`src/toolchain/cenv.cppm`)
- **声明被校验,不被信任**:新模块 `mcpp.toolchain.cenv_probe` 用最终参数编译一次纯预处理
  探针(`-E -dM`,不执行、不需要目标可在本机运行),核对 `__SIZEOF_LONG__`、
  `__SIZEOF_WCHAR_T__` 与环境身份宏是否与声明相符,不符即失败并同时打印声明值与实测值;
  结果按配置缓存。(`src/toolchain/cenv_probe.cppm`,协调者复核后补的单测
  `tests/unit/test_cenv_probe.cpp`——针对真实编译器直接调用
  `cenv_probe::verify`,不经过 `cenv::realise`,专门核实测出的不符会被正确识别并渲染成
  声明值/实测值两列;此前这一模块只在 e2e 里被间接跑过成功路径,不符路径完全没有测试覆盖)
- **`c-abi` 环境放进共享 store 的那道口子,讲清楚失败模式是什么(而不是缺口表里一行字)。**
  对照真正写入 store 的代码路径核实过:安装钩子确实能编译目标侧代码,而它运行在工具链解析
  **之前**——`install_hook_env` 拿到的工具链字段一律为空,这是顺序上的硬约束,不是漏传。
  钩子因此没有办法知道这次构建解析出的环境,而 store 也不记录装的是按哪种环境编译的,所以
  一次环境不一致的构建会拿到宽度错配的目标文件,**没有任何东西核对它**。这与
  `mcpp:c++-abi=<impl>` 那条 `requires` 检查已经接受下来的同一种限制同形,不是这个 PR
  新引入的;真正补上需要两阶段安装,或者把同样的 `requires` 检查方式推广到
  `c-abi`/`c-environment`——都不在这个 PR 范围内。(`docs/22` 及其 zh 镜像)
- **`__openkal__`**:`kernel-abi` 解析为 `openkal` 时,引擎为目标侧全部单元定义它——取自层
  的取值,不取自包名。只能用于决定是否调用 `kal_*`,不得用于选择头文件或推断平台
  (`docs/24`)。
- **闭包可见性**:`provides = ["platform-sdk"]` 是包对自己的陈述;构建报告新增一行列出
  图中所有这样的包(没有则为空),`[build] platform-dependencies = "refuse"`
  让它们的出现直接失败构建。(`src/build/prepare.cppm`,`docs/06`)
- **指纹**:解析出的环境与 `__openkal__` 参与构建指纹,LP64 与 LLP64 两次构建绝不共享输出
  目录。安装钩子的存储键尚未补上同一个缺口,已在 `docs/22` 记录为已知差距。
- **实现同样到达汇编单元,经 openkal-musl 尖峰实验发现并修订。** 最初的广播只写入每个包的
  `privateBuild.cflags`/`cxxflags`,`.S` 单元走独立组装的 `f.as`,只从 `packageCflags` 里
  继承 `-D`/`-U`/`-I` 子集(`unit_asm_flags`,本就如此,为了不让 `-std=`/`-O` 这类对汇编
  无意义的标志混进去)——`--target=`/`-fno-short-wchar` 因此从未到达汇编器,同一个包里
  `.c` 单元看到 `_WIN32` 未定义而 `.S` 单元仍看到它已定义(openkal-musl 自己的
  `okm_setjmp.S`、上游 libunwind 的 `assembly.h` 都按这个宏选目标文件格式分支与寄存器保存
  集,后果是用 SysV 保存集写、按 Win64 头部量的 `jmp_buf` 悄悄错位)。新增
  `UsageRequirements::asmflags`——`privateBuild` 内与 `cflags`/`cxxflags` 平行、但只供引擎
  自己广播用的第三条通道(没有对应的 `[build] asmflags = [...]` 清单键)——把同一份令牌
  原样送进 `packageAsmflags`,绕开 D/U/I 过滤。实测 clang 对 `-x assembler-with-cpp` 接受
  这些令牌全集,故未作裁剪。(`src/modgraph/scanner.cppm`、`src/build/prepare.cppm`,e2e
  `tests/e2e/741_...sh` 新增 `.S` 单元与其上的断言)
- 文档:`docs/22`(`[c-abi]`、校验、指纹)、`docs/21`(声明的环境如何移动编译三元组而不
  移动链接三元组)、`docs/24`(三组宏、`__openkal__` 的规则、平台单元)、`docs/06`
  (`platform-sdk` 标记)及对应 zh 镜像。

### 目标侧由依赖图供给时,编译侧关掉对应的隐式搜索:#662(2026.9.17.3)

链接侧早在 #511 就已经按 `plan.targetSide.cAbi.prebuilt()` 撤掉 `-nostdlib`,编译侧一直
缺对应的一半:图供给 C 库的目标(openkal 各目标)上,clang driver 自己的头文件搜索仍然打开,
宿主机装了什么就可能补进构建里。宿主没有对应头文件时报一个不知所云的类型冲突;宿主有的
话,产物混用两个 C 库的声明却仍然链接成功。C++ 层有同形的孪生缺陷:C 库和 C++ 运行时两层都
来自图时(openkal 的实际形状),旧的 `-nostdinc++` 追加条件恰好把这一种排除在外,issue 的最小
复现(只 `import std`)没有文本包含头文件,所以没暴露。
分析:`.agents/docs/2026-09-17-issue-662-graph-target-header-isolation-plan.md`。

- **编译侧按层来源关闭隐式搜索,读与链接侧相同的值。** `c-abi` 来自图时追加 `-nostdlibinc`
  (保留编译器自带头文件,只去掉系统与 C 库目录);`c++-abi` 来自图时追加 `-nostdinc++`,
  条件改为只看这一层自己的来源,不再看 `c-abi` 是否也来自图。两个 token 出现在 `cflags`/
  `cxxflags`/`asmflags` 这组全局 flags 里,C、C++、汇编、依赖扫描、std 模块预编译同时受益。
  (`src/toolchain/hostflags.cppm`,单测 `test_hostflags.cpp`)
- **GCC 家族没有等价的单一 flag,命令行不变,但不再静默。** `-nostdinc` 加
  `-isystem <gcc -print-file-name=include>`、`<…/include-fixed>` 才能拼出等价物,且
  GCC 本就没有 `<driver>.cfg` 可供 `bypassCfg` 打开这整块——`hostflags.cppm` 因此对 GCC
  不做任何改动,这一组合上产出的编译命令与 #662 之前逐字节相同。
  中途试过两种更强的处理,都被实测推翻:静默不隔离(#662 之前的状态,`GCC 家族没有等价的
  单一 flag` 的最初读法)什么也不说;`prepare.cppm` 里一条「图供给 C 库 + GCC」的硬拒绝
  (想着比静默更诚实)在既有 e2e 268、282、303 上转红——它们用一个只声明
  `provides = ["mcpp:c-abi=..."]`、不含真实头文件的假包在**原生**目标上验证与隔离完全无关
  的其它事实,且都依赖 268 自己注释所陈述的设计:目标侧的解析报告先于编译打印,失败与否
  不影响这条报告——而硬拒绝恰好抢在报告打印之前退出。第三种形状落地:`mcpp::diag::degraded`
  在目标侧解析出「c-abi 来自图 且 编译器不是 Clang 家族」时报一条 warning,点名 C 库
  (名字与 `包名@版本`)和编译器,并指向 Clang 家族能做到隔离——不拒绝构建,不改动任何命令行
  (`hostflags.cppm` 本就没有为这一组合追加过 token),也不再沉默。`--strict` 下
  `mcpp::diag::flush` 按其既有策略把它提升为错误,复用的是这一整块已经存在的策略,不是新写
  的一条。(`src/build/prepare.cppm`,e2e 740;268、282、303 仍然全绿)
- **隔离后原本靠宿主补齐的包会确定地失败,失败信息现在可读。** 构建失败、目标侧 `c-abi`
  来自图、且编译器输出含 `file not found` 时,追加一条说明,点名 C 库(名字与
  `包名@版本`)并给出两条路:按 `cfg(c-abi = "...")` 适配,或把平台依赖以私有可见性带进
  依赖图。复用既有的构建失败提示通道(与 `link_failure_advice` 同类),不改写编译器自己的
  输出。(`mcpp::build::graph_c_library_isolation_advice`)
- **M5:平台依赖保持私有,这个能力已经存在,补了测试和文档。** `[feature-deps.<feature>]`
  下的依赖项本就可以写 `visibility = "private"`,让其头文件只到达声明它的包自己的翻译单元、
  不广播给消费方——这条路径此前完全没有被测过、也没有被文档提到。e2e 739 用「私有时消费方
  找不到头文件、公开时能找到」两个方向锁定这个行为;`docs/06`(及 zh)记录这个模式,`docs/24`
  (及 zh)新增"边界"一节陈述 kernel-abi/c-abi 各自的保证范围、平台依赖必须私有、一个镜像一个
  C/C++ 运行时(R1)、头文件差异按 `c-abi` 适配、设施差异优先用包自己的 feature(R3)。
- **升级影响。** 只影响目标侧由图供给的构建(openkal 各目标、图供给 libc++ 的 iOS 行);原生
  构建与载荷提供 C 库的构建命令行逐字节不变(单测守卫)。这类构建的 flags 指纹变化,升级后
  会重建一次。原先只因为宿主头文件补上缺口才能编译的包,现在会确定地失败——这类构建此前只在
  装了对应宿主包的机器上成功,产物还混用了两个 C 库的声明;新增的说明使这类失败可以诊断。
  C 库来自图、编译器却是 GCC 家族的构建会多打印一条 warning(命令行不变,构建照常继续)。
- 单测:`test_hostflags.cpp`(选项矩阵 `cAbiPrebuilt × cxxFromGraph × {clang, gcc}`,以及
  载荷提供两层时命令行不变的回归守卫)、`test_ninja_backend.cpp`。e2e:738(openkal
  `x86_64-windows-gnu` 构建,逐单元核对 clang 自己报告的头文件搜索列表,门在
  `mingw-host-headers` capability 上,`openkal-cross.yml` 的 `ecosystem-e2e` job 安装
  `mingw-w64` 使其在 CI 上成立)、739(私有 feature-dep 的双向锁定)、740(GCC 家族在
  图供给 C 库上得到警告而非拒绝,且既有的 268/282/303 仍然全绿)。

### 声明的 C 运行时由 mcpp 安装,查找只做精确匹配:#660(2026.9.17.2)

xim-pkgindex#852 发布 glibc 2.44.3 之后,CI 缓存只恢复 `registry/data/xpkgs` 的环境报
`toolchain post-install fixup: selected RuntimeBinding glibc@... requires payload ...`。根因在 mcpp:
默认 SubOS 按精确版本声明 glibc,工具链 fixup 按该版本的 payload 目录打补丁,但没有任何步骤安装
这个 payload。`lifecycle` 与首次运行中本应安装它的两个循环传入不带版本的 `xim:glibc`,
`resolve_xpkg_path` 拒绝了这种目标,而错误只写入 debug 日志。payload 因此只在 xlings 把它作为
工具链依赖安装时才存在;从缓存恢复的工具链不会重新安装,于是缓存中若是另一个修订版,声明的
payload 就不存在。按版本线接受 `2.44.x` 的目录扫描掩盖了这一点,直到同时出现两个修订版。
分析与方案:`.agents/docs/2026-09-17-issue-660-glibc-line-binding-analysis.md`、
`.agents/docs/2026-09-17-runtime-binding-multi-repo-plan.md`。

- **声明的运行时在第一次需要它的 fixup 之前安装。** `ensure_declared_runtime` 通过 xlings 安装
  `xim:glibc@<声明版本>` 并重新解析 binding。它只在 binding 找不到 payload、宿主为 Linux、提供者为
  `glibc`、且工具链是 `gcc` 或 `llvm` payload 时执行;常态下不启动任何进程,使用系统、musl 或 PE
  工具链的构建不下载任何东西。(单测 `DeclaredRuntime.*`,e2e 737)
- **查找只做精确匹配。** `glibc@<v>` 只对应 `xim-x-glibc/<v>`;删除 `payload_dir_for_version` 的
  版本线细化,相邻修订版不再作为替代。缺失时报错写出需要提供的坐标 `xim:glibc@<v>`,
  与「目录存在但没有 loader」的报错区分。(单测 `GlibcPayload.*`)
- **随 mcpp 发布的 xlings 是获取来源。** 以 xlings 包形式安装的 mcpp 使用 `~/.mcpp`,
  此前只从 `MCPP_VENDORED_XLINGS` 与 PATH 获取 xlings,PATH 上的 xlings 低于 pin 时保留旧版本
  并打印一条 Note。现在 `<prefix>/registry/bin/xlings` 排在 PATH 之前。(e2e 687 C)
- 删除 `needs_linux_sysroot_payloads`:它的两个调用点就是上述从未生效的循环。
- **升级影响。** 声明的 payload 已安装的 home 没有变化。缺少该 payload 的 home 在下一次需要它
  的构建中下载一次(约 40 MB);离线时报错并给出坐标。

### 编译 flag 列表元素的一种读法,以及与构建一致的编译数据库:#655(2026.9.17.1)

`mcpp emit build-database` 与 `compile_commands.json` 的 `arguments` 此前把 flag 文本经一种
手写的读法切分,既不是 POSIX `sh` 也不是 MSVCRT 的规则:libarchive 描述符的
`-DPLATFORM_CONFIG_H=\"mcpp_libarchive_config.h\"` 被列成带反斜杠的参数,消费者按原样执行时
libarchive、bzip2、lz4、xz、zlib 与 zstd 的每个 C 文件都无法解析。实测同一类不一致有五种拼写,
其中一种是构建本身的缺陷:`defines = ["N=\"x\""]` 到达编译器时丢掉了引号。设计、测量与计划:
`.agents/docs/2026-09-17-655-*.md`。

- **一个元素代表的词在每个宿主上相同。** `cflags`、`cxxflags`、`asmflags` 的元素按 POSIX `sh`
  的词法读取,不做展开,且反斜杠只在空格、制表符、引号与反斜杠之前转义(Windows 路径保持原样);
  构建为宿主给每个词加引号,编译器收到的参数不再取决于 ninja 把命令交给 `sh` 还是
  CreateProcess。规则见 SPEC-004 §8 与 docs/04「Compile-flag syntax」。
  (单测 `FlagWords.*`、`CompileCommandsArgs.*`,e2e 736)
- **`defines` 的条目是一个值。** `N="x"` 以 `-DN="x"` 到达编译器;构建程序的 `mcpp:cfg=`
  与 feature 的 `defines` 相同。
- **两个编译数据库列出编译器收到的词。** 单元自己的 flag 直接列出词,引擎渲染的全局 flag
  按宿主的读取规则还原;GAS 单元列出与其边相同的 `-D/-U/-I` 子集与 asmflags。
  SPEC-005 R3.7 陈述这一点。
- **升级提示。** 一个元素的词与 2026.9.17.1 之前在同一宿主上传入的参数不同时,首次规划以
  `build/flag-words` 警告并给出两者;重复同一规划的构建不再提示。索引中已发布的描述符没有
  这样的元素。
- Windows 上 `shell_quote_arg` 按 MSVCRT 规则加倍引号前与结尾处的反斜杠,以 `\` 结尾的
  词不再吞掉闭合引号。
- **macOS 27 上 `import std` 可以构建。** 27.0 SDK 的 `<math.h>` 在模块开启时把 `INFINITY` 与
  `NAN` 交给 `<float.h>`,而 clang 22 的头在 `-std=c++23` 下不提供它们,std 模块预编译因此失败
  (`<complex>:1012: use of undeclared identifier 'INFINITY'`)。对 Apple 目标上的 clang,mcpp 以
  SDK 自身的拼写陈述这两个宏(`-DINFINITY=HUGE_VALF -DNAN=__builtin_nanf("0x7fc00000")`),
  普通单元中的重定义逐词相同,不产生警告。判据只读目标三元组。
- **以 `-D` 或 `/D` 开头且含空格的元素仍是一个参数**,按原样传入,与 mcpp#234 以来各版本相同。
- **CI 覆盖 macOS 27。** `ci-macos` 与 `ci-macos-e2e` 在 `macos-15` 与 macOS 27 上各跑一遍,
  `ci-fresh-install` 的 xlings 与 Homebrew 两条安装渠道在 `macos-14` 与 macOS 27 上各跑一遍。
  GitHub 以预览标签 `xcode-27` 提供 macOS 27(无 `macos-27` 标签),每条 macOS 27 的腿断言
  `sw_vers` 主版本为 27。

### 内置 xlings 升至 2026.9.16.1(2026.9.16.2)

`kXlingsVersion` 与 `.github/` 中的全部 xlings pin 前移到 2026.9.16.1(openxlings/xlings#601)。
mcpp 为索引 artifact 写入的区域对象 `{"GLOBAL": …, "CN": …}` 此前只解析为一个地址:
`mirror = CN` 下 GitCode 返回 403 时直接回落到从 GitHub 克隆,现在按 CN → GLOBAL 的顺序
依次尝试,git 仍是最后的回落。一次索引刷新现在有上限(git 低速中止、索引 HTTP 10 s / 120 s、
整次刷新 300 s),可分别由 `XLINGS_GIT_NETWORK_TIMEOUT`、`XLINGS_INDEX_HTTP_TIMEOUT`、
`XLINGS_UPDATE_TIMEOUT` 覆盖。mcpp 侧无代码改动。

### 一个进程一个 C++ 运行时、图与打包的事实、离线与有期限的规划:#646 至 #649(2026.9.16.1)

一个 UI 框架与一个编辑器报告的 23 项,外加实测发现的 12 项。按归属分诊后,引擎承担其中的通用
缺陷与通用能力;插件、索引与 xlings 清单各自的一项在各自仓库。设计、测量与计划:
`.agents/docs/2026-09-16-646-649-*.md`。

**图像与运行时(#646、#649 E10)**

- **程序与共享库共用一个 C++ 运行时(F3a)。** ELF 上程序默认 `self-contained`、共享库默认
  `toolchain-coupled`,一个加载本次构建所出 C++ 共享库的程序于是在一个进程里带两份运行时:
  llvm 默认构建运行即以 `std::bad_cast` 中止(退出 134),gcc 带 900 个被抢占的 libstdc++
  符号。现在这样的程序与测试取共享库的契约;显式写明自含运行时的程序被编译前拒绝,reason 为
  `program-cxx-runtime-split`。(单测 `Distribution.*`,e2e 700)
- **符号重复检查不再报告按构造共享的定义(F3b)。** `STB_GNU_UNIQUE` 按弱定义处理;两个映像
  取自同一个构建对象(如 `std.o`)的定义,以及工具链自身运行时提供的 std 模块初始化器,不算
  冲突;真实的重复定义仍然报告。(单测 `SymbolProvision.*`,e2e 701)
- **静态包放进到达它的那个共享库(F1)。** 只被一个依赖共享库到达的静态包链进该库,不再链进
  程序(此前库里留着未定义符号,只在 ELF 上靠程序的副本侥幸运行);被多个映像到达时,在
  Mach-O、PE 与 Android `app` 行上编译前拒绝(`static-package-in-two-images`),其他 ELF 行
  照旧构建并给出 `build/static-placement` 警告,`--strict` 下失败,出路是
  `linkage = "shared"`。(单测 `StaticPlacement.*`,e2e 702、307)
- **Mach-O 上跨映像的 C++ 身份(F2,macos-15 实测)。** 默认每个映像内嵌一份隐藏的
  `libc++.a`:dylib 里抛出的 `std::runtime_error` 在程序中不按该类捕获,两个
  `std::error_code` 的 category 比较不相等;全角色 `cxx_runtime = "host-coupled"` 时
  两者成立。默认值本次不改(它是今天每个 macOS 构建的形态,改动另行记录),但这样的构建
  会被告知一次:`build/cxx-runtime-identity`。(e2e 704 的读数)
- **llvm 行在 MSVC ABI 上如实记录静态 CRT(E10 第一步)。** 解析记录此前写 `host-coupled`
  而产物静态链接 `libcmt`;显式要求本行不能交付的动态运行时会得到说明。默认值是否改为 `/MD`
  另行测量与记录。(e2e 703;Mach-O 与 PE 上跨映像的异常身份由 e2e 704、705 测量)

**图、构建程序与打包(#647 E1–E3、#649 E5、E9)**

- **根构建程序读取解析后的依赖图(E1)。** `mcpp::graph_file()` / `MCPP_GRAPH_FILE` 指向按
  依赖在前排序的 JSON 文档,每个包含 `manifest_dir`、`features`、`targets`、链接形态与原样
  保留的 `[package.metadata.<tool>]`;文档摘要进入构建程序的重跑键,编辑依赖的 metadata 会
  重跑根构建程序,编辑其源码不会。`[package]` 的未知键像 `[build]` 一样报告。(e2e 720)
- **macOS 主机上 Android 行可以链接(E3)。** 链接行按主机与目标对象格式选择
  (`link_shape`),Apple SDK 分支只用于 Mach-O 目标;Linux 上的链接行逐字节不变。
  (单测 `LinkShape.*`,e2e 721 在 macOS CI 上运行)
- **打包剥离构建出来的一切(E5)。** Android 行的程序此前根本没有经过剥离步骤;现在每条剥离的
  行上剥离程序、本图构建的共享库与暂存的工具链运行时副本(`--strip-unneeded`,保留导出),
  状态行只在真正剥离时写 "stripped";`--no-strip` 与 `--debug-symbols` 作用于每个文件,构建
  程序通过 `MCPP_PACK_STRIP` / `MCPP_PACK_DEBUG_SYMBOLS_DIR` 读到同一决定。(e2e 722)
- **`mcpp pack --message-format json`(E9)。** 输出一个 `mcpp.pack` 信封,逐项列出产物的
  绝对路径、类型、格式与目标行;人类可读的行改走 stderr。`pack` 接受 `--release` / `--dev`;
  `build`、`run`、`test`、`pack` 共用一个 profile 判定,`--profile` 优先于简写(此前 `run`
  相反)。(单测 `BuildProfile.*`,e2e 723)

**feature、工具与 git 依赖(#647 E4、#649 E6–E8)**

- **转发校验覆盖每一张依赖表与每一行(E4.1)。** 经 `[build-dependencies]` 的转发、只在另一行
  声明的依赖不再被报告为未声明;无处声明的键仍然报告。(e2e 710)
- **`[feature-deps]` 的重述(E4.2)。** 文档改为写明重述来源;来源与生效声明不同的重述被拒绝,
  消息给出两个来源。(e2e 711)
- **`dep_bin` 发布限定名(E4.3)。** 一个函数给出提供者对消费者的所有名字,`dep_dir`、
  `dep_linkage` 与 `dep_bin` 共用;`namespace = "ns"` 加 `name = "x"` 的包也有
  `MCPP_DEP_NS_X_BIN_*`。(e2e 187、711)
- **只提供程序的包不进入消费者的图(E6)。** 这样的包不被扫描、不链接进消费者,其程序只由工具
  子构建产出;feature 工具于是可以依赖声明它的包。包之间的环在解析时拒绝(`package-cycle`),
  各种缓存模式一致;工具请求自身时在第一次重复即拒绝。(e2e 712)
- **git 依赖可以选择仓库里的成员包(E7)。** 键的身份不是根包时,在根的 `[workspace] members`
  中按身份查找;同一消费者对同一依赖的第二次声明合并其 `tools`、`features`、`host-module` 与
  `reexport`;git 依赖的编译行写提交而不是空版本。(e2e 713)
- **`--features dep/feature`(E8)。** 作为根的转发应用;不指向任何依赖时警告,`--strict` 下
  失败,且不再变成宏;普通名字保持文档所述的纯宏用法。`mcpp why deps` 接受 `--features`。
  (e2e 714)

**编辑器在后台规划(#648)**

- **刷新判定与解析器走同一条阶梯(新发现)。** 省略命名空间的 `ftxui = "6.1.9"` 由解析器经
  已弃用的裸名回退找到 `compat.ftxui`,刷新判定却只查精确坐标并判为缺失;防抖只有 120 秒,
  这样的工程每次联网规划都执行一次 `xlings update`。现在判定也走该回退。(单测
  `PmIndexRefresh.BareNameResolvedThroughTheLegacyRungIsNotAMiss`,e2e 730)
- **规划期间的子进程不继承调用方的管道(A2)。** 保存的标准输出是 close-on-exec(Windows 上不可
  继承);此前构建程序以描述符 3 持有调用方读取的管道。(e2e 731)
- **xlings 子进程有期限并随 mcpp 结束(A3)。** 刷新受 `[index] refresh_timeout`(秒,默认
  120)约束,超时视为刷新失败并继续用本地索引;经接口的安装在 300 秒无任何输出(含心跳)时终止;
  子进程在自己的进程组(Windows 上为作业对象)中运行,结束 mcpp 即一并结束。(e2e 732)
- **信封的 `effects` 按观测报告 `network`(A4)。** 本次运行启动过刷新、安装或 git 远程操作时
  列出,离线运行从不列出。(e2e 733)
- **`auto_refresh = false` 约束所有隐式刷新(A5)。** 安装前的刷新、重试前的刷新与自定义索引的
  首次同步改走同一个刷新策略(`mcpp.pm.refresh_policy`)。(e2e 734)
- **离线缺下载有自己的诊断码(A1)。** `MCPP_OFFLINE_DOWNLOAD_REQUIRED` 与 refusal
  `offline-download-required`,消息指出第一个需要下载的工具链、包、git 修订或索引。
  (e2e 733、735)
- **默认索引制品按镜像分区(A6)。** mcpplibs 索引的 `artifact` 默认是
  `{ GLOBAL = github, CN = gitcode }`,已有 home 的 `.xlings.json` 就地升级;`mirror = CN` 时
  `mcpp index update` 只访问 GitCode。前提是 mcpplibs/mcpp-index#432 让两端制品逐字节一致。
  (e2e 151)

**CI**:hermetic llvm job 运行 700 并断言结束行;macOS 与 Windows e2e 把测量行写入 job
summary;macOS 上单独一步运行 721。

### 链接形态、标准档位与路径长度:#641 与 #642(2026.9.15.2)

一个 UI 框架迁到 macOS 12 下限与 Android 独立共享库时报告的七项,全部在引擎内处理。
设计与实测记录:`.agents/docs/2026-09-15-641-642-*.md`。

- **必需编译器族的版本取自同一载荷的 pin(#641 项 1)。** 全新 home 上
  `requires = ["mcpp:compiler=llvm"]` 此前按族比较行 pin,取到 NDK 的
  `llvm@30.0.16248370`;`compiler=emsdk` / `compiler=android-ndk` 则一个都匹配不到,
  并谎称没有行固定版本。现按 `to_xim_package` 的包名比较(`pinned_versions_for`)。
  (单测 `RequiredFamilyPins.*`)
- **C++ 层提供者按自己声明的标准编译实现单元(#641 项 2)。** 提供
  `hosted-standard-library` / `mcpp:c++-abi=` 的包若写了 `[package] standard`,其既不
  提供也不导入模块的 C++ 单元按该档位编译,模块单元(含 std 模块)仍按图的档位;
  于是 c++20 的程序可以使用 `llvm.libcxx`。该档位进入依赖缓存键与指纹;不写的提供者
  逐字节不变。(单测 `CxxLayerStandard.*`,e2e 696)
- **工具构建的路径有界(#641 项 3)。** 位于声明包之外的源文件,对象地址改为
  `obj/<声明包>/__pkg/<所属包>/<包内路径>`,无所属包时为 `obj/<声明包>/__ext/<目录哈希>/`;
  host 工具子构建的暂存目录改为 `<cache>/tool/.build/<16 位哈希>`;ninja 调用的引擎子命令
  在 Windows 上以扩展长度路径打开文件。(单测 `ObjectAddress.*`、`PlatformFs.*`、
  `ToolStoreScratch.*`,e2e 698)
- **`mcpp pack --features`(#641 项 4)。** 作用于打包的每一次构建(每条 `--target` 腿、
  分派格式的两次构建);`mcpp run --format` 把自己的 feature 交给它执行的打包。(e2e 689)
- **图中的 C++ 运行时之上的依赖共享库(#641 项 5)。** 运行时包的对象只链进程序,依赖
  的 C++ 共享库此前没有任何 C++ 运行时(Linux 上 lld 拒绝链接程序,macOS 上 dylib
  链接失败)。现在编译前拒绝,reason 为 `shared-library-cxx-runtime`,并给出出路;
  写明 `cxx_runtime = { shared = "self-contained" }` 时,共享库链接运行时包对象的私有
  副本。实测:每个镜像一份副本时,共享库抛出的 `std::runtime_error` 在程序中不能按该类
  捕获,拒绝消息写明这一后果。(e2e 690,在 hermetic llvm job 上运行)
- **包声明默认链接形态(#642 E1)。** `[targets.<n>]` 与
  `[target.<sel>.targets.<n>]` 中的 `linkage = "static" | "shared"` 是包的默认值,
  `kind = "shared"` 仍是约束;根的边 `linkage`、显式的 `[build] dependency_linkage`
  依次优先于它,覆盖默认值时打印一行信息而非降级,`--strict` 接受。解析记录的 reason
  为 `package-default` 或 `requested`。(单测 `LinkageForm.*`,e2e 692)
- **根构建程序读取依赖的链接形态(#642 E2)。** 依赖的链接形态在根构建程序之前计算一次,
  应用位置不变;根构建程序得到 `MCPP_DEP_<NAME>_LINKAGE` 与 `mcpp::dep_linkage(name)`。
  依赖的构建程序不提供该值:只有根决定链接形态,且它运行时排在其后的包的输入尚未齐备。
  `hasSources` 取自扫描器导出的 `package_source_files`,p1689 扫描器由此也遵循 `!` 排除。
  (e2e 693)
- CI:`ci-linux-e2e` 的 hermetic job 直接运行 663、690、696 并断言其结束行;这三份脚本
  需要 llvm,分片上一向被跳过。

### `mcpp emit build-database`:不写工程目录的构建数据库(#636,2026.9.15.1)

新命令按 `mcpp build --configure-only` 的方式、用相同的选择器规划,把计划打印为
S1「C++ Build Database: IDE Profile」0.2.0(WG21 P2977R2 的一个 profile)文档,不写入
工程目录;`--spec compile-commands` 改为打印 `compile_commands.json` 的条目,
`--format json` 用 `mcpp.build-database` 信封包裹,`-o <file>` 原子写入文件。规则见
SPEC-005(`docs/specs/build-database.md`)。

- 文档满足 S1 等级 2:每个包一个集合,另有 `<包>:test` 与 `mcpp:std`;`visible-sets`
  列出其余所有集合,因为引擎在一张模块图上解析 import;每个单元的 `arguments` 与
  `compile_commands.json` 取自同一条记录;`ide.role` 取自扫描器读到的声明形式。
- 规划写到 `$MCPP_HOME/cache/build-database/<key>`:`BuildOverrides::work_dir` 此前有
  两处写入不跟随它(多版本改名的暂存目录、根包 `generated_files`),现已修正;标准库
  模块只描述不编译(`describe_std_module`);`mcpp.lock` 从工程读取、从不写回,不一致时
  给出 `MCPP_LOCK_WOULD_CHANGE` 警告。
- 标准库模块单元的命令从 mcpp 实际运行的构建命令中还原,std 缓存目录的身份不变。
- S1 的 SHOULD 字段取自计划:单元的 `arguments` 依次是驱动、集合的
  `baseline-arguments`(集合内最长公共前缀)、单元的 `local-arguments` 与结尾的
  `-c <source> -o <object>`;`private` 为 `false`;`config-files` 列出驱动在命令行之外
  读取的文件(未被 `--no-default-config` 绕过的 clang `.cfg`,GCC 库目录中的 `specs`)。
- 信封增加约定:失败时省略 `data`。`--protocol-version` 声明该命令的效应,不含
  `write-project`。
- 测试:单测 `BuildDatabase.*`、`Scanner.DeclarationFormIsRecordedAsRead`、
  `CompileCommandsEmit.UnitInvocationsAreTheCompileDatabaseArguments`、
  `WireGolden.NullDataIsOmitted`;e2e 688 以随仓的 S1 schema 校验输出,并以
  `--configure-only` 作对照腿证明工程目录未被写入。

### 内置 xlings 升至 2026.9.14.1(2026.9.15.1)

此前没有 `install()` 的包在安装时得到的是整个下载目录,而不是它自己的归档:宿主机上
openkal 0.8.0 的包目录因此多占 1.6 G 其他包的下载物。xlings 2026.9.14.1 让这类包在
私有目录中解压自己的归档,并由 `xlings self doctor` 报告已被污染的包目录、`--fix`
重装(openxlings/xlings#596)。已有的 registry 用
`XLINGS_HOME=<registry> xlings self doctor --fix` 修复。`kXlingsVersion` 与
`check_version_pins.sh` 列出的全部 pin 随之前移。

### 未被 `sources` 匹配的目标入口由扫描器读取(2026.9.15.1)

发现的测试与 glob 之外的 `main` 不在包扫描中,它们的 import 此前只按行首的 `import`
读取(`make_plan` 与规划前的标准库检查各一份),注释与原始字符串中的 `import` 也被当作
导入。以 S1 校验 lsp-mcpp 仓库自身的构建数据库时发现:其扫描器测试被规划为导入三个
没有任何源文件提供的模块。现在两处都经 `scan_entry_file` 读取入口:扫描器接受的文件
取扫描器的结果;扫描器拒绝的文件(`#if` 块中的 `import`、头文件单元)在这条路径上从未
被拒绝,现在也不被拒绝,取其代码中行首的 import,声明形式为 `Unknown`。(单测
`Scanner.AnEntrySourceIsReadByTheScanner`、`Scanner.AnEntrySourceTheScannerRefusesKeepsItsImports`,
e2e 688 判据 K)

### Windows 上不再每条命令都打印 "The system cannot find the path specified."(2026.9.15.1)

vendored xlings 的版本探针以命令串 `<xlings> --version 2>/dev/null` 运行。Windows 上
命令串交给 cmd.exe,它打不开 `/dev/null`:除首次外的每条命令都打印这句提示,xlings
没有运行,探针返回空版本,于是 vendored xlings 从不按 pin 更新。`mcpp.platform.process`
增加 `capture_stdout`:直接运行程序、只捕获标准输出、丢弃标准错误、标准输入为空,
Windows 上重定向写 cmd.exe 自己的空设备;xlings 版本探针与另外四个带 POSIX 语法、
Windows 可达的探针改用它。(单测 `CaptureStdout.*`、
`XlingsVersionPin.ProbeReadsStandardOutputThroughTheLauncher`,e2e 687)

### 在已激活的 xlings subos 中运行时,registry 不再被重定向(2026.9.14.3)

`xlings subos use <name>` 打开的 shell 导出 `XLINGS_ACTIVE_SUBOS`,xlings 解析 subos
时它的优先级高于 home 自身的 `activeSubos`。这个变量指的是 shell 所在 xlings home
的 subos;mcpp 的 registry 是另一个 home,mcpp 的工具路径与视图路径都从
`subos/default` 推导。mcpp 调用自带的 xlings 时继承了它,于是 registry 把引导安装
的工具与工程的载荷装进同名的另一个 subos:2026.9.14.2 上实测,全新 home 的
`ninja`、`patchelf` 落在 `registry/subos/<name>/bin`,`mcpp::pkg_config_libdir()`
指向的 pkg-config 视图为空(在 #634 的沙箱验证中发现)。现在 mcpp 对 xlings 的每次
调用都不带这个变量,POSIX 上由命令前缀 `env -u` 去掉,Windows 上由
`ScopedInvocationEnv` 在调用期间移除并在结束后恢复。(单测
`XlingsInvocationEnv.TheShellsActiveSubosIsNeverInherited`,e2e 686)

### 一个框架的 CMake 对齐清单:#634 的二十一项中引擎的部分(2026.9.14.2)

#634 列出 HuxerUI 从 CMake 迁到 mcpp 时仍缺的二十一项。分类与决定见设计记录
`2026-09-14-634-cmake-parity-items-by-home.md`,实现计划与台账见
`2026-09-14-634-implementation-plan.md`;引擎只承接通用能力,专有功能归官方插件
(mcpp-plugins 0.10.0)、载荷(xim-pkgindex#838)或工程本身。

**条件依赖声明替换无条件声明(A1)。** 选择器命中的行上,
`[target.<sel>.dependencies]` 中某个身份的声明替换 `[dependencies]` 中同一身份的
声明,按规范化身份比较,多段按清单顺序、后者为准;`dev-dependencies`、
`build-dependencies`、`feature-deps` 同理。此前保留的是无条件那条,条件表里的
`linkage = "shared"` 在它自己的行上被静默丢弃。只写选项、不写来源的条件表给出
补全来源后的写法;`[target.<sel>]` 下 mcpp 不读取的子表被报出(已知表由单测从
解析点双向核对)。`[target.<sel>.targets.<n>] kind` 是库目标形态的按行形式,
消费者的 `linkage = "static"` 被拒时,告警点名这一行。

**`path`/`git` 依赖的身份取自其清单(A2)。** 键规范化到另一身份时采用清单声明并
每条声明边告警一次;同一来源上两个命名空间不同的键在扫描前拒绝。mcpp 自己的三个
示例改写为声明的身份。

**Android 与 Mach-O 的闭包被读取并暂存(A3)。** `mcpp pack` 从文件读闭包:Android
暂存到 `lib/`(多 triple 为 `lib/<abi>/`),含图里的共享库与 `libc++_shared.so`;
Mach-O 的 dylib 暂存在程序旁,不改 load command、不重签。stage manifest 增加
`needs<TAB><name><TAB><路径|platform|unresolved>` 行;闭包不完整时写 `not-walked`,
`dir`/`tar` 拒绝并点名。rpath 中以 `@executable_path`、`@loader_path`、`@rpath`
开头的项不再被锚定到包目录。

**ELF 共享库默认以文件名为 SONAME(A4)。** 位置在 `$ldflags` 之前,工程自己写的
`-soname` 仍生效。

**测试与运行器(A5、A6、A10、B3)。** `[test] discover` 指定测试从哪些 glob 发现;
静态 C++ 运行时通过询问驱动(带 API level)定位,Android 行的测试程序不再依赖
`libc++_shared.so`,NDK 的 `libc++.a` 链接脚本里的归档名进入 `--exclude-libs`;
每个 runner 收到 `MCPP_RUNTIME_FILES`(部署文件与链接的共享库,TAB 分隔);
`run`、`test`、`pack` 接受 `--toolchain`;`mcpp run --format <f>` 使用名为 `<f>` 的
runner,没有 runner 能到达的目录分发物在启动前以 126 拒绝。依赖的构建程序与根的
构建程序提供同名 runner 时拒绝并点名二者。

**解析记录与平台下限(X、A9)。** `resolution.json` 增加 `graph`(每个包、每条请求
的键与声明表、库的链接形态与原因),`mcpp why deps` 打印它;引擎把
`android.api-level`、`ios.deployment-target`、`macos.deployment-target` 陈述为事实,
依赖以 `version-floor` 要求拒绝过低的下限,拒绝写明「this build targets」与设定来源。

**配置与访问器(C4、A7)。** `config.toml` 的 `[index.repos.<name>]` 对已存在的 home
生效,删去后恢复原条目;从被覆盖的索引安装时打印来源。构建程序新增
`mcpp::pkg_config_libdir()`。

**实现中发现并修复的缺陷。** 嵌套在 `tests/` 子目录中的测试加载不到图构建的共享库;
被拒的 `--toolchain` 值被记在 `[toolchain].<platform>` 名下。

- 判据:`tests/e2e/266`、`666`–`685`(677–685 在 2026.9.14.1 上失败),
  单测 `test_pack_closure`、`TargetScalarKeys.EveryParsedSubTableIsKnownToTheSweep`;
  `ci-linux-e2e` 新增 `android` job,在 API 34 模拟器上跑 `mcpp test`。

### 图里的 libc++ 之下,预编译 C 库的头文件也要进 std 模块的命令;iOS 行未写的部署下限取 SDK 的版本

`llvm.libcxx` 的 CI 扩到它声明的每一行后量到两处引擎缺口。包提供的 std 模块在
预编译时只拿到包自己的 `std-module-flags` 与图里各层的头文件目录,预编译 C 库
(glibc、Apple SDK)的目录一个都没有:Linux 上它读的是 runner 的 `/usr/include`
而不是载荷的 glibc(没有任何报告显示这一点),macOS 原生行停在 `mbstate_t`。现在
这条命令从每个翻译单元用的同一个生产者(`host_compile_tokens`,C++ 层记为图里的)
取 cfg 旁路、C 库目录、SDK 与部署下限。`docs/20` 曾承诺 iOS 行不写
`ios_deployment_target` 时取 SDK 的默认;实测 clang 对无版本的 `arm64-apple-ios`
拒绝线程局部存储(libc++abi 用到它),所以那个默认比机器上任何 SDK 都旧。现在
定位 SDK 时同时读 `xcrun --sdk <name> --show-sdk-version`,写进同一个槽。

- 判据:`tests/e2e/663` 断言包 std 模块记录的命令点名载荷的 glibc;`ci-macos-ios`
  的纯 C++ 夹具不写下限,断言产物 `LC_BUILD_VERSION minos` 等于定位到的 SDK 版本;
  `mcpplibs/libcxx` 的 CI 在 linux、aarch64-macos、aarch64-ios、两个模拟器行上各量一次。

### 一个框架与它的生态库仍会撞到的引擎缺口:#630 的十项

#630 汇总了 HuxerUI 在六个平台上落地后引擎仍欠的十项。每一项都先在
`b63dc4e5` 上定位到代码行再分类,其中四处与 issue 的叙述不同(设计记录 §0):
「根赢」其实是工作队列先出队者赢;`mcpp pack` 早已把 Mach-O 的拒绝带到
dispatched 格式,只是交出去的树是空的;第 7 项的后果在安装期而不在链接期;
A8 在 2026-09-12 的记录里已判定为声明放错了包。

**一个身份,两条声明,要说出来(项 1、2)。** 同一依赖身份的两条 `git`/`path`
声明此前没有任何字段被比较,留下的是先出队的那条。现在根的声明跨 kind、跨引用
都赢,并以 `dependency/source-override` 告警点名双方与各自引用;依赖对根所钉
checkout 的版本要求照 `addrset::unify` 的 Holds/Violated 校验;两个非根声明的
kind 冲突仍拒绝,并提示在根里声明以决之。`docs/05` 中英文各得一张决策表。

**先暂存声明的文件,再走发现的闭包(项 3a)。** `mcpp pack` 在闭包之前拷贝程序
与 `mcpp::deploy` 的文件;本机走不了闭包的格式(Mach-O 程序;Windows 宿主上的
非 PE 产物)把树交给 dispatched 格式,stage manifest 记 `closure = not-walked`
与原因;`tar`/`dir` 仍拒绝。`binfmt` 得到 Mach-O 读取器(thin 与 fat、两种字节
序、`LC_LOAD_DYLIB`/`LC_RPATH`)、`is_system_lib` 的 Mach-O 行与 `@rpath` 解析
器(项 3b);闭包步骤对 Mach-O 仍报 not-walked,打包 dylib 待 `LC_RPATH` 改写
的实测。

**C++ 层回答自己的头文件(项 4)。** 四处用 `cAbi.prebuilt()` 代答「载荷的
libc++ 是否适用」,在 openkal 与原生构建重合,在 iOS 行(SDK 的 C 库 + 图里的
libc++)分开:引擎把 libc++ 22 的头配到 SDK 的 libc++ 19 上,程序在
`__hash_memory` 处链接失败。现改读 `plan.targetSide.cxx.fromGraph()`;iOS 行的
C++ 运行时与编译器运行时成为图里的源码包(`llvm.libcxx@22.1.8.1`、
`llvm.compiler-rt-builtins@22.1.8.5`,与 `openkal-llvm-runtime` 同一机制,框架
声明一次、应用继承)。不声明时:不导入 `std` 的程序取 SDK 的头;导入的保留昨天
的搭配并由 prepare 报告一次(`target/cxx-runtime`)点名两行;载荷没有该平台的
builtins 归档时报告一次(`target/compiler-runtime`),从不去 Xcode 里找。
`graph_runtime_compile_flags` 只在 C 库来自图时给 Mach-O 加 `-femulated-tls`。

**`min_api_level` 是已知键(项 5)。** 它被 Android 行读取、被 `dist-apk` 写成
`minSdkVersion`,却被 `[target.<triple>]` 的未知键扫描报成 unsupported,`--strict`
下变硬错。加入已知表;单测的分母取自解析器自己的 `body.find` 站点。

**工具仓库的键里有源码(项 6)。** host 工具按 包×版本×宿主×编译器×feature×闭包
版本 键控,`path` 包改源码不抬版本即被无视。现在 `git` 包按解析出的 commit、
`path` 包按树的 stat 印记(相对路径、大小、mtime)进键,上游同理;改动与回退各
到达消费者,未变的树仍命中(e2e 187 的断言不变)。

**只点操作系统的 selector 就是平台(项 7)。** `mcpp emit xpkg` 把 `cfg(linux)`、
`cfg(os = "windows")`、`cfg(macos)`、`cfg(unix)` 映射到描述符的平台块;其余
selector 保留告警并说明这一例外。

**一个 app 的产物是共享库时,pack 接受多个 triple(A9)。** 路由按产物形态而非
target 的 kind:Android 行的 `kind = "app"` 走库路线的多腿暂存,一棵树里
`lib/<abi>/lib<name>.so` 各一份,一次 dispatch 得到 universal APK。

- 判据:`tests/e2e/661`(六种声明组合,双向)、`662`(先暂存后闭包,dispatched
  格式看到部署文件)、`663`(Linux 上以 glibc 为 C 库、`llvm.libcxx` 为 C++ 层:
  报告、`-nostdinc++`、`-nostdlib++`、`ldd` 无 libc++、程序运行;不带包时命令行
  逐字节不变)、`665`(工具跟随源码,双向,未变命中)、`666`(macOS:Mach-O 程序
  被暂存并交给 dispatched 格式,`closure = not-walked`)、`641` 第 9 例(`--strict`
  下 `min_api_level` 静默);`ci-macos-ios` 在模拟器行上用两个包构建并运行,并断言
  不带包的两个方向;单测 `test_hostflags`、`test_targetside`、`test_tool_store`、
  `test_pack_binfmt`、`test_target_scalar_keys`、`test_cfg_os_only_platform`。
- 生态:`mcpplibs/libcxx`(新仓)、`mcpplibs/compiler-rt-builtins#1`、
  `mcpplibs/mcpp-index#408`,GitHub 与 GitCode 双端资产逐字节核验。
- 设计记录:`.agents/docs/2026-09-13-630-what-a-framework-still-hits-in-the-engine.md`。

### `mcpp::action` 的列表不再有长度上限;`${mcpp.self}` 让 action 叫出引擎自己

内置的 `mcpp` 模块此前把一个 action 的 `inputs`、`outputs`、`command` 等六个列表
放在定长数组里(`inputs` 与 `outputs` 各 8192 字节的序列化 JSON),放不下的声明
被拒绝为「arguments did not fit」。上限按字节计,于是一个消费者的 checkout 深度
决定了 44 个资源文件的列表能否通过(HuxerUI#130 量得的余量是 45 字节);而
`outputs` 是作者无法缩短的那一个列表:没有点名的产物无法构建,也不存在面向
outputs 的 depfile。六个数组换成模块内部基于 `realloc` 增长的 std-free 缓冲,
导出接口、协议版本与原本放得下的 action 的序列化字节全部不变(缓存键因此不变)。
`"overflow":true` 标记保留,含义改为分配失败,引擎侧消息随之重写。运行期的命令
仍受操作系统 argv 上限约束,那是工具自己命令行的事。

`${mcpp.self}` 加入 action argv 的替换家族,替换为引擎自己的绝对路径。action 的
命令是没有 shell 的 argv,构建程序此前没有可移植的拷贝手段;`${mcpp.self} stage
--verify content --output <dst> <src>` 即每条 `stage_file` 边已在执行的那次拷贝。
`mcpp stage` 的参数形状自此成为契约,其帮助文本改为陈述真实的默认值(content)。

顺带修正引擎的命令长度守卫:它此前把每条 `build` 行读成命令的代理,这对展开
`$in`/`$out` 的规则成立,对命令是字面 argv 的 action 规则不成立 —— 一个 200 个
输出的 action 在 Windows 分片上被整条边行当 argv 计数而拒绝。守卫现在对字面命令
量它自己的文本。

- 判据:`tests/e2e/659`(600 个输入与 600 个输出的 action 整体进入 build.ninja,
  边行越过每个宿主的 argv 上限而不被守卫误拒,缓存回放后仍完整;在 2026.9.12.4
  上同一夹具被拒绝),`tests/e2e/660`
  (`${mcpp.self}` 在每个分片上完成一次拷贝,空转重建不再拷贝;在 2026.9.12.4
  上 token 原样落入 build.ninja)。
- 设计记录:`.agents/docs/2026-09-13-four-upstream-asks-from-a-ui-framework.md`。

### wasm 产物契约:启动器改名为 `.js`,`.wasm` 是隐式输出(#622 A5)

`wasm32-emscripten` 行此前用的是宿主借来的裸名 —— `bin/<name>`(Linux 宿主)或
`bin/<name>.exe`(Windows 宿主),因为 `artifact_naming` 对这一行落到了「未知 OS
就套用宿主拼法」的兜底分支。改为 `bin/<name>.js`:这是 runner 执行的文件,而
Emscripten 自己的 CMake 工具链(`CMAKE_EXECUTABLE_SUFFIX ".js"`)与 Rust 的
`wasm32-unknown-emscripten` target spec(`exe_suffix: ".js"`)各自用一行钉死了
同一个后缀。

- `bin/<name>.wasm` 是同一条链接边的**隐式输出**,而不是靠命名约定推断出来的
  旁路文件:`ninja -t clean`、增量检查与 `mcpp pack` 都经由图看到它。
- `mcpp pack` 暂存「词干家族」——启动器旁边每一个 `<name>.<任意>` 的文件,包括
  `--preload-file` 产生的 `<name>.data`——而不是一份写死的扩展名表;`.wasm`
  缺席时 `mcpp pack` 拒绝,而不是把一个没有模块的启动器发出去。
- `kind = "shared"` 在这一行上被拒绝,点名 `-sSIDE_MODULE`:side module 需要
  一种 mcpp 不渲染的链接契约,让它落到兜底命名只会产出一个存在却打不开的
  `.so` 形状的文件。
- **这是对 2026-09-11 才发布的那一行的一次可见改名**:2026.9.11.3 把
  `wasm32-emscripten` 发布为 `verified` 时用的正是那个裸名。已知的唯一消费者
  与每一个尚未写出的 `${mcpp.target_file:}` 用法都会在这次改名后编码新名字,
  所以选择现在改而不是等更多消费者出现。
- `LinkIntentFlavor::Wasm` 不再落到 `Elf` 的兜底分支上:它是 ELF 的拼法本身
  (`-l<name>`,emcc 接受它),只是 `frameworks` 与 `link_library_dirs` 在这一行
  上不产生任何标志。
- 判据:`tests/e2e/650`。

### `kind = "app"`:一个平台的事实,不是一处 cfg 门(#622 A3)

`[targets.<name>] kind = "app"` 是继 `bin` / `lib` / `shared` 之后第四个取值,
意思是「用户启动的那个东西」。它的链接形态完全由**行**决定:在 ELF、PE、Mach-O
各行与 `wasm32-emscripten` 上与 `bin` 相同;在 `*-linux-android` 上与 `shared`
相同,产出 `libmyapp.so`,即 `System.loadLibrary` 与 manifest 里
`android:name` 命名的那个文件。`main` 在每一行上都还是指出一个翻译单元;
`windows_subsystem` / `windows_entry` 接受 `app` 与接受 `bin` 完全相同。

- `mcpp pack` 把一个 `app` 当作程序 target 处理,不论这一行把它链接成什么文件。
  在形态是共享库的行上,不带 `--format` 运行 `mcpp run` 会被拒绝,点名 `--format
  apk` 与提供它的成员。
- **兼容性**:早于本版本的 mcpp(2026.9.12.2 及更早)按名字拒绝这个取值——
  `targets.<name>.kind must be 'bin', 'lib' or 'shared'; got 'app'`,三种
  已知取值。这是正确的:一份要求引擎产出不出来的形态的 manifest 不应该构建。
- 判据:`tests/e2e/652`(ELF 行)、`tests/e2e/652b`(Android 行,`# requires:
  android-ndk`)。

### `mcpp::deploy`:构建程序部署自己生成的文件,协议升至 11(#622 A4)

`[runtime] deploy` 只能点名包里已经存在、按包根解析的文件,而一个 action 一步
之后才写出的文件通常是 `MCPP_OUT_DIR` 下的绝对路径,manifest 键够不到它。新指令
`mcpp:deploy=<from>\t<to>`(typed API:`mcpp::deploy(from, to)`)补上这个缺口:
`<from>` 可以是绝对路径或按包根解析,`<to>` 遵守与 manifest 键相同的规则
(`/` 分隔、禁止 `..`、`"."` 表示可执行文件自己所在的目录)。

- 传入一个 action 自己声明的输出,让拷贝边天然依赖上那个 action——边的输入
  就是那份输出,ninja 据此排序。
- 并入被 `link-lib`/`link-search`/`link-flag` 喂入的同一个 `LinkIntent`,因此
  到达消费者的 `bin/`,并被 `mcpp pack` 按格式各自的布局暂存(`.apk` 落进
  `assets/`,`.app` 落进 bundle 的可执行文件目录,web 落进静态目录)。
- 像 `runner` 与 `warning` 一样持久化进构建缓存:一次缓存命中的重放,即使
  `bin/` 被手工删除,也仍然写出被部署的文件。
- **兼容性**:协议版本升至 11。早于本版本的 mcpp 调用 `mcpp::deploy()` 在
  build.mcpp **编译期**就失败,因为那个引擎自带的 `mcpp` module 里没有这个
  函数——与 v5 起历次协议升级同一个代价。
- 判据:`tests/e2e/651`。

### `MCPP_TARGET_MIN_PLATFORM_VERSION`:平台部署下限交给构建程序(#622 A11)

此前 `dist-apple` 一类成员写着「mcpp 不把编译期部署目标暴露给构建程序」,只能由
项目在成员自己的选项里重复一遍这个值,而这个副本会与 manifest 的真实答案悄悄
走样。新增环境变量 `MCPP_TARGET_MIN_PLATFORM_VERSION`,typed reader
`mcpp::min_platform_version()`:macOS 上是 `macos_deployment_target` 或引擎
自带的默认值 `14.0`;iOS 上是 `ios_deployment_target` 原样给出,项目未声明时
为空;`*-linux-android` 上是 `min_api_level`,或已解析 NDK 载荷给出的回落值;
其余每一行为空。取的是有效三元组携带的那个值,并进入重跑键——与既有的
`min_platform_version()`(链接与标准库预构建已经在用的那个函数)是同一个答案,
只是多了一个读者。

- 判据:`tests/e2e/651` 断言 Linux 上该值为空。

### `abi.exceptions`:`abi` 表的第二个成员(#622 A1)

`[target.<selector>.abi]` 新增 `exceptions`(布尔),只在 `os = "emscripten"`
上渲染 `-fexceptions`——经方言 flag 进入编译行,也进入链接行;在其余每个目标上
什么都不产生,因为那里异常本来就是默认开启的。clang 把异常模型记进 BMI 并拒绝
一个与之不一致的导入者,这与 `threads` 要求整个产物一致的理由相同,所以它进的
是同一张表,而不是 `cxxflags` 里的一条 flag。

- 不带这个成员时,失败发生在**运行时**而不是链接时:一个跨 `import std` 边界
  抛出异常的 Web 程序照常编译链接,只在 `throw` 真正执行时以
  `Aborted(Assertion failed: Exception thrown, but exception catching is not
  enabled. ...)` 中止。
- 接受的成员集合变为 `threads | exceptions`;未知成员被拒绝,同时列出两者。
- `requires_abi = { exceptions = true }` 是依赖声明需求的形式,与 `threads`
  同构;根包未满足时的拒绝信息指出包(或 feature)与成员名。
- **兼容性**:`abi` 表的成员是兼容性规则里唯一的例外——早于本版本的 mcpp
  按名字拒绝一个它不认识的成员,这是正确的:一份要求引擎渲染不出来的开关的
  根 manifest 不应该构建。
- 判据:`tests/e2e/653`(`# requires: elf`,emsdk 载荷缺席时打印 SKIP 并
  仍以 PASS 退出)。

### `requires_abi` 落到 target 轴上(#622 A6)

`[package] requires_abi` 与 `[features.<f>] requires_abi` 是无条件的一份需求;
一个需求局限于某个平台的依赖此前无法表达它。现在可以直接写在承载对应
`sources` 的选择器上:`[target.<sel>] requires_abi = { ... }` 以及
`[target.<sel>.feature-requires-abi] <feature> = { ... }`(命名沿用
`feature-deps`、`feature-xlings` 的既有形式)。需求集合是包级、feature 级与
每一个命中的选择器级的并集,只对命中已解析目标的选择器生效;根包未满足时的
拒绝按原样点名那个选择器,例如 `[target.'cfg(linux)']`。

- **兼容性(实测,纠正了设计记录最初的推断)**:`mcpp 2026.9.12.2` 读到
  `[target.<sel>] requires_abi` 时既不警告也不报错,**静默忽略**这项需求。
  它是选择器表下一个取值为表的键,而旧引擎的 schema 清扫把每一个取值为表的
  键都当作条件通道跳过;`requires_abi` 恰好是同一种 TOML 形状(内联表),
  于是不受任何报告地漏过同一次清扫。依赖这份拒绝来保护一次无条件构建的包,
  因此要自己声明引擎下限,而不能指望旧客户端替它发现这个缺口。
- 判据:`tests/e2e/654`。

### `frameworks` 成为按 target 的键(#622 A2)

`[target.<sel>.runtime]` 的词汇表从 `libraries`、`link_library_dirs` 扩到
`frameworks`。语义与 `libraries` 相同:追加在顶层 `[runtime] frameworks` 之后,
只在 Mach-O 各行渲染为 `-framework <name>`,其余各行不产生任何标志——`AppKit`
不存在于 iOS SDK,`UIKit` 不存在于 macOS 的,这是 `[runtime]` 里第一个必须
按 target 区分的键。

- **兼容性**:与既有的 `[target.<sel>.runtime]` 键相同——早于本版本的 mcpp
  报出并忽略 `[target.macos.runtime] has unsupported key 'frameworks'
  (ignored)`,manifest 在旧引擎上仍能构建,只是拿不到这个键的效果。
- 判据:`tests/unit/test_target_runtime_frameworks.cpp`(本批未新增覆盖它的
  e2e)。

### `[package] platforms` 的词表扩到六个平台(#622 A7)

词表从 `linux | macos | windows` 扩到
`linux | macos | windows | ios | android | emscripten`。一个平台名是三元组的
`os`,除非某个 `env` 自己命名了一个平台——Android 各行 `os = "linux"`、
`env = "android"`,因此 `linux` 不覆盖它们;Web 行用 `emscripten` 而不是
`web`,这是 `cfg(...)` 选择器语法已经在用的词。`mcpp pack` 的覆盖检查、
`mcpp doctor` 的「已声明平台」一行与校验器三处一起改,校验器不再是写死的
三条候选三元组,而是逐一询问引擎认识的每一行。

- **兼容性**:不是一次收紧——旧词表之外的值此前就只产生警告(`--strict`
  下报错),新词表只是让 `ios`、`android`、`emscripten` 不再落进那条警告。
- 判据:`tests/e2e/67_features_strict.sh`。

### `mcpp run --format <name>`:运行一个不是链接产物本身的产物(#622 A10)

一个 Android **应用程序**是一个 `.apk`,一个 iOS 应用程序是一个已安装的
`.app`,两者都不是 `mcpp run` 默认执行的链接产物。`--format` 复用 `mcpp pack`
的同一个 flag:`mcpp run --format <name>` 先按 `<name>` 打包(与
`mcpp pack --format <name>` 相同的两遍与暂存树),再运行打包报出的那个产物,
经由为一个程序解析出的 runner——项目的 `runner`、依赖的 `mcpp::runner(...)`、
载荷描述文件的,顺序不变。

- `--format` 与 `--no-runner` 同时给出会被拒绝;在 `kind = "app"` 的形态是
  共享库的行上不带 `--format` 运行同样被拒绝,两处都点名 `--format` 与已解析
  图提供的格式集合。`mcpp test` 不受影响。
- 判据:`tests/e2e/656`。

### 修复:目标行的默认工具链不再被拿去编译 `build.mcpp`(#622)

- 交叉构建时,`build.mcpp` 的宿主编译器从 `tcSpec` 解析,而这个值在读取时已被目标行的
  约定 pin 覆盖。NDK 的 clang 也能产出宿主程序,所以 Android 行看不出来;`em++` 在任何
  调用下都产出 WebAssembly,于是任何带构建程序的工程在 `--target wasm32-emscripten` 下
  都在 emcc.py 的断言里失败(dist-web 成员的第一次构建实测)。引擎现在保留行 pin 覆盖之前
  的宿主 spec(用户写的 `[toolchain]` 或机器默认),构建程序按它解析;行 pin 没有替换任何
  东西时行为不变。`tests/e2e/657`。

### 修复:交叉目标下,构建程序的宿主工具链带上宿主自己的 C 库(#622 续)

- **第一处口子:行 pin 没有替换任何东西时,回落的仍然是行自己的 spec。** 上一条修复
  留了一个口子,注释里也写明了:"行 pin 没有替换任何东西时行为不变"——而"不变"的
  行为正是缺陷本身。在 xlings 沙箱里对已发布的 2026.9.12.3 复现:全新 `$HOME`
  (`~/.mcpp` registry 为空)第一次调用就是 `mcpp pack --target wasm32-emscripten`,
  这时 `[toolchain]`、全局默认、`[target.<row>]` 均不存在,没有"替换之前"的宿主 spec
  可以保留,于是回落分支又落回了行 pin 本身——宿主编译器被解析成 `emsdk@6.0.9`
  (`em++`),`build.mcpp` 在 emcc.py 的 `phase_compile_inputs` 里得到与最初报告相同的
  `AssertionError`。开发机上同一份工程能过,只是因为此前的原生构建已经把机器默认工具链
  写进了 `~/.mcpp/config.toml`。"没有可保留的宿主 spec"不等于"没有宿主可言":引擎现在
  在这种情况下解析平台自身的原生默认工具链(`native_first_run_spec()`,与首次运行安装器
  共用同一份平台/架构判定,而不是第二份手抄的判定),即一次普通 `mcpp build`(不带
  `--target`)在同一台机器上会安装的那一个,而不是目标行的约定。该函数只返回 spec
  字符串,不做安装或持久化——安装、fixup、探测复用 `host_tc_for_build_program` 原有的
  通用流水线。
- **第二处口子,在同一个 lambda 里,第一处修好之后才现形:宿主编译器选对了,却没带上
  它自己的 C 库。** 在 xlings 沙箱里对同一个已发布版本复现(全新 registry,真实的
  gcc@16.1.0 + glibc@2.44.2 载荷,没有任何会掩盖问题的机器状态):pack 日志正确地说
  "Resolved host toolchain for build.mcpp: gcc 16.1.0 (x86_64-linux-gnu)",随即在
  编译内建 `mcpp` module 时报 `features.h: No such file or directory`;沙箱里
  `echo | g++ -x c++ -E -v -` 只列出该 gcc 载荷自己的 `c++/16.1.0`、`include`、
  `include-fixed`,没有任何 C 库目录。真因:`host_tc_for_build_program` 的交叉分支
  调用 `detect(frontend)` 时只传编译器路径,没有像原生路径那样一并传入
  `runtimePayload` 与宿主的运行时绑定契约哈希——`detect()` 正是靠第二个参数才能探测出
  这个宿主工具链具体对应哪一份 glibc/linux-headers 载荷(`Toolchain::payloadPaths`),
  漏传这两个参数,该字段就始终为空,无论是显式的 `-isystem`/`-idirafter <glibc>/include`
  还是依赖它才会触发的 sysroot 补全符号链接都不会发生。修法是把原生调用点已经在用、也
  已经确认与 `--target` 无关的那两个参数原样传给这次 `detect()` 调用——宿主的 C 运行时
  绑定(`runtimeBindingSnapshot`)从不随目标切换,这一点在两处修复里都成立。开发机上
  这处口子不会稳定复现:mcpp 自带的一次性沙箱布局初始化会以另一条路径把一份可用的
  sysroot 铺好,与这处缺陷完全无关——和这个代码库里其他"机器上的既有状态掩盖了一个
  载荷缺口"的记录是同一个形状,真正可信的判据只有沙箱。
- 判据:`tests/e2e/657` 新增第二、三阶段——在同一次调用里新建一个全新 `$MCPP_HOME`,
  确认交叉构建下 `MCPP_HOST` 落在真实宿主三元组而非 `wasm32-*`、日志中不出现
  `AssertionError` 或 `features.h` 缺失,随后在**同一个**全新 home 里再跑一次原生构建,
  确认修复没有反过来影响原生路径;`features.h` 那一条断言是可移植的(不依赖某台机器
  具体走 `-isystem` 载荷路径还是 sysroot 符号链接),第二处口子本身的权威判据是 xlings
  沙箱里的实测,记在这次提交的说明里。

### 修复:发布物是终端产物;库形态的应用也带上运行期文件(#622)

- `mcpp pack --format <name>` 与 `mcpp run --format <name>` 报告的产物改为请求引入的
  artifact 动作中**没有被其他引入动作当作输入**的输出(终端产物)。此前取第一个输出:
  `dist-apk` 提交的是一条链(link、加库、对齐、签名),`adb-run` 拿到的是未签名的 `base.apk`,
  `adb install` 拒绝安装。中间产物仍逐个核验存在,只是不再以 `Packed` 报告;`mcpp run` 在终端
  产物不止一个时按句拒绝并列出它们。`tests/e2e/656`。
- 在应用形态为共享库的行上(`*-linux-android` 的 `kind = "app"`),`mcpp pack` 此前只暂存
  `lib/<name>.so`,`deploy` 放置的运行期文件没有进暂存树,于是 dist-apk 的 `assets/` 为空。
  现在与其他行一致,按 `bin/<to>/...` 的相对路径暂存。`tests/e2e/652b`。

## [2026.9.12.2] - 2026-09-12

2026.9.12.1 未单独发布,其条目并入本版本。

### Web 产物的运行不再依赖宿主的 `node`

2026.9.11.4 发布后在 xlings 沙箱里核验发布物:`mcpp build --target wasm32-emscripten`
成功,而 `mcpp run` 停在

```
/usr/bin/env: 'node': No such file or directory
```

Emscripten 链接产出的是首行为 `#!/usr/bin/env node` 的 JavaScript 启动器。项目什么都不
声明时 mcpp 直接执行它,于是解释器取自机器的 PATH。而生态早已装好了它:`xim:emsdk` 声明
依赖 `xim:node`,并把那份载荷的 `bin/node` 写进自己的 `.emscripten`。开发机的 PATH 上恰好
有 `node`,所以此前那次 `verified` 测量看不出这条宿主依赖;沙箱没有,于是看出来了。

- 载荷描述文件 `.mcpp-toolchain.json` 增加第四个键 `runner`:运行这个工具链产物的程序,
  一个程序、不带参数,产物路径追加在后,因此不构成 flag 通道。它可以是载荷内的相对路径
  (与 `frontend` 同一套规则),也可以是绝对路径;绝对路径只在持有该载荷的包存储
  (`<store>/<package>/<version>`)之内才被采用,按规范化路径比较,存储之外的一律忽略
  —— 载荷不能选择宿主解释器。
- 优先级:项目的 `[target.<triple>] runner` 与依赖图提供的 runner 在前,载荷的 runner
  在后;`--no-runner` 仍然直接执行产物。只作用于 run 槽位,即 `mcpp run` 与 `mcpp test`。
- 结构错误的 `runner`(非字符串、为空、含反斜杠、含 `.` 或 `..` 分量)按描述文件的既有
  规则拒绝,并点名该文件。
- `xim:emsdk` 的配方写出 `runner`(openxlings/xim-pkgindex#823)。早于这个键的 mcpp
  忽略它,所以配方可以先发;在此之前安装的 emsdk 载荷没有描述文件,行为与之前相同。要让它获得
  描述文件,需先 `mcpp index update` 再 `mcpp toolchain remove emsdk@<版本>` 与
  `mcpp toolchain install emsdk <版本>`:仅重装会再次按同一份配方安装,因为索引只在解析未命中
  时刷新。2026.9.12.2 的沙箱验证实测了这三步;mcpp 目前不会对这种失败作出解释(#621)。

### Windows GUI 可执行文件:`windows_subsystem` 与 `windows_entry`(#618)

- `[targets.<name>]` 增加 `windows_subsystem = "console" | "windows"` 与
  `windows_entry = "main" | "wmain" | "WinMain" | "wWinMain"`。它们是字段而不是链接标志,因为正确的
  标志取决于 ABI:MSVC ABI 渲染为 `/SUBSYSTEM:` 与 CRT 启动符号 `/ENTRY:<entry>CRTStartup`(经 GNU
  风格驱动时带 `-Wl,`),只要任一键偏离默认值两条都写出;GNU ABI 渲染为 `-mwindows` 与 `-municode`。
  在 ELF、Mach-O 与 WebAssembly 上不产生任何标志,产物逐字节不变。
- 只到达声明它们的可执行目标的链接;同包的其他可执行文件、测试二进制与消费者保持控制台子系统。库目标
  声明任一键被拒绝,拒绝信息指出目标与键名;取值不在集合内被拒绝并列出可接受的取值。
- 构建程序协议升至 10:`mcpp::windows_subsystem(target, value)` 与 `mcpp::windows_entry(target, value)`
  为本包的可执行目标设置同一字段。指向未声明的目标、非可执行目标,或与 mcpp.toml 矛盾的取值,在应用任何
  指令之前被拒绝;缓存命中的路径施加同一检查。
- `[targets.<name>]` 不支持键的警告所列出的键表改为由解析器接受的键表生成;此前手写的副本漏掉了 `exports`。

### 快路径比较工具链请求

- 快路径此前比较目标三元组、profile、缓存模式与 feature,但不比较 `--toolchain`(即 `MCPP_TOOLCHAIN`)
  与本机默认工具链(config.toml 的 `[toolchain] default`)。实测:以 gcc 构建后执行
  `mcpp build --toolchain llvm@22.1.8`,输出 `Finished dev in 0.00s` 并保留 gcc 产物,解析阶段的检查
  全部被跳过。
- 构建缓存记录增加 `toolchain=` 行,`mcpp build` 与 `mcpp run` 的快路径都比较它。早于该行的记录被拒绝
  一次,随后的构建重新写入。`--offline`、`--locked` 与 `--jobs` 不改变解析的选择,不参与比较。

### `runtime.deploy`:把运行期文件放进相对可执行文件的目录(#615)

- `[runtime] deploy = [{ from = "...", to = "..." }]` 与描述文件的 `runtime.deploy`:`from` 相对声明它的
  包,`to` 相对可执行文件所在目录,`"."` 表示该目录本身。`deploy_files` 把每一项放在可执行文件旁,无法
  满足从固定子目录读取的加载器,例如 macOS 上的 Vulkan loader 读取 `<可执行文件目录>/vulkan/icd.d`。
- mcpp.toml 与描述文件使用同一条路径规则:以 `/` 分隔,不得为绝对路径、不得指定盘符、不得含空分量、`.`
  或 `..` 分量;违反的项按序号被拒绝。同一目标位置的两个来源被拒绝,同名文件放进不同目录不构成冲突。
  测试二进制看到同样的布局。
- `mcpp pack` 把 `deploy_files` 与 `deploy` 的文件放到打包后可执行文件旁的同一相对位置;此前打包过程不读取
  这两个列表中的任何一个。
- 它是独立的键,而不是 `deploy_files` 的表形式:早于它的描述文件读取器在 `deploy_files` 中遇到 `{` 时
  不会终止,而对不认识的 `runtime` 键会跳过。

### 产物的 ABI 开关:`[target.<selector>.abi] threads` 与 `requires_abi`

- 线程支持是整个产物共享的性质:标准库模块预构建、依赖扫描、每个包的每个翻译单元与链接必须一致。根
  manifest 以 `[target.<selector>.abi] threads = true` 声明;在既非 PE 也非 freestanding 的目标上渲染为
  `-pthread`,并经方言 flag 进入依赖缓存键。未知成员与非布尔的 `threads` 被拒绝。
- 依赖以 `[package] requires_abi = { threads = true }` 或
  `[features] <name> = { requires_abi = { threads = true } }` 声明需求;根包未满足时在编译之前被拒绝,
  拒绝信息指出包与 feature,并给出满足它的表。依赖自己写的 `[target.<selector>.abi]` 被报告
  (`abi/dependency-table`)且不生效。

### 安装钩子的环境与 `c++-abi` 的做法(#613)

- 依赖包的安装钩子收到 `MCPP_TARGET`、`MCPP_TARGET_OS`、`MCPP_TARGET_ARCH` 与 `MCPP_TARGET_ENV`,名称
  与规则同构建程序一致,由同一个函数计算。`MCPP_COMPILER` 与 `MCPP_CXX_STDLIB` 同样总是写出,但在依赖
  安装时为空:工具链在依赖图之后才解析,此时没有可陈述的编译器与标准库。每个变量都显式写出,钩子不会读到
  从父进程继承的值;钩子不得把某种变体构建进名称未体现该变体的存储目录。
- 从源码构建静态库的包以 `requires = ["mcpp:c++-abi=<stdlib>"]` 声明它所针对的标准库;工具链解析出另一
  实现的工程被拒绝,拒绝信息指出两个实现。docs/06、docs/22 与 docs/32 记录这一做法。

### xlings 调用的环境与错误输出(#614)

- 一次 xlings 调用的环境由一个函数决定,全局模式是不存在的 `XLINGS_PROJECT_DIR`。POSIX 把它渲染进
  命令前缀;Windows 在调用期间以作用域守卫施加,调用结束后恢复原值,项目目录不再留在 mcpp 之后启动的
  进程的环境中。`install_packages` 的回退路径此前在 POSIX 上无视项目目录、一律按全局模式拼写,现与直接
  路径一致。
- 安装失败时,xlings 自己的错误级别输出(含 `error`、`E_` 或以 `[xim]` 开头的行,最多最后 20 行)以
  `xlings:` 前缀附在 mcpp 的诊断之后;此前 stderr 被丢弃。

### 其他

- `[target.<selector>.xlings]` 下写包名时,拒绝信息指出正确的位置 `[target.<selector>.xlings.workspace]`;
  示例 13 与 iOS 模拟器 CI 夹具改用该写法声明 `xim:apple-simulator-tools`,示例 README 不再要求手动安装。
- docs/20 记录 clang 与 MSVC STL 14.51 组合下 `std::find` 作用于宽平凡可比较类型时的已知工具链缺陷
  (microsoft/STL#6294,#609)。

## [2026.9.11.4] - 2026-09-11

### iOS 三行:生态编译器与定位到的 SDK

`aarch64-ios`、`aarch64-ios-sim`、`x86_64-ios-sim` 从 `planned` 进入可构建状态,
钉 `llvm@22.1.8`。编译器来自生态,只有 SDK 来自本机 Xcode:iPhoneOS 与
iPhoneSimulator SDK 不可再分发,所以 mcpp **定位**它们而不安装
(`xcrun --sdk <sdk> --show-sdk-path`)。2026-09-11 在 macos-15 runner 上实测:

```
aarch64-ios      Mach-O 64-bit executable arm64    platform 2 (IOS)           minos 18.0   preview
aarch64-ios-sim  Mach-O 64-bit executable arm64    platform 7 (IOSSIMULATOR)  minos 18.0   verified
x86_64-ios-sim   Mach-O 64-bit executable x86_64   platform 7 (IOSSIMULATOR)  minos 18.0   preview
```

`mcpp run --target aarch64-ios-sim` 经 `runner = ["simctl-run"]` 打印 `1-2-3`。
`simctl-run` 来自新包 `xim:apple-simulator-tools`,负责选设备、启动、等待与
`simctl spawn`;引擎不认识模拟器。设备行不设 runner,因为在设备上运行需要开发者
自己的签名。`x86_64-ios-sim` 停在 `preview`:模拟器运行宿主的架构,而测量用的
runner 是 Apple silicon。

- 新键 `[build] ios_deployment_target`,由有效三元组携带
  (`arm64-apple-ios18.0-simulator`),不另发 `-m*-version-min`。
- SDK 缺席在解析任何载荷**之前**拒绝,拒绝码 `apple-sdk-absent`。没有包能提供
  不可再分发的 SDK,所以这条拒绝不等待依赖图。
- Apple 交叉路径在编译行、链接行与 std 模块自己的命令上携带 `--target`、
  `-isysroot` 与 `--no-default-config`。载荷的 `clang++.cfg` 写的是 macOS SDK,
  不抑制它,链接会从错误平台的桩库解析 `libc++`。
- C++ 运行时取自 SDK(`-lc++`)。载荷的 `libc++.a` 为 macOS 构建,ld64 拒绝把它
  链进 iOS 链接。

### `aarch64-linux-android` 从 `preview` 到 `verified`

执行路径本来就是对的,坏的只是抽取工具:`xim:e2fsprogs` 的 `debugfs` 在任何打开
文件系统的命令上 SIGFPE,而 `xim:7zip` 直接读取 ext4。`qemu-aarch64-static -L <root>`
配系统镜像自带的 bionic 运行 mcpp 构建的产物,打印 `1-2-3`,exit 0。

### 载荷描述自身:`.mcpp-toolchain.json`

安装配方在载荷根目录写一份描述(schema 1),引擎读取三个键:`frontend`、
`platform_floor`、`std_module_defines`。这三件 NDK 专属的事实原先由引擎重新推导,
于是第二个同类 SDK 意味着修改引擎而不是发布一个包。

- 缺席即兼容:没有描述的载荷,行为与之前完全相同。
- 存在但格式错误则拒绝,并点名该文件。
- `frontend` 按字符串校验(相对路径、`/` 分隔、无 `.` 或 `..` 分量、无盘符)。
  `std::filesystem::path("/usr/bin/g++").is_absolute()` 在 Windows 上为 false,
  按路径类型判断会让一个包在 Windows 上选中宿主编译器。
- 它不是通用 flag 通道:`std_module_defines` 的每一项必须是 define 名。

`xim:android-ndk` 已写出这份描述。

### 修复

- 撤回 `ndk` 别名。它能被解析,随后又被能力钉拒绝;唯一拼写是索引使用的
  `android-ndk`。
- `mcpp toolchain install emsdk` 与 `mcpp toolchain install android-ndk` 此前从未
  成功:安装路径自行拼接 `<root>/bin`,且 `to_xim_package` 读取目标而不是 spec 点名
  的载荷。
- `em++` 旁边的 C 编译器被推导成 `em`。推导改为表驱动:`g++` 对应 `gcc`,`em++`
  对应 `emcc`,其余去掉 `++`。
- `host_can_serve` 判断的是 `os == "macos"`,于是 iOS 行在 macOS 上从
  `toolchain list` 消失,在 Linux 上又因错误的理由出现。
- runner 程序的查找在 `bin/` 之后加入载荷根目录,`xim:7zip` 即是这种布局。
- iOS 的 std 模块命令对 SDK 路径加引号。Xcode 安装在含空格的路径下时,原先只有
  模块预编译会失败。

### CI

- `ci-macos-ios` 的 `ios-engine` 是门禁:三个产物的架构、`LC_BUILD_VERSION` 的
  platform 与 minos 按整值比较,空读数判为失败;`mcpp run --target aarch64-ios-sim`
  必须退出 0 且输出中有 `1-2-3` 这一行。前提探针只在手动触发时运行。
- `check_target_tiers.py` 把层级表与五份文档对照,单元测试里的层级断言也在其中。
- 目标矩阵增加 `apple-sdk-absent`,iOS 行只在 `macos-arm64` 上有期望值。

### 生态

- `mcpplibs/openkal-emscripten` 0.1.0:第一个写在 C 库之上的 openkal 实现。一致性
  套件 86 项成立、0 项不成立、13 项未观测;缺席的接口组在链接期以符号名失败。
- `openxlings/xim-pkgindex`:`android-system-image` 改用 `xim:7zip`,`android-ndk`
  写出描述文件,新增 `apple-simulator-tools`。

## [2026.9.11.3] - 2026-09-11

### `wasm32-emscripten` 从 `planned` 到 `verified`

`mcpp run --target wasm32-emscripten` 在一个 `import std` 的源码上打印 `1-2-3`,
而工程侧**一个新词汇都不需要** —— 改一个 flag,一个为 Linux 构建的工程就能为 Web
构建。这是「加一个平台等于一次引擎改动」这个代价的第一次实测:七处引擎改动。

七处里每一处都是**前一处的失败**找出来的,而每一处都是一个**对它作者心里那些行
正确**的谓词:

  1. `to_xim_package` 里由**目标**决定载荷 —— 否则 `xim:llvm` 会回答一个 wasm 目标
  2. `XimToolchainPackage::frontendSubdir` —— 否则去 `bin/` 里找 `em++`
  3. `Triple::has_own_sysroot()`,放在**共享生产者** `host_compile_tokens` 里 ——
     第一次尝试只改了 `flags.cppm` 一个调用点,于是普通编译不再注入宿主头文件,
     而 std 模块预编译照旧注入,正是它原本失败的地方。一个决定、一个站点、三个读者。
  4. 同一个谓词放进 `resolve_link_model` —— **模型**而不是它的两条通道;那里的注释
     早就记着「只修第一条的人会看到一模一样的报错」
  5. 同一个发现的第二次:`discover_link_runtime_dirs` 把**编译器自己的**运行期目录
     放上了**产物的**链接行。这条之前的每一行里,两者是同一个目录。
  6. `host_can_serve`:第一版无条件返回 true,与它上方那些分支是同一种过宽 ——
     **目标矩阵抓到的**:`xim:emsdk` 只发布 linux
  7. `Format::Wasm` 及其机制 —— 而这一处**模块自己预言并推迟过**:「Adding
     `Format::Wasm` is deferred to whoever gives this module a mechanism for it」。
     它缺席期间,每一次 wasm 构建都会警告一个这个目标上不可能存在的 `libc++.so`。

wasm 同时加入**能力钉**(capability pin):没有别的东西能发出 WebAssembly,所以
声明一个 `gcc@16.1.0` 是一个无法被满足的请求,说出来比解析出 gcc 再在它内部失败要好。

### 两个 Android 行从 `planned` 到 `preview`

`mcpp build --target aarch64-linux-android` 产出真实的 Android 产物,工程侧除
`--target` 之外**一个新词汇都不需要**:

```
aarch64-linux-android  ->  ELF 64-bit LSB pie, ARM aarch64,
                           interpreter /system/bin/linker64
x86_64-linux-android   ->  ELF 64-bit LSB pie, x86-64, 同一个 interpreter
```

两行**共用一个钉** `android-ndk@30.0.16248370`。这不是省事,而是这条路径的全部
性质所系:NDK 不命名架构,`--target` 才命名 —— 于是每一处「谁说出目标」的缺口都
会在这里现形,而在 wasm 上都不会,因为 `em++` 只有一个目标。

**一个钉,两个层级**,而层级的差别是**执行**,不是对构建的信心。

`x86_64-linux-android` 是 `verified`:产物在平台自己的模拟器上跑起来了。
2026-09-11,linux-x86_64,API 24 的 x86_64 系统镜像 + KVM:

```
adb push <mcpp 构建出的产物> /data/local/tmp/
adb shell ./andtest          ->  1-2-3      exit 0
```

`aarch64-linux-android` 是 `preview`:构建方式完全相同,而从一台 x86_64 宿主没有
执行路径。记下来是为了下一次尝试不重复:Google 的模拟器直接拒绝异构 guest ——
`QEMU2 emulator does not support arm64 CPU architecture` —— 所以 arm64 镜像需要一台
arm64 宿主。文档给出的退路是 qemu-user 配系统镜像自带的 bionic,而准备它要用
`debugfs` 从一个 ext4 分区镜像里取四个文件,而 `debugfs` 恰好是
`xim:e2fsprogs@1.47.3` 里唯一一个构建坏了的程序(任何打开文件系统的命令都 SIGFPE,
而同一份构建里的 dumpe2fs/e2fsck/tune2fs 都正常)。那是一个生态缺陷,在索引侧有
自己的记录,不是引擎的缺口 —— 它被修好时这一行就变成 `verified`,而这里什么都不用动。

还有一条链接器告警值得记下来,因为用户会看到它而它**不是**缺陷:
`unsupported flags DT_FLAGS_1=0x8000001`。API 24 的 bionic 加载器不认识 lld 设置的
`DF_1_PIE` 位,于是告警一句,然后照常把程序加载起来。

五处引擎缺口,每一处都是前一处的失败找出来的,而每一处都**只在多目标载荷上现形**:

  1. **std 模块的预编译从来拿不到 `--target`。** `stdModuleTargetFlags` 只到达
     codegen 那一条命令,依据是「第一步要头文件、第二步要机器」。第一步两者都要:
     一个不说目标的 `--precompile` 会把标准库自己的 `#include <__config>` 解析到
     **正在构建的那台机器**上。而这个文件里早就记着同一句报错 —— 2026-08 一台
     Windows 宿主上的 `'__config' file not found` —— 同一个成因,另一条路径到达。
     现在预编译从两个来源里**有机器的那一个**取:`stdModuleFlags` 非空时它是
     `stdModuleTargetFlags` 的超集,所以取它就不会让 `--target` 上两次命令行。
  2. **`-D__BIONIC_CTYPE_INLINE=`。** bionic 把 `isalnum` 一族声明为 `static
     inline`,而 libc++ 的模块面用 `using std::isalnum` 导出它们 —— using 声明不能
     导出内部链接的名字,于是预编译一次性在 14 个名字上失败。范围限定在 std 模块
     上:被满足的规则是「从模块里导出」,而一个直接 `#include <ctype.h>` 的翻译
     单元有权拿到 bionic 的 inline 定义。`xim:android-ndk` 自己的安装期自检从另一个
     方向得到同一个结论。
  3. **「自带 sysroot 就什么都不告诉它」比实际强了一个 token。** 那个提前返回
     站在 `host_compile_tokens` 里「THE TRIPLE, SAID OUT LOUD」那一段**之前**,而
     那一段讲的是相反的规则、理由相同:一个普通 clang 不被告知就为它自己所在的
     机器发码。两句话各自对它自己的对象是对的 —— **体系**是载荷的、不可重建;
     **是哪个目标**仍是 mcpp 要说的。报出这件事的是模块加载器而不是任何一次编译:
     「AST file 'std.pcm' was compiled for the target
     'aarch64-unknown-linux-android21' but the current translation unit is being
     compiled for target 'x86_64-unknown-linux-gnu'」,后面跟着八条级联的
     「use of undeclared identifier 'std'」,而读者先看到的是后者。
  4. **链接行同样没有目标。** 两条链接分支都被跳过,而它们携带的东西被跳过是对的:
     C 库、C++ 运行期、crt 对象和加载器全在 SDK 里,驱动自己会找。它**不能**猜的
     是找哪一个。落空的结果是目标的对象与宿主的启动文件链在一起:六个宿主对象,
     每一个都由一个以为自己在为本机构建的驱动解析出来。新增的第三条分支只放
     `crossTarget`,别的什么都不放。
  5. **`discover_link_runtime_dirs` 的闸在错误的时刻求值。** 那个闸本身是对的 ——
     它拒绝为自带 sysroot 的目标报告这些目录 —— 而它跑在**探测期**,比目标被赋值
     更早,那时 `targetTriple` 还是宿主的。产物是揭发它的东西:一条 Android 链接行
     上带着 `-L <ndk>/.../prebuilt/linux-x86_64/lib/x86_64-unknown-linux-gnu`,
     最后一段是本机的 triple,由 `root / "lib" / targetTriple` 产生 —— 那个字符串
     写着被问出来的那个问题。

还有两处**产物检查**把一个正确的产物判成了缺陷,而两处的形状相同:一条对**面向
宿主**的产物为真的规则,施加在一个交叉产物上。

  - **hermetic 链接检查**把 `/system/bin/linker64` 算成「sandbox 之外」。它是这个
    函数检查的所有路径里唯一**不在本机解析**的那一个:它被记进产物,由**设备**在
    加载时读取,而 Android 的这条路径由 ABI 规定,不可能在任何载荷里面。消息对
    它看到的东西是准确的、对它的含义是错的 —— 这是更难的那一种,它点名了一条确实
    在 sandbox 之外的真实路径,并邀请读者去重装一个与此无关的 glibc 载荷。
  - **runtime 闭包校验的 rule B**拿产物的 `PT_INTERP` 与**宿主的** `RuntimeBinding
    glibc@2.44` 相比,报「one process cannot mix runtime payloads」—— 一句关于一个
    永不会存在的进程的真话,接着建议一个帮不上忙的 SubOS。上方那个 linux/glibc
    闸拦不住它:Android 的 triple 的 `os` **就是** `linux`,这是刻意的。

Android 同时加入**能力钉**,而它的理由与另外三个都不同。那三个被拒绝是因为工具链
发不出那个**格式**;一个普通 clang 发 aarch64 ELF 完全没问题。它拿不出来的是
**体系** —— bionic 的头文件、按 API level 的存根、加载器路径都在 NDK 里,没有任何
包能把它们加到另一个编译器上。

### `host_can_serve` 不再把「Linux」编译进引擎

这一行此前对自带 sysroot 的目标返回 `mcpp::platform::is_linux`,而它自己的注释就
写着这个判断的失效条件:「When a darwin or windows NDK lands in the index —
upstream publishes both — this is the one line that changes.」它落地了,所以这就是
那一行。

同一个 goal 的两半随即互相矛盾:索引把载荷发布到三个宿主,而引擎在其中两个上
**把这一行从 `toolchain list` 里删掉**。症状不是一个错答案而是一个**缺席的**答案 ——
macOS 上 `mcpp build --target wasm32-emscripten` 报了一个这张表认识的目标「未知」,
正是 `planned` 这个层级存在的目的所要避免的事。

两半都不是它被发现的地方。`scan (macos-arm64)` 与 `scan (windows-x86_64)` 在**格数**
上失败 —— 测到 24 格、表里声明 25 格 —— 而那唯一缺的一格点名了这一行。一个按宿主
跑、拿一张入库的表作判据的 job,是这个仓库里唯一能看见**一行消失**的东西,因为其他
每一处检查问的都是它已经拿到的那一行。

那条闸的单测同样是**在一台宿主上由算术为真**:它写的是
`EXPECT_EQ(host_can_serve(*wasm), mcpp::platform::is_linux)`,而在 Linux 上
`is_linux` **就是** `true`。一个期望值等于它所运行的宿主的判据,报不出另两个宿主上
的变化。现在它无条件断言,并且补上了「这个谓词仍然说得出『不』」那一半。

### 模拟器是一行,不是一个 runner

一次 iOS 模拟器构建是**另一个目标**:它自己的 SDK(`iPhoneSimulator.sdk`)、自己的
对象,取 `-mios-simulator-version-min` 而真机取 `-miphoneos-version-min`。此前它
无法被拼写,而设备那一行的注释把反对意见写反了 —— 反对的是**没有**一个单独的行,
而不是有。

`env = "sim"` 给出 `aarch64-ios-sim` 与 `x86_64-ios-sim`,也就是 Rust 的
`aarch64-apple-ios-sim` 减去这张表本来就省略的 vendor 段。Apple 自己的
`-simulator` 拼法也解析到同一行 —— clang 打印的 effective triple 带的是那一种,而
一个把它粘回来的读者不该被告知 mcpp 从没听说过它。

两个架构都有,理由与 Android 那一对相同:模拟器跑**宿主的**架构,所以一行会描述
一半机器跑不了的模拟器。

两行都是 `planned`,而阻塞项与设备行是同一个**许可**问题,不是一个载荷问题:NDK 是
Apache-2.0、Emscripten 是 MIT,而 iPhoneOS 与 iPhoneSimulator 的 SDK 在 Xcode 里,
两者都不可再分发。它们今天买到的是:`mcpp build --target aarch64-ios-sim` 答
`tier-planned` 并点名那一行,而不是答 `unknown target` —— 后者是假的。

### API level 的默认值取自载荷,而「不写」不是一个合法答案

`min_platform_version` 此前在项目没有声明 `min_api_level` 时返回空串,注释写的是
「the NDK's own default, which clang supplies」。那句话从未被验证,而且是错的:

```
--target=aarch64-unknown-linux-android   (无级别)
sys/cdefs.h:365:2: error: Unversioned target triples are not supported!
```

bionic 直接拒绝一个不带版本的 triple,所以级别是**强制**的,一个从没听说过 API
level 的工程也需要一个。于是问题变成这个数字从哪里来。不是一个编译进来的常量:
这个仓库已经记过不止一次,一个写进注释的版本号会变成一个写进诊断的版本号,再变成
某人 install 命令里的版本号,而 NDK 的下限随 NDK 移动。载荷自己回答 ——
`meta/platforms.json` 是上游自己声明的支持区间,r30 是 `{"min": 21, "max": 37}` ——
于是一个更新的 NDK 靠**被安装**改变这个默认值,而不是靠被编辑进这个文件。

读不到时返回 0,由调用方转成一个点名 `min_api_level` 的拒绝。一个**猜**出来的级别
比这个拒绝更坏:它决定哪些 bionic 符号存在,所以猜会产出一个在这里链接得上、在
设备上加载不起来的产物。

同一句错误假设在 `llvm_triple()` 的注释里还有**第二份**,也一并改掉了。

### 一个裸 `aarch64-linux` 永不被补全成 Android

Android 那两行与 `aarch64-linux-musl` 落在同一个 `arch-os` 前缀上,因为它的内核
**就是** Linux —— 那正是树里每一处 Linux 形状的答案对它都成立的原因。这不使 bionic
成为一个没有命名 C 库的请求的候选:它有不同的加载器路径、不同的 SDK 和一个 API
level。

这件事在两行离开 `planned` 的那一刻变得可达:`aarch64-linux` 于是有了**两个**受支持
的兄弟行并解析为 ambiguous,而在此之前它补全成 `aarch64-linux-musl`。这个二义性的
两种结果都是错的 —— 拒绝一个有显然答案的请求,或者用 bionic 回答它。

也从 `siblings` 里排除,不只是从 `supported` 里:那个列表是诊断打印的东西,把
`aarch64-linux-android` 提供给一个输入了 `aarch64-linux` 的人,是在建议他为另一个
平台构建。一个**写出来的** `aarch64-linux-android` 永远到不了这个循环 —— 显式的 env
在上面就返回了,这条规则是「作者自己的拼写是一个请求而不是一个缺口」。

### effective triple 里的 API level 现在能被解析回来

`Target aarch64-linux-android -> aarch64-unknown-linux-android21` 是 mcpp **自己
打印**的一行,而把它粘回去得到的是 `unknown target`:env 段的匹配写的是
`k == "android"`,而 API level 骑在那一段上。下面 msvc 那条分支为同一个理由早就带着
同一条注释(`…-windows-msvc19.44.35211`);Android 是同一个形状,被漏掉了。一个前缀
匹配覆盖全部四种拼法:`android`、`android21`、`androideabi`、`androideabi21`。

### 一个按目标付费的机器级扫描,17948ms → 4ms

`mcpp test` 在这台机器上从约 3 分钟变成投影 33 分钟,而根因不是回归而是**一直
存在的形状**被一次大载荷安装放大了:

```
mcpp build   loader-tags 阶段    170ms     一个 21 MB 二进制
mcpp test    loader-tags 阶段  17948ms     108 个二进制、2.4 GB
```

而且在测到的每一个目标上都**平的** 17.9 秒 —— 所以代价是**整个产物集合**而不是
正在构建的那一个。`mcpp test` 每个目标驱动一次后端,于是 110 个目标付了 110 次。

`check_dlopen_surface` 会对**每一个已链接产物**做完整 `inspect_elf_runtime` 去收集
SONAME,而这发生在它发现「surface 是空的」**之前**。它每次写下的记录都说
`members=0, walked=0`。而那些产物全是**可执行文件**,按构造不可能有 `DT_SONAME`。

两处都修了,而值得命名的是形状:**昂贵的工作跑在了那个使它变得不必要的便宜判据
之前。** 记录照旧发布 —— 一个会消失的字段比一个说明自己为何为空的字段更坏。

### `min_api_level`,复用 `macos_deployment_target` 已有的那套机制

Android 的 API level 在**交给编译器的** triple 里(实测:
`clang -target aarch64-linux-android21 -print-effective-triple` 答
`aarch64-unknown-linux-android21`),而它**不该进规范 triple**:mcpp 维护自己的目标
词汇并映射到编译器目标,而 macOS 早就是这个形状。

```
[target.aarch64-linux-android]
min_api_level = 24
```

规范 triple 保持 `aarch64-linux-android`(它命名输出目录、`cfg(env=)`、ABI tag);
级别由 `llvm_triple()` **已有的那个参数**拼进 effective triple;而它进**指纹** ——
级别决定哪些 bionic 符号可见,所以两个级别是两个 ABI,绝不可共用一个构建目录。

字段名取自 Android 自己的词汇:NDK 的 CMake toolchain 把 `ANDROID_PLATFORM` 记载为
「the minimum API level supported by the application or library」。`ndk_api_version`
被否掉有两条理由:「version」不是 Android 的用词(是 **level**),而 `ndk_` 命名的是
**工具链**,可一个 NDK 服务一个级别**区间** —— 用 NDK 命名会把这个区分重新弄混。

指纹里那个槽因此从 `macosDeploymentTarget` 改名为 `minPlatformVersion`:一个目标
要么是 Apple 要么是 Android,所以一个槽装不下两者,而两者回答的是同一个问题。改名
不额外增加任何重建 —— mcpp 版本本来就在这个键里。

### 能力钉的理由必须属于它自己那一行

`prepare.cppm` 的注释早就把规则写明了:「一句话覆盖两者,就会对其中一个是错的 ——
PE+musl 目标不是裸机,而一个被告知它是裸机的读者会停止阅读。」而我加了第三行却
没有加第三条理由,于是那句话对新来的那一行成了错的。

实测:`--target wasm32-emscripten` 声明 gcc 时**拒绝是对的**,而解释是「No gcc
payload emits a PE with a musl C library」—— 一句关于另一行的、本身为真的话。

**而那个闸问错了问题。** 它测 `family != Llvm`,这在「每个能力钉行都钉 llvm」时是
对的。`wasm32-emscripten` 钉 `emsdk@6.0.9`,而 emsdk **归一到 llvm 族**(因为
`em++` 就是 clang)—— 所以声明 `llvm@22.1.8` **通过了这个闸、从未被拒绝**,并为一个
它发不出来的目标解析了通用 llvm 载荷。判据现在是**那一行自己的钉**,也就是这一行
一直在回答的那个问题。

**然后同一件事发生了第二次。** Android 这一行拿到钉、成为能力钉行,而理由链仍是
三条臂,于是它被解释成了 PE+musl 那一句 —— 与上一段记的一模一样的错答案,经由
一模一样的路径:第四个情形落进了一个按第三个情形写的 `else`。

所以修法不是再加一条臂。最后那条臂现在**点名它自己那一行**(`is_pe() && is_musl()`),
而兜底句是通用的:「This row's toolchain is the only one that can emit the target at
all.」以后新增的能力行拿到的是一句**不够具体**的话,而不是一句**假**话。

`tests/e2e/640` 现在钉住九条:四行各自的句子(裸机、PE+musl、wasm、Android)、
「声明 llvm 也必须被拒绝」这个缺口在 wasm 与 Android 两处、收尾那句要点名本行的钉,
以及**第六条是穷举的** —— 前面每一条都是有人想到了那一行才写下的,而两次缺陷都是
**没人想到的那一行**掉进了兜底,任何按行写的测试都抓不到。第六条从引擎自己的词汇
里取出每一个带钉的行,声明一个不是它的钉的工具链,并断言 PE+musl 那句话恰好出现
在一行上。实测:34 个目标里 17 个是能力钉行,PE+musl 出现 1 次。分母取自
`toolchain list`,所以明天新增的一行不需要编辑这个文件就已经在里面。

### 解析行里说出**是哪个载荷**回答的

`emsdk@6.0.9` 归一到 llvm 族 —— `em++` 就是 clang,而第四个 family 值会是对编译器
的假陈述。代价是那行输出读作 `Resolved llvm@6.0.9`:与真正的 `xim:llvm` 无法区分,
而且不是用户输入的东西。`mcpp toolchain list` 有同样的问题,而矩阵扫描**每族只取
一个**工具链,所以一台宿主上两个 llvm 族的载荷无法都被枚举。

族与载荷是两个问题:

```
族      这个编译器说哪一套 flag 词汇?     llvm
载荷    哪个归档提供它?                   emsdk
```

`to_xim_package` 早就从目标回答了第二个;新增的字段只是让它**能被说出来**。空值
表示「该族自己的载荷」,也就是除这两行之外的每一行 —— 所以没有任何既有输出改变。

### 四段式拼法被接受

`em++ -v` 传给它自己 clang 的是 `-target wasm32-unknown-emscripten`,rustc 的表里
也是这个拼法。拒绝每个别的工具链都会打印的那个形式是纯 UX 代价。`parse()` 现在接受
它并规范化,而 `str()` 两边都返回三段式 —— 这才是让输出目录、`cfg()` 和 ABI tag
保持单值的东西。

### 那条 EOL 的 distro 腿换掉了

`debian-11` 从 2026-09-11 起以 `E: Release file ... is expired` 失败 —— bullseye
已经 EOL,而它 security suite 的元数据过期了。这是发行版的属性而不是本工作流的,
而 `-o Acquire::Check-Valid-Until=false` 只会让它安静下来并留着一条「对着没人维护的
元数据测试」的腿。

换掉时顺手测了一件事:debian 11 与 ubuntu 20.04 **都是 glibc 2.31**,所以这条腿
原本要覆盖的「更老的 glibc」**早就被上面那条 ubuntu-2004 腿覆盖了**。bookworm 的
2.36 落在那个 2.31 与 debian-testing 的滚动版本之间,所以这条腿现在盖住了矩阵原本
没有的一个点。


## [2026.9.11.2] - 2026-09-11

### 扫描器读到了注释里面,而且是双向的

**报告的那半。** `/*` 单独占一行、下一行是 `module (`,那一行被当成模块声明匹配,
四行普通 C++ 被拒绝(#606)。报告把它二分到「2026.9.7.1 之后的回归」。实测:
`git log -S` 在 `src/modgraph/scanner.cppm` 上返回**零个**曾添加块注释状态的提交 ——
它从来没有过。2026.9.9.1(#594)加的畸形名拒绝是**对的**,二分定位到的是缺陷**变响**
的时间。

**没被报告、而更坏的那半。** 名字合法时那条拒绝不会触发,结果是:块注释里的
`export module y;` 让一个普通 `.cpp` 被记录成 `gcm.cache/y.gcm` 的**生产者**,承诺一个
编译器永不写出的 BMI。真正 `import y;` 的文件于是被告知 `imports must be built
before being imported` —— 一个并不存在的顺序问题,而真正的提供者从未被查找。

**以及反方向。** `// R"(` 让 raw string 那一遍进入它出不来的状态,把之后每一行都
抹空到一个永不出现的 `)"`;`import x;` 对扫描器不可见而对编译器可见。**那是一条
缺失的依赖边** —— 并行下的构建顺序竞争,重试就好,比报告的那条更坏。`/* */ import
x;` 同样被漏掉,是报告没有提到的第四个错答案。

根因是一段被当成已完成的论证,写在源码注释里:「普通 `"..."` 字符串故意原样保留:
匹配器只在 trim 后**以关键字开头**的行上触发,而字符串体只有跨行(即 raw string)
才做得到这件事。」前提成立,枚举少了一个 —— **块注释也能**。

修法是**一遍走三个状态**:代码、块注释、raw string 互斥,由先出现的那个开启符决定,
这是任何固定顺序的分遍都表达不了的。判据八条(`tests/e2e/639`),其中两条是
「原本就对、不能弄坏」的:`/* */ import x;` 必须**看见**那个 import(否决「跳过任何
以 `/*` 开头的行」这种哑修法),`"a /* b"` 必须**不**开启注释。拿已发布的
2026.9.10.2 对照:八条里六条变红。

### 一个两 token 的开关丢掉了它的开关

`windows = "msvc@system"` 下,一个带 `host-module` 构建依赖的包在编译构建程序时失败:

```
c1xx: fatal error C1083: Cannot open source file:
  'huxerui.rules.sources=...\huxerui.rules.sources.ifc'
```

`cl.exe` 把模块引用读成了**源文件名**。成因是 host-module 的 flag 收集**按 token**
去重,而它是为唯一一个「单 token 且幂等」的家族写的 —— GCC 的 `-fmodules`:

| 家族 | useFlags | token |
|---|---|---|
| GCC | `-fmodules` | 1,幂等 |
| Clang | `-fmodule-file=<name>=<path>` | 1,唯一 |
| MSVC | `/reference`, `<name>=<path>` | **2,第一个合法重复** |

内层 host module 追加时,`/reference` 已由内置 `mcpp` 模块放进列表 → 被跳过,只追加
了对的后半。Clang 按构造免疫(一个词,永不等于已有元素),所以缺陷专属于那唯一一个
在 Windows 上能在 c++20 达到 `import std;` 的工具链选择(#604)。

**逐字追加,不再去重。** 被替换的那句注释说明了这个过滤器的全部价值:「repeating it
is harmless but noisy」—— 它买的是 argv 整洁,付的是坏命令行。按逻辑模块名去重、
或按连续子序列去重,两者都正确,而两者都是为同一个装饰性目的**新增一条规则**。规则
被删掉了。

另加 `mcpp::toolchain::orphaned_reference`:一个 `<name>=<path>` 前面没有开关时,
在命令跑之前拒绝并说明,而不是从 cl 的 C1083 里去反推。这是纵深防御而不是修复本身。

### `import std;` 的档位问的是 STL,不是碰巧到达它的那个编译器

clang 在 Windows 上回落到 MSVC STL 的 `std.ixx` 时把 `importStdMinLevel` 硬编码成
23,于是一个 c++20 工程在 Windows 上被拒绝,而同样的源码在 Linux 的 GCC 16.1、
Linux 的 llvm 22.1.8 和 macOS 上都能构建(#603)。

那段注释把理由说对了 ——「`tc.version` 是 clang 的,所以它回答不了 cl banner 的问
题」—— 却从中得出了错的结论。**照原样调用已有探针会更坏**:那会拿一个 clang 的版本号
去和 MSVC 的 19.38 门槛比,clang 20.x 侥幸通过、clang 19.x 错误地答 23,两个答案都
来自问错对象。

真正有约束力的版本在**刚刚选中的那个模块源文件的路径里** ——
`<VS>/VC/Tools/MSVC/14.44.35207/modules/std.ixx` —— 而 toolset `14.<N>` 与 cl banner
`19.<N>` 配对,所以现有的 `>= 38` 谓词原样迁移。新增
`std_module_min_level_for_stl(path)`,**两条路径都调它**;单测断言对一个规整的安装,
两种形态给出相同答案 —— 否则这次改动就是对唯一被验证过的那条路径的静默行为变更。

### `[build] default_jobs` 有了读者,`default_backend` 被删掉

两个键都被解析、都没有任何消费者(#564)。它们要的是**相反**的答案。

`default_jobs` 接上:它是三级优先级里唯一能承载**机器事实**的一级
(`MCPP_JOBS` > `[build] jobs` > `default_jobs` > 0)。`--jobs` 每次调用都要重说,
`[build] jobs` 是按包的而 `[workspace.build]` 正确地拒绝它,所以别无他处。它以
**参数**而不是 config import 的形式到达 `resolve_jobs`,因为那个函数刻意只依赖
manifest 和宿主。它**同时**约束 `mcpp test` 的并发,这一点被明写进文档 —— 一个键
两种行为必须明说。单测断言的是**顺序**而不是接线:只设全局值再读回来的夹具,在参数
被接到 `MCPP_JOBS` **之上**时同样会通过。

`default_backend` 删掉:`BackendKind` 有两个值而 `src/build/` 只有一个后端实现,
这个键承诺了一个不存在的选择,而默认值 `"ninja"` 让它看起来是实现了的。四个 e2e
夹具和一个 CI action 各自持有一份生成文件的副本,都同步了。

### bench 的 hub 检查从写下起在 CI 里跑过零次

`matrix.json` 给 mcpp 工作负载写的 hub 是 `modules/platform/src/platform.cppm`,而那个
工作负载是一个**历史** mcpp,该文件在其中位于 `src/platform/platform.cppm`(#599)。
三个 cell 的每一个扰动场景都会报 `skipped` 而 job 照常绿。

报告发现两个缺陷,实际有三个,而第三个吞掉了前两个:**`.github/workflows/` 里没有
bench workflow**,也没有任何 job 检出 submodule。所以 233 自己那句理由 ——「bench
workflow 会检出 submodule 并跑这个测试」—— 是假的。

三处都修:hub 路径按 pin 重读(并在 `matrix.json` 里记下「hub/body 属于 pin 而不属于
本仓库」),`uninit` 分支在 `CI=true` 下**失败**而在本地打印提示(两类读者的答案相反),
以及 `ci-linux-e2e.yml` 的两个 shard 都带上 `submodules: recursive` —— 三个 pin 合计
2232 个 tracked 文件、不到 10 MB 源码,而且这里什么都不构建。

### 暂存对被分派的格式是**服务**,不是前置条件

`mcpp pack --format <name>` 在分派之前无条件先暂存一次,而暂存失败就让整条命令失
败。对 `--format tar` / `--format dir` 这是对的 —— 暂存树**就是**产物。对一个**被
分派**的格式,它是提供方可能要、也可能不要的一项输入,而把它当成前置条件,会让
「内建打包被拒绝」的任何目标上,**所有**被分派的格式都变得不可达。

实测(macos-15,mcpp 2026.9.11.1):`mcpp pack --format app` 根本到不了分派 ——
`pack::run` 会直接拒绝一个 Mach-O **程序**,因为内建的闭包走的是
`LD_TRACE_LOADED_OBJECTS`,那是 glibc 的机制,dyld 不认它、而是**直接把程序跑起来**。
那条拒绝对内建归档是正确的,却对「一个 `.app` 打包器能不能工作」什么都没说 ——
一个只点名一个程序的打包器根本不需要走闭包。**引擎在回答一个提供方没有被问到的
问题。**

所以失败现在是**带着原因继续**而不是被吞掉:原因作为 warning 印出来,
`pack_stage_dir` 保持为空,`${mcpp.stage_dir}` 于是在展开处带着那条原因拒绝。读树的
提供方拿到精确诊断,不读树的照常走完。没有任何东西被静默降级 —— 变的是**由谁来做
这个决定**。

`BuildOverrides::pack_stage_reason` 是那条原因的通道。没有它,一个明明在打包的构建
会读到「this build is not packaging」,而那句话会把成员作者引向错误的方向。

⚠️ 这条修复是由 CI 在 macOS 上第一次真的跑 `dist-apple` 才暴露出来的。在那之前它
只有 plan 级断言撑着,而 plan 级断言说的是「闸对了」,对「工具接不接受成员渲染出来
的东西」一个字都没说。


## [2026.9.11.1] - 2026-09-11

### `mcpp pack --format <name>` 分派到包,而引擎里不再需要住进任何一种分发格式

`tar` 与 `dir` 回答的问题,和 `msi` 与 `appimage` 回答的问题是同一个 —— 输出取什么
形状 —— 所以它们是一个 flag 的取值,而不是第二个 flag 的开端。分界是:`mcpp pack`
拥有机制,以及那一种通用格式(一个解开就能跑的归档,它不需要知道任何别人的发布);
其余每一种格式都住在包里。dpkg 的 control 字段、AppImage 的 runtime、WiX 的 schema、
Apple 的公证,其中任何一个被绑进引擎,都会把一次 mcpp 的发布耦合到一次 mcpp 并不控制
的发布上。这与本项目早已为语言做过的论证是同一个 —— Slang 被支持,而引擎里没有它的
名字。

三样与格式无关的东西被加进引擎,「与格式无关」正是判断某样东西该不该进引擎的判据:

- **一棵 `artifact` action 可以消费的暂存树。** `mcpp pack` 一直在算它 —— 依赖闭包,
  过了 strip 策略、调试信息拆分与 `include`/`exclude` —— 然后把它压掉,目录就没了。
  `${mcpp.stage_dir}` 把它暴露出来。它是一个 **bundle** 树(`bin/`、`lib/`、可重定位),
  这正是 AppImage、`.app`、`.msi` 要的形状;要一棵 FHS 树的格式(`.deb`、`.rpm`)自己
  负责重排,因为一个文件该落在哪个目录是那个格式的知识。
- **`[package]` 的其余字段进入构建程序。** `MCPP_PKG_VERSION` / `_DESCRIPTION` /
  `_LICENSE` / `_AUTHORS` / `_REPO`,以及对应的 `mcpp::package_*()`。每一种安装包格式
  都要写版本号;在这之前,项目只能把版本号在成员自己的 options 里再写一遍,而那份副本
  会与 `[package]` 漂移,且没有任何东西能发现。
- **`--format` 经图解析它的取值。** 包用 `mcpp::provides_pack_format("<name>")` 声明,
  `--format <name>` 在解析后的依赖里找到提供方并把暂存树交给它。未知取值点名**当下确实
  可用**的那些,而不是一份固定清单,并且这次拒绝发生在任何东西被编译之前。

**无条件声明,有条件提交。** 这是整套分派最承重的一条规则,也是最容易被成员作者写错
的一条 —— 因为写错了对作者自己仍然照常工作:他永远传的是自己那个格式。声明必须不加闸,
否则引擎永远回答不出「这张图提供哪些格式」;提交必须加闸,否则普通 `mcpp build` 会多出
一条它不该有的边。对一个谁都没为之提交的格式,mcpp 会拒绝并点名,而不是报告一次「什么
包都没产出」的成功打包。

**`mcpp pack --format <name>` 会 prepare 两次,而两次之间没有任何值被重新推导。** 一条
`artifact` action 是一条 ninja 边,而暂存树是 mcpp 在链接**之后**产出的,所以这棵树不
可能成为构建出它自己那一次 pass 的输入。第一趟收集声明并拒绝未知格式;随后是构建与暂存;
第二趟设上 `pack_format` 与 `pack_stage_dir` 并构建提供方提交的那条边。第二趟用的三元组
与暂存路径,都是第一趟和 `make_plan` 已经回答过的 —— 重新推导一遍会得到那种「在作者所有
机器上都一致、只在他没有的那台上不一致」的缺陷。

**build.ninja 的头行多了第四个字段 `dist=`,而快路径要求它读作 `none`。** 格式故意
**不进指纹**:进了就要为「把一棵已经构建好的树打成包」付一次全量重编。于是两张图落在同
一个目录里,而 `target/<triple>/<fp>/build.ninja` 是被两条快路径回放的共享可变状态 ——
这正是这一行上另外两个字段(`graph=`、`accel=`)已经各自记过一次的那种失败。判据放在
单元测试里而不是端到端:实测(2026-09-11)即使忽略这个字段,pack 之后的普通构建也会因为
更早的一个新鲜度条件而重新生成图,所以端到端断言无论字段是否生效都会通过,连字段被删掉
都照样通过。

**`${mcpp.stage_dir}` 在两种位置上是拒绝而不是空展开:** 本次构建不在打包时,以及
role 不是 `artifact` 时。一个空路径仍然是命令接受的 token,而工具随后读到的是构建目录
根 —— 那个目录存在,所以这个错误会产出一个看起来合理的产物而不是一条诊断。实测过的原型
是那个「有效的、空的、52 KB 的安装包,并且没有任何诊断」。

写了 `${mcpp.stage_dir}` 的 action 会自动获得一条对 `<暂存树>.stage-manifest` 的依赖
(一个兄弟文件,永不是成员,所以它不会跑进任何人的安装包里)。依赖由引擎添加,因为「用
了」本身就意味着「依赖」:没有它,这条边只在链接产物变化时才变脏,而一个闭包多出了某个
依赖的共享库、同时程序自己的字节没变的情况,会把上一次的可分发物原地留下并报告为最新。

构建程序协议升到 v9(`mcpp:pack-format=`)。这条指令带非空 `tag`,因此会随构建程序的
缓存记录一起被回放 —— 读它的那一趟是 `mcpp pack`,而那从来不是一个项目的第一次构建。

文档:`docs/10`(`--format` 那一个轴)、`docs/30`(三类成员的分类表、新占位符与新访问器)、
`docs/31`(分发成员的六条约束),中英双份。


## [2026.9.10.2] - 2026-09-10

### dlopen 面检查:不适用的那一趟也会发布记录,并且不会盖掉已经量出来的答案

`check_dlopen_surface` 有多条提前返回:绑定非 hermetic、设置了 `allow_host_libs`、
本次构建不产出程序、本次构建没有链接产物。它们都直接返回、什么都不写,于是「没适用」
与「没检查过」读成同一个——这正是本仓库记下次数最多的那种失败,而它出现在一条为消除
这种失败而写的检查里。(非 Linux 目标仍然不发布记录:这条记录是 ELF 形状的,对一个
本次构建根本不产出的格式给出空答案是另一种混淆。)

它不止是少一句话。记录有两份副本,寿命相反:sidecar 跨调用存活,而
`resolution.json` 由 `prepare_build` 在每次调用开头从空对象重写。后端按「趟」运行,
一次调用可以驱动它不止一次(`mcpp test` 先构建库、再链接测试程序),只链接依赖的
共享库的那一趟没有程序,这个问题本就不归它答——而它同样决定了**文档指定的查看
位置**里最后剩下什么。

现在这四条提前返回都发布一条带 `reason` 的记录;并且当同一 key 下已经有一次真实读数
时,不适用的那一趟把它**重新发布**,而不是用空白覆盖。key 由契约哈希、SubOS 戳记
与 host-libs 策略构成,不含链接单元,所以同 key 的读数仍然是关于这个 farm 和这个
策略的;key 变了本来就会先清空记录。

**测量到什么,以及什么没有被复现。** 沙箱里用发布的 2026.9.10.1 跑
`.agents/docs/2026-09-10-596-verify.sh`:A/B/C 三节通过,D 节报
`resolution.json has no runtime.dlopen_surface`,那一次注册表是冷的——依赖是在同一次
运行里装上的。注册表转热之后,同一份脚本、同一个发布二进制、同一个沙箱,D 节通过并
打印 `dlopen_surface examined 15 of 15 members`。因此「哪一趟的顺序产生了那次缺席」
并没有被复现;这里修的是**能够产生它的那条代码路径**,以及它此后不再能产生它。

不变量由单测陈述(`DlopenSurfaceRecord.ANonAnswerRepublishesTheAnswerAlreadyOnFile`):
没有端到端形状够得着它——它需要同一个输出目录上的两趟,且第二趟必须是不适用的那一趟。
验证脚本同时补上对应判据:发布出来的非答案带 `reason` 时按失败计,否则同样的覆盖下次
仍会被读成通过。

## [2026.9.10.1] - 2026-09-10

三条改动来自同一次排查(#596):一个 SYCL 工程构建全绿、运行时以退出码 134 终止且
不打印任何异常文本。触发原因在生态侧(适配包的 farm 少了一个驱动库),但**它之所以
以最难排查的形态出现,原因在 mcpp 这一侧**,而且有两条独立的缺口。设计记录见
`.agents/docs/2026-09-09-dlopen-surface-and-two-unwinders.md`。

### 依赖为 dlopen 发布的那个面,现在会被走一遍

运行期闭包检查从产物出发沿 `DT_NEEDED` 走。一个包通过 `runtime.library_dirs` 发布的
库之所以存在,正是因为有东西要 `dlopen` 它 —— 没有任何链接边指向它,所以它**按构造**
在那条闭包之外,不是被漏掉。实测:一个 25 个成员的 farm 里有两个根本加载不了,而构建
零诊断。

`mcpp build` 之后会单独走这个面,把每个成员自己的 `DT_NEEDED` 按产物真实的搜索路径
解析一遍,并区分三种读数:解析到(静默)、farm 里存在但链接悬空(机器没装驱动,静默)、
到处都不存在(打包缺口,警告)。中间那一行是这条检查是**警告而不是错误**的原因。

完整结果发布在 `resolution.json` 的 `runtime.dlopen_surface`,含两个分母
(`members` / `walked`)—— 一个构建失败的 farm 枚举出零个成员,否则「没有发现」与
「什么都没检查」读起来一模一样。

判据要落在**产物真实的搜索路径**上,这一点花了三次修正才对(全部是假阳性,且都要
先有一个带共享依赖的工程才看得见):产物 `DT_RPATH` 首位的 `$ORIGIN` 不在
`runtime_search_dirs` 里,而共享依赖就部署在可执行文件旁边;不产出程序的计划没有
可判的面(适配包自己是 `kind = "lib"`);以及 **SONAME 不是文件名** —— mcpp 链出的是
`bin/libopencl.so` 而它的 SONAME 是 `libOpenCL.so.1`,别名稍后才出现。

### 链接行上出现第二个 C++ 运行时时,进程只保留一个 unwinder

设备编译器按 libstdc++ 配置的 lane(SYCL、HIP)会把 libstdc++ 放上链接行,而产物
自己静态链接 libc++。此前的注释断言「可执行文件的静态运行时已经是 local 的」——
前提对(链接器只导出被加载对象引用到的符号),结论错:**当被加载的对象确实引用它们时,
链接器就把它们放进 `.dynsym`**。实测 89 个导出符号,其中 68 个同时由 libstdc++ 或
libgcc_s 定义。

静态归档只贡献被引用到的成员,所以这种抢占按构造是部分的:libgcc 的 18 个 `_Unwind_*`
入口点里 10 个来自产物、8 个仍在 libgcc_s(含 personality 例程要用的访问器)。
于是一次抛出被两个 unwinder 分着处理,`__gxx_personality_v0` 越过三帧之上一个本应命中
的 handler 调用 `__cxa_call_terminate`,而 `__verbose_terminate_handler` 为了打印
异常类型的那次 rethrow 又终止一次 —— 于是一个字都没印出来。

现在这类链接改用 `--unwindlib=libgcc` 并用 `--exclude-libs` 挡住静态归档的导出。
libgcc_s 本来就在进程里(libstdc++ 需要它),所以这一步只点名一个已有的库。
链接行上没有第二个运行时的构建一字节不变。

实测(同一台机器、同一份源码、两种情形):修改前退出码 134 且无输出;修改后
`sycl: no usable device: ...` / `device unavailable`,退出码 1;设备可用时两者都是
`12 24 36 48`。**顺带推翻了示例里一条写下来的结论** —— 设备镜像不匹配的那次抛出
并非拦不住,它拦不住只是因为 unwinder 是坏的。

### 构建程序的对象不再进入依赖的映像

`role = "object"` 的 action 在没有点名 target 时按「每一个链接映像」附着,而这句
一直被读成「计划里的每一个链接单元」—— 其中包含**依赖贡献的共享库**。实测:
`compat:opencl` 的 ICD loader(一个纯 C 库)链完带着 `saxpy_device` 和 37 个
`sycl::` 实例化,导出 193 个符号而它自己的 API 只有 154 个,进程里于是有两份岛。
`LinkUnit::dependencyOwned` 现在区分「本包产出的映像」与「依赖贡献的映像」。

这条一直潜伏着:直到 SYCL 工程第一次有了共享依赖才被激活。

### 重复符号检查按符号绑定分流

`DynamicSymbol` 只记了类型不记绑定,于是 vague-linkage 定义(模板实例、inline
函数、vtable —— C++ ABI 要求每个映像各发一份、由加载器统一)被算成了第二个提供者。
`hide_static_cxx_runtime` 的注释早就写下了这条规则,但上一层没有任何东西执行它。
现在绑定被记录,weak 定义只计数不算冲突,而且**计数会被打印** —— 否则「干净」读起来
就等于「没看」。

同样是被那 68 条真冲突盖住的:修好噪声之后才看得见噪声盖住了什么。

### 重复符号警告会说出 unwinder 的真实后果

该警告此前把后果一律描述为「库自己的那份副本不会被调用」。对 `_Unwind_*` 这一族,
真实后果是异常处理整体失效。重复集合里含该族时,警告会单独说明这一点。

## [2026.9.9.1] - 2026-09-09

本次修复的四条缺陷,来源是同一类问题:一个问题被回答了两次,而读答案的地方各读各的;
或者一个键被解析了,却没有接到任何决定上。设计记录见
`.agents/docs/2026-09-09-two-answers-and-two-silences.md`。

### `module : private;` 不再被读成实现分区

私有模块片段([module.private.frag])是第三种产生式,不是「名字以冒号开头的分区」:

```cpp
module M;          // 实现单元:    需要 M
module M:part;     // 实现分区:    提供 M:part
module : private;  // 私有模块片段:两者都不声明
```

扫描器的名字分词器为了让 `M:part` 成为一个 token 而接受 `:`,分区判据又是「名字里
含冒号」,于是这条合法的声明被拒绝在扫描期,消息是 `file already provides module 'M';
cannot also provide ':'` —— 一句关于用户源码的假话。这是 #433 引入的回归,首发于
v2026.8.18.1;在 clang 上,同一份源码在 2026.8.17.1 能构建并运行,在 2026.9.8.1 被拒绝。

编译器是否实现该特性由编译器回答:GCC 16.1 报 `sorry, unimplemented: private module
fragment`,mcpp 不在其上追加任何说法。

同时,扫描器不再记录任何源码不可能声明出来的模块身份。此前 BOM 与私有片段同时出现时,
构建图里会长出 `pcm.cache/-.pcm` —— 一个名字是标点的模块的 BMI,而没有任何东西报告它。

### 源码与 mcpp.toml 都按 UTF-8 读取,BOM 被消耗

MSVC 默认写出带 BOM 的 UTF-8。`trim` 用的 `std::isspace` 对那三个字节为假,于是标记
留在首个 token 上,模块声明不再被看见。失败因此不出现在出错的那个文件上,而出现在
消费者那里:`module 'foo' not found`。UTF-16/32 标记改为具名拒绝而不是被误读。

同一规则适用于 mcpp.toml:带 BOM 的清单此前报 `1:1: error: expected key`,一句关于
token 为真、关于文件无用的话。

### 模块扩展名的文件不必提供模块

实现单元(`module M;`)是 `.cppm` 的合法居民。`module_extensions` 说的是扫描哪些文件,
不是每个文件是什么 —— 后者只有内容能回答。规则由扩展名选出,而 BMI 绑定来自扫描结果,
两者在这类文件上不一致:

- clang:`-fmodule-output=` 空值被接受、退出 0、不写任何 BMI,失败转移到无关的消费者;
- clang:`-x c++-module` 把实现单元当接口编译,报 `missing 'export' specifier`;
- MSVC:`/ifcOutput ` 后无路径,会吃掉下一个 token。

GCC 的接口拼法本就是纯语言,因此同一个工程在 GCC 上能构建、在 clang 上不能 —— 这道
可移植性裂口只有一个 flag 宽。现在这两个 flag 按边绑定,取自扫描结果,空值状态因此
在构造上不可达。

### 只写 `[target.<谓词>.runtime]` 的谓词块不再被丢弃

`[target.<pred>.runtime]` 是链接行中与方言无关的那一半,自 2026.8.29.1 起可用。但决定
是否记录该条件块的闸门是一份手写的字段析取式,`libraries` 与 `link_library_dirs` 加入
结构体时没有同时加入它。于是该块被解析、被填充,然后丢弃;在同一谓词下随便再写一条
无关的 `defines` 就能让它生效。

闸门改为 `is_empty(ConditionalConfig)`,与既有的 `append` 并列为自由函数,并由 mcpp.toml
与 xpkg 两个读者共用;它进一步组合 `is_empty(BuildInputs)` 与既有的 `XlingsConfig::empty()`。
自由函数而非成员是被实测逼出来的:给这个模块导出的结构体加内联成员会改变导入方从它的 BMI
里实例化的东西,而 `Profile` 的 `std::optional<std::string>` 成员在 clang + MSVC 标准库下
本就会崩——初版写成成员,Windows CI 上 `test_modgraph.cpp` 因此编译失败,报错指向一个本次
改动从未碰过的结构体。同一形状的
第四处随之关闭:xpkg 的闸门漏掉了它自己会填的 `privateIncludeDirs`。索引里 228 份
descriptor 用新旧两个二进制解析,结果逐字节相同。

### `Profile.dependency_linkage` 不再是 `std::optional<std::string>` 成员

导出结构体的 `std::optional<std::string>` **数据成员**会迫使本模块的接口实例化该特化的
特殊成员机制,在 clang + MSVC 标准库下无法编译:

```
optional:262: error: no matching constructor for initialization of
'_SMF_control<_Optional_construct_base<basic_string<char,...>>, ...>'
```

路径是 `Manifest` -> `std::map<std::string, Profile>` -> `Profile`。同一文件里
`TargetEntry::sysroot` 的注释早已禁止这个形状并给出修法(两个普通成员),`Profile` 是
模块里最后一个仍是该形状的成员。现按同一修法改为
`dependencyLinkage` + `dependencyLinkageDeclared`,语义不变:未声明仍表示「沿用
`[build]` 的值」。

### `[runtime]` 与 `[target.<谓词>.runtime]` 的未知键会被报出

不受支持的键被报出而不是丢弃,是 `[build]`、`[target.<triple>]` 与
`[target.<pred>.build]` 自 #418 / #249 / #544 起各自遵守的规则;这两张表按同样的方式
被读取,却没有任何东西清扫它们。消息里列出它比对用的那份键表。
`[runtime.<capability>]` 子表是 provider 覆盖而不是键,不在清扫范围内。

## [2026.9.8.1] - 2026-09-08

### 一个包的 host module,按它们互相 import 的顺序编译

一个 host-module 包贡献的那些单元,过去按**路径**排序:lib root 在前,其余按
`std::set<path>` 的字母序。而 `build_program.cppm` 是一边编译一边累积模块旗标的,
每个单元只看得见排在它前面的那些 BMI。于是 `rules/spirv.cppm` 排在
`src/surface.cppm` 之前,一个 import 了本包共享单元的成员先被编译,失败于:

```
failed to read compiled module: No such file or directory
note: imports must be built before being imported
```

**两个方向都复现过**:把共享单元改个名让它的路径排在前面,同一个包就构建通过。所以
成因是那次排序,不是别的。

**它的代价不是一次失败,而是一个基于误读的设计决定。** `mcpp:plugins` 把这个失败读成
「第二个单元根本不会被编译成 host module」,于是把成员共享的一切都折进 lib root,
让它从约二十行涨到约七百行。真正的成因是一次排序。

现在按 import 图拓扑排序,并以**路径序做稳定次序**:没有包内 import 时结果与今天逐字
相同,只有在今天已经坏掉的情形下才不同。环留给编译器报——那是 ill-formed C++,编译器
会点名那两个单元,在这里拒绝只会把同一个事实报在更差的位置。

判据是 e2e 633 的两条腿:一条**完全逆序**的链(路径序与 import 序恰好相反),以及一个
包内无 import 的包必须保持原次序。把修复退回路径排序,第一条腿如实变红。

### `device_extensions` 与 `rule_module` 不再被报成 unsupported

这两个键在同一个解析器里往上约四十行就被读进 `featureDeviceExtensions` 与
`featureRuleModule`,而且 prepare 在消费者激活该 feature 时会读它们——它们正是「新增一门
设备语言不需要引擎发版」的全部依据。它们只是没被加进 `kKnownFeatureKeys`,于是引擎对
一个它刚刚用过的键打印「unsupported key (ignored)」。

比消息错更坏:它在**建议包作者删掉让规则生效的那两行**。

没被发现是因为规则包平时走的 host-module 路径不打印 schema 警告;而**普通**构建会打印。
`tools = [...]` 让规则包的普通构建成为常态,这条噪音于是浮上来。

### 撤回:一条曾经加上的编译依赖通道

本版早先的草案加过 `mcpp::recompile_if_changed`(协议 9),用来声明「编译某个源文件时
读到、却没有任何 depfile 会报告」的依赖——`.incbin` 就是这种。它工作正常,判据齐备。

**它被撤回,因为原型证明它不必要。** 那条依赖用引擎已有的唯一图原语就能表达:让生成
`.S` 的那一步成为一条 `mcpp::action`,载荷是它的**声明输入**。载荷一变,action 重跑;
没有 `restat`,其 output 被视为新的;汇编边随之重跑。实测 `bytes=64 -> 192`,零引擎改动。

协议因此保持在 8。发一条只有一个使用者、而那个使用者本可以不需要它的协议面,是永久成本
换一次便利。

## [2026.9.7.1] - 2026-09-07

### 四条通道,都是「规则包知道而引擎收不到」的形状

这一版加的四样东西各自很小,共同点是它们补的都是同一类缺口:一方已经知道某件事,
而没有任何通道把它送到需要它的另一方。

**`mcpp::action` 增加 `depfile`。** action 的输入在 `build.mcpp` 运行时就定死了,那时
命令还没执行。一个靠解析源码才知道自己 `#include` 图的编译器,因此没有办法把结果报回
来:改动一个命令只是**读**过的文件不会触发任何重建,而 `mcpp build` 会在一个陈旧产物上
保持绿色。声明了 depfile 之后,mcpp 为那条边写出 `depfile =` 与 `deps = gcc`,ninja
读取并把它列出的文件并入这条边的依赖。相关的每个设备编译器本来就能输出它 ——
`glslangValidator --depfile`、`glslc -MD -MF`、`slangc -depfile`、`nvcc`/`clang` 的
`-MD -MF` —— 缺的一直是接收端。

**不要同时把 depfile 声明为 `output()`**:`deps = gcc` 会让 ninja 读完即删,一条承诺了
该输出的边会永远是脏的。

**规则包自己声明它编译哪些扩展名(`device_extensions`),以及提供规则的模块
(`rule_module`)。** 受限 glob 的 `accel` 键**不**决定一个文件是不是设备源,
`kDeviceExtensions` 才决定。所以在此之前,一个规则包无法自己引入一门设备语言:
`xim:slang` 装得上、规则也编得过,而文件仍然掉进普通源集,报的是「mcpp has no role for
the extension '.slang'」。

第一版的修法是把 `.slang` 加进引擎那张表。那是**方向反了的依赖**:通用构建系统会因此
持有一份外部插件的语言清单,而第三方插件想引入一门语言仍要等一次引擎发布。最终的形状
是两个键写在规则包**自己**的 feature 上:

    [features.rules-slang]
    sources           = ["rules/slang.cppm"]
    device_extensions = [".slang"]
    rule_module       = "mcpp.rules.slang"

引擎因此不持有任何包名、feature 拼写或模块名。两个键必须同时出现:一个声明了扩展名却
不说谁来编译它的 feature 会被拒绝,而不是让文件在后面某处静默掉队。

判据是直接的:`.slang` 已从 `kDeviceExtensions` **移除**,而 `tests/slang-consumer`
照常构建与运行。一门新设备语言不再需要引擎发一个版本。

**`[rules]` 声明了规则的项目不必写 `build.mcpp`。** 规则模块被声明之后,那个程序的内容
就是确定的 —— 导入这些模块、依次调用 `compile()`、有一条失败就返回非零。mcpp 把它写进
构建目录。项目要接管就把它拷到根目录改,合成随即停止:声明是 `build.mcpp` **之上**的
一层,不是它旁边的第二套机制。

**`[language] modules` 以 `MCPP_LANGUAGE_MODULES` 报给构建程序。** **生成**面向消费者
声明的规则要在「模块接口」与「头文件」之间做选择,而项目已经声明过它用哪一种;用别的
方式推导就是同一个决定的第二种拼法。旧引擎不设这个变量,规则把缺席读作「头文件」——
也就是这个变量存在之前每个消费者的行为,所以升级不需要任何项目改一个字。

**包身份以 `MCPP_PKG_NAME` / `MCPP_PKG_NAMESPACE` 报给构建程序。** 规则包生成的每一个
名字都由包名推导 —— 消费者导入的模块、访问器所在的命名空间、生成头里的符号 —— 而构建
程序的契约里没有任何东西回答「我在构建哪个包」。此前可用的最接近的答案是
`MCPP_MANIFEST_DIR` 的末段,那是**目录名**。

两者在「包放在一个通用目录下」时不同,而这正是本仓库自己的布局:
`examples/09-heterogeneous/vulkan/app/` 声明 `name = "vulkan-saxpy"`,
`mcpp.rules.spirv` 生成的却是 `app.shaders` —— 工作区里每一个 `<something>/app/` 都会
声称拥有同一个模块,而且这个面向用户的名字会随着目录改名而改变。

配套的 e2e 按构造区分这两种推导:夹具的目录叫 `app`、包叫 `vulkan-saxpy`。名字与目录
相同的夹具对两种实现都通过 —— 而在此之前每一个夹具都是这样。

### 两处只在 Linux 之外成立的缺陷,以及第一条图形管线

**引擎与规则层早就与平台无关,而生态只在 Linux 上完整。** 把规则包在另外两个平台上
真跑一遍,暴露了两处引擎缺陷 —— 两处的共同形状是:一段代码的正确性依赖于宿主,而 CI
只在其中一个宿主上执行它。

**macOS 14 上构建程序用不了 `std::println`,而显而易见的修法更糟(已记录,未修)。**
`host_link_tokens` 的「信任 cfg」出口不给 `Toolchain::linkRuntimeDirs` 发 `-L`,于是
macOS 上 `-lc++` 经 SDK 解析到**系统**那份,而头文件来自载荷。macos-14 上编译一个只有
`import std` 的构建程序:

    ld64.lld: error: undefined symbol: std::__1::__is_posix_terminal(__sFILE*)

`std::print` 不是 header-only 的,它的两个重载都要到 libc++ **dylib** 里取支持符号,
而那两个符号是在 macOS 14 不带的那一版里加进去的。macOS 15 有,所以这个项目用到的每
一台 macOS runner 都是绿的。

在这一条上加 `-L<载荷>/lib` 试过了,**它买来一个更糟的问题**:那会让 `-lc++` 解析到
工具链自己的 dylib,也就是 `dist::mechanism_for` 在 Mach-O 上明确拒绝的
ToolchainCoupled —— LLVM 的 macOS libc++abi 与 libunwind dylib **向上链接**
`/usr/lib/libc++`,于是系统 libc++ 与工具链的那份同时载入,跨两份释放的对象在
libmalloc 里 abort(#202)。CI 报的正是这条路的第一步:链接停在 `__cxa_end_catch`
与其余那些系统 libc++ 会再导出、而载荷那份不会的 ABI 符号上。

所以这个宿主上的 C++ 运行时就是系统那一份,而下限由分发契约选的**静态 libc++** 变成
真的 —— 那是产物的机制,不属于一个 mcpp 编译、就地跑一次、然后丢掉的辅助程序。
**限制照实写下来:macOS 14 上构建程序不能用 `std::print` / `std::println`。**
`std::format` 是 header-only 的,没有这个问题;本轮 mcpp:plugins 的六个模块因此全部
改用它。判据 `HostFlags.OnlyTheSpelledOutExitNamesTheToolchainRuntimeDirs` 把这条
不对称写成了一条会跑的断言。

**版本约束里的 `>` 被 cmd.exe 读成重定向(Windows)。** mcpp 把供给请求作为 JSON 参数
放在 shell 命令行上;`shell::quote` 回答的是子进程的 argv 解析(`\"`),而 cmd 不认这
个转义,于是走到 `>` 时引号数是偶数,`>` 成了重定向:

    Provisioning [xlings.workspace] entries declared by dependencies (xim:shaderc@>=2026.3)
    The filename, directory name, or volume label syntax is incorrect.

`>=` 正是每个规则包声明下界用的形态,而在此之前没有任何一条能在 Windows 上生效的声明
带过 `>`。修法是标准的双重转义,判据是两个解析器的模拟器加一条反向腿。

### `examples/10-graphics/offscreen`:第一条图形管线,判据是像素

此前所有异构示例都是计算。这一个是图形:顶点与片段两个着色器阶段、一条 render pass、
`vkCmdDraw` 一个三角形、`vkCmdCopyImageToBuffer` 取回像素。**离屏而不是开窗**,因为那
是可断言的形态。同一道接缝背后是一个自己写的软件光栅器,而两条腿的中心像素**逐字节
相同** —— 图像是契约,设备名是唯一区分它们的东西。

这个示例挖出一条使用者会撞上的规则:**依赖不能被 layer 条件化**。
`cfg(accelerator = ...)` 下的 `[build]` 源生效而依赖被忽略,于是包被丢掉、包含它的源
被留下。

### 规则包自己声明它编译什么,于是新设备语言不再需要动引擎

`[features].<f>` 上的两个键:`device_extensions` 说这条规则编译哪些设备源扩展名,
`rule_module` 说消费者的构建程序 import 哪个模块去够到它。引擎里没有任何包名、feature
拼写或模块名。

**一门新设备语言不再触碰引擎。** 把 `.slang` 加进内置表曾经要一次引擎改动、一次发布,
以及规则包 CI 里的一次版本抬升,规则才能路由一个文件。这一版把 `.slang` 从那张表里
**移除**,改由 `rules-slang` 声明;`tests/slang-consumer` 原样构建并运行,这是判断这套
机制能不能承载一门语言的唯一诚实办法。内置表从此是「mcpp 不需要被告知就知道的那些」——
一个兼容集合,而不是第六个后端要加入的注册表。

**消费者写一条边,不写构建程序。** `rule_module` 蕴含 `host-module = true`,因为一个
点名了规则模块的 feature 已经说过那是使用它的唯一方式。而没有 `build.mcpp` 的包会拿到
那些规则描述的程序:

    [build-dependencies.mcpp]
    plugins = { version = "0.3.0", features = ["rules-spirv"] }

就是 `tests/spirv-zero-config` 的全部声明。自带程序的包保留自己的:合成只填补缺席。

**feature 仍然按名字请求。** 早先一版从工程源码里出现的扩展名推导这个集合,被撤销了:
两个包可能认领同一扩展名(第三方写一条处理 `.cu` 的规则是会发生的事),而且 manifest
的职责是描述这次构建,派生出来的集合让文件不再陈述它。

跑起来才发现的两处顺序缺陷:收集必须落在 feature 激活与「收窄受限 glob 的那张扩展名表」
之间,放在其后则声明来得太晚、规则拿到空清单;而构建程序调用点的守卫问的是「文件在不在」
而函数问的是「要不要一个程序」,于是合成不可达。两处现在问同一个问题。

### 可移植性驱动默认是看不见的,于是三个平台都从「构建」抬到「运行」

macOS 上没有原生 Vulkan,MoltenVK 是 Metal 之上的实现,规范把这种实现叫**可移植性驱动**。
loader 默认不把它交给 `vkEnumeratePhysicalDevices`:实例要同时启用
`VK_KHR_portability_enumeration` 并置位 `VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR`,
随后凡是声明 `VK_KHR_portability_subset` 的设备必须在 `vkCreateDevice` 时启用它。一个照着
原生驱动写的程序因此在那台机器上**一个设备都找不到**,并把它报成「这台机器没有 GPU」——
诊断是错的,而它看起来完全合理。

按能力问,不按 `#ifdef __APPLE__`:性质是「我面前这个 loader 在展示可移植性驱动」,而
Linux 上跑翻译层的机器也有它,macOS 上对着原生驱动构建的程序并不需要它。Linux/lavapipe
上读数不变,中心像素仍是 `(124, 70, 62, 255)`,设备名仍是 `llvmpipe`。

**示例本身补齐了 macOS 的设备声明** —— `cfg(macos)` 下 `xim:moltenvk`。这个缺口在示例
只构建不运行时是看不见的:不运行的程序从不向 loader 要设备。声明写在示例里而不是 CI
步骤里,是为了让**任何人**检出它都能跑,而不只是那台多跑了一条命令的 runner。

于是新的 macOS CI 步骤**什么都不装**:它找构建已经供给的 ICD 并设 `VK_DRIVER_FILES`,
所以一份没能声明驱动的 manifest 会让步骤变红。步骤里放 `xlings install` 会让它两种情况
都通过。

Linux 与 macOS 断言的东西不同,而这个差别正是重点。lavapipe 是软件光栅化器,像素由构造
保证相同,所以图像分不出它,设备名才分得出。MoltenVK 是宿主自己的 GPU 经 Metal,名字随
runner 变,所以那边区分「够到了设备」的是**报出了中心像素**这件事本身 —— 一个被 loader
拒绝展示的可移植性驱动不会产生它。

**Windows 停在「构建」,而停在这里的理由被测量推翻过一次。** 运行步骤写过、推过、测过:
`xim:mesa-lavapipe` 装上了,ICD 清单在 store 里找到了,程序打印 `render unavailable` ——
那是 `src/main.cpp` 在渲染函数什么都没返回时的报告。

第一次读把它归因成缺少 loader。这个归因是错的,日志本身就说明了:Vulkan 那条腿经导入库
从 `vulkan-1.dll` 取 `vkCreateInstance`,一个找不到该 DLL 的进程会在映像加载期失败、
一个字都印不出来。它印出来了。loader 在,跑了,枚举不到设备 —— 这是关于 ICD 的陈述。
另一侧还有一个事实站在一起:mcpp-index 自己的 `vulkan-tests` 成员在 windows 分片上调用
`vkEnumerateInstanceVersion` 且通过。

顺带排掉了另一个嫌疑:`compat:vulkan` 里的 Khronos loader 能从索引已经携带的源码交叉
构建出可用的 `vulkan-1.dll` —— 265 个导出,与上游 `vulkan-1.def` 逐名吻合;`DllMain`
在;只导入 ADVAPI32、CFGMGR32、KERNEL32 与 msvcrt。描述符那段注记论证的是「Windows 上
的 loader 必须是 DLL」,不是「它构建不出来」。所以这个包随时可以有,只是它不是这个步骤
在等的东西。

留待测量的是:lavapipe 的 Windows 载荷为什么在 mcpp 启动的进程里枚举不出设备。这一条的
一般形式值得记下 —— 被复查的是结论,理由不会。

### 文档

`docs/20` 新增「每条 lane 到得了哪些平台」:三件事同时为真才叫一条 lane 在某个平台上
成立,而第三件(规则自己那段按宿主分岔的代码编译得过)是最容易被默认成立的那一件。

## [2026.9.6.6] - 2026-09-07

### 一个包一个版本:规则自带环境,工程只写例外

**版本在一个地方属于包的身份,在另一个地方不属于。** 条件合并按包去重(`xim:glibc` 与
`xim:glibc@2.40` 是一个条目),而跨包的划分比对整个地址串(是两个包)。于是工程钉
`xim:cuda-nvcc@13.3.33`、规则包钉 `@>=12.9.86` 时,两份都装 —— 每份数 GB —— 而
`fillXpkgDirs` 里「同名保留第一个值」让 `xpkg_dir` 只答其中一个。**装了两份、用了一
份,且没有任何一句话提到它。**

现在身份统一为 `(namespace, name)`,版本永远是这个包上的**约束**。装哪一版分两步:
**裁决**——离产物更近的声明赢(工程 > 依赖),不带版本的声明弃权,结果被报出来;
**校验**——赢家必须满足每一条落败的**要求**(`>=` / `^` / `~` / 逗号组合),不满足就
拒绝并同时点出两侧与出路。裸版本是**选择**不是要求,两条不同的精确钉走裁决而不被拒绝
—— 否则每一个「依赖钉了工具、工程也钉了」的组合会在升级当天变成硬失败。

校验是**一次比较,不是一次搜索**:版本由裁决选定再被检查,所以引擎从不需要问索引「有
哪些版本」,也就不带约束求解器。代价写在文档里而不是藏起来 —— 一些求解器本可满足的
组合会被拒绝,而拒绝消息里写着怎么走。

**`mcpp::xpkg_dir` 现在回答范围。** 版本位一直接受范围表达式且 xlings 真的求解它,而
这个查询把整个位置当目录名比对 —— 于是 `>=8.5.0` 装上了载荷,然后回答「没装」。这正是
让规则包无法声明下界的那道缝:它声明、装上、然后找不到。

由此,**规则包自带它的环境**:

```toml
# mcpp:plugins 里
[target.'cfg(accelerator = "cuda")'.feature-xlings.rules-cuda]
"xim:cuda-nvcc" = ">=12.9.86"
```

工程侧只剩 `[build-dependencies]` 那一行。两重门:feature 说「要不要」,selector 说
「哪些构建真的下载」,CPU-only 构建一个字节都不装。要换版本就在工程里写同名条目 ——
`examples/09-heterogeneous/multi-backend` 是仓库里唯一走这条路径的示例,其余每一个都
只写那条边。

配套:e2e 627(装了什么与答了什么必须同时断言)、628(拒绝 + 抬钉后通过的反向腿 +
`--format json` 的 `tool-version-conflict`)、629(范围被安装并被回答,而工程没声明任何
工具);单测 `test_xlings_address_set.cpp` 与 `xpkg_payload_at` 的范围/不可解析版本两组。
规范:SPEC-001 §10、SPEC-004 §4.5。

### 运行期闭包检查漏掉了 `DT_RPATH` 的继承,于是拒绝了一个能跑起来的产物

`DT_RPATH` 被整条依赖链继承,`DT_RUNPATH` 不被继承。而闭包模型只查**发起请求的那个
对象自己**的搜索路径列表 —— 于是一个厂商工具包的形状(库与库之间按裸 SONAME 互相
依赖、都不带搜索路径,而它们所在的目录只写在**可执行文件**的 `DT_RPATH` 里)整批读成
「找不到」。

`examples/09-heterogeneous/cann` 上实测:mcpp 拒绝构建并点名**八个**库,而它刚刚链接
出来的那个产物解析掉了其中七个,只在第八个上失败 —— 而那一个属于这台机器没有的驱动。
**模型与加载器给的是相反的读数,而模型赢了报告、加载器赢了现实。**

抑制的那一半同样是规则的一部分:带 `DT_RUNPATH` 的对象不使用任何 RPATH,自己的和
继承的都不用。两条腿各有单测,而正向那条在修复被拿掉时当场变红。

### 四处新拒绝有了名字

本轮之前新增的三处拒绝(设备源没到达 action、glob 命名了本包未声明的后端、`build.mcpp`
导入了没人以 host module 提供的模块)与本轮新增的工具版本冲突,都写进了
`refusal::Code` 与 `docs/11` 的词表:`device-source-unconsumed`、
`accel-backend-undeclared`、`host-module-missing`、`tool-version-conflict`。机器消费者
此前只能靠匹配散文把它们与别的拒绝分开,而 `docs/11` 正是承诺不必如此的那份规范。

### xlings pin 抬到 2026.9.5.1

`pinned::kXlingsVersion` 从 2026.8.30.2 抬到当前最新。这个常量是
`.github/tools/check_version_pins.sh` 的唯一真源,`.github/` 下每一处都按它比对。范围的
求解由 xlings 侧执行,停在三个月前的 pin 让这条依赖成为一个没人核过的假设。


## [2026.9.6.3 - 2026.9.6.5]

> 这三个版本发布时没有各自分节,条目按轮次而非按版本聚在一起。保留原样而不是
> 事后拆分:拆分要靠回忆去分配,而这些条目里没有一条记录着它进的是哪一版。

### 写第二个后端的时候,才发现接口只对第一个成立

多后端示例本身没建起来,而它暴露的四件事都不是示例的问题。

**设备源可以什么都没编到,而构建成功。** 设备类源是引擎唯一没有编译规则的源:它交给
本包的构建程序,要么作为 action 回来,要么根本不被编译 —— 而**没有任何东西在检查它
回来了**。示例没有 `build.mcpp`,于是两个设备 glob 被静默丢掉,读数是链接期
`undefined reference to opkit_cuda_saxpy`:那条消息点的是符号,从不是那个本该定义它的
文件;`kind = "lib"` 的目标连这条都没有,因为静态库不做解析。现在拒绝,并点名文件,
且区分「根本没有构建程序」与「程序跑了但没有 action 认领它们」——两者的修法不同。
判据取 action 的**输入**,这同时是 action 本就该满足的条件:编译某文件却不声明它为
输入的 action,在该文件变化时不会重跑。

**规则声明的载荷,消费者的构建程序够不到。** 规则的代码跑在**消费者的**构建程序里,
所以 `mcpp::xpkg_dir` 是在那边被问的,而载荷是规则在自己的 `[feature-xlings]` 里声明
的。依赖图早就会安装它;缺的只是回答 —— `fillXpkgDirs` 只读一份 manifest,于是地址被
下载、解包,然后对唯一想用它的那段代码不可见,读数是「工具包没装」而它就在盘上。

**`accelerator` 被当成了「解析出来的层」。** 五个真正的层(`c-abi`、`compiler` …)由
依赖解析回答,所以以它们为谓词的 `[xlings]` 表被拒绝是对的。`accelerator` 不是:它是
`--accel`,或 `[build] accel`,在查找第一个包之前就已读入。混在一起的代价每次构建都在
付 —— 厂商工具包只能无条件声明或者不声明,于是**不带加速器的那次构建**(最便宜的、
也是 CI 跑的那次)会为一个它没在编译的设备下载数 GB。现在
`[target.'cfg(accelerator = "cuda")'.xlings.workspace]` 与同谓词下的
`[dependencies]` 都生效。

**忘了 `host-module = true`,消息里没有这个词。** 实测读数是 GCC 的
`failed to read compiled module` 加一句「imports 必须先被构建」—— 都对,而既没点出会
提供这个模块的包,也没点出那个让它可导入的键。构建程序能编译的名字是一个闭集
(`std`、`std.compat`、内置 `mcpp`、可导入的 host 模块),所以集合之外的名字在编译器
被调用**之前**就被拒绝,并列出声明了却没写 `host-module = true` 的依赖。

配套判据:e2e 622(规则载荷跨到消费者)、623(设备源三条腿,含 `--no-accel` 的反向腿)、
624(点名拒绝,且它给的修法真的能修好)、625(按加速器开关载荷,两个方向)。622 与 625
都在已发布的 2026.9.6.4 上跑过对照并如期失败。

### 两个新示例,以及一处所有既有示例都写错了的地方

**`examples/09-heterogeneous/multi-backend`** —— 多个后端进**同一个产物**,运行期选择。
既有四个示例每个都是**一道接缝**:设备文件与 CPU 文件定义同一个符号、永不同时进入一次
链接,所以恰好存在一个,选择在构建期做完。那是程序的正确形态。库做不了这个选择:它
只编译一次,而消费者的机器各不相同,所以它的后端是**叠加**的。这个示例是那种形态。

它同时是 `cfg(accelerator = "none")` 的第一个真实用例:分发器要在 cuda、在 vulkan、在
两者同时、以及在一个还不存在的后端下都被构建,而 `not(any(cuda, vulkan))` 每次生态新增
后端都要改一遍 —— 忘掉的那次是静默的。默认 `accel` 为空,所以 `mcpp build` 不需要任何
载荷,CI 因此能真正构建它,`none` 那条路径也就真的被覆盖。

**`examples/09-heterogeneous/cann`** —— 昇腾。**目前构建不了**,README 点明缺的两块
(`mcpp.rules.ascendc` 规则包,以及承载毕昇与仿真器的 `xim:cann-toolkit`),并记下已经
查实的三件事:两者在同一个工具包里;工具包镜像可匿名拉取;`sim` 模式无需硬件且保留岛,
而 `cpu` 模式**不保留**因而不能充当设备判据。manifest 写出来而不是描述出来,是为了让
形状具体。CANN 自己的算子库本来就是 `op_kernel/` 与 `op_host/` 分开的,岛不是 mcpp 强加
给昇腾的形状。

### 规则包应当声明在 `[build-dependencies]`

既有四个示例都把 `mcpp:plugins` 写在 `[dependencies]` 里,而 docs/05 §2.6.1 自己立的规则
恰恰点名这种情形:**库绝不该到达目标,而它的规则仍然被需要**。两条轴是分开的 ——
`host-module = true` 说要哪种构建期产物,section 说这个包是否到达目标,规则包在第二条轴
上答"否"。四个示例与两份文档已改正。

写在 `[dependencies]` 里同样能工作,这正是这条区分必须被**陈述**而不能指望由一次失败来
教会的原因。


### 共享库能说出自己发布哪些符号:`exports`

两个平台的默认都是"全导出":ELF 给符号默认可见性,PE 由引擎自动生成列出全部符号的
`.def`。**缺的是反方向** —— 声明式地只发布一组。

两类工程需要它。有稳定 ABI 的运行时只发布一份经评审的集合;与同类并存的插件不能撞名
—— 一个把内部符号也导出的 Vulkan ICD 会与 loader 以及同进程内另一个 ICD 相撞。本仓库
自己就有现成的例子:SYCL 示例构建时重复符号检查报的那 68 个 `_Unwind_*`,是一个镜像里
两个 C++ 运行时都在导出 unwinder 符号。

`exports` 接受一个符号模式文件或一个内联数组,由引擎按平台渲染成 version script /
`-exported_symbols_list` / `.def` —— 一句中立的话三种渲染,与 `[runtime]` 已确立的形状
相同,而不是让作者写三份平台专用文件。

**它不隐含编译期 hidden。** 三种格式上收窄都是链接期属性,所以一个键只有一个效果;
`-fvisibility=hidden` 仍可经 `[build] cxxflags` 取得代码生成收益,而那是单独的决定,
因为它同时改变本库各 TU 之间如何看见彼此。符号**版本化**(`foo@@LIB_1.0`)不在此列,
它是 ELF 独有、无法中立表达的能力。

判据 e2e 621 把同一份源码构建两次并要求两次读数**不同**:只断言公开符号在,会对"导出
全部"同样成立(那正是本特性之前的状态);只断言内部符号不在,分不开"正确地隐藏了"与
"根本没链上"。


### 构建程序能发出它算出来的链接标志:`mcpp:link-flag`

`link-lib`、`link-search`、`link-script` 各自命名一类东西,于是一条**算出来的**标志无处
可去:内容依赖 feature 组合的版本脚本、运行时接管 C 库符号用的 `-Wl,--wrap=malloc`、
以及 `-Wl,--exclude-libs,ALL`(静态吞入的第三方不得成为本包 ABI 的一部分)。签入仓库
的标志一直可以走 `[build] ldflags`,生成的不行。

新增 `mcpp:link-flag=` 与 `mcpp::link_flag()`(协议 v8)。原样传递 —— 引擎不解析链接器
词汇。**它到达消费者**,与 `[build] ldflags` 一致:编译接口有声明式公开对应物因而
`include-dir` 必须私有,链接标志没有这个分裂,让"算出来"的形态与它自己的声明式孪生
行为不同才是不一致。后果写明:依赖发出的 `--version-script` 也会落到消费者链接行上,
而这个隐患不是新的。

判据是 e2e 620,它断言**链接器的行为**而不是命令行文本:程序算出
`-Wl,--defsym=mcpp_e2e_620=42`,产物打印那个符号的地址。值只可能来自链接器真的收到了
这条标志。

### `cfg(accelerator = "none")` —— 开放词表不能靠枚举取反

CPU 回退此前只能写成 `not(any(accelerator = "cuda", accelerator = "vulkan"))`。
`accelerator` 的取值是**开放的**(docs/20:第五个后端是一个包,不是引擎改动),所以这条
谓词的含义会随生态增长**静默改变** —— 新增一个后端之后,每个已写好的回退谓词都开始把
"命名了新后端的构建"当成"没有加速器",于是 CPU 实现与设备实现一起编进去。

`accelerator = "none"` 为真当且仅当加速器集合为空。拼法沿用本仓库已有的
`os = "none"`(裸机),不新造词。不用 `cpu`:那会让这条轴同时承载两个问题,并且
`cfg(accelerator = "cpu")` 在 `accel = "cuda"` 下的真假无法自洽地定下来。

判据 `test_cfg_accelerator_none.cpp` 直接**模拟第五个后端到来**:枚举写法当场开始说谎,
`none` 不变。这是这项改动的全部理由,单后端下跑绿零信息量。


### 工具也有两条解析轴:`[target.<selector>.xlings…]`

一条工具条目回答的是两个不同问题中的一个:它是在构建机上执行的(宿主),还是产物编译
时对着的(目标)。`[xlings]` 在加载时一律按宿主平台解析,所以第二类事实此前只能写在
第一类的表里。这在非交叉构建上恰好正确 —— 两条轴指向同一个平台 —— 并在第一次交叉构建时
不再正确。SYCL 示例里的 `xim:glibc` 与 `xim:linux-headers` 就是这样写的。

`[target.<selector>.xlings.workspace]` 与 `[target.<selector>.feature-xlings.<f>]` 现在
被接受,并按**目标**解析,形状与既有的 `[target.<selector>.build]`、
`[target.<selector>.feature-deps.<f>]` 相同:条件写在外层 selector 一处。零新词表,零新
section,既有写法保持原义。规范落在 SPEC-004(`docs/specs/manifest-semantics.md`),
字段说明落在 docs/05 §2.13。

三条随之而来的规则,都会报错而不是静默择一:

* selector 之下的值不得再写平台键对象。条件已经在外层,里面再写一层就是同一个事实的两处
  陈述,而两处可以不一致。
* selector 不得命名目标侧层(`accelerator`、`c-abi`、`compiler` 等)。理由是时序:层由
  依赖解析回答,而那一遍跑在工具供给之后、每个包的 build.mcpp 之后 —— 在那里被接受的条目
  会被声明却永远装不上,构建照常成功而工具就是不在。出路是按目标条件化,或用
  `[feature-xlings.<f>]` 做门,feature 在任何东西被供给之前就已知。
* `[target.<selector>.xlings]` 不接受 `subos`:一个工程只有一个环境,而不是每个目标一个。

两条轴同时命名一个包时,去重按**包**而非按地址进行(`xim:glibc` 与 `xim:glibc@2.40` 是
同一次安装的两个地址),`[target.<selector>]` 一侧作为更具体的陈述胜出,并报告这次覆盖。

判据 `tests/unit/test_target_xlings_axis.cpp` 把同一份 manifest 按两个不同的目标各解析
一次:目标轴条目随之出现与消失,宿主轴条目两次都在 —— 这是在一台机器上、不需要交叉工具链
就能区分两条轴的测量。把接线摘掉后六条断言里有五条当场变红,剩下那条正是宿主轴的回归断言。
e2e 619 覆盖层谓词的拒绝,并且在旧引擎上那份工程是**构建成功**的,这正是它要挡住的形态。


### 构建程序能问到 C++ 标准库:`mcpp::cxx_stdlib()`

引擎早就解析出了这个值 —— 缓存键、ABI 标签、工具链指纹、`resolution.json` 里都有它 ——
只是从没交给需要据此做决定的那一层。`compiler()` 回答不了这个问题:clang 在一台机器上
链 libc++、在另一台上链 libstdc++,两种情况都答 `clang`,而两个实现接受的东西不同。
llama.cpp-m 的 Vulkan 后端就是现成的例子:上游在头文件里析构一个指向不完整类型的
`unique_ptr`,libstdc++ 通过而 libc++ 不通过,想按名字拒绝这种配置的构建程序此前没有
任何途径去问。

新增 `MCPP_CXX_STDLIB` 与 `mcpp::cxx_stdlib()`(2026.9.6.3+),取值 `libstdc++` /
`libc++` / `msvc-stl`,没有工具链解析时为空串。名字里带 `cxx` 是有意的:
`MCPP_TARGET_LIBC` 是 C 库,而这个生态不断提到 glibc 与 musl,两者不能共用一个词。
判据是 e2e 617,它把答案与 `resolution.json`(另一个产出者、另一条代码路径)以及编译器
家族两个独立对象对齐;把接线摘掉后该判据当场变红。

### 示例会说自己在哪个设备上跑完的

09 的四个示例都打印同样四个数,而 CPU 回退打印的是同样四个数 —— 于是「设备上跑过」这件
事在输出里根本不可观测,一次静默回落到 CPU 的运行和一次真正的设备运行读数完全一样。
这正是一个讲异构计算的示例最不该教的东西。

接缝多了一个入口 `saxpy_device_name()`,由四个后端各自填自己的设备名,CPU 实现填
`cpu (this build names no accelerator)`,并且都只在调用成功之后才有值:没有发生过的设备
运行没有设备可报。`main` 在算完之后打印 `device: <名字>`。

### CI 开始构建示例

此前没有任何 job 构建过 `examples/`:e2e 616 只核对示例与文档表格结构上一致,并且明说
它什么都不构建。新增 `examples` job,列表由树推导 —— `.github/tools/build_examples.sh`
把树里的根清单与 `BUILD`/`SKIP` 两张表对齐,任何既不在构建表也不在跳过表里的根直接让
这个 job 失败,跳过项必须写明原因与「它在哪里被覆盖」。05-lib-distribution 按它 README
给的顺序先 `mcpp pack` 再构建消费者,这同时核验了消费者写死的那个 ABI 标签仍然是
`mcpp pack` 产出的那个。Vulkan 示例单独一步:在 lavapipe 载荷上构建并运行,判据是它打印
出来的设备名,而不是那四个数。

### 两个 e2e 的判据被机器状态决定

`206_runtime_binding_physics` 断言 `inconclusive`,前提是私有 loader 够不到宿主的
`libtinfo`。但 `xim:ncurses` 是一个普通的生态包,装了它的 sub-OS 会把
`libtinfo.so.6` 链进产物 RPATH 上的那个库视图,那里闭包真的闭合、`pass` 才是对的。
现在测试先读产物自己的运行期搜索路径,据此决定该断言哪一个 —— 两个方向都会失败,不再
假设某个目录不存在。

`168_build_mcpp_musl_host_static` 用 `ls | head -1` 选 musl 载荷,那是字典序,也就是
最旧的一个。一台装了 13.3.0、15.1.0、16.1.0 的机器会选 13.3.0,而它早于 `std` 模块,
报出来的错在描述测试自己选错了对象。改为按版本序取最新,也就是不钉版本时解析会选的那个。

### `[feature-xlings]` 的示例跟到 `mcpp:plugins` 0.2.1

09 的四个示例统一钉 0.2.1。SYCL 那个还补上 `xim:glibc` 与 `xim:linux-headers` 两条
不带版本的声明:设备编译器是第二个编译器,不继承引擎配置好的工具链,没有这两条它会去读
宿主的 `/usr/include`。不带版本是因为 C 库版本是运行时绑定的选择而不是工程的选择,钉死
的条目只对那一个版本解析得到。

### docs/20 先说支持什么,再说为什么一套机制够

「mcpp 只实现一套机制 —— 岛」这句话是关于**设计**的,却被放在开头当标题读,于是它被
反复读成「只支持一种」。它下一段自己就说 SYCL 是经由岛接进来的 —— 文档的内容和它给人的
印象互相矛盾。

真正的缺口是:**多后端能力从头到尾没被写出来过**。实测:

| `--accel` | 命中的 `cfg(accelerator = …)` |
|---|---|
| `"cuda12.9+{sm_89}, vulkan1.2"` | cuda 与 vulkan **都命中** |
| `"cuda12.9+{sm_89} vulkan1.2"`(空格) | 只有 cuda |

逗号分隔的是集合里的**条目**,空格分隔的是**同一条目内的修饰符**。「两段式 accel」
(`"hip, cuda12.9+{sm_89}"`)不是一条特例语法,它就是这条语法,只不过两个条目一个是
编程模型一个是设备。

新增「一个构建里的多个后端」一节,连同一条本可避免的失败:四个示例写的
`cfg(not(accelerator = "<它自己那个>"))` 对单后端是对的、对多后端是**错的** ——
一次 CUDA 构建同样满足 `not(accelerator = "vulkan")`,CPU 实现会和 CUDA 实现一起进链接,
实测得到 `multiple definition of 'impl'`。正确写法是否定整个集合;而更值得考虑的是
**根本不在链接期选择**(ggml 的形态),那样就没有名单要维护。

## [2026.9.6.2] - 2026-09-06

### docs/20 增加「框架层是什么形状」

四条 lane 证明规则包能驱动四个编译器,不能证明这套机制扛得起一个真会被部署的东西。
第一个框架(llama.cpp 的 Vulkan 后端)量出来的五条,写进了 docs/20:框架自带生成器
时驱动它而不是替换它;到 134 条边这个规模「声明」就是全部差别;能力探测属于构建程序
且只做一次;可选后端的一切挂在 feature 下,判据是「CPU 构建的解析结果里不出现该后端的
任何包」;软件设备不自动是硬件的替身 —— ggml 只保留类型不为 `eCpu` 的 Vulkan 设备,
lavapipe 仅因类型被排除,而它声明了后端要求的每一项能力。

### 版本告警不再预言一个它看不见的失败

`cmdline = "0.0.x"` 会得到一句告警,理由是好的:那个形式解析不出来,而随后的失败只会
报出**包名**,让读者去查一个存在得好好的包。但那句话说的是「The fetch will fail」——
无条件的。

不是范围的字符串会被当作**精确的索引键**使用,所以失败与否取决于索引里有没有那个键,
而 manifest 解析器看不见索引。`0.0.x` 失败是因为没有这个键;`b10069` 成功是因为键就
在那里 —— 那是本生态里一个已发布包的版本方案(mcpp#363)。旧措辞对两者都断言失败,于是
那个包的每一次构建都打印一句预言了并未发生的失败的告警,而这会教会读者忽略这条通道。

新措辞陈述机制:「不是版本范围,所以当作精确索引键使用;索引必须逐字带有它。」

判据也跟着换了对象:三处断言原本钉住「not a requirement」这句措辞,现在钉住这条消息
必须携带的**性质** —— 引用出问题的那个字符串(否则读者找不到)、出现 PACKAGE 这个词
(因为他们随后看到的失败正是报包名)、给出一个被接受的形式。钉措辞的断言,在改一次
措辞之后要么空转要么因为措辞而红。

### 示例目录与文档列表现在必须互相对得上

没有任何 CI 作业构建示例,所以课程表是这个仓库里**改名可以静默弄坏**的那一部分:文档
继续指着一个已经不存在的路径,而每个作业都是绿的。这一轮把四个设备示例整体搬了家,手工
改了 14 个文件 —— 正是该有一条判据的时候。

e2e 616 是双向的,而单向的那一半不值得跑:「列出的路径都存在」在一份什么都不列的文档上
通过,「盘上的示例都被列出」在一份把一半链接指错地方的文档上通过。两条合起来才是那条性质。

它当场抓到一个既有缺口:`examples/04-workspace`、`05-lib-distribution`、
`06-openkal-cross`、`07-project-subos` 都在盘上,而中英两份 `docs/03-examples.md`
一个都没列。现在列上了。

这是结构判据,它自己也这么说:它不构建任何东西,所以回答不了「这个示例还能不能跑」。

### `[feature-xlings]` 声明的工具,构建程序找不到

`[feature-xlings.<f>]` 从诞生起就参与供给:在那里写下一个包,`<f>` 生效时它就会被下载
并安装。但构建程序的环境是由 `[xlings.workspace]` **单独**填充的,于是载荷已经躺在
store 里,`mcpp::xpkg_dir` 仍然返回 `""`。

这个缺陷的形状是「答案已解析,却没有接到决定上」:供给端读的是「声明 + 生效的 feature」,
查询端读的只是「声明」。它在 llama.cpp 的 Vulkan 后端上现形 —— 规则程序拿不到
`xim:shaderc`,而它唯一说得出口的话是「请声明 xim:shaderc」,指向一条作者早已写下的声明。
一条指错文件的诊断比没有诊断更坏。

修法是让查询端读同一个集合:`fillXpkgDirs` 现在把调用方**已经算好的** feature 闭包
里的 `[feature-xlings]` 条目并进来。「是否安装」仍然是唯一的过滤器,所以
`when = "dev"` 的条目对消费者依然回答 `""`。

判据是 e2e 614,它有对照:同一个工程构建两次,`--features gpu` 下拿到载荷路径,不带
feature 时拿到空串。只断言前者的用例,在一个「凡装过的包都作答」的 mcpp 上同样会通过。
用的包是 `xim:ninja` —— mcpp 自己 bootstrap 进沙箱的那个,所以判据不需要网络;版本从
store 里**读出来**而不是写死,否则 mcpp 升 ninja 会把这个 feature 的测试变红。

### `[feature-deps]` 的共享库没上链接行

同一族的第二个缺陷,现形于同一次构建。`[feature-deps]` 在解析期就并进了 root 的
dependencies,所以那个依赖**被解析、被下载、被编译** —— 每一行日志都说它在。但 plan
读 root 的边时读的是 `packages[0]`,而它是在那次并入**之前**拍下的快照,于是依赖的共享库
既没进链接行也没进 implicit inputs。

它安静是因为形态:库工程的 `mcpp build` 产出静态档案,而档案不解析符号,所以构建成功。
失败出现在链接可执行文件的人那里 —— 报的是那个依赖自己的入口点未定义。llama.cpp 的
Vulkan 后端就是这样撞上的:`libllama.a` 建好了,`vulkan_decode` 链接时 `vkGetInstanceProcAddr`
未定义。

修法沿用本文件里已有的写法:root 的真相在 `*m` 而不在 `packages[0]`(`checkVersionFloors`
早已为同一个理由这样分支)。

判据 e2e 615 的**形态**就是判据本身。同一个工程写成二进制时,有缺陷的引擎和修好的引擎
都通过 —— 实测过 —— 所以围绕 `mcpp run` 搭的夹具是一个不可能失败的测试。让缺陷现形的是
「库 root + 测试二进制去链接」,而这正是本生态里每一个库包的形态。

### 四个设备示例合并为 `examples/09-heterogeneous`

`09-cuda-kernel` / `10-vulkan-compute` / `11-sycl-kernel` / `12-hip-kernel` 是同一课的
四种编程模型:同一个 kernel、同一道接缝、同一条收窄的 glob、同一个答案,差别只在规则包
驱动哪个编译器。四个连号在课程表里说的是「四课」,而再加一个模型就会说成五课。它们现在
是 `examples/09-heterogeneous/{cuda,vulkan,sycl,hip}`,共享的那一课写在目录的 README 里。

同一次改动把落后于生态的钉子对齐了(它们改的是同几份 manifest):`cuda` 与 `vulkan`
从 `mcpp:plugins 0.1.1` 跟到 `0.2.0`(`sycl` 与 `hip` 早已是 0.2.0),`cuda` 与 `hip`
从 `compat:cuda-runtime` 改写为 `compat:cuda-driver` —— 那条目已冻结并改名,旧名仍可解析,
所以这是拼写修正而不是修复。

文档里的版本号**没有**跟着动。`*(2026.9.5.2+)*` 这类标记陈述的是某项能力何时落地,是
历史事实;把它跟到当前版本会让文档对自己的主题说谎。只有「当前应当写下什么」才跟随发布。

## [2026.9.6.1] - 2026-09-06

### `.sycl` 进设备扩展名表:判据是编译器,不是方言

`SourceKind::Device` 自陈是一个**图上的角色** —— 「不扫描、不产 BMI、由 mcpp 不驱动的
设备编译器编译」—— 而在此之前表里每一个扩展名都是普通 C++ 编译器会拒绝的方言。`.sycl`
不是:它的内容就是普通 C++。使它成为设备单元的是它交给谁 —— 一个带设备后端、且不接受
C++20 modules 的第二个编译器(icpx,或带 SYCL 前端的 clang)。

被否掉的替代是「让收窄的 glob 去承载 `.cpp`」。那会让同一个扩展名因为哪条 glob 先匹配
而指向两个不同的编译器,而设备构建赖以可读的接缝(设备代码只经 `extern "C"` 头进入程序)
正是因为文件名说明了一个单元在接缝的哪一侧。

这次加行**对既有构建是惰性的**,两个条件同时成立:设备扩展名不在 `default_source_globs`
里,所以没有任何 glob 变宽;而把这类扩展名写进 `sources` 在加行之前是硬错误,所以没有
任何文件悄悄换了角色。e2e 613 的第五段对**整张默认 glob 列表**做断言而不是对两个名字,
第三段则用同一份内容的 `.cpp` 拼法做对照 —— 只测 `.sycl` 的用例在一张「按内容分类」的
表上同样会通过。

配套的规则包在 `mcpp:plugins` 0.2.0:`mcpp.rules.sycl` 驱动 `xim:dpcpp` 载荷,
`mcpp.rules.hip` 在 NVIDIA 平台上把 HIP 当作 CUDA 运行时之上的一层头文件,
`mcpp.rules.spirv` 增加 `glslc` 路线(`xim:shaderc` 使它从一句声明变成一条路线)。
文档见 `docs/42-heterogeneous-builds.md` 的「lanes」一节。

### `mcpp clean --stale`:只清 target/ 里已无构建使用的指纹目录 (#565)

每次配置指纹变化都会在 `target/<三元组>/` 下新开一个目录,旧目录从不回收;`mcpp clean` 只有整删
一档,代价是全量重编,于是没人跑。`mcpp clean --stale` 以 `target/.build_cache` 记录的
(三元组, 指纹) 为当前,删掉记录过的三元组目录下其余兄弟目录并报告各自体积;未被记录但在
`--older-than`(默认 1d)之内写过的目录保留(`mcpp test` 的构建不写记录)。`--dry-run` 只列出。
没有构建记录时拒绝执行而不是猜;记录之外的目录(如 `mcpp pack` 的 `dist/`)不碰。
`fingerprint changed` 的警告末尾现在附带这条命令,让增长可见。

`--stale`、`--dry-run`、`--older-than` 三者任一都选中这一档:`mcpp clean --older-than 3d`
说的是一次有范围的清理,不该落进整删。负的时长被拒绝,`0` 表示不保留任何未记录目录。

### `mcpp search` 显示包的可用版本,`mcpp add` 的建议同样携带 (#487)

search 的命中行追加该包描述符 per-OS 版本表的并集:semver 降序、按键去重,默认显示最新 3 个
并以 `, ...` 标记截断,`--all-versions` 显示全部。描述符不可读或未发布任何版本的包保持原两列
输出——富化是尽力而为的展示,不是新的失败路径。

```
$ mcpp search imgui
  compat:imgui      Dear ImGui immediate-mode GUI library core sources       (1.92.8, 1.92.8-docking)
  mcpplibs:imgui    C++23 module package for Dear ImGui core and GLFW/OpenGL3 backends  (0.0.6, 0.0.5, 0.0.4)
```

`mcpp add` 未命中时的跨命名空间建议从裸 FQN 升级为带版本:`compat.eui-neo (0.5.6, 0.5.5, 0.5.3)`。
数据是白捡的——did-you-mean 扫描本就要打开每个候选 `.lua` 读身份(#278),版本只是同一段文本
的再一次遍历;排序复用 SemVer 解析(`version_req`),不可解析的键保留原文排在最后(#363 的
教训:任意的索引键无法从解析形态复原)。build 失败路径的同款提示同步升级,两条路径不说两套话。

排序与扫描各有单测钉住;e2e 162 断言 build 与 add 两侧的建议都带版本。#324 的遗留半边。

## [2026.9.5.4] — 2026-09-06

### 构建程序声明的文件输入,快路径此前不比较

`rerun_if_changed("data/table.csv")` 声明的是「这个文件的内容变了就重跑」。工程级快路径
在没有任何**源文件**比 `build.ninja` 新时跳过 `prepare_build`,而构建程序缓存正是在
`prepare_build` 里被读取的;快路径自己只问过 glob 输入的**路径集合**(#359),没问过声明
文件的内容。数据文件既不在 `src/` 下也没有 C++ 扩展名,mtime 扫描看不见它,于是改了数据、
`mcpp build` 打印 `Finished dev in 0.00s`、程序里编进去的还是上一次的字节。

快路径现在按缓存里记录的方式比较三类构建程序输入:glob 的路径集合、声明文件的内容哈希、
声明环境变量的值。e2e 612 用程序的**输出**做判据(陈旧的头文件与新的头文件让二进制打印
不同的字符串),并跑对照的另一半:输入没变时第二次构建仍然走快路径,否则「总是重建」也能
让第一条断言通过。发现它的是 `mcpp.tools.embed`——mcpp-plugins 0.1.1 里第一个非规则成员,
它把数据文件写成头文件,没有 action 可提交,所以完全落在这条路径上。

### 注释与文档里不再有装饰性符号

2026.9.5.3 的清理覆盖了 `docs/`、`README.md`、CHANGELOG、引擎源码、测试、示例与工作流
文件,没有覆盖 `bench/`、`tools/`、`scripts/`、`mcpp.toml` 与 `README.zh-CN.md`。程序
输出保留原样:用户在终端上读到的一行既不是文档也不是注释。`README.zh-CN.md` 同时补上英文
版已有的 Cortex-M 行,状态列改用与英文版相同的词。

## [2026.9.5.3] — 2026-09-05

### 官方构建插件集中为一个包:`mcpp:plugins`

规则包不再放在本仓库的 `examples/` 下。它们现在集中维护于
`mcpp-community/mcpp-plugins`,以一个包 `mcpp:plugins` 发布,消费者用 feature 选择成员,
在 `build.mcpp` 里以成员自己声明的模块名 import:

```toml
[dependencies.mcpp]
plugins = { version = "0.1.0", features = ["rules-spirv"], host-module = true }
```

命名收敛为两族:规则包 `mcpp.rules.<x>`,构建期工具 `mcpp.tools.<x>`;lib 根
`mcpp.plugins` 记录集合的版本。此前的 `mcpp.build.<x>` 撤回:那是引擎自己的模块族
(`mcpp.build.plan`、`mcpp.build.prepare`),插件不该与它同名。规则包规范曾以「模块名就是
裸包名,不能含点」为由撤回 `mcpp.rules.*`;I1(模块名由源码声明)落地后这个理由不再成立,
规范的 I8 与第 7 节按此修订。

**引擎为此扩了一处**:一个 `host-module = true` 的包,其解析后 `[build] sources` 里
—— 含 feature 加入的源文件 —— 的每一个模块接口单元都编成一个 host 模块,以各自声明的名字
注册,lib 根排在最前,feature 单元可以 import 它。只有清单里列出的源文件参与:未声明
`sources` 的包所推断出的 `src/**` 不被读取,所以此前发布的规则包暴露的仍是它当时暴露的那
一个模块。模块集合就是 feature 集合:未激活 feature 的单元不编译,import 它以未知模块失败。
e2e 610 分别断言这五条(含 `mcpp` 命名空间零告警、其他命名空间**每个单元一条**告警的对照);
`tests/unit/test_provisions` 覆盖接口单元的判定:实现单元、分区、全局模块片段与注释里引用的
声明都不算。

示例 09 与 10 像任何工程一样从索引消费 `mcpp:plugins`;`mcpplibs:rules-cuda@0.1.0`
在索引里保留并标注被取代。

### 设备源的判据是编译器,不是厂商

`SourceKind::Device` 的定义写着它陈述的是构建图里的角色 ——「由一个 mcpp 不驱动的
设备编译器编译」—— 并且明确说这样定义是为了让分类表**不按厂商长出一行**。而那张
扩展名表里恰好只有两行,都是 NVIDIA 的。

第二个设备 API 让这件事显形:一个写在带约束 glob 里的 shader 被拒绝为

    'scale.comp' is listed in [build] sources, and mcpp has no role for the
    extension '.comp'.

同一次运行里,规则包又被告知没有设备源并为此告警 —— 一个错误和一个警告在说同一个
文件的相反的话。

表因此扩到「由另一个编译器消费的语言」:CUDA 与 HIP,GLSL 的各个 stage 与无 stage 的
`.glsl`,HLSL,OpenCL C,Metal。共 18 个扩展名,完整清单见 `docs/42-heterogeneous-builds.md`。

这次扩表不能改变任何今天可用的构建,理由有两条且互相独立:设备扩展名**本来就不在**
默认 source glob 里,所以没有 glob 变宽;而这些扩展名今天在 `sources` 里是**硬错误**,
所以没有文件静默换了角色。两条都由 `tests/unit/test_source_kind` 断言,其中默认 glob
那条断言的是**整张列表**而不是曾经在场的两个名字。

### `mcpp.rules.spirv` 与 examples/10-vulkan-compute

新的规则把「GLSL 如何变成 SPIR-V」陈述一次,与 `mcpp.rules.cuda` 同形:引擎拥有图 ——
加速器轴、把 shader 路由到规则包而非 C++ 编译器的带约束 glob、动作边、指纹 ——
并且不认识 "vulkan" 或 "glslang" 这两个词;规则包拥有拼法。

它产出的是**头文件而不是目标文件**。SPIR-V 是程序交给 `vkCreateShaderModule` 的数据,
所以动作以 `role = "source"` 提交 —— 这是引擎**排在编译之前**的那一个角色,正是生成的
头文件需要的;`artifact` 角色的产物排在链接之前,那已经晚于包含它的那个编译单元。

示例 10 用同一份产物在三处得到同一个结果:宿主 ICD 上的 RTX 4080、只给 `VK_DRIVER_FILES`
的软件驱动载荷(无 GPU 参与)、以及 `mcpp build --no-accel` 下接缝后的 CPU 实现。

### 修正

- **变体切换不再被快路径回放。** 设备变体在指纹里,两次构建落在不同目录;而快路径在任何
  计划存在之前运行,回放的是**最后一次**构建的目录。实测:`mcpp build`、
  `mcpp build --no-accel`、`mcpp build` —— 第三次报 `Finished in 0.00s`,随后的 `mcpp run`
  执行的是 CPU 变体。build.ninja 的头行现在记录选择来自清单还是来自 `--accel`/`--no-accel`
  (`accel=default|override`),两条快路径只回放前者;缺该字段的旧图按未命中处理并被重写。
  e2e 611 与 `tests/unit/test_graph_shape` 断言。
- `MCPP_DEVICE_SOURCES` 以换行分隔。规则包若按 `;` 切分,对**恰好一个**设备源仍然正确,
  对两个则拼出一条不存在的路径;e2e 609 第一段以整张扩展名表作分母,当场把它抓了出来。
- glslang 若未链入 spirv-opt(`-Os not available; optimizer not linked`),规则包降级
  并告警一次,而不是让构建失败:可选的优化 pass 缺席不是错误,静默地不做优化才是。

### 文档

- 第 20 章由「加速器」更名为「异构硬件构建」(`docs/42-heterogeneous-builds.md`),副题指明
  GPU 与 AI 加速器目标以及宿主/设备混合编译;`accel` 键不变。
- 第 5 章与第 7 章(中英)补入 feature 选择的规则集合与 `mcpp.rules.*` / `mcpp.tools.*`
  命名;第 7 章中文版此前缺少命名一节,本次补齐。
- 文档、README、CHANGELOG 与代码注释里的装饰符号(告警、星标、勾叉等)全部移除;表格里
  只以符号承载的取值改写为词(`yes` / `no` / `partial` / `planned`)。

## [2026.9.5.2] — 2026-09-05

### 在编译任何东西之前比较机器的下界

有些机器事实**限定**了能为它构建什么,而忽略它们时,失败到得很晚。本轮的样本:
设备运行时不得新于它将运行其上的驱动;当它更新时,构建与链接都干净通过,程序在
第一次分配处失败,消息里既不提工具包也不提驱动。

两个数字在编译任何东西之前都是可知的。mcpp 不去问厂商的工具要它们 ——
`tests/unit/test_runtime_contract` 禁止 `src/` 里出现厂商探针,而且这条规则是对的:
一个学会跑一家厂商探针的引擎会学会跑四家。所以数字以**声明**抵达:

```toml
[[runtime.requirements]]
kind  = "version-floor"
value = "cuda.driver >= 12.0"
```

`mcpp.build.version_floor` 只做比较,**这个文件里不出现任何厂商名字**:
`cuda.driver` 是流经的数据。第二种后端不需要改动它。

### 探针通道:`mcpp::fact` / `mcpp::floor`(协议 v7)

构建程序陈述它**测得**的事实与它**需要**的下界,引擎比较并在不满足时给出两侧取值
(`version-floor-unmet`)。这是让 CUDA 探针得以整体离开 `src/` 的那条通道 ——
同样的读数现在由规则包产出,而它知道自己在跑哪个工具。

因此 **`mcpp self doctor` 的设备一节与 `mcpp.toolchain.devicehost` 一并删除**。
它读得对(载荷优先于宿主、`crt/host_config.h` 的宿主编译器上界、`nvcc --dryrun`
的不可达阶段),但它不属于引擎。新增 `tests/unit/test_core_vendor_probes`
在剥掉注释的源码上陈述这条性质,并自带分母:枚举到的文件太少即判失败。

### 逐 glob 的加速器约束

`[build] sources` 的条目可以带上它面向的加速器:

```toml
sources = [
  "src/*.cppm",
  { glob = "src/kernels/**/*.cu", accel = "cuda12.9+{sm_89}" },
]
```

构建按它收窄;`--no-accel` 整条排除;不覆盖它的 `--accel` 被拒并点名两侧
(`accel-mismatch`);匹配为空的约束被拒并点名该 glob —— 空匹配是笔误或搬走了的
目录,而不是空操作。

### `--accel` / `--no-accel` 现在也挂在 `run` 与 `test` 上

此前只有 `build` 有,实测后果是一个工程的 CPU-only 变体**能构建却不能运行**。
两个动词接受同样的两个开关,给出任一个都绕开各自的快路径 —— 缓存的产物是按上一次
构建的轴产的。

### 第二个编译器需要的两个答案

`MCPP_TOOLCHAIN_SYSROOT` 与 `MCPP_TOOLCHAIN_BINUTILS_DIR` 陈述 mcpp 传给**它自己**
那个编译器的 `--sysroot` 与 `-B`。规则包驱动一个 mcpp 并未解析的编译器时,那个
编译器对环境一无所知:sub-OS 里 C 库不在 `/usr/include`,汇编器不在 `/usr/bin`,
于是它遇到的第一个 `#include` 就失败。`hipcc`、`-fsycl-host-compiler`、任何会编译
自己产物的生成器都有同一个缺口。

`gcc::binutils_prefix_dir` 把 `-B` 的守卫收敛到一处,此前有三份副本,其中一份的
注释写着它是另一份的镜像。

### Linux 上的动态构建程序 helper 改用 `DT_RPATH`

RUNPATH 只对 helper **自己**的 needed 生效,于是一个在运行期打开宿主库的构建程序
在下一跳失败:实测 `dlopen("<sentinel>/lib/libcuda.so.1")` 报
`libdl.so.2: cannot open shared object file`,而持有它的目录就在 helper 的 RUNPATH 里。
mcpp 链接的产物早就因为这个原因带 DT_RPATH。链接策略进 helper 的缓存身份,
旧 helper 会被重建而不是被重放。

### `--offline` 跳过首次使用的沙箱引导

`--offline` 承诺不碰网络,而 `load_or_init` 在空 home 里克隆索引、经 xlings 装
ninja 与 patchelf。实测:空 home 下 26 秒 / 126 MB → 0.3 秒。

### `examples/09-cuda-kernel` 走两条路线,并拒绝它不能配的对

主路线是 clang(`-x cuda`):工程自己的编译器编设备单元,没有第二个宿主编译器、
没有宿主编译器上界、没有 CUDA 的宿主头挡路。nvcc 是备用路线,并按名拒绝两对:
宿主编译器超出 `crt/host_config.h` 所述上界(实测 gcc 16 + nvcc 12.9 即便加了
`-allow-unsupported-compiler` 也死在 gcc 自己的 `<type_traits>` 里),以及工具包
旧于 C 库(12.9 的 `crt/math_functions.h` 为宿主重声明 C23 的
`cospi`/`sinpi`/`rsqrt` 不带 `noexcept`,而 glibc 2.41+ 带)。

同一个缝下还有一份 CPU 实现,由 `cfg(not(accelerator = "cuda"))` 选中,于是
`mcpp build --no-accel` 编它、`mcpp build` 编 `.cu`,两侧都不需要手写条件。

实测(RTX 4080,驱动 550.144.03 报 CUDA 12.4,LLVM 22.1.8):`mcpp run` 与
`mcpp run --no-accel` 都打印 `12 24 36 48`,来自不同的产物目录,后者不含
`cudaMalloc`。

## [2026.9.5.1] — 2026-09-05

### 加速器支持:设备编译单元、产物身份的加速器维、以及没人做的宿主编译器配对

一个为某个计算能力编译的库,被另一个计算能力的构建消费时,链接干净地完成,
程序在第一次 kernel 启动时失败,消息里既没有包名也没有任何一侧期望的架构。
C++ 构建生态里没有任何一个系统把「这个二进制是为哪个架构编的」记进它的身份 ——
这是整个品类的空白,不是 mcpp 特有的。

**`SourceKind::Device`。** `.cu` 与 `.hip` 是设备编译单元:从不被扫描 import,
从不产出 BMI —— 没有任何设备编译器接受 C++20 modules。`.cuh` / `.hiph` 是头文件,
改动其一仍使快路径失效。设备扩展名**刻意不进默认 source glob**,理由与内置模块
扩展名表停在 `.cppm` 的理由相同:放宽它会让一个 vendored 了设备源码、在别处构建
它的已发布包在下次升级后突然开始编译它,而这是作者无法修复的破坏。

**产物身份的加速器维。** 携带设备代码的产物把它记在兼容性标签旁边,`tag_check`
比较它。成员判定按两条硬件里真实存在的机制放宽:家族目标覆盖同 major、minor 不低
于它的范围;内嵌的可移植形式覆盖下界之上的一切。AMD 两者都没有,靠 archs 一侧的
generic target 取得同样的覆盖,所以空的下界不放宽任何东西。

字段与标签并列而不是标签的一段,因为架构列表是集合,而标签是用 `-` 拼接、
其 triple 本身含数量不定 `-` 的字符串。一个比较器,两个存储位置。

**`accelerator` 作为多值 cfg layer。** 一次构建可以同时启用多个后端。比较是处处
成员判定,而不是只在 `any(...)` 里 —— 让组合子改变操作数含义会使
`all(accelerator = "cuda", accelerator = "rocm")` 变成不可满足,而不是「两者都启用」。

**宿主编译器上界,读而不抄。** nvcc 拒绝比它在自己的 `crt/host_config.h` 里声明的
上界更新的宿主编译器,而 mcpp 的载荷常常更新。因为宿主编译器由 mcpp 提供,
它可以在任何编译发生之前作答。上界从工具包读出,所以一个 mcpp 从未见过的工具包
同样能作答;解析不了的头文件不产生上界,也就不产生断言。

**`[build] accel` / `--accel` / `--no-accel`,以及 `[package] accelerators`。**
前三者之间的关系与 `[toolchain]` 和 `--target` 相同。`--no-accel` 是显式请求
「不要加速器」,这是在一个同时发布了设备构建的包中选中 CPU-only 变体的方式。
`[package] accelerators` 与 `platforms` 同形,并刻意与产物的 `accel` 是不同字段:
声明由人手写,产物字段从构建测量。

真机验证(RTX 4080 / CUDA 12.0 / 驱动 550.144.03):`examples/09-cuda-kernel`
经规则包编出设备岛并运行,`mcpp run` 输出 `12 24 36 48`。

设计与调研:`.agents/docs/2026-09-05-accelerator-support-design.md`、
`.agents/docs/2026-09-04-ai-accelerator-toolchain-ecosystem-survey.md`。
新增手册章节 `docs/42-heterogeneous-builds.md`(中英双份)。

## [2026.9.4.3] — 2026-09-04

### `mcpp run` 报告程序自己的退出码

在此之前所有非零退出码都被折成 `1`,为的是让 `2` 表示「起不来」以区别于「跑了但
失败」。区别值得保留,代价不值得:`main` 返回 `3` 的程序让 `mcpp run` 退 `1`,
qemu 报 `3` 的裸机镜像同样到达为 `1`。一条报不出退出码的命令没法写进脚本,而这
正是 `mcpp run` 的主要用途。

取值空间分三段,只有第一段属于程序:

| 区间 | 含义 |
|---|---|
| `0`–`124` | 程序自己的退出码,原样透传 |
| `125`–`127` | 尝试启动但被拒绝(`127` 找不到 / `126` 不可执行 / `125` 其他) |
| `2` | mcpp 在尝试启动之前就拒绝了(用法、配置、解析) |

中间那段是 `env`、`timeout`、`nice` 早已在用且被 shell 文档化的取值,所以 `126`
与 `127` 带着惯常含义到达。程序自己也可以退 `125`–`127`,mcpp 不靠数字区分 ——
启动失败一定向 stderr 写出原因,程序自己的退出码从不写。

`mcpp test` 不变,仍为 `0`/`1`:它聚合多个程序,没有单一退出码可透传。

**兼容性**:mcpp 自身的配置错误仍是 `2`,与其余所有命令一致 —— 变的只有「尝试
启动后被拒」这一种情况,而那时程序根本没运行。契约写在 `docs/11` §6。

### 没有构建进程能比启动它的 mcpp 活得更久

实测:每一次被 `timeout` 终止的 `mcpp run` 都留下一个空转占满一个核的 ninja,
其中一个的工作目录已经是 `(deleted)`、比它所属的整个沙箱活得还久。任何用
`timeout` 包住 mcpp 的 CI,每超时一次泄漏一个忙核。

子进程现在进入**自己的进程组**(Windows 上是 job object),mcpp 在收到
SIGINT/SIGTERM/SIGHUP 时对该组发 **SIGKILL**。用 SIGKILL 而不是 SIGTERM 是必要
的:ninja 把信号记进标志位,只在等待子进程处才检查;一个没有命令在跑的 ninja
永远到不了那个检查点,礼貌的信号被记录且永不执行 —— 那正是那些孤儿所处的状态。

守卫从单槽改为**多槽登记表**:一个跨构建的 `[hooks]` 命令与构建自己的 ninja 会
同时被守卫,单槽会让后注册者解除前者的守卫。

### `MCPP_NINJA_DEBUG`

设置后向 ninja 追加 `-d <topics>`(如 `explain`)。用于那个还没定因的 ninja 空转:
`ptrace_scope=1` 与 `perf_event_paranoid=4` 都取不到栈,而把 gdb 变成 ninja 的父
进程之后空转就不再发生 —— `-d explain` 是唯一能对这种进程取证的手段。

## [2026.9.4.2] — 2026-09-04

### Cortex-M 有 C 库了:`libdir` 填上,而它的键是**三元组**

`xim:picolibc-arm@1.8.12` 带七个多库(picolibc + compiler-rt builtins,同一个
LLVM 一起构建)。工程一行选入:

```toml
[target.thumbv7m-none-eabi]
sysroot = "xim:picolibc-arm@1.8.12"
```

**`libdir` 这一列在 ARM 上是三元组,不是 `<march>/<mabi>`,而差别是一次
无人报告的 ABI 替换。** riscv 的 `mabi` **就是**浮点 ABI(`lp64d` 与 `lp64` 是
两个值);ARM 的 `mabi` 是过程调用标准,两个变体都是 `aapcs`,浮点 ABI 在三元组的
`eabi`/`eabihf` 后缀里。于是 `armv7e-m/aapcs` 会给两份互不兼容的库命名同一个目录。

实测(构建 `xim:picolibc-arm` 时):按 `<march>/<mabi>`,七个档位塌成五个目录,
`armv7e-m/aapcs/libc.a` 带着 `Tag_ABI_HardFP_use` —— 硬浮点的构建,坐在软浮点
程序会去找它的位置上。**构建期什么都没报。**

填这一列**不**给这些行默认配 C 库:只有解析出 sysroot 之后才会读它,目标表仍然
不绑定任何一个。零 libc 仍是默认,这只是让选入这件事能成立。

判据是浮点 ABI 而不是「链接通过」:`tests/e2e/338` 构建**软浮点**那一行,断言产物
里没有硬浮点 ABI 标记,然后启动它并读退出码。并且断言产物**不为空** —— 实测:
缺了 crt0 的链接会成功并报 `Size fw  text 0 data 0`,一个格式良好、什么都没有的
ELF,任何只看 `Finished` 的检查都会放行。

runner 有了名字,工具有了档位,`--locked` 成为断言,`mcpp emit sbom`。

### 一条命令,加具名的例外

`mcpp run` 覆盖常见情形的**全部,真实硬件也一样**。在设备上「运行一个程序」意味着
写进去、复位、接上输出、读回退出状态 —— 这是**一条**命令(`probe-rs run`、
`qemu-system-* -kernel`),不是几条。板级包把它作为**默认** runner,于是开发者从
模拟器换到真板时,**敲的命令不变**。

```bash
mcpp run                     # 默认;模拟器与真板同一条
mcpp run --runner flash      # 具名的例外:只写不跑、看串口、起调试服务端、擦片
mcpp run --list-runners      # 这个工程提供了哪些
```

**引擎不认识任何 runner 名字。** `flash`、`serve`、`deploy`、`submit`、
`logcat` 对它一样陌生。**引擎里若有一份固定的名字表,就等于由引擎决定哪些领域可被
表达** —— 一个 web 包将无法自己加 `serve`。

**写程序名,不要写路径。** mcpp 先找本包 `[xlings] deps` 声明的载荷 `bin/`,
再找 `PATH`。用 `xpkg_dir` 拼绝对路径是多余的,而且引入了一个失败模式:声明不是
安装,查询返回空则没有配置任何 runner 而无话可说。

是否终止由 `mcpp::runner_longlived(name)` **声明**:
`openocd -c "program … exit"` 会终止而 `openocd -c "init"` 不会,拼写到最后一个
参数为止都一样,没有任何 argv 能表达这个区别。

`mcpp::run_exclusive()` 陈述「这个目标的运行不能重叠」—— 对一块板、一张 GPU、
一个串口、一个单席位 license 同样成立,`mcpp test` 据此串行化。

### `--locked`

锁一直是解析之后写、从不读回。现在它是断言:发生的解析必须等于记录的解析,不等则
**点名移动了的包与两个版本**。

**它绝不能遇上快路径。** 实测:加闸之前,一份被故意改坏的锁通过了
`mcpp build --locked` 并打印 `Finished` —— 旗标被接受、构建正确、**断言从未跑到**。

### `mcpp emit sbom`

CycloneDX 1.5,覆盖**已记录**的解析。读锁而不是重新解析 —— 一份描述了与所构建
者不同的图的文档比没有更糟。归在 `emit` 之下而不是新开一级命令:`emit` 已经是
「生成描述本工程的文档」。

### 工具有了档位,而且依赖声明的工具现在真的会被装

包依赖从一开始就有 `[dependencies]` / `[build-dependencies]` / `[dev-dependencies]`
这条轴,工具只有一张表。一个同时点名模拟器与调试探针的板级包,会把两个都装给每一位
消费者,包括只想把库编出来的那一位。

```toml
[xlings.workspace]
"xim:qemu-arm"  = "9.2.4-1"                             # 不写就是从前的行为
"xim:probe-rs"  = { version = "0.24.0", when = "run"   }

[feature-xlings.hardware]
"xim:probe-rs"  = "0.24.0"                              # 不要这个 feature 就永不下载
```

| `when` | 由谁安装 | 传播到消费者 |
|---|---|---|
| *(不写)* | 每个构建命令 | 是 |
| `build` | 每个构建命令 | 是 |
| `run` | `mcpp run`、`mcpp test` | 是 |
| `dev` | 只有声明它的那个包作为根时 | **否** |

**不写 `when` 保持今天的行为,所以没有迁移。**

**同时:`[xlings.workspace]` 的供给扩到全图。** 在此之前只有根工程的声明会被
安装,而查找(runner 按裸名找程序)已经跨全图 —— **在没有任何东西安装过的目录里
查找,是只可能失败的查找**。两者现在由同一个表达式定义。

档位带来的一个危险已被堵上:`mcpp build` 装得比 `mcpp run` 需要的少,而 run 的
快路径正是为跳过那一步存在的。构建缓存记下「这次构建留下了未安装的 run 档工具」,
`mcpp run` 的快路径据此拒绝该条目 —— 与它拒绝声明了 runner 的条目同理。

判据不测「装成了没有」,而测**mcpp 要装什么**:`MCPP_NO_AUTO_INSTALL=1` 下拒绝供给
并**点名它本来要装的集合**,于是 `build` 与 `run` 两条命令的差集就是被测的性质,
一次下载都不需要(`tests/e2e/335`)。

### ARMv7-A:第一个带内存管理单元的 32 位目标行

`armv7a-none-eabi` 与 `armv7a-none-eabihf` 两行,`verified`。表里其余每个 32 位行都是
M-profile:MPU 按基址与上限描述区域,没有页表项。A-profile 有真正的 MMU,于是它是第一个
能被问「**32 位**机器的页表项长什么样」的目标 —— 这正是 openarch 的地址空间抽象从未被
一台 32 位机器问过的问题。

实测 2026-09-04(`xim:qemu-arm@9.2.4-1`):两行都在 `-M virt -cpu cortex-a15` 上启动、
经半主机打印并报回退出状态。

**软浮点行同样需要 `-mfpu=none`,而这是在这个架构上重新实测的**,不是从 M-profile
推过来的:`armv7a-none-eabi` 在软浮点 ABI 下对一次 float 乘法仍发出 VFP 指令。

**半主机的退出调用与 M-profile 拼法不同。** AArch32 的 `SYS_EXIT`(`0x18`)把原因码
**直接**放在 `r1`;Cortex-M 传的 `{reason, code}` 块是 `SYS_EXIT_EXTENDED`(`0x20`)。
实测:把块传给 `0x18` 打印正确而**退出状态是错的**,只看输出的测试看不出来。

那条量化 `-mfpu=none` 的单元测试,谓词曾是 `starts_with("thumb")` —— 一个**拼法**
而不是它要陈述的性质。新行加进来时规则适用而测试**静默跳过**了它们,每条断言依然通过。
谓词已改为「32 位 ARM」。

### `mcpp run` 接受 `--features` 与 `--profile`

`build` 与 `test` 一直有这两条轴,`run` 没有 —— 于是 `run` **只能执行上一次 `build`
恰好留下的东西**:没有任何一种写法能跑一个 release 产物,或一个开了 feature 的产物。

而这正是整个设备面赖以成立的形状:板级包把「模拟器」与「真板」表达成 feature,
所以 `mcpp run --features hardware` 才是板子到手那天开发者敲的命令。**方案里唯一一个
自己跑不起来的场景就是它。**

### 顺带修掉一个既有缺陷:构建缓存不看 feature

缓存条目按 (target, profile, cache mode) 索引,而**输出目录按含 feature 的指纹索引**。
于是 `mcpp build --features loud` 写下的条目指向 loud 的目录,下一次**不带 feature 的**
`mcpp build` 命中它、0.00s 报成功,**把带 feature 的产物交给一个没要 feature 的请求**。

实测(修复前):同一个工程连续三次构建打印 `quiet`、`LOUD`、`LOUD`。

条目现在记录它的 feature 集合(归一化,`a,b` 与 `b a` 同一);两条快路径都比对它。

### 发现性

`mcpp why runners` 列出本工程提供的 runner,与其余解析结果并列;
`mcpp run --list-runners` 是同一份读取,单独报告。

新增 `docs/41-devices.md`、`docs/51-supported-versions.md`(中英双份)。
指令协议版本 6。

## [2026.9.4.1] — 2026-09-04

Cortex-M 落地为七个目标行,freestanding 链接开启死代码段消除。

裸机目标表从四行增至十一行。M-profile 是七行而不是一行:为 `thumbv7em` 构建的
目标文件使用 Cortex-M0 没有的指令,两种拼写产出互不兼容的目标文件,而表存在的
理由正是让 `--target <triple>` 单独足以产出正确的目标文件。

```toml
[build]
target = "thumbv7em-none-eabihf"
```

**浮点 ABI 不决定 FPU 是否被使用。** `eabi`/`eabihf` 由 clang 从 triple 读出,
它约束浮点值如何跨越函数边界,不约束函数内部发什么指令 —— 而 `thumbv7em` 架构
蕴含 FPv4-SP。实测:软浮点 ABI 下 clang 对一次 float 乘法仍发出 `vmul.f32`,在
没有 FPU 的 Cortex-M4 上于运行期触发异常,而编译与链接都是干净的。每个软浮点行
因此携带 `-mfpu=none`,包括架构本来就没有 FPU 的那几行 —— 一行陈述它保证的性质,
而不是从一个可以改变的默认值继承它。

freestanding 编译加 `-ffunction-sections -fdata-sections`、链接加 `--gc-sections`。
依赖的目标文件无条件进入链接(不像归档成员那样按未定义符号拉取),当 C 库改由
依赖图提供时,没有死代码段消除的镜像会装进整份 C 库,而 Cortex-M 器件只有几十 KB。

**链接脚本因此以新的方式承重**:中断向量表不被任何东西引用,`--gc-sections`
会回收它,板级脚本必须写 `KEEP(*(.vectors))`。

同时回填了 `docs/13` 中两条已被 2026.8.28.2 推翻的限制:当图中有包提供
`hosted-standard-library` 时,裸机目标上的异常、RTTI 与 `import std` 均可用。

## [2026.9.3.2] — 2026-09-03

`[xlings.workspace]` 的**推荐书写形态**定为命名空间在键上,官方包全部使用它;
mcpp 打印的建议行随之改成同一形态。

```toml
[xlings.workspace]
"xim:picolibc-riscv" = "1.8.12"
```

> **建议行是会被照抄的。** `[xlings] deps` 的替代提示此前给出的是
> `picolibc-riscv = "xim:1.8.12"` —— 命名空间在版本上。那种形态仍然接受,但它是
> **物化出来的文件**所用的词汇(那里的键是 xvm target,scope 限定版本),不是作者
> 书写的词汇(先点名一个包,再说用它的哪个版本)。一个教人写非推荐形态的提示,会
> 把约定推向它自己的反面。

### 变更

- `[xlings] deps` 的替代提示改为推荐形态,键带引号(TOML 裸键不能含冒号)。
- `docs/05` §2.13 明确写出推荐形态与它的理由,并说明另一种形态为何仍然接受;
  `docs/13` 与 `examples/07-project-subos` 的示例改成推荐形态。中英双份。

行为不变:两种形态解析结果完全相同,物化出来的 `.xlings.json` 也不变。

## [2026.9.3.1] — 2026-09-03

`[xlings]` 收敛成一张表。`[xlings.workspace]` 说出工程用哪个包、用哪个版本,mcpp
既供给它也把它物化成解析用的钉;`deps` 被取代;`envs` 移除;发布出去的描述符第一次
带上安装期的边。

设计与全部实测见
[`.agents/docs/2026-09-03-xlings-workspace-as-the-one-table.md`](.agents/docs/2026-09-03-xlings-workspace-as-the-one-table.md)。

> **一般形态比它自己的简写弱。** `docs/05` §2.13 写着 `[toolchain]` 是编译器那一项
> 的便捷写法、`[xlings.workspace]` 是一般形态;而 `[toolchain]` 会装
> (`resolve_xpkg_path(…, autoInstall=…)`),一般形态什么都不装。两个键说的是同一件
> 事,差别只在 mcpp 拿这句话去做什么 —— 而它们对应的那套机制,书写面只有一个。

### 变更

- **`[xlings.workspace]` 成为唯一的表。** 一条条目产出两个投影:一个安装地址
  (`[<ns>:]<target>[@<version>]`,供给用)与一份解析钉(`[<ns>:]<version>`,写进
  `.xlings.json` 的 `workspace` 对象)。命名空间写在键上或版本上都接受——
  `"xim:picolibc-riscv" = "1.8.12"` 与 `picolibc-riscv = "xim:1.8.12"` 是同一条,
  写在键上必须带引号(TOML 裸键不能含冒号);两半都写且不一致是错误。`""` 表示
  「存在即可,版本不限」,这是手写项目文件里已经在用的拼法。平台键取 xlings 自己的
  `linux` / `macosx` / `windows` / `default`,`macos` 作为别名保留。

- **`deps` 被取代,但仍然生效并被报告。** 报告里给出该写的那一行。**不拒绝**——拒绝
  会落到依赖的 manifest 上,而钉了那个包精确版本的工程改不了它。同一个包在两张表里
  给出两个版本则是硬错误:两者按顺序供给而后者赢得钉,接受它等于装一个、解析另一个。

- **`[xlings.envs]` 移除。** 它曾被物化进 `.xlings.json` 而没有任何东西读它:
  xlings 里两处 `envs` 分别属于某个程序的 shim 记录和某个 SubOS 的 provider 段,
  都不是这个形状;mcpp 自己给程序的运行环境来自 runtime binding。现在这个键是错误
  ——**一个什么都不做的键,在有东西声称它有效果时更坏**。

- **发布的描述符带上 `xpm.<platform>.deps`。** 此前 `mcpp emit xpkg` 一个字都不写,
  安装期的边只能手写进 `xpkg.lua` —— `riscv-virt-rt` 0.3.0 因此发出去时没有它自己
  目标行指名的 C 库。声明按**未解析**的形态保留在 `workspaceByPlatform` 里,因为
  描述符每个平台一块,而按本机解析已经丢掉了另外两个。

- **`[xlings]` 的三档继承写进文档。** 不写 `subos` 就是机器的环境加上工程自己的条目;
  写了 `subos` 就是隔离,机器那层不参与;工程内执行的 `xlings use` 压过两者。这条
  行为一直如此,而 mcpp 此前一字未提。

### 行为变化

- `[xlings.envs]` 从被忽略变成硬错误。索引里没有任何包用过它。
- `[xlings] deps` 仍然生效,但会打印一条指出替代写法的警告;`--strict` 下它是错误。
- 同一个包在 `deps` 与 `[xlings.workspace]` 里给出不同版本,现在被拒绝。

## [2026.9.2.1] — 2026-09-02

`[target.<triple>].runner` 对每一个目标生效,启动失败不再无声,`mcpp test` 把跑不起来
的测试报成 not run 并退 2,`[xlings]` 的值可以按宿主平台给出。

设计与实测见
[`.agents/docs/2026-09-02-runner-beyond-baremetal-design.md`](.agents/docs/2026-09-02-runner-beyond-baremetal-design.md)。

> **一个键被解析、被类型检查、被文档记录,而读它的那处代码在读之前就返回了。**
> `choose_runner` 在 `os == "none"` 之外一律返回空模板,于是宿主交叉目标
> (x86_64 上构建的 `aarch64-linux-musl`)的 runner 从未被查询过:`mcpp run` 裸执行
> 产物,内核以 `ENOEXEC` 拒绝,而 `run_exec` 把这次拒绝变成一个不打印任何东西的
> 127。同一层的有界启动器在自己的声明里写着「『起不来』与『跑了但失败』不能共用
> 一个退出码」,而它的两个调用方都靠**再 spawn 一次**来回落,把第一次的 errno 丢掉。

### 修复

- **`[target.<triple>].runner` 对每个目标生效。** freestanding 谓词只决定一件事:
  没有 runner 时是否在任何 spawn 之前就失败。宿主能不能执行一个外来 ISA 的产物不再
  被预测 —— 这台机器上 `binfmt_misc` 注册了 qemu-user 就能跑,报告 #544 的那台不能,
  而两者的三元组相同。mcpp 要么执行工程声明的 runner,要么尝试启动并报告内核的回答。

- **runner 的程序由 mcpp 定位,不由 `posix_spawnp` 定位。** 先在 `[xlings] deps`
  声明的每个载荷的 `bin/` 里找,再走 `PATH`。裸名在 `PATH` 上解析到的是 xvm 垫片,
  而垫片按**当前 SubOS** 回答而不是按包所在的位置回答(e2e 130 在 CI 里记录过这一条:
  同一个 job 里 `qemu-system-riscv64 --version` 成功,而 `mcpp run` 执行同一个裸名
  得到「未安装」)。「哪儿都找不到」在任何 spawn 之前判定,并且是错误而不是回落到
  裸执行:让产物在另一个解释器下带着另一组参数运行,正是这个键存在要防止的失败。

- **启动失败被定型并且只被报告一次。** `DeadlineRun` 与 `BoundedOutcome` 带上
  spawn 错误码;`run_exec`、`capture_exec` 与两个 deadline 包装各多一个末位
  `int* spawn_error`。调用方要了错误码就由调用方报告,没要就由启动器自己报告。
  没有第二次 spawn。

- **`mcpp test` 有了第四种状态。** 产物这台宿主装载不了的测试既没有通过也没有失败。
  它被报成 **not run**,原因在确立时打印一次,在汇总行里以与失败同等的分量再出现一次,
  退出码是 2 —— freestanding 的 no-runner 路径对同一种处境早就用这个码。1 保持
  「跑了并且失败」,0 保持「每个测试都跑了并且通过」。`--message-format json` 带上
  `"status":"not_run"` 与每条记录的 `reason`,汇总记录带上 `not_run` /
  `not_run_reason`;`--workspace` 另加 `tests_not_run` 与 `unrunnable_members`。

- **`--no-runner`,`mcpp run` 与 `mcpp test` 都接受。** 「这台宿主能直接执行该产物」
  是关于宿主的事实,而 manifest 没有宿主轴:`[target.<triple>]` 按目标索引,
  `[xlings] deps` 没有任何索引。为 x86_64 开发者写的 runner 在 aarch64 宿主上同样会
  被读到,而那里模拟器既无用也装不上。旗标由那台宿主上的操作者给出,因为只有那里
  知道这件事。

- **`[xlings]` 的值可以按宿主平台给出。** `deps` 的一项与 `[xlings.workspace]` 的一个
  值都可以写成 `{ linux = "...", macos = "...", windows = "...", default = "..." }` ——
  xlings 自己的 `.xlings.json` 对 `workspace` 接受的就是这个形式,`macosx` 作为它的
  拼法一并接受。在 manifest 加载时对本机解析,因此下游每一个读者看到的仍然是一张平表。
  未知的平台键是硬错误。在此之前 `[xlings.workspace]` 会**静默丢掉**一个表值,而
  `[xlings] deps` 根本没有条件化形式 —— 这让 `deps = ["qemu-user-aarch64"]`
  (索引里只为 x86_64 构建的包)在其余每一类宿主上都是硬构建错误。

- **`[target.<triple>]` 的未知键普查覆盖数组。** `runnerX = ["x"]` 会被报出来,
  而支持键的清单里补上了 `runner` —— 此前普查刻意跳过数组,代价是这张表读取的唯一
  一个数组键既不在清单里,拼错了也无人报告。

- **诊断名出的是规范拼法。** 六处消息此前打印驱动报出的三元组;其中三处打印的是
  一段供粘贴的 `[target.<triple>]`,而在 macOS 上那是 `arm64-apple-darwin24.6.0`,
  没有任何 `[target.…]` 查询会命中它。`RunnerChoice::tripleKey` 与查询本身在同一处
  求出,两者不可能各说各的。

### 行为变化

- 宿主三元组下已经声明的 `runner` 从此生效。在其程序缺失的宿主上,`mcpp run` /
  `mcpp test` 现在带消息失败,而不是静默裸跑产物;`--no-runner` 是出口。
- 此前对跑不起来的产物报 `FAIL (exit 127)` 的 `mcpp test` 现在报 `NOT RUN` 并退 2
  (仍然非零,CI 作业不会因此改变颜色)。
- `[xlings] deps` 与 `[xlings.workspace]` 接受表值;带未知平台键的表此前被丢弃,
  现在是错误。

## [2026.9.1.1] — 2026-09-01

#540 的七条审计,加上核验它们时挖出的四条没有人报过的。它们几乎全是同一族:
**mcpp 关于自己说了一句话,而 mcpp 不遵守它。**

完整核验、量化与设计见
[`.agents/docs/2026-08-31-issue540-seven-audit-findings.md`](.agents/docs/2026-08-31-issue540-seven-audit-findings.md)。

> **一条规则写在一处,却由它的一份手抄件来执行。** `kKnownBuildKeys`、
> `kKnownConditionalBuildKeys` 与 xpkg 的 `target_cfg` 列表,都是别处已有机器可读
> 形式(紧挨其上的 `doc->get_*()` 读取点、`BuildInputs` 的成员表)的转录,三份都
> 漂移了 —— 而 `kKnownBuildKeys` 漂移了**两次**,第二次就发生在描述第一次的注释上方
> 八行。代价不是少了一条警告,而是**一条假的警告**:`[build] has unsupported key
> 'std-module' (ignored)`,说的与实际发生的事情正相反。

### 修复

- **`[xlings] deps` 的供给从不检查自己是否成功。**(它的第一个真实受害者是本仓库自己的 e2e 88 —— 见 CHANGELOG 末尾) `xlings::call` 返回
  `expected<CallResult, string>`,只要子进程跑起来就处于**值**态 —— 能力自身的状态
  在 `CallResult` 里面,因为 xlings 讲完 NDJSON 协议后按设计退 0。调用点只测了
  `if (!r)`,于是 xlings 能报出的每一种失败都被读成了成功:

  ```
  $ mcpp build                      # deps = ["definitely-not-a-real-package"]
  Provisioning [xlings] deps (definitely-not-a-real-package)
      Finished dev [unoptimized + debuginfo] in 0.12s
  ```

  记号随后把这次假成功变成**永久**的 —— 下一次构建连 `Provisioning` 都不再打印。
  #531 自己的注释写着它修的缺陷是「声明看起来被接受了却什么都没做,这是一个配置键
  能有的最坏形态」;没人读结果,它的修法重现了那个形态。正确写法就在同一个文件里
  ——依赖安装路径写的是 `if (r && r->exitCode != 0 && …)`。

- **该路径不认 `MCPP_OFFLINE`,也不认 `MCPP_NO_AUTO_INSTALL`。** 它自称与
  `[toolchain]` 平权,而那条先例在任一开关下**硬错**并且报出触发的是哪一个。现在
  两个都认,拦的是安装**动作**而不是整块 —— 已供给好的工程仍然离线构建得出来。

- **记号记录的是全局效果,却存在项目里。** 安装落在 registry(刻意如此,原注释说明
  了理由),而 `<project>/.mcpp/.xlings-deps.stamp` 记着它。清掉或换掉 `MCPP_HOME`,
  项目仍然声称已装;`mcpp clean` 只删 `target/`,也清不掉。改按依赖列表的哈希存进
  registry,并且**只在成功时写**。

- **`[build] std-module` / `std-compat-module` / `std-module-flags` 被读取,却被报成
  unsupported。** 三个键在 #494 被移入 `[build]` 正是为了让它们可条件化,而
  `kKnownBuildKeys` 从未收录 —— 唯一一句关于它们的话说反了。

- **条件轴拒绝 `BuildInputs` 的两个成员。** `std-module-flags`(#494 就是为这条轴
  才把它挪上来的)与 `private_include_dirs` —— 后者更严重:xpkg 描述符的
  `target_cfg` 块,也就是**同一条轴的另一套语法**,是接受它的。两条列表的消息现在都
  由列表本身生成。

- **`[features]` 是唯一一个完全没有 schema 检查的结构化段落。** 把 `include_dirs`
  误写进 feature 里会零诊断地构建成功,而同样的错误写在 `[build]` 里会被报出来。

- **`mcpp build --help` / `mcpp test --help` 说默认档位是 release,而它是 dev。**
  六处说得对(解析器、它的注释、docs/05、一条 e2e、mcpp 自己的 mcpp.toml、
  `mcpp pack --help`),两处说错。`prepare.cppm` 里那条字段注释是没被报告的第三处。

- **`mcpp index update <name>` 承诺按索引筛选,而它只筛项目级索引。** 限制此前只写在
  一条注释里 —— 一个只有实现者看得到的地方,从外面看与「这功能坏了」无从区分。

### 新增

- **`[target.'cfg(<层> = "…")'.build]` —— 按已解析目标侧条件化(#494 / #540)。**
  docs/14 用一整节记载了这个能力,包括为什么它不能用 feature 选择代替;而
  `cfgpred::Ctx` 只由三元组构造,所以每一个这样的段落都被**静默**丢弃,包成功构建
  在错误的 C 库配置上。五个层名 `compiler` / `compiler-runtime` / `kernel-abi` /
  `c-abi` / `c++-abi` 现在是谓词的键,可与三元组键在 `all`/`any`/`not` 下组合。

  层谓词**不能**选择依赖 —— 层是从依赖图解析出来的 —— 这种段落会被报出并忽略,
  而不是被静默丢弃。

- **mcpp 不认识的 cfg 键会被报出来。** 求值器过去对未知键返回假,而那与「这一段本就
  不该匹配」读数完全相同。词汇表从求值器**导出**而不是被转录 —— 否则这条诊断自己就
  会成为本次发布正在修的那第五份手抄件。

- **[`docs/specs/exit-codes.md`](docs/specs/exit-codes.md)(SPEC-003)。** 2026-08-08
  的协议设计文档 §R4 把这份契约指派给了 `docs/specs/`,它一直没有写。`docs/11` 那张表
  落地的是 usage/internal 的一半;命令**跑了并且失败**时返回的 `1` 既不在表里也不在
  别处 —— 而按信封命令划定的那张表**给不出** `4`。

### 变更

- **`c-abi` 层报的是库名,不再是三元组的 env 段。** 二者在 `musl` 上重合,在 `gnu`
  上分叉:Linux 上它请求的是 glibc,Windows 上它命名的是工具链的 MinGW 形态,而后者
  的 C 运行时是 UCRT。docs/14 一直把实现列作 `glibc`/`musl`/`picolibc`,e2e 296 的
  文件头也把它期望的报告写作 `c-abi glibc (payload)`。在这个值只被打印的年代这只是
  措辞不一致;它现在是用户书写的谓词值。请求那一侧保留三元组的拼写(规范 §3.4),
  两者经 `c_abi_request_satisfied` 比较而非按相等。

- **`mcpp::target_libc()` 的文档改为它实际回答的问题** —— 供给 sysroot 的那个**载荷**
  包,而这个值是目标侧解析的一项**输入**。要按已解析的层分支,用层谓词。

## [2026.8.30.2] — 2026-08-30

六处缺陷,来自 #527 / #529 的分析,外加一处在实现 review 时挖出来、没有人报过的。
它们分属两族:**记录存在而做决定的代码不读它**,以及**运行期搜索路径把「声明的」
和「这台机器碰巧装了的」混在一起**。

完整分析、量化与设计见
[`.agents/docs/2026-08-30-issues-527-529-535-537-analysis-and-design.md`](.agents/docs/2026-08-30-issues-527-529-535-537-analysis-and-design.md)。

> **host 依赖的规则按轴分,而这个分叉是刻意的。** **工具链属于 mcpp 的契约**:
> `import std` 可用、闭包可计算、同一份构建在别的机器和 CI 上一致,都是关于
> 「一个 mcpp 解析得出、叫得出名字的编译器」的陈述,所以 `[toolchain] = "system"`
> 被**明确拒绝**(`msvc` 是唯一例外)。**而程序链接哪些库是程序自己的事**:
> 工程可以链 host 的库或自己的 `.so`,mcpp 说明代价并指出 mcpp-index 那条路,但不拒绝。

### 修复

- **`mcpp test` 每次调用都在重算一份没有变化的答案(#529)。** 两个 post-link ELF
  pass 都写了读回优化(stat 没变 ⇒ 复用上次判定),而 `prepare_build` 每次调用都用
  一个**全新的 json 对象**重写 `resolution.json` —— 那里面没有这两条记录。于是每次
  调用一开始,就把自己后端待会儿要找的备忘录删掉了。

  记录改存进 `.mcpp-runtime-verdicts.json`(它本来就活得过 `prepare_build`),
  `resolution.json` 继续发布一份副本 —— 这正是 `sync_resolution_verdict` 已有的
  形态。同时:
  - 剪枝的判据从「不在本次 plan 里」改为「产物已不在磁盘上」。`mcpp build` 与
    `mcpp test` 共用一个输出目录而 link unit 集合不同,前一个判据让两条命令互删
    对方的记录;
  - 记录的失效键纳入 SubOS farm 的 `.xlings.json` 时间戳与 `MCPP_ALLOW_HOST_LIBS`
    —— 让备忘录持久化,就产生了一条以前不存在的正确性义务。

  实测(10 个 link unit,每个 11.5MB,全热):

  | | 之前 | 之后 |
  |---|---|---|
  | `mcpp build -p <member>` | 0.70s | 0.32s |
  | `mcpp test -p <member>`(紧接 build) | 3.15s | **0.36s** |
  | `mcpp test -p <member>`(连续) | 1.95s | 0.40s |

- **`path` 依赖里新增一个源文件,fast path 看不见。** 陈旧性扫描只覆盖被构建的那个
  工程,于是 `mcpp build` 报 `Finished dev in 0.00s`,而那个模块从没编译过。内容改动
  之所以还能被抓到,靠的不是扫描,是 ninja 重链后的事后放弃。这是 #359 那条形态
  ("glob 输入变了而现存文件的 mtime 一个没动")在它当年没有覆盖到的目录里。
  workspace 成员之间就是 `path` 依赖,所以这不是边角情况。

- **`[toolchain] system` 现在被明确拒绝,而不再崩溃(#527 Bug 1)。**
  它此前配合 `build.mcpp` 会死在 `posix_spawnp('') failed (error 2)` —— 一条以崩溃形式
  出现的"拒绝"不是政策,是穿着政策外衣的 bug。

  **mcpp 只用它自己管理的工具链构建。** `PATH` 上的编译器无法被识别、无法被复现,于是
  `import std` 可用性、运行期闭包、"同一份构建在另一台机器上"全都不再是 mcpp 能承诺的
  东西。拒绝消息给出该写什么、去哪看可选项,并点明 `msvc` 是**唯一例外**
  (它点名的是一个族,mcpp 定位其安装),同时说明**host 库是另一条轴,不在拒绝之列**。

- **`standard = 26`(不带引号)被静默忽略。** 键被文档写成字符串,而 `get_string` 对
  裸整数返回空,于是工程按默认档位编译、零诊断。#527 自己的三处示例就是这么写的。
  两种拼法现在都接受。

### 新增

- **`[workspace.package]` 与 `[workspace.build]`(#527 Bug 2 / RFC 3)。** workspace 根
  的 `[build]` 此前完全没有传给成员;现在标量按「成员**声明过**就成员优先」继承,
  向量按 workspace 在前追加。

  「声明过」是**解析时记录的事实**,不是与默认值比较得出的推断 —— 成员在
  `standard = 26` 的 workspace 下刻意写 `standard = "c++23"` 必须保住,而那与默认值
  同为一串字节。这正是 cpp20 设计文档 §9-Q3 记下的前置条件。

  `allow_host_libs` 明确不可继承:它关掉的是某个具体产物的检查,workspace 根设一次
  就等于替所有后来加入的成员也关掉了。`[workspace.package]` / `[workspace.build]` 里
  不认识的键会被**拒绝**而不是忽略。

  没有 `[workspace.target.<triple>]`:根里普通的 `[target.<triple>]` 本来就按 triple
  被成员继承,为同一能力再加一种拼法只增加接口面。

  **继承作用到每一个成员,包括「作为兄弟成员的 `path` 依赖被编译」的那个**
  —— 也就是成员互相依赖这种最普通的形态。而 `path` 依赖里**不是成员**的那些
  (vendored 副本、example)不会获得这些标志:成员资格问的是 workspace 自己的
  `members` 列表,不是「这个路径在不在 workspace 目录下」。

  `[workspace.build] include_dirs` 里的相对路径按 **workspace 根**锚定(#224):
  它是在根 manifest 里写的,按各成员自己的目录解析会指向不存在的地方。

- **依赖声明了高于当前图的标准时会说出来。** C++ 模块图只有一个标准,依赖自己的
  `standard` 不生效 —— 这是对的;缺的是它一直不说。degraded 级别(`--strict` 提升),
  且**只对工程作者自己拥有的 manifest 生效**:索引里带 mcpp 段的描述符 782 个全都声明了
  `language`,其中 756/774 是 `import_std = false` 的 C 库带的样板值,信任「声明过」会
  让 c++20 的根工程对着整个索引报警。

- **方言标志没进 `import std` 预编译时,在编译前拒绝。** `[build] cxxflags` 里的
  `-fno-exceptions` / `-fno-rtti` 会到达每个 TU 却到不了 std BMI 预编译,于是每个
  importer 都在 mcpp 生成的文件里失败,而报错只讲机制不讲那个键。现在提前拒绝并指出
  `dialect_cxxflags`。读的是**生效后**的标志集合(`[build]` / `[profile.*]` /
  `[target.…]` 都算),并且在图中没有 `import std` 时不触发。

  这两个标志仍然**不自动提升**:依赖可以合法地不同意,消费者无权替它决定。

## [2026.8.29.1] — 2026-08-29

构建规则以普通包分发的机制自 2026.8.5.1 就能用,而**规范**一直没有:一个规则包
可以叫什么、可以依赖什么、它的依赖会流到哪里,三个问题都没有答案。索引里 133 个
描述符中只有 1 个规则包,所以这套抽象的每一条性质都只有一个样本撑着。

完整设计见
[`.agents/docs/2026-08-29-build-rule-package-spec.md`](.agents/docs/2026-08-29-build-rule-package-spec.md)。

> **身份由引擎执行,形状写进文档。** 分档的判据是「给不给得出判据」——
> 上一版规范里唯一一条纯约定(`mcpp.rules.*` 前缀),是唯一一条被无声推翻的。

### 新增

- **`[build-dependencies]` 现在真的有作用。** 这个段一直能被解析、能跨 workspace
  成员合并、能按 target 谓词条件化,而**没有任何做决定的代码读它** ——
  `types.cppm` 里那个字段自己标着 `// host-side tools (M5+ behavior)`。写下它
  得到的是一份能加载的清单、零诊断、零效果。

  段与边上的请求回答两个正交的问题:**段**回答「这个包本身进不进目标」,
  **边上的请求**(`tools` / `host-module`)回答「要它的哪一种构建期产物」。
  于是 protobuf 只写一次 —— 工程链 `libprotobuf`、构建期要 `protoc`:

  ```toml
  [dependencies]
  protobuf = { version = "35.1", tools = ["protoc"] }
  ```

- **规则可以依赖另一个规则。** 在自己的 `[build-dependencies]` 里声明,
  用 `host-module = true` 请求。内层规则先编译,同一条命令、同一套 flag,
  所以 BMI 的一致性仍是结构性事实。消费者**不能** import 它,除非那条边写了
  `reexport = true` —— 这条由 mcpp 执行而不是交给编译器,因为 GCC 会放行然后
  在别人的机器上失败。

  规则包此前是叶子,而那不是设计选择:两个既有的构建期通道(`tools` /
  `host-module`)都由**消费者**写在边上,规则没有替自己说话的地方。

- **`modules/`。** mcpp 自己的源码树按**子系统**分出九个独立包,各带 mcpp.toml、
  由 path 引用、依赖显式声明:`libs`(json+toml)、`log`、`versioning`、
  `source-kind`、`dyndep`、`platform`、`manifest`、`toolchain-model`、
  **`buildmcpp`**(build.mcpp 契约:协议、指令表、provision 模型、tool store)。

  单位是**子系统**不是文件——一文件一包只会把目录列表写成九份清单。
  `src/` 留构建工具的骨架:prepare / plan / execute、工具链族与探测、pm、pack、
  cli、xlings、runtime。

  按目录分组算强连通分量,21 个组里 17 个缠在一起,而每个组级环都由**可数的
  几条反向边**造成。切了三条,每一条都是「模块按位置命名而不是按职责命名」的同一
  个错误:

  * `src/platform/xlings/` 根本不是 platform,它是 xlings 集成 → `src/xlings/`;
  * `runtime_binding.cppm` 为读**一个**路径而 import 了整个 `mcpp.config`,
    把 OS 层压到了配置、xlings 与包管理器之上 → 改成由调用方传路径,文件移到
    `src/runtime/`;
  * `toolchain.fingerprint` import 的是 `toolchain.detect`,而它要的
    `Toolchain` 定义在 `toolchain.model` —— **那条 import 指向的是类型的消费者
    而不是提供者**,顺带把工具链探测拖了进来。这条是承重的:build.mcpp 侧每个
    模块都要 `fingerprint` 的 `hash_file`,只要它指着 `detect`,整个契约就传递地
    坐在包管理器之上,一行 import 就是「能不能成为独立模块」的全部距离。

  `build_program` / `hostprogram`(编译并运行构建程序的那一半)留在 `src/`:
  它们需要 `toolchain.registry` 与 `toolchain.stdmod`,而**编译并运行一个程序的
  东西按构造就是工具链消费者**,搬走只会把依赖挪个地方。

  **跨包边界的构建延迟:实测是免费的。** mcpp 的构建是关键路径受限的,加核无效,
  任何新的串行化都按 100% 墙钟付账。同机、空 `target/` 的冷构建:

  | | 墙钟 |
  |---|---|
  | 拆分前(单包 158 个 TU) | **51.07s** |
  | 拆分后(根 + 九个 `modules/` 包) | **49.52s** |

  两者在噪声范围内,不是「根的编译要等每个依赖的归档」那种边界会带来的串行化。

- **分层单元测试。** 每个子系统带自己的测试(`mcpp test -p <member>`,CI 逐个跑),
  根目录保留跨层的那套。两者的红有不同含义:子系统红=契约变了,根目录红=契约没变
  而消费者漂了。子系统测试还跑在根构建从不产生的配置里——**只有它自己和它声明的
  依赖**,所以一个悄悄依赖了未声明之物的子系统在根构建里能编过、在这里编不过。

  `mcpp test -p <member>` 对没有测试的成员**退 0**,于是「没有测试」与
  「测试通过」在 CI 输出里完全一样。`check_modules_wiring.sh` 因此把没有测试的成员
  逐个打印出来(不判失败——一个 vendored 解析器包确实没有自己的东西要陈述)。

- **`role = "check"` 的 stamp 由 mcpp 写。** 检查的判定是**退出码**,stamp 是构建图
  需要的记账——而此前要求**命令自己**创建它。分析器不这么工作:clang-tidy 成功时
  什么都不写。于是每个 check 都需要一个包装脚本,而 action 的 command 是 argv、
  不假设有 shell(这对 Windows 是对的),那个包装器**根本没法可移植地写出来**。
  ⇒ 生态里零消费者的那个 role,也没有获得消费者的途径,这不是巧合。

  引擎自己就是可移植的包装器(`mcpp __action-stamp <stamp>… -- <argv>…`,内部命令、
  不进用法):它在 mcpp 能跑的每个平台上都已经在磁盘上。已经自己写 stamp 的命令
  逐字节不受影响——已存在的文件不会被动。

  **显而易见的判据不区分**:实测 ninja **不会**因为声明的输出没生成而失败,
  它只是留着文件不存在、之后**每次构建都重跑**那条边。构建保持绿色,唯一的症状是
  活被反复重做。`tests/e2e/312` 因此断言 stamp 存在 + 无变更时不重跑,两条都先看它红。

### 修复

- **构建规则自己的 `[dependencies]` 会被链进消费者的二进制。** 排除谓词是按边的
  (「每条入边都是 host-module 边」),它对规则本身是对的、对规则**背后**的一切
  是错的。改成从目标的依赖根**正向可达**:两种情形一条规则,不需要特例,而且
  「同一个包既被工程直接依赖、又被某个规则的构建期依赖到达」这种情形自动正确 ——
  构建期路径不从工程要链接的东西里减去任何东西。

- **规则的模块名不再取自包名。** 取自规则源码声明的那个。此前 host 模块这条路径
  注册的是裸 `package.name`,而 `build_host_module` 按编译器族绑定这个名字的方式
  并不一致:MSVC 走 `/reference <name>=<ifc>`、Clang 走 `-fmodule-file=<name>=<pcm>`,
  GCC 则什么都不命名(BMI 隐式落在 `gcm.cache`,按**声明名**索引)。于是声明名与
  包名分叉的规则包在 GCC 上能构建、在另外两者上失败。包名因此不再承担任何 C++
  命名约束。

- **两个规则声明同一个模块名不再走到链接器那里。** BMI 与对象文件名都取自注册名,
  后者覆盖前者,存活的那个对象被送进链接两次,报出来的是
  `multiple definition of 'initializer for module X'`,一个文件名说两遍、
  一个包名说两遍,从不提有两个包参与。现在拒绝,并点名两个包与各自的 interface 路径。

- **`mcpp.` 模块名前缀**保留给由 mcpp 项目维护的规则,违反给警告(不是硬错误 ——
  引擎判定不了谁是官方,`path` 依赖与私有镜像都合法)。

## [2026.8.28.2] — 2026-08-28

依赖是静态并进来还是作为共享库放在旁边,以前由**包作者**定死,消费者没有任何
发言权;而两个包同时提供同一个库时,没有任何机制说这是错的。完整分析见
[`.agents/docs/2026-08-28-issue519-dependency-linkage-form.md`](.agents/docs/2026-08-28-issue519-dependency-linkage-form.md)。

> **一个库,一个提供者,一种形态。** 这条不变量在两个高度上执行:
> plan 期对 mcpp **决定**的东西,链接后对链接器**产出**的东西 ——
> 后者是唯一能看见 mcpp 从不知道其存在的那个库的高度。

### 新增

- **`[build] dependency_linkage`,以及依赖边上的 `linkage`。**(#519)

  ```toml
  [build]
  dependency_linkage = "shared"        # 全图默认;缺省即 "static"
  [dependencies]
  "compat.zlib" = { version = "1.3.2", linkage = "shared" }
  ```

  `static`(默认)与 mcpp 一直以来的行为**逐字节相同**,不写这个键的工程
  构建结果不变。也可按 `[profile.*]` 覆盖。

  形态是**每个链接映像解析一次**,不是每条依赖边一次 —— 同一个库在一个映像里
  出现两种形态,正是本条要抓的缺陷。边上的 `linkage` 只在**根工程**生效:
  依赖图深处的包无权决定最终程序的布局。

  **这不是 `[target.<triple>].linkage`**(那根是 C 库轴),而且两者**不独立**:
  整链静态的映像没有解释器,装不下任何共享对象。C 库静态链接的目标 ——
  **musl 的默认** —— 会拒绝 `shared` 并说明原因。

- **符号提供者检查。** 链接后核验映像里每个符号恰好有一个提供者。

  ELF 上可执行文件排在最前,被静态并进程序的库会在共享副本之上获胜:
  共享的那份永远不会被调用,那个库里的代码跑在一份它并非针对其链接的构建上。
  链接器与加载器都不报任何一句话。实测 `/usr/bin/git`(自己的 `error` 遮蔽
  glibc 的 `error(3)`)与 `/usr/bin/ls`(gnulib obstack 遮蔽 glibc 的)都是
  这个形状的野生实例。

  判据是**测量**不是声明,因此对 vendor 包里随附的库、`[system_deps]`
  引入的宿主库同样有效 —— 引擎不需要认识任何具体的库。

  **两段式,而第二段不可省。** mcpp 自己的 `kind = "shared"` 机制会
  **结构性地**产出「exe 导出、`.so` 绑过来」这个形状,而那是单份定义、
  完全良性的。只看第一段会在正确的构建上刷警告,而用户对此无事可做。
  真正的判据是「导出的东西**还有第二个提供者**」。

  默认警告,`--strict` 下升级为错误。判定写进
  `resolution.json` 的 `runtime.symbol_provision`,带计数与分母。

### 修复

- **依赖包的 `[targets.*] required_features` 从来没有生效过。**

  目标门控只有一处,判据是**根**的活跃 feature 集,依赖包的 `targets`
  一个都不过滤。一个描述符写下 `required_features`,得到的是它要求的**反面**:
  该目标对每一个消费者都构建,不管 feature 开没开。

  对 `kind = "shared"` 的目标这不是外观问题:包里只要存在任何一个 shared
  目标,它的**全部**对象就会从每个消费者的链接里被拿走。一个「可选」的目标
  因此悄悄改变了整个包对所有人的链接方式。

- **`-fPIC` 不在缓存键里。**

  它是全图的(图里任何一个 shared 链接单元存在,所有对象都带 PIC),而键取的是
  包**声明**的 flags,不是 flag 构造器算出来的。在形态由作者定死时可以幸存;
  一旦消费者能请求 shared,同一条目就会把非 PIC 对象喂给共享链接,而报错指向
  一个没人改过的文件。现在由 `make_plan` **决定一次**,编译标志与缓存键读同一位。

  `dependency_linkage` 同样进了工程指纹 —— 否则切换开关会复用上一次配置的
  构建目录(实测:两次构建落在同一个 `target/x86_64-linux-gnu/<fp>/`)。

- **`mcpp pack` 不收合成的共享库,包解开就起不来。**

  ```console
  $ ./app
  error while loading shared libraries: libcore.so
  ```

  闭包来自**运行产物**,而运行的是**暂存目录里的副本** —— 副本旁边的 `bin/`
  是空的,`$ORIGIN` 解析不到,库于是从不出现在闭包里,也就从不被打包。
  构建、打包、上传全程无话,失败发生在用户机器上。

  **不是本版引入的**:在 2026.8.26.1 上用作者声明的 `kind = "shared"`
  依赖同样复现。但 `dependency_linkage` 把它从「12 个自称 shared 的包」
  变成「任何一个包」都可达,所以在这里修。

- **在非 shared 目标上写 `soname` 会让整份 manifest 加载失败。**

  `soname` 是一个库被**找到**时用的名字,也是 mcpp 构建的那份与第三方携带的
  同一个库能解析到同一个文件的唯一途径。收窄为「非 **library** 目标才拒绝」,
  可执行文件仍然不允许声明。

  因此把 `soname` 写进索引描述符要等 `latest` 的 mcpp 下限跨过本版本 ——
  旧客户端读到的是加载失败,不是忽略。

### 文档

- `docs/05` §2.2 「共享库目标只支持 Linux/ELF」已过时:PE 与 Mach-O 早已支持
  (`tests/e2e/257`、`259`)。中英双份同步更正。

## [2026.8.27.2] — 2026-08-27

一个文件名把整个 Windows 构建打断了,而报错说的是别的事。完整分析见
[`.agents/docs/2026-08-27-issue516-windows-acp-glob-walk-fix.md`](.agents/docs/2026-08-27-issue516-windows-acp-glob-walk-fix.md)。

**这是 `#230` 的同一处漏网,不是新缺陷。** `#231` 加固了三个窄化站点,
漏掉了同一个 walk 循环里**早一行**执行的第四处。

### 修复

- **一个当前代码页拼不出的目录名,会让 `mcpp` 在 Windows 上以内部错误退出。**(#516)

  `src/modgraph/scanner.cppm` 的 `is_excluded_walk_dir()` 用
  `dir.filename().string()` 取目录名。MSVC 的 `path::string()` 走
  `WideCharToMultiByte(ACP)`,遇到该代码页拼不出的字符就抛 `std::system_error`:

  ```
  error: internal: unhandled exception: No mapping for the Unicode character
  exists in the target multi-byte code page.
  ```

  该函数是 walk 循环体的**第一行**,每个目录条目过一次 —— 所以它比 `#231`
  加固过的 `path_matches_glob` **更早**执行,加固那里对目录名从来无效。

  触发条件比看上去宽:`include_dirs = { "*" }` 这类以 `*` 开头的 glob,
  字面前缀为空,会从解压根**无界递归遍历整棵上游源码树**。
  在 mcpplibs/mcpp-index `891b2f7` 上量:130 个 recipe 里有 **103 个**至少含一条
  这样的 glob(口径:`.lua` 里出现以 `*` 开头的字符串字面量;抽查其分布为
  `*/include` / `*` / `*/src` / `*/mcpp.toml` 等,全部是 glob,无假阳性)。
  这个比例会随索引增长而变,写下的是当天那个 commit 的数。
  cpp-httplib 带了 `test/www/日本語Dir/`,于是 `httplib` / `httplib-tls` /
  `httplib-zstd` 三个测试在 Windows 上一起挂 —— 而 Linux/macOS 全绿,因为那两个
  平台上 `path::string()` 不做任何编码转换。

  **报错指向的方向是错的**:它看起来像下载器的解压/编码缺陷。实际上解压是**对的**
  —— `ERROR_NO_UNICODE_TRANSLATION` 的前提正是宽名里有 ACP 拼不出的字符;
  若真落成了 mojibake,反而不会抛。

- **窄化收敛成一条规则,而不是第四个 try/catch。**(#516)

  `mcpp::modgraph::try_narrow()` 是走查路径变成窄串的唯一入口。按用途分三档:
  与 ASCII 字面量比较 → **按 `path` 比,不窄化**;需要稳定身份(hash/digest)→
  `u8string()`;需要交给编译器/ninja/CDB → `try_narrow()` 并处理 `nullopt`。
  `.github/tools/check_narrow_conversions.sh` 是硬门(作用域被刻意收窄到
  `src/modgraph`、`src/scaffold` 两处 —— 第一版覆盖四个目录、22 个命中里 20 个是
  假阳性,那样的门一个月内就会被绕过)。

- **跳过的文件不再是静默的。** 一个无法命名的条目会按目录报告一次,走
  `mcpp.diag` 的 `degraded` 通道(它的批次不变式本就要求"因前提不满足而少做事
  必须给出 `impact`"):

  ```
  warning: '<dir>' contains names this system's active code page cannot represent
    impact: those files take no part in the build
  ```

- **`interface_set_digest` 不再依赖宿主代码页。**

  它用 `.string()` 折入文件名,而输入是对已发布包 interface 目录的**未经过滤**的
  `recursive_directory_iterator` 走查。除了会抛,它还让**在 Linux 上打包、在
  Windows 上校验**的同一棵树对非 ASCII 名字给出不同摘要 —— 表现为
  "does not match what was packaged",本文件能产生的最吓人的诊断。
  改用 `u8string()`(各平台同一串字节);纯 ASCII 名字字节不变,已发布包的摘要不变。

### 其他

- 内部依赖的 xlings pin 升至 `2026.8.27.4`。

## [2026.8.27.1] — 2026-08-27

目标侧被解析出来了,只发给了一个编译单元。完整分析见
[`.agents/docs/2026-08-27-openkal-native-path-three-issues.md`](.agents/docs/2026-08-27-openkal-native-path-three-issues.md)。

**与 `2026.8.25.x`/`2026.8.26.1` 是同一族的下一层。** 那两批修的是「谓词问错了」
与「答案没接到决定上」;这一批里,答案**接上了一个消费者,而它有五个**。

### 修复

- **编译侧的谓词,是 `2026.8.26.1` 在链接侧修掉的那条的孪生兄弟。**

  `hostflags.cppm` 问的是 `!crossTargetFlag.empty()` ——「命令行上有没有
  `--target=`」——而它的注释写的是「目标侧来自图」。同一台机器、同一个编译器、
  同一个目标,只差写不写 `--target`,编译线少了**六个 token**:

  ```
  --no-default-config  -nostdinc++
  -isystem <payload>/include/c++/v1
  -isystem <payload>/include/<triple>/c++/v1
  -isystem <glibc>/include
  -isystem <linux-headers>/include
  ```

  ⇒ 头文件来自一个库,目标文件链自另一个库。两侧现在读同一个
  `plan.targetSide.cAbi.prebuilt()`。`--no-default-config` 从这个条件里
  **拆了出来无条件发** —— 它不是载荷头文件集合的一部分,而 cfg 文件按
  `post_install.cppm` 自己的说法是「per-machine, per-install-path artifact」。

  `e2e 295` 写的就是这条恒等式,而它只比对 `^ldflags`,所以恒等式在**下一行**
  不成立而测试看不见。现在两条都比。

- **载荷目录名是 LLVM 词汇,而查找用的是 mcpp 词汇 —— 而且失配是静默的。**

  `include/<triple>/c++/v1` 与 `lib/<triple>` 由 LLVM 的构建写下,带的是
  `x86_64-unknown-linux-gnu`;`tc.targetTriple` 是 mcpp 的
  `x86_64-linux-gnu`。两者只在三元组是**探测来的**时候恰好相同。查找是
  `if (exists) push_back`,所以找不到就什么也不发生 —— 而那个目录里只有一个文件,
  `__config_site`,它的缺席产生的报错读起来像载荷坏了。两种拼法现在都试。

- **由图供给的目标侧,只到达了一个编译单元(mcpp#514 §A)。**

  提供 `mcpp:` 层的包发布的是**整个目标**编译时所依据的头文件集合,而它今天以
  `publicUsage` 的形态**沿依赖边**传播。于是根与 provider 自己的单元拿得到,而
  **兄弟依赖包**拿不到 —— `nlohmann.json` 不在 `openkal-llvm-runtime` 的下游,
  它在它旁边。结果是一次构建里两种口味的 BMI,任何同时导入两者的 TU 在第一个
  模板实例化处炸掉(`reference to 'space' is ambiguous`)。

  目标侧解析之后,`fromGraph()` 的层的 `publicUsage` 并入**每一个**包的
  `privateBuild`;`std` 模块的命令行也改读同一个集合,不再自己推一遍。

- **缓存键描述了编译器,没有描述它被指向的头文件集合(mcpp#514 §B)。**

  A 轴上的每一项都在描述**编译器**,没有一项描述它编译时所依据的**库** ——
  而两者是分开安装的。`driverIdentity` 按设计也覆盖不了它:
  `normalize_driver_output` **故意**抹掉路径,好让一个条目能被两个 home 共享。
  新增 `targetHeaderSet` 轴,取自已经解析好的 `linkmodel`,并**分两档相对化**:
  `<store>` 与 `<home>`。只做 `<store>` 一档不够 —— 最常见的那台机器走
  `CLibMode::Sysroot`,它唯一的编译 token 是 `--sysroot=<home>/registry/subos/default`,
  在 HOME 底下而不在 store 底下,于是每个条目都会带上这台机器的 home。分得开什么:
  两个载荷(路径里带版本号)⇒ 两个键;一个 home 下的两个 subos ⇒ 两个键;
  两个 home 下同名的 subos ⇒ 仍是一个键(由整工程指纹的第 11 项区分)。
  不 bump `kCacheEpoch` —— 旧条目是 miss 而不是不可用。

- **请求的版本和载荷目录的版本是两套词汇,而每个查找都按请求那套拼。**

  RuntimeBinding 带的是**声明的**版本(`glibc@2.44`),而 xlings 把载荷目录按这个
  请求**解析成**的版本命名(`2.44.2`)。索引在同一序列内挪动一次包,所有按声明版本
  拼目录名的查找就同时失效 —— 在每一台**新**机器上,在任何已存在的机器上都不出现。

  两个查找点各自拼过一遍,所以修好一个还剩另一个,而第二处的失败**根本不提版本**:
  glibc 的 include 目录只是没被加上,用户读到的是 libstdc++ 头文件里的
  `features.h: No such file`。⇒ 收敛到一个 `payload_dir_for_version`。

  **判据是「精化」,不是「按目录序挑一个」**:`2.44.2` 的版本**分量**以请求的分量
  开头。`2.4` 回答不了 `2.44`(逐分量比,不是逐字符)。两个载荷都精化同一个请求时
  返回**空** —— 「这个请求的解析结果」得是唯一一个才配叫答案,而按目录序挑正是这里
  每个调用者都拒绝做的猜测。反方向(拿更旧的载荷回答更新的请求)不接受。

- **home 发现有第四份拷贝,而且会伸到别的 home 里去。**

  `active_home_xpkgs()` 自己重推了一遍 home(漏掉自包含安装那一档);
  `find_sibling_package` 找不到时**无条件回落** `~/.xlings/data/xpkgs`。
  后者意味着一次密闭构建可以从**另一棵树**取载荷,而结果直接进每条编译命令的
  `-isystem`。前者改为 `mcpp::home::root()`,后者删除 —— 找不到会说话,找错了不会。

### 新增

- **`[build] private_include_dirs`** —— 指出 `include_dirs` 中在本包边界处停住的
  条目。`publicUsage` 此前整份接过 `privateBuild` 的目录,于是一个内嵌了带内部头
  覆盖层的库(musl 的 `src/include` 定义 `hidden`/`weak`/`weak_alias`)会把那些宏
  发给每一个消费者。它是 `include_dirs` 的**子集**而不是第二个列表:两类目录的
  相对顺序是承重的,而两个 TOML 数组表达不了一个顺序。

## [2026.8.26.2] — 2026-08-26

已经解析出的答案,没有被用来做决定。完整分析见
[`.agents/docs/2026-08-26-resolved-but-not-consulted.md`](.agents/docs/2026-08-26-resolved-but-not-consulted.md)。

**这不是 2026.8.25.x 那个「谓词回答了比自己更窄的问题」的家族。** 那一族是判据
问错了;这一族里谓词问对了、答案也算对了,只是那个答案**没有接到决定上**。两条都
是「多存了一个字段而没有多接一根线」,因此读判据时看不出来 —— 只在用户问「你既然
已经知道了,为什么还要我说一遍」时暴露。

### 修复

- **依赖声明的编译器被检查,但从未被采纳。**

  ```
  $ cat mcpp.toml
    [dependencies]
    openkal-llvm-runtime = "0.1.3"      # requires = ["mcpp:compiler=llvm"]

  $ mcpp build                          # 全局默认 gcc@16.1.0,而 llvm@22.1.8 已装
    error: `openkal-llvm-runtime@0.1.3` requires the compiler to be `llvm`.
           Select that compiler …  mcpp toolchain default llvm
  ```

  这次拒绝没有换来任何信息:它要求的东西已经在本机,版本也已确定
  (`MCPP_TOOLCHAIN=llvm@22.1.8 mcpp build` 用时 1.02s)。付出的代价是让用户改一
  处**全局**状态去满足**一个**工程的一条依赖。

  真因是位置:`prepare.cppm` 有一个标题写着「the toolchain, resolved now that
  the graph exists」的接缝,它扫 `pkg.manifest.provides` 来决定编译器,**却不扫
  `requires_`** —— 后者在一千行之后才被收集,只用来否决这个决定。

  **修好之后不写任何东西,而这是位置带来的,不是额外加的开关。**
  `resolve_target_toolchain` 只有两个调用点,整个函数体(含首次运行的
  安装并持久化分支与全部三处 `write_default_toolchain`)都在图之后。把图的要求
  写进 `tcSpec` 的时机早于首次运行分支被求值,于是:

  | | 之前 | 现在 |
  |---|---|---|
  | 已有 gcc 默认的机器 | 拒绝,要求改全局默认 | 装/用 llvm,`config.toml` 不动 |
  | 什么都没装的机器 | 装 gcc → 持久化 gcc → 再拒绝 | 首次运行分支根本不进,直接装 llvm |

  状态行点名是哪个包要求的、顶掉了什么;`why toolchain --format json` 新增
  `compiler.chosenBy = {origin, requiredBy, replaced}`,让「为什么是 llvm」不必去
  解析那行提示 —— 那正是机器接口存在的理由所要消除的字符串匹配。

  拒绝只剩一种局面:工程自己在 `[toolchain]` 或 `[target.X]` 写下了相反的编译器。
  那种局面里全局默认与本次构建无关,因此原来那条 `mcpp toolchain default llvm`
  的建议**连问题都解决不了**,已改为指向那条陈述本身。两个包要求不同的族则是错误
  而不是一次挑选,并同时点名两个包。

- **tier 闸问的是补全后的身份,而不是请求。**

  ```
  $ mcpp build --target aarch64-linux
    error: target 'aarch64-linux-gnu' is registered but not yet supported (planned)
  $ mcpp build --target aarch64-linux-musl
    Finished dev [unoptimized + debuginfo] in 0.99s
  ```

  `parse` 把缺失的 env 段按词法填成 `gnu`,那是为了让**身份**完整(输出目录、缓存
  键),`envExplicit` 就是为记住这个区别而存在的 —— 而 tier 闸不看它。被问的是
  「aarch64 的 Linux」,被回答的是「aarch64-linux-**gnu**」,报错还引用了一个用户
  从没打过的字符串。

  省略了 env 段的请求现在对着词表补全,规则 1(词法默认受支持就用它)排在最前,
  因此 `x86_64-linux` 一动不动,而这件事能自己退休。**`parse()` 未改**:身份
  必须保持词法、全量、与宿主无关。

- **`unknown target 'riscv64-linux'` 说的是假话。**

  `riscv64-linux-musl` 就在词表里(`planned`)。词法填充产生了一个**完全不存在**
  的行,于是一个已登记的目标族被报成未知。而且这条路径没有 `refusal::record`,
  `--format json` 把它报成 `reason: "other"`。现在它给出 planned 的诊断并点名
  `riscv64-linux-musl`;真正的拼写错误仍报 unknown,但带上了新的
  `unknown-target` 记号。

- **`why toolchain --format json` 的两个字段互相矛盾。**

  `cLibrary` 说 glibc/payload,`layers[].c-abi` 说 musl/graph。产物给出裁决 ——
  静态、无解释器、无 `DT_NEEDED`、11 个 openkal 符号 —— glibc 不在里面。两者各自
  准确,回答的却是不同的问题,而消费方无从判断该信哪个。新增
  `cLibrary.suppliesTarget`;是**增字段**而非改名或给 `mode` 加取值,因为
  docs/11 §6 承诺字段只增不删、含义永不改变。

- **而「不写任何东西」需要一个有名字的规则,不只是一个位置。**

  `write_default_toolchain` 有三个调用点。首次运行那个的条件是
  `!tcSpec.has_value()`,方案确实让它进不去;另外两个 —— Windows 首次运行改道、
  MSVC 不可用时的修复 —— 条件不是它,**都可达**。一台没装工具链的 Windows 机器
  构建一个要求 llvm 的工程,会把 llvm 写成这台机器的默认值。

  修法是给规则一个名字:`tc_origin_may_persist(TcOrigin)`,两处都调用,一条单
  测陈述它。这条缺陷是**读出来的**:它需要一台没有工具链的 Windows 机器,而
  `config.toml` 的 sha256 判据跑在已配好的环境里,两条分支一条都到不了。

### 示例

- **`examples/06-openkal-cross` 现在是四个目标,而且不再写 `[toolchain]`。**

  第四行 `--target aarch64-linux` 正是这次修好的那一条 —— 在此之前它补全成
  `aarch64-linux-gnu`(registered but not supported)并拒绝。同时删掉了那个
  `[toolchain] default = "llvm@22.1.8"` 段:`openkal-llvm-runtime` 自己声明
  `requires = ["mcpp:compiler=llvm"]`,mcpp 现在读它。实测在一台全局默认为 gcc 的
  机器上,四个目标全部解析出 `llvm@22.1.8`,而 `~/.mcpp/config.toml` 一字未改。

  顺带修掉一处失效的钉:该示例的依赖下界还写着 `0.1.1`,而那个版本的
  compiler-rt builtins 在 aarch64 上编不过。这个示例**不被任何 CI 构建**,所以它
  钉住的版本过期了也没有任何东西会说话。

### CI

- **目标矩阵的编译器轴跟着「装了什么」走,于是缓存能决定判据。**

  实测:同一个提交,PR 的 `scan (windows-x86_64)` 绿,合入 main 后同一个 job 红 ——
  那次 runner 恢复出来的缓存里多了一个 `gcc@16.1.0`,扫描产出 24 格而期望表为这台
  宿主声明的是 16 格,八格全部报成「表里没有这一格」。

  **期望表是一份声明**,编译器轴现在跟着它走(`MATRIX_COMPILERS`,由 workflow
  从 expected.tsv 的同一列算出,与「装哪些」那一步同源,所以两者不可能各说各话)。
  装着却不在声明里的版本写到 stderr —— 一次没跑的测量和一次通过的测量,在退出码上
  没有区别。

### 兼容性

**没有任何一次原本成功的构建换了行为。** 图声明编译器的情形里,原来的结局是
`check_requirements` 拒绝 —— 也就是说那些构建本来就不成功;`--target aarch64-linux`
与 `riscv64-linux` 原来是拒绝;`x86_64-linux` / `x86_64-windows` / `riscv64-none` /
`aarch64-macos` 的补全结果一字未变(单测逐行遍历整张词表守住这一条)。机器接口只
增字段。`[toolchain] default = "system"`(PATH 编译器这条逃生口)不被替换。

### 判据

- e2e `299`–`303`,全部走 `--format json` 分类而非字符串搜索,并接入
  `target matrix` 的第一层 —— **四台构建机各跑一遍**。
- `301` 的判据是 `~/.mcpp/config.toml` 的 **sha256**,不是「构建成功」:构建成功
  与配置被改写可以同时为真,而那正是这次要消除的行为。
- `299` 的第二半是对照 —— `x86_64-linux` 必须仍是 gnu。只测 aarch64 会让「把
  linux 的默认整个换成 musl」这种过头实现看起来是对的。
- 单测 `TripleRequest.*` 七条,含一条遍历整张词表的「每个受支持的行都能从它自己的
  拼写到达」。

## [2026.8.26.1] — 2026-08-26

写出 `--target` 这个动作,曾被当成「这个构建的系统来自依赖图」。完整分析见
[`.agents/docs/2026-08-26-cross-target-implies-graph.md`](.agents/docs/2026-08-26-cross-target-implies-graph.md)
与[六张矩阵表](.agents/docs/2026-08-26-target-matrix-six-tables.md)。

### 修复

- **命名宿主自己的目标,曾让构建失败。**

  同一台机器、同一个编译器、**同一个目标**,只差写不写 `--target`:

  ```
  $ mcpp build                            → ELF 64-bit LSB pie executable
  $ mcpp build --target x86_64-linux-gnu  → hermetic link check failed
  ```

  不带 `--target` 时宿主目标**就是** `x86_64-linux-gnu`。显式那条丢掉了
  `-stdlib=libc++`、`--rtlib=compiler-rt`、`--unwindlib=libunwind`,以及指向已装
  `xim:glibc` 的 `-B`/`-L`/`--dynamic-linker`,于是 clang 回退到默认,启动对象落到
  载荷之外。

  根因是 `crossTarget` 非空被当成「系统来自图」。那处代码**自己的注释**写的正是
  后者;而 `crossTarget` 只是 `--target=<三元组>` 这个字符串,任何命名目标都非空
  ——包括命名宿主目标、且完全不依赖任何包的工程。

  **同一个错误的问题被问了三遍**,分散在三处:`link_toolchain_flags`、
  `payload_ld`、`atomic_ld`。而其中一处的注释只预告了**两**条通道:

  > the C-runtime group reaches the link line through TWO channels, and a reader
  > who fixed one saw the identical error and could reasonably conclude the fix
  > had not worked.

  三条全部改问 `targetSide.cAbi.prebuilt()` —— 与 `2026.8.25.1`
  把另外三处决定迁过去的**同一个谓词**。这是该族的第六至第八条。

- **目标行声明的 sysroot 从不被安装(#510)。**

  一行目标表声明两样东西,只有一样被兑现:`pin` 走
  `resolve_xpkg_path(…, autoInstall=true, …)`,`sysroot` 是纯查询,查不到就静默
  跳过整块。干净环境实测:

  ```
  Target riscv64-none-elf
         c-abi  picolibc-riscv (…, prebuilt)
  error: 'stdio.h' file not found
  ```

  报告点名了这个目标的 C 库,而构建找不到它的头。mcpp 自己的裸机 CI **手工装
  它**并在注释里说明了原因,于是每一条裸机 e2e 都跑在缺陷已被抹平的机器上。

  改为走同一个 `autoInstall` 通道;离线与 `MCPP_NO_AUTO_INSTALL` 由 `Fetcher`
  判定,不在此处再问一遍。

- **裸机行的 pin 是能力陈述,不是偏好。**

  ```
  [toolchain] default = "gcc@16.1.0"
  $ mcpp build --target riscv64-none-elf
    g++: error: unrecognized argument in option '-mabi=lp64d'
  ```

  一条关于选项的消息,而决定在一百行之前。宿主行的 pin 说的是「哪个载荷供给这个
  目标的 C 库」,作者自带编译器时理应让位;裸机行说的是「哪个编译器能发出这个
  目标」——宿主 g++ 发不出 riscv64,谁声明都不行。现在在决定处拒绝,并指出出路。

  **约定仍然可以被推翻**:hosted 目标上显式声明 gcc 照常生效。

### 目标矩阵在四台构建机上找到的

**116 格,0 个 `mismatch`。** 四台各自的实测写在
[`tests/matrix/expected.tsv`](tests/matrix/expected.tsv),每一行都来自它自己那台
机器 —— 从别的宿主推断出来的一行,断言的是推断而不是那台机器。

| 宿主 | 格数 | ok |
|---|---|---|
| `linux-x86_64` | 40 | 14 |
| `linux-aarch64` | 16 | 1 |
| `macos-arm64` | 20 | 10 |
| `windows-x86_64` | 40 | 9 |

| status | reason | 格数 |
|---|---|---|
| ok | none | 34 |
| unsupported | tier-planned | 36 |
| unsupported | capability-pin | 16 |
| unsupported | convention-unreplaced | 12 |
| unsupported | host-cannot-serve | 7 |
| unsupported | layer-requirement | 5 |
| unsupported | host-tool-toolchain | 4 |
| unsupported | lld-required-absent | 1 |
| unsupported | other | 1 |

最后那一格是**诚实的** `other`:`std module precompile failed` 由
`stdmod.cppm` 发出,那里够不到拒绝记号的沉淀点。它是**构建失败经拒绝通道浮出**,
不是一条规则 —— 把它硬塞进邻近的理由才是错的。



**把 `linux-aarch64` 加进构建机轴之后,四台各自交出了一台机器上看不见的缺陷。**
轴取自 `release.yml` 发布的那一组(linux-x86_64 / linux-aarch64 / macos-arm64 /
windows-x86_64),而不是手头有哪几台 runner —— 一台拿到发布二进制却从没被扫过的
宿主,它的目标表是一句没人核过的话。

- **`--rtlib=compiler-rt` 在 aarch64 上是 codegen 事实,而它被声明在只覆盖
  一侧的键上。**

  ```
  error: precompiled file 'std.pcm' was compiled with the target feature
         '+outline-atomics' but the current translation unit is not
  ```

  `openkal-llvm-runtime` 把它写在 `std-module-flags` 里 —— 那个键到达 `std.pcm`
  的命令,不到达任何消费者的 TU。**与 `-fdwarf-exceptions` 是同一个缺陷,换了
  一个 flag**;那次的解法是提升成图级的 `graph_runtime_compile_flags`,这次同样。

  x86_64 上两侧都列空,所以直到第二个架构被构建才可见。

- **PE + musl 在任何宿主上都没有载荷,而 `host_can_serve` 在 Windows 上说有。**

  ```
  c-abi    musl(payload)
  c++-abi  msvc-stl(payload)
  lld-link: error: undefined symbol: __mingw_vfprintf
  ```

  musl 的 C 库、MSVC 的 STL、MinGW 的符号,一格里三个 C 运行时。
  `triple::pin_is_capability()` 与 docs/16 都已写明这一行只能由依赖图供给;
  Linux 上同一格早就答 `host-cannot-serve`。

- **宿主服务不了的目标,仍然去装它的载荷。** 拒绝被决定在早、释放在晚(因为
  图供不供给系统只有解析后才知道),而安装夹在中间,于是先失败且失败得更硬:
  `xlings install of 'xim:x86_64-linux-musl-gcc@16.1.0' failed`。跳过安装让两条
  后续路径都完好;尝试安装帮不了其中任何一条。

- **aarch64 Linux 只支持 `musl-gcc`,其余显式延缓。** 上游 LLVM 从 20.x 起停发
  `linux-aarch64`,索引里也没有,所以 `available_toolchain_indexes()` 在非 x86_64
  Linux 上不再列 `llvm` 与 `mingw-cross-gcc`。这是**政策陈述**不是索引数据的
  抄本,并且 `check_aarch64_llvm_deferral.sh` **在理由不再成立时变红** ——
  没人复查的延缓与缺陷无法区分。计划见
  [`.agents/docs/2026-08-26-aarch64-linux-ecosystem-closure.md`](.agents/docs/2026-08-26-aarch64-linux-ecosystem-closure.md)。

- 交叉 musl 与 mingw 的载荷都按宿主架构发布,`host_can_serve` 对两者也改为按架构
  回答。「自足」讲的是载荷装了什么,不是它为哪些宿主发布 —— 那行注释是对的,
  代码把它读错了一层。

### 机器接口

- **两条命令进入 `--format json`,矩阵与四条 e2e 不再匹配任何一句话。**

  ```
  mcpp toolchain list --format json          → mcpp.toolchain.list
  mcpp why toolchain --target T --toolchain C --format json
                                             → mcpp.why.toolchain
  ```

  后者只解析不构建,给出五层、驱动器、三元组、C 库模型,以及 `status` 与
  `reason`。`reason` 是一个记号——`capability-pin` / `convention-unreplaced` /
  `tier-planned` / `host-cannot-serve` / `os-mismatch` / `layer-requirement` /
  `layer-ordering`,由 `mcpp.build.refusal` 在每一处拒绝的 `return` 之前记下。

  **代价是当场量到的**:本次会话里我把 `cannot emit it` 改成
  `cannot be emitted by`,e2e 297 的断言随即变成空转——它仍然「通过」,只是不再
  匹配任何东西。消息**仍然是承诺**(点名目标、规则与出路,e2e 照旧断言这一点);
  换掉的是**分类**:一个答案集有限的问题,不该用子串搜索来问。

  而**查询不能取代构建**。`llvm × x86_64-windows-gnu` 解析得完全正常,失败
  在链接期的封闭性检查上——只查不建会把它报成绿。矩阵两样都做:分类取自
  `reason`,结论取自构建的退出码。

  `why toolchain` 声明的 effects 故意偏宽(`network` / `write-global-cache` /
  `exec-build-script`):它的答案来自与构建同一次的解析。客户端是在运行**之前**
  读这张表的,漏报一项就是一句不成立的安全承诺。

- **`refused` 曾与 `none` 同读数。** 一处没有记号的拒绝分支让矩阵写下
  `unsupported / none`——「拒绝了」和「没有理由」共用一个词,正是本次发布在修的
  那个形状,重现在为发现它而造的机器里。现在无记号的拒绝报 `other`:一句可见的
  承认,而不是并进邻近的理由。

- **新增 `ci-target-matrix.yml`,三个宿主 × 两层。** 第一层跑上述恒等式,
  不需要期望表;第二层用 `tests/matrix/scan.sh` 全表扫描 × 两种体系,与仓库里的
  `tests/matrix/expected.tsv` 比对。

  **「跳过」必须是期望表说的,不是运行时发现的**:一格因为「今天这台机器没装
  某载荷」而跳过,与「这个组合本就不支持」是两回事,前者会让矩阵在缺件机器上悄悄
  变绿。比对脚本还先断言**扫描真的跑了**——一格没跑与全部通过,在退出码上没有
  区别。


### 测试

- **e2e 295 是一条恒等式,不是一个阈值。** `mcpp build` 与
  `mcpp build --target <宿主自己的目标>` 描述同一次构建,链接线必须逐 flag 相同。
  它不需要期望表、不取决于机器上装了什么,任何宿主都成立。

  **它把「修了一半」直接指出来**:差异 7 项 → 5 项 → 3 项 → 0,每一步指向下一
  条通道。没有它,修完两条会看到「还是红」,而那句注释会让人以为已经找全。

- e2e 296:报告说 `c-abi (payload)` ⇒ 链接线必须含该载荷;说 `(graph)` ⇒ 不得含
  宿主的 C 库。两向。
- e2e 297:能力 pin 不可被推翻,且约定 pin 仍可被推翻——只断言前一半时,一个把
  所有声明都拒掉的守卫同样能通过。

## [2026.8.25.2] — 2026-08-25

一个谓词族的收尾。`2026.8.25.1` 修了其中四条,本次修余下三条,并补上让它们
存活至今的两个 CI 空洞。完整分析见
[`.agents/docs/2026-08-25-the-two-layer-predicate-family.md`](.agents/docs/2026-08-25-the-two-layer-predicate-family.md)。

### 修复

- **一个包声明「我供给哪一层」,让裸机目标丢掉了唯一能产出它的编译器。**

  实测,三行清单就够:

  ```toml
  provides = ["mcpp:kernel-abi=openkal"]
  ```
  ```
  $ mcpp build --target riscv64-none-elf
    Resolved gcc@16.1.0 → riscv64-none-elf → …/bin/g++
    g++: error: unrecognized argument in option '-mabi=lp64d'
    g++: error: unrecognized command-line option '--target=riscv64-none-elf'
  ```

  `graphSuppliesSystem` 是一个跨 kernel-abi ∪ c-abi 的 OR,它取消目标行的编译器
  pin。**对宿主行这是对的**——那一行指的是「哪个载荷供给这个目标的 C 库」,图供给
  了就用不上它。**对裸机行不是**:表里自己写着「pin 是 llvm,因为 clang/lld 按构造
  就是交叉编译器」——宿主 g++ 根本发不出 `riscv64-none-elf`,图里有什么都不改变
  这件事。

  于是 pin 分成两类,而这个区分**在读取那一行的同一处**记下,不在决定点重新推导。

  与 2026.8.25.1 修的四条同型:**一个跨两层的谓词,决定了一件不取决于这两层的事**。
  这是第五条。

  发现方式:2026.8.25.1 发布后重钉七个下游 pin PR,openkal-opensbi 红在
  `g++: unrecognized`。它在 2026.8.24.6 那轮红在**同一条**,所以既非 25.1 引入,
  也非 25.1 修掉——是同一跨度里的遗留。

- **图供给了 C 库,不等于目标平台的 SDK 不再需要。**

  ```
  kernel-abi   openkal   (openkal-macos@0.3.4, graph)
  c-abi        musl      (openkal-musl@0.3.5, graph)
  ld64.lld: error: library not found for -lSystem
  ld64.lld: error: undefined symbol: clock_gettime_nsec_np
  ```

  macOS 分支给链接线加 `-isysroot`,它自己的注释写明了为什么(「否则 ld64.lld
  会死在 library not found for -lSystem」);而 80 行之后的图分支把整条 `f.ld`
  换掉,`-isysroot` 随之消失——**注释预言的那个失败,由它下面的代码造成**。

  **Linux 上二者恰好重合而 Darwin 上不重合**:Linux 的内核接口是一条指令
  (`syscall`),所以自足的 musl 真的替换了一切;Darwin 的内核接口**本身就是一个
  库**(libSystem),所以 Mach-O 链接无论 libc 从哪来都要 SDK。新增
  `platformAnchor`:写一次、读一次,两个分支不可能对「什么该活下来」有分歧。

- **请求的目标与解析出的目标必须是同一个操作系统。**

  ```
  Target x86_64-windows-gnu → x86_64-unknown-linux-gnu
  …
  src/stream.cpp:68:9: error: 'GetFileType' was not declared in this scope
  ```

  一行里两个操作系统,而没有任何提示。交叉载荷缺席时解析回落到宿主编译器,
  Windows 源码被按 Linux 编译,失败在一百行之后——报出的是一个 Win32 函数名,
  不是做出这个决定的那一处。openkal-uefi 撞在链接器上:
  `ld: unrecognized option '--subsystem'`。

  **报告里早就有证据,现在对它下断言**,而不是把问题重新推导一遍。范围刻意
  只取 OS:`x86_64-windows-gnu → x86_64-w64-windows-gnu` 的差异正是这一行要报告
  的归一化,拿整个三元组比会拒掉每一次正确的交叉构建。

- **「首次运行」那条路把 `--target` 丢了。**

  ```
  First run  no toolchain configured — installing gcc@16.1.0 (glibc, native ABI)
   Resolved  gcc@16.1.0 → …/xim-x-gcc/16.1.0/bin/g++          ← 路径里没有目标
  ```

  同一条命令在已有工具链的机器上是
  `Resolved gcc@16.1.0 → x86_64-windows-gnu → …/mingw-cross-gcc/…`。这条分支回答
  的是「这台机器没有工具链,给它一个」,答案是一份**宿主**载荷;
  `overrides.target_triple` 在这条路上**从未被读取**。而载荷解析那条路上
  `autoInstall=true` **本来就在**,只是没被走到。

  修法不是加条件,而是让首次运行**汇入**那条已经会处理目标的路径。上面那条
  「同一个操作系统」的不变量因此有了配套:守卫让错配变成一句拒绝,汇入让本来就能
  服务的目标不再走到那句拒绝。

  **这一处的第一版是无限递归,而我的注释写着「深度为一」。** 闸放在了分支之外
  (必须放外面:它上面那段 Windows 代码自己会设置 target),而标志没有任何人复位。
  本机看不见——这一格只在「首次运行 + 交叉目标」出现,而开发机永远不是首次运行。
  抓到它的是两条 CI,症状还不同:生态仓库上 `Resolved` 打四遍后 **exit 139
  (SIGSEGV,爆栈)**,mcpp 自己的 `bare Windows` 上 `First run` 反复打印后 exit 1。
  现在的闸结构上不可能循环,标志在**调用之前**置位。

- **`toolchain list` 漏掉了本机能构建的目标。**

  它用 `host_can_serve`(问的是「有没有预制载荷」)去回答「能不能构建」。实测
  Linux 上 `x86_64-windows-musl` 不在列表里,而同一台机器能产出真正的 PE32+。

  **而不是每一行缺席都是这样**:`x86_64-windows-msvc` 与 `aarch64-macos` 在
  Linux 上缺席是**对的**,MSVC 与 macOS SDK 是宿主专有的,依赖替代不了。判据不
  需要新字段——**一行若指向本宿主装得上的编译器,那它缺的只是系统,而系统可以
  由图供给**。第三种状态:`via dependency graph`。

- **镜像完整性门:一个没有重试的 GET 判掉整条发布。**

  `2026.8.25.1` 的发布红了两次,两次都报 16 个资产「already mirrored」,然后因
  其中一个的 502 判失败。手工抓下来:5,772,395 字节,sha256 与发布的校验和逐位
  相同。补 `--retry-all-errors`(不是 `--retry`,后者盖不住这条路径也会遇到的
  传输层错误);并修掉 `502ERR` 拼接(`|| echo ERR` 是追加不是替换)。

### 测试

- e2e 292,两向断言:声明一层之后裸机目标仍解析到同一个编译器(先建立基线,
  否则分不清「修好了」和「这台机器没有 llvm」);以及宿主行**不得**顶掉项目自己
  选的工具链——不加区分地永不取消 pin 也能让前一半通过,而那正是这个谓词当初要
  防的替换。

- **e2e 292/293/294**,每条两向断言,且**都在修复前的二进制上验证过会失败**:
  292 声明一层后裸机目标仍解析到同一编译器 + 宿主行不得顶掉项目自己的工具链;
  293 拒绝跨 OS 的解析 + 四个正确交叉目标零误伤;294 列出图供给的目标 + 宿主
  专有的仍然缺席。

- **`285`–`289` 此前一条都没在 CI 跑过。** 它们声明 `# requires: llvm`,而两个
  linux e2e shard 的能力行里没有 `llvm`,`run_all.sh` 在 skip 时退 0。新增
  `openkal-cross.yml` 的 `ecosystem-e2e`:装 gcc + llvm + 两个模拟器,直跑六条,
  **逐条断言 PASS 行**,并对 287/288 **额外断言运行阶段那一行**(实测它们会降级
  成 SKIP 而 OK 行照印)。

- **判据的「否」与「没测成」同读数**:一次会话里我自己新写的六条 e2e 有四条犯了
  它(宿主 objdump 反汇编外架构得零指令零报错、`readelf` 读不了的文件输出零行、
  CI 自己的 PATH 本就以 subos/bin 开头)。判据一律带分母
  (`7 LSE instructions out of 148906`),工具取自产生该产物的工具链。

## [2026.8.25.1] — 2026-08-25

### 修复

- **图供给内核接口时,载荷那份 C 库被一起断开了。**

  ```
  error: hermetic link check failed
           crt1.o (bare name — the linker cannot resolve it)
           crti.o (bare name — the linker cannot resolve it)
           crtn.o (bare name — the linker cannot resolve it)
  ```

  三行清单即可复现:

  ```toml
  [dependencies]
  openkal-linux = "0.5.4"
  ```

  判据是一个**跨两层的 `OR`**,被用来决定只取决于其中一层的事:

  ```cpp
  bool system_from_graph() const {
      return kernelAbi.fromGraph() || cAbi.fromGraph();
  }
  ```

  链接侧在它为真时**整体替换** `f.ld`,丢掉载荷的 binutils 前缀、库目录与
  rpath —— 而这些全是通往**载荷那份 C 库**的路。两层在它被写出来时针对的场景里
  同进同退(openkal 目标的内核接口与 C 库都来自图),在另一个同样普通的场景里
  分开:**一个在平台之上实现 openkal 的后端,而程序仍用载荷的 C 库**。
  驱动照样索取启动文件,链接器却没有了可查的路径。

  **这个形状正是每个 openkal 后端被测试的方式** —— openkal-linux、
  openkal-macos、openkal-windows 三家的一致性套件都对着平台自己的 C 库构建。
  它们的 CI 钉在旧 mcpp 上,所以一直绿;pin 一动就全红,而这是缺陷被发现的
  唯一原因。

  **mcpp 278 条 e2e 里,「kernel-abi 来自图 + C 库来自载荷」这个组合一条
  都没有。** 新增 `285_kernel_abi_from_graph_keeps_the_payload_c_library.sh`,
  断言到**产物能跑**,而不只是链接成功。

  判据两向(2026.8.24.6 与本修复):

  ```
  已发布 24.6   error: hermetic link check failed — crt1.o (bare name)
  本修复        ok  it links against the payload's C library, and runs
  ```

  区间由 CI 侧三分支并行二分给出:`8.21.3 绿 → 8.24.1 红`,唯一实质提交是
  #486。

  **判据是层的来源,不是情形的列举。** `Origin` 有四个值
  (`Payload` / `Xpkg` / `Graph` / `None`),而链接线要问的是「C 库是不是来自
  解析之前就存在的目录」—— 这正是 `Layer::prebuilt()` 的定义,也是本模块开头
  那段注释划分世界的方式(prebuilt 在解析前可知,composed 在解析后才知)。
  因此**没有新增谓词**:两处改用 `cAbi.prebuilt()`,与既有的两处读法(C++ 层
  能否用载荷运行时、`check_layering`)成为同一个事实的第三次读取。

  一版写成 `fromGraph() || absent()` 的中间修法被否掉了:它答对三个来源、
  对 `Xpkg`(来自预构建 sysroot 的 C 库)沉默,而那同样不是载荷的。

- **ninja 后端的测试夹具补上了目标侧。**

  `minimal_plan()` 此前让 `TargetSide` 保持默认构造 —— 四层全 `Origin::None`,
  那不是「本机构建」,是「什么都还没解析」。它能一直蒙混过去,是因为旧判据
  对「全 None」与「载荷构建」给出同一个答案;换成链接线真正要问的问题,两者
  才分开,而夹具描述的于是变成「没有 C 库的目标」——它拿到 `-nostdlib -static`
  且不带任何运行期搜索路径,而这个文件里 44 条断言全是关于「有载荷 C 库」的。

  **没有任何生产路径会带着全 `None` 的 `TargetSide` 走到 flags**:`resolve`
  给普通本机构建的是 `cAbi = { Payload, … }`。夹具现在照实写。

- **缓存键漏掉了新参数,于是跨着一处不兼容命中了。**

  `compile_flags(spec)` 在 #486 长出第二个参数 `targetCxxRuntime`,而缓存键
  仍按一个参数算:

  ```cpp
  b.targetImpliedFlags = mcpp::freestanding::compile_flags(*spec);
  ```

  同一个键因此覆盖两套实际不同的编译 flag。**命中不是「跳过一次重编」,是
  「拿到一份为另一套 flag 建的产物」**——实测 `openkal@0.7.0` 出现 6 个槽位
  对应 5 个尺寸各异的 BMI。

  这类缺陷不会在加参数的那天失败,它在下一次缓存命中时失败,而那时改动
  已经不在视野里了。三条单元测试因此**直接打在 `build_axes()` 上**,而不是手
  搭一个 `BuildAxes`——后者表达不出「推导过程本身错了」这件事。

- **载荷的 C++ 运行时,服务的是载荷的 C 库。**

  ```
  undefined reference to `__cxa_allocate_exception'
  undefined reference to `std::runtime_error::runtime_error(char const*)'
  ```

  契约表用 `system_from_graph()` 决定要不要取载荷的 C++ 归档 —— 又是那个跨两层的
  OR。一个「内核接口来自包、而 C 库与 C++ 运行时都来自载荷」的程序本该由那些归档
  服务,OR 却说不是,`-nostdlib++` 于是砍掉了它要用的那一份。

  **这一处在两个方向上都错过。** 最初是 `targetCxxRuntime`,对 C 程序失败
  (它没有 C++ 运行时,答「否」被读成「载荷的是对的」);#486 换成 OR,又矫枉过正。
  **C 库才是决定它的那一层** —— 理由 `check_layering` 早已反向陈述:载荷的 C++
  运行时是对着载荷的 C 库配置的,所以当且仅当那份 C 库在用时它才可用。

- **第四条同型:`linkage = "dynamic"` 的「无效」诊断在说谎。**

  实测 2026-08-25,在 285 的形状上(kernel-abi 来自图 + C 库来自载荷):

  ```
  warning: `linkage = "dynamic"` has no effect … The artifact is static.
  $ file    → dynamically linked
  $ readelf → NEEDED libm.so.6, libgcc_s.so.1, libc.so.6
  ```

  谓词用的是 `system_from_graph()`(跨 kernel-abi 与 c-abi 两层的 OR),而这条
  警告自己给的理由——「那些包被当作对象编进本次构建,没有共享对象可链接」——
  是**C 库单独一层**的性质。载荷的 libc 有共享对象,`dynamic` 就被兑现了,这里
  本来无话可说。改为 `cAbi.fromGraph()`。

  prepare.cppm 里另外两处 `system_from_graph()` 保留:它们问的是「图有没有供给
  系统的任一部分」,那确实是两层的问题。

- **`build.mcpp` 的 `PATH` 前置项目声明的那个环境。**

  ```
  PATH=<被声明环境的 bin>:<mcpp 启动时的 PATH>
  ```

  构建程序想用某个工具,此前只能像 shell 脚本一样去问 `PATH` —— 而 `command -v`
  回答的是「这台机器有什么」,不是「这次构建用什么」。实测代价:
  `command -v qemu-system-riscv64` 命中一个 shim,执行时答
  `[error] qemu-system-riscv64 is not installed in this subos` —— 找到了、报告
  为存在、却跑不了,而可用的那份就在项目自己的环境里,不在 `PATH` 上。

  **只对声明了 `[xlings].subos` 的项目生效,没声明的逐字节不变。** 一个更早
  的草案无条件前置 mcpp 共享的 `subos/default/bin`,那会让「构建看见什么」取决
  于这台机器上还装过什么 —— 同一台机器上的两个项目彼此一致,而同一个项目在两台
  机器上不一致。是声明本身把它放到前面的。

  **前置而非替换。** 构建程序合理地会调 `git`、`python3`、shell,这些都不在
  SubOS 里;只有被声明目录的 `PATH` 会把它们全部弄坏。

  **没有新的决定点。** `mcpp::xlings::runtime` 早就是「项目用哪个 SubOS」的
  唯一策略,`RuntimeBinding::subosDir` 是它已解析的答案;本次只是把这个答案多交
  付给一个消费者。`projectSubosBin` 在绑定解析后算**一次**,两个交付点各自取用。
  本次发布修的三条缺陷全部来自「一个事实在多处各自推导」。各包的载荷路径由
  `MCPP_XPKG_*_DIR` 另行回答,与 `PATH` 是两个问题。

  新增 `examples/07-project-subos/` 与 [第 17 章](docs/23-the-project-environment.md)。

### 测试

- 五条单元测试,**按 `Origin` 的四个值各一条**,外加一条把缺陷本身写成断言
  (内核接口的来源不参与这个决定)。按枚举写而不按想到的情形写:后者只覆盖
  作者想到的,前者在枚举新增取值时会留下可见的缺口。

- 三条缓存键测试,**直接打在 `build_axes()` 上**而不是手搭 `BuildAxes`:
  那个夹具表达不了这个缺陷,因为缺陷在推导里。两种配置的 flag 必须不同、
  缓存键必须不同,而**宿主目标必须不受影响** —— 最后一条是防止修过头的控制项。

- 五条真实依赖 openkal 包的 e2e。此前八条提到 openkal 的脚本里有七条用的是
  **合成清单**(当场编造一个自称 `provides = ["mcpp:kernel-abi=…"]` 的包),
  测的是引擎对一句声明的处理,测不到生态实际的形状 —— 今天的两条回归都从这条缝
  里出去。

  | | 覆盖 |
  |---|---|
  | 285 | kernel-abi 来自图 + C 库来自**载荷**(后端跑在平台之上) |
  | 286 | 三层全来自图,断言静态、无 INTERP、能跑 |
  | 287 | 交叉到 aarch64,断言 outline-atomics 辅助函数与 LSE 指令数,qemu 真跑 |
  | 288 | 无 OS 无 C 库,断言 c-abi 那一行的**值**是 `—`(不是断言它缺席),并在 qemu 里真启动 |
  | 289 | **一台宿主横扫四个目标** —— 这个体系本就是通用交叉构建,传统栈要六个 runner 的覆盖,这里一个循环 |
  | 290 | 声明把环境放到 `PATH` 前面,**而且只有声明会** —— 两半都对着**继承的那个值**比对,不是比对一个模式 |
  | 291 | `dynamic` 只在 C 库来自图时被拒 —— 且断言产物的 `DT_NEEDED` 而非只断言文案 |

- **上面这张表里的 285–289,此前一条都没在 CI 跑过。**

  它们声明 `# requires: llvm`,而两个 linux e2e shard 报的能力行是

  ```
  Detected capabilities: elf unix-shell fresh-sandbox gcc patchelf pack …
  ```

  没有 `llvm`——shard 的 workflow 从不装。`run_all.sh` 在 skip 时退 0,于是
  套件一直绿,而专门用来衡量这个生态的五条测试一次都没执行。**「我加了测试」
  和「测试跑过」是两件事**,这一条我自己又犯了一次。

  修法用仓库已有的范式,而不是新造一个 token:`run_all.sh` 自己的注释写明了
  为什么没有 hard-requires——一个 token 分不清「这台 runner 配错了」和「这个
  平台本来就没有」。有效的守卫必须知道自己在跟哪台 runner 说话,所以它住在
  job 里。新增 `openkal-cross.yml` 的 `ecosystem-e2e`:装 gcc + llvm,直接跑
  这六条,再逐条断言它们的 PASS 行真的出现了。与 `ci-linux-e2e.yml` 的
  `baremetal` job 同形,同因。

  **这个 job 第一次跑就抓到 287 在说谎。** 它用
  `command -v llvm-objdump || command -v objdump` 找反汇编器,而 CI 上前者不在
  PATH、后者是宿主 GNU binutils —— BFD 只编了 x86_64。让它反汇编 aarch64 会打印
  一个文件头、**零条指令、零报错**:

  ```
  $ objdump -d a-aarch64.o | grep -cE '^\s*[0-9a-f]+:'
  0
  $ llvm-objdump -d a-aarch64.o | grep -cE '^\s*[0-9a-f]+:'
  5
  ```

  `grep -c` 得 0,脚本报「`+outline-atomics` 看起来是被关掉了」。它在写它的那台
  机器上通过,因为那里恰好有 `/usr/bin/llvm-objdump`。现在工具取自**编译这个
  产物的那条工具链**,并且先数指令总行数:零条 = 工具读不了这个文件,那不是
  关于 LSE 的证据。判据也随之带上分母(`7 LSE instructions out of 148906`)。

  同一轮还发现 287/288 的「运行」两步在 CI 上都降级成了 SKIP 而 OK 行照印。job
  因此装上两个模拟器,并对这两条**额外断言运行阶段的那一行**。

  290 的两半只有一半是特性:无条件前置能通过前一半,而那正是被撤回的设计。

## [2026.8.24.6] — 2026-08-25

### 新增

- **`x86_64-windows-musl`:Windows 上的 musl 有名字了。**

  同一个 `--target x86_64-windows-gnu`,两种体系下的 C 库完全不同 ——
  而 mcpp 用同一个名字称呼它们。实测同一份源码:

  | | MinGW CRT | musl / openkal |
  |---|---|---|
  | 体积 | 587,894 | **9,815,552**(16.7×) |
  | 依赖 DLL | `KERNEL32`、**`msvcrt.dll`** | `ntdll`、`KERNEL32`、`SHELL32` |

  MinGW 的 C 库不是自足的:`printf`/`malloc` 的实现在目标机自带的
  `msvcrt.dll` 里。musl 是自足的,整个 C 库静态链入,只经 openkal 调
  Win32 原语。**两者是不同的东西,不该共用一个名字。**

  **这个名字 LLVM 拼不出来。** 实测 llvm 22.1.8:

  ```
  clang++ --target=x86_64-pc-windows-musl -c t.cpp
      #5  llvm::MCWinCOFFStreamer::emitCGProfileEntry(...)
  ```

  崩在 COFF 写出器,不是诊断而是 ICE。Windows 上四个非 MSVC 环境
  `gnu`/`cygnus`/`itanium`/`musl`,前三个能编,只有 `musl` 死;
  预定义宏显示它从未被建模(无 `__MINGW32__`)。

  **于是 mcpp 的名字与交给 clang 的三元组必须是两个字符串**,而它们
  本来就是 —— 构建报告里那个箭头两侧就是:

  ```
  Target x86_64-windows-musl → x86_64-w64-windows-gnu
         ^ 回答「C 库是谁」      ^ 回答「遵循哪套对象 ABI」
  ```

  该行 pin 为 `llvm@22.1.8`,不是偏好:全局默认为 gcc 时,空 pin 会让
  它落到 musl-gcc 载荷并报「没有 C++ 前端」—— 一条关于缺前端的消息,
  而真正的问题是只有 clang 能发这个目标。裸机各行同理。

  档为 `preview`:`verified` 的定义是「构建**并运行**过」,而端到端
  可用还差一环 —— `openkal-musl@0.3.3` 精确钉死 `openkal-windows = "0.1.3"`,
  索引里已有的 0.1.4 到不了消费者。生态链条另行推进。

### 修复

- **构建期体系下 `x86_64-windows-gnu` 的名实不符,此前静默。**

  ```
  x86_64-linux-gnu     名字说 gnu，事实是 musl  →  警告
  x86_64-windows-gnu   名字说 gnu，事实是 musl  →  静默
  ```

  `check_request()` 豁免了非「C 库轴」的平台,理由是「Windows 上 `gnu`
  命名对象 ABI 而非 C 库」—— **只对了一半**:那一段捆着对象 ABI(被兑现)
  与 MinGW 的 C 运行时(被图替换),第二件正是该函数存在的意义。

  判据改为「轴 ∈ {CLibrary, ObjectAbi}」。裸机的 `elf` 继续豁免 ——
  它在任何平台上都不命名 C 库,对它说「请求了 `elf` C ABI」是胡话。
  消息在对象 ABI 轴上额外说明 ABI 那一半**未受影响**。

  误伤由既有的 `fromGraph()` 挡住:实测传统预构建路径下
  `c-abi gnu (payload)` 不进警告。

- **暂存跨主版本副本时,与源码相邻的私有头没有跟着走。**

  当同一个包的两个主版本同时出现在一张图里,解析器会把其中一份改名暂存到
  `target/.mangled/` 下。暂存只搬源码 —— 这对经 `[build].include_dirs`
  找到的头是对的,它们靠绝对化后的路径仍指回原处;但对**写在源码旁边**的私有头
  不对:`#include "detail.h"` 是相对**包含它的那个文件所在目录**解析的,搬走源码
  就搬走了搜索起点。包从来没有声明过这条路径,因为它从来不需要。

  ```
  target/.mangled/openkal-opensbi/__self__/src/time.cpp:44:10:
      fatal error: 'sbi.h' file not found
  ```

  这条诊断指向的东西全是错的:路径是作者没写过的暂存目录,头文件就躺在源码
  期待的位置,而触发它的构建没有要求任何不寻常的事情 —— 一张图里有两个主版本是
  受支持的安排,这是它最普通的后果。

  现在,凡是包含了被暂存源码的目录,其中未被暂存的文件一并原样带过去。没有被
  暂存源码的目录不会被访问,所以代价与暂存量成正比。

### 文档

- docs/16 新增「三套词表,以及它们为何不同」(中英双份):GCC / LLVM /
  mcpp 三套的形状、`x86_64-w64-mingw32` 为何把实现放在 OS 位、
  clang 如何把它重拼为 `windows-gnu`,以及 mcpp 为何要保留自己那一套。

## [2026.8.24.5] — 2026-08-25

### 改进

- **`<arch>-<os>` 现在在每个平台上都是一个完整的目标。**

  ```
  mcpp build --target x86_64-windows    # 此前:error: unknown target
  mcpp build --target riscv64-none      # 此前:error: unknown target
  ```

  2026.8.24.3 立的规矩是「三元组既是身份也是请求,而请求必须能什么都不说」,
  **而它只在 Linux 与 macOS 上成立**。被强制写出第三段的两个平台
  (windows、none),恰恰是构建期体系最常用的两个。

  **真正的分界是两种体系,而不是平台。**

  | | 传统预构建体系 | 构建期体系 |
  |---|---|---|
  | 目标侧来自 | 工具链**载荷** | 依赖**图**,从源码构建 |
  | 第三段 | **挑选载荷**,解析期承重 | **不选中任何东西**,图已决定 |
  | 该不该写 | 该写,它是作出选择的方式 | 不该写,它陈述一个不被查询的请求 |

  在构建期体系下,`x86_64-windows` 不只是比 `x86_64-windows-gnu` 短 ——
  它**更准确**,因为那次构建里编译器是 clang、链接器是 lld、C 库是 musl、
  C++ 运行时是 libc++,**没有任何东西是 GNU 的**。

  **填 `gnu` 而不是宿主自己的 env。** `host_triple()` 在 Windows 上答
  `msvc`,按它填会让同一条命令在不同宿主上产生不同的输出目录与缓存键 ——
  目标的身份不允许依赖于它在哪里被构建。

  **判据是一个指纹,不是「能构建」。** 同一个二进制、干净的 `target/`,
  两种拼法都落进 `target/x86_64-windows-gnu/<同一指纹>/`,第二次构建
  0.10s 全缓存命中。若各自产生一个指纹,短拼法就只是「少打四个字符、
  多编译一遍」。

  连带:下面那条加注退化为**只在使用者主动写出第三段时出现** ——
  那时它才是一句有用的回答,而不是对一个本不必出现的词的辩解。

- **两张按三元组索引的表,一致性现在由机器保证。**

  `kKnownTargets` 说某行存在、属于哪一档、C 库由谁供给;
  `freestanding::kTable` 说它的 ISA 档与链接如何驱动。此前**没有任何东西
  检查这两份描述覆盖同一批行**:只在前者里的行会一路走到代码生成才失败,
  且错误信息谈的是 flag 而不是缺行;只在后者里的行是读起来像支持的死数据。
  实测删掉 `kTable` 任意一行,新增的两条测试立刻转红。

- **三元组的 env 段在每个平台上命名不同的轴,而报告此前只是对此保持沉默。**

  ```
  Target x86_64-windows-gnu → x86_64-w64-windows-gnu
         c-abi   musl   (openkal-musl@0.3.3, graph)
  ```

  沉默作为**诊断**是对的 —— 在 Windows 上报「名字请求了 `gnu` C ABI」
  会在每一次合法的 MinGW 构建上出现,而且说的是错的。作为**报告**则不够:
  读者在其中找不到一行叫 `gnu`,于是把它映到最像 C 库名字的那一行。

  于是在该段不命名 C 库的平台上,报告直接说出它选中的是什么:

  ```
  Target x86_64-windows-gnu → x86_64-w64-windows-gnu   (gnu selects the Itanium C++ ABI, not a C library)
  ```

  **它不对应报告里的任何一行,而这正是要点。** 对这次构建的产物实测:

  | 观测 | 值 |
  |---|---|
  | 导入的库 | `ntdll`、`KERNEL32`、`SHELL32` —— 无 `msvcrt`,无 `ucrtbase` |
  | Itanium 修饰符号(`_Z…`) | 4507 |
  | MSVC 修饰符号(`?…`) | 0 |

  第一行说明 `c-abi musl` 是老实的:MinGW 的 C 运行时一点没链进来。
  五层记录的是每一层**由谁供给**;`gnu` 命名的是这些**对象遵循哪套约定**。
  把它读成 `c++-abi libc++` 是第二个错误答案 —— libstdc++ 同样坐在
  Itanium ABI 上。因此报告命名那套 **ABI 本身**,它的名字不出现在任何一行里,
  于是不会被误当成某一层。

  名词取自**值**而非仅取自轴:`gnu` 与 `msvc` 同轴而选中相反的 ABI,
  按轴取名会给 MSVC 构建打印「Itanium」—— 那不只是含糊,是假的。

  内部把 `envNamesCAbi` 这个布尔换成 `EnvAxis`,因为布尔是对事实的有损编码:
  该段在 Linux 上是 C 库、Windows 上是对象 ABI、无操作系统时是对象格式。
  一个只回答「是否为第一种」的布尔,能压住错误的警告,却给不出正确的名字。

  该提示**不出现**在 C 库来自载荷时:那种情况下 C 库正是三元组选中的,
  `gnu → ucrt` 是可见的因果,加注就成了每次普通 Windows 构建上的噪声。

### 文档

- 新增[第 16 章 —— 目标三元组](docs/21-the-target-triple.md)(中英双份):
  三段各是什么、第三段在每个平台上命名的是不同的轴、两种体系的分界、
  以及该用哪种拼法。

## [2026.8.24.4] — 2026-08-24

### 修复

- **`mcpp run --target X` 把 X 的构建记进了宿主的槽。**

  损害不在这条命令 —— 它构建得完全正确 —— 而在下一条:

  ```
  $ mcpp run --target riscv64-none-elf        # 正确,经 qemu 跑起来
  $ mcpp run
       Running `target/riscv64-none-elf/…/bin/openkal-same-source`
  exit=1
  ```

  缓存文件里逐字可见:一次 riscv 交叉构建写下的键是 `[target=]`。空键的
  含义是「为这台机器构建」,而这正是快路径允许自己**直接 exec 缓存产物**
  的唯一依据。裸的 `mcpp run` 命中它,跳过整个 prepare_build —— 因此既没有
  构建宿主目标,也没有解析 runner —— 把另一个目标的二进制在本机执行了。

  真因是一个丢掉的实参:`build_run_target` 收到 `target_triple`、用它建好
  overrides 并正确交叉构建,唯独没把它传给写缓存的那一步。`mcpp build` 的
  两个调用点都传了。

  同一个缺陷有**两条到达路径**:目标写在清单的 `[build] target` 里(已守),
  以及目标来自 `--target` flag(本次)。修好一条不会暴露另一条。

  回归测试的判据是**路径而不是退出码**。异架构产物 exec 会失败,所以
  只看退出码的测试在那里因错误的理由通过,**而在同架构上完全测不到** ——
  后者更危险:用户不会看到崩溃,只会拿到一个 musl 产物冒充宿主产物。

## [2026.8.24.3] — 2026-08-24

### 修复

- **三元组是请求,而解析把「未指定」抹掉了。**

  ```
  $ mcpp build --target x86_64-linux          # 我写的是「不指定 C 库」
        Target x86_64-linux-gnu → x86_64-unknown-linux-gnu     ← 被改写
               c-abi   musl   (openkal-musl@0.3.3, graph)      ← 名字自相矛盾
  ```

  三元组同时充当**身份**(输出目录、缓存键、`cfg()` 的主语)与**请求**。
  身份必须是全的,请求必须能说「没指定」;`parse` 用自动填充让身份变全,
  代价是请求消失 —— 两态在下游不可区分。

  修法是窄的:保留填充,另记 `Triple::envExplicit`。而请求**必须在规范化
  之前捕获** —— `str()` 渲染的是填好的身份,之后再 parse 就分不出来了。

  未指定 ⇒ 报告显示工程写的那个拼写;写了且与图矛盾 ⇒ **拒绝**。

- **目标行的约定在图之前就被应用,而它要回答的问题在图之后才有答案。**

  `x86_64-linux-musl → gcc@16.1.0` 说的不是「偏好 gcc」,是「musl-gcc 载荷
  供给这个目标的 C 库」。工程的 C 库若来自依赖图,该载荷根本不被使用。

  早决定被**双向实测**否掉:无条件应用会替换用户用 `mcpp toolchain default`
  设下的工具链;不应用会让一个零依赖的交叉构建从可用变为不可用。

  判据换成它本来就该是的那个:**图供给 `kernel-abi` 或 `c-abi` 时,约定不适用。**
  工具链解析因此移到依赖解析之后。

  代码不搬,只搬执行时机 —— 原地包成 lambda,在图已知处调用。
  先前记录的「39 处读写挡着」是**没测就写下的**:实测依赖解析段读 `tc` 仅 1 处,
  而那一处要的是三元组不是编译器。

  实测三格:

  | 场景 | 结果 |
  |---|---|
  | openkal 工程 + 全局 llvm 默认 + `--target x86_64-linux-musl` | `Resolved llvm@22.1.8` |
  | 无依赖工程 + 同一目标 | `Resolved gcc@16.1.0`(约定生效)|
  | 无依赖工程 + `x86_64-windows-gnu` | `Resolved gcc@16.1.0` |

## [2026.8.24.2] — 2026-08-24

### 新增

- **目标侧是五层,而其中最大的一层此前没有名字。**

  实测 `openkal-llvm-runtime` 编译的 729 个对象里,**498 个是 compiler-rt 的
  builtins**、21 个是 libunwind 的。这个包最大的一块此前声明在 `mcpp:c++-abi`
  名下 —— 而 `__udivti3` 及其同类是一个**纯 C 程序**需要的东西,与 C++ 无关。

  把 builtins 算作 C++ 运行时的一部分,与 `targetside` 模块开头记录的缺陷同形:
  一个交叉到 macOS 的 C 程序被问「有没有 C++ 运行时」,答「没有」,链接行因而
  保留了载荷自带的 libc++。**一个只有部分程序需要的层仍然是层。**

  五层为 `compiler` / `compiler-runtime` / `kernel-abi` / `c-abi` / `c++-abi`。
  `compiler` 是唯一一个包不能供给的层 —— 族与族之间的差异(flag 拼写、模块模型、
  BMI 格式、驱动 cfg)是引擎必须持有的事实,不是数据能描述的。

  `compiler` 层上报**族名**(`llvm`)而非驱动名(`clang`):使用者书写的每一处
  都用族名,报告用驱动名会让 `requires = ["mcpp:compiler=llvm"]` 永远不可满足。

- **`requires = ["mcpp:<层>=<实现>"]` —— 在引擎里不出现实现名的前提下执行分层规则。**

  libc++ 的源码由 clang 编译;递给 gcc 的实测结果是
  `fatal error: __config: No such file or directory` —— 一个命名了读者从未打开过的
  文件、且不提任何 mcpp 决定的消息。在引擎里写
  `if (stdlib == "libc++" && compiler == gcc)` 会把两个实现名放进引擎;
  写在包里,引擎只需检查一条它能一般性陈述的关系。

  检查在**编译开始之前**运行,这正是声明它的全部意义。

- **规则一:每层恰好一个供给者。**

  此前两个包供给同一层时,**图遍历顺序里第一个静默胜出** —— 那个顺序既不是
  作者写的,也不是他能预测的 —— 而落选者的 `[build]` 段仍然进入命令行。
  判据是失败模态:选错不会让链接失败,会得到一个能跑、偶尔崩的程序。
  `[build] runner` 早已按同一条规则处理。

- **`docs/22-target-side.md`(中英)与 `docs/specs/target-side.md`(SPEC-002)。**

### 变更

- **`std-module` / `std-compat-module` / `std-module-flags` 移入 `[build]`。**

  模块源是这个包的一个翻译单元 —— 引擎自己的注释早就这么写。放在 `[package]` 下
  损失的恰恰是位置所决定的那件事:`[build]` 可条件化而 `[package]` 不可,于是
  一个在多种 C 库之上供给同一 C++ 运行时的包无法为不同 C 库给出不同 flag。
  `-D_GNU_SOURCE` 对 musl 与 glibc 是对的,对 picolibc 是错的。
  `[package]` 写法保留为别名。

- **报告按需暴露。** 零配置构建的五个层全部来自同一份载荷,五行 `(payload)`
  回答的是无人提出的问题。默认只列出来源不是编译器载荷的层;`MCPP_VERBOSE=1`
  列出全部;**诊断始终列出它所依据的每一层**。

- **`Family` 去掉 `OpenkalLlvm`,拼写归一为 `llvm`。**

  保留枚举项的代价不止一条死分支:可用工具链列表按族枚举,一份载荷挂在两个
  族名下就出现两次,而安装状态按族记录 ⇒ **第二份被报成未安装,并被推荐给已经
  装了它的人。**

- **词表 pin 替换用户默认时,状态行说出替换与修法;图已知后指出这次替换本可不必。**

  让全局默认压过词表 pin 的做法被实测否掉:一个无依赖的工程、全局默认
  `llvm@22.1.8`、`--target x86_64-windows-gnu`,**从能构建变成不能构建**。
  行所 pin 的不是「偏好的编译器」而是「供给该目标 C 库的载荷」。
  结构性修法(把 pin 的决定与目标侧一样后移)未在本版落地:`tc` 在解析后到图之间
  被读写 39 处。

### 兼容性

- `hosted-standard-library` 继续表示 C++ 层;
- `openkal-llvm` 拼写继续解析;
- `[package]` 下三个 std-module 键继续被接受;
- 实测:**旧引擎(2026.8.24.1)读带 `requires` 的清单构建成功** ——
  TOML 侧忽略未知键,xpkg 侧警告而非报错。已发布的包因此可以先行声明。

## [2026.8.20.2] — 2026-08-20

### 新增

- **`[target.<triple>].sysroot` —— 目标的 C 库可按工程覆盖,并由此有了零 libc 档。**

  目标表把一份 C 库绑在每个 triple 上,而三条互不相干的需求都想和它分歧:内核要
  一份都不要、厂商 SDK 上的工程要换成 newlib、`std-freestanding` 坐到 openkal 的
  C 库上也要换。**一个旋钮解锁三条线。**

  字段是可选值而不是字符串,因为**缺席与空是两个不同的答案**:缺席继承目标表行,
  `sysroot = ""` 是零 libc 档。用普通字符串两者不可区分,而空串正是没有 sysroot 的
  目标行本来的样子 —— 内核工程会静默地把 picolibc 拿回去。

  实测两侧:不覆盖时 picolibc 头可用;`sysroot = ""` 后 `'stdio.h' file not found`;
  零 libc 自包含镜像 **`text 108`**,在 qemu 中打印 `zero-libc ok`。

- **三个目标查询,解除板级包对编译器与 C 库的隐式耦合。**

  `mcpp::target_builtins_lib()` / `mcpp::target_libc_profile()` /
  `mcpp::target_libc()`。

  这层耦合**在任何 manifest 里都看不见**:`riscv-virt-rt` 既不声明 LLVM 也不
  声明 picolibc,却依然服务不了第二种工具链或第二份 C 库,因为
  `clang_rt.builtins-riscv64` 与 `rv64gc/lp64d` 写进了它的 build.mcpp。**声明出来的
  依赖可评审;写死的名字只在换东西时才失败。**

  判据不是「能编过」(只有一种取值时永远成立),而是板级包代码里两个字面量**归零**
  且 rv32/rv64 双档仍通过。

- **裸机上缺 `operator new` 时的具名诊断。**

  裸机工程一用 `std::vector`,链接就死在标准库深处某个头文件里的 mangled 符号上,
  而消息里没有一处说明哪个包提供它。现在追加说明,并给出激活 feature 的写法。
  该建议**不带版本字面量** —— 它点名的是包与 feature,因此跨该包的每个版本都成立。

### 测试

- **e2e 机器校验 `import std` 诊断里那条可粘贴的依赖行。**

  同一个缺陷发过两次(先是包不存在,后是版本过期),而两次的修法都是「改字面量
  + 加注释」;第二次发生时,第一次留下的注释就在断掉的那一行正上方。**注释强制不了
  跨仓库不变量。**

  新守卫不写版本号,而是触发诊断、从输出里抠出那一行、原样粘进 manifest、再构建。
  revert-A 探针确认它对**历史缺陷本身**变红。

### 生态

- `mcpplibs/std-freestanding` 0.3.0 —— `alloc` / `alloc-kal` / `alloc-libc` feature。
- `mcpplibs/std-freestanding-alloc-kal` 0.1.0、`-alloc-libc` 0.1.0、`-nolibc` 0.1.0(新)。
- `mcpplibs/riscv-virt-rt` 0.4.0 —— 解耦、openkal 裸机后端、零 libc 内核模板。

## [2026.8.20.1] — 2026-08-20

### 修复

- **`mcpp pack` 打出的 `kind = "shared"` 库带走了构建机,产物在别人机器上起不来
  (#460)。**

  打包只是把链接产物 `copy_file` 进包里,于是 `.so` 保留了链接期的
  `DT_RUNPATH`——一串指向**构建机** `~/.mcpp/` 的绝对路径。消费者在另一台机器上
  拿到的是 `libstdc++.so.6: cannot open shared object file`。

  **issue 里建议的 `$ORIGIN` 修不好它,空串也修不好。** 在真实包 + 真实消费者上
  实测(把构建机 store 变成不可达):

  | 发货 `.so` 上的状态 | 消费方 `DT_RPATH` 被继承 | 结果 |
  |---|---|---|
  | 失效绝对路径的 `DT_RUNPATH`(此前的行为) | 否 | rc=127 |
  | **没有这条 tag** | **是** | ok |
  | `DT_RUNPATH = $ORIGIN` | 否 | rc=127 |
  | `DT_RUNPATH = ""` | 否 | rc=127 |

  关掉继承的是这条 tag 的**存在**而不是内容,所以判据是「tag 不存在」。删掉它也
  不是妥协:消费方自己的 `DT_RPATH` 是同一个闭包,只不过是在真正要运行它的机器上
  解析的。

  实现是**进程内改写 `PT_DYNAMIC`**(删槽、后移、补 `DT_NULL`,文件尺寸不变),
  不是调 patchelf——库打包支持 `--target` 且没有宿主门,非 Linux 宿主上
  `sandbox_patchelf` 会解析为空,照抄应用侧的 `if (!patchelf.empty())` 等于把这个
  缺陷留给一半的宿主。新增 `mcpp.pack.relocate`,覆盖 ELF32/64 × 大小端(单测),
  Mach-O 只读报告 `LC_RPATH`。

- **`mcpp pack` 一个 Mach-O 程序会**执行用户的程序**,然后报告 `Packed`。**

  非 PE 路径靠 `LD_TRACE_LOADED_OBJECTS=1 '<binary>'` 向动态链接器要依赖表,而这个
  变量是 glibc 的;dyld 不认它,于是那条命令在 macOS 上就是把程序跑起来,程序的
  输出被当成依赖表解析(解析出零条),然后写出一个只含二进制的包。有副作用的程序
  会把副作用做一遍,交互式的会把打包器挂住。现在按**产物格式**(而非宿主)拒绝,
  理由与旁边那条 `_WIN32` 拒绝完全同源。macOS 上 `kind = "lib"` / `"shared"` 照常
  打包——库打包从不运行产物。

  为什么此前没人发现:e2e 的 `pack` 能力 = `elf` + `patchelf`,只有 `Linux)` 分支
  给,所以应用打包在 macOS 上**一条 e2e 都没跑过**。

- **共享库包的 SONAME 别名在符号链接失败时会拷到未处理的原始产物。**

  别名的 copy 回退读的是 `leg.artifact`(构建树里的文件)而不是暂存后的 `dst`。
  在没有重定位/strip 之前两者逐字节相同,所以看不出来;之后它会在
  `create_symlink` 失败的机器上,用装载器真正要打开的那个名字,发出一份未重定位、
  未 strip 的库。

### 变更

- **`mcpp pack` 默认走 release 并 strip 发货产物。**

  此前两个打包器发的都是 dev 构建:未 strip、带着发布者的绝对源码路径。现在
  profile 的**兜底**从 `dev` 改为 `release`——其余优先级不变(`--profile` >
  `[build] default-profile` > 兜底),所以声明过 profile 的工程仍然拿到它声明的
  那个。

  剥什么取决于产物**是什么**,用的是 dh_strip 的分档:

  | 产物 | 参数 | 为什么不能更狠 |
  |---|---|---|
  | 可执行文件 | `--strip-all` | 没有人链接它 |
  | 共享库 | `--strip-unneeded` | 保留 `.dynsym`——那**就是**导出表 |
  | 静态归档 | `--strip-debug --enable-deterministic-archives` | `--strip-all` 会删掉归档的**符号索引**,消费方链接时报 `archive has no index; run ranlib to add one`(实测) |

  被捆绑进 bundle 的第三方 `.so` **不**剥——它们不是 mcpp 构建的。

  新增 `--profile` / `--no-strip` / `--debug-symbols <DIR>` 与 `[pack] strip`、
  `[pack] debug_symbols`。`--debug-symbols` 是分离而不是丢弃:写出
  `<dir>/<triple>/<产物>.debug` 并给发货产物加 `.gnu_debuglink`——**按 triple 分目录**,
  因为 fat 包的各条 leg 产物同名(`gnu` 与 `musl` 两条腿都叫
  `libmathkit-shared.so` 是常态),扁平布局会让后一条覆盖前一条,而前一个产物的
  `.gnu_debuglink` 会静默指向另一个目标的符号。

  **一条要知道的后果**:裸 `mcpp build` 与裸 `mcpp pack` 现在写进**不同的**
  `target/<triple>/<fingerprint>/` 目录(指纹把 profile 算进去了)。手工放到构建
  产物旁边的文件只在两条命令解析到同一个 profile 时才被 `pack` 看见;声明式通道
  (`[runtime] deploy_files`、`runtime_search_dirs`)不受影响。e2e 240 因此在
  fixture 里显式写了 `[build] default-profile`。

  > `[pack] strip` 与 `[profile.<name>].strip` 是两个决定:后者给**链接**加 `-s`
  > (碰不到静态归档,也分离不出任何东西),前者管**包里带什么**。

### 内部

- `mcpp::toolchain::binutils_tool(tc, name)`:四个工具链家族对同一个 binutils 工具
  的四种拼法,此前只有 `ar` 知道。`archive_tool` 现在由它表达(MSVC 的 `lib.exe`
  仍是特例,因为它不是 binutils 的名字)。
- `tests/e2e/_elf_tag.sh`:215 与新增的 264 共用同一个 ELF 读取器,两份拷贝会变成
  「构建机路径」的两个定义。
- **判据只查动态段,不查文件字节**:重定位删的是条目,字符串留在 `.dynstr`
  (`patchelf --remove-rpath` 实测残留完全相同,`.dynstr` 有尾部合并,删不安全)。
  一个 `grep` 式的判据会把正确重定位的产物报成脏的,而且会在 strip 落地那天因为
  另一个原因变绿——两次都不是因为重定位。

## [2026.8.18.3] — 2026-08-18

### 新增

- **原生 `cl.exe` 可以消费打包库了 —— 而且这条此前就已可用,是文档没跟上。**

  机制(方言中立的 `[target.<pred>.runtime]`)在 2026.8.18.2 就落地了,而
  docs/12 的边界表仍写着 ,同一份文档的正文却在描述解决方案。现在两端都验证了:
  渲染侧有可移植单测,端到端的 e2e **消费方钉死 `msvc@system`** —— 这一点是判据:
  若中立形式被忽略而 `ldflags` 生效,clang 消费者**照样能过**,只有 cl 会因为
  一个 `-L` 失败,所以只有它能证明这件事。e2e 还断言生成的图里**没有**该腿的 `-L`。

- **「一个 flag 由哪根轴决定」写进了 docs/08 §7.5。**

  2026.8.18 那一轮改的四个 flag 分属**三根不同的轴**(目标格式 / 目标 ABI / 方言),
  而每次挂错的表现都相同:**在恰好一个平台上莫名其妙地失败**,报错既不点名那个
  flag,也不点名它背后的决定。

  其中一条是反直觉的:`-L` vs `/LIBPATH:` **按方言判才是对的** ——
  它交给的是 mcpp 直接调用的那个程序,而不是链接器。面向 MSVC ABI 的 clang
  是同时区分这三根轴的反例:它说 GNU 方言、产 MSVC ABI 对象、出 PE 映像。

### 修复

- **lib root 约定在**所有**调用点跟随已声明的扩展名。**

  上一轮只修了打包器用的那个解析器,另外两个调用点仍是非探测版本 ——
  **而「修了主路径」不等于「修了这个决定」**:

  - `validate.cppm`:`.ixx` 工程每次构建都收到**虚假警告**。控制对照(用已发布的
    2026.8.18.2 二进制跑同一工程):
    `warning: src/mathkit.cppm: lib target without conventional lib root`;
  - `prepare.cppm`:接口是 `.ixx` 的 host-module 依赖被交出一个指向不存在文件的路径。

  e2e 263 **按调用点各钉一条**,并带负向对照(真的缺 lib root 时仍须告警),
  否则这条测试对「验证器干脆不检查了」也会通过。

- **host-module 依赖不再收到虚假的 `module_extensions` 死条目告警。**
  这类依赖的源码 glob 是**被刻意清空**的(那正是把构建规则挡在消费者二进制之外的
  机制),于是它声明的每个扩展名都显得是死的 —— 规则包作者会在每个消费者的构建里
  看到一条关于自己**正确** manifest 的告警,而且无从修起。

### 文档

- docs/05 增加一条可引用的规则:**`sources` 匹配到的每一项都必须产出会被链接的对象**
  —— 让 2026.8.18.2 引入的硬失败有出处,而不是凭空多出一条禁令。
  中文版此前连 `sources = []` 那条注记都没有,一并补齐。
- docs/12 的边界表改为 (中英);MSVC **数据符号仍需 `dllimport`** 这条限制
  由 e2e 258 **做成可复现对照**,不再只是散文 —— 断言钉的是「有/无 `dllimport`
  行为不同」,而不是某条随工具链版本变化的报错文本。

## [2026.8.18.2] — 2026-08-18

### 新增

- **`kind = "shared"` 在 MSVC ABI 上可用了 —— mcpp 自己生成 `.def`。**

  MSVC 在没有 `__declspec(dllexport)`、也没有 `.def` 时,DLL 什么都不导出;
  导入库为空,消费者拿到一堆 unresolved externals,而符号明明就在对象里。
  **拒绝的理由成立,结论不成立** —— CMake 的 `WINDOWS_EXPORT_ALL_SYMBOLS` 自 3.4
  起就是这么做的,而且它的 `bindexplib` **直接读 COFF、不依赖 dumpbin**。这一点是
  决定性的:`dumpbin` 只在 Visual Studio 开发者环境里,而 mcpp 在 Windows 的默认
  工具链是 clang,`mcpp build` 根本不在那个环境里。

  `mcpp.build.coff_exports` 是那个读取器,写成**对字节的纯函数**,于是它能在任何
  平台上被测试 —— 16 条单测逐字节构造对象(那是唯一能按需改变存储类的办法),
  外加一个**真实的 mingw-cross 对象**:只喂自己测试输出的读取器,只会与自己一致。
  超过 **65535** 个可导出符号时**拒绝而不截断**:被截断的导出表能干净链完,
  然后在「恰好需要那个掉出去的符号」的消费者那里失败。

  **标注优先。** 对象里已带 `/EXPORT:` 指令(即 `__declspec(dllexport)` 的产物)时,
  mcpp 让开、不生成任何东西 —— 再加一份列表会把同名符号导出两次(`LNK4197`),
  更糟的是把其余所有符号也导出,用「全部」替换掉作者选定的公开面。
  **这件事靠检测而不是配置**:为「我标注过了」加一个 manifest 键,就是给对象已经
  说过的事再加一个说法,而两者可以不一致。

  仍有两条限制是工具消不掉的(与 CMake 记录的同两条):导出的**数据**在消费端仍需
  `__declspec(dllimport)`;**vtable 被引用的类**要整类标注。两者都写进了 docs/12。

- **打包库可以被原生 `cl.exe` 消费。** 生成的 manifest 现在同时带方言中立的
  `[target.<pred>.runtime]`(`link_library_dirs` / `libraries`),mcpp 会按 target
  渲染成 `/LIBPATH:` + `<n>.lib` 或 `-L` + `-l<n>`。**两种拼写都带**:旧版 mcpp
  只读 `ldflags` 并静默忽略新段,去掉它会让旧客户端一个 flag 都拿不到;
  而新版读到中立形式时**忽略**同腿的 `ldflags` 而不是叠加 —— 叠加会把 `-L`
  送回 `cl` 的命令行。

### 修复

- **`mcpp pack` 现在跟着工程的 `module_extensions` 走,不需要再配一次。**

  实测:接口是 `.ixx` 的库打出来的包是**静默错的** ——

  

  两半都错且都不出声:没有接口,消费者 `import` 不了;而**空的发布集合正是打包器
  判定「C 表面」的依据**,于是这个包同时不再约束 C++ ABI,兼容性闸门也不再检查
  编译器与标准库。真因是 lib root 约定把 `.cppm` 写死了。现在按**已声明的每个扩展名**
  各给一个候选并取存在的那个;生成的 manifest 也会**自己声明** `module_extensions`
  —— 从**发布的文件**算出来,因此不可能与 `sources` 不一致。

- **`sources` 命中却分类不出角色的文件,现在当场拒绝。**

  未声明的 `.ixx` 过去会编译出一个**没人链接的对象**,报错是
  `undefined reference to mk::answer@mathkit()` —— 既不点名扩展名也不点名那条键。
  根因是「这是不是模块接口」有**两个答题者**:扫描器读到 `export module` 记下
  `provides`(所以边上挂了 `bmi_out`),而分类器说 `Other`,链接集合只读后者。

  这是**行为变化**:`sources` 里混进 `.md` / `.txt` 的工程会开始报错。

## [2026.8.18.1] — 2026-08-18

### 新增

- **`mcpp pack <target>` 可以把一个库打成「接口 + 预编译二进制」的包(#433)。**

  闭源库、离线环境、以及「构建农场已经编过一遍了」这三种场景,过去都只能自己
  写脚本收集产物。现在:

  ```bash
  mcpp pack mathkit                              # 静态库包
  mcpp pack mathkit --target x86_64-linux-gnu \
                    --target aarch64-linux-gnu   # 一个包,两条腿
  ```

  **产出的是一个普通的 mcpp 包** —— 一份正常的 `mcpp.toml`,走 mcpp 早就有的
  「载荷自带 manifest」通路。**新增 manifest 段 0 个、键 0 个**:打什么由
  `[targets.<n>].kind` 决定(所以没有 `--lib`、没有 `--artifact`),发布哪些接口
  由 `[lib]` 约定 + 模块图决定,公开头是 `[build].include_dirs` 全量,
  每条腿的 ABI tag 与 digest 记在既有的 `[[runtime.artifacts]]` 上。
  一个**老版本 mcpp 照样能构建**这种包 —— 它只是不执行下面那两道闸门。

  一个包可以同时带**两种接口**:`include/`(文本,`#include`,不编译)与
  `interface/`(模块,消费者编译它)。实测同一个包被「只 #include」/「只 import」/
  「两者都用」三种方式消费,静态与动态两种形态,六格全过。

  发布哪些 `.cppm` 是**算出来的** —— lib root 的模块闭包,不是「所有 `.m.o`」。
  实现分区(`module M:secret;`)照样产 `.m.o`,按扩展名挑会**泄露闭源源码**;
  同一个闭包反过来决定归档里要删哪些对象,按 `.m.o` 删则会删掉真代码、
  三个平台全部链接失败。两条清单都会打印出来。

  详见 `docs/12-binary-distribution.md`、`examples/05-lib-distribution`。

- **`kind = "shared"` 不再只有 Linux:PE/MinGW 与 Mach-O 都能产、能打包、能跑。**

  过去这条路只在 ELF 上验证过,其余一律拒绝。**这是能力的增加,不是修一个洞** ——
  早前的提交信息把那道守卫描述成「在原生构建上失效」,那是**错的**:
  `tc.targetTriple` 由编译器的 `-dumpmachine` 填,原生构建上**非空**
  (实测 `resolution.json` 记的是 `x86_64-linux-gnu`),所以原生 macOS / 原生 Windows
  本来就被它拦住。

  真正缺的东西各不相同,而且都不是 flag 拼写:

  - **PE 缺导入库。** 一个 PE 共享库是**两个文件**:加载器打开的 `.dll`,以及
    链接器消费的桩归档。mcpp 只写了前者,消费者直接链 `.dll` —— mingw 的 ld 容忍这个,
    别的链接器都不容忍,于是**能用的那种情况把坏掉的那种遮住了**。现在链接边把导入库
    作为隐式输出声明出来,包里两个都带,生成的 manifest 指向导入库。
    另外 PE 可执行文件带 `-static`,而 `-static` 会让 ld 进入纯静态模式并拒绝导入库,
    报的是 `have you installed the static version of the mathkit library?` ——
    既没点 DLL 也没点 `-static`;所以那条 `-l` 之前要先 `-Wl,-Bdynamic`。
  - **Mach-O 缺 install name。** `.dylib` 记录的是**链接时的路径**,而原先只在声明了
    `soname` 时才发 `-install_name` —— 一旦放开 macOS,**每个没写 soname 的 `.dylib`
    都会把构建目录烙进去**:在打包机上完好,换个地方就 `image not found`。
    现在无条件发 `@rpath/<file>`。这个选择原先还是用宿主的 `#if defined(__APPLE__)`
    做的(在旧的拒绝之下不可达,但放开之后就会发错),现在按 target 决定,
    和 `target_output` 早就做的一样。
  - **PE/MSVC 仍然拒绝,但换了个理由,而且是真理由。** 不是链接器 ——
    `link /DLL /IMPLIB:` 一直都在规则表里。是**符号导出**:没有 `__declspec(dllexport)`
    或 `.def`,MSVC 的 DLL 什么都不导出 ⇒ 导入库是空的 ⇒ 消费者拿到一堆
    unresolved externals,而那些符号明明在对象里。产出这个比拒绝更糟。

- **`--target` 不能服务时直接拒绝,而不是悄悄按宿主构建。**

  实测(Linux):`mcpp build --target x86_64-windows-msvc` 解析到**原生 g++**、
  写进 `target/x86_64-linux-gnu/`、报告成功 —— 一个 ELF 被当成 Windows 构建交付。
  词表的 tier 说的是「mcpp 支持这个 target」,从来没说「这台机器能产出它」;
  后者是 `host_can_serve` 的问题,现在 `prepare.cppm` 会问它,并把
  **这台宿主能构建的清单**列进错误信息。逃生口保留:显式
  `[target.X] toolchain = "…"` 表示交叉链是你自己提供的,mcpp 的载荷矩阵无权否决。

- **`[package] platforms` 会与实际打出的腿对账(设计里承诺过、实现里没有)。**

  四种比较只有两种值得打印:**打了却没声明**永远可行动;**声明了却没打,
  且这台宿主本来能构建它**才可行动。正常发布流程是 CI 上每平台各跑一次 `mcpp pack`,
  所以 Linux runner 不产 macOS 腿不是遗漏、是每一次 —— **永远触发的告警会把真正该看的
  那条盖掉**。所以判据用的是 `host_can_serve`,与 `--target` 是同一个函数。

- **消费预编译包时的两道闸门。** 都是不检查就会静默出错的:

  **接口与二进制是否仍然配对。** 这条闸门存在是因为另一种结果被实测过:把随包
  接口里一个结构体的两个 `int` 成员互换 —— Itanium ABI 不 mangle 字段顺序 ——
  消费者**编译过、链接过、运行过、打印出交换后的错数据**,任何工具都没有一句诊断。

  **二进制是否为这套工具链所编。** 失配时诊断会**列出包里确实有哪些 tag** ——
  一句「找不到」会让人去找一个就在自己硬盘上的包。

  另外,在解开的分发包目录里直接 `mcpp build` 会被拒绝:那儿的 `interface/`
  是声明,定义在旁边的归档里,构建会产出一个几乎空的库然后报告成功。

### 修复

- **「谁也没判定过」这个状态过去被拼成了「是接口」,于是闭源实现分区会静默发布出去。**

  一个分区的源码能不能发布,取决于一个关键字:`export module M:api;` 可以走,
  `module M:impl;` 不能。而三条建图路径里有两条读不到它:
  `[scan_overrides."<glob>"]` 声明了文件提供哪些模块,**没有地方能说它是否 export**;
  P1689 的 `is-interface` 是可选键,mcpp 把它解析进了一个**从来没人读**的字段。

  两者都以 `providesInterface = true` 到达,而字段自己的注释把这叫「保守方向」,
  理由是「这个标志只会产生一条警告」。**这恰好说反了**:`true` 正是那个**不产生
  任何警告**的值 —— 于是用 `[scan_overrides]` 声明的实现分区被**一声不响地发布**。

  现在它是三态的,每条路径只说自己真的知道的事:文本扫描器读关键字并显式写 true/false;
  P1689 读取器把编译器的答案(**包括它的沉默**)原样带过来;`scan_overrides`
  **留空**,因为 schema 表达不了。未知会告警,而且和已知那条**说的是不同的话**。

- **实现分区(`module M:part;`)在 Windows 上构建不了,而根因在扫描器里。**

  `module M:part;` 与 `module M;` 共用一个拼写,却是两种不同的声明,而扫描器把
  它们当成了一种:前者被记成**「requires `M:part`、provides 空」** ——
  一个文件 requires 自己的名字。于是图里**没有**从「import 分区的单元」到
  「定义分区的单元」的边,构建顺序无约束:GCC 与 macOS clang 靠各自的依赖扫描
  兜住了,**Windows clang 以 `failed to read compiled module` 失败**。

  同一处还有第二半:`import :part;` 的解析读的是 `u.provides`,而实现单元
  (`module M;`)没有 provides ⇒ 它里面的 `import :secret;` 停留在字面的
  `:secret`,没有任何单元提供。两个平台都会刷的那条
  `module 'M:part' imported but not provided in this build` 就是这两件事的
  合并症状 —— **它读起来像一条提示,其实是病因**。

  实现分区在此之前**mcpp 里任何地方都没有测试覆盖**,是库分发的 e2e 第一次
  用到它才暴露出来。现在扫描器记 `provides = M:part` 并标 `providesInterface
  = false`;`import :part;` 按 TU 自己所属的模块名解析。

  **两处行为变化**:①两个文件声明同一个分区(`module m:p;` × 2)现在会被
  **拒绝并点名两个文件**,此前是静默接受 —— 那种程序本来就 ill-formed,
  但它是一条新的失败路径;②`sources = []` 从「等于不写」变成「什么都不编」,
  一个真写了 `sources = []` 又依赖默认 glob 的工程会发现产物变空(此前无法表达
  「什么都不编」,所以这种写法只可能是误解)。

- **`[target.'<三元组>'.build]` 在没有 `--target` 时从不命中。**

  同一个语句的两种拼写互相矛盾:`cfg(linux)` 在原生构建上命中,
  `[target.'x86_64-linux-gnu'.build]` 不命中。根因是 `matches()` 拿着原始的
  `--target` 字符串(原生构建下是空的)短路返回 false,而同一文件的
  `context_for()` 对 `cfg(...)` **回落到宿主三元组** —— 一个决定两处推导。
  `manifest/types.cppm` 的注释从写下起承诺的就是回落那一种。

  **形状是最坏的那种**:CI 传 `--target` 是绿的,开发者本机的 `mcpp build`
  静默丢掉那一段,失败在链接期出现、点的是符号而不是谓词。

  修法是**删掉第二个答题者**:解析后的三元组进 `cfgpred::Ctx`,`matches()`
  只有一个来源。

- **`sources = []` 与不写 `sources` 逐字节等价。**

  解析器在向量为空时一律填默认 glob,于是作者**没有任何写法**能表达
  「什么都不要编」。二进制分发需要这个:一个纯头文件的包不编译任何东西,
  而 `src/` 下任何遗留文件都会被扫进消费者的构建,并可能与预编译库里的符号
  重复定义。改成记录**键是否出现**(`BuildConfig::sourcesDeclared`),
  与 `XlingsConfig::subosDeclared` 同一个模式。


- **卸载后的清扫会波及**别的版本**,而那可能正在被另一个进程解压。**

  `sweep_parked_payloads` 原来把整个 family 目录扫一遍,把**任何**没有文件的
  版本目录删掉。但安装是**逐步**往版本目录里写文件的(所以 package_fetcher
  用标记文件而不是"目录在"来判断装完没有),于是**另一个正在解压的版本**在那
  短暂窗口里和"残骨架"长得一模一样 —— 共用一个 `MCPP_HOME` 的机器上
  (自托管 runner、共享开发机)两个 mcpp 进程同时跑是常态。

  `.trash-*` 照旧全扫(那个名字只有这段代码会写);"没有文件的骨架"这一条
  收窄成**只扫这条命令点名的那一个版本**。

- **`msvc_available_here()` 每次构建都要为每个已装 payload 起一次 cl.exe。**

  它只想知道"这儿有没有能用的 toolset",却走了完整的 `installation_at()`,
  那里面会跑一次 cl 拿 banner 来定版本。而这个判据在**每次构建**的 MSVC ABI
  门上都会被问到 —— 正好是装了多个 toolset 的机器最慢。

  `installation_at(..., identifyVersion=false)` 跳过 banner。**布局仍然只有
  一份实现** —— 不是再抄一遍路径拼接。

## [2026.8.16.3] — 2026-08-16

### 修复

- **macOS 上任何带 `build.mcpp` 的工程都构建不了(#437)。**

  同一个工具链、同一个环境,**主构建能过,host helper 不能过** ——
  这才是它是 bug 而不是"macOS 环境问题"的地方。

  主构建在 macOS 上**刻意**用 `-fuse-ld=lld`,`flags.cppm` 的注释原文就写着
  *"Xcode 15.4's ld aborting at launch on macos-14 CI when its libc++
  resolution was diverted"*。而 host helper 走 `hostflags.cppm` 的 trust-cfg
  分支,**返回空 link token**,于是用 Xcode 的 `/usr/bin/ld` —— 那个 ld 自己
  就是链 libc++ 的 Mach-O,跑在 payload 工具链设好的 `DYLD_*` 里,dyld 把它的
  libc++ 解析到 payload 那份,缺 `__ZdaPv`,**还没开始链接就 abort**。

  cfg 选的是 **runtime**,从来没选过**链接器**。所以"信任 cfg"是对的但不完整:
  继续信任它,同时在 macOS 上把链接器点名。lld 随做编译的那套工具链一起发布,
  不可能被解析到它没链过的 libc++ 上。

  根因链记在 `.agents/docs/2026-08-13-build-optimization-status.md` §9a-3
  —— 那份文档原来停在"没有继续猜,本机复现不了"。

- **Windows 上 `mcpp toolchain remove <msvc toolset>` 报 "Access is denied"。**

  `remove_all` 直接上,不清只读位、不重试、报错也不说是哪个文件。
  payload 是从 .vsix/.msi 解出来的,归档条目带只读属性;POSIX 只要**目录**
  可写就能 unlink 子项,所以这个问题在 Linux/macOS 上根本不出现。
  另外 `/Zi` 构建之后 mspdbsrv.exe 还会在 payload 里活几秒。

  两个原因表现完全一样(都是 "Access is denied"),所以两个都处理:
  先清可写位重试,再给活着的进程一个**有上限**的等待窗口(10 × 300ms)。
  报错现在会指出卡在哪个文件 —— 光一句 "Access is denied" 没法处理。

  这个诊断当场就派上用场了:它点名的是
  `bin\Hostx64\x64\Microsoft.VisualStudio.Telemetry.dll` —— 既不是只读位
  也不是 mspdbsrv,而是 cl.exe 拉起的后台遥测进程 `vctip.exe` 占着它。
  **占用者不是 mcpp 能删掉的东西**,真正的修复在 payload 那边
  (openxlings/xim-pkgindex#637 不再安装 vctip.exe);这边留下的是通用兜底
  和那句能读懂的报错。

  报错同时会说清楚:**失败的 remove 不是空操作** —— `remove_all` 会先删掉
  能删的,所以剩下的是一个有洞的工具链,得重来一次而不是接着用。

  修完 vctip 之后占用者换成了 `mspdbcore.dll` —— `/Zi` 构建拉起的
  **mspdbsrv.exe**,它构建完还活几十秒,而且就住在正要被删的 payload 里。
  等它不现实(等多久都是猜),所以改成**挪走**。

  第一版挪错了东西:去重命名 payload **目录**。Windows 允许重命名一个
  **打开着的文件**(更新器就是这么替换运行中的 .exe),但**不允许**重命名
  一个**含有**打开文件的目录 —— CI 当场否掉了这个前提。

  正确的形状是反过来的:把**文件**逐个挪到旁边的 `.trash-*`,再删掉此时
  只剩目录的那棵树。要是某个文件连挪都挪不动,就把 `.trash-*` 清掉、整体报失败
  —— 挪了一半的 payload 比原封不动更糟。

  最后一层:文件都挪走了,**空目录骨架**仍可能删不掉(sharing violation ——
  某个进程把它当工作目录,mspdbsrv 正是在 payload 里被拉起来的)。判据因此定为
  **「没有文件残留 = 已卸载」**:一个没有文件的工具链就是没装,这正是 `remove`
  承诺的事;报失败等于报了相反的事实。骨架在下一条生命周期命令里清扫。

  顺带修掉对称的那半句谎:`toolchain default` 原来只查目录**存在**,
  会把骨架当成装好的工具链交给构建。现在它问 `payload_frontend` 要一个
  **能解析出来的编译器** —— 和 `installed()`、`find_windows_sdk()` 同一条规则:
  **装好了 = 能用,不是"在那儿"**。

- **半装的 Windows SDK 被当成装好的,链接到最后才炸。**

  `find_windows_sdk()` 认一个根的条件是 `Include\<v>\ucrt\corecrt.h`
  存在 —— 只看头文件。而 SDK 是头文件**和**导入库两半。

  托管的 `xim:windows-sdk` payload 少了带 `kernel32.lib` 的那个 MSI 时,
  这个根照样"找到了",而且因为版本号更高,**排在机器自己那套完整 SDK 前面**。
  于是每个 TU 都编过了,一直到最后一步:

      LINK : fatal error LNK1104: cannot open file 'kernel32.lib'

  日志里没有任何一行提到 SDK。

  现在两半都要:`Include\<v>\ucrt\corecrt.h` 和
  `Lib\<v>\um\<arch>\kernel32.lib`。半装的根被跳过,搜索落到下一个,
  本来就能用的构建就能用了 —— 和 `has_usable_msvc()` 坚持"两半都要"是同一条
  理由,只是这次轮到 SDK 自己。

- **装好的 msvc toolset 在 `mcpp doctor` 里看不见,而 `toolchain list` 看得见。**

  doctor 还在用 #436 修掉的那个写法 —— `toolchain_frontend(<root>/bin, ...)`。
  cl.exe 在 `VC/Tools/MSVC/<ver>/bin/Host<h>/<arch>/`,深四层,`bin/` 下什么都没有
  → `continue` → 整个 toolset 被丢掉。#436 把 list 换成了 `payload_frontend`,
  doctor 没跟着换,于是**同一台机器上两个命令互相矛盾**,而且都"成功"。

  这是同一条布局规则的**第四份拷贝**。

- **`has_usable_msvc()` 把"这台机器有 VS"当成了"这里能用 MSVC"。**

  它只探测机器,却门控三处对**受管 toolset 同样适用**的决策(首次运行是否转向
  mingw、离线文案、MSVC ABI 修复门)。于是一台钉了 `msvc@14.44.35207`、
  没装 Visual Studio 的机器,判据回答 `false` —— 工具链明明就在 payload 里躺着,
  却被转去 mingw。

  新增 `msvc_available_here(pkgsDir)`:两条来源都算。原来那个保留,
  它回答的是另一个问题。

- **默认的 `/MD` 构建在只有受管 toolset 的干净 Windows 上跑不起来。**

  产物链 `vcruntime140.dll` / `msvcp140.dll`,这两个**不是** Windows 自带的
  (自带的是 `ucrtbase.dll`)。而全仓库搜不到一处 `Redist` / `vcruntime140` /
  `msvcp140` —— 我们把 `CRT.Redist.X64.base.vsix` 下载下来,一个字节都没用。

  CI 看不到,因为 runner 上装着 Visual Studio。

  新增 `vc_redist_dir()`,把 toolset 自带的那份 CRT 放进 `linkRuntimeDirs`
  —— Windows 上它就是 PATH,和 gcc 把私有 libstdc++ 放进 `LD_LIBRARY_PATH`
  是同一件事。5 个测试:能从编译器路径单独找到、**redist 版本号不等于 tools
  版本号**(14.44.35112 vs 14.44.35207,推导会找不到)、取最新、
  **`debug_nonredist` 永不返回**(不可再分发)、没有 redist 不算错误。

## [2026.8.16.2] — 2026-08-16

### 修复

- **装好的 msvc toolset 在 `mcpp toolchain list` 里不出现。**

  枚举问的是 `toolchain_frontend(root / "bin", pkg)`,而 cl.exe 在
  `VC/Tools/MSVC/<ver>/bin/Host<h>/<arch>/` —— 深四层。拿不到就 `continue`,
  于是每一个 msvc payload 都装得好好的、然后**看不见**。

  这个布局有三个地方需要知道:安装知道、构建知道、列表不知道 ——
  一条规则被内联抄了第三份时的典型结果。三者现在共用
  `payload_frontend(payloadRoot, pkg, family)`。

  `2026.8.16.1` 带着这条(tag 打在修复之前),其余部分不受影响 ——
  install / build / default / remove 都是好的,只有 list 少一行。

## [2026.8.16.1] — 2026-08-16

### 工具链

- **MSVC 不再是「唯一版本无法声明」的工具链。**

  gcc / llvm 由 mcpp 自己安装、按声明解析;MSVC 是体系里唯一的例外——**每一个**
  msvc spec 都是系统 spec,manifest 写了版本也会被丢掉。后果不是不够优雅,是
  **同一份源码在两台机器上会被不同的编译器编译,而且不报错**。

  xrgui#3 实测:同一轮 CI 里 mcpp 用 14.51、xmake 用 14.52,直到 14.51 触发
  ICE 才暴露。导出完整 vcvars 环境**无效**,最后只能在 CI 里把 `vswhere.exe`
  挪开,逼 mcpp 落到 `VSINSTALLDIR` 那一步。

  现在由 **spec 的版本轴**决定来源,两条来源并存:

  | spec | 来源 | 用哪个编译器 |
  |---|---|---|
  | `msvc@system`(或裸 `msvc`) | 机器自己的 Visual Studio | 这台机器上装的那个 |
  | `msvc@<toolset>`(如 `msvc@14.44.35207`) | mcpp 安装的 xlings payload | **声明的那个,每台机器都是** |

  `msvc@<toolset>` 与 `gcc@16.1.0` 在每个方面都同构:多版本共存、
  `toolchain remove msvc@<toolset>` 可卸载、manifest 里写了就自动安装。
  payload 自带编译器、STL,并通过 `xim:windows-sdk` 依赖带上 ucrt/um 头与库,
  机器上**什么都不必预装**。

  实现上,「获取」与「解析」被拆成两条正交的轴:获取与 gcc 共用一条
  (xim 安装),解析与 `msvc@system` 共用一条(`installation_from_tools_dir`)。
  所以受管 toolset 不是第二条代码路径,也就不会长出自己的 bug。

- **破坏性变更:`msvc@19.44` 不再是 pin-verify。**

  它过去表示「用系统 MSVC,并校验 banner 前缀」——而且只有
  `mcpp toolchain default` 会校验,**构建路径完全忽略它**。版本轴现在到处都表示
  toolset。写成 `19.x` 时,mcpp 会用这台机器自己的 cl 版本说清楚,并给出两个
  替代写法(`msvc@system` 或该机器实际的 toolset 版本)。

- **`VSINSTALLDIR` 现在优先于 vswhere 探测。**

  vswhere 在几乎每台开发机上都能返回点什么,于是 `VSINSTALLDIR` 事实上不可达:
  一次已经导出了完整 vcvars 环境的构建,仍然用 vswhere 排第一的那个编译器。
  **猜测不该压过答案。** 顺带给 vswhere 加了 `-prerelease`——没有它,只装了
  Insiders 的机器会被报告成「没有 MSVC」,而磁盘上明明有一个可用的 cl.exe。

  `VS*COMNTOOLS` 仍排在 vswhere **之后**:那是机器全局的残留(2017 的
  `VS150COMNTOOLS` 不该压过当前安装),而 `VSINSTALLDIR` 是有人为这个 shell
  设的。

- **Windows SDK 不再只认两个写死的绝对路径。**

  顺序改为:`WindowsSdkDir`(+ `WindowsSdkVersion`,vcvars 本来就导出这两个)
  → 受管 toolset 在 mcpp 自己 store 里的 `xim:windows-sdk` payload
  → 原来的绝对路径(降为回退)。

  第二条不需要任何配置:**编译器自己的路径就说明了它来自哪个 store**,
  SDK 是它在那里的邻居。所以 mcpp 里没有任何地方写死 SDK 版本。

### 接口一致性

- **`cxx_runtime = "self-contained"` 在 MSVC 上真的生效了。**

  过去两个旋钮只有一个管用:`linkage = "static"` **确实发** `/MT`,而
  `cxx_runtime = "self-contained"` 报「未实现」——对着同一个物理开关。
  两处注释也互相矛盾(`flags.cppm:605` 说发了 `/MT`,`distribution.cppm:202`
  说「根本没有 /MT」)。

  在 MSVC ABI 上这两条不是可以二选一的旋钮:`/MT` 把 C 运行时和 C++ 运行时
  从同一个库里链进来,**它们本来就是一个开关**。现在两种写法都选中它,由
  `msvc_wants_static_crt()` 统一推导——项目的 TU 与 std 模块问的是同一个函数,
  不再各写各的表达式(#422 正是这样分叉的)。

  默认仍是 `/MD`:判据取的是**manifest 里写下的字面值**,不是解析后的
  contract——后者对多数 role 默认就是 self-contained,拿它做判据会把每一个
  Windows 构建都翻成 `/MT`。

  MSVC 的 CRT 模型是**整个项目**的属性(一个项目只编一份 std 模块,cl 把
  `_MSVC_MT`/`_MSVC_MD` 烤进去),所以按 role 覆盖会被明确拒绝并说明原因,
  而不是在 ucrt 头文件里炸出 C5050/C2375。

### 测试

- msvc 的发现逻辑第一次可以在 Windows 之外测试:`installation_at()` 接受目录
  而不是去探测机器,`find_windows_sdk()` 接受 root 列表。6 个新单测在 Linux CI
  上跑真实的 fixture 目录树,包括「两个 toolset 都在,要老的那个」这条——
  「取最新」的实现会在这里失败。
- 新增 e2e `239_msvc_managed_toolset.sh`。它的每一条断言都写成
  **系统编译器来应答就会失败**:cl.exe 必须在 mcpp 的 store 里、toolset 目录
  必须是 spec 声明的那个、同一台机器上换回 `msvc@system` 必须仍然解析到系统
  的 cl(两条来源互不污染)。

## [2026.8.13.1] — 2026-08-13

### 性能

- **「接口没变就不级联重编」的机制从设计之日起从未生效过 —— 现已修复。**

  `cxx_module` 规则会保留上一份 BMI、重编、然后在内容相同时把旧文件换回去,让
  ninja 的 `restat` 判定输出未变、从而**不重建导入者**。这套机制 2026-05-12 就设计
  并实现了,判据是 `cmp -s`。

  但 GCC 把 wall-clock **写进了 BMI 的内容**:

  ```
  buildtime: 2026/08/12 02:25:01 UTC
  localtime: 2026/08/12 02:25:01 UTC
  ```

  同一份源码相隔一秒的两次编译,BMI 差**恰好 4 个字节** —— `cmp` 于是永远报「变了」,
  这条快路径**一次都没有走通过**。当年的设计说明只预见到 GCC 会重写文件(mtime 抖动)
  并据此开出内容比较的药方,没有预见到时间戳本身就是内容,所以药方按原样写出来就不
  可能生效。

  新增 `mcpp bmi-equal`(内部子命令,由 ninja 规则调用),比较时掩掉这两个字段。
  刻意**不用 `SOURCE_DATE_EPOCH`**:那会把整个编译的 epoch 钉死,从而改变**用户代码**里
  `__DATE__` / `__TIME__` 的展开结果;掩码只改变 mcpp 认为「什么算相等」,别的什么都不动。

  构造上保守:找不到预期字段、或两份文件对字段位置的判断不一致时,回落为严格比较 ——
  它可以把等价的 BMI 判成不同,但**绝不会**把不同的 BMI 判成相同。

  实测(用 `bench/` 套件测 mcpp 构建 mcpp 自身,touch 一个被 46 个模块导入、**内容未变**
  的文件):

  | 场景 | 2026.8.11.3 | 2026.8.12.1 |
  |---|---|---|
  | `noop` | 0.27s | 0.19s |
  | **`touch-hub`** | **73.99s** | **0.45s** |

  ~164×。正确性由单测从**两侧**钉死:只测「等价的判相等」会放过一个恒返回 true 的实现,
  而那比原缺陷更糟 —— 它会静默吞掉所有真实的级联。

### 新增

- **`bench/` —— 构建引擎基准套件(顶层目录,用 mcpp 自己写)。**

  起因是一次实测:mcpp 的自举构建**不是吞吐瓶颈,是延迟瓶颈** —— 关键路径 = 100%
  墙钟,后 55% 的时间里 32 个硬件线程上只有 1 个编译进程在跑;而这条关键路径上
  **77% 的时间在生产没有任何下游需要的 `.o`**(BMI 在编译进度 22.8% 处就原子落盘
  了)。同样的病理在 xlings(110 模块、独立作者)上完全复现,说明这是
  「C++23 命名模块 + GCC 单阶段 + 边完成即释放」的结构性结果,不是某一家的实现问题。

  详见 `.agents/docs/2026-08-12-modular-build-performance-deep-analysis.md`。

  上一轮用的是一次性 bash + hyperfine 脚本,有四个致命缺陷:只支持两个引擎、
  **Windows 上根本跑不了**、被测对象只有 mcpp 自己、结果格式随手加字段。新套件:

  - **跨平台**:C++23 写成、由 mcpp 构建,三平台同一套逻辑。平台差异按 xlings
    `src/platform/*.cppm` 的约定拆成**模块分区 + 整文件宏控** —— 非目标平台不导出
    任何符号,同名定义全局只有一份,编译期自动选中。`#if defined(_WIN32)` 只出现在
    两个分区里,runner / engines / protocol / fixture 全部零平台条件。
  - **协议先行**:`bench.protocol` 带 `protocol_version`,并把三条不变量写进类型 ——
    失败不得伪装成数据(非 ok 的格**没有** timing 字段,而不是 0)、跳过必须带原因
    (`unavailable` ≠ `failed`)、结果与宿主同生共死(含**异构 CPU 标记**:13900K 的
    32 线程不能当 32 个同构核读)。
  - **加一个引擎 = 加一个文件**:`bench.engines.Engine` + `registry.cppm` 一行。
    已接入 mcpp / mcpp-opt / cmake / xmake / meson / bazel。
  - **同一工程三种形态**:`headers` / `modules` / `modules-impl`,由生成器产出而非
    手写 —— 手写两份「等价」代码几乎必然在某处不等价,而那正是被测量的东西。
  - **`--analyze`**:同一个二进制还能剖析任意 ninja 构建目录(工作量 / makespan /
    关键路径 / 并发曲线),固化了五个会**反转结论**的解析陷阱。

  CI:`.github/workflows/bench.yml`,**仅手动触发**、覆盖 linux/macOS/windows、
  **不设性能阈值**(宿主方差远大于多数真实回归,把噪声变成红叉只会让人忽略它)。

### 说明

本版本不改变 mcpp 的构建行为;`bench/` 是独立工程,`mcpp build` 不受影响。
分析报告给出的优化方案(BMI 落盘即释放、BMI 时间戳归一、实现移出接口单元)
按收益/风险排序记录在文档中,尚未实施。

## [2026.8.11.3] — 2026-08-11

### 修复

- **回归:产物加载的库不是它链接的那一份 —— `$ORIGIN` 被 SubOS 库视图遮蔽。**

  `2026.8.11.2`(PR #413)首次把 SubOS 库视图(farm)写进产物的 `DT_RPATH`,但它
  落在 **`$ORIGIN` 之前**。于是 imgui/GLFW 应用链接的是 mcpp 从 `compat.x11` 源码
  构建、部署到产物目录的 `libX11.so`,运行期加载的却是 farm 里 xlings 装的
  `xim:libX11` —— **链接期用 A,运行期加载 B**,程序在 main 之前就死:

  ```
  undefined symbol: _ZNKSt13runtime_error4whatEv
  ```

  真因不是「放错了位置」,而是**一条链接命令行的顺序由两个互不知情的生产者用
  `+=` 决定**:`flags.cppm` 把 farm 拼进全局 ldflags(并注释「so it is LAST」),
  `plan.cppm` 把 `$ORIGIN` 拼进 per-unit,而每条链接规则渲染的是
  `$ldflags $unit_ldflags`。三处各自都对,合起来是错的。

  新增 `mcpp.build.link_line`:把 per-unit 尾部声明成**具名槽位**,相对顺序写在
  类型里、由单测钉死。新增一个生产者必须先选一个槽 —— 而"选"正是"在产物自己的
  目录之前还是之后"这个问题被提出来的地方。

- **共享库不再把自己的 C++ 运行时导出给别人(ELF)。**

  `SharedLibrary` 此前与可执行文件共用 `Distributable` 角色,于是拿到同一份
  self-contained 契约:`-static-libstdc++`。在 ELF 上这不是"私有一份" —— 只有一个
  全局符号命名空间,共享对象会导出它定义的每一个全局符号。一个**纯 C** 的 compat 包
  因此导出了 777 个 GLOBAL 标准库符号(`libXau.so`:39KB 的 Xau + 9.5MB 的 libstdc++)。

  可执行文件链接时 `-lX11` 排在驱动的 `-lstdc++` 之前,ld 就用它满足了
  `std::runtime_error::what()`,归档成员从不拉入 —— **可执行文件的
  `-static-libstdc++` 变成空操作,它的 C++ 运行时事实上是那个 `.so`**。上一条的
  库替换之所以致命,根源在这里。

  共享库默认契约改为**按目标格式分档**:ELF `toolchain-coupled`,
  Mach-O / PE 维持 `self-contained`(两者都没有这个危害 —— Mach-O 的机制本就是
  `-load_hidden`,PE 没有全局命名空间)。显式 `cxx_runtime = { shared = "…" }`
  仍可选回自包含,此时自动补 `-Wl,--exclude-libs`,让内嵌的运行时留在动态符号表之外。

  实测(helloegui,imgui + GLFW + X11):`libXau.so` 9.5MB → 39KB,
  `libX11.so` 导出 std 符号 2931 → 0,GUI 正常启动。

### 内部

- `dist::default_contract` 从**没有任何生产调用方**变成唯一真源:角色→契约的策略
  此前在 `flags.cppm` 被第二次推导,而这正是 `distribution.cppm` 开篇声讨的那类债
  (「used to be derived independently in five places」)换个位置复发。

- e2e 219 的断言由「farm 是最后一个**绝对路径**条目」收紧为「**字面**最后一项」,
  并补一条**行为**不变量(`LD_DEBUG=libs` 实测同名 SONAME 解析到 `$ORIGIN`)。
  旧断言把 `$ORIGIN` 过滤掉了,对坏顺序与好顺序给出同一个结论 —— 它在一个 farm
  并非最后的二进制上报告「farm is last」。测试工程也从 `int main()` 换成消费依赖
  共享库,否则它连 `$ORIGIN` 都不产生,整条断言链是空转的。

## [2026.8.11.2] — 2026-08-11

### 修复

- **回归:SubOS 没有自我描述时,`mcpp build` / `mcpp test` 直接失败
  ([xlings#543](https://github.com/openxlings/xlings/issues/543))。**

  Windows 上 xlings 不写 `subos_info` 块,而 mcpp 把「缺声明」当成了错误,于是
  **每一次构建都停在一条讲 GL 驱动的消息上** —— 在一台没有 ELF、没有 `PT_INTERP`、
  没有私有 libc 的机器上。`2026.8.10.2` 引入(PR #400),`2026.8.8.4` 正常。

  判据改为:**矛盾报错,缺席降级。** 点名的 SubOS 不存在仍是硬错误(该请求无法被
  满足);SubOS 存在但没描述自己则记 `declared=false` + 一条必被打印的 note,
  runtime 规则报 `inconclusive` 而不是给出判决,构建继续。

  同一位置还有第二颗雷:schema 检查是 `!=`,而它的**读取器**明写着「更高的 schema
  照读」。xlings 写出 schema 2 的那天,全平台所有构建会同时停摆。已改为上限语义 ——
  **发布数据不得使读它的程序失效**。

- **图形/系统库链得上却跑不起来:运行期搜索路径补上 SubOS 库视图。**

  mcpp 在编译与链接两条线上都发 `--sysroot=<subos>`,所以 `-lGL` 零 flag 就解析得到;
  但运行期的搜索路径是**另一套独立推导**(只有工具链载荷目录)。结果是
  `mcpp build` rc=0、`./bin/app` 报 `libGL.so.1: cannot open shared object file`。

  ```
  $ readelf -d bin/app | grep RPATH
  before:  [<store>/glibc/2.39/lib64 : <store>/gcc/16.1.0/lib64]
  after:   [<store>/glibc/2.39/lib64 : <store>/gcc/16.1.0/lib64 : <subos>/lib]
  ```

  新增 `mcpp.platform.runtime_search` 契约模块:一条搜索目录有**来源**
  (`payload` / `package` / `subos_farm` / `host_default`)、**次序**与**是否机器本地**。
  **次序 = 不可变性递减,farm 在最后** —— 载荷目录装一次不再动,`<subos>/lib` 每次
  `xlings install` 都重写;载荷在前,`libc`/`libstdc++` 永远从被 pin 的载荷解析。
  交叉目标与非 ELF 格式不发 farm。

- **`validation: pass` 曾对一个跑不起来的产物成立。**

  闭包解析在搜完 rpath 后**回落到宿主默认目录**,而宿主通常自带 `libGL.so.1` ⇒
  模型认为解析到了。但产物跑在**私有加载器**下,它的默认路径里没有宿主目录。
  现在宿主默认目录只在**非 hermetic** binding 下参与;hermetic 产物上一个谁都提供
  不了的 `DT_NEEDED` 是**可证的**失败(新判决 `unresolvable`),会让构建变红并指名。

  实测佐证(`LD_DEBUG=libs`):私有加载器的内建默认路径是 glibc 载荷**自己的构建期
  前缀**(`…/fromsource-x-glibc/2.39/lib`),这台机器上根本不存在;`/usr/lib` **从不**
  被查。因此 e2e `206` 里那条「安全的宿主 DSO 对照」此前报 `pass` 也是假绿 —— 它
  刻意不运行产物,而产物其实 127。已改为断言 `inconclusive` 并说明原因。

  **`[build] allow_host_libs` 同时退出两个阶段。** 它本就关掉链接期 hermeticity 检查;
  既然用户已声明「我有意伸到沙箱外」,mcpp 就不能再断言产物起不来(他们可能用
  `LD_LIBRARY_PATH` 跑,或装在私有加载器会看的地方)。⇒ 该档下未解析的 `NEEDED`
  报 `inconclusive` 并指名,而不是变红。一条声明,一个含义。

  另两处精度修正(CI 抓到的):`unresolved` 此前混装三种东西 ——「找不到的 SONAME」
  「读不了的对象」「512 上限」。只有第一种可证,故拆出 `unresolvedSonames`;
  且**产物的格式由产物决定,不由 binding 决定** —— Linux→Windows 交叉构建拿的是宿主
  binding(hermetic),产物却是 PE,「不是 ELF」落进 `unresolved` 后被判成「缺库」,
  让 `crosswin.exe` 构建失败。

### 变更

- xlings 强相关模块归入 `src/platform/xlings/`:`mcpp.platform.xlings`、
  `mcpp.platform.xlings.subos_info`、`mcpp.platform.xlings.runtime_selection`
  (命名空间不变)。`RuntimeBinding` 与 `runtime_search` 留在 `src/platform/` ——
  它们是 provider 中立的契约类型,不是 xlings 专属。
- `resolution.json` 的 `runtime.search` 增加 `closure` 数组(路径 + origin +
  machine_local,**保序**);`mcpp why runtime` 按加载器次序打印它。
- mcpp 为自己启动的每个进程声明 `XLINGS_SUBOS_LD_PATHS=0` —— xlings 链接器包装器
  路径注入的退出声明([xlings#540](https://github.com/openxlings/xlings/issues/540))。
  今天是无操作;它落地后 mcpp 的 DT_RPATH 仍只含 mcpp 自己决定的内容。
  **不读 `$XLINGS_SUBOS_LIB`**:实测它指向当前 shell 的 subos,而 mcpp 有自己的
  registry home,两者通常由**不同物理 glibc 载荷**支撑。
- 内带 xlings pin → `2026.8.11.2`。

## [2026.8.11.1] — 2026-08-11

### 新增

- **`[build] module_extensions` —— 哪些扩展名是模块接口,由工程声明。**

  ```toml
  [build]
  module_extensions = [".ixx", ".ccm"]
  ```

  追加到内置的 `.cppm`。声明一个扩展名会**同时**做三件事:默认 sources glob 跟着
  变宽(文件才能被**找到**)、这些单元走**模块**规则(产 BMI、`.o` 无条件进链接)、
  新鲜度快路径**扫描**它们(加 `import` 会让构建图作废)。一个键而不是三处配置。

  任何扩展名都接受,唯独拒绝已代表其他角色的(`.cpp` `.c` `.h` `.S` …)——
  manifest **错误**而非警告,因为宣称 `.c` 是模块接口会把 C 文件送进 C++ 模块规则,
  最终失败在一个既不提文件也不提这个键的地方。

  `.ccm`/`.cxxm`/`.ixx` **不进内置默认**。进了的话默认 glob 会跟着变宽,
  于是 `src/` 下躺着 vendored MSVC-only `.ixx` 的**已发布包会在一次 mcpp 升级后
  突然开始编译它** —— 而包作者改不了已经发出去的 tarball。

- **`[build] build_program_timeout` —— `build.mcpp` 的运行上限可配置。**

  优先级 `MCPP_BUILD_PROGRAM_TIMEOUT` > **该包自己的** manifest > 内置 600s,
  与 `macos_deployment_target` 同构。超时报错**点名要改的那份 `mcpp.toml`** ——
  依赖超时时改自己的那份不会有任何效果,这正是 [#410](https://github.com/mcpp-community/mcpp/issues/410)
  从外面看到的样子。不写这个键与写 `0` 不是一回事:不写=用默认上限,`0`=不设上限。

- **`mcpp self doctor` 报告构建策略。** 生效的模块接口扩展名表、生效的超时值
  **及其来源**、以及本平台的 deadline 是否**真的**强制执行。
  另外 `module_extensions` 里零命中的条目会告警 —— 否则打字错误(`.ixxx`)与
  「这个工程还没有」无法区分。

### 修复

- **超时上限在 Windows 上从来就是空操作。** `capture_exec_deadline` 只在 POSIX
  生效,其余平台直接回落到无界启动器 —— 于是 `mcpp test --timeout`、
  `--build-timeout`、以及这个新键在 Windows 上**设了等于没设**。现在两侧各有实现:
  Windows 把子进程放进 **Job 对象**并在到期时关闭它,杀掉的是**整棵进程树**而不只是
  直接子进程(否则一个还攥着捕获管道的孙进程会让杀掉之后的读取一直挂住)。

- **`.mm`(Objective-C++)的对象编了但永远不进链接** —— `is_implementation_source`
  的清单漏了它。

- **stage 一个含汇编的依赖会静默丢掉那些源文件** —— 兜底 glob 漏了全部三种汇编扩展名。

### 架构

- **「扩展名 → 角色」此前在 9 个文件 20 处推导,分成 8 份互不一致的清单**
  (三份「什么算实现单元」、四份「什么算源文件」)。
  [#272](https://github.com/mcpp-community/mcpp/pull/272) 修了链接侧,却漏了
  `pick_rule` —— 边上**声明**了 BMI 产物(那行读 `providesModule`),命令行却丢了
  `-fmodule-output=`。

  收敛的形状不是「大家都调同一个函数」,而是**分类只发生一次**(文件进图时),
  之后当数据传递(`SourceUnit::kind` → `CompileUnit::kind`)。扫描器手里本来就有
  所属包的 manifest,所以这一步没有新增任何管道。

- **mcpp 现在每次都显式告诉编译器某个单元是模块接口**(`-x c++` / `-x c++-module` /
  `/interface /TP`),而不是去维护「哪个驱动认哪个后缀」。实测(GCC 16.1 / Clang 22.1):
  **Clang 根本不认 `.ixx`** —— 把它当链接输入、警告、**退出码 0 且不产 BMI**;
  而显式旗标在已识别后缀上**幂等**(Clang 的 `.cppm` BMI 逐字节相同)。
  一张会过期、错了还静默的表不该存在。

- `src/platform/` 拆成 `unix/ windows/ linux/ macos/`;`mcpp.platform.process`
  对有界运行**单点 `if constexpr` 分派**,取代此前散落的平台分支。

### 兼容性

- 未配置时**构建图零差分**:同样的文件被编、同样的 BMI、同样的对象进链接、
  同样的指纹目录。
- `module_extensions` **进**指纹(它改图的形态);`build_program_timeout` **不进**
  (它不改任何一条边 —— 进了会让「抬高超时」重建全世界)。
- 旧版 mcpp 遇到 `module_extensions` 会警告+忽略,然后把那些文件当普通翻译单元
  编译 —— **错误的构建**而不是干净的失败。发布用了这个键的包必须声明 mcpp 版本下限
  (见 `docs/11-publishing-a-library.md`)。

## [2026.8.10.3] — 2026-08-10

### 修复

- **宿主能力清单从「解析后的图」取,不再从根 manifest 取。** `2026.8.10.2` 引入的
  「自带 libc 的档拒绝宿主能力」只在**根工程自己声明**能力时生效 —— 而几乎没有应用
  会自己声明 `capability:opengl.glx.driver`,它依赖某个声明了的包(glfw / SDL 封装 /
  GL runtime),resolver 会给每条需求盖上请求者身份。读根 manifest 回答的是
  「作者写没写」(几乎总是没写),而该问的是「解析出来的图需不需要」。

  实测:一个真实 imgui 工程的 `mcpp why runtime` 列着
  `capability:opengl.glx.driver [run] <- compat.glfw@3.4 (required)`,
  而 `mcpp pack --mode self-contained` **照打不误**。修复后它正确拒绝,并列出
  `abi:glibc, opengl.glx.driver, x11.display` 三条;`--mode vendored` 正常打包
  并把三条写进 `HOST-REQUIREMENTS`。

  同一处也修好了 `mcpp pack` 的 `HOST-REQUIREMENTS`:此前对真实工程是空的
  (空文件会被读成「什么都不需要」,而它现在根本不写空文件)。

  **为什么原来的测试没抓到:它的 fixture 在根工程声明了能力 —— 恰恰是真实工程
  唯一不具备的形态。** `216` 已改成依赖声明、消费方什么都不声明,并加了一条
  前置断言:那条需求必须先出现在 `mcpp why runtime` 里,否则测试等于什么都没验。

## [2026.8.10.2] — 2026-08-10

图形栈闭合与分发档位。完整设计与实施计划见
`.agents/docs/2026-08-10-graphics-closure-and-distribution-tiers-design.md` 与
`.agents/docs/2026-08-10-graphics-closure-implementation-plan.md`。

### 修复

- **依赖 BMI 缓存命中时,被恢复的包传递依赖的 `std` 没进构建图([#405])。**
  消费方自己不 `import std` 时,`gcm.cache/std.gcm` 的 stage 边没有任何消费者,
  ninja 从不执行它,于是被恢复的 BMI 报 `No such file or directory` /
  `Bad import dependency` —— 一条完全不指向缓存的错误。缓存 **miss** 时依赖在本地编译,
  这个动作把 std 边带进图,所以**第一个构建它的人永远是好的、之后每个人都坏**,
  看起来像升级回归。修法把 std BMI 放进 `_mcpp_staged_cache` 聚合 ——
  那个聚合本来就是为「stage 边丢掉编译边携带的次序」而存在的。
  不动 cache key、不改 entry schema,**现有缓存全部继续有效**。

- **`mcpp build` 会重放 `mcpp test` 留下的构建图([#407])。** 三种模式写同一个
  `build.ninja`(指纹不含 dev-deps 与 test targets),而快路径只比源码 mtime、
  从不校验这张图是哪一种。于是 `build → test → build` 链测试、不链 target、
  还报 `Finished`;改坏一个测试文件会让**普通 `mcpp build` 失败**,而 `src/` 一个字没动。
  修法是让 `build.ninja` 自己声明形态(`# mcpp:graph=normal|test`),快路径校验它即将
  重放的那张图。**这是读取侧不变式**:#387 那半边的写入侧修补被同时删掉了 ——
  写入侧修补要求每一个未来的图重写者都记得调它,而这正是 `mcpp test` 那半边
  在 `--configure-only` 修好之后仍然坏着的原因。

### 新增

- **加载器标签契约(`mcpp.build.loader_contract`)。** 可执行文件必须 **DT_RPATH**,
  共享库保持 **DT_RUNPATH**。DT_RUNPATH 只对携带它的对象**自己发起**的 `dlopen` 生效;
  图形程序到驱动要经三到四层 `dlopen`,而**这些 dlopen 都不是它发起的**,
  是 `libGLX.so.0` / `libEGL.so.1` 代发的 —— 所以标签(不是路径)决定它能不能拿到 GPU。
  同一路径只翻标签,egl / gles2 / egl-surfaceless 从 llvmpipe 变 NVIDIA。
  反过来在**库**上强制 RPATH 有害(传递性会打断 `eglInitialize`),所以这是一分为二、
  不是一起翻。链接期与 `mcpp pack` 的 patchelf 期读**同一条契约**。
- **rule E:标签校验落在产物上,并写进 `resolution.json` 的 `loader_tags`。**
  warn-first,与既有闭包规则同一推进节奏。记录而不只是告警 ——
  一个只在沉默中通过的检查,和一个根本没跑的检查,输出完全相同。
- **`mcpp pack`:产物里不再残留构建机路径。** 此前只有主二进制被重写,
  bundle 进来的每个 `.so` 都保留着链接时的 RUNPATH,而在这个生态里那是一串指向
  **构建机 xlings store** 的绝对路径。「依赖 xlings 生态」是设计选择,
  「依赖这一台机器的这一份 store」是缺陷,而且它在构建它的机器上跑得好好的。
  另外 `patchelf --set-rpath` 默认写 DT_RUNPATH —— 对可执行文件而言是同一个缺陷晚一层。
- **`HOST-REQUIREMENTS`:自包含也有底。** 驱动类库只能来自目标机器
  (与内核模块锁步,且专有栈禁止再分发),所以打包这类程序的诚实产出不是一个悄悄
  少了它的 bundle,而是 bundle **加上一份声明**。带 `discovery` 一列,因为几种发现
  机制互不通用 —— 一种是烙进派发库的搜索路径,另一种是 JSON 里的**绝对**路径,
  「把目录搬过去」只满足其中一个。
- **自带 libc 的档遇到宿主能力硬拒。** `--mode self-contained` 与 `--mode static`
  在存在 run 期能力需求时于 plan 期失败,并指出改用 `--mode vendored`。
  两者坏在同一件事上:那个 `.so` 带着对**宿主 libc** 的要求进来,而进程里没有那份
  (#392 / #401 的两个方向)。此前两档都链得过去、然后运行时崩或静默降级。
- **`[[runtime.requirements]] discovery`。** 声明式,**mcpp 绝不推断** ——
  从能力名推断机制就是把 provider 专属知识写进 mcpp(`test_runtime_contract` 正是
  为此设的门),而且它是 provider 的属性、会脱离 mcpp 变化。未声明报 `unknown`。
- **声明的 runtime artifact 带身份判决。** `resolution.json` 每个 artifact 增加
  `identity`:`ok` / `mismatch` / `missing` / `unverified`。这正是 mcpp **已经**
  对私有 libc 执行的规则(`glibc@2.44` 只解析那一个载荷,陈旧即错误)的推广,
  纯路径事实、跟随符号链接、不需要认识 GL。`mcpp why runtime` 的
  `artifacts: (none declared)` 改为 `(not declared by the environment —
  nothing to verify)`:一个有名无物的 provider 是**未验证**,不是验证通过。

### 变更

- **内带 xlings 升到 `2026.8.10.4`。** 其中 `2026.8.9.2` 的 semver 重写让四段版本可以
  参与范围比较 —— `xim:libglvnd@>=1.7.0.1` 此前解析成 `package not found`,
  这正是 mcpp-index 全量跑里 8 个图形成员全红的原因(不是数据缺陷)。

[#405]: https://github.com/mcpp-community/mcpp/issues/405
[#407]: https://github.com/mcpp-community/mcpp/issues/407

## [2026.8.10.1] — 2026-08-10

包身份、开发运行时与发布链收敛为同一组可验证事实。完整设计与验证记录见
`.agents/docs/2026-08-09-mcpp-template-runtime-graphics-aur-focused-design.md` 与
`.agents/docs/2026-08-09-mcpp-template-runtime-graphics-aur-validation.md`。

### 新增

- **模板 selector 与 `mcpp add` 同源。** `mcpp new --template` 统一为
  `[namespace.]name[@version][:tname]`；省略 namespace 只表示 `mcpplibs`，不再做
  全索引短名搜索。未写 `tname` 时选择唯一显式 default；若只有一个模板且没有
  `default = true`，该单模板自动成为默认。多模板歧义明确失败并提示
  `--list-templates`，不引入 `--variant`。
- **事务化 scaffold。** 包身份、版本、模板、变量与 hook 全部在 sibling 临时目录中
  完成解析/渲染/校验，成功后才提交目标目录；失败不会留下半成品。
- **根项目级 RuntimeBinding。** 未声明 `[xlings].subos` 使用 mcpp 初始化并经 release
  验证的 `McppDefault`；也可在 `mcpp.toml` 选择命名 SubOS。无 CLI/env override，
  workspace root 决定整体环境，member/dependency 的 SubOS 不传递。不同 SubOS/glibc
  contract 进入独立构建指纹，可在同一机器并存。
- **provider-neutral 图形运行时契约。** mcpp-index 描述通用 requirement，xlings/xim
  选择 OpenGL/Vulkan、Mesa/NVIDIA、WSL、ICD/driver provenance；mcpp 只消费已解析的
  RuntimeBinding/LinkIntent、记录 resolution，并做平台通用链接与闭包校验，绝不探测 GPU。
- **不可变 release manifest。** 全平台资产完成后生成 `mcpp-release.json`，逐项重算
  SHA256，并在公开 GitHub inventory 上重放比较；它是下游发布的唯一 desired state。
- **`mcpp-bin` AUR reconciler。** 校验 manifest、双 Linux 资产/sidecar、AUR RPC/git 与
  Arch `vercmp`，先 dry-run exact diff，再以固定 host key 做普通 fast-forward push，
  有界重试并验证 RPC/公开 HEAD/干净 Arch 安装。定时恢复瞬时故障；`mcpp-m`、
  `mcpp-git` 不在自动化作用域。
- **`mcpp build --configure-only`:不编译也能拿到 `compile_commands.json`。** 走的是
  真实 `prepare_build()` 与真实 `BuildPlan`,以 Ninja dry-run 收尾 —— 编译参数只有一条
  推导路径,selector(`-p` / `--workspace` / `--profile` / `--target` / `--features` /
  `--cap` / `--static`)与普通构建同解。CDB 同时覆盖普通源码与 `tests/**/*.cpp`,测试 TU
  带 dev-dependencies 与匹配的 `[build].flags`,所以源码还编不过时 clangd 就已经能索引。
  它**不是只读操作**:`build.mcpp`、缺失依赖/工具链、lock 与构建目录元数据仍可能被写,
  只在可信 workspace 中运行。稳定契约只有退出码和 `compile_commands.json` 两项,
  stdout 仍是面向人的文本。设计见 `.agents/docs/2026-08-08-configure-only-cdb-design.md`。
- **CDB 改为原子发布。** 同目录临时文件 + `rename`/`MoveFileExW(MOVEFILE_REPLACE_EXISTING)`,
  从不先删目标,所以发布失败时磁盘上留下的仍是上一份完整可用的 CDB —— clangd 不会读到
  半截 JSON。符号链接形式的 CDB 替换的是链接目标而非链接本身。内容不变则不写,避免无谓
  重索引。普通 build/test 遇到发布失败只警告并继续,`--configure-only` 则直接失败:
  它唯一的产物就是那个文件。

### 修复

- **私有 glibc 不再泄漏进子进程环境（#401）。** `mcpp run` 曾把私有 glibc 目录放进
  `LD_LIBRARY_PATH`，而该变量会被程序派生的**每一个**进程继承；`/bin/sh` 由**宿主**
  loader 加载（`PT_INTERP` 写死在可执行文件里，任何环境变量都改不了），于是在重定位
  阶段就死于 `undefined symbol: __pointer_chk_guard, version GLIBC_PRIVATE`。
  该目录本来只为「可执行文件 DT_NEEDED 闭包覆盖不到的 dlopen」而存在，而产物的
  RUNPATH 已经覆盖了它（link model 在 `--dynamic-linker` 旁就发了
  `-Wl,-rpath,<glibc>`，改动前后产物 RUNPATH 逐字节相同），所以这条环境项没有收益、
  只有代价。决策收敛在 `mcpp.platform.runtime_env_contract`：私有 libc 是
  **binary 作用域**，不是 environment 作用域。
- RuntimeBinding 不再把 stale 的声明文本误当成实际 payload：有效 SubOS view 可规范化到
  唯一受管 payload 时记录真实身份；旧 view 断链时只解析声明精确指名的 payload，
  仍绝不枚举目录挑版本。
- Linux ELF/glibc 闭包规则的单测只在 Linux 断言相应物理语义；macOS/Windows 原生 CI
  固定验证 typed no-op 边界，不再拿 Linux 结果误判其他平台。

### 迁移

- **省略 namespace 的依赖获得一个版本的过渡期。** 省略 namespace 依然精确表示
  `mcpplibs`，但当精确坐标未命中时，`compat.<name>` 与「不声明 namespace 的上游
  descriptor」两级会再被尝试一次；命中会打印弃用警告、给出可直接粘贴的 manifest
  片段，并把**规范身份**写入 lock/install/cache（歧义拼写只留在用户 manifest 里）。
  `mcpp add <裸名>` 直接把规范点分形式写回 `mcpp.toml`。
  写明的身份（如 `mcpplibs.gtest`）不进入过渡期，未命中即失败；第三方 namespace 仍
  不可被裸名触达。该过渡期在 `2026.9` 移除。
  - 理由：索引里已发布的 `compat.*` 包与既有用户 manifest 全部使用裸名写法。
    「已发布的数据不得让程序失效」与「已发布的程序不得让既有数据失效」是同一条判据，
    两个方向都必须降级而不是变砖。#278 修掉的缺陷是**静默**回退，不是回退本身。

### 其他

- xlings pin 保持在 `2026.8.9.2`，自举 mcpp pin 提升到已发布的 `2026.8.8.4`。
  曾提升到 `2026.8.10.1` 并回退：该版本在**冷 home** 上装不上 `xim:gcc@16.1.0`
  （依赖解析到 glibc 2.44，而 gcc 的 config hook 找不到该 payload），
  同一 workflow 的冷缓存 A/B 已确认，见 openxlings/xlings#524。修复发布后再提升。

## [2026.8.8.4] — 2026-08-08

机器可读输出有契约了。设计与实测见
`.agents/docs/2026-08-08-machine-readable-output-protocol-design.md`,用户文档见
`docs/50-machine-output.md`。

### 新增

- **`--format json`:统一的输出信封(`mcpp.wire`)。** 覆盖 `self env`、`xpkg parse`、
  `cache list`,含 `schemaVersion` / `kind` / `kindVersion` / `effects` / `data` /
  `diagnostics`。信封与 kind 的版本**分开** —— 单一全局版本号会让给 `mcpp.env` 加一个
  字段推高客户端为 `mcpp.xpkg` 读到的版本。

- **`mcpp --protocol-version`。** 回本 build 支持的信封版本、各 kind 版本,以及
  **命令 → 效应**的静态表。它是优化而非地基:在它出现之前的每个 mcpp 上,它自己就是
  未知选项,失败与成功同走 stdout —— 所以客户端的判据只能是**正向识别**(stdout 解析
  得出 `schemaVersion` + `kind`)。这条写进了文档的第一节。

- **效应集合,不是 `destructive` 布尔。** 实测:全新 `MCPP_HOME` 上 `xpkg parse` 与
  `cache list` 什么都不建,`self env` 建 6 项。布尔分不开「mcpp 给自己做初始化」和
  「执行工作区里的代码」,而 IDE 的 untrusted 门只在乎后者。

- **`mcpp self env --format json` 走独立只读路径。** 不调 `load_or_init`:客户端问
  「东西在哪」不该成为把东西放到那儿的原因。全新 home 上返回完整路径 +
  `initialized: false`,创建项数 0(人类路径不变,仍会初始化)。

### 修复

- **CDB 的 `arguments` 带着 shell 引号。** 消费者(clangd)逐字 exec 它,不经 shell,
  于是带引号的 token 不是 flag 而是不存在的文件名。Windows 上每个带路径的 flag 都中招
  (`shell_quote_arg` 的触发集含反斜杠);带空格的路径上更糟 —— token 在引号**内部**
  被切断,一个参数变成两个,其中一个带着永不闭合的开引号。

- **usage 错误不再进 stdout。** 未知选项过去打在 stdout、rc=1、stderr 为空,于是
  `mcpp cache list --format json | jq` 拿到的是人类文本。现在未知选项与不支持的值
  统一 stderr + rc=2,stdout 一字不写。

### 兼容

- **`--json` 永久保留它的 payload,不打 deprecation 警告。** 拼写兼容不等于 payload
  兼容:`cache list --json` 顶层是 `{root, entries}` 且本仓库 e2e 已断言。两种拼写由
  同一来源产出,不会漂移。
- `pack --format tar|dir` 是产物形态而非输出格式,**声明为本协议的例外**。

## [2026.8.8.3] — 2026-08-08

### 修复

- **subos 的 `prepend` 把调用方的值整个丢掉了(#382 顺带发现)。**

  解析出的键值对是**替换**子进程里的变量的(作为 extraEnv 进去),而 `prepend` 只发出
  声明值 —— 对 PATH 形状的变量,丢掉的是用户的整条搜索路径。现在它接在调用方的值
  前面,且对已存在元素幂等(嵌套运行不会让列表增长)。空值不算「用户设过」。

  同一处的 `set` **保持不变**。`set` 与「默认值」是两种意图:有些变量 subos 必须说了
  算 —— 指向它自己 loader 配置的那类,用户 shell 里一个陈旧值就能把环境弄坏。而且
  `envs` 的 op 词汇表是 xlings 的契约,消费方悄悄给一个 op 加第二种含义,会让同一个
  subos 因为「由谁启动」而行为不同。#382 想要的「用户可覆盖的默认值」应由 xlings 新增
  一个 op,mcpp 认它;因为 mcpp 会丢弃未知 op,那个 op 必须两侧同时到位。

### 其他

- xlings pin 提升到 2026.8.8.1。

## [2026.8.8.2] — 2026-08-08

编译器交付的是**能力**,不是配置。设计与实测证据见
`.agents/docs/2026-08-08-payload-version-and-contract-drift-design.md`。

### 修复

- **产物加载哪个 glibc,现在有权威,不再靠目录顺序。**

  payload-first 的构建要链接到某个具体 glibc。旧规则是问目录"那个 glibc"、
  取 `readdir` 的第一项——只装了一个时它永远对,所以从没有东西逼它对。一条带
  `xim:glibc@>=2.38` 的依赖就足以装进第二个:编译侧取了 2.44,而产物的
  interpreter(装机时冻结在 gcc specs 里)仍是 2.39,于是二进制引用
  `GLIBC_2.42` 符号却跑在没有它的运行时上,报错还落在与那条依赖无关的包上。

  现在由 subos 自述的 runtime 作答(`[xlings] subos` 可指定),没有答案就**拒绝**
  走 payload-first,而不是挑一个。该绑定计入工具链指纹(11 字段),两次只在
  runtime 上不同的构建不再共用缓存。旧 subos 回落到工具链自身烙入的值。

- **不再改写 GCC 的 `specs`,产物也不再带别人机器的死路径。**

  旧的 specs 重写用单路径 needle 配双路径 replacement,每个跑过它的 home 都漏下
  一条:一台开发机产出的每个 gcc 产物里都有 **68** 条陈旧 `RUNPATH`,全指向已删除
  的 `mktemp` 目录。改为 `-specs=` 一份逐构建生成的干净文件(`-dumpspecs` 取内建
  `*link:`,去掉 loader/rpath),loader 与 rpath 由 mcpp 显式写在链接行上。逐构建、
  不需写权限,继承来的只读 payload 也能用。e2e `201_gcc_no_specs_pollution.sh`
  断言的是产物而非 specs 文件。

- **落后于 pin 的 vendored xlings 会被替换——但只在替换品确实更新时。**

  `acquire_xlings_binary` 过去见到文件存在就返回,于是一个 home 会永远留着它第一次
  获取的 xlings(实测 2026.8.2.1 对 pin 2026.8.6.3)。`subos_info` 是 2026.8.5.1
  才有的,所以那台机器上 subos 的自述一直被一个太旧的客户端丢弃。修复的第一版直接
  删了重取,结果把 2026.8.2.1 换成了系统的 0.4.51——更旧,且同样没有那个特性;现在
  先给替换品定价再动手。

- **`--sysroot` 的判据从"存在"改为"归属"。** gcc 把
  `--sysroot=<...>/.xlings/subos/default` 当字符串烙进去,而一台机器上有很多同名
  目录,所以那条烙入的路径经常存在、却属于另一个 checkout(实测:mcpp 里的构建解析
  到了无关仓库下的 sysroot)。

### 其他

- `mcpp self doctor` 新增两条检查:vendored xlings 落后于 pin;sysroot 既不属于本
  mcpp home 也不属于当前项目。
- xlings pin 提升到 2026.8.7.1。

## [2026.8.8.1] — 2026-08-07

xlings 作为运行时底座:subos 环境到达程序,以及 self-contained 的
`/proc/self/exe` 陷阱(#352、#375)。设计见
`.agents/docs/2026-08-07-xlings-as-runtime-substrate-design.md`。

### 修复

- **subos 声明的环境变量现在真的到达被运行的程序(#352)。** 之前 mcpp 读的是自己
  想象出来的 `subos_info.envs` 线格式(数组),而 xlings 写的是以 binding 为键的
  对象,于是整条修复是空转的。现在按 xlings 实际写出的格式解析,并用逐字取自真实
  xlings 输出的 fixture 钉住。
- **升级后的 mcpp 会重放升级前的缓存,导致 subos 环境丢失。** 快路径命中时不带
  subos 环境;该缺陷是靠一条"必须走快路径"的自证断言抓到的,而那条断言随即又抓到
  第二个:缓存行写在 `profile=` 之前却在 `cacheMode=` 之后解析。
- **self-contained 打包的 `/proc/self/exe` 陷阱(#375)。** 新增 `MCPP_BUNDLE_DIR`
  契约。

## [2026.8.7.1] — 2026-08-07

两处「模型比生态少一层」。设计与实测证据见 `.agents/docs/2026-08-07-windows-resources-and-version-identity-design.md`。

### 新增

- **`[resources]`:exe 图标与版本信息现在是 `mcpp.toml` 里的一行(#365)。**

  ```toml
  [resources]
  icon = "assets/app.ico"
  ```

  `FILEVERSION` / `ProductName` / `FileDescription` / `CompanyName` / `LegalCopyright` 全部从 `[package]` 取默认值,资源脚本由 mcpp 生成。自写 `.rc` 写 `files = [...]`,mcpp 编译并**跟踪**它。

  **只有 PE 目标消费这一节**;在 Linux/macOS 上它「不适用」——不是降级、不是带警告地跳过:没有消费者,构建逐字节不变,也不说话。所以**不需要(也不能)加 `cfg(windows)` 谓词**。节名不叫 `[windows]` 是因为「图标」作为概念不是 Windows 专有的,将来 macOS `.icns` 扩同一节而不是把这条轴按 OS 切三份。

  **声明了却不存在的文件是硬错误**,这是对 issue 第 3 条请求的**有意偏离**:mcpp 里每个「声明过的输入」都是这个规则(`main = "…"` 必须匹配恰好一个文件、nasm 缺失是硬错误),而「缺失就跳过」会把这个 feature 要消灭的失效模式写成规定行为——一个没有图标、没有版本信息、且什么都没说的正式二进制。不要图标已经可表达:把那一行删掉。

  **这条校验在每个目标上都跑**,「不适用」只停在*编译*那一步。路径存不存在是关于工作树的事实、不是关于目标的事实;按 PE 设门会让 Linux/macOS 的构建与 CI 完全看不见 `icon` 里的拼写错误,只有 Windows job 变红——正是这条硬错误要消灭的「太晚才知道」。

- **`role = "object"`:build.mcpp 的 action 现在能把产物接到链接输入上。** 角色表原本三格接在「编译输入 / 无 / 链接输出」上,缺的正是「链接输入」——一个构建图显然有的接线点。后果不是理论上的:预编译对象只能塞进 `[build].ldflags`,而那是链接命令里的一串字符、不是图里的文件,于是改了图标得到 `ninja: no work to do`。

  可选 `.target("name")` 指定接哪条边;**省略是推荐写法**,它接到本次构建产出的每个镜像——可执行、动态库**与测试二进制**。测试二进制在默认集合里不是顺手加的:它链接的是同一份库代码,排除掉会让 `mcpp build` 通过而 `mcpp test` 在这个 action 本来要提供的那个符号上报 `undefined symbol`;而改成显式点名也不成立——测试链接单元是从 `tests/*.cpp` **发现**出来的,名字不在 `mcpp.toml` 里,写了它的 build.mcpp 在普通 `mcpp build` 下会直接构建失败。**每一个**匹配不到链接单元的名字都是错误,包括写在一个匹配得上的名字旁边的那个(拼错的真实形状)。本次构建里没有任何镜像可接时报 degradation——这条边只能经由链接被达成,没有链接就意味着命令一次都不跑。

### 修复

- **解析出的版本现在是索引里的字面键,不是重新渲染的数字(#363)。** `resolve_semver` 一直把索引的字面版本键读到手里,然后 `return parsed[i].str()` —— 从解析出的数字重造一个地址。渲染器复现不了的东西就变成了不存在的地址:

  | 上游键 | 旧行为 |
  |---|---|
  | `1.92.8-docking` | 截断成 `1.92.8`,与非 docking 那个**塌成同一个可比较版本**(两个不同 tarball) |
  | `25.0.4.7.1`(jdk-corretto,五段) | 截断成 `25.0.4.7` —— **索引里没有这个键** |
  | `pre-v0.0.5`(khistory,唯一的发布) | 静默跳过,然后报「no valid versions in index」——把责任推给一个发布得好好的包 |

  现在字面键与序一起传递,`version_req` 只负责**排序**。连带修的:

  - **预发布按 SemVer 排序**,且范围按 npm/Cargo 规则**看不见预发布**,除非约束自己在同一数值元组上带了预发布。`^1.92.8` 因此确定性地选 `1.92.8`,不再在两个 tarball 之间由一个看不见差别的序做取舍。同一条规则顺带修掉 `^1.2.3` 会漏进 `2.0.0-alpha`。
  - **数值段不再截断在第四段**。真实索引里 `jdk-corretto` 发五段键;截断让 `25.0.4.7.1` 与 `25.0.4.7.2` 比较相等。
  - **别名条目(`{ ref = "…" }`)不再是范围候选**。`jdk-temurin` 的 `["25.0.4"] = { ref = "25.0.4+7" }` 曾与它自己的目标构成一次「平局」。精确寻址不变。
  - **不可排序的键**(`b10069`、`latest`、`pre-v0.0.5`)成为一等公民的一类:只参与精确匹配,范围约束下报**指名的**错误并给出可粘贴的 pin 行。
  - **真平局硬错**。只差 build metadata 的两个键(`1.0.0+a` / `1.0.0+b`)是两个 tarball、两个 sha256,序说不出该要哪个;旧行为按描述符里的行序取第一个,意味着索引的一次排版调整会改变构建出来的东西。

- **mcpp.lock 记录解析结果,并覆盖传递依赖。** 它记的一直是**约束本身**(`version = "^1.92.8"`),而一个记录范围的 lock 不锁定任何东西;`Compiling compat.imgui v^1.92.8` 这行也一样。两者读的都是 `m->dependencies`(未解析的输入、且只有直接依赖),而解析结果 `ResolvedRecord` **早就覆盖整张图**——修法是把两个消费者都指过去,而不是补第三处回写。

  lock 头部现在自己声明**它还不 pin 后续构建**(index 依赖仍每次从约束重新解析)。一个记着真实版本却不生效的文件,比一个明显记着范围的文件更容易被误当权威。

  **dev-dependencies 不进 lock。** 解析结果覆盖整张图,而 `mcpp test` 解析 dev-deps、`mcpp build` 不解析——照单全收会让一个进 VCS 的文件取决于「上一条命令是什么」,build/test/build 写出三个不同的文件。判据:**lock 是 manifest 的函数,不是命令的函数**。头部注释也写了这一条。

- **`[resources]` 在 MSVC 下找不到 `rc.exe`。** 工具链 PATH 覆盖按 `find_first_of(";:")` 切分,而 Windows 路径的**盘符冒号**就在下标 1——`C:\Windows Kits\…` 被切成 `C` 加一段「当前盘相对路径」,同盘时侥幸命中、跨盘必然找不到。而这条 PATH 遍历正是 msvc 下的**主路径**(`rc.exe` 属于 Windows SDK,从不在 `cl.exe` 旁边)。两个调用点各自推导同一条规则、且已经彼此不一致,现在收敛成一个 `split_env_list`。

- **`.rc` 现在能穿过工程级 fast path。** `sources_newer_than` 只扫 `src/**/*` 的 C++ 扩展名,一次只改资源脚本的构建因此报 `Finished dev in 0.15s` —— 而 `.rc` 的 implicit input 集合来自扫描它、扫描发生在 prepare,所以往脚本里新加一行 `#include "ids.h"` 那个头文件永远不会被跟踪。与 `build.mcpp`、glob 输入(#359)是同一类:**mtime 扫描看不见,但改了它图就该长得不一样**。只扫 `files`——`icon` 与 `extra-inputs` 已经是 ninja 的 implicit input。

### 其他

- 版本号 2026.8.6.3 → **2026.8.7.1**。
- **行为变化(生态可见)**:`cc-connect` 这类「稳定版 + 预发布版」并存的包,`^1.3` 从 `1.3.3-beta.1` 改为解析到 `1.3.2`;`jdk-corretto`/`jdk-temurin` 这类带别名的包,范围解析改为选中真条目(`25.0.4.7.1` 而非别名 `25.0.4`),store 目录名随之变化。
- **诊断口径**:`resources/versioninfo`(版本资源 Windows 读不到)与 `resources/no-image`(声明了却没有任何镜像可嵌)由 warning 改为 **degradation** —— 它们的 impact 正是本批要消灭的静默失效,`--strict` 必须看得见;`role = "object"` 无消费者新增 `action/no-target`,同口径。
- README 的包索引链接由仓库地址改为 <https://mcpplibs.github.io/mcpp-index/>。

## [2026.8.5.4] — 2026-08-06

命令长度这一族缺陷的**第七次**,这次不再补洞。架构分析见 `.agents/docs/2026-08-06-command-length-architecture.md`。

### 修复

- **windows 上的 clang 链接改用 lld,消掉最后一个随对象数增长的上限。** 2026.8.5.3 把 mcpp**自己**写的响应文件改成按行分隔,但 clang 作为 driver 时会**再生成一个**响应文件转发给链接器,而那个是单行的 —— 我们改不到它。mcpp-index 的 `opencv-module` 因此在 2026.8.5.3 上仍然 `LNK1170`,而且是在编译完 356 秒之后。

  **为什么现在才出现**:#344 给每个依赖的对象加了一层包目录(缓存正确性的要求),路径因此变长——同一条边在 linux 上从 56 840 涨到 161 687 字节。而 mcpp-index 的 CI 一直 pin 在 **2026.8.3.3**,正好是那之前一版,所以它的 windows 腿从没用长路径链接过。**把 pin 抬上来才第一次撞到**。

  **为什么这不是 workaround**:lld 用 LLVM 的 tokenizer 解析响应文件,**没有单行上限** —— 消掉的是一整类,不是把某个数字调大;路径也缩不短(那层包目录正是 #344 需要的,其余是源码树自身结构)。而且 **linux 与 macOS 早就在用 lld**,windows 是唯一还在用系统链接器、也是唯一有单行上限的平台 —— 这是消除平台不一致。原生 cl.exe 保持 link.exe:那条路径上响应文件是我们自己写的。

### 改进

- **命令长度预算现在是一张表,不是七处注释(`src/build/cmdlimits.cppm`)。** 前七次每次都在注释里写下「构建系统不该有靠崩溃才发现的规模上限」,然后换个地方再犯。根因是:命令构造层对「这条命令要穿过哪些通道、每个通道上限多少」**一无所知**,而这份知识只存在于注释与 CHANGELOG 里 —— 是「同一决策在 N 处推导」的镜像:**一个关键约束在零处被表达**。

  表里除了字节数,还记**症状**:这一族最贵的从来不是修,而是**认出**。`posix_spawn: Argument list too long`、`LNK1170`、cmd.exe 的裸 `127` 三种表现毫无共同点,下次遇到第四种时表能直接把人指过来。新增执行通道必须回答「你的上限是多少」,与 `directives::kTable` 里「Scope 是必填字段」同一个手法。

- **超限改为在计划期拦下并指名道姓。** 以前是 ninja 或 link.exe 在构建末尾崩,而报错的是别人的程序,信息里没有 mcpp 的上下文(哪条边、哪个包、多少对象)。现在生成完 `build.ninja` 就统一扫描,超限时报出**边名、通道、实测字节、上限、解法、文档路径**,且发生在还没编译任何东西的时候。

  两处判断在实施中被纠正:校验点选在「manifest 生成后统一扫描」而不是「逐个 emit site 插桩」——后者在新增一种边时没人会想起来加,而那正是前七次的漏法;`phony` 必须排除,否则会误报到 **#274 的修复本身**(它为解决 argv 超限,正是把几千个目标收进一条 phony 聚合边,而 phony 根本没有 command)。

### 其他

- 内带 xlings 升到 **2026.8.5.2**(`.github/` 下 16 处 pin 由 `check_version_pins.sh` 机器校验同步)。

## [2026.8.5.3] — 2026-08-05

### 修复

- **链接响应文件按行分隔(`$in_newline`)。** 一条链接边和操作系统之间有**两道**上限,而「改用响应文件」只拆掉了第一道:

  1. **命令行**:Windows `CreateProcess` 32 KiB;POSIX 下 ninja 用 `sh -c "<整条命令>"`,整条命令是**一个** argv 项,撞的是 `MAX_ARG_STRLEN` 128 KiB。这道在 #344 / PR#345 已经拆掉。
  2. **响应文件的单行长度**:`link.exe` 上限 128 KiB。所有对象写在一行,于是

     ```
     fatal error LNK1170: line in command file contains 135135 or more characters
     ```

     mcpp-index 的 `opencv-module` 与 `opencv-module-dnn` 在 windows 上正是死在这里 —— 链接前的 795s / 1166s 编译全部白做。

  改成 `rspfile_content = $in_newline` 之后,**没有任何上限再随对象数增长**。全平台同一条规则形状:GNU 与 LLVM 的响应文件解析把任何空白(含换行)当分隔符,而 link.exe / lib.exe 要的正是这种写法。

  > 同一族的第四次(#274 / #247 / #344 / 本条)。前三次的教训写的是「命令有多长不该有人放在心上」;这次补上的是它的孪生兄弟 —— **一行有多长同样不该**。e2e 190 两面都钉:既断言生成的规则,也断言 ninja 真正写出来的文件(`-d keeprsp`),因为只断言前者的话,ninja 哪天改了 `$in_newline` 的展开方式测试仍会绿。

## [2026.8.5.2] — 2026-08-05

修复 `host-module = true`(规则包)的两个缺陷。二者都是 2026.8.5.1 引入的,合起来的效果是:**规则包只能写「手工 printf 指令」的玩具规则**,一旦规则要用它本该用的 API 就编不过。第一个真实使用者(`grpc-m` 的 protoc/gRPC codegen 规则)在第一分钟就同时撞上了这两个。

### 修复

- **规则里的 `import std;`。** `build_program.cppm` 先编 host module、后建 std 模块,所以规则拿到的 `stdFlags` 是空的,报 `module 'std' not found`。而且「是否需要 std」只扫了 `build.mcpp` 的源码 —— 一条只有**规则**用 `import std;` 的构建根本不会去建 std 模块。现在两处都修:扫描把规则接口一并计入,std 那一段整体挪到编译 host module **之前**。

  这里的顺序是承重的,不是风格问题:BMI 必须先存在、`stdFlags` 必须先指向它,规则才可能 import。

- **规则里的 `import mcpp;`。** `host-module = true` 只做了「注册这个模块」,从没把这个包移出消费者的**普通依赖图** —— 于是同一个 `.cppm` 又被当作消费者的一个普通库编译了一遍,而在那次编译里内置 `mcpp` 模块并不存在,报 `fatal error: module 'mcpp' not found`。

  一条构建规则是**纯构建期**的东西,本来就不该进消费者的二进制(Cargo 用 `[build-dependencies]` 划的是同一条界线)。现在只经由 root 的 host-module 边到达的包会被清空源码集,不再参与编译与链接;仍会被解析落盘,因为 lib 根要从那里读。

  **有护栏**:同一个包完全可以既是规则、又是别处(或 root 另一种拼法)的普通库,此时不清空 —— 否则会变成一个离现场很远的 undefined reference。

### 文档

- `docs/04-mcpp-toml.md` 的示例此前写的是 `import mcpp.rules.protobuf;`,**做不到**:mcpp 用依赖的裸 `package.name` 注册 host 模块,而 SPEC-001 要求 `name` 是单一原子段。随之澄清一条会咬人的约束:规则包的名字必须是**合法 C++ 模块名**(`grpcgen` 可以,`grpc-rules` 不行),否则报的是 `module 'grpc_rules' not found`,不会提示你名字有问题。

## [2026.8.5.1] — 2026-08-05

`build.mcpp` 机制的**架构地基**:把「一条指令是什么」收敛成一张表,并补上三个今天就存在的稳定性缺口。架构分析见 `.agents/docs/2026-08-30-build-mcpp-extensibility-architecture.md`(本次实现其中的步 0 与步 1)。

### 改进

- **新增一条 directive 从改 9 处降到改 1 处。** 一条指令原本要在九个地方定义:`Directives` 结构体字段、`parse_line` 分派、`write_cache` 序列化、`read_cache` 反序列化、`apply` 落到 manifest、`cache_fresh` 的产物存在性校验、`prepare.cppm` 的 `DirectiveMark` 字段、`markDirectiveTail`、`foldDirectiveTailIntoPrivateBuild`,再加内置 `mcpp` 模块的类型化包装。`prepare.cppm` 自己的注释还承认这个拆分**仍不完整**(「link/source/fingerprint residues stay at the call sites」)。

  这是本仓库反复付过学费的「同一决策在 N 处推导」形态(#233/#240/#242/#344):它**不在你新增指令时失败**,而是过一阵子在别的地方失败。现在一条指令就是新模块 `src/build/directives.cppm` 里 `kTable` 的**一行**,解析、缓存读写、落盘应用、声明产物契约、私有作用域折叠全部由该行驱动。

  **作用域是必填字段**,不是可选注释:`include-dir` 之所以是 `PackagePrivate`,是「构建期程序不得静默拓宽包的公开接口」这条供应链规则(Cargo 纪律),把它变成表里一列意味着**下一条指令不回答这个问题就加不进来**。

  > 为什么是新模块而不是继续写 `build_program.cppm`:那个文件的匿名 namespace 在 clang 22 + C++20 modules + `-O2` 下会**误编译自己的邻居**(PR#332 证实一个**从未被调用**的新函数就足以破坏 `contract_env`,PR#334 复现)。`mcpp.build.hostprogram` 当初就是为此拆出去的。

- **`build.mcpp` 有了线协议版本(S1)。** 用 `import mcpp;` 的程序在 `main` 之前自动声明 `mcpp:protocol=<N>`(你不用自己写)。于是:

  - 程序声明的协议**高于**本 mcpp 所理解的 → **拒绝执行**并给出升级提示。原先的行为是警告后忽略,那会让「构建成功了但那个 flag 根本没到」——最难查的一类构建 bug——静默发生。
  - 既然双方已被证明一致,**未知指令即错误**:同一协议版本内它只可能是拼写错误。

  手写 `printf("mcpp:…")` 的程序什么都不声明,**保留**历史上的「警告并忽略」。这条不对称就是兼容性契约本身:那一面**冻结在现有 11 条指令**上,新能力只在类型化 API 里落地。

- **`build.mcpp` 缓存带上了语义 epoch(S2)。** 缓存条目里的指令是命中时**原样重放**的,所以当引擎对某条指令的**解释**改变时,旧条目必须失效而不是被按新含义重放。纪律照抄 `cache_key::kCacheEpoch`:只在旧条目真的不可用时 bump,且**与 mcpp 版本号解耦**(否则每次发布都会让所有构建程序白重跑一遍)。一条本 mcpp 不认识的 `d` 记录(更新的 mcpp 写的)同样让整条条目作废——只重放认识的那部分,等于应用了程序所要求的一个**真子集**。

- **`build.mcpp` 的运行有了时间上限(S3)。** 默认 600 秒,超时杀掉并让构建失败,错误**点名是哪个包**、并说明怎么改。原先没有任何上限:一个死循环或卡在网络读上的构建程序会让整个构建**挂死且毫无诊断**。

  **编译**这一步刻意不设上限——与 `mcpp test` 同一条不对称纪律(run 有限 / build 无限):编译跑得久通常是正当的(首次构建 `std` 模块就是分钟级),杀掉它只会产生莫名其妙的失败;构建**程序**跑得久通常是卡住了。`capture_exec_deadline` 顺带补上了 `cwd` 形参——没有它,加超时会**静默改变**构建程序相对写入的落点。

### 新增

- **依赖产出的 host 工具:`tools = ["protoc"]`(#355)。** 一个包能构建出消费者在**构建期**需要的二进制(protoc、grpc_cpp_plugin、flatc、moc、转译器),但消费者此前完全拿不到它 —— `mcpp::dep_dir()` 给的是**源码树**,而依赖的 `kind = "bin"` target **从不被构建**(`plan.cppm` 只遍历 root 的 targets;唯一的例外 `kind = "shared"` 是按 `--target` 构建的,当 host 工具用不了)。

  **为什么它不能是主图里的一个节点**:时序。`build.mcpp` 跑在 prepare 内,那时 BuildPlan 还不存在、build.ninja 更在其后 —— 主图产出的东西对需要它的程序来说**永远来得太晚**。再叠上交叉编译,它连架构都不对。所以工具由**嵌套的、面向 host 的子构建**产出,落进全局 store。这正是 Cargo `[build-dependencies]` / Bazel exec configuration / vcpkg `"host": true` / Conan `tool_requires` 的形状。

  **为什么它便宜**:工具是**可执行文件**,与主构建零 ABI 接触。子构建因此可以用工具包自己的 `[toolchain]`、自己的 profile、自己的依赖解析,不必与消费者一致 —— 对照 `kind = "lib"` 依赖,这几条**必须**一致。

  **单一版本轴**:工具的版本就是依赖的版本,所以「protoc 与 protobuf 运行时错配」这类**运行期**才炸的问题结构上不可表达。默认关闭(成本由消费者付),成本门复用已有的 `[features]` + `required_features`。全局 store 按 包版本 × host 工具链 × feature × 自身依赖闭包 缓存。

  **逃生舱** `[tools.overrides]` / `MCPP_TOOL_<PKG>_<TOOL>`:直接指一个现成二进制,**完全跳过构建**。每个同类系统都提供这一条(vcpkg `VCPKG_HOST_TRIPLET`、CMake `LLVM_NATIVE_TOOL_DIR`、Qt `QT_HOST_PATH`),理由一样 —— 源码在本机构建不出来的工具不能是死路。它**刻意不进 cache key**:逃生舱不是可复现输入。

- **`mcpp:action=`:声明构建图节点,而不是在 build.mcpp 里干活。** 在程序里直接写生成逻辑,是每次 prepare 跑一遍、全量、串行,失败报「build.mcpp exited 1」。**声明**成节点后它是图里的一条边 —— 增量、并行、失败可归因到具体那条边。

  **一个原语,三种接线**(`role` 只决定输出接到哪,不是三套机制):`source` 进编译集(protoc、转译器)、`check` 产出 stamp 且**默认与编译并行**(clang-tidy、格式/ABI 检查;`blocking` 可改成前置)、`artifact` 的**输入**是链接产物(签名、打包、size budget)。顺序完全由 ninja 的文件依赖决定,不需要任何 phase 机制 —— 这也是为什么 `artifact` 不会像朴素的「post 钩子」那样把自己重复施加一遍。

  **必须写出输出文件名**:mcpp 在 prepare 期就定死源码集、fingerprint 与模块图,名字未知的产物无法进图。内容可以晚到,名字不行。畸形 action 是**硬错误**而非静默跳过。生成**模块接口**时用 `.provides()/.imports()` 声明,mcpp 会按该声明播下占位文件让 prepare 期的扫描与生成器将要产出的内容一致 —— 与 `[modules].scan_overrides` 同一条「声明+验证」的取舍,build 期由编译器自己的 P1689 复核。

  命令是 **argv 而非 shell 字符串**(不假设存在 shell),插值只有封闭的四个:`${mcpp.out_dir}` / `${mcpp.bin_dir}` / `${mcpp.compile_db}` / `${mcpp.target_file:<name>}`。

- **`host-module = true`:可复用的构建规则以普通包分发。** 「跑 protoc」这类规则应该写一次,而不是每个消费者的 build.mcpp 复制一遍。把它做成普通 mcpp 库包,消费者 `import mcpp.rules.protobuf;` 即可。规则因此**有版本、能测试、能发布**,走的是已有的包管理机制,而且是用 **C++** 写的 —— 不引入第二门语言(xmake 用 Lua rule、Bazel 用 Starlark),这正是 build.mcpp 存在的理由。

  实现上的关键:规则模块与 build.mcpp **在同一条命令里、用同一套 flag** 编译。这不是优化 —— BMI 只对「在 standard / dialect / 编译器身份上与它一致」的编译可用,分成两次独立解析的构建则毫无理由一致,而不一致的表现是 `module X CRC mismatch` 而不是一条清楚的错误。

- **工作目录可外置(`BuildOverrides::work_dir`)。** 一次 `mcpp build` 会往工程根写 5 处(`target/`、`mcpp.lock`、`compile_commands.json`、`.mcpp/`、`target/.build-mcpp`),而「注册表包根是共享的、可能只读、绝不写入」是 `build_program.cppm` 自 G2 起的明文不变量 —— 在此之前没有任何东西能对 build.mcpp 的临时目录之外兑现它。把「源码在哪」与「往哪写」拆开,是 host 工具子构建**能够存在**的前提。五处一起搬:只搬一部分比一处都不搬更糟,那等于照样写进共享目录、只是更不显眼。

### 改进

- **内带 xlings 升级到 `2026.8.5.1`**(自 `2026.8.4.1`)。13 个 pin 点由 `check_version_pins.sh` 机器校验并全部更新。

### 修复

- **自举 pin 指向了索引已不再提供的版本。** `ci-aarch64-fresh-install` 自 2026-08-03 起在 main 上就是红的:`version '2026.8.3.2' not found for 'mcpp'`。`.xlings.json` 的自举 pin 是**自举起点**、故意滞后、不随发布走(docs/09 §4),平时不该动 —— 但它有一条硬约束是**必须命名一个可安装的版本**,这条被打破时正是该 bump 的场合(而不是「发版顺手 bump」那种误用)。改到 `2026.8.4.1`。

## [2026.8.4.1] — 2026-08-04

### 修复

- **`ci-fresh-install` 11 个 job 全红 —— 两个独立缺陷。** 都不是某次发布引入的,而是**每次发布之后必现**;两个各自都能单独把整个矩阵打红。分析见 `.agents/docs/2026-08-04-ci-fresh-install-two-defects.md`。

  **A. 仓库的 workspace pin 伏击了被测版本。** job 第一步就 checkout,于是仓库的 `.xlings.json`(声明**自举** mcpp,手工维护且**故意滞后**)落在工作目录里。它是目录作用域的,在 checkout 内部**压过全局安装**。于是「装的是 `MCPP_PIN`,跑的是自举版本」——而后者根本没装:

  ```
  1 package(s) installed
  [error] xlings: version '2026.8.3.2' not found for 'mcpp'
  [error]   available: 2026.8.3.4
  ```

  `ci-aarch64-fresh-install.yml` 早就遇到过并靠「checkout 放最后」规避,注释写得很完整 —— 但那招在这里用不了:`build mcpp` 步骤要在仓库里跑 `mcpp clean && mcpp run`,checkout 必须在场。所以改为中和那个 pin:这个 workflow 验证的是**已发布**的 mcpp,自举 pin 在这个问题上没有发言权。

  **B. `wait-index` 守的是另一条分发通道。** 它轮询索引的 **git 真源**(`raw.githubusercontent.com/openxlings/xim-pkgindex`),而 job 从**发布出来的 artifact**(`xlings-res/xim-index` → 指针 → tarball)安装。两条通道延迟完全不同:git 在 PR 合入瞬间更新,artifact 还要打包 + 过 CDN。2026.8.3.5 那次实测:守卫报「就绪」,11 个 job 随后全部 `package 'mcpp@2026.8.3.5' not found`。**测量一条没人从那里安装的通道,不叫守卫。** 现在改查 artifact 通道。

  两处修复连同「装了 ≠ 跑的是它」的激活(`-u` + `xlings use`)与**断言**,收敛进一个共享脚本 `.github/tools/install_released_mcpp.sh`(5 处调用点)。断言是唯一能防住**下一个**的部分:它对着 **PATH 解析出来的** `mcpp` 求值 —— 也就是后续步骤真正会执行的那个 —— 于是任何未来的静默重定向(workspace pin、陈旧激活、PATH 意外)都会变成一条点名的失败,而不是一个悄悄测了错二进制却报绿的矩阵。

  > CDN 是**按边缘节点**传播的:轮询的 runner 不是安装的 runner。所以守卫收窄窗口、脚本内的有界重试兜住残差 —— 两层分工,缺一个要么留偶发红、要么让整个矩阵陪跑等待。

### 改进

- **内带 xlings 升级到 `2026.8.4.1`**(自 `2026.7.28.4`)。该版本落地了索引快照的**版本契约与自动路由**(openxlings/xlings#476,由本仓库提出):索引声明它需要的客户端版本,客户端自动路由到自己能用的**最新**快照,版本错配从**硬失败**变成**路由决策**。

  对 mcpp 的直接意义是它**补上了 mcpp 自己做不到的那一半** —— mcpp 不下载索引(`update_index` 就是 shell out 给 `xlings update`),此前无法要求「给我索引版本 X」。新增的 `xlings index list --json` 会把 `requires` 里非 `xlings` 的键**原样透传**给对应消费者,`xlings index use` 提供钉选。mcpp 侧消费这套接口(按 `min_mcpp` 自动路由)是后续工作,需要索引侧先声明 `requires.mcpp`;本次只做版本升级与验证。

  16 个 pin 点由 `check_version_pins.sh` 机器校验并全部更新;已实测 mcpp 在 `2026.8.4.1` 下 `new`/`build`/`run` 正常。


## [2026.8.3.5] — 2026-08-03

### 修复

- **索引侧的改动不再能让 mcpp 从「能用」变成「不能用」。** 一个索引树可以声明客户端版本下限(`index.toml` `min_mcpp`)。此前 `xlings update` 会**原地覆盖**本地索引,一旦上游抬了下限,一台一分钟前还好好的机器就报

  ```
  error: index requires mcpp >= 2026.8.3.3 but this is mcpp 0.0.109 [E0006]
  error: ... package 'compat:compat.libarchive@3.8.7' not found
  ```

  而且**没有退路** —— 旧的、能用的那份树已经被覆盖掉了。**刷新本身就是把机器弄坏的那个动作。**

  刷新现在是**单调**的:判据是「刷新前能用 ⇒ 刷新后必须仍能用」。`mcpp::xlings::update_index`(全进程唯一的刷新入口)在同步前归档每一棵可读的索引树,同步后复核;变得不可读就回滚,并提示可以升级 mcpp 拿新包。2026-07-08 的索引设计里写过这个行为("staged refresh keeps the last compatible snapshot"),**从未被实现** —— 下限只在描述符读取处检查过一次,刷新路径对它一无所知。

- **不再把「这个索引读不了」伪装成「这个包不存在」。** 违反下限会让该树的每次描述符读取返回空,与「包确实不在」不可区分。后果有两层:终止构建的那条错误是 `dependency '...': not found`,**把责任推给包**(指向发布/命名),而真正的答案(升级 mcpp)早已滚出屏幕;同一个无法区分的 miss 还会喂给刷新策略,被读成「本地缺东西,去拉」—— **不可用状态自己在驱动重复刷新**。

  「这个索引不可读」现在是一个可查询的事实:刷新策略据此不再徒劳重试,而每一处终止构建的 not-found 都会带上真正的原因。

### 改进

- **`mcpp cache`/索引之外的一处分层修正:`MCPP_VERSION` 移到叶子模块 `src/version.cppm`。** 它此前住在 `mcpp.toolchain.fingerprint` 里,而后者 `import mcpp.toolchain.detect` → `import mcpp.xlings`,于是「这个二进制是什么版本」这件事**传递依赖了整个工具链探测与包管理子系统**。这不是洁癖:`mcpp.pm.index_contract` 只为一次比较需要这个常量,却因此依赖上 xlings,反过来使得 xlings **不可能**依赖 index_contract —— 而刷新守卫恰恰必须装在那里。**编译器报的那个循环依赖,就是分层在告诉我们常量放错了地方。** 版本号的唯一真源随之移动;`check_version_pins.sh` 与发布文档同步更新。

- **补上了从未存在的端到端覆盖。** 下限行为此前只有纯谓词单测(`floor_violation()`),`tests/e2e/` 里一条都没有 —— 这正是上面两个缺陷能长期存在的原因:谓词是对的,**谓词周围的行为从没被端到端跑过**。新增 `tests/e2e/185_index_floor_degrades.sh`(错误必须点名真正的原因、不可用索引不得波及健康索引、逃生舱仍有效)与 `tests/unit/test_index_snapshot.cpp`(9 条,含「刷新弄坏索引必须回滚」)。


## [2026.8.3.4] — 2026-08-03

### 修复

- **全局 build cache:同一个 key 下第二个消费者必挂 `missing and no known rule to make it`(#344)。** 一个依赖的 `.o` 存在 cache 条目里的**路径**,此前取自消费方 build dir 的相对路径。而 build dir 里的对象布局由 #233 的 basename 消歧决定,消歧的判据是一次**跨越整个 build dir**的普查 —— 也就是说,它取决于消费方还拉了哪些别的包:

  - 同时拉了 `compat.zlib` 与 `compat.bzip2`(两者上游各有一个 `compress.c`)→ `obj/compat_zlib/zlib-1.3.2/compress.o`
  - 只拉了 `compat.zlib` → `obj/compress.o`

  cache key **刻意不含消费方**(这正是跨工程共享成立的前提),于是两种布局落进同一个条目,后跑的那个工程按自己的布局去取,必然缺一个文件。失败发生在 ninja 的 **graph 加载**阶段 —— 一条命令都还没跑,上一行却刚打印过 `Cached … (15 units)`。mcpp-index 全量 workspace 在三个平台上共 32 个成员因此失败。

  条目内的对象地址现在是**包自身的纯函数**:镜像源文件相对它**自己**包根的路径,不含任何消费方信息。构建目录里,依赖包的对象一律落在 `obj/<pkg-slug>/…` 下 —— 跨包撞名结构性地不可能发生,依赖包因此完全退出消歧普查。根工程(永不入 cache)保持沿用至今的扁平 `obj/<name>.o`。

  #233(编译边撞名)、#240(链接输入未跟改名)与本条是同一台机器的三个产物:**布局由一次全局普查决定**。所以修的不是再补一处同步,而是把依赖包从普查里彻底拿掉。

- **链接/归档命令一律走 response file,不再有「项目大到一定程度就崩」的隐形上限。** 此前只有 Windows(CreateProcess 32 KiB)与 msvc 方言用 rspfile,POSIX 走内联 `$in`,理由写的是「ARG_MAX 很宽裕」。两半都错:ninja 在 POSIX 上是 `sh -c "<整条命令>"`,整条命令是**一个 argv 项**,撞的是 `MAX_ARG_STRLEN`(32 页 = 128 KiB)而不是 2 MiB 的 `ARG_MAX`;而且它从来就不宽裕 —— 实测 mcpp-index 的 `opencv-module`,内联链接行**本来就已经 56840 字节**,占那条无人看守的上限的 43%。

  上面 #344 让依赖对象路径变长(多一层包目录),同一条边到了 161687 字节,于是 ninja 直接 `ninja: fatal: posix_spawn: Argument list too long` —— **不报是哪条边、哪个文件、什么原因**。构建系统不能有一个「靠崩溃才被发现的项目规模上限」,「这条命令有多长」也不应该是选对象路径时需要有人记在脑子里的事。clang/gcc driver、link.exe、GNU ar、llvm-ar 全都认 `@rspfile`,现在全平台一个规则形态。

### 改进

- **cache 条目与本次构建的布局分歧,现在降级为 miss 并明确报告,而不是让 ninja 崩在图加载阶段。** `is_cached` 此前校验的是条目**自述的**文件表,而消费方随后按**自己算的**地址去取 —— 两处独立推导,从不比对。命中判据现在校验「本次实际要读的那批产物」,任何不匹配都只是一次重编。同时新增一行 warning:一个系统性的分歧否则会表现为「cache 永远不命中」而毫无信号,这正是 v2026.7.30.2 之前那个假 `Cached` 骗了三个月的失败模态。

- **可缓存性改判磁盘出处,不再只认标签。** 规则一直写着「无法证明来自不可变的 xpkgs store 就不准入」,但代码实现的是更弱的代理(`sourceKind == "version"`)。多版本共存(mangling)会把消费方包的根重锚到 `<project>/target/.mangled/…` 并**改写其源码**,而标签仍是 `"version"` —— 它今天不出错只靠轴 F 侥幸。现在按包根的实际位置判定。同一批还加了「全有全无」:任何一个单元拿不到与机器无关的条目地址,整个包退出缓存,不留下半 staged 的包(那会表现为三条边之后的 BMI CRC mismatch)。

- **`mcpp cache verify` 现在会报告逃出条目的对象地址。** 让「条目地址必须是包内相对路径」这条不变量可以离线审计,而不是只能通过复现一次双工程构建才看得见。

- **`kCacheEpoch` 1 → 2。** 产物布局变了,旧条目描述的是本版本不会去要的布局。它们本来就会被判为 miss,但让两套布局共用一个目录会让 `cache gc` 的体积统计和 `cache verify` 的输出失去意义。用户侧表现为一次全量重建,无需任何手工步骤。

## [2026.8.3.3] — 2026-08-03

### 修复

- **交叉构建每次都重新链接(增量构建对 PE 目标实际失效)。** `plan.cppm` 的 `target_output()` 用 `mcpp::platform::{exe_suffix,lib_prefix,static_lib_ext,shared_lib_ext}` 拼产物名 —— 这四个是**主机**常量,由 `#if defined(_WIN32)/__APPLE__` 选择。主机构建下「这台机器叫什么」与「产物该叫什么」恰好同解,所以它一直没被发现;`host ≠ target` 时两者分岔。

  后果不是命名难看:Linux 交叉到 PE 时,ninja 被告知产出 `bin/foo`,而 mingw 的 GCC driver 写出的是 `bin/foo.exe` —— **声明的那个文件从来不存在**,ninja 每次都发现输出缺失并重跑链接边。这条路径正是 CI 每天在跑的。

  产物命名现在由 `ArtifactNaming` 决定,每个 plan 从 target triple 求值一次。**它是 (os, env) 二元函数,不是 os 一元**:`x86_64-windows-gnu` 用 GNU 约定(`libfoo.a`),`x86_64-windows-msvc` 才是 `foo.lib`。空 triple 表示「为本机构建」,只有那时主机答案才是对的,因此它作为回退传入而非被直接读取 —— **主机构建逐位不变**。

  同样的处理给了 `shared_library_link_flags`:消费者链接一个共享库时用完整路径(PE)、`@loader_path`(Mach-O)还是 `$ORIGIN`(ELF),是**产物**的属性;按主机求值在交叉时方向就是反的。

- **`windows-gnu` 静态库命名错误(行为变更)。** 在 Windows 主机上用 mingw 工具链构建静态库,产物此前叫 `foo.lib` —— 一个 GNU archive 顶着 MSVC 的名字,MSVC 拿不去用。现在按 GNU 约定命名为 `libfoo.a`。这修正的是一个**今天就是错的**名字,与交叉编译无关。

### 改进

- **非 ELF 目标上声明 `SharedLibrary` 现在明确报错,而不是产出未经验证的东西。** 全部 5 个共享库 e2e 都声明 `# requires: elf`,而这个 capability 只在 Linux 上授予 —— 也就是说共享库在 PE 与 Mach-O 上**从未被端到端验证过**。相关分支是推测代码:mingw 的 ld 容忍直接链 `.dll`,MSVC 的 `link.exe` 不行,而两者都没有 import library 可链,因为 mcpp 还没有建模它。

  一段既没有测试覆盖、又不肯明确拒绝的分支是最难清理的债 —— 它既不能被信任,也不能被删除,因为没人知道谁在依赖它。先把边界写死,等真要支持时再补(前置条件是先有 PE/Mach-O 的共享库覆盖)。

## [2026.8.3.2] — 2026-08-03

### 新增

- **在 Windows 上构建 Linux 程序(`--target x86_64-linux-musl`)。** 补上 `host ≠ target` 最后一个空象限:一台 Windows 机器直接产出**完全静态的 Linux ELF**,不需要 WSL、不需要容器、不往系统里装任何东西。

  ```bash
  mcpp build --target x86_64-linux-musl        # 在 Windows 与 Linux 上拼写完全相同
  ```

  命令两边一字不差,因为「cross」在 mcpp 里从来不是一个名字,只是 `host ≠ target` 这个关系的取值。由谁来服务这个目标是自动解析的:Linux x86_64 主机装原生 `musl-gcc`,Windows 主机装 **canadian cross**(build=`x86_64-linux-gnu` / host=`x86_64-w64-mingw32` / target=`x86_64-linux-musl`)。两者都是 GCC 16.1.0,都带 `bits/std.cc`,所以 `import std` 在哪边都一样能用。产物无 `PT_INTERP`,任何 Linux 发行版上都能跑,与它的 libc 无关。

  不支持的两种组合是明确拒绝而非碰运气:Windows → `linux-gnu`(glibc 需要 `xim:glibc` / `xim:linux-headers` 两个 sysroot 载荷,只为 Linux 主机发布),以及 Windows → 跨架构(canadian cross 载荷按主机架构构建)。`mcpp toolchain list` 只列当前主机真能装的目标,所以某个目标没出现在 Targets 块里,就是这台机器确实服务不了它。

### 修复

- **`-static` 由构建主机而非目标决定,导致 Windows→Linux 交叉产物根本不是静态的。** `supports_full_static` 是一个**主机**常量(`is_linux`),描述的是「这台机器自己的二进制能否全静态」;`flags.cppm` 却拿它来决定**产物**要不要 `-static`。在 Linux 主机上这两个问题对所有 Linux 目标恰好同解,所以它一直没被发现 —— 只有当非 Linux 主机交叉编译到 Linux 时才会现形:`-static` 被静默丢弃,而 `x86_64-linux-musl` 这个目标存在的全部理由就是产出可移植的静态 ELF。没有报错,没有警告,那个 flag 就是不在。

  判据改读解析后的 triple:空 triple(目标即主机)沿用主机答案;PE 目标返回 false,它们的 `-static` 来自 C++ 运行时分发契约,在这里也答 true 会让两套机制都发一遍;macOS 返回 false(libSystem 必须动态);Linux 返回 true。今天所有能工作的路径逐位不变。

- **Windows 主机上交叉工具链的前端永远找不到。** 候选名是 `{ "<triple>-g++", "g++" }`,用 `filesystem::exists` 解析,而 Windows 上的文件叫 `<triple>-g++.exe` —— 载荷装得好好的,然后不可用。`archive_tool` 的 musl 分支(`<triple>-ar`)有同样的遗漏。

### 改进

- **「这台主机能否服务这个目标」收敛为单一判据 `host_can_serve`。** 它此前在两处独立推导:`registry.cppm` 选载荷时一次,`lifecycle.cppm` 决定 `toolchain list` 能否把目标标为 `available` 时又一次 —— 而且两者**已经漂移**:载荷侧会解析出一个可用性侧宣称不可能存在的 windows-hosted musl 包。现在判据只有一份,就放在它必须与之一致的载荷解析旁边。

## [2026.8.3.1] — 2026-08-03

### 修复

- **`[build] static_stdlib = false` 对测试二进制静默失效(#336)。** #124 在 0.0.52 明确写下这个 opt-out,`docs/04-mcpp-toml.md` 至今也还这么写;但 #202(0.0.86)把测试二进制改成与分发目标相同的静态 `-load_hidden` libc++ 时,新增的那条推导**没有带上 `staticStdlib` 门**。结果是约一年时间里 macOS 上的 `mcpp test` 没有任何办法回到动态 libc++,而文档一直在承诺它可以。

- **macOS 上全局对象在静态初始化期访问 `std::cout` 必崩(#336)。** Mach-O 没有按优先级排序的初始化段(`init_priority` 只在单个 TU 内有效),归档成员的初始化器按链接顺序排在最后;而 libc++ 的 `<iostream>` 不像 libstdc++ / MSVC STL 那样自带 `ios_base::Init` 守卫,流的构造只存在于库内对象里。两件事叠起来的后果是:默认配置下,任何在构造函数里碰 `std::cout` 的全局对象都会读到 vptr 为零的流,进程启动即 SIGSEGV —— 而且**包侧无法修复**,因为 `std::ios_base::Init` 在 libc++ 的头文件里只有前向声明(`ios:70`),标准为静态初始化次序提供的官方解药在 libc++ 上用户根本写不出来。

  修法是让静态链接恢复动态链接本来就有的保证:macOS + 自包含时,mcpp 生成一个极小的 C 翻译单元并把它的对象排在链接行**最前**,由它先把流顶上去。它对 `ios_base::Init::Init()` 的引用是 **weak** 的 —— 换一份不这么拼这个 ABI 符号的工具链,链接与今天完全一样,shim 退化为空操作。

### 新增

- **C++ 运行时分发契约 `[build] cxx_runtime`。** 三档:`self-contained`(默认)/ `toolchain-coupled` / `host-coupled`,可按角色(`{ default = ..., tests = ... }`)也可按目标三元组(`[target.<triple>] cxx_runtime`,与 `linkage` 并列 —— 它们本就是同一根轴)。`static_stdlib` 保留为忠实别名(`true`↔`self-contained`,`false`↔`host-coupled`)。

  这个字段替换的旧字段名描述的是**手段**("静态链接 stdlib"),而它承载的其实是**意图**(产物能在哪些机器上跑)—— 这正是同一个 `true` 在四种配置上展开成四种不同结果的原因,其中一种是**静默空转**:Linux + clang/libc++ 工具链上 `static_stdlib = true` 一个 flag 都不发,交付的是工具链耦合的产物,而 manifest、文档和 `--version` 都说它是自包含的。

- **Linux + libc++ 工具链现在真的能自包含**:显式链入 `libc++.a` / `libc++abi.a` / `libunwind.a`(缺 libunwind.a 时产物仍会拉 `libunwind.so.1`,所以它是机制的一部分而不是可选项)。实测 `NEEDED` 只剩 libc / libm / loader。

- **兑现不了的契约一定会被报出来。** 工具链不带 `libc++.a`、macOS 没有 deployment floor、MSVC 运行时没有 `/MT` 机制、macOS 上没有可用的 `toolchain-coupled` 形态(LLVM 的 libc++abi/libunwind dylib 向上链 `/usr/lib/libc++`,会把第二份 libc++ 载进进程)—— 这些格子现在都会打印实际退到了哪一档。

### 变更

- **五处独立推导收敛成一处。** "这个产物自带 C++ 运行时吗"过去在 `flags.cppm` 的 `ldStdlibDefault` / `ldStdlibTest` / `-static-libstdc++` / MinGW `-static` 四处,加上 `ninja_backend.cppm` 里那个按 `LinkUnit::TestBinary` 的二分派,各推一遍 —— 这正是新语义只落到其中一处的成因。现在是 `src/build/distribution.cppm` 里的三层模型:角色(由链接单元内在决定)→ 契约(按角色取默认,可覆盖)→ 机制(唯一放 flag 的地方,且是**总函数**)。

- 相应地,C++ 运行时相关的链接 flag 从全局 `ldflags` 移到了**每个链接单元**的 `unit_ldflags` —— 两个角色在同一次构建里可以持有不同契约,这一点全局通道表达不了。它们都是驱动级 flag,相对库的位置无意义,Linux/Windows 的链接语义不变。

## [2026.8.1.2] — 2026-08-01

### 新增

- **`mcpp.lock` 成为 git 依赖的解析输入,而且是权威的那一份。** 在此之前 lock 只写不读:`branch = "develop"` 这类依赖每次进 `prepare_build` 都要打一次 `git ls-remote`,而写进 lock 的那个 commit 从来没有人看过。现在**先读 lock**——分支已经解析过就直接用记录的 commit,不再有网络往返。

  「权威」是这里的关键词,不是「缓存的提示」。一个只在本地克隆恰好还在时才生效的 lock,等于把「构建哪个 commit」这个决定交给了缓存目录的存活状况:清一次 `~/.mcpp/git`、或者换一台机器 clone 同一个工程,构建就会静默滑到分支的新头上,并把 lock 改写成新值——**而 `mcpp new` 生成的 `.gitignore` 并不忽略 `mcpp.lock`,它本来就是要提交的**。实测(见 e2e 24 新增断言):分支移到 v2、缓存删除后,旧行为构建出 v2,新行为构建出 lock 里记的 v1。要新的分支头依然只有一条路——`mcpp update <dep>`,它丢掉 lock 条目,下次构建重新解析。

  连带把这块的结构收敛成两个各自独立的问题,各带**恰好一个** `--offline` 闸:**(1) 是哪个 commit** —— `tag`/`rev` 自带答案,`branch` 由 lock 回答、否则 `ls-remote`;**(2) 它在不在盘上** —— commit 选定缓存目录,miss 就 clone。原来 tag/rev 有一条自己的分支腿、打一行每次构建都出现的 `from cache` 噪声,并且在 dep 根本没进 lock 时报「is locked but its local cache is missing」;这条腿现在整个不需要了。

### 修复

- **`--offline` 不再拒绝本地 git 远端。** `docs/04-mcpp-toml.md` 写明 `--offline` 的语义是「完全不碰网络……已安装的东西照常构建」,`prepare.cppm` 里依赖下载闸的注释也把线画在同一处:「这条线以上全是本地操作,一个依赖齐备的离线构建必须成功」。但 `git = "../sibling-repo"` 这种指向本地目录的远端,`ls-remote`/`clone` 都只是文件系统读取,拒绝它买不到任何隔离性。现在按远端形态判定——`file://`、以及不带 scheme 也不是 `git@host:path` 的存在路径,算本地(Windows 盘符 `C:\repo` 含冒号但不含 `@`,因此仍归本地)。

- **克隆被中途杀掉后不再永久提供错误的 commit。** 缓存目录以 commit 命名,但内容是 `git clone` 之后再 `git checkout` 两步做出来的;进程死在两步之间,目录名和 HEAD 就对不上了,而后续构建只检查目录存不存在。现在分支依赖会比对 `git rev-parse HEAD`,不符即删除重克隆(tag/rev 以 ref 名为身份,无可比之物)。

- **git 克隆在 Windows 上不再依赖 `cd` 跨盘。** 克隆命令用的是 `git clone … && cd <dir> && git checkout`,而 cmd.exe 的 `cd` 不带 `/d` 是不换盘的——缓存根(`MCPP_HOME`)与工程不同盘是常态。仓库里其它跨盘位置(`process.cppm`、`msvc.cppm`)都写了 `cd /d`,这里漏了。改用 `git -C <dir>`,连 shell 都不需要。

- **`mcpp.lock` 读取失败改用 degraded 通道。** 按 `src/diag.cppm` 的划分,「引擎做得比要求的少」属于 Degraded 且必须给出 impact——lock 读不出来,每个 git 分支依赖都会退回网络解析、并可能越过记录的 commit。原来记的是普通 warning,`--strict` 提升不到它。

- **`parse_git_source` 不再切开名字里带 `@` 的 tag/rev。** 写侧只对 `branch` 追加 `@<commit>`,解析侧却无条件按最后一个 `@` 切分,于是一个叫 `v1.0@rc1` 的 tag 会被读成 ref `v1.0` + commit `rc1`。现在只有 branch 走这条切分(且仍按最后一个 `@`,以容纳 `feat@v2` 这类分支名)。

## [2026.8.1.1] — 2026-08-01

### 修复

- **`mcpp` 的进度输出在非 TTY 下不再被 libc 缓冲区吞掉。** 全部状态行此前都是裸 `std::println` 且**无一处 flush**,仓库里也没有 `setvbuf` —— 于是「什么时候能看见」完全由各平台 libc 的缓冲区大小决定,而这个数字三个平台都不一样:musl(Linux 发行版的链接方式)写死 `BUFSIZ = 1024` 且忽略 `st_blksize`,Apple libc 取 `st_blksize`(管道上是 65536),MSVCRT 用 4096 且**不支持行缓冲**。

  实测同一个 97 成员工作空间的同一段 ~13 KB 状态输出:Linux 冲了 13 次,macOS **0 次**。macOS 的 CI 日志因此只有测试二进制自己的输出(它们是独立进程,各自退出时 flush),mcpp 自己的**一行都没有**;等这一步被 job timeout 杀掉时,整个缓冲区连同那 13 KB 一起没了 —— 一个 45 分钟、零可归因输出的步骤。

  现在 `main()` 把 stdout 设为行缓冲,`mcpp::ui` 的每个写 stdout 的函数额外显式 flush(Windows 上 MSVCRT 会把 `_IOLBF` 当 `_IOFBF`,所以两条腿都要有)。实测:同一条命令从 3 次块写变成 391 次逐行写。

- **`mcpp test` 的 `finished in` 不再漏算构建时间。** 计时起点此前在包级构建与批量测试构建**之后**,只覆盖逐测试循环。实测一个成员打印 `finished in 6.53s`,真实墙钟 **93.5s** —— 14 倍的低报,而且**恰好在构建最重、最需要这个数字的成员上最不准**。现在起点移到 Phase A 之前,并拆成 `finished in 93.5s (build 87.0s + run 6.5s)`:测试只要几毫秒、链接要 90 秒的成员,在合并数字里和「测试套件很慢」长得一样,拆开才分得出。

- **`--message-format json` 的 stdout 不再被非 JSON 行污染,且污染是不对称的。** 静音标志此前由 `run_tests` 自己设置,而 `--workspace` 的 `Workspace testing member` 表头由扇出层在调用**之前**打 —— 第一个成员的表头漏进 NDJSON 流,第二个起被静音。现在扇出层在第一个成员之前就静音。

### 新增

- **`mcpp test` 默认有界。** `--timeout` 的默认值从 `0`(不限)改为 **300 秒**;`--timeout 0` 仍然表示不限,只是现在要显式要求。无人值守的 CI 不该被一个挂住的测试吃掉整个 job,而「不限」作为默认值恰恰保证了它可以。

- **`--build-timeout`(默认关闭)—— `--timeout` 覆盖不到的另一半。** 此前 `--timeout` 只包住测试**进程的运行**,而 `mcpp test` 的三次 ninja 驱动(包级构建、批量测试构建、逐测试构建)**全都没有期限**。实测一个 macOS lane 卡在某成员的 14 次可执行链接上超过 44 分钟,`--timeout` 设多大都无效。现在每次驱动各自独立计时,超时报成该成员的构建失败并继续下一个成员,失败行明确写「build timeout」而非笼统的 compile 失败。

  **它与 `--timeout` 不同,默认不开,这个不对称是实测出来的而非风格选择**:单个测试跑过 5 分钟不寻常,而冷依赖构建跑过 15 分钟很平常 —— mcpp-index 有一个成员要从源码建 OpenCV,实测 linux 1019s、windows 1289s。给它一个默认上限会把「慢但正确」的构建判红并让人以为是 mcpp 的错。构建可以跑多久是工程自身的性质,所以由工程来说;mcpp 只需要让「说得出来」成为可能 —— 而这正是原先缺的东西。

  平台限制如实说明:deadline 执行器在 Windows 上没有 kill-by-handle 路径,该值被忽略(POSIX only)。

- **`--workspace-timeout`(默认 0 = 不限)。** 扇出是串行的,一个没有上界的成员会拖住它后面的所有成员。超时后停止扇出、**如实汇总已跑完的成员并列出未运行的**,而不是把进程留给 CI 去 kill(那会把它想说的话一并丢掉)。

- **`mcpp test --workspace` 有了进度与计时。** 逐成员 `M/N` 进度、逐测试耗时(`t1 ... ok (0.31s)`)、逐成员耗时,以及 workspace 级汇总 + `slowest:` 榜:

  ```
   workspace result ok. 97 member(s); 412 passed; 0 failed; finished in 355.20s
      slowest: libs/jsc 93.5s, libs/install 32.2s, libs/http 24.1s
  ```

  此前扇出只打 `all N member(s) passed` —— 定位「哪个成员吃掉了墙钟」只能靠反解 CI 日志时间戳。

- **JSON 记录带成员限定。** 每条 test 记录新增 `"member"`,`summary` 新增 `"member"` / `"build_ms"` / `"run_ms"`,流末尾新增一条 `workspace_summary`(含 `failed_members` / `not_run`)。一旦两个成员都有名为 `smoke` 的测试,裸测试名就不再可归因。

- **macOS 上不注入运行期库路径这件事,现在会说出来。** `runtime_library_path_key()` 在 macOS 返回空串(理由正确:`DYLD_LIBRARY_PATH` 会波及 ninja 启动的每个可执行文件,可能让系统框架加载到私有 libc++)。后果是依赖 `[runtime] library_dirs` 的测试在 Linux/Windows 通过、在 macOS 以 dyld 错误失败,而这条差异此前**零诊断**。现在当计划里确有 `runtimeLibraryDirs` 时给一条点名平台与 rpath 兜底的警告。

分析与实施计划见 `.agents/docs/2026-07-31-test-workspace-observability-analysis.md` 与 `.agents/docs/2026-07-31-test-observability-implementation-plan.md`。

## [2026.7.31.1] — 2026-07-31

### 新增

- **`standard = "c++20"` 成为一等档位(默认仍是 `c++23`)。** 白名单新增 `c++20` / `c++2a` / `gnu++20` / `gnu++2a`。C++20 是这个白名单的地板 —— 命名模块本身就是 C++20 特性,再往下 mcpp 的构建模型不存在。

  **`import std;` 在 c++20 依然可用。** 它虽然是 C++23 的*库*特性,但三家实现都在 C++20 模式下提供 `std` 模块:libstdc++ 的 `bits/std.cc` 与 libc++ 的 `std.cppm` 都没有 `__cplusplus` 守卫,MSVC STL 在 [microsoft/STL#3977](https://github.com/microsoft/STL/pull/3977) 解禁(修复 [#3945](https://github.com/microsoft/STL/issues/3945),原话:C++20 的封锁"是纯策略选择,没有技术原因")。本次实机验证了 gcc 15.1.0 / 16.1.0 × glibc / musl / mingw-cross 与 clang 22.1.8 + libc++(含 `std.compat`):在 `-std=c++20` 下建 std 模块、编译消费者、链接、运行全部通过(musl 与 mingw 分别以 `-static` 在本机与 wine 跑通)。

  **不改默认、不改模板**:未声明 `standard` 的工程指纹逐字节不变,`mcpp new` 与所有示例继续用 C++23。C++20 是给外部约束(公司内规、只到 C++20 的第三方 API)准备的逃生舱,不是新推荐值 —— 它意味着放弃 `std::print` / `std::expected` 等 C++23 库设施。

  缓存零改动:标准早已进入指纹、`import std` 的 BMI 身份与依赖构建缓存键,所以 c++20 与 c++23 各自拥有产物目录与 std BMI。这一点由编译器本身兜底 —— 跨档位复用 BMI 会被直接拒绝(`language dialect differs 'C++20', expected 'C++23'`)。

- **`import std` 的可用性判定从「有没有」升级为「从哪一档起」。** `Toolchain::importStdMinLevel` 由各 provider 自己填(GCC / libc++ 答 20;MSVC 按 cl banner 版本答 20 或 23)。STL#3977 之前的 MSVC 仍然封锁 C++20,那些机器上 `import std;` + `/std:c++20` 现在得到一句指名工具链与工程档位的可行动错误,而不是 `std.ixx` 内部的报错。

### 修复

- **`build.mcpp` 在 `standard = "c++fly"` / `"c++latest"` 下拼出非法的 `-std=` 旗标。** 它此前用 `"-std=" + canonical` 直接拼接,而这两个值的 canonical 不是合法的 `-std=` 拼写,宿主编译因未知方言失败。现在与主构建走同一个方言层(`cppfly::std_flag`),按真正执行编译的宿主工具链解析。

## [2026.7.30.3] — 2026-07-30

### 变更

- **索引刷新从「时间驱动」改为「解析驱动」(#315)。** `mcpp build/run/test` 此前只要刷新 marker 超过 1 小时,就无条件跑一次 `xlings update`(同步**全部**索引仓库,失败还带 3 次 2s/4s 退避重试)——不管有没有东西真的缺失。网络差时这就是「每小时一次、为已经在本地的数据等几分钟」。

  这不是「功能缺失」:offline-first 的策略**早就在仓库里**了(`xlings.cppm` 的 xim 安装门,注释里甚至点名了 Termux 上的 build hang),但 `prepare.cppm` 那道 TTL 门先开火,把它变成了不可达代码。同一个决策此前在 **5 处各推导一遍**,其中两处互相矛盾。

  现在只有一个真源 `mcpp.pm.index_refresh`:`mcpp build` / `mcpp add` / xim 安装门 / 安装失败重试全部走它。刷新只在三种情况发生 —— 本地没有索引、描述符不在本地、SemVer 约束在本地版本集内无解。**依赖全部能在本地解析的构建零网络请求,无论本地索引多旧。**

  **判据换轴的理由**:「索引够不够新」不可判定,而 mtime 是它的坏代理(CI 缓存恢复、时钟回拨、tar 保留时间戳都会让 marker 两个方向说谎)。可判定的问题是「解析器能不能用磁盘上的东西干活」——而**所有**解析输入都在磁盘上(描述符是文件,`resolve_semver` 解析本地 xpkg.lua)。marker 因此降级为纯去抖计时器。

  **最危险的一条判据**(`SuppressedInconclusive`):「本地查不到」单独不能推出「需要刷新」。xim 描述符不写 `namespace`,`(xim, x)` 永远匹配不上身份门 —— 把这种 miss 当真,任何带 xim 依赖的工程会**每次构建都刷**,比被删掉的 TTL 更糟。判据复用 `IndexRoute::authoritative_for`(#307),单测 + e2e 双闸锁住。

  语义变化:`^1.2` 对**本地索引已知的版本**求解。上游新发的 1.3.0 需要 `mcpp index update` 或 `mcpp update` 才可见 —— 这正是那两个命令存在的意义,已写进 `docs/04-mcpp-toml.md`。

- **`mcpp update` 不再是空操作。** 它此前只删 mcpp.lock 条目、然后叫用户去跑 `mcpp build` —— 而构建路径**从不读 mcpp.lock**(`prepare` 只写不读),所以删了等于没删,行为影响为零。它现在先强制刷新索引(显式意图 ⇒ 不看 TTL、不看去抖),并报告索引 rev 的变化;工程里没有任何走共享 registry 的依赖时跳过(刷了也没用)。

- **新增 `--offline` / `MCPP_OFFLINE=1`。** 一次调用内完全不碰网络:不刷索引、不下载包、不自动装工具链。已安装的东西照常构建 —— 检查点都放在「真要下载」的那一刻,而不是更早。`MCPP_NO_AUTO_INSTALL` 作为它的旧式窄化拼写保留(只管工具链),文档标注 deprecated:同一个概念此前有三个名字。

- **新增 `[index] auto_refresh`(全局 `config.toml`)。** 机器级关闭自动刷新,下载仍可用。刻意做成布尔而**不**保留旧 TTL 模式:为模拟一个正在删除的策略而留第二条代码路径,正是本次要还的那笔债。策略归全局配置而非 `mcpp.toml` —— 它描述机器的网络环境,写进工程清单会让工程在内网/家里/CI 之间不可移植。

### 修复

- **未来时间戳的索引 marker 被判为「永远新鲜」。** `age < ttl` 对负数恒真,所以时钟回拨、容器时间、`tar` 保留 mtime、CI 缓存恢复产生的未来 marker 会让索引一直「新鲜」到墙钟追上为止。不可用的时间戳现在一律读作 unknown,而 unknown 必须是 stale。

- **索引刷新此前没有任何并发保护。** BMI 缓存早就用着 `platform/fs.cppm` 的跨平台 flock/LockFileEx,索引一个锁都没有 —— 并行 CI job 共享 `MCPP_HOME`、多个终端同时构建,就会并发重写同一棵树并并发写 marker。改为非阻塞互斥:**拿不到锁就跳过,不排队、不报错**(持锁者正在做的就是我们想要的事,排队只会把本 issue 要消除的症状原样复制一遍)。

- **项目级 env 下刷新永不打标。** `mark_known_indexes_refreshed` 在 `projectDir` 非空时整段早退,于是带自定义 `[indices]` 的工程刷新完全局索引却不留痕,`mcpp index status` 对这些机器永远显示 unknown。

### 新增

- **`mcpp index status` 增加 revision 列。** 索引自带内容身份 `.xlings-index-version`(artifact 分发把 rev 打进文件名:`mcpp-index-8d67478.tar.gz` → `8d67478`),mcpp 此前**零引用**。它是唯一能回答「两台机器/CI 缓存与本地是不是同一份索引」的信号,age 永远回答不了。按**不透明字符串**处理:子索引的值是日期版本号(`2026.7.30.1`)而不是 sha,探针实测,绝不解析。

- 依赖解析失败时附带索引身份与年龄(`index: local index 8d67478 (refreshed 12d ago)`)+ `mcpp index update` 建议 —— 变懒之后,「没这个包」和「你的索引是上个月的」必须能被区分开。

## [2026.7.30.2] — 2026-07-30

### 修复

- **依赖的全局缓存此前净收益为零 —— 命中也全量重编。** 命中的依赖产物由 `prepare_build` 直接拷进 build dir,而这些路径在 `build.ninja` 里仍然是 **compile edge 的输出**;ninja 对「输出存在但 `.ninja_log` 里没有该输出的命令行记录」一律判脏,而新 build dir 天然没有 `.ninja_log`。ninja 自己的话:

  ```
  $ ninja -C target/x86_64-linux-gnu/<fp> -d explain -n
  ninja explain: command line not found in log for obj/zutil.o
  ninja explain: obj/zutil.o is dirty
  ```

  于是每一个「命中」的 TU 都被重编一遍,而 CLI 照旧打印 `Cached <pkg>` —— 缓存只在「同一个 build dir 已经有 `.ninja_log`」时"生效",而那时本地产物本来就在。

  修法不是加 `restat`(log entry 根本不存在,restat 只在有 entry 时改写 mtime 判定),也不是给 compile edge 打 `generator = 1`(那会把「命令行变了要重编」整条规则关掉,用错误换性能)。命中的依赖**改发 `stage_file` 边、不发 compile 边、不发 scan/dyndep 边**:产物落在 compile edge 本来会产生的同一个路径上,所以链接行、消费者 TU 的 BMI implicit input、运行期部署边全都不变,变的只是「这些文件由谁产生」—— 而 ninja 从此有了可比对的命令行记录。

  状态行同时带上省下的 TU 数(`Cached compat.zlib v1.3.2 (15 units)`):光秃秃一个 `Cached` 能骗人三个月,一个必须与 ninja 实际跳过的边数吻合的数字骗不了。

- **`mcpp build --release` 之后裸 `mcpp build` 会 0.00s「成功」并交付 release 产物。** 与缓存无关的独立缺陷,同根于下面的 profile 轴:`.build_cache` 的条目**只按 target triple 去重**,而 fast path 的准入条件只挡显式 `--profile/--dev/--release`,挡不住裸 `mcpp build`(那恰恰是「我要默认 profile」的意思)。于是 fast path 拿着 release 的 `build.ninja` 跑,`build.ninja` 里写着 `-O2`,产物无 debug info。

  条目改按 `(target triple, resolved profile)` 去重,fast path 先用同一条纯规则(新的 `resolve_profile_name`,manifest 之外无输入)算出本次请求的 profile 再匹配;不匹配即当 miss 走完整 `prepare_build`。旧条目没有该字段 ⇒ 读成空 ⇒ 任何 profile 都不匹配 ⇒ 自愈,无需迁移。

- **`Finished release [optimized]` 是硬编码的。** 唯一调用点传字面量 `"release"`,`ui::finished` 又硬编码 `[optimized]`,所以 `--dev`(`-O0 -g`)也自称优化过的 release 构建。现在 profile 名来自本次真正解析出的 profile,描述符来自本次真正解析出的开关(`unoptimized + debuginfo` 等),没有调用方需要猜。

- **传递的 `path` / `git` 依赖被写进全局缓存。** 排除谓词在 **root manifest** 的 `dependencies`/`dev-dependencies` 里查该包并在 spec 为 path/git 时跳过 —— 但传递到达的包两个表里都没有,于是 `specIt == end()` 让谓词返回「不跳过」,本地源码被缓存,且 `indexName` 回落到默认索引(一个 workspace 成员 `B` 于是以 `mcpplibs/B@0.1.0` 的身份落在磁盘上)。它的源码可以在 `name@version` 不变的情况下改变,缓存键看不见这种变化。

  唯一可采信的证据改为**解析期记录的来源**(`DepCacheIdentity::sourceKind`,两个 push 点都在作用域内拿得到):非 `"version"` 一律不进缓存。判据方向与 `mcpp add` 的存在性门**相反** —— 那里「不可证伪就放行」,缓存这里「不能证明来自不可变的 xpkgs store 就不缓存」,因为这里的错误代价是静默的错误对象,不是被拒绝的命令。

  此前这个缺陷被上面第一条掩盖着(ninja 反正会重编);修好第一条之后它就是静默错误产物,所以两者必须同批。

### 变更

- **依赖缓存键:全工程指纹 → 每包 Merkle 键。** 旧键是整个工程的 fingerprint,而它的 flags 字段序列化了图里**每一个包,含 root** —— root 的包名、版本、`[build]` flags 都在里面。后果:改自己的版本号(`0.1.0` → `0.1.1`,实测 `3b8a8ae4fc217233` → `2138d7ce160e1154`)就让 std BMI 与**全部**依赖缓存整体失效;两个工程只要包名不同,即使依赖集与工具链完全一致,也一条都不共享。本机实测:26 GB / 1198 个指纹目录,`compat.zlib@1.3.2` 存了 162 份,`compat.x11@1.8.13` 73 份共 1.49 GB。

  新模块 `mcpp.build.cache_key` 按七个轴逐包成键:工具链身份 / 语言与方言 / **profile** / 包身份 / 该包自身的构建配置(含 features 折叠后的结果)/ **每个直接依赖的键(递归,Merkle)** / cache epoch。不含 root 的身份与 flags —— 实测 root 的 `[build] cflags/cxxflags` **不会**下发到依赖 TU,这正是跨工程共享成立的机制依据。

  F 轴之所以递归而不是「枚举上游的 public 接口」:GCC 把被导入模块 BMI 的 CRC 烙进导入者的 BMI,上游接口或 ABI 一变,旧的导入者 BMI 就 `module 'B' CRC mismatch` + `Bad import dependency`(手工三组对照实测:只改函数体通过,改签名/`-D` 改布局都硬失败)。可枚举清单必然漏项(上游 re-export 出去的传递模块接口在上游自己的 manifest 里根本看不出来),而失败模态是不对称的 —— BMI 轴取窄是编译器硬报错,`.o` 轴取窄是静默错对象。

  递归的代价是上游的**私有**变化会级联下游;对真正吃这个缓存的人群 ≈ 0:index 包的描述符按版本冻结,`B` 的键只能因版本 bump(那本就该让消费者失效 —— 它链接 `B` 的对象)或全图轴而变,而唯一能不改版本就动私有 flag 的 path/git 包整体不进缓存。

- **std 模块缓存键:全工程指纹 → std 自己的身份。** `stdmod.cppm` 写在产物旁边的 15 字段 metadata 一直就是正确完整的 std 身份,`metadata_matches` 一直在按它校验命中 —— 唯一错的是**目录名用的不是它**。本机实测代价:1014 个目录里只有 **15 个真身份**,16.10 GB(需要 ~0.5 GB),且 `mcpp version bump` 会重新 precompile 一次 std(几十 MB、十几秒)。(实现上有个自指要解:build commands 里含 cacheDir,而 cacheDir 由含它的 metadata 算出 —— 先用占位段生成一份规范化 metadata 算键,再用真目录生成落盘的那份。)

- **缓存布局迁到 `$MCPP_HOME/build-cache/v1/`,条目自描述。** `pkg/<index>/<pkg>@<ver>/<key16>/` 与 `std/<identity>/`。刻意不放 `$MCPP_HOME/cache` —— 那个名字已经归 `GlobalConfig` 的索引元数据缓存所有,而它的 reset 路径会整目录删除;把编译产物塞进别人会清空的目录里,会以「构建缓存有时会自己空掉」的形态浮现。`v1` 是布局版本段,所以换布局永远不需要迁移或删除旧树。

  每条目写 `entry.json`,记下**键的全部输入**;命中判定从「目录存在 + 文件齐」升级为「schema 匹配 ∧ 键匹配 ∧ 记录的输入与本次算出的输入**逐字段相等** ∧ 清单文件齐」。这是把 std 侧一直做对的事搬到依赖侧:此前依赖条目只有一份文件清单,所以怀疑命中错了的时候什么都审计不了。缺字段视为不匹配,**永不**因为 hash 相等就放行。

  旧的 `$MCPP_HOME/bmi/`(按全工程指纹分目录)**不读不写不自动删**:`mcpp doctor` 报出它的体积,`mcpp cache clean --legacy` 回收。它从来没产生过收益(见上面第一条),但删几十 GB 必须是用户的显式动作。

- **profile 成为失效轴。** `[profile.<name>]` 把开关落在 `buildConfig.optLevel/debug/lto/strip`,由 flags.cppm 变成 `-O<n>`/`-g`/`-flto`,而 `canonical_compile_flags` 只序列化 cflags/cxxflags/ldflags —— 于是 `--dev`、`--release`、`--profile dist` 三者**同一个 fingerprint**、同一个 `target/<triple>/<fp>/`、同一条缓存条目。

  **可感知的行为变化**:`target/<triple>/` 下从此每个 profile 一个哈希目录。好处是 dev↔release 来回切从「每次全量」变成增量,两个 profile 的二进制可以并存;代价是磁盘随实际使用的 profile 数增长(每个 build dir 带一份 staged std BMI,本机 `std.gcm` = 31,466,112 字节)。

- **缓存失效不再挂在 mcpp 版本号上。** 缓存键的兼容轴改用独立的 `kCacheEpoch`,只在缓存布局/键算法/staging 契约真的不兼容时递增。`fingerprint.cppm` 的 `MCPP_VERSION` 保持在 fingerprint 里(build dir 命名与本地增量归它管,宁可保守),但每次发版把整个缓存作废对纯 C 目标文件是过度失效。

### 新增

- **`--cache <mode>`:三种构建模式。** `global`(默认,读+写全局缓存)/ `local`(不读不写,所有依赖在本工程 `target/` 内编 —— 排障时一次性排除「是不是缓存的问题」,也给 CI 一个无共享的可复现基线)/ `off`(不读不写,并先清掉本次的 `target/<triple>/<fp>/` 做冷构建)。优先级 `--cache` > `MCPP_BUILD_CACHE` > `[build] cache` > `global`;无法识别的值会被报出来(`--strict` 下为错误),而不是静默回落到 `global`。

  `--no-cache` 保留为 `off` 的兼容别名。它的旧 help 文案「Force-clear target/ before building」两处不准:它清的是**构建目录**(`target/<triple>/<fp>/`)而不是整个 `target/`,而且名字与缓存无关。`mcpp run` / `mcpp test` 一并补上这两个 flag(此前它们连 `--no-cache` 都没有)。

  **`--no-cache` 的语义有一处收紧**:此前它只清构建目录、**仍然会回填全局缓存**;现在它等于 `off`,即**不读也不写**。想要「从零重编但仍然刷新缓存」的,用 `mcpp clean` 或 `rm -rf target` 后正常构建。这个收紧是为了让三个模式正交:一个叫 `off` 的模式还偷偷写缓存是说不通的。

- **`mcpp cache` 补齐到可运维。** `cache dir`(缓存到底在哪 —— 此前 `cache *`/`doctor`/`clean --bmi-cache` 各自解析根目录,而 config 的 reset 路径用 `GlobalConfig::bmiCacheDir`,两者可能不是同一个目录)、`cache gc --max-size <N>{MiB,GiB} / --older-than <N>{s,m,h,d}`(**真 LRU**)、`cache clean --deps|--std|--all|--legacy`、`cache list --json`、`cache verify`(逐条目校验清单与磁盘,残缺条目非零退出)。`cache info` 现在打印该条目的键输入 —— 怀疑命中错了时第一件想看的东西。

  `prune` 此前按**目录 mtime** 排序,而那只记录条目被**写入**的时间:一个每次构建都命中的热包,和一个一个月没人碰过的冷包一样「陈旧」。`entry.json` 的 `accessed` 由每次命中刷新(只重写 `entry.json`,**不动产物 mtime** —— 那些 mtime 参与 ninja 的 restat 判定),`gc` 按它排序。`cache clean` 开头那句 `remove_all(<root>/"deps")` 指向一个从不存在的路径(dep 条目在 `<root>/<fp>/deps`),是死代码。

  `gc` 刻意**不动 std 条目**:一份 std BMI 全机共享、重建要几十秒,为了腾一点磁盘赶走它是拿很多时间换很少空间。达不到容量预算时会明确说出来,而不是静默少删。

## [2026.7.30.1] — 2026-07-30

### 修复

- **[#311](https://github.com/mcpp-community/mcpp/issues/311) Windows 上 clangd 映射住 std BMI 会让整个构建报 `build failed`。** mcpp 把 staged std BMI 的路径写进 `compile_commands.json`,好让 clangd 解析 `import std;` —— clangd 于是把这个几十 MB 的文件 mmap 住;而 staging 步骤(`rule cp_bmi`)用 `powershell Copy-Item -Force` **原地覆写同一个文件**,Windows 拒绝替换带 user-mapped section 的文件(error 1224)。也就是说,mcpp 一边把这个路径交给别人读,一边在原地重写它。

  POSIX 侧看不见:GNU `cp -f` 在目标打不开时会 unlink 重建,POSIX 本身也允许覆写被 mmap 的文件 —— 所以 CI 一直全绿,只有 Windows 用户中招。

  staging 改为走 mcpp 自己的内部子命令 `mcpp stage`(形态对齐既有的 `mcpp dyndep`):**目标已等价就一个字节都不写**,否则先写同目录临时文件再 rename,再退化为原地覆写,失败按退避重试,最终失败时给出点名文件与可能持有者(clangd / 编辑器索引 / 杀软 / 上一次 `mcpp run` 还在跑的程序)的诊断。**绝不降级为 warning** —— staged BMI 过期或缺失会变成难以归因的 `module 'std' not found`,或者更糟:旧 BMI 配新 `std.o` 静默链接。

  「已等价」由**逐字节比较**判定 —— 无条件正确:内容相同就是不需要写。这个判断只在 ninja 已经认定 edge 脏了才会跑,所以代价可以忽略。(`--verify size` 保留给确知源是 fingerprint 作用域的调用方:build dir 与缓存目录共享同一个 fp,而 fp 已覆盖编译器身份/target triple/stdlib/std 源哈希/标准与方言 flag。但它**不是默认** —— 同一条 rule 还搬 DLL,而 PE 的节对齐让「真的重建了、大小却一样」十分常见。)dep BMI 缓存一直就是「已存在就不动」的(`bmi_cache.cppm`: *"Existing project outputs are left untouched"*)—— std staging 是全仓库唯一强制覆写的那一处,这个不对称本身就是缺陷。

  **verify 档位是 per-edge 的**:std BMI / `std.o` / `std.compat.*` 走 `--verify size`,Windows DLL 部署与 `runtime_alias` 走默认的逐字节比较。原因是判等要读目标就必须 open 它,而持有者可以连读都不给(Windows `FileShare.None` 映射 → open 即 `ERROR_SHARING_VIOLATION`);size 来自目录元数据、不需要 open。于是 #311 那条真实路径(clangd 映射 std BMI)**连排他锁都扛得住**,而可能过期的 DLL 仍逐字节把关 —— 前者靠 fingerprint 作用域保证等长即等价,后者没有这个保证。

  同一条 rule 也用于 **Windows 运行期 DLL 部署**,以及 Windows 上的 `runtime_alias`(PE 没有 soname 符号链接,别名就是刚建出来的 DLL 的副本),因此「往上一次 `mcpp run` 还加载着的 DLL 上覆写」这个同类失败一并治好。POSIX 的 `runtime_alias` 保持符号链接不变 —— 那里符号链接是语义,不只是写法。

- **重新 stage 一个未变的 std BMI 不再重编整张模块图。** staged BMI 是每个 importer 的 implicit input,而 staging rule 既不保留 mtime 也没有 `restat`,于是缓存侧 BMI 只要 mtime 变新(在下面那个缓存根缺陷下,**换个 cwd 跑就会发生**),所有 `import std` 的 TU 全部重编 —— 即使字节完全相同。

  修法是「不写字节」+ `restat = 1`。实测:`touch` 缓存侧 BMI 后,只有 staging edge 重跑,`main.cpp` 不再重编,下一次构建回到 `no work to do`。

  一条记录在案的实现约束:**跳过时对 mtime 的任何触碰(包括对齐到 src 的 mtime)都会让 restat 失效并重新引发级联** —— ninja 的 restat 只把「mtime 未被命令改变」的输出视为从未需要构建。所以跳过路径不动任何时间戳。

- **私有 glibc 的 strip 不再被「组合出的显式覆盖」绕过。** `process.cppm::merged_environ` 会把继承来的 `LD_LIBRARY_PATH` 里的私有 glibc payload 条目剥掉,但**显式 `extra` 覆盖是原样采用的**;而 `env::prepend_path_list` 组合该覆盖时,把继承值(含毒)整段追加了进去 —— 于是 strip 恰好在它唯一有用的场景下失效:嵌套的 `mcpp run` → `mcpp test` 链里,子工具拿到一个**版本不匹配**的 libc.so.6,在动态链接器里 main 之前 SIGSEGV(签名:一行裸 `__vdso_time`)。

  修法是把判据下沉到 `mcpp.platform.env`(路径列表组合的所在地),并让 `prepend_path_list` 只清洗**继承来的尾部**:调用方显式传入的 payload 目录必须保留 —— 那正是沙箱二进制需要的那一条。PATH 不受影响。

  这个缺陷与 #311 无关,是排查 e2e 156 在本 PR 上失败时找出来的:两次 CI 恢复了**不同的 sandbox 缓存**(`…-01baa227…` vs `…-0e74cc64…`),payload 版本集不同,于是同一个潜伏缺陷只在一侧显形。本改动前该测试的绿灯取决于「毒化的 payload 版本恰好与工具期望的一致」。


### 变更

- **BMI 缓存根统一为 `$MCPP_HOME/bmi`。** `toolchain/stdmod.cppm` 的 `default_cache_root()` 是 home 解析逻辑的一份私有拷贝,自 v0.0.1 起一字未改:**没有 Windows 的 `USERPROFILE` 分支,也没有 self-contained 安装探测**。后果是 Windows PowerShell(不设 `HOME`)下 std BMI 缓存落进**当前工作目录**的 `.mcpp-bmi/`,而 dep BMI 缓存在 `%USERPROFILE%\.mcpp\bmi` —— 一个缓存两个根,其中一个还随 cwd 漂移(从子目录跑就重编一次 std);release tarball 形态的安装在 Linux 上同样分家。

  新增叶模块 `mcpp.home` 作为唯一解析器,`config` / `stdmod` / `prepare` 的 git 缓存,以及 `doctor` 里另外两份拷贝(其中 `self init --force` 那份在 self-contained 安装下会去删错的树)全部收敛过来。单测锁死 `default_cache_root() == mcpp::home::bmi_root()`。

  **升级影响**:Windows 用户与 self-contained 安装的用户首次构建会重新编一次 std 模块(10–60 s);遗留的 `.mcpp-bmi/` 不再使用,`mcpp doctor` 会指出它,可手动删除。

- **`FAILED: <target>` 不再被输出过滤器整行丢掉**,归一成 `failed: <target>` 保留。#311 的报告读不出「失败的是 BMI staging 而不是编译」,一半原因就是这行被丢了。同时把 mcpp 自身的可执行路径纳入命令行前缀集合,于是被回显的命令行被过滤、mcpp 打印的诊断保留。

- **`mcpp new` 生成的 `.gitignore` 加上 `.mcpp/`**(per-project xlings sandbox,以及解析不出 MCPP_HOME 时的本地 BMI 缓存)。

## [2026.7.27.1] — 2026-07-27

### 变更

- **版本号改为日期格式 `YYYY.M.D.N`。** 与 xlings 生态对齐(xlings 于同日从 `0.4.70` 迁入)。月/日不补零。

  第 4 段的约定:**`.0` 保留给正式版本 / 稳定版本,日常迭代默认从 `.1` 开始** —— 一天内可以有若干次常规发布,`.0` 这个槽位只在该版本被认定为正式 release 或稳定版时使用。

  跨方案的序是单调的:`0.0.109` < `2026.7.27.1`,第一段由 `0` 变 `2026`,不存在回退。

### 修复

- **[#291](https://github.com/mcpp-community/mcpp/issues/291) 私有 glibc payload 不再无条件出现在运行目标的 `LD_LIBRARY_PATH` 里。** 该变量会被**整棵进程子树**继承。当运行目标是个会 shell out 的程序(例如课程 provider 调 `popen("mcpp test ...")`)时,`/bin/sh` 是**宿主二进制** —— 它的 `PT_INTERP` 烙死在文件里,装载它的永远是**宿主 ld.so**,而这个变量却把 **payload 的 `libc.so.6`** 递给它。

  glibc 的 libc 与 ld.so 之间通过 `GLIBC_PRIVATE` 版本锁定(实测:payload `libc.so.6` 对 `ld-linux-x86-64.so.2` 有 `GLIBC_PRIVATE` 依赖),二者必须同一次构建。于是**只要宿主 glibc 与 payload 不同版本**,shell 就在 `main` 之前死于装载器内的 SIGSEGV —— stdout 全空,没有任何诊断。报告者是 Ubuntu 22.04(glibc 2.35)对 payload 2.39。

  注意这**不是**「构建机不同导致 ABI 不兼容」:它是纯粹的版本错配,任何宿主 glibc ≠ payload 的用户都会中招。也正因为版本相同就不复现,它一直没被发现。

  payload 目录是 `LD_LIBRARY_PATH` 里**唯一不同时出现在可执行文件 RUNPATH 中**的一项(`flags.cppm` 刻意把它排除,以保持静态/musl 链接干净)。它存在的唯一理由是:被 `dlopen()` 的库其自身的 DT_NEEDED 闭包**不会**查主程序的 RUNPATH。因此现在只在构建确实存在这类依赖库时才注入(`depRuntimeLibraryDirs` 非空)——真实的 host-GL 透传场景走 `compat.glx-runtime` 的 `[runtime] library_dirs`,正好落在这个条件内,行为不变;而零依赖的二进制不再拿到它。

  `process.cppm` 的 `strip_private_glibc` 早已保护 mcpp **自己的**子进程,但它够不到再外一层:变量是 mcpp 有意设给目标的,目标之后再 fork 什么已超出 mcpp 的控制 —— 能控制的是**不必要时就不发**。

  e2e 166 双向锁住(零依赖工程必须拿不到、有 `[runtime] library_dirs` 的工程必须拿得到)。它断言的是**发出的环境变量**而非「shell 是否崩溃」:后者在宿主与 payload 版本相同的机器上会因为错误的理由通过,那正是这个 bug 长期存活的原因。

- **4 段版本号在比较时被静默截断,致 E0006 索引底线检查失效。** `version_req::Version` 原本是严格三段,`parse_version("2026.7.27.1")` 解析出 `{2026, 7, 27}` 后**丢弃第 4 段且不报错** —— 同一天内的所有版本互相比较相等。

  后果落在 `pm/index_contract.cppm`:索引写 `min_mcpp = "2026.7.27.5"`、用户跑 `2026.7.27.1`,两者比较相等,`have >= need` 成立,**底线检查放行**。用户拿着不够新的 mcpp 去读新索引,得到的是描述符读取返回空这类难以归因的次生故障 —— 而挡住这种情况正是该检查存在的唯一理由。

  修法是把 `Version` 扩到 4 段,并新增 `components` 记录源串实际写了几段。两条约束:比较**只看 4 个数字**(`components` 若参与比较,`"1.2"` 就不再等于 `"1.2.0"`);`str()` 必须能回写第 4 段 —— 它是**载荷性的**,`pm/resolver.cppm` 用它重建已解析的依赖版本串,该串会流向 lock 文件与 xlings wire 地址,而 `.0` 结尾的版本一旦塌成三段就会指向一个不存在的索引 key。既有三段依赖的解析逐字节不变。

### 维护

- **所有 xlings pin 升至 `2026.7.27.2`,并加机器校验。** `src/xlings.cppm` 的 `pinned::kXlingsVersion` 现为唯一真源,`.github/tools/check_version_pins.sh` 强制 `.github/` 下全部 16 个 pin 点与之一致,并同时校验 mcpp 自身版本在四处的一致性。

  此前靠常量上方一句「keep in lock-step with release.yml / cross-build-test.yml / ci-linux-e2e.yml」的注释人工同步,而**那个清单本身就是不全的** —— 漏掉了两个 composite action,CI 沙箱因此在 0.4.30 上静默跑了数周。落实检查时又找出三处从未被记录的 pin(`release.yml` 里硬编码的 aarch64 xlings tarball 字面量)和三处落后的 bootstrap pin(`ci-fresh-install.yml` 的 `v0.4.38`×2 / `v0.4.51`)。

## [0.0.108] — 2026-07-26

### 修复

- **Windows:显式 ninja 目标集不再撑爆命令行(0.0.104 起的回归)。** `mcpp test` 会把每一个共享前置(除测试自身 main 外的全部编译单元 + 非测试链接产物)列为 ninja 目标,好让包内源码出错时报**一次**包级错误,而不是 N 次雷同的逐测试编译失败。对大包来说这就是几千个对象路径 —— FFmpeg 的 2281 个编译单元拼出 **50,781 字符**的 argv。Windows 把 argv 合并成单条命令串交给 cmd.exe,而后者上限 **8191 字符**,于是命令**根本没有执行**:返回的是 cmd.exe 的裸 127,ninja 和 mcpp 都没有机会打印任何东西。

  症状因此极难归因:mcpp-index 的 Windows CI 自 0.0.104 起在 `ffmpeg` 成员上失败,日志里最后一行是无关的下载进度条,既没有 `build failed` 诊断,`target/.build_cache` 也没写出。它是全仓唯一大到能触发的成员,`mcpp build` / `mcpp run` 走 `default`(不带目标参数)则始终正常。

  修法是把目标集合写进 build.ninja 的一条 phony 聚合边,命令行只留一个词。清单文件没有长度限制,ninja 仍在**一次调用**内构建整个集合,并行度不变。e2e 164 锁住该机制。

  与 0.0.107 修掉的 soname 别名回归**同源**:都来自 0.0.104 引入的"显式 ninja 目标"([#274](https://github.com/mcpp-community/mcpp/pull/274))—— 一处设计改动,两个只在特定条件下现形的症状。

## [0.0.107] — 2026-07-25

### 修复

- **`mcpp test` 不再漏建共享库的 SONAME 别名(0.0.104 起的回归)。** 声明了 `soname` 的共享库产物写作 `bin/libX11.so`,但记录的 SONAME 是 `libX11.so.6`,链接器解析传递 `NEEDED`、加载器启动程序时找的都是后者 —— 别名不是附属产物,而是**任何链接该库的目标的前置条件**。此前别名是一条无人依赖的独立 ninja 边,只能经 `default` 到达;0.0.104 的 test 能力批次([#274](https://github.com/mcpp-community/mcpp/pull/274))让 `mcpp test` 改为显式指定 ninja 目标以隔离逐测试编译,于是这条边被静默跳过。

  症状离根因很远,这也是它潜伏三个版本的原因:消费者链接期报 `libX11.so: undefined reference to xcb_connect`(伴 `libxcb.so.1 ... not found`),或测试二进制以 `exit 127` 退出。`mcpp build` / `mcpp run` 走 `default`,一直正常,所以只有以 `mcpp test` 驱动的工程会中招 —— mcpp-index 的 CI 正是如此,`gui-stack` / `imgui-module` / `imgui-window` 三个成员自 0.0.104 起持续失败。

  修法是把别名挂到消费者的隐式输入上(`plan.cppm` 的 `append_direct_shared_deps`),与被链接的 `.so` 并列。无论 ninja 的目标是 `default` 还是某个测试二进制都会生成,且不会多编译任何东西。e2e 64 补了 `mcpp test` 一段覆盖此路径 —— 它此前只覆盖 `build` + `run`,正是缺口所在。

## [0.0.106] — 2026-07-25

> 落地 **SPEC-001**(`docs/specs/package-identity.md`)—— 包身份的规范形态。0.0.105 为修 #278 引入的「`name` 必须写成完全限定名」是**编码约束而非设计规则**:它的唯一成因是 mcpp 构造安装目标时丢弃了已读到的字面 `name`、改用 `<ns>.<短名>` 重新渲染一遍。本版本改为直接使用字面值,规范形态回归 **`namespace` 承载层级、`name` 是单一原子段**。配套 xlings 0.4.69([#381](https://github.com/openxlings/xlings/issues/381),索引改按 `(namespace, name)` 建键)。

### 新增

- **规范文档目录 `docs/specs/`**:存放规范性文档(语义、约束、匹配机制),每条规则标注实现状态,与使用文档 `docs/*.md`、设计文档 `.agents/docs/*.md` 分工明确。首篇 **SPEC-001** 覆盖 `package.namespace`/`package.name` 形态、`[dependencies]` 四种书写文法及其候选阶梯、完整匹配流程、派生量公式与端到端示例。
- **描述符文件名自由**:描述符按**声明的身份**被发现,文件叫什么都行。推荐文件名仍作为**快路径**优先探测,全部落空时才回落到按身份扫描 `pkgs/**/*.lua` —— 符合推荐命名的索引**零扫描开销**。这补齐了 identity-first 解析长期只兑现「验证」半边、「发现」半边受固定候选文件名约束的缺口。
- **同一索引内同短名不同命名空间的包各自可寻址**:`(alpha, widget)` 与 `(beta, widget)` 共存于一个索引,分别安装到 `alpha-x-widget` / `beta-x-widget`。需要 xlings >= 0.4.69。

### 变更

- **`package.name` 规范形态改为单一原子段**,层级一律放 `namespace`:`namespace = "chriskohlhoff", name = "asio"`。**已发布的完全限定拼写(`name = "chriskohlhoff.asio"`)仍被接受**,前缀会被剥离后再判定 —— 现网全部描述符无需改动即可继续工作。反过来,`namespace = "mcpplibs", name = "capi.lua"` 这类**短名仍带点**的写法被拒绝,因为它描述的是一个没人声明过的命名空间。
- **安装目标改为 `<namespace>:<字面 name>@<版本>`**。冒号前缀是包的命名空间(xlings 的 *effective namespace*),不是索引名 —— 这正是同索引同短名得以消歧的原因;无命名空间的上游包用裸字面名。
- **身份归一化不再 split-on-last-dot**:身份就是描述符声明的两个字段。旧规则会从 `name` 反推命名空间(`ns="a"` + `name="a.b.c"` 静默变成 `(a.b, c)`),现在改为拒绝而非猜测。
- **xlings 依赖升到 0.4.69**(`kXlingsVersion` 与 release/CI 的 `XLINGS_VERSION` 同步)。

### 修复

- `mcpp xpkg parse` 与安装路径的 `name` 形态校验语义随规范反转,共用同一谓词,lint 与运行期不会漂移。

## [0.0.105] — 2026-07-25

> 包身份口径双侧收敛(#278)。事故:mcpp-index 把 `chriskohlhoff.asio` 的 `name` 从 `"chriskohlhoff.asio"` 改成 `"asio"`(namespace 不变),lint 全绿,三个平台的 workspace job 跑满 20~58 分钟后全挂 `E_NOT_FOUND` —— 描述符能解析、能过 mcpp 的身份闸门,却没有任何消费写法能装上。根因是身份归一化(容忍三种拼写)与安装目标构造(只支持一种)口径断层,契约只写在注释里、无人执行。设计见 `.agents/docs/2026-07-25-issue278-descriptor-name-form-canonicalization-design.md`。

### 破坏性变更

- **裸依赖名不再解析到第三方命名空间的包。** 命名空间缺省时,`[dependencies]` 里的裸名**只**解析三类:`mcpplibs`(默认)、`compat`(包装)、无 `namespace` 声明的上游包。此前裸名会跨命名空间命中(例如裸 `tensorvia-cpu` 能装上 `aimol` 下的包),现在必须写全:`"aimol.tensorvia-cpu" = "…"` 或 `[dependencies.aimol] tensorvia-cpu = "…"`。
  取舍理由:全域按名发现的便捷性换来三条稳定性损失——同名包的裁决依赖索引优先级(而用户 `[indices]` 添加的索引之间**无全序**)、**新增一个索引可能悄悄改变既有依赖解析到的包**(供应链隐患)、同一份 `mcpp.toml` 在不同机器上可能解析到不同包。依赖解析的可复现性优先于书写便捷性。
  迁移无需查文档:失败时 mcpp 会扫描索引并直接给出应当改写成的那两行(见下)。

### 新增

- **INV-NAME 校验(`mcpp xpkg parse`)**:描述符声明了非空 `package.namespace` 时,`package.name` 必须是完全限定名(以 `<namespace>.` 开头),否则报错退出。索引是以 `package.name` **字面值**为键的扁平空间,而 mcpp 按 `<ns>.<short>` 寻址,两者不相交即永久不可安装。诊断直接给出应写的字面量(`fix: name = "chriskohlhoff.asio"`),`--json` 同步 `error` 字段供索引 CI 机读。mcpp-index 的 CI 本就跑 `mcpp xpkg parse pkgs/*/*.lua`,免费获得秒级防护。
- **`mcpp xpkg parse --allow-split-name`**:跳过 INV-NAME 检查。xlings 原生索引(xim-pkgindex、-scode)里 `package.namespace` 是**安装目录分类**(`config`/`scode`/`awesome`)而非包命名空间,索引按裸 `package.name` 建键,split 形式在那个世界里是正确的——这些树用此开关 lint。
- **运行期 fail-fast**:`mcpp build` 在构造安装目标**之前**用同一个谓词校验手上已有的描述符(零额外 I/O),把"三平台一小时后的 E_NOT_FOUND"变成秒级自解释失败。lint 与运行期共用一份判定,不会再各自推导。已装旧快照的路径降级为 warning,让"本机绿、干净 CI 红"的遮蔽陷阱可见。
- **依赖解析失败的 did-you-mean**:候选全部落空时(且**仅**在此时)扫描索引,若该短名存在于其他命名空间,直接列出 FQN 与两种可直接抄写的正确写法。该扫描是**纯诊断**——结果只进错误文案,绝不回灌解析、lockfile 或安装层(否则就退化成被否决的全域模糊匹配)。
- **`mcpp emit xpkg --namespace <NS>`**:为归档场景提供命名空间,无需改 `mcpp.toml`。

### 修复

- **`mcpp emit xpkg` 不再生成破损雏形**:此前只写裸 `name`、完全不输出 `namespace`,维护者归档进命名空间索引时手补一行 `namespace = "<org>"`,那一刻描述符就变成无法安装的 split 形式(`aimol.tensorvia-cpu` 正是这么来的,文件头还留着"AUTO-GENERATED, do not edit by hand")。现在 `[package] namespace` 非空时同时输出 `namespace` 与 FQN `name`;为空时给出明确警告,说明不要事后手补。此修复在 2026-06-26 设计 §4.5 里就已写明,一直未落地。
- **依赖候选全部落空时不再静默回退**:此前会退到第一个候选并把 mcpp **自己编造的**命名空间当作结论继续跑,失败被推迟到下载/安装阶段,错误文本里还带着用户从未写过的命名空间。现在当场失败并列出试过的每一个身份。
- **discovery 档不再泄漏空命名空间(P3)**:`(∅, name)` 命中后写回的是**描述符声明的**命名空间,而非候选的空值——空命名空间此前会流进 lockfile 与安装层。无 `namespace` 声明的上游包(`opencv`/`musl-gcc`)保持空命名空间,那是它们的合法身份。

## [0.0.104] — 2026-07-24

> `mcpp test` 能力批次(两轮):逐测试编译隔离、子目录路径命名、过滤器、JSON 输出——四项均为通用能力(cargo/ctest 同形),首个下游消费者是 d2mcpp「练习即测试」重设计(见 d2mcpp 仓 `.agents/docs/2026-07-23-exercises-as-tests-design.md` §4,验收标准即出自该文档)。实施计划见 `.agents/docs/2026-07-23-test-isolation-json-plan.md`。

### 新增

- **`mcpp test` 逐测试编译隔离**:两阶段构建——Phase A 先建包级共享前置(全部非测试 main 的编译单元 + 非测试 link 产物),失败是**包级错误**(报 build failed,绝不渲染成 N 个红测试);Phase B 每个测试作为独立 ninja goal 构建,编译失败只标记**该测试** `FAIL (compile)`(诊断按测试分组输出到 stderr),其余照常编译运行。此前一个编译不过的测试会让整轮 `error: build failed` 零执行。
- **测试按 `tests/` 相对路径命名**:`tests/00-a/0.cpp` → `00-a/0`,子目录下同名 stem 不再冲突(此前直接 `duplicate test name` 硬错);平铺布局名字不变。
- **`mcpp test <pattern>`**:按路径名子串过滤要构建/运行的测试。过滤只作用于构建/运行阶段——计划始终含全部测试,`compile_commands.json` 保持完整(clangd 依赖)。无匹配时报错退出码 2。
- **`mcpp test --message-format json`**:NDJSON 输出,逐测试一条记录流式发射(`test`/`status`=`pass|compile_fail|run_fail`/`exit_code`/`signal`/`compile_output`/`run_output`),包级失败单独 `{"error":"package",...}` 记录,末行 `{"summary":...}`;stdout 纯协议流,人读输出全部静默。供 CI/IDE/d2x Provider 消费。
- **`[build].flags` glob 覆盖测试 TU**:glob 指名文件,是 source 还是 test 是正交的——匹配的条目经既有 per-target flag 通道(#131)挂到合成测试 target 上,per-test 编译选项从此有 toml 承载。配套:死 glob 警告改为「磁盘上无文件匹配」才触发(此前只数被扫描的 source,指向 tests/ 的合法 glob 会被误警)。

### 新增(批次二,设计评审见 `.agents/docs/2026-07-24-mcpp-test-design-review.md`)

- **Phase B 并行化**:逐测试隔离改为「keep-going 全量预构建(-k 0,跨测试并行)+ 逐测试缓存命中验证/失败重试取诊断」——语义不变,49 测试全量墙钟 29s → 3.7s。
- **`mcpp test --list`**:只枚举(可过滤的)测试,不解析工具链、不构建;`--message-format json` 输出 `{"test":…,"main":…}` 逐行记录 + total 汇总,坏文件同样可列出。供 d2x Provider 等工具做单一真相源发现。
- **`mcpp test --timeout <secs>`**:每测试运行截止,超时 SIGKILL 并计为 `FAIL (timeout)` / JSON `"timed_out":true`(POSIX;Windows 暂为尽力而为,不生效)。
- **JSON 记录增加 `duration_ms`**(该测试构建+运行墙钟);schema 只增不改。
- **信号退出码规范化**:`WIFSIGNALED → 128+WTERMSIG`(shell 惯例)。此前返回原始 wait status——SIGSEGV 仅因 core-dump 位碰巧显示 139,SIGTERM 死亡会伪装成 `exit 15`;JSON 的 `signal` 字段推导从未可靠触发。属 bug 修复。

### 修复

- **#273 沙盒围栏**:post_install 的所有改写者(`patchelf_walk`/`fixup_gcc_specs`/`fixup_clang_cfg`)以显式信任根(`cfg.registryDir` canonical 化一次后穿透)逐文件设防——物理位置(符号链接解析后)在根外的一律拒绝改写并 fail-closed。修复既有入口 guard 的三处残余缺口:error_code 复用导致的错误掩蔽、裸字符串前缀无组件边界(`registry-evil` 可穿过)、binutils 兄弟目录 walk 不在 guard 覆盖内。`13_toolchain_pin.sh` 的 symlink 种子保留为金丝雀。单测 test_post_install_containment 覆盖事故拓扑。
- **嵌套 mcpp 的 `LD_LIBRARY_PATH` 段错误**:外层 `mcpp run` 为其子进程指向私有 glibc payload 的 loader 路径,子进程再 spawn mcpp 时(如课程 Provider 驱动 `mcpp test`),毒化值继续流入内层 mcpp 的工具子进程——sandbox ninja/gcc 加载错配 libc 后在动态链接器里段错误(残片签名 `__vdso_time`)。现在 `merged_environ` 从继承的 `LD_LIBRARY_PATH`/`DYLD_LIBRARY_PATH` 里**只剥离** `xim-x-glibc` payload 条目:用户自己的条目保留,per-child 显式 override 一如既往优先。下游(d2x `platform.cppm`、d2mcpp `runner.cppm`)的 `unsetenv` workaround 可随本版删除。

### 备注

- e2e 新增 152(子目录命名)/153(隔离与包级归因)/154(过滤器)/155(JSON)/156(嵌套 loader 路径免疫)/157(测试 TU 吃 glob flags + 死 glob 判定)/158(信号退出码+duration)/159(--list)/160(--timeout)。
- 首个下游消费者已完成端到端接入:d2mcpp「练习即测试」迁移(104 练习 zh/en 52/52 全绿)+ d2x checker 引导链路,全程使用本分支 musl 静态二进制。
- docs 措辞修正:"(gtest style)" → 框架无关表述;记录合成测试名含 `/` 的命名豁免(zh+en)。
- `BuildOptions::ninjaTargets`(构建计划子集)为支撑性通用接口,空 = 原行为。
- cross-build CI 的 wine 安装改为缓存 .deb 依赖闭包(首跑回填,命中免 apt update/下载)。
- musl 静态构建(`--target x86_64-linux-musl`)已验证:五个新 e2e 全绿;静态 mcpp 本体对 loader 毒化免疫,与上述修复共同覆盖嵌套链路的两端。

## [0.0.103] — 2026-07-22

> #267/#269:索引侧健壮化一批——mcpplibs 索引 URL 组织迁移(不再依赖 GitHub 重定向)+ 采纳 xlings 0.4.68 per-repo artifact 来源(索引同步不再硬依赖可用的 git)。设计见 `.agents/docs/2026-07-22-issue267-269-index-artifact-and-org-migration-design.md`。

### 修复

- **mcpplibs 索引 URL 仍指向已迁移的旧组织**(#267-A):索引仓已迁 `mcpplibs/mcpp-index`,mcpp 4 处硬编码旧 `mcpp-community` URL 全靠 GitHub 仓库重定向才能工作——旧名一旦被再次占用即静默指向错误内容。新/旧 URL 与 artifact base 收敛为 `mcpp::config` 三常量;`canonicalize_legacy_index_names` 导出并承担"URL 归一→名字迁移→artifact 填充→去重"单循环(**URL 归一先行**,老配置的名字迁移仍命中、新旧条目在去重处折叠);存量安装经既有文本迁移钩子治愈(config.toml 与 registry `.xlings.json` 的 URL 就地替换),publish Fork 提示与 docs 链接同步。

### 新增

- **采纳 xlings 0.4.68 per-repo artifact 来源**(#269,#267-B):默认 `mcpplibs` 条目(config.toml 模板 + 内存级默认)声明 `artifact = xlings-res/mcpp-index`,`source = "git"` 为显式退出口;seed 管线由 `(name,url)` pair 升级为 `SeedRepo{name,url,artifact,source}`,非空才发射——无 artifact 的仓输出逐字节不变(测试锁定)。存量 registry `.xlings.json` 唯一治愈通道是文本迁移:URL 归一后就地注入 artifact 字段,幂等闸=res base 已出现即跳过,双间距变体覆盖 mcpp/xlings 两个写者,`subos`/版本绑定等无关状态逐字节保留(**不整文件重生成**)。旧 xlings(<0.4.68)安全忽略新字段,发布端 `xlings-res/mcpp-index` 布局实测零改动。
- **项目级 `[indices]` artifact/source**(#269 可选项):`IndexSpec` 增两字段,mcpp.toml 与 config.toml `[indices]` 长格式同步解析,经项目 seed 透传;`artifact_applicable()` 编码设计规则——**rev/tag/branch pin(及本地 path)强制 git**(artifact 通道只跟 latest pointer),声明了 artifact 但不适用时告警而非静默同步错误版本。
- **捆绑 xlings pin 0.4.67 → 0.4.68**(release/cross-build/e2e 三 workflow):0.4.68 携 openxlings/xlings#377(自定义 index artifact)/#380(shim env 去重)。陈旧无消费的 `kXlingsVersion`(0.4.51)对齐至 0.4.68 并由 `mcpp self env` 打印,常量不再能静默漂移。

### 备注

- e2e 新增 151:fresh init 播种新 URL + artifact;老 org URL/无 artifact 的存量 config.toml 与 `.xlings.json`(pretty/compact 双间距)就地治愈且幂等,无关 `.xlings.json` 状态保留。
- CN region 对象形态(`{"GLOBAL":..,"CN":..}`)待 gitcode 侧 `xlings-res/mcpp-index` 镜像仓真实部署后再扩(设计文档 P5),避免声明 404 base 白付探测。

## [0.0.102] — 2026-07-22

> 四条 issue 一个批次:#261 windows 命令行长度、#257 clang 依赖跟踪缺口、#258 条件段表达力、#254 host/target 双轴不自洽。贯穿主线是**同一决策不许两处推导**,以及本批次新立的第二条不变量**失败必须响,不许静默降级**。设计见 `.agents/docs/2026-07-22-v0.0.102-batch-254-261-design.md`,issue 裁决见 `.agents/docs/2026-07-22-issue-triage-254-261.md`。

### 修复

- **windows scan-deps 撞 8191 字符上限**(#261):clang 扫描规则此前用 shell 重定向产出 P1689 JSON,ninja 在 windows 走 CreateProcess 不解释 `>`,于是整条命令被 `cmd /c` 包裹——而 cmd.exe 的命令行上限是 8191,只有 CreateProcess 的 1/4。改用 `clang-scan-deps -o`(LLVM 17+,两个自带工具链均实测可用),重定向与包裹一并消失,与 GCC 的 `-fdeps-file=`、MSVC 的 `/scanDependencies` 三条分支形态统一。`cmd /c` 自此在全仓 ninja 规则中绝迹。
- **windows 编译/扫描命令行无长度兜底**(#261):`local_include_flags()` 每依赖一个 `-I`、无上界,而 `cxx_module`/`cxx_object`/`c_object`/`asm_object`/`cxx_scan` 全部内联该载荷;扫描命令包住编译命令,只是恰好先炸。把 #247 给链接规则的 response file 推广到所有携带无界载荷的规则(gcc/clang 驱动与 cl.exe 均展开 `@file`,clang-scan-deps 会把 `--` 之后的 `@file` 透传给驱动;NASM 因为拼写是 `-@ file` 而排除)。顺带把 `escape_flag_path` 改用 `generic_string()`——这是 #247 那个坑往下一层:response file 内容按 GNU 文法分词,反斜杠是转义符,windows 的 `-I` 路径一旦离开命令行就会丢分隔符。POSIX 逐字节不变。
- **clang 路径 purview `#include` 不触发重建**(#257):编辑模块接口 purview 内 `#include` 的文件后,构建静默复用陈旧 BMI,导入方对着旧接口编译——最差的一类失效,错误结果看起来像一次正常的增量构建。根因是 0.0.97 把两个决策捆在一个谓词里:**是否发 depfile** 与 **是否剥离 GCC `-fmodules` 附加的 reversed make-rules**。实测两个自带工具链,clang 的 module-TU depfile 就是一条普通规则(`x.o: x.cppm ops.inc`),没有任何需要过滤的东西——当年那道闸在防一个不存在的形状,代价是把与它捆在一起的正确性契约一起关掉了。现拆为 `posixDepfile`(所有 POSIX 非 MSVC)与 `needsGnuModuleFilter`(仅 GCC)。同时补上同一处不对称的另一半:`c_object`/`asm_object` 此前在**任何**工具链上都没有 depfile。windows 非 MSVC(mingw gcc / 托管 clang)仍无 depfile(GCC 过滤器依赖 awk),但现在经 `diag::degraded` 明确上报影响,不再静默。
- **xpkg per-OS 段按宿主而非目标拼接**(#254):per-OS 段的 sources/flags/deps 与 xpm 版本/资产表全部按 `xpkg_platform` 这个**编译期宿主常量**选取,而 `[target.'cfg(...)']` 按**解析后的目标**求值——同一决策两处推导。交叉编译时依赖包因此被拼进宿主那条腿。原生构建 host == target 恰好掩盖了它,所以三平台 CI 从未发现。

### 新增

- **`mcpp::diag` 统一降级/告警通道**:`degraded()` 强制填写 `impact`——作者必须回答"用户会因此遭遇什么",而这正是每一个静默降级 bug 当年缺的那句话。记录按整条载荷去重、报告即渲染(告警与 `ui::status` 的交织顺序、以及提前返回前已报内容都不变),`--strict` 提升策略收敛到单点(此前在 `prepare.cppm` 里 copy-paste 了 5 处)。告警内容首次可单测。`prepare.cppm` 的 8 处裸 `println(stderr, "warning: ...")` 已迁入;渲染仍走 `ui::warning`,输出逐字节不变。
- **`[target.'cfg(...)'.build]` 支持 per-glob `flags` 与 `include_dirs`**(#258,xpkg `target_cfg` 同步):此前 `sources` 可按 OS 条件化而 `flags` 不能,于是一份覆盖三 OS 的 manifest 必须让每个 OS 都看到另外两个 OS 的 flag 条目,而它们按构造必然零命中。vendored-opencv 移植为此付出 **703 个 stub 文件**(唯一用途是给 windows TU 制造 OS-唯一路径好让全局 flag 表 key 上去)、32 条指向它们的 glob,以及每次构建 ~23 条结构性死 glob 告警。条件条目追加在 base 之后,GNU last-wins 使**撤销**可表达(windows 需要 `-UHAVE_UNISTD_H` 对抗 base 的 `-D`,而无条件覆盖层做不到——`-U` 反条目自身也需要按 OS 条件化,递归回同一缺口)。死 glob 告警由**结构**消除:不匹配当前 OS 的条目根本不进 `globFlags`,与 #253 在 feature 轴上的做法同构;issue 里提的 `optional = true` 逃生口**明确不做**,那会成为第二套抑制机制。
- **`mcpp.platform.axis`:host / target 两轴成为不同类型**(#254):互不可转换,且都不能由裸字符串构造;API 声明自己要哪一轴,调用点必须**指名**自己给的是哪一轴。`synthesize_from_xpkg_lua` 的平台参数去掉宿主默认值改为必填——静默默认正是这个 bug 得以存活的方式。三段 triple 与 xpkg 的词汇差异("macos" vs "macosx")收进 `TargetPlatform::for_os`。分类:依赖包 manifest 合成与版本/资产选择走 **target**;工具链版本列举走 **host**(其注释本就写明了理由);`--all-os` lint 走刻意起得别扭的 `for_lint_of()`。
- **`BuildInputs` 类型**(#258 的架构面):cfg 轴与 feature 轴此前各自手挑可条件化的字段子集,**且挑得不一样**(cfg 拿 cflags/cxxflags/ldflags/sources,feature 拿 sources/defines/flags)。"哪些构建输入可被条件化"这一决策被提炼成一个**类型**而非一张要靠人记得更新的表。入选判据两条:合并语义是**追加**;消费点在条件合并**之后**。据此排除选型轴(`target` 用来*选定* triple,而谓词要靠该 triple 求值——构造性循环)与策略标量(需 last-wins,是另一场设计);`generatedFiles` 因为是写磁盘的**副作用动作**而非输入、`featureDefines` 因为是沿 Public 边**传播的接口贡献**而非私有构建输入,各自按范畴排除。`BuildConfig` 以**继承**方式承载(该字段在 ~150 处被读,嵌套只会是 150 次无收益的机械改动),`ConditionalConfig` 则**嵌套**——保证需要落在那里。合并收敛为单一 `append(BuildInputs&, const BuildInputs&)`。
- **#256 clang 模块运算符模板 canary + 文档**:mcpp 侧无缺陷(`--precompile` 成功,崩溃在 clang 前端的导入侧),但 mcpp 自带 LLVM,且该 hazard 正落在本项目推荐的模块包模式上。文档给出可操作规则(导出的运算符模板,所有模板参数应由**第一个实参**绑定;否则改为对整个推导操作数类型建模)与可直接套用的改写范式。e2e 150 是**状态** canary 而非通过/失败契约:期望表记录 LLVM 20-22 崩、18-19 正常,一旦现实与期望不符即失败——未来某次 clang bump **修好**它与**再弄坏**它同样是需要被看见的信号。

### 备注

- 新增不变量写入批次总账:**任何"因条件不满足而少做一步"的分支,必须要么返回错误,要么经 `diag::degraded` 上报;`log::debug`/`log::verbose` 不算用户可见;丢弃 `std::expected` 返回值视为缺陷。**
- **#254 的覆盖是单测级**:per-OS 段按 target 选段、host==target 逐字节不变、轴类型互不可转,三条单测锁定;原计划的"cross 腿消费带 per-OS 段的 xpkg dep"e2e 未落地(需要 e2e 侧先有"复用宿主 registry + 本地索引 + 预置 payload"的夹具,临时 MCPP_HOME 会触发整套交叉工具链重装),记为已知缺口。
- e2e 新增 148(64 个 include dir 的宽 include 表,POSIX 验内联形态、windows 验 response file)、149(条件段 per-glob flags 四象限:命中生效/覆盖 base 的 removal/非命中零告警/真死 glob 仍告警)、150(#256 canary);118 去掉 `# requires: gcc` 并加 clang 腿。
- **未包含**:#259(根因在 xlings 侧的 dep 静默丢弃,调查结论已发 issue 评论;mcpp 侧另发现 sysroot 兜底是死代码——`resolve_xpkg_path("xim:glibc")` 缺版本必然失败且两处都丢弃返回值——一并另行安排);manifest 未知键策略五处不一致([#263](https://github.com/mcpp-community/mcpp/issues/263),有兼容性面,与 #258 无依赖)。

## [0.0.101] — 2026-07-20

> #253:feature 模型两缺口收口——per-feature per-glob `flags` + per-OS `features` 语义锁定,解锁 compat.opencv `dnn` off-linux 腿并消除 feature-off 构建的死 glob 告警。设计见 `.agents/docs/2026-07-20-issue-253-feature-flags-and-per-os-features-design.md`。

### 新增

- **`features.<name>.flags`**(#253):feature 级 per-glob 编译旗标,与 `[build].flags` 共用同一 entry 文法(`glob` 必填 + `cflags`/`cxxflags`/`asmflags`/`defines`),xpkg 与 mcpp.toml 双文法一数据模型(共享解析 helper)。激活时折入既有 globFlags 单一漏斗(scanner 匹配/per-TU 落旗标/死 glob 告警/fingerprint 四个下游零改动),追加在 base 规则之后、feature 按名序,"last flag wins" 使 feature 规则可覆盖 base;折入点在 `includeDevDeps` 门外(0.0.94 双路径不变量)。**私有 per-TU、不传播**(与接口开关 `defines` 的语义分界)。feature off 时规则不存在 → opencv mlas 一类"结构性必死 glob"的告警自然消失;feature on 而 glob 空仍告警,且文案点名归属 feature(`features.<f>.flags glob '...' matched no source file`)。TOML 侧 `[[features.<name>.flags]]` AOT 拼写同步进 #227 封闭文法 allowlist(`features.*.flags` 通配段)。
- **per-OS `features` 语义锁定**(#253):`mcpp.<os>` 段的文本拼接 additive overlay 本就覆盖 `features` 键——同名 feature 逐子键 append(中性段在前、OS 段在后),per-OS 段可注册 OS-only feature;现以单测(逐 OS `osOverride`)+ e2e 锁死并写入文档,配合 `features.<f>.flags` 构成 opencv `dnn` 的 common/delta 形态(中性段放跨平台公共载荷,per-OS 段放 mlas x86 / NEON 差集与其旗标)。

### 修复

- **依赖包 per-glob flags 此前不入 per-package fingerprint**:`canonical_package_build_metadata` 只序列化 cflags/cxxflags/ldflags/genfiles,globFlags 靠"descriptor 随版本冻结"间接成立;feature 折入使该向量随构建变化,现与根侧同款全量有序序列化(`globflags:/gc:/gxx:/gas:/gd:`)。

### 备注

- e2e 新增 146(feature flags 四象限 + 死 glob 告警消除/点名 + 私有不传播对照)/147(per-OS features 端到端,宿主段生效、非宿主段投毒不可见);单测新增 xpkg/TOML 解析与 per-OS 合并锁定。host/target 轴缺陷(per-OS 拼接键=宿主常量,交叉编译选段错误)另开 issue 跟踪,不入本版。

## [0.0.100] — 2026-07-19

> 大型源码直编包(ffmpeg/opencv 级,数千 TU)全平台化批次:#247/#248/#249 平台三修 + 增量构建修复 + build.mcpp 指令面补全(P1)。设计见 `.agents/docs/2026-07-19-large-source-pkg-platform-fixes-and-buildmcpp-generation-design.md`。

### 修复

- **windows driver-style 链接命令行溢出**(#247):gnu 方言(g++/clang++ 作链接驱动——windows 托管 clang-MSVC 即此)的 `cxx_link`/`cxx_archive`/`cxx_shared` 此前内联 `$in`,数千对象直接溢出 CreateProcess 32 KiB 上限。现 windows 上 driver-style 也走 response file;两方言分支收敛为单一 `link_rule` 发射器(msvc 规则文本逐字节不变),POSIX 保持内联零变化。配套:ninja 节点名统一 `generic_string()` 正斜杠——rsp 内容按 GNU 文法分词,反斜杠是转义符(`obj\cli.o` 会被吃成 `objcli.o`)。
- **macOS dep/root build.mcpp 收不到 G3 契约环境**(#248,launcher-unify):非 Linux 的 `capture_exec` 走 shell 字符串拼接,`ENV… cd <cwd> && bin` 里 env 只绑给 `cd`(全仓唯一 env+cwd 双非空调用点恰是 build.mcpp)。现 macOS 与 Linux 同走 posix_spawn 直启路径(child-only env + `addchdir_np`,`environ` 经 `_NSGetEnviron()` portable-correct),顺带消掉 macOS 的 shell quoting/注入面。windows shell 回退补 `cd /d`(跨盘符)。
- **generated_files 每次构建无条件重写毁增量**:materialize 此前不比内容直接写,mtime 抖动令 ninja 把 include 该头的全部 TU 判脏——冻结快照包(config.h × 数千 TU)每次 build 都全量重编。现内容逐字节相同即跳写(变更检测本就由指纹负责)。
- xpkg feature 表未知子键(如 `features.X.include_dirs`)此前静默吞掉,现进 `xpkgUnknownKeys` 走统一告警面。

### 新增

- **`[build] include_dirs_after` → `-idirafter`**(#249):排在工具链系统目录**之后**搜索的 include 目录(descriptor/xpkg 与 mcpp.toml 双文法、`*` tarball 根 glob、沿 Public/Interface 边传播且不升级为 `-I`)。治大小写不敏感 macOS 上依赖源根 `VERSION` 顶替 libc++ `<version>` 一类系统头遮蔽;`-isystem` 不解此症(仍先于默认系统目录)。方言降级单点收敛:cl.exe → 末尾 `/I`,NASM 单元 → 普通 `-I`(NASM 会把 `-idirafter<p>` 误吞成 `-i dirafter<p>`)。附带统一主工程 include 路径的 glob 展开(此前与 dep 路径两套推导)。
- **build.mcpp 指令面补全**(P1,0.0.100+):`mcpp:source=`(选既有 payload 源入编译集,`generated=` 的"绝对路径灰色用法"正名)、`mcpp:include-dir=` / `mcpp:include-dir-after=`(私有 include,Cargo 纪律不进公共接口;typed 通道享方言降级);typed `import mcpp;` 同步 `source()/include_dir()/include_dir_after()`。契约环境拆分 `MCPP_TARGET_OS/ARCH/ENV`(免手撕三元组)。**root build.mcpp 后移至依赖解析之后**,与 dep 一样拿到 `MCPP_DEP_<NAME>_DIR`;指令落通道收敛为 root/dep 共享的单一 fold(防"同一决策两处推导")。顺修:root `build.mcpp` 变更此前被整库 fast-path 吞掉不触发重跑。
- **`mcpp xpkg parse --all-os`**:按 xpm 声明的平台集逐 OS 校验 per-OS 段(构建路径只 splice 宿主段,windows 段的 typo 在 linux CI 上原本不可见);mcpp-index CI 可单 runner lint 多平台描述符。

### 备注

- e2e 新增 141–145(-idirafter 语义/增量跳写/source= /include-dir/root dep-dirs);linux 全量 e2e 134 过(3 项为既知环境性失败)。macOS/windows 断面由平台 CI 与 mcpp-index spike 复现件(PR#89/90/91)收口。

## [0.0.99] — 2026-07-19

> #230–#243 批次收尾:#243 feature 转发落地(0.0.98 只出了设计)+ #238 根因修复随 xlings 0.4.67 vendored 入包 + #230 windows build.mcpp 次生面补齐。设计见 `.agents/docs/2026-07-19-v0.0.99-feature-forwarding-238-230-design.md`。

### 新增

- **feature 依赖 feature 转发 `dep/feat`**(#243,Cargo 平价):`[features]` 里含 `/` 的 token(或表格形专用 `forward = ["dep/feat"]` 键)表示"本包该 feature 激活时,顺带打开依赖 `dep` 的 `feat` feature"——一个 feature 既能本地拉源、又能开依赖的重档 feature,解阻塞模块包的可选模块接口(opencv-m 的 `import opencv.dnn;`:`dnn` 一档同时拉 `dnn.cppm` 源集并把 `compat.opencv` 以 `features=["dnn"]` 参与构建,而非对所有消费者全量 +309 TU)。收敛为**一数据模型 `featureForwards` 两文法**(TOML 与 xpkg 描述符共享唯一切分点 `split_feature_forward_token`);转发**注入 0.0.98 既有的 `aggregatedRequest` 依赖边漏斗**(在子依赖 push 进 worklist 前把转发 feature 并入其请求集),一处注入同时覆盖解析(`mergeActiveFeatureDeps` 拉被转发 feature 的条件依赖)与激活(边图 union → `apply()` 发宏/源集)两个消费点;沿 BFS 前向边天然**传递**(root→mid→leaf)。与 #242 `default-features = false` 加性组合(转发进显式请求集、不受默认门控影响),`mcpp build`/`mcpp test` 双路径一致。转发到未声明依赖 strict 报错 / 非 strict 告警;转发未声明的依赖 feature 复用既有 "does not declare requested feature" 门。单测 3 例、e2e 128(含双路径)。

### 修复

- **≥2 项目级 index_repo 时 `install_packages` 静默失败**(#238,**根因修复上游落地**):vendored xlings 由 0.4.62 升至 **0.4.67**,携 openxlings/xlings#374 的多仓安装修复(`fix(xim): surface multi-repo install failures + best-effort catalog`,commit `cf9b60d5`)。此前 workspace 根级 `[indices]` 继承(#224)× default 重定向(R6)组合会给每个成员播下 ≥2 个 `index_repos`,任一未缓存包安装裸 `exit 1` 无 error 事件;0.0.98 已在 mcpp 侧把它变成可操作诊断,0.0.99 随 bundle 带上真正的解析修复。发布/交叉构建/e2e 三处 workflow pin 同步 0.4.67。
- **windows 下依赖/成员 `build.mcpp` 产物名缺 `.exe` 无法执行**(#230 次生面):`build.mcpp` 编出的宿主程序此前恒名 `build.mcpp.bin`;windows 的 `capture_exec` 走 cmd.exe,`.bin` 不在 PATHEXT 故无法按名启动 PE。现按平台取后缀(windows=`build.mcpp.exe`,其余保持 `.bin`,`is_windows` 为 constexpr,非 windows 字节不变)。此面在 0.0.96 的 scanner symlink-逃逸崩溃(`df985df`,裸 127 的真凶)修复后才会被 workspace 的 build-mcpp 成员在 windows 走到。

### 备注

- #230 主因(scanner glob 顺 `.mcpp/.xlings` symlink 逃逸进 vendored 索引、CJK 文件名触发 MSVC 窄串转换抛异常→`__fastfail`→裸 127)已于 0.0.96 根治并在 0.0.98/0.0.99 在库;`src/main.cpp` 顶层 catch 兜底(未捕获异常→exit 70,不再裸 127)。0.0.99 补齐 build.mcpp 次生面后,mcpp-index 的 workspace(windows)CI 从临时钉回的 0.0.94 升到 0.0.99 复验全绿即关闭。

## [0.0.98] — 2026-07-19

> #230–#243 批次(单 PR 统一发布,逐 commit):#233 对象路径消歧的两个后续缺口(#239/#240,解阻塞 mcpplibs #79 opencv 收录)+ #237/#241/#242 根因级实现 + #238 mcpp 侧诊断(根因在 openxlings/xlings#374)+ #243 设计。总账 + 架构评估见 `.agents/docs/2026-07-19-issues-230-243-batch-ledger-and-architecture-assessment.md`;各设计文档见 `.agents/docs/2026-07-19-*`。

### 新增

- **`MCPP_DEP_<NAME>_DIR` build.mcpp 契约**(#241):包的 `build.mcpp` 现可经 `mcpp::dep_dir("<name>")` 拿到依赖的安装目录(verdir/payload 根),不必再逆向 store 布局(实例:compat.opencv 的 `unifont` feature 读数据资产包 compat.opencv-unifont 的字体 blob)。用权威的 consumer→dep 边图注入,覆盖 feature 激活的依赖;canonical + short 双发(`dep_dir("compat.zlib")`/`dep_dir("zlib")` 皆可)、同款 sanitize、碰撞守卫、自动进 rerun hash。作用域为依赖侧 build.mcpp(root 工程 build.mcpp 早于依赖解析运行,列为后续项)。
- **消费端 `default-features = false`**(#242):依赖 spec 支持关闭该依赖的默认 feature 集(`{ default-features = false, features = ["x"] }`),Cargo 平价。根因收敛在 `feature_closure` 的单一 `seedDefault` 门:关闭时不 seed 该依赖 `[features].default`,仅显式请求 + `implies` 激活;root 包/工程 build.mcpp 仍默认 seed。(挡住 compat.ffmpeg 裁剪档形态。)

### 修复

- **消歧后链接输入未跟随改名,依赖与消费者同名源即挂**(#240):当依赖包与消费者存在同名源(近乎必现——双方都有 `src/main.cpp`,如 OpenCV 自带的 sample `main.cpp` × 消费者的入口)时,#233 已把被扫描的消费者 `main` 编到 `obj/<pkg>/src/main.o`,但链接步骤仍引用消歧前的扁平 `obj/main.o` → `ninja: error: 'obj/main.o' … missing and no known rule`。现将对象路径分配收敛为**单一来源**:被 glob 进来的入口复用其编译边已消歧的对象;未被 glob 的入口也纳入同一碰撞普查后消歧——链接输入与编译边永不背离。常见单二进制工程(`main` 唯一)仍为扁平 `obj/main.o`,字节不变。
- **绝对/越根路径源的消歧对象逃逸出 `obj/`**(#239):依赖 `build.mcpp` 写进 OUT_DIR(`target/.build-mcpp/deps/<name>@<ver>/out/`,在包根之外)的生成源,其 `relPath` 携带 `..`,#233 曾原样拼进 `obj/<pkg>/../…` 致对象路径爬出构建树(甚至在 CWD 镜像整棵绝对路径树);且路径里的 `@` 会被 ninja 单引号包裹,连带压垮 #235 的 `"$out.d"` depfile 重定向。现消歧前缀逐分量净化:去绝对根、`.` 丢弃、`..`→`__up`、非可移植字符(如 `@`)→`_`——对象永远向下且 shell 安全;逐分量单射,保住 #233 的唯一性(L1b 断言兜底残余)。
- **xpkg 描述符 mcpp 段未知键 build 时静默忽略**(#237):`dependencies` 误写(正确键 `deps`)等未知键此前只有 `mcpp xpkg parse` 报,build 路径静默丢弃致依赖消失无诊断。现描述符被采纳为依赖时按键**响亮告警**并给 did-you-mean(封闭词表别名 + Levenshtein 回退);沿用 0.0.97 封闭文法先例,告警而非硬错以保前向兼容。
- **feature 请求集收敛到依赖边图(#242 传递边 + #241 命名;架构评估头号优化)**:此前 feature 请求集在解析(`mergeActiveFeatureDeps`,读 per-edge spec)与激活(`apply()`,只扫 root 直接依赖)两处独立推导且对**传递边**不自洽——传递依赖的请求 feature 与其消费者的 `default-features = false` 被静默丢弃(激活仍 seed 该依赖默认 feature,定义其宏/保留默认门控源,而解析已跳过)。现 `DependencyEdge` 携带 per-edge `requestedFeatures + defaultFeatures`,新 `aggregatedRequest` 对某依赖包所有入边做 union/OR(Cargo 菱形语义),激活与依赖 build.mcpp 共享之;直接依赖行为不变,顺带补掉长期的传递 feature 未传播缺口。e2e 127。
- **多 index repo 下 `install_packages` 失败无诊断**(#238,**根因在 xlings**):裸 `fetch failed (exit 1)` 现重建为可操作诊断——点名目标、已配置 index repos 清单、`≥2` 仓的已知 xlings 解析缺口提示、保留子进程输出、`MCPP_VERBOSE=1` 看原始调用。**仅诊断改进**;多仓解析的根因修复须落在 openxlings/xlings(已开 **openxlings/xlings#374**)。

### 设计(未实现,后续 PR)

- **#243 feature 依赖转发(`dep/feat`)**:核实条件依赖半边已存在(`[feature-deps]`/xpkg `features.x.deps`),真正缺口是转发;设计见 `.agents/docs/2026-07-19-issue-243-feature-forwarding-design.md`,收敛为单一 per-package 请求 feature 漏斗(顺带补 `prepare.cppm:2653` 传递性缺口),与 #242 opt-out 加性组合。

### 备注

- #230(windows workspace exit 127)已于 0.0.96 修复,待 mcpp-index windows CI pin ≥0.0.98 复验后关闭。

## [0.0.97] — 2026-07-18

> 架构级修复批次(单 PR,逐簇 commit):ffmpeg-m/opencv-m 全源码直编暴露的第二层缺口 + workspace 测试基建语法空洞。

### 新增

- **`[[build.flags]]` 数组表写法**(#227):`[build].flags` 现同时接受 TOML 标准数组表 `[[build.flags]]` 与内联表数组两种等价写法(声明顺序=应用顺序不变),长 per-glob flags 条目不再挤单行。纯解析层扩展(自研 TOML parser 补全 array-of-tables);并加清单层 closed-grammar 守卫——非白名单段落误写 `[[x]]`(如 `[[dependencies]]` 手滑)现**硬报错**而非静默丢数据。
- **glob 花括号交替 `{a,b}`**(#228):sources/flags glob 支持 `libavcodec/{aac,bsf,hevc}/**` 笛卡尔展开(嵌套/多组均可),vendored 大库 per-glob 声明不再重复。
- **默认命名空间索引重定向**(R6):`[indices] default = { path = "..." }`(亦接受空引号键 `""`)可把默认命名空间(`namespace = ""` 的模块包)指向本地 checkout,补上此前只能重定向具名命名空间的语法空洞——使 index 仓能以 `mcpp test --workspace` 声明式验证 imgui/ffmpeg/opencv 等模块包,替代逐包 smoke shell。(`url` 形式的默认命名空间重定向暂不支持,解析期显式报错而非静默失效。)
- **`mcpp run -p <member>`**:run 命令支持选择 workspace 成员并运行其二进制(与 `build`/`test` 的 `-p` 对齐)。

### 修复

- **源发现全树遍历致 `mcpp run` 前慢 + 缓存复用**(#225):glob 遍历改从字面前缀起(`src/**` 从 `src/` 起走,不再从项目根扫全树),并排除 `.git`/`target`/git 子模块边界;`mcpp run` 复用 `mcpp build` 已解析的缓存,不再每次重扫大子模块(此前含大 `compat/` 子模块时每次 ~9.5s)。
- **相对 include 族 flag 未按项目根重写 + 含空格值未转义**(#226 #234):`-iquote`/`-isystem`/`-idirafter`/`-iprefix`/`-L` 现与 `-I` 一样按项目根绝对化(joined 与 separated 两拼写);`defines = ["T=long long"]` 等含空格值发射时 shell 引号保护,不再被拆成孤立参数。含 `[build] include_dirs` 在 MSVC 方言下的相对路径绝对化亦一并修正。
- **对象路径按父目录名折叠致同名源冲突**(#233):不同目录同名源(`a/src/util.cpp` vs `b/src/util.cpp`,OpenCV/LLVM 式 `modules/<mod>/src/*` 布局)对象路径改按碰撞时镜像源**相对路径**消歧 + 构建后唯一性断言;非碰撞项路径字节不变。
- **模块 purview 内文本 `#include` 改动不触发重编**(#235):编译边补 depfile 追踪(过滤 GCC `-fmodules` 注入的反向规则以规避 ninja `inputs may not also have inputs`),purview/GMF/普通头改动均正确触发重编——顺带根治此前非 MSVC 下普通头改动也不重编的潜伏问题。
- **依赖包 cfg 条件 sources 被消费时不展开**(#229):path/git 依赖的 `[target.'cfg(...)'.build].sources` 现与 root/version-dep 同样按已解析 target 求值(`mcpp build` 与 `mcpp test` 双路径),不再 undefined reference(与 #218 同类,收敛为统一 per-package 求值)。
- **nasm 冷环境惰性自举时序**(#232):nasm 供给改走工具链同款同步门 `Fetcher::resolve_xpkg_path("xim:nasm@3.02", autoInstall=true)`(索引刷新前置 + 硬报错 + payload 校验),不再先判死后台补装;config 自举错误不再被 `if(cfg)` 门吞成误导性的 "no usable nasm"。
- **workspace 根配置无法一次声明全员可用**(#224):`[workspace.dependencies]` 的 path 依赖可被成员经 `.workspace = true` 继承;根 `[indices]` 的相对 `path` 按 **workspace 根**解析(而非消费成员目录),成员不再需重复声明各自 `../` 相对路径。

### 备注

- #230(windows workspace 崩溃)已于 0.0.96 修复。#215(cppfly Clang 反射行)待上游 Clang 落地 P2996,不排期。

## [0.0.96] — 2026-07-18

### 修复

- **[windows] `mcpp test --workspace` 静默崩溃(裸 exit 127,实为 0xC0000409)**
  (#230,修复 #231)。三层根因:
  1. 0.0.95 扫描器的 glob walk 新增 `follow_directory_symlink`,而项目本地
     `.mcpp/.xlings/data/<index>` 是指回索引根的**符号链接** → walk 逃逸出成员
     目录、扫遍整个索引 checkout(CI 里含 vendored xim-pkgindex);
  2. `path_matches_glob` 用 `generic_string()` 拼窄串,MSVC 在非 CJK ANSI 代码页
     (runner ACP=1252)下遇到中文文件名 `bug-report---问题反馈.md` 抛
     `std::system_error`;
  3. 异常逃出 `main` 未捕获 → `std::terminate` → `__fastfail`(0xC0000409),
     git-bash 显示为无任何输出的 exit 127。
  - 修复:`expand_glob`/`expand_dir_glob` **按名剪枝 `.mcpp` 目录**(mcpp 自身
    元数据目录永远不是源码目录,从源头切断符号链接逃逸,顺带避免每个成员把
    整个索引树白走一遍);`path_matches_glob` 对无法窄化的文件名按"不匹配"
    跳过而不是摧毁构建;`main()` 增加最后防线 catch,逃逸异常打印真实错误并
    以 70 退出,不再静默 fastfail。
  - 取证:runner 开 WER 全内存 dump,崩溃栈+被转换字符串逐帧还原(记录见
    mcpplibs/mcpp-index `debug/mcpp230-windows-repro` 分支及 #230)。
  - 回归测试:`tests/e2e/113_scanner_mcpp_dir_prune.sh`(`.mcpp` 符号链接逃逸
    必须被剪枝;CJK 文件名不得致命)。linux 行为对照:0.0.95 会顺着该符号链接
    把项目外源码编进来(链接期 duplicate `main`),修复后构建干净。

## [0.0.95] — 2026-07-17

- 见 GitHub Release v0.0.95:声明式清单能力(features.sources / generated_files /
  cfg 条件 sources / per-glob flags,#223)、汇编源一等公民(.S/.s/.asm 进
  sources,NASM 按目标推导 `-f`,#220)、build.mcpp 补全(环境契约 + cross 下
  运行 + 依赖包执行,#222)。
  已知问题:#230(本版 windows workspace 崩溃,0.0.96 修复)、#232(冷环境
  `xim:nasm` 自举产出空载荷,待修)。

## [0.0.94] — 2026-07-15

### 修复

- **依赖包被激活 feature 的 `sources` 在 `mcpp test` 下不编译**。`prepare_build()`
  把 feature 源集解析(drop + add)**整段**门在 `!includeDevDeps`,而 `mcpp test`
  走 `includeDevDeps = true` → 激活 feature 的 sources **从不被加回**构建图。
  descriptor 若把某个 glob **只**写在 `features` 下(xpkg 的 `features.X.sources`
  只落进 `featureSources`、从不进 base `sources`),该包在 `mcpp build` 下正常、
  在 `mcpp test` 下必然链接失败(`undefined reference`)。
  - 命中面:`compat.cjson` 的 `utils`(`cJSONUtils_*`)、`compat.eigen` 的
    `eigen_blas`(`dgemm_`)、`compat.spdlog` 的 `compiled`。
  - **`eigen_blas` 的 `dgemm_` 一直被记为「把 feature 编出的依赖目标链进 test
    二进制是 follow-up」——定性是错的**:不是链接问题,是**源集解析**问题。
  - 修复:**drop 仍只在 build 模式做**(`mcpp test` 需要保留完整源面,让 dev-dep
    轨的 per-test main 检测看得见 `gtest_main.cc` 并逐 test 剪枝——见
    `tests/e2e/79_gtest_regular_dep_feature_main.sh`);**add 改为两模式都做**,
    并**去重**,使 gtest 那种 base/feature 双列的 glob 不会进两次。
  - 回归测试:`tests/e2e/100_feature_sources_test_mode.sh`(cjson `utils` 在
    `mcpp test` 下必须编译并链接;`mcpp build` 仍正常;不请求 feature 时 gated
    源仍被排除)。

## [0.0.93] — 2026-07-15

### 变更(命名统一,全部旧拼写永久兼容)

- **工具链 × 目标 命名统一 —— 二轴身份模型**。toolchain = `family@version`
  (family 只剩 **gcc | llvm | msvc**),target = mcpp 自有三段 triple
  `arch-os[-env]`(Zig 式砍 vendor)。变体(gnu/musl/msvc)进 triple env 段,
  **"cross"/"musl"/"mingw" 不再是工具链名字**——`mingw-cross 16.1.0` 的本体是
  `gcc@16.1.0 → x86_64-windows-gnu`,交叉只是 host≠target 的关系。业界对照
  (rustup 零 "cross" 命名/Zig 三段 triple/musl.cc 分发层先例)与决策记录见
  `.agents/docs/2026-07-15-toolchain-target-naming-unification-design.md`。
  - **canonical triple**:`x86_64-windows-gnu` 为正典(D1);GNU 拼写
    `x86_64-w64-mingw32` 及 4 段 Rust 拼写为**永久别名**,归一后进同一
    `target/<canonical>/` 目录(同一构建缓存)。macOS 产物目录随 canonical 变为
    `aarch64-macos`。
  - **`--target` 封闭词汇表校验**:打错字**硬错 + did-you-mean**
    (`did you mean 'x86_64-linux-musl'?`),不再静默 fall through 编成宿主产物
    (最坏失败模式根治);自定义 triple 走显式 `[target.X]` 节逃生舱;planned
    档位(riscv64 等)报「registered but not yet supported」。两条硬编码约定
    (`*-musl`、`x86_64-w64-mingw32`)改为词汇表数据行(pin + 默认 static)。
  - **单一 triple 解析器 `triple.cppm`**:cfgpred/abi/model 谓词/registry 四处
    平行解析收敛;abi 的 os 维 `darwin`→`macos`(与 cfg 词汇分叉消灭,
    `darwin`/`arm64` 作为约束别名接受)。
  - **`compat.cppm` 兼容层**:唯一知道旧拼写的文件(musl-gcc/gcc@V-musl/
    <triple>-gcc/mingw/mingw-cross/clang),归一 + 单行 `note:` 提示;xim 分发包名
    (`mingw-cross-gcc` 等)不动——"cross" 在分发层合法(musl.cc/Debian 先例)。
  - **CLI 单名词 + `--target` 选项**(D4,不设 `mcpp target` 子命令):
    `toolchain install [gcc 16] --target <triple>`(family 可省→约定 pin)、
    `toolchain default gcc@16 --target <triple>`(默认变 **pair**,持久化
    `default` + `default_target` 两键)、`toolchain remove … --target <triple>`;
    主路径仍是 `mcpp build --target <triple>` 自动装链(零仪式)。
  - **`[build] target = "<triple>"`** 新 manifest 键(≙ cargo `build.target`):
    「默认全静态 musl」的正确归宿(产物属性,非编译器家族属性);优先级
    `--target` flag > `[build] target` > 全局 `default_target` > host。
  - **`toolchain list` 两轴重排**:Toolchains 块(family@version)+ Targets 块
    (target × 状态 installed/available/**planned**,planned 行使词汇表用户可见);
    修版本字典序排序 bug(9.4.0 不再排在 15.1.0 前);`gcc X-musl` 行不再被
    `llvm` 劈开。README 平台表从词汇表重画(target × tier 维度,补 MSVC=与
    windows-gnu 行——旧表 MSVC 仍标 planned 是错的)。
  - 修 Windows host 上 `mingw` 的门:Linux 上 `toolchain install mingw` 现在
    合法(= 装交叉 payload,同一身份 host 分流);`mcpp run` 位置参数 help 改为
    「Binary name」消除与 `--target` 的语义撞名。
  - 验证:单测 35(新增 triple/compat 套件);e2e 新增 103(typo/planned/逃生舱/
    `[build] target`/别名同目录)、102 双拼写断言;本机实测双拼写同 Resolved
    行+同缓存(alias 二跑 0.07s 全命中)、PE wine 真跑、musl 静态链、typo
    did-you-mean。

## [0.0.92] — 2026-07-15

### 新增

- **Linux → Windows MinGW-w64 交叉工具链(`mingw-cross`)—— host≠target 一等公民**。
  在 Linux 主机上交叉编译出 Windows x86_64 PE,含 `import std`。补 0.0.89
  `msvc-mingw-design` §4.4/§7 登记的延期项(交叉维:host≠target)。
  - **工具链**:从源码构建的 GCC 16.1.0 mingw-w64 **MSVCRT** 交叉链(triple
    `x86_64-w64-mingw32`,跟随 Rust Tier-1 `x86_64-pc-windows-gnu` 的 CRT 选型);
    自包含(自带 binutils/CRT/libstdc++ 含 `bits/std.cc` + `libstdc++exp`);
    发布于 `xlings-res/mingw-cross-gcc`(GitHub+GitCode)+ `xim-pkgindex`。
  - **mcpp 侧**:用户名 `mingw-cross` → xim `mingw-cross-gcc`(前端
    `x86_64-w64-mingw32-g++`);解除 MinGW 的 Windows-host 门(Linux 主机可装,native
    `mingw` 仍 Windows-only);`--target x86_64-w64-mingw32` 约定解析(默认 static);
    跳过 glibc/linux-headers(PE 自带 CRT)。
  - **host≠target 化**:PE 产物形态判断一律按 target 而非 host constexpr——std 模块源
    探测补 `<prefix>/<triple>/include/c++/` 子目录;自包含工具链跳过外部 binutils `-B`
    (musl + mingw);MinGW link 分支(`-static` / `-lstdc++exp`)由 `if constexpr(is_windows)`
    host 门提为运行期 `is_mingw_target` target 判定。
  - **验证**:e2e `102_mingw_cross_wine.sh`(`# requires: mingw-cross wine`,build --target
    → PE 静态自包含断言 → wine 跑 import std + 多模块);CI `cross-build-test.yml` 加
    `mingw-cross-wine` job(OS-cross,wine)。全链实测闭环(install→build→wine)。
  - 设计:`.agents/docs/2026-07-15-mingw-linux-cross-windows-design.md`。

## [0.0.91] — 2026-07-15

### 新增

- **`standard = "c++fly"` — 一行启用"最新标准 + 全部实验特性"(语言 + 标准库)**。
  语义三件套,全部按 resolved 工具链自动判定:①族最新 `-std=` 档位(GCC16→c++26、
  Clang→c++2c、MSVC→/std:c++latest);②该工具链支持的全部实验性语言特性门
  (GCC≥16:反射 `-freflection`;契约随 `-std=c++26` 默认启用,实机探测定案);
  ③标准库实验门(libc++→`-fexperimental-library`)。不支持的特性**软跳过**并打印
  summary(`c++fly on <toolchain>: <std>; enabled: ...; skipped: ...`)。
  新模块 `src/toolchain/cppfly.cppm` 承载三张数据表(族×版本×stdlib)——首个真正
  使用 `Toolchain::version` 做门控的查询点;产物汇入 0.0.90 的图全局方言旗标通道
  (全图 TU + P1689 扫描 + std BMI 预构建同源),派生旗标并入指纹。
  设计:`.agents/docs/2026-07-14-std-features-experimental-gate-design.md`。
  e2e 100(gcc16 硬路径:零手写旗标跑通 std::meta 反射)/ 101(clang 软路径:
  c++2c + skipped summary)。

### 修复

- **`standard = "c++latest"` 在 GNU 族误拼 `-std=c++latest`**(GCC/Clang 不识别,
  构建必败):canonical 现经 cppfly 的"族最新档"表解析为真实档位(GCC16→
  `-std=c++26`)。e2e 100 尾段回归覆盖。

## [0.0.90] — 2026-07-13

### 新增

- **MSVC 原生构建后端(cl.exe)落地,0.0.88 的构建门移除**。选定 `msvc@system`
  后 `mcpp build/run` 直接用系统 MSVC 编译链接:
  - 环境模型:`find_windows_sdk()` + 从检测到的 VC tools/SDK 直接合成
    INCLUDE/LIB/PATH(+`VSLANG=1033`),不跑 vcvarsall;SDK 缺失时检测/选择仍可用,
    构建报带指引的明确错误;doctor 新增 SDK 与 mingw 检查行。
  - 模块管线:std/std.compat.ixx 单命令 staging(`/ifcOutput` → ifc.cache),
    命名模块 `.cppm` 经 `/interface /TP` 编译、`/ifcSearchDir` 消费;
    `/scanDependencies` 作为第三个编译器内建 P1689 扫描驱动接入 dyndep。
  - 链接:link.exe/lib.exe(SeparateLinker)+ 响应文件(绕 cmd 8191 限制),
    DLL=`/DLL /IMPLIB:`;`deps=msvc`(/showIncludes)头文件依赖;`/MD|/MT` CRT
    随 linkage;`/std:c++20|c++latest` 映射;`.obj` 扩展名全链路。
  - fast-path 增量:构建缓存 env 槽新增 `@env` 多变量编码,增量构建重建
    INCLUDE/LIB 环境。e2e 99(模块/import std/增量)+ 95 改造为真实构建断言。
- **`[build] dialect_cxxflags` + 方言旗标全图化(issue #210 修复)**。
  `-freflection` 等"改变标准库头声明集"的 flag 现随 `-std=` 的通道到达:
  全局 cxxflags(项目+依赖所有 TU)、std/std.compat BMI 预构建命令、P1689 扫描。
  known-list 自动提升(reflection/contracts/char8_t/`_GLIBCXX_USE_CXX11_ABI`)+
  显式 `dialect_cxxflags` 逃生舱;指纹早已包含这些 flag,修的是命令构造。
  实证:#210 的最小复现(gcc16 + `import std;` + `std::meta`)输出 `x 2/y 3`;
  e2e 98 含依赖模块变体。

### 修复与优化

- mingw 在非 Windows 主机的 `toolchain install/default` 现在明确报
  windows-only(此前是 `invalid xpkg target 'xim:mingw-gcc@'`)。
- std 模块 staging 命令在 Windows 用 `cd /d`(跨盘;工作区 D: + 缓存 C: 的
  真实 CI 布局)。
- release 的 publish-ecosystem:镜像脚本改为批量上传+带耐心的 ranged-GET 验证、
  **验证超时不再删除资产**(0.0.89 因逐资产"18s 即删重传"+全量 GET 探测触顶
  20min 被杀);timeout 兜底 20→30。
- stdmod 执行层支持工具链声明环境(capture_with_env);shell 引用平台化。

## [0.0.89] — 2026-07-13

### 新增

- **MinGW-w64 工具链入 xlings 生态(Windows 原生 GCC,无需 Visual Studio)**。
  `mcpp toolchain install mingw 16.1.0` / `default mingw@16.1.0`:xim 包
  `mingw-gcc`(winlibs GCC 16.1.0 + MinGW-w64 14.0.0 UCRT 独立构建,镜像于
  xlings-res/mingw-gcc,GitHub+GitCode 双端)。复用既有 GCC 后端
  (gcm 模块管线、libstdc++ `bits/std.cc` 的 `import std`);Windows 上
  libstdc++/libgcc 默认静态链接(产物免带 DLL,`[build] static_stdlib=false`
  可关),`linkage="static"` 升级全静态。e2e 97 覆盖 install→default→
  多模块 build/run→独立 exe 验证;ci-windows 新增专项步骤。
  连带修复:`toolchain list` 的 Available 段与部分版本解析此前硬编码按
  "linux" 平台读取 xpkg 版本(Windows/macOS 上恒空);`toolchain install`
  在 Windows/macOS 不再错误安装 glibc/linux-headers 依赖。

### 重构

- **工具链后端抽象层(Part A,对 GCC/Clang 零行为变化,build.ninja 零 diff
  实证)**。新增 `mcpp.toolchain.dialect`(命令行拼写 traits:gnu/msvc 两行
  数据,`-I/-D/-std=/-c/-o/-O/-g/ar` 及归档命令模板经其发射);`BmiTraits`
  并入模块旗标拼写(`compileModulesFlag`/`stdBmiUsePrefix`/
  `moduleOutputPrefix`/`bmiSearchPrefix`),flags.cppm 的 is_clang 分支改由
  数据驱动;`ProviderCapabilities.has_builtin_p1689_scan` 取代 ninja 后端的
  is_gcc 门;`Toolchain::envOverrides`(EnvVar 表,注入 ninja 子进程环境,
  为 MSVC 后端 INCLUDE/LIB/PATH 预留);gcc provider 增加与 clang 同形的
  `std_module_build_commands`(命令序列);`resolve_link_model` 在 Windows
  显式返回 PE 空模型。设计:`.agents/docs/2026-07-13-toolchain-backend-
  abstraction-msvc-mingw-design.md` + 同日触点审计文档。

## [0.0.88] — 2026-07-13

### 新增

- **MSVC 系统工具链支持(`msvc@system`,detection-first)**。MSVC 作为首个
  "系统工具链"接入:mcpp 负责**定位与识别**(vswhere → `VSINSTALLDIR`/
  `VS*COMNTOOLS` → 标准安装路径三级发现;cl.exe banner 解析出编译器版本/架构,
  容错本地化 banner),**从不安装/卸载** MSVC 本体。
  - `mcpp toolchain default msvc`:检测系统 MSVC,打印 VS 产品/VC tools/
    cl 版本与 `std.ixx`(import std)可用性,持久化稳定 spec `msvc@system`
    (不落具体版本,VS 升级后配置依然有效);未安装时输出安装指引
    (VS Installer C++ 工作负载 / `winget install …BuildTools`)并退出非零。
    `msvc@19.44` 形式为 pin 校验(仍取最新 VC tools,前缀不符则报错)。
  - `mcpp toolchain list`:Windows 上新增 `System:` 段展示检测到的 MSVC;
    `install msvc` 报告已装现状或给指引;`remove msvc` 明确拒绝(系统组件)。
  - `mcpp self doctor`:Windows 上新增 "msvc (system)" 检查段。
  - manifest 支持 `[toolchain] windows = "msvc@system"`(types.cppm 注释中的
    既有 schema 首次落地);非 Windows 主机使用 msvc spec 时给出明确报错。
  - `mcpp build`:原生 cl.exe 构建(.ifc 管线)**本版暂不支持**,在工具链解析
    后以单一 owned 错误信息拦截,并提示可用的 `llvm@20.1.7`(MSVC-ABI Clang)。
  - detect() 新增 cl.exe 分类路径(文件名短路,banner → 版本/triple),
    `bmi_traits` 预置 MSVC `.ifc` 分支;e2e 95/96 + 单测覆盖。
  - 设计文档:`.agents/docs/2026-07-13-msvc-system-toolchain-detection-design.md`。

## [0.0.87] — 2026-07-09

### 修复

- **项目本地模式:不再把官方全局索引 `xim` 注入项目作用域**。此前带自定义
  `[indices]`(本地 path 索引)的工程进入项目本地模式时,`ensure_project_index_dir`
  会无条件把官方 `xim` 索引 append 进项目 `.xlings.json` 的 `index_repos`
  (`config.cppm`),意在让 `xim:*` 依赖在项目模式可解析。但 xlings 按"repo 落在
  哪一组"决定作用域——项目 `index_repos` 里的包一律 `PackageScope::Project`,于是
  `xim` 的**全局工具**(cmake/glibc/gcc/make/binutils 等)整体被错误地"项目化"、
  装进项目 store 而非共享 registry。由此 build-dep 工具(如 `xim:cmake`)的 ELF
  interpreter 被指向项目 store 里未物化的 glibc → `cannot execute`,任何在
  `install()` 里执行 glibc-动态 build-dep 工具的 compat 包(如从源码 CMake 构建的
  OpenCV)在 `mcpp test` 下必现,且与宿主历史无关(fresh `MCPP_HOME` 亦复现)。
  **修复**:移除该注入及配套的项目 data dir `xim` 副本暴露。`xim`(及其动态发现的
  sub-index)是 xlings 全局默认索引,**global 即默认作用域**——`xim:*` 经全局
  index_repos + registry 本地 clone 正常解析、装 registry,并经 additive 对项目
  可见;只有用户在 `[indices]` 声明的本地自定义索引才项目化。设计与分析见
  `.agents/docs/2026-07-09-project-index-scope-global-infra-fix.md`。

## [0.0.84] — 2026-07-08

### 修复

- **clang 驱动配置文件(cfg)补全头文件搜索路径**:`fixup_clang_cfg` 再生成的
  cfg 此前仅包含链接相关条目(`-B`/`-L`/动态链接器/rpath),缺少 C 标准库头文件
  与内核头文件的搜索路径。该 cfg 服务于直接调用打包内 `clang`/`clang++`
  (不经由 mcpp)的场景:缺少这两项时,此类调用仅在宿主系统存在
  `/usr/include` 时可编译(依赖宿主环境,违背沙箱自包含约束),在无宿主开发头
  文件的环境中直接报头文件缺失错误。本次补充
  `-isystem <glibc payload>/include` 与 `-isystem <linux-headers payload>/include`,
  置于 libc++ 头文件条目之后以保持 `#include_next` 搜索链;生成内容与
  xim-pkgindex 侧 `llvm.lua` 安装期生成的 cfg 保持一致,消除两个生成端之间的
  内容差异。fixup 修订号升级至 `hermetic-3`,既有 payload 在下一次构建时自动
  重新收敛,无需重新安装。验证方式:以 `--sysroot=<空目录>` 屏蔽宿主头文件后,
  由 cfg 驱动的 `clang`/`clang++` 直接调用编译与运行均通过;移除上述搜索路径的
  对照组按预期失败。mcpp 自身构建路径不受影响(构建 flags 由 linkmodel
  独立提供,不读取 cfg)。


### 修复

- **Linux llvm 工具链链接失败 `cannot open Scrt1.o/crti.o/crtn.o`(#195)**:clang-with-cfg
  的 payload 链接路径此前只带 `-L/-rpath/--dynamic-linker`,缺少 CRT 启动对象的发现前缀
  `-B<glibc payload lib>`——driver 查找 `Scrt1.o/crti.o/crtn.o` 只走 `-B` 前缀与 sysroot
  派生路径,不查 `-L`。在装有宿主 libc6-dev 的机器上 driver 会静默兜底宿主 `/lib` 的 CRT
  (污染式"假绿"),在没有的机器(如全新 WSL2)上则把裸文件名传给 lld 直接失败。

### 新增 / 架构

- **工具链链接模型单一化(hermetic toolchain link model)**:新增 `mcpp.toolchain.linkmodel`
  作为「如何对该工具链的 C 库编译/链接」的唯一解析器(payload-first,--sysroot 回退),
  `flags` / `stdmod` / `build_program` / cfg 再生全部消费同一模型,消除四份漂移实现;
  动态链接器名按 声明式 payload 元数据 → 按 triple 的 arch 映射 → glob 三级解析,全链
  不再硬编码 `ld-linux-x86-64.so.2`(aarch64 glibc 的 loader 障碍随之消除)。详见
  `.agents/docs/2026-07-07-hermetic-toolchain-link-model-design.md`。
- **post-install fixup 归位为统一管线**:`ensure_post_install_fixup` 成为所有工具链安装
  路径(显式 install / 默认工具链 auto-install / manifest `[toolchain]` auto-install)共享
  的唯一 fixup 入口,内容指纹 marker 幂等;此前 manifest 路径不跑任何 fixup。clang cfg
  由行级补丁改为从链接模型**确定性再生**(同一 payload 在任何机器/安装路径产出一致 cfg,
  人类直接使用 `clang++` 同样获得 hermetic 的 CRT 发现)。
- **hermetic 链接校验**:构建前用 `-###` 干跑断言 CRT 对象与生效 dynamic linker 全部解析
  在沙箱(xpkgs registry)内,越界即报错并指明泄漏路径;逃生阀
  `[build] allow_host_libs = true` / `MCPP_ALLOW_HOST_LIBS=1`。按 flag 集缓存判定。
- **测试与 CI**:新增 e2e `86_llvm_hermetic_link.sh`(`-###` 前缀断言,双向防「链接失败」
  与「宿主污染」回归);llvm e2e 解除 20.1.7 硬 pin(`MCPP_E2E_LLVM_VERSION`,默认最新
  已装 payload);ci-linux-e2e 新增 **无宿主工具链容器 job**(debian:stable-slim,无 gcc /
  无宿主 CRT)——唯一能真实复现 #195 环境类的 CI 形态。

## [0.0.71] — 2026-06-29

### 新增

- **Feature 系统 v2 Stage 2a — 由 feature 激活的可选依赖**:声明于 `[feature-deps.<name>]`
  段(或 Lua 描述符中 feature 的嵌套 `deps` 表)的依赖为**可选**依赖,仅当该 feature 处于激活
  状态(根 `--features` 或依赖 spec 的 `features=[...]`)时才进入解析;声明于 `[dependencies]` 的
  依赖始终解析。可选性由声明位置表达,无需额外的 `optional=true` 标志。实现上,`prepare_build`
  在为根包播种解析 worklist 之前、以及在每个依赖的 manifest 加载之后,将该 manifest 的活跃
  feature-deps 合并进其 `dependencies` 映射,后续既有的 worklist BFS 与 Stage 3 能力绑定即自动
  接管——一个 `backend-openblas` feature 可同时**拉取** provider(`compat.openblas`,
  `provides=["blas"]`)并**开启**消费开关(`implies=["use_blas"]`,`requires=["blas"]`),图中单一
  provider 时能力自动绑定。Lua 描述符的 feature `implies` 亦补齐解析(此前仅 TOML 支持)。详见
  `.agents/docs/2026-06-29-feature-optional-dependencies-s2-design.md`。

  > 实现注记:上述两个 helper(`activateFeatures`/`mergeActiveFeatureDeps`)必须为 prepare_build
  > 内的局部 lambda,而非文件作用域函数。若作为模块接口单元中的导出(inline)函数,其 `std::map`
  > 实例化会泄入发射的 BMI,触发 GCC 16 modules 缺陷——另一导入 `std` 的翻译单元随即报
  > `fatal error: failed to load pendings for __normal_iterator`。局部化可将实例化限制在实现单元内。

## [0.0.70] — 2026-06-29

### 修复

- **首次初始化在海外网络与 GitHub 托管 CI 上的冷启动失败(`index missing`;patchelf / ninja
  bootstrap 失败)**:`mcpp self env` 为新建的 `MCPP_HOME` 播种 `.xlings.json` 时,将 `mirror` 字段
  硬编码为 `"CN"`。xlings 的 `normalize_mirror_` 仅接受 `GLOBAL` 与 `CN` 两个合法取值,故 `"CN"`
  被直接采用并解析至 gitcode,致使 xlings 内置的区域探测 `detect_install_mirror_()` 被跳过——该例程
  经 `tinyhttps::probe_latency` 测量 github 与 gitcode 的连接延迟,择可达且更低延迟者。在美国区域的
  runner 上,gitcode 不可达或显著较慢(实测 github 70 ms、gitcode 1060 ms),由此索引与沙箱的冷
  bootstrap 失败。本版将播种值改为 `"auto"`:`normalize_mirror_("auto")` 判定为非法取值,xlings 视其
  为未设置并执行自身探测,在美国区域解析至 GLOBAL、在中国大陆解析至 CN。镜像选择的职责由此归还
  xlings(其已基于 tinyhttps 实现该机制),mcpp 不再代为决策。播种仅在 `.xlings.json` 不存在时发生,
  显式的 `mcpp self config --mirror CN|GLOBAL` 配置不会被覆盖。

### 新增

- **`MCPP_VERBOSE` 环境变量**:取非空且非 `"0"` 的值时,为每一次 mcpp 调用启用 verbose 日志,涵盖
  e2e 脚本中未携带 flag 的 `$MCPP` 调用,便于 CI 诊断。该变量与既有的 `MCPP_LOG_LEVEL`(仅控制文件
  日志级别)互补;显式 `--quiet` 仍具有更高优先级。该变量已在 fresh-install 等 workflow 中启用,但
  不含运行「默认静默」输出断言的 e2e 套件。
- **`update_index` 冷启动重试**:索引同步为网络 git 操作,单次瞬时故障原会直接导致冷启动失败。本版
  改为有界退避重试(至多 3 次,退避 2 s / 4 s);成功路径于首次尝试即返回,稳态无额外延迟,仅失败
  时方触发退避。

## [0.0.69] — 2026-06-29

### 新增

- **Feature 系统 v2 — feature 可贡献「包自有 defines」+ capability(provides/requires)能力绑定**:
  解决「`compat.eigen` 启用 `blas` 特性后,`compile_commands.json` 里只有 `-DMCPP_FEATURE_BLAS`、
  没有上游真正读的 `-DEIGEN_USE_BLAS`,特性形同未启用」这一类根因——旧版 feature 激活**只能**产出
  `-DMCPP_FEATURE_<NAME>` 宏 + 门控源文件,无法表达任意宏、更无法做 backend 选择。本次按
  「功能全覆盖 + 少即是多」收敛为**两个原语**(详见
  `.agents/docs/2026-06-29-feature-capability-model-design.md`):

  - **Stage 1 — feature `defines`**:`[features]` 条目可写成**表形式**
    `name = { defines = ["EIGEN_USE_BLAS"], implies = [...] }`(TOML 与 Lua 描述符两面均支持);
    激活时每个**裸名** define 脱糖为 `-D<x>` 加到该包编译标志,与自动的 `-DMCPP_FEATURE_<NAME>`
    并存。按行业经验(vcpkg)**刻意限制**为「包自有命名空间宏」,feature **不**注入自由
    `cflags`/`ldflags`,以保持 feature union 组合性。
  - **Stage 3 — capabilities**:包/特性可 `provides`/`requires` 一个**抽象能力字符串**(如 `blas`),
    解析器从依赖图中**绑定唯一 provider**——确定性:`[capabilities]` pin / `--cap` 指定者胜出;
    图中**恰好一个** provider 自动绑定;**零个**或**多个未指定**均**硬报错**(绝不静默猜测)。
    这把「静默用错/缺失后端」变成配置期显式报错。link/include 仍走既有依赖机制流动。

  > Stage 2(feature 触发的可选依赖自动拉取 + 全图 feature union 统一)作为下一阶段:它需要把
  > 特性计算提前到依赖解析之前(解析阶段重排),风险更高,且 capability/Eigen 用例并不依赖它
  > (provider 以显式依赖声明)。本次先发坚实的 S1+S3,符合设计文档「各阶段独立可发」原则。

## [0.0.67] — 2026-06-26

### 修复

- **带命名空间前缀的依赖解析失败 `index entry not found in local clone`(自定义 ns + 非规范文件名)**:
  当一个包以「裸 `name` + 独立 `namespace` 字段」形态声明(如 `aimol.tensorvia-cpu`:
  `name="tensorvia-cpu"`、`namespace="aimol"`),并以**非规范文件名**落盘在共享索引里
  (`pkgs/t/tensorvia-cpu.lua` 而非 `pkgs/a/aimol.tensorvia-cpu.lua`)时,限定请求
  `aimol.tensorvia-cpu` 报「索引条目缺失」,而裸名 `tensorvia-cpu` 却能解析。根因是
  **候选消歧 `selectDependencyCandidate` 用「规范文件名 `<ns>.<short>.lua` 是否存在」当身份
  判据**——描述符以非规范文件名落盘时,正确的 peer-root 候选 `(aimol, tensorvia-cpu)` 对消歧
  器隐形,请求被钉死在错误的首选候选 `(mcpplibs.aimol, …)` 上并被身份门拒绝。修复:候选消歧
  改为**身份优先**,经由加载路径同款的身份校验读取器(`read_xpkg_lua*`)按描述符**声明的
  `(ns, name)`** 定位候选,文件名不再参与身份判定——选择层与加载层从此不可能对同一候选产生
  分歧。详见 `.agents/docs/2026-06-26-identity-first-resolution-no-filename.md`。

## [0.0.66] — 2026-06-26

### 修复

- **LLVM 工具链产物运行期 `libatomic.so.1: cannot open` / 真用原子时链接报 `undefined __atomic_*`**:
  16 字节及超宽 `std::atomic` 会降级成 `__atomic_*` 外部调用,这些符号位于 **libatomic**
  (GCC 运行时库,LLVM 无对应物),而编译器驱动**不会自动链接** libatomic。mcpp 现在在
  Linux 链接行注入 `-Wl,--push-state,--as-needed -latomic -Wl,--pop-state`:真正用到原子的
  程序自动链上并保留依赖,未用到的程序经 `--as-needed` 自动丢弃、产物零额外依赖。注入是
  **自守卫**的——仅当工具链链接目录里存在可解析的 libatomic(动态链接 `libatomic.so`/`.a`,
  静态链接 `libatomic.a`)时才发出 `-latomic`,因此对不附带 libatomic 的工具链零回归。
  与之配套的 llvm 资源包需把 libatomic 打入 `lib/<triple>/`(详见
  `.agents/docs/2026-06-26-llvm22-libatomic-self-containment-design.md`)。

## [0.0.65] — 2026-06-25

### 修复

- **`mcpp add gtest` + `mcpp build` 报 `duplicate symbol: main` / `LNK2005`**(#168):
  gtest 作为**常规依赖**时,其 `gtest_main.cc`(自带 main)被链进应用,与应用自身的
  main 冲突。修复采用**通用的「feature 门控源」机制**:依赖描述符可声明
  `[mcpp].features.<名>.sources`,被某 feature 列出的源**默认不编译/链接**,仅在该
  feature 被请求(`dep = { version="…", features=["…"] }`)时纳入。gtest 描述符把
  `gtest_main.cc` 归入 `main` feature → **默认只链框架,不再撞 main**;需要 gtest 提供
  main 时 `gtest = { version="1.15.2", features=["main"] }` 显式开启。
  门控仅作用于 `mcpp build`;`mcpp test` 保持既有的 dev 依赖 main 检测(0.0.64)不变。
  详见 `.agents/docs/2026-06-25-gtest-main-feature-and-add-dev-design.md`。

### 新增

- **`mcpp add --dev <pkg>`**:把依赖写入 `[dev-dependencies]`(测试专属,如 gtest;
  由 `mcpp test` 消费,不链进 `mcpp build` 的应用)。

### 测试

- 单元 `SynthesizeFromXpkgLua.FeatureGatedSources`(描述符 feature 门控源解析);
  e2e `79_gtest_regular_dep_feature_main.sh`(#168 哨兵 + `features=["main"]` opt-in +
  `add --dev`)。

### CI

- release workflow 默认 xlings 版本 `0.4.58` → **`0.4.60`**(缓存键同步更新)。

## [0.0.64] — 2026-06-25

### 修复

- **`mcpp test` 在自带 `main()` 的测试 + gtest dev-dep 下 `duplicate symbol: main`**:
  gtest 的 `gtest_main.cc` 自带 `main()`,而 mcpp 此前把依赖的**全部对象内联**进每个
  测试二进制,于是测试自己的 `main()` 与 `gtest_main.o` 撞符号。修复:**兑现依赖
  描述符里已声明的 `kind="lib"`**——把这类依赖编译成静态归档 `lib<pkg>.a`,链接在
  测试对象**之后**;标准归档语义只在符号未定义时拉成员,故 `gtest_main.o` 的 `main`
  只在测试不自带 `main` 时才被拉入。`{自带/框架 main} × {用/不用 gtest}` 全部组合
  皆正确,用户无感。纯模块依赖(如 mcpplibs.cmdline,无非模块对象)行为不变。
  这是**通用** link-model 改进、由既有描述符 `kind` 驱动,**无 gtest 特例**,未来
  测试框架声明 `kind="lib"` 即自动适配。详见
  `.agents/docs/2026-06-25-dependency-archive-linking-design.md`。

### 测试

- 新增单测 `NinjaBackend.ArchiveInputsLinkedAfterObjects`(归档须排在对象之后)与
  跨平台 e2e `78_test_main_combinations.sh`(四种 main×gtest 组合 `mcpp test` 全绿)。

## [0.0.63] — 2026-06-25

### 修复

- **`tests/` 目录无代码提示**:clangd 在测试文件里对 `gtest::InitGoogleTest()`、
  `import std` / `import mcpplibs.*` 全无补全。根因:`compile_commands.json` 是当次构建
  plan 的镜像,`mcpp build` 的 plan 不含 `tests/**/*.cpp` 与 dev-deps,而它与 `mcpp test`
  写同一个 cdb——后写覆盖前写,日常「编辑→build」循环里测试条目几乎总被擦掉。修复:
  `write_compile_commands` 由「全量覆盖」改为「**合并保留**」——保留当前 plan 未覆盖但
  文件仍存在的旧条目(上次 `mcpp test` 写入的测试条目),剪除已删文件。`mcpp build` 自身
  **零改动**:不解析、不下载任何 dev-deps,build-only 用户与构建图均不受影响(offline-first)。
  跑一次 `mcpp test` 后,测试补全在后续所有 `mcpp build` 中持久生效。
  详见 `.agents/docs/2026-06-25-cdb-test-coverage-design.md`。

### 测试

- 新增单测 `tests/unit/test_compile_commands.cpp`(合并/剪除/去重/坏 JSON 回退)与跨平台
  e2e `77_cdb_preserves_test_entries.sh`(`mcpp test` 后真实重建 `mcpp build` 仍保留测试条目)。

## [0.0.62] — 2026-06-24

### 修复

- **macOS 链接 `library not found for -lSystem`**(#43):macOS 链接命令此前从不显式传 SDK,
  链接侧靠 clang 隐式探测(xcrun/`SDKROOT` → ld64 `-syslibroot`)去找 `libSystem`。干净的 CI
  Xcode runner 上探测正常、缺陷被掩盖;真机一旦 `xcode-select` 指向异常 / 只装 Command Line
  Tools / 新装 bundled clang,探测失效就 `ld64.lld: library not found for -lSystem` + 所有 libc
  符号未定义。修复:`f.ld` 显式追加 `-isysroot <SDK>`,并给 `macos::sdk_path()` 加多级回退
  (`SDKROOT` → `xcrun` → `xcrun --sdk macosx` → `xcode-select -p` 推导 → 固定路径),即便
  xcrun 返回空也能定位 SDK,把链接从「碰运气」变「确定」。(#162)
- **macOS 首跑需手动回车 / stdin 挂起**:装 POSIX 工具链时进程等待 stdin,POSIX 路径也 seal
  stdin(`</dev/null`),不再要求交互按键。(#163)

### 测试

- 新增跨平台 e2e `76_compile_commands_generated.sh`:`mcpp new` + `mcpp build` 一个最小工程,
  在 Linux / macOS / Windows 三平台断言根目录生成合法 `compile_commands.json`。因 `mcpp build`
  含链接步骤,它同时是 macOS `-lSystem` 链接缺陷的跨平台回归哨兵。(#165)

## [0.0.61] — 2026-06-24

### 新增

- **离线优先的索引刷新**:`mcpp build` 不再因 TTL 过期就自动联网 `xlings update`。改为
  **miss-triggered**——依赖在本地索引里就直接用(零网络,消除弱网/Termux 首跑卡顿);依赖在
  本地查不到时才刷新一次去拉它(打印 `Refreshing package index — \`<pkg>\` not found locally`,
  并有 120s 防重,避免一个 build 里多个缺包各跑一遍全量 git 同步)。
- **`mcpp index status`**:只读、全程不联网,显示 xim/mcpplibs 两索引的 present/fresh/age/path;
  缺索引时提示显式 `mcpp index update`。
- **install.sh 多架构**:新增 `linux-aarch64`(aarch64 / arm64),并支持 GitHub→GitCode(CN)
  镜像回退(`MCPP_MIRROR=CN` 强制 GitCode),让被墙网络下同一条安装命令可用。
- **first-init 细粒度计时日志**:`--verbose` 下首次初始化(sandbox 布局、patchelf/ninja bootstrap)
  各步带时间戳 + `ScopedTimer` 耗时(`[VERBOSE <ts>] … done (Δ=<ms>ms)`),便于定位"卡很久"的步骤。

### CI

- e2e 套件拆为独立的 `ci-linux-e2e.yml`,与 build/单测/工具链矩阵**并行**,缩短每个 PR 的关键路径。
- `tests/e2e/run_all.sh` 每个用例输出耗时 + 末尾「最慢优先」汇总,便于后续分片/优化。

### 杂项

- 自托管清单改用 TOML 原生命名空间依赖写法 `mcpplibs.cmdline = "0.0.1"`(去掉遗留引号)。

## [0.0.57] — 2026-06-20

### 修复

- 包描述符解析改为 **identity-first**:不再「按候选文件名跨索引无序扫描、撞上第一个就返回」,
  而是用描述符声明的规范 `(ns, name)` 二元组校验命中文件的身份。修复 `compat.zlib` 在全新
  CI 上偶发 `index entry has no mcpp field`(外来 `xim-pkgindex/.../zlib.lua` 因目录遍历
  顺序先被撞到而冒充 `compat.zlib`)。索引目录改为排序后确定性遍历。

### 重构

- 新增统一的 `canonical_xpkg_identity()` 归一器(身份 = 二元组 `(ns, name)`;`ns` 为可分层命名
  空间路径,`name` 为单一末段;点号名 `a.b` 本质 `(a, b)`)。归一三步:无声明 ns → 继承所属索引
  默认 ns;求 FQN;按最后一个点切分。匹配 = 限定请求精确相等 / 非限定请求按默认搜索路径
  `[mcpplibs, compat]`。`compat` 降级为搜索路径里的数据项(`kCompatNamespace`),不再是匹配
  分支。`[indices]` 路径索引的无命名空间描述符继承索引命名空间。

### CI

- `ci-{linux,macos,windows}.yml` 各加一步:用本次构建出的 mcpp `git clone` 并 `mcpp build` /
  `mcpp run` 外部 C++ 工程 xlings(openxlings/xlings),验证自托管 mcpp 能构建真实外部项目。

## [0.0.56] — 2026-06-19

### 修复

- `mcpp run` / `test` / `build` 不再把目标的捆绑 glibc `LD_LIBRARY_PATH` 注入到
  mcpp 自身进程,因而泄漏进它启动的宿主 `/bin/sh`。在 glibc 比捆绑版(2.39)更新的
  发行版上,`sh` 会被强制加载捆绑的旧 libc,无法满足宿主 `libtinfo` 的 `GLIBC_2.42`
  符号而在目标运行前崩溃(报错形如 `sh: ... version 'GLIBC_2.42' not found`)。新增
  `platform::process::run_exec` / `capture_exec`:直接 exec(不经 shell),额外环境
  只作用于子进程;run / test / 快速路径 ninja / 整次构建 ninja 四个启动点全部改走它。

### 变更

- `mcpp pack --mode` 模式更名,语义更清晰(旧名保留为永久别名,tarball 后缀冻结不变):
  `bundle-project`→`vendored`(默认)、`bundle-all`→`self-contained`;新增
  `system` 模式(完全依赖宿主提供所有共享库,用于发行版打包 / 同发行版部署)。
  `static` 不变。两轴模型:libc 由 `--target` 选(gnu/musl),`--mode` 只选打包深度。

## [0.0.55] — 2026-06-18

### 新增

- `[targets.<name>]` 新增按目标的键 `defines` / `cxxflags` / `cflags`,作用于该目标
  **独占的入口源**(它的 `main`)。用于二进制入口私有的标志(如 `-DBUILD_SERVER=1`、
  局部告警抑制),不影响共享模块/实现对象(compile-once 模型不变)。需要穿透共享代码的
  差异请用 workspace member 或 `[features]`(#131)。
- `[targets.<name>]` 新增 `required_features`:仅当列出的 feature 全部激活时才构建该目标,
  否则静默跳过。是构建选择门禁,不激活 feature。
- `mcpp test` 现在接受 `--profile` / `--features` / `--strict`,让被测代码与测试二进制
  在所选 profile/feature 下编译(适合 sanitizer、契约求值语义等整次构建模式)。

### 变更

- `[targets.<name>]` 下的不支持键不再被静默丢弃,而是产生 warning(`--strict` 下为 error),
  并指引到正确的机制(workspace / features / profile)。
- 文档 `docs/04-mcpp-toml.md`(及 `docs/zh`)新增"构建配置该放哪"的决策指引。
  设计记录见 `.agents/docs/2026-06-18-per-target-build-config-design.md`。

## [0.0.54] — 2026-06-10

### 修复

- `mcpp new <name> --template <pkg>`:对声明了命名空间的模板包(如
  `mcpplibs.llmapi` 以裸名 `llmapi` 引用)现在能从描述符派生出
  (namespace, shortName) 坐标,正确完成 semver 解析与安装(#130)。

### 其他

- 架构重构(零行为变更):`cli.cppm` 从 6192 行精简为约 480 行的纯命令
  分发层;`src/cli/cmd_*` 仅保留参数解析与路由,全部领域实现下沉到属主
  子系统 —— `mcpp.build.{prepare,execute}`、`mcpp.toolchain.{post_install,
  lifecycle}`、`mcpp.pm.index_management`、`mcpp.bmi_cache.maintenance`、
  `mcpp.scaffold.create`、`mcpp.publish.pipeline`、`mcpp.pack.pipeline`、
  `mcpp.doctor`、`mcpp.project`、`mcpp.fetcher.progress`。
  设计与迁移记录见 `.agents/docs/2026-06-10-cli-modularization.md`。

## [0.0.53] — 2026-06-09

### 新增

- 库 / 组件下载现在与工具链下载一样显示实时进度条、字节进度与速度。自定义 /
  项目索引依赖改经 xlings NDJSON `interface install_packages` 安装(仍落在项目
  本地数据根,不改变安装位置与 install hook 顺序),不再静默卡住。

### 修复

- 下载连接 / 预取大小阶段(`totalBytes` 尚未知)进度行不再"冻结"无反馈:
  新增不确定态渲染,显示 `connecting…` + 已用时,流式无 `Content-Length`
  时显示已下载字节,直到拿到总大小再切换为百分比进度条。

### 其他

- 内置 xlings 版本上调至 `0.4.51`。
- 下载进度的状态机与渲染集中到 `mcpp.ui`(`DownloadProgress`),工具链 /
  内置索引 / 自定义索引三条路径共用同一套 UI。

## [0.0.46] — 2026-06-03

### 新增

- 共享库 target 支持声明 `soname`,Linux 构建会传递 `-Wl,-soname,...`,
  并在运行产物目录生成 ABI 名称 alias,供下游 `DT_NEEDED` / `dlopen()`
  以标准 SONAME 加载。

### 修复

- `mcpp run` / `mcpp test` 会把工具链 runtime 目录加入进程库搜索环境。
  这修复了 GLX/OpenGL driver 这类经由 `dlopen()` 加载的库无法找到自身
  `DT_NEEDED` 闭包的问题。

## [0.0.45] — 2026-06-02

### 修复

- 修复裸依赖选择器无法 fallback 到独立 root 包的问题。现在
  `imgui = "0.0.1"` 会先尝试省略前缀的 `mcpplibs/imgui`,若候选包身份不匹配,
  会继续匹配独立 root `imgui`,避免把非 `mcpplibs` 体系的包误解析为
  `mcpplibs.imgui`。
- 选择候选 xpkg 描述时校验 `package.name` / `package.namespace`,并在 lockfile
  中保留独立 root 包的空 namespace 身份。

## [0.0.44] — 2026-06-02

### 修复

- 修复 git branch 依赖的缓存身份和 lockfile source 元数据。branch 依赖现在会先
  解析到具体 commit,缓存 key 会随远端 branch 更新而变化,lockfile 也会记录
  `git+<url>#branch=<name>@<sha>` 而不是错误落到 `index+mcpplibs@`。

## [0.0.43] — 2026-06-02

### 新增

- 支持在单个 `[dependencies]` / `[dev-dependencies]` /
  `[build-dependencies]` / `[workspace.dependencies]` 表中使用多段 dotted
  dependency selector,例如 `imgui.core = "..."` 会先尝试
  `mcpplibs.imgui/core`,未命中时再尝试同级根 `imgui/core`。
- `xpkg.lua` 的 `mcpp.deps` 支持同样的 dotted selector 规则,方便 compat、
  imgui 等生态根和 `mcpplibs` 并列演进。

### 改进

- `mcpp add` 默认保留用户写入的 dotted selector,显式 namespace 仍可使用
  `ns:name` 写入 `[dependencies.<ns>]`。

## [0.0.42] — 2026-06-01

### 新增

- 将 `[package].standard` 打通为一等 C++ 标准配置,默认仍为 `c++23`,
  并支持 `c++26` / `c++2c` 等写法。

### 修复

- 编译 flags、`compile_commands.json`、fingerprint 与 `import std` 标准库
  BMI 预构建命令现在使用同一个 active C++ 标准。
- `std.gcm` / `std.pcm` cache 增加元数据校验,只有 compiler、stdlib、target、
  standard、source 与 build command 匹配时才复用。
- `build.cxxflags` 回归附加 C++ flags 语义,若写入 `-std=` 会提示迁移到
  `[package].standard`。

## [0.0.41] — 2026-06-01

### 修复

- 修复 Objective-C `.m` 源文件在 Ninja 后端被路由到 C++ 编译规则的问题。
  `.m` 现在与 `.c` 一样使用 C/Objective-C 编译器与 `cflags`,避免 macOS
  GLFW 等上游 Objective-C 源被错误附加 `-std=c++23`。

## [0.0.40] — 2026-06-01

### 修复

- 修复 project-local index 包的 xpm hook 工具依赖无法解析官方 `xim`
  索引的问题。项目级 xlings 配置现在会在 custom/local index 旁边显式暴露
  官方 `xim` 索引,让 `xim:python` 等 hook 工具依赖可用。

## [0.0.39] — 2026-06-01

### 修复

- 修复 project-local index 包安装时没有走项目 xlings 数据根的问题,本地 path
  索引现在通过 xlings CLI 直接安装到项目数据目录,避免 hook 查找不到同索引包。
- 修复包 install hook 运行前 `mcpp.deps` 尚未安装的问题,库/头文件依赖可以继续
  留在 `mcpp.deps`,只有 hook 执行工具需要放入 xpm deps。

## [0.0.38] — 2026-05-31

### 新增

- 支持包描述拥有自己的 `ldflags`,依赖包声明的链接参数会随包源码编译
  一起进入最终链接命令,消费方项目不再需要手动补齐第三方 C/C++
  库的私有链接参数。

## [0.0.37] — 2026-05-31

### 修复

- 修复 xlings 项目构建时自动索引刷新泄漏 xlings 内部 `[N/M] index::path`
  输出的问题。mcpp 仍保留 `Updating package index (auto-refresh)` 状态行,
  且该状态行走统一彩色 UI 输出；内部 `xlings update` 现在在自动刷新路径中
  静默执行。
- 修复自动索引 freshness 依赖不稳定目录 mtime 的问题,改用 mcpp-owned
  `.mcpp-index-updated` marker,避免 full prepare 时重复刷新索引。
- 修复命名空间依赖命中 BMI cache 后仍显示 `Compiling mcpplibs.*` 的问题,
  cache key 与 UI 状态现在使用解析得到的 canonical dependency identity。
- 修复 `xim:` 工具链自动安装时官方索引/目标包文件/`.xlings-index-cache.json`
  可能陈旧或指向临时 sandbox 路径导致 `package not found` 的问题。

## [0.0.36] — 2026-05-31

### 修复

- 修复默认 `mcpplibs` 索引缺失时被其他 xlings 索引误判为 fresh 的问题。
  `mcpp build/search` 现在会要求默认索引自身存在并处于 TTL 内,避免
  `compat.*` 依赖在混合缓存状态下找不到。

## [0.0.35] — 2026-05-30

### 新增

- 支持包描述拥有自己的 `cflags` / `cxxflags`,依赖包源码编译时会继承所属包
  的构建宏,消费方项目不再需要集中声明第三方 C 库的私有宏。
- 支持 Form B `mcpp.generated_files`,官方索引包可以在包目录下生成少量配置头,
  用于承载平台兼容宏或库私有配置。

### 修复

- 修复本地 `path` 索引读取命名空间包时没有匹配
  `pkgs/<prefix>/<namespace>.<name>.lua` 的问题。
- 自定义索引首次同步时保留 mcpp 的 `Fetching custom index repos`
  状态提示,但静默 xlings update 的内部逐项输出。

## [0.0.33] — 2026-05-30

### 改进

- 将 legacy dotted dependency key 兼容解析移入 `mcpp.pm.compat.legacy`
  模块,保留 `mcpp.pm.compat` 作为 facade,并明确标注该兼容路径将在
  mcpp 1.0.0 移除。

## [0.0.32] — 2026-05-30

### 修复

- 修复 project-local `.xlings.json` 生成时未转义 JSON 字符串的问题,
  避免 Windows 本地 index 路径中的反斜杠导致 xlings 跳过项目索引。

## [0.0.31] — 2026-05-30

### 修复

- 修复 xlings 项目使用 mcpp 构建时 custom index 首次同步、project data
  root 查找和 local index 相对路径解析的问题。
- 支持 canonical nested dependency 写法:
  `[dependencies] capi.lua = "0.0.3"` 和
  `[dependencies.mcpplibs] capi.lua = "0.0.3"`。
- 将 legacy flat dotted dependency key 兼容解析集中到 `mcpp.pm.compat`,
  并标注该兼容路径将在 mcpp 1.0.0 移除。

## [0.0.14] — 2026-05-13

LLVM / Clang 工具链支持与 xlings 镜像配置完善。

### 新增

- **LLVM / Clang 工具链支持** —— 新增基于 `clang++`、`clang-scan-deps`、
  `llvm-ar`、`lld` 的工具链探测与构建路径，支持 xlings `llvm` 包提供的
  自包含 Linux LLVM 工具链。
- **`import std` 支持** —— LLVM libc++ 模块标准库可用时，自动发现
  `std.cppm` / `std.compat.cppm`，并接入标准库 BMI 预构建流程。
- **`mcpp self config --mirror`** —— 通过 xlings 抽象层配置 sandbox
  镜像，默认初始化为 `CN`，CI 可显式切换为 `GLOBAL`。

### 改进

- **工具链 provider 拆分** —— 将通用模型、探测逻辑、GCC、Clang、LLVM
  provider 与 registry 分离到独立模块，为后续更多工具链扩展预留入口。
- **xlings 索引兼容迁移** —— 自动将历史 `mcpp-index` 索引名迁移到
  `mcpplibs`，避免旧 sandbox 状态影响新流程。

## [0.0.4] — 2026-05-10

构建 / 环境体验优化三件套。

### 新增

- **Glob 排除模式** —— `[modules].sources` (以及 Form B 的 `sources`)
  现在支持 `!`  前缀的排除模式(类似 `.gitignore`):
  ```toml
  sources = ["src/**/*.cpp", "!src/**/*_test.cpp", "!src/**/*_fuzzer.cpp"]
  ```
  正向 glob 先展开、再减去 `!`-prefixed glob 命中的路径。解决了上游库
  test/fuzzer 文件与源混放时不得不逐文件列举的问题(典型如 ftxui)。

### 改进

- **xlings 布局调整** —— xlings 二进制从 `<MCPP_HOME>/bin/xlings`
  (与 mcpp 同目录)移至 `<MCPP_HOME>/registry/bin/xlings`
  (= `<XLINGS_HOME>/bin/xlings`)。由于 xlings 的 shim-creation guard
  恰好检查 `<XLINGS_HOME>/bin/xlings` 是否存在,新布局下
  `ensure_sandbox_xlings_binary` 自然变成 no-op,省去了之前的 hardlink
  步骤。

- **测试自动继承 sandbox PATH** —— `mcpp test` 在调用测试二进制前,
  自动把 sandbox 的 `subos/default/bin`(含 patchelf、ninja 等
  一次性自举工具)追加到 `$PATH`,使 test 代码 shell-out 到这些工具时
  不再报 "command not found"。

## [0.0.3] — 2026-05-10

依赖解析体系的三步演进:0.0.2 release tag 之后合入 transitive walker,
这一版补齐 SemVer 合并(Level 2)+ 多版本 mangling 兜底(Level 1)。

### 新增

- **依赖图传递性遍历** —— 直接依赖的子依赖(以及更深层)自动跟随入解析图,
  消费者不必再在自己的 `mcpp.toml` 里把 grandchild 也写一遍;子依赖的
  `[build].include_dirs` 也会沿链路传播,让中间层在编译时看得到 grandchild
  的头文件。冲突检测同时区分 path / git / version 三类来源,跨来源不允许
  混用。

- **SemVer 合并解析(Level 2)** —— 同一个包在传递依赖图里被多个消费者
  以不同版本约束声明时,resolver 会把两条原始约束 AND 合并(裸版本号视作
  `=X.Y.Z`),向 index 重新查询,选出同时满足两侧的具体版本。若该版本与
  此前已 pin 的不一致,旧的 manifest 与 `[build].include_dirs` 会被原地
  替换为新版本的内容,孩子依赖也按新 manifest 重新入队。新增 e2e
  `32_semver_merge.sh` 覆盖兼容合并 + 不可调和两条主链路。

- **多版本 mangling 兜底(Level 1)** —— SemVer 合并失败时(典型如
  `=0.0.1` ⨯ `=0.0.2` 这种无重叠的 pin),resolver 不再硬报错,而是把次要
  版本的源码 stage 到 `target/.mangled/<consumer>/...` 下,通过正则改写
  `(export )?module X;` / `(export )?module X:Y;` / `(export )?import X;`
  把模块名替换成 `<X>__v<M>_<m>_<p>__mcpp` 形式,让两个 BMI 在同一构建图
  里以不同模块名共存(C++23 module attachment 帮我们做 ABI 隔离,无需额外
  namespace mangle)。直接 consumer 的源码也一并 stage + 改写,让它的
  `import` 指向 mangled 副本。MVP 范围:仅处理 dep-as-consumer + 叶子
  secondary 两种情形,主包做 consumer 或 secondary 还有自己的 transitive
  deps 时报清晰错误并建议显式 pin。新增 `src/pm/mangle.cppm`(纯改写
  helper + 11 个单元测试)和 e2e `33_multi_version_mangling.sh`。

### 改进

- **构建后端按需为多包做 obj 路径命名空间** —— `plan.cppm` 检测到
  跨包同名源文件(多版本 mangling 后两个 `parse.cppm` 同时存在的常见情形)
  时,自动把 `obj/<file>.o` 改为 `obj/<sanitized-pkg>/<file>.o`,`.ddi`
  扫描产物随之放在 object 同目录下。无碰撞时仍是原始 `obj/<file>.o`
  布局,不影响现有缓存命中。

第二个公开版本。新增 C 语言一等公民支持、xpkg 风格依赖命名空间、包管理子系统骨架重构,以及 lib-root 约定。

### 新增

- **C 语言源文件支持** — `mcpp.toml` 的 `[build]` 段新增 `cflags`、
  `cxxflags`、`c_standard` 三个字段;ninja 后端探测 `.c` 源文件后自动派
  生兄弟 C 编译器(`g++ → gcc`、`clang++ → clang`、跨编译器前缀如
  `x86_64-linux-musl-gcc` 同样适用),发出独立的 `c_object` 规则。
  按文件扩展名分发:`.cppm → cxx_module`、`.c → c_object`、其它 →
  `cxx_object`;dyndep / 模块扫描自动跳过 `.c`。**实测可直接编译
  mbedtls 3.6.1 全部 108 个 `.c` 源文件**(SHA-256 测试向量与 FIPS
  180-4 一致)。

- **lib-root 约定** — 库项目(`kind = "lib"` / `shared`)的 primary
  module interface 默认在 `src/<package-tail>.cppm`,且必须
  `export module <full-package-name>;`(无 `:partition` 后缀);可用
  `[lib].path = "src/foo.cppm"` 显式覆盖(cargo `lib.rs` 风格)。
  违规组合(显式 path 但文件缺失 / 文件 export partition / module 名
  不匹配 [package].name)报 error;约定文件缺失只报 warning,给已有
  项目软迁移时间。纯 binary 项目跳过所有检查。

- **xpkg 风格依赖命名空间** — `mcpp.toml` 现在原生支持三种依赖书写形式:
  - 平铺默认命名空间:`gtest = "1.15.2"` ⇒ `(mcpp, gtest)`,无引号
  - TOML 子表命名空间:`[dependencies.mcpplibs] cmdline = "0.0.2"` ⇒
    `(mcpplibs, cmdline)`,无引号
  - 老式带点字符串(向后兼容):`"mcpplibs.cmdline" = "0.0.2"` 仍能解析
  - CLI 同步:`mcpp add mcpplibs:cmdline@0.0.2` 接受 `<ns>:<name>`
    冒号分隔形式,写出仍是子表写法
  - 解析层在 `DependencySpec` 增加 `namespace_` + `shortName` 结构化
    字段,fetcher / lockfile / cache 等下层逻辑沿用现有完全限定 key。

### 改进

- **`src/pm/` 包管理子系统(7 步重构,全部完成)** — 包管理相关代码
  从 `cli.cppm`(3510→2900 行) / `manifest.cppm` / `lockfile.cppm` /
  `fetcher.cppm` / `publish/xpkg_emit.cppm` 中抽出,集中到独立的
  `src/pm/` 目录下,跟 `build/` / `toolchain/` / `pack/` 平级。
  最终 8 个内部模块:
  - `pm/pm.cppm`(子系统门面,re-export 数据类型)
  - `pm/dep_spec.cppm` — `DependencySpec` + `kDefaultNamespace`
  - `pm/index_spec.cppm` — 占位,等索引仓配置实现
  - `pm/lock_io.cppm` — `mcpp.lock` IO
  - `pm/package_fetcher.cppm` — xlings NDJSON 客户端
  - `pm/resolver.cppm` — `resolve_semver` + `is_version_constraint`
  - `pm/commands.cppm` — `cmd_add` / `cmd_remove` / `cmd_update`
  - `pm/publisher.cppm` — `emit_xpkg` + tarball / sha256 / release helpers

  整个重构严格保持**零行为变更**:每一步独立 PR、独立 CI 通过、独立可
  回滚;旧模块名(`mcpp.lockfile` / `mcpp.fetcher` / `mcpp.publish.xpkg_emit`)
  保留薄 shim 透传到新模块,所有调用点零改动。规划与依赖图见
  `.agents/docs/2026-05-08-pm-subsystem-architecture.md` §3-§5。
- **新增设计文档** `.agents/docs/`:
  - `2026-05-08-package-index-config.md` — 多源包索引仓配置 +
    `mcpp.lock` 索引 commit 锁定 + 两层不可变性
    (L1 publish policy + L2 lock mechanism)
  - `2026-05-08-pm-subsystem-architecture.md` — 包管理子系统目标布局
    与 7 步落地计划

### 修复

- path 依赖的 `[package].name` 比对支持 xpkg 标准 `name` + 旧式
  `<ns>.<name>` 复合名两种形式,兼容当前 mcpp-index 描述符尚未迁移的
  状态。
- module 扫描器解析 partition import(`import :foo`)时,不再把当前
  TU 自己的 partition 后缀拼进 logical name。
  之前 `export module M:bar;` 里的 `import :foo;` 被解析成 `M:bar:foo`
  (没人 provide,产生 7 条 stale warning);现在正确解析为兄弟分区
  `M:foo`。GCC dyndep 实际能分辨,所以 build 不影响,但 mcpp 自己的
  warning 噪音消失。在 `mcpplibs/tinyhttps` 上验证(7 条 warning →
  0 条)。

### 兼容性

向后兼容。老的 `mcpp.toml` / `mcpp.lock` 不需要任何改动即可在 0.0.2 下
继续工作。带引号的 `"ns.name"` 形式继续被解析,只是新写出的 `mcpp add`
会用无引号的子表形式。

## [0.0.1] — 2026-05-07

mcpp 首个公开发版本。

### 已具备的能力

- 基础工程命令：`mcpp new` / `build` / `run` / `clean` / `test`
- C++23 模块（`import std` / `import foo.bar`）一等公民支持
- 跨项目依赖：[mcpp-index](https://github.com/mcpp-community/mcpp-index)
  远程仓库、git、本地 path 三种来源
- SemVer 约束：`"foo" = "^0.0.1"` / `"~1.2.0"` / `">=1, <2"`
- P1689 编译器驱动模块扫描 + ninja `dyndep`
- 跨项目 BMI 持久缓存
- 私有 toolchain 沙盒（`mcpp toolchain install / default / list`），
  跟系统 PATH 完全隔离；首次使用自动装 musl-gcc 默认工具链
- 部分版本号支持（`mcpp toolchain install gcc 15` 自动选最高匹配）
- `mcpp pack` 三种自包含发布模式：
  - `static` — musl 全静态，单文件可分发
  - `bundle-project`（默认）— 只 bundle 项目第三方 .so
  - `bundle-all` — 全自包含含 ld-linux + libc，附 `run.sh` wrapper
- `mcpp self {doctor,env,version,explain}` 自诊断
- 下载 / 安装实时进度（速度、字节数、终端宽度自适应）
- 项目相对路径显示（`@mcpp/...`、project-relative）

### 发布产物（GitHub Release）

- `mcpp-0.0.1-linux-x86_64.tar.gz` — bundled tarball（mcpp + 内置 xlings）
- `mcpp-linux-x86_64.tar.gz` — `latest` 别名
- `install.sh` — `curl | bash` 装机脚本
- `SHA256SUMS` + 各资产 sha256 sidecar
- 二进制为 musl 全静态 ELF，无 PT_INTERP / RUNPATH 依赖，任意 Linux x86_64
  直接可跑

### 限制

- 仅支持 Linux x86_64（glibc / musl 通用）
- macOS / Windows / aarch64 还在路上
- workspace、`mcpp publish --auto`（自动 PR 到 mcpp-index）等功能未发版

### 反馈

接口、命令、产物形态可能在后续小版本调整。issue / 想法 / 协作意向都欢迎到
[issues](https://github.com/mcpp-community/mcpp/issues) 来。
