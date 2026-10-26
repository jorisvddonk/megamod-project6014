#ifndef CAMPAIGN6014_COMPAT_H
#define CAMPAIGN6014_COMPAT_H

/*
 * Compatibility layer for Project 6014 campaign sources.
 *
 * p6014 calls into engine helpers that MegaMod reshaped over the years
 * (notably ActivateStarShip()). These declarations/constants mirror the
 * p6014 API so the campaign sources can be ported with minimal edits.
 */

#include "types.h"
#include "races.h"

#if defined(__cplusplus)
extern "C" {
#endif

/* Possible values for the 'state' argument of ActivateStarShip(). */
#define SET_ALLIED           0
#define SET_NOT_ALLIED      -1
#define CHECK_ALLIANCE      -2
#define REMOVE_BUILT        -3
#define ESCORT_WORTH        -4
#define SPHERE_KNOWN        -5
#define SPHERE_TRACKING     -6
#define ESCORTING_FLAGSHIP  -7
#define FEASIBILITY_STUDY   -8
#define SPHERE_INITIAL      -9

/* RU ship cost table indexed by RACE_ID (p6014 values). */
#define RACE_SHIP_COST \
	1600, 3000, 1100, 2300, 2000, 500, 1800, 1600, 1000, 2200, \
	1200, 2300, 3600, 1700, 1000, 2100, 4400, 700, 3000, 600, \
	1300, 3000, 1900, 2800, 1800, 2200, 1600, 2000, 3000, 3000, \
	2300, 0

#ifndef RES_CASE
#define RES_CASE(a,b,c) (RESOLUTION_FACTOR == 0 ? (a) : (RESOLUTION_FACTOR == 1 ? (b) : (c)))
#endif

/* p6014 32-bit game-state helpers */
/* MegaMod stores states by name; p6014's 32-bit accessors were used for
 * battle-group refs that fit in the 8-bit state anyway. */
#define GET_GAME_STATE_32(n) getGameStateUint (#n)
#define SET_GAME_STATE_32(n,v) setGameStateUint (#n, (DWORD)(v))

/* p6014 explorer capacities */
#define EXPLORER_CREW_CAPACITY 50
#define EXPLORER_FUEL_CAPACITY (200 * FUEL_TANK_SCALE)

/* p6014 WHICH_SHIP_PLAYER_HAS values */
#define CHMMR_EXPLORER_SHIP 0
#define PRECURSOR_SERVICE_VEHICLE 1
#define PRECURSOR_BATTLESHIP 2

/* p6014 Sol coordinates (from project6014 hyper.h) */
#define SOL_X  6752
#define SOL_Y  7450
#define PROCYON_X  5742
#define PROCYON_Y  8268

extern COUNT ActivateStarShip (COUNT which_ship, SIZE state);
extern void p6014_selftest (void);

#if defined(__cplusplus)
}
#endif

#endif /* CAMPAIGN6014_COMPAT_H */
