#!/bin/sh
# The newest version of each package that has its notes in releases/, when it is
# not published yet: one "ID VERSION" per line, inkapp itself first.
# .github/workflows/release.yml publishes them. All are built from the same
# code, so an older version that was never published stays so.
#
#   tools/unpublished.sh [FOLDER]    another folder than releases/ (tests)
set -e
cd "$(dirname "$0")/.."
NOTES=${1:-releases}
TAGS=$(git ls-remote --tags origin | sed 's|.*refs/tags/||')
newest() { ls "$NOTES" | grep -E "^$1v[0-9]+\.[0-9]+\.[0-9]+\.md$" | sort -V | tail -n 1; }
for ID in inkapp $(ls "$NOTES" | sed -n 's/-v[0-9][0-9.]*\.md$//p' | sort -u); do
	[ "$ID" = inkapp ] && F=$(newest '') || F=$(newest "$ID-")
	TAG=${F%.md}
	[ -n "$TAG" ] || continue
	echo "$TAGS" | grep -qxF "$TAG" || echo "$ID v${TAG##*v}"
done
