#!/bin/bash
# Start the classic MegaMod campaign build.
set -e
ROOT="$(cd "$(dirname "$0")" && pwd)"
BUILD="$ROOT/build-mm"

if [ ! -x "$BUILD/UrQuanMastersDebug" ] && [ ! -x "$BUILD/UrQuanMasters" ]; then
	echo "Building MegaMod (classic)..." >&2
	cmake -S "$ROOT" -B "$BUILD" -G Ninja -DP6014_CAMPAIGN=OFF "${CMAKE_EXTRA_ARGS[@]}"
	cmake --build "$BUILD"
fi

BIN="$BUILD/UrQuanMastersDebug"
[ -x "$BIN" ] || BIN="$BUILD/UrQuanMasters"
cd "$ROOT"
exec "$BIN" "$@"
