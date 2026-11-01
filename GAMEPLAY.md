# GAMEPLAY.md — driving the game with key injection

Lookup table for scripting a session with the harness in `TESTING.md` §3.
Authority is this tree. Project 6014 adds no mechanics: the campaign build only
swaps `src/uqm/campaign6014/*` for some base modules (see §0.4).

**Evidence status:** this file is a code read, not a run. Items whose behaviour
could not be confirmed from code (or where TESTING.md and the code disagree) are
listed in §9 rather than asserted here.

Line numbers drift; function names are the stable reference. "PC" below is the
default menu style (`optWhichMenu == OPT_PC`), "(3DO)" is the alternative.

---

## 0. Harness facts you need first

### 0.1 What a command does

| Command | Effect | Code |
| --- | --- | --- |
| `key X` | SDL keydown, 150 ms, keyup | `campaign6014/control.c:p6014_control_handle` |
| `down X` / `up X` | press and hold / release | same |
| `keycode <n>` | like `key`, decimal `SDL_Keycode` | same (`p6014_control_lookup` fallback) |
| `goto planet <n>` | set orbit around planet n (1-based) and enter the orbit screen | `ctl_goto_planet` |
| `goto star <x> <y>` | jump to universe coords; exact star coords enter the system | `ctl_jump_to` + `ctl_jump_tick` |
| `goto system <name>` | same, resolved from the star name / cluster name | `ctl_goto_system` (new, not yet in TESTING.md) |
| `encounters on\|off` | allow / suppress random hyperspace fleets and in-system NPC fleets (`off` = none) | `ctl_execute`/`check_hyperspace_encounter` |
| `state` | log activity, space, coords, system id, orbit, encounters, audio | `ctl_log_state` |
| `await <cond> [ms]`, `assert <cond>` | block / abort on a condition | `ctl_await`, `ctl_assert` |
| `shot <label>` | PNG to `$UQM_SCR_SHOT_DIR` | `TFB_ScreenShotLabeled` |
| `audio on\|off` | mute/unmute, sticky across loads | `ctl_audio_set` (new) |

Conditions: `ip`, `hyperspace`, `orbit`, `ready`, `encounter`, `no-encounter`,
`planet <n>`, `system <id>`, `star <x> <y>` (±60 units). Simple conditions accept
a `no-` prefix; parameterised ones do not (the dispatcher only recognises the
bare `planet`/`system`/`star` tokens when counting arguments) — use
`no-encounter`/`no-orbit`, not `no-planet`.
**`system` is `CurStarDescPtr->Index`, the p6014 star id
(`17` = Procyon / `CHMMR_DEFINED`), not the `star_array` position** — TESTING.md
§3 is stale on this point.

### 0.2 Key names the socket accepts

`Return|Enter`, `Escape|Esc`, `Space`, `Tab`, `Backspace`, `Delete`,
`Left|Right|Up|Down`, `Home`, `End`, `PageUp`, `PageDown`, `F1`…`F12`, any single
letter/digit/space, or a decimal keycode (`p6014_control_lookup`).

**Not available by name:** `RightControl`, `RightShift`, `Keypad-*`, `Pause`,
punctuation (`/`, `:`, `+`, `-`). Consequences:

* weapon = `key Return` (also bound to RControl, `uqm.key:1.weapon.1/2`);
* pause = `key F1` (also bound to Pause, `menu.key:pause.2`);
* lander takeoff = `key Escape` (the flight `KEY_ESCAPE`, not special);
* `KEY_SPECIAL` (RShift / Keypad-0) can only be injected with `keycode <n>`;
* star-map coordinate entry (`x:y`) and `search.1 = /` are unreachable; use
  `goto star` / `key F6`.

### 0.3 Default bindings (content, not source)

Bindings are content resources read by `src/libs/input/sdl/input.c:initKeyConfig`:
`~/projects/megamod-content-p6014/menu.key` and `packages/mm-0.8.5-content.uqm:uqm.key`
(per-run overrides in `~/.uqm-megamod-p6014/flight.cfg`).

