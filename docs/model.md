# The model

How inkapp reads handwriting: what the networks are made of, what they learnt from, how to train them again, how good they are, and what we tried that failed.

Three networks do the work, all on the Kobo, offline:

- **`reader`** turns a line of French or English into text. It looks at a picture of the ink.
- **`pen`** reads the same line by following the movement of the pen. The two agree on the text.
- **`math`** turns a line of maths into LaTeX. It is the same kind of network as `pen`.

The code around them (order of strokes, decoding, fallbacks) is explained in [recognition.md](recognition.md), and how they run on the device in [executorch.md](executorch.md).

## The reader of text

### Architecture

It is [PP-OCRv6 small](https://huggingface.co/PaddlePaddle/PP-OCRv6_small_rec_safetensors) (PaddlePaddle, Apache 2.0), a network made for print, with its output cut from 18,710 characters to our 131 and trained further on handwriting.

| Step | What | Weights |
|---|---|---|
| Input | The strokes drawn again 48 pixels high, a fifth wider than written, always with the same pen. Any width up to 2,048 | |
| Backbone | PP-LCNetV4: a stem, then 4 stages of 3 × 3 separable convolutions, 96 to 384 channels. Height shrinks faster than width | 2.70 M |
| Neck | Down to 120 channels, and a 1 × 7 convolution along the line | 0.09 M |
| Attention | 2 transformer blocks, 120 wide | 0.23 M |
| Output | 131 characters and the CTC blank, one answer every 8 pixels | 0.02 M |

3.04 million numbers in all, 6 MB in half precision (`core/models/reader.pt`) and 12 MB as an ExecuTorch program.

Then comes plain C, with no network:

1. A beam search proposes up to 56 readings, 48 with word lists of 30,000 words per language and 8 without.
2. `pen` proposes its own, and both networks score all of them: 70% for `reader`, 30% for `pen`.
3. Two small tables of which one, two and three words follow each other, counted in 1.3 million sentences per language, choose the reading that makes sense.

### `pen`, the second opinion

The network of [the formula model](#the-formula-model), with letters instead of LaTeX. It sees what a picture hides: the order and the direction of the strokes, and what was written in one go. It learnt from 2.5 million lines, in two rounds of half an hour, made of the pen strokes of BRUSH, IAM-OnDB, UNIPEN and PluColl, 750 people in all: [tools/formulas](../tools/formulas/README.md#text).

### Data

625,000 lines, all made to look like the ink of the Kobo: thin, one width, drawn by the same C code as in the app.

| Set | Lines |
|---|---|
| BRUSH: pen strokes of 170 people, 19 of them kept for the tests | 74,000 |
| New lines built from the pieces those people wrote, mostly French, accents drawn by the script | 260,000 |
| IAM-OnDB: pen strokes on a whiteboard | 34,000 |
| VNOnDB: words written with a pen | 57,000 |
| RIMES, Belfort, CATMuS modern, IAM: scans, thinned | 131,000 |
| 233 handwriting fonts, thinned | 70,000 |

**There is no free set of French written with a pen on a screen.** That is why so many lines are built. [tools/reader](../tools/reader/README.md) has the links and the licence of each set.

### Training

CTC loss, AdamW, a cosine schedule, a running average of the weights. Pens get thicker or thinner, lines shift by a pixel or two, bits of ink go missing.

```sh
cd tools/reader
python3 make.py FOLDER                                    # the sets -> FOLDER/lines/*.pkl
python3 train.py FOLDER/lines reader.pt --size small --minutes 60
python3 ../executorch/convert_line.py reader.pt reader.pte
```

To fine-tune our weights instead of starting from PP-OCRv6, add `--init ../../core/models/reader.pt`. `train.py` is one file that also runs as a Kaggle notebook.

### Scores

```sh
python3 tools/bench/text.py FOLDER
```

reads 300 lines of IAM-OnDB in about a minute:

| 300 lines of IAM-OnDB | Characters wrong | Words wrong | Lines without any mistake |
|---|---|---|---|
| Before (v0.2.2), `reader` alone | 2.9% | 11.2% | 60% |
| `reader` and `pen` | **2.0%** | **8.5%** | **69%** |

 The top of the script says where to get them. It is the number to beat. Some writers may also be in the training lines.

The other tests, made with `reader` alone: lines by people who are in no training set, read by the app's own code. "Exact" means not one wrong character in the line.

| 200 lines of each, exact | Network and word lists | With the phrases |
|---|---|---|
| Short French sentences | 81% | **89%** |
| Short English sentences | 75% | **84%** |
| BRUSH: odd words and names | **60%** | 58% |
| IAM-OnDB | 54% | **61%** |

Those tests have wrong labels: in about a third of the "mistakes", the ink itself was badly assembled. So we drew 200 new short lines and read them by eye, without seeing the expected text or the network's answer. On the 186 legible ones: **97% in French, 96% in English**, with or without `pen`.

Two warnings:

- the short lines are made of pieces people really wrote, put together by a script. Real quick notes can be harder;
- the weights of the phrases were tuned on the lines of the table, but not on the 186.

## The formula model

### Architecture

| Step | What |
|---|---|
| Input | 4 numbers per point: the movement (dx, dy), "the pen just came down", and the height in the line |
| Convolutions | 64 then 128 channels, 3 wide; the second halves the length |
| LSTM | 3 layers, both directions, 256 units each |
| Output | 221 LaTeX tokens and the CTC blank |

4.1 million weights, one byte each: 4 MB (`core/models/math.seq`).

The beam search only follows LaTeX that is well formed. **`math.lm` tells it what formulas look like**: how likely each symbol is after the one, two or three before it, counted in 560,000 formulas. It settles what the pen leaves open, such as x or ×.

### Data

| Set | Formulas |
|---|---|
| [MathWriting](https://arxiv.org/abs/2404.10690) (Google), handwritten | 230,000 |
| MathWriting, synthetic | 396,000 |
| CROHME 2011 to 2013, less all that is in the 2014 and 2019 tests | 7,300 |
| Pieces of the formulas of CROHME: a fraction gives its top, its bottom, and so on | 95,000 |
| Sums and equations of school, set from single symbols people wrote | 180,000 |

### Training

Half an hour on one free GPU gives most of the score. Each formula is turned, slanted and stretched, and so is each of its strokes.

```sh
cd tools/formulas
python3 make.py mathwriting-2024 CROHME packed --without crohme2019/valid crohme2019/test
python3 train.py packed a.pt
python3 export.py packed a.pt
```

The published weights are the average of four such runs, the later ones started from the first: [tools/formulas](../tools/formulas/README.md).

### Scores

| Test | Before (v0.2.2) | Now |
|---|---|---|
| **CROHME 2019 test set, 1,199 formulas, exactly right** | 52.3% | **72.5%** |
| of which up to 5 symbols | 68% | 84% |
| 6 to 10 | 54% | 77% |
| 11 to 20 | 45% | 65% |
| 21 or more | 26% | 50% |
| MathWriting test set, 1,000 of its formulas | 38% | 53% |

```sh
python3 tools/bench/formulas.py crohme2019/test
```

gives the first five rows in about a minute. [benchmarks.md](benchmarks.md) puts them beside MyScript, Google and others.

Where the 20 points came from, on the CROHME 2019 test:

| Step | Exactly right |
|---|---|
| Before | 52.3% |
| `math.lm`, and function names found after a letter (`x\cos x`) | 59.1% |
| 256 units and 3 layers instead of 160 and 2, stronger distortions | 68% |
| Second round, with pieces of formulas and cleaner labels | 71% |
| School formulas, average of four runs | 72.5% |

## What we tried

| Try | What happened | Kept |
|---|---|---|
| Learning text from single letters joined by a script (`text.seq`) | 93% on its own kind of lines, **6% on lines people really wrote** | Only as the fallback without ExecuTorch |
| Two ready-made networks that vote | 43% of the short French lines, twice the time | No |
| One network fine-tuned on Kobo-like ink | 81% of the same lines | **Yes** |
| Tables of which words follow each other | 81% to 89% in French, 75% to 84% in English | **Yes** |
| Training five times longer | Within 4 points | No |
| PP-OCRv6 medium | 84%, 81%, 67% and 56% on the four tests with word lists, for 5 times the operations | No |
| A second network that follows the pen, combined with the first | A quarter fewer wrong characters on IAM-OnDB, nothing lost on the 186 clean lines | **Yes** |
| The same network at 160 units, for half the time | About half of that gain | No |
| Formulas: the same size as before (160 units, 2 layers), trained the new way | 61%, against 68% for the larger one | No |
| Formulas: reading each one three times, distorted, and voting | 0.4 points for three times the time | No |
| Fine-tuning on more people (UNIPEN, PluColl) | Worse on the clean lines: 89% and 90% | No |
| Large vision models | GLM-OCR, 1.1 billion weights, read 69% of 48 real lines without a mistake, but does not fit in the Kobo | No |

The lesson so far: **more hands and better language beat more hours.** [experiments.csv](../tools/seqrec/experiments.csv) logs the first text models.

## What to try next

Most promising first. Each can be done without a Kobo.

1. **An attention decoder for formulas.** The best published systems write LaTeX symbol by symbol and look back at the ink. 7 points separate us from MyScript. The budget is about half a second on two slow cores.
2. **A larger teacher.** Train a network too big for the Kobo, then have it teach ours.
3. **Int8 weights in ExecuTorch.** The programs hold 32-bit weights. Smaller files are certain, and speed is to be measured.
4. **Real French pen strokes.** Any free set, even small, would first tell us how good the model really is.

A change is worth keeping when it wins on lines by people the model never saw, and still reads in about a second. Say in the pull request what you measured, on which lines, and what got worse.

## Privacy

Everything here was trained on public data. No page written on anybody's Kobo is in this repository or in the published weights.

## Licence

The weights are **CC BY-NC-SA 4.0**: use them, change them, share them, but **not commercially**. BRUSH forbids commercial use of models trained on it, and CROHME and MathWriting are CC BY-NC-SA. All sources: [LICENSES.md](../core/models/LICENSES.md).
