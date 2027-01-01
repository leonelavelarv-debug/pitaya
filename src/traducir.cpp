// Traducción de PowerPC a ARM64 con registros fijos: cada registro del juego vive siempre en el mismo
// registro del procesador, así que llamar y volver no cuesta guardados. Los decimales cambian de forma
// (simple, pareja o doble) dentro de cada función y se normalizan solo donde alguien más los va a leer.
#include "traducir.hpp"
#include "../rt/pitaya_rt.h"
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <mutex>
#include <thread>

namespace pit {

const char* const kExt[S_FIJOS] = {"pit_s_leer", "pit_s_escribir", "pit_s_psq_l", "pit_s_psq_st", "pit_s_frsqrte",
                                   "pit_s_fres", "pit_s_interp", "pit_s_interp_e", "pit_s_hle", "pit_s_lento", "pit_s_cola1", "pit_s_cola2", "pit_s_cola4", "pit_s_guardar1", "pit_s_guardar2", "pit_s_guardar4", "pit_indirecto"};
namespace {

// Reparto de registros.
enum : unsigned { rR1 = 11, rCR = 12, rCTR = 13, rLR = 14, rCA = 15, T0 = 16, T1 = 17, T2 = 18, T3 = 29, rCTX = 28 };
constexpr int kG[32] = {8, 11, -1, 0, 1, 2, 3, 4, 5, 6, 7, 9, 10, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 19, 20, 21, 22, 23, 24, 25, 26, 27};
constexpr int kF[32] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, -1, -1, -1, -1, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27};

struct Vivos { // lo que alguien leerá: bits de CR, ps0, ps1 y el acarreo
    uint32_t cr = 0, f0 = 0, f1 = 0;
    bool ca = false;
    Vivos& operator|=(const Vivos& o) { cr |= o.cr; f0 |= o.f0; f1 |= o.f1; ca |= o.ca; return *this; }
    bool operator!=(const Vivos& o) const { return cr != o.cr || f0 != o.f0 || f1 != o.f1 || ca != o.ca; }
};
Vivos operator|(Vivos a, const Vivos& b) { return a |= b; }
Vivos sin(Vivos a, const Vivos& b) { a.cr &= ~b.cr; a.f0 &= ~b.f0; a.f1 &= ~b.f1; a.ca = a.ca && !b.ca; return a; }
Vivos y(Vivos a, const Vivos& b) { a.cr &= b.cr; a.f0 &= b.f0; a.f1 &= b.f1; a.ca = a.ca && b.ca; return a; }

constexpr uint32_t kFijosF = 0xFFFFC000u, kFijosCR = 0x00FFF000u;
const Vivos kTodo{~0u, ~0u, ~0u, true};
const Vivos kArg{kFijosCR | 0x02000000u, kFijosF | 0x3FFEu, kFijosF | 0x3FFEu, false}; // CR6: llamadas con argumentos variables
const Vivos kRet{kFijosCR, kFijosF | 0x1Eu, kFijosF | 0x1Eu, false};
const Vivos kVolatil{~kFijosCR, ~kFijosF, ~kFijosF, true};

uint32_t crb(unsigned i) { return 0x80000000u >> i; }
uint32_t crf(unsigned f) { return 0xF0000000u >> 4 * f; }

struct Efecto { Vivos usa, pone; bool raro = false, entero = false; };

Efecto efecto(const Ins& i) {
    Efecto e;
    const uint32_t D = 1u << i.d(), A = 1u << i.a(), B = 1u << i.b(), C = 1u << i.c();
    auto rc = [&] { if (i.rc()) e.pone.cr |= crf(0); };
    auto ps = [&](uint32_t u0, uint32_t u1) { e.usa.f0 |= u0; e.usa.f1 |= u1; e.pone.f0 |= D; e.pone.f1 |= D; };
    auto raro = [&](bool ent) { e.raro = true; e.entero = ent; e.usa.cr = ~0u; e.usa.ca = true; if (!ent) e.usa.f0 = e.usa.f1 = ~0u; };
    switch (i.op) {
    case Op::addic: case Op::subfic: e.pone.ca = true; break;
    case Op::addic_: e.pone.ca = true; e.pone.cr = crf(0); break;
    case Op::andi_: case Op::andis_: e.pone.cr = crf(0); break;
    case Op::add: case Op::subf: case Op::neg: case Op::mullw: case Op::divw: case Op::divwu:
        if (i.oe()) raro(true);
        rc();
        break;
    case Op::addc: case Op::subfc:
        if (i.oe()) raro(true);
        e.pone.ca = true;
        rc();
        break;
    case Op::adde: case Op::addze: case Op::addme: case Op::subfe: case Op::subfze: case Op::subfme:
        if (i.oe()) raro(true);
        e.usa.ca = e.pone.ca = true;
        rc();
        break;
    case Op::sraw: case Op::srawi: e.pone.ca = true; rc(); break;
    case Op::mulhw: case Op::mulhwu: case Op::and_: case Op::andc: case Op::or_: case Op::orc: case Op::xor_: case Op::nand: case Op::nor: case Op::eqv:
    case Op::extsb: case Op::extsh: case Op::cntlzw: case Op::slw: case Op::srw: case Op::rlwinm: case Op::rlwimi: case Op::rlwnm: rc(); break;
    case Op::cmpi: case Op::cmpli: case Op::cmp: case Op::cmpl: e.pone.cr = crf(i.crfd()); break;
    case Op::bc: case Op::bclr: case Op::bcctr: if (!(i.bo() & 16)) e.usa.cr = crb(i.bi()); break;
    case Op::creqv: case Op::crxor: if (i.a() == i.b()) { e.pone.cr = crb(i.d()); break; } [[fallthrough]];
    case Op::crand: case Op::crandc: case Op::crnand: case Op::crnor: case Op::cror: case Op::crorc:
        e.usa.cr = crb(i.a()) | crb(i.b());
        e.pone.cr = crb(i.d());
        break;
    case Op::mcrf: e.usa.cr = crf(i.crfs()); e.pone.cr = crf(i.crfd()); break;
    case Op::mfcr: e.usa.cr = ~0u; break;
    case Op::mtcrf: for (unsigned k = 0; k < 8; ++k) if (i.w >> (19 - k) & 1) e.pone.cr |= crf(k); break;
    case Op::mfspr:
        if (i.spr() == 1) e.usa.ca = true;
        else if (!(i.spr() == 8 || i.spr() == 9 || (i.spr() >= 912 && i.spr() < 920))) raro(true);
        break;
    case Op::mtspr:
        if (i.spr() == 1) e.pone.ca = true;
        else if (!(i.spr() == 8 || i.spr() == 9 || (i.spr() >= 912 && i.spr() < 920))) raro(true);
        break;
    case Op::lfs: case Op::lfsu: case Op::lfsx: case Op::lfsux: ps(0, 0); break;
    case Op::lfd: case Op::lfdu: case Op::lfdx: case Op::lfdux: e.pone.f0 = D; break;
    case Op::stfs: case Op::stfsu: case Op::stfsx: case Op::stfsux: case Op::stfd: case Op::stfdu: case Op::stfdx: case Op::stfdux: case Op::stfiwx: e.usa.f0 = D; break;
    case Op::psq_l: case Op::psq_lu: case Op::psq_lx: case Op::psq_lux: ps(0, 0); break;
    case Op::psq_st: case Op::psq_stu: e.usa.f0 = D; if (!i.psq_w()) e.usa.f1 = D; break;
    case Op::psq_stx: case Op::psq_stux: e.usa.f0 = D; if (!i.psqx_w()) e.usa.f1 = D; break;
    case Op::fadds: case Op::fsubs: case Op::fdivs: if (i.rc()) raro(false); ps(A | B, 0); break;
    case Op::fmuls: if (i.rc()) raro(false); ps(A | C, 0); break;
    case Op::fmadds: case Op::fmsubs: case Op::fnmadds: case Op::fnmsubs: if (i.rc()) raro(false); ps(A | B | C, 0); break;
    case Op::fres: case Op::frsp: if (i.rc()) raro(false); ps(B, 0); break;
    case Op::fadd: case Op::fsub: case Op::fdiv: if (i.rc()) raro(false); e.usa.f0 |= A | B; e.pone.f0 = D; break;
    case Op::fmul: if (i.rc()) raro(false); e.usa.f0 |= A | C; e.pone.f0 = D; break;
    case Op::fmadd: case Op::fmsub: case Op::fnmadd: case Op::fnmsub: case Op::fsel: if (i.rc()) raro(false); e.usa.f0 |= A | B | C; e.pone.f0 = D; break;
    case Op::frsqrte: case Op::fctiw: case Op::fctiwz: case Op::fmr: case Op::fneg: case Op::fabs_: case Op::fnabs:
        if (i.rc()) raro(false);
        e.usa.f0 |= B;
        e.pone.f0 = D;
        break;
    case Op::fcmpu: case Op::fcmpo: case Op::ps_cmpu0: case Op::ps_cmpo0: e.usa.f0 = A | B; e.pone.cr = crf(i.crfd()); break;
    case Op::ps_cmpu1: case Op::ps_cmpo1: e.usa.f1 = A | B; e.pone.cr = crf(i.crfd()); break;
    case Op::ps_add: case Op::ps_sub: case Op::ps_div: if (i.rc()) raro(false); ps(A | B, A | B); break;
    case Op::ps_mul: if (i.rc()) raro(false); ps(A | C, A | C); break;
    case Op::ps_muls0: if (i.rc()) raro(false); ps(A | C, A); break;
    case Op::ps_muls1: if (i.rc()) raro(false); ps(A, A | C); break;
    case Op::ps_madd: case Op::ps_msub: case Op::ps_nmadd: case Op::ps_nmsub: case Op::ps_sel: if (i.rc()) raro(false); ps(A | B | C, A | B | C); break;
    case Op::ps_madds0: if (i.rc()) raro(false); ps(A | B | C, A | B); break;
    case Op::ps_madds1: if (i.rc()) raro(false); ps(A | B, A | B | C); break;
    case Op::ps_sum0: if (i.rc()) raro(false); ps(A, B | C); break;
    case Op::ps_sum1: if (i.rc()) raro(false); ps(A | C, B); break;
    case Op::ps_neg: case Op::ps_abs: case Op::ps_nabs: case Op::ps_mr: if (i.rc()) raro(false); ps(B, B); break;
    case Op::ps_merge00: if (i.rc()) raro(false); ps(A | B, 0); break;
    case Op::ps_merge01: if (i.rc()) raro(false); ps(A, B); break;
    case Op::ps_merge10: if (i.rc()) raro(false); ps(B, A); break;
    case Op::ps_merge11: if (i.rc()) raro(false); ps(0, A | B); break;
    case Op::ps_res: case Op::ps_rsqrte: case Op::mffs: case Op::mtfsf: raro(false); break;
    case Op::mtfsfi: case Op::mtfsb0: case Op::mtfsb1: case Op::mcrfs: case Op::mcrxr: case Op::lswi: case Op::lswx: case Op::stswi: case Op::stswx: case Op::stwcx:
    case Op::sc: case Op::rfi: case Op::tw: case Op::twi: case Op::mftb: case Op::mfmsr: case Op::mtmsr: case Op::mfsr: case Op::mtsr: case Op::mfsrin: case Op::mtsrin:
    case Op::dcbz_l: raro(true); break;
    case Op::malo: raro(false); break;
    default: break;
    }
    if (e.raro) e.pone = Vivos{}; // puede no escribir todo: nada se da por muerto
    return e;
}

enum Forma : uint8_t { DOBLE, SIMPLE, PAREJA }; // SIMPLE: ps0 en la vista s, y ps1 igual si alguien lo lee
enum Tipo : uint8_t { CON_SIGNO, SIN_SIGNO, DECIMAL };

struct Estado {
    Forma f[32] = {};
    uint32_t real = 0;    // registros que ya llevan sumada la base (o siempre, con base 0)
    uint32_t ram = 0;     // punteros que ya se sabe que no son de los registros de la Wii
    uint32_t uno = 0;     // decimales en doble cuyo ps0 cabe justo en simple
    uint32_t sabido = 0;  // valor conocido en k[]
    uint32_t flojo = 0;   // conocido y todavía sin escribir en su registro
    uint32_t k[32] = {};
    int8_t nz = -1;       // campo de CR que está en los indicadores
    Tipo tipo = CON_SIGNO;
    bool pend = false;    // ese campo aún no está en rCR
    bool visto = false;
    bool operator==(const Estado& o) const {
        if (real != o.real || ram != o.ram || uno != o.uno || sabido != o.sabido || flojo != o.flojo || nz != o.nz || pend != o.pend || (nz >= 0 && tipo != o.tipo) || visto != o.visto) return false;
        for (int r = 0; r < 32; ++r) if (f[r] != o.f[r] || ((sabido >> r & 1) && k[r] != o.k[r])) return false;
        return true;
    }
};

struct Bloque {
    uint32_t ini = 0, fin = 0; // índices de instrucción
    std::vector<int> sig;
    int antes = 0; // cuántos llegan aquí
    Vivos entra, sale;
    Estado st;
};

struct Analisis {
    std::vector<Ins> in;
    std::vector<Bloque> bl;
    std::map<uint32_t, int> donde; // índice de instrucción → bloque
    bool llama = false;
};

class Programa {
public:
    const Imagen& im;
    const std::vector<Funcion>& fs;
    const Ajustes& aj;
    const Opciones& op;
    std::map<uint32_t, int> idx;
    std::vector<Analisis> an;
    std::vector<Vivos> entra, sale;
    std::vector<std::string> hle;
    std::map<std::string, int> hle_idx;
    Programa(const Imagen& i, const std::vector<Funcion>& f, const Ajustes& a, const Opciones& o) : im(i), fs(f), aj(a), op(o) {
        for (size_t k = 0; k < f.size(); ++k) idx[f[k].ini] = int(k);
        for (auto* q : {&a.hle, &a.directa}) for (auto& h : *q) if (!hle_idx.count(h.second)) hle_idx[h.second] = int(hle.size()), hle.push_back(h.second);
    }
    int func(uint32_t d) const { auto it = idx.find(d); return it == idx.end() ? -1 : it->second; }
    bool ajena(int f) const { return f < 0 || aj.ajena(fs[size_t(f)].ini); } // no se sabe qué hará
    void analizar(size_t n);
    bool vida(size_t n);
    Vivos transferir(size_t n, const Ins& i, uint32_t pc, Vivos v, bool propaga);
    void todo_vida();
};

void Programa::analizar(size_t n) {
    const Funcion& f = fs[n];
    Analisis& a = an[n];
    const uint32_t N = (f.fin - f.ini) / 4;
    a.in.resize(N);
    std::vector<bool> ini(N + 1);
    ini[0] = true;
    for (uint32_t t : f.tabla) ini[(t - f.ini) / 4] = true;
    for (uint32_t k = 0; k < N; ++k) {
        const uint32_t pc = f.ini + 4 * k;
        const Ins i = a.in[k] = decodificar(im.palabra(pc));
        const bool salta = i.op == Op::b || i.op == Op::bc || i.op == Op::bclr || i.op == Op::bcctr;
        if (salta && i.lk()) a.llama = true;
        if (salta && !i.lk()) ini[k + 1] = true;
        if ((i.op == Op::b || i.op == Op::bc) && !i.lk()) {
            const uint32_t d = i.destino(pc);
            if (d >= f.ini && d < f.fin) ini[(d - f.ini) / 4] = true;
        }
        if (i.op == Op::rfi || i.op == Op::sc) a.llama = true;
    }
    for (uint32_t k = 0; k < N;) {
        Bloque b;
        b.ini = k++;
        while (k < N && !ini[k]) ++k;
        b.fin = k;
        a.donde[b.ini] = int(a.bl.size());
        a.bl.push_back(b);
    }
    a.bl[0].antes = 1;
    for (size_t q = 0; q < a.bl.size(); ++q) {
        Bloque& b = a.bl[q];
        const Ins i = a.in[b.fin - 1];
        const uint32_t pc = f.ini + 4 * (b.fin - 1);
        bool cae = true;
        auto a_ = [&](uint32_t d) {
            if (d < f.ini || d >= f.fin) return;
            const int t = a.donde.at((d - f.ini) / 4);
            b.sig.push_back(t);
            ++a.bl[size_t(t)].antes;
        };
        if (i.op == Op::b && !i.lk()) { a_(i.destino(pc)); cae = false; }
        if (i.op == Op::bc && !i.lk()) { a_(i.destino(pc)); cae = (i.bo() & 0x14) != 0x14; }
        if (i.op == Op::bclr && !i.lk()) cae = (i.bo() & 0x14) != 0x14;
        if (i.op == Op::bcctr && !i.lk()) {
            cae = (i.bo() & 0x14) != 0x14;
            for (uint32_t t : f.tabla) a_(t);
            for (uint32_t t : f.tabla) ++a.bl[size_t(a.donde.at((t - f.ini) / 4))].antes; // siempre en forma normal
        }
        if (i.op == Op::rfi) cae = false;
        if (cae && b.fin < N) a_(f.ini + 4 * b.fin);
    }
}

// Qué está vivo antes de una instrucción.
Vivos Programa::transferir(size_t n, const Ins& i, uint32_t pc, Vivos v, bool propaga) {
    const Funcion& f = fs[n];
    const Efecto e = efecto(i);
    auto fuera = [&](uint32_t d, bool llamada) { // llamada o salto a otra función
        const int t = func(d);
        if (!llamada) {
            if (ajena(t)) return kArg | sale[n];
            if (propaga) sale[size_t(t)] |= sale[n];
            return entra[size_t(t)];
        }
        const Vivos raros = y(sin(v, kRet), kVolatil); // lo que no debería esperarse de una llamada
        Vivos r = sin(v, kVolatil) | raros;
        if (ajena(t)) return r | kArg;
        if (propaga) sale[size_t(t)] |= raros;
        return r | entra[size_t(t)];
    };
    const bool cond = i.op != Op::b && !(i.bo() & 16);
    Vivos r = v;
    switch (i.op) {
    case Op::b: case Op::bc: {
        const uint32_t d = i.destino(pc);
        if (i.lk()) r = fuera(d, true);
        else if (d < f.ini || d >= f.fin) r = fuera(d, false);
        else return v | e.usa;
        if (i.op == Op::bc && (i.bo() & 0x14) != 0x14) r |= v;
        return r | e.usa;
    }
    case Op::bclr: case Op::bcctr:
        if (i.lk()) r = sin(v, kVolatil) | y(sin(v, kRet), kVolatil) | kArg;
        else if (i.op == Op::bclr) r = sale[n];
        else if (f.tabla.empty()) r = kArg | sale[n];
        else r = v | kArg | sale[n];
        if (cond || !(i.bo() & 4)) r |= v;
        return r | e.usa;
    case Op::rfi: return kTodo;
    case Op::sc: return v | kTodo;
    default: return sin(v, e.pone) | e.usa;
    }
}

bool Programa::vida(size_t n) {
    Analisis& a = an[n];
    const Funcion& f = fs[n];
    const Vivos antes = entra[n];
    for (bool cambio = true; cambio;) {
        cambio = false;
        for (size_t q = a.bl.size(); q-- > 0;) {
            Bloque& b = a.bl[q];
            Vivos v;
            for (int s : b.sig) v |= a.bl[size_t(s)].entra;
            const Ins u = a.in[b.fin - 1];
            const bool acaba = (u.op == Op::b && !u.lk()) || ((u.op == Op::bc || u.op == Op::bclr || u.op == Op::bcctr) && !u.lk() && (u.bo() & 0x14) == 0x14) || u.op == Op::rfi;
            if (!acaba && b.fin == a.in.size()) { // sigue en la función de al lado
                const int t = func(f.fin);
                v |= ajena(t) ? kArg | sale[n] : entra[size_t(t)];
                if (t >= 0) sale[size_t(t)] |= sale[n];
            }
            b.sale = v;
            for (uint32_t k = b.fin; k-- > b.ini;) v = transferir(n, a.in[k], f.ini + 4 * k, v, true);
            if (v != b.entra) b.entra = v, cambio = true;
        }
    }
    entra[n] = a.bl[0].entra;
    return entra[n] != antes;
}

void Programa::todo_vida() {
    const size_t N = fs.size();
    an.resize(N);
    entra.resize(N);
    sale.assign(N, kRet);
    for (size_t k = 0; k < N; ++k) {
        if (aj.exacta.count(fs[k].ini)) sale[k] = kTodo;
        analizar(k);
    }
    std::vector<Vivos> s0;
    for (bool cambio = true; cambio;) {
        s0 = sale;
        cambio = false;
        for (size_t k = N; k-- > 0;) cambio |= vida(k);
        for (size_t k = 0; k < N && !cambio; ++k) cambio = s0[k] != sale[k];
    }
}

struct Cuenta { uint64_t nativas = 0, interpretadas = 0; std::map<std::string, uint64_t> raras; std::vector<std::pair<uint32_t, uint32_t>> malas; };

class Traductor {
public:
    Traductor(Programa& p, size_t n, Cuenta& c) : P(p), op(p.op), n_(n), f(p.fs[n]), an(p.an[n]), cu(c) {}
    std::vector<Mi> hacer();

private:
    Programa& P;
    const Opciones& op;
    size_t n_;
    const Funcion& f;
    Analisis& an;
    Cuenta& cu;
    Arm a;
    Estado s;
    bool marco = false, largo = false, final_ = false;
    std::vector<int> etq; // etiqueta → posición
    struct Frio { int l; std::vector<Mi> c; std::vector<std::pair<int, size_t>> e; };
    std::vector<Frio> frio;
    Vivos ant, des; // vivos antes y después de la instrucción
    unsigned nt = 0, nv = 0;
    uint32_t pc = 0;

