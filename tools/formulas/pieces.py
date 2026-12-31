"""Parts of the formulas of CROHME, as formulas of their own: \\frac{a+b}{2}=c also gives a+b, \\frac{a+b}{2}, 2=c...

CROHME says which strokes make each symbol. A formula whose symbols cannot be matched to its label without doubt is left out."""
import pathlib
import random
import sys

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / "seqrec"), str(HERE.parent / "recog")]
import data
import inkml
from latex import clean, join
from prepare import order_key

MOST = 14  # pieces of one formula


def group(t, i):
    """t[i] is {: the place after its }"""
    depth = 0
    while i < len(t):
        depth += (t[i] == "{") - (t[i] == "}")
        i += 1
        if not depth:
            return i
    raise ValueError("no }")


def atoms(t):
    """[(start, end)] of the symbols of a row, each with its ^ and _"""
    out, i = [], 0
    while i < len(t):
        a = i
        if t[i] in ("^", "_"):
            raise ValueError("nothing under a ^")
        if t[i] == "{":
            i = group(t, i)
        else:
            many = {"\\frac": 2, "\\sqrt": 1}.get(t[i], 0)
            i += 1
            if many and i < len(t) and t[i] == "[":
                i = t.index("]", i) + 1
            for _ in range(many):
                i = group(t, i)
        while i < len(t) and t[i] in ("^", "_"):
            i = group(t, i + 1)
        out.append((a, i))
    return out


def match(tex, symbols):
    """(tokens, the number of the symbol each one is drawn by, or None), or None"""
    t = data.tokenize(clean(tex))
    free = {}
    for j, (c, _) in enumerate(symbols):
        free.setdefault(tuple(data.tokenize(clean(c))), []).append(j)
    names = sorted((x for x in free if len(x) > 1), key=len, reverse=True)
    own, i = [None] * len(t), 0
    while i < len(t):
        if t[i] in ("{", "}", "^", "_"):
            i += 1
            continue
        tries = [x for x in names if tuple(t[i:i + len(x)]) == x] + [(t[i],)] + ([("-",)] if t[i] == "\\frac" else [])
        key = next((x for x in tries if free.get(x)), None)
        if key is None:
            return None
        j = free[key].pop(0)
        own[i:i + len(key)] = [j] * len(key)
        i += len(key)
    return None if any(free.values()) else (t, own)


def pieces(path):
    """[(LaTeX, strokes)]"""
    ink = inkml.read(path)
    if not ink or not ink[0] or not ink[2]:
        return []
    tex, strokes, symbols = ink
    try:
        m = match(tex, [(data.ALIAS.get(c, c), ids) for c, ids in symbols])
        if not m:
            return []
        t, own = m
        last = {}  # a symbol written twice must be drawn in the order of the label
        for j in [j for i, j in enumerate(own) if j is not None and (i == 0 or own[i - 1] != j)]:
            if last.get(symbols[j][0], -1) > j:
                return []
            last[symbols[j][0]] = j
        out = []

        def add(a, b):
            ids = {x for j in {own[i] for i in range(a, b)} - {None} for x in symbols[j][1]}
            st = [np.array(strokes[x], float) for x in sorted(ids, key=order_key) if strokes.get(x)]
            if st:
                out.append((join(t[a:b]), st))

        def row(a, b):
            at = [(a + x, a + y) for x, y in atoms(t[a:b])]
            for i in range(len(at)):
                for j in range(i, len(at)):
                    if (at[i][0], at[j][1]) != (0, len(t)):
                        add(at[i][0], at[j][1])
            for i, end in at:
                while i < end:
                    if t[i] == "{":
                        close = group(t, i)
                        if close - i > 2:
                            row(i + 1, close - 1)
                        i = close
                    else:
                        i += 1
        row(0, len(t))
    except ValueError:
        return []
    random.Random(path.rsplit("/", 1)[-1]).shuffle(out)
    return out[:MOST]
