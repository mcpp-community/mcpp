#!/usr/bin/env bash
# pinned_mcpp.sh [directory] -- the mcpp the project in the directory (default: here) names for itself:
# `[dependencies] mcpp` of its xlings.toml, or `workspace.mcpp` of the .xlings.json a project had before
# xlings 2026.12.15.1. Nothing is printed where neither file names one.
set -euo pipefail
at="${1:-.}"
if [ -f "$at/xlings.toml" ]; then
  awk '
    /^[[:space:]]*\[/ { deps = ($1 == "[dependencies]"); next }
    deps && /^[[:space:]]*"?(xim:)?mcpp"?[[:space:]]*=/ {
      sub(/^[^=]*=[[:space:]]*/, "")
      quote = substr($0, 1, 1)
      if (quote == "\"" || quote == "\047") { $0 = substr($0, 2); print substr($0, 1, index($0, quote) - 1) }
      exit
    }' "$at/xlings.toml"
elif [ -f "$at/.xlings.json" ]; then
  sed -n 's/.*"\(xim:\)\{0,1\}mcpp"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\2/p' "$at/.xlings.json" | head -1
fi
