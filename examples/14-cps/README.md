# 14 — A package described by CPS

```
third_party/prefix/   an installation another build system made, with lib/cps/Greeting/Greeting.cps
app/                  a program whose build.mcpp declares the package by that description
```

```bash
cd app && mcpp run          # hello from a CPS package
```

Full reference: [docs/14 — The Common Package Specification](../../docs/14-cps.md).

## What the declaration does

`build.mcpp` states one thing:

```cpp
mcpp::cps_package greeting;
greeting.name = "Greeting";
greeting.prefix("../third_party/prefix");
greeting.submit();
```

The engine finds `Greeting.cps` where CMake would, checks the platform it states
against the build's, takes the package's default components and applies what
they state as the directives a program writes itself: here `include-dir` for
`@prefix@/include/greeting` and `cxxflag`/`cflag` for `GREETING_TEXT`. A
compiled component adds its library by path (`link-flag`) and, for a shared
library, its directory as a run-time search directory; the modules it describes
are imported by name. The program's record
holds those directives; editing `Greeting.cps` runs the program again.

The package is not a dependency of `cps-app` in mcpp's graph: it is not locked,
and `cps-app`'s own consumers do not see its headers. A package mcpp should
resolve, lock and build belongs in `[dependencies]`; CPS is how a package that
another build system installed reaches a build.

## The other direction

A library `mcpp pack` writes carries a `.cps` for each leg, which CMake reads;
[`05-lib-distribution/cmake-consumer`](../05-lib-distribution/cmake-consumer/)
uses one.