| Engine action | Default | Harness |
| --- | --- | --- |
| menu select / cancel | Return, RControl / Space, RShift, Escape | `key Return` / `key Space`, `key Escape` |
| menu arrows, page, home/end | arrows, PgUp/PgDn, Home/End, keypad | `key Up`… |
| starmap zoom | PageUp / PageDown | `key PageUp` |
| starmap search | F6 (`search.2`), `/` | `key F6` |
| starmap toggle map | F7 | `key F7` |
| next match / fast cursor | Tab | `key Tab` |
| delete | Delete | `key Delete` |
| quicksave / quickload | F3 / F4 | `key F3`, `key F4` |
| pause | Pause, F1 | `key F1` |
| quit request | F10 | `key F10` |
| screenshot | F2 | use `shot` |
| flight up (= thrust) | Up | `down Up` |
| flight left/right (= turn) | Left / Right | `down Left`, `down Right` |
| flight weapon | RControl, **Return** | `key Return` |
| flight special | RShift, Keypad-0 | no name |
| flight escape | Escape | `key Escape` |

`KEY_THRUST` is joystick-only by default; keyboard thrust is `KEY_UP` in flight
(`ProcessShipControls`) and on the surface (`DoPlanetSide`).

### 0.4 Which source is actually linked

`build-p6014/build.ninja` links `campaign6014/{restart,hyper,comm,outfit,shipyard,sis,status,encount,gameev,galaxy,control}.c`
**instead of** the base versions. `planets/{planets,solarsys,scan,lander,pstarmap}.c`,
`menu.c`, `gameopt.c`, `starbase.c`, `starcon.c`, `supermelee/*` are the base
files (some carry `#ifdef P6014_CAMPAIGN` blocks).

Default menu style is PC: `src/uqm.c:353` (`whichMenu = OPT_PC`), overridable by
`config.textmenu` (`src/uqm.c:1017`).

---

## 1. Starmap

### 1.1 Opening it (state matters)

| From | Keys | Path | Precondition |
| --- | --- | --- | --- |
| hyperspace | `key Space` (or `key Return`) then `key Return` | `exp_hyper_postprocess` → `HyperspaceMenu` → `DoHyperspaceMenu` case `STARMAP` | flying; not in a menu |
| interplanetary flight | `key Escape` (or `key Space`) then `key Return` | `DoIpFlight` (`KEY_MENU_CANCEL`) → `SolarSysMenu` → `DoSolarSysMenu` case `STARMAP` | not in orbit |
| planet orbit | already open: `key Down` then `key Return` | `PlanetOrbitMenu` → `DoPlanetOrbit` case `STARMAP` | `pSolarSysState->InOrbit` |

`HyperspaceMenu`/`SolarSysMenu` open with **STARMAP** highlighted; Return opens
the map. In orbit the SIS menu starts on **SCAN**, one Down is STARMAP.

### 1.2 Map keys

| Action | Keys | Code |
| --- | --- | --- |
| move cursor | `key Left/Right/Up/Down` (or `down` to repeat) | `DoMoveCursor` |
| fast cursor | hold Tab + arrows: `down Tab`, arrows, `up Tab` | `DirKeysPress` + `KEY_MENU_NEXT` |
| zoom in/out (0–4) | `key PageUp` / `key PageDown` | `ZoomStarMap` |
| star search | `key F6`, type name, `key Tab` = next match, `key Return` = accept, `key Escape` = cancel | `DoStarSearch`, `OnStarNameFrame` |
| cycle maps | `key F7` | `DoMoveCursor` (`NORMAL→WAR_ERA→CONSTELLATION→HOMEWORLDS→RAINBOW→NORMAL`) |
| set/clear destination | `key Return` on the cursor point (toggles) | `DoMoveCursor`, `GLOBAL(autopilot) = cursorLoc` |
| close map | `key Space` | `DoMoveCursor` returns `FALSE` |

Search and F7 are refused in QuasiSpace (`ARILOU_SPACE_SIDE > 1`). Search
accepts `x:y` coordinates (`coords_only`) but the harness cannot type `:`.

### 1.3 What closing does

