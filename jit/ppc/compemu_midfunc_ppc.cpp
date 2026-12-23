/*
 *  compiler/compemu_midfunc_ppc.cpp - Native MIDFUNCS for 32-bit PowerPC (derived from the ARM version)
 *
 * Copyright (c) 2014 Jens Heitmann of ARAnyM dev team (see AUTHORS)
 * Copyright (c) 2019 TomB
 *
 * Inspired by Christian Bauer's Basilisk II
 *
 *  Original 68040 JIT compiler for UAE, copyright 2000-2002 Bernd Meyer
 *
 *  Adaptation for Basilisk II and improvements, copyright 2000-2002
 *    Gwenole Beauchesne
 *
 *  Basilisk II (C) 1997-2002 Christian Bauer
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 *  Note:
 *  	File is included by compemu_support.cpp
 *
 */

/********************************************************************
 * CPU functions exposed to gencomp. Both CREATE and EMIT time      *
 ********************************************************************/

/*
 *  RULES FOR HANDLING REGISTERS:
 *
 *  * In the function headers, order the parameters
 *     - 1st registers written to
 *     - 2nd read/modify/write registers
 *     - 3rd registers read from
 *  * Before calling raw_*, you must call readreg, writereg or rmw for
 *    each register
 *  * The order for this is
 *     - 1nd call readreg for all registers read without offset
 *     - 2rd call rmw for all rmw registers
 *     - 3th call writereg for all written-to registers
 *     - 4th call raw_*
 *     - 5th unlock2 all registers that were locked
 */

#define INIT_REGS_b(d,s) 					\
	int targetIsReg = (d < 16); 		\
	int s_is_d = (s == d);  				\
	if(!s_is_d) 										\
		s = readreg(s); 							\
	d = rmw(d);											\
	if(s_is_d)											\
		s = d;

#define INIT_RREGS_b(d,s) 				\
	int targetIsReg = (d < 16); 		\
	int s_is_d = (s == d);  				\
	if(!s_is_d) 										\
		s = readreg(s); 							\
	d = readreg(d);									\
	if(s_is_d)											\
		s = d;

#define INIT_REG_b(d) 						\
	int targetIsReg = (d < 16); 		\
	d = rmw(d);

#define INIT_RREG_b(d) 						\
	int targetIsReg = (d < 16); 		\
	d = readreg(d);

#define INIT_WREG_b(d) 						\
	int targetIsReg = (d < 16); 		\
	if(targetIsReg)									\
		d = rmw(d); 									\
	else														\
		d = writereg(d);

#define INIT_REGS_w(d,s) 					\
	int targetIsReg = (d < 16); 		\
	int s_is_d = (s == d);  				\
	if(!s_is_d) 										\
		s = readreg(s); 							\
	d = rmw(d);											\
	if(s_is_d)											\
		s = d;

#define INIT_RREGS_w(d,s)					\
	int targetIsReg = (d < 16); 		\
	int s_is_d = (s == d);  				\
	if(!s_is_d) 										\
		s = readreg(s); 							\
	d = readreg(d);									\
	if(s_is_d)											\
		s = d;

#define INIT_REG_w(d) 						\
	int targetIsReg = (d < 16); 		\
	d = rmw(d);

#define INIT_RREG_w(d) 						\
	int targetIsReg = (d < 16); 		\
	d = readreg(d);

#define INIT_WREG_w(d) 						\
	int targetIsReg = (d < 16); 		\
	if(targetIsReg)									\
		d = rmw(d);										\
	else														\
		d = writereg(d);

#define INIT_REGS_l(d,s) 					\
	int targetIsReg = (d < 16); 		\
	int s_is_d = (s == d);  				\
	if(!s_is_d) 										\
		s = readreg(s); 							\
	d = rmw(d);											\
	if(s_is_d)											\
		s = d;

#define INIT_RREGS_l(d,s) 				\
	int targetIsReg = (d < 16); 		\
	int s_is_d = (s == d);  				\
	if(!s_is_d) 										\
		s = readreg(s); 							\
	d = readreg(d);									\
	if(s_is_d)											\
		s = d;

#define EXIT_REGS(d,s)						\
	unlock2(d);											\
	if(!s_is_d)											\
		unlock2(s);


