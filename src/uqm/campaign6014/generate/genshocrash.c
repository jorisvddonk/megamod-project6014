//Copyright Paul Reiche, Fred Ford. 1992-2002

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
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 */

// JMS 2010: - Totally new file: Shofixti crash site
//			 - Now the number of Lurg ships at Shofixti crash site is remembered by the game

#include "build.h"
#include "encount.h"
#include "globdata.h"
#include "campaign6014/compat.h"
#define PRECURSOR_BATTLESHIP_MASK_PMAP_ANIM "graphics.precbattleship"
#define SHOFIXTI_CRASH_SITE_STRTAB "text.shocrashsite"
#include "comm.h"
#include "ipdisp.h"
#include "planets/lander.h"
#include "nameref.h"
#include "resinst.h"
#include "setup.h"
#include "state.h"
#include "planets/generate/genall.h"
#include "planets/scan.h"
#include "libs/mathlib.h"
#include "libs/log.h"
#include "grpinfo.h"
#include "campaign6014/p6014_gen_compat.h"


static bool GenerateShofixtiCrashSite_initNpcs (SOLARSYS_STATE *solarSys);
static bool GenerateShofixtiCrashSite_generatePlanets (SOLARSYS_STATE *solarSys);
static bool GenerateShofixtiCrashSite_generateMoons (SOLARSYS_STATE *solarSys,
		PLANET_DESC *planet);
static bool GenerateShofixtiCrashSite_generateOrbital (SOLARSYS_STATE *solarSys,
		PLANET_DESC *world);
static COUNT GenerateShofixtiCrashSite_generateEnergy (const SOLARSYS_STATE *solarSys,
		const PLANET_DESC *world, COUNT whichNode, NODE_INFO *info);
static bool GenerateShofixtiCrashSite_pickupEnergy (SOLARSYS_STATE *solarSys,
		PLANET_DESC *world, COUNT whichNode);


const GenerateFunctions generateShofixtiCrashSiteFunctions = {
	/* .initNpcs         = */ GenerateShofixtiCrashSite_initNpcs,
	/* .reinitNpcs       = */ GenerateDefault_reinitNpcs,
	/* .uninitNpcs       = */ GenerateDefault_uninitNpcs,
	/* .generatePlanets  = */ GenerateShofixtiCrashSite_generatePlanets,
	/* .generateMoons    = */ GenerateShofixtiCrashSite_generateMoons,
	/* .generateName     = */ GenerateDefault_generateName,
	/* .generateOrbital  = */ GenerateShofixtiCrashSite_generateOrbital,
	/* .generateMinerals = */ GenerateDefault_generateMinerals,
	/* .generateEnergy   = */ GenerateShofixtiCrashSite_generateEnergy,
	/* .generateLife     = */ GenerateDefault_generateLife,
	/* .pickupMinerals   = */ p6014_pickupMinerals,
	/* .pickupEnergy     = */ GenerateShofixtiCrashSite_pickupEnergy,
	/* .pickupLife       = */ p6014_pickupLife,
};


static int
init_lurg_teaser (void)
{
	HIPGROUP hGroup;

	if (!GET_GAME_STATE (PLAYER_VISITED_BETA_NAOS)
			&& GetGroupInfo (GLOBAL (BattleGroupRef), GROUP_INIT_IP)
			&& (hGroup = GetHeadLink (&GLOBAL (ip_group_q))))
	{
		IP_GROUP *GroupPtr;
		SET_GAME_STATE (PLAYER_VISITED_BETA_NAOS, 1);

		GroupPtr = LockIpGroup (&GLOBAL (ip_group_q), hGroup);
		GroupPtr->task = FLEE;
		GroupPtr->sys_loc = 0; 
		GroupPtr->dest_loc = 0; 
		GroupPtr->loc.x = 9500;
		GroupPtr->loc.y = 9000;
		GroupPtr->group_counter = 0;
		UnlockIpGroup (&GLOBAL (ip_group_q), hGroup);
		return 1;
	}
	else
		return 0;
}


