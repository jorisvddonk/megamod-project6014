/*
 * Project 6014 campaign: direct control socket.
 *
 * Development aid: lets an external process drive the game without OS input
 * automation (macOS blocks synthetic CGEvents for unsigned binaries). A line
 * based protocol over a unix domain socket injects normal SDL key events into
 * the game's own event queue, so the entire input path is exercised.
 *
 * Enabled with P6014_CONTROL=1; socket path from P6014_CONTROL_SOCKET
 * (default /tmp/p6014-input.sock).
 *
 * Commands (one per line):
 *   key <name>     press+release (name = Return, Escape, Right, Down, a, 1, ...)
 *   down <name>    press and hold
 *   up <name>      release
 *   keycode <n>    press+release by SDLK value
 *   sleep <ms>     pause in the server thread (keeps ordering)
 *   shot           save a PNG to $UQM_SCR_SHOT_DIR
 *   quit           post SDL_QUIT
 *
 * Campaign build only (P6014_CAMPAIGN). These change game state, so they are
 * queued by the socket thread and executed on the game thread at the start of
 * the next frame (p6014_control_poll(), called from DoInput()):
 *   goto planet <n>   put the flagship in orbit of planet <n> (1-based, the
 *                     numbering the SIS title shows) and start the planet /
 *                     orbit encounter, as if the player had flown there
 *   goto star <x> <y> send the flagship to universe (starmap) coordinates
 *                     <x> <y>. x/y are the numbers the SIS readout shows times
 *                     ten ("574.2 : 826.8" is 5742 8268): the starmap's own
 *                     universe units, NOT the raw log= values (log = universe
 *                     * 64 in HD builds, Y inverted). If the coords are exactly
 *                     a star, that system is entered (what flying into it does).
 *                     From a solar system the jump uses the engine's own route:
 *                     set GLOBAL(autopilot), raise END_INTERPLANETARY and put
 *                     doInstantMove in debugHook, exactly like the starmap's
 *                     bubble warp. Starcon calls the hook after the system is
 *                     torn down, so the teardown cannot undo the position. If a
 *                     solarsys menu (SIS/starmap/new-game setup) is swallowing
 *                     the request the harness presses Escape and logs each nudge.
 *                     Ignored in starbase/outfit/shipyard/comm/planet/orbit
 *                     screens (leave them first) and while in orbit.
 *   goto system <name> same jump, target picked by star name (case-insensitive
 *                     exact, cluster-name or prefix match, spaces allowed:
 *                     "delta gorno", "procyon"). Unknown or ambiguous names are
 *                     logged and ignored (ambiguity lists candidates).
 *   encounters on|off test switch, default on. While off, random hyperspace
 *                     encounters and in-system NPC fleets are not spawned.
 *                     Encounters the test asks for (goto planet, the
 *                     starbase trigger) are unaffected.
 *   audio on|off      mute/unmute music, effects and speech for this run.
 *                     P6014_NO_AUDIO=1 in the environment does the same at
 *                     startup (and "audio on" overrides it for the run).
 *   save <slot>       write engine save slot 80+<slot> (0-9) without the naming
 *                     dialog: $UQM_CONFIG_DIR/save/uqmsave.8N. The path is
 *                     logged. Slots the save menu lists (0-49, quicksave 50)
 *                     are never touched. P6014_TEST_SLOT_BASE moves the base.
 *   load <slot>       load that save through LoadGame() and raise CHECK_LOAD,
 *                     exactly like the load menu (the current screen unwinds
 *                     and Starcon re-enters at NextActivity)
 *   saves             list slots 0-9 with name, year, activity and star
 *   state             log the activity, space, ship/star coords, star name,
 *                     screen=<current screen>, menu=<its menu entry>, flags.
 *                     There is no reply channel; read the debug log.
 *   until <key> <cond> [args] [max] [interval] [warn]
 *                     press <key> until <cond> holds (default 10 presses,
 *                     300 ms apart); stops as soon as it matches. Exhausting
 *                     the presses logs and aborts like assert, unless "warn"
 *                     is the last word. Text conditions (named/menu) take the
 *                     rest of the line, so they cannot take max/interval.
 *   menu <entry> [warn]  press Up/Down until the starbase menu entry is
 *                     selected (talk, outfit, shipyard, depart; or 0-3).
 *                     Never confirms: follow with "select".
 *   select            press Return once (confirm the selected entry)
 *
 * Blocking helpers (campaign build; the socket thread waits, so the next line
 * is not read until the condition holds or the timeout expires):
 *   await ip|hyperspace|quasispace|orbit|ready|encounter [ms]
 *   await planet <n> [ms]               (orbit planet number)
 *   await star <x> <y> [ms]             (ship position, universe coords, 60)
 *   await at|system <x> <y> [ms]        (in a system whose star is at x y)
 *   await named <name> [ms]             (current star name, prefix; "gorno")
 *   await menu <entry> [ms]             (starbase entry name/number)
 *   await starbase|comm|outfit|shipyard|orbitmenu|planet|melee|battle
 *         |starmap|solarsys|save|load|mainmenu [ms]
 *   await engine <n> [ms]               (CurStarDescPtr->Index, diagnostic)
 *   assert <same conditions>
 * Any condition may be negated with a "no-" prefix (no-orbit, no-starbase,
 * no-encounter, ...). Await defaults to a 20 s timeout and logs the match or
 * the timeout with the state it saw. Assert fails fast: it logs
 * "ASSERT FAILED" and aborts the process (SIGABRT, which the campaign crash
 * handler turns into a backtrace), so a broken expectation stops the run
 * instead of letting it sit there.
 */

#ifdef P6014_CAMPAIGN
#include "campaign6014/compat.h"
#define CONTROL_SDL_INCLUDE SDL_INCLUDE(SDL.h)
#define control_log p6014_log
#else
/* Also available in non-campaign builds as a dev aid (screen capture). */
#include "libs/log.h"
#define CONTROL_SDL_INCLUDE <SDL.h>
#define control_log(...) log_add (log_User, __VA_ARGS__)
#endif

#include CONTROL_SDL_INCLUDE

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#ifdef P6014_CAMPAIGN
/* Game state touched by the automation commands. Only the campaign build has
 * these; the classic build keeps the key-injection behaviour alone. */
#include "build.h"
#include "comm.h"
#include "commglue.h"
#include "gamestr.h"
#include "gameopt.h"
#include "globdata.h"
#include "planets/planets.h"
#include "save.h"
#include "state.h"
#include "screen.h"
#include "settings.h"
#include "starbase.h"
#include "starmap.h"
#include "units.h"
#include "uqmdebug.h"
#include "velocity.h"
#endif

static void
p6014_control_push (Uint32 type, SDL_Keycode sym)
{
	SDL_Event ev;

	memset (&ev, 0, sizeof ev);
	ev.type = type;
	ev.key.type = type;
	ev.key.state = (type == SDL_KEYDOWN) ? SDL_PRESSED : SDL_RELEASED;
	ev.key.keysym.sym = sym;
	ev.key.keysym.scancode = SDL_GetScancodeFromKey (sym);
	{
		int rc = SDL_PushEvent (&ev);

		if (rc < 0)
			control_log ("control: SDL_PushEvent(%d) failed: %s",
					(int) sym, SDL_GetError ());
	}
}

static SDL_Keycode
p6014_control_lookup (const char *name)
{
	static const struct { const char *name; SDL_Keycode sym; } keys[] = {
		{ "Return", SDLK_RETURN }, { "Enter", SDLK_RETURN },
		{ "Escape", SDLK_ESCAPE }, { "Esc", SDLK_ESCAPE },
		{ "Space", SDLK_SPACE }, { "Tab", SDLK_TAB },
		{ "Backspace", SDLK_BACKSPACE }, { "Delete", SDLK_DELETE },
		{ "Left", SDLK_LEFT }, { "Right", SDLK_RIGHT },
		{ "Up", SDLK_UP }, { "Down", SDLK_DOWN },
		{ "Home", SDLK_HOME }, { "End", SDLK_END },
		{ "PageUp", SDLK_PAGEUP }, { "PageDown", SDLK_PAGEDOWN },
		{ "F1", SDLK_F1 }, { "F2", SDLK_F2 }, { "F3", SDLK_F3 },
		{ "F4", SDLK_F4 }, { "F5", SDLK_F5 }, { "F6", SDLK_F6 },
		{ "F7", SDLK_F7 }, { "F8", SDLK_F8 }, { "F9", SDLK_F9 },
		{ "F10", SDLK_F10 }, { "F11", SDLK_F11 }, { "F12", SDLK_F12 },
	};
	size_t i;

	for (i = 0; i < sizeof keys / sizeof keys[0]; ++i)
		if (strcasecmp (keys[i].name, name) == 0)
			return keys[i].sym;

	if (strlen (name) == 1)
	{
		char c = name[0];

		if (c >= 'a' && c <= 'z')
			return SDLK_a + (c - 'a');
		if (c >= 'A' && c <= 'Z')
			return SDLK_a + (c - 'A');
		if (c >= '0' && c <= '9')
			return SDLK_0 + (c - '0');
		if (c == ' ')
			return SDLK_SPACE;
	}

	return (SDL_Keycode) strtol (name, NULL, 0);
}

#ifdef P6014_CAMPAIGN
/* ---- automation commands ------------------------------------------------
 * Everything below runs on the game thread. The socket thread only hands
 * over small value-only commands through a mutex protected ring buffer, so
 * no game state is ever read or written off the main thread.
 */

enum
{
	CTL_NONE = 0,
	CTL_GOTO_PLANET,
	CTL_GOTO_STAR,
	CTL_GOTO_SYSTEM,
	CTL_ENCOUNTERS,
	CTL_AUDIO,
	CTL_STATE,
	CTL_SAVE,
	CTL_LOAD,
	CTL_SAVES,
	CTL_COMM
};

#define CTL_QUEUE_LEN 64
#define CTL_TEXT_LEN 64

/* Save slots used by "save"/"load": 0-9 map to engine slots 80-89, which the
 * save/load menu never scans (it shows 0-49 plus quicksave 50), so a test can
 * never overwrite a player's save. The base is overridable so two harness runs
 * sharing a config dir do not fight over the same files. */
