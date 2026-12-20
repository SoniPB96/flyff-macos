#!/bin/bash
# Builds and runs tests/update_test.cpp (package "update") headless against a mock patch server on 127.0.0.1
# (python3 http.server, dev machine only). Never contacts any other host. Everything goes to build/update/.
#   1. update_test   all scenarios (see the test's comments)
#   2. real manifest: DC's cached list.txt parsed by dc-patch.py's parse_manifest and by the updater must give the
#      same entries. Skipped when FF_UPDATE_REAL_LIST or FF_UPDATE_DCPATCH is missing. DC data never enters build/:
#      the comparison runs in a temporary folder that is removed afterwards.
# Exit code 0 = all checks passed.
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$HERE/build/update"
REAL="${FF_UPDATE_REAL_LIST:-$HOME/Developer/Flyff/re/client/app/list.txt}"
DCPATCH="${FF_UPDATE_DCPATCH:-$HOME/Developer/Flyff/re/tools/dc-patch.py}"
PY=/usr/bin/python3
rm -rf "$OUT" && mkdir -p "$OUT/work/srv"

CXX=(xcrun clang++ -std=gnu++17 -arch arm64 -g -Wall -Wextra -I"$HERE/compat")
"${CXX[@]}" -c "$HERE/compat/src/update.cpp" -o "$OUT/update.o" & p1=$!
"${CXX[@]}" -c "$HERE/compat/src/update_mac.mm" -o "$OUT/update_mac.o" & p2=$!
"${CXX[@]}" -c "$HERE/tests/update_test.cpp" -o "$OUT/update_test.o" & p3=$!
wait $p1; wait $p2; wait $p3
# An embedded Info.plist lets the test check ff_update_url()'s FFUpdateURL lookup without an .app.
cat > "$OUT/Info.plist" <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleIdentifier</key><string>org.flyff.macport.updatetest</string>
  <key>FFUpdateURL</key><string>http://127.0.0.1:9/fromplist</string>
</dict></plist>
EOF
xcrun clang++ -arch arm64 "$OUT/update.o" "$OUT/update_mac.o" "$OUT/update_test.o" -o "$OUT/update_test" \
  -lcurl -lz -framework AppKit -framework Foundation -framework CoreFoundation \
  -sectcreate __TEXT __info_plist "$OUT/Info.plist"

# Mock server on a free port (the OS picks it; the server prints it).
"$PY" -I -u -c '
import functools, http.server, sys
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(http.server.SimpleHTTPRequestHandler, directory=sys.argv[1]))
print(srv.server_address[1], flush=True)
srv.serve_forever()' "$OUT/work/srv" > "$OUT/port" 2> "$OUT/server.log" &
SRV=$!
TMP=""
cleanup() {
  kill $SRV 2>/dev/null; wait $SRV 2>/dev/null || true
  if [ -n "$TMP" ]; then rm -f "$TMP/list.txt.gz" "$TMP/python.txt" "$TMP/native.txt"; rmdir "$TMP"; fi
}
trap cleanup EXIT
for _ in $(seq 50); do [ -s "$OUT/port" ] && break; sleep 0.1; done
PORT=$(cat "$OUT/port")

unset http_proxy https_proxy HTTP_PROXY HTTPS_PROXY ALL_PROXY all_proxy FF_UPDATE_URL
export no_proxy='*' FF_UPDATE_HEADLESS=1
fail=0
FF_TEST_DIR="$OUT/work" FF_TEST_URL="http://127.0.0.1:$PORT" FF_TEST_SRVLOG="$OUT/server.log" \
  "$OUT/update_test" 2> "$OUT/update_test.stderr" || fail=1
tail -n 3 "$OUT/update_test.stderr" | sed 's/^/  stderr: /'
grep '^FAIL' "$OUT/update_test.stderr" || true

if [ -f "$REAL" ] && [ -f "$DCPATCH" ]; then
  TMP=$(mktemp -d "${TMPDIR:-/tmp}/ffupdate.XXXXXX")
  gzip -c "$REAL" > "$TMP/list.txt.gz"
  "$PY" -I - "$DCPATCH" "$TMP/list.txt.gz" > "$TMP/python.txt" <<'EOF'
import importlib.util, sys
spec = importlib.util.spec_from_file_location("dcpatch", sys.argv[1])
m = importlib.util.module_from_spec(spec)
sys.modules["dcpatch"] = m   # dataclasses look the module up
spec.loader.exec_module(m)
ver, entries = m.parse_manifest(open(sys.argv[2], "rb").read())
for e in entries:
    print("%s\t%d\t%s" % ("D" if e.is_dir else "F", e.size, e.path))
EOF
  "$OUT/update_test" --dump "$TMP/list.txt.gz" > "$TMP/native.txt"
  if cmp -s "$TMP/python.txt" "$TMP/native.txt"; then
    echo "real manifest: $(wc -l < "$TMP/native.txt" | tr -d ' ') entries, identical to dc-patch.py ($(grep -c '^F' "$TMP/native.txt") files)"
  else
    echo "FAIL real manifest: updater and dc-patch.py differ"; diff "$TMP/python.txt" "$TMP/native.txt" | head -5; fail=1
  fi
else
  echo "SKIP real manifest comparison (no $REAL or $DCPATCH)"
fi
echo "update: $([ $fail = 0 ] && echo passed || echo FAILED)"
exit $fail
