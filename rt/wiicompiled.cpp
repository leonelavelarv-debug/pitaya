// Une el código de Pitaya con el runtime de WiiCompiled. Se compila junto con él.
//
// El runtime entra por func_XXXXXXXX(CpuContext*) (pitaya --wiicompiled) y Pitaya sale por pit_lento. En
// medio, los registros viven en el procesador y CpuContext está atrasado: se pone al día en cada cruce.
// Los hilos del juego son pilas distintas sobre un mismo PitCtx. Por eso lo que hay que conservar al salir
// va en la pila, no en el contexto: al volver puede haber corrido otro hilo.
#include "pitaya_rt.h"
#include "guest_abi/cpu_context.h"
#include "guest_abi/dispatch.h"
#include "guest_abi/memory.h"
#include "guest_abi/memory_access.h"
#include "isa/ppc_isa_float.h"
#include "isa/ppc_isa_int.h"
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <signal.h>
#include <ucontext.h>
#include <unistd.h>

#define PITAYA_VERSION "0.2.1"

static_assert(offsetof(CpuContext, gpr) == offsetof(PitCtx, gpr) && offsetof(CpuContext, cr) == offsetof(PitCtx, cr) && offsetof(CpuContext, xer) == offsetof(PitCtx, xer) &&
              offsetof(CpuContext, fpscr) == offsetof(PitCtx, fpscr) && offsetof(CpuContext, gqr) == offsetof(PitCtx, gqr), "CpuContext cambió");

extern "C" {
extern const uint32_t pit_lista[], pit_lugares[];
extern const char pit_codigo[];
// Con --wrap el runtime puede tener su propio despacho; si no, es el de dispatch.h.
__attribute__((weak)) void __wrap__Z17InvokeIndirectCpujP10CpuContext(uint32_t, CpuContext*);
}

