#include "uqm-questmark.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>

#include "tzo.h"
#include "json_ez.h"
#include "uqm/comm.h"
#include "uqm/commglue.h"
#include "uqm/globdata.h"
#include "uqm/build.h"
#include "uqm/sis.h"
#include "uqm/starmap.h"
#include "uqm/clock.h"
#include "uqm/build.h"
#include "uqm/gameev.h"
#include "uqm/gamestr.h"
#include "uqm/lua/luastate.h"
#include "libs/math/random.h"

extern COUNT RoboTrack[NUM_ROBO_TRACKS];
#ifdef P6014_CAMPAIGN
#include "campaign6014/compat.h"
#endif
#include "options.h"
#include "libs/log.h"
#include "libs/uio.h"

static TzoVM *vm = NULL;

static const char *questmarkOverrides[NUM_CONVERSATIONS];

static void TzoIntro (void);

static void TzoIntro (void);

static COUNT
uninit_questmark (void)
{
    if (vm != NULL) {
        destroyTzoVM (vm);
        vm = NULL;
    }
    return 0;
}

static void
ResponseHandler (RESPONSE_REF R)
{
    log_add (log_Info, "QuestVM: ResponseHandler R=%d", (int) R);
    if (vm == NULL)
        return;

    _push (vm, *makeNumber ((double) R));
    run (vm);
    log_add (log_Info, "QuestVM: ResponseHandler done");
}

void
emit (TzoVM *vmPtr)
{
    Value v = _pop (vmPtr);
    char *text = asString (v);
    const char *clip = "p6014-voice.ogg";

    if (text == NULL)
        text = "";

    SpliceTrack ((UNICODE *) clip, (UNICODE *) text, NULL, NULL);
}

void
npcPhrase (TzoVM *vmPtr)
{
    Value textVal = _pop (vmPtr);
    Value clipVal = _pop (vmPtr);
    char *text = asString (textVal);
    char *clip = asString (clipVal);

    if (text == NULL)
        text = "";
    if (clip == NULL || clip[0] == '\0')
        clip = "p6014-voice.ogg";

    SpliceTrack ((UNICODE *) clip, (UNICODE *) text, NULL, NULL);
}

void
npcPhraseTs (TzoVM *vmPtr)
{
    Value tsVal = _pop (vmPtr);
    Value textVal = _pop (vmPtr);
    Value clipVal = _pop (vmPtr);
    char *text = asString (textVal);
    char *clip = asString (clipVal);
    char *ts = asString (tsVal);

    if (text == NULL)
        text = "";
    if (clip == NULL || clip[0] == '\0')
        clip = "p6014-voice.ogg";
    if (ts == NULL)
        ts = NULL;

    SpliceTrack ((UNICODE *) clip, (UNICODE *) text, (UNICODE *) ts, NULL);
}

void
response (TzoVM *vmPtr)
{
    Value pcVal = _pop (vmPtr);   /* number */
    Value labelVal = _pop (vmPtr); /* string */
    int pc = (int) pcVal.number_value;
    char *label = asString (labelVal);

    if (label == NULL)
        label = "";

    log_add (log_Info, "QuestVM: response pc=%d label='%s'", pc, label);
    DoResponsePhrase ((RESPONSE_REF) pc, &ResponseHandler, (UNICODE *) label);
}

void
getresponse (TzoVM *vmPtr)
{
    if (vmPtr != NULL)
        vmPtr->running = 0;
}

void
debugLog (TzoVM *vmPtr)
{
    Value v = _pop (vmPtr);
#ifdef P6014_CAMPAIGN
    if (v.type == String) {
        p6014_log ("QuestVM debug: %s", v.string_value != NULL ? v.string_value : "");
    } else {
        p6014_log ("QuestVM debug: %g", v.number_value);
    }
#else
    if (v.type == String) {
        log_add (log_Info, "QuestVM debug: %s", v.string_value != NULL ? v.string_value : "");
    } else {
        log_add (log_Info, "QuestVM debug: %g", v.number_value);
    }
#endif
}

