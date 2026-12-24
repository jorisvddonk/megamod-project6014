/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

/*
 * This file contains code for connecting storing the game state in Lua.
 */

#include "luastate.h"
#ifdef P6014_CAMPAIGN
#include "campaign6014/compat.h"
#endif
#include "luainit.h"
#include "uqm/globdata.h"
#include "libs/log.h"
#include "libs/scriptlib.h"

// We store the game state in the global Lua context, in the Lua registry.

static void luaUqm_initStatePropertyTable(lua_State *luaState);
static void luaUqm_initEventTable(lua_State *luaState);
static void luaUqm_registerExtraGameStateProps(lua_State *luaState);

lua_State *luaUqm_globalState = NULL;
static const char statePropRegistryKey[] = "uqm_state_prop_registryKey";
static const char statePropBitWidthKey[] = "uqm_state_prop_bitwidthKey";
static const char statePropRevisionKey[] = "uqm_state_prop_revisionKey";
static const char statePropOrderKey[] =    "uqm_state_prop_orderKey";
static const char eventRegistryKey[] =     "uqm_event_registryKey";

/* Extra game states that p6014 added before MegaMod moved the save-state
 * bitmap into Lua (content/script/initgame/initprops.lua).  They are registered
 * here, after the content init script, so the runtime Lua bitmap still saves
 * them without requiring a patched content pack.  Revision 7 carries the
 * syreen story states that both campaigns use; revision 8 carries the
 * Project 6014 campaign states. */
static const GameStateBitMap p6014SyreenStates[] = {
	{ "SYREEN_MET", 2 },
	{ "SYREEN_WILL_GIVE_VESSEL", 1 },
	{ NULL, 0 }
};

