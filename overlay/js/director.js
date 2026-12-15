/* The Director: plays the scene like a visual novel. It is the default mode.
   - With a script (a DAG of beats from a script pack, docs/schema.md). The DLL decides which script a thread plays
     (state.script): one a mod started with OStimVN.Start / StartScript, one whose start scene the thread started in
     (and whose `requires` pass), or one the player picked with Play. The cast's roles are bound to the actors.
     Next and Back walk the DAG through the dialogue (js/vn.js hands over at the ends of a beat). Going to a beat moves
     the OStim scene to the beat's scene: by OStim's own move when the current scene has one that lands there,
     otherwise by a jump. Back returns along the path the player took, and the OStim scene goes back with it.
     A `noBack` beat or an `onClimax` jump starts a new Back history.
   - Without a script: Next past the last line moves the scene one step (the speed goes up; at the top speed, a next
     scene it hasn't just played), and the trigger lines (data/lines.js) answer.
   - auto (dev tests): reading is timed, each beat's `test` choice is taken, and every beat goes to OStimVN.log.
   - Mods hear the story through the DLL: "event" calls become ModEvents (OSV_ScriptStart, OSV_Beat, OSV_Choice, OSV_Back, OSV_ScriptEnd),
     and `sets` on beats, choices and the script go to the flags saved with the game. Back undoes the step it leaves:
     the flags the choice and the beat after it changed get their old values back (the DLL's "sets" reply has them),
     and OSV_Back tells quests; so going back and choosing again applies a choice's sets once, not twice.
   - D.name is the version that plays (a pairing version of a story, docs/versions.md); events carry it.
   - What a beat does to the actors (js/actions.js, docs/reference.md section 9d): faces, excitement, climax, equip
     objects, moans go to the DLL's "actors" op going forward; a line's expression when the line shows. Back restores
     each actor's excitement as it was when that beat was entered (stories that set excitement). A climax (an actor's
     `climaxes` count in the state goes up) follows the beat's or the story's `onClimax`. A beat's `sequence` plays an
     OStim sequence; when it ends the story goes on by itself.
   - A seated watch (docs/api.md section 12, "Seat and focus"): the player sits in their own seat thread beside the
     NPCs. A beat's `seat` (scene, speed, climax, undress, dress) goes to it, and its `focus` ("main" / "seat") to the
     camera. The seat's scene and the focus carry forward like `scene`: a seat that binds late gets them then, and Back
     puts back the ones its step had.
   - Swap places (docs/api.md section 12, "Swap places"): an end beat with then.swap asks the DLL first (swap_check). A
     refusal keeps the beat, its choices and Back (the DLL shows the reason in the corner). A pass completes the story,
     then the DLL runs the handoff (op swap) and the next story starts on the player's new thread. In that story the
     one who left sits in their own seat thread: state.seat (npc) and an entry in state.actors marked `seat`, so their
     lines, beat ops and the beat `seat` fields reach them; the camera stays on the main scene (no focus switch). */
