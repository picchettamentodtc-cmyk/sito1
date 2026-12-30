import { NextResponse } from "next/server";
import { ensureIndex, listSourceCatalog } from "@/lib/acquire";
import { sql } from "@/lib/db";
import { allowRequest, clientKey } from "@/lib/rate-limit";
import { indexStats } from "@/lib/search";

export const dynamic = "force-dynamic";

export async function GET(request: Request) {
  if (!allowRequest(`fonti:${clientKey(request)}`, 20, 60_000)) {
    return NextResponse.json({ error: "Troppe richieste. Riprova tra poco." }, { status: 429 });
  }
  await ensureIndex();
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
  return NextResponse.json({
    catalog: listSourceCatalog(),
    sources: rows,
    stats: await indexStats(),
  });
}
