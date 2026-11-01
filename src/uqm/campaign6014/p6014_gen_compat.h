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
 *
 * p6014 also had no separate pickup callbacks: its lander marked the node
 * retrieved, asked the generator to regenerate it, and let the generator
 * clear the bit again to keep the node on the surface and hang a story
 * event on the pickup (planets/lander.c in p6014).  MegaMod split that into
 * GenerateFunctions.pickupMinerals/pickupEnergy/pickupLife; the p6014_
 * pickup functions below implement p6014's half of the protocol for the
 * campaign generators, which are wired to them.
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

/* p6014's lander pickup behaviour (p6014 planets/lander.c), for the
 * GenerateFunctions pickup* callbacks the campaign generators use. */
bool p6014_pickupMinerals (SOLARSYS_STATE *solarSys, PLANET_DESC *world,
		COUNT whichNode);
bool p6014_pickupEnergy (SOLARSYS_STATE *solarSys, PLANET_DESC *world,
		COUNT whichNode);
bool p6014_pickupLife (SOLARSYS_STATE *solarSys, PLANET_DESC *world,
		COUNT whichNode);

/* The same pickup protocol for one node of any scan type, so a generator
 * with its own pickup side effects can reuse p6014's report and retrieval
 * steps.  Returns true if the node should be removed from the surface. */
bool p6014_pickupNode (SOLARSYS_STATE *solarSys, PLANET_DESC *world,
		COUNT whichNode, BYTE scanType);

/* p6014's lander drops a discovery report that is not cycling as soon as a
 * node stays on the surface (p6014 planets/lander.c). Generators that keep
 * a node must call this after the report has been shown. */
void p6014_landerReportCleanup (SOLARSYS_STATE *solarSys);

#if defined(__cplusplus)
}
#endif

#endif /* UQM_CAMPAIGN6014_P6014_GEN_COMPAT_H_ */
