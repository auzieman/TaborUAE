/*
 * compiler/codegen_ppc.cpp - 32-bit PowerPC code generator (raw layer)
 *
 * Derived from the ARM code generator (codegen_arm.cpp):
 * Copyright (c) 2013 Jens Heitmann of ARAnyM dev team (see AUTHORS)
 * Copyright (c) 2019 TomB
 *
 * Original 68040 JIT compiler for UAE, copyright 2000-2002 Bernd Meyer
 * Adaptation for Basilisk II and improvements, copyright 2000-2004 Gwenole Beauchesne
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * Register use (SysV PPC32 ABI):
 *   r0         scratch (reads as 0 when used as a base register)
 *   r1         stack pointer, r2 TLS, r13 small data: never touched
 *   r3-r8      allocatable, clobbered by calls (r3/r4 = call args/result)
 *   r9-r11     REG_WORK3/1/2, scratch inside one raw function
 *   r12        far-jump and call target
 *   r14-r29    allocatable, preserved across calls
 *   r30        R_MEMSTART (natmem_offset)
 *   r31        R_REGSTRUCT (&regs)
 *
 * Conditional branches (bc) only reach +-32 KB, so every jump that leaves
 * a block or goes to the dispatcher is a 4-word "far jump site":
 *   lis r12,hi ; ori r12,r12,lo ; mtctr r12 ; bctr
 * write_jmp_target() rewrites a site to a direct "b" when the target is
 * within +-32 MB, and back to the long form otherwise.
 */

#include "flags_ppc.h"
#include "codegen_ppc.h"

/*************************************************************************
 * Some basic information about the the target CPU                       *
 *************************************************************************/

/* The register in which subroutines return an integer return value */
#define REG_RESULT PPC_R3

/* The registers subroutines take their first and second argument in */
#define REG_PAR1 PPC_R3
#define REG_PAR2 PPC_R4

#define REG_WORK1 PPC_R10
#define REG_WORK2 PPC_R11
#define REG_WORK3 PPC_R9
#define REG_CALL  PPC_R12

#define REG_PC_TMP PPC_R4 /* Another register that is not the above */

#define R_MEMSTART PPC_R30
#define R_REGSTRUCT PPC_R31

/* Sorted, -1 terminated: registers the allocator must never hand out */
uae_s8 always_used[] = { 0, 1, 2, 9, 10, 11, 12, 13, -1 };

uae_u8 call_saved[N_REGS] = {
	0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,		/* r0-r13 */
	1,1,1,1, 1,1,1,1, 1,1,1,1, 1,1,1,1	/* r14-r29 */
};

/* Stack frame of the dispatcher (pushall_call_handler):
 *   0(r1) back chain, 4(r1) LR save slot for the C functions we call,
 *   8(r1) r14-r31 (18 words). The caller's LR save slot is at
 *   PPC_FRAME_SIZE + 4(r1). */
#define PPC_FRAME_SAVE 8
#define PPC_FRAME_SIZE 80

#define CHECK16(x) ((uae_s32)(x) >= -32768 && (uae_s32)(x) <= 32767)

STATIC_INLINE void LOAD_U32(int r, uae_u32 val)
{
	PPC_LI32(r, val);
}

/* offset of a field in struct regstruct, for r31-relative access */
#define REGS_OFFS(field) ((uintptr) &(field) - (uintptr) &regs)

/* load/store a word at an offset from R_REGSTRUCT. Spill and reload code
   goes through here and must not touch REG_WORK1-3, which midfuncs may be
   holding values in when they allocate a register: large offsets use r0
   (as an index register, so r0's "literal 0" meaning as a base doesn't
   apply). */
STATIC_INLINE void ldr_regs(int r, uintptr idx)
{
	if (CHECK16(idx)) {
		PPC_LWZ(r, idx, R_REGSTRUCT);
	} else {
		LOAD_U32(PPC_R0, idx);
		PPC_LWZX(r, R_REGSTRUCT, PPC_R0);
	}
}

