#!/bin/sh
# The Sync screen on a fake Kobo, through its start script, with a stand-in
# for the network helper (which has its own tests, in Go); the first starts
# after an update, with the real helper; and ink2svg.py.
# usage: tests/run_sync.sh [SHOTS_DIR]
set -e
mkdir -p "${1:-build/shots-sync}"
SHOTS=$(cd "${1:-build/shots-sync}" && pwd)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
ADDS="$TMP/.adds" APP="$TMP/.adds/inkapp" UPD="$TMP/.adds/.inkapp-update"
mkdir -p "$APP/sync/data" "$ADDS/mathlab/data"
ln -s "$(pwd)/core/assets/fonts" "$APP/fonts"
cp apps/sync/packaging/sync.sh apps/sync/packaging/trial.sh "$APP/sync/"
cp build/host/sync "$APP/sync/sync-bin"
echo v0.4.0 > "$APP/version.txt"
echo "lang fr" > "$ADDS/mathlab/data/settings.txt"
export INKAPP_SYNC_RUN="$TMP/run" FAKE="$TMP" TZ=UTC
# Math Lab as version 0.3 left it; the handwriting package is not there yet
echo "echo mathlab" > "$ADDS/mathlab/mathlab.sh"
MATH="$ADDS/.inkapp-update-mathlab"
# The stand-in: notes the call, then does what the real one would leave behind.
cat > "$APP/sync/inkapp-sync" << 'H'
#!/bin/sh
VERB=$1 RUN="$FAKE/run"
ID=$(echo "$*" | sed -n 's/.*--app \([a-z]*\).*/\1/p') VERSION=$(echo "$*" | sed -n 's/.*--version //p')
ADDS="$FAKE/.adds" UPD="$FAKE/.adds/.inkapp-update-$ID" AT="$ID"
[ "$ID" = inkapp ] && UPD="$FAKE/.adds/.inkapp-update"
[ "$ID" = inkapp ] || [ "$ID" = mathlab ] || AT="inkapp/$ID"
echo "$VERB $ID $VERSION" >> "$FAKE/calls"
echo $$ > "$RUN/$VERB.pid"
case $VERB in
check)
	[ -f "$FAKE/offline" ] && echo "fail wifi" > "$RUN/check" && exit 1
	cp "$FAKE/store.txt" "$ADDS/inkapp/sync/data/store.txt" ;;
send)
	[ -f "$FAKE/models" ] && echo "models 45" > "$RUN/send" && exec sleep 4
	echo "ok 12 new" > "$RUN/send"; exit ;;
get)
	mkdir -p "$UPD/part" && echo "$VERSION 1000 x" > "$UPD/part/package"
	if [ ! -f "$FAKE/fast" ]; then
		head -c 455 /dev/zero > "$UPD/part/zip"
		echo "run $ID $VERSION 45" > "$RUN/get"
		exec sleep 20
	fi
	rm -r "$UPD/part"; echo "$VERSION" > "$UPD/downloaded" ;;
erase) rm -rf "$UPD/part" "$UPD/downloaded" ;;
install)
	mkdir -p "$UPD/old/$AT" "$ADDS/$AT"; mv "$ADDS/$AT/version.txt" "$UPD/old/$AT/"; mv "$UPD/downloaded" "$ADDS/$AT/version.txt" ;;
undo) mv "$UPD/old/$AT/version.txt" "$ADDS/$AT/version.txt" ;;
remove) rm "$ADDS/$AT/version.txt" "$ADDS/$AT/$ID.sh" ;;
esac
echo "ok x" > "$RUN/$VERB"
H
chmod +x "$APP/sync/inkapp-sync"
cat > "$TMP/store.txt" << 'H'
@ inkapp
name=inkapp
about=The list of apps, Sync, and what the apps share
about-fr=La liste des apps, Synchroniser, et ce que les apps partagent
= v0.5.0 2026-12-29 11100352 -
en Quicker start
fr Démarrage plus rapide
= v0.4.0 2026-12-27 11100352 -
* First
@ chess
name=Chess
about=Two players, or against a bot with six levels
about-fr=À deux, ou contre un robot à six niveaux
= v0.4.0 2026-12-27 1100352 v0.4.0
* First
@ handwriting
name=Handwriting
about=The networks that read formulas, French and English
about-fr=Les réseaux qui lisent les formules, le français et l'anglais
= v0.1.0 2026-12-27 61100352 v0.4.0
* First
@ mathlab
name=Math Lab
about=Ideas to play with, and full courses
about-fr=Des idées à manipuler et des cours complets
with=handwriting
= v0.6.0 2026-12-29 8100352 v0.5.0
en Needs the new inkapp
fr Demande le nouvel inkapp
= v0.5.0 2026-12-28 8100352 v0.4.0
en Faster pen
fr Stylo plus rapide, sans aucun retard même quand on écrit très vite sur une page déjà pleine
* PR 70
H
run() { printf "$1" > "$TMP/s.txt"; sh "$APP/sync/sync.sh" --wait-helper --sim "$TMP/s.txt" --shots "$SHOTS" || { cat "$APP/sync/data/launch.log" "$APP/sync/data/sync.log"; echo "sync: failed"; exit 1; }; }
bad() { cat "$TMP/calls" "$APP/sync/data/sync.log"; echo "sync: $1"; exit 1; }
calls() { [ "$(tr -s '\n ' ';;' < "$TMP/calls")" = "$1" ] || bad "expected the calls $1"; : > "$TMP/calls"; }
MATHLAB='tap 600 1140' HANDWRITING='tap 600 1020' INKAPP='tap 600 780' MAIN='tap 632 1320' VERSIONS='tap 330 1605' REMOVE='tap 930 1605' SECOND='tap 600 370'

