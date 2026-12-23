/*
 *  compiler/compemu_midfunc_ppc2.cpp - mid-level functions for the
 *  generated handlers (jit/arm/compemu_arm.cpp), 32-bit PowerPC.
 *
 *  Same names and semantics as jit/arm/compemu_midfunc_arm2.cpp, which
 *  documents the 68k flag rules per instruction. jit/ppc/gen-tables.py
 *  keeps a handler only when every function it calls is defined here
 *  (without jit_abort), so this file grows in frequency order.
 *
 *  Flags (see codegen_ppc.cpp): N/Z in cr0 from a record form, V/C in
 *  cr1 from XER after an o-form carrying op. Byte and word arithmetic
 *  runs on operands shifted to the top of the register, so the host
 *  flags are the 68k ones. Subtract leaves C inverted (CA = no borrow),
 *  tracked with flags_carry_inverted as on ARM.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  Note:
 *  	File is included by compemu_support.cpp
 */

#define INIT_REG_l(d) 						\
	int targetIsReg = (d < 16); 		\
	d = rmw(d);

/* r's low byte/word into d, rest of d kept */
#define MERGE_b(d, r) PPC_RLWIMI(d, r, 0, 24, 31)
#define MERGE_w(d, r) PPC_RLWIMI(d, r, 0, 16, 31)

/* V and C from XER after an o-form carrying op; X = C when needed.
   X is read back from the CR: allocating FLAGX may emit spill code. */
STATIC_INLINE void flags_arith(bool inverted)
{
	flags_vc_from_xer();
	flags_carry_inverted = inverted;
	if (needed_flags & FLAG_X) {
		int x = writereg(FLAGX);
		PPC_MFCR(x);
		PPC_RLWINM(x, x, 7, 31, 31);	/* C (bit 25) -> bit 0 */
		if (inverted)
			PPC_XORI(x, x, 1);
		unlock2(x);
	}
}

/* N/Z already in cr0, V = C = 0 */
STATIC_INLINE void flags_logic(void)
{
	flags_vc_clear();
	flags_carry_inverted = false;
}

/* flags of a value known at compile time */
STATIC_INLINE void flags_const(uae_s32 v)
{
	if (v < 0)
		PPC_CRSET(PPC_FLAG_N);
	else
		PPC_CRCLR(PPC_FLAG_N);
	if (v == 0)
		PPC_CRSET(PPC_FLAG_Z);
	else
		PPC_CRCLR(PPC_FLAG_Z);
	flags_logic();
}

/* r = sign-extended immediate */
STATIC_INLINE void load_s32(int r, uae_s32 v)
{
	LOAD_U32(r, (uae_u32) v);
}

/*
 * ADD, SUB
 */
MIDFUNC(3,jnf_ADD_im8,(W4 d, RR4 s, IM8 v))
{
	int s_is_d = (s == d);
	if (s_is_d) {
		s = d = rmw(d);
	} else {
		s = readreg(s);
		d = writereg(d);
	}
	PPC_ADDI(d, s, v & 0xff);
	EXIT_REGS(d, s);
}
MENDFUNC(3,jnf_ADD_im8,(W4 d, RR4 s, IM8 v))

