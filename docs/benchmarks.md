# How inkapp compares with Kobo's handwriting recognition

Measured or collected on 31 December 2026, with the models of inkapp `904fcde`.

## Who makes Kobo's recogniser

Not Rakuten. Kobo notebooks use **MyScript Interactive Ink**, a commercial engine: [announced in 2021](https://www.newswire.com/news/myscript-interactive-ink-makes-the-new-rakuten-kobo-elipsa-ereader-a-21396469) for the Elipsa, and found as `libiink.so` in the Libra Colour's firmware. The engine to match is MyScript's.

Neither Kobo nor MyScript publishes an error rate or a recognition time for the Kobo. The figures below come from research competitions MyScript entered in 2018 and 2019. The engine in today's Kobo may score differently.

## Formulas: same test set, MyScript is ahead

CROHME 2019 test set: 1,199 handwritten formulas. "Exact" means the whole formula is right.

| System | Exact | Source |
|---|---|---|
| USTC-iFLYTEK (2019 winner) | 80.7% | [1] |
| Samsung R&D | 79.8% | [1] |
| **MyScript** (2019) | **79.2%** | [1] |
| MathType | 60.1% | [1] |
| **inkapp `math.seq`** (1.1 MB) | **52.3%** | measured here |
| TUAT | 40.0% | [1] |

inkapp by length: 68% up to 5 symbols, 54% for 6 to 10, 45% for 11 to 20, 26% beyond.

Our score compares normalised LaTeX with [our own script](../tools/bench/formulas.py), not the competition's official tool, so allow a small difference. MyScript, Samsung and MathType trained on extra private data. Most later systems run on much larger hardware than a Kobo; Sunia has since reported 88.2% on this set [2].

On Google's MathWriting test set, inkapp gets 36% exact (1,000 of its formulas, measured earlier). Published on the full set: Google's OCR API 53%, a 35M-parameter CTC Transformer 60%, PaLI 64%, PaLIGemma 69% [3].

## Text: close to published systems, but not the same test

No text score of MyScript on English or French was found, so **nobody can say today whether inkapp reads text better or worse than the Kobo**.

CER is the share of wrong characters, WER the share of wrong words. Lower is better.

| System | Test | CER | WER |
|---|---|---|---|
| Google, production (2019) | IAM-OnDB, official test, 3,859 lines | 2.5% | 6.5% |
| Google, trained on IAM-OnDB only | same | 4.0% | 10.6% |
| Graves et al. (2009) | same | 11.5% | 20.3% |
| **inkapp `reader`** (3.0M weights) | IAM-OnDB, 300 other lines | **2.9%** | **11.2%** |
| **inkapp `reader`** | 93 short French lines | **0.4%** | **1.6%** |
| **inkapp `reader`** | 93 short English lines | **0.5%** | **1.8%** |

Google and Graves rows: [4].

[`tools/bench/text.py`](../tools/bench/text.py) computes the IAM-OnDB row of inkapp.

Why the inkapp rows are not a ranking:

- the 300 lines are the end of a public 6,000-line extract, not the official test. Some of their writers may also be in our training lines;
- the word-model weights were tuned on 200 of the 300. The other 100 alone give 2.5% CER and 10.5% WER;
- the French and English short lines are assembled by a script from real pen strokes, so real quick notes can be harder.

MyScript's only published text scores found are in Vietnamese (VNOnDB lines, ICFHR 2018), on the secret test: 1.0% CER and 3.4% WER, against 10.3% and 27.0% for Google, which had not trained on that data [4]. inkapp does not read Vietnamese.

## Speed

| System | Machine | Time |
|---|---|---|
| MyScript on a Kobo | - | not published |
| Google ML Kit | "a typical mobile device" | about 100 ms per line, 20 MB model [5] |
| Google (2019) | Intel Xeon server | 23 ms per English item [4] |
| **inkapp formulas** | Libra Colour, ExecuTorch | **34 ms** (64 points) to **236 ms** (512 points) |
| **inkapp text** | Libra Colour, ExecuTorch | about **0.3 s** for a word, **0.6 to 0.8 s** for a 500-pixel line |

The formula times are in [executorch.md](executorch.md). The text times come from logs of an earlier network of the same size. The Libra Colour has two Cortex-A53 cores, far slower than a recent phone. MyScript's [Kobo case study](https://www.myscript.com/case-study/kobo/) quotes an 80% time reduction, but for closing a page, not for recognition.

## What would settle it

The same person writes the same 30 lines in Kobo's notebook and in the Playground, converts both, and counts wrong characters and seconds. It is the only fair test of the engine in the Kobo, and any Libra Colour owner can contribute one.

[Open an issue](https://github.com/mathieuduverne/inkapp/issues/new/choose) with your counts and what you wrote. Post pictures of the pages only if you are happy for everyone to see them.

## Sources

1. CROHME 2019 results, as reprinted in Table 6 of [arXiv 2410.18555](https://arxiv.org/pdf/2410.18555)
2. [arXiv 2508.19773](https://arxiv.org/pdf/2508.19773), Table 2
3. [MathWriting, arXiv 2404.10690](https://arxiv.org/pdf/2404.10690), Table 6
4. [Google, arXiv 1902.10525](https://arxiv.org/pdf/1902.10525), Tables 3, 7 and 9
5. [Google Developers blog, ML Kit](https://developers.googleblog.com/en/digital-ink-recognition-in-ml-kit)

CROHME 2019 ink: [Kaggle copy](https://www.kaggle.com/datasets/ntcuong2103/crohme2019). IAM-OnDB extract: the usual `strokes.npy` and `sentences.txt`.
