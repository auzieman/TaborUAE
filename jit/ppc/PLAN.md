# PowerPC (32-bit, e500v2/SPE) JIT backend for UAE

Target: the AmigaOne A1222 (NXP P1022, two e500v2 cores at 1.2 GHz,
big-endian, SPE instead of classic FPU), FS-UAE `main` (WinUAE core).
Goal: AmiKit XE and AGA games at usable speed on the board. Today the
interpreted 68040 saturates one core and runs far below real time.

## Why it is feasible

- The JIT is arch-dispatched in one place (`jit/compemu_support.cpp`,
  `jit/compemu.h`); `jit/arm/` (Amiberry lineage) shows a complete
  non-x86 retarget. The 32-bit ARM backend (`codegen_arm.*`,
  `compemu_midfunc_arm*.cpp`, `flags_arm.h`, `gencomp_arm.c`) is the
  template: same register width and address-space limits.
- Big-endian host = big-endian guest: Amiga memory accesses are plain
  `lwz/lhz/stw/sth`, none of the byte swaps the x86/ARM backends emit.
- 32 GPRs: all 16 68k registers can live in host registers.
- Prior PPC codegen work (JSC LLInt port, TenFourFox IonPower reference,
  SPE hardware map) covers calling convention, `dcbst/sync/icbi/isync`
  cache flushing, and which SPE `efd*` ops are bit-exact.

## Phases (each ends with a measured result)

0. **Build + baseline.** SDL3 for powerpcspe (Debian libsdl3 3.2.10 via
   the lanes). Cross-build FS-UAE main for powerpcspe with the JIT off
   (R730 SDK toolchain + board sysroot, the CrossUO route). Baseline:
   a fixed 68k benchmark (integer loop, memory copy, branchy code) run
   by the interpreter on the board, wall time + emulated instructions/s;
   AmiKit time to Workbench.
1. **Skeleton.** `jit/ppc/` with `compemu_support_ppc.cpp` derived from
   the ARM one; JIT enabled for `CPU_ppc` in CMake; an emitter that
   compiles no instructions (every block falls back to the interpreter).
   Proves block cache, natmem / direct memory mapping on a 32-bit host,
   cache flushing and the dispatcher entry/exit.
2. **Integer core.** `codegen_ppc.h` emitters, then the mid-level ops in
   frequency order (moves, add/sub/cmp, logic, Bcc/DBcc, shifts and
   rotates, mul/div), with 68k CCR (X N Z V C) mapped onto CR0/XER plus
   lazy flags as in the ARM backend. Adapt `gencomp_arm.c` into
   `gencomp_ppc.c` to generate `compemu_ppc.cpp`.
3. **Validation.** WinUAE `cputest/`: JIT against interpreter over
   generated instruction streams; then AmiKit boot, AGA games.
4. **FPU.** First interpreted (JIT falls back on FPU opcodes), then SPE
   `efd*` mappings where bit-exact, software paths where SPE traps.
5. **Tuning.** Register allocation, block linking, constant folding;
   measure against phase 0.

## Rules

- Interpreter stays the reference; any instruction the JIT cannot do
  falls back, never guesses.
- Every phase lands with its benchmark numbers in this file.
