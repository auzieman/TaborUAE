#!/usr/bin/env python3
"""Bootable 68k benchmark ADF for UAE CPU-speed measurements.

The boot block runs N iterations of a fixed 7-instruction loop (add, eor,
rotate, stack push/pop, subq, bne), then executes ILLEGAL, which UAE logs
("Illegal instruction: 4afc at ..."). Two runs with different N cancel the
Kickstart boot time: (t2 - t1) / ((N2 - N1) * 7) is the time per emulated
instruction.   usage: mkbench.py ITERATIONS OUT.adf
"""
import struct, sys

n, out = int(sys.argv[1]), sys.argv[2]
code = struct.pack(">HI", 0x203C, n)          # move.l #n,d0
code += bytes.fromhex("7201 7400 7600".replace(" ", ""))   # moveq #1,d1 / #0,d2 / #0,d3
loop = (
    "D481"   # add.l  d1,d2
    "B583"   # eor.l  d2,d3
    "E79B"   # rol.l  #3,d3
    "2F03"   # move.l d3,-(a7)
    "281F"   # move.l (a7)+,d4
    "5380"   # subq.l #1,d0
    "66F2"   # bne.s  loop
)
code += bytes.fromhex(loop) + bytes.fromhex("4AFC60FE")   # illegal, bra.s *
boot = bytearray(1024)
boot[0:4] = b"DOS\0"
struct.pack_into(">I", boot, 8, 880)
boot[12:12 + len(code)] = code
total = 0
for (v,) in struct.iter_unpack(">I", boot):
    total += v
    if total > 0xFFFFFFFF:
        total = (total + 1) & 0xFFFFFFFF
struct.pack_into(">I", boot, 4, ~total & 0xFFFFFFFF)
open(out, "wb").write(bytes(boot) + bytes(901120 - 1024))
