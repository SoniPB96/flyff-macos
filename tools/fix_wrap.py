"""Wrap expressions that MSVC accepts and standard C++ rejects, driven by clang diagnostics:
  - CString / std::string passed through `...`      ->  (LPCTSTR)(expr)   /  (expr).c_str()
  - address of a temporary        &T(a,b)            ->  &FF_LV(T(a,b))
  - temporary bound to T&         f( T(a,b) )        ->  f( FF_LV(T(a,b)) )
usage: fix_wrap.py <logdir> [--apply] [--only <path-regex>] [--skip <path-regex>]   (regex over paths relative to Program/)
"""
import collections, glob, os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
ROOT = os.path.realpath(os.environ.get("FF_SRC") or os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "SourceFlyFF", "Program")) + "/"
args = sys.argv[1:]; logdir = args.pop(0); apply_ = "--apply" in args
skip = re.compile(args[args.index("--skip") + 1]) if "--skip" in args else None
only = re.compile(args[args.index("--only") + 1]) if "--only" in args else None
ERR = re.compile(r"^(.*?):(\d+):(\d+): error: (.*)$")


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
    pair = {40: 41, 91: 93, 123: 125}; o = m[i]; c = pair[o]; d = 0
    for j in range(i, len(m)):
        if m[j] == o: d += 1
        elif m[j] == c:
            d -= 1
            if d == 0: return j
    return -1


def arg_end(m, i):
    """End (exclusive) of the argument expression starting at i."""
    d = 0; j = i
    while j < len(m):
        ch = m[j]
        if ch in b"([{": d += 1
        elif ch in b")]}":
            if d == 0: break
            d -= 1
        elif ch in b",;" and d == 0: break
        j += 1
    while j > i and m[j - 1] in b" \t\r\n": j -= 1
    return j


def operand_end(m, i):
    """End (exclusive) of the postfix expression starting at i (operand of unary &)."""
    j = i
    if m[j] == 40:
        j = close(m, j) + 1
        if j == 0: return -1
    else:
        w = re.match(rb"(?:::)?[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*", m[j:])
        if not w: return -1
        j += w.end()
    while j < len(m):
        if m[j] in (40, 91):
            e = close(m, j)
            if e < 0: return -1
            j = e + 1
        elif m[j] == 46 or m[j:j + 2] == b"->":
            k = j + (1 if m[j] == 46 else 2)
            w = re.match(rb"\s*[A-Za-z_]\w*", m[k:])
            if not w: break
            j = k + w.end()
        else: break
    return j


def expr_start(m, pos):
    """Clang reports a member access `a->b.c` at the member name. Walk back to the start of the postfix chain."""
    i = pos
    while True:
        j = i
        while j > 0 and m[j - 1] in b" \t": j -= 1
        if m[j - 2:j] == b"->": j -= 2
        elif m[j - 1:j] == b"." and not m[j - 2:j - 1].isdigit(): j -= 1
        else: return i
        while j > 0 and m[j - 1] in b" \t": j -= 1
        # operand before the . or ->: [...] / (...) suffixes, then a (qualified) name or a parenthesised expression
        while j > 0 and m[j - 1] in b")]":
            o = {41: 40, 93: 91}[m[j - 1]]; c = m[j - 1]; d = 0; k = j - 1
            while k >= 0:
                if m[k] == c: d += 1
                elif m[k] == o:
                    d -= 1
                    if d == 0: break
                k -= 1
            if k < 0: return i
            j = k
            while j > 0 and m[j - 1] in b" \t": j -= 1
        k = j
        while k > 0 and (m[k - 1:k].isalnum() or m[k - 1] in b"_:"): k -= 1
        if k == j and m[j:j + 1] != b"(": return i
        i = k


def offset_of(data, line, col):
    off = 0
    for _ in range(line - 1): off = data.index(b"\n", off) + 1
    return off + col - 1


def plan(data, m, pos, msg):
    if "variadic" in msg or msg.startswith("non-const lvalue reference"):
        pos = expr_start(m, pos)
    if "variadic" in msg:
        e = arg_end(m, pos)
        if e <= pos: return None
        if "CString" in msg: return [(pos, b"(LPCTSTR)("), (e, b")")]
        if "string" in msg: return [(pos, b"("), (e, b").c_str()")]
        return None
    if msg.startswith("taking the address of a temporary"):
        if data[pos:pos + 1] != b"&": return None
        s = pos + 1
        while m[s] in b" \t": s += 1
        e = operand_end(m, s)
        if e <= s: return None
        return [(s, b"FF_LV("), (e, b")")]
    if msg.startswith("non-const lvalue reference to type") and "cannot bind to a temporary" in msg:
        e = arg_end(m, pos)
        if e <= pos: return None
        return [(pos, b"FF_LV("), (e, b")")]
    return None


def _selftest():
    s = b'f( "%s, %d", str, GetName( a, b ), n );'; m = mask(s)
    assert s[13:arg_end(m, 13)] == b"str" and s[18:arg_end(m, 18)] == b"GetName( a, b )"
    s = b"g( &D3DXVECTOR3( 0, 1, 2 ), &(a+b), &p->Get().v, 1 );"; m = mask(s)
    assert s[4:operand_end(m, 4)] == b"D3DXVECTOR3( 0, 1, 2 )"
    assert s[29:operand_end(m, 29)] == b"(a+b)" and s[37:operand_end(m, 37)] == b"p->Get().v"
    assert plan(s, m, 3, "taking the address of a temporary object of type 'X'") == [(4, b"FF_LV("), (26, b")")]
    s = b'f( "%s", lpCharacter->m_strName, a.b( 1 )[2].c, x );'; m = mask(s)
    assert expr_start(m, s.index(b"m_strName")) == s.index(b"lpCharacter")
    assert expr_start(m, s.index(b".c,") + 1) == s.index(b"a.b")
    assert expr_start(m, s.index(b"x )")) == s.index(b"x )")
    assert plan(s, m, s.index(b"m_strName"), "cannot pass object of non-trivial type 'CString' through variadic function")[0] == (9, b"(LPCTSTR)(")


_selftest()
sites = collections.defaultdict(dict)
for f in glob.glob(os.path.join(logdir, "*.log")):
    for line in open(f, errors="replace"):
        e = ERR.match(line)
        if not e: continue
        p = e.group(1)
        if not os.path.isabs(p): p = os.path.join(ROOT, "Neuz", p)
        p = os.path.realpath(p); rel = os.path.relpath(p, os.path.realpath(ROOT))
        if rel.startswith("..") or (skip and skip.search(rel)) or (only and not only.search(rel)): continue
        sites[p][(int(e.group(2)), int(e.group(3)))] = e.group(4)
total = failed = 0
for p in sorted(sites):
    data = open(p, "rb").read(); m = mask(data); edits = {}
    for (line, col), msg in sites[p].items():
        try: pos = offset_of(data, line, col)
        except ValueError: continue
        pl = plan(data, m, pos, msg)
        if pl is None:
            if "variadic" in msg or "temporary" in msg:
                failed += 1; print(f"  manual: {os.path.relpath(p, ROOT)}:{line}: {msg[:90]}")
            continue
        if pl[0][0] in edits: continue
        edits[pl[0][0]] = pl; total += 1
    if apply_ and edits:
        flat = sorted((x for pl in edits.values() for x in pl), key=lambda x: x[0], reverse=True)
        for off, ins in flat: data = data[:off] + ins + data[off:]
        open(p, "wb").write(data)
print(f"total wrapped: {total}, manual: {failed}" + ("" if apply_ else "  (dry run; add --apply)"))
