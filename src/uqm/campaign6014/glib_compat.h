/*
 * Minimal glib subset used by Project 6014's conversation manager
 * (conversation.c). MegaMod has no glib dependency, so the handful of
 * functions that file needs are provided here.
 */
#ifndef CAMPAIGN6014_GLIB_COMPAT_H
#define CAMPAIGN6014_GLIB_COMPAT_H

#include <stdarg.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct GSList
{
	void *data;
	struct GSList *next;
} GSList;

typedef struct GHashTable GHashTable;

#define g_slist_next(node)      ((node) ? (node)->next : NULL)
#define GINT_TO_POINTER(i)      ((void *) (long) (i))
#define GPOINTER_TO_INT(p)      ((int) (long) (p))

typedef int gboolean;

void *g_malloc (size_t n);
void *g_malloc0 (size_t n);
void g_free (void *p);
char *g_strdup (const char *s);
char *g_strdup_printf (const char *fmt, ...);
int g_strcmp0 (const char *a, const char *b);
void g_warning (const char *fmt, ...);

#define g_new(type, count)      ((type *) g_malloc (sizeof (type) * (count)))
#define g_new0(type, count)     ((type *) g_malloc0 (sizeof (type) * (count)))

GSList *g_slist_append (GSList *list, void *data);
GSList *g_slist_prepend (GSList *list, void *data);
GSList *g_slist_reverse (GSList *list);
GSList *g_slist_nth (GSList *list, unsigned n);
GSList *g_slist_find_custom_impl (GSList *list, const void *data,
		int (*func) (const void *, const void *));
#define g_slist_find_custom(list, data, f) \
	g_slist_find_custom_impl ((list), (data), \
			(int (*) (const void *, const void *)) (f))
unsigned g_slist_length (GSList *list);
void g_slist_free (GSList *list);
void g_slist_free_full_impl (GSList *list, void (*free_func) (void *));
/* callers pass typed destructors/comparators; cast like glib's variadic API */
#define g_slist_free_full(list, f) \
	g_slist_free_full_impl ((list), (void (*) (void *)) (f))

GHashTable *g_hash_table_new_full (unsigned (*hash) (const void *),
		int (*equal) (const void *, const void *),
		void (*key_destroy) (void *), void (*value_destroy) (void *));
void g_hash_table_remove_all (GHashTable *table);
void g_hash_table_insert (GHashTable *table, void *key, void *value);
void *g_hash_table_lookup (GHashTable *table, const void *key);

unsigned g_str_hash (const void *s);
int g_str_equal (const void *a, const void *b);

#endif
