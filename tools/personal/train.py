#!/usr/bin/env python3
"""Teach the app one person's hand (README.md).

    train.py general MATHWRITING CROHME               once: formulas of other people, kept in build/personal/
    train.py math cross INK ANNOTATIONS [FOLD]        trains without some pages, reads them, for each fold
    train.py math score INK ANNOTATIONS               reads them again with the models of cross
    train.py math final INK ANNOTATIONS OUT.seq       trains on every page
    train.py text cross INK ANNOTATIONS [FOLD]        the same for text
    train.py text score INK ANNOTATIONS
    train.py text final INK ANNOTATIONS OUT.pt        weights for tools/executorch/convert_line.py

Text needs the lines of other people that tools/reader/make.py writes, in build/personal/lines/."""
import ctypes as C
import io
import math
import os
import pathlib
import pickle
import random
import re
import subprocess
import sys
import time
import unicodedata
import zlib

import numpy as np
import torch
import torch.nn.functional as F

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent
WORK = ROOT / "build" / "personal"
MODELS = ROOT / "core" / "models"
sys.path[:0] = [str(HERE), str(HERE.parent / "seqrec"), str(HERE.parent / "executorch"), str(HERE.parent / "recog")]
import convert_line
import data
import ink
import model
import pages
import synth
from score import norm as same_formula

FOLDS = {"math": 5, "text": 4}
SHAPE = convert_line.SHAPE
READER = MODELS / "reader.pt"


# ---- the C code of the app -----------------------------------------------------------------------

def library():
    so = WORK / f"reader-{os.getpid()}.so"
    WORK.mkdir(parents=True, exist_ok=True)
    src = ROOT / "core" / "src"
    files = [p for d in ("recog", "util") for p in sorted((src / d).glob("*.c")) if p.name != "lines.c"]
    subprocess.run(["cc", "-O2", "-std=c11", "-D_GNU_SOURCE", "-shared", "-fPIC", "-o", so, HERE / "reader.c", *files, "-lm"], check=True)
    lib = C.CDLL(str(so))
    so.unlink()
    lib.reader_picture.restype = lib.reader_words.restype = lib.lex_new.restype = C.c_void_p
    lib.lex_add_file.argtypes = [C.c_void_p, C.c_char_p, C.c_float]
    return lib


LIB = library()
LIBC = C.CDLL(None)
LIBC.free.argtypes = [C.c_void_p]
address = lambda a: a.ctypes.data_as(C.c_void_p)


def flat(strokes):
    return np.concatenate(strokes).astype("<f4"), np.array([len(s) for s in strokes], np.int32)


def picture(strokes, shape=SHAPE):
    """What the reader gets: bytes, 0 paper, 255 ink."""
    (xy, n), width, s = flat(strokes), C.c_int(), np.array(shape, np.int32)
    p = LIB.reader_picture(address(xy), address(n), len(n), address(s), C.byref(width))
    out = np.ctypeslib.as_array(C.cast(p, C.POINTER(C.c_float)), (shape[0], width.value))
    out = (out * 255 + 0.5).astype(np.uint8)
    LIBC.free(p)
    return out


def ordered(strokes):
    xy, n = flat(strokes)
    out, count = np.zeros_like(xy), np.zeros_like(n)
    LIB.reader_order(address(xy), address(n), len(n), address(out), address(count))
    return np.split(out, np.cumsum(count)[:-1])


def words_list():
    """What the app knows of French and English: its word lists, and which words follow each other."""
    lx = LIB.lex_new()
    for l, boost in (("fr", 1.0), ("en", 0.0)):
        LIB.lex_add_file(lx, str(MODELS / f"lexicon-{l}.txt").encode(), boost)
    return lx, (C.c_void_p * 2)(*(LIB.phrases_load(str(MODELS / f"phrases-{l}.lm").encode(), l == "fr") for l in ("fr", "en")))


