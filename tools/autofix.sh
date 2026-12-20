#!/bin/bash
# Mechanical MSVC / 64-bit fixes on a whole game tree, run after game-source.ctx.patch is applied
# (tools/integrate.sh --autofix calls it). Edits only files below --src, byte-exact; running it twice changes nothing.
#
#   tools/autofix.sh --src <Program dir> [--sources <list, paths relative to Program/>] [--out <dir>] [--jobs N]
#                    [--baseline <file>]
#
# Errors come from tools/check.sh (every source, unlimited errors, the build's flags), pointer/int casts from
# tools/ptr_audit.sh (its -Wno-everything hides MSVC-isms that are errors by default, so it cannot drive the error
# fixers). A fixer that changed something triggers a fresh compile before the next one. Order:
#   1. tools/fix_forscope.py  loop variable used after its for (must see all errors of a file at once: first)
#   2. tools/fix_wrap.py      CString through ..., address of / non-const reference to a temporary
#   3. autofix.py msvc        temporary for a reference parameter behind "no matching function" -> FF_LV(arg),
#                             implicit int (twice: clang names one argument per call)
#   4. tools/fix_ptrcast.py   pointer kept in a 32-bit value -> FF_P2D/FF_D2P, (int)p1-(int)p2 -> char* difference;
#                             skips casts the base keeps on purpose (tools/ptr_baseline.txt) and casts used in address
#                             arithmetic, bit tests or -1 compares (autofix.py ptr lists those as manual)
# Output: <out>/report.md (numbers + manual list with file:line), <out>/autofix.diff (every edit;
# undo: patch -R -p1 -d <src> < autofix.diff). A file with a fatal error (missing header) hides its other errors:
# fix those, then run autofix.sh again.
set -uo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
SRC= SOURCES= OUT="$HERE/build/autofix" JOBS=$(sysctl -n hw.ncpu) BASE="$HERE/tools/ptr_baseline.txt"
while [ $# -gt 0 ]; do
  case $1 in
    --src) SRC=$2; shift ;; --sources) SOURCES=$2; shift ;; --out) OUT=$2; shift ;; --jobs) JOBS=$2; shift ;;
    --baseline) BASE=$2; shift ;;
    *) echo "unknown option $1" >&2; exit 2 ;;
  esac; shift
done
[ -d "$SRC" ] || { sed -n 5,6p "$0"; exit 2; }
SRC="$(cd "$SRC" && pwd)"
[ -n "$SOURCES" ] && { SOURCES="$(cd "$(dirname "$SOURCES")" && pwd)/$(basename "$SOURCES")"; export FF_SOURCES="$SOURCES"; }
export FF_SRC="$SRC"
PY="/usr/bin/python3 -I"; T="$HERE/tools"
SKIP='^(DX_SDK|BOOST_SDK|boost[^/]*|Lib|lib)/'      # third-party code inside the game tree is never edited
rm -rf "$OUT"; mkdir -p "$OUT"
cp -cR "$SRC" "$OUT/before" 2>/dev/null || cp -R "$SRC" "$OUT/before"    # APFS clone: instant, no extra space

R=0 DIRTY=1
check() { R=$((R + 1)); echo "autofix: compile round $R ..."; "$T/check.sh" "$OUT/r$R" . 0 "$JOBS" > "$OUT/r$R.txt"; }
audit() { echo "autofix: pointer audit $1 ..."; "$T/ptr_audit.sh" "$OUT/$1" . "$JOBS" > "$OUT/$1.txt"; }
step() {   # step <name> <command...>: runs "<command> <current logdir>", output in <out>/<name>.txt
  local n=$1; shift
  [ $DIRTY = 1 ] && check
  touch "$OUT/stamp"; sleep 1
  "$@" "$OUT/r$R" > "$OUT/$n.txt"
  [ -n "$(find "$SRC" -type f -newer "$OUT/stamp" -print -quit)" ] && DIRTY=1 || DIRTY=0
}
forscope() { $PY "$T/fix_forscope.py" "$1" --apply --skip "$SKIP"; }
wrap()     { $PY "$T/fix_wrap.py" "$1" --apply --skip "$SKIP"; }
msvc()     { $PY "$T/autofix.py" msvc "$1" --apply --skip "$SKIP"; }
step forscope forscope
step wrap wrap
step msvc msvc
[ $DIRTY = 1 ] && step msvc2 msvc || : > "$OUT/msvc2.txt"
audit p1                                           # after the error fixers: more code parses, more casts are seen
$PY "$T/autofix.py" ptr "$OUT/p1" "$BASE" "$OUT/ptr" --skip "$SKIP" > "$OUT/ptr.txt"
touch "$OUT/stamp"; sleep 1
$PY "$T/fix_ptrcast.py" "$OUT/ptr" --apply >> "$OUT/ptr.txt"
PL="$OUT/p1"
[ -n "$(find "$SRC" -type f -newer "$OUT/stamp" -print -quit)" ] && { DIRTY=1; audit p2; PL="$OUT/p2"; }
[ $DIRTY = 1 ] && check
FIRST="$OUT/r1" LAST="$OUT/r$R"
$PY "$T/autofix.py" ptr "$PL" "$BASE" "$OUT/left" --skip "$SKIP" > "$OUT/ptr_left.txt"
$PY "$T/fix_ptrcast.py" "$OUT/left" > "$OUT/ptr_left_fixer.txt"        # dry run: why the rest is not wrapped
grep '^ptr casts:' "$OUT/ptr.txt" > "$OUT/ptr_before.txt"
$PY "$T/autofix.py" errors "$FIRST" > "$OUT/errors_before.txt"
$PY "$T/autofix.py" errors "$LAST" > "$OUT/errors_after.txt"
$PY "$T/autofix.py" rej > "$OUT/rej.txt"

