# Make it yours

A lesson that explains badly, a button in the wrong place, a word that is never read right: you notice it while doing an exercise, and it is gone ten minutes later. So write it down right there, **on the scratch paper of the exercise**. It reaches your computer with the place it was written at, your answers and the time they took. Then you fix it in your fork, and Sync installs your version on the Kobo.

This is how the project itself is made. It needs nothing but a GitHub account.

```
Kobo: write a remark under the exercise ──Sync──▶ your private repository
                                                        │ read
Kobo: install your version ◀──Sync── your fork: change, test, release
```

Two repositories, and they never mix:

| | Holds | Seen by |
|---|---|---|
| Your fork of inkapp | the code and the lessons | everyone |
| Your private repository | your handwriting, answers and progress | you |

## Set it up, once

1. **Fork** [mathieuduverne/inkapp](https://github.com/mathieuduverne/inkapp/fork). In the fork, open the tab **Actions** and enable the workflows: GitHub turns them off in a new fork.
2. **Make a private repository**, for example `kobo-notes`, with a README. Never use the fork for your notes: it is public, and Sync refuses a public one.
3. **Make a token** that opens this private repository and nothing else ([sync.md](sync.md#set-it-up) says where to click).
4. On the Kobo drive, write `.adds/inkapp/sync/data/config.txt`:

   ```
   repo=your-name/kobo-notes
   token=github_pat_...
   app=your-name/inkapp
   ```

   With the last line, Sync looks for new versions in your fork. Take it away to come back to the original ones.

## 1. Write what is wrong, where it is wrong

In Math Lab, write on the scratch paper of the card, like any other working: "I don't know what *m* is here", "too easy", "the handle is too small", "this 7 is read as a 1". A few words are enough, as the card is known. Draw an arrow, circle something. To say more, add a page.

In the Playground, the page says what you drew, and its log what each network answered.

Then open **Sync** and send your notes. Nothing leaves the Kobo before you tap.

## 2. Read it on your computer

```bash
git clone https://github.com/your-name/kobo-notes.git
```

```bash
tools/ink2svg.py build/notes ../kobo-notes/mathlab/ink
```

Each page becomes a picture, named after the card it was written on:

| Picture | Written on | To change |
|---|---|---|
| `ideas/slope/place-p1.svg` | the card `place` of the lesson `slope` | `== lab place` in `apps/math/content/courses/ideas/slope.lesson` |
| `school-courses/lines/3-p1.svg` | the third card of `lines`, which has no name | the third `==` of `school-courses/lines.lesson` |

Next to `ink/`, two files tell what the remarks do not:

- `attempts.log` has a line per answer: the card, right or wrong, the time, the hints. Many tries on one card mean that the lesson before it does not do its work. No miss at all means that it is too easy.
- `mathlab.log` has what the recognisers read, and how long they took.

An AI assistant can do this reading with you, and propose the changes: give it a clone of your fork, these pictures and `attempts.log`. What you give it leaves your computer, so look at the pictures first and leave out what is personal.

## 3. Change it

| Your remark is about | Look at |
|---|---|
| A lesson, an exercise, a hint, a translation | `apps/math/content/courses/`, no C needed: [content-format.md](content-format.md), [pedagogy.md](pedagogy.md) |
| An interactive problem | `apps/math/src/lab/`: [architecture.md](architecture.md#interactive-exercises) |
| The screens of Math Lab | `apps/math/src/app/` |
| The pens, the lasso, the pages | `core/src/paper/`, `core/src/ink/`, for every app |
| Your handwriting is misread | Below |
| Something no app does | A new app: the [minimal app](../README.md#a-minimal-app), and [what a package needs](sync.md#publishing-a-version) |

```bash
make check
```

checks the lessons and

```bash
make preview
```

draws every card in `build/preview/`, so that you see the change without a Kobo. Before you go on, run all the tests:

```bash
make -j4 test
```

**When it is your hand that is misread**, no code will help: the networks learnt from other people. [tools/personal](../tools/personal/README.md) teaches them yours, from the very pages Sync has sent. The new models go in the private repository, in `training/models/`, and Sync brings them to the Kobo. They never go in the fork.

## 4. Put it on the Kobo

1. Say what is new in `releases/`, in a file with a new version: `releases/mathlab-v0.4.1.md` for Math Lab, `releases/v0.4.1.md` for inkapp itself. Copy the last one for its shape. Only the apps you changed need one.
2. Commit, and push to `main` of your fork.
3. On GitHub, **Actions > release > Run workflow**. It tests, builds and publishes. The first time, it also builds ExecuTorch, which is long; it is kept for the next ones.
4. On the Kobo, open **Sync**: your version is there. If it does not start, the version before comes back by itself. If you do not like it, **Go back**.

Without waiting for GitHub, `make package` builds the same thing on your computer, to copy over USB ([building.md](building.md)).

## 5. Give it back

If it could serve others, open a pull request from a branch with that change alone ([CONTRIBUTING.md](../CONTRIBUTING.md)). To keep up with the original, **Sync fork** on GitHub takes what is new there.

## What must stay private

- **Your pages, logs, answers and models**: in the private repository only. `.gitignore` cannot guess where you put them, so keep the two clones in different folders and look at `git status` before a commit.
- **The token**: on the Kobo only. It opens your notes to whoever has it. If the Kobo is lost, delete it on GitHub.
- **The system trace** (`.adds/inkapp-trace`): it names the books you open. Sync never sends it.
- In a pull request or an issue, describe the problem in words, or write a fresh page that shows it.
