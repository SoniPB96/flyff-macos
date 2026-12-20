"""Aggregate clang diagnostics from harvest logs.  usage: agg.py <logdir> [topN]"""
import collections, glob, os, re, sys
d = sys.argv[1]; top = int(sys.argv[2]) if len(sys.argv) > 2 else 60
ids = collections.Counter(); kinds = collections.Counter(); where = collections.Counter(); ex = {}
rx = re.compile(r"^(.*?):(\d+):(\d+): (?:fatal )?error: (.*)$")
seen = set()
for f in glob.glob(os.path.join(d, "*.log")):
    if f.endswith("_status.log"): continue
    for line in open(f, errors="replace"):
        m = rx.match(line.rstrip())
        if not m: continue
        key = (m.group(1), m.group(2), m.group(3), m.group(4))
        if key in seen: continue          # same header error seen from many TUs counts once
        seen.add(key)
        msg = m.group(4)
        n = re.search(r"(?:unknown type name|use of undeclared identifier|no type named|no member named|no template named|undeclared identifier) '([^']+)'", msg)
        if n and not msg.startswith("no member named"):
            ids[n.group(1)] += 1
        gen = re.sub(r"'[^']*'", "'X'", msg); gen = re.sub(r"\d+", "N", gen)
        kinds[gen] += 1; ex.setdefault(gen, f"{os.path.relpath(m.group(1), os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))}:{m.group(2)}  {msg[:150]}")
        where[os.path.basename(m.group(1))] += 1
print(f"unique errors: {len(seen)}")
print("== missing identifiers:"); print("  ".join(f"{k}:{v}" for k, v in ids.most_common(top)))
print("== error kinds:")
for k, v in kinds.most_common(28): print(f"{v:6d}  {k[:110]}\n          e.g. {ex[k]}")
print("== files with most errors:"); print("  ".join(f"{k}:{v}" for k, v in where.most_common(14)))
