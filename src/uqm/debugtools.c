/*
 * P6014 debug tools overlay.
 *
 * A small modal terminal-style UI drawn over the current screen.  It is
 * opened from DoInput() with the unbound F12 key (menu action "debugtools")
 * and restores the saved screen frame when closed.  Tools are registered in
 * a table so future debugging features only need one registration.
 */

#include "debugtools.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "build.h"
#include "colors.h"
#include "comm.h"
#include "controls.h"
#include "globdata.h"
#include "options.h"
#include "setup.h"
#include "sis.h"
#include "starmap.h"
#include "tzo/uqm-questmark.h"
#include "lua/luastate.h"
#include "libs/file.h"
#include "libs/gfxlib.h"
#include "libs/log.h"
#include "libs/threadlib.h"
#include "libs/timelib.h"
#include "libs/unicode.h"

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define DT_MAX_TOOLS 24
#define DT_MAX_ITEMS 192
#define DT_TRACE_MAX 256
#define DT_TRACE_LINE 240

#define DT_COL_BG \
	BUILD_COLOR (MAKE_RGB15 (0x00, 0x03, 0x03), 0x00)
#define DT_COL_GRID \
	BUILD_COLOR (MAKE_RGB15 (0x00, 0x07, 0x07), 0x00)
#define DT_COL_FG \
	BUILD_COLOR (MAKE_RGB15 (0x00, 0x1F, 0x0A), 0x02)
#define DT_COL_DIM \
	BUILD_COLOR (MAKE_RGB15 (0x00, 0x10, 0x08), 0x02)
#define DT_COL_AMBER \
	BUILD_COLOR (MAKE_RGB15 (0x1F, 0x16, 0x00), 0x06)
#define DT_COL_CYAN \
	BUILD_COLOR (MAKE_RGB15 (0x00, 0x1F, 0x1F), 0x0B)
#define DT_COL_SEL_BG \
	BUILD_COLOR (MAKE_RGB15 (0x00, 0x14, 0x08), 0x02)
#define DT_COL_RED \
	BUILD_COLOR (MAKE_RGB15 (0x1F, 0x08, 0x08), 0x0C)

typedef struct
{
	const char *id;
	const char *label;
	const char *description;
	DebugToolFn run;
} DTTool;

static DTTool dt_tools[DT_MAX_TOOLS];
static int dt_tool_count = 0;
static BOOLEAN dt_initialized = FALSE;
static int dt_active_depth = 0;
static BOOLEAN dt_leave_overlay = FALSE;

static char dt_trace[DT_TRACE_MAX][DT_TRACE_LINE];
static int dt_trace_head = 0;
static int dt_trace_count = 0;

/* -------------------------------------------------------------------------
 * Trace ring
 * ---------------------------------------------------------------------- */

void
DebugTools_TraceLog (const char *fmt, ...)
{
	char buf[DT_TRACE_LINE];
	va_list ap;
	char *p;

	va_start (ap, fmt);
	vsnprintf (buf, sizeof (buf), fmt, ap);
	va_end (ap);
	for (p = buf; *p != '\0'; p++) {
		if (*p == '\n' || *p == '\r')
			*p = ' ';
	}
	snprintf (dt_trace[dt_trace_head], DT_TRACE_LINE, "%s", buf);
	dt_trace_head = (dt_trace_head + 1) % DT_TRACE_MAX;
	if (dt_trace_count < DT_TRACE_MAX)
		dt_trace_count++;
}

void
DebugTools_TraceClear (void)
{
	dt_trace_head = 0;
	dt_trace_count = 0;
}

/* -------------------------------------------------------------------------
 * Screen overlay page helpers
 * ---------------------------------------------------------------------- */

typedef struct
{
	FRAME saved;
	CONTEXT context;
	FRAME frame;
	CONTEXT prevContext;
	RECT full;
	RECT content;
	int lineH;
} DTPage;

static int dt_fit_chars (const char *text, int maxWidth);

static FRAME
dt_getScreen (void)
{
	CONTEXT oldContext = SetContext (ScreenContext);
	FRAME savedFrame;
	RECT screenRect;

	screenRect.corner.x = 0;
	screenRect.corner.y = 0;
	screenRect.extent.width = CanvasWidth;
	screenRect.extent.height = CanvasHeight;
	savedFrame = CaptureDrawable (
			LoadDisplayPixmap (&screenRect, (FRAME) 0));
	SetContext (oldContext);
	return savedFrame;
}

static void
dt_putScreen (FRAME frame)
{
	STAMP stamp;
	CONTEXT oldContext = SetContext (ScreenContext);

	stamp.origin.x = 0;
	stamp.origin.y = 0;
	stamp.frame = frame;
	DrawStamp (&stamp);
	SetContext (oldContext);
}

static BOOLEAN
dt_page_begin (DTPage *page)
{
	memset (page, 0, sizeof (*page));
	page->saved = dt_getScreen ();
	if (page->saved == NULL)
		return FALSE;
	page->context = CreateContext ("DebugToolsContext");
	page->frame = CaptureDrawable (CloneFrame (page->saved));
	page->prevContext = SetContext (page->context);
	SetContextFGFrame (page->frame);
	SetContextFont (TinyFont);
	{
		SIZE leading;
		GetContextFontLeading (&leading);
		page->lineH = leading + RES_SCALE (1);
		if (page->lineH < RES_SCALE (4))
			page->lineH = RES_SCALE (4);
	}
	GetContextClipRect (&page->full);
	page->content = page->full;
	return TRUE;
}

static void
dt_page_present (DTPage *page)
{
	SetContext (page->context);
	SetContextClipRect (&page->full);
	SetContext (page->prevContext);
	dt_putScreen (page->frame);
}

static void
dt_page_end (DTPage *page)
{
	if (page->saved != NULL) {
		dt_putScreen (page->saved);
		DestroyDrawable (ReleaseDrawable (page->saved));
		page->saved = NULL;
	}
	if (page->frame != NULL) {
		DestroyDrawable (ReleaseDrawable (page->frame));
		page->frame = NULL;
	}
	if (page->context != NULL) {
		DestroyContext (page->context);
		page->context = NULL;
	}
}

static void
dt_draw_frame (DTPage *page, const char *title, const char *hint)
{
	STAMP stamp;
	RECT panel;
	LINE line;
	COORD i;
	SIZE leading;
	int margin = RES_SCALE (8);

	SetContext (page->context);
	SetContextFGFrame (page->frame);
	SetContextClipRect (&page->full);
	SetContextFont (TinyFont);

	/* Start from the saved screen, then cover it with the terminal panel. */
	stamp.origin.x = 0;
	stamp.origin.y = 0;
	stamp.frame = page->saved;
	DrawStamp (&stamp);

	SetContextForeGroundColor (DT_COL_BG);
	DrawFilledRectangle (&page->full);

	/* Subtle debug grid. */
	SetContextForeGroundColor (DT_COL_GRID);
	for (i = 0; i < page->full.extent.width; i += RES_SCALE (16)) {
		line.first.x = i;
		line.first.y = 0;
		line.second.x = i;
		line.second.y = page->full.extent.height;
		DrawLine (&line, 1);
	}
	for (i = 0; i < page->full.extent.height; i += RES_SCALE (16)) {
		line.first.x = 0;
		line.first.y = i;
		line.second.x = page->full.extent.width;
		line.second.y = i;
		DrawLine (&line, 1);
	}

	panel.corner.x = margin;
	panel.corner.y = margin;
	panel.extent.width = page->full.extent.width - margin * 2;
	panel.extent.height = page->full.extent.height - margin * 2;
	if (panel.extent.width < RES_SCALE (64)
			|| panel.extent.height < RES_SCALE (40)) {
		panel = page->full;
		panel.corner.x += RES_SCALE (2);
		panel.corner.y += RES_SCALE (2);
		panel.extent.width -= RES_SCALE (4);
		panel.extent.height -= RES_SCALE (4);
	}

	/* Border. */
	SetContextForeGroundColor (DT_COL_FG);
	line.first.x = panel.corner.x;
	line.first.y = panel.corner.y;
	line.second.x = panel.corner.x + panel.extent.width - 1;
	line.second.y = panel.corner.y;
	DrawLine (&line, 1);
	line.second.x = panel.corner.x;
	line.second.y = panel.corner.y + panel.extent.height - 1;
	DrawLine (&line, 1);
	line.first = line.second;
	line.second.x = panel.corner.x + panel.extent.width - 1;
	line.second.y = panel.corner.y + panel.extent.height - 1;
	DrawLine (&line, 1);
	line.first.x = panel.corner.x + panel.extent.width - 1;
	line.first.y = panel.corner.y;
	line.second.x = line.first.x;
	line.second.y = panel.corner.y + panel.extent.height - 1;
	DrawLine (&line, 1);

	GetContextFontLeading (&leading);
	page->lineH = leading + RES_SCALE (1);
	if (page->lineH < RES_SCALE (4))
		page->lineH = RES_SCALE (4);

	/* Header. */
	{
		TEXT t;
		char header[256];
		snprintf (header, sizeof (header), "> %s",
				title != NULL ? title : "P6014 DEBUG TOOLS");
		t.pStr = (UNICODE *) header;
		t.CharCount = (COUNT) ~0;
		t.align = ALIGN_LEFT;
		t.baseline.x = panel.corner.x + RES_SCALE (4);
		t.baseline.y = panel.corner.y + leading + RES_SCALE (1);
		SetContextForeGroundColor (DT_COL_FG);
		font_DrawText (&t);
		if (hint != NULL && hint[0] != '\0') {
			RECT titleRect;
			int avail;
			TEXT titleT;
			titleT.pStr = (UNICODE *) header;
			titleT.CharCount = (COUNT) ~0;
			titleT.align = ALIGN_LEFT;
			titleT.baseline.x = 0;
			titleT.baseline.y = 0;
			TextRect (&titleT, &titleRect, NULL);
			avail = panel.extent.width - RES_SCALE (12)
					- titleRect.extent.width;
			if (avail > RES_SCALE (8)) {
				int fit = dt_fit_chars (hint, avail);
				t.pStr = (UNICODE *) hint;
				t.CharCount = fit >= 0 ? (COUNT) fit
						: (COUNT) ~0;
				t.align = ALIGN_RIGHT;
				t.baseline.x = panel.corner.x
						+ panel.extent.width
						- RES_SCALE (4);
				SetContextForeGroundColor (DT_COL_DIM);
				font_DrawText (&t);
			}
		}
	}

	page->content.corner.x = panel.corner.x + RES_SCALE (4);
	page->content.corner.y = panel.corner.y + page->lineH + RES_SCALE (4);
	page->content.extent.width = panel.extent.width - RES_SCALE (8);
	page->content.extent.height = panel.extent.height - page->lineH
			- page->lineH - page->lineH - RES_SCALE (12);
	if (page->content.extent.width < 1)
		page->content.extent.width = 1;
	if (page->content.extent.height < page->lineH)
		page->content.extent.height = page->lineH;
	SetContextClipRect (&page->content);
}

