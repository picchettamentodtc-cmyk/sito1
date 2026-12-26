# Firmware Access Point M5StickS3

Firmware `.bin` per **M5StickS3** (ESP32-S3-PICO-1-N8R8, 8 MB flash, 8 MB PSRAM).

All'accensione il dispositivo crea una rete Wi-Fi locale.

| Voce | Valore |
| --- | --- |
| SSID | `M5StickS3-AP` |
| Password | `m5sticks3` |
| IP | `192.168.4.1` |
| Canale | 1 |
| Client massimi | 4 |

Il display mostra SSID, password, IP e numero di client. Collegati alla rete e apri [http://192.168.4.1/](http://192.168.4.1/).

## File

- `dist/m5sticks3-ap.bin` — immagine unica da flashare a `0x0`

## Flash

Collega lo StickS3 via USB-C. Tieni premuto il tasto di accensione finché il LED verde lampeggia, poi rilascia: entra in download mode.

```bash
python3 -m esptool --chip esp32s3 --port /dev/ttyACM0 --baud 921600 write_flash 0x0 dist/m5sticks3-ap.bin
```

Su Windows la porta è di solito `COM3` o simile.

## Ricompilare

Serve ESP-IDF 5.5 per ESP32-S3.

```bash
./build.sh
```
