#include "imagen.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>

namespace pit {
namespace {

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
uint16_t be16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }

bool leer(const std::string& ruta, std::vector<uint8_t>& v, std::string& e) {
    std::ifstream f(ruta, std::ios::binary);
    if (!f) {
        e = "no pude abrir " + ruta;
        return false;
    }
    v.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}

bool termina(const Ins& i) {
    return i.op == Op::rfi || (i.op == Op::b && !i.lk()) ||
           ((i.op == Op::bclr || i.op == Op::bcctr) && !i.lk() && (i.bo() & 0x14) == 0x14);
}

} // namespace

const Tramo* Imagen::en(uint32_t a) const {
    for (const auto& t : tramos)
        if (a >= t.dir && a < t.fin()) return &t;
    return nullptr;
}
uint32_t Imagen::palabra(uint32_t a) const {
    const Tramo* t = en(a);
    return t && a - t->dir + 4 <= t->datos.size() ? be32(&t->datos[a - t->dir]) : 0;
}

bool Imagen::agregar(const std::string& ruta, uint32_t dir, bool cod, std::string& e) {
    Tramo t;
    if (!leer(ruta, t.datos, e)) return false;
    t.dir = dir;
    t.codigo = cod;
    tramos.push_back(std::move(t));
    return true;
}

bool Imagen::cargar(const std::string& ruta, std::string& e) {
    std::vector<uint8_t> v;
    if (!leer(ruta, v, e)) return false;
    auto poner = [&](uint32_t o, uint32_t dir, uint32_t n, bool cod) {
        if (!n) return true;
        if (uint64_t(o) + n > v.size() || (dir & 3)) return false;
        Tramo t;
        t.dir = dir;
        t.datos.assign(v.begin() + o, v.begin() + o + n);
        t.codigo = cod;
        tramos.push_back(std::move(t));
        return true;
    };
    if (v.size() > 52 && !std::memcmp(v.data(), "\177ELF\1\2", 6) && be16(&v[18]) == 20) {
        entrada = be32(&v[24]);
        const uint32_t ph = be32(&v[28]), tam = be16(&v[42]), n = be16(&v[44]);
        for (uint32_t k = 0; k < n; ++k) {
            if (uint64_t(ph) + uint64_t(tam) * (k + 1) > v.size() || tam < 32) break;
            const uint8_t* p = &v[ph + k * tam];
            if (be32(p) == 1 && !poner(be32(p + 4), be32(p + 8), be32(p + 16), be32(p + 24) & 1)) {
                e = "ELF dañado";
                return false;
            }
        }
        return true;
    }
    if (v.size() < 0x100) {
        e = "no es un DOL";
        return false;
    }
    for (int k = 0; k < 18; ++k)
        if (!poner(be32(&v[k * 4]), be32(&v[0x48 + k * 4]), be32(&v[0x90 + k * 4]), k < 7)) {
            e = "DOL dañado";
            return false;
        }
    entrada = be32(&v[0xE0]);
    if (!codigo(entrada)) {
        e = "el punto de entrada no está en el código: no parece un DOL";
        return false;
    }
    return true;
}

bool leer_simbolos(const std::string& ruta, std::map<uint32_t, std::string>& sim, std::string& e) {
    std::ifstream f(ruta);
    if (!f) {
        e = "no pude abrir " + ruta;
        return false;
    }
    for (std::string l; std::getline(f, l);) {
        // También «80004000 nombre», como MAP_rels.txt de biznaga-skyward.
        if (l.size() > 9 && l[8] == ' ' && l.find_first_not_of("0123456789abcdefABCDEF") == 8) {
            sim[uint32_t(std::stoul(l.substr(0, 8), nullptr, 16))] = l.substr(9);
            continue;
        }
        // nombre = .text:0x80004000; // type:function size:0x20 ...
        const auto ig = l.find(" = "), dos = l.find(":0x", ig == std::string::npos ? 0 : ig);
        if (ig == std::string::npos || dos == std::string::npos || l.find("type:function") == std::string::npos) continue;
        sim[uint32_t(std::stoul(l.substr(dos + 3, 8), nullptr, 16))] = l.substr(0, ig);
    }
    return true;
}

