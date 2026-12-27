#ifndef CAMPAIGN6014_COMPAT_H
#define CAMPAIGN6014_COMPAT_H

/*
 * Compatibility layer for Project 6014 campaign sources.
 *
 * p6014 calls into engine helpers that MegaMod reshaped over the years
 * (notably ActivateStarShip()). These declarations/constants mirror the
 * p6014 API so the campaign sources can be ported with minimal edits.
 */

#include "../../types.h"
#include "../races.h"
#include "../commglue.h"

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

#ifndef RES_STAT_SCALE
/* p6014's SIS code positions its status panel with this. p6014's own HD mode
 * scales by 3 (its hires art is ~3.1x), but the campaign uses MegaMod's HD
 * geometry (4x), so scale exactly like the rest of the screen. */
#define RES_STAT_SCALE(a) RES_SCALE (a)
#endif

#ifndef RES_SIS_SCALE
#define RES_SIS_SCALE(a) RES_SCALE (a)
#endif

#ifndef RES_CASE
#define RES_CASE(a,b,c) (RESOLUTION_FACTOR == 0 ? (a) : (RESOLUTION_FACTOR == 1 ? (b) : (c)))
#endif
/* p6014's SIS layout tables encode 1x/2x/3x (its HD art is ~3.1x); the
 * campaign renders those panels at MegaMod's 4x geometry, so the 3x value is
 * scaled by 4/3. Numeric arguments only - array/pointer tables keep RES_CASE. */
#define P6014_SIS_CASE(a,b,c) (RESOLUTION_FACTOR == 0 ? (a) \
        : (RESOLUTION_FACTOR == 1 ? (b) : ((c) * 4 / 3)))

/* p6014's full-window HD screens (outfit, shipyard) are the other case: they
 * were drawn for a 1074-pixel-wide window and MegaMod's is 972. The content
 * assembler scales that art by the same ratio (P6014_HD_RATIO), so a position
 * measured on p6014's HD screen goes through here. */
#define P6014_HD_POS(c) ((c) * 972 / 1074)
#define P6014_HD_CASE(a,b,c) (RESOLUTION_FACTOR == 0 ? (a) \
        : (RESOLUTION_FACTOR == 1 ? (b) : P6014_HD_POS (c)))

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

/* p6014 restart/font resources */
#define RESTART_PMAP_ANIM2X "graphics.newgame2x"
#define RESTART_PMAP_ANIM4X "graphics.newgame4x"
#define FALLBACK_TO1X_FONT "font.fallbackto1x"
#define FALLBACK_TO2X_FONT "font.fallbackto2x"
#define FALLBACK_TO4X_FONT "font.fallbackto4x"
extern BOOLEAN resFactorWasChanged;
extern BOOLEAN hires2xPackPresent;
extern BOOLEAN hires4xPackPresent;
extern volatile int MouseButtonDown;

#define MAINMENU_MUSIC "music.mainmenu1"

#define P6014_MAJOR_VERSION 0
#define P6014_MINOR_VERSION 2
#define P6014_PATCH_VERSION 1
#define P6014_EXTRA_VERSION ""

/* p6014 hyperspace/nav resources */
#define HYPERHOLES_MASK_PMAP_ANIM "graphics.hyperholes"
#define HYPERSUNS_MASK_PMAP_ANIM "graphics.hypersuns"
#define NPCBUBBLE_MASK_PMAP_ANIM "graphics.npcbubble"
#define ORZSPACE_MASK_PMAP_ANIM "graphics.orzspace"
#define ORZSPACEPORTAL_MASK_PMAP_ANIM "graphics.orzspaceportal"
#define SEGUE_ORZSPACEPORTAL_ANIM "graphics.segue_orzspaceportal"
#define ARISPACE_COLOR_TAB "colortable.quasispace"
#define ORZSPACE_COLOR_TAB "colortable.orzspace"

#define ARILOU_SPACE_X 438
#define ARILOU_SPACE_Y 6372

#define QUASISPACE_PORTALS_HYPERSPACE_ENDPOINTS \
	{ {4091, 7748}, {3184, 4906}, {9211, 6104}, {5673, 1207}, \
	  {1910, 926}, {8607, 151}, {50, 1647}, {6117, 4131}, \
	  {5658, 9712}, {2302, 3988}, {112, 9409}, {7752, 8906}, \
	  {368, 6332}, {9735, 3153}, {5850, 6213} }

extern FRAME hyperspacesuns;

/* p6014 Sol coordinates (from project6014 hyper.h) */
#define SOL_X  6752
#define SOL_Y  7450
#define PROCYON_X  5742
#define PROCYON_Y  8268

/* p6014's libs/graphics/font.c:font_DrawTracedText(). Campaign code calls
 * this instead of MegaMod's font_DrawTracedText(), whose filled-disc stroke
 * paints a solid black band behind pixel fonts (see compat.c). */
