# The Playground

The scratch paper of Math Lab, with a network looking at it. Write or draw, lift the pen, and see what the network sees, what it answers, how sure it is and how long it took. Tap another name at the top, and another network looks at the same page.

It is there to try things: compare two networks on the same drawing, find what fools them, and **bring your own** from PyTorch without writing any C.

<p align="center">
  <img src="screenshots/playground.png" width="30%" alt="The Playground: a drawing, the picture the network gets, and its five best guesses"><br>
  <sub>In the emulator: the time is not that of a Kobo.</sub>
</p>

## What comes with it

| Name | What it is | Runs with |
|---|---|---|
| Paper | No network. The five pens, the eraser, pages, and the lasso, which moves, resizes and turns ink into a formula or text | |
| Formula | The recogniser of Math Lab ([recognition.md](recognition.md)), on the whole page | ExecuTorch or plain C |
| Text | The readers of French and English. They take seconds, so they wait for **Read** | the same |
| Digits, simplest | Every pixel to 64 numbers, then to the ten digits | ExecuTorch |
| Digits, CNN | Two layers of small filters, then the same | ExecuTorch |
| Drawings | 137 things to draw, with the layers of a MobileNet | ExecuTorch |
| Drawings, small | The same network, its numbers rounded to one byte each | ExecuTorch |

Formula and Text use the package `handwriting`. The four others come with the Playground:

| Name | File | It sees | It knows | Right |
|---|---|---|---|---|
| Digits, simplest | 207 kB | 28 × 28 pixels | 10 digits | 96.9 % |
| Digits, CNN | 428 kB | 28 × 28 | 10 digits | 98.7 % |
| Drawings | 956 kB | 48 × 48 | 137 names | 86.2 % |
| Drawings, small | 280 kB | 48 × 48 | 137 names | 86.0 % |

"Right" is measured with ExecuTorch itself on 2,000 pictures it never learnt from: digits written with a pen by other people, and drawings of Quick, Draw!. For the drawings, the right name is among the first five 98 times out of 100. The times on the Kobo are **not measured yet** (item 36 in [device-test-backlog.md](device-test-backlog.md)); the app shows them.

Your pages are kept in `.adds/inkapp/playground/data/`, and [Sync](sync.md) sends them to your private repository with the rest, if you have set it up.

## Bring your own network

Any network that looks at one picture and scores a list of names will do. Make a folder:

| File | What it holds |
|---|---|
| `model.pte` | The ExecuTorch program |
| `labels.txt` | The names it answers, one per line, in the order of its scores: `cat`, or `cat\|chat` for English and French |
| `model.txt` | How to show it the page (optional) |

and copy it to `.adds/inkapp/playground/mine/` on the Kobo drive. It is in the list the next time the Playground opens. No update touches `mine/`.

**1. Export it.** On your computer, with `pip install -r tools/executorch/requirements.txt`:

```python
import torch
from executorch.backends.xnnpack.partition.xnnpack_partitioner import XnnpackPartitioner
from executorch.exir import to_edge_transform_and_lower

program = torch.export.export(net.eval(), (torch.zeros(1, 1, 28, 28),))
edge = to_edge_transform_and_lower(program, partitioner=[XnnpackPartitioner()])
open("model.pte", "wb").write(edge.to_executorch().buffer)
```

The input is one picture of floats, `1 x 1 x size x size` or `1 x 3 x size x size`, with a size from 8 to 512. The output is one score per name; if they are not probabilities, the app does the softmax.

**2. Say how to draw for it.** A network only knows pictures like those it learnt from. `model.txt` has lines `key=value`:

| Key | Meaning | Default |
|---|---|---|
| `name`, `about` | What the app shows; `name-fr` and `about-fr` for French | the name of the folder |
| `margin` | Paper around the drawing, in pixels of the picture | 2 |
| `pen` | Width of the pen, in the same pixels | 2 |
| `centre` | `mass`: the middle of the ink in the middle, as in MNIST. Otherwise the middle of its box | box |
| `paper`, `ink` | The value of a white and of a black pixel | 0 and 1 |

A network that learnt black on white, normalised to −1…1, needs `paper=1` and `ink=-1`.

**3. Try it on your computer first**, with the real ExecuTorch, if you have built the Kobo package ([executorch.md](executorch.md)):

```bash
qemu-arm-static build/kobo/playground-sim --root my/folder --fonts core/assets/fonts --data /tmp/play --sim my-script.txt --shots /tmp/shots
```

`my/folder/mine/NAME/` holds the network, and [building.md](building.md) explains the script.

When something is wrong, the app says it in place of the scores, and `data/playground.log` says more: a file that is not a program, a number of names that is not the number of scores, an operator that does not exist.

### What works

These ran in the emulator, without a line of code: a MobileNet V2 on 224 × 224 RGB pictures (14 MB), a small vision transformer, and a network with group and layer normalisation. The Playground has all of ExecuTorch's portable operators. What XNNPACK takes is fast; the rest is slow but works. The list printed by this line should be empty, or short:

```python
print([n.target for n in edge.exported_program().graph.nodes if n.op == "call_function" and "delegate" not in str(n.target)])
```

### What does not

- Networks that give something other than a list of scores: pictures, boxes, text. The two readers of text have a bridge of their own ([executorch.md](executorch.md#limits-bluntly)).
- Photos and sounds: the only input is what you draw.
- Large networks. The Libra Colour has two slow cores and about 600 MB free: a few megabytes are comfortable, a hundred are not.

## From PyTorch to the Kobo, in one file

[`apps/playground/train.py`](../apps/playground/train.py) makes the four networks from nothing: it downloads the data, trains, exports, and tests the program with ExecuTorch. It is short, and meant to be copied.

```bash
python apps/playground/train.py digits
```

takes a few minutes, and

```bash
python apps/playground/train.py sketch
```

took 38 minutes on 4 cores, without a graphics card. It downloads 550 MB.

Two things in it matter more than the networks:

- **Learn from the pictures the Kobo makes.** The drawings of Quick, Draw! are strokes, like the pen's. The script draws them with the C code of the app itself, `recog_square`, so that the network sees the same thing on both sides.
- **Test on the pen.** MNIST is scans of paper. A network that is right on 99 % of it was right on 87 % of the digits written with a pen on a tablet: few Americans write a 1 with a flag. With the pen digits of `tools/seqrec` added, the same network reached 98.7 %.

To add a thing to draw, put its name in `apps/playground/models/sketch/labels.txt` (and the one of `sketch-int8`), from the [345 of Quick, Draw!](https://github.com/googlecreativelab/quickdraw-dataset/blob/master/categories.txt), and run it again.
