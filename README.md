# Mercury Search

Negozio statico di abbigliamento. Ingresso, collezione, negozio con filtri, scheda, carrello, checkout dimostrativo, cura e taglie, spedizioni, resi e pagina del marchio.

Pagine:

- `index.html` — ingresso, sezioni e iscrizione notifiche
- `home.html` — collezione e pezzi in evidenza
- `negozio.html` — filtri per categoria, taglia, formato, colore e prezzo
- `prodotto.html?id=` — scheda
- `carrello.html` — quantità e riepilogo
- `checkout.html` — spedizione, senza addebito
- `cura/` — guida taglie e cura dei capi
- `spedizioni/` — tempi, costi e ritiro
- `resi/` — politica resi
- `marchio.html` — storia del marchio
- `lab.html` — Lab Custom
- `old-school/`, `pellicce-vere/`, `valerio-moda/` — sezioni dedicate

Categorie dedicate: Profumi e Vestiti da sposa, dentro il negozio.

Il checkout non invia ordini e non addebita pagamenti. Per una richiesta vera: `smlbresciani@gmail.com`.

In locale, dalla cartella del sito: `python3 server.py`. Resta su http://localhost:8765/ e la radice è `index.html`. L’iscrizione alle notifiche è `POST /api/iscrizioni` e viene salvata in `data/iscrizioni.json`, che il server non pubblica.
