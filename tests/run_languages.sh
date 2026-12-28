#!/bin/sh
# Everything an owner reads exists in English and in French: names of the apps,
# release notes, networks of the Playground, lessons (mathlab --check counts
# them), and the text in the code.
# usage: tests/run_languages.sh MATHLAB
set -e
BAD=$(mktemp)
trap 'rm -f "$BAD"' EXIT
bad() { echo "$*" >> "$BAD"; }

for F in apps/*/app.txt core/models/app.txt apps/playground/models/*/model.txt; do
	grep -q "^about=." "$F" && grep -q "^about-fr=." "$F" || bad "$F: about and about-fr"
	case $F in apps/playground/models/*) grep -q "^name-fr=." "$F" || bad "$F: name-fr" ;; esac
done
for F in apps/playground/models/*/labels.txt; do
	grep -vnE '^[0-9]+$|^[^|]+\|[^|]+$' "$F" | sed "s|^|$F:|" >> "$BAD" || true
done
for F in releases/*.md; do
	# as many points in both, English first
	awk '/^## English$/ { l = 1 } /^## Français$/ { l = 2 } /^- / { n[l]++ } END { exit !(n[1] && n[1] == n[2]) }' "$F" || bad "$F: not the same points under ## English and ## Français"
done
"$1" --check apps/math/content/courses | awk '/^translations/ && $3 != $5 { exit 1 }' || bad "a lesson has no .fr.lesson"
for C in apps/math/content/courses/*/; do
	[ "$(grep -cE '^(title|subtitle|unit): .' "$C/course.txt")" = "$(grep -cE '^(title|subtitle|unit): .' "$C/course.fr.txt")" ] || bad "$C: course.fr.txt has not the titles of course.txt"
done
# words drawn by the code go through a function that chooses the language
grep -nE '(draw_text|button|top_bar|header|card|row|paragraph)[a-z_]*\(.*"[^"%]*[A-Za-z]{3,}[^"]*"' apps/*/src/*.c apps/math/src/*/*.c core/src/paper/*.c core/src/ui/*.c |
	grep -vE '\b(tr|TR)\(|fr \?|"Promotion"|"inkapp"|static |#include' >> "$BAD" || true

[ ! -s "$BAD" ] || { cat "$BAD"; echo "languages: only in one language, or not in the same way"; exit 1; }
echo "languages OK: English and French"
