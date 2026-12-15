/* The dialogue line (bottom band), read like a VN. Nothing moves by itself: a click on the line or Next goes one line
   on, Back one line back.
   - Script playing (js/director.js): the lines are the current beat's. Past the last line Next goes to the next beat;
     before the first line Back returns to the beat played before. A choice beat shows its choices after the last line.
     While the OStim scene moves to a beat, Next shows "…".
   - No script: lines from the triggers (data/lines.js) queue behind the one on screen; Next shows how many wait, and
     past the last line Next hands over to the Director, which moves the scene on one step.
   - Speakers: "player", "partner" (the first other actor), "partner2", "partner3"... (the others, in OStim's order),
     "narrator". In text, {player}, {partner}, {partner2}... and {partners} ("Lydia and Aela") are filled in.
   - Portraits (Settings): one cut-out per actor stands beside the text box (js/portraits.js): the player on the left,
     the others on the right, all facing the middle. The speaker is bright, the others are dimmed. A line's `emotion`
     sets the speaker's image and `emotions` sets specific actors' images until a later line changes them.
   - Languages (js/i18n.js): a text may be a map of language -> text; the Settings language picks one.
   - A line too long for the box (MAX_LINES lines at the current width and text size) is split into pages, at sentence
     ends where it can, else between words, else between characters (languages without spaces). Next and Back step
     through the pages first, so nothing is ever cut off and the box never grows past MAX_LINES.
   - Dev tests turn on timed paging with VN.setAuto (nobody clicks during an AI test). */