/* d (low byte/word) op= s without flags: full-width op, then merge */
#define JNF_ARITH_BW(name, size, emit_rr, emit_ri)                       \
MIDFUNC(2,jnf_##name##_##size##_imm,(RW4 d, IM32 v))                    \
{                                                                       \
	INIT_REG_##size(d);                                                 \
	if (targetIsReg) {                                                  \
		emit_ri(REG_WORK2, d, v);                                       \
		MERGE_##size(d, REG_WORK2);                                     \
	} else {                                                            \
		emit_ri(d, d, v);                                               \
	}                                                                   \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(2,jnf_##name##_##size##_imm,(RW4 d, IM32 v))                   \
MIDFUNC(2,jnf_##name##_##size,(RW4 d, RR4 s))                           \
{                                                                       \
	if (isconst(s)) {                                                   \
		COMPCALL(jnf_##name##_##size##_imm)(d, live.state[s].val);      \
		return;                                                         \
	}                                                                   \
	INIT_REGS_##size(d, s);                                             \
	if (targetIsReg) {                                                  \
		emit_rr(REG_WORK2, d, s);                                       \
		MERGE_##size(d, REG_WORK2);                                     \
	} else {                                                            \
		emit_rr(d, d, s);                                               \
	}                                                                   \
	EXIT_REGS(d, s);                                                    \
}                                                                       \
MENDFUNC(2,jnf_##name##_##size,(RW4 d, RR4 s))

/* low 8/16 bits of an add/sub only depend on the immediate's low bits,
   so a sign-extended 16-bit addi is exact */
#define E_ADD_rr(t, a, b)  PPC_ADD(t, a, b)
#define E_ADD_ri(t, a, v)  PPC_ADDI(t, a, (uae_s16) (v))
#define E_SUB_rr(t, a, b)  PPC_SUBF(t, b, a)
#define E_SUB_ri(t, a, v)  PPC_ADDI(t, a, (uae_s16) -(v))
#define E_AND_rr(t, a, b)  PPC_AND(t, a, b)
#define E_AND_ri(t, a, v)  do { PPC_LI(REG_WORK1, (uae_s16) (v)); PPC_AND(t, a, REG_WORK1); } while (0)
#define E_OR_rr(t, a, b)   PPC_OR(t, a, b)
#define E_OR_ri(t, a, v)   PPC_ORI(t, a, (v) & 0xffff)
#define E_EOR_rr(t, a, b)  PPC_XOR(t, a, b)
#define E_EOR_ri(t, a, v)  PPC_XORI(t, a, (v) & 0xffff)

JNF_ARITH_BW(ADD, b, E_ADD_rr, E_ADD_ri)
JNF_ARITH_BW(ADD, w, E_ADD_rr, E_ADD_ri)
JNF_ARITH_BW(SUB, b, E_SUB_rr, E_SUB_ri)
JNF_ARITH_BW(SUB, w, E_SUB_rr, E_SUB_ri)
JNF_ARITH_BW(AND, b, E_AND_rr, E_AND_ri)
JNF_ARITH_BW(AND, w, E_AND_rr, E_AND_ri)
JNF_ARITH_BW(OR, b, E_OR_rr, E_OR_ri)
JNF_ARITH_BW(OR, w, E_OR_rr, E_OR_ri)
JNF_ARITH_BW(EOR, b, E_EOR_rr, E_EOR_ri)
JNF_ARITH_BW(EOR, w, E_EOR_rr, E_EOR_ri)

MIDFUNC(2,jnf_ADD_l_imm,(RW4 d, IM32 v))
{
	if (isconst(d)) {
		live.state[d].val = live.state[d].val + v;
		return;
	}
	d = rmw(d);
	add_imm(d, d, v);
	unlock2(d);
}
MENDFUNC(2,jnf_ADD_l_imm,(RW4 d, IM32 v))

MIDFUNC(2,jnf_ADD_l,(RW4 d, RR4 s))
{
	if (isconst(s)) {
		COMPCALL(jnf_ADD_l_imm)(d, live.state[s].val);
		return;
	}
	INIT_REGS_l(d, s);
	PPC_ADD(d, d, s);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jnf_ADD_l,(RW4 d, RR4 s))

MIDFUNC(2,jnf_SUB_l_imm,(RW4 d, IM32 v))
{
	if (isconst(d)) {
		live.state[d].val = live.state[d].val - v;
		return;
	}
	d = rmw(d);
	add_imm(d, d, (uae_u32) -(uae_s32) v);
	unlock2(d);
}
MENDFUNC(2,jnf_SUB_l_imm,(RW4 d, IM32 v))

MIDFUNC(2,jnf_SUB_l,(RW4 d, RR4 s))
{
	if (isconst(s)) {
		COMPCALL(jnf_SUB_l_imm)(d, live.state[s].val);
		return;
	}
	INIT_REGS_l(d, s);
	PPC_SUBF(d, s, d);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jnf_SUB_l,(RW4 d, RR4 s))

/* d op= s with flags, byte/word: operands at the top of WORK1/WORK2 */
#define JFF_ARITH_BW(name, size, sh, carryop, inv)                       \
MIDFUNC(2,jff_##name##_##size##_imm,(RW4 d, IM32 v))                    \
{                                                                       \
	INIT_REG_##size(d);                                                 \
	PPC_LIS(REG_WORK2, (uae_s16) (((v) << ((sh) - 16)) & 0xffff));      \
	PPC_SLWI(REG_WORK1, d, sh);                                         \
	carryop;                                                            \
	if (targetIsReg)                                                    \
		PPC_RLWIMI(d, REG_WORK1, 32 - (sh), (sh), 31);                  \
	else                                                                \
		PPC_SRWI(d, REG_WORK1, sh);                                     \
	flags_arith(inv);                                                   \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(2,jff_##name##_##size##_imm,(RW4 d, IM32 v))                   \
MIDFUNC(2,jff_##name##_##size,(RW4 d, RR4 s))                           \
{                                                                       \
	if (isconst(s)) {                                                   \
		COMPCALL(jff_##name##_##size##_imm)(d, live.state[s].val);      \
		return;                                                         \
	}                                                                   \
	INIT_REGS_##size(d, s);                                             \
	PPC_SLWI(REG_WORK2, s, sh);                                         \
	PPC_SLWI(REG_WORK1, d, sh);                                         \
	carryop;                                                            \
	if (targetIsReg)                                                    \
		PPC_RLWIMI(d, REG_WORK1, 32 - (sh), (sh), 31);                  \
	else                                                                \
		PPC_SRWI(d, REG_WORK1, sh);                                     \
	flags_arith(inv);                                                   \
	EXIT_REGS(d, s);                                                    \
}                                                                       \
MENDFUNC(2,jff_##name##_##size,(RW4 d, RR4 s))

#define C_ADD PPC_ADDCO_(REG_WORK1, REG_WORK1, REG_WORK2)
#define C_SUB PPC_SUBFCO_(REG_WORK1, REG_WORK2, REG_WORK1)

JFF_ARITH_BW(ADD, b, 24, C_ADD, false)
JFF_ARITH_BW(ADD, w, 16, C_ADD, false)
JFF_ARITH_BW(SUB, b, 24, C_SUB, true)
JFF_ARITH_BW(SUB, w, 16, C_SUB, true)

MIDFUNC(2,jff_ADD_l_imm,(RW4 d, IM32 v))
{
	d = rmw(d);
	LOAD_U32(REG_WORK2, v);
	PPC_ADDCO_(d, d, REG_WORK2);
	flags_arith(false);
	unlock2(d);
}
MENDFUNC(2,jff_ADD_l_imm,(RW4 d, IM32 v))

MIDFUNC(2,jff_ADD_l,(RW4 d, RR4 s))
{
	if (isconst(s)) {
		COMPCALL(jff_ADD_l_imm)(d, live.state[s].val);
		return;
	}
	INIT_REGS_l(d, s);
	PPC_ADDCO_(d, d, s);
	flags_arith(false);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_ADD_l,(RW4 d, RR4 s))

MIDFUNC(2,jff_SUB_l_imm,(RW4 d, IM32 v))
{
	d = rmw(d);
	LOAD_U32(REG_WORK2, v);
	PPC_SUBFCO_(d, REG_WORK2, d);
	flags_arith(true);
	unlock2(d);
}
MENDFUNC(2,jff_SUB_l_imm,(RW4 d, IM32 v))

MIDFUNC(2,jff_SUB_l,(RW4 d, RR4 s))
{
	if (isconst(s)) {
		COMPCALL(jff_SUB_l_imm)(d, live.state[s].val);
		return;
	}
	INIT_REGS_l(d, s);
	PPC_SUBFCO_(d, s, d);
	flags_arith(true);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_SUB_l,(RW4 d, RR4 s))

/*
 * ADDA, SUBA (no flags, word source sign-extended)
 */
MIDFUNC(2,jnf_ADDA_w_imm,(RW4 d, IM16 v))
{
	if (isconst(d)) {
		live.state[d].val = live.state[d].val + (uae_s32) (uae_s16) v;
		return;
	}
	d = rmw(d);
	PPC_ADDI(d, d, (uae_s16) v);
	unlock2(d);
}
MENDFUNC(2,jnf_ADDA_w_imm,(RW4 d, IM16 v))

MIDFUNC(2,jnf_ADDA_w,(RW4 d, RR2 s))
{
	if (isconst(s)) {
		COMPCALL(jnf_ADDA_w_imm)(d, live.state[s].val & 0xffff);
		return;
	}
	INIT_REGS_w(d, s);
	PPC_EXTSH(REG_WORK1, s);
	PPC_ADD(d, d, REG_WORK1);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jnf_ADDA_w,(RW4 d, RR2 s))

MIDFUNC(2,jnf_ADDA_l_imm,(RW4 d, IM32 v))
{
	if (isconst(d)) {
		set_const(d, live.state[d].val + v);
		return;
	}
	d = rmw(d);
	add_imm(d, d, v);
	unlock2(d);
}
MENDFUNC(2,jnf_ADDA_l_imm,(RW4 d, IM32 v))

MIDFUNC(2,jnf_ADDA_l,(RW4 d, RR4 s))
{
	if (isconst(s)) {
		COMPCALL(jnf_ADDA_l_imm)(d, live.state[s].val);
		return;
	}
	INIT_REGS_l(d, s);
	PPC_ADD(d, d, s);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jnf_ADDA_l,(RW4 d, RR4 s))

MIDFUNC(2,jnf_SUBA_w_imm,(RW4 d, IM16 v))
{
	if (isconst(d)) {
		live.state[d].val = live.state[d].val - (uae_s32) (uae_s16) v;
		return;
	}
	d = rmw(d);
	add_imm(d, d, (uae_u32) -(uae_s32) (uae_s16) v);
	unlock2(d);
}
MENDFUNC(2,jnf_SUBA_w_imm,(RW4 d, IM16 v))

MIDFUNC(2,jnf_SUBA_w,(RW4 d, RR2 s))
{
	if (isconst(s)) {
		COMPCALL(jnf_SUBA_w_imm)(d, live.state[s].val & 0xffff);
		return;
	}
	INIT_REGS_w(d, s);
	PPC_EXTSH(REG_WORK1, s);
	PPC_SUBF(d, REG_WORK1, d);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jnf_SUBA_w,(RW4 d, RR2 s))

MIDFUNC(2,jnf_SUBA_l_imm,(RW4 d, IM32 v))
{
	if (isconst(d)) {
		set_const(d, live.state[d].val - v);
		return;
	}
	d = rmw(d);
	add_imm(d, d, (uae_u32) -(uae_s32) v);
	unlock2(d);
}
MENDFUNC(2,jnf_SUBA_l_imm,(RW4 d, IM32 v))

MIDFUNC(2,jnf_SUBA_l,(RW4 d, RR4 s))
{
	if (isconst(s)) {
		COMPCALL(jnf_SUBA_l_imm)(d, live.state[s].val);
		return;
	}
	INIT_REGS_l(d, s);
	PPC_SUBF(d, s, d);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jnf_SUBA_l,(RW4 d, RR4 s))

/*
 * AND, OR, EOR
 */
#define JNF_LOGIC_L(name, op, opi, opis)                                 \
MIDFUNC(2,jnf_##name##_l_imm,(RW4 d, IM32 v))                           \
{                                                                       \
	d = rmw(d);                                                         \
	LOAD_U32(REG_WORK1, v);                                             \
	op(d, d, REG_WORK1);                                                \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(2,jnf_##name##_l_imm,(RW4 d, IM32 v))                          \
MIDFUNC(2,jnf_##name##_l,(RW4 d, RR4 s))                                \
{                                                                       \
	if (isconst(s)) {                                                   \
		COMPCALL(jnf_##name##_l_imm)(d, live.state[s].val);             \
		return;                                                         \
	}                                                                   \
	INIT_REGS_l(d, s);                                                  \
	op(d, d, s);                                                        \
	EXIT_REGS(d, s);                                                    \
}                                                                       \
MENDFUNC(2,jnf_##name##_l,(RW4 d, RR4 s))

JNF_LOGIC_L(AND, PPC_AND, , )
JNF_LOGIC_L(OR, PPC_OR, , )
JNF_LOGIC_L(EOR, PPC_XOR, , )

/* byte/word with flags: full-width op into WORK1, flags from the
   sign-extended low part, merge */
#define JFF_LOGIC_BW(name, size, ext, op)                                \
MIDFUNC(2,jff_##name##_##size##_imm,(RW4 d, IM32 v))                    \
{                                                                       \
	INIT_REG_##size(d);                                                 \
	PPC_LI(REG_WORK2, (uae_s16) (v));                                   \
	op(REG_WORK1, d, REG_WORK2);                                        \
	ext(REG_WORK2, REG_WORK1);                                          \
	if (targetIsReg)                                                    \
		MERGE_##size(d, REG_WORK1);                                     \
	else                                                                \
		PPC_MR(d, REG_WORK1);                                           \
	flags_logic();                                                      \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(2,jff_##name##_##size##_imm,(RW4 d, IM32 v))                   \
MIDFUNC(2,jff_##name##_##size,(RW4 d, RR4 s))                           \
{                                                                       \
	if (isconst(s)) {                                                   \
		COMPCALL(jff_##name##_##size##_imm)(d, live.state[s].val);      \
		return;                                                         \
	}                                                                   \
	INIT_REGS_##size(d, s);                                             \
	op(REG_WORK1, d, s);                                                \
	ext(REG_WORK2, REG_WORK1);                                          \
	if (targetIsReg)                                                    \
		MERGE_##size(d, REG_WORK1);                                     \
	else                                                                \
		PPC_MR(d, REG_WORK1);                                           \
	flags_logic();                                                      \
	EXIT_REGS(d, s);                                                    \
}                                                                       \
MENDFUNC(2,jff_##name##_##size,(RW4 d, RR4 s))

JFF_LOGIC_BW(AND, b, PPC_EXTSB_, PPC_AND)
JFF_LOGIC_BW(AND, w, PPC_EXTSH_, PPC_AND)
JFF_LOGIC_BW(OR, b, PPC_EXTSB_, PPC_OR)
JFF_LOGIC_BW(OR, w, PPC_EXTSH_, PPC_OR)
JFF_LOGIC_BW(EOR, b, PPC_EXTSB_, PPC_XOR)
JFF_LOGIC_BW(EOR, w, PPC_EXTSH_, PPC_XOR)

#define JFF_LOGIC_L(name, op_)                                           \
MIDFUNC(2,jff_##name##_l_imm,(RW4 d, IM32 v))                           \
{                                                                       \
	d = rmw(d);                                                         \
	LOAD_U32(REG_WORK1, v);                                             \
	op_(d, d, REG_WORK1);                                               \
	flags_logic();                                                      \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(2,jff_##name##_l_imm,(RW4 d, IM32 v))                          \
MIDFUNC(2,jff_##name##_l,(RW4 d, RR4 s))                                \
{                                                                       \
	if (isconst(s)) {                                                   \
		COMPCALL(jff_##name##_l_imm)(d, live.state[s].val);             \
		return;                                                         \
	}                                                                   \
	INIT_REGS_l(d, s);                                                  \
	op_(d, d, s);                                                       \
	flags_logic();                                                      \
	EXIT_REGS(d, s);                                                    \
}                                                                       \
MENDFUNC(2,jff_##name##_l,(RW4 d, RR4 s))

JFF_LOGIC_L(AND, PPC_AND_)
JFF_LOGIC_L(OR, PPC_OR_)
JFF_LOGIC_L(EOR, PPC_XOR_)

/*
 * CMP, CMPA (flags only, X not affected)
 */
MIDFUNC(2,jff_CMP_b_imm,(RR1 d, IM8 v))
{
	d = readreg(d);
	PPC_LIS(REG_WORK2, (uae_s16) ((v & 0xff) << 8));
	PPC_SLWI(REG_WORK1, d, 24);
	PPC_SUBFCO_(REG_WORK1, REG_WORK2, REG_WORK1);
	flags_vc_from_xer();
	flags_carry_inverted = true;
	unlock2(d);
}
MENDFUNC(2,jff_CMP_b_imm,(RR1 d, IM8 v))

MIDFUNC(2,jff_CMP_b,(RR1 d, RR1 s))
{
	if (isconst(s)) {
		COMPCALL(jff_CMP_b_imm)(d, live.state[s].val);
		return;
	}
	INIT_RREGS_b(d, s);
	PPC_SLWI(REG_WORK2, s, 24);
	PPC_SLWI(REG_WORK1, d, 24);
	PPC_SUBFCO_(REG_WORK1, REG_WORK2, REG_WORK1);
	flags_vc_from_xer();
	flags_carry_inverted = true;
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_CMP_b,(RR1 d, RR1 s))

MIDFUNC(2,jff_CMP_w_imm,(RR2 d, IM16 v))
{
	d = readreg(d);
	PPC_LIS(REG_WORK2, (uae_s16) (v & 0xffff));
	PPC_SLWI(REG_WORK1, d, 16);
	PPC_SUBFCO_(REG_WORK1, REG_WORK2, REG_WORK1);
	flags_vc_from_xer();
	flags_carry_inverted = true;
	unlock2(d);
}
MENDFUNC(2,jff_CMP_w_imm,(RR2 d, IM16 v))

MIDFUNC(2,jff_CMP_w,(RR2 d, RR2 s))
{
	if (isconst(s)) {
		COMPCALL(jff_CMP_w_imm)(d, live.state[s].val);
		return;
	}
	INIT_RREGS_w(d, s);
	PPC_SLWI(REG_WORK2, s, 16);
	PPC_SLWI(REG_WORK1, d, 16);
	PPC_SUBFCO_(REG_WORK1, REG_WORK2, REG_WORK1);
	flags_vc_from_xer();
	flags_carry_inverted = true;
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_CMP_w,(RR2 d, RR2 s))

MIDFUNC(2,jff_CMP_l_imm,(RR4 d, IM32 v))
{
	d = readreg(d);
	LOAD_U32(REG_WORK2, v);
	PPC_SUBFCO_(REG_WORK1, REG_WORK2, d);
	flags_vc_from_xer();
	flags_carry_inverted = true;
	unlock2(d);
}
MENDFUNC(2,jff_CMP_l_imm,(RR4 d, IM32 v))

MIDFUNC(2,jff_CMP_l,(RR4 d, RR4 s))
{
	if (isconst(s)) {
		COMPCALL(jff_CMP_l_imm)(d, live.state[s].val);
		return;
	}
	INIT_RREGS_l(d, s);
	PPC_SUBFCO_(REG_WORK1, s, d);
	flags_vc_from_xer();
	flags_carry_inverted = true;
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_CMP_l,(RR4 d, RR4 s))

MIDFUNC(2,jff_CMPA_w_imm,(RR2 d, IM16 v))
{
	COMPCALL(jff_CMP_l_imm)(d, (uae_u32) (uae_s32) (uae_s16) v);
}
MENDFUNC(2,jff_CMPA_w_imm,(RR2 d, IM16 v))

MIDFUNC(2,jff_CMPA_w,(RR2 d, RR2 s))
{
	if (isconst(s)) {
		COMPCALL(jff_CMPA_w_imm)(d, live.state[s].val);
		return;
	}
	INIT_RREGS_w(d, s);
	PPC_EXTSH(REG_WORK2, s);
	PPC_SUBFCO_(REG_WORK1, REG_WORK2, d);
	flags_vc_from_xer();
	flags_carry_inverted = true;
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_CMPA_w,(RR2 d, RR2 s))

MIDFUNC(2,jff_CMPA_l_imm,(RR4 d, IM32 v))
{
	COMPCALL(jff_CMP_l_imm)(d, v);
}
MENDFUNC(2,jff_CMPA_l_imm,(RR4 d, IM32 v))

MIDFUNC(2,jff_CMPA_l,(RR4 d, RR4 s))
{
	COMPCALL(jff_CMP_l)(d, s);
}
MENDFUNC(2,jff_CMPA_l,(RR4 d, RR4 s))

/*
 * TST
 */
MIDFUNC(1,jff_TST_b_imm,(IM8 v))
{
	flags_const((uae_s8) v);
}
MENDFUNC(1,jff_TST_b_imm,(IM8 v))

MIDFUNC(1,jff_TST_w_imm,(IM16 v))
{
	flags_const((uae_s16) v);
}
MENDFUNC(1,jff_TST_w_imm,(IM16 v))

MIDFUNC(1,jff_TST_l_imm,(IM32 v))
{
	flags_const((uae_s32) v);
}
MENDFUNC(1,jff_TST_l_imm,(IM32 v))

MIDFUNC(1,jff_TST_b,(RR1 s))
{
	if (isconst(s)) {
		COMPCALL(jff_TST_b_imm)(live.state[s].val);
		return;
	}
	s = readreg(s);
	PPC_EXTSB_(REG_WORK1, s);
	flags_logic();
	unlock2(s);
}
MENDFUNC(1,jff_TST_b,(RR1 s))

MIDFUNC(1,jff_TST_w,(RR2 s))
{
	if (isconst(s)) {
		COMPCALL(jff_TST_w_imm)(live.state[s].val);
		return;
	}
	s = readreg(s);
	PPC_EXTSH_(REG_WORK1, s);
	flags_logic();
	unlock2(s);
}
MENDFUNC(1,jff_TST_w,(RR2 s))

MIDFUNC(1,jff_TST_l,(RR4 s))
{
	if (isconst(s)) {
		COMPCALL(jff_TST_l_imm)(live.state[s].val);
		return;
	}
	s = readreg(s);
	PPC_CMPWI(0, s, 0);
	flags_logic();
	unlock2(s);
}
MENDFUNC(1,jff_TST_l,(RR4 s))

/*
 * MOVE, MOVEA
 */
MIDFUNC(2,jnf_MOVE_b_imm,(W1 d, IM8 s))
{
	if (isconst(d)) {
		live.state[d].val = (live.state[d].val & 0xffffff00) | (s & 0xff);
		return;
	}
	d = rmw(d);
	PPC_LI(REG_WORK1, s & 0xff);
	MERGE_b(d, REG_WORK1);
	unlock2(d);
}
MENDFUNC(2,jnf_MOVE_b_imm,(W1 d, IM8 s))

MIDFUNC(2,jnf_MOVE_w_imm,(W2 d, IM16 s))
{
	if (isconst(d)) {
		live.state[d].val = (live.state[d].val & 0xffff0000) | (s & 0xffff);
		return;
	}
	d = rmw(d);
	PPC_LI(REG_WORK1, (uae_s16) s);
	MERGE_w(d, REG_WORK1);
	unlock2(d);
}
MENDFUNC(2,jnf_MOVE_w_imm,(W2 d, IM16 s))

MIDFUNC(2,jnf_MOVE_b,(W1 d, RR1 s))
{
	if (s == d)
		return;
	if (isconst(s)) {
		COMPCALL(jnf_MOVE_b_imm)(d, live.state[s].val);
		return;
	}
	INIT_REGS_b(d, s);
	MERGE_b(d, s);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jnf_MOVE_b,(W1 d, RR1 s))

MIDFUNC(2,jnf_MOVE_w,(W2 d, RR2 s))
{
	if (s == d)
		return;
	if (isconst(s)) {
		COMPCALL(jnf_MOVE_w_imm)(d, live.state[s].val);
		return;
	}
	INIT_REGS_w(d, s);
	MERGE_w(d, s);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jnf_MOVE_w,(W2 d, RR2 s))

MIDFUNC(2,jnf_MOVE_l,(W4 d, RR4 s))
{
	COMPCALL(mov_l_rr)(d, s);
}
MENDFUNC(2,jnf_MOVE_l,(W4 d, RR4 s))

MIDFUNC(2,jff_MOVE_b_imm,(W1 d, IM8 s))
{
	COMPCALL(jnf_MOVE_b_imm)(d, s);
	flags_const((uae_s8) s);
}
MENDFUNC(2,jff_MOVE_b_imm,(W1 d, IM8 s))

MIDFUNC(2,jff_MOVE_w_imm,(W2 d, IM16 s))
{
	COMPCALL(jnf_MOVE_w_imm)(d, s);
	flags_const((uae_s16) s);
}
MENDFUNC(2,jff_MOVE_w_imm,(W2 d, IM16 s))

MIDFUNC(2,jff_MOVE_l_imm,(W4 d, IM32 s))
{
	set_const(d, s);
	flags_const((uae_s32) s);
}
MENDFUNC(2,jff_MOVE_l_imm,(W4 d, IM32 s))

MIDFUNC(2,jff_MOVE_b,(W1 d, RR1 s))
{
	if (isconst(s)) {
		COMPCALL(jff_MOVE_b_imm)(d, live.state[s].val);
		return;
	}
	int s_is_d = (s == d);
	if (!s_is_d) {
		s = readreg(s);
		d = rmw(d);
	} else {
		s = d = readreg(d);
	}
	PPC_EXTSB_(REG_WORK1, s);
	if (!s_is_d)
		MERGE_b(d, s);
	flags_logic();
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_MOVE_b,(W1 d, RR1 s))

MIDFUNC(2,jff_MOVE_w,(W2 d, RR2 s))
{
	if (isconst(s)) {
		COMPCALL(jff_MOVE_w_imm)(d, live.state[s].val);
		return;
	}
	int s_is_d = (s == d);
	if (!s_is_d) {
		s = readreg(s);
		d = rmw(d);
	} else {
		s = d = readreg(d);
	}
	PPC_EXTSH_(REG_WORK1, s);
	if (!s_is_d)
		MERGE_w(d, s);
	flags_logic();
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_MOVE_w,(W2 d, RR2 s))

MIDFUNC(2,jff_MOVE_l,(W4 d, RR4 s))
{
	if (isconst(s)) {
		COMPCALL(jff_MOVE_l_imm)(d, live.state[s].val);
		return;
	}
	int s_is_d = (s == d);
	if (!s_is_d) {
		s = readreg(s);
		d = writereg(d);
	} else {
		s = d = readreg(d);
	}
	if (!s_is_d)
		PPC_MR(d, s);
	PPC_CMPWI(0, s, 0);
	flags_logic();
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_MOVE_l,(W4 d, RR4 s))

MIDFUNC(2,jnf_MOVEA_w_imm,(W4 d, IM16 v))
{
	set_const(d, (uae_s32) (uae_s16) v);
}
MENDFUNC(2,jnf_MOVEA_w_imm,(W4 d, IM16 v))

MIDFUNC(2,jnf_MOVEA_w,(W4 d, RR2 s))
{
	if (isconst(s)) {
		set_const(d, (uae_s32) (uae_s16) live.state[s].val);
		return;
	}
	int s_is_d = (s == d);
	if (!s_is_d) {
		s = readreg(s);
		d = writereg(d);
	} else {
		s = d = rmw(d);
	}
	PPC_EXTSH(d, s);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jnf_MOVEA_w,(W4 d, RR2 s))

MIDFUNC(2,jnf_MOVEA_l,(W4 d, RR4 s))
{
	COMPCALL(mov_l_rr)(d, s);
}
MENDFUNC(2,jnf_MOVEA_l,(W4 d, RR4 s))

/*
 * CLR, EXT, NOT, NEG, SWAP
 */
MIDFUNC(1,jnf_CLR_b,(W1 d))
{
	if (d >= 16) {
		set_const(d, 0);
		return;
	}
	INIT_WREG_b(d);
	PPC_RLWINM(d, d, 0, 0, 23);
	unlock2(d);
}
MENDFUNC(1,jnf_CLR_b,(W1 d))

MIDFUNC(1,jnf_CLR_w,(W2 d))
{
	if (d >= 16) {
		set_const(d, 0);
		return;
	}
	INIT_WREG_w(d);
	PPC_RLWINM(d, d, 0, 0, 15);
	unlock2(d);
}
MENDFUNC(1,jnf_CLR_w,(W2 d))

MIDFUNC(1,jnf_CLR_l,(W4 d))
{
	set_const(d, 0);
}
MENDFUNC(1,jnf_CLR_l,(W4 d))

MIDFUNC(1,jff_CLR_b,(W1 d))
{
	COMPCALL(jnf_CLR_b)(d);
	flags_const(0);
}
MENDFUNC(1,jff_CLR_b,(W1 d))

MIDFUNC(1,jff_CLR_w,(W2 d))
{
	COMPCALL(jnf_CLR_w)(d);
	flags_const(0);
}
MENDFUNC(1,jff_CLR_w,(W2 d))

MIDFUNC(1,jff_CLR_l,(W4 d))
{
	set_const(d, 0);
	flags_const(0);
}
MENDFUNC(1,jff_CLR_l,(W4 d))

/* EXT.W (byte -> word), EXT.L (word -> long), EXTB.L (byte -> long) */
MIDFUNC(1,jnf_EXT_b,(RW4 d))
{
	if (isconst(d)) {
		set_const(d, (uae_s32) (uae_s8) live.state[d].val);
		return;
	}
	d = rmw(d);
	PPC_EXTSB(d, d);
	unlock2(d);
}
MENDFUNC(1,jnf_EXT_b,(RW4 d))

MIDFUNC(1,jnf_EXT_w,(RW4 d))
{
	if (isconst(d)) {
		live.state[d].val = (live.state[d].val & 0xffff0000) | (((uae_s32) (uae_s8) live.state[d].val) & 0x0000ffff);
		return;
	}
	d = rmw(d);
	PPC_EXTSB(REG_WORK1, d);
	MERGE_w(d, REG_WORK1);
	unlock2(d);
}
MENDFUNC(1,jnf_EXT_w,(RW4 d))

MIDFUNC(1,jnf_EXT_l,(RW4 d))
{
	if (isconst(d)) {
		set_const(d, (uae_s32) (uae_s16) live.state[d].val);
		return;
	}
	d = rmw(d);
	PPC_EXTSH(d, d);
	unlock2(d);
}
MENDFUNC(1,jnf_EXT_l,(RW4 d))

MIDFUNC(1,jff_EXT_b,(RW4 d))
{
	d = rmw(d);
	PPC_EXTSB_(d, d);
	flags_logic();
	unlock2(d);
}
MENDFUNC(1,jff_EXT_b,(RW4 d))

MIDFUNC(1,jff_EXT_w,(RW4 d))
{
	d = rmw(d);
	PPC_EXTSB_(REG_WORK1, d);
	MERGE_w(d, REG_WORK1);
	flags_logic();
	unlock2(d);
}
MENDFUNC(1,jff_EXT_w,(RW4 d))

MIDFUNC(1,jff_EXT_l,(RW4 d))
{
	d = rmw(d);
	PPC_EXTSH_(d, d);
	flags_logic();
	unlock2(d);
}
MENDFUNC(1,jff_EXT_l,(RW4 d))

MIDFUNC(1,jnf_NOT_b,(RW1 d))
{
	INIT_REG_b(d);
	PPC_XORI(d, d, 0xff);
	unlock2(d);
}
MENDFUNC(1,jnf_NOT_b,(RW1 d))

MIDFUNC(1,jnf_NOT_w,(RW2 d))
{
	INIT_REG_w(d);
	PPC_XORI(d, d, 0xffff);
	unlock2(d);
}
MENDFUNC(1,jnf_NOT_w,(RW2 d))

MIDFUNC(1,jnf_NOT_l,(RW4 d))
{
	d = rmw(d);
	PPC_NOT(d, d);
	unlock2(d);
}
MENDFUNC(1,jnf_NOT_l,(RW4 d))

MIDFUNC(1,jff_NOT_b,(RW1 d))
{
	INIT_REG_b(d);
	PPC_XORI(d, d, 0xff);
	PPC_EXTSB_(REG_WORK1, d);
	flags_logic();
	unlock2(d);
}
MENDFUNC(1,jff_NOT_b,(RW1 d))

MIDFUNC(1,jff_NOT_w,(RW2 d))
{
	INIT_REG_w(d);
	PPC_XORI(d, d, 0xffff);
	PPC_EXTSH_(REG_WORK1, d);
	flags_logic();
	unlock2(d);
}
MENDFUNC(1,jff_NOT_w,(RW2 d))

MIDFUNC(1,jff_NOT_l,(RW4 d))
{
	d = rmw(d);
	PPC_NOT(d, d);
	PPC_CMPWI(0, d, 0);
	flags_logic();
	unlock2(d);
}
MENDFUNC(1,jff_NOT_l,(RW4 d))

MIDFUNC(1,jnf_NEG_b,(RW1 d))
{
	INIT_REG_b(d);
	PPC_NEG(REG_WORK1, d);
	if (targetIsReg)
		MERGE_b(d, REG_WORK1);
	else
		PPC_MR(d, REG_WORK1);
	unlock2(d);
}
MENDFUNC(1,jnf_NEG_b,(RW1 d))

MIDFUNC(1,jnf_NEG_w,(RW2 d))
{
	INIT_REG_w(d);
	PPC_NEG(REG_WORK1, d);
	if (targetIsReg)
		MERGE_w(d, REG_WORK1);
	else
		PPC_MR(d, REG_WORK1);
	unlock2(d);
}
MENDFUNC(1,jnf_NEG_w,(RW2 d))

MIDFUNC(1,jnf_NEG_l,(RW4 d))
{
	d = rmw(d);
	PPC_NEG(d, d);
	unlock2(d);
}
MENDFUNC(1,jnf_NEG_l,(RW4 d))

/* 0 - d at the top of the register */
#define JFF_NEG_BW(size, sh)                                             \
MIDFUNC(1,jff_NEG_##size,(RW4 d))                                       \
{                                                                       \
	INIT_REG_##size(d);                                                 \
	PPC_SLWI(REG_WORK2, d, sh);                                         \
	PPC_LI(REG_WORK1, 0);                                               \
	PPC_SUBFCO_(REG_WORK1, REG_WORK2, REG_WORK1);                       \
	if (targetIsReg)                                                    \
		PPC_RLWIMI(d, REG_WORK1, 32 - (sh), (sh), 31);                  \
	else                                                                \
		PPC_SRWI(d, REG_WORK1, sh);                                     \
	flags_arith(true);                                                  \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(1,jff_NEG_##size,(RW4 d))

JFF_NEG_BW(b, 24)
JFF_NEG_BW(w, 16)

MIDFUNC(1,jff_NEG_l,(RW4 d))
{
	d = rmw(d);
	PPC_LI(REG_WORK1, 0);
	PPC_SUBFCO_(d, d, REG_WORK1);
	flags_arith(true);
	unlock2(d);
}
MENDFUNC(1,jff_NEG_l,(RW4 d))

MIDFUNC(1,jnf_SWAP,(RW4 d))
{
	if (isconst(d)) {
		uae_u32 v = live.state[d].val;
		live.state[d].val = (v >> 16) | (v << 16);
		return;
	}
	d = rmw(d);
	PPC_RLWINM(d, d, 16, 0, 31);
	unlock2(d);
}
MENDFUNC(1,jnf_SWAP,(RW4 d))

MIDFUNC(1,jff_SWAP,(RW4 d))
{
	d = rmw(d);
	PPC_RLWINM(d, d, 16, 0, 31);
	PPC_CMPWI(0, d, 0);
	flags_logic();
	unlock2(d);
}
MENDFUNC(1,jff_SWAP,(RW4 d))

/*
 * Scc, DBcc
 */
MIDFUNC(2,jnf_SCC,(W1 d, IM8 cc))
{
	bool set;
	int bit;

	FIX_INVERTED_CARRY
	bit = cc_to_crbit(cc, &set);
	INIT_WREG_b(d);
	PPC_MFCR(PPC_R0);
	PPC_RLWINM(REG_WORK1, PPC_R0, bit + 1, 31, 31);	/* 1 if the bit is set */
	if (!set)
		PPC_XORI(REG_WORK1, REG_WORK1, 1);
	PPC_NEG(REG_WORK1, REG_WORK1);
	MERGE_b(d, REG_WORK1);
	unlock2(d);
}
MENDFUNC(2,jnf_SCC,(W1 d, IM8 cc))

/* cc true: no decrement, C clear. cc false: d.w -= 1, C = (d.w was not 0).
   The caller branches on NATIVE_CC_CS (loop again). */
MIDFUNC(2,jff_DBCC,(RW4 d, IM8 cc))
{
	bool set;
	int bit;

	d = rmw(d);
	FIX_INVERTED_CARRY
	clobber_flags();
	bit = cc_to_crbit(cc, &set);
	PPC_BC(set ? PPC_BO_TRUE : PPC_BO_FALSE, bit, 24);	/* cc true -> crclr */
	PPC_ANDI_(REG_WORK1, d, 0xffff);
	PPC_ADDI(REG_WORK2, d, -1);
	MERGE_w(d, REG_WORK2);
	PPC_CRNOT(PPC_FLAG_C, PPC_FLAG_Z);
	PPC_BR(8);
	PPC_CRCLR(PPC_FLAG_C);
	unlock2(d);
}
MENDFUNC(2,jff_DBCC,(RW4 d, IM8 cc))

/* forward branches within one midfunc, patched with write_jmp_target */
STATIC_INLINE uae_u32 *bc_fwd(int bo, int bi)
{
	uae_u32 *p = (uae_u32 *) get_target();
	PPC_BC(bo, bi, 0);
	return p;
}

STATIC_INLINE uae_u32 *b_fwd(void)
{
	uae_u32 *p = (uae_u32 *) get_target();
	PPC_BR(0);
	return p;
}

STATIC_INLINE void fwd_here(uae_u32 *p)
{
	write_jmp_target(p, (uintptr) get_target());
}

#define PPC_CR7_EQ PPC_CRBIT(7, 2)
/* crmove: d = s */
#define PPC_CRMOVE(d, s) PPC_CROR(d, s, s)

/* regs.jit_exception = 5 (division by zero) */
STATIC_INLINE void raise_div0(void)
{
	PPC_LI(REG_WORK2, 5);
	str_regs(REG_WORK2, REGS_OFFS(regs.jit_exception));
}

/* set N Z V C to constants (C not inverted) */
STATIC_INLINE void flags_set_nzvc(int n, int z, int v, int c)
{
	if (n) PPC_CRSET(PPC_FLAG_N); else PPC_CRCLR(PPC_FLAG_N);
	if (z) PPC_CRSET(PPC_FLAG_Z); else PPC_CRCLR(PPC_FLAG_Z);
	if (v) PPC_CRSET(PPC_FLAG_V); else PPC_CRCLR(PPC_FLAG_V);
	if (c) PPC_CRSET(PPC_FLAG_C); else PPC_CRCLR(PPC_FLAG_C);
}

/*
 * MOVEM: s/d is a host (natmem) address from get_n_addr
 */
MIDFUNC(3,jnf_MVMEL_w,(W4 d, RR4 s, IM8 offset))
{
	if (s == d) {
		s = d = rmw(d);
	} else {
		s = readreg(s);
		d = writereg(d);
	}
	PPC_LHA(d, offset, s);
	unlock2(d);
	if (s != d)
		unlock2(s);
}
MENDFUNC(3,jnf_MVMEL_w,(W4 d, RR4 s, IM8 offset))

MIDFUNC(3,jnf_MVMEL_l,(W4 d, RR4 s, IM8 offset))
{
	if (s == d) {
		s = d = rmw(d);
	} else {
		s = readreg(s);
		d = writereg(d);
	}
	PPC_LWZ(d, offset, s);
	unlock2(d);
	if (s != d)
		unlock2(s);
}
MENDFUNC(3,jnf_MVMEL_l,(W4 d, RR4 s, IM8 offset))

MIDFUNC(3,jnf_MVMLE_w,(RR4 d, RR4 s, IM8 offset))
{
	int s_is_d = (s == d);
	d = readreg(d);
	s = s_is_d ? d : readreg(s);
	PPC_STH(s, offset, d);
	EXIT_REGS(d, s);
}
MENDFUNC(3,jnf_MVMLE_w,(RR4 d, RR4 s, IM8 offset))

MIDFUNC(3,jnf_MVMLE_l,(RR4 d, RR4 s, IM8 offset))
{
	int s_is_d = (s == d);
	d = readreg(d);
	s = s_is_d ? d : readreg(s);
	PPC_STW(s, offset, d);
	EXIT_REGS(d, s);
}
MENDFUNC(3,jnf_MVMLE_l,(RR4 d, RR4 s, IM8 offset))

/*
 * MULU, MULS (16x16->32, 32x32->32, 32x32->64 with d = low, s = high)
 */
MIDFUNC(2,jnf_MULU,(RW4 d, RR4 s))
{
	INIT_REGS_l(d, s);
	PPC_RLWINM(REG_WORK1, d, 0, 16, 31);
	PPC_RLWINM(REG_WORK2, s, 0, 16, 31);
	PPC_MULLW(d, REG_WORK1, REG_WORK2);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jnf_MULU,(RW4 d, RR4 s))

MIDFUNC(2,jff_MULU,(RW4 d, RR4 s))
{
	INIT_REGS_l(d, s);
	PPC_RLWINM(REG_WORK1, d, 0, 16, 31);
	PPC_RLWINM(REG_WORK2, s, 0, 16, 31);
	PPC_MULLW(d, REG_WORK1, REG_WORK2);
	PPC_CMPWI(0, d, 0);
	flags_logic();
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_MULU,(RW4 d, RR4 s))

MIDFUNC(2,jnf_MULS,(RW4 d, RR4 s))
{
	INIT_REGS_l(d, s);
	PPC_EXTSH(REG_WORK1, d);
	PPC_EXTSH(REG_WORK2, s);
	PPC_MULLW(d, REG_WORK1, REG_WORK2);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jnf_MULS,(RW4 d, RR4 s))

MIDFUNC(2,jff_MULS,(RW4 d, RR4 s))
{
	INIT_REGS_l(d, s);
	PPC_EXTSH(REG_WORK1, d);
	PPC_EXTSH(REG_WORK2, s);
	PPC_MULLW(d, REG_WORK1, REG_WORK2);
	PPC_CMPWI(0, d, 0);
	flags_logic();
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_MULS,(RW4 d, RR4 s))

MIDFUNC(2,jnf_MULU32,(RW4 d, RR4 s))
{
	INIT_REGS_l(d, s);
	PPC_MULLW(d, d, s);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jnf_MULU32,(RW4 d, RR4 s))

MIDFUNC(2,jff_MULU32,(RW4 d, RR4 s))
{
	INIT_REGS_l(d, s);
	PPC_MULHWU(REG_WORK1, d, s);
	PPC_MULLW(d, d, s);
	PPC_CMPWI(7, REG_WORK1, 0);		/* V: high word not 0 */
	PPC_CMPWI(0, d, 0);
	flags_logic();
	PPC_CRNOT(PPC_FLAG_V, PPC_CR7_EQ);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_MULU32,(RW4 d, RR4 s))

MIDFUNC(2,jnf_MULS32,(RW4 d, RR4 s))
{
	INIT_REGS_l(d, s);
	PPC_MULLW(d, d, s);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jnf_MULS32,(RW4 d, RR4 s))

MIDFUNC(2,jff_MULS32,(RW4 d, RR4 s))
{
	INIT_REGS_l(d, s);
	PPC_MULHW(REG_WORK1, d, s);
	PPC_MULLW(d, d, s);
	PPC_SRAWI(REG_WORK2, d, 31);
	PPC_CMPW(7, REG_WORK1, REG_WORK2);	/* V: high word not the sign of low */
	PPC_CMPWI(0, d, 0);
	flags_logic();
	PPC_CRNOT(PPC_FLAG_V, PPC_CR7_EQ);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_MULS32,(RW4 d, RR4 s))

#define JXX_MUL64(name, mulh, flags)                                     \
MIDFUNC(2,name,(RW4 d, RW4 s))                                          \
{                                                                       \
	s = rmw(s);                                                         \
	d = rmw(d);                                                         \
	mulh(REG_WORK1, d, s);                                              \
	PPC_MULLW(d, d, s);                                                 \
	PPC_MR(s, REG_WORK1);                                               \
	if (flags) {                                                        \
		PPC_OR(REG_WORK2, d, s);                                        \
		PPC_CMPWI(7, REG_WORK2, 0);                                     \
		PPC_CMPWI(0, s, 0);                                             \
		PPC_CRMOVE(PPC_FLAG_Z, PPC_CR7_EQ);                             \
		flags_logic();                                                  \
	}                                                                   \
	unlock2(s);                                                         \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(2,name,(RW4 d, RW4 s))

JXX_MUL64(jnf_MULU64, PPC_MULHWU, 0)
JXX_MUL64(jff_MULU64, PPC_MULHWU, 1)
JXX_MUL64(jnf_MULS64, PPC_MULHW, 0)
JXX_MUL64(jff_MULS64, PPC_MULHW, 1)

/*
 * Undefined flags of division overflow and division by zero follow the
 * interpreter's per-model rules (newcpu_common.cpp: divbyzero_special,
 * setdivuflags, setdivsflags, divul/divsl_*). 68040/060 leave N/Z alone;
 * DIVU/DIVS handlers save_flags() first, so the old N/Z are still in cr0.
 */
STATIC_INLINE bool cpu_020_030(void)
{
	return currprefs.cpu_model == 68020 || currprefs.cpu_model == 68030;
}

STATIC_INLINE void div16_zero_flags(int d, bool is_signed)
{
	if (!cpu_020_030()) {
		PPC_CRCLR(PPC_FLAG_C);
	} else if (is_signed) {
		flags_set_nzvc(0, 1, 0, 0);
	} else {
		PPC_SRAWI(REG_WORK1, d, 16);
		PPC_CMPWI(0, REG_WORK1, 0);	/* N/Z from the dividend's high word */
		PPC_CRSET(PPC_FLAG_V);
		PPC_CRCLR(PPC_FLAG_C);
	}
}

/* W3 = divisor (sign- or zero-extended) */
STATIC_INLINE void div16_ovf_flags(int d, bool is_signed)
{
	if (cpu_020_030()) {
		if (!is_signed) {
			PPC_CMPWI(0, d, 0);		/* N = dividend < 0 */
			PPC_CRCLR(PPC_FLAG_Z);
		} else {
			/* not an absolute overflow: N/Z of the low byte of |d| / |divisor| */
			uae_u32 *notabs, *done;
			PPC_SRAWI(PPC_R0, d, 31);
			PPC_XOR(REG_WORK1, d, PPC_R0);
			PPC_SUBF(REG_WORK1, PPC_R0, REG_WORK1);
			PPC_SRAWI(PPC_R0, REG_WORK3, 31);
			PPC_XOR(REG_WORK2, REG_WORK3, PPC_R0);
			PPC_SUBF(REG_WORK2, PPC_R0, REG_WORK2);
			PPC_SRWI(PPC_R0, REG_WORK1, 16);
			PPC_CMPLW(7, PPC_R0, REG_WORK2);
			notabs = bc_fwd(PPC_BO_TRUE, PPC_CRBIT(7, 0));
			PPC_CRCLR(PPC_FLAG_N);
			PPC_CRCLR(PPC_FLAG_Z);
			done = b_fwd();
			fwd_here(notabs);
			PPC_DIVWU(REG_WORK1, REG_WORK1, REG_WORK2);
			PPC_EXTSB_(REG_WORK1, REG_WORK1);
			fwd_here(done);
		}
	}
	PPC_CRSET(PPC_FLAG_V);
	PPC_CRCLR(PPC_FLAG_C);
}

STATIC_INLINE void div32_zero_flags(int d, bool is_signed)
{
	if (!cpu_020_030()) {
		PPC_CRCLR(PPC_FLAG_C);
	} else if (is_signed) {
		PPC_CRCLR(PPC_FLAG_N);		/* V unchanged */
		PPC_CRSET(PPC_FLAG_Z);
		PPC_CRCLR(PPC_FLAG_C);
	} else {
		PPC_CMPWI(0, d, 0);
		PPC_CRSET(PPC_FLAG_V);
		PPC_CRCLR(PPC_FLAG_C);
	}
}

/* signed 32-bit overflow is only 0x80000000 / -1 */
STATIC_INLINE void div32_ovf_flags(void)
{
	if (cpu_020_030()) {
		PPC_CRSET(PPC_FLAG_N);
		PPC_CRCLR(PPC_FLAG_Z);
	}
	PPC_CRSET(PPC_FLAG_V);
	PPC_CRCLR(PPC_FLAG_C);
}

/*
 * DIVU, DIVS: d = remainder << 16 | quotient; on overflow d is unchanged.
 * Division by zero sets regs.jit_exception = 5.
 */
STATIC_INLINE void emit_div16(int d, int s, bool is_signed, bool flags)
{
	uae_u32 *nz, *end0, *ovf1, *ovf2 = NULL, *end1;

	if (is_signed)
		PPC_EXTSH(REG_WORK3, s);
	else
		PPC_RLWINM(REG_WORK3, s, 0, 16, 31);
	PPC_CMPWI(7, REG_WORK3, 0);
	nz = bc_fwd(PPC_BO_FALSE, PPC_CR7_EQ);
	raise_div0();
	if (flags)
		div16_zero_flags(d, is_signed);
	end0 = b_fwd();

	fwd_here(nz);
	if (is_signed) {
		/* divw is undefined for 0x80000000 / -1: negate instead */
		uae_u32 *notm1, *done;
		PPC_CMPWI(7, REG_WORK3, -1);
		notm1 = bc_fwd(PPC_BO_FALSE, PPC_CR7_EQ);
		PPC_NEG(REG_WORK1, d);
		done = b_fwd();
		fwd_here(notm1);
		PPC_DIVW(REG_WORK1, d, REG_WORK3);
		fwd_here(done);
		/* quotient must fit 16 bits signed */
		PPC_EXTSH(REG_WORK2, REG_WORK1);
		PPC_CMPW(7, REG_WORK2, REG_WORK1);
		ovf1 = bc_fwd(PPC_BO_FALSE, PPC_CR7_EQ);
		/* d = 0x80000000, divisor -1: the negated quotient is 0x80000000 again */
		(void) ovf2;
	} else {
		PPC_DIVWU(REG_WORK1, d, REG_WORK3);
		PPC_SRWI(REG_WORK2, REG_WORK1, 16);
		PPC_CMPWI(7, REG_WORK2, 0);
		ovf1 = bc_fwd(PPC_BO_FALSE, PPC_CR7_EQ);
	}
	PPC_MULLW(REG_WORK2, REG_WORK1, REG_WORK3);
	PPC_SUBF(REG_WORK2, REG_WORK2, d);		/* remainder, sign of the dividend */
	if (flags) {
		PPC_EXTSH_(REG_WORK3, REG_WORK1);
		flags_vc_clear();
	}
	PPC_RLWINM(d, REG_WORK2, 16, 0, 15);
	PPC_RLWIMI(d, REG_WORK1, 0, 16, 31);
	end1 = b_fwd();

	fwd_here(ovf1);
	if (flags)
		div16_ovf_flags(d, is_signed);
	fwd_here(end0);
	fwd_here(end1);
	flags_carry_inverted = false;
}

MIDFUNC(2,jnf_DIVU,(RW4 d, RR4 s))
{
	INIT_REGS_l(d, s);
	emit_div16(d, s, false, false);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jnf_DIVU,(RW4 d, RR4 s))

MIDFUNC(2,jff_DIVU,(RW4 d, RR4 s))
{
	INIT_REGS_l(d, s);
	emit_div16(d, s, false, true);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_DIVU,(RW4 d, RR4 s))

MIDFUNC(2,jnf_DIVS,(RW4 d, RR4 s))
{
	INIT_REGS_l(d, s);
	emit_div16(d, s, true, false);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jnf_DIVS,(RW4 d, RR4 s))

MIDFUNC(2,jff_DIVS,(RW4 d, RR4 s))
{
	INIT_REGS_l(d, s);
	emit_div16(d, s, true, true);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_DIVS,(RW4 d, RR4 s))

/* DIVU.L / DIVS.L 32/32: d = quotient, rem = remainder */
STATIC_INLINE void emit_div32(int d, int s1, int rem, bool is_signed, bool flags)
{
	uae_u32 *nz, *end0, *end1, *end2 = NULL, *ovf = NULL;

	PPC_CMPWI(7, s1, 0);
	nz = bc_fwd(PPC_BO_FALSE, PPC_CR7_EQ);
	raise_div0();
	if (flags)
		div32_zero_flags(d, is_signed);
	end0 = b_fwd();

	fwd_here(nz);
	if (is_signed) {
		uae_u32 *notm1;
		PPC_CMPWI(7, s1, -1);
		notm1 = bc_fwd(PPC_BO_FALSE, PPC_CR7_EQ);
		PPC_LIS(REG_WORK1, (uae_s16) 0x8000);
		PPC_CMPW(7, d, REG_WORK1);
		ovf = bc_fwd(PPC_BO_TRUE, PPC_CR7_EQ);	/* 0x80000000 / -1 overflows */
		PPC_NEG(d, d);
		PPC_LI(rem, 0);
		end2 = b_fwd();
		fwd_here(notm1);
		PPC_DIVW(REG_WORK1, d, s1);
	} else {
		PPC_DIVWU(REG_WORK1, d, s1);
	}
	PPC_MULLW(REG_WORK2, REG_WORK1, s1);
	PPC_SUBF(rem, REG_WORK2, d);
	PPC_MR(d, REG_WORK1);
	if (end2)
		fwd_here(end2);
	if (flags) {
		PPC_CMPWI(0, d, 0);
		flags_vc_clear();
	}
	end1 = b_fwd();
	if (ovf) {
		fwd_here(ovf);
		if (flags)
			div32_ovf_flags();
	} else {
		/* unsigned: no overflow path, keep the label layout */
	}
	fwd_here(end0);
	fwd_here(end1);
	flags_carry_inverted = false;
}

#define JXX_DIVL(name, is_signed, flags)                                 \
MIDFUNC(3,name,(RW4 d, RR4 s1, W4 rem))                                 \
{                                                                       \
	s1 = readreg(s1);                                                   \
	d = rmw(d);                                                         \
	rem = rmw(rem);		/* unchanged on overflow / division by zero */  \
	emit_div32(d, s1, rem, is_signed, flags);                           \
	unlock2(rem);                                                       \
	unlock2(d);                                                         \
	unlock2(s1);                                                        \
}                                                                       \
MENDFUNC(3,name,(RW4 d, RR4 s1, W4 rem))

JXX_DIVL(jnf_DIVLU32, false, false)
JXX_DIVL(jff_DIVLU32, false, true)
JXX_DIVL(jnf_DIVLS32, true, false)
JXX_DIVL(jff_DIVLS32, true, true)

/*
 * BTST, BSET, BCLR, BCHG: only Z changes (Z = tested bit was 0)
 */
/* Z from bit (REG_WORK3) of d */
STATIC_INLINE void btst_reg(int d)
{
	PPC_SRW(REG_WORK1, d, REG_WORK3);
	PPC_RLWINM(REG_WORK1, REG_WORK1, 0, 31, 31);
	PPC_CMPWI(7, REG_WORK1, 0);
	PPC_CRMOVE(PPC_FLAG_Z, PPC_CR7_EQ);
}

STATIC_INLINE void btst_imm(int d, int bit)
{
	PPC_RLWINM(REG_WORK1, d, (32 - bit) & 31, 31, 31);
	PPC_CMPWI(7, REG_WORK1, 0);
	PPC_CRMOVE(PPC_FLAG_Z, PPC_CR7_EQ);
}

MIDFUNC(2,jff_BTST_b_imm,(RR1 d, IM8 s))
{
	d = readreg(d);
	btst_imm(d, s & 7);
	unlock2(d);
}
MENDFUNC(2,jff_BTST_b_imm,(RR1 d, IM8 s))

MIDFUNC(2,jff_BTST_l_imm,(RR4 d, IM8 s))
{
	d = readreg(d);
	btst_imm(d, s & 31);
	unlock2(d);
}
MENDFUNC(2,jff_BTST_l_imm,(RR4 d, IM8 s))

MIDFUNC(2,jff_BTST_b,(RR1 d, RR4 s))
{
	if (isconst(s)) {
		COMPCALL(jff_BTST_b_imm)(d, live.state[s].val);
		return;
	}
	INIT_RREGS_b(d, s);
	PPC_RLWINM(REG_WORK3, s, 0, 29, 31);
	btst_reg(d);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_BTST_b,(RR1 d, RR4 s))

MIDFUNC(2,jff_BTST_l,(RR4 d, RR4 s))
{
	if (isconst(s)) {
		COMPCALL(jff_BTST_l_imm)(d, live.state[s].val);
		return;
	}
	INIT_RREGS_l(d, s);
	PPC_RLWINM(REG_WORK3, s, 0, 27, 31);
	btst_reg(d);
	EXIT_REGS(d, s);
}
MENDFUNC(2,jff_BTST_l,(RR4 d, RR4 s))

/* op: 0 set, 1 clear, 2 change */
STATIC_INLINE void bitop_imm(int d, int bit, int op)
{
	int p = 31 - bit;	/* IBM bit position */
	switch (op) {
	case 0:
		if (bit < 16) PPC_ORI(d, d, 1 << bit); else PPC_ORIS(d, d, 1 << (bit - 16));
		break;
	case 1:
		PPC_RLWINM(d, d, 0, (p + 1) & 31, (p - 1) & 31);
		break;
	default:
		if (bit < 16) PPC_XORI(d, d, 1 << bit); else PPC_XORIS(d, d, 1 << (bit - 16));
		break;
	}
}

STATIC_INLINE void bitop_reg(int d, int op)
{
	PPC_LI(REG_WORK2, 1);
	PPC_SLW(REG_WORK2, REG_WORK2, REG_WORK3);
	switch (op) {
	case 0: PPC_OR(d, d, REG_WORK2); break;
	case 1: PPC_ANDC(d, d, REG_WORK2); break;
	default: PPC_XOR(d, d, REG_WORK2); break;
	}
}

#define JXX_BITOP(NAME, op)                                              \
MIDFUNC(2,jnf_##NAME##_b_imm,(RW1 d, IM8 s))                            \
{                                                                       \
	d = rmw(d);                                                         \
	bitop_imm(d, s & 7, op);                                            \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(2,jnf_##NAME##_b_imm,(RW1 d, IM8 s))                           \
MIDFUNC(2,jnf_##NAME##_l_imm,(RW4 d, IM8 s))                            \
{                                                                       \
	d = rmw(d);                                                         \
	bitop_imm(d, s & 31, op);                                           \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(2,jnf_##NAME##_l_imm,(RW4 d, IM8 s))                           \
MIDFUNC(2,jff_##NAME##_b_imm,(RW1 d, IM8 s))                            \
{                                                                       \
	d = rmw(d);                                                         \
	btst_imm(d, s & 7);                                                 \
	bitop_imm(d, s & 7, op);                                            \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(2,jff_##NAME##_b_imm,(RW1 d, IM8 s))                           \
MIDFUNC(2,jff_##NAME##_l_imm,(RW4 d, IM8 s))                            \
{                                                                       \
	d = rmw(d);                                                         \
	btst_imm(d, s & 31);                                                \
	bitop_imm(d, s & 31, op);                                           \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(2,jff_##NAME##_l_imm,(RW4 d, IM8 s))                           \
MIDFUNC(2,jnf_##NAME##_b,(RW1 d, RR4 s))                                \
{                                                                       \
	if (isconst(s)) {                                                   \
		COMPCALL(jnf_##NAME##_b_imm)(d, live.state[s].val);             \
		return;                                                         \
	}                                                                   \
	INIT_REGS_b(d, s);                                                  \
	PPC_RLWINM(REG_WORK3, s, 0, 29, 31);                                \
	bitop_reg(d, op);                                                   \
	EXIT_REGS(d, s);                                                    \
}                                                                       \
MENDFUNC(2,jnf_##NAME##_b,(RW1 d, RR4 s))                               \
MIDFUNC(2,jnf_##NAME##_l,(RW4 d, RR4 s))                                \
{                                                                       \
	if (isconst(s)) {                                                   \
		COMPCALL(jnf_##NAME##_l_imm)(d, live.state[s].val);             \
		return;                                                         \
	}                                                                   \
	INIT_REGS_l(d, s);                                                  \
	PPC_RLWINM(REG_WORK3, s, 0, 27, 31);                                \
	bitop_reg(d, op);                                                   \
	EXIT_REGS(d, s);                                                    \
}                                                                       \
MENDFUNC(2,jnf_##NAME##_l,(RW4 d, RR4 s))                               \
MIDFUNC(2,jff_##NAME##_b,(RW1 d, RR4 s))                                \
{                                                                       \
	if (isconst(s)) {                                                   \
		COMPCALL(jff_##NAME##_b_imm)(d, live.state[s].val);             \
		return;                                                         \
	}                                                                   \
	INIT_REGS_b(d, s);                                                  \
	PPC_RLWINM(REG_WORK3, s, 0, 29, 31);                                \
	btst_reg(d);                                                        \
	bitop_reg(d, op);                                                   \
	EXIT_REGS(d, s);                                                    \
}                                                                       \
MENDFUNC(2,jff_##NAME##_b,(RW1 d, RR4 s))                               \
MIDFUNC(2,jff_##NAME##_l,(RW4 d, RR4 s))                                \
{                                                                       \
	if (isconst(s)) {                                                   \
		COMPCALL(jff_##NAME##_l_imm)(d, live.state[s].val);             \
		return;                                                         \
	}                                                                   \
	INIT_REGS_l(d, s);                                                  \
	PPC_RLWINM(REG_WORK3, s, 0, 27, 31);                                \
	btst_reg(d);                                                        \
	bitop_reg(d, op);                                                   \
	EXIT_REGS(d, s);                                                    \
}                                                                       \
MENDFUNC(2,jff_##NAME##_l,(RW4 d, RR4 s))

JXX_BITOP(BSET, 0)
JXX_BITOP(BCLR, 1)
JXX_BITOP(BCHG, 2)

/*
 * LSL, ASL, LSR, ASR: count (mod 64) in REG_WORK3.
 * Left shifts work on the operand at the top of REG_WORK1, right shifts
 * on it zero/sign-extended, so 32-bit shift ops give every size.
 * C = last bit out (0 for count 0), X = C unless count is 0,
 * V (ASL) = sign changed during the shift, V = 0 otherwise.
 */
enum { SH_LSL, SH_ASL, SH_LSR, SH_ASR };

STATIC_INLINE void shift_operand(int kind, int size, int d)
{
	if (kind == SH_LSL || kind == SH_ASL) {
		if (size < 32) PPC_SLWI(REG_WORK1, d, 32 - size); else PPC_MR(REG_WORK1, d);
	} else if (kind == SH_LSR) {
		if (size < 32) PPC_RLWINM(REG_WORK1, d, 0, 32 - size, 31); else PPC_MR(REG_WORK1, d);
	} else {
		if (size == 8) PPC_EXTSB(REG_WORK1, d);
		else if (size == 16) PPC_EXTSH(REG_WORK1, d);
		else PPC_MR(REG_WORK1, d);
	}
}

STATIC_INLINE void shift_store(int kind, int size, int d, int targetIsReg)
{
	bool left = (kind == SH_LSL || kind == SH_ASL);
	if (size == 32)
		PPC_MR(d, REG_WORK2);
	else if (left)
		if (targetIsReg) PPC_RLWIMI(d, REG_WORK2, size, 32 - size, 31); else PPC_SRWI(d, REG_WORK2, 32 - size);
	else
		if (targetIsReg) PPC_RLWIMI(d, REG_WORK2, 0, 32 - size, 31); else PPC_MR(d, REG_WORK2);
}

STATIC_INLINE void shift_result(int kind)
{
	switch (kind) {
	case SH_LSL: case SH_ASL: PPC_SLW(REG_WORK2, REG_WORK1, REG_WORK3); break;
	case SH_LSR: PPC_SRW(REG_WORK2, REG_WORK1, REG_WORK3); break;
	default: PPC_SRAW(REG_WORK2, REG_WORK1, REG_WORK3); break;
	}
}

STATIC_INLINE void emit_shift(int kind, int size, int d, int targetIsReg, bool flags)
{
	bool left = (kind == SH_LSL || kind == SH_ASL);
	/* allocate before REG_WORK1-3 / r0 hold values */
	int x = (flags && (needed_flags & FLAG_X)) ? rmw(FLAGX) : -1;

	shift_operand(kind, size, d);
	shift_result(kind);
	if (!flags) {
		shift_store(kind, size, d, targetIsReg);
		return;
	}

	/* C into bit 0 of r0: the bit at position count-1 (count 0 -> 63) */
	PPC_ADDI(PPC_R0, REG_WORK3, -1);
	if (left) {
		PPC_SLW(PPC_R0, REG_WORK1, PPC_R0);
		PPC_RLWINM(PPC_R0, PPC_R0, 1, 31, 31);
	} else {
		if (kind == SH_LSR) PPC_SRW(PPC_R0, REG_WORK1, PPC_R0); else PPC_SRAW(PPC_R0, REG_WORK1, PPC_R0);
		PPC_RLWINM(PPC_R0, PPC_R0, 0, 31, 31);
	}
	PPC_CMPWI(7, REG_WORK3, 0);
	if (kind == SH_ASR) {
		PPC_BC(PPC_BO_FALSE, PPC_CR7_EQ, 8);
		PPC_LI(PPC_R0, 0);		/* count 0: C = 0 */
	}
	if (x >= 0) {
		PPC_BC(PPC_BO_TRUE, PPC_CR7_EQ, 8);
		PPC_MR(x, PPC_R0);		/* count 0: X unchanged */
	}
	/* V into bit 26 of r12 */
	bool v = (kind == SH_ASL) && (needed_flags & FLAG_V);
	if (v) {
		PPC_SRAW(REG_CALL, REG_WORK2, REG_WORK3);
		PPC_XOR(REG_CALL, REG_CALL, REG_WORK1);
		PPC_CNTLZW(REG_CALL, REG_CALL);
		PPC_RLWINM(REG_CALL, REG_CALL, 27, 31, 31);	/* 1 if no change */
		PPC_XORI(REG_CALL, REG_CALL, 1);
		PPC_RLWINM(REG_CALL, REG_CALL, 26, 5, 5);
	}
	/* N, Z */
	if (left || size == 32)
		PPC_CMPWI(0, REG_WORK2, 0);
	else if (size == 8)
		PPC_EXTSB_(REG_WORK1, REG_WORK2);
	else
		PPC_EXTSH_(REG_WORK1, REG_WORK2);
	/* cr1 = V, C */
	PPC_RLWINM(PPC_R0, PPC_R0, 25, 6, 6);
	if (v)
		PPC_OR(PPC_R0, PPC_R0, REG_CALL);
	PPC_MTCRF(0x40, PPC_R0);
	flags_carry_inverted = false;
	shift_store(kind, size, d, targetIsReg);
	if (x >= 0)
		unlock2(x);
}

#define JXX_SHIFT(NAME, kind, sz, bits)                                  \
MIDFUNC(2,jnf_##NAME##_##sz##_imm,(RW4 d, IM8 i))                       \
{                                                                       \
	INIT_REG_##sz(d);                                                   \
	PPC_LI(REG_WORK3, i & 63);                                          \
	emit_shift(kind, bits, d, targetIsReg, false);                      \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(2,jnf_##NAME##_##sz##_imm,(RW4 d, IM8 i))                      \
MIDFUNC(2,jff_##NAME##_##sz##_imm,(RW4 d, IM8 i))                       \
{                                                                       \
	INIT_REG_##sz(d);                                                   \
	PPC_LI(REG_WORK3, i & 63);                                          \
	emit_shift(kind, bits, d, targetIsReg, true);                       \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(2,jff_##NAME##_##sz##_imm,(RW4 d, IM8 i))                      \
MIDFUNC(2,jnf_##NAME##_##sz##_reg,(RW4 d, RR4 i))                       \
{                                                                       \
	INIT_REGS_##sz(d, i);                                               \
	PPC_RLWINM(REG_WORK3, i, 0, 26, 31);                                \
	emit_shift(kind, bits, d, targetIsReg, false);                      \
	EXIT_REGS(d, i);                                                    \
}                                                                       \
MENDFUNC(2,jnf_##NAME##_##sz##_reg,(RW4 d, RR4 i))                      \
MIDFUNC(2,jff_##NAME##_##sz##_reg,(RW4 d, RR4 i))                       \
{                                                                       \
	INIT_REGS_##sz(d, i);                                               \
	PPC_RLWINM(REG_WORK3, i, 0, 26, 31);                                \
	emit_shift(kind, bits, d, targetIsReg, true);                       \
	EXIT_REGS(d, i);                                                    \
}                                                                       \
MENDFUNC(2,jff_##NAME##_##sz##_reg,(RW4 d, RR4 i))

JXX_SHIFT(LSL, SH_LSL, b, 8)
JXX_SHIFT(LSL, SH_LSL, w, 16)
JXX_SHIFT(LSL, SH_LSL, l, 32)
JXX_SHIFT(ASL, SH_ASL, b, 8)
JXX_SHIFT(ASL, SH_ASL, w, 16)
JXX_SHIFT(ASL, SH_ASL, l, 32)
JXX_SHIFT(LSR, SH_LSR, b, 8)
JXX_SHIFT(LSR, SH_LSR, w, 16)
JXX_SHIFT(LSR, SH_LSR, l, 32)
JXX_SHIFT(ASR, SH_ASR, b, 8)
JXX_SHIFT(ASR, SH_ASR, w, 16)
JXX_SHIFT(ASR, SH_ASR, l, 32)

/* memory shifts: word, count 1 */
#define JXX_SHIFTW(NAME, kind)                                           \
MIDFUNC(1,jnf_##NAME##W,(RW2 d))                                        \
{                                                                       \
	INIT_REG_w(d);                                                      \
	PPC_LI(REG_WORK3, 1);                                               \
	emit_shift(kind, 16, d, targetIsReg, false);                        \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(1,jnf_##NAME##W,(RW2 d))                                       \
MIDFUNC(1,jff_##NAME##W,(RW2 d))                                        \
{                                                                       \
	INIT_REG_w(d);                                                      \
	PPC_LI(REG_WORK3, 1);                                               \
	emit_shift(kind, 16, d, targetIsReg, true);                         \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(1,jff_##NAME##W,(RW2 d))

JXX_SHIFTW(LSL, SH_LSL)
JXX_SHIFTW(ASL, SH_ASL)
JXX_SHIFTW(LSR, SH_LSR)
JXX_SHIFTW(ASR, SH_ASR)

/*
 * ADDX, SUBX, NEGX: carry in from X; Z is only cleared (unchanged when the
 * result is 0), so the old Z is kept in cr6.eq across the op. Byte/word run
 * at the top of the register; for ADDX the source's low bits are all ones
 * so the carry-in at bit 0 reaches the field.
 */
#define PPC_CR6_EQ PPC_CRBIT(6, 2)

#define JFF_XARITH(NAME, sz, sh, kind)                                   \
MIDFUNC(2,jff_##NAME##_##sz,(RW4 d, RR4 s))                             \
{                                                                       \
	INIT_REGS_##sz(d, s);                                               \
	int x = rmw(FLAGX);                                                 \
	PPC_CRMOVE(PPC_CR6_EQ, PPC_FLAG_Z);                                 \
	emit_xarith(kind, sh, d, s, x, targetIsReg);                        \
	unlock2(x);                                                         \
	EXIT_REGS(d, s);                                                    \
}                                                                       \
MENDFUNC(2,jff_##NAME##_##sz,(RW4 d, RR4 s))

enum { XA_ADD, XA_SUB, XA_NEG };

/* sh: 24 byte, 16 word, 0 long */
STATIC_INLINE void emit_xarith(int kind, int sh, int d, int s, int x, int targetIsReg)
{
	bool sub = (kind != XA_ADD);
	int a, b;

	if (sh) {
		PPC_SLWI(REG_WORK1, d, sh);
		if (kind != XA_NEG)
			PPC_SLWI(REG_WORK2, s, sh);
		if (kind == XA_ADD) {
			PPC_ORI(REG_WORK2, REG_WORK2, 0xffff);
			if (sh == 24)
				PPC_ORIS(REG_WORK2, REG_WORK2, 0x00ff);
		}
		a = REG_WORK1; b = REG_WORK2;
	} else {
		a = d; b = s;
	}
	/* CA = X (add) or !X (subtract: rt = rb - ra - 1 + CA) */
	if (sub)
		PPC_SUBFIC(PPC_R0, x, 0);
	else
		PPC_ADDIC(PPC_R0, x, -1);
	switch (kind) {
	case XA_ADD:
		PPC_ADDEO(REG_WORK1, a, b);
		break;
	case XA_SUB:
		PPC_SUBFEO(REG_WORK1, b, a);
		break;
	default:	/* 0 - d - X */
		PPC_LI(REG_WORK2, 0);
		PPC_SUBFEO(REG_WORK1, a, REG_WORK2);
		break;
	}
	flags_vc_from_xer();
	/* N, Z of the field */
	if (sh)
		PPC_RLWINM_(REG_WORK2, REG_WORK1, 0, 0, 31 - sh);
	else
		PPC_CMPWI(0, REG_WORK1, 0);
	PPC_CRAND(PPC_FLAG_Z, PPC_FLAG_Z, PPC_CR6_EQ);
	/* X = C */
	PPC_MFCR(x);
	PPC_RLWINM(x, x, 7, 31, 31);
	if (sub)
		PPC_XORI(x, x, 1);
	flags_carry_inverted = sub;
	if (!sh)
		PPC_MR(d, REG_WORK1);
	else if (targetIsReg)
		PPC_RLWIMI(d, REG_WORK1, 32 - sh, sh, 31);
	else
		PPC_SRWI(d, REG_WORK1, sh);
}

JFF_XARITH(ADDX, b, 24, XA_ADD)
JFF_XARITH(ADDX, w, 16, XA_ADD)
JFF_XARITH(ADDX, l, 0, XA_ADD)
JFF_XARITH(SUBX, b, 24, XA_SUB)
JFF_XARITH(SUBX, w, 16, XA_SUB)
JFF_XARITH(SUBX, l, 0, XA_SUB)

#define JFF_NEGX(sz, sh)                                                 \
MIDFUNC(1,jff_NEGX_##sz,(RW4 d))                                        \
{                                                                       \
	INIT_REG_##sz(d);                                                   \
	int x = rmw(FLAGX);                                                 \
	PPC_CRMOVE(PPC_CR6_EQ, PPC_FLAG_Z);                                 \
	emit_xarith(XA_NEG, sh, d, d, x, targetIsReg);                      \
	unlock2(x);                                                         \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(1,jff_NEGX_##sz,(RW4 d))

JFF_NEGX(b, 24)
JFF_NEGX(w, 16)
JFF_NEGX(l, 0)

/* without flags: low bits of d + s + X (or d - s - X) are exact */
#define JNF_XARITH(NAME, sz, op)                                         \
MIDFUNC(2,jnf_##NAME##_##sz,(RW4 d, RR4 s))                             \
{                                                                       \
	INIT_REGS_##sz(d, s);                                               \
	int x = readreg(FLAGX);                                             \
	op;                                                                 \
	if (targetIsReg && #sz[0] != 'l')                                   \
		PPC_RLWIMI(d, REG_WORK1, 0, #sz[0] == 'b' ? 24 : 16, 31);       \
	else                                                                \
		PPC_MR(d, REG_WORK1);                                           \
	unlock2(x);                                                         \
	EXIT_REGS(d, s);                                                    \
}                                                                       \
MENDFUNC(2,jnf_##NAME##_##sz,(RW4 d, RR4 s))

#define OP_ADDX do { PPC_ADD(REG_WORK1, d, s); PPC_ADD(REG_WORK1, REG_WORK1, x); } while (0)
#define OP_SUBX do { PPC_SUBF(REG_WORK1, s, d); PPC_SUBF(REG_WORK1, x, REG_WORK1); } while (0)

JNF_XARITH(ADDX, b, OP_ADDX)
JNF_XARITH(ADDX, w, OP_ADDX)
JNF_XARITH(ADDX, l, OP_ADDX)
JNF_XARITH(SUBX, b, OP_SUBX)
JNF_XARITH(SUBX, w, OP_SUBX)
JNF_XARITH(SUBX, l, OP_SUBX)

#define JNF_NEGX(sz)                                                     \
MIDFUNC(1,jnf_NEGX_##sz,(RW4 d))                                        \
{                                                                       \
	INIT_REG_##sz(d);                                                   \
	int x = readreg(FLAGX);                                             \
	PPC_NEG(REG_WORK1, d);                                              \
	PPC_SUBF(REG_WORK1, x, REG_WORK1);                                  \
	if (targetIsReg && #sz[0] != 'l')                                   \
		PPC_RLWIMI(d, REG_WORK1, 0, #sz[0] == 'b' ? 24 : 16, 31);       \
	else                                                                \
		PPC_MR(d, REG_WORK1);                                           \
	unlock2(x);                                                         \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(1,jnf_NEGX_##sz,(RW4 d))

JNF_NEGX(b)
JNF_NEGX(w)
JNF_NEGX(l)

/*
 * ROL, ROR (X not affected): the field is replicated across the register,
 * so a 32-bit rotate rotates every size. C = last bit rotated (0 for count
 * 0), V = 0. Count (mod 64) in REG_WORK3.
 */
STATIC_INLINE void emit_rot(bool left, int size, int d, int targetIsReg, bool flags)
{
	if (size == 8) {
		PPC_RLWINM(REG_WORK1, d, 0, 24, 31);
		PPC_RLWIMI(REG_WORK1, REG_WORK1, 8, 16, 23);
		PPC_RLWIMI(REG_WORK1, REG_WORK1, 16, 0, 15);
	} else if (size == 16) {
		PPC_RLWINM(REG_WORK1, d, 0, 16, 31);
		PPC_RLWIMI(REG_WORK1, REG_WORK1, 16, 0, 15);
	} else {
		PPC_MR(REG_WORK1, d);
	}
	if (left) {
		PPC_RLWNM(REG_WORK2, REG_WORK1, REG_WORK3, 0, 31);
	} else {
		PPC_SUBFIC(PPC_R0, REG_WORK3, 32);
		PPC_RLWNM(REG_WORK2, REG_WORK1, PPC_R0, 0, 31);
	}
	if (flags) {
		if (size == 8)
			PPC_EXTSB_(REG_WORK1, REG_WORK2);
		else if (size == 16)
			PPC_EXTSH_(REG_WORK1, REG_WORK2);
		else
			PPC_CMPWI(0, REG_WORK2, 0);
		/* C: lsb (ROL) or msb of the field (ROR) */
		PPC_RLWINM(PPC_R0, REG_WORK2, left ? 0 : (33 - size) & 31, 31, 31);
		PPC_CMPWI(7, REG_WORK3, 0);
		PPC_BC(PPC_BO_FALSE, PPC_CR7_EQ, 8);
		PPC_LI(PPC_R0, 0);
		PPC_RLWINM(PPC_R0, PPC_R0, 25, 6, 6);
		PPC_MTCRF(0x40, PPC_R0);
		flags_carry_inverted = false;
	}
	if (size == 32 || !targetIsReg)
		PPC_MR(d, REG_WORK2);
	else
		PPC_RLWIMI(d, REG_WORK2, 0, 32 - size, 31);
}

#define JXX_ROT(NAME, left, sz, bits)                                    \
MIDFUNC(2,jnf_##NAME##_##sz##_imm,(RW4 d, IM32 i))                      \
{                                                                       \
	INIT_REG_##sz(d);                                                   \
	PPC_LI(REG_WORK3, i & 63);                                          \
	emit_rot(left, bits, d, targetIsReg, false);                        \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(2,jnf_##NAME##_##sz##_imm,(RW4 d, IM32 i))                     \
MIDFUNC(2,jff_##NAME##_##sz##_imm,(RW4 d, IM32 i))                      \
{                                                                       \
	INIT_REG_##sz(d);                                                   \
	PPC_LI(REG_WORK3, i & 63);                                          \
	emit_rot(left, bits, d, targetIsReg, true);                         \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(2,jff_##NAME##_##sz##_imm,(RW4 d, IM32 i))                     \
MIDFUNC(2,jnf_##NAME##_##sz,(RW4 d, RR4 i))                             \
{                                                                       \
	INIT_REGS_##sz(d, i);                                               \
	PPC_RLWINM(REG_WORK3, i, 0, 26, 31);                                \
	emit_rot(left, bits, d, targetIsReg, false);                        \
	EXIT_REGS(d, i);                                                    \
}                                                                       \
MENDFUNC(2,jnf_##NAME##_##sz,(RW4 d, RR4 i))                            \
MIDFUNC(2,jff_##NAME##_##sz,(RW4 d, RR4 i))                             \
{                                                                       \
	INIT_REGS_##sz(d, i);                                               \
	PPC_RLWINM(REG_WORK3, i, 0, 26, 31);                                \
	emit_rot(left, bits, d, targetIsReg, true);                         \
	EXIT_REGS(d, i);                                                    \
}                                                                       \
MENDFUNC(2,jff_##NAME##_##sz,(RW4 d, RR4 i))

JXX_ROT(ROL, true, b, 8)
JXX_ROT(ROL, true, w, 16)
JXX_ROT(ROL, true, l, 32)
JXX_ROT(ROR, false, b, 8)
JXX_ROT(ROR, false, w, 16)
JXX_ROT(ROR, false, l, 32)

#define JXX_ROTW(NAME, left)                                             \
MIDFUNC(1,jnf_##NAME##W,(RW2 d))                                        \
{                                                                       \
	INIT_REG_w(d);                                                      \
	PPC_LI(REG_WORK3, 1);                                               \
	emit_rot(left, 16, d, targetIsReg, false);                          \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(1,jnf_##NAME##W,(RW2 d))                                       \
MIDFUNC(1,jff_##NAME##W,(RW2 d))                                        \
{                                                                       \
	INIT_REG_w(d);                                                      \
	PPC_LI(REG_WORK3, 1);                                               \
	emit_rot(left, 16, d, targetIsReg, true);                           \
	unlock2(d);                                                         \
}                                                                       \
MENDFUNC(1,jff_##NAME##W,(RW2 d))

JXX_ROTW(ROL, true)
JXX_ROTW(ROR, false)

/* MOVE16: 16 aligned bytes, Amiga addresses in d and s */
MIDFUNC(2,jnf_MOVE16,(RR4 d, RR4 s))
{
	int s_is_d = (s == d);
	s = readreg(s);
	d = s_is_d ? s : readreg(d);
	PPC_RLWINM(REG_WORK3, s, 0, 0, 27);
	PPC_ADD(REG_WORK3, REG_WORK3, R_MEMSTART);
	PPC_RLWINM(REG_WORK1, d, 0, 0, 27);
	PPC_ADD(REG_WORK1, REG_WORK1, R_MEMSTART);
	for (int o = 0; o < 16; o += 4) {
		PPC_LWZ(REG_WORK2, o, REG_WORK3);
		PPC_STW(REG_WORK2, o, REG_WORK1);
	}
	EXIT_REGS(d, s);
}
MENDFUNC(2,jnf_MOVE16,(RR4 d, RR4 s))

/*
 * ORI/ANDI/EORI to CCR: s comes through ARM_CCR_MAP (CR image bits),
 * x is the X bit of the immediate
 */
#define CRI_N (1u << 31)
#define CRI_Z (1u << 29)
#define CRI_V (1u << 26)
#define CRI_C (1u << 25)

const uae_u32 ARM_CCR_MAP[] = {
	0, CRI_C, CRI_V, CRI_V | CRI_C,
	CRI_Z, CRI_Z | CRI_C, CRI_Z | CRI_V, CRI_Z | CRI_V | CRI_C,
	CRI_N, CRI_N | CRI_C, CRI_N | CRI_V, CRI_N | CRI_V | CRI_C,
	CRI_N | CRI_Z, CRI_N | CRI_Z | CRI_C, CRI_N | CRI_Z | CRI_V, CRI_N | CRI_Z | CRI_V | CRI_C,
};

/* op: 0 or (set), 1 and (clear bits not in s), 2 eor (invert) */
STATIC_INLINE void ccr_imm_op(uae_u32 s, int op)
{
	static const struct { uae_u32 m; int bit; } f[] = {
		{ CRI_N, PPC_FLAG_N }, { CRI_Z, PPC_FLAG_Z }, { CRI_V, PPC_FLAG_V }, { CRI_C, PPC_FLAG_C },
	};
	FIX_INVERTED_CARRY
	for (int i = 0; i < 4; i++) {
		bool in = (s & f[i].m) != 0;
		if (op == 0 && in)
			PPC_CRSET(f[i].bit);
		else if (op == 1 && !in)
			PPC_CRCLR(f[i].bit);
		else if (op == 2 && in)
			PPC_CRNOT(f[i].bit, f[i].bit);
	}
}

MIDFUNC(2,jff_ORSR,(IM32 s, IM8 x))
{
	ccr_imm_op(s, 0);
	if (x) {
		int f = writereg(FLAGX);
		PPC_LI(f, 1);
		unlock2(f);
	}
}
MENDFUNC(2,jff_ORSR,(IM32 s, IM8 x))

MIDFUNC(2,jff_ANDSR,(IM32 s, IM8 x))
{
	ccr_imm_op(s, 1);
	if (!x) {
		int f = writereg(FLAGX);
		PPC_LI(f, 0);
		unlock2(f);
	}
}
MENDFUNC(2,jff_ANDSR,(IM32 s, IM8 x))

MIDFUNC(2,jff_EORSR,(IM32 s, IM8 x))
{
	ccr_imm_op(s, 2);
	if (x) {
		int f = rmw(FLAGX);
		PPC_XORI(f, f, 1);
		unlock2(f);
	}
}
MENDFUNC(2,jff_EORSR,(IM32 s, IM8 x))