extern void p6014_draw_traced_text (TEXT *pText, Color text, Color trace);

extern COUNT ActivateStarShip (COUNT which_ship, SIZE state);
extern void p6014_selftest (void);
extern BOOLEAN p6014_init_starseed (void);
extern void p6014_apply_fleet_table (void);
/* p6014's default solar-system layout (see campaign6014/solsys_default.c). */
struct solarsys_state; struct planet_desc;
extern bool p6014_generate_default_planets (struct solarsys_state *);
extern bool p6014_generate_default_moons (struct solarsys_state *,
		struct planet_desc *);
extern void p6014_dump_all_systems (void);
extern void p6014_control_init (void);
/* Runs queued P6014_CONTROL commands on the game thread; called from
 * DoInput() once per frame. */
extern void p6014_control_poll (void);
/* Non-zero while the harness is driving a conversation: InitCommunication then
 * hails instead of segueing into an attack, so hostile races can be talked to. */
extern int p6014_control_force_hail (void);
/* Non-zero while a test has asked for "encounters off" (random hyperspace
 * encounters and in-system NPC fleets are then not spawned). */
extern int p6014_control_encounters_off (void);
/* Non-zero while a test run is muted (P6014_NO_AUDIO=1 or "audio off").
 * settings.c checks this before starting music, effects and speech. */
extern int p6014_control_audio_muted (void);
/* p6014 sis.c: Explorer fuel-gauge geometry used by outfit/shipyard. */
extern DWORD GetFTankCapacity (POINT *ppt);

extern FRAME p6014_nebulae_frame (void);
/* Look a game string up by its gamestrings.txt name. p6014 sources index
 * gamestrings numerically, but MegaMod's file has extra entries in several
 * sections, so numeric offsets drift; prefer names where a p6014 offset is
 * only known semantically. */
extern void p6014_log_gamestrings (void);
extern void p6014_ensure_gamestrings (void);
/* Star-search spheres on the starmap (p6014's triangul.c, missing from the
 * archive; reimplemented in campaign6014/triangul.c). */
extern void drawTriangulationSpheres (COUNT which_space, BOOLEAN orz_space,
		RECT *pClipRect, POINT mapOrigin, int zoomLevel);
/* Project 6014's own gamestrings table (loaded from p6014-gamestrings.txt).
 * Campaign sources were written against p6014's string layout, which differs
 * from MegaMod's; they use P6014_GAME_STRING() instead of GAME_STRING(). */
extern STRING P6014GameStrings;
#define P6014_GAME_STRING(i) \
	((UNICODE *) GetStringAddress (SetAbsStringTableIndex (P6014GameStrings, (i))))
extern const UNICODE *p6014_game_string (const char *name);
extern const UNICODE *p6014_game_string_or (const char *name, COUNT fallback);

/* Project 6014 conversation modules ported onto MegaMod's LOCDATA layout
 * (see tools/port-p6014-comm.py). Routed from init_race() in the campaign build. */
/* p6014 conversation sources take GraphicsLock around SIS updates.
 * MegaMod runs conversation animation in the main task, so a plain mutex
 * (created on demand) is enough to preserve the call structure. */
extern void *p6014_graphics_lock (void);
#define GraphicsLock p6014_graphics_lock ()

/* p6014 alliance-name helper (removed in MegaMod's commglue). */
#define ALLIANCE_NAME_BUFSIZE 256
extern void GetAllianceName (UNICODE *buf, RESPONSE_REF name_1);

/* Removed from MegaMod's commglue; p6014 uses it to disable a phrase. */
#define RESPONSE_TO_REF(R) (R)

/* p6014 mineral depletion rate (NE quadrant of the old quadrant). */
#define DEPLETION_RATE 0.1

/* p6014 planet shield flags (its plangen draws shield colour from these). */
#define BLUE_SHIELD     (1 << 0)
#define RED_SHIELD      (1 << 1)

/* p6014 global phrase indices (see NPCPhrase_cb in commglue.c). */
enum
{
	GLOBAL_PLAYER_NAME = -1000000,
	GLOBAL_SHIP_NAME,
	GLOBAL_PLAYER_LOCATION,

	GLOBAL_ALLIANCE_NAME,
	UNREASONABLE_NUMBER = GLOBAL_ALLIANCE_NAME + 1000,
};

