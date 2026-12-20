#!/bin/bash
# Runs tools/autofix.sh on a tiny synthetic game tree (CP949 + CRLF, like the real sources) and checks the result:
# every mechanical case fixed byte-exactly, risky casts / baseline casts / files outside the tree untouched,
# manual cases reported with file:line, the diff reverses cleanly, and a second run changes nothing.
# Scratch: build/autofix_test/. Exit code 0 = all checks passed.
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$HERE/build/autofix_test"
rm -rf "$OUT"; mkdir -p "$OUT/tree/Program/Neuz"
P="$OUT/tree/Program"
/usr/bin/python3 -I - "$OUT" <<'EOF'
import sys
out = sys.argv[1]
files = {
"tree/Program/Neuz/fix.h": """// 커스텀 헤더
struct CObj { int n; };
inline CObj* FromData( DWORD dw ) { return (CObj*)dw; }
""",
"tree/Program/Neuz/fix.cpp": """// 드래곤 크루세이드 커스텀 코드
#include "fix.h"
#include "../../outside.h"
void Use( D3DXVECTOR3& v );
D3DXVECTOR3 GetPos();
DWORD g_dw;
int Sum( CObj* a, CObj* b, HANDLE h )
{
	g_dw = (DWORD)a;						// 포인터 저장
	CObj* p = (CObj*)g_dw;
	int d = (int)a - (int)b;
	BYTE* q = (BYTE*)( (DWORD)a + 4 );
	if( (int)h != -1 )
		d++;
	DWORD f = DWORD( b );
	for( int i = 0; i < 3; i++ )
		d += i;
	d += i;
	CString s = "x"; CString t; t.Format( "%s", s );
	Use( GetPos() );
	const MAX_X = 3;
	return d + p->n + MAX_X + q[0] + (int)f;
}
""",
"tree/Program/Neuz/base.cpp": """// in the baseline: kept as it is
int BaseAlign( void* p ) { return (int)p & 3; }
DWORD BaseKeep( void* p ) { return (DWORD)p; }
""",
"tree/outside.h": """inline void* OutsideCast( DWORD dw ) { return (void*)dw; }
""",
"sources.txt": "Neuz/fix.cpp\nNeuz/base.cpp\n",
# a rejected patch: hunk 1 is the loop autofix hoists anyway, hunk 2 a semantic change it cannot make
"tree/Program/Neuz/fix.cpp.rej": """diff a/Program/Neuz/fix.cpp b/Program/Neuz/fix.cpp\t(rejected hunks)
@@ -15,3 +15,3 @@
 	DWORD f = DWORD( b );
-	for( int i = 0; i < 3; i++ )
+	int i; for( i = 0; i < 3; i++ )
 		d += i;
@@ -20,2 +20,5 @@
 	Use( GetPos() );
+#ifdef FF_MACPORT
+	d = 0;
+#endif
 	const MAX_X = 3;
""",
}
for name, text in files.items():
    data = text.encode("cp949")
    if name.startswith("tree/"): data = data.replace(b"\n", b"\r\n")
    open(f"{out}/{name}", "wb").write(data)
EOF
fail() { echo "FAIL: $*"; exit 1; }
export FF_SRC="$P" FF_SOURCES="$OUT/sources.txt"
cp "$P/Neuz/base.cpp" "$OUT/base.orig"; cp "$OUT/tree/outside.h" "$OUT/outside.orig"; cp "$P/Neuz/fix.cpp" "$OUT/fix.orig"

# baseline = the casts of base.cpp (what tools/ptr_baseline.txt is for the real base tree)
"$HERE/tools/ptr_audit.sh" "$OUT/bl" 'base\.cpp' 2 > /dev/null
/usr/bin/python3 -I "$HERE/tools/autofix.py" baseline "$OUT/bl" > "$OUT/baseline.txt"
[ "$(grep -vc '^#' "$OUT/baseline.txt")" = 2 ] || fail "baseline should hold the 2 casts of base.cpp"

"$HERE/tools/autofix.sh" --src "$P" --sources "$OUT/sources.txt" --out "$OUT/run1" --jobs 2 --baseline "$OUT/baseline.txt"
F="$P/Neuz/fix.cpp"
for want in 'g_dw = (DWORD)FF_P2D(a);' 'CObj* p = (CObj*)FF_D2P(g_dw);' 'int d = (int)( (char*)(a) - (char*)(b) );' \
            'int i; for( i = 0; i < 3; i++ )' 't.Format( "%s", (LPCTSTR)(s) );' 'Use( FF_LV(GetPos()) );' 'const int MAX_X = 3;' \
            'BYTE* q = (BYTE*)( (DWORD)a + 4 );' 'if( (int)h != -1 )' 'DWORD f = DWORD( b );'; do
  grep -qF -- "$want" "$F" || fail "fix.cpp lacks: $want"
done
grep -qF 'return (CObj*)FF_D2P(dw);' "$P/Neuz/fix.h" || fail "fix.h: cast in a header not wrapped"
cmp -s "$P/Neuz/base.cpp" "$OUT/base.orig" || fail "base.cpp (baseline casts) was changed"
cmp -s "$OUT/tree/outside.h" "$OUT/outside.orig" || fail "a file outside --src was changed"
/usr/bin/python3 -I - "$F" "$OUT/fix.orig" <<'EOF' || fail "fix.cpp: CP949 bytes or CRLF line ends not preserved"
import sys
new, old = (open(p, "rb").read() for p in sys.argv[1:])
assert new.count(b"\r\n") == new.count(b"\n") == old.count(b"\n")
for k in ("드래곤 크루세이드 커스텀 코드", "포인터 저장"): assert k.encode("cp949") in new
EOF
R="$OUT/run1/report.md"
for want in 'Neuz/fix.cpp:12: address used in arithmetic' 'Neuz/fix.cpp:12: pointer built from integer arithmetic' \
            'Neuz/fix.cpp:13: compared with -1' 'Neuz/fix.cpp:15: not a C-style cast' '| compiler errors | 4 | 0 |' \
            '`Neuz/fix.cpp.rej`: 1 of 2'; do
  grep -qF -- "$want" "$R" || fail "report lacks: $want"
done
grep -q 'outside.h\|base.cpp' "$R" && fail "report mentions baseline / outside files"
patch -R -p1 -d "$P" --dry-run -s < "$OUT/run1/autofix.diff" > /dev/null || fail "autofix.diff does not reverse cleanly"
echo "run 1: $(grep -c '^+++ ' "$OUT/run1/autofix.diff") files edited, report checks passed"

"$HERE/tools/autofix.sh" --src "$P" --sources "$OUT/sources.txt" --out "$OUT/run2" --jobs 2 --baseline "$OUT/baseline.txt"
[ ! -s "$OUT/run2/autofix.diff" ] || fail "second run changed files (not idempotent)"
echo "run 2: no changes (idempotent)"
echo "autofix test: all checks passed"
