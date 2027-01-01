#!/usr/bin/env python3
"""Links the 3DS program: the game's objects (build_game.py), its data tables (blank: their values are read from the
user's disc at start), the parts of the PC port that work here as they are, and port/3ds/src.

What is still missing gets a stub, of one of two kinds (port/build/3ds/stubs.txt):
  quiet   a feature this port leaves out (online, mods, Tag Team, translations...): returns 0
  fatal   something the game needs: names itself on the screen and stops
-> port/build/3ds/bt3.3dsx"""
import concurrent.futures, os, pathlib, re, struct, sys, zlib
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from build_game import ROOT, OUT, OBJ, DKP, EXT, CC, ARCH, ABI, SIZE, run, response_file

PORT = OUT / "obj_port"
CTR = [f"-I{(DKP / 'libctru/include').as_posix()}", "-D__3DS__", "-Iport/build/3ds"]
BASE = [CC, "-O2", "-w", "-c", "-fno-strict-aliasing", "-ffunction-sections"] + ARCH + ABI
GAME = ["-std=gnu99", "-Wno-incompatible-pointer-types", "-Wno-int-conversion", "-ffp-contract=off", "-fms-extensions", "-include", "port/3ds/include/n3ds_game.h", "-Iinclude", "-Iport/include", "-Iport/src"]
LIBM = ["-include", "math.h", "-include", "stdlib.h", "-include", "port/include/port_libm.h"]
# The PC port's files used unchanged.
SHARED = ["plat_sys", "plat_sndstate", "plat_file", "plat_stub", "headless", "plat_game", "plat_settings", "plat_extras", "plat_stages",
          "plat_songs", "plat_mc", "plat_movie", "plat_mpeg2", "gs_marker", "mathf_pc", "gs/gs_sony",
          "tagteam_trace"]  # (with no Tag Team, but not always 0, is its answer; others like it: port/3ds/src/neutral.c)
VARIABLE = re.compile(r"^(g[A-Z]|gs[A-Z]|D_)")
FATAL = re.compile(r"^(func_|sce|ADX|htCi|mfCi|dvCi)")


def build(job):
    src, flags, name = job
    o = PORT / name
    r = run(BASE + flags + [str(src), "-o", str(o)])
    if r.returncode:
        print("FAILED", src.name, "\n".join([l[-200:] for l in r.stderr.splitlines() if "rror" in l][:5]))
        return None
    return str(o)


def tables():
    """The data tables' sources, each with a label at its first byte, and the list of what to copy into them."""
    where, checksum = {}, None
    for l in (ROOT / "port/data/index.txt").read_text().splitlines():
        p = l.split()
        if len(p) == 3 and not l.startswith("#"):
            where[p[0]] = (int(p[1]), int(p[2], 16))
        elif len(p) == 2 and p[0] == "checksum":
            checksum = int(p[1], 16)
    jobs, rows = [], []
    for n, f in enumerate(sorted((ROOT / "port/data").glob("*.s"))):
        text = re.sub(r"\b_ctype_\b", "Game_ctype_", f.read_text())  # also a table of the 3DS's C library
        text = re.sub(r"(\.section [^\n]*\n)", rf"\1.p2align 4\n.globl Tbl_{n}\nTbl_{n}:\n", text, count=1)
        (PORT / f.name).write_text(text)
        jobs.append((PORT / f.name, [], "data_" + f.stem + ".o"))
    names = {f.stem: n for n, f in enumerate(sorted((ROOT / "port/data").glob("*.s")))}
    for name in sorted(where):  # in this order: the checksum runs over the bytes as they are copied (make_dat.py)
        source, start = where[name]
        off = 0
        for l in (ROOT / "port/data" / (name + ".s")).read_text().splitlines():
            p = l.split()
            if not p or p[0].startswith("#"):
                continue
            if p[0] == ".space":
                rows.append(f"    {{Tbl_{names[name]} + {off}, {source}, {start + off:#x}, {p[1]}}},")
                off += int(p[1])
            elif p[0] == ".zero":
                off += int(p[1])
            elif p[0] == ".long":
                off += 4
    c = OUT / "tables.c"
    c.write_text('#include "n3ds.h"\n' + "".join(f"extern uint8_t Tbl_{n}[];\n" for n in names.values()) +
                 "const TableRun gTableRuns[] = {\n" + "\n".join(rows) + f"\n}};\nconst uint32_t gTableRunCount = {len(rows)};\n"
                 f"const uint64_t gTableChecksum = {checksum:#x}ull;\n")
    return jobs + [(c, ["-std=gnu11", "-Iport/3ds/src"] + CTR, "tables.o")]


