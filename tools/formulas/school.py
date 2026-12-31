"""Sums and equations of school, which MathWriting and CROHME hold few of: -18\\times6=, 1+2+3+4, 12\\rightarrow+4\\rightarrow16.

Set from single symbols people wrote, mostly the same drawing of a symbol all along a formula, as one hand would.
Heights are counted in digits; 0 is the foot of the digits, and up is negative."""
import random

import numpy as np

import data
from latex import clean

SMALL = set("acemnorsuvwxz") | {"\\" + n for n in "alpha epsilon iota kappa nu omega pi sigma tau upsilon".split()}  # as high as an x
HEIGHT = {"+": .6, "\\times": .5, "\\div": .55, "\\pm": .75, "<": .55, ">": .55, "\\le": .7, "\\ge": .7, "\\ne": .65, "\\approx": .45,
          ",": .3, ".": .06, "(": 1.4, ")": 1.4, "[": 1.35, "]": 1.35, "\\{": 1.4, "\\}": 1.4, "/": 1.25, "!": 1.05, "\\infty": .5,
          "\\prime": .35, "\\cdot": .06, "\\sum": 1.7, "\\int": 2.1, "\\Delta": 1, "\\%": 1, "f": 1.2}
FOOT = {"g": .4, "j": .35, "p": .4, "q": .4, "y": .4, "\\mu": .35, "\\rho": .35, "\\gamma": .35, "\\beta": .25, "\\eta": .3, "\\varphi": .3,
        "\\phi": .2, "\\psi": .25, "\\xi": .2, "\\zeta": .25, "(": .2, ")": .2, "[": .15, "]": .15, "\\{": .2, "\\}": .2, "/": .1, ",": .18,
        "f": .15, "+": -.18, "\\times": -.2, "\\div": -.18, "\\pm": -.1, "<": -.2, ">": -.2, "\\le": -.1, "\\ge": -.1, "\\ne": -.15,
        "\\approx": -.25, "\\infty": -.2, "\\prime": -.75, "\\cdot": -.42, "\\sum": .35, "\\int": .55}
WIDTH = {"=": (.6, -.3), "-": (.6, -.45), "\\rightarrow": (1.1, -.4)}  # these have a width, and a height of their foot
AIRY = {*WIDTH, "+", "\\times", "\\div"}


def box(strokes):
    p = np.concatenate(strokes)
    return p.min(0), p.max(0)


def scaled(symbols):
    """{token: [strokes]} -> the same, each as high as it should be and at its place on the line"""
    out = {}
    for t, drawings in symbols.items():
        for st in drawings:
            low, high = box(st)
            wide, tall = np.maximum(high - low, 1e-3)
            if t in WIDTH:
                by, foot = WIDTH[t][0] / wide, WIDTH[t][1]
            else:
                foot = FOOT.get(t, 0)
                by = HEIGHT.get(t, (.65 if t in SMALL else 1) + foot) / tall
                if wide * by > 2.6:
                    continue
            out.setdefault(t, []).append([(p - [low[0], high[1]]) * by + [0, foot] for p in st])
    return out


def formula(r):
    """LaTeX, by a grammar"""
    pick = lambda *a: r.choice(a)
    number = lambda: str(pick(r.randint(0, 9), r.randint(0, 9), r.randint(10, 99), r.randint(10, 99), r.randint(100, 999), r.randint(1000, 9999)))
    decimal = lambda: number() + pick(".", ",", ".") + str(r.randint(0, 99))
    letter = lambda: r.choice("xxxxyyzabcnktuvmfhp")
    greek = lambda: "\\" + r.choice("alpha beta theta pi lambda mu sigma Delta epsilon".split()) + " "
    power = lambda: "^{" + pick("2", "2", "2", "3", "n", "-1", "4", letter(), number()) + "}"
    index = lambda: "_{" + r.choice("120ink12") + "}"
    sign = lambda: pick("", "", "-")

    def term(deep):
        q = r.random()
        if q < .30:
            return number()
        if q < .36:
            return decimal()
        if q < .48:
            return letter()
        if q < .60:
            return number() + letter()
        if q < .70:
            return pick("", number()) + letter() + power()
        if q < .76:
            return letter() + index()
        if q < .79:
            return greek()
        if q < .82:
            return number() + power()
        if q < .90 and deep < 2:
            return "\\frac{" + sign() + total(deep + 1, 2) + "}{" + total(deep + 1, 2) + "}"
        if q < .93 and deep < 2:
            return "\\sqrt{" + total(deep + 1, 2) + "}"
        if q < .96:
            return r.choice("fgfh") + pick("", "", "\\prime ") + "(" + pick(letter(), number(), letter() + "+h") + ")"
        return "(" + sign() + total(deep + 1, 2) + ")" + pick("", "", power())

    def total(deep=0, most=5):
        out = term(deep)
        for _ in range(r.choice([0, 1, 1, 2, 3, 4][:most + 1])):
            t = term(deep)
            out += pick("+", "-", "+", "-", "\\times ", "\\times ", "\\div ", "\\cdot ") + ("(" + r.choice("-+") + t + ")" if r.random() < .15 else t)
        return out
    relation = lambda: pick("=", "=", "=", "=", "<", ">", "\\le ", "\\ge ", "\\ne ", "\\approx ", "\\rightarrow ")
    q = r.random()
    if q < .08:
        return sign() + pick(number(), decimal(), letter(), number())
    if q < .14:
        return "=" + sign() + total(0, 2)
    if q < .22:
        return letter() + "=" + sign() + total(0, 3)
    if q < .26:
        return ",".join(number() for _ in range(r.randint(2, 5)))
    if q < .31:
        return number() + "".join("\\rightarrow " + pick("", "+", "-") + number() for _ in range(r.randint(1, 4)))
    if q < .36:
        return "(" + sign() + pick(number(), letter()) + "," + sign() + pick(number(), letter()) + ")"
    if q < .41:
        return number() + "".join(r.choice("+-") + number() for _ in range(r.randint(2, 6))) + pick("", "=", "=" + number())
    if q < .44:
        return "[" + sign() + total(0, 2) + "]"
    if q < .47:
        return "y=" + sign() + pick(number(), "m", "a", "") + "x" + r.choice("+-") + pick(number(), "b")
    if q < .55:
        return sign() + total()
    if q < .62:
        return sign() + total(0, 3) + "="
    return sign() + total(0, 4) + relation() + sign() + total(0, 3) + (relation() + sign() + total(0, 1) if r.random() < .15 else "")