STATIC_INLINE void str_regs(int r, uintptr idx)
{
	if (CHECK16(idx)) {
		PPC_STW(r, idx, R_REGSTRUCT);
	} else {
		LOAD_U32(PPC_R0, idx);
		PPC_STWX(r, R_REGSTRUCT, PPC_R0);
	}
}

/* r = r - cycles, setting CR0 (LT when the result is negative) */
STATIC_INLINE void sub_cycles_cr0(int r, IM32 cycles)
{
	if (CHECK16(-cycles)) {
		PPC_ADDIC_(r, r, (-cycles) & 0xffff);
	} else {
		LOAD_U32(REG_WORK2, cycles);
		PPC_SUBF_(r, REG_WORK2, r);
	}
}

/*************************************************************************
 * Far jumps and branch patching                                         *
 *************************************************************************/

#define PPC_OP(w) ((w) >> 26)
#define PPC_MTCTR_R12 0x7d8903a6
#define PPC_BCTR_WORD 0x4e800420

/* __builtin___clear_cache is a no-op for powerpc-linux-gnuspe (gcc 14),
   and qemu does not model the icache, so this only shows on hardware:
   SIGILL on freshly written code. Line size 32 = e500v2. */
#define PPC_CACHE_LINE 32

STATIC_INLINE void flush_cpu_icache(void *start, void *stop)
{
	uintptr_t a = (uintptr_t) start & ~(uintptr_t) (PPC_CACHE_LINE - 1);
	uintptr_t e = (uintptr_t) stop;
	uintptr_t p;
	if (a >= e)
		return;
	for (p = a; p < e; p += PPC_CACHE_LINE)
		__asm__ __volatile__ ("dcbst 0,%0" : : "r" (p) : "memory");
	__asm__ __volatile__ ("sync" : : : "memory");
	for (p = a; p < e; p += PPC_CACHE_LINE)
		__asm__ __volatile__ ("icbi 0,%0" : : "r" (p) : "memory");
	__asm__ __volatile__ ("sync; isync" : : : "memory");
}

/* Emit a far jump site to t (0: target written later); returns its address */
STATIC_INLINE uae_u32 *emit_jmp_site(uintptr t)
{
	uae_u32 *loc = (uae_u32 *) get_target();
	PPC_LIS(REG_CALL, (t >> 16) & 0xffff);
	PPC_ORI(REG_CALL, REG_CALL, t & 0xffff);
	PPC_MTCTR(REG_CALL);
	PPC_BCTR();
	return loc;
}

STATIC_INLINE void write_jmp_target(uae_u32 *jmpaddr, uintptr a)
{
	uae_u32 w = jmpaddr[0];
	uae_u32 *flush_end = &jmpaddr[1];

	if (PPC_OP(w) == 16) {
		/* bc: displacement is a 16-bit signed field */
		uae_s32 off = (uae_s32) (a - (uintptr) jmpaddr);
		if (!CHECK16(off))
			jit_abort("PPC JIT: bc target out of range (%d)", off);
		jmpaddr[0] = (w & 0xffff0003) | (off & 0xfffc);
	} else if (jmpaddr[2] == PPC_MTCTR_R12 && jmpaddr[3] == PPC_BCTR_WORD) {
		/* far jump site */
		uae_s32 off = (uae_s32) (a - (uintptr) jmpaddr);
		if (off >= -(32 << 20) && off < (32 << 20)) {
			jmpaddr[0] = PPC_I(18, off, 0, 0);
		} else {
			jmpaddr[0] = PPC_D(15, REG_CALL, 0, (a >> 16) & 0xffff);
			jmpaddr[1] = PPC_D(24, REG_CALL, REG_CALL, a & 0xffff);
			flush_end = &jmpaddr[2];
		}
	} else if (PPC_OP(w) == 18) {
		uae_s32 off = (uae_s32) (a - (uintptr) jmpaddr);
		if (off < -(32 << 20) || off >= (32 << 20))
			jit_abort("PPC JIT: b target out of range (%d)", off);
		jmpaddr[0] = PPC_I(18, off, 0, (w & 1));
	} else {
		jit_abort("PPC JIT: write_jmp_target at %p: unknown instruction %08x", jmpaddr, w);
	}
	flush_cpu_icache((void *) jmpaddr, (void *) flush_end);
}

