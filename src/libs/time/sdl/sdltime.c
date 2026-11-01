/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 */

/* By Serge van den Boom
 */

#include <stdlib.h>

#include "sdltime.h"
#include "libs/log.h"
#include "libs/timelib.h"

/* Turbo mode (P6014_TURBO). See libs/timelib.h for the full contract.
 *
 * turboFactor is written once by P6014_Turbo_Init() on the main thread
 * before any other thread exists, and only read afterwards, so no locking
 * is needed. It is initialised to the "normal speed" value so that a
 * GetTimeCounter() call made before InitTimeSystem() behaves exactly as it
 * always did. */
static DWORD turboFactor = 1;

static Uint64
GetRealMilliseconds (void)
{
	/* 64-bit so that the millisecond counter cannot wrap under us during a
	 * long session; SDL_GetTicks() alone wraps after 49.7 days. */
#if SDL_VERSION_ATLEAST(2, 0, 18)
	return SDL_GetTicks64 ();
#else
	return (Uint64) SDL_GetTicks ();
#endif
}

void
P6014_Turbo_Init (void)
{
	const char *value = getenv ("P6014_TURBO");
	long factor = 1;

	if (value != NULL && *value != '\0')
	{
		char *end = NULL;
		long parsed = strtol (value, &end, 10);

		if (end == value || parsed < 1)
			log_add (log_User, "P6014_TURBO='%s' is not a positive "
					"integer; running at normal speed.", value);
		else
			factor = parsed;
	}

	if (factor > P6014_TURBO_MAX)
	{
		log_add (log_User, "P6014_TURBO=%ld exceeds the maximum of %d; "
				"clamping.", factor, P6014_TURBO_MAX);
		factor = P6014_TURBO_MAX;
	}

	turboFactor = (DWORD) factor;

	if (turboFactor > 1)
	{
		log_add (log_User, "Turbo mode: game time runs %lux faster than "
				"real time (P6014_TURBO=%lu).",
				(unsigned long) turboFactor, (unsigned long) turboFactor);
	}
}

DWORD
P6014_Turbo_GetFactor (void)
{
	return turboFactor;
}

DWORD
P6014_Turbo_SleepMs (TimePeriod gameTime)
{
	if (turboFactor <= 1)
	{
		/* The pre-turbo expression, unchanged, to keep the default path
		 * bit-identical (including its 32-bit wrap behaviour). */
		return gameTime * 1000 / ONE_SECOND;
	}

	if (gameTime == 0)
		return 0;

	/* Convert game ticks straight to wall-clock milliseconds, dividing by
	 * the factor at the same time. Done in 64 bits so that neither the
	 * multiplication nor the division can overflow. The result is then
	 * truncated to whole milliseconds, so very short sleeps with a high
	 * factor become SDL_Delay(0). */
	return (DWORD) (((Uint64) gameTime * 1000) /
			(ONE_SECOND * (Uint64) turboFactor));
}

TimePeriod
P6014_Turbo_GameTimeFromMs (DWORD wallMs)
{
	if (turboFactor <= 1)
	{
		/* The historical conversion, unchanged. */
		return (wallMs / 1000) * ONE_SECOND +
				((wallMs % 1000) * ONE_SECOND / 1000);
	}

	/* Same conversion, but onto the scaled game-time axis: a deadline that
	 * is N milliseconds of real time away is N * factor milliseconds of
	 * game time away. Saturate instead of wrapping for the "no deadline"
	 * case (UINT32_MAX) and similar far-future values. */
	{
		Uint64 ticks = (Uint64) wallMs * (Uint64) turboFactor *
				ONE_SECOND / 1000;
		if (ticks > 0xFFFFFFFFu)
			return (TimePeriod) 0xFFFFFFFFu;
		return (TimePeriod) ticks;
	}
}

void
SDLWrapper_InitTimeSystem (void)
{
	P6014_Turbo_Init ();
}

Uint32
SDLWrapper_GetTimeCounter (void)
{
	Uint64 ticks;

	if (turboFactor <= 1)
	{
		Uint32 rawTicks = SDL_GetTicks ();
		return (rawTicks / 1000) * ONE_SECOND +
				((rawTicks % 1000) * ONE_SECOND / 1000);
		// Use the following instead when confirming "random" lockup bugs (see #668)
		//return rawTicks * ONE_SECOND / 1000;
	}

	/* Turbo: scale the real elapsed milliseconds, in 64 bits, before
	 * converting to the game's TimeCount. SDL's millisecond counter is only
	 * 32 bits (it wraps after 49.7 days), so widen it first and scale the
	 * widened value: at the maximum factor of 64 the product would still
	 * need 9 million years of uptime to overflow a Uint64. Multiplying the
	 * raw 32-bit tick count would otherwise need care at every call. */
	ticks = GetRealMilliseconds () * (Uint64) turboFactor;

	/* The TimeCount type is still 32-bit, so this truncates exactly like
	 * the normal path does when the counter wraps; the game keeps working
	 * for the same amount of game time as before, just sooner in
	 * wall-clock time. */
	return (TimeCount) ((ticks / 1000) * ONE_SECOND +
			((ticks % 1000) * ONE_SECOND / 1000));
}
