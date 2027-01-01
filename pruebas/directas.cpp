// directas <carpeta>: las rutinas de rt/wiicompiled.S que sustituyen a las interrupciones, llamadas desde código
// del juego: directamente, por puntero y como último salto.
#include "maquina.hpp"
using namespace pit;
int main(int, char** v) {
    const std::string d = v[1];
    auto be = [](std::vector<uint8_t>& b, size_t o, uint32_t x) { x = __builtin_bswap32(x); std::memcpy(&b[o], &x, 4); };
    Tramo t;
    t.dir = 0x80004000; t.codigo = true; t.datos.resize(0x60);
    const uint32_t c[] = {0x7FC802A6, 0x48000001u | 0x3C, 0x7C7F1B78, 0x7FC803A6, 0x4E800020,             // 00: mflr r30; bl 40; mr r31,r3; mtlr r30; blr
                          0, 0, 0,
                          0x7FC802A6, 0x7D8903A6, 0x4E800421, 0x7C7F1B78, 0x7FC803A6, 0x4E800020, 0, 0,     // 20: lo mismo por r12
                          0x4E800020, 0x4E800020, 0x4E800020, 0,                                            // 40: cortar  44: reponer  48: permitir
                          0x4BFFFFF4u};                                                                     // 50: b 44
    for (size_t k = 0; k < sizeof c / 4; ++k) be(t.datos, 4 * k, c[k]);
    Imagen im;
    im.entrada = t.dir;
    im.tramos = {t};
    Ajustes aj;
    aj.directa = {{0x80004040, "pit_m_cortar"}, {0x80004044, "pit_m_reponer"}, {0x80004048, "pit_m_permitir"}};
    Opciones op;
    op.base = 0x1000000000;
    op.cola = true;
    std::map<uint32_t, std::string> sim{{0x80004000, "a"}, {0x80004020, "b"}, {0x80004050, "c"}};
    const auto fs = buscar_funciones(im, sim, aj);
    Resultado r = traducir(im, fs, aj, op);
    Enlace en;
    en.puertas = true;
    std::string e;
    if (!escribir_elf(d + "/dir.o", im, r, en, e) || !enlazar(d + "/dir.o", d + "/dir.elf", d, true, true)) return std::puts("no enlaza"), 1;
    uint8_t* B = memoria_juego();
    int n = 0;
    for (int actual = 0; actual < 2; ++actual) for (int antes = 0; antes < 2; ++antes) for (int modo = 0; modo < 2; ++modo) for (int que = 0; que < 6; ++que) for (uint32_t nivel : {0u, 1u}) {
        Maquina M(B, op.base);
        if (!M.cargar(d + "/dir.elf")) return std::puts("no carga"), 1;
        const uint64_t g = M.sim.at("_ZN13OsHleInternal20g_interrupts_enabledE");
        const uint32_t ctx = actual ? 0x80123400u : 0, x = __builtin_bswap32(ctx);
        std::memcpy(B + 0x800000D4, &x, 4);
        B[0x80123400 + 0x1A3] = uint8_t(0x50 | (modo ? 2 : 0));
        M.pon_byte(g, uint8_t(antes));
        const char* fn[] = {"pit_f_80004000", "pit_f_80004020", "pit_f_80004020", "pit_f_80004020", "pit_f_80004050", "pit_f_80004044"};
        M.ctx->gpr[12] = que == 1 ? 0x80004040 : que == 2 ? 0x80004044 : 0x80004048;
        M.ctx->gpr[3] = nivel;
        if (!M.correr(fn[que])) return std::printf("caso %d: %s\n", que, M.c.error.c_str()), 1;
        const bool pone = que == 0 || que == 1 ? false : que == 3 ? true : nivel;
        const uint8_t debe = uint8_t(0x50 | ((actual ? pone : modo) ? 2 : 0));
        if (M.ctx->gpr[3] != uint32_t(antes) || M.byte(g) != uint8_t(pone) || B[0x80123400 + 0x1A3] != debe) return std::printf("caso %d: devuelve %u, deja %u y modo %02x\n", que, M.ctx->gpr[3], M.byte(g), B[0x80123400 + 0x1A3]), 1;
        ++n;
    }
    std::printf("interrupciones: %d casos bien\n", n);
}
