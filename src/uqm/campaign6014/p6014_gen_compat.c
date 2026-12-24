/*
 * Project 6014 generator compatibility layer; see p6014_gen_compat.h.
 *
 * This file carries p6014's planet-analysis and surface-node algorithms
 * (from planets/calc.c and planets/surface.c) so campaign builds place
 * minerals, energy and life exactly where p6014 does.
 *
 * p6014's node protocol differs from MegaMod's:
 *   p6014     : bool f(state, desc, COUNT *node)
 *               generate node `*node` and leave it in
 *               SysInfo.PlanetInfo.CurPt/CurDensity/CurType; on entry
 *               *node == ~0 asks for the node count, which is written back.
 *   MegaMod   : COUNT f(const state, const desc, whichNode, NODE_INFO *)
 *               whichNode == GENERATE_ALL returns the count, otherwise the
 *               node is written to NODE_INFO.
 * p6014_node_fill() bridges the two.
 */

#include "campaign6014/compat.h"
#include "campaign6014/p6014_gen_compat.h"

#include "uqm/planets/solarsys.h"
#include "uqm/planets/scan.h"
#include "uqm/planets/lander.h"
#include "uqm/globdata.h"
#include "uqm/nameref.h"
#include "uqm/starmap.h"
#include "uqm/state.h"
#include "uqm/sounds.h"
#include "uqm/units.h"
#include "libs/mathlib.h"
#include "libs/strlib.h"
#include "libs/gfxlib.h"

#include <string.h>

DWORD
p6014_planetary_analysis (SYSTEM_INFO *sysInfo, PLANET_DESC *world)
{
	return DoPlanetaryAnalysis (sysInfo, world);
}

COUNT
p6014_node_fill (const SOLARSYS_STATE *solarSys, const PLANET_DESC *world,
		COUNT whichNode, NODE_INFO *info, p6014_node_function nodeFunction)
{
	SOLARSYS_STATE *solarSysMut = (SOLARSYS_STATE *) solarSys;
	PLANET_DESC *worldMut = (PLANET_DESC *) world;
	COUNT node;
	bool handled;

	/* p6014 uses (COUNT)~0 to ask "how many nodes are there?" */
	node = (info == NULL) ? (COUNT) ~0 : whichNode;
	handled = nodeFunction (solarSysMut, worldMut, &node);

	if (info != NULL)
	{
		const PLANET_INFO *planetInfo = &solarSys->SysInfo.PlanetInfo;

		info->loc_pt = planetInfo->CurPt;
		info->type = planetInfo->CurType;
		info->density = planetInfo->CurDensity;
	}

	(void) handled;
	return node;
}

/* ---------------------------------------------------------------------
 * From p6014's planets/surface.c
 * --------------------------------------------------------------------- */

