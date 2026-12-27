#include "uqm-questmark.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <stdarg.h>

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
#include "uqm/save.h"
#include "uqm/setup.h"
#include "uqm/debugtools.h"
#include "uqm/nameref.h"
#include "uqm/lua/luastate.h"
#include "uqm/settings.h"
#include "libs/math/random.h"
#include "libs/unicode.h"
#include "libs/file.h"
#include "libs/sndlib.h"
#include "libs/sound/trackplayer.h"

extern COUNT RoboTrack[NUM_ROBO_TRACKS];
#ifdef P6014_CAMPAIGN
#include "campaign6014/compat.h"
#endif
#include "options.h"
#include "libs/log.h"
#include "libs/uio.h"

static TzoVM *vm = NULL;

/* QuestVM Conversation Pack (questmark-convpack) host state.  The parsed
 * JSON is kept alive for the encounter so convpack signals can read the
 * pack metadata (flag kinds, world actions, places). */
static struct json_value_s *quest_root = NULL;
static struct json_object_s *quest_convpack = NULL;
static char quest_pack_prefix[256] = "";
static int quest_ending_segue_override = -1;
static BOOLEAN quest_line_voice_owns_emit = FALSE;
static MUSIC_REF quest_pack_music = NULL;

/* Debug convpack session state. */
static BOOLEAN quest_sandbox_mode = FALSE;
static BOOLEAN quest_loaded_computer_tokens = FALSE;
static BOOLEAN quest_debug_active = FALSE;
static BOOLEAN quest_debug_ended = FALSE;
static BOOLEAN quest_debug_paused = FALSE;
static char quest_debug_label[256] = "";
static char quest_debug_error[512] = "";
static char **quest_debug_pages = NULL;
static int quest_debug_page_count = 0;
static int quest_debug_page_cap = 0;
static char **quest_debug_response_labels = NULL;
static int *quest_debug_response_pcs = NULL;
typedef struct {
    char *key;
    char *value;
} QuestCtxSnapEntry;
static QuestCtxSnapEntry *quest_snap_start = NULL;
static int quest_snap_start_count = 0;
static BOOLEAN quest_snap_active = FALSE;
static char **quest_ctx_diff_lines = NULL;
static int quest_ctx_diff_count = 0;
static int quest_ctx_diff_cap = 0;
static BOOLEAN quest_ctx_diff_ready = FALSE;
static int quest_debug_response_count = 0;
static int quest_debug_response_cap = 0;

static void
quest_trace (const char *fmt, ...)
{
    char buf[512];
    va_list ap;

    va_start (ap, fmt);
    vsnprintf (buf, sizeof (buf), fmt, ap);
    va_end (ap);
    DebugTools_TraceLog ("%s", buf);
}

static void
quest_report_vm_error (TzoVM *vmPtr)
{
    const char *message;

    if (vmPtr == NULL || !vmPtr->failed)
        return;
    message = vmPtr->error[0] != '\0' ? vmPtr->error : "unknown VM error";
    quest_trace ("VM error: %s", message);
#ifdef P6014_CAMPAIGN
    p6014_log ("QuestVM: VM error: %s", message);
#else
    log_add (log_Error, "QuestVM: VM error: %s", message);
#endif
}

/* Tzo strings keep backslash escapes literally (Questmark writes line breaks
 * as \\n inside double-quoted strings).  Decode them for UQM subtitles and
 * markdown escapes that came through from the source documents. */
static char *
quest_unescape_text (const char *src)
{
    char *out;
    size_t i, o, len;

    if (src == NULL)
        return NULL;
    len = strlen (src);
    out = malloc (len + 1);
    if (out == NULL)
        return NULL;
    for (i = 0, o = 0; i < len; i++) {
        if (src[i] == '\\' && i + 1 < len) {
            char c = src[i + 1];
            switch (c) {
            case 'n': out[o++] = '\n'; i++; break;
            case 'r': out[o++] = '\r'; i++; break;
            case 't': out[o++] = '\t'; i++; break;
            case '"': out[o++] = '"'; i++; break;
            case '\\': out[o++] = '\\'; i++; break;
            case '_': out[o++] = '_'; i++; break;
            case '*': out[o++] = '*'; i++; break;
            case '`': out[o++] = '`'; i++; break;
            default: out[o++] = src[i]; break;
            }
        } else {
#ifndef P6014_CAMPAIGN
            /* The classic comm has no computer-font token handling. */
            if (src[i] == '$')
                continue;
#endif
            out[o++] = src[i];
        }
    }
    out[o] = '\0';
    return out;
}

static const char *questmarkOverrides[NUM_CONVERSATIONS];

static void TzoIntro (void);
static BOOLEAN quest_load_vm (const char *bytecodeFile,
		BOOLEAN debugHandlers, BOOLEAN *ownsMusic);
static void quest_signal_set_speaker (TzoVM *vmPtr);
static void quest_signal_set_text_layout (TzoVM *vmPtr);
static void quest_signal_set_font (TzoVM *vmPtr);
static void quest_signal_require_flag (TzoVM *vmPtr);
static void quest_signal_require_action (TzoVM *vmPtr);
static void quest_signal_change_sphere (TzoVM *vmPtr);
static BOOLEAN quest_state_read_value (TzoVM *vmPtr, const char *name,
        Value *out, char *buf, size_t bufSize);
static void quest_state_write_value (TzoVM *vmPtr, const char *name,
        const Value *value);
static void quest_state_default_value (const char *name, Value *out);
static void quest_state_write_string (TzoVM *vmPtr, const char *name,
        const char *value);
static void quest_state_write_number (TzoVM *vmPtr, const char *name,
        double value);
static void quest_engine_update_place_flags (TzoVM *vmPtr);
static void quest_engine_compute_place_flags (char *era, size_t eraSize,
        char *map, size_t mapSize, char *place, size_t placeSize);
static void flagGet (TzoVM *vmPtr);
static void flagSet (TzoVM *vmPtr);
static void flagHas (TzoVM *vmPtr);
static void flagDel (TzoVM *vmPtr);
static char quest_active_speaker[128] = "";
static char quest_active_font[128] = "";

/* Per-page comm presentation. Tzo signals stage the settings here; every
 * page queued by emit/_npcPhrase snapshots the staged state and carries it
 * on the subtitle chunk, so the comm screen applies it when that page is
 * shown (the VM runs ahead of playback). */
typedef struct {
    BOOLEAN has_shell;
    char speaker[128];
    char race[128];
    LOCDATA shell;
    BOOLEAN has_font;
    char font[128];
    BOOLEAN has_layout;
    double layout_x, layout_y, layout_w;
    TEXT_ALIGN layout_h;
    TEXT_VALIGN layout_v;
} QuestPagePresentation;

static QuestPagePresentation quest_pending_presentation;
static char quest_applied_shell[128] = "";
static QuestPagePresentation **quest_page_presentations = NULL;
static int quest_page_presentation_count = 0;
static int quest_page_presentation_cap = 0;

static void
quest_page_presentations_reset (void)
{
    int i;

    for (i = 0; i < quest_page_presentation_count; i++)
        free (quest_page_presentations[i]);
    free (quest_page_presentations);
    quest_page_presentations = NULL;
    quest_page_presentation_count = 0;
    quest_page_presentation_cap = 0;
    memset (&quest_pending_presentation, 0,
            sizeof quest_pending_presentation);
    quest_applied_shell[0] = '\0';
}

static QuestPagePresentation *
quest_page_presentation_snapshot (void)
{
    QuestPagePresentation *p;

    if (!quest_pending_presentation.has_shell
            && !quest_pending_presentation.has_font
            && !quest_pending_presentation.has_layout)
        return NULL;
    p = malloc (sizeof (*p));
    if (p == NULL)
        return NULL;
    *p = quest_pending_presentation;
    if (quest_page_presentation_count == quest_page_presentation_cap) {
        int newCap = quest_page_presentation_cap
                ? quest_page_presentation_cap * 2 : 16;
        QuestPagePresentation **newList = realloc (quest_page_presentations,
                (size_t) newCap * sizeof (*newList));
        if (newList == NULL) {
            free (p);
            return NULL;
        }
        quest_page_presentations = newList;
        quest_page_presentation_cap = newCap;
    }
    quest_page_presentations[quest_page_presentation_count++] = p;
    return p;
}

static void
quest_ctx_snap_free (QuestCtxSnapEntry *entries, int count)
{
    int i;
    for (i = 0; i < count; i++) {
        free (entries[i].key);
        free (entries[i].value);
    }
    free (entries);
}

static void
quest_ctx_diff_clear (void)
{
    int i;
    for (i = 0; i < quest_ctx_diff_count; i++)
        free (quest_ctx_diff_lines[i]);
    free (quest_ctx_diff_lines);
    quest_ctx_diff_lines = NULL;
    quest_ctx_diff_count = 0;
    quest_ctx_diff_cap = 0;
    quest_ctx_diff_ready = FALSE;
}

static void
quest_ctx_diff_add (const char *line)
{
    if (quest_ctx_diff_count == quest_ctx_diff_cap) {
        int newCap = quest_ctx_diff_cap ? quest_ctx_diff_cap * 2 : 16;
        quest_ctx_diff_lines = realloc (quest_ctx_diff_lines,
                (size_t) newCap * sizeof (*quest_ctx_diff_lines));
        quest_ctx_diff_cap = newCap;
    }
    quest_ctx_diff_lines[quest_ctx_diff_count++] = strdup (line);
}

static char *
quest_ctx_format_value (const Value *v)
{
    char buf[512];
    char *out;
    size_t i, j = 0;

    if (v == NULL) {
        return strdup ("<unset>");
    }
    if (v->type == String) {
        const char *s = v->string_value != NULL ? v->string_value : "";
        size_t len = strlen (s);
        out = malloc (len * 2 + 3);
        if (out == NULL)
            return NULL;
        out[j++] = '"';
        for (i = 0; i < len; i++) {
            if (s[i] == '\n') {
                out[j++] = '\\';
                out[j++] = 'n';
            } else if (s[i] == '\r') {
                out[j++] = '\\';
                out[j++] = 'r';
            } else if (s[i] == '\t') {
                out[j++] = '\\';
                out[j++] = 't';
            } else {
                out[j++] = s[i];
            }
        }
        out[j++] = '"';
        out[j] = '\0';
        return out;
    }
    {
        double f = v->number_value;
        if (f == (double) (long) f && fabs (f) < 1.0e15)
            snprintf (buf, sizeof (buf), "%ld", (long) f);
        else
            snprintf (buf, sizeof (buf), "%g", f);
    }
    return strdup (buf);
}

typedef struct {
    QuestCtxSnapEntry *items;
    int count;
    int cap;
} QuestCtxCollect;

static int
quest_ctx_collect_cb (void *context,
        struct hashmap_element_s *const e)
{
    QuestCtxCollect *collect = (QuestCtxCollect *) context;
    Value *v = (Value *) e->data;

    if (collect->count == collect->cap) {
        int newCap = collect->cap ? collect->cap * 2 : 32;
        collect->items = realloc (collect->items,
                (size_t) newCap * sizeof (*collect->items));
        collect->cap = newCap;
    }
    collect->items[collect->count].key = malloc ((size_t) e->key_len + 1);
    memcpy (collect->items[collect->count].key, e->key, e->key_len);
    collect->items[collect->count].key[e->key_len] = '\0';
    collect->items[collect->count].value = quest_ctx_format_value (v);
    collect->count++;
    return 0;
}

static int
quest_ctx_snap_cmp (const void *a, const void *b)
{
    const QuestCtxSnapEntry *ea = (const QuestCtxSnapEntry *) a;
    const QuestCtxSnapEntry *eb = (const QuestCtxSnapEntry *) b;
    return strcmp (ea->key, eb->key);
}

static void
quest_ctx_collect (QuestCtxCollect *collect)
{
    memset (collect, 0, sizeof (*collect));
    if (vm == NULL)
        return;
    hashmap_iterate_pairs (&vm->context, quest_ctx_collect_cb, collect);
    if (collect->count > 1)
        qsort (collect->items, (size_t) collect->count,
                sizeof (*collect->items), quest_ctx_snap_cmp);
}

static void
quest_debug_context_reset (void)
{
    quest_ctx_snap_free (quest_snap_start, quest_snap_start_count);
    quest_snap_start = NULL;
    quest_snap_start_count = 0;
    quest_snap_active = FALSE;
    quest_ctx_diff_clear ();
}

static void
quest_debug_context_snapshot_start (void)
{
    QuestCtxCollect collect;

    quest_ctx_snap_free (quest_snap_start, quest_snap_start_count);
    quest_snap_start = NULL;
    quest_snap_start_count = 0;
    quest_ctx_diff_clear ();
    quest_ctx_collect (&collect);
    quest_snap_start = collect.items;
    quest_snap_start_count = collect.count;
    quest_snap_active = TRUE;
}

static void
quest_debug_context_diff_compute (void)
{
    QuestCtxCollect end;
    int i = 0, j = 0;

    quest_ctx_collect (&end);
    while (i < quest_snap_start_count || j < end.count) {
        int cmp;
        if (i >= quest_snap_start_count)
            cmp = 1;
        else if (j >= end.count)
            cmp = -1;
        else
            cmp = strcmp (quest_snap_start[i].key, end.items[j].key);
        if (cmp < 0) {
            char line[1024];
            snprintf (line, sizeof (line), "- %s = %s",
                    quest_snap_start[i].key, quest_snap_start[i].value);
            quest_ctx_diff_add (line);
            i++;
        } else if (cmp > 0) {
            char line[1024];
            snprintf (line, sizeof (line), "+ %s = %s",
                    end.items[j].key, end.items[j].value);
            quest_ctx_diff_add (line);
            j++;
        } else {
            if (strcmp (quest_snap_start[i].value,
                    end.items[j].value) != 0) {
                char line[1024];
                snprintf (line, sizeof (line), "~ %s: %s -> %s",
                        end.items[j].key, quest_snap_start[i].value,
                        end.items[j].value);
                quest_ctx_diff_add (line);
            }
            i++;
            j++;
        }
    }
    if (quest_ctx_diff_count == 0)
        quest_ctx_diff_add ("(no Tzo context changes)");
    quest_ctx_snap_free (end.items, end.count);
    quest_ctx_snap_free (quest_snap_start, quest_snap_start_count);
    quest_snap_start = NULL;
    quest_snap_start_count = 0;
    quest_snap_active = FALSE;
    quest_ctx_diff_ready = TRUE;
}

BOOLEAN
questmarkDebugContextDiffReady (void)
{
    return quest_ctx_diff_ready;
}

int
questmarkDebugContextDiffCount (void)
{
    return quest_ctx_diff_count;
}

const char *
questmarkDebugContextDiffLine (int index)
{
    if (index < 0 || index >= quest_ctx_diff_count)
        return "";
    return quest_ctx_diff_lines[index];
}

static COUNT
uninit_questmark (void)
{
    if (quest_snap_active && vm != NULL)
        quest_debug_context_diff_compute ();
    if (vm != NULL) {
        destroyTzoVM (vm);
        vm = NULL;
    }
    if (quest_root != NULL) {
        free (quest_root);
        quest_root = NULL;
    }
    quest_convpack = NULL;
    quest_pack_prefix[0] = '\0';
    quest_ending_segue_override = -1;
    quest_line_voice_owns_emit = FALSE;
    quest_page_presentations_reset ();
    if (quest_pack_music != NULL) {
        DestroyMusic (quest_pack_music);
        quest_pack_music = NULL;
    }
    quest_sandbox_mode = FALSE;
    return 0;
}

/* -------------------------------------------------------------------------
 * Conversation Pack (questmark-convpack) host support
 *
 * Compiled packs keep flags and conversation memory in the Tzo context and
 * report presentation/game commands through underscore signals.  The helpers
 * below implement the signals that affect correctness; old questmark JSON
 * (no top-level "convpack" object) simply never invokes them.
 * ---------------------------------------------------------------------- */

static QuestmarkActionHandler questmark_action_handler = NULL;

void
questmarkSetActionHandler (QuestmarkActionHandler handler)
{
    questmark_action_handler = handler;
}

static void
quest_context_key (char *buf, size_t size, const char *suffix)
{
    snprintf (buf, size, "%s%s", quest_pack_prefix, suffix);
}

static Value *
quest_context_get (TzoVM *vmPtr, const char *key)
{
    return (Value *) hashmap_get (&vmPtr->context, key, strlen (key));
}

static void
quest_context_set_string (TzoVM *vmPtr, const char *key, const char *value)
{
    if (value == NULL)
        value = "";
    tzo_context_put (vmPtr, key, tzo_string (vmPtr, value));
}

static void
quest_context_set_number (TzoVM *vmPtr, const char *key, double value)
{
    tzo_context_put (vmPtr, key, makeNumber (value));
}

static const char *
quest_value_text (const Value *v, char *buf, size_t size)
{
    double f;

    if (v == NULL)
        return "";
    if (v->type == String)
        return v->string_value != NULL ? v->string_value : "";
    f = v->number_value;
    if (f == (double) (long) f && fabs (f) < 1.0e15)
        snprintf (buf, size, "%ld", (long) f);
    else
        snprintf (buf, size, "%g", f);
    return buf;
}