static bool GenerateShofixtiCrashSite_initNpcs (SOLARSYS_STATE *solarSys)
{
	if (!GET_GAME_STATE (PLAYER_VISITED_BETA_NAOS))
	{
		GLOBAL (BattleGroupRef) = GET_GAME_STATE_32 (LURG_GRPOFFS0);
		
		if (GLOBAL (BattleGroupRef) == 0)
		{			
			CloneShipFragment (LURG_SHIP, &GLOBAL (npc_built_ship_q), 0);
			GLOBAL (BattleGroupRef) = PutGroupInfo (GROUPS_ADD_NEW, 1);
			ReinitQueue (&GLOBAL (npc_built_ship_q));
			SET_GAME_STATE_32 (LURG_GRPOFFS0, GLOBAL (BattleGroupRef));
		}
		
	}
	if (!init_lurg_teaser ()) 
		GenerateDefault_initNpcs (solarSys);
	
	return true;
}

static bool
GenerateShofixtiCrashSite_generatePlanets (SOLARSYS_STATE *solarSys)
{
	COUNT angle;
	
	GenerateDefault_generatePlanets (solarSys);
	
	solarSys->PlanetDesc[2].data_index = MAROON_WORLD;
	solarSys->PlanetDesc[2].NumPlanets = 1;
	angle = ARCTAN (solarSys->PlanetDesc[2].location.x, solarSys->PlanetDesc[2].location.y);
	solarSys->PlanetDesc[2].location.x = COSINE (angle, solarSys->PlanetDesc[2].radius);
	solarSys->PlanetDesc[2].location.y = SINE (angle, solarSys->PlanetDesc[2].radius);
	ComputeSpeed(&solarSys->PlanetDesc[2], FALSE, 1);
	return true;
}


	
static bool
GenerateShofixtiCrashSite_generateMoons (SOLARSYS_STATE *solarSys,
					 PLANET_DESC *planet)
{
	DWORD rand_val;
	
	GenerateDefault_generateMoons (solarSys, planet);
	if (matchWorld(solarSys, planet, 2, MATCH_PLANET))
	{
		COUNT angle;
		
		solarSys->MoonDesc[0].data_index = SELENIC_WORLD;
		solarSys->MoonDesc[0].radius = MIN_MOON_RADIUS + (MAX_MOONS - 1) * MOON_DELTA;
		rand_val = TFB_Random ();
		angle = NORMALIZE_ANGLE (LOWORD (rand_val));
		solarSys->MoonDesc[0].location.x = COSINE (angle, solarSys->MoonDesc[0].radius);
		solarSys->MoonDesc[0].location.y = SINE (angle, solarSys->MoonDesc[0].radius);
		ComputeSpeed(&solarSys->MoonDesc[0], TRUE, 1);
	}
	return true;
}

#define LURG_TASKFORCE_SIZE 3

static bool
GenerateShofixtiCrashSite_generateOrbital (SOLARSYS_STATE *solarSys,
					   PLANET_DESC *world)
{
	if (matchWorld(solarSys, world, 2, MATCH_PLANET)
	    && !GET_GAME_STATE (CRASH_SITE_UNPROTECTED)
	    && ActivateStarShip (LURG_SHIP, SPHERE_TRACKING))
	{
		COUNT i;
					
		PutGroupInfo (GROUPS_RANDOM, GROUP_SAVE_IP);
		ReinitQueue (&GLOBAL (ip_group_q));
		assert (CountLinks (&GLOBAL (npc_built_ship_q)) == 0);
				
		if(!(GET_GAME_STATE(CRASH_SITE_VISITED)))
		{
			SET_GAME_STATE(CRASH_SITE_VISITED, 1);
			SET_GAME_STATE(CRASH_SITE_LURG_SURVIVORS, LURG_TASKFORCE_SIZE);
			for (i = 0; i < LURG_TASKFORCE_SIZE; ++i)
				CloneShipFragment (LURG_SHIP, &GLOBAL (npc_built_ship_q), 0);
		}
		else
		{
			for (i = 0; i < GET_GAME_STATE(CRASH_SITE_LURG_SURVIVORS); ++i)
				CloneShipFragment (LURG_SHIP, &GLOBAL (npc_built_ship_q), 0);
		}
					
		GLOBAL (CurrentActivity) |= START_INTERPLANETARY;
		SET_GAME_STATE (GLOBAL_FLAGS_AND_DATA, 1 << 6);
		InitCommunication (LURG_CONVERSATION);
		
		if (GLOBAL (CurrentActivity) & (CHECK_ABORT | CHECK_LOAD))
		{	
			// JMS: Empty the Lurg ship queue upon quitting so the game won't crash.
			ReinitQueue (&GLOBAL (npc_built_ship_q));
			GetGroupInfo (GROUPS_RANDOM, GROUP_LOAD_IP);
			return true;
		}
		else
		{
			BOOLEAN LurgSurvivors;
			
			LurgSurvivors = (GetHeadLink ( &GLOBAL (npc_built_ship_q) ) != 0);
			SET_GAME_STATE(CRASH_SITE_LURG_SURVIVORS, CountLinks (&GLOBAL (npc_built_ship_q)));
			GLOBAL (CurrentActivity) &= ~START_INTERPLANETARY;
			ReinitQueue (&GLOBAL (npc_built_ship_q));
			GetGroupInfo (GROUPS_RANDOM, GROUP_LOAD_IP);
			
			if (LurgSurvivors)
				return true;
		
			RepairSISBorder ();
			SET_GAME_STATE (CRASH_SITE_UNPROTECTED, 1);
		}
	}
	
	LoadStdLanderFont (&solarSys->SysInfo.PlanetInfo);
	solarSys->PlanetSideFrame[1] = CaptureDrawable (LoadGraphic (PRECURSOR_BATTLESHIP_MASK_PMAP_ANIM) );
	solarSys->SysInfo.PlanetInfo.DiscoveryString = CaptureStringTable (LoadStringTable (SHOFIXTI_CRASH_SITE_STRTAB));
	
	GenerateDefault_generateOrbital (solarSys, world);
	if (matchWorld(solarSys, world, 2, MATCH_PLANET))
	{
		solarSys->SysInfo.PlanetInfo.Weather = 0;
		solarSys->SysInfo.PlanetInfo.Tectonics = 1;
	}
	
	return true;
}


