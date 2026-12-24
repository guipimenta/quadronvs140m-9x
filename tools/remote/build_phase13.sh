#!/usr/bin/env bash
# Private builds only. No installation, upload or remote execution.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=$(realpath -m "${1:?Usage: build_phase13.sh NEW_DIRECTORY WIN98_EXPORTS [all|hal|mesa]}")
exports=$(realpath "${2:?Pass the Win98 SE export directory}")
case "${3:-all}" in hal|mesa|all) ;; *) exit 2 ;; esac
mkdir "$out"
check_dll() {
    python3 -I "$here/../impcheck_win98.py" "$exports" "$1" |tee "$2"
    if grep -Eq 'not in export set|missing on Win98: \[|exp fail' "$2";then
        echo "Win98 imports failed" >&2
        exit 1
    fi
    sha256sum "$1"
}
if [[ ${3:-all} != mesa ]];then
    "$here/build_phase3.sh" "$out/hal"
    cp -a "$out/hal/submit" "$out/bind"
    (
        cd "$out/bind"
        sed -i 's/\r$//' surfindex.c
        patch -p1 --fuzz=0 < "$here/phase11_surface.patch"
        patch -p1 --fuzz=0 < "$here/phase13_bind.patch"
        python3 -B "$here/phase11_surface_test.py" "$PWD"
        python3 -B "$here/phase13_bind_test.py" "$PWD"
        make -B vmhal3d.dll
        check_dll vmhal3d.dll imports.txt
    )
    cp -a "$out/bind" "$out/project"
    (
        cd "$out/project"
        sed -i 's/\r$//' mesa3d_test.c
        patch -p1 --fuzz=0 < "$here/phase13_projection.patch"
        make -B vmhal3d.dll
        check_dll vmhal3d.dll imports.txt
        i686-w64-mingw32-gcc -O2 -Wall -Werror -s "$here/phase13_scene.c" -o p13tex.exe -ld3d8
        check_dll p13tex.exe scene-imports.txt
    )
fi
if [[ ${3:-all} != hal ]];then
    "$here/build_phase12.sh" "$out/fixed16384" "$exports" fixed16384
    (
        cd "$out/fixed16384/mesa"
        patch -d mesa-25.1.x/src --fuzz=0 -p1 < "$here/phase13_mesa.patch"
        python3 -B "$here/phase13_mesa_test.py" "$PWD/mesa-25.1.x/src"
        make -j8 mesa3d.w98me.dll
        mkdir "$out/state"
        cp mesa3d.w98me.dll "$out/state/mesa3d.dll"
        check_dll "$out/state/mesa3d.dll" "$out/state/imports.txt"
    )
fi
