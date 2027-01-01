// Contexto del juego y lo que el código generado espera del motor.
#pragma once
#include <stddef.h>
#include <stdint.h>

// Los primeros 464 bytes coinciden con CpuContext de WiiCompiled, menos fpr_wc: Pitaya guarda los
// decimales en ps[], sin pérdida (ps0 en doble, como el procesador de la Wii).
typedef struct PitCtx {
    uint32_t gpr[32];
    uint32_t cr, lr, ctr, xer, fpscr, pc;
    uint64_t fpr_wc[32];
    uint32_t gqr[8];
    uint32_t hid0, hid1, hid2, srr0, srr1, msr;
    double ps[32][2];
    uint32_t ca;  // XER[CA]; xer guarda lo demás
    uint32_t res; // respuesta de las funciones auxiliares
    float par[2]; // ídem, para psq_l y psq_st
    uint32_t spr[16];
    uint8_t* mem; // dirección real del 0 del juego
    void* motor;          // el contexto del motor (CpuContext en WiiCompiled)
    uint32_t cola_aparte; // distinto de 0: los comandos gráficos van por pit_io_escribir (rt/cola.S)
    uint32_t hueco;
} PitCtx;

// puente.S usa estos números.
#if defined(__clang__) && defined(__aarch64__)
#define PIT_HOJA __attribute__((preserve_all)) // puente.S cuenta con ello: clang 17 o posterior
#else
#define PIT_HOJA
#endif
#ifdef __cplusplus
static_assert(offsetof(PitCtx, ps) == 464 && offsetof(PitCtx, ca) == 976 && offsetof(PitCtx, par) == 984 && offsetof(PitCtx, mem) == 1056 && offsetof(PitCtx, motor) == 1064 && offsetof(PitCtx, cola_aparte) == 1072 && sizeof(PitCtx) == 1080, "cambió el contexto");
extern "C" {
#endif
// Las pone el motor.
uint32_t pit_io_leer(PitCtx*, uint32_t dir, uint32_t bytes);
void pit_io_escribir(PitCtx*, uint32_t dir, uint32_t bytes, uint32_t valor);
void pit_lento(PitCtx*, uint32_t destino);       // función que no está traducida
uint64_t pit_tiempo(PitCtx*);                    // registro TB
void pit_fatal(PitCtx*, uint32_t pc, uint32_t palabra);
PIT_HOJA double pit_frsqrte(double);
PIT_HOJA double pit_fres(double);

// Opcional: instrucciones que el motor atiende a su manera (registros especiales…). 1 si ya está hecha.
int pit_especial(PitCtx*, uint32_t pc, uint32_t palabra);

// Las pone Pitaya.
void pit_interpretar(PitCtx*, uint32_t pc, uint32_t palabra); // una instrucción poco común
void pit_psq_leer(PitCtx*, uint32_t dir, uint32_t forma);     // forma: GQR | W << 3
void pit_psq_escribir(PitCtx*, uint32_t dir, uint32_t forma);
void pit_entrar(PitCtx*, const void* funcion);                // desde C hacia código traducido
void pit_entrar_en(PitCtx*, uint32_t dir);                    // ídem, con la dirección del juego
#ifdef __cplusplus
}
#endif