def shaders():
    """port/3ds/shaders compiled by picasso into one block, all of which the chip keeps loaded; the order is video.c's list of
    programs (a program that differs only in its vertices' layout uses another's)."""
    names = ("gs", "skin", "toon", "shine", "skincol", "stage", "shadow", "fighter", "kskin", "ktoon", "kshine", "kfighter")
    programs = names[:8] + ("stage",) + names[8:]
    for n in names:                 # (in one block, every procedure needs a name of its own)
        s = (ROOT / f"port/3ds/shaders/{n}.v.pica").read_text(encoding="utf-8")
        (OUT / f"{n}.v.pica").write_text(s.replace(".proc main", f".entry {n}_main\n.proc {n}_main"), encoding="utf-8")
    r = run([str(DKP / f"tools/bin/picasso{EXT}"), "-o", "port/build/3ds/shaders.shbin"] + [f"port/build/3ds/{n}.v.pica" for n in names])
    if r.returncode:
        sys.exit(r.stdout + r.stderr)
    b = (OUT / "shaders.shbin").read_bytes()
    (OUT / "shaders.h").write_text("#include <stdint.h>\nextern const uint32_t Shaders[], Shaders_size;\n#define SHADER_OF {" + ", ".join(str(names.index(n)) for n in programs) + "}\n")
    (OUT / "shaders.c").write_text(f'#include "shaders.h"\nconst uint32_t Shaders_size = {len(b)}, Shaders[] = {{' + ",".join(hex(int.from_bytes(b[i:i + 4], "little")) for i in range(0, len(b), 4)) + "};\n")
    return [(OUT / "shaders.c", ["-Iport/build/3ds"], "shaders.o")]


def link(objs):
    return run([CC, "-specs=3dsx.specs"] + ARCH + [response_file("link.rsp", objs), "-Wl,--defsym=D_3BE71C=0x3BE71C",
               "-Wl,--wrap=Progress_Main", "-Wl,--wrap=exit", "-Wl,--wrap=Demo_SetupBattle", "-Wl,--wrap=Heap_Alloc", "-Wl,--wrap=ADXF_ReadNw", "-Wl,--wrap=ADXF_GetStat", "-Wl,--wrap=ADXF_Stop", "-Wl,--wrap=ADXF_Close", "-Wl,--wrap=ADXM_ExecMain", "-Wl,--wrap=EftObj_Create", "-Wl,--wrap=GPUCMD_Add", "-Wl,--wrap=C3D_UpdateUniforms",
               "-Wl,--wrap=linearAlloc", "-Wl,--wrap=linearMemAlign", "-Wl,--wrap=linearFree", "-Wl,--wrap=linearSpaceFree", "-Wl,-Map,port/build/3ds/bt3.map",
               f"-L{(DKP / 'libctru/lib').as_posix()}", "-lcitro3d", "-lctru", "-lm", "-o", "port/build/3ds/bt3.elf"])