#define CTL_TEST_SLOTS 10
static int ctl_test_slot_base = 80;

typedef struct
{
	int op;
	int a;
	int b;
	char text[CTL_TEXT_LEN];
} CTL_COMMAND;

static CTL_COMMAND ctl_queue[CTL_QUEUE_LEN];
static int ctl_head, ctl_tail, ctl_used;
static pthread_mutex_t ctl_queue_lock = PTHREAD_MUTEX_INITIALIZER;
/* Random spawns are allowed unless a test turns them off; a normal run never
 * sets P6014_CONTROL, so this is always on for players. */
static int ctl_encounters_enabled = 1;

/* Current screen, written by the screen input functions (screen.h) on the game
 * thread and copied into the snapshot. `ctl_menu` is that screen's own menu
 * index (starbase entry, outfit state), -1 when it has none. */
static int ctl_screen = P6014_SCREEN_UNKNOWN;
static int ctl_menu = -1;
static int ctl_enabled;         /* P6014_CONTROL is set */
static int ctl_last_slot = -1;  /* last "save"/"load" slot number (0-9) */

/* A star jump requested from a solar system is handed to the engine the same
 * way the starmap's bubble warp does it: the system is told to end, and the
 * move itself is installed in debugHook, which Starcon calls once the system
 * has been torn down. `ctl_jump_active` only drives the watchdog/nudge code. */
static int ctl_jump_active;
static int ctl_jump_x, ctl_jump_y;
static int ctl_jump_wait;       /* frames spent waiting for the system to end */
static int ctl_jump_nudges;     /* Escape presses sent to a stuck menu */
static int ctl_escape_down;     /* an Escape press still needs its release */

/* Audio mute for test runs: P6014_NO_AUDIO=1 at startup or "audio off". */
static int ctl_audio_mute;

static void ctl_instant_move (void);


static void
ctl_enqueue (int op, int a, int b, const char *text)
{
	pthread_mutex_lock (&ctl_queue_lock);
	if (ctl_used >= CTL_QUEUE_LEN)
	{
		pthread_mutex_unlock (&ctl_queue_lock);
		control_log ("control: command queue full, dropping command %d", op);
		return;
	}
	ctl_queue[ctl_tail].op = op;
	ctl_queue[ctl_tail].a = a;
	ctl_queue[ctl_tail].b = b;
	ctl_queue[ctl_tail].text[0] = '\0';
	if (text && *text)
	{
		strncpy (ctl_queue[ctl_tail].text, text, CTL_TEXT_LEN - 1);
		ctl_queue[ctl_tail].text[CTL_TEXT_LEN - 1] = '\0';
	}
	ctl_tail = (ctl_tail + 1) % CTL_QUEUE_LEN;
	++ctl_used;
	pthread_mutex_unlock (&ctl_queue_lock);
}

static int
ctl_dequeue (int *op, int *a, int *b, char *text)
{
	int have;

	pthread_mutex_lock (&ctl_queue_lock);
	have = (ctl_used > 0);
	if (have)
	{
		*op = ctl_queue[ctl_head].op;
		*a = ctl_queue[ctl_head].a;
		*b = ctl_queue[ctl_head].b;
		strncpy (text, ctl_queue[ctl_head].text, CTL_TEXT_LEN - 1);
		text[CTL_TEXT_LEN - 1] = '\0';
		ctl_head = (ctl_head + 1) % CTL_QUEUE_LEN;
		--ctl_used;
	}
	pthread_mutex_unlock (&ctl_queue_lock);

	return have;
}

int
p6014_control_encounters_off (void)
{
	return !ctl_encounters_enabled;
}

/* settings.c asks this before starting music / effects / speech, so a muted
 * test run stays silent even if the game state (glob_flags) is reloaded. */
int
p6014_control_audio_muted (void)
{
	return ctl_audio_mute;
}

/* ---- current screen (screen.h) ----------------------------------------- */

void
p6014_control_screen (int screen, int entry)
{
	if (!ctl_enabled)
		return; /* a normal run does not pay for any of this */
	ctl_screen = screen;
	ctl_menu = entry;
}

const char *
p6014_control_screen_name (int screen)
{
	switch (screen)
	{
		case P6014_SCREEN_MAINMENU:    return "mainmenu";
		case P6014_SCREEN_SOLARSYS:    return "solarsys";
		case P6014_SCREEN_HYPERSPACE:  return "hyperspace";
		case P6014_SCREEN_STARMAP:     return "starmap";
		case P6014_SCREEN_STARBASE:    return "starbase";
		case P6014_SCREEN_OUTFIT:      return "outfit";
		case P6014_SCREEN_SHIPYARD:    return "shipyard";
		case P6014_SCREEN_COMM:        return "comm";
		case P6014_SCREEN_ORBITMENU:   return "orbitmenu";
		case P6014_SCREEN_PLANET:      return "planet";
		case P6014_SCREEN_MELEE:       return "melee";
		case P6014_SCREEN_BATTLE:      return "battle";
		case P6014_SCREEN_SAVE:        return "save";
		case P6014_SCREEN_LOAD:        return "load";
		case P6014_SCREEN_SETUP:       return "setup";
		default:                       return "unknown";
	}
}

/* Starbase menu entries (starbase.h enum: 0..3). These are the names "menu",
 * "await menu <name>" and the bare conditions use. */
static const char *const ctl_starbase_entries[] =
{
	"talk", "outfit", "shipyard", "depart"
};

static const char *
ctl_starbase_entry_name (int entry)
{
	if (entry < 0
			|| entry >= (int) (sizeof ctl_starbase_entries
					/ sizeof ctl_starbase_entries[0]))
		return "?";
	return ctl_starbase_entries[entry];
}

static int
ctl_starbase_entry_index (const char *name)
{
	int i;

	for (i = 0; i < (int) (sizeof ctl_starbase_entries
			/ sizeof ctl_starbase_entries[0]); ++i)
		if (strcasecmp (ctl_starbase_entries[i], name) == 0)
			return i;
	if (strcasecmp (name, "commander") == 0)
		return TALK_COMMANDER;
	if (strcasecmp (name, "base") == 0)
		return DEPART_BASE;
	return -1;
}


static const char *
ctl_activity_name (ACTIVITY act)
{
	switch (LOBYTE (act))
	{
		case SUPER_MELEE:       return "super-melee";
		case IN_LAST_BATTLE:    return "last-battle";
		case IN_ENCOUNTER:      return "encounter";
		case IN_HYPERSPACE:     return "hyperspace";
		case IN_INTERPLANETARY: return "interplanetary";
		case WON_LAST_BATTLE:   return "won-last-battle";
		case IN_QUASISPACE:     return "quasispace";
		case IN_PLANET_ORBIT:   return "planet-orbit";
		case IN_STARBASE:       return "starbase";
		default:                return "unknown";
	}
}

static void
ctl_add_flag (char *buf, size_t size, ACTIVITY act, ACTIVITY flag,
		const char *name)
{
	size_t len;

	if (!(act & flag))
		return;
	len = strlen (buf);
	if (len >= size - 1)
		return;
	snprintf (buf + len, size - len, "%s%s", len ? "," : "", name);
}

/* The engine's own identity of the current star system: CurStarDescPtr->Index,
 * the *_DEFINED id from gendef.h used by the generators, the starbase art and
 * conversations (17 = Procyon/CHMMR_DEFINED), or -1 outside a system. This is
 * not the position in star_array (that is a seeded, name-independent order and
 * is meaningless to tests). */
static int
ctl_system_index (void)
{
	return CurStarDescPtr ? (int) CurStarDescPtr->Index : -1;
}

/* goto planet <n>: put the flagship next to planet <n> and let the normal
 * flight loop take over, exactly as a collision with that planet would. */
static void
ctl_goto_planet (int n)
{
	SOLARSYS_STATE *ss = pSolarSysState;
	COUNT planets;

	if (GLOBAL (CurrentActivity) & (CHECK_ABORT | CHECK_LOAD))
	{
		control_log ("control: goto planet %d ignored: abort/load pending",
				n);
		return;
	}
	if (LOBYTE (GLOBAL (CurrentActivity)) != IN_INTERPLANETARY || ss == NULL)
	{
		control_log ("control: goto planet %d ignored: not in a solar system"
				" (activity=0x%04x)", n,
				(unsigned) GLOBAL (CurrentActivity));
		return;
	}
	if (ss->InOrbit)
	{
		control_log ("control: goto planet %d ignored: already in orbit", n);
		return;
	}
	planets = ss->SunDesc[0].NumPlanets;
	if (n < 1 || n > (int) planets)
	{
		control_log ("control: goto planet %d ignored: this system has %d"
				" planet(s), 1-%d", n, (int) planets, (int) planets);
		return;
	}

	if (ctl_jump_active)
	{	// a newer command wins over a star jump that has not landed yet
		ctl_jump_active = 0;
		if (debugHook == ctl_instant_move)
			debugHook = NULL;
		control_log ("control: goto planet %d: cancelled the pending star"
				" jump", n);
	}

	// Same state CheckShipLocation() leaves behind when the flagship runs into
	// a planet: enterOrbital() sets the orbital description and InOrbit, and
	// DoIpFlight() calls EnterPlanetOrbit() on the next frame.
	// Note: when invoked from another planet's inner-system view, the inner
	// system is torn down for us, so the "where I came from" bookkeeping
	// (ip_planet/ip_location) still describes the old system; the orbit itself
	// and the later exit work, but the exit position is approximate. Prefer
	// calling this from the outer view.
	ZeroVelocityComponents (&GLOBAL (velocity));
	ss->pOrbitalDesc = &ss->PlanetDesc[n - 1];
	ss->InOrbit = TRUE;
	control_log ("control: goto planet %d: entering orbit (engine=%d,"
			" ip_planet=%d)", n, ctl_system_index (),
			(int) GLOBAL (ip_planet));
}

/* Apply the pending destination with the engine's own instant move: it sets
 * the hyperspace position from GLOBAL(autopilot) and, if the destination is
 * exactly a star, enters that system (exactly like flying into the star).
 * Used directly in hyperspace and, from a solar system, via debugHook once the
 * system has been torn down (same route as the starmap's bubble warp). */