namespace {

thread_local PitCtx t_ctx __attribute__((tls_model("initial-exec")));
constexpr uint32_t kCA = 0x20000000u;

inline CpuContext* motor(PitCtx* c) { return static_cast<CpuContext*>(c->motor); }

inline void a_motor(const PitCtx* c, CpuContext* m) {
    std::memcpy(m->gpr, c->gpr, sizeof m->gpr);
    m->cr = c->cr, m->lr = c->lr, m->ctr = c->ctr, m->fpscr = c->fpscr;
    m->xer = (c->xer & ~kCA) | (c->ca ? kCA : 0);
    std::memcpy(m->gqr, c->gqr, sizeof m->gqr);
}
inline void de_motor(PitCtx* c, const CpuContext* m) {
    std::memcpy(c->gpr, m->gpr, sizeof c->gpr);
    c->cr = m->cr, c->lr = m->lr, c->ctr = m->ctr, c->fpscr = m->fpscr;
    c->xer = m->xer & ~kCA, c->ca = m->xer >> 29 & 1;
    std::memcpy(c->gqr, m->gqr, sizeof c->gqr);
}
// Los decimales cruzan como los de C: un doble por registro. Las parejas no se pasan por registro.
inline void args_a_motor(const PitCtx* c, CpuContext* m) { for (int k = 1; k < 14; ++k) m->fpr[k].d = c->ps[k][0]; }
inline void args_de_motor(PitCtx* c, const CpuContext* m) { for (int k = 1; k < 14; ++k) c->ps[k][0] = c->ps[k][1] = m->fpr[k].d; }

// La cadena de llamadas del juego: en cada marco, el anterior y su lr.
void decir_llamadas(uint32_t sp) {
    std::fprintf(stderr, "\n[pitaya] llamadas:");
    for (int k = 0; k < 24 && sp >= 0x80000000u && sp < 0x94000000u && !(sp & 3); ++k) {
        uint32_t sig = 0, lr = 0;
        if (!Memory::TryRead32(sp, sig) || sig <= sp || !Memory::TryRead32(sig + 4, lr)) break;
        std::fprintf(stderr, " %08X", lr);
        sp = sig;
    }
    std::fprintf(stderr, "\n");
}

[[noreturn]] void morir(PitCtx* c, const char* que, uint32_t dir, const char* mas) {
    std::fprintf(stderr, "[pitaya] ERROR: %s %08X %s\n", que, dir, mas);
    std::fprintf(stderr, "[pitaya] lr=%08X ctr=%08X cr=%08X", c->lr, c->ctr, c->cr);
    for (int k = 0; k < 32; ++k) std::fprintf(stderr, "%s r%d=%08X", k % 8 ? "" : "\n[pitaya]", k, c->gpr[k]);
    decir_llamadas(c->gpr[1]);
    std::fflush(stderr);
    std::abort();
}

// Un acceso malo dentro del código traducido: el informe del runtime mira CpuContext, que ahí está
// atrasado. Este dice la función y los registros de verdad, y después sigue el manejador del runtime.
#if defined(__aarch64__)
struct sigaction g_antes[3];
const int kSenales[3] = {SIGSEGV, SIGBUS, SIGILL};
void al_fallar(int n, siginfo_t* si, void* u) {
    const uint64_t dir = reinterpret_cast<uint64_t>(si->si_addr), base = reinterpret_cast<uint64_t>(MKW_FLAT_GUEST_BASE);
    const bool hw = dir - (base + 0xCC000000ull) < 0x02000000ull;
    static thread_local bool dentro = false;
    // Dentro de la memoria del juego, lo demás son cosas que el runtime resuelve y siguen su camino.
    if (!dentro && (n != SIGSEGV || hw || dir - base >= (1ull << 32))) {
        dentro = true;
        static const int k[32] = {8, 11, -1, 0, 1, 2, 3, 4, 5, 6, 7, 9, 10, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 19, 20, 21, 22, 23, 24, 25, 26, 27};
        const auto& m = static_cast<ucontext_t*>(u)->uc_mcontext;
        const uint32_t N = pit_lista[0];
        uint64_t pc = m.pc - reinterpret_cast<uint64_t>(pit_codigo);
        if (pc >= pit_lugares[N]) pc = m.regs[30] - reinterpret_cast<uint64_t>(pit_codigo); // en una rutina de paso: quién la llamó
        if (pc < pit_lugares[N]) {
            uint32_t f = 0, mejor = 0;
            for (uint32_t i = 0; i < N; ++i) if (pit_lugares[i] <= pc && pit_lugares[i] >= mejor) mejor = pit_lugares[i], f = pit_lista[i + 1] & ~3u;
            std::fprintf(stderr, "[pitaya] ERROR: señal %d en la función %08X (+%llX en ARM64), dirección %llX\n", n, f, static_cast<unsigned long long>(pc - mejor),
                         static_cast<unsigned long long>(dir - base < (1ull << 32) ? dir - base : dir));
            std::fprintf(stderr, "[pitaya] lr=%08X ctr=%08X cr=%08X instrucción=%08X", uint32_t(m.regs[14]), uint32_t(m.regs[13]), uint32_t(m.regs[12]), *reinterpret_cast<const uint32_t*>(m.pc));
            for (int r = 0; r < 32; ++r) std::fprintf(stderr, "%s r%d=%08X", r % 8 ? "" : "\n[pitaya]", r, k[r] < 0 ? t_ctx.gpr[r] : uint32_t(m.regs[k[r]]));
            decir_llamadas(uint32_t(m.regs[11]));
        } else std::fprintf(stderr, "[pitaya] señal %d fuera del código del juego, dirección %llX\n", n, static_cast<unsigned long long>(dir));
        std::fflush(stderr);
        dentro = false;
    }
    for (int q = 0; q < 3; ++q) {
        if (kSenales[q] != n) continue;
        if (g_antes[q].sa_flags & SA_SIGINFO) return g_antes[q].sa_sigaction(n, si, u);
        if (g_antes[q].sa_handler != SIG_DFL && g_antes[q].sa_handler != SIG_IGN) return g_antes[q].sa_handler(n);
        sigaction(n, &g_antes[q], nullptr); // al volver se repite y actúa como siempre
    }
}
void vigilar() {
    for (int q = 0; q < 3; ++q) {
        if (sigaction(kSenales[q], nullptr, &g_antes[q])) continue;
        struct sigaction s = g_antes[q];
        s.sa_sigaction = al_fallar;
        s.sa_flags |= SA_SIGINFO;
        sigaction(kSenales[q], &s, nullptr);
    }
}
#else
void vigilar() {}
#endif

// PITAYA_CUENTA=1: cuántas veces se sale hacia cada función del motor. Lo dice al cerrar y cada 16 millones.
struct Cuenta { uint32_t dir; uint64_t n; };
Cuenta* g_cuenta = nullptr;
constexpr uint32_t kCuenta = 1u << 14;
uint64_t g_salidas = 0;
void decir_cuenta();
void contar(uint32_t d) {
    if (!(++g_salidas & 0xFFFFFF)) decir_cuenta();
    uint32_t k = (d >> 2) * 2654435761u >> 18;
    for (uint32_t v = 0; v < 64; ++v, k = (k + 1) & (kCuenta - 1)) {
        if (g_cuenta[k].dir == d) { ++g_cuenta[k].n; return; }
        if (!g_cuenta[k].dir) { g_cuenta[k] = {d, 1}; return; }
    }
}
void decir_cuenta() {
    std::fprintf(stderr, "[pitaya] salidas hacia el motor (%llu en total):\n", static_cast<unsigned long long>(g_salidas));
    for (int v = 0; v < 40; ++v) {
        Cuenta* m = nullptr;
        for (uint32_t k = 0; k < kCuenta; ++k) if (g_cuenta[k].n && (!m || g_cuenta[k].n > m->n)) m = &g_cuenta[k];
        if (!m) break;
        std::fprintf(stderr, "[pitaya]   %08X %llu\n", m->dir, static_cast<unsigned long long>(m->n));
        m->n = 0;
    }
    std::fflush(stderr);
}

// Una vez, con el registro del runtime ya completo: que ninguna función suya se haya quedado sin desvío.
bool g_revisado = false;
void revisar() {
    if (!TranslatedFunctionRegistry::IsLookupPublished()) return;
    g_revisado = true;
    vigilar();
    uint32_t pasan = 0, propias = 0, faltan = 0;
    for (uint32_t k = 1; k <= pit_lista[0]; ++k) {
        const uint32_t d = pit_lista[k] & ~3u;
        const TranslatedFunctionInfo* i = TranslatedFunctionRegistry::FindByAddressPtr(d);
        if (pit_lista[k] & 1) { ++pasan; propias += i && i->kind == FunctionKind::BaseTranslated; continue; }
        if (!i || i->kind == FunctionKind::BaseTranslated) continue;
        if (++faltan <= 40) std::fprintf(stderr, "[pitaya] AVISO: falta «fuera %08X» (%s)\n", d, i->name ? i->name : "");
    }
    std::fprintf(stderr, "[pitaya] %s: %u funciones; %u pasan por el motor; faltan %u; %u son desvíos\n", PITAYA_VERSION, pit_lista[0], pasan, faltan, propias);
    if (const char* q = std::getenv("PITAYA_CUENTA"); q && *q == '1') {
        g_cuenta = static_cast<Cuenta*>(std::calloc(kCuenta, sizeof(Cuenta)));
        if (g_cuenta) std::atexit(decir_cuenta);
    }
    std::fflush(stderr);
}

__attribute__((constructor)) void comprobar_paginas() {
    const long n = sysconf(_SC_PAGESIZE);
    if (n == 4096) return;
    std::fprintf(stderr, "[pitaya] ERROR: hacen falta páginas de 4 KiB y aquí miden %ld\n", n);
    std::_Exit(4);
}

} // namespace

