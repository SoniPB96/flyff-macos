#!/bin/bash
# Builds and runs tests/msvc_test.cpp (package "msvc") with the game's compiler flags.
# Objects, binary and scratch files go to build/msvc/. Exit code 0 = all checks passed.
#   tests/run_msvc_test.sh                 header resolution check + the test corpus
#   tests/run_msvc_test.sh --all-sources   additionally syntax-checks every game source and every
#                                          prefix-compiled port source with and without
#                                          `-include ff_api_msvc.h` and fails on any new error
# `-include ff_api_msvc.h` stands in for the include in compat/ff_win32.h (harmless once that exists).
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$HERE/build/msvc"
mkdir -p "$OUT"
INC="-include ff_api_msvc.h"

# 1. <intrin.h> and the x86 SIMD headers must resolve to compat/, never to clang's x86 headers.
printf '#include <intrin.h>\n#include <mmintrin.h>\n#include <xmmintrin.h>\n#include <emmintrin.h>\n#include <pmmintrin.h>\n#include <tmmintrin.h>\n#include <smmintrin.h>\n#include <nmmintrin.h>\n#include <wmmintrin.h>\n#include <immintrin.h>\n#include <x86intrin.h>\n' > "$OUT/headers.cpp"
"$HERE/tools/cc.sh" "$OUT/headers.cpp" -fsyntax-only -H 2> "$OUT/headers.log"
RES="$(xcrun clang++ -print-resource-dir)/include"
if grep -E "^\.+ $RES/[a-z0-9_]*intrin[0-9]*\.h" "$OUT/headers.log"; then echo "FAIL: clang's own intrinsics headers were used"; exit 1; fi
n=$(grep -cE "^\. $HERE/compat/[a-z]*intrin\.h" "$OUT/headers.log" || true)
[ "$n" -ge 2 ] || { echo "FAIL: forwarders not found in compat/"; exit 1; }
echo "headers: intrinsics resolve to compat/ (sse2neon), none from $RES"

# 2. Test corpus: build and run.
objs=()
pids=()
for f in $(grep -hv '^#' "$HERE/build/msvc.sources" "$HERE/build/kernel.sources") tests/msvc_test.cpp; do
  o="$OUT/$(basename "${f%.*}").o"
  "$HERE/tools/cc.sh" "$HERE/$f" $INC -g -c -o "$o" &
  pids+=($!)
  objs+=("$o")
  while [ "$(jobs -r | wc -l)" -ge 4 ]; do sleep 0.2; done
done
for p in "${pids[@]}"; do wait "$p"; done   # fails the script on any compile error
xcrun clang++ -arch arm64 "${objs[@]}" -liconv -o "$OUT/msvc_test"
rm -rf "$OUT/scratch" && mkdir -p "$OUT/scratch"
(cd "$OUT" && ./msvc_test "$OUT/scratch")

# 3. Optional: the header must not break any existing source.
[ "${1:-}" = "--all-sources" ] || exit 0
SRC="$(cd "${FF_SRC:-$HERE/../SourceFlyFF/Program}" && pwd)"
FLAGS=$(grep -v '^#' "$HERE/cflags.txt" | sed "s|@MACPORT@|$HERE|g" | tr '\n' ' ')
SDLC=$(pkg-config --cflags sdl3 2>/dev/null || true)
export SRC FLAGS SDLC HERE
for mode in base msvc; do
  d="$OUT/allsrc_$mode"; rm -rf "$d"; mkdir -p "$d"
  extra=""; [ $mode = msvc ] && extra="$INC"
  export d extra
  { /usr/bin/python3 -I "$HERE/tools/srclist.py" game; /usr/bin/python3 -I "$HERE/tools/srclist.py" compat; } |
    tr '\n' '\0' | xargs -0 -n 1 -P 10 bash -c '
      n=$(echo "${1#$SRC/}" | sed "s|^$HERE/||" | tr "/" "_")
      cd "$SRC/Neuz" && xcrun clang++ -fsyntax-only $FLAGS -I"$HERE/compat/third_party" $SDLC $extra -ferror-limit=0 "$1" > "$d/$n.log" 2>&1
      echo "$? $1" >> "$d/_status.log"' _
  sort -k2 "$d/_status.log" -o "$d/_status.log"
  echo "all sources ($mode): $(grep -c '^0 ' "$d/_status.log") / $(wc -l < "$d/_status.log" | tr -d ' ') OK, $(cat "$d"/*.log | grep -c ' error: ' || true) errors"
done
new=$(join -1 2 -2 2 <(sort -k2 "$OUT/allsrc_base/_status.log") <(sort -k2 "$OUT/allsrc_msvc/_status.log") | awk '$2 == 0 && $3 != 0 {print $1}')
if [ -n "$new" ]; then echo "FAIL: new errors with ff_api_msvc.h in:"; echo "$new"; exit 1; fi
echo "all sources: 0 new errors with ff_api_msvc.h"
