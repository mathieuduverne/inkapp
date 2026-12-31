#!/bin/sh
# Starts an app made with the kit (core/src/kit) on a Kobo: make package-ID
# copies this file as ID.sh, and the name says which one. Run from inkapp.sh
# (the list), or alone, from NickelMenu.
# --debug starts the debug version (../debug.sh).
DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(dirname "$DIR")" # fonts and handwriting models are shared
ADDS="$(dirname "$ROOT")" APP="$(basename "$0" .sh)"
# first starts after an update (apps/sync/packaging/trial.sh)
[ -f "$ROOT/sync/trial.sh" ] && . "$ROOT/sync/trial.sh"
mkdir -p "$DIR/data"
[ -f "$ROOT/debug.sh" ] && . "$ROOT/debug.sh"
exec "$DIR/$APP-bin" --root "$ROOT" --data "$DIR/data" --settings "$ROOT/data/settings.txt" >> "$DIR/data/launch.log" 2>&1