* **Hyperspace / interplanetary**: closing the map always returns to flight and
  closes the menu (`DoHyperspaceMenu` case `STARMAP` returns FALSE;
  `DoSolarSysMenu` falls through to `NAVIGATION`). Destination or not.
* **In orbit**: with a destination `DoPlanetOrbit` falls through to
  `NAVIGATION` and returns to flight; without one it redraws the orbital
  display and stays in the orbit menu.
* To close the flight menu **without** the map: select `NAVIGATE`
  (`key Down`×3 then Return from STARMAP on PC; ×5 on 3DO).
  There is no cancel/escape-exit from the flight menu (`DoHyperspaceMenu`,
  `DoSolarSysMenu`, `DoMenuChooser`).

Autopilot only engages after the ship is stopped (`AUTOPILOT_OK`,
`sis_ship.c:exp_hyper_preprocess`). Any turn/thrust press cancels autopilot and
clears the destination (`exp_hyper_preprocess`, `ProcessShipControls`).

### 1.4 Fuel

| Where | Cost | Code |
| --- | --- | --- |
| hyperspace travel | ≈1 `FuelOnBoard` unit per universe unit (100 units = one displayed tank) | `MoveSIS` → `DeltaSISGauges(0, -delta, 0)` |
| QuasiSpace / Orz space | free | `MoveSIS` guards |
| flying inside a solar system | free | no `FuelOnBoard` writes in `planets/*` |
| landing | `2 × surface gravity`, capped at 3.00 tanks, at dispatch | `getLandingFuelNeeded`, `DispatchLander` |
| starbase | refuel (buy/sell) | `outfit.c:ChangeFuelQuantity` |
| bubble warp | `FuelRequired()` (only if `optBubbleWarp`, default off) | `DoBubbleWarp` |

The map status line shows the estimate for the cursor: `FuelRequiredTo` =
straight-line distance + 5 units. At 0 fuel the hyperspace ship cannot
accelerate and landing normally fails the fuel check; `DrawNoReturnZone` draws
the point of no return. `optInfiniteFuel` is off by default (`uqm.c`).

### 1.5 Arrival at a star

Flying into a star (or autopilot whose destination is that star) hits
`hyper_collision` → `INTERPLANETARY_TRANSITION` (`InterplanetaryTransition`):
`START_INTERPLANETARY`, `ip_planet = 0`, `ShipFacing = 0`. `Starcon2Main` then
calls `ExploreSolarSys` → `InitSolarSys`, which puts the flagship at the bottom
centre of the outer-system view (`origin.y = SIS_SCREEN_HEIGHT-2`), clears
autopilot and sets the clock to `INTERPLANETARY_CLOCK_RATE` (30 s/game day).
Harness equivalent: `goto star` with exactly a star's coordinates
(`doInstantMove` → `FindStar(...,0,0)`).

---

## 2. In a solar system

### 2.1 Flying

| Action | Keys | Code |
| --- | --- | --- |
| turn | `down Left` / `down Right` (hold) | `ProcessShipControls` (`KEY_LEFT/RIGHT`) |
| thrust | `down Up`, then `up Up` | `ProcessShipControls` (`KEY_UP`; `KEY_THRUST` is joystick) |
| reverse/brake | none — no reverse key in IP; turn around and thrust | `ProcessShipControls` |
| zoom to inner system | fly into a planet in the outer view | `CheckShipLocation` → `enterInnerSystem` |
| zoom out / leave system | fly off the screen edge | `CheckShipLocation` (`END_INTERPLANETARY` at max zoom) |

Inertial flight: thrust adds velocity (`flagship_inertial_thrust`); there is no
brake. Tuning constants live in `sis.h` (`IP_SHIP_THRUST_INCREMENT 8`,
`IP_SHIP_TURN_WAIT 17`, `IP_SHIP_TURN_DECREMENT 2`). IP physics runs at 30 fps
(`IP_FRAME_RATE`), game clock 30 s/day; hyperspace clock is 5 s/day; battle
frames at 24 fps (`BATTLE_FRAME_RATE`). Any turn/thrust press clears autopilot.

### 2.2 Entering orbit (the actual rule)

