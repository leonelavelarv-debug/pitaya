#include "ppc.hpp"

namespace pit {
namespace {

Op op19(uint32_t w) {
    switch ((w >> 1) & 0x3FF) {
    case 0: return Op::mcrf;
    case 16: return Op::bclr;
    case 33: return Op::crnor;
    case 50: return Op::rfi;
    case 129: return Op::crandc;
    case 150: return Op::nada; // isync
    case 193: return Op::crxor;
    case 225: return Op::crnand;
    case 257: return Op::crand;
    case 289: return Op::creqv;
    case 417: return Op::crorc;
    case 449: return Op::cror;
    case 528: return Op::bcctr;
    }
    return Op::malo;
}

Op op31(uint32_t w) {
    const unsigned x = (w >> 1) & 0x3FF;
    switch (x & 0x1FF) { // con bit OE
    case 8: return Op::subfc;
    case 10: return Op::addc;
    case 40: return Op::subf;
    case 104: return Op::neg;
    case 136: return Op::subfe;
    case 138: return Op::adde;
    case 200: return Op::subfze;
    case 202: return Op::addze;
    case 232: return Op::subfme;
    case 234: return Op::addme;
    case 235: return Op::mullw;
    case 266: return Op::add;
    case 459: return Op::divwu;
    case 491: return Op::divw;
    }
    switch (x) {
    case 0: return Op::cmp;
    case 4: return Op::tw;
    case 11: return Op::mulhwu;
    case 19: return Op::mfcr;
    case 20: return Op::lwarx;
    case 23: return Op::lwzx;
    case 24: return Op::slw;
    case 26: return Op::cntlzw;
    case 28: return Op::and_;
    case 32: return Op::cmpl;
    case 54: case 86: case 246: case 278: case 470: case 982: case 598: case 854: case 566: return Op::nada;
    case 55: return Op::lwzux;
    case 60: return Op::andc;
    case 75: return Op::mulhw;
    case 83: return Op::mfmsr;
    case 87: return Op::lbzx;
    case 119: return Op::lbzux;
    case 124: return Op::nor;
    case 144: return Op::mtcrf;
    case 146: return Op::mtmsr;
    case 150: return Op::stwcx;
    case 151: return Op::stwx;
    case 183: return Op::stwux;
    case 210: return Op::mtsr;
    case 215: return Op::stbx;
    case 242: return Op::mtsrin;
    case 247: return Op::stbux;
    case 279: return Op::lhzx;
    case 284: return Op::eqv;
    case 311: return Op::lhzux;
    case 316: return Op::xor_;
    case 339: return Op::mfspr;
    case 343: return Op::lhax;
    case 371: return Op::mftb;
    case 375: return Op::lhaux;
    case 407: return Op::sthx;
    case 412: return Op::orc;
    case 439: return Op::sthux;
    case 444: return Op::or_;
    case 467: return Op::mtspr;
    case 476: return Op::nand;
    case 512: return Op::mcrxr;
    case 533: return Op::lswx;
    case 534: return Op::lwbrx;
    case 535: return Op::lfsx;
    case 536: return Op::srw;
    case 567: return Op::lfsux;
    case 595: return Op::mfsr;
    case 597: return Op::lswi;
    case 599: return Op::lfdx;
    case 631: return Op::lfdux;
    case 659: return Op::mfsrin;
    case 661: return Op::stswx;
    case 662: return Op::stwbrx;
    case 663: return Op::stfsx;
    case 695: return Op::stfsux;
    case 725: return Op::stswi;
    case 727: return Op::stfdx;
    case 759: return Op::stfdux;
    case 790: return Op::lhbrx;
    case 792: return Op::sraw;
    case 824: return Op::srawi;
    case 918: return Op::sthbrx;
    case 922: return Op::extsh;
    case 954: return Op::extsb;
    case 983: return Op::stfiwx;
    case 1014: return Op::dcbz;
    }
    return Op::malo;
}

Op op4(uint32_t w) {
    switch ((w >> 1) & 0x3F) {
    case 6: return (w >> 1) & 0x40 ? Op::psq_lux : Op::psq_lx;
    case 7: return (w >> 1) & 0x40 ? Op::psq_stux : Op::psq_stx;
    }
    switch ((w >> 1) & 31) {
    case 10: return Op::ps_sum0;
    case 11: return Op::ps_sum1;
    case 12: return Op::ps_muls0;
    case 13: return Op::ps_muls1;
    case 14: return Op::ps_madds0;
    case 15: return Op::ps_madds1;
    case 18: return Op::ps_div;
    case 20: return Op::ps_sub;
    case 21: return Op::ps_add;
    case 23: return Op::ps_sel;
    case 24: return Op::ps_res;
    case 25: return Op::ps_mul;
    case 26: return Op::ps_rsqrte;
    case 28: return Op::ps_msub;
    case 29: return Op::ps_madd;
    case 30: return Op::ps_nmsub;
    case 31: return Op::ps_nmadd;
    }
    switch ((w >> 1) & 0x3FF) {
    case 0: return Op::ps_cmpu0;
    case 32: return Op::ps_cmpo0;
    case 40: return Op::ps_neg;
    case 64: return Op::ps_cmpu1;
    case 72: return Op::ps_mr;
    case 96: return Op::ps_cmpo1;
    case 136: return Op::ps_nabs;
    case 264: return Op::ps_abs;
    case 528: return Op::ps_merge00;
    case 560: return Op::ps_merge01;
    case 592: return Op::ps_merge10;
    case 624: return Op::ps_merge11;
    case 1014: return Op::dcbz_l;
    }
    return Op::malo;
}

Op op59(uint32_t w) {
    switch ((w >> 1) & 31) {
    case 18: return Op::fdivs;
    case 20: return Op::fsubs;
    case 21: return Op::fadds;
    case 24: return Op::fres;
    case 25: return Op::fmuls;
    case 28: return Op::fmsubs;
    case 29: return Op::fmadds;
    case 30: return Op::fnmsubs;
    case 31: return Op::fnmadds;
    }
    return Op::malo;
}

Op op63(uint32_t w) {
    switch ((w >> 1) & 31) {
    case 18: return Op::fdiv;
    case 20: return Op::fsub;
    case 21: return Op::fadd;
    case 23: return Op::fsel;
    case 25: return Op::fmul;
    case 26: return Op::frsqrte;
    case 28: return Op::fmsub;
    case 29: return Op::fmadd;
    case 30: return Op::fnmsub;
    case 31: return Op::fnmadd;
    }
    switch ((w >> 1) & 0x3FF) {
    case 0: return Op::fcmpu;
    case 12: return Op::frsp;
    case 14: return Op::fctiw;
    case 15: return Op::fctiwz;
    case 32: return Op::fcmpo;
    case 38: return Op::mtfsb1;
    case 40: return Op::fneg;
    case 64: return Op::mcrfs;
    case 70: return Op::mtfsb0;
    case 72: return Op::fmr;
    case 134: return Op::mtfsfi;
    case 136: return Op::fnabs;
    case 264: return Op::fabs_;
    case 583: return Op::mffs;
    case 711: return Op::mtfsf;
    }
    return Op::malo;
}

} // namespace

Ins decodificar(uint32_t w) {
    Op o = Op::malo;
    switch (w >> 26) {
    case 3: o = Op::twi; break;
    case 4: o = op4(w); break;
    case 7: o = Op::mulli; break;
    case 8: o = Op::subfic; break;
    case 10: o = (w & 0x200000) ? Op::malo : Op::cmpli; break;
    case 11: o = (w & 0x200000) ? Op::malo : Op::cmpi; break;
    case 12: o = Op::addic; break;
    case 13: o = Op::addic_; break;
    case 14: o = Op::addi; break;
    case 15: o = Op::addis; break;
    case 16: o = Op::bc; break;
    case 17: o = Op::sc; break;
    case 18: o = Op::b; break;
    case 19: o = op19(w); break;
    case 20: o = Op::rlwimi; break;
    case 21: o = Op::rlwinm; break;
    case 23: o = Op::rlwnm; break;
    case 24: o = Op::ori; break;
    case 25: o = Op::oris; break;
    case 26: o = Op::xori; break;
    case 27: o = Op::xoris; break;
    case 28: o = Op::andi_; break;
    case 29: o = Op::andis_; break;
    case 31: o = op31(w); break;
    case 32: o = Op::lwz; break;
    case 33: o = Op::lwzu; break;
    case 34: o = Op::lbz; break;
    case 35: o = Op::lbzu; break;
    case 36: o = Op::stw; break;
    case 37: o = Op::stwu; break;
    case 38: o = Op::stb; break;
    case 39: o = Op::stbu; break;
    case 40: o = Op::lhz; break;
    case 41: o = Op::lhzu; break;
    case 42: o = Op::lha; break;
    case 43: o = Op::lhau; break;
    case 44: o = Op::sth; break;
    case 45: o = Op::sthu; break;
    case 46: o = Op::lmw; break;
    case 47: o = Op::stmw; break;
    case 48: o = Op::lfs; break;
    case 49: o = Op::lfsu; break;
    case 50: o = Op::lfd; break;
    case 51: o = Op::lfdu; break;
    case 52: o = Op::stfs; break;
    case 53: o = Op::stfsu; break;
    case 54: o = Op::stfd; break;
    case 55: o = Op::stfdu; break;
    case 56: o = Op::psq_l; break;
    case 57: o = Op::psq_lu; break;
    case 59: o = op59(w); break;
    case 60: o = Op::psq_st; break;
    case 61: o = Op::psq_stu; break;
    case 63: o = op63(w); break;
    }
    return {w, o};
}

const char* nombre(Op o) {
    static const char* const n[] = {
        "malo", "addi", "addis", "addic", "addic.", "subfic", "mulli", "ori", "oris", "xori", "xoris", "andi.", "andis.",
        "add", "addc", "adde", "addze", "addme", "subf", "subfc", "subfe", "subfze", "subfme", "neg", "mullw", "mulhw",
        "mulhwu", "divw", "divwu", "and", "andc", "or", "orc", "xor", "nand", "nor", "eqv", "extsb", "extsh", "cntlzw",
        "slw", "srw", "sraw", "srawi", "rlwinm", "rlwimi", "rlwnm", "cmpwi", "cmplwi", "cmpw", "cmplw", "b", "bc",
        "bclr", "bcctr", "sc", "rfi", "tw", "twi", "crand", "crandc", "creqv", "crnand", "crnor", "cror", "crorc",
        "crxor", "mcrf", "mcrxr", "mcrfs", "mfcr", "mtcrf", "mfspr", "mtspr", "mftb", "mfmsr", "mtmsr", "mfsr", "mtsr",
        "mfsrin", "mtsrin", "lbz", "lbzu", "lbzx", "lbzux", "lhz", "lhzu", "lhzx", "lhzux", "lha", "lhau", "lhax",
        "lhaux", "lwz", "lwzu", "lwzx", "lwzux", "stb", "stbu", "stbx", "stbux", "sth", "sthu", "sthx", "sthux", "stw",
        "stwu", "stwx", "stwux", "lhbrx", "lwbrx", "sthbrx", "stwbrx", "lmw", "stmw", "lswi", "lswx", "stswi", "stswx",
        "lwarx", "stwcx.", "lfs", "lfsu", "lfsx", "lfsux", "lfd", "lfdu", "lfdx", "lfdux", "stfs", "stfsu", "stfsx",
        "stfsux", "stfd", "stfdu", "stfdx", "stfdux", "stfiwx", "psq_l", "psq_lu", "psq_lx", "psq_lux", "psq_st",
        "psq_stu", "psq_stx", "psq_stux", "dcbz", "dcbz_l", "(cache)", "fadds", "fsubs", "fmuls", "fdivs", "fmadds",
        "fmsubs", "fnmadds", "fnmsubs", "fres", "fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fnmadd", "fnmsub",
        "fsel", "frsqrte", "frsp", "fctiw", "fctiwz", "fmr", "fneg", "fabs", "fnabs", "fcmpu", "fcmpo", "mffs", "mtfsf",
        "mtfsfi", "mtfsb0", "mtfsb1", "ps_add", "ps_sub", "ps_mul", "ps_div", "ps_madd", "ps_msub", "ps_nmadd",
        "ps_nmsub", "ps_madds0", "ps_madds1", "ps_muls0", "ps_muls1", "ps_sum0", "ps_sum1", "ps_sel", "ps_res",
        "ps_rsqrte", "ps_neg", "ps_abs", "ps_nabs", "ps_mr", "ps_merge00", "ps_merge01", "ps_merge10", "ps_merge11",
        "ps_cmpu0", "ps_cmpo0", "ps_cmpu1", "ps_cmpo1"};
    static_assert(sizeof n / sizeof *n == unsigned(Op::ps_cmpo1) + 1, "faltan nombres");
    return n[unsigned(o)];
}

} // namespace pit
