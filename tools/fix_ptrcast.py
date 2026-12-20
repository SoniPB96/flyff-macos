"""Make pointer <-> 32-bit integer casts safe on a 64-bit target, driven by tools/ptr_audit.sh logs.

  (DWORD)pItem          ->  (DWORD)FF_P2D(pItem)        pointer stored in a 32-bit field
  (CItemElem*)m_dwData  ->  (CItemElem*)FF_D2P(m_dwData) ... and read back

FF_P2D/FF_D2P (compat/src/core_extra.cpp) translate through a table, so 32-bit fields, packets and
file layouts keep their size. On Windows both macros expand to their argument.

Pointer differences written as (int)p1 - (int)p2 become (int)( (char*)(p1) - (char*)(p2) ).
Not handled automatically (reported as "manual"): casts that are not C-style (static_cast<DWORD>(p), DWORD(p)).

usage: fix_ptrcast.py <ptr_audit logdir> [--apply] [--only <path-regex>] [--skip <path-regex>]
"""
import collections, os, re, sys

ROOT = os.path.realpath(os.environ.get("FF_SRC") or os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "SourceFlyFF", "Program")) + "/"
args = sys.argv[1:]; logdir = args.pop(0); apply_ = "--apply" in args
only = re.compile(args[args.index("--only") + 1]) if "--only" in args else None
skip = re.compile(args[args.index("--skip") + 1]) if "--skip" in args else None
LINE = re.compile(r"^(.*?):(\d+):(\d+): warning: cast to (smaller integer type '[^']+'(?: \(aka '[^']+'\))? from '[^']+'|'[^']+'(?: \(aka '[^']+'\))? from smaller integer type)")
PAIR = {40: 41, 91: 93, 123: 125}
TYPEISH = re.compile(rb"^\s*(?:(?:const|unsigned|signed|struct|class|volatile)\s+)*[A-Za-z_][\w:]*(?:\s*<[^()]*>)?(?:\s+(?:int|char|short|__int64))*[\s\*&]*(?:const\s*)?[\s\*&]*$")


def mask(data):
    out = bytearray(data); i, n = 0, len(data)
    while i < n:
        c = data[i:i + 2]
        if c == b"//":
            j = data.find(b"\n", i); j = n if j < 0 else j
        elif c == b"/*":
            j = data.find(b"*/", i + 2); j = n if j < 0 else j + 2
        elif data[i] in (34, 39):
            q = data[i]; j = i + 1
            while j < n and data[j] != q and data[j] != 10: j += 2 if data[j] == 92 else 1
            for k in range(i + 1, min(j, n)): out[k] = 32
            i = j + 1; continue
        else:
            i += 1; continue
        for k in range(i, j):
            if out[k] not in (10, 13): out[k] = 32
        i = j
    return bytes(out)


def close(m, i):
    o = m[i]; c = PAIR[o]; d = 0
    for j in range(i, len(m)):
        if m[j] == o: d += 1
        elif m[j] == c:
            d -= 1
            if d == 0: return j
    return -1


def ws(m, i):
    while i < len(m) and m[i] in b" \t\r\n": i += 1
    return i


def unary_end(m, i):
    """End (exclusive) of the unary expression starting at i, or -1."""
    i = ws(m, i)
    while i < len(m):                                   # prefix operators and nested casts
        if m[i:i + 2] in (b"++", b"--"): i = ws(m, i + 2); continue
        if m[i] in b"*&-!~+": i = ws(m, i + 1); continue
        if m[i] == 40:
            e = close(m, i)
            if e < 0: return -1
            nxt = ws(m, e + 1)
            if TYPEISH.match(m[i + 1:e]) and nxt < len(m) and (m[nxt:nxt + 1].isalnum() or m[nxt] in b"_(*&-!~"):
                i = nxt; continue                       # (type) operand
        break
    if i >= len(m): return -1
    if m[i] == 40:
        j = close(m, i) + 1
        if j == 0: return -1
    else:
        w = re.match(rb"(?:::)?[A-Za-z_]\w*(?:\s*::\s*[A-Za-z_]\w*)*|\d[\w\.]*", m[i:])
        if not w: return -1
        j = i + w.end()
    while j < len(m):                                   # postfix suffixes
        k = ws(m, j) if m[j:j + 1] in (b" ", b"\t") and m[ws(m, j):ws(m, j) + 1] in (b"(", b"[") else j
        if m[k:k + 1] in (b"(", b"["):
            e = close(m, k)
            if e < 0: return -1
            j = e + 1
        elif m[j:j + 2] == b"->" or (m[j:j + 1] == b"." and not m[j + 1:j + 2].isdigit()):
            k = j + (2 if m[j:j + 2] == b"->" else 1)
            w = re.match(rb"\s*[A-Za-z_]\w*", m[k:])
            if not w: break
            j = k + w.end()
        elif m[j:j + 2] in (b"++", b"--"): j += 2
        else: break
    return j


