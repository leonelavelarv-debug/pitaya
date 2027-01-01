// Ensamblador ARM64: cada instrucción recuerda qué lee y qué escribe, para poder reordenarla.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace pit {

enum Cond : uint8_t { EQ, NE, CS, CC, MI, PL, VS, VC, HI, LS, GE, LT, GT, LE, AL };
constexpr unsigned CERO = 31, SP = 31;
enum : uint8_t { LEE_NZ = 1, ESCRIBE_NZ = 2, CARGA = 4, GUARDA = 8, FRENO = 16, ULTIMO = 32 };
enum Ajuste : uint8_t { NADA, B26, B19, B14, EXT_BL, EXT_B, EXT_PAG, EXT_LO12 };

struct Mi {
    uint32_t w = 0;
    uint64_t lee = 0, esc = 0; // bits 0-31: x0-x30; 32-63: v0-v31
    uint8_t fl = 0, lat = 1, tipo = 0;
    int8_t base = -1;
    int32_t off = 0;
    uint8_t tam = 0;
    Ajuste aj = NADA;
    // ULTIMO: salto que es el último en leer los indicadores
    int32_t etq = -1; // etiqueta local o índice de símbolo externo
};

inline uint64_t X(unsigned r) { return r == 31 ? 0 : 1ull << r; }
inline uint64_t V(unsigned r) { return 1ull << (32 + r); }

// Inmediato lógico de 32 bits; false si no existe.
inline bool logico(uint32_t v, unsigned& n_r_s, bool w64 = false, uint64_t v64 = 0) {
    uint64_t x = w64 ? v64 : (uint64_t(v) << 32 | v);
    if (!x || !~x) return false;
    unsigned t = 64;
    while (t > 2) {
        const unsigned h = t / 2;
        const uint64_t m = (1ull << h) - 1;
        if ((x & m) != (x >> h & m)) break;
        t = h;
    }
    const uint64_t m = t == 64 ? ~0ull : (1ull << t) - 1;
    x &= m;
    auto rot = [&](uint64_t y, unsigned k) { return k ? (y >> k | y << (t - k)) & m : y; };
    for (unsigned k = 0; k < t; ++k) {
        const uint64_t y = rot(x, k);
        if (y & (y + 1)) continue;
        const unsigned unos = unsigned(__builtin_popcountll(y));
        const unsigned imms = ((~(t * 2 - 1)) & 0x3F) | (unos - 1);
        n_r_s = (t == 64 ? 1u << 12 : 0) | ((t - k) % t) << 6 | imms;
        return true;
    }
    return false;
}

class Arm {
public:
    std::vector<Mi> c;
    Mi& e(uint32_t w, uint64_t lee, uint64_t esc, unsigned lat = 1, unsigned tipo = 0, unsigned fl = 0) {
        Mi m;
        m.w = w;
        m.lee = lee;
        m.esc = esc;
        m.lat = uint8_t(lat);
        m.tipo = uint8_t(tipo);
        m.fl = uint8_t(fl);
        c.push_back(m);
        return c.back();
    }
    // tipo: 0 entero, 1 multiplicar, 2 dividir, 3 memoria, 4 salto, 5 decimal, 6 dividir decimal
    static uint32_t sf(bool x) { return x ? 0x80000000u : 0; }

