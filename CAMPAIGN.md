# Project 6014 campaign architecture

This fork hosts **two separate games** on one engine:

1. **MegaMod campaign** — upstream UQM-MegaMod 0.8.5 content and story.
2. **Project 6014 campaign** — the fan sequel: its own galaxy, story, conversations
   and content, ported from the archived `jorisvddonk/project6014` repo.

MegaMod has no runtime notion of "campaigns"; the two games are selected at
**build time** (`-DP6014_CAMPAIGN=ON`) and use **separate content directories**.
That keeps state tables, gamestrings and save formats from colliding.

## Why not one shared campaign / runtime switch

- The star map is compiled data (`STAR_DESC starmap_array[]`): MegaMod has 502
  systems, p6014 has 503, with **no matching coordinates**. The `*_DEFINED`
  system indices are a per-campaign enum, referenced all over the engine.
- Gamestrings layouts differ (e.g. `MAINMENU_STRING_COUNT` 74 vs 84 in p6014's
  content vintage) and are positional, so the two campaigns cannot share one
  `gamestrings.txt`/content root.
- Game-state lists differ (MegaMod 454 states, p6014 537), and story code in
  both is C (MegaMod only has two Lua files: `events.lua` + `initprops.lua`).
- p6014 has no constellation data, no MegaMod war-era map, different planet
  element/planet frame tables.

## Build layout

- `-DP6014_CAMPAIGN=OFF` (default): normal MegaMod binary
  (`UrQuanMasters[Debug]`).
- `-DP6014_CAMPAIGN=ON`: Project 6014 binary (`Project6014[Debug]`), with the
  `P6014_CAMPAIGN` compile definition and the `src/uqm/campaign6014` source
  subtree added by `src/uqm/Makeinfo`.
- Campaign-specific replacements/deltas live in `src/uqm/campaign6014/`; the
  Makeinfo files for affected directories conditionally drop the MegaMod
  variants when `uqm_P6014_CAMPAIGN=1`.

Content: each campaign gets its own content root (`contentdir`), so the
p6014 assets and gamestrings never mix with MegaMod's. The dev overlay used
during porting (`p6014-extra.rmp`, `p6014-hd-extra.rmp`, hires4x ships) remains
the bridge until the campaign's own content packaging exists.

## Port phases

1. **Star map + planets** — p6014 `plandata` star table, system-index enum
   (`encount.h`), `gendef` dispatch, the seven extra generators
   (`genlurg`, `genshocrash`, `genshofixticolony`, `genslaverace`,
   `genhint1/2`, `genorzspaceportal`), portal/Orz-space handling.
   *Constellations must be compiled out or stubbed for p6014.*
2. **Story layer** — p6014 `gameev.c`, `comm.c` triggers, the p6014-only comm
   directories, the ~150 extra game states (append at end of the enum and bump
   the save-state revision), and p6014's `initprops` equivalent (p6014 uses C,
   MegaMod zeroes props in Lua).
3. **Presentation** — p6014 intro/ending/cutscenes, starbase/outfit differences,
   its own starmap naming and UI content.
4. **Content packaging** — ship p6014 content as its own pack (base + HD
   addons), remove the dev overlay from the normal flow.

## Known risks

- Save compatibility: new appended states change the game-state bit count; the
  serialisation revision must be bumped and old saves handled.
- Star indices: every MegaMod-specific `*_DEFINED` reference (war-era map,
  seeded fleets, plot generation) must be excluded or remapped for p6014.
- MegaMod's richer starmap code (`starmap.c`: plot/seeding/warp) relies on
  constellations; the p6014 build needs guards for the missing data.
- HD content: p6014 art predates MegaMod's 4x pipeline; ship HD is wired,
  UI/menu HD parity is out of scope until presentation phase.

## Status

- Build switch, output naming and campaign source subtree: **done**.
- Stage-1 engine integration (ships, roster, comms, damage/aux mechanics) is in
  the shared tree and works in both builds.
- Story prerequisites: `syreenbase`, `syreenhome`, `yehatpkunk` comms enabled
  with adapted MegaMod build APIs; two story states appended.
- Next: phase 1 (star map + planets).

## Phase 1 findings (star map + planets)

