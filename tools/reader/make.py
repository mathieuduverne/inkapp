#!/usr/bin/env python3
"""The lines the reader of text is trained on.

  make.py FOLDER      FOLDER/lines/*.pkl: lists of (PNG 48 high, text, set), and tests.pkl {name: [(PNG, text)]}

FOLDER holds what README.md lists: BRUSH.zip, ondb/strokes.npy and sentences.txt, tatoeba.parquet (English, French),
fonts/, and scans/NAME-*.parquet with NAME one of rimes, iam, belfort, vn, catmus (and their tests, test-NAME-*.parquet).
"""
import html
import importlib.util
import io
import multiprocessing
import pathlib
import pickle
import random
import re
import sys
import unicodedata

HERE = pathlib.Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / "executorch")]
import pyarrow.parquet as pq
from PIL import Image

import hand
import scan
from convert_line import ALPHABET

ROOT = HERE.parent.parent
KEPT = range(0, 170, 9)      # the writers of BRUSH kept for the tests
TIMES = {"rimes": 4, "iam": 4, "belfort": 1, "vn": 2, "catmus": 1}
PLAIN = str.maketrans({"’": "'", "‘": "'", "“": '"', "”": '"', "–": "-", "—": "-", "\u202f": " ", "\xa0": " ", "´": "'", "`": "'"})
SETS = {}

spec = importlib.util.spec_from_file_location("personal", HERE.parent / "personal" / "train.py")
personal = importlib.util.module_from_spec(spec)  # its picture() is the C code of the app
spec.loader.exec_module(personal)


def tidy(text):
    """The text with the characters of the reader. Accents in one character: some sets have them in two."""
    text = unicodedata.normalize("NFC", html.unescape(text)).replace("…", "...").replace(" ,", ",").replace(" .", ".")
    return re.sub(r"\s+", " ", text.translate(PLAIN)).strip()


def good(text):
    return 0 < len(text) < 120 and set(text) <= set(ALPHABET)


def png(picture):
    out = io.BytesIO()
    Image.fromarray(picture).save(out, "PNG")
    return out.getvalue()


def drawn(strokes):
    return personal.picture(strokes)[:, :-80]  # the grey end is put back when training


def rows(path):
    for batch in pq.ParquetFile(path).iter_batches(200):
        for row in batch.to_pylist():
            yield (row.get("image") or row["im"])["bytes"], tidy(row.get("text") or row.get("label") or "")


def job(job):
    kind, what, seed = job
    r, out = random.Random(seed), []

    def add(picture, text):
        if picture is not None and len(text) * 3 <= picture.shape[1] <= 1900:
            out.append((png(picture), text, kind))

    if kind == "brush":
        for writer in what:
            for text, points, last, _ in SETS["brush"][writer]:
                if good(tidy(text)):
                    for _ in range(3):
                        add(drawn(hand.shake(hand.split(points, last), r)), tidy(text))
    elif kind == "made":
        writers = [hand.Writer(SETS["brush"][w]) for w in r.sample([w for w in SETS["brush"] if w not in KEPT], 30)]
        while len(out) < what:
            text = SETS["texts"].one(r)
            strokes = r.choice(writers).write(text, r) if good(text) else None
            if strokes:
                add(drawn(hand.shake(strokes, r)), text)
    elif kind == "ondb":
        for text, strokes in SETS["ondb"][:5600]:
            if good(tidy(text)) and strokes:
                for _ in range(6):
                    add(drawn(hand.shake(strokes, r)), tidy(text))
    elif kind == "font":
        while len(out) < what:
            text = SETS["texts"].one(r)
            if good(text):
                try:
                    add(scan.printed(text, r.choice(SETS["fonts"]), r), text)
                except (OSError, ValueError):  # a font that cannot draw it
                    pass
    else:
        for image, text in rows(what):
            if good(text) and "^" not in text:
                for _ in range(TIMES[kind]):
                    add(scan.clean(Image.open(io.BytesIO(image)), r, r.random() < 0.65), text)
    r.shuffle(out)
    with open(SETS["out"] / f"{kind}-{seed}.pkl", "wb") as f:
        pickle.dump(out, f)
    return kind, len(out)


def tests(folder):
    r, out = random.Random(77), {}
    lines = [(tidy(t), hand.split(p, last)) for w in KEPT for t, p, last, _ in SETS["brush"].get(w, []) if good(tidy(t)) and re.search("[a-z]{3}", t)]
    out["en-brush"] = [(drawn(s), t) for t, s in r.sample(lines, min(200, len(lines)))]
    out["en-ondb"] = [(drawn(s), tidy(t)) for t, s in SETS["ondb"][5700:] if good(tidy(t)) and s][:200]
    writers = [hand.Writer(SETS["brush"][w]) for w in KEPT if w in SETS["brush"]]
    texts = hand.Texts(folder / "tatoeba.parquet", ROOT / "core/models", test=True)
    for name, french in (("fr-short", 1), ("en-short", 0)):
        out[name] = []
        while len(out[name]) < 200:
            text = texts.one(r, french)
            strokes = r.choice(writers).write(text, r, accents=1) if good(text) and len(text) <= 32 else None
            if strokes:
                out[name].append((drawn(strokes), text))
    for path in sorted((folder / "scans").glob("test-*.parquet")):
        lines = [x for x in rows(path) if good(x[1]) and "^" not in x[1]]
        some = [(scan.clean(Image.open(io.BytesIO(i)), random.Random(1), False), t) for i, t in r.sample(lines, min(200, len(lines)))]
        out[path.stem[5:]] = [x for x in some if x[0] is not None]
    return {k: [(png(p), t) for p, t in v] for k, v in out.items()}


def main(folder):
    folder = pathlib.Path(folder)
    out = folder / "lines"
    out.mkdir(exist_ok=True)
    SETS.update(out=out, brush=hand.brush(folder / "BRUSH.zip"), ondb=hand.ondb(folder / "ondb/strokes.npy", folder / "ondb/sentences.txt"),
                texts=hand.Texts(folder / "tatoeba.parquet", ROOT / "core/models"), fonts=sorted(map(str, (folder / "fonts").glob("*.?tf"))))
    with open(out / "tests.pkl", "wb") as f:
        pickle.dump(tests(folder), f)
    learnt = [w for w in sorted(SETS["brush"]) if w not in KEPT]
    jobs = [("brush", learnt[k::8]) for k in range(8)] + [("ondb", None)] + [("made", 10000)] * 26 + [("font", 10000)] * 7
    jobs += [(p.name.split("-")[0], p) for p in sorted((folder / "scans").glob("*.parquet")) if not p.name.startswith("test-")]
    with multiprocessing.get_context("fork").Pool() as pool:
        for kind, n in pool.imap_unordered(job, [(*j, 100 + i) for i, j in enumerate(jobs)]):
            print(kind, n, flush=True)


if __name__ == "__main__":
    main(sys.argv[1]) if len(sys.argv) == 2 else sys.exit(__doc__)
