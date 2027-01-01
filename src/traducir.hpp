#pragma once
#include "arm.hpp"
#include "imagen.hpp"
#include <map>
#include <string>
#include <vector>

namespace pit {

struct Opciones {
    uint64_t base = 0;         // dirección real del 0 del juego: 0 o una potencia de dos desde 2^32
    bool comprobar_io = true;  // mirar si un puntero desconocido cae en los registros de la Wii
    bool comprobar_leer = false;
    bool reordenar = true;
    bool cola = false; // la cola gráfica (0xCC008000) se escribe con rt/cola.S, sin pasar por C
    unsigned hilos = 0;
};

// Símbolos externos fijos; detrás van las funciones del juego y las de hle.
enum Ext : int { S_LEER, S_ESCRIBIR, S_PSQ_L, S_PSQ_ST, S_FRSQRTE, S_FRES, S_INTERP, S_INTERP_E, S_HLE, S_LENTO, S_COLA1, S_COLA2, S_COLA4, S_GUARDAR1, S_GUARDAR2, S_GUARDAR4, S_INDIRECTO, S_FIJOS };
extern const char* const kExt[S_FIJOS];

struct Codigo {
    std::vector<Mi> c;
    uint32_t ini = 0, pos = 0; // función del juego; lugar en .text
};

struct Resultado {
    std::vector<Codigo> f;
    std::vector<uint32_t> fuera;   // no van en la tabla de llamadas por puntero
    std::vector<uint32_t> directa; // las atiende una rutina propia
    std::vector<std::string> hle; // símbolos S_FIJOS + funciones + k
    uint64_t guest = 0, host = 0, nativas = 0, interpretadas = 0;
    std::map<std::string, uint64_t> raras;
    std::vector<std::pair<uint32_t, uint32_t>> desconocidas; // dirección y palabra
};

Resultado traducir(const Imagen&, const std::vector<Funcion>&, const Ajustes&, const Opciones&);

} // namespace pit