static void
ctl_instant_move (void)
{
	ctl_jump_active = 0; /* this is the landing: stop the watchdog/nudges */
	doInstantMove ();
	control_log ("control: jump landed: universe=(%d,%d) log=(%d,%d)"
			" system=%s%s", (int) LOGX_TO_UNIVERSE (GLOBAL_SIS (log_x)),
			(int) LOGY_TO_UNIVERSE (GLOBAL_SIS (log_y)),
			(int) GLOBAL_SIS (log_x), (int) GLOBAL_SIS (log_y),
			(GLOBAL (CurrentActivity) & START_INTERPLANETARY)
			? "entering" : "hyperspace",
			(GLOBAL (CurrentActivity) & START_INTERPLANETARY)
			? " the system at those coordinates" : "");
}

/* Jump to a universe (starmap) coordinate. Shared by "goto star" and
 * "goto system"; x/y are the numbers the SIS shows times ten ("574.2 : 826.8"
 * is 5742 8268), i.e. the starmap's own universe units. */
static void
ctl_jump_to (int x, int y, const char *what)
{
	ACTIVITY act = GLOBAL (CurrentActivity);

	if (act & (CHECK_ABORT | CHECK_LOAD))
	{
		control_log ("control: %s ignored: abort/load pending", what);
		return;
	}
	if (x < 0 || x > MAX_X_UNIVERSE || y < 0 || y > MAX_Y_UNIVERSE)
	{
		control_log ("control: %s ignored: coordinates must be 0-%d"
				" (got %d %d)", what, MAX_X_UNIVERSE, x, y);
		return;
	}

	/* A jump only makes sense from flight. From a menu owned by the solar
	 * system (starmap, new-game setup) the watchdog presses Escape; from the
	 * starbase/planet screens leaving is the screen's own business (depart,
	 * take off), and forcing CHECK_LOAD underneath it loses the jump. */
	if (ctl_screen == P6014_SCREEN_STARBASE
			|| ctl_screen == P6014_SCREEN_OUTFIT
			|| ctl_screen == P6014_SCREEN_SHIPYARD
			|| ctl_screen == P6014_SCREEN_COMM
			|| ctl_screen == P6014_SCREEN_PLANET
			|| ctl_screen == P6014_SCREEN_ORBITMENU
			|| ctl_screen == P6014_SCREEN_LOAD
			|| ctl_screen == P6014_SCREEN_SAVE)
	{
		control_log ("control: %s ignored: screen=%s; leave that screen first"
				" (depart/take off/end conversation)", what,
				p6014_control_screen_name (ctl_screen));
		return;
	}

	if (LOBYTE (act) == IN_INTERPLANETARY)
	{
		if (pSolarSysState == NULL)
		{
			control_log ("control: %s ignored: no solar system state", what);
			return;
		}
		if (pSolarSysState->InOrbit)
		{
			control_log ("control: %s ignored: in orbit, leave the planet"
					" first", what);
			return;
		}
		/* Exactly DoBubbleWarp(): set the course, end the system, and install
		 * doInstantMove in debugHook. Starcon calls the hook after the system
		 * is gone, so the teardown cannot overwrite the position, and a star
		 * at the destination is entered through the normal START_INTERPLANETARY
		 * path. TODO: the bubble warp also charges fuel; tests should not. */
		GLOBAL (autopilot.x) = x;
		GLOBAL (autopilot.y) = y;
		ZeroVelocityComponents (&GLOBAL (velocity));
		GLOBAL (CurrentActivity) |= END_INTERPLANETARY;
		debugHook = ctl_instant_move;
		ctl_jump_active = 1;
		ctl_jump_x = x;
		ctl_jump_y = y;
		ctl_jump_wait = 0;
		ctl_jump_nudges = 0;
		control_log ("control: %s: destination (%d,%d) set, leaving the system",
				what, x, y);
		return;
	}

	if (LOBYTE (act) != IN_HYPERSPACE)
	{
		control_log ("control: %s ignored: not in hyperspace (activity=0x%04x)",
				what, (unsigned) act);
		return;
	}
	if (GET_GAME_STATE (ARILOU_SPACE_SIDE) > 1
			|| GET_GAME_STATE (ORZ_SPACE_SIDE) > 1)
	{
		control_log ("control: %s ignored: in quasispace/orz space,"
				" coordinates differ", what);
		return;
	}

	if (ctl_jump_active && debugHook == ctl_instant_move)
		debugHook = NULL; /* supersede a star jump that has not landed yet */
	ctl_jump_active = 0;
	GLOBAL (autopilot.x) = x;
	GLOBAL (autopilot.y) = y;
	ctl_instant_move ();
}

/* Star name -> star index. Returns 2 for an exact full-name match, 1 for an
 * exact cluster-name match (query without the "Delta"/"Alpha" prefix), 0 for a
 * case-insensitive prefix match, -1 for no match. Names come from
 * GetClusterName(), the same source the F6 star search and the SIS use. */
static int
ctl_star_name_match (int i, const char *query)
{
	UNICODE full[128];
	const UNICODE *cluster;

	GetClusterName (&star_array[i], full);
	if (!full[0])
		return -1;
	cluster = GAME_STRING (star_array[i].Postfix);

	if (strcasecmp (full, query) == 0)
		return 2;
	if (cluster && *cluster && strcasecmp (cluster, query) == 0)
		return 1;
	if (strncasecmp (full, query, strlen (query)) == 0)
		return 0;
	if (cluster && *cluster
			&& strncasecmp (cluster, query, strlen (query)) == 0)
		return 0;

	return -1;
}

static void
ctl_goto_system (const char *raw)
{
	char query[CTL_TEXT_LEN];
	const char *p;
	size_t len, n;
	int rank, i, hit, hits;

	/* copy the name, collapse runs of spaces and trim the ends, so
	 * "  Delta   Gorno " and "delta gorno" are the same query */
	for (p = raw, n = 0; *p && n < sizeof query - 1; ++p)
	{
		if (*p == ' ' || *p == '\t')
		{
			if (n > 0 && query[n - 1] != ' ')
				query[n++] = ' ';
		}
		else
			query[n++] = *p;
	}
	while (n > 0 && query[n - 1] == ' ')
		--n;
	query[n] = '\0';

	/* a quoted name works too */
	len = strlen (query);
	if (len >= 2 && query[0] == '"' && query[len - 1] == '"')
	{
		memmove (query, query + 1, len - 2);
		query[len - 2] = '\0';
	}
	if (!query[0])
	{
		control_log ("control: usage: goto system <name>");
		return;
	}

	for (rank = 2; rank >= 0; --rank)
	{
		hit = -1;
		hits = 0;
		for (i = 0; i < NUM_SOLAR_SYSTEMS; ++i)
		{
			if (ctl_star_name_match (i, query) == rank)
			{
				if (hits == 0)
					hit = i;
				++hits;
			}
		}

		if (hits == 1)
		{
			char what[64];
			UNICODE full[128];

			GetClusterName (&star_array[hit], full);
			snprintf (what, sizeof what, "goto system %s", query);
			control_log ("control: goto system \"%s\" -> \"%s\" (%d,%d)"
					" engine=%d", query, (const char *) full,
					(int) star_array[hit].star_pt.x,
					(int) star_array[hit].star_pt.y,
					(int) star_array[hit].Index);
			ctl_jump_to ((int) star_array[hit].star_pt.x,
					(int) star_array[hit].star_pt.y, what);
			return;
		}
		if (hits > 1)
		{
			UNICODE full[128];
			int shown = 0;

			control_log ("control: goto system \"%s\" ignored: ambiguous"
					" (%d matches), e.g.", query, hits);
			for (i = 0; i < NUM_SOLAR_SYSTEMS && shown < 4; ++i)
			{
				if (ctl_star_name_match (i, query) != rank)
					continue;
				GetClusterName (&star_array[i], full);
				control_log ("control:   candidate \"%s\" (%d,%d)",
						(const char *) full,
						(int) star_array[i].star_pt.x,
						(int) star_array[i].star_pt.y);
				++shown;
			}
			return;
		}
	}

	control_log ("control: goto system \"%s\" ignored: no such star", query);
}

/* ---- audio mute -------------------------------------------------------- */

static void
ctl_audio_set (int mute, const char *why)
{
	ctl_audio_mute = mute;
	if (mute)
	{
		/* glob_flags is what PlayMusic()/PlaySoundEffect() look at; the
		 * settings screen reads it too. */
		GLOBAL (glob_flags) |= MUSIC_DISABLED | SOUND_DISABLED;
		StopMusic ();
		StopSound ();
		SetMusicVolume (0); /* silence a track that started before the mute */
	}
	else
	{
		GLOBAL (glob_flags) &= ~(MUSIC_DISABLED | SOUND_DISABLED);
	}
	control_log ("control: audio %s (%s)", mute ? "off" : "on", why);
}

/* Keep the mute sticky: InitGameStructures() and save game loads reset
 * glob_flags. P6014_NO_AUDIO is read once in p6014_control_init(). */
static void
ctl_audio_tick (void)
{
	if (!ctl_audio_mute)
		return;
	if ((GLOBAL (glob_flags) & (MUSIC_DISABLED | SOUND_DISABLED))
			!= (MUSIC_DISABLED | SOUND_DISABLED))
		ctl_audio_set (1, "re-applied after game state reset");
}

/* ---- save/load for isolated tests --------------------------------------
 * Drives the engine's own SaveGame()/LoadGame() with a slot number, so the
 * naming dialog and the pick menu are skipped. Slots 0-9 map to engine slots
 * 80-89 ("uqmsave.80" .. "uqmsave.89" under $UQM_CONFIG_DIR/save/), which the
 * save/load UI never lists. Load reproduces what the load menu does: the game
 * state is replaced immediately and CHECK_LOAD is raised so the current screen
 * unwinds and Starcon2Main re-enters at NextActivity.
 */

static void
ctl_save_path (char *buf, size_t size, int engine_slot)
{
	const char *dir = getenv ("UQM_SAVE_DIR");

	snprintf (buf, size, "%s/save/uqmsave.%02u",
			(dir && *dir) ? dir : ".", engine_slot);
}

static int
ctl_slot_engine (int slot)
{
	return ctl_test_slot_base + slot;
}