def offset_of(data, line, col):
    off = 0
    for _ in range(line - 1): off = data.index(b"\n", off) + 1
    return off + col - 1


def _selftest():
    for src, want in ((b"(DWORD)pItem;", b"pItem"), (b"(CItemElem*) m_pShortcut->m_dwData )", b"m_pShortcut->m_dwData"),
                      (b"(DWORD)(void*)this, 1", b"(void*)this"), (b"(int)&pVertices[ i * 6 ].x - 1", b"&pVertices[ i * 6 ].x"),
                      (b"(LONG)GetWnd( a, b )->m_p + 2", b"GetWnd( a, b )->m_p"), (b"(T*)( a + b ) ;", b"( a + b )")):
        m = mask(src); e = close(m, 0); s = ws(m, e + 1)
        assert src[s:unary_end(m, s)] == want, (src, src[s:unary_end(m, s)])


_selftest()
sites = collections.defaultdict(dict)
listing = os.path.join(logdir, "_ptr_casts.txt")
for line in open(listing, errors="replace"):
    e = LINE.match(line)
    if not e: continue
    rel = e.group(1)
    p = os.path.realpath(os.path.join(ROOT, rel))
    rel = os.path.relpath(p, os.path.realpath(ROOT))
    if rel.startswith("..") or (only and not only.search(rel)) or (skip and skip.search(rel)): continue
    sites[p][(int(e.group(2)), int(e.group(3)))] = "p2d" if e.group(4).startswith("smaller") else "d2p"

done = manual = 0
for p in sorted(sites):
    data = open(p, "rb").read(); m = mask(data); plans = []
    for (line, col), kind in sorted(sites[p].items()):
        try: pos = offset_of(data, line, col)
        except ValueError: continue
        why = None
        if data[pos:pos + 1] != b"(": why = "not a C-style cast"
        else:
            tclose = close(m, pos)
            s = ws(m, tclose + 1) if tclose > 0 else -1
            e = unary_end(m, s) if s > 0 else -1
            if e <= s: why = "could not delimit the operand"
            elif m[s:s + 7] in (b"FF_P2D(", b"FF_D2P("): continue
        if why:
            manual += 1; print(f"  manual: {os.path.relpath(p, ROOT)}:{line}: {why}"); continue
        plans.append([pos, s, e, kind, line])
    for a, b in zip(plans, plans[1:]):                  # (int)p1 - (int)p2
        if a[3] == b[3] == "p2d" and re.fullmatch(rb"\s*-\s*", m[a[2]:b[0]]):
            a[3] = b[3] = "diff"
    edits = []   # (start, end, replacement); end == start for an insertion
    i = 0
    while i < len(plans):
        pos, s, e, kind, line = plans[i]
        if kind == "diff" and i + 1 < len(plans) and plans[i + 1][3] == "diff":
            # (int)p1 - (int)p2  ->  (int)( (char*)(p1) - (char*)(p2) ): same number, no truncated addresses
            b = plans[i + 1]
            cast = data[pos:close(m, pos) + 1]
            edits.append((pos, b[2], cast + b"( (char*)(" + data[s:e] + b") - (char*)(" + data[b[1]:b[2]] + b") )"))
            done += 2; i += 2; continue
        edits += [(e, e, b")"), (s, s, b"FF_P2D(" if kind == "p2d" else b"FF_D2P(")]; done += 1; i += 1
    if apply_ and edits:
        for a, b, new in sorted(edits, key=lambda x: (x[0], x[1]), reverse=True): data = data[:a] + new + data[b:]
        open(p, "wb").write(data)
print(f"wrapped: {done}, manual: {manual}" + ("" if apply_ else "  (dry run; add --apply)"))
