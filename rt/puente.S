// Paso entre el código traducido y C. El reparto de registros está en docs/DISENO.md.
// x28: contexto. w16, w17, w18: argumentos. x29 puede guardar el regreso de quien llama: se conserva.
#include "macros.inc"

    .text
func pit_s_leer
    abrir
    bl pit_io_leer
    mov w16, w0
    cerrar
func pit_s_escribir
    abrir
    bl pit_io_escribir
    cerrar
// Guardar por un puntero que quizá sea del hardware. w16: dirección; w18: dato. No toca los indicadores.
.macro guardar n, bytes, op, voltear:vararg
func \n
    lsr w17, w16, #25
    sub w17, w17, #0x66
    cbz w17, 1f
    ldr x17, [x28, #MEM]
    \voltear
    \op w18, [x17, x16]
    ret
1:  mov w17, #\bytes
    b pit_s_io
.endm
    guardar pit_s_guardar1, 1, strb, nop
    guardar pit_s_guardar2, 2, strh, rev16 w18, w18
    guardar pit_s_guardar4, 4, str, rev w18, w18
    .weak pit_s_io // rt/cola.S tiene otra, con la cola gráfica
    .type pit_s_io, %function
pit_s_io:
    b pit_s_escribir
// Datos comprimidos. w16: dirección; w17: GQR | W << 3. El resultado, o el dato, va en v28.
// Solo ensucian x16-x18 y v28-v31, y no tocan los indicadores.
.macro bloque // cada caso ocupa 32 bytes
    .p2align 5
.endm
func pit_s_psq_l
    ldr x18, [x28, #MEM]
    add x16, x16, x18
    and x18, x17, #7
    add x18, x28, x18, lsl #2
    ldr w18, [x18, #GQR]
    bfxil w17, w18, #16, #3 // tipo | W << 3
    sbfx w18, w18, #24, #6
    mvn w18, w18
    add w18, w18, #128      // 2^-escala, como decimal
    lsl w18, w18, #23
    fmov s29, w18
    adr x18, 1f
    add x18, x18, x17, lsl #5
    br x18
    bloque
1:  ldr d28, [x16]          // 0 a 3: decimales
    rev32 v28.8b, v28.8b
    ret
    bloque
    ldr d28, [x16]
    rev32 v28.8b, v28.8b
    ret
    bloque
    ldr d28, [x16]
    rev32 v28.8b, v28.8b
    ret
    bloque
    ldr d28, [x16]
    rev32 v28.8b, v28.8b
    ret
    bloque
    ldr h28, [x16]          // 4: u8
    ushll v28.8h, v28.8b, #0
    ushll v28.4s, v28.4h, #0
    ucvtf v28.2s, v28.2s
    fmul v28.2s, v28.2s, v29.s[0]
    ret
    bloque
    ldr s28, [x16]          // 5: u16
    rev16 v28.8b, v28.8b
    ushll v28.4s, v28.4h, #0
    ucvtf v28.2s, v28.2s
    fmul v28.2s, v28.2s, v29.s[0]
    ret
    bloque
    ldr h28, [x16]          // 6: s8
    sshll v28.8h, v28.8b, #0
    sshll v28.4s, v28.4h, #0
    scvtf v28.2s, v28.2s
    fmul v28.2s, v28.2s, v29.s[0]
    ret
    bloque
    ldr s28, [x16]          // 7: s16
    rev16 v28.8b, v28.8b
    sshll v28.4s, v28.4h, #0
    scvtf v28.2s, v28.2s
    fmul v28.2s, v28.2s, v29.s[0]
    ret
    // Con W, solo el primero; el segundo vale 1.
    .rept 4
    bloque
    ldr s28, [x16]
    rev32 v28.8b, v28.8b
    fmov v30.2s, #1.0
    ins v28.s[1], v30.s[0]
    ret
    .endr
    bloque
    ldr b28, [x16]
    ushll v28.8h, v28.8b, #0
    ushll v28.4s, v28.4h, #0
    ucvtf v28.2s, v28.2s
    fmul v28.2s, v28.2s, v29.s[0]
    fmov v30.2s, #1.0
    ins v28.s[1], v30.s[0]
    ret
    bloque
    ldr h28, [x16]
    rev16 v28.8b, v28.8b
    ushll v28.4s, v28.4h, #0
    ucvtf v28.2s, v28.2s
    fmul v28.2s, v28.2s, v29.s[0]
    fmov v30.2s, #1.0
    ins v28.s[1], v30.s[0]
    ret
    bloque
    ldr b28, [x16]
    sshll v28.8h, v28.8b, #0
    sshll v28.4s, v28.4h, #0
    scvtf v28.2s, v28.2s
    fmul v28.2s, v28.2s, v29.s[0]
    fmov v30.2s, #1.0
    ins v28.s[1], v30.s[0]
    ret
    bloque
    ldr h28, [x16]
    rev16 v28.8b, v28.8b
    sshll v28.4s, v28.4h, #0
    scvtf v28.2s, v28.2s
    fmul v28.2s, v28.2s, v29.s[0]
    fmov v30.2s, #1.0
    ins v28.s[1], v30.s[0]
    ret

func pit_s_psq_st
    lsr w18, w16, #25       // hacia los registros de la Wii, por C
    sub w18, w18, #0x66
    cbz w18, 9f
    ldr x18, [x28, #MEM]
    add x16, x16, x18
    and x18, x17, #7
    add x18, x28, x18, lsl #2
    ldr w18, [x18, #GQR]
    bfxil w17, w18, #0, #3
    sbfx w18, w18, #8, #6
    add w18, w18, #127      // 2^escala
    lsl w18, w18, #23
    fmov s29, w18
    adr x18, 1f
    add x18, x18, x17, lsl #5
    br x18
9:  str d28, [x28, #PAR]
    abrir
    bl pit_psq_escribir
    cerrar
.macro guarda_psq dec, b, h // tamaños: decimal, de 8 y de 16 bits
    .rept 4
    bloque
    rev32 v28.8b, v28.8b
    str \dec, [x16]
    ret
    .endr
    bloque
    fmul v28.2s, v28.2s, v29.s[0]
    fcvtzu v28.2s, v28.2s
    uqxtn v28.4h, v28.4s
    uqxtn v28.8b, v28.8h
    str \b, [x16]
    ret
    bloque
    fmul v28.2s, v28.2s, v29.s[0]
    fcvtzu v28.2s, v28.2s
    uqxtn v28.4h, v28.4s
    rev16 v28.8b, v28.8b
    str \h, [x16]
    ret
    bloque
    fmul v28.2s, v28.2s, v29.s[0]
    movi v30.2s, #0xC3, lsl #24 // -128: lo que no es número da el mínimo
    fmaxnm v28.2s, v28.2s, v30.2s
    fcvtzs v28.2s, v28.2s
    sqxtn v28.4h, v28.4s
    sqxtn v28.8b, v28.8h
    str \b, [x16]
    ret
    bloque
    fmul v28.2s, v28.2s, v29.s[0]
    movi v30.2s, #0xC7, lsl #24 // -32768
    fmaxnm v28.2s, v28.2s, v30.2s
    fcvtzs v28.2s, v28.2s
    sqxtn v28.4h, v28.4s
    rev16 v28.8b, v28.8b
    str \h, [x16]
    ret
.endm
    bloque
1:  guarda_psq d28, h28, s28
    guarda_psq s28, b28, h28

// Estas dos son cuentas cortas declaradas PIT_HOJA: el propio C conserva x9-x15 y los decimales desde v8.
.macro hoja fn
    sub sp, sp, #240
    stp x29, x30, [sp]
    mrs x29, nzcv
    stp x29, x8, [sp, #16]
    stp x0, x1, [sp, #32]
    stp x2, x3, [sp, #48]
    stp x4, x5, [sp, #64]
    stp x6, x7, [sp, #80]
    stp q0, q1, [sp, #96]
    stp q2, q3, [sp, #128]
    stp q4, q5, [sp, #160]
    stp q6, q7, [sp, #192]
    fmov d0, d28
    bl \fn
    fmov d28, d0
    ldp x29, x8, [sp, #16]
    msr nzcv, x29
    ldp x0, x1, [sp, #32]
    ldp x2, x3, [sp, #48]
    ldp x4, x5, [sp, #64]
    ldp x6, x7, [sp, #80]
    ldp q0, q1, [sp, #96]
    ldp q2, q3, [sp, #128]
    ldp q4, q5, [sp, #160]
    ldp q6, q7, [sp, #192]
    ldp x29, x30, [sp]
    add sp, sp, #240
    ret
.endm
func pit_s_frsqrte
    hoja pit_frsqrte
func pit_s_fres
    hoja pit_fres

func pit_s_interp
    stp x29, x30, [sp, #-16]!
    guardar_ent
    dec stp
    mov x0, x28
    mov w1, w16
    mov w2, w17
    bl pit_interpretar
    dec ldp
    cargar_ent
    ldp x29, x30, [sp], #16
    ret
func pit_s_interp_e // sin decimales
    sub sp, sp, #464
    stp x29, x30, [sp]
    guardar_ent
    pila stp
    mov x0, x28
    mov w1, w16
    mov w2, w17
    bl pit_interpretar
    pila ldp
    cargar_ent
    ldp x29, x30, [sp]
    add sp, sp, #464
    ret
func pit_s_hle // x17: función de C
    stp x29, x30, [sp, #-16]!
    guardar_ent
    dec stp
    mov x0, x28
    blr x17
    dec ldp
    cargar_ent
    ldp x29, x30, [sp], #16
    ret
    .weak pit_s_lento // rt/wiicompiled.S trae otra, hecha para ese motor
    .type pit_s_lento, %function
    .p2align 3
pit_s_lento: // w16: dirección del juego
    stp x29, x30, [sp, #-16]!
    guardar_ent
    dec stp
    mov x0, x28
    mov w1, w16
    bl pit_lento
    dec ldp
    cargar_ent
    ldp x29, x30, [sp], #16
    ret

.macro entrada
    stp x29, x30, [sp, #-160]!
    stp x19, x20, [sp, #16]
    stp x21, x22, [sp, #32]
    stp x23, x24, [sp, #48]
    stp x25, x26, [sp, #64]
    stp x27, x28, [sp, #80]
    stp d8, d9, [sp, #96]
    stp d10, d11, [sp, #112]
    stp d12, d13, [sp, #128]
    stp d14, d15, [sp, #144]
    mov x28, x0
    mov x17, x1
    dec ldp
    cargar_ent
.endm
.macro salida
    guardar_ent
    dec stp
    ldp x19, x20, [sp, #16]
    ldp x21, x22, [sp, #32]
    ldp x23, x24, [sp, #48]
    ldp x25, x26, [sp, #64]
    ldp x27, x28, [sp, #80]
    ldp d8, d9, [sp, #96]
    ldp d10, d11, [sp, #112]
    ldp d12, d13, [sp, #128]
    ldp d14, d15, [sp, #144]
    ldp x29, x30, [sp], #160
    ret
.endm
func pit_entrar // (contexto, función traducida)
    entrada
    blr x17
    salida
func pit_entrar_en // (contexto, dirección del juego)
    entrada
    mov w16, w17
    bl pit_indirecto
    salida
    .section .note.GNU-stack,"",%progbits
