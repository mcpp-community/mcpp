---
name: mcpp-explain
description: Use when a message names a reason token in brackets, an E code or an MCPP_ diagnostic code and you need its meaning and remedy.
---

# mcpp explain

Describes a code and what to do about it: a reason token (the word in
brackets at the end of a refusal), an `E0001`-style error code, or the
`MCPP_*` code of a JSON diagnostic.

## Examples

```
mcpp explain layer-cycle
mcpp explain E0003
mcpp explain MCPP_USAGE_UNKNOWN_OPTION
```

A code it does not know is answered with the closest known codes.

## Reads, writes, network

Reads only what the binary holds; no project, no home, no network.

## Refusals

An unknown code exits 2 with the closest codes.

## Waits

None.

## Related

- `mcpp why` states how a decision was reached.
- `mcpp build --message-format json` carries the tokens and codes for a program.
- `mcpp --agent-skill-doc`: what to do when the remedy does not remedy.