    int nueva() { etq.push_back(-1); return int(etq.size()) - 1; }
    void pon(int l) { etq[size_t(l)] = int(a.c.size()); }
    unsigned T() { static const unsigned t[4] = {T0, T1, T2, T3}; if (nt > 3) std::abort(); return t[nt++]; }
    unsigned TV() { return 28 + (nv++ & 3); }
    // A dónde se salta para llegar a la función d. Las que no son de aquí reciben su dirección en T0.
    int ext(uint32_t d) const { if (auto q = P.aj.directa.find(d); q != P.aj.directa.end()) return S_FIJOS + int(P.fs.size()) + P.hle_idx.at(q->second); const int t = P.func(d); return t < 0 ? S_INDIRECTO : P.aj.fuera.count(d) ? S_LENTO : S_FIJOS + t; }
    static uint32_t bit(unsigned r) { return 1u << r; }

    // Código apartado: lo que casi nunca se ejecuta va al final de la función.
    template <class F> int aparte(F g) {
        Frio x;
        x.l = nueva();
        std::vector<Mi> c;
        c.swap(a.c);
        const size_t e0 = etq.size();
        const Estado s0 = s;
        g();
        x.c.swap(a.c);
        for (size_t k = e0; k < etq.size(); ++k) if (etq[k] >= 0) x.e.push_back({int(k), size_t(etq[k])}), etq[k] = -2;
        c.swap(a.c);
        s = s0;
        frio.push_back(std::move(x));
        return frio.back().l;
    }

