# Firmware modem portatile M5StickS3

Firmware `.bin` per **M5StickS3** (ESP32-S3-PICO-1-N8R8, 8 MB flash, 8 MB PSRAM).

Lo Stick crea un hotspot Wi-Fi e condivide Internet verso i client con NAT. L'uplink puo essere:

1. una rete Wi-Fi a 2,4 GHz gia esistente, oppure l'hotspot del telefono (nessun hardware extra);
2. un modem cellulare UART/PPP sulla porta Grove, se il Wi-Fi non e disponibile.

| Voce | Valore di fabbrica |
| --- | --- |
| SSID hotspot | `M5StickS3-AP` |
| Password hotspot | `m5sticks3` |
| IP | `192.168.4.1` |
| Client massimi | 4 |
| BLE | NimBLE, nome `M5StickS3` |
| Modem | UART Grove TX G9 / RX G10, APN `internet` |

Il display mostra hotspot, uplink, segnale, client, batteria, BLE, modem e, nella pagina indirizzi, IP uplink, gateway, DNS e IP pubblico. Collegati all'hotspot e apri la pagina all'IP dell'hotspot, di fabbrica [http://192.168.4.1/](http://192.168.4.1/).

## Configurazione

La pagina in italiano permette di:

- cercare le reti vicine e scegliere l'uplink;
- impostare la password della rete uplink;
- cambiare nome e password dell'hotspot;
- attivare il modem, scegliere il modello, impostare APN e PIN SIM;
- impostare IP e subnet dell'hotspot, intervallo DHCP, lease e server DNS;
- prenotare un IP DHCP per un MAC;
- usare un IP statico sull'uplink Wi-Fi;
- accendere o spegnere il BLE, cambiarne il nome e richiedere un PIN.

KEY1 cambia pagina sul display: stato, indirizzi, Bluetooth, firewall. Sulla pagina Bluetooth, KEY2 accende o spegne il BLE e riavvia. Sulla pagina firewall, KEY2 chiude l'avviso di un dispositivo nuovo.

Il firewall e un modulo che si puo spegnere dalla pagina. Di fabbrica e acceso sul profilo standard: blocca le connessioni in ingresso dall'uplink e lascia passare le risposte alle richieste dei client. Si possono bloccare o consentire singoli MAC, togliere Internet a un client, bloccare IP, reti e porte di destinazione, e bloccare domini dal DNS. L'isolamento dei client e opzionale. I profili sono aperto, standard e rigido. Il profilo rigido isola i client e blocca i dispositivi sconosciuti. Ogni client puo avere un limite in kbit/s e una fascia oraria. L'orario vale solo dopo la sincronizzazione NTP, quindi serve un uplink. Il registro e su `/fwlog`. Le regole restano in NVS.

Da nRF Connect il servizio `FFF0` espone stato (`FFF1`), uplink (`FFF2`), hotspot (`FFF3`), IP (`FFF4`) e salvataggio (`FFF5`). Le password si possono scrivere, non rileggere. Se il PIN e attivo, il display mostra il codice durante l'associazione.

L'ESP32-S3 ha solo Bluetooth Low Energy. Il tethering Bluetooth classico (PAN) non e disponibile: serve il Bluetooth Classic, che questo chip non ha.

Le impostazioni restano in NVS. La pagina non mostra le password o il PIN gia salvati: lascia il campo vuoto per non cambiarli.

Finche non c'e uplink, il DNS dell'hotspot apre il portale di configurazione. Quando l'uplink e attivo, il DNS inoltra le richieste e i controlli di connettivita dei telefoni ricevono la risposta normale, cosi la navigazione non resta bloccata sul portale.

Priorita uplink: Wi-Fi se connesso, altrimenti modem. Entrambi ritentano da soli.

## Modem supportati

UART 3,3 V, PPP. Scegli il profilo dalla pagina web.

| Profilo | Moduli |
| --- | --- |
| Generico | modem AT Hayes con PPP, se i comandi base rispondono |
| SIM7600 | SIMCom SIM7600 |
| A7670 | SIMCom A7670 su UART, stesso profilo SIM7600 |
| SIM800 | SIMCom SIM800 |
| BG96 | Quectel BG96 |
| SIM7000 | SIMCom SIM7000 |
| SIM7070 | SIMCom SIM7070 |

Non sono supportati i modem solo USB (A7670 USB, EC20 USB) e i moduli senza PPP.

### Collegamento Grove

Porta Grove HY2.0-4P dello StickS3:

| Grove | StickS3 | Modem |
| --- | --- | --- |
| Nero | GND | GND |
| Rosso | 5V | 5V, solo se il modulo assorbe meno di circa 0,38 A |
| Giallo | G9 TX | RX del modem |
| Bianco | G10 RX | TX del modem |

Incrocia TX e RX. UART a 3,3 V: se il modem e a 5 V serve un adattatore di livello. Molti moduli LTE hanno picchi oltre 0,38 A: in quel caso alimenta il modem a parte e unisci solo GND, TX e RX. All'avvio il firmware abilita i 5 V sulla Grove se il pin non e gia alimentato dall'esterno.

## File

- `dist/m5sticks3-ap.bin` — immagine unica da flashare a `0x0`
- `dist/bootloader.bin` — bootloader, offset `0x0`
- `dist/partition-table.bin` — tabella partizioni, offset `0x8000`
- `dist/nvs.bin` — partizione NVS vuota, offset `0x9000`
- `dist/boot.bin` — applicazione nella partizione di boot, offset `0x10000`

La NVS vuota cancella una configurazione precedente. Per un aggiornamento che conserva le impostazioni, flasha bootloader, tabella e applicazione senza riscrivere `nvs.bin`.

## Flash

Collega lo StickS3 via USB-C. Tieni premuto il tasto di accensione finche il LED verde lampeggia, poi rilascia: entra in download mode.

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

Su Windows la porta e di solito `COM3` o simile.

## Primo avvio

1. Accendi lo Stick e collegati all'hotspot `M5StickS3-AP` con la password di fabbrica.
2. Apri `http://192.168.4.1/`.
3. Cerca la rete Wi-Fi o l'hotspot del telefono, inserisci la password e salva.
4. Dopo il riavvio, ricollegati all'hotspot dello Stick. I client usano Internet quando il display indica uplink connesso.

Per il modem: collegalo come sopra, imposta modello, APN e PIN, salva. Se il Wi-Fi uplink e attivo il modem resta in attesa.

## Limiti

- Solo Wi-Fi a 2,4 GHz. Niente reti aziendali WPA2-Enterprise.
- Hotspot e uplink condividono la stessa radio: la banda e quella di un ESP32-S3, non di un router.
- Massimo 4 client.
- Lo StickS3 non ha un modem cellulare interno.
- La percentuale batteria e una stima dalla tensione.
- Il firewall filtra IPv4 sull'hotspot e sull'uplink. Non e un firewall da router: niente ispezione profonda, niente IPv6, tabella connessioni piccola.
- Il limite di banda scarta pacchetti oltre la soglia, non modella la coda di un router.
- Gli orari restano inattivi finche l'orologio non e sincronizzato.

## Ricompilare

Serve ESP-IDF 5.5 per ESP32-S3.

```bash
./build.sh
```
