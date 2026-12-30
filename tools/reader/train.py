#!/usr/bin/env python3
"""Train PP-OCRv6 to read handwriting, on the lines of make.py.

  train.py LINES OUT.pt [--minutes 300] [--size medium|small] [--init WEIGHTS.pt] [--batch 192] [--rate 1.2e-3]

On a GPU if there is one (two are used), else on the processor. Scores the test lines every 20 minutes, as lines without
any mistake / characters read, with no word list. Alone in its folder it also runs as a Kaggle notebook.
"""
import argparse
import io
import math
import os
import pathlib
import pickle
import random
import time
import urllib.request

import numpy as np
import torch
import torch.nn as nn
import torch.nn.functional as F
import yaml
from PIL import Image
from transformers import AutoModelForTextRecognition

# tools/executorch/convert_line.py has the same, and the network under the same names
ALPHABET = [chr(c) for c in range(32, 127)] + list("àâäçéèêëîïôöùûüÿœæÀÂÇÉÈÊËÎÏÔÙÛÜŒ°«»€")
INDEX = {c: i + 1 for i, c in enumerate(ALPHABET)}
HEIGHT, END, GREY, STEP = 48, 80, 128, 8  # the picture, the grey after the line, columns for one answer
SHARE = dict(made=1, font=0.7, brush=1, ondb=1, iam=1, rimes=1, vn=0.5, belfort=0.35, catmus=0.8)  # of a set, in a round


class Net(nn.Module):
    def __init__(self, folder):
        super().__init__()
        net = AutoModelForTextRecognition.from_pretrained(folder, dtype=torch.float32, attn_implementation="eager")
        with open(folder / "inference.yml", encoding="utf-8") as f:
            known = [""] + [str(c) for c in yaml.safe_load(f)["PostProcess"]["character_dict"]] + [" "]
        at = {c: i for i, c in reversed(list(enumerate(known)))}
        old, self.body, self.head = net.head.head, net.model, net.head.encoder
        self.out = nn.Linear(old.in_features, len(ALPHABET) + 1)
        with torch.no_grad():  # of its 18,000 characters, ours
            for i, c in enumerate([""] + ALPHABET):
                j = at.get(c, 0) if c else 0
                if j or not c:
                    self.out.weight[i], self.out.bias[i] = old.weight[j], old.bias[j]
                else:
                    self.out.weight[i] *= 0.1
                    self.out.bias[i] = -4

    def forward(self, x):
        return self.out(self.head(self.body((1 - 2 * x).repeat(1, 3, 1, 1)).last_hidden_state).last_hidden_state)


def fetch(size):
    folder = pathlib.Path("/tmp") / f"ppocr-{size}"
    folder.mkdir(exist_ok=True)
    for name in ("config.json", "model.safetensors", "inference.yml"):
        if not (folder / name).exists():
            urllib.request.urlretrieve(f"https://huggingface.co/PaddlePaddle/PP-OCRv6_{size}_rec_safetensors/resolve/main/{name}", folder / name)
    return folder


class Store:
    """The pictures one after the other: as 600,000 objects, every process that loads batches would copy them."""

    def __init__(self, paths):
        self.bytes, self.sets, at = np.empty(sum(p.stat().st_size for p in paths), np.uint8), {}, 0
        for path in paths:
            with open(path, "rb") as f:
                for png, text, name in pickle.load(f):
                    self.bytes[at:at + len(png)] = np.frombuffer(png, np.uint8)
                    self.sets.setdefault(name, []).append((at, len(png), int.from_bytes(png[16:20], "big"), text))
                    at += len(png)

    def line(self, x):
        return self.bytes[x[0]:x[0] + x[1]].tobytes(), x[3]