# opening it only looks for versions; the notes leave on a tap
run 'shot sync-1-main\ntap 1000 300\nwait 1\nshot sync-2-sent\n'
calls "check;inkapp;send;inkapp;"
touch "$TMP/models"
run 'tap 1000 300\nshot sync-2-models\n'
rm "$TMP/models"
calls "check;inkapp;send;inkapp;"
# the newest Math Lab needs a newer inkapp: it cannot be downloaded, the one before can
run "$MATHLAB\nshot sync-3-too-old\n$MAIN\n"
calls "check;inkapp;"
run "$MATHLAB\n$VERSIONS\nshot sync-3-versions\n$SECOND\nshot sync-3-version\n$MAIN\nwait 1000\nshot sync-4-downloading\n"
calls "check;inkapp;get;mathlab;v0.5.0;"
flock -n "$TMP/run/get.lock" true && bad "the download stopped with the screen"
# leaving goes on with it; come back and pause it
run "shot sync-5-back\n$HANDWRITING\nshot sync-5-another\ntap 75 75\n$MATHLAB\n$VERSIONS\n$SECOND\n$MAIN\nshot sync-6-paused\n"
flock -n "$TMP/run/get.lock" true || bad "the download was not paused"
[ -f "$MATH/part/zip" ] || bad "pausing lost the download"
calls "check;inkapp;"
# finish it: nothing is installed until asked
touch "$TMP/fast"
run "$MATHLAB\n$VERSIONS\n$SECOND\n$MAIN\nwait 1000\nshot sync-7-ready\n"
[ ! -e "$ADDS/mathlab/version.txt" ] || bad "installed without being asked"
run "$MATHLAB\n$VERSIONS\n$SECOND\n$MAIN\nwait 1000\nshot sync-8-installed\n"
[ "$(cat "$ADDS/mathlab/version.txt")" = v0.5.0 ] || bad "Math Lab not installed"
# a new app; and taking one off, which asks twice
run "$HANDWRITING\nshot sync-8-new\n$MAIN\nwait 1000\n$MAIN\nwait 1000\n"
[ "$(cat "$APP/handwriting/version.txt")" = v0.1.0 ] || bad "handwriting not installed"
run "$MATHLAB\n$REMOVE\nshot sync-8-remove\ntap 600 600\n$REMOVE\n"
[ -e "$ADDS/mathlab/version.txt" ] || bad "removed at the first tap"
run "$MATHLAB\n$REMOVE\n$REMOVE\nshot sync-8-removed\n"
[ ! -e "$ADDS/mathlab/version.txt" ] && [ -e "$ADDS/mathlab/data/settings.txt" ] || bad "not removed"
# inkapp itself: the screen starts again on the new version
grep -q "closed (10)" "$APP/sync/data/sync.log" && bad "started again for an app"
run "$INKAPP\n$MAIN\nwait 1000\n$MAIN\nwait 1000\n"
grep -q "closed (10)" "$APP/sync/data/sync.log" || bad "did not start again after installing"
[ "$(cat "$APP/version.txt")" = v0.5.0 ] || bad "not installed"
rm "$ADDS/mathlab/data/settings.txt"
: > "$TMP/calls"
# no Wi-Fi: what was seen stays; and going back
touch "$TMP/offline"
run 'shot sync-9-no-wifi\n'
run "$INKAPP\n$VERSIONS\nshot sync-9-versions\ntap 632 1580\nwait 1000\n"
[ "$(cat "$APP/version.txt")" = v0.4.0 ] || bad "did not go back"

