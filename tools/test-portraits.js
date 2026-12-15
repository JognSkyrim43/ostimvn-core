#!/usr/bin/env node
// Test the shared portrait picker without the game or a browser. Run with node tools/test-portraits.js.
"use strict";
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const test = require("node:test");
const vm = require("node:vm");
const mock = require("../spec/api-fixtures/portraits.json");

const window = {};
const portraits = (pack, fields = {}) => ({ pack, name: pack, images: { default: "/" + pack + "/default.png" }, ...fields });
const user = portraits("user");
const editable = portraits("my-gallery", { editable: true });
const ordered = portraits("ordered");
const linked = portraits("guild", { story: "Guild College" });
const mod = portraits("mod", { priority: 20 });
const fallback = portraits("fallback", { role: "fallback", priority: 100 });
const placeholder = portraits("ostimvn-placeholders");
const packs = [placeholder, fallback, mod, linked, ordered, user, editable];
const story = { portraitStory: "Guild College", portraitPacks: [linked.pack] };
const settings = { packOrder: [placeholder.pack, ordered.pack] };
const lydia = "Skyrim.esm|0A2C8E";
const api = {
  settings: async () => settings,
  portraits: async (id) => id === lydia ? [linked, mod] : [editable, { ...user, images: { ...user.images, happy: "/user/happy.png" } }],
  url: (p) => p,
};
const picker = fs.readFileSync(path.join(__dirname, "../overlay/js/portraits.js"), "utf8");
vm.runInNewContext(picker, { window, Api: api });
const { pick, entry, src, load } = window.Portraits;

function overlay(artFor = {}) {
  const elements = Object.fromEntries(["vn", "vnBox", "vnName", "vnText", "vnBack", "vnNext", "vnEnding", "vnFinish", "vnReplay", "stage", "vnDlg"].map((id) =>
    [id, { classList: { toggle() {} }, addEventListener() {}, getBoundingClientRect: () => ({}) }]));
  const figures = new Map();
  const handlers = {};
  elements.stage.querySelectorAll = () => [...figures.values()];
  Object.defineProperty(elements.stage, "innerHTML", { set(html) {
    figures.clear();
    elements.stage.flipped = {};
    for (const [, flip, who] of html.matchAll(/class="fig( flip)?" data-who="([^"]+)"/g)) elements.stage.flipped[who] = !!flip;
    for (const [, who, source] of html.matchAll(/data-who="([^"]+)"[^>]*><img class="lit" src="([^"]+)"/g)) {
      const img = { src: source, addEventListener() {}, getBoundingClientRect: () => ({}),
        getAttribute(k) { return this[k]; }, setAttribute(k, v) { this[k] = v; } };
      const fig = { dataset: { who }, style: {}, querySelector: (s) => s === "img.lit" ? img : null,
        classList: { toggle(k, value) { if (k === "speaking") fig.speaking = value; } }, remove: () => figures.delete(who) };
      figures.set(who, fig);
    }
  } });
  const art = {
    player: { src: "/player/default.png", emotions: { happy: "/player/happy.png", shy: "/player/shy.png" }, ...artFor.player },
    lydia: { src: "/lydia/default.png", emotions: { shy: "/lydia/shy.png", happy: "/lydia/happy.png" }, ...artFor.lydia },
    aela: { emotions: { happy: "/aela/happy.png" }, ...artFor.aela },
  };
  const ctx = { document: { getElementById: (id) => elements[id] }, I18n: { text: (s) => s, word: (s) => s, uiWord: (s) => s, list: (names) => names.join(", ") },
    location: { protocol: "http:", search: "" }, Portraits: { src, entry: (id) => art[id], load() {} },
    URLSearchParams, addEventListener() {}, clearTimeout() {}, clearInterval() {}, setTimeout() {},
    Panel: { progress() {}, canStep: () => false }, Bridge: { call: async () => ({}), log() {}, on(type, handler) { handlers[type] = handler; } } };
  ctx.window = ctx;
  vm.runInNewContext(fs.readFileSync(path.join(__dirname, "../overlay/js/vn.js"), "utf8"), ctx);
  const { VN } = ctx;
  const actors = [{ player: true, formId: 20 }, { id: "lydia", formId: 100 }, { id: "aela", formId: 101 }];
  VN.setCast({ actors });
  const image = (who) => figures.get(who)?.querySelector("img.lit").src;
  return { ctx, VN, actors, image, figures, elements, handlers, next: elements.vnNext.onclick, back: elements.vnBack.onclick };
}

