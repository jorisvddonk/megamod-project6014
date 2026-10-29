/*
 * p6014 compatibility layer — ActivateStarShip() and helpers.
 *
 * Ported from project6014/sc2/src/uqm/build.c. MegaMod replaced this API with
 * AddEscortShips()/SetRaceAllied()/etc.; the p6014 campaign sources (planet
 * generators, game events) still speak the old API, so we keep a campaign-local
 * implementation instead of rewriting every call site.
 */

#include "compat.h"
#include <stdarg.h>
#if defined(__APPLE__) || defined(__linux__)
#include <execinfo.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "libs/reslib.h"
#include "uqm/lua/luastate.h"
#include "libs/threadlib.h"

#if defined(__APPLE__) || defined(__linux__)
static int p6014_crash_fd = -1;

static void
p6014_crash_handler (int sig)
{
	void *frames[64];
	int n;
	char buf[128];
	int len;

	n = backtrace (frames, 64);
	len = snprintf (buf, sizeof buf, "\n[p6014] CRASH signal=%d\n", sig);
	if (p6014_crash_fd >= 0 && write (p6014_crash_fd, buf, (size_t) len) < 0)
	{
		/* nothing else to do while crashing */
	}
	backtrace_symbols_fd (frames, n,
			p6014_crash_fd >= 0 ? p6014_crash_fd : 2);
	_exit (128 + sig);
}

static void
p6014_install_crash_handler (void)
{
	static int installed = 0;
	const char *path;

	if (installed)
		return;
	installed = 1;
	path = getenv ("P6014_DEBUG_LOG");
	if (!path || !*path)
		path = "/tmp/p6014-debug.log";
	p6014_crash_fd = open (path, O_WRONLY | O_APPEND | O_CREAT, 0644);
	if (p6014_crash_fd < 0)
		return;
	if (write (p6014_crash_fd, "\n[p6014] ===== process start =====\n", 36) < 0)
	{
		/* ignore */
	}
	signal (SIGSEGV, p6014_crash_handler);
	signal (SIGBUS, p6014_crash_handler);
	signal (SIGILL, p6014_crash_handler);
	signal (SIGABRT, p6014_crash_handler);
}
__attribute__((constructor))
static void
p6014_crash_handler_ctor (void)
{
	p6014_install_crash_handler ();
}
#else
static void
p6014_install_crash_handler (void)
{
}
#endif

void
p6014_log (const char *fmt, ...)
{
	p6014_install_crash_handler ();
	FILE *fp;
	const char *path = getenv ("P6014_DEBUG_LOG");
	va_list ap;

	if (!path || !*path)
		path = "/tmp/p6014-debug.log";
	fp = fopen (path, "a");
	if (!fp)
		return;
	fprintf (fp, "[p6014] ");
	va_start (ap, fmt);
	vfprintf (fp, fmt, ap);
	va_end (ap);
	fputc ('\n', fp);
	fclose (fp);
}

#include "../build.h"
#include "../globdata.h"
#include "../gamestr.h"
#include "../istrtab.h"
#include "../nameref.h"
#include "libs/strlib.h"
#include "libs/strings/strintrn.h"
#include "../starmap.h"
#include "../planets/planets.h"
#include "../sis.h"
#include "../master.h"
#include "../starbase.h"
#include "../colors.h"
#include "../units.h"
#include "../setup.h"
#include "libs/log.h"
#include "libs/mathlib.h"

