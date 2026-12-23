#!/usr/bin/env bash
# Build the 3128 baseline and the separate submission experiment. No deployment.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
out=$(realpath -m "${1:?Usage: build_phase3.sh NEW_DIRECTORY}")
"$root/tools/remote/build_phase1.sh" "$out"
cp -a "$out/tex" "$out/submit"
cd "$out/submit"
sed -n '/^--- a\//,$p' "$root/driver/vmhal9x-bin/vmhal3d-submit.patch" | patch -p1 --fuzz=0
rm -f mesa3d_nuked.c.o vmhal3d.dll
make vmhal3d.dll
for variant in tex submit; do
    tree="$out/time-$variant"
    cp -a "$out/$variant" "$tree"
    rm "$tree"/{mesa3d_nuked.c.o,vmhal3d.dll}
    python3 -B "$root/tools/remote/phase3_profile.py" "$tree"
    make -C "$tree" vmhal3d.dll
done
i686-w64-mingw32-gcc -O2 -s -Wall -Werror -Wno-format-truncation \
    "$root/tools/remote/phase2_route.c" -o "$out/p2route.exe" -lgdi32 -lwinmm -lole32 -luuid -lshell32
sha256sum "$out"/{time-tex,time-submit,submit}/vmhal3d.dll
i686-w64-mingw32-gcc -O2 -Wall -Werror -s -DNV_SUBMIT_TEST \
    "$root/driver/vmdisp9x-nv/tools/texenv_test.c" -ld3d8 -o "$out/p3tex.exe"