def shaken(strokes, r):
    """The same drawing, a little turned, leaning and stretched"""
    a, lean = np.radians(r.uniform(-2.4, 2.4)), r.uniform(-.06, .06)
    m = np.array([[np.cos(a), -np.sin(a)], [np.sin(a), np.cos(a)]]) @ np.array([[np.exp(r.uniform(-.07, .07)), lean], [0, np.exp(r.uniform(-.06, .06))]])
    return [p @ m.T for p in strokes]


def lay(t, draw, r, gap):
    """Tokens -> (strokes, width), or None: a symbol nobody wrote"""
    x, out, i = 0., [], 0

    def inside(i):  # the row between t[i], which is {, and its }
        depth, j = 0, i
        while True:
            depth += (t[j] == "{") - (t[j] == "}")
            j += 1
            if not depth:
                return lay(t[i + 1:j - 1], draw, r, gap), j
    while i < len(t):
        k = t[i]
        if k == "\\frac":
            a, i = inside(i + 1)
            b, i = inside(i)
            if not a or not b:
                return None
            z = r.uniform(.6, 1) if r.random() < .6 else 1
            over, under, wa, wb = [p * z for p in a[0]], [p * z for p in b[0]], a[1] * z, b[1] * z
            wide, bar = max(wa, wb) + r.uniform(.1, .7), -.45
            over = [p + [x + (wide - wa) / 2, bar - r.uniform(.12, .4) - box(over)[1][1]] for p in over]
            under = [p + [x + (wide - wb) / 2, bar + r.uniform(.12, .4) - box(under)[0][1]] for p in under]
            slope = r.uniform(-.06, .06) * wide
            line = [np.array([[x, bar - slope], [x + wide / 2, bar + r.uniform(-.03, .03)], [x + wide, bar + slope]])]
            q = r.random()
            out += over + line + under if q < .85 else over + under + line if q < .94 else line + over + under
            x += wide + gap
        elif k == "\\sqrt":
            a, i = inside(i + 1)
            if not a:
                return None
            top, foot, w = box(a[0])[0][1] - r.uniform(.1, .3), box(a[0])[1][1], r.uniform(.45, .8)
            tall = foot - top
            hook = [np.array([[x, foot - .5 * tall], [x + .15 * w, foot - .55 * tall], [x + .45 * w, foot + .05], [x + w, top],
                              [x + w + a[1] + r.uniform(.05, .3), top + r.uniform(-.08, .08)]])]
            under = [p + [x + w + .08, 0] for p in a[0]]
            out += hook + under if r.random() < .9 else under + hook
            x += w + a[1] + .2 + gap
        elif k in ("^", "_"):
            a, i = inside(i + 1)
            if not a:
                return None
            z, y = r.uniform(.4, .7), -r.uniform(.55, .95) if k == "^" else r.uniform(.15, .45)
            x -= gap * .7
            out += [p * z + [x, y] for p in a[0]]
            x += a[1] * z + gap
        else:
            st = draw(k)
            if not st:
                return None
            st = shaken(st, r)
            low, high = box(st)
            out += [p + [x - low[0], r.gauss(0, .02)] for p in st]
            x += high[0] - low[0] + gap * r.uniform(.5, 1.5) * (1.3 if k in AIRY else 1)
            i += 1
    return (out, x) if out else None


def make(symbols, seed, many):
    """[(LaTeX, strokes)], from what scaled() gives"""
    r, out = random.Random(seed), []
    while len(out) < many:
        tex = clean(formula(r))
        hand, change = {}, r.random() < .35  # some people never write a symbol twice the same way

        def draw(t):
            if t not in symbols:
                return None
            if t not in hand or (change and r.random() < .5):
                hand[t] = r.choice(symbols[t])
            return hand[t]
        made = lay(data.tokenize(tex), draw, r, r.choice([.12, .2, .35, .55]))
        if made:
            tilt = np.array([[1, r.uniform(-.08, .05)], [r.uniform(-.2, .15), 1]])
            out.append((tex, [p @ tilt * 100 for p in made[0]]))
    return out
