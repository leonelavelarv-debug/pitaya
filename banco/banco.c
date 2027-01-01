// Mide en la consola las mismas funciones traducidas de dos maneras: al estilo de WiiCompiled y por Pitaya.
// Sin bibliotecas: un solo ejecutable estático para Linux ARM64.
#include "../rt/pitaya_rt.h"

typedef unsigned long u64;
typedef unsigned u32;
extern void principal(u32 vueltas);
extern void (*GANCHO)(void);
extern const unsigned char DATOS[], DATOS_FIN[];
extern const int N_CLASES;
void manejar_pitaya(void);

static u64 BASE;
#define INI 0x80800000ul
#define TAM 0x300000ul

static long llamar(long n, long a, long b, long c, long d, long e, long f) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c, x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}
static void texto(const char* s) { long n = 0; while (s[n]) ++n; llamar(64, 1, (long)s, n, 0, 0, 0); }
static void numero(u64 v) { char b[24]; int k = 23; b[k] = 0; do b[--k] = (char)('0' + v % 10); while (v /= 10); texto(b + k); }
static void con_dos(u64 cien) { numero(cien / 100); texto("."); numero(cien / 10 % 10); numero(cien % 10); }
static u64 ahora(void) { long t[2]; llamar(113, 4, (long)t, 0, 0, 0, 0); return (u64)t[0] * 1000000000ul + (u64)t[1]; }
static void copiar(u64* d, const u64* s, u64 n) { for (n /= 8; n--;) *d++ = *s++; }

static u64 copia, t0;
static void empieza(void) { copiar((u64*)copia, (u64*)(0x1000000000ul + INI), TAM); t0 = ahora(); }

static PitCtx C __attribute__((aligned(16)));
static unsigned char hilo[65536] __attribute__((aligned(64))); // variables por hilo de WiiCompiled, a cero

void inicio_c(void) {
    __asm__ volatile("msr tpidr_el0, %0" : : "r"(hilo));
    BASE = BANCO_BASE;
    // La memoria del juego, compartida, en las dos direcciones que hagan falta.
    long fd = llamar(279, (long)"pitaya", 0, 0, 0, 0, 0);
    if (fd < 0 || llamar(46, fd, 0x2000000, 0, 0, 0, 0) < 0) { texto("no pude crear la memoria\n"); llamar(94, 1, 0, 0, 0, 0, 0); }
    for (int k = 0; k < (BASE == 0x1000000000ul ? 1 : 2); ++k) {
        const long a = (long)((k ? BASE : 0x1000000000ul) + 0x80000000ul);
        if (llamar(222, a, 0x2000000, 3, 1 | 0x10, fd, 0) != a) { texto("no pude poner la memoria en su sitio\n"); llamar(94, 1, 0, 0, 0, 0, 0); }
    }
    copia = (u64)llamar(222, 0, 2 * TAM, 3, 0x22, -1, 0);
    const unsigned char* q = DATOS;
    for (unsigned char* d = (unsigned char*)(0x1000000000ul + 0x80700000ul); q < DATOS_FIN;) *d++ = *q++;
    texto("funciones: "); numero((u64)N_CLASES * 8); texto("\n");
    u64 mejor = 0;
    u32 vueltas = 20000u / (u32)N_CLASES + 7;
    vueltas -= vueltas % 8;
    for (int k = 0; k < 5; ++k) {
        GANCHO = empieza;
        principal(vueltas);
        const u64 a = ahora() - t0;
        const u64 fin = copia + TAM;
        copiar((u64*)fin, (u64*)(0x1000000000ul + INI), TAM);
        copiar((u64*)(0x1000000000ul + INI), (u64*)copia, TAM);
        C.gpr[1] = 0x81700000u; C.gpr[3] = vueltas; C.gpr[4] = (u32)N_CLASES * 2; C.gpr[5] = (u32)N_CLASES;
        C.mem = (uint8_t*)BASE;
        const u64 t = ahora();
        pit_entrar(&C, (const void*)manejar_pitaya);
        const u64 b = ahora() - t;
        int igual = 1;
        for (u64 o = 0x100000; o < TAM; o += 8) if (*(u64*)(fin + o) != *(u64*)(0x1000000000ul + INI + o)) igual = 0;
        texto("  como ahora "); numero(a / 1000); texto(" us, Pitaya "); numero(b / 1000); texto(" us: ");
        con_dos(a * 100 / (b ? b : 1)); texto(" veces; resultados "); texto(igual ? "iguales\n" : "DISTINTOS\n");
        if (!igual) llamar(94, 2, 0, 0, 0, 0, 0);
        const u64 r = a * 100 / (b ? b : 1);
        if (r > mejor) mejor = r;
    }
    texto("mejor vuelta: "); con_dos(mejor); texto(" veces\n");
    llamar(94, 0, 0, 0, 0, 0, 0);
}
__asm__(".globl _start\n_start: mov x29, #0\n mov x30, #0\n bl inicio_c\n");