#ifdef P6014_CAMPAIGN
static const GameStateBitMap p6014CampaignStates[] = {
	{ "PLAYER_VISITED_BETA_NAOS", 1 },
	{ "MELNORME_ECHINOSOL_TYPE_FOUND", 2 },
	{ "MELNORME_FLORA_FLATULENSIS_TYPE_FOUND", 2 },
	{ "MELNORME_HOPPING_HATCHLING_TYPE_FOUND", 2 },
	{ "MELNORME_DIZZY_FNARBLE_TYPE_FOUND", 2 },
	{ "MELNORME_FLAGELLUM_PEST_TYPE_FOUND", 2 },
	{ "MELNORME_FLYING_OHAIRY_TYPE_FOUND", 2 },
	{ "MELNORME_BOBBING_WHIBBIT_TYPE_FOUND", 2 },
	{ "MELNORME_MUDDY_MORPHLEGM_TYPE_FOUND", 2 },
	{ "MELNORME_ULTRAMOEBA_TYPE_FOUND", 2 },
	{ "MELNORME_ELECTROPTERA_TYPE_FOUND", 2 },
	{ "MELNORME_QUARTZERBACK_TYPE_FOUND", 2 },
	{ "MELNORME_TUBERUS_HUMUNGUS_TYPE_FOUND", 2 },
	{ "MELNORME_VENUS_FRYTRAP_TYPE_FOUND", 2 },
	{ "MELNORME_WATCHFUL_WILLOW_TYPE_FOUND", 2 },
	{ "MELNORME_XEROPHYTIC_AUTOVORE_TYPE_FOUND", 2 },
	{ "MELNORME_MIGRATOR_BLIMP_TYPE_FOUND", 2 },
	{ "MELNORME_TENTACLE_DUJOUR_TYPE_FOUND", 2 },
	{ "MELNORME_VANISHING_VERMIN_TYPE_FOUND", 2 },
	{ "MELNORME_TRIPAZOID_TUMBLER_TYPE_FOUND", 2 },
	{ "MELNORME_DUMPY_DWEEJUS_TYPE_FOUND", 2 },
	{ "MELNORME_RADIAL_ARACHNID_TYPE_FOUND", 2 },
	{ "MELNORME_WACKODEMON_TYPE_FOUND", 2 },
	{ "MELNORME_CRABBY_OCTOPUS_TYPE_FOUND", 2 },
	{ "MELNORME_BLINKING_BEHOLDER_TYPE_FOUND", 2 },
	{ "MELNORME_CREEPING_HEAD_TYPE_FOUND", 2 },
	{ "MELNORME_ALL_LIFE_TYPE_FOUND", 2 },
	{ "SHOFIXTI_RELIGIOUS_MET", 1 },
	{ "SHOFIXTI_TECH_MET", 1 },
	{ "SHOFIXTI_MET", 1 },
	{ "SHOFIXTI_RELIGIOUS_GROUP", 1 },
	{ "SHOFIXTI_ANGRY", 2 },
	{ "SPATHIHOME_MET", 1 },
	{ "LURG_GRPOFFS0", 8 },
	{ "SHOFIXTI_GRPOFFS0", 8 },
	{ "SHOFIXTI_GRPOFFS1", 8 },
	{ "SHOFIXTI_GRPOFFS2", 8 },
	{ "SHOFIXTI_GRPOFFS3", 8 },
	{ "ZOQFOT_GRPOFFS0", 8 },
	{ "ZOQFOT_GRPOFFS1", 8 },
	{ "ZOQFOT_GRPOFFS2", 8 },
	{ "ZOQFOT_GRPOFFS3", 8 },
	{ "MELNORME0_GRPOFFS0", 8 },
	{ "MELNORME0_GRPOFFS1", 8 },
	{ "MELNORME0_GRPOFFS2", 8 },
	{ "MELNORME0_GRPOFFS3", 8 },
	{ "MELNORME1_GRPOFFS0", 8 },
	{ "MELNORME1_GRPOFFS1", 8 },
	{ "MELNORME1_GRPOFFS2", 8 },
	{ "MELNORME1_GRPOFFS3", 8 },
	{ "MELNORME2_GRPOFFS0", 8 },
	{ "MELNORME2_GRPOFFS1", 8 },
	{ "MELNORME2_GRPOFFS2", 8 },
	{ "MELNORME2_GRPOFFS3", 8 },
	{ "MELNORME3_GRPOFFS0", 8 },
	{ "MELNORME3_GRPOFFS1", 8 },
	{ "MELNORME3_GRPOFFS2", 8 },
	{ "MELNORME3_GRPOFFS3", 8 },
	{ "MELNORME4_GRPOFFS0", 8 },
	{ "MELNORME4_GRPOFFS1", 8 },
	{ "MELNORME4_GRPOFFS2", 8 },
	{ "MELNORME4_GRPOFFS3", 8 },
	{ "MELNORME5_GRPOFFS0", 8 },
	{ "MELNORME5_GRPOFFS1", 8 },
	{ "MELNORME5_GRPOFFS2", 8 },
	{ "MELNORME5_GRPOFFS3", 8 },
	{ "MELNORME6_GRPOFFS0", 8 },
	{ "MELNORME6_GRPOFFS1", 8 },
	{ "MELNORME6_GRPOFFS2", 8 },
	{ "MELNORME6_GRPOFFS3", 8 },
	{ "MELNORME7_GRPOFFS0", 8 },
	{ "MELNORME7_GRPOFFS1", 8 },
	{ "MELNORME7_GRPOFFS2", 8 },
	{ "MELNORME7_GRPOFFS3", 8 },
	{ "MELNORME8_GRPOFFS0", 8 },
	{ "MELNORME8_GRPOFFS1", 8 },
	{ "MELNORME8_GRPOFFS2", 8 },
	{ "MELNORME8_GRPOFFS3", 8 },
	{ "URQUAN_PROBE_GRPOFFS0", 8 },
	{ "URQUAN_PROBE_GRPOFFS1", 8 },
	{ "URQUAN_PROBE_GRPOFFS2", 8 },
	{ "URQUAN_PROBE_GRPOFFS3", 8 },
	{ "ARTIFACT_2_ON_SHIP", 1 },
	{ "ARTIFACT_3_ON_SHIP", 1 },
	{ "DISCUSSED_ARTIFACT_2", 1 },
	{ "DISCUSSED_ARTIFACT_3", 1 },
	{ "ORZ_MET", 1 },
	{ "CHMMR_MET", 2 },
	{ "YEHAT_MET", 2 },
	{ "FOUND_KNOWN_RAINBOW_WORLD", 2 },
	{ "STARBASE_BULLETS0", 8 },
	{ "STARBASE_BULLETS1", 8 },
	{ "STARBASE_BULLETS2", 8 },
	{ "STARBASE_BULLETS3", 8 },
	{ "COLONY_GRPOFFS0", 8 },
	{ "COLONY_GRPOFFS1", 8 },
	{ "COLONY_GRPOFFS2", 8 },
	{ "COLONY_GRPOFFS3", 8 },
	{ "SAMATRA_GRPOFFS0", 8 },
	{ "SAMATRA_GRPOFFS1", 8 },
	{ "SAMATRA_GRPOFFS2", 8 },
	{ "SAMATRA_GRPOFFS3", 8 },
	{ "PKUNK_JOKE", 1 },
	{ "VUX_MET", 2 },
	{ "ANDROSYNTH_VISITS", 3 },
	{ "ANDROSYNTH_HOSTILE", 1 },
	{ "ANDROSYNTH_MET", 1 },
	{ "KNOW_ANDROSYNTH_STATE", 1 },
	{ "ANDROSYNTH_STACK_1", 3 },
	{ "ANDROSYNTH_STACK_2", 1 },
	{ "CHMMR_SPACE_VISITS", 2 },
	{ "HUMAN_VISITS", 3 },
	{ "HUMAN_NEWS", 3 },
	{ "HUMAN_FUEL_INFO", 3 },
	{ "HUMAN_NUKES_DONE", 1 },
	{ "ORZ_SPACE_SIDE", 2 },
	{ "LEAVING_ORZ_SPACE", 1 },
	{ "VELA_FACTORY_VISITED", 1 },
	{ "WHICH_SHIP_PLAYER_HAS", 2 },
	{ "BLACK_ORB_ON_SHIP", 1 },
	{ "BLACK_ORB", 1 },
	{ "TEMPORAL_WRAPPER_ON_SHIP", 1 },
	{ "SHIELD_BUSTER_ON_SHIP", 1 },
	{ "TRANSPORT_SHIP_0_STATUS", 3 },
	{ "USED_BUSTER", 1 },
	{ "SLYLANDRO_KOHRAH_MET_TIMES", 2 },
	{ "KNOW_SLYLANDRO_KOHRAH", 1 },
	{ "SLYLANDRO_KOHRAH_PANIC", 1 },
	{ "ENEMY_ESCAPE_OCCURRED", 1 },
	{ "STARBASE_VISITED_FOR_FIRST_TIME", 1 },
	{ "TRIANGULATION_SPHERES_CHMMR", 1 },
	{ "TRIANGULATION_SPHERES_SHOFIXTI", 1 },
	{ "HIDE_TRIANGULATION_SPHERES", 1 },
	{ "SHOFIXTI_PATROL_RETURNED", 1 },
	{ "SHOFIXTI_GREAT_NEWS_HEARD", 1 },
	{ "SHOFIXTI_COLONY_MET", 2 },
	{ "SHOFIXTI_COLONY_INTRODUCED", 1 },
	{ "SHOFIXTICOL_CURRENT_NEWS_STACK", 3 },
	{ "CRASH_SITE_UNPROTECTED", 1 },
	{ "CRASH_SITE_VISITED", 1 },
	{ "CRASH_SITE_LURG_SURVIVORS", 3 },
	{ "BLACK_ORB_STATE", 2 },
	{ "SYREEN_SHIP_MONTH", 4 },
	{ "SYREEN_SHIP_DAY", 5 },
	{ "SYREEN_SHIP_YEAR", 5 },
	{ "YEHAT_PRECURSOR_ARTIFACT", 2 },
	{ "HINT_WORLD_LOCATION", 2 },
	{ "STRONGER_LANDER_SHOT", 1 },
	{ "TZZRAK_TZON_PICS", 1 },
	{ "VUX_APOLOGY_TRIED", 1 },
	{ "VUX_RANT_HEARD", 1 },
	{ NULL, 0 }
};
#endif

