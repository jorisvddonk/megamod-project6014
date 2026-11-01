# Project 6014 campaign — implemented story, walkthrough, and bug hunt

Scope: **what the campaign build in this repo actually ships** (`-DP6014_CAMPAIGN=ON`,
`build-p6014/Project6014Debug`), not what Project 6014 designed. Written from source +
content reading only — nothing here was produced by playing the game, so anything
marked **expect** is a prediction to confirm against a screenshot/log.

How to read the citations: paths are repo-relative unless they start with `p6014:`,
which means `~/projects/project6014/sc2`. `comm/starbas/starbas.c` means
`src/uqm/campaign6014/comm/starbas/starbas.c`; shared engine files are `src/uqm/...`.

Two facts colour everything below:

* The campaign is a **hybrid**: campaign layer (map, story, comms, encounters,
  hyper, planets) is p6014's C; the UI/engine is MegaMod's. Where p6014 changed a
  file that was *not* swapped, the MegaMod behaviour silently wins. `tools/audit-campaign-gaps.py`
  lists those files; `planets/surface.c` (0.23 similarity), `planets/lander.c`
  (0.59), `planets/scan.c` (0.60), `planets/solSys.c` (0.59) are the dangerous ones
  and they are exactly the files that own planet-surface story events.
* p6014's own demo map only contains the systems the demo needs (see §1.2). Many
  ported conversations therefore have no star to be reached from — **in p6014
  too**, not only here.

---

## 0. TL;DR for the tester

| Verdict | Thing |
| --- | --- |
| Works | Intro, Procyon system + starbase, p6014 starbase dialogues (Chmmr at Procyon, human at Sol, Syreen base), outfit/shipyard, starmap, all planet orbits, generator-triggered alien comms, Super Melee with p6014 ships |
| Works up to a wall | The Shofixti crash-site quest: the Lurg fight, the landing, the "wreckage" energy reading |
| **Blocked** | Collecting any surface node on a p6014-generated system calls a **NULL pickup callback** (`planets/scan.c:1156`) — all 33 generators in `campaign6014/generate/` leave the `pickup*` fields unset. Expected result: crash / crash-handler backtrace in `/tmp/p6014-debug.log`. This includes the black orb that ends the demo. |
| **Missing** | The end-of-demo cutscene (`LurgCutScene`, p6014 `fmv.c`, content `slides.lurgcutscene`). Not ported at all. |
| **Missing** | Every `PlanetInfo.DiscoveryString` report ("REPORT FROM SURFACE …"). Nothing in the campaign build reads that field outside generator `pickup*` callbacks. |
| **Broken quest link** | Chmmr/Human/Shofixti *ship* encounters never spawn (race tables are MegaMod's: 0% chance, `races.h:630`), so the Shofixti patrol that hands out the crash-site coordinates cannot be met. The Chmmr "search area" hand-off does work, but is drawn as a dot on Procyon instead of a search area. |
| Cosmetic, story-visible | The Shofixti colony never "lights up" (p6014 `commanim.c` not swapped). |

One-session goal: get to the crash-site planet, win the Lurg fight, land, and
document exactly where it stops. The end state exists in p6014 but not here: it needs
both the pickup-callback fix (for the orb) and the missing `LurgCutScene` port.

---

## 1. Synopsis (as implemented)

### 1.1 What the player is

The player is the same Captain from Star Control II, four years on, now flying the
**Chmmr Explorer** for the New Alliance of Free Stars out of **Procyon**. This is
stated in the p6014 intro slides (`content/base/cutscene/intro/intro.txt`, subtitles
"It is the year 2165", "Alliance command at Procyon has received a distress signal",
"…to an enormous machine") and in the new-game setup:

* start location = Procyon, `src/uqm/globdata.c:747` `InitGameStructures()` (the
  `P6014_CAMPAIGN` variant) sets `GLOBAL_SIS(log_x/log_y)` from `PROCYON_X/Y`
  (`campaign6014/compat.h:115`, 5742/8268);
  `src/uqm/campaign6014/globdata.c` is an **older copy of this function that is not
  compiled** (not in `campaign6014/Makeinfo`).
* ship/loadout: `WHICH_SHIP_PLAYER_HAS == CHMMR_EXPLORER_SHIP` (0), crew 50, fuel
  200, 1 lander, one `STORAGE_BAY`, one fusion thruster, one set of turning jets,
  6500 RU, no escort ships. (`globdata.c:747` ff.; capacities `campaign6014/compat.h`
  `EXPLORER_CREW_CAPACITY 50`, `EXPLORER_FUEL_CAPACITY 200*FUEL_TANK_SCALE`.)
* the Explorer has no modular fuel/weapon pods; `campaign6014/sis.c:638` and
  `campaign6014/outfit.c:719` branch on the Explorer for that.
* the default ship name/captain name come from the merged gamestrings
  (`globdata.c:946-947`, `GAME_STRING(NAMING_STRING_BASE+2/+3)`).

### 1.2 The state of the galaxy

The p6014 starmap (`src/uqm/campaign6014/plandata.c`: 503 star rows for
`NUM_SOLAR_SYSTEMS` = 502) is
a **post-war quadrant**: the Ur-Quan have left, the Chmmr lead the New Alliance, and
the map only has stars for the places the demo needs. The named systems
(`src/uqm/campaign6014/gendef.h` enum) that actually exist on the map:

| Index | Universe | Notes |
| --- | --- | --- |
| `SOL_DEFINED` | 6752,7450 | Earth is `PLANET_RESTRICTED` (`generate/gensol.c:166`); starbase is a moon of Earth |
| `SHOFIXTI_DEFINED` | 7908,6269 | homeworld (uninhabitable, no special generator) |
| `MAIDENS_DEFINED` | 9221,7986 | |
| `START_COLONY_DEFINED` | 8345,7931 | Vela / Unzervalt colony + factory |
| `SPATHI_DEFINED` | 7416,9687 | |
| `MELNORME0…8` | 1279,1132 / 6915,1174 / 2667,1321 / 132,3027 / 2351,5516 / 6559,6993 / 8352,7940 / 199,8140 / 3349,8362 / 7354,9291 | `MELNORME3_DEFINED` is used on **two** stars (132,3027 and 7354,9291) |
| `CHMMR_DEFINED` | **5742,8268** | Procyon; Chmmr home + starbase |
| `SYREEN_DEFINED` | 9125,9770 | home restricted, starbase moon |
| `TAALO_PROTECTOR_DEFINED` | 8721,8619 | |
| `ORZ_DEFINED` | 8713,8537 | |
| `ANDROSYNTH_DEFINED` | 8587,8566 | ruins only |
| `ORZ_SPACE_PORTAL_DEFINED` | 8654,8587 | portal to Orz space |
| `VUX_DEFINED` | 9333,7687 | |
| `PKUNK_DEFINED` | 5522,6525 | |
| `YEHAT_DEFINED` | 9923,6294 | |
| `ILWRATH_DEFINED` | 5229,9666 | |
| `SHOFIXTI_CRASH_SITE_DEFINED` | **4416,5633** | the quest target |
| `SHOFIXTI_COLONY_DEFINED` | **7814,6089** | |
| `HINT_DEFINED` ×3 | 7045,3789 / 6480,3970 / 6564,4183 | "left in a hurry" |
| `HINT2_DEFINED` | 9388,5863 | Gamma Janus |
| `MELNORME_HOME_DEFINED` | 1325,230 | |
| `RAINBOW_DEFINED` ×4 + `RAINBOW_KNOWN_DEFINED` | 5664,727 / 7003,2790 / 7610,3744 / 8342,4853 / 9681,6916 | Melnorme rainbow worlds |

**No star at all** for: `DRUUGE`, `UTWIG`, `SUPOX`, `MYCON`, `THRADD`, `ZOQFOT`,
`SLYLANDRO`, `BOMB`, `SHIP_VAULT`, `URQUAN_WRECK`, `VUX_BEAST`, `SAMATRA`,
`EGG_CASE0/1/2`, `MYCON_TRAP`, `BURVIXESE`, `SLAVERACE`, `LURG`, `TALKING_PET`
(= `UMGAH`). p6014 made the same
choice — `plandata.c:247` even says so for Lurg: *"This baby should have LURG_DEFINED
in full game…"*. So Druuge/Utwig/Supox/Mycon/Thraddash/Zoq-Fot/Slylandro dialogue exists
as ported modules but are unreachable in both builds.

SoI centres/radii are p6014's, applied after fleet init
(`campaign6014/compat.c:565` `p6014_fleets[]`, applied by `p6014_apply_fleet_table()`
from `src/uqm/globdata.c:842`): Chmmr 1400 @5562,8518; Human 400 @6752,7450;
Orz 350 @8587,8566; Shofixti 250 @7908,6269; Syreen 350 @9125,9770; Yeh at 800;
Spathi/VUX 50; everything else 0; Melnorme infinite.

### 1.3 The main quest as implemented

```
Procyon starbase -> Talk  ──"how did you hear the call?"──▶ "where is the distress
        site?"  -> GIVE_DISTRESS_LOCATION, TRIANGULATION_SPHERES_CHMMR (an "area")

[optional] Sol starbase -> Talk  ──"current news"──▶ SHOFIXTI_MISSING (no state set)

Shofixti colony (7814,6089) planet 1  ──first contact──▶ "contact our scout fleet"

[INTENDED] Shofixti patrol ship  ──"why not call?"──▶ TRIANGULATION_SPHERES_SHOFIXTI
        (never spawns: race chance 0)                  (starmap marker on 4416,5633)

Shofixti crash site (4416,5633): Lurg teaser ship → planet 3 orbit → 3 Lurg ships
        → dialogue → must fight → win → CRASH_SITE_UNPROTECTED=1
        → land planet 3 → energy reading = crashed Precursor battleship
        → collect → WHICH_SHIP_PLAYER_HAS = PRECURSOR_BATTLESHIP, BLACK_ORB_STATE=1
        → return to orbit → [p6014] LurgCutScene() = "The End"  → CHECK_ABORT to menu
```

Citations for each step:

1. **The starbase dispatches by star** — `src/uqm/starbase.c:395-425`
   (`P6014_CAMPAIGN` block) sends `CHMMR_DEFINED` (Procyon) to
   `CHMMR_CONVERSATION`, `SYREEN_DEFINED` to `SYREENBASE_CONVERSATION`, and every
   other starbase to `COMMANDER_CONVERSATION` (which `init_race()` maps to
   `comm/starbas` because `STARBASE_AVAILABLE` is always 1). In other words:
   **Procyon = Chmmr**, **Sol = the human starbas dialogue**, **Syreen = Syreen base**.
2. **The Chmmr give the search area** — `comm/chmmr/chmmrc.c` `AskMenu()`: at the
   starbase (`GLOBAL_FLAGS_AND_DATA == (BYTE)~0`) `how_you_heard_call` unlocks
   `where_distress_site`, which prints `GIVE_DISTRESS_LOCATION`, sets
   `TRIANGULATION_SPHERES_CHMMR` and tells you to ask the Shofixti for patrol data
   (`chmmrc.c:183-205`, text `content/base/comm/chmmr/chmmr.txt:42-77`).
   That is the only quest hand-off that still works (the map cannot show it
   usefully, see item 5).
3. **The human starbase has the news** — `comm/starbas/starbas.c` `NormalStarbase()`:
   at **Sol** the `current_news` response prints `SHOFIXTI_MISSING`
   (`starbas.c:847-851`, text `content/base/comm/starbase/starbase.txt:380-405`) and
   disables the phrase. It sets **no game state**. `AllianceInfo()`
   (`starbas.c:205-211`) reveals a race's SoI when you ask about it (e.g. the
   Shofixti), but does not create ships. The `lame_map_limit_question` answer
   (`starbase.txt:407`) explains the confined map.
