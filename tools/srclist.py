"""Source lists for the Makefile.
  srclist.py game     -> absolute paths: sources.txt (relative to Program/) minus build/*.exclude (matched case-insensitively,
                         entries relative to Program/, '\\' or '/', '#' comments allowed)
  srclist.py compat   -> every file in build/*.sources that is compiled with the game prefix header
  srclist.py plain    -> the same for files compiled WITHOUT the prefix (.mm/.m/.c, or a line ending in " plain")
"""
import glob, os, sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PROG = os.path.realpath(os.environ.get("FF_SRC") or os.path.join(HERE, "..", "SourceFlyFF", "Program"))
mode = sys.argv[1]


def lines(pattern):
    for f in sorted(glob.glob(os.path.join(HERE, "build", pattern))):
        for l in open(f, errors="replace"):
            l = l.split("#")[0].strip()
            if l:
                yield l


if mode == "game":
    excl = set()
    for l in lines("*.exclude"):
        l = l.replace("\\", "/")
        if l.lower().startswith("program/"):
            l = l[8:]
        excl.add(os.path.normpath(l).lower())
    for s in open(os.environ.get("FF_SOURCES") or os.path.join(HERE, "sources.txt")):   # FF_SOURCES: list of another tree
        s = s.strip()
        if s and os.path.normpath(s).lower() not in excl:   # sources.txt holds paths relative to Program/
            print(os.path.join(PROG, s))
else:
    seen = set()
    for l in lines("*.sources"):
        plain = l.endswith(" plain")
        if plain:
            l = l[:-6].strip()
        p = os.path.realpath(l if os.path.isabs(l) else os.path.join(HERE, l))
        plain = plain or p.endswith((".mm", ".m", ".c"))
        if p in seen or not os.path.exists(p):
            continue
        seen.add(p)
        if plain == (mode == "plain"):
            print(p)
