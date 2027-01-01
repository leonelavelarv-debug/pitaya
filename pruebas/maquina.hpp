// Junta el código traducido, puente.S y el emulador; C se ejecuta en la PC por medio de brk.
#pragma once
#include "../rt/pitaya_rt.h"
#include "../src/elf.hpp"
#include "emulador.hpp"
#include <fstream>
#include <iterator>
#include <map>
#include <sys/mman.h>

struct Io { char que; uint32_t dir, n, v; bool operator==(const Io& o) const { return que == o.que && dir == o.dir && n == o.n && v == o.v; } };
inline std::vector<Io>* g_io = nullptr;
inline std::function<void(PitCtx*, uint32_t)> g_lento;
inline std::string g_fatal;
inline std::function<bool(uint32_t, uint32_t)> g_cola; // la vía lenta de la cola gráfica
extern "C" {
__attribute__((used)) inline uint32_t pit_io_leer(PitCtx*, uint32_t d, uint32_t n) { const uint32_t v = (d * 2654435761u) >> (32 - 8 * n); if (g_io) g_io->push_back({'l', d, n, v}); return v; }
__attribute__((used)) inline void pit_io_escribir(PitCtx*, uint32_t d, uint32_t n, uint32_t v) { if (n < 4) v &= (1u << 8 * n) - 1; if (g_cola && d == 0xCC008000u && g_cola(n, v)) return; if (g_io) g_io->push_back({'e', d, n, v}); }
__attribute__((used)) inline void pit_lento(PitCtx* c, uint32_t d) { if (g_lento) g_lento(c, d); else g_fatal = "destino sin traducir " + emu::Cpu::hex(d); }
__attribute__((used)) inline uint64_t pit_tiempo(PitCtx*) { return 0x0000000512345678ull; }
__attribute__((used)) inline void pit_fatal(PitCtx*, uint32_t pc, uint32_t w) { char b[64]; std::snprintf(b, sizeof b, "fatal en %08X: %08X", pc, w); g_fatal = b; }
__attribute__((used)) inline double pit_frsqrte(double v) { return 1.0 / std::sqrt(v); }
__attribute__((used)) inline double pit_fres(double v) { return 1.0 / v; }
}

