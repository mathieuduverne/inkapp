#!/usr/bin/env python3
"""The files of the app from trained weights: core/models/math.seq and math.lm, or pen.seq.

    export.py FOLDER WEIGHTS.pt...      FOLDER: what make.py wrote
    export.py --text WEIGHTS.pt...

Several weights that started from the same ones: their average. Then ../bench/ gives the scores."""
import pathlib
import subprocess
import sys

import torch

HERE = pathlib.Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parent / "seqrec"), str(HERE.parent / "executorch")]
import model

if len(sys.argv) < 3:
    sys.exit(__doc__)
text, folder, out = sys.argv[1] == "--text", pathlib.Path(sys.argv[1]), HERE.parents[1] / "core/models"
all_ = [torch.load(p, map_location="cpu") for p in sys.argv[2:]]
weights = {k: sum(w[k].float() for w in all_) / len(all_) for k in all_[0]}
layers = sum(k.startswith("rnn.weight_ih") and not k.endswith("reverse") for k in weights)
if text:
    from convert_line import ALPHABET as vocab
else:
    vocab = (folder / "vocab.txt").read_text().split("\n")
net = model.Net(vocab, weights["out.weight"].shape[1] // 2, layers, chars=text, pen=text)
net.load_state_dict(weights)
model.save_seq(net.eval(), str(out / ("pen.seq" if text else "math.seq")))
if text:
    sys.exit()
subprocess.run([sys.executable, str(HERE.parent / "seqrec/formula_lm.py"), str(out / "math.seq"), str(out / "math.lm"), str(folder / "labels.txt")], check=True)
