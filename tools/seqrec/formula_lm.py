#!/usr/bin/env python3
"""Which LaTeX tokens follow each other in formulas: core/models/math.lm, read by core/src/recog/formula_lm.c.

    formula_lm.py MODEL.seq OUT.lm LABELS.txt...      one formula per line, written as MathWriting writes them

Counts runs of one to four tokens, smoothed after Witten and Bell. Runs of four seen once are left out. No GPU, a minute.

The file, little endian: "IKFL", u32 version (1), tokens, order; the tokens but token 0, u8 length + UTF-8; u8 cost and
u8 back for each token; then for runs of 2, 3... tokens: u32 n, u32 key[n] (the tokens as one number, the last one
the units, sorted), u8 cost[n], u8 back[n]. A cost is -16 x the natural logarithm. back: what a longer run that was
never seen pays before the shorter one is used. Token 0 starts and ends every formula."""
import collections
import struct
import sys

import numpy as np

import data

ORDER, LEAST = 4, {4: 2}  # a run of four is kept from two times on


def count(labels, vocab, order=ORDER):
    """{formula: weight} -> [Counter of runs of 1, 2... tokens]"""
    index = {t: i + 1 for i, t in enumerate(vocab)}
    runs = [collections.Counter() for _ in range(order)]
    for tex, weight in labels.items():
        ids = [index.get(t) for t in data.tokenize(tex)]
        if None in ids or not ids:
            continue
        ids = [0] * (order - 1) + ids + [0]
        for i in range(order - 1, len(ids)):
            for n in range(order):
                runs[n][tuple(ids[i - n:i + 1])] += weight
    return runs


def smooth(runs, V):
    """[{run: (log-probability, log of what is left for the tokens never seen after it)}]"""
    out, below = [], None
    seen = [collections.Counter() for _ in runs]  # by past: how many tokens, how many different ones
    kinds = [collections.Counter() for _ in runs]
    for n, r in enumerate(runs):
        for run, c in r.items():
            seen[n][run[:-1]] += c
            kinds[n][run[:-1]] += 1

    def p(run):
        n, past = len(run) - 1, run[:-1]
        lower = p(run[1:]) if n else 1 / V
        m, t = seen[n][past], kinds[n][past]
        return (runs[n].get(run, 0) + t * lower) / (m + t) if m else lower
    for n, r in enumerate(runs):
        table = {}
        keep = {run for run, c in r.items() if c >= LEAST.get(n + 1, 1)} if n else {(k,) for k in range(V)}
        for run in keep:
            left = 0.0
            if n + 1 < len(runs) and seen[n + 1][run]:
                left = np.log(kinds[n + 1][run] / (seen[n + 1][run] + kinds[n + 1][run]))
            table[run] = (np.log(p(run)), left)
        out.append(table)
    # a formula starts with several 0: they must be found as a past
    for n in range(1, len(out)):
        run = (0,) * (n + 1)
        left = 0.0
        if n + 1 < len(runs) and seen[n + 1][run]:
            left = np.log(kinds[n + 1][run] / (seen[n + 1][run] + kinds[n + 1][run]))
        out[n].setdefault(run, (-15.9, left))
    return out


def save(path, tables, vocab):
    V = len(vocab) + 1
    cost = lambda x: np.clip(np.round(-16 * np.asarray(x, float)), 0, 255).astype(np.uint8).tobytes()
    with open(path, 'wb') as f:
        f.write(b'IKFL' + struct.pack('<3I', 1, V, len(tables)))
        for t in vocab:
            f.write(bytes([len(t.encode())]) + t.encode())
        f.write(cost([tables[0][k,][0] for k in range(V)]) + cost([tables[0][k,][1] for k in range(V)]))
        for table in tables[1:]:
            rows = sorted((sum(k * V ** i for i, k in enumerate(reversed(run))), a, b) for run, (a, b) in table.items())
            key, a, b = zip(*rows)
            f.write(struct.pack('<I', len(rows)) + np.array(key, '<u4').tobytes() + cost(a) + cost(b))


def main():
    import model
    vocab = model.load_seq(sys.argv[1]).vocab
    labels = collections.Counter()
    for path in sys.argv[3:]:
        with open(path, encoding='utf-8') as f:
            labels.update(l.strip() for l in f)
    # the same formula was given to many people: more than three times says no more
    runs = count({t: min(n, 3) for t, n in labels.items()}, vocab)
    save(sys.argv[2], smooth(runs, len(vocab) + 1), vocab)


if __name__ == '__main__':
    main()
