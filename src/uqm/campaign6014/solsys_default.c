/*
 * Project 6014's default solar-system layout.
 *
 * p6014 seeds the shared RNG from the star coordinates and then lays out
 * planets/moons with FillOrbits() + its own GeneratePlanets(); MegaMod seeds a
 * separate RandomContext and uses a different generator, so the same system
 * ends up with different planets. This module reimplements p6014's default
 * path and is called from generate/gendefault.c in campaign builds.
 */

#include "campaign6014/compat.h"
#include "campaign6014/p6014_gen_compat.h"

#include "uqm/planets/planets.h"
#include "uqm/planets/generate.h"
#include "uqm/globdata.h"
#include "uqm/starmap.h"
#include "uqm/units.h"
#include "libs/mathlib.h"
#include <stdio.h>

static void p6014_generate_planets (SOLARSYS_STATE *solarSys);

/* The RNG is seeded by LoadSolarSys (planets/solarsys.c) exactly as p6014
 * does it: seedRandomForSolarSys() over the star's universe position, then
 * one draw for the sun's rand_seed. By the time the generator runs, the RNG
 * is therefore in the same state as in p6014. */

bool
p6014_generate_default_planets (SOLARSYS_STATE *solarSys)
{
	FillOrbits (solarSys, (BYTE) ~0, solarSys->PlanetDesc, FALSE);
	p6014_generate_planets (solarSys);


	return true;
}

bool
p6014_generate_default_moons (SOLARSYS_STATE *solarSys, PLANET_DESC *planet)
{
	FillOrbits (solarSys, planet->NumPlanets, solarSys->MoonDesc, FALSE);
	return true;
}

/* Ported verbatim from p6014's planets/generate/gendefault.c. */
static void
p6014_generate_planets (SOLARSYS_STATE *solarSys)
{
	COUNT i;
	PLANET_DESC *planet;

	for (i = solarSys->SunDesc[0].NumPlanets,
			planet = &solarSys->PlanetDesc[0]; i; --i, ++planet)
	{
		DWORD rand_val;
		BYTE byte_val;
		BYTE num_moons;
		BYTE type;

		rand_val = TFB_Random ();
		byte_val = LOBYTE (rand_val);

		num_moons = 0;
		type = PlanData[planet->data_index & ~PLANET_SHIELDED].Type;
		switch (PLANSIZE (type))
		{
			case LARGE_ROCKY_WORLD:
				if (byte_val < 0x00FF * 25 / 100)
				{
					if (byte_val < 0x00FF * 5 / 100)
						++num_moons;
					++num_moons;
				}
				break;
			case GAS_GIANT:
				if (byte_val < 0x00FF * 90 / 100)
				{
					if (byte_val < 0x00FF * 75 / 100)
					{
						if (byte_val < 0x00FF * 50 / 100)
						{
							if (byte_val < 0x00FF * 25 / 100)
								++num_moons;
							++num_moons;
						}
						++num_moons;
					}
					++num_moons;
				}
				break;
		}
		planet->NumPlanets = num_moons;
	}
}

#ifdef P6014_CAMPAIGN
/* Development aid: dump every star system's generated layout.
 *
 * Mirrors p6014's LoadSolarSys() seeding exactly (star coordinates, one draw
 * for the sun, then generatePlanets) so the output can be diffed against
 * p6014's own p6014_dump_solar_systems(). Triggered by P6014_SOLSYS_DUMP=1.
 */
