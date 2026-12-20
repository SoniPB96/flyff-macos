#!/bin/bash
# Builds and runs the d3dx package test headless (SDL offscreen video + lavapipe CPU Vulkan), like `make -C tests smoke`.
# Objects and generated test images go to build/d3dx/. Exit code = the test's (0 = all checks passed).
#   --real-gdi   link the gdi package (gdi_api.cpp + gdi_coretext.mm) instead of the test's fake GDI
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
export FF_RESOURCE="${FF_RESOURCE:-$ROOT/../SourceFlyFF/Resource}"   # shader sources of the game
OUT="$ROOT/build/d3dx"
DXVK="$ROOT/deps/dxvk-install"
VK="$ROOT/deps/vk"
mkdir -p "$OUT/test" "$OUT/cache"

objs=()
for src in $(cat "$ROOT/build/d3dx.sources"); do
  o="$OUT/$(basename "${src%.cpp}").o"
  if [ ! -f "$o" ] || [ "$ROOT/$src" -nt "$o" ] || [ "$ROOT/compat/ff_api_d3dx.h" -nt "$o" ]; then
    "$ROOT/tools/cc.sh" "$src" -O1 -g -c -o "$o"
  fi
  objs+=("$o")
done
extra=()
if [ "${1:-}" = --real-gdi ]; then
  mkdir -p "$OUT/gdi"
  "$ROOT/tools/cc.sh" tests/d3dx_test.cpp -O1 -g -DD3DX_TEST_REAL_GDI -c -o "$OUT/gdi/d3dx_test.o"
  "$ROOT/tools/cc.sh" compat/src/gdi_api.cpp -O1 -c -o "$OUT/gdi/gdi_api.o"
  xcrun clang++ -std=c++17 -arch arm64 -O1 -c "$ROOT/compat/src/gdi_coretext.mm" -o "$OUT/gdi/gdi_coretext.o"
  objs+=("$OUT/gdi/d3dx_test.o" "$OUT/gdi/gdi_api.o" "$OUT/gdi/gdi_coretext.o")
  extra=(-framework CoreText -framework CoreGraphics -framework CoreFoundation)
else
  "$ROOT/tools/cc.sh" tests/d3dx_test.cpp -O1 -g -c -o "$OUT/d3dx_test.o"
  objs+=("$OUT/d3dx_test.o")
fi
xcrun clang++ -arch arm64 "${objs[@]}" ${extra[@]+"${extra[@]}"} -o "$OUT/d3dx_test" $(pkg-config --libs sdl3) \
  -L"$DXVK/lib" -ldxvk_d3d9 -Wl,-rpath,"$DXVK/lib" -Wl,-rpath,"$VK/lib"

cd "$OUT"
DXVK_WSI_DRIVER=SDL3 DXVK_LOG_PATH="$OUT" DXVK_SHADER_CACHE_PATH="$OUT/cache" DXVK_LOG_LEVEL=warn \
SDL_VIDEODRIVER=offscreen VK_DRIVER_FILES="$VK/icd.d/lvp_icd.json" \
  exec ./d3dx_test "$OUT/test"
