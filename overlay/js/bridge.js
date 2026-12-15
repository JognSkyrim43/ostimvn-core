/* Page <-> OStimVN.dll.
   In game (Magelight): JS -> DLL  window.osv_call(jsonString)        {id, op, args}   (one string argument)
                        DLL -> JS  osv_reply(jsonString)              {id, ok, data | error}
                                   osv_event(jsonString)              {type, data}   start | node | state | end | reset (a game loads) | cursor | portraits | scripts (reload them)
                                                                  | settings (the overlay's settings changed in the MCM)
   Scripts (story packs, docs/schema.md) come from the DLL (op "scripts", read from Data/OStimVN/scripts/<pack>/) and
   are in window.OSV_SCRIPTS before "bridgeReady"; in a browser they come from the Studio's server (/api/scripts).
   osv_call is bound by the DLL (RegisterJSListenerEx) and may appear a moment after the scripts run: calls wait for it.
   In a plain browser (no Magelight) a small mock plays a fake scene, so the page can be worked on without the game.
   In the studio's Play mode (index.html?studio=1 in an iframe, ostimvn-studio's web/js/play/host.js) the parent page is the
   DLL: calls go out as postMessage { osv: "call", id, op, args }; { osv: "reply", id, ok, data | error },
   { osv: "event", type, data } and { osv: "lang", lang } (the dialogue language) come back. */
