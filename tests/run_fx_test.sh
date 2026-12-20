#!/bin/bash
# Builds and runs the fx package test headless (SDL offscreen video + lavapipe CPU Vulkan), like run_d3dx_test.sh.
# Objects, the DXVK log and the rendered PNGs go to build/fx/. DC test data (not in the repository) is read from
# $FX_TESTDATA (default ../dc-testdata/fx); checks that need it are skipped when it is missing.
# Exit code = the test's (0 = all checks passed); also fails when DXVK logged an error.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/build/fx"
DXVK="$ROOT/deps/dxvk-install"
VK="$ROOT/deps/vk"
DATA="${FX_TESTDATA:-$ROOT/../dc-testdata/fx}"
mkdir -p "$OUT/test" "$OUT/cache"

objs=()
for src in $(cat "$ROOT/build/d3dx.sources"); do
  case "$src" in *d3dx9_core.cpp) continue ;; esac   # font/sprite need GDI; nothing here uses them
  o="$OUT/$(basename "${src%.cpp}").o"
  if [ ! -f "$o" ] || [ "$ROOT/$src" -nt "$o" ] || [ "$ROOT/compat/ff_api_d3dx.h" -nt "$o" ]; then
    "$ROOT/tools/cc.sh" "$src" -O1 -g -c -o "$o"
  fi
  objs+=("$o")
done
"$ROOT/tools/cc.sh" tests/fx_test.cpp -O1 -g -c -o "$OUT/fx_test.o"
xcrun clang++ -arch arm64 "${objs[@]}" "$OUT/fx_test.o" -o "$OUT/fx_test" $(pkg-config --libs sdl3) \
  -L"$DXVK/lib" -ldxvk_d3d9 -Wl,-rpath,"$DXVK/lib" -Wl,-rpath,"$VK/lib"

cd "$OUT"
rm -f "$OUT"/fx_test_d3d9.log
status=0
DXVK_WSI_DRIVER=SDL3 DXVK_LOG_PATH="$OUT" DXVK_SHADER_CACHE_PATH="$OUT/cache" DXVK_LOG_LEVEL=warn \
SDL_VIDEODRIVER=offscreen VK_DRIVER_FILES="$VK/icd.d/lvp_icd.json" \
  ./fx_test "$OUT/test" "$DATA" || status=$?
if [ -f "$OUT/fx_test_d3d9.log" ] && grep -q "^err:" "$OUT/fx_test_d3d9.log"; then
  echo "FAILED: DXVK logged errors:"; grep "^err:" "$OUT/fx_test_d3d9.log" | head -20
  [ $status -eq 0 ] && status=1
fi
exit $status
