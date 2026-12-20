#!/bin/bash
# Builds and runs tests/user2_test.cpp (package "user2") headless: SDL offscreen video, compiled like the game.
# Objects and the binary go to build/user2/. Exit code 0 = all checks passed.
# FF_USER2_GAMMA_SET=1 also writes the current gamma ramp back (macOS then restores the display's ColorSync tables
# at exit, undoing any ramp another program has set).
# Real-window checks (gamma dimming, Dock bounce of FlashWindowEx, Sleep(1000) jitter in the background) need a
# normal Terminal: after this script run  build/user2/user2_test --gui  there and follow its prompts.
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$HERE/build/user2"
mkdir -p "$OUT"
SDLC=$(pkg-config --cflags sdl3)
objs=()
pids=()
for f in $(grep -hv '^#' "$HERE/build/user2.sources" "$HERE/build/kernel.sources" "$HERE/build/sys.sources") \
         compat/src/user_win.cpp compat/src/user_misc.cpp compat/src/user_cursor.cpp compat/src/gdi_api.cpp \
         compat/src/misc_win32.cpp tests/user2_test.cpp; do
  o="$OUT/$(basename "${f%.*}").o"
  case "$f" in
    *.mm) xcrun clang++ -std=gnu++17 -arch arm64 -I"$HERE/compat" $SDLC -g -c "$HERE/$f" -o "$o" & ;;
    *) "$HERE/tools/cc.sh" "$HERE/$f" $SDLC -g -c -o "$o" & ;;
  esac
  pids+=($!)
  [ "$f" = tests/user2_test.cpp ] || objs+=("$o")
  while [ "$(jobs -r | wc -l)" -ge 4 ]; do sleep 0.2; done
done
xcrun clang++ -std=c++17 -arch arm64 -g -c "$HERE/compat/src/gdi_coretext.mm" -o "$OUT/gdi_coretext.o" & pids+=($!)
objs+=("$OUT/gdi_coretext.o")
for p in "${pids[@]}"; do wait "$p"; done   # fails the script on any compile error
xcrun clang++ -arch arm64 "${objs[@]}" "$OUT/user2_test.o" -o "$OUT/user2_test" $(pkg-config --libs sdl3) -liconv \
  -framework Foundation -framework AppKit -framework CoreGraphics -framework CoreText -framework CoreFoundation \
  -Wl,-rpath,"$HERE/deps/vk/lib"
cd "$OUT"
# CreateWindow makes a Vulkan-capable SDL window: needs the Vulkan loader (deps/vk) even with the offscreen driver.
SDL_VIDEODRIVER=offscreen VK_DRIVER_FILES="$HERE/deps/vk/icd.d/lvp_icd.json" ./user2_test
