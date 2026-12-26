# Firmware Access Point M5StickS3

Firmware `.bin` per **M5StickS3** (ESP32-S3-PICO-1-N8R8, 8 MB flash, 8 MB PSRAM).

All'accensione il dispositivo crea una rete Wi-Fi locale, avvia Bluetooth LE e prepara un modem cellulare PPPoS.

| Voce | Valore |
| --- | --- |
| SSID | `M5StickS3-AP` |
| Password | `m5sticks3` |
| IP | `192.168.4.1` |
| Canale | 1 |
| Client massimi | 4 |
| BLE | NimBLE, nome `M5StickS3` |
| Modem | `esp_modem` UART1, Grove TX G9 / RX G10, APN `internet` |

Il display mostra SSID, password, IP, client, stato BLE e stato modem. Collegati alla rete e apri [http://192.168.4.1/](http://192.168.4.1/).

ESP32-S3 ha solo Bluetooth Low Energy: lo stack usato è NimBLE. Il servizio GATT `0xFFF0` espone lo stato AP sulla caratteristica `0xFFF1`.

Lo StickS3 non ha un modem cellulare integrato. Il firmware inizializza `esp_modem` sulla porta Grove. Se il modem non risponde, AP e BLE restano attivi e lo stato modem diventa `assente`.

## File

- `dist/m5sticks3-ap.bin` — immagine unica da flashare a `0x0`
- `dist/bootloader.bin` — bootloader, offset `0x0`
- `dist/partition-table.bin` — tabella partizioni, offset `0x8000`
- `dist/nvs.bin` — partizione NVS vuota, offset `0x9000`
- `dist/boot.bin` — applicazione nella partizione di boot, offset `0x10000`

## Flash

Collega lo StickS3 via USB-C. Tieni premuto il tasto di accensione finché il LED verde lampeggia, poi rilascia: entra in download mode.

```bash
python3 -m esptool --chip esp32s3 --port /dev/ttyACM0 --baud 921600 write_flash 0x0 dist/m5sticks3-ap.bin
```

Oppure i binari separati:

```bash
python3 -m esptool --chip esp32s3 --port /dev/ttyACM0 --baud 921600 write_flash \
  0x0 dist/bootloader.bin \
  0x8000 dist/partition-table.bin \
  0x9000 dist/nvs.bin \
  0x10000 dist/boot.bin
```

Su Windows la porta è di solito `COM3` o simile.

## Ricompilare

Serve ESP-IDF 5.5 per ESP32-S3.

```bash
./build.sh
```
