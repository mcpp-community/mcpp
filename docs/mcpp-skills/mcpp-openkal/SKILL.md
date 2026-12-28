---
name: mcpp-openkal
description: Use when building for another system or architecture from this machine, or when one file is to run on Linux, macOS and Windows - targets, the openkal image, okrun, and packing for several systems.
---

# Building for other systems

mcpp cross-builds from any host. The toolchain, the C library and the C++ library of the target
are packages it installs; nothing of the other system is needed on this machine.

## Which target

| to deliver | `--target` |
|---|---|
| one file for Linux, macOS and Windows | `x86_64-openkal`, `aarch64-openkal`; `openkal` is both |
| a Linux program with no dependency | `x86_64-linux-musl`, `aarch64-linux-musl` |
| a Windows program | `x86_64-windows-gnu`; `x86_64-windows-msvc` on Windows |
| a macOS program | `aarch64-macos` |
| a web page | `wasm32-emscripten` |
| Android, iOS, a board | `aarch64-linux-android`, `aarch64-ios`, `riscv64-none-elf` and others |

`mcpp toolchain list` names the targets this host serves, and `mcpp self env --target <t>` what
one is built with.

```
mcpp build --target aarch64-linux-musl
mcpp run --target x86_64-openkal
mcpp test --target x86_64-openkal
mcpp pack --target openkal --pkg-format polyglot
mcpp pack --target x86_64-linux-musl --target x86_64-windows-gnu
```

## One binary on every system

`<arch>-openkal` is an ok image: one program for each architecture, written against openkal, an
interface of files, processes, network, memory, time and terminals that has an implementation for
each system. No key and no change of source is needed.

- `mcpp run` and `mcpp test` start it here through `okrun`, which mcpp builds.
- `--pkg-format polyglot` makes one file a user starts on each system; `single-file` one program
  of one system that carries the image; `okb` the images alone, for `okrun app.okb`
  (`xlings install okrun`).
- `--mode self-contained --systems all` makes a tree that carries the runner of every system.

Use a native target instead when the program calls the interfaces of one system (Win32, Metal,
CUDA), links a vendor's library, or is itself a library.

## In mcpp.toml

Nothing is required. What differs between targets is under a selector:

```toml
[target.'cfg(os = "windows")'.build]
sources = ["src/os/windows/*.cppm"]

[pack]
targets = ["openkal"]
```

Code asks the target with `if constexpr (mcpplibs::os::is_windows)` from `mcpplibs.os`, whose
processes, files and terminals work on every target, an image included.

## Reading a refusal

- `[unknown-target]`: the spelling; `mcpp toolchain list`.
- A program of another architecture is built and not run here; `mcpp explain` and the `help:`
  line name the key (`run_under`) that states an emulator.

## Related

- `mcpp build`, `mcpp pack`, `mcpp toolchain` have the options.
- https://github.com/mcpp-community/mcpp/tree/main/docs chapters 21 (targets), 24 (cross
  building), 27 (one binary), 40 (boards); https://github.com/openkal-org/openkal.
