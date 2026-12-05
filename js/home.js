import "./common.js";
import { products, categories } from "./products.js";
import { productCard, escapeHtml } from "./ui.js";

const featured = document.querySelector("#featured");
if (featured) {
  featured.innerHTML = products.filter((product) => product.featured).map(productCard).join("");
}

const list = document.querySelector("#category-list");
if (list) {
  list.innerHTML = categories()
    .map((category) => {
      const count = products.filter((product) => product.category === category).length;
      return `<a href="negozio.html?cat=${encodeURIComponent(category)}"><span>${escapeHtml(category)}</span><span>${count}</span></a>`;
    })
    .join("");
}

// Form notifiche (stessa logica dell'ingresso), senza carosello.
const avvisiForm = document.querySelector("#avvisi-form");
if (avvisiForm && !avvisiForm.dataset.bound) {
  avvisiForm.dataset.bound = "1";
  const status = avvisiForm.querySelector("[data-status]");
  const input = avvisiForm.querySelector('input[name="email"]');
  const submit = avvisiForm.querySelector('button[type="submit"]');
  const storageKey = "mercurius-search-avvisi";
  function setStatus(message, error) {
    status.textContent = message;
    status.classList.toggle("is-error", Boolean(error));
  }
  try {
    const previous = localStorage.getItem(storageKey) || "";
    if (previous) {
      input.value = previous;
      setStatus(`Email ricordata in questo browser: ${previous}. Reinvia per registrarla sul negozio.`);
    }
  } catch {
    /* ignore */
  }
  avvisiForm.addEventListener("submit", async (event) => {
    event.preventDefault();
    const email = input.value.trim();
    if (!/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(email)) {
      input.setAttribute("aria-invalid", "true");
      setStatus("Inserisci un'email valida.", true);
      input.focus();
      return;
    }
    input.removeAttribute("aria-invalid");
    submit.disabled = true;
    try {
      const response = await fetch("/api/iscrizioni", {
        method: "POST",
        headers: { "Content-Type": "application/json", Accept: "application/json" },
        body: JSON.stringify({ email }),
      });
      let payload = {};
      try {
        payload = await response.json();
      } catch {
        payload = {};
      }
      if (!response.ok || !payload.ok) {
        setStatus(payload.error || "Iscrizione non riuscita. Riprova.", true);
        return;
      }
      try {
        localStorage.setItem(storageKey, email);
      } catch {
        /* ignore */
      }
      setStatus(payload.message || "Iscrizione registrata.");
    } catch {
      setStatus("Il server non risponde. Riprova tra poco.", true);
    } finally {
      submit.disabled = false;
    }
  });
}
