#!/usr/bin/env python3
"""The lines pen.seq is trained on, the network of text that follows the pen.

  pen.py FOLDER [MINUTES]      FOLDER/pen/f_*.npz, for ../formulas/train.py --text

FOLDER holds hands.npz (hands.py) and tatoeba.parquet. Two lines in three are new sentences in the hand of somebody of BRUSH or
PluColl (hand.py), the others are real. Lines are made for MINUTES (8) on every core but one: about 1.5 million on 3 cores."""
import collections
import math
import multiprocessing
import os
import pathlib
import random
import sys
import time

import numpy as np

import hand
from make import ALPHABET, good, tidy

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "seqrec"))
import ink

INDEX = {c: i + 1 for i, c in enumerate(ALPHABET)}
SCALE, MOST = 1500, 1600  # of the numbers in the files; points of a line
steps = lambda points: (points + 1) // 2


class Hands:
    def __init__(self, path, test=False):
        z = np.load(path)
        self.P, self.L, self.C, self.at = (z[k] for k in ("P", "L", "C", "at"))
        self.text, names, by = str(z["text"]).split("\n"), z["names"], collections.defaultdict(list)
        for i, w in enumerate(z["w"]):
            by[str(names[w])].append(i)
        self.writers, self.real = collections.defaultdict(list), collections.defaultdict(list)
        for name, own in sorted(by.items()):
            if (name[4] == "T") != test:
                continue
            letters = [i for i in own if self.C[self.at[i]] >= 0]
            if len(letters) > 25 and name[:3] != "ond":
                part = lambda i: slice(self.at[i], self.at[i + 1])
                self.writers[name[:3]].append(hand.Writer([(self.text[i], self.P[part(i)].copy(), self.L[part(i)], self.C[part(i)]) for i in letters]))
            self.real[name[:3]] += own

    def strokes(self, i):
        a, b = self.at[i], self.at[i + 1]
        return np.split(self.P[a:b], np.flatnonzero(self.L[a:b][:-1]) + 1)


def later(strokes, x, r):
    """Dots, bars and accents are often put after the end of the word."""
    out, i = list(strokes), 0
    while i < len(out):
        if len(out) > 2 and np.ptp(out[i], 0).max() < 0.6 * x and r.random() < 0.5:
            to = min(len(out) - 1, i + r.randint(1, 5))
            out.insert(to, out.pop(i))
        i += 1
    return out


def line(hands, texts, r):
    """(features, numbers of the letters), or None"""
    k = r.random()
    if k < 0.62:
        for _ in range(20):
            text, writer = texts.one(r), r.choice(hands.writers["plu" if r.random() > 0.8 else "bru"])
            strokes = writer.write(text, r) if text and len(text) <= 75 else None
            if strokes:
                break
        else:
            return None
        text = "".join(hand.SPELL.get(c, c) for c in text)
        if r.random() < 0.35:
            strokes = later(strokes, writer.x, r)
    else:
        i = r.choice(hands.real["uni" if k < 0.80 else "ond" if k < 0.88 else "plu" if k < 0.93 else "bru"])
        text, strokes = hands.text[i], hands.strokes(i)
    if r.random() < 0.85:
        strokes = hand.shake(strokes, r)
    return packed(text, strokes, math.exp(r.gauss(0, 0.13)))


def packed(text, strokes, zoom=1.0):
    y = [INDEX.get(c, 0) for c in " ".join(text.split())]
    f = ink.text_features(strokes, zoom)
    # CTC needs a step per letter, and one more between two equal ones
    if not y or 0 in y or len(f) > MOST or steps(len(f)) < len(y) + sum(a == b for a, b in zip(y, y[1:])):
        return None
    return np.round(f[:, [0, 1, 3]] * SCALE).clip(-32000, 32000).astype(np.int16), f[:, 2].astype(np.uint8), y


def save(path, rows):
    np.savez(path, xy=np.concatenate([a for a, _, _ in rows]), pen=np.packbits(np.concatenate([b for _, b, _ in rows])),
             n=np.array([len(a) for a, _, _ in rows], np.int32), label="\n".join(" ".join(map(str, y)) for _, _, y in rows))
    print(path, len(rows), "lines", flush=True)


def make(job):
    path, seed, minutes = job
    r, rows, t0 = random.Random(seed), [], time.time()
    while time.time() - t0 < 60 * minutes:
        rows.append(line(HANDS, TEXTS, r))
    save(path, [x for x in rows if x])


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    folder = pathlib.Path(sys.argv[1])
    out, minutes = folder / "pen", float(sys.argv[2]) if len(sys.argv) > 2 else 8
    out.mkdir(exist_ok=True)
    HANDS, TEXTS = Hands(folder / "hands.npz", test=True), None
    save(out / "f_valid.npz", [x for x in (packed(HANDS.text[i], HANDS.strokes(i)) for i in HANDS.real["bru"][:1200]) if x])
    save(out / "f_tune.npz", [x for x in (packed(tidy(HANDS.text[i]), HANDS.strokes(i)) for i in HANDS.real["ond"] if good(tidy(HANDS.text[i]))) if x])
    HANDS, TEXTS = Hands(folder / "hands.npz"), hand.Texts(folder / "tatoeba.parquet", HERE.parents[1] / "core/models")
    jobs = [(out / f"f_lines-{k}.npz", 5000 + k, minutes) for k in range(max(1, (os.cpu_count() or 2) - 1))]
    with multiprocessing.get_context("fork").Pool(len(jobs)) as pool:
        pool.map(make, jobs, chunksize=1)
