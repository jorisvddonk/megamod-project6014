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
