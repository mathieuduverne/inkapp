# How inkapp compares with Kobo's handwriting recognition

Measured or collected on 31 December 2026, with the models of handwriting v0.3.0.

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
| **inkapp `math.seq`** (4 MB) | **72.5%** | measured here |
| MathType | 60.1% | [1] |
| TUAT | 40.0% | [1] |

inkapp by length: 84% up to 5 symbols, 77% for 6 to 10, 65% for 11 to 20, 50% beyond. The version before, handwriting v0.2.2, had 52.3% in all.

Our score compares normalised LaTeX with [our own script](../tools/bench/formulas.py), not the competition's official tool, so allow a small difference. MyScript, Samsung and MathType trained on extra private data. Most later systems run on much larger hardware than a Kobo; Sunia has since reported 88.2% on this set [2].

On Google's MathWriting test set, inkapp gets 53% exact (1,000 of its formulas; 38% before). Published on the full set: Google's OCR API 53%, a 35M-parameter CTC Transformer 60%, PaLI 64%, PaLIGemma 69% [3].

## Text: close to published systems, but not the same test

No text score of MyScript on English or French was found, so **nobody can say today whether inkapp reads text better or worse than the Kobo**.

CER is the share of wrong characters, WER the share of wrong words. Lower is better.

| System | Test | CER | WER |
|---|---|---|---|
| Google, production (2019) | IAM-OnDB, official test, 3,859 lines | 2.5% | 6.5% |
| Google, trained on IAM-OnDB only | same | 4.0% | 10.6% |
| Graves et al. (2009) | same | 11.5% | 20.3% |
| **inkapp**, both networks (7.1M weights) | IAM-OnDB, 300 other lines | **2.0%** | **8.5%** |
| **inkapp** | 93 short French lines | **0.3%** | **1.2%** |
| **inkapp** | 93 short English lines | **0.4%** | **1.8%** |

Google and Graves rows: [4].

[`tools/bench/text.py`](../tools/bench/text.py) computes the IAM-OnDB row of inkapp.

Why the inkapp rows are not a ranking:

- the 300 lines are the end of a public 6,000-line extract, not the official test. Some of their writers may also be in our training lines;
- how much the word lists and each network weigh was tuned on these lines, so the scores are a little kind;
- the French and English short lines are assembled by a script from real pen strokes, so real quick notes can be harder.

MyScript's only published text scores found are in Vietnamese (VNOnDB lines, ICFHR 2018), on the secret test: 1.0% CER and 3.4% WER, against 10.3% and 27.0% for Google, which had not trained on that data [4]. inkapp does not read Vietnamese.

## Speed

| System | Machine | Time |
|---|---|---|
| MyScript on a Kobo | - | not published |
| Google ML Kit | "a typical mobile device" | about 100 ms per line, 20 MB model [5] |
| Google (2019) | Intel Xeon server | 23 ms per English item [4] |
| **inkapp formulas** | Libra Colour, ExecuTorch | about **0.1 s** (64 points) to **0.5 s** (512 points), an estimate |
| **inkapp text** | Libra Colour, ExecuTorch | about **0.4 s** for a word, **1 s** for a 500-pixel line, an estimate |

The estimates start from times measured on the Libra Colour with smaller networks, and from how much longer the new ones take on a computer ([executorch.md](executorch.md)). The Libra Colour has two Cortex-A53 cores, far slower than a recent phone. MyScript's [Kobo case study](https://www.myscript.com/case-study/kobo/) quotes an 80% time reduction, but for closing a page, not for recognition.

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