static void
dt_draw_footer (DTPage *page, const char *footer, Color color)
{
	TEXT t;
	RECT savedClip;
	RECT panel;
	int margin = RES_SCALE (8);
	SIZE leading;
	COORD baseline;

	GetContextClipRect (&savedClip);
	SetContextClipRect (&page->full);
	GetContextFontLeading (&leading);
	panel.corner.x = margin;
	panel.corner.y = margin;
	panel.extent.width = page->full.extent.width - margin * 2;
	panel.extent.height = page->full.extent.height - margin * 2;
	if (panel.extent.width < RES_SCALE (64)
			|| panel.extent.height < RES_SCALE (40)) {
		panel = page->full;
		panel.corner.x += RES_SCALE (2);
		panel.corner.y += RES_SCALE (2);
		panel.extent.width -= RES_SCALE (4);
		panel.extent.height -= RES_SCALE (4);
	}
	baseline = panel.corner.y + panel.extent.height - RES_SCALE (4);
	t.pStr = (UNICODE *) footer;
	t.CharCount = (COUNT) ~0;
	t.align = ALIGN_LEFT;
	t.baseline.x = panel.corner.x + RES_SCALE (4);
	t.baseline.y = baseline;
	SetContextForeGroundColor (color);
	font_DrawText (&t);
	SetContextClipRect (&savedClip);
}

static int
dt_fit_chars (const char *text, int maxWidth)
{
	TEXT t;
	RECT r;
	int total;
	int lo, hi;

	if (text == NULL || maxWidth <= 0)
		return 0;
	t.pStr = (UNICODE *) text;
	t.CharCount = (COUNT) ~0;
	t.align = ALIGN_LEFT;
	t.baseline.x = 0;
	t.baseline.y = 0;
	TextRect (&t, &r, NULL);
	if (r.extent.width <= maxWidth)
		return -1;
	total = (int) utf8StringCount ((const char *) text);
	lo = 0;
	hi = total;
	while (lo < hi) {
		int mid = (lo + hi + 1) / 2;
		t.CharCount = (COUNT) mid;
		TextRect (&t, &r, NULL);
		if (r.extent.width <= maxWidth)
			lo = mid;
		else
			hi = mid - 1;
	}
	return lo;
}

static void
dt_draw_text (DTPage *page, int x, int y, const char *text, Color color,
		int maxWidth)
{
	TEXT t;

	(void) page;
	if (text == NULL)
		return;
	t.pStr = (UNICODE *) text;
	t.CharCount = (COUNT) ~0;
	t.align = ALIGN_LEFT;
	t.baseline.x = x;
	t.baseline.y = y;
	if (maxWidth > 0) {
		int fit = dt_fit_chars (text, maxWidth);
		if (fit >= 0)
			t.CharCount = (COUNT) fit;
	}
	SetContextForeGroundColor (color);
	font_DrawText (&t);
}

typedef struct
{
	char **lines;
	int count;
	int cap;
} DTLines;

static void
dt_lines_add (DTLines *lines, const char *text, size_t len)
{
	char *copy;

	if (lines->count == lines->cap) {
		int newCap = lines->cap ? lines->cap * 2 : 64;
		lines->lines = realloc (lines->lines,
				(size_t) newCap * sizeof (*lines->lines));
		lines->cap = newCap;
	}
	copy = malloc (len + 1);
	memcpy (copy, text, len);
	copy[len] = '\0';
	lines->lines[lines->count++] = copy;
}

static void
dt_lines_free (DTLines *lines)
{
	int i;
	for (i = 0; i < lines->count; i++)
		free (lines->lines[i]);
	free (lines->lines);
	lines->lines = NULL;
	lines->count = 0;
	lines->cap = 0;
}

static void
dt_wrap_append (DTLines *out, const char *text, int maxWidth)
{
	const char *cur;

	if (text == NULL)
		text = "";
	if (*text == '\0') {
		dt_lines_add (out, "", 0);
		return;
	}
	cur = text;
	while (*cur != '\0') {
		const char *lineEnd = strchr (cur, '\n');
		size_t segLen;
		char *seg;

		if (lineEnd == cur) {
			dt_lines_add (out, "", 0);
			cur++;
			continue;
		}
		if (lineEnd == NULL)
			lineEnd = cur + strlen (cur);
		segLen = (size_t) (lineEnd - cur);
		seg = malloc (segLen + 1);
		memcpy (seg, cur, segLen);
		seg[segLen] = '\0';
		{
			const char *q = seg;
			while (*q != '\0') {
				int fit = dt_fit_chars (q, maxWidth);
				size_t bytes;
				size_t remaining = strlen (q);

				if (fit < 0)
					bytes = remaining;
				else if (fit <= 0)
					bytes = 1;
				else {
					const char *next = skipUTF8Chars (q,
							(size_t) fit);
					bytes = (size_t) (next - q);
					if (bytes == 0)
						bytes = 1;
				}
				if (bytes < remaining) {
					size_t cut = bytes;
					while (cut > 0 && q[cut] != ' '
							&& q[cut] != '\t')
						cut--;
					if (cut > 0)
						bytes = cut;
				}
				while (bytes > 0 && (q[bytes - 1] == ' '
						|| q[bytes - 1] == '\t'))
					bytes--;
				dt_lines_add (out, q, bytes);
				q += bytes;
				while (*q == ' ' || *q == '\t')
					q++;
			}
		}
		free (seg);
		cur = (lineEnd[0] == '\n') ? lineEnd + 1 : lineEnd;
	}
}

static void
dt_set_measure_context (DTPage *page)
{
	SetContext (page->context);
	SetContextFGFrame (page->frame);
	SetContextFont (TinyFont);
}

static int
dt_content_rows (DTPage *page)
{
	int rows = page->content.extent.height / page->lineH;
	return rows > 0 ? rows : 1;
}

static int
dt_row_baseline (DTPage *page, int row)
{
	/* Drawing coordinates are relative to the context's clip-rect corner. */
	return page->lineH - RES_SCALE (1) + row * page->lineH;
}

static void
dt_wait_frame (void)
{
	SleepThread (ONE_SECOND / 60);
}

/* -------------------------------------------------------------------------
 * Generic list chooser
 * ---------------------------------------------------------------------- */

typedef struct dt_list_state
{
	BOOLEAN (*InputFunc) (struct dt_list_state *);
	DTPage page;
	const char *title;
	const char *hint;
	const char *const *items;
	const char *const *descs;
	int count;
	int sel;
	int top;
	int rows;
	int descRows;
	int result;
	BOOLEAN redraw;
} DTListState;

static void
dt_list_draw (DTListState *st)
{
	int i;
	int rows;
	int maxWidth = st->page.content.extent.width;
	RECT highlight;
	Color oldColor;

	dt_draw_frame (&st->page, st->title, st->hint);
	st->rows = dt_content_rows (&st->page);
	if (st->rows < 1)
		st->rows = 1;
	rows = st->rows - st->descRows;
	if (rows < 1)
		rows = 1;
	if (st->sel < st->top)
		st->top = st->sel;
	if (st->sel >= st->top + rows)
		st->top = st->sel - rows + 1;
	if (st->top < 0)
		st->top = 0;
	for (i = 0; i < rows && st->top + i < st->count; i++) {
		int idx = st->top + i;
		int y = dt_row_baseline (&st->page, i);
		if (idx == st->sel) {
			highlight.corner.x = -RES_SCALE (1);
			highlight.corner.y = y - st->page.lineH
					+ RES_SCALE (1);
			highlight.extent.width =
					st->page.content.extent.width + RES_SCALE (2);
			highlight.extent.height = st->page.lineH;
			SetContextForeGroundColor (DT_COL_SEL_BG);
			DrawFilledRectangle (&highlight);
			dt_draw_text (&st->page,
					0, y,
					st->items[idx], DT_COL_AMBER, maxWidth);
		} else {
			dt_draw_text (&st->page,
					0, y,
					st->items[idx], DT_COL_FG, maxWidth);
		}
	}
	if (st->descRows > 0 && st->descs != NULL && st->sel >= 0
			&& st->sel < st->count) {
		int y = dt_row_baseline (&st->page, st->rows - 1);
		dt_draw_text (&st->page, 0, y,
				st->descs[st->sel], DT_COL_CYAN, maxWidth);
	}
	dt_draw_footer (&st->page,
			"Up/Down: move   PgUp/PgDn: page   Enter: open   Esc/F12: close",
			DT_COL_DIM);
	(void) oldColor;
	dt_page_present (&st->page);
}

