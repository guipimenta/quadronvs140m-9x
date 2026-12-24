#!/usr/bin/env bash
# Build the 3134 Mesa DLL and local tests. Use the phase 14 material HAL.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=$(realpath -m "${1:?Usage: build_phase15.sh NEW_DIRECTORY WIN98_EXPORTS}")
exports=$(realpath "${2:?Pass the Win98 SE export directory}")
mkdir "$out"
i686-w64-mingw32-gcc -O2 -Wall -Werror -s "$here/phase15_stream.c" -ld3d8 -o "$out/p15test.exe"
i686-w64-mingw32-gcc -O2 -Wall -Werror -s -DP15_SCENES=26 "$here/phase15_stream.c" -ld3d8 -o "$out/p15long.exe"
i686-w64-mingw32-gcc -O2 -Wall -Werror -s -DP15_CROSSING "$here/phase15_stream.c" -ld3d8 -o "$out/p15cross.exe"
"$here/build_phase14.sh" "$out/control" "$exports" stream
drv="$out/control/fixed/drv"
mesa="$out/control/fixed/mesa"
mkdir "$out/original"
cp "$drv"/nvshim.{c,h} "$out/original/"
patch -p1 -d "$drv" --fuzz=0 < "$here/phase15_gart.patch"
sed -i 's/^#define NVSHIM_BUILD        3132UL/#define NVSHIM_BUILD        3134UL/' "$drv/mesa-compat/nvshim_ioctl.h"
grep -q '^#define NVSHIM_BUILD        3134UL' "$drv/mesa-compat/nvshim_ioctl.h"
python3 -B "$here/phase15_gart_test.py" "$out/original" "$drv"
make -C "$mesa" -j8 mesa3d.w98me.dll
cp "$mesa/mesa3d.w98me.dll" "$out/mesa3d.dll"
grep -aq 'gart: small color count/bytes/vm' "$out/mesa3d.dll"
for file in "$out"/{mesa3d.dll,p15test.exe,p15long.exe,p15cross.exe}; do
    python3 -I "$here/../impcheck_win98.py" "$exports" "$file" | tee "$file.imports"
    if grep -Eq 'not in export set|missing on Win98: \[|exp fail' "$file.imports"; then
        echo "Win98 import check failed" >&2
        exit 1
    fi
    sha256sum "$file"
done
