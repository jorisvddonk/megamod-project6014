/*
 * MegaMod's SIS exposes a few flash-rectangle helpers that the campaign's
 * SIS (Project 6014's own sis.c) does not need. Other MegaMod modules
 * (confirm.c, gameopt.c, menu.c, roster.c) still call them, so provide
 * harmless equivalents.
 */
#include "campaign6014/compat.h"

#include "uqm/sis.h"

/* MegaMod's starbase screen uses this HD fuel frame handle. */
FRAME hdFuelFrame;

/* PreUpdateFlashRect() and PostUpdateFlashRect() are in sis.c, beside the
 * flash task: text typed in a flashing box needs them. */

void
SetAdditionalRect (const RECT *pRect, COUNT number)
{
	(void) pRect;
	(void) number;
}

void
DumpAdditionalRect (void)
{
}

BOOLEAN
PauseFlash (void)
{
	return FALSE;
}

/* --- SIS self-check (P6014_SELFTEST=1) -------------------------------- */
#include <stddef.h>
#include <unistd.h>
#include "uqm/globdata.h"
#include "uqm/sis.h"

extern FRAME ActivityFrame, StatusFrame, PlayFrame, FlagStatFrame;
extern FRAME MiscDataFrame;

void
p6014_sis_selftest_log (void)
{
	p6014_log ("selftest: sizeof(SIS_STATE)=%d offsets ModuleSlots=%d"
			" ShipName=%d CommanderName=%d PlanetName=%d",
			(int) sizeof (SIS_STATE),
			(int) offsetof (SIS_STATE, ModuleSlots),
			(int) offsetof (SIS_STATE, ShipName),
			(int) offsetof (SIS_STATE, CommanderName),
			(int) offsetof (SIS_STATE, PlanetName));
	p6014_log ("selftest: RU=%lu fuel=%lu crew=%d landers=%d"
			" ship='%s' captain='%s' planet='%s' whichShip=%d",
			(unsigned long) GLOBAL_SIS (ResUnits),
			(unsigned long) GLOBAL_SIS (FuelOnBoard),
			(int) GLOBAL_SIS (CrewEnlisted),
			(int) GLOBAL_SIS (NumLanders),
			(const char *) GLOBAL_SIS (ShipName),
			(const char *) GLOBAL_SIS (CommanderName),
			(const char *) GLOBAL_SIS (PlanetName),
			(int) GET_GAME_STATE (WHICH_SHIP_PLAYER_HAS));
	p6014_log ("selftest: frames activity=%d status=%d playmenu=%d"
			" flagstat=%d misc=%d",
			ActivityFrame ? (int) GetFrameCount (ActivityFrame) : -1,
			StatusFrame ? (int) GetFrameCount (StatusFrame) : -1,
			PlayFrame ? (int) GetFrameCount (PlayFrame) : -1,
			FlagStatFrame ? (int) GetFrameCount (FlagStatFrame) : -1,
			MiscDataFrame ? (int) GetFrameCount (MiscDataFrame) : -1);
}

/* Entry point used by starcon.c when P6014_SELFTEST is set: draw the SIS
 * once, log its state/art, save a screenshot and leave without running the
 * game loop. */
void
p6014_run_sis_selftest (void)
{
	extern void TFB_ScreenShot (void);

	InitSISContexts ();
	DrawSISMessage ("SELFTEST");
	DrawSISTitle ("PROCYON");
	DrawSISFrame ();
	p6014_sis_selftest_log ();
	TFB_ScreenShot ();
	_exit (0);
}