static BOOLEAN
dt_list_input (DTListState *st)
{
	int rows = st->rows - st->descRows;
	if (rows < 1)
		rows = 1;
	if (PulsedInputState.menu[KEY_MENU_CANCEL]
			|| PulsedInputState.menu[KEY_DEBUG_TOOLS]) {
		st->result = -1;
		return FALSE;
	}
	if (PulsedInputState.menu[KEY_MENU_UP]) {
		if (st->count > 0)
			st->sel = (st->sel + st->count - 1) % st->count;
		st->redraw = TRUE;
	}
	if (PulsedInputState.menu[KEY_MENU_DOWN]) {
		if (st->count > 0)
			st->sel = (st->sel + 1) % st->count;
		st->redraw = TRUE;
	}
	if (PulsedInputState.menu[KEY_MENU_PAGE_UP]
			|| PulsedInputState.menu[KEY_MENU_LEFT]) {
		st->sel -= rows;
		if (st->sel < 0)
			st->sel = st->count > 0 ? 0 : 0;
		st->redraw = TRUE;
	}
	if (PulsedInputState.menu[KEY_MENU_PAGE_DOWN]
			|| PulsedInputState.menu[KEY_MENU_RIGHT]) {
		st->sel += rows;
		if (st->sel >= st->count)
			st->sel = st->count > 0 ? st->count - 1 : 0;
		st->redraw = TRUE;
	}
	if (PulsedInputState.menu[KEY_MENU_HOME]) {
		st->sel = 0;
		st->redraw = TRUE;
	}
	if (PulsedInputState.menu[KEY_MENU_END]) {
		st->sel = st->count > 0 ? st->count - 1 : 0;
		st->redraw = TRUE;
	}
	if (PulsedInputState.menu[KEY_MENU_SELECT]) {
		if (st->count > 0)
			st->result = st->sel;
		else
			st->result = -1;
		return FALSE;
	}
	if (st->redraw) {
		dt_list_draw (st);
		st->redraw = FALSE;
	}
	dt_wait_frame ();
	return TRUE;
}

static int
dt_choose_list (const char *title, const char *hint,
		const char *const *items, const char *const *descs, int count,
		int *selected)
{
	DTListState st;

	memset (&st, 0, sizeof (st));
	if (count <= 0)
		return -1;
	st.title = title;
	st.hint = hint;
	st.items = items;
	st.descs = descs;
	st.count = count;
	st.sel = (selected != NULL && *selected >= 0 && *selected < count)
			? *selected : 0;
	st.rows = 1;
	st.descRows = descs != NULL ? 2 : 0;
	st.result = -1;
	st.redraw = TRUE;
	if (!dt_page_begin (&st.page))
		return -1;
	st.rows = 1;
	st.InputFunc = dt_list_input;
	dt_list_draw (&st);
	DoInput (&st, TRUE);
	if (selected != NULL && st.result >= 0)
		*selected = st.result;
	dt_page_end (&st.page);
	return st.result;
}

/* -------------------------------------------------------------------------
 * Scrollable text viewer
 * ---------------------------------------------------------------------- */

typedef struct dt_text_state
{
	BOOLEAN (*InputFunc) (struct dt_text_state *);
	DTPage page;
	const char *title;
	const char *hint;
	DTLines lines;
	int top;
	int rows;
	BOOLEAN allowClear;
	BOOLEAN didClear;
	BOOLEAN allowGoToScreen;
	BOOLEAN didGoToScreen;
	BOOLEAN redraw;
} DTTextState;

static void
dt_text_draw (DTTextState *st)
{
	int i;
	int maxTop = st->lines.count - st->rows;
	int maxWidth = st->page.content.extent.width;

	if (maxTop < 0)
		maxTop = 0;
	if (st->top > maxTop)
		st->top = maxTop;
	dt_draw_frame (&st->page, st->title, st->hint);
	st->rows = dt_content_rows (&st->page);
	if (st->rows < 2)
		st->rows = 2;
	{
		int maxTop2 = st->lines.count - st->rows;
		if (maxTop2 < 0)
			maxTop2 = 0;
		if (st->top > maxTop2)
			st->top = maxTop2;
	}
	for (i = 0; i < st->rows; i++) {
		int idx = st->top + i;
		if (idx >= st->lines.count)
			break;
		dt_draw_text (&st->page, 0,
				dt_row_baseline (&st->page, i),
				st->lines.lines[idx], DT_COL_FG, maxWidth);
	}
	dt_draw_footer (&st->page,
			st->allowGoToScreen
				? "Enter: current screen   PgUp/PgDn: scroll   Esc/F12: back"
				: (st->allowClear
					? "Up/Down/PgUp/PgDn: scroll   Del: clear   Esc/F12: close"
					: "Up/Down/PgUp/PgDn: scroll   Esc/F12: close"),
			DT_COL_DIM);
	dt_page_present (&st->page);
}

static BOOLEAN
dt_text_input (DTTextState *st)
{
	int pageRows = st->rows - 1;
	if (pageRows < 1)
		pageRows = 1;
	if (PulsedInputState.menu[KEY_MENU_CANCEL]
			|| PulsedInputState.menu[KEY_DEBUG_TOOLS])
		return FALSE;
	if (st->allowGoToScreen
			&& PulsedInputState.menu[KEY_MENU_SELECT]) {
		st->didGoToScreen = TRUE;
		return FALSE;
	}
	if (PulsedInputState.menu[KEY_MENU_UP]) {
		if (st->top > 0)
			st->top--;
		st->redraw = TRUE;
	}
	if (PulsedInputState.menu[KEY_MENU_DOWN]) {
		if (st->top < st->lines.count - 1)
			st->top++;
		st->redraw = TRUE;
	}
	if (PulsedInputState.menu[KEY_MENU_PAGE_UP]
			|| PulsedInputState.menu[KEY_MENU_LEFT]) {
		st->top -= pageRows;
		if (st->top < 0)
			st->top = 0;
		st->redraw = TRUE;
	}
	if (PulsedInputState.menu[KEY_MENU_PAGE_DOWN]
			|| PulsedInputState.menu[KEY_MENU_RIGHT]) {
		st->top += pageRows;
		if (st->top > st->lines.count - 1)
			st->top = st->lines.count - 1;
		if (st->top < 0)
			st->top = 0;
		st->redraw = TRUE;
	}
	if (PulsedInputState.menu[KEY_MENU_HOME]) {
		st->top = 0;
		st->redraw = TRUE;
	}
	if (PulsedInputState.menu[KEY_MENU_END]) {
		st->top = st->lines.count - 1;
		if (st->top < 0)
			st->top = 0;
		st->redraw = TRUE;
	}
	if (st->allowClear && PulsedInputState.menu[KEY_MENU_DELETE]) {
		st->didClear = TRUE;
		return FALSE;
	}
	if (st->redraw) {
		dt_text_draw (st);
		st->redraw = FALSE;
	}
	dt_wait_frame ();
	return TRUE;
}

static void
dt_text_view (const char *title, const char *hint,
		const char *const *paragraphs, int count, BOOLEAN clear,
		BOOLEAN startBottom, BOOLEAN *didClear,
		BOOLEAN allowGoToScreen, BOOLEAN *didGoToScreen)
{
	DTTextState st;
	int i;

	memset (&st, 0, sizeof (st));
	if (!dt_page_begin (&st.page))
		return;
	st.title = title;
	st.hint = hint;
	st.rows = 2;
	st.allowClear = clear;
	st.didClear = FALSE;
	st.allowGoToScreen = allowGoToScreen;
	st.didGoToScreen = FALSE;
	st.redraw = TRUE;
	dt_set_measure_context (&st.page);
	for (i = 0; i < count; i++)
		dt_wrap_append (&st.lines, paragraphs[i],
				st.page.content.extent.width);
	st.top = (startBottom && st.lines.count > st.rows)
			? st.lines.count - st.rows : 0;
	st.InputFunc = dt_text_input;
	dt_text_draw (&st);
	DoInput (&st, TRUE);
	if (didClear != NULL)
		*didClear = st.didClear;
	if (didGoToScreen != NULL)
		*didGoToScreen = st.didGoToScreen;
	dt_page_end (&st.page);
	dt_lines_free (&st.lines);
}

static void
dt_message_view (const char *title, const char *message)
{
	const char *lines[4];
	char hint[64];
	int count = 0;

	lines[count++] = message != NULL ? message : "";
	snprintf (hint, sizeof (hint), "Esc/F12: close");
	dt_text_view (title, hint, lines, count, FALSE, FALSE, NULL, FALSE, NULL);
}

/* -------------------------------------------------------------------------
 * Convpack tool: scanning, compiling, debug shell
 * ---------------------------------------------------------------------- */

typedef struct
{
	char path[PATH_MAX];
	char world[PATH_MAX];
	char label[520];
	BOOLEAN isPack;
} DTConvItem;

static DTConvItem dt_conv_items[DT_MAX_ITEMS];
static int dt_conv_count = 0;
static BOOLEAN dt_conv_sandbox = TRUE;
static BOOLEAN dt_conv_quick_check = FALSE;
static char dt_conv_roots[1024] = "";
static char dt_conv_root_note[1024] = "";