def picture(path):
    """A PNG of 24 bits as the bottom screen keeps it: 16 bits, columns from the foot up; the lost bits as a fine pattern."""
    b, at, data = path.read_bytes(), 8, b""
    while at < len(b):
        n, kind = struct.unpack(">I4s", b[at:at + 8])
        if kind == b"IHDR":
            w, h, bits, color, _, _, lace = struct.unpack(">IIBBBBB", b[at + 8:at + 21])
            if (w, h, bits, color, lace) != (320, 240, 8, 2, 0):
                raise SystemExit(f"{path}: not a 320 x 240 picture of 24 bits")
        elif kind == b"IDAT":
            data += b[at + 8:at + 8 + n]
        at += n + 12
    raw, rows, old = zlib.decompress(data), [], bytearray(960)
    for y in range(240):
        f, line = raw[y * 961], bytearray(raw[y * 961 + 1:y * 961 + 961])
        for i in range(960):
            a, u, c = line[i - 3] if i > 2 else 0, old[i], old[i - 3] if i > 2 else 0
            p = a + u - c
            q = a if abs(p - a) <= abs(p - u) and abs(p - a) <= abs(p - c) else u if abs(p - u) <= abs(p - c) else c
            line[i] = (line[i] + (0, a, u, (a + u) // 2, q)[f]) & 255
        rows.append(line)
        old = line
    out, grid = bytearray(), (0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5)
    for x in range(320):
        for y in range(239, -1, -1):
            d = grid[(y & 3) * 4 + (x & 3)]
            red, green, blue = rows[y][x * 3:x * 3 + 3]
            out += struct.pack("<H", min(255, red + d // 2) >> 3 << 11 | min(255, green + d // 4) >> 2 << 5 | min(255, blue + d // 2) >> 3)
    return bytes(out)


def pictures():
    """The bottom screen's pages (port/3ds/art), for panel.c, and the sound chip's program, for sound.c."""
    names, asm = [], ".section .rodata\n"
    for f in sorted((ROOT / "port/3ds/art").glob("*.png")):
        if f.stem == "icon":  # (the HOME menu's: cia.py)
            continue
        (OUT / f"{f.stem}.565").write_bytes(picture(f))
        names.append(f"kPanel_{f.stem}")
        asm += f'.balign 4\n.globl kPanel_{f.stem}\nkPanel_{f.stem}:\n.incbin "port/build/3ds/{f.stem}.565"\n'
    asm += '.balign 16\n.globl kOpenDsp, kOpenDspEnd\nkOpenDsp:\n.incbin "port/3ds/extern/opendsp/opendsp.cdc"\nkOpenDspEnd:\n'
    (OUT / "panel.h").write_text("".join(f"extern const unsigned char {n}[];\n" for n in names))
    (OUT / "panel.s").write_text(asm)
    return [(OUT / "panel.s", [], "panel_art.o")]


FLAGS = """static inline __attribute__((always_inline)) void setFlags(const uint32_t r[4], int m) {
    uint32_t n = 0, z = 0; /* bit 31: a negative one, a zero */
#define ONE(i) if (HAS(m, i)) { uint32_t v = r[i] << 1; n |= r[i]; z |= (v - 1) & ~v; }
    ONE(0) ONE(1) ONE(2) ONE(3)
#undef ONE
    n = (n >> 31) << 1 | z >> 31;
    gRefVu0.status = (gRefVu0.status & 0xFC0) | n | (n << 6);
}
"""


def main():
    PORT.mkdir(parents=True, exist_ok=True)
    for old in PORT.glob("*.o"):
        old.unlink()
    jobs = tables() + shaders() + pictures()
    for f in ("vu0_a", "vu0_b"):  # the vector library on the hardware float unit
        src = ROOT / f"src/port/{f}.c"
        if f == "vu0_a":  # the VU0's sign and zero flags, worked out after every instruction: the same without a loop
            text, n = re.subn(r"static void setFlags\(.*?\n}\n", FLAGS.replace("\\", "\\\\"), src.read_text(encoding="utf-8"), count=1, flags=re.S)
            if n != 1:
                raise SystemExit("src/port/vu0_a.c: setFlags is not where link.py expects it")
            src = PORT / "vu0_a_3ds.c"
            src.write_text(text, encoding="utf-8")
        jobs.append((src, GAME + ["-include", "port/src/vu0_names.h", "-include", "port/3ds/src/vu0_slow.h", "-iquote", "src/port",
                     "-iquote", "port/3ds/include/vu0"] + (["-DREF_VU0_EXTERN_ARITH", "-DSF_FAST_CALLS", "-O3"] if f == "vu0_a" else ["-DVFP_IN_PLACE"]), f + ".o"))
    jobs += [(ROOT / f"port/src/{f}.c", GAME + LIBM, "pc_" + pathlib.Path(f).name + ".o") for f in SHARED]
    # (the registers are an array, as on Android: that branch of the file is the one to take)
    jobs.append((ROOT / "port/src/plat_gs.c", GAME + ["-D__ANDROID__"], "pc_plat_gs.o"))
    jobs += [(f, ["-std=gnu11", "-include", "port/3ds/include/n3ds_game.h", "-Iinclude"] + CTR + (["-O3"] if f.stem in ("gslist", "video") else []), "n3ds_" + f.stem + ".o") for f in sorted((ROOT / "port/3ds/src").glob("*.c"))]
    with concurrent.futures.ThreadPoolExecutor(max(1, (os.cpu_count() or 2) - 1)) as ex:
        built = list(ex.map(build, jobs))
    if None in built:
        sys.exit(1)
    objs = [str(o) for o in sorted(OBJ.glob("*.o"))] + built
    r = link(objs)
    need = sorted(set(re.findall(r"undefined reference to [`'](\w+)'", r.stderr)))
    data = [s for s in need if VARIABLE.match(s)]
    fatal = [s for s in need if s not in data and FATAL.match(s)]
    quiet = [s for s in need if s not in data and s not in fatal]
    (OUT / "stubs.txt").write_text("".join(f"{k}\t{s}\n" for k, v in (("data", data), ("fatal", fatal), ("quiet", quiet)) for s in v))
    # assembly: a quiet stub clears the integer and the float result, whichever the caller reads
    s = OUT / "stubs.s"
    s.write_text(".syntax unified\n.arm\n.fpu vfpv2\n.text\n" +
                 "".join(f".globl {n}\n.type {n}, %function\n{n}:\n" for n in quiet) +
                 "    mov r0, #0\n    mov r1, #0\n    vmov s0, r0\n    bx lr\n" +
                 "".join(f".globl {n}\n.type {n}, %function\n{n}:\n    ldr r0, =Name_{n}\n    b Missing\n    .ltorg\n" for n in fatal) +
                 ".section .rodata\n" + "".join(f'Name_{n}: .asciz "{n}"\n' for n in fatal) +
                 ".bss\n.balign 16\n" + "".join(f".globl {n}\n{n}: .space 1024\n" for n in data))
    o = build((s, [], "stubs.o"))
    r = link(objs + [o]) if o else r
    errs = [l[-200:] for l in r.stderr.splitlines() if "multiple definition" in l or "undefined" in l or "rror" in l]
    print(f"stubs: {len(quiet)} quiet, {len(fatal)} fatal, {len(data)} variables; link {'OK' if r.returncode == 0 else 'FAILED'}")
    print("\n".join(errs[:15]))
    if r.returncode:
        sys.exit(1)
    print(run([SIZE, "port/build/3ds/bt3.elf"]).stdout)
    r = run([str(DKP / f"tools/bin/3dsxtool{EXT}"), "port/build/3ds/bt3.elf", "port/build/3ds/bt3.3dsx"])
    print(r.stdout + r.stderr, "bt3.3dsx:", (OUT / "bt3.3dsx").stat().st_size if r.returncode == 0 else "FAILED")


if __name__ == "__main__":
    main()
