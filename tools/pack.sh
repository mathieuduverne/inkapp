#!/bin/sh
# One package for the Kobo (core/src/util/apps.h says what that is), laid out
# like its drive, in build/kobo/packages/ID/.adds/:
#
#   tools/pack.sh ID VERSION FILE... [FOLDER/: FILE...]...
#
# A file named version.txt or files.txt is made here; app.txt is among the
# files. "FOLDER/:" puts what follows in that folder of the package.
set -e
ID=$1 VERSION=$2
shift 2
case $ID in inkapp | mathlab) AT=$ID ;; *) AT=inkapp/$ID ;; esac
ROOT=build/kobo/packages/$ID
rm -rf "$ROOT"
DIR=$ROOT/.adds/$AT
IN=$DIR
mkdir -p "$DIR"
for F in LICENSE "$@"; do
	case $F in
	*/:) IN=$DIR/${F%/:} && mkdir -p "$IN" ;;
	*) cp -RL "$F" "$IN/" ;;
	esac
done
[ -f "$DIR/app.txt" ] || { echo "pack: $ID has no app.txt"; exit 1; }
echo "$VERSION" > "$DIR/version.txt"
: > "$DIR/files.txt"
(cd "$DIR" && find . -type f | sed 's|^\./||' | LC_ALL=C sort > files.txt)
echo "$ID $VERSION: $(wc -l < "$DIR/files.txt") files in $ROOT"
