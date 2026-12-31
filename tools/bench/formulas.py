#!/usr/bin/env python3
"""Scores a formula model on handwritten formulas (.inkml), read by the C code of the app.

  tools/bench/formulas.py FOLDER [MODEL.seq]      a CROHME test set; core/models/math.seq unless told

CROHME 2019, the set of docs/benchmarks.md: unzip https://www.kaggle.com/datasets/ntcuong2103/crohme2019
and give its folder crohme2019/test. Exact = the same formula, whatever the way its LaTeX is written
(braces, \\left, order of ^ and _). It is not the official tool of the competition. Needs numpy and cc.
"""

import glob
import os
import pathlib
import re
import struct
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/recog"))
import inkml  # noqa: E402
from prepare import order_key  # noqa: E402

# ways to write the same thing, and what draws nothing
A = {
    "\\geq": "\\ge",
    "\\leq": "\\le",
    "\\neq": "\\ne",
    "\\rightarrow": "\\to",
    "\\lt": "<",
    "\\gt": ">",
    "\\cdots": "\\ldots",
    "\\dots": "\\ldots",
    "\\ast": "*",
    "\\{": "\\{",
    "\\lbrack": "[",
    "\\rbrack": "]",
    "\\vert": "|",
    "\\mid": "|",
    "\\prime": "'",
    "\\dfrac": "\\frac",
    "\\tfrac": "\\frac",
    "\\parallel": "\\|",
}
DROP = {
    "\\left",
    "\\right",
    "\\big",
    "\\Big",
    "\\bigg",
    "\\Bigg",
    "\\limits",
    "\\mathrm",
    "\\mbox",
    "\\text",
    "\\mathbf",
    "\\mathit",
    "\\,",
    "\\;",
    "\\:",
    "\\!",
    "\\ ",
    "$",
    "\\displaystyle",
    "\\quad",
    "\\operatorname",
    "\\rm",
    "\\hbox",
    "\\mathop",
    "~",
}


def canon(s):
    s = re.sub(r"\.\s*\.\s*\.", r"\\ldots ", s)
    T = [A.get(t, t) for t in re.findall(r"\\[a-zA-Z]+|\\.|\S", s) if t not in DROP]
    i = 0

    def atom():
        nonlocal i
        if i >= len(T):
            return ""
        t = T[i]
        i += 1
        if t == "{":
            r = seq("}")
            i += 1
            return r
        if t == "\\frac":
            a = atom()
            return "F(" + a + ")(" + atom() + ")"
        if t == "\\sqrt":
            o = ""
            if i < len(T) and T[i] == "[":
                i += 1
                o = seq("]")
                i += 1
            return "R[" + o + "](" + atom() + ")"
        if t in ("\\hat", "\\bar", "\\vec", "\\tilde", "\\dot", "\\overline", "\\widehat"):
            return t + "(" + atom() + ")"
        return t + " "

    def seq(end):
        nonlocal i
        o = []
        while i < len(T) and T[i] != end:
            sup = sub = ""
            b = atom() if T[i] not in "^_" else ""
            while i < len(T) and T[i] in ("^", "_", "'"):
                k = T[i]
                i += 1
                if k == "'":
                    sup += "' "
                elif k == "^":
                    sup += atom()
                else:
                    sub += atom()
            o.append(b + ("^(" + sup + ")" if sup else "") + ("_(" + sub + ")" if sub else ""))
        return "".join(o)

    r = ""
    while i < len(T):
        r += seq(None) if T[i] != "}" else (T.__setitem__(i, "\\}") or "")
    return r


def write(items, path):
    with open(path, "wb") as f:
        for label, strokes in items:
            text = label.replace("\t", " ").replace("\n", " ").encode()
            f.write(struct.pack("<i", len(text)) + text + struct.pack("<i", len(strokes)))
            for s in strokes:
                f.write(struct.pack("<i", len(s)) + struct.pack(f"<{2 * len(s)}f", *[v for p in s for v in p]))


def main(folder, model):
    items = []
    for path in sorted(glob.glob(os.path.join(folder, "*.inkml"))):
        ink = inkml.read(path)
        if ink and ink[0] and ink[1]:
            items.append((ink[0], [ink[1][t] for t in sorted(ink[1], key=order_key) if ink[1][t]]))
    if not items:
        sys.exit(f"no formulas in {folder}")
    lm = [p for p in [os.path.splitext(model)[0] + ".lm"] if os.path.exists(p)]
    jobs = max(1, (os.cpu_count() or 2) - 1)
    with tempfile.TemporaryDirectory() as tmp:
        c = sorted(map(str, [*(ROOT / "core/src/recog").glob("*.c"), *(ROOT / "core/src/util").glob("*.c")]))
        subprocess.run(["cc", "-O2", "-std=c11", "-D_GNU_SOURCE", "-w", "-o", f"{tmp}/read", str(ROOT / "tools/seqrec/eval_seq.c"), *c, "-lm"], check=True)
        start, running = time.time(), []
        for k in range(jobs):
            write(items[k::jobs], f"{tmp}/{k}.bin")
            running.append(subprocess.Popen([f"{tmp}/read", model, f"{tmp}/{k}.bin", *lm], stdout=subprocess.PIPE, text=True))
        pairs = [line.split("\t", 1) for p in running for line in p.communicate()[0].split("\n")[:-1]]
        took = time.time() - start
    if len(pairs) != len(items) or any(p.returncode for p in running):
        sys.exit("the reader stopped before the end")
    right = [canon(a) == canon(b) for a, b in pairs]
    size = [len(re.findall(r"\\[a-zA-Z]+|[^\s{}^_$]", a)) for a, _ in pairs]
    print(
        f"{len(right)} formulas, exactly right: {100 * sum(right) / len(right):.1f}%, about {1000 * took * jobs / len(right):.0f} ms each on one core of this computer"
    )
    for low, high in (1, 5), (6, 10), (11, 20), (21, 999):
        part = [r for r, n in zip(right, size) if low <= n <= high]
        if part:
            print(f"  {f'{low} to {high}' if high < 999 else f'{low} or more'} symbols: {sum(part)} of {len(part)}, {100 * sum(part) / len(part):.0f}%")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else str(ROOT / "core/models/math.seq"))
