/* ladder.c - see ladder.h */
#include "ladder.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_VARS  16
#define MAX_DRAWS 5000 /* before giving up on the conditions */

typedef struct {
	char   name[16];
	double v;
} Var;

typedef struct {
	Var         vars[MAX_VARS];
	int         n;
	const char *err; /* static text */
	char        where[80];
} Vars;

static void bad(Vars *vs, const char *why, const char *where)
{
	if (vs->err) return;
	vs->err = why;
	snprintf(vs->where, sizeof vs->where, "%s", where);
}

static double gcd(double a, double b)
{
	a = fabs(round(a)), b = fabs(round(b));
	while (b > 0.5) {
		double t = fmod(a, b);
		a = b, b = t;
	}
	return a;
}

/* The next `sep` of s outside of parentheses, or NULL. */
static char *split_at(char *s, char sep)
{
	int depth = 0;
	for (; *s; s++) {
		if (*s == '(') depth++;
		else if (*s == ')') depth--;
		else if (*s == sep && depth == 0) return s;
	}
	return NULL;
}

/* The value of an expression with the letters replaced. gcd(a, b) and
 * mod(a, b) are worked out here: expr.h reads a comma as a decimal mark. */
static double value(Vars *vs, const char *src)
{
	StrBuf b = { 0 };
	for (const char *p = src; *p && !vs->err;) {
		if (!isalpha((unsigned char) *p)) {
			sb_appendf(&b, "%c", *p++);
			continue;
		}
		char   name[16];
		size_t n = 0;
		while (isalnum((unsigned char) *p) && n + 1 < sizeof name) name[n++] = *p++;
		name[n] = 0;
		if ((!strcmp(name, "gcd") || !strcmp(name, "mod")) && *p == '(') {
			char *in = xstrdup(p + 1), *end = split_at(in, ')');
			int   depth = 1;
			for (end = in; *end; end++) {
				depth += (*end == '(') - (*end == ')');
				if (!depth) break;
			}
			p += 1 + (end - in) + (*end == ')');
			*end        = 0;
			char *comma = split_at(in, ',');
			if (!comma) bad(vs, "two values needed", src);
			else {
				*comma   = 0;
				double x = value(vs, in), y = value(vs, comma + 1);
				sb_appendf(&b, "(%.12g)", name[0] == 'g' ? gcd(x, y) : x - y * floor(x / y));
			}
			free(in);
			continue;
		}
		int i = 0;
		while (i < vs->n && strcmp(vs->vars[i].name, name)) i++;
		if (i < vs->n) sb_appendf(&b, "(%.12g)", vs->vars[i].v);
		else sb_append(&b, name); /* a function, or a mistake that expr_parse reports */
	}
	double v = 0;
	if (!vs->err && (!b.data || !expr_eval_const(b.data, &v, NULL) || !isfinite(v))) bad(vs, "cannot compute", src);
	sb_free(&b);
	return v;
}

/* ---- drawing the numbers -------------------------------------------------------- */

static bool compare(Vars *vs, char *t, bool *is_condition)
{
	static const char *ops[] = { "!=", "==", "<=", ">=", "<", ">" };
	*is_condition            = false;
	for (int k = 0; k < 6; k++) {
		char *op = strstr(t, ops[k]);
		if (!op) continue;
		*is_condition = true;
		*op           = 0;
		double a = value(vs, t), b = value(vs, op + strlen(ops[k])), d = a - b;
		bool   eq = fabs(d) < 1e-9;
		return k == 0 ? !eq : k == 1 ? eq : k == 2 ? d < 0 || eq : k == 3 ? d > 0 || eq : k == 4 ? d < 0 && !eq : d > 0 && !eq;
	}
	return true;
}