/* RU price per ship, indexed by RACE_ID order (see races.h). */
static const COUNT race_ship_cost[] =
{
	1600,	/* ARILOU_SHIP */
	3000,	/* CHMMR_SHIP */
	1100,	/* HUMAN_SHIP */
	2300,	/* ORZ_SHIP */
	2000,	/* PKUNK_SHIP */
	 500,	/* SHOFIXTI_SHIP */
	1800,	/* SPATHI_SHIP */
	1600,	/* SUPOX_SHIP */
	1000,	/* THRADDASH_SHIP */
	2200,	/* UTWIG_SHIP */
	1200,	/* VUX_SHIP */
	2300,	/* YEHAT_SHIP */
	3600,	/* MELNORME_SHIP */
	1700,	/* DRUUGE_SHIP */
	1000,	/* ILWRATH_SHIP */
	2100,	/* MYCON_SHIP */
	4400,	/* SLYLANDRO_SHIP */
	 700,	/* UMGAH_SHIP */
	3000,	/* URQUAN_SHIP */
	 600,	/* ZOQFOTPIK_SHIP */
	1300,	/* SYREEN_SHIP */
	3000,	/* BLACK_URQUAN_SHIP */
	1900,	/* ANDROSYNTH_SHIP */
	2800,	/* CHENJESU_SHIP */
	1800,	/* MMRNMHRM_SHIP */
	2200,	/* BAUL_SHIP (p6014) */
	1600,	/* FOONFOON_SHIP (p6014) */
	2000,	/* LURG_SHIP (p6014) */
	3000,	/* ISD_SHIP (p6014) */
	3000,	/* SLYLANDRO_KOHRAH_SHIP (p6014) */
	2300,	/* YEHAT_REBEL_SHIP */
	   0	/* TRANSPORT_SHIP (p6014) */
};

COUNT
ActivateStarShip (COUNT which_ship, SIZE state)
{
	HFLEETINFO hFleet;

	hFleet = GetStarShipFromIndex (&GLOBAL (avail_race_q), which_ship);
	if (!hFleet)
		return 0;

	switch (state)
	{
		case SPHERE_TRACKING:
		case SPHERE_KNOWN:
		case SPHERE_INITIAL:
		{
			FLEET_INFO *FleetPtr;

			FleetPtr = LockFleetInfo (&GLOBAL (avail_race_q), hFleet);
			if (state == SPHERE_KNOWN)
				which_ship = FleetPtr->known_strength;
			else if (state == SPHERE_INITIAL)
			{
				FleetPtr->known_strength = -10;
				FleetPtr->known_loc = FleetPtr->loc;
			}
			else if (FleetPtr->actual_strength == 0)
			{
				if (FleetPtr->allied_state == DEAD_GUY)
					which_ship = 0;
			}
			else if (FleetPtr->known_strength <= 0
					&& FleetPtr->actual_strength != INFINITE_RADIUS)
			{
				FleetPtr->known_strength = 1;
				FleetPtr->known_loc = FleetPtr->loc;
			}
			UnlockFleetInfo (&GLOBAL (avail_race_q), hFleet);
			return which_ship;
		}
		case ESCORT_WORTH:
		{
			COUNT total = 0;
			HSHIPFRAG hStarShip, hNextShip;

			for (hStarShip = GetHeadLink (&GLOBAL (built_ship_q));
					hStarShip; hStarShip = hNextShip)
			{
				SHIP_FRAGMENT *StarShipPtr;

				StarShipPtr = LockShipFrag (&GLOBAL (built_ship_q), hStarShip);
				hNextShip = _GetSuccLink (StarShipPtr);
				if (StarShipPtr->race_id < ARRAY_SIZE (race_ship_cost))
					total += race_ship_cost[StarShipPtr->race_id];
				UnlockShipFrag (&GLOBAL (built_ship_q), hStarShip);
			}
			return total;
		}
		case ESCORTING_FLAGSHIP:
		{
			HSHIPFRAG hStarShip, hNextShip;

			for (hStarShip = GetHeadLink (&GLOBAL (built_ship_q));
					hStarShip; hStarShip = hNextShip)
			{
				BYTE ship_type;
				SHIP_FRAGMENT *StarShipPtr;

				StarShipPtr = LockShipFrag (&GLOBAL (built_ship_q), hStarShip);
				hNextShip = _GetSuccLink (StarShipPtr);
				ship_type = StarShipPtr->race_id;
				UnlockShipFrag (&GLOBAL (built_ship_q), hStarShip);
				if (ship_type == which_ship)
					return 1;
			}
			return 0;
		}
		case FEASIBILITY_STUDY:
			return (MAX_BUILT_SHIPS - CountLinks (&GLOBAL (built_ship_q)));
		case CHECK_ALLIANCE:
		{
			UWORD flags;
			FLEET_INFO *FleetPtr = LockFleetInfo (&GLOBAL (avail_race_q), hFleet);
			flags = FleetPtr->allied_state;
			UnlockFleetInfo (&GLOBAL (avail_race_q), hFleet);
			return flags;
		}
		case SET_ALLIED:
		case SET_NOT_ALLIED:
		{
			FLEET_INFO *FleetPtr = LockFleetInfo (&GLOBAL (avail_race_q), hFleet);

			if (FleetPtr->allied_state != DEAD_GUY)
				FleetPtr->allied_state = (state == SET_ALLIED) ? GOOD_GUY : BAD_GUY;
			UnlockFleetInfo (&GLOBAL (avail_race_q), hFleet);
			break;
		}
		case REMOVE_BUILT:
		{
			HSHIPFRAG hStarShip, hNextShip;
			BOOLEAN ship_removed = FALSE;

			for (hStarShip = GetHeadLink (&GLOBAL (built_ship_q));
					hStarShip; hStarShip = hNextShip)
			{
				BOOLEAN remove_ship;
				SHIP_FRAGMENT *StarShipPtr;

				StarShipPtr = LockShipFrag (&GLOBAL (built_ship_q), hStarShip);
				hNextShip = _GetSuccLink (StarShipPtr);
				remove_ship = (StarShipPtr->race_id == which_ship);
				UnlockShipFrag (&GLOBAL (built_ship_q), hStarShip);

				if (remove_ship)
				{
					ship_removed = TRUE;
					RemoveQueue (&GLOBAL (built_ship_q), hStarShip);
					FreeShipFrag (&GLOBAL (built_ship_q), hStarShip);
				}
			}

			if (ship_removed)
				DeltaSISGauges (UNDEFINED_DELTA, UNDEFINED_DELTA, UNDEFINED_DELTA);
			break;
		}
		default:
		{
			BYTE which_window;
			COUNT i;

			if (state <= 0)
				break;

			which_window = 0;
			for (i = 0; i < (COUNT)state; i++)
			{
				HSHIPFRAG hStarShip;
				HSHIPFRAG hOldShip;
				SHIP_FRAGMENT *StarShipPtr;

				hStarShip = CloneShipFragment (which_ship,
						&GLOBAL (built_ship_q), 0);
				if (!hStarShip)
					break;

				RemoveQueue (&GLOBAL (built_ship_q), hStarShip);

				while ((hOldShip = GetStarShipFromIndex (&GLOBAL (built_ship_q),
						which_window++)))
				{
					BYTE win_loc;

					StarShipPtr = LockShipFrag (&GLOBAL (built_ship_q), hOldShip);
					win_loc = StarShipPtr->index;
					UnlockShipFrag (&GLOBAL (built_ship_q), hOldShip);
					if (which_window <= win_loc)
						break;
				}

				StarShipPtr = LockShipFrag (&GLOBAL (built_ship_q), hStarShip);
				StarShipPtr->index = which_window - 1;
				UnlockShipFrag (&GLOBAL (built_ship_q), hStarShip);

				InsertQueue (&GLOBAL (built_ship_q), hStarShip, hOldShip);
			}

			DeltaSISGauges (UNDEFINED_DELTA, UNDEFINED_DELTA, UNDEFINED_DELTA);
		}
	}

	return 0;
}




