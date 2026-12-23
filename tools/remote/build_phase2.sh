#!/usr/bin/env bash
# Recreate the 3128 comparison builds plus the staged XYZRHW variants.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
out=$(realpath -m "${1:?Usage: build_phase2.sh NEW_DIRECTORY}")
"$root/tools/remote/build_phase1.sh" "$out"
cp -a "$out/tex" "$out/tl"
cd "$out/tl"
sed -n '/^--- a\//,$p' "$root/driver/vmhal9x-bin/vmhal3d-tlarrays.patch" | patch -p1 --fuzz=0
rm -f mesa3d_nuked.c.o vmhal3d.dll
cp -a "$out/tl" "$out/proftl"
python3 -B "$root/tools/remote/phase2_profile.py" "$out/proftl"
make -C "$out/tl" vmhal3d.dll
make -C "$out/proftl" vmhal3d.dll
i686-w64-mingw32-gcc -O2 -Wall -Werror -s -DNV_PHASE2 \
    "$root/driver/vmdisp9x-nv/tools/zorder6.c" -o "$out/p2test.exe" -lddraw -ldxguid -lgdi32
python3 -B "$root/tools/remote/phase2_scene.py" \
    "$root/analysis/t61-remote/hl-d3d/3117-c1a0-frame.cap" "$out/p2scene.bin"
sha256sum "$out"/{tl,proftl}/vmhal3d.dll
i686-w64-mingw32-gcc -O2 -s -Wall -Werror -Wno-format-truncation \
    "$root/tools/remote/phase2_route.c" -o "$out/p2route.exe" -lgdi32 -lwinmm -lole32 -luuid -lshell32
