"""From PyTorch to the Kobo: trains the networks of the Playground and writes
their .pte files for ExecuTorch.

    pip install -r tools/executorch/requirements.txt
    python apps/playground/train.py digits [--data build/playground]
    python apps/playground/train.py sketch [--data build/playground]

It downloads what it learns from: MNIST for the digits, Quick, Draw! for the
drawings. MNIST is scans of paper, where few people write a 1 with a flag: alone,
it reads 87 % of the digits written with a pen on a tablet. So the digits of
tools/seqrec, which are strokes, are learnt with it. The names a network can answer are its labels.txt (English|French);
for the drawings, any of the 345 categories of Quick, Draw! can be added.

The network must learn from pictures made the way the Kobo makes them. So the
drawings, which come as strokes, are turned into pictures by the C code of the
app itself (recog_square in core/src/recog/picture.c).

To put a network of your own on the Kobo, see docs/playground.md.
"""
import argparse, ctypes, gzip, json, multiprocessing, os, subprocess, sys, time, urllib.request
import numpy as np
import torch
import torch.nn as nn
import torch.nn.functional as F

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
MNIST = "https://ossci-datasets.s3.amazonaws.com/mnist/"
QUICKDRAW = "https://storage.googleapis.com/quickdraw_dataset/full/simplified/"
SKETCH = 48            # pixels
PER_NAME = 4000        # drawings to learn from, for each name
BYTES = 4_000_000      # of each file, which are up to 100 MB


# ---- the networks ----

def digits_mlp():
    """The simplest one: every pixel to 64 numbers, then to 10."""
    return nn.Sequential(nn.Flatten(), nn.Linear(28 * 28, 64), nn.ReLU(), nn.Linear(64, 10))


def digits_cnn():
    """It looks for small shapes first, wherever they are."""
    return nn.Sequential(
        nn.Conv2d(1, 16, 3, padding=1), nn.ReLU(), nn.MaxPool2d(2),
        nn.Conv2d(16, 32, 3, padding=1), nn.ReLU(), nn.MaxPool2d(2),
        nn.Flatten(), nn.Linear(32 * 7 * 7, 64), nn.ReLU(), nn.Dropout(0.3), nn.Linear(64, 10))


