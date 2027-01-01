#!/bin/sh
# Baut den Pokersolver.
#   ./bauen.sh          nur für diesen Rechner (braucht g++ ab 11 oder clang++ ab 14)
#   ./bauen.sh alle     für Linux, Windows und macOS (braucht Zig, sonst nichts)
#   ./bauen.sh test     baut und startet alle Tests (dauert einige Minuten), mit Namen nur einen: test hh
# Ergebnis: Ordner dist
set -e
export LC_ALL=C # gleiche Reihenfolge der Dateien auf jedem Rechner, damit überall dieselben Programme entstehen
cd "$(dirname "$0")"
HIER=$(pwd -W 2>/dev/null || pwd); SRC="$HIER/engine/src"; BAU=${BAU:-"$HIER/build"}; DIST="$HIER/dist"; VERSION=$(sed -n 's/.*APP_VERSION = "\(.*\)".*/\1/p' "$SRC/app.cpp")
mkdir -p "$BAU" "$DIST"
SQL="-DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_DQS=0 -DSQLITE_DEFAULT_MEMSTATUS=0"
WARN="-Wall -Wextra -Wno-psabi"

# Dieser Rechner: Prozessor, Bibliotheken, Name des Programms
case "$(uname -m)" in x86_64|amd64) A=x64;; *) A=arm64;; esac
case "$(uname -s)" in
  Darwin) LIB=""; PROG=pokersolver;;
  MINGW*|MSYS*|CYGWIN*) LIB="-static -lws2_32 -lshell32 -lole32 -luuid"; PROG=Pokersolver.exe;;
  *) LIB="-static-libstdc++ -static-libgcc -lpthread"; PROG=pokersolver;;
esac

# Übersetzer: Zig, wenn für alle Systeme gebaut wird
if [ -z "$ZIG" ]; then if command -v zig >/dev/null 2>&1; then ZIG=zig; elif python3 -c 'import ziglang' >/dev/null 2>&1; then ZIG="python3 -m ziglang"; fi; fi
if command -v g++ >/dev/null 2>&1; then HCXX=g++; HCC=gcc; elif command -v clang++ >/dev/null 2>&1; then HCXX=clang++; HCC=clang; elif [ -n "$ZIG" ]; then HCXX="$ZIG c++"; HCC="$ZIG cc"; else echo "Es fehlt ein C++-Übersetzer (g++, clang++ oder Zig)."; exit 1; fi

# g++ legt unter Windows AVX-Werte nicht ausgerichtet auf den Stapel (GCC-Fehler 54412) und stürzt dann ab: unausgerichtet laden
AVX=""; if [ "$PROG" = Pokersolver.exe ] && echo 'int x;' > "$BAU/avx.cpp" && $HCXX -Wa,-muse-unaligned-vector-move -c "$BAU/avx.cpp" -o "$BAU/avx.tmp" 2>/dev/null; then AVX="-Wa,-muse-unaligned-vector-move"; fi

# Oberfläche einpacken
$HCXX -std=c++20 -O1 "$HIER/engine/tools/embed.cpp" -o "$BAU/embed"
"$BAU/embed" "$HIER/web" "$SRC/assets.inc"

