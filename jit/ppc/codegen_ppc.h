/*
 * 32-bit PowerPC instruction encoders for the UAE JIT (e500v2 / SPE hosts,
 * also plain 32-bit PowerPC). Each macro appends one big-endian 32-bit
 * instruction word through emit_long(); the backend supplies emit_long.
 *
 * Calling convention (SysV PPC32 ABI): r1 stack pointer, r2 reserved
 * (TLS), r3-r10 arguments / volatile, r3 return value, r11-r12 volatile
 * scratch, r13 small-data base (reserved), r14-r31 callee-saved, LR/CTR
 * volatile, CR0/CR1/CR5-7 volatile, CR2-CR4 callee-saved.
 *
 * The e500v2 has no classic FPU: floating point goes through SPE (efd*,
 * evldd/evstdd), encoded separately.
 */
#ifndef JIT_PPC_CODEGEN_PPC_H
#define JIT_PPC_CODEGEN_PPC_H

enum {
	PPC_R0 = 0, PPC_R1, PPC_R2, PPC_R3, PPC_R4, PPC_R5, PPC_R6, PPC_R7,
	PPC_R8, PPC_R9, PPC_R10, PPC_R11, PPC_R12, PPC_R13, PPC_R14, PPC_R15,
	PPC_R16, PPC_R17, PPC_R18, PPC_R19, PPC_R20, PPC_R21, PPC_R22, PPC_R23,
	PPC_R24, PPC_R25, PPC_R26, PPC_R27, PPC_R28, PPC_R29, PPC_R30, PPC_R31
};
#define PPC_SP PPC_R1

/* special purpose registers */
#define PPC_SPR_XER 1
#define PPC_SPR_LR  8
#define PPC_SPR_CTR 9

/* BO field values for conditional branches */
#define PPC_BO_ALWAYS 20	/* branch always */
#define PPC_BO_TRUE   12	/* branch if CR bit set */
#define PPC_BO_FALSE  4		/* branch if CR bit clear */
#define PPC_BO_DNZ    16	/* decrement CTR, branch if CTR != 0 */

/* CR0 bit numbers for BI */
#define PPC_CR0_LT 0
#define PPC_CR0_GT 1
#define PPC_CR0_EQ 2
#define PPC_CR0_SO 3
#define PPC_CRBIT(crf, bit) ((crf) * 4 + (bit))

/* --- instruction formats -------------------------------------------- */

#define PPC_D(op, rt, ra, d) \
	((uae_u32) (((op) << 26) | (((rt) & 31) << 21) | (((ra) & 31) << 16) | ((d) & 0xffff)))
#define PPC_X(op, rt, ra, rb, xo, rc) \
	((uae_u32) (((op) << 26) | (((rt) & 31) << 21) | (((ra) & 31) << 16) | (((rb) & 31) << 11) | \
		    (((xo) & 1023) << 1) | ((rc) & 1)))
#define PPC_XO(op, rt, ra, rb, oe, xo, rc) \
	((uae_u32) (((op) << 26) | (((rt) & 31) << 21) | (((ra) & 31) << 16) | (((rb) & 31) << 11) | \
		    (((oe) & 1) << 10) | (((xo) & 511) << 1) | ((rc) & 1)))
#define PPC_M(op, rs, ra, sh, mb, me, rc) \
	((uae_u32) (((op) << 26) | (((rs) & 31) << 21) | (((ra) & 31) << 16) | (((sh) & 31) << 11) | \
		    (((mb) & 31) << 6) | (((me) & 31) << 1) | ((rc) & 1)))
#define PPC_I(op, li, aa, lk) \
	((uae_u32) (((op) << 26) | ((li) & 0x03fffffc) | (((aa) & 1) << 1) | ((lk) & 1)))
#define PPC_B(op, bo, bi, bd, aa, lk) \
	((uae_u32) (((op) << 26) | (((bo) & 31) << 21) | (((bi) & 31) << 16) | ((bd) & 0xfffc) | \
		    (((aa) & 1) << 1) | ((lk) & 1)))
