/*
 * Project 6014 campaign: current-screen indicator for the drive harness.
 *
 * The game is a stack of blocking DoInput() loops, so "which screen is up" is
 * not a single engine global. Each screen's input function sets this once per
 * frame (it runs for the whole lifetime of the screen); the innermost loop
 * wins, because it is the one running. The control socket (see control.c)
 * snapshots it into `state`, `await`, `assert` and `until`.
 *
 * Values are append-only: control.c maps them to the names used by the
 * harness, so do not renumber existing entries.
 */

#ifndef CAMPAIGN6014_SCREEN_H
#define CAMPAIGN6014_SCREEN_H

#ifdef P6014_CAMPAIGN

#if defined(__cplusplus)
extern "C" {
#endif

enum
{
	P6014_SCREEN_UNKNOWN = 0,
	P6014_SCREEN_MAINMENU,
	P6014_SCREEN_SOLARSYS,
	P6014_SCREEN_HYPERSPACE,
	P6014_SCREEN_STARMAP,
	P6014_SCREEN_STARBASE,
	P6014_SCREEN_OUTFIT,
	P6014_SCREEN_SHIPYARD,
	P6014_SCREEN_COMM,
	P6014_SCREEN_ORBITMENU,
	P6014_SCREEN_PLANET,
	P6014_SCREEN_MELEE,
	P6014_SCREEN_BATTLE,
	P6014_SCREEN_SAVE,
	P6014_SCREEN_LOAD,
	P6014_SCREEN_SETUP,
	P6014_SCREEN_COUNT
};

/* Set the current screen. `entry` is the screen's own menu index where it has
 * one (starbase: TALK_COMMANDER/OUTFIT_STARSHIP/SHIPYARD/DEPART_BASE; outfit:
 * its OUTFIT_* state), or -1. Cheap enough to call every frame; it is a no-op
 * unless the harness is enabled (P6014_CONTROL=1). */
extern void p6014_control_screen (int screen, int entry);

/* Screen name used by the harness ("starbase", "comm", ...), for logs. */
extern const char *p6014_control_screen_name (int screen);

#define P6014_SCREEN(s)          p6014_control_screen ((s), -1)
#define P6014_SCREEN_ENTRY(s, e) p6014_control_screen ((s), (e))

#if defined(__cplusplus)
}
#endif

#endif /* P6014_CAMPAIGN */

#endif /* CAMPAIGN6014_SCREEN_H */
