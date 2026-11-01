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
* The in-system flagship stamp (`graphics.flagship` →
  `addons/p6014-hd/nav/explorer_ip-mmod.ani`) must be **16 frames of 52x52**
  built by rotating p6014's HD Explorer sprite
  (`hires4x/ships/explorer/explorer-big-000.png`), not by enlarging p6014's
  1x nav frames. Frame 0 points up, frame *k* is 22.5*k degrees further
  clockwise, and every ANI line ends `-2 -1 26 26` (MegaMod's hotspot: the
  stamp also drives IP collision, so the frame size and hotspot must not
  move). Check it with a filmstrip of the 16 frames: crisp ship headings with
  real detail = good; one blurred blob = the assembler took the 1x
  `explorer_ip.ani` fallback (the HD sprite went missing).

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
* Every run gets its own run id and its own socket, screenshot and log paths,
  under `~/.tmp/p6014-run-<id>/` (survives a reboot; `/tmp` is the user's own).
* If a run wedges (no `state` reply after an action) or crashes, kill that
  run's exact PID - a hung game keeps the window and spins. Log the PID and
  keep the artifacts.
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
| `P6014_NO_AUDIO=1` | no music/effects/speech for this run (see below) |
| `P6014_VISIT_STARBASE=1` | enable the `touch /tmp/p6014-starbase` docking trigger (note: that trigger path is shared — do not use it while the user is playing) |

Socket protocol (one command per line):

```
key <name>      press+release       down <name> / up <name>
keycode <n>     by SDLK value       sleep <ms>
shot [label]    save a PNG to $UQM_SCR_SHOT_DIR
quit            post SDL_QUIT
goto star <x> <y> / goto system <name> / goto planet <n>
encounters on|off / audio on|off / state
save <slot> / load <slot> / saves
until <key> <cond> ... / menu <entry> / select
await <cond> / assert <cond>
```

`shot` saves the **software canvas** converted to RGB24 — the only capture that
works while the display is locked (the renderer back buffer is blank then).
The optional label is appended to the filename.

Rules for driving:

* With `P6014_SKIP_INTRO=1` there is no intro to sit through; without it, do not
  press keys during the intro (~200 s), it corrupts the flow.
* Screenshot at every state change; navigate by looking, not by assuming.
* Vanilla p6014 is driveable too (`~/projects/project6014`, `devcontrol.c`) and
  is the behaviour reference.

### Automation commands (campaign build only)

These skip the flying, so a test can reach a screen in seconds instead of
minutes. Same socket, one per line. State-changing commands are queued by the
socket thread and **applied on the game thread at the start of the next frame**,
so follow them with `await`/`sleep` before `shot`/`state`. They do nothing (and
log why) on the wrong screen, so check the run's debug log
(`control: ... ignored`) if a script seems stuck. `until`, `menu`, `select` and
`await` block the socket thread instead (the next line is not read until they
finish), which keeps the ordering. Only `P6014_CAMPAIGN` builds have them;
`build-mm` ignores them.

```
goto star <x> <y>  send the flagship to universe (starmap) coords x y. x/y are
                   the numbers the SIS readout shows times ten ("574.2 : 826.8"
                   -> 5742 8268) — the same values the starmap cursor uses.
                   Exact star coords enter that system, exactly like flying into
                   the star. From a solar system the jump uses the engine's own
                   bubble-warp route (autopilot + END_INTERPLANETARY + debugHook
                   = doInstantMove), so system teardown cannot undo it.
                   Ignored in orbit and on the starbase/outfit/shipyard/comm/
                   planet/orbit screens — leave those first (the log says so)
goto system <name> same jump, star picked by name (case-insensitive exact,
                   cluster-name or prefix; spaces fine: "delta gorno",
                   "procyon"). Unknown/ambiguous names are logged and ignored
                   (ambiguity lists candidates)
goto planet <n>    orbit planet n (1-based, the numbering in the SIS title)
                   and start the orbit/planet encounter, as if you flew there
encounters on|off  default on; off = no random hyperspace encounters and no
                   in-system NPC fleets. Explicit triggers (goto planet,
                   starbase) still work
audio on|off       mute/unmute music, effects and speech for this run;
                   P6014_NO_AUDIO=1 in the environment is the startup version
                   (see below)
save <slot>        write a test save to engine slot 80+slot (0-9), no naming
                   dialog: $UQM_CONFIG_DIR/save/uqmsave.8N. The exact path is
                   logged. The slots the save menu lists (0-49, quicksave 50)
                   are never touched. P6014_TEST_SLOT_BASE moves the base when
                   two runs share a config dir
load <slot>        load that save through the engine's LoadGame() and raise
                   CHECK_LOAD, exactly like the load menu: the current screen
                   unwinds and Starcon re-enters at NextActivity. Logs the path
saves              list slots 0-9 that exist: name, year, activity, star
state              log (to the run's debug log) activity + flags, space
                   (hyperspace/quasispace/ip), screen + its menu entry, ship /
                   ip / log coords, star=(x,y) + name="...", engine=<id>,
                   planets, orbit (0 = not in orbit), in_system, battle, comm,
                   encounters, audio, slot
until <key> <cond> [args] [max] [interval] [warn]
                   press <key> until <cond> holds; stops as soon as it matches.
                   Defaults: 10 presses, 300 ms apart. Exhausting them logs and
                   aborts like assert unless the last word is "warn". Text
                   conditions (named/menu) take the rest of the line, so they
                   cannot take max/interval:
                     until Return starbase 40 400
                     until Down outfit 10 300
                     until Return named delta gorno
menu <entry>       press Up/Down (shortest way) until the starbase entry is
                   selected; does not confirm. Entries: talk, outfit, shipyard,
                   depart (aliases commander, base; or 0-3)
select             press Return once (confirm the selected entry)
await <cond> [ms]  block the socket (so the next line is not read) until the
                   condition holds, default timeout 20 s. Logs the match time
                   or a TIMEOUT with the state it saw
assert <cond>      fail fast: logs ASSERT FAILED and aborts the process
                   (SIGABRT -> crash handler backtrace) instead of hanging
```

**Coordinates** are universe units, one decimal place in the SIS: `5742 8268`
is displayed as `574.2 : 826.8`. The `state` line's `star=(x,y)` is the same
space and is what `goto`/`await at` take. Never use `log=` for either: the
engine stores `log_x = universe_x * 64` (HD: `RES_SCALE(16)` times
`UNIVERSE_UNITS`) and `log_y = (9999 - universe_y) * 64`, i.e. Y is inverted.
So Procyon at universe `(5742,8268)` has `log=(367488,110784)`, and `7908 6269`
is Delta Gorno. Anything that treats `log` as universe units is wrong by 64x.

**System identity.** Use `star=<x> <y>` plus `name="..."`. `engine=<n>` is
`CurStarDescPtr->Index` (17 = Procyon, 1 = Sol) and is diagnostic only: most
random stars share `engine=0`, and it is not the index into `star_array`
(that array is sorted by Y, its positions mean nothing to a test). Outside a
system (hyperspace, encounters) these are `-1` / `""`, because
`CurStarDescPtr` then still points at the last system; `in_system` is 1 in a
solar system *and* in the starbase of one. The old
`system <n>` condition is gone — `system <x> <y>` (alias `at <x> <y>`) now
means "in a solar system whose star is at those coords".

Conditions (all also accept a `no-` prefix, e.g. `no-encounter`, `no-starbase`):

```
ip | hyperspace | quasispace | orbit | ready | encounter | battle | comm
planet <n>     planet number in orbit (1-based)
planet         (no argument) on the planet surface / lander screen
star <x> <y>   ship position, universe coords, within 60
at <x> <y>     in a system whose star is at x y, within 60 (alias: system)
named <name>   current star's display name, case-insensitive prefix; "gorno"
               also matches "Delta Gorno"
menu <entry>   starbase menu entry (talk/outfit/shipyard/depart or 0-3)
engine <n>     CurStarDescPtr->Index, diagnostic only (17 = Procyon)
```

Screen conditions (and the code that sets them, once per frame for the whole
lifetime of the screen):

| condition | set in |
| --- | --- |
| `mainmenu` | `campaign6014/restart.c:DoRestart` |
| `solarsys` | `planets/solarsys.c:DoIpFlight` |
| `hyperspace` | `battle.c:DoBattle` (activity `IN_HYPERSPACE`) |
| `starmap` | `planets/pstarmap.c:DoMoveCursor` |
| `starbase` | `starbase.c:DoStarBase` (+ `menu` = `pMS->CurState`) |
| `outfit` | `campaign6014/outfit.c:DoOutfit` (also starbase entry `outfit`) |
| `shipyard` | `campaign6014/shipyard.c:DoShipyard` (also starbase entry) |
| `comm` | `campaign6014/comm.c:InitCommunication`/`DoCommunication` |
| `orbitmenu` | `planets/planets.c:DoPlanetOrbit` |
| `planet` (`surface` also works) | `planets/lander.c:DoPlanetSide` |
| `melee` | `battle.c:DoBattle` (`SUPER_MELEE`) and `supermelee/melee.c:DoMelee`; the condition also matches `battle`, since melee combat is a battle |
| `battle` | `battle.c:DoBattle` (activity `IN_ENCOUNTER`/`IN_LAST_BATTLE`) |
| `save` / `load` | `gameopt.c:DoPickGame` (`pickState->saving`) |
| `setup` | `setupmenu.c:DoSetupMenu` (new-game setup and in-game settings) |

The indicator is the campaign-side `p6014_control_screen()` (`screen.h`), set by
each screen's input function; the innermost blocking `DoInput()` wins. It is a
no-op unless `P6014_CONTROL=1`, so normal runs are unaffected.

Prefer `await`/`assert`/`until` over `sleep`: a sleep either wastes time or
races. Typical steps (Delta Gorno is at 7908 6269, Procyon at 5742 8268):

```sh
printf 'goto system delta gorno\nawait named delta gorno 20000\nstate\n' | nc -U "$SOCK"
printf 'goto planet 1\nawait planet 1 10000\nshot gorno-planet1\n' | nc -U "$SOCK"
```

Reaching a planet by coordinates instead: `goto star 5742 8268` (Procyon) then
`goto planet 2`. Checking the jump landed: `state` must show `space=ip`,
`star=(7908,6269)`, `name="Delta Gorno"` and `screen=solarsys`; a screenshot
shows the new system's name in the SIS title.

A starbase visit without guessing at menus or counting Downs:

```sh
printf 'until Return starbase 40 400\n' | nc -U "$SOCK"   # end the conversation
printf 'menu outfit\nselect\nawait outfit 5000\nstate\n' | nc -U "$SOCK"
printf 'until Return starbase 20 400\nmenu depart\nselect\n' | nc -U "$SOCK"
```

If a `goto star`/`goto system` is issued while a solarsys menu owns the screen
(new-game setup, SIS/starmap menu), the harness presses Escape for you (logged
as `control: jump waiting: ... sent Escape`) so the system can be left; a run
that is stuck in a dialogue still waits and eventually logs
`control: jump abandoned`. Issuing a jump from the starbase/outfit/shipyard/
comm/planet/orbit screens is refused with `control: ... ignored: screen=...`.

#### Test savegames (`save`/`load`/`saves`)

Slots 0-9 map to engine save files `uqmsave.80` .. `uqmsave.89` in
`$UQM_CONFIG_DIR/save/` (deterministic, and outside the range the save/load
menu scans, so a test can never overwrite the player's game). `save` reuses the
existing summary if the slot is already filled, then calls the engine's
`SaveGame()`; `load` calls `LoadGame()` and raises `CHECK_LOAD` like the menu
does. Both require a loaded solar system or hyperspace, and refuse while a
conversation, battle or the lander owns the screen. `P6014_TEST_SLOT_BASE`
(default 80, max 89) moves the range; two runs sharing `UQM_CONFIG_DIR` must use
different bases.

#### Silence (`P6014_NO_AUDIO=1`)

`tools/test-run.sh` runs with the sound off, so a test run never plays music,
effects or speech while the user is watching something else. It is honoured
three times: `p6014_control_init()` sets the in-game `MUSIC_DISABLED`/
`SOUND_DISABLED` flags at startup, `settings.c` refuses to start music, effects
or speech (`PlayMusic`, `PlayMusicResume`, `PlaySoundEffect`,
`PlaySpeechEffect`) while the harness is muted, and a per-frame tick re-applies
the flags after a new game or a loaded save resets them. `audio on` in the
socket overrides it for the rest of the run; `audio off` restores it.
`P6014_NO_AUDIO=0` is treated as unset; the variable does nothing in a normal
(non-campaign) build.

## 4. Screen matrix (agent)

Run the rows that your change touches in **every mode the build supports**:
SD (`resolutionfactor = 0`), 2x (`1`), 4x (`2`) - the campaign config lives in
`~/.uqm-megamod-p6014/uqm.cfg`. A change that only looks right at 4x is not
done. Cheap way to cover modes: run the same scripted scenario with
`P6014_CONFIG_DIR` pointed at a config directory per mode (copy the config and
change `resolutionfactor`), and keep the screenshots for comparison.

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
| in-system Explorer stamp looks soft/SD (a blurred blob) | `graphics.flagship` was p6014's 1x nav art (33x36) enlarged to 52x52; the 16 headings are now rotated out of the HD `explorer-big-000.png` at 4x supersample + Lanczos |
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