    // --- Enteros ---
    bool sabe(unsigned r, uint32_t& v) const {
        if (auto it = P.aj.fijo.find(r); it != P.aj.fijo.end()) { v = it->second; return true; }
        if (!(s.sabido >> r & 1)) return false;
        v = s.k[r];
        return true;
    }
    void con_base(unsigned r) { if (op.base) a.logi64(Arm::O, r, r, op.base); }
    void firme(unsigned r) { // escribe un valor conocido que se había dejado pendiente
        if (!(s.flojo >> r & 1)) return;
        s.flojo &= ~bit(r);
        if (kG[r] >= 0) a.mov32(unsigned(kG[r]), s.k[r]);
        else { const unsigned t = T(); a.mov32(t, s.k[r]); a.mem(false, false, 2, t, rCTX, int32_t(4 * r)); --nt; }
    }
    void firmes() { for (unsigned r = 0; s.flojo; ++r) firme(r); }
    unsigned g(unsigned r) {
        if (P.aj.fijo.count(r)) { const unsigned t = T(); a.mov32(t, P.aj.fijo.at(r)); return t; }
        firme(r);
        if (kG[r] >= 0) return unsigned(kG[r]);
        const unsigned t = T();
        a.mem(true, false, 2, t, rCTX, int32_t(4 * r));
        return t;
    }
    unsigned gd(unsigned r) { return kG[r] >= 0 ? unsigned(kG[r]) : T(); }
    void olvida(unsigned r) { s.sabido &= ~bit(r); s.flojo &= ~bit(r); s.real &= ~bit(r); s.ram &= ~bit(r); }
    void listo(unsigned r, unsigned h) { // r ya tiene su valor nuevo en h
        olvida(r);
        if (kG[r] < 0) a.mem(false, false, 2, h, rCTX, int32_t(4 * r));
        else if (r == 1) con_base(rR1);
        if (r == 1) s.real |= 2;
    }
    void conoce(unsigned r, uint32_t v) {
        olvida(r);
        s.sabido |= bit(r);
        s.k[r] = v;
        s.flojo |= bit(r);
        if (r == 1) { firme(1); con_base(rR1); s.real |= 2; }
    }
    // --- CR ---
    Cond cond(unsigned b, bool si) const { // bit 0-2 (o 3 en decimales) del campo que está en los indicadores
        static const Cond k[3][4] = {{LT, GT, EQ, AL}, {CC, HI, EQ, AL}, {MI, GT, EQ, VS}};
        return Cond(k[s.tipo][b] ^ (si ? 0 : 1));
    }
    void guarda_cr(uint32_t vivos, unsigned evita = 99) { // evita: el único auxiliar que sigue haciendo falta
        if (s.nz < 0 || !s.pend) return;
        const uint32_t m = vivos & crf(unsigned(s.nz));
        // Solo usa auxiliares que esta instrucción no haya repartido ya.
        static const unsigned tt[4] = {T0, T1, T2, T3};
        unsigned libres[4], nl = 0, vuelta = 0;
        for (unsigned k = 0; k < 4; ++k) if (evita != 99 ? tt[k] != evita : k >= nt) libres[nl++] = tt[k];
        if (m && !nl) std::abort();
        for (unsigned b = 0; b < 4; ++b) {
            const unsigned i = 4 * unsigned(s.nz) + b;
            if (!(m & crb(i))) continue;
            const unsigned t = libres[vuelta++ % nl];
            if (b == 3 && s.tipo != DECIMAL) { a.mem(true, false, 2, t, rCTX, offsetof(PitCtx, xer)); a.lsr(t, t, 31); }
            else a.cset(t, cond(b, true));
            a.bfi(rCR, t, 31 - i, 1);
        }
        s.pend = false;
    }
    void suelta_nz(unsigned evita = 99) { guarda_cr(ant.cr & ~propios, evita); s.nz = -1; s.pend = false; }
    uint32_t propios = 0; // bits que esta instrucción pone ella misma
    void nuevo_nz(unsigned campo, Tipo t) { s.nz = int8_t(campo); s.tipo = t; s.pend = true; }
    void compara0(unsigned h) { if (des.cr & crf(0)) { suelta_nz(h); a.sumi(CERO, h, 0, false, true), a.c.back().w |= 0x40000000u; nuevo_nz(0, CON_SIGNO); } else if (s.nz == 0) s.nz = -1, s.pend = false; }
    void rc(const Ins& i, unsigned h) { if (i.rc()) compara0(h); }
    void inmediato(unsigned h, int32_t v) { // cmp h, #v
        if (Arm::cabe12(v)) { a.sumi(CERO, h, v, false, true); a.c.back().w ^= 0x40000000u; }
        else { const unsigned t = T(); a.mov32(t, uint32_t(v)); a.restar(CERO, h, t, false, true); }
    }
    // --- Decimales ---
    static int32_t ps(unsigned r, int k = 0) { return int32_t(offsetof(PitCtx, ps) + 16 * r + 8 * unsigned(k)); }
    bool muere1(unsigned r) const { return !(des.f1 >> r & 1); }
    void a_pareja(unsigned r) { const unsigned v = unsigned(kF[r]); if (s.f[r] == SIMPLE) a.dup_s(v, v, 0); else if (s.f[r] == DOBLE) a.estrechar(v, v); s.f[r] = PAREJA; s.uno |= bit(r); }
    void a_doble(unsigned r, bool con1) {
        const unsigned v = unsigned(kF[r]);
        if (s.f[r] == SIMPLE) { a.a_doble(v, v); if (con1) a.dup_d(v, v); }
        else if (s.f[r] == PAREJA) a.ensanchar(v, v);
        if (s.f[r] != DOBLE) s.uno |= bit(r);
        s.f[r] = DOBLE;
    }
    bool justo(unsigned r) const { return (kF[r] >= 0 && s.f[r] != DOBLE) || (s.uno >> r & 1); }
    unsigned en_doble(unsigned r) const { return kF[r] < 0 || s.f[r] == DOBLE; }
    unsigned fs(unsigned r) { // ps0 en la vista s. Si no es justo, lo redondea: no sirve para operar
        if (kF[r] < 0) { const unsigned t = TV(); a.mem(true, true, 3, t, rCTX, ps(r)); a.a_simple(t, t); return t; }
        const unsigned v = unsigned(kF[r]);
        if (s.f[r] != DOBLE) return v;
        if (justo(r) && muere1(r) && !(ant.f1 >> r & 1)) { a.a_simple(v, v); s.f[r] = SIMPLE; return v; }
        const unsigned t = TV();
        a.a_simple(t, v);
        return t;
    }
    unsigned fp(unsigned r, bool conserva = false) { // pareja
        if (kF[r] < 0) { const unsigned t = TV(); a.mem(true, true, 4, t, rCTX, ps(r)); a.estrechar(t, t); return t; }
        const unsigned v = unsigned(kF[r]);
        if (s.f[r] == PAREJA) return v;
        if (s.f[r] == DOBLE && (conserva || !justo(r))) { const unsigned t = TV(); a.estrechar(t, v); return t; }
        a_pareja(r);
        return v;
    }
    unsigned fd_(unsigned r) { // ps0 en doble
        if (kF[r] < 0) { const unsigned t = TV(); a.mem(true, true, 3, t, rCTX, ps(r)); return t; }
        const unsigned v = unsigned(kF[r]);
        if (s.f[r] == DOBLE) return v;
        const unsigned t = TV();
        a.a_doble(t, v);
        return t;
    }
    unsigned fv(unsigned r) { return kF[r] >= 0 ? unsigned(kF[r]) : TV(); }
    void fin_s(unsigned r, unsigned v) { // v: simple
        s.uno |= bit(r);
        if (kF[r] >= 0) { s.f[r] = SIMPLE; return; }
        a.a_doble(v, v);
        a.dup_d(v, v);
        a.mem(false, true, 4, v, rCTX, ps(r));
    }
    void fin_p(unsigned r, unsigned v) {
        s.uno |= bit(r);
        if (kF[r] >= 0) { s.f[r] = PAREJA; return; }
        a.ensanchar(v, v);
        a.mem(false, true, 4, v, rCTX, ps(r));
    }
    // Resultado doble: ps1 no cambia, y escribir en la vista d lo borraría.
    unsigned dd(unsigned r) { return kF[r] >= 0 && muere1(r) ? unsigned(kF[r]) : TV(); }
    void fin_d(unsigned r, unsigned v) {
        if (kF[r] < 0) a.mem(false, true, 3, v, rCTX, ps(r));
        else if (muere1(r)) s.f[r] = DOBLE;
        else { a_doble(r, true); a.ins_d0(unsigned(kF[r]), v); }
        s.uno &= ~bit(r);
    }
    void normaliza(const Vivos& v) { // deja los decimales vivos como los espera cualquier otra función
        for (unsigned r = 0; r < 32; ++r)
            if (kF[r] >= 0 && s.f[r] != DOBLE && ((v.f0 | v.f1) >> r & 1)) a_doble(r, v.f1 >> r & 1);
    }
    // --- Memoria ---
    struct Dir { unsigned x; int32_t off; bool sabida; uint32_t v; };
    unsigned real(unsigned r) { // registro con la dirección real
        if (kG[r] < 0 || P.aj.fijo.count(r)) { const unsigned t = g(r); con_base(t); return t; }
        firme(r);
        if (!(s.real >> r & 1)) { con_base(unsigned(kG[r])); s.real |= bit(r); }
        return unsigned(kG[r]);
    }
    void mas(unsigned t, unsigned x, int32_t off) { // t = x + off, con 64 bits
        if (Arm::cabe12(off)) return a.sumi(t, x, off, true);
        const int32_t lo = off & 0xFFF;
        a.sumi(t, x, off - lo, true);
        a.sumi(t, t, lo, true);
    }
    static bool es_io(uint32_t v) { return (v & 0xFE000000u) == 0xCC000000u; }
    Dir dir(unsigned ra, int32_t d, unsigned lt) {
        uint32_t v = 0;
        if (!ra || (sabe(ra, v) && (s.flojo >> ra & 1 || P.aj.fijo.count(ra)))) {
            const uint32_t e = v + uint32_t(d);
            if (es_io(e)) return {0, 0, true, e};
            // Deja en el registro auxiliar la parte alta, para que quepa el desplazamiento.
            if (!(s.flojo >> ra & 1) || !ra) {
                const uint32_t lo = e & 0xFFF, hi = e - lo;
                const unsigned t = T();
                if (Arm::cabe_mem(int32_t(lo), lt)) { a.mov32(t, hi); con_base(t); return {t, int32_t(lo), true, e}; }
                a.mov32(t, e);
                con_base(t);
                return {t, 0, true, e};
            }
        } else if (sabe(ra, v) && es_io(v + uint32_t(d))) return {0, 0, true, v + uint32_t(d)};
        const bool sab = sabe(ra, v);
        const unsigned x = real(ra);
        if (Arm::cabe_mem(d, lt)) return {x, d, sab, v + uint32_t(d)};
        const unsigned t = T();
        int32_t lo = d & 0xFFF, hi = d - lo;
        if (!Arm::cabe_mem(lo, lt)) {
            mas(t, x, d);
            return {t, 0, sab, v + uint32_t(d)};
        }
        a.sumi(t, x, hi, true);
        return {t, lo, sab, v + uint32_t(d)};
    }
    Dir dirx(unsigned ra, unsigned rb) {
        if (!ra) return dir(rb, 0, 0);
        const unsigned x = g(ra), z = g(rb), t = kG[ra] < 0 || P.aj.fijo.count(ra) ? x : kG[rb] < 0 || P.aj.fijo.count(rb) ? z : T();
        a.sumar(t, x, z);
        con_base(t);
        return {t, 0, false, 0};
    }
    // Formas con actualización: primero cambia rA y luego se accede con la dirección ya hecha.
    Dir actualiza(unsigned A, unsigned B, bool idx, int32_t n, unsigned lt) {
        uint32_t v;
        if (idx) {
            const Dir d = dirx(A, B);
            if (kG[A] >= 0) { a.mov(unsigned(kG[A]), d.x); listo(A, unsigned(kG[A])); }
            else { const unsigned h = T(); a.mov(h, d.x); listo(A, h); }
            return d;
        }
        if (sabe(A, v)) { conoce(A, v + uint32_t(n)); return dir(A, 0, lt); }
        if (kG[A] < 0) {
            const unsigned t = g(A);
            if (Arm::cabe12(n)) a.sumi(t, t, n); else { a.sumi(t, t, n & ~0xFFF); a.sumi(t, t, n & 0xFFF); }
            listo(A, t);
            con_base(t);
            return {t, 0, false, 0};
        }
        const unsigned x = real(A);
        mas(x, x, n);
        return {x, 0, false, 0};
    }
    bool seguro(unsigned ra, bool indexada) const { return !indexada && (ra == 1 || ra == 2 || ra == 13 || (s.ram >> ra & 1)); }
    // Salida hacia los registros de la Wii. f recibe el código que carga o guarda de verdad.
    // solo: el camino lento ya distingue si es del hardware.
    template <class F, class L> void acceso(const Dir& d, unsigned ra, bool idx, bool leer, bool solo, F directo, L lento) {
        if (d.sabida && es_io(d.v)) { a.mov32(T0, d.v); lento(); return; }
        const bool mira = !d.sabida && !seguro(ra, idx) && (leer ? op.comprobar_leer : op.comprobar_io);
        if (!mira) { directo(); return; }
        // Los registros de la Wii están en 0xCC000000: el bit 30 los aparta de la memoria normal (0x80… y 0x90…)
        // con una instrucción. Lo demás que lo lleva (memoria sin caché, 0xE0…) se distingue ya aparte. Acertar
        // una vez no dice nada de la siguiente: el camino apartado vuelve al mismo sitio.
        const int cont = nueva();
        const int l = aparte([&] {
            if (solo) {
                if (d.off) { mas(T0, d.x, d.off); a.mov(T0, T0); } else a.mov(T0, d.x);
                lento();
                a.b(cont);
                return;
            }
            const unsigned libre = d.x == T3 ? T2 : T3;
            const int dir_ = nueva();
            mas(libre, d.x, d.off);
            a.ubfx(libre, libre, 25, 7);
            a.sumi(libre, libre, -0x66);
            a.cbz(libre, dir_, true);
            if (d.off) { mas(T0, d.x, d.off); a.mov(T0, T0); } else a.mov(T0, d.x);
            lento();
            a.b(cont);
            pon(dir_);
            directo();
            a.b(cont);
        });
        corto(d.x, 30, l, true);
        directo();
        pon(cont);
    }
    void auxiliar(int e) { // conserva x30 aunque la función no lo haya guardado
        if (!marco) a.mov(T3, 30, true);
        a.bl_ext(e);
        if (!marco) a.mov(30, T3, true);
    }
    // Guardar por un puntero que puede ser del hardware o no: T0 dirección, T2 dato.
    void guardar_io(unsigned lt) { auxiliar(S_GUARDAR1 + int(lt)); }
    bool es_cola(const Dir& d) const { return op.cola && d.sabida && d.v == 0xCC008000u; }
    void raro(const Ins& i, bool entero) {
        firmes();
        guarda_cr(ant.cr);
        s.nz = -1;
        if (!entero) normaliza(ant | des);
        a.mov32(T0, pc);
        a.mov32(T1, i.w);
        auxiliar(entero ? S_INTERP_E : S_INTERP);
        s.sabido = 0;
        s.real = op.base ? 2 : ~0u;
        s.ram = 0;
        if (!entero) { for (auto& x : s.f) x = DOBLE; s.uno = 0; }
        ++cu.interpretadas;
        if (final_ && i.op == Op::malo) cu.malas.push_back({pc, i.w});
        else if (final_) ++cu.raras[nombre(i.op)];
    }
    // --- Control ---
    Estado normal() const {
        Estado e;
        e.visto = true;
        e.real = op.base ? 2 : ~0u;
        return e;
    }
    void tras_llamada() { s = normal(); }
    void arista(const Estado& d, const Vivos& v) { // de s a la forma que espera el bloque siguiente
        nt = nv = 0;
        for (unsigned r = 0; r < 32; ++r)
            if ((s.flojo >> r & 1) && !((d.flojo >> r & 1) && d.k[r] == s.k[r])) firme(r);
        if (s.pend && !(d.nz == s.nz && d.pend && d.tipo == s.tipo)) guarda_cr(v.cr);
        for (unsigned r = 0; r < 32; ++r) {
            if (kF[r] < 0 || s.f[r] == d.f[r] || !((v.f0 | v.f1) >> r & 1)) continue;
            if (d.f[r] == DOBLE) a_doble(r, v.f1 >> r & 1);
            else if (d.f[r] == PAREJA) a_pareja(r);
            else s.f[r] = SIMPLE; // de pareja a simple con ps1 muerto
        }
        if (op.base) for (unsigned r = 0; r < 32; ++r) if ((d.real & ~s.real) >> r & 1) con_base(unsigned(kG[r]));
    }
    static Estado junta(const Estado& x, const Estado& y_, const Vivos& v) {
        Estado e = x;
        for (int r = 0; r < 32; ++r) {
            if (x.f[r] == y_.f[r]) continue;
            const bool vivo1 = v.f1 >> r & 1;
            if (x.f[r] == DOBLE || y_.f[r] == DOBLE) e.f[r] = DOBLE;
            else e.f[r] = vivo1 ? PAREJA : SIMPLE;
        }
        e.real &= y_.real;
        e.ram &= y_.ram;
        for (int r = 0; r < 32; ++r) if (!((y_.uno >> r & 1) || y_.f[r] != DOBLE)) e.uno &= ~bit(unsigned(r)); else if (x.f[r] != DOBLE) e.uno |= bit(unsigned(r));
        e.flojo = 0;
        for (int r = 0; r < 32; ++r) if (!(y_.sabido >> r & 1) || x.k[r] != y_.k[r]) e.sabido &= ~bit(unsigned(r));
        e.nz = -1;
        e.pend = false;
        return e;
    }
    void aviso_lr(uint32_t d) { (void)d; a.mov32(rLR, pc + 4); }
    void salir_marco() { if (marco) a.sacar_lr(); }
    void a_otra(uint32_t d) { // salto sin regreso a otra función
        const int e = ext(d);
        firmes();
        const Vivos v = P.ajena(P.func(d)) ? kArg | P.sale[n_] : P.entra[size_t(P.func(d))];
        guarda_cr(v.cr);
        normaliza(v);
        salir_marco();
        if (e < S_FIJOS) a.mov32(T0, d);
        a.b_ext(e);
    }
    void volver() { firmes(); guarda_cr(P.sale[n_].cr); normaliza(P.sale[n_]); salir_marco(); a.ret(); }
    void llamar(uint32_t d) {
        const int e = ext(d);
        const Vivos vivo = P.ajena(P.func(d)) ? kArg : P.entra[size_t(P.func(d))];
        firmes();
        const Vivos v = ant | vivo;
        guarda_cr(v.cr);
        normaliza(v);
        aviso_lr(d);
        if (e < S_FIJOS) a.mov32(T0, d);
        a.bl_ext(e);
        tras_llamada();
    }
    uint32_t lejos = 0; // bits de CR vivos si este salto sale de la función
    bool c0_vivo(unsigned campo) const { return (des.cr | lejos) & crf(campo); }
    // Salta a «si» cuando se cumple la condición de bc/bclr/bcctr; si no, sigue.
    // Devuelve si había alguna condición.
    template <class F> bool condicional(const Ins& i, F si) {
        const unsigned bo = i.bo();
        const bool c = !(bo & 16), ctr = !(bo & 4);
        if (!c && !ctr) return false;
        if (ctr) a.sumi(rCTR, rCTR, -1);
        const int no = nueva();
        bool usado = false;
        unsigned t = 0, bn = 0;
        bool nz = false, cz = false;
        if (c) {
            bn = i.bi();
            nz = s.nz == int(bn / 4) && !(bn % 4 == 3 && s.tipo != DECIMAL);
            if (!nz) {
                if (s.nz == int(bn / 4) && s.pend) { const bool p = s.pend; guarda_cr(crb(bn)); s.pend = p; }
                t = rCR;
                cz = true;
            }
        }
        const bool quiere = bo & 8;
        if (c && ctr) { // primero la condición, al revés
            if (nz) a.bcond(cond(bn % 4, !quiere), no);
            else corto(t, 31 - bn, no, !quiere);
            usado = true;
        }
        const int l = si();
        if (ctr) a.cbz(rCTR, l, !(bo & 2));
        else if (cz) corto(t, 31 - bn, l, quiere);
        else {
            a.bcond(cond(bn % 4, quiere), l);
            if (!c0_vivo(bn / 4)) { a.c.back().fl |= ULTIMO; s.nz = -1; s.pend = false; }
        }
        if (usado) pon(no);
        return true;
    }
    void corto(unsigned r, unsigned b, int l, bool no) { // tbz solo alcanza 32 KB
        if (!largo) return a.tbz(r, b, l, no);
        const int s_ = nueva();
        a.tbz(r, b, s_, !no);
        a.b(l);
        pon(s_);
    }

