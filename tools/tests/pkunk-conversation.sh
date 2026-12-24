#!/bin/bash
# Drive the p6014 conversation manager (pkunk) through a full exchange:
# greet -> pick an ORLY option -> read the multi-line reply -> return to the
# main node -> pick the exit option -> verify the comm tears down cleanly.
#
# Isolated run via tools/test-run.sh; never touches the player's session.
# Evidence: $DIR/shots/*.png and $DIR/debug.log.
set -uo pipefail
cd "$(dirname "$0")/../.."

export P6014_RUN="${P6014_RUN:-qmpkunk-$(date +%s)}"
eval "$(tools/test-run.sh | sed 's/^/export /')"
echo "DIR=$DIR PID=$PID"

raw() { printf '%s\n' "$*" | nc -U "$SOCK"; }
key() { raw "key $*"; sleep 0.3; }
fails=0
check() {
	if eval "$2"; then
		echo "PASS $1"
	else
		echo "FAIL $1"
		fails=$((fails + 1))
	fi
}

# boot -> new game -> flight (skip intro, no naming)
sleep 12
raw "key Return"
raw "await ready 20000"
key Down; key Down; key Down; key Return
raw "await solarsys 10000"
raw "encounters off"

# Pkunk comm: greeting plays as subtitles, then the ORLY node's 3 options.
raw "comm pkunk"
raw "await comm 15000"
sleep 16
raw "shot 1-greeting-options"; sleep 0.3
raw "state"

# Pick ORLY option 1 ("Did we speak back at Gamma Kreuger?"); its 8-line
# reply plays, then the main node's 7 options are posted.
key Return
sleep 15
raw "shot 2-main-options"; sleep 0.3

# Wrap to the last option ("Hasta la vista!") and leave behind .done.
key Up
raw "shot 3-exit-highlighted"; sleep 0.3
key Return
sleep 8
raw "shot 4-after-exit-reply"
raw "state"

for _ in $(seq 1 30); do
	grep -aq "Comm: HailAlien done" "$LOG" && break
	kill -0 "$PID" 2>/dev/null || break
	sleep 0.5
done
sleep 0.5
raw "shot 5-after-exit"
raw "state"
if kill -0 "$PID" 2>/dev/null; then
	alive=1
	raw "quit"
	for _ in $(seq 1 24); do kill -0 "$PID" 2>/dev/null || break; sleep 0.25; done
	kill "$PID" 2>/dev/null
else
	alive=0
fi
sleep 1

check "opened pkunk text" "grep -aq \"conv: 'pkunk' opened\" \"\$LOG\""
check "ORLY options use option lines" \
	"grep -aq 'C response: ref=1 text=Did we speak back at Gamma Kreuger?' \"\$LOG\""
check "main node options posted after reply" \
	"grep -aq 'C response: ref=7 text=Hasta la vista!' \"\$LOG\""
check "comm finished cleanly" "grep -aq 'Comm: HailAlien done' \"\$LOG\""
check "no crash signal" "! grep -aq 'CRASH signal' \"\$LOG\""
check "process survived to quit" "[ \"\$alive\" = 1 ]"
check "screenshots captured" \
	"[ \"\$(ls \"\$DIR/shots\"/*.png 2>/dev/null | wc -l)\" -ge 5 ]"

echo "shots: $DIR/shots"
grep -aE "CRASH|SIG|conv: FAILED|Comm: HailAlien done|C response" "$LOG" | tail -20
[ "$fails" -eq 0 ]
