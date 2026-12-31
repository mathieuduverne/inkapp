# convert_seq.py - turn a .seq line model (core/models/*.seq, read by core/src/recog/seq.c)
# into an ExecuTorch program (.pte) for the XNNPACK backend, and prove it computes the same.
#
#   python convert_seq.py core/models/math.seq math.pte [STEPS]      (default 16)
#
# The network is cut in pieces of STEPS steps (2 points each), run one after the other, so an
# ink of any length fits and the program stays small. core/src/ml/seq_et.cpp drives them:
#   front (1, 2*STEPS+2*K-3, 4) features, (1, 1, 2*STEPS+K-2) mask -> (STEPS, c2), K = 3 or 5: points a convolution sees
#         both convolutions, for steps s.. of the network: points 2s-K+1.. ; the mask is 0 on
#         the points outside the ink, so both convolutions see what seq.c sees
#   layer<l> (STEPS, in) x, (STEPS, in) reversed x, then h and c of each direction (1, H)
#         -> (STEPS, H) forward, (STEPS, H) backward, and the four states for the next piece
#   out   (STEPS, 2H) -> (STEPS, V) log-probabilities
# The backward direction reads the steps from the real end, so padding changes nothing.
#
# Checks done here (the script stops if one fails):
#   1. weights: PyTorch (nn.LSTM) on the golden features gives the golden log-probabilities
#      (the reference that seq.c is tested against, tests/test_main.c: < 2e-3)
#   2. the pieces give what nn.LSTM gives, on the golden ink and on a long one
#   3. the ExecuTorch runtime on the .pte equals the golden log-probabilities, same greedy tokens
import struct, sys
import numpy as np
import torch, torch.nn as nn
import torch.nn.functional as F


def read_seq(path):
    b = open(path, "rb").read()
    assert b[:4] == b"MBSQ", "not a .seq model"
    ver, nfeat, H, L, c1, c2, V, flags = struct.unpack("<8I", b[4:36])
    assert ver == 1
    p, tok = 36, [""]
    for _ in range(1, V):
        n = b[p]; tok.append(b[p + 1:p + 1 + n].decode()); p += 1 + n

    def mat(rows, cols, bias):
        nonlocal p
        scale = np.frombuffer(b, "<f4", rows, p); p += 4 * rows
        q = np.frombuffer(b, "i1", rows * cols, p).reshape(rows, cols); p += rows * cols
        w = q.astype(np.float32) * scale[:, None]
        bv = None
        if bias:
            bv = np.frombuffer(b, "<f4", rows, p).copy(); p += 4 * rows
        return w, bv

    K = 5 if flags & 2 else 3
    m = dict(nfeat=nfeat, H=H, L=L, c1=c1, c2=c2, V=V, K=K, tok=tok)
    m["conv1"] = mat(c1, nfeat * K, True)
    m["conv2"] = mat(c2, c1 * K, True)
    m["lstm"] = []
    for l in range(L):
        inp = 2 * H if l else c2
        for d in range(2):
            wih, _ = mat(4 * H, inp, False)
            whh, bhh = mat(4 * H, H, True)
            m["lstm"].append((wih, whh, bhh))
    m["out"] = mat(V, 2 * H, True)
    assert p == len(b), "trailing bytes: unknown layout"
    return m


