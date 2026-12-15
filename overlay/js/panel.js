/* The scene controls (top band) and the choices (bottom band).
   - Meters: one per actor (any count), excitement as a thin bar, the climax count beside the name.
   - Speed: ticks with − / +; hidden when the scene has one speed.
   - The Director moves the scene as you read (js/director.js); its choice beats show as choices above the text box.
     To pick OStim's moves yourself, switch to OStim's own interface (OStim UI). OStim's auto mode is not a button
     here: players turn it on with OStim's key, and the Director then waits.
   - Look at (a watch story with a seat, docs/api.md section 12): the camera shows the scene or yourself on the seat;
     the focus key (Settings, default V) does the same while the cursor is up.
   - Camera (a player scene): the cinematic view, or the view from an actor's eyes (Pov.cpp); the camera key (Settings,
     default C) steps to the next while the cursor is up. The choice holds for the scene: a view the game took away
     (another camera mod, a furniture move) is asked for again a few times.
   - Look around gives the mouse back to the camera. Settings: portraits (on, size), text size, text background, language (shown when the lines come in more than one); the DLL keeps them, shared with the MCM. OStim UI switches to OStim's own interface (Prism, its meters)
     and hides this overlay; the "OStim VN" key switches back. It is one or the other. End asks once.
   Every change goes through Bridge.call; the DLL answers and pushes a fresh state. */
