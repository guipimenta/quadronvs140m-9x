#!/usr/bin/env bash
# build_gtaroute.sh NEW_DIRECTORY: gtaroute.exe, the GTA III test route with display transfer, clock and GPU load records.
# Private copies of the route sources get the clock sampler (tools/remote/step1/pll.h); nothing in the tree is changed.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); remote=$here/../remote; out=${1:?Pass a new output directory}
mkdir "$out"; cd "$out"
python3 - "$remote" <<'PY'
import sys
from pathlib import Path
remote = Path(sys.argv[1])
def after(text, mark, new):
    if text.count(mark) != 1: raise SystemExit('not found once: ' + mark)
    return text.replace(mark, new)
h = (remote/'phase11_blits.h').read_text()
h = after(h, 's->last = out[46];', 's->last = out[46];\n            if (!sample_pll(display_vxd,base,target)) missed=1;')
h = after(h, 'return fclose(f)==0;', 'return fclose(f)==0 && save_pll();')
Path('phase11_blits.h').write_text('#include "pll.h"\n' + h)
Path('route.c').write_text((remote/'phase2_route.c').read_text())
PY
cc="i686-w64-mingw32-gcc -O2 -Wall -Wextra -Werror"
$cc -c -Dmain=perfstat_main "$here/perfstat.c" -o perf.o
$cc -Wno-format-truncation -Wno-unused-parameter -c -DT61_BLIT_STATS -I"$remote/step1" -I"$remote" route.c -o route.o
i686-w64-mingw32-objcopy --redefine-sym _main=_route_main route.o
$cc -s -Wl,--no-insert-timestamp "$here/gtaroute.c" perf.o route.o -o gtaroute.exe -lgdi32 -lwinmm -lole32 -luuid -lshell32
sha256sum gtaroute.exe
