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
if [[ ! -f sdkconfig ]] || ! grep -q 'CONFIG_IDF_TARGET="esp32s3"' sdkconfig; then
  idf.py set-target esp32s3
fi
idf.py build

mkdir -p "$ROOT/dist"
idf.py merge-bin -o "$ROOT/dist/m5sticks3-ap.bin"
cp "$ROOT/build/bootloader/bootloader.bin" "$ROOT/dist/bootloader.bin"
cp "$ROOT/build/m5sticks3_ap.bin" "$ROOT/dist/boot.bin"
cp "$ROOT/build/partition_table/partition-table.bin" "$ROOT/dist/partition-table.bin"

NVS_SIZE="$(python - "$IDF_PATH" "$ROOT/build/partition_table/partition-table.bin" <<'PY'
import re, subprocess, sys
idf_path, table = sys.argv[1], sys.argv[2]
out = subprocess.check_output(
    [sys.executable, f"{idf_path}/components/partition_table/gen_esp32part.py", table],
    text=True,
)
for line in out.splitlines():
    if line.startswith("nvs,"):
        raw = line.split(",")[4].strip()
        match = re.fullmatch(r"(0x[0-9a-fA-F]+|\d+)([KMG]?)", raw)
        if not match:
            raise SystemExit(f"Dimensione NVS non valida: {raw}")
        value = int(match.group(1), 0)
        value *= {"": 1, "K": 1024, "M": 1024 ** 2, "G": 1024 ** 3}[match.group(2)]
        print(value)
        break
else:
    raise SystemExit("Partizione NVS non trovata")
PY
)"

NVS_CSV="$(mktemp)"
printf 'key,type,encoding,value\n' > "$NVS_CSV"
python -m esp_idf_nvs_partition_gen generate "$NVS_CSV" "$ROOT/dist/nvs.bin" "$NVS_SIZE"
rm -f "$NVS_CSV"

if [[ ! -f "$ROOT/dist/nvs.bin" ]]; then
  echo "Generazione nvs.bin fallita" >&2
  exit 1
fi
NVS_BYTES="$(wc -c < "$ROOT/dist/nvs.bin")"
if [[ "$NVS_BYTES" -ne "$NVS_SIZE" ]]; then
  echo "nvs.bin ha dimensione $NVS_BYTES, attesa $NVS_SIZE" >&2
  exit 1
fi

echo
echo "Binari prodotti:"
ls -lh "$ROOT/dist/"*.bin