static void
dt_env_roots (char *buf, size_t size)
{
	const char *roots = getenv ("P6014_CONVPACK_ROOTS");

	if (roots != NULL && roots[0] != '\0')
		snprintf (buf, size, "%s", roots);
	else
		snprintf (buf, size, ".");
}

static BOOLEAN
dt_file_has_program_list (const char *path)
{
	FILE *f;
	char buf[512];
	size_t n;

	f = fopen (path, "rb");
	if (f == NULL)
		return FALSE;
	n = fread (buf, 1, sizeof (buf) - 1, f);
	fclose (f);
	buf[n] = '\0';
	return strstr (buf, "\"programList\"") != NULL;
}

static BOOLEAN
dt_file_regular (const char *path)
{
	struct stat st;
	return stat (path, &st) == 0 && S_ISREG (st.st_mode);
}

static BOOLEAN
dt_dir_exists (const char *path)
{
	struct stat st;
	return stat (path, &st) == 0 && S_ISDIR (st.st_mode);
}

static void
dt_rel_label (const char *root, const char *path, char *out, size_t size)
{
	size_t rootLen = strlen (root);
	if (rootLen > 0 && strncmp (path, root, rootLen) == 0) {
		const char *rel = path + rootLen;
		while (*rel == '/')
			rel++;
		snprintf (out, size, "%s", rel[0] ? rel : path);
	} else {
		snprintf (out, size, "%s", path);
	}
}

static void
dt_scan_dir (const char *root, const char *dir, int depth)
{
	DIR *d;
	struct dirent *ent;

	if (depth > 6 || dt_conv_count >= DT_MAX_ITEMS)
		return;
	d = opendir (dir);
	if (d == NULL)
		return;
	while ((ent = readdir (d)) != NULL && dt_conv_count < DT_MAX_ITEMS) {
		char path[PATH_MAX];
		struct stat st;
		const char *name = ent->d_name;

		if (strcmp (name, ".") == 0 || strcmp (name, "..") == 0)
			continue;
		if (strcmp (name, ".git") == 0 || strcmp (name, "node_modules") == 0
				|| strcmp (name, "dist") == 0
				|| strncmp (name, "build", 5) == 0)
			continue;
		snprintf (path, sizeof (path), "%s/%s", dir, name);
		if (stat (path, &st) != 0)
			continue;
		if (S_ISDIR (st.st_mode)) {
			dt_scan_dir (root, path, depth + 1);
		} else if (S_ISREG (st.st_mode)) {
			size_t nameLen = strlen (name);
			if (strcmp (name, "pack.json") == 0) {
				char world[PATH_MAX];
				DTConvItem *item;
				snprintf (world, sizeof (world), "%s/world.json",
						dir);
				if (!dt_file_regular (world)) {
					/* try one directory up */
					char parent[PATH_MAX];
					char *slash;
					snprintf (parent, sizeof (parent), "%s", dir);
					slash = strrchr (parent, '/');
					if (slash != NULL) {
						*slash = '\0';
						snprintf (world, sizeof (world),
								"%s/world.json",
								slash == parent ? "/" : parent);
					}
				}
				if (dt_file_regular (world)) {
					item = &dt_conv_items[dt_conv_count++];
					memset (item, 0, sizeof (*item));
					snprintf (item->path, sizeof (item->path),
							"%s", path);
					snprintf (item->world, sizeof (item->world),
							"%s", world);
					dt_rel_label (root, path, item->label,
							sizeof (item->label));
					item->isPack = TRUE;
				}
			} else if (nameLen > 9
					&& strcmp (name + nameLen - 9,
							".tzo.json") == 0) {
				DTConvItem *item =
					&dt_conv_items[dt_conv_count++];
				memset (item, 0, sizeof (*item));
				snprintf (item->path, sizeof (item->path), "%s",
						path);
				dt_rel_label (root, path, item->label,
						sizeof (item->label));
				item->isPack = FALSE;
			} else if (nameLen > 5
					&& strcmp (name + nameLen - 5, ".json") == 0
					&& dt_file_has_program_list (path)) {
				DTConvItem *item =
					&dt_conv_items[dt_conv_count++];
				memset (item, 0, sizeof (*item));
				snprintf (item->path, sizeof (item->path), "%s",
						path);
				dt_rel_label (root, path, item->label,
						sizeof (item->label));
				item->isPack = FALSE;
			}
		}
	}
	closedir (d);
}

static void
dt_conv_scan (void)
{
	char roots[1024];
	char *p;

	dt_conv_count = 0;
	dt_env_roots (roots, sizeof (roots));
	snprintf (dt_conv_roots, sizeof (dt_conv_roots), "%s", roots);
	p = roots;
	while (p != NULL && dt_conv_count < DT_MAX_ITEMS) {
		char *sep = strchr (p, ':');
		char root[PATH_MAX];
		size_t len;
		if (sep != NULL)
			*sep = '\0';
		len = strlen (p);
		while (len > 0 && (p[len - 1] == ' ' || p[len - 1] == '\t'))
			p[--len] = '\0';
		if (len > 0) {
			snprintf (root, sizeof (root), "%s", p);
			if (dt_dir_exists (root))
				dt_scan_dir (root, root, 0);
		}
		p = sep != NULL ? sep + 1 : NULL;
	}
	snprintf (dt_conv_root_note, sizeof (dt_conv_root_note),
			"roots: %s  (env P6014_CONVPACK_ROOTS)",
			dt_conv_roots);
}

typedef struct
{
	pid_t pid;
	int fd;
	char *output;
	size_t outputLen;
	size_t outputCap;
	int status;
	BOOLEAN done;
	BOOLEAN cancelled;
	time_t startTime;
} DTProcess;

static void
dt_process_read (DTProcess *proc)
{
	char buf[1024];
	ssize_t n;

	if (proc->fd < 0)
		return;
	while ((n = read (proc->fd, buf, sizeof (buf) - 1)) > 0) {
		if (proc->outputLen + (size_t) n + 1 > proc->outputCap) {
			size_t newCap = proc->outputCap ? proc->outputCap * 2 : 4096;
			while (newCap < proc->outputLen + (size_t) n + 1)
				newCap *= 2;
			proc->output = realloc (proc->output, newCap);
			proc->outputCap = newCap;
		}
		memcpy (proc->output + proc->outputLen, buf, (size_t) n);
		proc->outputLen += (size_t) n;
		proc->output[proc->outputLen] = '\0';
	}
	if (n == 0) {
		close (proc->fd);
		proc->fd = -1;
	}
}

static void
dt_process_free (DTProcess *proc)
{
	if (proc->fd >= 0)
		close (proc->fd);
	free (proc->output);
	proc->output = NULL;
	proc->outputLen = 0;
	proc->outputCap = 0;
}

static BOOLEAN
dt_process_poll (DTProcess *proc)
{
	int status = 0;
	pid_t r;

	if (proc->done)
		return TRUE;
	if (proc->fd >= 0)
		dt_process_read (proc);
	r = waitpid (proc->pid, &status, WNOHANG);
	if (r == proc->pid) {
		if (proc->fd >= 0)
			dt_process_read (proc);
		proc->status = status;
		proc->done = TRUE;
		return TRUE;
	}
	return FALSE;
}

static void
dt_process_cancel (DTProcess *proc)
{
	if (!proc->done && proc->pid > 0)
		kill (proc->pid, SIGTERM);
	proc->cancelled = TRUE;
}

static BOOLEAN
dt_process_start (DTProcess *proc, char *const argv[], const char *cwd)
{
	int pipefd[2];
	pid_t pid;

	memset (proc, 0, sizeof (*proc));
	proc->fd = -1;
	proc->startTime = time (NULL);
	if (pipe (pipefd) != 0)
		return FALSE;
	pid = fork ();
	if (pid < 0) {
		close (pipefd[0]);
		close (pipefd[1]);
		return FALSE;
	}
	if (pid == 0) {
		close (pipefd[0]);
		dup2 (pipefd[1], STDOUT_FILENO);
		dup2 (pipefd[1], STDERR_FILENO);
		close (pipefd[1]);
		if (cwd != NULL && cwd[0] != '\0')
			(void) chdir (cwd);
		execvp (argv[0], argv);
		fprintf (stderr, "exec failed: %s: %s\n", argv[0],
				strerror (errno));
		_exit (127);
	}
	close (pipefd[1]);
	proc->pid = pid;
	proc->fd = pipefd[0];
	{
		int flags = fcntl (proc->fd, F_GETFL, 0);
		if (flags >= 0)
			fcntl (proc->fd, F_SETFL, flags | O_NONBLOCK);
	}
	return TRUE;
}