def words(answer, known):
    """The text the app makes of the answers of the reader, with its word lists."""
    tok = (C.c_char_p * (len(convert_line.ALPHABET) + 1))(b"", *(c.encode() for c in convert_line.ALPHABET))
    lp = np.ascontiguousarray(answer, np.float32)
    p = LIB.reader_words(tok, len(tok), address(lp), len(lp), C.c_void_p(known[0]), known[1])
    text = C.string_at(p).decode("utf-8", "replace")
    LIBC.free(p)
    return text


# ---- folds: a page is read only by a model that never saw it -------------------------------------

def folds(annotated, n):
    """{page: fold}; the same exercise done twice stays together."""
    group = lambda l: l["page"].removeprefix("review/").rsplit("/", 1)[0]
    names = sorted({group(l) for l in annotated})
    random.Random(7).shuffle(names)
    return {l["page"]: names.index(group(l)) % n for l in annotated}


def show(title, before, after, same):
    good = lambda read: sum(same(a) == same(b) for a, b in read)
    print(f"{title}: exactly right {good(before)} -> {good(after)} of {len(after)}, "
          f"characters {model.score(before)[1]:.1f}% -> {model.score(after)[1]:.1f}%")


# ---- formulas ------------------------------------------------------------------------------------

def _formula(path):
    r = data.read_crohme(path)
    return (data.as_mathwriting(r[0]), r[1]) if r and r[0] and r[1] else None


def general(mathwriting, crohme):
    """Other people's formulas: some to train with, so that the model keeps what it knows, some to check it."""
    from multiprocessing import Pool
    r = random.Random(3)
    hand = r.sample(data.files(f"{mathwriting}/train"), 24000)
    held = [p for p in data.files(crohme) if "TrainINKML_2013" in p and zlib.crc32(os.path.basename(p).encode()) % 10 == 0]
    train = [p for p in data.files(crohme) if re.search("TrainINKML_2013|trainData_2012|MatricesTrain", p)]
    with Pool() as p:
        out = {"mathwriting": p.map(data._mathwriting, hand, chunksize=200),
               "crohme": [x for x in p.map(data._crohme, train, chunksize=100) if x],
               "test": {"CROHME": [x for x in p.map(_formula, held) if x][:600],
                        "MathWriting": p.map(data.read_mathwriting, data.files(f"{mathwriting}/test")[:600])}}
    WORK.mkdir(parents=True, exist_ok=True)
    with open(WORK / "general.pkl", "wb") as f:
        pickle.dump(out, f)


def train_math(annotated, seed, out, made=8000, repeat=20, hand=12000, crohme=6000, lr=4e-4):
    random.seed(seed), np.random.seed(seed), torch.manual_seed(seed)
    r = random.Random(seed)
    own, others = synth.own_symbols(annotated), synth.other_symbols(r)
    with open(WORK / "general.pkl", "rb") as f:
        rest = pickle.load(f)
    samples = [(ink.features(ordered(st)), tex) for tex, st in (synth.make_formula(own, others, r) for _ in range(made))]
    samples += [(ink.features(ordered(l["strokes"])), l["text"]) for l in annotated if l["kind"] == "math"] * repeat
    samples += r.sample(rest["mathwriting"], hand) + r.sample(rest["crohme"], min(crohme, len(rest["crohme"])))
    net = model.load_seq(MODELS / "math.seq")
    model.train(net, 1, lambda _: samples, lr, save=str(out) + ".pt")
    model.save_seq(net, str(out))


def score_math(annotated):
    mine = [l for l in annotated if l["kind"] == "math"]
    fold, app = folds(mine, FOLDS["math"]), str(MODELS / "math.seq")
    tidy = lambda s: s.replace(" ", "")
    asked = [(l["text"], ordered(l["strokes"])) for l in mine]
    before, after = model.read_lines(app, asked), [None] * len(mine)
    for k in range(FOLDS["math"]):
        at = [i for i, l in enumerate(mine) if fold[l["page"]] == k]
        for i, read in zip(at, model.read_lines(str(WORK / f"math-{k}.seq"), [asked[i] for i in at])):
            after[i] = read
    show("Your formulas, on pages never seen", before, after, tidy)
    for (a, b), (_, c) in zip(before, after):
        if tidy(a) != tidy(b) or tidy(a) != tidy(c):
            print(f"  {a}   before {b}   now {c}")
    with open(WORK / "general.pkl", "rb") as f:
        for name, test in pickle.load(f)["test"].items():
            both = [model.read_lines(m, test) for m in (app, str(WORK / "math-0.seq"))]
            show(f"Other people, {name}", *both, same_formula)


