#!/bin/sh
# build_try.sh DIR: the test VxDs evotry.vxd and evodrv.vxd, their Windows programs, and the Wine programs, in DIR.
# evodrv_old.vxd is the same with nv50_evo.c of build 3135 (commit 72ed357), to prove that the simulation shows its bug.
set -e
cd "$(dirname "$0")/.."; S=$PWD; O=$(mkdir -p "$1" && cd "$1" && pwd)
export WATCOM=${WATCOM:-$HOME/watcom}; export PATH="$WATCOM/binl64:$WATCOM/binl:$PATH" INCLUDE="$WATCOM/h/win:$WATCOM/h"
F="-q -wx -s -zls -mf -DVXD32 -fpi87 -ei -oeatxhn -wcd=303 -6s -fp6 -DDBGPRINT -DDBGRING -Iddk -Ivmware -I. -Ievo"
rm -rf "$O/old"; mkdir "$O/old"; git archive 72ed357 . | tar -x -C "$O/old"; cp evo/evodrv.c evo/evodrv.h "$O/old/"
sed -i 's/^void NV_native_lastdiag(.*;/&\ntypedef struct { unsigned long count, w, h, bpp, append, modeset; nv_evo_flip_t diag; } nv_evo_fail_t;/' "$O/old/nv50_evo.h"
wcc386 $F -fo="$O/evotry.obj" evo/evotry.c; wcc386 $F -fo="$O/evodrv.obj" evo/evodrv.c; wcc386 $F -fo="$O/nv50_evo.obj" nv50_evo.c; wcc386 ${F% -DDBGPRINT*} -Iddk -Ivmware -I. -fo="$O/vxd_lib.obj" vxd_lib.c
(cd "$O/old"; wcc386 $F -DEVODRV_OLD -fo="$O/evodrv_old.obj" evodrv.c; wcc386 $F -fo="$O/nv50_evo_old.obj" nv50_evo.c)
gcc -w fixlink/fixlink.c -o "$O/fixlink.bin"
cd "$O"
vxd() { n=$1; d=$2; shift 2
  wlink op quiet system win_vxd dynamic option nodefaultlibs option map=$n.map name $n.vxd $(for f; do echo file $f.obj; done) file vxd_lib.obj \
    segment _TEXT PRELOAD NONDISCARDABLE segment _DATA PRELOAD NONDISCARDABLE segment CONST PRELOAD NONDISCARDABLE \
    segment CONST2 PRELOAD NONDISCARDABLE segment _BSS PRELOAD NONDISCARDABLE export ${d}_DDB.1
  ./fixlink.bin -vxd32 $n.vxd >/dev/null; }
vxd evotry EVOTRY evotry; vxd evodrv EVODRV evodrv nv50_evo; vxd evodrv_old EVODRV evodrv_old nv50_evo_old
W="i686-w64-mingw32-gcc -O2 -Wall -Wno-misleading-indentation -s -Wl,--no-insert-timestamp"
$W "$S/evo/evotryctl.c" -o evotry.exe; $W "$S/evo/evodrvctl.c" -o evodrv.exe; $W "$S/evo/evorun.c" -o evorun.exe; $W "$S/evo/evosim.c" -o evosim.exe
