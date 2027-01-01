# Documentación técnica del port para Nintendo 3DS

Cómo está hecho y cómo probarlo. Para instalarlo y jugar: [el README principal](../../README.md).

Estado: **las 5 etapas hechas.** El juego arranca en sus menús, se juega con los botones de la consola, suena y guarda las
partidas en la SD. Un combate va de media a su velocidad en una New 3DS. El jugador elige entre 30 y 60 imágenes por segundo.

Medido por cuadro de juego; el límite para 30 FPS es 33,4 ms. Los milisegundos de Citra no son los de la consola:

| | Citra | Consola (30 y 31-12-2026) |
|---|---|---|
| Etapa 2: solo la lógica, sin imagen | 65,8 ms | 29,9 ms |
| Etapa 3: combate entero, 10 contra 147 en el escenario 29 | 60,6 ms | 57,4 ms |
| Etapa 4: partida con los botones, 6905 refrescos | sin medir | 52,3 ms: chip 34,2, lista 24,0 |
| Optimización: mallas guardadas y cuadros intermedios (solo la lista, 10 contra 147 en el 29) | 59,8 -> 35,3 ms | sin medir |
| Etapa 5: 42 contra 108 en el escenario 6 / 10 contra 147 en el 29 | 41-50 / 47-62 ms | 28,0 ms de media en una partida de 7201 refrescos: chip 23,2, lista 27,8, lógica 10,9 |
| Partida de 16,8 minutos, antes de la última optimización | | 19,1 ms por paso; chip 16,5 (mediana) y 23 (1 de cada 10); 36 imágenes por segundo |
| Siete combates seguidos (31-12-2026), con la optimización del chip | | el ritmo, bien; tirones de 60 a 166 ms (ver "Los tirones") |
| Con los tirones corregidos | peor refresco del juego, 42 contra 108 a 30: 36,8 -> 10,8 ms | probado jugando, sin quejas; sin registro de tiempos |

En la etapa 4 el chip empezaba cuando la lista estaba acabada: 24 + 34 ms, uno detrás de otro. Ahora trabajan a la vez (ver
"La imagen"). La música suena siempre a su velocidad, aunque el combate vaya lento.

En esa partida, 15 de los 59 tramos de 2 segundos pasan de 33,4 ms (el peor, 37,9): ahí manda la lista (núcleo 2).