Scoping the star-map swap surfaced the real dependency chain. Data to port from
`project6014/sc2/src/uqm` (the archive tree is the source of truth; do not
vendor copies into this repo):

| p6014 file | replaces | notes |
|---|---|---|
| `plandata.c` | `src/uqm/plandata.c` | different `starmap_array` (503 vs 502 stars, no two coordinates equal), no `constell_array` |
| `encount.h` star enum | `src/uqm/gendef.h` enum | 53 vs 70 entries; common names keep the same relative order, values diverge after the Melnorme block |
| `gendef.c` | `src/uqm/gendef.c` | different system index -> generator dispatch |
| `planets/generate/gen{lurg,shocrash,shofixticolony,slaverace,hint1,hint2,orzspaceportal}.c` | new | extra systems; use `ActivateStarShip`, `SPHERE_TRACKING`, `InitCommunication` and p6014-only states |
| `starmap.c` | `src/uqm/starmap.c` | p6014 only has `FindStar` + `GetClusterName`; MegaMod's file carries the whole plot/seeding/quasispace/war-era machinery |

Hard blockers discovered:

- MegaMod's `starmap.c` plot layer (`plot_map[NUM_PLOTS]`, `InitPlot`,
  `SeedStarmap`, `SeedPlot`, `portalmap_array`, `PlotIdMap`) is keyed to
  MegaMod's star ids and constellation data. p6014 has none of it, so the
  campaign build cannot keep that file as-is: the callers (`hyper.c`,
  `galaxy.c`, `build.c` seeding, `globdata.c`, `gameev.c`) have to switch to
  p6014 behaviour too. This is the bulk of the campaign-layer swap.
- 27 MegaMod-only star ids are referenced from 5-8 engine files each
  (`ARILOU_DEFINED`, `RAINBOW0..9`, `URQUAN0..2`, `KOHRAH0..2`,
  `MOTHER_ARK_DEFINED`, `ZOO_*`, `ALGOLITES_DEFINED`,
  `SPATHI_MONUMENT_DEFINED`, `EXCAVATION_SITE_DEFINED`,
  `DESTROYED_STARBASE_DEFINED`). All of those references must be guarded or
  remapped for the p6014 build.
- p6014-only systems (`LURG_DEFINED`, `SHOFIXTI_CRASH_SITE_DEFINED`,
  `SHOFIXTI_COLONY_DEFINED`, `SLAVERACE_DEFINED`, `MELNORME_HOME_DEFINED`,
  `ORZ_SPACE_PORTAL_DEFINED`, `HINT_DEFINED`, `HINT2_DEFINED`,
  `RAINBOW_DEFINED`, `RAINBOW_KNOWN_DEFINED`) need their story/state
  dependencies, which is phase 2.
- p6014 has no `constell_array`; `restart.c`'s constel assignment needs a
  campaign guard (point it at an empty array).

Practical consequence: phase 1 is not a self-contained file swap; it lands
together with the story layer because `hyper.c`, `build.c`, `galaxy.c` and
`gameev.c` are entangled with the plot/seeding API. The campaign build will be
developed by replacing those files as a group and keeping `P6014_CAMPAIGN`
opt-in until it compiles and boots, so the default MegaMod build stays green.

### Suggested execution order

1. Add the campaign enum + `plandata.c` + a stub `starmap.c` that provides the
   functions the swapped callers need (`FindStar`, `GetClusterName`, and no-op
   plot/portal APIs), so the rest of the engine can link.
2. Swap `gendef`, the 7 generators and the campaign versions of
   `hyper.c`/`galaxy.c`/`build.c`/`gameev.c`, guarding MegaMod-only ids.
3. Add the p6014 states used by those files (append to the enum, bump the
   save-state revision), and the p6014 `InitProps` equivalent.
4. Boot the campaign build against the p6014 content directory and validate
   the starmap, Sol, and one new system (e.g. Lurg) before touching comms.

## Status after staging

- `src/uqm/campaign6014/` now holds the p6014 campaign sources: star enum,
  `plandata.c`, `gendef.c`, the seven extra generators, and a
  `compat.[ch]` implementing the p6014 `ActivateStarShip()` API (incl. the RU
  ship-cost table). None of it is in the build yet; `campaign6014/Makeinfo` is
  intentionally empty so `-DP6014_CAMPAIGN=ON` currently produces the same
  engine as the default build.
