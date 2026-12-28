# 27 — One Binary On Every System

**Reader:** someone whose program has users on Linux, macOS and Windows.

**The question this chapter answers:** how one build serves all three, and when
it does not.

**Not here:** an executable of each system's own, built from one machine, which is
[24 — Cross-Compilation Over openkal](24-openkal-cross.md); the containers a
package is written in, which are
[10 — Packaging an Application for Release](10-pack-and-release.md).

```sh
mcpp run  --target x86_64-openkal                     # build the image, and run it here
mcpp test --target x86_64-openkal                     # its tests, on this system
mcpp pack --target openkal --pkg-format polyglot      # one file a user starts on each system
mcpp pack --target openkal --pkg-format okb           # the images alone, for `okrun app.okb`
```

Nothing is written in `mcpp.toml` and no source is changed. The machine that
builds needs no toolchain of the other systems.

| to deliver | command | requirement on the user's machine |
|---|---|---|
| one file that starts itself | `mcpp pack --target openkal --pkg-format polyglot` | nothing |
| the images | `mcpp pack --target openkal --pkg-format okb` | `okrun` (`xlings install okrun`) |
| an executable of one system | `mcpp pack --target x86_64-openkal --pkg-format single-file` | nothing |
| a native program for each system | [24](24-openkal-cross.md) | nothing |

## What It Is: `<arch>-openkal` (mcpp 2026.10.26.2)

Every native target produces one artifact per operating system: the source is
shared and the program is not. The target `<arch>-openkal` produces one
artifact per **architecture** — an *ok image* (openkal SPEC clause 12) — that a
loader runs on every system of that architecture. `okrun` is that loader on
Linux, macOS and Windows.

```toml
[package]
name    = "app"
version = "0.1.0"
```

```sh
mcpp build --target x86_64-openkal      # bin/app.oke
mcpp run   --target x86_64-openkal      # okrun bin/app.oke
```

Nothing else is declared (2026.10.27.1+): the target table selects
`openkal-platform` for both rows, and the platform states the toolchain, the
layers, the tools, the conventions below and the runner ([35](35-platforms.md)).

Both built-in openkal targets select platform 0.24.0 by default (2026.11.7.1+).
An explicit `platform` configuration overrides that selection. This platform
preserves the emulated TLS convention through the final ThinLTO link.

OS 0.3 uses the OpenKal 0.24 dependency group. A project retaining OS 0.2.9
selects a platform from the matching 0.23 group explicitly; incompatible
OpenKal minor requirements are rejected during dependency resolution.

| | the platform's statement | the reason |
|---|---|---|
| compile | `--target=<arch>-unknown-none-elf -fPIC -femulated-tls -fvisibility=hidden -fasynchronous-unwind-tables -Xclang -fstack-clash-protection`; on AArch64 also `-ffixed-x18 -mno-outline-atomics`; `-ffreestanding` when the graph supplies no C library | an image is told no operating system; it does not address the thread pointer and does not use the platform register, which two systems reserve; it exports what its source marks `visibility("default")` |
| link | `ld.lld -shared -z max-page-size=65536 -z now --gc-sections --eh-frame-hdr`, entry `ok_main`; an image another loads (`kind = "shared"`) is `lib<name>.okso` with its name | ET_DYN, every segment aligned to the largest protection granularity among the systems; what nothing reaches is discarded, so the requirements note names only the interfaces the program uses |
| finish | `okld note` writes the interfaces the image's strong imports require; `okld check` checks every clause against the image and the `.okso` it needs; only then is `bin/<name>.oke` published | a loader refuses an image that requires an interface the implementation lacks, naming it, and an image that breaks the convention is never published |
| run | `okrun` is the target's default runner, found among the programs the graph built for this machine, then in declared payloads, then on PATH | the loader holds the openkal implementation; the image carries none |

