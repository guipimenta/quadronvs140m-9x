#!/usr/bin/env bash
# Build private 3132 variants for draw and submission tests. No installation.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
out=$(realpath -m "${1:?Usage: build_phase12.sh NEW_DIRECTORY WIN98_EXPORTS compare|candidate|batches|fixed4096|fixed16384|fixed32768}")
exports=$(realpath "${2:?Pass a directory with Windows 98 SE export DLLs}")
case "${3:-}" in
    compare|candidate|batches|fixed4096|fixed16384|fixed32768) ;;
    *) echo "Expected compare, candidate, batches, fixed4096, fixed16384 or fixed32768" >&2; exit 2 ;;
esac
mesa=${MESA9X_TREE:-"$root/../mesa9x-build/mesa9x"}
test -f "$mesa/libMesaNouveauLib.a"
mkdir "$out"
here="$root/tools/remote"
cc -std=c11 -Wall -Wextra -Werror -O2 -no-pie -fsanitize=address,undefined \
    -fno-sanitize-recover=all "$here/phase12_inline_test.c" -o "$out/check-inline"
"$out/check-inline"
python3 -B "$here/phase12_report_test.py"
python3 -B "$here/phase12_batch_report_test.py"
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
if [[ "$3" == batches ]]; then
    python3 -B "$root/tools/remote/phase12_batches.py" "$out/mesa" "$out/drv"
elif [[ "$3" == fixed* ]]; then
    # Change only the default of the existing setting in this private DLL.
    # Respect a supplied NVSHIM_KICKDW and keep all normal capacity checks.
    shim="$out/drv/nvshim.c"
    test "$(grep -Fc 'g_kick_dw = v ? (int32_t)strtoul(v, NULL, 0) : 8192;' "$shim")" = 1
    sed -i "/g_kick_dw = v ? /s/: 8192;/: ${3#fixed};/" "$shim"
    grep -Fq "g_kick_dw = v ? (int32_t)strtoul(v, NULL, 0) : ${3#fixed};" "$shim"
else
    python3 -B "$root/tools/remote/phase12_profile.py" "$out/mesa" "$out/drv" "$3"
fi
make -j8 mesa3d.w98me.dll
python3 -I "$root/tools/impcheck_win98.py" "$exports" mesa3d.w98me.dll | tee "$out/imports.txt"
if grep -Eq 'not in export set|missing on Win98: \[|exp fail' "$out/imports.txt"; then
    echo "Unverified Win98 imports" >&2
    exit 1
fi
cp mesa3d.w98me.dll "$out/mesa3d.dll"
sha256sum "$out/mesa3d.dll"
