#!/bin/sh
# Start Chess on a Kobo. Run from inkapp.sh (the launcher), or alone:
#   menu_item :main :Chess :cmd_spawn :quiet :exec /mnt/onboard/.adds/inkapp/chess/chess.sh
# --debug starts the debug version (../debug.sh).
DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(dirname "$DIR")" # fonts are shared: ROOT/fonts
# first starts after an update (apps/sync/packaging/trial.sh)
ADDS="$(dirname "$ROOT")" APP=chess
[ -f "$ROOT/sync/trial.sh" ] && . "$ROOT/sync/trial.sh"
mkdir -p "$DIR/data"
[ -f "$ROOT/debug.sh" ] && . "$ROOT/debug.sh"
exec "$DIR/chess-bin" --root "$ROOT" --data "$DIR/data" --settings "$ROOT/data/settings.txt" >> "$DIR/data/launch.log" 2>&1
