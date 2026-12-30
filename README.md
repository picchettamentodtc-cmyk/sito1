# MercuriuSearch

Negozio di abbigliamento. Il sito pubblicato è in `mercuriusearch/`. Include il catalogo MercuriuSearch e, dal negozio Next.js di `bb97f31`, le pagine privacy, termini e cookie più i capi Mercury Wool Overcoat e Mercury Runner.

Ingresso, collezione, negozio con filtri, scheda, carrello, checkout dimostrativo, sezioni dedicate, cura e taglie, spedizioni, resi e lookbook.

## Avvio locale

```bash
cd mercuriusearch
python3 server.py
```

Apri http://localhost:8765/.

## Pagine

- `index.html` — ingresso, sezioni e iscrizione notifiche
- `home.html` — collezione e pezzi in evidenza
- `negozio.html` — filtri per categoria, taglia, formato, colore e prezzo
- `prodotto.html?id=` — scheda
- `carrello.html` — quantità e riepilogo
- `checkout.html` — spedizione, senza addebito
- `cura/` — guida taglie e cura dei capi
- `spedizioni/` — tempi, costi e ritiro
- `resi/` — politica resi
- `privacy/` — informativa privacy
- `termini/` — termini e condizioni
- `cookie/` — cookie e memoria locale
- `marchio.html` — storia del marchio
- `lab.html` — Lab Custom
- `lookbook/` — tre look della collezione
- `profumi/` — i tre flaconi della casa
- `old-school/`, `pellicce-vere/`, `valerio-moda/`, `accessori/`, `scarpe/`, `strada/` — sezioni dedicate

Categorie in negozio: abbigliamento, Shorts, Calzini, Cappelli, Scarpe, Accessori, Profumi, Vestiti da sposa.

## SEO

- `robots.txt` — Allow `/`, Disallow `/data/` e `/api/`
- `sitemap.xml` — pagine e schede prodotto
- meta canonical, description e Open Graph su ogni pagina HTML

URL pubblico: https://mercuriusearch.ita.com

## Ampliare il catalogo

1. Aggiungi immagini in `mercuriusearch/assets/products/`
2. Aggiungi l’oggetto in `mercuriusearch/js/products.js` (`products`)
3. Se è una categoria nuova: inseriscila in `categoryOrder` e in `careNotes`
4. Opzionale: pagina sezione in una cartella con `index.html` e voce in header/footer
5. Opzionale: entry board su `index.html` / `home.html` e link nel lookbook

Il checkout non invia ordini e non addebita pagamenti. Per una richiesta vera: `smlbresciani@gmail.com`.

## Firmware M5StickS3

Modem portatile ESP32-S3 per M5StickS3: `firmware/m5sticks3-ap/`. L'hotspot condivide Internet da una rete Wi-Fi a 2,4 GHz o da un modem Grove. Il file da flashare è `firmware/m5sticks3-ap/dist/m5sticks3-ap.bin`. I binari separati sono `bootloader.bin`, `partition-table.bin`, `nvs.bin` e `boot.bin` nella stessa cartella. Configurazione da `http://192.168.4.1/`.

Rilevamento Stick RF 2in1 per M5StickC Plus / Plus2: `firmware/m5stickc-plus-rf/`. Il file da flashare è `firmware/m5stickc-plus-rf/dist/m5stickc-plus-rf.bin`.
