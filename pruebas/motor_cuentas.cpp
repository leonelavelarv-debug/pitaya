// Las cuentas de parejas y los datos comprimidos (psq), frente a las funciones de WiiCompiled.
#include "../rt/pitaya_rt.h"
#include "guest_abi/guest_abi.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <sys/mman.h>
extern "C" {
uint32_t pit_io_leer(PitCtx*, uint32_t, uint32_t) { return 0; } void pit_io_escribir(PitCtx*, uint32_t, uint32_t, uint32_t) {} void pit_lento(PitCtx*, uint32_t) {}
uint64_t pit_tiempo(PitCtx*) { return 0; } void pit_fatal(PitCtx*, uint32_t, uint32_t) {}
double pit_frsqrte(double v) { return PPC_Frsqrte(v); } double pit_fres(double v) { return PpcGetPs0Inline(PPC_Fres(PpcPackPairedInline(float(v), float(v)))); }
}
// Lo que no se usa: la memoria va por su dirección fija.
asm(".bss\n.globl _ZN12MemoryInline11g_pageTableE, _ZN12MemoryInline22g_fullReadablePageBiasE, _ZN12MemoryInline22g_fullWritablePageBiasE, _ZN12MemoryInline26g_sparseWritablePageTablesE, _ZN9RecompMod27g_executableWriteGuardPagesE\n"
    "_ZN12MemoryInline11g_pageTableE: .space 1 << 21\n_ZN12MemoryInline22g_fullReadablePageBiasE: .space 1 << 20\n_ZN12MemoryInline22g_fullWritablePageBiasE: .space 1 << 20\n"
    "_ZN12MemoryInline26g_sparseWritablePageTablesE: .space 1 << 20\n_ZN9RecompMod27g_executableWriteGuardPagesE: .space 1 << 20\n.text\n");