class Maquina {
public:
    static constexpr uint64_t kPila = 0x7D00000000ull, kCtx = 0x7C00000000ull;
    emu::Cpu c;
    std::vector<uint8_t> tls = std::vector<uint8_t>(1 << 20), img, pila = std::vector<uint8_t>(1 << 20);
    std::map<std::string, uint64_t> sim;
    PitCtx* ctx;
    uint64_t base = 0, tam_texto = 0;
    explicit Maquina(uint8_t* mem_juego, uint64_t b) : base(b), G(mem_juego) {
        ctx = static_cast<PitCtx*>(aligned_alloc(16, (sizeof(PitCtx) + 15) & ~size_t(15)));
        std::memset(ctx, 0, sizeof *ctx);
    }
    ~Maquina() { free(ctx); }
    bool cargar(const std::string& elf) {
        std::ifstream f(elf, std::ios::binary);
        std::vector<uint8_t> e(std::istreambuf_iterator<char>(f), {});
        if (e.size() < 64) return false;
        auto q = [&](size_t o) { uint64_t v; std::memcpy(&v, &e[o], 8); return v; };
        auto h = [&](size_t o) { uint16_t v; std::memcpy(&v, &e[o], 2); return v; };
        auto w = [&](size_t o) { uint32_t v; std::memcpy(&v, &e[o], 4); return v; };
        uint64_t fin = 0, kImg = ~0ull;
        for (int k = 0; k < h(56); ++k) { const size_t p = q(32) + 56 * size_t(k); if (w(p) == 1) kImg = std::min<uint64_t>(kImg, q(p + 16) & ~0xFFFull); }
        for (int k = 0; k < h(56); ++k) { const size_t p = q(32) + 56 * size_t(k); if (w(p) == 1) fin = std::max(fin, q(p + 16) + q(p + 40) - kImg); }
        img.assign(fin, 0);
        for (int k = 0; k < h(56); ++k) { const size_t p = q(32) + 56 * size_t(k); if (w(p) == 1) std::memcpy(&img[q(p + 16) - kImg], &e[q(p + 8)], q(p + 32)); }
        for (int k = 0; k < h(60); ++k) {
            const size_t s = q(40) + 64 * size_t(k);
            if (w(s + 4) != 2) continue;
            const size_t t = q(40) + 64 * size_t(w(s + 40)), nom = q(t + 24);
            for (size_t o = q(s + 24); o < q(s + 24) + q(s + 32); o += 24) if (w(o)) sim[reinterpret_cast<char*>(&e[nom + w(o)])] = q(o + 8);
        }
        c.z = {{kImg, img.size(), img.data()}, {kCtx, sizeof(PitCtx), reinterpret_cast<uint8_t*>(ctx)}, {kPila, pila.size(), pila.data()}, {base, 0xCC000000ull, G}, {base + 0xCE000000ull, 0x32000000ull, G + 0xCE000000ull}};
        c.tls = 0x7B00000000ull;
        c.z.push_back({c.tls, tls.size(), tls.data()});
        c.brk = [this](emu::Cpu& k, unsigned n) { gancho(k, n); };
        return true;
    }
    // Con rt/wiicompiled.cpp: se entra por func_XXXXXXXX con un CpuContext, como hace el runtime.
    bool wc = false;
    PitCtx *motor = nullptr, *suyo = nullptr; // CpuContext (misma forma, hasta srr) y el PitCtx del adaptador
    std::function<void(PitCtx*, uint32_t)> lento_wc;
    template <class T> T* real(uint64_t d) { for (auto& z : c.z) if (d >= z.ini && d < z.ini + z.tam) return reinterpret_cast<T*>(z.p + (d - z.ini)); return nullptr; }
    void preparar_wc() {
        wc = true;
        motor = real<PitCtx>(sim.at("contexto_wc"));
        uint64_t t = 0;
        for (auto& x : sim) if (x.first.find("5t_ctxE") != std::string::npos) t = x.second;
        suyo = real<PitCtx>(c.tls + 16 + t);
    }
    bool correr(const std::string& fn, uint64_t max = 400000000) {
        ctx->mem = reinterpret_cast<uint8_t*>(base);
        c.x[0] = kCtx;
        c.x[1] = sim.at(fn);
        c.x[31] = kPila + pila.size() - 64;
        for (int k = 19; k < 30; ++k) c.x[k] = 0xABC0000 + unsigned(k);
        for (int k = 8; k < 16; ++k) c.v[k].d[0] = 0xDEF0000 + unsigned(k);
        c.error.clear();
        g_fatal.clear();
        if (wc) c.x[0] = sim.at("contexto_wc");
        c.correr(sim.at(wc ? "entrar_wc" : "pit_entrar"), max);
        if (c.error.empty() && !g_fatal.empty()) c.error = g_fatal;
        for (int k = 19; k < 30; ++k) if (c.error.empty() && c.x[k] != 0xABC0000 + unsigned(k)) c.error = "no conserva x" + std::to_string(k);
        for (int k = 8; k < 16; ++k) if (c.error.empty() && c.v[k].d[0] != 0xDEF0000 + unsigned(k)) c.error = "no conserva d" + std::to_string(k);
        if (c.error.empty() && c.x[31] != kPila + pila.size() - 64) c.error = "pila descuadrada";
        return c.error.empty();
    }