bool leer_ajustes(const std::string& ruta, Ajustes& a, std::string& e) {
    std::ifstream f(ruta);
    if (!f) {
        e = "no pude abrir " + ruta;
        return false;
    }
    int n = 0;
    for (std::string l; std::getline(f, l);) {
        ++n;
        std::istringstream s(l.substr(0, l.find('#')));
        std::string q, d, x;
        if (!(s >> q)) continue;
        s >> d >> x;
        char* fin = nullptr;
        const uint32_t v = uint32_t(std::strtoul(d.c_str(), &fin, 16));
        const bool bien = !d.empty() && !*fin;
        if (q == "hle" && bien && !x.empty()) a.hle[v] = x;
        else if (q == "directa" && bien && !x.empty()) a.directa[v] = x;
        else if (q == "exacta" && bien) a.exacta.insert(v);
        else if (q == "salta" && bien) a.salta.insert(v);
        else if (q == "fuera" && bien) a.fuera.insert(v);
        else if (q == "r2" && bien) a.fijo[2] = v;
        else if (q == "r13" && bien) a.fijo[13] = v;
        else {
            e = ruta + ":" + std::to_string(n) + ": no entiendo «" + l + "»";
            return false;
        }
    }
    return true;
}

// __init_registers: lis rN, hi; ori rN, rN, lo (o addi), muy cerca de la entrada.
void buscar_fijos(const Imagen& im, Ajustes& a) {
    std::set<uint32_t> vistos;
    std::vector<uint32_t> cola{im.entrada};
    while (!cola.empty() && vistos.size() < 4) {
        uint32_t pc = cola.back();
        cola.pop_back();
        if (!vistos.insert(pc).second) continue;
        for (int k = 0; k < 200 && im.codigo(pc); ++k, pc += 4) {
            const Ins i = decodificar(im.palabra(pc)), s = decodificar(im.palabra(pc + 4));
            if (i.op == Op::addis && i.a() == 0 && (i.d() == 2 || i.d() == 13) && !a.fijo.count(i.d())) {
                if (s.op == Op::ori && s.a() == i.d() && s.d() == i.d()) a.fijo[i.d()] = i.w << 16 | s.ui();
                if (s.op == Op::addi && s.a() == i.d() && s.d() == i.d()) a.fijo[i.d()] = (i.w << 16) + uint32_t(s.si());
            }
            if (i.op == Op::b && i.lk()) cola.insert(cola.begin(), i.destino(pc));
            if (termina(i)) break;
        }
    }
}