/* p6014 hyperspace sun frames (loaded by init.c under P6014_CAMPAIGN). */
FRAME hyperspacesuns = 0;


/*
 * Campaign replacement for MegaMod's InitStarseed(): copy the p6014 starmap
 * into the mutable star_array and reset the shared tables, without running
 * MegaMod's seeded plot placement (p6014 uses fixed homeworlds).
 */
extern STAR_DESC starmap_array[];
extern const BYTE element_array[];
extern const PlanetFrame planet_array[];
extern POINT constell_array[];

BOOLEAN
p6014_init_starseed (void)
{
	COUNT i;

	for (i = 0; i < NUM_SOLAR_SYSTEMS + 1 + NUM_HYPER_VORTICES + 1 + 1; ++i)
		star_array[i] = starmap_array[i];

	Elements = element_array;
	PlanData = planet_array;
	constel_array = constell_array;
	optShipSeed = false;
	optSeedType = 0;

	// MegaMod addresses homeworlds through plot_map[] (sphere-of-influence
	// positions, fleet seeding, autopilot targets). Populate it from the star
	// table: p6014 marks each homeworld with the Index field, and DefaultPlot
	// maps Index -> star for us.
	InitPlot (plot_map);
	DefaultPlot (plot_map, star_array);

	{
		COUNT orz = NUM_SOLAR_SYSTEMS, spathi = NUM_SOLAR_SYSTEMS;
		COUNT j;

		for (j = 0; j < NUM_SOLAR_SYSTEMS; ++j)
		{
			if (star_array[j].Index == ORZ_DEFINED)
				orz = j;
			else if (star_array[j].Index == SPATHI_DEFINED)
				spathi = j;
		}
		p6014_log ("starseed: orz star=%d (%d,%d) plot=(%d,%d)", (int) orz,
				(int) star_array[orz].star_pt.x, (int) star_array[orz].star_pt.y,
				(int) plot_map[ORZ_DEFINED].star_pt.x,
				(int) plot_map[ORZ_DEFINED].star_pt.y);
		p6014_log ("starseed: spathi star=%d (%d,%d) plot=(%d,%d)",
				(int) spathi,
				(int) star_array[spathi].star_pt.x,
				(int) star_array[spathi].star_pt.y,
				(int) plot_map[SPATHI_DEFINED].star_pt.x,
				(int) plot_map[SPATHI_DEFINED].star_pt.y);
	}
	return TRUE;
}