/* Save/load only from a screen where the engine's own save menu would work.
 * Loading under a conversation or the lander tears those structures down from
 * under themselves. */
static int
ctl_save_load_ok (const char *what)
{
	ACTIVITY act = GLOBAL (CurrentActivity);

	if (ctl_screen == P6014_SCREEN_COMM
			|| ctl_screen == P6014_SCREEN_PLANET
			|| ctl_screen == P6014_SCREEN_MELEE
			|| ctl_screen == P6014_SCREEN_BATTLE)
	{
		control_log ("control: %s ignored: screen=%s", what,
				p6014_control_screen_name (ctl_screen));
		return 0;
	}
	if (!playerInSolarSystem () && !inHyperSpace ())
	{
		control_log ("control: %s ignored: not in flight (activity=0x%04x"
				" screen=%s)", what, (unsigned) act,
				p6014_control_screen_name (ctl_screen));
		return 0;
	}
	if (LOBYTE (act) == IN_INTERPLANETARY && pSolarSysState == NULL)
	{
		control_log ("control: %s ignored: solar system is mid-transition",
				what);
		return 0;
	}
	return 1;
}

static int
ctl_save_game (int slot)
{
	SUMMARY_DESC desc;
	char path[PATH_MAX];
	char name[64];
	int engine_slot;

	if (slot < 0 || slot >= CTL_TEST_SLOTS)
	{
		control_log ("control: save ignored: slot must be 0-%d",
				CTL_TEST_SLOTS - 1);
		return 0;
	}
	if (!ctl_save_load_ok ("save"))
		return 0;

	engine_slot = ctl_slot_engine (slot);
	ctl_save_path (path, sizeof path, engine_slot);

	/* Reuse the old summary (name, year) if the slot already holds a save,
	 * exactly like QuickSave() does. */
	memset (&desc, 0, sizeof desc);
	if (!LoadGame (engine_slot, &desc, NULL, FALSE))
		desc.year_index = 0;

	snprintf (name, sizeof name, "p6014 test %d", slot);
	if (!SaveGame (engine_slot, &desc, name))
	{
		control_log ("control: save %d FAILED: could not write %s",
				slot, path);
		return 0;
	}

	ctl_last_slot = slot;
	control_log ("control: save %d: wrote %s (star=(%d,%d),"
			" activity=0x%04x, screen=%s)", slot, path,
			CurStarDescPtr ? (int) CurStarDescPtr->star_pt.x : -1,
			CurStarDescPtr ? (int) CurStarDescPtr->star_pt.y : -1,
			(unsigned) GLOBAL (CurrentActivity),
			p6014_control_screen_name (ctl_screen));
	return 1;
}

static void
ctl_load_game (int slot)
{
	char path[PATH_MAX];
	int engine_slot;

	if (slot < 0 || slot >= CTL_TEST_SLOTS)
	{
		control_log ("control: load ignored: slot must be 0-%d",
				CTL_TEST_SLOTS - 1);
		return;
	}
	engine_slot = ctl_slot_engine (slot);
	ctl_save_path (path, sizeof path, engine_slot);

	if (!ctl_save_load_ok ("load"))
		return;

	if (!LoadGame (engine_slot, NULL, NULL, FALSE))
	{
		control_log ("control: load %d FAILED: no usable save at %s",
				slot, path);
		return;
	}

	ctl_last_slot = slot;
	/* Same signal the save/load menu sends up the input chain. */
	GLOBAL (CurrentActivity) |= CHECK_LOAD;
	control_log ("control: load %d: read %s, activity=0x%04x -> NextActivity"
			"=0x%04x, CHECK_LOAD raised", slot, path,
			(unsigned) GLOBAL (CurrentActivity), (unsigned) NextActivity);
}

static void
ctl_list_saves (void)
{
	SUMMARY_DESC desc;
	int slot, found = 0;

	control_log ("control: saves: slots 0-%d are uqmsave.%02d-%02d under"
			" $UQM_CONFIG_DIR/save/", CTL_TEST_SLOTS - 1, ctl_test_slot_base,
			ctl_test_slot_base + CTL_TEST_SLOTS - 1);
	for (slot = 0; slot < CTL_TEST_SLOTS; ++slot)
	{
		char path[PATH_MAX];
		int engine_slot = ctl_slot_engine (slot);

		memset (&desc, 0, sizeof desc);
		ctl_save_path (path, sizeof path, engine_slot);
		if (!LoadGame (engine_slot, &desc, NULL, FALSE))
			continue;
		++found;
		control_log ("control: saves: %d: %s name=\"%s\" year=%d"
				" activity=%s star=(%d,%d)", slot, path,
				(const char *) desc.SaveName, (int) desc.year_index,
				ctl_activity_name ((ACTIVITY) desc.Activity),
				(int) LOGX_TO_UNIVERSE (desc.SS.log_x),
				(int) LOGY_TO_UNIVERSE (desc.SS.log_y));
	}
	if (!found)
		control_log ("control: saves: (no test saves)");
}



static void
ctl_jump_tick (void)
{
	ACTIVITY act;
	int lob;

	/* release an Escape press from the previous frame, so the menu sees a
	 * real key pulse instead of a collapsed down+up in one input update */
	if (ctl_escape_down)
	{
		p6014_control_push (SDL_KEYUP, SDLK_ESCAPE);
		ctl_escape_down = 0;
	}

	if (!ctl_jump_active)
		return;

	act = GLOBAL (CurrentActivity);
	lob = LOBYTE (act);

	if (act & (CHECK_ABORT | CHECK_LOAD))
	{
		control_log ("control: jump abandoned: abort/load pending");
		ctl_jump_active = 0;
		if (debugHook == ctl_instant_move)
			debugHook = NULL;
		return;
	}

	if (lob != IN_INTERPLANETARY)
	{
		int ux = (int) LOGX_TO_UNIVERSE (GLOBAL_SIS (log_x));
		int uy = (int) LOGY_TO_UNIVERSE (GLOBAL_SIS (log_y));

		/* Starcon should have run debugHook after the system was torn down
		 * (ctl_instant_move() logged the landing). If something replaced the
		 * hook, we are now in hyperspace at the wrong place: apply it here. */
		if (lob == IN_HYPERSPACE
				&& GET_GAME_STATE (ARILOU_SPACE_SIDE) <= 1
				&& (abs (ux - ctl_jump_x) > 1 || abs (uy - ctl_jump_y) > 1))
		{
			control_log ("control: jump: engine hook was lost (at (%d,%d)),"
					" applying in hyperspace", ux, uy);
			GLOBAL (autopilot.x) = ctl_jump_x;
			GLOBAL (autopilot.y) = ctl_jump_y;
			ctl_instant_move ();
			return;
		}
		ctl_jump_active = 0;
		return;
	}

	++ctl_jump_wait;

	/* Keep the request alive in case something clears the flag (the system's
	 * own teardown does) and get out of a menu that owns the frame (new-game
	 * setup, SIS/system menu): those do not watch END_INTERPLANETARY, so press
	 * Escape like a human driver would. */
	GLOBAL (CurrentActivity) |= END_INTERPLANETARY;
	if (debugHook != ctl_instant_move)
		debugHook = ctl_instant_move;

	if (ctl_jump_wait > 20 && (ctl_jump_wait % 20) == 0
			&& ctl_jump_nudges < 8 && !ctl_escape_down)
	{
		++ctl_jump_nudges;
		p6014_control_push (SDL_KEYDOWN, SDLK_ESCAPE);
		ctl_escape_down = 1;
		control_log ("control: jump waiting: still in the solar system"
				" (menu open? screen=%s); sent Escape (%d/8)",
				p6014_control_screen_name (ctl_screen),
				ctl_jump_nudges);
	}

	if (ctl_jump_wait > 1200)
	{
		control_log ("control: jump abandoned: still in activity=0x%04x after"
				" %d frames (screen=%s)", (unsigned) act, ctl_jump_wait,
				p6014_control_screen_name (ctl_screen));
		ctl_jump_active = 0;
		if (debugHook == ctl_instant_move)
			debugHook = NULL;
	}
}


/* In a solar system, or in the starbase that belongs to one (the starbase runs
 * with pSolarSysState == 0 but GET_GAME_STATE (GLOBAL_FLAGS_AND_DATA) set to
 * ~0, the same marker gameopt.c uses for InStarbase). Hyperspace encounters
 * leave CurStarDescPtr pointing at the last system, so do not treat those as
 * "in a system". */
static int
ctl_in_system (void)
{
	if (playerInSolarSystem ())
		return 1;
	return (GET_GAME_STATE (GLOBAL_FLAGS_AND_DATA) == (BYTE) ~0) ? 1 : 0;
}

