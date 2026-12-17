import "./common.js";
import { formatPrice } from "./products.js";
import { escapeHtml } from "./ui.js";

function money(value) {
  return value === 0 ? "Gratis" : formatPrice(value);
}

async function post(path, body) {
  const response = await fetch(path, {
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
    throw new Error(payload.error || "Richiesta non riuscita.");
  }
  return payload;
}

function setResult(node, html, isError) {
  node.innerHTML = html;
  node.classList.toggle("is-error", Boolean(isError));
}

function orderBlock(order) {
  const lines = order.lines
    .map(
      (line) =>
        `<div class="summary-row"><span>${escapeHtml(line.name)} · ${escapeHtml(line.size)}${line.color ? ` · ${escapeHtml(line.color)}` : ""} × ${line.qty}</span><span>${formatPrice(line.price * line.qty)}</span></div>`
    )
    .join("");
  return `<div class="summary">
    <p class="eyebrow">${escapeHtml(order.id)}</p>
    <h2>${escapeHtml(order.statusLabel)}</h2>
    ${lines}
    <div class="summary-row"><span>Spedizione ${escapeHtml(order.shippingLabel)}</span><span>${money(order.shipping)}</span></div>
    <div class="summary-row total"><span>Totale</span><span>${formatPrice(order.total)}</span></div>
    <p class="ship-note">${escapeHtml(order.customer.nome)} ${escapeHtml(order.customer.cognome)} · ${escapeHtml(order.customer.email)}</p>
    <p class="ship-note">${escapeHtml(order.customer.indirizzo)}, ${escapeHtml(order.customer.cap)} ${escapeHtml(order.customer.citta)} (${escapeHtml(order.customer.provincia)})</p>
    <p class="ship-note">${escapeHtml(order.paymentLabel)} · ${escapeHtml(order.invoice?.numero || "")}</p>
    <p class="ship-note">${escapeHtml(order.tracking)}</p>
  </div>`;
}

function documentBlock(document) {
  const who = document.cliente;
  const lines = document.lines
    .map(
      (line) =>
        `<tr><td>${escapeHtml(line.name)}</td><td>${escapeHtml(line.size)}</td><td>${line.qty}</td><td>${formatPrice(line.price * line.qty)}</td></tr>`
    )
    .join("");
  return `<article class="doc-sheet" id="documento">
    <p class="eyebrow">${escapeHtml(document.tipoLabel)}</p>
    <h2>${escapeHtml(document.numero)}</h2>
    <p>${escapeHtml(document.venditore.nome)}<br />${escapeHtml(document.venditore.email)}<br />${escapeHtml(document.venditore.telefono)}</p>
    <p><strong>${escapeHtml(who.ragione || `${who.nome} ${who.cognome}`)}</strong><br />${escapeHtml(who.indirizzo)}, ${escapeHtml(who.cap)} ${escapeHtml(who.citta)} (${escapeHtml(who.provincia)})<br />${escapeHtml(who.email)}${who.cf ? `<br />CF ${escapeHtml(who.cf)}` : ""}${who.piva ? `<br />P.IVA ${escapeHtml(who.piva)}` : ""}${who.sdi ? `<br />SDI ${escapeHtml(who.sdi)}` : ""}${who.pec ? `<br />PEC ${escapeHtml(who.pec)}` : ""}</p>
    <table>
      <thead><tr><th>Capo</th><th>Taglia</th><th>Qtà</th><th>Importo</th></tr></thead>
      <tbody>${lines}</tbody>
    </table>
    <p>Spedizione ${money(document.shipping)} · Totale ${formatPrice(document.total)} · ${escapeHtml(document.paymentLabel)}</p>
    <p>${escapeHtml(document.nota)}</p>
    <button class="btn no-print" type="button" id="print-doc">Stampa</button>
  </article>`;
}

function bindPrint(scope) {
  scope.querySelector("#print-doc")?.addEventListener("click", () => window.print());
}

function readPair(form) {
  return {
    id: String(form.ordine?.value || "").trim().toUpperCase(),
    email: String(form.email?.value || "").trim(),
  };
}

function bindOrders() {
  const form = document.querySelector("#ordini-form");
  const listForm = document.querySelector("#elenco-form");
  const result = document.querySelector("#ordini-result");
  if (!form || !result) return;
  const params = new URLSearchParams(location.search);
  if (params.get("ordine")) form.ordine.value = params.get("ordine");
  form.addEventListener("submit", async (event) => {
    event.preventDefault();
    result.innerHTML = "";
    try {
      const payload = await post("/api/ordini/stato", readPair(form));
      setResult(result, orderBlock(payload.order));
    } catch (error) {
      setResult(result, `<p>${escapeHtml(error.message)}</p>`, true);
    }
  });
  listForm?.addEventListener("submit", async (event) => {
    event.preventDefault();
    result.innerHTML = "";
    try {
      const payload = await post("/api/ordini/elenco", { email: listForm.email.value.trim() });
      if (!payload.orders.length) {
        setResult(result, "<p>Nessun ordine con questa email.</p>");
        return;
      }
      const rows = payload.orders
        .map(
          (order) =>
            `<li><button type="button" data-id="${escapeHtml(order.id)}">${escapeHtml(order.id)}</button> · ${escapeHtml(order.statusLabel)} · ${formatPrice(order.total || 0)}</li>`
        )
        .join("");
      setResult(result, `<ul class="order-list">${rows}</ul><p class="ship-note">Scegli un numero, poi cerca con la stessa email.</p>`);
      result.querySelectorAll("[data-id]").forEach((button) => {
        button.addEventListener("click", () => {
          form.ordine.value = button.getAttribute("data-id");
          form.email.focus();
        });
      });
    } catch (error) {
      setResult(result, `<p>${escapeHtml(error.message)}</p>`, true);
    }
  });
}

function bindRefunds() {
  const form = document.querySelector("#rimborsi-form");
  const result = document.querySelector("#rimborsi-result");
  if (!form || !result) return;
  form.addEventListener("submit", async (event) => {
    event.preventDefault();
    try {
      const payload = await post("/api/rimborsi", readPair(form));
      if (!payload.refund) {
        setResult(result, `<p>${escapeHtml(payload.message)}</p><p><a href="resi/#modulo">Apri il modulo di reso</a></p>`);
        return;
      }
      const refund = payload.refund;
      setResult(
        result,
        `<div class="summary"><p class="eyebrow">${escapeHtml(payload.orderId)} · ${escapeHtml(refund.auth)}</p><h2>${escapeHtml(refund.statusLabel)}</h2><p>Importo ${formatPrice(refund.amount)} · ${escapeHtml(refund.methodLabel)}</p><p>${escapeHtml(refund.motivoLabel)}</p>${refund.ibanLast4 ? `<p>IBAN ···· ${escapeHtml(refund.ibanLast4)}</p>` : ""}<p class="ship-note">${escapeHtml(refund.note)}</p></div>`
      );
    } catch (error) {
      setResult(result, `<p>${escapeHtml(error.message)}</p>`, true);
    }
  });
}

function bindInvoices() {
  const form = document.querySelector("#fatture-form");
  const result = document.querySelector("#fatture-result");
  if (!form || !result) return;
  const params = new URLSearchParams(location.search);
  if (params.get("ordine")) form.ordine.value = params.get("ordine");
  const sync = () => {
    form.querySelector("#fattura-campi").hidden = form.tipo.value !== "fattura";
  };
  form.querySelectorAll("input[name=tipo]").forEach((input) => input.addEventListener("change", sync));
  sync();
  form.addEventListener("submit", async (event) => {
    event.preventDefault();
    const body = {
      ...readPair(form),
      invoice: {
        tipo: form.tipo.value,
        ragione: form.ragione.value,
        cf: form.cf.value,
        piva: form.piva.value,
        sdi: form.sdi.value,
        pec: form.pec.value,
      },
    };
    try {
      const payload = await post("/api/fatture", body);
      setResult(result, `<p>${escapeHtml(payload.message)}</p>${documentBlock(payload.document)}`);
      bindPrint(result);
    } catch (error) {
      setResult(result, `<p>${escapeHtml(error.message)}</p>`, true);
    }
  });
}

function lineChoices(order) {
  return order.lines
    .map((line, index) => {
      const id = `capo-${index}`;
      return `<label class="choice"><input type="checkbox" name="capo" value="${index}" id="${id}" /><span><strong>${escapeHtml(line.name)}</strong><small>${escapeHtml(line.size)}${line.color ? ` · ${escapeHtml(line.color)}` : ""} · max ${line.qty}</small></span><input type="number" min="1" max="${line.qty}" value="1" name="qty-${index}" aria-label="Quantità ${escapeHtml(line.name)}" /></label>`;
    })
    .join("");
}

function bindReturns() {
  const lookup = document.querySelector("#reso-cerca");
  const form = document.querySelector("#reso-form");
  const result = document.querySelector("#reso-result");
  if (!lookup || !form || !result) return;
  let order = null;
  const ibanBox = form.querySelector("#reso-iban");
  lookup.addEventListener("submit", async (event) => {
    event.preventDefault();
    try {
      const payload = await post("/api/ordini/stato", readPair(lookup));
      order = payload.order;
      form.querySelector("#reso-capi").innerHTML = lineChoices(order);
      form.hidden = false;
      ibanBox.hidden = !["contrassegno", "bonifico"].includes(order.paymentMethod);
      setResult(result, `<p>Ordine ${escapeHtml(order.id)} trovato. Scegli i capi.</p>`);
    } catch (error) {
      order = null;
      form.hidden = true;
      setResult(result, `<p>${escapeHtml(error.message)}</p>`, true);
    }
  });
  form.addEventListener("submit", async (event) => {
    event.preventDefault();
    if (!order) {
      setResult(result, "<p>Prima cerca l'ordine.</p>", true);
      return;
    }
    const items = [];
    form.querySelectorAll("input[name=capo]:checked").forEach((input) => {
      const line = order.lines[Number(input.value)];
      const qty = Number(form.querySelector(`[name=qty-${input.value}]`)?.value || 1);
      items.push({ id: line.id, size: line.size, color: line.color, qty });
    });
    try {
      const payload = await post("/api/resi", {
        id: order.id,
        email: order.customer.email,
        items,
        motivo: form.motivo.value,
        note: form.note.value,
        sigillo: form.sigillo.checked,
        modificato: form.modificato.checked,
        iban: form.iban.value,
      });
      setResult(
        result,
        `<div class="summary"><p class="eyebrow">Autorizzazione ${escapeHtml(payload.return.auth)}</p><h2>Reso registrato</h2><p>Rimborso ${formatPrice(payload.refund.amount)} · ${escapeHtml(payload.refund.statusLabel)}</p><p class="ship-note">${escapeHtml(payload.refund.note)}</p><p><a href="rimborsi/">Controlla il rimborso</a></p></div>`
      );
      form.hidden = true;
    } catch (error) {
      setResult(result, `<p>${escapeHtml(error.message)}</p>`, true);
    }
  });
}

bindOrders();
bindRefunds();
bindInvoices();
bindReturns();
