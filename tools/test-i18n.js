// The overlay's installed story languages and dialogue fallbacks, without the game.
"use strict";
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const test = require("node:test");
const vm = require("node:vm");

const source = fs.readFileSync(path.join(__dirname, "../overlay/js/i18n.js"), "utf8");
function load(scripts = {}, language = "en-US") {
  const ctx = { OSV_SCRIPTS: scripts, navigator: { language } };
  ctx.window = ctx;
  vm.runInNewContext(source, ctx);
  return ctx;
}

const available = (i18n) => Array.from(i18n.languages().filter((l) => l.available), (l) => l.code);

test("main languages and nonblank translations sort ahead of the other languages", () => {
  const { I18n } = load({
    story: {
      language: "de",
      title: { de: "Der Rabe", fr: "Le corbeau" },
      beats: {
        start: {
          say: [{ text: "Komm mit." }, { text: { de: "Hier.", ru: "Здесь.", pt: "  ", ja: null } }],
          prompt: { de: "Und jetzt?", it: "E ora?" },
          choices: [{ text: { de: "Warten.", pl: "Czekać.", nl: "Wachten." }, next: "end" }],
        },
      },
      cast: { partner: { title: { zh: "Metadata" } } },
    },
    another: { title: "English by default" },
  });
  assert.deepEqual(available(I18n), ["en", "ru", "de", "fr", "it", "pl", "nl"]);
  const langs = I18n.languages();
  assert.equal(langs.findIndex((l) => !l.available), 7);
  assert.ok(langs.slice(7).every((l) => !l.available));
  assert.equal(langs.length, 15);
});

test("reloading stories clears availability, even when English trigger lines remain", () => {
  const ctx = load({ story: { language: "ru", title: "Ворон" } });
  assert.deepEqual(available(ctx.I18n), ["ru"]);
  ctx.OSV_SCRIPTS = {};
  ctx.I18n.reset();
  assert.deepEqual(available(ctx.I18n), []);
  assert.equal(ctx.I18n.languages().length, 14);
  assert.equal(ctx.I18n.lang(), "en");
});

test("Auto uses an available game language and explicit choices still fall back", () => {
  const { I18n } = load({ story: { title: { en: "The raven", de: "Der Rabe" } } }, "ja-JP");
  I18n.setGame("GERMAN");
  assert.equal(I18n.lang(), "de");
  I18n.setGame("JAPANESE");
  assert.equal(I18n.lang(), "en");
  I18n.set("ja");
  assert.equal(I18n.lang(), "ja");
  assert.equal(I18n.text({ en: "Here.", ru: "Здесь.", ja: " " }, "ru"), "Здесь.");
});

test("a saved story-supplied language stays selectable if its pack is removed", () => {
  const { I18n } = load();
  I18n.set("nl");
  const picked = I18n.languages().find((l) => l.code === "nl");
  assert.equal(picked?.available, false);
  assert.equal(I18n.lang(), "nl");
  I18n.set("auto");
  assert.equal(I18n.languages().some((l) => l.code === "nl"), false);
});

test("story ending controls use the UI language without translated dialogue", () => {
  const { I18n } = load();
  I18n.setGame("RUSSIAN");
  assert.equal(I18n.lang(), "en");
  assert.equal(I18n.uiWord("storyEnd"), "Конец");
  assert.equal(I18n.uiWord("finish"), "Завершить");
  assert.equal(I18n.uiWord("replay"), "Повторить");
  assert.equal(I18n.uiWord("replayTag"), "Повтор");
  I18n.set("fr");
  assert.equal(I18n.uiWord("offerReplay"), "Proposer de rejouer à la fin de l'histoire");
});

test("every UI language has every Settings text of its own, and the panel only uses known keys", () => {
  const { I18n } = load();
  const codes = I18n.languages().map((l) => l.code);
  assert.ok(codes.length >= 14);
  for (const code of codes) assert.equal(I18n.missingUi(code).length, 0, "settings texts missing for " + code);
  I18n.set("ru");
  for (const k of I18n.SETTINGS_KEYS) assert.match(I18n.uiWord(k), /[Ѐ-ӿ]/, "ru " + k + " is still English");
  const html = fs.readFileSync(path.join(__dirname, "../overlay/index.html"), "utf8");
  const used = [...html.matchAll(/data-ui(?:-aria)?="(\w+)"/g)].map((m) => m[1]);
  assert.ok(used.length >= 10);
  for (const k of used) assert.ok(I18n.SETTINGS_KEYS.includes(k), "index.html uses an untranslated key " + k);
});

test("the language list is marked for one story: its languages available, the rest fall back", () => {
  const { I18n } = load({
    guild: { language: "en", title: { en: "Exam", ru: "Экзамен" }, beats: { a: { say: [{ text: { en: "Hi.", ru: "Привет." } }] } } },
    other: { language: "en", title: { de: "Prüfung", fr: "Examen" } },
  });
  const guild = I18n.languages({ language: "en", title: { en: "Exam", ru: "Экзамен" } });
  assert.deepEqual(Array.from(guild.filter((l) => l.available), (l) => l.code), ["en", "ru"]);
  assert.equal(I18n.languages().filter((l) => l.available).length, 4);
});

test("Auto is marked by the language it resolves to for the story", () => {
  const { I18n } = load({}, "ru-RU");
  const story = { language: "en", title: { en: "Exam", ru: "Экзамен" } };
  assert.equal(I18n.autoAvailable(story), true);
  I18n.setGame("GERMAN");
  assert.equal(I18n.autoAvailable(story), false);
  assert.equal(I18n.autoAvailable({ title: "English only" }), false);
});
