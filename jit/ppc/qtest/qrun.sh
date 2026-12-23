#!/bin/sh
# usage: [TAG=name] qrun.sh ADF CACHESIZE_KB [extra -s opts...]  - headless bench under qemu-ppc (e500v2); log qtest/run-TAG.log
B=/srv/data1/tabor-build/fsuae-jit
Q=$B/qtest
ADF=$1; CS=$2; shift 2
export HOME=$Q SDL_AUDIO_DRIVER=dummy SDL_VIDEO_DRIVER=offscreen PULSE_SERVER=none
t0=$(date +%s.%N)
QEMU_LD_PREFIX=$B/sysroot LD_LIBRARY_PATH=$B/prefix/lib:$B/sysroot/usr/lib/powerpc-linux-gnuspe \
timeout ${QTIMEOUT:-4000} qemu-ppc -cpu e500v2 $B/build/winuae -s headless=yes -s chipset=aga -s cpu_model=68020 \
 -s cpu_24bit_addressing=false -s cpu_speed=max -s cpu_compatible=false -s cpu_cycle_exact=false \
 -s cpu_memory_cycle_exact=false -s blitter_cycle_exact=false -s chipmem_size=4 -s fastmem_size=0 \
 -s kickstart_rom_file=$Q/kick31.rom -s floppy0type=0 -s floppy0=$ADF -s nr_floppies=1 -s sound_output=none \
 -s cachesize=$CS "$@" > $Q/run-${TAG:-$CS}.log 2>&1 &
WP=$!; i=0; while [ $i -lt 20000 ]; do grep -a -q "Illegal instruction: 4afc" $Q/run-${TAG:-$CS}.log && break; kill -0 $WP 2>/dev/null || break; sleep 0.2; i=$((i+1)); done
t1=$(date +%s.%N); kill $WP 2>/dev/null; sleep 0.5; kill -9 $WP 2>/dev/null
grep -a -q "Illegal instruction: 4afc" $Q/run-${TAG:-$CS}.log && echo "$t0 $t1" | awk "{printf \"marker after %.2f s\n\", \$2-\$1}" || echo "NO MARKER (exited or timed out)"