void
exitQ (TzoVM *vmPtr)
{
    setSegue (Segue_peace);
    EndCommConversation ();
    GLOBAL (CurrentActivity) &= ~START_ENCOUNTER;
    vmPtr->running = 0;
    vmPtr->exited = 1;
}

void
getCaptainName (TzoVM *vmPtr)
{
    _push (vmPtr, *makeString (GLOBAL_SIS (CommanderName)));
}

void
getShipName (TzoVM *vmPtr)
{
    _push (vmPtr, *makeString (GLOBAL_SIS (ShipName)));
}

void
addEscortShips (TzoVM *vmPtr)
{
    Value countVal = _pop (vmPtr);
    Value raceVal = _pop (vmPtr);
    COUNT numShips = (COUNT) countVal.number_value;
    COUNT raceID = (COUNT) raceVal.number_value;
    COUNT added = AddEscortShips (raceID, numShips);

    _push (vmPtr, *makeNumber ((double) added));
}

void
setSegueQ (TzoVM *vmPtr)
{
    Value v = _pop (vmPtr);
    setSegue ((Segue) (int) v.number_value);
}

void
getSegueQ (TzoVM *vmPtr)
{
    _push (vmPtr, *makeNumber ((double) getSegue ()));
}

void
propGet (TzoVM *vmPtr)
{
    Value v = _pop (vmPtr);
    char *name = asString (v);
    DWORD val = 0;

    if (name != NULL)
        val = getGameStateUint (name);

    _push (vmPtr, *makeNumber ((double) val));
}

void
propSet (TzoVM *vmPtr)
{
    Value val = _pop (vmPtr);
    Value nameVal = _pop (vmPtr);
    char *name = asString (nameVal);

    if (name != NULL) {
        setGameStateUint (name, (DWORD) val.number_value);
    }
}

void
sisAddCrew (TzoVM *vmPtr)
{
    Value v = _pop (vmPtr);
    int delta = (int) v.number_value;
    COUNT oldCrew = GLOBAL_SIS (CrewEnlisted);

    DeltaSISGauges (delta, 0, 0);

    _push (vmPtr, *makeNumber ((double) (GLOBAL_SIS (CrewEnlisted) - oldCrew)));
}

void
sisAddFuel (TzoVM *vmPtr)
{
    Value v = _pop (vmPtr);
    int delta = (int) v.number_value;
    COUNT oldFuel = GLOBAL_SIS (FuelOnBoard);

    DeltaSISGauges (0, delta, 0);

    _push (vmPtr, *makeNumber ((double) (GLOBAL_SIS (FuelOnBoard) - oldFuel)));
}

void
sisAddLanders (TzoVM *vmPtr)
{
    Value v = _pop (vmPtr);
    int delta = (int) v.number_value;
    int oldCount = GLOBAL_SIS (NumLanders);
    int newCount = oldCount + delta;

    if (newCount < 0)
        newCount = 0;
    else if (newCount > MAX_LANDERS)
        newCount = MAX_LANDERS;

    if (newCount != oldCount) {
        GLOBAL_SIS (NumLanders) = newCount;
        DrawLanders ();
    }

    _push (vmPtr, *makeNumber ((double) (newCount - oldCount)));
}

void
sisAddResUnits (TzoVM *vmPtr)
{
    Value v = _pop (vmPtr);
    int delta = (int) v.number_value;
    COUNT oldRes = GLOBAL_SIS (ResUnits);

    DeltaSISGauges (0, 0, delta);

    _push (vmPtr, *makeNumber ((double) (GLOBAL_SIS (ResUnits) - oldRes)));
}

void
sisGetCrew (TzoVM *vmPtr)
{
    _push (vmPtr, *makeNumber ((double) GLOBAL_SIS (CrewEnlisted)));
}

void
sisGetFuel (TzoVM *vmPtr)
{
    _push (vmPtr, *makeNumber ((double) GLOBAL_SIS (FuelOnBoard)));
}

