#!/usr/bin/env python3
"""Bootable 68k self-test ADF: JIT against interpreter, differentially.

The boot block runs ~100 integer instructions (all sizes, flags-heavy
edge cases) over a table of operand pairs. Before each instruction a fold
routine loads the CCR from the running checksum (so X/N/Z/V/C vary), and
after it folds D0, D1, D3 and the resulting CCR into the checksum D7.
At the end it fills 64 KB at $180000 with ILLEGAL and jumps to
$180000 + 2 * (D7 & $7FFF), so UAE's "Illegal instruction: 4afc at ..."
log line carries 15 bits of the checksum. Run once with cachesize=0 and
once with the JIT: the two addresses must match.

    usage: mkselftest.py [--mem] OUT.adf [GROUP NGROUPS]

--mem tests memory operands, address-register forms, bitfields and
immediates instead (buffer at $100000; too big for one boot block, so
always give GROUP NGROUPS, e.g. 0 3, 1 3, 2 3).

With GROUP/NGROUPS only that slice of the instruction list is tested
(for finding which instruction differs).
"""
import struct
import sys

PAIRS = [
    (0x00000000, 0x00000001),
    (0x00000001, 0xFFFFFFFF),
    (0x7FFFFFFF, 0x00000001),
    (0x80000000, 0xFFFFFFFF),
    (0x0000007F, 0x00000080),
    (0x000000FF, 0x00010021),   # shift count 33
    (0x00007FFF, 0x80008000),   # shift count 0
    (0x0000FFFF, 0x7FFF0001),
    (0x12345678, 0x12340007),
    (0xFFFF8000, 0x0000003F),   # shift count 63
    (0x80000001, 0x00000020),   # shift count 32
    (0xDEADBEEF, 0xFFFF8003),
]

SZ = {"b": 0, "w": 1, "l": 2}


def ops():
    """(name, words) for each instruction under test: d0 op d1 -> d0."""
    out = []
    for s, ss in SZ.items():
        out += [
            ("add." + s, [0xD001 | ss << 6]),
            ("sub." + s, [0x9001 | ss << 6]),
            ("and." + s, [0xC001 | ss << 6]),
            ("or." + s, [0x8001 | ss << 6]),
            ("eor." + s, [0xB300 | ss << 6]),
            ("cmp." + s, [0xB001 | ss << 6]),
            ("addx." + s, [0xD101 | ss << 6]),
            ("subx." + s, [0x9101 | ss << 6]),
            ("neg." + s, [0x4400 | ss << 6]),
            ("negx." + s, [0x4000 | ss << 6]),
            ("not." + s, [0x4600 | ss << 6]),
            ("tst." + s, [0x4A00 | ss << 6]),
            ("move." + s, [{0: 0x1001, 1: 0x3001, 2: 0x2001}[ss]]),
        ]
        # shifts/rotates by d1: 1110 001 d ss 1 tt 000
        for tt, tn in ((0, "as"), (1, "ls"), (3, "ro")):
            for d, dn in ((1, "l"), (0, "r")):
                out.append(("%s%s.%s d1" % (tn, dn, s),
                            [0xE000 | 1 << 9 | d << 8 | ss << 6 | 1 << 5 | tt << 3]))
    # shifts/rotates by immediate 1 and 8 (ccc = 0)
    for cnt in (1, 0):
        for tt in (0, 1, 3):
            for d in (1, 0):
                for ss in (0, 2):
                    out.append(("shift#%d" % (cnt or 8),
                                [0xE000 | cnt << 9 | d << 8 | ss << 6 | tt << 3]))
    out += [
        ("ext.w", [0x4880]), ("ext.l", [0x48C0]), ("extb.l", [0x49C0]),
        ("swap", [0x4840]),
        ("mulu.w", [0xC0C1]), ("muls.w", [0xC1C1]),
        ("divu.w", [0x80C1]), ("divs.w", [0x81C1]),
        ("mulu.l", [0x4C01, 0x0000]), ("muls.l", [0x4C01, 0x0800]),
        ("mulu.l 64", [0x4C01, 0x0403]), ("muls.l 64", [0x4C01, 0x0C03]),
        ("divul.l", [0x4C41, 0x0003]), ("divsl.l", [0x4C41, 0x0803]),
        ("btst", [0x0300]), ("bchg", [0x0340]), ("bclr", [0x0380]), ("bset", [0x03C0]),
        # address register arithmetic, result back in d0
        ("cmpa.w", [0x2640, 0xB6C1]), ("cmpa.l", [0x2640, 0xB7C1]),
        ("adda.w", [0x2640, 0xD6C1, 0x200B]), ("suba.l", [0x2640, 0x97C1, 0x200B]),
        # movem both ways: swaps d0 and d1
        ("movem store", [0x48E7, 0xC000, 0x221F, 0x201F]),
        ("movem load", [0x2F00, 0x2F01, 0x4CDF, 0x0003]),
    ]
    for cc in range(16):
        out.append(("s%d" % cc, [0x50C0 | cc << 8]))
    for cc in range(2, 16):                     # bcc.s +2 ; addq.l #1,d0
        out.append(("b%d" % cc, [0x6002 | cc << 8, 0x5280]))
    for cc in (1, 2, 6, 7, 12):                 # dbcc d1,next
        out.append(("db%d" % cc, [0x50C9 | cc << 8, 0x0002]))
    return out


