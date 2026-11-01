# Task list

Open work, newest first. Move items to the bottom under "Done" when they land
with evidence. Keep this in sync with what is actually in flight — if a
subagent owns an item, say so.

## In flight

| # | Item | Owner | State |
| --- | --- | --- | --- |
| 1 | Smooth HD Explorer in the SIS panel | subagent | done offline (deterministic, panel art rebuilt); needs an in-game look |
| 2 | Campaign story synopsis + walkthrough | subagent | done -> `CAMPAIGN-WALKTHROUGH.md` (lists 3 blockers: NULL pickups, no end cutscene, no surface reports) |
| 3 | Outfit/shipyard softlock on purchase + Escape | me | `SISRestorePanelRect` reverted (analysis confirms it was wrong: clip rects are screen-space); run in flight |
| 4 | Delta Gorno 1 landing crash (SIGBUS in `RenderPlanetSphere`) | subagent | `RADIUS` now follows `MAP_HEIGHT` (`plangen.c`, campaign only); landing run in flight |
| 5 | Harness automation (`goto planet`, `goto star`, `encounters off`, `state`, `await`, `assert`, `shot <label>`) | subagent | in; `goto star` sets the wrong log coords (factor 64) so it does not move the ship |
| 10 | Harness core: real jumps, screens, save slots, audio off | subagent | done (`3b7465557`), jumps/screens unverified in game |
| 11 | Turbo game speed (`P6014_TURBO`) | subagent | done (`15f0d0264`) |
| 12 | P0: every surface pickup calls a NULL handler | subagent | fixed (`af55c3685`), landing verified, pickup collection still needs a drive |
| 13 | Shofixti patrol never spawns (0% encounter chance in `races.h`), blocks the quest chain | subagent | fixed for campaign (20% hyper, 40% ip, `MAKE_BYTE(1,5)` makeup); build-verified, needs an in-game patrol sighting |
| 14 | End-of-demo Lurg cutscene not ported | - | next (surface reports themselves are fixed with the pickups) |
| 15 | In-system Explorer stamp (`graphics.flagship`) redrawn from HD art: 16 headings rotated out of `explorer-big-000.png` into MegaMod's 52x52 set | subagent | done offline (deterministic, only the 16 nav frames change); needs an in-game look |

## Next

| # | Item | Notes |
| --- | --- | --- |
| 6 | Verify fixes on isolated runs | landing on Procyon 1 + outfit verified responsive; shipyard deadlock fix being verified now |
| 7 | `TFB_Prim_Stamp: Tried to draw a NULL frame` spam after leaving the starbase | seen in the engine log; 8 distinct call sites, find out which art is missing |
| 8 | `GraphicsLock` used as a p6014 semaphore from several campaign files | non-recursive mutex, unlocked/unlocked by non-owners; suspected source of remaining freezes |
| 9 | Flash-rect / `OffScreenContext` FG frame lifetime | stale FG frame after a cache destroy; potential "hang then crash" |

## Done

* (pending) comm subtitle band; SIS black boxes; SIS label positions — commit `77ae352a2`
* (pending) test plan + agent rules — `TESTING.md`, `AGENTS.md`, `tools/test-run.sh`
| 16 | SD-in-HD audit (assembly gate + runtime warning) | subagent | done (`283f1a6a0`); found `graphics.status` loading 6x6 1x art in HD |
| 17 | HD in-system Explorer (synthetic rotations from the HD art) | subagent | done offline, needs an in-game look |
| 18 | Shipyard/outfit `p6014 graphics lock` deadlock | subagent | root-caused (lock leak via `SetFlashRect`), fix in, verification running |
| 19 | `SetFlashRect` still draws without the lock on MegaMod screens | - | visual tearing only, follow-up |
| 20 | Pkunk conversation crashes p6014's conversation parser (heap corruption in parseConversationModel -> SIGABRT); only race using prep_conversation_module | - | parser bug open; content path fallback + NULL guard landed |
| 21 | Harness: `comm <race>` + tools/tests/comm-all.sh (meet every alien, prove content loads, save baseline first) | me | done: 36/36 PASS (`~/.tmp/comm-all-final/report.txt`), each row carries the conversation's content resource ids |
| 22 | Pkunk conversation crashed p6014's conversation parser | - | fixed: five memory bugs in conversation.c (see 3a4a594b1); pkunk now loads its content |
| 24 | Shofixti colony comm backdrop drawn offset (large black rectangle left/bottom); art is p6014's 1074x474 HD frame with .ani hotspots (-728,-232) vs MegaMod's own comm ANIs using e.g. (-433,-225) for a 972-wide scene | - | rendering bug, evidence: `~/.tmp/p6014-run-16692754/shots/*comm-shofixticolony*.png`; `tools/tests/scene-black.py` measures it (0.548 black vs 0.035 for chmmr) |
| 23 | Voice lines never load in conversations (`voice=0` in all 36 sweeps) | - | documented exclusion: the voice index targets the legacy CONVERSATION resources, but the campaign comm modules build LOCDATA in C; needs per-module wiring |