(function () {
  "use strict";
  const pending = new Map();
  const handlers = {};
  let nextId = 1;
  const inGame = () => !!(window.magelight || window.__MAGELIGHT__ || typeof window.osv_call === "function");
  const studio = (() => { try { return window.parent !== window && new URLSearchParams(location.search).get("studio") === "1"; } catch (e) { return false; } })();

  function emit(type, data) { (handlers[type] || []).forEach((fn) => { try { fn(data); } catch (e) { console.error(e); } }); }

  function reply(m) {
    const p = pending.get(m.id); if (!p) return;
    pending.delete(m.id); clearTimeout(p.t);
    m.ok ? p.resolve(m.data) : p.reject(new Error(m.error || "failed"));
  }
  window.osv_reply = function (text) {
    let m; try { m = JSON.parse(text); } catch (e) { return; }
    reply(m);
  };
  window.osv_event = function (text) {
    let m; try { m = JSON.parse(text); } catch (e) { return; }
    emit(m.type, m.data);
  };

  function waitBound(ms) {
    return new Promise((resolve, reject) => {
      const t0 = Date.now();
      (function poll() {
        if (typeof window.osv_call === "function") return resolve();
        if (Date.now() - t0 > ms) return reject(new Error("osv_call is not bound"));
        setTimeout(poll, 50);
      })();
    });
  }

  async function call(op, args, timeout = 5000) {
    if (Bridge.mock) return Bridge.mock.call(op, args || {});
    if (!studio) await waitBound(10000);
    return new Promise((resolve, reject) => {
      const id = nextId++;
      const t = setTimeout(() => { pending.delete(id); reject(new Error(op + ": no answer")); }, timeout);
      pending.set(id, { resolve, reject, t });
      if (studio) window.parent.postMessage({ osv: "call", id, op, args: args || {} }, location.origin);
      else window.osv_call(JSON.stringify({ id, op, args: args || {} }));
    });
  }

  // ---------------------------------------------------------------- the studio (the parent page answers as the DLL)
  if (studio) {
    window.addEventListener("message", (e) => {
      if (e.source !== window.parent || e.origin !== location.origin) return;
      const m = e.data;
      if (!m || typeof m !== "object") return;
      if (m.osv === "reply") reply(m);
      else if (m.osv === "event") emit(m.type, m.data);
      else if (m.osv === "lang") {
        if (window.I18n && I18n.force) I18n.force(m.lang);
        if (window.VN) VN.refresh();
        if (window.Panel && Panel.st) Panel.render(Panel.st);
      }
    });
  }

  const Bridge = window.Bridge = {
    call,
    on(type, fn) { (handlers[type] = handlers[type] || []).push(fn); },
    emit,
    log(msg, level) { if (!Bridge.mock) call("log", { msg: String(msg), level: level || "info" }).catch(() => {}); },
    mock: null,
    inGame,
    studio,
  };

  // ---------------------------------------------------------------- browser mock (no game)
  let mockFlags = null;
  let replayFlags = {};   // a replay's own story flags (dll/src/ReplayRules.h FlagOverlay): read first, dropped at its end
  function makeMock() {
    let sequenceTimer = 0, completed = "";
    const ids = ["mock_a", "mock_b", "mock_c", "mock_d", "mock_e"];
    // index.html?test=osvdev-basic plays that dev test against the mock: it starts in the test's start scene, and a
    // navigation to a step's `go` lands in the step's `until`
    const q = new URLSearchParams(location.search);
    // index.html?test=<script> plays a script as a dev test; ?script=<script> starts in its first scene, so the
    // Director plays it; ?scenario=<name> (dev/scenarios.js) is a frozen UI state (or a script, see scenarios.js)
    const scenario = (window.OSV_SCENARIOS || {})[q.get("scenario") || ""];
    const testName = q.get("test") || "";
    const scriptName = testName || q.get("script") || (scenario && scenario.script) || "";
    if (scenario && scenario.story) window.OSV_SCRIPTS[scriptName] = scenario.story;
    const testDef = (window.OSV_SCRIPTS || {})[scriptName];
    // a navigation to a script step's `go` lands in its `until`, as OStim's transitions do
    const landing = {};
    // (scripts move by jump in the mock: it has no OStim graph, so no option ever lands in a beat's scene)
    // ?partner=<character id>&partnerName=<name>: preview another character (its portraits come from the mock server)
    const partnerId = q.get("partner") || "Skyrim.esm|0A2C8E";
    const partnerName = q.get("partnerName") || (testDef ? "Lydia" : "Partner");
    const st = {
      test: testName && testDef ? testName : "",
      replaying: !!scenario?.replaying,
      script: !testName && testDef ? scriptName : "",   // the DLL binds a script to the thread (docs/api.md)
      // ?offers=<id>,<id>: scripts the Play button offers (the DLL lists the `trigger: manual` scripts whose requires pass)
      offers: (q.get("offers") || "").split(",").filter((id) => (window.OSV_SCRIPTS || {})[id])
        .map((id) => ({ id, title: window.OSV_SCRIPTS[id].title || id })),
      active: true, cursor: true, ostim: true, canAuto: true, thread: 0, sceneId: (testDef && testDef.beats[testDef.start].scene) || "mock_a", name: (testDef && testDef.beats[testDef.start].scene) || "Mock scene A",
      speed: 0, maxSpeed: 3, auto: false, transition: false, sequence: false, locked: false,
      player: { name: "Player", race: "Nord" },
      actors: [{ formId: 20, id: "player", name: "Player", female: false, excitement: 10, climaxes: 0, player: true },
               { formId: 99, id: partnerId, name: partnerName, female: true, excitement: 25, climaxes: 0, player: false }],
      options: [],
    };
    // a script for one actor (a one-slot pairing: a solo story) plays with the player alone
    const pairing = testDef && testDef.pairing;
    if (pairing != null && (typeof pairing === "string" || Array.isArray(pairing)) && pairing.length === 1) st.actors = st.actors.slice(0, 1);
    if (scenario && !scenario.script) {
      st.actors = window.OSV_SCENARIO_ACTORS.map((a) => ({ ...a }));
      if (q.get("partner") || q.get("partnerName")) Object.assign(st.actors[1], { id: partnerId, name: partnerName });
      Object.assign(st, JSON.parse(JSON.stringify(scenario.state || {})));
    }
    function opts() {
      st.options = ids.filter((x) => x !== st.sceneId).slice(0, 4).map((x, i) => ({ sceneId: x, dest: x, label: "Mock option " + x.slice(-1).toUpperCase(), transition: i === 3 }));
    }
    if (!scenario || !scenario.state || !scenario.state.options) opts();
    if (testDef) st.options = [];   // a script moves by its own steps
    const push = (type) => emit(type, JSON.parse(JSON.stringify(st)));
    // a scenario with `menu`: the story menu of a quest start opens (js/menu.js)
    if (scenario && scenario.menu) setTimeout(() => emit("menu", JSON.parse(JSON.stringify(scenario.menu))), 300);
    if (!scenario || scenario.script) setInterval(() => { st.actors.forEach((a) => { a.excitement = Math.min(100, a.excitement + 1 + st.speed); if (a.excitement >= 100) { a.excitement = 0; a.climaxes++; } }); push("state"); }, 1000);
    const review = new Map();
    return {
      call(op, a) {
        switch (op) {
          case "ready": case "state":
            // the camera selector (Pov.cpp): the cinematic view and each actor's eyes, in a player scene
            if (!st.watch) { st.views = [{ id: "cinematic", name: "Cinematic" }].concat((st.actors || []).map((x) => ({ id: String(x.formId), name: x.name, player: !!x.player }))); st.view = st.view || "cinematic"; }
            return Promise.resolve(JSON.parse(JSON.stringify(st)));
          case "view":
            if (st.watch || !(st.views || []).some((v) => v.id === a.to)) return Promise.reject(new Error("that actor isn't in the scene"));
            st.view = a.to; console.log("mock view", a.to);
            return Promise.resolve({ view: a.to });
          case "scripts": return Promise.resolve(window.OSV_SCRIPTS || {});
          case "play": st.script = a.script || ""; st.offers = []; setTimeout(() => push("state"), 50); return Promise.resolve({});
          case "chain": {   // the DLL's chain step, roughly: the next story (its id as is) plays in the same scene
            const sc = (window.OSV_SCRIPTS || {})[a.script], t = sc && sc.beats && sc.beats[a.beat] && sc.beats[a.beat].then;
            st.script = ""; push("state");
            const next = t && ((window.OSV_SCRIPTS || {})[t.story] ? t.story : (window.OSV_SCRIPTS || {})[t.fallback] ? t.fallback : "");
            setTimeout(() => { if (next) st.script = next; else st.active = false; push(next ? "state" : "end"); }, 600);
            return Promise.resolve({});
          }
          case "replay": {
            if (!st.active || st.replaying || completed !== a.script || a.script !== st.script) return Promise.reject(new Error("unavailable"));
            const story = window.OSV_SCRIPTS[st.script];
            st.replaying = true;
            replayFlags = {};
            st.opening = story.beats[story.start].scene || "";
            if (st.opening && st.opening !== st.sceneId) {
              st.sceneId = st.name = st.opening;
              st.speed = 0;
              st.transition = false;
            }
            return Promise.resolve(JSON.parse(JSON.stringify(st)));
          }
          case "event":
            if (a.kind === "end" && a.completed) completed = a.script;
            if (a.kind === "end" && st.replaying) replayFlags = {};
            console.log("mock " + op, a); return Promise.resolve({});
          case "menu": console.log("mock " + op, a); return Promise.resolve({});
          case "requirements":
            // The overlay harness has flags and a fixed noon hour. Use Studio Play to simulate other game state.
            return Promise.resolve(a.list.map((rq) => {
              if (rq.hour && !(rq.hour[0] <= rq.hour[1] ? 12 >= rq.hour[0] && 12 < rq.hour[1] : 12 >= rq.hour[0] || 12 < rq.hour[1])) return false;
              return Object.entries(rq.flags || {}).every(([key, value]) => {
                const [, op, raw] = /^(>=|<=|==|!=|>|<)?(-?\d+)$/.exec(String(value).replace(/\s/g, "")) || [];
                const old = (st.replaying && key in replayFlags ? replayFlags[key] : mockFlags && mockFlags[key]) | 0, n = Number(raw);
                return op === ">=" ? old >= n : op === "<=" ? old <= n : op === ">" ? old > n : op === "<" ? old < n : op === "!=" ? old !== n : old === n;
              });
            }));
          case "sets": {   // the DLL returns each flag's value before the change (the Director's Back restores them)
            mockFlags = mockFlags || {};
            const before = {};
            // a replay applies effect arguments (flags with an "fx" part) to the saved flags and every other flag to its
            // own, which its conditions read first (dll/src/ReplayRules.h)
            const fx = (k) => k.split(".").some((p) => p.toLowerCase() === "fx");
            Object.entries(a.sets || {}).forEach(([k, v]) => {
              const to = st.replaying && !fx(k) ? replayFlags : mockFlags;
              const old = (to === replayFlags && !(k in replayFlags) ? mockFlags[k] : to[k]) | 0;
              if (!(k in before)) before[k] = old;
              to[k] = typeof v === "string" && /^[+-]/.test(v) ? old + parseInt(v, 10) : parseInt(v, 10) | 0;
            });
            console.log("mock sets", a.sets, "flags", JSON.stringify(mockFlags));
            return Promise.resolve({ before });
          }
          case "navigate":
            st.sceneId = a.sceneId; st.name = testDef ? a.sceneId : "Mock scene " + a.sceneId.slice(-1).toUpperCase(); st.speed = 0;
            if (!testDef) opts();
            st.transition = !!(landing[a.sceneId] && landing[a.sceneId] !== a.sceneId);
            setTimeout(() => push("node"), 200);
            if (st.transition) setTimeout(() => { st.sceneId = st.name = landing[a.sceneId]; st.transition = false; push("node"); }, 900);
            return Promise.resolve({});
          case "open-characters": window.open(Api.base() + "/characters.html", "_blank"); return Promise.resolve({});
          case "jump": st.sceneId = st.name = a.sceneId; st.speed = 0; st.transition = false; setTimeout(() => push("node"), 150); return Promise.resolve({});
          case "positions": return Promise.resolve({ ok: true });
          case "speed": st.speed = Math.max(0, Math.min(st.maxSpeed, a.value | 0)); setTimeout(() => push("state"), 50); return Promise.resolve({});
          case "auto": st.auto = !!a.on; setTimeout(() => push("state"), 50); return Promise.resolve({});
          case "actors":   // faces, excitement, climax, objects, moans (js/actions.js): excitement and climaxes change, the rest logs
            (a.list || []).forEach((e) => {
              const x = st.actors.find((y) => y.formId === e.formId);
              if (!x) return;
              if (e.act === "excitement") x.excitement = Math.max(0, Math.min(100, +e.value || 0));
              if (e.act === "climax") { x.climaxes++; x.excitement = 0; }
              console.log("mock actors", x.name, e.act, e.value == null ? "" : e.value);
            });
            setTimeout(() => push("state"), 50);
            return Promise.resolve({});
          case "sequence":   // a beat's sequence: runs for a few seconds
            clearTimeout(sequenceTimer);
            st.sequence = true; setTimeout(() => push("state"), 50);
            sequenceTimer = setTimeout(() => { st.sequence = false; push("state"); }, 3000);
            return Promise.resolve({});
          case "stopSequence":
            clearTimeout(sequenceTimer);
            st.sequence = false; setTimeout(() => push("state"), 50);
            return Promise.resolve({});
          case "stop": st.active = false; setTimeout(() => push("end"), 200); return Promise.resolve({});
          case "review-list": return Promise.resolve(Array.from(review.values()).filter((n) => n.version === a.version && n.status === "open"));
          case "review-visit": case "review-draft": return Promise.resolve({});
          case "review-save": {
            const note = {
              ...(review.get(a.id) || a.target), id: a.id, revision: a.revision, version: a.version, beat: a.beat,
              status: a.remove ? "deleted" : "open", kind: a.kind, text: a.text,
            };
            review.set(a.id, note);
            return Promise.resolve(note);
          }
          case "settings": {   // the DLL keeps them (Settings.cpp); the mock keeps them in the page's storage
            let s = {};
            try { s = JSON.parse(localStorage.getItem("osv.settings") || "{}"); } catch (e) { /* no storage */ }
            Object.assign(s, a.set || {});
            try { if (a.set) localStorage.setItem("osv.settings", JSON.stringify(s)); } catch (e) { /* no storage */ }
            return Promise.resolve({ portraits: true, psize: 55, size: "m", textBg: true, offerReplay: true, lang: "auto", labels: null, starts: 0, ...s, cursorKey: 56, cursorKeyName: "Left Alt" });
          }
          case "cursor": st.cursor = !!a.on; setTimeout(() => emit("cursor", { on: st.cursor }), 50); return Promise.resolve({ on: st.cursor });
          default: return Promise.resolve({});
        }
      },
    };
  }

  /** Browser mock of a missing animation pack. A scenario can name missing scene prefixes. */
  function mockStandIns(all) {
    const q = new URLSearchParams(location.search);
    const sc = (window.OSV_SCENARIOS || {})[q.get("scenario")];
    if (q.get("missing") !== "1" && !(sc && sc.standIns)) return all;
    for (const s of Object.values(all)) {
      const missing = Array.isArray(sc?.standIns) ? (id) => sc.standIns.some((p) => id.startsWith(p))
        : (id) => Object.values(s.beats || {}).some((b) => b.scene === id && b.fallback != null);
      OsvStandIns.resolve(s, null, (id) => !missing(id));
    }
    return all;
  }

  /** pairing versions (docs/versions.md): a script with `versionOf` takes its main script's fields it doesn't set.
      The DLL hands the page scripts with this done already; the preview server serves the raw files. */
  const INHERITED = ["title", "trigger", "priority", "cast", "requires", "setup", "sets"];
  function inherit(all) {
    for (const s of Object.values(all || {})) {
      const main = s && s.versionOf && all[s.versionOf];
      if (main && !main.versionOf) INHERITED.forEach((k) => { if (!(k in s) && k in main) s[k] = main[k]; });
    }
    return all;
  }

  /** Preview scripts from the Studio host or its server (none from a file:// page). */
  async function previewScripts() {
    try {
      if (studio) return (await call("scripts")) || {};
      const scenario = (window.OSV_SCENARIOS || {})[new URLSearchParams(location.search).get("scenario")];
      if (scenario?.scripts) return scenario.scripts;
      const r = await fetch("/api/scripts");
      return r.ok ? mockStandIns(inherit(await r.json())) : {};
    } catch (e) { console.warn("scripts:", e.message); return {}; }
  }

  // decide once the page has loaded: Magelight injects its page core before our scripts, the listener may come later
  function loadScript(src) {
    return new Promise((resolve) => { const s = document.createElement("script"); s.src = src; s.onload = s.onerror = resolve; document.head.appendChild(s); });
  }
  // Magelight posts calls to the game thread. During startup it can take longer than the
  // normal five seconds to service the queue. Only retry this read, never scene actions.
  async function gameScripts() {
    const delays = [0, 500, 1500];
    for (const [i, delay] of delays.entries()) {
      if (delay) await new Promise((resolve) => setTimeout(resolve, delay));
      try {
        const scripts = await call("scripts", {}, 5000 * (2 ** i));
        if (!scripts || typeof scripts !== "object" || Array.isArray(scripts)) throw new Error("invalid script list");
        Bridge.log("scripts: loaded " + Object.keys(scripts).length + " scripts on attempt " + (i + 1));
        return scripts;
      } catch (e) {
        if (i === delays.length - 1) {
          const msg = "Story list failed after " + delays.length + " attempts (" + e.message + "). Use Reload stories in the MCM.";
          console.error(msg);
          Bridge.log(msg, "error");
          return null;
        }
      }
    }
  }

  // A pairing check or MCM reload can arrive during startup. Read again before publishing
  // so a reply from before the change cannot overwrite the new list.
  let loading, reload;
  async function refreshScripts() {
    let scripts;
    do {
      reload = false;
      scripts = inGame() && !studio ? await gameScripts() : await previewScripts();
    } while (reload);
    loading = null;
    Bridge.scriptsFailed = !scripts;
    if (!scripts) {
      emit("scriptsFailed");   // keep the previous catalog, if any
      return;
    }
    window.OSV_SCRIPTS = scripts;
    if (window.I18n) I18n.reset();
    emit("scripts", scripts);
  }

  Bridge.on("scripts", (d) => {
    if (d !== undefined || !(inGame() || studio)) return;   // our own emit carries the scripts
    if (loading) reload = true;
    else loading = refreshScripts();
  });

  window.addEventListener("load", () => {
    setTimeout(async () => {
      const name = new URLSearchParams(location.search).get("scenario");
      if (!inGame() && !studio && name) await loadScript("dev/scenarios.js");
      if (!loading) loading = refreshScripts();
      await loading;
      if (studio) document.documentElement.classList.add("studio");
      else if (!inGame()) { Bridge.mock = makeMock(); document.documentElement.classList.add("mock"); }
      emit("bridgeReady", { mock: !!Bridge.mock });
      if (Bridge.mock && name && window.OSV_SCENARIOS) {
        // after app.js has taken the first state
        setTimeout(() => {
          window.OSV_APPLY_SCENARIO(window.OSV_SCENARIOS[name]);
          document.documentElement.classList.add("scenario-ready");
        }, 100);
      }
    }, 150);
  });
})();