static void
dt_make_cache_path (const char *packPath, char *out, size_t outSize)
{
	const char *cache = getenv ("P6014_CONVPACK_CACHE");
	const char *cfgDir = getenv ("UQM_CONFIG_DIR");
	const char *tmp = getenv ("TMPDIR");
	char dir[PATH_MAX];
	char name[128];
	unsigned long hash = 2166136261UL;
	const unsigned char *p;
	int i, n = 0;

	if (cache != NULL && cache[0] != '\0')
		snprintf (dir, sizeof (dir), "%s", cache);
	else if (cfgDir != NULL && cfgDir[0] != '\0')
		snprintf (dir, sizeof (dir), "%s/convpack-cache", cfgDir);
	else
		snprintf (dir, sizeof (dir), "%s/p6014-convpack-cache",
				tmp != NULL ? tmp : "/tmp");
	mkdirhier (dir);
	for (p = (const unsigned char *) (packPath != NULL ? packPath : "");
			*p != '\0'; p++)
		hash = (hash ^ *p) * 16777619UL;
	/* last directory name of the pack path, plus a short hash */
	{
		char copy[PATH_MAX];
		char *slash;
		snprintf (copy, sizeof (copy), "%s", packPath != NULL ? packPath : "pack");
		slash = strrchr (copy, '/');
		if (slash != NULL) {
			*slash = '\0';
			slash = strrchr (copy, '/');
			if (slash != NULL)
				snprintf (name, sizeof (name), "%s", slash + 1);
			else
				snprintf (name, sizeof (name), "%s", copy);
		} else
			snprintf (name, sizeof (name), "%s", copy);
	}
	for (i = 0; name[i] != '\0' && n + 1 < (int) sizeof (name); i++) {
		unsigned char c = (unsigned char) name[i];
		if (isalnum (c) || c == '-' || c == '_' || c == '.')
			name[n++] = (char) c;
		else
			name[n++] = '_';
	}
	name[n] = '\0';
	snprintf (out, outSize, "%s/pack_%s_%08lx.tzo.json", dir,
			name[0] ? name : "pack", hash);
}

typedef struct dt_compile_state
{
	BOOLEAN (*InputFunc) (struct dt_compile_state *);
	int rows;
	DTPage page;
	DTProcess proc;
	const char *packLabel;
	char output[PATH_MAX];
	BOOLEAN cancel;
	BOOLEAN redraw;
} DTCompileState;

static void
dt_compile_draw (DTCompileState *st)
{
	char line[512];
	DTLines lines;
	int i;
	int maxWidth = st->page.content.extent.width;

	memset (&lines, 0, sizeof (lines));
	dt_draw_frame (&st->page, "COMPILE CONVPACK",
			dt_conv_sandbox ? "mode: SANDBOX" : "mode: LIVE");
	st->rows = dt_content_rows (&st->page);
	if (st->rows < 2)
		st->rows = 2;
	dt_set_measure_context (&st->page);
	snprintf (line, sizeof (line), "pack: %s",
			st->packLabel != NULL ? st->packLabel : "");
	dt_wrap_append (&lines, line, maxWidth);
	snprintf (line, sizeof (line), "output: %s", st->output);
	dt_wrap_append (&lines, line, maxWidth);
	if (!st->proc.done) {
		snprintf (line, sizeof (line), "compiling... %lds",
				(long) (time (NULL) - st->proc.startTime));
		dt_wrap_append (&lines, line, maxWidth);
	} else {
		snprintf (line, sizeof (line), "exit status: %d",
				WIFEXITED (st->proc.status)
					? WEXITSTATUS (st->proc.status)
					: -1);
		dt_wrap_append (&lines, line, maxWidth);
	}
	dt_wrap_append (&lines, "", maxWidth);
	if (st->proc.output != NULL && st->proc.outputLen > 0)
		dt_wrap_append (&lines, st->proc.output, maxWidth);
	{
		int first = lines.count > st->rows ? lines.count - st->rows : 0;
		for (i = 0; i < st->rows && first + i < lines.count; i++) {
			dt_draw_text (&st->page, 0,
					dt_row_baseline (&st->page, i),
					lines.lines[first + i],
					DT_COL_FG, maxWidth);
		}
	}
	dt_draw_footer (&st->page,
			"Esc: cancel compile   (compiler runs in background)",
			DT_COL_DIM);
	dt_page_present (&st->page);
	dt_lines_free (&lines);
}

static BOOLEAN
dt_compile_input (DTCompileState *st)
{
	if (PulsedInputState.menu[KEY_MENU_CANCEL]
			|| PulsedInputState.menu[KEY_DEBUG_TOOLS]) {
		if (!st->proc.done) {
			dt_process_cancel (&st->proc);
			st->cancel = TRUE;
		}
		return FALSE;
	}
	if (!st->proc.done)
		dt_process_poll (&st->proc);
	if (st->redraw || !st->proc.done) {
		dt_compile_draw (st);
		st->redraw = FALSE;
	}
	if (st->proc.done)
		return FALSE;
	dt_wait_frame ();
	return TRUE;
}

static BOOLEAN
dt_conv_compile (const DTConvItem *item, char *outPath, size_t outSize)
{
	DTCompileState st;
	char *argv[16];
	int argc = 0;
	const char *bin = getenv ("P6014_CONVPACK_BIN");
	const char *cwd = NULL;
	BOOLEAN ok;

	dt_make_cache_path (item->path, outPath, outSize);
	memset (&st, 0, sizeof (st));
	st.packLabel = item->label;
	snprintf (st.output, sizeof (st.output), "%s", outPath);
	st.cancel = FALSE;
	st.redraw = TRUE;
	if (bin != NULL && bin[0] != '\0') {
		argv[argc++] = (char *) bin;
	} else {
		argv[argc++] = (char *) "npx";
		argv[argc++] = (char *) "questmark-convpack";
	}
	argv[argc++] = (char *) "--input";
	argv[argc++] = item->path;
	argv[argc++] = (char *) "--world";
	argv[argc++] = (char *) item->world;
	argv[argc++] = (char *) "--output";
	argv[argc++] = outPath;
	argv[argc] = NULL;

	if (!dt_page_begin (&st.page))
		return FALSE;
	st.rows = 2;
	st.InputFunc = dt_compile_input;
	dt_compile_draw (&st);
	if (!dt_process_start (&st.proc, argv, cwd)) {
		dt_message_view ("COMPILE CONVPACK",
				"failed to start compiler process");
		dt_page_end (&st.page);
		return FALSE;
	}
	DoInput (&st, TRUE);
	ok = !st.cancel && st.proc.done
			&& WIFEXITED (st.proc.status)
			&& WEXITSTATUS (st.proc.status) == 0
			&& dt_file_regular (outPath);
	if (!ok) {
		char msg[512];
		if (st.cancel) {
			snprintf (msg, sizeof (msg), "compile cancelled");
			dt_message_view ("COMPILE CONVPACK", msg);
		} else {
			const char *out = (st.proc.output != NULL
					&& st.proc.outputLen > 0)
					? st.proc.output : "(no output)";
			dt_message_view ("COMPILE FAILED", out);
		}
	}
	dt_page_end (&st.page);
	dt_process_free (&st.proc);
	return ok;
}

/* Debug conversation shell: a terminal-styled view of the Tzo transcript and
 * choices, with a sandbox/live indicator. */
typedef struct dt_conv_state
{
	BOOLEAN (*InputFunc) (struct dt_conv_state *);
	int rows;
	DTPage page;
	const char *label;
	const char *path;
	BOOLEAN sandbox;
	DTLines lines;
	int renderedPages;
	int top;
	int sel;
	int choiceTop;
	BOOLEAN follow;
	BOOLEAN redraw;
	BOOLEAN done;
} DTConvState;

static void
dt_conv_rebuild (DTConvState *st)
{
	int i;
	int maxWidth = st->page.content.extent.width;

	dt_set_measure_context (&st->page);
	dt_lines_free (&st->lines);
	for (i = 0; i < questmarkDebugPageCount (); i++)
		dt_wrap_append (&st->lines, questmarkDebugPage (i), maxWidth);
	if (st->lines.count == 0)
		dt_lines_add (&st->lines, "(no output yet)", 16);
	st->renderedPages = questmarkDebugPageCount ();
	st->follow = TRUE;
}

static void
dt_conv_draw (DTConvState *st)
{
	char hint[320];
	char line[512];
	int transcriptRows;
	int choiceCount = questmarkDebugMenuCount ();
	int choiceVisible = 0;
	int i;
	int maxWidth = st->page.content.extent.width;
	int totalRows = st->rows;

	snprintf (hint, sizeof (hint), "%s  [%s]",
			st->label != NULL ? st->label : "",
			st->sandbox ? "SANDBOX" : "LIVE");
	dt_draw_frame (&st->page, "CONVPACK DEBUG SHELL", hint);
	st->rows = dt_content_rows (&st->page);
	if (st->rows < 3)
		st->rows = 3;
	dt_set_measure_context (&st->page);
	if (questmarkDebugPaused ()) {
		choiceVisible = choiceCount > 6 ? 6 : choiceCount;
		if (st->sel < st->choiceTop)
			st->choiceTop = st->sel;
		if (st->sel >= st->choiceTop + choiceVisible)
			st->choiceTop = st->sel - choiceVisible + 1;
		if (st->choiceTop < 0)
			st->choiceTop = 0;
		if (st->choiceTop > 0
				&& st->choiceTop + choiceVisible > choiceCount)
			st->choiceTop = choiceCount - choiceVisible;
		if (st->choiceTop < 0)
			st->choiceTop = 0;
	} else {
		st->choiceTop = 0;
	}
	transcriptRows = totalRows - (choiceVisible > 0 ? choiceVisible + 1 : 0)
			- 1;
	if (transcriptRows < 1)
		transcriptRows = 1;
	if (st->follow)
		st->top = st->lines.count > transcriptRows
				? st->lines.count - transcriptRows : 0;
	if (st->top > st->lines.count - transcriptRows)
		st->top = st->lines.count - transcriptRows;
	if (st->top < 0)
		st->top = 0;
	for (i = 0; i < transcriptRows; i++) {
		int idx = st->top + i;
		int y = dt_row_baseline (&st->page, i);
		if (idx >= st->lines.count)
			break;
		dt_draw_text (&st->page, 0, y,
				st->lines.lines[idx], DT_COL_FG, maxWidth);
	}
	if (choiceVisible > 0) {
		int baseRow = transcriptRows;
		int y = dt_row_baseline (&st->page, baseRow);
		RECT hl;
		dt_draw_text (&st->page, 0, y,
				"--- CHOOSE ---", DT_COL_DIM, maxWidth);
		for (i = 0; i < choiceVisible; i++) {
			int idx = st->choiceTop + i;
			int row = baseRow + 1 + i;
			if (idx >= choiceCount)
				break;
			y = dt_row_baseline (&st->page, row);
			if (idx == st->sel) {
				hl.corner.x = -RES_SCALE (1);
				hl.corner.y = y - st->page.lineH
						+ RES_SCALE (1);
				hl.extent.width =
					st->page.content.extent.width
					+ RES_SCALE (2);
				hl.extent.height = st->page.lineH;
				SetContextForeGroundColor (DT_COL_SEL_BG);
				DrawFilledRectangle (&hl);
				snprintf (line, sizeof (line), "> %s",
						questmarkDebugMenuLabel (idx));
				dt_draw_text (&st->page,
						0, y,
						line, DT_COL_AMBER, maxWidth);
			} else {
				snprintf (line, sizeof (line), "  %s",
						questmarkDebugMenuLabel (idx));
				dt_draw_text (&st->page,
						0, y,
						line, DT_COL_CYAN, maxWidth);
			}
		}
	}
	if (questmarkDebugEnded ())
		dt_draw_footer (&st->page,
				"ENDED   Enter/Esc: close   PgUp/PgDn: scroll",
				DT_COL_AMBER);
	else if (questmarkDebugPaused ())
		dt_draw_footer (&st->page,
				"Up/Down: choose  Enter: say  PgUp/PgDn: scroll  Esc: abort",
				DT_COL_DIM);
	else
		dt_draw_footer (&st->page,
				"PgUp/PgDn: scroll  Esc: abort", DT_COL_DIM);
	dt_page_present (&st->page);
}