std::vector<Funcion> buscar_funciones(const Imagen& im, const std::map<uint32_t, std::string>& sim, const Ajustes& aj) {
    std::set<uint32_t> ini;
    auto meter = [&](uint32_t a) { return !(a & 3) && im.codigo(a) && ini.insert(a).second; };
    meter(im.entrada);
    for (const auto& s : sim) meter(s.first);
    for (const auto& h : aj.hle) meter(h.first);
    for (const auto& h : aj.directa) meter(h.first);
    for (uint32_t d : aj.fuera) meter(d);
    std::vector<uint32_t> punteros;
    for (const auto& t : im.tramos) {
        if (t.codigo) ini.insert(t.dir);
        bool acabo = true, hueco = true; // tras un final y ceros de relleno empieza otra función
        for (uint32_t o = 0; t.codigo && o + 4 <= t.datos.size(); o += 4) {
            const uint32_t w = be32(&t.datos[o]);
            if (!w) { hueco = true; continue; }
            if (hueco && acabo) ini.insert(t.dir + o);
            hueco = false;
            acabo = termina(decodificar(w));
        }
        for (uint32_t o = 0; o + 4 <= t.datos.size(); o += 4) {
            const uint32_t w = be32(&t.datos[o]);
            if (!(w & 3) && im.codigo(w)) punteros.push_back(w);
            if (!t.codigo) continue;
            const Ins i = decodificar(w);
            if ((i.op == Op::b || i.op == Op::bc) && i.lk()) meter(i.destino(t.dir + o));
        }
    }
    std::sort(punteros.begin(), punteros.end());
    punteros.erase(std::unique(punteros.begin(), punteros.end()), punteros.end());
    // Un puntero a lo que sigue de un final es una función; los de dentro son tablas de saltos.
    for (uint32_t p : punteros) {
        const Tramo* t = im.en(p);
        const uint32_t antes = p > t->dir ? im.palabra(p - 4) : 0;
        if (!antes || (decodificar(antes).op == Op::bclr && termina(decodificar(antes)))) meter(p);
    }
    // Saltos entre funciones: su destino también es una entrada.
    for (bool cambio = true; cambio;) {
        cambio = false;
        for (const auto& t : im.tramos) {
            if (!t.codigo) continue;
            auto sig = ini.upper_bound(t.dir);
            uint32_t a = t.dir, z = sig == ini.end() ? t.fin() : std::min(*sig, t.fin());
            for (uint32_t pc = t.dir; pc + 4 <= t.fin(); pc += 4) {
                if (pc >= z) {
                    a = pc;
                    sig = ini.upper_bound(pc);
                    z = sig == ini.end() ? t.fin() : std::min(*sig, t.fin());
                }
                const Ins i = decodificar(be32(&t.datos[pc - t.dir]));
                if (i.op != Op::b && i.op != Op::bc) continue;
                const uint32_t d = i.destino(pc);
                if ((d < a || d >= z) && meter(d)) {
                    cambio = true;
                    sig = ini.upper_bound(a);
                    z = sig == ini.end() ? t.fin() : std::min(*sig, t.fin());
                }
            }
        }
    }
    std::vector<Funcion> r;
    for (auto it = ini.begin(); it != ini.end(); ++it) {
        Funcion f;
        f.ini = *it;
        const Tramo* t = im.en(f.ini);
        const auto s = std::next(it);
        f.fin = s == ini.end() || *s > t->fin() ? t->dir + (uint32_t(t->datos.size()) & ~3u) : *s;
        while (f.fin > f.ini && !im.palabra(f.fin - 4)) f.fin -= 4; // relleno
        if (f.fin == f.ini || aj.salta.count(f.ini)) continue;
        if (auto n = sim.find(f.ini); n != sim.end()) f.nombre = n->second;
        bool tabla = false;
        for (uint32_t pc = f.ini; pc < f.fin && !tabla; pc += 4) {
            const Ins i = decodificar(im.palabra(pc));
            tabla = i.op == Op::bcctr && !i.lk();
        }
        if (tabla)
            for (auto p = std::lower_bound(punteros.begin(), punteros.end(), f.ini); p != punteros.end() && *p < f.fin; ++p)
                f.tabla.push_back(*p);
        r.push_back(std::move(f));
    }
    // Las que guardan o recuperan registros (_savegpr_14 … _savegpr_31) son etiquetas de una misma
    // secuencia: cada una se queda con la suya completa, en vez de saltar de una en una.
    for (size_t k = r.size(); k-- > 1;) {
        Funcion &a = r[k - 1], &b = r[k];
        if (a.fin != b.ini || !a.tabla.empty() || !b.tabla.empty() || (b.fin - a.ini) / 4 > 24 || aj.ajena(b.ini) || aj.ajena(a.ini)) continue;
        const Ins u = decodificar(im.palabra(a.fin - 4));
        if (!termina(u) && u.op != Op::malo) a.fin = b.fin;
    }
    return r;
}

} // namespace pit