/* d = a + (b << sh) */
STATIC_INLINE void add_shifted(int d, int a, int b, int sh)
{
	if (sh) {
		PPC_SLWI(REG_WORK2, b, sh);
		PPC_ADD(d, a, REG_WORK2);
	} else {
		PPC_ADD(d, a, b);
	}
}

/* d = s + i, any 32-bit i */
STATIC_INLINE void add_imm(int d, int s, uae_u32 i)
{
	if (CHECK16(i)) {
		PPC_ADDI(d, s, i & 0xffff);
	} else {
		LOAD_U32(REG_WORK1, i);
		PPC_ADD(d, s, REG_WORK1);
	}
}

MIDFUNC(0,live_flags,(void))
{
	live.flags_on_stack = TRASH;
	live.flags_in_flags = VALID;
	live.flags_are_important = 1;
}
MENDFUNC(0,live_flags,(void))

MIDFUNC(0,dont_care_flags,(void))
{
	live.flags_are_important = 0;
}
MENDFUNC(0,dont_care_flags,(void))

MIDFUNC(0,make_flags_live,(void))
{
	make_flags_live_internal();
}
MENDFUNC(0,make_flags_live,(void))

MIDFUNC(0,save_flags,(void))
{
	make_flags_live_internal();
	flush_flags();
}
MENDFUNC(0,save_flags,(void))

MIDFUNC(2,mov_l_mi,(IMPTR d, IMPTR s))
{
	/* d points always to memory in regs struct */
	LOAD_U32(REG_WORK2, s);
	str_regs(REG_WORK2, d - (uintptr) &regs);
}
MENDFUNC(2,mov_l_mi,(IMPTR d, IMPTR s))

MIDFUNC(4,disp_ea20_target_add,(RW4 target, RR4 reg, IM8 shift, IM8 extend))
{
	if(isconst(target) && isconst(reg)) {
		if(extend)
			set_const(target, live.state[target].val + (((uae_s32)(uae_s16)live.state[reg].val) << (shift & 0x1f)));
		else
			set_const(target, live.state[target].val + (live.state[reg].val << (shift & 0x1f)));
		return;
	}

	reg = readreg(reg);
	target = rmw(target);

	if(extend) {
		PPC_EXTSH(REG_WORK1, reg);
		add_shifted(target, target, REG_WORK1, shift & 0x1f);
	} else {
		add_shifted(target, target, reg, shift & 0x1f);
	}

	unlock2(target);
	unlock2(reg);
}
MENDFUNC(4,disp_ea20_target_add,(RW4 target, RR4 reg, IM8 shift, IM8 extend))

MIDFUNC(4,disp_ea20_target_mov,(W4 target, RR4 reg, IM8 shift, IM8 extend))
{
	if(isconst(reg)) {
		if(extend)
			set_const(target, ((uae_s32)(uae_s16)live.state[reg].val) << (shift & 0x1f));
		else
			set_const(target, live.state[reg].val << (shift & 0x1f));
		return;
	}

	reg = readreg(reg);
	target = writereg(target);

	int s = reg;
	if(extend) {
		PPC_EXTSH(REG_WORK1, reg);
		s = REG_WORK1;
	}
	if (shift & 0x1f)
		PPC_SLWI(target, s, shift & 0x1f);
	else
		PPC_MR(target, s);

	unlock2(target);
	unlock2(reg);
}
MENDFUNC(4,disp_ea20_target_mov,(W4 target, RR4 reg, IM8 shift, IM8 extend))

MIDFUNC(2,sign_extend_16_rr,(W4 d, RR2 s))
{
	// Only used in calc_disp_ea_020() -> flags not relevant and never modified
	if (isconst(s)) {
		set_const(d, (uae_s32)(uae_s16)live.state[s].val);
		return;
	}

	int s_is_d = (s == d);
	if (!s_is_d) {
		s = readreg(s);
		d = writereg(d);
	}	else {
		s = d = rmw(s);
	}
	PPC_EXTSH(d, s);
	if (!s_is_d)
		unlock2(d);
	unlock2(s);
}
MENDFUNC(2,sign_extend_16_rr,(W4 d, RR2 s))

