/*
 * formula_lm.c - see formula_lm.h; the file is described in
 * tools/seqrec/formula_lm.py.
 */
#include "formula_lm.h"

#include "../util/util.h"

#include <stdlib.h>
#include <string.h>

#define COST(b) ((float) (b) / -16.0f)

typedef struct {
	uint32_t *key; /* the tokens as one number, base V, oldest first; sorted */
	uint8_t  *cost, *back;
	uint32_t  n;
} Table;

struct FormulaLm {
	int     V, order;
	uint8_t one[256], back[256]; /* single tokens */
	Table   t[FLM_PAST + 1];     /* t[i]: runs of i + 1 tokens, from 2 */
};

static bool take(const uint8_t **p, const uint8_t *end, void *to, size_t n)
{
	if ((size_t) (end - *p) < n) return false;
	memcpy(to, *p, n);
	*p += n;
	return true;
}

static bool same_tokens(const uint8_t **p, const uint8_t *end, const char *const *tok, int V)
{
	for (int k = 1; k < V; k++) {
		uint8_t len;
		if (!take(p, end, &len, 1) || (size_t) (end - *p) < len) return false;
		if (strlen(tok[k]) != len || memcmp(tok[k], *p, len)) return false;
		*p += len;
	}
	return true;
}

FormulaLm *flm_load(const char *path, const char *const *tok, int V)
{
	size_t   size;
	uint8_t *d = (uint8_t *) file_read_all(path, &size);
	if (!d) return NULL;
	const uint8_t *p = d + 4, *end = d + size;
	uint32_t       h[3];
	FormulaLm     *lm = xcalloc(1, sizeof(FormulaLm));
	bool           ok = size > 16 && !memcmp(d, "IKFL", 4) && take(&p, end, h, sizeof h) && h[0] == 1 && V <= 256 &&
	          h[1] == (uint32_t) V && h[2] >= 1 && h[2] <= FLM_PAST + 1 && same_tokens(&p, end, tok, V);
	if (ok) {
		lm->V = V, lm->order = (int) h[2];
		ok = take(&p, end, lm->one, (size_t) V) && take(&p, end, lm->back, (size_t) V);
	}
	for (int i = 1; ok && i < lm->order; i++) {
		Table *t = &lm->t[i];
		ok       = take(&p, end, &t->n, 4) && t->n <= (size_t) (end - p) / 6;
		if (!ok) break;
		t->key  = xmalloc((size_t) t->n * 4 + 1);
		t->cost = xmalloc((size_t) t->n + 1);
		t->back = xmalloc((size_t) t->n + 1);
		ok      = take(&p, end, t->key, (size_t) t->n * 4) && take(&p, end, t->cost, t->n) && take(&p, end, t->back, t->n);
	}
	ok = ok && p == end;
	free(d);
	if (ok) return lm;
	flm_free(lm);
	return NULL;
}

void flm_free(FormulaLm *lm)
{
	if (!lm) return;
	for (int i = 0; i <= FLM_PAST; i++) free(lm->t[i].key), free(lm->t[i].cost), free(lm->t[i].back);
	free(lm);
}

static int find(const Table *t, uint32_t key)
{
	uint32_t a = 0, b = t->n;
	while (a < b) {
		uint32_t m = a + (b - a) / 2;
		if (t->key[m] < key) a = m + 1;
		else b = m;
	}
	return a < t->n && t->key[a] == key ? (int) a : -1;
}

float flm_logp(const FormulaLm *lm, const uint16_t past[FLM_PAST], int k)
{
	/* the longest run that was counted; a shorter one pays the way back */
	uint32_t V = (uint32_t) lm->V, scale = 1, before = 0;
	float    best = COST(lm->one[k]), owed = 0;
	for (int i = 1; i < lm->order; i++) {
		before += past[i - 1] * scale; /* the last i tokens */
		scale *= V;
		int back = i == 1 ? (int) past[0] : find(&lm->t[i - 1], before);
		if (back < 0) break; /* never seen: nor is anything longer */
		int at = find(&lm->t[i], before * V + (uint32_t) k);
		if (at >= 0) best = COST(lm->t[i].cost[at]), owed = 0;
		else owed += COST(i == 1 ? lm->back[back] : lm->t[i - 1].back[back]);
	}
	return best + owed;
}