/* Jump to t through a far jump site, fixed up to a direct b if in range */
STATIC_INLINE void emit_far_jmp(uintptr t)
{
	uae_u32 *loc = emit_jmp_site(t);
	write_jmp_target(loc, t);
}

/* Branch to t if CR0 bit `bit` is `set`: an inverted bc over a far jump */
STATIC_INLINE void emit_far_bc(int bit, bool set, uintptr t)
{
	PPC_BC(set ? PPC_BO_FALSE : PPC_BO_TRUE, bit, 20);
	emit_far_jmp(t);
}

/*************************************************************************
 * Dispatcher entry/exit                                                 *
 *************************************************************************/

STATIC_INLINE void raw_push_regs_to_preserve(void) {
	PPC_STWU(PPC_R1, -PPC_FRAME_SIZE, PPC_R1);
	PPC_MFLR(PPC_R0);
	PPC_STW(PPC_R0, PPC_FRAME_SIZE + 4, PPC_R1);
	PPC_STMW(PPC_R14, PPC_FRAME_SAVE, PPC_R1);
}

STATIC_INLINE void raw_pop_preserved_regs(void) {
	PPC_LWZ(PPC_R0, PPC_FRAME_SIZE + 4, PPC_R1);
	PPC_MTLR(PPC_R0);
	PPC_LMW(PPC_R14, PPC_FRAME_SAVE, PPC_R1);
	PPC_ADDI(PPC_R1, PPC_R1, PPC_FRAME_SIZE);
}

/* 68k flags in host flags: N = cr0.lt, Z = cr0.eq, V = cr1.gt, C = cr1.eq.
   Arithmetic gets N/Z from the record form and V/C from XER (OV, CA)
   rotated into cr1, so the CR image of cr0/cr1 is the regflags.cznv
   layout (od-unix/machdep/m68k.h: N 31, Z 29, V 26, C 25). cr7.lt is the
   scratch bit for compound conditions. PPC carries like ARM (CA set =
   no borrow on subtract), so flags_carry_inverted is handled the same way. */
#define PPC_FLAG_N PPC_CRBIT(0, 0)
#define PPC_FLAG_Z PPC_CRBIT(0, 2)
#define PPC_FLAG_V PPC_CRBIT(1, 1)
#define PPC_FLAG_C PPC_CRBIT(1, 2)
#define PPC_FLAG_TMP PPC_CRBIT(7, 0)

#define FIX_INVERTED_CARRY                  \
	if (flags_carry_inverted) {             \
		PPC_CRNOT(PPC_FLAG_C, PPC_FLAG_C);  \
		flags_carry_inverted = false;       \
	}

/* XER SO/OV/CA (bits 0-2) -> cr1 bits 4-6, after an o-form carrying op */
STATIC_INLINE void flags_vc_from_xer(void)
{
	PPC_MFXER(PPC_R0);
	PPC_RLWINM(PPC_R0, PPC_R0, 28, 0, 31);
	PPC_MTCRF(0x40, PPC_R0);
}

/* V and C cleared (logic ops, moves) */
STATIC_INLINE void flags_vc_clear(void)
{
	PPC_CRCLR(PPC_FLAG_V);
	PPC_CRCLR(PPC_FLAG_C);
}

STATIC_INLINE void raw_flags_to_reg(int r)
{
	FIX_INVERTED_CARRY
	PPC_MFCR(r);
	PPC_RLWINM(r, r, 0, 0, 7);
	str_regs(r, REGS_OFFS(regflags.cznv));

	live.state[FLAGTMP].status = INMEM;
	live.state[FLAGTMP].realreg = -1;
	/* We just "evicted" FLAGTMP. */
	live.nat[r].nholds = 0;
}

