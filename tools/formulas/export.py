#!/usr/bin/env python3
"""The files of the app, core/models/math.seq and math.lm, from trained weights.

    export.py FOLDER WEIGHTS.pt...      several weights that started from the same ones: their average

FOLDER: what make.py wrote. Then ../bench/formulas.py gives the score."""
import pathlib
import subprocess
import sys

import torch

HERE = pathlib.Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parent / "seqrec")]
import model

folder, out = pathlib.Path(sys.argv[1]), HERE.parents[1] / "core/models"
all_ = [torch.load(p, map_location="cpu") for p in sys.argv[2:]]
weights = {k: sum(w[k].float() for w in all_) / len(all_) for k in all_[0]}
layers = sum(k.startswith("rnn.weight_ih") and not k.endswith("reverse") for k in weights)
net = model.Net((folder / "vocab.txt").read_text().split("\n"), weights["out.weight"].shape[1] // 2, layers, chars=False)
net.load_state_dict(weights)
model.save_seq(net.eval(), str(out / "math.seq"))
subprocess.run([sys.executable, str(HERE.parent / "seqrec/formula_lm.py"), str(out / "math.seq"), str(out / "math.lm"), str(folder / "labels.txt")], check=True)