// Caching the bitmap so it doesn't need to be reinitialized every save/load
const GameStateBitMap *gameStateBitMap = NULL;
size_t gameStateBitMapCount = 0;
#define REV_STR "_REV_"

DELTA_TYPES luaUqm_delta;

// Init the global Lua state. Called at the start of the main loop.
void
luaUqm_initState(void) {
	if (luaUqm_globalState != NULL) {
		log_add(log_Warning, "Lua state multiply uninitialized");
		luaUqm_uninitState ();
	}
	luaUqm_globalState = luaL_newstate();
	luaUqm_initStatePropertyTable(luaUqm_globalState);
	luaUqm_initEventTable(luaUqm_globalState);

	// XXX TODO: set up an alternative to the Lua 'require' function,
	// which makes use of uio.

	luaUqm_runInitScripts();
	luaUqm_registerExtraGameStateProps(luaUqm_globalState);
}

// Uninit the global Lua state.
void
luaUqm_uninitState(void) {
	if (luaUqm_globalState != NULL) {
		lua_close(luaUqm_globalState);
		luaUqm_globalState = NULL;
	} else {
		log_add(log_Warning, "Lua state multiply uninitialized");
	}
}

// Reinit the global Lua state. This does nothing that initState doesn't
// do, but unlike initState it warns only if you call it without having
// old data to dispose of. Called at the start of a new game, or when a
// game is loaded.

