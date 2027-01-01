# Cómo funciona Pitaya

## La idea: registros fijos

Cada registro del juego vive siempre en el mismo registro del procesador, en todo el programa. Llamar a una función es
un `bl` y volver es un `ret`: no hay que guardar ni recargar nada, y lo que una función deja en un registro lo ve la
siguiente, tal como en la Wii.

| Juego | ARM64 |
|---|---|
| r3-r10 | w0-w7 |
| r0, r11, r12 | w8, w9, w10 |
| r1 | x11, siempre con la dirección real |
| CR, CTR, LR, acarreo | w12, w13, w14, w15 |
| r23-r31 | w19-w27 |
| f0-f13, f18-f31 | v0-v13, v14-v27 |
| r14-r22, f14-f17 | en el contexto, en memoria: son los que menos se usan |
| r2, r13 | constantes: se leen del arranque del juego |

x16, x17, x18 y x29 son auxiliares, y x28 apunta al contexto (`rt/pitaya_rt.h`).

## Pasos

1. `imagen.cpp` lee el DOL y halla las funciones: símbolos, llamadas, punteros en los datos y saltos entre funciones.
2. `traducir.cpp` calcula qué bits de CR, qué decimales y qué acarreo leerá alguien más, entre todas las funciones.
   Lo que nadie lee no se calcula.
3. La traducción de cada bloque se ensaya hasta que su estado de entrada deja de cambiar, y luego se escribe.
4. `orden.cpp` reordena cada tramo sin saltos: el Cortex-A53 no lo hace solo, y espera tres ciclos tras cada lectura.
5. `elf.cpp` coloca las funciones, las más usadas primero, y hace la tabla de llamadas por puntero.

## Decimales

La Wii guarda dos números por registro. Dentro de una función cada uno está en la forma que menos cuesta (simple, pareja
o doble). Solo se pasa a la forma completa, dos dobles, donde otra función lo va a leer.

## Memoria

`--base 0`: la dirección del juego es la real. Es lo más rápido, y el motor debe poner la memoria ahí.
`--base 0x1000000000`: donde la pone WiiCompiled. Como los 32 bits bajos de la base son cero, basta un `orr` sobre el
mismo registro: el valor no cambia y sirve para varios accesos.

Los accesos a los registros de la Wii con dirección conocida van directo a `pit_io_leer` y `pit_io_escribir`. Con un
puntero desconocido, `--io guardar` mira antes de escribir y `--io todo` también antes de leer. `--io fallo` no mira: el
motor tendría que atender el fallo de memoria, y eso todavía no está hecho.

## Ajustes

Un archivo de texto, una orden por línea:

```
hle 80004000 mi_funcion     # la sustituye una función de C: void mi_funcion(PitCtx*)
exacta 80004000             # quien la llama lee registros que el convenio da por perdidos
salta 80004000              # no traducirla
r2 80500000                 # por si no se halla en el arranque
```

## Límites conocidos

- Dividir entre cero da 0, como ARM64. En PowerPC no está definido.
- Un NaN puede tener otra carga. Las operaciones de simple precisión suponen operandos de simple precisión.
- El código que se escribe a sí mismo no se detecta.
- `psq_l` y `psq_st` con enteros, `frsqrte`, `fres` y los registros de la Wii pasan por C, que es lento.
- No hay interrupciones a mitad de un bucle.

## Lo que falta para un juego

1. Un adaptador entre `CpuContext` de WiiCompiled y `PitCtx`. Los enteros coinciden. Los decimales no: las funciones del
   motor leen y devuelven un doble en `fpr[n].d`.
2. Las funciones que el motor sustituye no se traducen: se marcan con `salta` y `pit_lento` las busca en su registro, que
   ya tiene un invocador por dirección.
3. El camino contrario: cada `func_XXXXXXXX(CpuContext*)` que llama el motor debe entrar en el código de Pitaya.
4. Escribir en la cola gráfica (0xCC008000) sin pasar por C.

## Pruebas

- `pruebas/codificar.cpp`: cada instrucción del ensamblador, comparada con LLVM.
- `pruebas/azar.cpp`: programas al azar. Registros, memoria, pila y accesos al hardware deben quedar igual que en el
  intérprete. Si algo falla, `MIRA=dirección` y `REG=número` dicen dónde se separan.
- `pruebas/comparar.sh`: funciones en C, traducidas como ahora y por Pitaya.

Lo que ejecuta ARM64 en estas pruebas es `pruebas/emulador.hpp`, no un procesador. El banco es lo que confirma el
resultado en la consola.
