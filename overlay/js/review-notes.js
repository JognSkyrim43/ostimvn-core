/* Local story review. Director supplies the authored route, VN supplies the line actually rendered. */
(function () {
  "use strict";
  const $ = (id) => document.getElementById(id);
  const scrim = $("reviewScrim"), marker = $("reviewMarker"), field = $("reviewText");
  const setting = $("reviewSetting"), keyButton = $("setReviewKey"), status = $("reviewStatus");
  const kinds = ["note", "delete-line", "add-after", "change-to"];
  const strings = {
    en: {
      title: "Review notes", bind: "Press a letter or number", key: "Review notes hotkey", line: "Line",
      prompt: "Prompt", choice: "Choice", note: "Note", "delete-line": "Delete this line",
      "add-after": "Add a line after this", "change-to": "Change to", edit: "Edit", remove: "Delete note",
      cancel: "Cancel", save: "Save", text: "Note text",
      required: "Enter your note or proposed text.", failed: "Could not save the note. Reopen the panel to reload.",
      loadFailed: "Could not read review notes. Reopen the panel to retry.", coverageFailed: "Could not save route coverage.",
      settingsFailed: "Could not save Review notes settings.",
    },
    ru: {
      title: "Заметки к репликам", bind: "Нажмите букву или цифру", key: "Клавиша для заметок", line: "Реплика",
      prompt: "Вопрос", choice: "Вариант", note: "Комментарий", "delete-line": "Удалить реплику",
      "add-after": "Добавить реплику после этой", "change-to": "Заменить на", edit: "Править", remove: "Удалить заметку",
      cancel: "Отмена", save: "Сохранить", text: "Текст заметки", newNote: "Новая заметка",
      required: "Введите заметку или предложенный текст.", failed: "Не удалось сохранить заметку. Откройте окно заново.",
      loadFailed: "Не удалось загрузить заметки. Откройте окно заново.", coverageFailed: "Не удалось сохранить пройденные маршруты.",
      settingsFailed: "Не удалось сохранить настройки заметок.",
    },
  };
  let panel = null, rebinding = false, run = "", route = [];
  let triggers = new WeakMap(), catalog = new Map(), visited = new Set();
  const drafts = new Map();
  const tr = (k) => (strings[I18n.lang()] || strings.en)[k];
  const enabled = () => !Bridge.studio && !!Panel.settings.reviewNotes;
  const uid = () => Date.now().toString(36) + "-" + Math.random().toString(36).slice(2) + Math.random().toString(36).slice(2);
  function escapeCapture(on) {
    try { window.magelight?.send?.("__escapecapture", on ? "1" : "0"); }
    catch (_) { /* host may be shutting down */ }
  }
  const mainLanguage = (script) => script?.language || "en";

  function resetRun() {
    close(false, true);
    run = uid();
    route = [];
    visited = new Set();
    catalog = new Map();
  }

  function visit(d, step) {
    if (!enabled()) return;
    route.push(step);
    const key = JSON.stringify(step);
    if (visited.has(key)) return;
    const thisRun = run, visits = visited;
    visits.add(key);
    Bridge.call("review-visit", { version: d.name, run, ...step }).catch(() => {
      visits.delete(key);
      if (thisRun === run && enabled()) Panel.toast(tr("coverageFailed"));
    });
  }

  function choice(d, entries, index) {
    if (!enabled()) return;
    const entry = entries[index];
    visit(d, { beat: d.beatId, choiceIndex: index, choiceKey: ReviewKey.choiceKey(entries, index, mainLanguage(d.script)),
      choiceText: VN.fill(entry.text), nextBeat: entry.next });
  }

  function trigger(kind, all, selected) {
    // Keep the source index for each queued trigger even when Review notes is enabled halfway through the scene.
    const entries = all.flat();
    for (const line of selected) triggers.set(line, { beat: kind, entries, index: entries.indexOf(line) });
  }

  function target(type, version, beat, entries, index, main) {
    const entry = entries[index], source = ReviewKey.select(entry.text, main, main);
    const displayed = ReviewKey.select(entry.text, I18n.lang(), main);
    const isLine = type === "line";
    const shownLine = VN.fill(entry.text);
    const anchor = ReviewKey.anchor(type, entries, index, main);
    return {
      label: tr(type) + (type === "choice" ? " " + (index + 1) : ""),
      version, beat, entries, index, main,
      data: {
        targetType: type,
        lineIndex: isLine ? index : null,
        lineKey: JSON.stringify([type, anchor]),
        anchor,
        speaker: isLine ? $("vnName").textContent : "",
        speakerRole: entry.who || "",
        shownLine,
        pageText: isLine ? $("vnText").textContent : null,
        language: displayed.language,
        sourceLanguage: source.language,
        sourceText: source.text,
        choiceIndex: type === "choice" ? index : null,
        choiceText: type === "choice" ? shownLine : null,
      },
    };
  }

  function targets() {
    if (!enabled() || Director.busy() || document.body.classList.contains("hidden") ||
        (!Panel.st?.active && !Director.active)) return [];
    const d = Director, line = VN.history[VN.pos];
    const out = [];
    if (d.active) {
      const b = d.script.beats[d.beatId], main = mainLanguage(d.script);
      if (!b) return out;
      const index = (b.say || []).indexOf(line);
      if (index >= 0) out.push(target("line", d.name, d.beatId, b.say, index, main));
      const choices = VN.atEnd() ? d.choices() : [];
      if (choices.length) {
        const prompt = b.prompt == null ? "What do you do?" : b.prompt;
        out.push(target("prompt", d.name, d.beatId, [{ text: prompt }], 0, b.prompt == null ? "en" : main));
        choices.forEach((c) => out.push(target("choice", d.name, d.beatId, b.choices, b.choices.indexOf(c), main)));
      }
    } else if (line && triggers.has(line)) {
      const { beat, entries, index } = triggers.get(line);
      out.push(target("line", "@triggers", beat, entries, index, "en"));
    }
    return out;
  }

  function notesAt(t) {
    return (catalog.get(t.version)?.notes || []).filter((n) => n.status === "open" && n.beat === t.beat &&
      n.targetType === t.data.targetType && ReviewKey.locate(n.targetType, t.entries, n.anchor, t.main) === t.index);
  }

  function draftKey(t) {
    return JSON.stringify([t.version, t.beat, t.data.lineKey]);
  }

  function load(version, force = false) {
    const old = catalog.get(version);
    if (old?.pending || (old && !force)) return;
    const data = { notes: old?.notes || [], pending: true, error: false };
    catalog.set(version, data);
    Bridge.call("review-list", { version }).then((notes) => {
      if (catalog.get(version) === data) data.notes = notes;
    }).catch(() => { data.error = true; }).finally(() => {
      data.pending = false;
      if (catalog.get(version) !== data) return;
      refresh();
      if (panel?.targets[panel.selected].version === version) renderList();
    });
  }

  function refresh() {
    const list = targets();
    if (list.length) load(list[0].version);
    const count = list.reduce((n, t) => n + notesAt(t).length, 0);
    marker.hidden = !count;
    if (count) {
      marker.textContent = tr("title") + " · " + count;
      marker.title = tr("key") + " (" + Panel.settings.reviewKey.slice(-1) + ")";
    }
  }

  function close(resume = true, keep = false) {
    if (!panel) return;
    const previous = panel.focus;
    const key = draftKey(panel.targets[panel.selected]);
    if (keep && (field.value || panel.edit || panel.kind !== "note")) {
      drafts.set(key, { kind: panel.kind, text: field.value, edit: panel.edit });
    } else drafts.delete(key);
    panel = null;
    if (scrim.contains(document.activeElement)) document.activeElement.blur();
    scrim.hidden = true;
    escapeCapture(false);
    Bridge.call("review-draft", { on: false }).catch(() => {});
    const elapsed = VN.resumeReview(resume);
    if (resume) Director.resumeReview(elapsed);
    if (previous?.isConnected && !previous.closest("[hidden]")) previous.focus();
    VN.refresh();
  }

  function button(label, activate) {
    const b = document.createElement("button");
    b.type = "button";
    b.className = "k";
    b.textContent = label;
    b.onclick = activate;
    return b;
  }

  function renderDraft(kind = "note", text = "", edit = null) {
    panel.kind = kind;
    panel.edit = edit;
    const group = $("reviewKinds");
    group.textContent = "";
    for (const key of kinds) {
      const b = button(tr(key), () => {
        if (panel.pending) return;
        panel.kind = key;
        Array.from(group.children).forEach((el) => el.setAttribute("aria-pressed", String(el === b)));
        if (key !== "delete-line") field.focus();
      });
      b.setAttribute("aria-pressed", String(key === kind));
      group.append(b);
    }
    status.textContent = "";
    field.value = text;
    field.focus();
  }

  function renderList() {
    const t = panel.targets[panel.selected], data = catalog.get(t.version);
    const ul = $("reviewList");
    ul.textContent = "";
    if (data?.error) {
      const li = document.createElement("li");
      li.textContent = tr("loadFailed");
      ul.append(li);
    }
    for (const n of notesAt(t)) {
      const li = document.createElement("li"), text = document.createElement("span");
      text.dir = "auto";
      text.textContent = tr(n.kind) + (n.text ? " — " + n.text : "");
      li.append(text, button(tr("edit"), () => {
        if (!panel.pending) renderDraft(n.kind, n.text, n);
      }), button(tr("remove"), () => save(n, true)));
      ul.append(li);
    }
  }

  function select(index) {
    if (panel.pending) return;
    panel.selected = index;
    const t = panel.targets[index], group = $("reviewTargets");
    group.textContent = "";
    group.hidden = panel.targets.length < 2;
    if (!group.hidden) panel.targets.forEach((item, i) => {
      const b = button(item.label, () => select(i));
      b.setAttribute("aria-pressed", String(i === index));
      group.append(b);
    });
    $("reviewQuote").textContent = (t.data.speaker ? t.data.speaker + " — " : "") + t.data.shownLine;
    renderList();
    const draft = drafts.get(draftKey(t));
    renderDraft(draft?.kind, draft?.text, draft?.edit);
  }

  function open(choiceIndex) {
    if (panel || rebinding || document.querySelector(".story-menu:not([hidden])")) return;
    const all = targets();
    if (!all.length) return;
    const st = Director.active ? Director.st : Panel.st;
    const cast = (st?.actors || []).map((a) => ({
      name: a.name, sex: typeof a.female === "boolean" ? a.female ? "female" : "male" : null, player: !!a.player,
    }));
    const context = {
      sceneId: st?.sceneId || "", place: st?.place || "", cell: st?.cell || null, cast,
      playerSex: typeof st?.player?.female === "boolean" ? st.player.female ? "female" : "male" : cast.find((a) => a.player)?.sex || null,
      ...(typeof st?.replaying === "boolean" ? { replay: st.replaying } : {}),
      route: route.slice(),
    };
    panel = { targets: all, selected: 0, focus: document.activeElement, context, run, pending: false };
    $("reviewTitle").textContent = tr("title");
    $("reviewClose").textContent = tr("cancel");
    $("reviewSave").textContent = tr("save");
    field.setAttribute("aria-label", tr("text"));
    scrim.hidden = false;
    VN.pauseReview();
    escapeCapture(true);
    Bridge.call("review-draft", { on: true }).catch(() => {});
    const choice = typeof choiceIndex === "number" ? Director.choices()[choiceIndex] : null;
    const authored = choice ? Director.script.beats[Director.beatId].choices.indexOf(choice) : -1;
    select(Math.max(0, all.findIndex((t) => t.data.choiceIndex === authored)));
    load(all[0].version, true);
    VN.refresh();
  }

  async function save(note, remove) {
    if (!panel || panel.pending) return;
    const current = panel, t = current.targets[current.selected], text = field.value.trim(), kind = current.kind;
    if (!remove && !text && kind !== "delete-line") {
      status.textContent = tr("required"); field.focus(); return;
    }
    const signature = JSON.stringify([current.selected, note?.id, remove, kind, text]);
    if (current.retry?.signature !== signature) {
      current.retry = { signature, id: note?.id || uid(), revision: uid() };
    }
    current.pending = true;
    $("reviewSave").disabled = true;
    try {
      const record = await Bridge.call("review-save", {
        version: t.version, beat: t.beat, run: current.run, id: current.retry.id, revision: current.retry.revision,
        previousRevision: note?.revision || "", remove, kind, text, target: { ...t.data, ...current.context },
      });
      current.retry = null;
      const key = draftKey(t), savedDraft = drafts.get(key);
      if (savedDraft && savedDraft.text.trim() === text && savedDraft.kind === kind && savedDraft.edit?.id === note?.id) drafts.delete(key);
      const data = catalog.get(t.version);
      if (data) data.notes = data.notes.filter((n) => n.id !== record.id).concat(record);
      if (panel !== current) { refresh(); return; }
      if (!remove) close();
      else { renderList(); renderDraft(); refresh(); }
    } catch (_) {
      if (panel === current) status.textContent = tr("failed");
    } finally {
      current.pending = false;
      $("reviewSave").disabled = false;
    }
  }

  function settingsChanged() {
    setting.hidden = Bridge.studio;
    setting.querySelector("label").textContent = tr("title");
    $("setReviewNotes").checked = enabled();
    keyButton.hidden = !enabled();
    keyButton.textContent = rebinding ? tr("bind") : Panel.settings.reviewKey.slice(-1);
    keyButton.setAttribute("aria-label", tr("key"));
    if (!enabled()) { close(true, true); catalog.clear(); }
    else if (Director.active && !Director.busy()) {
      const here = { beat: Director.beatId };
      if (!visited.has(JSON.stringify(here))) visit(Director, here);
    }
    refresh();
  }

  function change(patch) {
    return Panel.setReview(patch).catch(() => Panel.toast(tr("settingsFailed")));
  }
  $("setReviewNotes").onchange = (e) => change({ reviewNotes: e.target.checked });
  keyButton.onclick = () => {
    rebinding = true;
    keyButton.textContent = tr("bind");
    escapeCapture(true);
  };
  function endBinding() {
    if (!rebinding) return;
    rebinding = false;
    keyButton.textContent = Panel.settings.reviewKey.slice(-1);
    escapeCapture(false);
  }
  keyButton.addEventListener("blur", endBinding);
  marker.onclick = () => open();
  $("reviewClose").onclick = () => close();
  $("reviewForm").onsubmit = (e) => { e.preventDefault(); save(panel?.edit, false); };

  document.addEventListener("keydown", (e) => {
    if (e.isComposing || e.keyCode === 229) return;
    if (panel) {
      if (e.key === "Tab") {
        const controls = Array.from(scrim.querySelectorAll("button, textarea")).filter((el) => !el.disabled && el.offsetWidth > 0);
        const i = controls.indexOf(document.activeElement), next = (i + (e.shiftKey ? -1 : 1) + controls.length) % controls.length;
        e.preventDefault();
        controls[next]?.focus();
      } else if (e.key === "Escape") {
        e.preventDefault();
        close();
      } else if (e.key === "Enter" && e.target === field && !e.shiftKey) {
        e.preventDefault();
        if (!e.repeat) save(panel.edit, false);
      }
      e.stopPropagation();
      return;
    }
    if (rebinding) {
      if (!e.altKey && !e.ctrlKey && !e.metaKey && /^(Key[A-Z]|Digit[0-9])$/.test(e.code)) {
        endBinding(); change({ reviewKey: e.code });
      } else if (e.key === "Escape") endBinding();
      else if (e.key === "Tab") return;
      e.preventDefault(); e.stopPropagation();
      return;
    }
    if (enabled() && !e.repeat && !e.altKey && !e.ctrlKey && !e.metaKey && !e.shiftKey &&
        e.code === Panel.settings.reviewKey && !e.target.closest?.("input, textarea, [contenteditable]")) {
      open(e.target.dataset?.c === undefined ? undefined : Number(e.target.dataset.c));
      if (panel) { e.preventDefault(); e.stopPropagation(); }
    }
  }, true);

  function sceneStarted() { triggers = new WeakMap(); resetRun(); }
  Bridge.on("reset", () => { triggers = new WeakMap(); resetRun(); endBinding(); });
  Bridge.on("menu", () => { close(false, true); endBinding(); });
  Bridge.on("end", () => { close(false, true); endBinding(); });
  Bridge.on("cursor", (d) => {
    if (!d?.on) endBinding();
    else if (panel) field.focus();
  });

  window.ReviewNotes = { begin: resetRun, sceneStarted, choice, visit, trigger, refresh, settingsChanged, close, open, paused: () => !!panel };
  settingsChanged();
})();
