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

// JMS 2010: - This is a completely new file which puts a spaceship imprint on a planet near Yehat system.

#include "encount.h"
#include "globdata.h"
#include "starmap.h"
#include "campaign6014/compat.h"

#define CIRCLES_C_MASK_PMAP_ANIM "graphics.circles_c"
#define GAMMAJANUS_STRTAB "text.gammajanus"
#include "comm.h"
#include "nameref.h"
#include "resinst.h"
#include "planets/generate/genall.h"
#include "libs/mathlib.h"
#include "campaign6014/p6014_gen_compat.h"

static bool GenerateHint2_generateOrbital (SOLARSYS_STATE *solarSys,
		PLANET_DESC *world);
static bool GenerateHint2_generateEnergy_p6014 (SOLARSYS_STATE *solarSys,
		PLANET_DESC *world, COUNT *whichNode);
static COUNT GenerateHint2_generateEnergy (const SOLARSYS_STATE *solarSys,
		const PLANET_DESC *world, COUNT whichNode, NODE_INFO *info);


const GenerateFunctions generateHint2Functions = {
	/* .initNpcs         = */ GenerateDefault_initNpcs,
	/* .reinitNpcs       = */ GenerateDefault_reinitNpcs,
	/* .uninitNpcs       = */ GenerateDefault_uninitNpcs,
	/* .generatePlanets  = */ GenerateDefault_generatePlanets,
	/* .generateMoons    = */ GenerateDefault_generateMoons,
	/* .generateName     = */ GenerateDefault_generateName,
	/* .generateOrbital  = */ GenerateHint2_generateOrbital,
	/* .generateMinerals = */ GenerateDefault_generateMinerals,
	/* .generateEnergy   = */ GenerateHint2_generateEnergy,
	/* .generateLife     = */ GenerateDefault_generateLife,
	/* .pickupMinerals   = */ p6014_pickupMinerals,
	/* .pickupEnergy     = */ p6014_pickupEnergy,
	/* .pickupLife       = */ p6014_pickupLife,
};


static bool
GenerateHint2_generateOrbital (SOLARSYS_STATE *solarSys, PLANET_DESC *world)
{
	COUNT i;
	DWORD rand_val;

	DoPlanetaryAnalysis (&solarSys->SysInfo, world);
		GenerateLifeForms (&solarSys->SysInfo, GENERATE_ALL, NULL);
		GenerateMineralDeposits (&solarSys->SysInfo, GENERATE_ALL, NULL);
	if (matchWorld(solarSys, world, 1, MATCH_PLANET))
	{
		LoadStdLanderFont (&solarSys->SysInfo.PlanetInfo);
		solarSys->PlanetSideFrame[1] = CaptureDrawable (LoadGraphic (CIRCLES_C_MASK_PMAP_ANIM));
		solarSys->SysInfo.PlanetInfo.DiscoveryString = CaptureStringTable (LoadStringTable (GAMMAJANUS_STRTAB));
	}
	
	if (GET_GAME_STATE(YEHAT_PRECURSOR_ARTIFACT) > 0)
	{
		solarSys->SysInfo.PlanetInfo.DiscoveryString =
			SetRelStringTableIndex (solarSys->SysInfo.PlanetInfo.DiscoveryString,1);
	}
	
	if (GET_GAME_STATE(YEHAT_PRECURSOR_ARTIFACT) < 2)
		SET_GAME_STATE(YEHAT_PRECURSOR_ARTIFACT, 2);
	
	LoadPlanet (NULL);
	return true;
}


/* p6014's GenerateHint2_generateEnergy, in p6014's node protocol: one
 * persistent (type 1) energy blip, present until it is retrieved. */
static bool
GenerateHint2_generateEnergy_p6014 (SOLARSYS_STATE *solarSys,
		PLANET_DESC *world, COUNT *whichNode)
{
	if (matchWorld (solarSys, world, 1, MATCH_PLANET))
	{
		DWORD rand_val, old_rand;

		old_rand = TFB_SeedRandom (
				solarSys->SysInfo.PlanetInfo.ScanSeed[ENERGY_SCAN]);

		rand_val = TFB_Random ();
		solarSys->SysInfo.PlanetInfo.CurPt.x = (LOBYTE (LOWORD (rand_val))
				% (MAP_WIDTH - (8 << 1))) + 8;
		solarSys->SysInfo.PlanetInfo.CurPt.y = (HIBYTE (LOWORD (rand_val))
				% (MAP_HEIGHT - (8 << 1))) + 8;
		solarSys->SysInfo.PlanetInfo.CurType = 1;
		solarSys->SysInfo.PlanetInfo.CurDensity = 0;

		/* p6014 used CurNode (== *whichNode) for both the count and the
		 * node index; (COUNT)~0 is the "how many nodes?" request. */
		if (!(solarSys->SysInfo.PlanetInfo.ScanRetrieveMask[ENERGY_SCAN]
				& (1L << 0)) && *whichNode == (COUNT) ~0)
			*whichNode = 1;
		else
			*whichNode = 0;

		TFB_SeedRandom (old_rand);
		return true;
	}

	*whichNode = 0;
	return true;
}

static COUNT
GenerateHint2_generateEnergy (const SOLARSYS_STATE *solarSys,
		const PLANET_DESC *world, COUNT whichNode, NODE_INFO *info)
{	/* p6014's node protocol, adapted for MegaMod's scanner */
	return p6014_node_fill (solarSys, world, whichNode, info,
			GenerateHint2_generateEnergy_p6014);
}
