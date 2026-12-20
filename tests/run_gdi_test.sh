#!/bin/bash
# Build and run the GDI text test (no window server needed). PNGs land in tests/out/.
# usage: tests/run_gdi_test.sh        -> runs with FF_CODEPAGE unset (1252) and FF_CODEPAGE=949
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
B="$HERE/build/gdi"; OUT="$HERE/tests/out"
mkdir -p "$B" "$OUT"
"$HERE/tools/cc.sh" "$HERE/compat/src/gdi_api.cpp" -O1 -g -c -o "$B/gdi_api.o"
"$HERE/tools/cc.sh" "$HERE/tests/gdi_test.cpp" -O1 -g -c -o "$B/gdi_test.o"
xcrun clang++ -std=c++17 -arch arm64 -O1 -g -c "$HERE/compat/src/gdi_coretext.mm" -o "$B/gdi_coretext.o"
xcrun clang++ -arch arm64 "$B/gdi_test.o" "$B/gdi_api.o" "$B/gdi_coretext.o" -o "$B/gdi_test" \
    -framework CoreText -framework CoreGraphics -framework CoreFoundation
rc=0
"$B/gdi_test" "$OUT" || rc=1
FF_CODEPAGE=949 "$B/gdi_test" "$OUT" || rc=1
for f in "$OUT"/gdi_*.bmp; do sips -s format png "$f" --out "${f%.bmp}.png" >/dev/null && rm "$f"; done
[ $rc = 0 ] && echo "gdi_test: PASS" || echo "gdi_test: FAIL"
exit $rc