#define PPC_XL(op, bt, ba, bb, xo, lk) \
	((uae_u32) (((op) << 26) | (((bt) & 31) << 21) | (((ba) & 31) << 16) | (((bb) & 31) << 11) | \
		    (((xo) & 1023) << 1) | ((lk) & 1)))
/* mtspr/mfspr swap the two 5-bit halves of the SPR number */
#define PPC_SPRF(spr) ((((spr) & 31) << 5) | (((spr) >> 5) & 31))
#define PPC_XFX(op, rt, spr, xo) \
	((uae_u32) (((op) << 26) | (((rt) & 31) << 21) | (PPC_SPRF(spr) << 11) | (((xo) & 1023) << 1)))

/* --- integer arithmetic / logic ---------------------------------------- */

#define PPC_ADDI(rt, ra, si)    emit_long(PPC_D(14, rt, ra, si))      /* ra=0 means li */
#define PPC_ADDIS(rt, ra, si)   emit_long(PPC_D(15, rt, ra, si))      /* ra=0 means lis */
#define PPC_LI(rt, si)          PPC_ADDI(rt, 0, si)
#define PPC_LIS(rt, si)         PPC_ADDIS(rt, 0, si)
#define PPC_ADDIC(rt, ra, si)   emit_long(PPC_D(12, rt, ra, si))
#define PPC_ADDIC_(rt, ra, si)  emit_long(PPC_D(13, rt, ra, si))      /* addic. */
#define PPC_SUBFIC(rt, ra, si)  emit_long(PPC_D(8, rt, ra, si))
#define PPC_MULLI(rt, ra, si)   emit_long(PPC_D(7, rt, ra, si))
#define PPC_ORI(ra, rs, ui)     emit_long(PPC_D(24, rs, ra, ui))
#define PPC_ORIS(ra, rs, ui)    emit_long(PPC_D(25, rs, ra, ui))
#define PPC_XORI(ra, rs, ui)    emit_long(PPC_D(26, rs, ra, ui))
#define PPC_XORIS(ra, rs, ui)   emit_long(PPC_D(27, rs, ra, ui))
#define PPC_ANDI_(ra, rs, ui)   emit_long(PPC_D(28, rs, ra, ui))      /* andi. (sets CR0) */
#define PPC_ANDIS_(ra, rs, ui)  emit_long(PPC_D(29, rs, ra, ui))
#define PPC_NOP()               PPC_ORI(0, 0, 0)

#define PPC_ADD(rt, ra, rb)     emit_long(PPC_XO(31, rt, ra, rb, 0, 266, 0))
#define PPC_ADD_(rt, ra, rb)    emit_long(PPC_XO(31, rt, ra, rb, 0, 266, 1))
#define PPC_ADDC(rt, ra, rb)    emit_long(PPC_XO(31, rt, ra, rb, 0, 10, 0))
#define PPC_ADDE(rt, ra, rb)    emit_long(PPC_XO(31, rt, ra, rb, 0, 138, 0))
#define PPC_ADDZE(rt, ra)       emit_long(PPC_XO(31, rt, ra, 0, 0, 202, 0))
#define PPC_ADDO_(rt, ra, rb)   emit_long(PPC_XO(31, rt, ra, rb, 1, 266, 1))   /* addo. */
#define PPC_ADDCO_(rt, ra, rb)  emit_long(PPC_XO(31, rt, ra, rb, 1, 10, 1))    /* addco. */
#define PPC_SUBF(rt, ra, rb)    emit_long(PPC_XO(31, rt, ra, rb, 0, 40, 0))     /* rt = rb - ra */
#define PPC_SUBF_(rt, ra, rb)   emit_long(PPC_XO(31, rt, ra, rb, 0, 40, 1))
#define PPC_SUBFC(rt, ra, rb)   emit_long(PPC_XO(31, rt, ra, rb, 0, 8, 0))
#define PPC_SUBFE(rt, ra, rb)   emit_long(PPC_XO(31, rt, ra, rb, 0, 136, 0))
#define PPC_ADDEO(rt, ra, rb)   emit_long(PPC_XO(31, rt, ra, rb, 1, 138, 0))    /* addeo */
#define PPC_SUBFEO(rt, ra, rb)  emit_long(PPC_XO(31, rt, ra, rb, 1, 136, 0))    /* subfeo: rt = rb - ra - 1 + CA */
#define PPC_SUBFCO_(rt, ra, rb) emit_long(PPC_XO(31, rt, ra, rb, 1, 8, 1))     /* subfco. */
#define PPC_NEG(rt, ra)         emit_long(PPC_XO(31, rt, ra, 0, 0, 104, 0))
#define PPC_MULLW(rt, ra, rb)   emit_long(PPC_XO(31, rt, ra, rb, 0, 235, 0))
#define PPC_MULHW(rt, ra, rb)   emit_long(PPC_XO(31, rt, ra, rb, 0, 75, 0))
#define PPC_MULHWU(rt, ra, rb)  emit_long(PPC_XO(31, rt, ra, rb, 0, 11, 0))
#define PPC_DIVW(rt, ra, rb)    emit_long(PPC_XO(31, rt, ra, rb, 0, 491, 0))
#define PPC_DIVWU(rt, ra, rb)   emit_long(PPC_XO(31, rt, ra, rb, 0, 459, 0))

