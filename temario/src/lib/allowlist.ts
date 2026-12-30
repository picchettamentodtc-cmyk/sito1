export const ALLOWED_HOSTS = new Set([
  "it.wikipedia.org",
  "en.wikipedia.org",
  "export.arxiv.org",
  "arxiv.org",
  "www.cisa.gov",
  "cisa.gov",
  "owasp.org",
  "www.owasp.org",
  "cheatsheetseries.owasp.org",
  "www.w3.org",
  "w3.org",
  "www.ietf.org",
  "ietf.org",
  "datatracker.ietf.org",
]);

export function isAllowedUrl(raw: string): boolean {
  try {
    const url = new URL(raw);
    if (url.protocol !== "https:" && url.protocol !== "http:") return false;
    if (url.username || url.password) return false;
    return ALLOWED_HOSTS.has(url.hostname.toLowerCase());
  } catch {
    return false;
  }
}

export function assertAllowedUrl(raw: string): URL {
  if (!isAllowedUrl(raw)) {
    throw new Error("URL fuori dall'elenco delle fonti ammesse");
  }
  return new URL(raw);
}