- Campaign build now swaps the **star map layer**: p6014 `plandata.c` (503-star
  map), the p6014 star-index enum, `gendef.c` dispatch, `compat.c`
  (`ActivateStarShip`), `galaxy.c`, `credits.c`, and four compatible extra
  generators (Lurg, Orz-space portal, Shofixti colony, Slave Race).
- MegaMod-only star ids used by the engine are mapped to p6014 systems in
  `campaign6014/gendef.h` so the MegaMod plot/seeding code still compiles; the
  plot system itself is not meaningful for p6014 and must be replaced/disabled
  at runtime in the story phase.
- All seven extra generators are now ported and enabled: Lurg, Orz-space
  portal, Shofixti colony, Slave Race, Shofixti crash site, Hint 1 and Hint 2
  (node-based generation API, `GENERATE_ALL` analysis, p6014 resource ids).
- Default MegaMod build remains green and unchanged.
- The remaining campaign sources (plandata/gendef/encount/gameev/comm/
  globdata + the seven generators) are staged in `campaign6014/` but not
  compiled: they depend on the star-enum swap and p6014 story states. Making
  them compile is the next milestone.
- Note: Makeinfo changes require a CMake re-run before ninja sees newly
  swapped files (this bit us once during wiring).


## Campaign-layer diff inventory

Line counts and raw diff sizes (`diff -w`) between the current MegaMod files and
the p6014 archive sources. This is the swap surface for phase 1/2:

| file | MegaMod lines | p6014 lines | diff lines |
|---|---:|---:|---:|
| `hyper.c` | 2214 | 2129 | 1485 |
| `galaxy.c` | 505 | 462 | 360 |
| `build.c` | 1825 | 450 | 1789 |
| `gameev.c` | 989 | 793 | 1221 |
| `globdata.c` | 1121 | 579 | 1185 |
| `starmap.c` | 1970 | 135 | 1884 |
| `encount.c` | 1061 | 940 | 696 |
| `comm.c` | 2388 | 1897 | 1550 |
| `intro.c` | 1652 | 916 | 937 |
| `credits.c` | 841 | 857 | 86 |
| `load.c` | 1019 | 804 | 1385 |
| `save.c` | 1620 | 883 | 1913 |
| `restart.c` | 894 | 565 | 897 |
| `state.c` | 403 | 397 | 60 |

Notable implications:

- `starmap.c` (1970 vs 135) is the biggest conceptual gap: MegaMod's plot,
  seeding, quasispace and war-era machinery has no p6014 counterpart.
- `build.c` (1825 vs 450): MegaMod's seeded fleet/escort/points logic is much
  larger than p6014's `ActivateStarShip()` era code. The campaign compat layer
  already provides the p6014 API; the rest is guards/removal.
- `save.c`/`load.c`/`globdata.c` differences mean save format and fleet
  initialisation are campaign-specific; a separate save revision is required.
- Files with small diffs (`credits.c`, `state.c`) can likely be taken as-is
  after a header pass.

## Intro (enabled)

p6014 `intro.c` is compiled in campaign builds (drawing-API adaptations and
GraphicsLock removal). Starbase/outfit presentation differences may still
remain, but the opening sequence is the campaign's.

## Progress checkpoint (overnight)

Compiled in the P6014 build today:

- p6014 star map (`plandata.c`), star-index enum, `gendef.c` dispatch
- `compat.c` (`ActivateStarShip`, `GetFreeEscortSlots` equivalent, RU cost table)
- `gameev.c` (p6014 events; p6014 event ids + `SOL_X/Y`; Lua event registry stubs)
- `comm.c` (p6014 conversation dispatcher; MegaMod comm API shims: custom
  baselines, SIS redraw, dark mode, duty tick, `altResFlags`, `cwLock`,
  `BlockTalkingAnim`)
- `galaxy.c`, `credits.c`
- four extra generators (Lurg, Orz-space portal, Shofixti colony, Slave Race)
- `P6014_SELFTEST=1` verifies the loaded map (522 entries, first star 5207,83)

