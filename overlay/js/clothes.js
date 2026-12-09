/* A beat's clothes: `undress` and `dress` (docs/reference.md section 9c). Shared by the overlay's Director (it sends the
   DLL's "clothes" op), the checker (ostimvn-studio's web/js/check-core.js), the Studio and the MCP tools.

   A value is one of:
     "all"                        everyone, everything
     ["top", "bottom", 52]        everyone, those parts (names below, or a biped slot number 30-61)
     { "lydia": "all", "player": ["top"], "everyone": ["feet"] }   per person: player, partner, partner2..., a cast
                                  role, or "everyone"
   "top" and "all" also take off head-slot items (helmets, hoods, circlets, ears: 30, 31, 42, 43, 44, 55), never the body
   or hair mesh; use slot numbers (32, 46, 47...) to take off only the outfit. OStim does the work (OActor.Undress / UndressPartial / Redress / RedressPartial): it only takes off what its settings
   allow, remembers it, and puts it back on when the scene ends. `dress` puts back what OStim took off in this scene. */
(function (root, factory) {
  if (typeof module === "object" && module.exports) module.exports = factory();
  else root.OsvClothes = factory();
})(typeof self !== "undefined" ? self : this, function () {
  "use strict";
  // biped slot masks per part (the same split OStimNet uses for OStim's undressing scenes; slots 30 + bit)
  const PARTS = {
    head: 0x00000001 | 0x00000002 | 0x00001000 | 0x00002000 | 0x00004000 | 0x02000000,   // 30 head, 31 hair, 42 circlet, 43 ears, 44, 55 (items only)
    top: 0x00000004 | 0x00010000 | 0x00020000 | 0x04000000 | 0x08000000,                  // 32 body, 46, 47, 56, 57
    bottom: 0x00080000 | 0x00400000 | 0x00800000 | 0x01000000,                            // 49, 52, 53, 54
    hands: 0x00000008,                                                                    // 33
    feet: 0x00000080,                                                                     // 37
  };
  // a helmet or hood on a bare torso is never wanted in a scene: "top" takes the head slots too ("all" does too: the DLL
  // adds them to OActor.Undress, which leaves helmets on)
  const TOP_WITH_HEAD = (PARTS.top | PARTS.head) >>> 0;
  const PART_NAMES = { head: "head", top: "top", bottom: "bottom", hands: "hands", feet: "feet" };
  const EVERYONE = "everyone";

  /** the mask of one part ("top", or a slot number 30-61), or 0 when it is neither */
  function partMask(p) {
    if (p === "top") return TOP_WITH_HEAD;
    if (typeof p === "string" && Object.prototype.hasOwnProperty.call(PARTS, p)) return PARTS[p];
    const n = typeof p === "number" ? p : typeof p === "string" && /^\d+$/.test(p) ? +p : NaN;
    return Number.isInteger(n) && n >= 30 && n <= 61 ? (1 << (n - 30)) >>> 0 : 0;
  }

  /** what one person gets: "all" or a list of parts -> { mask } (0 = everything), or { error } */
  function what(v) {
    if (v === "all" || v === true) return { mask: 0 };
    const list = Array.isArray(v) ? v : typeof v === "string" || typeof v === "number" ? [v] : null;
    if (!list || !list.length) return { error: 'use "all" or a list of parts (head, top, bottom, hands, feet, or a slot number 30-61)' };
    let mask = 0;
    for (const p of list) {
      const m = partMask(p);
      if (!m) return { error: `'${p}' is not a part: use head, top, bottom, hands, feet, or a slot number 30-61` };
      mask = (mask | m) >>> 0;
    }
    return { mask };
  }

  /** a beat's `undress` / `dress` value -> { entries: [{ who, mask }], errors: [text] }; who is "everyone" or a speaker */
  function parse(v) {
    const out = { entries: [], errors: [] };
    if (v == null) return out;
    if (v && typeof v === "object" && !Array.isArray(v)) {
      const keys = Object.keys(v);
      if (!keys.length) out.errors.push("names nobody");
      keys.forEach((who) => {
        const w = what(v[who]);
        if (w.error) out.errors.push(`${who}: ${w.error}`); else out.entries.push({ who, mask: w.mask });
      });
      return out;
    }
    const w = what(v);
    if (w.error) out.errors.push(w.error); else out.entries.push({ who: EVERYONE, mask: w.mask });
    return out;
  }

  /** the DLL's "clothes" list for a beat: actors [{ formId, player }] in OStim's order, slotOf(who) -> "player" /
      "partner" / "partner2"... (or null: nobody plays it) for a speaker name. dress first, then undress */
  function ops(beat, actors, slotOf) {
    const list = [], others = (actors || []).filter((a) => !a.player);
    const actorOf = (key) => key === "player" ? (actors || []).find((a) => a.player) : /^partner(\d*)$/.test(key) ? others[(+(key.slice(7)) || 1) - 1] : null;
    ["dress", "undress"].forEach((field) => {
      parse(beat && beat[field]).entries.forEach((e) => {
        const targets = e.who === EVERYONE ? actors || [] : [actorOf(slotOf ? slotOf(e.who) || "" : e.who)];
        targets.forEach((a) => { if (a && a.formId != null) list.push({ formId: a.formId, dress: field === "dress", mask: e.mask }); });
      });
    });
    return list;
  }

  /** plain words: "Lydia: top, bottom" / "everyone: all" */
  function describe(v, nameOf) {
    const p = parse(v);
    if (p.errors.length) return "(" + p.errors[0] + ")";
    const raw = v && typeof v === "object" && !Array.isArray(v) ? v : { [EVERYONE]: v };
    return Object.keys(raw).map((who) => (who === EVERYONE ? "everyone" : nameOf ? nameOf(who) : who) + ": " +
      (raw[who] === "all" || raw[who] === true ? "everything" : [].concat(raw[who]).join(", "))).join("; ");
  }

  return { PARTS, PART_NAMES, EVERYONE, partMask, what, parse, ops, describe };
});