MIDFUNC(3,lea_l_brr,(W4 d, RR4 s, IM32 offset))
{
	if (isconst(s)) {
		COMPCALL(mov_l_ri)(d, live.state[s].val+offset);
		return;
	}

	int s_is_d = (s == d);
	if(s_is_d) {
		s = d = rmw(d);
	} else {
		s = readreg(s);
		d = writereg(d);
	}

	add_imm(d, s, offset);

	EXIT_REGS(d,s);
}
MENDFUNC(3,lea_l_brr,(W4 d, RR4 s, IM32 offset))

static int factor_shift(int factor)
{
	switch(factor) {
	case 1: return 0;
	case 2: return 1;
	case 4: return 2;
	case 8: return 3;
	default: abort();
	}
}

MIDFUNC(5,lea_l_brr_indexed,(W4 d, RR4 s, RR4 index, IM8 factor, IM8 offset))
{
	if (!offset) {
		COMPCALL(lea_l_rr_indexed)(d, s, index, factor);
		return;
	}
	if (isconst(s) && isconst(index)) {
		set_const(d, live.state[s].val + (uae_s32)(uae_s8)offset + live.state[index].val * factor);
		return;
	}

	s = readreg(s);
	if(d == index) {
		d = index = rmw(d);
	} else {
		index = readreg(index);
		d = writereg(d);
	}

	PPC_ADDI(REG_WORK1, s, offset & 0xffff);
	add_shifted(d, REG_WORK1, index, factor_shift(factor));

	unlock2(d);
	if(d != index)
		unlock2(index);
	unlock2(s);
}
MENDFUNC(5,lea_l_brr_indexed,(W4 d, RR4 s, RR4 index, IM8 factor, IM8 offset))

MIDFUNC(4,lea_l_rr_indexed,(W4 d, RR4 s, RR4 index, IM8 factor))
{
	if (isconst(s) && isconst(index)) {
		set_const(d, live.state[s].val + live.state[index].val * factor);
		return;
	}

	s = readreg(s);
	if(d == index) {
		d = index = rmw(d);
	} else {
		index = readreg(index);
		d = writereg(d);
	}

	add_shifted(d, s, index, factor_shift(factor));

	unlock2(d);
	if(d != index)
		unlock2(index);
	unlock2(s);
}
MENDFUNC(4,lea_l_rr_indexed,(W4 d, RR4 s, RR4 index, IM8 factor))

MIDFUNC(2,mov_l_rr,(W4 d, RR4 s))
{
	int olds;

	if (d == s) { /* How pointless! */
		return;
	}
	if (isconst(s)) {
		COMPCALL(mov_l_ri)(d, live.state[s].val);
		return;
	}
	olds = s;
	disassociate(d);
	s = readreg(s);
	live.state[d].realreg = s;
	live.state[d].realind = live.nat[s].nholds;
	live.state[d].val = 0;
	set_status(d, DIRTY);

	live.nat[s].holds[live.nat[s].nholds] = d;
	live.nat[s].nholds++;
	unlock2(s);
}
MENDFUNC(2,mov_l_rr,(W4 d, RR4 s))

MIDFUNC(2,mov_l_mr,(IMPTR d, RR4 s))
{
	/* d points always to memory in regs struct */
	if (isconst(s)) {
		COMPCALL(mov_l_mi)(d, live.state[s].val);
		return;
	}

	s = readreg(s);
	str_regs(s, d - (uintptr) &regs);
	unlock2(s);
}
MENDFUNC(2,mov_l_mr,(IMPTR d, RR4 s))

MIDFUNC(2,mov_l_rm,(W4 d, IMPTR s))
{
	/* s points always to memory in regs struct */
	d = writereg(d);
	ldr_regs(d, s - (uintptr) &regs);
	unlock2(d);
}
MENDFUNC(2,mov_l_rm,(W4 d, IMPTR s))

MIDFUNC(2,mov_l_ri,(W4 d, IMPTR s))
{
	set_const(d, s);
}
MENDFUNC(2,mov_l_ri,(W4 d, IMPTR s))

MIDFUNC(2,mov_b_ri,(W1 d, IM8 s))
{
	if(d < 16) {
		if (isconst(d)) {
			set_const(d, (live.state[d].val & 0xffffff00) | (s & 0x000000ff));
			return;
		}
		d = rmw(d);

		PPC_LI(REG_WORK1, s & 0xff);
		PPC_RLWIMI(d, REG_WORK1, 0, 24, 31);

		unlock2(d);
	} else {
		set_const(d, s & 0xff);
	}
}
MENDFUNC(2,mov_b_ri,(W1 d, IM8 s))

