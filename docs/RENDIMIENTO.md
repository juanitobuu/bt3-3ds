# Rendimiento

El combate avanza a 30 pasos por segundo por diseño, como en la PS2. Cada paso tiene **33,4 ms**: si tarda más, el juego va lento. Lo
que se mide aparte es cuántas imágenes se ven.

Las cifras de «consola» son de una New 3DS real, sacadas de su registro (`log.txt`). Las de «Citra» son de un emulador y **solo sirven
para comparar antes y después**, no para saber cómo irá en la consola.

## Evolución en la consola

| Momento | Por paso | |
|---|---|---|
| Solo la lógica, sin imagen | 29,9 ms | Casi todo el tiempo disponible, antes de dibujar nada |
| Primer combate con imagen | 57,4 ms | Va a la mitad de velocidad |
| Partida con los botones, 6.905 refrescos | 52,3 ms | Chip 34,2; lista 24,0 |
| El chip y el procesador trabajan a la vez, 7.201 refrescos | 28,0 ms | 15 de 59 tramos de 2 s aún pasaban de 33,4 |
| Mallas guardadas y alivio del chip, 16,8 minutos | **19,1 ms** | Chip 16,5 (mediana); 36 imágenes por segundo |
| Siete combates seguidos | El ritmo, bien | Tirones de 60 a 166 ms |
| Tirones corregidos | Sin registro de tiempos | Probado jugando, sin quejas |

Son partidas distintas, así que no es una comparación exacta: muestra la tendencia.

## 60 imágenes por segundo

Entre dos pasos se dibuja una imagen a medio camino, si al chip le da tiempo: necesita bajar de unos 15 ms. En la consola, **1.241 de 2.100 pasos la
tuvieron (59 %)** y el combate no bajó de su velocidad en ningún tramo de 2 segundos. Cuando no cabe, esa parte se ve a 30. Añade un
refresco (17 ms) de retraso. No aparece en los cortes de cámara ni en los teletransportes.

## Qué se optimizó

| Cambio | Efecto |
|---|---|
| Lista y chip en paralelo, con la lista en otro núcleo | De hacer cola (24 + 34 ms) a solaparse |
| Mallas del escenario y los luchadores guardadas, no releídas | De unos 1.400 a unos 350 dibujos por cuadro; la lista, de 59,8 a 35,3 ms (Citra) |
| Vértices de 48 a 24 o 32 bytes | Menos memoria que leer |
| Texturas en varios tamaños (mipmaps) y las más usadas en la VRAM | Un solo efecto leía 4 MB por imagen |
| Partes del escenario fuera de la vista, descartadas | Menos trabajo para el chip |
| Texturas opacas sin mezcla | Menos trabajo para el chip |
| Registro escrito por otro hilo | Quita una pausa de hasta unos 60 ms cada 2 segundos |
| Límite de tiempo por imagen para texturas nuevas | Quita pausas de 75 a 166 ms en los cambios de plano |
| Lecturas de la SD en segundo plano | Una transformación son 2,6 MB y ya no para la imagen |

Con los tres arreglos contra los tirones, el peor refresco del juego pasó de 36,8 a 10,8 ms en Citra.

## Límites conocidos

- Los efectos más cargados pueden dejar la imagen en 30.
- Queda alguna pausa suelta; se vio una de unos 100 ms en un primer combate, sin explicar.
- La corrección de los tirones está probada jugando, pero falta medirla con el registro.

## Medirlo tú

El programa escribe `sdmc:/3ds/bt3/log.txt` al jugar. La línea `RESULT` es la media del combate, y `pictures that stayed too long`, los
tirones. Con `combate.txt` se repite siempre el mismo combate: ver la
[documentación técnica](../port/3ds/README.md#probar).
