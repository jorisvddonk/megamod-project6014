# Test plan

Living document. **Every change to campaign behaviour gets a check here**, and no
fix counts as done until the check has been run and evidence saved. Keep it
short enough to actually use: if a step is not reproducible by someone else in
the next session, it is not a test.

Two audiences:

* **Agents** — sections 1-4 are scripted, no human eyes needed.
* **Humans** — section 5 is a ten minute pass with the build you just made.

---

## 0. Layout, logs, artefacts

| Thing | Where |
| --- | --- |
| MegaMod (classic) build | `build-mm/UrQuanMastersDebug` |
| Campaign build | `build-p6014/Project6014Debug` |
| Campaign launcher | `./start-p6014.sh` (builds, assembles content, runs) |
| Campaign content | `~/projects/megamod-content-p6014` (rebuilt every launch) |
| p6014 source/content | `~/projects/project6014/sc2` (`P6014_SRC` overrides) |
| Campaign config | `~/.uqm-megamod-p6014/uqm.cfg` |
| Campaign log | `/tmp/p6014-debug.log` (crash backtraces land here) |
| Engine log | `/tmp/p6014-engine.log` |
| Control socket | `/tmp/p6014-input.sock` |
| Screenshots | `$UQM_SCR_SHOT_DIR`, e.g. `/tmp/shots/` |

Evidence lives with the change: screenshots in the session, published to the
cafe session `p6014-port` when the user needs to see it. Never ask the user to
check something you can capture yourself.

---

## 1. Build gate (agent, ~2 min)

Both campaigns must stay green, always:

```sh
ninja -C build-mm      # must be 0 errors
ninja -C build-p6014   # must be 0 errors
```

If a new file was added and is not picked up: `rm -f build-*/obj/release/make.depend`
(or rerun the cmake configure) before rebuilding.

## 2. Content gate (agent, ~1 min)

```sh
python3 tools/assemble-campaign-content.py \
    --mm ~/projects/megamod-content \
    --p6014 ~/projects/project6014/sc2/content \
    --out ~/projects/megamod-content-p6014
```

* Must exit 0 and end with `content assembled at ...`.
* Must be **idempotent**: run it twice, `diff -r` a snapshot of the output
  directory taken between the runs (or compare file hashes). Any diff is a bug.
* Art invariants worth eyeballing: SIS panel frame is 252x548, outfit frames
  972x748, starbase backdrop is the **blue** Procyon art (red = slave shield,
  wrong for Procyon).

Solar system generation must stay identical to p6014:

```sh
python3 tools/compare-solsys.py   # 502/502 systems, 2018/2018 surfaces
```

## 3. Headless drive harness (agent)

The game is driven over a unix socket with real SDL key events, so the whole
input path is exercised. No OS input automation (macOS blocks it).

### Isolation rules (hard)

The user plays the same build in parallel, so automated runs must never collide:

* **Never `pkill`/`killall` the game.** Only kill an instance you started,
  by exact PID, after checking `ps -E -o pid,command -p <pid>` shows your own
  `P6014_CONTROL_SOCKET`/`UQM_SCR_SHOT_DIR`.
* **Never delete or reuse** `/tmp/shots`, `/tmp/p6014-input.sock` or
  `/tmp/p6014-debug.log` — the user relies on them.
* Every run gets its own run id and its own socket, screenshot and log paths.
* Do not use `./start-p6014.sh` for automated runs while the user may be
  playing: it rebuilds, reassembles content and truncates the shared logs.
  Launch the built binary directly via `tools/test-run.sh`.

```sh
# starts an isolated instance; prints RUN, DIR, SOCK, SHOTS, LOG, PID
eval "$(tools/test-run.sh | sed 's/^/export /')"
```

Environment it sets for you:

| var | meaning |
| --- | --- |
| `P6014_CONTROL=1` | enable the socket |
| `P6014_CONTROL_SOCKET` | this run's socket |
| `UQM_SCR_SHOT_DIR` | this run's screenshot dir |
| `P6014_DEBUG_LOG` | this run's log (crash backtraces land here) |
| `P6014_SKIP_INTRO=1` | skip logo/splash/intro cutscenes (~3.5 min saved) |
| `P6014_AUTONAME=1` | skip captain/ship naming |
| `P6014_VISIT_STARBASE=1` | enable the `touch /tmp/p6014-starbase` docking trigger (note: that trigger path is shared — do not use it while the user is playing) |

Socket protocol (one command per line):

```
key <name>      press+release       down <name> / up <name>
keycode <n>     by SDLK value       sleep <ms>
shot            save a PNG to $UQM_SCR_SHOT_DIR
quit            post SDL_QUIT
goto planet <n> / goto star <x> <y> / encounters on|off / state
```

`shot` saves the **software canvas** converted to RGB24 — the only capture that
works while the display is locked (the renderer back buffer is blank then).

Rules for driving:

* With `P6014_SKIP_INTRO=1` there is no intro to sit through; without it, do not
  press keys during the intro (~200 s), it corrupts the flow.
* Screenshot at every state change; navigate by looking, not by assuming.
* Vanilla p6014 is driveable too (`~/projects/project6014`, `devcontrol.c`) and
  is the behaviour reference.

### Automation commands (campaign build only)

These skip the flying, so a test can reach a screen in seconds instead of
minutes. Same socket, one per line; they are queued by the socket thread and
**applied on the game thread at the start of the next frame**, so follow them
with `sleep` before `shot`/`state`. They do nothing (and log why) on the wrong
screen, so check `/tmp/p6014-debug.log` (`control: ... ignored`) if a script
seems stuck. Only `P6014_CAMPAIGN` builds have them; `build-mm` ignores them.

