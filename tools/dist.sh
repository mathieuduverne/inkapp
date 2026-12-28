#!/bin/sh
# What a release of one package is made of, in dist/ (docs/sync.md):
#
#   tools/dist.sh ID VERSION      after "make package-ID VERSION=VERSION"
#
#   dist/TAG.zip      the package, to unzip at the root of the Kobo drive
#   dist/notes.md     what Sync and GitHub show: app.txt in comments, then releases/TAG.md
#   dist/tag          v0.4.0 for inkapp itself, mathlab-v0.4.0 for an app
set -e
ID=$1 VERSION=$2
echo "$VERSION" | grep -qE '^v[0-9]+\.[0-9]+\.[0-9]+$' || { echo "dist: $VERSION is not like v0.1.0"; exit 1; }
case $ID in inkapp) TAG=$VERSION AT=inkapp ;; mathlab) TAG=$ID-$VERSION AT=mathlab ;; *) TAG=$ID-$VERSION AT=inkapp/$ID ;; esac
DIR=build/kobo/packages/$ID/.adds/$AT
[ "$(cat "$DIR/version.txt")" = "$VERSION" ] || { echo "dist: first make package-$ID VERSION=$VERSION"; exit 1; }
[ -f "releases/$TAG.md" ] || { echo "dist: write what is new in releases/$TAG.md first (docs/sync.md)"; exit 1; }
CORE=$(sed -n 's/^core=//p' "$DIR/app.txt")
[ -z "$CORE" ] || [ -f "releases/$CORE.md" ] || { echo "dist: $ID needs inkapp $CORE, which has no notes in releases/"; exit 1; }
rm -rf dist && mkdir dist
(cd "build/kobo/packages/$ID" && zip -qr "../../../../dist/$ID-$VERSION.zip" .adds)
{
	sed -n 's/^\([a-z-]*=.*\)$/<!-- \1 -->/p' "$DIR/app.txt"
	echo
	cat "releases/$TAG.md"
} > dist/notes.md
echo "$TAG" > dist/tag
ls -l dist
