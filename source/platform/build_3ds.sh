#!/bin/bash
# usage: build_3ds.sh RCDIR OUTDIR  -> ChaseHQII.3dsx + ChaseHQII.cia
set -e
R=/tmp/chq2; RC=$1; O=$2
export DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM
export PATH=$DEVKITARM/bin:$DEVKITPRO/tools/bin:$PATH
TITLE="Chase H.Q. II"; DIR=ChaseHQII; UID_=0xF5C21; PC=CTR-H-CHQ2; NAME=ChaseHQII
OPENDSP=${OPENDSP:-/tmp/ext/OpenDSP/library}
M=$R/musashi
mkdir -p $O/obj
ARCH="-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft"
CF="-O2 $ARCH -mword-relocations -ffunction-sections -fdata-sections -fno-strict-aliasing -D__3DS__ -I$DEVKITPRO/libctru/include -I$M -I$R/runtime -I$R/ext/ymfm -I$OPENDSP/include"
pids=()
for f in $RC/rc_*.c; do b=$(basename $f .c); arm-none-eabi-gcc $CF -w -c $f -o $O/obj/$b.o & pids+=($!); if [ ${#pids[@]} -ge 4 ]; then wait ${pids[0]}; pids=(${pids[@]:1}); fi; done
for p in ${pids[@]}; do wait $p; done
for f in m68kcpu m68kops m68kdasm; do arm-none-eabi-gcc $CF -w -c $M/$f.c -o $O/obj/$f.o; done
arm-none-eabi-gcc $CF -w -c $M/softfloat/softfloat.c -o $O/obj/softfloat.o
for f in md vdp cpu font main_3ds; do arm-none-eabi-gcc $CF -Wall -Wno-misleading-indentation -c $R/runtime/$f.c -o $O/obj/$f.o; done
arm-none-eabi-gcc $CF -w -c $R/ext/z80/z80.c -o $O/obj/z80.o
CXF="$CF -std=gnu++14 -fno-exceptions -fno-rtti -w"
arm-none-eabi-g++ $CXF -c $R/runtime/audio.cpp -o $O/obj/audio.o
for f in ymfm_opn ymfm_adpcm ymfm_ssg; do arm-none-eabi-g++ $CXF -c $R/ext/ymfm/$f.cpp -o $O/obj/$f.o; done
arm-none-eabi-g++ -specs=3dsx.specs -g $ARCH -Wl,--gc-sections -Wl,-Map,$O/$NAME.map $O/obj/*.o \
   -L$OPENDSP/lib -lopendsp -L$DEVKITPRO/libctru/lib -lctru -lm -o $O/$NAME.elf
$R/tools/bannertool makesmdh -s "$TITLE" -l "$TITLE (Mega Drive recomp for 3DS)" -p "Taito 1992 / 3DS port" -i $R/art/icon.png -o $O/icon.smdh >/dev/null
$R/tools/bannertool makebanner -i $R/art/banner.png -a $R/platform/chime.wav -o $O/banner.bnr >/dev/null
3dsxtool $O/$NAME.elf $O/$NAME.3dsx --smdh=$O/icon.smdh
sed -e "s/@TITLE@/$NAME/" -e "s/@PRODUCT@/$PC/" -e "s/@UNIQUEID@/$UID_/" $R/platform/template.rsf > $O/app.rsf
$R/tools/makerom -f cia -o $O/$NAME.cia -elf $O/$NAME.elf -rsf $O/app.rsf -icon $O/icon.smdh -banner $O/banner.bnr -exefslogo -target t
ls -la $O/$NAME.cia $O/$NAME.3dsx
