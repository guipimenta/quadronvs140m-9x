# Half-Life with the package's mesa3d.dll beside hl.exe: hl.sh put | gl | d3d | look NAME | stop | drop
cd "$(dirname "$0")/../../../.." || exit 1; T="timeout 60 python3 tools/remote/t61.py"; G='C:\SIERRA\Half-Life'; R=${R:-driver/build/ptest/tmp}
case $1 in
put) $T dir "$G" | grep -qi mesa3d.dll && { echo "a mesa3d.dll is already there: not touched"; exit 1; }; $T sh "copy C:\REMOTE\N9PKG\mesa3d.dll $G\mesa3d.dll" | tail -1; $T dir "$G" | grep -i mesa3d;;
gl) $T start "$G\hl.exe" -gl -console +map c0a0 | tail -1;;
d3d) $T start "$G\hl.exe" -d3d -console +map c0a0 | tail -1;;
look) $T shot $R/hl_$2.png | tail -1; $T wins | head -4;;
stop) $T gkey grave | tail -1; sleep 1; $T gkey q u i t enter | tail -1; sleep 7; $T ps | grep -i "hl.exe"; $T info | tail -1;;
drop) $T sh "del $G\mesa3d.dll" | tail -1; $T dir "$G" | grep -i mesa3d;;
esac