function playtestFixture(labels = ["Stay", "Stay", "Hidden"]) {
  const { ctx, VN, elements, handlers } = overlay();
  let firstVisible = 0;
  let cover = null;
  const rowHeight = 20;
  const visibleRows = 5;
  const show = (node, text, row) => Object.assign(node, {
    textContent: text, hidden: false, disabled: false, clicks: 0,
    getClientRects() { return this.hidden ? [] : [{}]; },
    getBoundingClientRect() {
      const top = row === undefined ? 120 : (row - firstVisible) * rowHeight;
      return { left: 0, top, width: 100, height: rowHeight };
    },
    contains(hit) { return hit === this; },
    scrollIntoView() {
      if (row === undefined) return;
      if (row < firstVisible) firstVisible = row;
      if (row >= firstVisible + visibleRows) firstVisible = row - visibleRows + 1;
    },
    click() { ++this.clicks; },
  });
  const choices = labels.map((label, i) => show({}, label, i));
  if (choices[2]?.textContent === "Hidden") choices[2].hidden = true;
  const next = show(elements.vnNext, "Next");
  const finish = show(elements.vnFinish ??= {}, "Finish");
  const replay = show(elements.vnReplay ??= {}, "Replay");
  finish.hidden = replay.hidden = true;
  ctx.document.querySelectorAll = () => [...choices, replay];
  ctx.document.elementFromPoint = (_x, y) => {
    if (y >= 120 && y < 120 + rowHeight) return replay;
    if (y < 0 || y >= visibleRows * rowHeight) return null;
    const button = choices[firstVisible + Math.floor(y / rowHeight)];
    return button === cover ? {} : button;
  };
  ctx.getComputedStyle = () => ({ visibility: "visible" });
  show(elements.vnName, "Lydia");
  show(elements.vnText, "Ready?");
  ctx.Director = { active: true, busy: () => false, script: { beats: { last: { end: true } } }, beatId: "last" };
  VN.history = [{}];
  VN.pos = 0;
  let reply;
  ctx.osv_playtest_reply = (wire) => { reply = JSON.parse(wire); };
  const request = (action, fields = {}) => {
    handlers.playtestRequest({ request: 1, action, ...fields });
    return reply;
  };
  return { ctx, choices, next, finish, replay, request,
    scrollTo(row) { firstVisible = row; }, coverChoice(button) { cover = button; } };
}

test("playtest input and read capabilities follow the native gate and note panel", () => {
  const { ctx, choices, next, request } = playtestFixture();
  for (const reason of ["overlay-has-no-cursor", "game-menu-open", "note-panel-open"]) {
    if (reason === "note-panel-open") ctx.ReviewNotes = { paused: () => true };
    const fields = reason === "note-panel-open" ? {} : { blocked: reason };
    const read = request("read", fields);
    assert.equal(read.line, "Ready?");
    assert.equal(read.canForward, false);
    assert.equal(read.reason, reason);
    assert.deepEqual(read.choices, []);
    assert.equal(request("pick", { text: "Stay", ordinal: 1, ...fields }).reason, reason);
    assert.equal(request("forward", fields).reason, reason);
    assert.equal(choices[0].clicks, 0);
    assert.equal(next.clicks, 0);
  }
});

test("playtest input uses one-based ordinals among visible choices with the same text", () => {
  const { choices, request } = playtestFixture();
  assert.deepEqual(request("read").choices, [{ text: "Stay", visible: true }, { text: "Stay", visible: true }]);
  assert.equal(request("pick", { text: "Stay" }).reason, "ambiguous-choice");
  assert.equal(request("pick", { text: "Stay", ordinal: 0 }).reason, "invalid-choice-ordinal");
  assert.equal(request("pick", { text: "Stay", ordinal: 3 }).reason, "choice-ordinal-out-of-range");
  assert.equal(request("pick", { text: "Hidden", ordinal: 1 }).reason, "choice-not-visible");
  assert.equal(request("pick", { text: "Stay", ordinal: 2 }).ok, true);
  assert.deepEqual(choices.map((choice) => choice.clicks), [0, 1, 0]);
});

