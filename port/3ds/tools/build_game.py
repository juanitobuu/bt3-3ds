#!/usr/bin/env python3
"""Compiles the game sources for the Nintendo 3DS (ARM11, devkitARM) and reports what a link still needs.

    python port/3ds/tools/build_game.py [-v]      -> port/build/3ds/obj, port/build/3ds/report.txt

The 3DS is a 32-bit little-endian machine, so the game's 4-byte pointers are ordinary pointers here: none of the
64-bit steps (ptr32.py, irfix.py) are needed. Float arithmetic uses the hardware unit (VFP11), not the software
model of the PC build: results differ from a PS2 in the last bits, so replays and PC cross-play are out of scope.
"""
import collections, concurrent.futures, os, pathlib, re, subprocess, sys, time

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "port/tools"))
import argorder, eeconst, portsrc  # noqa: E402

DKP = pathlib.Path(os.environ.get("DKP_ROOT", "C:/devkitPro" if os.name == "nt" else "/opt/devkitpro"))
BIN = DKP / "devkitARM/bin"
EXT = ".exe" if os.name == "nt" else ""
CC, NM, SIZE = (str(BIN / f"arm-none-eabi-{t}{EXT}") for t in ("gcc", "nm", "size"))
OUT = ROOT / "port/build/3ds"
OBJ = OUT / "obj"

ARCH = ["-march=armv6k", "-mtune=mpcore", "-mfloat-abi=hard", "-mtp=soft"]
# -fsigned-char, -fno-short-enums: the PS2 compiler's choices; the ARM bare-metal defaults are the opposite and
# would change the layout and the meaning of the game's structures.
ABI = ["-fsigned-char", "-fno-short-enums"]
GAME = [CC, "-std=gnu99", "-fgnu89-inline", "-O2", "-fno-strict-aliasing", "-ffp-contract=off", "-fcommon", "-w", "-fno-builtin", "-fno-delete-null-pointer-checks",
        "-fms-extensions", "-fpermissive", "-ffunction-sections", "-D__3DS__", "-Dmain=Game_EntryMain", "-D_ctype_=Game_ctype_"] + ARCH + ABI + \
       ["-D__ANDROID__",  # the game's own code asks for this in one sense only: the PS2's buffer sizes, not the PC's
        "-include", "port/3ds/include/n3ds_game.h", "-include", "port_libm.h", "-Iinclude", "-Iport/include", "-include", "port_compat.h"]


# any header newer than an object rebuilds it (coarse, but cheap and safe)
NEWEST_HEADER = max(p.stat().st_mtime for d in ("include", "port/include", "src", "port/3ds/include") for p in (ROOT / d).rglob("*")
                    if p.suffix in (".h", ".inc"))
# ... and so does a change of the flags (kept in obj/flags.txt); a change of this script rebuilds only the sources in ADAPTED
FLAGS = OBJ / "flags.txt"
STAMP = "\n".join(GAME + ["argorder 1"])  # raise the number when argorder.py or registers() changes
if FLAGS.exists() and FLAGS.read_text(encoding="utf-8") == STAMP:
    NEWEST_HEADER = max(NEWEST_HEADER, FLAGS.stat().st_mtime)
else:
    NEWEST_HEADER = float("inf")


# Declarations two sources use before they make them (other compilers let it pass); put in front of their text.
PRELUDE = {
    "src/battle/tag_lobby.c": "extern void TagNet_TestCheck(int, int);\n",
    "src/menu/port_zw.c": "struct PortWarrior; static int Pk_CosOf();\n",
}


# The sources adapt() names: rebuilt whenever this script changes.
ADAPTED = {"src/sys/heap.c", "src/sys/dma.c", "src/battle/btl_pool.c", "src/menu/menu_a.c"} | set(PRELUDE)

# The PS2's hardware registers, written by address: plain memory here (port/3ds/src/memory.c).
HW = re.compile(r"(\*\s*\)\s*\(?\s*)0x(1000|1200)([0-9A-Fa-f]{4})\b")


def registers(text):
    """(volatile u32 *)0x10009020 -> (volatile u32 *)((unsigned)gPortHwRegs + 0x9020)"""
    text, n = HW.subn(lambda m: f"{m.group(1)}((unsigned)gPort{'Hw' if m.group(2) == '1000' else 'Gs'}Regs + 0x{m.group(3)})", text)
    return "extern unsigned char gPortHwRegs[], gPortGsRegs[];\n" + text if n else text