def sketch_net(names):
    """The idea of MobileNet: each filter looks at one channel, then 1x1 filters mix them."""
    def conv(a, b, size, stride=1, groups=1):
        return [nn.Conv2d(a, b, size, stride, size // 2, groups=groups, bias=False), nn.BatchNorm2d(b), nn.ReLU()]
    layers, a = conv(1, 32, 3, 2), 32
    for b, stride in [(64, 1), (128, 2), (128, 1), (256, 2), (256, 1), (256, 1)]:
        layers += conv(a, a, 3, stride, a) + conv(a, b, 1)
        a = b
    return nn.Sequential(*layers, nn.AdaptiveAvgPool2d(1), nn.Flatten(), nn.Dropout(0.1), nn.Linear(a, names))


# ---- the data ----

def fetch(url, path, size=None):
    if not os.path.exists(path):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        ask = urllib.request.Request(url, headers={"Range": f"bytes=0-{size - 1}"} if size else {})
        with urllib.request.urlopen(ask) as r, open(path + ".part", "wb") as f:
            f.write(r.read())
        os.rename(path + ".part", path)
    return path


def labels(model):
    return [line.split("|")[0].strip() for line in open(os.path.join(HERE, "models", model, "labels.txt"), encoding="utf-8")]


def mnist(data, part):
    def read(name, skip):
        return np.frombuffer(gzip.open(fetch(MNIST + name, os.path.join(data, name))).read(), np.uint8, offset=skip)
    x = read(f"{part}-images-idx3-ubyte.gz", 16).reshape(-1, 28, 28)
    return torch.tensor(x), torch.tensor(read(f"{part}-labels-idx1-ubyte.gz", 8).astype(np.int64))


class Point(ctypes.Structure):
    _fields_ = [("x", ctypes.c_float), ("y", ctypes.c_float)]
class Stroke(ctypes.Structure):
    _fields_ = [("pts", ctypes.c_void_p), ("n", ctypes.c_int)]
class Square(ctypes.Structure):
    _fields_ = [("size", ctypes.c_int), ("margin", ctypes.c_float), ("pen", ctypes.c_float), ("by_mass", ctypes.c_bool)]


def painter(data, size, margin, pen, by_mass):
    """recog_square of the app: strokes (arrays of x, y) to a picture of bytes."""
    lib, core = os.path.join(data, "ink.so"), os.path.join(ROOT, "core", "src")
    if not os.path.exists(lib) or os.path.getmtime(lib) < os.path.getmtime(os.path.join(core, "recog", "picture.c")):
        subprocess.run(["cc", "-O2", "-shared", "-fPIC", "-std=c11", "-D_GNU_SOURCE", "-I" + core, "-o", lib,
                        *(os.path.join(core, f) for f in ("recog/picture.c", "util/util.c", "util/utf8.c")), "-lm"], check=True)
    c = ctypes.CDLL(os.path.abspath(lib))
    c.recog_square.restype = ctypes.POINTER(ctypes.c_float)
    how = Square(size, margin, pen, by_mass)

    def paint(strokes):
        arrays = [np.ascontiguousarray(s, np.float32) for s in strokes]
        ink = (Stroke * len(arrays))(*(Stroke(a.ctypes.data, len(a)) for a in arrays))
        p = c.recog_square(ink, len(arrays), ctypes.byref(how))
        out = (np.ctypeslib.as_array(p, (size, size)) * 255 + 0.5).astype(np.uint8)
        ctypes.CDLL(None).free(p)
        return out
    return paint


def pen_digits(data, part):
    sys.path.append(os.path.join(ROOT, "tools", "seqrec"))
    from data import load_letters
    bank, paint = load_letters()[part], painter(data, 28, 4, 2.5, True)
    found = [(paint(ink), d) for d in range(10) for ink in bank[str(d)]]
    return torch.tensor(np.stack([x for x, _ in found])), torch.tensor([d for _, d in found])


def drawings(job):
    """The pictures of one name. Turned and stretched a little: nobody draws twice the same."""
    data, name = job
    path = os.path.join(data, "quickdraw", name + ".npy")
    if not os.path.exists(path):
        raw = fetch(QUICKDRAW + urllib.request.quote(name) + ".ndjson", path[:-4] + ".ndjson", BYTES)
        paint, rng, out = painter(data, SKETCH, 2, 1.8, False), np.random.default_rng(len(name)), []
        for line in open(raw, encoding="utf-8", errors="ignore"):
            if not line.endswith("\n") or len(out) == PER_NAME + 200:
                break
            d = json.loads(line)
            if d["recognized"]:
                t, a, b = rng.normal(0, 0.08), rng.uniform(0.85, 1.15), rng.normal(0, 0.05)
                m = np.array([[np.cos(t) * a, -np.sin(t)], [np.sin(t) + b, np.cos(t)]], np.float32)
                out.append(paint([np.array(s, np.float32).T @ m.T for s in d["drawing"]]))
        np.save(path, np.stack(out))
        os.remove(raw)
    return np.load(path)


def quickdraw(data, names):
    painter(data, SKETCH, 2, 1.8, False)  # builds the library once
    with multiprocessing.Pool() as pool:
        found = pool.map(drawings, [(data, n) for n in names], chunksize=1)
    def part(cut):
        return torch.tensor(np.concatenate([f[cut] for f in found])), torch.cat([torch.full((len(f[cut]),), i) for i, f in enumerate(found)])
    return part(slice(200, None)), part(slice(0, 200))  # 200 of each to test, never learnt from


# ---- learning ----

def shake(x):
    """Another writer: the picture a little turned, moved, larger or smaller."""
    n = len(x)
    t, z, d = torch.randn(n) * 0.12, 1 + torch.randn(n) * 0.08, torch.randn(n, 2) * 0.06
    m = torch.stack([torch.stack([torch.cos(t) * z, -torch.sin(t) * z, d[:, 0]], 1), torch.stack([torch.sin(t) * z, torch.cos(t) * z, d[:, 1]], 1)], 1)
    return F.grid_sample(x, F.affine_grid(m, x.shape, align_corners=False), align_corners=False)


def score(net, x, y):
    net.eval()
    with torch.no_grad(), torch.autocast("cpu", torch.bfloat16):
        p = torch.cat([net(b.float()[:, None] / 255) for b in x.split(1024)]).float()
    top = p.topk(5, 1).indices
    return (top[:, 0] == y).float().mean().item(), (top == y[:, None]).any(1).float().mean().item()


def learn(net, train, test, epochs, batch, rate):
    (x, y), start = train, time.time()
    said = start
    opt = torch.optim.AdamW(net.parameters(), rate, weight_decay=0.01)
    plan = torch.optim.lr_scheduler.OneCycleLR(opt, rate, epochs * (len(x) // batch))
    for epoch in range(epochs):
        net.train()
        for i in torch.randperm(len(x)).split(batch)[:len(x) // batch]:
            opt.zero_grad()
            with torch.autocast("cpu", torch.bfloat16):
                loss = F.cross_entropy(net(shake(x[i].float()[:, None] / 255)).float(), y[i], label_smoothing=0.05)
            loss.backward()
            opt.step()
            plan.step()
            if time.time() - said > 30:
                said = time.time()
                print(f"  {plan.last_epoch / plan.total_steps:.0%} done, loss {loss.item():.2f}, {said - start:.0f} s", flush=True)
        print(f"  epoch {epoch + 1}: {score(net, *test)[0]:.1%} right, {time.time() - start:.0f} s", flush=True)
    return net.eval()


# ---- to ExecuTorch ----

def export(net, example, name, test, calibrate=None):
    """Writes models/NAME/model.pte. With pictures to calibrate on, its numbers become bytes: four times smaller."""
    from executorch.backends.xnnpack.partition.xnnpack_partitioner import XnnpackPartitioner
    from executorch.exir import to_edge_transform_and_lower
    from executorch.runtime import Runtime
    net = nn.Sequential(net, nn.Softmax(1)).eval()  # the Kobo gets probabilities
    program = torch.export.export(net, (example,))
    if calibrate is not None:
        from executorch.backends.xnnpack.quantizer.xnnpack_quantizer import XNNPACKQuantizer, get_symmetric_quantization_config
        from torchao.quantization.pt2e.quantize_pt2e import convert_pt2e, prepare_pt2e
        watched = prepare_pt2e(program.module(), XNNPACKQuantizer().set_global(get_symmetric_quantization_config(is_per_channel=True)))
        for one in calibrate:
            watched(one[None])
        program = torch.export.export(convert_pt2e(watched), (example,))
    edge = to_edge_transform_and_lower(program, partitioner=[XnnpackPartitioner()])
    left = [str(n.target) for n in edge.exported_program().graph.nodes if n.op == "call_function" and "delegate" not in str(n.target) and "getitem" not in str(n.target)]
    path = os.path.join(HERE, "models", name, "model.pte")
    with open(path, "wb") as f:
        f.write(edge.to_executorch().buffer)
    # the runtime itself, on pictures it never saw
    run = Runtime.get().load_program(path).load_method("forward")
    x, y = test
    pick = torch.randperm(len(x), generator=torch.Generator().manual_seed(1))[:2000]
    right = sum(int(run.execute([x[i].float()[None, None] / 255])[0].argmax()) == int(y[i]) for i in pick)
    print(f"{name}: {os.path.getsize(path) / 1000:.0f} kB, {right / len(pick):.1%} right with ExecuTorch; outside XNNPACK: {left or 'nothing'}")


def main():
    ask = argparse.ArgumentParser()
    ask.add_argument("what", choices=["digits", "sketch"])
    ask.add_argument("--data", default=os.path.join(ROOT, "build", "playground"))
    ask.add_argument("--epochs", type=int)
    a = ask.parse_args()
    os.makedirs(a.data, exist_ok=True)
    torch.manual_seed(1)
    if a.what == "digits":
        scans, pen, test, example = mnist(a.data, "train"), pen_digits(a.data, "train"), pen_digits(a.data, "eval"), torch.zeros(1, 1, 28, 28)
        train = [torch.cat(two) for two in zip(scans, pen)]
        for name, net in ("digits-mlp", digits_mlp()), ("digits-cnn", digits_cnn()):
            net = learn(net, train, test, a.epochs or 8, 256, 3e-3)
            print("on MNIST: {:.1%}".format(score(net, *mnist(a.data, "t10k"))[0]))
            export(net, example, name, test)
    else:
        names = labels("sketch")
        train, test = quickdraw(a.data, names)
        net = learn(sketch_net(len(names)), train, test, a.epochs or 3, 512, 6e-3)
        torch.save(net.state_dict(), os.path.join(a.data, "sketch.pt"))
        print("the name is among the first five: {:.1%}".format(score(net, *test)[1]))
        example = torch.zeros(1, 1, SKETCH, SKETCH)
        export(net, example, "sketch", test)
        some = train[0][torch.randperm(len(train[0]))[:200]].float()[:, None] / 255
        export(net, example, "sketch-int8", test, some)


if __name__ == "__main__":
    main()