MIDFUNC(2,sub_l_ri,(RW4 d, IM8 i))
{
	if (!i)
		return;
	if (isconst(d)) {
		live.state[d].val -= i;
		return;
	}

	d = rmw(d);
	PPC_ADDI(d, d, (-i) & 0xffff);
	unlock2(d);
}
MENDFUNC(2,sub_l_ri,(RW4 d, IM8 i))

MIDFUNC(2,sub_w_ri,(RW2 d, IM8 i))
{
	// Only DBRA uses this (i = 1), then branches on NATIVE_CC_CS: C must be
	// the PPC carry of the 16-bit subtract (set = no borrow = loop again).
	clobber_flags();

	d = rmw(d);
	PPC_SLWI(REG_WORK2, d, 16);
	PPC_LIS(REG_WORK1, i & 0xff);
	PPC_SUBFC(REG_WORK2, REG_WORK1, REG_WORK2);
	PPC_RLWIMI(d, REG_WORK2, 16, 16, 31);
	flags_vc_from_xer();
	flags_carry_inverted = false;
	unlock2(d);
}
MENDFUNC(2,sub_w_ri,(RW2 d, IM8 i))

/* forget_about() takes a mid-layer register */
MIDFUNC(1,forget_about,(W4 r))
{
	if (isinreg(r))
		disassociate(r);
	live.state[r].val = 0;
	set_status(r, UNDEF);
}
MENDFUNC(1,forget_about,(W4 r))


MIDFUNC(2,arm_ADD_l,(RW4 d, RR4 s))
{
	if (isconst(s)) {
		COMPCALL(arm_ADD_l_ri)(d,live.state[s].val);
		return;
	}

	s = readreg(s);
	d = rmw(d);
	PPC_ADD(d, d, s);
	unlock2(d);
	unlock2(s);
}
MENDFUNC(2,arm_ADD_l,(RW4 d, RR4 s))

/* d += (s >> 5) << 2, arithmetic shift (bitfield byte offset) */
MIDFUNC(2,arm_ADD_ldiv8,(RW4 d, RR4 s))
{
	if (isconst(s)) {
		COMPCALL(arm_ADD_l_ri)(d,(live.state[s].val & ~0x1f) >> 3);
		return;
	}

	s = readreg(s);
	d = rmw(d);
	PPC_SRAWI(REG_WORK1, s, 5);
	add_shifted(d, d, REG_WORK1, 2);
	unlock2(d);
	unlock2(s);
}
MENDFUNC(2,arm_ADD_ldiv8,(RW4 d, RR4 s))

MIDFUNC(2,arm_ADD_l_ri,(RW4 d, IMPTR i))
{
	if (!i)
		return;
	if (isconst(d)) {
		live.state[d].val += i;
		return;
	}

	d = rmw(d);
	add_imm(d, d, i);
	unlock2(d);
}
MENDFUNC(2,arm_ADD_l_ri,(RW4 d, IMPTR i))

MIDFUNC(2,arm_ADD_l_ri8,(RW4 d, IM8 i))
{
	if (!i)
		return;
	if (isconst(d)) {
		live.state[d].val += i;
		return;
	}

	d = rmw(d);
	PPC_ADDI(d, d, i & 0xffff);
	unlock2(d);
}
MENDFUNC(2,arm_ADD_l_ri8,(RW4 d, IM8 i))

MIDFUNC(2,arm_SUB_l_ri8,(RW4 d, IM8 i))
{
	if (!i)
		return;
	if (isconst(d)) {
		live.state[d].val -= i;
		return;
	}

	d = rmw(d);
	PPC_ADDI(d, d, (-i) & 0xffff);
	unlock2(d);
}
MENDFUNC(2,arm_SUB_l_ri8,(RW4 d, IM8 i))

/********************************************************************
 * Natmem access. The host is big-endian like the 68k: no swapping. *
 ********************************************************************/

MIDFUNC(2,jnf_MEM_WRITE_OFF_b,(RR4 adr, RR4 b))
{
	adr = readreg(adr);
	b = readreg(b);
	PPC_STBX(b, adr, R_MEMSTART);
	unlock2(b);
	unlock2(adr);
}
MENDFUNC(2,jnf_MEM_WRITE_OFF_b,(RR4 adr, RR4 b))