4. **The colony** — `generate/genshofixticolony.c:98-129`: orbiting
   **planet 0** of the colony system clones one Shofixti ship and calls
   `InitCommunication(SHOFIXTICOLONY_CONVERSATION)`. First contact is deliberately
   black (`campaign6014/comm.c:892` skips `DrawAlienFrame` while
   `SHOFIXTI_COLONY_MET == 0`); `comm/shofixticolony/shofixticolonyc.c`
   `Intro()`/`BlackScreen1/2/3` → `ProperIntroduction()` → `MainLoop()`.
   The `DISTRESS_CALL` phrase tells you to look for the scout fleet
   (`content/base/comm/shofixticolony/shofixticolony.txt:215-221`).
5. **The patrol coordinates (broken link)** — `comm/shofixt/shofixt.c` `SmallTalk2()`:
   `why_not_call` prints the transfer, sets `TRIANGULATION_SPHERES_SHOFIXTI`
   and schedules `SHOFIXTI_PATROL_RETURNS_HOME_EVENT` two months out
   (`shofixt.c:355-380`). The marker itself is drawn by
   `planets/pstarmap.c:1066` `DrawTriangulationSpheres()` (called at
   `pstarmap.c:1575`) as a 12px yellow oval around the crash-site star
   (same routine also draws `TRIANGULATION_SPHERES_CHMMR` as an oval on Procyon).
   `campaign6014/triangul.c` is a second, **unused** implementation
   (nothing calls it).
   This is the link the port loses: p6014 has `SHOFIXTI_SHIP` at 20% (hyper) and 40%
   (in-system) in `races.h`, the build has 0 in both, and `BuildGroups()` skips a
   race whose percentage is 0 even at its homeworld (`grpinfo.c:334`). The Chmmr
   *area* state does get set (item 2), but the campaign draws it as a small oval on
   Procyon rather than a search ring (see §4), so it points nowhere useful.