void
luaUqm_reinitState(void) {
	if (luaUqm_globalState == NULL) {
		log_add(log_Warning, "Lua state reinitialized while NULL");
	} else {
		luaUqm_uninitState ();
	}
	luaUqm_initState ();
}

/////////////////////////////////////////////////////////////////////////////
// Game state
/////////////////////////////////////////////////////////////////////////////

static void
luaUqm_initStatePropertyTable (lua_State *luaState)
{
	lua_pushstring (luaState, statePropRegistryKey);
	lua_newtable (luaState);
	lua_settable (luaState, LUA_REGISTRYINDEX);

	lua_pushstring (luaState, statePropBitWidthKey);
	lua_newtable (luaState);
	lua_settable (luaState, LUA_REGISTRYINDEX);

	lua_pushstring (luaState, statePropRevisionKey);
	lua_newtable (luaState);
	lua_settable (luaState, LUA_REGISTRYINDEX);

	lua_pushstring (luaState, statePropOrderKey);
	lua_newtable (luaState);
	lua_settable (luaState, LUA_REGISTRYINDEX);
}

// Check whether a lua value has a type acceptable as a property value.
int
luaUqm_checkPropValueType(lua_State *luaState, const char *funName,
		int nameIndex) {
	int type = lua_type(luaState, nameIndex);
	switch (type) {
		case LUA_TNUMBER:
		case LUA_TBOOLEAN:
		case LUA_TSTRING:
			// Ok
			return 0;
		default: {
			const char *typeName = lua_typename(luaState, nameIndex);
			return luaL_error(luaState, "Property value has an invalid "
					"type, in parameter to %s() (%s)", funName, typeName);
		}
	}
}

// Set the value of the property with the name on the stack on position
// 'nameIndex' to the value on the stack with index 'valueIndex'.
// Pre: nameIndex points to a string, and valueIndex points to a valid
// value.
void
luaUqm_setProp(lua_State *luaState, int nameIndex, int valueIndex) {
	nameIndex = lua_absindex(luaState, nameIndex);
	valueIndex = lua_absindex(luaState, valueIndex);

	lua_getfield(luaState, LUA_REGISTRYINDEX, statePropRegistryKey);
	lua_pushvalue(luaState, nameIndex);
	lua_pushvalue(luaState, valueIndex);
	// [-3] -> registry[statePropRegistrykey]
	// [-2] -> name
	// [-1] -> value
	lua_settable(luaState, -3);
	// [-1] -> registry[statePropRegistrykey]
	lua_pop(luaState, 1);
}

// Get the value of the property with the name on the stack on position
// 'nameIndex'.
// Pushes the property value on the stack.
// Pre: nameIndex points to a string.
void
luaUqm_getProp(lua_State *luaState, int nameIndex) {
	nameIndex = lua_absindex(luaState, nameIndex);

	lua_getfield(luaState, LUA_REGISTRYINDEX, statePropRegistryKey);
	// [-1] -> registry[statePropRegistrykey]
	lua_pushvalue(luaState, nameIndex);
	// [-2] -> registry[statePropRegistrykey]
	// [-1] -> name
	lua_gettable(luaState, -2);
	// [-2] -> registry[statePropRegistrykey]
	// [-1] -> registry[statePropRegistrykey][name]
	lua_replace(luaState, -2);
	// [-1] -> registry[statePropRegistrykey][name]
}