test("playtest choices report clipping and scroll and hit-test before selecting", () => {
  const labels = Array.from({ length: 50 }, (_, i) => "Choice " + (i + 1));
  const { choices, request, scrollTo, coverChoice } = playtestFixture(labels);
  const expected = (first) => labels.map((text, i) => ({ text, visible: i >= first && i < first + 5 }));
  assert.deepEqual(request("read").choices, expected(0));
  scrollTo(20);
  assert.deepEqual(request("read").choices, expected(20));
  assert.equal(request("pick", { text: "Choice 50" }).ok, true);
  assert.equal(choices[49].clicks, 1);
  assert.deepEqual(request("read").choices, expected(45));

  coverChoice(choices[0]);
  assert.equal(request("pick", { text: "Choice 1" }).reason, "choice-not-visible");
  assert.equal(choices[0].clicks, 0);
  const firstPage = expected(0);
  firstPage[0].visible = false;
  assert.deepEqual(request("read").choices, firstPage);
});

test("playtest input uses Finish or Continue and exposes visible Replay", () => {
  const { next, finish, replay, request } = playtestFixture();
  assert.equal(request("forward").ok, true);
  assert.equal(next.clicks, 1);
  next.hidden = true;
  finish.hidden = replay.hidden = false;
  for (const label of ["Finish", "Continue"]) {
    finish.textContent = label;
    assert.equal(request("read").canForward, true);
    assert.equal(request("forward").ok, true);
  }
  assert.equal(finish.clicks, 2);
  replay.textContent = "?????????";
  assert.ok(request("read").choices.some((choice) => choice.text === "?????????" && choice.visible));
  assert.equal(request("pick", { text: "?????????" }).ok, true);
  assert.equal(replay.clicks, 1);
});

test("playtest read does not announce an ending during a scene move", () => {
  const { ctx, request } = playtestFixture();
  assert.equal(request("read").end, true);
  ctx.Director.busy = () => true;
  const read = request("read");
  assert.equal(read.end, false);
  assert.equal(read.canForward, false);
  assert.equal(request("forward").reason, "director-busy");
});

