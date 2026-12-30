#!/usr/bin/env bash
# MuseNX2 — SPDX-License-Identifier: MIT. Linux and macOS: puts the bridge in an ESP32-S3. See flash_bridge.py.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
venv="${XDG_CACHE_HOME:-$HOME/.cache}/musenx2-esptool"
command -v python3 >/dev/null || { echo "Falta python3 / python3 is missing"; exit 1; }
if ! "$venv/bin/python" -c 'import esptool, serial' 2>/dev/null; then
    python3 -m venv "$venv" || { echo "sudo apt install python3-venv"; exit 1; }
    "$venv/bin/python" -m pip install --quiet 'esptool==4.8.1'
fi
exec "$venv/bin/python" "$here/flash_bridge.py" "$@"
