// Emulador de ARM64 para las pruebas: lo que emite Pitaya, puente.S y lo que usa clang en código normal.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace emu {
using u8 = uint8_t; using u16 = uint16_t; using u32 = uint32_t; using u64 = uint64_t; using i32 = int32_t; using i64 = int64_t;
template <class T, class F> T como(F f) { T t{}; std::memcpy(&t, &f, sizeof(t) < sizeof(f) ? sizeof t : sizeof f); return t; }

struct Zona { u64 ini, tam; u8* p; };

class Cpu {
public:
    u64 x[32] = {}, pc = 0; // x[31]: sp
    struct alignas(16) Q { u64 d[2]; } v[32] = {};
    bool N = false, Z = false, C = false, V = false;
    std::vector<Zona> z;
    std::function<void(Cpu&, unsigned)> brk;
    std::function<i64(Cpu&)> svc; // llamadas a Linux
    std::function<void(u64)> mira; // tras cada instrucción, si se pone
    std::string error;
    u64 pasos = 0, lecturas = 0, escrituras = 0;
    bool alto = false;
    u64 tls = 0, fpcr = 0;

    u8* mem(u64 a, unsigned n) {
        for (auto& q : z) if (a - q.ini < q.tam && a - q.ini + n <= q.tam) return q.p + (a - q.ini);
        falla("acceso fuera de la memoria: " + hex(a));
        static u8 nada[32];
        return nada;
    }
    static std::string hex(u64 a) { char b[20]; std::snprintf(b, sizeof b, "%llx", (unsigned long long)a); return b; }
    void falla(const std::string& s) { if (error.empty()) error = s + " (pc " + hex(pc) + ")"; alto = true; }
    void correr(u64 desde, u64 max = 400000000) { // hasta volver a 0
        pc = desde;
        x[30] = 0;
        alto = false;
        for (u64 k = 0; pc && !alto; ++k) { if (k > max) { falla("no termina"); break; } paso(); }
    }
    void paso() {
        u32 w;
        std::memcpy(&w, mem(pc, 4), 4);
        if (alto) return;
        ++pasos;
        const u64 aqui = pc;
        pc += 4;
        if (!una(w, aqui)) { pc = aqui; falla("instrucción sin emular " + hex(w)); }
        if (mira) mira(aqui);
    }

private:
    u64 r(unsigned n) const { return n == 31 ? 0 : x[n]; }
    void e(unsigned n, u64 val, bool sf) { if (n != 31) x[n] = sf ? val : u32(val); }
    void esp(unsigned n, u64 val, bool sf) { x[n] = sf ? val : u32(val); }
    bool cond(unsigned c) const {
        bool q;
        switch (c >> 1) {
        case 0: q = Z; break;
        case 1: q = C; break;
        case 2: q = N; break;
        case 3: q = V; break;
        case 4: q = C && !Z; break;
        case 5: q = N == V; break;
        case 6: q = N == V && !Z; break;
        default: return true;
        }
        return (c & 1) ? !q : q;
    }
    u64 suma(u64 a, u64 b, bool c, bool sf, bool s) {
        if (!sf) a = u32(a), b = u32(b);
        const unsigned __int128 t = (unsigned __int128)a + b + c;
        const u64 q = sf ? u64(t) : u32(t);
        if (s) {
            const unsigned k = sf ? 63 : 31;
            N = q >> k & 1; Z = !q; C = sf ? u64(t >> 64) & 1 : u64(t) >> 32 & 1;
            V = (~(a ^ b) & (a ^ q)) >> k & 1;
        }
        return q;
    }
    static u64 desp(u64 a, unsigned t, unsigned n, bool sf) {
        const unsigned W = sf ? 64 : 32;
        if (!sf) a = u32(a);
        n %= W;
        u64 q = a;
        if (t == 0) q = a << n;
        else if (t == 1) q = a >> n;
        else if (t == 2) q = sf ? u64(i64(a) >> n) : u32(i32(a) >> n);
        else if (n) q = a >> n | a << (W - n);
        return sf ? q : u32(q);
    }
    static u64 ext(u64 a, unsigned o, unsigned s) {
        switch (o) { case 0: a = u8(a); break; case 1: a = u16(a); break; case 2: a = u32(a); break; case 4: a = u64(i64(int8_t(a))); break; case 5: a = u64(i64(int16_t(a))); break; case 6: a = u64(i64(i32(a))); break; }
        return a << s;
    }
    static bool mascaras(unsigned n, unsigned imms, unsigned immr, bool sf, u64& wm, u64& tm) {
        const unsigned q = (n << 6) | (~imms & 0x3F);
        if (!q) return false;
        const unsigned len = 31 - unsigned(__builtin_clz(q)), t = 1u << len, niv = t - 1;
        const unsigned s = imms & niv, rr = immr & niv, d = (s - rr) & niv;
        auto unos = [](unsigned k) { return k >= 64 ? ~0ull : (1ull << k) - 1; };
        auto rep = [&](u64 a) { a &= unos(t); for (unsigned k = t; k < 64; k *= 2) a |= a << k; return a; };
        u64 we = unos(s + 1);
        we = rr ? (we >> rr | we << (t - rr)) & unos(t) : we;
        wm = rep(we); tm = rep(unos(d + 1));
        if (!sf) wm = u32(wm), tm = u32(tm);
        return true;
    }
    float S(unsigned n) const { return como<float>(u32(v[n].d[0])); }
    double D(unsigned n) const { return como<double>(v[n].d[0]); }
    void eS(unsigned n, float f) { v[n] = {{como<u32>(f), 0}}; }
    void eD(unsigned n, double f) { v[n] = {{como<u64>(f), 0}}; }
    void comparaf(double a, double b) { const bool u = a != a || b != b; N = a < b; Z = a == b; C = !(a < b) || u; V = u; }