void
setGameStateUint(const char *name, DWORD val)
{
	lua_pushstring(luaUqm_globalState, name);
	lua_pushinteger(luaUqm_globalState, val);
	luaUqm_setProp(luaUqm_globalState, -2, -1);
	lua_pop(luaUqm_globalState, 2);

#ifdef STATE_DEBUG
	log_add(log_Debug, "State '%s' set to %u.", name, val);
#endif
}

DWORD
getGameStateUint(const char *name)
{
	DWORD result;
	int resultType;

	lua_pushstring(luaUqm_globalState, name);
	luaUqm_getProp(luaUqm_globalState, -1);
	// [-2] -> name
	// [-1] -> propValue

	resultType = lua_type(luaUqm_globalState, -1);
	switch (resultType) {
		case LUA_TNIL:
			// Unitialised properties are 0.
			lua_pop(luaUqm_globalState, 2);
			return 0;
		case LUA_TNUMBER:
			// Ok.
			break;
		default:
			log_add(log_Error, "Warning: getGameState(): property '%s' has "
					"a non-number value (%s).", name,
					lua_typename(luaUqm_globalState, -1));
			lua_pop(luaUqm_globalState, 2);
			return 0;
	}

	result = (DWORD) lua_tointeger(luaUqm_globalState, -1);
	lua_pop(luaUqm_globalState, 2);
	return result;
}

void
luaUqm_initProp (lua_State *luaState, const char *name, int value,
	int bits)
{
	lua_pushstring (luaState, name);
	lua_pushinteger (luaState, value);
	luaUqm_setProp (luaState, -2, -1);
	lua_pop (luaState, 2);

	lua_getfield (luaState, LUA_REGISTRYINDEX, statePropBitWidthKey);
	lua_pushstring (luaState, name);
	lua_gettable (luaState, -2);
	if (lua_isnil (luaState, -1))
	{
		lua_pop (luaState, 1);
		lua_pushstring (luaState, name);
		lua_pushinteger (luaState, bits);
		lua_settable (luaState, -3);
	}
	else
		lua_pop (luaState, 1);
	lua_pop (luaState, 1);

	lua_getfield (luaState, LUA_REGISTRYINDEX, statePropOrderKey);
	lua_pushstring (luaState, name);
	lua_gettable (luaState, -2);
	if (lua_isnil (luaState, -1))
	{
		int counter;

		lua_pop (luaState, 1);

		counter = luaL_len (luaState, -1) + 1;
		lua_pushinteger (luaState, counter);
		lua_pushstring (luaState, name);
		lua_settable (luaState, -3);
	}
	else
		lua_pop (luaState, 1);
	lua_pop (luaState, 1);
}

void
luaUqm_setRevision (lua_State *luaState, int revision)
{
	int counter;
	char rev_key[32];

	lua_getfield (luaState, LUA_REGISTRYINDEX, statePropOrderKey);
	counter = luaL_len (luaState, -1) + 1;

	// This is necessary to differentiate revision entries
	// from proper gamestates
	snprintf (rev_key, sizeof (rev_key), "%s%d", REV_STR, revision);

	lua_getfield (luaState, LUA_REGISTRYINDEX, statePropOrderKey);
	lua_pushinteger (luaState, counter);
	lua_pushstring (luaState, rev_key);
	lua_settable (luaState, -3);
	lua_pop (luaState, 1);
}

static BOOLEAN
luaUqm_propIsRegistered (lua_State *luaState, const char *name)
{
	BOOLEAN registered;

	lua_getfield (luaState, LUA_REGISTRYINDEX, statePropBitWidthKey);
	lua_pushstring (luaState, name);
	lua_gettable (luaState, -2);
	registered = !lua_isnil (luaState, -1);
	lua_pop (luaState, 2);
	return registered;
}

