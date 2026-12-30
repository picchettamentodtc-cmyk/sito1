import { TOPICS } from "@/lib/topics";

export function SearchForm({
  query = "",
  topic = "",
}: {
  query?: string;
  topic?: string;
}) {
  return (
    <form className="search-form" action="/risultati" method="get" role="search">
      <label className="sr-only" htmlFor="q">
        Cerca
      </label>
      <input
        id="q"
        name="q"
        type="search"
        defaultValue={query}
        placeholder="Cerca un tema, una tecnologia, un advisory"
        maxLength={120}
        autoComplete="off"
      />
      <label className="sr-only" htmlFor="topic">
        Tema
      </label>
      <select id="topic" name="topic" defaultValue={topic}>
        <option value="">Tutti i temi</option>
        {TOPICS.map((item) => (
          <option key={item.id} value={item.id}>
            {item.label}
          </option>
        ))}
      </select>
      <button type="submit">Cerca</button>
    </form>
  );
}