def mem_ops():
    """Memory operands and address-register forms. Before each one the
    fold routine sets a0 = a1 = buffer, (a1) = d4, 4(a1) = d5, a3 = d5,
    d3 = d4; it folds (a1), 4(a1), a0 and a3 afterwards."""
    L8 = [0x41E8, 0x0008]                   # lea 8(a0),a0
    return [
        ("add.l (a0),d0", [0xD090]), ("add.l d0,(a0)", [0xD190]),
        ("add.w d1,(a0)+", [0xD358]), ("add.l 4(a0),d0", [0xD0A8, 4]),
        ("sub.b d1,4(a0)", [0x9328, 4]), ("and.w (a0)+,d0", [0xC058]),
        ("or.l d1,(a0)", [0x8390]), ("eor.w d1,4(a0)", [0xB368, 4]),
        ("cmp.l (a0)+,d0", [0xB098]), ("cmpm.l (a0)+,(a0)+", [0xB188]),
        ("add.l idx", [0x7604, 0xD0B0, 0x3800]),        # moveq #4,d3; add.l 0(a0,d3.l),d0
        ("add.l idx*2", [0x7602, 0xD0B0, 0x3A00]),      # 0(a0,d3.l*2)
        ("move.w idx.w*4", [0x7601, 0x3030, 0x3400]),   # move.w 0(a0,d3.w*4),d0
        ("addq.l (a0)", [0x5290]), ("subq.w 4(a0)", [0x5768, 4]),
        ("addq.w a0", [0x5248]), ("subq.l a3", [0x518B]), ("subq.w a3", [0x534B]),
        ("st (a0)", [0x50D0]), ("sne 4(a0)", [0x56E8, 4]), ("scs (a0)+", [0x55D8]),
        ("tst.l (a0)+", [0x4A98]), ("tst.b 4(a0)", [0x4A28, 4]),
        ("clr.w (a0)", [0x4250]), ("clr.l (a0)+", [0x4298]),
        ("neg.l (a0)", [0x4490]), ("not.b 4(a0)", [0x4628, 4]),
        ("negx.w (a0)", [0x4050]),
        ("cmpa.w (a0),a3", [0xB6D0]), ("adda.w (a0),a3", [0xD6D0]),
        ("suba.l 4(a0),a3", [0x97E8, 4]), ("adda.l d1,a3", [0xD7C1]),
        ("cmpa.l a3,a0", [0xB1CB]),
        ("lea idx", [0x47F0, 0x3004]), ("lea d16", [0x47E8, 0x7FF0]),
        ("pea", [0x4850, 0x265F]),                      # pea (a0); move.l (sp)+,a3
        ("move.l (a0),d0", [0x2010]), ("move.w d1,(a0)+", [0x30C1]),
        ("move.b 4(a0),(a0)", [0x10A8, 4]), ("move.l (a0)+,(a0)+", [0x20D8]),
        ("movea.w (a0),a3", [0x3650]), ("movea.l 4(a0),a3", [0x2668, 4]),
        ("move.l -(a0)", L8 + [0x2020]),
        ("move.l d0,-(a0)", L8 + [0x2100]),
        ("movem.w (a0),d0/d1", [0x4C90, 0x0003]),
        ("movem.l (a0)+,d0/d1", [0x4CD8, 0x0003]),
        ("movem.l d0/d1,(a0)", [0x48D0, 0x0003]),
        ("movem.l d0/d1,-(a0)", L8 + [0x48E0, 0xC000]),
        ("movem.w d1/a3,4(a0)", [0x48A8, 0x0802, 4]),
        ("link/unlk", [0x4E53, 0xFFF8, 0x2741, 0xFFFC, 0x202B, 0xFFFC, 0x4E5B]),
        ("mulu.w (a0),d0", [0xC0D0]), ("muls.w 6(a0),d1", [0xC3E8, 6]),
        ("divu.w 6(a0),d0", [0x80E8, 6]),
        ("mulu.l (a0),d0", [0x4C10, 0x0000]), ("muls.l 4(a0),d3:d0", [0x4C28, 0x0C03, 4]),
        ("btst #3,(a0)", [0x0810, 3]), ("bset d1,(a0)", [0x03D0]),
        ("bchg #9,4(a0)", [0x0868, 9, 4]), ("bclr d0,(a0)+", [0x0198]),
        ("btst #33,d0", [0x0800, 33]), ("bset #31,d1", [0x08C1, 31]),
        ("asl.w (a0)", [0xE1D0]), ("lsr.w 4(a0)", [0xE2E8, 4]),
        ("ror.w (a0)", [0xE6D0]), ("asr.w (a0)+", [0xE0D8]), ("rol.w (a0)", [0xE7D0]),
        ("addx.l -(a0),-(a0)", L8 + [0xD188]), ("subx.w -(a0),-(a0)", L8 + [0x9148]),
        ("addx.b d1,d0", [0xD101]),
        ("bfextu d0{4:12},d3", [0xE9C0, 0x310C]), ("bfexts d0{d1:8},d3", [0xEBC0, 0x3848]),
        ("bfffo d1{0:32},d3", [0xEDC1, 0x3000]), ("bftst d0{28:8}", [0xE8C0, 0x0708]),
        ("bfchg d0{30:4}", [0xEAC0, 0x0784]), ("bfclr d1{d3:5}", [0xECC1, 0x08C5]),
        ("bfset d0{1:1}", [0xEEC0, 0x0041]),
        ("bfextu (a0){12:16},d3", [0xE9D0, 0x3310]), ("bfexts 4(a0){3:7},d0", [0xEBE8, 0x00C7, 4]),
        ("bfchg (a0){5:9}", [0xEAD0, 0x0149]), ("bfffo (a0){5:20},d3", [0xEDD0, 0x3154]),
        ("exg d0,d1", [0xC141]), ("exg d1,a3", [0xC38B]), ("exg a0,a3", [0xC14B]),
        ("moveq", [0x70FF]),
        ("cmpi.l", [0x0C80, 0x8000, 0x0000]), ("addi.w", [0x0640, 0x7FFF]),
        ("subi.l", [0x0480, 0x0000, 0x0001]), ("andi.b", [0x0200, 0x00F0]),
        ("ori.w (a0)", [0x0050, 0x8001]), ("eori.l (a0)", [0x0A90, 0xFFFF, 0x0000]),
        ("cmpi.b 4(a0)", [0x0C28, 0x007F, 4]), ("addi.l (a0)+", [0x0698, 0x7FFF, 0xFFFF]),
        ("subi.w 4(a0)", [0x0468, 0x8000, 4]),
        ("tst.w a3", [0x4A4B]), ("cmp.w a3,d0", [0xB04B]),
        ("bra.w", [0x6000, 0x0004, 0x5280]), ("bne.w", [0x6600, 0x0004, 0x5280]),
        ("bcs.l", [0x65FF, 0x0000, 0x0006, 0x5280]),
        ("dbra mem loop", [0x7202, 0x5290, 0x51C9, 0xFFFC]),  # moveq #2,d1; addq.l #1,(a0); dbf d1
    ]


