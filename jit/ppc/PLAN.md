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

## Results

### Phase 0 (2026-12-22)

- **Cross build:** FS-UAE main for powerpcspe on the R730 (SDK gcc 14.2,
  apt-resolved lane sysroot, SDL3 3.4.20 X11/GL/Pulse/ALSA in a prefix),
  `WINUAE_UNIX_WITH_JIT=OFF`. Off for now: Qt UI, Lua, CAPS,
  FloppyBridge, CHD (needs libFLAC), PPC accelerator (needs the QEMU
  plugin).
- **Ports needed for a big-endian host** (this commit and deae9cf58):
  `od-unix/machdep/maccess.h` byte-swapped every Amiga memory access
  unconditionally, so Kickstart ran byte-swapped code (B-Trap FC33).
  `86box` timer.h needed `__int128`, and `statusline` referenced
  `ppc_state` without `WITH_PPC`.
- **Benchmark:** `bench/mkbench.py` (bootable ADF, 7-instruction loop,
  ILLEGAL marker), `bench/bench-headless.sh` (`headless=yes`; display
  and GL are excluded).
- **Interpreter, A1200 68020, `cpu_speed=max`:**
  - memory cycle-exact (the A1200 default): **1.17 M 68k instr/s**
    (854 ns each)
  - not cycle-exact: **5.27 M 68k instr/s** (190 ns each, about 228 host
    cycles at 1.2 GHz)
  - FS-UAE 3.1.66, same disk, drawn to Xvfb: 2.70 M/s (not comparable:
    it cannot run headless)

### Phase 1 (2026-12-22)

- **Skeleton backend** (41b144f04): `jit/ppc/` support layer from the
  ARM one; raw layer on `codegen_ppc.h` (dispatcher frame with
  stmw/lmw, far jump sites rewritten to a direct `b` when in range,
  CR0-based countdown and cache-miss checks); the midfunc subset the
  support layer needs (natmem access without byte swaps); the ARM
  opcode tables with NULL handlers, so every block calls the
  interpreter per instruction through the JIT dispatcher.
- **Big-endian / non-ARM fixes it needed:** `DO_GET_OPCODE` must not
  swap (compiled blocks called the handler of the byte-swapped opcode,
  `714e` for `4e71`); `NATMEM_NO_JIT_DIRECT` was set for every Unix host
  but ARM64/x86-64, and the JIT's PC handling needs natmem (wrong
  `regs.pc`, "opcode fetch from non-existing address" halt). Direct
  access is on for 32-bit PPC Linux; compiled memory access in phase 2
  needs a fault handler first.
- **Smoke test** under `qemu-ppc -cpu e500v2` on the R730
  (`qtest/qrun.sh`, headless, SDL dummy audio): Kickstart 3.1 boots
  through the JIT dispatcher, the benchmark boot block runs to its
  ILLEGAL marker at `00C0D00E`, same as the interpreter. QEMU is far
  too slow for timing; the JIT-on run is slower than the interpreter
  there, as expected while nothing is compiled.
- **Open:** board timing of the phase 1 build (expected: at or a little
  below the interpreter, since there is only dispatch overhead).

### Phase 2 (2026-12-23)

- **Flags** live in cr0/cr1: N = cr0.lt, Z = cr0.eq (record forms),
  V = cr1.gt, C = cr1.eq from XER (OV, CA) via `mfxer; rotlwi 28;
  mtcrf 0x40`. `mcrxr` exists on e500v2 but is slower (board probe:
  addco. 1.7 ns, +mcrxr 9.3 ns, +mfxer/mtcrf 5.9 ns per op). The CR image
  is the interpreter layout for 32-bit PPC (`od-unix/machdep/m68k.h`:
  N 31, Z 29, V 26, C 25), so flags go to memory with one `mfcr`.
  Subtract leaves C inverted (CA = no borrow), handled with
  `flags_carry_inverted` as on ARM. Compound conditions fold into cr7.lt
  with one CR op, so every Bcc is a single `bc`.
