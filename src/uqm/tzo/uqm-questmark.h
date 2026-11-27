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

LOCDATA *init_questmark_comm (const char *bytecodeFile);

#endif