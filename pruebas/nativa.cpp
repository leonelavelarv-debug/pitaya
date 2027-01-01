// nativa <carpeta> <base>: la misma función en la PC y traducida.
#include "maquina.hpp"
extern "C" uint32_t programa(uint32_t*, uint32_t);
int main(int, char** v) {
    const std::string d = v[1];
    const uint64_t base = std::strtoull(v[2], nullptr, 0);
    uint8_t* B = memoria_juego();
    Maquina M(B, base);
    if (!M.cargar(d + "/pit.elf")) return std::puts("no pude cargar"), 1;
    pit::Imagen im;
    std::string e;
    if (!im.cargar(d + "/prog.elf", e)) return std::puts(e.c_str()), 1;
    std::vector<uint32_t> o(1 << 16);
    size_t total = 0;
    for (uint32_t s = 1; s < 60; ++s) {
        for (auto& t : im.tramos) std::memcpy(B + t.dir, t.datos.data(), t.datos.size());
        const uint32_t n = programa(o.data(), s * 2654435761u);
        M.ctx->gpr[1] = 0x81700000; M.ctx->gpr[3] = 0x80900000; M.ctx->gpr[4] = s * 2654435761u;
        if (!M.correr("pit_f_80005000")) return std::printf("semilla %u: %s\n", s, M.c.error.c_str()), 1;
        if (M.ctx->gpr[3] != n) return std::printf("semilla %u: %u palabras y no %u\n", s, M.ctx->gpr[3], n), 1;
        for (uint32_t k = 0; k < n; ++k) {
            uint32_t x;
            std::memcpy(&x, B + 0x80900000 + 4 * k, 4);
            if (__builtin_bswap32(x) != o[k]) return std::printf("semilla %u, palabra %u: %08x en la PC y %08x con Pitaya\n", s, k, o[k], __builtin_bswap32(x)), 1;
        }
        total += n;
    }
    std::printf("%zu resultados iguales a los de la PC\n", total);
}
