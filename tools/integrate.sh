#!/bin/bash
# Applies this port to another game tree (e.g. a private server's customized client) and reports what is left.
#
#   tools/integrate.sh --repo <git repo root> --src <dir with _Common, Neuz, …, relative to the repo>
#                      --vcxproj <Neuz .vcxproj, relative to the repo> --config "<Configuration|Platform>"
#                      [--autofix] [--no-build] [--jobs N] [--out <dir, default build/integrate>]
#
# Steps (nothing is committed; everything happens on a new branch "macport" of the target repo):
#   1. apply game-source.ctx.patch (context diff, so it survives shifted lines) with --reject
#   2. derive the source list from the target's .vcxproj (tools/vcx_list.py)
#   3. compare the .vcxproj defines / include dirs with cflags.txt
#   (--autofix) run tools/autofix.sh: the mechanical fixes the base got (for-scope, FF_LV/LPCTSTR, FF_P2D/FF_D2P),
#      now on the target's own code; numbers, diff and the manual list go into the report
#   4. build with `make -k` into <out> (default build/integrate/) and group the compiler errors by file
# Result: <repo>/MACPORT-INTEGRATION.md – the to-do list for the person (or agent) finishing the port.
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
REPO= SRC= VCX= CFG= BUILD=1 AUTOFIX=0 OUT="$HERE/build/integrate" JOBS=$(sysctl -n hw.ncpu)
while [ $# -gt 0 ]; do
  case $1 in
    --repo) REPO=$2; shift ;; --src) SRC=$2; shift ;; --vcxproj) VCX=$2; shift ;; --config) CFG=$2; shift ;;
    --no-build) BUILD=0 ;; --jobs) JOBS=$2; shift ;; --autofix) AUTOFIX=1 ;; --out) OUT=$2; shift ;;
    *) echo "unknown option $1" >&2; exit 2 ;;
  esac; shift
done
[ -n "$REPO" ] && [ -n "$SRC" ] && [ -n "$VCX" ] && [ -n "$CFG" ] || { sed -n 4,6p "$0"; exit 2; }
REPO="$(cd "$REPO" && pwd)"
[ -d "$REPO/$SRC/_Common" ] && [ -d "$REPO/$SRC/Neuz" ] || { echo "$REPO/$SRC does not look like a game tree (_Common, Neuz)" >&2; exit 1; }
git -C "$REPO" rev-parse --show-toplevel >/dev/null 2>&1 || { echo "$REPO is not a git repository" >&2; exit 1; }
[ "$(git -C "$REPO" rev-parse --show-toplevel)" = "$REPO" ] || { echo "--repo must be the repository root" >&2; exit 1; }
[ -z "$(git -C "$REPO" status --porcelain)" ] || { echo "$REPO has uncommitted changes; commit or stash first" >&2; exit 1; }

mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
REPORT="$REPO/MACPORT-INTEGRATION.md"
git -C "$REPO" rev-parse --verify -q macport >/dev/null && { echo "branch 'macport' already exists in $REPO" >&2; exit 1; }
git -C "$REPO" checkout -q -b macport

# 1 ---------------------------------------------------------------- game source patch
# The patch holds paths a/Program/<file>. -p2 strips "a/Program", --directory puts the target's source dir in front.
# Run from the repo root: from a subdirectory git apply silently skips paths outside it and still exits 0.
set +e
(cd "$REPO" && git apply -p2 --directory="$SRC" --reject --verbose "$HERE/game-source.ctx.patch") > "$OUT/apply.log" 2>&1
set -e
CLEAN=$(grep -c "cleanly\." "$OUT/apply.log" || true)
OFFSET=$(grep -c "^Hunk #[0-9]* applied cleanly" "$OUT/apply.log" || true)
REJ=$(cd "$REPO" && find "$SRC" -name '*.rej' | sort)
NOFILE=$(grep -E "No such file|does not exist in index" "$OUT/apply.log" | sed -E 's/^error: //' || true)

# 2 ---------------------------------------------------------------- source list
/usr/bin/python3 -I "$HERE/tools/vcx_list.py" "$REPO/$VCX" "$CFG" > "$OUT/sources.txt" 2> "$OUT/vcx_list.log" || true
NSRC=$(grep -vc '^#' "$OUT/sources.txt" || true)
cp "$OUT/sources.txt" "$REPO/macport-sources.txt"   # commit this file: CI builds with FF_SOURCES=<repo>/macport-sources.txt
ADDED=$(comm -13 <(tr 'A-Z\\' 'a-z/' < "$HERE/sources.txt" | sort) <(tr 'A-Z\\' 'a-z/' < "$OUT/sources.txt" | sort))
REMOVED=$(comm -23 <(tr 'A-Z\\' 'a-z/' < "$HERE/sources.txt" | sort) <(tr 'A-Z\\' 'a-z/' < "$OUT/sources.txt" | sort))

