#!/bin/bash
# tools/portable.sh: a build that runs on any Linux with glibc 2.31 or newer (the Steam Deck included),
# with Zig 0.17 for that glibc, SDL3 and FFmpeg static. Output: build-rel/mclr. It contains the game's
# translated code, so it is for the developer's own machines and never for upload.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$PWD
HT=$ROOT/third_party/release      # Zig, static SDL3, standalone Python, appimagetool: see BUILDING.md
Z=$(readlink -f "$HT/zig-x86_64-linux-0.17.0")/zig
SDL=$(readlink -f "$HT/sdl3-rel")
T=x86_64-linux-gnu.2.31
O=$ROOT/build-rel
mkdir -p "$O/tools"
printf '#!/bin/sh\nexec %s cc -target %s "$@"\n' "$Z" "$T" > "$O/tools/zcc"
printf '#!/bin/sh\nexec %s ar "$@"\n' "$Z" > "$O/tools/zar"
printf '#!/bin/sh\nexec %s ranlib "$@"\n' "$Z" > "$O/tools/zranlib"
chmod +x "$O/tools/"*
FF=$ROOT/third_party/ffmpeg-rel-zig
if [ ! -e "$FF/lib/libavcodec.a" ]; then
    mkdir -p third_party/ffmpeg-build-zig
    (cd third_party/ffmpeg-build-zig
     ../ffmpeg-8.0.1/configure --prefix="$FF" --cc="$O/tools/zcc" --ar="$O/tools/zar" --ranlib="$O/tools/zranlib" --disable-programs --disable-doc --disable-everything --disable-avdevice --disable-avfilter --disable-avformat --disable-swresample --disable-swscale --disable-network --disable-x86asm --disable-inline-asm --enable-static --disable-shared --enable-decoder=atrac3,atrac3p,atrac3pal,h264 --enable-parser=h264 --disable-autodetect --disable-iconv > ../ffmpeg-zig-configure.log 2>&1
     sed -i 's/#define HAVE_SYSCTL 1/#define HAVE_SYSCTL 0/' config.h
     make -j12 > ../ffmpeg-zig-make.log 2>&1; make install >> ../ffmpeg-zig-make.log 2>&1)
fi
LIBDIR=/usr/lib/x86_64-linux-gnu
# link against the system's Vulkan loader by name only: stand-in with the same exports
nm -D --defined-only "$LIBDIR/libvulkan.so.1" | awk '$2 ~ /^[TWi]$/ {print $3}' | sed 's/@.*//' | sort -u | sed 's/.*/void &(void) {}/' > "$O/stub_vulkan.c"
mkdir -p "$O/stubs"
"$O/tools/zcc" -shared -fPIC -o "$O/stubs/libvulkan.so" -Wl,-soname,libvulkan.so.1 "$O/stub_vulkan.c"
make -j"${T7_JOBS:-8}" JOBS="${T7_JOBS:-8}" O=build-rel CC="$O/tools/zcc" MARCH=-mcpu=x86_64_v2 \
  RTEXTRA="-idirafter /usr/include -idirafter /usr/include/x86_64-linux-gnu -I$SDL/include -I$FF/include" \
  LIBS="$FF/lib/libavcodec.a $FF/lib/libavutil.a $SDL/lib/libSDL3.a -L$O/stubs -lvulkan -lm -lpthread -ldl -lrt"
"$Z" objcopy --help >/dev/null 2>&1 || true
objdump -T build-rel/mclr | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1
ls -la build-rel/mclr
