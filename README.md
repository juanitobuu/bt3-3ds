# BT3 3DS

Port **no oficial** de *Dragon Ball Z: Budokai Tenkaichi 3* (PS2, versión USA) para **New Nintendo 3DS**. Es un programa nativo,
no un emulador: el código del juego se compila para el procesador de la consola, y la imagen y el sonido de la PS2 se han
reescrito para sus chips.

**Port para 3DS hecho por [JuanitoBuu](https://github.com/juanitobuu).** · *[English summary](README.en.md)*

> **No incluye el juego.** Necesitas los archivos de tu propia copia legal. Lee el [aviso legal](NOTICE.md) antes de
> compartir nada.

| ![Combate en la ciudad](docs/capturas/ciudad.png) | ![Combate en Namek](docs/capturas/namek.png) |
|---|---|
| ![Ráfaga de ki en el torneo](docs/capturas/torneo.png) | ![Aura al cargar ki](docs/capturas/aura.png) |

*La pantalla superior del port, a su tamaño real (400 × 240), capturada en el emulador Citra. Las imágenes del juego son de sus
dueños: ver el [aviso legal](NOTICE.md).*

| Combate | Menús |
|---|---|
| ![Pantalla inferior en combate](port/3ds/art/fight.png) | ![Pantalla inferior en los menús](port/3ds/art/menu.png) |

*La pantalla inferior, con los controles.*

## Estado

Se puede jugar: menús, combates, sonido y partidas guardadas.

| | |
|---|---|
| ✅ Menús, modos de juego y combates | ✅ Guardar y cargar en la tarjeta SD |
| ✅ Música, voces y efectos | ✅ Controles en botones y pantalla táctil |
| ✅ 30 o 60 imágenes por segundo, a elegir | ✅ Banner animado en el menú HOME |
| ❌ Vídeos (`.PSS`) | ❌ Resplandor, desenfoque y neblina |
| ❌ Juego en línea, mods y editores de los ports de PC y Android | ❌ Old 3DS y 2DS: no alcanzan |

## Rendimiento

Medido en una New 3DS, no en un emulador:

- El combate va **a su velocidad**: 19,1 ms de media por paso en una partida de 16,8 minutos; el límite es 33,4 ms.
- Con **60 imágenes** activadas, 1.241 de 2.100 pasos tuvieron su imagen intermedia (un 59 %). Si una escena no da para más, sigue a 30
  sin que el combate vaya más lento.
- Los menús van a 60.
- Los efectos más cargados pueden bajar a 30, y puede haber alguna pausa suelta.

Las mediciones, las optimizaciones y lo que falta por medir: [docs/RENDIMIENTO.md](docs/RENDIMIENTO.md).

## Instalar y jugar

Necesitas una **New 3DS / New 2DS con custom firmware**, unos 4 GB libres en la SD y los archivos de tu copia USA (`SLUS-21678`).
Instala `bt3.cia` (en *Releases*, o compilado por ti) y copia los archivos a `sdmc:/3ds/bt3/disc/`.

Paso a paso, controles y problemas frecuentes: [docs/INSTALACION.md](docs/INSTALACION.md).

## Compilar

Requiere git, Python 3.10+ y [devkitPro](https://devkitpro.org) con el grupo `3ds-dev`. No hace falta el disco. Un solo comando:

```sh
python construir.py --tools <carpeta con makerom y bannertool>
```

Descarga el proyecto original en la versión exacta, le añade este port y deja `bt3.3dsx` y `bt3.cia` en `salida/`. Tarda un par
de minutos. Sin `--tools` solo hace el `.3dsx`.

## Qué se ha hecho

- **Juego:** las 322 fuentes compiladas para ARM11, con la coma flotante por hardware y el redondeo de la PS2.
- **Imagen:** lector de las listas gráficas de la PS2 (DMA, VIF1, GIF) y dibujo con citro3d; 12 shaders propios en lugar de los
  programas de VU1.
- **60 imágenes:** una imagen a medio camino entre dos pasos del combate, sin cambiar la jugabilidad.
- **Sonido:** música y voces ADX, y efectos ADPCM, sobre el chip de la 3DS.
- **Memoria:** el juego cabe en los 124 MB de la aplicación.
- **Lecturas de la SD** en segundo plano durante el combate.
- **Diagnóstico:** registro en la SD, vigilante que explica los bloqueos y autoprueba.

El detalle está en la [documentación técnica](port/3ds/README.md), y la evolución, en el [historial](CHANGELOG.md).

## Carpetas

| | |
|---|---|
| `construir.py` | Lo descarga y compila todo |
| `port/3ds/src`, `shaders`, `include` | El port |
| `port/3ds/tools` | Compilación, enlace, `.cia`, banner y pantalla inferior |
| `port/3ds/art` | Banner, icono y pantalla inferior, hechos para este proyecto |
| `port/3ds/extern/opendsp` | Programa libre del chip de sonido |
| `docs` | Instalación y rendimiento |

## Licencia y créditos

Port para Nintendo 3DS: **[JuanitoBuu](https://github.com/juanitobuu)**, © 2026-2027, con licencia [AGPL-3.0](LICENSE). Parte del trabajo de [dfdx047](https://github.com/dfdx047/Tenkaichi3DecompAndroid),
[z3xox](https://github.com/z3xox/Tenkaichi3Decomp) y la descompilación del juego; el sonido usa
[OpenDSP](https://github.com/Cellenseres/OpenDSP). El port se ha desarrollado con ayuda de Claude Code y se ha probado en una consola
real. Todos los créditos y lo que la licencia **no** cubre: [NOTICE.md](NOTICE.md).
