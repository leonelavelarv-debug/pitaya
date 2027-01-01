// Escribir en la cola gráfica (0xCC008000) sin pasar por C. Solo con --cola.
// El motor tiene dos punteros: el próximo sitio libre y el tope de la vía rápida. Mientras libre < tope
// caben 4 bytes. Si no, o si se está grabando una lista (PitCtx::cola_aparte), va por pit_io_escribir.
// w18: el dato. Solo ensucia x16, x17 y x18, y no toca los indicadores.
#ifndef PIT_COLA_LIBRE
#define PIT_COLA_LIBRE tuna_gx_libre
#define PIT_COLA_TOPE tuna_gx_tope
#endif
#define APARTE 1072

.macro cola n, bytes, guardar, voltear:vararg
    .globl \n
    .type \n, %function
    .p2align 4
\n:
    ldr w16, [x28, #APARTE]
    cbnz w16, 9f
    adrp x16, PIT_COLA_LIBRE
    ldr x17, [x16, #:lo12:PIT_COLA_LIBRE]
    adrp x16, PIT_COLA_TOPE
    ldr x16, [x16, #:lo12:PIT_COLA_TOPE]
    sub x16, x17, x16
    tbz x16, #63, 9f
    \voltear
    \guardar w18, [x17], #\bytes
    adrp x16, PIT_COLA_LIBRE
    str x17, [x16, #:lo12:PIT_COLA_LIBRE]
    ret
9:  movz w16, #0xCC00, lsl #16
    movk w16, #0x8000
    mov w17, #\bytes
    b pit_s_escribir
.endm
    .text
    cola pit_s_cola1, 1, strb, nop
    cola pit_s_cola2, 2, strh, rev16 w18, w18
    cola pit_s_cola4, 4, str, rev w18, w18

// Como pit_s_escribir, pero si resulta ser la cola usa el camino corto.
    .globl pit_s_escribir_c
    .type pit_s_escribir_c, %function
    .p2align 4
pit_s_escribir_c:
    str x17, [sp, #-16]!
    movz w17, #0xCC00, lsl #16
    movk w17, #0x8000
    sub w17, w16, w17
    cbnz w17, 1f
    ldr x17, [sp], #16
    tbnz w17, #2, pit_s_cola4
    tbnz w17, #1, pit_s_cola2
    b pit_s_cola1
1:  ldr x17, [sp], #16
    b pit_s_escribir
    .section .note.GNU-stack,"",%progbits
