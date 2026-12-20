#!/bin/bash
# Syntax-check client sources with clang and aggregate the diagnostics.
# usage: tools/check.sh <logdir> [file-filter-regex] [max-errors-per-file] [parallel-jobs]
# Logs: <logdir>/<path_with_underscores>.log, <logdir>/_status.log ("<exit code> <file>").
set -u
HERE="$(cd "$(dirname "$0")/.." && pwd)"          # .../macport
SRC="$(cd "${FF_SRC:-$HERE/../SourceFlyFF/Program}" && pwd)"
OUT=$1; FILTER=${2:-.}; LIMIT=${3:-100}; JOBS=${4:-4}
case "$OUT" in /*) ;; *) OUT="$PWD/$OUT";; esac
mkdir -p "$OUT"; rm -f "$OUT"/*.log
FLAGS=$(grep -v '^#' "$HERE/cflags.txt" | sed "s|@MACPORT@|$HERE|g" | tr '\n' ' ')
export SRC OUT FLAGS LIMIT
/usr/bin/python3 -I "$HERE/tools/srclist.py" game | grep -E "$FILTER" | tr '\n' '\0' | xargs -0 -n 1 -P "$JOBS" bash -c '
  f="$1"; n=$(echo "${f#$SRC/}" | tr "/" "_")
  cd "$SRC/Neuz" && xcrun clang++ -fsyntax-only $FLAGS -ferror-limit=$LIMIT "$f" > "$OUT/$n.log" 2>&1
  echo "$? $f" >> "$OUT/_status.log"' _
ok=$(grep -c "^0 " "$OUT/_status.log"); all=$(wc -l < "$OUT/_status.log" | tr -d " ")
echo "files OK: $ok / $all"
