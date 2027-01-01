// Ejecuta una instrucción PowerPC sobre el contexto. El código generado lo llama para las poco comunes y
// las pruebas lo usan como referencia de todas las demás.
#include "pitaya_rt.h"
#include "../src/ppc.hpp"
#include <math.h>
#include <string.h>

using namespace pit;
namespace {

template <class T, class F> T bits(F f) {
    static_assert(sizeof(T) == sizeof(F), "");
    T t;
    memcpy(&t, &f, sizeof t);
    return t;
}
inline uint32_t rol(uint32_t v, unsigned n) { return n ? v << n | v >> (32 - n) : v; }
inline bool es_io(uint32_t a) { return (a & 0xFE000000u) == 0xCC000000u; }

uint32_t leer(PitCtx* c, uint32_t a, unsigned n) {
    if (es_io(a)) return pit_io_leer(c, a, n);
    const uint8_t* p = c->mem + a;
    uint32_t v = 0;
    while (n--) v = v << 8 | *p++;
    return v;
}
void escribir(PitCtx* c, uint32_t a, unsigned n, uint32_t v) {
    if (es_io(a)) return pit_io_escribir(c, a, n, v);
    uint8_t* p = c->mem + a;
    while (n--) *p++ = uint8_t(v >> (8 * n));
}
uint64_t leer64(PitCtx* c, uint32_t a) { return uint64_t(leer(c, a, 4)) << 32 | leer(c, a + 4, 4); }
void escribir64(PitCtx* c, uint32_t a, uint64_t v) {
    escribir(c, a, 4, uint32_t(v >> 32));
    escribir(c, a + 4, 4, uint32_t(v));
}

void campo(PitCtx* c, unsigned f, unsigned v) {
    const unsigned s = 28 - 4 * f;
    c->cr = (c->cr & ~(15u << s)) | v << s;
}
unsigned so(PitCtx* c) { return c->xer >> 31; }
template <class T> void comparar(PitCtx* c, unsigned f, T a, T b) { campo(c, f, (a < b ? 8 : a > b ? 4 : 2) | so(c)); }
void comparar_f(PitCtx* c, unsigned f, double a, double b) { campo(c, f, a < b ? 8 : a > b ? 4 : a == b ? 2 : 1); }
bool crb(PitCtx* c, unsigned i) { return c->cr >> (31 - i) & 1; }

void res(PitCtx* c, Ins i, unsigned r, uint32_t v) {
    c->gpr[r] = v;
    if (i.rc()) comparar<int32_t>(c, 0, int32_t(v), 0);
}
void ov(PitCtx* c, Ins i, bool o) {
    if (i.oe()) c->xer = (c->xer & ~0x40000000u) | (o ? 0xC0000000u : 0);
}
uint32_t sumar(PitCtx* c, Ins i, uint32_t a, uint32_t b, uint32_t ca) {
    const uint64_t s = uint64_t(a) + b + ca;
    c->ca = uint32_t(s >> 32);
    ov(c, i, ~(a ^ b) & (a ^ uint32_t(s)) & 0x80000000u);
    return uint32_t(s);
}

// La Wii redondea una sola vez a simple.
float fma_s(double a, double c, double b) { return fmaf(float(a), float(c), float(b)); }
// fmadds y las otras también aceptan dobles de verdad.
float fma_d(double a, double c, double b) {
    auto cabe = [](double v) { return double(float(v)) == v || v != v; };
    return cabe(a) && cabe(c) && cabe(b) ? fma_s(a, c, b) : float(fma(a, c, b));
}

const int kTipo[8] = {0, 0, 0, 0, 4, 5, 6, 7};
double escala(int e) { return ldexp(1.0, e); }

} // namespace

