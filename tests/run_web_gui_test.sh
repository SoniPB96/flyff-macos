#!/bin/bash
# Builds and runs tests/web_gui_test.cpp: WebView2 layer + WKWebView backend in a real SDL window, loading
# https://example.com. Needs the window server and network: run it from a normal Terminal session.
# usage: tests/run_web_gui_test.sh [--build-only]      FF_WEB_GUI_HOLD=<s> (default 20) keeps the interactive page up
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
B="$HERE/build/web/gui"
mkdir -p "$B"
[ -f "$HERE/deps/webview2/WebView2.h" ] || "$HERE/deps/fetch_webview2.sh"
SDLC=$(pkg-config --cflags sdl3)
cc() { "$HERE/tools/cc.sh" "$1" -O1 -g $SDLC -c -o "$B/$(basename "${1%.*}").o"; }
cc "$HERE/compat/src/web_webview2.cpp"
cc "$HERE/tests/web_gui_test.cpp"
for f in user_win user_misc user_cursor kernel_crt misc_game; do cc "$HERE/compat/src/$f.cpp"; done
xcrun clang++ -std=gnu++17 -arch arm64 -I"$HERE/compat" $SDLC -O1 -g -c "$HERE/compat/src/web_webview2.mm" -o "$B/web_webview2_mm.o"
xcrun clang++ -arch arm64 "$B"/*.o -o "$B/web_gui_test" $(pkg-config --libs sdl3) -liconv \
  -framework AppKit -framework Foundation -Wl,-dead_strip -Wl,-rpath,"$HERE/deps/vk/lib"
[ "${1:-}" = "--build-only" ] && { echo "built $B/web_gui_test"; exit 0; }
# CreateWindow makes a Vulkan-capable SDL window, so SDL needs the Vulkan loader (deps/vk); nothing renders.
VK_DRIVER_FILES="$HERE/deps/vk/icd.d/lvp_icd.json" "$B/web_gui_test"
