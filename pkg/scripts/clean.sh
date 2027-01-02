#!/bin/sh
# Removes other copies of one Cilpa bundle, so that the one just installed is the only one left.
#   clean.sh <installed bundle> <bundle identifier> <Components or VST3> <volume>
# Looks in the shared plug-in folder and in every user's own. A copy counts only if its bundle identifier is Cilpa's:
# its name does not matter. Nothing else is touched, and songs and presets are not kept in these folders.
keep=$1; id=$2; kind=$3; volume=${4%/}
[ -d "$keep" ] || exit 0 # never clean up unless the new one is in place
clean() {
  find "$1/" -maxdepth 4 \( -type d -o -type l \) \( -name '*.component' -o -name '*.vst3' \) -prune -print 2>/dev/null | while IFS= read -r b; do
    [ "$b" -ef "$keep" ] && continue # the new one itself, perhaps by way of a linked folder
    [ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$b/Contents/Info.plist" 2>/dev/null)" = "$id" ] || continue
    if rm -rf "$b"; then echo "Cilpa: removed the old copy $b"; else echo "Cilpa: could not remove the old copy $b"; fi
  done
}
clean "$volume/Library/Audio/Plug-Ins/$kind"
for home in "$volume"/Users/*; do [ -d "$home/Library/Audio/Plug-Ins/$kind" ] && clean "$home/Library/Audio/Plug-Ins/$kind"; done
[ -z "$volume" ] && [ -n "$HOME" ] && clean "$HOME/Library/Audio/Plug-Ins/$kind" # a home folder that is not in /Users
exit 0