static void
ctl_log_state (void)
{
	ACTIVITY act = GLOBAL (CurrentActivity);
	char flags[128] = "";
	UNICODE name[128] = "";
	const char *space;
	const char *entry = "-";
	char entrybuf[32];
	int in_sys = ctl_in_system ();

	if (in_sys && CurStarDescPtr)
		GetClusterName (CurStarDescPtr, name);

	if (LOBYTE (act) == IN_HYPERSPACE)
	{
		if (GET_GAME_STATE (ARILOU_SPACE_SIDE) > 1)
			space = "quasispace";
		else if (GET_GAME_STATE (ORZ_SPACE_SIDE) > 1)
			space = "orzspace";
		else
			space = "hyperspace";
	}
	else if (LOBYTE (act) == IN_INTERPLANETARY)
		space = "ip";
	else
		space = "other";

	ctl_add_flag (flags, sizeof flags, act, CHECK_PAUSE, "CHECK_PAUSE");
	ctl_add_flag (flags, sizeof flags, act, IN_BATTLE, "IN_BATTLE");
	ctl_add_flag (flags, sizeof flags, act, START_ENCOUNTER,
			"START_ENCOUNTER");
	ctl_add_flag (flags, sizeof flags, act, START_INTERPLANETARY,
			"START_INTERPLANETARY");
	ctl_add_flag (flags, sizeof flags, act, CHECK_LOAD, "CHECK_LOAD");
	ctl_add_flag (flags, sizeof flags, act, CHECK_RESTART, "CHECK_RESTART");
	ctl_add_flag (flags, sizeof flags, act, CHECK_ABORT, "CHECK_ABORT");

	if (ctl_screen == P6014_SCREEN_STARBASE)
		entry = ctl_starbase_entry_name (ctl_menu);
	else if (ctl_screen == P6014_SCREEN_OUTFIT && ctl_menu >= 0)
	{
		snprintf (entrybuf, sizeof entrybuf, "%d", ctl_menu);
		entry = entrybuf;
	}

	// star= are the universe (starmap) coordinates the jump commands take and
	// what the SIS readout shows times ten; it is the only reliable system
	// identity. engine= is CurStarDescPtr->Index (17 = Procyon) and is
	// diagnostic only: the generators use it, but tests should not.
	control_log ("control: state activity=0x%04x (%s) flags=[%s] space=%s"
			" screen=%s menu=%s ship=(%d,%d) ip_location=(%d,%d)"
			" log=(%d,%d) star=(%d,%d) name=\"%s\" engine=%d"
			" planets=%d orbit=%d in_system=%d battle=%d comm=%d"
			" encounters=%s audio=%s slot=%d%s",
			(unsigned) act, ctl_activity_name (act), flags, space,
			p6014_control_screen_name (ctl_screen), entry,
			(int) GLOBAL (ShipStamp.origin.x),
			(int) GLOBAL (ShipStamp.origin.y),
			(int) GLOBAL (ip_location.x), (int) GLOBAL (ip_location.y),
			(int) GLOBAL_SIS (log_x), (int) GLOBAL_SIS (log_y),
			in_sys && CurStarDescPtr ? (int) CurStarDescPtr->star_pt.x : -1,
			in_sys && CurStarDescPtr ? (int) CurStarDescPtr->star_pt.y : -1,
			(const char *) name,
			in_sys ? ctl_system_index () : -1,
			pSolarSysState ? (int) pSolarSysState->SunDesc[0].NumPlanets
					: -1,
			(pSolarSysState && pSolarSysState->InOrbit
					&& pSolarSysState->pOrbitalDesc)
					? (int) planetIndex (pSolarSysState,
							pSolarSysState->pOrbitalDesc) + 1 : 0,
			in_sys,
			(LOBYTE (act) == IN_ENCOUNTER
					|| LOBYTE (act) == IN_LAST_BATTLE) ? 1 : 0,
			ctl_screen == P6014_SCREEN_COMM ? 1 : 0,
			ctl_encounters_enabled ? "on" : "off",
			ctl_audio_mute ? "off" : "on",
			ctl_last_slot,
			ctl_jump_active ? " jump=pending" : "");
}


/* ---- live state snapshot, for the blocking "await" commands -------------
 * Filled once per frame on the game thread; the socket thread only reads it.
 */
typedef struct
{
	int valid;
	int space;      /* 0 other, 1 ip, 2 hyperspace, 3 quasispace, 4 orzspace */
	int in_system;
	int screen;     /* P6014_SCREEN_* */
	int menu;       /* that screen's menu index, -1 when none */
	int system;     /* CurStarDescPtr->Index, -1 outside a system */
	char name[64];  /* current star's display name, "" outside a system */
	int star_x, star_y;  /* current star's universe coordinates, -1 if none */
	int orbit;      /* planet number, 1-based, 0 when not in orbit */
	int encounter;  /* START_ENCOUNTER or a battle pending/active */
	int battle;     /* combat (not plain hyperspace flight) */
	int comm;       /* a conversation is running */
	int universe_x, universe_y;  /* ship position, universe units */
	int slot;       /* last save/load slot used by the harness */
} CTL_SNAPSHOT;

static pthread_mutex_t ctl_snap_lock = PTHREAD_MUTEX_INITIALIZER;
static CTL_SNAPSHOT ctl_snap;

static void
ctl_snapshot_update (void)
{
	CTL_SNAPSHOT s;
	ACTIVITY act = GLOBAL (CurrentActivity);

	memset (&s, 0, sizeof s);
	s.system = -1;
	s.menu = -1;
	s.star_x = s.star_y = -1;
	if (LOBYTE (act) == IN_HYPERSPACE)
	{
		if (GET_GAME_STATE (ARILOU_SPACE_SIDE) > 1)
			s.space = 3;
		else if (GET_GAME_STATE (ORZ_SPACE_SIDE) > 1)
			s.space = 4;
		else
			s.space = 2;
	}
	else if (LOBYTE (act) == IN_INTERPLANETARY)
		s.space = 1;

	s.screen = ctl_screen;
	s.menu = ctl_menu;
	s.in_system = ctl_in_system ();
	s.system = s.in_system ? ctl_system_index () : -1;
	if (s.in_system && CurStarDescPtr)
	{
		UNICODE name[128];

		GetClusterName (CurStarDescPtr, name);
		snprintf (s.name, sizeof s.name, "%s", (const char *) name);
		s.star_x = (int) CurStarDescPtr->star_pt.x;
		s.star_y = (int) CurStarDescPtr->star_pt.y;
	}
	if (pSolarSysState && pSolarSysState->InOrbit
			&& pSolarSysState->pOrbitalDesc)
		s.orbit = (int) planetIndex (pSolarSysState,
				pSolarSysState->pOrbitalDesc) + 1;
	s.encounter = (act & (START_ENCOUNTER | IN_BATTLE)) ? 1 : 0;
	s.battle = (LOBYTE (act) == IN_ENCOUNTER
			|| LOBYTE (act) == IN_LAST_BATTLE) ? 1 : 0;
	s.comm = (ctl_screen == P6014_SCREEN_COMM) ? 1 : 0;
	s.universe_x = (int) LOGX_TO_UNIVERSE (GLOBAL_SIS (log_x));
	s.universe_y = (int) LOGY_TO_UNIVERSE (GLOBAL_SIS (log_y));
	s.slot = ctl_last_slot;
	s.valid = 1;

	pthread_mutex_lock (&ctl_snap_lock);
	ctl_snap = s;
	pthread_mutex_unlock (&ctl_snap_lock);
}

#define CTL_STAR_TOLERANCE 60

/* Screen-name conditions. Returns -1 when `what` is not a screen condition, so
 * the caller can try the other kinds. */
static int
ctl_screen_cond (const CTL_SNAPSHOT *s, const char *what, long n)
{
	if (strcasecmp (what, "starbase") == 0)
		return (s->screen == P6014_SCREEN_STARBASE);
	if (strcasecmp (what, "comm") == 0)
		return s->comm;
	if (strcasecmp (what, "outfit") == 0)
		return (s->screen == P6014_SCREEN_OUTFIT
				|| (s->screen == P6014_SCREEN_STARBASE
				&& s->menu == OUTFIT_STARSHIP));
	if (strcasecmp (what, "shipyard") == 0)
		return (s->screen == P6014_SCREEN_SHIPYARD
				|| (s->screen == P6014_SCREEN_STARBASE
				&& s->menu == SHIPYARD));
	if (strcasecmp (what, "talk") == 0)
		return (s->screen == P6014_SCREEN_STARBASE
				&& s->menu == TALK_COMMANDER);
	if (strcasecmp (what, "depart") == 0)
		return (s->screen == P6014_SCREEN_STARBASE
				&& s->menu == DEPART_BASE);
	if (strcasecmp (what, "orbitmenu") == 0)
		return (s->screen == P6014_SCREEN_ORBITMENU);
	if (strcasecmp (what, "planet") == 0 && n <= 0)
		return (s->screen == P6014_SCREEN_PLANET);
	if (strcasecmp (what, "surface") == 0)
		return (s->screen == P6014_SCREEN_PLANET);
	if (strcasecmp (what, "melee") == 0)
		return (s->screen == P6014_SCREEN_MELEE
				|| s->screen == P6014_SCREEN_BATTLE);
	if (strcasecmp (what, "battle") == 0)
		return (s->screen == P6014_SCREEN_BATTLE || s->battle);
	if (strcasecmp (what, "starmap") == 0)
		return (s->screen == P6014_SCREEN_STARMAP);
	if (strcasecmp (what, "solarsys") == 0)
		return (s->screen == P6014_SCREEN_SOLARSYS);
	if (strcasecmp (what, "save") == 0)
		return (s->screen == P6014_SCREEN_SAVE);
	if (strcasecmp (what, "load") == 0)
		return (s->screen == P6014_SCREEN_LOAD);
	if (strcasecmp (what, "mainmenu") == 0)
		return (s->screen == P6014_SCREEN_MAINMENU);
	if (strcasecmp (what, "setup") == 0)
		return (s->screen == P6014_SCREEN_SETUP);
	if (strcasecmp (what, "incomm") == 0)
		return s->comm;
	return -1;
}

/* True when the current starbase entry (or screen) is named/`entry`. */
static int
ctl_menu_matches (const CTL_SNAPSHOT *s, const char *entry)
{
	int want;

	if (!entry || !*entry)
		return 0;
	want = ctl_starbase_entry_index (entry);
	if (want < 0)
	{
		if (entry[0] >= '0' && entry[0] <= '9')
			want = atoi (entry);
		else
			return 0;
	}
	if (s->screen == P6014_SCREEN_STARBASE)
		return (want >= 0 && s->menu == want);
	/* On the outfit/shipyard screens the entry is implied. */
	if (strcasecmp (entry, "outfit") == 0
			&& s->screen == P6014_SCREEN_OUTFIT)
		return 1;
	if (strcasecmp (entry, "shipyard") == 0
			&& s->screen == P6014_SCREEN_SHIPYARD)
		return 1;
	return 0;
}

/* Case-insensitive prefix match on the star name; "gorno" also matches
 * "Delta Gorno", so tests need not know the prefix. */
static int
ctl_name_matches (const char *name, const char *query)
{
	const char *tail;

	if (!query || !*query)
		return 0;
	if (strncasecmp (name, query, strlen (query)) == 0)
		return 1;
	tail = strchr (name, ' ');
	if (tail && strncasecmp (tail + 1, query, strlen (query)) == 0)
		return 1;
	return 0;
}

