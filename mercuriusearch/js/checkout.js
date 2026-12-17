import "./common.js";
import { formatPrice } from "./products.js";
import { cartTotals, clearCart, EXPRESS_SHIPPING, FREE_SHIPPING_FROM, shippingCost, STANDARD_SHIPPING } from "./store.js";
import { escapeHtml } from "./ui.js";

const ORDER_KEY = "mercury-search-order";
const root = document.querySelector("#checkout-root");
const heading = document.querySelector("#checkout-heading");

function money(value) {
  return value === 0 ? "Gratis" : formatPrice(value);
}

function readOrder() {
  try {
    return JSON.parse(sessionStorage.getItem(ORDER_KEY) || "null");
  } catch {
    return null;
  }
}

function showOrder(id) {
  const order = readOrder();
  if (!order || order.id !== id) {
    root.innerHTML = `<div class="empty"><h2>Ordine non disponibile</h2><p>Apri Ordini con il numero e l'email usati al checkout.</p><a class="btn" href="ordini/">Vai agli ordini</a></div>`;
    return;
  }
  if (heading) heading.textContent = "Ordine registrato";
  document.title = `Ordine ${order.id} — MercuriuSearch`;
  const invoiceLabel = order.invoice?.tipo === "fattura" ? "Fattura richiesta" : "Ricevuta d'ordine";
  root.innerHTML = `<section class="confirm">
    <p class="eyebrow">MercuriuSearch</p>
    <h2>Grazie, ${escapeHtml(order.customer.nome)}.</h2>
    <p>L'ordine <strong>${escapeHtml(order.id)}</strong> è registrato sul negozio. Nessun pagamento è stato addebitato e nessun corriere è partito.</p>
    <div class="summary">
      ${order.lines
        .map(
          (line) =>
            `<div class="summary-row"><span>${escapeHtml(line.name)} · ${escapeHtml(line.size)} × ${line.qty}</span><span>${formatPrice(line.price * line.qty)}</span></div>`
        )
        .join("")}
      <div class="summary-row"><span>Spedizione</span><span>${money(order.shipping)}</span></div>
      <div class="summary-row total"><span>Totale</span><span>${formatPrice(order.total)}</span></div>
      <p class="ship-note">${escapeHtml(order.customer.indirizzo)}, ${escapeHtml(order.customer.cap)} ${escapeHtml(order.customer.citta)} (${escapeHtml(order.customer.provincia)})</p>
      <p class="ship-note">${escapeHtml(order.paymentLabel || order.paymentMethod)} · ${escapeHtml(invoiceLabel)}</p>
    </div>
    <p class="ship-note"><a href="fatture/?ordine=${encodeURIComponent(order.id)}">Stampa il documento</a> · <a href="ordini/?ordine=${encodeURIComponent(order.id)}">Stato ordine</a> · <a href="resi/#modulo">Reso</a> · <a href="rimborsi/">Rimborso</a></p>
    <a class="btn" href="negozio.html">Continua nel negozio</a>
  </section>`;
}

function field(name, label, value, error, extra = "") {
  return `<label class="field ${extra}">
    <span>${label}</span>
    <input name="${name}" value="${escapeHtml(value || "")}" ${error ? `aria-invalid="true" aria-describedby="err-${name}"` : ""} />
    ${error ? `<small id="err-${name}" class="field-error">${escapeHtml(error)}</small>` : ""}
  </label>`;
}

