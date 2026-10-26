#ifndef CAMPAIGN6014_GENDEF_H
#define CAMPAIGN6014_GENDEF_H

/*
 * Project 6014 star index enum (from project6014/sc2/src/uqm/encount.h).
 *
 * These are indices into the p6014 starmap array in
 * campaign6014/plandata.c. They intentionally replace MegaMod's enum when
 * P6014_CAMPAIGN is set: the two maps are different galaxies and the indices
 * are not interchangeable.
 *
 * NOTE: MegaMod-only systems (ARILOU_DEFINED, RAINBOW0..9, URQUAN0..2,
 * KOHRAH0..2, MOTHER_ARK_DEFINED, ZOQ_COLONY0..3, ZOQ_SCOUT_DEFINED,
 * ALGOLITES_DEFINED, SPATHI_MONUMENT_DEFINED, EXCAVATION_SITE_DEFINED,
 * DESTROYED_STARBASE_DEFINED) do not exist here. Code using them must be
 * guarded with #ifndef P6014_CAMPAIGN, or replaced by the p6014 equivalent
 * (see CAMPAIGN.md).
 */

#include "libs/compiler.h"

#if defined(__cplusplus)
extern "C" {
#endif

enum
{
SOL_DEFINED = 1,
	SHOFIXTI_DEFINED,
	MAIDENS_DEFINED,
	START_COLONY_DEFINED,
	SPATHI_DEFINED,
	ZOQFOT_DEFINED,

	MELNORME0_DEFINED,
	MELNORME1_DEFINED,
	MELNORME2_DEFINED,
	MELNORME3_DEFINED,
	MELNORME4_DEFINED,
	MELNORME5_DEFINED,
	MELNORME6_DEFINED,
	MELNORME7_DEFINED,
	MELNORME8_DEFINED,

	TALKING_PET_DEFINED,
	CHMMR_DEFINED,
	SYREEN_DEFINED,
	BURVIXESE_DEFINED,
	SLYLANDRO_DEFINED,
	DRUUGE_DEFINED,
	BOMB_DEFINED,
	AQUA_HELIX_DEFINED,
	SUN_DEVICE_DEFINED,
	TAALO_PROTECTOR_DEFINED,
	SHIP_VAULT_DEFINED,
	URQUAN_WRECK_DEFINED,
	VUX_BEAST_DEFINED,
	SAMATRA_DEFINED,
	MYCON_DEFINED,
	EGG_CASE0_DEFINED,
	EGG_CASE1_DEFINED,
	EGG_CASE2_DEFINED,
	PKUNK_DEFINED,
	UTWIG_DEFINED,
	SUPOX_DEFINED,
	YEHAT_DEFINED,
	VUX_DEFINED,
	ORZ_DEFINED,
	THRADD_DEFINED,
	RAINBOW_DEFINED,
	RAINBOW_KNOWN_DEFINED,
	ILWRATH_DEFINED,
	ANDROSYNTH_DEFINED,
	MYCON_TRAP_DEFINED,
	LURG_DEFINED,					// JMS: Lurg home system
	SHOFIXTI_CRASH_SITE_DEFINED,	// JMS: Shofixti distress site
	SLAVERACE_DEFINED,
	MELNORME_HOME_DEFINED,          // Also generates deflection shield in hyperspace
	ORZ_SPACE_PORTAL_DEFINED,		// JMS: Portal to ORZ space
	HINT_DEFINED,					// JMS: Those guys that have mysteriously vanished
	HINT2_DEFINED,					// JMS: Gamma Janus, the supposed precursor artifact that Yehat tell player about
	SHOFIXTI_COLONY_DEFINED,		// JMS: Crappy Shofixti colony
};

#define UMGAH_DEFINED TALKING_PET_DEFINED
/*
 * MegaMod plot machinery uses NUM_PLOTS/WAR_ERA/SUCCESS/HOME and a number of
 * star ids that do not exist on the p6014 map. The campaign build keeps that
 * machinery compiling (it is disabled at runtime unless seeding is enabled),
 * so provide a plot count and map the MegaMod-only ids onto p6014 systems.
 * These mappings are placeholders for compilation; the p6014 campaign uses
 * its own fixed placements instead of the MegaMod seeded plot system.
 */
#define NUM_PLOTS            (SHOFIXTI_COLONY_DEFINED + 1)
#define WAR_ERA              NUM_PLOTS
#define SUCCESS              NUM_PLOTS
#define HOME                 (NUM_PLOTS + 1)

#define ARILOU_DEFINED              RAINBOW_DEFINED
#define RAINBOW0_DEFINED            MELNORME0_DEFINED
#define RAINBOW1_DEFINED            MELNORME1_DEFINED
#define RAINBOW2_DEFINED            MELNORME2_DEFINED
#define RAINBOW3_DEFINED            MELNORME3_DEFINED
#define RAINBOW4_DEFINED            MELNORME4_DEFINED
#define RAINBOW5_DEFINED            MELNORME5_DEFINED
#define RAINBOW6_DEFINED            MELNORME6_DEFINED
#define RAINBOW7_DEFINED            MELNORME7_DEFINED
#define RAINBOW8_DEFINED            MELNORME8_DEFINED
#define RAINBOW9_DEFINED            MELNORME_HOME_DEFINED
#define ZOQ_SCOUT_DEFINED           ZOQFOT_DEFINED
#define URQUAN0_DEFINED             URQUAN_WRECK_DEFINED
#define URQUAN1_DEFINED             SAMATRA_DEFINED
#define URQUAN2_DEFINED             MYCON_TRAP_DEFINED
#define KOHRAH0_DEFINED             SLAVERACE_DEFINED
#define KOHRAH1_DEFINED             HINT_DEFINED
#define KOHRAH2_DEFINED             HINT2_DEFINED
#define DESTROYED_STARBASE_DEFINED  SOL_DEFINED
#define MOTHER_ARK_DEFINED          BURVIXESE_DEFINED
#define ZOQ_COLONY0_DEFINED         SHOFIXTI_COLONY_DEFINED
#define ZOQ_COLONY1_DEFINED         SHOFIXTI_CRASH_SITE_DEFINED
#define ZOQ_COLONY2_DEFINED         LURG_DEFINED
#define ZOQ_COLONY3_DEFINED         ORZ_SPACE_PORTAL_DEFINED
#define ALGOLITES_DEFINED           SPATHI_DEFINED
#define SPATHI_MONUMENT_DEFINED     SPATHI_DEFINED
#define EXCAVATION_SITE_DEFINED     ANDROSYNTH_DEFINED


#if defined(__cplusplus)
}
#endif

#endif /* CAMPAIGN6014_GENDEF_H */