6. **The crash site** — `generate/genshocrash.c`:
   * `initNpcs` builds/loads the `LURG_GRPOFFS0` battle group and
     `init_lurg_teaser()` (`:65-89`) makes that single ship **flee** the first time
     you enter the system (`PLAYER_VISITED_BETA_NAOS 0→1`). This is the "strange
     ship" the starbase warned about.
   * `generatePlanets` forces `PlanetDesc[2]` (planet **3**) to `MAROON_WORLD` with
     one moon (selenic).
   * `generateOrbital` (`:155-223`): orbiting planet 3, while
     `CRASH_SITE_UNPROTECTED` is unset, puts 3 Lurg ships on the table
     (`LURG_TASKFORCE_SIZE 3`), sets `GLOBAL_FLAGS_AND_DATA = 1<<6` and calls
     `InitCommunication(LURG_CONVERSATION)`. If ships survive, nothing changes;
     if the queue is empty it sets `CRASH_SITE_UNPROTECTED = 1` and you may land.
     It also loads `PRECURSOR_BATTLESHIP_MASK_PMAP_ANIM` into
     `PlanetSideFrame[1]` and the surface report (`SHOFIXTI_CRASH_SITE_STRTAB` =
     `text.shocrashsite` = `content/base/lander/energy/distressartifact.txt`).
   * `generateEnergy` (`:226-254`): on planet 3, one energy node is placed at
     `(187, MAP_HEIGHT-16)` — bottom-left — and on retrieval sets
     `BLACK_ORB_STATE=1` **and** `WHICH_SHIP_PLAYER_HAS=PRECURSOR_BATTLESHIP`.
7. **The Lurg dialogue is a dead end by design** — `comm/lurg/lurgc.c`
   `p6014_init_lurg_comm()` forces `BATTLE_SEGUE=1`, so you get the
   attack/talk screen; `Intro()` (bit 7 clear ⇒ "space" greeting) offers only
   `we_mean_no_harm` → `YouCantLeave` → `CANT_LEAVE` → `YouCantPass` →
   `CANT_PASS` → `last_chance`/`lets_fight` → `ExitConversation()` sets
   `BATTLE_SEGUE=1` (`lurgc.c:420-440`). Fighting is the only exit.
8. **The ending** — p6014 `planets/scan.c` `DispatchLander()` checks
   `BLACK_ORB_STATE==1` on return to orbit, calls `LurgCutScene()`
   (p6014 `fmv.c:161`, `slides.lurgcutscene` = `content/base/cutscene/cinematic1/cine1.txt`,
   ending slides + "The End") and sets `CHECK_ABORT`. The campaign's
   `scan.c`/`fmv.c` are MegaMod's: **there is no `BLACK_ORB_STATE` dispatch and no
   `LurgCutScene` symbol in the build** (`grep -r LurgCutScene src/uqm` → nothing),
   though the cutscene *content* is assembled.

### 1.4 Side content that is reachable

All of these are triggered by a generator when you orbit the relevant world, so
they work today (dialogue only unless noted):

| Where | Trigger | Dialogue module |
| --- | --- | --- |
| Procyon planet 2 moon (starbase) | `generate/genchmmr.c:120-140` + `src/uqm/starbase.c:408` | `comm/chmmr` (the Chmmr commander, quest giver) |
| Sol (Earth's starbase moon) | `generate/gensol.c:300-315` + `src/uqm/starbase.c:421` | `comm/starbas` (human starbase commander; `SHOFIXTI_MISSING`) |
| Syreen home (9125,9770) planet 1 + starbase moon | `generate/gensyr.c:95-126` + `src/uqm/starbase.c:414` | `comm/syreenhome`, `comm/syreenbase` |
| Orz (8713,8537) | `generate/genorz.c` | `comm/orz` |
| VUX (9333,7687) | `generate/genvux.c` | `comm/vux` |
| Pkunk (5522,6525) | `generate/genpku.c` | `comm/pkunk` |
| Yehat (9923,6294) — includes the Y+P starbase | `generate/genyeh.c` | `comm/yehat`, `comm/yehatpkunk` |
| Spathi (7416,9687) moon | `generate/genspa.c` | `comm/spahome` |
| Ilwrath (5229,9666) | `generate/genilw.c` | `comm/ilwrath` |
| Melnorme (9 stars + home) | hyper encounter (infinite SoI, special-cased when fuel=0) | `comm/melnorm` |
| Arilou (Orz portal 8654,8587) | `generate/genorzspaceportal.c` | `comm/arilou` → sets `ORZ_SPACE_SIDE=3` (Orz space) |
| Vela colony (8345,7931) | `generate/gencol.c` | surface reports only |
| Androsynth ruins (8587,8566) planet 2 | `generate/genand.c` | surface nodes only, no comm |
| "left in a hurry" (3 hint stars) | `generate/genhint1.c` | surface reports only |
| Gamma Janus (9388,5863) | `generate/genhint2.c` | surface report; sets `YEHAT_PRECURSOR_ARTIFACT=2` |
| Super Melee | GAME menu / starbase | p6014 ships (Baul, Foon-foon, Lurg, ISD, Slylandro-Kohr-Ah) |

### 1.5 Content classification

**Reachable and complete**
* p6014 intro cutscene (`slides.intro`), main menu, new game at Procyon.
* Procyon starbase: dock screen, Chmmr commander dialogue (with the distress-area
  hand-off), outfit, shipyard, ship purchase.
* Sol starbase: the human starbase dialogue with the missing-patrol news.
* Starmap with p6014 stars, names (postfixes) and SoIs; autopilot.
* The Shofixti colony: first contact, Hiroku, culture/news branches, the distress hint.
* The crash-site system: Lurg teaser, Lurg hail + scripted 3-ship battle, planet 3
  landing with the battleship-shaped energy reading.
* All generator-triggered homeworlds in §1.4 (dialogue only).
* Hyper/in-system encounters with Orz, Spathi, VUX, Yehat (+ Melnorme).
* Super Melee, including p6014 hulls.
* p6014's transport freighter event machinery (`gameev.c`
  `TRANSPORT_STARTS_EVENT`, `hyper.c` transport spawn) — see checkpoint 13.

