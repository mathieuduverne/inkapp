#!/usr/bin/env python3
"""Everybody's pen strokes in one file, for pen.py.

  hands.py FOLDER      FOLDER/hands.npz

FOLDER holds BRUSH.zip and ondb/ as for make.py, and:
  unipen/     the folder CDROM/train_r01_v07 of https://zenodo.org/records/1195803
  plucoll/    https://zenodo.org/records/7894283
both CC BY 4.0. hands.npz: P, the points of all lines one after the other; L, whether a point is the last of its stroke; C, the
letter it belongs to, or -1; at, where each line starts; w, its writer in names ("set/writer", T before those kept for tests); text."""
import hashlib
import multiprocessing
import pathlib
import random
import re
import sys

import numpy as np

import hand
from make import ALPHABET, KEPT

# The parts of UNIPEN number the pen-ups with the strokes, or not. Those where neither fits the labels are left out.
WITH_UPS = set("hpp nic sta pri".split())
STROKES_ONLY = set("aga anj apa apc apd ape app art att atu bba bbb bbc bbd ced cee dar hpb huj ibm imp imt int kai kar lou not pap par pcl "
                   "phi rim scr sie".split())


def lines_of(path, root, depth=0):
    """A UNIPEN file with the ones it includes."""
    for line in path.read_text(encoding="latin1").split("\n"):
        name = line[8:].split() if line.startswith(".INCLUDE") and depth < 6 else None
        found = [p for p in (root / name[0], path.parent / name[0]) if p.is_file()] if name else []
        if found:
            yield from lines_of(found[0], root, depth + 1)
        elif name is None:
            yield line.rstrip("\r")


def unipen(job):
    """[(set/writer, text, strokes)]"""
    path, root = job
    part = path.relative_to(root / "data").parts[1]
    if part not in WITH_UPS | STROKES_ONLY:
        return []
    pieces, segments, columns, writer, points = [], [], (0, 1), "", None
    for line in lines_of(path, root / "include"):
        if line[:1] == ".":
            word, _, rest = line.partition(" ")
            points = None
            if word == ".COORD":
                names = rest.split()
                columns = tuple(names.index(c) if c in names else i for i, c in enumerate("XY"))
            elif word in (".PEN_DOWN", ".PEN_UP"):
                points = []
                pieces.append((word == ".PEN_DOWN", points))
            elif word == ".WRITER_ID":
                writer = rest.strip()[:40]
            elif word == ".SEGMENT":
                m = re.match(r'(WORD|TEXT)\s+([-0-9:,\s]*?)\s*(?:\S+)?\s*"(.*)"\s*$', rest)
                if m:
                    segments.append((m[2].replace(" ", ""), m[3], writer))
        elif points is not None:
            try:
                v = [float(x) for x in line.split()]
            except ValueError:
                continue
            if len(v) > max(columns):
                points.append((v[columns[0]], -v[columns[1]]))
    if part in STROKES_ONLY:
        pieces = [p for p in pieces if p[0]]
    out = []
    for where, text, writer in segments:
        strokes = []
        for m in [re.fullmatch(r"(\d+)(?::(\d+))?(?:-(\d+)(?::(\d+))?)?", w) for w in where.split(",")]:
            first, last = (int(m[1]), int(m[3] or m[1])) if m else (0, len(pieces))
            if not first <= last < len(pieces):
                strokes = []
                break
            for i in range(first, last + 1):
                p = pieces[i][1][int(m[2] or 0) if i == first else 0:int(m[4]) + 1 if m[4] and i == last else None]
                if pieces[i][0] and p:
                    strokes.append(np.array(p, np.float32))
        text = re.sub(r"\s+", " ", re.sub(r'\\+"', '"', text.replace("\\@", "")).replace("\\\\", "\\")).strip()
        if strokes and 0 < len(text) <= 90 and set(text) <= set(ALPHABET) and 3 <= sum(map(len, strokes)) <= 6000:
            out.append((f"uni/{part}/{writer or path.stem[:4]}", text, strokes, None))
    return out


