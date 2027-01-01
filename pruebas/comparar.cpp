#include "maquina.hpp"
using namespace pit;
// El mismo programa con el intérprete, como árbitro.
static bool arbitro(const Imagen& im, uint8_t* C, unsigned n, unsigned M, unsigned clases) {
    for (auto& t : im.tramos) if (t.codigo) std::memcpy(C + t.dir, t.datos.data(), t.datos.size());
    PitCtx c{};
    c.mem = C;
    c.gpr[1] = 0x81700000; c.gpr[3] = n; c.gpr[4] = M; c.gpr[5] = clases;
    for (uint32_t pc = 0x80006000; pc;) {
        const Ins i = decodificar(im.palabra(pc));
        if (i.op == Op::b || i.op == Op::bc || i.op == Op::bclr || i.op == Op::bcctr) {
            bool va = true;
            if (i.op != Op::b) { if (!(i.bo() & 4)) { --c.ctr; va = (c.ctr == 0) == bool(i.bo() & 2); } if (!(i.bo() & 16)) va = va && bool(c.cr >> (31 - i.bi()) & 1) == bool(i.bo() & 8); }
            const uint32_t d = i.op == Op::bclr ? c.lr : i.op == Op::bcctr ? c.ctr : i.destino(pc);
            if (i.lk() && va) c.lr = pc + 4;
            pc = va ? d : pc + 4;
            continue;
        }
        pit_interpretar(&c, pc, i.w);
        if (!g_fatal.empty()) return false;
        pc += 4;
    }
    return true;
}
int main(int, char** v) {
    const std::string d = v[1];
    const unsigned clases = unsigned(std::atoi(v[2])), M = clases * 2;
    const uint64_t base = std::strtoull(v[3], nullptr, 0);
    uint8_t *A = memoria_juego(), *B = memoria_juego(), *C = memoria_juego();
    Imagen im;
    std::string e;
    im.cargar(d + "/ppc.elf", e);
    Maquina w(A, 0x1000000000ull), p(B, base);
    if (!w.cargar(d + "/wc.elf") || !p.cargar(d + "/pit.elf")) return std::puts("no pude cargar"), 1;
    auto wc = [&](unsigned n) { w.c.x[0] = n; w.c.x[31] = Maquina::kPila + w.pila.size() - 64; w.c.pasos = w.c.lecturas = w.c.escrituras = 0; w.c.correr(w.sim.at("principal")); if (!w.c.error.empty()) std::printf("WiiCompiled: %s\n", w.c.error.c_str()); return w.c.pasos; };
    auto pit = [&](unsigned n) { p.ctx->gpr[3] = n; p.ctx->gpr[4] = M; p.ctx->gpr[5] = clases; p.ctx->gpr[1] = 0x81700000; p.c.pasos = p.c.lecturas = p.c.escrituras = 0; if (!p.correr("pit_f_80006000")) std::printf("Pitaya: %s\n", p.c.error.c_str()); return p.c.pasos; };
    { std::ifstream f(d + "/datos.bin", std::ios::binary); std::vector<char> q(std::istreambuf_iterator<char>(f), {}); std::memcpy(B + 0x80700000, q.data(), q.size()); }
    wc(0);
    auto guardar = [&] { std::memcpy(B + 0x80800000, A + 0x80800000, 0x300000); std::memcpy(C + 0x80700000, B + 0x80700000, 0x400000); };
    for (unsigned n : {3u, 7u, 11u}) {
        // Los datos iniciales dependen de las vueltas: se toman de la primera llamada a una función.
        bool visto = false;
        uint64_t ini = 0;
        const uint64_t f0 = w.sim.at("func_80011400");
        w.c.mira = [&](uint64_t) { if (!visto && w.c.pc == f0) { visto = true; ini = w.c.pasos; guardar(); } };
        const uint64_t a = wc(n) - ini, la = w.c.lecturas, ea = w.c.escrituras;
        w.c.mira = nullptr;
        const uint64_t b0 = pit(0), b = pit(n) - b0;
        if (!arbitro(im, C, n, M, clases)) std::puts("el intérprete falló");
        const bool ref = !std::memcmp(B + 0x80900000, C + 0x80900000, 0x200000);
        long mal = 0;
        uint32_t donde = 0;
        for (uint32_t x = 0x80900000; x < 0x80B00000; x += 4) if (std::memcmp(A + x, B + x, 4)) { { if (!mal++) donde = x; if (mal < 12 && std::getenv("VER")) { uint32_t a_, b_; std::memcpy(&a_, A + x, 4); std::memcpy(&b_, B + x, 4); a_ = __builtin_bswap32(a_); b_ = __builtin_bswap32(b_); std::printf("   %08x: %08x %08x  %g %g\n", x, a_, b_, emu::como<float>(a_), emu::como<float>(b_)); } } }
        std::printf("  %2u vueltas: %llu instrucciones antes, %llu con Pitaya (%.2f veces menos); memoria %s\n", n, (unsigned long long)a, (unsigned long long)b, double(a) / double(b), mal ? ("DISTINTA desde " + emu::Cpu::hex(donde) + ", " + std::to_string(mal) + " palabras").c_str() : "igual");
        std::printf("     Pitaya frente al intérprete: %s\n", ref ? "igual" : "DISTINTA");
        (void)la; (void)ea;
    }
    // Traza de dos vueltas para llvm-mca.
    auto traza = [&](Maquina& m, const char* n, auto corre, auto desde) { std::FILE* f = std::fopen((d + "/" + n + ".traza").c_str(), "w"); bool ya = false; m.c.mira = [&](uint64_t pc) { ya = ya || desde(pc); uint32_t x; std::memcpy(&x, m.c.mem(pc, 4), 4); if (ya) std::fprintf(f, "%08x\n", x); }; corre(); m.c.mira = nullptr; std::fclose(f); };
    traza(w, "wc", [&] { guardar(); wc(2); }, [&](uint64_t pc) { return pc == w.sim.at("func_80011400"); });
    wc(0);
    std::memcpy(B + 0x80800000, A + 0x80800000, 0x300000);
    traza(p, "pit", [&] { pit(2); }, [&](uint64_t pc) { return pc == p.sim.at("pit_f_80006000"); });
}