    void sumi(unsigned d, unsigned n, int32_t v, bool x = false, bool s = false) { // v: 12 bits, o 12 bits << 12
        const bool neg = v < 0;
        uint32_t u = neg ? uint32_t(-int64_t(v)) : uint32_t(v), sh = 0;
        if (u > 4095) u >>= 12, sh = 1;
        e(0x11000000u | sf(x) | uint32_t(neg) << 30 | uint32_t(s) << 29 | sh << 22 | u << 10 | n << 5 | d, X(n), X(d), 1, 0, s ? ESCRIBE_NZ : 0);
    }
    static bool cabe12(int64_t v) {
        const uint64_t u = uint64_t(v < 0 ? -v : v);
        return u < 4096 || (!(u & 4095) && u < (4096u << 12));
    }
    void sumar(unsigned d, unsigned n, unsigned m, bool x = false, bool s = false, unsigned lsl = 0) { e(0x0B000000u | sf(x) | uint32_t(s) << 29 | m << 16 | lsl << 10 | n << 5 | d, X(n) | X(m), X(d), 1, 0, s ? ESCRIBE_NZ : 0); }
    void restar(unsigned d, unsigned n, unsigned m, bool x = false, bool s = false) { e(0x4B000000u | sf(x) | uint32_t(s) << 29 | m << 16 | n << 5 | d, X(n) | X(m), X(d), 1, 0, s ? ESCRIBE_NZ : 0); }
    void adcs(unsigned d, unsigned n, unsigned m) { e(0x3A000000u | m << 16 | n << 5 | d, X(n) | X(m), X(d), 1, 0, LEE_NZ | ESCRIBE_NZ); }
    void sbcs(unsigned d, unsigned n, unsigned m) { e(0x7A000000u | m << 16 | n << 5 | d, X(n) | X(m), X(d), 1, 0, LEE_NZ | ESCRIBE_NZ); }
    enum L { Y = 0, O = 1, OX = 2 };
    void log(L o, unsigned d, unsigned n, unsigned m, bool inv = false, bool x = false, unsigned desp = 0, unsigned cuanto = 0) { e(0x0A000000u | sf(x) | uint32_t(o) << 29 | desp << 22 | uint32_t(inv) << 21 | m << 16 | cuanto << 10 | n << 5 | d, X(n) | X(m), X(d)); }
    bool logi(L o, unsigned d, unsigned n, uint32_t v) {
        unsigned q;
        if (!logico(v, q)) return false;
        e(0x12000000u | uint32_t(o) << 29 | q << 10 | n << 5 | d, X(n), X(d));
        return true;
    }
    void logi64(L o, unsigned d, unsigned n, uint64_t v) {
        unsigned q = 0;
        if (!logico(0, q, true, v)) abort();
        e(0x92000000u | uint32_t(o) << 29 | q << 10 | n << 5 | d, X(n), X(d));
    }
    void mov(unsigned d, unsigned m, bool x = false) { log(O, d, CERO, m, false, x); }
    void mvn(unsigned d, unsigned m) { log(O, d, CERO, m, true); }
    void movz(unsigned d, unsigned v, unsigned hw) { e(0x52800000u | hw << 21 | v << 5 | d, 0, X(d)); }
    void movn(unsigned d, unsigned v, unsigned hw) { e(0x12800000u | hw << 21 | v << 5 | d, 0, X(d)); }
    void movk(unsigned d, unsigned v, unsigned hw) { e(0x72800000u | hw << 21 | v << 5 | d, X(d), X(d)); }
    void mov32(unsigned d, uint32_t v) {
        unsigned q;
        if (!(v >> 16)) return movz(d, v, 0);
        if (!(v & 0xFFFF)) return movz(d, v >> 16, 1);
        if (!(~v >> 16)) return movn(d, ~v & 0xFFFF, 0);
        if (!(~v & 0xFFFF)) return movn(d, ~v >> 16, 1);
        if (logico(v, q)) return void(e(0x32000000u | q << 10 | CERO << 5 | d, 0, X(d)));
        movz(d, v & 0xFFFF, 0);
        movk(d, v >> 16, 1);
    }
    void ubfx(unsigned d, unsigned n, unsigned lsb, unsigned an) { e(0x53000000u | lsb << 16 | (lsb + an - 1) << 10 | n << 5 | d, X(n), X(d)); }
    void ubfiz(unsigned d, unsigned n, unsigned lsb, unsigned an) { e(0x53000000u | ((32 - lsb) & 31) << 16 | (an - 1) << 10 | n << 5 | d, X(n), X(d)); }
    void sbfx(unsigned d, unsigned n, unsigned lsb, unsigned an) { e(0x13000000u | lsb << 16 | (lsb + an - 1) << 10 | n << 5 | d, X(n), X(d)); }
    void bfi(unsigned d, unsigned n, unsigned lsb, unsigned an) { e(0x33000000u | ((32 - lsb) & 31) << 16 | (an - 1) << 10 | n << 5 | d, X(n) | X(d), X(d)); }
    void bfxil(unsigned d, unsigned n, unsigned lsb, unsigned an) { e(0x33000000u | lsb << 16 | (lsb + an - 1) << 10 | n << 5 | d, X(n) | X(d), X(d)); }
    void lsl(unsigned d, unsigned n, unsigned s) { ubfiz(d, n, s, 32 - s); }
    void lsr(unsigned d, unsigned n, unsigned s) { ubfx(d, n, s, 32 - s); }
    void lsrx(unsigned d, unsigned n, unsigned s) { e(0xD3400000u | s << 16 | 63u << 10 | n << 5 | d, X(n), X(d)); }
    void asr(unsigned d, unsigned n, unsigned s) { sbfx(d, n, s, 32 - s); }
    void sxtw(unsigned d, unsigned n) { e(0x93407C00u | n << 5 | d, X(n), X(d)); }
    void rori(unsigned d, unsigned n, unsigned s) { e(0x13800000u | n << 16 | s << 10 | n << 5 | d, X(n), X(d)); }
    void desp(unsigned k, unsigned d, unsigned n, unsigned m, bool x = false) { e(0x1AC02000u | sf(x) | k << 10 | m << 16 | n << 5 | d, X(n) | X(m), X(d)); } // 0 lsl, 1 lsr, 2 asr, 3 ror
    void cset(unsigned d, Cond k) { e(0x1A9F07E0u | uint32_t(k ^ 1) << 12 | d, 0, X(d), 1, 0, LEE_NZ); }
    void csel(unsigned d, unsigned n, unsigned m, Cond k) { e(0x1A800000u | m << 16 | uint32_t(k) << 12 | n << 5 | d, X(n) | X(m), X(d), 1, 0, LEE_NZ); }
    void dividir(unsigned d, unsigned n, unsigned m, bool s) { e(0x1AC00800u | uint32_t(s) << 10 | m << 16 | n << 5 | d, X(n) | X(m), X(d), 12, 2); }
    void clz(unsigned d, unsigned n) { e(0x5AC01000u | n << 5 | d, X(n), X(d)); }
    void rev(unsigned d, unsigned n) { e(0x5AC00800u | n << 5 | d, X(n), X(d)); }
    void rev16(unsigned d, unsigned n) { e(0x5AC00400u | n << 5 | d, X(n), X(d)); }
    void mul(unsigned d, unsigned n, unsigned m) { e(0x1B007C00u | m << 16 | n << 5 | d, X(n) | X(m), X(d), 3, 1); }
    void mull(unsigned d, unsigned n, unsigned m, bool s) { e((s ? 0x9B207C00u : 0x9BA07C00u) | m << 16 | n << 5 | d, X(n) | X(m), X(d), 3, 1); }