/* p6014 resolution-factor-changed flag (MegaMod setupmenu has no equivalent). */
BOOLEAN resFactorWasChanged = FALSE;


/* p6014 hires-pack availability flags (MegaMod uses HDPackPresent). */
BOOLEAN hires2xPackPresent = FALSE;
BOOLEAN hires4xPackPresent = FALSE;


/* p6014 restart mouse-button global (MegaMod uses input state instead). */
volatile int MouseButtonDown = 0;

const char *
p6014_res_string (const char *key)
{
	return res_GetString (key);
}

// Name-based state helpers used by p6014 comm sources.
void
SetGameStateByName (const char *name, BYTE val)
{
	setGameStateUint (name, val);
}

BYTE
GetGameStateByName (const char *name)
{
	return (BYTE) getGameStateUint (name);
}

/* On-demand mutex backing p6014's GraphicsLock calls (see compat.h). */
void *
p6014_graphics_lock (void)
{
	static Mutex lock;

	if (!lock)
		lock = CreateMutex ("p6014 graphics lock", SYNC_CLASS_TOPLEVEL);
	return lock;
}

/* Ported from p6014 commglue.c: resolves one of the alliance-name phrases. */
void
GetAllianceName (UNICODE *buf, RESPONSE_REF name_1)
{
	COUNT i;
	STRING S;

	i = GET_GAME_STATE (NEW_ALLIANCE_NAME);
	S = SetAbsStringTableIndex (CommData.ConversationPhrases, (name_1 - 1) + i);
	strcpy (buf, (UNICODE *)GetStringAddress (S));
	if (i == 3)
	{
		strcat (buf, GLOBAL_SIS (CommanderName));
		strcat (buf, (UNICODE *)GetStringAddress (SetRelStringTableIndex (S, 1)));
	}
}

const UNICODE *
p6014_game_string (const char *name)
{
	STRING_TABLE table;
	COUNT i;

	if (!GameStrings || !name)
		return NULL;
	table = GetStringTable (GameStrings);
	if (!table || !(table->flags & HAS_NAMEINDEX))
		return NULL;

	// MegaMod's table keeps the entry names after the values; scan them
	// directly instead of relying on the (absent) name hash.
	for (i = 0; i < table->size; i++)
	{
		const char *entry_name = table->strings[table->size + i].data;

		if (entry_name && strcmp (entry_name, name) == 0)
			return (const UNICODE *) table->strings[i].data;
	}
	return NULL;
}

const UNICODE *
p6014_game_string_or (const char *name, COUNT fallback)
{
	const UNICODE *s = p6014_game_string (name);

	return s ? s : GAME_STRING (fallback);
}

