/*
 * phrases.h - how likely words are to follow each other in a language.
 *
 * The network sees letters, not sense: "je voudrais" and "je vondrais" can
 * score the same. The file (tools/reader/phrases.py) knows which one, two and
 * three words in a row people write.
 */
#ifndef MB_RECOG_PHRASES_H
#define MB_RECOG_PHRASES_H

#include <stdbool.h>

typedef struct Phrases Phrases;

/* french: how the text is cut in words ("l'eau" is two in French, "don't" is
 * one in English). NULL when the file is missing or damaged. */
Phrases *phrases_load(const char *path, bool french);
void     phrases_free(Phrases *p);

/* Log-probability of a piece of text, plus what a reader must pay for a word
 * nobody knows and earn for a known one: comparable with ctc_score. */
float phrases_score(const Phrases *p, const char *text);

#endif
