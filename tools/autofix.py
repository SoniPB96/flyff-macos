"""Helpers of tools/autofix.sh (FF_SRC = the game's Program dir).

  autofix.py ptr <ptr_audit logdir> <baseline> <outdir> [--skip <regex>]
      Pointer <-> 32-bit casts of a tools/ptr_audit.sh run, minus the ones the base keeps on purpose (<baseline>).
      Casts whose value takes part in address arithmetic, bit tests or a -1 compare are printed as
      "manual: <file>:<line>: <why>" (FF_P2D/FF_D2P would silently change their result). The rest goes to
      <outdir>/_ptr_casts.txt for tools/fix_ptrcast.py. Last line: "ptr casts: <n> (fixable <a>, manual <b>)".
  autofix.py baseline <ptr_audit logdir>     -> baseline lines (run on the integrated, unmodified base tree)
  autofix.py errors <logdir>                 -> "errors: <n> in <m> files", then "<count>\t<file>" (unique errors)
  autofix.py rej                             -> per *.rej below FF_SRC: "<rej>\t<hunks whose added lines are in the file>\t<hunks>"
  autofix.py msvc <logdir> [--apply] [--skip <regex>]
      Two MSVC-isms tools/fix_wrap.py does not see, driven by clang errors (byte-exact edits, like the other fixers):
      - a temporary passed for a non-const reference parameter where clang only says "no matching function for call"
        and every candidate that fails on an lvalue fails on the same argument  ->  FF_LV(arg)
      - implicit int ("const MAX_X = 5;", "static s_n;")  ->  "const int MAX_X = 5;"
      Last line: "msvc: lvalue args <a>, implicit int <b>, manual <c>".
"""
import collections, glob, hashlib, os, re, sys

ROOT = os.path.realpath(os.environ["FF_SRC"])
WARN = re.compile(r"^(.*?):(\d+):(\d+): warning: (cast to .*?)(?: \[-W[\w-]+\])?$")
ERR = re.compile(r"^(.*?):(\d+):(\d+): (?:fatal )?error: (.*)$")
# Operand delimiting must match what fix_ptrcast.py wraps, so take its helpers (everything before its main part).
_fp = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "fix_ptrcast.py")).read()
H = {}; exec(compile(_fp[:_fp.index("\n_selftest()\n")], "fix_ptrcast.py", "exec"), H)
BINOP = rb"(?:<<|>>|[+\-*/%|^]|&(?!&))"
MINUS1 = rb"(?:\(\s*)?(?:-\s*1\b|INVALID_HANDLE_VALUE\b|0x[fF]{8}\b|~0\b)"


def rel(p):
    """Path from a diagnostic (absolute, or relative to Program/Neuz where the tools compile) -> relative to ROOT."""
    r = os.path.relpath(os.path.realpath(os.path.join(ROOT, "Neuz", p)), ROOT)
    return None if r.startswith("..") else r


def linekey(data, line):
    text = data.split(b"\n")[line - 1]
    return hashlib.md5(b" ".join(text.split())).hexdigest()[:12]


def findings(logdir):
    """{(rel, line, col): message} of all pointer casts in the logs (headers are seen from many sources: once)."""
    out = {}
    for f in glob.glob(os.path.join(logdir, "*.log")):
        for l in open(f, errors="replace"):
            w = WARN.match(l.rstrip())
            if w and rel(w.group(1)):
                out[(rel(w.group(1)), int(w.group(2)), int(w.group(3)))] = w.group(4)
    return out


def span(m, pos):
    """(start, end) of the operand of the C-style cast at m[pos], as fix_ptrcast.py delimits it, or None."""
    t = H["close"](m, pos)
    if t < 0: return None
    s = H["ws"](m, t + 1); e = H["unary_end"](m, s)
    return (s, e) if e > s else None


def top(x):
    """Operand text with outer parentheses removed and everything nested in ()/[] blanked."""
    while x[:1] == b"(" and H["close"](x, 0) == len(x) - 1: x = x[1:-1].strip()
    out, d = bytearray(x), 0
    for i, c in enumerate(x):
        if c in b"([": d += 1
        elif c in b")]": d -= 1
        elif d: out[i] = 32
    return bytes(out)