test("console hooks inspect rendered lines, stop at choices and use their displayed indexes", async () => {
  const { ctx, actors, elements } = overlay();
  const events = {}, replies = [];
  Object.assign(ctx.Bridge, {
    on(type, handler) { events[type] = handler; },
    async call(op, args) {
      if (op === "requirements") return [false];
      if (op === "vn-test-result") replies.push(JSON.parse(JSON.stringify(args)));
      return {};
    },
  });
  Object.assign(ctx.Panel, { render() {}, started() {}, end() {} });
  const longLine = "A long final line. The choices wait until the last page of this line.";
  elements.vnText.clientWidth = 100;
  elements.vnBox.appendChild = () => {};
  ctx.getComputedStyle = () => ({ fontSize: "12", lineHeight: "12" });
  ctx.document.createElement = () => ({ setAttribute() {}, style: {},
    get offsetHeight() { return this.textContent.length > 28 ? 50 : 12; } });
  Object.assign(actors[0], { name: "Player" });
  Object.assign(actors[1], { name: "Lydia" });
  ctx.OSV_SCRIPTS = { version: { versionOf: "story", start: "first", beats: {
    first: { say: [
      { who: "partner", text: "Hello, {player}.", emotion: "happy" },
      { who: "player", text: longLine, emotions: { partner: "shy" } },
    ], choices: [
      { text: "Hidden", requires: { flags: { permit: 1 } }, next: "wrong" },
      { text: "Ask {partner}", next: "right" },
    ] },
    right: { scene: "S2", say: [{ who: "partner", text: "We made it." }], end: true },
  } } };
  for (const file of ["director.js", "app.js"]) {
    vm.runInNewContext(fs.readFileSync(path.join(__dirname, "../overlay/js", file), "utf8"), ctx);
  }
  const scene = { active: true, sceneEpoch: 4, sceneId: "S1", script: "version", actors };
  events.start(scene);
  const call = (op, index = undefined, epoch = 4) => {
    events["vn-test"]({ op, index, epoch, ticket: "test-ticket" });
    const { ticket, result } = replies.pop();
    assert.equal(ticket, "test-ticket");
    return result;
  };
  assert.equal(call("vn-next").reason, "beat-busy");
  await new Promise(setImmediate);
  const state = call("vn-state").state;
  assert.deepEqual([state.storyId, state.versionId, state.beatId, state.lineIndex, state.speaker, state.text],
    ["story", "version", "first", 0, "Lydia", "Hello, Player."]);
  assert.deepEqual(state.actors.map((a) => a.emotion), ["default", "happy", "default"]);
  assert.deepEqual(call("vn-state").state, state);
  assert.equal(call("vn-choose", 0).reason, "choice-not-shown");
  const next = call("vn-next");
  assert.equal(next.advanced, true);
  assert.equal(next.state.lineIndex, 1);
  assert.equal(next.state.text, longLine);
  assert.equal(next.state.actors[1].emotion, "shy");
  assert.deepEqual(next.state.choices, []);
  const last = call("vn-next");
  assert.equal(last.advanced, false);
  assert.equal(last.pageAdvanced, true);
  assert.equal(last.state.lineIndex, 1);
  assert.deepEqual(last.state.choices, [{ index: 0, authoredIndex: 1, text: "Ask Lydia", next: "right", enabled: true }]);
  assert.equal(call("vn-next").reason, "last-line");
  assert.equal(call("vn-choose", 1).reason, "choice-not-shown");
  assert.equal(call("vn-choose", 0, 3).reason, "scene-changed");
  const choose = call("vn-choose", 0);
  assert.equal(choose.chosen, 0);
  assert.equal(choose.state.busy, true);
  assert.equal(choose.state.lineIndex, null);
  events.node({ ...scene, sceneId: "S2" });
  assert.equal(call("vn-state").state.text, "We made it.");
  assert.equal(elements.vnNext.hidden, true);
  assert.equal(elements.vnEnding.textContent, "storyEnd");
  assert.equal(elements.vnFinish.textContent, "finish");
  assert.equal(elements.vnReplay.textContent, "replay");
  events.reset();
  assert.equal(call("vn-state").reason, "scene-changed");
});

test("stage layout: figures on the same side never overlap, at common resolutions", () => {
  for (const [W, H] of [[1920, 1080], [2560, 1440], [1920, 1200], [3440, 1440], [1280, 720]]) {
    const { ctx, VN, elements } = overlay();
    ctx.innerWidth = W;
    const boxW = Math.min(W * 0.66, 1300);
    elements.vnDlg.getBoundingClientRect = () => ({ left: (W - boxW) / 2, right: (W + boxW) / 2 });
    const mk = (who, side, slot) => {
      const img = { naturalWidth: 600, naturalHeight: 1000, getBoundingClientRect: () => ({ height: H * 0.55 }) };
      return { dataset: { who, side, slot: String(slot) }, style: {}, querySelector: () => img };
    };
    const figs = [mk("player", "left", 0), mk("partner", "right", 0), mk("partner2", "right", 1), mk("partner3", "right", 2)];
    elements.stage.querySelectorAll = () => figs;
    VN.layoutStage();
    const half = H * 0.55 * 0.6 * 0.3;
    const x = (i) => parseFloat(figs[i].style.left);
    for (let i = 1; i < 3; i++) assert.ok(x(i + 1) - x(i) >= 2 * half, `${W}x${H}: partner${i} and the next overlap`);
    assert.ok(x(0) > 0 && x(3) < W);
  }
});

