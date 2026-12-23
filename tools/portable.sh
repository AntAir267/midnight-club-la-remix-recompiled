#!/bin/bash
# tools/portable.sh: a build that runs on any Linux with glibc 2.31 or newer (the Steam Deck included),
# with Zig 0.17 for that glibc, SDL3 and FFmpeg static (all from AntTools' release kit). Output: build-rel/mclr. It contains the game's
# translated code, so it is for the developer's own machines and never for upload.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$PWD
# AntTools' release kit (the newest anttools-relkit-N beside this checkout, or ANT_RELKIT): Zig, static SDL3, standalone Python,
# the FFmpeg source, appimagetool and its runtime, each pinned with its source in the kit's KIT.md
RK=$(realpath "${ANT_RELKIT:-$(ls -d "$ROOT"/../anttools-relkit-* 2>/dev/null | sort -V | tail -1)}")
Z=$RK/zig-linux/zig
SDL=$RK/sdl3-rel
T=x86_64-linux-gnu.2.31
O=$ROOT/build-rel
# reproducible paths: every compile names this checkout /build and the kit /kit
PREFIX="-ffile-prefix-map=$ROOT=/build -ffile-prefix-map=$RK=/kit -ffile-prefix-map=$HOME=/build"
mkdir -p "$O/tools"
printf '#!/bin/sh\nexec %s cc -target %s %s "$@"\n' "$Z" "$T" "$PREFIX" > "$O/tools/zcc"
printf '#!/bin/sh\nexec %s ar "$@"\n' "$Z" > "$O/tools/zar"
printf '#!/bin/sh\nexec %s ranlib "$@"\n' "$Z" > "$O/tools/zranlib"
chmod +x "$O/tools/"*
# FFmpeg from the kit's tarball, configured with neutral names (its libraries keep the configure line): the tools by
# name through PATH, prefix /usr/local, installed into a staging folder with DESTDIR
FFS=$ROOT/third_party/ffmpeg-rel-clean; FF=$FFS/usr/local
if [ ! -e "$FF/lib/libavcodec.a" ]; then
    rm -rf third_party/ffmpeg-clean-build; mkdir -p third_party/ffmpeg-clean-build
    [ -d third_party/ffmpeg-clean-src/ffmpeg-8.0.1 ] || { mkdir -p third_party/ffmpeg-clean-src; tar -xJf "$RK/sources/ffmpeg-8.0.1.tar.xz" -C third_party/ffmpeg-clean-src; }
    (cd third_party/ffmpeg-clean-build; export PATH="$O/tools:$PATH"
     ../ffmpeg-clean-src/ffmpeg-8.0.1/configure --prefix=/usr/local --cc=zcc --ar=zar --ranlib=zranlib --disable-programs --disable-doc --disable-everything --disable-avdevice --disable-avfilter --disable-avformat --disable-swresample --disable-swscale --disable-network --disable-x86asm --disable-inline-asm --enable-static --disable-shared --enable-decoder=atrac3,atrac3p,atrac3pal,h264 --enable-parser=h264 --disable-autodetect --disable-iconv > ../ffmpeg-clean-configure.log 2>&1
     sed -i 's/#define HAVE_SYSCTL 1/#define HAVE_SYSCTL 0/' config.h
     make -j"${JOBS:-$(nproc)}" > ../ffmpeg-clean-make.log 2>&1; make install DESTDIR="$FFS" >> ../ffmpeg-clean-make.log 2>&1)
fi
LIBDIR=/usr/lib/x86_64-linux-gnu
# link against the system's Vulkan loader by name only: stand-in with the same exports
nm -D --defined-only "$LIBDIR/libvulkan.so.1" | awk '$2 ~ /^[TWi]$/ {print $3}' | sed 's/@.*//' | sort -u | sed 's/.*/void &(void) {}/' > "$O/stub_vulkan.c"
mkdir -p "$O/stubs"
(cd "$O" && tools/zcc -shared -fPIC -s -o stubs/libvulkan.so -Wl,-soname,libvulkan.so.1 stub_vulkan.c)
make -j"${JOBS:-$(nproc)}" JOBS="${JOBS:-$(nproc)}" O=build-rel CC="$O/tools/zcc" MARCH=-mcpu=x86_64_v2 \
  RTEXTRA="-idirafter /usr/include -idirafter /usr/include/x86_64-linux-gnu -I$SDL/include -I$FF/include" \
  LIBS="$FF/lib/libavcodec.a $FF/lib/libavutil.a $SDL/lib/libSDL3.a -L$O/stubs -lvulkan -lm -lpthread -ldl -lrt"
"$Z" objcopy --help >/dev/null 2>&1 || true
objdump -T build-rel/mclr | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1
ls -la build-rel/mclr
