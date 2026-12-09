/* The Characters page (characters.html): the game's characters and the installed portrait packs (docs/packs.md).
   Characters tab: search, near you; per character: shown, facing, size, which pack it uses, and that pack's images
   (Upload / Remove in packs of the player's own; mod packs are read-only).
   Packs tab: every pack, on/off, order, and new packs of the player's own.
   Data from the local web server (js/api.js). In game it runs inside the overlay (an iframe) and tells it when
   portraits change (postMessage). */
(function () {
  "use strict";
  const $ = (id) => document.getElementById(id);
  const esc = (s) => String(s == null ? "" : s).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c]));
  const STD = (window.OSV_PORTRAITS && window.OSV_PORTRAITS.emotions) || ["happy", "sad", "angry", "shy", "surprised", "aroused", "pleasure"];
  let tab = "chars", current = null, settings = { characters: {}, packOrder: [], disabled: [] }, have = [], allPacks = [];
  let viewing = "", extra = [], searchT = 0, shown = {};

  function status(msg, bad) { $("status").textContent = msg || ""; $("status").classList.toggle("bad", !!bad); }
  // edits are written at once; Save makes the running game reload portraits (POST /api/apply)
  let dirty = false;
  /** the game is not running (or its web server is off) */
  function noGame(e) { return "Can't reach the game. Start Skyrim with OStim VN, then reload this page. (" + e.message + ")"; }
  function changed() { dirty = true; $("save").disabled = false; $("save").textContent = "Show in game"; }
  $("save").onclick = async () => {
    try { await Api.apply(); dirty = false; $("save").disabled = true; $("save").textContent = "Shown in game"; status("The game uses your changes now."); }
    catch (e) { status("The game did not answer: " + e.message, true); }
  };
  window.addEventListener("beforeunload", (e) => { if (dirty) { e.preventDefault(); e.returnValue = ""; } });
  async function loadSettings() {
    const [s, p] = await Promise.all([Api.settings(true), Api.packs()]);
    settings = { characters: {}, packOrder: [], disabled: [], ...(s || {}) };
    allPacks = Array.isArray(p) ? p : [];
  }

  // ---------------------------------------------------------------- the character lists
  function row(c) {
    const meta = c.id === "player" ? "Main character" : [c.race, c.plugin].filter(Boolean).join(", ");
    return `<button type="button" class="row${current && current.id === c.id ? " on" : ""}" data-id="${esc(c.id)}">` +
      `<span class="n">${esc(c.name || c.id)}</span><span class="m">${esc(meta)}</span></button>`;
  }
  function fill(el, list) { list.forEach((c) => { shown[c.id] = c; }); el.innerHTML = list.length ? list.map(row).join("") : `<p class="none">None</p>`; }
  async function loadNearby() {
    try { fill($("nearby"), await Api.nearby(3000)); }
    catch (e) { $("nearby").innerHTML = `<p class="none">The game is not running (${esc(e.message)}).</p>`; }
  }
  async function search() {
    const q = $("q").value.trim();
    $("resultsTitle").textContent = q ? "Matches" : "Named characters";
    try { const list = await Api.characters(q, 300); fill($("results"), list); status(list.length >= 300 ? "Showing the first 300. Search to narrow it." : ""); }
    catch (e) { $("results").innerHTML = ""; status(noGame(e), true); }
  }

  // ---------------------------------------------------------------- a character
  async function open(c) {
    tab = "chars"; setTab();
    current = c; extra = [];
    document.querySelectorAll(".row").forEach((b) => b.classList.toggle("on", b.dataset.id === c.id));
    try { await loadSettings(); have = await Api.portraits(c.id); }
    catch (e) { have = []; status(noGame(e), true); }
    const used = resolve(have).ordered.find((p) => p.eligible);
    viewing = used ? used.packId : "";
    renderChar();
  }

  /** the packs offered for this character: those that have it, then the player's own (to start one) */
  function offered() {
    const list = have.map((p) => ({ ...p, has: true }));
    allPacks.filter((p) => p.editable && !list.find((x) => x.pack === p.id)).forEach((p) => list.push({ pack: p.id, name: p.name, editable: true, images: {}, has: false }));
    if (!list.find((x) => x.pack === "user")) list.push({ pack: "user", name: "My portraits", editable: true, images: {}, has: false });
    return list;
  }

  function resolve(list, s = settings) {
    return Portraits.pick(list, s, current.id, current.female, s.playingStory);
  }

  function installedPacks() {
    return Portraits.pick(allPacks, settings).ordered.map((p) => p.pack);
  }

  function renderChar() {
    const d = $("detail");
    d.innerHTML = $("tplDetail").innerHTML;
    const s = settings.characters[current.id] || {};
    const { pack: used, reason, ordered } = resolve(offered());
    d.querySelector(".name").textContent = current.name || current.id;
    d.querySelector(".meta").textContent = current.id === "player" ? "The main character" :
      [current.race, current.female ? "female" : "male", current.plugin + " " + current.formId].filter(Boolean).join(", ");
    d.querySelector('[data-set="shown"]').checked = !s.hidden;
    const facing = s.facing || (used && used.facing) || "left";
    d.querySelectorAll("[data-facing]").forEach((b) => b.setAttribute("aria-pressed", String(facing === b.dataset.facing)));
    const scale = s.scale || (used && used.scale) || 1;
    const sc = d.querySelector('[data-set="scale"]'); sc.value = scale; sc.nextElementSibling.textContent = Math.round(scale * 100) + "%";

    d.querySelector(".pack-status").textContent = used ? used.name + " · " + reason : reason || "No matching portrait pack";
    d.querySelector(".packs-pick").innerHTML =
      `<button type="button" class="pk auto${!s.pack ? " on" : ""}" data-pick=""><span class="pn">Automatic</span></button>` +
      ordered.map(({ pack: p, disabled, reason }) => `<button type="button" class="pk${s.pack === p.pack ? " on" : ""}${viewing === p.pack ? " view" : ""}${disabled ? " off" : ""}" data-pick="${esc(p.pack)}"${disabled ? " disabled" : ""}>
        <span class="pt">${p.images.default ? `<img src="${esc(Api.url(p.images.default))}" alt="">` : ""}</span>
        <span class="pn">${esc(p.name)}${p.sex === "F" ? " (female)" : p.sex === "M" ? " (male)" : ""}</span>
        <span class="pm">${used?.pack === p.pack ? "In use" : disabled ? "Turned off" : !p.has ? "Your portraits, empty" : esc(reason)}${p.story ? " · linked by story " + esc(p.story) : ""}</span>
      </button>`).join("");

    const v = ordered.find((p) => p.packId === viewing)?.pack || null;
    d.querySelector(".images-title").textContent = v ? "Images in " + v.name : "Images";
    d.querySelector(".hint").textContent = !v ? "No pack has images for this character yet. Pick one of your packs above to add some." :
      v.editable ? "PNG with a transparent background, the figure looking left. Drop a file on a card or use Upload. An emotion with no image shows the default." :
      "This pack comes from a mod and is read-only. To use your own images, pick one of your packs above.";
    d.querySelector(".add").hidden = !(v && v.editable);
    const imgs = (v && v.images) || {};
    const emotions = ["default"].concat(STD);
    Object.keys(imgs).concat(extra).forEach((k) => { if (!emotions.includes(k)) emotions.push(k); });
    d.querySelector(".cards").innerHTML = !v ? "" : emotions.map((k) => {
      const img = imgs[k];
      return `<div class="card${img ? " has" : ""}" data-emotion="${esc(k)}">
        <div class="thumb">${img ? `<img src="${esc(Api.url(img))}" alt="">` : `<span>${k === "default" ? "No image" : "Uses default"}</span>`}</div>
        <div class="cap"><span class="e">${esc(k === "default" ? "Default" : k)}</span></div>
        ${v.editable ? `<div class="acts"><label class="btn">Upload<input type="file" accept="image/png,image/webp" hidden></label>${img ? `<button type="button" class="btn rm">Remove</button>` : ""}</div>` : ""}
      </div>`;
    }).join("");
  }

  async function saveChar(patch) {
    const s = { ...(settings.characters[current.id] || {}), ...patch };
    Object.keys(s).forEach((k) => { if (s[k] === "" || s[k] === false || s[k] == null) delete s[k]; });
    try { await Api.saveSettings(current.id, s); settings.characters[current.id] = s; status("Saved."); changed(); }
    catch (e) { status("Not saved: " + e.message, true); }
    renderChar();
  }
  async function refreshHave() { have = await Api.portraits(current.id); await loadSettings(); }
  async function upload(emotion, file) {
    if (!file) return;
    if (!/image\/(png|webp)/.test(file.type)) { status("Use a PNG or WebP image.", true); return; }
    try { await Api.upload(viewing, current.id, emotion, file); await refreshHave(); status("Saved " + emotion + "."); changed(); }
    catch (e) { status("Not saved: " + e.message, true); }
    renderChar();
  }

  // ---------------------------------------------------------------- the packs
  async function openPacks() {
    tab = "packs"; setTab();
    try { await loadSettings(); } catch (e) { status(noGame(e), true); }
    renderPacks();
  }
  function renderPacks() {
    const d = $("detail");
    d.innerHTML = $("tplPacks").innerHTML;
    const off = new Set(settings.disabled || []);
    const list = installedPacks();
    const order = list.filter((p) => Portraits.canOrder(p) && settings.packOrder.includes(p.id));
    d.querySelector(".pack-list").innerHTML = list.length ? list.map((p) => {
      const i = order.indexOf(p);
      return `<div class="pack${off.has(p.id) ? " off" : ""}" data-pack="${esc(p.id)}">
        <div class="pack-main">
          <div class="pn">${esc(p.name)}</div>
          <div class="pm">${esc([p.author && "by " + p.author, p.version, (p.characters || []).length + " character" + ((p.characters || []).length === 1 ? "" : "s"), p.editable ? "yours" : "from a mod"].filter(Boolean).join(", "))}</div>
          ${p.description ? `<div class="pd">${esc(p.description)}</div>` : ""}
          ${p.story ? `<div class="pm">linked by story ${esc(p.story)}</div>` : ""}
        </div>
        <div class="pack-acts">
          <label class="opt"><input type="checkbox" data-on${off.has(p.id) ? "" : " checked"}> On</label>
          ${Portraits.canOrder(p) ? `<button type="button" class="btn" data-order>${i < 0 ? "Add to my order" : "Use automatic order"}</button>` : ""}
          ${i < 0 ? "" : `<button type="button" class="btn" data-move="-1"${i === 0 ? " disabled" : ""} title="Earlier in your order">Up</button>
          <button type="button" class="btn" data-move="1"${i === order.length - 1 ? " disabled" : ""} title="Later in your order">Down</button>`}
        </div>
      </div>`;
    }).join("") : `<p class="none">No packs installed.</p>`;
  }
  async function savePacks(patch) {
    try { await Api.savePacks(patch); Object.assign(settings, patch); status("Saved."); changed(); }
    catch (e) { status("Not saved: " + e.message, true); }
    renderPacks();
  }

  function setTab() {
    document.querySelectorAll("[data-tab]").forEach((b) => b.setAttribute("aria-selected", String(b.dataset.tab === tab)));
    document.querySelectorAll(".row").forEach((b) => b.classList.toggle("on", tab === "chars" && current && b.dataset.id === current.id));
  }

  // ---------------------------------------------------------------- events
  document.querySelector(".tabs").addEventListener("click", (e) => {
    const b = e.target.closest("[data-tab]"); if (!b) return;
    if (b.dataset.tab === "packs") openPacks(); else if (current) open(current); else { tab = "chars"; setTab(); $("detail").innerHTML = `<div class="empty intro"><p>Pick a character on the left to give them portraits: one image per emotion, a cut-out (transparent PNG or WebP) with the figure looking to the left.</p><p>Your uploads go to the <b>My portraits</b> pack, in MO2's <b>overwrite</b> folder. Cleaning overwrite deletes them: to keep them, create a mod from overwrite in MO2 (right-click overwrite, "Create Mod").</p><p>Changes are kept as you make them. <b>Show in game</b> makes the running game use them now.</p></div>`; }
  });
  $("lists").addEventListener("click", (e) => { const b = e.target.closest(".row"); if (b && shown[b.dataset.id]) open(shown[b.dataset.id]); });
  $("q").addEventListener("input", () => { clearTimeout(searchT); searchT = setTimeout(search, 200); });
  const d = $("detail");
  d.addEventListener("change", (e) => {
    const t = e.target;
    if (tab === "packs" && t.hasAttribute("data-on")) {
      const id = t.closest("[data-pack]").dataset.pack, off = new Set(settings.disabled || []);
      if (t.checked) off.delete(id); else off.add(id);
      return savePacks({ disabled: Array.from(off) });
    }
    if (t.dataset.set === "shown") saveChar({ hidden: !t.checked });
    else if (t.dataset.set === "scale") saveChar({ scale: +t.value });
    else if (t.type === "file") upload(t.closest(".card").dataset.emotion, t.files[0]);
  });
  d.addEventListener("input", (e) => { if (e.target.dataset.set === "scale") e.target.nextElementSibling.textContent = Math.round(e.target.value * 100) + "%"; });
  d.addEventListener("click", async (e) => {
    const mv = e.target.closest("[data-move]");
    if (mv) {
      const order = settings.packOrder.slice();
      const id = mv.closest("[data-pack]").dataset.pack, i = order.indexOf(id), j = i + (+mv.dataset.move);
      const installed = new Set(allPacks.filter(Portraits.canOrder).map((p) => p.id));
      let target = j;
      while (target >= 0 && target < order.length && !installed.has(order[target])) target += +mv.dataset.move;
      if (i < 0 || target < 0 || target >= order.length) return;
      [order[i], order[target]] = [order[target], order[i]];
      return savePacks({ packOrder: order });
    }
    const orderButton = e.target.closest("[data-order]");
    if (orderButton) {
      const id = orderButton.closest("[data-pack]").dataset.pack;
      const order = settings.packOrder;
      return savePacks({ packOrder: order.includes(id) ? order.filter((p) => p !== id) : [...order, id] });
    }
    const f = e.target.closest("[data-facing]");
    if (f) return saveChar({ facing: f.dataset.facing });
    const pk = e.target.closest("[data-pick]");
    if (pk) {
      const automatic = resolve(have, { ...settings, characters: {} }).pack;
      viewing = pk.dataset.pick || automatic?.pack || "";
      return saveChar({ pack: pk.dataset.pick });
    }
    if (e.target.classList.contains("rm")) {
      const k = e.target.closest(".card").dataset.emotion;
      try { await Api.remove(viewing, current.id, k); await refreshHave(); status("Removed " + k + "."); changed(); }
      catch (err) { status(err.message, true); }
      renderChar();
    }
  });
  d.addEventListener("submit", async (e) => {
    e.preventDefault();
    const inp = e.target.querySelector("input");
    if (e.target.classList.contains("new-pack")) {
      const name = inp.value.trim(); if (!name) return;
      try { const r = await Api.createPack(name); await loadSettings(); status("Created " + name + " (" + r.id + ")."); }
      catch (err) { status("Not created: " + err.message, true); }
      return renderPacks();
    }
    const k = inp.value.trim().toLowerCase().replace(/[^a-z0-9_-]/g, "");
    if (k && !extra.includes(k)) extra.push(k);
    renderChar();
  });
  d.addEventListener("dragover", (e) => { const c = e.target.closest(".card"); if (c && c.querySelector(".acts")) { e.preventDefault(); c.classList.add("drop"); } });
  d.addEventListener("dragleave", (e) => { const c = e.target.closest(".card"); if (c) c.classList.remove("drop"); });
  d.addEventListener("drop", (e) => { const c = e.target.closest(".card"); if (!c || !c.querySelector(".acts")) return; e.preventDefault(); c.classList.remove("drop"); upload(c.dataset.emotion, e.dataTransfer.files[0]); });

  // in game the overlay passes the DLL's address (?base=)
  const p = new URLSearchParams(location.search);
  if (p.get("base")) Api.setBase(p.get("base"));
  loadNearby(); search();
  if (p.get("tab") === "packs") openPacks();
  else if (p.get("id")) Api.nearby(3000).then((l) => { const c = l.find((x) => x.id === p.get("id")); if (c) open(c); }).catch(() => {});
})();
