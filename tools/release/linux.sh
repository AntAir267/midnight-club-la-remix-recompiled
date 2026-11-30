#!/bin/bash
# tools/release/linux.sh OUT_DIR: the Linux download (an AppImage), with no part of the game in it, on the AntStation
# Toolkit (third_party/antstation: its runtime, translator and installer; config/ and game/ are Midnight Club's). It runs
# tools/portable.sh first: the runtime is built with Zig for glibc 2.31 (the pieces come from the Hard Truck 2 and
# TD6 projects' third_party; BUILDING.md lists what each is). It needs this developer's translated game only to
# link the check build: nothing under gen/ or image.bin goes into the bundle (the check at the end enforces it).
set -euo pipefail
export LC_ALL=C
cd "$(dirname "$0")/../.."
ROOT=$PWD
OUT=$(realpath -m "${1:?usage: linux.sh OUT_DIR}")
HT=$ROOT/third_party/release      # Zig, static SDL3, standalone Python, appimagetool: see BUILDING.md
ZDIR=$(readlink -f "$HT/zig-x86_64-linux-0.17.0"); Z=$ZDIR/zig
SDL=$(readlink -f "$HT/sdl3-rel"); FF=$ROOT/third_party/ffmpeg-rel-zig
PYS=$(readlink -f "$HT/python-standalone")/python
T=x86_64-linux-gnu.2.31
tools/portable.sh
TOOLS=$ROOT/build-rel/tools
REL=$(cat tools/release/VERSION)
A=$OUT/AppDir; B=$A/usr/lib/mclr-recompiled
rm -rf "$A"
mkdir -p "$B/lib/stubs" "$B/include" "$B/tools" "$A/usr/bin"

echo "== the runtime and its libraries"
# the toolkit's runtime and Midnight Club's own code: only objects of today's sources (build-rel/ keeps older ones)
OBJS=""
for c in third_party/antstation/psp/runtime/*.c; do OBJS="$OBJS build-rel/rt/$(basename "${c%.c}").o"; done
for c in game/*.c; do OBJS="$OBJS build-rel/game/$(basename "${c%.c}").o"; done
"$Z" ar rcs "$B/lib/libruntime.a" $OBJS
cp "$SDL/lib/libSDL3.a" "$FF/lib/libavcodec.a" "$FF/lib/libavutil.a" "$B/lib/"
cp build-rel/stubs/libvulkan.so "$B/lib/stubs/"
AS=third_party/antstation
cp $AS/psp/runtime/cpu.h "$B/include/"
echo "mclr-recompiled $(date -u +%Y-%m-%d) $(git rev-parse --short HEAD)|$REL" > "$B/VERSION"

echo "== the translator and installer on a standalone Python"
mkdir -p "$B/python/bin" "$B/python/lib"
cp -a "$PYS/bin/python3.14" "$B/python/bin/"
tar -C "$PYS/lib" --exclude=test --exclude=idlelib --exclude=tkinter --exclude=turtledemo --exclude=ensurepip \
    --exclude=pydoc_data --exclude='config-3.14-*' --exclude='site-packages/*' --exclude='_tkinter.*' \
    --exclude='_dbm.*' -cf - python3.14 | tar -C "$B/python/lib" -xf -
cp $AS/psp/tools/mipsc.py $AS/psp/tools/pspelf.py $AS/psp/tools/nid_names.txt $AS/psp/tools/install.py "$B/tools/"
mkdir -p "$B/config"; cp config/*.py config/*.txt "$B/config/"

echo "== the launcher"
"$TOOLS/zcc" -O2 -fPIE -pie -I"$SDL/include" -idirafter /usr/include -idirafter /usr/include/x86_64-linux-gnu \
    -o "$A/usr/bin/mclr-recompiled" launcher/launcher.c "$SDL/lib/libSDL3.a" -lm -ldl -pthread -lrt

echo "== Zig"
cp -a "$ZDIR" "$B/zig"
rm -rf "$B/zig/doc"

echo "== the licences"
L=$B/licenses; mkdir -p "$L"
cp CREDITS.md LICENSE "$L/"
cp $AS/LICENSE "$L/AntStation-LICENSE.txt"; cp $AS/NOTICE "$L/AntStation-NOTICE.txt"
cp assets/DejaVu-LICENSE.txt "$L/"
cp "$(ls -d "$(readlink -f "$HT/sdl3-rel")"/../SDL3-* | head -1)/LICENSE.txt" "$L/SDL3-LICENSE.txt"
cp third_party/ffmpeg-8.0.1/COPYING.LGPLv2.1 "$L/FFmpeg-COPYING.LGPLv2.1"
cp third_party/ffmpeg-8.0.1.tar.xz "$L/"
cat > "$L/FFmpeg-BUILD.txt" <<EOF2
FFmpeg 8.0.1 (LGPL 2.1 or later), from ffmpeg-8.0.1.tar.xz beside this file (https://ffmpeg.org),
built as static libraries (lib/libav*.a; the game is linked with them on the player's computer, so they
can be replaced) with Zig 0.17.0 for x86_64-linux-gnu.2.31:

  configure --disable-programs --disable-doc --disable-everything --disable-avdevice --disable-avfilter
    --disable-avformat --disable-swresample --disable-swscale --disable-network --disable-x86asm
    --disable-inline-asm --enable-static --disable-shared --disable-autodetect --disable-iconv
    --enable-decoder=atrac3,atrac3p,atrac3pal,h264 --enable-parser=h264

and one change after configure: HAVE_SYSCTL 0 in config.h (glibc 2.31 has no sys/sysctl.h).
EOF2
cp "$ZDIR/LICENSE" "$L/Zig-LICENSE.txt"
for x in libcxx libcxxabi libunwind; do cp "$ZDIR/lib/$x/LICENSE.TXT" "$L/LLVM-$x-LICENSE.txt"; done
cp "$PYS/lib/python3.14/LICENSE.txt" "$L/Python-LICENSE.txt"

echo "== is any of the game in there?"
if find "$A" -name 'image.bin' -o -name 'EBOOT*' -o -name '*.iso' -o -name 'f_0*' | grep -q .; then echo "game files in the bundle"; exit 1; fi
if grep -l -a -F 'PSPASSET.DAT' -r "$B/lib" "$B/tools" "$A/usr/bin" 2>/dev/null | grep -q .; then echo "game strings in the bundle"; exit 1; fi

echo "== AppImage"
cat > "$A/AppRun" <<'EOF'
#!/bin/sh
HERE=$(dirname "$(readlink -f "$0")")
exec "$HERE/usr/bin/mclr-recompiled" "$@"
EOF
chmod +x "$A/AppRun"
cat > "$A/mclr-recompiled.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Midnight Club: L.A. Remix: Recompiled
Comment=The PSP game rebuilt as a native game from your own disc image
Exec=mclr-recompiled
Icon=mclr-recompiled
Categories=Game;
EOF
cp assets/icon.png "$A/mclr-recompiled.png"
ARCH=x86_64 "$HT/appimagetool-x86_64.AppImage" --no-appstream --runtime-file "$HT/appimage-runtime-x86_64" "$A" \
    "$OUT/Midnight_Club_LA_Remix_Recompiled-$REL-x86_64.AppImage" >/dev/null
ls -la "$OUT/Midnight_Club_LA_Remix_Recompiled-$REL-x86_64.AppImage"