extern "C" void pit_psq_leer(PitCtx* c, uint32_t a, uint32_t forma) {
    const uint32_t g = c->gqr[forma & 7] >> 16;
    const int tipo = kTipo[g & 7];
    int e = int(g >> 8 & 63);
    if (e >= 32) e -= 64;
    const unsigned n = tipo == 0 ? 4 : tipo & 1 ? 2 : 1;
    for (unsigned k = 0; k < 2; ++k) {
        if (k && (forma & 8)) {
            c->par[1] = 1.0f;
            break;
        }
        const uint32_t v = leer(c, a + k * n, n);
        c->par[k] = tipo == 0   ? bits<float>(v)
                    : tipo == 4 ? float(double(uint8_t(v)) * escala(-e))
                    : tipo == 5 ? float(double(uint16_t(v)) * escala(-e))
                    : tipo == 6 ? float(double(int8_t(v)) * escala(-e))
                                : float(double(int16_t(v)) * escala(-e));
    }
}
extern "C" void pit_psq_escribir(PitCtx* c, uint32_t a, uint32_t forma) {
    const uint32_t g = c->gqr[forma & 7];
    const int tipo = kTipo[g & 7];
    int e = int(g >> 8 & 63);
    if (e >= 32) e -= 64;
    const unsigned n = tipo == 0 ? 4 : tipo & 1 ? 2 : 1;
    for (unsigned k = 0; k < ((forma & 8) ? 1u : 2u); ++k) {
        if (tipo == 0) {
            escribir(c, a + k * n, 4, bits<uint32_t>(c->par[k]));
            continue;
        }
        static const double lo[] = {0, 0, -128, -32768}, hi[] = {255, 65535, 127, 32767};
        double v = double(c->par[k]) * escala(e);
        v = v != v ? lo[tipo - 4] : v < lo[tipo - 4] ? lo[tipo - 4] : v > hi[tipo - 4] ? hi[tipo - 4] : v;
        escribir(c, a + k * n, n, uint32_t(int32_t(v)));
    }
}

extern "C" __attribute__((weak)) int pit_especial(PitCtx*, uint32_t, uint32_t) { return 0; }

