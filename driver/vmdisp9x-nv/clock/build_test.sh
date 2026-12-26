#!/bin/sh
# build_test.sh DIR: nvbst.vxd and nvbst.exe (boosttest.c, boostctl.c) in DIR, a copy of driver/vmdisp9x-nv where nvmini.vxd was built
set -e
cd "$1"
export WATCOM=${WATCOM:-$HOME/watcom}; export PATH="$WATCOM/binl64:$WATCOM/binl:$PATH" INCLUDE="$WATCOM/h/win:$WATCOM/h"
F="-q -wx -s -zls -mf -DVXD32 -fpi87 -ei -oeatxhn -wcd=303 -6s -fp6 -DDBGPRINT -DDBGRING -DCLOCK_STEPS -Iddk -Ivmware -I."
for f in clock/boosttest nv50_clock vxd_lib; do wcc386 $F -fo=t_$(basename $f).obj $f.c; done
wlink op quiet system win_vxd dynamic option nodefaultlibs option map=nvbst.map name nvbst.vxd \
  file t_boosttest.obj file t_nv50_clock.obj file t_vxd_lib.obj \
  segment _TEXT PRELOAD NONDISCARDABLE segment _DATA PRELOAD NONDISCARDABLE segment CONST PRELOAD NONDISCARDABLE \
  segment CONST2 PRELOAD NONDISCARDABLE segment _BSS PRELOAD NONDISCARDABLE export NVBST_DDB.1
./fixlink.bin -vxd32 nvbst.vxd >/dev/null
i686-w64-mingw32-gcc -O2 -Wall -s -Wl,--no-insert-timestamp clock/boostctl.c -o nvbst.exe
