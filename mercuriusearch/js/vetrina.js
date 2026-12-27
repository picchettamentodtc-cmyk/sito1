import { formatPrice, products } from "./products.js";
import { escapeHtml } from "./ui.js";

const HOLD_MS = 8000;
const stage = document.querySelector("#vetrina-stage");

const windowPieces = products.filter((product) => product.image.endsWith(".jpg"));

const slides = [
  {
    kicker: "Negozio fisico · Drop 06",
    title: "Sotto la luce,",
    accent: "sopra la strada.",
    line: "Felpe, nylon e nero pieno. Il prezzo sta sul capo, come sul sito.",
    image: "assets/look.jpg",
    alt: "Blazer nero e dolcevita argento MercuriuSearch",
  },
  ...windowPieces.map((product) => ({
    kicker: product.category,
    title: product.name,
    accent: formatPrice(product.price),
    line: product.details?.[0] || product.description,
    image: product.image,
    alt: `${product.name}, ${product.category}`,
  })),
  {
    kicker: "Entra",
    title: "Il capo",
    accent: "è dentro.",
    line: "WhatsApp +39 333 619 6356 · Instagram @mercuriusearch",
    image: "assets/hero.jpg",
    alt: "Look MercuriuSearch",
  },
];

const wanted = new URLSearchParams(location.search).get("pezzo");
const locked = wanted ? windowPieces.findIndex((product) => product.id === wanted) : -1;
let index = locked >= 0 ? locked + 1 : 0;
let timer = 0;

function render() {
  const slide = slides[index];
  stage.innerHTML = `<div class="vetrina-copy">
      <p class="vetrina-brand">MercuriuSearch</p>
      <p class="eyebrow">${escapeHtml(slide.kicker)}</p>
      <h1>${escapeHtml(slide.title)}<br /><em>${escapeHtml(slide.accent)}</em></h1>
      <p class="lede">${escapeHtml(slide.line)}</p>
      <p class="vetrina-count">${String(index + 1).padStart(2, "0")} / ${String(slides.length).padStart(2, "0")}</p>
    </div>
    <figure class="vetrina-photo">
      <img src="${escapeHtml(slide.image)}" alt="${escapeHtml(slide.alt)}" />
    </figure>`;
}

function go(step) {
  index = (index + step + slides.length) % slides.length;
  render();
  arm();
}

function arm() {
  window.clearTimeout(timer);
  if (locked >= 0) return;
  timer = window.setTimeout(() => go(1), HOLD_MS);
}

document.addEventListener("keydown", (event) => {
  if (event.key === "ArrowRight" || event.key === " ") {
    event.preventDefault();
    go(1);
  } else if (event.key === "ArrowLeft") {
    go(-1);
  } else if (event.key === "f" || event.key === "F") {
    if (!document.fullscreenElement) document.documentElement.requestFullscreen?.();
    else document.exitFullscreen?.();
  }
});

document.addEventListener("visibilitychange", () => {
  if (document.hidden) window.clearTimeout(timer);
  else arm();
});

render();
arm();
