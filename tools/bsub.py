"""Byte-exact search/replace in a (CP949, CRLF) game source file.
usage: bsub.py <file> [--all] [--re] <old> <new> [<old> <new> ...]
'\\n' in old/new matches the file's own line ending. Fails if an <old> is missing (or not unique without --all)."""
import re, sys
args = sys.argv[1:]; path = args.pop(0)
many = regex = False
while args and args[0] in ("--all", "--re"):
    if args.pop(0) == "--all": many = True
    else: regex = True
data = open(path, "rb").read()
eol = b"\r\n" if b"\r\n" in data else b"\n"
assert len(args) % 2 == 0 and args, "need old/new pairs"
for i in range(0, len(args), 2):
    old = args[i].encode("latin1").replace(b"\n", eol); new = args[i+1].encode("latin1").replace(b"\n", eol)
    if regex:
        n = len(re.findall(old, data))
        if n == 0 or (n > 1 and not many): sys.exit(f"{path}: pattern {args[i]!r} matched {n} times")
        data = re.sub(old, new, data)
    else:
        n = data.count(old)
        if n == 0 or (n > 1 and not many): sys.exit(f"{path}: {args[i]!r} found {n} times")
        data = data.replace(old, new)
    print(f"{path}: {n} x {args[i][:50]!r}")
open(path, "wb").write(data)