Orbit is **pixel collision**, not a distance threshold: in the *inner-system*
view the ship stamp is intersected with the planet/moon collision frame
(`CheckShipLocation` → `CheckIntersect` → `DrawablesIntersect`); on a hit,
`enterOrbital` zeroes velocity, sets `pOrbitalDesc` + `InOrbit`, and the next
`DoIpFlight` calls `EnterPlanetOrbit`. In the *outer* view the same collision
(only when not on autopilot) zooms into the inner system (`enterInnerSystem`).
`WaitIntersect` prevents re-triggering while you are still overlapping.

Harness shortcut: `goto planet <n>` sets the same state directly
(`ctl_goto_planet`: `ZeroVelocityComponents`, `pOrbitalDesc = &PlanetDesc[n-1]`,
`InOrbit = TRUE`). It is ignored if not `IN_INTERPLANETARY`, if already in orbit,
or if n is out of range. Moons cannot be targeted (it indexes `PlanetDesc`).

### 2.3 Orbit menu

Opened automatically by `EnterPlanetOrbit` → `PlanetOrbitMenu`; starts on
**SCAN** (`DoPlanetOrbit`). There is no separate "open menu" key.

PC list (default, 5 entries):

| # | Item | Return does |
| --- | --- | --- |
| 0 | SCAN | `ScanSystem` (planet report + landing submenu) |
| 1 | STARMAP | star map (see §1) |
| 2 | MANIFEST | replaces the list with `cargo, devices, roster, exit menu` |
| 3 | GAME | `GameOptions` (save/load/quit/settings) |
| 4 | NAVIGATE | leave orbit, back to flight |

3DO list (7 entries): `scan, starmap, devices, cargo, roster, game, navigate`.
The PC manifest submenu's `exit menu` returns to the 5-entry list.

Navigate with Up/Down or Left/Right; Return selects. **Escape/Space does
nothing in this menu** — `DoPlanetOrbit` has no cancel branch; use NAVIGATE.
PC: NAVIGATE is 4 Downs from SCAN; 3DO: 6.

Some worlds do not reach the menu: `EnterPlanetOrbit` only calls
`PlanetOrbitMenu` when the world has a `TopoFrame`; a homeworld/special
`generateOrbital` may instead start a conversation (`EnterPlanetOrbit` comment).

### 2.4 Landing

| Step | Keys | Code |
| --- | --- | --- |
| 1. open scan screen | `key Return` on SCAN | `DoPlanetOrbit` case `SCAN` → `ScanSystem` |
| 2. select dispatch | `key Down` (starts on AUTO SCAN, dispatch is next) | `DoScan`, `PM_MIN_SCAN` list |
| 3. site picker | `key Return` | `DoScan` `DISPATCH_SHUTTLE` → `PickPlanetSide` |
| 4. land | `key Return` at the site | `DoPickPlanetSide` → `DispatchLander` |
| cancel the landing | `key Escape` at the site picker | back to the scan screen (`PickPlanetSide` returns TRUE) |
| leave the scan screen | `key Escape` / `key Space` on the scan menu | `DoScan` `KEY_MENU_CANCEL` → back to orbit |

Note the scan-menu orders differ (PC: mineral, energy, biological, autoscan,
dispatch, exit menu; 3DO: mineral, energy, biological, exit menu, autoscan,
dispatch); in both, the initial highlight is AUTO SCAN and one Down is DISPATCH.

Preconditions checked before the site picker (`DoScan`):

* not `PLANET_SHIELDED`, not `PLANET_RESTRICTED`, not a gas giant;
* `FuelOnBoard >= getLandingFuelNeeded()` (2 × gravity, max 3.00 tanks);
* `NumLanders > 0`;
* `CrewEnlisted > 0`.

Failure is a buzzer and nothing happens. `DispatchLander` charges the fuel
(unless `optInfiniteFuel`), then `PlanetSide` runs the descent. Fuel is charged
at dispatch, not at takeoff.

---

## 3. Planet surface

