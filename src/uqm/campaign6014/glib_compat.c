/* See glib_compat.h. */
#include "campaign6014/glib_compat.h"

#include "libs/memlib.h"

void *
g_malloc (size_t n)
{
	return HMalloc (n ? n : 1);
}

void *
g_malloc0 (size_t n)
{
	return HCalloc (n ? n : 1);
}

void
g_free (void *p)
{
	if (p)
		HFree (p);
}

char *
g_strdup (const char *s)
{
	if (!s)
		return NULL;
	{
		size_t n = strlen (s) + 1;
		char *d = HMalloc (n);
		memcpy (d, s, n);
		return d;
	}
}

char *
g_strdup_printf (const char *fmt, ...)
{
	va_list ap;
	int n;
	char *buf;

	va_start (ap, fmt);
	n = vsnprintf (NULL, 0, fmt, ap);
	va_end (ap);
	if (n < 0)
		return NULL;

	buf = HMalloc ((size_t) n + 1);
	va_start (ap, fmt);
	vsnprintf (buf, (size_t) n + 1, fmt, ap);
	va_end (ap);
	return buf;
}

int
g_strcmp0 (const char *a, const char *b)
{
	if (a == b)
		return 0;
	if (!a)
		return -1;
	if (!b)
		return 1;
	return strcmp (a, b);
}

void
g_warning (const char *fmt, ...)
{
	va_list ap;

	fprintf (stderr, "warning: ");
	va_start (ap, fmt);
	vfprintf (stderr, fmt, ap);
	va_end (ap);
	fputc ('\n', stderr);
}

GSList *
g_slist_append (GSList *list, void *data)
{
	GSList *node, *tail;

	node = HMalloc (sizeof (*node));
	node->data = data;
	node->next = NULL;
	if (!list)
		return node;
	for (tail = list; tail->next; tail = tail->next)
		;
	tail->next = node;
	return list;
}

GSList *
g_slist_prepend (GSList *list, void *data)
{
	GSList *node = HMalloc (sizeof (*node));

	node->data = data;
	node->next = list;
	return node;
}

GSList *
g_slist_reverse (GSList *list)
{
	GSList *prev = NULL;

	while (list)
	{
		GSList *next = list->next;

		list->next = prev;
		prev = list;
		list = next;
	}
	return prev;
}

GSList *
g_slist_nth (GSList *list, unsigned n)
{
	while (list && n--)
		list = list->next;
	return list;
}

GSList *
g_slist_find_custom_impl (GSList *list, const void *data,
		int (*func) (const void *, const void *))
{
	while (list)
	{
		if (func (list->data, data) == 0)
			return list;
		list = list->next;
	}
	return NULL;
}

unsigned
g_slist_length (GSList *list)
{
	unsigned n = 0;

	while (list)
	{
		++n;
		list = list->next;
	}
	return n;
}

void
g_slist_free (GSList *list)
{
	while (list)
	{
		GSList *next = list->next;

		HFree (list);
		list = next;
	}
}

void
g_slist_free_full_impl (GSList *list, void (*free_func) (void *))
{
	while (list)
	{
		GSList *next = list->next;

		if (free_func)
			free_func (list->data);
		HFree (list);
		list = next;
	}
}

/* --- hash table (string keys -> pointer values) ------------------------- */

typedef struct GHNode
{
	char *key;
	void *value;
	struct GHNode *next;
} GHNode;

struct GHashTable
{
	GHNode **buckets;
	unsigned size;
	unsigned count;
	void (*key_destroy) (void *);
	void (*value_destroy) (void *);
};

unsigned
g_str_hash (const void *s)
{
	const unsigned char *p = s;
	unsigned h = 5381;

	while (*p)
		h = (h << 5) + h + *p++;
	return h;
}

int
g_str_equal (const void *a, const void *b)
{
	return g_strcmp0 (a, b) == 0;
}

static void
gh_rehash (GHashTable *t, unsigned newsize)
{
	GHNode **nb = HCalloc (sizeof (*nb) * newsize);
	unsigned i;

	for (i = 0; i < t->size; ++i)
	{
		GHNode *n = t->buckets[i];

		while (n)
		{
			GHNode *next = n->next;
			unsigned idx = g_str_hash (n->key) % newsize;

			n->next = nb[idx];
			nb[idx] = n;
			n = next;
		}
	}
	if (t->buckets)
		HFree (t->buckets);
	t->buckets = nb;
	t->size = newsize;
}

GHashTable *
g_hash_table_new_full (unsigned (*hash) (const void *),
		int (*equal) (const void *, const void *),
		void (*key_destroy) (void *), void (*value_destroy) (void *))
{
	GHashTable *t = HCalloc (sizeof (*t));

	(void) hash;
	(void) equal;
	t->key_destroy = key_destroy;
	t->value_destroy = value_destroy;
	gh_rehash (t, 64);
	return t;
}

void
g_hash_table_remove_all (GHashTable *t)
{
	unsigned i;

	if (!t)
		return;
	for (i = 0; i < t->size; ++i)
	{
		GHNode *n = t->buckets[i];

		while (n)
		{
			GHNode *next = n->next;

			if (t->key_destroy)
				t->key_destroy (n->key);
			if (t->value_destroy)
				t->value_destroy (n->value);
			HFree (n);
			n = next;
		}
		t->buckets[i] = NULL;
	}
	t->count = 0;
}

void
g_hash_table_insert (GHashTable *t, void *key, void *value)
{
	unsigned idx;
	GHNode *n;

	if (!t)
		return;
	idx = g_str_hash (key) % t->size;
	for (n = t->buckets[idx]; n; n = n->next)
	{
		if (g_strcmp0 (n->key, key) == 0)
		{
			n->value = value;
			return;
		}
	}
	n = HMalloc (sizeof (*n));
	n->key = key;
	n->value = value;
	n->next = t->buckets[idx];
	t->buckets[idx] = n;
	if (++t->count > t->size)
		gh_rehash (t, t->size * 2);
}

void *
g_hash_table_lookup (GHashTable *t, const void *key)
{
	GHNode *n;

	if (!t || !key)
		return NULL;
	for (n = t->buckets[g_str_hash (key) % t->size]; n; n = n->next)
		if (g_strcmp0 (n->key, key) == 0)
			return n->value;
	return NULL;
}
