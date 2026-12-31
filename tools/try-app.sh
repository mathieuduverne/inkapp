#!/bin/sh
# Runs an app on this computer, for "make play" and "make shot":
#
#   tools/try-app.sh PROGRAM play     in a web browser, on port $PORT
#   tools/try-app.sh PROGRAM shot     its script sim.txt, pictures in build/shots-PROGRAM/
#
# "play" keeps what the app saves in build/play/data/PROGRAM/; "shot" starts from nothing.
set -e
cd "$(dirname "$0")/.."
ID=$1 MODE=$2
P=build/play R=build/play/root
DATA=$P/data
[ "$MODE" = play ] || DATA=$(mktemp -d)
mkdir -p "$DATA" "$R" "$P/mathlab"
link() { ln -sfn "$(pwd)/$1" "$2"; }
link core/assets/fonts "$R/fonts"
link core/models "$R/handwriting"
set -- --root "$R" --data "$DATA/$ID" --settings "$DATA/settings.txt"
case $ID in
mathlab)
	link core/assets/fonts "$P/mathlab/fonts"
	link core/models "$P/mathlab/models"
	link apps/math/content/courses "$P/mathlab/content"
	set -- --root "$P/mathlab" --data "$DATA/$ID" --settings "$DATA/settings.txt" ;;
playground)
	set -- --root apps/playground --fonts core/assets/fonts --reading core/models --data "$DATA/$ID" --settings "$DATA/settings.txt" ;;
launcher | sync)
	echo "try: $ID needs a Kobo around it; tests/run_apps.sh and tests/run_sync.sh make one"
	exit 1 ;;
esac
[ "$MODE" = play ] && exec "build/host/$ID" "$@" --live "${PORT:-8000}"
SCRIPT=$(ls "apps/$ID/sim.txt" "examples/$ID/sim.txt" 2> /dev/null | head -n 1)
[ -n "$SCRIPT" ] || { echo "try: no sim.txt in apps/$ID/"; exit 1; }
"build/host/$ID" "$@" --sim "$SCRIPT" --shots "build/shots-$ID"
echo "pictures in build/shots-$ID/"