void
p6014_dump_all_systems (void)
{
	COUNT i;

	for (i = 0; i < NUM_SOLAR_SYSTEMS; ++i)
	{
		SOLARSYS_STATE state;
		PLANET_DESC *planet;
		DWORD old_seed;
		COUNT j;

		memset (&state, 0, sizeof state);
		pSolarSysState = &state;
		if (SysGenRNG == NULL)
			SysGenRNG = RandomContext_New ();
		CurStarDescPtr = &star_array[i];
		state.genFuncs = getGenerateFunctions (CurStarDescPtr->Index);
		if (!state.genFuncs)
			continue;

		state.SunDesc[0].data_index = STAR_TYPE (CurStarDescPtr->Type);
		/* the SIS position selects the mineral/life regions */
		GLOBAL_SIS (log_x) = UNIVERSE_TO_LOGX (CurStarDescPtr->star_pt.x);
		GLOBAL_SIS (log_y) = UNIVERSE_TO_LOGY (CurStarDescPtr->star_pt.y);

		old_seed = TFB_SeedRandom (MAKE_DWORD (
				CurStarDescPtr->star_pt.x - 5000,
				CurStarDescPtr->star_pt.y - 6000));
		state.SunDesc[0].rand_seed = TFB_Random ();
		(*state.genFuncs->generatePlanets) (&state);
		TFB_SeedRandom (old_seed);

		printf ("p6014solsys: star=%d seed=%08x planets=%d", (int) i,
				(unsigned) MAKE_DWORD (CurStarDescPtr->star_pt.x - 5000,
						CurStarDescPtr->star_pt.y - 6000),
				(int) state.SunDesc[0].NumPlanets);
		printf ("\n");
		fflush (stdout);
		for (j = 0, planet = &state.PlanetDesc[0];
				j < state.SunDesc[0].NumPlanets; ++j, ++planet)
			printf (" [%d:%d r%d m%d s%08x]", (int) j,
					(int) (planet->data_index & ~PLANET_SHIELDED),
					(int) (planet->radius >> 6),
					(int) planet->NumPlanets,
					(unsigned) planet->rand_seed);
		for (j = 0, planet = &state.PlanetDesc[0];
				j < state.SunDesc[0].NumPlanets; ++j, ++planet)
		{	// surface content: scan-seed chain + every generated node
			DWORD s0, s1, s2;
			COUNT bio, min, k;

			planet->pPrevDesc = &state.SunDesc[0];
			if ((planet->data_index & ~PLANET_SHIELDED)
					>= NUMBER_OF_PLANET_TYPES)
			{
				printf ("nodes: star=%d p=%d special=%d\n", (int) i,
						(int) j, (int) planet->data_index);
				fflush (stdout);
				continue;
			}

			s0 = DoPlanetaryAnalysis (&state.SysInfo, planet);
			state.SysInfo.PlanetInfo.ScanSeed[BIOLOGICAL_SCAN] = s0;
			k = (COUNT) ~0;
			s1 = p6014_generate_life_forms (&state.SysInfo, &k);
			bio = k;
			state.SysInfo.PlanetInfo.ScanSeed[MINERAL_SCAN] = s1;
			k = (COUNT) ~0;
			s2 = p6014_generate_mineral_deposits (&state.SysInfo, &k);
			min = k;
			state.SysInfo.PlanetInfo.ScanSeed[ENERGY_SCAN] = s2;

			printf ("nodes: star=%d p=%d res=%d map=%dx%d bio=%d min=%d"
					" seeds=%08x,%08x,%08x"
					" life=%d", (int) i, (int) j, (int) RESOLUTION_FACTOR,
					(int) MAP_WIDTH, (int) MAP_HEIGHT,
					(int) bio, (int) min,
					(unsigned) s0, (unsigned) s1, (unsigned) s2,
					(int) state.SysInfo.PlanetInfo.LifeChance);
			for (k = 0; k < min; ++k)
			{
				NODE_INFO info;

				(*state.genFuncs->generateMinerals) (&state, planet, k,
						&info);
				printf (" m[%d:%d,%d,%d]", (int) k, (int) info.loc_pt.x,
						(int) info.loc_pt.y, (int) info.density << 16
						| (int) (info.type & 0xffff));
			}
			for (k = 0; k < bio; ++k)
			{
				NODE_INFO info;

				(*state.genFuncs->generateLife) (&state, planet, k, &info);
				printf (" b[%d:%d,%d,%d]", (int) k, (int) info.loc_pt.x,
						(int) info.loc_pt.y, (int) info.type);
			}
			printf ("\n");
			fflush (stdout);
		}
	}
}
#endif /* P6014_CAMPAIGN */
