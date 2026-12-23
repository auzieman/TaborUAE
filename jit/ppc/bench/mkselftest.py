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

    usage: mkselftest.py OUT.adf [GROUP NGROUPS]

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


def main():
    out = sys.argv[1]
    sel = ops()
    if len(sys.argv) > 3:
        g, n = int(sys.argv[2]), int(sys.argv[3])
        k = (len(sel) + n - 1) // n
        sel = sel[g * k:(g + 1) * k]
    base = 12                                   # boot block code offset
    w = []

    def here():
        return base + 2 * len(w)

    w += [0x6000, 0]                            # bra.w main
    fold_at = here()
    w += FOLD
    main_at = here()
    w[1] = main_at - (base + 2)
    w += [0x7E00]                               # moveq #0,d7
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
