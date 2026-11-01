# Task list

Open work, newest first. Move items to the bottom under "Done" when they land
with evidence. Keep this in sync with what is actually in flight — if a
subagent owns an item, say so.

## In flight

| # | Item | Owner | State |
| --- | --- | --- | --- |
| 1 | Smooth HD Explorer in the SIS panel (composite p6014's `ships/explorer` art into the panel frame) | subagent | art built, needs in-game check |
| 2 | Campaign story synopsis + walkthrough for a bug-hunting playthrough | subagent | writing `CAMPAIGN-WALKTHROUGH.md` |
| 3 | Outfit/shipyard softlock on purchase + Escape | me | `SISRestorePanelRect` reverted; needs a run on the fixed build |
| 4 | Delta Gorno 1 landing crash (SIGBUS in `RenderPlanetSphere`) | subagent | `RADIUS` now follows `MAP_HEIGHT` (`plangen.c`, campaign only); needs a landing run |
| 5 | Harness automation (`goto planet`, `goto star`, `encounters off`, `state`) | subagent | implemented, builds green; semantics unverified in game |

## Next

| # | Item | Notes |
| --- | --- | --- |
| 6 | Verify the two fixes above on one isolated run | use `tools/test-run.sh`, `goto star` to Delta Gorno, `goto planet 1`, land; then starbase -> outfit add fuel -> Escape, shipyard add crew -> Escape |
| 7 | `TFB_Prim_Stamp: Tried to draw a NULL frame` spam after leaving the starbase | seen in the engine log; 8 distinct call sites, find out which art is missing |
| 8 | `GraphicsLock` used as a p6014 semaphore from several campaign files | non-recursive mutex, unlocked/unlocked by non-owners; suspected source of remaining freezes |
| 9 | Flash-rect / `OffScreenContext` FG frame lifetime | stale FG frame after a cache destroy; potential "hang then crash" |

## Done

* (pending) comm subtitle band; SIS black boxes; SIS label positions — commit `77ae352a2`
* (pending) test plan + agent rules — `TESTING.md`, `AGENTS.md`, `tools/test-run.sh`
