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

void
PreUpdateFlashRect (void)
{
}

void
PostUpdateFlashRect (void)
{
}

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