# 3 ---------------------------------------------------------------- defines / include dirs
/usr/bin/python3 -I - "$REPO/$VCX" "$CFG" "$HERE/cflags.txt" > "$OUT/flags.txt" <<'EOF'
import sys, xml.etree.ElementTree as ET
proj, cfg, cflags = sys.argv[1:4]
ns = {'m': 'http://schemas.microsoft.com/developer/msbuild/2003'}
root = ET.parse(proj).getroot()
defs, incs = set(), set()
for g in root.iterfind('.//m:ItemDefinitionGroup', ns):
    if cfg not in (g.get('Condition') or ''): continue
    for tag, dst in (('PreprocessorDefinitions', defs), ('AdditionalIncludeDirectories', incs)):
        for e in g.iterfind('.//m:ClCompile/m:' + tag, ns):
            dst.update(x.strip() for x in (e.text or '').split(';') if x.strip() and not x.strip().startswith('%('))
ours = [l.strip() for l in open(cflags) if l.strip() and not l.startswith('#')]
odefs = {l[2:] for l in ours if l.startswith('-D')}
oincs = {l[2:].replace('/', '\\').lower() for l in ours if l.startswith('-I')}
for d in sorted(defs - odefs): print('DEFINE', d)
for i in sorted(incs):
    if i.replace('/', '\\').lower() not in oincs: print('INCLUDE', i)
EOF

# autofix -----------------------------------------------------------
if [ $AUTOFIX = 1 ]; then
  "$HERE/tools/autofix.sh" --src "$REPO/$SRC" --sources "$OUT/sources.txt" --out "$OUT/autofix" --jobs "$JOBS" \
    || echo "autofix failed (see $OUT/autofix)" >&2
fi

# 4 ---------------------------------------------------------------- build
ERRS=""
if [ $BUILD = 1 ]; then
  set +e
  # FF_SRC/FF_SOURCES through the environment: GNU make 3.81 (macOS) does not pass command-line variables to
  # $(shell tools/srclist.py), which then silently lists the port's own base tree instead of this one.
  FF_SRC="$REPO/$SRC" FF_SOURCES="$OUT/sources.txt" make -C "$HERE" -k -j"$JOBS" OBJ="$OUT/obj" BIN="$OUT/Neuz" \
    > "$OUT/build.log" 2>&1
  RC=$?
  set -e
  ERRS=$(grep -E "^/[^:]+:[0-9]+:[0-9]+: (fatal )?error:" "$OUT/build.log" | sed -E "s|^$REPO/||" \
         | awk -F: '{f=$1; n[f]++; if(!(f in first)) first[f]=$0} END{for(f in n) printf "%d\t%s\n", n[f], first[f]}' | sort -rn || true)
  UNDEF=$(grep -E '^  "[^"]+", referenced from' "$OUT/build.log" | sed -E 's/^  "([^"]+)".*/\1/' | sort -u || true)
fi

# report ------------------------------------------------------------
{
  echo "# macport integration report"
  echo
  echo "Target: \`$REPO/$SRC\`, project \`$VCX\` ($CFG), branch \`macport\`. Generated by tools/integrate.sh."
  echo
  echo "## 1. Game source patch"
  echo
  echo "- files patched cleanly: $CLEAN"
  echo "- hunks placed at shifted lines: $OFFSET (check: \`git -C $REPO diff\`)"
  if [ -n "$REJ" ]; then
    echo "- **rejected hunks** – apply these by hand, then delete the .rej file:"
    for r in $REJ; do echo "  - \`$r\` ($(grep -c '^@@' "$REPO/$r") hunk(s))"; done
  else echo "- rejected hunks: none"; fi
  [ -n "$NOFILE" ] && { echo "- files the patch expects but the tree lacks:"; echo "$NOFILE" | sed 's/^/  - /'; }
  echo
  if [ $AUTOFIX = 1 ]; then
    echo "## 1b. Autofix (\`tools/autofix.sh\`)"
    echo
    cat "$OUT/autofix/report.md" 2>/dev/null || echo "autofix did not finish – see \`$OUT/autofix/\`"
    echo
  fi
  echo "## 2. Sources ($NSRC in the project)"
  echo
  echo "Added compared to the port's base list (must compile on macOS):"
  echo; echo "$ADDED" | sed -e '/^$/d' -e 's/^/- /'; echo
  echo "Not in this tree but in the base list:"; echo; echo "$REMOVED" | sed -e '/^$/d' -e 's/^/- /'; echo
  echo "## 3. Defines / include dirs the project uses and cflags.txt does not"
  echo; sed 's/^/- /' "$OUT/flags.txt"; echo
  echo "Add the ones that matter for the client to cflags.txt (Windows-only SDK paths are not needed)."
  echo
  if [ $BUILD = 1 ]; then
    echo "## 4. Build (\`make -k\`, exit $RC)"
    echo
    if [ -n "$ERRS" ]; then
      echo "Compiler errors by file (count, first error):"; echo
      echo "$ERRS" | awk -F'\t' '{print "- " $1 " × `" $2 "`"}'
    else echo "No compiler errors."; fi
    echo
    [ -n "${UNDEF:-}" ] && { echo "Undefined symbols at link time (Windows APIs the port does not provide yet):"; echo; echo "$UNDEF" | sed 's/^/- `/; s/$/`/'; echo; }
    echo "Full log: \`$OUT/build.log\`"
  fi
} > "$REPORT"
echo "report: $REPORT"
