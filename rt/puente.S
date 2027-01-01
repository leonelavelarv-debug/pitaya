// Paso entre el código traducido y C. El reparto de registros está en docs/DISENO.md.
// x28: contexto. w16, w17, w18: argumentos. x29 puede guardar el regreso de quien llama: se conserva.
#define PS 464
#define CA 976
#define PAR 984
#define MEM 1056

.macro guardar_ent
    stp w8, w11, [x28]
    stp w0, w1, [x28, #12]
    stp w2, w3, [x28, #20]
    stp w4, w5, [x28, #28]
    stp w6, w7, [x28, #36]
    stp w9, w10, [x28, #44]
    stp w19, w20, [x28, #92]
    stp w21, w22, [x28, #100]
    stp w23, w24, [x28, #108]
    stp w25, w26, [x28, #116]
    str w27, [x28, #124]
    stp w12, w14, [x28, #128]
    str w13, [x28, #136]
    str w15, [x28, #CA]
.endm
.macro cargar_ent
    ldp w8, w11, [x28]
    ldr x16, [x28, #MEM]
    orr x11, x11, x16
    ldp w0, w1, [x28, #12]
    ldp w2, w3, [x28, #20]
    ldp w4, w5, [x28, #28]
    ldp w6, w7, [x28, #36]
    ldp w9, w10, [x28, #44]
    ldp w19, w20, [x28, #92]
    ldp w21, w22, [x28, #100]
    ldp w23, w24, [x28, #108]
    ldp w25, w26, [x28, #116]
    ldr w27, [x28, #124]
    ldp w12, w14, [x28, #128]
    ldr w13, [x28, #136]
    ldr w15, [x28, #CA]
.endm
.macro dec op
    \op q0, q1, [x28, #PS]
    \op q2, q3, [x28, #PS+32]
    \op q4, q5, [x28, #PS+64]
    \op q6, q7, [x28, #PS+96]
    \op q8, q9, [x28, #PS+128]
    \op q10, q11, [x28, #PS+160]
    \op q12, q13, [x28, #PS+192]
    \op q14, q15, [x28, #PS+288]
    \op q16, q17, [x28, #PS+320]
    \op q18, q19, [x28, #PS+352]
    \op q20, q21, [x28, #PS+384]
    \op q22, q23, [x28, #PS+416]
    \op q24, q25, [x28, #PS+448]
    \op q26, q27, [x28, #PS+480]
.endm
.macro pila op // los mismos, tal como estén
    \op q0, q1, [sp, #16]
    \op q2, q3, [sp, #48]
    \op q4, q5, [sp, #80]
    \op q6, q7, [sp, #112]
    \op q8, q9, [sp, #144]
    \op q10, q11, [sp, #176]
    \op q12, q13, [sp, #208]
    \op q14, q15, [sp, #240]
    \op q16, q17, [sp, #272]
    \op q18, q19, [sp, #304]
    \op q20, q21, [sp, #336]
    \op q22, q23, [sp, #368]
    \op q24, q25, [sp, #400]
    \op q26, q27, [sp, #432]
.endm
.macro volatiles op
    \op x0, x1, [sp, #464]
    \op x2, x3, [sp, #480]
    \op x4, x5, [sp, #496]
.endm
.macro volatiles2 op
    \op x6, x7, [x17]
    \op x8, x9, [x17, #16]
    \op x10, x11, [x17, #32]
    \op x12, x13, [x17, #48]
    \op x14, x15, [x17, #64]
.endm
.macro abrir // guarda lo que C puede ensuciar; deja w1, w2 y w3 con los argumentos
    sub sp, sp, #608
    stp x29, x30, [sp]
    pila stp
    volatiles stp
    mov w2, w17
    add x17, sp, #512
    volatiles2 stp
    mrs x4, nzcv // ahí puede haber una comparación del juego todavía sin guardar
    str x4, [sp, #592]
    mov x0, x28
    mov w1, w16
    mov w3, w18
.endm
.macro cerrar
    ldr x17, [sp, #592]
    msr nzcv, x17
    add x17, sp, #512
    volatiles2 ldp
    volatiles ldp
    pila ldp
    ldp x29, x30, [sp]
    add sp, sp, #608
    ret
.endm
.macro func n
    .globl \n
    .type \n, %function
    .p2align 3
\n:
.endm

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
func pit_s_psq_l
    abrir
    bl pit_psq_leer
    ldr d28, [x28, #PAR]
    cerrar
func pit_s_psq_st
    str d28, [x28, #PAR]
    abrir
    bl pit_psq_escribir
    cerrar
func pit_s_frsqrte
    abrir
    fmov d0, d28
    bl pit_frsqrte
    fmov d28, d0
    cerrar
func pit_s_fres
    abrir
    fmov d0, d28
    bl pit_fres
    fmov d28, d0
    cerrar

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
func pit_s_lento // w16: dirección del juego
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
