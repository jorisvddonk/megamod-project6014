/*
 * Runtime half of the HD content audit (tools/audit-hd-content.py).
 *
 * The assembler runs the audit and writes `p6014-sd-audit.txt` into the
 * assembled content root:
 *
 *     # id<TAB>framesize<TAB>source
 *     graphics.flagship<TAB>52x52<TAB>addons/p6014-hd/nav/explorer_ip-mmod.ani
 *
 * Those are the ids whose campaign art is SD-sized while an HD mode is
 * active. This file is read once, lazily, on the first graphic load in an HD
 * mode, and every listed id is warned about once when it is loaded:
 *
 *     [p6014] SD art in HD mode: graphics.flagship (52x52 frame from
 *     addons/p6014-hd/nav/explorer_ip-mmod.ani)
 *
 * It only logs. Loading is never blocked, replaced or reordered, and in SD
 * mode (resolution factor 0) nothing is read at all. Classic builds do not
 * compile this file.
 */

#include "sd_audit.h"

#include "compat.h"   /* p6014_log */
#include "options.h"  /* contentDir, resolutionFactor */

#include "libs/log.h"
#include "libs/reslib.h"

#include <stdlib.h>
#include <string.h>

#define SD_AUDIT_FILE "p6014-sd-audit.txt"
#define SD_AUDIT_MAX_ENTRIES 128
#define SD_AUDIT_MAX_WARNINGS 64
#define SD_AUDIT_ID_LEN 64
#define SD_AUDIT_SIZE_LEN 16
#define SD_AUDIT_SRC_LEN 160

typedef struct
{
	char id[SD_AUDIT_ID_LEN];
	char size[SD_AUDIT_SIZE_LEN];
	char source[SD_AUDIT_SRC_LEN];
	int warned;
} SD_AUDIT_ENTRY;

static SD_AUDIT_ENTRY sd_audit[SD_AUDIT_MAX_ENTRIES];
static int sd_audit_entries;
static int sd_audit_loaded;
static int sd_audit_warnings;
static int sd_audit_suppressed;

/* Copy at most dst_len-1 bytes of src up to `end` into dst. */
static void
copy_field (char *dst, size_t dst_len, const char *src, const char *end)
{
	size_t len;

	if (!src || !end || end <= src || dst_len == 0)
		return;
	len = (size_t) (end - src);
	if (len > dst_len - 1)
		len = dst_len - 1;
	memcpy (dst, src, len);
	dst[len] = '\0';
}

static void
trim_tail (char *s)
{
	size_t n = strlen (s);

	while (n > 0 && (s[n - 1] == '\r' || s[n - 1] == '\n'
			|| s[n - 1] == ' ' || s[n - 1] == '\t'))
		s[--n] = '\0';
}

static void
parse_line (const char *line, const char *end)
{
	const char *tab1, *tab2;
	SD_AUDIT_ENTRY *e;

	while (line < end && (*line == ' ' || *line == '\t'))
		line++;
	if (line >= end || *line == '#' || *line == '\n' || *line == '\r')
		return;
	if (sd_audit_entries >= SD_AUDIT_MAX_ENTRIES)
		return;

	tab1 = memchr (line, '\t', (size_t) (end - line));
	if (!tab1)
		return;
	tab2 = memchr (tab1 + 1, '\t', (size_t) (end - tab1 - 1));

	e = &sd_audit[sd_audit_entries];
	memset (e, 0, sizeof (*e));
	copy_field (e->id, sizeof (e->id), line, tab1);
	if (tab2)
	{
		copy_field (e->size, sizeof (e->size), tab1 + 1, tab2);
		copy_field (e->source, sizeof (e->source), tab2 + 1, end);
	}
	else
	{
		copy_field (e->size, sizeof (e->size), tab1 + 1, end);
	}
	trim_tail (e->id);
	trim_tail (e->size);
	trim_tail (e->source);
	if (e->id[0])
	{
		sd_audit_entries++;
		log_add (log_Debug, "P6014: SD-in-HD watch list: %s (%s from %s)",
				e->id, e->size, e->source);
	}
}

static void
load_audit_file (void)
{
	uio_Stream *fp;
	long len;
	char *buf, *p, *file_end;

	if (contentDir == NULL)
		return; /* try again on the next load */

	fp = res_OpenResFile (contentDir, SD_AUDIT_FILE, "rb");
	if (fp == NULL)
	{
		/* Normal for content assembled before the audit existed, and for
		 * any hand-made content tree: not an error, just no watch list. */
		sd_audit_loaded = 1;
		return;
	}
	len = (long) LengthResFile (fp);
	if (len <= 0)
	{
		res_CloseResFile (fp);
		sd_audit_loaded = 1;
		return;
	}
	buf = HMalloc ((size_t) len);
	if (buf == NULL)
	{
		res_CloseResFile (fp);
		sd_audit_loaded = 1;
		return;
	}
	if (ReadResFile (buf, 1, (size_t) len, fp) != (size_t) len)
	{
		HFree (buf);
		res_CloseResFile (fp);
		sd_audit_loaded = 1;
		return;
	}
	res_CloseResFile (fp);

	file_end = buf + len;
	for (p = buf; p < file_end; )
	{
		char *nl = memchr (p, '\n', (size_t) (file_end - p));
		char *line_end = nl ? nl : file_end;

		parse_line (p, line_end);
		p = nl ? nl + 1 : file_end;
	}

	HFree (buf);
	sd_audit_loaded = 1;

	log_add (log_Info, "P6014: HD content audit watch list: %d SD-in-HD "
			"%s", sd_audit_entries,
			sd_audit_entries == 1 ? "resource" : "resources");
}

void
p6014_sd_audit_check (const char *res_id)
{
	int i;

	if (res_id == NULL || !*res_id)
		return;
	/* SD mode loads SD art on purpose: nothing to warn about. */
	if (resolutionFactor < 1)
		return;

	if (!sd_audit_loaded)
		load_audit_file ();
	if (!sd_audit_loaded || sd_audit_entries == 0)
		return;

	for (i = 0; i < sd_audit_entries; i++)
	{
		SD_AUDIT_ENTRY *e = &sd_audit[i];

		if (e->warned || strcmp (e->id, res_id) != 0)
			continue;
		e->warned = 1;
		if (sd_audit_warnings >= SD_AUDIT_MAX_WARNINGS)
		{
			sd_audit_suppressed++;
			return;
		}
		sd_audit_warnings++;
		p6014_log ("SD art in HD mode: %s (%s frame from %s)",
				e->id, e->size, e->source);
		log_add (log_Warning, "P6014: SD art in HD mode: %s (%s frame "
				"from %s)", e->id, e->size, e->source);
		return;
	}
}