FOLD = [
    0x42C2,     # move ccr,d2
    0xB187,     # eor.l  d0,d7
    0xEB9F,     # rol.l  #5,d7
    0xDE82,     # add.l  d2,d7
    0xB387,     # eor.l  d1,d7
    0xDE83,     # add.l  d3,d7
    0x2004,     # move.l d4,d0
    0x2205,     # move.l d5,d1
    0x2604,     # move.l d4,d3
    0x44C7,     # move   d7,ccr
    0x4E75,     # rts
]


FOLD_MEM = [
    0x42C2,     # move ccr,d2
    0xB187,     # eor.l  d0,d7
    0xEB9F,     # rol.l  #5,d7
    0xDE82,     # add.l  d2,d7
    0xB387,     # eor.l  d1,d7
    0xDE83,     # add.l  d3,d7
    0xDE88,     # add.l  a0,d7
    0xE79F,     # rol.l  #3,d7
    0xDE8B,     # add.l  a3,d7
    0x2411,     # move.l (a1),d2
    0xB587,     # eor.l  d2,d7
    0x2429, 4,  # move.l 4(a1),d2
    0xDE82,     # add.l  d2,d7
    0xEB9F,     # rol.l  #5,d7
    0x2004,     # move.l d4,d0
    0x2205,     # move.l d5,d1
    0x2604,     # move.l d4,d3
    0x2049,     # move.l a1,a0
    0x2645,     # move.l d5,a3
    0x2284,     # move.l d4,(a1)
    0x2345, 4,  # move.l d5,4(a1)
    0x44C7,     # move   d7,ccr
    0x4E75,     # rts
]


