#!/usr/bin/env bash
# MuseNX2 — SPDX-License-Identifier: MIT
# Runs inside the ounce-devkit image, the one that NUPlay uses, with the repository in /src. switch2.sh starts it.
# The first time it builds SDL2, a small LGPL FFmpeg and Mbed TLS into .deps/switch2, with the recipes of devkitPro;
# after that it only builds MuseNX2.
set -eo pipefail
SRC=${SRC:-/src} WORK=${WORK:-/tmp/work} JOBS=${JOBS:-6}
export DEVKITPRO=/opt/devkitpro DEVKITA64=/opt/devkitpro/devkitA64
export PATH=$DEVKITA64/bin:$DEVKITPRO/tools/bin:$PATH
D=$SRC/.deps/switch2 O=$DEVKITPRO/libounce P=$DEVKITPRO/portlibs/switch2
RECIPE=3   # change it when something below changes
no() { echo "MuseNX2: $1" >&2; exit 1; }
[[ -d $O ]] || no "la imagen no tiene libounce en $O: no es ounce-devkit"
[[ -f $O/switch2_rules && -f $O/switch2_cpu.mk && -f $O/lib/libounce.a ]] || no "libounce no está entera en la imagen: vuelve a crearla con docker build --no-cache"
for t in aarch64-none-elf-gcc aarch64-none-elf-g++ elf2nro nacptool make git tar; do command -v $t >/dev/null || no "a la imagen le falta $t"; done
for f in EGL/egl.h; do [[ -f $P/include/$f ]] || no "a la imagen le falta $f (portlibs de Switch 2)"; done
[[ -w $SRC ]] || no "no se puede escribir en la carpeta del proyecto"
CPU=$(sed -n 's/^SWITCH2_CPU[[:space:]]*:=[[:space:]]*//p' "$O/switch2_cpu.mk")
A="$CPU -mtp=soft -fPIC -ftls-model=local-exec"
C="-D__SWITCH__ -D__SWITCH2__ -isystem $O/include"
if [[ $(cat "$D/ready" 2>/dev/null) != "$RECIPE $(aarch64-none-elf-gcc -dumpversion)" ]]; then
  echo ">>> Dependencias (solo la primera vez)"
  rm -rf "$D" "$WORK"; mkdir -p "$D" "$WORK"; cd "$WORK"
  tar -xzf "$SRC/.deps/sdl.tgz"; tar -xzf "$SRC/.deps/ff.tgz"; tar -xjf "$SRC/.deps/mbedtls.tar.bz2"
  echo ">>> Mbed TLS"
  make -s -C mbedtls-3.6.5 -j"$JOBS" lib CC=aarch64-none-elf-gcc AR=aarch64-none-elf-ar \
    CFLAGS="$A $C -O2 -ffunction-sections -fdata-sections -I$SRC/third_party/mbedtls -DMBEDTLS_USER_CONFIG_FILE='\"musenx2_mbedtls_config.h\"'"
  mkdir -p "$D/lib" "$D/include"; cp mbedtls-3.6.5/library/*.a "$D/lib/"; cp -r mbedtls-3.6.5/include/{mbedtls,psa} "$D/include/"
  echo ">>> SDL2"
  (cd SDL-release-2.28.5 && git apply -p1 "$SRC/.deps/sdl.patch" && git apply -p1 "$SRC/tools/patches/sdl-switch-audio.patch" && chmod +x configure build-scripts/* &&
    CFLAGS="$A -O2 -ffunction-sections -fdata-sections" CPPFLAGS="$C -I$P/include" LDFLAGS="-L$P/lib -L$O/lib" LIBS=-lounce \
      ./configure -q --prefix="$D" --host=aarch64-none-elf --disable-shared --enable-static --disable-power --disable-filesystem &&
    make -s -j"$JOBS" && make -s install) >"$D/sdl.log" 2>&1 || { tail -30 "$D/sdl.log"; exit 1; }
  echo ">>> FFmpeg"
  (cd FFmpeg-n7.1 && git apply -p1 "$SRC/.deps/ff.patch" && git apply -p1 "$SRC/.deps/tls.patch" && chmod +x configure ffbuild/*.sh &&
    ./configure --prefix="$D" --disable-shared --enable-static --cross-prefix=aarch64-none-elf- --enable-cross-compile --arch=aarch64 --target-os=horizon --enable-pic \
      --extra-cflags="$C -D_GNU_SOURCE -O2 $A" --extra-ldflags="-fPIE -L$O/lib" --disable-runtime-cpudetect --disable-programs --disable-debug --disable-doc --disable-autodetect \
      --enable-neon --disable-everything --disable-avdevice --disable-avfilter --disable-network --enable-swscale --enable-swresample \
      --enable-decoder=h264,aac --enable-parser=h264,aac --enable-demuxer=mov --enable-protocol=file --enable-bsf=h264_mp4toannexb --enable-libnx &&
    make -s -j"$JOBS" && make -s install) >"$D/ffmpeg.log" 2>&1 || { tail -30 "$D/ffmpeg.log"; exit 1; }
  echo "$RECIPE $(aarch64-none-elf-gcc -dumpversion)" > "$D/ready"
fi
echo ">>> MuseNX2"
cd "$SRC" && make -s -j"$JOBS" -f Makefile.libounce DEPS="$D"