STATIC_INLINE void raw_reg_to_flags(int r)
{
	PPC_MTCRF(0xc0, r);
}

//
// compuemu_support used raw calls
//
LOWFUNC(WRITE,RMW,2,compemu_raw_inc_opcount,(IM16 op))
{
	ldr_regs(REG_WORK2, REGS_OFFS(regs.raw_cputbl_count));
	LOAD_U32(REG_WORK3, op << 2);
	PPC_LWZX(REG_WORK1, REG_WORK2, REG_WORK3);
	PPC_ADDI(REG_WORK1, REG_WORK1, 1);
	PPC_STWX(REG_WORK1, REG_WORK2, REG_WORK3);
}
LENDFUNC(WRITE,RMW,1,compemu_raw_inc_opcount,(IM16 op))

LOWFUNC(WRITE,READ,1,compemu_raw_cmp_pc,(IMPTR s))
{
	/* s is always >= NATMEM_OFFSET and < NATMEM_OFFSET + max. Amiga mem */
	clobber_flags();

	ldr_regs(REG_WORK1, REGS_OFFS(regs.pc_p));
	LOAD_U32(REG_WORK2, s);
	PPC_CMPLW(0, REG_WORK1, REG_WORK2);
}
LENDFUNC(WRITE,READ,1,compemu_raw_cmp_pc,(IMPTR s))

STATIC_INLINE void compemu_raw_store_pc_state_from_work1(void)
{
	str_regs(REG_WORK1, REGS_OFFS(regs.pc_p));
	str_regs(REG_WORK1, REGS_OFFS(regs.pc_oldp));

#ifdef NATMEM_OFFSET
	PPC_SUBF(REG_WORK2, R_MEMSTART, REG_WORK1);
	str_regs(REG_WORK2, REGS_OFFS(regs.pc));
	str_regs(REG_WORK2, REGS_OFFS(regs.instruction_pc));
#endif
}

LOWFUNC(NONE,WRITE,1,compemu_raw_set_pc_i,(IMPTR s))
{
	LOAD_U32(REG_WORK1, s);
	compemu_raw_store_pc_state_from_work1();
}
LENDFUNC(NONE,WRITE,1,compemu_raw_set_pc_i,(IMPTR s))

LOWFUNC(NONE,WRITE,2,compemu_raw_mov_l_mi,(MEMW d, IM32 s))
{
	/* d points always to memory in regs struct */
	LOAD_U32(REG_CALL, s);
	str_regs(REG_CALL, d - (uintptr) &regs);
}
LENDFUNC(NONE,WRITE,2,compemu_raw_mov_l_mi,(MEMW d, IM32 s))

LOWFUNC(NONE,WRITE,2,compemu_raw_mov_l_mr,(MEMW d, RR4 s))
{
	/* d points always to memory in regs struct */
	str_regs(s, d - (uintptr) &regs);
}
LENDFUNC(NONE,WRITE,2,compemu_raw_mov_l_mr,(MEMW d, RR4 s))

LOWFUNC(NONE,NONE,2,compemu_raw_mov_l_ri,(W4 d, IM32 s))
{
	LOAD_U32(d, s);
}
LENDFUNC(NONE,NONE,2,compemu_raw_mov_l_ri,(W4 d, IM32 s))

LOWFUNC(NONE,READ,2,compemu_raw_mov_l_rm,(W4 d, MEMR s))
{
	if (s >= (uintptr) &regs && s < ((uintptr) &regs) + sizeof(struct regstruct)) {
		ldr_regs(d, s - (uintptr) &regs);
	} else {
		LOAD_U32(PPC_R0, s);
		PPC_LWZX(d, 0, PPC_R0);	/* ra = 0: EA = r0 */
	}
}
LENDFUNC(NONE,READ,2,compemu_raw_mov_l_rm,(W4 d, MEMR s))

LOWFUNC(NONE,NONE,2,compemu_raw_mov_l_rr,(W4 d, RR4 s))
{
	PPC_MR(d, s);
}
LENDFUNC(NONE,NONE,2,compemu_raw_mov_l_rr,(W4 d, RR4 s))