static struct json_object_s *
quest_flag_def (const char *id)
{
    struct json_object_s *flags;

    if (quest_convpack == NULL)
        return NULL;
    flags = get_object_key_as_object (quest_convpack, "flags");
    if (flags == NULL)
        return NULL;
    return get_object_key_as_object (flags, (char *) id);
}

static const char *
quest_flag_kind (const char *id)
{
    struct json_object_s *def = quest_flag_def (id);
    struct json_string_s *kind;

    if (def == NULL)
        return NULL;
    kind = get_object_key_as_string (def, "kind");
    return kind != NULL ? kind->string : NULL;
}

static int
quest_flag_number_field (const char *id, const char *field, double *out)
{
    struct json_object_s *def = quest_flag_def (id);
    struct json_value_s *value;
    struct json_number_s *number;

    if (def == NULL)
        return 0;
    value = get_object_key_v (def, (char *) field);
    if (value == NULL)
        return 0;
    number = json_value_as_number (value);
    if (number == NULL)
        return 0;
    *out = atof (number->number);
    return 1;
}

static int
quest_flag_at_limit_stop (const char *id)
{
    struct json_object_s *def = quest_flag_def (id);
    struct json_string_s *atLimit;

    if (def == NULL)
        return 0;
    atLimit = get_object_key_as_string (def, "at_limit");
    return atLimit != NULL && strcmp (atLimit->string, "stop") == 0;
}

static int
quest_flag_value_allowed (const char *id, const Value *value)
{
    struct json_object_s *def = quest_flag_def (id);
    struct json_array_s *values;
    struct json_array_element_s *elem;
    int any = 0;

    if (def == NULL)
        return 1;
    values = get_object_key_as_array (def, "values");
    if (values == NULL)
        return 1;
    for (elem = values->start; elem != NULL; elem = elem->next) {
        struct json_string_s *s = json_value_as_string (elem->value);
        struct json_number_s *n = json_value_as_number (elem->value);
        any = 1;
        if (value->type == String && s != NULL
                && strcmp (s->string, value->string_value) == 0)
            return 1;
        if (value->type == Number && n != NULL
                && atof (n->number) == value->number_value)
            return 1;
    }
    return !any;
}

static int
quest_place_known (const char *id)
{
    struct json_array_s *places;
    struct json_array_element_s *elem;

    if (quest_convpack == NULL)
        return 0;
    places = get_object_key_as_array (quest_convpack, "places");
    if (places == NULL)
        return 0;
    for (elem = places->start; elem != NULL; elem = elem->next) {
        struct json_object_s *place = json_value_as_object (elem->value);
        struct json_string_s *placeId;
        if (place == NULL)
            continue;
        placeId = get_object_key_as_string (place, "id");
        if (placeId != NULL && strcmp (placeId->string, id) == 0)
            return 1;
    }
    return 0;
}

static void
quest_buf_append (char **buf, size_t *len, size_t *cap,
        const char *text, size_t count)
{
    if (*len + count + 1 > *cap) {
        size_t newCap = *cap != 0 ? *cap : 64;
        while (newCap < *len + count + 1)
            newCap *= 2;
        *buf = realloc (*buf, newCap);
        *cap = newCap;
    }
    memcpy (*buf + *len, text, count);
    *len += count;
    (*buf)[*len] = '\0';
}

/* R47: one-pass placeholder fill; unknown IDs stay as written. */
static char *
quest_fill_text (TzoVM *vmPtr, const char *template)
{
    char *result = NULL;
    size_t len = 0, cap = 0, i = 0;

    if (template == NULL)
        template = "";
    while (template[i] != '\0') {
        if (template[i] == '{') {
            size_t j = i + 1;
            while (isalnum ((unsigned char) template[j]) || template[j] == '_')
                j++;
            if (j > i + 1 && template[j] == '}') {
                char id[256];
                char valueBuf[1024];
                size_t idLen = j - (i + 1);
                Value flagValue;
                BOOLEAN haveValue;
                if (idLen >= sizeof (id))
                    idLen = sizeof (id) - 1;
                memcpy (id, template + i + 1, idLen);
                id[idLen] = '\0';
                haveValue = quest_state_read_value (vmPtr, id, &flagValue,
                        valueBuf, sizeof (valueBuf));
                if (!haveValue && quest_flag_def (id) != NULL) {
                    quest_state_default_value (id, &flagValue);
                    haveValue = TRUE;
                }
                if (haveValue) {
                    char numbuf[64];
                    const char *rendered;
                    const char *kind = quest_flag_kind (id);
                    if (kind != NULL && strcmp (kind, "bool") == 0) {
                        int truth = flagValue.type == Number
                                ? flagValue.number_value != 0.0
                                : (flagValue.string_value != NULL
                                && flagValue.string_value[0] != '\0'
                                && strcmp (flagValue.string_value, "0") != 0
                                && strcmp (flagValue.string_value, "false") != 0);
                        rendered = truth ? "true" : "false";
                    } else {
                        rendered = quest_value_text (&flagValue,
                                numbuf, sizeof (numbuf));
                    }
                    quest_buf_append (&result, &len, &cap,
                            rendered, strlen (rendered));
                    i = j + 1;
                    continue;
                }
            }
        }
        quest_buf_append (&result, &len, &cap, template + i, 1);
        i++;
    }
    if (result == NULL) {
        result = malloc (1);
        result[0] = '\0';
    }
    return result;
}

static void
convpackFillText (TzoVM *vmPtr)
{
    char key[300];
    Value *value;
    char *filled;

    if (quest_pack_prefix[0] == '\0')
        return;
    quest_context_key (key, sizeof (key), "text");
    value = quest_context_get (vmPtr, key);
    if (value == NULL || value->type != String)
        return;
    filled = quest_fill_text (vmPtr,
            value->string_value != NULL ? value->string_value : "");
    quest_context_set_string (vmPtr, key, filled);
    free (filled);
}

static void
convpackCompare (TzoVM *vmPtr)
{
    char leftKey[300], rightKey[300], resultKey[300];
    Value *left, *right;
    int result = 0;

    if (quest_pack_prefix[0] == '\0')
        return;
    quest_context_key (leftKey, sizeof (leftKey), "cmp.left");
    quest_context_key (rightKey, sizeof (rightKey), "cmp.right");
    quest_context_key (resultKey, sizeof (resultKey), "cmp.result");
    left = quest_context_get (vmPtr, leftKey);
    right = quest_context_get (vmPtr, rightKey);
    if (left != NULL && right != NULL
            && left->type == Number && right->type == Number) {
        if (left->number_value < right->number_value)
            result = -1;
        else if (left->number_value > right->number_value)
            result = 1;
    } else {
        char leftBuf[64], rightBuf[64];
        const char *a = quest_value_text (left, leftBuf, sizeof (leftBuf));
        const char *b = quest_value_text (right, rightBuf, sizeof (rightBuf));
        int cmp = strcmp (a, b);
        result = cmp < 0 ? -1 : cmp > 0 ? 1 : 0;
    }
    quest_context_set_number (vmPtr, resultKey, (double) result);
}

static void
convpackLog (TzoVM *vmPtr)
{
    char key[300];
    Value *value;

    if (quest_pack_prefix[0] == '\0')
        return;
    quest_context_key (key, sizeof (key), "log");
    value = quest_context_get (vmPtr, key);
    if (value == NULL || value->type != String || value->string_value == NULL)
        return;
    quest_trace ("pack log: %s", value->string_value);
#ifdef P6014_CAMPAIGN
    p6014_log ("QuestVM: %s", value->string_value);
#else
    log_add (log_Info, "QuestVM: %s", value->string_value);
#endif
}

typedef struct
{
    int valid;
    int isString;
    double number;
    char string[1024];
} QuestOperand;

static struct json_object_s *
quest_world_action (const char *doName)
{
    struct json_object_s *actions;

    if (quest_convpack == NULL)
        return NULL;
    actions = get_object_key_as_object (quest_convpack, "actions");
    if (actions == NULL)
        return NULL;
    return get_object_key_as_object (actions, (char *) doName);
}

static QuestOperand
quest_resolve_operand (TzoVM *vmPtr, struct json_value_s *value)
{
    QuestOperand result;
    struct json_string_s *s;
    struct json_number_s *n;
    struct json_object_s *obj;

    memset (&result, 0, sizeof (result));
    if (value == NULL)
        return result;
    s = json_value_as_string (value);
    if (s != NULL) {
        result.valid = 1;
        result.isString = 1;
        snprintf (result.string, sizeof result.string, "%s", s->string);
        return result;
    }
    n = json_value_as_number (value);
    if (n != NULL) {
        result.valid = 1;
        result.number = atof (n->number);
        return result;
    }
    if (json_value_is_true (value)) {
        result.valid = 1;
        result.number = 1;
        return result;
    }
    if (json_value_is_false (value)) {
        result.valid = 1;
        result.number = 0;
        return result;
    }
    obj = json_value_as_object (value);
    if (obj == NULL)
        return result;
    {
        struct json_string_s *flagName =
                get_object_key_as_string (obj, "flag");
        struct json_string_s *paramName =
                get_object_key_as_string (obj, "param");
        struct json_value_s *timesValue = get_object_key_v (obj, "times");
        struct json_number_s *timesNumber = timesValue != NULL
                ? json_value_as_number (timesValue) : NULL;
        if (flagName != NULL) {
            Value stored;
            char buf[1024];
            if (quest_state_read_value (vmPtr, flagName->string,
                    &stored, buf, sizeof (buf))) {
                result.valid = 1;
                if (stored.type == String) {
                    result.isString = 1;
                    snprintf (result.string, sizeof result.string, "%s",
                            stored.string_value != NULL
                            ? stored.string_value : "");
                } else {
                    result.number = stored.number_value;
                }
            } else {
                struct json_object_s *def = quest_flag_def (flagName->string);
                struct json_value_s *start = def != NULL
                        ? get_object_key_v (def, "start") : NULL;
                struct json_string_s *startStr = start != NULL
                        ? json_value_as_string (start) : NULL;
                struct json_number_s *startNum = start != NULL
                        ? json_value_as_number (start) : NULL;
                result.valid = 1;
                if (startStr != NULL) {
                    result.isString = 1;
                    snprintf (result.string, sizeof result.string, "%s",
                            startStr->string);
                } else if (startNum != NULL)
                    result.number = atof (startNum->number);
                else
                    result.number = 0;
            }
        } else if (paramName != NULL) {
            char key[400];
            Value *stored;
            snprintf (key, sizeof (key), "%saction.param.%s",
                    quest_pack_prefix, paramName->string);
            stored = quest_context_get (vmPtr, key);
            result.valid = 1;
            if (stored == NULL)
                result.number = 0;
            else if (stored->type == String) {
                result.isString = 1;
                snprintf (result.string, sizeof result.string, "%s",
                        stored->string_value != NULL
                        ? stored->string_value : "");
            } else
                result.number = stored->number_value;
        }
        if (result.valid && !result.isString && timesNumber != NULL)
            result.number *= atof (timesNumber->number);
    }
    return result;
}

static void
quest_refuse_effect (const char *flag, const char *reason)
{
    log_add (log_Warning, "QuestVM: effect on %s refused: %s",
            flag, reason);
    quest_trace ("effect REFUSED %s: %s", flag, reason);
}

static void
quest_apply_set (TzoVM *vmPtr, const char *flag, QuestOperand value)
{
    const char *kind = quest_flag_kind (flag);

    if (kind == NULL) {
        quest_refuse_effect (flag, "unknown flag");
        return;
    }
    if (!value.valid) {
        quest_refuse_effect (flag, "wrong kind");
        return;
    }
    if (strcmp (kind, "bool") == 0) {
        if (value.isString || (value.number != 0.0 && value.number != 1.0)) {
            quest_refuse_effect (flag, "wrong kind");
            return;
        }
        quest_state_write_number (vmPtr, flag, value.number);
        return;
    }
    if (strcmp (kind, "number") == 0 || strcmp (kind, "date") == 0) {
        double minVal, maxVal;
        if (strcmp (kind, "number") == 0 && value.isString) {
            quest_refuse_effect (flag, "wrong kind");
            return;
        }
        if (!value.isString) {
            if (quest_flag_number_field (flag, "min", &minVal)
                    && value.number < minVal) {
                quest_refuse_effect (flag, "value out of range");
                return;
            }
            if (quest_flag_number_field (flag, "max", &maxVal)
                    && value.number > maxVal) {
                quest_refuse_effect (flag, "value out of range");
                return;
            }
        }
        if (value.isString)
            quest_state_write_string (vmPtr, flag, value.string);
        else
            quest_state_write_number (vmPtr, flag, value.number);
        return;
    }
    if (strcmp (kind, "ladder") == 0) {
        double minVal, maxVal, current = 0;
        Value *stored;
        if (value.isString) {
            quest_refuse_effect (flag, "wrong kind");
            return;
        }
        if (!quest_flag_number_field (flag, "min", &minVal))
            minVal = 0;
        if (value.number < minVal
                || (quest_flag_number_field (flag, "max", &maxVal)
                && value.number > maxVal)) {
            quest_refuse_effect (flag, "value out of range");
            return;
        }
        {
            Value readVal;
            char rbuf[1024];
            if (quest_state_read_value (vmPtr, flag, &readVal, rbuf, sizeof rbuf)
                    && readVal.type == Number)
                current = readVal.number_value;
        }
        if (value.number > current)
            quest_state_write_number (vmPtr, flag, value.number);
        return;
    }
    if (strcmp (kind, "enum") == 0) {
        Value candidate;
        memset (&candidate, 0, sizeof (candidate));
        if (value.isString) {
            candidate.type = String;
            candidate.string_value = (char *) value.string;
        } else {
            candidate.type = Number;
            candidate.number_value = value.number;
        }
        if (!quest_flag_value_allowed (flag, &candidate)) {
            quest_refuse_effect (flag, "not one of its values");
            return;
        }
        if (value.isString)
            quest_state_write_string (vmPtr, flag, value.string);
        else
            quest_state_write_number (vmPtr, flag, value.number);
        return;
    }
    if (strcmp (kind, "text") == 0) {
        char *filled;
        if (!value.isString) {
            quest_refuse_effect (flag, "wrong kind");
            return;
        }
        filled = quest_fill_text (vmPtr, value.string);
        quest_state_write_string (vmPtr, flag, filled);
        free (filled);
        return;
    }
    quest_state_write_string (vmPtr, flag, value.string);
}

static void
quest_apply_add (TzoVM *vmPtr, const char *flag, QuestOperand delta)
{
    const char *kind = quest_flag_kind (flag);
    double current = 0;

    if (kind == NULL) {
        quest_refuse_effect (flag, "unknown flag");
        return;
    }
    if (!delta.valid || delta.isString)
        return;
    {
        Value readVal;
        char rbuf[1024];
        if (quest_state_read_value (vmPtr, flag, &readVal, rbuf, sizeof rbuf)
                && readVal.type == Number)
            current = readVal.number_value;
    }
    if (strcmp (kind, "ladder") == 0) {
        double maxVal, next;
        if (delta.number <= 0)
            return;
        next = current + delta.number;
        if (quest_flag_number_field (flag, "max", &maxVal) && next > maxVal)
            next = maxVal;
        quest_state_write_number (vmPtr, flag, next);
        return;
    }
    if (strcmp (kind, "number") != 0) {
        quest_refuse_effect (flag, "not a number");
        return;
    }
    {
        double minVal, maxVal, next = current + delta.number;
        int hasMin = quest_flag_number_field (flag, "min", &minVal);
        int hasMax = quest_flag_number_field (flag, "max", &maxVal);
        int outOfRange = (hasMin && next < minVal)
                || (hasMax && next > maxVal);
        if (outOfRange) {
            if (quest_flag_at_limit_stop (flag)) {
                if (hasMin && next < minVal)
                    next = minVal;
                if (hasMax && next > maxVal)
                    next = maxVal;
            } else {
                quest_refuse_effect (flag, "value out of range");
                return;
            }
        }
        quest_state_write_number (vmPtr, flag, next);
    }
}

static void
quest_apply_place_move (TzoVM *vmPtr, struct json_object_s *effect,
        QuestOperand value)
{
    struct json_string_s *map, *era;

    if (!value.valid || !value.isString) {
        quest_refuse_effect ("PLACE", "place must be a string");
        return;
    }
    if (strcmp (value.string, "HOMEWORLD") != 0
            && !quest_place_known (value.string)) {
        quest_refuse_effect ("PLACE", "unknown place");
        return;
    }
    map = get_object_key_as_string (effect, "map");
    era = get_object_key_as_string (effect, "era");
    quest_state_write_string (vmPtr, "PLACE", value.string);
    quest_state_write_string (vmPtr, "MAP", map != NULL ? map->string : "");
    quest_state_write_string (vmPtr, "ERA", era != NULL ? era->string : "");
}