(function () {
  "use strict";
  const $ = (id) => document.getElementById(id);
  const el = { top: $("top"), title: $("pTitle"), storyName: $("pStoryName"), replayTag: $("pReplayTag"), pips: $("pPips"), speed: $("pSpeed"), slower: $("pSlower"), faster: $("pFaster"),
    actors: $("pActors"), options: $("pOptions"), camera: $("pCamera"), stop: $("pStop"), hide: $("pHide"), show: $("pShow"),
    note: $("pNote"), toast: $("toast"), test: $("pTest"), focus: $("pFocus"), focusKey: $("setFocusKey"),
    view: $("pView"), viewKey: $("setViewKey") };

  const P = window.Panel = { st: null, mode: "director", recent: [], locked: false };   // one mode: the Director
  let stopArmT = 0, toastT = 0;

  function toast(msg, ms) {
    el.toast.textContent = msg; el.toast.hidden = false;
    clearTimeout(toastT); toastT = setTimeout(() => { el.toast.hidden = true; }, ms || 2600);
  }
  P.toast = toast;

  function act(op, args) { return Bridge.call(op, args).catch((e) => { toast(e.message || String(e)); throw e; }); }
  function esc(s) { return String(s == null ? "" : s).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c])); }
  
  // ---------------------------------------------------------------- render
  P.render = function (st) {
    P.st = st;
    renderTitle();
    if (!st || !st.active) { viewWanted = null; return; }
    el.actors.title = (st.name || "") + (st.sceneId ? " (" + st.sceneId + ")" : "");
    // a watch story (the player is not in the scene): End reads "Leave"; the NPCs carry on
    const watch = !!st.watch;
    document.body.classList.toggle("watch", watch);
    el.hide.hidden = watch;  // Prism controls the player thread, so it returns when the player joins.
    if (el.stop.dataset.label !== (watch ? "Leave" : "End")) {
      el.stop.dataset.label = watch ? "Leave" : "End";
      el.stop.setAttribute("aria-label", watch ? "Leave the scene" : "End the scene");
      if (!el.stop.classList.contains("armed")) el.stop.title = watch ? "Leave the scene" : "End the scene";
    }

    const max = Math.max(0, st.maxSpeed | 0), sp = Math.max(0, st.speed | 0);
    el.speed.hidden = max <= 0;
    el.pips.innerHTML = Array.from({ length: max + 1 }, (_, i) => `<i class="${i <= sp ? "on" : ""}"></i>`).join("");
    el.pips.title = "Speed " + (sp + 1) + " of " + (max + 1);
    el.slower.disabled = P.locked || sp <= 0;
    el.faster.disabled = P.locked || sp >= max;

    let partnerNo = 0;   // a partner tab shows the cast role's name (cast.<role>.name) when the story gives one; the player keeps the game name
    el.actors.innerHTML = (st.actors || []).map((a) => {
      const shown = a.player ? a.name : (window.VN && VN.tabName ? VN.tabName(a, ++partnerNo) : a.name);
      return `<div class="meter${a.player ? " me" : ""}"><div class="nm"><span>${esc(shown || (a.player ? "You" : "Partner"))}</span>` +
      `${a.climaxes ? `<span class="n">${a.climaxes | 0}</span>` : ""}</div>` +
      `<span class="bar"><i style="width:${Math.max(0, Math.min(100, a.excitement | 0))}%"></i></span></div>`;
    }).join("");

    // a seated watch: the player's own meter, and what the camera shows
    const seat = watch && st.seat && st.seat.bound ? st.seat : null;
    if (seat) {
      el.actors.innerHTML += `<div class="meter me seat"><div class="nm"><span>${esc(I18n.uiWord("youSeated"))}</span>` +
        `${seat.climaxes ? `<span class="n">${seat.climaxes | 0}</span>` : ""}</div>` +
        `<span class="bar"><i style="width:${Math.max(0, Math.min(100, seat.excitement | 0))}%"></i></span></div>`;
    }
    renderFocus(seat);
    renderView(st);

    renderChoices();
    note(st);
  };

  function keyName(code) { return String(code || "").replace(/^Key|^Digit/, ""); }
  function renderFocus(seat) {
    el.focus.hidden = !seat;
    if (!seat) return;
    const onSeat = seat.focus === "seat";
    const label = onSeat ? "Look at: yourself" : "Look at: the scene";
    const title = (onSeat ? "The camera shows you. Click to look at the scene" : "The camera shows the scene. Click to look at yourself") +
      " (" + keyName(set.focusKey) + ")";
    if (el.focus.title !== title) { el.focus.title = title; el.focus.setAttribute("aria-label", label); el.focus.dataset.label = onSeat ? "Yourself" : "Scene"; }
    el.focus.setAttribute("aria-pressed", String(onSeat));
  }
  function toggleFocus() {
    const call = window.Director && Director.toggleFocus();
    if (call) call.catch((e) => toast(e.message || String(e)));
  }
  el.focus.onclick = toggleFocus;

  // ---------------------------------------------------------------- the camera selector (a player scene)
  let viewWanted = null, viewTries = 0, viewRetryAt = 0;
  const viewsOf = (st) => (st && st.active && !st.watch && Array.isArray(st.views) ? st.views : []);
  function viewLabel(v) { return !v || v.id === "cinematic" ? "Cinematic" : (v.player ? "Your eyes" : (v.name || "Actor") + "'s eyes"); }
  function setView(id) {
    return Bridge.call("view", { to: id }).catch((e) => { toast(e.message || String(e)); });
  }
  function renderView(st) {
    const views = viewsOf(st);
    el.view.hidden = views.length < 2;
    if (el.view.hidden) return;
    const cur = views.find((v) => v.id === st.view) || views[0];
    const next = views[(views.indexOf(cur) + 1) % views.length];
    const label = viewLabel(cur);
    const title = "Camera: " + label + ". Click for " + viewLabel(next) + " (" + keyName(set.viewKey) + ")";
    if (el.view.title !== title) { el.view.title = title; el.view.setAttribute("aria-label", "Camera: " + label); el.view.dataset.label = label; }
    el.view.setAttribute("aria-pressed", String(cur.id !== "cinematic"));
    // the player's choice holds for the scene: asked for again when the game took the view away
    if (viewWanted && viewWanted !== st.view && views.some((v) => v.id === viewWanted) && viewTries < 3 && Date.now() > viewRetryAt) {
      viewTries++; viewRetryAt = Date.now() + 3000;
      setView(viewWanted);
    }
  }
  function cycleView() {
    const st = P.st, views = viewsOf(st);
    if (views.length < 2) return;
    const cur = views.find((v) => v.id === st.view) || views[0];
    const next = views[(views.indexOf(cur) + 1) % views.length];
    viewWanted = next.id; viewTries = 0; viewRetryAt = Date.now() + 3000;
    setView(next.id);
  }
  el.view.onclick = cycleView;
  P.cycleView = cycleView;

  function renderTitle() {
    const D = window.Director;
    const story = P.st?.active && !P.st.test && D?.active && D.script ? (I18n.text(D.script.title) || D.name) : "";
    el.title.hidden = !story;
    el.storyName.textContent = story ? I18n.uiWord("storyPrefix") + " " + story : "";
    el.replayTag.hidden = !story || !D.isReplay() || D.ending();
    el.replayTag.textContent = el.replayTag.hidden ? "" : I18n.uiWord("replayTag");
  }

  /** the playing script's choice beat, as choices above the text box */
  function renderChoices() {
    const cs = window.Director ? Director.choices() : [];
    // the prompt: the beat's own `prompt` (a translated text), else a plain one
    const D = window.Director, beat = D && D.active && D.script && D.script.beats[D.beatId];
    const ask = cs.length ? `<div class="ask" dir="auto">${esc(beat && beat.prompt ? VN.fill(beat.prompt) : I18n.uiWord("whatDo"))}</div>` : "";
    let html = ask + cs.map((c, i) => `<button type="button" class="k" dir="auto" data-c="${i}"${P.locked ? " disabled" : ""}>${esc(VN.fill(c.text))}</button>`).join("");
    // no story playing: the stories the player may start in this scene (scripts with trigger "manual", state.offers)
    const offers = (!window.Director || !Director.active) && P.st && P.st.offers || [];
    if (!cs.length && offers.length) {
      html = `<div class="ask">Stories for this scene</div>` + offers.map((o) => `<button type="button" class="k play" dir="auto" data-play="${esc(o.id)}" title="Play this story">` +
        `<svg class="i" aria-hidden="true"><use href="#i-next"/></svg> ${esc(I18n.text(o.title, ((window.OSV_SCRIPTS || {})[o.id] || {}).language) || o.id)}</button>`).join("");
    }
    if (el.options.innerHTML !== html) el.options.innerHTML = html;
    el.options.classList.toggle("offers", !cs.length && offers.length > 0);
  }

  function note(st) {
    const id = st.test || st.script;
    const unavailable = id && window.OSV_SCRIPTS && !window.OSV_SCRIPTS[id];
    const msg = Bridge.scriptsFailed || unavailable ? "Stories failed to load. Use Reload stories in the MCM."
      : st.locked ? "OStim has locked the controls for this scene."
      : st.sequence ? "A sequence is playing; it moves by itself."
      : st.auto ? "OStim's auto mode is on; it moves the scene by itself." : "";
    el.note.textContent = msg; el.note.hidden = !msg;
  }

  el.options.addEventListener("click", (e) => {
    const p = e.target.closest("[data-play]");
    if (p) { act("play", { script: p.dataset.play }); return; }
    const c = e.target.closest("[data-c]");
    if (c && !P.locked) Director.choose(c.dataset.c | 0);
  });
  function navigate(o) { remember(P.st && P.st.sceneId); return act("navigate", { sceneId: o.sceneId }); }
  function remember(id) { if (!id) return; P.recent = [id].concat(P.recent.filter((x) => x !== id)).slice(0, 4); }

  function setSpeed(v) { return act("speed", { value: v }); }
  el.slower.onclick = () => P.st && setSpeed((P.st.speed | 0) - 1);
  el.faster.onclick = () => P.st && setSpeed((P.st.speed | 0) + 1);

  // ---------------------------------------------------------------- director without a script
  /** can the Director move this scene on by itself (no script) */
  P.canStep = function () {
    const st = P.st;
    return !P.locked && !!st && st.active && !st.transition && !st.locked && !st.sequence && !st.auto;
  };
  /** one step: speed up, or at the top speed move to a next scene it hasn't just played */
  P.directorStep = function () {
    const st = P.st;
    if (!P.canStep()) return;
    if ((st.speed | 0) < (st.maxSpeed | 0)) { setSpeed((st.speed | 0) + 1).catch(() => {}); return; }
    const opts = (st.options || []).filter((o) => !o.transition);
    const fresh = opts.filter((o) => !P.recent.includes(o.dest || o.sceneId));
    const pool = fresh.length ? fresh : opts.length ? opts : st.options || [];
    if (pool.length) navigate(pool[Math.floor(Math.random() * pool.length)]).catch(() => {});
  };

  // ---------------------------------------------------------------- the rest
  el.camera.onclick = () => act("cursor", { on: false }).catch(() => {});
  el.stop.onclick = () => {
    if (!el.stop.classList.contains("armed")) {
      const watch = !!(P.st && P.st.watch);
      el.stop.classList.add("armed"); el.stop.title = watch ? "Click again to leave; they carry on" : "Click again to end the scene";
      clearTimeout(stopArmT); stopArmT = setTimeout(() => { el.stop.classList.remove("armed"); el.stop.title = watch ? "Leave the scene" : "End the scene"; }, 3000);
      return;
    }
    clearTimeout(stopArmT); el.stop.classList.remove("armed");
    // a watch story: the watcher slips away and the NPCs carry on (the DLL gives OStim's auto mode back)
    const watch = !!(P.st && P.st.watch), name = window.Director && Director.name, beat = window.Director && Director.beatId;
    if (window.Director) Director.stop();
    act(watch ? "leave" : "stop", watch ? { script: name, beat } : undefined).catch(() => {});
  };

  /** one or the other: this overlay, or OStim's own interface (Prism and its meters) */
  function setOStimUi(on) {
    if (on && P.st && P.st.watch) return;
    if (on) window.ReviewNotes?.close(true, true);
    document.body.classList.toggle("hidden", on); el.show.hidden = !on;
    Bridge.call("ostimui", { on }).catch(() => {});
    try { if (window.parent !== window) window.parent.postMessage({ osv: "ostimui", on }, "*"); } catch (e) { /* dev harness only */ }
  }
  el.hide.onclick = () => setOStimUi(true);
  el.show.onclick = () => setOStimUi(false);
  P.setHidden = setOStimUi;

  /** dev test progress: shows the test row and locks speed, modes and choices (End still works) */
  P.progress = function (show, text) {
    P.locked = !!show;
    el.top.classList.toggle("locked", P.locked);
    el.test.textContent = show ? "Test " + (text || "") : "";
    el.test.hidden = !show;
    if (P.st) P.render(P.st);
  };
  P.lock = P.progress;

  // ---------------------------------------------------------------- settings (kept by the DLL, shared with the MCM)
  // OStimVN.dll keeps them (op "settings"; Settings.cpp) and saves them where the MCM's "Overlay" page reads them; an MCM
  // change arrives as the event "settings". Outside the game (the browser mock, the studio) the page's storage keeps them.
  const SET_KEY = "osv.settings";
  // labels: true / false, or null = shown for the first scenes (starts counts them)
  const set = P.settings = { portraits: true, psize: 55, size: "m", textBg: true, offerReplay: true, lang: "auto", labels: null, starts: 0, cursorKeyName: "", reviewNotes: false, reviewKey: "KeyN", focusKey: "KeyV", viewKey: "KeyC" };
  const KEYS = ["portraits", "psize", "size", "textBg", "offerReplay", "lang", "labels", "starts", "reviewNotes", "reviewKey", "focusKey", "viewKey"];
  const FIRST_SCENES = 3;
  const labelsOn = () => set.labels == null ? set.starts <= FIRST_SCENES : !!set.labels;
  const local = () => !Bridge.inGame() || Bridge.studio;
  function readLocal() { try { return JSON.parse(localStorage.getItem(SET_KEY) || "{}"); } catch (e) { return {}; } }
  function writeLocal() { try { localStorage.setItem(SET_KEY, JSON.stringify(Object.fromEntries(KEYS.map((k) => [k, set[k]])))); } catch (e) { /* no storage */ } }
  if (local()) Object.assign(set, readLocal());
  /** settings from the DLL (its answer, or an MCM change) */
  function take(s) {
    if (!s || typeof s !== "object") return;
    KEYS.concat("cursorKeyName").forEach((k) => { if (k in s) set[k] = s[k]; });
    applySettings();
  }
  P.takeSettings = take;
  // Persist before enabling review calls. The same reply refreshes the setting after a failed write.
  P.setReview = (patch) => Bridge.call("settings", { set: patch }).then(take).catch(async (e) => {
    try { take(await Bridge.call("settings")); } catch (_) { applySettings(); }
    throw e;
  });
  /** the player changed some here: show them now, keep them (the DLL answers with all of them) */
  function change(patch) {
    Object.assign(set, patch);
    applySettings();
    if (local() && !Bridge.mock) { writeLocal(); return; }
    Bridge.call("settings", { set: patch }).then(take).catch((e) => { Bridge.log("settings: " + e.message, "error"); writeLocal(); });
  }
  Bridge.on("settings", take);
  Bridge.on("bridgeReady", () => { if (!local() || Bridge.mock) Bridge.call("settings").then(take).catch(() => {}); });
  /** the story the language list is about: the one playing, else the one played last; none known -> no colours */
  function languageStory() {
    const D = window.Director;
    return (D && D.active && D.script) || (D && D.lastScript && (window.OSV_SCRIPTS || {})[D.lastScript]) || null;
  }
  /** the Settings texts in the UI language */
  function renderUiText() {
    document.querySelectorAll("#pSetPanel [data-ui]").forEach((n) => { const t = I18n.uiWord(n.dataset.ui); if (n.textContent !== t) n.textContent = t; });
    document.querySelectorAll("#pSetPanel [data-ui-aria]").forEach((n) => n.setAttribute("aria-label", I18n.uiWord(n.dataset.uiAria)));
  }
  let languageMarkup = "";
  function renderLanguages() {
    const story = languageStory();
    const mark = (ok) => !story ? "unknown" : ok ? "available" : "fallback";
    const hint = (st) => st === "available" ? "This story has this language" : st === "fallback" ? "This story has no text in this language: it shows its main language or English" : "";
    const btn = (code, name, st, extra) => `<button type="button" class="k" data-lang="${esc(code)}"${st ? ` data-story-lang="${st}"` : ""} title="${esc(hint(st) || extra)}"${hint(st) ? ` aria-description="${esc(hint(st))}"` : ""}>${esc(name)}</button>`;
    const autoSt = mark(story && I18n.autoAvailable(story));
    const markup = btn("auto", I18n.uiWord("langAuto"), autoSt, "The game's language") +
      I18n.languages(story).map((l) => btn(l.code, l.name, mark(l.available), "")).join("");
    if (markup !== languageMarkup) {
      $("setLang").innerHTML = markup;
      languageMarkup = markup;
    }
    $("setLang").querySelectorAll("[data-lang]").forEach((b) => b.setAttribute("aria-pressed", String(b.dataset.lang === set.lang)));
  }
  Bridge.on("scriptsFailed", () => { if (P.st?.active) note(P.st); });
  Bridge.on("scripts", (scripts) => {
    if (!scripts) return; // the bridge will emit the loaded scripts after a reload
    if (P.st?.active) note(P.st);
    renderLanguages();
    if (window.VN && VN.refresh) { VN.refresh(); renderChoices(); }
  });
  function applySettings() {
    document.body.classList.toggle("no-portraits", !set.portraits);
    document.body.classList.toggle("text-bg", !!set.textBg);
    document.body.classList.toggle("text-s", set.size === "s");
    document.body.classList.toggle("text-l", set.size === "l");
    $("setPortraits").checked = set.portraits;
    $("setPSize").value = set.psize;
    document.body.style.setProperty("--psize", set.psize);
    if (window.VN && VN.layoutStage) VN.layoutStage();
    $("setTextBg").checked = !!set.textBg;
    el.top.classList.toggle("labels", labelsOn());
    $("setLabels").checked = labelsOn();
    document.querySelectorAll("[data-size]").forEach((b) => b.setAttribute("aria-pressed", String(b.dataset.size === set.size)));
    I18n.set(set.lang);
    window.ReviewNotes?.settingsChanged();
    $("setOfferReplay").checked = set.offerReplay;
    $("setOfferReplayLabel").textContent = I18n.uiWord("offerReplay");
    renderUiText();
    renderTitle();
    renderLanguages();
    const look = set.cursorKeyName ? `Look around: give the mouse back to the camera (${set.cursorKeyName} or Esc; ${set.cursorKeyName} again for the cursor)` : "Look around: give the mouse back to the camera (Esc)";
    if (el.camera.title !== look) el.camera.title = look;
    if (!focusBinding) el.focusKey.textContent = keyName(set.focusKey);
    if (!viewBinding) el.viewKey.textContent = keyName(set.viewKey);
    if (P.st && P.st.active) renderView(P.st);
    if (P.st) renderFocus(P.st.watch && P.st.seat && P.st.seat.bound ? P.st.seat : null);
    if (window.VN && VN.refresh) { VN.refresh(); renderChoices(); }
  }
  // the focus key: a letter or a digit, picked by pressing it (Esc keeps the old one)
  let focusBinding = false, viewBinding = false;
  el.viewKey.onclick = () => { viewBinding = true; el.viewKey.textContent = "Press a key"; };
  el.viewKey.addEventListener("blur", () => { if (viewBinding) { viewBinding = false; el.viewKey.textContent = keyName(set.viewKey); } });
  el.focusKey.onclick = () => { focusBinding = true; el.focusKey.textContent = "Press a key"; };
  el.focusKey.addEventListener("blur", () => { if (focusBinding) { focusBinding = false; el.focusKey.textContent = keyName(set.focusKey); } });
  document.addEventListener("keydown", (e) => {
    if (e.isComposing || e.repeat || e.altKey || e.ctrlKey || e.metaKey) return;
    if (viewBinding) {
      if (/^(Key[A-Z]|Digit[0-9])$/.test(e.code) && e.code !== set.reviewKey && e.code !== set.focusKey) { viewBinding = false; change({ viewKey: e.code }); }
      else if (e.key === "Escape") { viewBinding = false; el.viewKey.textContent = keyName(set.viewKey); }
      else return;
      e.preventDefault(); e.stopPropagation();
      return;
    }
    if (focusBinding) {
      if (/^(Key[A-Z]|Digit[0-9])$/.test(e.code) && e.code !== set.reviewKey) { focusBinding = false; change({ focusKey: e.code }); }
      else if (e.key === "Escape") { focusBinding = false; el.focusKey.textContent = keyName(set.focusKey); }
      else return;
      e.preventDefault(); e.stopPropagation();
      return;
    }
    if (e.shiftKey || e.target.closest?.("input, textarea, [contenteditable]")) return;
    if (storyKey(e.code)) e.preventDefault();
  });
  // the camera key and the focus key, from the page's keyboard or from the game's input (the DLL's "key" event: the page
  // has no keyboard while the cursor is off). One press reaches both when the page has the cursor: it acts once.
  const keyAt = {};
  function storyKey(code) {
    const now = Date.now();
    if (code !== set.viewKey && code !== set.focusKey) return false;
    if (now - (keyAt[code] || 0) < 400) return true;
    if (code === set.viewKey && !el.view.hidden) { keyAt[code] = now; cycleView(); return true; }
    if (code === set.focusKey && !el.focus.hidden) { keyAt[code] = now; toggleFocus(); return true; }
    return false;
  }
  Bridge.on("key", (d) => {
    if (focusBinding || viewBinding || !d || typeof d.code !== "string") return;
    if (document.activeElement?.closest?.("input, textarea, [contenteditable]")) return;
    storyKey(d.code);
  });
  $("setPortraits").onchange = (e) => change({ portraits: e.target.checked });
  $("setOfferReplay").onchange = (e) => change({ offerReplay: e.target.checked });
  $("setTextBg").onchange = (e) => change({ textBg: e.target.checked });
  $("setLabels").onchange = (e) => change({ labels: e.target.checked });
  // the slider: drawn while it moves, kept when it is let go
  $("setPSize").oninput = (e) => { set.psize = +e.target.value; applySettings(); };
  $("setPSize").onchange = (e) => change({ psize: +e.target.value });
  document.querySelectorAll("[data-size]").forEach((b) => { b.onclick = () => change({ size: b.dataset.size }); });
  $("setLang").onclick = (e) => { const b = e.target.closest("[data-lang]"); if (b) change({ lang: b.dataset.lang }); };
  const setBtn = $("pSettings"), setPanel = $("pSetPanel");
  setBtn.onclick = () => { $("setOfferReplayLabel").textContent = I18n.uiWord("offerReplay"); renderUiText(); renderLanguages(); setPanel.hidden = !setPanel.hidden; setBtn.setAttribute("aria-expanded", String(!setPanel.hidden)); };
  // close on a click outside; the click's path is checked, since a click inside may redraw (and detach) its target
  document.addEventListener("click", (e) => {
    const path = e.composedPath ? e.composedPath() : [];
    if (!setPanel.hidden && !path.includes(setPanel) && !path.includes(setBtn)) { setPanel.hidden = true; setBtn.setAttribute("aria-expanded", "false"); }
  });
  applySettings();

  // ---------------------------------------------------------------- the Characters page (characters.html)
  // opens in the player's web browser (drag and drop works there); its Save makes the game reload portraits
  $("pCharsOpen").onclick = () => {
    setPanel.hidden = true; setBtn.setAttribute("aria-expanded", "false");
    act("open-characters").then(() => toast("The Characters page opened in your browser.")).catch(() => {});
  };

  P.end = function () { P.recent = []; };
  /** a scene started: counts the first scenes, which show the button labels */
  P.started = function () { if (set.starts <= FIRST_SCENES) change({ starts: set.starts + 1 }); };
})();