class Seq(nn.Module):
    """Reference network, same layers and math as seq.c."""
    def __init__(s, m):
        super().__init__()
        H, K = m["H"], m["K"]
        s.c1 = nn.Conv1d(m["nfeat"], m["c1"], K, padding=K // 2)
        s.c2 = nn.Conv1d(m["c1"], m["c2"], K, stride=2, padding=K // 2)
        s.lstm = nn.LSTM(m["c2"], H, m["L"], batch_first=True, bidirectional=True)
        s.out = nn.Linear(2 * H, m["V"])
        with torch.no_grad():
            for conv, (w, bv), cin in ((s.c1, m["conv1"], m["nfeat"]), (s.c2, m["conv2"], m["c1"])):
                # seq.c's window is [k][in]: W[o][k*in + i] = torch weight[o, i, k]
                conv.weight.copy_(torch.from_numpy(w.reshape(-1, K, cin).transpose(0, 2, 1).copy()))
                conv.bias.copy_(torch.from_numpy(bv))
            for l in range(m["L"]):
                for d, sfx in enumerate(("", "_reverse")):
                    wih, whh, bhh = m["lstm"][2 * l + d]
                    getattr(s.lstm, f"weight_ih_l{l}{sfx}").copy_(torch.from_numpy(wih))
                    getattr(s.lstm, f"weight_hh_l{l}{sfx}").copy_(torch.from_numpy(whh))
                    getattr(s.lstm, f"bias_ih_l{l}{sfx}").zero_()
                    getattr(s.lstm, f"bias_hh_l{l}{sfx}").copy_(torch.from_numpy(bhh))
            s.out.weight.copy_(torch.from_numpy(m["out"][0])); s.out.bias.copy_(torch.from_numpy(m["out"][1]))

    def forward(s, x):
        y = torch.relu(s.c1(x.transpose(1, 2))); y = torch.relu(s.c2(y)).transpose(1, 2)
        y, _ = s.lstm(y)
        return torch.log_softmax(s.out(y), -1)


class Front(nn.Module):
    def __init__(s, ref):
        super().__init__()
        K = ref.c1.kernel_size[0]
        s.c1, s.c2 = nn.Conv1d(ref.c1.in_channels, ref.c1.out_channels, K), nn.Conv1d(ref.c2.in_channels, ref.c2.out_channels, K, stride=2)
        s.c1.load_state_dict(ref.c1.state_dict()); s.c2.load_state_dict(ref.c2.state_dict())

    def forward(s, x, mask):
        y = torch.relu(s.c2(torch.relu(s.c1(x.transpose(1, 2))) * mask)).transpose(1, 2)
        return y.reshape(y.shape[1], y.shape[2])


class Layer(nn.Module):
    """One bidirectional LSTM layer, written as explicit steps (ops XNNPACK takes whole)."""
    def __init__(s, ref, l):
        super().__init__()
        s.H = ref.lstm.hidden_size
        s.w = nn.ParameterList(getattr(ref.lstm, f"weight_{k}_l{l}{d}") for d in ("", "_reverse") for k in ("ih", "hh"))
        s.b = nn.ParameterList(nn.Parameter(getattr(ref.lstm, f"bias_ih_l{l}{d}") + getattr(ref.lstm, f"bias_hh_l{l}{d}")) for d in ("", "_reverse"))

    def run(s, x, h, c, d):
        H, outs = s.H, []
        x = F.linear(x, s.w[2 * d], s.b[d])
        for t in range(x.shape[0]):
            g = x[t:t + 1] + F.linear(h, s.w[2 * d + 1])
            i = torch.sigmoid(g[:, 0:H]); f = torch.sigmoid(g[:, H:2 * H])
            gg = torch.tanh(g[:, 2 * H:3 * H]); o = torch.sigmoid(g[:, 3 * H:4 * H])
            c = f * c + i * gg; h = o * torch.tanh(c); outs.append(h)
        return torch.cat(outs, 0), h, c

    def forward(s, x, back, hf, cf, hb, cb):
        f, hf, cf = s.run(x, hf, cf, 0)
        b, hb, cb = s.run(back, hb, cb, 1)
        return f, b, hf, cf, hb, cb


class Out(nn.Module):
    def __init__(s, ref):
        super().__init__(); s.out = ref.out

    def forward(s, x):
        return torch.log_softmax(s.out(x), -1)


def drive(run, feat, H, layers, S, K):
    """What seq_et.cpp does: run(piece, inputs) -> outputs."""
    n = feat.shape[0]; t2 = (n - 1) // 2 + 1; pieces = (t2 + S - 1) // S
    x = torch.zeros(2 * S * pieces + 2 * K, feat.shape[1]); x[K - 1:K - 1 + n] = torch.from_numpy(feat)  # K - 1 empty points before the ink
    real = torch.zeros(1, 1, x.shape[0]); real[..., K - 1:K - 1 + n] = 1
    y = torch.cat([run("front", (x[None, 2 * S * p:2 * S * p + 2 * S + 2 * K - 3].contiguous(), real[..., 2 * S * p + K // 2:2 * S * p + K // 2 + 2 * S + K - 2].contiguous()))[0]
                   for p in range(pieces)])
    for l in range(layers):
        back = torch.zeros_like(y); back[:t2] = y[:t2].flip(0)
        state = [torch.zeros(1, H) for _ in range(4)]; f, b = torch.zeros(S * pieces, H), torch.zeros(S * pieces, H)
        for p in range(pieces):
            at = slice(S * p, S * p + S)
            r = run(f"layer{l}", (y[at].contiguous(), back[at].contiguous(), *state))
            f[at], b[at], state = r[0], r[1], r[2:]
        b[:t2] = b[:t2].flip(0)
        y = torch.cat([f, b], 1)
    return torch.cat([run("out", (y[S * p:S * p + S].contiguous(),))[0] for p in range(pieces)])[:t2].numpy()


def read_golden(path):
    b = open(path, "rb").read(); p = 0
    ns = struct.unpack_from("<i", b, p)[0]; p += 4
    for _ in range(ns):
        n = struct.unpack_from("<i", b, p)[0]; p += 4 + n * 8  # RPoint: x, y floats
    n, k = struct.unpack_from("<ii", b, p); p += 8
    feat = np.frombuffer(b, "<f4", n * k, p).reshape(n, k).copy(); p += 4 * n * k
    t, v = struct.unpack_from("<ii", b, p); p += 8
    lp = np.frombuffer(b, "<f4", t * v, p).reshape(t, v).copy()
    return feat, lp


def check(name, d, limit):
    print(f"  {name}: max difference {d:.2e} (limit {limit:.0e}) {'ok' if d < limit else 'FAILED'}")
    if d >= limit: sys.exit(1)


def main():
    src, dst = sys.argv[1], sys.argv[2]
    S = int(sys.argv[3]) if len(sys.argv) > 3 else 16
    m = read_seq(src); H, L = m["H"], m["L"]
    print(f"{src}: H={H} layers={L} conv {m['c1']}/{m['c2']} vocab {m['V']}")
    ref = Seq(m).eval()
    nets = {"front": Front(ref), **{f"layer{l}": Layer(ref, l) for l in range(L)}, "out": Out(ref)}
    feat, glp = read_golden(src + ".golden")
    n = feat.shape[0]
    print(f"golden: {n} points -> {glp.shape[0]} steps")
    in_torch = lambda name, a: (r if isinstance(r := nets[name](*a), tuple) else (r,))
    with torch.no_grad():
        r = ref(torch.from_numpy(feat)[None])[0].numpy()
        check("1. PyTorch vs golden", np.abs(r - glp).max(), 2e-3)
        long = np.concatenate([feat] * (6 * S // n + 1))
        for name, f in (("golden", feat), ("long", long), ("odd length", long[:2 * S + 1]), ("one point", feat[:1])):
            d = np.abs(drive(in_torch, f, H, L, S, m["K"]) - ref(torch.from_numpy(f)[None])[0].numpy()).max()
            check(f"2. in pieces vs nn.LSTM, {name} ({len(f)} points)", d, 1e-4)

    torch.set_grad_enabled(False)
    from torch.export import export
    from executorch.exir import to_edge_transform_and_lower
    from executorch.backends.xnnpack.partition.xnnpack_partitioner import XnnpackPartitioner
    state = [torch.zeros(1, H) for _ in range(4)]  # four tensors: the same one four times would become one input
    shapes = {"front": (torch.zeros(1, 2 * S + 2 * m["K"] - 3, m["nfeat"]), torch.ones(1, 1, 2 * S + m["K"] - 2)), "out": (torch.zeros(S, 2 * H),),
              **{f"layer{l}": (torch.zeros(S, 2 * H if l else m["c2"]), torch.zeros(S, 2 * H if l else m["c2"]), *state) for l in range(L)}}
    edge = to_edge_transform_and_lower({k: export(nets[k].eval(), shapes[k]) for k in nets}, partitioner=[XnnpackPartitioner()])
    for name in nets:
        ops = {}
        for node in edge.exported_program(name).graph_module.graph.nodes:
            if node.op == "call_function":
                k = getattr(node.target, "__name__", str(node.target))
                ops[k] = ops.get(k, 0) + 1
        calls = sum(v for k, v in ops.items() if "call_delegate" in k)
        print(f"  {name}: {calls} XNNPACK calls; outside: "
              + ", ".join(f"{k} x{v}" for k, v in ops.items() if "call_delegate" not in k and "getitem" not in k))
    prog = edge.to_executorch()
    open(dst, "wb").write(prog.buffer)
    print(f"{dst}: {len(prog.buffer)} bytes")

    from executorch.runtime import Runtime
    pr = Runtime.get().load_program(dst); methods = {k: pr.load_method(k) for k in nets}
    # the next run of a method writes over its answer: copy it
    on_et = lambda name, a: [v.clone() for v in methods[name].execute(list(a))]
    check("3. ExecuTorch runtime vs PyTorch, long", np.abs(drive(on_et, long, H, L, S, m["K"]) - drive(in_torch, long, H, L, S, m["K"])).max(), 2e-3)
    o = drive(on_et, feat, H, L, S, m["K"])
    check("3. ExecuTorch runtime vs golden", np.abs(o - glp).max(), 2e-3)
    same = (o.argmax(1) == glp.argmax(1)).all()
    print(f"  greedy tokens identical: {same}")
    if not same: sys.exit(1)


if __name__ == "__main__":
    main()
