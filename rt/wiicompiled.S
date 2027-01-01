// Salidas rápidas hacia el runtime de WiiCompiled. Las usa rt/wiicompiled.cpp.
#include "macros.inc"

    .text
// Una función del motor. Según el convenio de la Wii, tras una llamada solo valen f1-f4 y f14-f31: lo demás
// no se guarda. f14-f31 van a la pila, que es de este hilo del juego; PitCtx lo comparten todos.
func pit_s_lento // w16: dirección del juego
    sub sp, sp, #304
    stp x29, x30, [sp]
    guardar_ent
    stp q1, q2, [x28, #PS+16]
    stp q3, q4, [x28, #PS+48]
    stp q5, q6, [x28, #PS+80]
    stp q7, q8, [x28, #PS+112]
    stp q14, q15, [sp, #16]
    stp q16, q17, [sp, #48]
    stp q18, q19, [sp, #80]
    stp q20, q21, [sp, #112]
    stp q22, q23, [sp, #144]
    stp q24, q25, [sp, #176]
    stp q26, q27, [sp, #208]
    ldp q28, q29, [x28, #PS+224]
    ldp q30, q31, [x28, #PS+256]
    stp q28, q29, [sp, #240]
    stp q30, q31, [sp, #272]
    mov x0, x28
    mov w1, w16
    bl pit_lento
    ldp q28, q29, [sp, #240]
    ldp q30, q31, [sp, #272]
    stp q28, q29, [x28, #PS+224]
    stp q30, q31, [x28, #PS+256]
    ldp q14, q15, [sp, #16]
    ldp q16, q17, [sp, #48]
    ldp q18, q19, [sp, #80]
    ldp q20, q21, [sp, #112]
    ldp q22, q23, [sp, #144]
    ldp q24, q25, [sp, #176]
    ldp q26, q27, [sp, #208]
    ldp q1, q2, [x28, #PS+16]
    ldp q3, q4, [x28, #PS+48]
    cargar_ent
    ldp x29, x30, [sp]
    add sp, sp, #304
    ret

// --- Las que se llaman miles de veces por cuadro y casi no hacen nada ---
// Lo mismo que hle/os/os_interrupt.cpp: cambian un valor del runtime y el bit 0x0002 de OSContext::mode
// (0x1A2, así que está en el byte 0x1A3) del contexto actual, que se apunta en 0x800000D4.
#define INTERRUPCIONES _ZN13OsHleInternal20g_interrupts_enabledE
.macro contexto_actual fin // x17: dirección real; salta a fin si no hay
    ldr x17, [x28, #MEM]
    orr x18, x17, #0x80000000
    ldr w18, [x18, #0xD4]
    rev w18, w18
    tbz w18, #31, \fin
    add x17, x17, x18
.endm
func pit_m_cortar // OSDisableInterrupts() -> como estaban
    adrp x16, INTERRUPCIONES
    ldrb w0, [x16, #:lo12:INTERRUPCIONES]
    strb wzr, [x16, #:lo12:INTERRUPCIONES]
    contexto_actual 1f
    ldrb w18, [x17, #0x1A3]
    and w18, w18, #0xFFFFFFFD
    strb w18, [x17, #0x1A3]
1:  ret
func pit_m_permitir // OSEnableInterrupts()
    mov w0, #1
func pit_m_reponer // OSRestoreInterrupts(r3) -> como estaban
    adrp x16, INTERRUPCIONES
    ldrb w17, [x16, #:lo12:INTERRUPCIONES]
    cbz w0, 2f
    mov w18, #1
    strb w18, [x16, #:lo12:INTERRUPCIONES]
    mov w0, w17
    contexto_actual 1f
    ldrb w18, [x17, #0x1A3]
    orr w18, w18, #2
    strb w18, [x17, #0x1A3]
1:  ret
2:  strb wzr, [x16, #:lo12:INTERRUPCIONES]
    mov w0, w17
    contexto_actual 1b
    ldrb w18, [x17, #0x1A3]
    and w18, w18, #0xFFFFFFFD
    strb w18, [x17, #0x1A3]
    ret
func pit_m_cero // LCQueueLength(): los traslados ya están hechos
    mov w0, wzr
func pit_m_nada // PPCSync, LCQueueWait y el mantenimiento de cachés que el runtime deja vacío
    ret
    .section .note.GNU-stack,"",%progbits
