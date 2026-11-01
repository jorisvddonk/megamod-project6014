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

// JMS 2010: - This is a completely new file which creates home systems for those who left in a hurry...

#include "encount.h"
#include "globdata.h"
#include "starmap.h"
#include "campaign6014/compat.h"

#define CIRCLES_A_MASK_PMAP_ANIM "graphics.circles_a"
#define CIRCLES_B_MASK_PMAP_ANIM "graphics.circles_b"
#define LEFTHURRY_STRTAB "text.lefthurry"
#include "comm.h"
#include "nameref.h"
#include "resinst.h"
#include "planets/generate/genall.h"
#include "libs/mathlib.h"

#include "libs/log.h"
#include "campaign6014/p6014_gen_compat.h"

static bool GenerateHint1_generatePlanets (SOLARSYS_STATE *solarSys);
static bool GenerateHint1_generateMoons (SOLARSYS_STATE *solarSys,
		PLANET_DESC *planet);
static bool GenerateHint1_generateOrbital (SOLARSYS_STATE *solarSys,
		PLANET_DESC *world);
static bool GenerateHint1_generateEnergy_p6014 (SOLARSYS_STATE *solarSys,
		PLANET_DESC *world, COUNT *whichNode);
static COUNT GenerateHint1_generateEnergy (const SOLARSYS_STATE *solarSys,
		const PLANET_DESC *world, COUNT whichNode, NODE_INFO *info);
static COUNT GenerateHint1_generateLife (const SOLARSYS_STATE *solarSys,
		const PLANET_DESC *world, COUNT whichNode, NODE_INFO *info);


const GenerateFunctions generateHint1Functions = {
	/* .initNpcs         = */ GenerateDefault_initNpcs,
	/* .reinitNpcs       = */ GenerateDefault_reinitNpcs,
	/* .uninitNpcs       = */ GenerateDefault_uninitNpcs,
	/* .generatePlanets  = */ GenerateHint1_generatePlanets,
	/* .generateMoons    = */ GenerateHint1_generateMoons,
	/* .generateName     = */ GenerateDefault_generateName,
	/* .generateOrbital  = */ GenerateHint1_generateOrbital,
	/* .generateMinerals = */ GenerateDefault_generateMinerals,
	/* .generateEnergy   = */ GenerateHint1_generateEnergy,
	/* .generateLife     = */ GenerateHint1_generateLife,
	/* .pickupMinerals   = */ p6014_pickupMinerals,
	/* .pickupEnergy     = */ p6014_pickupEnergy,
	/* .pickupLife       = */ p6014_pickupLife,
};


BYTE which_hintworld_is_it ()
{
	BYTE which_hintworld;
	STAR_DESC *SDPtr;
	
	which_hintworld = 0;
	SDPtr = &star_array[0];
	
	while (SDPtr != CurStarDescPtr)
	{
		if (SDPtr->Index == HINT_DEFINED)
			++which_hintworld;
		++SDPtr;
	}
	return which_hintworld;
}

static bool GenerateHint1_generatePlanets (SOLARSYS_STATE *solarSys)
{
	BYTE which_hintworld = which_hintworld_is_it ();
	
	GenerateDefault_generatePlanets(solarSys);
	
	if (which_hintworld == 1)
	{
		COUNT angle;
		
		solarSys->SunDesc[0].NumPlanets = 2;
		
		solarSys->PlanetDesc[0].data_index = METAL_WORLD;
		solarSys->PlanetDesc[0].radius = EARTH_RADIUS * 64L / 100;
		angle = ARCTAN (
				solarSys->PlanetDesc[0].location.x,
				solarSys->PlanetDesc[0].location.y);
		solarSys->PlanetDesc[0].location.x = COSINE (angle, solarSys->PlanetDesc[0].radius);
		solarSys->PlanetDesc[0].location.y = SINE (angle, solarSys->PlanetDesc[0].radius);
		ComputeSpeed(&solarSys->PlanetDesc[0], FALSE, 1);

		solarSys->PlanetDesc[1].data_index = PRIMORDIAL_WORLD;
		solarSys->PlanetDesc[1].radius = EARTH_RADIUS * 352L / 100;
		solarSys->PlanetDesc[1].NumPlanets = 1;
		angle = ARCTAN (
				solarSys->PlanetDesc[1].location.x,
				solarSys->PlanetDesc[1].location.y);
		solarSys->PlanetDesc[1].location.x = COSINE (angle, solarSys->PlanetDesc[1].radius);
		solarSys->PlanetDesc[1].location.y = SINE (angle, solarSys->PlanetDesc[1].radius);
		ComputeSpeed(&solarSys->PlanetDesc[1], FALSE, 1);
	}
	return true;
}

static bool GenerateHint1_generateMoons (SOLARSYS_STATE *solarSys,
		PLANET_DESC *planet)
{
	DWORD rand_val;
	BYTE which_hintworld = which_hintworld_is_it ();

	GenerateDefault_generateMoons (solarSys, planet);

	if (matchWorld(solarSys, planet, 1, MATCH_PLANET)
	    && which_hintworld == 1)
	{
		COUNT angle;
		
		solarSys->MoonDesc[0].data_index = PELLUCID_WORLD;
		solarSys->MoonDesc[0].radius = MIN_MOON_RADIUS * 2;
		rand_val = TFB_Random ();
		angle = NORMALIZE_ANGLE (LOWORD (rand_val));
		solarSys->MoonDesc[0].location.x = COSINE (angle, solarSys->MoonDesc[0].radius);
		solarSys->MoonDesc[0].location.y = SINE (angle, solarSys->MoonDesc[0].radius);
		ComputeSpeed(&solarSys->MoonDesc[0], TRUE, 1);
	}	
	return true;
}