extern LOCDATA *p6014_init_arilou_comm (void);
extern LOCDATA *p6014_init_druuge_comm (void);
extern LOCDATA *p6014_init_human_comm (void);
extern LOCDATA *p6014_init_ilwrath_comm (void);
extern LOCDATA *p6014_init_mycon_comm (void);
extern LOCDATA *p6014_init_pkunk_comm (void);
extern LOCDATA *p6014_init_rebel_yehat_comm (void);
extern LOCDATA *p6014_init_supox_comm (void);
extern LOCDATA *p6014_init_thradd_comm (void);
extern LOCDATA *p6014_init_umgah_comm (void);
extern LOCDATA *p6014_init_urquan_comm (void);
extern LOCDATA *p6014_init_utwig_comm (void);
extern LOCDATA *p6014_init_zoqfot_comm (void);
extern LOCDATA *p6014_init_androsynth_comm (void);
extern LOCDATA *p6014_init_lurg_comm (void);
extern LOCDATA *p6014_init_shofixticolony_comm (void);
extern LOCDATA *p6014_init_spathi_comm (void);
extern LOCDATA *p6014_init_syreenbase_comm (void);
extern LOCDATA *p6014_init_syreenhome_comm (void);
extern LOCDATA *p6014_init_transport_comm (void);
extern LOCDATA *p6014_init_yehatpkunk_comm (void);
extern LOCDATA *p6014_init_blackurq_comm (void);
extern LOCDATA *p6014_init_chmmr_comm (void);
extern LOCDATA *p6014_init_commander_comm (void);
extern LOCDATA *p6014_init_melnorme_comm (void);
extern LOCDATA *p6014_init_orz_comm (void);
extern LOCDATA *p6014_init_shofixti_comm (void);
extern LOCDATA *p6014_init_slyland_comm (void);
extern LOCDATA *p6014_init_slylandro_comm (void);
extern LOCDATA *p6014_init_spahome_comm (void);
extern LOCDATA *p6014_init_starbase_comm (void);
extern LOCDATA *p6014_init_syreen_comm (void);
extern LOCDATA *p6014_init_vux_comm (void);
extern LOCDATA *p6014_init_yehat_comm (void);
extern void SetGameStateByName (const char *name, BYTE val);
extern BYTE GetGameStateByName (const char *name);
LOCDATA *p6014_init_chmmr_comm (void);

/* Debug logging: append to $P6014_DEBUG_LOG or /tmp/p6014-debug.log. */
void p6014_log (const char *fmt, ...);
#define P6014_LOG(...) p6014_log (__VA_ARGS__)

const char *p6014_res_string (const char *key);

#if defined(__cplusplus)
}
#endif

/* p6014 SIS/explorer constants */
#define EXPLORER_STORAGE_BAY_CAPACITY 250
#define EXPLORER_MAX_FUEL_BARS 20
#define EXPLORER_FUEL_VOLUME_PER_ROW (EXPLORER_FUEL_CAPACITY / EXPLORER_MAX_FUEL_BARS)
#define SUPPORT_SHIP_PTS_1X \
	{3 + 0, 30 + (1 * 16)}, {3 + 42, 30 + (1 * 16)}, \
	{3 + 0, 30 + (0 * 16)}, {3 + 42, 30 + (0 * 16)}, \
	{3 + 0, 30 + (5 * 16)}, {3 + 42, 30 + (5 * 16)}
#define SUPPORT_SHIP_PTS_2X \
	{2 + 0, 30 + (1 * 20)}, {2 + 44, 30 + (1 * 20)}, \
	{2 + 0, 30 + (0 * 16)}, {2 + 44, 30 + (0 * 16)}, \
	{2 + 0, 30 + (5 * 16 + 2)}, {2 + 44, 30 + (5 * 16 + 2)}
#define SUPPORT_SHIP_PTS_4X \
	{3 + 0, 30 + (1 * 20)}, {3 + 42, 30 + (1 * 20)}, \
	{3 + 0, 30 + (0 * 16)}, {3 + 42, 30 + (0 * 16)}, \
	{3 + 0, 30 + (5 * 16 + 2)}, {3 + 42, 30 + (5 * 16 + 2)}
#define PC_EXPLORER_CREW_COLOR_TABLE \
	{ BUILD_COLOR (MAKE_RGB15_INIT (0x00, 0x07, 0x00), 0x65), \
	  BUILD_COLOR (MAKE_RGB15_INIT (0x00, 0x10, 0x00), 0x65), \
	  BUILD_COLOR (MAKE_RGB15_INIT (0x00, 0x18, 0x00), 0x65), \
	  BUILD_COLOR (MAKE_RGB15_INIT (0x0A, 0x1E, 0x09), 0x65) }

#ifndef ENABLE_NON_EUCLIDEAN_ORZ_SPACE
#define ENABLE_NON_EUCLIDEAN_ORZ_SPACE 1
#endif

#define STARBASE_PROCYON_ANIM "graphics.starbase_procyon"
#define STARBASE_GAIA_ANIM "graphics.starbase_gaia"

#endif /* CAMPAIGN6014_COMPAT_H */
