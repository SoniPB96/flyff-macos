"""Fix code that relies on MSVC's old for-scope rule (loop variable still visible after the loop).

  for( int i = 0; i < n; i++ ) { ... }        int i; for( i = 0; i < n; i++ ) { ... }
  if( i == n ) ...                      ->    if( i == n ) ...

Driven by clang diagnostics: for every "use of undeclared identifier 'x'" the nearest preceding
`for( T x ...` in an enclosing block is hoisted. Later loops at the same brace depth of that block
that redeclare the same name with the same type are changed to plain assignments, which is what the
old rule meant (one variable per enclosing scope).

IMPORTANT: run it on logs produced with an unlimited error count (tools/check.sh <dir> <re> 0) from
sources that have not been partially fixed, otherwise a use that belongs to a later loop can silently
bind to an earlier hoisted variable.

usage: fix_forscope.py <logdir> [--apply] [--only <path-regex>] [--skip <path-regex>]
"""
import collections, glob, os, re, sys

ROOT = os.path.realpath(os.environ.get("FF_SRC") or os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "SourceFlyFF", "Program")) + "/"
args = sys.argv[1:]
logdir = args.pop(0)
apply_ = "--apply" in args
only = re.compile(args[args.index("--only") + 1]) if "--only" in args else None
skip = re.compile(args[args.index("--skip") + 1]) if "--skip" in args else None

ERR = re.compile(r"^(.*?):(\d+):(\d+): error: use of undeclared identifier '([A-Za-z_]\w*)'")
KW = (b"if", b"for", b"while", b"switch")


def mask(data):
    """Blank out comments, string and char literals (same length), keep newlines."""
    out = bytearray(data)
    i, n = 0, len(data)
    while i < n:
        c = data[i:i + 2]
        if c == b"//":
            j = data.find(b"\n", i)
            j = n if j < 0 else j
            # a line comment continues after a backslash-newline
            while j < n and data[j - 1:j] == b"\\" or (j < n and data[j - 2:j] == b"\\\r"):
                k = data.find(b"\n", j + 1)
                j = n if k < 0 else k
            for k in range(i, j):
                if out[k] not in (10, 13): out[k] = 32
            i = j
        elif c == b"/*":
            j = data.find(b"*/", i + 2)
            j = n if j < 0 else j + 2
            for k in range(i, j):
                if out[k] not in (10, 13): out[k] = 32
            i = j
        elif data[i] in (34, 39):
            q = data[i]; j = i + 1
            while j < n and data[j] != q and data[j] != 10:
                j += 2 if data[j] == 92 else 1
            for k in range(i + 1, min(j, n)):
                if out[k] not in (10, 13): out[k] = 32
            i = j + 1
        else:
            i += 1
    return bytes(out)


def match_close(m, i, o, c):
    """m[i] == o; return index of the matching c, or -1."""
    depth = 0
    for j in range(i, len(m)):
        if m[j] == o: depth += 1
        elif m[j] == c:
            depth -= 1
            if depth == 0: return j
    return -1


def skip_ws(m, i):
    while i < len(m) and m[i] in b" \t\r\n": i += 1
    return i


def stmt_end(m, i):
    """Index one past the statement starting at i."""
    i = skip_ws(m, i)
    if i >= len(m): return i
    if m[i] == 123:  # {
        j = match_close(m, i, 123, 125)
        return len(m) if j < 0 else j + 1
    w = re.match(rb"[A-Za-z_]\w*", m[i:])
    word = w.group(0) if w else b""
    if word in KW:
        p = skip_ws(m, i + len(word))
        if p < len(m) and m[p] == 40:
            q = match_close(m, p, 40, 41)
            if q < 0: return len(m)
            e = stmt_end(m, q + 1)
            if word == b"if":
                r = skip_ws(m, e)
                if m[r:r + 4] == b"else" and not re.match(rb"\w", m[r + 4:r + 5]):
                    e = stmt_end(m, r + 4)
            return e
    if word == b"do":
        e = stmt_end(m, i + 2)
        j = m.find(b";", e)
        return len(m) if j < 0 else j + 1
    if word == b"else":
        return stmt_end(m, i + 4)
    depth = 0
    for j in range(i, len(m)):
        ch = m[j]
        if ch in b"({[": depth += 1
        elif ch in b")}]":
            if depth == 0: return j   # ran into the end of the enclosing block
            depth -= 1
        elif ch == 59 and depth == 0: return j + 1
    return len(m)