void
sisGetLanders (TzoVM *vmPtr)
{
    _push (vmPtr, *makeNumber ((double) GLOBAL_SIS (NumLanders)));
}

void
sisGetResUnits (TzoVM *vmPtr)
{
    _push (vmPtr, *makeNumber ((double) GLOBAL_SIS (ResUnits)));
}

void
sisTotalElementMass (TzoVM *vmPtr)
{
    _push (vmPtr, *makeNumber ((double) GLOBAL_SIS (TotalElementMass)));
}

void
syreenSellMinerals (TzoVM *vmPtr)
{
    COUNT i;
    COUNT total = 0;

    for (i = 0; i < NUM_ELEMENT_CATEGORIES; ++i) {
        COUNT amount = GLOBAL_SIS (ElementAmounts[i]);
        if (amount != 0) {
            total += amount * GLOBAL (ElementWorth[i]);
            GLOBAL_SIS (ElementAmounts[i]) = 0;
            GLOBAL_SIS (TotalElementMass) -= amount;
        }
    }

    DeltaSISGauges (0, 0, total);
    _push (vmPtr, *makeNumber ((double) total));
}

void
raceSetAllied (TzoVM *vmPtr)
{
    Value flagVal = _pop (vmPtr);
    Value raceVal = _pop (vmPtr);

    SetRaceAllied ((RACE_ID) (int) raceVal.number_value,
            flagVal.number_value != 0.0);
}

void
startSphereTrackingQ (TzoVM *vmPtr)
{
    Value raceVal = _pop (vmPtr);

    StartSphereTracking ((RACE_ID) (int) raceVal.number_value);
}

void
curStarIndex (TzoVM *vmPtr)
{
    COUNT idx = -1;

    if (CurStarDescPtr != NULL)
        idx = CurStarDescPtr->Index;

    _push (vmPtr, *makeNumber ((double) idx));
}

void
getPoint (TzoVM *vmPtr)
{
    Value plotVal = _pop (vmPtr);
    Value defaultVal = _pop (vmPtr);
    char *prime_text = asString (defaultVal);
    char *plot_name = asString (plotVal);

    if (prime_text == NULL)
        prime_text = "";
    if (plot_name == NULL)
        plot_name = "";

    if (!StarSeed) {
        _push (vmPtr, *makeString (strdup (prime_text)));
        return;
    }

    COUNT plot_id = PlotIdStrToIndex (plot_name);
    if (plot_id >= NUM_PLOTS) {
        _push (vmPtr, *makeString (strdup (prime_text)));
        return;
    }

    char dialog[256];
    snprintf (dialog, sizeof (dialog), "%05.1f : %05.1f",
            (float) plot_map[plot_id].star_pt.x / 10,
            (float) plot_map[plot_id].star_pt.y / 10);
    _push (vmPtr, *makeString (strdup (dialog)));

    RoboTrack[0] = ROBOT_DIGIT_0 + plot_map[plot_id].star_pt.x / 1000;
    RoboTrack[1] = ROBOT_DIGIT_0 + plot_map[plot_id].star_pt.x / 100 % 10;
    RoboTrack[2] = ROBOT_DIGIT_0 + plot_map[plot_id].star_pt.x / 10 % 10;
    RoboTrack[3] = ROBOT_POINT;
    RoboTrack[4] = ROBOT_DIGIT_0 + plot_map[plot_id].star_pt.x % 10;
    RoboTrack[5] = ROBOT_BY;
    RoboTrack[6] = ROBOT_DIGIT_0 + plot_map[plot_id].star_pt.y / 1000;
    RoboTrack[7] = ROBOT_DIGIT_0 + plot_map[plot_id].star_pt.y / 100 % 10;
    RoboTrack[8] = ROBOT_DIGIT_0 + plot_map[plot_id].star_pt.y / 10 % 10;
    RoboTrack[9] = ROBOT_POINT;
    RoboTrack[10] = ROBOT_DIGIT_0 + plot_map[plot_id].star_pt.y % 10;
}

