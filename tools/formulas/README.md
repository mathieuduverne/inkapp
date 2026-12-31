# Training the networks that follow the pen

`math.seq` reads formulas. `pen.seq` reads text, together with the picture reader of [tools/reader](../reader/README.md). Same network, same script, half an hour on one free GPU (a Kaggle T4).

## Formulas

```sh
python3 make.py mathwriting-2024 CROHME packed --without crohme2019/valid crohme2019/test   # 15 minutes, no GPU
python3 train.py packed a.pt                                    # 24 minutes, GPU
python3 train.py packed b.pt --init a.pt --lr 0.0013            # again: each round gains less
python3 export.py packed b.pt                                   # core/models/math.seq and math.lm
python3 ../bench/formulas.py crohme2019/test                    # the score
```

| Set | Formulas | Terms |
|---|---|---|
| [MathWriting](https://storage.googleapis.com/mathwriting_data/mathwriting-2024.tgz) (Google), handwritten | 230,000 | CC BY-NC-SA 4.0 |
| MathWriting, synthetic | 396,000 | CC BY-NC-SA 4.0 |
| [CROHME](https://www.kaggle.com/datasets/rtatman/handwritten-mathematical-expressions) 2011 to 2013 | 7,300 | CC BY-NC-SA 3.0 |
| Pieces of the formulas of CROHME ([pieces.py](pieces.py)) | 95,000 | the same |
| Sums and equations of school, set from single symbols ([school.py](school.py)) | 180,000 | the same |

`make.py` leaves out every drawing that is in the CROHME 2014 and 2019 tests. CROHME 2014 is for choices (when to stop, how much the language model weighs); **CROHME 2019 only gives the score**.

## Text

```sh
python3 ../reader/hands.py FOLDER                               # the strokes of 750 people in one file
python3 ../reader/pen.py FOLDER                                 # 1.5 million lines, 8 minutes on 4 cores
python3 train.py FOLDER/pen a.pt --text --minutes 26
python3 export.py --text a.pt                                   # core/models/pen.seq
python3 ../bench/text.py iam-ondb                               # the score
```

## Check a change without a GPU

`make.py --limit 600`, then `train.py packed a.pt --limit 300 --minutes 1 --points 8000`, run in a minute on a laptop. They prove that the code works, not that the model learns.
