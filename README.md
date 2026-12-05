# Mercurius.Search

Negozio statico di abbigliamento. Ingresso, collezione, negozio con filtri, scheda, carrello, checkout dimostrativo, sezioni dedicate, cura e taglie, spedizioni, resi e lookbook.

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
- `lookbook/` — tre look della collezione
- `old-school/`, `pellicce-vere/`, `valerio-moda/`, `accessori/`, `scarpe/` — sezioni dedicate

Categorie in negozio: abbigliamento, Shorts, Calzini, Cappelli, Scarpe, Accessori, Profumi, Vestiti da sposa.

## Ampliare il catalogo

1. Aggiungi immagini in `assets/products/`
2. Aggiungi l’oggetto in `js/products.js` (`products`)
3. Se è una categoria nuova: inseriscila in `categoryOrder` e in `careNotes`
4. Opzionale: pagina sezione in una cartella con `index.html` e voce in header/footer
5. Opzionale: entry board su `index.html` / `home.html` e link nel lookbook

Il checkout non invia ordini e non addebita pagamenti. Per una richiesta vera: `smlbresciani@gmail.com`.

In locale: `python3 server.py` → http://localhost:8765/
