#!/bin/bash
# Builds and runs tests/mss_test.cpp: the Miles stream API (compat/src/sound_mss.cpp) on miniaudio's null backend, and the
# unchanged game _Common/Music2.cpp compiled against compat/ff_api_mss.h. Headless, no audio device. Exit code != 0 on failure.
# Optional: a real game .ogg is played too if one is found in ../run or ../FlyffPC5-src/FlyffPC5/Resource/Music.
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
B="$HERE/build/mss"
mkdir -p "$B"
xcrun clang++ -std=c++17 -O2 -arch arm64 -c "$HERE/compat/src/sound_miniaudio.mm" -o "$B/sound_miniaudio.o"
xcrun clang++ -std=gnu++17 -O1 -arch arm64 -Wall -I"$HERE/compat" -c "$HERE/compat/src/sound_mss.cpp" -o "$B/sound_mss.o"  # "plain", as in the Makefile
n=$(nm -gU "$B/sound_mss.o" | grep -c ' T _AIL_')
[ "$n" = 13 ] || { echo "sound_mss.o exports $n AIL_ functions, expected 13"; exit 1; }
"$HERE/tools/cc.sh" "$HERE/tests/mss_test.cpp" -include "$HERE/compat/ff_api_mss.h" -O1 -c -o "$B/mss_test.o"
# -dead_strip: CMusicMng::LoadScript (Music2.cpp, unused here) would pull in CScript
xcrun clang++ -arch arm64 -Wl,-dead_strip "$B/sound_miniaudio.o" "$B/sound_mss.o" "$B/mss_test.o" -o "$B/mss_test"
ogg=$(find "$HERE/../run" "$HERE/../FlyffPC5-src/FlyffPC5/Resource/Music" -iname '*.ogg' -size -1000k 2>/dev/null | head -1 || true)
"$B/mss_test" "$B/data" "$ogg"
