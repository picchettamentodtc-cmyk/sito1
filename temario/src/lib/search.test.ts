import assert from "node:assert/strict";
import test from "node:test";
import { sql } from "./db";
import { searchDocuments } from "./search";

test("cerca un documento indicizzato e rifiuta query fuori tema", async () => {
  await sql(
    `insert into documents (url, title, snippet, source, topic, published_at, indexed_at, search_vector)
     values ($1, $2, $3, $4, $5, null, now(), to_tsvector('simple', $2 || ' ' || $3))
     on conflict (url) do update set title = excluded.title, snippet = excluded.snippet, search_vector = excluded.search_vector`,
    [
      "https://owasp.org/www-project-top-ten/",
      "OWASP Top Ten",
      "Guida difensiva ai rischi di sicurezza delle applicazioni web",
      "OWASP",
      "hacking-etico",
    ],
  );

  const found = await searchDocuments("OWASP", "hacking-etico");
  assert.equal(found.blocked, false);
  assert.ok(found.hits.some((hit) => hit.title.includes("OWASP")));

  const blocked = await searchDocuments("ransomware builder");
  assert.equal(blocked.blocked, true);
  assert.equal(blocked.hits.length, 0);
});