void
getStarName (TzoVM *vmPtr)
{
    Value plotVal = _pop (vmPtr);
    Value defaultVal = _pop (vmPtr);
    char *prime_text = asString (defaultVal);
    char *plot_name = asString (plotVal);

    if (prime_text == NULL)
        prime_text = "";
    if (plot_name == NULL)
        plot_name = "";

    if (!StarSeed) {
        _push (vmPtr, *makeString (strdup (prime_text)));
        return;
    }

    COUNT plot_id = PlotIdStrToIndex (plot_name);
    if (plot_id >= NUM_PLOTS) {
        _push (vmPtr, *makeString (strdup (prime_text)));
        return;
    }

    char dialog[256];
    GetClusterName (plot_map[plot_id].star, dialog);

    /* Upper-case handling from CheckCase. */
    if (isupper ((unsigned char) prime_text[0]) &&
            isupper ((unsigned char) prime_text[1])) {
        for (size_t i = 0; dialog[i] != '\0'; i++)
            dialog[i] = (char) toupper ((unsigned char) dialog[i]);
    } else if (isupper ((unsigned char) prime_text[0]) &&
            islower ((unsigned char) dialog[0])) {
        dialog[0] = (char) toupper ((unsigned char) dialog[0]);
    }

    _push (vmPtr, *makeString (strdup (dialog)));

    if (plot_map[plot_id].star->Prefix > 0) {
        RoboTrack[0] = ROBOT_PREFIX_0 + plot_map[plot_id].star->Prefix;
        RoboTrack[1] = ROBOT_POSTFIX_0 + plot_map[plot_id].star->Postfix;
    } else {
        RoboTrack[0] = ROBOT_POSTFIX_0 + plot_map[plot_id].star->Postfix;
    }
}

void
getConstellation (TzoVM *vmPtr)
{
    Value plotVal = _pop (vmPtr);
    Value defaultVal = _pop (vmPtr);
    char *prime_text = asString (defaultVal);
    char *plot_name = asString (plotVal);

    if (prime_text == NULL)
        prime_text = "";
    if (plot_name == NULL)
        plot_name = "";

    if (!StarSeed) {
        _push (vmPtr, *makeString (strdup (prime_text)));
        return;
    }

    COUNT plot_id = PlotIdStrToIndex (plot_name);
    if (plot_id >= NUM_PLOTS) {
        _push (vmPtr, *makeString (strdup (prime_text)));
        return;
    }

    STAR_DESC *SDPtr = FindNearestConstellation (star_array,
            plot_map[plot_id].star_pt);
    char dialog[256];
    snprintf (dialog, sizeof (dialog), "%s",
            GAME_STRING (SDPtr->Postfix));

    if (isupper ((unsigned char) prime_text[0]) &&
            isupper ((unsigned char) prime_text[1])) {
        for (size_t i = 0; dialog[i] != '\0'; i++)
            dialog[i] = (char) toupper ((unsigned char) dialog[i]);
    } else if (isupper ((unsigned char) prime_text[0]) &&
            islower ((unsigned char) dialog[0])) {
        dialog[0] = (char) toupper ((unsigned char) dialog[0]);
    }

    _push (vmPtr, *makeString (strdup (dialog)));
    RoboTrack[0] = ROBOT_POSTFIX_0 + SDPtr->Postfix;
}