    uint8_t byte(uint64_t d) { for (auto& z : c.z) if (d >= z.ini && d < z.ini + z.tam) return z.p[d - z.ini]; return 0; }
    uint64_t leer(uint64_t d) { uint64_t v = 0; for (int k = 8; k--;) v = v << 8 | byte(d + unsigned(k)); return v; }
    void pon_byte(uint64_t d, uint8_t v) { for (auto& z : c.z) if (d >= z.ini && d < z.ini + z.tam) z.p[d - z.ini] = v; }
    void poner(uint64_t d, uint64_t v) { for (auto& z : c.z) if (d >= z.ini && d < z.ini + z.tam) std::memcpy(z.p + (d - z.ini), &v, 8); }

private:
    uint8_t* G;
    void gancho_wc(emu::Cpu& k, unsigned n) {
        // f18-f31 siguen en sus registros: pit_s_lento solo los guarda en la pila. Aquí hacen falta para el intérprete.
        if (n == 20) for (int f = 18; f < 32; ++f) std::memcpy(suyo->ps[f], &k.v[f - 4], 16);
        const uint64_t a0 = k.x[0], a1 = k.x[1], a2 = k.x[2];
        const double d0 = emu::como<double>(k.v[0].d[0]);
        const bool hoja = n == 4 || n == 5; // PIT_HOJA: conserva casi todo
        for (int r = 0; r < (hoja ? 9 : 19); ++r) k.x[r] = 0xBAD00000000ull + unsigned(r);
        for (int r = 0; r < (hoja ? 8 : 32); ++r) { if (r < 8 || r > 15) k.v[r].d[0] = 0x7FF8BAD000000000ull; k.v[r].d[1] = 0x7FF8BAD000000000ull; }
        k.N = !k.N, k.Z = !k.Z, k.C = !k.C, k.V = !k.V;
        if (k.x[31] % 16) { k.falla("pila sin alinear"); return; }
        PitCtx* p = real<PitCtx>(a0);
        if (n == 4 || n == 5) { k.v[0].d[0] = emu::como<uint64_t>(n == 4 ? pit_frsqrte(d0) : pit_fres(d0)); return; }
        if (n < 20 && p != suyo) { k.falla("contexto equivocado"); return; }
        suyo->mem = G;
        switch (n) {
        case 2: pit_psq_leer(p, uint32_t(a1), uint32_t(a2)); break;
        case 3: pit_psq_escribir(p, uint32_t(a1), uint32_t(a2)); break;
        case 6: pit_interpretar(p, uint32_t(a1), uint32_t(a2)); break;
        case 20: {
            if (real<PitCtx>(a1) != motor) { k.falla("CpuContext equivocado"); return; }
            lento_wc(motor, uint32_t(a0));
            const uint32_t ap = suyo->cola_aparte; // otro hilo pasó por aquí
            std::memset(suyo, 0xA5, sizeof *suyo);
            suyo->cola_aparte = ap;
            break;
        }
        case 21: case 22: case 23: pit_io_escribir(nullptr, 0xCC008000u, 1u << (n - 21), uint32_t(a0)); break;
        case 24: case 25: case 26: k.x[0] = pit_io_leer(nullptr, uint32_t(a0), 1u << (n - 24)); break;
        default: pit_io_escribir(nullptr, uint32_t(a0), 1u << (n - 27), uint32_t(a1));
        }
        suyo->mem = reinterpret_cast<uint8_t*>(base);
        if (!g_fatal.empty()) k.falla(g_fatal);
    }
    void gancho(emu::Cpu& k, unsigned n) {
        // C puede ensuciar todo lo que su convenio le permite.
        const uint64_t a0 = k.x[0], a1 = k.x[1], a2 = k.x[2], a3 = k.x[3];
        if (wc) return gancho_wc(k, n);
        const double d0 = emu::como<double>(k.v[0].d[0]);
        const bool hoja = n == 4 || n == 5; // PIT_HOJA: conserva casi todo
        for (int r = 0; r < (hoja ? 9 : 19); ++r) k.x[r] = 0xBAD00000000ull + unsigned(r);
        for (int r = 0; r < (hoja ? 8 : 32); ++r) { if (r < 8 || r > 15) k.v[r].d[0] = 0x7FF8BAD000000000ull; k.v[r].d[1] = 0x7FF8BAD000000000ull; }
        k.N = !k.N, k.Z = !k.Z, k.C = !k.C, k.V = !k.V;
        if (k.x[31] % 16) { k.falla("pila sin alinear"); return; }
        if (n < 8 && n != 4 && n != 5 && a0 != kCtx) { k.falla("contexto equivocado"); return; }
        ctx->mem = G; // las funciones de C ven la memoria de la PC
        switch (n) {
        case 0: k.x[0] = pit_io_leer(ctx, uint32_t(a1), uint32_t(a2)) | 0xFFFFFFFF00000000ull; break;
        case 1: pit_io_escribir(ctx, uint32_t(a1), uint32_t(a2), uint32_t(a3)); break;
        case 2: pit_psq_leer(ctx, uint32_t(a1), uint32_t(a2)); break;
        case 3: pit_psq_escribir(ctx, uint32_t(a1), uint32_t(a2)); break;
        case 4: k.v[0].d[0] = emu::como<uint64_t>(pit_frsqrte(d0)); break;
        case 5: k.v[0].d[0] = emu::como<uint64_t>(pit_fres(d0)); break;
        case 6: pit_interpretar(ctx, uint32_t(a1), uint32_t(a2)); break;
        case 7: pit_lento(ctx, uint32_t(a1)); break;
        default: if (ganchos) ganchos(ctx, n); else k.falla("gancho desconocido");
        }
        ctx->mem = reinterpret_cast<uint8_t*>(base);
        if (!g_fatal.empty()) k.falla(g_fatal);
    }
public:
    std::function<void(PitCtx*, unsigned)> ganchos;
};

inline uint8_t* memoria_juego() { // 4 GB reservados; solo ocupa lo que se toca
    void* p = mmap(nullptr, 1ull << 32, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    return p == MAP_FAILED ? nullptr : static_cast<uint8_t*>(p);
}
inline bool enlazar(const std::string& obj, const std::string& elf, const std::string& dir, bool cola = false, bool wc = false) {
    const std::string q = "ld.lld -static -e pit_entrar --image-base=0x7E00000000 -o " + elf + " " + obj + " " + dir + "/puente.o " + dir + (wc ? "/motor.o " + dir + "/wiicompiled.o " + dir + "/salidas.o --unresolved-symbols=ignore-all" : "/ganchos.o") + (cola ? " " + dir + "/cola.o " + dir + "/cola_datos.o" : "");
    return std::system(q.c_str()) == 0;
}
