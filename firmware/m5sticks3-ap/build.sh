#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
IDF_PATH="${IDF_PATH:-$HOME/esp/esp-idf}"

if [[ ! -f "$IDF_PATH/export.sh" ]]; then
  echo "ESP-IDF non trovato in $IDF_PATH" >&2
  exit 1
fi

# shellcheck disable=SC1091
source "$IDF_PATH/export.sh"

cd "$ROOT"
idf.py set-target esp32s3
idf.py build
idf.py merge-bin -o "$ROOT/dist/m5sticks3-ap.bin"

echo
echo "Firmware: $ROOT/dist/m5sticks3-ap.bin"
ls -lh "$ROOT/dist/m5sticks3-ap.bin"
