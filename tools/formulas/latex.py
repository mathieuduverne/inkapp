"""A CROHME label written as MathWriting writes its own: braces everywhere, no styles, _ before ^."""
import re

DROP = set(r"""\left \right \big \Big \bigg \Bigg \limits \mathrm \mbox \text \mathbf \mathit \, \; \: \! $ ~
\displaystyle \quad \operatorname \rm \hbox \mathop""".split()) | {"\\ "}
SAME = {"\\lt": "<", "\\gt": ">", "\\leq": "\\le", "\\geq": "\\ge", "\\neq": "\\ne", "\\to": "\\rightarrow", "\\lbrack": "[",
        "\\rbrack": "]", "\\vert": "|", "\\mid": "|", "\\dfrac": "\\frac", "\\tfrac": "\\frac", "\\parallel": "\\|",
        "\\bar": "\\overline", "\\ast": "*"}
NAMES = set("sin cos tan log lim ln exp max min cot sec csc arctan arcsin arccos sinh cosh tanh det dim gcd deg arg sup inf".split())
ONE = {"\\hat", "\\vec", "\\tilde", "\\dot", "\\overline", "\\underline", "\\mathbb"}


def join(tokens):
    return "".join(t + (" " if t[0] == "\\" and t[1:].isalpha() else "") for t in tokens).replace(" {", "{").strip()


def clean(tex):
    """ValueError if the label is damaged."""
    T, i = [], 0
    for t in re.findall(r"\\[a-zA-Z]+|\\.|\S", re.sub(r"\.\s*\.\s*\.", r"\\ldots ", tex.strip())):
        t = SAME.get(t, t)
        if t in ("\\ldots", "\\dots", "\\cdots"):
            T += "..."
        elif t[0] == "\\" and t[1:] in NAMES:
            T += t[1:]
        elif t not in DROP:
            T.append(t)

    def atom():
        nonlocal i
        if i >= len(T):
            raise ValueError(tex)
        t = T[i]
        i += 1
        if t == "{":
            r = row("}")
            i += 1
            return r
        if t == "\\frac":
            over = atom()
            return ["\\frac", "{", *over, "}", "{", *atom(), "}"]
        if t == "\\sqrt":
            degree = []
            if i < len(T) and T[i] == "[":
                i += 1
                degree = ["[", *row("]"), "]"]
                i += 1
            return ["\\sqrt", *degree, "{", *atom(), "}"]
        return [t, "{", *atom(), "}"] if t in ONE else [t]

    def row(end):
        nonlocal i
        out = []
        while i < len(T) and T[i] != end:
            if T[i] == "}":
                raise ValueError(tex)
            sup, sub, base = [], [], atom() if T[i] not in ("^", "_", "'") else []
            while i < len(T) and T[i] in ("^", "_", "'"):
                k = T[i]
                i += 1
                if k == "'":
                    sup.append("\\prime")
                elif k == "^":
                    sup += atom()
                else:
                    sub += atom()
            out += base + (["_", "{", *sub, "}"] if sub else []) + (["^", "{", *sup, "}"] if sup else [])
        if end and i >= len(T):
            raise ValueError(tex)
        return out
    return join(row(None))