static COUNT
p6014_calc_mineral_deposits (SYSTEM_INFO *SysInfoPtr, COUNT which_deposit)
{
	BYTE j;
	COUNT num_deposits;
	const ELEMENT_ENTRY *eptr;

	eptr = &SysInfoPtr->PlanetInfo.PlanDataPtr->UsefulElements[0];
	num_deposits = 0;
	j = NUM_USEFUL_ELEMENTS;
	do
	{
		BYTE num_possible;

		num_possible = (BYTE)((BYTE)TFB_Random ()
				% (DEPOSIT_QUANTITY (eptr->Density) + 1));
		while (num_possible--)
		{
#define MEDIUM_DEPOSIT_THRESHOLD 150
#define LARGE_DEPOSIT_THRESHOLD 225
			DWORD rand_val;
			UWORD loword, hiword;
			COUNT deposit_quality_fine,
						deposit_quality_gross;
			SDWORD temp_deposit_quality;

			deposit_quality_fine = ((COUNT)TFB_Random () % 100)
			  + (
			     DEPOSIT_QUALITY (eptr->Density)
			     + SysInfoPtr->StarSize
			     ) * 50;

			/* BW: Check whether we're in the NE quadrant */
			if ((GLOBAL_SIS (log_x) > UNIVERSE_TO_LOGX(5000))
					&& (GLOBAL_SIS (log_y) < UNIVERSE_TO_LOGY(6000)))
			{
				deposit_quality_fine =
						(COUNT)(deposit_quality_fine * DEPLETION_RATE);
			}

			/* JMS: mineral blip gets smaller if partially scavenged */
			temp_deposit_quality = deposit_quality_fine
					- (SysInfoPtr->PlanetInfo
					.PartiallyScavengedList[MINERAL_SCAN][which_deposit] * 10);
			if (temp_deposit_quality < 0)
				temp_deposit_quality = 0;

			if (deposit_quality_fine < MEDIUM_DEPOSIT_THRESHOLD)
				deposit_quality_gross = 0;
			else if (deposit_quality_fine < LARGE_DEPOSIT_THRESHOLD)
				deposit_quality_gross = 1;
			else
				deposit_quality_gross = 2;

			rand_val = TFB_Random ();
			loword = LOWORD (rand_val);
			hiword = HIWORD (rand_val);

			if (RESOLUTION_FACTOR == 0)
				SysInfoPtr->PlanetInfo.CurPt.x =
						(LOBYTE (loword) % (MAP_WIDTH - (8 << 1))) + 8;
			else
				SysInfoPtr->PlanetInfo.CurPt.x =
						loword % (MAP_WIDTH - (8 << 1)) + 8;

			if (RESOLUTION_FACTOR == 0)
				SysInfoPtr->PlanetInfo.CurPt.y =
						(HIBYTE (loword) % (MAP_HEIGHT - (8 << 1))) + 8;
			else
				SysInfoPtr->PlanetInfo.CurPt.y =
						hiword % (MAP_HEIGHT - (8 << 1)) + 8;

			SysInfoPtr->PlanetInfo.CurDensity = MAKE_WORD (
					deposit_quality_gross, deposit_quality_fine / 10 + 1);
			SysInfoPtr->PlanetInfo.CurType = eptr->ElementType;

			if ((num_deposits >= which_deposit
					&& !(SysInfoPtr->PlanetInfo.ScanRetrieveMask[MINERAL_SCAN]
					& (1L << num_deposits)))
					|| ++num_deposits == sizeof (DWORD) * 8)
				goto ExitCalcMinerals;
		}
		++eptr;
	} while (--j);

ExitCalcMinerals:
	return (num_deposits);
}

