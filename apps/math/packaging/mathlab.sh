#!/bin/sh
# Launch Math Lab on a Kobo, on top of the stock interface (Nickel).
# Call this script from your launcher or from a NickelMenu entry:
#   menu_item :main :Math Lab :cmd_spawn :quiet :exec /mnt/onboard/.adds/mathlab/mathlab.sh
# --debug starts the debug version (inkapp/debug.sh).
#
# Nickel keeps running: pausing it would let its freeze watchdog reboot the
# Kobo. Instead the app repaints whatever Nickel draws over it.
DIR="$(cd "$(dirname "$0")" && pwd)"
# first starts after an update (apps/sync/packaging/trial.sh)
ADDS="$(dirname "$DIR")" APP=mathlab
[ -f "$ADDS/inkapp/sync/trial.sh" ] && . "$ADDS/inkapp/sync/trial.sh"
mkdir -p "$DIR/data"
# Math Workbook, the app Math Lab replaces, may still be in .adds/mathbook, with
# notes and progress. Take over what is new there, at the first start and each
# time it has been used since. It is only read, and nothing here is overwritten:
# a card written on in both apps keeps the page of Math Lab. Its progress goes
# to import.txt, which the app merges with its own.
OLD="$DIR/../mathbook/data" MARK="$DIR/data/imported"
if [ -e "$OLD/progress.txt" ] && { [ ! -e "$MARK" ] || [ "$OLD/progress.txt" -nt "$MARK" ]; }; then
	OK=1
	for F in settings.txt notebook.txt; do
		[ -e "$OLD/$F" ] && [ ! -e "$DIR/data/$F" ] && cp "$OLD/$F" "$DIR/data/$F"
	done
	for D in ink runs; do
		[ -d "$OLD/$D" ] || continue
		(cd "$OLD/$D" && find . -type f) | while IFS= read -r F; do
			TO="$DIR/data/$D/${F#./}"
			[ -e "$TO" ] && continue
			mkdir -p "${TO%/*}" && cp "$OLD/$D/${F#./}" "$TO.tmp" && mv "$TO.tmp" "$TO" || exit 1
		done || OK=0
	done
	cp "$OLD/progress.txt" "$DIR/data/import.tmp" && mv "$DIR/data/import.tmp" "$DIR/data/import.txt" || OK=0
	[ "$OK" = 1 ] && : > "$MARK" # not whole: again at the next start
	echo "$(date '+%Y-%m-%d %H:%M:%S') Math Workbook taken over (complete: $OK)" >> "$DIR/data/launch.log"
fi
[ -f "$ADDS/inkapp/debug.sh" ] && . "$ADDS/inkapp/debug.sh"
# The handwriting models are a package of their own. Until it is installed,
# those that came with Math Lab 0.3 serve; then they go.
MODELS="$ADDS/inkapp/handwriting"
if [ ! -e "$MODELS/version.txt" ]; then
	MODELS="$DIR/models"
elif [ -d "$DIR/models" ]; then
	[ -d "$DIR/models/mine" ] && [ ! -e "$MODELS/mine" ] && mv "$DIR/models/mine" "$MODELS/mine"
	rm -f "$DIR"/models/*.seq "$DIR"/models/*.pte "$DIR"/models/*.txt "$DIR"/models/*.md
	rmdir "$DIR/models" 2> /dev/null
fi
exec "$DIR/mathlab-bin" --root "$DIR" --fonts "$ADDS/inkapp/fonts" --models "$MODELS" --settings "$ADDS/inkapp/data/settings.txt" >> "$DIR/data/launch.log" 2>&1
