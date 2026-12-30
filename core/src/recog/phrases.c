/*
 * phrases.c - how likely words are to follow each other (see phrases.h; the
 * file is described in tools/reader/phrases.py).
 */
#include "phrases.h"

#include "../util/utf8.h"
#include "../util/util.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Tuned on lines by people the networks never saw, together with the
 * networks: how much the language counts, what a known word earns, what an
 * unknown one costs, and each of its letters. */
#define WEIGHT  0.45f
#define KNOWN   3.0f
#define UNKNOWN -10.0f
#define LETTER  -0.3f
#define COST(b) ((float) (b) / -12.0f)
#define RARE    -16.118f /* a word of the word list that no sentence had */
#define NONE    -1
#define LONGEST 64 /* bytes of a word */

typedef struct {
	const uint32_t *at;
	const char     *letters;
	int             n;
} Names;

struct Phrases {
	void           *file;
	bool            french;
	Names           words, others;
	const uint8_t  *cost1, *back1, *cost2, *back2, *cost3;
	const uint32_t *first2, *first3;
	const uint16_t *word2, *word3;
};

/* ---- the file ---- */

typedef struct {
	const uint8_t *p, *end;
	uint8_t       *copy; /* the file again, each table at an aligned place */
	size_t         used;
	bool           bad;
} Cursor;

static const void *take(Cursor *c, size_t bytes)
{
	if (c->bad || bytes > (size_t) (c->end - c->p)) {
		c->bad = true;
		return NULL;
	}
	void *to = c->copy + c->used;
	memcpy(to, c->p, bytes);
	c->p += bytes;
	c->used += (bytes + 3) & ~(size_t) 3;
	return to;
}

/* Starts that only grow, up to `last`: nothing is read outside the tables. */
static const uint32_t *take_starts(Cursor *c, uint32_t n, const uint32_t *last)
{
	const uint32_t *s = take(c, ((size_t) n + 1) * 4);
	for (uint32_t i = 0; s && i < n; i++) c->bad |= s[i] > s[i + 1];
	if (s && last) c->bad |= s[n] != *last;
	return c->bad ? NULL : s;
}

static Names take_names(Cursor *c, uint32_t n)
{
	Names o = { .at = take_starts(c, n, NULL), .n = (int) n };
	if (o.at) o.letters = take(c, o.at[n]);
	return o;
}

static bool below(const uint16_t *w, uint32_t n, uint32_t top)
{
	for (uint32_t i = 0; w && i < n; i++)
		if (w[i] >= top) return false;
	return true;
}

Phrases *phrases_load(const char *path, bool french)
{
	size_t   size;
	uint8_t *d = (uint8_t *) file_read_all(path, &size);
	if (!d) return NULL;
	uint32_t h[5] = { 0 };
	bool     ok   = size > 24 && !memcmp(d, "IKPH", 4);
	if (ok) memcpy(h, d + 4, sizeof h);
	for (int i = 1; i < 5; i++) ok = ok && h[i] < size;
	if (!ok || h[0] != 1 || h[1] > 65535) {
		free(d);
		return NULL;
	}
	Phrases *o = xcalloc(1, sizeof(Phrases));
	Cursor   c = { d + 24, d + size, xmalloc(size + 64), 0, false };
	o->file    = c.copy;
	o->french  = french;
	o->words   = take_names(&c, h[1]);
	o->cost1   = take(&c, h[1]);
	o->back1   = take(&c, h[1]);
	o->first2  = take_starts(&c, h[1], &h[2]);
	o->word2   = take(&c, (size_t) h[2] * 2);
	o->cost2   = take(&c, h[2]);
	o->back2   = take(&c, h[2]);
	o->first3  = take_starts(&c, h[2], &h[3]);
	o->word3   = take(&c, (size_t) h[3] * 2);
	o->cost3   = take(&c, h[3]);
	o->others  = take_names(&c, h[4]);
	free(d);
	if (c.bad || !below(o->word2, h[2], h[1]) || !below(o->word3, h[3], h[1])) {
		phrases_free(o);
		return NULL;
	}
	return o;
}

void phrases_free(Phrases *p)
{
	if (!p) return;
	free(p->file);
	free(p);
}

/* ---- searching ---- */

