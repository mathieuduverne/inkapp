"""Lines of pen strokes: real ones, and new sentences made of pieces somebody wrote (BRUSH)."""
import codecs
import collections
import io
import pathlib
import pickle
import random
import sys
import zipfile

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / "seqrec")]
import lines

ACCENTS = {**lines.ACC, "Â": ("A", "circ"), "Î": ("I", "circ"), "Ô": ("O", "circ"), "Ù": ("U", "grave"), "Û": ("U", "circ"),
           "ä": ("a", "trema"), "ö": ("o", "trema"), "Ë": ("E", "trema"), "Ï": ("I", "trema"), "Ü": ("U", "trema")}
SPELL = {"œ": "oe", "Œ": "OE", "æ": "ae", "Æ": "AE", "’": "'", "«": '"', "»": '"'}
BELOW = set("gjpqy,;Q()[]{}/|@$_fJ")  # characters that may go under the line
LONGEST = 6                           # letters of a piece


# ---- reading the sets: their pickles come from the internet, so nothing but numpy arrays is built ----------------

class Arrays(pickle.Unpickler):
    def find_class(self, module, name):
        core = np._core.multiarray
        known = {("numpy.core.multiarray", "_reconstruct"): core._reconstruct, ("numpy.core.multiarray", "scalar"): core.scalar,
                 ("numpy", "ndarray"): np.ndarray, ("numpy", "dtype"): np.dtype, ("_codecs", "encode"): codecs.encode}
        if (module, name) not in known:
            raise pickle.UnpicklingError(f"{module}.{name}")
        return known[module, name]


def unpickle(f):
    return Arrays(f, encoding="latin1").load()


def brush(path):
    """{writer: [(text, points, last of its stroke, index of its character)]}"""
    out = collections.defaultdict(list)
    with zipfile.ZipFile(path) as z:
        for name in z.namelist():
            part = name.split("/")
            if len(part) == 3 and part[0] == "BRUSH" and part[2].isdigit():
                text, points, character = unpickle(io.BytesIO(z.read(name)))
                if character.shape[1] >= len(text) and len(points) > 3:
                    out[int(part[1])].append((text, points[:, :2].astype(np.float32), points[:, 2] > 0.5, character.argmax(1)))
    return dict(out)


def ondb(strokes, sentences):
    """[(text, strokes)] of the usual strokes.npy and sentences.txt"""
    with open(strokes, "rb") as f:
        np.lib.format.read_magic(f)
        np.lib.format.read_array_header_1_0(f)
        drawn = unpickle(f)
    with open(sentences, encoding="utf-8") as f:
        texts = f.read().split("\n")
    return [(t.strip(), split((np.cumsum(s[:, 1:], 0) * [1, -1]).astype(np.float32), s[:, 0] > 0.5)) for s, t in zip(drawn, texts)]


def split(points, last, chosen=None):
    """Strokes, of all the points or of the chosen ones."""
    out, now, before = [], [], None
    for i in range(len(points)) if chosen is None else chosen:
        if now and i != before + 1:
            out.append(np.array(now))
            now = []
        now.append(points[i])
        before = i
        if last[i]:
            out.append(np.array(now))
            now = []
    return out + ([np.array(now)] if now else [])


# ---- new sentences in the hand of a writer -----------------------------------------------------------------------

class Writer:
    """Every piece of 1 to 6 letters this person wrote in one word, ready to be used again."""

    def __init__(self, samples):
        self.pieces, self.samples = collections.defaultdict(list), []
        gaps, spaces, heights = [], [], []
        for text, points, last, character in samples:
            at = [np.flatnonzero(character == i) for i in range(len(text))]
            feet = [points[a, 1].max() for c, a in zip(text, at) if c.isalnum() and c not in BELOW and len(a) > 1]
            if not feet:
                continue
            number = len(self.samples)
            self.samples.append((text, points - [0, np.median(feet)], last, at))
            heights += [np.ptp(points[a, 1]) for c, a in zip(text, at) if c in "acemnorsuvwxz" and len(a) > 2]
            for i, c in enumerate(text):
                for n in range(1, LONGEST + 1):
                    piece = text[i:i + n]
                    if len(piece) < n or " " in piece or any(len(a) == 0 for a in at[i:i + n]):
                        break
                    self.pieces[piece].append((number, i))
                right = lambda k: points[at[k], 0].max()
                left = lambda k: points[at[k], 0].min()
                if c != " " and i + 1 < len(text) and text[i + 1] != " " and len(at[i]) and len(at[i + 1]):
                    gaps.append(left(i + 1) - right(i))
                if c == " " and 0 < i < len(text) - 1 and len(at[i - 1]) and len(at[i + 1]):
                    spaces.append(left(i + 1) - right(i - 1))
        self.x = float(np.median(heights)) if heights else 20.0
        self.gap = float(np.median(gaps)) if gaps else 0.2 * self.x
        self.space = max(float(np.median(spaces)) if spaces else 0, 0.6 * self.x)

    def piece(self, letters, r):
        """(strokes, points of each letter, the pen went on after it, the pen came from the letter before)"""
        number, i = r.choice(self.pieces[letters])
        text, points, last, at = self.samples[number]
        end = i + len(letters)
        strokes = split(points, last, np.sort(np.concatenate(at[i:end])))
        after = end < len(text) and text[end] != " " and not last[at[end - 1][-1]]
        before = i > 0 and text[i - 1] != " " and not last[max(at[i][0] - 1, 0)]
        return strokes, [points[a] for a in at[i:end]], after, before

    def write(self, text, r, accents=0.95):
        """Strokes, or None when this person never wrote one of the letters."""
        text = "".join(SPELL.get(c, c) for c in text)
        base = "".join(ACCENTS.get(c, (c,))[0] for c in text)
        marks = [ACCENTS.get(c, (0, None))[1] for c in text]
        x, out, i, tied = 0.0, [], 0, False
        tight, wide, longest = r.uniform(0.5, 1.5), r.uniform(0.75, 1.7), r.choice([1, 2, 3, 6, 6])
        while i < len(base):
            if base[i] == " ":
                x += self.space * wide * r.uniform(0.8, 1.25)
                i, tied = i + 1, False
                continue
            n = next((n for n in range(min(longest, len(base) - i), 0, -1) if base[i:i + n] in self.pieces), 0)
            if not n:
                return None
            strokes, letters, after, before = self.piece(base[i:i + n], r)
            corner = np.concatenate(strokes)
            x -= self.gap * tight * 0.6 if tied and before else 0
            move = np.array([x - corner[:, 0].min(), r.gauss(0, 0.04) * self.x])
            strokes = [s + move for s in strokes]
            if tied and before and out and r.random() < 0.8:  # the pen stays down
                out[-1] = np.concatenate([out[-1], strokes.pop(0)])
            for letter, points, mark in zip(base[i:i + n], letters, marks[i:i + n]):
                if mark and r.random() < accents:
                    strokes = self.accent(strokes, letter, points + move, mark, r)
            out += strokes
            x += np.ptp(corner[:, 0]) + self.gap * tight * r.uniform(0.4, 1.6)
            i, tied = i + n, after
        return out

    def accent(self, strokes, letter, points, mark, r):
        left, right, top = points[:, 0].min(), points[:, 0].max(), points[:, 1].min()
        if letter == "i":  # without its dot
            small = 0.35 * self.x
            dot = lambda s: np.ptp(s, 0).max() < small and left - 2 <= s[0, 0] <= right + 2 and s[:, 1].max() < -0.8 * self.x
            strokes, top = [s for s in strokes if not dot(s)], max(top, -1.05 * self.x)
        middle = float(left + right) / 2 + r.gauss(0, 0.08) * self.x
        return strokes + lines.accent(mark, middle, 0.0 if mark == "cedil" else top, self.x * r.uniform(0.8, 1.3), r)


