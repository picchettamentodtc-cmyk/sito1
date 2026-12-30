export async function register() {
  if (process.env.NEXT_RUNTIME === "nodejs") {
    const { ensureIndex } = await import("./lib/acquire");
    void ensureIndex().catch(() => undefined);
  }
}
