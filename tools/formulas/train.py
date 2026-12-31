#!/usr/bin/env python3
"""Trains a network that follows the pen on one GPU: math.seq on what make.py packed, or pen.seq on ../reader/pen.py's.

    train.py FOLDER OUT.pt [--text] [--minutes 24] [--init WEIGHTS.pt] [--lr 0.002]

FOLDER holds f_*.npz, and vocab.txt for formulas. Everything sits in the memory of the GPU: a T4 sees about 1.2 million formulas in 24
minutes. OUT.pt is a running average of the weights, in half precision; export.py makes the files of the app from it."""
import argparse
import math
import pathlib
import re
import time

import numpy as np
import torch
import torch.nn as nn

# How many times each set is seen in a round, until 80% of the time, and after
SETS = {"train": (.25, .15), "synthetic": (.12, .02), "crohme": (1.5, 3), "pieces": (.15, .2), "school": (.12, .1)}
LATE = .8
# Points a convolution sees; clipping as in ../seqrec/ink.py; the numbers in the files; how much to turn, lean, widen, heighten
FORMULA, TEXT = (3, 8, 4000, (8, .35, .25, .2)), (5, 20, 1500, (3, .15, .1, .1))
tokenize = lambda s: re.findall(r"\\[a-zA-Z]+|\\.|[^\s]", s)
steps = lambda points: (points - 1) // 2 + 1