static int
ctl_await_match (const char *what, long a, long b, const char *sarg,
		char *why, size_t whysz)
{
	CTL_SNAPSHOT s;
	int ok = -1;

	pthread_mutex_lock (&ctl_snap_lock);
	s = ctl_snap;
	pthread_mutex_unlock (&ctl_snap_lock);

	if (!s.valid)
	{
		snprintf (why, whysz, "no state yet");
		return 0;
	}

	ok = ctl_screen_cond (&s, what, a);
	if (ok >= 0)
	{
		/* fall through to the diagnostic string below */
	}
	else if (strcasecmp (what, "ready") == 0)
		ok = (s.space == 1 || s.space == 2);
	else if (strcasecmp (what, "ip") == 0)
		ok = (s.space == 1);
	else if (strcasecmp (what, "hyperspace") == 0)
		ok = (s.space == 2);
	else if (strcasecmp (what, "quasispace") == 0)
		ok = (s.space == 3);
	else if (strcasecmp (what, "orbit") == 0)
		ok = (s.orbit > 0);
	else if (strcasecmp (what, "planet") == 0)
		ok = (s.orbit == (int) a);
	else if (strcasecmp (what, "system") == 0
			|| strcasecmp (what, "at") == 0)
		ok = (s.in_system
				&& abs (s.star_x - (int) a) <= CTL_STAR_TOLERANCE
				&& abs (s.star_y - (int) b) <= CTL_STAR_TOLERANCE);
	else if (strcasecmp (what, "engine") == 0)
		ok = (s.system == (int) a);
	else if (strcasecmp (what, "named") == 0)
		ok = ctl_name_matches (s.name, sarg);
	else if (strcasecmp (what, "menu") == 0)
		ok = ctl_menu_matches (&s, sarg ? sarg : "");
	else if (strcasecmp (what, "encounter") == 0)
		ok = s.encounter;
	else if (strcasecmp (what, "star") == 0)
		ok = (abs (s.universe_x - (int) a) <= CTL_STAR_TOLERANCE
				&& abs (s.universe_y - (int) b) <= CTL_STAR_TOLERANCE);
	else
	{
		snprintf (why, whysz, "unknown condition \"%s\"", what);
		return 0;
	}

	snprintf (why, whysz, "space=%d screen=%s menu=%s star=(%d,%d) name=\"%s\""
			" orbit=%d encounter=%d battle=%d comm=%d ship=(%d,%d)"
			" slot=%d", s.space, p6014_control_screen_name (s.screen),
			s.screen == P6014_SCREEN_STARBASE
					? ctl_starbase_entry_name (s.menu) : "-",
			s.star_x, s.star_y, s.name[0] ? s.name : "-",
			s.orbit, s.encounter, s.battle, s.comm,
			s.universe_x, s.universe_y, s.slot);
	return ok;
}

/* Any condition may be negated with a "no-" prefix. */
static int
ctl_cond_match (const char *what, long a, long b, const char *sarg,
		char *why, size_t whysz)
{
	if (strncasecmp (what, "no-", 3) == 0)
		return !ctl_await_match (what + 3, a, b, sarg, why, whysz);
	return ctl_await_match (what, a, b, sarg, why, whysz);
}

static void
ctl_await (const char *what, long a, long b, const char *sarg, long timeout_ms)
{
	char why[200];
	char args[CTL_TEXT_LEN + 32] = "";
	struct timespec start, now;
	long waited = 0;

	if (sarg && *sarg)
		snprintf (args, sizeof args, " %s", sarg);
	else if (a || b)
		snprintf (args, sizeof args, " %ld %ld", a, b);

	clock_gettime (CLOCK_MONOTONIC, &start);
	for (;;)
	{
		if (ctl_cond_match (what, a, b, sarg, why, sizeof why))
		{
			control_log ("control: await %s%s: matched after %ldms",
					what, args, waited);
			return;
		}
		if (waited >= timeout_ms)
		{
			control_log ("control: await %s%s: TIMEOUT after %ldms (%s)",
					what, args, waited, why);
			return;
		}
		usleep (15000);
		clock_gettime (CLOCK_MONOTONIC, &now);
		waited = (now.tv_sec - start.tv_sec) * 1000
				+ (now.tv_nsec - start.tv_nsec) / 1000000;
	}
}

static void
ctl_assert (const char *what, long a, long b, const char *sarg)
{
	char why[200];
	char args[CTL_TEXT_LEN + 32] = "";

	if (sarg && *sarg)
		snprintf (args, sizeof args, " %s", sarg);
	else if (a || b)
		snprintf (args, sizeof args, " %ld %ld", a, b);

	if (ctl_cond_match (what, a, b, sarg, why, sizeof why))
	{
		control_log ("control: assert %s%s: ok", what, args);
		return;
	}

	control_log ("control: ASSERT FAILED: %s%s (%s) -- aborting run",
			what, args, why);
	fflush (NULL);
	abort ();
}

/* ---- meet an alien on demand ---------------------------------------------
 * "comm <race>" starts that race's conversation from a flight screen. It runs
 * on the game thread and blocks inside InitCommunication (exactly like a real
 * encounter); key/state commands keep working because the poll hook runs in
 * DoInput. Used by tools/tests/comm-all.sh to prove that every conversation's
 * content (text, portrait, font, music, voice) actually loads.
 */
static const struct
{
	const char *name;
	int conv;
} ctl_comms[] =
{
	{ "arilou", ARILOU_CONVERSATION },
	{ "chmmr", CHMMR_CONVERSATION },
	{ "commander", COMMANDER_CONVERSATION },
	{ "orz", ORZ_CONVERSATION },
	{ "pkunk", PKUNK_CONVERSATION },
	{ "shofixti", SHOFIXTI_CONVERSATION },
	{ "spathi", SPATHI_CONVERSATION },
	{ "supox", SUPOX_CONVERSATION },
	{ "thraddash", THRADD_CONVERSATION },
	{ "utwig", UTWIG_CONVERSATION },
	{ "vux", VUX_CONVERSATION },
	{ "yehat", YEHAT_CONVERSATION },
	{ "melnorme", MELNORME_CONVERSATION },
	{ "druuge", DRUUGE_CONVERSATION },
	{ "ilwrath", ILWRATH_CONVERSATION },
	{ "mycon", MYCON_CONVERSATION },
	{ "slylandro", SLYLANDRO_CONVERSATION },
	{ "umgah", UMGAH_CONVERSATION },
	{ "urquan", URQUAN_CONVERSATION },
	{ "zoqfotpik", ZOQFOTPIK_CONVERSATION },
	{ "syreen", SYREEN_CONVERSATION },
	{ "blackurq", BLACKURQ_CONVERSATION },
	{ "talkingpet", TALKING_PET_CONVERSATION },
	{ "slylandrohome", SLYLANDRO_HOME_CONVERSATION },
	{ "urquandrone", URQUAN_DRONE_CONVERSATION },
	{ "yehatrebel", YEHAT_REBEL_CONVERSATION },
	{ "androsynth", ANDROSYNTH_CONVERSATION },
	{ "baul", BAUL_CONVERSATION },
	{ "foonfoon", FOONFOON_CONVERSATION },
	{ "lurg", LURG_CONVERSATION },
	{ "human", HUMAN_CONVERSATION },
	{ "transport", TRANSPORT_CONVERSATION },
	{ "syreenbase", SYREENBASE_CONVERSATION },
	{ "syreenhome", SYREENHOME_CONVERSATION },
	{ "yehatpkunk", YEHATPKUNK_CONVERSATION },
	{ "shofixticolony", SHOFIXTICOLONY_CONVERSATION },
	{ NULL, 0 }
};

static int
ctl_comm_id (const char *name)
{
	int i;

	for (i = 0; ctl_comms[i].name != NULL; ++i)
		if (strcasecmp (ctl_comms[i].name, name) == 0)
			return ctl_comms[i].conv;
	return -1;
}

/* Set while "comm <race>" drives a conversation: the campaign's
 * InitCommunication forces HAIL instead of the attack segue, so a test can
 * reach a hostile race's dialogue. */
static int ctl_force_hail;

int
p6014_control_force_hail (void)
{
	return ctl_force_hail;
}

/* Ship that owns each conversation, in conversation-id order (races.h). */
static const BYTE ctl_comm_ships[] = { RACE_SHIP_FOR_COMM };

static void
ctl_start_comm (const char *name)
{
	int conv = ctl_comm_id (name);
	BYTE ship;
	ACTIVITY act;

	if (conv < 0)
	{
		control_log ("control: comm: unknown alien '%s'", name);
		return;
	}
	act = GLOBAL (CurrentActivity);
	if (LOBYTE (act) != IN_INTERPLANETARY && LOBYTE (act) != IN_HYPERSPACE)
	{
		control_log ("control: comm %s ignored: not in flight (activity=0x%04x)",
				name, (unsigned) act);
		return;
	}

	ship = ctl_comm_ships[conv];
	control_log ("control: comm %s (conv=%d ship=%d) queued", name, conv,
			(int) ship);

	/* Same scaffolding p6014's own homeworld generators use before hailing:
	 * make the race available, plant one of its ships and mark the encounter.
	 * The conversation runs its own input loop inside this call, exactly like
	 * a generator's generateOrbital() doing it from DoIpFlight. */
	/* Make it friendly first: a hostile race otherwise goes through
	 * InitEncounter's attack segue instead of hailing, and the conversation
	 * never runs (that is correct gameplay, not a content bug). */
	ActivateStarShip (ship, SET_ALLIED);
	ActivateStarShip (ship, SPHERE_TRACKING);
	PutGroupInfo (GROUPS_RANDOM, GROUP_SAVE_IP);
	ReinitQueue (&GLOBAL (npc_built_ship_q));
	CloneShipFragment (ship, &GLOBAL (npc_built_ship_q), 0);
	GLOBAL (CurrentActivity) |= START_INTERPLANETARY;
	SET_GAME_STATE (GLOBAL_FLAGS_AND_DATA, 1 << 7);
	control_log ("control: comm %s pre: segue=%d alliance=%d",
			name, (int) GET_GAME_STATE (BATTLE_SEGUE),
			(int) CheckAlliance (ship));

	ctl_force_hail = 1;
	InitCommunication ((CONVERSATION) conv);
	ctl_force_hail = 0;
	control_log ("control: comm %s post: segue=%d", name,
			(int) GET_GAME_STATE (BATTLE_SEGUE));

	ReinitQueue (&GLOBAL (npc_built_ship_q));
	GetGroupInfo (GROUPS_RANDOM, GROUP_LOAD_IP);
	GLOBAL (CurrentActivity) &= ~START_INTERPLANETARY;
	control_log ("control: comm %s done", name);
}

