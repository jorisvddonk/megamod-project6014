/*
 * Project 6014 generator compatibility layer; see p6014_gen_compat.h.
 */

#include "campaign6014/compat.h"
#include "campaign6014/p6014_gen_compat.h"

#include "uqm/planets/solarsys.h"

DWORD
p6014_planetary_analysis (SYSTEM_INFO *sysInfo, PLANET_DESC *world)
{
	DoPlanetaryAnalysis (sysInfo, world);
	return RandomContext_GetSeed (SysGenRNG);
}

DWORD
p6014_generate_life_forms (SYSTEM_INFO *sysInfo, COUNT *whichNode)
{
	GenerateLifeForms (sysInfo, GENERATE_ALL, NULL);
	(void) whichNode;
	return RandomContext_GetSeed (SysGenRNG);
}

DWORD
p6014_generate_mineral_deposits (SYSTEM_INFO *sysInfo, COUNT *whichNode)
{
	GenerateMineralDeposits (sysInfo, GENERATE_ALL, NULL);
	(void) whichNode;
	return RandomContext_GetSeed (SysGenRNG);
}

UWORD
p6014_calc_gravity (COUNT density, COUNT radius)
{
	PLANET_INFO planetInfo;

	memset (&planetInfo, 0, sizeof planetInfo);
	planetInfo.PlanetDensity = density;
	planetInfo.PlanetRadius = radius;
	return CalcGravity (&planetInfo);
}