void
getColor (TzoVM *vmPtr)
{
    Value plotVal = _pop (vmPtr);
    Value defaultVal = _pop (vmPtr);
    char *prime_text = asString (defaultVal);
    char *plot_name = asString (plotVal);

    if (prime_text == NULL)
        prime_text = "";
    if (plot_name == NULL)
        plot_name = "";

    if (!StarSeed) {
        _push (vmPtr, *makeString (strdup (prime_text)));
        return;
    }

    COUNT plot_id = PlotIdStrToIndex (plot_name);
    if (plot_id >= NUM_PLOTS) {
        _push (vmPtr, *makeString (strdup (prime_text)));
        return;
    }

    char dialog[256];
    switch (STAR_COLOR (plot_map[plot_id].star->Type)) {
        case RED_BODY:
            snprintf (dialog, sizeof (dialog), "%s", "red");
            RoboTrack[0] = (plot_id == ILWRATH_DEFINED) ?
                    ILWRATH_COLOR_RED : ROBOT_COLOR_RED;
            break;
        case ORANGE_BODY:
            snprintf (dialog, sizeof (dialog), "%s", "orange");
            RoboTrack[0] = (plot_id == ILWRATH_DEFINED) ?
                    ILWRATH_COLOR_ORANGE : ROBOT_COLOR_ORANGE;
            break;
        case YELLOW_BODY:
            snprintf (dialog, sizeof (dialog), "%s", "yellow");
            RoboTrack[0] = (plot_id == ILWRATH_DEFINED) ?
                    ILWRATH_COLOR_YELLOW : ROBOT_COLOR_YELLOW;
            break;
        case GREEN_BODY:
            snprintf (dialog, sizeof (dialog), "%s", "green");
            RoboTrack[0] = (plot_id == ILWRATH_DEFINED) ?
                    ILWRATH_COLOR_GREEN : ROBOT_COLOR_GREEN;
            break;
        case BLUE_BODY:
            snprintf (dialog, sizeof (dialog), "%s", "blue");
            RoboTrack[0] = (plot_id == ILWRATH_DEFINED) ?
                    ILWRATH_COLOR_BLUE : ROBOT_COLOR_BLUE;
            break;
        case WHITE_BODY:
            snprintf (dialog, sizeof (dialog), "%s", "white");
            RoboTrack[0] = (plot_id == ILWRATH_DEFINED) ?
                    ILWRATH_COLOR_WHITE : ROBOT_COLOR_WHITE;
            break;
        default:
            snprintf (dialog, sizeof (dialog), "%s", "unknown");
            RoboTrack[0] = ROBOT_NULL_PHRASE;
            break;
    }

    if (isupper ((unsigned char) prime_text[0]) &&
            isupper ((unsigned char) prime_text[1])) {
        for (size_t i = 0; dialog[i] != '\0'; i++)
            dialog[i] = (char) toupper ((unsigned char) dialog[i]);
    } else if (isupper ((unsigned char) prime_text[0]) &&
            islower ((unsigned char) dialog[0])) {
        dialog[0] = (char) toupper ((unsigned char) dialog[0]);
    }

    _push (vmPtr, *makeString (strdup (dialog)));
}

void
swapIfSeeded (TzoVM *vmPtr)
{
    Value seedVal = _pop (vmPtr);
    Value primeVal = _pop (vmPtr);
    char *prime_text = asString (primeVal);
    char *seed_text = asString (seedVal);

    if (prime_text == NULL)
        prime_text = "";
    if (seed_text == NULL)
        seed_text = "";

    if (!StarSeed) {
        _push (vmPtr, *makeString (strdup (prime_text)));
        return;
    }

    _push (vmPtr, *makeString (strdup (seed_text)));
    RoboTrack[0] = (COUNT) ~0;
}

void
removeIfSeeded (TzoVM *vmPtr)
{
    Value primeVal = _pop (vmPtr);
    char *prime_text = asString (primeVal);

    if (prime_text == NULL)
        prime_text = "";

    if (!StarSeed) {
        _push (vmPtr, *makeString (strdup (prime_text)));
        return;
    }

    _push (vmPtr, *makeString (strdup ("")));
}

