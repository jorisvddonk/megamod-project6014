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

#include "uqm/planets/planets.h"
#include "uqm/planets/generate.h"
#include "uqm/globdata.h"
#include "uqm/starmap.h"
#include "uqm/units.h"
#include "libs/mathlib.h"

static void p6014_generate_planets (SOLARSYS_STATE *solarSys);

/* p6014's seedRandomForSolarSys(): the system's layout is seeded from the
 * star's universe position, not from MegaMod's RandomContext. */
static DWORD
p6014_seed_solar_sys (void)
{
	return TFB_SeedRandom (MAKE_DWORD (CurStarDescPtr->star_pt.x - 5000,
			CurStarDescPtr->star_pt.y - 5000));
}

bool
p6014_generate_default_planets (SOLARSYS_STATE *solarSys)
{
	DWORD old_seed = p6014_seed_solar_sys ();

	FillOrbits (solarSys, (BYTE) ~0, solarSys->PlanetDesc, FALSE);
	p6014_generate_planets (solarSys);

	TFB_SeedRandom (old_seed);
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