Still MegaMod-side in campaign builds (next work):

- `starmap.c` plot/seeding/quasispace/war-era code (aliases keep it compiling).
  Campaign load path no longer seeds plots (`p6014_init_starseed`); the remaining
  shared callers still need guards.
- `build.c`, `globdata.c`, `hyper.c`, `save.c`/`load.c`
- ~~`encount.c`~~ done (p6014 envelope/encounter logic enabled)
- `globdata.c`: **InitGameStructures now uses the p6014 version** (new-game fleet
  roster/loadout, allied races, sphere tracking, Procyon start), adapted via
  compat defines. The legacy state-array helpers in that file remain unused;
  the rest of globdata stays MegaMod-side.
- generators `genshocrash`, `genhint1`, `genhint2` (old planet API)
- the ~150 p6014 story states and p6014 `InitProps` equivalent

## Architecture: MegaMod UI leads

The campaign keeps MegaMod's engine/UI architecture (sis, menus, outfit,
flash subsystem) and takes p6014 only for campaign-layer code (starmap,
story events, comms, encounters, hyper, generators, restart/intro). p6014's
`sis.c` was staged but is **not** swapped: the explorer/status art is mapped
through content ids instead (`ship.flagship.graphics.flagship.*` → p6014
`Explorer-*.ani`, plus `graphics.flagshipstatus`).

## p6014 restart.c (enabled)

`restart.c` is now p6014 code in campaign builds. Shims: p6014 version
macros, `MAINMENU_MUSIC` (added to the dev content overlay), hires pack flags,
`resFactorWasChanged`, a star_array copy in place of the pointer assignment,
no-op `InitMenuMusic`/`UninitMenuMusic` for shared callers, and the
`MouseButtonDown` global.

## p6014 hyper.c (enabled)

`hyper.c` is now p6014 code in campaign builds. Prerequisites imported:
hyperspace/nav resource ids (`hyperholes`, `hypersuns`, `npcbubble`,
`orzspace`, `orzspaceportal`, `segue_orzspaceportal`, quasispace/orzspace
colortables), the fixed quasispace endpoint table, `ARILOU_SPACE_X/Y`, and a
campaign `hyperspacesuns` frame loaded in `init.c`. MegaMod's plot-seeding
`EraseRadar` is replaced by the p6014 behaviour.

## Content packaging (tool implemented)

`tools/assemble-campaign-content.py` assembles a campaign content directory:
MegaMod 0.8.5 packages + HD addon, a p6014 extra resource index for the unique
ships/comms/nav/hint resources (140 ids), and a `mm-hd` addon extra index for
p6014 4x ship art (61 ids). It boots the campaign build cleanly with no
undefined p6014 resources. Remaining polish: p6014 2x/4x *non-ship* HD content
and voice packs.

## Runtime validation status

**Verified live (SD, MegaMod content):** campaign main menu (v0.2.1), p6014
intro slides, new game starting at Procyon with the p6014 loadout, and the
p6014 starmap with Spathi/Ur-Quan/Yehat SOIs. These use MegaMod content assets,
so the visuals look like the base game.

**With the p6014 content tree** (correct visuals: explorer menu art, p6014
intro text) the game crashes entering the campaign: `InitGameStructures` ->
`utf8StringCopy` NULL because the shared engine still uses MegaMod's
`gamestr.h` indices against p6014's `gamestrings.txt`. Swapping in p6014's
`gamestr.h` needs campaign fallbacks for sections p6014 lacks
(`BIOLOGICAL_STRING_*`, `PLAYMENU_STRING_*`) — next task. Screenshots of the
p6014 menu/intro were pushed to the feed.

In HD the menu renders black with the current overlay (p6014 1x menu art vs
MegaMod HD) — the remaining art issue. New game also emits many
`Non-existent image to TFB_Prim_Stamp()` warnings. No `undefined resource` lines accompany them, so
the resource ids resolve but frame images are null. Instrumentation showed
the failing frames' parent drawables are not among `LoadGraphicInstance`
resources (they are created/derived drawables, not loaded indices), and
forcing the p6014 nav ids (`graphics.hyperstars` etc.) in the assembler
reduced warnings from 761 to 562. Remaining warnings are index-0 frames of
several derived drawables — next step is to trace `CreateDrawable`/mask
creation in the p6014 galaxy/hyper paths vs what MegaMod's init provides.
Save/load and battle validation still need an interactive session.