void
setCustomBaseline (TzoVM *vmPtr)
{
    Value alignVal = _pop (vmPtr);
    Value yVal = _pop (vmPtr);
    Value xVal = _pop (vmPtr);
    Value lineVal = _pop (vmPtr);
    char *alignStr = asString (alignVal);

    COUNT lineNumber = (COUNT) lineVal.number_value;
    COORD baselineX = (COORD) xVal.number_value;
    COORD baselineY = (COORD) yVal.number_value;
    int alignment = ALIGN_LEFT;

    if (alignStr != NULL) {
        if (strcmp (alignStr, "ALIGN_CENTER") == 0)
            alignment = ALIGN_CENTER;
        else if (strcmp (alignStr, "ALIGN_RIGHT") == 0)
            alignment = ALIGN_RIGHT;
    }

    SetCustomBaseLine (lineNumber, (POINT) { baselineX, baselineY },
            alignment);

    _push (vmPtr, *makeString (strdup ("")));
}

void
isInOuttakes (TzoVM *vmPtr)
{
    BOOLEAN result = (LOBYTE (GLOBAL (CurrentActivity)) == WON_LAST_BATTLE);
    _push (vmPtr, *makeNumber (result ? 1.0 : 0.0));
}

void
npcNumber (TzoVM *vmPtr)
{
    Value fmtVal = _pop (vmPtr);
    Value numVal = _pop (vmPtr);
    char *fmt = asString (fmtVal);
    int number = (int) numVal.number_value;

    if (fmt == NULL)
        fmt = "";

    NPCNumber (number, fmt);
    _push (vmPtr, *makeNumber (0.0));
}

void
freeEscortSlots (TzoVM *vmPtr)
{
    _push (vmPtr, *makeNumber ((double) GetFreeEscortSlots ()));
}

void
clockGetYearOffset (TzoVM *vmPtr)
{
    _push (vmPtr, *makeNumber ((double) (GLOBAL (GameClock.year_index) - START_YEAR)));
}

void
clockGetMonth (TzoVM *vmPtr)
{
    _push (vmPtr, *makeNumber ((double) GLOBAL (GameClock.month_index)));
}

void
clockGetDay (TzoVM *vmPtr)
{
    _push (vmPtr, *makeNumber ((double) GLOBAL (GameClock.day_index)));
}

void
registerQuestmarkConversation (CONVERSATION conv, const char *bytecodeFile)
{
    if (conv >= 0 && conv < NUM_CONVERSATIONS)
        questmarkOverrides[conv] = bytecodeFile;
}

void
unregisterQuestmarkConversation (CONVERSATION conv)
{
    if (conv >= 0 && conv < NUM_CONVERSATIONS)
        questmarkOverrides[conv] = NULL;
}

const char *
questmarkConversationBytecode (CONVERSATION conv)
{
    if (conv >= 0 && conv < NUM_CONVERSATIONS)
        return questmarkOverrides[conv];
    return NULL;
}

LOCDATA *
init_questmark_comm (const char *bytecodeFile)
{
    LOCDATA *base;

#ifdef P6014_CAMPAIGN
    base = p6014_init_starbase_comm ();
#else
    base = init_starbase_comm ();
#endif

    return replaceWithQuestMarkConversation (base, bytecodeFile);
}

void
eventAddAbsolute (TzoVM *vmPtr)
{
    Value idVal = _pop (vmPtr);
    Value dayVal = _pop (vmPtr);
    Value monthVal = _pop (vmPtr);
    Value yearVal = _pop (vmPtr);
    char *eventId = asString (idVal);
    int eventNum;

    if (eventId == NULL) {
        _push (vmPtr, *makeNumber (-1.0));
        return;
    }

    eventNum = eventIdStrToNum (eventId);
    if (eventNum < 0) {
        _push (vmPtr, *makeNumber (-1.0));
        return;
    }

    {
        HEVENT event = AddEvent (ABSOLUTE_EVENT, (COUNT) monthVal.number_value,
                (COUNT) dayVal.number_value, (COUNT) yearVal.number_value,
                (BYTE) eventNum);
        _push (vmPtr, *makeNumber (event == NULL ? -1.0 : 0.0));
    }
}