test("every portrait faces the middle: art that looks left is mirrored on the left side, art that looks right on the right side", () => {
  const flipped = (art) => { const { elements } = overlay(art); return elements.stage.flipped; };
  // all art looks left (the default): the player on the left is mirrored, the others on the right are not
  assert.deepEqual(flipped({}), { player: true, partner: false });
  // an NPC whose art looks right is mirrored; a player whose art looks right is not mirrored
  assert.deepEqual(flipped({ lydia: { facing: "right" } }), { player: true, partner: true });
  assert.deepEqual(flipped({ player: { facing: "right" }, lydia: { facing: "left" } }), { player: false, partner: false });
  assert.deepEqual(flipped({ player: { facing: "right" }, lydia: { facing: "right" } }), { player: false, partner: true });
  // two NPCs (a trio): both stand on the right, each by its own facing
  const trio = (art) => { const o = overlay(art); o.VN.setCast({ actors: [{ player: true, formId: 20 }, { id: "lydia", formId: 100 }, { id: "aela", formId: 101 }] }); return o.elements.stage.flipped; };
  assert.deepEqual(trio({ lydia: { facing: "right" }, aela: { src: "/aela/default.png" } }), { player: true, partner: true, partner2: false });
  // anything that is not "right" counts as left
  assert.deepEqual(flipped({ lydia: { facing: "sideways" } }), { player: true, partner: false });
});

test("dialogue applies portrait emotions to live actors and keeps them until another line changes them", () => {
  const { VN, image, figures, back } = overlay();
  VN.setRoles({ companion: "partner", optional: null });
  VN.load([
    { who: "narrator", text: "They smile.", emotions: { player: "happy", companion: "shy", partner2: "happy", optional: "happy" } },
    { who: "player", text: "Welcome." },
    { who: "companion", text: "Hello.", emotion: "happy", emotions: { partner: "shy", player: "missing", partner2: "default" } },
    { who: "player", text: "Let's go.", emotions: { companion: "default", partner2: "happy" } },
  ]);
  assert.equal(image("player"), "/player/happy.png");
  assert.equal(image("partner"), "/lydia/shy.png");
  assert.equal(image("partner2"), "/aela/happy.png");
  assert.equal([...figures.values()].some((fig) => fig.speaking), false);
  VN.show(1);
  assert.equal(image("partner"), "/lydia/shy.png");
  assert.equal(image("partner2"), "/aela/happy.png");
  assert.equal(figures.get("player").speaking, true);
  VN.show(2);
  assert.equal(image("partner"), "/lydia/happy.png");
  assert.equal(image("player"), "/player/default.png");
  assert.equal(image("partner2"), undefined);
  back();
  assert.equal(image("partner"), "/lydia/shy.png");
  assert.equal(image("player"), "/player/happy.png");
  assert.equal(image("partner2"), "/aela/happy.png");
  VN.show(3);
  assert.equal(image("partner"), "/lydia/default.png");
  assert.equal(image("partner2"), "/aela/happy.png");
  VN.reset();
  assert.equal(image("partner2"), undefined);
});

test("a watch story picks the player's portrait by the player's own sex: the watcher is not among the scene's actors", () => {
  const { ctx, VN } = overlay();
  const asked = {};
  ctx.document.body = { classList: { toggle() {} } };
  ctx.Portraits.entry = (id, female) => { asked[id] = female; return { src: "/" + id + ".png" }; };
  VN.setCast({ watch: true, player: { name: "Hero", female: false }, actors: [{ id: "lydia", formId: 100, female: true }] });
  assert.equal(asked.player, false);   // was undefined, so any pack matched: a female portrait for a male watcher
});

test("a cast role's name shows in the speaker tab and {role} in the language in use; without one, the game's name", () => {
  const { ctx, VN, elements } = overlay();
  ctx.I18n.text = (t) => (t && typeof t === "object" ? (t.ru != null ? t.ru : t.en) : t);   // Russian in use, English the main language
  VN.setCast({ actors: [{ player: true, formId: 20, name: "Hero" }, { id: "colette", formId: 100, name: "Colette Marence" }, { id: "aela", formId: 101, name: "Aela the Huntress" }] });
  VN.setRoles({ colette: "partner", aela: "partner2" }, { colette: { name: { en: "Colette", ru: "Колетта" } }, aela: { id: "Skyrim.esm|01A696" } });
  VN.load([{ who: "colette", text: "{colette}, {aela}, {partners}." }, { who: "aela", text: "{partner}." }]);
  assert.equal(elements.vnName.textContent, "Колетта");
  assert.equal(elements.vnText.textContent, "Колетта, Aela the Huntress, Колетта, Aela the Huntress.");
  VN.show(1);
  assert.equal(elements.vnName.textContent, "Aela the Huntress");
  assert.equal(elements.vnText.textContent, "Колетта.");
  // a name with no text in any language, or no cast passed (an old caller): the game's name
  VN.setRoles({ colette: "partner" }, { colette: { name: { en: " " } } });
  VN.show(0);
  assert.equal(elements.vnName.textContent, "Colette Marence");
  VN.setRoles({ colette: "partner" });
  assert.equal(elements.vnName.textContent, "Colette Marence");
});