#define NADA(t, n, a) t MemoryInline::n a { std::abort(); }
NADA(uint8_t, Read8Slow, (uint32_t)) NADA(uint16_t, Read16Slow, (uint32_t)) NADA(uint32_t, Read32Slow, (uint32_t))
NADA(void, Write8Slow, (uint32_t, uint8_t)) NADA(void, Write16Slow, (uint32_t, uint16_t)) NADA(void, Write32Slow, (uint32_t, uint32_t)) NADA(void, Write64Slow, (uint32_t, uint64_t))
static std::mt19937_64 R(5);
static float azar() { switch (R() % 12) { case 0: return 0; case 1: return -0.0f; case 2: return INFINITY; case 3: return float(int(R() % 9)) - 4; default: return float(std::ldexp(double(int32_t(R())), int(R() % 40) - 50)); } }
int main() {
    uint8_t* base = MKW_FLAT_GUEST_BASE;
    if (mmap(base + 0x80100000u, 1 << 16, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED) return std::puts("no pude poner la memoria"), 1;
    const uint32_t pag = 0x80100000u >> MemoryInline::kPageShift;
    MemoryInline::g_fullReadablePageBias[pag] = MemoryInline::g_fullWritablePageBias[pag] = reinterpret_cast<uintptr_t>(base) + 1;
    PitCtx c{};
    c.mem = base;
    static CpuContext cpu{};
    g_currentCpuContext = &cpu;
    long mal = 0, n = 0;
    auto A4 = [](unsigned xo) { return 4u << 26 | 4u << 21 | 1u << 16 | 2u << 11 | 3u << 6 | xo << 1; };
    auto X4 = [](unsigned xo) { return 4u << 26 | 4u << 21 | 1u << 16 | 2u << 11 | xo << 1; };
    struct O { const char* n; uint32_t w; double (*f)(double, double, double); };
#define F(e) [](double a, double b, double c) -> double { (void)a; (void)b; (void)c; return e; }
    const O op[] = {{"ps_add", A4(21), F(PPC_PsAddInline(a, b))}, {"ps_sub", A4(20), F(PPC_PsSubInline(a, b))}, {"ps_mul", A4(25), F(PPC_PsMulInline(a, c))}, {"ps_div", A4(18), F(PPC_PsDivInline(a, b))},
        {"ps_muls0", A4(12), F(PPC_PsMuls0Inline(a, c))}, {"ps_muls1", A4(13), F(PPC_PsMuls1Inline(a, c))}, {"ps_madds0", A4(14), F(PPC_PsMadds0Inline(a, c, b))}, {"ps_madds1", A4(15), F(PPC_PsMadds1Inline(a, c, b))},
        {"ps_madd", A4(29), F(PPC_PsMaddInline(a, c, b))}, {"ps_msub", A4(28), F(PPC_PsMsubInline(a, c, b))}, {"ps_nmadd", A4(31), F(PPC_PsNmaddInline(a, c, b))}, {"ps_nmsub", A4(30), F(PPC_PsNmsubInline(a, c, b))},
        {"ps_sum0", A4(10), F(PPC_PsSum0Inline(a, b, c))}, {"ps_sum1", A4(11), F(PPC_PsSum1Inline(a, b, c))}, {"ps_sel", A4(23), F(PPC_PsSelInline(c, a, b))},
        {"ps_merge00", X4(528), F(PPC_PsMerge00Inline(a, b))}, {"ps_merge01", X4(560), F(PPC_PsMerge01Inline(a, b))}, {"ps_merge10", X4(592), F(PPC_PsMerge10Inline(a, b))}, {"ps_merge11", X4(624), F(PPC_PsMerge11Inline(a, b))},
        {"ps_neg", X4(40), F(PPC_PsNegInline(b))}, {"ps_abs", X4(264), F(PPC_PsAbsInline(b))}, {"ps_res", A4(24), F(PPC_PsRes(b))}};
    auto igual = [](float x, float y) { return (x != x && y != y) || !std::memcmp(&x, &y, 4); };
    for (auto& o : op) {
        long m = 0;
        for (int k = 0; k < 200000; ++k) {
            float v[3][2];
            for (auto& x : v) { x[0] = azar(); x[1] = azar(); }
            for (int r = 0; r < 3; ++r) c.ps[r + 1][0] = v[r][0], c.ps[r + 1][1] = v[r][1];
            const double e = o.f(PpcPackPairedInline(v[0][0], v[0][1]), PpcPackPairedInline(v[1][0], v[1][1]), PpcPackPairedInline(v[2][0], v[2][1]));
            pit_interpretar(&c, 0, o.w);
            const float e0 = PpcGetPs0Inline(e), e1 = PpcGetPs1Inline(e), p0 = float(c.ps[4][0]), p1 = float(c.ps[4][1]);
            ++n;
            if ((!igual(e0, p0) || !igual(e1, p1)) && !m++) std::printf("  %s(%g %g, %g %g, %g %g): motor %a %a, Pitaya %a %a\n", o.n, v[0][0], v[0][1], v[1][0], v[1][1], v[2][0], v[2][1], e0, e1, p0, p1);
        }
        if (m) std::printf("  %s: %ld distintas\n", o.n, m), mal += m;
    }
    for (unsigned tipo : {0u, 4u, 5u, 6u, 7u}) for (unsigned w = 0; w < 2; ++w) for (unsigned e = 0; e < 64; ++e) for (int k = 0; k < 400; ++k) {
        const uint32_t g = tipo | e << 8, d = 0x80100000u + uint32_t(R() % 64);
        c.gqr[1] = g | g << 16;
        for (int q = 0; q < 16; ++q) base[0x80100000u + uint32_t(R() % 96)] = uint8_t(R());
        if (!tipo) for (int q = 0; q < 2; ++q) { const float f = azar(); uint32_t u; std::memcpy(&u, &f, 4); u = __builtin_bswap32(u); std::memcpy(base + d + 4 * q, &u, 4); }
        const double m = w ? PPC_PsqLStateFallback<1u, false>(g << 16, d) : PPC_PsqLStateFallback<0u, false>(g << 16, d);
        pit_psq_leer(&c, d, 1 | w << 3);
        ++n;
        if ((!igual(PpcGetPs0Inline(m), c.par[0]) || !igual(PpcGetPs1Inline(m), c.par[1])) && mal++ < 10) std::printf("  psq_l tipo %u escala %u w%u: motor %g %g, Pitaya %g %g\n", tipo, e, w, PpcGetPs0Inline(m), PpcGetPs1Inline(m), c.par[0], c.par[1]);
        uint8_t x[16], y[16];
        const float a = azar(), b = azar();
        std::memset(base + d, 0, 16);
        w ? PPC_PsqStStateFallback<1u, false>(g, d, PpcPackPairedInline(a, b)) : PPC_PsqStStateFallback<0u, false>(g, d, PpcPackPairedInline(a, b));
        std::memcpy(x, base + d, 16);
        std::memset(base + d, 0, 16);
        c.par[0] = a, c.par[1] = b;
        pit_psq_escribir(&c, d, 1 | w << 3);
        std::memcpy(y, base + d, 16);
        ++n;
        if (std::memcmp(x, y, 16) && mal++ < 10) std::printf("  psq_st tipo %u escala %u w%u (%g %g): %02x%02x%02x%02x y %02x%02x%02x%02x\n", tipo, e, w, a, b, x[0], x[1], x[2], x[3], y[0], y[1], y[2], y[3]);
    }
    std::printf("%ld cuentas, %ld distintas a las del motor\n", n, mal);
    return mal != 0;
}
