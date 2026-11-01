#!/bin/bash
# Start an isolated campaign test instance.
#
# Every run gets its own socket, screenshot directory and logs, because the
# user plays in the same build and may be looking at /tmp/shots right now.
# This script never kills anything and never touches the shared paths.
#
# Usage: tools/test-run.sh [-- extra game args]
# Output (stdout, one KEY=value per line): RUN, DIR, SOCK, SHOTS, LOG, PID
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BIN="${P6014_BIN:-$ROOT/build-p6014/Project6014Debug}"
CONTENT="${P6014_CONTENT:-$HOME/projects/megamod-content-p6014}"
CFG="${P6014_CONFIG_DIR:-$HOME/.uqm-megamod-p6014}"

if [ ! -x "$BIN" ]; then
	echo "no binary at $BIN -- build it first (ninja -C build-p6014)" >&2
	exit 1
fi

RUN="${P6014_RUN:-$(od -An -N3 -tu4 /dev/urandom | tr -d ' ')}"
# Keep run artefacts under ~/.tmp so they survive a reboot (the user reboots
# this machine; /tmp does not persist and is also full of their own captures).
ROOT_DIR="${P6014_TEST_ROOT:-$HOME/.tmp}"
mkdir -p "$ROOT_DIR"
DIR="$ROOT_DIR/p6014-run-$RUN"
SOCK="$DIR/input.sock"
mkdir -p "$DIR/shots"

cd "$ROOT"
env UQM_CONFIG_DIR="$CFG" \
	P6014_DEBUG_LOG="$DIR/debug.log" \
	P6014_CONTROL=1 \
	P6014_CONTROL_SOCKET="$SOCK" \
	UQM_SCR_SHOT_DIR="$DIR/shots/" \
	P6014_AUTONAME=1 \
	P6014_SKIP_INTRO=1 \
	P6014_NO_AUDIO="${P6014_NO_AUDIO:-1}" \
	P6014_VISIT_STARBASE=1 \
	"$BIN" -n "$CONTENT" --logfile="$DIR/engine.log" "$@" \
	>/dev/null 2>&1 &

printf 'RUN=%s\nDIR=%s\nSOCK=%s\nSHOTS=%s\nLOG=%s\nPID=%s\n' \
	"$RUN" "$DIR" "$SOCK" "$DIR/shots" "$DIR/debug.log" "$!"
