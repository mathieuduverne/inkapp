/*
 * formula_lm.h - what is likely to be written in a formula: which LaTeX
 * tokens follow the one, two or three before them ("\sum_{" is followed by a
 * letter and "=" more often than by "5"). It settles what the pen leaves
 * open: x or \times, 1 or |, c or C.
 *
 * The file, core/models/math.lm, is counted by tools/seqrec/formula_lm.py.
 */
#ifndef MB_RECOG_FORMULA_LM_H
#define MB_RECOG_FORMULA_LM_H

#include <stdbool.h>
#include <stdint.h>

#define FLM_PAST 3 /* tokens looked back at */

typedef struct FormulaLm FormulaLm;

/* NULL when the file is missing, damaged, or not made for these V tokens. */
FormulaLm *flm_load(const char *path, const char *const *tok, int V);
void       flm_free(FormulaLm *lm);

/* Log-probability of token k after the tokens past[0] (the last one),
 * past[1]... Token 0 is both the start and the end of a formula. */
float flm_logp(const FormulaLm *lm, const uint16_t past[FLM_PAST], int k);

#endif