/* Startup diagnostic: how many strings the runtime table actually has. */
void
p6014_log_gamestrings (void)
{
	STRING_TABLE t;
	COUNT sample[] = { 597, 639, 652, 667, 674, 679, 682, 691 };
	COUNT i;

	p6014_ensure_gamestrings ();
	if (!GameStrings)
	{
		p6014_log ("gamestrings: GameStrings is NULL");
		return;
	}
	t = GetStringTable (GameStrings);
	p6014_log ("gamestrings: entries=%d flags=%d names=%d",
			t ? (int) t->size : -1, t ? t->flags : -1,
			(t && (t->flags & HAS_NAMEINDEX)) ? 1 : 0);
	for (i = 0; i < sizeof sample / sizeof sample[0]; i++)
	{
		STRING s = SetAbsStringTableIndex (GameStrings, sample[i]);

		p6014_log ("gamestrings[%d] = %s", (int) sample[i],
				s ? (const char *) GetStringAddress (s) : "<null entry>");
	}
}

/* The campaign init path skips MegaMod's InitKernel(), which is where the
 * gamestrings table is loaded; load it on demand. */
STRING P6014GameStrings;

void
p6014_ensure_gamestrings (void)
{
	STRING table;

	if (!P6014GameStrings)
	{
		P6014GameStrings = CaptureStringTable (LoadStringTableFile (
				contentDir, "base/p6014-gamestrings.txt"));
		p6014_log ("gamestrings: p6014 table -> %p entries=%d",
				(void *) P6014GameStrings,
				(int) GetStringTableCount (P6014GameStrings));
	}
	if (GameStrings)
		return;
	table = LoadStringTable (STARCON_GAME_STRINGS);
	GameStrings = CaptureStringTable (table);
	p6014_log ("gamestrings: loaded on demand -> %p entries=%d",
			(void *) GameStrings,
			(int) GetStringTableCount (GameStrings));
}

/* p6014's global nebula/starfield frame used by its starmap background. */
FRAME nebulaeFrame = 0;

FRAME
p6014_nebulae_frame (void)
{
	if (!nebulaeFrame)
		nebulaeFrame = CaptureDrawable (LoadGraphic ("graphics.nebulae"));
	return nebulaeFrame;
}

/*
 * Project 6014's sphere-of-influence centres live in each ship source's
 * FLEET_STUFF initialiser. The campaign compiles MegaMod's ship sources, so
 * every fleet would otherwise sit at MegaMod's coordinates (original-game
 * locations) no matter what the star table says. This table carries p6014's
 * values (radius, centre) per species.
 */
typedef struct
{
	SPECIES_ID species;
	COUNT radius;
	COORD x, y;
} P6014_FLEET_ENTRY;

static const P6014_FLEET_ENTRY p6014_fleets[] =
{
	{ ANDROSYNTH_ID, 0, 6816, 4970 },
	{ ARILOU_ID, 0, 438, 6372 },
	{ BAUL_ID, 0, 0, 0 },
	{ KOHR_AH_ID, 4000 / SPHERE_RADIUS_INCREMENT * 2, 9999, 9999 },
	{ CHENJESU_ID, 0, 0, 0 },
	{ CHMMR_ID, 1400 / SPHERE_RADIUS_INCREMENT * 2, 5562, 8518 },
	{ DRUUGE_ID, 0, 0, 0 },
	{ FOONFOON_ID, 0, 0, 0 },
	{ EARTHLING_ID, 400 / SPHERE_RADIUS_INCREMENT * 2, 6752, 7450 },
	{ ILWRATH_ID, 0, 0, 0 },
	{ ISD_ID, 0, 0, 0 },
	{ LURG_ID, 0, 3710, 4389 },
	{ MMRNMHRM_ID, 0, 0, 0 },
	{ MYCON_ID, 0, 0, 0 },
	{ ORZ_ID, 350 / SPHERE_RADIUS_INCREMENT * 2, 8587, 8566 },
	{ PKUNK_ID, 0, 0, 0 },
	{ SHOFIXTI_ID, 250 / SPHERE_RADIUS_INCREMENT * 2, 7908, 6269 },
	{ SLYLANDRO_KOHRAH_ID, 4000 / SPHERE_RADIUS_INCREMENT * 2, 9999, 9999 },
	{ SLYLANDRO_ID, 0, 0, 0 },
	{ SPATHI_ID, 50 / SPHERE_RADIUS_INCREMENT * 2, 7416, 9687 },
	{ SUPOX_ID, 0, 0, 0 },
	{ SYREEN_ID, 350 / SPHERE_RADIUS_INCREMENT * 2, 9125, 9770 },
	{ THRADDASH_ID, 0, 0, 0 },
	{ UMGAH_ID, 0, 0, 0 },
	{ UR_QUAN_ID, 0, 0, 0 },
	{ UTWIG_ID, 0, 0, 0 },
	{ VUX_ID, 50 / SPHERE_RADIUS_INCREMENT * 2, 9333, 7687 },
	{ YEHAT_ID, 800 / SPHERE_RADIUS_INCREMENT * 2, 9923, 6294 },
	{ ZOQFOTPIK_ID, 0, 0, 0 },
};