def risky(m, pos, kind, sp):
    """Why wrapping the cast at m[pos] (operand span sp) would change what the code computes, or None."""
    s, e = sp
    if kind == "d2p":
        if re.search(rb"[\w\)\]]\s*" + BINOP + rb"\s*[\w\(]", top(m[s:e])):
            return "pointer built from integer arithmetic: keep the address in char*/DWORD_PTR (FF_D2P maps back only stored values)"
        return None
    after, before = m[e:e + 40], m[max(0, pos - 40):pos]
    if re.match(rb"\s*[!=]=\s*" + MINUS1, after) or re.search(MINUS1 + rb"\s*[!=]=\s*$", before):
        return "compared with -1/INVALID_HANDLE_VALUE: compare the handle itself (h != INVALID_HANDLE_VALUE)"
    if re.match(rb"\s*(?:" + BINOP + rb"|[<>])(?!=)", after) or re.match(rb"\s*[<>]=", after) \
            or re.search(rb"[\w\)\]]\s*(?:" + BINOP + rb"|[<>]=?)\s*$", before):
        return "address used in arithmetic, a bit test or an ordering compare: use (char*)p / DWORD_PTR instead of a 32-bit value"
    return None


def classify(data, m, offs):
    """{pos: reason or None} for the casts at offsets offs ({pos: kind}); non-C-style casts are left to fix_ptrcast."""
    sp = {p: span(m, p) for p in offs if data[p:p + 1] == b"("}
    diff = set()                                               # (int)p1 - (int)p2: fix_ptrcast makes it a char* difference
    for a in sp:
        for b in sp:
            if sp[a] and sp[b] and offs[a] == offs[b] == "p2d" and re.fullmatch(rb"\s*-\s*", m[sp[a][1]:b]): diff |= {a, b}
    return {p: (risky(m, p, offs[p], sp[p]) if sp.get(p) and p not in diff else None) for p in offs}


def cmd_ptr(logdir, baseline, outdir, skip):
    base = {tuple(l.split()[:2]) for l in open(baseline) if l.strip() and not l.startswith("#")}
    byfile = collections.defaultdict(dict)
    for (r, line, col), msg in findings(logdir).items():
        if not (skip and re.search(skip, r)): byfile[r][(line, col)] = msg
    os.makedirs(outdir, exist_ok=True)
    total = fixable = manual = 0
    with open(os.path.join(outdir, "_ptr_casts.txt"), "w") as out:
        for r in sorted(byfile):
            data = open(os.path.join(ROOT, r), "rb").read(); m = H["mask"](data)
            offs = {}
            for (line, col), msg in byfile[r].items():
                if (r, linekey(data, line)) in base: continue
                try: offs[H["offset_of"](data, line, col)] = (line, col, msg)
                except ValueError: continue
            why = classify(data, m, {p: "p2d" if v[2].startswith("cast to smaller") else "d2p" for p, v in offs.items()})
            for pos in sorted(offs):
                line, col, msg = offs[pos]; total += 1
                if why[pos]: manual += 1; print(f"  manual: {r}:{line}: {why[pos]}")
                else: fixable += 1; out.write(f"{r}:{line}:{col}: warning: {msg}\n")
    print(f"ptr casts: {total} (fixable {fixable}, manual {manual})")


def cmd_baseline(logdir):
    print("# Pointer casts the integrated base tree keeps on purpose (tools/autofix.sh does not touch or report them).")
    print("# <file relative to Program/> <md5 of the whitespace-collapsed source line, 12 hex> <line, informational>")
    seen = set()
    for (r, line, col) in sorted(findings(logdir)):
        k = (r, linekey(open(os.path.join(ROOT, r), "rb").read(), line))
        if k not in seen: seen.add(k); print(f"{k[0]} {k[1]} {line}")


