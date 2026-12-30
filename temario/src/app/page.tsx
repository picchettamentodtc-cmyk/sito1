import Link from "next/link";
import { SearchForm } from "@/components/SearchForm";
import { ensureIndex } from "@/lib/acquire";
import { indexStats } from "@/lib/search";
import { TOPICS } from "@/lib/topics";

export const dynamic = "force-dynamic";

export default async function HomePage() {
  await ensureIndex();
  const stats = await indexStats();

  return (
    <div className="page home">
      <p className="eyebrow">Motore di ricerca tematico</p>
      <h1>Temario</h1>
      <p className="lede">
        Cerca informazioni pubbliche e lecite su scala globale: hacking etico difensivo, sviluppo
        hi-tech e innovazioni informatiche.
      </p>
      <SearchForm />
      <p className="stats">
        {stats.documents > 0
          ? `${stats.documents} documenti in indice`
          : "Indice in aggiornamento dalle fonti pubbliche"}
      </p>
      <ul className="topic-grid">
        {TOPICS.map((topic) => (
          <li key={topic.id}>
            <Link href={`/risultati?topic=${topic.id}`}>
              <strong>{topic.label}</strong>
              <span>{topic.hint}</span>
            </Link>
          </li>
        ))}
      </ul>
    </div>
  );
}
