---
name: mcpp-test
description: Use when building and running the project's tests, selecting tests or cases, reading results as JSON, or building tests for another machine.
---

# mcpp test

Builds every `tests/**/*.cpp` as a test program and runs it. Arguments after
`--` reach each test program.

## Examples

```
mcpp test
mcpp test unit/math
mcpp test unit/math -- --gtest_filter=Math.Adds
mcpp test --no-run '!slow/'
mcpp test --list
mcpp test --failed
mcpp test --case "parser/*"
mcpp test --message-format json
mcpp test --since origin/main
mcpp test --shard 1/4
mcpp test --target aarch64-linux-musl --no-run --archive tests.tar
```

Tests find the project environment's tools (`[xlings.workspace]`, `mcpp add
xim:<name>`) on `PATH`. A pattern selects test programs by path (a substring of
the name); `!<text>` leaves out those whose name contains it, unbuilt. `--case` selects the cases of a
program that speaks the test protocol (mtest); other frameworks take their
own filter after `--`.

## Reads, writes, network

What `mcpp build` reads and writes; the run's results are kept in the
project's store, which `--failed` and `--shard` read.

## Results

`--message-format json` writes one NDJSON record per test and a `summary` per
member. Exit 0: every test passed; 1: a test failed; 2: a test could not run.
`--timeout SECS` kills a test still running (default 300).

## Refusals

- No test matches the pattern: `mcpp test --list` lists them.
- Everything `mcpp build` refuses.

## Waits

As `mcpp build`; `--lock-wait` bounds it.

## Related

- `mcpp build` builds the tests' code; `mcpp run` starts one program.
- `mcpp add --dev` adds a test framework (`compat.gtest`, `mcpplibs.mtest`).
- `mcpp why flags` states how a test was compiled.