/* *d -= 1, CR0 LT when the result is negative */
LOWFUNC(WRITE,RMW,1,compemu_raw_dec_m,(MEMRW d))
{
	clobber_flags();

	LOAD_U32(REG_WORK1, d);
	PPC_LWZ(REG_WORK2, 0, REG_WORK1);
	PPC_ADDIC_(REG_WORK2, REG_WORK2, -1);
	PPC_STW(REG_WORK2, 0, REG_WORK1);
}
LENDFUNC(WRITE,RMW,1,compemu_raw_dec_m,(MEMRW ds))

/* LR is saved by the dispatcher's prologue, so calls need no extra frame */
STATIC_INLINE void compemu_raw_call(uintptr t)
{
	LOAD_U32(REG_CALL, t);
	PPC_MTCTR(REG_CALL);
	PPC_BCTRL();
}

STATIC_INLINE void compemu_raw_call_r(RR4 r)
{
	PPC_MTCTR(r);
	PPC_BCTRL();
}

/* Conditional branch to a target in the same block, patched later by the
   caller through write_jmp_target(get_target() - 1, ...).  Only integer
   conditions after a native compare: compiled opcodes (and with them
   branch_cc) arrive in phase 2. */
/* 68k condition -> one CR bit, folding compound conditions into
   PPC_FLAG_TMP. Returns the bit; *set says whether the condition holds
   when the bit is set. */
STATIC_INLINE int cc_to_crbit(int cc, bool *set)
{
	switch (cc) {
		case NATIVE_CC_EQ: *set = true;  return PPC_FLAG_Z;
		case NATIVE_CC_NE: *set = false; return PPC_FLAG_Z;
		case NATIVE_CC_CS: *set = true;  return PPC_FLAG_C;
		case NATIVE_CC_CC: *set = false; return PPC_FLAG_C;
		case NATIVE_CC_MI: *set = true;  return PPC_FLAG_N;
		case NATIVE_CC_PL: *set = false; return PPC_FLAG_N;
		case NATIVE_CC_VS: *set = true;  return PPC_FLAG_V;
		case NATIVE_CC_VC: *set = false; return PPC_FLAG_V;
		case NATIVE_CC_HI:	/* !C && !Z */
			PPC_CROR(PPC_FLAG_TMP, PPC_FLAG_C, PPC_FLAG_Z);
			*set = false; return PPC_FLAG_TMP;
		case NATIVE_CC_LS:	/* C || Z */
			PPC_CROR(PPC_FLAG_TMP, PPC_FLAG_C, PPC_FLAG_Z);
			*set = true;  return PPC_FLAG_TMP;
		case NATIVE_CC_GE:	/* N == V */
			PPC_CRXOR(PPC_FLAG_TMP, PPC_FLAG_N, PPC_FLAG_V);
			*set = false; return PPC_FLAG_TMP;
		case NATIVE_CC_LT:	/* N != V */
			PPC_CRXOR(PPC_FLAG_TMP, PPC_FLAG_N, PPC_FLAG_V);
			*set = true;  return PPC_FLAG_TMP;
		case NATIVE_CC_GT:	/* !Z && N == V */
			PPC_CRXOR(PPC_FLAG_TMP, PPC_FLAG_N, PPC_FLAG_V);
			PPC_CROR(PPC_FLAG_TMP, PPC_FLAG_TMP, PPC_FLAG_Z);
			*set = false; return PPC_FLAG_TMP;
		case NATIVE_CC_LE:	/* Z || N != V */
			PPC_CRXOR(PPC_FLAG_TMP, PPC_FLAG_N, PPC_FLAG_V);
			PPC_CROR(PPC_FLAG_TMP, PPC_FLAG_TMP, PPC_FLAG_Z);
			*set = true;  return PPC_FLAG_TMP;
		default:
			jit_abort("PPC JIT: condition %d not implemented", cc);
			return 0;
	}
}

