/*
 * Starmap star-search spheres (Shofixti crash site / Chmmr facility).
 *
 * Project 6014 draws these from planets/triangul.c, which is missing from the
 * archive the port is based on. pstarmap.c calls drawTriangulationSpheres()
 * with its own projection arguments, so the drawing is reproduced here using
 * the same projection formulas.
 */

#include "campaign6014/compat.h"

#include "uqm/campaign6014/gendef.h"
#include "uqm/globdata.h"
#include "uqm/starmap.h"
#include "uqm/units.h"
#include "uqm/planets/planets.h"
#include "libs/gfxlib.h"

#define MAP_FIT_X ((MAX_X_UNIVERSE + 1) / SIS_SCREEN_WIDTH + 1)
#define TRIANGULATION_RADIUS 6

static long
signedDiv (long val, long divisor)
{
	return val >= 0 ? (val + divisor / 2) / divisor
			: -((-val + divisor / 2) / divisor);
}

static COORD
toDispx (COORD ux, POINT mapOrigin, int zoomLevel)
{
	return (COORD) signedDiv ((((long) ux - mapOrigin.x) << zoomLevel)
			* SIS_SCREEN_WIDTH, MAX_X_UNIVERSE + MAP_FIT_X)
			+ ((SIS_SCREEN_WIDTH - 1) >> 1);
}

static COORD
toDispy (COORD uy, POINT mapOrigin, int zoomLevel)
{
	return (COORD) signedDiv ((((long) mapOrigin.y - uy) << zoomLevel)
			* SIS_SCREEN_HEIGHT, MAX_Y_UNIVERSE + 2)
			+ ((SIS_SCREEN_HEIGHT - 1) >> 1);
}

void
drawTriangulationSpheres (COUNT which_space, BOOLEAN orz_space,
		RECT *pClipRect, POINT mapOrigin, int zoomLevel)
{
	const STAR_DESC *pSD;
	BOOLEAN showShofixti;
	BOOLEAN showChmmr;

	if (which_space > 1 || orz_space)
		return;
	if (GET_GAME_STATE (HIDE_TRIANGULATION_SPHERES))
		return;

	showShofixti = GET_GAME_STATE (TRIANGULATION_SPHERES_SHOFIXTI) != 0;
	showChmmr = GET_GAME_STATE (TRIANGULATION_SPHERES_CHMMR) != 0;
	if (!showShofixti && !showChmmr)
		return;

	for (pSD = star_array; pSD->star_pt.x <= MAX_X_UNIVERSE
			&& pSD->star_pt.y <= MAX_Y_UNIVERSE; ++pSD)
	{
		DRECT dr;
		POINT origin;
		BOOLEAN draw = (showShofixti
				&& pSD->Index == SHOFIXTI_CRASH_SITE_DEFINED)
				|| (showChmmr && pSD->Index == CHMMR_DEFINED);

		if (!draw)
			continue;

		origin.x = toDispx (pSD->star_pt.x, mapOrigin, zoomLevel);
		origin.y = toDispy (pSD->star_pt.y, mapOrigin, zoomLevel);
		if (pClipRect && !pointWithinRect (*pClipRect, origin))
			continue;

		dr.corner.x = origin.x - RES_SCALE (TRIANGULATION_RADIUS);
		dr.corner.y = origin.y - RES_SCALE (TRIANGULATION_RADIUS);
		dr.extent.width = RES_SCALE (TRIANGULATION_RADIUS * 2);
		dr.extent.height = RES_SCALE (TRIANGULATION_RADIUS * 2);

		SetContextForeGroundColor (
				BUILD_COLOR (MAKE_RGB15 (0x1F, 0x1F, 0x00), 0x0E));
		DrawOval (&dr, 1, FALSE);
	}
}