**Exists but unreachable**
* `LURG_DEFINED` homeworld generator (`generate/genlurg.c`) — no star carries the index.
* `TRIANGULATION_SPHERES_SHOFIXTI` (and therefore the crash-site starmap marker) —
  only set from the Shofixti *ship* conversation; Shofixti ship encounters are
  disabled by `races.h` 0% chance. `races.h:630` / `:664`.
* `chmmrc.c` non-starbase branches (`DONT_KNOW_LOCATION` from a Chmmr ship, the
  `HaveYouFoundArtefact` follow-ups) — they need a Chmmr ship encounter or
  `CHMMR_UNLEASHED`, and the Chmmr encounter chance is also 0.
* Human ship conversation (`comm/human`) — 0% encounter chance; Earth itself is
  restricted, only the Sol starbase is reachable.
* Androsynth conversation — SoI radius 0 and 0% chance (p6014 is the same), so only
  the (report-less) ruins exist.
* Druuge, Utwig, Supox, Mycon, Thraddash, Zoq-Fot-Pik, Slylandro, Burvixese, Umgah,
  slave-race/Taalo: no home star (or no comm trigger), SoI radius 0 → their ported
  conversations cannot be opened.
* `comandr.c` (the old "radios on Mercury / we are the Vindicator" origin dialogue):
  `init_race(COMMANDER_CONVERSATION)` only picks it when `STARBASE_AVAILABLE` is 0,
  and the campaign sets it to 1 at new game.
* Melnorme "25 unique lifeforms" easter egg: the 25 `MELNORME_*_TYPE_FOUND` states
  are only ever set by p6014 `planets/lander.c:793-817`, which is not in the build;
  and p6014's extra creature table is not the one compiled. The Melnorme dialogue
  exists, the flags can never be set.
* The demo ending (§1.3 item 8).

**Stubbed / TODO**
* `WHICH_SHIP_PLAYER_HAS == PRECURSOR_BATTLESHIP` handling in the Melnorme rescue:
  `comm/melnorm/melnorm.c:312-320` literally `/* TODO: implement... */`.
* `comm.c` `init_race()` still carries a comment that Pkunk "stays on MegaMod's
  module for now", but the code (and 6be643132) routes to `p6014_init_pkunk_comm()`;
  the comment is stale, not the behaviour.
