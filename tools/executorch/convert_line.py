# convert_line.py - turn the reader of handwritten lines into an ExecuTorch program (.pte)
# for the XNNPACK backend, and prove it computes the same as the original.
#
#   python convert_line.py reader.pt reader.pte
#
# reader.pt: the weights core/models/reader.pt, or yours (tools/reader and tools/personal make them).
# reader.json: what PP-OCRv6 is made of, from PaddlePaddle on Hugging Face (Apache 2.0).
# Needs: torch, executorch, transformers.
#
# The network reads the picture of one line and gives, per step, the log-probability of every
# character of ALPHABET (0 is the CTC blank).
#
# Methods of a program (core/src/ml/line_et.cpp):
#   alphabet  int64 code points of characters 1..V-1
#   shape     int64: height, widest picture, grey columns to add on the right, margin above and
#             below and stretch (both in %)
#   forward   (1, 1, height, W) picture, 0 = paper, 1 = ink -> (steps, V); W is a multiple of 8
import json, os, sys

import torch
import torch.nn as nn
import torch.nn.functional as F

ALPHABET = [chr(c) for c in range(32, 127)] + list("àâäçéèêëîïôöùûüÿœæÀÂÇÉÈÊËÎÏÔÙÛÜŒ°«»€")
MAX_WIDTH = 2048
SHAPE = [48, MAX_WIDTH, 80, 0, 120]  # how to draw the line (docs/recognition.md)
CONFIG = os.path.join(os.path.dirname(os.path.abspath(__file__)), "reader.json")


class Reader(nn.Module):
    def __init__(s, weights=None):
        super().__init__()
        from transformers import AutoConfig, AutoModelForTextRecognition
        with open(CONFIG, encoding="utf-8") as f:
            config = json.load(f)
        config = AutoConfig.for_model(config.pop("model_type"), **config)
        net = AutoModelForTextRecognition.from_config(config, attn_implementation="eager")
        s.body, s.head = net.model, net.head.encoder
        s.out = nn.Linear(net.head.head.in_features, len(ALPHABET) + 1)
        s.float()
        if weights:
            state = torch.load(weights, map_location="cpu", weights_only=True)
            s.load_state_dict({k: v.float() if v.is_floating_point() else v for k, v in state.items()})
        s.eval()

    def logits(s, x):
        return s.out(s.head(s.body((1 - 2 * x).repeat(1, 3, 1, 1)).last_hidden_state).last_hidden_state)

    def forward(s, x):
        return torch.log_softmax(s.logits(x), -1).squeeze(0)


def check(name, a, b, limit):
    d = float((a.exp() - b.exp()).abs().max())
    print(f"  {name}: largest difference of a probability {d:.1e} (limit {limit:.0e})")
    if d >= limit or not torch.equal(a.argmax(1), b.argmax(1)):
        sys.exit("FAILED")


def main(weights, path):
    from executorch.backends.xnnpack.partition.xnnpack_partitioner import XnnpackPartitioner
    from executorch.exir import to_edge_transform_and_lower
    from executorch.runtime import Runtime
    from torch.export import Dim, export

    net = Reader(weights)
    wide = {3: 8 * Dim("eighths", min=4, max=MAX_WIDTH // 8)}
    program = export(net, (torch.zeros(1, 1, SHAPE[0], 512),), dynamic_shapes=(wide,))
    edge = to_edge_transform_and_lower({"forward": program}, partitioner=[XnnpackPartitioner()], constant_methods={
        "alphabet": torch.tensor([ord(c) for c in ALPHABET]), "shape": torch.tensor(SHAPE)})
    ops = [getattr(n.target, "__name__", str(n.target)) for n in edge.exported_program("forward").graph.nodes if n.op == "call_function"]
    outside = sorted({o for o in ops if "delegate" not in o and "getitem" not in o})
    print(f"  {sum('delegate' in o for o in ops)} XNNPACK calls; outside: {', '.join(outside) or 'nothing'}")
    with open(path, "wb") as f:
        f.write(edge.to_executorch().buffer)
    print(f"{path}: {os.path.getsize(path)} bytes")

    method = Runtime.get().load_program(path).load_method("forward")
    torch.manual_seed(1)
    for width in (64, 512, 1000):
        x = F.interpolate((torch.rand(1, 1, SHAPE[0] // 8, width // 8) > 0.7).float(), (SHAPE[0], width))
        with torch.no_grad():
            a = net(x)
        check(f"width {width}", a, method.execute([x])[0], 2e-3)


if __name__ == "__main__":
    main(*sys.argv[1:]) if len(sys.argv) == 3 else sys.exit("usage: convert_line.py WEIGHTS.pt OUT.pte")
