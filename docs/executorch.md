# On-device ML: ExecuTorch on the Kobo Libra Colour

The core runs neural networks on the Kobo in one of two ways:

- **A plain C network.** It is always there and has no dependency.
- **ExecuTorch.** This is PyTorch's runtime for small devices, and it is optional.

Both run the same model and give the same answers. On the Libra Colour, ExecuTorch was **3.7 to 5.2 times faster** on real handwriting.

This page covers four topics:

- what ExecuTorch is;
- how it is built into the core;
- what was measured on the device;
- what is still missing for using it with a model of your own.

## What ExecuTorch is

ExecuTorch runs a PyTorch model without PyTorch or Python on the device. The work is split in two.

**Ahead of time, on a computer, in Python:**

1. `torch.export` captures the model as a graph with fixed tensor shapes.
2. `to_edge_transform_and_lower` turns it into ExecuTorch's operator set. It hands every part a backend can run to that backend; here the backend is **XNNPACK**, Google's optimised CPU kernels (NEON on ARM).
3. The result is one `.pte` file (a flatbuffer). It holds the graph, the weights and a memory plan worked out in advance.

**On the device, in C++:**

1. A small runtime loads the `.pte` and allocates the planned memory once.
2. For each run it executes the graph. XNNPACK runs most of the network as a few large fused calls. The few operators left over go to "portable" kernels compiled into the app.

The approach has four consequences:

- **Shapes are fixed at export.** A network that reads inputs of any length is cut in pieces of a fixed length, run one after the other.
- **You compile in only what you use.** With a *selective build*, the runtime contains just the operators the `.pte` needs. That keeps the binary at about 1.8 MB more than the C version.
- **Weights are packed at load.** XNNPACK repacks weights into its own layout when a method loads. The weight cache (`EXECUTORCH_XNNPACK_ENABLE_WEIGHT_CACHE`) stores weights shared by several methods once. Without it, memory reached 172 MB on the device; with it, 13 to 46 MB.
- **There is no GPU or NPU to use.** The Libra Colour's MT8113 has two Cortex-A53 cores, running 32-bit ARMv7 userspace. XNNPACK's NEON kernels and threads are the whole gain.

## How it is built into the core

```
core/models/math.seq ──convert_seq.py──▶ math.pte  (methods front, layer0, layer1…, out)
pytorch/executorch ──build-runtime.sh──▶ static libraries (Zig, musl, ARMv7, XNNPACK, selected operators, weight cache)
app + core ──make ML=executorch──▶ one static binary; the .pte files go beside the .seq models
```

**The model.** The networks that follow the pen (`core/src/recog/seq.c`) are two 1-D convolutions, a 3-layer bidirectional LSTM (256 units each way) and CTC decoding. Their int8 weights are in `core/models/{math,pen}.seq`, about 4 MB each. `tools/executorch/convert_seq.py` rebuilds the network in PyTorch from those weights and cuts it in pieces of 16 steps, 32 points of ink:

- `front` runs the convolutions, on the points of the piece and a few around it;
- `layer0`, `layer1`... each run both directions of an LSTM layer, and hand their states to the next piece. The LSTM is written as explicit steps, so XNNPACK takes it whole;
- `out` gives the scores.

So an ink of any length fits, with at most 31 points of padding, and the program stays small. Exporting one method per length, as before, took 12 minutes and all the memory of a computer with this network. The results are exact: a mask zeroes the points outside the ink, and the backward direction starts at the real end.

The converter stops unless three things all reproduce the golden output that `seq.c` is tested against: PyTorch, the pieces put end to end, and the ExecuTorch runtime.

**The runtime.** `tools/executorch/build-runtime.sh` builds ExecuTorch with the app's own toolchain: Zig, musl, static, ARMv7 with NEON. Three things were needed beyond the defaults:

- `executorch-musl-assert.patch`: ExecuTorch declares `__assert_fail` with glibc's signature, and musl rejects it.
- `zig-cc-wrapper.sh`: `zig cc` rejects XNNPACK's `-march=armv7-a` style flags, so the wrapper translates them into `-mcpu=` names.
- `core/src/ml/cpuinfo_musl.c`: cpuinfo, which XNNPACK uses to detect the CPU, reads the CPU features with `getauxval` only when built against glibc. Built against musl, it found no NEON, and XNNPACK refused to start (status 0x5). This file supplies the function with musl's `getauxval`. It was the last obstacle on the device.

**In the app.** `core/src/ml/` is the only C++ in the project. `seq_et.{h,cpp}`, the bridge of the recogniser, has a C interface (`seq_et_load`, `seq_et_run`, `seq_et_error`): it runs the pieces one after the other and returns log-probabilities. `seq.c` loads `<model>.pte` when one sits beside the `.seq` file. Decoding (best path, beam search with the word list) is the same C code for both backends.

The C network takes over when:

- the `.pte` is missing;
- a run fails (the log says why);
- `INKAPP_ML=c` is set.

The log names the backend of each model: `math.pte: ExecuTorch backend`.

## Measured on the Libra Colour

Firmware 4.46, Nickel running, with **the networks before December 2026**: 2 LSTM layers of 160 units, one method per length. Each figure is the second of two runs: the first one packs the weights.

