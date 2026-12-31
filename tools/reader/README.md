# Training the reader of text

`reader.pte`, which turns a line of handwriting into French or English text, is [PP-OCRv6](https://huggingface.co/PaddlePaddle/PP-OCRv6_medium_rec_safetensors) (PaddlePaddle, Apache 2.0) trained further on lines that look like the ink of the Kobo: thin, one width, cut to the writing, drawn by the same C code as in the app (`recog_picture`).

There is no free set of French written with a pen on a screen. So most French lines are made here: words and pieces of words that 151 people wrote in English, put together again into everyday French sentences, with the accents drawn. Scans and fonts are thinned to the same look.

| Set | What | Lines | Terms |
|---|---|---|---|
| [BRUSH](https://github.com/brownvc/decoupled-style-descriptors) | pen strokes of 170 people, letter by letter; 19 of them are kept for the tests | 74,000, and the pieces of 260,000 new ones | **non-commercial, also for the models** |
| IAM-OnDB | pen strokes on a whiteboard, English | 34,000 | non-commercial research |
| [VNOnDB](https://huggingface.co/datasets/vklinhhh/VNOnDB_Word) | words written with a pen by 200 people, those that use our letters | 57,000 | research |
| [RIMES](https://huggingface.co/datasets/Teklia/RIMES-2011-line), [Belfort](https://huggingface.co/datasets/Teklia/Belfort-line) | scans of French letters and of old registers | 66,000 | MIT |
| [CATMuS modern](https://huggingface.co/datasets/CATMuS/modern) | scans of French since 1800 | 35,000 | CC BY 4.0 |
| [IAM](https://huggingface.co/datasets/Teklia/IAM-line) | scans of English | 30,000 | MIT; the forms are non-commercial research |
| [Google Fonts](https://github.com/google/fonts) | 233 handwriting fonts | 70,000 | OFL, Apache 2.0 |
| [Tatoeba](https://tatoeba.org) | the sentences of the made lines | | CC BY 2.0 |

Because of BRUSH and of the letters of CROHME, **the trained weights are CC BY-NC-SA 4.0**: anyone may use and share them, not sell them.

## Steps

```sh
python3 make.py FOLDER         # the sets of FOLDER, listed in make.py -> FOLDER/lines/*.pkl
python3 train.py FOLDER/lines medium.pt  # a GPU, about an hour; scored on the tests as it goes
python3 ../executorch/convert_line.py medium.pt reader.pte
```

`phrases.py` makes the other half of the reader, `core/models/phrases-fr.lm` and `phrases-en.lm`: which words follow each other, counted in 1.3 million sentences of each language. The network sees letters, these files know what makes sense. No GPU, two minutes.

```sh
python3 phrases.py opus.parquet tatoeba.parquet ../../core/models  # opus.parquet: en-fr/train of Helsinki-NLP/opus-100
```

`make.py` keeps the test lines apart: other writers, other sentences. Pickles of BRUSH and IAM-OnDB are opened by a loader that accepts numpy arrays and nothing else.

`hands.py` and `pen.py` make the lines of the second network, `pen.seq`, which follows the pen: [tools/formulas](../formulas/README.md#text) trains it.
