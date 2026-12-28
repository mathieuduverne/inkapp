#!/bin/sh
# Nothing private in the repository, which anyone can read: no handwriting, no
# notes, logs or reports of a Kobo, no trained hand, no key. It looks at the
# files git follows and at new ones it would add.
cd "$(dirname "$0")/.." || exit 1
git rev-parse --git-dir > /dev/null 2>&1 || { echo "private: not a git checkout, skipped"; exit 0; }
LIST=$(mktemp)
trap 'rm -f "$LIST"' EXIT
git ls-files --cached --others --exclude-standard > "$LIST"
BAD=0
# what the apps write on a Kobo, and what tools/personal makes from it
NAMES='\.(ink|rec|log|sqlite|nebo)$|(^|/)(data|mine|sessions)/|(^|/)(attempts|progress|mastery)\.(txt|log)$|(^|/)config\.txt$|(^|/)\.env'
grep -E "$NAMES" "$LIST" && { echo "private: these files are somebody's notes, logs or keys"; BAD=1; }
# keys of GitHub, Hugging Face, Kaggle and SSH; Kobo serial numbers; home folders; network addresses of a device
TEXT='github_pat_[A-Za-z0-9_]{20}|gh[pousr]_[A-Za-z0-9]{30}|hf_[A-Za-z0-9]{30}|"key": *"[0-9a-f]{32}"|-----BEGIN [A-Z ]*PRIVATE KEY|\bN[0-9]{12}\b|/Users/[a-z]|/home/[a-z]+/Documents|\b([0-9a-f]{2}:){5}[0-9a-f]{2}\b'
tr '\n' '\0' < "$LIST" | xargs -0 grep -InEi "$TEXT" -- 2> /dev/null | grep -v '^tests/run_private.sh:' && { echo "private: these lines hold a key, or say whose machine it is"; BAD=1; }
[ "$BAD" = 0 ] && echo "private OK: $(wc -l < "$LIST") files, nothing private"
exit "$BAD"
