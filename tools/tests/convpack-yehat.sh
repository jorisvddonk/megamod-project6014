#!/bin/bash
# Drive the bundled Yehat convpack sample through the debug tools overlay:
# compile & play it in the real conversation player, verify the Yehat comm
# graphics set is used, then verify the end-of-run diff screen and Enter
# returning to the current game screen.
set -uo pipefail
cd "$(dirname "$0")/../.."

SAMPLE_DIR="$PWD/src/uqm/convpack_samples/yehat_contact"
export P6014_CONVPACK_ROOTS="$SAMPLE_DIR"
export P6014_RUN="${P6014_RUN:-convyehat-$(date +%s)}"
eval "$(tools/test-run.sh | sed 's/^/export /')"
echo "DIR=$DIR PID=$PID"

raw() { printf '%s\n' "$*" | nc -U "$SOCK"; }
key() { raw "key $*"; sleep 0.35; }
wait_log() {
	local pat="$1" max="${2:-60}" i
	for i in $(seq 1 "$max"); do
		grep -aq "$pat" "$LOG" && return 0
		sleep 0.5
	done
	return 1
}
fails=0
check() {
	if eval "$2"; then
		echo "PASS $1"
	else
		echo "FAIL $1"
		fails=$((fails + 1))
	fi
}

# boot -> new game -> flight
sleep 12
raw "key Return"
raw "await ready 20000"
key Down; key Down; key Down; key Return
raw "await solarsys 10000"
raw "encounters off"

# F12 -> Convpack -> Compile & play convpack... -> yehat_contact pack
key F12
sleep 0.6
key Return                 # Convpack
sleep 0.4
key Down; key Down; key Return
sleep 0.4
key Return                 # pick yehat_contact

if wait_log "Comm: content frame=comm.yehat.graphics" 90; then
	yehat_gfx=1
else
	yehat_gfx=0
fi
wait_log "QuestVM: TzoIntro finished" 30 || true
sleep 1.0
raw "shot 1-yehat-subtitle"; sleep 0.3
sleep 5.0
raw "shot 2-yehat-options"; sleep 0.3
raw "state"
# Ask about the fleet, then say goodbye.
key Return
sleep 6.5
raw "shot 3-yehat-reply"; sleep 0.3
key Down; key Return
wait_log "Comm: DebugPlayConversation done" 40 || true
sleep 1.2
raw "shot 4-run-diff"; sleep 0.3
raw "key PageDown"; sleep 0.4
raw "shot 5-run-diff-global"; sleep 0.3
key Return                 # Enter: go to current screen
sleep 1.2
raw "shot 6-current-screen"; sleep 0.3
raw "state"

alive=0
if kill -0 "$PID" 2>/dev/null; then alive=1; fi
raw "quit"
for _ in $(seq 1 24); do kill -0 "$PID" 2>/dev/null || break; sleep 0.25; done
kill "$PID" 2>/dev/null
sleep 1

state_line=$(grep -a "control: state" "$LOG" | tail -1)
check "Yehat comm graphics loaded" "[ \"\$yehat_gfx\" = 1 ]"
check "race portrait selection logged" "grep -aq \"debug portrait race 'yehat'\" \"\$LOG\""
check "conversation choices posted" \
	"grep -aq 'C response: ref=.*text=How is the Yehat fleet?' \"\$LOG\""
check "conversation finished" "grep -aq 'Comm: DebugPlayConversation done' \"\$LOG\""
check "Enter left debug tools for current screen" \
	"case \"\$state_line\" in *screen=solarsys*comm=0*) true ;; *) false ;; esac"
check "no crash signal" "! grep -aq 'CRASH signal' \"\$LOG\""
check "process survived to quit" "[ \"\$alive\" = 1 ]"
check "screenshots captured" \
	"[ \"\$(ls \"\$DIR/shots\"/*.png 2>/dev/null | wc -l)\" -ge 5 ]"

echo "shots: $DIR/shots"
grep -aE "CRASH|SIG|debug portrait race|Comm: content|QuestVM: TzoIntro|C response|Comm: HailAlien done|control: state" "$LOG" | tail -30
[ "$fails" -eq 0 ]
