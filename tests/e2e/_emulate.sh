#!/usr/bin/env bash
# _emulate.sh — a program of another architecture, run under a user-mode emulator.
#
# THE EMULATOR'S OWN END IS NOT THE PROGRAM'S. The static qemu-user 7.2.0 the
# package index serves is ended by SIGSEGV now and then where the kernel places
# things at random addresses: 11 of 4 000 runs of one program, none of 4 000
# with fixed addresses, none of 1 800 under qemu 8.2.2 (2026-12-24, mcpp#1027 UP-21).
# It says nothing then; a signal that ended the program it names ("uncaught
# target signal"). A run that ended so is done again, three times at most.
#
# Usage:   source "$(dirname "${BASH_SOURCE[0]}")/_emulate.sh"
#          ran="$(emulate "$runner" "$bin")" || fail "$ran"

emulate() {
    local out status try
    for try in 1 2 3; do
        status=0
        out="$("$@" 2>&1)" || status=$?
        if [ "$status" != 139 ] || [ -n "$out" ]; then break; fi
    done
    [ "$status" = 0 ] || out="$out (status $status)"
    printf '%s\n' "$out"
    return "$status"
}
