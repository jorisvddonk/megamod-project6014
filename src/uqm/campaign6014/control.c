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
 *   goto star <x> <y> move the flagship to universe (starmap) coordinates
 *                     <x> <y> in hyperspace; a solar system is left first if
 *                     needed. If <x> <y> is exactly a star, the ship enters
 *                     that system, just like flying into it would.
 *   encounters on|off test switch, default on. While off, random hyperspace
 *                     encounters and in-system NPC fleets are not spawned.
 *                     Encounters the test asks for (goto planet, the
 *                     starbase trigger) are unaffected.
 *   state             log the current activity, space, ship coordinates and
 *                     system to the log (there is no reply channel)
 *
 * Blocking helpers (campaign build; the socket thread waits, so the next line
 * is not read until the condition holds or the timeout expires):
 *   await ip|hyperspace|orbit|ready|encounter|no-encounter [ms]
 *   await system|planet <n> [ms]
 *   await star <x> <y> [ms]
 *   assert <same conditions>
 * Any condition may be negated with a "no-" prefix (no-orbit, no-encounter,
 * no-ip, ...). Await defaults to a 20 s timeout and logs the match or the
 * timeout with the state it saw. Assert fails fast: it logs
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
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#ifdef P6014_CAMPAIGN
/* Game state touched by the automation commands. Only the campaign build has
 * these; the classic build keeps the key-injection behaviour alone. */
#include "globdata.h"
#include "planets/planets.h"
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
	CTL_ENCOUNTERS,
	CTL_STATE
};

#define CTL_QUEUE_LEN 64

typedef struct
{
	int op;
	int a;
	int b;
} CTL_COMMAND;

static CTL_COMMAND ctl_queue[CTL_QUEUE_LEN];
static int ctl_head, ctl_tail, ctl_used;
static pthread_mutex_t ctl_queue_lock = PTHREAD_MUTEX_INITIALIZER;
/* Random spawns are allowed unless a test turns them off; a normal run never
 * sets P6014_CONTROL, so this is always on for players. */
static int ctl_encounters_enabled = 1;

static void
ctl_enqueue (int op, int a, int b)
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
	ctl_tail = (ctl_tail + 1) % CTL_QUEUE_LEN;
	++ctl_used;
	pthread_mutex_unlock (&ctl_queue_lock);
}

