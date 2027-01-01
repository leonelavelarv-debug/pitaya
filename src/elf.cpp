// Coloca las funciones en .text, hace la tabla de llamadas por puntero y escribe un objeto ELF.
#include "elf.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
#include <unordered_map>

namespace pit {
namespace {

struct Bytes {
    std::vector<uint8_t> v;
    template <class T> void p(T x) { const size_t o = v.size(); v.resize(o + sizeof x); std::memcpy(&v[o], &x, sizeof x); }
    void alinea(size_t n) { while (v.size() % n) v.push_back(0); }
};
struct Sim { uint32_t nombre; uint8_t info, otro; uint16_t sec; uint64_t val, tam; };
struct Rel { uint64_t o; uint32_t tipo, sim; int64_t mas; };
enum : uint32_t { R_ABS64 = 257, R_PAG = 275, R_LO12 = 277, R_JUMP = 282, R_CALL = 283 };

} // namespace

bool escribir_elf(const std::string& ruta, const Imagen& im, Resultado& r, const Enlace& en, std::string& error) {
    const size_t N = r.f.size();
    // Símbolos propios del final: texto y una tabla por tramo de código.
    std::vector<const Tramo*> cod;
    for (auto& t : im.tramos) if (t.codigo) cod.push_back(&t);
    const int propios = S_FIJOS + int(N + r.hle.size());
    const int s_texto = propios, s_entrar = propios + 1, s_tabla = propios + 2;

    // pit_indirecto: w16 trae la dirección del juego. Sirve para llamar (bl) y para saltar (b).
    Arm a;
    std::vector<std::pair<size_t, size_t>> al_lento;
    for (size_t k = 0; k < cod.size(); ++k) {
        a.mov32(17, cod[k]->dir);
        a.restar(17, 16, 17);
        a.mov32(18, uint32_t(cod[k]->datos.size()));
        a.restar(CERO, 17, 18, false, true);
        const size_t salto = a.c.size();
        a.bcond(CS, 0);
        a.pagina(29, s_tabla + int(k));
        a.lo12(29, 29, s_tabla + int(k));
        a.e(0xB8606800u | 17 << 16 | 29 << 5 | 17, 0, 0); // ldr w17, [x29, x17]
        al_lento.push_back({a.c.size(), 0});
        a.cbz(17, 0, false);
        a.pagina(18, s_texto);
        a.lo12(18, 18, s_texto);
        a.sumar(18, 18, 17, true);
        a.br(18);
        a.c[salto].w |= uint32_t(a.c.size() - salto) << 5;
        a.c[salto].aj = NADA;
    }
    for (auto& x : al_lento) { a.c[x.first].w |= uint32_t(a.c.size() - x.first) << 5; a.c[x.first].aj = NADA; }
    a.b_ext(S_LENTO);

    std::vector<size_t> orden;
    std::vector<bool> ya(N);
    std::unordered_map<uint32_t, size_t> idx;
    for (size_t k = 0; k < N; ++k) idx[r.f[k].ini] = k;
    for (uint32_t d : en.primero) if (auto it = idx.find(d); it != idx.end() && !ya[it->second]) ya[it->second] = true, orden.push_back(it->second);
    for (size_t k = 0; k < N; ++k) if (!ya[k]) orden.push_back(k);

    uint32_t pos = uint32_t(a.c.size()) * 4;
    for (size_t k : orden) { pos = (pos + 7) & ~7u; r.f[k].pos = pos; pos += uint32_t(r.f[k].c.size()) * 4; }
    if (pos > (120u << 20)) { error = "el código no cabe en 120 MB"; return false; }
    std::vector<uint32_t> texto(pos / 4, 0xD503201Fu);
    std::vector<Rel> rel;
    auto poner = [&](const std::vector<Mi>& c, uint32_t p) {
        for (size_t k = 0; k < c.size(); ++k) {
            uint32_t w = c[k].w;
            const uint32_t aqui = p + 4 * uint32_t(k);
            const int s = c[k].etq;
            if (c[k].aj == EXT_BL || c[k].aj == EXT_B) {
                int64_t d = -1;
                if (s == S_INDIRECTO) d = 0;
                else if (s >= S_FIJOS && s < S_FIJOS + int(N)) d = r.f[size_t(s - S_FIJOS)].pos;
                if (d >= 0) w |= uint32_t((d - int64_t(aqui)) >> 2) & 0x3FFFFFF;
                else rel.push_back({aqui, c[k].aj == EXT_BL ? R_CALL : R_JUMP, uint32_t(s), 0});
            } else if (c[k].aj == EXT_PAG) rel.push_back({aqui, R_PAG, uint32_t(s), 0});
            else if (c[k].aj == EXT_LO12) rel.push_back({aqui, R_LO12, uint32_t(s), 0});
            texto[aqui / 4] = w;
        }
    };
    poner(a.c, 0);
    for (size_t k : orden) poner(r.f[k].c, r.f[k].pos);
    // Entradas con el nombre que usa WiiCompiled: x0 trae su contexto y x1 lleva la función.
    std::vector<uint32_t> puerta(N);
    if (en.puertas)
        for (size_t k : orden) {
            const uint32_t p = puerta[k] = uint32_t(texto.size()) * 4;
            const int64_t o = int64_t(r.f[k].pos) - int64_t(p), pag = (int64_t(r.f[k].pos) >> 12) - (int64_t(p) >> 12);
            if (o >= -(1 << 20)) { texto.push_back(0x10000001u | (uint32_t(o) & 3) << 29 | (uint32_t(o >> 2) & 0x7FFFF) << 5); } // adr
            else { // .text empieza en página (alineación 4096)
                texto.push_back(0x90000001u | (uint32_t(pag) & 3) << 29 | (uint32_t(pag >> 2) & 0x7FFFF) << 5);
                texto.push_back(0x91000021u | (r.f[k].pos & 0xFFF) << 10);
            }
            rel.push_back({texto.size() * 4, R_JUMP, uint32_t(s_entrar), 0});
            texto.push_back(0x14000000u);
        }

    const std::set<uint32_t> fuera(r.fuera.begin(), r.fuera.end());
    Bytes ro;
    std::vector<uint64_t> tablas;
    for (auto* t : cod) {
        tablas.push_back(ro.v.size());
        std::vector<uint32_t> q(t->datos.size() / 4 + 1);
        for (auto& f : r.f) if (f.ini >= t->dir && f.ini < t->fin() && !fuera.count(f.ini)) q[(f.ini - t->dir) / 4] = f.pos;
        for (uint32_t x : q) ro.p(x);
    }

    // Qué hay aquí, para que el motor lo compruebe: cuántas y sus direcciones, con 1 las que pasan por él y con 2
    // las que atiende una rutina propia.
    const uint64_t lista = ro.v.size();
    ro.p(uint32_t(N));
    const std::set<uint32_t> directa(r.directa.begin(), r.directa.end());
    for (auto& f : r.f) ro.p(f.ini | uint32_t(fuera.count(f.ini)) | 2u * uint32_t(directa.count(f.ini)));
    const uint64_t lugares = ro.v.size(); // y dónde quedó cada una, para decir en cuál falló algo
    for (auto& f : r.f) ro.p(f.pos);
    ro.p(pos);

    // Símbolos: los locales primero, como pide ELF.
    std::string nom(1, '\0');
    auto nombre = [&](const std::string& s) { const uint32_t o = uint32_t(nom.size()); nom += s; nom += '\0'; return o; };
    std::vector<Sim> sim{{0, 0, 0, 0, 0, 0}};
    std::vector<uint32_t> id(size_t(s_tabla) + cod.size());
    auto agrega = [&](int k, Sim s) { id[size_t(k)] = uint32_t(sim.size()); sim.push_back(s); };
    sim.push_back({nombre("$x"), 0, 0, 1, 0, 0});
    agrega(s_texto, {nombre("pit_texto"), 0, 0, 1, 0, 0});
    for (size_t k = 0; k < cod.size(); ++k) agrega(s_tabla + int(k), {nombre("pit_tabla_" + std::to_string(k)), 1, 0, 3, tablas[k], 0});
    for (size_t k = 0; k < N; ++k) if (!r.f[k].c.empty() && r.f[k].c.back().tipo == 9) { // tablas de saltos dentro del código
        size_t q = r.f[k].c.size();
        while (q && r.f[k].c[q - 1].tipo == 9) --q;
        sim.push_back({nombre("$d"), 0, 0, 1, r.f[k].pos + 4 * q, 0});
        sim.push_back({nombre("$x"), 0, 0, 1, r.f[k].pos + 4 * r.f[k].c.size(), 0});
    }
    const uint32_t locales = uint32_t(sim.size());
    for (int k = 0; k < S_INDIRECTO; ++k) agrega(k, {nombre(kExt[k]), 0x10, 0, 0, 0, 0});
    agrega(S_INDIRECTO, {nombre("pit_indirecto"), 0x12, 0, 1, 0, a.c.size() * 4});
    for (size_t k = 0; k < N; ++k) {
        char b[16];
        std::snprintf(b, sizeof b, "%08X", r.f[k].ini);
        agrega(S_FIJOS + int(k), {nombre(en.prefijo + b), 0x12, 0, 1, r.f[k].pos, r.f[k].c.size() * 4});
    }
    if (en.puertas) {
        agrega(s_entrar, {nombre("pit_w_entrar"), 0x10, 0, 0, 0, 0});
        for (size_t k = 0; k < N; ++k) {
            char b[16];
            std::snprintf(b, sizeof b, "func_%08X", r.f[k].ini);
            sim.push_back({nombre(b), 0x12, 0, 1, puerta[k], 0});
        }
    }
    sim.push_back({nombre("pit_lista"), 0x11, 0, 3, lista, 4 * (N + 1)});
    sim.push_back({nombre("pit_lugares"), 0x11, 0, 3, lugares, 4 * (N + 1)});
    sim.push_back({nombre("pit_codigo"), 0x12, 0, 1, 0, 0});
    for (size_t k = 0; k < r.hle.size(); ++k) agrega(S_FIJOS + int(N + k), {nombre(r.hle[k]), 0x10, 0, 0, 0, 0});

    Bytes o;
    o.v.resize(64);
    struct Sec { const char* n; uint32_t tipo; uint64_t fl, off, tam; uint32_t link, info; uint64_t al, ent; };
    std::vector<Sec> sec{{"", 0, 0, 0, 0, 0, 0, 0, 0}};
    auto seccion = [&](const char* n, uint32_t tipo, uint64_t fl, const void* d, size_t t, uint32_t link, uint32_t info, uint64_t al, uint64_t ent) {
        o.alinea(al);
        sec.push_back({n, tipo, fl, o.v.size(), t, link, info, al, ent});
        o.v.insert(o.v.end(), static_cast<const uint8_t*>(d), static_cast<const uint8_t*>(d) + t);
    };
    seccion(".text", 1, 6, texto.data(), texto.size() * 4, 0, 0, 4096, 0);
    Bytes br;
    for (auto& x : rel) { br.p(x.o); br.p(uint64_t(id[x.sim]) << 32 | x.tipo); br.p(x.mas); }
    seccion(".rela.text", 4, 0x40, br.v.data(), br.v.size(), 4, 1, 8, 24);
    seccion(".rodata", 1, 2, ro.v.data(), ro.v.size(), 0, 0, 8, 0);
    Bytes bs;
    for (auto& s : sim) { bs.p(s.nombre); bs.p(s.info); bs.p(s.otro); bs.p(s.sec); bs.p(s.val); bs.p(s.tam); }
    seccion(".symtab", 2, 0, bs.v.data(), bs.v.size(), 5, locales, 8, 24);
    seccion(".strtab", 3, 0, nom.data(), nom.size(), 0, 0, 1, 0);
    seccion(".note.GNU-stack", 1, 0, "", 0, 0, 0, 1, 0);
    std::string ns;
    std::vector<uint32_t> no;
    for (auto& s : sec) { no.push_back(uint32_t(ns.size())); ns += s.n; ns += '\0'; }
    no.push_back(uint32_t(ns.size()));
    ns += ".shstrtab";
    ns += '\0';
    seccion(".shstrtab", 3, 0, ns.data(), ns.size(), 0, 0, 1, 0);
    o.alinea(8);
    const uint64_t sh = o.v.size();
    for (size_t k = 0; k < sec.size(); ++k) {
        const Sec& s = sec[k];
        o.p(no[k]); o.p(s.tipo); o.p(s.fl); o.p(uint64_t(0)); o.p(s.off); o.p(s.tam); o.p(s.link); o.p(s.info); o.p(s.al); o.p(s.ent);
    }
    Bytes h;
    for (int x : {0x7F, 0x45, 0x4C, 0x46, 2, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0}) h.p(uint8_t(x));
    h.p(uint16_t(1)); h.p(uint16_t(183)); h.p(uint32_t(1)); h.p(uint64_t(0)); h.p(uint64_t(0)); h.p(sh); h.p(uint32_t(0));
    h.p(uint16_t(64)); h.p(uint16_t(0)); h.p(uint16_t(0)); h.p(uint16_t(64)); h.p(uint16_t(sec.size())); h.p(uint16_t(sec.size() - 1));
    std::memcpy(o.v.data(), h.v.data(), 64);
    std::ofstream f(ruta, std::ios::binary);
    f.write(reinterpret_cast<const char*>(o.v.data()), std::streamsize(o.v.size()));
    if (!f) { error = "no pude escribir " + ruta; return false; }
    return true;
}

} // namespace pit
