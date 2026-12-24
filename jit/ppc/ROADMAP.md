# Tabor UAE roadmap (od-unix + PowerPC JIT)

Goal: the WinUAE core as a native daily-driver emulator on PowerPC — Linux
on the A1222 first, AmigaOS 4 next — that opens AmiKit and Amiga Forever
content directly, without Wine/Bottles or the Windows RetroPlatform player.

## State (2026-12-23)

- Big-endian od-unix build runs on the A1222 (memory access e656ab86e,
  GL texture colours a6f549d4f).
- PowerPC integer JIT: self-test matches the interpreter on hardware,
  ~90 M instr/s on the bench loop (14x). AmiKit boots without the JIT but
  is much slower with it: open bug, see PLAN.md.
- AmiKit XE runs from a hand-converted copy of AmiKit's own WinUAE config.

## Track A: daily driver on Linux

1. JIT slowdown under AmiKit (flush/recompile storm suspected); then the
   remaining opcodes (BFINS, ROXL/ROXR) and the SPE FPU JIT (phase 4).
2. Fullscreen/window hotkey and a retitled window for the A1222 launchers.
3. Qt launcher: `od-unix/qt` is an existing ~22k-line configuration UI
   (launcher, config editor, mounts, round-trip tests), built when
   `WINUAE_UNIX_WITH_QT_UI` finds Qt5/Qt6 Widgets. The board has no Qt
   yet: build qtbase for powerpcspe (check Uncle Bob / X5000 mirror
   first), add it to the sysroot, turn the option on.
4. Importers, so content opens unmodified:
   - WinUAE `.uae` (AmiKit ships these): Windows-style relative paths
     (`..\ROMs\kick.rom`) resolved against the config's directory.
   - Amiga Forever `.rp9` (258 titles in the laptop's Bottles copy): zip
     with `rp9-manifest.xml` + media; the core already reads files from
     `.rp9` zips (zfile.cpp), the manifest -> prefs translation is new.
   - Old FS-UAE `.fs-uae` configs (the existing A1222 launchers).
5. AmiKit host tunnel ("RabbitHole"): AmiKit's `C:winlaunch` starts host
   programs through a faked native library (`winlaunch.alib`, `_launch` ->
   ShellExecuteA) that only exists in od-win32/ahidsound_dsonly.cpp. Port
   it to od-unix: URLs/documents -> xdg-open, program names (firefox,
   chrome, vlc, notepad, libreoffice) -> a small Linux mapping table,
   spawned detached. RabbitHole T/WinPath and T/AFOnlinePath must point at
   host folders (they hold `WinDH_C:...` paths for Windows' auto-mounted
   C: drive; Amiga Forever's "Amiga Files" is reached that way).
6. AmiKit boot: AmiKit = Kickstart 3.1 + AmigaOS 3.9 BB2 ROM modules
   (LoadModule ROMUPDATE, then a reboot) + AfA_OS + patches. AfA_OS
   TrueType font rendering is ~37 s of the boot (FPU-bound: FPU JIT helps).
   Try Amiga Forever's amiga-os-3x0.rom (+ rom.key) to skip the reboot.
   AmiKit's own image (AmiKit.hdf = VHD, SFS partition) boots directly.
7. Same build on the laptop (x86_64 already has the upstream JIT) to
   replace Bottles for AmiKit there.
8. Offer the BE, PPC JIT and importer work upstream (FS-UAE main).

## Track B: AmigaOS 4 port

Toolchain is ready on the R730: Docker image `walkero/amigagccondocker`
(6e389d693295) has ppc-amigaos-gcc 13.5 (adtools), clib4 and newlib,
SDL3 3.4 (+gfx/image/ttf) and Qt6 under /qt6-amiga. (f6c88b3bf08a is the
gcc 6.4 variant: too old for this code base.)

All the big-endian work carries over unchanged (AmigaOS 4 is PPC BE). The
integer JIT uses only integer/CR instructions, so it runs on every OS4 CPU
(G3/G4 Pegasos/AmigaOne, 440/460 Sam, e5500 X5000, e500v2 A1222); only
the FPU JIT splits into SPE (A1222) and classic FPU (everything else).

Platform work, in order:
1. Build: CMake toolchain file for ppc-amigaos + clib4 (POSIX threads,
   files, sockets); stub or port od-unix pieces that are Linux-only
   (ioctl CD/SCSI, pcap, dlopen plugins).
2. Interpreter first (cachesize=0): SDL3 window, AHI audio via SDL3,
   input. Display: od-unix's GL shader path (GLSL 1.20) has no OS4
   equivalent (MiniGL is fixed-function, ogles2 is GLES2), so use the
   SDL renderer path there.
3. JIT without natmem: code memory from AllocVecTags(MEMF_EXECUTABLE),
   memory accesses through the banks (comp_trust*=indirect). No signals
   for the fault handler needed in this mode.
4. Natmem later: one large AllocVecTags block for the Amiga address map
   plus a task trap handler (ExceptionContext) doing what the Linux
   SIGSEGV handler does.
5. Test on Peggy (AmigaOS 4.1 Pegasos II QEMU guest on the R730, FTP +
   serial shell) for integration, real hardware for timing.

## Order

A1 (JIT slowdown) -> A4 `.uae` paths -> A4 `.rp9` -> A3 Qt launcher ->
B1-B3 (OS4 interpreter, then JIT) -> A1 FPU JIT -> B4 -> upstream.
