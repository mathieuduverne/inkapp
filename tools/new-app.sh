#!/bin/sh
# Starts an app from an example (docs/your-app.md):
#
#   tools/new-app.sh ID [hello|reader] [FOLDER]     apps/ID/, or FOLDER/ID/
set -e
cd "$(dirname "$0")/.."
ID=$1 FROM=${2:-hello} TO=${3:-apps}/$1
echo "$ID" | grep -qE '^[a-z][a-z0-9-]{1,23}$' || { echo "new: call it with APP=name: 2 to 24 small letters, digits or -, a letter first"; exit 1; }
case $ID in inkapp | sync | fonts | data | handwriting | math | mathlab | tests) echo "new: $ID is taken"; exit 1 ;; esac
[ -f "examples/$FROM/app.txt" ] || { echo "new: no example $FROM; there are: $(ls examples | tr '\n' ' ')"; exit 1; }
[ ! -e "$TO" ] && [ ! -e "examples/$ID" ] || { echo "new: $ID exists already"; exit 1; }
NAME=$(echo "$ID" | cut -c1 | tr a-z A-Z)$(echo "$ID" | cut -c2- | tr - ' ')
OLD=$(sed -n 's/^name=//p' "examples/$FROM/app.txt")
mkdir -p "$TO/src"
sed "s/^name=.*/name=$NAME/; s/^about=.*/about=What it does, in one line/" "examples/$FROM/app.txt" > "$TO/app.txt"
sed "s/\.name = \"$FROM\"/.name = \"$ID\"/; s/kit_header(k, \"$OLD\")/kit_header(k, \"$NAME\")/; s/$FROM\.c/$ID.c/" "examples/$FROM/src/$FROM.c" > "$TO/src/$ID.c"
sed "s/APP=$FROM/APP=$ID/" "examples/$FROM/sim.txt" > "$TO/sim.txt"
echo "$TO/ is ready. Try it with: make play APP=$ID"
