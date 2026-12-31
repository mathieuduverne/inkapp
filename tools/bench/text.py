#!/usr/bin/env python3
"""Scores the reader of text on 300 lines of real handwriting, as the app reads them: drawn by its C code, then its word lists.

  tools/bench/text.py FOLDER [READER.pt [PEN.seq]]      those of core/models unless told; - for PEN.seq: without it

FOLDER holds strokes.npy and sentences.txt, an extract of IAM-OnDB (English, non-commercial research):
  https://raw.githubusercontent.com/swechhachoudhary/Handwriting-synthesis/master/data/strokes.npy   (and sentences.txt)

The lines are the last 300 of the 6,000; tools/reader never trains on them, but it does on others of the same set, and 200
of them served to tune the word models. Compare two readers with it, not inkapp with published scores (docs/benchmarks.md).
Needs torch, transformers, numpy, scipy, scikit-image, pyyaml, pyarrow, pillow and cc.
"""
import multiprocessing
import os
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
if len(sys.argv) < 2:
    sys.exit(__doc__)
sys.path.insert(0, str(ROOT / "tools/reader"))
import numpy as np
import torch

import app
import hand
import make

torch.set_num_threads(1)


def edits(a, b):
    """How many letters (or words) to change, add or take away."""
    row = list(range(len(b) + 1))
    for i, x in enumerate(a, 1):
        corner, row[0] = row[0], i
        for j, y in enumerate(b, 1):
            corner, row[j] = row[j], min(row[j] + 1, row[j - 1] + 1, corner + (x != y))
    return row[-1]


def read(job):
    strokes, truth = job
    x = torch.from_numpy(app.picture(strokes).astype(np.float32) / 255)[None, None]
    with torch.no_grad():
        return truth, app.words(NET(x).numpy(), KNOWN, strokes, PEN)


if __name__ == "__main__":
    folder, weights = pathlib.Path(sys.argv[1]), sys.argv[2] if len(sys.argv) > 2 else ROOT / "core/models/reader.pt"
    lines = [(s, make.tidy(t)) for t, s in hand.ondb(folder / "strokes.npy", folder / "sentences.txt")[5700:] if s and make.good(make.tidy(t))]
    NET, KNOWN = app.convert_line.Reader(weights), app.words_list()
    PEN = app.pen() if len(sys.argv) < 4 else app.pen(sys.argv[3]) if sys.argv[3] != "-" else None
    with multiprocessing.get_context("fork").Pool(max(1, (os.cpu_count() or 2) - 1)) as pool:
        out = pool.map(read, lines, chunksize=4)
    letters = sum(edits(t, g) for t, g in out) / sum(len(t) for t, _ in out)
    words = sum(edits(t.split(), g.split()) for t, g in out) / sum(len(t.split()) for t, _ in out)
    print(f"{len(out)} lines: {100 * letters:.1f}% of characters wrong, {100 * words:.1f}% of words wrong, {100 * sum(t == g for t, g in out) / len(out):.0f}% of lines without any mistake")
