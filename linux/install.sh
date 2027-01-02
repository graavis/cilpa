#!/bin/sh
# Installs Cilpa for this user, in ~/.vst3 where music apps look. No administrator password needed.
#   ./install.sh            install, or replace an older version
#   ./install.sh --remove   take it away again
set -eu
to="$HOME/.vst3"; bundle="$to/Cilpa.vst3"
if [ "${1:-}" = "--remove" ]; then rm -rf "$bundle"; echo "Cilpa is removed."; exit 0; fi
from=$(cd "$(dirname "$0")" && pwd)/Cilpa.vst3
[ -f "$from/Contents/x86_64-linux/Cilpa.so" ] || { echo "Cilpa.vst3 is missing next to this script. Unpack the whole download first."; exit 1; }
[ "$(uname -m)" = x86_64 ] || { echo "This version is for 64-bit Intel and AMD computers. Yours is $(uname -m)."; exit 1; }
mkdir -p "$to"; rm -rf "$bundle.new"; cp -R "$from" "$bundle.new"; chmod 755 "$bundle.new/Contents/x86_64-linux/"*
rm -rf "$bundle"; mv "$bundle.new" "$bundle"
# Copies elsewhere would show up next to the new one. This finds them by Cilpa's plug-in ID and removes nothing else.
cleaner=$(dirname "$from")/oldcopies; [ -x "$cleaner" ] || chmod +x "$cleaner" 2>/dev/null || true
"$cleaner" "$bundle" || echo "An old copy is still there (see above), probably because it needs an administrator. Please delete it: sudo rm -r <that folder>"
echo "Cilpa is installed in $bundle"
echo "Restart your music app, or let it rescan plug-ins, and look for Cilpa among the VST3 instruments."
have() { for d in /usr/lib /usr/lib64 /usr/lib/x86_64-linux-gnu /lib/x86_64-linux-gnu; do for n in "$@"; do [ -e "$d/$n" ] && return 0; done; done; return 1; }
if ! have libwebkit2gtk-4.1.so.0 libwebkit2gtk-4.0.so.37; then
  echo
  echo "One more thing: Cilpa's window needs WebKitGTK, which seems to be missing here. To get it:"
  if command -v apt >/dev/null; then echo "  sudo apt install libwebkit2gtk-4.1-0     (on older systems: libwebkit2gtk-4.0-37)"
  elif command -v dnf >/dev/null; then echo "  sudo dnf install webkit2gtk4.1"
  elif command -v pacman >/dev/null; then echo "  sudo pacman -S webkit2gtk-4.1"
  else echo "  install the package that contains libwebkit2gtk-4.1.so.0"; fi
fi
