import assert from "node:assert/strict";
import test from "node:test";
import { classifyTopic, isAllowedQuery, isBlockedContent, sanitizeQuery } from "./filter";

test("scarta contenuti operativi di attacco", () => {
  assert.equal(isBlockedContent("download exploit poc for the service"), true);
  assert.equal(isAllowedQuery("ransomware builder"), false);
  assert.equal(isAllowedQuery("OWASP hardening"), true);
});

test("tiene il materiale difensivo di hacking etico", () => {
  assert.equal(
    classifyTopic("CISA advisory", "Patch and hardening guidance for a vulnerability", "hacking-etico"),
    "hacking-etico",
  );
  assert.equal(classifyTopic("Note sparse", "download exploit poc", "hacking-etico"), null);
});

test("ripulisce la query", () => {
  assert.equal(sanitizeQuery("  intelligenza   artificiale  "), "intelligenza artificiale");
  assert.equal(sanitizeQuery("a".repeat(200)).length, 120);
});
