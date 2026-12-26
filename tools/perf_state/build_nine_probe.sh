#!/usr/bin/env bash
# Private D3D8 experiments. No installation or T61 access.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(realpath "$here/../..")
src=$(realpath "${1:?Need a prepared build-3134 tree containing mesa/ and drv/}")
dest=$(realpath -m "${2:?Pass a new output directory outside the source tree}")
exports=$(realpath "${3:?Pass the Win98 SE DLL export reference directory}")
case "$dest/" in "$src/"*) echo "Output must be outside the input tree" >&2; exit 2;; esac
grep -Eq '^#define NVSHIM_BUILD +3134UL' "$src/drv/mesa-compat/nvshim_ioctl.h"
test -f "$src/mesa/libMesaNouveauLib.a"
if grep -q 'nvshim_ptest(' "$src/drv/nvshim.c"; then
    echo "Use the prepared 3134 tree without the placement experiments." >&2
    exit 2
fi
mkdir "$dest"
cp -a --reflink=auto "$src/mesa" "$src/drv" "$dest/"
# Carry a39640f's long packet handling into the private 3134 build. The
# prepared makefile otherwise keeps compiling nvshim.c from the input tree.
patch --batch --forward -F0 -p3 -d "$dest/drv" < "$here/patches/nvshim-long-packet.patch"
patch --batch --forward -F0 -p1 -d "$dest" < "$here/patches/nvshim-cut-indexed-draw.patch"
cd "$dest/mesa"
sed -i "s@^NVDRV = .*@NVDRV = $dest/drv@" mesa-25.1.x.mk
patchfile="$here/patches/nv86-nine-probe.patch"
# Upstream mixes CRLF and LF. Normalize only the probe's private inputs.
while read -r f; do sed -i 's/\r$//' "$f"; done < <(sed -n 's|^--- a/||p' "$patchfile")
patch --batch --forward -p1 --fuzz=0 < "$patchfile"
python3 -I "$here/check_nine_probe.py" "$PWD"
mkdir ../via32 ../direct16
make -j4 mesa89.dll mesa3d.w98me.dll
cp mesa89.dll ../via32/d3d8.dll
swap=mesa-25.1.x/src/gallium/frontends/nine/swapchain9.c
# Recompile only the branch selection and reuse the same Mesa build.
printf '%s\n' "include Makefile" "${swap}_gen.o: CFLAGS += -DNV86_PROBE_DIRECT" > ../direct.mk
make -f ../direct.mk -W "$swap" -j4 mesa89.dll
cp mesa89.dll ../direct16/d3d8.dll
cd ..
# PE timestamps alone must not make the two DLLs look different.
for v in via32 direct16; do
    cp mesa/mesa3d.w98me.dll "$v/mesa3d.dll"
    i686-w64-mingw32-objcopy -O binary -j .text "$v/d3d8.dll" "$v.bin"
    i686-w64-mingw32-objdump -p "$v/d3d8.dll" > "$v-pe.txt"
    grep -q ' Direct3DCreate8$' "$v-pe.txt"
done
if cmp -s via32.bin direct16.bin; then echo "Missing direct build" >&2; exit 1; fi
i686-w64-mingw32-objdump -p via32/mesa3d.dll > mesa-pe.txt
for symbol in MesaDimensions MesaScreenCreate MesaPresent; do
    grep -q " $symbol$" mesa-pe.txt
done
grep -aq 'nine: RGB565/XRGB blit calls' via32/mesa3d.dll
grep -aq 'WARN pushbuf_data without a matching header' via32/mesa3d.dll
for f in "$root/driver/vmdisp9x-nv/tools/d3d8test.c" "$root/tools/remote/phase11_grid.c" "$here/c16test.c"; do
    name=$(basename "$f" .c)
    if [[ "$name" == phase11_grid ]]; then name=grid; fi
    i686-w64-mingw32-gcc -O2 -s "$f" -ld3d8 -lgdi32 -o "via32/$name.exe"
    cp "via32/$name.exe" direct16/
done
mkdir check-exports
for f in advapi32 gdi32 kernel32 msvcrt user32 ws2_32; do
    ln -s "$exports/$f.dll" "check-exports/$f.dll"
done
for v in via32 direct16; do
    ln -sfn "$dest/$v/d3d8.dll" check-exports/d3d8.dll
    python3 -I "$root/tools/impcheck_win98.py" check-exports "$v"/*.dll "$v"/*.exe | tee "$v-imports.txt"
    if grep -Eq 'not in export set|missing on Win98: \[|exp fail' "$v-imports.txt"; then exit 1; fi
done
sha256sum via32/*.dll direct16/*.dll