| Ink | C network | ExecuTorch | Speed-up |
|---|---|---|---|
| 3 points | 7 ms | 26 ms | 0.3× |
| 64 points (math) | 120 ms | 34 ms | 3.5× |
| 250 points (math) | 426 ms | 113 ms | 3.8× |
| 512 points (math) | 870 ms | 236 ms | 3.7× |
| 512 points (text) | 1110 ms | 215 ms | 5.2× |

- **Same results:** the log-probabilities differ by at most 2.3e-5, and the decoded text is identical at every length.
- **The break-even point is about 17 points.** ExecuTorch has a fixed cost of about 25 ms per run. Below that length, the C network is faster.
- **Peak memory** was 45.8 MB with both models and all buckets loaded. The device has about 680 MB free with Nickel running.
- **Binary size:** the app grows from 0.7 MB to 2.5 MB (stripped). The two `.pte` files are 7.4 and 7.2 MB, because the weights are stored as fp32.

**The networks of today are larger** (4.1 million weights instead of 1.1). On one core of a computer, the new program takes 11 ms for 64 points and 90 ms for 512, against 3 and 49 ms for the old one. So expect about 0.1 s for a short formula and 0.5 s for a long one on the Kobo. This is an estimate: the app writes the real time in its log.

**Not measured yet:** the latency while writing in Math Lab with the ExecuTorch package installed. This is item 4 in [device-test-backlog.md](device-test-backlog.md). Until then, the default build stays the C network.

## Limits, bluntly

- **Three bridges, not every model.** `seq_et.cpp` runs the line models on strokes, `line_et.cpp` the reader of pictures, and `net_et.cpp` any network that takes one picture and scores a list of names. That last one is what the [Playground](playground.md) uses: such a network needs no code. Another kind of model needs its own bridge, of 80 to 150 lines.
- **Operators.** Math Lab contains the operators of the `.pte` files given to `build-runtime.sh`, and no others: a new reader may need the runtime built again. The Playground is linked with all of ExecuTorch's portable operators, for 2.7 MB more.
- **fp32 only.** The `.pte` files are about 4 times larger than with int8 weights. XNNPACK's int8 quantisation would shrink them. It has not been tried on the real weights, so its effect on accuracy and speed is unknown.
- **Shapes.** `convert_seq.py` exports pieces of a fixed length. `convert_line.py` exports a width that varies (`torch.export.Dim`), which XNNPACK accepts: no padding, same result as the original.
- **Cost.** ExecuTorch adds a C++ dependency and a 15-minute runtime build. CI keeps the result until a model or `tools/executorch/` changes.
- **One core, often.** The Kobo takes its second core offline when idle. Most measurements ran single-threaded. The second core comes online while the pen is moving, so recognition right after writing may be faster than the table shows.

## Building with ExecuTorch

You need:

- Python 3.12 with `executorch` 1.6.0 and torch 2.15 (from PyPI);
- a checkout of `pytorch/executorch` with its submodules (tested at `98f16d5`);
- cmake, ninja, PyYAML and the `ziglang` package.

`tools/executorch/build-all.sh OUT_DIR` does steps 1 to 3 in one go, downloads included, with the versions of `tools/executorch/requirements.txt`. The releases are built that way (`.github/actions/executorch`). Step by step:

1. Convert the models:

   ```bash
   mkdir -p build/pte
   ```

   ```bash
   python tools/executorch/convert_seq.py core/models/math.seq build/pte/math.pte
   ```

   ```bash
   python tools/executorch/convert_seq.py core/models/pen.seq build/pte/pen.pte
   ```

2. Convert the reader of text (optional; `pip install transformers`):

   ```bash
   python tools/executorch/convert_line.py core/models/reader.pt build/pte/reader.pte
   ```

   It ends by comparing the program with the original network.

3. Build the runtime (about 15 minutes on 4 cores), with every kind of program it must run:

   ```bash
   tools/executorch/build-runtime.sh ../executorch build/et build/pte/math.pte build/pte/reader.pte
   ```

4. Build the package:

   ```bash
   make package ML=executorch ET_BUILD=build/et ET_SRC=../executorch PTE_DIR=build/pte
   ```

The package `handwriting` holds `math.pte` and `pen.pte` beside the `.seq` files. To go back to the C network on the device, delete the two `.pte` files, or set `INKAPP_ML=c`.

## The reader of text: what it costs

The file is 12 MB. The network has the size of the first of the two that read before it, which took 0.2 to 0.3 s for a word and 0.6 to 0.8 s for a line of 500 pixels on the Libra Colour (`recognition: reader 0` in its logs); the second took nearly as long again, and is gone. **Not measured on the Kobo yet** with the new weights.

The app shows "Reading…" meanwhile, and writes the time in the log (`recognition: reader, 22 strokes, 528 pixels wide, … ms`).

## Checking a package

`tests/check_package.sh executorch` runs the packaged models under `qemu-arm-static`: both backends must compute the same scores and read the same text, and the reader of text must read a word drawn by the script. CI does it for every change. The program it uses, `tests/models_test.c`, also reads a file of lines and gives the time of each, on a computer or on the Kobo.