static void
luaUqm_registerStateRevision (lua_State *luaState, int revision,
		const GameStateBitMap *states)
{
	const GameStateBitMap *state;
	BOOLEAN missing = FALSE;

	for (state = states; state->name != NULL; ++state)
	{
		if (!luaUqm_propIsRegistered (luaState, state->name))
		{
			missing = TRUE;
			break;
		}
	}
	if (!missing)
		return;

	luaUqm_setRevision (luaState, revision);
	for (state = states; state->name != NULL; ++state)
	{
		if (!luaUqm_propIsRegistered (luaState, state->name))
			luaUqm_initProp (luaState, state->name, 0, state->numBits);
	}
}

static void
luaUqm_registerExtraGameStateProps (lua_State *luaState)
{
	luaUqm_registerStateRevision (luaState, 7, p6014SyreenStates);
#ifdef P6014_CAMPAIGN
	luaUqm_registerStateRevision (luaState, 8, p6014CampaignStates);
#endif
}

void
luaUqm_buildGameStateBitMap (void)
{
	size_t num_entries, i;
	GameStateBitMap *map = NULL;
	lua_State *L = luaUqm_globalState;

	if (!L || gameStateBitMap != NULL)
		return;

	// Order table
	lua_getfield (L, LUA_REGISTRYINDEX, statePropOrderKey);
	num_entries = luaL_len (L, -1);

	map = HMalloc ((num_entries + 1) * sizeof (GameStateBitMap));
	if (!map)
	{
		lua_pop (L, 1);
		return;
	}

	for (i = 0; i < num_entries; i++) 
	{
		lua_pushinteger (L, i + 1);
		lua_gettable (L, -2);
		const char *value = lua_tostring (L, -1);

		if (strncmp (value, REV_STR, 5) == 0)
		{	// Revision entry
			map[i].name = NULL;
			map[i].numBits = atoi (value + 5);
#ifdef STATE_DEBUG
			printf ("[%d] Revision %d\n", i, map[i].numBits);
#endif
		}
		else
		{	// State name
			size_t len = strlen (value) + 1;
			map[i].name = (const char *)HMalloc (len);
			if (map[i].name)
				memcpy ((char *)map[i].name, value, len);
#ifdef STATE_DEBUG
			printf ("[%d] %s", i, map[i].name);
#endif
			// Bit width
			lua_getfield (L, LUA_REGISTRYINDEX, statePropBitWidthKey);
			lua_pushstring (L, value);
			lua_gettable (L, -2);
			map[i].numBits = lua_tointeger (L, -1);
#ifdef STATE_DEBUG
			printf (", %d\n", map[i].numBits);
#endif
			lua_pop (L, 2);
		}
		lua_pop (L, 1);
	}
	lua_pop (L, 1);

	// End of array: { NULL, 0 }
	map[num_entries].name = NULL;
	map[num_entries].numBits = 0;

#ifdef STATE_DEBUG
	printf ("[%d] ARRAY END\n", i);
#endif

	gameStateBitMap = map;
	gameStateBitMapCount = num_entries + 1;
}

void
luaUqm_uninitGameStateBitMap (void)
{
	size_t i;

	if (!gameStateBitMap)
		return;

	for (i = 0; i < gameStateBitMapCount; i++)
	{
		if (gameStateBitMap[i].name != NULL)
			HFree ((void *)gameStateBitMap[i].name);
	}

	HFree ((void *)gameStateBitMap);
	gameStateBitMap = NULL;
}

int
getGameStateValueKind (const char *name)
{
	int type;
	int kind;

	if (luaUqm_globalState == NULL)
		return 0;
	lua_pushstring (luaUqm_globalState, name);
	luaUqm_getProp (luaUqm_globalState, -1);
	type = lua_type (luaUqm_globalState, -1);
	switch (type) {
		case LUA_TNUMBER:
		case LUA_TBOOLEAN:
			kind = 1;
			break;
		case LUA_TSTRING:
			kind = 2;
			break;
		default:
			kind = 0;
			break;
	}
	lua_pop (luaUqm_globalState, 2);
	return kind;
}

