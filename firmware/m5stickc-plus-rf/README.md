# Rilevamento Stick RF 2in1

Firmware per **M5StickC Plus** e **M5StickC Plus2** con il modulo **Stick_RF 2in1 v1.0** (CC1101 + NRF24).

All'avvio il programma riconosce la scheda, legge gli identificativi delle due radio e mostra lo stato sul display. Non trasmette e non cattura traffico radio.

| Voce | Valore |
| --- | --- |
| Host | StickC Plus / Plus2, ESP32 |
| Modulo | Stick_RF 2in1, switch CC1101 / NRF24 |
| SPI | SCK G0, MOSI G32, MISO G33 |
| Controllo | CS G26, CE/GDO0 G25 |
| Display | ST7789 135x240 |

Collega il modulo all'header a 8 pin e il cavo Grove. Spegni lo Stick prima di spostare lo switch. Il firmware riesegue la lettura ogni 2 secondi e quando premi BtnA o BtnB.

La scheda viene distinta dalla presenza dell'AXP192: se risponde è uno StickC Plus, altrimenti Plus2.

## File

- `dist/m5stickc-plus-rf.bin` — immagine unica da flashare a `0x0`
- `dist/bootloader.bin` — bootloader, offset `0x1000`
- `dist/partition-table.bin` — tabella partizioni, offset `0x8000`
- `dist/boot.bin` — applicazione, offset `0x10000`

Su ESP32 il bootloader sta a `0x1000`, non a `0x0`.

## Flash

```bash
python3 -m esptool --chip esp32 --port /dev/ttyUSB0 --baud 115200 write_flash 0x0 dist/m5stickc-plus-rf.bin
```

## Ricompilare

Serve ESP-IDF 5.5 per ESP32.

```bash
./build.sh
```