class Batches(torch.utils.data.Dataset):
    def __init__(self, batches, line=lambda x: x):
        self.batches, self.line = batches, line

    def __len__(self):
        return len(self.batches)

    def __getitem__(self, i):
        lines = [self.line(x) for x in self.batches[i]]
        pictures = [np.asarray(Image.open(io.BytesIO(png))) for png, _ in lines]
        wide = [p.shape[1] + END for p in pictures]
        x = np.full((len(pictures), 1, HEIGHT, (max(wide) + 63) // 64 * 64), GREY, np.uint8)
        for row, p in zip(x, pictures):
            row[0, :, :p.shape[1]] = p
        return torch.from_numpy(x), torch.tensor([(w + STEP - 1) // STEP for w in wide]), [[INDEX[c] for c in t] for _, t in lines]


def one_round(sets, r, size, gpu):
    """Batches of lines about as long as each other."""
    lines = [x for name, all_ in sets.items() for x in r.sample(all_, int(len(all_) * SHARE.get(name, 1)))]
    lines.sort(key=lambda x: x[2] * r.uniform(0.88, 1.12))
    out, i = [], 0
    while i < len(lines):
        wide = lines[min(i + size // 2, len(lines) - 1)][2] + END
        n = max(8, min(size * 2, size * 480 // wide)) if gpu else size if wide < 560 else size // 2
        out.append(lines[i:i + n])
        i += n
    r.shuffle(out)
    return out


def augment(x, r):
    """Other pens, a line cut a little high or low, ink that is missing here and there."""
    x = x.float() / 255
    grey, how = x == GREY / 255, r.random()
    if how < 0.2:
        x = torch.where(grey, x, F.max_pool2d(x * ~grey, 3, 1, 1))
    elif how < 0.35:
        x = torch.where(grey, x, 0.6 * x + 0.4 * F.avg_pool2d(x, 3, 1, 1))
    elif how < 0.45:
        x = torch.where(grey, x, x ** r.uniform(0.6, 1.8))
    if r.random() < 0.3:
        x = torch.roll(x, r.randint(-2, 2), 2)
    if r.random() < 0.25:
        holes = torch.rand(x.shape[0], 1, 6, x.shape[3] // 8, device=x.device) < 0.02
        x = x * ~F.interpolate(holes.float(), x.shape[2:]).bool()
    return x


def edits(a, b):
    row = list(range(len(b) + 1))
    for i, c in enumerate(a, 1):
        new = [i]
        for j, d in enumerate(b, 1):
            new.append(min(new[-1] + 1, row[j] + 1, row[j - 1] + (c != d)))
        row = new
    return row[-1]


def read(answer):
    best = answer.argmax(-1).tolist()
    return "".join(ALPHABET[c - 1] for i, c in enumerate(best) if c and (i == 0 or best[i - 1] != c))


def run(net, x):
    gpu = x.device.type == "cuda"
    with torch.autocast(x.device.type, dtype=torch.float16 if gpu else torch.bfloat16):
        return net(x).float()


@torch.no_grad()
def score(net, tests, device):
    net.eval()
    out = []
    for name, lines in tests.items():
        got = []
        for x, n, _ in Batches([lines[i:i + 16] for i in range(0, len(lines), 16)]):
            got += [read(y[:k]) for y, k in zip(run(net, x.to(device) / 255).cpu(), n)]
        exact = sum(g == t for g, (_, t) in zip(got, lines)) / len(lines)
        wrong = sum(edits(t, g) for g, (_, t) in zip(got, lines)) / sum(len(t) for _, t in lines)
        out.append(f"{name} {100 * exact:.0f}%/{100 - 100 * wrong:.1f}")
    net.train()
    return " | ".join(out)


def main(a):
    torch.set_flush_denormal(True)  # else the processor crawls once values get tiny
    device, r, begin = "cuda" if torch.cuda.is_available() else "cpu", random.Random(1), time.time()
    with open(a.lines / "tests.pkl", "rb") as f:
        tests = pickle.load(f)
    store = Store([p for p in sorted(a.lines.glob("*.pkl")) if p.stem != "tests"])
    print({k: len(v) for k, v in store.sets.items()}, flush=True)

    net = Net(fetch(a.size))
    if a.init:
        net.load_state_dict(torch.load(a.init, map_location="cpu"))
    net.to(device)
    print("start", score(net, tests, device), flush=True)
    both = nn.DataParallel(net) if torch.cuda.device_count() > 1 else net
    kinds = [[p for p in net.parameters() if p.ndim > 1], [p for p in net.parameters() if p.ndim < 2]]
    adam = torch.optim.AdamW([dict(params=kinds[0], weight_decay=0.02), dict(params=kinds[1], weight_decay=0)], betas=(0.9, 0.98))
    scaler = torch.amp.GradScaler(enabled=device == "cuda")
    mean = {k: v.detach().clone() for k, v in net.state_dict().items()}  # the weights kept: a running mean

    def save():
        torch.save({k: v.cpu() for k, v in mean.items()}, f"{a.out}.new")
        os.replace(f"{a.out}.new", a.out)

    begin = said = time.time()
    step, losses, part = 0, [], 0
    while part < 1:
        for x, n, y in torch.utils.data.DataLoader(Batches(one_round(store.sets, r, a.batch, device == "cuda"), store.line), batch_size=None, num_workers=os.cpu_count()):
            part = (time.time() - begin) / 60 / a.minutes
            if part >= 1:
                break
            for group in adam.param_groups:
                group["lr"] = a.rate * min(1, (step + 1) / 1000) * (0.01 + 0.495 * (1 + math.cos(math.pi * part)))
            answer = torch.log_softmax(run(both, augment(x.to(device), r)), -1).transpose(0, 1)
            loss = F.ctc_loss(answer, torch.tensor([c for t in y for c in t], device=device), n.to(device),
                              torch.tensor([len(t) for t in y], device=device), zero_infinity=True)
            adam.zero_grad(set_to_none=True)
            scaler.scale(loss).backward()
            scaler.unscale_(adam)
            nn.utils.clip_grad_norm_(net.parameters(), 5.0)
            scaler.step(adam)
            scaler.update()
            step += 1
            losses.append(loss.item())
            keep = min(0.9995, (1 + step) / (10 + step))
            with torch.no_grad():
                for k, v in net.state_dict().items():
                    mean[k].lerp_(v, 1 - keep) if v.dtype.is_floating_point else mean[k].copy_(v)
            if time.time() - said > 1200:
                said, now = time.time(), {k: v.detach().clone() for k, v in net.state_dict().items()}
                net.load_state_dict(mean)
                print(f"{(said - begin) / 60:.0f} min, step {step}, loss {np.mean(losses[-500:]):.3f}:", score(net, tests, device), flush=True)
                net.load_state_dict(now)
                save()
    net.load_state_dict(mean)
    print("end", score(net, tests, device), flush=True)
    save()


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("lines", type=pathlib.Path)
    p.add_argument("out")
    p.add_argument("--minutes", type=float, default=300)
    p.add_argument("--size", default="medium")
    p.add_argument("--init")
    p.add_argument("--batch", type=int, default=192)
    p.add_argument("--rate", type=float, default=1.2e-3)
    main(p.parse_args())
