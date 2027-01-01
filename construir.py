#!/usr/bin/env python3
"""Compila el port para Nintendo 3DS con un solo comando.

    python construir.py [--tools <carpeta con makerom y bannertool>] [--limpio]

1. Descarga de su repositorio el proyecto original (Tenkaichi3DecompAndroid), en la versión exacta para la que está hecho
   este port y solo las carpetas que hacen falta, a trabajo/.
2. Le añade port/3ds, que es lo que contiene este repositorio. Los archivos del original no se modifican.
3. Compila y deja el resultado en salida/: bt3.3dsx y, si encuentra makerom y bannertool, bt3.cia.

Requiere git, Python 3.10+ y devkitPro con el grupo 3ds-dev. No necesita el disco del juego."""
import argparse
import filecmp
import os
import pathlib
import shutil
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
WORK, RESULT = HERE / "trabajo", HERE / "salida"
SOURCE = "https://github.com/dfdx047/Tenkaichi3DecompAndroid"
COMMIT = "366b4600a2f6a38bf6bb7d6765b248f988717029"
FOLDERS = ["src", "include", "port/include", "port/src", "port/data", "port/tools"]


def run(*cmd, cwd=WORK):
    if subprocess.run([str(c) for c in cmd], cwd=cwd, env={**os.environ, "PYTHONUTF8": "1"}).returncode:
        sys.exit("Falló: " + " ".join(map(str, cmd)))


def original():
    """The original project at COMMIT, in trabajo/."""
    if not (WORK / ".git").exists():
        WORK.mkdir(exist_ok=True)
        run("git", "init", "-q")
        run("git", "config", "core.autocrlf", "false")
        run("git", "config", "core.longpaths", "true")
        run("git", "remote", "add", "origin", SOURCE)
        run("git", "sparse-checkout", "set", *FOLDERS)
    here = subprocess.run(["git", "rev-parse", "-q", "--verify", "HEAD"], cwd=WORK, capture_output=True, text=True).stdout.strip()
    if here != COMMIT:
        print("Descargando el proyecto original...", flush=True)
        run("git", "fetch", "-q", "--depth", "1", "--filter=blob:none", "origin", COMMIT)
        run("git", "checkout", "-q", "--detach", COMMIT)


def overlay():
    """port/3ds as it is here; what did not change keeps its date, so that only what is new is compiled again."""
    source, target = HERE / "port/3ds", WORK / "port/3ds"
    wanted = {p.relative_to(source) for p in source.rglob("*") if p.is_file() and "__pycache__" not in p.parts}
    for p in wanted:
        if not (target / p).is_file() or not filecmp.cmp(source / p, target / p, shallow=False):
            (target / p).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source / p, target / p)
    for p in [p for p in target.rglob("*") if p.is_file() and "__pycache__" not in p.parts]:
        if p.relative_to(target) not in wanted:
            p.unlink()


def main():
    ap = argparse.ArgumentParser(description="Compila el port para Nintendo 3DS.")
    ap.add_argument("--tools", default=os.environ.get("N3DS_TOOLS"), help="carpeta donde están makerom y bannertool")
    ap.add_argument("--limpio", action="store_true", help="compila todo otra vez")
    a = ap.parse_args()
    kit = pathlib.Path(os.environ.get("DKP_ROOT", "C:/devkitPro" if os.name == "nt" else "/opt/devkitpro"))
    if not (kit / "devkitARM/bin").is_dir():
        sys.exit(f"No está devkitPro en {kit}. Instálalo (https://devkitpro.org) o indica su carpeta en DKP_ROOT.")
    original()
    overlay()
    out = WORK / "port/build/3ds"
    if a.limpio and out.exists():
        shutil.rmtree(out)
    for old in (out / "bt3.3dsx", out / "bt3.cia"):
        old.unlink(missing_ok=True)
    print("Compilando el juego...", flush=True)
    run(sys.executable, "port/3ds/tools/build_game.py")
    run(sys.executable, "port/3ds/tools/link.py")
    have = lambda name: shutil.which(name) or (a.tools and any(pathlib.Path(a.tools).rglob(name + (".exe" if os.name == "nt" else ""))))
    if have("makerom") and have("bannertool"):
        run(sys.executable, "port/3ds/tools/cia.py", *(["--tools", pathlib.Path(a.tools).resolve()] if a.tools else []))
    else:
        print("Sin makerom y bannertool (--tools) no se hace el .cia; el .3dsx sí.")
    RESULT.mkdir(exist_ok=True)
    for name in ("bt3.3dsx", "bt3.cia"):
        (RESULT / name).unlink(missing_ok=True)
        if (out / name).exists():
            shutil.copyfile(out / name, RESULT / name)
            print("->", (RESULT / name).relative_to(HERE).as_posix())


if __name__ == "__main__":
    main()
