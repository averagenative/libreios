#!/bin/bash
# libreios - C programs on GLib as iOS apps
# Copyright (C) 2026 Ben Doty
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# usage: check-app.sh APP...
#
# What nobody should find in a packed app: the folders of the one who built it,
# and in an app for distribution the right to be debugged.

fail=0
problem() {
	printf 'FAIL %s: %s\n' "$(basename "$app")" "$1"
	fail=1
}

for app in "$@"; do
	[[ -f $app/Info.plist ]] || { problem "is no app"; continue; }
	while IFS= read -r -d '' file; do
		# Apple's own list of phones and certificates; the App Store takes it out
		[[ $file == */embedded.mobileprovision ]] && continue
		found=$(LC_ALL=C grep -a -o -m1 "$HOME[ -~]*" "$file" | head -1)
		[[ -z $found ]] || problem "${file#"$app"/} has a path of this Mac: ~${found#"$HOME"}"
	done < <(find "$app" -type f -print0)
	profile=$(security cms -D -i "$app/embedded.mobileprovision" 2>/dev/null)
	if [[ -n $profile ]]; then
		allowed=$(plutil -extract Entitlements.get-task-allow raw -o - - <<<"$profile" 2>/dev/null)
		signed=$(codesign -d --entitlements - --xml "$app" 2>/dev/null | plutil -extract get-task-allow raw -o - - 2>/dev/null)
		[[ $signed != true || $allowed == true ]] || problem "can be debugged, but its profile is for distribution"
		[[ $signed == true ]] && printf 'note %s: signed for development\n' "$(basename "$app")"
	fi
done
((fail)) || printf 'ok   %s apps\n' "$#"
exit $fail
