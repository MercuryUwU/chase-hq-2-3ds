#!/bin/bash
# usage: build_host.sh RCDIR OUTBIN
set -e
R=/tmp/chq2; RC=$1; OUT=$2
M=$R/musashi
mkdir -p $RC/obj_host
CF="-O2 -g -w -I$M -I$R/runtime -I$R/ext/ymfm"
pids=()
for f in $RC/rc_*.c; do b=$(basename $f .c); gcc $CF -c $f -o $RC/obj_host/$b.o & pids+=($!); done
for p in ${pids[@]}; do wait $p; done
gcc $CF -c $M/m68kcpu.c -o $RC/obj_host/m68kcpu.o
gcc $CF -c $M/m68kops.c -o $RC/obj_host/m68kops.o
gcc $CF -c $M/softfloat/softfloat.c -o $RC/obj_host/softfloat.o
gcc $CF -c $M/m68kdasm.c -o $RC/obj_host/m68kdasm.o
for f in md vdp cpu main_host; do gcc $CF -c $R/runtime/$f.c -o $RC/obj_host/$f.o; done
gcc $CF -c $R/ext/z80/z80.c -o $RC/obj_host/z80.o
g++ $CF -std=c++14 -c $R/runtime/audio.cpp -o $RC/obj_host/audio.o
g++ $CF -std=c++14 -c $R/ext/ymfm/ymfm_opn.cpp -o $RC/obj_host/ymfm_opn.o
g++ $CF -std=c++14 -c $R/ext/ymfm/ymfm_adpcm.cpp -o $RC/obj_host/ymfm_adpcm.o
g++ $CF -std=c++14 -c $R/ext/ymfm/ymfm_ssg.cpp -o $RC/obj_host/ymfm_ssg.o
g++ -o $OUT $RC/obj_host/*.o -lm