void
eventAddRelative (TzoVM *vmPtr)
{
    Value idVal = _pop (vmPtr);
    Value daysVal = _pop (vmPtr);
    Value monthsVal = _pop (vmPtr);
    Value yearsVal = _pop (vmPtr);
    char *eventId = asString (idVal);
    int eventNum;

    if (eventId == NULL) {
        _push (vmPtr, *makeNumber (-1.0));
        return;
    }

    eventNum = eventIdStrToNum (eventId);
    log_add (log_Info,"QuestVM: event '%s' -> num %d", eventId, eventNum);
    if (eventNum < 0) {
        _push (vmPtr, *makeNumber (-1.0));
        return;
    }

    {
        HEVENT event = AddEvent (RELATIVE_EVENT, (COUNT) monthsVal.number_value,
                (COUNT) daysVal.number_value, (COUNT) yearsVal.number_value,
                (BYTE) eventNum);
        _push (vmPtr, *makeNumber (event == NULL ? -1.0 : 0.0));
    }
}

static struct json_value_s *
loadQuestFileGetJSON (const char *fileName)
{
    uio_Stream *in = NULL;
    char *buf = NULL;
    long size;
    struct json_value_s *root = NULL;

    in = uio_fopen (contentDir, fileName, "rt");
    if (in == NULL) {
        log_add (log_Error, "QuestVM: unable to open bytecode file '%s'.",
                fileName);
        return NULL;
    }

    if (uio_fseek (in, 0, SEEK_END) != 0) {
        uio_fclose (in);
        return NULL;
    }
    size = uio_ftell (in);
    if (size < 0) {
        uio_fclose (in);
        return NULL;
    }
    if (uio_fseek (in, 0, SEEK_SET) != 0) {
        uio_fclose (in);
        return NULL;
    }

    buf = malloc (size + 1);
    if (buf == NULL) {
        uio_fclose (in);
        return NULL;
    }

    if (uio_fread (buf, 1, size, in) != (size_t) size) {
        log_add (log_Error, "QuestVM: read error for '%s'.", fileName);
        free (buf);
        uio_fclose (in);
        return NULL;
    }
    buf[size] = '\0';
    uio_fclose (in);

    root = json_parse (buf, (size_t) size);
    free (buf);

    if (root == NULL) {
        log_add (log_Error, "QuestVM: JSON parse failed for '%s'.", fileName);
    }

    return root;
}