/* One clause: "a = 2..9", "a = 3 | 5 | 7", "s = a + b" or a condition. */
static bool clause(Vars *vs, char *t, uint32_t *rng)
{
	bool condition, holds = compare(vs, t, &condition);
	if (condition) return holds;
	char *eq = strchr(t, '=');
	if (!eq) {
		bad(vs, "'letter = values' or a condition expected", t);
		return false;
	}
	*eq         = 0;
	char *name  = str_trim(t), *rhs = str_trim(eq + 1), *dots = strstr(rhs, "..");
	double v;
	if (dots) {
		*dots  = 0;
		int lo = (int) lround(value(vs, rhs)), hi = (int) lround(value(vs, dots + 2));
		if (hi < lo) return false;
		v = lab_rand(rng, lo, hi);
	} else if (strchr(rhs, '|')) {
		int n = 1;
		for (char *p = rhs; *p; p++) n += *p == '|';
		for (int k = lab_rand(rng, 0, n - 1); k; k--) rhs = strchr(rhs, '|') + 1;
		char *bar = strchr(rhs, '|');
		if (bar) *bar = 0;
		v = value(vs, rhs);
	} else v = value(vs, rhs);
	bool ok = isalpha((unsigned char) name[0]) && strlen(name) < sizeof vs->vars[0].name && strcmp(name, "x") && strcmp(name, "e") && strcmp(name, "pi");
	for (char *p = name; *p; p++) ok &= isalnum((unsigned char) *p) != 0;
	if (!ok || vs->n == MAX_VARS) {
		bad(vs, "bad name", name);
		return false;
	}
	snprintf(vs->vars[vs->n].name, sizeof vs->vars[0].name, "%s", name);
	vs->vars[vs->n++].v = v;
	return true;
}

static bool draw(Vars *vs, const Item *rung, uint32_t *rng)
{
	for (int k = 0; k < MAX_DRAWS && !vs->err; k++) {
		bool ok = true;
		vs->n   = 0;
		for (int i = 0; i < rung->nwith && ok; i++) {
			char *line = xstrdup(rung->with[i]);
			for (char *c = line, *next; c && ok; c = next) {
				next = split_at(c, ',');
				if (next) *next++ = 0;
				ok = clause(vs, c, rng);
			}
			free(line);
		}
		if (ok && !vs->err) return true;
	}
	bad(vs, "no numbers fit the conditions", rung->nwith ? rung->with[0] : "");
	return false;
}

/* ---- writing the texts ------------------------------------------------------------ */

static void put_number(StrBuf *b, double v)
{
	char s[40];
	v = round(v * 1e4) / 1e4;
	snprintf(s, sizeof s, "%.4f", v == 0 ? 0 : v);
	size_t n = strlen(s);
	while (s[n - 1] == '0') s[--n] = 0;
	if (s[n - 1] == '.') s[--n] = 0;
	sb_append(b, s);
}

/* What stands between < and >: an optional way of writing it, then a value or
 * a fraction to simplify. + always writes the sign, * hides a 1 in front of a
 * letter, ~ puts a negative number in brackets. */
static void put_slot(StrBuf *b, Vars *vs, char *t, bool plain)
{
	bool sign = false, coef = false, brackets = false;
	for (;; t++) {
		if (*t == '+') sign = true;
		else if (*t == '*') coef = true;
		else if (*t == '~') brackets = true;
		else break;
	}
	char  *colon = split_at(t, ':');
	if (colon) *colon = 0;
	double v = value(vs, t), d = colon ? value(vs, colon + 1) : 1;
	if (colon && (v != round(v) || d != round(d) || d == 0)) bad(vs, "a fraction needs whole numbers", t);
	if (vs->err) return;
	if (d < 0) v = -v, d = -d;
	if (colon) {
		double g = gcd(v, d);
		v /= g, d /= g;
	}
	if (fabs(v) < 5e-5) v = 0;
	bool minus = v < 0;
	v          = fabs(v);
	if (brackets && minus) sb_append(b, "(");
	if (minus) sb_append(b, sign ? "- " : "-");
	else if (sign) sb_append(b, "+ ");
	if (d != 1) {
		sb_append(b, plain ? "" : "\\frac{");
		put_number(b, v);
		sb_append(b, plain ? "/" : "}{");
		put_number(b, d);
		sb_append(b, plain ? "" : "}");
	} else if (!coef || v != 1) put_number(b, v);
	if (brackets && minus) sb_append(b, ")");
}