    // Memoria. lt: log2 del tamaño (4: 128 bits).
    void mem(bool carga, bool v, unsigned lt, unsigned t, unsigned n, int32_t off, bool pila = false) {
        const uint32_t sz = lt == 4 ? 0 : lt, opc = (lt == 4 ? 2u : 0) | uint32_t(carga);
        const uint32_t k = sz << 30 | uint32_t(v) << 26 | opc << 22 | n << 5 | t;
        uint32_t w;
        if (off >= 0 && !(off & ((1 << lt) - 1)) && (off >> lt) < 4096) w = 0x39000000u | k | uint32_t(off >> lt) << 10;
        else if (off >= -256 && off < 256) w = 0x38000000u | k | (uint32_t(off) & 511) << 12;
        else abort();
        marca(e(w, 0, 0, 3, 3), carga, v ? V(t) : X(t), n, off, 1 << lt, pila);
    }
    static bool cabe_mem(int32_t off, unsigned lt) { return (off >= 0 && !(off & ((1 << lt) - 1)) && (off >> lt) < 4096) || (off >= -256 && off < 256); }
    void par(bool carga, unsigned t, unsigned u, unsigned n, int32_t off) { // dos de 32 bits
        marca(e(0x29000000u | uint32_t(carga) << 22 | (uint32_t(off / 4) & 127) << 15 | u << 10 | n << 5 | t, 0, 0, 4, 3), carga, X(t) | X(u), n, off, 8, false);
    }
    void par0(unsigned n, int32_t off) { marca(e(0xA9000000u | (uint32_t(off / 8) & 127) << 15 | CERO << 10 | n << 5 | CERO, 0, 0, 1, 3), false, 0, n, off, 16, false); } // stp xzr, xzr
    void meter_lr() { e(0xF81F0FFEu, X(30), 0, 1, 3, FRENO); } // str x30, [sp, #-16]!
    void sacar_lr() { e(0xF84107FEu, 0, X(30), 3, 3, FRENO); } // ldr x30, [sp], #16

