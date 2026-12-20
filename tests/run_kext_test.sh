#!/bin/bash
# Builds and runs tests/kext_test.cpp (package "kext") headless with the game's compiler flags.
# Objects, binaries, the scratch folder and the scratch HOME go to build/kext/. Exit code 0 = all checks passed.
#   1. kext_test            everything; the expected hardware id is computed here independently (ioreg + python)
#   2. kext_test --serial   the serial printed with "%d", under each override and across processes
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$HERE/build/kext"
mkdir -p "$OUT"
objs=()
pids=()
for f in $(grep -hv '^#' "$HERE/build/kext.sources" "$HERE/build/kernel.sources" "$HERE/build/msvc.sources" | sed 's/ plain$//') compat/src/core_extra.cpp tests/kext_test.cpp; do
  o="$OUT/$(basename "${f%.*}").o"
  case "$f" in
    *kext_native.cpp) xcrun clang++ -std=gnu++17 -arch arm64 -g -c "$HERE/$f" -o "$o" & ;;   # "plain": no prefix
    *) "$HERE/tools/cc.sh" "$HERE/$f" -g -c -o "$o" & ;;
  esac
  pids+=($!)
  [ "$f" = tests/kext_test.cpp ] || objs+=("$o")
  while [ "$(jobs -r | wc -l)" -ge 4 ]; do sleep 0.2; done
done
for p in "${pids[@]}"; do wait "$p"; done   # fails the script on any compile error
xcrun clang++ -arch arm64 "${objs[@]}" "$OUT/kext_test.o" -liconv -o "$OUT/kext_test"

# Expected hardware id: FNV-1a-32 of "FlyFF-C:" + IOPlatformUUID, printed with %d (see compat/ff_api_kext.h).
UUID=$(ioreg -rd1 -c IOPlatformExpertDevice | sed -n 's/.*"IOPlatformUUID" = "\(.*\)"/\1/p')
EXPECT=$(/usr/bin/python3 -I -c '
import sys
h = 0x811C9DC5
for b in ("FlyFF-C:" + sys.argv[1]).encode(): h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
print(h - (1 << 32) if h >> 31 else h)' "$UUID")
VOLNAME=$(diskutil info / 2>/dev/null | sed -n 's/^ *Volume Name: *//p')

unset FF_VOLUME_SERIAL FF_TICK_START TZ
rm -rf "$OUT/home" "$OUT/scratch" && mkdir -p "$OUT/home" "$OUT/scratch"
cd "$OUT"
export HOME="$OUT/home" FF_CODEPAGE=949
FF_TEST_SCRATCH="$OUT/scratch" FF_TEST_SERIAL="$EXPECT" FF_TEST_VOLNAME="$VOLNAME" ./kext_test

fail=0
expect() { # expect <wanted> <env...>
  local want=$1; shift
  local got; got=$(env "$@" ./kext_test --serial)
  if [ "$got" = "$want" ]; then echo "  serial ok: $got  ($*)"; else echo "FAIL serial: got '$got', want '$want' ($*)"; fail=1; fi
}
SERIAL_FILE="$HOME/Library/Application Support/kext_test/volume_serial"
expect "$EXPECT" X=1                                   # derived, a second process
expect "$EXPECT" X=2                                   # ... and a third: stable
expect 1547513375 FF_VOLUME_SERIAL=0x5C3D2E1F          # hex form
expect -123 FF_VOLUME_SERIAL=-123                      # as "%d" printed it
mkdir -p "$(dirname "$SERIAL_FILE")"
printf '5C3D2E1F\n' > "$SERIAL_FILE"                   # a copy of Wine's drive_c/.windows-serial (hex)
expect 1547513375 X=3
expect 7 FF_VOLUME_SERIAL=7                            # the environment wins over the file
printf '0x1a2b3c4d' > "$SERIAL_FILE"
expect 439041101 X=4
rm -f "$SERIAL_FILE"
expect "$EXPECT" X=5
echo "kext serial checks: $([ $fail = 0 ] && echo passed || echo FAILED)"
exit $fail