STATIC_INLINE void compemu_raw_jcc_l_oponly(int cc)
{
	bool set;
	int bit;

	FIX_INVERTED_CARRY
	bit = cc_to_crbit(cc, &set);
	PPC_BC(set ? PPC_BO_TRUE : PPC_BO_FALSE, bit, 0);
	// emit of target into last branch will be done by caller
}

STATIC_INLINE void compemu_raw_handle_except(IM32 cycles)
{
	clobber_flags();

	ldr_regs(REG_WORK1, REGS_OFFS(regs.jit_exception));
	PPC_CMPWI(0, REG_WORK1, 0);
	uae_u32 *branchadd = (uae_u32 *) get_target();
	PPC_BEQ(0);		// no exception, jump to next instruction

	LOAD_U32(REG_PAR1, cycles);
	emit_far_jmp((uintptr) popall_execute_exception);

	// Write target of next instruction
	write_jmp_target(branchadd, (uintptr) get_target());
}

LOWFUNC(NONE,WRITE,1,compemu_raw_execute_normal,(MEMR s))
{
	LOAD_U32(REG_WORK1, s);
	PPC_LWZ(REG_WORK1, 0, REG_WORK1);
	emit_far_jmp((uintptr) popall_execute_normal_setpc);
}
LENDFUNC(NONE,WRITE,1,compemu_raw_execute_normal,(MEMR s))

LOWFUNC(NONE,WRITE,1,compemu_raw_check_checksum,(MEMR s))
{
	LOAD_U32(REG_WORK1, s);
	PPC_LWZ(REG_WORK1, 0, REG_WORK1);
	emit_far_jmp((uintptr) popall_check_checksum_setpc);
}
LENDFUNC(NONE,WRITE,1,compemu_raw_check_checksum,(MEMR s))

LOWFUNC(NONE,WRITE,1,compemu_raw_exec_nostats,(IMPTR s))
{
	LOAD_U32(REG_WORK1, s);
	emit_far_jmp((uintptr) popall_exec_nostats_setpc);
}
LENDFUNC(NONE,WRITE,1,compemu_raw_exec_nostats,(IMPTR s))

/* after compemu_raw_dec_m: recompile when the count went negative */
STATIC_INLINE void compemu_raw_maybe_recompile(void)
{
	emit_far_bc(PPC_CR0_LT, true, (uintptr) popall_recompile_block);
}

STATIC_INLINE void compemu_raw_jmp(uintptr t)
{
	emit_far_jmp(t);
}

/* jump to cache_tags[regs.pc_p & TAGMASK].handler */
STATIC_INLINE void compemu_raw_jmp_pc_tag(void)
{
	ldr_regs(REG_WORK1, REGS_OFFS(regs.pc_p));
	PPC_RLWINM(REG_WORK1, REG_WORK1, 2, 14, 29);	/* (pc_p & 0xffff) << 2 */
	ldr_regs(REG_WORK2, REGS_OFFS(regs.cache_tags));
	PPC_LWZX(REG_CALL, REG_WORK2, REG_WORK1);
	PPC_MTCTR(REG_CALL);
	PPC_BCTR();
}

/* after compemu_raw_cmp_pc: leave through cache_miss on a mismatch */
STATIC_INLINE void compemu_raw_maybe_cachemiss(void)
{
	emit_far_bc(PPC_CR0_EQ, false, (uintptr) popall_cache_miss);
}

STATIC_INLINE void compemu_raw_maybe_do_nothing(IM32 cycles)
{
	clobber_flags();

	ldr_regs(REG_WORK1, REGS_OFFS(regs.spcflags));
	PPC_CMPWI(0, REG_WORK1, 0);
	uae_u32 *branchadd = (uae_u32 *) get_target();
	PPC_BEQ(0); // <end>

	uintptr idx = (uintptr) &countdown - (uintptr) &regs;
	ldr_regs(REG_WORK1, idx);
	sub_cycles_cr0(REG_WORK1, cycles);
	str_regs(REG_WORK1, idx);

	emit_far_jmp((uintptr) popall_do_nothing);

	// <end>
	write_jmp_target(branchadd, (uintptr) get_target());
}