# reviewable diff: one unified diff per changed file, paths a/<file> b/<file> relative to --src
: > "$OUT/autofix.diff"
diff -rq "$OUT/before" "$SRC" 2>/dev/null | sed -nE "s|^Files $OUT/before/(.*) and $SRC/.* differ$|\1|p" | sort | while read -r f; do
  LC_ALL=C diff -u --label "a/$f" --label "b/$f" "$OUT/before/$f" "$SRC/$f" >> "$OUT/autofix.diff"
done
rm -rf "$OUT/before" "$OUT/stamp"
NFILES=$(grep -c '^+++ ' "$OUT/autofix.diff")

num() { cat "${@:2}" 2>/dev/null | sed -nE "s/.*$1 ([0-9]+).*/\1/p" | awk '{ s += $1 } END { print s + 0 }'; }
manual() { grep -h "^ *manual: " "$@" | sed -E 's/^ *manual: //'; }
list() { sort -u | sed 's/^/- /' | grep . || echo "none"; }
{
  echo "Unique locations over all client sources (a header counts once). Pointer casts the base keeps on purpose"
  echo "(\`tools/ptr_baseline.txt\`) are not counted."
  echo
  echo "| | before autofix | after |"
  echo "|---|---|---|"
  echo "| compiler errors | $(num errors: "$OUT/errors_before.txt") | $(num errors: "$OUT/errors_after.txt") |"
  echo "| pointer <-> 32-bit casts (counted after the error fixers) | $(num casts: "$OUT/ptr_before.txt") | $(num casts: "$OUT/ptr_left.txt") |"
  echo
  echo "Edits in $NFILES files: loops hoisted $(num "total: hoisted" "$OUT/forscope.txt") (+$(num reused <(grep '^total:' "$OUT/forscope.txt")) reused)," \
       "FF_LV/LPCTSTR $(( $(num "total wrapped:" "$OUT/wrap.txt") + $(num "lvalue args" "$OUT/msvc.txt" "$OUT/msvc2.txt") ))," \
       "implicit int $(num "implicit int" "$OUT/msvc.txt" "$OUT/msvc2.txt"), FF_P2D/FF_D2P/char* $(num "wrapped:" "$OUT/ptr.txt")."
  echo "Review: \`$OUT/autofix.diff\` (undo: \`patch -R -p1 -d $SRC < $OUT/autofix.diff\`)."
  if [ -s "$OUT/rej.txt" ]; then
    echo
    echo "Rejected hunks whose added lines are all in the file now (autofix did their mechanical part):"
    echo
    awk -F'\t' '{ s = ($2 == $3) ? " – all done, delete the .rej" : ""; printf "- `%s`: %d of %d%s\n", $1, $2, $3, s }' "$OUT/rej.txt"
  fi
  echo
  echo "### Fatal errors (they hide the rest of the file: fix, then run tools/autofix.sh again)"
  echo
  grep -h "fatal error:" "$LAST"/*.log 2>/dev/null | sed -E "s|^$SRC/||; s|^\.\./||; s|: fatal error: |: |" | list
  echo
  echo "### Manual: pointer casts (file:line: what to do)"
  echo
  manual "$OUT/ptr_left.txt" "$OUT/ptr_left_fixer.txt" | list
  echo
  echo "\`not a C-style cast\`: \`DWORD(p)\`, \`static_cast\`/\`reinterpret_cast\` or a macro – write \`(DWORD)FF_P2D(p)\` /"
  echo "\`(T*)FF_D2P(dw)\` if the value is stored in a 32-bit field, otherwise use \`DWORD_PTR\`/\`INT_PTR\`."
  echo
  echo "### Manual: errors a fixer recognised but could not place (they stay in the error list)"
  echo
  { manual "$OUT/wrap.txt" "$OUT/msvc.txt" "$OUT/msvc2.txt"
    awk '/: hoisted [0-9]+, reused/ { f = $1; sub(/:$/, "", f) } /manual: line/ { sub(/^ *manual: line /, ""); n = $1; $1 = ""; print f ":" n ":" $0 }' "$OUT/forscope.txt"
  } | list
  echo
  echo "Remaining compiler errors (unique, by file; logs: \`$LAST/\`):"
  echo
  tail -n +2 "$OUT/errors_after.txt" | awk -F'\t' '{ printf "- %s × `%s`\n", $1, $2 }' | head -40 | grep . || echo "none"
} > "$OUT/report.md"
echo "autofix: $(num errors: "$OUT/errors_before.txt") -> $(num errors: "$OUT/errors_after.txt") errors," \
     "$(num casts: "$OUT/ptr_before.txt") -> $(num casts: "$OUT/ptr_left.txt") pointer casts, $NFILES files edited; report $OUT/report.md"
