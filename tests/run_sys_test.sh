#!/bin/bash
# Builds and runs tests/sys_test.cpp (package "sys") headless with the game's compiler flags.
# Objects, binaries and the scratch HOME go to build/sys/. Exit code 0 = all checks passed.
#   1. sys_test            everything, registry written under the scratch HOME
#   2. sys_test --reopen   a second process reads the registry back from disk, then deletes it
#   3. sys_test_strong --modules   built with strong WebView2 functions (what the web package adds):
#                          GetProcAddress must return those instead of the weak defaults
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$HERE/build/sys"
mkdir -p "$OUT"
SDLC=$(pkg-config --cflags sdl3)
objs=()
pids=()
for f in $(grep -hv '^#' "$HERE/build/sys.sources" "$HERE/build/kernel.sources") compat/src/misc_win32.cpp tests/sys_test.cpp; do
  o="$OUT/$(basename "${f%.*}").o"
  "$HERE/tools/cc.sh" "$HERE/$f" $SDLC -g -c -o "$o" &
  pids+=($!)
  [ "$f" = tests/sys_test.cpp ] || objs+=("$o")
  while [ "$(jobs -r | wc -l)" -ge 4 ]; do sleep 0.2; done
done
"$HERE/tools/cc.sh" "$HERE/tests/sys_test.cpp" $SDLC -DFF_TEST_STRONG_WEBVIEW2 -g -c -o "$OUT/sys_test_strong.o" &
pids+=($!)
for p in "${pids[@]}"; do wait "$p"; done   # fails the script on any compile error
LIBS="-liconv $(pkg-config --libs sdl3)"
xcrun clang++ -arch arm64 "${objs[@]}" "$OUT/sys_test.o" $LIBS -o "$OUT/sys_test"
xcrun clang++ -arch arm64 "${objs[@]}" "$OUT/sys_test_strong.o" $LIBS -o "$OUT/sys_test_strong"
rm -rf "$OUT/home" && mkdir -p "$OUT/home"
cd "$OUT"
export HOME="$OUT/home" FF_CODEPAGE=932 SDL_VIDEODRIVER=offscreen
./sys_test
./sys_test --reopen
./sys_test_strong --modules
