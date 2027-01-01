# BT3 3DS

**Unofficial** native port of *Dragon Ball Z: Budokai Tenkaichi 3* (PS2, USA) for the **New Nintendo 3DS**. The full documentation is
in [Spanish](README.md); this is a summary.

**3DS port made by [JuanitoBuu](https://github.com/juanitobuu).**

> **The game is not included.** You need the files of your own legally obtained copy. Read the [legal notice](NOTICE.md)
> (Spanish) before sharing anything.

| ![Fight in the city](docs/capturas/ciudad.png) | ![Fight on Namek](docs/capturas/namek.png) |
|---|---|
| ![Ki blasts at the tournament](docs/capturas/torneo.png) | ![Aura while charging ki](docs/capturas/aura.png) |

*The port's top screen at its real size (400 × 240), captured in the Citra emulator. The game's images belong to their owners.*

**Works:** menus, game modes, fights, music, voices, effects, saving, touch screen controls, 30 or 60 frames per second.
**Missing:** movies, glow/blur/haze, online play, mods. Old 3DS and 2DS are not supported.

**Performance**, measured on a New 3DS: 19.1 ms per game step on average over a session of 16.8 minutes (the limit is 33.4), so fights
run at their own speed. With 60 fps on, 59% of the steps got their in-between picture; otherwise it stays at 30 without slowing down.

**Play:** on a New 3DS / New 2DS with custom firmware, install `bt3.cia` and copy `SLUS_216.78`, `BIN` and `DATA` from your disc to
`sdmc:/3ds/bt3/disc/`.

**Build:** git, Python 3.10+ and devkitPro (`3ds-dev`). It downloads the original project at a pinned commit, adds this port and
writes to `salida/`:

```sh
python construir.py --tools <folder with makerom and bannertool>
```

**Legal:** the port's own code, © 2026-2027 [JuanitoBuu](https://github.com/juanitobuu), is [AGPL-3.0](LICENSE). The compiled program also contains code that comes from the decompilation of the
game. That code belongs to the game's rights holders and is not ours to license. This project is not affiliated with or
endorsed by any of them, and it is free of charge. Rights holders may open an issue to have something removed.