def cmd_errors(logdir):
    seen = set(); per = collections.Counter()
    for f in glob.glob(os.path.join(logdir, "*.log")):
        for l in open(f, errors="replace"):
            e = ERR.match(l.rstrip())
            if not e: continue
            r = rel(e.group(1)) or os.path.basename(e.group(1))
            k = (r, e.group(2), e.group(3), e.group(4))
            if k not in seen: seen.add(k); per[r] += 1
    print(f"errors: {len(seen)} in {len(per)} files")
    for r, n in per.most_common(): print(f"{n}\t{r}")


def cmd_rej():
    """A hunk counts as done when each run of its added lines is now a run of lines in the file (whitespace ignored)."""
    norm = lambda b: b"".join(b.split())                     # FF_LV( x ) == FF_LV(x)
    for rj in sorted(glob.glob(os.path.join(ROOT, "**", "*.rej"), recursive=True)):
        tgt = rj[:-4]
        text = b"\n" + b"\n".join(x for x in map(norm, open(tgt, "rb").read().split(b"\n")) if x) + b"\n" if os.path.exists(tgt) else b""
        hunks = []
        for l in open(rj, "rb").read().split(b"\n"):
            if l.startswith(b"@@"): hunks.append([[]])
            elif hunks and l.startswith(b"+"):
                if norm(l[1:]): hunks[-1][-1].append(norm(l[1:]))
            elif hunks and hunks[-1][-1]: hunks[-1].append([])      # a context/removed line ends a run
        done = sum(1 for h in hunks if any(h) and all(b"\n" + b"\n".join(r) + b"\n" in text for r in h if r))
        print(f"{os.path.relpath(rj, ROOT)}\t{done}\t{len(hunks)}")


NOTE = re.compile(r"^(.*?):(\d+):(\d+): note: (.*)$")
CALL = re.compile(r"no matching (?:member )?function for call to '([^']+)'")
LVAL = re.compile(r"candidate .*not viable: expects an lvalue for (\d+)(?:st|nd|rd|th) argument")


def args_of(m, p):
    """[(start, end)] of the arguments of the call whose '(' is at m[p] (whitespace trimmed), or None."""
    q = H["close"](m, p)
    if q < 0: return None
    out, d, a = [], 0, p + 1
    for i in range(p + 1, q + 1):
        c = m[i]
        if c in b"([{": d += 1
        elif c in b")]}": d -= 1
        if (c == 44 and d == 0) or i == q:
            s, e = H["ws"](m, a), i
            while e > s and m[e - 1] in b" \t\r\n": e -= 1
            out.append((s, e)); a = i + 1
    return out


def msvc_edits(data, m, sites):
    """[(offset, insertion)] and [(line, why)] for {(line, col): ("int",) | ("lv", name, {argument numbers})}."""
    edits, manual = [], []
    for (line, col), site in sorted(sites.items()):
        try: pos = H["offset_of"](data, line, col)
        except ValueError: continue
        if site[0] == "int":
            if re.match(rb"[A-Za-z_]\w*\s*[=;\[,(]", m[pos:]) and re.search(rb"\b(?:const|static|register|volatile|extern)\s+$", m[:pos]):
                edits.append((pos, b"int "))
            else: manual.append((line, "implicit int in an unusual place"))
            continue
        name, nums = site[1].split("::")[-1].encode(), site[2]
        if len(nums) != 1: manual.append((line, f"temporary for a reference parameter: candidates disagree (arguments {sorted(nums)})")); continue
        n = nums.pop(); p = H["ws"](m, pos + len(name))
        a = args_of(m, p) if m[pos:pos + len(name)] == name and m[p:p + 1] == b"(" else None
        if not a or n > len(a) or re.search(rb"<[^<>()]*,[^<>()]*>", m[p:H["close"](m, p)]):
            manual.append((line, f"temporary for reference parameter {n}: call not found at the location (macro?)")); continue
        s, e = a[n - 1]
        if not data[s:e].startswith(b"FF_LV("): edits += [(e, b")"), (s, b"FF_LV(")]
    return edits, manual


