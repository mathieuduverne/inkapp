# Sync

Over Wi-Fi, and only when you tap:

- **My notes**: your notes, answers, progress and the apps' logs go to a **private** GitHub repository of yours. The same tap fetches the models trained on your own handwriting, if there are any.
- **Apps**: choose the apps you want. Each has its own version: see what a new one changes, download it, install it when you want, go back to an older one, or remove the app.

Opening Sync only looks up what is published. Without a key, nothing can be sent and the updates still work.

Sync has its own place at the bottom of the inkapp list, which names the update when there is one. It speaks English or French, as chosen in the [Settings](settings.md).

## Set it up

1. Create a private repository on GitHub, with a README so that it has a first commit.
2. Create a [fine-grained token](https://github.com/settings/personal-access-tokens/new): **Only select repositories**, that repository alone, and the permission **Contents: Read and write**. Nothing else.
3. On the Kobo drive, create `.adds/inkapp/sync/data/config.txt`:

   ```
   repo=your-name/your-private-repository
   token=github_pat_...
   ```

4. Add these lines to `.adds/nm/inkapp`, so that the Kobo menu turns Wi-Fi on and then opens Sync:

   ```
   menu_item :main :Sync :nickel_wifi :autoconnect
   chain_success :cmd_spawn :quiet :exec /mnt/onboard/.adds/inkapp/sync/sync.sh
   ```

Anyone who plugs in the Kobo can read the token. That is why it must open one repository only. If the Kobo is lost, delete the token on GitHub.

From the inkapp list, Sync cannot turn Wi-Fi on: only Nickel does that, and we leave the Wi-Fi chip to it.

## What is sent

| On the Kobo | In the repository |
|---|---|
| `.adds/mathlab/data/` | `mathlab/`: `ink/` (what you wrote under each card), `attempts.log`, `progress.txt`, `mastery.txt`, `runs/`, `readings.txt` (the strokes of each conversion and what was read), settings and logs |
| `.adds/mathbook/data/` | `mathbook/`: the same, for the old Math Workbook if it is still there |
| `.adds/inkapp/<app>/data/` | `<app>/`: `chess/`, `playground/` and any other app |
| `.adds/inkapp/data/` | `inkapp/` |

Only files that changed are sent, in one commit. A file deleted on the Kobo stays in the repository. Of a long log, the last megabyte is sent.

Never sent: the token, and the system trace (`.adds/inkapp-trace`), which names the books you open. Sync refuses to send anything to a public repository.

To read the notes, turn them into pictures:

```bash
tools/ink2svg.py build/notes path/to/private-repository/mathlab/ink
```

`ideas/slope/2-p1.svg` is page 1 of what was written under card `2` of the lesson `slope`. The ink files keep the pen's points and pressure, so they can also serve as training data later.

## Your handwriting models

Models trained on your hand ([tools/personal](../tools/personal/README.md)) go in the folder `training/models/` of the private repository, on its main branch: `math.seq`, `math.pte`, `line.pte`, `line-fr.pte`. After sending the notes, Sync makes `.adds/inkapp/handwriting/mine/` the same as that folder:

- only files that changed are downloaded, and checked against the name git gives to their content;
- they are used together, once all have arrived, the next time Math Lab opens;
- a model removed from the folder is removed from the Kobo, and Math Lab goes back to the general one. If the folder does not exist, nothing is touched.

They never go through a release: the releases are public.

## Packages

Everything comes in packages, each with its own version and its own releases:

| Package | Folder in `.adds/` | What it is |
|---|---|---|
| `inkapp` | `inkapp/` | the list, Sync, the fonts and the debug tools; the only one that is always there |
| `mathlab` | `mathlab/` | Math Lab |
| `handwriting` | `inkapp/handwriting/` | the networks that read handwriting, used by the apps that need them |
| `chess` | `inkapp/chess/` | Chess |
| `playground` | `inkapp/playground/` | the Playground; the networks of its owner in `mine/` ([playground.md](playground.md)) |

A package is a folder with:

- `app.txt`, lines `key=value`: `name`, `icon` (one character) and `about`; `name-fr` and `about-fr`; `core`, the oldest inkapp it works with; `with`, a package it works better with;
- `ID.sh`, which starts it. A package without one, such as `handwriting`, is not in the list;
- `version.txt` and `files.txt` (its files, one per line), written by `tools/pack.sh`;
- `data/`, made by the app for what it saves. No update touches it, and removing the app keeps it.

`core/src/util/apps.h` and `apps/sync/helper/packages.go` hold these rules.

## How an update works

Like the updates of a phone, in separate steps. Until you install, everything is in `.adds/.inkapp-update-<app>/` (`.adds/.inkapp-update/` for inkapp itself).

1. **Look.** Sync reads the releases on GitHub and shows the last six versions of each package. Drafts and pre-releases are not shown. For each: its date, its size, and what is new, in your language.
2. **Download.** It goes on in the background when you leave Sync, and stops for a USB cable or when you pause it. A lost connection is tried again for ten minutes without progress. It always starts again where it stopped. While Sync is open, the Kobo does not go to sleep during a download.
3. **Check.** The package must have the SHA-256 that GitHub gives. It is unpacked next to the apps: only files of its own folder are accepted, and nothing under a `data/` folder. Checksums detect damage; they do not protect against someone who controls the GitHub account, as the packages are not signed.
4. **Install.** The unpacked files are checked again, then each one replaces the old one by a rename, `version.txt` last. Files the new version no longer has are put away. If the Kobo stops halfway, the next start of that app finishes the job.
5. **Trial.** An app must show its screen once after an update. If it has not after two starts, the third puts its previous version back (`apps/sync/packaging/trial.sh`), and Sync says so. The other apps are not concerned. An app that starts but misbehaves is for you to judge: **Other versions**, then **Go back**.

The replaced files stay in `old/` for **Go back**. Any published version can also be downloaded again.

Kobo's own system is never touched. If nothing starts any more, copy the package `inkapp` over USB.

An update needs about five times the size of the package in free space. `handwriting` is the large one (about 60 MB), as it holds the readers of text ([executorch.md](executorch.md)).

## Publishing a version

1. Write what is new for the reader in `releases/TAG.md`, under `## English` and `## Français`: short lines, one per change. The tag is `v0.4.0` for inkapp itself and `chess-v0.4.0` for an app. An app that uses something new of inkapp asks for it with `core=` in its `app.txt`.
2. On GitHub, open **Actions > release > Run workflow**. It tests and builds what is on `main`, then publishes the newest version of each package in `releases/` that is not out yet (`tools/unpublished.sh` lists them). There is nothing to type.

A new app needs a folder with the files above, a target `package-ID` in the `Makefile`, its id in `PACKAGES`, and its notes. The ids `sync`, `fonts` and `data` are taken.

To follow another repository, such as your fork, add `app=your-name/inkapp` to `config.txt` on the Kobo. [improve.md](improve.md) goes through the whole way.

## Code

`apps/sync/src/sync.c` draws the screen. `apps/sync/helper/` (Go) does the work, one run per action, detached from the screen: it writes what it is doing to a small file in `/tmp/inkapp-sync`, which the screen reads once a second, and a lock tells whether it is still running. It runs from `/tmp` and never keeps a file of the storage open, so that Nickel can share it over USB. `make test-sync` tests the helper against a fake GitHub, the screen with a stand-in for the helper, and the trial of a new version with the real one.