static void
quest_apply_action_effects (TzoVM *vmPtr, struct json_object_s *actionDef)
{
    struct json_array_s *effects;
    struct json_array_element_s *elem;

    if (actionDef == NULL)
        return;
    effects = get_object_key_as_array (actionDef, "effects");
    if (effects == NULL)
        return;
    for (elem = effects->start; elem != NULL; elem = elem->next) {
        struct json_object_s *effect = json_value_as_object (elem->value);
        struct json_string_s *flag;
        struct json_value_s *setValue;
        struct json_value_s *addValue;
        if (effect == NULL)
            continue;
        flag = get_object_key_as_string (effect, "flag");
        if (flag == NULL)
            continue;
        setValue = get_object_key_v (effect, "set");
        addValue = get_object_key_v (effect, "add");
        if (strcmp (flag->string, "PLACE") == 0
                && (get_object_key_v (effect, "map") != NULL
                || get_object_key_v (effect, "era") != NULL)) {
            quest_apply_place_move (vmPtr, effect,
                    quest_resolve_operand (vmPtr, setValue));
        } else if (setValue != NULL) {
            quest_apply_set (vmPtr, flag->string,
                    quest_resolve_operand (vmPtr, setValue));
        } else if (addValue != NULL) {
            quest_apply_add (vmPtr, flag->string,
                    quest_resolve_operand (vmPtr, addValue));
        }
    }
}

static Value *
quest_action_param (TzoVM *vmPtr, const char *name)
{
    char key[400];

    if (quest_pack_prefix[0] == '\0')
        return NULL;
    snprintf (key, sizeof (key), "%saction.param.%s",
            quest_pack_prefix, name);
    return quest_context_get (vmPtr, key);
}

static double
quest_action_number (TzoVM *vmPtr, const char *name, double fallback)
{
    Value *v = quest_action_param (vmPtr, name);
    if (v == NULL)
        return fallback;
    if (v->type == Number)
        return v->number_value;
    if (v->type == String && v->string_value != NULL)
        return atof (v->string_value);
    return fallback;
}

static const char *
quest_action_string (TzoVM *vmPtr, const char *name, const char *fallback)
{
    Value *v = quest_action_param (vmPtr, name);
    if (v == NULL || v->string_value == NULL)
        return fallback;
    if (v->type == String)
        return v->string_value;
    return fallback;
}

static RACE_ID
quest_race_name_to_id (const char *race)
{
    char norm[64];
    size_t i, j = 0;

    if (race == NULL)
        return (RACE_ID) -1;
    for (i = 0; race[i] != '\0' && j + 1 < sizeof (norm); i++) {
        unsigned char c = (unsigned char) race[i];
        if (isalnum (c))
            norm[j++] = (char) tolower (c);
    }
    norm[j] = '\0';
    if (strcmp (norm, "blackurquan") == 0
            || strcmp (norm, "blackurquankzerza") == 0
            || strcmp (norm, "kohrah") == 0)
        return BLACK_URQUAN_SHIP;
    if (strcmp (norm, "urquankzerza") == 0)
        return URQUAN_SHIP;
    if (strcmp (norm, "slylandroprobe") == 0)
        return SLYLANDRO_SHIP;
    return RaceIdStrToIndex (norm);
}

static RACE_ID
quest_action_race (TzoVM *vmPtr)
{
    const char *race = quest_action_string (vmPtr, "race", "");
    return quest_race_name_to_id (race);
}

static BOOLEAN
quest_apply_sphere_change (TzoVM *vmPtr, const char *raceName,
        double x, double y, double days, double growth)
{
    RACE_ID race;
    HFLEETINFO hFleet;
    FLEET_INFO *FleetPtr;
    int g;
    int d;

    if (quest_sandbox_mode) {
        quest_trace ("sandbox: skipped CHANGE_SPHERE %s",
                raceName != NULL ? raceName : "");
        return TRUE;
    }
    race = quest_race_name_to_id (raceName);
    if (race == (RACE_ID) -1) {
        log_add (log_Warning,
                "QuestVM: CHANGE_SPHERE unknown race '%s'",
                raceName != NULL ? raceName : "");
        quest_trace ("CHANGE_SPHERE unknown race '%s'",
                raceName != NULL ? raceName : "");
        return FALSE;
    }
    hFleet = GetStarShipFromIndex (&GLOBAL (avail_race_q), race);
    if (!hFleet) {
        log_add (log_Warning,
                "QuestVM: CHANGE_SPHERE race '%s' has no fleet",
                raceName != NULL ? raceName : "");
        return FALSE;
    }
    FleetPtr = LockFleetInfo (&GLOBAL (avail_race_q), hFleet);
    if (!FleetPtr) {
        return FALSE;
    }
    if (days < 0)
        days = 0;
    if (days > 255)
        days = 255;
    d = (int) (days + 0.5);
    if (x < -32768) x = -32768;
    if (x > 32767) x = 32767;
    if (y < -32768) y = -32768;
    if (y > 32767) y = 32767;
    FleetPtr->dest_loc.x = (COORD) (x >= 0 ? x + 0.5 : x - 0.5);
    FleetPtr->dest_loc.y = (COORD) (y >= 0 ? y + 0.5 : y - 0.5);
    FleetPtr->days_left = (BYTE) d;
    FleetPtr->func_index = (BYTE) ~0;
    g = (int) (growth >= 0 ? growth + 0.5 : growth - 0.5);
    if (g < -127) g = -127;
    if (g > 127) g = 127;
    FleetPtr->growth = (BYTE) (SBYTE) g;
    FleetPtr->growth_fract = 0;
    FleetPtr->growth_err_term = 0;
    {
        int destX = (int) FleetPtr->dest_loc.x;
        int destY = (int) FleetPtr->dest_loc.y;
        UnlockFleetInfo (&GLOBAL (avail_race_q), hFleet);
        StartSphereTracking (race);
        quest_trace ("engine: CHANGE_SPHERE %s -> (%d,%d) days=%d growth=%d",
                raceName, destX, destY, d, g);
#ifdef P6014_CAMPAIGN
        p6014_log ("QuestVM: CHANGE_SPHERE %s -> (%d,%d) days=%d growth=%d",
                raceName, destX, destY, d, g);
#endif
    }
    (void) vmPtr;
    return TRUE;
}

static BOOLEAN
quest_action_change_sphere (TzoVM *vmPtr)
{
    const char *race = quest_action_string (vmPtr, "race", "");
    return quest_apply_sphere_change (vmPtr, race,
            quest_action_number (vmPtr, "x", 0),
            quest_action_number (vmPtr, "y", 0),
            quest_action_number (vmPtr, "days", 0),
            quest_action_number (vmPtr, "growth", 0));
}

static BOOLEAN
quest_engine_action_hook (TzoVM *vmPtr, const char *doName)
{
    if (quest_sandbox_mode) {
        quest_trace ("sandbox: skipped engine hook for %s", doName);
        return TRUE;
    }
    if (strcmp (doName, "HANG_UP") == 0) {
        quest_ending_segue_override = Segue_peace;
        quest_trace ("engine: HANG_UP -> segue peace");
        return TRUE;
    }
    if (strcmp (doName, "FIGHT") == 0) {
        quest_ending_segue_override = Segue_hostile;
        quest_trace ("engine: FIGHT -> segue hostile");
        return TRUE;
    }
    if (strcmp (doName, "SELF_DESTRUCT") == 0
            || strcmp (doName, "EXECUTION") == 0) {
        quest_ending_segue_override = Segue_defeat;
        quest_trace ("engine: %s -> segue defeat", doName);
        return TRUE;
    }
    if (strcmp (doName, "SCHEDULE_EVENT") == 0) {
        const char *eventName = quest_action_string (vmPtr, "event", "");
        int eventNum = eventIdStrToNum (eventName);
        if (eventNum < 0) {
            char withSuffix[128];
            snprintf (withSuffix, sizeof (withSuffix), "%s_EVENT",
                    eventName);
            eventNum = eventIdStrToNum (withSuffix);
        }
        if (eventNum >= 0) {
            AddEvent (RELATIVE_EVENT,
                    (COUNT) quest_action_number (vmPtr, "months", 0),
                    (COUNT) quest_action_number (vmPtr, "days", 0),
                    (COUNT) quest_action_number (vmPtr, "years", 0),
                    (BYTE) eventNum);
            quest_trace ("engine: SCHEDULE_EVENT %s -> num %d",
                    eventName, eventNum);
        } else {
            log_add (log_Warning,
                    "QuestVM: SCHEDULE_EVENT unknown event '%s'",
                    eventName);
        }
        return TRUE;
    }
    if (strcmp (doName, "ADD_ESCORTS") == 0) {
        RACE_ID race = quest_action_race (vmPtr);
        SIZE count = (SIZE) quest_action_number (vmPtr, "count", 0);
        if (race != (RACE_ID) -1 && count > 0) {
            COUNT added = AddEscortShips (race, count);
            quest_trace ("engine: ADD_ESCORTS %s x%d -> added %d",
                    quest_action_string (vmPtr, "race", ""),
                    (int) count, (int) added);
        } else {
            log_add (log_Warning,
                    "QuestVM: ADD_ESCORTS unknown race '%s'",
                    quest_action_string (vmPtr, "race", ""));
        }
        return TRUE;
    }
    if (strcmp (doName, "REMOVE_ESCORTS") == 0) {
        RACE_ID race = quest_action_race (vmPtr);
        if (race != (RACE_ID) -1) {
            COUNT removed = RemoveEscortShips (race);
            quest_trace ("engine: REMOVE_ESCORTS %s -> removed %d",
                    quest_action_string (vmPtr, "race", ""),
                    (int) removed);
        }
        return TRUE;
    }
    if (strcmp (doName, "SET_COLOR") == 0) {
        const char *color = quest_action_string (vmPtr, "color", "");
        setGameStateStringValue ("MELNORME_COMM_COLOR", color);
        quest_trace ("engine: SET_COLOR %s", color);
        return TRUE;
    }
    if (strcmp (doName, "CHANGE_SPHERE") == 0) {
        quest_action_change_sphere (vmPtr);
        return TRUE;
    }
    return FALSE;
}

static void
quest_handle_action (TzoVM *vmPtr, const char *doName)
{
    char key[300];
    Value *idValue;
    const char *actionId = NULL;
    struct json_object_s *actionDef;
    struct json_object_s *params;
    /* Scratch arrays for the host callback; only a handful of params exist. */
    const char *paramNames[32];
    Value paramValues[32];
    int paramCount = 0;
    struct json_object_element_s *paramElem;
    BOOLEAN handled;

    if (quest_pack_prefix[0] == '\0' || doName == NULL)
        return;
    quest_context_key (key, sizeof (key), "action.id");
    idValue = quest_context_get (vmPtr, key);
    if (idValue != NULL && idValue->type == String
            && idValue->string_value != NULL)
        actionId = idValue->string_value;

    actionDef = quest_world_action (doName);
    if (actionDef == NULL) {
        log_add (log_Warning, "QuestVM: unknown convpack action '%s'",
                doName);
    } else {
        quest_apply_action_effects (vmPtr, actionDef);
    }
    handled = quest_engine_action_hook (vmPtr, doName);

    params = actionDef != NULL
            ? get_object_key_as_object (actionDef, "params") : NULL;
    if (params != NULL) {
        for (paramElem = params->start; paramElem != NULL
                && paramCount < 32; paramElem = paramElem->next) {
            char paramKey[400];
            Value *paramValue;
            snprintf (paramKey, sizeof (paramKey), "%saction.param.%s",
                    quest_pack_prefix, paramElem->name->string);
            paramValue = quest_context_get (vmPtr, paramKey);
            if (paramValue == NULL)
                continue;
            paramNames[paramCount] = paramElem->name->string;
            paramValues[paramCount] = *paramValue;
            paramCount++;
        }
    }

    quest_trace ("ACTION _%s%s%s", doName,
            actionId != NULL ? " id=" : "",
            actionId != NULL ? actionId : "");
    {
        int i;
        for (i = 0; i < paramCount; i++) {
            char text[64];
            quest_trace ("  param %s=%s", paramNames[i],
                    quest_value_text (&paramValues[i], text,
                            sizeof (text)));
        }
    }
    log_add (log_Info, "QuestVM: action '%s' (id '%s')",
            doName, actionId != NULL ? actionId : "");
    if (questmark_action_handler != NULL) {
        questmark_action_handler (doName, actionId, paramCount,
                paramNames, paramValues);
    } else if (actionDef != NULL && !handled) {
        log_add (log_Warning, "QuestVM: no host handler for action '%s'",
                doName);
    }
}

static void
convpackAction (TzoVM *vmPtr)
{
    char key[300];
    Value *doValue;

    if (quest_pack_prefix[0] == '\0')
        return;
    quest_context_key (key, sizeof (key), "action.do");
    doValue = quest_context_get (vmPtr, key);
    if (doValue == NULL || doValue->type != String
            || doValue->string_value == NULL)
        return;
    quest_handle_action (vmPtr, doValue->string_value);
}

