import { sql } from "./db";
import { classifyTopic, normalizeText } from "./filter";
import { clip, fetchAllowed, stripHtml } from "./fetch-source";
import { isAllowedUrl } from "./allowlist";
import type { TopicId } from "./topics";

export type IncomingDoc = {
  url: string;
  title: string;
  snippet: string;
  source: string;
  topic: TopicId;
  publishedAt: string | null;
};

type SourceJob = {
  id: string;
  name: string;
  homepage: string;
  run: () => Promise<IncomingDoc[]>;
};

const MIN_INTERVAL_MS = 10 * 60 * 1000;
const STALE_MS = 6 * 60 * 60 * 1000;

const cache = globalThis as unknown as { acquireLock?: Promise<void> };

function wikiUrl(lang: "it" | "en", title: string): string {
  return `https://${lang}.wikipedia.org/wiki/${encodeURIComponent(title.replace(/ /g, "_"))}`;
}

async function wikipediaSearch(lang: "it" | "en", query: string, topic: TopicId): Promise<IncomingDoc[]> {
  const endpoint =
    `https://${lang}.wikipedia.org/w/api.php?action=query&list=search&srsearch=` +
    `${encodeURIComponent(query)}&srlimit=8&utf8=1&format=json`;
  const body = JSON.parse(await fetchAllowed(endpoint)) as {
    query?: { search?: { title: string; snippet: string; timestamp?: string }[] };
  };
  return (body.query?.search ?? []).map((item) => ({
    url: wikiUrl(lang, item.title),
    title: item.title,
    snippet: clip(item.snippet),
    source: `Wikipedia (${lang})`,
    topic,
    publishedAt: item.timestamp ?? null,
  }));
}

async function arxivFeed(category: string, topic: TopicId): Promise<IncomingDoc[]> {
  const endpoint =
    `https://export.arxiv.org/api/query?search_query=cat:${encodeURIComponent(category)}` +
    `&start=0&max_results=12&sortBy=submittedDate&sortOrder=descending`;
  const xml = await fetchAllowed(endpoint);
  const entries = xml.split("<entry>").slice(1);
  return entries.flatMap((entry) => {
    const title = stripHtml(entry.match(/<title>([\s\S]*?)<\/title>/)?.[1] ?? "");
    const summary = entry.match(/<summary>([\s\S]*?)<\/summary>/)?.[1] ?? "";
    const id = stripHtml(entry.match(/<id>([\s\S]*?)<\/id>/)?.[1] ?? "");
    const published = stripHtml(entry.match(/<published>([\s\S]*?)<\/published>/)?.[1] ?? "");
    const url = id.replace("http://", "https://");
    if (!title || !isAllowedUrl(url)) return [];
    return [
      {
        url,
        title,
        snippet: clip(summary),
        source: "arXiv",
        topic,
        publishedAt: published || null,
      },
    ];
  });
}

function rssItems(xml: string, source: string, topic: TopicId): IncomingDoc[] {
  const chunks = xml.includes("<item>") ? xml.split("<item>").slice(1) : xml.split("<entry>").slice(1);
  return chunks.slice(0, 12).flatMap((chunk) => {
    const title = stripHtml(chunk.match(/<title[^>]*>([\s\S]*?)<\/title>/)?.[1] ?? "");
    const link =
      stripHtml(chunk.match(/<link[^>]*>([\s\S]*?)<\/link>/)?.[1] ?? "") ||
      chunk.match(/<link[^>]*href="([^"]+)"/)?.[1] ||
      "";
    const description =
      chunk.match(/<description[^>]*>([\s\S]*?)<\/description>/)?.[1] ??
      chunk.match(/<summary[^>]*>([\s\S]*?)<\/summary>/)?.[1] ??
      "";
    const published =
      stripHtml(
        chunk.match(/<pubDate>([\s\S]*?)<\/pubDate>/)?.[1] ??
          chunk.match(/<updated>([\s\S]*?)<\/updated>/)?.[1] ??
          "",
      ) || null;
    if (!title || !isAllowedUrl(link)) return [];
    return [
      {
        url: link,
        title,
        snippet: clip(description || title),
        source,
        topic,
        publishedAt: published,
      },
    ];
  });
}

