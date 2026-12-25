#!/bin/bash
# tools/release/linux.sh OUT_DIR: the Linux download (an AppImage), with no part of the game in it, on the AntStation
# Toolkit (third_party/antstation: its runtime, translator and installer; config/ and game/ are Midnight Club's). It runs
# tools/portable.sh first: the runtime is built with Zig for glibc 2.31, from AntTools' release kit (the newest
# anttools-relkit-N beside this checkout, or ANT_RELKIT; its KIT.md lists each part and its source). It needs this developer's translated
# game only to link the check build: nothing under gen/ or image.bin goes into the bundle (the check at the end enforces
# it). Compiles use /build and /kit for the source folders (reproducible paths), the shipped programs and libraries are
# stripped, Python's bytecode is left out (it is made on the player's computer), and the maintainer's release check
# (tools/release/audit.sh) runs over the finished AppImage last.
set -euo pipefail
export LC_ALL=C
cd "$(dirname "$0")/../.."
ROOT=$PWD
OUT=$(realpath -m "${1:?usage: linux.sh OUT_DIR}")
RK=$(realpath "${ANT_RELKIT:-$(ls -d "$ROOT"/../anttools-relkit-* 2>/dev/null | sort -V | tail -1)}")
ZDIR=$RK/zig-linux; Z=$ZDIR/zig
SDL=$RK/sdl3-rel; FF=$ROOT/third_party/ffmpeg-rel-clean/usr/local
PYS=$RK/python
STRIP=${STRIP:-strip}
T=x86_64-linux-gnu.2.31
# the shipped objects again, with today's compiler flags (the translated game's objects stay: they are never shipped)
rm -rf build-rel/rt build-rel/game build-rel/anttools build-rel/tools
tools/portable.sh
TOOLS=$ROOT/build-rel/tools
REL=$(cat tools/release/VERSION)
A=$OUT/AppDir; B=$A/usr/lib/mclr-recompiled
rm -rf "$A"
mkdir -p "$B/lib/stubs" "$B/include" "$B/tools" "$A/usr/bin"

echo "== the runtime and its libraries"
# the toolkit's runtime and Midnight Club's own code: only objects of today's sources (build-rel/ keeps older ones)
# (the list from the Makefile, so it follows the toolkit: v0.12.0 adds its hang watch and AntTools' parts)
OBJS=$(make -s --no-print-directory O=build-rel shipped-objs)
for o in $OBJS; do [ -f "$o" ] || { echo "linux.sh: $o wasn't built"; exit 1; }; done
"$Z" ar rcs "$B/lib/libruntime.a" $OBJS
cp "$SDL/lib/libSDL3.a" "$FF/lib/libavcodec.a" "$FF/lib/libavutil.a" "$B/lib/"
"$STRIP" --strip-debug "$B/lib/"*.a
cp build-rel/stubs/libvulkan.so "$B/lib/stubs/"
AS=third_party/antstation
cp $AS/psp/runtime/cpu.h "$B/include/"
echo "mclr-recompiled $(date -u +%Y-%m-%d) $(git rev-parse --short HEAD)|$REL" > "$B/VERSION"

echo "== the translator and installer on a standalone Python"
mkdir -p "$B/python/bin" "$B/python/lib"
cp -a "$PYS/bin/python3.14" "$B/python/bin/"
tar -C "$PYS/lib" --exclude=test --exclude=idlelib --exclude=tkinter --exclude=turtledemo --exclude=ensurepip \
    --exclude=pydoc_data --exclude='config-3.14-*' --exclude='site-packages/*' --exclude='_tkinter.*' \
    --exclude=__pycache__ --exclude='*.pyc' \
    --exclude='_dbm.*' -cf - python3.14 | tar -C "$B/python/lib" -xf -
cp $AS/psp/tools/mipsc.py $AS/psp/tools/pspelf.py $AS/psp/tools/nid_names.txt "$B/tools/"
cp tools/release/install.py "$B/tools/"      # (AntStation's own, ahead of its v0.16.0: once the pin has it, take it from there)
mkdir -p "$B/config"; cp config/*.py config/*.txt "$B/config/"

echo "== the launcher"
"$TOOLS/zcc" -O2 -s -fPIE -pie -I"$SDL/include" -idirafter /usr/include -idirafter /usr/include/x86_64-linux-gnu \
    -o "$A/usr/bin/mclr-recompiled" launcher/launcher.c "$SDL/lib/libSDL3.a" -lm -ldl -pthread -lrt

echo "== Zig"
cp -a "$ZDIR" "$B/zig"
rm -rf "$B/zig/doc"

echo "== the licences"
L=$B/licenses; mkdir -p "$L"
cp CREDITS.md LICENSE "$L/"
cp $AS/LICENSE "$L/AntStation-LICENSE.txt"; cp $AS/NOTICE "$L/AntStation-NOTICE.txt"
cp assets/DejaVu-LICENSE.txt "$L/"
cp "$SDL/LICENSE.txt" "$L/SDL3-LICENSE.txt"
cp third_party/ffmpeg-clean-src/ffmpeg-8.0.1/COPYING.LGPLv2.1 "$L/FFmpeg-COPYING.LGPLv2.1"
cp "$RK/sources/ffmpeg-8.0.1.tar.xz" "$L/"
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
mkdir -p "$L/Python-notices"; cp "$RK/notices/"*.txt "$L/Python-notices/"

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
if find "$A" -name '*.pyc' -o -name __pycache__ | grep -q .; then echo "Python bytecode in the bundle"; exit 1; fi
APP=$OUT/Midnight_Club_LA_Remix_Recompiled-$REL-x86_64.AppImage
rm -f "$APP"
ARCH=x86_64 "$RK/appimagetool-x86_64.AppImage" --no-appstream --runtime-file "$RK/appimage-runtime-x86_64" "$A" "$APP" >/dev/null

echo "== the release check, last: the finished AppImage, unpacked again"
X=$OUT/audit; rm -rf "$X"; mkdir -p "$X"
off=$(python3 -I -c "import struct,sys; d=open(sys.argv[1],'rb').read(64); o,=struct.unpack_from('<Q',d,0x28); e,n=struct.unpack_from('<HH',d,0x3A); print(o+e*n)" "$APP")
head -c "$off" "$APP" > "$X/runtime"
unsquashfs -q -n -o "$off" -d "$X/squashfs-root" "$APP" > /dev/null
# (audit.sh is the maintainer's own check, not in the public copy; a public copy builds without it)
if [ -f tools/release/audit.sh ]; then
    bash tools/release/audit.sh "$X" || { echo "linux.sh: the release check failed (above): no AppImage"; rm -f "$APP"; exit 1; }
else echo "linux.sh: no tools/release/audit.sh here (a public copy): the release check is skipped"; fi
rm -rf "$X"
(cd "$OUT" && sha256sum "$(basename "$APP")" > "$(basename "$APP").sha256")
ls -la "$APP"
