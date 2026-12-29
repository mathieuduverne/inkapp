/*
 * ladder.h - an exercise that climbs: the same skill in a few rungs, from one
 * easy gesture to the real thing, with new numbers each time.
 *
 * A rung is an exercise written with letters ("with: a = 2..9") and texts that
 * use them between < and >. item_make() draws the numbers and writes an
 * ordinary number or choice card. The format is in docs/content-format.md.
 */
#ifndef MB_LADDER_H
#define MB_LADDER_H

#include "content.h"

#define LADDER_MOST 12 /* problems in a row on one card, at most */

/* Where the learner is on a ladder. */
typedef struct {
	int      rung;   /* 0 = the easiest */
	int      next;   /* rung of the next problem, once this one is answered */
	int      asked;  /* problems answered */
	int      missed; /* of which the solution had to be shown */
	uint32_t seed;   /* of the current problem */
	bool     over;   /* nothing more to do */
	bool     scored; /* the result of the card is recorded */
} LadderState;

/* Write the problem `seed` of a rung. False with a message if the rung cannot
 * be written; *out is then empty. Free it with item_clear(). */
bool item_make(const Item *rung, uint32_t seed, Item *out, char **err);
void item_clear(Item *it);

/* A problem is over: solved at once (first), solved with help, or missed. */
void ladder_answer(LadderState *s, int nrungs, bool first, bool solved);

#endif