async function owaspPages(): Promise<IncomingDoc[]> {
  const pages = [
    {
      url: "https://owasp.org/www-project-top-ten/",
      title: "OWASP Top Ten",
      snippet:
        "Elenco OWASP dei rischi di sicurezza più critici per le applicazioni web, con indicazioni difensive e di verifica.",
    },
    {
      url: "https://cheatsheetseries.owasp.org/",
      title: "OWASP Cheat Sheet Series",
      snippet:
        "Raccolta di schede pratiche OWASP per hardening, autenticazione, sessioni e sviluppo sicuro.",
    },
  ];
  const docs: IncomingDoc[] = [];
  for (const page of pages) {
    try {
      const html = await fetchAllowed(page.url);
      const extracted = clip(html.replace(/<script[\s\S]*?<\/script>/gi, " "), 280);
      docs.push({
        url: page.url,
        title: page.title,
        snippet: extracted.length > 40 ? extracted : page.snippet,
        source: "OWASP",
        topic: "hacking-etico",
        publishedAt: null,
      });
    } catch {
      docs.push({
        ...page,
        source: "OWASP",
        topic: "hacking-etico",
        publishedAt: null,
      });
    }
  }
  return docs;
}

const JOBS: SourceJob[] = [
  {
    id: "wikipedia-it",
    name: "Wikipedia in italiano",
    homepage: "https://it.wikipedia.org/",
    run: async () => [
      ...(await wikipediaSearch("it", "tecnologia", "mondo")),
      ...(await wikipediaSearch("it", "sicurezza informatica", "hacking-etico")),
      ...(await wikipediaSearch("it", "intelligenza artificiale", "hi-tech")),
      ...(await wikipediaSearch("it", "informatica", "innovazioni")),
    ],
  },
  {
    id: "wikipedia-en",
    name: "Wikipedia in inglese",
    homepage: "https://en.wikipedia.org/",
    run: async () => [
      ...(await wikipediaSearch("en", "science technology", "mondo")),
      ...(await wikipediaSearch("en", "computer security", "hacking-etico")),
      ...(await wikipediaSearch("en", "high technology", "hi-tech")),
      ...(await wikipediaSearch("en", "computer science", "innovazioni")),
    ],
  },
  {
    id: "arxiv",
    name: "arXiv",
    homepage: "https://arxiv.org/",
    run: async () => [
      ...(await arxivFeed("cs.CR", "hacking-etico")),
      ...(await arxivFeed("cs.AI", "innovazioni")),
      ...(await arxivFeed("cs.SE", "hi-tech")),
      ...(await arxivFeed("cs.NI", "hi-tech")),
    ],
  },
  {
    id: "cisa",
    name: "CISA",
    homepage: "https://www.cisa.gov/",
    run: async () =>
      rssItems(
        await fetchAllowed("https://www.cisa.gov/cybersecurity-advisories/cybersecurity-advisories.xml"),
        "CISA",
        "hacking-etico",
      ),
  },
  {
    id: "owasp",
    name: "OWASP",
    homepage: "https://owasp.org/",
    run: owaspPages,
  },
  {
    id: "w3c",
    name: "W3C",
    homepage: "https://www.w3.org/",
    run: async () => rssItems(await fetchAllowed("https://www.w3.org/blog/feed/"), "W3C", "hi-tech"),
  },
  {
    id: "ietf",
    name: "IETF",
    homepage: "https://www.ietf.org/",
    run: async () => rssItems(await fetchAllowed("https://www.ietf.org/blog/feed/"), "IETF", "hi-tech"),
  },
];