    void rama(const Ins& i, const Bloque& b);
    void una(const Ins& i);
    void entera(const Ins& i);
    void carga(const Ins& i);
    void decimal(const Ins& i);
    void sumas(const Ins& i);
    void rotar(const Ins& i);
    void bloque(size_t q);
    bool resolver(std::vector<Mi>& out);
    void tabla_saltos();
    int l_tabla = -1, l_fuera = -1;
    std::vector<Estado> salida_; // estado al final de cada bloque, antes de adaptarse al siguiente
    size_t q_ = 0;
    std::vector<int> l_bl;
};

void Traductor::sumas(const Ins& i) { // las que usan o dejan acarreo
    const unsigned D = i.d(), A = i.a(), B = i.b();
    const bool vive = des.ca;
    if (!vive) { // sin acarreo son sumas normales
        if (i.op == Op::addic || i.op == Op::addic_) { Ins x{i.w, Op::addi}; const unsigned h = g(A), d = gd(D); if (Arm::cabe12(x.si())) a.sumi(d, h, x.si()); else { const unsigned t = T(); a.mov32(t, uint32_t(x.si())); a.sumar(d, h, t); } listo(D, d); if (i.op == Op::addic_) compara0(d); return; }
        if (i.op == Op::addc || i.op == Op::subfc) { const unsigned x = g(A), z = g(B), d = gd(D); if (i.op == Op::addc) a.sumar(d, x, z); else a.restar(d, z, x); listo(D, d); rc(i, d); return; }
    }
    suelta_nz();
    const unsigned x = g(A);
    unsigned d = gd(D);
    switch (i.op) {
    case Op::addic: case Op::addic_: if (Arm::cabe12(i.si()) && i.si() >= 0) a.sumi(d, x, i.si(), false, true); else { const unsigned t = T(); a.mov32(t, uint32_t(i.si())); a.sumar(d, x, t, false, true); } break;
    case Op::subfic: { const unsigned t = T(); a.mov32(t, uint32_t(i.si())); a.restar(d, t, x, false, true); break; }
    case Op::addc: { const unsigned z = g(B); a.sumar(d, x, z, false, true); break; }
    case Op::subfc: { const unsigned z = g(B); a.restar(d, z, x, false, true); break; }
    case Op::adde: { const unsigned z = g(B); a.sumi(CERO, rCA, -1, false, true); a.adcs(d, x, z); break; }
    case Op::subfe: { const unsigned z = g(B); a.sumi(CERO, rCA, -1, false, true); a.sbcs(d, z, x); break; }
    case Op::addze: a.sumar(d, x, rCA, false, true); break;
    case Op::subfze: { const unsigned t = T(); a.mvn(t, x); a.sumar(d, t, rCA, false, true); break; }
    case Op::addme: { const unsigned t = T(); a.movn(t, 0, 0); a.sumi(CERO, rCA, -1, false, true); a.adcs(d, x, t); break; }
    case Op::subfme: { const unsigned t = T(); a.movn(t, 0, 0); a.sumi(CERO, rCA, -1, false, true); a.sbcs(d, t, x); break; }
    default: break;
    }
    if (vive) a.cset(rCA, CS);
    listo(D, d);
    if (i.op == Op::addic_ || (i.rc() && i.op != Op::addic && i.op != Op::subfic)) compara0(d);
}

void Traductor::rotar(const Ins& i) {
    const unsigned S = i.d(), A = i.a(), sh = i.sh(), mb = i.mb(), me = i.me();
    const uint32_t m = mascara(mb, me);
    const unsigned x = g(S);
    if (i.op == Op::rlwinm) {
        const unsigned d = gd(A);
        if (!sh && m == ~0u) a.mov(d, x);
        else if (m == ~0u) a.rori(d, x, 32 - sh);
        else if (!sh) a.logi(Arm::Y, d, x, m);
        else if (mb <= me) {
            const unsigned an = me - mb + 1, lsb = 31 - me; // bits del resultado
            if (me == 31 && 32 - sh + an <= 32) a.ubfx(d, x, 32 - sh, an);
            else if (lsb == sh && lsb + an <= 32) a.ubfiz(d, x, lsb, an);
            else { const unsigned t = T(); a.rori(t, x, 32 - sh); a.logi(Arm::Y, d, t, m); }
        } else { const unsigned t = T(); a.rori(t, x, 32 - sh); a.logi(Arm::Y, d, t, m); }
        listo(A, d);
        rc(i, d);
        return;
    }
    if (i.op == Op::rlwnm) {
        const unsigned n = g(i.b()), t = T(), d = gd(A);
        a.restar(t, CERO, n);
        a.desp(3, t, x, t);
        if (m != ~0u) a.logi(Arm::Y, d, t, m); else a.mov(d, t);
        listo(A, d);
        rc(i, d);
        return;
    }
    // rlwimi
    const unsigned d = g(A);
    if (m == ~0u) { if (sh) a.rori(d, x, 32 - sh); else a.mov(d, x); }
    else if (mb <= me) {
        const unsigned an = me - mb + 1, lsb = 31 - me, de = (lsb + 32 - sh) & 31; // de: primer bit en el origen
        if (!de) a.bfi(d, x, lsb, an);
        else if (!lsb && de + an <= 32) a.bfxil(d, x, de, an);
        else { const unsigned t = T(); if (de + an <= 32) a.lsr(t, x, de); else a.rori(t, x, de); a.bfi(d, t, lsb, an); }
    } else {
        const unsigned t = T();
        if (sh) a.rori(t, x, 32 - sh); else a.mov(t, x);
        a.logi(Arm::Y, t, t, m);
        a.logi(Arm::Y, d, d, ~m);
        a.log(Arm::O, d, d, t);
    }
    listo(A, d);
    rc(i, d);
}

void Traductor::entera(const Ins& i) {
    const unsigned D = i.d(), A = i.a(), B = i.b();
    uint32_t v;
    auto tres = [&](Arm::L o, bool inv) { const unsigned x = g(D), z = g(B), d = gd(A); a.log(o, d, x, z, inv); listo(A, d); rc(i, d); };
    auto logico_ = [&](Arm::L o, uint32_t m) {
        if (o != Arm::Y && sabe(D, v)) return conoce(A, o == Arm::O ? v | m : v ^ m);
        const unsigned x = g(D), d = gd(A);
        if (!m && o != Arm::Y) { if (D != A) a.mov(d, x); else if (x != d) a.mov(d, x); }
        else if (!m) a.movz(d, 0, 0);
        else if (!a.logi(o, d, x, m)) { const unsigned t = T(); a.mov32(t, m); a.log(o, d, x, t); }
        if (D == A && !m && o != Arm::Y && kG[A] >= 0) return;
        listo(A, d);
    };
    switch (i.op) {
    case Op::addi: case Op::addis: {
        const uint32_t k = i.op == Op::addi ? uint32_t(i.si()) : i.w << 16;
        if (!A) return conoce(D, k);
        if (P.aj.fijo.count(D) && !P.aj.fijo.count(A)) { /* el arranque escribe r2 y r13 */ }
        if (sabe(A, v)) return conoce(D, v + k);
        const bool r = op.base && (s.real >> A & 1) && i.op == Op::addi && kG[A] >= 0 && kG[D] >= 0;
        const bool ram = i.op == Op::addi && seguro(A, false);
        const unsigned x = g(A), d = gd(D);
        const int32_t n = int32_t(k);
        if (i.op == Op::addis) { const unsigned t = T(); a.movz(t, k >> 16, 1); a.sumar(d, x, t); }
        else if (Arm::cabe12(n)) a.sumi(d, x, n, r);
        else { const int32_t lo = n & 0xFFF; a.sumi(d, x, n - lo, r); a.sumi(d, d, lo, r); }
        if (r && D == 1) { s.sabido &= ~2u; return; }
        listo(D, d);
        if (r) s.real |= bit(D);
        if (ram) s.ram |= bit(D);
        return;
    }
    case Op::mulli: {
        const unsigned x = g(A), d = gd(D);
        const uint32_t k = uint32_t(i.si());
        if (k && !(k & (k - 1))) a.lsl(d, x, unsigned(__builtin_ctz(k)));
        else { const unsigned t = T(); a.mov32(t, k); a.mul(d, x, t); }
        return listo(D, d);
    }
    case Op::ori: return logico_(Arm::O, i.ui());
    case Op::oris: return logico_(Arm::O, i.ui() << 16);
    case Op::xori: return logico_(Arm::OX, i.ui());
    case Op::xoris: return logico_(Arm::OX, i.ui() << 16);
    case Op::andi_: case Op::andis_: {
        const uint32_t m = i.op == Op::andi_ ? i.ui() : i.ui() << 16;
        const unsigned x = g(D), d = gd(A);
        if (!m) a.movz(d, 0, 0);
        else if (!a.logi(Arm::Y, d, x, m)) { const unsigned t = T(); a.mov32(t, m); a.log(Arm::Y, d, x, t); }
        listo(A, d);
        return compara0(d);
    }
    case Op::add: case Op::subf: case Op::mullw: case Op::divw: case Op::divwu: {
        const unsigned x = g(A), z = g(B), d = gd(D);
        if (i.op == Op::add) a.sumar(d, x, z);
        else if (i.op == Op::subf) a.restar(d, z, x);
        else if (i.op == Op::mullw) a.mul(d, x, z);
        else a.dividir(d, x, z, i.op == Op::divw);
        listo(D, d);
        return rc(i, d);
    }
    case Op::neg: { const unsigned x = g(A), d = gd(D); a.restar(d, CERO, x); listo(D, d); return rc(i, d); }
    case Op::mulhw: case Op::mulhwu: { const unsigned x = g(A), z = g(B), d = gd(D); a.mull(d, x, z, i.op == Op::mulhw); a.lsrx(d, d, 32); listo(D, d); return rc(i, d); }
    case Op::and_: return tres(Arm::Y, false);
    case Op::andc: return tres(Arm::Y, true);
    case Op::or_:
        if (D == B) {
            if (D == A) return rc(i, g(A));
            if (sabe(D, v) && !i.rc()) return conoce(A, v);
            const bool r = s.real >> D & 1, ram = s.ram >> D & 1;
            const unsigned x = g(D), d = gd(A);
            a.mov(d, x, op.base && r && kG[A] >= 0 && kG[D] >= 0 && A != 1);
            listo(A, d);
            if (r && kG[A] >= 0 && kG[D] >= 0) s.real |= bit(A);
            if (ram || D == 1) s.ram |= bit(A);
            return rc(i, d);
        }
        return tres(Arm::O, false);
    case Op::orc: return tres(Arm::O, true);
    case Op::xor_: return tres(Arm::OX, false);
    case Op::eqv: return tres(Arm::OX, true);
    case Op::nand: case Op::nor: {
        const unsigned x = g(D), z = g(B), d = gd(A);
        if (D == B) a.mvn(d, x);
        else { const unsigned t = T(); a.log(i.op == Op::nand ? Arm::Y : Arm::O, t, x, z); a.mvn(d, t); }
        listo(A, d);
        return rc(i, d);
    }
    case Op::extsb: case Op::extsh: { const unsigned x = g(D), d = gd(A); a.sbfx(d, x, 0, i.op == Op::extsb ? 8 : 16); listo(A, d); return rc(i, d); }
    case Op::cntlzw: { const unsigned x = g(D), d = gd(A); a.clz(d, x); listo(A, d); return rc(i, d); }
    case Op::slw: { const unsigned x = g(D), z = g(B), t = T(), d = gd(A); a.desp(0, t, x, z, true); a.mov(d, t); listo(A, d); return rc(i, d); }
    case Op::srw: { const unsigned x = g(D), z = g(B), t = T(), d = gd(A); a.mov(t, x); a.desp(1, d, t, z, true); listo(A, d); return rc(i, d); }
    case Op::srawi: {
        if (des.ca && i.sh()) suelta_nz();
        const unsigned x = g(D), n = i.sh(), d = gd(A);
        if (des.ca) { // 1 si era negativo y se perdió algún bit
            if (!n) { const unsigned t = T(); a.mov(t, x); a.movz(rCA, 0, 0); a.mov(d, t); listo(A, d); return rc(i, d); }
            const unsigned t = T(), u = T();
            a.ubfx(t, x, 0, n);
            a.sumi(CERO, t, 0, false, true);
            a.c.back().w |= 0x40000000u;
            a.cset(u, NE);
            a.log(Arm::Y, rCA, u, x, false, false, 1, 31);
        }
        if (n) a.asr(d, x, n); else a.mov(d, x);
        listo(A, d);
        return rc(i, d);
    }
    case Op::sraw: {
        if (des.ca) suelta_nz();
        const unsigned x = g(D), z = g(B), t = T(), u = T();
        a.sxtw(t, x);
        a.desp(2, u, t, z, true);
        if (des.ca) { // t: original, u: resultado de 64 bits
            a.desp(0, rCA, u, z, true);
            a.restar(CERO, rCA, t, true, true);
            a.cset(rCA, NE); // solo puede perder bits distintos; falta que sea negativo
            a.e(0x8A40FC00u | t << 16 | rCA << 5 | rCA, X(t) | X(rCA), X(rCA)); // and x15, x15, t, lsr #63
        }
        const unsigned d = kG[A] >= 0 ? unsigned(kG[A]) : u;
        a.mov(d, u);
        listo(A, d);
        return rc(i, d);
    }
    case Op::cmpi: case Op::cmpli: {
        const unsigned h = g(A);
        suelta_nz();
        inmediato(h, i.op == Op::cmpi ? i.si() : int32_t(i.ui()));
        return nuevo_nz(i.crfd(), i.op == Op::cmpi ? CON_SIGNO : SIN_SIGNO);
    }
    case Op::cmp: case Op::cmpl: {
        const unsigned x = g(A), z = g(B);
        suelta_nz();
        a.restar(CERO, x, z, false, true);
        return nuevo_nz(i.crfd(), i.op == Op::cmp ? CON_SIGNO : SIN_SIGNO);
    }
    default: break;
    }
}

void Traductor::carga(const Ins& i) {
    const unsigned D = i.d(), A = i.a(), B = i.b();
    bool idx = false, act = false, signo = false, leer = true, inv = false, dec = false, dob = false;
    unsigned lt = 2;
    switch (i.op) {
#define CASOS(n, ...)                                                                                                  \
    case Op::n: __VA_ARGS__; break;                                                                                    \
    case Op::n##u: __VA_ARGS__; act = true; break;                                                                     \
    case Op::n##x: __VA_ARGS__; idx = true; break;                                                                     \
    case Op::n##ux: __VA_ARGS__; idx = act = true; break;
        CASOS(lbz, lt = 0)
        CASOS(lhz, lt = 1)
        CASOS(lha, lt = 1; signo = true)
        CASOS(lwz, lt = 2)
        CASOS(stb, lt = 0; leer = false)
        CASOS(sth, lt = 1; leer = false)
        CASOS(stw, lt = 2; leer = false)
        CASOS(lfs, dec = true)
        CASOS(lfd, dec = dob = true; lt = 3)
        CASOS(stfs, dec = true; leer = false)
        CASOS(stfd, dec = dob = true; lt = 3; leer = false)
    case Op::lwarx: idx = true; break;
    case Op::lhbrx: lt = 1; idx = inv = true; break;
    case Op::lwbrx: idx = inv = true; break;
    case Op::sthbrx: lt = 1; idx = inv = true; leer = false; break;
    case Op::stwbrx: idx = inv = true; leer = false; break;
    case Op::stfiwx: idx = true; leer = false; break;
    default: break;
    }
    // Con actualización y base propia, se suma primero y se accede sin desplazamiento.
    unsigned dato = 0;
    if (!leer && !dec && i.op != Op::stfiwx) {
        uint32_t v;
        dato = sabe(D, v) && !v ? CERO : g(D);
        if (dato != CERO && !inv && lt) {
            const unsigned t = kG[D] >= 0 && !P.aj.fijo.count(D) ? T() : dato;
            if (lt == 2) a.rev(t, dato); else a.rev16(t, dato);
            dato = t;
        } else if (dato == unsigned(kG[A] < 0 ? 99 : kG[A]) && act) { const unsigned t = T(); a.mov(t, dato); dato = t; }
    }
    if (!leer && (dec || i.op == Op::stfiwx)) {
        dato = 31;
        if (i.op == Op::stfiwx) a.rev32v(31, fd_(D));
        else if (dob) a.rev64v(31, fd_(D));
        else if (kF[D] >= 0 && s.f[D] != DOBLE) a.rev32v(31, unsigned(kF[D]));
        else { if (kF[D] >= 0) a.a_simple(31, unsigned(kF[D])); else { a.mem(true, true, 3, 31, rCTX, ps(D)); a.a_simple(31, 31); } a.rev32v(31, 31); }
    }
    const bool v_ = dec || i.op == Op::stfiwx;
    const Dir d = act ? actualiza(A, B, idx, i.si(), lt) : idx ? dirx(A, B) : dir(A, i.si(), lt);
    // Destino.
    if (leer) {
        const unsigned h = dec ? 0 : gd(D);
        const unsigned vt = dec ? (kF[D] >= 0 && (!dob || muere1(D)) ? unsigned(kF[D]) : TV()) : 0;
        auto directo = [&] {
            if (v_) { a.mem(true, true, lt, vt, d.x, d.off); if (dob) a.rev64v(vt, vt); else a.rev32v(vt, vt); return; }
            a.mem(true, false, lt, h, d.x, d.off);
            if (lt == 1 && !inv) a.rev16(h, h);
            if (lt == 2 && !inv) a.rev(h, h);
            if (signo) a.sbfx(h, h, 0, 16);
        };
        auto lento = [&] {
            a.mov32(T1, 1u << (dob ? 2 : lt));
            auxiliar(S_LEER);
            if (v_ && !dob) { a.e(0x1E270000u | T0 << 5 | vt, X(T0), V(vt), 3, 5); return; }
            if (dob) { a.e(0x1E270000u | T0 << 5 | vt, X(T0), V(vt), 3, 5); return; } // no hay registros de 64 bits
            if (inv) { if (lt == 2) a.rev(h, T0); else a.rev16(h, T0); }
            else if (signo) a.sbfx(h, T0, 0, 16);
            else a.mov(h, T0);
        };
        acceso(d, A, idx, true, false, directo, lento);
        if (v_) { if (dob) fin_d(D, vt); else fin_s(D, vt); }
        else listo(D, h);
    } else {
        auto directo = [&] { a.mem(false, v_, lt, dato, d.x, d.off); };
        auto lento = [&] { // T0: dirección; el dato va en T2
            if (v_) { a.fmov_xd(T2, dato); if (!dob) a.rev(T2, T2); else a.e(0xDAC00C00u | T2 << 5 | T2, X(T2), X(T2)), a.lsrx(T2, T2, 32); }
            else if (dato == CERO) a.movz(T2, 0, 0);
            else if (inv || !lt) a.mov(T2, dato);
            else if (lt == 2) a.rev(T2, dato);
            else a.rev16(T2, dato);
            if (!dob) return guardar_io(lt);
            a.mov32(T1, 4);
            auxiliar(S_ESCRIBIR);
        };
        if (d.sabida && es_io(d.v)) { // el dato no puede estar en T0
            if (!v_ && dato == T0) { a.mov(T3, T0); dato = T3; }
            if (!marco && dato == T3) { a.mov(T2, T3); dato = T2; }
            if (!v_ && dato != CERO) { if (inv || !lt) a.mov(T2, dato); else if (lt == 2) a.rev(T2, dato); else a.rev16(T2, dato); dato = T2; }
            const bool cola = es_cola(d) && !dob;
            if (!cola) a.mov32(T0, d.v);
            if (v_) { a.fmov_xd(T2, dato); if (!dob) a.rev(T2, T2); else a.e(0xDAC00C00u | T2 << 5 | T2, X(T2), X(T2)), a.lsrx(T2, T2, 32); }
            else if (dato == CERO) a.movz(T2, 0, 0);
            if (cola) auxiliar(S_COLA1 + int(lt));
            else { a.mov32(T1, 1u << (dob ? 2 : lt)); auxiliar(S_ESCRIBIR); }
        } else if (!d.sabida && !seguro(A, idx) && op.comprobar_io && !v_ && (dato == T0 || dato == T3)) {
            // el camino lento usa T0 para la dirección y T3 para mirar
            const unsigned t = d.x == T1 ? T2 : T1;
            a.mov(t, dato);
            dato = t;
            acceso(d, A, idx, false, !dob, directo, lento);
        } else acceso(d, A, idx, false, !dob, directo, lento);
    }
}

void Traductor::decimal(const Ins& i) {
    const unsigned D = i.d(), A = i.a(), B = i.b(), C = i.c();
    auto fin_neg = [&](unsigned v, bool dob) { a.f1(2, v, v, dob); };
    switch (i.op) {
    case Op::fadds: case Op::fsubs: case Op::fmuls: case Op::fdivs: {
        // Los operandos pueden ser dobles de verdad: así pasa el juego de entero a decimal. Se opera en doble
        // y se redondea al final. Con valores que caben en simple da lo mismo, y se elige lo más corto.
        const unsigned Z = i.op == Op::fmuls ? C : B;
        if (!justo(A) || !justo(Z) || (i.op != Op::fdivs && en_doble(A) && en_doble(Z) && A != Z)) {
            const unsigned x = fd_(A), z = fd_(Z), d = fv(D);
            a.f2(i.op == Op::fmuls ? 0 : i.op == Op::fdivs ? 1 : i.op == Op::fadds ? 2 : 3, d, x, z, true);
            a.a_simple(d, d);
            return fin_s(D, d);
        }
        const unsigned x = fs(A), z = fs(Z), d = fv(D);
        a.f2(i.op == Op::fmuls ? 0 : i.op == Op::fdivs ? 1 : i.op == Op::fadds ? 2 : 3, d, x, z, false);
        return fin_s(D, d);
    }
    case Op::fmadds: case Op::fmsubs: case Op::fnmadds: case Op::fnmsubs: {
        if (!justo(A) || !justo(B) || !justo(C)) {
            const unsigned x = fd_(A), c = fd_(C), b = fd_(B), d = fv(D);
            a.f3(i.op == Op::fmsubs || i.op == Op::fnmsubs, d, x, c, b, true);
            a.a_simple(d, d);
            if (i.op == Op::fnmadds || i.op == Op::fnmsubs) fin_neg(d, false);
            return fin_s(D, d);
        }
        const unsigned x = fs(A), c = fs(C), b = fs(B), d = fv(D);
        a.f3(i.op == Op::fmsubs || i.op == Op::fnmsubs, d, x, c, b, false);
        if (i.op == Op::fnmadds || i.op == Op::fnmsubs) fin_neg(d, false);
        return fin_s(D, d);
    }
    case Op::frsp: { const unsigned d = fv(D); if (kF[B] >= 0 && s.f[B] != DOBLE) { if (D != B) a.f1(0, d, unsigned(kF[B]), false); } else a.a_simple(d, fd_(B)); return fin_s(D, d); }
    case Op::fadd: case Op::fsub: case Op::fmul: case Op::fdiv: {
        const unsigned x = fd_(A), z = fd_(i.op == Op::fmul ? C : B), d = dd(D);
        a.f2(i.op == Op::fmul ? 0 : i.op == Op::fdiv ? 1 : i.op == Op::fadd ? 2 : 3, d, x, z, true);
        return fin_d(D, d);
    }
    case Op::fmadd: case Op::fmsub: case Op::fnmadd: case Op::fnmsub: {
        const unsigned x = fd_(A), c = fd_(C), b = fd_(B), d = dd(D);
        a.f3(i.op == Op::fmsub || i.op == Op::fnmsub, d, x, c, b, true);
        if (i.op == Op::fnmadd || i.op == Op::fnmsub) fin_neg(d, true);
        return fin_d(D, d);
    }
    case Op::fmr: case Op::fneg: case Op::fabs_: case Op::fnabs: {
        const unsigned k = i.op == Op::fmr ? 0 : i.op == Op::fneg ? 2 : 1;
        if (D == B && i.op == Op::fmr) return;
        if (kF[B] >= 0 && kF[D] >= 0 && s.f[B] != DOBLE && muere1(D)) { // en simple
            a.f1(k, unsigned(kF[D]), unsigned(kF[B]), false);
            if (i.op == Op::fnabs) fin_neg(unsigned(kF[D]), false);
            s.f[D] = SIMPLE;
            return;
        }
        const bool j = justo(B);
        const unsigned x = fd_(B), d = dd(D);
        a.f1(k, d, x, true);
        if (i.op == Op::fnabs) fin_neg(d, true);
        fin_d(D, d);
        if (j) s.uno |= bit(D);
        return;
    }
    case Op::fsel: {
        suelta_nz();
        const bool sim = kF[B] >= 0 && kF[C] >= 0 && kF[D] >= 0 && s.f[B] != DOBLE && s.f[C] != DOBLE && muere1(D);
        if (kF[A] >= 0 && s.f[A] != DOBLE) a.fcmp0(unsigned(kF[A]), false); else { a.fcmp0(fd_(A), true); nv = 0; }
        if (sim) { a.fcsel(unsigned(kF[D]), unsigned(kF[C]), unsigned(kF[B]), GE, false); s.f[D] = SIMPLE; return; }
        const unsigned c = fd_(C), b = fd_(B), d = dd(D);
        a.fcsel(d, c, b, GE, true);
        return fin_d(D, d);
    }
    case Op::fctiw: case Op::fctiwz: {
        suelta_nz();
        const unsigned x = fd_(B), h = T(), t = T(), d = dd(D);
        a.a_entero(h, x, i.op == Op::fctiwz);
        a.fcmp(x, x, true);
        a.movz(t, 0x8000, 1);
        a.csel(h, t, h, VS);
        a.e(0xD2FFFF00u | t, 0, X(t)); // movz t, #0xFFF8, lsl #48
        a.log(Arm::O, h, h, t, false, true);
        a.fmov_dx(d, h);
        return fin_d(D, d);
    }
    case Op::frsqrte: case Op::fres: {
        const unsigned x = fd_(B);
        if (x != 28) a.f1(0, 28, x, true);
        auxiliar(i.op == Op::fres ? S_FRES : S_FRSQRTE);
        if (i.op == Op::fres) { const unsigned d = fv(D); a.a_simple(d, 28); return fin_s(D, d); }
        if (kF[D] >= 0 && muere1(D)) { a.f1(0, unsigned(kF[D]), 28, true); s.f[D] = DOBLE; s.uno &= ~bit(D); return; }
        return fin_d(D, 28);
    }
    case Op::fcmpu: case Op::fcmpo: case Op::ps_cmpu0: case Op::ps_cmpo0: {
        const bool sim = kF[A] >= 0 && kF[B] >= 0 && s.f[A] != DOBLE && s.f[B] != DOBLE;
        const unsigned x = sim ? unsigned(kF[A]) : fd_(A), z = sim ? unsigned(kF[B]) : fd_(B);
        suelta_nz();
        a.fcmp(x, z, !sim);
        return nuevo_nz(i.crfd(), DECIMAL);
    }
    case Op::ps_cmpu1: case Op::ps_cmpo1: {
        const unsigned x = fp(A), z = fp(B), p = TV(), q = TV();
        suelta_nz();
        a.carril_s(p, x, 1);
        a.carril_s(q, z, 1);
        a.fcmp(p, q, false);
        return nuevo_nz(i.crfd(), DECIMAL);
    }
    case Op::ps_add: case Op::ps_sub: case Op::ps_mul: case Op::ps_div: {
        const unsigned x = fp(A), z = fp(i.op == Op::ps_mul ? C : B), d = fv(D);
        a.p2(i.op == Op::ps_add ? Arm::PSUMA : i.op == Op::ps_sub ? Arm::PRESTA : i.op == Op::ps_mul ? Arm::PMUL : Arm::PDIV, d, x, z);
        return fin_p(D, d);
    }
    case Op::ps_muls0: case Op::ps_muls1: {
        const unsigned x = fp(A), z = i.op == Op::ps_muls0 && kF[C] >= 0 && s.f[C] != DOBLE ? unsigned(kF[C]) : i.op == Op::ps_muls0 ? fs(C) : fp(C), d = fv(D);
        a.pmul_el(d, x, z, i.op == Op::ps_muls1);
        return fin_p(D, d);
    }
    case Op::ps_madd: case Op::ps_msub: case Op::ps_nmadd: case Op::ps_nmsub: case Op::ps_madds0: case Op::ps_madds1: {
        const bool el = i.op == Op::ps_madds0 || i.op == Op::ps_madds1;
        const unsigned x = fp(A), b = fp(B), c = i.op == Op::ps_madds0 ? fs(C) : fp(C);
        const bool resta = i.op == Op::ps_msub || i.op == Op::ps_nmsub;
        unsigned t = kF[D] >= 0 && unsigned(kF[D]) != x && unsigned(kF[D]) != c ? unsigned(kF[D]) : TV(); // fmla suma sobre su destino
        if (resta) a.pneg(t, b); else if (t != b) a.p2(Arm::MOV8, t, b, b);
        if (el) a.pmla_el(t, x, c, i.op == Op::ps_madds1); else a.pmla(t, x, c);
        if (i.op == Op::ps_nmadd || i.op == Op::ps_nmsub) a.pneg(t, t);
        if (kF[D] >= 0 && t != unsigned(kF[D])) { a.p2(Arm::MOV8, unsigned(kF[D]), t, t); t = unsigned(kF[D]); }
        return fin_p(D, t);
    }
    case Op::ps_sum0: case Op::ps_sum1: {
        const unsigned x = fs(A), b = fp(B), t = TV();
        a.carril_s(t, b, 1);
        a.f2(2, t, x, t, false);
        nv = t - 28 + 1;
        const unsigned c = fp(C), u = TV();
        a.p2(Arm::MOV8, u, c, c);
        if (i.op == Op::ps_sum0) a.ins_s(u, 0, t, 0); else a.ins_s(u, 1, t, 0);
        if (kF[D] >= 0) { a.p2(Arm::MOV8, unsigned(kF[D]), u, u); return fin_p(D, unsigned(kF[D])); }
        return fin_p(D, u);
    }
    case Op::ps_sel: {
        const unsigned x = fp(A), c = fp(C), b = fp(B), t = TV();
        a.fcmge0(t, x);
        a.bsl(t, c, b);
        if (kF[D] >= 0) { a.p2(Arm::MOV8, unsigned(kF[D]), t, t); return fin_p(D, unsigned(kF[D])); }
        return fin_p(D, t);
    }
    case Op::ps_neg: { const unsigned x = fp(B), d = fv(D); a.pneg(d, x); return fin_p(D, d); }
    case Op::ps_abs: case Op::ps_nabs: { const unsigned x = fp(B), d = fv(D); a.pabs(d, x); if (i.op == Op::ps_nabs) a.pneg(d, d); return fin_p(D, d); }
    case Op::ps_mr: {
        if (D == B) return;
        if (justo(B)) s.uno |= bit(D); else s.uno &= ~bit(D);
        if (kF[B] >= 0 && kF[D] >= 0) { a.mov16(unsigned(kF[D]), unsigned(kF[B])); s.f[D] = s.f[B]; return; }
        const unsigned t = TV();
        if (kF[B] >= 0) { a_doble(B, true); a.mem(false, true, 4, unsigned(kF[B]), rCTX, ps(D)); }
        else if (kF[D] >= 0) { a.mem(true, true, 4, unsigned(kF[D]), rCTX, ps(B)); s.f[D] = DOBLE; }
        else { a.mem(true, true, 4, t, rCTX, ps(B)); a.mem(false, true, 4, t, rCTX, ps(D)); }
        return;
    }
    case Op::ps_merge00: case Op::ps_merge10: case Op::ps_merge11: {
        const unsigned x = i.op == Op::ps_merge00 ? fs(A) : fp(A), z = i.op == Op::ps_merge11 ? fp(B) : fs(B), d = fv(D);
        a.p2(i.op == Op::ps_merge00 ? Arm::ZIP1 : i.op == Op::ps_merge11 ? Arm::ZIP2 : Arm::EXT4, d, x, z);
        return fin_p(D, d);
    }
    case Op::ps_merge01: {
        const unsigned x = fs(A), z = fp(B);
        if (kF[D] >= 0 && unsigned(kF[D]) == z) { a.ins_s(z, 0, x, 0); return fin_p(D, z); }
        if (kF[D] >= 0 && unsigned(kF[D]) == x) { a.ins_s(x, 1, z, 1); return fin_p(D, x); }
        const unsigned d = fv(D);
        a.p2(Arm::MOV8, d, z, z);
        a.ins_s(d, 0, x, 0);
        return fin_p(D, d);
    }
    default: break;
    }
}

void Traductor::una(const Ins& i) {
    nt = nv = 0;
    const Efecto e = efecto(i);
    propios = e.pone.cr;
    if (e.raro) return raro(i, e.entero);
    ++cu.nativas;
    const unsigned D = i.d(), A = i.a(), B = i.b();
    switch (i.op) {
    case Op::nada: return;
    case Op::addic: case Op::addic_: case Op::subfic: case Op::addc: case Op::adde: case Op::addze: case Op::addme: case Op::subfc: case Op::subfe: case Op::subfze: case Op::subfme: return sumas(i);
    case Op::rlwinm: case Op::rlwimi: case Op::rlwnm: return rotar(i);
    case Op::crand: case Op::crandc: case Op::creqv: case Op::crnand: case Op::crnor: case Op::cror: case Op::crorc: case Op::crxor: {
        propios = 0;
        if (s.nz == int(D / 4)) { guarda_cr(ant.cr | crf(D / 4)); s.nz = -1; } else if (s.pend) guarda_cr(ant.cr);
        if (A == B && (i.op == Op::creqv || i.op == Op::crxor)) { a.logi(i.op == Op::creqv ? Arm::O : Arm::Y, rCR, rCR, i.op == Op::creqv ? crb(D) : ~crb(D)); return; }
        const unsigned x = T(), y_ = T();
        // El bit que interesa queda abajo; lo demás lo descarta bfi.
        if (A == 31) a.mov(x, rCR); else a.lsr(x, rCR, 31 - A);
        if (A == B && (i.op == Op::cror || i.op == Op::crand)) { a.bfi(rCR, x, 31 - D, 1); return; }
        if (A == B && (i.op == Op::crnor || i.op == Op::crnand)) { a.mvn(x, x); a.bfi(rCR, x, 31 - D, 1); return; }
        if (B == 31) a.mov(y_, rCR); else a.lsr(y_, rCR, 31 - B);
        const bool inv = i.op == Op::crandc || i.op == Op::crorc || i.op == Op::creqv;
        a.log(i.op == Op::crand || i.op == Op::crandc || i.op == Op::crnand ? Arm::Y : i.op == Op::crxor || i.op == Op::creqv ? Arm::OX : Arm::O, x, x, y_, inv);
        if (i.op == Op::crnand || i.op == Op::crnor) a.mvn(x, x);
        a.bfi(rCR, x, 31 - D, 1);
        return;
    }
    case Op::mcrf: { propios = 0; guarda_cr(ant.cr); if (s.nz == int(i.crfd())) s.nz = -1; const unsigned t = T(); a.ubfx(t, rCR, 28 - 4 * i.crfs(), 4); a.bfi(rCR, t, 28 - 4 * i.crfd(), 4); return; }
    case Op::mfcr: { guarda_cr(ant.cr); const unsigned d = gd(D); a.mov(d, rCR); return listo(D, d); }
    case Op::mtcrf: {
        uint32_t m = 0;
        for (unsigned k = 0; k < 8; ++k) if (i.w >> (19 - k) & 1) m |= crf(k);
        if (!m) return;
        if (s.nz >= 0 && (m & crf(unsigned(s.nz)))) s.nz = -1, s.pend = false;
        const unsigned x = g(D);
        if (m == ~0u) return a.mov(rCR, x);
if (__builtin_popcount(m) == 4) { const unsigned l = unsigned(__builtin_ctz(m)), t = T(); if (l) a.lsr(t, x, l); return a.bfi(rCR, l ? t : x, l, 4); }
        const unsigned t = T(), u = T();
        a.mov32(u, m);
        a.log(Arm::Y, t, x, u);
        a.log(Arm::Y, rCR, rCR, u, true);
        return a.log(Arm::O, rCR, rCR, t);
    }
    case Op::mfspr: case Op::mtspr: {
        const bool lee = i.op == Op::mfspr;
        const unsigned r = i.spr();
        if (r == 8 || r == 9) {
            const unsigned h = r == 8 ? rLR : rCTR;
            if (lee) { const unsigned d = gd(D); a.mov(d, h); return listo(D, d); }
            return a.mov(h, g(D));
        }
        if (r == 1) {
            if (lee) { const unsigned d = gd(D); a.mem(true, false, 2, d, rCTX, offsetof(PitCtx, xer)); a.bfi(d, rCA, 29, 1); return listo(D, d); }
            guarda_cr(ant.cr); // SO puede cambiar
            s.nz = -1;
            const unsigned x = g(D), t = T();
            a.ubfx(rCA, x, 29, 1);
            a.logi(Arm::Y, t, x, ~0x20000000u);
            return a.mem(false, false, 2, t, rCTX, offsetof(PitCtx, xer));
        }
        const int32_t o = int32_t(offsetof(PitCtx, gqr) + 4 * (r - 912));
        if (lee) { const unsigned d = gd(D); a.mem(true, false, 2, d, rCTX, o); return listo(D, d); }
        return a.mem(false, false, 2, g(D), rCTX, o);
    }
    case Op::lmw: case Op::stmw: {
        if (i.op == Op::stmw) for (unsigned r = D; r < 32; ++r) firme(r);
        const Dir d = dir(A, i.si(), 2);
        unsigned x = d.x;
        int32_t off = d.off;
        if (off < -256 || off + 4 * int32_t(31 - D) > 252 || (off & 3)) { mas(T3, x, off); x = T3; off = 0; } // T3 no lo usan los pares
        if (x != T3 && (x == T0 || x == T1)) { a.mov(T3, x, true); x = T3; }
        for (unsigned r = D; r < 32;) {
            const unsigned n = r + 1 < 32 ? 2 : 1;
            unsigned h[2];
            for (unsigned k = 0; k < n; ++k) {
                const unsigned q = r + k, t = k ? T1 : T0;
                if (i.op == Op::stmw) {
                    if (kG[q] >= 0) a.rev(t, unsigned(kG[q])); else { a.mem(true, false, 2, t, rCTX, int32_t(4 * q)); a.rev(t, t); }
                    h[k] = t;
                } else h[k] = kG[q] >= 0 ? unsigned(kG[q]) : t;
            }
            const int32_t o = off + 4 * int32_t(r - D);
            if (n == 2) a.par(i.op == Op::lmw, h[0], h[1], x, o); else a.mem(i.op == Op::lmw, false, 2, h[0], x, o);
            if (i.op == Op::lmw) for (unsigned k = 0; k < n; ++k) { a.rev(h[k], h[k]); olvida(r + k); if (kG[r + k] < 0) a.mem(false, false, 2, h[k], rCTX, int32_t(4 * (r + k))); }
            r += n;
        }
        return;
    }
    case Op::dcbz: {
        const unsigned t = T();
        if (A) a.sumar(t, g(A), g(B)); else a.mov(t, g(B));
        a.logi(Arm::Y, t, t, ~31u);
        con_base(t);
        a.par0(t, 0);
        return a.par0(t, 16);
    }
    case Op::psq_l: case Op::psq_lu: case Op::psq_lx: case Op::psq_lux: case Op::psq_st: case Op::psq_stu: case Op::psq_stx: case Op::psq_stux: {
        const bool idx = i.op == Op::psq_lx || i.op == Op::psq_lux || i.op == Op::psq_stx || i.op == Op::psq_stux;
        const bool act = i.op == Op::psq_lu || i.op == Op::psq_lux || i.op == Op::psq_stu || i.op == Op::psq_stux;
        const bool lee = i.op == Op::psq_l || i.op == Op::psq_lu || i.op == Op::psq_lx || i.op == Op::psq_lux;
        const unsigned q = idx ? i.psqx_i() : i.psq_i();
        const bool w = idx ? i.psqx_w() : i.psq_w();
        if (!lee) { // el dato, primero
            const unsigned x = kF[D] >= 0 && s.f[D] == SIMPLE && w ? unsigned(kF[D]) : fp(D, true);
            if (q) a.p2(Arm::MOV8, 28, x, x); else a.rev32v(31, x);
        }
        const unsigned lt = w ? 2 : 3;
        const Dir d = act ? actualiza(A, B, idx, i.psq_d(), lt) : idx ? dirx(A, B) : dir(A, i.psq_d(), lt);
        if (q) { // con enteros
            if (d.sabida && es_io(d.v)) a.mov32(T0, d.v);
            else if (d.off) { mas(T0, d.x, d.off); a.mov(T0, T0); } else a.mov(T0, d.x);
            a.mov32(T1, q | uint32_t(w) << 3);
            auxiliar(lee ? S_PSQ_L : S_PSQ_ST);
            if (lee) { const unsigned v = fv(D); if (v != 28) a.p2(Arm::MOV8, v, 28, 28); fin_p(D, v); }
        } else if (lee) {
            const unsigned v = fv(D);
            a.mem(true, true, lt, v, d.x, d.off);
            a.rev32v(v, v);
            if (w) { const unsigned t = v == 31 ? 30 : 31; a.fmov1(t); a.ins_s(v, 1, t, 0); }
            fin_p(D, v);
        } else {
            auto directo = [&] { a.mem(false, true, lt, 31, d.x, d.off); };
            auto lento = [&] { // una o dos palabras
                if (es_cola(d)) { // la segunda también va a la cola: su dirección no cuenta
                    a.fmov_xd(T2, 31);
                    a.rev(T2, T2);
                    auxiliar(S_COLA4);
                    if (w) return;
                    a.fmov_xd(T2, 31);
                    a.lsrx(T2, T2, 32);
                    a.rev(T2, T2);
                    return auxiliar(S_COLA4);
                }
                a.fmov_xd(T2, 31);
                a.rev(T2, T2);
                if (!w) a.mem(false, false, 2, T0, rCTX, offsetof(PitCtx, res));
                guardar_io(2);
                if (w) return;
                a.mem(true, false, 2, T0, rCTX, offsetof(PitCtx, res));
                a.sumi(T0, T0, 4);
                a.fmov_xd(T2, 31);
                a.lsrx(T2, T2, 32);
                a.rev(T2, T2);
                guardar_io(2);
            };
            acceso(d, A, idx, false, true, directo, lento);
        }
        return;
    }
    default: break;
    }
    if (i.op >= Op::lbz && i.op <= Op::stfiwx) return carga(i);
    if (i.op >= Op::fadds && i.op <= Op::ps_cmpo1) return decimal(i);
    entera(i);
}

void Traductor::tabla_saltos() { // T0: destino; la tabla va detrás del código
    const uint32_t N = f.fin - f.ini;
    if (l_tabla < 0) l_tabla = nueva();
    const unsigned t = T1;
    a.mov32(t, f.ini);
    a.restar(t, T0, t);
    a.mov32(T2, N);
    a.restar(CERO, t, T2, false, true);
    l_fuera = aparte([&] { salir_marco(); a.b_ext(S_INDIRECTO); });
    a.bcond(CS, l_fuera);
    a.salto(0x10000000u | T2, B19, l_tabla).fl = 0; // adr
    a.c.back().esc = X(T2);
    a.c.back().tipo = 0;
    a.e(0xB8A06800u | t << 16 | T2 << 5 | t, X(t) | X(T2), X(t), 3, 3); // ldrsw x17, [x18, x17]
    a.sumar(T2, T2, t, true);
    a.br(T2);
}

void Traductor::rama(const Ins& i, const Bloque& b) {
    nt = nv = 0;
    propios = lejos = 0;
    ++cu.nativas;
    const uint32_t sig = pc + 4;
    const bool siempre = i.op == Op::b || (i.bo() & 0x14) == 0x14;
    auto vivos_de = [&](uint32_t d) { return an.bl[size_t(an.donde.at((d - f.ini) / 4))].entra; };
    auto bl_de = [&](uint32_t d) { return size_t(an.donde.at((d - f.ini) / 4)); };
    (void)b;
    if (i.op == Op::b || i.op == Op::bc) {
        const uint32_t d = i.destino(pc);
        const bool dentro = d >= f.ini && d < f.fin;
        if (i.lk()) {
            if (siempre) return llamar(d);
            firmes();
            guarda_cr(ant.cr);
            normaliza(ant);
            const int fin = nueva();
            const Estado antes = s;
            condicional(i, [&] { return aparte([&] { llamar(d); a.b(fin); }); });
            pon(fin);
            s = antes;
            tras_llamada();
            return;
        }
        if (siempre) {
            if (!dentro) return a_otra(d);
            salida_[q_] = s;
            arista(an.bl[bl_de(d)].st, vivos_de(d));
            if (d != sig || !final_) a.b(l_bl[bl_de(d)]);
            return;
        }
        if (!dentro) lejos = P.ajena(P.func(d)) ? kArg.cr | P.sale[n_].cr : P.entra[size_t(P.func(d))].cr;
        const Estado s0 = s;
        // ¿Hace falta código en el camino tomado?
        bool directo = false;
        if (dentro) {
            std::vector<Mi> c;
            c.swap(a.c);
            arista(an.bl[bl_de(d)].st, vivos_de(d));
            directo = a.c.empty();
            a.c.swap(c);
            s = s0;
        }
        condicional(i, [&] {
            if (directo) return l_bl[bl_de(d)];
            return aparte([&] { if (dentro) { arista(an.bl[bl_de(d)].st, vivos_de(d)); a.b(l_bl[bl_de(d)]); } else a_otra(d); });
        });
        return;
    }
    const bool lr = i.op == Op::bclr;
    if (i.lk()) { // llamada por puntero
        const Vivos v = ant | kArg;
        firmes();
        guarda_cr(v.cr);
        normaliza(v);
        const int fin = nueva();
        auto hacer_ = [&] { a.mov(T0, lr ? rLR : rCTR); a.mov32(rLR, sig); a.bl_ext(S_INDIRECTO); };
        const Estado antes = s;
        if (siempre) hacer_();
        else { condicional(i, [&] { return aparte([&] { hacer_(); a.b(fin); }); }); pon(fin); }
        s = antes;
        tras_llamada();
        return;
    }
    auto salida = [&] {
        if (lr) return volver();
        firmes();
        const Vivos v = kArg | P.sale[n_] | ant;
        guarda_cr(v.cr);
        normaliza(v);
        a.mov(T0, rCTR);
        if (!f.tabla.empty()) return tabla_saltos();
        salir_marco();
        a.b_ext(S_INDIRECTO);
    };
    if (siempre) return salida();
    lejos = lr ? P.sale[n_].cr : ant.cr | kArg.cr | P.sale[n_].cr;
    condicional(i, [&] { return aparte([&] { salida(); }); });
}

void Traductor::bloque(size_t q) {
    Bloque& b = an.bl[q];
    q_ = q;
    s = b.st;
    if (final_) pon(l_bl[q]);
    const uint32_t N = b.fin - b.ini;
    std::vector<Vivos> v(N + 1);
    v[N] = b.sale;
    for (uint32_t k = N; k-- > 0;) v[k] = P.transferir(n_, an.in[b.ini + k], f.ini + 4 * (b.ini + k), v[k + 1], false);
    bool acaba = false;
    for (uint32_t k = 0; k < N; ++k) {
        const Ins i = an.in[b.ini + k];
        pc = f.ini + 4 * (b.ini + k);
        ant = v[k];
        des = v[k + 1];
        const bool salto = i.op == Op::b || i.op == Op::bc || i.op == Op::bclr || i.op == Op::bcctr;
        if (salto) {
            rama(i, b);
            acaba = !i.lk() && (i.op == Op::b || (i.bo() & 0x14) == 0x14);
        } else una(i);
        if (i.op == Op::rfi) { salir_marco(); a.ret(); acaba = true; }
    }
    if (acaba) return;
    nt = nv = 0;
    salida_[q] = s;
    if (b.fin == an.in.size()) return a_otra(f.fin); // la función sigue en la de al lado
    const size_t t = size_t(an.donde.at(b.fin));
    arista(an.bl[t].st, an.bl[t].entra);
}

bool Traductor::resolver(std::vector<Mi>& out) {
    // Junta lo apartado, reordena y calcula los saltos.
    for (size_t k = 0; k < frio.size(); ++k) {
        Frio& x = frio[k];
        const size_t o = a.c.size();
        etq[size_t(x.l)] = int(o);
        for (auto& e : x.e) etq[size_t(e.first)] = int(o + e.second);
        a.c.insert(a.c.end(), x.c.begin(), x.c.end());
    }
    // cmp w, #0 y un salto que es el único en mirarlo: cbz, cbnz, tbz o tbnz.
    std::vector<uint32_t> cortes;
    for (int e : etq) if (e >= 0) cortes.push_back(uint32_t(e));
    std::sort(cortes.begin(), cortes.end());
    for (size_t k = 1; k < a.c.size(); ++k) {
        Mi& z = a.c[k];
        if (!(z.fl & ULTIMO) || z.aj != B19) continue;
        const unsigned q = z.w & 15;
        if (q > NE && ((q != LT && q != GE) || largo)) continue;
        uint64_t cambia = 0;
        for (size_t j = k; j-- > 0 && k - j < 60;) {
            if (std::binary_search(cortes.begin(), cortes.end(), uint32_t(j + 1)) || (a.c[j].fl & FRENO)) break;
            Mi& x = a.c[j];
            if ((x.w & 0xFFFFFC1Fu) == 0x7100001Fu) {
                const unsigned r = x.w >> 5 & 31;
                if (cambia >> r & 1) break;
                if (q <= NE) z.w = 0x34000000u | (q == NE ? 1u << 24 : 0) | r;
                else { z.w = 0x36000000u | (q == LT ? 1u << 24 : 0) | 31u << 19 | r; z.aj = B14; }
                z.lee = X(r);
                z.fl = FRENO;
                x.w = 0;
                break;
            }
            if (x.fl & (LEE_NZ | ESCRIBE_NZ)) break;
            cambia |= x.esc;
        }
    }
    { // quita las anuladas
        std::vector<int> nueva_(a.c.size() + 1);
        std::vector<Mi> c;
        for (size_t k = 0; k < a.c.size(); ++k) { nueva_[k] = int(c.size()); if (a.c[k].w) c.push_back(a.c[k]); }
        nueva_[a.c.size()] = int(c.size());
        for (int& e : etq) if (e >= 0) e = nueva_[size_t(e)];
        a.c.swap(c);
    }
    if (op.reordenar) {
        cortes.clear();
        for (int e : etq) if (e >= 0) cortes.push_back(uint32_t(e));
        std::sort(cortes.begin(), cortes.end());
        reordenar(a.c, cortes);
    }
    const size_t cod = a.c.size();
    if (l_tabla >= 0) {
        etq[size_t(l_tabla)] = int(cod);
        for (uint32_t k = 0; k < an.in.size(); ++k) {
            Mi m;
            const auto it = an.donde.find(k);
            const bool es = it != an.donde.end() && std::binary_search(f.tabla.begin(), f.tabla.end(), f.ini + 4 * k);
            m.w = uint32_t(4 * ((es && k ? etq[size_t(l_bl[size_t(it->second)])] : etq[size_t(l_fuera)]) - int(cod)));
            m.tipo = 9;
            a.c.push_back(m);
        }
    }
    for (size_t k = 0; k < cod; ++k) {
        Mi& m = a.c[k];
        if (m.aj != B26 && m.aj != B19 && m.aj != B14) continue;
        const int64_t o = int64_t(etq[size_t(m.etq)]) - int64_t(k);
        if (m.aj == B26) m.w |= uint32_t(o) & 0x3FFFFFF;
        else if (m.aj == B19) {
            if (o < -(1 << 18) || o >= (1 << 18)) return false;
            m.w |= (uint32_t(o) & 0x7FFFF) << 5;
        } else {
            if (o < -(1 << 13) || o >= (1 << 13)) return false;
            m.w |= (uint32_t(o) & 0x3FFF) << 5;
        }
        m.aj = NADA;
    }
    out.swap(a.c);
    return true;
}

std::vector<Mi> Traductor::hacer() {
    std::vector<Mi> out;
    if (auto h = P.aj.directa.find(f.ini); h != P.aj.directa.end()) { // por puntero se llega aquí
        a.b_ext(S_FIJOS + int(P.fs.size()) + P.hle_idx.at(h->second));
        return std::move(a.c);
    }
    if (auto h = P.aj.hle.find(f.ini); h != P.aj.hle.end()) {
        const int e = S_FIJOS + int(P.fs.size()) + P.hle_idx.at(h->second);
        a.pagina(T1, e);
        a.lo12(T1, T1, e);
        a.b_ext(S_HLE);
        return std::move(a.c);
    }
    marco = an.llama;
    // Estado de entrada de cada bloque: se ensaya la traducción hasta que deja de cambiar.
    for (auto& b : an.bl) b.st = Estado{};
    salida_.resize(an.bl.size());
    an.bl[0].st = normal();
    std::vector<bool> toca(an.bl.size());
    toca[0] = true;
    Cuenta c0 = cu;
    for (size_t b = 0; b < an.bl.size(); ++b) l_bl.push_back(nueva());
    const size_t e0 = etq.size();
    for (bool cambio = true; cambio;) {
        cambio = false;
        for (size_t q = 0; q < an.bl.size(); ++q) {
            if (!toca[q]) continue;
            toca[q] = false;
            a.c.clear();
            frio.clear();
            etq.resize(e0);
            l_tabla = -1;
            bloque(q);
            Estado fin = salida_[q];
            fin.visto = true;
            for (int t : an.bl[q].sig) {
                Bloque& d = an.bl[size_t(t)];
                Estado n;
                if (d.antes == 1) n = fin;
                else if (!d.st.visto) { n = fin; n = junta(n, n, d.entra); }
                else n = junta(d.st, fin, d.entra);
                if (d.antes > 1 && std::binary_search(f.tabla.begin(), f.tabla.end(), f.ini + 4 * d.ini)) n = normal();
                if (!(n == d.st)) { d.st = n; toca[size_t(t)] = true; cambio = true; }
            }
        }
    }
    cu = c0;
    for (int intento = 0;; ++intento) {
        a.c.clear();
        frio.clear();
        etq.assign(e0, -1);
        l_tabla = -1;
        final_ = true;
        largo = intento > 0;
        cu = c0;
        if (marco) a.meter_lr();
        for (size_t q = 0; q < an.bl.size(); ++q) {
            if (!an.bl[q].st.visto) an.bl[q].st = normal(); // código al que nadie llega
            bloque(q);
        }
        if (resolver(out)) return out;
    }
}

} // namespace

