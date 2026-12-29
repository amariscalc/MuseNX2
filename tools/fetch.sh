#!/usr/bin/env bash
# MuseNX2 — SPDX-License-Identifier: MIT
# Downloads the pinned sources to .deps/ and checks them. bash tools/fetch.sh [switch|mbedtls|sdk]...
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .deps
PACKAGES=03d0d7cc1d81b1a544f00b04fc748f0b8474d107   # devkitPro/pacman-packages
SDK=b09e6df2566593e463a9181512e1d3314ec480c9        # meta/muse-gadget-sdk
get() {  # file sha256 url
  if [[ ! -s .deps/$1 ]]; then curl -fL --retry 3 -sS -o ".deps/$1.part" "$3" && mv ".deps/$1.part" ".deps/$1"; fi
  echo "$2  .deps/$1" | sha256sum -c --quiet - || { rm -f ".deps/$1"; echo "$1: la suma no coincide" >&2; exit 1; }
}
mbedtls() { get mbedtls.tar.bz2 4a11f1777bb95bf4ad96721cac945a26e04bf19f57d905f241fe77ebeddf46d8 https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.5/mbedtls-3.6.5.tar.bz2; }
for what in "${@:-switch}"; do case $what in
  switch)
    get sdl.tgz 9f0556e4a24ef5b267010038ad9e9948b62f236d5bcc4b22179f95ef62d84023 https://github.com/libsdl-org/SDL/archive/refs/tags/release-2.28.5.tar.gz
    get ff.tgz 7ddad2d992bd250a6c56053c26029f7e728bebf0f37f80cf3f8a0e6ec706431a https://github.com/FFmpeg/FFmpeg/archive/refs/tags/n7.1.tar.gz
    R=https://raw.githubusercontent.com/devkitPro/pacman-packages/$PACKAGES/switch
    get sdl.patch eb2da665a014dc540ad3dfeb62b3f7c5e15ae090ebdd631fe8b78c1f272c7aa0 $R/SDL2/SDL2-2.28.5.patch
    get ff.patch 1792380b992e3554a4abcddf0d7b395bfd8c118ac7c6e38c8f2fb0d39753a390 $R/ffmpeg/ffmpeg-7.1.patch
    get tls.patch 57ea7ec8ed26d13d3172d0fd589b7883d22f0c180d50b7434fcc73fb2b3ab7d7 $R/ffmpeg/tls.patch
    mbedtls ;;
  mbedtls) mbedtls; [[ -d .deps/mbedtls-3.6.5 ]] || tar -xjf .deps/mbedtls.tar.bz2 -C .deps ;;
  sdk) [[ -d .deps/muse-gadget-sdk ]] || { git init -q .deps/muse-gadget-sdk && git -C .deps/muse-gadget-sdk fetch -q --depth 1 https://github.com/meta/muse-gadget-sdk $SDK && git -C .deps/muse-gadget-sdk checkout -q FETCH_HEAD; } ;;
  *) echo "no se conoce: $what" >&2; exit 2 ;;
esac; done