MIDFUNC(2,jnf_MEM_WRITE_OFF_w,(RR4 adr, RR4 w))
{
	adr = readreg(adr);
	w = readreg(w);
	PPC_STHX(w, adr, R_MEMSTART);
	unlock2(w);
	unlock2(adr);
}
MENDFUNC(2,jnf_MEM_WRITE_OFF_w,(RR4 adr, RR4 w))

MIDFUNC(2,jnf_MEM_WRITE_OFF_l,(RR4 adr, RR4 l))
{
	adr = readreg(adr);
	l = readreg(l);
	PPC_STWX(l, adr, R_MEMSTART);
	unlock2(l);
	unlock2(adr);
}
MENDFUNC(2,jnf_MEM_WRITE_OFF_l,(RR4 adr, RR4 l))

MIDFUNC(2,jnf_MEM_READ_OFF_b,(W4 d, RR4 adr))
{
	adr = readreg(adr);
	d = writereg(d);
	PPC_LBZX(d, adr, R_MEMSTART);
	unlock2(d);
	unlock2(adr);
}
MENDFUNC(2,jnf_MEM_READ_OFF_b,(W4 d, RR4 adr))

MIDFUNC(2,jnf_MEM_READ_OFF_w,(W4 d, RR4 adr))
{
	adr = readreg(adr);
	d = writereg(d);
	PPC_LHZX(d, adr, R_MEMSTART);
	unlock2(d);
	unlock2(adr);
}
MENDFUNC(2,jnf_MEM_READ_OFF_w,(W4 d, RR4 adr))

MIDFUNC(2,jnf_MEM_READ_OFF_l,(W4 d, RR4 adr))
{
	adr = readreg(adr);
	d = writereg(d);
	PPC_LWZX(d, adr, R_MEMSTART);
	unlock2(d);
	unlock2(adr);
}
MENDFUNC(2,jnf_MEM_READ_OFF_l,(W4 d, RR4 adr))

MIDFUNC(2,jnf_MEM_WRITE24_OFF_b,(RR4 adr, RR4 b))
{
	adr = readreg(adr);
	b = readreg(b);
	PPC_CLRLWI(REG_WORK1, adr, 8);
	PPC_STBX(b, REG_WORK1, R_MEMSTART);
	unlock2(b);
	unlock2(adr);
}
MENDFUNC(2,jnf_MEM_WRITE24_OFF_b,(RR4 adr, RR4 b))

MIDFUNC(2,jnf_MEM_WRITE24_OFF_w,(RR4 adr, RR4 w))
{
	adr = readreg(adr);
	w = readreg(w);
	PPC_CLRLWI(REG_WORK1, adr, 8);
	PPC_STHX(w, REG_WORK1, R_MEMSTART);
	unlock2(w);
	unlock2(adr);
}
MENDFUNC(2,jnf_MEM_WRITE24_OFF_w,(RR4 adr, RR4 w))

MIDFUNC(2,jnf_MEM_WRITE24_OFF_l,(RR4 adr, RR4 l))
{
	adr = readreg(adr);
	l = readreg(l);
	PPC_CLRLWI(REG_WORK1, adr, 8);
	PPC_STWX(l, REG_WORK1, R_MEMSTART);
	unlock2(l);
	unlock2(adr);
}
MENDFUNC(2,jnf_MEM_WRITE24_OFF_l,(RR4 adr, RR4 l))

MIDFUNC(2,jnf_MEM_READ24_OFF_b,(W4 d, RR4 adr))
{
	adr = readreg(adr);
	d = writereg(d);
	PPC_CLRLWI(REG_WORK1, adr, 8);
	PPC_LBZX(d, REG_WORK1, R_MEMSTART);
	unlock2(d);
	unlock2(adr);
}
MENDFUNC(2,jnf_MEM_READ24_OFF_b,(W4 d, RR4 adr))

MIDFUNC(2,jnf_MEM_READ24_OFF_w,(W4 d, RR4 adr))
{
	adr = readreg(adr);
	d = writereg(d);
	PPC_CLRLWI(REG_WORK1, adr, 8);
	PPC_LHZX(d, REG_WORK1, R_MEMSTART);
	unlock2(d);
	unlock2(adr);
}
MENDFUNC(2,jnf_MEM_READ24_OFF_w,(W4 d, RR4 adr))