# more packages than lines one can tap: a second page
cp "$TMP/store.txt" "$TMP/few.txt" && rm "$TMP/offline" && : > "$TMP/calls"
for I in a b c d e f g h; do printf '@ more-%s\nname=More %s\nabout=One more\n= v0.1.0 2026-12-30 1100352 v0.4.0\n* First\n' $I $I; done >> "$TMP/store.txt"
run 'shot sync-10-pages\ntap 797 1618\nshot sync-10-page-2\ntap 600 770\nshot sync-10-more\ntap 632 1320\nwait 1000\n'
grep -q "^get more" "$TMP/calls" || bad "nothing opens on the second page"
mv "$TMP/few.txt" "$TMP/store.txt"

# The first starts after an update (trial.sh), with the real helper
(cd apps/sync/helper && ${GO:-go} build -o "$TMP/helper" .)
X="$APP/xx" UPX="$ADDS/.inkapp-update-xx"
fresh() { # version 2 of the app "xx" is in place, version 1 in old/
	rm -rf "$UPD" "$UPX" "$X" && mkdir -p "$UPX/old/inkapp/xx" "$X"
	cp "$TMP/helper" "$APP/sync/inkapp-sync"
	echo v0.1.0 > "$UPX/old/inkapp/xx/version.txt"; echo v0.2.0 > "$X/version.txt"
	START='ADDS="$(dirname "$(dirname "$(dirname "$0")")")" APP=xx; . "$ADDS/inkapp/sync/trial.sh"'
	printf '%s\necho "old $INKAPP_TRIAL"\n' "$START" > "$UPX/old/inkapp/xx/xx.sh"
	printf '%s\necho "new $INKAPP_TRIAL"\n%s\n' "$START" "$1" > "$X/xx.sh"
	: > "$UPX/trial-xx"
}
is() { OUT=$(sh "$X/xx.sh"); [ "$OUT" = "$1" ] || { cat "$APP/sync/data/sync.log"; echo "trial: '$OUT', expected '$1'"; exit 1; }; }
fresh 'rm -f "$INKAPP_TRIAL"' # an app that works
is "new $UPX/trial-xx"; is "new "; is "new "
BEFORE=$(cat "$APP/version.txt")
fresh ':' # one that never shows its screen: the third start is the old version
is "new $UPX/trial-xx"; is "new $UPX/trial-xx"; is "old "; is "old "
[ "$(cat "$X/version.txt") $(cat "$UPX/reverted") $(cat "$APP/version.txt")" = "v0.1.0 v0.2.0 $BEFORE" ] || { echo "trial: wrong versions"; exit 1; }
# an installation cut short is finished before the app starts: its own, and that of inkapp
fresh ':'
rm -r "$UPX/old" "$UPX/trial-xx"
mkdir -p "$UPX/new/inkapp/xx" "$UPD/new/inkapp"
echo v0.3.0 | tee "$UPX/ready" > "$UPX/new/inkapp/xx/version.txt"
echo v0.9.0 | tee "$UPD/ready" > "$UPD/new/inkapp/version.txt"
printf 'echo finished\n' > "$UPX/new/inkapp/xx/xx.sh"
is "finished"
[ "$(cat "$X/version.txt") $(cat "$APP/version.txt")" = "v0.3.0 v0.9.0" ] && [ ! -e "$UPD/ready" ] && [ ! -e "$UPX/ready" ] || { echo "trial: not finished"; exit 1; }
# a new Sync that crashes puts the old one back in one go
echo v0.2.0 > "$APP/version.txt"; mkdir -p "$UPD/old/inkapp/sync"; : > "$UPD/trial-sync"
echo v0.1.0 > "$UPD/old/inkapp/version.txt"
cp "$APP/sync/sync-bin" "$UPD/old/inkapp/sync/"
printf '#!/bin/sh\nexit 1\n' > "$APP/sync/sync-bin"
printf 'shot sync-10-reverted\n' > "$TMP/s.txt"
echo "lang fr" > "$ADDS/mathlab/data/settings.txt"
timeout 60 sh "$APP/sync/sync.sh" --sim "$TMP/s.txt" --shots "$SHOTS" || { cat "$APP/sync/data/launch.log"; echo "trial: Sync did not come back"; exit 1; }
[ "$(cat "$APP/version.txt")" = v0.1.0 ] || { echo "trial: a broken Sync stayed"; exit 1; }

# ink files become pictures: one page, one red ballpoint stroke from (100,200) to (300,250)
mkdir -p "$TMP/ink/ideas/slope"
printf 'MBINK4\n\001\000\001\000\000\000\000\001\005\002\000\000\000\144\000\310\000\200\054\001\372\000\200' > "$TMP/ink/ideas/slope/2.ink"
tools/ink2svg.py "$TMP/svg" "$TMP/ink" > /dev/null
grep -q 'points="100,200 300,250".*stroke="#C60C30" stroke-width="5"' "$TMP/svg/ideas/slope/2-p1.svg" || { echo "ink2svg: wrong picture"; exit 1; }
echo "sync OK: screenshots in $SHOTS"