def plucoll(path):
    """The same, with the letter of each point."""
    pieces, words, points, out = [], [], None, []
    for line in path.read_text(encoding="latin1").split("\n"):
        if line[:1] == ".":
            points = None
            if line.startswith(".PEN_DOWN"):
                points = []
                pieces.append(points)
            elif line.startswith(".PEN_UP"):
                pieces.append(None)
            elif m := re.match(r'\.SEGMENT WORD (\d+)-(\d+) \S+ "(.*)"', line):
                words.append((int(m[1]), int(m[2]), m[3], []))
            elif words and (m := re.match(r'\.SEGMENT CHAR (\d+):(\d+)-(\d+):(\d+) \S+ "(.*)"', line)):
                words[-1][3].append((*map(int, m.groups()[:4]), m[5]))
        elif points is not None and len(line.split()) > 1:
            x, y = line.split()[:2]
            points.append((float(x), -float(y)))
    for first, last, text, letters in words:
        used = [k for k in range(first, min(last + 1, len(pieces))) if pieces[k]]
        if last >= len(pieces) or not used or not set(text) <= set(ALPHABET):
            continue
        of = {k: np.full(len(pieces[k]), -1, np.int16) for k in used}
        for i, (k0, p0, k1, p1, _) in enumerate(letters):
            for k in of.keys() & set(range(k0, k1 + 1)):
                of[k][p0 if k == k0 else 0:p1 + 1 if k == k1 else None] = i
        for q in of.values():  # a link between two letters goes with the first
            for j in range(1, len(q)):
                q[j] = q[j - 1] if q[j] < 0 else q[j]
            for j in range(len(q) - 2, -1, -1):
                q[j] = q[j + 1] if q[j] < 0 else q[j]
        known = "".join(c[4] for c in letters) == text and all(q[0] >= 0 for q in of.values())
        out.append((f"plu/{path.parent.name}", text, [np.array(pieces[k], np.float32) for k in used], np.concatenate([of[k] for k in used]) if known else None))
    return out


def main(folder):
    folder, all_ = pathlib.Path(folder), []
    with multiprocessing.get_context("fork").Pool() as pool:
        for r in pool.imap(plucoll, sorted((folder / "plucoll").rglob("*.dat"))):
            all_ += r
        files = [(p, folder / "unipen") for d in "678" for p in sorted((folder / "unipen/data" / d).rglob("*")) if p.is_file()]
        seen = set()
        for line in (x for r in pool.imap(unipen, files, chunksize=20) for x in r):
            ink = hashlib.md5(b"".join(s.tobytes() for s in line[2])).digest()
            if ink not in seen:
                seen.add(ink)
                all_.append(line)
    r = random.Random(4)
    kept = {"ond/end", *r.sample(sorted({l[0] for l in all_ if l[0][:3] == "uni"}), 30), *r.sample(sorted({l[0] for l in all_ if l[0][:3] == "plu"}), 4)}
    for writer, samples in hand.brush(folder / "BRUSH.zip").items():
        kept |= {f"bru/{writer}"} if writer in KEPT else set()
        all_ += [(f"bru/{writer}", text, hand.split(points, last), character) for text, points, last, character in samples]
    for i, (text, strokes) in enumerate(hand.ondb(folder / "ondb/strokes.npy", folder / "ondb/sentences.txt")):
        all_.append(("ond/end" if i >= 5700 else "ond/start", text, strokes, None))
    all_ = [l for l in all_ if sum(map(len, l[2])) > 2 and (l[3] is None or len(l[3]) == sum(map(len, l[2])))]
    n = np.array([sum(map(len, l[2])) for l in all_])
    at = np.r_[0, np.cumsum(n)]
    P, L, C = np.zeros((n.sum(), 2), np.float32), np.zeros(n.sum(), bool), np.full(n.sum(), -1, np.int16)
    for (_, _, strokes, letters), a, b in zip(all_, at, at[1:]):
        points = np.concatenate(strokes)
        P[a:b] = points - points.min(0)
        L[a + np.cumsum([len(s) for s in strokes]) - 1] = True
        if letters is not None:
            C[a:b] = letters
    name = lambda w: w[:4] + "T" * (w in kept) + w[4:]
    names = sorted({name(l[0]) for l in all_})
    number = {w: i for i, w in enumerate(names)}
    np.savez_compressed(folder / "hands.npz", P=P, L=L, C=C, at=at, w=np.array([number[name(l[0])] for l in all_], np.int32),
                        names=np.array(names), text=np.array("\n".join(l[1].replace("\n", " ") for l in all_)))
    print(len(all_), "lines,", len(names), "writers")


if __name__ == "__main__":
    main(sys.argv[1]) if len(sys.argv) == 2 else sys.exit(__doc__)
