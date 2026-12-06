---
name: mcpp-run
description: Use when building and running one of the project's programs, passing it arguments, or asking how it would be started.
---

# mcpp run

Builds the project, then runs a program target. Arguments after `--` reach
the program unchanged.

## Examples

```
mcpp run
mcpp run server -- --port 8080
mcpp run --release
mcpp run --target aarch64-linux-musl
mcpp run --file data/input.txt
mcpp run --print-launch --message-format json
mcpp run --list-runners
```

The program finds the project environment's tools and runtimes
(`[xlings.workspace]`, `mcpp add xim:<name>`) on `PATH`. Of several programs,
name the one to run. A target this host cannot execute
runs through the runner the target states (an emulator, a device); `--runner`
names another and `--no-runner` runs the file directly.

## Reads, writes, network

What `mcpp build` reads and writes, then the program runs in the project
directory (or, with `--file`, in a directory of the build tree). The exit
status is the program's.

## Refusals

- A program the project does not have: the message lists the programs.
- A runner that is not enabled: the message carries `[runner-not-enabled]`
  and says how to enable it; `--list-runners` lists the named runners.
- Everything `mcpp build` refuses.

## Waits

As `mcpp build`; `--lock-wait` bounds it. The program itself is not waited
on by mcpp's locks.

## Related

- `mcpp build` builds what it runs; `mcpp test` runs the tests.
- `mcpp pack` ships the program; `mcpp toolchain list` names the runners of a target.
- `mcpp add xim:<name> --when run` puts an emulator or a probe in its environment.