    // Saltos.
    Mi& salto(uint32_t w, Ajuste a, int etq, uint64_t lee = 0, unsigned fl = 0) {
        Mi& m = e(w, lee, 0, 1, 4, FRENO | fl);
        m.aj = a;
        m.etq = etq;
        return m;
    }
    void b(int l) { salto(0x14000000u, B26, l); }
    void bcond(Cond k, int l) { salto(0x54000000u | k, B19, l, 0, LEE_NZ); }
    void cbz(unsigned r, int l, bool no) { salto(0x34000000u | uint32_t(no) << 24 | r, B19, l, X(r)); }
    void tbz(unsigned r, unsigned bit, int l, bool no) { salto(0x36000000u | uint32_t(no) << 24 | bit << 19 | r, B14, l, X(r)); }
    void bl_ext(int s) { salto(0x94000000u, EXT_BL, s, ~0ull).esc = ~0ull; }
    void b_ext(int s) { salto(0x14000000u, EXT_B, s, ~0ull); }
    void br(unsigned r) { salto(0xD61F0000u | r << 5, NADA, -1, ~0ull); }
    void ret() { salto(0xD65F03C0u, NADA, -1, ~0ull); }
    void pagina(unsigned d, int s) { Mi& m = e(0x90000000u | d, 0, X(d)); m.aj = EXT_PAG; m.etq = s; }
    void lo12(unsigned d, unsigned n, int s) { Mi& m = e(0x91000000u | n << 5 | d, X(n), X(d)); m.aj = EXT_LO12; m.etq = s; }

