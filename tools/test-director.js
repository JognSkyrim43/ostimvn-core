#!/usr/bin/env node
// The overlay's Director (view/js/director.js) with what a beat does to the actors (view/js/actions.js,
// docs/reference.md section 9d), run in a Node sandbox with a stub bridge: no browser, no game.
//   - the ops a beat sends (faces, excitement, climax, objects, moans) and their order; a line's face;
//   - Back restores excitement and flags until a noBack beat or an onClimax jump cuts the history;
//   - a climax follows the beat's onClimax, else the story's; not while a scene move is under way;
//   - a beat's sequence: Next waits while it runs, the story goes on when it ends, and Next unlocks when it never starts;
//   - a story without the new fields sends none of the new ops (old stories play the same).
// Usage: node tools/test-director.js
"use strict";
const fs = require("fs"), path = require("path"), vm = require("vm");
const ROOT = path.join(__dirname, "..");
const A = require(path.join(ROOT, "overlay/js/actions.js"));
const StandIns = require(path.join(ROOT, "overlay/js/stand-ins.js"));

let passed = 0, failed = 0;
function ok(cond, what, detail) {
  if (cond) { passed++; console.log("  ok   " + what); }
  else { failed++; console.log("  FAIL " + what + (detail ? "\n       " + String(detail) : "")); }
}

// ---------------------------------------------------------------- actions.js
{
  const actors = [{ formId: 20, player: true }, { formId: 0x1234 }];
  const slotOf = (w) => (w === "lydia" ? "partner" : w);
  const ops = A.ops({ climax: { lydia: "now", player: "hold" }, expression: "kiss", excitement: { lydia: 60 }, equip: { lydia: "strapon" }, unequip: { player: ["light"] }, mute: { lydia: true } }, actors, slotOf);
  ok(ops.map((o) => o.act).join(",") === "mute,unequip,equip,excitement,stall,expression,expression,climax", "ops run in order: mute, objects, excitement, hold, faces, climax now", JSON.stringify(ops));
  ok(ops[0].formId === 0x1234 && ops[3].value === 60 && ops[2].value === "strapon" && ops[7].formId === 0x1234, "per person: a cast role finds its actor", JSON.stringify(ops));
  ok(A.lineOps({ who: "lydia", text: "x", expression: "Moan" }, actors, slotOf)[0].value === "moan" && !A.lineOps({ who: "narrator", text: "x", expression: "moan" }, actors, slotOf).length,
    "a line's face plays on its speaker (lower case); not on a narrator line");
  ok(A.climaxTarget({ lydia: "a", everyone: "b" }, 0x1234, actors, slotOf) === "a" && A.climaxTarget({ lydia: "a", everyone: "b" }, 20, actors, slotOf) === "b" && A.climaxTarget({ lydia: "a" }, 20, actors, slotOf) === "",
    "onClimax: the person's own entry first, then everyone");
  ok(A.parse("excitement", 120).errors.length === 1 && A.parse("climax", { x: "later" }).errors.length === 1 && A.parse("mute", {}).errors.length === 1 && A.parse("equip", []).errors.length === 1,
    "bad values are errors: excitement out of range, an unknown climax word, nobody, an empty list");
  ok(A.describe("climax", { lydia: "hold" }, (w) => w[0].toUpperCase() + w.slice(1)) === "Lydia: climax held off" && A.describe("mute", true) === "everyone: muted", "describe in words");
}

// ---------------------------------------------------------------- the Director in a sandbox
function sandbox({ refusal, opening } = {}) {
  const calls = [], timers = [], flags = {}, toasts = [];
  let lines = [], stage = 0;
  let now = 1000, stopSequenceDone;
  let propFallback = "";
  const st = { active: true, sceneId: "S1", speed: 0, auto: false, transition: false, sequence: false,
    actors: [{ formId: 20, player: true, excitement: 10, climaxes: 0 }, { formId: 0x1234, excitement: 25, climaxes: 0 }], options: [] };
  const ctx = {
    console: { log() {} },
    URLSearchParams, location: { search: "" },
    Date: { now: () => now },
    setTimeout: (fn, ms) => { timers.push({ at: now + (ms || 0), fn }); return timers.length; },
    clearTimeout() {}, setInterval: () => 0, clearInterval() {},
    I18n: { text: (t) => t, uiWord: (k) => k },
    VN: { load(say) { lines = say; }, setRoles() {}, setAuto() {}, refresh() {}, portraitState: () => ({}), caughtUp: () => true },
    Panel: { settings: { offerReplay: true }, canStep: () => false, progress() {}, render() {}, toast: (msg) => toasts.push(msg) },
    Bridge: {
      call(op, args) {
        calls.push({ op, args: JSON.parse(JSON.stringify(args || {})) });
        if (op === "actors") (args.list || []).forEach((e) => { const a = st.actors.find((x) => x.formId === e.formId); if (a && e.act === "excitement") a.excitement = e.value; if (a && e.act === "climax") a.climaxes++; });
        if (op === "jump" || op === "navigate") st.sceneId = args.sceneId;
        if (op === "propFallback") return Promise.resolve({ sceneId: propFallback });
        if (op === "stopSequence") return new Promise((resolve) => { stopSequenceDone = resolve; });
        if (op === "requirements") return Promise.resolve(args.list.map((rq) => Object.entries(rq.flags || {}).every(([key, want]) =>
          want === ">=2" ? flags[key] >= 2 : (flags[key] || 0) === want)));
        if (op === "event" && args.kind === "end" && args.completed) stage++;
        if (op === "replay") {
          if (refusal) return Promise.reject(new Error(refusal));
          if (opening) st.sceneId = opening;
          return Promise.resolve({ ...st, script: args.script, replaying: true, opening });
        }
        if (op === "sets") {
          const before = {};
          for (const [k, v] of Object.entries(args.sets)) {
            before[k] = flags[k] || 0;
            flags[k] = typeof v === "string" ? before[k] + Number(v) : v;
          }
          return Promise.resolve({ before });
        }
        return Promise.resolve({});
      },
      log() {},
    },
  };
  ctx.window = ctx; ctx.self = ctx;
  vm.createContext(ctx);
  vm.runInContext(fs.readFileSync(path.join(ROOT, "overlay/js/clothes.js"), "utf8"), ctx);
  vm.runInContext(fs.readFileSync(path.join(ROOT, "overlay/js/actions.js"), "utf8"), ctx);
  vm.runInContext(fs.readFileSync(path.join(ROOT, "overlay/js/director.js"), "utf8"), ctx);
  const D = ctx.Director;
  const push = () => D.onState(JSON.parse(JSON.stringify(st)));
  const tick = (ms) => { now += ms; timers.filter((t) => t.at <= now).forEach((t) => { timers.splice(timers.indexOf(t), 1); t.fn(); }); };
  const ops = (op) => calls.filter((c) => c.op === op);
  const finishStop = () => { st.sequence = false; push(); stopSequenceDone({}); };
  return { ctx, D, st, flags, calls, toasts, setPropFallback: (scene) => { propFallback = scene; }, get stage() { return stage; }, push, tick, ops, finishStop, lines: () => lines.map((l) => l.text).join(", "), clear: () => { calls.length = 0; } };
}

