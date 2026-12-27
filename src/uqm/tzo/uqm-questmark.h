#ifndef UQM_TZO_UQM_QUESTMARK_H_
#define UQM_TZO_UQM_QUESTMARK_H_

#include "tzo.h"
#include "uqm/commglue.h"

void emit (TzoVM *vm);
void getresponse (TzoVM *vm);
void response (TzoVM *vm);

LOCDATA *replaceWithQuestMarkConversation (LOCDATA *retval, const char *bytecodeFile);

void registerQuestmarkConversation (CONVERSATION conv, const char *bytecodeFile);
void unregisterQuestmarkConversation (CONVERSATION conv);
const char *questmarkConversationBytecode (CONVERSATION conv);

/* Conversation Pack (questmark-convpack) action hook.  The compiled pack
 * carries an action id and parameters; the host maps those ids to engine
 * commands.  World-action flag effects are applied by QuestVM before this
 * callback runs. */
typedef void (*QuestmarkActionHandler) (const char *action,
		const char *actionId, int paramCount,
		const char *const *paramNames, const Value *paramValues);
void questmarkSetActionHandler (QuestmarkActionHandler handler);

/* Debug conversation session used by the debug-tools convpack shell.  The
 * script runs in the debug shell rather than the comm pipeline; sandbox mode
 * reads engine state into the VM context but never writes back or performs
 * live engine side effects. */
BOOLEAN questmarkDebugBegin (const char *bytecodeFile, const char *label,
		BOOLEAN sandbox);
void questmarkDebugRun (void);
BOOLEAN questmarkDebugIsActive (void);
BOOLEAN questmarkDebugEnded (void);
BOOLEAN questmarkDebugPaused (void);
int questmarkDebugMenuCount (void);
const char *questmarkDebugMenuLabel (int index);
void questmarkDebugSelect (int index);
int questmarkDebugPageCount (void);
const char *questmarkDebugPage (int index);
const char *questmarkDebugLabel (void);
const char *questmarkDebugError (void);
void questmarkDebugSetError (const char *message);
void questmarkDebugEnd (void);
BOOLEAN questmarkDebugSandbox (void);
/* Snapshot/diff of the Tzo context captured across a debug conversation. */
BOOLEAN questmarkDebugContextDiffReady (void);
int questmarkDebugContextDiffCount (void);
const char *questmarkDebugContextDiffLine (int index);

LOCDATA *init_questmark_comm (const char *bytecodeFile);

/* Apply the comm presentation (shell, font, text layout) that was staged when
 * the given subtitle page was emitted. Safe to call with NULL. */
BOOLEAN questmarkApplyPagePresentation (const void *data);

/* Real conversation-player playback for the debug-tools convpack menu.
 * Wraps a compiled script in the same starbase LOCDATA shell used by
 * content overrides and returns it ready for the comm pipeline; sandbox
 * mode reads engine state but skips write-back and engine action hooks. */
LOCDATA *init_questmark_debug_conversation (const char *bytecodeFile,
		BOOLEAN sandbox);

#endif