#include "elf.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

using namespace pit;

static void ayuda() {
    std::puts(
        "Pitaya: compila el código PowerPC de un juego de GameCube o Wii a ARM64 (Cortex-A53).\n\n"
        "  pitaya main.dol -o juego.o [opciones]\n\n"
        "  --simbolos symbols.txt     funciones, en el formato de dtk o MAP_rels.txt; se repite. Sin esto las busca\n"
        "  --desconocidas lista.txt   guarda las palabras que no son PowerPC\n"
        "  --ajustes juego.txt        hle, directa, exacta, salta, fuera, r2, r13 (ver docs/DISENO.md)\n"
        "  --modulo DIR:archivo       código ya enlazado en esa dirección (hexadecimal); se repite\n"
        "  --datos DIR:archivo        datos ya enlazados; ayudan a hallar funciones y tablas\n"
        "  --orden lista.txt          funciones que van juntas al principio (func_XXXXXXXX o la dirección)\n"
        "  --base N                   dirección real del 0 del juego: 0 (por defecto) o una potencia de dos, p. ej. 0x1000000000\n"
        "  --io fallo|guardar|todo    qué accesos por puntero se miran (por defecto, guardar)\n"
        "  --cola                     la cola gráfica se escribe directamente (rt/cola.S)\n"
        "  --wiicompiled              añade func_XXXXXXXX, para enlazar en lugar de su código traducido\n"
        "  --prefijo P                nombre de las funciones (pit_f_)\n"
        "  --sin-orden                no reordenar instrucciones\n"
        "  --hilos N");
}

int main(int n, char** v) {
    Imagen im;
    Ajustes aj;
    Opciones op;
    Enlace en;
    std::map<uint32_t, std::string> sim;
    std::string dol, sal, lista, e;
    std::vector<std::pair<bool, std::string>> mods;
    auto falla = [](const std::string& x) { std::fprintf(stderr, "ERROR: %s\n", x.c_str()); return 1; };
    for (int k = 1; k < n; ++k) {
        const std::string a = v[k];
        auto sig = [&]() -> std::string { if (k + 1 >= n) { falla("falta el valor de " + a); std::exit(1); } return v[++k]; };
        if (a == "-h" || a == "--help" || a == "--ayuda") return ayuda(), 0;
        else if (a == "-o") sal = sig();
        else if (a == "--simbolos") { if (!leer_simbolos(sig(), sim, e)) return falla(e); }
        else if (a == "--ajustes") { if (!leer_ajustes(sig(), aj, e)) return falla(e); }
        else if (a == "--modulo" || a == "--datos") mods.push_back({a == "--modulo", sig()});
        else if (a == "--orden") {
            std::ifstream f(sig());
            if (!f) return falla("no pude abrir la lista de orden");
            for (std::string l; std::getline(f, l);) {
                if (l.empty() || l[0] == '#') continue;
                const size_t p = l.rfind("func_", 0) == 0 ? 5 : 0;
                en.primero.push_back(uint32_t(std::strtoul(l.substr(p, 8).c_str(), nullptr, 16)));
            }
        } else if (a == "--base") op.base = std::strtoull(sig().c_str(), nullptr, 0);
        else if (a == "--io") {
            const std::string m = sig();
            if (m != "fallo" && m != "guardar" && m != "todo") return falla("--io: fallo, guardar o todo");
            op.comprobar_io = m != "fallo";
            op.comprobar_leer = m == "todo";
        } else if (a == "--cola") op.cola = true;
        else if (a == "--wiicompiled") en.puertas = true;
        else if (a == "--prefijo") en.prefijo = sig();
        else if (a == "--desconocidas") lista = sig();
        else if (a == "--sin-orden") op.reordenar = false;
        else if (a == "--hilos") op.hilos = unsigned(std::atoi(sig().c_str()));
        else if (a[0] == '-') return falla("no conozco " + a);
        else dol = a;
    }
    if (dol.empty() || sal.empty()) return ayuda(), 1;
    if (op.base && ((op.base & (op.base - 1)) || op.base < (1ull << 32))) return falla("--base: 0 o una potencia de dos desde 0x100000000");
    if (!im.cargar(dol, e)) return falla(e);
    for (auto& m : mods) {
        const size_t c = m.second.find(':');
        if (c == std::string::npos) return falla("se esperaba DIRECCION:archivo, no " + m.second);
        const uint32_t d = uint32_t(std::strtoul(m.second.substr(0, c).c_str(), nullptr, 16));
        if (d & 3) return falla("dirección sin alinear: " + m.second);
        if (!im.agregar(m.second.substr(c + 1), d, m.first, e)) return falla(e);
    }
    buscar_fijos(im, aj);
    const auto t0 = std::chrono::steady_clock::now();
    const auto fs = buscar_funciones(im, sim, aj);
    Resultado r = traducir(im, fs, aj, op);
    if (!escribir_elf(sal, im, r, en, e)) return falla(e);
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("%zu funciones, %llu instrucciones PowerPC -> %llu ARM64 (%.2f por una), %.1f s\n", fs.size(), (unsigned long long)r.guest,
                (unsigned long long)r.host, double(r.host) / double(r.guest ? r.guest : 1), s);
    if (!aj.fuera.empty()) {
        size_t si = 0;
        for (auto& f : fs) si += aj.fuera.count(f.ini);
        std::printf("a través del motor: %zu de %zu\n", si, aj.fuera.size());
    }
    for (auto& f : aj.fijo) std::printf("r%u = %08X\n", f.first, f.second);
    std::printf("traducidas: %llu; por el intérprete: %llu\n", (unsigned long long)r.nativas, (unsigned long long)r.interpretadas);
    for (auto& x : r.raras) std::printf("  %-8s %llu\n", x.first.c_str(), (unsigned long long)x.second);
    if (!r.desconocidas.empty()) {
        size_t ceros = 0, tramos = 0;
        for (size_t k = 0; k < r.desconocidas.size(); ++k) {
            ceros += !r.desconocidas[k].second;
            tramos += !k || r.desconocidas[k].first != r.desconocidas[k - 1].first + 4;
        }
        std::printf("sin decodificar: %zu palabras en %zu sitios (%zu son ceros)\n", r.desconocidas.size(), tramos, ceros);
        size_t vistos = 0;
        for (size_t k = 0; k < r.desconocidas.size() && vistos < 12; ++k) {
            if (k && r.desconocidas[k].first == r.desconocidas[k - 1].first + 4) continue;
            ++vistos;
            std::printf("  %08X: %08X\n", r.desconocidas[k].first, r.desconocidas[k].second);
        }
        if (!lista.empty()) {
            std::ofstream f(lista);
            char b[32];
            for (auto& x : r.desconocidas) { std::snprintf(b, sizeof b, "%08X %08X\n", x.first, x.second); f << b; }
        }
    }
}
