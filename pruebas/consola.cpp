// Ejecuta banco/salida/banco-* en la PC, con lo mínimo de Linux, para comprobar que el banco funciona.
// El tiempo que da aquí cuenta instrucciones, no nanosegundos.
#include "maquina.hpp"
int main(int, char** v) {
    uint8_t* G = memoria_juego();
    Maquina m(G, 1ull << 40);
    if (!m.cargar(v[1])) return std::puts("no pude cargar"), 1;
    std::vector<uint8_t> extra(16 << 20);
    m.c.z.resize(3);
    bool fin = false;
    int sale = 9;
    m.c.svc = [&](emu::Cpu& c) -> int64_t {
        switch (c.x[8]) {
        case 64: fwrite(m.c.mem(c.x[1], unsigned(c.x[2])), 1, c.x[2], stdout); return int64_t(c.x[2]);
        case 279: return 3;
        case 46: return 0;
        case 222:
            if (!c.x[0]) { c.z.push_back({0x7A00000000ull, extra.size(), extra.data()}); return 0x7A00000000ll; }
            c.z.push_back({c.x[0], c.x[1], G + 0x80000000ull});
            return int64_t(c.x[0]);
        case 113: { const int64_t t[2] = {int64_t(c.pasos / 1000000), int64_t(c.pasos % 1000000) * 1000}; std::memcpy(m.c.mem(c.x[1], 16), t, 16); return 0; }
        case 94: fin = true; sale = int(c.x[0]); c.alto = true; return 0;
        }
        c.falla("llamada a Linux " + std::to_string(c.x[8]));
        return -38;
    };
    uint64_t e;
    { std::ifstream f(v[1], std::ios::binary); f.seekg(24); f.read(reinterpret_cast<char*>(&e), 8); }
    m.c.x[31] = Maquina::kPila + m.pila.size() - 64;
    m.c.correr(e, 2000000000);
    if (!fin) std::printf("se detuvo: %s\n", m.c.error.c_str());
    return sale;
}