function renderForm(values, errors) {
  const totals = cartTotals(values.spedizione || "standard");
  if (!totals.lines.length) {
    root.innerHTML = `<div class="empty"><p>Il carrello è vuoto. Torna al negozio, scegli taglia e colore, poi conferma qui. Nessun pagamento parte da questa pagina.</p><a class="btn" href="negozio.html">Vai al negozio</a></div>`;
    return;
  }
  const standard = shippingCost(totals.subtotal, "standard");
  root.innerHTML = `<form id="checkout-form" class="checkout-layout" novalidate>
    <div>
      ${Object.keys(errors).length ? `<p class="form-error" role="alert">${escapeHtml(errors.form || "Controlla i campi evidenziati.")}</p>` : ""}
      <div class="form-grid">
        ${field("nome", "Nome", values.nome, errors.nome)}
        ${field("cognome", "Cognome", values.cognome, errors.cognome)}
        ${field("email", "Email", values.email, errors.email, "field-wide")}
        ${field("telefono", "Telefono", values.telefono, errors.telefono)}
        ${field("indirizzo", "Indirizzo", values.indirizzo, errors.indirizzo, "field-wide")}
        ${field("cap", "CAP", values.cap, errors.cap)}
        ${field("citta", "Città", values.citta, errors.citta)}
        ${field("provincia", "Provincia", values.provincia, errors.provincia)}
        <label class="field field-wide"><span>Note per il corriere</span><input name="note" value="${escapeHtml(values.note || "")}" />${errors.note ? `<small class="field-error">${escapeHtml(errors.note)}</small>` : ""}</label>
      </div>
      <fieldset class="buy-group">
        <legend>Spedizione</legend>
        <label class="choice"><input type="radio" name="spedizione" value="standard" ${values.spedizione !== "express" ? "checked" : ""} /><span><strong>Standard</strong><small>${standard === 0 ? "Gratis su questo ordine" : `${formatPrice(STANDARD_SHIPPING)}, gratis oltre ${formatPrice(FREE_SHIPPING_FROM)}`}</small></span></label>
        <label class="choice"><input type="radio" name="spedizione" value="express" ${values.spedizione === "express" ? "checked" : ""} /><span><strong>Express</strong><small>${formatPrice(EXPRESS_SHIPPING)}, consegna prioritaria</small></span></label>
      </fieldset>
      <fieldset class="buy-group">
        <legend>Pagamento</legend>
        <label class="choice"><input type="radio" name="pagamento" value="contrassegno" ${values.pagamento === "contrassegno" ? "checked" : ""} /><span><strong>Contrassegno</strong><small>Paghi alla consegna. Qui non parte un corriere.</small></span></label>
        <label class="choice"><input type="radio" name="pagamento" value="bonifico" ${values.pagamento === "bonifico" ? "checked" : ""} /><span><strong>Bonifico</strong><small>Gli estremi si chiedono a smlbresciani@gmail.com con il numero ordine. Nessun IBAN è pubblicato sul sito.</small></span></label>
        <label class="choice"><input type="radio" name="pagamento" value="carta" ${values.pagamento === "carta" ? "checked" : ""} /><span><strong>Carta</strong><small>Simulata. Si tengono solo le ultime 4 cifre. Nessun addebito.</small></span></label>
        <div id="card-fields" class="form-grid" ${values.pagamento === "carta" ? "" : "hidden"}>
          ${field("carta", "Numero carta", values.carta, errors.carta, "field-wide")}
          ${field("scadenza", "Scadenza MM/AA", values.scadenza, errors.scadenza)}
          ${field("cvc", "CVC", values.cvc, errors.cvc)}
        </div>
      </fieldset>
      <fieldset class="buy-group">
        <legend>Documento</legend>
        <label class="choice"><input type="checkbox" name="fattura" ${values.fattura ? "checked" : ""} /><span><strong>Voglio la fattura</strong><small>Senza questa scelta resta la ricevuta d'ordine, stampabile dopo.</small></span></label>
        <div id="invoice-fields" class="form-grid" ${values.fattura ? "" : "hidden"}>
          ${field("ragione", "Ragione sociale", values.ragione, errors.ragione, "field-wide")}
          ${field("cf", "Codice fiscale", values.cf, errors.cf)}
          ${field("piva", "Partita IVA", values.piva, errors.piva)}
          ${field("sdi", "Codice SDI", values.sdi, errors.sdi)}
          ${field("pec", "PEC", values.pec, errors.pec)}
        </div>
        <label class="choice"><input type="checkbox" name="fatturazione" ${values.fatturazione ? "checked" : ""} /><span><strong>Indirizzo di fatturazione diverso</strong><small>Se non lo spunti, vale l'indirizzo di spedizione.</small></span></label>
        <div id="bill-fields" class="form-grid" ${values.fatturazione ? "" : "hidden"}>
          ${field("bill_indirizzo", "Indirizzo fattura", values.bill_indirizzo, errors.bill_indirizzo, "field-wide")}
          ${field("bill_cap", "CAP", values.bill_cap, errors.bill_cap)}
          ${field("bill_citta", "Città", values.bill_citta, errors.bill_citta)}
          ${field("bill_provincia", "Provincia", values.bill_provincia, errors.bill_provincia)}
        </div>
      </fieldset>
      <fieldset class="buy-group">
        <legend>Consensi</legend>
        <label class="choice"><input type="checkbox" name="termini" ${values.termini ? "checked" : ""} /><span><strong>Accetto i termini di vendita</strong><small><a href="termini/">Termini</a>, <a href="resi/">recesso 14 giorni</a>, <a href="garanzia/">garanzia</a>.</small></span>${errors.termini ? `<small class="field-error">${escapeHtml(errors.termini)}</small>` : ""}</label>
        <label class="choice"><input type="checkbox" name="privacy" ${values.privacy ? "checked" : ""} /><span><strong>Ho letto la privacy</strong><small>L'ordine, la fattura e un eventuale reso restano sul negozio. <a href="privacy/">Privacy</a>.</small></span>${errors.privacy ? `<small class="field-error">${escapeHtml(errors.privacy)}</small>` : ""}</label>
      </fieldset>
    </div>
    <aside class="summary">
      <h2>Ordine</h2>
      ${totals.lines.map((line) => `<div class="summary-row"><span>${escapeHtml(line.product.name)} × ${line.qty}</span><span>${formatPrice(line.lineTotal)}</span></div>`).join("")}
      <div class="summary-row"><span>Spedizione</span><span>${money(totals.shipping)}</span></div>
      <div class="summary-row total"><span>Totale</span><span>${formatPrice(totals.total)}</span></div>
      <button class="btn btn-full" type="submit">Conferma ordine</button>
      <p class="ship-note">La carta non viene addebitata. L'ordine si registra sul negozio: resi, rimborsi e fatture usano questo numero.</p>
    </aside>
  </form>`;

  const form = root.querySelector("#checkout-form");
  const sync = () => {
    const data = valuesFrom(form);
    form.querySelector("#card-fields").hidden = data.pagamento !== "carta";
    form.querySelector("#invoice-fields").hidden = !data.fattura;
    form.querySelector("#bill-fields").hidden = !data.fatturazione;
  };
  form.querySelectorAll("input[name=pagamento], input[name=spedizione], input[name=fattura], input[name=fatturazione]").forEach((input) => {
    input.addEventListener("change", () => {
      if (input.name === "spedizione") {
        renderForm(valuesFrom(form), errors);
        return;
      }
      sync();
    });
  });
  form.addEventListener("submit", async (event) => {
    event.preventDefault();
    const next = valuesFrom(form);
    const problems = validate(next);
    if (Object.keys(problems).length) {
      renderForm(next, problems);
      root.querySelector("[aria-invalid='true'], .field-error")?.closest("label")?.querySelector("input")?.focus();
      return;
    }
    const button = form.querySelector("button[type=submit]");
    button.disabled = true;
    const finalTotals = cartTotals(next.spedizione);
    const digits = next.carta.replace(/\s/g, "");
    const body = {
      customer: {
        nome: next.nome.trim(),
        cognome: next.cognome.trim(),
        email: next.email.trim(),
        telefono: next.telefono.trim(),
        indirizzo: next.indirizzo.trim(),
        cap: next.cap.trim(),
        citta: next.citta.trim(),
        provincia: next.provincia.trim().toUpperCase(),
        note: next.note.trim(),
      },
      paymentMethod: next.pagamento,
      shippingMethod: next.spedizione,
      cardLast4: next.pagamento === "carta" ? digits.slice(-4) : "",
      lines: finalTotals.lines.map((line) => ({
        id: line.product.id,
        size: line.size,
        color: line.color?.name || "",
        qty: line.qty,
      })),
      invoice: next.fattura
        ? {
            tipo: "fattura",
            ragione: next.ragione.trim(),
            cf: next.cf.trim(),
            piva: next.piva.trim(),
            sdi: next.sdi.trim(),
            pec: next.pec.trim(),
          }
        : { tipo: "ricevuta" },
      billingDifferent: next.fatturazione,
      billing: {
        indirizzo: next.bill_indirizzo.trim(),
        cap: next.bill_cap.trim(),
        citta: next.bill_citta.trim(),
        provincia: next.bill_provincia.trim(),
      },
      termini: true,
      privacy: true,
    };
    try {
      const response = await fetch("/api/ordini", {
        method: "POST",
        headers: { "Content-Type": "application/json", Accept: "application/json" },
        body: JSON.stringify(body),
      });
      let payload = {};
      try {
        payload = await response.json();
      } catch {
        payload = {};
      }
      if (!response.ok || !payload.ok) {
        button.disabled = false;
        renderForm(next, { form: payload.error || "Ordine non registrato." });
        return;
      }
      sessionStorage.setItem(ORDER_KEY, JSON.stringify(payload.order));
      clearCart();
      location.href = `checkout.html?ordine=${encodeURIComponent(payload.order.id)}`;
    } catch {
      button.disabled = false;
      renderForm(next, { form: "Il negozio non risponde. Riprova tra poco." });
    }
  });
}