const STORY = {
  title: "T", start: "a", cast: { lydia: {} }, mute: { lydia: true }, onClimax: { everyone: "after" },
  beats: {
    a: { scene: "S1", say: [{ who: "lydia", text: "Hi.", expression: "kiss" }], excitement: { lydia: 40 }, next: "b" },
    b: { say: [{ who: "player", text: "More." }], excitement: { lydia: 80, player: 50 }, climax: { player: "hold" }, onClimax: { lydia: "c" }, next: "c" },
    c: { say: [{ who: "narrator", text: "After." }], climax: { player: "allow" }, next: "seq" },
    seq: { say: [{ who: "narrator", text: "They move." }], sequence: "OCR_FM_CaressHug", next: "after" },
    after: { say: [{ who: "narrator", text: "The end." }], end: true },
  },
};

(async () => {
  {
    // Drive the real bridge timers and scene events. The game thread stalls past
    // the initial timeout while the page already knows which story to play.
    const T = sandbox(), ctx = T.ctx, triggers = [], errors = [];
    const settle = () => new Promise(setImmediate);
    let load;
    ctx.addEventListener = (type, fn) => { if (type === "load") load = fn; };
    ctx.console.error = (msg) => errors.push(String(msg));
    ctx.I18n.reset = () => {};
    ctx.Panel.end = ctx.Panel.started = ctx.VN.reset = ctx.VN.setCast = () => {};
    ctx.VN.trigger = (kind) => triggers.push(kind);
    ctx.VN.cast = {};
    ctx.Portraits = { reload() {} };
    const answer = (id, data) => ctx.osv_reply(JSON.stringify({ id, ok: true, data }));
    ctx.osv_call = (raw) => {
      const req = JSON.parse(raw);
      T.calls.push(req);
      if (req.op !== "scripts") answer(req.id, req.op === "ready" ? T.st : {});
    };
    for (const file of ["bridge.js", "app.js"]) vm.runInContext(fs.readFileSync(path.join(ROOT, "overlay/js", file), "utf8"), ctx);
    const advance = async (ms) => { T.tick(ms); await settle(); };
    load();
    await advance(150);
    T.st.script = "rain";
    ctx.Bridge.emit("start", T.st);
    await advance(5000);
    ctx.Bridge.emit("node", T.st);
    await advance(500);
    ok(!triggers.length && !T.D.active && T.ops("scripts").length === 2 && !T.ops("ready").length,
      "startup: no generic lines or false ready while retrying the timed-out story list");
    const catalog = { rain: STORY };
    answer(T.ops("scripts")[1].id, catalog);
    await settle();
    answer(T.ops("scripts")[0].id, {});
    await settle();
    ok(T.lines() === "Hi." && T.ops("event").filter((c) => c.args.kind === "start").length === 1 &&
      T.ops("ready").length === 1 && ctx.OSV_SCRIPTS.rain && !errors.length,
      "startup: the waiting story starts once and a late reply cannot erase it", errors);
    ctx.Bridge.emit("scripts");
    await settle();
    for (const ms of [5000, 500, 10000, 1500, 20000, 60000]) await advance(ms);
    ok(ctx.Bridge.scriptsFailed && ctx.OSV_SCRIPTS.rain && T.ops("scripts").length === 5 &&
      T.ops("log").filter((c) => c.args.level === "error").length === 1,
      "reload: bounded retries report failure once and preserve the working catalog");
    ctx.Bridge.emit("scripts");
    await settle();
    // Another change arrives before the first refresh replies. Never publish that stale list.
    const published = [];
    ctx.Bridge.on("scripts", (data) => { if (data) published.push(data); });
    ctx.Bridge.emit("scripts");
    answer(T.ops("scripts").at(-1).id, { stale: STORY });
    await settle();
    ok(!published.length && ctx.OSV_SCRIPTS.rain, "reload: an overlapping change supersedes the outstanding reply");
    answer(T.ops("scripts").at(-1).id, {});
    await settle();
    ok(!ctx.Bridge.scriptsFailed && !ctx.OSV_SCRIPTS.rain && T.D.active,
      "reload: a valid empty catalog clears failure without stopping the running story");
  }
  {
    const T = sandbox();
    // Delayed migration must precede a move. The new NPC order must not transfer a role's actions.
    T.st.actors.push({ formId: 42, excitement: 12, climaxes: 0 });
    T.ctx.OSV_SCRIPTS = { turns: { title: "Turns", start: "a", cast: { guide: {}, guest: {} }, beats: {
      a: { say: [{ text: "Ready?" }], next: "b" },
      b: { positions: ["guest", "guide", "player"], scene: "S2", mute: { guide: true }, say: [{ text: "Go." }], end: true },
    } } };
    let finish;
    const call = T.ctx.Bridge.call;
    T.ctx.Bridge.call = (op, args) => {
      const reply = call(op, args);
      return op === "positions" ? new Promise((resolve) => { finish = resolve; }) : reply;
    };
    T.D.begin(T.st, { name: "turns" });
    T.D.forward();
    ok(T.D.busy() && !T.ops("jump").length && T.ops("positions")[0].args.ids.join() === "42,4660,20", "wait for the requested actor order before navigating");
    T.st.actors.reverse(); T.push();
    finish({ ok: true });
    await new Promise(setImmediate);
    T.push();
    ok(T.st.sceneId === "S2" && T.lines() === "Go." && T.ops("actors")[0].args.list[0].formId === 0x1234, "the guide keeps their action after the NPCs trade slots");
    T.D.back();
    ok(T.ops("positions")[1]?.args.ids.join() === "20,4660,42", "Back restores the opening order even without positions on that beat");
    finish({ ok: false });
    await new Promise(setImmediate);
    ok(!T.D.busy() && T.lines() === "Ready?" && T.st.sceneId === "S2", "a refused swap keeps the live scene and shows the destination lines");
  }
  {
    const T = sandbox();
    const bench = "OStimBench2PBothSittingFF", standing = "OStim2PStandingCloseFF";
    const story = { title: "Props", start: "opening", beats: {
      opening: { scene: "LeitoLesbianDildo2-1", scenePropMissing: "SLAL_AnimationsByLeito.esp",
        fallback: [bench, standing], say: [{ text: "The opening line." }], end: true },
    } };
    T.ctx.OSV_SCRIPTS = { props: story };
    T.setPropFallback(standing);
    T.D.begin(T.st, { name: "props" });
    ok(T.ops("propFallback")[0]?.args.beat === "opening" && T.ops("jump").length === 0,
      "prop fallback asks the running thread before starting a move");
    await Promise.resolve();
    T.push();
    ok(T.ops("jump").length === 1 && T.ops("jump")[0].args.sceneId === standing && T.lines() === "The opening line.",
      "prop fallback moves to the eligible standing scene and then shows the line");
    const withoutFallback = sandbox();
    withoutFallback.st.sceneId = story.beats.opening.scene;
    const beat = { scene: story.beats.opening.scene, say: story.beats.opening.say, end: true };
    withoutFallback.ctx.OSV_SCRIPTS = { props: { ...story, beats: { opening: beat } } };
    withoutFallback.D.begin(withoutFallback.st, { name: "props" });
    ok(withoutFallback.ops("propFallback").length === 0 && withoutFallback.ops("jump").length === 0 &&
      withoutFallback.lines() === "The opening line.", "an opening without a fallback keeps the scene OStim started");
  }
  {
    const T = sandbox();
    const s = { title: "Evening walk", start: "a", beats: {
      a: { scene: "OARE_Missing", fallback: ["S-missing", "S1", "S2"], next: "b", say: [{ text: "First line." }] },
      b: { scene: "custom_missing", fallback: "S-missing", next: "c", say: [{ text: "Still here." }] },
      c: { scene: "OARE_AlsoMissing", say: [{ text: "Last line." }], end: true },
    } };
    const pack = { requires: [{ name: "Custom Pack", detect: { scene: ["custom_"] } }] };
    StandIns.resolve(s, pack, (id) => ["S1", "S2", "OARE_Installed"].includes(id));
    ok(s.beats.a.scene === "S1" && s.beats.a.sceneMissing === "OARE_Missing", "the first installed fallback wins, even in a partial pack install");
    ok(!s.beats.b.scene && !s.beats.c.scene, "a missing or uninstalled fallback leaves the beat without a scene move");
    T.ctx.OSV_SCRIPTS = { t: s };
    T.D.begin(JSON.parse(JSON.stringify(T.st)), { name: "t" });
    ok(T.lines() === "First line.", "the substituted scene keeps the original dialogue");
    T.D.forward(); T.push();
    ok(T.lines() === "Still here." && T.st.sceneId === "S1" && !T.ops("jump").length && !T.ops("navigate").length,
      "the next beat keeps the scene and reads its original dialogue");
    T.D.forward();
    ok(T.D.beatId === "c" && T.lines() === "Last line.", "the story advances through both missing beats");
    ok(T.toasts.length === 1 && /Custom Pack, Open Animations RE/.test(T.toasts[0]) && /keeps the current scene/.test(T.toasts[0]),
      "the story shows one toast naming both missing sources", T.toasts);
    const unknown = StandIns.missing({ beats: { a: { scene: "UncataloguedScene" } } }, {}, () => false);
    ok(unknown[0].source === "scene UncataloguedScene", "an unknown pack reports the actual scene ID");
  }
  {
    const T = sandbox();
    T.ctx.OSV_SCRIPTS = { t: JSON.parse(JSON.stringify(STORY)) };
    T.D.begin(JSON.parse(JSON.stringify(T.st)), { name: "t" });
    await null;
    const first = T.ops("actors");
    ok(first.length === 2 && first[0].args.list[0].act === "mute" && first[0].args.list[0].formId === 0x1234, "the story's mute applies when it starts (Lydia)", JSON.stringify(first));
    ok(first[1].args.list[0].act === "excitement" && first[1].args.list[0].value === 40, "the start beat sets Lydia's excitement to 40", JSON.stringify(first));
    T.D.lineShown(STORY.beats.a.say[0]);
    ok(T.ops("actors").length === 3 && T.ops("actors")[2].args.list[0].value === "kiss", "a line's expression plays on Lydia when it shows");
    T.push();
    T.st.actors[1].excitement = 55; T.push();   // it rose while she read
    T.clear();
    T.D.forward();   // -> b
    ok(T.D.beatId === "b" && T.ops("actors")[0].args.list.map((o) => o.act + ":" + (o.value == null ? "" : o.value)).join(",") === "excitement:80,excitement:50,stall:",
      "b: excitement 80 / 50 and the player's climax held", JSON.stringify(T.ops("actors")));
    T.push();
    T.clear();
    T.D.back();      // -> a: excitement back to what it was on entering a (Lydia 40, the player 10)
    const back = T.ops("actors")[0];
    ok(T.D.beatId === "a" && back && back.args.list.some((o) => o.formId === 0x1234 && o.value === 40) && back.args.list.some((o) => o.formId === 20 && o.value === 10),
      "Back restores each actor's excitement as it was when the earlier beat was entered", JSON.stringify(T.ops("actors")));
    T.push();
    T.D.forward();   // -> b again
    T.push();
    T.clear();
    T.st.actors[1].climaxes = 1; T.push();   // Lydia climaxes: b's onClimax -> c
    ok(T.D.beatId === "c" && !T.D.canBack() && !T.D.path.length, "Lydia's climax on b goes to b's onClimax (c) and cuts history", T.D.beatId + " " + T.D.path);
    T.D.back();
    ok(T.D.beatId === "c" && !T.ops("event").some((c) => c.args.kind === "back") && !T.ops("actors").some((c) => c.args.why === "back"), "Back cannot undo the climax jump");
    T.push();
    T.D.forward(); T.st.sequence = true; T.push();
    T.st.sequence = false; T.push();   // c -> seq -> after, without another climax
    T.D.back(); T.D.back(); T.D.back();
    ok(T.D.beatId === "c" && !T.D.canBack(), "later steps can return to the climax destination");
    T.D.goTo("b");
    T.st.actors[0].climaxes = 1; T.push();   // b's onClimax names only Lydia; the story's everyone -> after
    ok(T.D.beatId === "after" && !T.D.canBack(), "a climax b's onClimax doesn't name follows the story's onClimax and cuts history", T.D.beatId);
  }
  {
    const T = sandbox();
    T.ctx.OSV_SCRIPTS = { t: { start: "a", beats: {
      a: { next: "b" }, b: { next: "c" }, c: { noBack: true, next: "d" }, d: { end: true },
    } } };
    T.D.begin(JSON.parse(JSON.stringify(T.st)), { name: "t" });
    T.D.forward(); T.D.forward(); T.D.forward(); T.D.back(); T.D.back();
    ok(T.D.beatId === "c" && !T.D.canBack() && !T.D.path.length, "a noBack beat reached by next cuts the earlier history");
  }
  {
    const T = sandbox();
    const say = [{ who: "player", text: "One." }, { who: "player", text: "Two." }];
    T.ctx.OSV_SCRIPTS = { t: { start: "a", beats: {
      a: { scene: "S1", next: "b", sets: { result: 1 } },
      b: { noBack: false, choices: [{ next: "fail", sets: { result: "+2" } }] },
      fail: { noBack: true, scene: "S2", say, sets: { result: "+4" }, excitement: 70, next: "after" },
      after: { scene: "S3", sets: { result: "+8" }, excitement: 20, end: true },
    } } };
    T.D.begin(JSON.parse(JSON.stringify(T.st)), { name: "t" });
    T.D.forward();
    ok(T.D.canBack(), "noBack false preserves history");
    T.D.choose(0);
    ok(T.D.moving && T.D.path.join(",") === "a,b", "history is cut once the noBack beat shows");
    T.push();
    await null;
    ok(T.D.beatId === "fail" && !T.D.canBack() && !T.D.path.length && T.flags.result === 7, "a noBack beat cuts all earlier history and keeps the choice and beat flags");
    T.D.forward(); T.push();
    await null;
    T.D.back(); T.push();
    ok(T.D.beatId === "fail" && !T.D.canBack() && T.st.sceneId === "S2" && T.flags.result === 7 && T.st.actors.every((a) => a.excitement === 70),
      "Back from a later beat restores scene, flags and excitement at the noBack beat");
    T.clear(); T.D.back();
    ok(!T.calls.length && T.flags.result === 7, "trying to cross the history boundary takes no action");
  }
  {
    const T = sandbox();
    T.ctx.OSV_SCRIPTS = { t: JSON.parse(JSON.stringify(STORY)) };
    T.D.begin(JSON.parse(JSON.stringify(T.st)), { name: "t" });
    T.D.goTo("c");
    T.push();
    T.D.forward();   // -> seq
    await null;
    ok(T.D.beatId === "seq" && T.ops("sequence").length === 1 && T.ops("sequence")[0].args.id === "OCR_FM_CaressHug", "a sequence beat asks OStim to play it");
    ok(!T.D.canForward() && !T.D.canBack(), "Next and Back wait while the sequence runs");
    T.st.sequence = true; T.push(); T.tick(1000); T.push();
    ok(T.D.beatId === "seq", "still on the beat while it runs");
    T.st.sequence = false; T.push();
    ok(T.D.beatId === "after", "when the sequence ends the story goes on by itself", T.D.beatId);
  }
  {
    const T = sandbox(), { D } = T;
    T.ctx.OSV_SCRIPTS = { t: { start: "end", sets: { finished: "+1" }, beats: {
      end: { end: true, sequence: "goodbye", say: [{ text: "Goodbye." }] },
    } } };
    D.begin(T.st, { name: "t" });
    T.st.sequence = true;
    T.push();
    ok(!D.canForward(), "a terminal sequence keeps Finish and Replay disabled while playing");
    T.st.sequence = false;
    T.push();
    await new Promise(setImmediate);
    ok(D.ending() && D.canForward() && D.canReplay() && T.stage === 0 && !T.ops("stop").length,
      "a terminal sequence ends on the final line and waits for the player's decision");
    T.st.finaleReading = true;
    T.push();
    ok(!D.canReplay() && D.canForward(), "a watch finale with a finished thread keeps Finish and hides Replay");
    D.forward();
    await new Promise(setImmediate);
    ok(T.stage === 1 && T.ops("stop").length === 1, "Finish completes and closes the terminal sequence once");
  }
  for (const [ended, scene] of [[false, undefined], [false, "S1"], [false, "S2"], [true, undefined]]) {
    const T = sandbox();
    const s = JSON.parse(JSON.stringify(STORY));
    s.beats.seq.onClimax = { lydia: "fail" };
    s.beats.fail = { noBack: true, scene, sets: { result: 1 }, next: "after" };
    T.ctx.OSV_SCRIPTS = { t: s };
    T.D.begin(JSON.parse(JSON.stringify(T.st)), { name: "t" });
    T.D.forward(); T.D.forward(); T.D.forward();
    T.st.sequence = true; T.push();
    T.st.sequence = !ended; T.st.actors[1].climaxes++; T.push();
    if (!ended) {
      ok(T.ops("stopSequence").length === 1 && T.D.beatId === "seq" && T.D.busy() && !T.ops("jump").length && !T.D.canForward() && !T.D.canBack(),
        `climax waits for OStim to stop the sequence before going to ${scene || "a beat without a scene"}`);
      T.finishStop();
      await null;
      if (scene === "S2") {
        ok(T.ops("jump").length === 1 && T.D.moving, "the scene jump is sent only after the sequence stop is acknowledged");
        T.push();
      }
    } else {
      ok(!T.ops("stopSequence").length, "a sequence that already ended needs no stop call");
    }
    ok(T.D.beatId === "fail" && !T.D.canBack() && T.flags.result === 1, ended
      ? "onClimax takes priority when the same update reports the sequence ending"
      : "onClimax enters a noBack beat after stopping the sequence");
    T.st.sequence = false; T.push();
    ok(T.D.beatId === "fail" && T.D.canForward(), "the abandoned sequence cannot advance the climax destination");
    T.D.forward(); T.D.back();
    ok(T.D.beatId === "fail" && !T.D.canBack(), "Back from later beats reaches the noBack climax target");
  }
  {
    const T = sandbox();
    T.ctx.OSV_SCRIPTS = { t: JSON.parse(JSON.stringify(STORY)) };
    T.D.begin(JSON.parse(JSON.stringify(T.st)), { name: "t" });
    T.D.goTo("c");
    T.push();
    T.D.forward();   // -> seq; it never starts
    T.tick(6000);
    ok(T.D.beatId === "seq" && T.D.canForward(), "a sequence that never starts unlocks Next after 5 s");
  }
  {
    // an old story: none of the new ops; Back sends no excitement
    const T = sandbox();
    T.ctx.OSV_SCRIPTS = { old: { title: "Old", start: "a", beats: { a: { scene: "S1", say: [{ who: "player", text: "x" }], next: "b" }, b: { say: [{ who: "player", text: "y" }], end: true } } } };
    T.D.begin(JSON.parse(JSON.stringify(T.st)), { name: "old" });
    T.push(); T.D.forward(); T.push(); T.D.back();
    T.st.actors[1].climaxes = 3; T.push();
    ok(!T.ops("actors").length && !T.ops("sequence").length && T.D.beatId === "a", "an old story sends no new ops and a climax changes nothing", JSON.stringify(T.calls.map((c) => c.op)));
  }
  {
    // a climax while the scene moves to a beat: handled on arrival
    const T = sandbox();
    const s = JSON.parse(JSON.stringify(STORY));
    s.beats.b.scene = "S2";
    T.ctx.OSV_SCRIPTS = { t: s };
    T.D.begin(JSON.parse(JSON.stringify(T.st)), { name: "t" });
    T.push();
    T.D.forward();   // -> b, moving to S2
    const moving = T.D.moving;
    T.st.sceneId = "S1"; T.st.actors[1].climaxes = 1; T.push();   // the climax arrives before the move does
    ok(moving && T.D.beatId === "b" && T.D.moving, "a climax while moving waits");
    T.st.sceneId = "S2"; T.push();
    ok(T.D.beatId === "c", "... and on arrival goes to onClimax's beat", T.D.beatId);
  }
  for (const climax of ["now", "allow"]) {
    const T = sandbox();
    T.st.sceneEpoch = 42;
    T.st.script = "t-version";
    T.ctx.OSV_SCRIPTS = { "t-version": { versionOf: "t", start: "release", sets: { result: 1 }, onClimax: { player: "after" }, beats: {
      release: { climax: { player: climax }, next: "after" },
      after: { say: [{ text: "After." }], end: true },
    } } };
    T.D.begin(T.st);
    const start = T.ops("event").find((c) => c.args.kind === "start");
    const firstBeat = T.ops("event").find((c) => c.args.kind === "beat");
    ok(start?.args.sceneEpoch === 42 && T.calls.indexOf(start) < T.calls.indexOf(T.ops("actors")[0]),
      `story lifetime starts before climax "${climax}" reaches the DLL`);
    ok(start?.args.script === "t-version" && firstBeat?.args.script === "t-version" && T.calls.indexOf(start) < T.calls.indexOf(firstBeat),
      "the playing version is sent to the DLL before its first beat");
    if (climax === "allow") T.st.actors[0].climaxes++;
    T.push();
    T.tick(5000);
    ok(T.D.active && T.D.beatId === "after" && !T.ops("stop").length && !T.flags.result,
      `climax "${climax}" reaches the afterglow before ending`);
    T.D.forward();
    ok(T.ops("event").filter((c) => c.args.kind === "start").length === 1,
      "subsequent beats do not send another start");
    await new Promise(setImmediate);
    const end = T.ops("event").find((c) => c.args.kind === "end");
    ok(end?.args.completed === true && end.args.sceneEpoch === 42 && T.flags.result === 1 &&
      T.calls.indexOf(T.ops("sets")[0]) < T.calls.indexOf(end) && T.calls.indexOf(end) < T.calls.indexOf(T.ops("stop")[0]),
      `climax "${climax}" still applies the ending flags, reports completion and stops the scene in order`);
  }
  {
    const T = sandbox();
    T.st.sceneEpoch = 42;
    T.ctx.OSV_SCRIPTS = { t: STORY };
    T.D.begin(T.st, { name: "t" });
    T.st.sceneEpoch = 43;
    T.push();
    T.D.stop();
    const end = T.ops("event").find((c) => c.args.kind === "end");
    ok(end?.args.sceneEpoch === 42 && end.args.completed === false, "an interrupted story ends its original thread's lifetime");
  }
  {
    // a story that fails (here: its first beat's jump is refused) ends with failed: true, so the DLL ends the thread it started
    const T = sandbox();
    T.st.sceneEpoch = 42;
    const bad = { title: "Bad", start: "a", beats: { a: { scene: "OStimTable2PStandingLeaningMF", say: [{ who: "narrator", text: "x" }], end: true } } };
    T.ctx.OSV_SCRIPTS = { t: bad };
    T.ctx.Bridge.call = ((orig) => (op, args) => op === "jump" ? Promise.reject(new Error("is for a table, the running scene has no furniture")) : orig(op, args))(T.ctx.Bridge.call);
    T.D.begin(T.st, { name: "t" });
    await new Promise(setImmediate); await new Promise(setImmediate);
    const end = T.ops("event").find((c) => c.args.kind === "end");
    ok(!T.D.active && end?.args.completed === false && end.args.failed === true,
      "a failed story's end event says failed: true (the DLL then ends the thread OStim VN started)", JSON.stringify(T.ops("event")));
  }
  {
    const T = sandbox();
    T.st.sceneEpoch = 42;
    T.ctx.OSV_SCRIPTS = { t: STORY };
    T.D.begin(T.st, { name: "t" });
    T.D.stop();
    const end = T.ops("event").find((c) => c.args.kind === "end");
    ok(end?.args.failed === false, "an ordinary interrupted story is not a failure");
  }
  {
    const T = sandbox(), settle = () => new Promise(setImmediate);
    const memory = { flags: { visits: ">=2" } };
    T.ctx.OSV_SCRIPTS = { t: { title: "Memory", start: "a", beats: {
      a: { sets: { visits: 2 }, say: [
        { text: "First meeting", requires: { flags: { visits: 0 } } },
        { text: "Welcome back", requires: memory },
      ], choices: [
        { text: "Introduce yourself", next: "fallback", requires: { flags: { visits: 0 } } },
        { text: "Ask about last time", next: "b", sets: { visits: "-1" }, requires: memory },
      ] },
      b: { say: [{ text: "Tell me", requires: memory }], next: [{ beat: "remember", requires: memory }, { beat: "fallback" }] },
      remember: { say: [], end: true },
      fallback: { say: [], end: true },
    } } };
    T.D.begin(T.st, { name: "t" });
    await settle();
    ok(T.lines() === "Welcome back" && T.D.choices()[0].text === "Ask about last time" && T.D.choices().length === 1,
      "beat sets are visible to both line and choice requirements");
    T.D.choose(0);
    await settle();
    ok(T.lines() === "" && T.D.canForward() && T.flags.visits === 1 && T.ops("event").some((c) => c.args.kind === "choice" && c.args.choice === 1),
      "choice sets are immediate and a hidden earlier choice does not renumber OSV_Choice");
    T.D.forward();
    await settle();
    ok(T.D.beatId === "fallback", "conditional next takes the fallback when the condition fails");
    T.D.back();
    await settle();
    T.D.back();
    await settle();
    ok(T.D.beatId === "a" && T.flags.visits === 2 && T.lines() === "Welcome back", "Back restores flags before reevaluating the earlier beat");
    T.D.choose(0);
    await settle();
    T.flags.visits = 2;
    T.D.forward();
    await settle();
    ok(T.D.beatId === "remember", "conditional next evaluates live flags and takes the first passing route");
  }
  // ---- watch stories (docs/api.md section 12): the thread holds only NPCs; leave / join / interrupt are ops, not stop
  {
    const settle = () => new Promise(setImmediate);
    const watchStory = () => ({ title: "W", watch: true, start: "s", beats: {
      s: { scene: "S1", say: [{ who: "narrator", text: "Behind the door." }, { who: "player", text: "Hm." }], choices: [{ text: "Stay", next: "e" }, { text: "Go", next: "l" }, { text: "Step in", next: "j" }] },
      e: { say: [{ who: "narrator", text: "Done." }], end: true },
      l: { say: [{ who: "player", text: "Not mine." }], end: true, leave: true },
      j: { say: [{ who: "narrator", text: "In." }], end: true, then: { story: "next", join: true } },
    } });
    const play = async (route, T = sandbox()) => {
      T.ctx.OSV_SCRIPTS = { w: watchStory() };
      T.st.watch = true;
      T.D.begin(JSON.parse(JSON.stringify(T.st)), { name: "w" });
      await settle();
      T.D.choose(route);
      await settle();
      T.clear();
      T.D.forward();
      await settle();
      return T;
    };
    let T = await play(0);
    ok(T.ops("stop").length === 1 && !T.ops("leave").length && !T.ops("join").length, "watch: a plain end beat stops the scene (interrupt / caught)");
    T = await play(1);
    ok(T.ops("leave").length === 1 && !T.ops("stop").length && T.ops("leave")[0].args.beat === "l", "watch: an end beat with leave sends leave, not stop", JSON.stringify(T.calls));
    T = await play(2);
    ok(T.ops("join").length === 1 && !T.ops("stop").length && !T.ops("chain").length && T.ops("join")[0].args.script === "w", "watch: then.join sends join, not chain", JSON.stringify(T.calls));
    {
      const reason = "You can't join. OStim's positions don't fit the next story.";
      const cases = [{ ok: false, error: reason }, { ok: true, data: {} }];
      for (const reply of cases) {
        const wire = sandbox();
        let joining;
        // Only the Magelight transport is stubbed. The page registers the request and decodes the native reply.
        wire.ctx.addEventListener = () => {};
        wire.ctx.osv_call = (raw) => {
          const request = JSON.parse(raw);
          wire.calls.push(request);
          if (request.op === "join") joining = request.id;
          else wire.ctx.osv_reply(JSON.stringify({ id: request.id, ok: true, data: {} }));
        };
        vm.runInContext(fs.readFileSync(path.join(ROOT, "overlay/js/bridge.js"), "utf8"), wire.ctx);
        await play(2, wire);
        ok(joining != null && !wire.ops("leave").length, "watch: waits for the native join reply");
        wire.ctx.osv_reply(JSON.stringify({ id: joining, ...reply }));
        await settle();
        const refusal = wire.ops("log").find((c) => c.args.msg.includes(reason));
        const leave = wire.ops("leave")[0];
        if (reply.ok) {
          ok(!refusal && !leave, "watch: a successful native join reply leaves the migration in progress");
        } else {
          ok(refusal && leave && wire.calls.indexOf(refusal) < wire.calls.indexOf(leave) && !wire.ops("stop").length,
            "watch: a refusal through osv_reply reports the reason and releases the watch", wire.calls);
        }
      }
    }
    // swap places (then.swap): swap_check runs before the story completes; a refusal keeps the beat, its choices and Back
    for (const refuse of [true, false]) {
      const W = sandbox();
      const w = watchStory();
      w.beats.j.then = { story: "next", swap: "lydia" };
      W.ctx.OSV_SCRIPTS = { w };
      W.st.watch = true;
      const call = W.ctx.Bridge.call;
      W.ctx.Bridge.call = (op, args) => {
        if (op === "swap_check" && refuse) { W.calls.push({ op, args }); return Promise.reject(new Error("Lydia is too far away.")); }
        return call(op, args);
      };
      W.D.begin(JSON.parse(JSON.stringify(W.st)), { name: "w" });
      await settle();
      W.D.choose(2);
      await settle();
      W.clear();
      W.D.forward();
      await settle(); await settle();
      const names = W.calls.map((c) => c.op);
      if (refuse) {
        ok(W.D.active && W.D.beatId === "j" && !W.D.moving && W.D.canForward() && W.D.canBack() &&
          !W.ops("event").some((c) => c.args.kind === "end") && !names.includes("swap") && !names.includes("join") && !names.includes("stop"),
          "swap: a refused swap_check keeps the end beat, Back and Next, and completes nothing", JSON.stringify(W.calls));
      } else {
        const end = names.indexOf("event"), swap = names.indexOf("swap");
        ok(names[0] === "swap_check" && W.ops("event").some((c) => c.args.kind === "end" && c.args.completed) &&
          swap > end && !W.D.active && !names.includes("join") && !names.includes("chain") && !names.includes("stop"),
          "swap: a passed check completes the story, then sends swap (not join, chain or stop)", JSON.stringify(W.calls));
      }
    }
    {
      const W = sandbox();
      W.ctx.OSV_SCRIPTS = { w: watchStory() };
      W.st.watch = true;
      W.D.begin(JSON.parse(JSON.stringify(W.st)), { name: "w" });
      await settle();
      W.D.choose(0);
      await settle();
      ok(W.ops("event").some((c) => c.args.kind === "endbeat" && c.args.beat === "e"), "watch: showing an end beat tells the DLL (endbeat)");
      ok(W.D.completeFromThread() === true, "watch: the thread ending on the end beat completes the story");
    }
    {
      const W = sandbox();
      const w = watchStory();
      w.beats.e.climax = "now";
      W.ctx.OSV_SCRIPTS = { w };
      W.st.watch = true;
      W.D.begin({ ...W.st }, { name: "w" });
      await settle();
      W.D.choose(0);
      await settle();
      ok(W.ops("actors").some((call) => call.args.list.some((op) => op.act === "climax")) && !W.ops("stop").length,
        "watch: a scripted climax plays when the finale appears");
      W.st.finaleReading = true;
      W.push();
      W.tick(30000);
      ok(W.D.active && W.lines() === "Done." && W.D.canForward() && !W.D.canBack(),
        "watch: the text stays readable after the fallback thread ends and only forward remains");
      W.D.forward();
      await settle();   // the end event follows the story's flag writes
      ok(!W.D.active && W.ops("stop").length === 1 &&
        W.ops("event").some((call) => call.args.kind === "end" && call.args.completed),
        "watch: advancing after the fallback closes the completed finale");
    }
    {
      // a climax before the end beat, then an afterglow: on OStim 7.5.2a the guard keeps the NPC thread running
      const afterglow = () => ({ title: "W", watch: true, start: "s", beats: {
        s: { scene: "S1", climax: "now", say: [{ who: "narrator", text: "Peak." }], next: "a" },
        a: { scene: "S2", say: [{ who: "narrator", text: "Afterglow." }], choices: [{ text: "Stay", next: "e" }] },
        e: { say: [{ who: "narrator", text: "Done." }], end: true },
      } });
      const W = sandbox();
      W.ctx.OSV_SCRIPTS = { w: afterglow() };
      W.st.watch = true;
      W.D.begin({ ...W.st }, { name: "w" });
      await settle();
      W.push();
      W.D.forward();
      W.push();
      await settle();
      ok(W.ops("actors").some((call) => call.args.list.some((op) => op.act === "climax")) && W.D.beatId === "a" &&
        W.lines() === "Afterglow." && W.D.choices().length === 1 && !W.ops("stop").length,
        "watch: a scripted climax before the end beat goes on to the afterglow beat");
      W.D.choose(0);
      await settle();
      W.D.forward();
      await settle();
      ok(W.ops("event").some((call) => call.args.kind === "end" && call.args.completed), "watch: the afterglow story completes on its end beat");

      // another OStim build ends the thread after the climax: the beat stays readable and Next ends the story, not completed
      const X = sandbox();
      X.ctx.OSV_SCRIPTS = { w: afterglow() };
      X.st.watch = true;
      X.D.begin({ ...X.st }, { name: "w" });
      await settle();
      X.D.forward();   // moving to S2 when the thread ends
      X.st.finaleReading = true;
      X.push();
      X.clear();
      ok(X.D.beatId === "a" && X.lines() === "Afterglow." && !X.D.choices().length && X.D.canForward() && !X.D.canBack(),
        "watch: an NPC thread ended before the end beat leaves the beat readable without choices");
      X.D.forward();
      await settle();
      ok(!X.D.active && X.ops("stop").length === 1 && !X.ops("navigate").length && !X.ops("jump").length &&
        X.ops("event").some((call) => call.args.kind === "end" && call.args.completed === false),
        "watch: Next after an early NPC thread end closes the story, not completed");
    }
    {
      const W = sandbox();
      const w = watchStory();
      w.sets = { completedWatch: 1 };
      const handlers = {};
      W.ctx.Bridge.on = (name, handler) => { handlers[name] = handler; };
      W.ctx.Panel.end = () => {};
      W.ctx.addEventListener = () => {};
      vm.runInContext(fs.readFileSync(path.join(ROOT, "overlay/js/app.js"), "utf8"), W.ctx);
      W.ctx.OSV_SCRIPTS = { w };
      W.st.watch = true;
      W.D.begin({ ...W.st }, { name: "w" });
      await settle();
      W.D.choose(0);
      await settle();
      handlers.end({ completed: false });
      ok(!W.D.active && !W.flags.completedWatch &&
        W.ops("event").some((call) => call.args.kind === "end" && call.args.completed === false),
        "watch: a lost-sight end does not apply completion flags even from the final beat");

      W.ctx.Panel.started = W.ctx.VN.reset = W.ctx.VN.setCast = () => {};
      for (const [route, line] of [[0, "Done."], [1, "Not mine."]]) {
        const triggers = [];
        W.ctx.VN.trigger = (kind) => triggers.push(kind);
        handlers.start({ ...W.st, script: "w" });
        await settle();
        W.D.choose(route);
        await settle();
        const lastLine = W.lines();
        W.D.forward();
        await settle();
        handlers.end({ completed: true });
        ok(lastLine === line && !triggers.includes("end"),
          "watch: the author's final line has no generic follow-up after " + (route ? "leave" : "stop"));
      }
    }
    {
      // the same story without watch on the state: an ordinary story stops, whatever its beat says
      const N = sandbox();
      const st = watchStory(); delete st.watch;
      N.ctx.OSV_SCRIPTS = { w: st };
      N.D.begin(JSON.parse(JSON.stringify(N.st)), { name: "w" });
      await settle();
      N.D.choose(1);
      await settle();
      N.clear();
      N.D.forward();
      await settle();
      ok(N.ops("stop").length === 1 && !N.ops("leave").length, "a story without watch ignores leave (old stories play the same)");
    }
  }
  {
    const T = sandbox({ opening: "S1" }), { D } = T;
    T.st.sceneEpoch = 17;
    T.ctx.OSV_SCRIPTS = { t: { start: "start", sets: { finished: "+1" }, beats: {
      start: { scene: "S1", sets: { visits: "+1" }, choices: [
        { text: "Original choice", next: "end", sets: { picked: "+1" }, requires: { flags: { finished: 0 } } },
        { text: "Replay choice", next: "end", sets: { picked: "+10" }, requires: { flags: { finished: 1 } } },
      ] },
      end: { scene: "S2", end: true, then: { story: "next-story" }, sets: { endings: "+1" } },
    } } };
    D.begin(T.st, { name: "t" });
    await new Promise(setImmediate);
    ok(!D.ending() && D.choices()[0]?.text === "Original choice", "the original choice sees the original flag");
    D.choose(0);
    T.push();
    ok(D.ending() && D.continues() && D.canReplay(), "a chained ending offers Continue and Replay");
    T.ctx.Panel.settings.offerReplay = false;
    ok(!D.canReplay() && D.canForward(), "turning off the replay offer keeps Continue available");
    T.ctx.Panel.settings.offerReplay = true;
    D.script.setup = { seat: { who: "farkas" } };
    ok(!D.canReplay() && D.canForward(), "a swap's target story (the leaver seated) hides Replay: its cast can't come back");
    delete D.script.setup;
    await D.replay();
    await new Promise(setImmediate);
    ok(D.beatId === "start" && D.choices()[0]?.text === "Replay choice" && T.ops("replay")[0]?.args.sceneEpoch === 17,
      "replay returns to the opening beat and checks the original ending's live flags");
    ok(T.st.sceneId === "S1" && T.ops("jump").length === 1, "the confirmed in-thread opening needs no second jump from the Director");
    const events = T.ops("event").length, sets = T.ops("sets").length;
    D.choose(0);
    T.push();
    ok(D.ending() && !D.continues() && !D.canReplay(), "a replay's chained ending offers only Finish");
    D.forward();
    // the DLL decides what a replay's events and sets do (dll/src/ReplayRules.h: OSV_Replay* only, fx flags only);
    // the page sends them as on a first play, ends the replay once as completed and never applies the story's end sets
    const replayEvents = T.ops("event").slice(events), replaySets = T.ops("sets").slice(sets);
    const ends = replayEvents.filter((c) => c.args.kind === "end");
    ok(replayEvents.some((c) => c.args.kind === "beat" && c.args.beat === "end") && ends.length === 1 && ends[0].args.completed === true &&
      !replaySets.some((c) => "finished" in c.args.sets) && T.ops("stop").length === 1 && T.ops("chain").length === 0,
      "a replay sends its beats and one completed end to the DLL, applies no story-end sets and closes without chaining",
      JSON.stringify(replayEvents));
  }
  {
    // the thread keeps the ending's clothes and excitement; a replay puts the people back before the opening beat
    for (const undress of [undefined, true, false]) {
      const T = sandbox({ opening: "S1" }), { D } = T;
      T.ctx.OSV_SCRIPTS = { t: { start: "start", setup: undress === undefined ? {} : { undress }, beats: {
        start: { scene: "S1", excitement: { player: 10 }, say: [{ text: "Opening." }], next: "end" },
        end: { scene: "S2", undress: "all", say: [{ text: "End." }], end: true } } } };
      D.begin(T.st, { name: "t" });
      await new Promise(setImmediate);
      D.forward();
      T.push();
      T.clear();
      await D.replay();
      await new Promise(setImmediate);
      const order = T.calls.map((c) => c.op === "clothes" ? "clothes:" + (c.args.list[0].dress ? "dress" : "undress") : c.op === "actors" ? "actors:" + c.args.list.map((e) => e.act + "=" + e.value).join(",") : c.op).filter((x) => /^(clothes|actors)/.test(x));
      const want = undress === false ? [] : [undress === true ? "clothes:undress" : "clothes:dress"];
      ok(order.slice(0, want.length + 1).join("|") === want.concat("actors:excitement=0,expression=none,excitement=0,expression=none").join("|") && D.beatId === "start" && T.lines() === "Opening.",
        "replay with setup.undress " + undress + " resets clothes, excitement and faces first, then shows the opening", order.join(" | "));
      ok(order.slice(want.length + 1).some((x) => x === "actors:excitement=10") , "the opening beat's own excitement comes after the reset", order.join(" | "));
    }
  }
  {
    const T = sandbox({ refusal: "placement" }), { D } = T;
    T.ctx.OSV_SCRIPTS = { t: { start: "end", sets: { finished: "+1" }, beats: { end: { end: true } } } };
    D.begin(T.st, { name: "t" });
    await D.replay();
    await D.replay();
    ok(T.toasts.every((s) => s === "replayRefusedPlace") && T.toasts.length === 2 &&
      D.ending() && T.flags.finished === 1 && T.stage === 1 && T.ops("stop").length === 0,
      "a placement refusal leaves Finish available and repeated attempts apply the original ending once");
    D.forward();
    await new Promise(setImmediate);
    ok(T.stage === 1 && T.ops("stop").length === 1, "Finish closes the story after refusal without repeating completion");
  }
  // ---- a seated watch (docs/api.md section 12, "Seat and focus"): the seat scene and the focus carry forward, a seat
  // that binds late gets them, Back restores them, and the player's sex picks the scene
  {
    const settle = () => new Promise(setImmediate);
    const T = sandbox(), { D, st } = T;
    const call = T.ctx.Bridge.call;
    T.ctx.Bridge.call = (op, args) => {
      if (op === "seat" && args.scene) st.seat.scene = args.scene;
      if (op === "focus") st.seat.focus = args.to;
      return call(op, args);
    };
    st.watch = true;
    st.seat = { bound: false, sex: "F", focus: "main", scene: "" };
    T.ctx.OSV_SCRIPTS = { w: { title: "W", watch: true, start: "s", beats: {
      s: { scene: "S1", seat: { scene: { M: "ChairM", F: "ChairF" } }, focus: "seat", say: [{ who: "narrator", text: "Sit." }], next: "a" },
      a: { say: [{ who: "narrator", text: "Still." }], next: "b" },
      b: { focus: "main", seat: { climax: "now" }, say: [{ who: "narrator", text: "Look." }], end: true, leave: true },
    } } };
    D.begin(JSON.parse(JSON.stringify(st)), { name: "w" });
    await settle();
    ok(!T.ops("seat").length && !T.ops("focus").length, "seat: nothing is sent before the seat binds", JSON.stringify(T.calls));
    st.seat.bound = true; T.push(); await settle();
    ok(T.ops("seat").length === 1 && T.ops("seat")[0].args.scene === "ChairF" && T.ops("focus").length === 1 && T.ops("focus")[0].args.to === "seat",
      "seat: a late bind gets the carried scene (the female one) and focus", JSON.stringify(T.calls));
    T.push(); await settle(); T.clear();
    D.forward(); await settle(); T.push(); await settle();
    ok(!T.ops("seat").length && !T.ops("focus").length, "seat: a beat without seat fields sends nothing (they carry forward)", JSON.stringify(T.calls));
    D.forward(); await settle(); T.push(); await settle();
    ok(T.ops("focus").length === 1 && T.ops("focus")[0].args.to === "main" && T.ops("seat").length === 1 && T.ops("seat")[0].args.climax === "now" && !T.ops("seat")[0].args.scene,
      "seat: a beat's focus and once-only climax go out, the carried scene is not resent", JSON.stringify(T.calls));
    T.clear();
    D.back(); await settle();
    ok(T.ops("focus").length === 1 && T.ops("focus")[0].args.to === "seat" && !T.ops("seat").length, "seat: Back restores the focus the earlier beat carried", JSON.stringify(T.calls));
  }
  {
    // A beat whose own scene is a clip OStim plays once (an insert): its line, OSV_Beat and clothes come with the clip's
    // start, not after it (08 insert-frost played clothed). An undressing clip keeps the clothes for its end.
    const T = sandbox(), D = T.D, settle = () => new Promise(setImmediate);
    T.ctx.OSV_SCRIPTS = { ins: { title: "I", start: "a", beats: {
      a: { scene: "S1", say: [{ text: "Ready." }], next: "b" },
      b: { scene: "InsertClip", undress: "all", say: [{ text: "You insert." }], next: "c" },
      c: { scene: "OStim2PUndressF", undress: { player: "all" }, say: [{ text: "Robe off." }], end: true },
    } } };
    D.begin(JSON.parse(JSON.stringify(T.st)), { name: "ins" });
    await settle(); T.clear();
    D.forward(); T.st.transition = true; T.push(); await settle();
    ok(T.lines() === "You insert." && T.ops("event").some((c) => c.args.kind === "beat" && c.args.beat === "b") && T.ops("clothes").length === 1,
      "clip: the line, OSV_Beat and the undress come at the clip's start", JSON.stringify(T.calls));
    ok(!D.canForward() && !D.canBack(), "clip: Next and Back wait for the clip's end");
    T.st.sceneId = "Idle"; T.st.transition = false; T.push(); await settle();
    ok(D.canForward() && T.ops("clothes").length === 1, "clip: its end unlocks Next; the clothes are not sent twice");
    T.clear();
    D.forward(); T.st.transition = true; T.push(); await settle();
    ok(T.lines() === "Robe off." && !T.ops("clothes").length, "undressing clip: the line shows at its start, the clothes wait", JSON.stringify(T.calls));
    T.st.sceneId = "Idle2"; T.st.transition = false; T.push(); await settle();
    ok(T.ops("clothes").length === 1, "undressing clip: the clothes come off at its end", JSON.stringify(T.calls));
  }
  {
    // The framing check's page kind: an undressing clip is a transition (never takes the camera), even on a beat with
    // sets and choices
    const T = sandbox(), D = T.D, settle = () => new Promise(setImmediate);
    T.ctx.OSV_SCRIPTS = { fr: { title: "F", start: "a", beats: {
      a: { scene: "S1", say: [{ text: "Ready." }], next: "b" },
      b: { scene: "OARE_StandingUndressingFemaleTop", sets: { x: 1 }, say: [{ text: "Top." }], choices: [{ text: "Go.", next: "c" }] },
      c: { say: [{ text: "End." }], end: true },
    } } };
    D.begin(JSON.parse(JSON.stringify(T.st)), { name: "fr" });
    await settle(); T.clear();
    D.forward(); await settle(); T.st.transition = true; T.push(); await settle();
    ok(T.ops("frame").map((c) => c.args.why).join() === "transition", "frame: an undressing clip is a transition, not a choice or effect page", JSON.stringify(T.ops("frame")));
  }
  {
    // Back to an undressing beat: the actors stay as undressed as they are, so its clip doesn't play again
    const T = sandbox(), D = T.D, settle = () => new Promise(setImmediate);
    T.ctx.OSV_SCRIPTS = { bk: { title: "B", start: "a", beats: {
      a: { scene: "OARE_StandingUndressingFemaleTop", say: [{ text: "Unfasten." }], next: "b" },
      b: { scene: "S2", undress: "all", say: [{ text: "Answer." }], end: true },
    } } };
    T.st.sceneId = "OARE_StandingUndressingFemaleTop"; T.st.transition = true;
    D.begin(JSON.parse(JSON.stringify(T.st)), { name: "bk" });
    await settle(); T.push();
    T.st.sceneId = "Idle"; T.st.transition = false; T.push(); await settle();
    D.forward(); await settle(); T.push(); await settle(); T.clear();
    D.back(); await settle(); T.push(); await settle();
    const moves = T.calls.filter((c) => c.op === "jump" || c.op === "navigate").map((c) => c.args.sceneId);
    ok(T.lines() === "Unfasten." && moves.join() === "Idle" && !T.ops("clothes").length,
      "back: an undressing beat returns to where its clip led, without replaying it", JSON.stringify(T.calls));
  }
  console.log(`${passed} passed, ${failed} failed`);
  process.exit(failed ? 1 : 0);
})().catch((e) => { console.log("FAIL " + (e && e.stack)); process.exit(1); });
