"""The C code of the app (core/src/recog/) for Python, so that training and scoring see exactly what the Kobo sees:

  picture(strokes)          the picture the reader gets
  words(answer, KNOWN)      the text the app makes of its answer, with KNOWN = words_list(); given the strokes too, the
                            network that follows the pen (core/models/pen.seq) has its say, as on the Kobo
"""
import ctypes as C
import os
import pathlib
import subprocess
import sys

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent
BUILD = ROOT / "build" / "reader"
MODELS = ROOT / "core" / "models"
sys.path.insert(0, str(HERE.parent / "executorch"))
import convert_line

SHAPE = convert_line.SHAPE


def library():
    so = BUILD / f"reader-{os.getpid()}.so"
    BUILD.mkdir(parents=True, exist_ok=True)
    src = ROOT / "core" / "src"
    files = [p for d in ("recog", "util") for p in sorted((src / d).glob("*.c")) if p.name != "lines.c"]
    subprocess.run(["cc", "-O2", "-std=c11", "-D_GNU_SOURCE", "-shared", "-fPIC", "-o", so, HERE / "app.c", *files, "-lm"], check=True)
    lib = C.CDLL(str(so))
    so.unlink()
    lib.reader_picture.restype = lib.reader_words.restype = lib.lex_new.restype = lib.phrases_load.restype = lib.seq_load.restype = C.c_void_p
    lib.lex_add_file.argtypes = [C.c_void_p, C.c_char_p, C.c_float]
    lib.seq_load.argtypes = [C.c_char_p]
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


def words_list():
    """What the app knows of French and English: its word lists, and which words follow each other."""
    lx = LIB.lex_new()
    for l, boost in (("fr", 1.0), ("en", 0.0)):
        LIB.lex_add_file(lx, str(MODELS / f"lexicon-{l}.txt").encode(), boost)
    return lx, (C.c_void_p * 2)(*(LIB.phrases_load(str(MODELS / f"phrases-{l}.lm").encode(), l == "fr") for l in ("fr", "en")))


def pen(path=MODELS / "pen.seq"):
    return C.c_void_p(LIB.seq_load(str(path).encode()))


def words(answer, known, strokes=(), pen=None):
    """The text the app makes of the answers of the reader, with its word lists."""
    tok = (C.c_char_p * (len(convert_line.ALPHABET) + 1))(b"", *(c.encode() for c in convert_line.ALPHABET))
    lp = np.ascontiguousarray(answer, np.float32)
    xy, n = flat(strokes) if len(strokes) else (np.zeros((1, 2), "<f4"), np.zeros(1, np.int32))
    p = LIB.reader_words(tok, len(tok), address(lp), len(lp), pen, address(xy), address(n), len(n), C.c_void_p(known[0]), known[1])
    text = C.string_at(p).decode("utf-8", "replace")
    LIBC.free(p)
    return text