static char *fill(Vars *vs, const char *text, bool plain)
{
	if (!text) return NULL;
	StrBuf b = { 0 };
	sb_append(&b, "");
	for (const char *p = text; *p;) {
		const char *end = *p == '<' && p[1] != ' ' ? strchr(p, '>') : NULL;
		if (!end) {
			sb_appendf(&b, "%c", *p++);
			continue;
		}
		char *slot = xasprintf("%.*s", (int) (end - p - 1), p + 1);
		put_slot(&b, vs, slot, plain);
		free(slot);
		p = end + 1;
	}
	char *out = xstrdup(b.data ? b.data : "");
	sb_free(&b);
	return out;
}

bool item_make(const Item *rung, uint32_t seed, Item *out, char **err)
{
	Vars     vs  = { 0 };
	uint32_t rng = (seed * 2654435761u) | 1;
	for (int i = 0; i < 4; i++) lab_rand(&rng, 0, 1);
	memset(out, 0, sizeof *out);
	if (err) *err = NULL;
	draw(&vs, rung, &rng);
	out->kind      = rung->kind;
	out->line      = rung->line;
	out->level     = 1;
	out->tolerance = rung->tolerance;
	out->id        = xstrdup(rung->id ? rung->id : "");
	out->title     = fill(&vs, rung->title, false);
	out->text      = fill(&vs, rung->text, false);
	out->why       = fill(&vs, rung->why, false);
	out->answer    = fill(&vs, rung->answer, true);
	out->nsteps    = rung->nsteps;
	out->steps     = xcalloc((size_t) rung->nsteps + 1, sizeof(char *));
	for (int i = 0; i < rung->nsteps; i++) out->steps[i] = fill(&vs, rung->steps[i], false);
	out->nhints = rung->nhints;
	out->hints  = xcalloc((size_t) rung->nhints + 1, sizeof(char *));
	for (int i = 0; i < rung->nhints; i++) out->hints[i] = fill(&vs, rung->hints[i], false);
	out->nchoices = rung->nchoices;
	out->choices  = xcalloc((size_t) rung->nchoices + 1, sizeof(Choice));
	for (int i = 0; i < rung->nchoices; i++) { /* in any order: the right one is not always the first */
		int k           = lab_rand(&rng, 0, i);
		out->choices[i] = out->choices[k];
		const Choice *from = &rung->choices[i];
		bool          right = from->correct;
		if (from->when) {
			char *when = xstrdup(from->when);
			bool  condition;
			right = compare(&vs, when, &condition);
			if (!condition) bad(&vs, "a condition expected", from->when);
			free(when);
		}
		out->choices[k] = (Choice) { .text = fill(&vs, from->text, false), .correct = right };
	}
	for (int i = 0; i < rung->nchoices; i++)
		for (int k = 0; k < i; k++)
			if (!strcmp(out->choices[i].text, out->choices[k].text)) bad(&vs, "two options are the same", out->choices[i].text);
	if (rung->nfigure_src && !vs.err) {
		ContentErrors e = { 0 };
		StrBuf        b = { 0 };
		for (int i = 0; i < rung->nfigure_src; i++) {
			char *l = fill(&vs, rung->figure_src[i], false);
			sb_appendf(&b, "%s\n", l);
			free(l);
		}
		out->figure = figure_parse(b.data, &e);
		if (e.n) bad(&vs, "figure", e.msgs[0]);
		sb_free(&b);
		content_errors_free(&e);
	}
	if (out->kind == ITEM_NUMBER && !vs.err) {
		if (!out->answer || !expr_eval_const(out->answer, &out->answer_value, NULL)) bad(&vs, "bad answer", out->answer ? out->answer : "");
		if (out->tolerance <= 0) out->tolerance = 0.005 * fmax(1.0, fabs(out->answer_value));
	}
	if (!vs.err) return true;
	if (err) *err = xasprintf("%s: \"%s\"", vs.err, vs.where);
	item_clear(out);
	return false;
}

void ladder_answer(LadderState *s, int nrungs, bool first, bool solved)
{
	s->asked++;
	s->missed += !solved;
	s->next = first ? s->rung + 1 : solved ? s->rung : MB_MAX(s->rung - 1, 0);
	s->over = s->next >= nrungs || s->asked >= LADDER_MOST;
}