function valuesFrom(form) {
  const data = new FormData(form);
  return {
    nome: data.get("nome") || "",
    cognome: data.get("cognome") || "",
    email: data.get("email") || "",
    telefono: data.get("telefono") || "",
    indirizzo: data.get("indirizzo") || "",
    cap: data.get("cap") || "",
    citta: data.get("citta") || "",
    provincia: data.get("provincia") || "",
    note: data.get("note") || "",
    spedizione: data.get("spedizione") || "standard",
    pagamento: data.get("pagamento") || "contrassegno",
    carta: data.get("carta") || "",
    scadenza: data.get("scadenza") || "",
    cvc: data.get("cvc") || "",
    fattura: data.get("fattura") === "on",
    ragione: data.get("ragione") || "",
    cf: data.get("cf") || "",
    piva: data.get("piva") || "",
    sdi: data.get("sdi") || "",
    pec: data.get("pec") || "",
    fatturazione: data.get("fatturazione") === "on",
    bill_indirizzo: data.get("bill_indirizzo") || "",
    bill_cap: data.get("bill_cap") || "",
    bill_citta: data.get("bill_citta") || "",
    bill_provincia: data.get("bill_provincia") || "",
    termini: data.get("termini") === "on",
    privacy: data.get("privacy") === "on",
  };
}

