#!/bin/sh
# tools/quickdrive.sh [BIN]: the per-change check. Builds (unless BIN is given), then a short scripted drive at the PC's own
# settings: through the menus to free roam, gas from frame 6500, --test --headless --secs 142, a frame every 1200 vblanks.
# Prints the exit code, frames written and the car's last speed (62.054 mph on every PC so far).
set -u
B=${1:-}
if [ -z "$B" ]; then make -j"${T7_JOBS:-4}" JOBS="${T7_JOBS:-4}" > work/quick.make.log 2>&1 || { echo "build failed"; grep -E 'error|undefined' work/quick.make.log | head; exit 1; }; B=build/mclr; fi
p(){ printf '%s' "$1:$2,$(( $1+10 )):0,"; }
K="$(p 3000 4000)$(p 4000 4000)$(p 4400 40)$(p 4500 40)$(p 4600 40)$(p 4700 4000)$(p 5500 4000)$(p 6000 4000)$(p 6400 4000)6410:0,6500:200"
d=work/quick; rm -rf $d; mkdir -p $d/s
MCLR_SPD=$d/spd MCLR_KEYS="$K" MCLR_DLG_INPUT=1 timeout 900 ./$B --test --headless --hang 890 --secs 142 --shot-every 1200 $d/s --user $d > $d/log 2>&1
echo "host $(hostname): exit $? frames $(ls $d/s | wc -l) last speed $(tail -1 $d/spd | cut -d' ' -f2) VUIDs $(grep -c VUID $d/log)"
