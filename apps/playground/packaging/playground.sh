#!/bin/sh
# Start the Playground on a Kobo. Run from inkapp.sh (the launcher), or alone:
#   menu_item :main :Playground :cmd_spawn :quiet :exec /mnt/onboard/.adds/inkapp/playground/playground.sh
# --debug starts the debug version (../debug.sh).
DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(dirname "$DIR")" # fonts and handwriting models are shared
# first starts after an update (apps/sync/packaging/trial.sh)
ADDS="$(dirname "$ROOT")" APP=playground
[ -f "$ROOT/sync/trial.sh" ] && . "$ROOT/sync/trial.sh"
mkdir -p "$DIR/data"
[ -f "$ROOT/debug.sh" ] && . "$ROOT/debug.sh"
SPEAK=en
grep -q '^lang fr' "$ADDS/mathlab/data/settings.txt" 2> /dev/null && SPEAK=fr
exec "$DIR/playground-bin" --root "$DIR" --fonts "$ROOT/fonts" --reading "$ROOT/handwriting" --data "$DIR/data" --lang "$SPEAK" >> "$DIR/data/launch.log" 2>&1