static bool GenerateHint1_generateOrbital (SOLARSYS_STATE *solarSys,
		PLANET_DESC *world)
{
	COUNT i;
	DWORD rand_val;
	BYTE which_hintworld = which_hintworld_is_it ();
	if ((GET_GAME_STATE(HINT_WORLD_LOCATION) == which_hintworld) || (which_hintworld == 1))
	{
		DoPlanetaryAnalysis (&solarSys->SysInfo, world);
		GenerateLifeForms (&solarSys->SysInfo, GENERATE_ALL, NULL);
		GenerateMineralDeposits (&solarSys->SysInfo, GENERATE_ALL, NULL);
		
		if (matchWorld(solarSys, world, 0, MATCH_PLANET))
			solarSys->SysInfo.PlanetInfo.PlanetToSunDist = EARTH_RADIUS * 64L / 100;
		
		if (matchWorld(solarSys, world, 1, MATCH_PLANET))
		{
			LoadStdLanderFont (&solarSys->SysInfo.PlanetInfo);
			solarSys->PlanetSideFrame[1] = CaptureDrawable (LoadGraphic (CIRCLES_A_MASK_PMAP_ANIM));
			solarSys->PlanetSideFrame[2] = CaptureDrawable (LoadGraphic (CIRCLES_B_MASK_PMAP_ANIM));
			solarSys->SysInfo.PlanetInfo.DiscoveryString = CaptureStringTable (LoadStringTable (LEFTHURRY_STRTAB));
			solarSys->SysInfo.PlanetInfo.Weather = 2;
			solarSys->SysInfo.PlanetInfo.Tectonics = 1;
			
			solarSys->SysInfo.PlanetInfo.PlanetToSunDist = EARTH_RADIUS * 352L / 100;
			solarSys->SysInfo.PlanetInfo.AtmoDensity = 159;
			solarSys->SysInfo.PlanetInfo.PlanetDensity = 104;
			solarSys->SysInfo.PlanetInfo.PlanetRadius = 120;
			solarSys->SysInfo.PlanetInfo.RotationPeriod = 288;
			solarSys->SysInfo.PlanetInfo.SurfaceTemperature = -47;
		}
		
		LoadPlanet (NULL);
	}
	else
	{
		GenerateDefault_generateOrbital (solarSys, world);
	}
	return true;
}

/* p6014's GenerateHint1_generateEnergy, in p6014's node protocol: up to 24
 * persistent (type 1) energy blips on the hint world's planet 1. */
static bool
GenerateHint1_generateEnergy_p6014 (SOLARSYS_STATE *solarSys,
		PLANET_DESC *world, COUNT *whichNode)
{
	BYTE which_hintworld = which_hintworld_is_it ();

	if (GET_GAME_STATE (HINT_WORLD_LOCATION) != which_hintworld)
	{
		/* p6014 fell through to GenerateDefault_generateEnergy, which
		 * makes no energy nodes. */
		*whichNode = 0;
		return true;
	}

	if (matchWorld (solarSys, world, 1, MATCH_PLANET))
	{
		DWORD old_rand;
		COUNT nodeI, i;

		old_rand = TFB_SeedRandom (
				solarSys->SysInfo.PlanetInfo.ScanSeed[ENERGY_SCAN]);

		nodeI = 0;
		i = 0;
		do
		{
			DWORD rand_val = TFB_Random ();

			solarSys->SysInfo.PlanetInfo.CurPt.x =
					(LOWORD (rand_val)) % (MAP_WIDTH - (8 << 1)) + 8;
			solarSys->SysInfo.PlanetInfo.CurPt.y =
					(HIWORD (rand_val)) % (MAP_HEIGHT - (8 << 1)) + 8;
			solarSys->SysInfo.PlanetInfo.CurType = 1;
			solarSys->SysInfo.PlanetInfo.CurDensity = 0;

			if (nodeI >= *whichNode
					&& !(solarSys->SysInfo.PlanetInfo.ScanRetrieveMask[ENERGY_SCAN]
					& (1L << i)))
				break;
			++nodeI;
		} while (++i < 24);

		*whichNode = nodeI;

		TFB_SeedRandom (old_rand);
		return true;
	}

	*whichNode = 0;
	return true;
}

static COUNT
GenerateHint1_generateEnergy (const SOLARSYS_STATE *solarSys,
		const PLANET_DESC *world, COUNT whichNode, NODE_INFO *info)
{	/* p6014's node protocol, adapted for MegaMod's scanner */
	return p6014_node_fill (solarSys, world, whichNode, info,
			GenerateHint1_generateEnergy_p6014);
}

static COUNT
GenerateHint1_generateLife (const SOLARSYS_STATE *solarSys,
		const PLANET_DESC *world, COUNT whichNode, NODE_INFO *info)
{
	BYTE which_hintworld = which_hintworld_is_it ();

	if (!(GET_GAME_STATE (HINT_WORLD_LOCATION) == which_hintworld))
		return GenerateDefault_generateLife (solarSys, world, whichNode, info);

	if (matchWorld (solarSys, world, 1, MATCH_PLANET))
		return 0;

	return GenerateDefault_generateLife (solarSys, world, whichNode, info);
}
