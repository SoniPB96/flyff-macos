#!/bin/bash
# Builds and runs tests/sound_test.cpp (headless, miniaudio null backend) and tests/misc_test.cpp.
# Exit code != 0 if either fails.
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
B="$HERE/build/sound/test"
mkdir -p "$B"
xcrun clang++ -std=c++17 -O2 -arch arm64 -c "$HERE/compat/src/sound_miniaudio.mm" -o "$B/sound_miniaudio.o"
"$HERE/tools/cc.sh" "$HERE/tests/sound_test.cpp" -O1 -c -o "$B/sound_test.o"   # includes sound_dsutil.cpp + sound_music.cpp
xcrun clang++ -arch arm64 "$B/sound_miniaudio.o" "$B/sound_test.o" -o "$B/sound_test"
for f in compat/src/misc_win32.cpp compat/src/misc_game.cpp tests/misc_test.cpp; do
  "$HERE/tools/cc.sh" "$HERE/$f" -O1 -c -o "$B/$(basename "${f%.*}").o"
done
xcrun clang++ -arch arm64 "$B/misc_win32.o" "$B/misc_game.o" "$B/misc_test.o" -o "$B/misc_test"
rc=0
"$B/sound_test" "$B/data" || rc=1
"$B/misc_test" || rc=1
exit $rc
