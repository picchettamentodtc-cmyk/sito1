import { ensureIndex, listSourceCatalog } from "@/lib/acquire";
import { sql } from "@/lib/db";
import { indexStats } from "@/lib/search";

export const dynamic = "force-dynamic";

function formatWhen(value: string | null): string {
  if (!value) return "non ancora aggiornata";
  const date = new Date(value);
  if (Number.isNaN(date.getTime())) return "non ancora aggiornata";
  return new Intl.DateTimeFormat("it-IT", {
    dateStyle: "medium",
    timeStyle: "short",
  }).format(date);
}

export default async function SourcesPage() {
  await ensureIndex();
  const stats = await indexStats();
  const rows = await sql<{
    id: string;
    name: string;
    homepage: string;
    last_status: string | null;
    last_error: string | null;
    last_fetched_at: string | null;
    document_count: number;
  }>(
    `select id, name, homepage, last_status, last_error, last_fetched_at, document_count
     from sources
     order by name`,
  );
  const byId = new Map(rows.map((row) => [row.id, row]));

  return (
    <div className="page">
      <h1>Fonti</h1>
      <p className="lede">
        Temario acquisisce solo pagine pubbliche da un elenco chiuso. Ultimo aggiornamento:{" "}
        {formatWhen(stats.lastFinishedAt)}. Documenti in indice: {stats.documents}.
      </p>
      <ul className="source-list">
        {listSourceCatalog().map((source) => {
          const row = byId.get(source.id);
          return (
            <li key={source.id}>
              <a href={source.homepage} rel="noopener noreferrer" target="_blank">
                {source.name}
              </a>
              <p>
                Stato: {row?.last_status ?? "in attesa"} · documenti tenuti: {row?.document_count ?? 0} ·{" "}
                {formatWhen(row?.last_fetched_at ?? null)}
              </p>
              {row?.last_error ? <p className="error">{row.last_error}</p> : null}
            </li>
          );
        })}
      </ul>
    </div>
  );
}
