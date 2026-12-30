import { assertAllowedUrl, isAllowedUrl } from "./allowlist";

const MAX_BYTES = 1_500_000;
const TIMEOUT_MS = 15_000;

export async function fetchAllowed(rawUrl: string): Promise<string> {
  const start = assertAllowedUrl(rawUrl);
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), TIMEOUT_MS);
  try {
    const response = await fetch(start, {
      redirect: "manual",
      signal: controller.signal,
      headers: {
        Accept: "application/json, application/atom+xml, application/rss+xml, text/xml, text/html;q=0.8",
        "User-Agent": "Temario/1.0 (motore di ricerca tematico; fonti pubbliche)",
      },
    });
    if (response.status >= 300 && response.status < 400) {
      const location = response.headers.get("location");
      if (!location) throw new Error("Reindirizzamento senza destinazione");
      const next = new URL(location, start).toString();
      if (!isAllowedUrl(next)) throw new Error("Reindirizzamento verso un host non ammesso");
      return fetchAllowed(next);
    }
    if (!response.ok) {
      throw new Error(`Fonte non disponibile (${response.status})`);
    }
    const buffer = Buffer.from(await response.arrayBuffer());
    if (buffer.byteLength > MAX_BYTES) {
      throw new Error("Risposta della fonte troppo grande");
    }
    return buffer.toString("utf8");
  } finally {
    clearTimeout(timer);
  }
}

export function stripHtml(value: string): string {
  return value
    .replace(/<!\[CDATA\[([\s\S]*?)\]\]>/g, "$1")
    .replace(/<[^>]+>/g, " ")
    .replace(/&nbsp;/g, " ")
    .replace(/&amp;/g, "&")
    .replace(/&quot;/g, '"')
    .replace(/&apos;|&#0*39;/g, "'")
    .replace(/&#x0*27;/gi, "'")
    .replace(/&#(\d+);/g, (_, code: string) => String.fromCharCode(Number(code)))
    .replace(/&#x([0-9a-f]+);/gi, (_, code: string) => String.fromCharCode(parseInt(code, 16)))
    .replace(/&lt;/g, "<")
    .replace(/&gt;/g, ">")
    .replace(/\s+/g, " ")
    .trim();
}

export function clip(value: string, max = 280): string {
  const text = stripHtml(value);
  if (text.length <= max) return text;
  return `${text.slice(0, max - 1).trim()}…`;
}
