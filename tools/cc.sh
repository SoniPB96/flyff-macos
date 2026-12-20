#!/bin/bash
# Compile ONE C++ file exactly like the client sources (same flags, same prefix header).
# usage: tools/cc.sh <file.cpp> [extra clang args, e.g. -fsyntax-only | -c -o build/x.o]
# Relative paths (the source and the -o target) are taken relative to where you call it from,
# or, for the source, relative to macport/.
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$(cd "${FF_SRC:-$HERE/../SourceFlyFF/Program}" && pwd)"
CALLER="$PWD"
f="$1"; shift
case "$f" in
  /*) ;;
  *) if [ -e "$CALLER/$f" ]; then f="$CALLER/$f"; else f="$HERE/$f"; fi ;;
esac
args=()
prev=""
for a in "$@"; do
  if [ "$prev" = "-o" ]; then case "$a" in /*) ;; *) a="$CALLER/$a" ;; esac; fi
  args+=("$a"); prev="$a"
done
FLAGS=$(grep -v '^#' "$HERE/cflags.txt" | sed "s|@MACPORT@|$HERE|g" | tr '\n' ' ')
cd "$SRC/Neuz" && exec xcrun clang++ $FLAGS -I"$HERE/compat/third_party" "${args[@]}" "$f"