# bau <Name> <C++-Übersetzer> <C-Übersetzer> <Architektur x64|arm64> <Zusatz beim Linken> <Ziel>
bau() {
  O="$BAU/$1"; mkdir -p "$O"; pids=""
  case "$2" in "$ZIG "*) V2=x86_64_v2; V3=x86_64_v3;; *) V2=x86-64-v2; V3=x86-64-v3;; esac # Zig schreibt die Namen anders
  for f in "$SRC"/*.cpp; do
    b=$(basename "$f" .cpp); o="$O/$b.o"
    if [ "$4" = x64 ]; then fl="-march=$V2"; [ "$b" = kernels_avx2 ] && { fl="-march=$V3"; [ "$1" = hier ] && fl="$fl $AVX"; }; else fl=""; fi
    if [ ! -f "$o" ] || [ -n "$(find "$SRC" -newer "$o" \( -name '*.hpp' -o -name '*.inc' -o -path "$f" \) | head -1)" ]; then
      $2 -std=c++20 -O3 $fl -ffp-contract=fast $WARN -c "$f" -o "$o" & pids="$pids $!"
      [ "$(echo $pids | wc -w)" -ge "${JOBS:-4}" ] && { for p in $pids; do wait "$p"; done; pids=""; }
    fi
  done
  for p in $pids; do wait "$p"; done
  [ -f "$O/sqlite3.obj" ] || $3 -O2 $SQL -c "$HIER/engine/third_party/sqlite/sqlite3.c" -o "$O/sqlite3.obj"
  eval "$2 -O2 \"$O\"/*.o \"$O/sqlite3.obj\" $5 -o \"$6\""
  echo "fertig: $6"
}

if [ "$1" = test ]; then
  bau hier "$HCXX" "$HCC" $A "$LIB" "$BAU/pokersolver-test"
  T="$BAU/test"; rm -rf "$T"; mkdir -p "$T"; schlecht=""
  for o in "$BAU"/hier/*.o "$BAU/hier/sqlite3.obj"; do case "$o" in */main.o) ;; *) printf '"%s"\n' "$o";; esac; done > "$T/teile.txt"
  for t in ${2:-eval hh net hu preflop spot review store}; do
    $HCXX -std=c++20 -O2 -Wno-psabi "$HIER/engine/tests/test_$t.cpp" @"$T/teile.txt" $LIB -o "$T/test_$t"
    case $t in spot) set -- "$T";; review) set -- "$T" "$HIER/engine/tests/beispiele/"*.txt;; store) set -- "$T" 4 "$HIER/engine/tests/beispiele/"*.txt;; *) set --;; esac
    echo "== $t"; if "$T/test_$t" "$@" > "$T/$t.txt" 2>&1; then echo "ok"; else schlecht="$schlecht $t"; grep -E "FEHL" "$T/$t.txt" | head -5 || true; fi
  done
  [ -z "$schlecht" ] && echo "Alle Tests bestanden." || { echo "Fehler in:$schlecht (Ausgaben in $T)"; exit 1; }
  exit 0
fi

if [ "$1" != alle ]; then
  [ $PROG = Pokersolver.exe ] && LIB="$LIB -mwindows" # unter Windows ohne Konsolenfenster
  bau hier "$HCXX" "$HCC" $A "$LIB" "$DIST/$PROG"
  exit 0
fi

[ -n "$ZIG" ] || { echo "Für alle Systeme wird Zig gebraucht: https://ziglang.org/download/ oder pip install ziglang"; exit 1; }
WEG="-s" # ohne Namen und Pfade vom Rechner, auf dem gebaut wird
bau linux-x64     "$ZIG c++ -target x86_64-linux-musl"   "$ZIG cc -target x86_64-linux-musl"   x64   "-static $WEG" "$DIST/pokersolver-linux-x64"
bau linux-arm64   "$ZIG c++ -target aarch64-linux-musl"  "$ZIG cc -target aarch64-linux-musl"  arm64 "-static $WEG" "$DIST/pokersolver-linux-arm64"
$ZIG rc "$HIER/engine/res/windows.rc" "$BAU/windows.res"
bau windows-x64   "$ZIG c++ -target x86_64-windows-gnu"  "$ZIG cc -target x86_64-windows-gnu"  x64   "\"$BAU/windows.res\" -static $WEG -Wl,--subsystem,windows -lws2_32 -lshell32 -lole32 -luuid" "$DIST/Pokersolver-Windows.exe"
bau macos-arm64   "$ZIG c++ -target aarch64-macos.12.0"  "$ZIG cc -target aarch64-macos.12.0"  arm64 "$WEG" "$BAU/pokersolver-macos-arm64"
bau macos-x64     "$ZIG c++ -target x86_64-macos.12.0"   "$ZIG cc -target x86_64-macos.12.0"   x64   "$WEG" "$BAU/pokersolver-macos-x64"
rm -f "$DIST"/*.pdb

# macOS: ein Programm für beide Prozessoren, als App verpackt
$HCXX -std=c++20 -O1 "$HIER/engine/tools/macos_app.cpp" -o "$BAU/macos_app"
"$BAU/macos_app" "$BAU/pokersolver-macos-arm64" "$BAU/pokersolver-macos-x64" "$DIST/Pokersolver-macOS.zip" "$VERSION" "$HIER/engine/res/symbol.icns"
ls -la "$DIST"
