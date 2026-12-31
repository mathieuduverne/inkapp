#!/bin/sh
# Runs Chess and the launcher in the headless simulator.
# usage: tests/run_apps.sh [SHOTS_DIR]
set -e
SHOTS="${1:-build/shots-apps}"
ROOT=build/root-apps
mkdir -p "$ROOT" "$SHOTS"
rm -f "$SHOTS"/*.png
ln -sfn ../../core/assets/fonts "$ROOT/fonts"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

# Chess: a full scripted run
build/host/chess --root "$ROOT" --data "$TMP/chess" --sim tests/sim/chess.txt --shots "$SHOTS" 2> "$TMP/chess.log" || { cat "$TMP/chess.log"; exit 1; }
grep -q "^mode bot" "$TMP/chess/chess.txt" || { cat "$TMP/chess/chess.txt"; echo "chess: bot game not saved"; exit 1; }
grep -q "^human b" "$TMP/chess/chess.txt" || { echo "chess: colour not saved"; exit 1; }
# the bot opened, black answered e7e5, the bot replied: 3 moves, the second is e7e5
awk '/^moves/ { if (NF != 4 || $3 != "e7e5") exit 1 }' "$TMP/chess/chess.txt" || { cat "$TMP/chess/chess.txt"; echo "chess: unexpected moves against the bot"; exit 1; }
# a second run resumes the saved game
printf 'tap 632 490\nshot chess-09-resumed\n' > "$TMP/resume.txt"
build/host/chess --root "$ROOT" --data "$TMP/chess" --sim "$TMP/resume.txt" --shots "$SHOTS" 2>> "$TMP/chess.log" || { cat "$TMP/chess.log"; exit 1; }
grep -q "game resumed: 3 move(s)" "$TMP/chess.log" || { tail "$TMP/chess.log"; echo "chess: game not resumed"; exit 1; }

# in French, by the settings of inkapp
echo "lang fr" > "$TMP/french.txt"
sed 's/^shot chess/shot chess-fr/' tests/sim/chess.txt > "$TMP/fr.txt"
build/host/chess --root "$ROOT" --data "$TMP/chess-fr" --settings "$TMP/french.txt" --sim "$TMP/fr.txt" --shots "$SHOTS" 2> "$TMP/chess.log" || { cat "$TMP/chess.log"; exit 1; }
for F in "$SHOTS"/chess-fr-*.png; do ! cmp -s "$F" "$(echo "$F" | sed s/-fr//)" || { echo "chess: $F is not in French"; exit 1; }; done

# launcher: the installed apps, Math Lab first, then the owner's own list; a tap prints the command
A="$TMP/.adds/inkapp"
mkdir -p "$A/chess" "$A/tool/data" "$A/handwriting" "$A/removed/data" "$A/own" "$TMP/.adds/mathlab"
ln -sfn "$(pwd)/core/assets/fonts" "$A/fonts"
A=$(realpath "$A")
cp apps/math/app.txt "$TMP/.adds/mathlab/"; cp apps/chess/app.txt "$A/chess/"; cp core/models/app.txt "$A/handwriting/"
touch "$TMP/.adds/mathlab/mathlab.sh" "$A/chess/chess.sh" "$A/tool/tool.sh" "$A/own/own.sh"
echo v0.4.0 | tee "$A/version.txt" "$A/chess/version.txt" > "$A/handwriting/version.txt"
printf '# test list\nMath Lab|∑|From version 0.3|%s\n?Gone|∑|Not there|/nonexistent/mathbook.sh\nOwn|●|Something of mine|own/own.sh --x\nSync|⇅|Old line|sync/sync.sh\nbad line\n' "$A/../mathlab/mathlab.sh" > "$A/apps.txt"
D="$A/data"
launch() { build/host/launcher --root "$A" --data "$D" --shots "$SHOTS" "$@" 2> "$TMP/launcher.log"; }
OUT=$(launch --sim tests/sim/launcher.txt) || { cat "$TMP/launcher.log"; echo "launcher: no app started"; exit 1; }
[ "$OUT" = "$A/chess/chess.sh" ] || { echo "launcher printed: $OUT"; exit 1; }
grep -q " 3 app(s)" "$TMP/launcher.log" || { cat "$TMP/launcher.log"; echo "launcher: wrong app count"; exit 1; }
grep -q "line ignored" "$TMP/launcher.log" || { echo "launcher: bad line not reported"; exit 1; }
printf 'tap 632 775\n' > "$TMP/own.txt"
[ "$(launch --sim "$TMP/own.txt")" = "own/own.sh --x" ] || { echo "launcher: the owner's own app does not start"; exit 1; }
# the close button prints nothing and exits 1
printf 'tap 1185 75\n' > "$TMP/close.txt"
set +e; OUT=$(launch --sim "$TMP/close.txt"); RC=$?; set -e
[ "$RC" = 1 ] && [ -z "$OUT" ] || { echo "launcher: close gave $RC '$OUT'"; exit 1; }
# Sync has its own place under the list, and says what can be updated
mkdir -p "$A/sync/data" && touch "$A/sync/sync.sh"
printf '@ inkapp\nname=inkapp\n= v0.4.0 2026-12-26 1 -\n@ chess\nname=Chess\nname-fr=Échecs\n= v0.5.0 2026-12-26 1 -\n= v0.4.0 2026-12-26 1 -\n@ other\nname=Other\n= v0.9.0 2026-12-26 1 -\n' > "$A/sync/data/store.txt"
printf 'shot launcher-02-sync\ntap 632 1570\n' > "$TMP/sync.txt"
[ "$(launch --sim "$TMP/sync.txt")" = "sync/sync.sh" ] || { echo "launcher: Sync does not start"; exit 1; }
# "As the Kobo" on a Kobo in French; then the settings, saved as they are tapped, read again by the next start
mkdir -p "$TMP/.kobo/Kobo" && printf '[ApplicationPreferences]\nCurrentLocale=fr_FR\n' > "$TMP/.kobo/Kobo/Kobo eReader.conf"
echo 'lang auto' > "$D/settings.txt"
launch --sim tests/sim/settings.txt || true
[ "$(cat "$D/settings.txt")" = "$(printf 'lang fr\nlang-mathlab en\nlang-writing fr\npaper squares\nfinger never\nshapes off\ncleaning rarely')" ] || { cat "$D/settings.txt"; echo "launcher: settings not saved"; exit 1; }
[ "$(grep -o "app(s), in .*" "$TMP/launcher.log" | uniq | cut -d' ' -f3 | tr '\n' ' ')" = "fr en fr " ] || { cat "$TMP/launcher.log"; echo "launcher: not in the language chosen"; exit 1; }
launch --sim "$TMP/close.txt" || true
grep -q "in fr" "$TMP/launcher.log" || { echo "launcher: language not kept"; exit 1; }
printf 'tap 980 75\ntap 1059 74\nshot launcher-07-reset\ntap 75 75\nshot launcher-08-list\n' > "$TMP/reset.txt"
launch --sim "$TMP/reset.txt" || true
[ "$(cat "$D/settings.txt")" = "lang en" ] || { cat "$D/settings.txt"; echo "launcher: settings not reset"; exit 1; }
# without a choice, English, also on a Kobo in French, and written down for the older apps
rm "$D/settings.txt"
launch --sim "$TMP/close.txt" || true
grep -q "in en" "$TMP/launcher.log" && [ "$(cat "$D/settings.txt")" = "lang en" ] || { cat "$TMP/launcher.log"; echo "launcher: not in English at first"; exit 1; }
# more apps than the screen holds: a second page, by its arrow and by the page button
for I in 1 2 3 4 5 6; do mkdir -p "$A/more$I" && echo "name=More $I" > "$A/more$I/app.txt" && echo v0.1.0 > "$A/more$I/version.txt" && touch "$A/more$I/more$I.sh"; done
printf 'shot launcher-09-pages\ntap 797 1399\nshot launcher-10-page-2\ntap 632 295\n' > "$TMP/pages.txt"
[ "$(launch --sim "$TMP/pages.txt")" = "$A/more3/more3.sh" ] || { cat "$TMP/launcher.log"; echo "launcher: the second page does not start its app"; exit 1; }
printf 'next\nnext\nnext\nprev\ntap 632 295\n' > "$TMP/pages.txt"
[ "$(launch --sim "$TMP/pages.txt")" = "$A/more3/more3.sh" ] || { echo "launcher: the page buttons do not turn the list"; exit 1; }
# nothing installed: says where apps come from
mkdir -p "$TMP/empty/inkapp" && ln -sfn "$(pwd)/core/assets/fonts" "$TMP/empty/inkapp/fonts"
printf 'shot launcher-05-empty\ntap 1185 75\n' > "$TMP/empty.txt"
D="$TMP/empty/data" A="$TMP/empty/inkapp" launch --sim "$TMP/empty.txt" || true
grep -q " 0 app(s)" "$TMP/launcher.log" || { echo "launcher: apps from nowhere"; exit 1; }
# the debug version says what it is
printf 'shot launcher-04-debug\n' > "$TMP/debug.txt"
INKAPP_DEBUG=1 launch --sim "$TMP/debug.txt" || true
# the switch of the settings turns it on, then off, and asks for a restart as the page closes
switch() { printf 'tap 980 75\ntap %s 1566\ntap 75 75\n' "$2" > "$TMP/switch.txt"; INKAPP_DEBUG=$1 launch --sim "$TMP/switch.txt"; }
[ "$(switch "" 922)" = restart ] && [ -f "$D/debug" ] || { echo "launcher: debug mode not switched on"; exit 1; }
[ "$(switch 1 342)" = restart ] && [ ! -e "$D/debug" ] || { echo "launcher: debug mode not switched off"; exit 1; }

# inkapp.sh and debug.sh: the trace and the debug version only when asked for, for the apps started too
K="$TMP/kobo/.adds" && mkdir -p "$K/inkapp"
cp apps/launcher/packaging/*.sh "$K/inkapp/"
printf '#!/bin/sh\n[ -e "$0.done" ] && exit 1\ntouch "$0.done"\necho "echo debug=\\$INKAPP_DEBUG trace=\\$INKAPP_TRACE"\n' > "$K/inkapp/launcher-bin"
printf '#!/bin/sh\ntouch "$0.ran"\n' > "$K/inkapp/inkapp-traced"
chmod +x "$K/inkapp/launcher-bin" "$K/inkapp/inkapp-traced"
mkdir -p "$K/nm"
printf 'experimental:menu_main_15505_label:inkapp\nmenu_item :main :inkapp :cmd_spawn :quiet :exec /mnt/onboard/.adds/inkapp/inkapp.sh\n' > "$K/nm/inkapp"
cp "$K/nm/inkapp" "$TMP/nm" && cp "$K/nm/inkapp" "$K/nm/other"
printf 'menu_item :main :Record :cmd_spawn :quiet :exec /mnt/onboard/.adds/mathlab/mathlab.sh --record\n' | tee "$K/nm/gone" >> "$K/nm/inkapp"
env -u INKAPP_TRACE sh "$K/inkapp/inkapp.sh"
cmp "$TMP/nm" "$K/nm/inkapp" && cmp "$TMP/nm" "$K/nm/other" && [ ! -s "$K/nm/gone" ] || { echo "inkapp.sh: old entries of the Kobo menu are still there"; exit 1; }
grep -q "^debug= trace=$" "$K/inkapp/data/launch.log" && [ ! -e "$K/inkapp-trace" ] && [ ! -e "$K/inkapp/inkapp-traced.ran" ] || { cat "$K/inkapp/data/launch.log"; echo "inkapp.sh: the normal version debugs"; exit 1; }
rm "$K/inkapp/launcher-bin.done"
env -u INKAPP_TRACE sh "$K/inkapp/inkapp.sh" --debug
grep -q "^debug=1 trace=$K/inkapp-trace/trace.log$" "$K/inkapp/data/launch.log" && grep -q "inkapp.sh\[[0-9]*\] script back to Nickel" "$K/inkapp-trace/trace.log" || { cat "$K/inkapp/data/launch.log"; echo "inkapp.sh: no debug version"; exit 1; }
# the switch, used twice in one go: on, an app, off (the watcher is stopped), an app
rm -r "$K/inkapp-trace" "$K/inkapp/data" "$K/inkapp/launcher-bin.done"
mkdir -p "$TMP/bin" && printf '#!/bin/sh\necho "$@" >> "%s/killed"\n' "$TMP" > "$TMP/bin/killall" && chmod +x "$TMP/bin/killall"
cat > "$K/inkapp/launcher-bin" << 'H'
#!/bin/sh
echo x >> "$0.n"
case $(wc -l < "$0.n") in
1) touch "$(dirname "$0")/data/debug"; echo restart ;;
3) rm "$(dirname "$0")/data/debug"; echo restart ;;
2 | 4) echo 'echo "debug=$INKAPP_DEBUG trace=$INKAPP_TRACE"' ;;
*) exit 1 ;;
esac
H
env -u INKAPP_TRACE PATH="$TMP/bin:$PATH" sh "$K/inkapp/inkapp.sh"
[ "$(grep "^debug=" "$K/inkapp/data/launch.log")" = "$(printf 'debug=1 trace=%s\ndebug= trace=' "$K/inkapp-trace/trace.log")" ] && [ "$(cat "$TMP/killed")" = inkapp-traced ] || { cat "$K/inkapp/data/launch.log"; echo "inkapp.sh: the switch does not work"; exit 1; }
COUNT=$(ls "$SHOTS"/*.png | wc -l)
echo "apps OK: chess, launcher; $COUNT screenshots in $SHOTS"