static void
ctl_execute (int op, int a, int b, const char *text)
{
	switch (op)
	{
		case CTL_GOTO_PLANET:
			ctl_goto_planet (a);
			break;
		case CTL_GOTO_STAR:
		{
			char what[64];

			snprintf (what, sizeof what, "goto star %d %d", a, b);
			ctl_jump_to (a, b, what);
			break;
		}
		case CTL_GOTO_SYSTEM:
			ctl_goto_system (text);
			break;
		case CTL_ENCOUNTERS:
			ctl_encounters_enabled = (a != 0);
			control_log ("control: encounters %s",
					ctl_encounters_enabled ? "on" : "off");
			break;
		case CTL_AUDIO:
			ctl_audio_set (a ? 0 : 1, "command");
			break;
		case CTL_STATE:
			ctl_log_state ();
			break;
		case CTL_COMM:
			ctl_start_comm (text);
			break;
		case CTL_SAVE:
			ctl_save_game (a);
			break;
		case CTL_LOAD:
			ctl_load_game (a);
			break;
		case CTL_SAVES:
			ctl_list_saves ();
			break;
		default:
			break;
	}
}

/* ---- until / menu: repeat a key until a condition holds ---------------- */

/* Number of numeric arguments a condition takes; -1 for the free-text ones
 * ("named <star>", "menu <entry>"). Unknown conditions default to 0 so the
 * matcher can report them. */
static int
ctl_cond_args (const char *cond)
{
	if (strcasecmp (cond, "star") == 0
			|| strcasecmp (cond, "system") == 0
			|| strcasecmp (cond, "at") == 0)
		return 2;
	if (strcasecmp (cond, "planet") == 0
			|| strcasecmp (cond, "engine") == 0)
		return 1;
	if (strcasecmp (cond, "named") == 0
			|| strcasecmp (cond, "menu") == 0)
		return -1;
	return 0;
}

/* Skip `n` whitespace separated words, return the rest of the line. */
static const char *
ctl_skip_words (const char *p, int n)
{
	while (n-- > 0)
	{
		while (*p == ' ' || *p == '\t')
			++p;
		while (*p && *p != ' ' && *p != '\t')
			++p;
	}
	while (*p == ' ' || *p == '\t')
		++p;
	return p;
}

static void
ctl_press_key (SDL_Keycode sym, int hold_ms)
{
	p6014_control_push (SDL_KEYDOWN, sym);
	usleep ((useconds_t) hold_ms * 1000);
	p6014_control_push (SDL_KEYUP, sym);
}

/* Wait for `ms`, returning as soon as the condition holds. */
static int
ctl_cond_wait (const char *what, long a, long b, const char *sarg, int ms)
{
	char why[200];
	int spent;

	for (spent = 0; ; spent += 50)
	{
		if (ctl_cond_match (what, a, b, sarg, why, sizeof why))
			return 1;
		if (spent >= ms)
			return 0;
		usleep (50000);
	}
}

static void
ctl_until (const char *key, const char *what, long a, long b,
		const char *sarg, int max, int interval, int warn)
{
	SDL_Keycode sym = p6014_control_lookup (key);
	char why[200];
	int i;

	why[0] = '\0';
	if (ctl_cond_match (what, a, b, sarg, why, sizeof why))
	{
		control_log ("control: until %s %s: already true (%s)", key, what,
				why);
		return;
	}

	for (i = 1; i <= max; ++i)
	{
		ctl_press_key (sym, 60);
		if (ctl_cond_wait (what, a, b, sarg, interval))
		{
			ctl_cond_match (what, a, b, sarg, why, sizeof why);
			control_log ("control: until %s %s: matched after %d press(es)"
					" (%s)", key, what, i, why);
			return;
		}
	}

	if (ctl_cond_match (what, a, b, sarg, why, sizeof why))
	{
		control_log ("control: until %s %s: matched after %d press(es)",
				key, what, max);
		return;
	}

	control_log ("control: until %s %s: gave up after %d press(es) (%s)%s",
			key, what, max, why, warn ? " [warn]" : " -- aborting run");
	if (!warn)
	{
		fflush (NULL);
		abort ();
	}
}

/* Navigate the starbase menu to a named entry. Presses Up/Down (shortest way)
 * from the current entry and never confirms; "select" (Return) does. */
static void
ctl_menu_select (const char *entry, int warn)
{
	int want = ctl_starbase_entry_index (entry);
	int presses = 0;
	char why[200];

	if (want < 0 && entry[0] >= '0' && entry[0] <= '9')
		want = atoi (entry);
	if (want < 0)
	{
		control_log ("control: menu \"%s\": unknown entry (talk, outfit,"
				" shipyard, depart)", entry);
		return;
	}

	for (;;)
	{
		CTL_SNAPSHOT s;
		int forward;

		pthread_mutex_lock (&ctl_snap_lock);
		s = ctl_snap;
		pthread_mutex_unlock (&ctl_snap_lock);

		if (!s.valid)
		{
			control_log ("control: menu \"%s\": no state yet", entry);
			return;
		}
		if (s.screen != P6014_SCREEN_STARBASE)
		{
			control_log ("control: menu \"%s\" ignored: screen=%s, not"
					" in the starbase menu", entry,
					p6014_control_screen_name (s.screen));
			return;
		}
		if (s.menu == want)
		{
			control_log ("control: menu \"%s\": selected entry %d after"
					" %d press(es)", entry, want, presses);
			return;
		}
		if (presses >= 8)
			break;

		/* forward (Down) unless the target is one step back (Up) */
		forward = (((want - s.menu) + 4) % 4) <= 2;
		ctl_press_key (forward ? SDLK_DOWN : SDLK_UP, 60);
		++presses;
		ctl_cond_wait ("menu", 0, 0, entry, 300);
	}

	ctl_cond_match ("menu", 0, 0, entry, why, sizeof why);
	control_log ("control: menu \"%s\": FAILED after %d press(es) (%s)%s",
			entry, presses, why, warn ? " [warn]" : " -- aborting run");
	if (!warn)
	{
		fflush (NULL);
		abort ();
	}
}
#endif /* P6014_CAMPAIGN */

