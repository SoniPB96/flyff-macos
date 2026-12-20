"""List ClCompile sources of a .vcxproj that are built in a given configuration.
usage: vcx_list.py <vcxproj> <config e.g. NoGameguard|Win32>"""
import os, re, sys
import xml.etree.ElementTree as ET
proj, cfg = sys.argv[1], sys.argv[2]
ns = {'m': 'http://schemas.microsoft.com/developer/msbuild/2003'}
root = ET.parse(proj).getroot()
base = os.path.dirname(os.path.abspath(proj))
def real(p):
    # resolve case-insensitively, component by component, to the on-disk spelling
    parts = p.replace('\\', '/').split('/')
    cur = base
    for part in parts:
        if part in ('.', ''): continue
        if part == '..': cur = os.path.dirname(cur); continue
        try: names = os.listdir(cur)
        except OSError: return None
        m = [n for n in names if n.lower() == part.lower()]
        if not m: return None
        cur = os.path.join(cur, m[0])
    return cur
out, missing, excluded = [], [], []
for c in root.iterfind('.//m:ClCompile', ns):
    inc = c.get('Include')
    if not inc: continue
    ex = False
    for e in c.iterfind('m:ExcludedFromBuild', ns):
        cond = e.get('Condition') or ''
        if (not cond or cfg in cond) and (e.text or '').strip().lower() == 'true': ex = True
    if ex: excluded.append(inc); continue
    r = real(inc)
    (out if r else missing).append(r or inc)
prog = os.path.dirname(base)
for o in out: print(os.path.relpath(o, prog))   # relative to Program/, the form sources.txt uses
print(f"# built={len(out)} excluded={len(excluded)} missing={len(missing)}", file=sys.stderr)
for m in missing: print("# MISSING", m, file=sys.stderr)
for m in excluded: print("# EXCLUDED", m, file=sys.stderr)
