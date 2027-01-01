// Código corriente, como el de un juego. Se ejecuta en la PC y, traducido, en el emulador: la salida debe ser
// idéntica. A diferencia de las otras pruebas, aquí el árbitro no es el intérprete de Pitaya.
typedef unsigned int u32; typedef int s32; typedef unsigned short u16; typedef short s16; typedef unsigned char u8; typedef signed char s8;
typedef unsigned long long u64; typedef long long s64;
#define N __attribute__((noinline))
#ifdef PPC
static float fmaf_(float a, float b, float c) { float r; __asm__("fmadds %0,%1,%2,%3" : "=f"(r) : "f"(a), "f"(b), "f"(c)); return r; }
static double fma_(double a, double b, double c) { double r; __asm__("fmadd %0,%1,%2,%3" : "=d"(r) : "d"(a), "d"(b), "d"(c)); return r; }
void* memcpy(void* d, const void* s, u32 n) { u8* a = d; const u8* b = s; while (n--) *a++ = *b++; return d; }
void* memset(void* d, int v, u32 n) { u8* a = d; while (n--) *a++ = (u8)v; return d; }
// De entero a decimal como lo hace Metrowerks, el compilador de los juegos: una sola resta de dobles que
// redondea a simple. clang usa dos instrucciones y no probaría lo mismo.
typedef union { unsigned u[2]; double d; } Par_;
static __attribute__((noinline)) float uf(u32 v) { Par_ a = {{0x43300000u, v}}, b = {{0x43300000u, 0}}; float r; __asm__("fsubs %0,%1,%2" : "=f"(r) : "d"(a.d), "d"(b.d)); return r; }
static inline float sf(s32 v) { Par_ a = {{0x43300000u, (u32)v ^ 0x80000000u}}, b = {{0x43300000u, 0x80000000u}}; float r; __asm__("fsubs %0,%1,%2" : "=f"(r) : "d"(a.d), "d"(b.d)); return r; }
static float mads(double a, double b, double c) { float r; __asm__("fmadds %0,%1,%2,%3" : "=f"(r) : "d"(a), "d"(b), "d"(c)); return r; }
#else
#define uf(v) ((float)(u32)(v))
#define sf(v) ((float)(s32)(v))
#define mads(a, b, c) ((float)__builtin_fma(a, b, c))
#include <string.h>
#define fmaf_ __builtin_fmaf
#define fma_ __builtin_fma
#endif
static u32* sal; static u32 r_;
static u32 azar(void) { r_ ^= r_ << 13; r_ ^= r_ >> 17; r_ ^= r_ << 5; return r_; }
static void p(u32 v) { *sal++ = v; }
static void pf(float f) { union { float f; u32 u; } x = {f}; p(f != f ? 0x7FC00000u : x.u); }
static void pd(double f) { union { double f; u64 u; } x = {f}; if (f != f) { p(0x7FF80000u); p(0); return; } p((u32)(x.u >> 32)); p((u32)x.u); }
static void p64(u64 v) { p((u32)(v >> 32)); p((u32)v); }

