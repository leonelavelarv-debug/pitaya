// Programas PowerPC al azar: se ejecutan con el intérprete y traducidos, y todo debe quedar igual.
//   azar CARPETA semilla cuantos [base] [io]
#include <set>
#include "maquina.hpp"
#include <random>

using namespace pit;
namespace {

std::mt19937_64 R;
bool g_leer = false;
unsigned al(unsigned n) { return unsigned(R() % n); }
int32_t entre(int a, int b) { return a + int(al(unsigned(b - a + 1))); }
bool uno_de(unsigned n) { return !al(n); }

constexpr uint32_t kCod = 0x80004000, kDat = 0x80100000, kSim = 0x80104000, kDob = 0x80106000, kTab = 0x80108000, kR2 = 0x80100800, kR13 = 0x80104800, kPilaJ = 0x80200000, kFin = 0x80200100;
// r31: enteros, r30: simples, r29: dobles. No se escriben.
inline bool g_limpiar = false; // tras cada llamada directa: con el motor de por medio no vuelven parejas
struct Gen {
    std::vector<uint32_t> c, tab;
    std::vector<uint32_t> ini, pub; // funciones ya hechas; las que se llaman por puntero
    uint32_t pc() const { return kCod + 4 * uint32_t(c.size()); }
    void e(uint32_t w) { c.push_back(w); }
    void D_(unsigned op, unsigned d, unsigned a, int32_t i) { e(op << 26 | d << 21 | a << 16 | (uint32_t(i) & 0xFFFF)); }
    void X_(unsigned op, unsigned d, unsigned a, unsigned b, unsigned xo, unsigned rc = 0) { e(op << 26 | d << 21 | a << 16 | b << 11 | xo << 1 | rc); }
    void A_(unsigned op, unsigned d, unsigned a, unsigned b, unsigned cc, unsigned xo) { e(op << 26 | d << 21 | a << 16 | b << 11 | cc << 6 | xo << 1); }
    static unsigned lib() { static const unsigned q[] = {0, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 15, 18, 22, 23, 24, 25, 26, 27, 28}; return q[al(21)]; }
    static unsigned libp() { unsigned r; do r = lib(); while (!r); return r; }
    static unsigned cual() { return uno_de(12) ? (const unsigned[]){1, 2, 13, 29, 30, 31}[al(6)] : lib(); }
    static unsigned fs() { static const unsigned q[] = {0, 1, 2, 3, 4, 5, 6, 7, 14, 15, 20, 21, 22, 23, 24, 25}; return q[al(16)]; }
    static unsigned fd() { static const unsigned q[] = {8, 9, 10, 11, 12, 13, 16, 17, 18, 19, 26, 27, 28, 29, 30, 31}; return q[al(16)]; }
    static unsigned ff() { return al(2) ? fs() : fd(); }
    void li32(unsigned r, uint32_t v) {
        if (uno_de(3) && !(v & 0x8000)) { D_(15, r, 0, int32_t(v >> 16)); D_(24, r, r, int32_t(v & 0xFFFF)); }
        else { D_(15, r, 0, int32_t((v + 0x8000) >> 16)); D_(14, r, r, int32_t(v)); }
    }
    void entera() {
        static const unsigned tres[] = {266, 40, 10, 8, 138, 136, 235, 75, 11};
        static const unsigned logi[] = {28, 60, 444, 412, 316, 476, 124, 284, 24, 536, 792};
        const unsigned rc = uno_de(4);
        switch (al(15)) {
        case 0: D_(14, lib(), cual(), entre(-32768, 32767)); break;
        case 1: D_(15, lib(), uno_de(3) ? 0 : cual(), entre(-32768, 32767)); break;
        case 2: D_((const unsigned[]){12, 13, 8, 7}[al(4)], lib(), cual(), entre(-32768, 32767)); break;
        case 3: case 4: X_(31, lib(), cual(), cual(), tres[al(9)], rc); break;
        case 5: X_(31, lib(), cual(), 0, (const unsigned[]){202, 234, 200, 232, 104}[al(5)], rc); break;
        case 6: case 7: X_(31, cual(), lib(), cual(), logi[al(11)], rc); break;
        case 8: D_(24 + al(6), cual(), lib(), entre(0, 65535)); break;
        case 9: X_(31, cual(), lib(), al(32), 824, rc); break;
        case 10: X_(31, cual(), lib(), 0, (const unsigned[]){954, 922, 26}[al(3)], rc); break;
        case 11: case 12: e((uno_de(3) ? 20u : 21u) << 26 | cual() << 21 | lib() << 16 | al(32) << 11 | al(32) << 6 | al(32) << 1 | rc); break;
        case 13: if (al(2)) { const unsigned r = cual(); X_(31, r, lib(), r, 444); } else e(23u << 26 | cual() << 21 | lib() << 16 | cual() << 11 | al(32) << 6 | al(32) << 1 | rc); break;
        case 14: { // división con divisor válido
            const unsigned q = lib();
            D_(24, cual(), q, 1);
            e(21u << 26 | q << 21 | q << 16 | 0 << 11 | 1 << 6 | 31 << 1);
            X_(31, lib(), cual(), q, al(2) ? 491 : 459, rc);
            break;
        }
        }
    }
    void cr() {
        switch (al(8)) {
        case 0: X_(31, lib(), 0, 0, 19); break;
        case 1: e(31u << 26 | cual() << 21 | (uno_de(2) ? 1u << al(8) : al(256)) << 12 | 144 << 1); break;
        case 2: e(19u << 26 | al(8) << 23 | al(8) << 18); break;
        case 3: case 4: case 5: { const unsigned d = al(32), a = al(32), b = uno_de(3) ? a : al(32); X_(19, d, a, b, (const unsigned[]){257, 129, 289, 225, 33, 449, 417, 193}[al(8)]); break; }
        case 6: e(31u << 26 | lib() << 21 | 1u << 16 | 339 << 1); break;
        case 7: e(31u << 26 | cual() << 21 | 1u << 16 | 467 << 1); break;
        }
    }
    void comparar(unsigned f) {
        switch (al(5)) {
        case 0: e(11u << 26 | f << 23 | cual() << 16 | (uint32_t(uno_de(2) ? entre(-3, 3) : entre(-32768, 32767)) & 0xFFFF)); break;
        case 1: e(10u << 26 | f << 23 | cual() << 16 | (uno_de(2) ? al(4) : al(65536))); break;
        case 2: e(31u << 26 | f << 23 | cual() << 16 | cual() << 11 | (al(2) ? 32u << 1 : 0)); break;
        case 3: e(63u << 26 | f << 23 | ff() << 16 | ff() << 11 | (al(2) ? 32u << 1 : 0)); break;
        case 4: e(4u << 26 | f << 23 | fs() << 16 | fs() << 11 | (const unsigned[]){0, 32, 64, 96}[al(4)] << 1); break;
        }
    }
    struct B { unsigned r; int32_t d; };
    B base(uint32_t zona, uint32_t tam, unsigned n) { // un registro y un desplazamiento dentro de la zona
        const uint32_t a = zona + (al(tam - 64) & ~(n - 1));
        const unsigned fijo = zona == kDat ? 31 : zona == kSim ? 30 : 29;
        switch (al(6)) {
        case 0: if (zona == kDat) return {2, int32_t(a - kR2)}; break;
        case 1: if (zona != kDat) return {13, int32_t(a - kR13)}; break;
        case 2: { const unsigned q = libp(); const int32_t d = entre(-2000, 2000) & ~7; li32(q, a - uint32_t(d)); return {q, d}; }
        case 3: { const unsigned q = libp(); const int32_t d = entre(-300, 300) & ~7; D_(14, q, fijo, int32_t(a - zona) - d); return {q, d}; }
        }
        return {fijo, int32_t(a - zona)};
    }
    B indice(uint32_t zona, uint32_t tam, unsigned n) { // (base, registro con el índice)
        const unsigned q = lib();
        unsigned top = 31;
        while ((1u << (32 - top)) < tam - 64) --top;
        unsigned lo = 31;
        while ((1u << (31 - lo)) < n) --lo;
        e(21u << 26 | cual() << 21 | q << 16 | al(32) << 11 | (top + 1) << 6 | lo << 1);
        return {zona == kDat ? 31u : zona == kSim ? 30u : 29u, int32_t(q)};
    }
    void memoria() {
        static const unsigned op[] = {32, 34, 40, 42, 36, 38, 44}, opx[] = {23, 87, 279, 343, 151, 215, 407, 790, 534, 918, 662}, tam[] = {4, 1, 2, 2, 4, 1, 2, 2, 4, 2, 4};
        switch (al(10)) {
        case 0: case 1: case 2: case 3: { const unsigned k = al(7); const B b = base(kDat, 0x3000, tam[k]); D_(op[k], k < 4 ? lib() : cual(), b.r, b.d); break; }
        case 4: case 5: { const unsigned k = al(11); const B b = indice(kDat, 0x3000, tam[k]); X_(31, k < 4 || k == 7 || k == 8 ? lib() : cual(), b.r, unsigned(b.d), opx[k]); break; }
        case 6: { // con actualización
            const unsigned k = al(7), q = libp();
            unsigned d = k < 4 ? lib() : cual();
            if (k < 4) while (d == q) d = lib();
            D_(14, q, 31, int32_t(al(0x2000) & ~3u) + 512);
            for (unsigned n = 1 + al(3); n--;) D_(op[k] + 1, d, q, entre(-40, 40) & ~3);
            break;
        }
        case 7: { // con índice y actualización
            const unsigned k = al(7), q = libp();
            unsigned i = lib(), d = k < 4 ? lib() : cual();
            while (i == q) i = lib();
            if (k < 4) while (d == q) d = lib();
            D_(14, q, 31, int32_t(al(0x1000) & ~3u));
            e(21u << 26 | cual() << 21 | i << 16 | al(32) << 11 | 24 << 6 | 29 << 1);
            X_(31, d, q, i, opx[k] + 32);
            break;
        }
case 8: { const unsigned d = 14 + al(18); const int32_t o = -int32_t(4 * al(60)) - 128; D_(47, d, 1, o); for (unsigned k = al(3); k--;) entera(); D_(46, d, 1, o); break; }
        case 9: { const unsigned q = libp(); D_(14, q, 31, int32_t(al(0x2000))); X_(31, 0, al(2) ? 0 : 31, q, 1014); if (c.back() >> 16 & 31) { c.back() &= ~(31u << 16); } break; }
        }
    }
    void mem_decimal() {
        const unsigned n = al(12);
        if (n < 3) { const B b = base(kSim, 0x1800, 4); D_(48, ff(), b.r, b.d); }
        else if (n < 5) { const B b = base(kSim, 0x1800, 4); D_(52, fs(), b.r, b.d); }
        else if (n == 5) { const B b = base(kDob, 0x1800, 8); D_(al(2) ? 50 : 54, fd(), b.r, b.d); }
        else if (n == 6) { const B b = indice(kSim, 0x1800, 4); X_(31, fs(), b.r, unsigned(b.d), al(2) ? 535 : 663); }
        else if (n == 7) { const B b = indice(kDob, 0x1800, 8); X_(31, fd(), b.r, unsigned(b.d), al(2) ? 599 : 727); }
        else if (n == 8) { const unsigned q = libp(); D_(14, q, 30, int32_t(al(0x1000) & ~3u) + 64); for (unsigned k = 1 + al(3); k--;) D_(al(2) ? 49 : 53, fs(), q, entre(-4, 4) * 4); }
        else { // psq
            const unsigned g = uno_de(3) ? 2 + al(6) : 0, w = uno_de(3);
            const bool lee = al(2), act = uno_de(3);
            const unsigned q = act ? libp() : 30, f = lee ? ff() : fs();
            if (act) D_(14, q, 30, int32_t(al(0x1000) & ~3u) + 64);
            const int32_t d = act ? entre(-8, 8) * 4 : int32_t(al(500)) * 4;
            e(((lee ? 56u : 60u) + act) << 26 | f << 21 | q << 16 | w << 15 | g << 12 | (uint32_t(d) & 0xFFF));
        }
    }
    void decimal() {
        const unsigned d = fs(), a = fs(), b = fs(), cc = fs();
        switch (al(22)) {
        // en estas, cualquier operando puede ser un doble
        case 0: case 1: A_(59, d, ff(), ff(), 0, 21); break;
        case 2: A_(59, d, ff(), ff(), 0, 20); break;
        case 3: case 4: A_(59, d, ff(), 0, ff(), 25); break;
        case 5: A_(59, d, ff(), ff(), 0, 18); break;
        case 6: case 7: A_(59, d, ff(), ff(), ff(), 28 + al(4)); break;
        case 8: A_(63, fd(), ff(), ff(), 0, 20 + al(2)); break;
        case 9: A_(63, fd(), ff(), 0, ff(), 25); break;
        case 10: A_(63, fd(), ff(), ff(), ff(), 28 + al(4)); break;
        case 11: A_(63, fd(), ff(), ff(), ff(), 23); break;
        case 12: A_(63, d, a, b, cc, 23); break;
        case 13: X_(63, d, 0, ff(), 12); break;
        case 14: { const unsigned x = (const unsigned[]){72, 40, 264, 136}[al(4)]; if (al(2)) X_(63, d, 0, b, x); else X_(63, fd(), 0, ff(), x); break; }
        case 15: { const unsigned f = fd(); X_(63, f, 0, ff(), al(2) ? 15 : 14); const B i = indice(kDat, 0x3000, 4); X_(31, f, i.r, unsigned(i.d), 983); break; }
        case 16: A_(4, d, a, b, cc, (const unsigned[]){10, 11, 14, 15, 23, 28, 29, 30, 31}[al(9)]); break;
        case 17: A_(4, d, a, b, 0, (const unsigned[]){18, 20, 21}[al(3)]); break;
        case 18: A_(4, d, a, 0, cc, (const unsigned[]){12, 13, 25}[al(3)]); break;
        case 19: X_(4, d, a, b, (const unsigned[]){528, 560, 592, 624}[al(4)]); break;
        case 20: X_(4, d, 0, b, (const unsigned[]){40, 72, 136, 264}[al(4)]); break;
        case 21: if (uno_de(3)) { if (al(2)) A_(63, fd(), 0, fd(), 0, 26); else A_(59, d, 0, b, 0, 24); } else A_(4, d, 0, b, 0, al(2) ? 24 : 26); break;
        }
    }
    void io() {
        static const unsigned op[] = {32, 34, 40, 42, 36, 38, 44, 52};
        const unsigned k = al(8), q = libp();
        const uint32_t a = uno_de(2) ? 0xCC008000u : 0xCC000000u + al(0x8000) * 4;
        const unsigned d = k < 4 ? lib() : k == 7 ? fs() : cual();
        if (al(2)) { D_(15, q, 0, int32_t((a + 0x8000) >> 16)); D_(op[k], d == q && k < 7 ? 0 : d, q, int32_t(int16_t(a))); return; }
        if (k < 4 && !g_leer) return;
        // dirección que el compilador no conoce
        D_(32, q, 31, 0x3FF0); // ahí hay 0xCC008000
        D_(op[k], d, q, uno_de(2) ? 0 : entre(-16, 16) * 4);
        // y otra vez con el mismo puntero, como hace GXInit
        if (d != q || k > 3) for (unsigned v = al(4); v--;) { const unsigned j = 4 + al(4); D_(op[j], j == 7 ? fs() : cual(), q, uno_de(2) ? 0 : entre(-16, 16) * 4); }
    }
    void raras() {
        switch (al(7)) {
        case 0: X_(31, lib(), cual(), cual(), 266 | 512); break;
        case 1: X_(31, 3 + al(4), 31, 1 + al(12), 597); break;
        case 2: X_(31, 3 + al(4), 31, 1 + al(12), 725); break;
        case 3: e(31u << 26 | lib() << 21 | 12u << 16 | 8u << 11 | 371 << 1); break;
        case 4: { const unsigned g = 912 + 2 + al(6), r = lib(); li32(r, (al(2) ? 4 + al(4) : 0) | al(64) << 8 | (al(2) ? 4 + al(4) : 0) << 16 | al(64) << 24); e(31u << 26 | r << 21 | (g & 31) << 16 | (g >> 5) << 11 | 467 << 1); break; }
        case 5: { const unsigned q = lib(); e(31u << 26 | q << 21 | (al(2) ? 8u : 9u) << 16 | 339 << 1); break; }
        case 6: X_(31, lib(), cual(), cual(), 138 | 512, 1); break;
        }
    }
    unsigned hondo = 0;
    bool bucle = false, marco = false;
    void limpia() { // deja en un valor conocido lo que una llamada por puntero puede dar por perdido
        const unsigned t = 12;
        D_(14, t, 0, 0x1234);
        e(31u << 26 | t << 21 | 0xFFu << 12 | 144 << 1);
        D_(12, t, t, 1);
        for (unsigned f = 0; f < 14; ++f) e(56u << 26 | f << 21 | 30u << 16 | 8 * f);
    }
    void condicional(std::vector<size_t>& fix) {
        const unsigned f = al(8);
        if (!uno_de(4)) comparar(f);
        unsigned bo = al(2) ? 12 : 4, bi = 4 * f + al(4);
        fix.push_back(c.size());
        e(16u << 26 | bo << 21 | bi << 16);
    }
    void parche(size_t k) { c[k] |= uint32_t((c.size() - k) * 4) & 0xFFFC; }
    void varias(unsigned n) {
        while (n--) {
            const unsigned k = al(100);
            if (k < 30) entera();
            else if (k < 45) memoria();
            else if (k < 57) mem_decimal();
            else if (k < 75) decimal();
            else if (k < 79) cr();
            else if (k < 81) comparar(al(8));
            else if (k < 83) io();
            else if (k < 85) raras();
            else if (hondo > 3) entera();
            else if (k < 92) { // si, o si no
                std::vector<size_t> x;
                condicional(x);
                ++hondo;
                varias(1 + al(5));
                if (al(2)) { const size_t j = c.size(); e(18u << 26); parche(x[0]); varias(1 + al(5)); c[j] |= uint32_t((c.size() - j) * 4); }
                else parche(x[0]);
                --hondo;
            } else if (k < 95 && !bucle) {
                const unsigned r = lib();
                D_(14, r, 0, 1 + int32_t(al(5)));
                e(31u << 26 | r << 21 | 9u << 16 | 467 << 1);
                const size_t j = c.size();
                bucle = true;
                ++hondo;
                varias(2 + al(7));
                --hondo;
                bucle = false;
                if (uno_de(4)) { const unsigned f = al(8); comparar(f); e(16u << 26 | (al(2) ? 8u : 0u) << 21 | (4 * f + al(4)) << 16 | (uint32_t((j - c.size()) * 4) & 0xFFFC)); }
                else e(16u << 26 | 16u << 21 | (uint32_t((j - c.size()) * 4) & 0xFFFC));
            } else if (k < 98 && marco && !bucle && !ini.empty()) {
                if (al(3) || pub.empty()) {
                    const uint32_t d = ini[al(unsigned(ini.size()))];
                    if (uno_de(5)) { const unsigned f = al(8); comparar(f); e(16u << 26 | (al(2) ? 12u : 4u) << 21 | (4 * f + al(4)) << 16 | ((d - pc()) & 0xFFFC) | 1); }
                    else e(18u << 26 | ((d - pc()) & 0x3FFFFFC) | 1);
                    if (g_limpiar) limpia();
                } else {
                    limpia();
                    li32(12, pub[al(unsigned(pub.size()))]);
                    const bool lr = uno_de(4);
                    e(31u << 26 | 12u << 21 | (lr ? 8u : 9u) << 16 | 467 << 1);
                    e(19u << 26 | 20u << 21 | (lr ? 16u : 528u) << 1 | 1);
                    limpia();
                }
            } else if (!bucle) { // tabla de saltos
                const unsigned r = lib(), casos = 2 + al(5);
                e(21u << 26 | cual() << 21 | r << 16 | al(32) << 11 | 29 << 6 | 31 << 1);
                e(10u << 26 | r << 16 | (casos - 1));
                const size_t fuera = c.size();
                e(16u << 26 | 12u << 21 | 1u << 16);
                const uint32_t t = kTab + 4 * uint32_t(tab.size());
                const unsigned q = libp();
                e(21u << 26 | r << 21 | 0u << 16 | 2 << 11 | 0 << 6 | 29 << 1);
                li32(q, t);
                X_(31, q, q, 0, 23);
                e(31u << 26 | q << 21 | 9u << 16 | 467 << 1);
                e(19u << 26 | 20u << 21 | 528 << 1);
                const size_t t0 = tab.size();
                tab.resize(t0 + casos);
                std::vector<size_t> j;
                ++hondo;
                for (unsigned k2 = 0; k2 < casos; ++k2) { tab[t0 + k2] = pc(); varias(1 + al(3)); j.push_back(c.size()); e(18u << 26); }
                --hondo;
                for (size_t x : j) c[x] |= uint32_t((c.size() - x) * 4);
                parche(fuera);
            }
        }
    }
    uint32_t funcion(unsigned n) {
        const uint32_t d = pc();
        const bool publica = uno_de(3);
        marco = al(3);
        const unsigned tam = 16 * (1 + al(6));
        if (marco) { D_(37, 1, 1, -int32_t(tam)); e(31u << 26 | 0u << 21 | 8u << 16 | 339 << 1); D_(36, 0, 1, int32_t(tam) + 4); }
        if (publica) limpia();
        varias(n);
        if (uno_de(4) && !marco) { const unsigned f = al(8); comparar(f); e(19u << 26 | (al(2) ? 12u : 4u) << 21 | (4 * f + al(4)) << 16 | 16 << 1); varias(3); }
        if (marco) { D_(32, 0, 1, int32_t(tam) + 4); e(31u << 26 | 0u << 21 | 8u << 16 | 467 << 1); D_(14, 1, 1, int32_t(tam)); }
        if (uno_de(6) && !ini.empty() && !publica) e(18u << 26 | ((ini[al(unsigned(ini.size()))] - pc()) & 0x3FFFFFC)); // salto sin regreso
        else e(0x4E800020);
        if (al(2)) e(0);
        ini.push_back(d);
        if (publica) pub.push_back(d);
        return d;
    }
};

struct Paso { uint64_t pc; uint32_t v; };
int g_reg = -1; // REG=n: primer valor distinto de ese registro
std::vector<Paso> g_ref, g_arm;
uint32_t g_mira = 0; // MIRA=dirección: quién cambia esa palabra

std::set<uint32_t> g_guarda; // al volver de estas, f14-f31 quedan como estaban (el motor no los toca)
bool referencia(PitCtx* c, uint32_t pc, uint64_t max, uint32_t fin = kFin) {
    c->lr = fin;
    struct Marco { uint32_t vuelve; double ps[18][2]; };
    std::vector<Marco> pila;
    auto entrar = [&](uint32_t d) {
        if (!g_guarda.count(d)) return;
        pila.push_back({c->lr & ~3u, {}});
        std::memcpy(pila.back().ps, &c->ps[14], sizeof pila.back().ps);
    };
    for (;;) {
        while (!pila.empty() && pila.back().vuelve == pc) { std::memcpy(&c->ps[14], pila.back().ps, sizeof pila.back().ps); pila.pop_back(); }
        if (pc == fin) break;
        if (!max--) return false;
        uint32_t w;
        std::memcpy(&w, c->mem + pc, 4);
        w = __builtin_bswap32(w);
        const Ins i = decodificar(w);
        if (i.op == Op::b || i.op == Op::bc || i.op == Op::bclr || i.op == Op::bcctr) {
            bool va = true;
            if (i.op != Op::b) {
                if (!(i.bo() & 4)) { --c->ctr; va = (c->ctr == 0) == bool(i.bo() & 2); }
                if (!(i.bo() & 16)) va = va && bool(c->cr >> (31 - i.bi()) & 1) == bool(i.bo() & 8);
            }
            const uint32_t d = i.op == Op::bclr ? c->lr : i.op == Op::bcctr ? c->ctr : i.destino(pc);
            if (i.lk()) { if (va || true) c->lr = va ? pc + 4 : c->lr; }
            const bool sale = va && (i.lk() || d < pc || d > pc);
            pc = va ? d & ~3u : pc + 4;
            if (sale) entrar(pc);
            continue;
        }
        uint32_t m0 = 0, m1 = 0;
        if (g_mira) std::memcpy(&m0, c->mem + g_mira, 4);
        pit_interpretar(c, pc, w);
        if (g_mira) { std::memcpy(&m1, c->mem + g_mira, 4); if (m0 != m1) std::printf("  ref  %08X %-8s %08x -> %08x\n", pc, nombre(i.op), __builtin_bswap32(m0), __builtin_bswap32(m1)); }
        if (g_reg >= 0 && g_ref.size() < 2000000 && (g_ref.empty() || g_ref.back().v != c->gpr[g_reg])) g_ref.push_back({pc, c->gpr[g_reg]});
        if (!g_fatal.empty()) return false;
        pc += 4;
        entrar(pc);
    }
    return true;
}
void be(uint8_t* p, uint32_t v) { v = __builtin_bswap32(v); std::memcpy(p, &v, 4); }

} // namespace