function validate(values) {
  const errors = {};
  if (values.nome.trim().length < 2) errors.nome = "Inserisci il nome.";
  if (values.cognome.trim().length < 2) errors.cognome = "Inserisci il cognome.";
  if (!/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(values.email.trim())) errors.email = "Inserisci un'email valida.";
  if (values.telefono.replace(/\D/g, "").length < 6) errors.telefono = "Inserisci un telefono valido.";
  if (values.indirizzo.trim().length < 5) errors.indirizzo = "Inserisci l'indirizzo.";
  if (!/^\d{5}$/.test(values.cap.trim())) errors.cap = "Il CAP ha 5 cifre.";
  if (values.citta.trim().length < 2) errors.citta = "Inserisci la città.";
  if (!/^[A-Za-z]{2}$/.test(values.provincia.trim())) errors.provincia = "Usa la sigla, per esempio MI.";
  if (values.note.length > 240) errors.note = "Massimo 240 caratteri.";
  if (values.pagamento === "carta") {
    if (!/^\d{16}$/.test(values.carta.replace(/\s/g, ""))) errors.carta = "Inserisci 16 cifre. Non vengono salvate.";
    if (!/^\d{2}\/\d{2}$/.test(values.scadenza.trim())) errors.scadenza = "Usa il formato MM/AA.";
    else {
      const [month, year] = values.scadenza.split("/").map(Number);
      const expiry = new Date(2000 + year, month, 0);
      if (month < 1 || month > 12 || expiry < new Date()) errors.scadenza = "Carta scaduta o data non valida.";
    }
    if (!/^\d{3}$/.test(values.cvc.trim())) errors.cvc = "Inserisci 3 cifre. Il CVC non parte dal browser.";
  }
  if (values.fattura) {
    if (values.ragione.trim().length < 2) errors.ragione = "Inserisci la ragione sociale.";
    const cf = values.cf.trim().toUpperCase();
    const piva = values.piva.replace(/\D/g, "");
    if (!/^[A-Z0-9]{16}$/.test(cf) && !/^\d{11}$/.test(piva)) errors.cf = "Serve il codice fiscale o la partita IVA.";
    if (cf && !/^[A-Z0-9]{16}$/.test(cf)) errors.cf = "Il codice fiscale ha 16 caratteri.";
    if (values.piva.trim() && !/^\d{11}$/.test(piva)) errors.piva = "La partita IVA ha 11 cifre.";
    const sdi = values.sdi.trim().toUpperCase();
    if (sdi && !/^[A-Z0-9]{7}$/.test(sdi)) errors.sdi = "Il codice SDI ha 7 caratteri.";
    const pecOk = /^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(values.pec.trim());
    if (!pecOk && !/^[A-Z0-9]{7}$/.test(sdi)) errors.pec = "Inserisci il codice SDI o una PEC.";
  }
  if (values.fatturazione) {
    if (values.bill_indirizzo.trim().length < 5) errors.bill_indirizzo = "Inserisci l'indirizzo di fatturazione.";
    if (!/^\d{5}$/.test(values.bill_cap.trim())) errors.bill_cap = "Il CAP ha 5 cifre.";
    if (values.bill_citta.trim().length < 2) errors.bill_citta = "Inserisci la città.";
    if (!/^[A-Za-z]{2}$/.test(values.bill_provincia.trim())) errors.bill_provincia = "Usa la sigla, per esempio MI.";
  }
  if (!values.termini) errors.termini = "Serve l'accettazione dei termini.";
  if (!values.privacy) errors.privacy = "Serve la lettura della privacy.";
  return errors;
}

const ordine = new URLSearchParams(location.search).get("ordine");
if (ordine) showOrder(ordine);
else {
  renderForm(
    {
      nome: "",
      cognome: "",
      email: "",
      telefono: "",
      indirizzo: "",
      cap: "",
      citta: "",
      provincia: "",
      note: "",
      spedizione: "standard",
      pagamento: "contrassegno",
      carta: "",
      scadenza: "",
      cvc: "",
      fattura: false,
      ragione: "",
      cf: "",
      piva: "",
      sdi: "",
      pec: "",
      fatturazione: false,
      bill_indirizzo: "",
      bill_cap: "",
      bill_citta: "",
      bill_provincia: "",
      termini: false,
      privacy: false,
    },
    {}
  );
}
