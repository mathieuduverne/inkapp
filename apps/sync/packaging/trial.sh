# trial.sh - the first starts after an update. Every start script of inkapp
# reads this file (". trial.sh"), with ADDS (.adds) and APP (its name) set.
#
# - An installation cut short is finished first: of the app, or of inkapp itself.
# - Until an app has drawn its screen once since its update, INKAPP_TRIAL names
#   a file that the app deletes when it does (core/src/platform/io.c). If it is
#   still there after two starts, the app does not work: its version before
#   comes back, and the script starts again. inkapp.sh and Sync stand for
#   inkapp itself.
unset INKAPP_TRIAL
UPD_RUN="${INKAPP_SYNC_RUN:-/tmp/inkapp-sync}/trial"

# inkapp_update VERB [APP]: runs the Sync helper, from a copy: it may replace itself
inkapp_update() {
	for H in "$ADDS/.inkapp-update/old/inkapp/sync/inkapp-sync" "$ADDS/inkapp/sync/inkapp-sync"; do
		[ -f "$H" ] || continue
		mkdir -p "$UPD_RUN" && cp -f "$H" "$UPD_RUN/helper" || continue
		"$UPD_RUN/helper" "$1" ${2:+--app "$2"} --adds "$ADDS" --config "$ADDS/inkapp/sync/data/config.txt" --run "$UPD_RUN" \
			--log "$ADDS/inkapp/sync/data/sync.log" < /dev/null > /dev/null 2>&1 && return 0
	done
	return 1
}

[ -f "$ADDS/.inkapp-update/ready" ] && inkapp_update install && exec /bin/sh "$0" "$@"
case $APP in
inkapp | sync) ID="" UPD="$ADDS/.inkapp-update" AT="$ADDS/inkapp" ;;
*) ID=$APP UPD="$ADDS/.inkapp-update-$APP" AT="$(dirname "$0")" ;;
esac
[ -n "$ID" ] && [ -f "$UPD/ready" ] && inkapp_update install "$ID" && exec /bin/sh "$0" "$@"
TRIAL="$UPD/trial-$APP"
if [ -f "$TRIAL" ]; then
	if [ "$(wc -l < "$TRIAL")" -ge 2 ]; then
		BAD="$(cat "$AT/version.txt")"
		rm -f "$UPD"/trial-*
		if inkapp_update undo "$ID"; then
			echo "$BAD" > "$UPD/reverted"
			exec /bin/sh "$0" "$@"
		fi
	else
		echo start >> "$TRIAL"
		export INKAPP_TRIAL="$TRIAL"
	fi
fi