def shake(strokes, r):
    """The same writing on another day: slant, width, a line that climbs or bends, corners cut in a hurry."""
    p = np.concatenate(strokes)
    height, middle = max(np.ptp(p[:, 1]), 1), p.mean(0)
    a, slant, wide = np.radians(r.gauss(0, 1.6)), r.gauss(0, 0.16), np.exp(r.gauss(0, 0.16))
    turn = np.array([[np.cos(a), -np.sin(a)], [np.sin(a), np.cos(a)]]) @ np.array([[wide, slant], [0, 1]])
    phase, bend, wave = r.uniform(0, 6.3), r.uniform(0, 0.035) * height, r.uniform(1.5, 6) * height
    hurry, tremble, noise = r.random() < 0.35, r.uniform(0, 0.006) * height, np.random.default_rng(r.getrandbits(32))
    out = []
    for s in strokes:
        s = np.asarray(s, np.float64)
        if hurry and len(s) > 4:
            k = r.choice([3, 5])
            long = np.pad(s, ((k // 2, k // 2), (0, 0)), "edge")
            s = np.stack([np.convolve(long[:, j], np.ones(k) / k, "valid") for j in (0, 1)], 1)
        s = (s - middle) @ turn.T
        s[:, 1] += bend * np.sin(s[:, 0] / wave + phase)
        out.append((s + noise.normal(0, tremble, s.shape)).astype(np.float32))
    return out


# ---- what to write -----------------------------------------------------------------------------------------------

class Texts:
    """Words, parts of sentences and whole ones, as in quick notes. The first 2,000 sentences are for the tests."""

    def __init__(self, tatoeba, lexicons, test=False):
        import pyarrow.parquet as pq
        table = pq.read_table(tatoeba)
        self.sentences, self.words = {}, {}
        for lang, column in zip(("en", "fr"), table.column_names):
            all_ = sorted({s for s in table[column].to_pylist() if s and len(s) < 70})
            random.Random(5).shuffle(all_)
            self.sentences[lang] = all_[:2000] if test else all_[2000:]
            with open(pathlib.Path(lexicons) / f"lexicon-{lang}.txt", encoding="utf-8") as f:
                self.words[lang] = [w.split()[0] for w in f]

    def one(self, r, french=0.6):
        lang, how = "fr" if r.random() < french else "en", r.random()
        if how < 0.30:
            words = self.words[lang]
            text = " ".join(words[min(int(r.expovariate(1 / 3500)), len(words) - 1)] for _ in range(r.choice([1, 1, 1, 2, 2, 3])))
        else:
            text = r.choice(self.sentences[lang]).replace("\u202f", " ").replace("\xa0", " ").replace("’", "'")
            if how < 0.62:
                words, n = text.split(), r.choice([1, 2, 3, 3, 4, 5])
                at = r.randint(0, max(0, len(words) - n))
                text = " ".join(words[at:at + n])
        case = r.random()
        text = text.lower() if case < 0.25 else text.upper() if case < 0.33 else text[:1].upper() + text[1:] if case < 0.45 else text
        if r.random() < 0.35:
            text = text.rstrip(".!? ,;")
        if r.random() < 0.05:
            text += " " + r.choice([str(r.randint(0, 2030)), f"{r.randint(0, 23)}h{r.randint(0, 59):02d}", f"{r.randint(1, 31)}/{r.randint(1, 12)}",
                                    f"{r.randint(1, 99)},{r.randint(0, 99)}", f"{r.randint(2, 99)}%"])
        return text.strip()