(function () {
  "use strict";
  const MOVE_MS = 20000;
  const D = window.Director = { name: "", script: null, beatId: "", path: [], moving: false, active: false, auto: false, st: null, visited: 0, lastScript: "" };
  let finished = false, token = 0, moveT = 0, autoT = 0, readAt = 0, t0 = 0, moveAt = 0, want = "", pending = null;
  let replaying = false, completion = null;
  let sceneEpoch = 0;   // the thread this run began on, even if later state updates belong to another one
  let roles = {};  // { role: slot key } of the story that plays (bindCast), for a beat's undress / dress
  let sawWant = false;   // a beat's scene is a transition (an undressing scene): it was on screen, OStim moves on by itself
  // the beat on screen started with its own scene, a clip OStim plays once (an insert, an undressing):
  // { id, scene, wear (the beat's undress / dress, held for an undressing clip) }. Next and Back wait for its end.
  let clip = null;
  /** an undressing clip (OStim2PUndress*, OARE_*Undressing*) shows the clothes coming off: the beat's undress / dress
      waits for its end. Any other clip (an insert) plays with the beat's clothes from its start */
  const clothesAfterClip = (scene) => /undress/i.test(String(scene || ""));
  let undo = [];   // one entry per D.path step: { flag: value before the step } to restore on Back
  let scenes = []; // one entry per D.path step: the OStim scene on screen when that beat was left, so Back can return to it
  let order = [], orders = [], castOrder = []; // OStim slots by form ID, Back snapshots, stable dialogue order
  let excs = [];   // one entry per D.path step: { formId: excitement } when that beat was entered, so Back can restore it
  let exc = null;  // ... of the beat on screen
  let portraits = []; // one entry per D.path step: portrait state before that visit's first line
  let portraitStart;  // ... of the beat on screen
  let climaxes = {};   // formId -> the climax count already seen (onClimax)
  let seatWant = {};   // a seated watch: { scene (as the story wrote it), focus } carried forward to the beat on screen
  let seatSnaps = [];  // one entry per D.path step: seatWant when that beat was left, for Back
  let seatBound = false;   // state.seat.bound last seen
  const isWatch = () => !!(D.st && D.st.watch);   // a watch story: the thread holds only NPCs, the player watches (docs/api.md section 12)
  let seq = null;      // a beat's sequence that runs: { beat, seen (OStim said it runs), at }
  const SEQ_START_MS = 5000;   // a sequence that never starts (not installed, the actors don't fit) unlocks Next

  // dev tests log every beat; errors (a missing beat, a move that never arrives) are always logged
  function log(msg, level) { console.log("director: " + msg); if (D.auto || level === "error") Bridge.log((D.auto ? "test: " : "director: ") + msg, level); }
  const choiceOverride = (() => { const c = new URLSearchParams(location.search).get("choice"); return c == null || c === "" ? null : +c; })();
  function beat(id) { return D.script && D.script.beats[id == null ? D.beatId : id]; }
  function beatCount() { return D.script ? Object.keys(D.script.beats).length : 0; }
  // OStim finds a scene id in any letter case and reports its own spelling: compare the ids that way
  const same = (a, b) => !!a && !!b && String(a).toLowerCase() === String(b).toLowerCase();

  function clearHistory() { D.path = []; undo = []; scenes = []; orders = []; excs = []; portraits = []; seatSnaps = []; }

  // ---------------------------------------------------------------- a seated watch: the seat and the camera's focus
  const seatOn = () => !!(D.st && D.st.seat && D.st.seat.bound);   // the player's seat (a watch), or the leaver's after a swap
  const canFocus = () => seatOn() && D.st.seat.canFocus !== false;
  /** a seat scene as the story writes it (an id, or { M, F }) for the player's sex (state.seat.sex); the other sex's
      when that one is missing */
  D.seatScene = function (scene, sex) {
    if (typeof scene === "string") return scene;
    if (!scene || typeof scene !== "object") return "";
    return scene[sex] || scene[sex === "F" ? "M" : "F"] || "";
  };
  /** what the seat and the camera should show now (seatWant): sent when they differ from the state */
  function applySeat(only) {
    if (!seatOn() || replaying) return;
    const seat = D.st.seat, scene = seatWant.scene != null ? D.seatScene(seatWant.scene, seat.sex) : "";
    if ((!only || only.scene) && scene && !same(scene, seat.scene))
      Bridge.call("seat", { scene, beat: D.beatId }).catch((e) => log("seat: " + e.message, "error"));
    if ((!only || only.focus) && seatWant.focus && seatWant.focus !== seat.focus && canFocus())
      Bridge.call("focus", { to: seatWant.focus, by: "beat" }).catch((e) => log("focus: " + e.message, "error"));
  }
  /** a beat's seat fields: the scene and the focus carry forward; speed, climax, undress and dress happen once */
  function seatBeat(id, b) {
    const s = typeof b.seat === "string" ? { scene: b.seat } : b.seat && typeof b.seat === "object" ? b.seat : null;
    const want = {};
    if (s && s.scene != null) { seatWant.scene = s.scene; want.scene = true; }
    if (b.focus === "main" || b.focus === "seat") { seatWant.focus = b.focus; want.focus = true; }
    if (!seatOn() || replaying) return;
    const once = {};
    ["speed", "climax", "undress", "dress"].forEach((k) => { if (s && s[k] != null) once[k] = s[k]; });
    if (Object.keys(once).length) {
      if (want.scene) { once.scene = D.seatScene(s.scene, D.st.seat.sex); want.scene = false; }
      Bridge.call("seat", Object.assign({ beat: id }, once)).catch((e) => log("seat: " + e.message, "error"));
    }
    if (want.scene || want.focus) applySeat(want);
  }
  /** the player's own switch (the panel's button or key): holds until a beat sets focus */
  D.toggleFocus = function () {
    if (!canFocus()) return null;
    const to = D.st.seat.focus === "seat" ? "main" : "seat";
    return Bridge.call("focus", { to, by: "player" });
  };

  /** the cast's roles bound to the scene's actors. `bound` (state.roles, { role: formId }): the DLL's binding, made once
      when the story was picked (on the order the actors were given in), so a role keeps its actor in any slot: taken as
      is. Without it (an old DLL, the browser mock): roles with a character id take that actor; the others take the
      remaining actors that aren't the player, in OStim's order. { role: slot key ("player", "partner", "partner2"...) } */
  function bindCast(cast, actors, bound) {
    const out = {}, others = (actors || []).filter((a) => !a.player), used = new Set();
    const key = (a) => (a.player ? "player" : (others.indexOf(a) ? "partner" + (others.indexOf(a) + 1) : "partner"));
    if (bound && typeof bound === "object" && Object.keys(bound).length) {
      Object.keys(bound).forEach((r) => { const a = (actors || []).find((x) => x.formId === bound[r]); if (a) out[r] = key(a); });
      return absentRoles(cast, out);
    }
    const roles = Object.keys(cast || {});
    roles.forEach((r) => {
      const id = cast[r] && cast[r].id;
      if (r === "player" || id === "player") { out[r] = "player"; return; }
      const a = id && others.find((x) => x.id === id && !used.has(x));
      if (a) { used.add(a); out[r] = key(a); }
    });
    roles.filter((r) => !(r in out) && !(cast[r] && cast[r].id)).forEach((r) => {
      const a = others.find((x) => !used.has(x));
      if (a) { used.add(a); out[r] = key(a); }
    });
    return absentRoles(cast, out);
  }
  /** the cast's roles nobody plays here (optional ones) as null: vn.js leaves their lines out and reads {role} as "them" */
  function absentRoles(cast, out) {
    Object.keys(cast || {}).forEach((r) => { if (!(r in out)) out[r] = null; });
    return out;
  }
  D.bindCast = bindCast;

  let visibleChoices = [], flagWrites = new Set();
  // Back waits for the old values from the step it leaves. A condition check waits for every pending flag write.
  const undoWrites = new WeakMap();
  const hasRequirements = (entry) => entry && Object.prototype.hasOwnProperty.call(entry, "requires");
  function eligible(entries, ready) {
    const list = entries.filter(hasRequirements).map((x) => x.requires);
    if (!list.length) { ready(entries); return; }
    D.moving = true;
    VN.refresh();
    const my = token, id = D.beatId, script = D.name;
    Promise.all(flagWrites).then(() => my === token && Bridge.call("requirements", { script, list })).then((passes) => {
      if (my !== token || D.beatId !== id) return;
      if (!Array.isArray(passes) || passes.length !== list.length) throw new Error("invalid requirements reply");
      let i = 0;
      D.moving = false;
      ready(entries.filter((x) => x && (!hasRequirements(x) || passes[i++] === true)));
    }).catch((e) => { if (my === token && D.beatId === id) fail(id, "requirements: " + e.message); });
  }

  /** a story event. During a replay the DLL sends only the presentation ones (OSV_ReplayBeat / Back / End; ReplayRules.h) */
  function event(args) {
    return Bridge.call("event", Object.assign({ script: D.name, sceneEpoch }, args)).catch(() => {});
  }
  /** apply sets; with a step, remember each flag's value before it (the first one wins) so Back can restore it.
      During a replay the DLL applies effect arguments ("*.fx.*" flags) to the saved flags and every other flag only to
      the replay's own, which its requirements read (ReplayRules.h); Back restores both the same way */
  function sets(obj, step) {
    if (!obj || !Object.keys(obj).length) return;
    const writes = flagWrites;
    const stepWrites = step && (undoWrites.get(step) || new Set());
    if (stepWrites) undoWrites.set(step, stepWrites);
    const done = () => { writes.delete(write); if (stepWrites) stepWrites.delete(write); };
    const write = Bridge.call("sets", { sets: obj, script: D.name }).then((r) => {
      const before = r && r.before;
      if (step && before) Object.keys(before).forEach((k) => { if (!(k in step)) step[k] = before[k]; });
      done();
    }, (e) => { done(); log("sets: " + e.message, "error"); });
    writes.add(write);
    if (stepWrites) stepWrites.add(write);
  }

  /** start playing. opts: { name (a script; default: the one the DLL bound to the thread, state.script), auto } */
  D.begin = function (st, opts) {
    D.stop();
    opts = opts || {};
    D.st = st;
    seatBound = !!(st && st.seat && st.seat.bound);
    D.name = opts.name || (st && st.script) || "";
    D.script = (window.OSV_SCRIPTS || {})[D.name] || null;
    if (!D.script) { if (D.name) log("unknown script '" + D.name + "'", "error"); D.name = ""; return false; }
    D.lastScript = D.name;
    order = castOrder = (st.actors || []).filter((a) => !a.seat).map((a) => a.formId);   // the main scene's slots (not a seat)
    roles = bindCast(D.script.cast, st && st.actors, st && st.script === D.name ? st.roles : null);   // the DLL's binding is the bound script's
    if (window.VN && VN.setRoles) VN.setRoles(roles, D.script.cast);
    replaying = !!(st && st.replaying);
    D.active = true; D.auto = !!opts.auto; D.visited = 0;
    if (VN.refreshStage) VN.refreshStage();
    sceneEpoch = (st && st.sceneEpoch) || 0;
    window.ReviewNotes?.begin(D);
    event({ kind: "start" });   // arm the thread guard before any actor actions in this story
    climaxes = {}; ((st && st.actors) || []).forEach((a) => { climaxes[a.formId] = a.climaxes | 0; });
    if (D.script.mute != null) actorOps({ mute: D.script.mute });   // the story's moans
    if (window.Panel && Panel.st) Panel.render(Panel.st);   // the "Story:" hint
    t0 = Date.now();
    const my = ++token;
    log(D.name + ": " + beatCount() + " beats");
    const missing = Object.entries(D.script.beats || {}).filter(([, b]) => b.sceneMissing);
    if (missing.length) {
      log(D.name + ": unavailable scenes " + missing.map(([k, b]) => k + " (" + b.sceneMissing + ")").join(", "), "error");
      const names = D.script.missingAnimationPacks || [];
      const title = I18n.text(D.script.title) || D.name;
      const plays = missing.every(([, b]) => b.scene) ? "Stand-in scenes will play."
        : missing.some(([, b]) => b.scene) ? "The story uses stand-ins or keeps the current scene." : "The story keeps the current scene for those beats.";
      if (window.Panel) Panel.toast(title + (names.length ? " has unavailable animations from " + names.join(", ") + "." : " has unavailable animations.") + " " + plays, 6000);
    }
    VN.setAuto(D.auto);
    if (D.auto) autoT = setInterval(() => autoTick(my), 200);
    if (replaying) {
      // the thread keeps the last beat's state: put the people back as a fresh start has them, then show the opening beat
      D.moving = true;
      replayReset().then(() => { if (my === token) go(st.startBeat || D.script.start, false, st.opening); });
    } else go(D.script.start, false, undefined);
    return true;
  };

  /** A replay starts in the thread the story ended in. The scene is already back at the opening node (the DLL); the
      clothes and the excitement are not. Dress everyone (OStim puts back what it took off), or undress everyone when the
      story's setup does at the start, and drop the excitement and faces the story left, before the opening beat sets its own */
  function replayReset() {
    const actors = (D.st && D.st.actors) || [], calls = [];
    const setup = D.script.setup || {};
    if (window.OsvClothes && setup.undress !== false) {
      const list = OsvClothes.ops(setup.undress === true ? { undress: "all" } : { dress: "all" }, actors, slotOf);
      if (list.length) calls.push(Bridge.call("clothes", { list }));
    }
    const list = [];
    actors.forEach((a) => { if (a.formId != null) list.push({ formId: a.formId, act: "excitement", value: 0 }, { formId: a.formId, act: "expression", value: "none" }); });
    if (list.length) calls.push(Bridge.call("actors", { list, why: "replay" }));
    return Promise.allSettled(calls).then((r) => r.forEach((x) => { if (x.status === "rejected") log("replay reset: " + (x.reason && x.reason.message), "error"); }));
  }

  /** go to a beat: move the OStim scene there if needed, then show its lines (from the end when walking back) */
  function go(id, backwards, sceneOverride, before = VN.portraitState(), previousOrder) {
    const b = beat(id);
    if (!b) return fail(id, "no beat '" + id + "' in the script");
    D.beatId = id; readAt = 0; portraitStart = before; clip = null;
    let ids = previousOrder;
    if (!ids && Array.isArray(b.positions)) {
      ids = b.positions.map((role) => {
        if (typeof role !== "string" || (role !== "player" && !Object.prototype.hasOwnProperty.call(roles, role))) return null;
        const actor = OsvActions.actorsOf(role, D.st.actors, slotOf)[0];
        return actor ? actor.formId : null;
      });
    }
    if (ids && (!previousOrder || ids.join() !== order.join())) {
      const my = token;
      D.moving = true;
      VN.load([], false);
      Bridge.call("positions", { ids, sceneEpoch, beat: id }).catch((e) => {
        log("positions: " + e.message, "error");
      }).then((result) => {
        if (my !== token || D.beatId !== id) return;
        // A refused change may leave the cast incompatible with the requested scene. Keep reading here.
        if (!result?.ok) return show(id, backwards);
        order = ids;
        enterScene(id, backwards, sceneOverride, b);
      });
      return;
    }
    enterScene(id, backwards, sceneOverride, b);
  }

  function enterScene(id, backwards, sceneOverride, b) {
    // walking back to a beat with no scene of its own returns to the scene it was shown in
    // a start beat without a scene: the thread started in the story's first scene (the DLL's StartScene), so its
    // lines show where the thread is, and the first beat with a scene finds the thread there already
    if (b.scenePropMissing && sceneOverride === undefined) {
      const my = token;
      D.moving = true;
      VN.load([], false);
      Bridge.call("propFallback", { script: D.name, beat: id, sceneEpoch }).then((result) => {
        if (my === token && D.beatId === id) moveForBeat(id, backwards, result.sceneId, true);
      }).catch((e) => {
        if (my === token && D.beatId === id) fail(id, "prop fallback: " + e.message);
      });
      return;
    }
    let target = (!backwards || b.scenePropMissing) && sceneOverride !== undefined ? sceneOverride : b.scene || sceneOverride || "";
    // Back puts no clothes back on, so it doesn't replay an undressing clip: it returns to where that clip led (the
    // scene on screen when the beat was left), or stays put when the beat was left during the clip
    if (backwards && sceneOverride !== undefined && clothesAfterClip(target)) target = clothesAfterClip(sceneOverride) ? "" : sceneOverride || "";
    moveForBeat(id, backwards, target);
  }

  function moveForBeat(id, backwards, target, propFallback) {
    if (target && D.st && !same(D.st.sceneId, target)) {
      D.moving = true; want = target; sawWant = false; moveAt = Date.now(); pending = { id, backwards };
      VN.load([], false);
      moveTo(target, propFallback);
      clearTimeout(moveT);
      moveT = setTimeout(() => fail(id, "did not arrive in " + target + " (now " + ((D.st && D.st.sceneId) || "none") + ")"), MOVE_MS);
      return;
    }
    show(id, backwards);
  }

  function show(id, backwards) {
    const b = beat(id);
    D.moving = false; pending = null; D.visited++;
    if (!backwards && b.noBack === true) clearHistory();
    if (window.Panel) Panel.progress(D.auto, (I18n.text(D.script.title) || D.name) + ": " + id + " (" + D.path.length + " back)");
    if (!backwards) { sets(b.sets, D.path.length ? undo[undo.length - 1] : null); event({ kind: "beat", beat: id }); }
    // a watch story's end beat: the DLL knows, so a thread that ends under the lines still counts as completed
    if (isWatch() && b.end) event({ kind: "endbeat", beat: id });
    const lines = b.say || [];
    const choices = b.choices || [];
    visibleChoices = [];
    eligible(lines.concat(choices), (visible) => {
      const shown = new Set(visible);
      visibleChoices = choices.filter((c) => shown.has(c));
      window.ReviewNotes?.visit(D, { beat: id });
      VN.load(lines.filter((line) => shown.has(line)), !!backwards, portraitStart);
      if (!backwards) {
        if (clip && clip.id === id && clothesAfterClip(clip.scene)) clip.wear = b;
        else clothes(b);
      }
      if (!backwards) { actorOps(b); remember(b); startSequence(id, b); seatBeat(id, b); }
      if (b.speed != null && D.st && (D.st.speed | 0) !== b.speed) Bridge.call("speed", { value: b.speed }).catch(() => {});
      // a page the view must show the actors on (a choice prompt, the end panel, an effect, a transition clip): the DLL
      // checks the camera a moment later (Framing.cpp). Every page says so, so the last page's shot ends here.
      // "transition" is only logged: any clip still playing, unless it is a choice or end page; an undressing clip always
      const playing = !!clip && clip.id === id;
      const why = playing && clothesAfterClip(clip.scene) ? "transition" : visibleChoices.length ? "choice" : b.end ? "end"
        : playing ? "transition" : b.sets && Object.keys(b.sets).length ? "effect" : "";
      if (!isWatch()) Bridge.call("frame", { beat: id, why, visit: D.visited, sceneEpoch }).catch(() => {});
      if (window.Panel && Panel.st) Panel.render(Panel.st);
    });
  }

  /** a beat's undress / dress (js/clothes.js): OStim's OActor functions through the DLL. Not undone by Back */
  function clothes(b) {
    if (!b || (b.undress == null && b.dress == null) || !window.OsvClothes) return;
    const list = OsvClothes.ops(b, D.st && D.st.actors, (who) => (who in roles ? roles[who] : who));
    if (list.length) Bridge.call("clothes", { list }).catch((e) => log("clothes: " + e.message, "error"));
  }

  /** a beat's (or the story's) faces, excitement, climax, objects, moans (js/actions.js) through the DLL */
  function actorOps(b) {
    if (!window.OsvActions) return;
    const list = OsvActions.ops(b, D.st && D.st.actors, slotOf);
    if (list.length) Bridge.call("actors", { list }).catch((e) => log("actors: " + e.message, "error"));
  }
  const slotOf = (who) => (who in roles ? roles[who] : who);
  /** a line's expression, when the line shows (js/vn.js) */
  D.lineShown = function (line) {
    if (!D.active || !window.OsvActions || !line || !line.expression) return;
    const list = OsvActions.lineOps(line, D.st && D.st.actors, slotOf);
    if (list.length) Bridge.call("actors", { list, why: "line", beat: D.beatId }).catch(() => {});
  };
  /** each actor's excitement on entering a beat (the beat's own `excitement` included), for Back */
  function remember(b) {
    exc = {};
    ((D.st && D.st.actors) || []).forEach((a) => { if (a.excitement != null) exc[a.formId] = a.excitement; });
    if (window.OsvActions && b.excitement != null) OsvActions.ops({ excitement: b.excitement }, D.st && D.st.actors, slotOf).forEach((o) => { exc[o.formId] = o.value; });
  }
  function restoreExcitement(saved) {
    if (!saved || !window.OsvActions || !OsvActions.uses(D.script, "excitement")) return;   // stories that set excitement
    const list = Object.keys(saved).map((f) => ({ formId: +f, act: "excitement", value: saved[f] }));
    if (list.length) Bridge.call("actors", { list, why: "back" }).catch(() => {});
  }
  /** a beat's sequence: OStim plays it; the story goes on when it ends */
  function startSequence(id, b) {
    seq = null;
    if (!b.sequence) return;
    const playing = seq = { beat: id, seen: false, at: Date.now() };
    setTimeout(() => { if (seq === playing && D.st) seqTick(D.st); }, SEQ_START_MS + 200);   // no state push meanwhile
    log(D.name + ": " + id + " plays sequence " + b.sequence);
    VN.refresh();
    Bridge.call("sequence", { id: b.sequence }).catch((e) => {
      if (seq !== playing) return;
      log("sequence: " + e.message, "error");
      seq = null;
      VN.refresh();
    });
  }
  function seqTick(st) {
    if (!seq || !D.active) return;
    if (seq.beat !== D.beatId) { seq = null; return; }
    if (st.sequence) { seq.seen = true; return; }
    if (window.ReviewNotes?.paused()) return;
    if (seq.seen) {   // a terminal beat waits for Finish, Continue or Replay
      seq = null;
      log(D.name + ": sequence done");
      if (window.VN) VN.refresh();
      if (!D.ending() && D.canForward()) D.forward();
      return;
    }
    if (Date.now() - seq.at > SEQ_START_MS) {
      log(D.name + ": sequence " + (beat() || {}).sequence + " did not start (not installed, or it doesn't fit these actors); Next goes on", "error");
      seq = null;
      if (window.VN) VN.refresh();
    }
  }
  /** someone climaxed: the beat's onClimax, then the story's */
  function climaxTick(st) {
    const actors = st.actors || [];
    if (!D.active || D.moving || window.ReviewNotes?.paused()) return;   // while moving: the count stays unseen and is handled on arrival
    const b = beat(), maps = [b && b.onClimax, D.script && D.script.onClimax].filter(Boolean);   // the beat's first, then the story's
    let target = "";
    actors.forEach((a) => {
      const n = a.climaxes | 0, was = climaxes[a.formId] | 0, known = a.formId in climaxes;
      climaxes[a.formId] = n;
      if (!known) return;   // an actor seen for the first time: its count so far is the start
      if (n > was && !target && window.OsvActions) maps.some((m) => (target = OsvActions.climaxTarget(m, a.formId, actors, slotOf)));
    });
    if (!target || target === D.beatId) return;
    if (!beat(target)) return log(D.name + ": onClimax names no beat '" + target + "'", "error");
    log(D.name + ": climax -> " + target);
    const stopSequence = st.sequence || (seq && !seq.seen);
    seq = null;
    clearHistory();
    if (!stopSequence) { go(target, false); return; }

    // OStim's queue must be clear before moving, including when the destination keeps the current scene.
    D.moving = true;
    const my = token;
    Bridge.call("stopSequence").then(() => {
      if (my === token) go(target, false);
    }).catch((e) => {
      if (my === token) fail(target, "stopSequence: " + e.message);
    });
  }
  /** a forward step the player can undo */
  function advance(id) {
    window.ReviewNotes?.visit(D, { beat: D.beatId, nextBeat: id });
    undo.push({});
    scenes.push(D.st && D.st.sceneId);
    orders.push(order);
    excs.push(exc);
    portraits.push(portraitStart);
    seatSnaps.push(Object.assign({}, seatWant));
    D.path.push(D.beatId);
    go(id, false);
  }

  /** OStim's own move when one lands in the scene (transitions play), else a jump */
  function moveTo(scene, propFallback) {
    const opts = (D.st && D.st.options) || [];
    const o = opts.find((x) => same(x.dest, scene) || same(x.sceneId, scene));
    if (o) Bridge.call("navigate", { sceneId: o.sceneId }).catch((e) => fail(D.beatId, "navigate: " + e.message));
    else Bridge.call("jump", propFallback ? { sceneId: scene, propFallback: true } : { sceneId: scene }).catch((e) => fail(D.beatId, "jump: " + e.message));
  }

  D.onState = function (st) {
    if (!st) return;
    // Partner keys, portrait history and role bindings use the original cast order even after NPCs trade slots.
    if (D.active && st.actors && castOrder.length && (st.sceneEpoch || 0) === sceneEpoch)
      st.actors.sort((a, b) => (!!a.seat - !!b.seat) || castOrder.indexOf(a.formId) - castOrder.indexOf(b.formId));   // a seat's actor stays last
    D.st = st;
    // a seat that binds after its beats were shown gets the scene and focus they carried forward
    const bound = !!(st.seat && st.seat.bound);
    if (bound && !seatBound && D.active) applySeat();
    seatBound = bound;
    if (st.finaleReading) {   // the stopped NPC thread cannot finish a sequence or take another route
      seq = null;
      // a watch thread OStim ended after a scripted climax while the scene was moving: show the beat it was moving to
      if (D.active && pending) { clearTimeout(moveT); const p = pending; pending = null; show(p.id, p.backwards); }
      return;
    }
    const playing = seq;
    if (clip && (!st.transition || !same(st.sceneId, clip.scene))) {   // the beat's clip ended: OStim moved on
      const c = clip;
      clip = null;
      if (D.active && c.wear && D.beatId === c.id) clothes(c.wear);
      if (window.VN) VN.refresh();
    }
    // a transition scene (an insert, OStim's undressing scenes): it plays once and OStim moves on to where it leads.
    // The beat starts with it (its line, sets, OSV_Beat, actor ops; its clothes unless it is an undressing clip)
    if (D.active && pending && same(st.sceneId, want) && st.transition) {
      sawWant = true;
      clearTimeout(moveT);
      log(D.name + ": " + pending.id + " ok, clip (" + (Date.now() - moveAt) + " ms)");
      const p = pending;
      clip = { id: p.id, scene: st.sceneId, wear: null };
      show(p.id, p.backwards);
    }
    const landed = D.active && pending && !st.transition && (same(st.sceneId, want) || (sawWant && !same(st.sceneId, want)));
    if (landed) {
      clearTimeout(moveT);
      log(D.name + ": " + pending.id + " ok (" + (Date.now() - moveAt) + " ms)");
      show(pending.id, pending.backwards);
    }
    if (!finished) climaxTick(st);
    if (seq === playing) seqTick(st);   // a sequence this update just started has yet to report its own state
  };

  // ---------------------------------------------------------------- walking the DAG
  const endedEarly = () => !!(D.st && D.st.finaleReading && !beat()?.end);   // the NPC thread ended before the end beat (docs/api.md section 12)
  D.choices = function () { const b = beat(); return D.active && !D.moving && b && b.choices && !(D.st && D.st.auto) && !endedEarly() ? visibleChoices : []; };
  D.canForward = function () {
    if (window.ReviewNotes?.paused()) return false;
    if (!window.Panel) return false;
    if (!D.active) return Panel.canStep();
    const b = beat();
    if (endedEarly()) return !D.moving;   // Next closes the story
    return !D.moving && !seq && !clip && !!b && (b.choices ? !visibleChoices.length : !!b.next || !!b.end) && !(D.st && D.st.auto);   // OStim's auto mode or a sequence: wait
  };
  D.canBack = function () { return D.active && !finished && !D.moving && !seq && !clip && !window.ReviewNotes?.paused() && D.path.length > 0 && !(D.st && D.st.finaleReading); };
  D.busy = function () { return D.active && D.moving; };

  D.isReplay = function () { return D.active && replaying; };
  D.ending = function () { return D.active && !!beat()?.end; };
  D.continues = function () { return D.ending() && !replaying && !!beat().then?.story; };
  // A swap's target story (setup.seat.who names an NPC role) can't replay: the leaver sits in the seat, so the opening
  // cast is gone and the DLL would refuse it (cast).
  const swapTarget = () => { const who = D.script?.setup?.seat?.who; return !!who && who !== "player"; };
  D.canReplay = function () {
    return D.ending() && !replaying && !D.auto && D.st?.active === true && !D.st?.finaleReading && !isWatch() &&
      !swapTarget() && !D.st?.test && Panel.settings?.offerReplay !== false;
  };

  function complete() {
    if (completion) return completion;
    log(D.name + ": PASS (" + D.visited + " beats, " + Math.round((Date.now() - t0) / 1000) + " s)");
    const args = { kind: "end", beat: D.beatId, completed: true }, my = token;
    finished = true;
    sets(D.script.sets);
    completion = Promise.all(flagWrites).then(() => { if (my === token) return event(args); });
    return completion;
  }

  D.replay = async function () {
    if (!D.canReplay() || !D.canForward()) return;
    const my = token;
    D.moving = true;
    VN.refresh();
    try {
      // Replay checks the exact cast in opening slot order.
      if (order.join() !== castOrder.join()) {
        const result = await Bridge.call("positions", { ids: castOrder, sceneEpoch, beat: D.beatId });
        if (my !== token) return;
        if (!result.ok) throw new Error("cast");
        order = castOrder;
      }
      await complete();
      if (my !== token) return;
      const st = await Bridge.call("replay", { script: D.name, sceneEpoch });
      if (my === token) D.begin(st);
    } catch (e) {
      if (my !== token) return;
      log(D.name + ": replay refused (" + e.message + ")", "error");
      const hint = { furniture: "replayRefusedPlace", placement: "replayRefusedPlace", cast: "replayRefusedCast",
        unavailable: "replayUnavailable" }[e.message] || "replayRefused";
      Panel.toast(I18n.uiWord(hint), 6000);
    } finally {
      if (my === token) { D.moving = false; VN.refresh(); }
    }
  };

  D.forward = function () {
    if (!D.active) { if (window.Panel && Panel.canStep()) Panel.directorStep(); return; }
    if (!D.canForward()) return;
    const b = beat();
    if (endedEarly()) {
      // OStim ended the watch thread after a scripted climax, before the end beat: the story ends here, not completed
      log(D.name + ": the NPC scene ended on '" + D.beatId + "', before the end beat; closing");
      D.stop();
      Bridge.call("stop").catch((e) => log("stop failed: " + e.message, "error"));
      return;
    }
    if (b.choices) return fail(D.beatId, "no choice requirements passed");
    if (b.end) {
      const then = b.then && b.then.story ? b.then : null, watch = isWatch();
      const chain = D.continues(), name = D.name, beatId = D.beatId, args = { script: name, beat: beatId }, my = token;
      const close = () => {
        if (my !== token) return;
        D.stop();
        if (watch && chain && then.join) {
          // the watcher steps in: the DLL adds the player to the same thread (OStim's MigrateThread: a fade, its camera and
          // UI) and plays the next story, a normal player story with the same people
          log(name + ": join -> " + then.story);
          const joined = token;
          Bridge.call("join", args).catch((e) => {
            if (token !== joined) return;
            log("join failed: " + e.message, "error");
            // The DLL displays the refusal in Skyrim. The mock and bridge timeouts use the overlay's own notice.
            if (window.Panel && (!Bridge.inGame() || e.message.startsWith("join:"))) Panel.toast(e.message);
            Bridge.call("leave", args).catch(() => {});
          });
          return;
        }
        // a watch story's `leave`: the NPCs carry on; else the scene stops as for any story
        if (watch && !chain && b.leave === true) {
          Bridge.call("leave", args).catch((e) => log("leave failed: " + e.message, "error"));
          return;
        }
        // `then`: the same scene moves on to the next story (on other furniture); the DLL starts it (state.script), or
        // plays the fallback, or ends the scene when neither can play (docs/api.md section 5, "Then")
        if (chain) log(name + ": then " + then.story + (then.furniture ? " on a " + then.furniture : ""));
        Bridge.call(chain ? "chain" : "stop", chain ? args : undefined).catch((e) => {
          log((chain ? "chain" : "stop") + " failed: " + e.message, "error");
          if (chain) Bridge.call("stop").catch(() => {});
        });
      };
      if (watch && chain && then.swap && !replaying) {
        // swap places: the DLL checks first; only a pass completes the story (a refusal keeps this beat and Back)
        D.moving = true;
        VN.refresh();
        log(name + ": swap " + then.swap + " -> " + then.story + ": checking");
        Bridge.call("swap_check", args).then(() => {
          if (my !== token) return;
          complete().then(() => {
            if (my !== token) return;
            D.stop();
            log(name + ": swap -> " + then.story);
            Bridge.call("swap", args).catch((e) => log("swap failed: " + e.message, "error"));
          });
        }, (e) => {
          if (my !== token) return;
          log(name + ": swap refused: " + e.message);
          // the DLL shows the reason in Skyrim's corner; the mock and a bridge timeout use the page's own notice
          if (window.Panel && !Bridge.inGame?.()) Panel.toast("You can't swap places. " + e.message);
          D.moving = false;
          VN.refresh();
        });
        return;
      }
      if (replaying) {   // OSV_ReplayEnd(1); the story's own end (sets, OSV_ScriptEnd, onEnd) ran once, at the first end
        finished = true;
        event({ kind: "end", beat: D.beatId, completed: true });
        close();
        return;
      }
      D.moving = true;
      VN.refresh();
      complete().then(close);
      return;
    }
    if (!Array.isArray(b.next)) { advance(b.next); return; }
    eligible(b.next, (routes) => {
      if (routes.length) advance(routes[0].beat);
      else fail(D.beatId, "no next requirement passed");
    });
  };
  D.choose = function (i) {
    if (window.ReviewNotes?.paused()) return;
    const c = D.choices()[i];
    if (!c) return;
    const step = {};
    undo.push(step);
    const choiceIndex = beat().choices.indexOf(c);
    window.ReviewNotes?.choice(D, beat().choices, choiceIndex);
    sets(c.sets, step); event({ kind: "choice", beat: D.beatId, choice: choiceIndex });
    scenes.push(D.st && D.st.sceneId);
    orders.push(order);
    excs.push(exc);
    portraits.push(portraitStart);
    seatSnaps.push(Object.assign({}, seatWant));
    D.path.push(D.beatId);
    go(c.next, false);
  };
  /** dev scenarios: go straight to a beat */
  D.goTo = function (id, atEnd) { if (D.active) go(id, !!atEnd); };   // atEnd: open on the beat's last line

  D.back = function () {
    if (!D.canBack()) return;
    const id = D.path.pop(), step = undo.pop() || {}, sceneBack = scenes.pop(), saved = excs.pop();
    const before = portraits.pop(), previousOrder = orders.pop(), seatBack = seatSnaps.pop();
    const restore = () => {
      if (seatBack) { seatWant = seatBack; applySeat(); }
      sets(step);   // old values, as numbers
      event({ kind: "back", beat: id });
      restoreExcitement(saved); exc = saved || null;
      go(id, true, sceneBack, before, previousOrder);
    };
    const writes = undoWrites.get(step);
    if (!writes || !writes.size) { restore(); return; }
    D.moving = true;
    VN.refresh();
    const my = token;
    Promise.all(writes).then(() => { if (my === token) restore(); });
  };

  function autoTick(my) {
    if (my !== token || !D.active || D.moving || window.ReviewNotes?.paused()) return;
    if (!VN.caughtUp()) { readAt = 0; return; }
    if (!readAt) readAt = Date.now();
    const b = beat();
    if (Date.now() - readAt < ((b && b.hold != null ? b.hold : 3) * 1000)) return;
    if (b.choices && visibleChoices.length) {
      const authored = b.choices[choiceOverride != null ? choiceOverride : b.test || 0];
      D.choose(Math.max(0, visibleChoices.indexOf(authored)));
    } else D.forward();   // ?choice=<i>: take that choice
  }

  let failedStop = false;
  function fail(where, why) {
    log(D.name + ": FAIL at '" + where + "': " + why, "error");
    if (window.Panel) Panel.toast("The scene could not move on (" + where + ")");
    const wasAuto = D.auto, wasReplay = replaying;
    failedStop = true;   // the end event tells the DLL: end the thread it started (an owned scene), close the menu
    D.stop();
    if (wasAuto || wasReplay) Bridge.call("stop").catch(() => {});
  }

  D.resumeReview = function (elapsed) {
    if (readAt) readAt += elapsed;
    if (D.active && D.st) D.onState(D.st);
  };

  // silent: a game is loading, so no end event (it would reach the newly loaded save)
  /** the thread ended while the story is on an end beat (OStim stopped it: a climax, a fight): the story is completed.
      The DLL counts the run as completed (it saw `endbeat`); the story's own sets still apply here */
  D.completeFromThread = function () {
    if (!D.active || !D.script) return false;
    const b = beat();
    if (!b || !b.end) return false;
    log(D.name + ": the thread ended on the end beat '" + D.beatId + "'; completed");
    sets(D.script.sets);
    finished = true;   // no "not completed" event from stop()
    return true;
  };

  D.stop = function (silent) {
    window.ReviewNotes?.close(false, true);
    if (D.active && !finished && !silent) event({ kind: "end", beat: D.beatId, completed: false, failed: failedStop });   // the story did not reach its end
    failedStop = false; finished = false; replaying = false; completion = null;
    token++;
    clearTimeout(moveT); clearInterval(autoT); moveT = 0; autoT = 0;
    const was = D.active;
    D.active = false; D.moving = false; sawWant = false; clip = null; roles = {}; D.script = null; D.beatId = ""; pending = null;
    visibleChoices = []; flagWrites = new Set();
    clearHistory(); exc = null; portraitStart = undefined; climaxes = {}; seq = null; seatWant = {}; seatBound = false;
    // the cast names (VN.setRoles) stay: the panel's end-of-scene line still shows them. app.js clears them when the thread ends or a scene starts.
    if (was && window.Panel) Panel.progress(false, "");
    if (was) (VN.refreshStage || VN.refresh)();
    if (was && window.Panel && Panel.st) Panel.render(Panel.st);
  };
})();
