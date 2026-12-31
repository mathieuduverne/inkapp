# inkapp

**Open handwriting recognition that runs on a Kobo.** Offline, on the e-reader, with [ExecuTorch](https://github.com/pytorch/executorch).

<p align="center">
  <img src="docs/screenshots/reader.png" width="40%" alt="x + 1 written with the pen, and read as a formula">
</p>

## The goal

**Read formulas and text better than the recogniser Kobo ships.** Help us move these numbers:

| Formulas | Exactly right |
|---|---|
| **inkapp today** | **72.5%** |
| To beat: MyScript, who makes Kobo's recogniser | 79.2% |

| Text | Wrong characters |
|---|---|
| **inkapp today** | **2.0%** |
| To beat: MyScript | never published |

<sub>Formulas: CROHME 2019 test, 1,199 formulas; MyScript's score is from the 2019 competition, not from a Kobo. Text: 300 lines of real English. [Details](docs/benchmarks.md)</sub>

## Improve the model

```bash
python3 tools/bench/formulas.py crohme2019/test
python3 tools/bench/text.py iam-ondb
```

These two commands give our numbers, in about a minute each. Beat one, and open a pull request.

How the networks are built, trained, and what to try next: **[docs/model.md](docs/model.md)**.

## Build an app on it

No Kobo needed: your app opens in your browser.

```bash
make new APP=notes FROM=reader
make play APP=notes
```

Screen, pen, paper and recognition are done for you. The guide: **[docs/your-app.md](docs/your-app.md)**.

## Put it on a Kobo

For the Kobo Libra Colour: **[docs/installing.md](docs/installing.md)**. Then pick apps in **Sync**, the store on the Kobo. All are optional, and [yours can be there too](docs/your-app.md#6-publish-it).

## More

[Contribute](CONTRIBUTING.md) · [ExecuTorch on a Kobo](docs/executorch.md) · [Architecture](docs/architecture.md) · [All the docs](docs/)

Code: GPL-3.0-or-later. Model weights: [CC BY-NC-SA 4.0](core/models/LICENSES.md), **no commercial use**. Not affiliated with Rakuten Kobo or MyScript.