| Action | Keys | Code |
| --- | --- | --- |
| turn | `down Left` / `down Right` | `DoPlanetSide` (`KEY_LEFT/RIGHT`) |
| move | hold `down Up` (moves only while held) | `DoPlanetSide` (`KEY_THRUST` or `KEY_UP`) |
| fire stun bolt | `key Return` (weapon) | `DoPlanetSide` → `LanderFire` |
| collect mineral / bio | drive over it (collision) | `CheckObjectCollision` → `pickupNode` / generator pickup |
| special (energy/ruins) nodes | drive over it; they run the generator's pickup report | `callPickupForScanType` |
| return to orbit | `key Escape` (or `KEY_SPECIAL`) | `DoPlanetSide` → `FALSE` → takeoff |
| abort to orbit while dead | automatic | `PlanetSide` (`crew_left == 0`) |

Rules:

* Bio creatures should be stunned first: touching an unstunned creature can cost
  a crew point (danger roll, `CheckObjectCollision`); minerals are safe.
* The lander carries up to 12 (PC) / 6 (3DO) crew taken from `CrewEnlisted` at
  landing (`AnimateLanderWarmup`); survivors and cargo are added back on takeoff
  (`PlanetSide`).
* All lander crew dead → explosion, `NumLanders--`, cargo in the lander is lost,
  back to orbit (`PlanetSide`). The ship's crew was already deducted.
* Hazards are planet-generated (earthquake, lightning, lava, creatures) and can
  be reduced by `LANDER_SHIELDS`; takeoff/landing animations ignore input while
  `InTransit`.
* After the surface you return to the **scan screen**, not directly to orbit:
  `key Escape` from the scan menu returns to the orbit menu.

---

## 4. Starbase

### 4.1 Docking

Physically: the starbase is a moon (`HIERARCHY_STARBASE`) of a planet. Fly into
that moon in the planet's inner-system view; `EnterPlanetOrbit` →
`generateOrbital` (p6014: `campaign6014/generate/genchmmr.c:GenerateChmmr_generateOrbital`)
sets `START_ENCOUNTER` and `GLOBAL_FLAGS_AND_DATA = ~0`; `Starcon2Main` then
calls `VisitStarBase`. Procyon is `CHMMR_DEFINED = 17`, at `(5742, 8268)`, and
its starbase is the moon of planet 2 (`GenerateChmmr_generateMoons`).

Scripted route: `goto planet 2` puts you in the **planet's** orbit, not the
moon's, and there is no `goto moon`. Use the dev trigger:

```sh
P6014_VISIT_STARBASE=1 …            # env at launch
touch /tmp/p6014-starbase           # consumed by DoIpFlight / DoSolarSysMenu
```

That path is shared (`/tmp/p6014-starbase`, fixed name) — do not use it while the
user is playing (TESTING.md §3). From plain flight `DoIpFlight` consumes it
immediately; if a menu owns the frame, select NAVIGATE first so `DoIpFlight` runs
again.

### 4.2 The starbase menu

`DoStarBase`; no separate open key — `VisitStarBase` shows it.

| # | Item | Keys |
| --- | --- | --- |
| 0 | TALK COMMANDER | Return → `InitCommunication` (p6014: Chmmr at Procyon, Syreenbase, else commander) |
| 1 | OUTFIT STARSHIP | Return → `DoOutfit` |
| 2 | SHIPYARD | Return → `DoShipyard` |
| 3 | DEPART BASE | Return → undock, back to IP |

Up/Left = previous, Down/Right = next, both wrap; Return selects. **Escape does
nothing on this screen** (no `KEY_MENU_CANCEL` in `DoStarBase`); choose DEPART
BASE. First-visit/bomb install can skip the menu and go straight into a
conversation (`VisitStarBase` `MOONBASE_ON_SHIP`/`CHMMR_BOMB_STATE`).

### 4.3 Outfit

Items (PC and 3DO both use this list): `fuel, module, game, exit menu`
(`PM_FUEL`; `campaign6014/outfit.c:DoOutfit`).