#define QUEST_ACTION_SIGNAL(name) \
static void questAction_##name (TzoVM *vmPtr) \
{ \
    quest_handle_action (vmPtr, #name); \
}

QUEST_ACTION_SIGNAL (HANG_UP)
QUEST_ACTION_SIGNAL (FIGHT)
QUEST_ACTION_SIGNAL (SCHEDULE_EVENT)
QUEST_ACTION_SIGNAL (SET_COLOR)
QUEST_ACTION_SIGNAL (GIVE_RU)
QUEST_ACTION_SIGNAL (GIVE_FUEL)
QUEST_ACTION_SIGNAL (GIVE_TECH)
QUEST_ACTION_SIGNAL (OFFER_RESCUE)
QUEST_ACTION_SIGNAL (TRADE_EQUIPMENT_FOR_FUEL)
QUEST_ACTION_SIGNAL (PAY_PENALTY)
QUEST_ACTION_SIGNAL (GIVE_LANDER)
QUEST_ACTION_SIGNAL (SELL_MINERALS)
QUEST_ACTION_SIGNAL (ADD_ESCORTS)
QUEST_ACTION_SIGNAL (REMOVE_ESCORTS)
QUEST_ACTION_SIGNAL (CHMMR_REFIT)
QUEST_ACTION_SIGNAL (SELF_DESTRUCT)
QUEST_ACTION_SIGNAL (EXECUTION)

typedef struct
{
    const char *name;
    void (*func) (TzoVM *);
} QuestActionSignalHandler;

static const QuestActionSignalHandler quest_action_signal_handlers[] = {
    { "HANG_UP", questAction_HANG_UP },
    { "FIGHT", questAction_FIGHT },
    { "SCHEDULE_EVENT", questAction_SCHEDULE_EVENT },
    { "SET_COLOR", questAction_SET_COLOR },
    { "GIVE_RU", questAction_GIVE_RU },
    { "GIVE_FUEL", questAction_GIVE_FUEL },
    { "GIVE_TECH", questAction_GIVE_TECH },
    { "OFFER_RESCUE", questAction_OFFER_RESCUE },
    { "TRADE_EQUIPMENT_FOR_FUEL", questAction_TRADE_EQUIPMENT_FOR_FUEL },
    { "PAY_PENALTY", questAction_PAY_PENALTY },
    { "GIVE_LANDER", questAction_GIVE_LANDER },
    { "SELL_MINERALS", questAction_SELL_MINERALS },
    { "ADD_ESCORTS", questAction_ADD_ESCORTS },
    { "REMOVE_ESCORTS", questAction_REMOVE_ESCORTS },
    { "CHMMR_REFIT", questAction_CHMMR_REFIT },
    { "SELF_DESTRUCT", questAction_SELF_DESTRUCT },
    { "EXECUTION", questAction_EXECUTION },
    { "CHANGE_SPHERE", quest_signal_change_sphere },
};

static void
quest_register_action_signals (TzoVM *vmPtr)
{
    struct json_object_s *actions;
    struct json_object_element_s *actionElem;

    if (quest_convpack == NULL)
        return;
    actions = get_object_key_as_object (quest_convpack, "actions");
    if (actions == NULL)
        return;
    for (actionElem = actions->start; actionElem != NULL;
            actionElem = actionElem->next) {
        const char *actionName = actionElem->name->string;
        void (*handler) (TzoVM *) = convpackAction;
        char *signalName;
        size_t i;

        for (i = 0; i < sizeof (quest_action_signal_handlers)
                / sizeof (quest_action_signal_handlers[0]); i++) {
            if (strcmp (quest_action_signal_handlers[i].name,
                    actionName) == 0) {
                handler = quest_action_signal_handlers[i].func;
                break;
            }
        }
        signalName = malloc (strlen (actionName) + 2);
        if (signalName == NULL)
            continue;
        signalName[0] = '_';
        strcpy (signalName + 1, actionName);
        registerForeignFunction (vmPtr, signalName, (void *) handler);
        free (signalName);
    }
}

static void
initContextFromJSONObject (TzoVM *vmPtr, struct json_object_s *obj)
{
    struct json_object_element_s *oe;

    if (obj == NULL)
        return;
    for (oe = obj->start; oe != NULL; oe = oe->next) {
        struct json_string_s *s = json_value_as_string (oe->value);
        struct json_number_s *n = json_value_as_number (oe->value);
        if (s != NULL) {
            char *copy = malloc (s->string_size + 1);
            if (copy != NULL) {
                memcpy (copy, s->string, s->string_size);
                copy[s->string_size] = '\0';
                tzo_context_put (vmPtr, oe->name->string,
                        tzo_ownString (vmPtr, copy));
            }
        } else if (n != NULL) {
            tzo_context_put (vmPtr, oe->name->string,
                    makeNumber (atof (n->number)));
        } else if (json_value_is_true (oe->value)) {
            tzo_context_put (vmPtr, oe->name->string, makeNumber (1.0));
        } else if (json_value_is_false (oe->value)) {
            tzo_context_put (vmPtr, oe->name->string, makeNumber (0.0));
        }
    }
}

/* -------------------------------------------------------------------------
 * Engine-side state access
 *
 * Tzo context is VM-local scratch only.  Flags and persistent pack memory are
 * read and written directly through the host game-state table / live engine
 * fields via the flagGet/flagSet/flagHas/flagDel foreign functions.
 * ---------------------------------------------------------------------- */

static struct json_array_s *
quest_enum_values (const char *id)
{
    struct json_object_s *def = quest_flag_def (id);
    return def != NULL ? get_object_key_as_array (def, "values") : NULL;
}

static int
quest_enum_index_of_value (const char *id, const Value *value)
{
    struct json_array_s *values = quest_enum_values (id);
    struct json_array_element_s *elem;
    int index = 0;

    if (values == NULL || value == NULL)
        return -1;
    for (elem = values->start; elem != NULL; elem = elem->next, index++) {
        struct json_string_s *s = json_value_as_string (elem->value);
        struct json_number_s *n = json_value_as_number (elem->value);
        if (value->type == String && s != NULL
                && strcmp (s->string, value->string_value) == 0)
            return index;
        if (value->type == Number && n != NULL
                && atof (n->number) == value->number_value)
            return index;
    }
    return -1;
}

static int
quest_enum_value_at (const char *id, int index, Value *out,
        char *buf, size_t bufSize)
{
    struct json_array_s *values = quest_enum_values (id);
    struct json_array_element_s *elem;
    int i = 0;

    if (values == NULL || index < 0)
        return 0;
    for (elem = values->start; elem != NULL; elem = elem->next, i++) {
        if (i == index) {
            struct json_string_s *s = json_value_as_string (elem->value);
            struct json_number_s *n = json_value_as_number (elem->value);
            if (s != NULL) {
                snprintf (buf, bufSize, "%s", s->string);
                out->type = String;
                out->string_value = buf;
                out->number_value = 0;
                return 1;
            }
            if (n != NULL) {
                out->type = Number;
                out->string_value = NULL;
                out->number_value = atof (n->number);
                return 1;
            }
            return 0;
        }
    }
    return 0;
}

static BOOLEAN
quest_engine_read_special_flag (const char *id, Value *out,
        char *buf, size_t bufSize)
{
    memset (out, 0, sizeof (*out));
    if (strcmp (id, "CAPTAIN_NAME") == 0) {
        utf8StringCopy ((char *) buf, bufSize,
                (const char *) GLOBAL_SIS (CommanderName));
        out->type = String;
        out->string_value = buf;
        return TRUE;
    }
    if (strcmp (id, "SHIP_NAME") == 0) {
        utf8StringCopy ((char *) buf, bufSize,
                (const char *) GLOBAL_SIS (ShipName));
        out->type = String;
        out->string_value = buf;
        return TRUE;
    }
    if (strcmp (id, "CREW") == 0) {
        out->type = Number;
        out->number_value = (double) GLOBAL_SIS (CrewEnlisted);
        return TRUE;
    }
    if (strcmp (id, "FUEL") == 0) {
        out->type = Number;
        out->number_value =
                (double) (GLOBAL_SIS (FuelOnBoard) / FUEL_TANK_SCALE);
        return TRUE;
    }
    if (strcmp (id, "FUEL_ROOM") == 0) {
        DWORD capacity = GetFuelTankCapacity () / FUEL_TANK_SCALE;
        DWORD fuel = GLOBAL_SIS (FuelOnBoard) / FUEL_TANK_SCALE;
        out->type = Number;
        out->number_value = (double) (capacity > fuel ? capacity - fuel : 0);
        return TRUE;
    }
    if (strcmp (id, "LANDERS") == 0) {
        out->type = Number;
        out->number_value = (double) GLOBAL_SIS (NumLanders);
        return TRUE;
    }
    if (strcmp (id, "RU") == 0) {
        out->type = Number;
        out->number_value = (double) GLOBAL_SIS (ResUnits);
        return TRUE;
    }
    if (strcmp (id, "FLEET_ROOM") == 0) {
        out->type = Number;
        out->number_value = (double) GetFreeEscortSlots ();
        return TRUE;
    }
    if (strcmp (id, "WON_LAST_BATTLE") == 0
            || strcmp (id, "IN_LAST_BATTLE") == 0) {
        out->type = Number;
        out->number_value =
                (LOBYTE (GLOBAL (CurrentActivity)) == WON_LAST_BATTLE)
                ? 1.0 : 0.0;
        return TRUE;
    }
    return FALSE;
}

static BOOLEAN
quest_engine_read_generic_flag (const char *id, Value *out,
        char *buf, size_t bufSize)
{
    int kind = getGameStateValueKind (id);

    memset (out, 0, sizeof (*out));
    if (kind == 1) {
        double number = 0;
        const char *flagKind = quest_flag_kind (id);
        if (!getGameStateNumberValue (id, &number))
            return FALSE;
        if (flagKind != NULL && strcmp (flagKind, "enum") == 0
                && quest_enum_value_at (id, (int) (number + 0.5),
                        out, buf, bufSize))
            return TRUE;
        out->type = Number;
        out->number_value = number;
        return TRUE;
    }
    if (kind == 2) {
        const char *flagKind = quest_flag_kind (id);
        if (!getGameStateStringValue (id, buf, bufSize))
            return FALSE;
        if (flagKind != NULL && (strcmp (flagKind, "number") == 0
                || strcmp (flagKind, "ladder") == 0
                || strcmp (flagKind, "bool") == 0)) {
            out->type = Number;
            out->number_value = atof (buf);
            return TRUE;
        }
        if (flagKind != NULL && strcmp (flagKind, "enum") == 0) {
            struct json_array_s *values = quest_enum_values (id);
            struct json_array_element_s *elem;
            int index = 0;
            if (values != NULL) {
                for (elem = values->start; elem != NULL;
                        elem = elem->next, index++) {
                    struct json_string_s *s =
                            json_value_as_string (elem->value);
                    struct json_number_s *n =
                            json_value_as_number (elem->value);
                    if (s != NULL && strcmp (s->string, buf) == 0) {
                        out->type = String;
                        out->string_value = buf;
                        return TRUE;
                    }
                    if (n != NULL && atof (n->number) == atof (buf)) {
                        out->type = Number;
                        out->number_value = atof (n->number);
                        return TRUE;
                    }
                }
            }
        }
        out->type = String;
        out->string_value = buf;
        return TRUE;
    }
    return FALSE;
}

static void
quest_engine_write_prop (const char *id, const Value *value)
{
    const char *flagKind = quest_flag_kind (id);
    BOOLEAN savedNumeric = isGameStateNameSaved (id);
    BOOLEAN numeric = savedNumeric || (value != NULL
            && value->type == Number)
            || (flagKind != NULL && (strcmp (flagKind, "bool") == 0
            || strcmp (flagKind, "number") == 0
            || strcmp (flagKind, "ladder") == 0));

    if (value == NULL)
        return;
    if (flagKind != NULL && strcmp (flagKind, "enum") == 0
            && !savedNumeric && value->type == String)
        numeric = FALSE;
    if (numeric) {
        double number = 0;
        if (value->type == Number)
            number = value->number_value;
        else if (flagKind != NULL && strcmp (flagKind, "enum") == 0) {
            int index = quest_enum_index_of_value (id, value);
            number = index >= 0 ? (double) index : 0.0;
        } else if (value->string_value != NULL)
            number = atof (value->string_value);
        setGameStateNumberValue (id, number);
    } else {
        if (value->type == String)
            setGameStateStringValue (id,
                    value->string_value != NULL ? value->string_value : "");
        else {
            char text[64];
            setGameStateStringValue (id,
                    quest_value_text (value, text, sizeof (text)));
        }
    }
}

static void
quest_engine_update_live_flag (const char *id, const Value *value)
{
    if (value == NULL)
        return;
    if (strcmp (id, "CAPTAIN_NAME") == 0 && value->type == String) {
        utf8StringCopy ((char *) GLOBAL_SIS (CommanderName),
                sizeof (GLOBAL_SIS (CommanderName)),
                (const char *) (value->string_value != NULL
                ? value->string_value : ""));
        return;
    }
    if (strcmp (id, "SHIP_NAME") == 0 && value->type == String) {
        utf8StringCopy ((char *) GLOBAL_SIS (ShipName),
                sizeof (GLOBAL_SIS (ShipName)),
                (const char *) (value->string_value != NULL
                ? value->string_value : ""));
        return;
    }
    if (value->type != Number)
        return;
    if (strcmp (id, "CREW") == 0) {
        int target = (int) (value->number_value + 0.5);
        if (target < 0)
            target = 0;
        GLOBAL_SIS (CrewEnlisted) = (COUNT) target;
    } else if (strcmp (id, "FUEL") == 0) {
        long target = (long) (value->number_value * FUEL_TANK_SCALE + 0.5);
        DWORD capacity = GetFuelTankCapacity ();
        if (target < 0)
            target = 0;
        if ((DWORD) target > capacity)
            target = (long) capacity;
        GLOBAL_SIS (FuelOnBoard) = (DWORD) target;
    } else if (strcmp (id, "LANDERS") == 0) {
        int target = (int) (value->number_value + 0.5);
        if (target < 0)
            target = 0;
        else if (target > MAX_LANDERS)
            target = MAX_LANDERS;
        if ((COUNT) target != GLOBAL_SIS (NumLanders)) {
            GLOBAL_SIS (NumLanders) = (COUNT) target;
            DrawLanders ();
        }
    } else if (strcmp (id, "RU") == 0) {
        int target = (int) (value->number_value + 0.5);
        if (target < 0)
            target = 0;
        GLOBAL_SIS (ResUnits) = (DWORD) target;
    }
}

static BOOLEAN
quest_is_special_live_flag (const char *id)
{
    static const char *const names[] = {
        "CAPTAIN_NAME", "SHIP_NAME", "CREW", "FUEL", "FUEL_ROOM",
        "LANDERS", "RU", "FLEET_ROOM", "WON_LAST_BATTLE",
        "IN_LAST_BATTLE"
    };
    size_t i;

    if (id == NULL)
        return FALSE;
    for (i = 0; i < sizeof (names) / sizeof (names[0]); i++) {
        if (strcmp (id, names[i]) == 0)
            return TRUE;
    }
    return FALSE;
}

static void
quest_sandbox_flag_key (char *buf, size_t size, const char *name)
{
    snprintf (buf, size, "$p6014.sandbox.flag.%s",
            name != NULL ? name : "");
}

static BOOLEAN
quest_is_place_flag (const char *name)
{
    return name != NULL
            && (strcmp (name, "ERA") == 0
                || strcmp (name, "MAP") == 0
                || strcmp (name, "PLACE") == 0);
}

static void
quest_place_override_key (char *buf, size_t size, const char *name)
{
    snprintf (buf, size, "$p6014.place.%s", name != NULL ? name : "");
}

static BOOLEAN
quest_state_read_value (TzoVM *vmPtr, const char *name, Value *out,
        char *buf, size_t bufSize)
{
    if (vmPtr == NULL || name == NULL || name[0] == '\0' || out == NULL)
        return FALSE;
    if (quest_sandbox_mode) {
        char key[400];
        Value *overlay;
        quest_sandbox_flag_key (key, sizeof key, name);
        overlay = quest_context_get (vmPtr, key);
        if (overlay != NULL) {
            *out = *overlay;
            return TRUE;
        }
    }
    if (quest_is_place_flag (name)) {
        char key[400];
        Value *override;
        quest_place_override_key (key, sizeof key, name);
        override = quest_context_get (vmPtr, key);
        if (override != NULL) {
            *out = *override;
            return TRUE;
        }
        {
            char era[128], map[128], place[128];
            const char *chosen;
            quest_engine_compute_place_flags (era, sizeof era, map,
                    sizeof map, place, sizeof place);
            chosen = strcmp (name, "ERA") == 0 ? era
                    : strcmp (name, "MAP") == 0 ? map : place;
            snprintf (buf, bufSize, "%s", chosen);
            out->type = String;
            out->string_value = buf;
            return TRUE;
        }
    }
    if (quest_engine_read_special_flag (name, out, buf, bufSize))
        return TRUE;
    if (quest_engine_read_generic_flag (name, out, buf, bufSize))
        return TRUE;
    return FALSE;
}

static void
quest_state_default_value (const char *name, Value *out)
{
    struct json_object_s *def;
    struct json_value_s *start;
    struct json_string_s *startStr;
    struct json_number_s *startNum;

    memset (out, 0, sizeof (*out));
    def = quest_flag_def (name);
    if (def != NULL) {
        start = get_object_key_v (def, "start");
        startStr = start != NULL ? json_value_as_string (start) : NULL;
        startNum = start != NULL ? json_value_as_number (start) : NULL;
        if (startStr != NULL) {
            out->type = String;
            out->string_value = startStr->string;
            return;
        }
        if (startNum != NULL) {
            out->type = Number;
            out->number_value = atof (startNum->number);
            return;
        }
        if (start != NULL && json_value_is_true (start)) {
            out->type = Number;
            out->number_value = 1;
            return;
        }
        if (start != NULL && json_value_is_false (start)) {
            out->type = Number;
            out->number_value = 0;
            return;
        }
        {
            const char *kind = quest_flag_kind (name);
            if (kind != NULL && (strcmp (kind, "text") == 0
                    || strcmp (kind, "enum") == 0)) {
                out->type = String;
                out->string_value = "";
                return;
            }
        }
    }
    out->type = String;
    out->string_value = "";
}

static void
quest_state_write_value (TzoVM *vmPtr, const char *name, const Value *value)
{
    if (vmPtr == NULL || name == NULL || name[0] == '\0' || value == NULL)
        return;
    if (quest_is_place_flag (name)) {
        char key[400];
        quest_place_override_key (key, sizeof key, name);
        if (value->type == String)
            quest_context_set_string (vmPtr, key,
                    value->string_value != NULL ? value->string_value : "");
        else
            quest_context_set_number (vmPtr, key, value->number_value);
        return;
    }
    if (quest_sandbox_mode) {
        char key[400];
        quest_sandbox_flag_key (key, sizeof key, name);
        if (value->type == String)
            quest_context_set_string (vmPtr, key,
                    value->string_value != NULL ? value->string_value : "");
        else
            quest_context_set_number (vmPtr, key, value->number_value);
        return;
    }
    if (quest_is_special_live_flag (name)) {
        Value actual;
        char buf[1024];
        quest_engine_update_live_flag (name, value);
        if (quest_engine_read_special_flag (name, &actual, buf, sizeof buf))
            quest_engine_write_prop (name, &actual);
        else
            quest_engine_write_prop (name, value);
        return;
    }
    quest_engine_write_prop (name, value);
}

static void
quest_state_write_string (TzoVM *vmPtr, const char *name, const char *value)
{
    Value v;
    v.type = String;
    v.string_value = (char *) (value != NULL ? value : "");
    v.number_value = 0;
    quest_state_write_value (vmPtr, name, &v);
}

static void
quest_state_write_number (TzoVM *vmPtr, const char *name, double value)
{
    Value v;
    v.type = Number;
    v.string_value = NULL;
    v.number_value = value;
    quest_state_write_value (vmPtr, name, &v);
}

static void
quest_engine_choose_known_value (const char *id, const char *preferred,
        char *out, size_t outSize)
{
    struct json_array_s *values = quest_enum_values (id);
    struct json_array_element_s *elem;

    /* `preferred` may be `out` itself (PLACE): snprintf() from a buffer to
     * itself empties it with glibc. */
    if (preferred != out)
        snprintf (out, outSize, "%s", preferred != NULL ? preferred : "");
    if (values == NULL)
        return;
    for (elem = values->start; elem != NULL; elem = elem->next) {
        struct json_string_s *s = json_value_as_string (elem->value);
        if (s != NULL && preferred != NULL
                && strcmp (s->string, preferred) == 0)
            return;
    }
    /* Preferred value is not allowed; fall back to the first string value. */
    for (elem = values->start; elem != NULL; elem = elem->next) {
        struct json_string_s *s = json_value_as_string (elem->value);
        if (s != NULL) {
            snprintf (out, outSize, "%s", s->string);
            return;
        }
    }
}

static void
quest_upper_ident (const char *src, char *dst, size_t dstSize)
{
    size_t i = 0;

    if (src == NULL)
        src = "";
    while (*src != '\0' && i + 1 < dstSize) {
        unsigned char c = (unsigned char) *src++;
        if (isalnum (c))
            dst[i++] = (char) toupper (c);
        else if (i > 0 && dst[i - 1] != '_')
            dst[i++] = '_';
    }
    while (i > 0 && dst[i - 1] == '_')
        i--;
    dst[i] = '\0';
}

static BOOLEAN
quest_lookup_place (const char *starId, const char *bodyId,
        char *out, size_t outSize)
{
    struct json_array_s *places;
    struct json_array_element_s *elem;
    const char *starOnly = NULL;

    if (quest_convpack == NULL)
        return FALSE;
    places = get_object_key_as_array (quest_convpack, "places");
    if (places == NULL)
        return FALSE;
    for (elem = places->start; elem != NULL; elem = elem->next) {
        struct json_object_s *place = json_value_as_object (elem->value);
        struct json_string_s *id, *star, *body;
        if (place == NULL)
            continue;
        id = get_object_key_as_string (place, "id");
        star = get_object_key_as_string (place, "star");
        body = get_object_key_as_string (place, "body");
        if (star == NULL || strcmp (star->string, starId) != 0)
            continue;
        if (bodyId != NULL && body != NULL && strcmp (body->string, bodyId) == 0) {
            snprintf (out, outSize, "%s", id != NULL ? id->string : "");
            return TRUE;
        }
        if ((body == NULL || body->string[0] == '\0')
                && (bodyId == NULL || bodyId[0] == '\0'))
            starOnly = id != NULL ? id->string : NULL;
        if (id != NULL && strcmp (id->string, starId) == 0 && starOnly == NULL)
            starOnly = id->string;
    }
    if (starOnly != NULL) {
        snprintf (out, outSize, "%s", starOnly);
        return TRUE;
    }
    return FALSE;
}

/* Fall back to this pack's declared home (convpack.home, per era with
 * "*" as the wildcard) when no named place matched: on its body is
 * HOMEWORLD, anywhere else around its star is HOME_SYSTEM. */
static BOOLEAN
quest_lookup_home (const char *era, const char *starId, const char *bodyId,
        char *out, size_t outSize)
{
    struct json_object_s *home, *entry;
    struct json_string_s *star, *body;

    if (quest_convpack == NULL)
        return FALSE;
    home = get_object_key_as_object (quest_convpack, "home");
    if (home == NULL)
        return FALSE;
    entry = get_object_key_as_object (home, (char *) era);
    if (entry == NULL)
        entry = get_object_key_as_object (home, (char *) "*");
    if (entry == NULL)
        return FALSE;
    star = get_object_key_as_string (entry, "star");
    if (star == NULL || strcmp (star->string, starId) != 0)
        return FALSE;
    body = get_object_key_as_string (entry, "body");
    if (body != NULL && body->string[0] != '\0') {
        if (bodyId != NULL && strcmp (body->string, bodyId) == 0)
            snprintf (out, outSize, "%s", "HOMEWORLD");
        else
            snprintf (out, outSize, "%s", "HOME_SYSTEM");
    } else {
        snprintf (out, outSize, "%s", "HOMEWORLD");
    }
    return TRUE;
}

static void
quest_engine_compute_place_flags (char *era, size_t eraSize,
        char *map, size_t mapSize, char *place, size_t placeSize)
{
    char starName[128], starId[128], bodyId[128];
    const char *preferredPlace = "OPEN_SPACE";

    quest_engine_choose_known_value ("ERA", "PRESENT", era, eraSize);
    quest_engine_choose_known_value ("MAP",
            inQuasiSpace () ? "QUASISPACE" : "TRUESPACE",
            map, mapSize);

    if (LOBYTE (GLOBAL (CurrentActivity)) != IN_HYPERSPACE
            && LOBYTE (GLOBAL (CurrentActivity)) != IN_QUASISPACE
            && CurStarDescPtr != NULL) {
        unsigned bodyIndex = 0;
        starName[0] = '\0';
        GetClusterName (CurStarDescPtr, (UNICODE *) starName);
        quest_upper_ident (starName, starId, sizeof (starId));
        if (GLOBAL (ip_planet) > 0)
            bodyIndex = (unsigned) GLOBAL (ip_planet);
        else if (pSolarSysState != NULL && pSolarSysState->InOrbit
                && pSolarSysState->pOrbitalDesc != NULL
                && !worldIsMoon (pSolarSysState,
                        pSolarSysState->pOrbitalDesc))
            bodyIndex = (unsigned) (planetIndex (pSolarSysState,
                    pSolarSysState->pOrbitalDesc) + 1);
        if (bodyIndex > 0) {
            snprintf (bodyId, sizeof (bodyId), "%s_P%u", starId, bodyIndex);
            if (!quest_lookup_place (starId, bodyId, place, placeSize)) {
                if (!quest_lookup_place (starId, NULL, place, placeSize)
                        && !quest_lookup_home (era, starId, bodyId, place,
                                placeSize))
                    snprintf (place, placeSize, "%s", "ELSEWHERE");
            }
        } else if (!quest_lookup_place (starId, NULL, place, placeSize)
                && !quest_lookup_home (era, starId, NULL, place, placeSize))
            snprintf (place, placeSize, "%s", "ELSEWHERE");
        preferredPlace = place;
    }
    quest_engine_choose_known_value ("PLACE", preferredPlace,
            place, placeSize);
}

static void
quest_engine_update_place_flags (TzoVM *vmPtr)
{
    char era[128], map[128], place[128];
    (void) vmPtr;
    quest_engine_compute_place_flags (era, sizeof era, map, sizeof map,
            place, sizeof place);
#ifdef P6014_CAMPAIGN
    p6014_log ("QuestVM: place era=%s map=%s place=%s", era, map, place);
#else
    log_add (log_Info, "QuestVM: place era=%s map=%s place=%s",
            era, map, place);
#endif
}

static void
ResponseHandler (RESPONSE_REF R)
{
    log_add (log_Info, "QuestVM: ResponseHandler R=%d", (int) R);
    if (vm == NULL)
        return;

    _push (vm, makeNumber ((double) R));
    run (vm);
    if (vm->failed) {
        quest_report_vm_error (vm);
        EndCommConversationAfterTracks ();
    }
    log_add (log_Info, "QuestVM: ResponseHandler done");
}

void
emit (TzoVM *vmPtr)
{
    Value v = _pop (vmPtr);
    char *text;
    const char *clip = "p6014-voice.ogg";

    /* A voiced line queued by _npcPhrase/_npcPhraseTs owns the subtitles for
     * this line; the page emits between _convpackLineStart/End are skipped. */
    if (quest_line_voice_owns_emit)
        return;

    text = asString (v);
    if (text == NULL)
        text = "";
    {
        char *clean = quest_unescape_text (text);
        SpliceTrackData ((UNICODE *) clip,
                (UNICODE *) (clean != NULL ? clean : text), NULL, NULL,
                quest_page_presentation_snapshot ());
        free (clean);
    }
}

static void
quest_line_start (TzoVM *vmPtr)
{
    (void) vmPtr;
    quest_line_voice_owns_emit = FALSE;
}

static void
quest_line_end (TzoVM *vmPtr)
{
    (void) vmPtr;
    quest_line_voice_owns_emit = FALSE;
}

static void
quest_npc_phrase_signal (TzoVM *vmPtr, BOOLEAN withTimestamp)
{
    char *clip, *text, *timestamp = NULL;
    int top = vmPtr->stackSize;
    Value *clipVal, *textVal, *tsVal = NULL;

    if (withTimestamp) {
        if (top < 3)
            return;
        tsVal = &vmPtr->stack[top - 1];
        textVal = &vmPtr->stack[top - 2];
        clipVal = &vmPtr->stack[top - 3];
    } else {
        if (top < 2)
            return;
        textVal = &vmPtr->stack[top - 1];
        clipVal = &vmPtr->stack[top - 2];
    }

    clip = asString (*clipVal);
    text = asString (*textVal);
    if (tsVal != NULL)
        timestamp = asString (*tsVal);
    if (clip == NULL || clip[0] == '\0' || text == NULL)
        return;

    /* Fallback A: missing/empty clip keeps the per-page emit path so text
     * still displays with p6014-voice.ogg (silent subtitles). */
    if (quest_debug_active) {
        quest_trace ("VOICE %s%s%s", clip,
                timestamp != NULL ? " ts=" : "",
                timestamp != NULL ? timestamp : "");
        return;
    }
    if (!fileExists2 (contentDir, clip)) {
        log_add (log_Info,
                "QuestVM: voice clip '%s' missing; using page text", clip);
        quest_trace ("voice clip '%s' missing; page text fallback", clip);
        return;
    }

    {
        char *clean = quest_unescape_text (text);
        SpliceTrackData ((UNICODE *) clip,
                (UNICODE *) (clean != NULL ? clean : text),
                timestamp != NULL ? (UNICODE *) timestamp : NULL, NULL,
                quest_page_presentation_snapshot ());
        free (clean);
    }
    quest_line_voice_owns_emit = TRUE;
}

static void
npcPhraseSignal (TzoVM *vmPtr)
{
    quest_npc_phrase_signal (vmPtr, FALSE);
}

static void
npcPhraseTsSignal (TzoVM *vmPtr)
{
    quest_npc_phrase_signal (vmPtr, TRUE);
}

static void
playModSignal (TzoVM *vmPtr)
{
    Value *arg;
    char *path;
    MUSIC_REF loaded;

    if (vmPtr->stackSize < 1)
        return;
    arg = &vmPtr->stack[vmPtr->stackSize - 1];
    path = asString (*arg);
    if (path == NULL || path[0] == '\0')
        return;
    if (quest_debug_active) {
        quest_trace ("MUSIC %s%s", path,
                quest_sandbox_mode ? " (sandbox: ignored)" : "");
        return;
    }

    loaded = LoadMusicFile (path);
    if (loaded == NULL) {
        log_add (log_Warning,
                "QuestVM: could not load pack music '%s'; using base comm music",
                path);
        if (quest_pack_music == NULL)
            CommData.TzoOwnsMusic = FALSE;
        return;
    }
    if (quest_pack_music != NULL)
        DestroyMusic (quest_pack_music);
    quest_pack_music = loaded;
    CommData.TzoOwnsMusic = TRUE;
    PlayMusic (quest_pack_music, TRUE, 1);
    SetMusicVolume (BACKGROUND_VOL);
#ifdef P6014_CAMPAIGN
    p6014_log ("QuestVM: music '%s'", path);
#else
    log_add (log_Info, "QuestVM: music '%s'", path);
#endif
}

/* -------------------------------------------------------------------------
 * Debug convpack shell session
 * ---------------------------------------------------------------------- */

static void
quest_debug_reset_lists (void)
{
    int i;

    for (i = 0; i < quest_debug_page_count; i++)
        free (quest_debug_pages[i]);
    free (quest_debug_pages);
    quest_debug_pages = NULL;
    quest_debug_page_count = 0;
    quest_debug_page_cap = 0;
    for (i = 0; i < quest_debug_response_count; i++)
        free (quest_debug_response_labels[i]);
    free (quest_debug_response_labels);
    free (quest_debug_response_pcs);
    quest_debug_response_labels = NULL;
    quest_debug_response_pcs = NULL;
    quest_debug_response_count = 0;
    quest_debug_response_cap = 0;
}

static void
quest_debug_add_page (const char *text)
{
    char *copy;
    size_t len;

    if (text == NULL)
        text = "";
    if (quest_debug_page_count == quest_debug_page_cap) {
        int newCap = quest_debug_page_cap ? quest_debug_page_cap * 2 : 64;
        quest_debug_pages = realloc (quest_debug_pages,
                (size_t) newCap * sizeof (*quest_debug_pages));
        quest_debug_page_cap = newCap;
    }
    copy = strdup (text);
    len = strlen (copy);
    /* Compiler appends a newline to each page; keep the debug transcript tidy. */
    while (len > 0 && (copy[len - 1] == '\n' || copy[len - 1] == '\r'))
        copy[--len] = '\0';
    quest_debug_pages[quest_debug_page_count++] = copy;
}

static void
quest_debug_add_response (int pc, const char *label)
{
    if (quest_debug_response_count == quest_debug_response_cap) {
        int newCap = quest_debug_response_cap
                ? quest_debug_response_cap * 2 : 16;
        quest_debug_response_labels = realloc (
                quest_debug_response_labels,
                (size_t) newCap * sizeof (*quest_debug_response_labels));
        quest_debug_response_pcs = realloc (quest_debug_response_pcs,
                (size_t) newCap * sizeof (*quest_debug_response_pcs));
        quest_debug_response_cap = newCap;
    }
    quest_debug_response_labels[quest_debug_response_count] =
            strdup (label != NULL ? label : "");
    quest_debug_response_pcs[quest_debug_response_count] = pc;
    quest_debug_response_count++;
}

static void
quest_debug_clear_responses (void)
{
    int i;
    for (i = 0; i < quest_debug_response_count; i++)
        free (quest_debug_response_labels[i]);
    quest_debug_response_count = 0;
}

static void
debugEmit (TzoVM *vmPtr)
{
    Value v = _pop (vmPtr);
    char *text = asString (v);
    char *clean = quest_unescape_text (text != NULL ? text : "");

    quest_debug_add_page (clean != NULL ? clean : "");
    free (clean);
}

static void
debugResponse (TzoVM *vmPtr)
{
    Value pcVal = _pop (vmPtr);
    Value labelVal = _pop (vmPtr);
    char *label = asString (labelVal);

    quest_debug_add_response ((int) pcVal.number_value,
            label != NULL ? label : "");
}

static void
debugGetResponse (TzoVM *vmPtr)
{
    if (vmPtr != NULL)
        vmPtr->running = 0;
    quest_debug_paused = TRUE;
}

static void
debugExitQ (TzoVM *vmPtr)
{
    if (vmPtr != NULL) {
        vmPtr->running = 0;
        vmPtr->exited = 1;
    }
    quest_debug_ended = TRUE;
}

static void debugNpcPhraseSignal (TzoVM *vmPtr)
{
    (void) vmPtr;
    quest_trace ("VOICE (debug shell)");
}

static void debugNpcPhraseTsSignal (TzoVM *vmPtr)
{
    (void) vmPtr;
    quest_trace ("VOICE TS (debug shell)");
}

static void
quest_debug_finish_run (void)
{
    if (vm != NULL && vm->failed) {
        char line[320];
        quest_report_vm_error (vm);
        snprintf (line, sizeof (line), "VM error: %s",
                vm->error[0] != '\0' ? vm->error : "unknown VM error");
        quest_debug_add_page (line);
        snprintf (quest_debug_error, sizeof (quest_debug_error), "%s",
                vm->error[0] != '\0' ? vm->error : "unknown VM error");
        quest_debug_paused = FALSE;
        quest_debug_ended = TRUE;
        return;
    }
    if (quest_debug_paused)
        return;
    if (!quest_debug_ended)
        quest_debug_ended = TRUE;
}

BOOLEAN
questmarkDebugBegin (const char *bytecodeFile, const char *label,
        BOOLEAN sandbox)
{
    if (quest_debug_active) {
        snprintf (quest_debug_error, sizeof (quest_debug_error),
                "a debug conversation is already active");
        return FALSE;
    }
    if (vm != NULL) {
        snprintf (quest_debug_error, sizeof (quest_debug_error),
                "cannot debug-play while a QuestVM conversation is active");
        return FALSE;
    }
    quest_debug_error[0] = '\0';
    quest_debug_context_reset ();
    snprintf (quest_debug_label, sizeof (quest_debug_label), "%s",
            label != NULL ? label : bytecodeFile);
    quest_sandbox_mode = sandbox;
    quest_debug_reset_lists ();
    quest_debug_ended = FALSE;
    quest_debug_paused = FALSE;
    if (!quest_load_vm (bytecodeFile, TRUE, NULL)) {
        snprintf (quest_debug_error, sizeof (quest_debug_error),
                "could not load '%s'",
                bytecodeFile != NULL ? bytecodeFile : "(null)");
        quest_trace ("debug load FAILED: %s", bytecodeFile);
        return FALSE;
    }
    quest_debug_context_snapshot_start ();
    quest_debug_active = TRUE;
    quest_trace ("debug begin %s [%s]", bytecodeFile,
            sandbox ? "sandbox" : "LIVE");
    return TRUE;
}

void
questmarkDebugRun (void)
{
    if (!quest_debug_active || vm == NULL)
        return;
    quest_debug_paused = FALSE;
    if (!quest_debug_ended)
        run (vm);
    quest_debug_finish_run ();
}

BOOLEAN
questmarkDebugIsActive (void)
{
    return quest_debug_active;
}

BOOLEAN
questmarkDebugEnded (void)
{
    return quest_debug_ended;
}

BOOLEAN
questmarkDebugPaused (void)
{
    return quest_debug_paused;
}

int
questmarkDebugMenuCount (void)
{
    return quest_debug_response_count;
}

const char *
questmarkDebugMenuLabel (int index)
{
    if (index < 0 || index >= quest_debug_response_count)
        return "";
    return quest_debug_response_labels[index];
}

void
questmarkDebugSelect (int index)
{
    int pc;

    if (!quest_debug_active || vm == NULL || !quest_debug_paused
            || index < 0 || index >= quest_debug_response_count)
        return;
    pc = quest_debug_response_pcs[index];
    quest_debug_clear_responses ();
    quest_debug_paused = FALSE;
    _push (vm, makeNumber ((double) pc));
    run (vm);
    quest_debug_finish_run ();
}

int
questmarkDebugPageCount (void)
{
    return quest_debug_page_count;
}

const char *
questmarkDebugPage (int index)
{
    if (index < 0 || index >= quest_debug_page_count)
        return "";
    return quest_debug_pages[index];
}

const char *
questmarkDebugLabel (void)
{
    return quest_debug_label;
}

const char *
questmarkDebugError (void)
{
    return quest_debug_error;
}

void
questmarkDebugSetError (const char *message)
{
    snprintf (quest_debug_error, sizeof (quest_debug_error), "%s",
            message != NULL ? message : "");
}

void
questmarkDebugEnd (void)
{
    if (!quest_debug_active)
        return;
    quest_trace ("debug end %s%s", quest_debug_label,
            quest_sandbox_mode ? " [sandbox]" : " [LIVE]");
    uninit_questmark ();
    quest_debug_reset_lists ();
    quest_debug_active = FALSE;
    quest_debug_ended = FALSE;
    quest_debug_paused = FALSE;
    quest_sandbox_mode = FALSE;
    quest_debug_label[0] = '\0';
}

BOOLEAN
questmarkDebugSandbox (void)
{
    return quest_sandbox_mode;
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
    {
        char *clean = quest_unescape_text (text);
        SpliceTrackData ((UNICODE *) clip,
                (UNICODE *) (clean != NULL ? clean : text), NULL, NULL,
                quest_page_presentation_snapshot ());
        free (clean);
    }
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
    {
        char *clean = quest_unescape_text (text);
        SpliceTrackData ((UNICODE *) clip,
                (UNICODE *) (clean != NULL ? clean : text),
                (UNICODE *) ts, NULL,
                quest_page_presentation_snapshot ());
        free (clean);
    }
}

void
response (TzoVM *vmPtr)
{
    Value pcVal = _pop (vmPtr);   /* number */
    Value labelVal = _pop (vmPtr); /* string */
    int pc = (int) pcVal.number_value;
    /* DoResponsePhrase keeps ConstructStr until the menu is shown; copy it
     * into the VM arena (asString may return a reusable number buffer). */
    char *label = tzo_string (vmPtr, asString (labelVal)).string_value;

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
    if (!quest_sandbox_mode) {
        setSegue (quest_ending_segue_override >= 0
                ? (Segue) quest_ending_segue_override : Segue_peace);
        GLOBAL (CurrentActivity) &= ~START_ENCOUNTER;
    } else {
        quest_trace ("sandbox: skipped exit segue");
    }
    EndCommConversationAfterTracks ();
    vmPtr->running = 0;
    vmPtr->exited = 1;
}

void
getCaptainName (TzoVM *vmPtr)
{
    _push (vmPtr, tzo_string (vmPtr, GLOBAL_SIS (CommanderName)));
}

void
getShipName (TzoVM *vmPtr)
{
    _push (vmPtr, tzo_string (vmPtr, GLOBAL_SIS (ShipName)));
}

void
addEscortShips (TzoVM *vmPtr)
{
    Value countVal = _pop (vmPtr);
    Value raceVal = _pop (vmPtr);
    COUNT numShips = (COUNT) countVal.number_value;
    COUNT raceID = (COUNT) raceVal.number_value;
    COUNT added;

    if (quest_sandbox_mode) {
        quest_trace ("sandbox: skipped addEscortShips");
        _push (vmPtr, makeNumber (0.0));
        return;
    }
    added = AddEscortShips (raceID, numShips);
    _push (vmPtr, makeNumber ((double) added));
}

void
setSegueQ (TzoVM *vmPtr)
{
    Value v = _pop (vmPtr);
    if (quest_sandbox_mode) {
        quest_trace ("sandbox: skipped setSegue");
        return;
    }
    setSegue ((Segue) (int) v.number_value);
}

void
getSegueQ (TzoVM *vmPtr)
{
    _push (vmPtr, makeNumber ((double) getSegue ()));
}

void
propGet (TzoVM *vmPtr)
{
    Value v = _pop (vmPtr);
    char *name = asString (v);
    DWORD val = 0;

    if (name != NULL)
        val = getGameStateUint (name);

    _push (vmPtr, makeNumber ((double) val));
}

void
propSet (TzoVM *vmPtr)
{
    Value val = _pop (vmPtr);
    Value nameVal = _pop (vmPtr);
    char *name = asString (nameVal);

    if (name != NULL) {
        if (quest_sandbox_mode) {
            quest_trace ("sandbox: skipped propSet %s", name);
            return;
        }
        setGameStateUint (name, (DWORD) val.number_value);
    }
}

void
sisAddCrew (TzoVM *vmPtr)
{
    Value v = _pop (vmPtr);
    int delta = (int) v.number_value;
    COUNT oldCrew = GLOBAL_SIS (CrewEnlisted);

    if (quest_sandbox_mode) {
        quest_trace ("sandbox: skipped sisAddCrew");
        _push (vmPtr, makeNumber (0.0));
        return;
    }
    DeltaSISGauges (delta, 0, 0);

    _push (vmPtr, makeNumber ((double) (GLOBAL_SIS (CrewEnlisted) - oldCrew)));
}

void
sisAddFuel (TzoVM *vmPtr)
{
    Value v = _pop (vmPtr);
    int delta = (int) v.number_value;
    COUNT oldFuel = GLOBAL_SIS (FuelOnBoard);

    if (quest_sandbox_mode) {
        quest_trace ("sandbox: skipped sisAddFuel");
        _push (vmPtr, makeNumber (0.0));
        return;
    }
    DeltaSISGauges (0, delta, 0);

    _push (vmPtr, makeNumber ((double) (GLOBAL_SIS (FuelOnBoard) - oldFuel)));
}

void
sisAddLanders (TzoVM *vmPtr)
{
    Value v = _pop (vmPtr);
    int delta = (int) v.number_value;
    int oldCount = GLOBAL_SIS (NumLanders);
    int newCount = oldCount + delta;

    if (quest_sandbox_mode) {
        quest_trace ("sandbox: skipped sisAddLanders");
        _push (vmPtr, makeNumber (0.0));
        return;
    }
    if (newCount < 0)
        newCount = 0;
    else if (newCount > MAX_LANDERS)
        newCount = MAX_LANDERS;

    if (newCount != oldCount) {
        GLOBAL_SIS (NumLanders) = newCount;
        DrawLanders ();
    }

    _push (vmPtr, makeNumber ((double) (newCount - oldCount)));
}

void
sisAddResUnits (TzoVM *vmPtr)
{
    Value v = _pop (vmPtr);
    int delta = (int) v.number_value;
    COUNT oldRes = GLOBAL_SIS (ResUnits);

    if (quest_sandbox_mode) {
        quest_trace ("sandbox: skipped sisAddResUnits");
        _push (vmPtr, makeNumber (0.0));
        return;
    }
    DeltaSISGauges (0, 0, delta);

    _push (vmPtr, makeNumber ((double) (GLOBAL_SIS (ResUnits) - oldRes)));
}

void
sisGetCrew (TzoVM *vmPtr)
{
    _push (vmPtr, makeNumber ((double) GLOBAL_SIS (CrewEnlisted)));
}

void
sisGetFuel (TzoVM *vmPtr)
{
    _push (vmPtr, makeNumber ((double) GLOBAL_SIS (FuelOnBoard)));
}

void
sisGetLanders (TzoVM *vmPtr)
{
    _push (vmPtr, makeNumber ((double) GLOBAL_SIS (NumLanders)));
}

void
sisGetResUnits (TzoVM *vmPtr)
{
    _push (vmPtr, makeNumber ((double) GLOBAL_SIS (ResUnits)));
}

void
sisTotalElementMass (TzoVM *vmPtr)
{
    _push (vmPtr, makeNumber ((double) GLOBAL_SIS (TotalElementMass)));
}

void
syreenSellMinerals (TzoVM *vmPtr)
{
    COUNT i;
    COUNT total = 0;

    if (quest_sandbox_mode) {
        quest_trace ("sandbox: skipped syreenSellMinerals");
        _push (vmPtr, makeNumber (0.0));
        return;
    }
    for (i = 0; i < NUM_ELEMENT_CATEGORIES; ++i) {
        COUNT amount = GLOBAL_SIS (ElementAmounts[i]);
        if (amount != 0) {
            total += amount * GLOBAL (ElementWorth[i]);
            GLOBAL_SIS (ElementAmounts[i]) = 0;
            GLOBAL_SIS (TotalElementMass) -= amount;
        }
    }

    DeltaSISGauges (0, 0, total);
    _push (vmPtr, makeNumber ((double) total));
}

void
raceSetAllied (TzoVM *vmPtr)
{
    Value flagVal = _pop (vmPtr);
    Value raceVal = _pop (vmPtr);

    if (quest_sandbox_mode) {
        quest_trace ("sandbox: skipped raceSetAllied");
        return;
    }
    SetRaceAllied ((RACE_ID) (int) raceVal.number_value,
            flagVal.number_value != 0.0);
}

void
startSphereTrackingQ (TzoVM *vmPtr)
{
    Value raceVal = _pop (vmPtr);

    if (quest_sandbox_mode) {
        quest_trace ("sandbox: skipped startSphereTracking");
        return;
    }
    StartSphereTracking ((RACE_ID) (int) raceVal.number_value);
}

void
curStarIndex (TzoVM *vmPtr)
{
    COUNT idx = -1;

    if (CurStarDescPtr != NULL)
        idx = CurStarDescPtr->Index;

    _push (vmPtr, makeNumber ((double) idx));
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
        _push (vmPtr, tzo_string (vmPtr, prime_text));
        return;
    }

    COUNT plot_id = PlotIdStrToIndex (plot_name);
    if (plot_id >= NUM_PLOTS) {
        _push (vmPtr, tzo_string (vmPtr, prime_text));
        return;
    }

    char dialog[256];
    snprintf (dialog, sizeof (dialog), "%05.1f : %05.1f",
            (float) plot_map[plot_id].star_pt.x / 10,
            (float) plot_map[plot_id].star_pt.y / 10);
    _push (vmPtr, tzo_string (vmPtr, dialog));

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
        _push (vmPtr, tzo_string (vmPtr, prime_text));
        return;
    }

    COUNT plot_id = PlotIdStrToIndex (plot_name);
    if (plot_id >= NUM_PLOTS) {
        _push (vmPtr, tzo_string (vmPtr, prime_text));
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

    _push (vmPtr, tzo_string (vmPtr, dialog));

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
        _push (vmPtr, tzo_string (vmPtr, prime_text));
        return;
    }

    COUNT plot_id = PlotIdStrToIndex (plot_name);
    if (plot_id >= NUM_PLOTS) {
        _push (vmPtr, tzo_string (vmPtr, prime_text));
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

    _push (vmPtr, tzo_string (vmPtr, dialog));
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
        _push (vmPtr, tzo_string (vmPtr, prime_text));
        return;
    }

    COUNT plot_id = PlotIdStrToIndex (plot_name);
    if (plot_id >= NUM_PLOTS) {
        _push (vmPtr, tzo_string (vmPtr, prime_text));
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

    _push (vmPtr, tzo_string (vmPtr, dialog));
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
        _push (vmPtr, tzo_string (vmPtr, prime_text));
        return;
    }

    _push (vmPtr, tzo_string (vmPtr, seed_text));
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
        _push (vmPtr, tzo_string (vmPtr, prime_text));
        return;
    }

    _push (vmPtr, tzo_string (vmPtr, ""));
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

    _push (vmPtr, tzo_string (vmPtr, ""));
}

