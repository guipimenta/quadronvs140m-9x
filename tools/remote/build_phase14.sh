#!/usr/bin/env bash
# Build a private NV50 DLL. The corrected Direct3D HAL comes from phase 13.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=$(realpath -m "${1:?Usage: build_phase14.sh NEW_DIRECTORY WIN98_EXPORTS compare|candidate|stream|lookup|hal}")
exports=$(realpath "${2:?Pass the Win98 SE export directory}")
mode=${3:?Choose compare, candidate, stream, lookup or hal}
case "$mode" in compare|candidate|stream|lookup|hal) ;; *) exit 2 ;; esac
mkdir "$out"
check_win98() {
    python3 -I "$here/../impcheck_win98.py" "$exports" "$1" |tee "$2"
    if grep -Eq 'not in export set|missing on Win98: \[|exp fail' "$2";then
        echo "Win98 import check failed" >&2
        exit 1
    fi
    sha256sum "$1"
}
if [[ $mode == hal ]];then
    "$here/build_phase13.sh" "$out/previous" "$exports" hal
    cp -a "$out/previous/project" "$out/light"
    patch -d "$out/light" -p1 --fuzz=0 < "$here/phase14_material.patch"
    make -C "$out/light" -B vmhal3d.dll
    cp "$out/light/vmhal3d.dll" "$out/"
    check_win98 "$out/vmhal3d.dll" "$out/imports.txt"
    i686-w64-mingw32-gcc -O2 -Wall -Werror -s "$here/phase14_light.c" -ld3d8 -o "$out/p14lit.exe"
    check_win98 "$out/p14lit.exe" "$out/light-imports.txt"
    exit 0
fi
"$here/build_phase12.sh" "$out/fixed" "$exports" fixed16384
mesa="$out/fixed/mesa"
src="$mesa/mesa-25.1.x/src"
index_mode=candidate
if [[ $mode == compare ]];then index_mode=compare;fi
python3 -B "$here/phase14_index.py" "$mesa" "$out/fixed/drv" "$index_mode"
if [[ $mode != compare ]];then
    python3 -B "$here/phase13_mesa_test.py" "$src"
    python3 -B "$here/phase14_validate_test.py" "$src"
fi
if [[ $mode == stream || $mode == lookup ]];then
    cc -O2 -msse2 -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
        -fno-sanitize-recover=all -no-pie "$here/phase14_index16_test.c" -o "$out/range"
    "$out/range"
    python3 -B "$here/phase14_stream_test.py"
    python3 -B "$here/phase14_stream.py" "$src"
fi
if [[ $mode == lookup ]];then
    python3 -B "$here/phase14_lookup_test.py"
    python3 -B "$here/phase14_lookup.py" "$src"
fi
make -C "$mesa" -j8 mesa3d.w98me.dll
cp "$mesa/mesa3d.w98me.dll" "$out/mesa3d.dll"
check_win98 "$out/mesa3d.dll" "$out/imports.txt"