// azar --dol archivo palabras: un ejecutable grande, para medir cuánto tarda el compilador.
int hacer_dol(const char* ruta, size_t palabras) {
    Gen G;
    R.seed(7);
    // arranque: r2 y r13, como __init_registers
    G.e(0x3C400000u | kR2 >> 16); G.e(0x60420000u | (kR2 & 0xFFFF)); G.e(0x3DA00000u | kR13 >> 16); G.e(0x61AD0000u | (kR13 & 0xFFFF)); G.e(0x4E800020);
    while (G.c.size() < palabras) { if (G.ini.size() > 400) G.ini.erase(G.ini.begin(), G.ini.begin() + 200), G.pub.clear(); G.funcion(3 + al(50)); }
    std::vector<uint8_t> d(0x100 + 4 * G.c.size() + 4 * G.tab.size());
    be(&d[0], 0x100); be(&d[0x48], kCod); be(&d[0x90], uint32_t(4 * G.c.size()));
    be(&d[7 * 4], uint32_t(0x100 + 4 * G.c.size())); be(&d[0x48 + 7 * 4], 0x80E00000u); be(&d[0x90 + 7 * 4], uint32_t(4 * G.tab.size()));
    be(&d[0xE0], kCod);
    for (size_t k = 0; k < G.c.size(); ++k) be(&d[0x100 + 4 * k], G.c[k]);
    for (size_t k = 0; k < G.tab.size(); ++k) be(&d[0x100 + 4 * (G.c.size() + k)], G.tab[k]);
    std::ofstream(ruta, std::ios::binary).write(reinterpret_cast<char*>(d.data()), std::streamsize(d.size()));
    return 0;
}