- **Handlers:** `jit/arm/compemu_arm.cpp` is reused as generated;
  `gen-tables.py` keeps a handler only when all its mid-level functions
  exist in `compemu_midfunc_ppc*.cpp`, everything else stays NULL and runs
  in the interpreter. Coverage: 3013 of 3052 handlers. Missing: bitfield
  inserts (BFINS), ROXL/ROXR, ORI/ANDI/EORI to CCR.
- **Byte/word ops** run on operands shifted to the top of the register so
  the host flags are the 68k ones; ADDX fills the source's low bits with
  ones so the carry-in at bit 0 reaches the field.
- **Natmem faults:** SIGSEGV/SIGBUS handler decodes the faulting
  `lbz/lhz/lha/lwz/stb/sth/stw` (D- and X-form), emulates it through the
  memory banks, steps over it and invalidates the block, which is then
  recompiled with banked access (ARM64 scheme). 769 MB reserved, PROT_NONE.
- **Spill/reload** use r0 (index register) and r12 as temps, never
  REG_WORK1-3, since midfuncs allocate registers while holding values there.
- **Tests:** `bench/mkselftest.py` builds a boot block that runs 140
  integer instructions over 12 edge-case operand pairs with pseudo-random
  CCR in, folds results and CCR into a checksum and halts on ILLEGAL at
  `$180000 + 2 * (sum & $7fff)`. Interpreter and JIT must halt at the same
  address.
- 644-handler build (branches, LEA/PEA, jumps; no integer ops yet) boots
  to the bench marker at `00C0D00E` under qemu-ppc (1445 s); the
  2877-handler build too (1420 s).
- **Self-test passes** (3016 handlers, qemu-ppc, 68020): interpreter and
  JIT both halt at `001895AE`; also per group of 12 and per instruction for
  the MUL/DIV group. Bugs found by it: (1) division overflow / division
  by zero leave "undefined" N/Z that WinUAE emulates per CPU model
  (`newcpu_common.cpp`), now matched at compile time from
  `currprefs.cpu_model`; (2) DIVL's remainder register must be
  read-modify-write (unchanged on overflow); (3) the interpreter's
  `COPY_CARRY` left V/Z/N bits above X in `regflags.x` with the CR layout,
  but the JIT uses X as a carry-in, so it is masked to 0/1 for PPC.
- Under qemu-ppc the JIT is slower than the interpreter (QEMU retranslates
  every block of generated code); timing needs the board.
- **On the A1222** (e500v2 1.2 GHz, A1200/68020 config, headless): first
  run hit SIGILL on valid code: `__builtin___clear_cache` compiles to a
  bare `blr` for powerpc-linux-gnuspe, and qemu has no icache.
  `flush_cpu_icache` now does dcbst/sync/icbi/isync per 32-byte line.
  After that the self-test halts at `001895AE` with both. Bench loop:
  interpreter 6.27 M instr/s (1M/21M runs), JIT ~90 M instr/s
  (201M run, 19.2-19.7 s against 3.8 s for 1M): about 14x.
- **AmiKit XE on the board (first run):** interpreter (cachesize=0)
  reaches the DOpus loader in ~90 s; with the JIT the screen stays black
  for minutes. Indirect memory access (comp_trust*=indirect) does not
  change it, so natmem and the fault handler are not the cause. With
  `PPCJIT_ALLOW=0000-3fff` (lines 0-3 compiled only) Workbench comes up,
  but very slowly (intuition after ~6 min), so the JIT runs are slower
  than the interpreter rather than hung: suspect constant
  invalidation/recompilation or a flush storm; `/proc/PID/stat` shows
  ~23% system time. Next: count compiles/flushes per second
  (jit_log on flush_icache / compile_block), then bisect 4000-7fff.
  `PPCJIT_ALLOW` / `PPCJIT_DENY` (hex opcode ranges) select what is
  compiled at startup. RTG colours are wrong (amber tint) in both modes:
  big-endian pixel format in the RTG path, separate fix.
