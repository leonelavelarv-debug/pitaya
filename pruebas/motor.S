// Un WiiCompiled de mentira para probar rt/wiicompiled.cpp en el emulador: lo atiende Maquina::gancho_wc.
.macro g n k
    .globl \n
\n: brk #\k
    ret
.endm
    .text
    g __wrap__Z17InvokeIndirectCpujP10CpuContext 20
    g GX_HLE_FIFO_Write8 21
    g GX_HLE_FIFO_Write16 22
    g GX_HLE_FIFO_Write32 23
    g _ZN12MemoryInline9Read8SlowEj 24
    g _ZN12MemoryInline10Read16SlowEj 25
    g _ZN12MemoryInline10Read32SlowEj 26
    g _ZN12MemoryInline10Write8SlowEjh 27
    g _ZN12MemoryInline11Write16SlowEjt 28
    g _ZN12MemoryInline11Write32SlowEjj 29
    g pit_psq_leer 2
    g pit_psq_escribir 3
    g pit_interpretar 6
    g pit_frsqrte 4
    g pit_fres 5
    .globl memcpy
memcpy:
    mov x3, x0
1:  cbz x2, 2f
    ldrb w4, [x1], #1
    strb w4, [x3], #1
    sub x2, x2, #1
    b 1b
2:  ret
    .globl entrar_wc // (contexto del motor, función): igual que una llamada del runtime
entrar_wc:
    br x1
    .bss
    .balign 16
    .globl _ZN12MemoryInline11g_pageTableE, _ZN12MemoryInline22g_fullReadablePageBiasE, _ZN12MemoryInline22g_fullWritablePageBiasE, _ZN12MemoryInline26g_sparseWritablePageTablesE, contexto_wc
_ZN12MemoryInline11g_pageTableE: .space 1 << 20
_ZN12MemoryInline22g_fullReadablePageBiasE: .space 1 << 20
_ZN12MemoryInline22g_fullWritablePageBiasE: .space 1 << 20
_ZN12MemoryInline26g_sparseWritablePageTablesE: .space 1 << 20
contexto_wc: .space 480
    .globl _ZN13OsHleInternal20g_interrupts_enabledE, stderr, _ZN9RecompMod27g_executableWriteGuardPagesE, kMkwGuestRegion
_ZN13OsHleInternal20g_interrupts_enabledE: .space 16
stderr: .space 16
kMkwGuestRegion: .space 16
_ZN9RecompMod27g_executableWriteGuardPagesE: .space 1 << 20
