#!/usr/bin/env python3
"""Import an AmiKit XE install for the native (od-unix) WinUAE build.

Replaces AmiKit's Windows/PlayOnLinux installer: takes the distribution
(amikitxe-*.zip, the .msi inside it, an extracted MSI tree, or an existing
Windows install folder), copies the AmiKit drives into DEST and writes a
Linux config translated from AmiKit's own WinUAE config, plus a launcher.

  amikit-import.py SOURCE DEST --rom KICK.ROM [--winuae BIN] [--gfx MB]

Existing drive images in DEST are never overwritten (use --force).
"""
import argparse
import os
import platform
import shutil
import subprocess
import sys
import tempfile
import zipfile

# AmiKit's Windows defaults that cost a slow host for nothing on an RTG
# Workbench (A1222 / e500v2): exact blitter timing, per-line collision
# checks, the costliest sound filter, line doubling on the CPU.
TUNED = {"immediate_blits": "true", "collision_level": "none",
         "sound_interpol": "none", "gfx_linemode": "none"}

# Preloaded when present (tabor-game-tuning): line-prefetching memcpy for
# Mesa's uploads, sqrt without fenv syscalls for the FPU emulation.
PRELOAD = ("/usr/lib/tabor-games/libfastcopy.so", "/usr/lib/tabor-games/libfastsqrt.so")

# Lines from the Windows config that only make sense on that host.
DROP_PREFIXES = ("win32.", "input.", "uaehf", "joyportfriendlyname",
                 "joyportname", "gfx_display", "gfx_api", "sound_device")


def find_root(path):
    """Directory holding AmiKit/AmiKit.hdf (and normally WinUAE/)."""
    for d, _subdirs, files in os.walk(path):
        if os.path.basename(d) == "AmiKit" and "AmiKit.hdf" in files:
            return os.path.dirname(d)
    return None


def unpack(source, tmp):
    """Return an AmiKit root directory for SOURCE, unpacking into tmp."""
    if os.path.isdir(source):
        return find_root(source)
    msi = source
    if zipfile.is_zipfile(source):
        with zipfile.ZipFile(source) as z:
            msis = [n for n in z.namelist() if n.lower().endswith(".msi")]
            if not msis:
                z.extractall(tmp)
                return find_root(tmp)
            msi = z.extract(msis[0], tmp)
    if not shutil.which("msiextract"):
        sys.exit("msiextract not found (install msitools)")
    out = os.path.join(tmp, "msi")
    os.makedirs(out)
    subprocess.run(["msiextract", "-C", out, msi], check=True,
                   stdout=subprocess.DEVNULL)
    return find_root(out)


def winpath(value, root):
    """..\\X\\Y (relative to the WinUAE dir) -> absolute path under root."""
    v = value.replace("\\\\", "\\").replace("\\", "/")
    if v.startswith("../"):
        return os.path.join(root, v[3:])
    if v.startswith("./"):
        return os.path.join(root, "WinUAE", v[2:])
    return v


def translate(lines, dest, rom, gfx_max):
    out = ["; Imported from AmiKit's WinUAE config by tools/amikit-import.py",
           "use_gui=no",
           "; sleep when Workbench is idle (Exec STOP) instead of spinning a core",
           "cpu_idle=90"]
    for raw in lines:
        line = raw.rstrip("\r\n")
        if not line or line.startswith(";") or "=" not in line:
            continue
        key, val = line.split("=", 1)
        if key.startswith(DROP_PREFIXES) or key == "use_gui":
            continue
        if key == "kickstart_rom_file":
            val = rom
        elif key == "kickstart_rom_file_id":
            continue
        elif key == "hardfile2":
            # rw,AK0:path,secs,surf,res,blk,bootpri,fs,ctrl
            f = val.split(",")
            dev, path = f[1].split(":", 1)
            f[1] = dev + ":" + winpath(path, dest)
            val = ",".join(f)
        elif key == "filesystem2":
            # rw,DEV:VOLUME:path,bootpri
            f = val.split(",")
            dev, vol, path = f[1].split(":", 2)
            f[1] = ":".join((dev, vol, winpath(path, dest)))
            val = ",".join(f)
        elif key == "cpu_throttle" and val.startswith("-"):
            # AmiKit ships -300: with cpu_speed=max that gives the CPU only
            # 70% of each frame (custom.cpp vsync wait). Use the whole frame.
            out.append("; cpu_throttle %s raised to 0 (full CPU budget)" % val)
            val = "0"
        elif key in TUNED and val != TUNED[key]:
            out.append("; %s %s changed to %s (slow host)" % (key, val, TUNED[key]))
            val = TUNED[key]
        elif key == "gfxcard_size" and gfx_max and int(val) > gfx_max:
            out.append("; gfxcard_size %s lowered to %d (JIT address window)"
                       % (val, gfx_max))
            val = str(gfx_max)
        out.append(key + "=" + val)
    return out


