// Reordena cada tramo sin saltos para el Cortex-A53: dos instrucciones por ciclo, en orden, y tres
// ciclos de espera tras cada lectura de memoria.
#include "arm.hpp"
#include <algorithm>

namespace pit {
namespace {

bool chocan(const Mi& x, const Mi& z, bool misma_base) { // accesos a memoria que no se pueden cruzar
    if (!(x.fl & (CARGA | GUARDA)) || !(z.fl & (CARGA | GUARDA)) || !((x.fl | z.fl) & GUARDA)) return false;
    if (x.base == z.base && misma_base) return x.off < z.off + z.tam && z.off < x.off + x.tam;
    return (x.base == 28) == (z.base == 28); // el contexto no se mezcla con la memoria del juego
}

void tramo(Mi* c, size_t n) {
    if (n < 2) return;
    std::vector<std::vector<std::pair<unsigned, unsigned>>> sig(n); // (destino, espera)
    std::vector<unsigned> faltan(n), alto(n), listo(n);
    auto arco = [&](size_t x, size_t z, unsigned e) { sig[x].push_back({unsigned(z), e}); ++faltan[z]; };
    for (size_t k = 0; k < n; ++k) {
        bool base = true;
        for (size_t j = k; j-- > 0;) {
            // ¿c[j] cambió la base de c[k]?
            const bool fija = base && !(c[k].base >= 0 && (c[j].esc >> c[k].base & 1));
            if (c[j].esc & c[k].lee) arco(j, k, c[j].lat);
            else if ((c[j].fl & ESCRIBE_NZ) && (c[k].fl & LEE_NZ)) arco(j, k, 1);
            else if ((c[j].esc & c[k].esc) || (c[j].lee & c[k].esc) || ((c[j].fl & (LEE_NZ | ESCRIBE_NZ)) && (c[k].fl & ESCRIBE_NZ))) arco(j, k, c[j].esc & c[k].esc ? 1 : 0);
            else if (chocan(c[j], c[k], fija)) arco(j, k, 1);
            base = fija;
        }
    }
    for (size_t k = n; k-- > 0;) {
        alto[k] = c[k].lat;
        for (auto& s : sig[k]) alto[k] = std::max(alto[k], s.second + alto[s.first]);
    }
    std::vector<Mi> r;
    r.reserve(n);
    std::vector<unsigned> cola;
    for (size_t k = 0; k < n; ++k) if (!faltan[k]) cola.push_back(unsigned(k));
    for (unsigned ciclo = 0; r.size() < n; ++ciclo) {
        unsigned usado = 0;
        for (int hueco = 0; hueco < 2; ++hueco) {
            int m = -1;
            for (size_t q = 0; q < cola.size(); ++q) {
                const unsigned k = cola[q];
                if (listo[k] > ciclo || (c[k].tipo && (usado >> c[k].tipo & 1))) continue;
                if (m < 0 || alto[k] > alto[cola[size_t(m)]] || (alto[k] == alto[cola[size_t(m)]] && k < cola[size_t(m)])) m = int(q);
            }
            if (m < 0) break;
            const unsigned k = cola[size_t(m)];
            cola.erase(cola.begin() + m);
            usado |= 1u << c[k].tipo;
            r.push_back(c[k]);
            for (auto& s : sig[k]) {
                listo[s.first] = std::max(listo[s.first], ciclo + s.second);
                if (!--faltan[s.first]) cola.push_back(s.first);
            }
        }
    }
    std::copy(r.begin(), r.end(), c);
}

} // namespace

void reordenar(std::vector<Mi>& c, const std::vector<uint32_t>& cortes) {
    size_t a = 0, q = 0;
    for (size_t k = 0; k <= c.size(); ++k) {
        while (q < cortes.size() && cortes[q] < k) ++q;
        const bool corta = k == c.size() || (q < cortes.size() && cortes[q] == k) || (c[k].fl & FRENO) || k - a >= 160;
        if (!corta) continue;
        tramo(c.data() + a, k - a);
        a = k < c.size() && (c[k].fl & FRENO) ? k + 1 : k;
    }
}

} // namespace pit
