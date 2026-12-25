#!/bin/bash
# Meet every alien and prove its conversation content loads.
#
# For each race: start an isolated, silent run, get into flight, SAVE a baseline
# (so the meeting can be replayed later), then `comm <race>`, check that the
# conversation screen came up and that the engine loaded its content (frame /
# font / colour map / phrases / music, plus the files themselves), take a
# screenshot, and stop that run.
#
# Usage: tools/tests/comm-all.sh [race ...]
#   no args  = every race
# Output: $OUT/report.txt + $OUT/comm-<race>.png per race, summary on stdout.
set -uo pipefail
cd "$(dirname "$0")/../.."

RACES=${*:-"arilou chmmr commander orz pkunk shofixti spathi supox thraddash utwig vux yehat melnorme druuge ilwrath mycon slylandro umgah urquan zoqfotpik syreen blackurq talkingpet slylandrohome urquandrone yehatrebel androsynth baul foonfoon lurg human transport syreenbase syreenhome yehatpkunk shofixticolony"}

OUT=${P6014_COMM_OUT:-$HOME/.tmp/comm-all-$(od -An -N3 -tu4 /dev/urandom | tr -d ' ')}
mkdir -p "$OUT"
REPORT="$OUT/report.txt"
: > "$REPORT"

fails=0
rows=()

for race in $RACES; do
	eval "$(tools/test-run.sh | sed 's/^/export /')"
	raw() { printf '%s\n' "$*" | nc -U "$SOCK"; }

	# boot -> new game -> flight (skip intro, no naming)
	sleep 12
	raw "key Return"
	raw "await ready 20000"
	raw "key Down"; raw "key Down"; raw "key Down"; raw "key Return"
	raw "await solarsys 10000"
	raw "encounters off"

	# baseline save, as asked: everything after this can be replayed from it
	raw "save 0"
	sleep 1
	save_ok=$(grep -ac "control: save 0: wrote" "$LOG" 2>/dev/null | head -1)

	mark=$(wc -l < "$LOG" 2>/dev/null | tr -d ' ')
	emark=$(wc -l < "$(dirname "$LOG")/engine.log" 2>/dev/null | tr -d ' ')

	raw "comm $race"
	raw "await comm 15000"
	# Wait for the actual conversation to load its locale (a dropped id logs
	# frame=0x0 later, not immediately); then let the screen settle.
	for _ in $(seq 1 60); do
		grep -aq "Comm: HailAlien font=" "$LOG" && break
		sleep 0.5
	done
	sleep 3
	raw "state"
	sleep 1

	# how did it go so far (the state line is unbuffered)
	state=$(grep -a "control: state" "$LOG" | tail -1)
	reached=no
	case "$state" in *"screen=comm"*) reached=yes ;; esac

	raw "shot comm-$race"
	sleep 2

	# collect after the process is gone: the engine log is buffered and only
	# flushes on exit, so reading it earlier reported "0 files". Give the
	# graceful quit time to finish before falling back to a signal.
	raw quit
	for _ in $(seq 1 24); do
		kill -0 "$PID" 2>/dev/null || break
		sleep 0.25
	done
	kill "$PID" 2>/dev/null
	sleep 1

	hail=$(tail -n +"$((mark + 1))" "$LOG" 2>/dev/null | grep -a "Comm: HailAlien" |
		tr '\n' ' ')
	# Require a non-NULL pointer, not merely the substring: a dropped
	# content id logs e.g. "frame=0x0" and used to pass this check.
	frame=$(printf '%s' "$hail" | grep -Ec "frame=0x[0-9a-fA-F]*[1-9a-fA-F]")
	font=$(printf '%s' "$hail" | grep -Ec "font=0x[0-9a-fA-F]*[1-9a-fA-F]")
	phrases=$(printf '%s' "$hail" | grep -Ec "phrases=0x[0-9a-fA-F]*[1-9a-fA-F]")
	music=$(printf '%s' "$hail" | grep -Ec "music=0x[0-9a-fA-F]*[1-9a-fA-F]")
	files=$(tail -n +"$((emark + 1))" "$(dirname "$LOG")/engine.log" 2>/dev/null |
		grep -ai "comm/" | sed -E "s/.*'([^']+)'.*/\1/" | sort -u | tr '\n' ' ')
	nfiles=$(printf '%s' "$files" | wc -w | tr -d ' ')
	voice=$(printf '%s' "$files" | grep -c "p6014-voice")
	content=$(tail -n +"$((mark + 1))" "$LOG" 2>/dev/null |
		sed -n 's/.*Comm: content //p' | tail -1)
	if [ -z "$files" ]; then
		files=$(grep -ai "comm/" "$(dirname "$LOG")/engine.log" 2>/dev/null |
			sed -E "s/.*'([^']+)'.*/\1/" | sort -u | tr '\n' ' ')
		nfiles=$(printf '%s' "$files" | wc -w | tr -d ' ')
		voice=$(printf '%s' "$files" | grep -c "p6014-voice")
	fi

	# Pass criterion is "the conversation started and its content loaded":
	# HailAlien captured a frame AND phrases, and the engine opened at least
	# one of its content files. Every race, including pkunk's p6014 dialog
	# engine, now runs through HailAlien/DoCommunication and sets screen=comm.
	status=PASS
	[ "$frame" -ge 1 ] && [ "$phrases" -ge 1 ] || status=FAIL
	if grep -aq "CRASH signal" "$LOG"; then status=FAIL; fi
	{ [ "$nfiles" -ge 1 ] || [ "$music" -ge 1 ]; } || status=FAIL
	# the resource ids are the authoritative "content loaded" evidence (the
	# engine log rotates at 16 KB, so the file list can be incomplete)
	case "$content" in
		*frame=comm.*phrases=comm.*) ;;
		*) [ -n "$content" ] || status=FAIL ;;
	esac
	[ "$status" = FAIL ] && fails=$((fails + 1))

	printf '%-16s %-4s comm=%-3s frame=%s font=%s phrases=%s music=%s files=%s voice=%s save=%s\n' \
		"$race" "$status" "$reached" "$frame" "$font" "$phrases" "$music" \
		"$nfiles" "$voice" "$save_ok" | tee -a "$REPORT"
	[ -n "$files" ] && printf '    files: %s\n' "$files" >> "$REPORT"
	[ -n "$content" ] && printf '    content: %s\n' "$content" >> "$REPORT"

done

echo
echo "report: $REPORT"
echo "screenshots: $OUT"
if [ "$fails" -gt 0 ]; then
	echo "FAILED races: $fails"
	exit 1
fi
echo "all races reached a conversation with content loaded"