def copy_tree(src, dst, force):
    if not os.path.isdir(src):
        return
    for d, _subdirs, files in os.walk(src):
        rel = os.path.relpath(d, src)
        os.makedirs(os.path.join(dst, rel), exist_ok=True)
        for name in files:
            s = os.path.join(d, name)
            t = os.path.join(dst, rel, name)
            if os.path.exists(t) and not force:
                print("keep  ", t)
                continue
            shutil.copy2(s, t)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("source")
    ap.add_argument("dest")
    ap.add_argument("--rom", required=True, help="Kickstart 3.1 (A1200) ROM")
    ap.add_argument("--winuae", default=shutil.which("taboruae") or "winuae",
                    help="emulator binary (default: the packaged taboruae if installed)")
    ap.add_argument("--gfx", type=int, default=None,
                    help="max RTG MB (default 128 on 32-bit PowerPC)")
    ap.add_argument("--force", action="store_true",
                    help="overwrite existing files in DEST")
    a = ap.parse_args()

    gfx_max = a.gfx
    if gfx_max is None and platform.machine() in ("ppc", "powerpc"):
        gfx_max = 128
    dest = os.path.abspath(a.dest)
    rom = os.path.abspath(a.rom)
    if not os.path.isfile(rom):
        sys.exit("ROM not found: " + rom)

    with tempfile.TemporaryDirectory(dir=os.path.dirname(dest) or ".") as tmp:
        root = unpack(os.path.abspath(a.source), tmp)
        if not root:
            sys.exit("no AmiKit/AmiKit.hdf found in " + a.source)
        print("source", root)
        copy_tree(os.path.join(root, "AmiKit"), os.path.join(dest, "AmiKit"),
                  a.force)
        cfg = os.path.join(root, "WinUAE", "Configurations", "AmiKit.uae")
        with open(cfg, encoding="latin-1") as f:
            lines = f.readlines()

    out = translate(lines, dest, rom, gfx_max)
    uae = os.path.join(dest, "AmiKit.uae")
    with open(uae, "w") as f:
        f.write("\n".join(out) + "\n")
    print("config", uae)

    extra = " -nomt" if platform.machine() in ("ppc", "powerpc") else ""
    # AmiKit hands host files to winlaunch relative to WinUAE's directory
    # (../AmiKit/RabbitHole/T/...): run from an equivalent one.
    preload = ":".join(p for p in PRELOAD if os.path.exists(p))
    env = "env " + ("LD_PRELOAD=%s " % preload if preload else "")
    if os.path.exists("/usr/lib/tabor-games"):
        # A1222: threaded Gallium + glthread, which needs Mesa +tc3 or later
        env += "GALLIUM_THREAD=1 mesa_glthread=true "
    workdir = os.path.join(dest, "WinUAE")
    os.makedirs(workdir, exist_ok=True)
    launcher = os.path.join(dest, "amikit")
    with open(launcher, "w") as f:
        f.write('#!/bin/sh\n# AmiKit XE on the native build. Log: /tmp/amikit.log\n'
                'cd "%s" || exit 1\n'
                'exec %s%s -f "%s"%s "$@" > /tmp/amikit.log 2>&1\n'
                % (workdir, env, a.winuae, uae, extra))
    os.chmod(launcher, 0o755)
    print("launcher", launcher)


if __name__ == "__main__":
    main()
