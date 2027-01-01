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

Las operaciones simples (`fsubs`, `fmadds`…) aceptan dobles de verdad: el compilador del juego pasa de entero a decimal
restando dos dobles con `fsubs`. Solo se opera en simple si se sabe que todos los operandos caben (`Estado::uno`); si no,
se opera en doble y se redondea al final.

## Memoria

`--base 0`: la dirección del juego es la real. Es lo más rápido, y el motor debe poner la memoria ahí.
`--base 0x1000000000`: donde la pone WiiCompiled. Como los 32 bits bajos de la base son cero, basta un `orr` sobre el
mismo registro: el valor no cambia y sirve para varios accesos.

Los accesos a los registros de la Wii con dirección conocida van directo a `pit_io_leer` y `pit_io_escribir`. Con un
puntero desconocido, `--io guardar` mira el bit 30 antes de escribir y `--io todo` también antes de leer. `--io fallo` no mira: el
motor tendría que atender el fallo de memoria, y eso todavía no está hecho. Cada escritura se mira aunque la anterior
usara el mismo puntero: GXInit escribe muchas veces seguidas en la cola con uno solo.

## Ajustes

Un archivo de texto, una orden por línea:

```
hle 80004000 mi_funcion     # la sustituye una función de C: void mi_funcion(PitCtx*)
exacta 80004000             # quien la llama lee registros que el convenio da por perdidos
salta 80004000              # no traducirla
fuera 80004000              # traducirla, pero llamarla a través del motor, que puede tener otra
directa 80004000 rutina     # la sustituye una rutina en ensamblador que respeta los registros de Pitaya
r2 80500000                 # por si no se halla en el arranque
```

## Límites conocidos

- Dividir entre cero da 0, como ARM64. En PowerPC no está definido.
- Un NaN puede tener otra carga. Las operaciones de simple precisión suponen operandos de simple precisión.
- El código que se escribe a sí mismo no se detecta.
- Los registros de la Wii pasan por C, que es lento. `frsqrte` y `fres` también, pero guardando pocos registros.
- No hay interrupciones a mitad de un bucle.

## Con WiiCompiled

`--wiicompiled` añade `func_XXXXXXXX(CpuContext*)` por cada función: enlazado primero, gana a las del runtime.
`rt/wiicompiled.cpp` hace el paso entre los dos lados:

- **Del motor al juego** (`pit_w_entrar`): copia los enteros de `CpuContext` y f1–f13 como dobles; al volver deja f1–f4.
- **Del juego al motor** (`pit_s_lento` y `pit_lento`): lo mismo al revés, con f1–f8. Las nativas se buscan una vez y
  después se llaman directamente; los desvíos van siempre por el despacho del runtime. f14–f31 se guardan en la pila, porque mientras tanto puede
  correr otro hilo del juego sobre el mismo `PitCtx`.
- Las funciones marcadas con `fuera` no están en la tabla de punteros y sus llamadas directas también salen por
  `pit_lento`. Son las nativas del runtime y las que se desvían con `--wrap`.
- Las marcadas con `directa` no salen: activar y desactivar interrupciones eran dos de cada tres salidas en Skyward
  Sword, y solo cambian un valor. `rt/wiicompiled.S` hace lo mismo que `hle/os/os_interrupt.cpp` en unas 15
  instrucciones. Si ese archivo del runtime cambia, hay que cambiar esta copia.
- Registros especiales, `rfi`, `sc` y modos de redondeo: como los trata el traductor de WiiCompiled (`pit_especial`).
- Al arrancar se compara la lista con el registro del runtime y se avisa de cualquier nativa que falte.
- `PITAYA_CUENTA=1`: nombra cada función del motor la primera vez que se usa, dice al cerrar cuáles se llaman más y,
  seis veces en los primeros minutos, en qué función está el juego, sus registros y quién la llamó.

`--cola` escribe en la cola gráfica con `rt/cola.S`: dos lecturas, una comparación y dos escrituras, sin pasar por C.
Mientras el runtime graba una lista de comandos (`pit_w_lista`) va por el camino normal.

El código de Pitaya no lleva tablas de excepciones: una excepción de C++ no puede atravesarlo. Si una función del motor
falla, se escribe el error con los registros y la cadena de llamadas, y se cierra.

## Pruebas

- `pruebas/codificar.cpp`: cada instrucción del ensamblador, comparada con LLVM.
- `pruebas/azar.cpp`: programas al azar. Registros, memoria, pila y accesos al hardware deben quedar igual que en el
  intérprete. Si algo falla, `MIRA=dirección` y `REG=número` dicen dónde se separan.
- Los modos `motor` y `wc` de `azar`: lo mismo con parte de las funciones hechas por un motor de mentira y la cola
  gráfica directa. `wc` usa el `rt/wiicompiled.cpp` de verdad y ensucia todo lo que otro hilo podría tocar.
- `pruebas/nativa.sh`: `programa.c`, compilado de seis maneras y traducido, frente a su ejecución en la PC. El árbitro no
  es el intérprete de Pitaya, que puede tener el mismo error. Incluye formas propias de Metrowerks que clang no usa.
- `pruebas/motor_cuentas.cpp`: parejas y datos comprimidos, frente a las funciones del runtime de WiiCompiled.
- `pruebas/directas.cpp`: las rutinas de interrupciones, llamadas de tres maneras, con y sin contexto.
- `pruebas/comparar.sh`: funciones en C, traducidas como ahora y por Pitaya.

Lo que ejecuta ARM64 en estas pruebas es `pruebas/emulador.hpp`, no un procesador. El banco es lo que confirma el
resultado en la consola.