test("the actor tabs show a cast role's name in the language in use; the player and roles without a name keep the game's name", () => {
  const { ctx, VN } = overlay();
  ctx.I18n.text = (t) => (t && typeof t === "object" ? (t.ru != null ? t.ru : t.en) : t);
  const [hero, colette, aela] = [{ player: true, name: "Prisoner" }, { id: "colette", name: "Colette Marence" }, { id: "aela", name: "Aela the Huntress" }];
  VN.setCast({ actors: [hero, colette, aela] });
  assert.equal(VN.tabName(colette, 1), "Colette Marence");   // no script playing
  VN.setRoles({ colette: "partner", aela: "partner2" }, { colette: { name: { en: "Colette", ru: "Колетта" } } });
  assert.equal(VN.tabName(colette, 1), "Колетта");
  assert.equal(VN.tabName(aela, 2), "Aela the Huntress");
  VN.setRoles({});   // the script ended
  assert.equal(VN.tabName(colette, 1), "Colette Marence");
});

test("the actor tabs keep the story's cast names after the story's last line, until the thread ends or a scene starts", () => {
  const { ctx, actors } = overlay();
  const events = {};
  Object.assign(ctx.Bridge, { on(type, handler) { events[type] = handler; }, async call() { return {}; } });
  Object.assign(ctx.Panel, { render() {}, started() {}, end() {}, progress() {} });
  Object.assign(actors[1], { name: "Lydia" });
  ctx.OSV_SCRIPTS = { story: { title: "T", cast: { lydia: { id: "lydia", name: "Lidiya" } }, start: "a", beats: { a: { say: [{ who: "narrator", text: "x" }], end: true } } } };
  for (const file of ["director.js", "app.js"]) vm.runInNewContext(fs.readFileSync(path.join(__dirname, "../overlay/js", file), "utf8"), ctx);
  const scene = { active: true, sceneEpoch: 1, sceneId: "S1", script: "story", actors };
  events.start(scene);
  assert.equal(ctx.VN.tabName(actors[1], 1), "Lidiya");
  ctx.Director.stop();   // the story's last line was read; the thread (and the panel's end line) goes on
  assert.equal(ctx.VN.tabName(actors[1], 1), "Lidiya");
  events.start({ ...scene, script: "" });   // a non-story scene
  assert.equal(ctx.VN.tabName(actors[1], 1), "Lydia");
  events.start(scene);
  events.end({});
  assert.equal(ctx.VN.tabName(actors[1], 1), "Lydia");
});

test("Director Back restores both portrait fields across beats and scene moves", () => {
  const { ctx, actors, image, next, back } = overlay();
  vm.runInNewContext(fs.readFileSync(path.join(__dirname, "../overlay/js/director.js"), "utf8"), ctx);
  ctx.OSV_SCRIPTS = { story: { title: "Portraits", cast: { lydia: { id: "lydia" } }, start: "first", beats: {
    first: { scene: "S1", say: [
      { who: "narrator", text: "Lydia looks away.", emotions: { lydia: "shy" } },
      { who: "player", text: "I can wait.", emotion: "shy" },
    ], next: "second" },
    second: { scene: "S2", say: [{ who: "narrator", text: "They wait." }], next: "third" },
    third: { say: [{ who: "player", text: "Let's go.", emotion: "happy", emotions: { lydia: "happy" } }], end: true },
  } } };
  const state = { sceneId: "S1", script: "story", actors };
  const D = ctx.Director;
  const faces = () => [image("partner"), image("player")];
  const shy = ["/lydia/shy.png", "/player/shy.png"];

  assert.equal(D.begin(state), true);
  assert.deepEqual(faces(), ["/lydia/shy.png", "/player/default.png"]);
  next();
  assert.deepEqual(faces(), shy);
  next();
  D.onState({ ...state, sceneId: "S2" });
  assert.deepEqual(faces(), shy);
  next();
  assert.deepEqual(faces(), ["/lydia/happy.png", "/player/happy.png"]);

  back();
  assert.equal(D.beatId, "second");
  assert.deepEqual(faces(), shy);
  back();
  D.onState(state);
  assert.equal(D.beatId, "first");
  assert.deepEqual(faces(), shy);
  back();
  assert.deepEqual(faces(), ["/lydia/shy.png", "/player/default.png"]);
  next();
  assert.deepEqual(faces(), shy);
});