## Runtime-verified campaign state (latest)

- Intro plays p6014's own cutscene files (alpha-demo card, Chmmr
  narration, Precursor-ship slide); fixed by linking all
  `base/cutscene/*` overrides in the assembler.
- New game starts in Procyon with the Explorer: sidebar shows FUEL 200,
  CREW 50, Explorer art, p6014 starmap and star names.
- Procyon starbase uses p6014's animation and the Chmmr commander;
  Sol/Syreen keep their own commander dialogue and clear chasers.
- Explorer mechanics: p6014 sis_ship (crew 50, energy 42, mass 10,
  thrust 36, no module pods) and p6014 crew/storage/fuel capacities in
  the SIS/outfit paths.
- Still to verify/port: in-game Procyon starbase screenshot, p6014
  planet descriptions, and p6014-specific solar-system devices.

## Structural audit (conversation/behaviour leakage)

`tools/audit-campaign-gaps.py` reports the seams where the hybrid build can
silently fall back to MegaMod behaviour. Two rules drive it:

1. p6014's content tree is a **delta** over UQM 0.7: it only ships files it
   changed. Conversations it did not touch (probe, druuge, ilwrath, urquan,
   utwig, thradd, umgah, zoqfotpik, androsynth, talking pet) use the base-UQM
   text that MegaMod supplies. Phrase order was verified compatible, so the
   ported p6014 modules work with that text.
2. A source file p6014 changed but which the campaign build does not swap
   keeps MegaMod behaviour. Comm modules were the biggest such class and are
   now ported (see below).

### Conversation modules

`tools/port-p6014-comm.py` mechanically translates a p6014 comm source to the
MegaMod `LOCDATA` layout (AltRes struct, include paths, init rename) and the
campaign `init_race()` routes to it. Ported and routed: arilou, blackurq,
chmmr, commander, druuge, ilwrath, melnorme, mycon, orz, rebel, shofixti,
slylandro (probe), slylandro home, spathi home, supox, syreen, thradd, umgah,
urquan, utwig, vux, yehat, zoqfotpik. MegaMod's modules stay for conversations
p6014 did not rewrite (>= 0.96 similar).

Deferred, still MegaMod behaviour:
- `starbas` — needs the p6014 `DEVICE` enum (ARTIFACT_2/3, BLACK_ORB,
  SHIELD_BUSTER, TEMPORAL_WRAPPER, LUNAR_BASE, ...) and matching planet-device
  effects in `planets/devices.c`.
- `pkunk` — uses the p6014 conversation manager (`conversation.c`, depends on
  glib); needs that subsystem ported first.

### Still to review (story layer, non-comm)

`starbase.c` (0.67), `grpinfo.c` (0.81), `ipdisp.c` (0.76), `init.c` (0.87),
`sis.c` (0.54), `outfit.c` (0.50), `planets/scan.c` (0.60),
`planets/plangen.c` (0.60), `planets/solarsys.c` (0.61),
`planets/devices.c` (0.83), `planets/surface.c` (0.23),
`planets/generate/{gensol,gensyr,gensly,genvux,genorz,genthrad}.c`.
Each is a candidate for "p6014 logic is missing" bugs; run the audit after any
content/port change.

## HD presentation (partial)

In HD the canvas is 4x. The assembler emits p6014's own `hires4x` pack as the
`p6014-hd` addon (loaded last in HD builds), which fixes the intro/ending
slides, comm portraits, ship art and fonts.

Still **1x layout in 4x space**: MegaMod's `sis.c`/`status.c` and menu code own
the SIS geometry, while p6014's 4x SIS/menu art is laid out for p6014's own
geometry. Those ids are therefore excluded from `p6014-hd`
(`P6014_HD_EXCLUDE` in the assembler): the sidebar keeps MegaMod's coherent HD
art (including the Vindicator captain portrait) until p6014's `sis.c`,
`status.c` and menu drawing are ported. `tools/audit-campaign-gaps.py` lists
them under the story-layer review.
