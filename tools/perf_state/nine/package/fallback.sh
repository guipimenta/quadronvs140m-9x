# The switch's fallbacks on the T61: (1) registry says "system", (2) another program owns the GPU, (3) back to normal
cd "$(dirname "$0")/../../../.." || exit 1; T="timeout 60 python3 tools/remote/t61.py"; N='C:\REMOTE\N9PKG'; R=${R:-driver/build/ptest/tmp}
K='HKEY_LOCAL_MACHINE\Software\vmdisp9x\apps\d8feat.exe\d3d8'
one() { $T sh 'del C:\nvd3d8.log' >/dev/null; $T run -t 50 "$N\\d8feat.exe" "$N\\OUT" "$N\\d3d8.dll" cubemap 2>&1 | grep -viE "exit code|^$" | tail -4; $T get 'C:\nvd3d8.log' $R/sw.log >/dev/null; echo "   switch log: $(tail -2 $R/sw.log | tr -d '\r' | tr '\n' '|')"; }
printf 'REGEDIT4\r\n\r\n[%s]\r\n"path"="system"\r\n\r\n' "$K" > $R/fs.reg; printf 'REGEDIT4\r\n\r\n[-%s]\r\n\r\n' "${K%\\d3d8}" > $R/fd.reg
$T put $R/fs.reg "$N\\fs.reg" >/dev/null; $T put $R/fd.reg "$N\\fd.reg" >/dev/null; $T put driver/build/ptest/pkg/feat/hold.exe "$N\\hold.exe" | tail -1
echo "1 registry system:"; $T run -t 15 C:\\WINDOWS\\regedit.exe /s "$N\\fs.reg" >/dev/null; one; $T run -t 15 C:\\WINDOWS\\regedit.exe /s "$N\\fd.reg" >/dev/null
[ -n "$SKIP2" ] || { echo "2 GPU owned by another program:"; $T start "$N\\hold.exe" 12 "$N\\d3d8.dll" | tail -1; sleep 3; one; sleep 8; }
echo "3 normal:"; : ; $T ps | grep -i hold; one; date +%T
