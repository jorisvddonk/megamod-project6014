# Project 6014 campaign sources (staged)

These files are the **Project 6014 campaign layer**, staged here for the
`P6014_CAMPAIGN` build. Currently compiled: `plandata.c`, `gendef.c`, `compat.c`, `galaxy.c`, `credits.c` and the Lurg/Orz-portal/Shofixti-colony/Slave-Race generators
(see `Makeinfo`); the rest are kept versioned so the port can proceed file by
file without re-extracting the archive each time.

Source of truth: `jorisvddonk/project6014` (`sc2/src/uqm`).

| file | status / notes |
|---|---|
| `gendef.h` | p6014 star index enum (53 entries) replacing MegaMod's. MegaMod-only ids are documented as unsupported. |
| `plandata.c` | p6014 `starmap_array` (503 stars), element/planet tables; adds an empty `constell_array` shim because MegaMod's `restart.c` expects the symbol. |
| `gendef.c` | p6014 system-index -> generator dispatch. |
| `generate/genlurg.c`, `genshocrash.c`, `genshofixticolony.c`, `genslaverace.c`, `genhint1.c`, `genhint2.c`, `genorzspaceportal.c` | p6014-only systems. Depend on `ActivateStarShip`/`SPHERE_TRACKING`/`InitCommunication` and p6014 states; need the campaign compat layer first. |

## Before enabling them in the build

1. Swap the enum: `src/uqm/gendef.h` should include `campaign6014/gendef.h`
   under `#ifdef P6014_CAMPAIGN`.
2. Provide a campaign `starmap.c` (or guards): MegaMod's plot/seeding/quasispace
   layer assumes MegaMod star ids and constellations; p6014 has neither.
3. Replace/guard the MegaMod-only star references in `hyper.c`, `galaxy.c`,
   `build.c`, `globdata.c`, `gameev.c`, `starmap.c` (see `CAMPAIGN.md`).
4. Add the compat functions used by the campaign generators
   (`ActivateStarShip` variants, `SPHERE_TRACKING` constants) and the p6014
   story states they set.
