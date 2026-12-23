#!/usr/bin/env bash
# Build the uninstrumented 3132 driver or a private profiling DLL. Never installs a DLL.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
out=$(realpath -m "${1:?Usage: build_phase9.sh NEW_DIRECTORY WIN98_EXPORTS [compare|repeat|release]}")
exports=$(realpath "${2:?Pass a directory with Windows 98 SE export DLLs}")
mesa=${MESA9X_TREE:-"$root/../mesa9x-build/mesa9x"}
test -f "$mesa/libMesaNouveauLib.a"
mkdir "$out"
cp -a "$mesa" "$out/mesa"
cp -a "$root/driver/vmdisp9x-nv" "$out/drv"
cd "$out/mesa"
sed -i "s|^NVDRV = .*|NVDRV = $out/drv|" mesa-25.1.x.mk
patch -d "$out/drv" -p3 --fuzz=0 < "$root/driver/mesa9x-bin/nv50-submit.patch"
patch -p1 --fuzz=0 < "$root/driver/mesa9x-bin/nv50-readback.patch"
patch -d "$out/drv" -p3 --fuzz=0 < "$root/driver/mesa9x-bin/nv50-bufctx.patch"
patch -p1 --fuzz=0 < "$root/driver/mesa9x-bin/nv50-interleaved.patch"
sed -i "s/^#define NVSHIM_BUILD        3131UL/#define NVSHIM_BUILD        3132UL/" "$out/drv/mesa-compat/nvshim_ioctl.h"
grep -q "^#define NVSHIM_BUILD        3132UL" "$out/drv/mesa-compat/nvshim_ioctl.h"
case ${3:-compare} in
  compare|repeat) python3 -B "$root/tools/remote/phase9_profile.py" "$out/mesa" "$out/drv" "${3:-compare}" ;;
  release) ;;
  *) echo "Expected compare, repeat or release" >&2; exit 2 ;;
esac
make -j8 mesa3d.w98me.dll
python3 -I "$root/tools/impcheck_win98.py" "$exports" mesa3d.w98me.dll | tee "$out/imports.txt"
if grep -Eq 'not in export set|missing on Win98: \[|exp fail' "$out/imports.txt"; then
    echo "Unverified Win98 imports" >&2
    exit 1
fi
cp mesa3d.w98me.dll "$out/mesa3d.dll"
sha256sum "$out/mesa3d.dll"