static BOOLEAN
dt_conv_input (DTConvState *st)
{
	if (questmarkDebugPageCount () != st->renderedPages) {
		dt_conv_rebuild (st);
		st->redraw = TRUE;
	}
	if (PulsedInputState.menu[KEY_MENU_CANCEL]
			|| PulsedInputState.menu[KEY_DEBUG_TOOLS]) {
		st->done = TRUE;
		return FALSE;
	}
	if (questmarkDebugEnded ()) {
		if (PulsedInputState.menu[KEY_MENU_SELECT]) {
			st->done = TRUE;
			return FALSE;
		}
		if (PulsedInputState.menu[KEY_MENU_UP]) {
			st->follow = FALSE;
			if (st->top > 0)
				st->top--;
			st->redraw = TRUE;
		}
		if (PulsedInputState.menu[KEY_MENU_DOWN]) {
			st->follow = FALSE;
			if (st->top < st->lines.count - 1)
				st->top++;
			st->redraw = TRUE;
		}
	} else if (questmarkDebugPaused ()) {
		int count = questmarkDebugMenuCount ();
		if (count > 0) {
			if (PulsedInputState.menu[KEY_MENU_UP]) {
				st->sel = (st->sel + count - 1) % count;
				st->redraw = TRUE;
			}
			if (PulsedInputState.menu[KEY_MENU_DOWN]) {
				st->sel = (st->sel + 1) % count;
				st->redraw = TRUE;
			}
			if (PulsedInputState.menu[KEY_MENU_SELECT]) {
				int chosen = st->sel;
				st->sel = 0;
				questmarkDebugSelect (chosen);
				dt_conv_rebuild (st);
				st->redraw = TRUE;
			}
		}
	}
	if (PulsedInputState.menu[KEY_MENU_PAGE_UP]
			|| PulsedInputState.menu[KEY_MENU_LEFT]) {
		st->follow = FALSE;
		st->top -= 5;
		if (st->top < 0)
			st->top = 0;
		st->redraw = TRUE;
	}
	if (PulsedInputState.menu[KEY_MENU_PAGE_DOWN]
			|| PulsedInputState.menu[KEY_MENU_RIGHT]) {
		st->follow = FALSE;
		st->top += 5;
		st->redraw = TRUE;
	}
	if (PulsedInputState.menu[KEY_MENU_HOME]) {
		st->follow = FALSE;
		st->top = 0;
		st->redraw = TRUE;
	}
	if (PulsedInputState.menu[KEY_MENU_END]) {
		st->follow = TRUE;
		st->redraw = TRUE;
	}
	if (st->redraw) {
		dt_conv_draw (st);
		st->redraw = FALSE;
	}
	dt_wait_frame ();
	return TRUE;
}

static void
dt_conv_shell (const char *path, const char *label, BOOLEAN sandbox)
{
	DTConvState st;

	memset (&st, 0, sizeof (st));
	if (!questmarkDebugBegin (path, label, sandbox)) {
		dt_message_view ("CONVPACK DEBUG SHELL",
				questmarkDebugError ());
		return;
	}
	questmarkDebugRun ();
	if (!dt_page_begin (&st.page)) {
		questmarkDebugEnd ();
		return;
	}
	st.label = label;
	st.path = path;
	st.sandbox = sandbox;
	st.sel = 0;
	st.choiceTop = 0;
	st.top = 0;
	st.redraw = TRUE;
	st.rows = 3;
	dt_conv_rebuild (&st);
	st.InputFunc = dt_conv_input;
	dt_conv_draw (&st);
	DoInput (&st, TRUE);
	questmarkDebugEnd ();
	dt_page_end (&st.page);
	dt_lines_free (&st.lines);
}

static void
dt_conv_label_for (const char *path, char *label, size_t size)
{
	const char *base = strrchr (path, '/');
	snprintf (label, size, "%s", base != NULL ? base + 1 : path);
}

typedef struct
{
	char *key;
	char *value;
} DTSnapEntry;

typedef struct
{
	DTSnapEntry *items;
	int count;
	int cap;
} DTSnapshot;

static void
dt_snap_clear (DTSnapshot *snap)
{
	int i;
	for (i = 0; i < snap->count; i++) {
		free (snap->items[i].key);
		free (snap->items[i].value);
	}
	free (snap->items);
	snap->items = NULL;
	snap->count = 0;
	snap->cap = 0;
}

static void
dt_snap_add (DTSnapshot *snap, const char *key, const char *value)
{
	DTSnapEntry *e;

	if (snap->count == snap->cap) {
		int newCap = snap->cap ? snap->cap * 2 : 64;
		snap->items = realloc (snap->items,
				(size_t) newCap * sizeof (*snap->items));
		snap->cap = newCap;
	}
	e = &snap->items[snap->count++];
	e->key = strdup (key != NULL ? key : "");
	e->value = strdup (value != NULL ? value : "");
}

static void
dt_snap_addf (DTSnapshot *snap, const char *key, const char *fmt, ...)
{
	char buf[512];
	va_list ap;

	va_start (ap, fmt);
	vsnprintf (buf, sizeof (buf), fmt, ap);
	va_end (ap);
	dt_snap_add (snap, key, buf);
}

static int
dt_snap_cmp (const void *a, const void *b)
{
	const DTSnapEntry *ea = (const DTSnapEntry *) a;
	const DTSnapEntry *eb = (const DTSnapEntry *) b;
	return strcmp (ea->key, eb->key);
}

static void
dt_snap_prop_cb (const char *name, int kind, double number,
		const char *string, void *user)
{
	DTSnapshot *snap = (DTSnapshot *) user;
	char key[320];

	snprintf (key, sizeof (key), "state.%s", name);
	if (kind == 1)
		dt_snap_addf (snap, key, "%g", number);
	else
		dt_snap_add (snap, key, string != NULL ? string : "");
}

static void
dt_global_snapshot (DTSnapshot *snap)
{
	char starName[128] = "(none)";

	memset (snap, 0, sizeof (*snap));
	if (CurStarDescPtr != NULL)
		GetClusterName (CurStarDescPtr, (UNICODE *) starName);
	dt_snap_addf (snap, "runtime.activity", "0x%04X",
			(unsigned) GLOBAL (CurrentActivity));
	dt_snap_addf (snap, "runtime.ip_planet", "%u",
			(unsigned) GLOBAL (ip_planet));
	dt_snap_addf (snap, "runtime.in_orbit", "%u",
			(unsigned) GLOBAL (in_orbit));
	dt_snap_addf (snap, "clock.year", "%u",
			(unsigned) GLOBAL (GameClock.year_index));
	dt_snap_addf (snap, "clock.month", "%u",
			(unsigned) GLOBAL (GameClock.month_index));
	dt_snap_addf (snap, "clock.day", "%u",
			(unsigned) GLOBAL (GameClock.day_index));
	dt_snap_add (snap, "sis.captain", GLOBAL_SIS (CommanderName));
	dt_snap_add (snap, "sis.ship", GLOBAL_SIS (ShipName));
	dt_snap_addf (snap, "sis.crew", "%u",
			(unsigned) GLOBAL_SIS (CrewEnlisted));
	dt_snap_addf (snap, "sis.fuel", "%u",
			(unsigned) GLOBAL_SIS (FuelOnBoard));
	dt_snap_addf (snap, "sis.RU", "%u",
			(unsigned) GLOBAL_SIS (ResUnits));
	dt_snap_addf (snap, "sis.landers", "%u",
			(unsigned) GLOBAL_SIS (NumLanders));
	dt_snap_addf (snap, "sis.element_mass", "%u",
			(unsigned) GLOBAL_SIS (TotalElementMass));
	dt_snap_addf (snap, "sis.log", "%d,%d",
			(int) GLOBAL_SIS (log_x), (int) GLOBAL_SIS (log_y));
	dt_snap_add (snap, "sis.star", starName);
	forEachGameStateProp (dt_snap_prop_cb, snap);
	if (snap->count > 1)
		qsort (snap->items, (size_t) snap->count,
				sizeof (*snap->items), dt_snap_cmp);
}

