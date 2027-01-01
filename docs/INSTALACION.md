# Instalar y jugar

## Qué necesitas

- **New 3DS, New 3DS XL o New 2DS XL** con custom firmware (Luma3DS). En una Old 3DS o 2DS el programa arranca solo para avisar
  de que no alcanza.
- Unos 4 GB libres en la tarjeta SD.
- Tu propia copia de la versión **USA** del juego de PS2 (`SLUS-21678`). Otras versiones no sirven: el programa lo comprueba.

## Pasos

1. Instala `bt3.cia` con FBI. Si prefieres el Homebrew Launcher, copia `bt3.3dsx` a `sdmc:/3ds/`.
2. De tu disco, copia estos tres elementos, sin cambiarles el nombre, a `sdmc:/3ds/bt3/disc/`:

   ```
   sdmc:/3ds/bt3/disc/SLUS_216.78
   sdmc:/3ds/bt3/disc/BIN/
   sdmc:/3ds/bt3/disc/DATA/
   ```

   Ocupan 3,5 GB. Los archivos `.PSS` son los vídeos y no hacen falta: el port no los muestra.
3. Abre **BT3 3DS** en el menú HOME.

**El sonido** funciona sin hacer nada más. Si tienes `sdmc:/3ds/dspfirm.cdc`, sacado de tu consola con DSP1, se usa ese archivo.

## Controles

| Botón | En combate | En los menús |
|---|---|---|
| Circle Pad | Moverse | Mover |
| Y | Golpear | |
| X | Ráfaga de ki | |
| A | Defensa | Aceptar |
| B | Impulso | Volver |
| L | Fijar rival | |
| ZL | Cargar ki | |
| R / ZR | Subir / bajar | |
| ZL + X | Técnica especial | |
| ZL + A | Habilidad | |
| START | Pausa | |
| Táctil: TRANSFORMAR | Transformarse; mantenido con una dirección, fusión | |
| Táctil: CAMBIAR LUCHADOR | Cambiar, en equipo | |

**30 o 60 imágenes por segundo:** se elige en la pantalla táctil de los menús, también en la pausa. Con 60 el movimiento es más suave
y añade unos 17 ms de retraso.

## Dónde quedan tus partidas

En `sdmc:/3ds/bt3/saves/card1/`. Actualizar o borrar el programa no las toca; **borrar la carpeta `3ds/bt3`, sí**.

## Problemas frecuentes

| Qué pasa | Qué hacer |
|---|---|
| Dice que faltan archivos o que las tablas no coinciden | Revisa los nombres y que tu copia sea la USA |
| HOME sigue mostrando el icono antiguo | Borra el título con FBI, sal a HOME e instálalo otra vez. No borres `3ds/bt3` |
| Se cierra o se para | Guarda `sdmc:/3ds/bt3/log.txt`: explica qué ocurrió. Si hay un volcado en `sdmc:/luma/dumps/arm11/`, también |
| Va a tirones en efectos muy cargados | Elige 30 imágenes |

Al abrir una incidencia, adjunta `log.txt`. **No adjuntes archivos del juego.**
