#!/bin/bash
# Build and run the kernel package test (tests/kernel_test.cpp) with the game's compiler flags.
# usage: tests/run_kernel_test.sh        (objects and scratch files go to build/kernel/)
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$HERE/build/kernel"
mkdir -p "$OUT"
objs=()
for f in $(cat "$HERE/build/kernel.sources") tests/kernel_test.cpp; do
  o="$OUT/$(basename "${f%.*}").o"
  "$HERE/tools/cc.sh" "$HERE/$f" -g -c -o "$o" &
  objs+=("$o")
  while [ "$(jobs -r | wc -l)" -ge 4 ]; do sleep 0.2; done
done
wait
xcrun clang++ -arch arm64 "${objs[@]}" -liconv -o "$OUT/kernel_test"
rm -rf "$OUT/scratch" && mkdir -p "$OUT/scratch"
cd "$OUT" && FF_CODEPAGE=949 FF_TICK_START=0xFFFFFF00 ./kernel_test "$OUT/scratch"
