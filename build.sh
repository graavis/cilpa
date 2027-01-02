#!/bin/bash
# Builds Cilpa for Mac: Cilpa.component (Audio Unit), Cilpa.vst3 and the installer. Needs the Xcode command line tools.
#   SDK = folder with the VST3 SDK 3.8.1 repositories "base", "pluginterfaces", "public.sdk" (github.com/steinbergmedia)
#   ./build.sh          build everything into build/
#   ./build.sh test     also test both. An installed Cilpa is left alone: the Audio Unit is tested as a separate copy with
#                       its own name and type code (ClpT), which is removed afterwards, and the VST3 from the build folder
set -euo pipefail
cd "$(dirname "$0")"
: "${SDK:?}"; SDK=$(cd "$SDK" && pwd); P=$SDK/public.sdk/source
B=build; C=$B/au/Cilpa.component; V=$B/vst3/Cilpa.vst3; O=$B/o; VER=$(sed -n 's/.*CILPA_VERSION "\(.*\)"/\1/p' src/Version.h)
rm -rf "$B"; mkdir -p "$C/Contents/MacOS" "$C/Contents/Resources" "$V/Contents/MacOS" "$V/Contents/Resources" "$B/res" "$O/plug" "$O/host"
for f in pkg/Info.plist mac/Info.plist; do [ "$(plutil -extract CFBundleShortVersionString raw "$f")" = "$VER" ] || { echo "$f has another version than src/Version.h"; exit 1; }; done
FLAGS="-std=c++17 -O2 -fobjc-arc -fvisibility=hidden -arch arm64 -arch x86_64 -mmacosx-version-min=11.0"
FW="-framework AudioToolbox -framework CoreFoundation -framework Cocoa -framework WebKit"
FONT=$(base64 -i ui/cilpa-mincho.woff2 | tr -d '\n')
page() { # the page, in one piece: font and script inside, and before the script whatever $1 holds
  awk -v f="$FONT" -v extra="$1" '/<script src="cilpa.js">/ { if (extra) print "<script>" extra "</script>"; print "<script>"; while ((getline line < "ui/cilpa.js") > 0) print line; print "</script>"; next }
    { sub(/cilpa-mincho\.woff2/, "data:font/woff2;base64," f); print }' ui/index.html
}
compile() { # <folder> <flags> -- <sources>: several at a time; the object files end up in OBJS
  local dir=$O/$1 flags=$2 s o todo=(); shift 2; OBJS=()
  for s in "$@"; do o="$dir/$(echo "${s#"$SDK"/}" | tr '/.' '__').o"; OBJS+=("$o"); todo+=("$s" "$o"); done
  printf '%s\0' "${todo[@]}" | xargs -0 -n2 -P "$(sysctl -n hw.ncpu)" bash -c 'case $1 in *.mm) arc=-fobjc-arc ;; *) arc= ;; esac; clang++ '"$flags"' $arc -c "$1" -o "$2" || exit 255' _
}

# the Audio Unit
clang++ $FLAGS -Wall -bundle src/CilpaAU.mm -o "$C/Contents/MacOS/Cilpa" $FW
cp pkg/Info.plist "$C/Contents/Info.plist"; printf 'BNDL????' > "$C/Contents/PkgInfo"
cp pkg/FONT-LICENSE.txt "$C/Contents/Resources/"; page "" > "$C/Contents/Resources/index.html"

# the VST3
VF="-std=c++17 -O2 -fvisibility=hidden -arch arm64 -arch x86_64 -mmacosx-version-min=11.0 -DRELEASE=1 -DNDEBUG '-I$SDK'"
COMMON=("$SDK"/base/source/{baseiids,fbuffer,fdebug,fobject,fstreamer,fstring,timer,updatehandler}.cpp "$SDK"/base/thread/source/{fcondition,flock}.cpp
  "$SDK"/pluginterfaces/base/{conststringtable,coreiids,funknown,ustring}.cpp "$P"/common/{commoniids,pluginview}.cpp "$P"/vst/vstinitiids.cpp)
compile plug "$VF -w" "${COMMON[@]}" "$P"/main/{macmain,pluginfactory,moduleinit}.cpp "$P"/vst/{vstcomponentbase,vstsinglecomponenteffect,vstbus,vstparameters}.cpp; SDK_O=("${OBJS[@]}")
compile plug "$VF -Wall -Wextra -Wno-unused-parameter" src/CilpaVst3.cpp mac/WebWindow.mm
printf '_bundleEntry\n_bundleExit\n_GetPluginFactory\n' > "$O/exports.txt"
clang++ $FLAGS -bundle -Wl,-exported_symbols_list,"$O/exports.txt" -Wl,-dead_strip -o "$V/Contents/MacOS/Cilpa" "${SDK_O[@]}" "${OBJS[@]}" -framework CoreFoundation -framework Cocoa -framework WebKit
strip -x "$V/Contents/MacOS/Cilpa"
cp mac/Info.plist "$V/Contents/Info.plist"; printf 'BNDL????' > "$V/Contents/PkgInfo"
{ cat LICENSE; echo; cat THIRD-PARTY-LICENSES.txt; } > "$V/Contents/Resources/Licenses.txt"
page 'window.onCilpaMessage = m => webkit.messageHandlers.host.postMessage([m.t, m.i ?? m.n ?? -1, m.v ?? 0, m.name ?? ""].join("\\n"));' > "$V/Contents/Resources/index.html"
grep -qF '].join("\n"))' "$V/Contents/Resources/index.html"
for b in "$C" "$V"; do codesign --force --timestamp=none -s "${SIGN_APP:--}" "$b"; codesign --verify --strict "$b"; done

# the installer
S=$B/scripts; mkdir -p "$S"; cp -R pkg/scripts "$S/au"; cp -R pkg/scripts-vst3 "$S/vst3"; cp pkg/scripts/clean.sh "$S/vst3/"
chmod 755 "$S"/*/* # the installer fails if these are not executable
package() { # <folder> <bundle name> <identifier> <where it goes> <output> [more]
  local root=$1 name=$2 id=$3 to=$4 out=$5; shift 5
  pkgbuild --root "$root" --component-plist /dev/stdin "$@" --identifier "$id" --version "$VER" --install-location "$to" "$B/$out" <<P
<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><array><dict><key>RootRelativeBundlePath</key><string>$name</string><key>BundleIsRelocatable</key><false/><key>BundleIsVersionChecked</key><false/><key>BundleHasStrictIdentifier</key><true/><key>BundleOverwriteAction</key><string>upgrade</string></dict></array></plist>
P
}
package "$B/au" Cilpa.component audio.cilpa.alpha.pkg /Library/Audio/Plug-Ins/Components CilpaComponent.pkg --scripts "$S/au"
package "$B/vst3" Cilpa.vst3 audio.cilpa.alpha.vst3.pkg /Library/Audio/Plug-Ins/VST3 CilpaVst3.pkg --scripts "$S/vst3"
cp pkg/welcome.html "$B/res/"
productbuild --distribution pkg/distribution.xml --package-path "$B" --resources "$B/res" ${SIGN_PKG:+--sign "$SIGN_PKG"} "$B/Cilpa-$VER.pkg"
pkgutil --expand-full "$B/Cilpa-$VER.pkg" "$B/check"; for s in Component/postinstall Component/clean.sh Vst3/postinstall Vst3/clean.sh; do test -x "$B/check/Cilpa${s%/*}.pkg/Scripts/${s#*/}" || { echo "$s is not executable"; exit 1; }; done
diff -r "$C" "$B/check/CilpaComponent.pkg/Payload/Cilpa.component"; diff -r "$V" "$B/check/CilpaVst3.pkg/Payload/Cilpa.vst3"
echo "built $B/Cilpa-$VER.pkg"; lipo -info "$C/Contents/MacOS/Cilpa" "$V/Contents/MacOS/Cilpa"

