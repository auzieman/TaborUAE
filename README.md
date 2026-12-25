# TaborUAE

TaborUAE is a fork of [WinUAE](https://github.com/tonioni/WinUAE) for Linux
and other non-Windows hosts, built on the FS-UAE main tree and its Unix
(`od-unix`) port. It runs the WinUAE core natively, without Wine, and aims to
open AmiKit and Amiga Forever content directly.

It started on the [A1222 "Tabor"](https://www.a-eon.com/) (PowerPC e500v2,
big-endian) and runs on x86_64 Linux as well.

![AmiKit X running AmiKit Live Update in TaborUAE on the A1222, captured from the board's HDMI output](docs/screenshots/taboruae-amikit-live-update-a1222.png)

## What is new here

- Big-endian host support (memory access, RTG and GL texture formats).
- A PowerPC JIT for the 68k CPU (`jit/ppc`, 32-bit big-endian; integer core
  done, FPU JIT planned). See `jit/ppc/PLAN.md` and `jit/ppc/ROADMAP.md`.
- RTG and display work: dirty-row RTG rendering, partial GL uploads, present
  skipping for idle screens.
- `tools/amikit-import.py`: sets up an AmiKit XE install from the
  distribution you bought (zip, MSI or an existing Windows install) and
  writes a native config and launcher. No Windows installer or Wine.
- Builds on musl (Alpine) as well as glibc.

## You bring the content

TaborUAE contains no Kickstart ROMs, AmigaOS, AmiKit or Amiga Forever files.
Use your own copies; the importer only points the emulator at them.

## Building

CMake, SDL3 and (for the configuration UI) Qt 6. See
[README_unix.md](README_unix.md).

## Status

Work in progress. AmiKit XE boots on the A1222 with the PowerPC JIT and on
x86_64 Linux with the x86 JIT. Known issue under investigation: RTG
Workbench screens can show missing rows after a screen mode switch.

On the A1222 (December 2026):

- **AmiKit is the target.** `amikit-import.py` writes slow-host settings:
  immediate blits, no sprite collisions, no sound interpolation, single
  lines. The generated launcher preloads the Tabor `libfastcopy` (a
  prefetching memcpy) and `libfastsqrt` when they are installed.
- **Games are not there yet.** WinUAE's cycle-exact chipset costs too much
  on a 1.2 GHz e500v2: a busy in-game frame of an AGA title runs at about a
  quarter of full speed. Tabor Linux keeps E-UAE and FS-UAE for games for
  now.
- **Hotkeys.** F12 is a held modifier, and a tap of F12 opens the GUI.
  F12+PgDn and F12+PgUp step DF0 through the configured disk list, which
  also works for zipped ADFs. F12+S toggles fullscreen and F12+Q quits.

## Credits and license

WinUAE is by Toni Wilen and contributors; UAE by Bernd Schmidt and many
others; FS-UAE and the shared tree by Frode Solheim; plus the authors of the
Unix port. TaborUAE changes are by auzieman and contributors.

Licensed under the GNU General Public License version 2, see
[COPYING](COPYING).

---

# FS-UAE

See [od-fs/README.md](od-fs/README.md) for the full FS-UAE README file.

The FS-UAE repository is now a superset of the
[WinUAE](https://github.com/tonioni/WinUAE) repository. This makes it easier to
merge/compare code, and also build both FS-UAE and WinUAE test builds from the
same shared code base.

The original README.md from the WinUAE repository follows:

---

Optional GDB debugging is described in
[the shared debugging guide](README_unix.md#gdb-debugging).

1) Requirements: Windows 7 32-bit/64-bit or newer.

2) Visual Studio 2017 Community with the following feature:
	"Desktop Development with C++" with follow option:
	-"Support Windows XP for C++"
	-"Windows 8.1 SDK UCRT SDK"
	-"Windows 10 SDK 10.0.17763.0"

3) Download and Install the Windows Driver Kit (WDK). 16299 (1709) or newer.
		
	Download Link -> https://docs.microsoft.com/en-us/windows-hardware/drivers/other-wdk-downloads
	
4) Download the zip packages include and lib "winuaeinclibs.zip" and create the directory "c:\dev" and extract all. When finished you have "c:\dev\include" and \"c:\dev\lib" 
	 	 
	Download Link -> https://download.abime.net/winuae/files/b/winuaeinclibs.zip
		
5) Download WinUAE source packages and extract all (anywhere you want).

	Download Link -> https://github.com/tonioni/WinUAE/archive/<version>.zip
	or (preferably) use git client.

6) Download the zip package aros.rom.cpp.zip and extract into WinUAE source directory.

	Download Link -> https://download.abime.net/winuae/files/b/aros.rom.cpp.zip	
				
7) Download and Install Nasm (Assembler Compiler) and put it in PATH

	https://www.nasm.us/

8) In Visual Studio click on "File"->"Open"->"Project/Solution" select the folder <source directory>\od-win32\winuae_msvc15\winuae_msvc.sln (Ignore error message "Unsupported" and click ok)

9) In The solution 'winuae_msvc' you can unload or delete the following projects (and all others not needed in step 12):
	-uaeunp
	-consolewrapper
	-decompess
	-fdrawcmd
	-ipctester
	-resourcedll
	-singlefilehelper
	-wix

10) Change to 32-bit Release mode.

11) Build following projects in following order:
	build68k
	genlinetoscr
	genblitter
	gencpu
	gencomp
	prowizard
	unpackers
		
12) Switch to Test (debug build) or FullRelease (full optimized) and select either 32-bit or 64-bit. Compile.

Finished. In "D:\Amiga\" you find winuae.exe and winuae64.exe
