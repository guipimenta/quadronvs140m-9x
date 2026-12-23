#!/usr/bin/env bash
# Build in a new directory using the project's prebuilt Mesa9x tree and
# Win98 exports. Profiling builds require C:\REMOTE\p4mesa.dll for testing.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
out=$(realpath -m "${1:?Usage: build_phase4.sh NEW_DIRECTORY WIN98_EXPORTS [baseline|candidate|normal|readback8|readback16]}")
exports=$(realpath "${2:?Pass a directory with the Windows 98 SE export DLLs}")
variant=${3:-baseline}
case "$variant" in baseline|candidate|normal|readback8|readback16) ;; *) echo "unknown variant" >&2; exit 2;; esac
mesa=${MESA9X_TREE:-"$root/../mesa9x-build/mesa9x"}
test -f "$mesa/libMesaNouveauLib.a"
test -f "$mesa/mesa3d.w98me.dll"
"$root/tools/remote/build_phase3.sh" "$out"
cp -a "$mesa" "$out/mesa"
cp -a "$root/driver/vmdisp9x-nv" "$out/drv"
cp -a "$out/submit" "$out/hal"
cd "$out/mesa"
sed -i "s|^NVDRV = .*|NVDRV = $out/drv|" mesa-25.1.x.mk
if [[ $variant != baseline ]]; then
    patch -d "$out/drv" -p3 --fuzz=0 < "$root/driver/mesa9x-bin/nv50-submit.patch"
fi
if [[ $variant != normal ]]; then
    if [[ $variant == readback* ]]; then
        python3 -B "$root/tools/remote/phase5_profile.py" "$out/mesa" "$out/drv" "$out/hal" "${variant#readback}"
    else
        python3 -B "$root/tools/remote/phase4_profile.py" "$out/mesa" "$out/drv" "$out/hal"
    fi
    rm -f "$out/hal"/{mesa3d_nuked.c.o,vmhal3d.dll}
    make -C "$out/hal" vmhal3d.dll
fi
make -j8 mesa3d.w98me.dll
python3 -I "$root/tools/impcheck_win98.py" "$exports" mesa3d.w98me.dll "$out/hal/vmhal3d.dll" |tee "$out/imports.txt"
if grep -Eq 'not in export set|missing on Win98: \[|exp fail' "$out/imports.txt"; then
    echo "Unverified Win98 imports" >&2
    exit 1
fi
sha256sum mesa3d.w98me.dll "$out/hal/vmhal3d.dll"
