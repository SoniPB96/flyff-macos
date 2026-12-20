#!/bin/bash
# Builds and runs tests/web_test.cpp: the WebView2 COM layer (compat/src/web_webview2.cpp) against a mock backend,
# on the port's real message loop (user_win.cpp, SDL offscreen video) - no window server needed.
# The WKWebView backend (web_webview2.mm) is only compiled here; tests/run_web_gui_test.sh runs it in a real window.
# usage: tests/run_web_test.sh        exit code 0 = all checks passed
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
B="$HERE/build/web/test"
mkdir -p "$B"
[ -f "$HERE/deps/webview2/WebView2.h" ] || "$HERE/deps/fetch_webview2.sh"
SDLC=$(pkg-config --cflags sdl3)
cc() { "$HERE/tools/cc.sh" "$1" -O1 -g $SDLC -c -o "$B/$(basename "${1%.*}").o"; }
cc "$HERE/compat/src/web_webview2.cpp"
cc "$HERE/tests/web_test.cpp"
for f in user_win user_misc user_cursor kernel_crt misc_game; do cc "$HERE/compat/src/$f.cpp"; done
xcrun clang++ -std=gnu++17 -arch arm64 -I"$HERE/compat" $SDLC -O1 -g -c "$HERE/compat/src/web_webview2.mm" -o "$B/web_webview2_mm.o"
xcrun clang++ -arch arm64 "$B/web_test.o" "$B/web_webview2.o" "$B"/user_*.o "$B/kernel_crt.o" "$B/misc_game.o" \
  -o "$B/web_test" $(pkg-config --libs sdl3) -liconv -Wl,-dead_strip -Wl,-rpath,"$HERE/deps/vk/lib"

# ff_open_url (the NewWindowRequested default) runs FF_URL_OPENER instead of /usr/bin/open: record the URLs.
printf '#!/bin/sh\necho "$1" >> "%s"\n' "$B/opened.txt" > "$B/opener.sh"
chmod +x "$B/opener.sh"
: > "$B/opened.txt"
# CreateWindow makes a Vulkan-capable SDL window: needs the Vulkan loader (deps/vk) even with the offscreen driver.
SDL_VIDEODRIVER=offscreen VK_DRIVER_FILES="$HERE/deps/vk/icd.d/lvp_icd.json" FF_URL_OPENER="$B/opener.sh" FF_WEB_OPENED="$B/opened.txt" "$B/web_test"