static void
dt_diff_line (DTLines *lines, const char *fmt, ...)
{
	char buf[1024];
	va_list ap;

	va_start (ap, fmt);
	vsnprintf (buf, sizeof (buf), fmt, ap);
	va_end (ap);
	dt_lines_add (lines, buf, strlen (buf));
}

static void
dt_diff_global (DTLines *lines, const DTSnapshot *before,
		const DTSnapshot *after)
{
	int i = 0, j = 0;
	int startCount = lines->count;

	while (i < before->count || j < after->count) {
		int cmp;
		if (i >= before->count)
			cmp = 1;
		else if (j >= after->count)
			cmp = -1;
		else
			cmp = strcmp (before->items[i].key, after->items[j].key);
		if (cmp < 0) {
			dt_diff_line (lines, "- %s = %s",
					before->items[i].key,
					before->items[i].value);
			i++;
		} else if (cmp > 0) {
			dt_diff_line (lines, "+ %s = %s",
					after->items[j].key,
					after->items[j].value);
			j++;
		} else {
			if (strcmp (before->items[i].value,
					after->items[j].value) != 0) {
				dt_diff_line (lines, "~ %s: %s -> %s",
						after->items[j].key,
						before->items[i].value,
						after->items[j].value);
			}
			i++;
			j++;
		}
	}
	if (lines->count == startCount)
		dt_lines_add (lines, "(no global setting changes)",
				sizeof ("(no global setting changes)") - 1);
}

static BOOLEAN
dt_show_run_diff (const char *label, BOOLEAN sandbox, BOOLEAN quick,
		const DTSnapshot *before)
{
	DTLines lines;
	DTSnapshot after;
	const char **ptrs;
	char hint[320];
	int i;
	BOOLEAN goToScreen = FALSE;

	memset (&lines, 0, sizeof (lines));
	dt_global_snapshot (&after);

	dt_lines_add (&lines, "== TZO CONTEXT ==",
			sizeof ("== TZO CONTEXT ==") - 1);
	if (questmarkDebugContextDiffReady()) {
		for (i = 0; i < questmarkDebugContextDiffCount (); i++)
			dt_lines_add (&lines,
					questmarkDebugContextDiffLine (i),
					strlen (questmarkDebugContextDiffLine (i)));
	} else {
		dt_lines_add (&lines, "(no Tzo context snapshot)",
				sizeof ("(no Tzo context snapshot)") - 1);
	}
	dt_lines_add (&lines, "", 0);
	dt_lines_add (&lines, "== GLOBAL SETTINGS ==",
			sizeof ("== GLOBAL SETTINGS ==") - 1);
	dt_diff_global (&lines, before, &after);

	snprintf (hint, sizeof (hint), "%s [%s]%s",
			label != NULL ? label : "",
			sandbox ? "SANDBOX" : "LIVE",
			quick ? " QUICK" : "");
	ptrs = malloc ((size_t) lines.count * sizeof (*ptrs));
	for (i = 0; i < lines.count; i++)
		ptrs[i] = lines.lines[i];
	dt_text_view ("DEBUG RUN DIFF", hint, ptrs, lines.count,
			FALSE, FALSE, NULL, TRUE, &goToScreen);
	free (ptrs);
	dt_lines_free (&lines);
	dt_snap_clear (&after);
	return goToScreen;
}

static void
dt_conv_play (const char *path, const char *label, BOOLEAN sandbox)
{
	FRAME backdrop = NULL;
	DTSnapshot globalBefore;
	BOOLEAN quick = dt_conv_quick_check;
	BOOLEAN ran = FALSE;

	dt_global_snapshot (&globalBefore);
	if (quick) {
		dt_conv_shell (path, label, sandbox);
		if (questmarkDebugContextDiffReady ())
			ran = TRUE;
	} else {
		/* The real comm player draws over the live Screen and does not restore
		 * the previous screen itself (the normal game loop redraws it next
		 * frame).  We are paused inside a modal DoInput loop, so capture the
		 * screen underneath and put it back when playback returns; otherwise
		 * the debug overlay's saved frame would contain the finished comm
		 * screen and the conversation would reappear after closing the menu. */
		backdrop = dt_getScreen ();
		DebugTools_TraceLog ("real conversation start: %s [%s]", label,
				sandbox ? "sandbox" : "LIVE");
		if (!DebugPlayConversation (path, sandbox)) {
			const char *err = questmarkDebugError ();
			char msg[480];
			if (err == NULL || err[0] == '\0')
				err = "a conversation is already active";
			snprintf (msg, sizeof (msg),
					"Could not start real conversation playback: %s",
					err);
			DebugTools_TraceLog ("real conversation failed: %s", label);
			if (backdrop != NULL) {
				dt_putScreen (backdrop);
				DestroyDrawable (ReleaseDrawable (backdrop));
			}
			dt_snap_clear (&globalBefore);
			dt_message_view ("CONVPACK PLAYBACK", msg);
			return;
		}
		if (backdrop != NULL) {
			dt_putScreen (backdrop);
			DestroyDrawable (ReleaseDrawable (backdrop));
		}
		DebugTools_TraceLog ("real conversation done: %s", label);
		ran = TRUE;
	}
	if (ran && dt_show_run_diff (label, sandbox, quick, &globalBefore))
		dt_leave_overlay = TRUE;
	dt_snap_clear (&globalBefore);
}

static void
dt_convpack_tool (void)
{
	char labels[DT_MAX_ITEMS][620];
	const char *pickPtrs[DT_MAX_ITEMS];
	int pickIndex[DT_MAX_ITEMS];
	int pickCount;
	int sel = 0;
	char sandboxItem[64];
	char playbackItem[96];

	dt_conv_scan ();
	while (TRUE) {
		int n = 0;
		int choice;
		int packCount = 0, scriptCount = 0;
		int i;
		const char *nav[5];
		for (i = 0; i < dt_conv_count; i++) {
			if (dt_conv_items[i].isPack)
				packCount++;
			else
				scriptCount++;
		}
		snprintf (sandboxItem, sizeof (sandboxItem),
				"Sandbox mode: %s",
				dt_conv_sandbox ? "ON (engine state untouched)"
						: "OFF (LIVE: syncs engine state)");
		nav[n++] = sandboxItem;
		snprintf (playbackItem, sizeof (playbackItem),
				"Quick check (terminal shell): %s",
				dt_conv_quick_check ? "ON"
						: "OFF (real conversation player)");
		nav[n++] = playbackItem;
		snprintf (labels[0], sizeof (labels[0]),
				"Compile & play convpack... (%d packs)",
				packCount);
		nav[n++] = labels[0];
		snprintf (labels[1], sizeof (labels[1]),
				"Play Tzo script... (%d scripts)",
				scriptCount);
		nav[n++] = labels[1];
		nav[n++] = "Reload pack list";
		choice = dt_choose_list ("CONVPACK", dt_conv_root_note, nav,
				NULL, n, &sel);
		if (choice < 0)
			break;
		if (choice == 0) {
			dt_conv_sandbox = !dt_conv_sandbox;
			continue;
		}
		if (choice == 1) {
			dt_conv_quick_check = !dt_conv_quick_check;
			continue;
		}
		if (choice == 4) {
			dt_conv_scan ();
			sel = 0;
			continue;
		}
		pickCount = 0;
		{
			int i;
			for (i = 0; i < dt_conv_count
					&& pickCount < DT_MAX_ITEMS; i++) {
				if ((choice == 2 && dt_conv_items[i].isPack)
						|| (choice == 3
						&& !dt_conv_items[i].isPack)) {
					snprintf (labels[pickCount],
							sizeof (labels[pickCount]),
							"%s", dt_conv_items[i].label);
					pickPtrs[pickCount] =
							labels[pickCount];
					pickIndex[pickCount] = i;
					pickCount++;
				}
			}
		}
		if (pickCount == 0) {
			dt_message_view ("CONVPACK",
					"No matching files found in the convpack roots. Set P6014_CONVPACK_ROOTS.");
			continue;
		}
		{
			int itemSel = 0;
			int picked = dt_choose_list (
					choice == 2 ? "COMPILE & PLAY CONVPACK"
						: "PLAY TZO SCRIPT",
					dt_conv_root_note,
					pickPtrs, NULL, pickCount, &itemSel);
			char outPath[PATH_MAX];
			char label[520];
			if (picked < 0)
				continue;
			{
				DTConvItem *item =
					&dt_conv_items[pickIndex[picked]];
				dt_conv_label_for (item->path, label,
						sizeof (label));
				if (choice == 2) {
					DebugTools_TraceLog ("compile start: %s",
							item->label);
					if (!dt_conv_compile (item, outPath,
							sizeof (outPath))) {
						DebugTools_TraceLog (
							"compile failed: %s",
							item->label);
						continue;
					}
					DebugTools_TraceLog (
						"compile ok: %s",
						item->label);
					dt_conv_play (outPath, label,
							dt_conv_sandbox);
					if (dt_leave_overlay)
						return;
				} else {
					dt_conv_play (item->path, label,
							dt_conv_sandbox);
					if (dt_leave_overlay)
						return;
				}
			}
		}
	}
}

