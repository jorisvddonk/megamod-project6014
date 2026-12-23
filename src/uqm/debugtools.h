/*
 * P6014 debug tools overlay.
 *
 * Open with the unbound F12 key (menu action "debugtools").  New tools are
 * added with DebugTools_RegisterTool(); the overlay captures/restores the
 * current screen so tools can be opened from any DoInput-driven screen.
 */

#ifndef UQM_DEBUGTOOLS_H_
#define UQM_DEBUGTOOLS_H_

#include "libs/compiler.h"

#if defined(__cplusplus)
extern "C" {
#endif

typedef void (*DebugToolFn) (void);

/* Optional tool registration; built-ins are registered by DebugTools_Init(). */
void DebugTools_Init (void);
void DebugTools_RegisterTool (const char *id, const char *label,
		const char *description, DebugToolFn run);

/* True while any debug-tools modal page (or debug conversation) is open. */
BOOLEAN DebugTools_IsActive (void);

/* Run the main debug tools menu (modal; returns when the menu is closed). */
void DebugTools_Open (void);

/* In-memory action/signal trace (shown by the Action Trace tool). */
void DebugTools_TraceLog (const char *fmt, ...)
#if defined(__GNUC__)
		__attribute__ ((format (printf, 1, 2)))
#endif
		;
void DebugTools_TraceClear (void);

#if defined(__cplusplus)
}
#endif

#endif /* UQM_DEBUGTOOLS_H_ */
