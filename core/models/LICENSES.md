# Recognition models and word lists

These files are loaded at run time by `core/src/recog/lines.c` (install them in
`models/` beside `mathlab-bin`). Without them the app falls back to the
older symbol engine compiled into the binary.

| File | What | Made from | Licence |
|---|---|---|---|
| `math.seq` | Formula line model (int8, 4 MB) | [MathWriting](https://github.com/google-research/google-research/tree/master/mathwriting) (Google, 2024): 230k handwritten + 396k synthetic expressions; CROHME 2011 to 2013 | CC BY-NC-SA 4.0 (data licence; non-commercial use) |
| `math.lm` | Which LaTeX tokens follow each other in formulas, as probabilities | Counted by `tools/seqrec/formula_lm.py` in the labels of the same formulas, and in school formulas made by `tools/formulas/school.py` | CC BY-NC-SA 4.0 |
| `pen.seq` | Text line model that follows the pen, French + English (int8, 4 MB) | Pen strokes of BRUSH and IAM-OnDB (below), [UNIPEN](https://zenodo.org/records/1195803) train_r01_v07 and [PluColl](https://zenodo.org/records/7894283) (both CC BY 4.0), by `tools/reader/pen.py` | CC BY-NC-SA 4.0 (non-commercial use, because of BRUSH) |
| `text.seq` | The text line model before `pen.seq`, for apps published before it | Handwritten characters from CROHME (2011-2014) and MathWriting `symbols/`, stitched into lines by `tools/seqrec/lines.py`, accents and joins between letters drawn by the script | CC BY-NC-SA 4.0 |
| `lexicon-fr.txt`, `lexicon-en.txt` | 30,000 most frequent words, with counts | [FrequencyWords](https://github.com/hermitdave/FrequencyWords) (OpenSubtitles 2018), filtered to plain words; changed by `tools/seqrec/lexicon.py`: words of the courses added, vulgar words left out | CC BY-SA 4.0 |
| `phrases-fr.lm`, `phrases-en.lm` | Which one, two and three words follow each other, as probabilities; vulgar words left out | Counted by `tools/reader/phrases.py` in the French-English part of [OPUS-100](https://huggingface.co/datasets/Helsinki-NLP/opus-100) (Zhang et al., ACL 2020; Tiedemann, LREC 2012: public web, subtitle and institution texts) and in [Tatoeba](https://tatoeba.org) (CC BY 2.0) | CC BY-SA 4.0; none of the sentences are in the files |

A build with ExecuTorch adds `reader.pte`, the reader of text, which
`tools/executorch/convert_line.py` makes from the weights `reader.pt`.

| File | What | Made from | Licence |
|---|---|---|---|
| `reader.pt` | Reader of a line of French or English, as a picture | [PP-OCRv6](https://huggingface.co/PaddlePaddle/PP-OCRv6_small_rec_safetensors) (PaddlePaddle, Apache 2.0), its output cut down to our letters, trained further by `tools/reader` on the sets below | CC BY-NC-SA 4.0 (non-commercial use) |

What `reader.pt` learnt from. None of it is in the repository:

- **BRUSH**: Atsunobu Kotani, Stefanie Tellex, James Tompkin, *Generating Handwriting via Decoupled Style Descriptors*, ECCV 2020. Non-commercial only, and so is any model trained on it: this is why `reader.pt` may not be sold;
- **IAM-OnDB** and **IAM**: Marcus Liwicki, Horst Bunke, *IAM-OnDB*, ICDAR 2005; Urs-Viktor Marti, Horst Bunke, *The IAM-database*, IJDAR 2002. Non-commercial research;
- **VNOnDB**: Hung Tuan Nguyen et al., *A database of unconstrained Vietnamese online handwriting*, ICFHR 2018. Research;
- **RIMES 2011** and **Belfort** (Teklia, MIT);
- **CATMuS modern** (CC BY 4.0), with **CREMMA**;
- handwriting fonts of **Google Fonts** (OFL and Apache 2.0);
- sentences of **[Tatoeba](https://tatoeba.org)** (CC BY 2.0).

`*.seq.golden` files hold a test ink with the features and outputs the
model must give; `tests/test_main.c` checks the C code against them.

`tools/seqrec/letters.npz` and `tests.npz` hold the cleaned characters of CROHME and
MathWriting that `text.seq` learns from: CC BY-NC-SA 4.0 too.

How to rebuild everything: `tools/formulas` (line models), `tools/reader`
(reader of text) and `docs/recognition.md` (symbol engine).
