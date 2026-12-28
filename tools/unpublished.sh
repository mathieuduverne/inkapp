#!/bin/sh
# The versions that have their notes in releases/ and are not published yet, one
# "ID VERSION" per line, inkapp itself first. .github/workflows/release.yml
# publishes them.
set -e
cd "$(dirname "$0")/.."
TAGS=$(git ls-remote --tags origin | sed 's|.*refs/tags/||')
for F in releases/v*.md releases/[!v]*-v*.md; do
	[ -f "$F" ] || continue
	TAG=$(basename "$F" .md)
	echo "$TAGS" | grep -qxF "$TAG" && continue
	case $TAG in v*) echo "inkapp $TAG" ;; *) echo "${TAG%-v*} v${TAG##*-v}" ;; esac
done