/* -------------------------------------------------------------------------
 * Global state viewer
 * ---------------------------------------------------------------------- */

typedef struct
{
	char *text;
} DTLineBuf;

static void
dt_line_add_fmt (DTLineBuf **lines, int *count, int *cap, const char *fmt, ...)
{
	char buf[768];
	va_list ap;
	int n;

	va_start (ap, fmt);
	vsnprintf (buf, sizeof (buf), fmt, ap);
	va_end (ap);
	if (*count == *cap) {
		int newCap = *cap ? *cap * 2 : 128;
		*lines = realloc (*lines, (size_t) newCap * sizeof (**lines));
		*cap = newCap;
	}
	n = (int) strlen (buf);
	(*lines)[*count].text = malloc ((size_t) n + 1);
	strcpy ((*lines)[*count].text, buf);
	(*count)++;
}

typedef struct
{
	char name[160];
	int kind;
	double number;
	char *string;
} DTProp;

static DTProp *dt_props = NULL;
static int dt_prop_count = 0;
static int dt_prop_cap = 0;

static void
dt_state_prop_cb (const char *name, int kind, double number,
		const char *string, void *user)
{
	DTProp *prop;

	(void) user;
	if (dt_prop_count == dt_prop_cap) {
		int newCap = dt_prop_cap ? dt_prop_cap * 2 : 128;
		dt_props = realloc (dt_props,
				(size_t) newCap * sizeof (*dt_props));
		dt_prop_cap = newCap;
	}
	prop = &dt_props[dt_prop_count++];
	snprintf (prop->name, sizeof (prop->name), "%s", name);
	prop->kind = kind;
	prop->number = number;
	prop->string = string != NULL ? strdup (string) : NULL;
}

static int
dt_prop_cmp (const void *a, const void *b)
{
	return strcmp (((const DTProp *) a)->name,
			((const DTProp *) b)->name);
}

static void
dt_state_free_props (void)
{
	int i;
	for (i = 0; i < dt_prop_count; i++)
		free (dt_props[i].string);
	free (dt_props);
	dt_props = NULL;
	dt_prop_count = 0;
	dt_prop_cap = 0;
}

static void
dt_state_tool (void)
{
	DTLineBuf *lines = NULL;
	int count = 0, cap = 0;
	int i;
	const char **ptrs;
	const char *label = NULL;
	char starName[128] = "(none)";

	if (CurStarDescPtr != NULL)
		GetClusterName (CurStarDescPtr, (UNICODE *) starName);

	dt_line_add_fmt (&lines, &count, &cap, "== RUNTIME ==");
	dt_line_add_fmt (&lines, &count, &cap,
			"activity: 0x%04X  low=0x%02X  ip_planet=%u  in_orbit=%u",
			(unsigned) GLOBAL (CurrentActivity),
			(unsigned) LOBYTE (GLOBAL (CurrentActivity)),
			(unsigned) GLOBAL (ip_planet),
			(unsigned) GLOBAL (in_orbit));
	dt_line_add_fmt (&lines, &count, &cap,
			"clock: year=%u month=%u day=%u",
			(unsigned) GLOBAL (GameClock.year_index),
			(unsigned) GLOBAL (GameClock.month_index),
			(unsigned) GLOBAL (GameClock.day_index));
	dt_line_add_fmt (&lines, &count, &cap,
			"log: x=%d y=%d  star=%s  index=%d",
			(int) GLOBAL_SIS (log_x), (int) GLOBAL_SIS (log_y),
			starName, CurStarDescPtr != NULL
				? (int) CurStarDescPtr->Index : -1);

	dt_line_add_fmt (&lines, &count, &cap, "== SIS ==");
	dt_line_add_fmt (&lines, &count, &cap,
			"captain: %s  ship: %s",
			GLOBAL_SIS (CommanderName), GLOBAL_SIS (ShipName));
	dt_line_add_fmt (&lines, &count, &cap,
			"crew=%u  fuel=%u  RU=%u  landers=%u  element_mass=%u",
			(unsigned) GLOBAL_SIS (CrewEnlisted),
			(unsigned) GLOBAL_SIS (FuelOnBoard),
			(unsigned) GLOBAL_SIS (ResUnits),
			(unsigned) GLOBAL_SIS (NumLanders),
			(unsigned) GLOBAL_SIS (TotalElementMass));

	dt_line_add_fmt (&lines, &count, &cap, "== QUESTS ==");
	dt_line_add_fmt (&lines, &count, &cap,
			"debug shell: %s%s%s",
			questmarkDebugIsActive () ? "active: " : "inactive",
			questmarkDebugIsActive () ? questmarkDebugLabel () : "",
			questmarkDebugIsActive ()
				? (questmarkDebugSandbox () ? " (sandbox)"
						: " (LIVE)") : "");
	dt_line_add_fmt (&lines, &count, &cap,
			"debug page count: %d  menu: %d  ended: %d",
			questmarkDebugPageCount (),
			questmarkDebugMenuCount (),
			(int) questmarkDebugEnded ());

	dt_prop_count = 0;
	forEachGameStateProp (dt_state_prop_cb, NULL);
	qsort (dt_props, (size_t) dt_prop_count, sizeof (*dt_props),
			dt_prop_cmp);
	dt_line_add_fmt (&lines, &count, &cap, "== NAMED STATE (%d) ==",
			dt_prop_count);
	for (i = 0; i < dt_prop_count; i++) {
		if (dt_props[i].kind == 1)
			dt_line_add_fmt (&lines, &count, &cap,
					"%s = %g", dt_props[i].name,
					dt_props[i].number);
		else
			dt_line_add_fmt (&lines, &count, &cap,
					"%s = \"%s\"", dt_props[i].name,
					dt_props[i].string != NULL
						? dt_props[i].string : "");
	}
	dt_state_free_props ();

	ptrs = malloc ((size_t) count * sizeof (*ptrs));
	for (i = 0; i < count; i++)
		ptrs[i] = lines[i].text;
	dt_text_view ("GLOBAL STATE", "Esc/F12: close   PgUp/PgDn: scroll",
			ptrs, count, FALSE, FALSE, NULL, FALSE, NULL);
	free (ptrs);
	for (i = 0; i < count; i++)
		free (lines[i].text);
	free (lines);
}

/* -------------------------------------------------------------------------
 * Action trace viewer
 * ---------------------------------------------------------------------- */

static void
dt_trace_tool (void)
{
	DTLineBuf *lines = NULL;
	const char **ptrs;
	int count = 0, cap = 0;
	int i, n;
	BOOLEAN didClear = FALSE;

	if (dt_trace_count == 0) {
		dt_line_add_fmt (&lines, &count, &cap,
				"(no trace entries)");
	} else {
		int start = dt_trace_head - dt_trace_count;
		if (start < 0)
			start += DT_TRACE_MAX;
		for (i = 0; i < dt_trace_count; i++) {
			int idx = (start + i) % DT_TRACE_MAX;
			dt_line_add_fmt (&lines, &count, &cap, "%s",
					dt_trace[idx]);
		}
	}
	n = count;
	ptrs = malloc ((size_t) n * sizeof (*ptrs));
	for (i = 0; i < n; i++)
		ptrs[i] = lines[i].text;
	dt_text_view ("ACTION TRACE", "Esc/F12: close   Del: clear",
			ptrs, n, TRUE, TRUE, &didClear, FALSE, NULL);
	if (didClear)
		DebugTools_TraceClear ();
	free (ptrs);
	for (i = 0; i < n; i++)
		free (lines[i].text);
	free (lines);
}

/* -------------------------------------------------------------------------
 * Registry / entry point
 * ---------------------------------------------------------------------- */

static void
dt_register_builtins (void)
{
	if (dt_initialized)
		return;
	dt_initialized = TRUE;
	DebugTools_RegisterTool ("convpack", "Convpack",
			"Compile and play local Conversation Packs and Tzo scripts",
			dt_convpack_tool);
	DebugTools_RegisterTool ("state", "Global State",
			"View runtime, SIS, named engine state and debug shell info",
			dt_state_tool);
	DebugTools_RegisterTool ("trace", "Action Trace",
			"View the recent convpack action/signal/engine trace",
			dt_trace_tool);
}

void
DebugTools_Init (void)
{
	dt_register_builtins ();
}

void
DebugTools_RegisterTool (const char *id, const char *label,
		const char *description, DebugToolFn run)
{
	if (dt_tool_count >= DT_MAX_TOOLS || run == NULL)
		return;
	dt_tools[dt_tool_count].id = id;
	dt_tools[dt_tool_count].label = label;
	dt_tools[dt_tool_count].description = description;
	dt_tools[dt_tool_count].run = run;
	dt_tool_count++;
}

BOOLEAN
DebugTools_IsActive (void)
{
	return dt_active_depth > 0;
}

void
DebugTools_Open (void)
{
	const char *labels[DT_MAX_TOOLS];
	const char *descs[DT_MAX_TOOLS];
	int sel = 0;
	int i;

	dt_register_builtins ();
	if (dt_tool_count == 0)
		return;
	dt_leave_overlay = FALSE;
	dt_active_depth++;
	while (!dt_leave_overlay) {
		int chosen;
		for (i = 0; i < dt_tool_count; i++) {
			labels[i] = dt_tools[i].label;
			descs[i] = dt_tools[i].description;
		}
		chosen = dt_choose_list ("P6014 DEBUG TOOLS",
				"F12 / Esc: close", labels, descs,
				dt_tool_count, &sel);
		if (chosen < 0)
			break;
		dt_tools[chosen].run ();
	}
	dt_active_depth--;
}
