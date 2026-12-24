#!/usr/bin/env bash
# Rebuild the 3129 HAL, private state variants and diagnostic helpers.
# No system installation, remote deployment or game launch.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=$(realpath -m "${1:?Usage: build_phase11.sh NEW_DIRECTORY WIN98_EXPORTS}")
exports=$(realpath "${2:?Pass the Win98 SE export directory}")
"$here/build_phase3.sh" "$out"
cp -a "$out/submit" "$out/state"
cd "$out/state"
patch --fuzz=0 -p1 < "$here/phase11_address.patch"
rm -f mesa3d_nuked.c.o vmhal3d.dll
make vmhal3d.dll
# Never restrict intro files. The Win98 game faulted on exit in that test.
python3 -I "$here/../impcheck_win98.py" "$exports" \
    "$out/submit/vmhal3d.dll" "$out/state/vmhal3d.dll" | tee "$out/imports.txt"
if grep -Eq 'not in export set|missing on Win98: \[|exp fail' "$out/imports.txt"; then
    exit 1
fi
python3 -B "$here/phase11_test.py" "$out/submit" "$out/state"
sha256sum "$out"/{submit,state}/vmhal3d.dll

# Isolate surface metadata reuse from every sampler change.
cp -a "$out/submit" "$out/surface"
cd "$out/surface"
sed -i 's/\r$//' surfindex.c
patch --fuzz=0 -p1 < "$here/phase11_surface.patch"

# Combine the isolated state experiments without the frame-alternating profiler.
cp -a "$out/submit" "$out/stack"
cd "$out/stack"
sed -i 's/\r$//' surfindex.h surfindex.c
patch --fuzz=0 -p1 < "$here/../../driver/vmhal9x-bin/vmhal3d-sampler.patch"
python3 -B "$here/phase11_stack.py" "$out"
cp -a "$out/stack" "$out/fast"
(cd "$out/fast" && patch --fuzz=0 -p1 < "$here/phase11_surface.patch")
cp -a "$out/fast" "$out/unit"
(cd "$out/unit" && patch --fuzz=0 -p1 < "$here/phase11_unit.patch")
for tree in surface stack fast unit; do
    cd "$out/$tree"
    rm -f mesa3d_nuked.c.o vmhal3d.dll
    make vmhal3d.dll
    python3 -I "$here/../impcheck_win98.py" "$exports" vmhal3d.dll | tee imports.txt
    if grep -Eq 'not in export set|missing on Win98: \[|exp fail' imports.txt; then
        exit 1
    fi
    if [[ "$tree" != surface ]]; then
        python3 -B "$here/phase10_sampler_test.py" "$out/$tree"
        python3 -B "$here/phase11_test.py" "$out/submit" "$out/$tree"
    fi
    sha256sum vmhal3d.dll
done
python3 -B "$here/phase11_unit_test.py" "$out/fast" "$out/unit"
python3 -B "$here/phase11_surface_test.py" "$out/surface"
python3 -B "$here/phase11_surface_test.py" "$out/fast"
python3 -B "$here/phase11_surface_test.py" "$out/unit"
python3 -B "$here/phase11_report_test.py"
i686-w64-mingw32-gcc -O2 -s -Wall -Werror -Wno-format-truncation -DT61_BLIT_STATS \
    "$here/phase2_route.c" -o "$out/p11route.exe" -lgdi32 -lwinmm -lole32 -luuid -lshell32
i686-w64-mingw32-gcc -O2 -Wall -Werror -s "$here/phase11_grid.c" -ld3d8 -o "$out/p11grid.exe"
python3 -I "$here/../impcheck_win98.py" "$exports" "$out/p11route.exe" "$out/p11grid.exe" | tee "$out/route-imports.txt"
if grep -Eq 'not in export set|missing on Win98: \[|exp fail' "$out/route-imports.txt"; then
    exit 1
fi