BOOLEAN
getGameStateNumberValue (const char *name, double *out)
{
	int type;
	BOOLEAN found = FALSE;

	if (luaUqm_globalState == NULL)
		return FALSE;
	lua_pushstring (luaUqm_globalState, name);
	luaUqm_getProp (luaUqm_globalState, -1);
	type = lua_type (luaUqm_globalState, -1);
	if (type == LUA_TNUMBER) {
		if (out != NULL)
			*out = (double) lua_tonumber (luaUqm_globalState, -1);
		found = TRUE;
	} else if (type == LUA_TBOOLEAN) {
		if (out != NULL)
			*out = lua_toboolean (luaUqm_globalState, -1) ? 1.0 : 0.0;
		found = TRUE;
	}
	lua_pop (luaUqm_globalState, 2);
	return found;
}

BOOLEAN
getGameStateStringValue (const char *name, char *buf, size_t size)
{
	int type;
	BOOLEAN found = FALSE;

	if (luaUqm_globalState == NULL)
		return FALSE;
	lua_pushstring (luaUqm_globalState, name);
	luaUqm_getProp (luaUqm_globalState, -1);
	type = lua_type (luaUqm_globalState, -1);
	if (type == LUA_TSTRING) {
		const char *str = lua_tostring (luaUqm_globalState, -1);
		if (buf != NULL && size > 0) {
			if (str == NULL)
				str = "";
			snprintf (buf, size, "%s", str);
		}
		found = TRUE;
	}
	lua_pop (luaUqm_globalState, 2);
	return found;
}

void
setGameStateNumberValue (const char *name, double val)
{
	if (luaUqm_globalState == NULL)
		return;
	lua_pushstring (luaUqm_globalState, name);
	lua_pushnumber (luaUqm_globalState, val);
	luaUqm_setProp (luaUqm_globalState, -2, -1);
	lua_pop (luaUqm_globalState, 2);
}

void
setGameStateStringValue (const char *name, const char *val)
{
	if (luaUqm_globalState == NULL)
		return;
	lua_pushstring (luaUqm_globalState, name);
	lua_pushstring (luaUqm_globalState, val != NULL ? val : "");
	luaUqm_setProp (luaUqm_globalState, -2, -1);
	lua_pop (luaUqm_globalState, 2);
}

void
removeGameStateProp (const char *name)
{
	if (luaUqm_globalState == NULL || name == NULL)
		return;
	lua_getfield (luaUqm_globalState, LUA_REGISTRYINDEX,
			statePropRegistryKey);
	lua_pushstring (luaUqm_globalState, name);
	lua_pushnil (luaUqm_globalState);
	lua_settable (luaUqm_globalState, -3);
	lua_pop (luaUqm_globalState, 1);
}

void
forEachGameStateProp (GameStatePropVisitor visitor, void *user)
{
	if (luaUqm_globalState == NULL || visitor == NULL)
		return;
	lua_getfield (luaUqm_globalState, LUA_REGISTRYINDEX,
			statePropRegistryKey);
	lua_pushnil (luaUqm_globalState);
	while (lua_next (luaUqm_globalState, -2) != 0) {
		/* key at -2, value at -1 */
		const char *key = lua_tostring (luaUqm_globalState, -2);
		int type = lua_type (luaUqm_globalState, -1);
		if (key != NULL) {
			if (type == LUA_TNUMBER) {
				visitor (key, 1,
						(double) lua_tonumber (luaUqm_globalState, -1),
						NULL, user);
			} else if (type == LUA_TBOOLEAN) {
				visitor (key, 1,
						lua_toboolean (luaUqm_globalState, -1) ? 1.0 : 0.0,
						NULL, user);
			} else if (type == LUA_TSTRING) {
				visitor (key, 2, 0.0,
						lua_tostring (luaUqm_globalState, -1), user);
			}
		}
		lua_pop (luaUqm_globalState, 1);
	}
	lua_pop (luaUqm_globalState, 1); /* registry table */
}

/////////////////////////////////////////////////////////////////////////////
// Game events
/////////////////////////////////////////////////////////////////////////////

static void
luaUqm_initEventTable(lua_State *luaState)
{
	lua_pushstring(luaState, eventRegistryKey);
	lua_newtable(luaState);
	lua_settable(luaState, LUA_REGISTRYINDEX);
}

void
luaUqm_getEventTable(lua_State *luaState)
{
	lua_getfield(luaState, LUA_REGISTRYINDEX, eventRegistryKey);
}

