# Aviso legal y créditos

**Autor del port para Nintendo 3DS:** [JuanitoBuu](https://github.com/juanitobuu).

**Proyecto no oficial**, hecho por aficionados para estudio, conservación e interoperabilidad. No tiene relación con Bandai Namco,
Spike, Shueisha, Toei Animation, Sony ni Nintendo, ni cuenta con su aprobación. *Dragon Ball* y los demás nombres son de sus
dueños y aquí solo se usan para decir con qué juego funciona. Es gratis: sin ventas, anuncios ni donaciones.

## Qué contiene el repositorio y qué no

| | |
|---|---|
| Código propio (`port/3ds/`, `construir.py`) | Sí. Licencia AGPL-3.0 |
| Banner, icono y pantalla inferior | Sí. Hechos para este proyecto, sin imágenes del juego |
| Cuatro capturas del port en marcha (`docs/capturas/`) | Sí, solo para mostrar cómo se ve. Lo que aparece en ellas es de los titulares del juego: **la licencia del repositorio no las cubre** |
| Código del juego | **No.** `construir.py` lo descarga del proyecto del que parte este port |
| Datos del disco (modelos, texturas, voces, música, vídeos) | **No**, ni se explica cómo conseguirlos |
| Herramientas, claves o archivos de Nintendo | **No** |

## Sobre el programa ya compilado (`.cia` y `.3dsx`)

Está en la sección *Releases*, no entre los archivos. **No lleva datos del disco y no funciona sin ellos**: cada persona usa los de
su propia copia legal del juego.

**Sí lleva, compilado, código que viene de la descompilación del juego.** Como advierte el
[port de PC](https://github.com/z3xox/Tenkaichi3Decomp) del que procede, ese código es de los titulares del juego y nadie de estos
proyectos puede licenciarlo. La AGPL cubre la parte propia, no esa. Quien comparta el programa debe saberlo; la opción más
prudente es que cada uno lo compile con `construir.py`.

Si eres titular de derechos y quieres que se retire algo, abre una incidencia en el repositorio y se retirará.

## Licencias

El código propio, © 2026-2027 JuanitoBuu, deriva de la capa `port/` de los proyectos de abajo y se publica con la misma licencia, la
[GNU Affero General Public License, versión 3](LICENSE) (AGPL-3.0-only). Las partes de aquella capa que se publicaron antes con
licencia MIT conservan su aviso: [LICENSE-MIT](LICENSE-MIT).

El código fuente de cada versión publicada es el de su etiqueta en este repositorio, más el del proyecto original en el commit que
fija `construir.py` (`366b4600a2f6a38bf6bb7d6765b248f988717029`).

| Proyecto | Para qué | Licencia |
|---|---|---|
| [Tenkaichi3DecompAndroid](https://github.com/dfdx047/Tenkaichi3DecompAndroid), de dfdx047 y colaboradores | Base de este port | AGPL-3.0 (su capa `port/`) |
| [Tenkaichi3Decomp](https://github.com/z3xox/Tenkaichi3Decomp), de z3xox y colaboradores | Port de PC del que parte el anterior | AGPL-3.0; antes, MIT (su capa `port/`) |
| BT3-Decompiled y quienes trabajaron en él | La descompilación | Ver arriba: el código es de los titulares del juego |
| [OpenDSP](https://github.com/Cellenseres/OpenDSP), de Cellenseres | Programa del chip de sonido; va incluido | BSD-2-Clause, en [`port/3ds/extern/opendsp`](port/3ds/extern/opendsp) |
| [minimp3](https://github.com/lieff/minimp3), de lieff | Va dentro de OpenDSP | CC0, en la misma carpeta |
| [libctru](https://github.com/devkitPro/libctru) y [citro3d](https://github.com/devkitPro/citro3d), de devkitPro y fincs | Bibliotecas de la 3DS; van en el programa | zlib |
| newlib | Biblioteca de C; va en el programa | Varias de tipo BSD |

No se copió código de estos, pero ayudaron: [CitroGX](https://github.com/EstebanPdN/CitroGX) (costes medidos del chip gráfico),
[twilight-princess-3d](https://github.com/EstebanPdN/twilight-princess-3d) (la idea de la imagen intermedia),
[SPICA](https://github.com/gdkchan/SPICA) y [pycgfx](https://github.com/skyfloogle/pycgfx) (el formato del banner) y
[3dbrew](https://www.3dbrew.org). Se compila con [devkitPro](https://devkitpro.org),
[makerom](https://github.com/3DSGuy/Project_CTR) y bannertool.