def enclosing_block(m, pos):
    """(start, end) of the innermost {...} containing pos; (0, len) at file scope."""
    depth = 0
    for j in range(pos - 1, -1, -1):
        if m[j] == 125: depth += 1
        elif m[j] == 123:
            if depth == 0:
                e = match_close(m, j, 123, 125)
                return j, (len(m) if e < 0 else e)
            depth -= 1
    return 0, len(m)


def split_top(s):
    parts, depth, last = [], 0, 0
    for j, ch in enumerate(s):
        if ch in b"([{<": depth += 1
        elif ch in b")]}>": depth -= 1
        elif ch == 44 and depth == 0:
            parts.append(s[last:j]); last = j + 1
    parts.append(s[last:])
    return parts


DECL = re.compile(rb"^\s*((?:[A-Za-z_][\w:]*(?:\s*<[^;=]*?>(?:::\w+)*)?[\s\*&]+)+?)([A-Za-z_]\w*)\s*(=.*)?$", re.S)
NOT_TYPES = (b"return", b"delete", b"new", b"else", b"case", b"goto", b"throw")


class Loop:
    def __init__(self, m, pos):
        self.pos = pos; self.ok = False
        p = skip_ws(m, pos + 3)
        if p >= len(m) or m[p] != 40: return
        self.lp = p
        self.rp = match_close(m, p, 40, 41)
        if self.rp < 0: return
        semi = -1; depth = 0
        for j in range(p + 1, self.rp):
            ch = m[j]
            if ch in b"([{": depth += 1
            elif ch in b")]}": depth -= 1
            elif ch == 59 and depth == 0: semi = j; break
        if semi < 0: return
        self.init_start, self.init_end = p + 1, semi
        parts = split_top(m[p + 1:semi])
        d = DECL.match(parts[0])
        if not d: return
        base = d.group(1)
        stars = re.search(rb"[\s\*&]*$", base).group(0)
        self.type = base[:len(base) - len(stars)].strip()
        if not self.type or self.type.split()[0] in NOT_TYPES: return
        self.decls = [(stars.strip(), d.group(2), (d.group(3) or b"").strip())]
        for part in parts[1:]:
            e = re.match(rb"^\s*([\*&\s]*)([A-Za-z_]\w*)\s*(=.*)?$", part, re.S)
            if not e: return
            self.decls.append((e.group(1).strip(), e.group(2), (e.group(3) or b"").strip()))
        self.names = [n for _, n, _ in self.decls]
        self.end = stmt_end(m, self.rp + 1)
        self.block = enclosing_block(m, pos)
        self.ok = True


def offset_of(data, line, col):
    off = 0
    for _ in range(line - 1):
        off = data.index(b"\n", off) + 1
    return off + col - 1


