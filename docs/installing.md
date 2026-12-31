# Installing on a Kobo

> The app runs on top of the stock Kobo interface. It needs a way to launch a program: NickelMenu, or a launcher of your own.

1. Take the zip of **inkapp** from the [releases](https://github.com/mathieuduverne/inkapp/releases) (`inkapp-vX.Y.Z.zip`), or build everything (`make package`, in `build/kobo/.adds/`).
2. Connect the Kobo over USB and unzip it at the root of the drive. It fills the folder `.adds/inkapp/` (`.adds` is hidden).
3. **With NickelMenu**, create the file `.adds/nm/inkapp`:

   ```
   experimental:menu_main_15505_label:inkapp
   menu_item :main :inkapp :cmd_spawn :quiet :exec /mnt/onboard/.adds/inkapp/inkapp.sh
   menu_item :main :Sync :nickel_wifi :autoconnect
   chain_success :cmd_spawn :quiet :exec /mnt/onboard/.adds/inkapp/sync/sync.sh
   ```

   The first line names the NickelMenu button on Nickel's home screen; only one file in `.adds/nm/` should set it. **With your own launcher**, run `/mnt/onboard/.adds/inkapp/inkapp.sh`.

4. Eject the Kobo, open **Sync** from the menu and choose your apps: Math Lab, Playground, Chess, and Handwriting for the apps that read what you write. No account is needed ([sync.md](sync.md)).

Without Wi-Fi, unzip the packages of the apps the same way.

The **inkapp** list shows the installed apps. Tap one to open it; when it quits, the list comes back. The close button returns to Nickel. Programs hand the screen straight to each other: Nickel's screen is saved once (`/tmp/inkapp-nickel-screen`, `INKAPP_CHAIN` in `inkapp.sh`) and comes back only when the list closes.

A program of your own that is not a package can be in the list too: put a line `name|icon|description|command` in `.adds/inkapp/apps.txt`. The command runs from `.adds/inkapp/`, and the icon is one character. Any app can also have its own NickelMenu entry (`.../inkapp/chess/chess.sh`).

### Coming from version 0.3 or older

Those versions came as one package. Update from Sync as usual: you get the new inkapp, and your apps go on working. Then open Sync again and update each app. Your notes, progress and own models stay.

### Coming from Math Workbook

Math Lab replaces Math Workbook but installs beside it. Leave `.adds/mathbook/` where it is:

- Math Lab takes over your progress, settings and scratch work at its first start, and again whenever the old app has been used since (`mathlab.sh`). The old folder is only read, and nothing in Math Lab is overwritten: a card written on in both keeps the page of Math Lab;
- for each exercise the latest answer counts, for each lesson the best result;
- the inkapp list no longer shows it, even if its line is still in your `apps.txt`, as Math Lab has all its courses. Sync still sends its notes ([sync.md](sync.md)).

If the folder is ever lost, `git checkout 1a75734 && make package` rebuilds that last version.

## Using it

inkapp and its apps are in English at first. For French, open **Settings** at the top of the list and tap **Français**.

The scratch paper works like the Kobo Advanced Notebook:

- **Pen**: tap the pen button again to open its menu: ballpoint, fountain pen, calligraphy, brush or highlighter, five sizes, and the notebook's colours (shown in colour on the Libra Colour). The app remembers your choice.
- **Eraser**: tap the eraser button again to choose *Whole stroke* or *Precise*, or to clear the page. Turning the stylus over uses the eraser you chose.
- **Highlighter**: hold the stylus button while you write.
- **Lasso**: circle some ink, then drag it, resize it with the corner handle, or delete it.
- **Clean shapes**: draw a line, an angle, a triangle, a rectangle or a circle, then keep the pen still on the paper for a moment. The stroke snaps to a clean shape.
- **Scribble** over ink to erase it.
- **Swipe** the paper with a finger to change page.
- The paper starts **below the space kept for the question's hints, answer and solution**, even before they appear, so they never cover what you wrote.
- The **arrow at the top right** folds the question away. Tap it again to bring the question back.
- The **arrow next to the main button** goes back to the previous card, with your answer as you left it.
- **Page-turn buttons**: forward runs the main action (Continue, Next step, Solution), and back goes to the previous card.
- The **power button** (or closing the cover) puts the Kobo to sleep as usual, with its own sleep screen. The app saves everything first. When the Kobo wakes up, you are back on the same card.
- **Leaving a lesson halfway** is fine: open it again and it continues from the card you were on, with your answers and scratch work.

## Files

Everything Math Lab saves lives in `.adds/mathlab/data/`: progress, scratch work and a log. Chess saves its game in `.adds/inkapp/chess/data/` after every move, and the Playground its pages in `.adds/inkapp/playground/data/`. Delete such a folder to start from scratch; updates and **Remove** keep it. Without the package Handwriting, Math Lab falls back to its older, less accurate recogniser.

## USB cable

Plugging in a cable quits inkapp (and any inkapp program) within a second
and puts Nickel's screen back, with its "connect" dialog. That is on
purpose: Nickel can share the storage with the computer only if nothing
runs from it. Do not share the storage while an inkapp program runs by some
other route (SSH, a script): files written by the Kobo can be lost.

## Troubleshooting

- **Nothing happens when launching:** read `.adds/mathlab/data/launch.log` and `mathlab.log`.
- **The app freezes:** it quits by itself after 30 seconds. If it doesn't, hold the power button to restart the Kobo.
- **Something of the Kobo interface draws over the app** (a Wi-Fi pop-up, white squares): the app notices it within a second and repaints its own screen. Turning Wi-Fi off (airplane mode) before launching avoids most of these pop-ups. The guard can be switched off with `INKAPP_NO_GUARD=1`; the log says `screen guard: restoring ...` each time it acts.
- **The stylus does something unexpected:** the first input events are written to `mathlab.log` (`input dev... type=... code=...`). Send that file along with your report.
