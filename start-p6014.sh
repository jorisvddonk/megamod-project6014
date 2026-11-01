#!/bin/bash
# Start the Project 6014 campaign build.
set -e
ROOT="$(cd "$(dirname "$0")" && pwd)"
BUILD="$ROOT/build-p6014"
CONTENT="${P6014_CONTENT:-$HOME/projects/megamod-content-p6014}"
MM_CONTENT="${MM_CONTENT:-$HOME/projects/megamod-content}"
P6014_SRC="${P6014_SRC:-$HOME/projects/project6014/sc2/content}"
CFG="${P6014_CONFIG_DIR:-$HOME/.uqm-megamod-p6014}"

# Always run the incremental build so the launched binary matches the sources.
echo "Building Project 6014 campaign..." >&2
if [ ! -f "$BUILD/build.ninja" ]; then
	cmake -S "$ROOT" -B "$BUILD" -G Ninja -DP6014_CAMPAIGN=ON "${CMAKE_EXTRA_ARGS[@]}"
fi
cmake --build "$BUILD" >/dev/null

# Reassemble every launch: the assembler is idempotent and this keeps
# content (merged star names, explorer art ids) in sync with the tools.
echo "Assembling Project 6014 content at $CONTENT..." >&2
"$ROOT/tools/assemble-campaign-content.py" \
	--mm "$MM_CONTENT" --p6014 "$P6014_SRC" --out "$CONTENT"

# The campaign currently needs SD (1x) presentation; keep its own config dir.
mkdir -p "$CFG"
if [ ! -f "$CFG/uqm.cfg" ]; then
	printf 'resolutionfactor = INT32:0\n' > "$CFG/uqm.cfg"
fi

BIN="$BUILD/Project6014Debug"
[ -x "$BIN" ] || BIN="$BUILD/Project6014"
cd "$ROOT"
# Fresh logs every launch: a stale engine log is worse than none.
: > /tmp/p6014-debug.log
: > /tmp/p6014-engine.log
echo "Debug log: /tmp/p6014-debug.log (engine log: /tmp/p6014-engine.log)" >&2
# Silent by default, because this build is usually launched while something
# else is making noise. P6014_NO_AUDIO=0 ./start-p6014.sh for sound.
exec env UQM_CONFIG_DIR="$CFG" P6014_DEBUG_LOG=/tmp/p6014-debug.log \
	P6014_NO_AUDIO="${P6014_NO_AUDIO:-1}" \
	"$BIN" -n "$CONTENT" --logfile=/tmp/p6014-engine.log "$@"
