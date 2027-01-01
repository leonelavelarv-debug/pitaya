// El ejecutable del juego y sus funciones.
#pragma once
#include "ppc.hpp"
#include <map>
#include <set>
#include <string>
#include <vector>

namespace pit {

struct Tramo {
    uint32_t dir = 0;
    std::vector<uint8_t> datos;
    bool codigo = false;
    uint32_t fin() const { return dir + uint32_t(datos.size()); }
};

struct Funcion {
    uint32_t ini = 0, fin = 0;
    std::string nombre;
    std::vector<uint32_t> tabla; // destinos de bctr dentro de la función
};

struct Ajustes {
    std::map<uint32_t, std::string> hle;
    std::map<uint32_t, std::string> directa; // la hace una rutina en ensamblador, con los registros del juego en su sitio
    std::set<uint32_t> exacta, salta;
    std::set<uint32_t> fuera; // se traducen, pero se las llama a través del motor, que puede tener otra
    bool ajena(uint32_t d) const { return fuera.count(d) || hle.count(d) || directa.count(d); }
    std::map<unsigned, uint32_t> fijo; // r2 y r13
};

class Imagen {
public:
    std::vector<Tramo> tramos;
    uint32_t entrada = 0;
    bool cargar(const std::string& ruta, std::string& error);                    // DOL o ELF de PowerPC
    bool agregar(const std::string& ruta, uint32_t dir, bool codigo, std::string& error); // módulo ya enlazado
    const Tramo* en(uint32_t a) const;
    bool codigo(uint32_t a) const { const Tramo* t = en(a); return t && t->codigo; }
    uint32_t palabra(uint32_t a) const;
};

bool leer_simbolos(const std::string& ruta, std::map<uint32_t, std::string>& sim, std::string& error); // symbols.txt de dtk
bool leer_ajustes(const std::string& ruta, Ajustes&, std::string& error);
void buscar_fijos(const Imagen&, Ajustes&); // r2 y r13, del arranque
std::vector<Funcion> buscar_funciones(const Imagen&, const std::map<uint32_t, std::string>& sim, const Ajustes&);

} // namespace pit
