#!/bin/sh
# The examples and the ways a new app begins (docs/your-app.md): their scripts
# run, what they save comes back, the simulator answers a browser, and an app
# made by "make new" builds as it is.
set -e
cd "$(dirname "$0")/.."
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
no() { echo "examples: $*"; exit 1; }

for ID in hello reader; do
	tools/try-app.sh "$ID" shot > "$TMP/$ID.log" 2>&1 || { cat "$TMP/$ID.log"; no "$ID stopped"; }
	[ "$(ls "build/shots-$ID" | wc -l)" -ge 2 ] || no "$ID: no pictures"
done
grep -q 'read ".*" and x+1 with C' "$TMP/reader.log" || { cat "$TMP/reader.log"; no "x + 1 is not read"; }

# the count is saved, and found again
R=build/play/root
for N in 1 2; do
	printf 'tap 632 370\n' > "$TMP/tap.txt"
	build/host/hello --root "$R" --data "$TMP/hello" --sim "$TMP/tap.txt" --shots "$TMP" 2> /dev/null
	[ "$(cat "$TMP/hello/count.txt")" = "$N" ] || no "hello counted $(cat "$TMP/hello/count.txt"), not $N"
done

# in a browser: the page, the picture (16 bytes, then 1264 x 1680), three taps, the cross
if command -v curl > /dev/null; then
	PORT=$((20000 + $$ % 20000)) URL=http://127.0.0.1
	timeout 30 build/host/hello --root "$R" --data "$TMP/live" --live "$PORT" 2> "$TMP/live.log" &
	get() { curl -s --noproxy 127.0.0.1 --retry 20 --retry-connrefused --retry-delay 1 -m 20 "$@"; }
	get "$URL:$PORT/" | grep -q "<canvas" || { cat "$TMP/live.log"; no "no page"; }
	[ "$(get "$URL:$PORT/screen?0" | wc -c)" = $((16 + 1264 * 1680)) ] || no "the picture has not its size"
	printf '4 632 370 160 0\n6 632 370 0 0\n4 632 370 160 0\n6 632 370 0 0\n4 1185 75 160 0\n6 1185 75 0 0\n' > "$TMP/events"
	get --data-binary "@$TMP/events" "$URL:$PORT/events"
	wait $! || { cat "$TMP/live.log"; no "did not close"; }
	[ "$(cat "$TMP/live/count.txt")" = 2 ] || no "the taps of the browser are lost"
fi

# a new app builds without a change; names that cannot be are refused
for FROM in hello reader; do
	tools/new-app.sh "my-$FROM" "$FROM" "$TMP/apps" > /dev/null
	grep -q "^name=My $FROM$" "$TMP/apps/my-$FROM/app.txt" && grep -q "\"my-$FROM\"" "$TMP/apps/my-$FROM/src/my-$FROM.c" || no "my-$FROM kept the name of the example"
	${CC:-cc} -std=c11 -D_GNU_SOURCE -Wall -Werror -Icore/src -DMB_SIM -o "$TMP/my-$FROM" "$TMP/apps/my-$FROM/src/my-$FROM.c" \
		core/src/platform/sim/sim.c build/host/libinkapp-core.a -lm || no "my-$FROM does not build"
done
for ID in Hello x sync hello my-hello; do
	tools/new-app.sh "$ID" hello "$TMP/apps" > /dev/null && no "$ID was accepted as a name"
done
echo "examples OK: hello and reader run, also in a browser, and new apps build"
