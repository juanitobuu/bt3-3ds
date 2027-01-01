#!/usr/bin/env python3
"""Packs the linked program as an installable title: port/build/3ds/bt3.cia (for a console with custom firmware).

    python port/3ds/tools/cia.py [--tools <folder>] [--flat]

Needs makerom (3DSGuy/Project_CTR) and bannertool, found in the PATH or anywhere below --tools / the variable
N3DS_TOOLS. The animated banner is art/banner.cgfx and the icon art/icon.png (both made by banner.py); a sound of yours
may go in art/banner.wav (without it, silence). --flat packs a plain picture as the banner.
The package holds no data of the disc, but it does hold the game's code, compiled: see NOTICE.md before sharing it."""
import argparse, os, pathlib, shutil, struct, subprocess, sys, wave, zlib

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from build_game import BIN, EXT, OUT  # noqa: E402

VERSION = 3  # Of the title (1 to 63). Raise it whenever the icon or the name changes: the HOME menu keeps its copy of them while this stays the same
LETTERS = {"B": "11110 10001 10001 11110 10001 10001 11110", "T": "11111 00100 00100 00100 00100 00100 00100",
           "3": "11110 00001 00001 01110 00001 00001 11110"}


def tool(name, folder):
    found = shutil.which(name)
    if found is None and folder:
        found = next((str(p) for p in sorted(pathlib.Path(folder).rglob(name + EXT)) if p.is_file()), None)
    return found or sys.exit(f"{name} not found: put it in the PATH or give its folder with --tools")


def picture(path, w, h, scale, clear):
    """'BT3' in white on a blue disc."""
    text = [" ".join(LETTERS[c].split()[r] for c in "BT3").replace(" ", "0") for r in range(7)]
    x0, y0, rad = (w - len(text[0]) * scale) // 2, (h - 7 * scale) // 2, min(w, h) * 0.48
    rows = b""
    for y in range(h):
        rows += b"\0"
        for x in range(w):
            d = ((x - w / 2) ** 2 + (y - h / 2) ** 2) ** 0.5
            col, row = (x - x0) // scale, (y - y0) // scale
            if 0 <= row < 7 and 0 <= col < len(text[0]) and text[row][col] == "1":
                rows += b"\xff\xff\xff\xff"
            elif d < rad:
                rows += bytes((20, int(130 - 60 * d / rad), 170, 255))
            else:
                rows += b"\0\0\0\0" if clear else b"\x18\x20\x38\xff"
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def run(*cmd):
    r = subprocess.run([str(c) for c in cmd], cwd=ROOT, capture_output=True, text=True, errors="replace")
    if r.returncode:
        sys.exit(f"{pathlib.Path(cmd[0]).name}: {r.stdout}{r.stderr}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tools", default=os.environ.get("N3DS_TOOLS"))
    ap.add_argument("--flat", action="store_true", help="a still picture as the banner")
    a = ap.parse_args()
    makerom, bannertool = tool("makerom", a.tools), tool("bannertool", a.tools)
    rel = OUT.relative_to(ROOT).as_posix()  # (relative: these tools do not open non-ASCII paths)
    picture(OUT / "banner.png", 256, 128, 6, True)
    song = ROOT / "port/3ds/art/banner.wav"
    if song.is_file():  # (not part of the repository)
        shutil.copyfile(song, OUT / "banner.wav")
        with wave.open(str(song)) as w:
            if w.getnchannels() != 2 or w.getnframes() > 3 * w.getframerate():
                sys.exit("art/banner.wav: the HOME menu takes stereo of at most three seconds")
    else:  # the banner needs a sound: half a second of silence
        with wave.open(str(OUT / "banner.wav"), "wb") as w:
            w.setnchannels(2)
            w.setsampwidth(2)
            w.setframerate(22050)
            w.writeframes(bytes(4 * 11025))
    run(bannertool, "makecwav", "-i", f"{rel}/banner.wav", "-o", f"{rel}/banner.cwav", "-l", "false")
    run(bannertool, "makesmdh", "-s", "BT3 3DS", "-l", "BT3 3DS - port no oficial", "-p", "homebrew", "-i", "port/3ds/art/icon.png", "-o", f"{rel}/bt3.smdh")
    run(bannertool, "makebanner", "-i", f"{rel}/banner.png", "-ca", f"{rel}/banner.cwav", "-o", f"{rel}/flat.bnr")
    if a.flat:
        shutil.copyfile(OUT / "flat.bnr", OUT / "bt3.bnr")
    else:
        run(bannertool, "makebanner", "-ci", "port/3ds/art/banner.cgfx", "-ca", f"{rel}/banner.cwav", "-o", f"{rel}/bt3.bnr")
    run(BIN / f"arm-none-eabi-strip{EXT}", f"{rel}/bt3.elf", "-o", f"{rel}/bt3.stripped.elf")
    run(makerom, "-f", "cia", "-target", "t", "-exefslogo", f"-DVERSION={VERSION}", "-rsf", "port/3ds/cia/bt3.rsf", "-elf", f"{rel}/bt3.stripped.elf",
        "-icon", f"{rel}/bt3.smdh", "-banner", f"{rel}/bt3.bnr", "-o", f"{rel}/bt3.cia")
    print("bt3.cia:", (OUT / "bt3.cia").stat().st_size)


if __name__ == "__main__":
    main()
