#!/bin/bash
# Builds the Linux version of Cilpa: a 64-bit VST3 and its download, a .tar.gz with an install script.
# Needs: pip install ziglang (0.17.1 was used). It is the compiler, and keeps the result running on systems as old as glibc 2.28 (2018).
#   SDK = folder with the VST3 SDK 3.8.1 repositories "base", "pluginterfaces", "public.sdk" (github.com/steinbergmedia)
#   ./build.sh          build into $OUT (default ./build)
#   ./build.sh tests    also build Steinberg's validator and Cilpa's own test host, with g++ and libx11-dev
set -euo pipefail
cd "$(dirname "$0")"
: "${SDK:?}"; OUT=${OUT:-build}; mkdir -p "$OUT/o/plug" "$OUT/o/host"; OUT=$(cd "$OUT" && pwd); O=$OUT/o
VER=$(sed -n 's/.*CILPA_VERSION "\(.*\)"/\1/p' ../src/Version.h)
ZIG="python3 -m ziglang c++ -target x86_64-linux-gnu.2.28"
FLAGS="-std=c++17 -O2 -DRELEASE=1 -DNDEBUG -fPIC -fvisibility=hidden -fno-sanitize=undefined -I$SDK"
WARN="-Wno-pragma-pack -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation"
P=$SDK/public.sdk/source

# compile <folder> <compiler and flags> -- <sources>: four at a time, only what changed
compile() {
  local dir=$O/$1 cc=$2; shift 2; OBJS=(); local todo=()
  for s in "$@"; do local o="$dir/$(echo "${s#"$SDK"/}" | tr '/.' '__').o"; OBJS+=("$o"); if [ ! -e "$o" ] || [ "$s" -nt "$o" ] || { [ "${s#"$SDK"}" = "$s" ] && [ -n "$(find ../src . -name '*.h' -newer "$o")" ]; }; then todo+=("$s" "$o"); fi; done
  [ ${#todo[@]} = 0 ] || printf '%s\0' "${todo[@]}" | xargs -0 -n2 -P "$(nproc)" bash -c "$cc"' -c "$0" -o "$1" || exit 255'
}
COMMON=("$SDK"/base/source/{baseiids,fbuffer,fdebug,fobject,fstreamer,fstring,timer,updatehandler}.cpp "$SDK"/base/thread/source/{fcondition,flock}.cpp
  "$SDK"/pluginterfaces/base/{conststringtable,coreiids,funknown,ustring}.cpp "$P"/common/{commoniids,pluginview}.cpp "$P"/vst/vstinitiids.cpp)
compile plug "$ZIG $FLAGS -w" "${COMMON[@]}" "$P"/main/{linuxmain,pluginfactory,moduleinit}.cpp "$P"/vst/{vstcomponentbase,vstsinglecomponenteffect,vstbus,vstparameters}.cpp; SDK_O=("${OBJS[@]}")
compile plug "$ZIG $FLAGS $WARN" ../src/CilpaVst3.cpp WebWindow.cpp

B="$OUT/Cilpa.vst3"; rm -rf "$B"; A=$B/Contents/x86_64-linux; mkdir -p "$A" "$B/Contents/Resources"
echo '{ global: ModuleEntry; ModuleExit; GetPluginFactory; local: *; };' > "$O/exports.map"
# "nodelete": once loaded it stays, because zig leaves no code that would tidy up its static objects on unloading
$ZIG -shared -s -Wl,--version-script="$O/exports.map" -Wl,-z,defs -Wl,-z,nodelete -o "$A/Cilpa.so" "${SDK_O[@]}" "${OBJS[@]}" -ldl -lpthread
$ZIG $FLAGS $WARN -s window.cpp -o "$A/cilpa-window" -ldl
FONT=$(base64 -w0 ../ui/cilpa-mincho.woff2) # the page, in one piece: font and script inside, plus the way it talks to the window
awk -v f="$FONT" '/<script src="cilpa.js">/ {
    print "<script>window.onCilpaMessage = m => webkit.messageHandlers.host.postMessage([m.t, m.i ?? m.n ?? -1, m.v ?? 0, m.name ?? \"\"].join(\"\\n\"));</script>"
    print "<script>"; while ((getline line < "../ui/cilpa.js") > 0) print line; print "</script>"; next }
  { sub(/cilpa-mincho\.woff2/, "data:font/woff2;base64," f); print }' ../ui/index.html > "$B/Contents/Resources/index.html"
cat ../LICENSE <(echo) ../THIRD-PARTY-LICENSES.txt > "$B/Contents/Resources/Licenses.txt"
echo "built $B"; for f in "$A"/*; do echo "$(basename "$f") needs: $(objdump -p "$f" | awk '/NEEDED/ {printf "%s ", $2}') up to $(objdump -T "$f" | grep -o 'GLIBC_[0-9.]*' | sort -Vu | tail -1)"; done

$ZIG $FLAGS $WARN -s ../tools/oldcopies.cpp -o "$OUT/oldcopies" -ldl
if [ -e install.sh ]; then
  N="Cilpa-$VER-linux"; rm -rf "${OUT:?}/$N"; mkdir "$OUT/$N"; cp -R "$B" "$OUT/$N/"; cp "$OUT/oldcopies" install.sh ../LICENSE ../THIRD-PARTY-LICENSES.txt "$OUT/$N/"; sed "s/@VER@/$VER/g" README.txt > "$OUT/$N/README.txt"
  chmod 755 "$OUT/$N/install.sh" "$OUT/$N/oldcopies" "$OUT/$N/Cilpa.vst3/Contents/x86_64-linux/"*
  tar -C "$OUT" --owner=0 --group=0 --numeric-owner --sort=name -czf "$OUT/$N.tar.gz" "$N"; echo "built $OUT/$N.tar.gz"
fi

if [ "${1:-}" = tests ]; then
  G="g++ -std=c++17 -O1 -DRELEASE=1 -DNDEBUG -I$SDK -w"
  compile host "$G" "${COMMON[@]}" "$P"/common/{memorystream,readfile,commonstringconvert,threadchecker_linux}.cpp "$P"/vst/hosting/{module_linux,module,hostclasses,parameterchanges,eventlist,pluginterfacesupport,processdata,connectionproxy,plugprovider}.cpp "$P"/vst/vstpresetfile.cpp "$P"/vst/utility/{stringconvert,testing,vst2persistence}.cpp; HOST_O=("${OBJS[@]}")
  compile host "$G" "$P"/main/moduleinit.cpp "$P"/vst/moduleinfo/moduleinfoparser.cpp "$P"/vst/hosting/test/*.cpp "$P"/vst/testsuite/*.cpp "$P"/vst/testsuite/*/*.cpp "$SDK"/public.sdk/samples/vst-hosting/validator/source/*.cpp; VAL_O=("${OBJS[@]}")
  compile host "$G" ../tools/hosttest.cpp; TEST_O=("${OBJS[@]}")
  g++ -o "$OUT/validator" "${HOST_O[@]}" "${VAL_O[@]}" -ldl -lpthread & g++ -o "$OUT/hosttest" "${HOST_O[@]}" "${TEST_O[@]}" -ldl -lpthread -lX11; wait $!
  echo "built the tests"
fi
