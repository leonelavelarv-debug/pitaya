// En las pruebas, las funciones de C son interrupciones que atiende el emulador.
.macro g n k
    .globl \n
\n: brk #\k
    ret
.endm
    .text
    g pit_io_leer 0
    g pit_io_escribir 1
    g pit_psq_leer 2
    g pit_psq_escribir 3
    g pit_frsqrte 4
    g pit_fres 5
    g pit_interpretar 6
    g pit_lento 7
    g hle_prueba 8