(function () {
  "use strict";
  const $ = (id) => document.getElementById(id);
  const el = { vn: $("vn"), box: $("vnBox"), name: $("vnName"), text: $("vnText"), back: $("vnBack"), next: $("vnNext"), ending: $("vnEnding"), replay: $("vnReplay"), finish: $("vnFinish"), stage: $("stage") };

  const VN = window.VN = { history: [], pos: -1, auto: false, watch: false, cast: { player: "", partners: [], ids: [], race: "" } };
  let playerActor, partnerActors = [], playerFemale;
  let castKey = "";
  const lastBeat = {};
  let autoT = 0, shownAt = 0, shownKey = "", reviewAt = null;
  let reviewQueue = [];
  let page = 0, pages = [""];   // the pages of the line on screen

  /** how long a page stays when paging is timed: about 15 characters a second, 2.5 s to 7 s */
  function readMs(l) { return Math.max(2500, Math.min(7000, 1200 + I18n.text(l && l.text).length * 65)); }
  VN.readMs = readMs;

  const list = (names) => I18n.list(names);
  // a playing script's cast: role -> slot key ("player", "partner", "partner2"...), set by the Director. A line's
  // `who` and {placeholders} may name a role ("lydia"); it resolves to the actor bound to it. A role mapped to null is
  // an optional role nobody plays in this scene: its lines are left out and {role} reads "them".
  let roles = {};
  // a cast role's display name (cast.<role>.name, a text): slot key -> text. The speaker tab and {role} / {partner}
  // show it instead of the actor's game name; a role without one (or a text empty in every language) keeps the game name
  let names = {};
  const slot = (who) => (who && roles[who]) || who;
  const absent = (who) => !!who && Object.prototype.hasOwnProperty.call(roles, who) && !roles[who];
  VN.setRoles = function (m, cast) {
    roles = m || {};
    names = {};
    for (const [r, key] of Object.entries(roles)) {
      const n = key && cast && cast[r] && cast[r].name;
      if (n != null && key !== "player") names[key] = n;
    }
    render();
    if (window.Panel && Panel.st) Panel.render(Panel.st);   // the actor tabs show the same names
  };
  /** the actor tab's name for the n-th non-player actor (1, 2...): the cast name in the language in use, else the game's name */
  VN.tabName = function (a, n) {
    const own = names[n > 1 ? "partner" + n : "partner"];
    return (own != null && I18n.text(own).trim()) || (a && a.name) || "";
  };
  /** partner number n (1, 2...): its display name, else the actor's name from the game */
  function partnerName(n) {
    const own = names[n > 1 ? "partner" + n : "partner"];
    return (own != null && I18n.text(own).trim()) || VN.cast.partners[n - 1] || "";
  }
  function speaker(who) {
    if (who === "player") return VN.watch ? I18n.word("You") : VN.cast.player || I18n.word("You");   // a watcher's thought is "You"
    const m = /^partner(\d*)$/.exec(who || "");
    if (m) return partnerName(m[1] ? +m[1] : 1);
    return "";
  }
  /** a text (string or language map) in the language in use, with the actors' names filled in */
  function fill(text) {
    return I18n.text(text)
      .replace(/\{([A-Za-z][\w-]*)\}/g, (m, r) => (!(r in roles) ? m : roles[r] ? "{" + roles[r] + "}" : I18n.word("them")))
      .replace(/\{player\}/g, VN.cast.player || I18n.word("you"))
      .replace(/\{partners\}/g, list(VN.cast.partners.map((_, i) => partnerName(i + 1))) || I18n.word("them"))
      .replace(/\{partner(\d*)\}/g, (_, i) => partnerName(i ? +i : 1) || I18n.word("them"));
  }
  VN.fill = fill;

  // ---------------------------------------------------------------- pages (a line too long for the box)
  const MAX_LINES = 3;
  const SENTENCE = /[^.!?…。！？]*(?:[.!?…。！？]+["'»”’)\]]*)?\s*/g;
  const WORD = /\s*\S+\s*/g;
  const CHAR = /[\s\S]/g;
  let measurer = null, pageKey = "", pageCache = null;
  /** split text into pages that each fit in MAX_LINES lines of the text box as it is now (width, text size) */
  function paginate(text, narrator) {
    const w = el.text.clientWidth;
    if (!w || !text) return [text];   // not laid out (the overlay is hidden): one page, measured again next time
    const cs = getComputedStyle(el.text);
    const key = w + "|" + cs.fontSize + "|" + narrator + "|" + text;
    // its own result, not render()'s `pages` (that is [""] while no line shows: a story that opens with the line the last
    // one stopped on showed an empty text box until the next line)
    if (key === pageKey && pageCache) return pageCache.slice();
    if (!measurer) { measurer = document.createElement("p"); measurer.setAttribute("aria-hidden", "true"); el.box.appendChild(measurer); }
    measurer.className = "say measure" + (narrator ? " narrator" : "");
    measurer.style.width = w + "px";
    const lh = parseFloat(cs.lineHeight) || parseFloat(cs.fontSize) * 1.4;
    // measured with the "… " / " …" a split page gets, so every page fits whether it is split or not
    const fits = (s) => { measurer.textContent = "… " + s + " …"; return measurer.offsetHeight <= lh * MAX_LINES + 2; };
    let out = [text];
    if (!fits(text)) {
      out = []; let cur = "";
      const levels = [SENTENCE, WORD, CHAR];
      const units = (s, lvl) => (s.match(levels[lvl]) || []).filter(Boolean);
      const add = (u, lvl) => {
        if (fits(cur + u)) { cur += u; return; }
        if (cur.trim()) { out.push(cur.trim()); cur = ""; }
        if (fits(u) || lvl === levels.length - 1) { cur = u.replace(/^\s+/, ""); return; }
        units(u, lvl + 1).forEach((x) => add(x, lvl + 1));
      };
      units(text, 0).forEach((u) => add(u, 0));
      if (cur.trim()) out.push(cur.trim());
      if (!out.length) out = [text];
    }
    pageKey = key;
    pageCache = out.slice();
    return out;
  }
  VN.paginate = paginate;

  // ---------------------------------------------------------------- portraits (data/portraits.js, docs/schema.md)
  let stageKey = "";
  let portraitStart = {};   // actor slot -> emotion before the first line in history
  let portraitHistory = []; // portrait state after each line, sharing unchanged states
  let emotion = portraitStart;
  VN.portraitState = () => emotion;
  function castList() {
    const you = [{ who: "player", id: "player", female: playerFemale }];
    const others = partnerActors.map((a, i) => ({ who: i ? "partner" + (i + 1) : "partner", id: a.id, female: a.female }));
    return VN.watch ? others.concat(you) : you.concat(others);   // a watch story: the watcher is not in the scene
  }
  function entryFor(a) {
    const story = scripted() ? (window.OSV_SCRIPTS[D().name] || { portraitPacks: [] }) : null;
    return a.id ? Portraits.entry(a.id, a.female, story) : null;
  }
  /** one cut-out per actor: the player on the left, the others on the right; each turned to face the middle */
  /** a figure: the portrait image, and over it the same image darkened, shown while someone else speaks (opacity would
      let the scene show through). In game the darkened copy comes from the DLL (/portraits-dim/...): Magelight draws
      neither CSS filters nor images on a canvas. In a browser (the preview) a canvas draws it. */
  const serverDim = () => location.protocol === "file:";   // in game (Magelight loads the page from disk); the preview is http
  function dimSrc(src) { return src.replace("/portraits/", "/portraits-dim/"); }
  function figureHtml(a, src, flip) {
    const dim = serverDim() && src.includes("/portraits/") ? `<img class="dim" src="${dimSrc(src)}" alt="">` : `<canvas class="dim"></canvas>`;
    return `<div class="fig${flip ? " flip" : ""}${a.watcher ? " watcher" : ""}" data-who="${a.who}" data-side="${a.side}" data-slot="${a.slot}" style="--pscale:${(+a.p.scale || 1) * (a.watcher ? 0.7 : 1)}">` +
      `<img class="lit" src="${src}" alt="" crossorigin="anonymous">${dim}</div>`;
  }
  let darkLogged = false;
  function darken(fig) {
    const img = fig.querySelector("img.lit"), c = fig.querySelector("canvas");
    if (!c) return;   // the darkened copy is an image from the DLL
    if (!darkLogged) { darkLogged = true; Bridge.log("stage: darken " + fig.dataset.who + " natural " + img.naturalWidth + "x" + img.naturalHeight + " canvas2d " + !!(c.getContext && c.getContext("2d"))); }
    if (!img.naturalWidth) return;
    try {
    c.width = img.naturalWidth; c.height = img.naturalHeight;
    const g = c.getContext("2d");
    g.clearRect(0, 0, c.width, c.height);
    g.drawImage(img, 0, 0);
    g.globalCompositeOperation = "source-atop";   // only where the figure is: keeps the cut-out's shape
    g.fillStyle = "rgba(8, 7, 6, 0.5)";
    g.fillRect(0, 0, c.width, c.height);
    g.globalCompositeOperation = "source-over";
    } catch (e) { Bridge.log("stage: darken failed: " + e.message, "error"); }
  }

  function setSrc(fig, src) {
    fig.querySelector("img.lit").setAttribute("src", src);
    const d = fig.querySelector("img.dim");
    if (d) d.setAttribute("src", dimSrc(src));
  }

  function buildStage() {
    const all = castList();
    const cast = all.map((a) => ({ ...a, p: entryFor(a) })).filter((a) => a.p && Portraits.src(a.p, emotion[a.who]));
    const key = (VN.watch ? "watch|" : "") + cast.map((a) => a.who + ":" + a.id + ":" + Portraits.src(a.p, "") + ":" + (a.p.facing || "") + ":" + (a.p.scale || 1)).join("|");
    if (key === stageKey) return;
    stageKey = key;
    const others = cast.filter((a) => a.who !== "player");
    // a watch story: the first actor on the left, the others on the right; the watcher's small figure shows only while
    // they speak (CSS .fig.watcher), outside the first actor
    const placed = VN.watch
      ? others.map((a, i) => ({ ...a, side: i ? "right" : "left", slot: i ? i - 1 : 0 }))
        .concat(cast.filter((a) => a.who === "player").map((a) => ({ ...a, side: "left", slot: 1, watcher: true })))
      : cast.filter((a) => a.who === "player").map((a) => ({ ...a, side: "left", slot: 0 }))
        .concat(others.map((a, i) => ({ ...a, side: "right", slot: i })));
    el.stage.innerHTML = placed.map((a) => {
      const facing = a.p.facing === "right" ? "right" : "left";
      const flip = (a.side === "left") === (facing === "left");   // turn toward the middle
      return figureHtml(a, Portraits.src(a.p, emotion[a.who]), flip);
    }).join("");
    el.stage.querySelectorAll(".fig").forEach((fig) => {
      const img = fig.querySelector("img.lit");
      // a missing emotion image falls back to the default; a missing default leaves no portrait
      img.addEventListener("error", () => {
        const a = castList().find((x) => x.who === fig.dataset.who), e = a && entryFor(a);
        const fallback = e ? Portraits.src(e, "") : "";
        if (fallback && img.getAttribute("src") !== fallback) setSrc(fig, fallback); else fig.remove();
      });
      img.addEventListener("load", () => { darken(fig); layoutStage(); });
    });
    layoutStage();
  }

  /** place each figure beside the text box, not behind it: its inner edge on the box's edge, the player left of the
      box and the others right of it (the nearest first). The figure is taken as the middle 60% of its image. A figure
      too big for the space at the screen edge keeps to the edge and reaches behind the box. */
  function layoutStage() {
    const box = document.getElementById("vnDlg").getBoundingClientRect();
    const W = window.innerWidth;
    const figs = Array.from(el.stage.querySelectorAll(".fig"));
    figs.forEach((f) => {
      const img = f.querySelector("img.lit");
      const h = img.getBoundingClientRect().height || 0;
      const ratio = img.naturalWidth && img.naturalHeight ? img.naturalWidth / img.naturalHeight : 1;
      f._half = 0.3 * h * ratio;   // half the figure's width
    });
    const left = figs.filter((f) => f.dataset.side === "left");
    const right = figs.filter((f) => f.dataset.side === "right").sort((a, b) => a.dataset.slot - b.dataset.slot);
    // Nearest-to-the-box first. Each figure wants its inner edge on the previous one's outer edge; one that would run
    // past the screen edge is held at the edge (an edge figure may lose a fifth of itself), and the ones inside it are
    // pushed back toward the box (behind it) so that no two figures overlap.
    const place = (list, start, dir) => {
      let x = start;
      const cx = list.map((f) => { const c = dir < 0 ? Math.max(f._half * 0.8, x - f._half) : Math.min(W - f._half * 0.8, x + f._half); x = c + dir * f._half; return c; });
      for (let i = list.length - 2; i >= 0; i--) {
        const gap = (list[i]._half + list[i + 1]._half) * 1.15;
        cx[i] = dir < 0 ? Math.max(cx[i], cx[i + 1] + gap) : Math.min(cx[i], cx[i + 1] - gap);
      }
      list.forEach((f, i) => { f.style.left = cx[i] + "px"; });
    };
    place(left, box.left, -1);
    place(right, box.right, 1);
  }
  VN.layoutStage = layoutStage;
  window.addEventListener("resize", () => { layoutStage(); render(); });   // pages depend on the box's width
  function portraitSlot(who) {
    const partner = /^partner(\d+)$/.exec(who);
    return partner ? (+partner[1] === 1 ? "partner" : "partner" + Number(partner[1])) : who;
  }

  /** Compute the next portrait state without modifying earlier lines or saved beats. */
  function linePortraits(before, line, actors) {
    if (!line) return before;
    let state = before;
    function setEmotion(target, value) {
      if (!actors.has(target) || typeof value !== "string" || !value) return;
      const next = value === "default" ? "" : value;
      if (state[target] === next) return;
      if (state === before) state = { ...before };
      state[target] = next;
    }
    const changes = line.emotions;
    if (changes && typeof changes === "object" && !Array.isArray(changes)) {
      for (const [actor, value] of Object.entries(changes)) {
        if (!absent(actor)) setEmotion(portraitSlot(slot(actor)), value);
      }
    }
    // The speaker's own emotion wins even when the map uses a different key for the same actor.
    setEmotion(portraitSlot(slot(line.who || "narrator")), line.emotion);
    return state;
  }

  function appendPortraitHistory(lines) {
    const actors = new Set(castList().map((a) => a.who));
    let state = portraitHistory[portraitHistory.length - 1] || portraitStart;
    for (const line of lines) {
      state = linePortraits(state, line, actors);
      portraitHistory.push(state);
    }
  }

  function speaking(who) {
    const state = portraitHistory[VN.pos] || portraitStart;
    if (state !== emotion) {
      emotion = state;
      // A portrait without a default image can enter or leave the stage when its emotion changes.
      buildStage();
    }
    const byWho = new Map(castList().map((a) => [a.who, a]));
    const speakerSlot = portraitSlot(who);
    el.stage.querySelectorAll(".fig").forEach((fig) => {
      fig.classList.toggle("speaking", fig.dataset.who === speakerSlot);
      const img = fig.querySelector("img.lit");
      const a = byWho.get(fig.dataset.who), e = a && entryFor(a);
      const src = e ? Portraits.src(e, emotion[fig.dataset.who]) : "";
      if (!src) fig.remove();
      else if (img.getAttribute("src") !== src) setSrc(fig, src);   // its load redraws the darkened copy
    });
  }
  VN.refreshStage = function () { stageKey = ""; buildStage(); render(); };


  const D = () => window.Director;
  function scripted() { return !!D() && D().active; }

  let lastLine = null;   // the line whose expression was played
  function render() {
    const l = VN.history[VN.pos];
    const who = l ? slot(l.who || "narrator") : "";
    const ending = !!D()?.ending();
    el.vn.classList.toggle("ending", ending);
    pages = l ? paginate(fill(l.text), who === "narrator") : [""];
    page = Math.max(0, Math.min(pages.length - 1, page));
    const key = VN.pos + ":" + page;
    if (key !== shownKey) { shownKey = key; shownAt = Date.now(); }
    const morePages = page < pages.length - 1;
    const newer = VN.history.length - 1 - VN.pos;
    const busy = !!D() && D().busy();
    const atEnd = newer <= 0 && !morePages;
    const fwd = atEnd && !!D() && D().canForward();
    el.ending.hidden = !ending;
    el.ending.textContent = ending ? I18n.uiWord("storyEnd") : "";
    el.next.hidden = ending && atEnd;
    el.finish.hidden = !el.next.hidden;
    el.finish.disabled = !fwd;
    el.finish.textContent = ending ? I18n.uiWord(D().continues() ? "continueStory" : "finish") : "";
    el.replay.hidden = !el.next.hidden || !D().canReplay();
    el.replay.disabled = !fwd;
    el.replay.textContent = el.replay.hidden ? "" : I18n.uiWord("replay");
    const bk = VN.pos <= 0 && page === 0 && scripted() && D().canBack();
    el.vn.classList.toggle("empty", !l && !busy && !(scripted() && (fwd || bk)));
    el.back.disabled = busy || (VN.pos <= 0 && page === 0 && !bk);
    el.back.title = page > 0 || VN.pos > 0 ? "Back" : bk ? "Back to the moment before" : "";
    el.next.disabled = busy || (atEnd && !fwd);
    el.next.title = busy ? "The scene is moving" : !atEnd ? "Next" : fwd ? "Go on" : "";
    el.next.classList.toggle("moving", busy);
    el.next.classList.toggle("more", !atEnd);
    el.vn.classList.toggle("reading", !atEnd);   // choices wait until the last page of the last line is on screen
    el.text.classList.toggle("cont", page > 0);
    el.text.classList.toggle("tbc", morePages);
    if (l) {
      el.name.textContent = speaker(who);
      el.text.textContent = pages[page];
      el.text.classList.toggle("narrator", who === "narrator");
      el.text.classList.toggle("thought", VN.watch && who === "player");   // the watcher's inner voice
      speaking(who);
      if (l !== lastLine) { lastLine = l; if (l.expression && D() && D().lineShown) D().lineShown(l); }   // a line's face (js/actions.js)
    } else { el.name.textContent = ""; el.text.textContent = ""; speaking(""); }
    window.ReviewNotes?.refresh();
    schedule();
  }

  // Serve only the visible overlay and use its regular click handlers for playtest input.
  Bridge.on("playtestRequest", (request) => {
    if (typeof window.osv_playtest_reply !== "function") return;
    const answer = (value) => window.osv_playtest_reply(JSON.stringify({ request: request.request, ...value }));
    const busy = !!D()?.busy();
    const blocked = request.blocked || (window.ReviewNotes?.paused() ? "note-panel-open" : busy ? "director-busy" : "");
    if (blocked && request.action !== "read") return answer({ ok: false, reason: blocked });

    const visible = (node) => !!node && !node.hidden && node.getClientRects().length > 0 && getComputedStyle(node).visibility === "visible";
    const available = (node) => visible(node) && !node.disabled;
    const choiceInView = (button) => {
      const rect = button.getBoundingClientRect();
      const hit = document.elementFromPoint(rect.left + rect.width / 2, rect.top + rect.height / 2);
      return !!hit && button.contains(hit);
    };
    const finish = $("vnFinish");
    const forward = visible(finish) ? finish : el.next;
    const choices = blocked ? [] : [...document.querySelectorAll("#pOptions button[data-c], #vnReplay")].filter(available);
    const atEnd = VN.pos >= VN.history.length - 1 && page >= pages.length - 1;
    const beat = scripted() && D().script.beats[D().beatId];
    if (request.action === "read") {
      answer({ ok: true, open: true, speaker: visible(el.name) ? el.name.textContent : "",
        line: visible(el.text) ? el.text.textContent : "", choices: choices.map((button) => ({ text: button.textContent, visible: choiceInView(button) })),
        end: !!(beat && beat.end && atEnd && !busy), canForward: !blocked && available(forward),
        ...(blocked ? { reason: blocked } : {}) });
    } else if (request.action === "pick") {
      const matches = choices.filter((button) => button.textContent === request.text);
      const ordinal = request.ordinal;
      if (ordinal !== undefined && (!Number.isInteger(ordinal) || ordinal < 1))
        return answer({ ok: false, reason: "invalid-choice-ordinal" });
      if (!matches.length) return answer({ ok: false, reason: "choice-not-visible" });
      if (ordinal === undefined && matches.length > 1) return answer({ ok: false, reason: "ambiguous-choice" });
      const selected = matches[(ordinal ?? 1) - 1];
      if (!selected) return answer({ ok: false, reason: "choice-ordinal-out-of-range" });
      selected.scrollIntoView({ block: "nearest", inline: "nearest" });
      if (!choiceInView(selected)) return answer({ ok: false, reason: "choice-not-visible" });
      selected.click();
      answer({ ok: true, choice: request.text, ...(ordinal === undefined ? {} : { ordinal }) });
    } else if (request.action === "forward") {
      if (!available(forward)) return answer({ ok: false, reason: "next-not-visible" });
      forward.click();
      answer({ ok: true });
    } else if (request.action === "view") {
      // the camera selector's button (panel.js): the next view, as a click on it
      const view = $("pView");
      if (!available(view)) return answer({ ok: false, reason: "camera-button-not-visible" });
      view.click();
      answer({ ok: true, camera: view.dataset.label || "" });
    }
  });

  function schedule() {
    clearTimeout(autoT); autoT = 0;
    const l = VN.history[VN.pos];
    const more = page < pages.length - 1 || VN.pos < VN.history.length - 1;
    if (VN.auto && l && more && reviewAt === null) autoT = setTimeout(() => step(1), Math.max(0, readMs({ text: pages[page] }) - (Date.now() - shownAt)));
  }

  function step(d) {
    if (window.ReviewNotes?.paused() || (D() && D().busy())) return;
    if (VN.history[VN.pos] && page + d >= 0 && page + d < pages.length) { page += d; render(); return; }
    const p = VN.pos + d;
    if (p >= VN.history.length) { if (D() && D().canForward()) D().forward(); return; }
    if (p < 0) { if (scripted() && D().canBack()) D().back(); return; }
    VN.pos = p;
    page = d < 0 ? Infinity : 0;   // back: the previous line's last page
    render();
  }

  /** a beat's lines (Director): from the first line, or from the last when walking back */
  VN.load = function (lines, atEnd, before = emotion) {
    lastLine = null;
    VN.history = (lines || []).filter((l) => !(l && absent(l.who)));   // an absent optional role's lines
    portraitStart = before;
    portraitHistory = [];
    appendPortraitHistory(VN.history);
    VN.pos = VN.history.length ? (atEnd ? VN.history.length - 1 : 0) : -1;
    page = atEnd ? Infinity : 0;
    shownKey = "";
    render();
  };

  /** queue lines after what is on screen (triggers). If the player is on the newest line, the first new line shows at
      once; if they are still reading (or went back), the new lines wait behind Next */
  VN.say = function (lines) {
    if (!lines || !lines.length) return;
    if (reviewAt !== null) {
      for (const line of lines) reviewQueue.push(line);
      return;
    }
    const caughtUp = VN.pos >= VN.history.length - 1;
    const first = VN.history.length;
    lines.forEach((l) => VN.history.push(l));
    appendPortraitHistory(lines);
    if (caughtUp && page >= pages.length - 1) { VN.pos = first; page = 0; }
    if (VN.history.length > 300) {
      const cut = VN.history.length - 300;
      portraitStart = portraitHistory[cut - 1];
      portraitHistory.splice(0, cut);
      VN.history.splice(0, cut);
      VN.pos = Math.max(0, VN.pos - cut);
      shownKey = VN.pos + ":" + page;
    }
    render();
  };

  /** queue one beat of a trigger kind (see data/lines.js) */
  VN.trigger = function (kind) {
    // only beats whose speakers are in the scene: with the player alone (a solo scene) no partner line plays, nameless
    const here = (l) => { const m = /^partner(\d*)$/.exec((l && l.who) || ""); return !m || (m[1] ? +m[1] : 1) <= VN.cast.partners.length; };
    const all = (window.OSV_LINES && window.OSV_LINES.triggers && window.OSV_LINES.triggers[kind]) || [];
    const beats = all.filter((b) => [].concat(b).every(here));
    if (!beats.length) return;
    let i = Math.floor(Math.random() * beats.length);
    if (beats.length > 1 && i === lastBeat[kind]) i = (i + 1) % beats.length;
    lastBeat[kind] = i;
    window.ReviewNotes?.trigger(kind, all, beats[i]);
    VN.say(beats[i]);
  };

  /** the newest line is on screen and has been up long enough to read (a beat with no lines counts as read) */
  VN.caughtUp = function () {
    if (!VN.history.length) return true;
    return VN.pos >= VN.history.length - 1 && page >= pages.length - 1 && (reviewAt ?? Date.now()) - shownAt >= readMs({ text: pages[page] });
  };

  VN.setCast = function (st) {
    const actors = (st && st.actors) || [];
    const watch = !!(st && st.watch);
    if (watch !== VN.watch) { VN.watch = watch; stageKey = ""; castKey = ""; document.body.classList.toggle("watch", watch); }
    playerActor = actors.find((a) => a.player);
    partnerActors = actors.filter((a) => !a.player);
    // the player's own sex: a watcher is not among the scene's actors, and without it any pack matched (a female
    // portrait for a male watcher in 07b)
    const ownSex = st && st.player && st.player.female;
    playerFemale = typeof ownSex === "boolean" ? ownSex : playerActor ? playerActor.female : undefined;
    VN.cast.player = (playerActor && playerActor.name) || (st && st.player && st.player.name) || "";
    VN.cast.partners = partnerActors.map((a) => a.name || "");
    VN.cast.ids = partnerActors.map((a) => a.id || "");
    VN.cast.race = (st && st.player && st.player.race) || "";
    if (st && st.lang) I18n.setGame(st.lang);
    // portraits come from the local web server, per character id (js/portraits.js)
    const key = ["player"].concat(VN.cast.ids).join("|");
    if (key !== castKey) { castKey = key; Portraits.load(["player"].concat(VN.cast.ids), VN.cast.race); }
    buildStage();
  };

  VN.pauseReview = function () {
    if (reviewAt === null) reviewAt = Date.now();
    schedule();
  };

  VN.resumeReview = function (deliver) {
    if (reviewAt === null) return 0;
    const elapsed = Date.now() - reviewAt;
    shownAt += elapsed;
    reviewAt = null;
    const waiting = reviewQueue;
    reviewQueue = [];
    if (deliver && waiting.length) VN.say(waiting);
    else schedule();
    return elapsed;
  };

  VN.refresh = function () { render(); };
  VN.reset = function () { VN.load([], false, {}); };
  VN.setAuto = function (on) { VN.auto = !!on; schedule(); };
  VN.atEnd = () => VN.pos >= VN.history.length - 1 && page >= pages.length - 1;

  // Console automation reads the same resolved line, pagination and portrait state as the renderer.
  VN.testState = function (busy) {
    const line = busy ? null : VN.history[VN.pos];
    return {
      lineIndex: line ? VN.pos : null,
      lineCount: busy ? 0 : VN.history.length,
      speaker: line ? el.name.textContent || null : null,
      speakerSlot: line ? portraitSlot(slot(line.who || "narrator")) : null,
      text: line ? fill(line.text) : null,
      pageIndex: line ? page : null,
      pageCount: line ? pages.length : 0,
      pageText: line ? el.text.textContent : null,
      actors: castList().map((a) => ({
        slot: a.who, id: a.id, name: speaker(a.who),
        emotion: emotion[a.who] || "default",
      })),
    };
  };

  VN.testNext = function () {
    if (!VN.history[VN.pos]) return { ok: false, reason: "no-line" };
    if (VN.pos < VN.history.length - 1) {
      VN.show(VN.pos + 1);
      return { ok: true, advanced: true };
    }
    if (VN.atEnd()) return { ok: false, reason: "last-line" };
    // Finish pagination on a long final line so choices become visible without leaving the beat.
    page = pages.length - 1;
    render();
    return { ok: true, advanced: false, pageAdvanced: true };
  };

  /** put line i on screen (dev scenarios) */
  VN.show = function (i) { VN.pos = Math.max(0, Math.min(VN.history.length - 1, i | 0)); page = 0; render(); };

  el.box.addEventListener("click", () => step(1));
  el.next.onclick = el.finish.onclick = () => step(1);
  el.replay.onclick = () => D().replay();
  el.back.onclick = () => step(-1);
  render();
})();