#define PPC_AND(ra, rs, rb)     emit_long(PPC_X(31, rs, ra, rb, 28, 0))
#define PPC_AND_(ra, rs, rb)    emit_long(PPC_X(31, rs, ra, rb, 28, 1))
#define PPC_ANDC(ra, rs, rb)    emit_long(PPC_X(31, rs, ra, rb, 60, 0))
#define PPC_OR(ra, rs, rb)      emit_long(PPC_X(31, rs, ra, rb, 444, 0))
#define PPC_OR_(ra, rs, rb)     emit_long(PPC_X(31, rs, ra, rb, 444, 1))
#define PPC_MR(ra, rs)          PPC_OR(ra, rs, rs)
#define PPC_XOR(ra, rs, rb)     emit_long(PPC_X(31, rs, ra, rb, 316, 0))
#define PPC_XOR_(ra, rs, rb)    emit_long(PPC_X(31, rs, ra, rb, 316, 1))
#define PPC_NOR(ra, rs, rb)     emit_long(PPC_X(31, rs, ra, rb, 124, 0))
#define PPC_NOT(ra, rs)         PPC_NOR(ra, rs, rs)
#define PPC_SLW(ra, rs, rb)     emit_long(PPC_X(31, rs, ra, rb, 24, 0))
#define PPC_SRW(ra, rs, rb)     emit_long(PPC_X(31, rs, ra, rb, 536, 0))
#define PPC_SRAW(ra, rs, rb)    emit_long(PPC_X(31, rs, ra, rb, 792, 0))
#define PPC_SRAWI(ra, rs, sh)   emit_long(PPC_X(31, rs, ra, sh, 824, 0))
#define PPC_EXTSB(ra, rs)       emit_long(PPC_X(31, rs, ra, 0, 954, 0))
#define PPC_EXTSB_(ra, rs)      emit_long(PPC_X(31, rs, ra, 0, 954, 1))
#define PPC_EXTSH(ra, rs)       emit_long(PPC_X(31, rs, ra, 0, 922, 0))
#define PPC_EXTSH_(ra, rs)      emit_long(PPC_X(31, rs, ra, 0, 922, 1))
#define PPC_CNTLZW(ra, rs)      emit_long(PPC_X(31, rs, ra, 0, 26, 0))

/* rotates: rlwinm ra,rs,sh,mb,me */
#define PPC_RLWINM(ra, rs, sh, mb, me)   emit_long(PPC_M(21, rs, ra, sh, mb, me, 0))
#define PPC_RLWINM_(ra, rs, sh, mb, me)  emit_long(PPC_M(21, rs, ra, sh, mb, me, 1))
#define PPC_RLWIMI(ra, rs, sh, mb, me)   emit_long(PPC_M(20, rs, ra, sh, mb, me, 0))
#define PPC_RLWNM(ra, rs, rb, mb, me)    emit_long(PPC_M(23, rs, ra, rb, mb, me, 0))
#define PPC_SLWI(ra, rs, n)              PPC_RLWINM(ra, rs, n, 0, 31 - (n))
#define PPC_SRWI(ra, rs, n)              PPC_RLWINM(ra, rs, 32 - (n), n, 31)
#define PPC_CLRLWI(ra, rs, n)            PPC_RLWINM(ra, rs, 0, n, 31)

