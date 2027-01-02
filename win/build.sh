#!/bin/bash
# Builds the Windows version of Cilpa on Linux: a 64-bit VST3 and its .exe installer.
# Needs: apt install g++-mingw-w64-x86-64-posix nsis
#   SDK = folder with the VST3 SDK 3.8.1 repositories "base", "pluginterfaces", "public.sdk" (github.com/steinbergmedia)
#   WV  = the unpacked NuGet package Microsoft.Web.WebView2 (1.0.4443.33 was used)
#   ./build.sh          build into $OUT (default ./build)
#   ./build.sh tests    also build Steinberg's validator and Cilpa's own test host
set -euo pipefail
cd "$(dirname "$0")"
: "${SDK:?}" "${WV:?}"; OUT=${OUT:-build}; mkdir -p "$OUT/o"; OUT=$(cd "$OUT" && pwd); O=$OUT/o
export VER=$(sed -n 's/.*CILPA_VERSION "\(.*\)"/\1/p' ../src/Version.h)
CXX=x86_64-w64-mingw32-g++-posix
echo "#include <eventtoken.h>" > "$O/EventToken.h" # WebView2.h spells it as Windows does, where case does not matter
FLAGS="-std=c++17 -O2 -DRELEASE=1 -DNDEBUG -DUNICODE -D_UNICODE -DNOMINMAX -D_WIN32_WINNT=0x0A00 -I$SDK -isystem $WV/build/native/include -isystem $O"
LINK="-static -s -Wl,--no-insert-timestamp"

# the page, in one piece: font and script inside, plus the way a page talks to WebView2
FONT=$(base64 -w0 ../ui/cilpa-mincho.woff2)
awk -v f="$FONT" '/<script src="cilpa.js">/ {
    print "<script>window.onCilpaMessage = m => chrome.webview.postMessage([m.t, m.i ?? m.n ?? -1, m.v ?? 0, m.name ?? \"\"].join(\"\\n\"));"
    print "window.addEventListener(\"pointerup\", () => setTimeout(() => onCilpaMessage({ t: \"focus\" }), 0));</script>"
    print "<script>"; while ((getline line < "../ui/cilpa.js") > 0) print line; print "</script>"; next }
  { sub(/cilpa-mincho\.woff2/, "data:font/woff2;base64," f); print }' ../ui/index.html > "$O/index.html"

OBJS=()
cc() { # source [flags]: compiled only when something changed
  local o="$O/$(echo "$1" | sed "s|$SDK/||; s|[/.]|_|g").o"; OBJS+=("$o")
  if [ ! -e "$o" ] || [ "$1" -nt "$o" ] || { [ "${1#"$SDK"}" = "$1" ] && [ -n "$(find ../src . -name '*.h' -newer "$o")" ]; }; then echo "$1 ${2:-}" >> "$O/todo"; fi
}
compile() { [ -e "$O/todo" ] || return 0; xargs -P "$(nproc)" -d '\n' -I{} bash -c 'set -- {}; s=$1; shift; o="'"$O"'/$(echo "$s" | sed "s|'"$SDK"'/||; s|[/.]|_|g").o"; '"$CXX $FLAGS"' "$@" -c "$s" -o "$o" || { rm -f "$o"; exit 255; }' < "$O/todo"; rm "$O/todo"; }
rm -f "$O/todo"

P=$SDK/public.sdk/source
COMMON=("$SDK"/base/source/{baseiids,fbuffer,fdebug,fobject,fstreamer,fstring,timer,updatehandler}.cpp "$SDK"/base/thread/source/{fcondition,flock}.cpp
  "$SDK"/pluginterfaces/base/{conststringtable,coreiids,funknown,ustring}.cpp "$P"/common/{commoniids,pluginview}.cpp "$P"/vst/vstinitiids.cpp)
for f in "${COMMON[@]}"; do cc "$f" -w; done; COMMON_O=("${OBJS[@]}")
for f in "$P"/main/{dllmain,pluginfactory,moduleinit}.cpp "$P"/vst/{vstcomponentbase,vstsinglecomponenteffect,vstbus,vstparameters}.cpp; do cc "$f" -w; done
for f in ../src/CilpaVst3.cpp WebWindow.cpp; do cc "$f" "-Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation -Wno-cast-function-type -Wno-unknown-pragmas"; done
compile
x86_64-w64-mingw32-windres -I"$O" cilpa.rc "$O/cilpa.res.o"
B="$OUT/Cilpa.vst3"; rm -rf "$B"; mkdir -p "$B/Contents/x86_64-win" "$B/Contents/Resources"
$CXX -shared $LINK -o "$B/Contents/x86_64-win/Cilpa.vst3" "${OBJS[@]}" "$O/cilpa.res.o" -lole32 -luuid -lshell32 -lgdi32 -luser32
cp "$WV/build/native/x64/WebView2Loader.dll" "$B/Contents/x86_64-win/"
cat ../LICENSE <(echo) ../THIRD-PARTY-LICENSES.txt > "$B/Contents/Resources/Licenses.txt" # update that file when the SDK, WebView2 or the compiler changes
echo "built $B"; x86_64-w64-mingw32-objdump -p "$B/Contents/x86_64-win/Cilpa.vst3" | grep "DLL Name" | sort | tr -s '\n\t' ' '; echo

$CXX $FLAGS -Wall -municode $LINK -o "$OUT/oldcopies.exe" ../tools/oldcopies.cpp -lole32 -luuid -lshell32 -luserenv
if [ -e installer.nsi ]; then makensis -DOLDCOPIES="$OUT/oldcopies.exe" -V2 -DVER="$VER" -DBUNDLE="$B" -DOUT="$OUT/Cilpa-$VER-win.exe" installer.nsi; echo "built $OUT/Cilpa-$VER-win.exe"; fi

if [ "${1:-}" = tests ]; then
  H=("$P"/common/{memorystream,readfile,commonstringconvert,threadchecker_win32}.cpp "$P"/vst/hosting/{module_win32,module,hostclasses,parameterchanges,eventlist,pluginterfacesupport,processdata,connectionproxy,plugprovider}.cpp "$P"/vst/vstpresetfile.cpp "$P"/vst/utility/{stringconvert,testing,vst2persistence}.cpp)
  OBJS=(); for f in "${H[@]}"; do cc "$f" -w; done; HOST_O=("${COMMON_O[@]}" "${OBJS[@]}")
  OBJS=(); for f in "$P"/main/moduleinit.cpp "$P"/vst/moduleinfo/moduleinfoparser.cpp "$P"/vst/hosting/test/*.cpp "$P"/vst/testsuite/*.cpp "$P"/vst/testsuite/*/*.cpp "$SDK"/public.sdk/samples/vst-hosting/validator/source/*.cpp; do cc "$f" -w; done; VAL_O=("${OBJS[@]}")
  OBJS=(); cc ../tools/hosttest.cpp "-Wall -Wno-misleading-indentation -Wno-cast-function-type"; TEST_O=("${OBJS[@]}")
  compile
  $CXX $LINK -municode -o "$OUT/validator.exe" "${HOST_O[@]}" "${VAL_O[@]}" -lole32 -luuid -lshell32 -luser32
  $CXX $LINK -o "$OUT/hosttest.exe" "${HOST_O[@]}" "${TEST_O[@]}" -lole32 -luuid -lshell32 -luser32 -lgdi32
  echo "built the tests"
fi
