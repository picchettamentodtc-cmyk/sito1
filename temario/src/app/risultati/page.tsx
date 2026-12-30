import { SearchForm } from "@/components/SearchForm";
import { ensureIndex } from "@/lib/acquire";
import { searchDocuments } from "@/lib/search";
import { topicLabel } from "@/lib/topics";

export const dynamic = "force-dynamic";

export default async function ResultsPage({
  searchParams,
}: {
  searchParams: Promise<{ q?: string; topic?: string }>;
}) {
  const params = await searchParams;
  await ensureIndex();
  const result = await searchDocuments(params.q ?? "", params.topic);

  return (
    <div className="page">
      <h1>Risultati</h1>
      <SearchForm query={result.query} topic={result.topic ?? ""} />
      {result.blocked ? (
        <p className="notice">Questa ricerca è fuori dai temi ammessi.</p>
      ) : !result.query && !result.topic ? (
        <p className="notice">Scrivi una ricerca oppure scegli un tema.</p>
      ) : result.hits.length === 0 ? (
        <p className="notice">Nessun risultato per questa ricerca.</p>
      ) : (
        <ol className="results">
          {result.hits.map((hit) => (
            <li key={hit.url}>
              <p className="meta">
                {topicLabel(hit.topic)} · {hit.source}
              </p>
              <a href={hit.url} rel="noopener noreferrer" target="_blank">
                {hit.title}
              </a>
              <p>{hit.snippet}</p>
            </li>
          ))}
        </ol>
      )}
    </div>
  );
}
