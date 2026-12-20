#!/bin/bash
# List every pointer <-> 32-bit integer cast in the client sources. These compile silently in
# Microsoft mode but truncate pointers on a 64-bit target, so each one is a potential crash.
# usage: tools/ptr_audit.sh <logdir> [file-filter-regex] [jobs]     -> prints a summary, logs per file
set -u
HERE="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$(cd "${FF_SRC:-$HERE/../SourceFlyFF/Program}" && pwd)"
OUT=$1; FILTER=${2:-.}; JOBS=${3:-6}
case "$OUT" in /*) ;; *) OUT="$PWD/$OUT";; esac
mkdir -p "$OUT"
FLAGS=$(grep -v '^#' "$HERE/cflags.txt" | grep -vx -- '-w' | sed "s|@MACPORT@|$HERE|g" | tr '\n' ' ')
WARN="-Wno-everything -Wpointer-to-int-cast -Wint-to-pointer-cast -Wvoid-pointer-to-int-cast -Wint-to-void-pointer-cast"
export SRC OUT FLAGS WARN
/usr/bin/python3 -I "$HERE/tools/srclist.py" game | grep -E "$FILTER" | tr '\n' '\0' | xargs -0 -n 1 -P "$JOBS" bash -c '
  f="$1"; n=$(echo "${f#$SRC/}" | tr "/" "_")
  cd "$SRC/Neuz" && xcrun clang++ -fsyntax-only $FLAGS $WARN -ferror-limit=0 "$f" > "$OUT/$n.ptr.log" 2>&1' _
# de-duplicate (headers are seen from many sources) and summarise
cat "$OUT"/*.ptr.log | grep -E "warning: cast to " | sed -E "s|^\.\./|$SRC/|; s|^$SRC/||" | sort -u > "$OUT/_ptr_casts.txt"
echo "pointer/integer truncation casts: $(wc -l < "$OUT/_ptr_casts.txt" | tr -d ' ')  (list: $OUT/_ptr_casts.txt)"
sed -E 's/:[0-9]+:[0-9]+: warning.*//' "$OUT/_ptr_casts.txt" | sort | uniq -c | sort -rn | head -25