**60 imágenes por segundo en combate, si el chip llega.** El combate avanza a 30 pasos por segundo por diseño
(`Gfx_EndFrame(2)` en `src/battle/battle.c`), y eso no cambia. Entre dos pasos se dibuja una imagen a medio camino, como en
[twilight-princess-3d](https://github.com/EstebanPdN/twilight-princess-3d). Cada imagen debe costarle al chip menos de unos
15 ms; antes eran 23. Se decide solo sobre la marcha (`mid_wanted`) y, si no cabe, sigue a 30. Añade un refresco (17 ms) de
retraso. Los menús van a 60 de por sí. El jugador lo elige en la pantalla táctil de los menús (también en la pausa) y queda en
`settings.txt` (`fps60`): **30** no hace nunca la imagen intermedia y deja cada una dos refrescos justos; **60** la hace
siempre que quepa. **En la consola (31-12-2026), 1.241 de 2.100 pasos tuvieron su imagen intermedia y
el combate no bajó de su velocidad en ningún tramo de 2 segundos.** Citra no imita el tiempo del chip.

## Compilar

Requiere devkitPro con `3ds-dev` y Python 3.10+. No hace falta el disco.

    python port/3ds/tools/build_game.py     # fuentes del juego -> port/build/3ds/obj (incremental)
    python port/3ds/tools/link.py           # -> port/build/3ds/bt3.3dsx
    python port/3ds/tools/cia.py --tools <carpeta con makerom y bannertool>   # -> port/build/3ds/bt3.cia
    python port/3ds/tools/classify.py       # qué falta y qué archivo del port de PC lo proporciona

En Windows, define antes `PYTHONUTF8=1`. `DKP_ROOT` indica otra carpeta de devkitPro.

Con `construir.py`, en la raíz del repositorio, se hace todo de una vez; estos son sus pasos, dentro de `trabajo/`.

**El banner animado del menú HOME** (`art/banner.cgfx`) y el icono (`art/icon.png`) los hace `tools/banner.py` con números,
sin imágenes de nadie (requiere numpy). `cia.py` solo los empaqueta. Para rehacerlos, después de un `cia.py`, que deja la plantilla
`flat.bnr`:

```sh
python port/3ds/tools/banner.py port/build/3ds/flat.bnr port/3ds/art/banner.cgfx port/3ds/art/icon.png
```

Lo que enseñó la consola sobre el banner:

- HOME admite 512 KiB como mucho y puede colgarse con archivos que un emulador acepta: una malla por pieza, un hueso por pieza,
  índices de un byte y una sola animación.
- HOME lo hace girar entero: las piezas deben estar cerradas por detrás.
- La plantilla de bannertool es la de una imagen plana: semitransparente y sin guardar la profundidad. Con ella, unas piezas
  desaparecen detrás de otras según el ángulo. `opaque()` lo corrige.
- HOME guarda su copia del icono y del nombre mientras la versión sea la misma: al cambiarlos, sube `VERSION` en `cia.py`.
- El sonido es opcional: un `art/banner.wav` estéreo de 3 segundos como mucho. Sin él, silencio. El repositorio no lleva ninguno.

## Decisiones

- **Solo New 3DS.** 804 MHz y 124 MB para la aplicación. El diagnóstico avisa en una Old 3DS.
- **Punteros nativos de 32 bits:** sobran `ptr32.py` e `irfix.py`, que existen para los ports de 64 bits.
- **Coma flotante por hardware (VFP11) con el redondeo de la PS2** (hacia cero; lo pone `main.c`). Sumas y productos dan
  los mismos bits que el modelo por software del port de PC (la autoprueba compara 20 000 de cada uno). Dividir entre cero
  da el número más grande. El hilo de dibujo usa el redondeo normal.
- **Sin** online, mods, Creation Studio, remaster ni otros juegos (BT2, BT4, BTBR).
- **Tamaños de PS2, no de PC** (`include/n3ds_game.h` y `adapt()` en `build_game.py`): 2 luchadores a la vez en lugar de
  15, modelos de 824 KB en lugar de 9 MB y listas gráficas de 1,5 MB en lugar de 16.
- **Orden de los argumentos** (`tools/argorder.py`): el juego cuenta con que `f(chr, Get(hit, &chr)->x)` lea `chr` después
  de la llamada interior, y GCC para ARM lo lee antes. Se reescribe en todas las fuentes del juego.
- Las partidas se guardan en `sdmc:/3ds/bt3/saves/card1/`, como en una tarjeta de memoria, y se cargan al arrancar. Los
  ajustes de Opciones se guardan con Guardar/Cargar.
- Los datos salen del disco del usuario; ni el repositorio ni el programa llevan ninguno. El programa sí lleva el código del juego compilado ([NOTICE.md](../../NOTICE.md)).

## Probar

De tu disco USA (`SLUS-21678`), copia `SLUS_216.78`, `BIN` y `DATA` tal cual a `sdmc:/3ds/bt3/disc/` (3,5 GB sin los
`.PSS`, que son los vídeos). El programa comprueba que las tablas son las de esa versión. El resultado queda en
`sdmc:/3ds/bt3/log.txt`: la línea `RESULT` es la media del combate, y `calibration` permite comparar emulador y
consola. Se sale con HOME.

El sonido usa `sdmc:/3ds/dspfirm.cdc` si existe (lo saca de tu consola el programa DSP1) y, si no, OpenDSP, que va dentro
(`extern/opendsp`, BSD).

Con un archivo vacío `sdmc:/3ds/bt3/selftest.txt` ejecuta en su lugar la autoprueba, que no necesita el disco.
`port/3ds/tools/try.sh <copia de Citra con carpeta user/> [selftest]` hace ambas cosas en el emulador; sus tiempos
**no** sirven para juzgar la velocidad de la consola.

Archivos de texto opcionales, para pruebas, en `sdmc:/3ds/bt3/`:

- `combate.txt`: `luchador luchador escenario modo traje traje mano` (`mano` 1: el primero lo lleva el mando), con los números del juego, para ir directo a un combate
  CPU contra CPU y medirlo. Sin este archivo salen los menús. Solo los dos luchadores son obligatorios. Modo 0 es un combate normal, con marcador; 7 es la demostración, sin
  él. Probados: `10 147 29 0` (Goku SSJ4 y Omega Shenron, ciudad), `42 108 6 0` (Trunks y Cell),
  `25 92 2 0` (Krilin y Freezer, Namek) y `39 96 1 0` (Trunks y Mecha Freezer, páramo).
- `debug.txt`: `cada traza desde hasta antiguo intermedias prueba`. `antiguo` 1 dibuja sin las mallas guardadas, para comparar;
  `intermedias` 1 / -1 dibuja siempre / nunca la imagen a medio camino (`0 0 0 0 0 -1` la quita).
  `prueba` -1 mide en qué se ocupa el chip (solo en la consola), -2 repasa cada lista buscando lo que puede pararlo, -3 guarda
  cada lista retratada con toda la memoria que lee (`frame_NNNNN.bin`, 100 MB cada una) y un
  número n no entrega la lista n, para probar el vigilante. Guarda una imagen `shot_NNNNN.ppm` cada tantos cuadros y escribe en `trace.txt`
  lo que dibuja el cuadro `traza`. También anota en `log.txt` cada botón, efecto y canción. Es para el emulador: frena mucho.
- `menu.txt`: `screen:N` entra directamente en esa pantalla con todo desbloqueado (38 Duelo, 39 uno contra uno, 44 Entrenamiento, 13 Batalla
  definitiva, 33 Gira Mundo Dragón, 48 Evolution Z, 53 Centro de datos, 60 Referencia, 62 Opciones, 70 Shenron).
- `mandos.txt`: líneas `lectura botones cpx cpy csx csy toqueX`, que hacen de mando (`src/input.c`). Al acabarse, vuelven a
  mandar los botones de verdad.

## Controles

| 3DS | En combate (PS2) | En los menús |
|---|---|---|
| Circle Pad, C-Stick | Sticks izquierdo y derecho | Circle Pad: mover |
| Y / X / B / A | Cuadrado / triángulo / cruz / círculo, en su misma posición | A aceptar, B volver, X círculo, Y cuadrado |
| L / R, ZL / ZR | L1 / R1, L2 / R2 | |
| Pantalla táctil: TRANSFORMAR | R3; mantenido con una dirección, fusión | |
| Pantalla táctil: CAMBIAR LUCHADOR | L3 + R3 | |
| START, SELECT | START (pausa), SELECT | |

En combate: Y golpear, X ráfaga de ki, A defensa, B impulso, L fijar rival, ZL cargar ki, R subir, ZR bajar; ZL + X técnica
especial, ZL + A habilidad. El juego no usa L3 solo.

La pantalla inferior enseña esto con una página para el combate y otra para los menús (`src/panel.c`), e ilumina lo que se
pulsa. Las páginas son las imágenes de `art/`; las dibuja `tools/panel.ps1` (solo Windows, y solo si se cambia el diseño) y
`link.py` las mete en el programa.

El menú de pausa y el de resultado cuentan como menús (`Port_ButtonsForMenu` en `src/neutral.c`).

## El sonido

`src/sound.c` sustituye al procesador de sonido de la PS2 y a la biblioteca ADX. Un hilo lee de la tarjeta y otro descodifica:

- **ADX** (música y voces): 6 canales, leídos por trozos de 16 KB. Comparada con un descodificador aparte, la canción sale
  igual (correlación de 0,997 a 0,999 donde el emulador no perdió muestras) y a su volumen exacto.
- **Efectos** (ADPCM de PS2): 18 voces y 2 MB de memoria de sonido, como la consola original. Su volumen general
  (`SE_GAIN`) está puesto a ojo.
- Las canciones sin punto de repetición vuelven a empezar desde el principio.

## La imagen

- `src/gslist.c` lee las listas de la PS2 (DMA, VIF1 y GIF) y `src/video.c` las dibuja con citro3d. Cada programa de VU1 que
  usa el combate tiene su shader de vértices en `shaders/`. El trabajo va en el **núcleo 2**, mientras el juego calcula el
  cuadro siguiente en el 0.
- **Mallas guardadas** (`kept_chain`, `Video_Keep`): el escenario y los luchadores son siempre las mismas cadenas de la lista. Cada
  una se lee una vez y queda en 24 o 32 bytes por vértice (antes 48), con sus índices listos para copiar. Un cambio se nota por su
  cabecera, por muestreo y porque el juego reutiliza su memoria (`Video_KeptTaken`). Un luchador va en grupos de hasta 9 piezas por dibujo,
  con sus matrices en una paleta. De unos 1.400 dibujos por cuadro se pasa a unos 350.
- Lo demás se lee donde el juego lo guarda (su memoria es lineal), y las tiras seguidas con el mismo estado van en un solo dibujo.
- Todos los shaders van en un bloque que el chip carga una vez.
- **La imagen a medio camino** (`mid_make`) son las mismas órdenes con otras matrices: la media de cada pieza entre los dos pasos.
  Un corte de cámara o un teletransporte no se promedian, una pieza nueva sigue a su vecina y el marcador no se toca.
- **Lo que el chip lee no se toca hasta que acaba.** Todo lo que se escribe para él va por parejas, una por lista (`sCmds`,
  `sCmdMids`, `sPrims`...). La primera versión de la imagen intermedia tenía un solo juego de órdenes y lo reescribía mientras el
  chip lo leía: colgaba la consola al rato, y en Citra no, porque allí el chip dibuja al instante.
- **El vigilante** (`watch_main` en `src/main.c`): si el chip pasa 4 segundos sin avanzar, o el juego 30, lo escribe en `log.txt`
  (`STOPPED`), con las órdenes pendientes en `hang.bin`. Si es el chip, lo dice también en la pantalla inferior.
- **Presentación propia** (`pic_present`): cuatro búferes y una imagen por refresco, en lugar de los dos de citro3d.
- **Las paletas que el juego repinta** quedan pendientes y solo se hacen si algo las usa (`paint_out` en `gslist.c`).
- En un corte de cámara o un salto de postura no hay imagen intermedia (`left out at a cut` en el registro).
- En el primer combate se prueba también si los modelos van mejor como tiras o como triángulos sueltos. La mitad de los cuadros lee las mallas de la memoria del chip y la otra mitad de la principal; se queda con
  lo más rápido (`own_time`, `tryMs`). El registro lo dice, y también en qué se ocupa el chip (`the chip:`, solo en la consola).
- **El chip dibuja un cuadro mientras se prepara el siguiente:** dos juegos de órdenes y de vértices (`sCmds`, `sPrims`,
  `sCopies`, `sIndices`). `Port_GsVif1Chain` espera a que la lista anterior esté **leída**, no dibujada: las tiras sueltas se copian
  (`Video_More`), así que el chip ya no lee la memoria del juego. Solo si no cabe la copia se espera también al chip (`sBorrowed`).
- **Para aliviar al chip** (los costes, medidos en una New 3DS, son los que publica
  [CitroGX](https://github.com/EstebanPdN/CitroGX)): texturas del escenario, de los luchadores y de los efectos reducidas a varios
  tamaños (mipmaps), porque un solo efecto leía 4 MB por imagen; las que se repiten, llevadas a la VRAM (`tex_move`); cada sombra en
  su propia textura, borrada por la unidad de relleno, y sin rehacerla en la imagen intermedia; las marcas del marcador, solo donde
  las hay; tiras del escenario fuera de la imagen descartadas, y sin mezcla donde la textura es opaca.
- **Las marcas del marcador** (la parte vacía de la barra de vida) usan el alfa del cuadro en la PS2; aquí, el stencil.
- 512x448 pasa a 400x240 (5:3); marcador y rótulos se estrechan para no deformarse. Las barras de vida y ki van a 1,25
  (`GAUGE_SCALE`).
- **Los menús** ocupan los 400 píxeles de ancho: su página 4:3 se estira un 25 %, como hace el port de PC en pantallas anchas.
- **El destello de un golpe** (amarillo o blanco, 0,2 s) lo suma el juego a la paleta del luchador. Aquí lo suma el chip al leer
  la textura (`Gs3_Flash`), para no descodificarlas otra vez en cada golpe. Otros repintados de paleta se mezclan en
  `paint_memory`.
- **No está:** resplandor, desenfoque, neblina y oscurecimiento por distancia, y el fundido encadenado entre dos escenas de
  la presentación (corta en seco), ni el anillo que deforma la imagen en las ondas expansivas. Dependen de cómo la PS2 guarda la imagen y la profundidad en memoria.

## Las lecturas de la tarjeta

En un combate, lo que el juego pide para más adelante (una transformación son 2,6 MB) lo lee un hilo mientras el juego sigue
(`src/files.c`). Antes se leía de golpe y la imagen se paraba. Fuera del combate se lee al momento, porque ahí el juego espera.

El registro dice de cada tramo el peor refresco, si esperaba a la imagen o a la tarjeta, cuántas texturas nuevas hubo, y de cada
combate la fecha, el modo, la misión, el escenario y los luchadores.

## Los tirones

El registro de siete combates en la consola dio tres causas. Ninguna era la tarjeta (0,0 ms de espera por lecturas):

1. **El propio registro.** Cada 2 segundos el hilo del juego escribía unas 11 líneas en la SD y se paraba hasta unos 60 ms. Ahora
   las deja en memoria y las escribe otro hilo (`log_main` en `src/main.c`).
2. **Muchas texturas nuevas en una imagen** (20 a 71 en un cambio de plano: 75-166 ms). Ahora cada imagen tiene un tiempo para
   ellas (`sTexRoom`); las que no caben salen a la mitad o a un cuarto y se rehacen enteras en las siguientes (`tex_make`,
   `Gs3_DecodeSmall`). En los menús, siempre enteras. Convertirlas y reducirlas cuesta también menos.
3. **El juego esperaba a la lista y luego al chip**, uno detrás de otro. Ya no (ver "La imagen").

En el registro: `pictures that stayed too long` (imágenes que duraron más de lo debido, y la peor) y `made small for now`.

## Una técnica sin su modelo

El archivo de un luchador puede traer una técnica sin el modelo de lo que lanza. El juego usaba entonces unos datos cualquiera
como dirección y se cerraba. `__wrap_EftObj_Create` (`src/files.c`) mira antes si aquello es un modelo; si no, ese objeto no
sale, el combate sigue y el registro dice `a technique's model is not one`.

## Cómo encaja

| Pieza | Dónde |
|---|---|
| Imagen | `src/gslist.c`, `src/video.c`, `src/gs3.h`, `shaders/` |
| Arranque, medición, errores | `src/main.c` |
| Memoria y registros de PS2 | `src/memory.c`; `build_game.py` redirige las direcciones `0x1000xxxx` y `0x1200xxxx` |
| Archivos AFS y tablas del disco | `src/files.c`; la lista de tablas la genera `link.py` |
| Controles | `src/input.c` |
| Pantalla inferior | `src/panel.c`, `art/`, `tools/panel.ps1` |
| Sonido | `src/sound.c` |
| Respuestas de lo que se deja fuera | `src/neutral.c` |
| Matemáticas rápidas | `src/vecfast.c`, `src/vu0_slow.h`, `include/vu0/` |
| Resto de la capa | archivos de `port/src` sin cambios (`SHARED` en `link.py`) |

**Cuidado con los sustitutos.** `link.py` da a cada función ausente uno que devuelve 0 (`quiet`) o uno que detiene el
programa y dice su nombre (`fatal`). Para varias funciones, "sin usar" no es 0: `Port_SkinFile` elige el archivo de cada
personaje y `Port_CellGamesStartHp` la vida inicial. Esas van en `neutral.c`; ante un fallo raro, mira ahí primero. El marcador no se veía porque `Port_TagOption` respondía 0. Formar un equipo de dos
cerraba el juego porque `Port_RankedTeamLimit` respondía 0. El 31-12-2026 se compararon todos los `quiet` con su función original.

**Cuidado con las estructuras del juego en `port/3ds/src`.** Sus cabeceras escriben `u64` como `long`, y solo
`build_game.py` lo ensancha a 8 bytes. Un archivo de aquí que lea `BattleWork` ve otras posiciones: usa las funciones del juego.

## Lo que falta

Medir con el registro, en la consola, la corrección de los tirones. Los efectos más cargados pueden seguir sin dejar sitio a la imagen intermedia.

Sin plan por ahora: los vídeos (`.PSS`) no se ven, y las selecciones de personaje y de
escenario son las del disco, no las del port de PC (esas necesitan su propia capa de dibujo).
