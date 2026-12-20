#!/bin/bash
# Builds and runs tests/app_test.cpp headless (SDL offscreen driver, lavapipe CPU Vulkan).
# The game's _DirectX framework files are compiled exactly like the game (tools/cc.sh) except that a stand-in
# stdafx.h (written below) replaces the game's, so no other game code is needed.
# usage: tests/run_app_test.sh            exit code 0 = all checks passed
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"                 # .../macport
PROG="$(cd "$HERE/../SourceFlyFF/Program" && pwd)"
OUT="$HERE/build/user/app_test"; INC="$OUT/inc"; OBJ="$OUT/obj"
DXVK="$HERE/deps/dxvk-install"; VK="$HERE/deps/vk"
mkdir -p "$INC" "$OBJ" "$OUT/cache"

cat > "$INC/stdafx.h" <<'EOF'
// app_test stand-in for Neuz/StdAfx.h: just the D3D framework, no game (no __CLIENT).
#pragma once
#include "memtrace.h"
#include "dxutil.h"
#include "d3denumeration.h"
#include "d3dsettings.h"
#include "d3dapp.h"
#include "d3dutil.h"
#define _PROFILE(name)
#define CHECK1()
#define CHECK2(a)
void SetFST();
int GetLanguage();
struct FFTestOption { BOOL m_bStartFullScreen; };
extern FFTestOption g_Option;
int MultiByteToWideCharEx(UINT cp, DWORD flags, LPCSTR src, int n, LPWSTR dst, int dn);            // _Common/scanner.h
int WideCharToMultiByteEx(UINT cp, DWORD flags, LPCWSTR src, int n, LPSTR dst, int dn, LPCSTR def, LPBOOL used);
EOF

SDLC=$(pkg-config --cflags sdl3)
cc() {  # <source> <object> [extra flags]: compile like the game, rebuild only when out of date
  local src=$1 obj=$2; shift 2
  if [ ! -f "$obj" ] || [ "$src" -nt "$obj" ] || [ "$INC/stdafx.h" -nt "$obj" ] || [ "$HERE/compat/ff_api_user.h" -nt "$obj" ]; then
    "$HERE/tools/cc.sh" "$src" "$@" -c -o "$obj"
  fi
}
for f in d3dapp d3denumeration d3dsettings d3dutil dxutil; do cc "$PROG/_DirectX/$f.cpp" "$OBJ/$f.o" -iquote "$INC"; done
for f in user_win user_cursor user_misc; do cc "$HERE/compat/src/$f.cpp" "$OBJ/$f.o" $SDLC; done
cc "$HERE/tests/app_test.cpp" "$OBJ/app_test.o" -iquote "$INC" $SDLC
# The kernel package's CRT/code-page layer (real MultiByteToWideChar etc.); app_test.cpp has weak fallbacks.
cc "$HERE/compat/src/kernel_crt.cpp" "$OBJ/kernel_crt.o" || { echo "warning: kernel_crt.cpp does not build; using test stand-ins"; rm -f "$OBJ/kernel_crt.o"; }

xcrun clang++ -arch arm64 "$OBJ"/*.o -o "$OUT/app_test" $(pkg-config --libs sdl3) -liconv \
  -L"$DXVK/lib" -ldxvk_d3d9 -Wl,-rpath,"$DXVK/lib" -Wl,-rpath,"$VK/lib" \
  -Wl,-dead_strip   # drops unused d3dutil/dxutil helpers that need D3DX / more kernel calls

cd "$PROG/Neuz"                                          # the game's working directory layout (res/ cursors)
NEUZ_DIR="$PROG/Neuz" SDL_VIDEODRIVER=offscreen DXVK_WSI_DRIVER=SDL3 VK_DRIVER_FILES="$VK/icd.d/lvp_icd.json" \
DXVK_SHADER_CACHE_PATH="$OUT/cache" DXVK_LOG_PATH="$OUT" DXVK_LOG_LEVEL=warn "$OUT/app_test"
