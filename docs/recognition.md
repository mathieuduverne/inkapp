# Handwriting recognition

This page is about the inside of the engine. What the networks are, how to train them and how good they are: [model.md](model.md).

Double-tap handwriting on the scratch paper with a finger, or circle it with the lasso: it is selected, with **Formula**, **Text**, **Delete** and **Done** above it. **Formula** replaces the strokes with the same formula, typeset. **Text** replaces them with plain text, one line of text per line of writing (see "Text" below). It is one undo step, so **Undo** brings the handwriting back. A converted formula moves, resizes and erases like any other ink.

<img src="screenshots/convert.png" width="40%" alt="The quadratic formula, handwritten then converted">

This picture was made with the symbol engine. The line model, used today when the models are installed, misreads this same sample: it drops the ± and stops the root after b². See [Accuracy](#accuracy).

## Why our own engine

The Kobo Advanced Notebook converts with MyScript (`libiink.so` and its language files). That engine is proprietary and licensed to Kobo, so we cannot ship or call it. Open engines such as [Seshat](https://github.com/falvaro/seshat) (C++, GPL) or the large "ink to LaTeX" research models need a desktop-class runtime. So the app has its own engines, in plain C, offline:

- **Line models** (`core/src/recog/seq.c`, `lines.c`), used when the package `handwriting` (`core/models/`) is installed. A small neural network follows the pen along a whole line, so there is no fragile "cut into symbols first" step. One model for formulas, one for French and English text.
- **Reader of text** (`core/src/ml/line_et.cpp`, `core/src/recog/picture.c`), in builds with ExecuTorch. A network that looks at the picture of a line, trained by us on real handwriting. It and the text line model agree on what is written.
- **Symbol engine** (`features.c`, `classify.c`, `segment.c`, `layout.c`, `text.c`), compiled into the binary. It is the fallback when the models are missing, or when the formula model writes something the formula engine cannot typeset (a matrix, for example).

## Line models

1. **Preprocessing** (`seq_features`, same code as `tools/seqrec/ink.py`). Each stroke is resampled at an even distance, and each point becomes 4 numbers: the pen movement (dx, dy), "pen just touched down", and the height against the middle of the line. Formulas are scaled by the median size of a stroke. Text is scaled by the height of its letters, along a line that may climb.
2. **Network**: two 1-D convolutions (the second halves the length), three bidirectional LSTM layers of 256 units, and one score per token and per step. 4.1 M weights, stored as int8 (4 MB per model).
3. **Decoding** (CTC, `ctc.c`), a beam search that keeps the 48 best readings:
   - formulas: only well-formed LaTeX (every `\frac`, `^`, `_`, `\sqrt`, accent gets its braces). `math.lm` knows which symbols follow each other, up to four in a row, and a likely formula wins over an odd one ([formula_lm.c](../core/src/recog/formula_lm.c)). Then `sin`, `cos`, `log`... become `\sin`, `\cos`, `\log`, also after a letter (`x\cos x`). Strokes added afterwards entirely to the left of the rest (an `x =` put in front) are read first, and a 1 or a 7 written from its foot, flag last, is turned round before it is read;
   - text: a search over characters that favours words of the word lists (`core/models/lexicon-fr.txt` and `lexicon-en.txt`, 30,000 words each). The lists come from film subtitles; `tools/seqrec/lexicon.py` adds the words of the courses, makes them count as common words, and leaves out vulgar words, so that a badly written word never turns into one. Words of the app's language weigh a little more. Unknown words (names, numbers) are still possible, at a cost.

How they are trained and how good they are: [model.md](model.md).

## The reader of text

`reader.pte` reads the *picture* of a line, French or English alike. It is PP-OCRv6 small (PaddlePaddle, Apache 2.0), which knew print best, trained further on 625,000 lines that look like the ink of the Kobo: [tools/reader](../tools/reader/README.md) lists where they come from and how to do it again.

For each line of writing (`lines.c`):

1. **Drawing** (`recog_picture`). The strokes are drawn 48 pixels high and a fifth wider than they are, with a pen 4% as wide as the line is high, whatever pen was used.
2. **Reading**. The network gives a score to every character at every step.
3. **Words** (`ctc_agree`). It proposes up to 56 readings, 48 with the word lists and 8 without. `pen.seq`, which follows the pen, proposes its own, and both networks score all of them: 70% for the picture, 30% for the pen. When the pen's network sees far fewer steps than the picture has, a stray stroke has fooled its scale, and it keeps quiet.
4. **Sense** (`phrases.c`). `phrases-fr.lm` and `phrases-en.lm` know which one, two and three words people write in a row. Each reading is worth what the network gives it, plus what it is worth in the language it fits best. A word that nobody knows costs a lot, more when it is long, so "directeur lévé" loses to "directeur levé"; a name can still win when it is clearly written. The language of the app only breaks ties ("a", "à").

Formulas stay with `math.seq`. Without `reader.pte`, or without ExecuTorch, `pen.seq` reads text alone. (`text.seq`, older and much weaker, stays in the package for the apps published before `pen.seq`.)

### Accuracy

Lines by people who are in no training set, drawn by the app's own code, read with the word lists. Before: the two ready-made networks of the versions up to handwriting v0.1.0, which voted.

| 200 lines of each, exact | Before | Network and word lists | With the phrases |
|---|---|---|---|
| Short French sentences | 43% | 81% | **89%** |
| Short English sentences | 55% | 75% | **84%** |
| BRUSH, English: odd words and names | 21% | **60%** | 58% |
| IAM-OnDB, English | 39% | 54% | **61%** |

The weights of the phrases were tuned on these lines, so the last column is a little kind. Looking at the lines still wrong showed something else: in about one of three, the ink itself is not what the line was meant to say, because the script had cut a letter badly or lost a full stop. So 200 new short lines were drawn, by the same people kept for the tests, and read by eye without seeing what was expected nor what the app read. 14 were illegible. On the 93 French and 93 English lines left, right means what was meant or what the eye read:

| New lines, tuned on nothing | Network and word lists | With the phrases |
|---|---|---|
| French | 88% | **97%** |
| English | 87% | **96%** |

Training longer did not help: after 4.8 million lines instead of about one, the light network stays within 4 points of these figures. PP-OCRv6 medium, five times the operations, reaches 84%, 81%, 67% and 56%: not worth waiting several seconds for a line. More hands would help more than more hours.

These tables were made before `pen.seq`. What it adds is in [model.md](model.md#scores).

The short sentences are made of pieces that those people wrote, because no French with pen strokes exists: real quick notes can be harder. A word that is in neither list (a name) is the usual mistake.

To score the binary of the Kobo itself, `make models-test` builds `tests/models_test.c`, which prints what it reads on a file of lines, on the Kobo or under `qemu-arm-static`.

A conversion replaces the strokes, so `readings.txt` in the data folder of the app keeps them beside what was read (`recog_keep`): a mistake can then be looked at, and taught.

## Symbol engine

The fallback engine, compiled into the binary.

1. **Features** (`features.c`). A group of strokes is scaled into a square, keeping its shape. The strokes are resampled at equal distances, and each piece adds to:
   - a 16×16 ink map;
   - four 8×8 maps, one per direction (0°, 45°, 90° and 135°).
   Eight numbers describe what the maps lose: the aspect ratio, the size compared to the rest of the writing, and the number of strokes.
2. **Classifier** (`classify.c`, `model_data.h`). A network with one hidden layer (ReLU) and int8 weights gives the probability of 96 symbols:
   - digits and Latin letters;
   - operators and relations;
   - brackets, √, ∑, ∫, ∞;
   - the common Greek letters;
   - a **junk** class, for groups of strokes that are not one symbol.
3. **Segmentation** (`segment.c`). A symbol is a run of 1 to 4 consecutive strokes. Every run whose strokes are close together is a candidate (`gate.c`). Dynamic programming keeps the split with the best total probability. Because of the junk class, wrong groupings score badly.
4. **Layout** (`layout.c`):
   - fraction bars take what is just above and below them;
   - √ takes what is under it;
   - ∑ and ∫ take their limits;
   - the rest is read left to right. A symbol that is clearly higher or lower than the one before it, and smaller, is a superscript or subscript.

   A small table tells where each symbol sits on its line (x is short, 2 is tall, y goes below the line). A little context fixes ambiguous shapes: an o between digits is a zero, an x between numbers is a times sign, and a lone bar is a one. Letters that spell sin, cos, tan, log, lim, ln or exp become function names.

The result is LaTeX that `gfx/math.c` typesets. On the page it is stored as a stroke of kind `INK_TEXT` that holds the LaTeX and its box.

### Accuracy of the symbol engine

These figures come from CROHME expressions held out from training, written by other people (`tools/recog/eval.c`):

- isolated symbols: about 91% (the errors are mostly shapes that are the same by hand: x and ×, 0 and o, 1 and |, z and 2, c and C);
- layout alone, given the right symbols: about 77% of whole expressions exactly right;
- whole expressions, end to end: about 34% exactly right. Long expressions rarely come out perfect, but short ones (an answer, a power, a fraction) usually do.

Write clearly separated symbols, and make exponents visibly smaller and higher, to get the best results.

### Text with the symbol engine

Without the text model, the text mode uses the same classifier, limited to digits, letters and `. , ! '` (`core/src/recog/text.c`). It then:

- splits the symbols into lines (a symbol that sits below the current line and starts back on the left begins a new one),
- puts a space where the gap between two symbols is wider than about half a letter,
- picks the case of letters that look the same in both cases (c, o, s, v, w, x, z, k, u) from their height against the small letters of the line, and p/P from whether it goes below the baseline,
- reads 0, 1 and 5 inside a word as o, l and s.

It works on **print** handwriting, with separate letters. Joined-up (cursive) writing does not work, because its letters share strokes. It has no accents and no word list (the line model has both).

Accuracy, measured on 300 short phrases built from held-out CROHME letters: 88% of characters right, 43% of phrases exactly right. Most errors are letters that look alike (r/n, a/o, l/P).

## Retraining the symbol engine

The weights come from [CROHME](https://www.kaggle.com/datasets/rtatman/handwritten-mathematical-expressions), the competition dataset of handwritten maths: online ink with every symbol labelled. It is licensed CC BY-NC-SA 4.0, so the weights are for non-commercial use. The data is not in the repository. To retrain:

```sh
# 1. download and unpack the dataset (Kaggle) into $D
# 2. symbol samples (2 extra distorted copies of each training expression)
python3 tools/recog/prepare.py /tmp/train.bin train 2 $D/TrainINKML_2013 $D/MatricesTrain2014
python3 tools/recog/prepare.py /tmp/val.bin val 0 $D/TrainINKML_2013 $D/MatricesTrain2014
# 3. features, with the same C code as the device
cc -O2 -o /tmp/dump tools/recog/dump_features.c core/src/recog/features.c core/src/recog/gate.c -lm
/tmp/dump /tmp/train.bin /tmp/train 96 && /tmp/dump /tmp/val.bin /tmp/val 96   # 96 = junk class
# 4. train (numpy only, a few minutes) and write the weights
python3 tools/recog/train.py /tmp/train /tmp/val core/src/recog/model_data.h 14
# 5. measure whole expressions
python3 tools/recog/prepare_eval.py /tmp/eval.bin $D/TrainINKML_2013
cc -O2 -D_GNU_SOURCE -o /tmp/eval tools/recog/eval.c core/src/recog/*.c core/src/util/*.c -lm
/tmp/eval /tmp/eval.bin | python3 tools/recog/score.py 20
/tmp/eval /tmp/eval.bin oracle | python3 tools/recog/score.py 20   # layout only
```

`classes.py` lists the symbols. If you change it, or the features, retrain. `classify.c` checks at compile time that the feature size matches the model.

## Retraining the line models

[tools/formulas](../tools/formulas/README.md) trains `math.seq` and `pen.seq`, half an hour each on one GPU. The first line models, smaller, came from a notebook that is still there for its log of tries: [tools/seqrec/train.ipynb](../tools/seqrec/train.ipynb).

If you change the preprocessing, change `tools/seqrec/ink.py` and `seq_features` together: `make test` compares them through the `.golden` files.
