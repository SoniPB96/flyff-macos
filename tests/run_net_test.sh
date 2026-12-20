#!/bin/bash
# Build and run tests/net_test.cpp: the real _Network sources the client links (minus build/net.exclude)
# plus compat/src/net_*.cpp, against a loopback server written in the test. Exit code != 0 on failure.
# Kernel functions come from weak stand-ins in the test; NET_TEST_KERNEL=1 links compat/src/kernel_*.cpp too
# (extra libraries: NET_TEST_LIBS=-liconv). NET_TEST_CFLAGS=-DFF_WIRE_TIME32 checks the 4-byte time_t variant.
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$(cd "$HERE/../SourceFlyFF/Program" && pwd)"
OUT="$HERE/build/net/test"; mkdir -p "$OUT"
files=(tests/net_test.cpp $(cat "$HERE/build/net.sources"))
for f in $(/usr/bin/python3 -I "$HERE/tools/srclist.py" game | grep '/_Network/'); do
  grep -qxF "${f#$SRC/}" "$HERE/build/net.exclude" || files+=("$f")
done
[ "${NET_TEST_KERNEL:-0}" = 1 ] && files+=("$HERE"/compat/src/kernel_*.cpp)
objs=()
for f in "${files[@]}"; do
  o="$OUT/$(basename "${f%.*}").o"; objs+=("$o")
  echo "cc $f"; "$HERE/tools/cc.sh" "$f" -g ${NET_TEST_CFLAGS:-} -c -o "$o" &
  [ "$(jobs -r | wc -l)" -ge 4 ] && wait
done
wait
# ponytail: _Common/2DRender.h (Vertex::FVF) and EditString.h (pFont) define globals in headers, so
# every object that includes stdafx.h has them; keep only net_test.o's copy (reported, not ours to fix).
printf '_pFont\n__ZN6Vertex3FVFE\n' > "$OUT/dup.syms"
for o in "${objs[@]}"; do [ "$o" = "$OUT/net_test.o" ] || xcrun nmedit -R "$OUT/dup.syms" "$o" 2>/dev/null || true; done
xcrun clang++ -arch arm64 -o "$OUT/net_test" "${objs[@]}" ${NET_TEST_LIBS:-}
exec "$OUT/net_test"
