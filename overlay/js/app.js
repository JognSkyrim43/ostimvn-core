/* Wiring: DLL events -> the panel, the Director, the dialogue triggers and the dev tests.
   The DLL binds a script to the thread (state.script; docs/api.md) and the Director plays it, also when the
   binding comes after the start (a mod's OStimVN.Start, or the player's Play). A thread the DLL started as a dev test
   (state.test) plays its script with timed reading. Without a script,
   trigger lines (data/lines.js) answer OStim's state, whoever changed it (the Director, OStim's keys,
   Prism, OStim's auto mode): start, node (the scene changed), faster / slower, auto (OStim auto mode turned on),
   climax (an actor's count went up), end. A playing script brings its own lines, so the triggers stay quiet. */
(function () {
  "use strict";
  let climaxes = {}, last = null;
  // OSVTest's page side (js/test.js) loads only when a thread is a dev test: state.test, set by OSVTest / OSVCall in a
  // dev install ([Dev] Commands = 1) or by ?test= in the browser mock. The player file leaves the file out.
  let testLoad = null, starts = 0;
  function loadTest() {
    if (!testLoad) testLoad = new Promise((done) => {
      const s = document.createElement("script");
      s.src = "js/test.js";
      s.onload = () => done(!!window.Test);
      s.onerror = () => { testLoad = null; done(false); };
      document.head.appendChild(s);
    });
    return testLoad;
  }

  // A bound story can arrive while the bridge is retrying. Keep the panel usable,
  // but never substitute generic dialogue or repeatedly start an unknown script.
  function missingStory(st) {
    const id = st?.test || st?.script;
    return id && !window.OSV_SCRIPTS?.[id];
  }

  function onState(st, kind) {
    if (!st) return;
    if (st.web) Api.setBase(st.web);   // the DLL's local web server (portraits, the Characters page)
    Director.onState(st);
    // a script bound after the start (OStimVN.Start, Play): play it now
    if (kind !== "start" && st.active && !st.test && st.script && !missingStory(st) && !Director.active && st.script !== Director.lastScript) Director.begin(st);
    if (window.VN) VN.setCast(st);
    Panel.render(st);
    const quiet = Director.active || missingStory(st) || kind === "start";
    if (!quiet && last && st.active) {
      if (kind === "node" || st.sceneId !== last.sceneId) VN.trigger("node");
      else if ((st.speed | 0) !== (last.speed | 0)) VN.trigger((st.speed | 0) > (last.speed | 0) ? "faster" : "slower");
      if (st.auto && !last.auto) VN.trigger("auto");
    }
    // a climax count going up queues a beat (each actor counted once per step)
    (st.actors || []).forEach((a) => {
      const was = climaxes[a.formId] | 0;
      if ((a.climaxes | 0) > was && !quiet) VN.trigger("climax");
      climaxes[a.formId] = a.climaxes | 0;
    });
    last = st;
    VN.refresh();
  }


  function begin(st) {
    window.ReviewNotes?.sceneStarted();
    climaxes = {}; last = null; Director.lastScript = "";
    Director.stop();
    VN.setRoles({});   // a new scene never inherits the last story's cast names
    VN.reset();
    Panel.end();
    Panel.started();
    onState(st, "start");
    starts++;
    if (!missingStory(st)) play(st);
    window.ReviewNotes?.refresh();
  }

  function play(st) {
    const start = starts;
    if (st.test && window.Test) Test.run(st.test);
    else if (st.test) loadTest().then((ok) => {
      if (start !== starts) return;   // the scene ended or another one started meanwhile
      if (ok) Test.run(st.test);
      else if (!Director.begin(st)) VN.trigger("start");   // no test.js (the player file)
    });
    else if (!Director.begin(st)) VN.trigger("start");
  }

  // swap places: the DLL covers the handoff with a black screen; a lost "off" can't leave the screen black
  let curtainT = 0;
  function curtain(on) {
    const el = window.document?.getElementById("curtain");
    if (!el) return;
    el.hidden = !on;
    clearTimeout(curtainT);
    if (on) curtainT = setTimeout(() => { el.hidden = true; }, 20000);
  }
  Bridge.on("curtain", (d) => curtain(!!(d && d.on)));

  Bridge.on("start", begin);
  Bridge.on("node", (st) => onState(st, "node"));
  Bridge.on("state", (st) => onState(st, "state"));
  Bridge.on("end", (d) => {
    // Next stops the Director before the watch thread reports its end or the watcher leaves.
    const scripted = Director.active || last?.watch || missingStory(last);
    last = null; starts++;
    if (window.Test && Test.running) Test.cancel("the scene ended");
    if (Director.active && Director.st && Director.st.watch && (!d || d.completed !== false)) Director.completeFromThread();
    Director.stop();
    if (!scripted) VN.trigger("end");
    VN.setRoles({});   // the thread is over: the tabs fall back to the game's names
    Panel.end();
    curtain(false);
  });
  // a game is loading: drop the story without telling the quests (the DLL hides the view)
  Bridge.on("reset", () => {
    last = null; starts++;
    if (window.Test && Test.running) Test.cancel("a game is loading");
    Director.stop(true);
    VN.setRoles({});
    Panel.end();
    curtain(false);
  });
  // the Characters page's Save (POST /api/apply): reload the portraits now
  Bridge.on("portraits", () => {
    Bridge.log("portraits: reloading for " + ["player"].concat(VN.cast.ids || []).join(", "));
    Portraits.reload(["player"].concat(VN.cast.ids || []));
  });
  Bridge.on("scripts", (scripts) => {
    if (!scripts || !last?.active) return;
    const id = last.test || last.script;
    if (id && scripts[id] && !Director.active && id !== Director.lastScript) play(last);
    Portraits.reload(["player"].concat(VN.cast.ids || []));
  });
  Bridge.on("cursor", (d) => {
    const note = document.getElementById("pNote");
    if (d && !d.on) { const k = Panel.settings && Panel.settings.cursorKeyName; note.textContent = "The mouse turns the camera now." + (k ? " " + k + " brings the cursor back." : ""); note.hidden = false; setTimeout(() => { note.hidden = true; }, 3000); }
  });

  // headless test hooks (console `OSVCall next` / `OSVCall choose <i>`): Next on the last line, or a choice, as the
  // player's click would. Each step goes to OStimVN.log ("page: debug: ...") so a test can assert on it.
  let debugT = 0;
  Bridge.on("debug", (d) => {
    const say = (msg, level) => Bridge.log("debug: " + msg, level);
    const op = d && d.op;
    const where = () => (Director.active ? Director.name + " at '" + Director.beatId + "'" : "no script");
    if (op !== "next" && op !== "choose") return say("unknown op '" + op + "'", "error");
    if (Director.active && Director.busy()) return say(op + ": ignored, the scene is moving (" + where() + ")");
    const from = Director.beatId;
    if (op === "next") {
      if (!Director.canForward()) {
        const n = Director.choices().length;
        return say("next: ignored (" + where() + (n ? ", " + n + " choices: use choose <i>" : "") + ")");
      }
      Director.forward();
    } else {
      const i = d.index | 0, list = Director.choices();
      if (!list[i]) return say("choose " + i + ": ignored (" + where() + ", " + list.length + " choices)");
      Director.choose(i);
    }
    if (!Director.active) return say(op + ": " + (from ? "the script ended at '" + from + "'" : "no script plays (next: the panel's step, if any)"));
    const to = Director.beatId, n = () => (Director.choices().length ? " (" + Director.choices().length + " choices)" : "");
    say(op + ": " + Director.name + " '" + from + "' -> '" + to + "'" + (Director.busy() ? ", moving" : n()));
    // a beat in another scene: report when OStim's scene matches and the beat shows
    clearInterval(debugT);
    if (!Director.busy()) return;
    const t0 = Date.now();
    debugT = setInterval(() => {
      if (!Director.active) { clearInterval(debugT); return say(op + ": the script stopped"); }
      if (Director.busy() && Date.now() - t0 < 20000) return;
      clearInterval(debugT);
      say(op + ": " + (Director.busy() ? "still moving after 20 s" : "now at '" + Director.beatId + "'" + n()));
    }, 250);
  });

  function testChoices() {
    return VN.atEnd() ? Director.choices() : [];
  }

  function testState() {
    const { active, beatId, name, script } = Director, busy = Director.busy();
    const authored = script?.beats[beatId]?.choices || [];
    // During a move or requirements check, the target beat's lines may not have arrived yet.
    return {
      ...VN.testState(busy), busy, storyId: active ? script.versionOf || name : null,
      versionId: active ? name : null, beatId: active ? beatId : null,
      choices: testChoices().map((c, index) => ({
        index, authoredIndex: authored.indexOf(c), text: VN.fill(c.text), next: c.next, enabled: !Panel.locked,
      })),
    };
  }

  Bridge.on("vn-test", ({ op, ticket, epoch, index }) => {
    const reply = (result) => Bridge.call("vn-test-result", { ticket, result }).catch(() => {});
    if (!last?.active || last.sceneEpoch !== epoch) return reply({ ok: false, reason: "scene-changed" });
    if (op === "vn-state") return reply({ ok: true, state: testState() });
    if (Director.busy()) return reply({ ok: false, reason: "beat-busy", state: testState() });
    if (op === "vn-next") return reply({ ...VN.testNext(), state: testState() });
    if (op === "vn-choose") {
      if (Panel.locked) return reply({ ok: false, reason: "controls-locked", state: testState() });
      if (!testChoices()[index]) return reply({ ok: false, reason: "choice-not-shown", state: testState() });
      Director.choose(index);
      return reply({ ok: true, chosen: index, state: testState() });
    }
  });

  Bridge.on("bridgeReady", () => {
    Bridge.call("ready").then((st) => {
      if (st && st.active && !last?.active) begin(st);
      else if (st && st.active) onState(st, "state");
    }).catch((e) => console.warn("ready:", e.message));
  });

  window.addEventListener("error", (e) => Bridge.log("page error: " + e.message + " @" + (e.lineno || "?"), "error"));
})();
