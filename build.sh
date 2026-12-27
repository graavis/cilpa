#!/bin/bash
# Builds Cilpa.component and the installer. Needs the Xcode command line tools.
#   ./build.sh          build the component and the installer into build/
#   ./build.sh test     also install for this user, run auval and the test host, then remove it again
set -euo pipefail
cd "$(dirname "$0")"
B=build; C=$B/root/Cilpa.component; VER=$(sed -n 's/.*CILPA_VERSION "\(.*\)"/\1/p' src/Version.h)
rm -rf "$B"; mkdir -p "$C/Contents/MacOS" "$C/Contents/Resources" "$B/res"
FLAGS="-std=c++17 -O2 -fobjc-arc -fvisibility=hidden -arch arm64 -arch x86_64 -mmacosx-version-min=11.0 -Wall"
FW="-framework AudioToolbox -framework CoreFoundation -framework Cocoa -framework WebKit"
clang++ $FLAGS -bundle src/CilpaAU.mm -o "$C/Contents/MacOS/Cilpa" $FW
cp pkg/Info.plist "$C/Contents/Info.plist"; printf 'BNDL????' > "$C/Contents/PkgInfo"
cp pkg/FONT-LICENSE.txt "$C/Contents/Resources/"
FONT=$(base64 -i ui/cilpa-mincho.woff2 | tr -d '\n')
awk -v f="$FONT" '/<script src="cilpa.js">/ { print "<script>"; while ((getline line < "ui/cilpa.js") > 0) print line; print "</script>"; next }
  { sub(/cilpa-mincho\.woff2/, "data:font/woff2;base64," f); print }' ui/index.html > "$C/Contents/Resources/index.html"
chmod 755 pkg/scripts/postinstall # the installer fails if this is not executable
codesign --force --timestamp=none -s "${SIGN_APP:--}" "$C"; codesign --verify --strict "$C"
pkgbuild --root "$B/root" --component-plist /dev/stdin --scripts pkg/scripts --identifier audio.cilpa.alpha.pkg --version "$VER" \
  --install-location /Library/Audio/Plug-Ins/Components "$B/CilpaComponent.pkg" <<P
<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><array><dict><key>RootRelativeBundlePath</key><string>Cilpa.component</string><key>BundleIsRelocatable</key><false/><key>BundleIsVersionChecked</key><false/><key>BundleHasStrictIdentifier</key><true/><key>BundleOverwriteAction</key><string>upgrade</string></dict></array></plist>
P
cp pkg/welcome.html "$B/res/"
productbuild --distribution pkg/distribution.xml --package-path "$B" --resources "$B/res" ${SIGN_PKG:+--sign "$SIGN_PKG"} "$B/Cilpa-alpha-$VER.pkg"
rm -rf "$B/check"; pkgutil --expand "$B/Cilpa-alpha-$VER.pkg" "$B/check"; test -x "$B/check/CilpaComponent.pkg/Scripts/postinstall" || { echo "postinstall is not executable"; exit 1; }
echo "built $B/Cilpa-alpha-$VER.pkg"; lipo -info "$C/Contents/MacOS/Cilpa"
if [ "${1:-}" = test ]; then
  T="$HOME/Library/Audio/Plug-Ins/Components/Cilpa.component"
  [ -e "$T" ] && { echo "a copy already exists at $T, stopping"; exit 1; }
  mkdir -p "$(dirname "$T")"; cp -R "$C" "$T"; trap 'rm -rf "$T"' EXIT
  sleep 12 # macOS needs a moment to notice the new component
  clang++ -std=c++17 -fobjc-arc -O1 tools/hosttest.mm -o "$B/hosttest" $FW
  auval -v aumu Clpa Dvis > "$B/auval.txt" 2>&1 && echo "auval passed" || { echo "auval FAILED"; tail -40 "$B/auval.txt"; }
  "$B/hosttest" "$B" 2>&1 | tee "$B/hosttest.txt"
  ! grep -qE "FAIL|SILENT" "$B/hosttest.txt" && grep -q "^done" "$B/hosttest.txt" || { echo "test host FAILED"; exit 1; }
fi
