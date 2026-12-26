# GTA III with the package files beside the game: two passes, quit, clean up. No restart first (the caller decides).
cd "$(dirname "$0")/../../../.." || exit 1; export TMPDIR=$PWD/driver/build/ptest/tmp; C="python3 -B tools/perf_state/nine/pkg.py"
die() { echo "STOPPED: $1 $(date +%T)"; exit 1; }
date +%T; timeout 60 $C up >/dev/null || die up
timeout 280 $C game stage || die stage
timeout 200 $C game launch || die launch; echo "launched $(date +%T)"
timeout 120 $C game mode || die "display mode"
for p in ${PASSES:-1 2}; do timeout 300 $C game play $p || die "pass $p"; echo "pass $p done $(date +%T)"; done
[ -z "$FILM" ] || { timeout 340 $C game film || die film; echo "film done $(date +%T)"; }
timeout 150 $C game finish || die finish
sleep 4; timeout 250 $C game cleanup || die cleanup
echo "RUN DONE $(date +%T)"
