---
name: Bug
about: mcpp does something other than its documentation states, or fails
title: ''
labels: bug
---

## Summary

<!-- One or two sentences: what happens, and where. -->

## Reproduce

<!-- The smallest project and the commands. The files in full, or a repository and a commit. -->

```toml
# mcpp.toml
```

```console
$ mcpp build
```

## Expected and actual

<!-- What the documentation or the specification states, with its place, and what mcpp did
     instead: the whole output, not a summary of it. -->

## Environment

<!-- `mcpp --version`, and `mcpp self env` for the target in question. -->

## What was tried

<!-- Each step with its result; a step that changed nothing is worth a line. Leave out what
     does not apply. -->

- `mcpp explain <code>`:
- `mcpp why <topic>`:
- after `mcpp clean`:
- with `--cache off`:
- with another toolchain (`--toolchain <spec>`):
- with an earlier mcpp:

## Research

<!-- The source (file and line), the clause of a specification, the defect of a compiler or a
     linker, an issue like this one. With nothing found, say where you looked. -->

## Direction (optional)

<!-- How it might be corrected, and what that would touch. -->

## Authorship

<!-- Written by a person, by an agent, or by an agent and read by a person. -->