| Action | Keys | Note |
| --- | --- | --- |
| enter | starbase Down×1, Return | |
| buy fuel | Return on FUEL, then `key Up` per tank | costs `FuelCost` RU, up to capacity (`ChangeFuelQuantity`) |
| sell fuel | `key Down` per tank in the fuel screen | refunds RU |
| leave fuel screen | `key Return` or `key Escape` | returns to FUEL item, not the starbase |
| install module | Return on MODULE, arrows to choose, Return to install, Escape to back out | `DoInstallModule` |
| save/load | Return on GAME | `GameOptions` |
| leave outfit | Return on EXIT MENU or `key Escape` (outside the two sub-screens) | back to starbase |

### 4.4 Shipyard

Items: `crew, game, exit menu` (`PM_CREW`; `campaign6014/shipyard.c:DoShipyard`).

| Action | Keys | Note |
| --- | --- | --- |
| enter | starbase Down×2, Return | |
| hangar / buy crew | Return on CREW | `DoModifyShips` |
| pick a hull | arrows in the hangar, Return | buys/repairs; insufficient RU = buzzer |
| buy/dismiss crew | Return on a slot, then Up/Down, Return/Escape | `MODIFY_CREW_FLAG` mode |
| leave hangar | `key Escape` | back to the shipyard menu (twice if crew-buy mode is active) |
| save/load | Return on GAME | `GameOptions` |
| leave shipyard | `key Escape` or Return on EXIT | back to the starbase |

---

## 5. Comm / conversations

Entered by the encounter path (`RaceCommunication` → `InitCommunication`), not by
a key.

### 5.1 Speech and replies

| Action | Keys | Code |
| --- | --- | --- |
| advance / cut the current phrase | `key Space` (also Escape) | `DoTalkSegue` (`KEY_MENU_CANCEL` → `JumpTrack`) |
| replay / seek back | `key Left` | `DoTalkSegue` (seek) / `SelectReplay` (reply screen) |
| fast-forward | `key Right` | `DoTalkSegue` (`FastForward_*`) |
| move reply highlight | `key Up` / `key Down` | `PlayerResponseInput` |
| choose reply | `key Return` | `PlayerResponseInput` → `SelectResponse` |
| conversation history | `key Space` while replies are shown | `SelectConversationSummary` → `DoConvSummary` |
| page history | `key Return` / `key Space` / `key Right` | `DoConvSummary` |
| close history | same key when no more pages | `DoConvSummary` |

MegaMod ships no voiced clips; `TalkSegue` returns immediately when no track is
queued (comment in `campaign6014/comm.c:TalkSegue`), so phrases are advanced
manually with Space.

### 5.2 How a conversation/encounter ends

There is **no exit key** (other than picking a reply the script provides as an
exit). When the script stops adding responses
(`DoResponsePhrase` not called again), `DoCommunication` falls into
`DoLastReplay`: Space opens history, Left replays; after a ~3 s fade timeout it
returns, `HailAlien` runs `post_encounter_func`/`uninit_encounter_func`, and
`InitCommunication` returns status 0.

If the script set `BATTLE_SEGUE` and NPC ships remain in `npc_built_ship_q`,
`InitCommunication` returns 1 → `EncounterBattle` instead; after the battle the
encounter is cleared (`Starcon2Main` clears `START_ENCOUNTER`). Choosing an
"attack" reply is what sets that path.

---

## 6. Super Melee

### 6.1 Starting standalone

| Route | Keys | Code |
| --- | --- | --- |
| main menu | `key Down`×2, `key Return` | `DoRestart` (`START_NEW_GAME → LOAD → PLAY_SUPER_MELEE`) |
| command line | `--melee` (sets `optSuperMelee`) | `uqm.c` (`MELEE_OPT`), `DoRestart` auto-selects |

Main-menu order: `START NEW GAME, LOAD SAVED GAME, SUPER MELEE, SETUP, QUIT` —
Up/Down wrap, Return selects (`campaign6014/restart.c:DoRestart`).

### 6.2 Ships

