/*
 * net_et.h - any network that looks at a small picture and scores a list of
 * names, through ExecuTorch.
 *
 * Built only with `make package ML=executorch ET_BUILD=...` (docs/executorch.md).
 * The program (.pte) has one method, "forward": one picture in, 1 x channels
 * x size x size floats, one list of scores out. apps/playground/train.py makes
 * such programs; docs/playground.md explains how to bring one.
 */
#ifndef MB_ML_NET_ET_H
#define MB_ML_NET_ET_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct NetEt NetEt;

NetEt *net_et_load(const char *pte_path); /* NULL if missing or of another kind */
void   net_et_free(NetEt *e);
int    net_et_size(const NetEt *e);     /* width and height of the picture */
int    net_et_channels(const NetEt *e); /* 1, or 3 */
int    net_et_outputs(const NetEt *e);

/* in: channels x size x size; out: net_et_outputs probabilities. A network
 * that gives other scores gets a softmax. */
bool net_et_run(NetEt *e, const float *in, float *out);

/* Why the last call failed (static text, empty if none). */
const char *net_et_error(bool fr); /* in French, or English */

#ifdef __cplusplus
}
#endif

#endif