static COUNT
p6014_calc_life_forms (SYSTEM_INFO *SysInfoPtr, COUNT which_life)
{
	COUNT num_life_forms;

	num_life_forms = 0;
	if (PLANSIZE (SysInfoPtr->PlanetInfo.PlanDataPtr->Type) == GAS_GIANT)
		SysInfoPtr->PlanetInfo.LifeChance = -1;
	else
	{
#define MIN_LIFE_CHANCE 10
		SIZE life_var;

		life_var = 0;

		if (SysInfoPtr->PlanetInfo.SurfaceTemperature < -151)
			life_var -= 300;
		else if (SysInfoPtr->PlanetInfo.SurfaceTemperature < -51)
			life_var -= 100;
		else if (SysInfoPtr->PlanetInfo.SurfaceTemperature < 0)
			life_var += 100;
		else if (SysInfoPtr->PlanetInfo.SurfaceTemperature < 50)
			life_var += 300;
		else if (SysInfoPtr->PlanetInfo.SurfaceTemperature < 150)
			life_var += 50;
		else if (SysInfoPtr->PlanetInfo.SurfaceTemperature < 250)
			life_var -= 100;
		else if (SysInfoPtr->PlanetInfo.SurfaceTemperature < 500)
			life_var -= 400;
		else
			life_var -= 800;

		if (SysInfoPtr->PlanetInfo.AtmoDensity == 0)
			life_var -= 1000;
		else if (SysInfoPtr->PlanetInfo.AtmoDensity < 15)
			life_var += 100;
		else if (SysInfoPtr->PlanetInfo.AtmoDensity < 30)
			life_var += 200;
		else if (SysInfoPtr->PlanetInfo.AtmoDensity < 100)
			life_var += 300;
		else if (SysInfoPtr->PlanetInfo.AtmoDensity < 1000)
			life_var += 150;
		else if (SysInfoPtr->PlanetInfo.AtmoDensity < 2500)
			;
		else
			life_var -= 100;

		life_var += 200 + 80 + 80;

		SysInfoPtr->PlanetInfo.LifeChance = life_var;

		life_var = (COUNT)TFB_Random () & 1023;
		if (life_var < SysInfoPtr->PlanetInfo.LifeChance
				|| (SysInfoPtr->PlanetInfo.LifeChance < MIN_LIFE_CHANCE
				&& life_var < MIN_LIFE_CHANCE))
		{
			BYTE num_types;

			num_types = (BYTE)(((BYTE)TFB_Random () % MAX_LIFE_VARIATION) + 1);
			do
			{
				BYTE index, num_creatures, range_types;
				DWORD rand_val;
				UWORD loword, hiword;
				BOOLEAN zoneA, zoneB, zoneC;

				rand_val = (UWORD)TFB_Random ();

				zoneA = (LOGX_TO_UNIVERSE(GLOBAL_SIS (log_x))
						+ LOGY_TO_UNIVERSE(GLOBAL_SIS (log_y)) > 9000);
				zoneB = (LOGX_TO_UNIVERSE(GLOBAL_SIS (log_x))
						+ 3 * LOGY_TO_UNIVERSE(GLOBAL_SIS (log_y)) < 21000);
				zoneC = (3 * LOGX_TO_UNIVERSE(GLOBAL_SIS (log_x))
						+ LOGY_TO_UNIVERSE(GLOBAL_SIS (log_y)) < 19000);

				range_types = 0;
				if (zoneA)
					range_types += NUM_CREATURE_TYPES;
				if (zoneB)
					range_types += NUM_B_CREATURE_TYPES;
				if (zoneC)
					range_types += NUM_C_CREATURE_TYPES;

				if (range_types == 0)
					range_types = 1;
				index = LOBYTE ((UWORD)rand_val) % range_types;

				if (!zoneA)
				{
					index += NUM_CREATURE_TYPES
							+ NUM_SPECIAL_CREATURE_TYPES;
					if (!zoneB)
						index += NUM_B_CREATURE_TYPES;
				}
				if (zoneA && index >= NUM_CREATURE_TYPES)
				{
					index += NUM_SPECIAL_CREATURE_TYPES;
					if (!zoneB)
						index += NUM_B_CREATURE_TYPES;
				}

				/* BW: reduce amounts in the NE quadrant */
				if ((GLOBAL_SIS (log_x) > UNIVERSE_TO_LOGX(5000))
						&& (GLOBAL_SIS (log_y) < UNIVERSE_TO_LOGY(6000)))
					num_creatures = (BYTE)((HIBYTE ((UWORD)rand_val) % 3) + 1);
				else
					num_creatures = (BYTE)((HIBYTE ((UWORD)rand_val) % 10) + 1);

				do
				{
					rand_val = (DWORD)TFB_Random ();
					loword = LOWORD (rand_val);
					hiword = HIWORD (rand_val);

					if (RESOLUTION_FACTOR == 0)
						SysInfoPtr->PlanetInfo.CurPt.x =
								(LOBYTE ((UWORD)rand_val)
								% (MAP_WIDTH - (8 << 1))) + 8;
					else
						SysInfoPtr->PlanetInfo.CurPt.x =
								loword % (MAP_WIDTH - (8 << 1)) + 8;

					if (RESOLUTION_FACTOR == 0)
						SysInfoPtr->PlanetInfo.CurPt.y =
								(HIBYTE ((UWORD)rand_val)
								% (MAP_HEIGHT - (8 << 1))) + 8;
					else
						SysInfoPtr->PlanetInfo.CurPt.y =
								hiword % (MAP_HEIGHT - (8 << 1)) + 8;

					SysInfoPtr->PlanetInfo.CurType = index;

					if ((num_life_forms >= which_life
						&& !(SysInfoPtr->PlanetInfo
						.ScanRetrieveMask[BIOLOGICAL_SCAN]
						& (1L << num_life_forms)))
						|| ++num_life_forms == sizeof (DWORD) * 8)
					{
						num_types = 1;
						break;
					}
				} while (--num_creatures);
			} while (--num_types);
		}
	}

	return (num_life_forms);
}

