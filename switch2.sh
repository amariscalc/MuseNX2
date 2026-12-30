#!/usr/bin/env bash
# Builds MuseNX2.nro and its SD package with Docker and the image `ounce-devkit`, as NUPlay does.
#   bash switch2.sh            build; the first time it also builds the libraries, and after that only what has changed
#   bash switch2.sh doctor     only checks that all it needs is here
#   bash switch2.sh clean      forgets MuseNX2's objects (clean all: the libraries too)
#   JOBS=8 bash switch2.sh     IMAGE=other bash switch2.sh
set -euo pipefail
cd "$(dirname "$0")"
IMAGE=${IMAGE:-ounce-devkit}
export JOBS=${JOBS:-$(n=$(nproc 2>/dev/null || echo 6); echo $((n > 8 ? 8 : n)))}
no() { echo "MuseNX2: $1" >&2; shift; for l in "$@"; do echo "  $l" >&2; done; exit 1; }
case ${1:-} in
  clean) rm -rf build/switch2 MuseNX2.nro; if [[ ${2:-} == all ]]; then rm -rf .deps/switch2; fi; echo "Limpio."; exit 0 ;;
  ""|doctor) ;;
  *) no "no conozco «$1»" "bash switch2.sh [doctor | clean | clean all]" ;;
esac
# What usually goes wrong, before it does.
! grep -q $'\r' tools/build-switch2.sh Makefile.libounce || no "los archivos tienen finales de línea de Windows" "git config core.autocrlf false && git rm -rq --cached . && git reset --hard"
for t in python3 curl tar; do command -v $t >/dev/null || no "falta $t" "sudo apt install $t"; done
command -v docker >/dev/null || no "falta Docker" "Con Docker Desktop: Settings > Resources > WSL integration, y activa tu distribución."
if ! why=$(docker info 2>&1 >/dev/null); then
  case $why in
    *"permission denied"*) no "tu usuario no puede usar Docker" "sudo usermod -aG docker \$USER, y abre otra terminal" ;;
    *) no "Docker no está en marcha" "Abre Docker Desktop, o: sudo service docker start" ;;
  esac
fi
docker image inspect "$IMAGE" >/dev/null 2>&1 || no "falta la imagen $IMAGE (es la misma que usa NUPlay)" "git clone --depth 1 https://github.com/ouncebrew/ounce-devkit && docker build -t ounce-devkit ounce-devkit"
free=$(df -Pk . | awk 'NR==2 {print int($4 / 1024)}')
need=600; [[ -f .deps/switch2/ready ]] || need=3000
((free > need)) || no "hay $free MB libres y hacen falta unos $need"
[[ ! -e .deps/switch2 || -w .deps/switch2 ]] || no "la carpeta .deps/switch2 es de otro usuario (una compilación anterior como root)" "sudo chown -R \$USER .deps build"
[[ ! -e build || -w build ]] || no "la carpeta build es de otro usuario" "sudo chown -R \$USER .deps build"
echo "Todo en su sitio: imagen $IMAGE ($(docker image inspect -f '{{.Id}}' "$IMAGE" | cut -c8-19)), $free MB libres, $JOBS tareas."
[[ ${1:-} != doctor ]] || exit 0
bash tools/fetch.sh switch
docker run --rm --network none --user "$(id -u):$(id -g)" -v "$PWD:/src" -e JOBS -e HOME=/tmp --entrypoint /bin/bash "$IMAGE" /src/tools/build-switch2.sh
python3 tools/package.py
