#!/bin/sh
# The Kobo packages in build/kobo: static ARM binaries and, with "executorch",
# the models. With qemu-arm there too, the networks run: ExecuTorch against the
# C network, the reader of text on a word drawn here, and the networks of the
# Playground on what is drawn on its page.
#
#   tests/check_package.sh [executorch]      after "make package"
set -e
cd "$(dirname "$0")/.."
K=build/kobo
for b in mathlab-bin playground-bin chess-bin launcher-bin sync-bin inkapp-sync inkapp-traced; do
	file "$K/$b" | grep -q "ARM, EABI5.*statically linked" || { echo "package: $b is not a static ARM binary"; exit 1; }
done
# apps made with the kit, the examples among them, when they were built
for D in $K/packages/hello $K/packages/reader; do
	[ -d "$D" ] || continue
	ID=$(basename "$D") A=$D/.adds/inkapp/$(basename "$D")
	file "$A/$ID-bin" | grep -q "ARM, EABI5.*statically linked" && sh -n "$A/$ID.sh" && [ -s "$A/app.txt" ] || { echo "package: $ID is not complete"; exit 1; }
done
for p in inkapp inkapp/handwriting mathlab inkapp/chess inkapp/playground; do
	D=$K/.adds/$p
	[ -s "$D/version.txt" ] && [ -s "$D/app.txt" ] || { echo "package: $D is not complete"; exit 1; }
	(cd "$D" && tr '\n' '\0' < files.txt | xargs -0 ls > /dev/null) || { echo "package: $D lacks files of its list"; exit 1; }
done
M=$K/.adds/inkapp/handwriting
[ "$1" = executorch ] || exit 0

for m in math.pte text.pte reader.pte LICENSES-executorch.txt; do
	[ -s "$M/$m" ] || { echo "package: no $m"; exit 1; }
done
for b in mathlab-bin playground-bin $([ ! -f $K/reader-bin ] || echo reader-bin); do
	grep -q "ExecuTorch backend" "$K/$b" || { echo "package: $b has no ExecuTorch"; exit 1; }
done
QEMU=$(command -v qemu-arm || command -v qemu-arm-static) || { echo "package: no qemu-arm, networks not run"; exit 0; }
"$QEMU" "$K/models-test" "$M"

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
python3 - "$TMP/hello.bin" << 'PY'
import struct, sys
# capitals on a 60 x 100 grid, 80 apart; strokes with a point every few units
letters = {"H": [[(0, 0), (0, 100)], [(60, 0), (60, 100)], [(0, 50), (60, 50)]],
           "E": [[(60, 0), (0, 0), (0, 100), (60, 100)], [(0, 50), (45, 50)]],
           "L": [[(0, 0), (0, 100), (55, 100)]],
           "O": [[(30, 0), (8, 15), (0, 50), (8, 85), (30, 100), (52, 85), (60, 50), (52, 15), (30, 0)]]}
word, strokes = "HELLO", []
for at, c in enumerate(word):
    for corners in letters[c]:
        pts = [corners[0]]
        for (a, b), (x, y) in zip(corners, corners[1:]):
            pts += [(a + (x - a) * k / 10, b + (y - b) * k / 10) for k in range(1, 11)]
        strokes.append([(100 + 80 * at + x, 200 + y) for x, y in pts])
with open(sys.argv[1], "wb") as f:
    f.write(struct.pack("i", len(word)) + word.encode() + struct.pack("i", len(strokes)))
    for s in strokes:
        f.write(struct.pack("i", len(s)) + b"".join(struct.pack("ff", *p) for p in s))
PY
for lang in fr en; do
	"$QEMU" "$K/models-test" "$M" $lang "$TMP/hello.bin" > "$TMP/out" 2> "$TMP/log" || { cat "$TMP/log"; exit 1; }
	cat "$TMP/log" "$TMP/out"
	cut -f2 "$TMP/out" | grep -qi "^hello$" || { echo "package: the reader does not read HELLO ($lang)"; exit 1; }
	grep -q "recognition: reader, " "$TMP/log" || { echo "package: the reader did not run ($lang)"; exit 1; }
done

# the Playground as it is in the package, with the simulator's screen and pen
P=$TMP/playground
cp -R "$K/.adds/inkapp/playground" "$P"
play() { "$QEMU" "$K/playground-sim" --root "$P" --fonts core/assets/fonts --reading "$M" --data "$P/data" --sim "$1" --shots "${SHOTS:-$TMP}" 2> "$TMP/log" || { cat "$TMP/log"; echo "package: the Playground stopped"; exit 1; }; }
expect() { grep -q "$1" "$TMP/log" || { cat "$TMP/log"; echo "package: $2"; exit 1; }; }
play tests/sim/networks.txt
grep "model .* ms" "$TMP/log"
expect "model digits-cnn: 2 " "digits-cnn does not see a 2"
expect "model digits-mlp: 2 " "digits-mlp does not see a 2"
expect "model sketch: umbrella " "sketch does not see an umbrella"
expect "model sketch-int8: umbrella " "sketch-int8 does not see an umbrella"
expect 'model formula: "x+1" with ExecuTorch' "the formula is not read with ExecuTorch"
# networks of one's own: a good one, one without its names, one cut short, one that is not a program
rm -r "$P/models" "$P/data"
for m in a-good b-names c-short d-text; do mkdir -p "$P/mine/$m" && cp apps/playground/models/digits-mlp/* "$P/mine/$m/" && echo "name=$m" > "$P/mine/$m/model.txt"; done
rm "$P/mine/b-names/labels.txt"
head -c 50000 apps/playground/models/digits-mlp/model.pte > "$P/mine/c-short/model.pte"
echo "not a program" > "$P/mine/d-text/model.pte"
play tests/sim/own-networks.txt
grep "model [a-d]-" "$TMP/log"
expect "model a-good: 1 " "a network of one's own does not run"
expect "model b-names: It gives 10 scores" "missing names not reported"
expect "model c-short: model.pte is not a program" "a network cut short is not reported"
expect "model d-text: model.pte is not a program" "a file that is not a program is not reported"
echo "package OK: the networks of handwriting and of the Playground run"
