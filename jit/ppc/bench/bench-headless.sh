#!/bin/sh
# usage: bench-headless.sh ADF [-s opt=val ...]  - boots the benchmark ADF headless, prints seconds until the ILLEGAL marker.
# Run with bench-1m.adf and bench-21m.adf (mkbench.py 1000000 / 21000000); MIPS = 20e6*7/(t21-t1)/1e6.
# JIT: add -s cachesize=8192 -s cpu_24bit_addressing=false. The marker line (with its PC) is printed too,
# so mkselftest.py disks can be compared between the interpreter and the JIT.
K="$HOME/Documents/FS-UAE/Kickstarts/Kickstart v3.1 rev 40.68 (1993)(Commodore)(A1200)[!].rom"
D=$HOME/.local/opt/winuae-main
ADF=${1:-/tmp/bench-1m.adf}; [ $# -gt 0 ] && shift
t0=$(date +%s.%N)
LD_LIBRARY_PATH=$D $D/winuae -s headless=yes -s chipset=aga -s cpu_model=68020 -s cpu_speed=max -s cpu_compatible=false -s cpu_cycle_exact=false -s cpu_memory_cycle_exact=false -s blitter_cycle_exact=false -s chipmem_size=4 -s "kickstart_rom_file=$K" -s floppy0type=0 -s floppy0=$ADF -s nr_floppies=1 -s sound_output=none "$@" > /tmp/w2.log 2>&1 &
WP=$!; i=0; while [ $i -lt 600 ]; do grep -a -q "Illegal instruction: 4afc" /tmp/w2.log && break; sleep 0.2; i=$((i+1)); done
t1=$(date +%s.%N); kill $WP; sleep 0.5; kill -9 $WP 2>/dev/null
echo "$t0 $t1" | awk "{printf \"marker after %.2f s\n\", \$2-\$1}"
grep -a -o "Illegal instruction: 4afc at [0-9A-F]*" /tmp/w2.log | head -1