* `campaign6014/globdata.c`, `campaign6014/triangul.c`, `campaign6014/README.md`
  are stale copies/notes not in the build (harmless, but don't read them as current).

---

## 2. Walkthrough

Everything here is playable by hand. Dev shortcuts (TESTING.md §3) are given per step;
they require `P6014_CONTROL=1` and the socket `/tmp/p6014-input.sock`.

Launch:

```sh
cd ~/projects/megamod-project6014
P6014_CONTROL=1 P6014_AUTONAME=1 P6014_VISIT_STARBASE=1 \
  UQM_SCR_SHOT_DIR=/tmp/shots/ ./start-p6014.sh
```

`start-p6014.sh` builds, reassembles `~/projects/megamod-content-p6014`, truncates
both logs and runs. It only writes `resolutionfactor = INT32:0` when there is no
config; if `~/.uqm-megamod-p6014/uqm.cfg` already exists it may be `INT32:2` (HD) —
use SD for this pass, per the script's own comment ("the campaign currently needs SD").

Logs to watch: `/tmp/p6014-debug.log` (campaign + crash backtraces),
`/tmp/p6014-engine.log`.

### Resources at start (and where to top up)

| Resource | Start | Where |
| --- | --- | --- |
| Fuel | 200 units | full; starbase outfit, Melnorme; the whole route costs ≈ 60 units total, so fuel is not a constraint |
| Crew | 50 | starbase outfit (crew cost 5 RU/crew) |
| RU | 6500 | sell minerals at the starbase ("have minerals" response in `NormalStarbase`) |
| Landers | 1 | starbase outfit, 500 RU each |
| Escorts | 0 (6 slots) | starbase shipyard; allied = Zoq-Fot 600, Shofixti 500, Human 1100, Syreen 1300, Supox 1600, Yehat 2300, Orz 2300, Chmmr 3000 (p6014 cost table `campaign6014/compat.c:124-157`) |

Recommended before step 4: **2–3 Shofixti escorts** (cheap, fast) or 1–2 Yehat, plus
one extra lander. The Lurg fight is 3 ships and the Explorer is weak by design.

### Step 0 — New game

Let the intro run (~3.5 min; do not press keys during it — pressing keys corrupts the
flow, see TESTING.md). Skip it once the slides start advancing.

Expect: p6014 intro slides, then the Procyon system with the Explorer in the inner
system, SIS panel showing FUEL 200 / CREW 50, RU 6500.

Shortcut: `P6014_AUTONAME=1` skips the naming screens.

### Step 1 — Dock at Procyon, get the search area from the Chmmr

* Star: **Procyon (5742, 8268)** — p6014's `CHMMR_DEFINED` star; the campaign's
  starmap displays it, and `TESTING.md` uses the same coordinates.
* By hand: fly to **planet 2** (the second planet; a sapphire world, restricted for
  landing) and then to its **first moon** — that moon is the starbase
  (`generate/genchmmr.c:83-97`). Bump into it to dock.
* Dev: `goto star 5742 8268`, then `touch /tmp/p6014-starbase`
  (needs `P6014_VISIT_STARBASE=1`; the trigger is honoured in inner-system flight,
  `src/uqm/planets/solarsys.c:3342`). `goto planet 2` alone will **not** dock — the
  dev command only enters planet orbits, not moons.
* Do (this is the part that matters):
  1. "Talk Commander" → the **Chmmr** dialogue opens (`src/uqm/starbase.c:408-412`).
  2. Ask **"How come only you guys heard the Shofixti distress call?"**
     (`how_you_heard_call`).
  3. Then ask **"So have you located the origin of the signal yet?"**
     (`where_distress_site`) → the Chmmr send the data and tell you (twice) to ask the
     Shofixti about patrol movements.
* Expect: p6014 starbase backdrop (blue Procyon art), p6014's **Chmmr** comm art
  (a crystalline Chmmr interior, `content/base/comm/chmmr/`), the "inherited
  hyperwave susceptibility" explanation, then `GIVE_DISTRESS_LOCATION`
  ("YOU WILL SEE THE AREA ON YOUR STARMAP"). Watch the starmap: it should gain a
  marker from `TRIANGULATION_SPHERES_CHMMR` — on this build a small yellow oval on
  **Procyon itself**, not the large search rings p6014 drew (see §4).
* If broken: human-officer art instead of the Chmmr art (wrong conversation
  dispatched), text over a black band, replies outside the blue panel, no starmap
  change.

**Optional but story-relevant:** later, at **Sol (6752,7450)**, dock at Earth's
starbase moon and ask for "current news" — that is the human `starbas` dialogue with
`SHOFIXTI_MISSING` (missing recon ships, "machinery", "gravity", "watch for strange
ships"). It gives no coordinates; it is the flavour explanation of the mission.
In the same dialogue, "information on races" → "shofixti" is what puts the Shofixti
SoI on the starmap (`starbas.c:207-211`), which is how a player is meant to find the
colony star.

Then, still docked: **Outfit Starship** → buy 1–2 landers; **Shipyard** → buy escorts.
Check that Escape returns to the starbase menu (TESTING.md §4/§5 call this out; the
outfit screen was rebuilt by hand in `campaign6014/outfit.c`).

* Dev: `state` logs `system=… orbit=…`; `shot` saves a PNG.

### Step 2 — Shofixti colony (the only place that points you at the scout fleet)

* Star: **7814, 6089** (`SHOFIXTI_COLONY_DEFINED`; postfix name "Gorno").
* By hand: starmap → select that star → autopilot → enter system → fly to **planet 1**
  (the first planet; a xenolithic world with one moon) and orbit it.
* Dev: `goto star 7814 6089`, then `goto planet 1`.
* What happens: orbiting planet 1 calls `InitCommunication(SHOFIXTICOLONY_CONVERSATION)`
  automatically (`generate/genshofixticolony.c:98-124`).
* Dialogue path that matters: **"hello?" → "go ahead" → (airlock casualties) → courteous
  hello → Hiroku**; then **"what is going on"**, **"tell me about the distress call"**
  (the hint to find the scout fleet), and optionally the culture/history branch.
* Expect: first contact is a **black screen** with degraded-signal text (intentional).
  On this build it stays black for the whole first conversation — p6014 fades the
  colony lights up mid-dialogue (`p6014: commanim.c:600-618`, setting
  `SHOFIXTI_COLONY_MET=2`); the campaign uses MegaMod's `commanim.c`, so that fade
  never happens. Later visits draw the base normally. **This is a known port gap,
  not a p6014 bug** — see §4.
* If broken: no comm at all (generator not reached), crash on comm open, replies
  outside the panel.

### Step 3 — The step that no longer exists: the Shofixti patrol

* Intended: meet a Shofixti ship (their home is **7908, 6269**, SoI radius 250 units,
  and p6014 spawns patrols at 20% in hyperspace / 40% in-system), ask
  "why not call?" → coordinates + a yellow ring on the crash-site star.
* Actual: **no Shofixti ship ever spawns.** Both encounter tables are MegaMod's, where
  `SHOFIXTI_SHIP` is `0` (`src/uqm/races.h:630` and `:664`), and
  `campaign6014/grpinfo.c:334` skips a race entirely when its percent is 0 — even at
  its own homeworld (`BuildGroups`), and `campaign6014/hyper.c:191` does the same for
  hyperspace. Chmmr and Human are 0 as well.
* Consequence: the crash-site coordinates are never given in-game, and the starmap
  marker (`TRIANGULATION_SPHERES_SHOFIXTI`) never appears. Fly to the crash site
  manually (step 4) or you will wander for hours.
* Worth 5 minutes as a test: fly around 7908,6269 for a few days of game time with
  `encounters on` and confirm no Shofixti contact; then check `races.h` — expected
  behaviour per p6014 is one patrol contact at the Shofixti home system.

### Step 4 — Crash site: teaser, Lurg fight, landing

* Star: **4416, 5633** (`SHOFIXTI_CRASH_SITE_DEFINED`; dwarf blue star, postfix "Naos").
* By hand: starmap → that star → enter system.
* Dev: `goto star 4416 5633`.

On entering the system:

* Expect: one Lurg ship in-system that immediately **turns and flees** off the
  tactical view (`generate/genshocrash.c:65-89`). This is the "strange ship" hook and
  happens once per game (`PLAYER_VISITED_BETA_NAOS`).
* If broken: nothing spawns, or the ship attacks, or an assert/crash
  (`assert(CountLinks(npc_built_ship_q)==0)` at `genshocrash.c:167`).

Then orbit **planet 3** (the 3rd planet, maroon, 1 selenic moon):

* By hand: fly to planet 3 and bump it. Dev: `goto planet 3`.
* Expect: the pre-battle screen ("ENCOUNTER AT <star> / <planet>") with **3 Lurg
  ships** drawn around the planet, and the option to communicate or attack.
* Talk path: hail → Lurg space greeting → **"we mean no harm"** → they say you can't
  leave → the only non-looping choices lead to `lets_fight` → battle.
* Fight: 3 Lurg ships (`LURG_SHIP`, "gob" launcher). Use escorts. Note that fleeing
  leaves the survivors in place, so the site stays protected and you have to re-orbit
  and fight again (`CRASH_SITE_LURG_SURVIVORS`).
* After winning: back in the system; `CRASH_SITE_UNPROTECTED = 1` is set, so orbiting
  planet 3 no longer starts a comm. Land (orbit → LAND / Enter).
* Expect on the surface:
  * the crash-site *discovery report* should print ("WE HAVE DISCOVERED WRECKAGE …
    A GIGANTIC SPHERICAL BLACK ORB"); text is
    `content/base/lander/energy/distressartifact.txt`. **This does not print** —
    no consumer for `PlanetInfo.DiscoveryString` exists in the campaign build
    (`planets/lander.c`, `planets/surface.c` are MegaMod's; only MegaMod generator
    `pickup*` callbacks call `GenerateDefault_landerReport`).
  * one energy reading at the **bottom-left** of the surface map, drawn with the
    crashed-Precursor-battleship frame (`planets/scan.c:1685-1691` uses
    `PlanetSideFrame[1]` as the node image; the generator loads
    `graphics.precbattleship`).
  * note: the report/frame are attached per *system* by `genshocrash.c:211-220`, so
    they also appear when you orbit/land on planets 1–2 of this system. That is a
    p6014 quirk; don't file it as a port bug.

### Step 5 — Collect the black orb (expected to crash today)

* Do: scan and collect that bottom-left energy node.
* What *should* happen (p6014): the discovery report prints, the node disappears,
  `BLACK_ORB_STATE=1`, `WHICH_SHIP_PLAYER_HAS=PRECURSOR_BATTLESHIP` (SIS switches to
  the battleship), the lander returns to orbit, and on return the screen cuts to the
  **Lurg ending cutscene** ("You were warned, human-flesh" … "The End",
  `content/base/cutscene/cinematic1/cine1.txt`) and the game returns to the menu.
* What will very likely happen here: **SIGSEGV inside the lander pickup**, because
  `planets/lander.c:1221` calls `callPickupForScanType()` → `scan.c:1166`
  `(*solarSys->genFuncs->pickupEnergy)()` and every campaign generator leaves
  `pickupMinerals/Energy/Life` as NULL (e.g. `campaign6014/generate/genshocrash.c:51-62`
  initialises exactly 10 of the 13 `GenerateFunctions` fields; no campaign object
  references `GenerateDefault_pickup*`).
* Log to capture: `/tmp/p6014-debug.log` gets `[p6014] CRASH signal=11` + backtrace
  (`campaign6014/compat.c:28` crash handler). Screenshot before/after.
* If it does **not** crash, then the pickup path changed: check
  `grep -n "Discov" /tmp/p6014-debug.log`, take a `shot` of the surface and the SIS
  after collection, and confirm whether the SIS ship changed and whether the ending
  cutscene played (it cannot, see §1.3 item 8 — so "no cutscene" is still a finding).

### Optional side trips (same session, cheap)

| Trip | Star | What to check |
| --- | --- | --- |
| Sol / Earth | 6752,7450 | Earth is restricted (lander dispatch refuses); Earth's starbase moon opens the **human** `starbas` dialogue (`SHOFIXTI_MISSING`) |
| Syreen | 9125,9770 | planet 1 restricted; starbase moon → Syreen dialogue; buy Syreen escorts |
| Orz portal | 8654,8587 | Arilou dialogue, then `ORZ_SPACE_SIDE=3` and the "*below*" hyperspace ("ENCOUNTER IN / *below*") |
| Androsynth ruins | 8587,8566 | planet 2: ruins frames/nodes — will hit the pickup bug |
| Gamma Janus | 9388,5863 | report-only planet; sets `YEHAT_PRECURSOR_ARTIFACT=2` |
| Hint worlds | 7045,3789 / 6480,3970 / 6564,4183 | one always has the "crop circles" planet, one more depending on `HINT_WORLD_LOCATION` |
| Vela colony | 8345,7931 | planet 1 has the factory text (`VELA_FACTORY_VISITED`) |
| Melnorme | e.g. 1279,1132 | buy fuel/info, check the trade screen |

---

## 3. Bug-hunting checkpoints (ranked by risk × story impact)

1. **Surface node pickup in a campaign system → NULL function pointer.**
   Why risky: p6014's generator API predates MegaMod's `pickup*` callbacks. The port
   translated node *generation* through `campaign6014/p6014_gen_compat.c` adapters,
   but never filled the three pickup callbacks. All 33 generators in
   `campaign6014/generate/` are affected, so this hits Procyon, Sol, the colony, the
   crash site, Syreen, Orz, VUX, Vela, hint worlds — i.e. the whole story.
   How to hit: land on any planet in Procyon (e.g. planet 1) and collect a mineral
   node — the fastest repro, no quest progress needed.
   Expected if broken: hard crash, `CRASH signal=11` in `/tmp/p6014-debug.log`.
   Cited: `planets/lander.c:1221`, `planets/scan.c:1156-1175`,
   `campaign6014/generate/genshocrash.c:51-62`, `planets/generate/gendefault.c:238+`.

2. **Discovery reports never display.** Why risky: `PlanetInfo.DiscoveryString` is set
   by every p6014 generator but only read by MegaMod generator `pickup*` callbacks;
   p6014 read it in `planets/lander.c` (energy pickup) and `planets/report.c`, neither
   swapped (`audit-campaign-gaps.py`: `planets/lander.c 0.59`, `planets/report.c 0.64`,
   `planets/surface.c 0.23`).
   How to hit: crash site / colony ruins / Androsynth ruins / Gamma Janus.
   Expected: "REPORT FROM SURFACE" overlay; actual: nothing.

3. **Quest gates wired to MegaMod encounter percentages.**
   `src/uqm/races.h:630` (`RACE_HYPERSPACE_PERCENT`) and `:664`
   (`RACE_INTERPLANETARY_PERCENT`) are MegaMod's, not p6014's. p6014 has
   Shofixti 20/40, Chmmr 50/60, Human 30/30; the build has **0/0** for all three and
   `BuildGroups()`/`check_hyperspace_encounter()` skip zero-percent races entirely
   (even the "always ships at the homeworld" case, because the gate is evaluated
   first). Consequence: no Shofixti patrol → the crash-site coordinates and its
   starmap marker are never granted; Chmmr/Human *ship* dialogue unreachable.
   How to hit: sit in Shofixti space (7908,6269) or Chmmr space (5742,8268) for a few
   game days with `encounters on`; expect (p6014) patrols, observe none. Also check
   `RACE_ENCOUNTER_MAKEUP` diffs (Syreen 0 vs 1-5, Black Ur-Quan 1-5 vs 1-2) —
   battle sizes differ from p6014.

4. **End-of-demo cutscene missing.** `planets/scan.c` has no `BLACK_ORB_STATE`
   dispatch, `fmv.c` has no `LurgCutScene`, even though
   `p6014-extra.rmp:198` ships `slides.lurgcutscene` and the `ending-*.png` frames
   are assembled. If you ever get the orb, returning to orbit does nothing.

5. **Shofixti colony light-up missing** (`commanim.c` not swapped; first conversation
   stays black, `SHOFIXTI_COLONY_MET` stuck at 1 forever). Visible, story-facing,
   easy to screenshot.

6. **Asserts are live in this build.** `CMAKE_BUILD_TYPE` is empty, so `-DNDEBUG` is
   absent: `assert(CountLinks(npc_built_ship_q)==0)` in `genshocrash.c:167`,
   `gensol.c:127/305`, `genshofixticolony.c:108` will abort the process instead of
   degrading. Repro ideas: enter orbit of the crash-site planet or the Sol colony
   while an NPC fleet is already in the system (i.e. with `encounters on` and a
   roaming VUX/Yehat/Orz group). This is the second most likely crash after #1.

7. **Crash-site planet index is written unconditionally.**
   `genshocrash.c:113-127` calls `GenerateDefault_generatePlanets()` (star-seeded
   planet count) and then writes `PlanetDesc[2]`, sets `NumPlanets`, and rewrites
   orbit/location/speed. If the seed yields fewer than 3 planets this is an
   out-of-bounds write. This assumption is inherited from p6014; the campaign
   reproduces p6014's default layout in `campaign6014/solsys_default.c` (called from
   `planets/generate/gendefault.c`) and `tools/compare-solsys.py` validates all
   systems, so this should be safe — but note the planet count shown in the SIS when
   you arrive, and treat "fewer than 3 planets" as a red flag.

8. **Lurg taskforce accounting.** `genshocrash.c:186-208` re-reads the queue after
   combat, `CRASH_SITE_LURG_SURVIVORS` is a 3-bit state, and the "protect until all
   dead" gate decides whether you can ever land. Exercise: win, flee mid-fight, win
   after fleeing, and leave/return between fights. Fleeing then returning must not
   duplicate ships (`CloneShipFragment` loop) or wedge the site permanently.

9. **Outfit screen (hand-rebuilt at HD).** The Explorer's `ModuleSlots[1..15]` are
   never initialised for the Explorer branch of `InitGameStructures`
   (`src/uqm/globdata.c:892`: the `EMPTY_SLOT+2` fill only runs for *non*-Explorer
   hulls, so slots read as module id 0 = `PLANET_LANDER`). The Explorer outfit screen
   does not draw module slots (`campaign6014/outfit.c:749-790`), so this may be
   invisible — but check buying/selling landers and pressing Escape repeatedly, and
   check the SIS lander row. Also check the fuel bar (`DrawExplorerFuelBar`) and the
   RU bar after a purchase.

10. **Comm layout with p6014's long paragraphs.** `SHOFIXTI_MISSING`,
    `ABOUT_EXPLORER_SHIP_2`, the Lurg text and the colony's black-screen text are long
    lines originally laid out for p6014's metrics. Watch for replies that escape the
    blue panel, clipping, or a band behind the text (the subtitle cache bug, commit
    77ae352a2).

11. **Starmap.** MegaMod renderer + p6014 data: check the SoI circles land on the
    p6014 stars (Chmmr SoI centre 5562,8518 vs the star at 5742,8268 — the offset is
    p6014's own data), that star *names* are the postfix names, and that the Greek
    prefix is the expected one (see §4 — it will often not be).
    The quest marker is the interesting bit: after the Chmmr hand-off Procyon gets a
    12px yellow oval around **the star** (5742,8268). p6014 drew two large rings
    centred on **5742,8628** with radii 3060/3610 (its `triangul.h`) plus three small
    Shofixti patrol circles with labels. So the "area" the Chmmr promise is a dot
    here — a UI/port gap worth a screenshot. The Shofixti side can be forced with
    `TRIANGULATION_SPHERES_SHOFIXTI` (debug build) to see the same small oval on
    4416,5633.

12. **Super Melee with p6014 hulls.** Picker must show 6×5, all p6014 ships
    selectable, and a Lurg-vs-Explorer match must build. Check the Lurg "gob" weapon
    and the Explorer's confuser; these are the two ships the story actually uses.

13. **Transport freighter.** A freighter is scheduled to leave Sol (6752,7450) every
    7 game days from month 3 day 28, jumping to hyperspace after 2 days
    (`gameev.c:243-275`, `hyper.c:1519-1522`, `TRANSPORT_SHIP_0_STATUS` state machine).
    Wait at Procyon/Sol for a date rollover and confirm: the ship appears in
    hyperspace, can be hailed, and the queue is cleaned up (this is p6014-only logic,
    not present in vanilla UQM).

14. **Melnorme rescue (fuel = 0).** `comm/melnorm/melnorm.c` `StripExplorer()` empties
    the Explorer's modules/crew and refuels you; it is p6014-only and touches ship
    state heavily. Burn your fuel deliberately (or `encounters off` and fly until 0)
    and check you are not stranded, not double-stripped, and that the TODO branch for
    `PRECURSOR_BATTLESHIP` cannot be reached in a normal game.

15. **Save/load with p6014 states.** Save at the crash site *before* the Lurg fight,
    load, and verify: the Lurg group (`LURG_GRPOFFS0`), `CRASH_SITE_*`,
    `PLAYER_VISITED_BETA_NAOS`, the lander's surface state and the planet's
    retrieve masks. The campaign uses its own state revision (commit 4c222b4af); a
    wrong revision surfaces as silently zeroed story flags.

Quick log greps while testing:

```sh
grep -E "CRASH|assert|control:|fleets:|starseed:" /tmp/p6014-debug.log | tail -40
grep -iE "undefined resource|Non-existent image|CONVERSATION" /tmp/p6014-engine.log | tail -20
```

---

## 4. Known deviations from vanilla p6014 (do NOT report these as bugs)

1. **The map is deliberately small.** 503 star rows; only ~50 named systems;
   Druuge/Utwig/Supox/Mycon/Thraddash/Zoq-Fot/Slylandro/Burvixese/Umgah/slave-race
   and the **Lurg homeworld** have no star. p6014's own `plandata.c:247` says the Lurg
   home is "for the full game". So "I can't find the Druuge" is expected.
2. **Chmmr/Human/Shofixti ship encounters are the port's bug** (§3.3) but
   **"the Chmmr don't live on a planet you can land on"** is not: Procyon's Chmmr
   world is `PLANET_RESTRICTED` and you talk at its moon starbase
   (`generate/genchmmr.c:71-97`). Likewise **Earth is restricted**
   (`generate/gensol.c:164-167`).
3. **Starbase conversations are per-star**: Procyon's commander is the **Chmmr**
   (`comm/chmmr`, crystalline Chmmr art), Sol's is the **human** starbase officer
   (`comm/starbas`, `content/base/comm/commander/commander.ani`), Syreen's is
   `comm/syreenbase` (`src/uqm/starbase.c:408-421`). `comandr.c` (the old
   Mercury/radios "we are the Vindicator" dialogue) is dead because
   `STARBASE_AVAILABLE=1` from the start and `init_race()` prefers `starbas`. Seeing
   the human officer at Procyon *would* be a bug; the Chmmr art is correct.
4. **Ship/state changes**: you fly the **Explorer** (50 crew, 200 fuel, no module
   pods, fixed fusion thruster/jets), start with **6500 RU** and the whole NAFS roster
   except **Utwig** (pacifists; `globdata.c` leaves `ActivateStarShip(UTWIG_SHIP)`
   commented out). Utwig is not buyable in the shipyard either.
5. **No Ur-Quan or Kohr-Ah fleets anywhere.** p6014 puts neither faction in systems;
   the campaign additionally zeroes their strength at init (`globdata.c:808-812,830`).
   So a post-war galaxy with no Kzer-Za battle groups is intended, even though the
   starbase text mentions them.
6. **Star names: postfix correct, Greek prefix not.** The assembler keeps MegaMod's
   string layout and only replaces the star-name block (first 132 entries,
   `tools/assemble-campaign-content.py:470-520`). `GetClusterName()` builds
   `GAME_STRING(STAR_NUMBER_BASE + Prefix - 1)`; in the campaign build
   `STAR_NUMBER_BASE = 391`, where MegaMod's table has `Theta`, so a p6014 star whose
   prefix means "Beta" renders as "Theta …". The trailing name (Procyon, Gorno,
   Naos…) is right. Expect several systems with "wrong" Greek letters.
7. **Starmap is MegaMod's renderer with p6014 data** (`planets/pstarmap.c`), not
   p6014's own starmap: you get MegaMod options/behaviour (visited stars, bubble
   warp, fuel ellipse, star search) and the campaign's own small-circle triangulation
   markers instead of p6014's large labelled search rings.
8. **HD is partially ported.** `start-p6014.sh` prefers SD; the SIS/menu geometry is
   MegaMod's HD with p6014 art substituted, and some p6014 4x UI art is intentionally
   excluded (`P6014_HD_EXCLUDE` in the assembler). Prefer SD for story testing.
9. **Saves are campaign-only.** The p6014 state table is appended to MegaMod's and the
   serialisation revision bumped; p6014 demo saves and MegaMod saves are both
   incompatible.
10. **Melnorme lifeform easter egg cannot trigger** (no p6014 creature table, no
    lander hook). If the Melnorme ask about lifeform types, the counters will stay 0.
11. **Super Melee includes p6014 ships** (Baul, Foon-foon, Lurg, ISD,
    Slylandro-Kohr-Ah) in both campaigns' roster; that is intentional stage-1 port
    work, not a campaign leak.
12. **`generate/genshocrash.c` attaches the wreckage report/frame to every world in
    the system**, not just planet 3 — a p6014 quirk preserved by the port.

---

## Appendix A — coordinates (from `src/uqm/campaign6014/plandata.c`)

`goto star <x> <y>` uses these exact pairs. "name" = trailing (postfix) gamestring,
which is what the starmap prints after the Greek prefix.

| System | x,y | Notes |
| --- | --- | --- |
| Procyon (`CHMMR`) | 5742,8268 | planet 2 = Chmmr world (restricted), its moon 0 = starbase |
| Shofixti crash site | 4416,5633 | planet 3 = maroon world, moon = selenic; Lurg there |
| Shofixti colony | 7814,6089 | planet 1 = xenolithic; colony comm |
| Shofixti home | 7908,6269 | 6 planets, no comm, no ships |
| Sol | 6752,7450 | Earth = planet 3 (restricted), starbase = Earth moon 0 |
| Syreen | 9125,9770 | planet 1 restricted, starbase = its moon 0 |
| Orz | 8713,8537 | Orz comm |
| Orz portal | 8654,8587 | Arilou comm → Orz space |
| Androsynth | 8587,8566 | planet 2 ruins |
| Taalo protector | 8721,8619 | |
| VUX | 9333,7687 | |
| Pkunk | 5522,6525 | |
| Yehat | 9923,6294 | Yehat/Pkunk starbase |
| Spathi | 7416,9687 | Spathiwa moon |
| Ilwrath | 5229,9666 | |
| Vela colony | 8345,7931 | |
| Maidens | 9221,7986 | |
| Hint 1/2/3 | 7045,3789 / 6480,3970 / 6564,4183 | "left in a hurry" |
| Gamma Janus | 9388,5863 | Yehat precursor story |
| Melnorme home | 1325,230 | |
| Melnorme trade | 1279,1132 / 6915,1174 / 2667,1321 / 132,3027 / 2351,5516 / 6559,6993 / 8352,7940 / 199,8140 / 3349,8362 / 7354,9291 | `MELNORME0..8`; index 3 appears twice |
| Rainbow worlds | 5664,727 / 7003,2790 / 7610,3744 / 8342,4853 | + known one 9681,6916 |

## Appendix B — states worth watching (name → where set/read)

| State | Set | Read |
| --- | --- | --- |
| `SHOFIXTI_COLONY_MET` 0/1/2 | `shofixticolonyc.c:384` (→1); p6014 `commanim.c:615` (→2, not in build) | `comm.c:892` frame skip, colony intro/goodbye |
| `TRIANGULATION_SPHERES_SHOFIXTI` | `shofixt.c:373` (ship comm only → unreachable) | `planets/pstarmap.c:1075` |
| `TRIANGULATION_SPHERES_CHMMR` | `chmmrc.c:195` (Procyon starbase, works) | same |
| `PLAYER_VISITED_BETA_NAOS` | `globdata` init 0; `genshocrash.c:75` →1 | Lurg teaser |
| `CRASH_SITE_VISITED` / `_LURG_SURVIVORS` / `_UNPROTECTED` | `genshocrash.c:169-207` | landing gate |
| `BLACK_ORB_STATE` | `genshocrash.c:247` →1 | **nothing** (p6014 `scan.c:704` missing) |
| `WHICH_SHIP_PLAYER_HAS` | `genshocrash.c:248` →2 | `sis.c`, `outfit.c`, `shipyard.c`, `melnorm.c` |
| `HINT_WORLD_LOCATION` | `globdata.c` (random 0–2 at new game) | `genhint1.c:75` |
| `YEHAT_PRECURSOR_ARTIFACT` | `genhint2.c:77` →2 | Melnorme/Yehat info |
| `TRANSPORT_SHIP_0_STATUS` | `gameev.c:219-275`, `hyper.c:288/1521` | transport spawn |
| `ORZ_SPACE_SIDE` | `genorzspaceportal.c:93` →3 | hyperspace naming/encounters |

## Appendix C — dev socket crib sheet (campaign build, `P6014_CONTROL=1`)

```
goto star 5742 8268     # fly to Procyon (enters the system if the coords match a star)
goto planet 2           # orbit planet 2 (planets only, never moons; the starbase is a moon)
encounters off          # no random fleets; explicit triggers still work
state                   # logs activity/space/coords/system/orbit to /tmp/p6014-debug.log
shot                    # PNG into $UQM_SCR_SHOT_DIR
```

Docking is a one-shot file trigger, honoured on the next inner-system frame:

```sh
printf 'goto star 5742 8268\nsleep 3000\n' | nc -U /tmp/p6014-input.sock
touch /tmp/p6014-starbase          # deletes itself; re-create for the next dock
```

Full route (after the intro; add `sleep`s and drive the menus by hand):

```sh
# Procyon starbase: dock, then Talk -> Chmmr -> how_you_heard_call -> where_distress_site
printf 'goto star 5742 8268\nsleep 3000\n' | nc -U /tmp/p6014-input.sock
touch /tmp/p6014-starbase

# Shofixti colony: planet 1 starts the colony conversation
printf 'goto star 7814 6089\nsleep 3000\ngoto planet 1\nsleep 4000\nstate\nshot\n' \
  | nc -U /tmp/p6014-input.sock

# Crash site: planet 3 starts the 3-Lurg encounter (fight), then land
printf 'goto star 4416 5633\nsleep 3000\ngoto planet 3\nsleep 6000\nstate\nshot\n' \
  | nc -U /tmp/p6014-input.sock
```

Remember: commands are queued and applied on the next frame, so always follow with
`sleep` before `state`/`shot`, and check `control: ... ignored` in the debug log if
nothing happens.
