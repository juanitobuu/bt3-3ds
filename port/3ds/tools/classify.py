#!/usr/bin/env python3
"""Sorts the symbols the 3DS link still needs (build_game.py) by the file of the PC port that provides each one."""
import collections, pathlib, re
ROOT = pathlib.Path(__file__).resolve().parents[3]
need = set((ROOT / "port/build/3ds/undefined.txt").read_text().split())
where = {}
for f in sorted((ROOT / "port/data").glob("*.s")):
    for n in re.findall(r"^\.globl\s+(\w+)", f.read_text(), re.M):
        where.setdefault(n, "port/data (tables read from the user's disc)")
files = sorted((ROOT / "port/src").glob("*.c")) + sorted((ROOT / "port/src/gs").glob("*.c*")) + sorted((ROOT / "src/port").glob("*.c"))
ident = re.compile(r"^(?!static\b|typedef\b|extern\b|#|\s)[A-Za-z_][^;=\n]*?\b(\w+)\s*(?:\(|\[|=|;)", re.M)
for f in files:
    t = f.read_text(encoding="utf-8", errors="replace")
    for n in ident.findall(t):
        if n in need:
            where.setdefault(n, f.relative_to(ROOT).as_posix())
by = collections.defaultdict(list)
for n in sorted(need):
    by[where.get(n, "?")].append(n)
for k, v in sorted(by.items(), key=lambda x: -len(x[1])):
    print(f"{len(v):5d}  {k}   {' '.join(v[:6])}")
(ROOT / "port/build/3ds/unknown.txt").write_text("\n".join(by["?"]) + "\n")
