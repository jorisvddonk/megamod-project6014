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

#ifndef LIBS_TIMELIB_H_
#define LIBS_TIMELIB_H_

#define TIMELIB SDL

#include "libs/compiler.h"

#if defined(__cplusplus)
extern "C" {
#endif

/* ONE_SECOND is the LCM of all the fractions of a second the game uses.
 * Battle is 24 FPS, Landers are 35 FPS, most UI-level things are 15 FPS,
 * The Interplanetary flight is 30 FPS, Comm ambient animation is 40 FPS,
 * (also Comm Oscilloscope is 32 FPS, but it does not require a stable
 * timer and currently runs within the Comm ambient anim paradigm anyway)
 * Thus, the minimum value for ONE_SECOND is 840. */
#if TIMELIB == SDL
#	define ONE_SECOND 840
#endif

typedef DWORD TimeCount;
typedef DWORD TimePeriod;

extern void InitTimeSystem (void);
extern void UnInitTimeSystem (void);
extern TimeCount GetTimeCounter (void);

/* "Turbo" mode: run the game N times faster than real time.
 *
 * Intended for automated tests (and impatient humans). The environment
 * variable P6014_TURBO=N, N in 1..64, is read once by InitTimeSystem();
 * unset (or 1) means completely normal behaviour.
 *
 * The game's logical clock (GetTimeCounter) is scaled by N and every
 * thread sleep (SleepThread / SleepThreadUntil) is divided by N, so
 * animations, battle timing and menu timers keep their relative pacing
 * while everything happens N times faster in wall-clock time.
 *
 * Known approximations while turbo is active (all acceptable for a test
 * aid, none of them affect the factor-1 path):
 *  - Audio is still paced by the sound hardware: music, speech and
 *    streamed fades complete N times "early" in game time (the mixer
 *    sleeps are scaled, but the device drains buffers in real time).
 *  - libs/callback/alarm.c keeps using raw SDL_GetTicks() milliseconds,
 *    so alarm-driven effects (e.g. the flashing rect in sis.c) and the
 *    netplay connect timeouts still elapse in real time, i.e. they look
 *    N times slower relative to the game.
 *  - Sleeps that become less than one millisecond round down to
 *    SDL_Delay(0); the loops that use them then spin on the (already
 *    scaled) time counter instead of sleeping.
 *  - The TimeCount type is still 32-bit, so it wraps after the same
 *    amount of *game* time as before (about 59 days), which is now
 *    reached N times sooner in wall-clock time. */
#define P6014_TURBO_MAX 64

/* Reads P6014_TURBO and clamps it. Called exactly once, from
 * InitTimeSystem(), on the main thread before any other thread exists. */
extern void P6014_Turbo_Init (void);
/* The factor currently in effect; always >= 1. */
extern DWORD P6014_Turbo_GetFactor (void);
/* Converts an amount of game time into the wall-clock milliseconds a
 * thread should sleep for it. With a factor of 1 this is the historical
 * `gameTime * 1000 / ONE_SECOND`. */
extern DWORD P6014_Turbo_SleepMs (TimePeriod gameTime);
/* Converts a wall-clock millisecond timestamp (as produced by
 * libs/callback/alarm.c) onto the game-time axis. Lets code that mixes
 * absolute real-time deadlines with the game clock keep working unchanged;
 * with a factor of 1 it is the historical ms -> TimeCount conversion. */
extern TimePeriod P6014_Turbo_GameTimeFromMs (DWORD wallMs);

#if defined(__cplusplus)
}
#endif

#endif  /* LIBS_TIMELIB_H_ */

