# zorder6 (Direct3D 6, 640x480x16 full screen): A = installed release (N9REL, no DLL beside it), B = package mesa3d.dll beside it (N9OLD)
cd "$(dirname "$0")/../../../.." || exit 1; T="timeout 45 python3 tools/remote/t61.py"; R=${R:-driver/build/ptest/tmp}
case $1 in A) D='C:\REMOTE\N9REL';; B) D='C:\REMOTE\N9OLD';; *) exit 9;; esac
$T sh "mkdir $D" >/dev/null 2>&1; $T put driver/vmdisp9x-nv/tools/zorder6.exe "$D\\zorder6.exe" | tail -1 | cut -c1-120
L=$($T dir "$D" | grep -ci "mesa3d.dll"); [ "$1$L" = A0 ] || [ "$1$L" = B1 ] || { echo "wrong files in $D ($1$L)"; exit 1; }
[ $1 = A ] || $T crc "$D\\mesa3d.dll" | tail -1; $T sh "del $D\\zorder6.txt" >/dev/null; $T sh 'del C:\nvd3d8.log' >/dev/null
date +%T; $T run -t 20 "$D\\zorder6.exe" 2>&1 | grep -v '^$' | tail -2; date +%T
$T get "$D\\zorder6.txt" $R/z6$1.txt >/dev/null 2>&1; echo "== $1: $(wc -l < $R/z6$1.txt) lines"; tr -d '\r' < $R/z6$1.txt | cut -c1-100; $T info | tail -1