```
goto planet <n>    orbit planet n (1-based, the numbering in the SIS title)
                   and start the orbit/planet encounter, as if you flew there
goto star <x> <y>  move to universe/starmap coords x y in hyperspace; leaves
                   a solar system first if needed. Exact star coords enter
                   that system (what flying into the star does)
encounters on|off  default on; off = no random hyperspace encounters and no
                   in-system NPC fleets. Explicit triggers (goto planet,
                   starbase) still work
state              log (to /tmp/p6014-debug.log) the activity flags, space
                   (hyperspace/quasispace/ip), ship + ip + hyperspace coords,
                   system index and orbit=<planet> (0 = not in orbit,
                   moons report the planet they orbit)
await <cond> [ms]  block the socket (so the next line is not read) until the
                   condition holds, default timeout 20 s. Logs the match time
                   or a TIMEOUT with the state it saw
assert <cond>      fail fast: logs ASSERT FAILED and aborts the process
                   (SIGABRT -> crash handler backtrace) instead of hanging
```

Conditions (all also accept a `no-` prefix, e.g. `no-encounter`, `no-orbit`):

```
ip | hyperspace | orbit | ready | encounter | no-encounter
system <n>     star_array index of the current system
planet <n>     planet number in orbit (1-based)
star <x> <y>   universe coords, within 60 units
```

Prefer `await`/`assert` over `sleep`: a sleep either wastes time or races.
Typical step:

```sh
printf 'goto star 7908 6269\nawait system 290 20000\nstate\n' | nc -U "$SOCK"
printf 'goto planet 1\nawait planet 1 10000\nshot\n' | nc -U "$SOCK"
```

Reaching a planet: `goto star 5742 8268` (Procyon) then `goto planet 2`, e.g.

```sh
printf 'goto star 5742 8268\nsleep 3000\nstate\n' | nc -U /tmp/p6014-input.sock
printf 'goto planet 2\nsleep 4000\nstate\nshot\n' | nc -U /tmp/p6014-input.sock
grep 'control: state' /tmp/p6014-debug.log | tail -2
```

## 4. Screen matrix (agent)

Pass criteria are visual facts that can be asserted from a screenshot.

| Screen | How to reach | Pass |
| --- | --- | --- |
| Main menu | startup | p6014 main menu art, no missing/black frames |
| New game + intro | Return ×2 | intro slides advance, skip works, no band behind slide text |
| Solar system (Procyon) | after intro → NAVIGATE | systems/planets match p6014 (`compare-solsys.py` for data; art check by eye) |
| SIS panel | any flight screen | no black boxes behind text; `FUEL`/`CREW` labels and values sit in the panel's **black** columns; `CAPTAIN`/ship name in the header; RU bar in the green strip; Explorer ship is smooth HD, not chunky |
| Comm screen | dock → talk | speech drawn over the scene with a **thin outline**, no black band; replies indented inside the blue panel and wrapped inside it; oscilloscope/scroll slider sane |
| Starbase menu | dock | blue Procyon backdrop; buttons wide enough for MegaMod's labels; no overflow off the art |
| Outfit | starbase → Outfit Starship | p6014 layout + HD art, fuel bar/lander icons aligned; adding fuel/modules updates the SIS **and does not hang or crash**; Escape returns to the starbase |
| Shipyard | starbase → Shipyard | ship list/blueprint aligned, captain names legible, Escape returns |
| Super Melee | starbase/GAME menu | 6x5 picker, all 30 ships selectable, campaign ships appear |
| Planet landing | orbit → land | lander UI, cargo, reports |
| Save / load | GAME menu | save then load returns to the same place |

## 5. Human quick pass (10 min)

1. Start a new game, let the intro run, skip it.
2. Fly to Procyon, dock.
3. Talk to the commander: text readable over the scene, replies inside the panel.
4. Take the starbase menu: buttons fully drawn on the art.
5. **Outfit Starship**: add fuel, add a module, press Escape — the screen must
   return to the starbase without pausing or crashing. Repeat a few times.
6. Shipyard: buy a ship, back out.
7. Into space, open the SIS panel: Explorer ship is HD, no boxes behind text.
8. Save, load, quit.

## 6. Regression catalogue

Signatures to re-check whenever UI code moves. All of these were real bugs.

| Signature | Root cause (fixed) |
| --- | --- |
| solid black band behind every line of alien speech | p6014's subtitle cache stamped over the scene, colour key lost (commit 77ae352a2) |
| black boxes behind `FUEL`/`CREW`/values in the SIS | p6014 erase fills that assume a black panel; values now restore the panel art |
| `FUEL`/`CREW` a third of a panel too low | Explorer panel art is 190x548 with its layout in the top 411 rows; crop then scale to 252x548 |
| reply options run past the comm panel | MegaMod's glyphs are wider; `COMM_TEXT_INDENT` |
| starbase menu buttons overflow the art | buttons are art-baked; widened with `tools/compose-rects.swift` |
| Explorer drawn chunky in the SIS | panel art has a nearest-neighbour upscale baked in; composite p6014's smooth `ships/explorer` art |
| Escape from Outfit hangs then segfaults | see `/tmp/p6014-debug.log` backtrace; `SISRestorePanelRect` clip/stamp path is the prime suspect |

## 7. Failure triage

1. Reproduce with the drive harness, capture a screenshot **before** the failing
   action and after.
2. `/tmp/p6014-debug.log` — the campaign installs a crash handler that logs
   signal + backtrace there. Start from the topmost campaign frame.
3. `/tmp/p6014-engine.log` — resource/log warnings (missing frames, bad ids).
4. Compare against vanilla p6014 for behaviour questions; compare against the
   classic MegaMod build for engine/UI questions.
5. Fix, then re-run sections 1, 2 and the affected row(s) of sections 4-6.