static int find_name(const Names *t, const char *w, int len)
{
	int lo = 0, hi = t->n - 1;
	while (lo <= hi) {
		int mid = (lo + hi) / 2, n = (int) (t->at[mid + 1] - t->at[mid]);
		int d = memcmp(w, t->letters + t->at[mid], (size_t) (len < n ? len : n));
		if (!d) d = len - n;
		if (!d) return mid;
		if (d < 0)
			hi = mid - 1;
		else
			lo = mid + 1;
	}
	return NONE;
}

static int find_next(const uint16_t *w, const uint32_t *first, int from, int word)
{
	int lo = (int) first[from], hi = (int) first[from + 1] - 1;
	while (lo <= hi) {
		int mid = (lo + hi) / 2;
		if (w[mid] == word) return mid;
		if (w[mid] > word)
			hi = mid - 1;
		else
			lo = mid + 1;
	}
	return NONE;
}

/* Log-probability of word w after a and b (NONE: nothing known there). */
static float after(const Phrases *p, int a, int b, int w)
{
	float lp   = 0;
	int   pair = a != NONE && b != NONE ? find_next(p->word2, p->first2, a, b) : NONE;
	if (pair != NONE) {
		int k = find_next(p->word3, p->first3, pair, w);
		if (k != NONE) return COST(p->cost3[k]);
		lp = COST(p->back2[pair]);
	}
	if (b != NONE) {
		int k = find_next(p->word2, p->first2, b, w);
		if (k != NONE) return lp + COST(p->cost2[k]);
		lp += COST(p->back1[b]);
	}
	return lp + COST(p->cost1[w]);
}

/* ---- cutting in words ---- */

static uint32_t lower(uint32_t c)
{
	return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) ? c + 32 : c == 0x152 ? 0x153 : c;
}

typedef enum { SPACE, DIGIT, LETTER_, OTHER } Kind;

static Kind kind_of(uint32_t c)
{
	if (c == ' ' || c == '\t' || c == '\n') return SPACE;
	if (c >= '0' && c <= '9') return DIGIT;
	if ((c >= 'a' && c <= 'z') || c == 0x153 || c == 0xE6) return LETTER_;
	/* à â ä ç è é ê ë î ï ô ö ù û ü ÿ */
	static const char accents[] = "\xE0\xE2\xE4\xE7\xE8\xE9\xEA\xEB\xEE\xEF\xF4\xF6\xF9\xFB\xFC\xFF";
	return c >= 0xE0 && c <= 0xFF && strchr(accents, (int) c) ? LETTER_ : OTHER;
}

typedef struct {
	char w[LONGEST];
	int  len, letters;
	Kind kind;
} Word;

static void put(Word *w, uint32_t c)
{
	w->letters++;
	if (w->len + 4 >= LONGEST) return;
	if (c == 0x153 || c == 0xE6) {
		w->w[w->len++] = c == 0x153 ? 'o' : 'a';
		c              = 'e';
	}
	w->len += utf8_encode(c, w->w + w->len);
}

/* The next word of *s, in lower case; false at the end. */
static bool next_word(const char **s, bool french, Word *w)
{
	const char *p = *s;
	uint32_t    c;
	do c = lower(utf8_next(&p));
	while (c && kind_of(c) == SPACE);
	if (!c) return false;
	*w = (Word){ .kind = kind_of(c) };
	put(w, c);
	bool quoted = false;
	while (w->kind == DIGIT || w->kind == LETTER_) {
		const char *q = p;
		c             = lower(utf8_next(&q));
		if (c == '\'' && w->kind == LETTER_ && !quoted) {
			const char *r    = q;
			bool        more = kind_of(lower(utf8_next(&r))) == LETTER_;
			if (!french && !more) break;
			put(w, c);
			p = q;
			if (french) break; /* l' */
			quoted = true;
			continue;
		}
		if (!c || kind_of(c) != w->kind) break;
		put(w, c);
		p = q;
	}
	if (w->kind == DIGIT) w->w[0] = '#', w->len = 1;
	*s = p;
	return true;
}

float phrases_score(const Phrases *p, const char *text)
{
	float score = 0;
	int   a = NONE, b = NONE;
	Word  w;
	while (next_word(&text, p->french, &w)) {
		int k = find_name(&p->words, w.w, w.len);
		if (k == NONE && find_name(&p->others, w.w, w.len) == NONE) {
			score += UNKNOWN + LETTER * (float) w.letters;
		} else {
			score += WEIGHT * (k == NONE ? RARE : after(p, a, b, k));
			if (w.kind == LETTER_) score += KNOWN;
		}
		a = b, b = k;
	}
	return score;
}
