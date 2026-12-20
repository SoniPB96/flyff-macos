#!/bin/bash
# Builds and runs the img package test (tests/img_test.cpp): GDI+, WIC, HGLOBAL stream, AlphaBlend/TransparentBlt.
# The img sources are linked with the gdi and kernel packages, all compiled fresh into build/img/ (headless).
# usage: tests/run_img_test.sh        exit code = number of failed checks (0 = all passed)
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/build/img"
mkdir -p "$OUT"
objs=(); pids=()
for f in $(cat "$ROOT/build/img.sources") compat/src/gdi_api.cpp $(grep kernel_ "$ROOT/build/kernel.sources") tests/img_test.cpp; do
  o="$OUT/$(basename "${f%.*}").o"
  "$ROOT/tools/cc.sh" "$ROOT/$f" -O1 -g -c -o "$o" & pids+=($!)
  objs+=("$o")
done
xcrun clang++ -std=c++17 -arch arm64 -O1 -c "$ROOT/compat/src/gdi_coretext.mm" -o "$OUT/gdi_coretext.o" & pids+=($!)
objs+=("$OUT/gdi_coretext.o")
for p in "${pids[@]}"; do wait "$p"; done
xcrun clang++ -arch arm64 "${objs[@]}" -liconv -framework CoreText -framework CoreGraphics -framework CoreFoundation -o "$OUT/img_test"
rm -rf "$OUT/test" && mkdir -p "$OUT/test"
exec "$OUT/img_test" "$OUT/test"