LOCDATA *
replaceWithQuestMarkConversation (LOCDATA *retval, const char *bytecodeFile)
{
    log_add (log_Info, "QuestVM: replaceWithQuestMarkConversation called with '%s'.",
            bytecodeFile);
    struct json_value_s *root;
    struct json_object_s *rootObj;
    struct json_array_s *program;
    struct json_object_s *labels;

    if (retval == NULL)
        return NULL;

    vm = createTzoVM ();
    initRuntime (vm);

    registerForeignFunction (vm, "emit", (void *) emit);
    registerForeignFunction (vm, "exit", (void *) exitQ);
    registerForeignFunction (vm, "debugLog", (void *) debugLog);
    registerForeignFunction (vm, "npcPhrase", (void *) npcPhrase);
    registerForeignFunction (vm, "npcPhraseTs", (void *) npcPhraseTs);
    registerForeignFunction (vm, "response", (void *) response);
    registerForeignFunction (vm, "getResponse", (void *) getresponse);
    registerForeignFunction (vm, "getCaptainName", (void *) getCaptainName);
    registerForeignFunction (vm, "getShipName", (void *) getShipName);
    registerForeignFunction (vm, "addEscortShips", (void *) addEscortShips);
    registerForeignFunction (vm, "setSegue", (void *) setSegueQ);
    registerForeignFunction (vm, "getSegue", (void *) getSegueQ);
    registerForeignFunction (vm, "propGet", (void *) propGet);
    registerForeignFunction (vm, "propSet", (void *) propSet);
    registerForeignFunction (vm, "sisAddCrew", (void *) sisAddCrew);
    registerForeignFunction (vm, "sisAddFuel", (void *) sisAddFuel);
    registerForeignFunction (vm, "sisAddLanders", (void *) sisAddLanders);
    registerForeignFunction (vm, "sisAddResUnits", (void *) sisAddResUnits);
    registerForeignFunction (vm, "sisGetCrew", (void *) sisGetCrew);
    registerForeignFunction (vm, "sisGetFuel", (void *) sisGetFuel);
    registerForeignFunction (vm, "sisGetLanders", (void *) sisGetLanders);
    registerForeignFunction (vm, "sisGetResUnits", (void *) sisGetResUnits);
    registerForeignFunction (vm, "sisTotalElementMass", (void *) sisTotalElementMass);
    registerForeignFunction (vm, "syreenSellMinerals", (void *) syreenSellMinerals);
    registerForeignFunction (vm, "raceSetAllied", (void *) raceSetAllied);
    registerForeignFunction (vm, "startSphereTracking", (void *) startSphereTrackingQ);
    registerForeignFunction (vm, "getPoint", (void *) getPoint);
    registerForeignFunction (vm, "getStarName", (void *) getStarName);
    registerForeignFunction (vm, "getConstellation", (void *) getConstellation);
    registerForeignFunction (vm, "getColor", (void *) getColor);
    registerForeignFunction (vm, "swapIfSeeded", (void *) swapIfSeeded);
    registerForeignFunction (vm, "removeIfSeeded", (void *) removeIfSeeded);
    registerForeignFunction (vm, "setCustomBaseline", (void *) setCustomBaseline);
    registerForeignFunction (vm, "isInOuttakes", (void *) isInOuttakes);
    registerForeignFunction (vm, "npcNumber", (void *) npcNumber);
    registerForeignFunction (vm, "freeEscortSlots", (void *) freeEscortSlots);
    registerForeignFunction (vm, "clockGetYearOffset", (void *) clockGetYearOffset);
    registerForeignFunction (vm, "clockGetMonth", (void *) clockGetMonth);
    registerForeignFunction (vm, "clockGetDay", (void *) clockGetDay);
    registerForeignFunction (vm, "curStarIndex", (void *) curStarIndex);
    registerForeignFunction (vm, "eventAddAbsolute", (void *) eventAddAbsolute);
    registerForeignFunction (vm, "eventAddRelative", (void *) eventAddRelative);

    root = loadQuestFileGetJSON (bytecodeFile);
    if (root == NULL) {
        log_add (log_Error, "QuestVM: could not load '%s'; conversation will "
                "not run.", bytecodeFile);
        return retval;
    }
    log_add (log_Info, "QuestVM: loaded bytecode from '%s'.", bytecodeFile);
    log_add (log_Info, "QuestVM: init_encounter_func=%p TzoIntro=%p.",
            (void *) retval->init_encounter_func, (void *) TzoIntro);

    rootObj = json_value_as_object (root);
    program = get_object_key_as_array (rootObj, "programList");
    labels = get_object_key_as_object (rootObj, "labelMap");

    if (labels != NULL)
        initLabelMapFromJSONObject (vm, labels);
    if (program != NULL)
        initProgramListFromJSONArray (vm, program);

    retval->init_encounter_func = TzoIntro;

    log_add (log_Info, "QuestVM: after assign init_encounter_func=%p.",
            (void *) retval->init_encounter_func);
    log_add (log_Info, "QuestVM: program[0].type=%d ptr=%p; program[18].ptr=%p",
            (int) vm->program[0].type,
            (void *) vm->program[0].function_pointer,
            (void *) vm->program[18].function_pointer);

    retval->uninit_encounter_func = uninit_questmark;

    return retval;
}

static void
TzoIntro (void)
{
#ifdef P6014_CAMPAIGN
    p6014_log ("QuestVM: TzoIntro start, vm=%p", (void *) vm);
#endif
    if (vm == NULL)
        return;

#ifdef P6014_CAMPAIGN
    p6014_log ("QuestVM: TzoIntro starting, programSize=%d.", vm->programSize);
#endif
    run (vm);
#ifdef P6014_CAMPAIGN
    p6014_log ("QuestVM: TzoIntro finished, ppc=%d.", vm->ppc);
#endif
}