int main(int n, char** v) {
    if (n == 4 && std::string(v[1]) == "--dol") return hacer_dol(v[2], size_t(std::atol(v[3])));
    const std::string dir = v[1];
    const uint64_t sem = std::strtoull(v[2], nullptr, 0);
    const int cuantos = std::atoi(v[3]);
    Opciones op;
    op.base = n > 4 ? std::strtoull(v[4], nullptr, 0) : 0;
    op.reordenar = n <= 5 || std::string(v[5]) != "sin";
    op.comprobar_leer = n > 5 && std::string(v[5]) == "todo";
    g_leer = op.comprobar_leer;
    op.hilos = 1;
    const bool wc = n > 6 && std::string(v[6]) == "wc", motor = wc || (n > 6 && std::string(v[6]) == "motor");
    g_limpiar = wc; // con --cola y funciones que pasan por el motor
    op.cola = motor;
    uint8_t *A = memoria_juego(), *B = memoria_juego();
    if (const char* q = std::getenv("MIRA")) g_mira = uint32_t(std::strtoul(q, nullptr, 16));
    if (const char* q = std::getenv("REG")) g_reg = std::atoi(q);
    uint64_t directos = 0, total = 0, g = 0, h = 0;
    for (int t = 0; t < cuantos; ++t) {
        R.seed(sem + uint64_t(t));
        Gen G;
        const unsigned nf = 1 + al(6);
        uint32_t entra = 0;
        for (unsigned k = 0; k < nf; ++k) entra = G.funcion(3 + al((sem + uint64_t(t)) % 3 == 0 ? 12 : 50));
        // imagen
        Imagen im;
        im.entrada = kCod;
        Tramo tc, td;
        tc.dir = kCod; tc.codigo = true; tc.datos.resize(G.c.size() * 4);
        for (size_t k = 0; k < G.c.size(); ++k) be(&tc.datos[4 * k], G.c[k]);
        td.dir = kTab; td.datos.resize(G.tab.size() * 4 + 4 * G.pub.size() + 4);
        for (size_t k = 0; k < G.tab.size(); ++k) be(&td.datos[4 * k], G.tab[k]);
        for (size_t k = 0; k < G.pub.size(); ++k) be(&td.datos[4 * (G.tab.size() + k)], G.pub[k]);
        std::memset(A + kDat, 0, 0x20000);
        for (uint32_t k = 0; k < 0x3000; k += 4) be(A + kDat + k, uno_de(4) ? al(16) : uint32_t(R()));
        be(A + kDat + 0x3FF0, 0xCC008000u);
        for (uint32_t k = 0; k < 0x2000; k += 4) { const float f = uno_de(8) ? 0.0f : float(entre(-4000, 4000)) / float(1 << al(12)); uint32_t b; std::memcpy(&b, &f, 4); be(A + kSim + k, b); }
        for (uint32_t k = 0; k < 0x2000; k += 8) { const double f = double(int64_t(R())) * std::ldexp(1.0, -int(al(70))); uint64_t b; std::memcpy(&b, &f, 8); be(A + kDob + k, uint32_t(b >> 32)); be(A + kDob + k + 4, uint32_t(b)); }
        std::memset(A + kPilaJ - 0x4000, 0, 0x4000);
        std::memcpy(A + kCod, tc.datos.data(), tc.datos.size());
        std::memcpy(A + kTab, td.datos.data(), td.datos.size());
        if (motor) std::memcpy(B + kCod, tc.datos.data(), tc.datos.size()), std::memcpy(B + kTab, td.datos.data(), td.datos.size());
        im.tramos = {tc, td};
        std::memcpy(B + kDat, A + kDat, 0x20000);
        std::memset(B + kPilaJ - 0x4000, 0, 0x4000);
        Ajustes aj;
        aj.fijo = {{2, kR2}, {13, kR13}};
        aj.exacta = {entra};
        std::map<uint32_t, std::string> sim;
        for (uint32_t d : G.ini) sim[d] = "f";
        if (motor) for (uint32_t d : G.pub) if (d != entra && uno_de(2)) aj.fuera.insert(d);
        g_guarda.clear();
        if (wc) g_guarda = aj.fuera;
        const auto fs = buscar_funciones(im, sim, aj);
        Resultado r = traducir(im, fs, aj, op);
        g += r.guest; h += r.host;
        std::string e;
        Enlace en;
        en.puertas = wc;
        const std::string obj = dir + "/azar.o", elf = dir + "/azar.elf";
        if (!escribir_elf(obj, im, r, en, e) || !enlazar(obj, elf, dir, motor, wc)) { std::printf("semilla %llu: %s\n", (unsigned long long)(sem + unsigned(t)), e.c_str()); return 1; }
        PitCtx* a = static_cast<PitCtx*>(aligned_alloc(16, (sizeof(PitCtx) + 15) & ~size_t(15)));
        std::memset(a, 0, sizeof *a);
        for (auto& x : a->gpr) x = uno_de(4) ? al(40) : uint32_t(R());
        a->gpr[1] = kPilaJ - 0x1000; a->gpr[2] = kR2; a->gpr[13] = kR13; a->gpr[31] = kDat; a->gpr[30] = kSim; a->gpr[29] = kDob;
        a->cr = uint32_t(R()); a->ctr = al(100); a->ca = al(2); a->xer = al(8) ? 0 : 0x80000000u;
        for (auto& x : a->ps) { x[0] = double(float(entre(-900, 900)) / 16); x[1] = double(float(entre(-900, 900)) / 32); }
        for (unsigned k = 2; k < 8; ++k) a->gqr[k] = k * 0x00010001u;
        if (wc) for (int k = 1; k < 14; ++k) a->ps[k][1] = a->ps[k][0];
        Maquina M(B, op.base);
        if (!M.cargar(elf)) { std::puts("no pude cargar el ELF"); return 1; }
        *M.ctx = *a;
        if (wc) {
            M.preparar_wc();
            *M.suyo = *a;
            std::memcpy(static_cast<void*>(M.motor), a, 464);
            M.motor->xer = a->xer | a->ca << 29;
            M.motor->lr = kFin;
            for (int k = 1; k < 14; ++k) std::memcpy(&M.motor->fpr_wc[k], &a->ps[k][0], 8);
            // Una función del motor: de CpuContext a CpuContext. Las parejas de f14 a f31 no son cosa suya.
            M.lento_wc = [&](PitCtx* m, uint32_t d) {
                static PitCtx c;
                std::memset(&c, 0, sizeof c);
                std::memcpy(static_cast<void*>(&c), m, 464);
                c.ca = c.xer >> 29 & 1, c.xer &= ~0x20000000u, c.mem = B;
                for (int k = 0; k < 32; ++k) std::memcpy(&c.ps[k][0], &m->fpr_wc[k], 8), c.ps[k][1] = c.ps[k][0];
                std::memcpy(&c.ps[14], &M.suyo->ps[14], sizeof c.ps[14] * 18);
                c.ps[0][0] = M.suyo->ps[0][0], c.ps[0][1] = M.suyo->ps[0][1];
                if (!aj.fuera.count(d)) { g_fatal = "sin traducir"; return; }
                if (!referencia(&c, d, 3000000, c.lr)) { g_fatal = "motor"; return; }
                c.xer |= c.ca << 29;
                for (int k = 1; k < 14; ++k) std::memcpy(&c.fpr_wc[k], &c.ps[k][0], 8);
                std::memcpy(static_cast<void*>(m), &c, 464);
            };
        }
        M.ctx->lr = kFin;
        std::vector<Io> ia, ib;
        a->mem = A;
        g_io = &ia;
        g_fatal.clear();
        if (!referencia(a, entra, 3000000)) { free(a); continue; }
        g_io = &ib;
        // Lo que pasa por el motor lo ejecuta el intérprete, que vuelve a la instrucción siguiente.
        g_lento = nullptr;
        if (motor) g_lento = [&](PitCtx* c, uint32_t d) { if (!aj.fuera.count(d)) g_fatal = "sin traducir"; else if (!referencia(c, d, 3000000, c->lr)) g_fatal = "motor"; };
        const uint64_t cola = M.sim.count("cola_prueba") ? M.sim["cola_prueba"] : 0;
        const uint64_t cabe = al(64);
        if (cola) { M.poner(M.sim["tuna_gx_libre"], cola); M.poner(M.sim["tuna_gx_tope"], cola + cabe); M.ctx->cola_aparte = uno_de(5); if (wc) M.suyo->cola_aparte = M.ctx->cola_aparte; }
        const uint64_t dir_libre = cola ? M.sim["tuna_gx_libre"] : 0;
        g_cola = nullptr;
        if (cola && !M.ctx->cola_aparte) g_cola = [&](uint32_t bytes, uint32_t v) {
            uint64_t p = M.leer(dir_libre);
            for (unsigned k = bytes; k--;) M.pon_byte(p++, uint8_t(v >> 8 * k));
            M.poner(dir_libre, p);
            return true;
        };

        char fn[20];
        std::snprintf(fn, sizeof fn, wc ? "func_%08X" : "pit_f_%08X", entra);
        uint32_t m0 = 0;
        if (g_mira) { std::memcpy(&m0, B + g_mira, 4); M.c.mira = [&](uint64_t pc) { uint32_t m1; std::memcpy(&m1, B + g_mira, 4); if (m1 != m0) std::printf("  arm  %llx %08x -> %08x\n", (unsigned long long)pc, __builtin_bswap32(m0), __builtin_bswap32(m1)), m0 = m1; }; }
        if (g_reg >= 0) { static const int h[32] = {8, 11, -1, 0, 1, 2, 3, 4, 5, 6, 7, 9, 10, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 19, 20, 21, 22, 23, 24, 25, 26, 27}; M.c.mira = [&](uint64_t pc) { const uint32_t x = uint32_t(M.c.x[h[g_reg]]); if (g_arm.empty() || g_arm.back().v != x) g_arm.push_back({pc, x}); }; }
        bool bien = M.correr(fn);
        if (wc) { // lo que queda en CpuContext, más lo que no pasa por él
            const PitCtx s = *M.suyo;
            std::memcpy(static_cast<void*>(M.ctx), M.motor, 464);
            M.ctx->ca = M.ctx->xer >> 29 & 1, M.ctx->xer &= ~0x20000000u;
            std::memcpy(M.ctx->ps, s.ps, sizeof s.ps);
            for (int k = 1; k < 5; ++k) std::memcpy(&M.ctx->ps[k][0], &M.motor->fpr_wc[k], 8);
        }
        std::string q = M.c.error;
        auto raro = [&](const std::string& s) { if (bien) q = s, bien = false; };
        auto hx = [](uint64_t x) { return emu::Cpu::hex(x); };
        auto igual = [](double x, double y) { return emu::como<uint64_t>(x) == emu::como<uint64_t>(y) || (x != x && y != y); };
        for (int k = 0; k < 32; ++k) if (a->gpr[k] != M.ctx->gpr[k]) raro("r" + std::to_string(k) + ": " + hx(a->gpr[k]) + " / " + hx(M.ctx->gpr[k]));
        if (a->cr != M.ctx->cr) raro("cr: " + hx(a->cr) + " / " + hx(M.ctx->cr));
        if (a->ctr != M.ctx->ctr) raro("ctr");
        if (a->lr != M.ctx->lr) raro("lr: " + hx(a->lr) + " / " + hx(M.ctx->lr));
        if (a->ca != M.ctx->ca) raro("acarreo");
        if (a->xer != M.ctx->xer) raro("xer");
        for (int k = 0; k < 32; ++k) for (int l = 0; l < 2; ++l) if (!(wc && k < 14 && (l || !k || k > 4)) && !igual(a->ps[k][l], M.ctx->ps[k][l])) raro("f" + std::to_string(k) + "." + std::to_string(l) + ": " + std::to_string(a->ps[k][l]) + " / " + std::to_string(M.ctx->ps[k][l]));
        g_cola = nullptr;
        if (cola) { // los bytes de la cola, en orden
            std::vector<uint8_t> qa, qb;
            auto separa = [](std::vector<Io>& x, std::vector<uint8_t>& q) {
                std::vector<Io> o;
                for (auto& i : x) if (i.que == 'e' && i.dir == 0xCC008000u) for (unsigned k = i.n; k--;) q.push_back(uint8_t(i.v >> 8 * k)); else o.push_back(i);
                x = o;
            };
            const uint64_t fin = M.leer(M.sim["tuna_gx_libre"]);
            if (fin < cola || fin > cola + 65536) raro("puntero de la cola");
            else for (uint64_t p = cola; p < fin; ++p) qb.push_back(M.byte(p));
            directos += std::min<uint64_t>(qb.size(), cabe);
            separa(ia, qa); separa(ib, qb);
            if (qa != qb) raro("cola gráfica: " + std::to_string(qa.size()) + " / " + std::to_string(qb.size()) + " bytes");
        }
        // Como en la memoria: la carga de un NaN depende del procesador (esta referencia corre en x86).
        for (size_t k = 0; k < ia.size() && k < ib.size(); ++k)
            if (ia[k].que == 'e' && ia[k].n == 4 && (ia[k].v & 0x7FFFFFFF) > 0x7F800000 && (ib[k].v & 0x7FFFFFFF) > 0x7F800000) ib[k].v = ia[k].v;
        if (!(ia == ib)) raro("accesos al hardware: " + std::to_string(ia.size()) + " / " + std::to_string(ib.size()));
        for (uint32_t d = kDat; d < kTab && bien; d += 4) {
            uint32_t x, y;
            std::memcpy(&x, A + d, 4); std::memcpy(&y, B + d, 4);
            if (x == y) continue;
            const uint32_t p = __builtin_bswap32(x), s = __builtin_bswap32(y);
            const bool nan = d >= kSim && ((p & 0x7FFFFFFF) > 0x7F800000 && (s & 0x7FFFFFFF) > 0x7F800000);
            const bool nand = d >= kDob && (((p | s) & 0x7FF00000) == 0x7FF00000);
            if (!nan && !nand) raro("memoria " + hx(d) + ": " + hx(p) + " / " + hx(s));
        }
        for (uint32_t d = kPilaJ - 0x4000; d < kPilaJ && bien; d += 4) if (std::memcmp(A + d, B + d, 4)) raro("pila " + hx(d));
        free(a);
        if (!bien && g_reg >= 0) {
            size_t x = 0, z = 0; // el código traducido puede tener valores intermedios de más
            for (; x < g_ref.size(); ++x) { size_t q = z; while (q < g_arm.size() && q < z + 12 && g_arm[q].v != g_ref[x].v) ++q; if (q == g_arm.size() || q == z + 12) break; z = q + 1; }
            for (size_t k = x > 3 ? x - 3 : 0; k < g_ref.size() && k < x + 2; ++k) std::printf("  ref %08llX %08x\n", (unsigned long long)g_ref[k].pc, g_ref[k].v);
            for (size_t k = z > 4 ? z - 4 : 0; k < g_arm.size() && k < z + 5; ++k) std::printf("  arm %llx %08x\n", (unsigned long long)g_arm[k].pc, g_arm[k].v);
        }
        if (!bien) {
            std::printf("semilla %llu (función %08X): %s\n", (unsigned long long)(sem + unsigned(t)), entra, q.c_str());
            std::ofstream(dir + "/azar.bin", std::ios::binary).write(reinterpret_cast<char*>(tc.datos.data()), std::streamsize(tc.datos.size()));
            return 1;
        }
        ++total;
    }
    std::printf("%llu programas iguales (%llu instrucciones PowerPC, %.2f ARM64 por una)\n", (unsigned long long)total, (unsigned long long)g, double(h) / double(g));
    if (motor) std::printf("  %llu bytes por la vía directa de la cola\n", (unsigned long long)directos);
}
