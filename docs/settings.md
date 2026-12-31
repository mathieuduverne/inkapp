# Settings

**Settings** (*Réglages*), at the top of the inkapp list, holds the choices that every app follows. A tap saves at once; an app reads them when it starts. **Reset** puts everything back as it was at first, except debug mode.

| Row | Choices | What it changes |
|---|---|---|
| Language | As the Kobo, **English**, French | The list, Sync, Chess, the Playground, and Math Lab unless it has its own |
| Language of Math Lab | **As inkapp**, English, French | Its courses, exercises and buttons. The EN and FR buttons on its home screen change the same setting |
| My handwriting | **As the app**, English, French | The words expected when handwriting becomes text: you can follow a course in English and take notes in French |
| Paper | **Dots**, squares (5 mm), lines (8 mm), blank | What is printed on the scratch paper. Your pages are not changed, only what is behind the ink |
| Writing with a finger | **Yes**, no | With "no", a finger never writes, it only turns pages and presses buttons. With "yes", it stops writing the first time a stylus is used |
| Clean shapes | **Yes**, no | A line, a circle, a triangle or a rectangle becomes a clean one when the pen stays still at the end |
| Cleaning flash | Often, **normal**, rarely | How often the whole screen goes black for an instant to remove what earlier pictures left. Rarely: four times less often, with more traces |
| Debug mode | **Off**, on | [debug.md](debug.md) |

In bold: without a choice. inkapp starts in English on every Kobo. "As the Kobo" is the language chosen in the Kobo's own settings: French if it is French, English for every other.

## The file

`.adds/inkapp/data/settings.txt`, one `key value` per line:

| Key | Values, the first one without a line |
|---|---|
| `lang` | `en` `auto` `fr` |
| `lang-mathlab`, `lang-writing` | `auto` `en` `fr` |
| `paper` | `dots` `squares` `lines` `blank` |
| `finger` | `writes` `never` |
| `shapes` | `on` `off` |
| `cleaning` | `normal` `often` `rarely` |

Until version 0.4 the only setting was the language, in `.adds/mathlab/data/settings.txt`. It is still read as long as the new file does not exist. Apps built before version 0.5 take a missing `lang` for "as the Kobo", so the list writes `lang en` when there is none.

Debug mode is not in it, because the start scripts need it before any program runs: it is the file `.adds/inkapp/data/debug`.

## In an app

A start script gives the path with `--settings "$ROOT/data/settings.txt"`, and the program reads it (`core/src/util/settings.h`):

```c
Settings set;
settings_load(&set, path);                                  /* NULL: the first values */
const char *lang  = settings_lang(&set, SET_LANG, NULL);    /* "en" or "fr" */
int         clean = settings_cleaning(&set, 8);             /* a flash every 8 screens, more or less often */
paper_follow(&paper, &set);                                 /* background, finger, shapes */
```

To add a setting: a value in `SettingId`, its key and values in `settings.c`, its row in `apps/launcher/src/settings_page.c`. Apps have versions of their own, so an older app leaves a line it does not know as it is, and a newer one finds its first value when the line is missing.

## Two languages

English comes first, everywhere. The list, Sync, Math Lab, the Playground and Chess also exist in French, and `tests/run_languages.sh` (in `make test`) fails when a lesson, a course title, an app, a network of the Playground or a release note is in one language only, and when the code draws words without choosing a language. Any other app may be in English only; when its `app.txt` has `about-fr`, its release notes need French too.
