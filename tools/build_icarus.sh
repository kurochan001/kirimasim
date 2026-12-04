#!/bin/sh
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# Builds the Icarus Verilog development version that the P1 gate compares
# against (TEST_SUITE.md, "Simulators compared against" and "How the P1
# passing conditions are measured").
#
#   tools/build_icarus.sh [--release-13] [<install dir>]
#
# By default, use the commit pinned by sv-tests. --release-13 selects the
# stable reference used by the P5 cocotb comparison. The source is fetched and built
# only; nothing here reads it (clean room, CLAUDE.md). The default install
# directory is $XDG_CACHE_HOME/kirimasim/icarus-<commit> (or ~/.cache/...).
# Prints the path of iverilog when done. Building again is skipped if the
# install directory already has it.
#
# Needs git, autoconf, gperf, a C++ compiler, and bison and flex new enough
# for Icarus (on macOS, the Homebrew ones are used when present).

set -eu

COMMIT=04cc493506bd4d75c861cfc9961e2a56517d7cc6
if [ "${1:-}" = --release-13 ]; then
    COMMIT=dfeee909ed9f20b4870dd93423156c0170c0e1ff
    if [ "$(uname -s)" = Darwin ]; then
        # The stable driver uses the SDK declaration of _NSGetExecutablePath.
        CPPFLAGS="-include mach-o/dyld.h${CPPFLAGS:+ $CPPFLAGS}"
        export CPPFLAGS
    fi
    shift
fi
URL=https://github.com/steveicarus/iverilog.git

CACHE=${XDG_CACHE_HOME:-$HOME/.cache}/kirimasim
PREFIX=${1:-$CACHE/icarus-$COMMIT}
if [ -x "$PREFIX/bin/iverilog" ]; then
    echo "$PREFIX/bin/iverilog"
    exit 0
fi

for d in /opt/homebrew/opt/bison/bin /opt/homebrew/opt/flex/bin /usr/local/opt/bison/bin \
    /usr/local/opt/flex/bin; do
    if [ -d "$d" ]; then PATH="$d:$PATH"; fi
done
export PATH

SRC=$(mktemp -d "${TMPDIR:-/tmp}/icarus-src.XXXXXX")
trap 'rm -rf "$SRC"' EXIT
git -C "$SRC" init -q
git -C "$SRC" fetch -q --depth 1 "$URL" "$COMMIT"
git -C "$SRC" checkout -q FETCH_HEAD

JOBS=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)
(
    cd "$SRC"
    sh autoconf.sh >/dev/null
    ./configure -q --prefix="$PREFIX"
    make -s -j"$JOBS" >/dev/null
    make -s install >/dev/null
)
echo "$PREFIX/bin/iverilog"
