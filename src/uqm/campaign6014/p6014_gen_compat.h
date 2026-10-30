/*
 * Project 6014 generator compatibility layer.
 *
 * p6014's planet/system generators drive a handful of planet-analysis and
 * surface helpers with a different signature from MegaMod's:
 *
 *   p6014                          MegaMod
 *   DoPlanetaryAnalysis()->DWORD   DoPlanetaryAnalysis()->void
 *   GenerateLifeForms(sys, &i)     GenerateLifeForms(sys, which, NODE_INFO*)
 *   GenerateMineralDeposits(...)   GenerateMineralDeposits(sys, which, info)
 *   CalcGravity(density, radius)   CalcGravity(const PLANET_INFO*)
 *
 * The ported generators (src/uqm/campaign6014/generate/) call the p6014_
 * variants below, which preserve p6014's seeding behaviour on top of
 * MegaMod's node protocol: like MegaMod's own default generator, the RNG seed
 * after each pass is taken from SysGenRNG and stored as the next scan seed.
 */

#ifndef UQM_CAMPAIGN6014_P6014_GEN_COMPAT_H_
#define UQM_CAMPAIGN6014_P6014_GEN_COMPAT_H_

#include "types.h"
#include "uqm/planets/planets.h"
#include "uqm/planets/plandata.h"
#include "uqm/planets/sundata.h"
#include "uqm/planets/generate.h"

#if defined(__cplusplus)
extern "C" {
#endif

/* p6014's generators call this with the Vela factory string table. */
#define VELA_FACTORY_STRTAB "text.velafactory"

typedef bool (*p6014_node_function) (SOLARSYS_STATE *solarSys,
		PLANET_DESC *world, COUNT *whichNode);

DWORD p6014_planetary_analysis (SYSTEM_INFO *sysInfo, PLANET_DESC *world);
DWORD p6014_generate_life_forms (SYSTEM_INFO *sysInfo, COUNT *whichNode);
DWORD p6014_generate_mineral_deposits (SYSTEM_INFO *sysInfo,
		COUNT *whichNode);
UWORD p6014_calc_gravity (COUNT density, COUNT radius);

/* Bridges p6014's node protocol to MegaMod's scanner. */
COUNT p6014_node_fill (const SOLARSYS_STATE *solarSys,
		const PLANET_DESC *world, COUNT whichNode, NODE_INFO *info,
		p6014_node_function nodeFunction);

#if defined(__cplusplus)
}
#endif

#endif /* UQM_CAMPAIGN6014_P6014_GEN_COMPAT_H_ */
