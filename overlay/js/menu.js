/* The story menu of a quest start (docs/quests.md, "Let the player choose"): OStimVN.dll sends osv_event
   { type: "menu", data: { token, title, who, scene, items: [{ story, title }] } } when a start offers several stories
   that can play now. The page lists them, styled like a SkyUI list; the pick goes back as op "menu" { token, story }
   ("" when the menu is closed: Esc, or Cancel). Mouse, or Up / Down / Enter / Esc.
   dev/scenarios.js "story-menu" opens one in the browser mock. Without a running scene (scene: false) the rest of the overlay stays hidden behind the menu. */
(function () {
  "use strict";
  let box = null, open = null, sel = 0;

  // In game Magelight takes Escape to end UI mode; while the menu is open the page takes it (Esc = Cancel)
  function escapeCapture(on) {
    try { if (window.magelight && typeof window.magelight.send === "function") window.magelight.send("__escapecapture", on ? "1" : "0"); } catch (e) { /* older host */ }
  }
  function hide() {
    open = null;
    if (box) box.hidden = true;
    document.body.classList.remove("menu-only");
    escapeCapture(false);
  }
  function close(story) {
    if (!open) return;
    const token = open.token;
    hide();
    Bridge.call("menu", { token, story: story || "" }).catch(() => {});
  }
  function mark() {
    if (!box) return;
    box.querySelectorAll(".mn-it").forEach((b, i) => { b.classList.toggle("on", i === sel); if (i === sel) b.focus({ preventScroll: true }); });
  }
  function show(d) {
    if (!d || !Array.isArray(d.items) || !d.items.length) return;
    open = d; sel = 0;
    if (!box) {
      box = document.createElement("div");
      box.className = "story-menu";
      box.setAttribute("role", "dialog");
      document.body.append(box);
    }
    box.innerHTML = "";
    const head = document.createElement("div");
    head.className = "mn-head";
    head.textContent = d.title || "Which story do you want to play?";
    box.append(head);
    if (d.who) { const w = document.createElement("div"); w.className = "mn-who"; w.textContent = d.who; box.append(w); }
    const list = document.createElement("div");
    list.className = "mn-list";
    list.setAttribute("role", "listbox");
    d.items.forEach((it, i) => {
      const b = document.createElement("button");
      b.type = "button"; b.className = "mn-it"; b.setAttribute("role", "option");
      b.textContent = it.title || it.story;
      b.onmouseenter = () => { sel = i; mark(); };
      b.onclick = () => close(it.story);
      list.append(b);
    });
    box.append(list);
    const foot = document.createElement("div");
    foot.className = "mn-foot";
    const cancel = document.createElement("button");
    cancel.type = "button"; cancel.className = "mn-cancel"; cancel.textContent = "Cancel";
    cancel.onclick = () => close("");
    foot.append(cancel);
    box.append(foot);
    box.setAttribute("aria-label", head.textContent);
    box.hidden = false;
    document.body.classList.toggle("menu-only", d.scene === false);
    escapeCapture(true);
    mark();
  }
  document.addEventListener("keydown", (e) => {
    if (!open) return;
    const n = open.items.length;
    if (e.key === "ArrowDown") { sel = (sel + 1) % n; mark(); e.preventDefault(); }
    else if (e.key === "ArrowUp") { sel = (sel + n - 1) % n; mark(); e.preventDefault(); }
    else if (e.key === "Enter") { close(open.items[sel].story); e.preventDefault(); }
    else if (e.key === "Escape") { close(""); e.preventDefault(); }
  });
  Bridge.on("menu", show);
  // a game load drops a menu that was on screen; the DLL closes it when the cursor goes (UI mode ended)
  Bridge.on("reset", () => { if (open) hide(); });
  Bridge.on("menuClose", () => { if (open) hide(); });
  window.StoryMenu = { show, close };
})();
