#!/usr/bin/env bash
# Reconstruct both HALs away from the source tree. No deployment.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
hal="$root/driver/vmhal9x-bin"
src=${VMHAL_SRC:-"$root/../audio_reverse/vmhal9x-src"}
out=${1:?Usage: build_phase1.sh NEW_DIRECTORY}
mkdir "$out"
out=$(cd "$out" && pwd)
mkdir "$out/base"
git -C "$src" archive 8bc480e4d7a93bbf208526aa3b9c64079092487b | tar x -C "$out/base"
cp -r "$src"/{config.mk,fixlink,nocrt,regex} "$out/base/"
cd "$out/base"
find nocrt regex -name '*.o' -delete
sed -i 's/\r$//' ddraw.c mesa3d.h mesa3d.c mesa3d_buffer.c d3dhal.c mesa3d_draw6.c \
    vmhal9x.h blt32.c d3d.c vmhal3d.def mesa3d_draw.c mesa3d_api.h mesa3d_matrix.c
apply_hal_patch() {
    sed -n '/^--- a\//,$p' "$hal/$1.patch" | patch -p1 --fuzz=0
}
for name in vmhal9x-flippitch vmhal3d-{ddfifo,flatshade,rowlength} vmhal-depthfill \
            vmhal3d-staledelete vmhal9x-{nop8,destroyfree} \
            vmhal3d-{fastdraw,dxtnative,freeptr,depthrange}; do
    apply_hal_patch "$name"
done
cp -a "$out/base" "$out/tex"
cd "$out/tex"
apply_hal_patch vmhal3d-texenv
for variant in base tex; do
    cp -a "$out/$variant" "$out/prof$variant"
    python3 "$root/tools/remote/phase1_profile.py" "$out/prof$variant"
    make -C "$out/$variant" vmhal3d.dll
    make -C "$out/prof$variant" vmhal3d.dll
done
sha256sum "$out"/*/vmhal3d.dll