extern "C" void pit_interpretar(PitCtx* c, uint32_t pc, uint32_t w) {
    if (pit_especial(c, pc, w)) return;
    const Ins i = decodificar(w);
    uint32_t* r = c->gpr;
    const unsigned D = i.d(), A = i.a(), B = i.b(), C = i.c();
    const uint32_t ra = r[A], rb = r[B], rs = r[D];
    auto& f = c->ps;
    const uint32_t a0 = A ? ra : 0;
    const uint32_t ed = a0 + uint32_t(i.si()), ex = a0 + rb;
    auto par = [&](double x, double y) { f[D][0] = x; f[D][1] = y; };
    auto simple = [&](double v) { const double s = float(v); par(s, s); };
    switch (i.op) {
    case Op::addi: r[D] = ed; break;
    case Op::addis: r[D] = a0 + (w << 16); break;
    case Op::addic: { Ins s = i; s.w &= ~0x400u; r[D] = sumar(c, s, ra, uint32_t(i.si()), 0); break; }
    case Op::addic_: { Ins s = i; s.w &= ~0x400u; r[D] = sumar(c, s, ra, uint32_t(i.si()), 0); comparar<int32_t>(c, 0, int32_t(r[D]), 0); break; }
    case Op::subfic: { Ins s = i; s.w &= ~0x400u; r[D] = sumar(c, s, ~ra, uint32_t(i.si()), 1); break; }
    case Op::mulli: r[D] = ra * uint32_t(i.si()); break;
    case Op::ori: r[A] = rs | i.ui(); break;
    case Op::oris: r[A] = rs | i.ui() << 16; break;
    case Op::xori: r[A] = rs ^ i.ui(); break;
    case Op::xoris: r[A] = rs ^ i.ui() << 16; break;
    case Op::andi_: r[A] = rs & i.ui(); comparar<int32_t>(c, 0, int32_t(r[A]), 0); break;
    case Op::andis_: r[A] = rs & i.ui() << 16; comparar<int32_t>(c, 0, int32_t(r[A]), 0); break;
    case Op::add: { const uint32_t ca = c->ca; const uint32_t v = sumar(c, i, ra, rb, 0); c->ca = ca; res(c, i, D, v); break; }
    case Op::addc: { const uint32_t v = sumar(c, i, ra, rb, 0); res(c, i, D, v); break; }
    case Op::adde: { const uint32_t v = sumar(c, i, ra, rb, c->ca); res(c, i, D, v); break; }
    case Op::addze: { const uint32_t v = sumar(c, i, ra, 0, c->ca); res(c, i, D, v); break; }
    case Op::addme: { const uint32_t v = sumar(c, i, ra, ~0u, c->ca); res(c, i, D, v); break; }
    case Op::subf: { const uint32_t ca = c->ca; const uint32_t v = sumar(c, i, ~ra, rb, 1); c->ca = ca; res(c, i, D, v); break; }
    case Op::subfc: { const uint32_t v = sumar(c, i, ~ra, rb, 1); res(c, i, D, v); break; }
    case Op::subfe: { const uint32_t v = sumar(c, i, ~ra, rb, c->ca); res(c, i, D, v); break; }
    case Op::subfze: { const uint32_t v = sumar(c, i, ~ra, 0, c->ca); res(c, i, D, v); break; }
    case Op::subfme: { const uint32_t v = sumar(c, i, ~ra, ~0u, c->ca); res(c, i, D, v); break; }
    case Op::neg: ov(c, i, ra == 0x80000000u); res(c, i, D, 0u - ra); break;
    case Op::mullw: { const int64_t p = int64_t(int32_t(ra)) * int32_t(rb); ov(c, i, p != int32_t(p)); res(c, i, D, uint32_t(p)); break; }
    case Op::mulhw: res(c, i, D, uint32_t((int64_t(int32_t(ra)) * int32_t(rb)) >> 32)); break;
    case Op::mulhwu: res(c, i, D, uint32_t((uint64_t(ra) * rb) >> 32)); break;
    // Dividir entre cero o 0x80000000 entre -1 no está definido en PowerPC; se da lo mismo que ARM64.
    case Op::divw: {
        const bool mal = rb == 0 || (ra == 0x80000000u && rb == ~0u);
        ov(c, i, mal);
        res(c, i, D, rb == 0 ? 0 : mal ? ra : uint32_t(int32_t(ra) / int32_t(rb)));
        break;
    }
    case Op::divwu: ov(c, i, rb == 0); res(c, i, D, rb ? ra / rb : 0); break;
    case Op::and_: res(c, i, A, rs & rb); break;
    case Op::andc: res(c, i, A, rs & ~rb); break;
    case Op::or_: res(c, i, A, rs | rb); break;
    case Op::orc: res(c, i, A, rs | ~rb); break;
    case Op::xor_: res(c, i, A, rs ^ rb); break;
    case Op::nand: res(c, i, A, ~(rs & rb)); break;
    case Op::nor: res(c, i, A, ~(rs | rb)); break;
    case Op::eqv: res(c, i, A, ~(rs ^ rb)); break;
    case Op::extsb: res(c, i, A, uint32_t(int8_t(rs))); break;
    case Op::extsh: res(c, i, A, uint32_t(int16_t(rs))); break;
    case Op::cntlzw: res(c, i, A, rs ? uint32_t(__builtin_clz(rs)) : 32); break;
    case Op::slw: res(c, i, A, rb & 32 ? 0 : rs << (rb & 31)); break;
    case Op::srw: res(c, i, A, rb & 32 ? 0 : rs >> (rb & 31)); break;
    case Op::sraw: case Op::srawi: {
        const unsigned n = i.op == Op::srawi ? B : rb & 63;
        const int64_t s = int32_t(rs);
        const uint32_t v = uint32_t(s >> n);
        c->ca = s < 0 && (s >> n << n) != s;
        res(c, i, A, v);
        break;
    }
    case Op::rlwinm: res(c, i, A, rol(rs, i.sh()) & mascara(i.mb(), i.me())); break;
    case Op::rlwnm: res(c, i, A, rol(rs, rb & 31) & mascara(i.mb(), i.me())); break;
    case Op::rlwimi: { const uint32_t m = mascara(i.mb(), i.me()); res(c, i, A, (rol(rs, i.sh()) & m) | (ra & ~m)); break; }
    case Op::cmpi: comparar<int32_t>(c, i.crfd(), int32_t(ra), i.si()); break;
    case Op::cmpli: comparar<uint32_t>(c, i.crfd(), ra, i.ui()); break;
    case Op::cmp: comparar<int32_t>(c, i.crfd(), int32_t(ra), int32_t(rb)); break;
    case Op::cmpl: comparar<uint32_t>(c, i.crfd(), ra, rb); break;
    case Op::crand: case Op::crandc: case Op::creqv: case Op::crnand: case Op::crnor: case Op::cror: case Op::crorc: case Op::crxor: {
        const bool x = crb(c, A), y = crb(c, B);
        const bool v = i.op == Op::crand ? x & y : i.op == Op::crandc ? x & !y : i.op == Op::creqv ? x == y
                     : i.op == Op::crnand ? !(x & y) : i.op == Op::crnor ? !(x | y) : i.op == Op::cror ? x | y
                     : i.op == Op::crorc ? x | !y : x != y;
        c->cr = (c->cr & ~(0x80000000u >> D)) | uint32_t(v) << (31 - D);
        break;
    }
    case Op::mcrf: campo(c, i.crfd(), c->cr >> (28 - 4 * i.crfs()) & 15); break;
    case Op::mcrxr: campo(c, i.crfd(), (c->xer >> 28 & 0xC) | c->ca << 1); c->xer &= 0x3FFFFFFFu; c->ca = 0; break;
    case Op::mfcr: r[D] = c->cr; break;
    case Op::mtcrf: {
        uint32_t m = 0;
        for (unsigned k = 0; k < 8; ++k)
            if (w >> (19 - k) & 1) m |= 0xF0000000u >> 4 * k;
        c->cr = (rs & m) | (c->cr & ~m);
        break;
    }
    case Op::mfspr:
        switch (i.spr()) {
        case 1: r[D] = (c->xer & ~0x20000000u) | c->ca << 29; break;
        case 8: r[D] = c->lr; break;
        case 9: r[D] = c->ctr; break;
        case 26: r[D] = c->srr0; break;
        case 27: r[D] = c->srr1; break;
        case 920: r[D] = c->hid2; break;
        case 1008: r[D] = c->hid0; break;
        case 1009: r[D] = c->hid1; break;
        default:
            if (i.spr() >= 912 && i.spr() < 920) r[D] = c->gqr[i.spr() - 912];
            else if (i.spr() >= 272 && i.spr() < 276) r[D] = c->spr[i.spr() - 272];
            else r[D] = 0;
        }
        break;
    case Op::mtspr:
        switch (i.spr()) {
        case 1: c->xer = rs & ~0x20000000u; c->ca = rs >> 29 & 1; break;
        case 8: c->lr = rs; break;
        case 9: c->ctr = rs; break;
        case 26: c->srr0 = rs; break;
        case 27: c->srr1 = rs; break;
        case 920: c->hid2 = rs; break;
        case 1008: c->hid0 = rs; break;
        case 1009: c->hid1 = rs; break;
        default:
            if (i.spr() >= 912 && i.spr() < 920) c->gqr[i.spr() - 912] = rs;
            else if (i.spr() >= 272 && i.spr() < 276) c->spr[i.spr() - 272] = rs;
        }
        break;
    case Op::mftb: { const uint64_t t = pit_tiempo(c); r[D] = i.spr() == 269 ? uint32_t(t >> 32) : uint32_t(t); break; }
    case Op::mfmsr: r[D] = c->msr; break;
    case Op::mtmsr: c->msr = rs; break;
    case Op::mfsr: case Op::mfsrin: r[D] = 0; break;
    case Op::mtsr: case Op::mtsrin: case Op::nada: break;
#define ENTERO(op, n, conv)                                                                                           \
    case Op::op: r[D] = conv(leer(c, ed, n)); break;                                                                  \
    case Op::op##u: r[D] = conv(leer(c, ed, n)); r[A] = ed; break;                                                    \
    case Op::op##x: r[D] = conv(leer(c, ex, n)); break;                                                               \
    case Op::op##ux: r[D] = conv(leer(c, ex, n)); r[A] = ex; break;
    ENTERO(lbz, 1, uint8_t)
    ENTERO(lhz, 2, uint16_t)
    ENTERO(lha, 2, (uint32_t)(int16_t))
    ENTERO(lwz, 4, uint32_t)
#define GUARDAR(op, n)                                                                                                \
    case Op::op: escribir(c, ed, n, rs); break;                                                                       \
    case Op::op##u: escribir(c, ed, n, rs); r[A] = ed; break;                                                         \
    case Op::op##x: escribir(c, ex, n, rs); break;                                                                    \
    case Op::op##ux: escribir(c, ex, n, rs); r[A] = ex; break;
    GUARDAR(stb, 1)
    GUARDAR(sth, 2)
    GUARDAR(stw, 4)
    case Op::lhbrx: r[D] = __builtin_bswap16(uint16_t(leer(c, ex, 2))); break;
    case Op::lwbrx: r[D] = __builtin_bswap32(leer(c, ex, 4)); break;
    case Op::sthbrx: escribir(c, ex, 2, __builtin_bswap16(uint16_t(rs))); break;
    case Op::stwbrx: escribir(c, ex, 4, __builtin_bswap32(rs)); break;
    case Op::lwarx: r[D] = leer(c, ex, 4); break;
    case Op::stwcx: escribir(c, ex, 4, rs); campo(c, 0, 2 | so(c)); break;
    case Op::lmw: for (unsigned k = D; k < 32; ++k) r[k] = leer(c, ed + 4 * (k - D), 4); break;
    case Op::stmw: for (unsigned k = D; k < 32; ++k) escribir(c, ed + 4 * (k - D), 4, r[k]); break;
    case Op::lswi: case Op::lswx: {
        const unsigned n = i.op == Op::lswi ? (B ? B : 32) : c->xer & 127;
        const uint32_t e = i.op == Op::lswi ? a0 : ex;
        for (unsigned k = 0; k < n; ++k) {
            uint32_t& x = r[(D + k / 4) & 31];
            if (k % 4 == 0) x = 0;
            x |= leer(c, e + k, 1) << (24 - 8 * (k % 4));
        }
        break;
    }
    case Op::stswi: case Op::stswx: {
        const unsigned n = i.op == Op::stswi ? (B ? B : 32) : c->xer & 127;
        const uint32_t e = i.op == Op::stswi ? a0 : ex;
        for (unsigned k = 0; k < n; ++k) escribir(c, e + k, 1, r[(D + k / 4) & 31] >> (24 - 8 * (k % 4)));
        break;
    }
#define DECIMAL(op, leer_)                                                                                            \
    case Op::op: { const uint32_t e = ed; leer_; break; }                                                             \
    case Op::op##u: { const uint32_t e = ed; leer_; r[A] = e; break; }                                                \
    case Op::op##x: { const uint32_t e = ex; leer_; break; }                                                          \
    case Op::op##ux: { const uint32_t e = ex; leer_; r[A] = e; break; }
    DECIMAL(lfs, simple(bits<float>(leer(c, e, 4))))
    DECIMAL(lfd, f[D][0] = bits<double>(leer64(c, e)))
    DECIMAL(stfs, escribir(c, e, 4, bits<uint32_t>(float(f[D][0]))))
    DECIMAL(stfd, escribir64(c, e, bits<uint64_t>(f[D][0])))
    case Op::stfiwx: escribir(c, ex, 4, uint32_t(bits<uint64_t>(f[D][0]))); break;
    case Op::psq_l: case Op::psq_lu: case Op::psq_lx: case Op::psq_lux: {
        const bool x = i.op == Op::psq_lx || i.op == Op::psq_lux;
        const uint32_t e = x ? ex : a0 + uint32_t(i.psq_d());
        pit_psq_leer(c, e, x ? i.psqx_i() | i.psqx_w() << 3 : i.psq_i() | i.psq_w() << 3);
        par(c->par[0], c->par[1]);
        if (i.op == Op::psq_lu || i.op == Op::psq_lux) r[A] = e;
        break;
    }
    case Op::psq_st: case Op::psq_stu: case Op::psq_stx: case Op::psq_stux: {
        const bool x = i.op == Op::psq_stx || i.op == Op::psq_stux;
        const uint32_t e = x ? ex : a0 + uint32_t(i.psq_d());
        c->par[0] = float(f[D][0]);
        c->par[1] = float(f[D][1]);
        pit_psq_escribir(c, e, x ? i.psqx_i() | i.psqx_w() << 3 : i.psq_i() | i.psq_w() << 3);
        if (i.op == Op::psq_stu || i.op == Op::psq_stux) r[A] = e;
        break;
    }
    case Op::dcbz: case Op::dcbz_l: for (unsigned k = 0; k < 32; k += 4) escribir(c, (ex & ~31u) + k, 4, 0); break;
    case Op::fadds: simple(f[A][0] + f[B][0]); break;
    case Op::fsubs: simple(f[A][0] - f[B][0]); break;
    case Op::fmuls: simple(f[A][0] * f[C][0]); break;
    case Op::fdivs: simple(f[A][0] / f[B][0]); break;
    case Op::fmadds: simple(fma_d(f[A][0], f[C][0], f[B][0])); break;
    case Op::fmsubs: simple(fma_d(f[A][0], f[C][0], -f[B][0])); break;
    case Op::fnmadds: simple(-fma_d(f[A][0], f[C][0], f[B][0])); break;
    case Op::fnmsubs: simple(-fma_d(f[A][0], f[C][0], -f[B][0])); break;
    case Op::fres: simple(pit_fres(f[B][0])); break;
    case Op::fadd: f[D][0] = f[A][0] + f[B][0]; break;
    case Op::fsub: f[D][0] = f[A][0] - f[B][0]; break;
    case Op::fmul: f[D][0] = f[A][0] * f[C][0]; break;
    case Op::fdiv: f[D][0] = f[A][0] / f[B][0]; break;
    case Op::fmadd: f[D][0] = fma(f[A][0], f[C][0], f[B][0]); break;
    case Op::fmsub: f[D][0] = fma(f[A][0], f[C][0], -f[B][0]); break;
    case Op::fnmadd: f[D][0] = -fma(f[A][0], f[C][0], f[B][0]); break;
    case Op::fnmsub: f[D][0] = -fma(f[A][0], f[C][0], -f[B][0]); break;
    case Op::fsel: f[D][0] = f[A][0] >= 0 ? f[C][0] : f[B][0]; break;
    case Op::frsqrte: f[D][0] = pit_frsqrte(f[B][0]); break;
    case Op::frsp: simple(f[B][0]); break;
    case Op::fctiw: case Op::fctiwz: {
        double v = f[B][0];
        if (i.op == Op::fctiw) v = nearbyint(v);
        const uint32_t k = v != v ? 0x80000000u : v >= 2147483647.0 ? 0x7FFFFFFFu : v <= -2147483648.0 ? 0x80000000u : uint32_t(int32_t(v));
        f[D][0] = bits<double>(0xFFF8000000000000ull | k);
        break;
    }
    case Op::fmr: f[D][0] = f[B][0]; break;
    case Op::fneg: f[D][0] = bits<double>(bits<uint64_t>(f[B][0]) ^ 1ull << 63); break;
    case Op::fabs_: f[D][0] = bits<double>(bits<uint64_t>(f[B][0]) & ~(1ull << 63)); break;
    case Op::fnabs: f[D][0] = bits<double>(bits<uint64_t>(f[B][0]) | 1ull << 63); break;
    case Op::fcmpu: case Op::fcmpo: case Op::ps_cmpu0: case Op::ps_cmpo0: comparar_f(c, i.crfd(), f[A][0], f[B][0]); break;
    case Op::ps_cmpu1: case Op::ps_cmpo1: comparar_f(c, i.crfd(), f[A][1], f[B][1]); break;
    case Op::mffs: f[D][0] = bits<double>(0xFFF8000000000000ull | c->fpscr); break;
    case Op::mtfsf: {
        uint32_t m = 0;
        for (unsigned k = 0; k < 8; ++k)
            if (w >> (17 + k) & 1) m |= 15u << 4 * k;
        c->fpscr = (uint32_t(bits<uint64_t>(f[B][0])) & m) | (c->fpscr & ~m);
        break;
    }
    case Op::mtfsfi: { const unsigned s = 28 - 4 * i.crfd(); c->fpscr = (c->fpscr & ~(15u << s)) | (w >> 12 & 15) << s; break; }
    case Op::mtfsb0: c->fpscr &= ~(0x80000000u >> D); break;
    case Op::mtfsb1: c->fpscr |= 0x80000000u >> D; break;
    case Op::mcrfs: campo(c, i.crfd(), c->fpscr >> (28 - 4 * i.crfs()) & 15); break;
    case Op::ps_add: par(float(f[A][0] + f[B][0]), float(f[A][1] + f[B][1])); break;
    case Op::ps_sub: par(float(f[A][0] - f[B][0]), float(f[A][1] - f[B][1])); break;
    case Op::ps_mul: par(float(f[A][0] * f[C][0]), float(f[A][1] * f[C][1])); break;
    case Op::ps_div: par(float(f[A][0] / f[B][0]), float(f[A][1] / f[B][1])); break;
    case Op::ps_muls0: par(float(f[A][0] * f[C][0]), float(f[A][1] * f[C][0])); break;
    case Op::ps_muls1: par(float(f[A][0] * f[C][1]), float(f[A][1] * f[C][1])); break;
    case Op::ps_madd: par(fma_s(f[A][0], f[C][0], f[B][0]), fma_s(f[A][1], f[C][1], f[B][1])); break;
    case Op::ps_msub: par(fma_s(f[A][0], f[C][0], -f[B][0]), fma_s(f[A][1], f[C][1], -f[B][1])); break;
    case Op::ps_nmadd: par(-fma_s(f[A][0], f[C][0], f[B][0]), -fma_s(f[A][1], f[C][1], f[B][1])); break;
    case Op::ps_nmsub: par(-fma_s(f[A][0], f[C][0], -f[B][0]), -fma_s(f[A][1], f[C][1], -f[B][1])); break;
    case Op::ps_madds0: par(fma_s(f[A][0], f[C][0], f[B][0]), fma_s(f[A][1], f[C][0], f[B][1])); break;
    case Op::ps_madds1: par(fma_s(f[A][0], f[C][1], f[B][0]), fma_s(f[A][1], f[C][1], f[B][1])); break;
    case Op::ps_sum0: par(float(f[A][0] + f[B][1]), f[C][1]); break;
    case Op::ps_sum1: par(f[C][0], float(f[A][0] + f[B][1])); break;
    case Op::ps_sel: par(f[A][0] >= 0 ? f[C][0] : f[B][0], f[A][1] >= 0 ? f[C][1] : f[B][1]); break;
    case Op::ps_res: par(float(pit_fres(f[B][0])), float(pit_fres(f[B][1]))); break;
    case Op::ps_rsqrte: par(float(pit_frsqrte(f[B][0])), float(pit_frsqrte(f[B][1]))); break;
    case Op::ps_neg: par(-f[B][0], -f[B][1]); break;
    case Op::ps_abs: par(fabs(f[B][0]), fabs(f[B][1])); break;
    case Op::ps_nabs: par(-fabs(f[B][0]), -fabs(f[B][1])); break;
    case Op::ps_mr: par(f[B][0], f[B][1]); break;
    case Op::ps_merge00: par(f[A][0], f[B][0]); break;
    case Op::ps_merge01: par(f[A][0], f[B][1]); break;
    case Op::ps_merge10: par(f[A][1], f[B][0]); break;
    case Op::ps_merge11: par(f[A][1], f[B][1]); break;
    default: pit_fatal(c, pc, w);
    }
}
