import { isTopicId, type TopicId } from "./topics";

const BLOCKED = [
  /\bexploit\s*(poc|proof of concept|kit|download)\b/i,
  /\b(proof[- ]of[- ]concept exploit|0day exploit|zero[- ]day exploit)\b/i,
  /\b(malware (source|builder|kit)|ransomware builder|keylogger)\b/i,
  /\b(credential dump|steal(ing)? passwords?|password cracker)\b/i,
  /\b(reverse shell|meterpreter|sqlmap|metasploit payload)\b/i,
  /\b(ddos for hire|botnet for hire|carding|warez)\b/i,
  /\b(how to hack|come hackerare|attacco ddos)\b/i,
  /\b(child sexual|csam|pornografia minorile)\b/i,
  /\b(make a bomb|costruire una bomba|explosive recipe)\b/i,
];

const DEFENSIVE = [
  /sicurezza/i,
  /security/i,
  /vulnerabilit/i,
  /advisory/i,
  /patch/i,
  /hardening/i,
  /owasp/i,
  /cve-/i,
  /crittograf/i,
  /cryptograph/i,
  /divulgazione responsabile/i,
  /responsible disclosure/i,
  /difes/i,
  /defense|defence/i,
];

const TOPIC_HINTS: Record<TopicId, RegExp[]> = {
  mondo: [/mondo/i, /global/i, /scienz/i, /science/i, /clima/i, /tecnolog/i, /societ/i],
  "hacking-etico": DEFENSIVE,
  "hi-tech": [
    /hi-?tech/i,
    /intelligenza artificiale/i,
    /artificial intelligence/i,
    /quantistic/i,
    /semiconductor/i,
    /standard/i,
    /w3c/i,
    /ietf/i,
    /protocol/i,
  ],
  innovazioni: [
    /informat/i,
    /software/i,
    /algorithm/i,
    /algoritm/i,
    /computer/i,
    /neural/i,
    /machine learning/i,
    /apprendimento automatico/i,
    /compiler/i,
    /database/i,
  ],
};

export function normalizeText(value: string): string {
  return value.replace(/\s+/g, " ").trim();
}

export function isBlockedContent(text: string): boolean {
  const value = normalizeText(text);
  return BLOCKED.some((pattern) => pattern.test(value));
}

export function isAllowedQuery(query: string): boolean {
  const value = normalizeText(query);
  if (value.length === 0) return true;
  return !isBlockedContent(value);
}

export function classifyTopic(
  title: string,
  snippet: string,
  fallback: TopicId,
): TopicId | null {
  const text = `${title} ${snippet}`;
  if (isBlockedContent(text)) return null;

  let best: TopicId = fallback;
  let bestScore = TOPIC_HINTS[fallback].filter((pattern) => pattern.test(text)).length;
  for (const topic of Object.keys(TOPIC_HINTS) as TopicId[]) {
    const score = TOPIC_HINTS[topic].filter((pattern) => pattern.test(text)).length;
    if (score > bestScore) {
      best = topic;
      bestScore = score;
    }
  }
  return isTopicId(best) ? best : fallback;
}

export function sanitizeQuery(raw: string | null | undefined): string {
  return normalizeText(raw ?? "")
    .replace(/[\u0000-\u001f\u007f]/g, "")
    .slice(0, 120);
}