Resultado traducir(const Imagen& im, const std::vector<Funcion>& fs, const Ajustes& aj, const Opciones& op) {
    Programa P(im, fs, aj, op);
    P.todo_vida();
    Resultado r;
    r.hle = P.hle;
    r.fuera.assign(aj.fuera.begin(), aj.fuera.end());
    for (auto& h : aj.directa) r.directa.push_back(h.first);
    r.f.resize(fs.size());
    std::atomic<size_t> sig{0};
    std::mutex m;
    auto trabaja = [&] {
        Cuenta c;
        uint64_t host = 0, guest = 0;
        for (size_t k; (k = sig++) < fs.size();) {
            r.f[k].ini = fs[k].ini;
            r.f[k].c = Traductor(P, k, c).hacer();
            host += r.f[k].c.size();
            guest += (fs[k].fin - fs[k].ini) / 4;
        }
        std::lock_guard<std::mutex> g(m);
        r.host += host;
        r.guest += guest;
        r.nativas += c.nativas;
        r.interpretadas += c.interpretadas;
        for (auto& x : c.raras) r.raras[x.first] += x.second;
        r.desconocidas.insert(r.desconocidas.end(), c.malas.begin(), c.malas.end());
    };
    unsigned n = op.hilos ? op.hilos : std::max(1u, std::thread::hardware_concurrency());
    std::vector<std::thread> h;
    while (--n) h.emplace_back(trabaja);
    trabaja();
    for (auto& t : h) t.join();
    std::sort(r.desconocidas.begin(), r.desconocidas.end());
    return r;
}

} // namespace pit