def main():
    args = sys.argv[1:]
    mem = "--mem" in args
    if mem:
        args.remove("--mem")
    out = args[0]
    sel = mem_ops() if mem else ops()
    fold = FOLD_MEM if mem else FOLD
    if len(args) > 2:
        g, n = int(args[1]), int(args[2])
        k = (len(sel) + n - 1) // n
        sel = sel[g * k:(g + 1) * k]
    base = 12                                   # boot block code offset
    w = []

    def here():
        return base + 2 * len(w)

    w += [0x6000, 0]                            # bra.w main
    fold_at = here()
    w += fold
    main_at = here()
    w[1] = main_at - (base + 2)
    w += [0x7E00]                               # moveq #0,d7
    if mem:
        w += [0x43F9, 0x0010, 0x0000]           # lea $100000,a1
    w += [0x49FA, 0]                            # lea fold(pc),a4
    w[-1] = (fold_at - (here() - 2)) & 0xFFFF
    w += [0x45FA, 0]                            # lea table(pc),a2 (patched)
    table_fix = len(w) - 1
    table_ref = here() - 2
    w += [0x7C00 | (len(PAIRS) - 1)]            # moveq #n-1,d6
    loop_at = here()
    w += [0x281A, 0x2A1A, 0x4E94]               # move.l (a2)+,d4 / (a2)+,d5 / jsr (a4)
    for _, words in sel:
        w += words + [0x4E94]
    w += [0x51CE, 0]                            # dbf d6,loop
    w[-1] = (loop_at - (here() - 2)) & 0xFFFF
    w += [0x41F9, 0x0018, 0x0000]               # lea $180000,a0
    w += [0x323C, 0x7FFF]                       # move.w #$7fff,d1
    fill_at = here()
    w += [0x30FC, 0x4AFC]                       # move.w #$4afc,(a0)+
    w += [0x51C9, 0]                            # dbf d1,fill
    w[-1] = (fill_at - (here() - 2)) & 0xFFFF
    w += [0x41F9, 0x0018, 0x0000]               # lea $180000,a0
    w += [0x0287, 0x0000, 0x7FFF]               # and.l #$7fff,d7
    w += [0xDE87]                               # add.l d7,d7
    w += [0x4EF0, 0x7800]                       # jmp 0(a0,d7.l)
    w[table_fix] = (here() - table_ref) & 0xFFFF
    for a, b in PAIRS:
        w += [a >> 16, a & 0xFFFF, b >> 16, b & 0xFFFF]

    code = struct.pack(">%dH" % len(w), *w)
    assert base + len(code) <= 1024, "boot block too big: %d" % (base + len(code))
    boot = bytearray(1024)
    boot[0:4] = b"DOS\0"
    struct.pack_into(">I", boot, 8, 880)
    boot[base:base + len(code)] = code
    total = 0
    for (v,) in struct.iter_unpack(">I", boot):
        total += v
        if total > 0xFFFFFFFF:
            total = (total + 1) & 0xFFFFFFFF
    struct.pack_into(">I", boot, 4, ~total & 0xFFFFFFFF)
    open(out, "wb").write(bytes(boot) + bytes(901120 - 1024))
    print("%d instructions under test (%s .. %s), boot block %d bytes"
          % (len(sel), sel[0][0], sel[-1][0], base + len(code)))


if __name__ == "__main__":
    main()