DWORD
p6014_generate_mineral_deposits (SYSTEM_INFO *sysInfo, COUNT *whichNode)
{
	DWORD oldRand;

	oldRand = TFB_SeedRandom (sysInfo->PlanetInfo.ScanSeed[MINERAL_SCAN]);
	*whichNode = p6014_calc_mineral_deposits (sysInfo, *whichNode);
	return TFB_SeedRandom (oldRand);
}

DWORD
p6014_generate_life_forms (SYSTEM_INFO *sysInfo, COUNT *whichNode)
{
	DWORD oldRand;

	oldRand = TFB_SeedRandom (sysInfo->PlanetInfo.ScanSeed[BIOLOGICAL_SCAN]);
	*whichNode = p6014_calc_life_forms (sysInfo, *whichNode);
	return TFB_SeedRandom (oldRand);
}

UWORD
p6014_calc_gravity (COUNT density, COUNT radius)
{
	/* p6014 computes this inline: CalcGravity(d, r) = (d * r) / 100 */
	return (UWORD) ((DWORD) density * radius / 100);
}

/* ---------------------------------------------------------------------
 * MegaMod-protocol default node generators, backed by p6014's algorithms
 * (p6014's GenerateDefault_generateMinerals/Energy/Life).
 * --------------------------------------------------------------------- */

static bool
p6014_default_minerals (SOLARSYS_STATE *solarSys, PLANET_DESC *world,
		COUNT *whichNode)
{
	(void) world;
	p6014_generate_mineral_deposits (&solarSys->SysInfo, whichNode);
	return true;
}

static bool
p6014_default_energy (SOLARSYS_STATE *solarSys, PLANET_DESC *world,
		COUNT *whichNode)
{
	(void) solarSys;
	(void) world;
	*whichNode = 0;
	return true;
}

static bool
p6014_default_life (SOLARSYS_STATE *solarSys, PLANET_DESC *world,
		COUNT *whichNode)
{
	(void) world;
	p6014_generate_life_forms (&solarSys->SysInfo, whichNode);
	return true;
}

COUNT
GenerateDefault_generateMinerals (const SOLARSYS_STATE *solarSys,
		const PLANET_DESC *world, COUNT whichNode, NODE_INFO *info)
{
	return p6014_node_fill (solarSys, world, whichNode, info,
			p6014_default_minerals);
}

COUNT
GenerateDefault_generateEnergy (const SOLARSYS_STATE *solarSys,
		const PLANET_DESC *world, COUNT whichNode, NODE_INFO *info)
{
	return p6014_node_fill (solarSys, world, whichNode, info,
			p6014_default_energy);
}

COUNT
GenerateDefault_generateLife (const SOLARSYS_STATE *solarSys,
		const PLANET_DESC *world, COUNT whichNode, NODE_INFO *info)
{
	return p6014_node_fill (solarSys, world, whichNode, info,
			p6014_default_life);
}

/* ---------------------------------------------------------------------
 * p6014's lander pickup protocol
 *
 * p6014 had no pickup callbacks.  When the lander hit a surface node,
 * planets/lander.c did this:
 *
 *   1. for an energy node, print the planet's discovery report
 *      (DoDiscoveryReport) unless this is the Androsynth ruins, which
 *      drive their own report from the generator;
 *   2. if the node has "mass_points == 0" (the scanner gives that to
 *      energy nodes of type 1), print the report, drop the report table
 *      and leave the node alone;
 *   3. otherwise mark the node retrieved, set CurNode back to (COUNT)~0
 *      and re-run the generator for that scan type.  The generator may
 *      clear the bit again, which keeps the node on the surface and is
 *      how p6014 hangs story events on pickups (the black orb, the VUX
 *      beast, the Utwig bomb, the Androsynth ruins, ...);
 *   4. if the node stayed, drop the discovery report unless it has been
 *      advanced to another string (i.e. unless it is a cycling report).
 *
 * The functions below reproduce that sequence on top of MegaMod's
 * callPickupForScanType() interface.  The scan type's generator is asked
 * with GENERATE_ALL, which is MegaMod's spelling of p6014's (COUNT)~0
 * "how many nodes are there?" request, so the ported generators see
 * exactly the call p6014's lander made.
 * --------------------------------------------------------------------- */