// La del cuelgue: GXGetYScaleFactor.
N static u32 lineas(u16 efb, u32 esc) { if (!esc) return 1; u32 c = (efb - 1) * 256u, r = c / esc + 1, m = esc; if (esc > 128 && esc < 256) { while (m % 2 == 0) m /= 2; if (c % m == 0) r++; } return r > 1024 ? 1024 : r; }
N static float escala_y(u16 efb, u16 xfb) {
    u32 t = xfb; float y = uf(xfb) / uf(efb), f; u32 i = (u32)(256.0f / y) & 0x1FF, q = lineas(efb, i); int tope = 2000;
    while (q > xfb && tope--) { t--; y = uf(t) / uf(efb); i = (u32)(256.0f / y) & 0x1FF; q = lineas(efb, i); }
    f = y;
    while (q < xfb && tope--) { f = y; t++; y = uf(t) / uf(efb); i = (u32)(256.0f / y) & 0x1FF; q = lineas(efb, i); }
    p((u32)tope);
    return f;
}
N static void conversiones(void) {
    for (int k = 0; k < 24; k++) {
        const s32 a = (s32)azar() >> (azar() & 31); const u32 b = azar() >> (azar() & 31); const s16 h = (s16)azar(); const u8 c = (u8)azar();
        const float x = (float)a, y = (float)b, z = (float)h, w = (float)c; const double q = (double)a, v = (double)b;
        pf(x); pf(y); pf(z); pf(w); pd(q); pd(v); pf(x + z); pf(y * w); pf(z - w); pf((float)(q + v)); pd(q * 0.5 + w);
        p((u32)(s32)z); p((u32)(s32)(w * 1.75f)); p((u32)(z * z * 0.001f)); p((u32)(s32)(q * 0.25)); p((u32)(v * 0.5)); p((u32)(s16)(w - 128.0f)); p((u8)(w * 0.5f));
        pf((float)((a & 0xFFFF) - 32768) / 32768.0f);
        pf(sf(a)); pf(uf(b)); pf(sf(h) * 0.5f); pf(uf(c) / sf(h | 1)); pf(mads(q, 0.1, v));
    }
}
N static double poli(double x) { double r = 0; static const double c[] = {1.0, -0.5, 1.0 / 24, -1.0 / 720, 1.0 / 40320}; for (int k = 4; k >= 0; k--) r = r * x + c[k]; return r; }
N static float raiz(float x) { if (!(x > 0)) return 0; double g = x > 1 ? x : 1; for (int k = 0; k < 40; k++) g = 0.5 * (g + x / g); return (float)g; }
typedef struct { float x, y, z; } V3; typedef struct { float m[3][4]; } M34;
N static V3 mul(const M34* m, V3 v) { V3 r; r.x = m->m[0][0] * v.x + m->m[0][1] * v.y + m->m[0][2] * v.z + m->m[0][3]; r.y = m->m[1][0] * v.x + m->m[1][1] * v.y + m->m[1][2] * v.z + m->m[1][3]; r.z = m->m[2][0] * v.x + m->m[2][1] * v.y + m->m[2][2] * v.z + m->m[2][3]; return r; }
N static float largo(V3 v) { return raiz(v.x * v.x + v.y * v.y + v.z * v.z); }
N static V3 cruz(V3 a, V3 b) { V3 r = {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; return r; }
N static float fm(float a, float b, float c) { return fmaf_(a, b, c) - fmaf_(a, -b, c); }
N static double fmd(double a, double b, double c) { return fma_(a, b, -c); }
N static void geometria(void) {
    M34 m; V3 v, ac = {0, 0, 0};
    for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) m.m[i][j] = (float)((s32)(azar() % 2001) - 1000) * 0.0011f;
    v.x = (float)(azar() % 100); v.y = (float)(azar() % 77) * 0.3f; v.z = -3.5f;
    for (int k = 0; k < 12; k++) { V3 q = mul(&m, v); const float l = largo(q); if (l > 0.001f) { q.x /= l; q.y /= l; q.z /= l; } ac = cruz(q, v); v.x = q.x + ac.y * 0.125f; v.y = q.y; v.z = ac.z * 0.5f - q.z; pf(l); pf(v.x); pf(v.y); pf(v.z); pf(fm(v.x, l, ac.x)); pd(fmd(v.x, l, 0.1)); }
    pd(poli(v.x * v.x)); pf((float)poli(0.25)); pd((double)ac.x / 3.0); pf(ac.y < 0 ? -ac.y : ac.y); pf(ac.x > ac.z ? ac.x : ac.z);
}
N static u32 comparar(float a, float b, double c) { return (a < b) | (a <= b) << 1 | (a > b) << 2 | (a >= b) << 3 | (a == b) << 4 | (a != b) << 5 | (c < a) << 6 | !(c >= b) << 7; }
N static void comparaciones(void) {
    float nan, v[6]; *(volatile u32*)&nan = 0x7FC00000u; v[0] = 0; v[1] = -0.0f; v[2] = 1.5f; v[3] = -7.25f; v[4] = nan; v[5] = 1e30f;
    for (int i = 0; i < 6; i++) for (int j = 0; j < 6; j++) { p(comparar(v[i], v[j], v[(i + j) % 6])); p((s32)(i * 7 - j * 9) < (s32)(j - i)); p((u32)(i - j) < (u32)(j - i - 1)); }
}
N static void largos(void) {
    u64 a = (u64)azar() << 32 | azar(), b = (u64)azar() << 20 ^ azar(); s64 c = (s64)a >> 7;
    for (int k = 0; k < 20; k++) { const u32 n = azar() & 63; a += b; b = (b << 1 | b >> 63) ^ a; c -= (s64)(a * 3); p64(a); p64(b >> n); p64((u64)c << n); p64((u64)((s64)b >> n)); p64(a * b); p((a < b) | (c < 0) << 1 | ((s64)a > c) << 2 | (a == b) << 3); p64((u64)(u32)a * (u32)b); p64((u64)((s64)(s32)a * (s32)b)); p64(-a); }
}
typedef struct Cosa Cosa; typedef struct { s32 (*usa)(Cosa*, s32); float (*mide)(const Cosa*, float); } Tabla; struct Cosa { const Tabla* t; s32 v; float f; u8 b : 3, d : 5; s16 h; Cosa* sig; };
N static s32 usa1(Cosa* c, s32 n) { c->v += n * 3; c->b++; return c->v ^ n; } N static s32 usa2(Cosa* c, s32 n) { c->h = (s16)(c->h - n); c->d += 2; return c->h * n / 7; }
N static s32 usa3(Cosa* c, s32 n) { if (n > 0 && c->sig) return c->sig->t->usa(c->sig, n - 1) + 1; c->v--; return n % 5; }
N static float mide1(const Cosa* c, float x) { return c->f * x + (float)c->v; } N static float mide2(const Cosa* c, float x) { return x - (float)c->h * 0.5f; }
static const Tabla T_[3] = {{usa1, mide1}, {usa2, mide2}, {usa3, mide1}};
N static void objetos(void) {
    Cosa c[9]; for (int k = 0; k < 9; k++) { c[k].t = &T_[azar() % 3]; c[k].v = (s32)azar() >> 12; c[k].f = (float)k * 0.25f; c[k].b = k & 7; c[k].d = (u8)azar() & 31; c[k].h = (s16)azar(); c[k].sig = k ? &c[k - 1] : 0; }
    for (int v = 0; v < 4; v++) for (int k = 8; k >= 0; k--) { p((u32)c[k].t->usa(&c[k], (s32)(azar() % 21) - 6)); pf(c[k].t->mide(&c[k], (float)v + 0.5f)); p(c[k].b | c[k].d << 8); }
}
N static u32 caso(u32 k, u32 x) { switch (k) { case 0: return x + 1; case 1: return x * 5; case 2: return x >> 3; case 3: return ~x; case 4: return x ^ 0x5555; case 5: return (x << 7) | (x >> 25); case 6: return x & 0x00FFFF00; case 7: return x / 10; case 8: return x % 1000; case 20: return 77; case -5u: return 5; default: return x - k; } }
N static s32 fib(s32 n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
N static void ordenar(s32* a, int n) { if (n < 2) return; s32 q = a[n / 2]; int i = 0, j = n - 1; while (i <= j) { while (a[i] < q) i++; while (a[j] > q) j--; if (i <= j) { s32 t = a[i]; a[i++] = a[j]; a[j--] = t; } } ordenar(a, j + 1); ordenar(a + i, n - i); }
N static u32 suma_va(int n, ...) { __builtin_va_list l; __builtin_va_start(l, n); double d = 0; u32 s = 0; for (int k = 0; k < n; k++) if (k & 1) d += __builtin_va_arg(l, double); else s += __builtin_va_arg(l, u32); __builtin_va_end(l); return s * 31 + (u32)(s32)d; }
N static s32 muchos(s32 a, s32 b, s32 c, s32 d, s32 e, s32 f, s32 g, s32 h, s32 i, s32 j, float x, double y, float z) { return a - b * c + d / (e | 1) - f % (g | 1) + (h ^ i) - j + (s32)(x * y - z); }
N static void enteros(void) {
    s32 v[40]; char t[48]; for (int k = 0; k < 40; k++) v[k] = (s32)azar() >> (azar() & 15); ordenar(v, 40); for (int k = 0; k < 40; k++) p((u32)v[k]);
    for (u32 k = 0; k < 24; k++) p(caso(k, azar())); p(caso(-5u, 1)); p((u32)fib(13));
    for (int k = 0; k < 12; k++) { const s32 a = (s32)azar(), b = (s32)(azar() >> (azar() & 31)) | 1; const u32 s = azar() & 31; p((u32)(a / b)); p((u32)(a % b)); p((u32)a / (u32)b); p((u32)(a >> s)); p((u32)a >> s); p((u32)a << s); p((u32)a << s | (u32)a >> ((32 - s) & 31)); p((u32)__builtin_clz((u32)b)); p((u32)((s64)a * b >> 32)); p((u32)(s8)a + (u16)b); p((u32)(a / 7)); p((u32)(a % 60)); p((u32)a / 1000u); p((u32)(a < 0 ? -a : a)); }
    int n = 0; for (u32 x = azar(), b = 10; x; x /= b) t[n++] = (char)('0' + x % b); while (n < 48) t[n++] = (char)(n * 3); u32 h = 5381; for (int k = 0; k < 48; k++) h = h * 33 + (u8)t[k]; p(h);
    u32 crc = ~0u; for (int k = 0; k < 48; k++) { crc ^= (u8)t[k]; for (int b = 0; b < 8; b++) crc = crc >> 1 ^ (0xEDB88320u & -(crc & 1)); } p(~crc);
    p(suma_va(6, azar(), 2.5, azar(), -3.25, 7u, 1000.0)); p((u32)muchos(1, 2, 3, (s32)azar(), 5, (s32)azar(), 7, 8, (s32)azar(), 10, 2.5f, 3.25, 1.5f));
}
u32 programa(u32* o, u32 semilla) {
    u32* const o0 = o; sal = o; r_ = semilla | 1;
    pf(escala_y(456, 456)); pf(escala_y(480, 574)); { const u16 e = (u16)(300 + azar() % 200); pf(escala_y(e, (u16)(e + azar() % 120))); }
    conversiones(); geometria(); comparaciones(); largos(); objetos(); enteros();
    return (u32)(sal - o0);
}
