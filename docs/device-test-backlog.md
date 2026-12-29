# Device test backlog

Things that can only be checked on the Kobo, collected so that one test
session covers many of them. Each item says what to do and what the trace
(`.adds/inkapp-trace/trace.log`) or the logs should show. Remove an item
once a session has confirmed it.

Before a session: install the packages, eject, turn on **Debug mode**
in the Settings of the inkapp list ([debug.md](debug.md)), then follow the list. After
it: close inkapp, wait a few seconds, plug the cable in.

## The guided part

In the debug version, Math Lab's home screen has a **Check the tablet** button (*Tester la tablette*):
one short lesson, five cards, about three minutes. A card gives one thing to
try, then a tap says what was seen. The answers go to `data/attempts.log` and
are shown at the end.

Keep it that short: it only holds what changed since the last session. Replace
its cards after each one; the rest waits in the list below, for normal use.

| Card | What it checks |
|---|---|
| `whole` | Dragging over greys: no missing piece, no old curve left (item 13) |
| `pace` | One frame every 260 ms instead of 110: does it still follow (13) |
| `dots` | The busiest view while it moves: readable in black and white (31) |
| `lifted` | The greys come back clean once the pen lifts (22) |
| `worst` | The graph that fell apart the most before |

## Waiting for a session

| # | Area | What to do | What should happen |
|---|---|---|---|
| 1 | Start from NickelMenu | Tap the inkapp button, choose **inkapp**; keep the stylus near the glass while the list appears. | White flash, then the list; no shadow of the menu. Trace: `input: N event(s) from before our first frame dropped`, no `not grabbed` lines after `app start`. |
| 2 | Tap feedback | Tap an app card, and the close button. | The card or ✕ turns black at once, before the next screen. Trace: a `present … fast` right after the `ev pen-down`. |
| 3 | Closing with the stylus near | Tap ✕, keep the stylus hovering, tap again within a second. | Nickel's home screen comes back at once and ignores the second tap; Nickel answers normally once the stylus has moved away (2 s at most). Trace: `waited N ms … before giving the panel back`, no `not grabbed` before `input released`. |
| 4 | Handwriting with ExecuTorch | In Math Lab, write a few answers of different lengths (a digit, an equation, a sentence). | Results as good as before. `mathlab.log`: `recognition: … points, N ms`, no `ExecuTorch run failed`. Expect roughly 30 ms for a short answer, 100–250 ms for a long one. |
| 6 | Auto-sleep inside an app | Leave an app untouched for 5 minutes. | The app steps aside before Nickel sleeps, and comes back on the next touch after wake. |
| 7 | Cable during Math Lab | Plug the cable while Math Lab is open, ideally just after writing (recognition running). | Math Lab quits within a second, Nickel's USB dialog shows; every file reads back on the computer. |
| 9 | NickelMenu entries | Open **inkapp** once, close it, open the Kobo menu again. | Only **inkapp** and **Sync**; the entries that recorded a session are gone. |
| 11 | Math Lab takes over Math Workbook | Install `mathlab/` and `inkapp/`, leave `.adds/mathbook/` alone, open Math Lab, then a card written on in the old app. | The old app is no longer in the list. Its notes and stars are in Math Lab (`launch.log`: `Math Workbook taken over (complete: 1)`; `mathlab.log`: `progress of Math Workbook merged`), those of Math Lab are unchanged, and `.adds/mathbook/` too. |
| 12 | Normal and debug versions | Open **inkapp**, then Math Lab; close; turn on **Debug mode** in **Settings**, the same again; turn it off and close inkapp. | Normal: no **Check the tablet**, `trace.log` does not grow. After the arrow, the list comes back without Nickel's screen in between. Debug: the list says **inkapp debug**, the button is there, the trace grows. Off again: Nickel's home screen comes back intact and the trace has stopped. |
| 13 | Dragging in Math Lab | **From curves to neural networks**, first card of the first three lessons: drag the handles slowly, then fast, with the stylus and with a finger. In the fourth, tap − and + quickly. | The view follows about 4 times a second, whole, in black and white, and is clean once the pen lifts; nothing outside the view flickers. Trace: `present … fast` lines at least 260 ms apart; note the time between `ev pen-move` and `present`. If it lags, the −/+ buttons must feel instant. |
| 14 | Handles under the pen | Grab the two handles of **Two handles** when they are close together, and the tip of a gradient arrow. | The nearest one follows and does not jump under the pen. If it is hard to grab, note which. |
| 16 | Levels too easy or too hard | Do the short lessons once. | `attempts.log` in `.adds/mathlab/data/` has a line per check; read together after the session to tune the levels. |
| 17 | Exercise back to its lesson | In **Full course 2: maths for neural networks**, miss an exercise of a set, tap **Stuck? Read the lesson**, then **Back to: …**. | The lesson of the same chapter is outlined; the way back finds the same card. |
| 22 | Dense grids | In **Areas, and the way back**, sixth card, and **A layer is a move of space**, first card, drag the point. | The slanted grid follows without lagging behind the pen, and its lines are clean once the pen lifts. If the greys leave marks, note which card. |
| 24 | A point that slides along a curve | In **The curve of the slopes**, first card, drag the point along `f`. | Both halves follow the pen; the line in the lower half has no gaps after a fast drag. |
| 25 | Picking one drawing among four | In **The curve of the slopes**, third card, tap the four small curves. | Each can be told apart at reading distance and is easy to hit with a finger. |
| 26 | A handle close to a small drawing | In **Slopes that multiply**, first card, drag the handle over the black segment, with `h` at its smallest. | The segment stays visible above the hand and does not vanish at the smallest step. |
| 29 | Two pictures of one model | In **A model is a point on a map**, first card, drag the point on the map, then do the sixth card with the pen on the line. | Line and map follow together; the grey error segments leave no marks. |
| 31 | Greys in the network's answer | In **Train a real network**, first card, and **What a neuron draws**, first card. | Black points, white points and the small frames stay readable on the grey side. |
| 32 | The reader of text: speed and quality | In a notebook, write "hello", then five or six ordinary sentences, one per line, in French and in English, as quickly as you would for yourself. Circle each with the lasso, tap **Text**. | "Reading…" shows at once. The log has one line per line of text, `recognition: reader`, with the time. `readings.txt` holds the strokes and what was read: send it with **My notes**. |
| 33 | Sync, step by step | Open Sync from the Kobo menu. Look at a version, download it, leave for a book or Math Lab, come back, pause, continue, then install. Plug a USB cable in during another download. | Nothing starts without a tap. The percentage goes on after leaving, and starts again from where it stopped after a pause, a cable or a sleep. After installing, Sync opens again on the new version. |
| 34 | From version 0.3 to packages | In Sync, update inkapp to v0.4.0. Look at the list, open Math Lab and Chess. Back in Sync, update Math Lab, install Handwriting, open Math Lab and convert a line. | Everything opens before and after each step. Notes, progress and the game under way are still there. The conversion works as before. |
| 35 | Remove and get back an app | In Sync, remove Chess (two taps), look at the list, then install it again. | Chess leaves the list and comes back with its game. |
| 36 | The Playground | In Sync, install Playground. Write a digit with **Digits, simplest**, then tap **Digits, CNN**; on a new page draw a cat, a bicycle, then something of yours with **Drawings** and **Drawings, small**; write a formula with **Formula**. | The answer comes about a second after the pen rests, and writing never waits for it. Note the times shown under the scores: they go in [playground.md](playground.md). |
| 37 | Settings: languages | Without having chosen a language, look at the list, then change the language of the Kobo and open inkapp again. In **Settings**, set Math Lab to the other language, then **My handwriting**, and convert a line in Math Lab. | The list follows the Kobo (`CurrentLocale`, only known from forums). Math Lab alone is in the other language; the words come out in the language of the handwriting. |
| 38 | Settings: paper and pen | Try each **Paper** in Math Lab and in the Playground, on a page already written. Then **Writing with a finger**: no, **Clean shapes**: no, and **Cleaning flash**: rarely, then often. | The background is light enough to write on, and stays clean after erasing. A finger only turns pages; a circle stays as drawn. Note which flash setting is comfortable. |

## Watch for

- `crash` lines in the trace.
- `PM: Device 14000000.hwtcon failed to suspend: error -1` in `kernel` lines ([device.md](device.md)).
- `screen guard: restoring …` with a large area: Nickel drew over an app; the guard put the app back.
