"""Find include names used by the client sources that are not provided by the project tree.
usage: inc_scan.py <Program dir> <sources.txt>"""
import os, re, sys, collections
prog, srclist = sys.argv[1], sys.argv[2]
incdirs = ['Neuz','DX_SDK','BOOST_SDK','../Resource','_Multimedia','_DirectX','_Common','_Interface',
           '_Network/Misc/Include','_Network','_Network/Mcl/Include','_Network/Net/Include']
incdirs = [os.path.normpath(os.path.join(prog,d)) for d in incdirs]
rx = re.compile(rb'^\s*#\s*include\s*([<"])([^>"]+)[>"]', re.M)
def find(name, fromdir):
    name = name.replace('\\','/')
    for d in [fromdir]+incdirs:
        p = os.path.normpath(os.path.join(d,name))
        if os.path.exists(p): return p
    return None
seen, todo = set(), [os.path.join(prog, l.strip()) for l in open(srclist) if l.strip()]
ext = collections.Counter(); extq = collections.Counter()
while todo:
    f = todo.pop()
    k = f.lower()
    if k in seen: continue
    seen.add(k)
    try: data = open(f,'rb').read()
    except OSError: continue
    for m in rx.finditer(data):
        name = m.group(2).decode('latin1').strip()
        p = find(name, os.path.dirname(f))
        if p and '/DX_SDK/' not in p: todo.append(p)
        elif p: extq['[DX_SDK] '+name.lower()] += 1
        else: (ext if m.group(1)==b'<' else extq)[name.lower().replace('\\','/')] += 1
print("files in include closure:", len(seen))
print("== unresolved <...>:"); print('  '.join(f"{k}:{v}" for k,v in sorted(ext.items())))
print("== unresolved \"...\" / DX_SDK:"); print('  '.join(f"{k}:{v}" for k,v in sorted(extq.items())))