static int
ctl_dequeue (int *op, int *a, int *b)
{
	int have;

	pthread_mutex_lock (&ctl_queue_lock);
	have = (ctl_used > 0);
	if (have)
	{
		*op = ctl_queue[ctl_head].op;
		*a = ctl_queue[ctl_head].a;
		*b = ctl_queue[ctl_head].b;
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
	control_log ("control: goto planet %d: entering orbit (system=%d,"
			" ip_planet=%d)", n,
			CurStarDescPtr ? (int) (CurStarDescPtr - star_array) : -1,
			(int) GLOBAL (ip_planet));
}

/* goto star <x> <y>: move the flagship to universe coordinates (x, y).
 * In hyperspace this is the same move the debug warp uses; leaving a solar
 * system first is done by asking the flight loop to end (END_INTERPLANETARY),
 * with the destination already written into the hyperspace coordinates. */
static void
ctl_goto_star (int x, int y)
{
	ACTIVITY act = GLOBAL (CurrentActivity);

	if (act & (CHECK_ABORT | CHECK_LOAD))
	{
		control_log ("control: goto star %d %d ignored: abort/load pending",
				x, y);
		return;
	}
	if (x < 0 || x > MAX_X_UNIVERSE || y < 0 || y > MAX_Y_UNIVERSE)
	{
		control_log ("control: goto star %d %d ignored: coordinates must be"
				" 0-%d", x, y, MAX_X_UNIVERSE);
		return;
	}

	if (LOBYTE (act) == IN_INTERPLANETARY)
	{
		if (pSolarSysState == NULL)
		{
			control_log ("control: goto star %d %d ignored: no solar system"
					" state", x, y);
			return;
		}
		if (pSolarSysState->InOrbit)
		{
			control_log ("control: goto star %d %d ignored: in orbit, leave"
					" the planet first", x, y);
			return;
		}
		GLOBAL_SIS (log_x) = UNIVERSE_TO_LOGX (x);
		GLOBAL_SIS (log_y) = UNIVERSE_TO_LOGY (y);
		GLOBAL (autopilot.x) = ~0;
		GLOBAL (autopilot.y) = ~0;
		ZeroVelocityComponents (&GLOBAL (velocity));
		// The flight loop notices this, tears the system down and the game
		// loop then enters hyperspace at the coordinates set above.
		GLOBAL (CurrentActivity) |= END_INTERPLANETARY;
		control_log ("control: goto star %d %d: leaving the system,"
				" hyperspace log=(%d,%d)", x, y,
				(int) GLOBAL_SIS (log_x), (int) GLOBAL_SIS (log_y));
		return;
	}

	if (LOBYTE (act) != IN_HYPERSPACE)
	{
		control_log ("control: goto star %d %d ignored: not in hyperspace"
				" (activity=0x%04x)", x, y, (unsigned) act);
		return;
	}
	if (GET_GAME_STATE (ARILOU_SPACE_SIDE) > 1
			|| GET_GAME_STATE (ORZ_SPACE_SIDE) > 1)
	{
		control_log ("control: goto star %d %d ignored: in quasispace/orz"
				" space, coordinates differ", x, y);
		return;
	}

	GLOBAL (autopilot.x) = x;
	GLOBAL (autopilot.y) = y;
	// Reuse the engine's own instant move: it sets the hyperspace position
	// from the autopilot destination and enters a solar system if the
	// flagship lands exactly on a star (what flying into it does).
	doInstantMove ();
	control_log ("control: goto star %d %d: hyperspace log=(%d,%d)%s", x, y,
			(int) GLOBAL_SIS (log_x), (int) GLOBAL_SIS (log_y),
			(GLOBAL (CurrentActivity) & START_INTERPLANETARY)
			? ", entering the system at those coordinates" : "");
}

static void
ctl_log_state (void)
{
	ACTIVITY act = GLOBAL (CurrentActivity);
	char flags[128] = "";
	int system = -1;
	const char *space;

	if (CurStarDescPtr)
		system = (int) (CurStarDescPtr - star_array);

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

	control_log ("control: state activity=0x%04x (%s) flags=[%s] space=%s"
			" ship=(%d,%d) ip_location=(%d,%d) log=(%d,%d)"
			" system=%d star=(%d,%d) planets=%d orbit=%d"
			" in_system=%d encounters=%s",
			(unsigned) act, ctl_activity_name (act), flags, space,
			(int) GLOBAL (ShipStamp.origin.x),
			(int) GLOBAL (ShipStamp.origin.y),
			(int) GLOBAL (ip_location.x), (int) GLOBAL (ip_location.y),
			(int) GLOBAL_SIS (log_x), (int) GLOBAL_SIS (log_y),
			system,
			CurStarDescPtr ? (int) CurStarDescPtr->star_pt.x : -1,
			CurStarDescPtr ? (int) CurStarDescPtr->star_pt.y : -1,
			pSolarSysState ? (int) pSolarSysState->SunDesc[0].NumPlanets
					: -1,
			(pSolarSysState && pSolarSysState->InOrbit
					&& pSolarSysState->pOrbitalDesc)
					? (int) planetIndex (pSolarSysState,
							pSolarSysState->pOrbitalDesc) + 1 : 0,
			playerInSolarSystem () ? 1 : 0,
			ctl_encounters_enabled ? "on" : "off");
}

/* ---- live state snapshot, for the blocking "await" commands -------------
 * Filled once per frame on the game thread; the socket thread only reads it.
 */
typedef struct
{
	int valid;
	int space;      /* 0 other, 1 ip, 2 hyperspace, 3 quasispace, 4 orzspace */
	int in_system;
	int system;     /* star_array index, -1 outside a system */
	int orbit;      /* planet number, 1-based, 0 when not in orbit */
	int encounter;  /* START_ENCOUNTER or IN_BATTLE pending/active */
	int universe_x, universe_y;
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

	if (CurStarDescPtr)
		s.system = (int) (CurStarDescPtr - star_array);
	s.in_system = playerInSolarSystem () ? 1 : 0;
	if (pSolarSysState && pSolarSysState->InOrbit
			&& pSolarSysState->pOrbitalDesc)
		s.orbit = (int) planetIndex (pSolarSysState,
				pSolarSysState->pOrbitalDesc) + 1;
	s.encounter = (act & (START_ENCOUNTER | IN_BATTLE)) ? 1 : 0;
	s.universe_x = (int) LOGX_TO_UNIVERSE (GLOBAL_SIS (log_x));
	s.universe_y = (int) LOGY_TO_UNIVERSE (GLOBAL_SIS (log_y));
	s.valid = 1;

	pthread_mutex_lock (&ctl_snap_lock);
	ctl_snap = s;
	pthread_mutex_unlock (&ctl_snap_lock);
}

#define CTL_STAR_TOLERANCE 60

static int
ctl_await_match (const char *what, long a, long b, char *why, size_t whysz)
{
	CTL_SNAPSHOT s;
	int ok = 0;

	pthread_mutex_lock (&ctl_snap_lock);
	s = ctl_snap;
	pthread_mutex_unlock (&ctl_snap_lock);

	if (!s.valid)
	{
		snprintf (why, whysz, "no state yet");
		return 0;
	}

	if (strcasecmp (what, "ready") == 0)
		ok = (s.space == 1 || s.space == 2);
	else if (strcasecmp (what, "ip") == 0)
		ok = (s.space == 1);
	else if (strcasecmp (what, "hyperspace") == 0)
		ok = (s.space == 2);
	else if (strcasecmp (what, "orbit") == 0)
		ok = (s.orbit > 0);
	else if (strcasecmp (what, "planet") == 0)
		ok = (s.orbit == (int) a);
	else if (strcasecmp (what, "system") == 0)
		ok = (s.system == (int) a);
	else if (strcasecmp (what, "encounter") == 0)
		ok = s.encounter;
	else if (strcasecmp (what, "no-encounter") == 0)
		ok = !s.encounter;
	else if (strcasecmp (what, "star") == 0)
		ok = (abs (s.universe_x - (int) a) <= CTL_STAR_TOLERANCE
				&& abs (s.universe_y - (int) b) <= CTL_STAR_TOLERANCE);

	snprintf (why, whysz, "space=%d system=%d orbit=%d encounter=%d"
			" universe=(%d,%d)", s.space, s.system, s.orbit,
			s.encounter, s.universe_x, s.universe_y);
	return ok;
}

/* Any condition may be negated with a "no-" prefix. */
static int
ctl_cond_match (const char *what, long a, long b, char *why, size_t whysz)
{
	if (strncasecmp (what, "no-", 3) == 0)
		return !ctl_await_match (what + 3, a, b, why, whysz);
	return ctl_await_match (what, a, b, why, whysz);
}

static void
ctl_await (const char *what, long a, long b, long timeout_ms)
{
	char why[160];
	struct timespec start, now;
	long waited = 0;

	clock_gettime (CLOCK_MONOTONIC, &start);
	for (;;)
	{
		if (ctl_cond_match (what, a, b, why, sizeof why))
		{
			control_log ("control: await %s %ld %ld: matched after %ldms",
					what, a, b, waited);
			return;
		}
		if (waited >= timeout_ms)
		{
			control_log ("control: await %s %ld %ld: TIMEOUT after %ldms"
					" (%s)", what, a, b, waited, why);
			return;
		}
		usleep (15000);
		clock_gettime (CLOCK_MONOTONIC, &now);
		waited = (now.tv_sec - start.tv_sec) * 1000
				+ (now.tv_nsec - start.tv_nsec) / 1000000;
	}
}

static void
ctl_assert (const char *what, long a, long b)
{
	char why[160];

	if (ctl_cond_match (what, a, b, why, sizeof why))
	{
		control_log ("control: assert %s %ld %ld: ok", what, a, b);
		return;
	}

	control_log ("control: ASSERT FAILED: %s %ld %ld (%s) -- aborting run",
			what, a, b, why);
	fflush (NULL);
	abort ();
}

static void
ctl_execute (int op, int a, int b)
{
	switch (op)
	{
		case CTL_GOTO_PLANET:
			ctl_goto_planet (a);
			break;
		case CTL_GOTO_STAR:
			ctl_goto_star (a, b);
			break;
		case CTL_ENCOUNTERS:
			ctl_encounters_enabled = (a != 0);
			control_log ("control: encounters %s",
					ctl_encounters_enabled ? "on" : "off");
			break;
		case CTL_STATE:
			ctl_log_state ();
			break;
		default:
			break;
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
			ctl_enqueue (CTL_GOTO_PLANET, (int) a, 0);
		else if (got >= 3 && strcasecmp (what, "star") == 0)
			ctl_enqueue (CTL_GOTO_STAR, (int) a, (int) b);
		else
			control_log ("control: usage: goto planet <n> |"
					" goto star <x> <y>");
	}
	else if (strcasecmp (cmd, "encounters") == 0)
	{
		if (strcasecmp (arg, "on") == 0)
			ctl_enqueue (CTL_ENCOUNTERS, 1, 0);
		else if (strcasecmp (arg, "off") == 0)
			ctl_enqueue (CTL_ENCOUNTERS, 0, 0);
		else
			control_log ("control: usage: encounters on|off");
	}
	else if (strcasecmp (cmd, "state") == 0)
		ctl_enqueue (CTL_STATE, 0, 0);
	else if (strcasecmp (cmd, "await") == 0
			|| strcasecmp (cmd, "assert") == 0)
	{
		int is_assert = (strcasecmp (cmd, "assert") == 0);
		/* await <cond> [n [m]] [timeout_ms] */
		char tok[6][32] = { { 0 } };
		int ntok = sscanf (line, "%*s %31s %31s %31s %31s %31s",
				tok[0], tok[1], tok[2], tok[3], tok[4]);
		long timeout = 20000, a = 0, b = 0;
		int args = 0, ti = 1;

		if (ntok < 1)
			control_log ("control: usage: await <cond> [args] [ms]");
		else if (strcasecmp (tok[0], "star") == 0)
			args = 2;
		else if (strcasecmp (tok[0], "planet") == 0
				|| strcasecmp (tok[0], "system") == 0)
			args = 1;

		if (!is_assert && ntok >= 1 + args + 1)
			timeout = atol (tok[1 + args]);
		if (args >= 1)
			a = atol (tok[1]);
		if (args >= 2)
			b = atol (tok[2]);
		(void) ti;

		if (is_assert)
			ctl_assert (tok[0], a, b);
		else
			ctl_await (tok[0], a, b, timeout);
	}
#else
	else if (strcasecmp (cmd, "goto") == 0
			|| strcasecmp (cmd, "encounters") == 0
			|| strcasecmp (cmd, "state") == 0)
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

	if (!getenv ("P6014_CONTROL"))
		return;
	path = getenv ("P6014_CONTROL_SOCKET");
	if (!path || !*path)
		path = "/tmp/p6014-input.sock";
	pthread_create (&thread, NULL, p6014_control_thread, (void *) path);
	pthread_detach (thread);
}

/* Called from the game thread once per frame (DoInput()); applies whatever
 * the socket thread queued since the last frame. A no-op in classic builds
 * and while P6014_CONTROL is unset (nothing is ever queued). */
void
p6014_control_poll (void)
{
#ifdef P6014_CAMPAIGN
	int op, a, b;

	while (ctl_dequeue (&op, &a, &b))
		ctl_execute (op, a, b);
	ctl_snapshot_update ();
#endif
}
