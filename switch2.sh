#!/usr/bin/env bash
# Builds MuseNX2.nro in Docker (image ounce-devkit). First run: also SDL2 and a small LGPL FFmpeg, from pinned sources.
set -euo pipefail
cd "$(dirname "$0")"
docker image inspect ounce-devkit >/dev/null || { echo "Falta la imagen ounce-devkit (ver README)"; exit 1; }
PKGS=03d0d7cc1d81b1a544f00b04fc748f0b8474d107; mkdir -p .deps dist
get(){ [[ -s .deps/$1 ]] || curl -fL --retry 3 -o ".deps/$1" "$2"; }
get sdl.tgz https://github.com/libsdl-org/SDL/archive/refs/tags/release-2.28.5.tar.gz
get ff.tgz https://github.com/FFmpeg/FFmpeg/archive/refs/tags/n7.1.tar.gz
R=https://raw.githubusercontent.com/devkitPro/pacman-packages/$PKGS/switch
get sdl.patch $R/SDL2/SDL2-2.28.5.patch; get ff.patch $R/ffmpeg/ffmpeg-7.1.patch; get tls.patch $R/ffmpeg/tls.patch
(cd .deps && sha256sum -c - <<S
9f0556e4a24ef5b267010038ad9e9948b62f236d5bcc4b22179f95ef62d84023  sdl.tgz
7ddad2d992bd250a6c56053c26029f7e728bebf0f37f80cf3f8a0e6ec706431a  ff.tgz
S
)
docker run --rm -i --network none -v "$PWD:/src" -e JOBS="${JOBS:-6}" --entrypoint /bin/bash ounce-devkit -s <<'D'
set -eo pipefail
export DEVKITPRO=/opt/devkitpro DEVKITA64=/opt/devkitpro/devkitA64; export PATH=$DEVKITA64/bin:$DEVKITPRO/tools/bin:$PATH
D=/src/.deps/switch2; A="-mcpu=cortex-a78c+crypto -mtp=soft -fPIC -ftls-model=local-exec"; O=$DEVKITPRO/libounce; P=$DEVKITPRO/portlibs/switch2
if [[ ! -f $D/ready ]]; then
  mkdir -p /w && cd /w && tar xzf /src/.deps/sdl.tgz && tar xzf /src/.deps/ff.tgz
  (cd SDL-release-2.28.5 && git apply -p1 /src/.deps/sdl.patch && chmod +x configure build-scripts/* && CFLAGS="$A -O2 -ffunction-sections -fdata-sections" CPPFLAGS="-D__SWITCH__ -D__SWITCH2__ -I$P/include -isystem $O/include" LDFLAGS="-L$P/lib -L$O/lib" LIBS=-lounce \
    ./configure --prefix=$D --host=aarch64-none-elf --disable-shared --enable-static --disable-power --disable-filesystem && make -j$JOBS && make install)
  (cd FFmpeg-n7.1 && git apply -p1 /src/.deps/ff.patch && git apply -p1 /src/.deps/tls.patch && ./configure --prefix=$D --disable-shared --enable-static --cross-prefix=aarch64-none-elf- --enable-cross-compile --arch=aarch64 --target-os=horizon --enable-pic \
    --extra-cflags="-D__SWITCH__ -D__SWITCH2__ -D_GNU_SOURCE -O2 $A -isystem $O/include" --extra-ldflags="-fPIE -L$O/lib" --disable-runtime-cpudetect --disable-programs --disable-debug --disable-doc --disable-autodetect --enable-neon --disable-everything --disable-avdevice --disable-avfilter --disable-network \
    --enable-swscale --enable-swresample --enable-decoder=h264,aac --enable-parser=h264,aac --enable-demuxer=mov --enable-protocol=file --enable-bsf=h264_mp4toannexb --enable-libnx && make -j$JOBS && make install)
  touch $D/ready
fi
cd /src && make -j$JOBS -f Makefile.libounce DEPS=$D
D
rm -rf dist/sd && mkdir -p dist/sd/switch/MuseNX2 && cp MuseNX2.nro dist/sd/switch/MuseNX2/
sha256sum MuseNX2.nro | tee dist/SHA256SUMS
