# Pitaya

Compilador propio de PowerPC (GameCube y Wii) a ARM64, hecho para el Cortex-A53 de la **Anbernic RG35XX H**.
Lee el `main.dol` de tu disco y escribe código máquina directamente: no pasa por C++ ni usa clang para el juego.

No contiene código, datos ni imágenes de Nintendo.

## Estado (0.3.0)

| Parte | Estado |
|---|---|
| Traductor completo: enteros, decimales, parejas, saltos, tablas, llamadas por puntero | Hecho |
| Reordenador para el Cortex-A53 | Hecho |
| Salida: un objeto ELF de ARM64, listo para enlazar | Hecho |
| Pruebas: programas al azar contra un intérprete, un programa en C contra la PC, y las cuentas de parejas contra WiiCompiled | Pasan en la PC, con un emulador |
| Medición en la consola (`banco/`) | Hecha en la RG35XX H a 1,5 GHz: 1,36 veces más rápido con la memoria de WiiCompiled y 1,41 con la memoria en su dirección |
| Traducir un juego | Skyward Sword (SOUE01) con sus módulos: 71 910 funciones y 3,1 millones de instrucciones en 2,8 s (0.1.0). El 99,86 % va directo; fuera de eso solo hay instrucciones del sistema y palabras que no son código |
| Unirlo a WiiCompiled (`rt/wiicompiled.cpp`) | Hecho. La 0.3.0 acorta las salidas hacia el motor; probada en la PC, falta medirla en la consola |
| Ejecutar un juego | Skyward Sword se juega en la RG35XX H con biznaga-skyward (rama `experimental/pitaya`): unos 25 minutos con la 0.2.3, con combates y menús, sin errores en el registro. Falta compararlo en la misma escena con la versión de WiiCompiled |

Con 64 funciones de prueba, frente a la traducción actual de biznaga-skyward (WiiCompiled con páginas de 4 KiB y
decimales compactos), las dos con el mismo resultado en memoria:

| | Como ahora | Pitaya, memoria de WiiCompiled | Pitaya, memoria en su dirección |
|---|---|---|---|
| Instrucciones ejecutadas (11 vueltas) | 243 919 | 176 958 | 167 479 |
| Ciclos que calcula llvm-mca para el Cortex-A53 (2 vueltas) | 63 840 | 44 084 | 41 500 |
| Tamaño del código | 66 488 bytes | 40 636 bytes | 39 228 bytes |

Los ciclos son un cálculo sin fallos de caché ni de predicción de saltos. Son funciones de prueba, no del juego.

## Compilar (WSL)

```bash
sudo apt install -y g++ cmake clang lld llvm python3
cmake -B build && cmake --build build
```

## Probar sin juego

```bash
bash pruebas/probar.sh
WC=/ruta/wiicompiled-tuna bash pruebas/probar.sh   # también rt/wiicompiled.cpp, con las cabeceras del runtime
```

## Traducir un juego

```bash
mkdir -p salida
build/pitaya /mnt/c/juegos/SOUE01/tuna/main_rels.dol -o salida/juego.o --base 0x1000000000 \
  --simbolos /mnt/c/biznaga-skyward/config/SOUE01/symbols.txt \
  --simbolos /mnt/c/juegos/SOUE01/tuna/MAP_rels.txt \
  --orden /mnt/c/biznaga-skyward/plataforma/orden/SOUE01.txt \
  --desconocidas salida/desconocidas.txt
```

`main_rels.dol` lo hace `scripts/preparar.sh` de biznaga-skyward: es el `main.dol` con los módulos ya enlazados.
Dice cuántas funciones halló, cuántas instrucciones van por el intérprete y si encontró algo que no entiende.
`salida/` sale de tu disco: no se sube a GitHub.

## Usarlo con biznaga-skyward

En la rama `experimental/pitaya`, `scripts/construir_pitaya.sh` hace todo: busca Pitaya en la carpeta de al lado
(`C:\pitaya`), traduce el juego y lo enlaza. Lo explica su `docs/PITAYA.md`.

## Medir en la consola

`banco/salida/` ya trae los ejecutables. Copia `banco-64` y `banco-0` a `ports/pitaya/` y `Pitaya Banco.sh` a `ports/`.
Al abrirlo desde el menú, la pantalla queda en negro un momento y el resultado queda en `ports/pitaya/resultado.txt`.
Para volver a hacerlos: `BIZNAGA=/mnt/c/biznaga-skyward WC=/ruta/wiicompiled-tuna bash banco/construir.sh`.

Licencia: GPL-3.0. El banco incluye código de WiiCompiled, que también lo es. Créditos: Señor Cactus. Hecho con ayuda de IA.
