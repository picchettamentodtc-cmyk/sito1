import assert from "node:assert/strict";
import test from "node:test";
import { isAllowedUrl } from "./allowlist";

test("accetta solo host in elenco", () => {
  assert.equal(isAllowedUrl("https://it.wikipedia.org/wiki/Informatica"), true);
  assert.equal(isAllowedUrl("https://export.arxiv.org/api/query"), true);
  assert.equal(isAllowedUrl("https://example.com/secret"), false);
  assert.equal(isAllowedUrl("javascript:alert(1)"), false);
  assert.equal(isAllowedUrl("https://user:pass@it.wikipedia.org/wiki/Test"), false);
});