void
p6014_landerReportCleanup (SOLARSYS_STATE *solarSys)
{
	PLANET_INFO *planetInfo = &solarSys->SysInfo.PlanetInfo;

	if (!planetInfo->DiscoveryString)
		return;

	/* If our discovery strings have cycled, we're done (p6014 lander.c). */
	if (GetStringTableIndex (planetInfo->DiscoveryString) == 0)
	{
		DestroyStringTable (
				ReleaseStringTable (planetInfo->DiscoveryString));
		planetInfo->DiscoveryString = 0;
	}
}

static void
p6014_landerReport (SOLARSYS_STATE *solarSys)
{
	PLANET_INFO *planetInfo = &solarSys->SysInfo.PlanetInfo;

	/* The Androsynth ruins give their report from the generator itself. */
	if (!planetInfo->DiscoveryString
			|| CurStarDescPtr->Index == ANDROSYNTH_DEFINED)
		return;

	UnbatchGraphics ();
	DoDiscoveryReport (MenuSounds);
	BatchGraphics ();
}

/* Marks the node retrieved and lets the generator regenerate it, exactly
 * as p6014's lander did.  Returns true if the generator kept the node. */
static bool
p6014_retrieveNode (SOLARSYS_STATE *solarSys, PLANET_DESC *world,
		COUNT whichNode, BYTE scanType)
{
	PLANET_INFO *planetInfo = &solarSys->SysInfo.PlanetInfo;

	setNodeRetrieved (planetInfo, scanType, whichNode);
	solarSys->CurNode = (COUNT) ~0;
	callGenerateForScanType (solarSys, world, GENERATE_ALL, scanType, NULL);

	return isNodeRetrieved (planetInfo, scanType, whichNode);
}

bool
p6014_pickupNode (SOLARSYS_STATE *solarSys, PLANET_DESC *world,
		COUNT whichNode, BYTE scanType)
{
	bool removed;

	if (scanType == ENERGY_SCAN)
	{
		NODE_INFO info;

		memset (&info, 0, sizeof info);
		p6014_landerReport (solarSys);

		/* p6014's scanner gives energy nodes of type 1 mass_points 0:
		 * the report is read, the node stays, the report is dropped. */
		callGenerateForScanType (solarSys, world, whichNode, ENERGY_SCAN,
				&info);
		if (info.type == 1)
		{
			PLANET_INFO *planetInfo = &solarSys->SysInfo.PlanetInfo;

			if (planetInfo->DiscoveryString)
			{
				DestroyStringTable (ReleaseStringTable (
						planetInfo->DiscoveryString));
				planetInfo->DiscoveryString = 0;
			}
			return false;
		}
	}

	removed = p6014_retrieveNode (solarSys, world, whichNode, scanType);

	if (!removed)
		p6014_landerReportCleanup (solarSys);

	return removed;
}

bool
p6014_pickupMinerals (SOLARSYS_STATE *solarSys, PLANET_DESC *world,
		COUNT whichNode)
{
	return p6014_pickupNode (solarSys, world, whichNode, MINERAL_SCAN);
}

bool
p6014_pickupEnergy (SOLARSYS_STATE *solarSys, PLANET_DESC *world,
		COUNT whichNode)
{
	return p6014_pickupNode (solarSys, world, whichNode, ENERGY_SCAN);
}

bool
p6014_pickupLife (SOLARSYS_STATE *solarSys, PLANET_DESC *world,
		COUNT whichNode)
{
	return p6014_pickupNode (solarSys, world, whichNode, BIOLOGICAL_SCAN);
}
