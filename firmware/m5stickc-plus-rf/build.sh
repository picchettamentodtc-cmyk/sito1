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
if [[ ! -f sdkconfig ]] || ! grep -q 'CONFIG_IDF_TARGET="esp32"' sdkconfig; then
  idf.py set-target esp32
fi
idf.py build

mkdir -p "$ROOT/dist"
idf.py merge-bin -o "$ROOT/dist/m5stickc-plus-rf.bin"
cp "$ROOT/build/bootloader/bootloader.bin" "$ROOT/dist/bootloader.bin"
cp "$ROOT/build/m5stickc_plus_rf.bin" "$ROOT/dist/boot.bin"
cp "$ROOT/build/partition_table/partition-table.bin" "$ROOT/dist/partition-table.bin"

echo
echo "Firmware: $ROOT/dist/m5stickc-plus-rf.bin"
ls -lh "$ROOT/dist/"*.bin