| Screen | Action | Keys |
| --- | --- | --- |
| melee menu (starts on BATTLE!) | start the battle | `key Return` (both fleets must be non-empty; `StartMeleeButtonPressed`) |
| melee menu | edit teams | `key Space` or `key Left` (`DoMelee`) |
| melee menu | cycle control/save/load/quit | `key Up` / `key Down`, Return |
| team editor | move between slots / sides | arrows (`DoEdit`) |
| team editor | add ship | `key Return` on a slot → picker popup |
| picker popup | choose ship | arrows, `key Return`; `key Escape` cancels (`DoPickShip`) |
| team editor | delete ship | `key Delete` |
| team editor | finish | `key Escape` (or Right on the last slot) → BATTLE! |
| melee menu | quit | select QUIT → back to the main menu (`RestartMenu` clears `CHECK_ABORT`) |

Default fleets are loaded from `melee.cfg`; if that is valid you can just press
Return on BATTLE! without touching the editor.

### 6.3 Battle

Controls are the flight bindings: Left/Right turn, Up thrust, `key Return` fire,
RShift special (no name), Escape = run away **only in campaign encounters**
(`RunAwayAllowed`, not in Super Melee).

How it ends: when a side has no active ships, `IN_BATTLE` is cleared and
`DoBattle` returns; `Battle` then shows `MeleeGameOver` (result screen) for
Super Melee. Dismiss it with a fresh `key Return` or `key Space` (it ignores a
key already held); cyborg-vs-cyborg auto-continues after 4 s. Back on the melee
screen, START_MELEE is selected again (`StartMelee`).

Between ships, each side picks its next hull with the **flight** keys
(arrows) and `key Return` (`SelectShip_processInput`); in the extra column,
row 0 is "random ship" and row 1 is "exit".

---

## 7. Menus, save/load, quit

### 7.1 Main menu / new game

| Action | Keys | Code |
| --- | --- | --- |
| new game | `key Return` on START NEW GAME | `DoRestart` → `START_NEW_GAME` |
| difficulty chooser | arrows, Return / Escape | `DoDiffChooser` |
| captain/ship naming | text entry; `P6014_AUTONAME=1` skips | `NameCaptainOrShip` |
| load | Down×1, Return | `PickGame` |
| quit | Down×4, Return | sets `CHECK_ABORT` |

New game plays `Introduction()` unless `optSkipIntro` / `P6014_SKIP_INTRO=1`.
In the intro, `key Return`/`key Right` skips a timed slide, `key Space`/`key
Escape` aborts a presentation/video (`campaign6014/intro.c:DoPresentation`,
`DoVideoInput`). Do not mash keys during a real intro run (TESTING §3).

### 7.2 In-game GAME menu

| Action | Keys | Code |
| --- | --- | --- |
| open from flight | from STARMAP: `key Down`×2 (PC; ×4 on 3DO), `key Return` | `DoHyperspaceMenu`/`DoSolarSysMenu` case `GAME_MENU` → `GameOptions` |
| open from orbit | from SCAN: Down×3 (PC; ×5 on 3DO), Return | `DoPlanetOrbit` |
| items | SAVE GAME, LOAD GAME, QUIT GAME, SETTINGS, EXIT MENU | `DoGameOptions` |
| close | `key Escape`, or Return on EXIT MENU | `DoGameOptions` |

### 7.3 Save / load

| Action | Keys | Code |
| --- | --- | --- |
| save/load slot picker | Return on SAVE/LOAD GAME | `PickGame` → `DoPickGame` |
| move one slot | `key Up` / `key Down` (wraps) | |
| page | `key Left` / `key Right` (2 or 5 slots) | `SAVES_PER_PAGE` |
| confirm | `key Return` | invalid/empty slot = buzzer |
| cancel | `key Escape` | |

Quick save/load: `key F3` / `key F4` (`gameinp.c:UpdateInputState` →
`QuickSave`/`RequestQuickLoad`); quick load takes effect on the next frame via
`QuickLoadDeferred`. Slots are `MAX_SAVED_GAMES` (50) plus the quick slot.

### 7.4 Quit / pause / misc