if [ "${1:-}" = test ]; then
  T="$HOME/Library/Audio/Plug-Ins/Components/Cilpa build test.component"
  [ -e "$T" ] && { echo "a test copy already exists at $T, stopping"; exit 1; }
  mkdir -p "$(dirname "$T")"; trap 'rm -rf "$T"' EXIT; cp -R "$C" "$T"
  for set in ":CFBundleIdentifier audio.cilpa.buildtest" ":AudioComponents:0:subtype ClpT" ":AudioComponents:0:name internetadraugi: Cilpa (build test)"; do /usr/libexec/PlistBuddy -c "Set $set" "$T/Contents/Info.plist"; done
  codesign --force --timestamp=none -s - "$T"
  sleep 12 # macOS needs a moment to notice the new component
  clang++ -std=c++17 -fobjc-arc -O1 tools/hosttest.mm -o "$B/hosttest" $FW
  auval -v aumu ClpT Dvis > "$B/auval.txt" 2>&1 && echo "auval passed" || { echo "auval FAILED"; tail -40 "$B/auval.txt"; exit 1; }
  "$B/hosttest" "$B" 2>&1 | tee "$B/hosttest.txt"
  ! grep -qE "FAIL|SILENT" "$B/hosttest.txt" && grep -q "^done" "$B/hosttest.txt" || { echo "test host FAILED"; exit 1; }
  rm -rf "$T"

  HF="-std=c++17 -O1 -DRELEASE=1 -DNDEBUG '-I$SDK' -w"
  compile host "$HF" "${COMMON[@]}" "$P"/common/{memorystream,readfile,commonstringconvert}.cpp "$P"/common/threadchecker_mac.mm "$P"/vst/hosting/module_mac.mm "$P"/vst/hosting/{module,hostclasses,parameterchanges,eventlist,pluginterfacesupport,processdata,connectionproxy,plugprovider}.cpp "$P"/vst/vstpresetfile.cpp "$P"/vst/utility/{stringconvert,testing,vst2persistence}.cpp; HOST_O=("${OBJS[@]}")
  # [!m]: miditovsttest.cpp needs the SDK's audiohost sample and only runs in the validator's own -selftest
  compile host "$HF" "$P"/main/moduleinit.cpp "$P"/vst/moduleinfo/moduleinfoparser.cpp "$P"/vst/hosting/test/[!m]*.cpp "$P"/vst/testsuite/*.cpp "$P"/vst/testsuite/*/*.cpp "$SDK"/public.sdk/samples/vst-hosting/validator/source/*.cpp
  clang++ -o "$B/validator" "${HOST_O[@]}" "${OBJS[@]}" -framework Cocoa
  compile host "$HF -x objective-c++ -fobjc-arc" tools/hosttest.cpp; clang++ -fobjc-arc -o "$B/vst3test" "${HOST_O[@]}" "${OBJS[@]}" -framework Cocoa -framework WebKit
  "$B/validator" "$V" > "$B/validator.txt" 2>&1 && echo "validator passed: $(tail -1 "$B/validator.txt")" || { echo "validator FAILED"; tail -40 "$B/validator.txt"; exit 1; }
  "$B/vst3test" "$V" check 2>&1 | tee "$B/vst3test.txt"; "$B/vst3test" "$V" window 5 "$B" 2>&1 | tee -a "$B/vst3test.txt"
  ! grep -qE "FAIL" "$B/vst3test.txt" && [ "$(grep -c "^closed cleanly" "$B/vst3test.txt")" = 2 ] || { echo "VST3 test host FAILED"; exit 1; }
  echo "all Mac tests passed"
fi