def cmd_msvc(logdir, apply_, skip):
    sites = collections.defaultdict(dict)
    for f in glob.glob(os.path.join(logdir, "*.log")):
        cur = None
        for l in open(f, errors="replace"):
            l = l.rstrip("\n")
            n = NOTE.match(l)
            if n:
                lv = LVAL.search(n.group(4))
                if cur is not None and lv: cur.add(int(lv.group(1)))
                continue
            if re.match(r"^.*?:\d+:\d+: (?:warning|error|fatal error): ", l): cur = None   # source snippets keep it
            e = ERR.match(l)
            if not e or not rel(e.group(1)) or (skip and re.search(skip, rel(e.group(1)))): continue
            key, msg = (int(e.group(2)), int(e.group(3))), e.group(4)
            if msg.startswith("a type specifier is required for all declarations"): sites[rel(e.group(1))][key] = ("int",)
            elif CALL.match(msg):
                site = sites[rel(e.group(1))].setdefault(key, ("lv", CALL.match(msg).group(1), set())); cur = site[2]
    nlv = nint = nman = 0
    for r in sorted(sites):
        sites[r] = {k: v for k, v in sites[r].items() if v[0] == "int" or v[2]}   # no lvalue note: another problem
        if not sites[r]: continue
        data = open(os.path.join(ROOT, r), "rb").read()
        edits, manual = msvc_edits(data, H["mask"](data), sites[r])
        nint += sum(1 for _, x in edits if x == b"int "); nlv += sum(1 for _, x in edits if x == b"FF_LV(")
        for line, why in manual: nman += 1; print(f"  manual: {r}:{line}: {why}")
        if apply_ and edits:
            for off, ins in sorted(edits, key=lambda x: x[0], reverse=True): data = data[:off] + ins + data[off:]
            open(os.path.join(ROOT, r), "wb").write(data)
    print(f"msvc: lvalue args {nlv}, implicit int {nint}, manual {nman}" + ("" if apply_ else "  (dry run; add --apply)"))


def _selftest():
    src = (b"a = (DWORD)p + 4; b = (DWORD)q; c = (int)x - (int)y; if( (int)h != -1 ) ; d = (T*)(dw + 8); e = (T*)dw;"
           b" f = (T*)m_a[i*2]; g = (DWORD)s < (DWORD)t; h = (T*)((DWORD)u + 1);")
    m = H["mask"](src); casts = [i for i in range(len(src)) if src[i:i + 3] in (b"(DW", b"(in", b"(T*")]
    kinds = ["p2d", "p2d", "p2d", "p2d", "p2d", "d2p", "d2p", "d2p", "p2d", "p2d", "d2p", "p2d"]
    why = classify(src, m, dict(zip(casts, kinds)))
    got = [int(why[p] is not None) for p in casts]
    assert got == [1, 0, 0, 0, 1, 1, 0, 0, 1, 1, 1, 1], got
    src = b"\tconst MAX_X = 18;\n\tCreateSfx( pd, XI_A, pObj->GetPos(), f( a, b ) );\n"
    e, man = msvc_edits(src, H["mask"](src), {(1, 8): ("int",), (2, 2): ("lv", "CreateSfx", {3})})
    for off, ins in sorted(e, reverse=True): src = src[:off] + ins + src[off:]
    assert src == b"\tconst int MAX_X = 18;\n\tCreateSfx( pd, XI_A, FF_LV(pObj->GetPos()), f( a, b ) );\n" and not man, (src, man)


_selftest()
if __name__ == "__main__":
    a = sys.argv[1:]
    skip = a[a.index("--skip") + 1] if "--skip" in a else None
    {"ptr": lambda: cmd_ptr(a[1], a[2], a[3], skip), "baseline": lambda: cmd_baseline(a[1]),
     "errors": lambda: cmd_errors(a[1]), "rej": cmd_rej, "msvc": lambda: cmd_msvc(a[1], "--apply" in a, skip)}[a[0]]()
