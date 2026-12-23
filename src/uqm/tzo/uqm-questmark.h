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

LOCDATA *init_questmark_comm (const char *bytecodeFile);

#endif