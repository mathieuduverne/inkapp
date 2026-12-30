#!/usr/bin/env python3
"""What words follow each other: core/models/phrases-fr.lm and phrases-en.lm, read by core/src/recog/phrases.c.

  phrases.py opus.parquet tatoeba.parquet OUT_FOLDER

opus.parquet: the French-English part of OPUS-100; tatoeba.parquet: the sentences make.py uses (README.md). Counts of one,
two and three words in a row, in lower case, with absolute discounting: a sequence never seen falls back on a shorter one.

The file, little endian: "IKPH", u32 1, words, sequences of two, of three, other words of the word list. Then
  words        u32 start of each in the letters (one more at the end), the letters; sorted, so that they can be searched
  one word     u8 cost, u8 cost of falling back on it (1/12 of a nat)
  two words    u32 first sequence of each first word (one more), then u16 second word, u8 cost, u8 cost of falling back
  three words  u32 first sequence of each pair (one more), then u16 third word, u8 cost
  others       as the words: the word list has them but the sentences do not
"""
import collections
import math
import pathlib
import re
import sys

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / "seqrec")]
from lexicon import VULGAR

MODELS = HERE.parent.parent / "core/models"
LETTERS = "a-zàâäçéèêëîïôöùûüÿ"
WORDS = {"fr": re.compile(rf"[{LETTERS}]+'|[{LETTERS}]+|\d+|[^\s{LETTERS}\d]"), "en": re.compile(r"[a-z]+(?:'[a-z]+)?|\d+|[^\sa-z\d]")}
DISCOUNT, START = 0.6, "<s>"


def spelled(text):
    return text.lower().replace("’", "'").replace("œ", "oe").replace("æ", "ae")


def words(text, lang):
    """The words of a text, "#" for a number."""
    return ["#" if w[0].isdigit() else w for w in WORDS[lang].findall(spelled(text))]


def count(sentences, lang):
    n = [collections.Counter() for _ in range(3)]
    for s in sentences:
        w = [START] + words(s, lang) + ["</s>"]
        n[0].update(w[1:])
        n[1].update(zip(w, w[1:]))
        n[2].update(zip(w, w[1:], w[2:]))
    vulgar = re.compile(VULGAR[lang])  # a badly written word must not turn into one, as with the word lists
    known = {w for w, c in n[0].items() if c > 2 and not vulgar.fullmatch(w)} | {START}
    n[0][START] = 0
    keep = lambda k, c, least: c >= least and all(w in known for w in k)
    return {w: n[0][w] for w in known}, {k: c for k, c in n[1].items() if keep(k, c, 2)}, {k: c for k, c in n[2].items() if keep(k, c, 3)}


def table(names):
    letters = [w.encode() for w in names]
    return np.cumsum([0] + [len(b) for b in letters]).astype("<u4").tobytes() + b"".join(letters)


def cost(p):
    return min(255, round(-math.log(p) * 12)) if p > 0 else 255


def save(path, one, two, three, others):
    names = sorted(one, key=str.encode)
    assert len(names) < 65536
    at, total = {w: i for i, w in enumerate(names)}, sum(one.values())
    after2, after3 = collections.defaultdict(lambda: [0, 0]), collections.defaultdict(lambda: [0, 0])
    for sums, seen in ((after2, two), (after3, three)):
        for k, c in seen.items():
            sums[k[:-1]][0] += c
            sums[k[:-1]][1] += 1
    back = lambda sums, k: DISCOUNT * sums[k][1] / sums[k][0] if k in sums else 1.0
    p1 = {w: c / total for w, c in one.items()}
    p2 = {k: (c - DISCOUNT) / after2[k[:1]][0] + back(after2, k[:1]) * p1[k[1]] for k, c in two.items()}
    p3 = {k: (c - DISCOUNT) / after3[k[:2]][0] + back(after3, k[:2]) * p2.get(k[1:], back(after2, k[1:2]) * p1[k[2]]) for k, c in three.items()}
    order2 = sorted(two, key=lambda k: (at[k[0]], at[k[1]]))
    place = {k: i for i, k in enumerate(order2)}
    order3 = sorted((k for k in three if k[:2] in place), key=lambda k: (place[k[:2]], at[k[2]]))
    first = lambda keys, n: np.searchsorted(np.array(keys), np.arange(n + 1)).astype("<u4").tobytes()
    u1, u2 = lambda v: np.array(v, "u1").tobytes(), lambda v: np.array(v, "<u2").tobytes()
    extra = sorted(others - set(names), key=str.encode)
    with open(path, "wb") as f:
        f.write(b"IKPH" + np.array([1, len(names), len(order2), len(order3), len(extra)], "<u4").tobytes())
        f.write(table(names) + u1([cost(p1[w]) for w in names]) + u1([cost(back(after2, (w,))) for w in names]))
        f.write(first([at[k[0]] for k in order2], len(names)) + u2([at[k[1]] for k in order2]))
        f.write(u1([cost(p2[k]) for k in order2]) + u1([cost(back(after3, k)) for k in order2]))
        f.write(first([place[k[:2]] for k in order3], len(order2)) + u2([at[k[2]] for k in order3]) + u1([cost(p3[k]) for k in order3]))
        f.write(table(extra))
    return len(names), len(order2), len(order3), len(extra)


def main(opus, tatoeba, out):
    import pyarrow.parquet as pq
    import hand
    pairs, own = pq.read_table(opus)["translation"].to_pylist(), pq.read_table(tatoeba)
    tests = hand.Texts(tatoeba, MODELS, test=True).sentences  # never learnt
    for lang, column in zip(("en", "fr"), own.column_names):
        left_out = set(tests[lang])
        sentences = [p[lang] for p in pairs if len(p[lang]) < 160] + [s for s in own[column].to_pylist() if s] * 2
        with open(MODELS / f"lexicon-{lang}.txt", encoding="utf-8") as f:
            others = {spelled(line.split()[0]) for line in f if line.strip()}
        print(lang, *save(pathlib.Path(out) / f"phrases-{lang}.lm", *count((s for s in sentences if s not in left_out), lang), others))


if __name__ == "__main__":
    main(*sys.argv[1:]) if len(sys.argv) == 4 else sys.exit(__doc__)
