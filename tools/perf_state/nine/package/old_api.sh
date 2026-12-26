# OpenGL and Direct3D 7 test programs with the package's mesa3d.dll beside them (folder C:\REMOTE\N9OLD); the installed files stay as they are
cd "$(dirname "$0")/../../../.." || exit 1; T="timeout 90 python3 tools/remote/t61.py"; O='C:\REMOTE\N9OLD'; S=driver/vmdisp9x-nv/tools
case $1 in
put) $T sh "copy C:\REMOTE\N9PKG\mesa3d.dll $O\mesa3d.dll" | tail -1; for f in $S/ostest.exe $S/zorder6.exe $S/tlvtest.exe driver/mesa9x-bin/wgltest.exe; do $T put $f "$O\\$(basename $f)" | tail -1 | cut -c1-140; done;;
gl) for t in texcheck load; do $T run -t 80 "$O\\wgltest.exe" driver mesa3d.dll window $t 2>&1 | tail -3; done; $T sh "dir $O\*.txt" | grep -i txt; for f in wgltest_texcheck.txt wgltest_load.txt; do for d in "$O" 'C:\REMOTE'; do $T get "$d\\$f" driver/build/ptest/tmp/$f 2>/dev/null | tail -1; done; tail -6 driver/build/ptest/tmp/$f; done;;
d3d) $T run -t 80 "$O\\ostest.exe" 2>&1 | tail -8; $T run -t 60 "$O\\zorder6.exe" 2>&1 | tail -8;;
esac