class Net(nn.Module):
    """The names of the weights are those of ../seqrec/model.py."""

    def __init__(self, tokens, hidden, layers, drop, wide):
        super().__init__()
        self.c1 = nn.Conv1d(4, 64, wide, padding=wide // 2)
        self.c2 = nn.Conv1d(64, 128, wide, stride=2, padding=wide // 2)
        self.rnn = nn.LSTM(128, hidden, num_layers=layers, bidirectional=True, batch_first=True, dropout=drop)
        self.drop, self.out = nn.Dropout(drop), nn.Linear(2 * hidden, tokens + 1)

    def forward(self, x):
        h = torch.relu(self.c2(torch.relu(self.c1(x.transpose(1, 2))))).transpose(1, 2)
        return self.out(self.drop(self.rnn(h)[0]))


def load(folder, names, kind, vocab, dev, most=None):
    index = {t: i + 1 for i, t in enumerate(vocab)}
    cut = str.split if kind is TEXT else tokenize  # the labels of text are numbers already
    xy, pen, start, n, labels, source, base = [], [], [], [], [], [], 0
    for k, name in enumerate(names):
        z = np.load(f"{folder}/f_{name}.npz")
        points = z["n"]
        first = np.concatenate([[0], np.cumsum(points)[:-1]])
        xy.append(z["xy"])
        pen.append(np.unpackbits(z["pen"])[:len(z["xy"])])
        for i, tex in enumerate(str(z["label"]).split("\n")[:most]):
            y = [index.get(t) for t in cut(tex)]
            # CTC needs a step per token, and one more between two equal ones
            if y and None not in y and steps(points[i]) >= len(y) + sum(a == b for a, b in zip(y, y[1:])):
                start.append(base + first[i])
                n.append(points[i])
                labels.append(y)
                source.append(k)
        base += len(z["xy"])
    Y = np.zeros((len(labels), max(map(len, labels))), np.int64)
    for i, y in enumerate(labels):
        Y[i, :len(y)] = y
    on = lambda a, kind=None: torch.as_tensor(np.asarray(a), dtype=kind).to(dev)
    return dict(kind=kind, xy=on(np.concatenate(xy)), pen=on(np.concatenate(pen)), start=on(start, torch.long), n=on(n, torch.long), Y=on(Y),
                tokens=on([len(y) for y in labels], torch.long), source=np.array(source), points=np.array(n), labels=labels)


def batch(d, ids, change):
    dev, i = d["xy"].device, torch.as_tensor(ids, device=d["xy"].device)
    n, B = d["n"][i], len(ids)
    at = torch.arange(int(n.max()), device=dev)[None]
    real = at < n[:, None]
    from_ = (d["start"][i][:, None] + at).clamp(max=len(d["xy"]) - 1)
    _, clip, scale, (a, b, c, e) = d["kind"]
    f, pen = d["xy"][from_].float() / scale, d["pen"][from_].float()
    if change:
        any_ = lambda a: (torch.rand(B, 1, device=dev) * 2 - 1) * a
        # the whole formula: turned, leaning, stretched
        turn, lean, wide, tall = any_(math.radians(a)), any_(b), torch.exp(any_(c)), torch.exp(any_(e))
        cos, sin = torch.cos(turn), torch.sin(turn)
        x, y = wide * f[..., 0] + lean * f[..., 1], tall * f[..., 1]
        dx, dy, height = cos * x - sin * y, sin * x + cos * y, f[..., 2] * cos * tall
        # each stroke: a little bigger, smaller, turned or moved
        stroke = pen.cumsum(1).long()
        each = lambda much: (torch.randn(B, int(stroke.max()) + 1, device=dev) * much).gather(1, stroke)
        size, turn, jump = torch.exp(each(.08)), each(.06), (pen * (at > 0)) > 0
        dx, dy = torch.where(jump, dx + each(.05), size * (dx - turn * dy)), torch.where(jump, dy + each(.05), size * (dy + turn * dx))
        f = torch.stack([dx, dy, height], -1)
        f = f + torch.randn_like(f) * .012
        for _ in range(2):  # a short piece is hidden, every other time
            a, w = (torch.rand(B, 1, device=dev) * n[:, None]).long(), (torch.rand(B, 1, device=dev) * 6).long()
            f = f * ~((at >= a) & (at < a + w) & (torch.rand(B, 1, device=dev) < .5))[..., None]
    x = torch.stack([f[..., 0], f[..., 1], pen, f[..., 2]], -1).clamp(-clip, clip) * real[..., None]
    return x, d["Y"][i], steps(n), d["tokens"][i]


def batches(d, r, times, points):
    """A round: formulas of about the same length together, in a random order"""
    ids = []
    for k, w in enumerate(times):
        own = np.nonzero(d["source"] == k)[0]
        ids += [own] * int(w) + [r.choice(own, int(len(own) * (w % 1)), replace=False)]
    ids = np.concatenate(ids)
    ids = ids[np.argsort(d["points"][ids] * np.exp(r.uniform(-.06, .06, len(ids))))]
    long, out, a = d["points"][ids], [], 0
    while a < len(ids):
        b = min(len(ids), a + 512)
        while b > a + 1 and long[a:b].max() * (b - a) > points:
            b = a + max(1, int((b - a) * .9))
        out.append(ids[a:b])
        a = b
    r.shuffle(out)
    return out


@torch.no_grad()
def exact(net, d):
    """% of formulas exactly right, without beam search or language model"""
    net.eval()
    right, order = 0, np.argsort(d["points"])
    for a in range(0, len(order), 128):
        ids = order[a:a + 128]
        x, _, long, _ = batch(d, ids, False)
        best = net(x).argmax(-1).cpu().numpy()
        for row, i, t in zip(best, ids, long.tolist()):
            right += [int(k) for k, before in zip(row[:t], [-1, *row[:t]]) if k and k != before] == d["labels"][i]
    net.train()
    return 100 * right / len(order)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("folder")
    ap.add_argument("out")
    ap.add_argument("--minutes", type=float, default=24)
    ap.add_argument("--init", help="go on from these weights")
    ap.add_argument("--lr", type=float, default=2e-3)
    ap.add_argument("--hidden", type=int, default=256)
    ap.add_argument("--layers", type=int, default=3)
    ap.add_argument("--drop", type=float, default=.2)
    ap.add_argument("--points", type=int, default=60000, help="of a batch")
    ap.add_argument("--seed", type=int, default=0)
    ap.add_argument("--limit", type=int, help="so many formulas of each set, to try it")
    ap.add_argument("--text", action="store_true")
    a = ap.parse_args()
    dev = "cuda" if torch.cuda.is_available() else "cpu"
    torch.manual_seed(a.seed)
    r = np.random.default_rng(a.seed)
    if a.text:
        kind, sets = TEXT, {p.stem[2:]: (.12, .12) for p in sorted(pathlib.Path(a.folder).glob("f_lines-*.npz"))}
        vocab = [str(k) for k in range(1, 132)]
    else:
        kind, sets, vocab = FORMULA, SETS, open(f"{a.folder}/vocab.txt").read().split("\n")
    d = load(a.folder, sets, kind, vocab, dev, a.limit)
    valid, tune = load(a.folder, ["valid"], kind, vocab, dev, a.limit or 4000), load(a.folder, ["tune"], kind, vocab, dev, a.limit)
    net = Net(len(vocab), a.hidden, a.layers, a.drop, kind[0]).to(dev)
    if a.init:
        net.load_state_dict(torch.load(a.init, map_location=dev))
    names = ("BRUSH", "IAM-OnDB") if a.text else ("MathWriting", "CROHME 2014")
    average = {k: v.detach().clone() for k, v in net.state_dict().items()}
    print(len(d["labels"]), "formulas,", sum(p.numel() for p in net.parameters()), "weights", flush=True)
    opt, ctc = torch.optim.AdamW(net.parameters(), lr=a.lr, weight_decay=1e-2), nn.CTCLoss(zero_infinity=True)
    scaler = torch.amp.GradScaler(enabled=dev == "cuda")
    t0, done, step, losses, last = time.time(), 0, 0, [], 0
    while done < 1:
        for ids in batches(d, r, [w[done > LATE] for w in sets.values()], a.points):
            done = (time.time() - t0) / (60 * a.minutes)
            if done >= 1:
                break
            for g in opt.param_groups:
                g["lr"] = a.lr * min(done / .04 + .02, (1 + math.cos(math.pi * done)) / 2 + .002)
            x, y, long, tokens = batch(d, ids, True)
            with torch.autocast(dev, torch.float16, enabled=dev == "cuda"):
                z = net(x)
            loss = ctc(z.float().log_softmax(-1).transpose(0, 1), y, long, tokens)
            opt.zero_grad(set_to_none=True)
            scaler.scale(loss).backward()
            scaler.unscale_(opt)
            nn.utils.clip_grad_norm_(net.parameters(), 1.0)
            scaler.step(opt)
            scaler.update()
            step += 1
            losses.append(loss.detach())
            with torch.no_grad():
                for k, v in net.state_dict().items():
                    average[k].lerp_(v, 1 - min(.999, step / (step + 10)))
            if done > last + .1:
                last = done
                print(f"{100 * done:.0f}%, step {step}, loss {float(sum(losses)) / len(losses):.3f}, exact without help: "
                      f"{names[0]} {exact(net, valid):.1f}, {names[1]} {exact(net, tune):.1f}", flush=True)
                losses = []
    net.load_state_dict(average)
    print(f"the average: {names[0]} {exact(net, valid):.1f}, {names[1]} {exact(net, tune):.1f}, {step} steps")
    torch.save({k: v.half().cpu() for k, v in average.items()}, a.out)


if __name__ == "__main__":
    main()
