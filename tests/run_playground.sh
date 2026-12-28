#!/bin/sh
# Runs the Playground in the headless simulator, without ExecuTorch.
# tests/check_package.sh runs its networks, with the ARM build.
# usage: tests/run_playground.sh [SHOTS_DIR]
set -e
SHOTS="${1:-build/shots-playground}"
mkdir -p "$SHOTS"
rm -f "$SHOTS"/*.png
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
cp -R apps/playground/models "$TMP/models"
play() { # SCRIPT [OPTION...]
	S=$1 && shift
	build/host/playground --root "$TMP" --fonts core/assets/fonts --reading core/models --data "$TMP/data" --sim "$S" --shots "$SHOTS" "$@" 2> "$TMP/log" || { cat "$TMP/log"; exit 1; }
}
expect() { grep -q "$1" "$TMP/log" || { cat "$TMP/log"; echo "playground: $2"; exit 1; }; }

play tests/sim/playground.txt
expect 'started: 7 models' "not its 3 readers and 4 networks"
expect 'model formula: "x+1" with C' "x+1 not read"
expect 'model formula: "[xX]+1+1" with C' "what was added is not read by itself"
expect 'model text: "HELLO" with C' "HELLO not read"
[ "$(grep -c "model text: " "$TMP/log")" = 1 ] || { echo "playground: text read without its button"; exit 1; }
[ "$(grep -c 'model formula: "[xX]+1+1"' "$TMP/log")" = 2 ] || { echo "playground: the first page did not come back"; exit 1; }

# the next start finds the pages and the model where they were; French has its own names
grep -q "^model formula" "$TMP/data/settings.txt" && [ -s "$TMP/data/page.ink" ] || { echo "playground: nothing saved"; exit 1; }
printf 'wait 900\nwait 900\nshot 08-french\n' > "$TMP/again.txt"
printf 'lang fr\npaper squares\n' > "$TMP/settings.txt"
play "$TMP/again.txt" --settings "$TMP/settings.txt"
expect 'model formula: "[xX]+1+1" with C' "the page or the model was not found again"

# networks of one's own: more names than two lines can hold, and folders that are not one
for i in 1 2 3 4 5 6 7 8; do
	mkdir -p "$TMP/mine/own-$i" && cp "$TMP/models/digits-mlp/model.pte" "$TMP/mine/own-$i/"
	echo "name=A network of my own $i" > "$TMP/mine/own-$i/model.txt"
done
mkdir -p "$TMP/mine/empty" "$TMP/mine/bare" && touch "$TMP/mine/note.txt" && echo "not a program" > "$TMP/mine/bare/model.pte"
printf 'shot 09-many\ntap 1190 278\nshot 10-more\ntap 200 180\nshot 11-own\n' > "$TMP/own.txt"
play "$TMP/own.txt"
expect 'started: 16 models' "not the 9 networks of the owner"
expect 'model own-' "a network on the second screen of names cannot be chosen"
echo "playground OK: formula and text read, pages and model kept, own networks listed"
