---
name: mcpp-usage
description: Use when helping users install, configure, or use mcpp - the C++23 modular build tool. The usage lives in docs/mcpp-skills and in the binary.
---

# mcpp usage

How to use mcpp is stated once, in the sheets under
[`docs/mcpp-skills/`](../../../docs/mcpp-skills/mcpp/SKILL.md), which the build renders into
the binary:

```
mcpp --agent-skill-doc             # the root sheet and an index of the commands' sheets
mcpp <command> --agent-skill-doc   # one command's sheet
mcpp --agent-skill-doc <word>      # a command, a topic (project, plugins, openkal) or a package
```

Install mcpp with `xlings install mcpp -y`, or on Linux and macOS with
`curl -fsSL https://github.com/mcpp-community/mcpp/releases/latest/download/install.sh | bash`.
The user documentation is [`docs/`](../../../docs/README.md).