extern "C" {

// El motor llama a una función del juego.
void pit_w_entrar(CpuContext* m, const void* funcion) {
    PitCtx* c = &t_ctx;
    if (__builtin_expect(!g_revisado, 0)) revisar();
    c->mem = MKW_FLAT_GUEST_BASE;
    c->motor = m;
    de_motor(c, m);
    args_de_motor(c, m);
    pit_entrar(c, funcion);
    a_motor(c, m);
    for (int k = 1; k < 5; ++k) m->fpr[k].d = c->ps[k][0];
}

// El juego llama a una función que es del motor.
void pit_lento(PitCtx* c, uint32_t dir) {
    CpuContext* m = motor(c);
    double fijos[18][2];
    std::memcpy(fijos, &c->ps[14], sizeof fijos);
    a_motor(c, m);
    args_a_motor(c, m);
    if (__builtin_expect(g_cuenta != nullptr, 0)) contar(dir);
    try {
        if (__wrap__Z17InvokeIndirectCpujP10CpuContext) __wrap__Z17InvokeIndirectCpujP10CpuContext(dir, m);
        else InvokeIndirectCpu(dir, m);
    } catch (const std::exception& e) {
        a_motor(c, m);
        morir(c, "falló la función del motor", dir, e.what());
    }
    c->motor = m;
    de_motor(c, m);
    args_de_motor(c, m);
    std::memcpy(&c->ps[14], fijos, sizeof fijos);
}

uint32_t pit_io_leer(PitCtx* c, uint32_t d, uint32_t n) {
    try {
        return n == 1 ? Memory::Read8(d) : n == 2 ? Memory::Read16(d) : Memory::Read32(d);
    } catch (const std::exception& e) { morir(c, "lectura de hardware", d, e.what()); }
}
void pit_io_escribir(PitCtx* c, uint32_t d, uint32_t n, uint32_t v) {
    try {
        if (d == 0xCC008000u) n == 1 ? GX_HLE_FIFO_Write8(uint8_t(v)) : n == 2 ? GX_HLE_FIFO_Write16(uint16_t(v)) : GX_HLE_FIFO_Write32(v);
        else if (n == 1) Memory::Write8(d, uint8_t(v));
        else if (n == 2) Memory::Write16(d, uint16_t(v));
        else Memory::Write32(d, v);
    } catch (const std::exception& e) { morir(c, "escritura de hardware", d, e.what()); }
}
// El runtime avisa al empezar y al acabar de grabar una lista de comandos gráficos.
void pit_w_lista(int si) { t_ctx.cola_aparte = si ? 1 : 0; }

uint64_t pit_tiempo(PitCtx*) {
    for (;;) {
        const uint32_t a = PPC_Mftbu(), b = PPC_Mftb();
        if (PPC_Mftbu() == a) return uint64_t(a) << 32 | b;
    }
}
void pit_fatal(PitCtx* c, uint32_t pc, uint32_t w) {
    char b[32];
    std::snprintf(b, sizeof b, "(%08X)", w);
    morir(c, "instrucción imposible en", pc, b);
}
#ifndef PIT_PRUEBA // las pruebas comparan con cuentas exactas
double pit_frsqrte(double v) { return PPC_Frsqrte(v); }
double pit_fres(double v) { return double(PpcGetPs0Inline(PPC_Fres(PpcPackPairedInline(float(v), float(v))))); }
#endif

// Lo que el runtime hace a su manera; igual que su traductor.
int pit_especial(PitCtx* c, uint32_t, uint32_t w) {
    const unsigned op = w >> 26, xo = w >> 1 & 1023, d = w >> 21 & 31, b = w >> 11 & 31;
    CpuContext* m = motor(c);
    if (op == 17) return 1;               // sc: no hace nada
    if (op == 19 && xo == 50) return 1;   // rfi: vuelve sin más
    if (op == 31) {
        const unsigned spr = (w >> 16 & 31) | (w >> 6 & 0x3E0);
        switch (xo) {
        case 83: c->gpr[d] = m->msr; return 1;
        case 146: m->msr = c->gpr[d]; return 1;
        case 595: case 659: c->gpr[d] = 0; return 1; // registros de segmento
        case 210: case 242: return 1;
        case 339: case 467:
            if (spr == 1 || spr == 8 || spr == 9 || (spr >= 912 && spr < 920)) return 0;
            if (xo == 339) c->gpr[d] = PPC_ReadSpr(spr); else PPC_WriteSpr(spr, c->gpr[d]);
            return 1;
        }
        return 0;
    }
    if (op == 63 && (xo == 711 || xo == 134 || xo == 70 || xo == 38)) { // también cambian el redondeo del procesador
        m->fpscr = c->fpscr;
        if (xo == 711) { double v = c->ps[b][0]; PPC_Mtfsf(w >> 17 & 255, v); }
        else if (xo == 134) PPC_Mtfsfi(w >> 23 & 7, w >> 12 & 15);
        else if (xo == 70) PPC_Mtfsb0(d);
        else PPC_Mtfsb1(d);
        c->fpscr = m->fpscr;
        return 1;
    }
    return 0;
}

} // extern "C"
