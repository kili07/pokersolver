#!/bin/sh
# Schneller Bau eines Testprogramms auf diesem Rechner: dev.sh tests/test_hu.cpp
set -e
cd "$(dirname "$0")"
OUT=${OUT:-/tmp/ps_build}
mkdir -p "$OUT"
for f in src/*.cpp; do
  o="$OUT/$(basename "$f" .cpp).o"
  if [ ! -f "$o" ] || [ -n "$(find src -newer "$o" \( -name '*.hpp' -o -name '*.inc' -o -path "$f" \) | head -1)" ]; then
    fl="-march=x86-64-v2"; [ "$(basename "$f")" = kernels_avx2.cpp ] && fl="-march=x86-64-v3"
    g++ -std=c++20 -O3 $fl -ffp-contract=fast -Wall -Wextra -Wno-psabi -c "$f" -o "$o" &
  fi
done
wait
g++ -std=c++20 -O2 -Wno-psabi "$1" $(ls "$OUT"/*.o | grep -v '/main.o') -lpthread -o "$OUT/$(basename "$1" .cpp)"
