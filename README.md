# inkapp: handwriting recognition that runs on a Kobo, and a core to build your own apps on it

**A 3-million-weight network reads French and English handwriting on a Kobo e-reader, offline, through [ExecuTorch](https://github.com/pytorch/executorch).** The weights, the architecture, the training code, the scores and the experiments that failed are all in this repository. Around it, a small C core turns the Kobo into something you can write apps for in an afternoon.

<p align="center">
  <img src="docs/screenshots/reader.png" width="38%" alt="The Reader example: x + 1 written with the pen, and read as text and as a formula">
  <img src="docs/screenshots/playground.png" width="38%" alt="The Playground: a drawing, the picture the network gets, and its five best guesses"><br>
  <sub>Left: the <a href="examples/reader/src/reader.c">Reader</a> example, one short C file. Right: the Playground, running a network exported from PyTorch. Both in the simulator.</sub>
</p>

**The goal:** an open recogniser as good as the closed one that comes with Kobo's notebooks. We are not there yet, and [the gap is measured](#how-good-is-it). Closing it is the most useful thing you can help with.

| I want to | Go to |
|---|---|
| Understand, train or beat the model | [The model](#the-model), [docs/model.md](docs/model.md) |
| Run my own PyTorch network on a Kobo | [ExecuTorch on a Kobo](#executorch-on-a-kobo) |
| Write an app | [Your app in five minutes](#your-app-in-five-minutes), [docs/your-app.md](docs/your-app.md) |
| Install it on my Kobo | [Install](#install) |

You need no Kobo to start: everything runs in a simulator in your browser.

## The model

| | Text (`reader`) | Formulas (`math`) |
|---|---|---|
| Reads | a line of French or English | a line of maths, written as LaTeX |
| Looks at | a picture of the ink, 48 pixels high | the movement of the pen, 4 numbers per point |
| Network | convolutions, then 2 attention blocks ([PP-OCRv6 small](https://huggingface.co/PaddlePaddle/PP-OCRv6_small_rec_safetensors), fine-tuned) | 2 convolutions, 2 bidirectional LSTM layers, trained from scratch |
| Weights | 3.0 million | 1.1 million |
| Learnt from | 625,000 lines that look like Kobo ink | 626,000 formulas (MathWriting), then CROHME |
| Then | word lists, and which words follow each other | a beam search that only writes valid LaTeX |
| On the Libra Colour | about 0.3 s for a word, 0.6 to 0.8 s for a line of 500 pixels | 34 ms (64 points) to 236 ms (512 points) |
| Training | about an hour on a GPU | about 3 hours on 4 CPU cores |

```mermaid
flowchart LR
  pen[Pen strokes] --> draw[Drawn as a picture<br>48 px high]
  draw --> cnn[Convolutions<br>2.7 M weights]
  cnn --> att[2 attention blocks<br>0.3 M weights]
  att --> ctc[131 characters + blank<br>one answer per 8 px]
  ctc --> beam[Beam search<br>word lists]
  beam --> lm[Which words follow<br>each other, FR and EN]
  lm --> text[Text]
```

**[docs/model.md](docs/model.md)** has the whole story: each layer, the data and its licences, how to train it again, and what we tried that did not work.

### How good is it?

Kobo's own recogniser is made by MyScript. On formulas there is a public test that both have taken:

| CROHME 2019, 1,199 handwritten formulas | Exactly right |
|---|---|
| Best system of the 2019 competition | 80.7% |
| **MyScript**, 2019 | **79.2%** |
| MathType, 2019 | 60.1% |
| **inkapp**, a 1.1 MB file | **52.3%** |

**MyScript is clearly ahead.** The score is ours, computed by [`tools/bench/formulas.py`](tools/bench/formulas.py), not by the official tool. MyScript's is from the 2019 competition, not from a Kobo.

For text, inkapp makes these mistakes on writers it has mostly never seen:

| Lines read by the network and the word models | Wrong characters | Lines without any mistake |
|---|---|---|
| Short French lines, assembled from real pen strokes | 0.4% | 97% |
| Short English lines, the same | 0.5% | 96% |
| Longer lines of real English (IAM-OnDB) | 2.9% of 300 lines | 61% of 200 lines |

We found no published French or English score for MyScript, and no recognition time for the Kobo, so **nobody can say yet which one reads text better**. The sources, the limits of each figure and more systems are in [docs/benchmarks.md](docs/benchmarks.md). If you own a Kobo with a stylus, you can [help settle it](docs/benchmarks.md#what-would-settle-it).

### Train it, change it, beat it

```bash
python3 tools/reader/make.py DATA                      # the data sets -> lines
python3 tools/reader/train.py DATA/lines reader.pt --size small     # one GPU
python3 tools/executorch/convert_line.py reader.pt reader.pte       # for the Kobo
```

[tools/reader](tools/reader/README.md) lists every data set. The older line models train from a fresh clone, on a laptop, in [one notebook](tools/seqrec/train.ipynb). [tools/personal](tools/personal/README.md) teaches the model your own hand.

## ExecuTorch on a Kobo

The Libra Colour has two Cortex-A53 cores in 32-bit mode, and no GPU or NPU to use. ExecuTorch runs on it through XNNPACK, linked into one static binary: nothing to install on the device. Measured on the Kobo, with the formula model and the first text model:

| Ink | Plain C | ExecuTorch | |
|---|---|---|---|
| 64 points | 120 ms | 34 ms | 3.5× |
| 250 points | 426 ms | 113 ms | 3.8× |
| 512 points, formulas | 870 ms | 236 ms | 3.7× |
| 512 points, text | 1110 ms | 215 ms | 5.2× |

Both give the same answers, and memory peaked at 46 MB. Getting there took three fixes (Zig with musl, `assert`, CPU detection), all explained in [docs/executorch.md](docs/executorch.md).

**Your own network needs no C.** If it looks at a picture and scores a list of names, export it, copy a folder to the Kobo, and the Playground runs it on what you draw: [docs/playground.md](docs/playground.md#bring-your-own-network).

## Your app in five minutes

You need git, `make` and a C compiler, on Linux.

```bash
git clone https://github.com/mathieuduverne/inkapp.git && cd inkapp
make new APP=notes FROM=reader
make play APP=notes
```

Open the address it prints. That is your app, on a Kobo's screen, in your browser, with the mouse as the pen. This is a complete one:

```c
#include "kit/kit.h"
#include <stdio.h>

static int g_taps;

static void draw(Kit *k)
{
	char label[32];
	int  top = kit_header(k, "Hello");
	snprintf(label, sizeof label, "Tapped %d times", g_taps);
	ui_button(&k->ui, 1, rect_make(100, top + 150, k->c->w - 200, 140), label, BTN_PRIMARY);
}

static void tap(Kit *k, int id) { g_taps++; }

int main(int argc, char **argv)
{
	return kit_run(argc, argv, &(KitApp) { .name = "hello", .draw = draw, .tap = tap });
}
```

Handwriting is as short: ask for `.paper = true`, then `kit_read_text(k)` or `kit_read_formula(k)` gives what was written.

The core does the hard parts of this device for you:

| | |
|---|---|
| **Screen** | Draw everything; only what changed is sent, with the right e-ink waveform, in colour too |
| **Pen and touch** | Pressure, eraser end, side button, palm rejection, page buttons |
| **Paper** | Kobo's five notebook pens, erasers, lasso, shapes, undo, pages, in any rectangle of your screen |
| **Recognition** | The models above, offline |
| **Text and maths** | TrueType text, and formulas typeset from LaTeX |
| **Beside Kobo's software** | No firmware change, no reboot. Sleep, USB and pop-ups are handled, and the Kobo gets its screen back when you quit |

**[docs/your-app.md](docs/your-app.md)** goes from the first line to an app in the store.

## An app store for the Kobo

inkapp puts a list of apps on the Kobo, and **Sync** installs, updates and removes them over Wi-Fi. An update that does not start is undone by itself.

**To publish yours**, open a pull request with its folder. Once merged, it is built from source here, and every Kobo with inkapp can install it. You can also [publish from your own fork](docs/your-app.md#your-own-store) and ask nobody.

These come from this repository. **They are all optional**: install one, all or none.

| App | |
|---|---|
| Playground | Draw or write, and watch the networks answer. Yours too |
| Math Lab | Maths from curves to neural networks, with exercises to drag and write on |
| Chess | Two players, or against a bot with six levels |

## Install

For a **Kobo Libra Colour** (firmware 4.46). Other recent Kobos may work, but none has been tested: [tell us](https://github.com/mathieuduverne/inkapp/issues/new?template=device-report.yml).

1. Install [NickelMenu](https://pgaskin.net/NickelMenu/), which adds buttons to the Kobo's menu.
2. Unzip `inkapp` from the [latest release](https://github.com/mathieuduverne/inkapp/releases/latest) on the Kobo's drive, and add its button: [docs/installing.md](docs/installing.md).
3. On the Kobo, open **Sync** and pick your apps. Add **Handwriting** for the models.

Everything is in English at first. French is in the Settings.

## Help wanted

| You like | You could |
|---|---|
| Machine learning | Beat a number of [docs/model.md](docs/model.md#what-to-try-next). Formulas have the most to gain |
| Data | Point us to handwriting with pen strokes in French: we found no free set |
| Embedded, compilers | Try int8 weights in ExecuTorch, for smaller and maybe faster models |
| C, or design | Write an app |
| Your Kobo | Try inkapp on another model, or compare it with Kobo's own notebook |

[CONTRIBUTING.md](CONTRIBUTING.md) goes from a clone to a pull request. Questions and ideas: [open an issue](https://github.com/mathieuduverne/inkapp/issues/new/choose).

## Documentation

| | |
|---|---|
| The model | [model.md](docs/model.md), [benchmarks.md](docs/benchmarks.md), [recognition.md](docs/recognition.md) (inside the engine), [executorch.md](docs/executorch.md), [playground.md](docs/playground.md) |
| Writing apps | [your-app.md](docs/your-app.md), [architecture.md](docs/architecture.md), [building.md](docs/building.md), [settings.md](docs/settings.md), [device.md](docs/device.md) (the Kobo as a machine) |
| Using it | [installing.md](docs/installing.md), [sync.md](docs/sync.md), [improve.md](docs/improve.md) (your own version, from remarks written on the Kobo) |
| Math Lab | [content-format.md](docs/content-format.md), [pedagogy.md](docs/pedagogy.md) |
| Testing | [debug.md](docs/debug.md), [tracing.md](docs/tracing.md), [device-test-backlog.md](docs/device-test-backlog.md) |

```
core/        the library: screen, ink, paper, recognition, ExecuTorch, the kit; models/ has the weights
examples/    two small apps to start from
apps/        the optional apps, the list and Sync
tools/       training (reader/, seqrec/, personal/), scoring (bench/), ExecuTorch build
tests/       unit tests and simulator scripts
```

## Licence

- **Code:** GPL-3.0-or-later, because it links [FBInk](https://github.com/NiLuJe/FBInk). An app built on the core is under the GPL too.
- **Model weights: CC BY-NC-SA 4.0. No commercial use.** Some of the handwriting they learnt from, BRUSH and CROHME among them, does not allow it. Details: [core/models/LICENSES.md](core/models/LICENSES.md).
- **Fonts and courses** keep their own: [fonts](core/assets/fonts/LICENSES.md), [Sésamath course](apps/math/content/courses/school-courses/LICENSE.md).

inkapp is an independent project. It is not affiliated with Rakuten Kobo or MyScript.