| Action | Keys | Code |
| --- | --- | --- |
| quit request (anywhere) | `key F10` | `KEY_EXIT` → `ExitRequested` |
| confirm quit | `key Right` (No → Yes), `key Return` | `DoConfirmExit`; default highlight is **No**, Left/Right toggles |
| pause / unpause | `key F1` twice (Pause key is not nameable) | `gameinp.c`/`util.c:PauseGame` |
| fullscreen | `key F11` | `menu.key:fullscreen.1` |
| screenshot | `shot <label>` | harness |

Quitting from the GAME menu (`QUIT GAME`) also goes through `ConfirmExit`.
Program exit is `CHECK_ABORT` handled by `Starcon2Main` (`starcon.c`), which is
also what the main-menu QUIT does.

---

## 8. Recipes (socket lines)

Procyon is `(5742, 8268)`, `CHMMR_DEFINED = 17` (`campaign6014/plandata.c:457`,
`campaign6014/gendef.h`). Its planet 2 is `PLANET_RESTRICTED`
(`GenerateChmmr_generatePlanets`), so it is good for an orbit screenshot but
**cannot** be landed on — use a normal world for the lander recipe.

```sh
# arrive at Procyon and orbit planet 2
printf 'goto star 5742 8268\nawait system 17 20000\nstate\n' | nc -U "$SOCK"
printf 'goto planet 2\nawait planet 2 15000\nshot procyon-orbit\n' | nc -U "$SOCK"

# leave orbit for flight (PC: NAVIGATE is 4 downs from SCAN); wait for the
# system reload before asking for another planet
printf 'key Down\nkey Down\nkey Down\nkey Down\nkey Return\nsleep 1500\nstate\n' | nc -U "$SOCK"

# land on a landable planet: SCAN -> scan screen -> dispatch -> site -> land
# (the scan screen starts on AUTO SCAN; one Down is DISPATCH)
PLANET=4                       # any non-restricted, non-gas-giant planet
printf "goto planet $PLANET\nawait planet $PLANET 15000\nkey Return\nsleep 500\nkey Down\nkey Return\nsleep 600\nkey Return\nsleep 2500\nshot surface\n" | nc -U "$SOCK"

# take off, then close the scan screen back to the orbit menu
printf 'key Escape\nsleep 2500\nkey Escape\nsleep 500\n' | nc -U "$SOCK"
```

A `key` is only a 150 ms hold; add `sleep` whenever a screen transition happens
between two keys. `state` prints `system=<id> name="…" orbit=<n>` for
`await`/`assert`.

---

## 9. Not confirmed / do not trust

* **Escape in orbit and starbase menus.** `DoPlanetOrbit` and `DoStarBase` have
  no `KEY_MENU_CANCEL` branch; code says it does nothing. Verify with a `shot`
  before relying on it. (Outfit, Shipyard, the GAME menu and the save/load and
  ship pickers *do* honour Escape.)
* **TESTING.md §3 is stale** on `await system`: the code now compares
  `CurStarDescPtr->Index` (p6014 star id), and on `goto star` as a two-phase
  jump (`ctl_jump_to`/`ctl_jump_tick`) that leaves a system first and can even
  send Escape nudges if a menu owns the frame.
* **`goto system` / `audio`** are wired in the current `control.c` but are not
  documented in TESTING.md; treat them as new.
* **`goto planet` cannot target a moon.** It indexes `PlanetDesc`, so the
  Procyon starbase (moon of planet 2) is not reachable this way; use
  `P6014_VISIT_STARBASE` + the trigger file.
* **Star search by name** is `strcmp`-based (`utf8StringCompare` falls back to
  `strcmp`, `unicode.c`); case handling was not exercised. `x:y` entry is
  unusable because `:` cannot be sent.
* **Campaign battle end vs. Super Melee end** differ: `MeleeGameOver` runs only
  when `LOBYTE(CurrentActivity) == SUPER_MELEE` (`battle.c:Battle`); in the
  campaign the result screen is the normal post-battle flow.
* **First-visit starbase** can skip the menu into a conversation
  (`VisitStarBase`); p6014 sets `STARBASE_AVAILABLE` at init
  (`campaign6014/globdata.c:InitGameStructures`), so this should not happen in
  the campaign, but it is state-dependent.
