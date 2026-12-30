import { sql } from "./db";
import { stripHtml } from "./fetch-source";
import { isAllowedQuery, sanitizeQuery } from "./filter";
import { isTopicId, type TopicId } from "./topics";

export type SearchHit = {
  url: string;
  title: string;
  snippet: string;
  source: string;
  topic: string;
  published_at: string | null;
};

export type SearchResult = {
  query: string;
  topic: TopicId | null;
  blocked: boolean;
  hits: SearchHit[];
};

export async function searchDocuments(rawQuery: string, rawTopic?: string | null): Promise<SearchResult> {
  const query = sanitizeQuery(rawQuery);
  const topic = isTopicId(rawTopic) ? rawTopic : null;
  if (!isAllowedQuery(query)) {
    return { query, topic, blocked: true, hits: [] };
  }

  if (!query && !topic) {
    return { query, topic, blocked: false, hits: [] };
  }

  if (!query && topic) {
    const hits = await sql<SearchHit>(
      `select url, title, snippet, source, topic, published_at
       from documents
       where topic = $1
       order by indexed_at desc
       limit 30`,
      [topic],
    );
    return { query, topic, blocked: false, hits: hits.map(cleanHit) };
  }

  const hits = await sql<SearchHit>(
    `select url, title, snippet, source, topic, published_at
     from documents
     where ($2::text is null or topic = $2)
       and (
         search_vector @@ plainto_tsquery('simple', $1)
         or title ilike '%' || $1 || '%'
         or snippet ilike '%' || $1 || '%'
       )
     order by
       case when search_vector @@ plainto_tsquery('simple', $1) then 0 else 1 end,
       indexed_at desc
     limit 30`,
    [query, topic],
  );
  return { query, topic, blocked: false, hits: hits.map(cleanHit) };
}

function cleanHit(hit: SearchHit): SearchHit {
  return {
    ...hit,
    title: stripHtml(hit.title),
    snippet: stripHtml(hit.snippet),
  };
}

export async function indexStats() {
  const docs = await sql<{ count: string }>(`select count(*)::text as count from documents`);
  const state = await sql<{
    last_finished_at: string | null;
    last_status: string | null;
    documents_indexed: number;
  }>(`select last_finished_at, last_status, documents_indexed from acquire_state where id = 1`);
  return {
    documents: Number(docs[0]?.count ?? 0),
    lastFinishedAt: state[0]?.last_finished_at ?? null,
    lastStatus: state[0]?.last_status ?? "mai",
  };
}
