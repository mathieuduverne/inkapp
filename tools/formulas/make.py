#!/usr/bin/env python3
"""The formulas the model learns from, packed for train.py.

    make.py MATHWRITING CROHME OUT [--without FOLDER...]

MATHWRITING: https://storage.googleapis.com/mathwriting_data/mathwriting-2024.tgz, unpacked (2.9 GB).
CROHME: https://www.kaggle.com/datasets/rtatman/handwritten-mathematical-expressions, unpacked.
--without: the inks of these folders are left out: give the CROHME 2014 and 2019 tests of
https://www.kaggle.com/datasets/ntcuong2103/crohme2019 (its folders valid and test).

Writes OUT/f_*.npz: train and synthetic (MathWriting), crohme, pieces (parts of the formulas of CROHME), school
(formulas set from single symbols), valid (MathWriting) and tune (CROHME 2014) to follow the training; vocab.txt; and
labels.txt, for ../seqrec/formula_lm.py. About 15 minutes on 4 cores, 8 GB of memory."""
import argparse
import collections
import os
import pathlib
import sys
import zlib
from multiprocessing import get_context

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / "seqrec"), str(HERE.parent / "recog")]
import data
import ink
import model
import pieces
import school
from latex import clean

SCHOOL, MOST = 180_000, 1500  # points of one formula
Pool = get_context("fork").Pool


def packed(tex, strokes):
    """(dx, dy and height x 4000, pen down, LaTeX) of a formula, or None"""
    strokes = [s for s in strokes if len(s)]
    if not strokes:
        return None
    f = ink.features(strokes)
    if not 2 < len(f) <= MOST:
        return None
    return np.round(f[:, [0, 1, 3]] * 4000).astype(np.int16), f[:, 2].astype(np.uint8), tex.replace("\n", " ")


def save(out, name, rows):
    np.savez(out / f"f_{name}.npz", xy=np.concatenate([a for a, _, _ in rows]), pen=np.packbits(np.concatenate([b for _, b, _ in rows])),
             n=np.array([len(a) for a, _, _ in rows], np.int32), label="\n".join(t for _, _, t in rows))
    print(name, len(rows), "formulas", flush=True)
    return [t for _, _, t in rows]


def mathwriting(path):
    return packed(*data.read_mathwriting(path))


def held(path, writer):
    """One writer in seven and one file in ten are for tests (../seqrec/data.py)."""
    return data.for_test(writer) or zlib.crc32(os.path.basename(path).encode()) % 10 == 0


def crohme(path):
    """(which ink, the formula, its pieces, its symbols)"""
    r = data.read_crohme(path)
    if not r or not r[0] or not r[1]:
        return None
    tex, strokes, symbols, writer = r
    symbols = [(c, st) for c, st in symbols if any(len(s) for s in st)]
    single = [] if data.for_test(writer) else [(data.same_ink(st), c, st) for c, st in symbols]
    if held(path, writer):
        return data.same_ink(strokes), None, [], single
    try:
        whole = packed(clean(tex), strokes)
    except ValueError:
        whole = None
    parts = [(data.same_ink(st), packed(t, st)) for t, st in pieces.pieces(path)]
    return data.same_ink(strokes), whole, parts, single


def ink_of(path):
    r = data.read_crohme(path)
    return data.same_ink(r[1]) if r and r[1] else None


def tune(path):
    r = data.read_crohme(path)
    try:
        return packed(clean(r[0]), r[1]) if r and r[0] else None
    except ValueError:
        return None


def of_school(seed):
    return [p for p in (packed(t, st) for t, st in school.make(SYMBOLS, seed, 1000)) if p]


def as_label(t):
    """A symbol as the labels write it: \\lt is <"""
    try:
        return clean(t)
    except ValueError:
        return t


def main():
    global SYMBOLS
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("mathwriting", type=pathlib.Path)
    ap.add_argument("crohme", type=pathlib.Path)
    ap.add_argument("out", type=pathlib.Path)
    ap.add_argument("--without", type=pathlib.Path, nargs="*", default=[])
    ap.add_argument("--limit", type=int, help="so many files of each set, to try it")
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    vocab = model.load_seq(HERE.parents[1] / "core/models/math.seq").vocab
    (a.out / "vocab.txt").write_text("\n".join(vocab))
    labels, drawn = [], collections.defaultdict(list)
    with Pool() as pool:
        files = lambda folder: (lambda f: f[::len(f) // a.limit or 1] if a.limit else f)(data.files(str(folder)))
        for name in "train", "synthetic", "valid":
            rows = [r for r in pool.imap(mathwriting, files(a.mathwriting / name), chunksize=200) if r]
            text = save(a.out, name, rows)
            labels += text if name != "valid" else []
        del rows
        for path in files(a.mathwriting / "symbols"):
            tex, st = data.read_mathwriting(path)
            drawn[tex.strip()].append([s for s in st if len(s)])
        seen = {k for folder in a.without for k in pool.imap(ink_of, files(folder), chunksize=50)}
        whole, parts, removed = [], [], 0
        for r in pool.imap(crohme, files(a.crohme), chunksize=50):
            if not r or r[0] in seen:
                removed += bool(r)
                continue
            seen.add(r[0])
            whole += [r[1]] if r[1] else []
            for k, c, st in r[3]:
                if k not in seen and len(drawn[c]) < 1500:
                    seen.add(k)
                    drawn[c].append([s for s in st if len(s)])
            for k, p in r[2]:
                if p and k not in seen:
                    seen.add(k)
                    parts.append(p)
        print(removed, "files of CROHME left out: the same ink twice, or in a test")
        labels += save(a.out, "crohme", whole)
        save(a.out, "pieces", parts)
        for folder in a.without[:1]:
            save(a.out, "tune", [r for r in pool.imap(tune, files(folder), chunksize=50) if r])
    # another pool: its processes start with the symbols in memory
    named = collections.defaultdict(list)
    for t, d in drawn.items():
        named[as_label(t)] += d
    SYMBOLS = school.scaled({t: d for t, d in named.items() if t in vocab})
    with Pool() as pool:
        n = SCHOOL // 1000 if not a.limit else 2
        labels += save(a.out, "school", [p for rows in pool.imap_unordered(of_school, range(n)) for p in rows])[:SCHOOL // 3]
    (a.out / "labels.txt").write_text("\n".join(labels) + "\n")


if __name__ == "__main__":
    main()
