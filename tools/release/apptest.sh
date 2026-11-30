#!/bin/sh
# tools/release/apptest.sh: the player's path through the AppImage, headless. Builds the AppImage (linux.sh work/rel),
# sets it up into a fresh folder from this PC's disc image and decrypted program (--setup-from, --elf: it checks the
# image, translates and compiles the game there), then drives the built game to free roam (tools/quickdrive.sh's keys).
set -u
cd "$(dirname "$0")/../.."
S=$HOME/.local/share/mclr-native
ISO=$(ls "$S"/disc/*.iso | head -1)
tools/release/linux.sh work/rel > work/rel.log 2>&1 || { echo "AppImage build failed"; tail -20 work/rel.log; exit 1; }
APP=$(ls work/rel/*.AppImage | head -1); echo "built $(basename "$APP") $(du -h "$APP" | cut -f1)"
U=$PWD/work/appuser; rm -rf "$U"; mkdir -p "$U"
MCLR_USER=$U "$APP" --setup-from "$ISO" --elf "$S/elf/EBOOT.elf" --no-launch > work/appsetup.log 2>&1 || { echo "setup failed"; tail -20 work/appsetup.log; exit 1; }
echo "setup OK: $(ls "$U")"
p(){ printf '%s' "$1:$2,$(( $1+10 )):0,"; }
K="$(p 3000 4000)$(p 4000 4000)$(p 4400 40)$(p 4500 40)$(p 4600 40)$(p 4700 4000)$(p 5500 4000)$(p 6000 4000)$(p 6400 4000)6410:0,6500:200"
d=work/appdrive; rm -rf $d; mkdir -p $d/s
MCLR_SPD=$d/spd MCLR_KEYS="$K" MCLR_DLG_INPUT=1 timeout 900 "$U/bin/mclr" --data "$U" --test --headless --hang 890 --secs 142 --shot-every 1200 $d/s --user $d > $d/log 2>&1
echo "drive: exit $? frames $(ls $d/s | wc -l) last speed $(tail -1 $d/spd | cut -d' ' -f2)"