void
p6014_apply_fleet_table (void)
{
	HFLEETINFO hFleet, hNextFleet;
	COUNT i;

	for (hFleet = GetHeadLink (&GLOBAL (avail_race_q));
			hFleet; hFleet = hNextFleet)
	{
		FLEET_INFO *FleetPtr = LockFleetInfo (&GLOBAL (avail_race_q), hFleet);

		hNextFleet = _GetSuccLink (FleetPtr);
		for (i = 0; i < ARRAY_SIZE (p6014_fleets); ++i)
		{
			if (p6014_fleets[i].species != FleetPtr->SpeciesID)
				continue;
			FleetPtr->actual_strength = p6014_fleets[i].radius;
			FleetPtr->known_strength = p6014_fleets[i].radius;
			FleetPtr->known_loc.x = p6014_fleets[i].x;
			FleetPtr->known_loc.y = p6014_fleets[i].y;
			FleetPtr->loc = FleetPtr->known_loc;
			break;
		}
		UnlockFleetInfo (&GLOBAL (avail_race_q), hFleet);
	}
	p6014_log ("fleets: applied p6014 SoI table");
}


/* MegaMod's sis.c keeps these static; the p6014 fuel-gauge code needs them. */
static DWORD
p6014_fuel_total (void)
{
	return GLOBAL_SIS (FuelOnBoard);
}

static BOOLEAN
p6014_fuel_tank_for_unit (DWORD unitNr, COUNT *slotNr, DWORD *compartmentNr)
{
	COUNT slotI = NUM_MODULE_SLOTS;
	DWORD capacity = FUEL_RESERVE;

	while (slotI--)
	{
		BYTE moduleType = GLOBAL_SIS (ModuleSlots[slotI]);

		capacity += GetModuleFuelCapacity (moduleType);
		if (unitNr < capacity)
		{
			*slotNr = slotI;
			*compartmentNr = capacity - unitNr;
			return TRUE;
		}
	}
	return FALSE;
}

/* Ported from p6014's sis.c: the Explorer fuel gauge geometry that the
 * p6014 outfit/shipyard screens drive. */