/* p6014's GenerateShofixtiCrashSite_generateEnergy: a single energy blip at
 * the bottom-left of the surface map. p6014 set solarSys->CurNode (the node
 * count) to 1 here and hung the black orb on the retrieval bit; MegaMod asks
 * for the count with info == NULL and the pickup is a separate callback, so
 * the story event lives in GenerateShofixtiCrashSite_pickupEnergy below. */
static COUNT
GenerateShofixtiCrashSite_generateEnergy (const SOLARSYS_STATE *solarSys,
		const PLANET_DESC *world, COUNT whichNode, NODE_INFO *info)
{
	if (matchWorld (solarSys, world, 2, MATCH_PLANET)
			&& GET_GAME_STATE (WHICH_SHIP_PLAYER_HAS) != PRECURSOR_BATTLESHIP)
	{
		DWORD old_rand;

		old_rand = TFB_SeedRandom (
				solarSys->SysInfo.PlanetInfo.ScanSeed[ENERGY_SCAN]);
		(void) TFB_Random ();

		if (info != NULL)
		{
			info->loc_pt.x = 187 << RESOLUTION_FACTOR;
			info->loc_pt.y = MAP_HEIGHT - (16 << RESOLUTION_FACTOR);
			info->density = 0;
			info->type = 0;
		}

		TFB_SeedRandom (old_rand);
		(void) whichNode;

		return 1; /* only one energy node */
	}

	return 0;
}

/* p6014's GenerateShofixtiCrashSite_generateEnergy, pickup half: the orb blip
 * was "fake picked up" so that the retrieve switch could hang the end of the
 * demo on it; the bit is then reversed so the blip stays on the planet, the
 * lander takes off and the SIS turns into the Precursor battleship. */
static bool
GenerateShofixtiCrashSite_pickupEnergy (SOLARSYS_STATE *solarSys,
		PLANET_DESC *world, COUNT whichNode)
{
	bool picked = p6014_pickupNode (solarSys, world, whichNode, ENERGY_SCAN);

	if (whichNode == 0
			&& matchWorld (solarSys, world, 2, MATCH_PLANET)
			&& GET_GAME_STATE (WHICH_SHIP_PLAYER_HAS) != PRECURSOR_BATTLESHIP)
	{
		setNodeNotRetrieved (&solarSys->SysInfo.PlanetInfo, ENERGY_SCAN, 0);
		SetLanderTakeoff ();
		SET_GAME_STATE (BLACK_ORB_STATE, 1);
		SET_GAME_STATE (WHICH_SHIP_PLAYER_HAS, PRECURSOR_BATTLESHIP);
		/* p6014 drops a report that is not cycling once a node stays. */
		p6014_landerReportCleanup (solarSys);

		return false; /* the blip stays on the planet */
	}

	return picked;
}