    // Decimales. D: doble.
    static uint32_t ty(bool D) { return D ? 1u << 22 : 0; }
    void f2(unsigned o, unsigned d, unsigned n, unsigned m, bool D) { e(0x1E200800u | ty(D) | m << 16 | o << 12 | n << 5 | d, V(n) | V(m), V(d), o == 1 ? (D ? 22 : 13) : 4, o == 1 ? 6 : 5); } // 0 mul, 1 div, 2 sumar, 3 restar
    void f1(unsigned o, unsigned d, unsigned n, bool D) { e(0x1E204000u | ty(D) | o << 15 | n << 5 | d, V(n), V(d), 3, 5); } // 0 mov, 1 abs, 2 neg
    void a_doble(unsigned d, unsigned n) { e(0x1E22C000u | n << 5 | d, V(n), V(d), 4, 5); }
    void a_simple(unsigned d, unsigned n) { e(0x1E624000u | n << 5 | d, V(n), V(d), 4, 5); }
    void f3(bool resta, unsigned d, unsigned n, unsigned m, unsigned a, bool D) { e((resta ? 0x1F208000u : 0x1F000000u) | ty(D) | m << 16 | a << 10 | n << 5 | d, V(n) | V(m) | V(a), V(d), 8, 5); } // n*m + a, o n*m - a
    void fcmp(unsigned n, unsigned m, bool D) { e(0x1E202000u | ty(D) | m << 16 | n << 5, V(n) | V(m), 0, 3, 5, ESCRIBE_NZ); }
    void fcmp0(unsigned n, bool D) { e(0x1E202008u | ty(D) | n << 5, V(n), 0, 3, 5, ESCRIBE_NZ); }
    void fcsel(unsigned d, unsigned n, unsigned m, Cond k, bool D) { e(0x1E200C00u | ty(D) | m << 16 | uint32_t(k) << 12 | n << 5 | d, V(n) | V(m), V(d), 3, 5, LEE_NZ); }
    void fmov_xd(unsigned x, unsigned v) { e(0x9E660000u | v << 5 | x, V(v), X(x), 3, 5); }
    void fmov_dx(unsigned v, unsigned x) { e(0x9E670000u | x << 5 | v, X(x), V(v), 3, 5); }
    void fmov_ws(unsigned x, unsigned v) { e(0x1E260000u | v << 5 | x, V(v), X(x), 3, 5); }
    void a_entero(unsigned x, unsigned v, bool cero) { e((cero ? 0x1E780000u : 0x1E600000u) | v << 5 | x, V(v), X(x), 4, 5); }
    // Parejas de simples (.2s).
    enum P2 : uint32_t { PSUMA = 0x0E20D400u, PRESTA = 0x0EA0D400u, PMUL = 0x2E20DC00u, PDIV = 0x2E20FC00u, ZIP1 = 0x0E803800u, ZIP2 = 0x0E807800u, MOV8 = 0x0EA01C00u, EXT4 = 0x2E002000u };
    void p2(P2 o, unsigned d, unsigned n, unsigned m) { e(uint32_t(o) | m << 16 | n << 5 | d, V(n) | V(m), V(d), o == PDIV ? 13 : o < 0x0E800000u || o == PRESTA || o == PMUL ? 4 : 1, o == PDIV ? 6 : 5); }
    void pmla(unsigned d, unsigned n, unsigned m) { e(0x0E20CC00u | m << 16 | n << 5 | d, V(d) | V(n) | V(m), V(d), 8, 5); }
    void pmul_el(unsigned d, unsigned n, unsigned m, unsigned i) { e(0x0F809000u | i << 21 | m << 16 | n << 5 | d, V(n) | V(m), V(d), 4, 5); }
    void pmla_el(unsigned d, unsigned n, unsigned m, unsigned i) { e(0x0F801000u | i << 21 | m << 16 | n << 5 | d, V(d) | V(n) | V(m), V(d), 8, 5); }
    void pneg(unsigned d, unsigned n) { e(0x2EA0F800u | n << 5 | d, V(n), V(d), 3, 5); }
    void pabs(unsigned d, unsigned n) { e(0x0EA0F800u | n << 5 | d, V(n), V(d), 3, 5); }
    void ensanchar(unsigned d, unsigned n) { e(0x0E617800u | n << 5 | d, V(n), V(d), 4, 5); }  // fcvtl
    void estrechar(unsigned d, unsigned n) { e(0x0E616800u | n << 5 | d, V(n), V(d), 5, 5); }  // fcvtn
    void dup_s(unsigned d, unsigned n, unsigned i) { e(0x0E040400u | i << 19 | n << 5 | d, V(n), V(d), 2, 5); }
    void dup_d(unsigned d, unsigned n) { e(0x4E080400u | n << 5 | d, V(n), V(d), 2, 5); }
    void carril_s(unsigned d, unsigned n, unsigned i) { e(0x5E040400u | i << 19 | n << 5 | d, V(n), V(d), 2, 5); }
    void carril_d1(unsigned d, unsigned n) { e(0x5E180400u | n << 5 | d, V(n), V(d), 2, 5); }
    void ins_d0(unsigned d, unsigned n) { e(0x6E080400u | n << 5 | d, V(d) | V(n), V(d), 2, 5); }
    void ins_s(unsigned d, unsigned i, unsigned n, unsigned j) { e(0x6E040400u | i << 19 | j << 13 | n << 5 | d, V(d) | V(n), V(d), 2, 5); }
    void rev32v(unsigned d, unsigned n) { e(0x2E200800u | n << 5 | d, V(n), V(d), 2, 5); }
    void rev64v(unsigned d, unsigned n) { e(0x0E200800u | n << 5 | d, V(n), V(d), 2, 5); }
    void fcmge0(unsigned d, unsigned n) { e(0x2EA0C800u | n << 5 | d, V(n), V(d), 3, 5); }
    void bsl(unsigned d, unsigned n, unsigned m) { e(0x2E601C00u | m << 16 | n << 5 | d, V(d) | V(n) | V(m), V(d), 3, 5); }
    void mov16(unsigned d, unsigned n) { e(0x4EA01C00u | n << 16 | n << 5 | d, V(n), V(d), 1, 5); }
    void fmov1(unsigned d) { e(0x1E2E1000u | d, 0, V(d), 3, 5); } // 1.0f

private:
    static void marca(Mi& m, bool carga, uint64_t dato, unsigned n, int32_t off, unsigned tam, bool pila) {
        m.fl |= carga ? CARGA : GUARDA;
        m.lee = (pila && n == SP ? 0 : X(n)) | (carga ? 0 : dato);
        m.esc = carga ? dato : 0;
        m.base = int8_t(n);
        m.off = off;
        m.tam = uint8_t(tam);
    }
};

void reordenar(std::vector<Mi>& c, const std::vector<uint32_t>& cortes); // cortes: posiciones de etiquetas

} // namespace pit
