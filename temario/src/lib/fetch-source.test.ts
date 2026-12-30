import assert from "node:assert/strict";
import test from "node:test";
import { clip, stripHtml } from "./fetch-source";

test("estrae il testo anche dai blocchi CDATA", () => {
  assert.equal(stripHtml("<![CDATA[Privacy sul web]]>"), "Privacy sul web");
  assert.match(clip("<![CDATA[Standard aperti per il web]]>"), /Standard aperti/);
});

test("decodifica gli apostrofi HTML negli estratti", () => {
  assert.equal(stripHtml("sull&#039;argomento e c&#039;è"), "sull'argomento e c'è");
});