void
isInOuttakes (TzoVM *vmPtr)
{
    BOOLEAN result = (LOBYTE (GLOBAL (CurrentActivity)) == WON_LAST_BATTLE);
    _push (vmPtr, makeNumber (result ? 1.0 : 0.0));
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
    _push (vmPtr, makeNumber (0.0));
}

void
freeEscortSlots (TzoVM *vmPtr)
{
    _push (vmPtr, makeNumber ((double) GetFreeEscortSlots ()));
}

void
clockGetYearOffset (TzoVM *vmPtr)
{
    _push (vmPtr, makeNumber ((double) (GLOBAL (GameClock.year_index) - START_YEAR)));
}

void
clockGetMonth (TzoVM *vmPtr)
{
    _push (vmPtr, makeNumber ((double) GLOBAL (GameClock.month_index)));
}

void
clockGetDay (TzoVM *vmPtr)
{
    _push (vmPtr, makeNumber ((double) GLOBAL (GameClock.day_index)));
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
        _push (vmPtr, makeNumber (-1.0));
        return;
    }

    if (quest_sandbox_mode) {
        quest_trace ("sandbox: skipped eventAddAbsolute");
        _push (vmPtr, makeNumber (0.0));
        return;
    }
    eventNum = eventIdStrToNum (eventId);
    if (eventNum < 0) {
        _push (vmPtr, makeNumber (-1.0));
        return;
    }

    {
        HEVENT event = AddEvent (ABSOLUTE_EVENT, (COUNT) monthVal.number_value,
                (COUNT) dayVal.number_value, (COUNT) yearVal.number_value,
                (BYTE) eventNum);
        _push (vmPtr, makeNumber (event == NULL ? -1.0 : 0.0));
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
        _push (vmPtr, makeNumber (-1.0));
        return;
    }

    if (quest_sandbox_mode) {
        quest_trace ("sandbox: skipped eventAddRelative");
        _push (vmPtr, makeNumber (0.0));
        return;
    }
    eventNum = eventIdStrToNum (eventId);
    log_add (log_Info,"QuestVM: event '%s' -> num %d", eventId, eventNum);
    if (eventNum < 0) {
        _push (vmPtr, makeNumber (-1.0));
        return;
    }

    {
        HEVENT event = AddEvent (RELATIVE_EVENT, (COUNT) monthsVal.number_value,
                (COUNT) daysVal.number_value, (COUNT) yearsVal.number_value,
                (BYTE) eventNum);
        _push (vmPtr, makeNumber (event == NULL ? -1.0 : 0.0));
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
        /* Debug/sandbox scripts live outside the content tree as ordinary
         * filesystem paths; fall back to stdio for those. */
        FILE *fp = fopen (fileName, "rb");
        if (fp == NULL) {
            log_add (log_Error,
                    "QuestVM: unable to open bytecode file '%s'.",
                    fileName);
            return NULL;
        }
        if (fseek (fp, 0, SEEK_END) != 0) {
            fclose (fp);
            return NULL;
        }
        size = ftell (fp);
        if (size < 0 || fseek (fp, 0, SEEK_SET) != 0) {
            fclose (fp);
            return NULL;
        }
        buf = malloc (size + 1);
        if (buf == NULL) {
            fclose (fp);
            return NULL;
        }
        if (fread (buf, 1, size, fp) != (size_t) size) {
            log_add (log_Error, "QuestVM: read error for '%s'.", fileName);
            free (buf);
            fclose (fp);
            return NULL;
        }
        buf[size] = '\0';
        fclose (fp);
        root = json_parse (buf, (size_t) size);
        free (buf);
        if (root == NULL)
            log_add (log_Error, "QuestVM: JSON parse failed for '%s'.",
                    fileName);
        return root;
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

static BOOLEAN
quest_load_vm (const char *bytecodeFile, BOOLEAN debugHandlers,
        BOOLEAN *ownsMusic)
{
    struct json_value_s *root;
    struct json_object_s *rootObj;
    struct json_array_s *program;
    struct json_object_s *labels;

    if (ownsMusic != NULL)
        *ownsMusic = FALSE;
    if (bytecodeFile == NULL)
        return FALSE;
    if (vm != NULL) {
        log_add (log_Warning,
                "QuestVM: a VM is already active; cannot load '%s'.",
                bytecodeFile);
        return FALSE;
    }

    vm = createTzoVM ();
    initRuntime (vm);

    registerForeignFunction (vm, "emit",
            (void *) (debugHandlers ? debugEmit : emit));
    registerForeignFunction (vm, "exit",
            (void *) (debugHandlers ? debugExitQ : exitQ));
    registerForeignFunction (vm, "debugLog", (void *) debugLog);
    registerForeignFunction (vm, "npcPhrase", (void *) npcPhrase);
    registerForeignFunction (vm, "npcPhraseTs", (void *) npcPhraseTs);
    registerForeignFunction (vm, "response",
            (void *) (debugHandlers ? debugResponse : response));
    registerForeignFunction (vm, "getResponse",
            (void *) (debugHandlers ? debugGetResponse : getresponse));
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

    /* Conversation Pack signals (questmark-convpack format 1.0). */
    registerForeignFunction (vm, "_convpackFillText", (void *) convpackFillText);
    registerForeignFunction (vm, "_convpackCompare", (void *) convpackCompare);
    registerForeignFunction (vm, "_convpackLog", (void *) convpackLog);
    registerForeignFunction (vm, "_convpackAction", (void *) convpackAction);
    registerForeignFunction (vm, "_convpackLineStart", (void *) quest_line_start);
    registerForeignFunction (vm, "_convpackLineEnd", (void *) quest_line_end);
    registerForeignFunction (vm, "_npcPhrase",
            (void *) (debugHandlers ? debugNpcPhraseSignal : npcPhraseSignal));
    registerForeignFunction (vm, "_npcPhraseTs",
            (void *) (debugHandlers ? debugNpcPhraseTsSignal : npcPhraseTsSignal));
    registerForeignFunction (vm, "_playMod", (void *) playModSignal);
    registerForeignFunction (vm, "_showPortrait",
            (void *) quest_signal_set_speaker);
    registerForeignFunction (vm, "_setSpeaker",
            (void *) quest_signal_set_speaker);
    registerForeignFunction (vm, "_setSpeakerTextLayout",
            (void *) quest_signal_set_text_layout);
    registerForeignFunction (vm, "_setFont",
            (void *) quest_signal_set_font);
    registerForeignFunction (vm, "_requireFlag",
            (void *) quest_signal_require_flag);
    registerForeignFunction (vm, "_requireAction",
            (void *) quest_signal_require_action);
    registerForeignFunction (vm, "_CHANGE_SPHERE",
            (void *) quest_signal_change_sphere);
    registerForeignFunction (vm, "flagGet", (void *) flagGet);
    registerForeignFunction (vm, "flagSet", (void *) flagSet);
    registerForeignFunction (vm, "flagHas", (void *) flagHas);
    registerForeignFunction (vm, "flagDel", (void *) flagDel);

    root = loadQuestFileGetJSON (bytecodeFile);
    if (root == NULL) {
        log_add (log_Error, "QuestVM: could not load '%s'; conversation will "
                "not run.", bytecodeFile);
        snprintf (quest_debug_error, sizeof (quest_debug_error),
                "could not load '%s'", bytecodeFile);
        destroyTzoVM (vm);
        vm = NULL;
        return FALSE;
    }
    log_add (log_Info, "QuestVM: loaded bytecode from '%s'.", bytecodeFile);
    quest_active_speaker[0] = '\0';
    quest_active_font[0] = '\0';
    quest_page_presentations_reset ();

    rootObj = json_value_as_object (root);
    if (rootObj == NULL || get_object_key_as_array (rootObj, "programList") == NULL) {
        log_add (log_Error,
                "QuestVM: invalid QuestVM bytecode in '%s' (missing programList).",
                bytecodeFile);
        snprintf (quest_debug_error, sizeof (quest_debug_error),
                "invalid bytecode in '%s' (missing programList)", bytecodeFile);
        free (root);
        destroyTzoVM (vm);
        vm = NULL;
        return FALSE;
    }
    quest_root = root;
    quest_convpack = get_object_key_as_object (rootObj, "convpack");
    quest_pack_prefix[0] = '\0';
    quest_ending_segue_override = -1;
    quest_line_voice_owns_emit = FALSE;
    if (quest_convpack != NULL) {
        struct json_object_s *packObj =
                get_object_key_as_object (quest_convpack, "pack");
        struct json_string_s *packId = packObj != NULL
                ? get_object_key_as_string (packObj, "id") : NULL;
        struct json_object_s *display =
                get_object_key_as_object (quest_convpack, "display");
        struct json_string_s *music = display != NULL
                ? get_object_key_as_string (display, "music") : NULL;
        if (packId != NULL)
            snprintf (quest_pack_prefix, sizeof (quest_pack_prefix),
                    "$convpack.%s.", packId->string);
        if (ownsMusic != NULL && music != NULL
                && music->string != NULL && music->string[0] != '\0')
            *ownsMusic = TRUE;
        log_add (log_Info, "QuestVM: convpack '%s'",
                packId != NULL ? packId->string : "(no id)");
        quest_register_action_signals (vm);
    }

    initContextFromJSONObject (vm,
            get_object_key_as_object (rootObj, "context"));

    program = get_object_key_as_array (rootObj, "programList");
    labels = get_object_key_as_object (rootObj, "labelMap");

    if (labels != NULL)
        initLabelMapFromJSONObject (vm, labels);
    if (program != NULL)
        initProgramListFromJSONArray (vm, program);
    if (vm->failed) {
        log_add (log_Error, "QuestVM: failed to load '%s': %s",
                bytecodeFile, vm->error);
        snprintf (quest_debug_error, sizeof (quest_debug_error),
                "%s", vm->error[0] != '\0' ? vm->error : "invalid bytecode");
        free (root);
        quest_root = NULL;
        quest_convpack = NULL;
        quest_pack_prefix[0] = '\0';
        destroyTzoVM (vm);
        vm = NULL;
        return FALSE;
    }

    quest_loaded_computer_tokens = FALSE;
    {
        int i;
        for (i = 0; i < vm->programSize; i++) {
            const char *s;
            if (vm->program[i].type != push_string
                    || vm->program[i].value == NULL)
                continue;
            s = vm->program[i].value->string_value;
            if (s == NULL)
                continue;
            while (*s != '\0') {
                if (*s == '$' && strncmp (s, "$convpack", 9) != 0) {
                    quest_loaded_computer_tokens = TRUE;
                    break;
                }
                s++;
            }
            if (quest_loaded_computer_tokens)
                break;
        }
    }

    if (quest_convpack != NULL) {
        quest_engine_update_place_flags (vm);
    }
    return TRUE;
}

LOCDATA *
replaceWithQuestMarkConversation (LOCDATA *retval, const char *bytecodeFile)
{
    BOOLEAN ownsMusic = FALSE;

    log_add (log_Info, "QuestVM: replaceWithQuestMarkConversation called with '%s'.",
            bytecodeFile);
    if (retval == NULL)
        return NULL;

    quest_sandbox_mode = FALSE;
    retval->TzoOwnsMusic = FALSE;
    retval->TzoDebugComputerTokens = FALSE;
    if (!quest_load_vm (bytecodeFile, FALSE, &ownsMusic))
        return retval;
    retval->TzoOwnsMusic = ownsMusic;

    retval->init_encounter_func = TzoIntro;

    log_add (log_Info, "QuestVM: after assign init_encounter_func=%p.",
            (void *) retval->init_encounter_func);
    if (vm->programSize > 0) {
        log_add (log_Info, "QuestVM: programSize=%d program[0].type=%d ptr=%p",
                vm->programSize, (int) vm->program[0].type,
                (void *) vm->program[0].function_pointer);
    }

    retval->uninit_encounter_func = uninit_questmark;

    return retval;
}

#ifdef P6014_CAMPAIGN
typedef struct {
    const char *name;
    LOCDATA *(*init) (void);
} QuestDebugRaceShell;

static const QuestDebugRaceShell quest_debug_race_shells[] = {
    { "androsynth", p6014_init_androsynth_comm },
    { "arilou", p6014_init_arilou_comm },
    { "blackurq", p6014_init_blackurq_comm },
    { "chmmr", p6014_init_chmmr_comm },
    { "commander", p6014_init_commander_comm },
    { "druuge", p6014_init_druuge_comm },
    { "human", p6014_init_human_comm },
    { "ilwrath", p6014_init_ilwrath_comm },
    { "lurg", p6014_init_lurg_comm },
    { "melnorme", p6014_init_melnorme_comm },
    { "mycon", p6014_init_mycon_comm },
    { "orz", p6014_init_orz_comm },
    { "rebel", p6014_init_rebel_yehat_comm },
    { "shofixti", p6014_init_shofixti_comm },
    { "shofixticolony", p6014_init_shofixticolony_comm },
    { "slylandro", p6014_init_slyland_comm },
    { "slylandrohome", p6014_init_slylandro_comm },
    { "spathi", p6014_init_spathi_comm },
    { "spathihome", p6014_init_spahome_comm },
    { "starbase", p6014_init_starbase_comm },
    { "supox", p6014_init_supox_comm },
    { "syreen", p6014_init_syreen_comm },
    { "syreenbase", p6014_init_syreenbase_comm },
    { "syreenhome", p6014_init_syreenhome_comm },
    { "thraddash", p6014_init_thradd_comm },
    { "transport", p6014_init_transport_comm },
    { "umgah", p6014_init_umgah_comm },
    { "urquan", p6014_init_urquan_comm },
    { "utwig", p6014_init_utwig_comm },
    { "vux", p6014_init_vux_comm },
    { "yehat", p6014_init_yehat_comm },
    { "yehatpkunk", p6014_init_yehatpkunk_comm },
    { "zoqfotpik", p6014_init_zoqfot_comm },
};
#endif

static int
quest_ci_equal (const char *a, const char *b)
{
    if (a == NULL || b == NULL)
        return 0;
    while (*a != '\0' && *b != '\0') {
        if (tolower ((unsigned char) *a) != tolower ((unsigned char) *b))
            return 0;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static int
quest_ci_prefix (const char *str, const char *prefix)
{
    while (*prefix != '\0') {
        if (*str == '\0'
                || tolower ((unsigned char) *str)
                    != tolower ((unsigned char) *prefix))
            return 0;
        str++;
        prefix++;
    }
    return 1;
}

static BOOLEAN
quest_apply_comm_shell (LOCDATA *newBase, const char *speaker, const char *raceName)
{
    FRAME oldFrame;
    FONT oldFont;
    COLORMAP oldColorMap;
    MUSIC_REF oldSong;
    FRAME newFrame;
    FONT newFont;
    COLORMAP newColorMap;
    MUSIC_REF newSong = 0;
    BOOLEAN ownsMusic;

    if (newBase == NULL)
        return FALSE;
    if (quest_debug_active && CommData.ConversationPhrasesRes == 0) {
        quest_trace ("speaker '%s' (%s) in background",
                speaker != NULL ? speaker : "",
                raceName != NULL ? raceName : "?");
        return FALSE;
    }

    oldFrame = CommData.AlienFrame;
    oldFont = CommData.AlienFont;
    oldColorMap = CommData.AlienColorMap;
    oldSong = CommData.AlienSong;
    ownsMusic = CommData.TzoOwnsMusic;

    newFrame = newBase->AlienFrameRes != NULL
            ? CaptureDrawable (LoadGraphic (newBase->AlienFrameRes)) : 0;
    newFont = newBase->AlienFontRes != NULL
            ? LoadFont (newBase->AlienFontRes) : 0;
    newColorMap = newBase->AlienColorMapRes != NULL
            ? CaptureColorMap (LoadColorMap (newBase->AlienColorMapRes)) : 0;
    if (newFrame == 0 || newFont == 0 || newColorMap == 0) {
        log_add (log_Warning,
                "QuestVM: speaker '%s' resources could not be loaded; keeping current shell",
                speaker != NULL ? speaker : "");
        if (newFrame) DestroyDrawable (ReleaseDrawable (newFrame));
        if (newFont) DestroyFont (newFont);
        if (newColorMap) DestroyColorMap (ReleaseColorMap (newColorMap));
        return FALSE;
    }
    if (!ownsMusic && newBase->AlienSongRes != NULL)
        newSong = LoadMusic (newBase->AlienSongRes);

    CommData.AlienConv = newBase->AlienConv;
    CommData.AlienFrameRes = newBase->AlienFrameRes;
    CommData.AlienFontRes = newBase->AlienFontRes;
    CommData.AlienTextFColor = newBase->AlienTextFColor;
    CommData.AlienTextBColor = newBase->AlienTextBColor;
    CommData.AlienTextBaseline = newBase->AlienTextBaseline;
    if (CommData.AlienTextBaseline.y == 0)
        CommData.AlienTextBaseline.y = RES_SIS_SCALE (75);
    CommData.AlienTextWidth = newBase->AlienTextWidth;
    CommData.AlienTextAlign = newBase->AlienTextAlign;
    CommData.AlienTextValign = newBase->AlienTextValign;
    CommData.AlienColorMapRes = newBase->AlienColorMapRes;
    CommData.AlienSongRes = newBase->AlienSongRes;
    CommData.AltRes = newBase->AltRes;
    CommData.NumAnimations = newBase->NumAnimations;
    memcpy (CommData.AlienAmbientArray, newBase->AlienAmbientArray,
            sizeof CommData.AlienAmbientArray);
    CommData.AlienTransitionDesc = newBase->AlienTransitionDesc;
    CommData.AlienTalkDesc = newBase->AlienTalkDesc;
    CommData.AlienNumberSpeech = newBase->AlienNumberSpeech;
    CommData.AlienFrame = newFrame;
    CommData.AlienFont = newFont;
    CommData.AlienColorMap = newColorMap;
    if (newSong != 0) {
        if (oldSong != 0)
            DestroyMusic (oldSong);
        CommData.AlienSong = newSong;
        if (!ownsMusic)
            PlayMusic (CommData.AlienSong, TRUE, 1);
    }

    if (oldFrame) DestroyDrawable (ReleaseDrawable (oldFrame));
    if (oldFont) DestroyFont (oldFont);
    if (oldColorMap) DestroyColorMap (ReleaseColorMap (oldColorMap));

    snprintf (quest_active_speaker, sizeof quest_active_speaker, "%s",
            speaker != NULL ? speaker : "");
    if (newBase->AlienFontRes != NULL)
        snprintf (quest_active_font, sizeof quest_active_font, "%s",
                newBase->AlienFontRes);
    else
        quest_active_font[0] = '\0';
    quest_trace ("speaker '%s' -> race '%s'", speaker != NULL ? speaker : "",
            raceName != NULL ? raceName : "?");
#ifdef P6014_CAMPAIGN
    p6014_log ("QuestVM: debug portrait race '%s' for speaker '%s'",
            raceName != NULL ? raceName : "?", speaker != NULL ? speaker : "");
    p6014_log ("Comm: content frame=%s font=%s cmap=%s phrases=%s music=%s",
            CommData.AlienFrameRes ? CommData.AlienFrameRes : "-",
            CommData.AlienFontRes ? CommData.AlienFontRes : "-",
            CommData.AlienColorMapRes ? CommData.AlienColorMapRes : "-",
            CommData.ConversationPhrasesRes ? CommData.ConversationPhrasesRes : "-",
            CommData.AlienSongRes ? CommData.AlienSongRes : "-");
#endif
    return TRUE;
}

static void
quest_signal_set_speaker (TzoVM *vmPtr)
{
    const char *speaker = NULL;
    const char *name;
    size_t i;

    if (vmPtr == NULL || vmPtr->stackSize <= 0)
        return;
    if (vmPtr->stack[vmPtr->stackSize - 1].type == String)
        speaker = vmPtr->stack[vmPtr->stackSize - 1].string_value;
    if (speaker == NULL || speaker[0] == '\0')
        return;

    if (quest_debug_active && CommData.ConversationPhrasesRes == 0) {
        quest_trace ("speaker '%s'", speaker);
        return;
    }

#ifdef P6014_CAMPAIGN
    name = speaker;
    if (quest_ci_prefix (name, "race:"))
        name += 5;
    else if (quest_ci_prefix (name, "alien:"))
        name += 6;
    if (quest_ci_equal (name, "pik"))
        name = "pkunk";
    for (i = 0; i < sizeof (quest_debug_race_shells)
            / sizeof (quest_debug_race_shells[0]); i++) {
        if (quest_ci_equal (name, quest_debug_race_shells[i].name)) {
            if (quest_pending_presentation.has_shell
                    && quest_ci_equal (quest_pending_presentation.race,
                            quest_debug_race_shells[i].name)) {
                return;
            }
            {
                LOCDATA *newBase = quest_debug_race_shells[i].init ();
                if (newBase == NULL)
                    return;
                quest_pending_presentation.has_shell = TRUE;
                snprintf (quest_pending_presentation.speaker,
                        sizeof quest_pending_presentation.speaker, "%s",
                        speaker);
                snprintf (quest_pending_presentation.race,
                        sizeof quest_pending_presentation.race, "%s",
                        quest_debug_race_shells[i].name);
                quest_pending_presentation.shell = *newBase;
                if (quest_pending_presentation.shell.AlienTextBaseline.y == 0)
                    quest_pending_presentation.shell.AlienTextBaseline.y
                            = RES_SIS_SCALE (75);
                quest_pending_presentation.has_font = FALSE;
                quest_pending_presentation.font[0] = '\0';
                quest_pending_presentation.has_layout = FALSE;
                quest_trace ("speaker '%s' staged", speaker);
            }
            return;
        }
    }
    log_add (log_Warning,
            "QuestVM: unknown speaker/race '%s'; keeping current shell",
            speaker);
    quest_trace ("unknown speaker '%s'", speaker);
#else
    quest_trace ("speaker '%s' (not supported in this build)", speaker);
#endif
}

static int
quest_stack_align_h (const Value *value)
{
    char *text;
    if (value == NULL || value->type != String || value->string_value == NULL)
        return ALIGN_LEFT;
    text = value->string_value;
    if (quest_ci_equal (text, "center") || quest_ci_equal (text, "centre"))
        return ALIGN_CENTER;
    if (quest_ci_equal (text, "right"))
        return ALIGN_RIGHT;
    return ALIGN_LEFT;
}

static int
quest_stack_align_v (const Value *value)
{
    char *text;
    if (value == NULL || value->type != String || value->string_value == NULL)
        return VALIGN_TOP;
    text = value->string_value;
    if (quest_ci_equal (text, "middle") || quest_ci_equal (text, "center"))
        return VALIGN_MIDDLE;
    if (quest_ci_equal (text, "bottom"))
        return VALIGN_BOTTOM;
    return VALIGN_TOP;
}

/* Speaker text layout values in Tzo are normalized 0..1 over the comm
 * picture: x and width of its width, y of its height.  Convert to the engine's
 * pixels here. */
static int
quest_norm_to_pixels (double fraction, int whole)
{
    if (fraction < 0.0)
        fraction = 0.0;
    if (fraction > 1.0)
        fraction = 1.0;
    return (int) (fraction * whole + 0.5);
}

static void
quest_signal_set_text_layout (TzoVM *vmPtr)
{
    int top;
    Value *xVal, *yVal, *wVal, *hVal, *vVal;
    double nx, ny, nw;

    if (vmPtr == NULL || vmPtr->stackSize < 5)
        return;
    top = vmPtr->stackSize;
    xVal = &vmPtr->stack[top - 5];
    yVal = &vmPtr->stack[top - 4];
    wVal = &vmPtr->stack[top - 3];
    hVal = &vmPtr->stack[top - 2];
    vVal = &vmPtr->stack[top - 1];
    nx = xVal->number_value;
    ny = yVal->number_value;
    nw = wVal->number_value;
    if (quest_debug_active && CommData.ConversationPhrasesRes == 0) {
        quest_trace ("speaker text %g %g %g '%s' '%s'",
                nx, ny, nw, asString (*hVal), asString (*vVal));
        return;
    }
    quest_pending_presentation.has_layout = TRUE;
    quest_pending_presentation.layout_x = nx;
    quest_pending_presentation.layout_y = ny;
    quest_pending_presentation.layout_w = nw;
    quest_pending_presentation.layout_h =
            (TEXT_ALIGN) quest_stack_align_h (hVal);
    quest_pending_presentation.layout_v =
            (TEXT_VALIGN) quest_stack_align_v (vVal);
    quest_trace ("speaker text %g %g %g '%s' '%s' staged",
            nx, ny, nw, asString (*hVal), asString (*vVal));
}

static void
quest_signal_set_font (TzoVM *vmPtr)
{
    const char *fontId = NULL;

    if (vmPtr == NULL || vmPtr->stackSize <= 0)
        return;
    if (vmPtr->stack[vmPtr->stackSize - 1].type == String)
        fontId = vmPtr->stack[vmPtr->stackSize - 1].string_value;
    if (fontId == NULL || fontId[0] == '\0')
        return;
    if (quest_debug_active && CommData.ConversationPhrasesRes == 0) {
        quest_trace ("font '%s'", fontId);
        return;
    }
    if (quest_pending_presentation.has_font
            && strcmp (fontId, quest_pending_presentation.font) == 0) {
        quest_trace ("font '%s' staged", fontId);
        return;
    }
    snprintf (quest_pending_presentation.font,
            sizeof quest_pending_presentation.font, "%s", fontId);
    quest_pending_presentation.has_font = TRUE;
    quest_trace ("font '%s' staged", fontId);
}

/* Apply the presentation captured when a page was emitted. Called by the
 * comm screen when that page becomes the active subtitle. Returns TRUE when
 * the comm shell itself was swapped, so the comm screen can reinitialise its
 * animations/colour map for the new frame set. */
BOOLEAN
questmarkApplyPagePresentation (const void *data)
{
    const QuestPagePresentation *p =
            (const QuestPagePresentation *) data;
    BOOLEAN shell_changed = FALSE;

    if (p == NULL)
        return FALSE;
    if (p->has_shell) {
#ifdef P6014_CAMPAIGN
        if (!quest_ci_equal (p->race, quest_applied_shell)) {
            LOCDATA shell = p->shell;
            if (quest_apply_comm_shell (&shell, p->speaker, p->race)) {
                snprintf (quest_applied_shell,
                        sizeof quest_applied_shell, "%s", p->race);
                shell_changed = TRUE;
            }
        }
#endif
    }
    if (p->has_font
            && strcmp (p->font, quest_active_font) != 0) {
        FONT newFont = LoadFont ((RESOURCE) p->font);
        if (newFont == 0) {
            log_add (log_Warning,
                    "QuestVM: could not load font '%s'; keeping current font",
                    p->font);
        } else {
            if (CommData.AlienFont)
                DestroyFont (CommData.AlienFont);
            CommData.AlienFont = newFont;
            snprintf (quest_active_font, sizeof quest_active_font, "%s",
                    p->font);
#ifdef P6014_CAMPAIGN
            p6014_log ("QuestVM: font '%s'", p->font);
#endif
            quest_trace ("font '%s'", p->font);
        }
    }
    if (p->has_layout) {
        RECT picture;
        int height = RES_SIS_SCALE (107);

        if (CommData.AlienFrame != NULL
                && GetFrameRect (CommData.AlienFrame, &picture))
            height = picture.extent.height;
        CommData.AlienTextBaseline.x =
                (SWORD) quest_norm_to_pixels (p->layout_x, SIS_SCREEN_WIDTH);
        CommData.AlienTextBaseline.y =
                (COORD) quest_norm_to_pixels (p->layout_y, height);
        CommData.AlienTextWidth =
                (COUNT) quest_norm_to_pixels (p->layout_w, SIS_SCREEN_WIDTH);
        CommData.AlienTextAlign = p->layout_h;
        CommData.AlienTextValign = p->layout_v;
#ifdef P6014_CAMPAIGN
        p6014_log ("QuestVM: speaker text x=%g y=%g width=%g h=%d v=%d px=(%d,%d,%d)",
                p->layout_x, p->layout_y, p->layout_w,
                (int) CommData.AlienTextAlign, (int) CommData.AlienTextValign,
                (int) CommData.AlienTextBaseline.x,
                (int) CommData.AlienTextBaseline.y,
                (int) CommData.AlienTextWidth);
#endif
        quest_trace ("speaker text x=%g y=%g width=%g h=%d v=%d px=(%d,%d,%d)",
                p->layout_x, p->layout_y, p->layout_w,
                (int) CommData.AlienTextAlign,
                (int) CommData.AlienTextValign,
                (int) CommData.AlienTextBaseline.x,
                (int) CommData.AlienTextBaseline.y,
                (int) CommData.AlienTextWidth);
    }
    return shell_changed;
}

static BOOLEAN
quest_flag_is_supported (const char *name)
{
    static const char *const special[] = {
        "CAPTAIN_NAME", "SHIP_NAME", "CREW", "FUEL", "FUEL_ROOM",
        "LANDERS", "RU", "FLEET_ROOM", "WON_LAST_BATTLE",
        "IN_LAST_BATTLE", "ERA", "MAP", "PLACE"
    };
    size_t i;

    if (name == NULL || name[0] == '\0')
        return FALSE;
    if (quest_flag_def (name) != NULL)
        return TRUE;
    if (isGameStateNameSaved (name))
        return TRUE;
    for (i = 0; i < sizeof (special) / sizeof (special[0]); i++) {
        if (strcmp (name, special[i]) == 0)
            return TRUE;
    }
    return FALSE;
}

static BOOLEAN
quest_action_is_supported (const char *name)
{
    size_t i;

    if (name == NULL || name[0] == '\0')
        return FALSE;
    for (i = 0; i < sizeof (quest_action_signal_handlers)
            / sizeof (quest_action_signal_handlers[0]); i++) {
        if (strcmp (name, quest_action_signal_handlers[i].name) == 0)
            return TRUE;
    }
    return FALSE;
}

static void
quest_signal_require_flag (TzoVM *vmPtr)
{
    const char *name = NULL;

    if (vmPtr == NULL || vmPtr->stackSize <= 0)
        return;
    if (vmPtr->stack[vmPtr->stackSize - 1].type == String)
        name = vmPtr->stack[vmPtr->stackSize - 1].string_value;
    if (name == NULL || name[0] == '\0')
        return;
    if (quest_flag_is_supported (name))
        return;
    log_add (log_Warning,
            "QuestVM: preflight: required flag '%s' is not implemented by this game",
            name);
    quest_trace ("preflight missing flag '%s'", name);
#ifdef P6014_CAMPAIGN
    p6014_log ("QuestVM: preflight missing flag '%s'", name);
#endif
}

static void
quest_signal_require_action (TzoVM *vmPtr)
{
    const char *name = NULL;

    if (vmPtr == NULL || vmPtr->stackSize <= 0)
        return;
    if (vmPtr->stack[vmPtr->stackSize - 1].type == String)
        name = vmPtr->stack[vmPtr->stackSize - 1].string_value;
    if (name == NULL || name[0] == '\0')
        return;
    if (quest_action_is_supported (name))
        return;
    log_add (log_Warning,
            "QuestVM: preflight: required action '%s' is not implemented by this game",
            name);
    quest_trace ("preflight missing action '%s'", name);
#ifdef P6014_CAMPAIGN
    p6014_log ("QuestVM: preflight missing action '%s'", name);
#endif
}

static void
quest_signal_change_sphere (TzoVM *vmPtr)
{
    if (vmPtr == NULL)
        return;
    if (quest_convpack != NULL
            && quest_world_action ("CHANGE_SPHERE") != NULL) {
        quest_handle_action (vmPtr, "CHANGE_SPHERE");
        return;
    }
    {
        int top = vmPtr->stackSize;
        char raceName[128] = "";
        double x = 0, y = 0, days = 0, growth = 0;

        if (top < 5) {
            log_add (log_Warning,
                    "QuestVM: CHANGE_SPHERE needs race x y days growth on the stack");
            return;
        }
        if (vmPtr->stack[top - 5].type == String
                && vmPtr->stack[top - 5].string_value != NULL)
            snprintf (raceName, sizeof raceName, "%s",
                    vmPtr->stack[top - 5].string_value);
        if (vmPtr->stack[top - 4].type == Number)
            x = vmPtr->stack[top - 4].number_value;
        if (vmPtr->stack[top - 3].type == Number)
            y = vmPtr->stack[top - 3].number_value;
        if (vmPtr->stack[top - 2].type == Number)
            days = vmPtr->stack[top - 2].number_value;
        if (vmPtr->stack[top - 1].type == Number)
            growth = vmPtr->stack[top - 1].number_value;
        quest_apply_sphere_change (vmPtr, raceName, x, y, days, growth);
    }
}

static void
quest_flag_name_from_stack (TzoVM *vmPtr, Value val, char *name,
        size_t nameSize)
{
    char *s = asString (val);
    snprintf (name, nameSize, "%s", s != NULL ? s : "");
}

static void
flagGet (TzoVM *vmPtr)
{
    Value keyVal;
    char name[256];
    Value out;
    char buf[1024];

    if (vmPtr == NULL || vmPtr->stackSize < 1)
        return;
    keyVal = _pop (vmPtr);
    quest_flag_name_from_stack (vmPtr, keyVal, name, sizeof name);
    if (name[0] == '\0') {
        _push (vmPtr, makeNumber (0));
        return;
    }
    if (!quest_state_read_value (vmPtr, name, &out, buf, sizeof buf))
        quest_state_default_value (name, &out);
    if (out.type == String)
        _push (vmPtr, tzo_string (vmPtr,
                out.string_value != NULL ? out.string_value : ""));
    else
        _push (vmPtr, makeNumber (out.number_value));
}

static void
flagSet (TzoVM *vmPtr)
{
    Value keyVal;
    Value value;
    char name[256];

    if (vmPtr == NULL || vmPtr->stackSize < 2)
        return;
    keyVal = _pop (vmPtr);
    value = _pop (vmPtr);
    quest_flag_name_from_stack (vmPtr, keyVal, name, sizeof name);
    if (name[0] == '\0')
        return;
    quest_state_write_value (vmPtr, name, &value);
}

static void
flagHas (TzoVM *vmPtr)
{
    Value keyVal;
    char name[256];
    Value out;
    char buf[1024];
    BOOLEAN present;

    if (vmPtr == NULL || vmPtr->stackSize < 1)
        return;
    keyVal = _pop (vmPtr);
    quest_flag_name_from_stack (vmPtr, keyVal, name, sizeof name);
    present = name[0] != '\0'
            && quest_state_read_value (vmPtr, name, &out, buf, sizeof buf);
    _push (vmPtr, makeNumber (present ? 1.0 : 0.0));
}

static void
flagDel (TzoVM *vmPtr)
{
    Value keyVal;
    char name[256];

    if (vmPtr == NULL || vmPtr->stackSize < 1)
        return;
    keyVal = _pop (vmPtr);
    quest_flag_name_from_stack (vmPtr, keyVal, name, sizeof name);
    if (name[0] == '\0')
        return;
    {
        char key[400];
        Value *old;
        if (quest_is_place_flag (name)) {
            quest_place_override_key (key, sizeof key, name);
            old = (Value *) hashmap_get (&vmPtr->context, key, strlen (key));
            if (old != NULL) {
                hashmap_remove (&vmPtr->context, key, strlen (key));
                free (old);
            }
            if (!quest_sandbox_mode)
                return;
        }
        if (quest_sandbox_mode) {
            quest_sandbox_flag_key (key, sizeof key, name);
            old = (Value *) hashmap_get (&vmPtr->context, key, strlen (key));
            if (old != NULL) {
                hashmap_remove (&vmPtr->context, key, strlen (key));
                free (old);
            }
            return;
        }
    }
    if (!quest_is_special_live_flag (name))
        removeGameStateProp (name);
}

LOCDATA *
init_questmark_debug_conversation (const char *bytecodeFile, BOOLEAN sandbox)
{
    LOCDATA *base;
    BOOLEAN ownsMusic = FALSE;

    quest_debug_error[0] = '\0';
    quest_debug_context_reset ();
    if (bytecodeFile == NULL || bytecodeFile[0] == '\0') {
        snprintf (quest_debug_error, sizeof (quest_debug_error),
                "no conversation script selected");
        return NULL;
    }
    if (quest_debug_active) {
        snprintf (quest_debug_error, sizeof (quest_debug_error),
                "a quick-check conversation is already active");
        return NULL;
    }
    if (vm != NULL) {
        snprintf (quest_debug_error, sizeof (quest_debug_error),
                "a QuestVM conversation is already active");
        return NULL;
    }

    log_add (log_Info, "QuestVM: debug conversation '%s' [%s]",
            bytecodeFile, sandbox ? "sandbox" : "LIVE");
    quest_sandbox_mode = sandbox;
    if (!quest_load_vm (bytecodeFile, FALSE, &ownsMusic)) {
        quest_sandbox_mode = FALSE;
        if (quest_debug_error[0] == '\0')
            snprintf (quest_debug_error, sizeof (quest_debug_error),
                    "could not load '%s'", bytecodeFile);
        return NULL;
    }
    quest_debug_context_snapshot_start ();

#ifdef P6014_CAMPAIGN
    base = p6014_init_starbase_comm ();
#else
    base = init_starbase_comm ();
#endif
    quest_active_speaker[0] = '\0';
    quest_active_font[0] = '\0';
    if (base == NULL) {
        uninit_questmark ();
        snprintf (quest_debug_error, sizeof (quest_debug_error),
                "base comm shell is unavailable");
        return NULL;
    }
    if (base->AlienTextBaseline.y == 0)
        base->AlienTextBaseline.y = RES_SIS_SCALE (75);
    /* The shell is the Starbase commander's own description. Work on a copy:
     * what a quick check writes in it (music handled by the pack, computer
     * text, entry and exit functions) stayed there, and the next real talk
     * with the commander had no music. */
    {
        static LOCDATA shell;
        shell = *base;
        base = &shell;
    }
    base->TzoOwnsMusic = ownsMusic;
#ifdef P6014_CAMPAIGN
    base->TzoDebugComputerTokens = quest_loaded_computer_tokens;
#else
    base->TzoDebugComputerTokens = FALSE;
#endif
    base->init_encounter_func = TzoIntro;
    base->uninit_encounter_func = uninit_questmark;
    return base;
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
    if (vm->failed) {
        quest_report_vm_error (vm);
        EndCommConversationAfterTracks ();
    }
#ifdef P6014_CAMPAIGN
    p6014_log ("QuestVM: TzoIntro finished, ppc=%d.", vm->ppc);
#endif
}