def process(path, sites):
    data = open(path, "rb").read()
    m = mask(data)
    loops = [L for L in (Loop(m, x.start()) for x in re.finditer(rb"\bfor\b", m)) if L.ok]
    hoist, convert, manual = {}, {}, []
    for line, col, name in sorted(sites):
        nb = name.encode()
        try: pos = offset_of(data, line, col)
        except ValueError: continue
        cand = None
        for L in reversed(loops):
            if L.pos >= pos or nb not in L.names: continue
            if pos < L.end: cand = "inside"; break          # used inside its own loop: not a scope problem
            if pos > L.block[1]: continue                    # loop's block already closed
            cand = L; break
        if cand is None or cand == "inside": continue
        if cand.pos in convert: continue                     # already reuses an earlier hoisted variable
        prev = m[:cand.pos].rstrip()
        if prev.endswith(b")") or prev.endswith(b"else") or prev.endswith(b"do"):
            manual.append((line, name, "loop is an unbraced sub-statement")); continue
        if cand.pos not in hoist:
            hoist[cand.pos] = cand
            for L in loops:   # later loops directly in the same block share the hoisted variable
                if L.pos > cand.pos and L.block == cand.block and L.type == cand.type and L.names == cand.names:
                    convert[L.pos] = L
    for pos in list(hoist):
        if pos in convert: del hoist[pos]
    edits = []
    for L in hoist.values():
        decl = L.type + b" " + b", ".join((s + b" " if s else b"") + n for s, n, _ in L.decls) + b"; "
        init = b", ".join(n + b" " + i for _, n, i in L.decls if i)
        edits.append((L.init_start, L.init_end, b" " + init if init else b""))
        edits.append((L.pos, L.pos, decl))
    for L in convert.values():
        init = b", ".join(n + b" " + i for _, n, i in L.decls if i)
        edits.append((L.init_start, L.init_end, b" " + init if init else b""))
    if apply_ and edits:
        for s, e, new in sorted(edits, key=lambda x: (x[0], x[1]), reverse=True):
            data = data[:s] + new + data[e:]
        open(path, "wb").write(data)
    return len(hoist), len(convert), manual


def _selftest():
    src = (b"void f(){\r\n\tfor( int i = 0; i < 3; i++ ) { g(i); }\r\n\tif( i == 3 ) h();\r\n"
           b"\tfor( int i = 0; i < 5; i++ ) k(i);\r\n\treturn i;\r\n}\r\n")
    m = mask(src)
    ls = [L for L in (Loop(m, x.start()) for x in re.finditer(rb"\bfor\b", m)) if L.ok]
    assert len(ls) == 2 and ls[0].names == [b"i"] and ls[0].type == b"int", ls
    assert src[ls[0].end - 1:ls[0].end] == b"}" and src[ls[1].end - 1:ls[1].end] == b";"
    assert mask(b'a "x//y" /*c*/ b // z') == b'a "    "       b     '
    assert Loop(mask(b"for( i = 0; i<2; i++ ) ;"), 0).ok is False
    L = Loop(mask(b"for( vector<int>::iterator it = v.begin(), e = v.end(); it != e; ++it ) ;"), 0)
    assert L.ok and L.names == [b"it", b"e"] and L.type == b"vector<int>::iterator", (L.type, L.names)
    L = Loop(mask(b"for( CObj* p = a, *q = b; p; p = q ) ;"), 0)
    assert L.ok and L.type == b"CObj" and L.decls[0][0] == b"*" and L.decls[1][0] == b"*", L.decls


_selftest()

sites = collections.defaultdict(set)
for f in glob.glob(os.path.join(logdir, "*.log")):
    for line in open(f, errors="replace"):
        e = ERR.match(line)
        if not e: continue
        p = e.group(1)
        if not os.path.isabs(p): p = os.path.join(ROOT, "Neuz", p)
        p = os.path.realpath(p)
        rel = os.path.relpath(p, os.path.realpath(ROOT))
        if rel.startswith(".."): continue
        if only and not only.search(rel): continue
        if skip and skip.search(rel): continue
        sites[p].add((int(e.group(2)), int(e.group(3)), e.group(4)))

th = tc = 0
for p in sorted(sites):
    h, c, manual = process(p, sites[p])
    th += h; tc += c
    if h or c or manual:
        print(f"{os.path.relpath(p, ROOT)}: hoisted {h}, reused {c}" + "".join(f"\n    manual: line {l} '{n}': {why}" for l, n, why in manual))
print(f"total: hoisted {th}, reused {tc}, files {len(sites)}" + ("" if apply_ else "  (dry run; add --apply)"))


