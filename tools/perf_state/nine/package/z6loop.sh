# z6loop.sh A|B COUNT: zorder6 COUNT times in a row (A = installed release, B = package mesa3d.dll beside it), stops at the first run that hangs
cd "$(dirname "$0")/../../../.." || exit 1; T="timeout 60 python3 tools/remote/t61.py"; R=${R:-driver/build/ptest/tmp}
case $1 in A) D='C:\REMOTE\N9REL';; B) D='C:\REMOTE\N9OLD';; *) exit 9;; esac
$T sh "mkdir $D" >/dev/null 2>&1; $T put driver/vmdisp9x-nv/tools/zorder6.exe "$D\\zorder6.exe" >/dev/null
[ $1 = A ] || $T dir "$D" | grep -qi mesa3d || $T put driver/build/ptest/pkg/dlls/mesa3d.dll "$D\\mesa3d.dll" | tail -1 | cut -c1-140
L=$($T dir "$D" | grep -ci mesa3d.dll); [ "$1$L" = A0 ] || [ "$1$L" = B1 ] || { echo "wrong files ($1$L)"; exit 1; }
ok=0; for i in $(seq 1 $2); do $T sh "del $D\\zorder6.txt" >/dev/null; $T run -t 15 "$D\\zorder6.exe" >$R/z6run.txt 2>&1; $T get "$D\\zorder6.txt" $R/z6l.txt >/dev/null 2>&1; if grep -q "PASS: 0 failed" $R/z6l.txt; then ok=$((ok+1)); else echo "run $i: $(tail -1 $R/z6run.txt), $(wc -c < $R/z6l.txt) bytes of results"; break; fi; rm -f $R/z6l.txt; done; echo "$1: $ok of $2 passed $(date +%T)"