STATIC_INLINE void compemu_raw_branch(IM32 d)
{
	PPC_BR(d);
}


// Optimize access to struct regstruct with and memory with fixed registers

LOWFUNC(NONE,NONE,1,compemu_raw_init_r_regstruct,(IMPTR s))
{
	LOAD_U32(R_REGSTRUCT, s);
	ldr_regs(R_MEMSTART, (uintptr) &NATMEM_OFFSET - (uintptr) &regs);
}
LENDFUNC(NONE,NONE,1,compemu_raw_init_r_regstruct,(IMPTR s))

// Handle end of compiled block
LOWFUNC(NONE,NONE,2,compemu_raw_endblock_pc_inreg,(RR4 rr_pc, IM32 cycles))
{
	clobber_flags();

	// countdown -= scaled_cycles(totcycles);
	uintptr offs = (uintptr) &countdown - (uintptr) &regs;
	ldr_regs(REG_WORK1, offs);
	sub_cycles_cr0(REG_WORK1, cycles);
	str_regs(REG_WORK1, offs);

	emit_far_bc(PPC_CR0_LT, true, (uintptr) popall_do_nothing);

	PPC_RLWINM(REG_WORK1, rr_pc, 2, 14, 29);	/* (pc & TAGMASK) << 2 */
	ldr_regs(REG_WORK2, REGS_OFFS(regs.cache_tags));
	PPC_LWZX(REG_CALL, REG_WORK2, REG_WORK1);
	PPC_MTCTR(REG_CALL);
	PPC_BCTR();
}
LENDFUNC(NONE,NONE,2,compemu_raw_endblock_pc_inreg,(RR4 rr_pc, IM32 cycles))

/* Returns the far jump site the caller points at the handler for v */
STATIC_INLINE uae_u32* compemu_raw_endblock_pc_isconst(IM32 cycles, IMPTR v)
{
	/* v is always >= NATMEM_OFFSET and < NATMEM_OFFSET + max. Amiga mem */
	clobber_flags();

	// countdown -= scaled_cycles(totcycles);
	uintptr offs = (uintptr) &countdown - (uintptr) &regs;
	ldr_regs(REG_WORK1, offs);
	sub_cycles_cr0(REG_WORK1, cycles);
	str_regs(REG_WORK1, offs);

	PPC_BLT(20);			// countdown < 0: skip to <slow>
	uae_u32 *tba = emit_jmp_site(0);	// <target set by caller>

	// <slow>
	LOAD_U32(REG_WORK1, v);
	str_regs(REG_WORK1, REGS_OFFS(regs.pc_p));
	emit_far_jmp((uintptr) popall_do_nothing);

	return tba;
}

/* PC_P holds a host pointer: 32 bits here */
#define LOAD_U64(r, v) LOAD_U32(r, (uae_u32) (v))

/*************************************************************************
 * FPU stuff                                                             *
 *************************************************************************/

/* The JIT FPU (SPE efd*) is phase 4. Without USE_JIT_FPU no compiled
   opcode allocates FPU registers, so these are never emitted. */
LOWFUNC(NONE,WRITE,2,compemu_raw_fmov_mr_drop,(MEMW mem, FR s))
{
	jit_abort("PPC JIT: FPU not implemented");
}
LENDFUNC(NONE,WRITE,2,compemu_raw_fmov_mr_drop,(MEMW mem, FR s))

LOWFUNC(NONE,READ,2,compemu_raw_fmov_rm,(FW d, MEMR mem))
{
	jit_abort("PPC JIT: FPU not implemented");
}
LENDFUNC(NONE,READ,2,compemu_raw_fmov_rm,(FW d, MEMW mem))

LOWFUNC(NONE,NONE,1,raw_fflags_into_flags,(FR r))
{
	jit_abort("PPC JIT: FPU not implemented");
}
LENDFUNC(NONE,NONE,1,raw_fflags_into_flags,(FR r))
