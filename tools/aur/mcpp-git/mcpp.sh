#!/bin/sh
# mcpp launcher (Arch / AUR mcpp-git package).
#
# The AUR package installs mcpp read-only under /opt/mcpp (shared by every
# user). But mcpp WRITES its registry, BMI/metadata caches, logs and downloaded
# toolchains into MCPP_HOME at run time — that has to be a per-user, writable
# location, never /opt.
#
# mcpp resolves MCPP_HOME from the binary's real path (/proc/self/exe, which
# resolves symlinks), so a plain /usr/bin symlink would make MCPP_HOME land in
# the root-owned /opt tree and every command would fail to write. This wrapper
# pins it:
#
#   MCPP_HOME — per-user home (default ~/.mcpp, same as install.sh)
#
# A value the user already exported is kept.
set -eu

MCPP_OPT="/opt/mcpp"

export MCPP_HOME="${MCPP_HOME:-$HOME/.mcpp}"

exec "$MCPP_OPT/bin/mcpp" "$@"