DWORD
GetFTankCapacity (POINT *ppt)
{
	DWORD capacity;

	capacity = GetFuelTankCapacity();

	if (GET_GAME_STATE(WHICH_SHIP_PLAYER_HAS) == CHMMR_EXPLORER_SHIP)
	{
		if (ppt)
		{
			COUNT which_row;
			static const Color fuel_colors[] = FUEL_COLOR_TABLE;
	  
			which_row = (COUNT)(p6014_fuel_total() * EXPLORER_MAX_FUEL_BARS
					    / (EXPLORER_FUEL_CAPACITY));
	
			ppt->x = (31 << RESOLUTION_FACTOR) + which_row; // JMS_GFX
			ppt->y = RES_CASE(22, 48, 97); // JMS_GFX
		
			which_row = (COUNT)(p6014_fuel_total() * 10 / (EXPLORER_FUEL_CAPACITY));
				
			SetContextForeGroundColor (fuel_colors[which_row]);
			SetContextBackGroundColor (fuel_colors[which_row + 1]);
		}
	}
	else
	{
		DWORD fuelAmount;
		COUNT slotNr;
		DWORD compartmentNr;
		BYTE moduleType;
		DWORD volume;

		COUNT rowNr;
				
		static const Color fuelColors[] = FUEL_COLOR_TABLE;

		fuelAmount = p6014_fuel_total ();
		if (fuelAmount < FUEL_RESERVE)
		{
			// Fuel is in the SIS reserve, not in a fuel tank.
			// *ppt is unchanged
			return capacity;
		}
		if (!p6014_fuel_tank_for_unit (fuelAmount, &slotNr, &compartmentNr))
		{
			// Fuel does not fit. *ppt is unchanged.
			return capacity;
		}

		moduleType = GLOBAL_SIS (ModuleSlots[slotNr]);
		volume = GetModuleFuelCapacity (moduleType);

		rowNr = ((volume - compartmentNr) * MAX_FUEL_BARS / HEFUEL_TANK_CAPACITY);
		
		ppt->x = (21 << RESOLUTION_FACTOR) + (slotNr * SHIP_PIECE_OFFSET);
		if (volume == FUEL_TANK_CAPACITY)
			ppt->y = (27 << RESOLUTION_FACTOR) - rowNr;
		else
			ppt->y = (30 << RESOLUTION_FACTOR) - rowNr;

		assert (rowNr + 1 < (COUNT) (sizeof fuelColors / sizeof fuelColors[0]));
		SetContextForeGroundColor (fuelColors[rowNr]);
		SetContextBackGroundColor (fuelColors[rowNr + 1]);
	}

	return capacity;
}

#ifdef P6014_CAMPAIGN
/* MegaMod's fleet-point helpers live in its shipyard.c, which the
 * campaign replaces with p6014's; build.c still calls them. */
COUNT
ShipPoints (HFLEETINFO hFleet)
{
	if (!hFleet)
		return 0;
	FLEET_INFO *FleetPtr = LockFleetInfo (&GLOBAL (avail_race_q), hFleet);

	COUNT shipCost = GetShipCostFromIndex (FindMasterShipIndex
			(FleetPtr->SpeciesID));

	UnlockFleetInfo (&GLOBAL (avail_race_q), hFleet);
	return shipCost;
}

COUNT
ShipCost (BYTE race_id)
{
	return ShipPoints (GetStarShipFromIndex
			(&GLOBAL (avail_race_q), race_id)) * 100;
}

static SIZE
p6014_ally_points (void)
{
	BYTE i;
	SIZE maxPoints = DIF_CASE (60, 90, 30);

	for (i = ARILOU_SHIP; i <= LAST_MELEE_ID; i++)
	{
		HFLEETINFO hFleet = GetStarShipFromIndex (&GLOBAL (avail_race_q), i);
		FLEET_INFO *FleetPtr;

		if (!hFleet)
			continue;
		FleetPtr = LockFleetInfo (&GLOBAL (avail_race_q), hFleet);
		if (!FleetPtr)
			continue;
		if (FleetPtr->allied_state == GOOD_GUY)
			maxPoints += ShipPoints (hFleet) * DIF_CASE (2, 3, 1);
		UnlockFleetInfo (&GLOBAL (avail_race_q), hFleet);
	}
	return maxPoints;
}

static SIZE
p6014_escort_points (void)
{
	HSHIPFRAG hStarShip, hNextShip;
	SIZE total = 0;

	for (hStarShip = GetHeadLink (&GLOBAL (built_ship_q));
			hStarShip; hStarShip = hNextShip)
	{
		SHIP_FRAGMENT *StarShipPtr;

		StarShipPtr = LockShipFrag (&GLOBAL (built_ship_q), hStarShip);
		hNextShip = _GetSuccLink (StarShipPtr);
		total += ShipPoints (GetStarShipFromIndex (&GLOBAL (avail_race_q),
				StarShipPtr->race_id));
		UnlockShipFrag (&GLOBAL (built_ship_q), hStarShip);
	}
	return total;
}

BOOLEAN
CanBuyPoints (HFLEETINFO hFleet)
{
	if ((!optFleetPointSys && !DIF_HARD)
			|| GET_GAME_STATE (CHMMR_BOMB_STATE) == 3)
		return TRUE;

	return ShipPoints (hFleet) <= (p6014_ally_points () - p6014_escort_points ());
}

#endif /* P6014_CAMPAIGN */