/* compares (crf 0..7) */
#define PPC_CMPW(crf, ra, rb)   emit_long(PPC_X(31, (crf) << 2, ra, rb, 0, 0))
#define PPC_CMPLW(crf, ra, rb)  emit_long(PPC_X(31, (crf) << 2, ra, rb, 32, 0))
#define PPC_CMPWI(crf, ra, si)  emit_long(PPC_D(11, (crf) << 2, ra, si))
#define PPC_CMPLWI(crf, ra, ui) emit_long(PPC_D(10, (crf) << 2, ra, ui))

/* --- loads / stores ------------------------------------------------- */

#define PPC_LWZ(rt, d, ra)      emit_long(PPC_D(32, rt, ra, d))
#define PPC_LWZU(rt, d, ra)     emit_long(PPC_D(33, rt, ra, d))
#define PPC_LBZ(rt, d, ra)      emit_long(PPC_D(34, rt, ra, d))
#define PPC_LHZ(rt, d, ra)      emit_long(PPC_D(40, rt, ra, d))
#define PPC_LHA(rt, d, ra)      emit_long(PPC_D(42, rt, ra, d))
#define PPC_STW(rs, d, ra)      emit_long(PPC_D(36, rs, ra, d))
#define PPC_STWU(rs, d, ra)     emit_long(PPC_D(37, rs, ra, d))
#define PPC_STB(rs, d, ra)      emit_long(PPC_D(38, rs, ra, d))
#define PPC_STH(rs, d, ra)      emit_long(PPC_D(44, rs, ra, d))
#define PPC_LWZX(rt, ra, rb)    emit_long(PPC_X(31, rt, ra, rb, 23, 0))
#define PPC_LBZX(rt, ra, rb)    emit_long(PPC_X(31, rt, ra, rb, 87, 0))
#define PPC_LHZX(rt, ra, rb)    emit_long(PPC_X(31, rt, ra, rb, 279, 0))
#define PPC_LHAX(rt, ra, rb)    emit_long(PPC_X(31, rt, ra, rb, 343, 0))
#define PPC_STWX(rs, ra, rb)    emit_long(PPC_X(31, rs, ra, rb, 151, 0))
#define PPC_STBX(rs, ra, rb)    emit_long(PPC_X(31, rs, ra, rb, 215, 0))
#define PPC_STHX(rs, ra, rb)    emit_long(PPC_X(31, rs, ra, rb, 407, 0))
#define PPC_LMW(rt, d, ra)      emit_long(PPC_D(46, rt, ra, d))
#define PPC_STMW(rs, d, ra)     emit_long(PPC_D(47, rs, ra, d))

/* --- branches ------------------------------------------------------- */

/* displacement in bytes, relative to the branch instruction */
#define PPC_BR(disp)            emit_long(PPC_I(18, disp, 0, 0))
#define PPC_BL(disp)            emit_long(PPC_I(18, disp, 0, 1))
#define PPC_BC(bo, bi, disp)    emit_long(PPC_B(16, bo, bi, disp, 0, 0))
#define PPC_BEQ(disp)           PPC_BC(PPC_BO_TRUE,  PPC_CR0_EQ, disp)
#define PPC_BNE(disp)           PPC_BC(PPC_BO_FALSE, PPC_CR0_EQ, disp)
#define PPC_BLT(disp)           PPC_BC(PPC_BO_TRUE,  PPC_CR0_LT, disp)
#define PPC_BGE(disp)           PPC_BC(PPC_BO_FALSE, PPC_CR0_LT, disp)
#define PPC_BGT(disp)           PPC_BC(PPC_BO_TRUE,  PPC_CR0_GT, disp)
#define PPC_BLE(disp)           PPC_BC(PPC_BO_FALSE, PPC_CR0_GT, disp)
#define PPC_BLR()               emit_long(PPC_XL(19, PPC_BO_ALWAYS, 0, 0, 16, 0))
#define PPC_BCTR()              emit_long(PPC_XL(19, PPC_BO_ALWAYS, 0, 0, 528, 0))
#define PPC_BCTRL()             emit_long(PPC_XL(19, PPC_BO_ALWAYS, 0, 0, 528, 1))

