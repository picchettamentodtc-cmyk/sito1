import { NextResponse } from "next/server";
import { ensureIndex } from "@/lib/acquire";
import { allowRequest, clientKey } from "@/lib/rate-limit";
import { searchDocuments } from "@/lib/search";

export const dynamic = "force-dynamic";

export async function GET(request: Request) {
  if (!allowRequest(`search:${clientKey(request)}`, 30, 60_000)) {
    return NextResponse.json({ error: "Troppe ricerche. Riprova tra poco." }, { status: 429 });
  }
  await ensureIndex();
  const url = new URL(request.url);
  const result = await searchDocuments(url.searchParams.get("q") ?? "", url.searchParams.get("topic"));
  return NextResponse.json(result);
}