static void
p6014_control_handle (char *line)
{
	char cmd[32] = "";
	char arg[64] = "";
	int n = sscanf (line, "%31s %63s", cmd, arg);

	if (n < 1)
		return;
	if (strcasecmp (cmd, "quit") == 0)
	{
		SDL_Event ev;

		memset (&ev, 0, sizeof ev);
		ev.type = SDL_QUIT;
		SDL_PushEvent (&ev);
	}
	else if (strcasecmp (cmd, "shot") == 0)
	{	// save a screenshot (UQM_SCR_SHOT_DIR + timestamp + label),
		// screen-lock safe
		extern void TFB_ScreenShotLabeled (const char *label);

		TFB_ScreenShotLabeled (arg);
	}
	else if (strcasecmp (cmd, "sleep") == 0)
		usleep ((useconds_t) (atol (arg) * 1000));
#ifdef P6014_CAMPAIGN
	else if (strcasecmp (cmd, "goto") == 0)
	{
		char what[32] = "";
		long a = 0, b = 0;
		int got = sscanf (line, "%*s %31s %ld %ld", what, &a, &b);

		if (got >= 2 && strcasecmp (what, "planet") == 0)
			ctl_enqueue (CTL_GOTO_PLANET, (int) a, 0, NULL);
		else if (got >= 3 && strcasecmp (what, "star") == 0)
			ctl_enqueue (CTL_GOTO_STAR, (int) a, (int) b, NULL);
		else if (got >= 1 && strcasecmp (what, "system") == 0)
		{	/* the rest of the line is the name, so it may contain spaces */
			const char *name = line;

			while (*name == ' ' || *name == '\t')
				++name;                       /* skip "goto" */
			while (*name && *name != ' ' && *name != '\t')
				++name;
			while (*name == ' ' || *name == '\t')
				++name;                       /* skip "system" */
			while (*name && *name != ' ' && *name != '\t')
				++name;
			while (*name == ' ' || *name == '\t')
				++name;
			if (*name)
				ctl_enqueue (CTL_GOTO_SYSTEM, 0, 0, name);
			else
				control_log ("control: usage: goto system <name>");
		}
		else
			control_log ("control: usage: goto planet <n> |"
					" goto star <x> <y> | goto system <name>");
	}
	else if (strcasecmp (cmd, "encounters") == 0)
	{
		if (strcasecmp (arg, "on") == 0)
			ctl_enqueue (CTL_ENCOUNTERS, 1, 0, NULL);
		else if (strcasecmp (arg, "off") == 0)
			ctl_enqueue (CTL_ENCOUNTERS, 0, 0, NULL);
		else
			control_log ("control: usage: encounters on|off");
	}
	else if (strcasecmp (cmd, "audio") == 0)
	{
		if (strcasecmp (arg, "on") == 0)
			ctl_enqueue (CTL_AUDIO, 1, 0, NULL);
		else if (strcasecmp (arg, "off") == 0)
			ctl_enqueue (CTL_AUDIO, 0, 0, NULL);
		else
			control_log ("control: usage: audio on|off");
	}
	else if (strcasecmp (cmd, "state") == 0)
		ctl_enqueue (CTL_STATE, 0, 0, NULL);
	else if (strcasecmp (cmd, "comm") == 0)
	{
		if (arg[0] != '\0')
			ctl_enqueue (CTL_COMM, 0, 0, arg);
		else
			control_log ("control: usage: comm <race> (e.g. comm spathi)");
	}
	else if (strcasecmp (cmd, "save") == 0
			|| strcasecmp (cmd, "load") == 0)
	{
		int slot = (arg[0] ? atoi (arg) : -1);

		if (slot < 0)
			control_log ("control: usage: %s <slot 0-%d>", cmd,
					CTL_TEST_SLOTS - 1);
		else
			ctl_enqueue (strcasecmp (cmd, "save") == 0
					? CTL_SAVE : CTL_LOAD, slot, 0, NULL);
	}
	else if (strcasecmp (cmd, "saves") == 0)
		ctl_enqueue (CTL_SAVES, 0, 0, NULL);
	else if (strcasecmp (cmd, "select") == 0)
		ctl_press_key (SDLK_RETURN, 100);
	else if (strcasecmp (cmd, "menu") == 0)
	{
		char entry[32] = "", extra[32] = "";
		int nw = sscanf (line, "%*s %31s %31s", entry, extra);

		if (nw < 1)
			control_log ("control: usage: menu talk|outfit|shipyard|depart"
					" [warn]");
		else
			ctl_menu_select (entry, strcasecmp (extra, "warn") == 0);
	}
	else if (strcasecmp (cmd, "until") == 0)
	{
		/* until <key> <cond> [args] [max_presses] [interval_ms] [warn] */
		char tok[9][64] = { { 0 } };
		int ntok = sscanf (line, "%*s %63s %63s %63s %63s %63s %63s"
				" %63s %63s", tok[0], tok[1], tok[2], tok[3], tok[4],
				tok[5], tok[6], tok[7]);
		const char *cond;
		const char *sarg = NULL;
		long a = 0, b = 0;
		int args, max = 10, interval = 300, warn = 0, ti;

		if (ntok < 2)
		{
			control_log ("control: usage: until <key> <condition>"
					" [args] [max] [interval] [warn]");
			return;
		}
		cond = tok[1];
		args = ctl_cond_args (cond);
		if (args < 0)
		{	/* named/menu: the rest of the line is the text */
			sarg = ctl_skip_words (line, 3);
			if (sarg && !*sarg)
				sarg = NULL;
			if (sarg)
			{	/* a trailing "warn" turns a failure into a log only */
				char *tail = strrchr (sarg, ' ');
				size_t len;

				if (tail && strcasecmp (tail + 1, "warn") == 0)
				{
					*tail = '\0';
					warn = 1;
				}
				len = strlen (sarg);
				if (len >= 2 && sarg[0] == '"' && sarg[len - 1] == '"')
				{
					memmove ((char *) sarg, sarg + 1, len - 2);
					((char *) sarg)[len - 2] = '\0';
				}
			}
		}
		else
		{
			if (ntok < 2 + args)
			{
				control_log ("control: until: %s needs %d argument(s)",
						cond, args);
				return;
			}
			if (args >= 1)
				a = atol (tok[2]);
			if (args >= 2)
				b = atol (tok[3]);
			ti = 2 + args;
			{
				int nums = 0, k;

				for (k = ti; k < ntok; ++k)
				{
					if (strcasecmp (tok[k], "warn") == 0)
						warn = 1;
					else if (isdigit ((unsigned char) tok[k][0])
							|| tok[k][0] == '-')
					{
						if (nums == 0)
							max = atoi (tok[k]);
						else if (nums == 1)
							interval = atoi (tok[k]);
						++nums;
					}
				}
			}
		}
		if (max <= 0)
			max = 1;
		if (interval < 50)
			interval = 50;
		ctl_until (tok[0], cond, a, b, sarg, max, interval, warn);
	}
	else if (strcasecmp (cmd, "await") == 0
			|| strcasecmp (cmd, "assert") == 0)
	{
		int is_assert = (strcasecmp (cmd, "assert") == 0);
		/* await|assert <cond> [args] [timeout_ms] */
		char tok[8][64] = { { 0 } };
		int ntok = sscanf (line, "%*s %63s %63s %63s %63s %63s %63s",
				tok[0], tok[1], tok[2], tok[3], tok[4], tok[5]);
		const char *cond;
		const char *sarg = NULL;
		long timeout = 20000, a = 0, b = 0;
		int args;

		if (ntok < 1)
		{
			control_log ("control: usage: %s <condition> [args] [ms]", cmd);
			return;
		}
		cond = tok[0];
		args = ctl_cond_args (cond);

		if (args < 0)
		{	/* named/menu take the rest of the line as text */
			sarg = ctl_skip_words (line, 2);
			if (sarg && sarg[0] == '"' && sarg[strlen (sarg) - 1] == '"')
			{
				static char quoted[CTL_TEXT_LEN];
				size_t len = strlen (sarg);

				snprintf (quoted, sizeof quoted, "%.*s", (int) len - 2,
						sarg + 1);
				sarg = quoted;
			}
		}
		else
		{
			if (ntok < 1 + args)
			{
				control_log ("control: %s %s takes %d argument(s)"
						" (system/at take <x> <y>; engine takes the"
						" CurStarDescPtr->Index, e.g. 17 = Procyon)",
						cmd, cond, args);
				return;
			}
			if (args >= 1 && tok[1][0]
					&& !isdigit ((unsigned char) tok[1][0])
					&& tok[1][0] != '-')
			{
				control_log ("control: %s %s takes a number, got \"%s\""
						" (system/at are <x> <y> star coords; engine is"
						" CurStarDescPtr->Index, e.g. 17 = Procyon)",
						cmd, cond, tok[1]);
				return;
			}
			if (args >= 1)
				a = atol (tok[1]);
			if (args >= 2)
				b = atol (tok[2]);
			if (!is_assert && ntok >= 2 + args)
				timeout = atol (tok[1 + args]);
		}

		if (is_assert)
			ctl_assert (cond, a, b, sarg);
		else
			ctl_await (cond, a, b, sarg, timeout);
	}
#else
	else if (strcasecmp (cmd, "goto") == 0
			|| strcasecmp (cmd, "encounters") == 0
			|| strcasecmp (cmd, "audio") == 0
			|| strcasecmp (cmd, "state") == 0
			|| strcasecmp (cmd, "until") == 0
			|| strcasecmp (cmd, "menu") == 0
			|| strcasecmp (cmd, "select") == 0
			|| strcasecmp (cmd, "save") == 0
			|| strcasecmp (cmd, "load") == 0
			|| strcasecmp (cmd, "saves") == 0
			|| strcasecmp (cmd, "await") == 0
			|| strcasecmp (cmd, "assert") == 0)
		control_log ("control: %s is only available in the campaign build",
				cmd);
#endif
	else if (n >= 2)
	{
		SDL_Keycode sym = p6014_control_lookup (arg);

		if (strcasecmp (cmd, "key") == 0 || strcasecmp (cmd, "keycode") == 0)
		{
			p6014_control_push (SDL_KEYDOWN, sym);
			usleep (150000);
			p6014_control_push (SDL_KEYUP, sym);
		}
		else if (strcasecmp (cmd, "down") == 0)
			p6014_control_push (SDL_KEYDOWN, sym);
		else if (strcasecmp (cmd, "up") == 0)
			p6014_control_push (SDL_KEYUP, sym);
	}
}

static void *
p6014_control_thread (void *arg)
{
	const char *path = arg;
	int server;
	struct sockaddr_un addr;

	server = socket (AF_UNIX, SOCK_STREAM, 0);
	if (server < 0)
	{
		control_log ("control: socket() failed: %s", strerror (errno));
		return NULL;
	}

	memset (&addr, 0, sizeof addr);
	addr.sun_family = AF_UNIX;
	strncpy (addr.sun_path, path, sizeof addr.sun_path - 1);
	unlink (path);
	if (bind (server, (struct sockaddr *) &addr, sizeof addr) < 0
			|| listen (server, 4) < 0)
	{
		control_log ("control: bind/listen failed: %s", strerror (errno));
		close (server);
		return NULL;
	}
	control_log ("control: listening on %s", path);

	for (;;)
	{
		int client = accept (server, NULL, NULL);
		FILE *fp;
		char line[256];

		if (client < 0)
			continue;
		fp = fdopen (client, "r");
		if (!fp)
		{
			close (client);
			continue;
		}
		while (fgets (line, sizeof line, fp))
		{
			line[strcspn (line, "\r\n")] = '\0';
			control_log ("control: %s", line);
			p6014_control_handle (line);
		}
		fclose (fp);
		/* keep going: several clients may connect over a session */
	}

	return NULL;
}

void
p6014_control_init (void)
{
	const char *path;
	pthread_t thread;

#ifdef P6014_CAMPAIGN
	/* Test runs must stay quiet. Read the switch before anything can play
	 * (the per-frame ctl_audio_tick() keeps it applied across new games and
	 * loads, and "audio on" overrides it for the rest of the run). This works
	 * with or without P6014_CONTROL: the switch alone silences the run. */
	{
		const char *no_audio = getenv ("P6014_NO_AUDIO");

		ctl_audio_mute = (no_audio != NULL && strcmp (no_audio, "0") != 0);
	}
	if (ctl_audio_mute)
	{
		GLOBAL (glob_flags) |= MUSIC_DISABLED | SOUND_DISABLED;
		control_log ("control: audio off (P6014_NO_AUDIO)");
	}
	{
		const char *base = getenv ("P6014_TEST_SLOT_BASE");

		if (base && *base)
			ctl_test_slot_base = atoi (base);
		if (ctl_test_slot_base < 0 || ctl_test_slot_base > 89)
			ctl_test_slot_base = 80;
	}
#endif

	if (!getenv ("P6014_CONTROL"))
		return;
#ifdef P6014_CAMPAIGN
	ctl_enabled = 1;
#endif
	path = getenv ("P6014_CONTROL_SOCKET");
	if (!path || !*path)
		path = "/tmp/p6014-input.sock";
	pthread_create (&thread, NULL, p6014_control_thread, (void *) path);
	pthread_detach (thread);
}

/* Called from the game thread once per frame (DoInput()); applies whatever
 * the socket thread queued since the last frame, advances a pending star jump
 * and keeps a test run muted. Nothing is queued and nothing is muted in
 * classic builds or when P6014_CONTROL is unset. */
void
p6014_control_poll (void)
{
#ifdef P6014_CAMPAIGN
	int op, a, b;
	char text[CTL_TEXT_LEN];

	if (!ctl_enabled)
	{	/* normal run: only P6014_NO_AUDIO needs any work */
		ctl_audio_tick ();
		return;
	}

	while (ctl_dequeue (&op, &a, &b, text))
		ctl_execute (op, a, b, text);
	ctl_jump_tick ();
	ctl_audio_tick ();
	ctl_snapshot_update ();
#endif
}
