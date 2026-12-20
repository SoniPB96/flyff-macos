"""Errors whose *location* is in files not owned by a runtime package, grouped per directory.
usage: residue.py <logdir> <owned-regex-file> [dir-filter]"""
import collections, glob, os, re, sys
d = sys.argv[1]; owned = re.compile(open(sys.argv[2]).read().strip()); flt = sys.argv[3] if len(sys.argv) > 3 else ""
ROOT = os.path.realpath(os.environ.get("FF_SRC") or os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "SourceFlyFF", "Program")) + "/"
rx = re.compile(r"^(.*?):(\d+):(\d+): (?:fatal )?error: (.*)$")
seen = set(); per = collections.defaultdict(collections.Counter); files = collections.defaultdict(collections.Counter); foreign = collections.Counter()
for f in glob.glob(os.path.join(d, "*.log")):
    for line in open(f, errors="replace"):
        m = rx.match(line.rstrip())
        if not m: continue
        p = m.group(1)
        if not os.path.isabs(p): p = os.path.join(ROOT, "Neuz", p)
        p = os.path.realpath(p)
        key = (p, m.group(2), m.group(3), m.group(4))
        if key in seen: continue
        seen.add(key)
        if not p.startswith(ROOT): foreign[os.path.basename(p)] += 1; continue
        rel = p[len(ROOT):]
        if owned.search(rel): foreign["[pkg] " + rel.split("/")[0]] += 1; continue
        if flt and not rel.startswith(flt): continue
        top = rel.split("/")[0]
        gen = re.sub(r"'[^']*'", "'X'", m.group(4)); gen = re.sub(r"\d+", "N", gen)[:95]
        per[top][gen] += 1; files[top][rel] += 1
for top in sorted(per):
    print(f"=== {top}: {sum(per[top].values())} errors in {len(files[top])} files")
    for k, v in per[top].most_common(9): print(f"   {v:5d}  {k}")
    print("   top files: " + "  ".join(f"{os.path.basename(k)}:{v}" for k, v in files[top].most_common(10)))
print("=== located in runtime-package files or outside the game tree:", dict(foreign.most_common(12)))
