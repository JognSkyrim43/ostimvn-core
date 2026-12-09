/* Portraits for the stage (js/vn.js), from portrait packs (docs/packs.md) served by the DLL's local web server.
   A character (id "player" or "<plugin>|<local form id>") may be in several packs. One pack is used at a time:
     the pack the player picked for the character (Characters page), else by the priority in docs/packs.md.
   Then the image: the emotion's, else "default", else no portrait. Facing and size: the player's setting for the
   character, else the pack's. Portraits.pick() is shared with the Characters page (js/characters.js). */
(function () {
  "use strict";
  const cache = {};                                          // id -> [{ pack, name, editable, facing, scale, sex?, images }]
  let settings = { characters: {}, packOrder: [], disabled: [] };
  let cacheVersion = 0;

  function canOrder(p) {
    const id = p.pack || p.id;
    return id !== "user" && id !== "ostimvn-placeholders" && p.editable !== true;
  }

  /** Resolve one character and order its pack list. Without a character, order the installed packs. */
  function pick(list, s = {}, id, female, story) {
    const c = (s.characters || {})[id] || {};
    const off = new Set(s.disabled || []);
    const order = s.packOrder || [];
    const storyOrder = (story && story.portraitPacks) || [];
    const sex = typeof female === "boolean" ? (female ? "F" : "M") : "";
    const compare = (a, b) => a < b ? -1 : a > b ? 1 : 0;
    const ordered = (list || []).map((p) => {
      const packId = p.pack || p.id;
      const disabled = off.has(packId);
      const hasImages = !!p.images && Object.keys(p.images).length > 0;
      const explicit = !disabled && hasImages && c.pack === packId;
      const matches = !sex || (p.sex !== "F" && p.sex !== "M") || p.sex === sex;
      const listed = order.indexOf(packId);
      const linked = storyOrder.indexOf(packId);
      let tier, reason, index = 0, priority = 0;
      if (explicit) { tier = 0; reason = "Your pick"; }
      else if (packId === "ostimvn-placeholders") { tier = 6; reason = "Placeholder"; }
      else if (!canOrder(p)) { tier = 1; reason = "Your portraits"; }
      else if (listed >= 0) { tier = 2; reason = "Your pack order"; index = listed; }
      else if (linked >= 0) {
        tier = 3; reason = "Story pack: " + story.portraitStory; index = linked;
      } else if (p.role === "fallback") { tier = 5; reason = "Fallback"; }
      else { tier = 4; reason = "Mod pack"; }
      const storyOnly = id === "player" && tier === 4;
      if (storyOnly) reason = "Requires a linked story";
      const eligible = !storyOnly && !disabled && hasImages && (explicit || matches);
      if (tier >= 3 && tier <= 5 && Number.isFinite(p.priority)) priority = Math.max(-1000, Math.min(1000, p.priority));
      // Keep unavailable choices visible after eligible ones and prefer a default within each tier.
      const group = id === undefined || eligible ? 0 : disabled ? 2 : 1;
      const lacksDefault = eligible && !p.images.default ? 1 : 0;
      return { pack: p, packId, disabled, eligible, reason, group, tier, lacksDefault, index, priority };
    }).sort((a, b) => a.group - b.group || a.tier - b.tier || a.lacksDefault - b.lacksDefault || a.index - b.index || b.priority - a.priority ||
      compare(String(a.pack.name).toLowerCase(), String(b.pack.name).toLowerCase()) || compare(a.packId, b.packId));
    const first = ordered.find((p) => p.eligible);
    return { pack: c.hidden ? null : first?.pack || null, reason: c.hidden ? "Hidden by you" : first?.reason || "", ordered };
  }

  /** the character's portrait: { src, emotions, facing, scale, hidden, pack }, or null when there is nothing to show */
  function entry(id, female, story) {
    const { pack: p } = pick(cache[id], settings, id, female, story);
    if (!p) return null;
    const c = (settings.characters || {})[id] || {};
    const emotions = Object.create(null);
    Object.keys(p.images).forEach((k) => { if (k !== "default") emotions[k] = Api.url(p.images[k]); });
    return { src: p.images.default ? Api.url(p.images.default) : "", emotions, facing: c.facing || p.facing || "left",
      scale: c.scale || p.scale || 1, hidden: !!c.hidden, pack: p.pack };
  }
  /** the image for an emotion: the emotion's, else the default, else "" (no portrait) */
  function src(e, emotion) {
    if (!e || e.hidden) return "";
    return (emotion && e.emotions && Object.prototype.hasOwnProperty.call(e.emotions, emotion) && e.emotions[emotion]) || e.src || "";
  }

  /** fetch the packs' images and the settings for these characters, then redraw the stage */
  async function load(ids) {
    const version = cacheVersion;
    const todo = (ids || []).filter((id) => id && !(id in cache));
    try {
      const [s, ...lists] = await Promise.all([Api.settings()].concat(todo.map((id) => Api.portraits(id))));
      if (version !== cacheVersion) return;
      settings = { characters: {}, packOrder: [], disabled: [], ...(s || {}) };
      todo.forEach((id, i) => { cache[id] = Array.isArray(lists[i]) ? lists[i] : []; });
    } catch (e) {
      if (version !== cacheVersion) return;
      todo.forEach((id) => { cache[id] = cache[id] || []; });   // no server: no portraits
    }
    if (window.VN) VN.refreshStage();
  }
  function reload(ids) {
    cacheVersion++;
    Object.keys(cache).forEach((k) => delete cache[k]);
    return load(ids).then(() => Bridge.log("portraits: reloaded; hidden " + Object.keys(settings.characters || {}).filter((k) => settings.characters[k].hidden).join(", ")));
  }

  window.Portraits = { entry, src, load, reload, pick, canOrder };
})();