MIDFUNC(2,jnf_MEM_READ24_OFF_l,(W4 d, RR4 adr))
{
	adr = readreg(adr);
	d = writereg(d);
	PPC_CLRLWI(REG_WORK1, adr, 8);
	PPC_LWZX(d, REG_WORK1, R_MEMSTART);
	unlock2(d);
	unlock2(adr);
}
MENDFUNC(2,jnf_MEM_READ24_OFF_l,(W4 d, RR4 adr))

MIDFUNC(2,jnf_MEM_GETADR_OFF,(W4 d, RR4 adr))
{
	adr = readreg(adr);
	d = writereg(d);
	PPC_ADD(d, adr, R_MEMSTART);
	unlock2(d);
	unlock2(adr);
}
MENDFUNC(2,jnf_MEM_GETADR_OFF,(W4 d, RR4 adr))

MIDFUNC(2,jnf_MEM_GETADR24_OFF,(W4 d, RR4 adr))
{
	adr = readreg(adr);
	d = writereg(d);
	PPC_CLRLWI(REG_WORK1, adr, 8);
	PPC_ADD(d, REG_WORK1, R_MEMSTART);
	unlock2(d);
	unlock2(adr);
}
MENDFUNC(2,jnf_MEM_GETADR24_OFF,(W4 d, RR4 adr))

/* d = (adr + baseaddr[adr >> 16]) & ~1 */
MIDFUNC(2,jnf_MEM_GETADR_JMP_OFF,(W4 d, RR4 adr))
{
	adr = readreg(adr);
	d = writereg(d);

	LOAD_U32(REG_WORK2, (uintptr)baseaddr);
	PPC_RLWINM(REG_WORK1, adr, 18, 14, 29);	/* (adr >> 16) << 2 */
	PPC_LWZX(REG_WORK3, REG_WORK2, REG_WORK1);
	PPC_ADD(d, adr, REG_WORK3);
	PPC_RLWINM(d, d, 0, 0, 30);

	unlock2(d);
	unlock2(adr);
}
MENDFUNC(2,jnf_MEM_GETADR_JMP_OFF,(W4 d, RR4 adr))

/* call mem_banks[adr >> 16]->(function at offset) */
STATIC_INLINE void call_membank(int adr, IM8 offset)
{
	ldr_regs(REG_WORK2, REGS_OFFS(regs.mem_banks));
	PPC_RLWINM(REG_WORK1, adr, 18, 14, 29);
	PPC_LWZX(REG_WORK3, REG_WORK2, REG_WORK1);
	PPC_LWZ(REG_CALL, offset, REG_WORK3);
	compemu_raw_call_r(REG_CALL);
}

MIDFUNC(3,jnf_MEM_READMEMBANK,(W4 dest, RR4 adr, IM8 offset))
{
	clobber_flags();
	if (dest != adr) {
		COMPCALL(forget_about)(dest);
	}

	adr = readreg_specific(adr, REG_PAR1);
	prepare_for_call_1();
	unlock2(adr);
	prepare_for_call_2();

	call_membank(adr, offset);

	live.nat[REG_RESULT].holds[0] = dest;
	live.nat[REG_RESULT].nholds = 1;
	live.nat[REG_RESULT].touched = touchcnt++;

	live.state[dest].realreg = REG_RESULT;
	live.state[dest].realind = 0;
	live.state[dest].val = 0;
	set_status(dest, DIRTY);
}
MENDFUNC(3,jnf_MEM_READMEMBANK,(W4 dest, RR4 adr, IM8 offset))

MIDFUNC(3,jnf_MEM_WRITEMEMBANK,(RR4 adr, RR4 source, IM8 offset))
{
	clobber_flags();

	adr = readreg_specific(adr, REG_PAR1);
	source = readreg_specific(source, REG_PAR2);
	prepare_for_call_1();
	unlock2(adr);
	unlock2(source);
	prepare_for_call_2();

	call_membank(adr, offset);
}
MENDFUNC(3,jnf_MEM_WRITEMEMBANK,(RR4 adr, RR4 source, IM8 offset))
