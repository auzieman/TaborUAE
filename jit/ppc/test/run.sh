#!/bin/sh
# Build and check the encoders against GNU objdump (any host with PowerPC binutils).
set -eu
cd "$(dirname "$0")"
cc -I.. -Wall -o /tmp/ppc-codegen-test test_codegen.c
( cd /tmp && /tmp/ppc-codegen-test && mv expected.txt out.bin "$OLDPWD"/ ) 2>/dev/null || /tmp/ppc-codegen-test
powerpc-linux-gnu-objdump -D -b binary -m powerpc -EB out.bin | sed -n '/<.data>:/,$p' | tail -n +2 |
	sed -E 's/^ *[0-9a-f]+:\t([0-9a-f]{2} ){4}\t//; s/[[:space:]]+/ /g; s/ *$//' > got.txt
paste -d'|' expected.txt got.txt | awk -F'|' '{n++; if ($1 != $2) {bad++; printf "MISMATCH want [%s] got [%s]\n", $1, $2}}
	END {printf "%d instructions, %d mismatches\n", n, bad+0; exit bad > 0}'
