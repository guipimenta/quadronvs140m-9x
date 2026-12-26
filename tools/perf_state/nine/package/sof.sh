# Soldier of Fortune's action.dm2 benchmark with the package's mesa3d.dll beside the game (removed afterwards). sof.sh put | run | stop | drop
cd "$(dirname "$0")/../../../.." || exit 1; T="timeout 60 python3 tools/remote/t61.py"; G='C:\Program Files\Xplosiv\SOF PLATINUM'; R=${R:-driver/build/ptest/tmp}
case $1 in
put) $T dir "$G" | grep -iE "mesa3d|sof.exe|opengl"; $T dir "$G" | grep -qi mesa3d.dll && { echo "a mesa3d.dll is already there: not touched"; exit 1; }; $T sh "copy C:\REMOTE\N9PKG\mesa3d.dll \"$G\mesa3d.dll\"" | tail -2;;
run) $T start "$G\SoF.exe" +set console 1 +set logfile 2 +set cl_maxfps 250 +set timedemo 1 +demomap action.dm2 | tail -1;;
look) $T shot $R/sof.png | tail -1; $T get "$G\user\sof.log" $R/sof.log | tail -1; grep -a "frames," $R/sof.log | tail -2; grep -aiE "GL_RENDERER|GL_VERSION|error" $R/sof.log | tail -3;;
stop) $T gkey q u i t enter | tail -1; sleep 6; $T ps | grep -i "sof.exe"; $T info | tail -1;;
drop) $T sh "del \"$G\mesa3d.dll\"" | tail -1; $T dir "$G" | grep -i mesa3d;;
esac