    bool una(u32 w, u64 aqui) {
        const unsigned d = w & 31, n = w >> 5 & 31, m = w >> 16 & 31;
        const bool sf = w >> 31;
        auto rel = [&](unsigned lo, unsigned an) { return u64(i64(u64(w) << (64 - lo - an)) >> (64 - an) << 2); };
        // --- saltos ---
        if ((w & 0x7C000000) == 0x14000000) { if (sf) x[30] = pc; pc = aqui + rel(0, 26); return true; }
        if ((w & 0xFF000010) == 0x54000000) { if (cond(w & 15)) pc = aqui + rel(5, 19); return true; }
        if ((w & 0x7E000000) == 0x34000000) { const u64 a = sf ? r(d) : u32(r(d)); if ((a != 0) == bool(w >> 24 & 1)) pc = aqui + rel(5, 19); return true; }
        if ((w & 0x7E000000) == 0x36000000) { const unsigned b = (w >> 31) << 5 | (w >> 19 & 31); if ((r(d) >> b & 1) == (w >> 24 & 1)) pc = aqui + rel(5, 14); return true; }
        if ((w & 0xFF9FFC1F) == 0xD61F0000) { const u64 a = r(n); const unsigned o = w >> 21 & 3; if (o == 1) x[30] = pc; pc = a; return true; }
        if ((w & 0xFFE0001F) == 0xD4200000) { brk(*this, w >> 5 & 0xFFFF); return true; }
        if (w == 0xD4000001 && svc) { x[0] = u64(svc(*this)); return true; }
        if ((w & 0xFFFFFFE0) == 0xD51BD040) { tls = r(d); return true; } // msr tpidr_el0
        if ((w & 0xFFFFF01F) == 0xD503201F || (w & 0xFFFFF000) == 0xD5033000) return true; // hint, barreras
        if ((w & 0xFFFFFFE0) == 0xD53BD040) { e(d, tls, true); return true; }              // mrs tpidr_el0
        if ((w & 0xFFFFFFE0) == 0xD53B4200) { e(d, u64(N) << 31 | u64(Z) << 30 | u64(C) << 29 | u64(V) << 28, true); return true; } // mrs nzcv
        if ((w & 0xFFFFFFE0) == 0xD51B4200) { const u64 q = r(d); N = q >> 31 & 1; Z = q >> 30 & 1; C = q >> 29 & 1; V = q >> 28 & 1; return true; }
        if ((w & 0xFFFFFFE0) == 0xD53B4400) { e(d, fpcr, true); return true; }             // mrs fpcr
        if ((w & 0xFFFFFFE0) == 0xD51B4400) { fpcr = r(d); return true; }                  // msr fpcr (sin efecto aquí)
        // --- inmediatos ---
        switch (w >> 23 & 0x3F) {
        case 0x20: case 0x21: { // adr, adrp
            const i64 o = i64(u64((w >> 5 & 0x7FFFF) << 2 | (w >> 29 & 3)) << 43) >> 43;
            e(d, sf ? (aqui & ~0xFFFull) + u64(o * 4096) : aqui + u64(o), true);
            return true;
        }
        case 0x22: { // sumar inmediato
            u64 b = w >> 10 & 0xFFF;
            if (w >> 22 & 1) b <<= 12;
            const bool s = w >> 29 & 1, op = w >> 30 & 1;
            const u64 q = suma(x[n], op ? ~b : b, op, sf, s);
            if (s) e(d, q, sf); else esp(d, q, sf);
            return true;
        }
        case 0x24: { // lógico inmediato
            u64 wm, tm;
            if (!mascaras(w >> 22 & 1, w >> 10 & 63, w >> 16 & 63, sf, wm, tm)) return false;
            const u64 a = sf ? r(n) : u32(r(n));
            const unsigned o = w >> 29 & 3;
            const u64 q = o == 1 ? a | wm : o == 2 ? a ^ wm : a & wm;
            if (o == 3) { N = q >> (sf ? 63 : 31) & 1; Z = !q; C = V = false; e(d, q, sf); } else esp(d, q, sf);
            return true;
        }
        case 0x25: { // movz, movn, movk
            const unsigned h = (w >> 21 & 3) * 16, o = w >> 29 & 3;
            const u64 k = u64(w >> 5 & 0xFFFF) << h;
            e(d, o == 0 ? ~k : o == 2 ? k : (r(d) & ~(0xFFFFull << h)) | k, sf);
            return true;
        }
        case 0x26: { // campos de bits
            u64 wm, tm;
            const unsigned immr = w >> 16 & 63, imms = w >> 10 & 63, o = w >> 29 & 3;
            if (!mascaras(w >> 22 & 1, imms, immr, sf, wm, tm)) return false;
            const u64 src = sf ? r(n) : u32(r(n)), dst = o == 1 ? (sf ? r(d) : u32(r(d))) : 0;
            const u64 bot = (dst & ~wm) | (desp(src, 3, immr, sf) & wm);
            const u64 top = o == 0 ? ((src >> imms & 1) ? ~0ull : 0) : dst;
            e(d, (top & ~tm) | (bot & tm), sf);
            return true;
        }
        case 0x27: { // extr
            const unsigned s = w >> 10 & 63, W = sf ? 64 : 32;
            const u64 hi = sf ? r(n) : u32(r(n)), lo = sf ? r(m) : u32(r(m));
            e(d, s ? lo >> s | hi << (W - s) : lo, sf);
            return true;
        }
        }
        // --- registros enteros ---
        if ((w & 0x1F000000) == 0x0A000000) {
            u64 b = desp(r(m), w >> 22 & 3, w >> 10 & 63, sf);
            if (w >> 21 & 1) b = ~b;
            const unsigned o = w >> 29 & 3;
            u64 q = o == 1 ? r(n) | b : o == 2 ? r(n) ^ b : r(n) & b;
            if (!sf) q = u32(q);
            if (o == 3) N = q >> (sf ? 63 : 31) & 1, Z = !q, C = V = false;
            e(d, q, sf);
            return true;
        }
        if ((w & 0x1F200000) == 0x0B000000) {
            const u64 b = desp(r(m), w >> 22 & 3, w >> 10 & 63, sf);
            const bool op = w >> 30 & 1;
            e(d, suma(r(n), op ? ~b : b, op, sf, w >> 29 & 1), sf);
            return true;
        }
        if ((w & 0x1FE00000) == 0x0B200000) {
            const u64 b = ext(r(m), w >> 13 & 7, w >> 10 & 7);
            const bool op = w >> 30 & 1, s = w >> 29 & 1;
            const u64 q = suma(x[n], op ? ~b : b, op, sf, s);
            if (s) e(d, q, sf); else esp(d, q, sf);
            return true;
        }
        if ((w & 0x1FE0FC00) == 0x1A000000) { const bool op = w >> 30 & 1; e(d, suma(r(n), op ? ~r(m) : r(m), C, sf, w >> 29 & 1), sf); return true; }
        if ((w & 0x3FE00000) == 0x3A400000) { // ccmp, ccmn
            const u64 b = (w >> 11 & 1) ? m : r(m);
            const bool op = w >> 30 & 1;
            if (cond(w >> 12 & 15)) suma(r(n), op ? ~b : b, op, sf, true);
            else N = w >> 3 & 1, Z = w >> 2 & 1, C = w >> 1 & 1, V = w & 1;
            return true;
        }
        if ((w & 0x3FE00800) == 0x1A800000) {
            u64 b = r(m);
            if (w >> 30 & 1) b = ~b;
            if (w >> 10 & 1) ++b;
            e(d, cond(w >> 12 & 15) ? r(n) : b, sf);
            return true;
        }
        if ((w & 0x7FE00000) == 0x1AC00000) {
            const unsigned o = w >> 10 & 63;
            const u64 a = sf ? r(n) : u32(r(n)), b = sf ? r(m) : u32(r(m));
            if (o == 2) e(d, b ? a / b : 0, sf);
            else if (o == 3) { if (sf) e(d, !b ? 0 : i64(b) == -1 ? 0 - a : u64(i64(a) / i64(b)), true); else e(d, !b ? 0 : i32(b) == -1 ? 0 - a : u64(i64(i32(a) / i32(b))), false); }
            else if (o >= 8 && o < 12) e(d, desp(a, o & 3, unsigned(b & (sf ? 63 : 31)), sf), sf);
            else return false;
            return true;
        }
        if ((w & 0x7FFF0000) == 0x5AC00000) {
            const u64 a = sf ? r(n) : u32(r(n));
            switch (w >> 10 & 63) {
            case 1: e(d, (a & 0xFF00FF00FF00FF00ull) >> 8 | (a & 0x00FF00FF00FF00FFull) << 8, sf); return true;
            case 2: e(d, sf ? u64(__builtin_bswap32(u32(a >> 32))) << 32 | __builtin_bswap32(u32(a)) : __builtin_bswap32(u32(a)), sf); return true;
            case 3: e(d, __builtin_bswap64(a), true); return true;
            case 4: e(d, a ? u64(__builtin_clzll(a)) - (sf ? 0 : 32) : (sf ? 64 : 32), sf); return true;
            case 0: { u64 q = 0; for (unsigned k = 0; k < (sf ? 64u : 32u); ++k) q |= (a >> k & 1) << ((sf ? 63 : 31) - k); e(d, q, sf); return true; }
            }
            return false;
        }
        if ((w & 0x1F000000) == 0x1B000000) {
            const unsigned o = w >> 21 & 7, g = w >> 10 & 31;
            const bool neg = w >> 15 & 1;
            u64 p;
            if (o == 0) p = r(n) * r(m);
            else if (o == 1) p = u64(i64(i32(r(n))) * i32(r(m)));
            else if (o == 5) p = u64(u32(r(n))) * u32(r(m));
            else if (o == 2) { e(d, u64(((__int128)i64(r(n)) * i64(r(m))) >> 64), true); return true; }
            else if (o == 6) { e(d, u64(((unsigned __int128)r(n) * r(m)) >> 64), true); return true; }
            else return false;
            e(d, neg ? r(g) - p : r(g) + p, sf);
            return true;
        }
        // --- memoria ---
        if ((w & 0xBFBF0000) == 0x0D000000 || (w & 0xBFA00000) == 0x0D800000) { // ld1/st1 de un carril, ld1r
            const unsigned q = w >> 30 & 1, op = w >> 13 & 7, s_ = w >> 12 & 1, sz = w >> 10 & 3;
            const bool L = w >> 22 & 1;
            unsigned t = 0, i = 0;
            if (op == 4 && sz == 0) t = 4, i = q << 1 | s_;
            else if (op == 4 && sz == 1) t = 8, i = q;
            else if (op == 2) t = 2, i = q << 2 | s_ << 1 | sz >> 1;
            else if (op == 6 && L) { t = 1u << sz; u8* p = mem(x[n], t); Q g{{0, 0}}; for (unsigned k = 0; k < (q ? 16u : 8u); k += t) std::memcpy(reinterpret_cast<u8*>(&g) + k, p, t); v[d] = g; ++lecturas; if (w >> 23 & 1) x[n] += m == 31 ? t : x[m]; return true; }
            else return false;
            u8 *p = mem(x[n], t), *l = reinterpret_cast<u8*>(&v[d]) + i * t;
            if (L) std::memcpy(l, p, t); else std::memcpy(p, l, t);
            ++(L ? lecturas : escrituras);
            if (w >> 23 & 1) x[n] += m == 31 ? t : x[m];
            return true;
        }
        if ((w & 0x3FA00000) == 0x08800000) { // ldar, stlr: un solo hilo
            const unsigned t = 1u << (w >> 30);
            u8* p = mem(x[n], t);
            if (w >> 22 & 1) { u64 q = 0; std::memcpy(&q, p, t); e(d, q, true); } else { const u64 q = r(d); std::memcpy(p, &q, t); }
            return true;
        }
        if ((w & 0x3A000000) == 0x28000000) return pares(w);
        if ((w & 0x3A000000) == 0x38000000) return simple(w);
        // --- decimales ---
        if ((w & 0x5F000000) == 0x1E000000 || (w & 0x5F000000) == 0x1F000000) return flotante(w);
        if ((w & 0x0E000000) == 0x0E000000) return vector(w);
        return false;
    }
    bool pares(u32 w) {
        const unsigned t = w & 31, n = w >> 5 & 31, u = w >> 10 & 31, opc = w >> 30, modo = w >> 23 & 3;
        const bool vec = w >> 26 & 1, L = w >> 22 & 1;
        const unsigned s = vec ? 4u << opc : opc == 2 ? 8 : 4;
        const i64 o = (i64(u64(w >> 15 & 127) << 57) >> 57) * i64(s);
        u64 a = x[n];
        if (modo != 1) a += u64(o);
        u8* p = mem(a, 2 * s);
        for (int k = 0; k < 2; ++k) {
            const unsigned q = k ? u : t;
            if (vec) { if (L) { v[q] = {{0, 0}}; std::memcpy(&v[q], p + s * unsigned(k), s); } else std::memcpy(p + s * unsigned(k), &v[q], s); }
            else if (L) { u64 g = 0; std::memcpy(&g, p + s * unsigned(k), s); if (opc == 1) g = u64(i64(i32(g))); e(q, g, true); }
            else { const u64 g = r(q); std::memcpy(p + s * unsigned(k), &g, s); }
        }
        ++(L ? lecturas : escrituras);
        if (modo == 1) x[n] += u64(o);
        if (modo == 3) x[n] = a;
        return true;
    }
    bool simple(u32 w) {
        const unsigned t = w & 31, n = w >> 5 & 31, opc = w >> 22 & 3;
        unsigned lt = w >> 30;
        const bool vec = w >> 26 & 1;
        if (vec && (opc & 2)) lt = 4;
        const unsigned s = 1u << lt;
        u64 a = x[n];
        bool post = false, pre = false;
        i64 o = 0;
        if (w >> 24 & 1) a += u64(w >> 10 & 0xFFF) << lt;
        else if (w >> 21 & 1) { if ((w >> 10 & 3) != 2) return false; a += ext(r(w >> 16 & 31), w >> 13 & 7, (w >> 12 & 1) ? lt : 0); }
        else {
            o = i64(u64(w >> 12 & 511) << 55) >> 55;
            const unsigned k = w >> 10 & 3;
            post = k == 1;
            pre = k == 3;
            if (!post) a += u64(o);
        }
        u8* p = mem(a, s);
        const bool L = vec ? opc & 1 : opc != 0;
        if (vec) { if (L) { v[t] = {{0, 0}}; std::memcpy(&v[t], p, s); } else std::memcpy(p, &v[t], s); }
        else if (L) {
            u64 g = 0;
            std::memcpy(&g, p, s);
            if (opc >= 2) { g = ext(g, 4 + lt, 0); if (opc == 3) g = u32(g); }
            e(t, g, true);
        } else { const u64 g = r(t); std::memcpy(p, &g, s); }
        ++(L ? lecturas : escrituras);
        if (post) x[n] += u64(o);
        if (pre) x[n] = a;
        return true;
    }
    static i64 satura(double f, bool w64) { if (f != f) return 0; if (w64) return f >= 9223372036854775808.0 ? INT64_MAX : f <= -9223372036854775808.0 ? INT64_MIN : i64(f); return f >= 2147483647.0 ? INT32_MAX : f <= -2147483648.0 ? INT32_MIN : i32(f); }
    bool flotante(u32 w) {
        const unsigned d = w & 31, n = w >> 5 & 31, m = w >> 16 & 31, ty = w >> 22 & 3;
        const bool dob = ty == 1, sf = w >> 31;
        if (ty == 2 && !(w >> 24 & 1)) { if ((w & 0xFFFFFC00) == 0x9EAE0000) { e(d, v[n].d[1], true); return true; } return false; }
        if (w >> 24 & 1) { // fmadd...
            const unsigned g = w >> 10 & 31;
            const bool o1 = w >> 21 & 1, o0 = w >> 15 & 1;
            if (dob) eD(d, std::fma(o1 != o0 ? -D(n) : D(n), D(m), o1 ? -D(g) : D(g)));
            else eS(d, std::fmaf(o1 != o0 ? -S(n) : S(n), S(m), o1 ? -S(g) : S(g)));
            return true;
        }
        if (!(w >> 21 & 1)) return false;
        const unsigned k = w >> 10 & 63;
        if (k == 0) { // con enteros
            switch (w >> 16 & 31) {
            case 6: if (sf) e(d, v[n].d[0], true); else e(d, u32(v[n].d[0]), false); return true;
            case 7: v[d] = {{sf ? r(n) : u32(r(n)), 0}}; return true;
            case 2: { const double q = sf ? double(i64(r(n))) : double(i32(r(n))); if (dob) eD(d, q); else eS(d, sf ? float(i64(r(n))) : float(i32(r(n)))); return true; }
            case 3: { if (dob) eD(d, sf ? double(r(n)) : double(u32(r(n)))); else eS(d, sf ? float(r(n)) : float(u32(r(n)))); return true; }
            case 24: e(d, u64(satura(dob ? D(n) : S(n), sf)), sf); return true;
            case 0: e(d, u64(satura(std::nearbyint(dob ? D(n) : double(S(n))), sf)), sf); return true;
            case 25: { const double q = dob ? D(n) : S(n); e(d, q != q || q <= 0 ? 0 : q >= 4294967295.0 && !sf ? 0xFFFFFFFFu : u64(q), sf); return true; }
            }
            return false;
        }
        if ((k & 15) == 8) { const bool cero = w >> 3 & 1; if (dob) comparaf(D(n), cero ? 0 : D(m)); else comparaf(S(n), cero ? 0 : S(m)); return true; }
        if ((k & 7) == 4) { // fmov inmediato
            const unsigned i = w >> 13 & 255;
            const double q = (i & 128 ? -1.0 : 1.0) * (16 + (i & 15)) / 16.0 * std::ldexp(1.0, int((i >> 4 & 7) ^ 4) - 3);
            if (dob) eD(d, q); else eS(d, float(q));
            return true;
        }
        if ((k & 31) == 16) {
            switch (w >> 15 & 63) {
            case 0: v[d] = {{dob ? v[n].d[0] : u32(v[n].d[0]), 0}}; return true;
            case 1: v[d] = {{dob ? v[n].d[0] & ~(1ull << 63) : u32(v[n].d[0]) & 0x7FFFFFFF, 0}}; return true;
            case 2: v[d] = {{dob ? v[n].d[0] ^ (1ull << 63) : u32(v[n].d[0]) ^ 0x80000000u, 0}}; return true;
            case 3: if (dob) eD(d, std::sqrt(D(n))); else eS(d, std::sqrt(S(n))); return true;
            case 4: eS(d, float(D(n))); return true;
            case 5: eD(d, double(S(n))); return true;
            }
            return false;
        }
        if ((k & 3) == 2) {
            const unsigned o = w >> 12 & 15;
            auto op = [&](auto a, auto b) { return o == 0 ? a * b : o == 1 ? a / b : o == 2 ? a + b : o == 3 ? a - b : o == 8 ? -(a * b) : a; };
            if (o > 3 && o != 8) return false;
            if (dob) eD(d, op(D(n), D(m))); else eS(d, op(S(n), S(m)));
            return true;
        }
        if ((k & 3) == 3) { v[d] = {{cond(w >> 12 & 15) ? (dob ? v[n].d[0] : u32(v[n].d[0])) : (dob ? v[m].d[0] : u32(v[m].d[0])), 0}}; return true; }
        if ((k & 3) == 1) { if (cond(w >> 12 & 15)) { if (dob) comparaf(D(n), D(m)); else comparaf(S(n), S(m)); } else N = w >> 3 & 1, Z = w >> 2 & 1, C = w >> 1 & 1, V = w & 1; return true; }
        return false;
    }
    float ca(unsigned n, unsigned i) const { float f; std::memcpy(&f, reinterpret_cast<const u8*>(&v[n]) + 4 * i, 4); return f; }
    bool vector(u32 w) {
        const unsigned d = w & 31, n = w >> 5 & 31, m = w >> 16 & 31;
        const bool q = w >> 30 & 1;
        const unsigned nc = q ? 4 : 2;
        auto carril = [&](auto f) { Q r_{{0, 0}}; for (unsigned k = 0; k < nc; ++k) { const auto g = f(k); std::memcpy(reinterpret_cast<u8*>(&r_) + 4 * k, &g, 4); } v[d] = r_; return true; };
        auto pal = [&](unsigned g, unsigned k) { return como<u32>(ca(g, k)); };
        if ((w & 0xFFE0FC00) == 0x7EE08C00) { v[d] = {{v[n].d[0] == v[m].d[0] ? ~0ull : 0, 0}}; return true; }                    // cmeq d
        if ((w & 0xFFE0FC00) == 0x5EE08C00) { v[d] = {{(v[n].d[0] & v[m].d[0]) ? ~0ull : 0, 0}}; return true; }                   // cmtst d
        if ((w & 0xFFE0FC00) == 0x5EE08400) { v[d] = {{v[n].d[0] + v[m].d[0], 0}}; return true; }                                 // add d
        if ((w & 0xFFE0FC00) == 0x7EE03400) { v[d] = {{v[n].d[0] > v[m].d[0] ? ~0ull : 0, 0}}; return true; }                     // cmhi d
        if ((w & 0xFFFFFC00) == 0x5EE09800) { v[d] = {{v[n].d[0] == 0 ? ~0ull : 0, 0}}; return true; }                            // cmeq d, #0
        if ((w & 0xFFE0FC00) == 0x7EE0E400) { v[d] = {{D(n) > D(m) ? ~0ull : 0, 0}}; return true; }                               // fcmgt d
        if ((w & 0xFFC0FC00) == 0x7F400400) { v[d] = {{v[n].d[0] >> (64 - (w >> 16 & 63)) % 64, 0}}; return true; }               // ushr d
        if ((w & 0xFFC0FC00) == 0x5F405400) { v[d] = {{v[n].d[0] << (w >> 16 & 63), 0}}; return true; }                           // shl d
        if ((w & 0xBFE0FC00) == 0x0E601C00) return carril([&](unsigned k) { return pal(n, k) & ~pal(m, k); });                    // bic
        if ((w & 0xBFE0FC00) == 0x0EE01C00) return carril([&](unsigned k) { return pal(n, k) | ~pal(m, k); });                    // orn
        switch (w & 0xBFE0FC00) {
        case 0x0E20D400: return carril([&](unsigned k) { return ca(n, k) + ca(m, k); });
        case 0x0EA0D400: return carril([&](unsigned k) { return ca(n, k) - ca(m, k); });
        case 0x2E20DC00: return carril([&](unsigned k) { return ca(n, k) * ca(m, k); });
        case 0x0E20C400: return carril([&](unsigned k) { const float a = ca(n, k), b = ca(m, k); return a != a ? b : b != b ? a : a > b ? a : b; }); // fmaxnm
        case 0x2E20FC00: return carril([&](unsigned k) { return ca(n, k) / ca(m, k); });
        case 0x0E20CC00: return carril([&](unsigned k) { return std::fmaf(ca(n, k), ca(m, k), ca(d, k)); });
        case 0x0EA0CC00: return carril([&](unsigned k) { return std::fmaf(-ca(n, k), ca(m, k), ca(d, k)); });
        case 0x0E803800: return carril([&](unsigned k) { return pal(k & 1 ? m : n, k / 2); });
        case 0x0E807800: return carril([&](unsigned k) { return pal(k & 1 ? m : n, nc / 2 + k / 2); });
        case 0x0EA01C00: return carril([&](unsigned k) { return pal(n, k) | pal(m, k); });
        case 0x0E201C00: return carril([&](unsigned k) { return pal(n, k) & pal(m, k); });
        case 0x2E201C00: return carril([&](unsigned k) { return pal(n, k) ^ pal(m, k); });
        case 0x2E601C00: return carril([&](unsigned k) { return (pal(n, k) & pal(d, k)) | (pal(m, k) & ~pal(d, k)); });
        case 0x2EA01C00: return carril([&](unsigned k) { return (pal(n, k) & pal(m, k)) | (pal(d, k) & ~pal(m, k)); });
        case 0x2EE01C00: return carril([&](unsigned k) { return (pal(n, k) & ~pal(m, k)) | (pal(d, k) & pal(m, k)); });
        }
        switch (w & 0xBFFFFC00) {
        case 0x2EA0F800: return carril([&](unsigned k) { return pal(n, k) ^ 0x80000000u; });
        case 0x0EA0F800: return carril([&](unsigned k) { return pal(n, k) & 0x7FFFFFFFu; });
        case 0x2EA0C800: return carril([&](unsigned k) { return ca(n, k) >= 0 ? ~0u : 0u; });
        case 0x2E200800: return carril([&](unsigned k) { return __builtin_bswap32(pal(n, k)); });
        case 0x0E200800: return carril([&](unsigned k) { return __builtin_bswap32(pal(n, k ^ 1)); });
        case 0x0EA00800: return carril([&](unsigned k) { return pal(n, k ^ 1); });
        case 0x0E201800: return carril([&](unsigned k) { const u32 g = pal(n, k); return (g & 0x00FF00FFu) << 8 | (g >> 8 & 0x00FF00FFu); }); // rev16
        case 0x2E21D800: return carril([&](unsigned k) { return float(pal(n, k)); });
        case 0x0E21D800: return carril([&](unsigned k) { return float(i32(pal(n, k))); });
        case 0x2EA1B800: return carril([&](unsigned k) { const double g = ca(n, k); return g != g || g <= 0 ? 0u : g >= 4294967295.0 ? ~0u : u32(g); });
        case 0x0EA1B800: return carril([&](unsigned k) { return i32(satura(ca(n, k), false)); });
        case 0x2E614800: case 0x0E614800: case 0x2E214800: case 0x0E214800: { // uqxtn, sqxtn
            if (q) return false;
            const bool sin = w >> 29 & 1, a8 = !(w >> 22 & 1);
            const u8* o = reinterpret_cast<const u8*>(&v[n]);
            u8 g[8] = {};
            for (unsigned k = 0; k < (a8 ? 8u : 4u); ++k) {
                i64 x_;
                if (a8) { u16 t; std::memcpy(&t, o + 2 * k, 2); x_ = sin ? i64(t) : i64(int16_t(t)); } else { u32 t; std::memcpy(&t, o + 4 * k, 4); x_ = sin ? i64(t) : i64(i32(t)); }
                const i64 lo = sin ? 0 : a8 ? -128 : -32768, hi = sin ? (a8 ? 255 : 65535) : (a8 ? 127 : 32767);
                x_ = x_ < lo ? lo : x_ > hi ? hi : x_;
                if (a8) g[k] = u8(x_); else { const u16 t = u16(x_); std::memcpy(g + 2 * k, &t, 2); }
            }
            v[d] = {{0, 0}};
            std::memcpy(&v[d], g, 8);
            return true;
        }
        case 0x2F08A400: case 0x0F08A400: case 0x2F10A400: case 0x0F10A400: { // ushll, sshll de 0
            if (q) return false;
            const bool sin = w >> 29 & 1, a8 = w >> 19 & 1;
            u8 o[8], g[16];
            std::memcpy(o, &v[n], 8);
            for (unsigned k = 0; k < (a8 ? 8u : 4u); ++k) {
                if (a8) { const u16 t = sin ? u16(o[k]) : u16(int16_t(int8_t(o[k]))); std::memcpy(g + 2 * k, &t, 2); }
                else { u16 t; std::memcpy(&t, o + 2 * k, 2); const u32 z_ = sin ? u32(t) : u32(i32(int16_t(t))); std::memcpy(g + 4 * k, &z_, 4); }
            }
            std::memcpy(&v[d], g, 16);
            return true;
        }
        case 0x0E617800: { const double a = ca(n, q ? 2 : 0), b = ca(n, q ? 3 : 1); v[d] = {{como<u64>(a), como<u64>(b)}}; return true; }
        case 0x0E616800: { const float a = float(como<double>(v[n].d[0])), b = float(como<double>(v[n].d[1])); const u64 k = u64(como<u32>(b)) << 32 | como<u32>(a); if (q) v[d].d[1] = k; else v[d] = {{k, 0}}; return true; }
        }
        if ((w & 0xBFC0F400) == 0x0F809000 || (w & 0xBFC0F400) == 0x0F801000) {
            const unsigned i = (w >> 11 & 1) << 1 | (w >> 21 & 1), g = w >> 16 & 31;
            const bool suma_ = !(w & 0x8000);
            const float c = ca(g, i);
            return carril([&](unsigned k) { return suma_ ? std::fmaf(ca(n, k), c, ca(d, k)) : ca(n, k) * c; });
        }
        if ((w & 0xBFE0FC00) == 0x0E000400 || (w & 0xFFE0FC00) == 0x5E000400) { // dup
            const unsigned i = w >> 16 & 31;
            const bool esc = w >> 28 & 1;
            if ((i & 7) == 4) { const u32 k = pal(n, i >> 3); if (esc) v[d] = {{k, 0}}; else return carril([&](unsigned) { return k; }); return true; }
            if ((i & 15) == 8) { const u64 k = v[n].d[i >> 4]; v[d] = {{k, esc ? 0 : k}}; return true; }
            return false;
        }
        if ((w & 0xBFE0FC00) == 0x0E000C00) { const unsigned i = w >> 16 & 31; if ((i & 15) == 8) { v[d] = {{r(n), r(n)}}; return true; } if ((i & 7) == 4) { const u32 k = u32(r(n)); return carril([&](unsigned) { return k; }); } return false; }
        if ((w & 0xFFE08400) == 0x6E000400) { // ins
            const unsigned i = w >> 16 & 31, j = w >> 11 & 15;
            if ((i & 7) == 4) { const u32 k = pal(n, j >> 2); std::memcpy(reinterpret_cast<u8*>(&v[d]) + 4 * (i >> 3), &k, 4); return true; }
            if ((i & 15) == 8) { v[d].d[i >> 4] = v[n].d[j >> 3]; return true; }
            return false;
        }
        if ((w & 0xFFE0FC00) == 0x4E001C00) { const unsigned i = w >> 16 & 31; if ((i & 7) == 4) { const u32 k = u32(r(n)); std::memcpy(reinterpret_cast<u8*>(&v[d]) + 4 * (i >> 3), &k, 4); return true; } if ((i & 15) == 8) { v[d].d[i >> 4] = r(n); return true; } return false; }
        if ((w & 0xBFE0FC00) == 0x0E003C00) { const unsigned i = w >> 16 & 31; if ((i & 7) == 4) { e(d, pal(n, i >> 3), q); return true; } if ((i & 15) == 8) { e(d, v[n].d[i >> 4], true); return true; } return false; }
        if ((w & 0xBFE08400) == 0x2E000000) { // ext
            const unsigned i = w >> 11 & 15, t = q ? 16 : 8;
            u8 b[32];
            std::memcpy(b, &v[n], t);
            std::memcpy(b + t, &v[m], t);
            Q g{{0, 0}};
            std::memcpy(&g, b + i, t);
            v[d] = g;
            return true;
        }
        if ((w & 0xBFE0FC00) == 0x0F205400) { const unsigned h = (w >> 16 & 31); return carril([&](unsigned k) { return pal(n, k) << h; }); } // shl
        if ((w & 0x9FF80400) == 0x0F000400) { // movi, mvni y parecidas
            const unsigned op = w >> 29 & 1, cm = w >> 12 & 15, i = (w >> 11 & 0xE0) | (w >> 5 & 31);
            u64 k;
            if (cm < 8 && !(cm & 1)) { k = u64(i) << (cm / 2 * 8); if (op) k = ~k & 0xFFFFFFFF; k |= k << 32; }
            else if (cm == 14 && !op) k = i * 0x0101010101010101ull;
            else if (cm == 14) { k = 0; for (int b = 0; b < 8; ++b) if (i >> b & 1) k |= 0xFFull << 8 * b; }
            else if (cm == 15 && !op) { const float f = float((i & 128 ? -1.0 : 1.0) * (16 + (i & 15)) / 16.0 * std::ldexp(1.0, int((i >> 4 & 7) ^ 4) - 3)); k = como<u32>(f); k |= k << 32; }
            else return false;
            v[d] = {{k, q ? k : 0}};
            return true;
        }
        return false;
    }
};
} // namespace emu
