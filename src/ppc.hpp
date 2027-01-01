// Decodificador de PowerPC Gekko/Broadway.
#pragma once
#include <cstdint>

namespace pit {

enum class Op : uint8_t {
    malo,
    // enteros
    addi, addis, addic, addic_, subfic, mulli, ori, oris, xori, xoris, andi_, andis_,
    add, addc, adde, addze, addme, subf, subfc, subfe, subfze, subfme, neg, mullw, mulhw, mulhwu, divw, divwu,
    and_, andc, or_, orc, xor_, nand, nor, eqv, extsb, extsh, cntlzw, slw, srw, sraw, srawi,
    rlwinm, rlwimi, rlwnm, cmpi, cmpli, cmp, cmpl,
    // saltos y condiciones
    b, bc, bclr, bcctr, sc, rfi, tw, twi,
    crand, crandc, creqv, crnand, crnor, cror, crorc, crxor, mcrf, mcrxr, mcrfs, mfcr, mtcrf,
    mfspr, mtspr, mftb, mfmsr, mtmsr, mfsr, mtsr, mfsrin, mtsrin,
    // memoria
    lbz, lbzu, lbzx, lbzux, lhz, lhzu, lhzx, lhzux, lha, lhau, lhax, lhaux, lwz, lwzu, lwzx, lwzux,
    stb, stbu, stbx, stbux, sth, sthu, sthx, sthux, stw, stwu, stwx, stwux,
    lhbrx, lwbrx, sthbrx, stwbrx, lmw, stmw, lswi, lswx, stswi, stswx, lwarx, stwcx,
    lfs, lfsu, lfsx, lfsux, lfd, lfdu, lfdx, lfdux, stfs, stfsu, stfsx, stfsux, stfd, stfdu, stfdx, stfdux, stfiwx,
    psq_l, psq_lu, psq_lx, psq_lux, psq_st, psq_stu, psq_stx, psq_stux,
    dcbz, dcbz_l, nada, // nada: caché, barreras
    // decimales
    fadds, fsubs, fmuls, fdivs, fmadds, fmsubs, fnmadds, fnmsubs, fres,
    fadd, fsub, fmul, fdiv, fmadd, fmsub, fnmadd, fnmsub, fsel, frsqrte, frsp, fctiw, fctiwz, fmr, fneg, fabs_, fnabs,
    fcmpu, fcmpo, mffs, mtfsf, mtfsfi, mtfsb0, mtfsb1,
    ps_add, ps_sub, ps_mul, ps_div, ps_madd, ps_msub, ps_nmadd, ps_nmsub, ps_madds0, ps_madds1, ps_muls0, ps_muls1,
    ps_sum0, ps_sum1, ps_sel, ps_res, ps_rsqrte, ps_neg, ps_abs, ps_nabs, ps_mr,
    ps_merge00, ps_merge01, ps_merge10, ps_merge11, ps_cmpu0, ps_cmpo0, ps_cmpu1, ps_cmpo1,
};

struct Ins {
    uint32_t w = 0;
    Op op = Op::malo;
    unsigned d() const { return (w >> 21) & 31; }
    unsigned a() const { return (w >> 16) & 31; }
    unsigned b() const { return (w >> 11) & 31; }
    unsigned c() const { return (w >> 6) & 31; }
    bool rc() const { return w & 1; }
    bool oe() const { return w & 0x400; }
    int32_t si() const { return int16_t(w); }
    uint32_t ui() const { return w & 0xFFFF; }
    unsigned sh() const { return b(); }
    unsigned mb() const { return c(); }
    unsigned me() const { return (w >> 1) & 31; }
    unsigned crfd() const { return (w >> 23) & 7; }
    unsigned crfs() const { return (w >> 18) & 7; }
    bool lk() const { return w & 1; }
    unsigned bo() const { return d(); }
    unsigned bi() const { return a(); }
    unsigned spr() const { return ((w >> 16) & 31) | ((w >> 6) & 0x3E0); }
    int32_t psq_d() const { return int32_t(w << 20) >> 20; }
    unsigned psq_i() const { return (w >> 12) & 7; }
    bool psq_w() const { return (w >> 15) & 1; }
    unsigned psqx_i() const { return (w >> 7) & 7; }
    bool psqx_w() const { return (w >> 10) & 1; }
    uint32_t destino(uint32_t pc) const { // de b y bc
        const int32_t o = op == Op::b ? int32_t(w << 6) >> 6 & ~3 : int32_t(int16_t(w & 0xFFFC));
        return (w & 2) ? uint32_t(o) : pc + uint32_t(o);
    }
};

Ins decodificar(uint32_t w);
const char* nombre(Op);

inline uint32_t mascara(unsigned mb, unsigned me) {
    const uint32_t x = 0xFFFFFFFFu >> mb, y = 0xFFFFFFFFu << (31 - me);
    return mb <= me ? (x & y) : (x | y);
}

} // namespace pit
