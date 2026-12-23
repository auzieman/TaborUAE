/* Encoder check for jit/ppc/codegen_ppc.h: emits each instruction and
 * compares against the GNU PowerPC disassembler.
 *   cc -I.. test_codegen.c -o t && ./t && powerpc-linux-gnu-objdump -D -b binary -m powerpc -EB out.bin */
#include <stdio.h>
#include <stdint.h>
typedef uint32_t uae_u32; typedef int32_t uae_s32;
static unsigned char buf[4096]; static int pos;
static void emit_long(uae_u32 v) { buf[pos++] = v >> 24; buf[pos++] = v >> 16; buf[pos++] = v >> 8; buf[pos++] = v; }
#include "codegen_ppc.h"
#define T(code, text) do { code; fprintf(exp, "%s\n", text); } while (0)
int main(void)
{
	FILE *exp = fopen("expected.txt", "w");
	T(PPC_CRAND(28, 0, 5),         "crand 4*cr7+lt,lt,4*cr1+gt");
	T(PPC_CROR(28, 6, 2),          "cror 4*cr7+lt,4*cr1+eq,eq");
	T(PPC_CRXOR(28, 0, 5),         "crxor 4*cr7+lt,lt,4*cr1+gt");
	T(PPC_CRNOR(28, 6, 2),         "crnor 4*cr7+lt,4*cr1+eq,eq");
	T(PPC_CREQV(28, 0, 5),         "creqv 4*cr7+lt,lt,4*cr1+gt");
	T(PPC_CRNOT(6, 6),             "crnot 4*cr1+eq,4*cr1+eq");
	T(PPC_CRCLR(5),                "crclr 4*cr1+gt");
	T(PPC_MTCRF(0xc0, 0),          "mtcrf 192,r0");
	T(PPC_ADDEO(3, 4, 5),          "addeo r3,r4,r5");
	T(PPC_SUBFEO(3, 4, 5),         "subfeo r3,r4,r5");
	T(PPC_SUBFC(3, 4, 5),          "subfc r3,r4,r5");
	T(PPC_RLWNM(3, 4, 0, 0, 31),   "rotlw r3,r4,r0");
	T(PPC_LWZX(3, 0, 0),           "lwzx r3,0,r0");
	T(PPC_ADDI(3, 4, -1),          "addi r3,r4,-1");
	T(PPC_LI(5, 1234),             "li r5,1234");
	T(PPC_LIS(6, 0x1234),          "lis r6,4660");
	T(PPC_ORI(6, 6, 0x5678),       "ori r6,r6,22136");
	T(PPC_ADD(3, 4, 5),            "add r3,r4,r5");
	T(PPC_ADD_(3, 4, 5),           "add. r3,r4,r5");
	T(PPC_ADDO_(3, 4, 5),          "addo. r3,r4,r5");
	T(PPC_ADDC(3, 4, 5),           "addc r3,r4,r5");
	T(PPC_ADDE(3, 4, 5),           "adde r3,r4,r5");
	T(PPC_SUBF(3, 4, 5),           "subf r3,r4,r5");
	T(PPC_SUBFCO_(3, 4, 5),        "subfco. r3,r4,r5");
	T(PPC_NEG(7, 8),               "neg r7,r8");
	T(PPC_MULLW(3, 4, 5),          "mullw r3,r4,r5");
	T(PPC_MULHWU(3, 4, 5),         "mulhwu r3,r4,r5");
	T(PPC_DIVWU(3, 4, 5),          "divwu r3,r4,r5");
	T(PPC_AND_(3, 4, 5),           "and. r3,r4,r5");
	T(PPC_OR(3, 4, 5),             "or r3,r4,r5");
	T(PPC_MR(3, 31),               "mr r3,r31");
	T(PPC_XOR(3, 4, 5),            "xor r3,r4,r5");
	T(PPC_NOT(3, 4),               "not r3,r4");
	T(PPC_ANDI_(3, 4, 0xff),       "andi. r3,r4,255");
	T(PPC_SLW(3, 4, 5),            "slw r3,r4,r5");
	T(PPC_SRAWI(3, 4, 7),          "srawi r3,r4,7");
	T(PPC_EXTSB(3, 4),             "extsb r3,r4");
	T(PPC_EXTSH_(3, 4),            "extsh. r3,r4");
	T(PPC_CNTLZW(3, 4),            "cntlzw r3,r4");
	T(PPC_RLWINM(3, 4, 8, 0, 23),  "slwi r3,r4,8");   /* objdump alias */
	T(PPC_RLWIMI(3, 4, 0, 16, 31), "rlwimi r3,r4,0,16,31");
	T(PPC_CMPW(0, 3, 4),           "cmpw r3,r4");
	T(PPC_CMPLWI(1, 3, 10),        "cmplwi cr1,r3,10");
	T(PPC_CMPWI(0, 3, -5),         "cmpwi r3,-5");
	T(PPC_LWZ(3, 8, 1),            "lwz r3,8(r1)");
	T(PPC_STWU(1, -64, 1),         "stwu r1,-64(r1)");
	T(PPC_LHA(3, -2, 4),           "lha r3,-2(r4)");
	T(PPC_STB(3, 0, 4),            "stb r3,0(r4)");
	T(PPC_LWZX(3, 4, 5),           "lwzx r3,r4,r5");
	T(PPC_STHX(3, 4, 5),           "sthx r3,r4,r5");
	T(PPC_STMW(14, -72, 1),        "stmw r14,-72(r1)");
	T(PPC_MFLR(0),                 "mflr r0");
	T(PPC_MTCTR(12),               "mtctr r12");
	T(PPC_MFXER(3),                "mfxer r3");
	T(PPC_MFCR(3),                 "mfcr r3");
	T(PPC_MTCRF(0x80, 3),          "mtcrf 128,r3");
	T(PPC_BCTRL(),                 "bctrl");
	T(PPC_BLR(),                   "blr");
	T(PPC_SYNC(),                  "hwsync");        /* objdump alias */
	T(PPC_ISYNC(),                 "isync");
	T(PPC_DCBST(0, 3),             "dcbst 0,r3");
	T(PPC_ICBI(0, 3),              "icbi 0,r3");
	T(PPC_NOP(),                   "nop");
	fclose(exp);
	FILE *f = fopen("out.bin", "wb"); fwrite(buf, 1, pos, f); fclose(f);
	return 0;
}
