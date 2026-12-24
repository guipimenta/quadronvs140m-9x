#!/usr/bin/env bash
# Recreate the shipped HAL and two private variants. No system installation.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
out=$(realpath -m "${1:?Usage: build_phase10_hal.sh NEW_DIRECTORY WIN98_EXPORTS}")
exports=$(realpath "${2:?Pass the Win98 SE export directory}")
"$root/tools/remote/build_phase1.sh" "$out"
cp -a "$out/tex" "$out/normal"
cd "$out/normal"
sed -i 's/\r$//' surfindex.h
for patchname in submit sampler; do
    sed -n '/^--- a\//,$p' "$root/driver/vmhal9x-bin/vmhal3d-$patchname.patch" | patch -p1 --fuzz=0
done
cp -a "$out/normal" "$out/compare"
python3 -B "$root/tools/remote/phase10_hal.py" "$out/compare"
for mode in normal compare; do
    cd "$out/$mode"
    rm -f mesa3d_nuked.c.o vmhal3d.dll
    make vmhal3d.dll
    python3 -I "$root/tools/impcheck_win98.py" "$exports" vmhal3d.dll | tee imports.txt
    if grep -Eq 'not in export set|missing on Win98: \[|exp fail' imports.txt; then
        exit 1
    fi
    sha256sum vmhal3d.dll
done
