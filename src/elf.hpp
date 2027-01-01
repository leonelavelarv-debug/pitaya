#pragma once
#include "traducir.hpp"
namespace pit {
struct Enlace {
    std::string prefijo = "pit_f_";
    std::vector<uint32_t> primero; // funciones que van juntas al principio de .text
    bool puertas = false;          // además, func_XXXXXXXX(CpuContext*) para entrar desde WiiCompiled
};
bool escribir_elf(const std::string& ruta, const Imagen&, Resultado&, const Enlace&, std::string& error); // objeto ARM64
} // namespace pit