**The kernel interface is fixed; every layer above it is a package.** The C
library and the C++ run-time are the packages the platform names
(`openkal-musl`, `openkal-llvm-runtime`), reported `platform`; a package of the
graph that provides the layer takes the platform's place. An image with neither
is legal: `[target.'cfg(platform = "openkal")'.layers]` switches them off, and
the image defines `ok_main` itself and supplies `__emutls_get_address`. The
payload's libc++ is not offered, because it was configured for the payload's
own system; `import std;` without a C++ run-time in the graph is refused before
anything compiles, saying where the layer was switched off.

**Missing `okld` is a refusal, not a warning.** An image linked without its
requirements note would be refused by every loader; the refusal
(`platform-tool-absent`) names the package that builds it.

## Two Roles, No Ranking (mcpp 2026.11.8.1)

The image rows and the native rows are not tiers of one another; they play two
roles.

- **A release form.** A program that needs only files, processes, the network
  and a terminal can ship one image per architecture as its only release, and
  test that image on every real system. The ecosystem's applications do:
  mcppls-clangd, mcppls and the mcpp-ide backend.
- **A build target.** The native rows (`*-linux-gnu`, `*-linux-musl`,
  `*-windows-msvc`, `aarch64-macos`, Android, iOS, `wasm32-emscripten`,
  `*-none-elf`) are fully supported targets with the same guarantees. Only a
  native row serves:
  - a program released per system that calls system interfaces chosen at
    compile time (mcpp itself);
  - a library, which is compiled into its consumer for the consumer's target;
  - a program that links a system's or a vendor's library (Qt, Vulkan or Metal,
    CUDA or SYCL, Android's `native_activity`, an iOS application);
  - a platform no image reaches (Android, iOS, the Web, bare metal).

Both image rows are `verified` ([21](21-the-target-triple.md)): every host
builds them, and Linux, macOS and Windows each run the image of their
architecture in mcpp's CI.

## An Image Of Another Architecture (mcpp 2026.10.29.1)

`okrun` runs an image of its own architecture (`host = "same-arch"`). On a
machine of another architecture `mcpp run` and `mcpp test` refuse the image and
name `run_under`, the key that states the execution host. With one named, the
runner runs there, and its program is the platform's runner for the image's
architecture: mcpp builds the platform's carrier with nothing carried, for this
system and that architecture, which is the program a self-contained package of
images carries under `libexec/okrun/<os>-<arch>/`. A user-mode emulator is an
execution host; on an x86_64 Linux machine with `qemu-aarch64`:

```toml
[package]
name    = "app"
version = "0.1.0"

[target.aarch64-openkal]
run_under = ["qemu-aarch64"]
```

```
$ mcpp run --target aarch64-openkal
     Packing okrun for linux-aarch64 (openkal-platform 0.18.0's carrier, the runner on the execution host)
     Running `okrun … target/aarch64-openkal/dev/bin/app.oke`
         Via qemu-aarch64  [/…/app/mcpp.toml:6]
```

`mcpp test --target aarch64-openkal` runs the tests the same way.
`MCPP_TARGET_AARCH64_OPENKAL_RUN_UNDER=qemu-aarch64` names the execution host
for one run, and `[target.aarch64-openkal] run_under` in `~/.mcpp/config.toml`
for one machine. `mcpp self env --target aarch64-openkal` reports the runner's
program and its architecture and the execution host's program, or why runs
are refused on this machine. A single file of one image
(`--pkg-format single-file`) is a program of this system and the image's
architecture; a self-contained package of it is the image's tree with that
runner ([10](10-pack-and-release.md)).

## ok Images And The Web

An ok image is position-independent ELF for x86_64 and aarch64 that imports
only `kal_*` and runs in executable memory its loader publishes; an okb holds
ok images only. The web is reached through the `wasm32-emscripten` target, whose
package the `dist-web` provider writes as a page; code written against the
openkal API reaches it through `openkal-emscripten` ([24](24-openkal-cross.md)).

## Reference

- the interface an image is written against, and the image's format:
  [openkal](https://github.com/openkal-org/openkal) and
  [openkal-image](https://github.com/openkal-org/openkal-image)
- the target's rows and the platform that states them:
  [21](21-the-target-triple.md), [35](35-platforms.md)
- containers, signatures and update channels: [10](10-pack-and-release.md)