test("automatic selection resolves all tiers in order with the same reasons and order the page displays", () => {
  const expected = [
    [editable, "Your portraits"], [user, "Your portraits"], [ordered, "Your pack order"],
    [linked, "Story pack: Guild College"], [mod, "Mod pack"], [fallback, "Fallback"], [placeholder, "Placeholder"],
  ];
  let disabled = [];
  const result = pick(packs, settings, lydia, false, story);
  assert.deepEqual(Array.from(result.ordered, (row) => row.pack), expected.map(([pack]) => pack));
  for (const [pack, reason] of expected) {
    const actual = pick(packs, { ...settings, disabled }, lydia, false, story);
    assert.equal(actual.pack, pack);
    assert.equal(actual.reason, reason);
    disabled.push(pack.pack);
  }
  assert.equal(pick(packs, { disabled }, lydia).pack, null);
});

test("explicit choice overrides tiers, sex, and missing default for just that character", () => {
  const emotionOnly = portraits("choice", { sex: "F", images: { happy: "/happy.png" } });
  const choices = { ...settings, characters: { player: { pack: emotionOnly.pack } } };
  const list = [emotionOnly, user, placeholder];
  const result = pick(list, choices, "player", false);
  assert.equal(result.pack, emotionOnly);
  assert.equal(result.reason, "Your pick");
  assert.equal(result.ordered[0].pack, emotionOnly);
  assert.equal(pick(list, choices, lydia, true).pack, user);
  assert.equal(pick(list, { ...choices, disabled: [emotionOnly.pack] }, "player", false).pack, user);
  assert.equal(pick([user, placeholder], choices, "player", false).pack, user);
  assert.equal(pick(list, { characters: { player: { pack: placeholder.pack } } }, "player").pack, placeholder);

  choices.characters.player.hidden = true;
  const hidden = pick(list, choices, "player", false);
  assert.equal(hidden.pack, null);
  assert.equal(hidden.reason, "Hidden by you");
});

test("pack order applies only to listed mod packs and uses their list order", () => {
  const packOrder = [mod.pack, fallback.pack, ordered.pack, editable.pack, placeholder.pack];
  assert.equal(pick(packs, { packOrder }, "player", true, story).pack, editable);
  assert.equal(pick([ordered, fallback, mod], { packOrder }, "player").pack, mod);
  assert.equal(pick([ordered, fallback, placeholder], { packOrder }, "player").pack, fallback);
});

test("only the playing story's links are promoted, in manifest order", () => {
  const alt = portraits("guild-alt", { story: "Other Guild", priority: 80 });
  const aStory = { ...story, portraitPacks: ["missing", linked.pack, alt.pack] };
  assert.equal(pick([alt, mod, linked], {}, lydia, false, aStory).pack, linked);
  assert.equal(pick([mod, linked], {}, lydia, false, { portraitPacks: [] }).pack, mod);
  const outside = pick([linked, mod], {}, lydia, false);
  assert.equal(outside.pack, mod);
  assert.equal(outside.reason, "Mod pack");
});

