---
name: mcpp-pack
description: Use when packaging a program as a distributable bundle, or a library as an interface with prebuilt binaries.
---

# mcpp pack

Builds, then packages: a program becomes a bundle, a library its interface
and prebuilt binaries. Packages go under `target/dist/`.

## Examples

```
mcpp pack
mcpp pack --target x86_64-linux-musl --mode static
mcpp pack --pkg-format tar,okb
mcpp pack --target openkal
mcpp pack mathkit --linkage static,shared
mcpp pack mathkit --toolchain gcc@15.1.0 --toolchain llvm@22.1.8
mcpp pack --from compat.zlib@1.3.2
mcpp pack --list-formats
mcpp pack --message-format json
```

`--mode` states what the machine provides: `system`, `vendored` (default),
`self-contained`, `static`. `--pkg-format` is `tar`, `zip`, `dir`,
`single-file`, `polyglot`, or a format the resolved graph provides. A library
takes one format at a time; `single-file`, `polyglot` and a provided format for
a multi-leg library are refused (use `--target <triple> --pkg-format <name>`).
`mcpp pack --help` lists the options in two groups.

A library gets a leg for each `--target` and `--toolchain`, in each form of
`--linkage`; `[pack]` states them for every pack, and an option stands over it.
Packed with `--target openkal`, one package serves every system. `--from
<package>@<version>` packs a library of an index. docs/12 states the rest.

Build each leg with the oldest toolchain that compiles the library: a leg
serves the C++ library, MSVC toolset, glibc and macOS it was built with and
the later ones, never earlier ones. The pack writes these bounds to
`[distribution.legs]` of the package's `mcpp.toml` (`libstdc++ >=15`,
`glibc >=2.38`); read them before publishing. One toolchain for each C++
library of a target is enough (`gcc` for libstdc++, `llvm` for libc++).

## Reads, writes, network

What `mcpp build` reads and writes, then `target/dist/`.

## Refusals

- `[runtime-closure]`: a library the program loads is not in the package;
  the message names it and the file the link read.
- `[soname-collision]`, `[static-package-in-two-images]`: two images of one
  package; the message names both.
- `--pkg-format` unknown or a list: the message lists the available formats or
  gives the single-format route.
- Everything `mcpp build` refuses.

## Waits

As `mcpp build`; `--lock-wait` bounds it.

## Related

- `mcpp build` builds what it packs; `mcpp run` runs the program first.
- `mcpp emit xpkg --package` writes an index entry for a package it wrote.
- `mcpp publish` publishes the source package instead.