/* --- special registers, CR, cache control ----------------------------- */

#define PPC_MFSPR(rt, spr)      emit_long(PPC_XFX(31, rt, spr, 339))
#define PPC_MTSPR(spr, rs)      emit_long(PPC_XFX(31, rs, spr, 467))
#define PPC_MFLR(rt)            PPC_MFSPR(rt, PPC_SPR_LR)
#define PPC_MTLR(rs)            PPC_MTSPR(PPC_SPR_LR, rs)
#define PPC_MFCTR(rt)           PPC_MFSPR(rt, PPC_SPR_CTR)
#define PPC_MTCTR(rs)           PPC_MTSPR(PPC_SPR_CTR, rs)
#define PPC_MFXER(rt)           PPC_MFSPR(rt, PPC_SPR_XER)
#define PPC_MTXER(rs)           PPC_MTSPR(PPC_SPR_XER, rs)
#define PPC_MFCR(rt)            emit_long(PPC_X(31, rt, 0, 0, 19, 0))
#define PPC_MTCRF(fxm, rs)      emit_long((uae_u32) ((31 << 26) | (((rs) & 31) << 21) | (((fxm) & 255) << 12) | (144 << 1)))
/* condition register logic: bt = ba op bb (CR bit numbers 0..31) */
#define PPC_CRAND(bt, ba, bb)   emit_long(PPC_XL(19, bt, ba, bb, 257, 0))
#define PPC_CRANDC(bt, ba, bb)  emit_long(PPC_XL(19, bt, ba, bb, 129, 0))
#define PPC_CROR(bt, ba, bb)    emit_long(PPC_XL(19, bt, ba, bb, 449, 0))
#define PPC_CRORC(bt, ba, bb)   emit_long(PPC_XL(19, bt, ba, bb, 417, 0))
#define PPC_CRXOR(bt, ba, bb)   emit_long(PPC_XL(19, bt, ba, bb, 193, 0))
#define PPC_CRNOR(bt, ba, bb)   emit_long(PPC_XL(19, bt, ba, bb, 33, 0))
#define PPC_CREQV(bt, ba, bb)   emit_long(PPC_XL(19, bt, ba, bb, 289, 0))
#define PPC_CRNOT(bt, ba)       PPC_CRNOR(bt, ba, ba)
#define PPC_CRCLR(bt)           PPC_CRXOR(bt, bt, bt)
#define PPC_CRSET(bt)           PPC_CREQV(bt, bt, bt)
#define PPC_SYNC()              emit_long(PPC_X(31, 0, 0, 0, 598, 0))
#define PPC_ISYNC()             emit_long(PPC_XL(19, 0, 0, 0, 150, 0))
#define PPC_DCBST(ra, rb)       emit_long(PPC_X(31, 0, ra, rb, 54, 0))
#define PPC_ICBI(ra, rb)        emit_long(PPC_X(31, 0, ra, rb, 982, 0))

/* --- helpers ---------------------------------------------------------- */

/* load a 32-bit constant in one or two instructions */
#define PPC_LI32(rt, v) do { \
	uae_u32 _v = (uae_u32) (v); \
	if ((uae_s32) _v >= -32768 && (uae_s32) _v <= 32767) { \
		PPC_LI(rt, _v & 0xffff); \
	} else { \
		PPC_LIS(rt, (_v >> 16) & 0xffff); \
		if (_v & 0xffff) \
			PPC_ORI(rt, rt, _v & 0xffff); \
	} \
} while (0)

#endif /* JIT_PPC_CODEGEN_PPC_H */