test("mod and fallback tiers use descending numeric priority, then case-insensitive name and ID", () => {
  const high = portraits("high", { name: "Z", priority: 1.5 });
  const zero = portraits("zero", { name: "A", priority: "100", role: "unknown" });
  const first = portraits("a", { name: "SAME", priority: 2000 });
  const second = portraits("b", { name: "same", priority: 3000 });
  assert.equal(pick([zero, high], {}, lydia).pack, high);
  assert.equal(pick([second, first], {}, lydia).pack, first);
  assert.equal(pick([fallback, zero], {}, lydia).pack, zero);
  const other = portraits("other", { role: "fallback", priority: 90 });
  assert.equal(pick([fallback, other], {}, "player").pack, fallback);
});

test("known sex is checked in every automatic tier; unknown sex keeps all entries eligible", () => {
  for (const p of packs) {
    const female = { ...p, sex: "F" };
    assert.equal(pick([female], settings, lydia, false, story).pack, null, p.pack);
    assert.equal(pick([female], settings, lydia, true, story).pack, female, p.pack);
    assert.equal(pick([female], settings, lydia, undefined, story).pack, female, p.pack);
  }
  const male = { ...mod, sex: "M" };
  const female = { ...linked, sex: "F" };
  assert.equal(pick([male, female], {}, lydia, false, story).pack, male);
  assert.equal(pick([male, female], {}, lydia, true, story).pack, female);
});

test("the winning tier comes first, then the default preference within that tier", () => {
  const onlyEmotions = { ...user, images: { happy: "/happy.png" } };
  const wrongSex = { ...mod, sex: "F" };
  const list = [onlyEmotions, wrongSex, placeholder, linked];
  const result = pick(list, { disabled: [linked.pack] }, "player", false, story);
  assert.equal(result.pack, onlyEmotions);
  assert.equal(result.ordered[0].pack, onlyEmotions);
  assert.equal(pick([onlyEmotions, editable, placeholder], {}, "player").pack, editable);
  assert.equal(pick([{ ...mod, images: { happy: "/happy.png" } }, linked], {}, lydia).pack, linked);
  assert.equal(pick([{ ...user, images: {} }, fallback], {}, "player").pack, fallback);
});

test("stage uses the current story on the same cast and keeps all emotions in the winning pack", async () => {
  await load(["player", lydia]);
  const player = entry("player", false, story);
  assert.equal(player.pack, editable.pack);
  assert.equal(src(player, "happy"), editable.images.default);
  assert.equal(entry(lydia, true).pack, mod.pack);
  assert.equal(entry(lydia, true, story).pack, linked.pack);
  assert.equal(entry(lydia, true, { portraitPacks: [] }).pack, mod.pack);
  assert.equal(entry(lydia, true).pack, mod.pack);
});

test("an emotion-only winner supplies its own image or leaves the portrait absent", async () => {
  const window = {};
  const images = { happy: "/happy.png" };
  const Api = { ...api, portraits: async () => [placeholder, { ...user, images }] };
  vm.runInNewContext(picker, { window, Api });
  await window.Portraits.load(["player"]);
  const player = window.Portraits.entry("player", false);
  assert.equal(player.pack, user.pack);
  assert.equal(src(player, "happy"), images.happy);
  assert.equal(src(player, "sad"), "");
});

test("the shared mock fixture picks the regular pack before and after play, including a fresh read after load", () => {
  const read = (playingStory) => {
    const list = mock.lydiaPortraits.map((fields) => {
      const id = fields.pack;
      const { manifest, files } = mock.packs[id];
      const c = manifest.characters[lydia];
      const image = c.folder + "/default.png";
      assert.ok(files[image]);
      return portraits(id, { name: manifest.name, ...fields });
    });
    const s = { characters: {}, packOrder: [], disabled: [], playingStory };
    return pick(list, s, lydia, true, s.playingStory);
  };
  assert.equal(read(null).pack.pack, "mock-whiterun");
  assert.equal(read(mock.story).pack.pack, "mock-lydia-alt");
  assert.equal(read(null).pack.pack, "mock-whiterun");
  const fresh = read(null);
  assert.equal(fresh.pack.pack, "mock-whiterun");
  assert.equal(fresh.pack.editable, false);
  assert.equal(fresh.ordered.find((row) => row.packId === "mock-lydia-alt").pack.story, "A Walk with Lydia");
});