async function upsertSource(job: SourceJob, status: string, error: string | null, count: number) {
  await sql(
    `insert into sources (id, name, homepage, last_status, last_error, last_fetched_at, document_count)
     values ($1, $2, $3, $4, $5, now(), $6)
     on conflict (id) do update set
       name = excluded.name,
       homepage = excluded.homepage,
       last_status = excluded.last_status,
       last_error = excluded.last_error,
       last_fetched_at = excluded.last_fetched_at,
       document_count = excluded.document_count`,
    [job.id, job.name, job.homepage, status, error, count],
  );
}

async function upsertDocument(doc: IncomingDoc): Promise<boolean> {
  if (!isAllowedUrl(doc.url)) return false;
  const title = normalizeText(doc.title).slice(0, 300);
  const snippet = normalizeText(doc.snippet).slice(0, 400);
  if (!title || !snippet) return false;
  const topic = classifyTopic(title, snippet, doc.topic);
  if (!topic) return false;
  await sql(
    `insert into documents (url, title, snippet, source, topic, published_at, indexed_at, search_vector)
     values ($1, $2, $3, $4, $5, $6, now(), to_tsvector('simple', $2 || ' ' || $3))
     on conflict (url) do update set
       title = excluded.title,
       snippet = excluded.snippet,
       source = excluded.source,
       topic = excluded.topic,
       published_at = excluded.published_at,
       indexed_at = now(),
       search_vector = excluded.search_vector`,
    [doc.url, title, snippet, doc.source, topic, doc.publishedAt],
  );
  return true;
}

export async function acquireAll(): Promise<{ indexed: number; errors: string[] }> {
  await sql(`update acquire_state set last_started_at = now(), last_status = 'in corso' where id = 1`);
  let indexed = 0;
  const errors: string[] = [];
  for (const job of JOBS) {
    try {
      const docs = await job.run();
      let kept = 0;
      for (const doc of docs) {
        if (await upsertDocument(doc)) kept += 1;
      }
      indexed += kept;
      await upsertSource(job, "ok", null, kept);
    } catch (error) {
      const message = error instanceof Error ? error.message : "errore sconosciuto";
      errors.push(`${job.name}: ${message}`);
      await upsertSource(job, "errore", message, 0);
    }
  }
  const total = await sql<{ count: string }>(`select count(*)::text as count from documents`);
  await sql(
    `update acquire_state
     set last_finished_at = now(), last_status = $1, documents_indexed = $2
     where id = 1`,
    [errors.length ? "parziale" : "ok", Number(total[0]?.count ?? indexed)],
  );
  return { indexed, errors };
}

export async function ensureIndex(): Promise<void> {
  if (cache.acquireLock) {
    await cache.acquireLock;
    return;
  }
  cache.acquireLock = (async () => {
    const rows = await sql<{
      last_finished_at: string | null;
      last_status: string | null;
      documents_indexed: number;
    }>(`select last_finished_at, last_status, documents_indexed from acquire_state where id = 1`);
    const state = rows[0];
    const finished = state?.last_finished_at ? Date.parse(state.last_finished_at) : 0;
    const age = Date.now() - finished;
    const empty = Number(state?.documents_indexed ?? 0) === 0;
    if (!empty && finished && age < STALE_MS) return;
    if (finished && age < MIN_INTERVAL_MS && !empty) return;
    if (state?.last_status === "in corso" && finished === 0) {
      const started = await sql<{ last_started_at: string | null }>(
        `select last_started_at from acquire_state where id = 1`,
      );
      const startedAt = started[0]?.last_started_at ? Date.parse(started[0].last_started_at) : 0;
      if (startedAt && Date.now() - startedAt < MIN_INTERVAL_MS) return;
    }
    await acquireAll();
  })().finally(() => {
    cache.acquireLock = undefined;
  });
  await cache.acquireLock;
}

export function listSourceCatalog() {
  return JOBS.map((job) => ({ id: job.id, name: job.name, homepage: job.homepage }));
}