# ---- text ----------------------------------------------------------------------------------------

NUMBER = {c: i + 1 for i, c in enumerate(convert_line.ALPHABET)}
tokens = lambda text: [NUMBER[c] for c in text] if all(c in NUMBER for c in text) else None


def unpack(png):
    """A line of tools/reader/make.py, with the grey end the app draws."""
    from PIL import Image
    return np.pad(np.asarray(Image.open(io.BytesIO(png))), ((0, 0), (0, SHAPE[2])), constant_values=128)


def others(n, r):
    """Lines other people wrote, as many of each set: the reader must not forget them."""
    sets = {}
    for path in sorted((WORK / "lines").glob("*.pkl")):
        if path.stem != "tests":
            with open(path, "rb") as f:
                for png, text, name in pickle.load(f):
                    sets.setdefault(name, []).append((png, text))
    return [(unpack(png), text) for lines in sets.values() for png, text in r.sample(lines, min(len(lines), n // len(sets)))]


def train_text(annotated, seed, out, made=1500, repeat=12, rest=3000, lr=1e-4, widest=1000, whole=True):
    random.seed(seed), np.random.seed(seed), torch.manual_seed(seed)
    torch.set_flush_denormal(True)
    r = random.Random(seed)
    own, letters = synth.own_letters(annotated), synth.other_letters()
    if not whole:  # letters only, no word as it was written
        own = {s: drawn for s, drawn in own.items() if s[0] != " "}
    common = {l: [w.split()[0] for w in open(MODELS / f"lexicon-{l}.txt", encoding="utf-8")][:4000] for l in ("fr", "en")}
    samples = []
    for _ in range(made):
        text, strokes = synth.make_text(common, own, letters, r)
        samples.append((picture(strokes), text))
    for _ in range(repeat):
        samples += [(picture(synth.jitter(l["strokes"], r)), l["text"]) for l in annotated if l["kind"] == "text"]
    samples += others(rest, r)
    samples = [(p, tokens(t)) for p, t in samples if tokens(t) and p.shape[1] <= widest]
    samples.sort(key=lambda s: s[0].shape[1] + r.random() * 60)
    batches = [samples[i:i + 12] for i in range(0, len(samples), 12)]
    r.shuffle(batches)
    net = convert_line.Reader(READER)  # not .train(): the batch norms stay as they are
    opt, start, losses = torch.optim.AdamW(net.parameters(), lr=lr, weight_decay=1e-4), time.time(), []
    for i, batch in enumerate(batches):
        done = (i + 1) / len(batches)
        opt.param_groups[0]["lr"] = lr * min(1, done / 0.08) * (1 + math.cos(math.pi * done)) / 2
        x = np.full((len(batch), 1, SHAPE[0], (max(p.shape[1] for p, _ in batch) + 63) // 64 * 64), 128 / 255, np.float32)
        for k, (p, _) in enumerate(batch):
            x[k, 0, :, :p.shape[1]] = p.astype(np.float32) / 255
        with torch.autocast("cpu", dtype=torch.bfloat16):
            answer = net.logits(torch.from_numpy(x))
        loss = F.ctc_loss(torch.log_softmax(answer.float(), -1).transpose(0, 1), torch.tensor([c for _, y in batch for c in y]),
                          torch.tensor([(p.shape[1] + 7) // 8 for p, _ in batch]), torch.tensor([len(y) for _, y in batch]), zero_infinity=True)
        opt.zero_grad()
        loss.backward()
        torch.nn.utils.clip_grad_norm_(net.parameters(), 1.0)
        opt.step()
        losses.append(loss.item())
        if i % 50 == 49:
            print(f"{i + 1}/{len(batches)}, loss {np.mean(losses[-50:]):.3f}, {time.time() - start:.0f} s", flush=True)
    torch.save({k: v.half() if v.is_floating_point() else v for k, v in net.state_dict().items()}, out)


RECIPES = [dict(made=1500, repeat=10, whole=False), dict(made=3000, repeat=10, rest=2500),
           dict(made=3000, repeat=20, rest=2500, lr=3e-4), dict(made=2000, repeat=20, rest=2500, lr=3e-4, whole=False)]


KEEP = 0.3  # share of the weights the trainings started from: without it other people's writing is forgotten


def teach_text(annotated, seed, out):
    """The mean of the weights of a few short trainings reads better than any of them."""
    mean = {}
    for recipe in RECIPES:
        train_text(annotated, seed, out, **recipe)
        for k, v in torch.load(out, map_location="cpu").items():
            mean[k] = mean.get(k, 0) + v.float() * (1 - KEEP) / len(RECIPES) if v.is_floating_point() else v
    for k, v in convert_line.Reader(READER).state_dict().items():
        mean[k] = mean[k] + v.float() * KEEP if v.is_floating_point() else mean[k]
    torch.save({k: v.half() if v.is_floating_point() else v for k, v in mean.items()}, out)


@torch.no_grad()
def read_with(weights, lines, lexicon):
    """[(text, what the app makes of its picture)]"""
    net, out = convert_line.Reader(weights), []
    for p, text in lines:
        out.append((text, words(net(torch.from_numpy(p.astype(np.float32) / 255)[None, None]).numpy(), lexicon)))
    return out


def score_text(annotated, each=100):
    mine = [l for l in annotated if l["kind"] == "text"]
    fold, lexicon = folds(mine, FOLDS["text"]), words_list()
    lines = [(picture(l["strokes"]), l["text"]) for l in mine]
    before, after = read_with(READER, lines, lexicon), [None] * len(mine)
    for k in range(FOLDS["text"]):
        at = [i for i, l in enumerate(mine) if fold[l["page"]] == k]
        for i, read in zip(at, read_with(WORK / f"text-{k}.pt", [lines[i] for i in at], lexicon)):
            after[i] = read
    plain = lambda s: "".join(c for c in unicodedata.normalize("NFD", s.lower()) if not unicodedata.combining(c))
    show("Your lines, on pages never seen", before, after, lambda s: s)
    show("the same, accents and capitals aside", before, after, plain)
    for (t, x), (_, y) in zip(before, after):
        print(f"  {t}   before {x}   now {y}")
    with open(WORK / "lines" / "tests.pkl", "rb") as f:
        for name, test in pickle.load(f).items():
            test = [(unpack(png), t) for png, t in test[:each]]
            show(f"Other people, {name}", *(read_with(w, test, lexicon) for w in (READER, WORK / "text-0.pt")), lambda s: s)


def main(what, how, *args):
    if what == "general":
        return general(how, *args)
    annotated = pages.load(args[0], args[1])
    if how == "score":
        return score_math(annotated) if what == "math" else score_text(annotated)
    teach = train_math if what == "math" else teach_text
    if how == "final":
        return teach(annotated, 99, args[2])
    fold = folds([l for l in annotated if l["kind"] == what], FOLDS[what])
    for k in [int(args[2])] if len(args) > 2 else range(FOLDS[what]):
        out = WORK / f"{what}-{k}.{'seq' if what == 'math' else 'pt'}"
        teach([l for l in annotated if fold.get(l["page"]) != k], k, out)
    if len(args) < 3:
        (score_math if what == "math" else score_text)(annotated)


if __name__ == "__main__":
    if len(sys.argv) < 4 or sys.argv[1] not in ("general", "math", "text"):
        sys.exit(__doc__)
    torch.set_num_threads(int(os.environ.get("THREADS", os.cpu_count())))
    main(*sys.argv[1:])