def adapt(rel, text):
    """What the 3DS needs different in one source's preprocessed text; the game's files stay as they are."""
    if rel == "src/sys/heap.c":  # the PS2's 27 MB and 8 more: the PC port's object tables are larger
        text, n = re.subn(r"\b0x1EFB000\b", "(0x1EFB000 + 0x800000)", text)
        if n != 1:
            raise SystemExit("src/sys/heap.c: the heap's size is not where build_game.py expects it")
    if rel == "src/sys/dma.c":  # display lists: the PS2's 1 MB and a half more, not the PC's 16 (Dma_CheckRoom watches it)
        text, n = re.subn(r"\b0x1000000\b", "0x180000", text)
        if n < 4:
            raise SystemExit("src/sys/dma.c: DMA_BUF_SIZE is not where build_game.py expects it")
    if rel == "src/menu/menu_a.c":  # the main menu without the PC port's own entries (online, Z Warriors)
        text, n = re.subn(r"gMainMenu->items\[gMainMenu->itemCount\+\+\] = 1[13];", ";", text)
        if n != 2:
            raise SystemExit("src/menu/menu_a.c: the added menu entries are not where build_game.py expects them")
    if rel == "src/battle/btl_pool.c":  # effects: the C library's memory (port/3ds/src/memory.c)
        text = text.replace("Port_GameBigAlloc", "Port_PoolAlloc").replace("Port_GameBigFree", "Port_PoolFree")
    return registers(text)


def run(cmd):
    return subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, encoding="utf-8", errors="replace")


def compile_game(f):
    rel = f.relative_to(ROOT).as_posix()
    base = OBJ / rel.replace("/", "_")[:-2]
    src, _, missing = portsrc.prepare(f)
    o = pathlib.Path(f"{base}.o")
    newest = max(f.stat().st_mtime, NEWEST_HEADER, pathlib.Path(__file__).stat().st_mtime if rel in ADAPTED else 0)
    if o.exists() and o.stat().st_mtime > newest:
        return rel, str(o), "", missing
    r = run(GAME + [f"-I{f.parent}", "-E", str(src)])
    if r.returncode:
        return rel, None, r.stderr, missing
    i = pathlib.Path(f"{base}.i")
    i.write_text(PRELUDE.get(rel, "") + argorder.transform(eeconst.transform(adapt(rel, r.stdout)))[0], encoding="utf-8")
    flags = [a for a in GAME]
    for h in ("port/3ds/include/n3ds_game.h", "port_libm.h", "port_compat.h"):  # already in the preprocessed text
        k = flags.index(h)
        del flags[k - 1:k + 1]
    r = run(flags + ["-c", "-fpreprocessed", str(i), "-o", f"{base}.o"])
    if r.returncode == 0:
        i.unlink()
    return rel, f"{base}.o" if r.returncode == 0 else None, r.stderr, missing


def response_file(name, objs):
    """@file for the binutils, with paths relative to ROOT: they cannot open non-ASCII paths listed in one."""
    p = OUT / name
    p.write_text("\n".join(pathlib.Path(o).relative_to(ROOT).as_posix() for o in objs))
    return "@" + p.relative_to(ROOT).as_posix()


def symbols(objs):
    defined, undef = set(), collections.Counter()
    for l in run([NM, "-A", response_file("nm.rsp", objs)]).stdout.splitlines():
        m = re.search(r"\s([A-Za-z])\s(\S+)$", l)
        if m and m.group(1) == "U":
            undef[m.group(2)] += 1
        elif m and m.group(1) not in "tdbr":
            defined.add(m.group(2))
    return defined, undef


def main():
    t = time.time()
    OBJ.mkdir(parents=True, exist_ok=True)
    fs = [f for f in portsrc.sources() if f.relative_to(ROOT).as_posix() not in portsrc.REPLACED]
    with concurrent.futures.ProcessPoolExecutor(max(1, (os.cpu_count() or 2) - 1)) as ex:
        res = list(ex.map(compile_game, fs))
    if NEWEST_HEADER == float("inf"):  # everything was just built with these flags
        FLAGS.write_text(STAMP, encoding="utf-8")
        old = min((pathlib.Path(o).stat().st_mtime for _, o, _, _ in res if o), default=0)
        os.utime(FLAGS, (old - 1, old - 1))
    bad = [(n, e) for n, o, e, _ in res if o is None]
    objs = [o for _, o, _, _ in res if o]
    lines = [f"{len(objs)} of {len(fs)} game sources compile for ARM11 ({time.time() - t:.0f} s)"]
    for n, e in bad:
        lines.append(f"FAILED {n}: " + next((l for l in e.splitlines() if "error" in l.lower()), e.strip()[:200])[-220:])
    for n, _, _, m in res:
        if m:
            lines.append(f"no C for: {n} {' '.join(m)}")
    if objs:
        tot = [0, 0, 0]
        for l in run([SIZE, response_file("size.rsp", objs)]).stdout.splitlines()[1:]:
            for k, v in enumerate(l.split()[:3]):
                tot[k] += int(v)
        lines.append("text %.2f MB, data %.2f MB, bss %.2f MB (common symbols not included)" % tuple(v / 1048576 for v in tot))
        defined, undef = symbols(objs)
        need = sorted(s for s in undef if s not in defined)
        lines.append(f"{len(need)} symbols still needed")
        (OUT / "undefined.txt").write_text("\n".join(need) + "\n")
    (OUT / "report.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("\n".join(lines if "-v" in sys.argv else lines[:60]))


if __name__ == "__main__":
    main()
