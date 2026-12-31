# Your app

From nothing to an app on a Kobo. You need git, `make` and a C compiler, on Linux (on Windows, use WSL). No Kobo until the end.

## 1. Start

```bash
git clone https://github.com/mathieuduverne/inkapp.git
```

```bash
cd inkapp && make new APP=notes
```

This makes `apps/notes/` from an example:

| File | What it is |
|---|---|
| `app.txt` | Its name, its icon (one character) and what it does |
| `src/notes.c` | The app |
| `sim.txt` | A script of taps and strokes, for tests |

There is nothing to declare anywhere else: `make` finds every folder of `apps/` that has an `app.txt`.

Two examples to start from, with `FROM=`:

- [`hello`](../examples/hello/src/hello.c) (the default): a button, and something saved;
- [`reader`](../examples/reader/src/reader.c): paper to write on, and the networks that read it.

## 2. Try it

```bash
make play APP=notes
```

Open the address it prints. The mouse is the pen; hold Shift for a finger, and use the arrow keys for the page buttons. Change the code, stop with Ctrl+C, run it again. What the app saved is in `build/play/data/notes/`.

`make play` also works with the other apps: `APP=playground`, `APP=chess`, `APP=math`.

> On a computer, text is read by one of the two networks, so a little less well. The other needs ExecuTorch, which is built for the Kobo only. Formulas are read by the same network in both.

## 3. Write it

An app gives the kit a few functions. All but `draw` are optional.

| | Called when | Do |
|---|---|---|
| `draw` | something may have changed | Draw the **whole** screen. The core sends only the difference |
| `tap` | something you gave an id was tapped | Change your state |
| `open`, `save` | the app starts; it closes or the Kobo sleeps | Read and write files in `k->data` |
| `page` | a page-turn button was pressed | Go on, or back |
| `rest` | the pen has been up for a moment after writing | Read what was written |
| `job` | your background work is done | Use the result |

### Draw

```c
int top = kit_header(k, "Notes");                    /* the title, and the button that closes */
draw_text(k->c, FONT_SERIF, dp(&k->ui, FS_BODY), 60, top + 80, "Some words", GRAY_BLACK);
ui_button(&k->ui, ID_SAVE, rect_make(60, 400, 400, 120), "Save", BTN_PRIMARY);
```

`dp()` turns a size meant for 300 dpi into pixels of this screen. Ids go from 1 to 8000. Shapes and lines are in [canvas.h](../core/src/gfx/canvas.h), formulas in [math.h](../core/src/gfx/math.h), and buttons and icons in [ui.h](../core/src/ui/ui.h).

### Paper

With `.paper = true`, `k->paper` is a sheet with Kobo's pens, erasers, lasso, undo and pages. The kit saves what is written on it. In `draw`:

```c
k->paper.area = rect_make(0, 520, k->c->w, 1000);
paper_draw(&k->paper, k->paper.area);
paper_draw_tools(&k->paper, 20, 1560, 96);
```

### Read handwriting

```c
static void rest(Kit *k)
{
	char *text = kit_read_text(k);        /* "hello world" */
	char *tex  = kit_read_formula(k);     /* "\frac{1}{2}" */
	...
	free(text), free(tex);
}
```

Keep `with=handwriting` in `app.txt`: the app is then built with ExecuTorch, and the store tells people which package it works better with.

### Slow work

`platform_job_start(fn, arg)` runs a function in a child process, so the screen keeps answering. Its result comes to `job`.

### Good manners on e-ink

- No animation. A screen changes when something happens.
- Large targets: at least `dp(ui, 104)`, which is 9 mm.
- Black on white, and the few greys of `canvas.h`.
- `kit_new_page(k)` when the whole screen changes: it flashes now and then, and wipes what older pictures left.

An app that needs its own loop can use [`platform/screen.h`](../core/src/platform/screen.h) without the kit, as Chess does.

## 4. Test it

`sim.txt` plays the app without anybody: `tap X Y`, `pen X1 Y1 X2 Y2 ...`, `wait MS`, `shot NAME`. The whole list is in [building.md](building.md).

```bash
make shot APP=notes
```

The pictures are in `build/shots-notes/`.

## 5. Put it on your Kobo

The Kobo needs inkapp first ([installing.md](installing.md)). Get the cross-compiler and FBInk once:

```bash
pip install ziglang==0.17.1
```

```bash
git submodule update --init third_party/FBInk && git -C third_party/FBInk submodule update --init stb
```

Then, each time:

```bash
make package-notes ZIG="python3 -m ziglang"
```

Copy the content of `build/kobo/packages/notes/` to the Kobo's drive (it is the hidden folder `.adds`), eject, and open **inkapp**: your app is in the list. Its log is in `.adds/inkapp/notes/data/`.

This build reads handwriting with the plain C networks. For ExecuTorch, see [executorch.md](executorch.md#building-with-executorch); the store does it for you.

## 6. Publish it

1. Fill in `about=` in `app.txt`. English is enough; `name-fr=` and `about-fr=` add French.
2. Say what is new in `releases/notes-v0.1.0.md`:

   ```
   ## English

   - First version: notes that turn into text.
   ```

3. Open a pull request with the folder, that file and a screenshot.

Once it is merged and released, it is built from source and appears in **Sync** on every Kobo that has inkapp. A new version is another file in `releases/`.

What we look at: it does what it says, it quits cleanly, it does not touch files outside its folder, and it sends nothing anywhere without asking. Apps run with full rights on the Kobo, which is why the store only has apps built from source that somebody has read.

### Your own store

You do not need us. In a fork, **Actions > release > Run workflow** publishes your apps from your repository, and one line in `.adds/inkapp/sync/data/config.txt` makes a Kobo follow it:

```
app=your-name/inkapp
```

A Kobo follows one store at a time. [improve.md](improve.md) goes through it.

## When it does not work

| | |
|---|---|
| `make play` says the port is taken | `make play APP=notes PORT=8001` |
| Nothing happens on the Kobo | Read `.adds/inkapp/notes/data/launch.log` |
| The app is not in the list | It needs `app.txt` with a `name`, and `notes.sh`, which `make package-notes` adds |
| It froze | It quits by itself after 30 seconds |

Something missing or unclear here? [Open an issue](https://github.com/mathieuduverne/inkapp/issues/new/choose): the next person will have the same question.
