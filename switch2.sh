#!/usr/bin/env bash
# Builds MuseNX2.nro and its SD package with Docker and the image `ounce-devkit`, as NUPlay does.
#   bash switch2.sh          JOBS=8 bash switch2.sh          IMAGE=other bash switch2.sh
set -euo pipefail
cd "$(dirname "$0")"
IMAGE=${IMAGE:-ounce-devkit}
export JOBS=${JOBS:-6}
docker image inspect "$IMAGE" >/dev/null 2>&1 || {
  echo "Falta la imagen $IMAGE:"; echo "  git clone --depth 1 https://github.com/ouncebrew/ounce-devkit && docker build -t ounce-devkit ounce-devkit"; exit 1; }
bash tools/fetch.sh switch
docker run --rm --network none -v "$PWD:/src" -e JOBS --entrypoint /bin/bash "$IMAGE" /src/tools/build-switch2.sh
python3 tools/package.py
