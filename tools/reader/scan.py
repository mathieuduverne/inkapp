"""Scans and fonts made to look like ink: thin lines of one width on clean paper."""
import functools
import random

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage
from skimage.morphology import skeletonize

HEIGHT, WORK = 48, 110


def clean(image, r, thin, paper=True):
    """A picture 48 high, 0 for paper and 255 for ink, cut to the ink as recog_picture does; None without ink."""
    wide = max(16, min(3000, round(image.width * WORK / image.height)))
    black, image = (np.asarray(image.convert("RGB")) == 0).all(2), image.convert("L")
    if paper and black[[0, -1]].mean() > 0.3:  # CATMuS: black around the line
        black = ndimage.binary_dilation(black, iterations=max(2, image.height // 45))
        grey = np.asarray(image).copy()
        grey[black] = np.median(grey[~black]) if (~black).any() else 255
        image = Image.fromarray(grey)
    a = 255 - np.asarray(image.resize((wide, WORK), Image.BILINEAR), np.float32)
    if paper:
        a = np.clip(a - ndimage.uniform_filter(ndimage.minimum_filter(a, 15), 25), 0, None)
        a = np.clip(a / max(np.percentile(a, 97), 20), 0, 1)
    else:
        a /= 255
    ink = keep_writing(a > 0.45)
    if ink is None:
        return None
    rows, cols = np.flatnonzero(ink.any(1)), np.flatnonzero(ink.any(0))
    cut = np.s_[rows[0]:rows[-1] + 1, cols[0]:cols[-1] + 1]
    a, ink = a[cut], ink[cut]
    if thin:
        middle = skeletonize(ink)
        if middle.sum() < 8:
            return None
        pen = 0.038 * len(ink) * r.uniform(0.8, 1.3)
        a = np.clip(pen / 2 + 0.6 - ndimage.distance_transform_edt(~np.pad(middle, 4)), 0, 1)
    else:
        a = np.pad(a * ndimage.binary_dilation(ink, iterations=2), 4)
    slant, zoom = r.gauss(0, 0.13), HEIGHT / a.shape[0]
    wide = a.shape[1] * zoom * 1.2 * np.exp(r.gauss(0, 0.13))  # the app draws lines a fifth wider
    size, fx = (int(min(1900, max(24, wide + abs(slant) * HEIGHT + 12))), HEIGHT), a.shape[1] / wide
    left = 6 + max(0, -slant * HEIGHT)
    return np.asarray(Image.fromarray((a * 255).astype(np.uint8)).transform(
        size, Image.AFFINE, (fx, fx * slant, -fx * left, 0, 1 / zoom, 0), Image.BICUBIC))


def keep_writing(ink):
    """Without the specks, nor the feet of the line above."""
    label, n = ndimage.label(ink, np.ones((3, 3)))
    if n == 0:
        return None
    size, boxes = np.bincount(label.ravel())[1:], ndimage.find_objects(label)
    big = np.median(np.sort(size)[-max(1, n // 2):])
    keep = [False]
    for s, (rows, _) in zip(size, boxes):
        cut = (rows.start == 0 or rows.stop == WORK) and rows.stop - rows.start < 0.22 * WORK
        keep.append(s > max(6, 0.03 * big) and not cut)
    ink = np.array(keep)[label]
    return ink if ink.sum() >= 30 else None


@functools.lru_cache(None)
def font(path):
    from fontTools.ttLib import TTFont
    return ImageFont.truetype(path, 80), frozenset(map(chr, TTFont(path, lazy=True).getBestCmap()))


def printed(text, path, r):
    """The text in a font, or None when it lacks a letter."""
    face, letters = font(path)
    if not set(text) <= letters:
        return None
    x0, y0, x1, y1 = face.getbbox(text)
    if x1 - x0 < 5:
        return None
    image = Image.new("L", (x1 - x0 + 40, y1 - y0 + 40), 255)
    ImageDraw.Draw(image).text((20 - x0, 20 - y0), text, font=face, fill=0)
    return clean(image, r, r.random() < 0.85, paper=False)
