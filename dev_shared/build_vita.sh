#!/bin/sh
# Build the Vita VPK: sh dev_shared/build_vita.sh  (from WSL, or from Windows via: wsl -e sh <repo>/dev_shared/build_vita.sh)
# Prints "BUILD OK" and the VPK path on success; exits nonzero otherwise. Output: build-vita/MinerDigDeepVita.vpk
ROOT=$(cd "$(dirname "$0")/.." && pwd)
export VITASDK=${VITASDK:-$HOME/vitasdk}
export PATH=$VITASDK/bin:$PATH
LOG=$ROOT/build-vita/build.log
mkdir -p "$ROOT/build-vita" || exit 1
[ -f "$ROOT/vita/sce_sys/icon0.png" ] || python3 "$ROOT/vita/tools/gen_livearea.py" || { echo "BUILD FAILED (livearea)"; exit 1; }
rm -f "$ROOT/build-vita/MinerDigDeepVita.vpk"
if cmake -S "$ROOT/vita" -B "$ROOT/build-vita" > "$LOG" 2>&1 && cmake --build "$ROOT/build-vita" -j"${JOBS:-4}" >> "$LOG" 2>&1 \
   && [ -f "$ROOT/build-vita/MinerDigDeepVita.vpk" ]; then
    grep -i "warning" "$LOG" | head -5
    echo "VPK: $ROOT/build-vita/MinerDigDeepVita.vpk ($(wc -c < "$ROOT/build-vita/MinerDigDeepVita.vpk") bytes)"
    echo "BUILD OK"
    exit 0
fi
tail -30 "$LOG"
echo "BUILD FAILED (full log: $LOG)"
exit 1
